#pragma once
#include <cstdint>

// Host side, in the hall. A teammate can sit in my room (Steam lobby A) while their character never
// reaches my world; the launcher then shows them as joined, and starting an expedition fails for
// everybody and leaves the host alone (6-player room). Inviting them again to the room they
// are already in makes their Seamless leave it and enter it once more (seen where it was the
// bug); that fresh entry is what got the player in after the failed start.

// Who is in my world is read by name. The Seamless hall has no native session records until
// a start, so the record-based reading saw nobody there; it first saw the room when the expedition
// lobby formed, called everyone not yet bound "missing" and re-invited them in the middle of the
// start, which broke it (6-player room, twice). Each player's wardrobe and emote wheel write
// their character name into their own lobby member data (eldennr_room_name_v1, RoomPeerIdentity.h);
// my world's remote characters carry the same name at PlayerGameData+0x9C.
namespace eldennr::lan {
inline constexpr std::uint64_t kHallGhostGraceMs=60000;   // a slow PC's own hall entry stays well under this
inline constexpr std::uint64_t kHallGhostRetryMs=120000;
inline constexpr std::uint64_t kHallGhostSettleMs=30000;  // after I reach the hall or a start attempt ends
inline constexpr unsigned kHallGhostMaxInvites=2;          // then stop: an entry that never works must not loop
inline constexpr unsigned kHallGhostRows=16;
inline constexpr const char* kHallNameKey="eldennr_room_name_v1";

// present: their character is in my world. known=false: can't tell (no name claimed, a character
// whose name can't be read, two members with one name); such a member is never invited.
struct HallMemberView { std::uint64_t id=0; bool present=false; bool known=true; };
struct HallGhostRow { std::uint64_t id=0, missingSince=0, lastInvite=0, seen=0; unsigned invites=0; };

struct HallName {
    wchar_t text[16]{}; unsigned length=0;
    bool Same(const HallName& o) const noexcept {
        if(!length || length!=o.length)return false;
        for(unsigned i=0;i<length;++i)if(text[i]!=o.text[i])return false;
        return true;
    }
};
// "1:" + 4 lowercase hex digits per UTF-16 unit, at most 16 units; the format RoomPeerIdentity.h writes.
inline bool DecodeHallName(const char* value,HallName& out) noexcept {
    out={};
    if(!value || value[0]!='1' || value[1]!=':')return false;
    unsigned len=2;
    while(len<2+16*4+1 && value[len])++len;
    if(value[len] || len<6 || (len-2)%4)return false;
    const unsigned units=(len-2)/4;
    for(unsigned i=0;i<units;++i) {
        unsigned v=0;
        for(unsigned k=0;k<4;++k) {
            const char c=value[2+i*4+k];v<<=4;
            if(c>='0' && c<='9')v|=static_cast<unsigned>(c-'0');
            else if(c>='a' && c<='f')v|=static_cast<unsigned>(c-'a'+10);
            else {out={};return false;}
        }
        if(v<32){out={};return false;}
        out.text[i]=static_cast<wchar_t>(v);
    }
    out.length=units;
    return true;
}
enum class HallSight : unsigned char { Missing, Present, Unknown };
// claims[which] against the names of the remote player characters in my world (length 0 = a character
// whose name could not be read). Present when there are at least as many characters with that name as
// members claiming it; missing only when nobody has it and every character's name was read.
inline HallSight SightByName(const HallName* claims,unsigned members,unsigned which,const HallName* names,unsigned actors) noexcept {
    const HallName& claim=claims[which];
    if(!claim.length)return HallSight::Unknown;
    unsigned hits=0,unnamed=0,owners=0;
    for(unsigned k=0;k<actors;++k) {
        if(!names[k].length)++unnamed;
        else if(names[k].Same(claim))++hits;
    }
    for(unsigned j=0;j<members;++j)if(claims[j].Same(claim))++owners;
    if(hits>=owners)return HallSight::Present;
    if(!hits && !unnamed)return HallSight::Missing;
    return HallSight::Unknown;
}

// My world's player characters, from the world's player ChrSet (WorldChrMan+0x9A40): the set's vtable is
// the hall/dungeon one or the open-field one, `count` at +0x10, entries 0x10 apart from +0x18, each
// starting with the character. It is what the wardrobe and the emote wheel read (WardrobeNative
// OtherPlayers). In a six-player LAN hall, it held four teammates while the PlayerGameData
// slots found two; the two not found were invited again, their Seamless left the hall and came back,
// and several links between players then stayed silent one way for the whole run (each PC saw three).
// `read64`/`read32` read game memory (SEH-guarded in the game, a fake map in tests).
inline constexpr std::uint64_t kWorldPlayerChrSetOffset=0x9a40;
inline constexpr std::uint64_t kChrSetVtableRva=0x2c15d70,kOpenFieldChrSetVtableRva=0x2c19b48;
struct HallChrSetLayout { std::uint64_t setVt=0,openFieldSetVt=0,playerVt=0; };
template<class Read64,class Read32>
unsigned ReadPlayerChrSet(std::uint64_t set,const HallChrSetLayout& layout,std::uint64_t local,Read64 read64,Read32 read32,
                          std::uint64_t* out,unsigned capacity,bool* readable=nullptr) noexcept {
    if(readable)*readable=false;
    if(!set)return 0;
    const std::uint64_t vt=read64(set);
    if(!vt || (vt!=layout.setVt && vt!=layout.openFieldSetVt))return 0;
    const std::uint32_t count=read32(set+0x10);
    const std::uint64_t entries=read64(set+0x18);
    if(count>64 || (count && !entries))return 0;
    if(readable)*readable=true;
    unsigned n=0;
    for(std::uint32_t i=0;i<count && n<capacity;++i) {
        const std::uint64_t chr=read64(entries+i*0x10ull);
        if(!chr || chr==local || read64(chr)!=layout.playerVt)continue;
        bool seen=false;
        for(unsigned k=0;k<n;++k)if(out[k]==chr)seen=true;
        if(!seen)out[n++]=chr;
    }
    return n;
}
// Both readings can find the same character; it counts once.
inline bool AddHallActor(std::uint64_t* chrs,unsigned& n,unsigned capacity,std::uint64_t chr) noexcept {
    if(!chr || n>=capacity)return false;
    for(unsigned k=0;k<n;++k)if(chrs[k]==chr)return false;
    chrs[n++]=chr;
    return true;
}

class HallGhostWatch {
public:
    // room: my lobby A, 0 when I host none. inHall: I host it and stand in the hall with no start on
    // the way. members: everyone else in A. Nobody is called missing until my world has shown some
    // teammate present (the reading is proven on this game first), nor before the hall has been quiet
    // for kHallGhostSettleMs. Writes who to invite now into `invite`; returns how many.
    unsigned Observe(std::uint64_t room,bool inHall,const HallMemberView* members,unsigned count,
                     std::uint64_t now,std::uint64_t* invite,unsigned capacity) noexcept {
        if(room!=room_){room_=room;for(auto& r:rows_)r={};}
        if(!room || !inHall){hallSince_=0;for(auto& r:rows_)r.missingSince=0;return 0;}
        if(!hallSince_)hallSince_=now;
        const bool settled=now-hallSince_>=kHallGhostSettleMs;
        for(unsigned i=0;i<count;++i)if(members[i].id && members[i].present)trusted_=true;
        unsigned n=0;
        for(unsigned i=0;i<count;++i) {
            const auto& m=members[i];
            if(!m.id)continue;
            auto& row=Row(m.id);row.seen=now;
            if(m.present){row.missingSince=0;row.lastInvite=0;row.invites=0;continue;}
            if(!m.known || !settled){row.missingSince=0;continue;}
            if(!row.missingSince)row.missingSince=now;
            if(!trusted_ || row.invites>=kHallGhostMaxInvites || now-row.missingSince<kHallGhostGraceMs)continue;
            if(row.lastInvite && now-row.lastInvite<kHallGhostRetryMs)continue;
            row.lastInvite=now;++row.invites;
            if(n<capacity)invite[n++]=m.id;
        }
        // Out of the lobby (leaving and entering again after an invite): their clock starts over when they
        // are back, but the invites already spent stay counted.
        for(auto& r:rows_)if(r.id && r.seen!=now)r.missingSince=0;
        return n;
    }
    const HallGhostRow* Find(std::uint64_t id) const noexcept {
        for(const auto& r:rows_)if(r.id && r.id==id)return &r;
        return nullptr;
    }
    bool Trusted() const noexcept {return trusted_;}
private:
    HallGhostRow& Row(std::uint64_t id) noexcept {
        HallGhostRow* empty=nullptr;HallGhostRow* oldest=&rows_[0];
        for(auto& r:rows_) {
            if(r.id==id)return r;
            if(!r.id && !empty)empty=&r;
            if(r.seen<oldest->seen)oldest=&r;
        }
        HallGhostRow& row=empty?*empty:*oldest;
        row={};row.id=id;
        return row;
    }
    std::uint64_t room_=0,hallSince_=0;
    bool trusted_=false;   // for this game process: my world has shown a teammate in the hall
    HallGhostRow rows_[kHallGhostRows]{};
};
}
