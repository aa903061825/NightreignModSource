// Local cast receipts. Party state is updated on the game thread, before Receive.
namespace ph {
using Id=std::uint64_t;
using Party=peers::C::PartyV1;
namespace N=sinner_native;
constexpr U32 ClearMeters[]={604001,604003,604005,604007,604009,604011,604013};
struct Window {
    Id epoch{},bits{};U32 high{};
    bool Accept(Id connection,U32 seq) noexcept {
        if(!seq||!connection||connection<epoch)return false;
        if(epoch!=connection){epoch=connection;bits=0;high=0;}
        if(seq>high){const U32 d=seq-high;bits=d>=64?0:bits<<d;high=seq;}
        const U32 d=high-seq;if(d>=64||((bits>>d)&1))return false;
        bits|=Id(1)<<d;return true;
    }
};
struct Peer { Id steam{};Window events[3]{}; };
inline Peer members[6]{};
inline Id lobby{},meId{},epoch{};
inline U32 serial{},map{},run{},generation{};
inline void Reset() noexcept {
    for(auto& m:members)m={};
    serial=0;epoch=(std::max)(epoch+1,Id(GetTickCount64()));
}
inline void Alone() noexcept {
    if(lobby){Reset();lobby=meId=0;}
}
inline void Network(const Party& p,ULONGLONG) noexcept {
    const U32 loc=ReadRewardMap(),game=peers::s.run,gen=ability_roots::session.load();
    if(lobby!=p.lobby||meId!=p.self||loc!=map||run!=game||generation!=gen){
        Reset();map=loc;run=game;generation=gen;lobby=p.lobby;meId=p.self;
    }
    for(auto& m:members)if(m.steam&&!peers::C::Member(m.steam))m={};
}
inline Peer* Source(Id steam) noexcept {
    Peer* free=nullptr;
    for(auto& m:members){if(m.steam==steam)return &m;if(!m.steam)free=&m;}
    if(free)free->steam=steam;
    return free;
}
inline bool Standing(UP p) noexcept {return p&&Live(p)&&Read<U8>(p+0x710,255)==0;}
inline UP Mate(Id steam) noexcept {
    if(!steam||steam==meId||!peers::C::Member(steam)||!N::RosterAbi())return 0;
    const UP world=N::World();if(!world)return 0;
    UP found[6]{};const U32 k=N::Teammates(world,found,6);
    for(U32 i=0;i<k&&i<6;++i)if(found[i]&&N::SteamOf(found[i])==steam)return found[i];
    return 0;
}
inline bool Near(UP a,UP b,float radius) noexcept {
    if(a==b||!Standing(a)||!Standing(b))return false;
    fate_signals::Position x{},y{};
    return fate_signals::GetPosition(a,x)&&fate_signals::GetPosition(b,y)&&
      fate_signals::Valid(x)&&fate_signals::Valid(y)&&fate_signals::Distance2(x,y)<=radius*radius;
}
struct Message {peers::Head h{};U32 kind{},map{},run{};Id target{},connection{};};
inline void Broadcast(UP actor,U32 kind) noexcept {
    const auto& p=peers::C::party;
    if(!Standing(actor)||p.count<2||!p.self||!p.lobby||p.lobby!=peers::s.lobby||!peers::s.net.Ready())return;
    Network(p,GetTickCount64());if(!map)return;
    if(serial==UINT_MAX){++epoch;serial=0;}
    Message m{peers::Make(kind==2?peers::TPlayerHero:peers::TAncestral,p,++serial),kind,map,run,0,epoch};
    for(U32 j=0;j<p.count&&j<6;++j){
        auto id=p.members[j];if(!id||id==p.self||std::find(p.members,p.members+j,id)!=p.members+j)continue;
        if(Near(actor,Mate(id),kind==2?30.f:10.f)){m.target=id;peers::s.net.Send(id,&m,sizeof m);}
    }
}
inline bool Receipt(Id from,const U8* buf,int n,bool scourge,U32& kind) noexcept {
    if(!buf||n!=int(sizeof(Message)))return false;
    Message m{};memcpy(&m,buf,sizeof m);
    const auto& p=peers::C::party;
    Network(p,GetTickCount64());
    if(!lobby||!meId||m.target!=meId||m.h.self!=from||m.h.lobby!=lobby||m.kind>2||
       (m.kind==2)!=scourge||!map||m.map!=map||m.run!=run||
       m.h.type!=(scourge?peers::TPlayerHero:peers::TAncestral))return false;
    const UP actor=Mate(from);
    if(!Near(LocalPlayer(),actor,scourge?30.f:10.f))return false;
    if(scourge&&Read<U8>(Read<UP>(actor+0x5a0)+0xc7)!=6)return false;
    auto* src=Source(from);kind=m.kind;
    return src&&src->events[kind].Accept(m.connection,m.h.seq);
}
inline void Cleanse(UP p) noexcept {
    for(U32 id:ClearMeters)Apply(p,id,"scourge-clear",true);
    Apply(p,8975109,"scourge",true);
}
inline void Cast(UP p) noexcept {
    if(Standing(p)&&Read<U8>(Read<UP>(p+0x5a0)+0xc7)==6&&Has(p,8975100)){
        Cleanse(p);Broadcast(p,2);
    }
}
inline bool Take(Id from,const U8* buf,int n,ULONGLONG) noexcept {
    U32 k{};
    if(!Receipt(from,buf,n,true,k))return false;
    Cleanse(LocalPlayer());return true;
}
#ifdef NATIVE_SELFTEST
inline bool Test() noexcept {
    Window w{};
    return std::size(ClearMeters)==7&&!w.Accept(2,0)&&w.Accept(2,91)&&!w.Accept(2,91)&&w.Accept(2,90)
      &&!w.Accept(2,1)&&w.Accept(3,1)&&!w.Accept(2,92)&&!w.Accept(3,1);
}
#endif
} // namespace ph
