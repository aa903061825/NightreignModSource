#pragma once
#include <cstdint>

// 命运轮盘: buying the 0-rune ticket makes Core bump `open`; the panel opens on a new value.
// 转动 sends a request id; Core takes the runes, rolls, bumps `spin` and the wheel spins onto `prize`.
// When the wheel stops the panel reports that spin and Core gives the orb (or refunds if it cannot).
namespace abyss_lottery_abi {
inline constexpr const char* PollName = "EldenNR_LotteryPollV2";
inline constexpr const char* PollV3Name = "EldenNR_LotteryPollV3";   // 轮盘券 (Core LotteryTicket.h ViewV3); V2 when missing
inline constexpr const char* RequestName = "EldenNR_LotteryRequestV2";
inline constexpr const char* RevealName = "EldenNR_LotteryRevealV2";
// Layout shared with Core LotteryTicket.h lottery::View (44 bytes).
struct View {
    std::uint32_t size = sizeof(View);
    std::uint32_t open = 0;      // tickets used this process
    std::uint32_t spin = 0;      // paid spins this process
    std::uint32_t prize = 0;     // the last spin's LotteryPrize
    std::uint32_t seed = 0;      // the last spin's wheel seed
    std::uint32_t paid = 0;      // runes the last spin took
    std::uint32_t price = 0;     // the next spin's price
    std::uint32_t runes = 0;     // runes held now
    std::uint32_t spins = 0;     // spins this expedition
    std::uint32_t answered = 0;  // the last request id Core handled
    std::uint32_t status = 0;    // 0 idle · 1 spinning · 2 no runes · 3 failed · 4 refunded · 5 granted · 6 coupon spent
};
static_assert(sizeof(View) == 44);
struct ViewV3 : View {
    std::uint32_t free = 0;      // a 轮盘券 spin is waiting: the next spin takes no runes (price 0)
    std::uint32_t coupon = 0;    // this panel came from a 轮盘券: that one spin only
    ViewV3() { size = sizeof(ViewV3); }
};
static_assert(sizeof(ViewV3) == 52);
using PollV3 = std::uint32_t(__cdecl*)(ViewV3* out);   // returns 3 when filled
using Poll = std::uint32_t(__cdecl*)(View* out);   // returns 2 when filled
using Request = void(__cdecl*)(std::uint32_t id);
using Reveal = void(__cdecl*)(std::uint32_t spin);
} // namespace abyss_lottery_abi
