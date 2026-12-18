#pragma once
#include "ResolveHitRecovery.h"
// The private variant restores only Malenia's existing consumer. Other resolve
// resource mechanics keep their current owners and behavior.
namespace resolve_malenia {
void Tick(UP player,std::uint64_t now) noexcept {
 if(!player||player!=LocalPlayer())return;
 const UP modules=Read<UP>(player+0x1B8),health=Read<UP>(modules);
 if(!modules||!health)return;
 const int hp=Read<int>(health+0x140,-1),maximum=Read<int>(health+0x144,-1);
 if(hp<=0||maximum<=0||hp>maximum||!resolve_hit::Take(player,now))return;
 __try {
  Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),8979011,false);
  resolve_hit::Committed(now);
  Log("RESOLVE_DIRECT_HIT_HEAL|percent=3|interval_ms=700|private_ability_attacks_excluded");
 }__except(EXCEPTION_EXECUTE_HANDLER){Log("RESOLVE_DIRECT_HIT_HEAL_FAILED|native_apply_fault|no_commit");}
}
}
