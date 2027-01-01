#pragma once
// 命运武器: every stage the quest pays gives one reroll of one affix the player picks. Offered at the next grace
// touched, after its own menu; closed without a choice it waits for the grace after. The training ground has no grace: there it
// comes once the fighting stops. 放弃重随 gives one up. Included by FateWeapon.h between the run's state and Step.
#include "AffixText.generated.h"
namespace fate_weapon {
namespace offer {
namespace abi_ = fate_reroll_abi;
inline constexpr std::uint64_t ResultMs = 2600, FreshMs = 500;
struct State { bool want{}, up{}; U32 serial{}, rolled{}, rolls{}, tries{}; std::uint64_t quietAt{}, closeAt{}, fightAt{}; };   // fightAt: the last blow when it opened
inline State s{};
inline SRWLOCK lock = SRWLOCK_INIT;
inline abi_::View view{};                       // under lock
inline std::atomic<std::uint64_t> pick{}, beat{};   // serial << 32 | slot + 1; the last update while it is up
inline U32 serials{};
constexpr U32 TextOf(U32 id) noexcept {
    std::size_t lo = 0, hi = std::size(AffixTexts);
    while (lo < hi) { const std::size_t m = lo + (hi - lo) / 2; if (AffixTexts[m].id < id) lo = m + 1; else hi = m; }
    return lo < std::size(AffixTexts) && AffixTexts[lo].id == id ? AffixTexts[lo].text : id;
}
inline void Publish() noexcept {
    abi_::View v{}; v.shown = s.up ? 1u : 0u; v.serial = s.serial; v.left = run.rerolls; v.rolled = s.rolled; v.rolls = s.rolls; v.grade = Tier(run.weapon);
    if (s.up) { v.weapon = run.weapon.weapon; if (!ops.weapon(v.weapon, v.icon, v.weaponName)) v.weaponName[0] = 0; }
    if (s.up) for (U32 i = 0; i < 3; ++i) {
        v.affix[i] = run.weapon.affix[i];
        if (!ops.name(v.affix[i], v.name[i]) && v.affix[i] && v.affix[i] != ~0u) sprintf_s(v.name[i], "%u", v.affix[i]);
        if (v.affix[i] == 12550010u || v.affix[i] == 12550020u) v.locked |= 1u << i;   // TerrainFavor's Kept: the poison / madness gloves
    }
    AcquireSRWLockExclusive(&lock); v.version = view.version + 1; view = v; ReleaseSRWLockExclusive(&lock);
}
inline void Hide(const char* why) noexcept {
    if (!s.up) return;
    s.up = false; s.closeAt = 0; pick.store(0); Publish();
    Log("FATE_REROLL_CLOSED|%s|left=%u|rolled=%u", why, run.rerolls, s.rolls);
}
inline void Forget() noexcept { if (s.up) Hide("reset"); s = State{}; }
inline void Tick(UP data, std::uint64_t now, bool touched) noexcept {
    const bool tracked = run.phase == Phase::Tracking || run.phase == Phase::Finished;
    if (!tracked || (!run.rerolls && !s.up)) { if (s.up) Hide("no_weapon"); s.want = false; return; }
    const std::uint64_t fight = lastFight.load(std::memory_order_relaxed);
    if (run.rerolls && (touched || (run.practice && !s.up && !s.want && s.tries == 0 && (!fight || now > fight + FightMs)))) { s.want = true; s.quietAt = 0; s.tries = 0; }
    if (s.up) {
        beat.store(now, std::memory_order_release);
        if (s.closeAt) { if (now >= s.closeAt || U32(pick.load() >> 32) == s.serial) { Hide("done"); s.want = false; } return; }
        if (ops.busy()) { Hide("other_menu"); s.quietAt = 0; return; }   // comes back once that is closed
        if (fight > s.fightAt) { Hide("attacked"); s.want = false; s.tries = 1; return; }
        const std::uint64_t p = pick.exchange(0); if (!p || U32(p >> 32) != s.serial) return;
        const U32 slot = U32(p) - 1u;
        if (slot == abi_::Skip) {
            if (run.rerolls) --run.rerolls;
            s.tries = 0; Save(data, now); Log("FATE_REROLL_SKIPPED|weapon=%u|left=%u", run.weapon.weapon, run.rerolls);
            if (run.rerolls) Publish(); else { Hide("skipped"); s.want = false; }
            return;
        }
        if (slot >= 3u) { Hide("back"); s.want = false; s.tries = 1; return; }
        fate_forge::View v = run.weapon; const U32 was = v.affix[slot], r = ops.reroll ? ops.reroll(&v, slot) : U32(fate_forge::Unavailable);
        Log("FATE_REROLL|result=%u|slot=%u|affix=%u->%u|left=%u", r, slot, was, r == fate_forge::Ok ? v.affix[slot] : was, run.rerolls);
        if (r == fate_forge::Ok) {
            v.serial = run.weapon.serial; run.weapon = v; --run.rerolls; s.rolled = slot + 1u; ++s.rolls; s.tries = 0;
            if (!run.rerolls) s.closeAt = now + ResultMs;
            Save(data, now); Publish();
        } else if (r != fate_forge::Locked && (r == fate_forge::NotFound || ++s.tries >= 3)) { Hide("reroll_failed"); s.want = false; s.tries = 1; }
        return;
    }
    if (!s.want) return;
    if (ops.busy()) { s.quietAt = 0; return; }   // the grace's own menu first
    if (!s.quietAt) s.quietAt = now;
    if (now - s.quietAt < QuietMs) return;
    fate_forge::View v = run.weapon;
    if (!ops.reroll || ops.inspect(&v, 1) != fate_forge::Ok) { s.want = false; s.tries = 1; Log("FATE_REROLL_WAITS|weapon=%u|left=%u|not_carried=1", run.weapon.weapon, run.rerolls); return; }
    v.serial = run.weapon.serial; run.weapon = v; run.lost = false;
    s.up = true; s.serial = ++serials; s.rolled = s.rolls = s.tries = 0; s.closeAt = 0; s.fightAt = fight; pick.store(0); beat.store(now, std::memory_order_release); Publish();
    Log("FATE_REROLL_OFFERED|serial=%u|weapon=%u|left=%u|affixes=%u,%u,%u", s.serial, v.weapon, run.rerolls, v.affix[0], v.affix[1], v.affix[2]);
}
}   // namespace offer
}   // namespace fate_weapon
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateRerollPollV1(fate_reroll_abi::View* out) noexcept {
    namespace o = fate_weapon::offer;
    if (!out || out->size != sizeof *out) return 0;
    AcquireSRWLockShared(&o::lock); *out = o::view; ReleaseSRWLockShared(&o::lock);
    out->size = sizeof *out;
    return out->shown && GetTickCount64() < o::beat.load(std::memory_order_acquire) + o::FreshMs ? 1u : 0u;
}
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_FateRerollPickV1(std::uint32_t serial, std::uint32_t slot) noexcept {
    namespace o = fate_weapon::offer;
    if (!serial || slot > fate_reroll_abi::Skip) return 0;
    o::pick.store(std::uint64_t(serial) << 32 | (slot + 1u)); return 1;
}
