#pragma once
#include "ResolveResourcePolicy.h"
// Narrow reuse of the FourResolve HP-to-FP consumer. No new timers in HKS or
// save state; only the same live local health module is written on update.
// the same trade for 送葬者's 血祭咏唱 node while c0000.hks holds 1260163
// (the node is lit and the trance is on): 5% floor, 3 HP -> 2 FP (BloodRite).
namespace resolve_mohg {
constexpr U32 Owned=8979020,Rite=1260163;
struct State {UP player{},health{};std::uint64_t tradeAt{};bool odd{},disabled{};unsigned trades{};};
State state{},rite{};
template<class T> bool Write(State& s,UP address,T value) noexcept {
 __try{*reinterpret_cast<T*>(address)=value;return *reinterpret_cast<T*>(address)==value;}
 __except(EXCEPTION_EXECUTE_HANDLER){s.disabled=true;Log("RESOLVE_BLOOD_TRADE_WRITE_FAULT|feature_disabled");return false;}
}
template<class Policy>
void Trade(State& s,UP player,std::uint64_t now,U32 marker,int low,int high,Policy policy,const char* tag) noexcept {
 if(s.disabled||!player||player!=LocalPlayer())return;
 const UP modules=Read<UP>(player+0x1B8),health=Read<UP>(modules);
 if(!modules||!health)return;
 if(s.player!=player||s.health!=health)s={player,health,now};
 const int hp=Read<int>(health+0x140,-1),maximum=Read<int>(health+0x144,-1);
 if(!resolve_policy::ValidHp(hp,maximum))return;
 if(now<s.tradeAt){s.tradeAt=now;return;}
 if(now-s.tradeAt<500)return;
 s.tradeAt=now;
 if(!HasAbility(player,marker)){s.odd=false;return;}
 const int fp=Read<int>(health+0x150,-1),maxFp=Read<int>(health+0x154,-1);
 const auto payment=policy(hp,maximum,fp,maxFp,s.odd?high:low);
 s.odd=!s.odd;
 if(!payment.allowed||player!=LocalPlayer()||!Write<int>(s,health+0x140,hp-payment.hpCost))return;
 if(!Write<int>(s,health+0x150,fp+payment.fpGain)){Write<int>(s,health+0x140,hp);return;}
 if(++s.trades<=20||s.trades%100==0)Log("%s|hp=%d->%d|fp=%d->%d|maxFp=%d|n=%u",tag,hp,hp-payment.hpCost,fp,fp+payment.fpGain,maxFp,s.trades);
}
void Tick(UP player,std::uint64_t now) noexcept {
 Trade(state,player,now,Owned,2,3,resolve_policy::BloodTrade,"RESOLVE_BLOOD_TRADE");
 Trade(rite,player,now,Rite,4,6,resolve_policy::BloodRite,"RITE_BLOOD_TRADE");
}
}
