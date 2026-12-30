// Inside ability_reroll, after the native item, eligibility and merchant helpers.
namespace gear {
namespace src=once::equipment;
using src::Item;
using src::Entry;
using src::Context;
using src::Record;
using src::Recipe;
constexpr UP Generate=0x56ABB0, Release=0x56AB40, GetRandom=0x6AF4F0;
constexpr UP Relay=0xFFB0, End=0xFFD0; // two relays after AbilityReroll. Core protects the entire page RX.

// 6AF4F0 normally returns [3C13258]+50. The seven isolated call sites only use
// its virtual slot +8 (F561D0 float, F56390 inclusive int). Leave those transforms,
// the selectors and the optional IndependentAffinity hooks completely native.
struct Random {
    const UP* vt;
    std::uint64_t s;
    U32 draws{};
};
inline U32 __fastcall Next(Random* r) noexcept {
    ++r->draws;
    auto x=(r->s+=0x9e3779b97f4a7c15ULL);
    x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;
    x=(x^(x>>27))*0x94d049bb133111ebULL;
    return U32((x^(x>>31))>>32);
}
inline const UP randomVt[]={0,reinterpret_cast<UP>(&Next)};
inline thread_local Random* stream{};
inline UP __fastcall RandomForLot() noexcept {
    return stream?reinterpret_cast<UP>(stream):Fn<UP(__fastcall*)()>(GetRandom)();
}
// 56B010 increments a cumulative-drop counter. The two lot loops also reset
// counters. All three writes go to 5E79F0, whose normal Core hook stays in place.
inline UP __fastcall Counter(void* manager,const U32* id,bool value,const void* info,bool a,bool b) {
    if (stream) return 0;
    return Fn<reward_eligibility::SetterFn>(reward_eligibility::setterRva)(manager,id,value,info,a,b);
}
struct Call {U32 site; U8 bytes[5]; UP relay;};
constexpr Call calls[]={
    {0x568ADE,{0xE8,0x0D,0x6A,0x14,0x00},Relay},
    {0x569AD3,{0xE8,0x18,0x5A,0x14,0x00},Relay},
    {0xE798DA,{0xE8,0x11,0x5C,0x83,0xFF},Relay},
    {0xE8679B,{0xE8,0x50,0x8D,0x82,0xFF},Relay},
    {0xE74C92,{0xE8,0x59,0xA8,0x83,0xFF},Relay},
    {0xE6EE5D,{0xE8,0x8E,0x06,0x84,0xFF},Relay},
    {0xE7B156,{0xE8,0x95,0x43,0x83,0xFF},Relay},
    {0x56B151,{0xE8,0x9A,0xC8,0x07,0x00},Relay+16},
    {0x56903F,{0xE8,0xAC,0xE9,0x07,0x00},Relay+16},
    {0x56A02F,{0xE8,0xBC,0xD9,0x07,0x00},Relay+16}
};
struct Guard {UP rva; U8 n,bytes[12];};
constexpr Guard guards[]={
    {Generate,10,{0x80,0x3D,0x95,0x5F,0x6A,0x03,0x00,0x49,0x8B,0xC1}},
    {Release,9,{0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0xD9}},
    {GetRandom,12,{0x48,0x8B,0x05,0x61,0x3D,0x56,0x03,0x48,0x83,0xC0,0x50,0xC3}},
    {0xF561D0,10,{0x48,0x83,0xEC,0x28,0x48,0x8B,0x01,0xFF,0x50,0x08}},
    {0xF56390,10,{0x40,0x53,0x48,0x83,0xEC,0x20,0x8B,0xDA,0x85,0xD2}},
    {0x568E58,5,{0xE8,0xB3,0x29,0x00,0x00}},
    {0x569E48,5,{0xE8,0xC3,0x19,0x00,0x00}},
    {0x56B8F0,5,{0xE8,0x8B,0x90,0x90,0x00}},
    {0xE74980,10,{0x48,0x89,0x5C,0x24,8,0x48,0x89,0x6C,0x24,0x10}},
    {0xE74A10,7,{0x48,0x89,0x5C,0x24,0x18,0x55,0x56}},
    {0x56B010,9,{0x41,0x56,0x48,0x83,0xEC,0x50,0x83,0x39,0}},
};
inline UP relayPage{};
inline void Install(U8* memory,UP start,std::vector<Patch>& patches) {
    for (const auto& g:guards) if (!ExactGuard(g.rva,g.bytes,g.n)) {
        Log("ABILITY_EQUIP_DISABLED|guard=%llX|cards_only",static_cast<unsigned long long>(g.rva));return;
    }
    Code random,flag;
    random.absolute(reinterpret_cast<UP>(&RandomForLot));flag.absolute(reinterpret_cast<UP>(&Counter));
    if (random.b.size()>16 || flag.b.size()>16 || !std::all_of(memory+Relay,memory+End,[](U8 c){return !c;})) {
        Log("ABILITY_EQUIP_DISABLED|relay|cards_only");return;
    }
    std::vector<Patch> pending;
    for (const auto& c:calls) {
        auto p=JumpPatch(imageBase+c.site,c.bytes,5,start+c.relay);
        if (!p.address || !ExactGuard(c.site,c.bytes,5)) {Log("ABILITY_EQUIP_DISABLED|site=%X|cards_only",c.site);return;}
        p.after[0]=0xE8;pending.push_back(p);
    }
    memcpy(memory+Relay,random.b.data(),random.b.size());
    memcpy(memory+Relay+16,flag.b.data(),flag.b.size());
    patches.insert(patches.end(),pending.begin(),pending.end());
    relayPage=start;src::installed=true;
    Log("ABILITY_EQUIP_READY|generator=56ABB0|private_rng=7|no_counter=3");
}
inline bool Live() noexcept {
    if (!src::installed || !relayPage) return false;
    for (const auto& c:calls) {
        const UP pc=imageBase+c.site;
        if (Read<U8>(pc)!=0xE8 || pc+5+static_cast<std::intptr_t>(Read<std::int32_t>(pc+1))!=relayPage+c.relay) return false;
    }
    return true;
}
struct Changes {
    Record origin[3]{};
    Item next[3]{};
    U32 oldFlags[3]{}, newFlags[3]{}, weapons{}, changed{}, attempts{}, lot{};
    const char* reason="no_origin";
};
inline bool Matches(UP item,U32 id,const Item& expected) noexcept {
    return Read<U32>(item+0x5C)==id && Read<U32>(item+0x54)==expected.id && src::Same(Read<Item>(item+0xB0),expected);
}
inline bool Current(UP node,const Changes& c,U32 i,bool after) noexcept {
    return src::Same(Read<Item>(node+0x28),after?c.next[i]:c.origin[i].last) &&
        (Read<U8>(node+0xCA)&31u)==(after?c.newFlags[i]:c.oldFlags[i]);
}
inline bool Replace(UP node,const Changes& c,U32 i,bool undo) noexcept {
    const Item& before=undo?c.next[i]:c.origin[i].last;
    const Item& after=undo?c.origin[i].last:c.next[i];
    if (!Current(node,c,i,undo)) return false;
    auto* ptr=reinterpret_cast<volatile LONG*>(node+0x28);
    if (InterlockedCompareExchange(ptr,LONG(after.id),LONG(before.id))!=LONG(before.id)) return false;
    // The record is owned by this menu transaction. Do not replace its quantity,
    // durability, index, event flags, owner bits, drop coordinates or handle.
    memcpy(reinterpret_cast<void*>(node+0x2C),reinterpret_cast<const U8*>(&after)+4,sizeof(Item)-4);
    const U32 bits=undo?c.oldFlags[i]:c.newFlags[i];
    auto* flags=reinterpret_cast<volatile short*>(node+0xCA);
    short was=*flags;
    for (;;) {
        const short changed=static_cast<short>((U32(was)&~31u)|bits);
        const short seen=InterlockedCompareExchange16(flags,changed,was);
        if (seen==was) break;
        was=seen;
    }
    return true;
}
// Only an already rerolled, networked guest weapon changes 2C/0B.
// The game sends the initial request at 57592F and retries at 58257B.
// Keep its sequence, authority check, queue, conversion, broadcast and cleanup.
// Never spawn, collect or remove an item here.
namespace place {
namespace peers=relic_sys::peers;
namespace party=sinner_invasion::coop;
using Id=std::uint64_t;
constexpr UP SendRva=0xDF2550,ReadRva=0xDF1DE0,Session=0x3C21EC8;
constexpr U32 Channel=0x2C, Prefix=7, ItemBytes=0x44; // 6C1540 serializes [00,44), not the final 4 bytes.
struct Packet {
    U8 prefix[Prefix], version;
    U32 run,serial,original;
    U8 ordinal,flags,slot,tag;
    U8 weapon[ItemBytes];
};
static_assert(sizeof(Packet)==92 && offsetof(Packet,weapon)==24);
inline U32 Handle(const U8* p) noexcept {U32 id{};memcpy(&id,p+3,sizeof id);return id;}
inline bool Network(U32 id) noexcept {return (id&31u)==18||(id&31u)==19;}
inline int Mode() noexcept {
    const UP session=Read<UP>(imageBase+Session);
    return session?Read<int>(session+0xC,-1):-1;
}
inline U32 Signature(const Item& it) noexcept {
    return peers::Hash(&it,ItemBytes);
}
// Only enable a weapon roll after the current owner has advertised support in
// this run. Old hosts still get ordinary seven-byte requests and cards reroll.
inline U32 ActiveRun() noexcept {
    const auto owner=party::party.owner;
    const U32 run=save::PublishedRun();
    if(!peers::placeReady||!owner||owner==party::party.self||!run||!party::party.lobby||
       party::party.lobby!=peers::s.lobby||!party::Member(owner)||Mode()!=6)return 0;
    const ULONGLONG now=GetTickCount64();bool ok=false;
    AcquireSRWLockShared(&peers::lock);
    for(U32 k=0;k<peers::mateN;++k){
        const auto& m=peers::mates[k];
        if(m.steam==owner&&m.run==run&&m.placeV1&&m.at&&now>=m.at&&now-m.at<=peers::StaleMs)ok=true;
    }
    ReleaseSRWLockShared(&peers::lock);
    return ok?run:0;
}
inline bool Encode(const U8* p,UP n,UP player,U32 slot,Packet& out) noexcept {
    const U32 handle=Handle(p);
    if(!Network(handle)||!n||handle!=Read<U32>(n+0x78)||Read<U8>(n+0x20)!=1||
       Read<std::uint16_t>(n+0x70)!=1||slot<2||slot>6||once::Owner(n)!=object_choice_split::Fold(slot))return false;
    Record rec{};
    if(!src::Find(n,player,slot,rec)||!rec.placeRun||!src::Weapon(rec.last.id))return false;
    memcpy(out.prefix,p,Prefix);out.version=peers::PlaceVersion;
    out.run=rec.placeRun;out.serial=rec.serial;out.original=rec.placeOriginal;
    out.ordinal=U8(rec.ordinal);out.flags=Read<U8>(n+0xCA)&31u;out.slot=U8(slot);out.tag=0xA7;
    memcpy(out.weapon,&rec.last,ItemBytes);
    return true;
}
using SendFn=UP(__fastcall*)(UP,U32,const U8*,U32);
inline UP __fastcall Send(UP session,U32 type,const U8* p,U32 size) {
    Packet msg{};
    if(type==Channel&&size==Prefix&&p&&*p==11&&Network(Handle(p))){
        const UP mgr=Read<UP>(imageBase+reward_eligibility::pending_rewards::itemManager);
        const UP n=mgr?weapon_sell::NodeOf(mgr,Handle(p)):0;
        if(Encode(p,n,LocalPlayer(),LocalSlot(LocalData()),msg)){
            Log("ABILITY_PLACE_SEND|handle=%08x|serial=%08x|bytes=%u",Handle(p),msg.serial,U32(sizeof msg));
            return Fn<SendFn>(SendRva)(session,type,reinterpret_cast<const U8*>(&msg),sizeof msg);
        }
    }
    return Fn<SendFn>(SendRva)(session,type,p,size);
}
// No writes while decoding. Discard any prior extension on *every* native
// read, including an empty one or a retry rejected by the sequence window.
struct Pending {Packet msg{};Id from{};bool active{};};
inline thread_local Pending pending{};
inline U32 Decode(U32 type,const U8* p,U32 n,Id sender,int mode) noexcept {
    pending={};
    if(type!=Channel||!p||n!=sizeof(Packet)||*p!=11)return n;
    Packet msg{};memcpy(&msg,p,sizeof msg);
    if(mode!=3||msg.version!=peers::PlaceVersion||msg.tag!=0xA7||!sender||!msg.run||
       !Network(Handle(p))||!msg.serial||msg.ordinal>=3||msg.flags>31||msg.slot<2||msg.slot>6)
        return n; // native 57DBD6 rejects trailing bytes, cannot place the stale weapon
    pending={msg,sender,true};
    return Prefix;
}
using ReadFn=U32(__fastcall*)(UP,U32,U8*,U32,UP);
inline U32 __fastcall Receive(UP session,U32 type,U8* p,U32 capacity,UP sender) {
    const U32 n=Fn<ReadFn>(ReadRva)(session,type,p,capacity,sender);
    if(n!=sizeof(Packet)||n>capacity||!p||*p!=11){pending.active=false;return n;}
    return Decode(type,p,n,Read<Id>(sender),Mode());
}
// DF1E78 reports session-record +10 (sender), not the claimed slot in the payload.
inline U32 SenderSlot(Id from) noexcept {
    namespace SN=sinner_native;
    if(!from||party::party.owner!=party::party.self||from==party::party.self||
       !party::Member(from)||!SN::RosterAbi())return 0;
    const UP world=SN::World();if(!world)return 0;
    UP actors[6]{};const U32 count=SN::Teammates(world,actors,6);
    for(U32 i=0;i<count;++i)if(SN::SteamOf(actors[i])==from){
        const UP data=Read<UP>(actors[i]+0x5A0);
        return data?Read<U32>(data+8):0;
    }
    return 0;
}
template<class Exists>
inline bool Apply(const Packet& msg,UP node,U32 handle,U32 run,U32 slot,Exists exists) noexcept {
    if(!node||slot<2||slot>6||slot!=msg.slot||!run||run!=msg.run||
       !Network(handle)||Handle(msg.prefix)!=handle||Read<U32>(node+0x78)!=handle||
       Read<U32>(node+0x7C)!=msg.serial||Read<U8>(node+0xC9)!=msg.ordinal||
       Read<U8>(node+0x20)!=1||Read<std::uint16_t>(node+0x70)!=1||
       once::Owner(node)!=object_choice_split::Fold(slot)||
       (Read<std::uint16_t>(node+0xCA)&0x4040)!=0x4040)return false;
    if((handle&31u)==19&&object_choice_split::Variant(node)==3&&object_choice_split::Recipient3(node)!=slot)return false;
    Changes c{};
    auto& old=c.origin[0].last;old=Read<Item>(node+0x28);
    if(!src::Weapon(old.id)||Signature(old)!=msg.original)return false;
    c.next[0]=old;memcpy(&c.next[0],msg.weapon,ItemBytes);
    if(!src::Weapon(c.next[0].id)||!exists(c.next[0].id))return false;
    c.oldFlags[0]=Read<U8>(node+0xCA)&31u;c.newFlags[0]=msg.flags;
    return Replace(node,c,0,false);
}
// Reached only after the native sequence, kind and authority checks. Returning
// zero here retains the record (57DC5B) and never sends a second placement.
inline UP __fastcall Lookup(UP mgr,U32 handle) {
    const Pending request=pending;pending.active=false;
    const UP n=Fn<UP(__fastcall*)(UP,U32)>(private_menu_abi::lookupRva)(mgr,handle);
    if(!request.active)return n;
    const auto& m=request.msg;
    bool ok=false;
    __try {
        if(Mode()==3&&mgr==Read<UP>(imageBase+reward_eligibility::pending_rewards::itemManager))
            ok=Apply(m,n,handle,save::PublishedRun(),SenderSlot(request.from),
                     [](U32 id) noexcept {return weapon_sell::Rarity(id)>=0;});
    } __except(EXCEPTION_EXECUTE_HANDLER) {ok=false;}
    Log("ABILITY_PLACE_HOST|handle=%08x|serial=%08x|accepted=%u|weapon=%u",handle,m.serial,unsigned(ok),ok?Read<U32>(n+0x28):0u);
    return ok?n:0;
}
constexpr UP RelayStart=0xB00,RelayEnd=RelayStart+48;
struct Link {U32 site;U8 bytes[5];U32 index;};
constexpr Link links[]={
    {0x57592F,{0xE8,0x1C,0xCC,0x87,0},0},{0x58257B,{0xE8,0xD0,0xFF,0x86,0},0},
    {0x57D724,{0xE8,0xB7,0x46,0x87,0},1},{0x57DC53,{0xE8,0x28,0x4A,0,0},2}
};
constexpr Guard context[]={
    {0x575922,9,{0x41,0xB9,7,0,0,0,0x4C,0x8B,0xC6}},
    {0x58256E,9,{0x41,0xB9,7,0,0,0,0x4D,0x8B,0xC6}},
    {0x57DBD2,10,{0x89,0x54,0x24,0x38,0x0F,0x85,0xF4,0xFA,0xFF,0xFF}},
    {0x57DC47,6,{0x83,0x78,0x0C,0x03,0x75,0x3E}},
    {0x57DC58,9,{0x48,0x85,0xC0,0x0F,0x84,0x6F,0xFA,0xFF,0xFF}}
};
inline bool Install(U8* page,UP base,std::vector<Patch>& patches) {
    if(!std::all_of(page+RelayStart,page+RelayEnd,[](U8 b){return !b;}))return false;
    for(const auto& g:context)if(!ExactGuard(g.rva,g.bytes,g.n))return false;
    for(const auto& g:weapon_sell::kGuards)if((g.rva==weapon_sell::WeaponRowRva||
        g.rva==weapon_sell::WeaponWrapRva)&&!ExactGuard(g.rva,g.b,g.n))return false;
    std::vector<Patch> plan;
    for(const auto& link:links){
        if(!ExactGuard(link.site,link.bytes,5))return false;
        auto p=JumpPatch(imageBase+link.site,link.bytes,5,base+RelayStart+link.index*16);
        if(!p.address)return false;p.after[0]=0xE8;plan.push_back(p);
    }
    const UP target[]={reinterpret_cast<UP>(&Send),reinterpret_cast<UP>(&Receive),reinterpret_cast<UP>(&Lookup)};
    for(unsigned i=0;i<std::size(target);++i){
        Code c;c.absolute(target[i]);memcpy(page+RelayStart+i*16,c.b.data(),c.b.size());
    }
    patches.insert(patches.end(),plan.begin(),plan.end());
    return true;
}
} // namespace place

inline void Accept(const Changes& c,const U32* ids) noexcept {
    for (U32 i=0;i<3;++i) if (c.changed&(1u<<i)) {
        Record rec=c.origin[i];rec.last=c.next[i];src::Remember(rec);
        // Preserve the original timestamp. Never release or re-broadcast an orb.
        AcquireSRWLockExclusive(&weapon_sell::madeLock);
        if (auto* stamp=weapon_sell::FindMade(ids[i]);stamp && !stamp->ours && stamp->key.item==c.origin[i].last.id)
            stamp->key.item=c.next[i].id;
        ReleaseSRWLockExclusive(&weapon_sell::madeLock);
    }
}
inline bool Compatible(const Recipe& a,const Recipe& b) noexcept {
    return a.header.lot==b.header.lot && a.header.map==b.header.map && a.header.luck==b.header.luck &&
        a.header.cls==b.header.cls && a.header.discovery==b.header.discovery && a.count==b.count &&
        a.schools==b.schools && a.variant==b.variant;
}
inline U32 Display(const Entry& e) noexcept {
    return (e.grade&15u)|((e.item.bytes[2]&2u)?16u:0u);
}
// Each attempt is one complete native lot, preserving the common exclusion
// vector and nested tables. Never combine weapons from unrelated attempts.
inline unsigned Consider(const Context& ctx,Changes& c,unsigned best) noexcept {
    if (!ctx.entries) return best;
    U32 fresh=0, effects=0, flags[3]{};
    Item items[3]{};
    for (U32 i=0;i<3;++i) if (c.weapons&(1u<<i)) {
        const auto& rec=c.origin[i];
        if (!rec.node || rec.ordinal>=ctx.count) continue;
        const Entry& e=ctx.entries[rec.ordinal];
        if (e.count!=1 || e.quantity!=1 || !src::Weapon(e.item.id)) continue;
        const auto& old=rec.last;
        const U32 base=src::Base(e.item.id);
        bool duplicate=false;
        for (U32 j=0;j<3;++j) if (i!=j && (c.weapons&(1u<<j))) {
            if (base==src::Base(c.origin[j].last.id) || base==src::Base(items[j].id)) duplicate=true;
        }
        if (duplicate) continue;
        if (base!=src::Base(old.id)) ++fresh;
        else if (!src::SameRoll(old,e.item)) ++effects;
        else continue;
        items[i]=e.item;flags[i]=Display(e);
    }
    const unsigned score=fresh*4+effects;
    if (score<=best) return best;
    c.changed=0;
    for (U32 i=0;i<3;++i) if (items[i].id) {
        c.next[i]=items[i];c.newFlags[i]=flags[i];c.changed|=1u<<i;
    }
    return score;
}
inline void RollNative(const once::Group& g,const Recipe& recipe,U32 wanted,U32 seed,Changes& c) noexcept {
    namespace re=reward_eligibility;
    auto* prevDraw=once::draw;
    const auto pending=re::pending_rewards::state;
    const UP prev=re::recipient;
    const U32 oldLot=re::generationLot;
    Random rng{randomVt,(std::uint64_t(seed)<<32)|recipe.header.lot};
    school_odds::Frame school{};
    bool applied=false;
    Context ctx{};
    unsigned best=0;
    __try {
        re::recipient=g.me.player;re::generationLot=recipe.header.lot;once::draw=nullptr;
        re::pending_rewards::Collect(g.me.player,g.nodes,g.count);
        if (recipe.schools) {
            school_odds::Apply(g.me.player,true,[&](U32 effect){return (school_odds::EffectBit(effect)&recipe.schools)!=0;},
                               recipe.header.lot,school);
            applied=true;
            if (!school.appliedMask) {c.reason="school_unavailable";return;}
        }
        c.reason="no_alternative";
        for (unsigned attempt=0;attempt<16 && best<wanted*4;++attempt) {
            ctx.header=recipe.header;
            ++c.attempts;
            const U32 before=rng.draws;
            stream=&rng;
            // 576B3E and 581CF1 both call 56ABB0(ctx,0,true,nullptr,-1).
            // The generator discards any previous output on entry. Never call
            // 5769D0/581B20: they allocate ids, insert and broadcast the drops.
            Fn<re::GenerateFn>(Generate)(&ctx,0,true,nullptr,-1);
            stream=nullptr;
            if (before==rng.draws) {c.reason="no_roll";break;}
            if (ctx.count!=recipe.count) continue;
            best=Consider(ctx,c,best);
        }
        if (best) c.reason=best==wanted*4?"fresh":"limited";
    } __finally {
        stream=nullptr;
        once::draw=prevDraw;re::recipient=prev;re::generationLot=oldLot;re::pending_rewards::state=pending;
        if (applied) school_odds::Restore(school);
        if (ctx.entries) Fn<void(__fastcall*)(Context*)>(Release)(&ctx);
    }
}
inline void PrepareRoll(UP m,const once::Group& g,U32 cards,const U32* packed,U32 seed,Changes& c) noexcept {
    if (!cards) return;
    Recipe recipe{};
    U32 wanted=0,ordinals=0;
    for (U32 i=0;i<g.count;++i) {
        const UP n=g.nodes[i];
        if ((cards&(1u<<i)) || !src::Weapon(packed[i]) || Read<U8>(n+0x20)!=1 ||
            Read<std::uint16_t>(n+0x70)!=1) continue;
        c.weapons|=1u<<i;
        auto& rec=c.origin[i];
        rec.last=Read<Item>(n+0x28);
        if (!Matches(View(m,i)+0x10,Read<U32>(n+0x78),rec.last)) {c.reason="view_unverified";continue;}
        if (!src::Find(n,g.me.player,g.me.slot,rec)) continue;
        if (rec.recipe.count!=g.count || rec.ordinal>=g.count || (ordinals&(1u<<rec.ordinal)) ||
            (wanted && !Compatible(recipe,rec.recipe))) {c.reason="inconsistent_origin";return;}
        recipe=rec.recipe;ordinals|=1u<<rec.ordinal;
        c.lot=recipe.header.lot;
        c.oldFlags[i]=Read<U8>(n+0xCA)&31u;
        ++wanted;
    }
    if (!c.weapons) return;
    if(g.network&&(g.me.slot!=1||place::Mode()==6)){
        const U32 run=place::ActiveRun();
        if(!run||g.me.slot<2){c.reason="host_cards_only";return;}
        for(auto& rec:c.origin)if(rec.node){
            if(rec.placeRun&&rec.placeRun!=run){c.reason="different_run";return;}
            if(!rec.placeRun){rec.placeRun=run;rec.placeOriginal=place::Signature(rec.last);}
        }
    }
    if (!Live()) {c.reason="guard";return;}
    if (!wanted) return; // a foreign generation has no verifiable recipe
    if (Read<U8>(imageBase+0x3C10B4C)!=recipe.variant) {c.reason="generation_variant";return;}
    if (stream || src::generating || !TryAcquireSRWLockExclusive(&src::weightsLock)) {c.reason="busy";return;}
    __try {
        __try {RollNative(g,recipe,wanted,seed,c);}
        __finally {ReleaseSRWLockExclusive(&src::weightsLock);}
    } __except(EXCEPTION_EXECUTE_HANDLER) {c.changed=0;c.reason="generator_fault";}
}
inline void Describe(const Changes& c,char (&out)[512]) noexcept {
    if (!c.weapons) return;
    int pos=sprintf_s(out,"|equipment=%s|full_lot=%u|attempts=%u",c.reason,c.lot,c.attempts);
    for (U32 i=0;i<3 && pos>=0;++i) if (c.weapons&(1u<<i)) {
        const auto& a=c.origin[i].last;
        const auto& b=(c.changed&(1u<<i))?c.next[i]:a;
        const int n=sprintf_s(out+pos,sizeof out-size_t(pos),"|w%u=%u/%u/%d/%d,%d,%d->%u/%u/%d/%d,%d,%d",
            i+1,a.id,src::Affinity(a.id),int(a.art),int(a.effects[0]),int(a.effects[1]),int(a.effects[2]),
            b.id,src::Affinity(b.id),int(b.art),int(b.effects[0]),int(b.effects[1]),int(b.effects[2]));
        if (n<0) break;
        pos+=n;
    }
}
} // namespace gear
