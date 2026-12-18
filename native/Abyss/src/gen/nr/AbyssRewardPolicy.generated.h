//Generated from allocated PARAM IDs.
#pragma once
#include <array>
#include <cstdint>
namespace abyss_core_policy {
inline constexpr std::uint32_t Purple = 21400000u, LevelUp = 21400010u, DayEnd = Purple;
// Difficulty-level gates (abyss_tuning.h kDifficultyRewards): Lv1 red-enemy orb, Lv3 seed scarab.
inline constexpr std::uint32_t RedMinimumTier = 1u, SeedScarabTier = 3u;
inline constexpr bool RedRewardTests = true;
inline constexpr std::uint32_t RedChoice = 21400020u;
inline constexpr std::uint32_t RedMarkerGoods = 7500101u;
inline constexpr std::array<std::uint32_t, 5> Lots = {20000001u,20000011u,21400000u,21400010u,21400020u};
constexpr bool Allowed(std::uint32_t lot) noexcept {
    for (const auto value : Lots) if (value == lot) return true;
    return false;
}
constexpr bool PairAllowed(std::uint32_t lot, std::uint32_t reason) noexcept {
    return (reason == 1 && lot == Purple) || ((reason == 2 || reason == 3) && lot == DayEnd) ||
           (reason == 4 && lot == LevelUp) || (reason == 5 && lot == Purple);
}
constexpr std::uint32_t ChoiceCount(std::uint32_t lot) noexcept {
    return lot == 21400000u || lot == 21400010u || lot == 21400020u ? 3u : 0u;
}
} // namespace abyss_core_policy
