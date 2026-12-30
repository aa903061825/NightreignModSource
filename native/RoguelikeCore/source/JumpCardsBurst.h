#pragma once
// 落叶丹恩的盟誓: the shockwave where a character skill hit (; JumpCards.inc Burst). A bullet of the player's own: the game sends it to the others.
namespace relic_sys::jump_cards {
bool EmitBurst(UP p,U32 behavior,const Vec& at) noexcept {
    if(!p||!player_clone::AbiOk())return false;
    __try{return player_clone::EmitAsPlayer(p,behavior,{at.x,at.y,at.z,1.f},{0.f,sinner_native::Yaw(p),0.f,1.f},player_clone::kSourceNone,nullptr,true);}   // true: the row's own damage, as when a SpEffect fires it
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
} // namespace relic_sys::jump_cards
