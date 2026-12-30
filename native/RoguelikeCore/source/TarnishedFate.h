#pragma once
#include <atomic>
#include <cstdint>
// 褪色者的命运 holding both 回归基本功 and 白狼战鬼的觉悟 brings the card
// (all attributes +20) by itself (TarnishedFate.inc). No orb offers it. Until  it was the other way round: the card gave the two.
namespace tarnished_fate {
inline constexpr std::uint32_t Card=8974400u,Flag=19532000u,Basics=8976020u,Wolf=8974006u;
inline std::atomic<bool> taken{};   // PassiveChoiceHook: one of the two was just picked
inline thread_local bool giving{};   // the card is being given: no orb of its own (大器晚成 runes per orb)
}
