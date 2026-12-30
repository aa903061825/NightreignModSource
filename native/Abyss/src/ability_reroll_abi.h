#pragma once
#include <cstdint>

// 潜在能力 刷新 : Core AbilityReroll.h. Core's input check on the native 三选一 dialog publishes this view every
// frame the dialog takes input; Abyss draws the control and sends a click back. 4 / L3 are the game's own key 211 (Core).
namespace ability_reroll_abi {
inline constexpr const char* PollName = "EldenNR_AbilityRerollPollV1";
inline constexpr const char* PressName = "EldenNR_AbilityRerollPressV1";
// Layout shared with Core ability_reroll::ui::View.
struct View {
    std::uint32_t size = sizeof(View);
    std::uint32_t version = 0;   // bumps on every change
    std::uint32_t shown = 0;     // 1: this dialog can be rerolled now
    std::uint32_t left = 0;      // charges left this run
    std::uint32_t cards = 0;     // the dialog's cards (the control sits under the last)
    std::uint32_t dialog = 0;    // the dialog's handle; a click names it
    std::uint32_t rolls = 0;     // successful rerolls so far (the control flashes when it moves)
    std::uint32_t price = 0;     //  一掷千金: 0 = a charge; else the runes this roll costs, | kPoor when the player is short
};
static_assert(sizeof(View) == 32);
inline constexpr std::uint32_t kPoor = 0x80000000u;
// 1 = the dialog took input in the last 250 ms (out filled); 0 = none, or a wrong size
using Poll = std::uint32_t(__cdecl*)(View* out);
// a click on the control for View::dialog; the dialog's next input pass takes it (1 = queued)
using Press = std::uint32_t(__cdecl*)(std::uint32_t dialog);
} // namespace ability_reroll_abi
