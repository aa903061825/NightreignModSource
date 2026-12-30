#pragma once
#include <intrin.h>

// Keep the snapshot on this one local respawn's stack. There is no run cache,
// polling, save edit, or replay on character construction, load, or rescue.
// Omit only the worn instance from the 50 category-10 slots. The original
// instruction puts saveCategory into RDX. Return -1 (native "skip") for a
// match, leaving the game's slot order, checks and copy code intact.
namespace ability_save {
inline constexpr UP Site=0x20B608, Relay=0xA00, End=0xB00;
inline constexpr U8 Guard[]={0x48,0x8B,0x01,0x48,0x85,0xC0,0x74,0x5F,
    0x48,0x0F,0xBE,0x90,0x41,0x01,0,0,0x80,0xFA,0xFF,0x74,0x52,0x4C,0x8B,0xC2};
inline bool filtered{};
inline bool Prepare(U8* page,UP base,std::vector<Patch>& patches) {
    if(!ExactGuard(Site-8,Guard,sizeof Guard)||
       !std::all_of(page+Relay,page+End,[](U8 x){return !x;}))return false;
    Code c;
    c.b.assign(Guard+8,Guard+16);                         // movsx rdx, byte ptr [rax+141h]
    c.bytes({0x80,0xFA,10});const auto other=c.jcc(0x85);
    c.bytes({0xF6,0x41,0x7C,0x10});const auto pick=c.jcc(0x84);
    // This slow path runs only on a worn category-10 entry. The native
    // code still needs RAX (row) and RDX (category), and recomputes flags.
    c.bytes({0x8B,0x51,8,0x48,0xB8});                    // edx = node.id; rax = first
    c.u64(reinterpret_cast<UP>(ability_roots::sharedWithGear));
    const auto loop=c.b.size();
    c.bytes({0x3B,0x10});const auto match=c.jcc(0x84);     // cmp edx,[rax]
    c.bytes({0x48,0x83,0xC0,4,0x83,0x38,0});              // next, sentinel?
    c.label(c.jcc(0x85),loop);
    c.bytes({0xBA,10,0,0,0,0xEB,7});                      // edx = 10; skip mov
    c.label(match,c.b.size());
    c.bytes({0x48,0xC7,0xC2,0xFF,0xFF,0xFF,0xFF});        // rdx = -1
    c.bytes({0x48,0x8B,0x01});                            // restore row
    c.label(other,c.b.size());c.label(pick,c.b.size());
    c.absolute(imageBase+Site+8);                         // native cmp dl,ff
    auto patch=JumpPatch(imageBase+Site,Guard+8,8,base+Relay);
    if(!patch.address||c.b.size()>End-Relay)return false;
    memcpy(page+Relay,c.b.data(),c.b.size());patches.push_back(patch);
    filtered=true;return true;
}
} // namespace ability_save

namespace kill_stack {
struct Chain { U32 first; const char* name; };
inline constexpr Chain chains[]={{8988200,"marais"},{8998000,"grafted"},{89743100,"rykard"}};
using Levels=std::array<U32,std::size(chains)>;
using Owner=ability_roots::Owner;
inline constexpr UP playerSlot=0x2C307F8+0x5A0, rebuildRva=0x66E750;
inline constexpr UP localReturn=0x66E96E, restoreRva=0x3CE4D0;
using Rebuild=U8(__fastcall*)(UP,UP,UP,U8,U8);
using Restore=int(__fastcall*)(UP,int,float);

struct Before {
    Owner owner{};
    U32 map{},hero{};
    Levels level{},saved{};
    int used=-1;
};

inline void Count(Levels& levels,U32 id) noexcept {
    for(std::size_t i=0;i<levels.size();++i){
        const U32 offset=id-chains[i].first;
        if(offset<100)levels[i]=std::max(levels[i],offset+1u);
    }
}

// A just reloaded node can still have initialization bit 2. Count it even
// before the next update; never mistake an unreadable list for an empty one.
inline bool Scan(Owner owner,Levels& out) noexcept {
    out={};
    if(!owner.player||!ability_roots::Same(owner,ability_roots::LocalOwner(owner.player)))return false;
    const UP mgr=Read<UP>(owner.player+0x190);
    if(!mgr||Read<UP>(mgr+0x10)!=owner.player)return false;
    __try {
        const UP head=*reinterpret_cast<const UP*>(mgr+8);
        unsigned left=4096;
        for(UP node=head;node;node=*reinterpret_cast<const UP*>(node+0x38)){
            if(!left--||node<0x10000||node>0x00007fffffffff80ULL)return false;
            const U32 flags=*reinterpret_cast<const U32*>(node+0x68);
            if(!(flags&0x80000001u)&&!(*reinterpret_cast<const U8*>(node+0x7C)&2))
                Count(out,*reinterpret_cast<const U32*>(node+8));
        }
        return mgr==Read<UP>(owner.player+0x190)&&head==Read<UP>(mgr+8)&&
            ability_roots::Same(owner,ability_roots::LocalOwner(owner.player));
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

inline bool SameExpedition(const Before& b) noexcept {
    return b.owner.player&&installed.load()&&!faulted.load()&&quest::InExpedition()&&
        b.map==quest::HubWorldMap()&&b.hero&&b.hero!=0xff&&Read<U8>(b.owner.data+0xC7)==b.hero&&
        ability_roots::Same(b.owner,ability_roots::LocalOwner(b.owner.player));
}
inline bool Scope(UP caller,UP player,Before& b) noexcept {
    if(caller!=imageBase+localReturn||!player||Read<U8>(player+0x738)!=1)return false;
    b.owner=ability_roots::LocalOwner(player);
    if(!b.owner.player)return false;
    b.map=quest::HubWorldMap();
    b.hero=Read<U8>(b.owner.data+0xC7);
    return SameExpedition(b);
}
inline bool Capture(Before& b) noexcept {
    if(!Scan(b.owner,b.level)||b.level==Levels{})return false;
    // PGD+700 is consumed by the original call. It is diagnostic only:
    // a full table can have no record of an actual tier on the actor.
    std::array<U32,ability_roots::savedCount*2> slots{};
    if(ability_roots::ReadSaved(b.owner,slots)){
        b.used=0;
        for(std::size_t i=0;i<slots.size();i+=2){
            if(slots[i]>0x7fffffffu)continue;
            ++b.used;
            Count(b.saved,slots[i]);
        }
    }
    return true;
}

struct Result {
    std::size_t index;
    U32 before,native;
    int finalLevel,used,saved;
    bool attempted;
    const char* evidence;
};
inline void Report(const Result& r) noexcept {
    Log("KILL_STACK_RESPAWN|chain=%s|before=%u|native=%u|final=%d|used10=%d|capacity10=50|in_save=%d|saved_level=%d|write=%u|evidence=%s",
        chains[r.index].name,r.before,r.native,r.finalLevel,r.used,r.saved<0?-1:int(r.saved>0),r.saved,unsigned(r.attempted),r.evidence);
}
inline bool RestoreExact(Restore fn,UP player,U32 id) noexcept {
    // Same (actor, saved row ID, duration ratio) as 140209A69. This path
    // replaces a lower 204 row in place and does not call the +1 resolver.
    __try { (void)fn(player,static_cast<int>(id),1.f); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

template<class Emit>
inline void Finish(const Before& b,Restore restore,Emit emit) noexcept {
    if(!SameExpedition(b))return;
    Levels native{};
    if(!Scan(b.owner,native)){Log("KILL_STACK_SKIP|post_list_unreadable");return;}
    for(std::size_t i=0;i<native.size();++i){
        if(!b.level[i])continue;
        Levels live{};
        if(!SameExpedition(b)||!Scan(b.owner,live)){Log("KILL_STACK_SKIP|owner_or_list_changed");return;}
        const bool missing=live[i]<b.level[i];
        const char* evidence=!missing?"kept":b.used<0?"save_unreadable":
            b.saved[i]==b.level[i]?"saved_but_lower":b.saved[i]?"saved_different":
            b.used==int(ability_roots::savedCount)?"full_missing":"missing_with_space";
        int finalLevel=int(live[i]);
        if(missing){
            // Never clear a node, replay a kill, or write a tier below the current one.
            const U32 id=chains[i].first+b.level[i]-1;
            const bool ok=RestoreExact(restore,b.owner.player,id);
            if(!SameExpedition(b)||!Scan(b.owner,live))finalLevel=-1;
            else finalLevel=int(live[i]);
            if(!ok)evidence="restore_exception";
        }
        emit(Result{i,b.level[i],native[i],finalLevel,b.used,b.used<0?-1:int(b.saved[i]),missing,evidence});
    }
}

// FB-2742d494 : the rebuild takes every effect off and puts back what the save slots hold. The writer (14020B580, each
// frame) stores rows in list order, and category 10 has 50 slots (142BE6DC0[10] = {31,50}). 727 of the 734 abilities are
// category 10, so the ones picked after the slots were full went with every real death. Only rows past the 50th that last
// until removed are put back, through the same native call the rebuild uses, and never more copies than before the death.
// Rows a weapon or talisman holds (bit 0x10 at +7C, set by the equipment's apply 1403C8A40) are not counted: the rebuild's
// new equipment controllers put those on again themselves.
struct Overflow {
    static constexpr unsigned capacity=160;
    std::array<U32,capacity> id{};
    std::array<std::uint16_t,capacity> past{},before{},live{};
    unsigned kinds{},total{},cut{};
    int Find(U32 row) const noexcept {for(unsigned i=0;i<kinds;++i)if(id[i]==row)return int(i);return -1;}
};
inline bool Chained(U32 id) noexcept {for(const auto& c:chains)if(id-c.first<100u)return true;return false;}
template<class Each> inline bool Nodes(Owner owner,Each each) noexcept {
    if(!owner.player||!ability_roots::Same(owner,ability_roots::LocalOwner(owner.player)))return false;
    const UP mgr=Read<UP>(owner.player+0x190);
    if(!mgr||Read<UP>(mgr+0x10)!=owner.player)return false;
    __try {
        const UP head=*reinterpret_cast<const UP*>(mgr+8);
        unsigned left=4096;
        for(UP node=head;node;node=*reinterpret_cast<const UP*>(node+0x38)){
            if(!left--||node<0x10000||node>0x00007fffffffff80ULL)return false;
            const U32 flags=*reinterpret_cast<const U32*>(node+0x68);
            const U8 marks=*reinterpret_cast<const U8*>(node+0x7C);
            const bool gone=(flags&0x80000001u)||(marks&2);
            each(*reinterpret_cast<const UP*>(node),*reinterpret_cast<const U32*>(node+8),gone,(marks&0x10)!=0);
        }
        return mgr==Read<UP>(owner.player+0x190)&&head==Read<UP>(mgr+8);
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// False only when the list could not be read; no overflow is kinds == 0.
inline bool Take(Owner owner,Overflow& o) noexcept {
    o={};
    const bool read=Nodes(owner,[&](UP row,U32 id,bool gone,bool worn)noexcept{
        // Keep the overflow boundary exactly aligned with the installed writer.
        if(worn&&ability_save::filtered&&ability_roots::Shared(id))return;
        if(!row||Read<std::int8_t>(row+0x141,-1)!=10||++o.total<=ability_roots::savedCount)return;
        if(gone||worn||id>0x7fffffffu||!(Read<float>(row+8,0.f)<0.f)||Chained(id))return;
        int k=o.Find(id);
        if(k<0){if(o.kinds==Overflow::capacity){++o.cut;return;}k=int(o.kinds++);o.id[k]=id;}
        ++o.past[k];
    });
    if(!read||!o.kinds)return read;
    return Nodes(owner,[&](UP,U32 id,bool gone,bool worn)noexcept{const int k=gone||worn?-1:o.Find(id);if(k>=0)++o.before[k];});
}
inline unsigned Missing(const Overflow& o,unsigned k) noexcept {
    return o.before[k]>o.live[k]?std::min<unsigned>(o.past[k],o.before[k]-o.live[k]):0u;
}
inline bool Recount(Owner owner,Overflow& o) noexcept {
    o.live={};
    return Nodes(owner,[&](UP,U32 id,bool gone,bool worn)noexcept{const int k=gone||worn?-1:o.Find(id);if(k>=0)++o.live[k];});
}
inline bool PutBack(const Before& b,Overflow& o,Restore restore) noexcept {
    if(!SameExpedition(b)||!Recount(b.owner,o)){Log("KILL_STACK_SKIP|overflow_list_unreadable");return false;}
    unsigned missing=0,calls=0,left=0;U32 first[3]{};
    for(unsigned k=0;k<o.kinds;++k){
        const unsigned need=Missing(o,k);
        for(unsigned i=0;i<need;++i){
            if(missing<3)first[missing]=o.id[k];
            ++missing;
            if(!SameExpedition(b)){Log("KILL_STACK_SKIP|overflow_owner_changed|written=%u",calls);return false;}
            if(RestoreExact(restore,b.owner.player,o.id[k]))++calls;
        }
    }
    if(!SameExpedition(b)||!Recount(b.owner,o)){
        Log("KILL_STACK_SKIP|overflow_post_unreadable|written=%u",calls);return false;
    }
    for(unsigned k=0;k<o.kinds;++k)left+=Missing(o,k);
    Log("KILL_STACK_OVERFLOW|cat10=%u|capacity10=50|past=%u|missing=%u|written=%u|left=%u|uncounted=%u|first=%u,%u,%u",
        o.total,o.total-ability_roots::savedCount,missing,calls,left,o.cut,first[0],first[1],first[2]);
    return left==0;
}

template<class Emit>
inline U8 Around(UP caller,UP player,UP pos,UP rot,U8 a,U8 b,Rebuild original,Restore restore,Emit emit) {
    Before prior{};
    Overflow extra{};
    const bool scope=Scope(caller,player,prior);
    const bool tracked=scope&&Capture(prior),more=scope&&Take(prior.owner,extra)&&extra.kinds;
    const U8 result=original(player,pos,rot,a,b);
    if(tracked&&result)Finish(prior,restore,emit);
    if(more&&result)PutBack(prior,extra,restore);
    return result;
}
__declspec(noinline) inline U8 __fastcall Hook(UP player,UP pos,UP rot,U8 a,U8 b) {
    return Around(reinterpret_cast<UP>(_ReturnAddress()),player,pos,rot,a,b,
        Fn<Rebuild>(rebuildRva),Fn<Restore>(restoreRva),Report);
}

// The same transactional pointer replacement as team_ai. A changed ABI or
// occupied slot disables just this feature. Never chain another module's hook.
inline bool Prepare(std::vector<Patch>& patches) {
    constexpr U8 call[]={0x41,0xff,0x92,0xa0,0x05,0,0};
    constexpr U8 clearAndRebuild[]={0xe8,0x43,0x67,0xe9,0xff,0x48,0x8b,0xcb,0xe8,0x8b,0x47,0,0,0x48,0x8b,0xcb,0xe8,0x73,0x3f,0,0};
    constexpr U8 direct[]={0x48,0x8b,0x89,0x90,0x01,0,0,0xe9,0x54,0x73,0x13,0};
    constexpr U8 add[]={0xe8,0xdc,0x77,0,0};
    const UP old=imageBase+rebuildRva,hook=reinterpret_cast<UP>(&Hook);
    if(Read<UP>(imageBase+playerSlot)!=old||!ExactGuard(localReturn-sizeof call,call,sizeof call)||
       !ExactGuard(0x66E778,clearAndRebuild,sizeof clearAndRebuild)||
       !ExactGuard(restoreRva,direct,sizeof direct)||!ExactGuard(0x50587F,add,sizeof add))return false;
    Patch patch;
    patch.address=imageBase+playerSlot;
    patch.before.assign(reinterpret_cast<const U8*>(&old),reinterpret_cast<const U8*>(&old)+sizeof old);
    patch.after.assign(reinterpret_cast<const U8*>(&hook),reinterpret_cast<const U8*>(&hook)+sizeof hook);
    patches.push_back(std::move(patch));
    return true;
}
} // namespace kill_stack
