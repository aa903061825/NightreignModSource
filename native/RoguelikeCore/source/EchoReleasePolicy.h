#pragma once
// afterimage 0.6 s later. A purple card that can be picked four times: each pick is Share % more damage for the echo, never a second echo.
#include <array>
#include <cstdint>
namespace echo_release {
inline constexpr std::uint32_t Flag = 19532100u;                                              // virtual ItemTable inclusion flag
inline constexpr std::array<std::uint32_t, 4> Tiers = {8974500u, 8974501u, 8974502u, 8974503u};   // goods id = card SpEffect id
inline constexpr std::uint32_t Card = Tiers[0];
inline constexpr std::uint32_t Share = 25u;       // % of the hit per pick
inline constexpr std::uint32_t Again = 2u;
inline constexpr std::uint64_t DelayMs = 600u;
inline constexpr std::uint32_t GoldSp = 18579u;
inline constexpr std::uint32_t FxOpacity = 35u, FxLight = 60u;
inline constexpr std::uint32_t Strike = 8974510u; // the echo's melee hit: Behavior / Bullet / AtkParam_Pc, only its settled number is ours
// The echo's own copy of a projectile: Bullet and BehaviorParam_PC ShotRow + n, children behind them, hit rows from ShotAtk (they deal ShotRate % of the source)
inline constexpr std::uint32_t ShotRow = 209830000u, ShotAtk = 209836000u, ShotEnd = 209839000u, ShotRate = 30u;
// (MultiShot.h v15, Bullet 209831400+), each worth quest_boost::Share of the echo's shot. Their hit rows are the last thousand and deal ShotRate % of the source too.
inline constexpr std::uint32_t ExtraAtk = 209838000u;
constexpr std::uint32_t Rank(std::uint32_t id) noexcept { for (std::uint32_t n = 0; n < Tiers.size(); ++n) if (Tiers[n] == id) return n + 1u; return 0u; }
constexpr int Part(int amount, std::uint32_t rank) noexcept {
    return amount > 0 && rank ? int((std::int64_t(amount) * Share * (rank > 4u ? 4u : rank) + 50) / 100) : 0;
}
constexpr bool OwnShot(std::uint32_t attack) noexcept { return attack >= ShotAtk && attack < ShotEnd; }
constexpr bool CopiedShot(std::uint32_t attack) noexcept { return attack >= 209760000u && attack < 209840000u; }      // every copied projectile: ours, 弹幕大师, 射手大师 ...
constexpr bool ExtraShot(std::uint32_t attack) noexcept { return attack >= ExtraAtk && attack < ShotEnd; }
static_assert(Rank(Card) == 1u && Rank(8974503u) == 4u && !Rank(8974504u) && !Rank(0u) && Part(1000, 1) == 250 && Part(1000, 4) == 1000 && Part(1000, 9) == 1000 && !Part(1000, 0) && !Part(-5, 2));
}
