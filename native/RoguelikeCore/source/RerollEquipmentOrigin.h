#pragma once
// Included in reward_eligibility::once. Keep the actual factory input; the normalized
// lot in the node loses the map prefix, and a network receipt can lack the lot entirely.
namespace equipment {
struct Header {
    U32 lot;
    U8 map, pad[3];
    float luck;
    U8 mode, cls, pad2[2];
    U32 discovery;
};
struct Item {
    U32 id, art, effects[3], magic[2];
    U8 bytes[0x48-0x1C];
};
struct Entry {
    U32 flag;
    U8 grade, count, pad[2];
    Item item;
    U8 quantity, tail[7];
};
struct Context { Header header; U32 count; Entry* entries; };
static_assert(sizeof(Header)==0x14 && offsetof(Header,cls)==0xD && offsetof(Context,entries)==0x18);
static_assert(sizeof(Item)==0x48 && sizeof(Entry)==0x58 && offsetof(Entry,item)==8 && offsetof(Entry,quantity)==0x50);
inline bool Weapon(U32 id) noexcept {return id>=10000 && id<0x0FFFFFFF && id%100<=25;}
inline U32 Base(U32 id) noexcept {return id/10000;}
inline U32 Affinity(U32 id) noexcept {return id/100%100;}
inline bool Same(const Item& a,const Item& b) noexcept {return !memcmp(&a,&b,sizeof a);}
inline bool SameRoll(const Item& a,const Item& b) noexcept {
    return !memcmp(&a,&b,offsetof(Item,bytes)) && !((a.bytes[2]^b.bytes[2])&3);
}
struct Recipe {
    Header header{};
    U32 count{}, schools{};
    U8 variant{};
};
struct Capture {Recipe recipe{}; Item original[3]{};};
inline bool installed{};
inline thread_local Capture batch{};
inline SRWLOCK weightsLock=SRWLOCK_INIT;
inline thread_local unsigned generating{};
// A second roll must not see another recipient's temporary school multipliers.
// Existing generations share this gate. The menu never waits for a running generation.
inline void Enter() noexcept {if (!generating++) AcquireSRWLockShared(&weightsLock);}
inline void Leave() noexcept {if (!--generating) ReleaseSRWLockShared(&weightsLock);}
inline void CaptureResult(UP context,U32 site,U32 schools,bool standard) noexcept {
    batch={};
    if (!standard || !installed || !generated.count || !generated.slot || generated.player!=LocalPlayer() ||
        generated.slot!=LocalSlot(LocalData())) return;
    const Context ctx=Read<Context>(context);
    if (!ctx.entries || ctx.count<2 || ctx.count>3 || !ctx.header.lot || ctx.header.mode ||
        (site==Object && !ctx.header.map) || ctx.header.lot%100000000u!=generated.lot) return;
    bool mixed=false;
    for (U32 i=0;i<ctx.count;++i) {
        const Entry e=Read<Entry>(reinterpret_cast<UP>(ctx.entries)+i*sizeof(Entry));
        if (e.count==1 && e.quantity==1 && Weapon(e.item.id)) {
            batch.original[i]=e.item;
            mixed=true;
        }
    }
    if (mixed) batch.recipe={ctx.header,ctx.count,schools,Read<U8>(imageBase+0x3C10B4C)};
}
// Bind at native insertion, not by weapon family. For a locally generated client
// packet we can also recognize its exact echo by serial, source, ordinal and loadout.
struct Record {
    Recipe recipe{};
    UP node{}, source{}, player{};
    U32 serial{}, slot{}, handle{}, ordinal{}, flag{};
    Item last{};
    U32 placeRun{},placeOriginal{}; // guest only, fixed at the first committed roll
};
inline Record records[2048]{};
inline unsigned next{};
inline SRWLOCK lock=SRWLOCK_INIT;
inline void Remember(const Record& rec) noexcept {
    AcquireSRWLockExclusive(&lock);
    records[next++%std::size(records)]=rec;
    ReleaseSRWLockExclusive(&lock);
}
inline void Bind(UP packet,UP node) noexcept {
    const auto& b=batch;
    const U32 i=Read<U8>(packet+0xA9,0xFF);
    if (i>=b.recipe.count || !b.original[i].id || Read<U8>(packet)!=1 ||
        Read<U32>(packet+0xB8,~0u)%100000000u!=generated.lot ||
        !Same(b.original[i],Read<Item>(packet+8)) || generated.player!=LocalPlayer() ||
        generated.slot!=LocalSlot(LocalData())) return;
    const U32 type=Read<U32>(packet+0x58)&31u;
    if (!node && type!=18) return;
    // Object handle gains its high bits after GroupHook.
    const U32 handle=node && type!=19?Read<U32>(node+0x78):type;
    Record rec{b.recipe,node,Read<UP>(packet+0x60),generated.player,Read<U32>(packet+0x5C),
               generated.slot,handle,i,Read<U32>(packet+0x74),b.original[i]};
    if (rec.source && rec.serial) Remember(rec);
}
inline bool Find(UP node,UP player,U32 slot,Record& out) noexcept {
    const U32 serial=Read<U32>(node+0x7C), handle=Read<U32>(node+0x78);
    const U32 index=Read<U8>(node+0xC9), flag=Read<U32>(node+0x94);
    const UP src=Read<UP>(node+0x80);
    const Item item=Read<Item>(node+0x28);
    bool found=false;
    AcquireSRWLockShared(&lock);
    for (unsigned k=0;k<std::size(records);++k) {
        const auto& r=records[(next-1-k)%std::size(records)];
        if (r.serial!=serial || r.player!=player || r.slot!=slot || r.source!=src ||
            r.ordinal!=index || r.flag!=flag || (r.node && r.node!=node) ||
            r.handle!=((!r.node || (handle&31u)==19)?handle&31u:handle)) continue;
        if (r.node?Same(r.last,item):SameRoll(r.last,item)) {
            out=r;out.node=node;out.last=item;
            if (!r.node) out.handle=handle;
            found=true;
        }
        break;
    }
    ReleaseSRWLockShared(&lock);
    return found;
}
} // namespace equipment
