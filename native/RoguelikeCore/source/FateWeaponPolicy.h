#pragma once
// quality, then every three minutes of fighting with it in hand raise it one quality (white, blue, purple, gold; red straight
// to gold). A gold weapon starts no quest. FateWeapon.h runs it; TerrainFavor does the forge and the native weapon change.
#include "fate_forge_api.h"
namespace fate_weapon {
inline constexpr U32 Card = fate_forge::Card, Flag = 19531900u, Slot = 11u;   // Slot: quest::Relic index, board quest 16
inline constexpr U32 StageMs = 180000u, StageSeconds = StageMs / 1000u;
inline constexpr std::uint64_t FightMs = 5000u;   // fighting = hit an enemy, or was hit by one, in the last five seconds
inline constexpr U32 Tier(const fate_forge::View& v) noexcept { return v.red ? 4u : v.grade; }        // 0..3, 4 = red
inline constexpr U32 Remaining(const fate_forge::View& v) noexcept { return v.red ? 1u : v.grade < 3u ? 3u - v.grade : 0u; }
// Fighting milliseconds one update adds. A long frame (load, hitch) counts as 250 ms at most.
inline constexpr U32 BattleMs(bool held, std::uint64_t lastFight, std::uint64_t now, std::uint64_t before) noexcept {
    if (!held || !lastFight || !before || now <= before || (now > lastFight && now - lastFight > FightMs)) return 0;
    const std::uint64_t dt = now - before;
    return dt > 250 ? 250u : static_cast<U32>(dt);
}
inline std::atomic<std::uint64_t> lastFight{};
inline void Fight(std::uint64_t at) noexcept { lastFight.store(at, std::memory_order_relaxed); }   // settlement thread
}
