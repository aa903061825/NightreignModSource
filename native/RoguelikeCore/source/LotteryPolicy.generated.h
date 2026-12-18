// Generated from the 命运轮盘 task's reserved PARAM IDs (scripts/build_lottery_content.py).
#pragma once
#include <array>
#include <cstdint>
namespace lottery_policy {
// Goods sold for 0 runes by the last-day merchant (ShopLineupParam 2708); buying it opens the wheel.
inline constexpr std::uint32_t TicketGoods = 7500300u;
// Prize order = Abyss LotteryPrize: white/blue/purple/gold gear, blue/purple/gold ability, items.
// Each prize lot heads three consecutive ItemLotParam_enemy rows: one three-choice personal orb.
inline constexpr std::uint32_t LotBase = 21420000u, LotStep = 10u, PrizeCount = 8u;
inline constexpr std::array<std::uint32_t, PrizeCount> Weights = {20u, 18u, 10u, 4u, 15u, 8u, 3u, 22u};
// The n-th spin of an expedition (n from 0) costs (n + 1) x 33333 runes.
inline constexpr std::uint32_t PriceStep = 33333u, RuneCap = 999999999u;
constexpr std::uint32_t Lot(std::uint32_t prize) noexcept { return LotBase + prize * LotStep; }
constexpr bool Allowed(std::uint32_t lot) noexcept {
    return lot >= LotBase && lot < LotBase + PrizeCount * LotStep && (lot - LotBase) % LotStep == 0;
}
constexpr std::uint32_t Price(std::uint32_t spins) noexcept {
    return spins >= RuneCap / PriceStep ? RuneCap : (spins + 1u) * PriceStep;
}
} // namespace lottery_policy
