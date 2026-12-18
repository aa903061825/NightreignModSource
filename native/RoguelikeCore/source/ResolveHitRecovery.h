#pragma once
#include "ResolveHitExclusions.generated.h"
namespace resolve_hit {
struct Hit {UP player{},data{};std::uint64_t at{};U32 attack{},domain{};};
std::atomic_flag gate=ATOMIC_FLAG_INIT;
Hit pending{};
UP healedPlayer{},healedData{};
std::uint64_t healedAt{};
bool hadHeal{};
inline bool Eligible(U32 attack,U32 domain,U32 flags) noexcept {
 return attack>0&&domain<2&&!(flags&5u)&&!AbilityAttack(attack);
}
// Called after the existing provider has proved a local-owned direct hit and
// a stable native target settlement (including full guards). Never consume the damage meter's queues.
void Observe(UP actor,U32 attack,U32 domain,U32 flags,std::uint64_t at) noexcept {
 static std::atomic<unsigned> reports{};
 if(actor&&actor==LocalPlayer()&&reports.fetch_add(1,std::memory_order_relaxed)<32)
  Log("RESOLVE_HIT_SOURCE|attack=%u|domain=%u|flags=%u|ability_attack=%d|owned=%d",attack,domain,flags,AbilityAttack(attack)?1:0,HasAbility(actor,8979010)?1:0);
 if(!Eligible(attack,domain,flags)||!actor||actor!=LocalPlayer()||!HasAbility(actor,8979010))return;
 const UP data=LocalData();if(!data)return;
 if(gate.test_and_set(std::memory_order_acquire))return;
 pending={actor,data,at,attack,domain};gate.clear(std::memory_order_release);
}
bool Take(UP actor,std::uint64_t now) noexcept {
 const UP data=LocalData();
 if(actor!=healedPlayer||data!=healedData){healedPlayer=actor;healedData=data;healedAt=0;hadHeal=false;}
 if(gate.test_and_set(std::memory_order_acquire))return false;
 const Hit hit=pending;pending={};gate.clear(std::memory_order_release);
 if(!actor||actor!=LocalPlayer()||hit.player!=actor||hit.data!=data||!hit.at||now<hit.at||now-hit.at>250)return false;
 if(hadHeal&&(hit.at<healedAt||hit.at-healedAt<700))return false;
 if(!HasAbility(actor,8979010))return false;
 return true;
}
void Committed(std::uint64_t now) noexcept {healedAt=now;hadHeal=true;}
}
