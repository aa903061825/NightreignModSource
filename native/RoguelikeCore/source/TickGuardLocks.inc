// TickGuard.h: every lock the tick can take. A fault between taking and giving back would leave the next one waiting for ever.
namespace tick_guard {
struct Lock { const char* name; SRWLOCK* at; };
#define TG_LOCK(x) {#x,&x}
inline const Lock locks[]={
 TG_LOCK(::queueLock),TG_LOCK(::localRewardChainLock),TG_LOCK(ability_roots::recoveryLock),TG_LOCK(abyss_red_choice::receiptLock),TG_LOCK(abyss_core_bridge::lock),
 TG_LOCK(lottery::lock),TG_LOCK(draw_sword::lock),TG_LOCK(quest::lock),TG_LOCK(quest::jiahao::cam::orbLock),TG_LOCK(native_choice_visual::lock),
 TG_LOCK(fate_signals::lock),TG_LOCK(glint_pass::trackLock),TG_LOCK(abyss_core_flags::leaseLock),TG_LOCK(abyss_core_flags::remoteLock),TG_LOCK(style::playLock),
 TG_LOCK(reward_eligibility::once::tagsLock),TG_LOCK(reward_eligibility::once::equipment::weightsLock),TG_LOCK(reward_eligibility::once::equipment::lock),TG_LOCK(talisman_pouch::counterLock),TG_LOCK(private_trance::ownerLock),
 TG_LOCK(raider_rock::lock),TG_LOCK(raider_rock::totemLock),TG_LOCK(ironeye_poison::lock),TG_LOCK(jiahao_spawn::lock),TG_LOCK(jiahao_spawn::holdLock),
 TG_LOCK(jiahao_spawn::hawkLock),TG_LOCK(jiahao_spawn::omenLock),TG_LOCK(jiahao_spawn::perfumeLock),TG_LOCK(ironeye_triple::targetLock),
 TG_LOCK(relic_sys::rowsync::lock),TG_LOCK(relic_sys::storeLock),TG_LOCK(relic_sys::eng::ascLock),TG_LOCK(relic_sys::eng::killLock),TG_LOCK(relic_sys::items::stackLock),
 TG_LOCK(relic_sys::items::owedLock),TG_LOCK(relic_sys::peers::lock),TG_LOCK(relic_sys::hawk::sync),TG_LOCK(relic_sys::morgott::lock),TG_LOCK(relic_sys::ab10::mateLock),
 TG_LOCK(relic_sys::ab10::outLock),TG_LOCK(relic_sys::ab10::rescueLock),TG_LOCK(relic_sys::ab10::moonLock),TG_LOCK(relic_sys::runsave::saveLock),
 TG_LOCK(recluse_tree::g_resLock),TG_LOCK(recluse_tree::g_pktLock),TG_LOCK(echo_release::gate),TG_LOCK(weapon_sell::madeLock),TG_LOCK(ability_reroll::ui::lock),
 TG_LOCK(training_ground::lock),TG_LOCK(recluse_chase::lock),TG_LOCK(ironeye_triple::crit_vital::lock),TG_LOCK(beast_ride::body::gate),TG_LOCK(run_record::lock),TG_LOCK(run_record::peerLock),
};
#undef TG_LOCK
const char* Held() noexcept {
 for(const Lock& l:locks){if(!TryAcquireSRWLockExclusive(l.at))return l.name;ReleaseSRWLockExclusive(l.at);}
 return nullptr;
}
}
