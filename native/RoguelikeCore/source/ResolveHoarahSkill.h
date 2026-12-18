#pragma once
#include "ResolveResourcePolicy.h"
// Existing FourResolve skill/health ABI and payment policy. Only the local
// update thread lends one charge; native skill execution consumes it.
//
//the payment settles on events, not on a guessed delay.
//  - a skill action starts on the lease: c0000.hks NRResolveSkillSubmitted() adds Submitted while Granted is on -> paid;
//  - the action's own TAE 1001 takes the charge (charges 0) -> paid;
//  - Granted (0.35 s, outlasting the HKS input buffer of 0.3 s) runs out with neither -> the skill never came out: refund.
// The old 400 ms deadline refunded actions whose TAE 1001 comes later (Guardian whirlwind a901:510000 at 1.167 s), so the
// HP came back and the skill still played. FallbackMs only covers a Granted that was never seen.
// The receipt is consumed once read (removed again): it never lingers into the next press, so a quick second paid skill
// (Wylder's chain hook) starts its own lease and sends its own receipt.
namespace resolve_hoarah {
constexpr U32 Owned=8979030,Request=8979031,Granted=8979032,Submitted=8979033;
constexpr std::uint64_t GraceMs=100,FallbackMs=3000;
constexpr UP ReceiptRemoveRva=0x504e80;   // native SpEffect remove on [chr+0x190] (SinnerNative.h RemoveEffectRva)
struct State {UP player{},health{},skill{};std::uint64_t leaseAt{},grantGoneAt{};int escrow{};
 float previousElapsed{},total{};bool requestSeen{},disabled{},submissionSeen{},grantSeen{};};
State state{};
template<class T> bool Write(UP address,T value) noexcept {
 __try{*reinterpret_cast<T*>(address)=value;return *reinterpret_cast<T*>(address)==value;}
 __except(EXCEPTION_EXECUTE_HANDLER){state.disabled=true;Log("RESOLVE_SKILL_WRITE_FAULT|feature_disabled");return false;}
}
bool Apply(UP player,U32 id) noexcept {
 if(player!=LocalPlayer())return false;
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(id),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){state.disabled=true;return false;}
}
void ConsumeReceipt(UP player) noexcept {
 __try{const UP effects=Read<UP>(player+0x190);if(effects)Fn<bool(__fastcall*)(void*,int)>(ReceiptRemoveRva)(reinterpret_cast<void*>(effects),static_cast<int>(Submitted));}
 __except(EXCEPTION_EXECUTE_HANDLER){state.disabled=true;Log("RESOLVE_SKILL_RECEIPT_FAULT|feature_disabled");}
}
bool Refund(int hp,int maximum,std::uint64_t now,const char* why) noexcept {
 if(state.player!=LocalPlayer()||!resolve_policy::ValidHp(hp,maximum)||now<state.leaseAt)return false;
 const U8 capacity=Read<U8>(state.skill+0x21);
 const float restored=state.previousElapsed+static_cast<float>(now-state.leaseAt)/1000.F;
 const U8 naturalCharges=static_cast<U8>(std::min(static_cast<float>(capacity),std::floor(restored/state.total)));
 const float naturalElapsed=naturalCharges==capacity?0.F:std::fmod(restored,state.total);
 const int refunded=static_cast<int>(std::min(static_cast<long long>(maximum),static_cast<long long>(hp)+state.escrow));
 if(!Write<U8>(state.skill+0x20,naturalCharges)||!Write<float>(state.skill+0x24,naturalElapsed)||!Write<int>(state.health+0x140,refunded))return false;
 Log("RESOLVE_SKILL_REFUND|cost=%d|after_ms=%llu|%s",state.escrow,static_cast<unsigned long long>(now-state.leaseAt),why);state.escrow=0;return true;
}
void Tick(UP player,std::uint64_t now) noexcept {
 if(state.disabled||!player||player!=LocalPlayer())return;
 const UP modules=Read<UP>(player+0x1B8),health=Read<UP>(modules),skill=Read<UP>(modules+0x148);
 if(!modules||!health)return;
 if(state.player!=player||state.health!=health||state.skill!=skill)state={player,health,skill};
 int hp=Read<int>(health+0x140,-1);const int maximum=Read<int>(health+0x144,-1);
 if(!resolve_policy::ValidHp(hp,maximum)){state.escrow=0;return;}
 if(!skill||Read<UP>(skill)!=imageBase+0x2C142C0)return;
 const U8 capacity=Read<U8>(skill+0x21);
 U8 charges=Read<U8>(skill+0x20);
 float elapsed=Read<float>(skill+0x24,-1);const float total=Read<float>(skill+0x28,-1);
 if(capacity<1||capacity>20||charges>capacity||!std::isfinite(total)||total<=0||total>3600||!std::isfinite(elapsed)||elapsed<0||elapsed>total+.25F)return;
 // A started action owns its payment even before its TAE 1001 fires (Malenia's private action, Guardian's whirlwind).
 // The marker only acknowledges the lease; native animation still consumes the charge.
 const bool submitted=HasAbility(player,Submitted);
 if(!submitted)state.submissionSeen=false;
 if(submitted&&!state.submissionSeen){
  state.submissionSeen=true;
  if(state.escrow&&HasAbility(player,Owned)){
   Log("RESOLVE_SKILL_SUBMITTED|cost=%d|action_started|native_charge_event_retained",state.escrow);state.escrow=0;
  }
  ConsumeReceipt(player);
  if(state.disabled)return;
 }
 if(state.escrow){
  const bool granted=HasAbility(player,Granted);
  if(granted){state.grantSeen=true;state.grantGoneAt=0;}
  else if(state.grantSeen&&!state.grantGoneAt)state.grantGoneAt=now;
  const bool closed=state.grantGoneAt&&now-state.grantGoneAt>=GraceMs;
  if(charges==0){Log("RESOLVE_SKILL_COMMITTED|cost=%d",state.escrow);state.escrow=0;}
  else if(now>=state.leaseAt&&(closed||now-state.leaseAt>=FallbackMs||!HasAbility(player,Owned))){
   if(!Refund(hp,maximum,now,closed?"window_closed_no_action":"fallback_or_unowned"))return;
   hp=Read<int>(health+0x140,-1);charges=Read<U8>(skill+0x20);elapsed=Read<float>(skill+0x24,-1);
  }
 }
 const bool requested=HasAbility(player,Request);
 if(!requested)state.requestSeen=false;
 if(!requested||state.requestSeen||state.escrow||submitted)return;
 state.requestSeen=true;
 if(!HasAbility(player,Owned)||charges!=0)return;
 const auto payment=resolve_policy::SkillPayment(hp,maximum,total-elapsed,total);
 if(!payment.allowed){Log("RESOLVE_SKILL_REJECT|hp=%d|max=%d|remaining=%.4f|payment_or20percent_floor",hp,maximum,static_cast<double>(total-elapsed));return;}
 if(player!=LocalPlayer())return;
 state.previousElapsed=elapsed;state.total=total;state.leaseAt=now;state.grantSeen=false;state.grantGoneAt=0;
 if(!Write<int>(health+0x140,hp-payment.hpCost))return;
 state.escrow=payment.hpCost;
 if(!Write<float>(skill+0x24,0.F)||!Write<U8>(skill+0x20,U8{1})||!Apply(player,Granted)){
  Refund(Read<int>(health+0x140,-1),maximum,now,"lease_write_failed");return;
 }
 Log("RESOLVE_SKILL_LEASE|cost=%d|remaining=%.4f|total=%.4f",payment.hpCost,static_cast<double>(total-elapsed),static_cast<double>(total));
}
}
