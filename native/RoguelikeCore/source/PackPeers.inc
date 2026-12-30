// RLP1, existing party and sender checks, full advertisement (including removals).
namespace packs {
#pragma pack(push,1)
struct Message { Head h; U32 n; std::uint64_t ids[pack_v1::MaxPacks]; };
#pragma pack(pop)
static_assert(sizeof(Message)==32+8*pack_v1::MaxPacks && sizeof(Message)<=kRecvMax);
struct Entry { Id steam; ULONGLONG time; Message data; };
inline Entry entries[5]{};
inline SRWLOCK gate=SRWLOCK_INIT;
inline Id lobby{};
inline ULONGLONG sent{};
inline U32 generation{},sequence{};
inline bool Contains(const C::PartyV1& p,Id id) noexcept {
    if(!id||id==p.self)return false;
    for(U32 i=0;i<p.count&&i<6;++i)if(p.members[i]==id)return true;
    return false;
}
inline void Room(const C::PartyV1& p) noexcept {
    AcquireSRWLockExclusive(&gate);
    const Id next=p.count>=2?p.lobby:0;
    if(lobby!=next){lobby=next;sent=0;}
    for(auto& e:entries)if(!lobby||e.data.h.lobby!=lobby||!Contains(p,e.steam))e={};
    ReleaseSRWLockExclusive(&gate);
}
inline Message OwnPacks(const C::PartyV1& p) noexcept {
    Message m{};m.h=Make(TPacks,p,++sequence);
    for(U32 mask=pack_v1::active.load(),i=0;mask;++i,mask>>=1)
        if((mask&1u)&&pack_v1::slots[i].desc.cardCount)m.ids[m.n++]=pack_v1::slots[i].fingerprint;
    return m;
}
inline bool ReceivePacks(const C::PartyV1& p,Id from,const U8* data,int len,ULONGLONG now) noexcept {
    if(len!=sizeof(Message)||!Contains(p,from))return false;
    Message m{};memcpy(&m,data,sizeof m);
    if(m.h.magic!=Magic||m.h.version!=Version||m.h.type!=TPacks||m.h.self!=from||m.h.lobby!=p.lobby||m.n>pack_v1::MaxPacks)return false;
    AcquireSRWLockExclusive(&gate);
    Entry* hit=nullptr;
    if(lobby&&lobby==p.lobby)for(auto& e:entries){
        if(e.steam==from){hit=&e;break;}
        if(!e.steam)hit=&e;
    }
    const bool ok=hit&&(!hit->steam||now-hit->time>StaleMs||int(m.h.seq-hit->data.h.seq)>0);
    if(ok)*hit={from,now,m};
    ReleaseSRWLockExclusive(&gate);
    return ok;
}
inline bool Match(Id steam,std::uint64_t fingerprint,ULONGLONG now) noexcept {
    if(!steam)return false;
    bool ok=false;
    AcquireSRWLockShared(&gate);
    for(const auto& e:entries)if(e.steam==steam&&e.data.h.lobby==lobby&&now-e.time<=StaleMs)
        for(U32 k=0;k<e.data.n;++k)if(e.data.ids[k]==fingerprint)ok=true;
    ReleaseSRWLockShared(&gate);
    return ok;
}
inline void Publish(const C::PartyV1& p,ULONGLONG now) noexcept {
    const U32 current=pack_v1::Generation();
    if(sent&&current==generation&&now-sent<EveryMs)return;
    const auto m=OwnPacks(p);SendAll(p,&m,sizeof m);
    sent=now;generation=current;
}
}
