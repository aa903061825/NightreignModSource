#pragma once
//  潜在能力十张: card ids, the virtual ItemTable inclusion flags (answered by
// RewardEligibilityFlagHook, never stored) and 质变：仿身's whitelist. Included by LocalRewardKinds.h and RewardEligibility.h.
#include <array>
#include <cstdint>
namespace relic_sys {namespace ab10 {bool InRoom() noexcept;}}   // AbilityBatch10.inc: a teammate is in the room
namespace ab10_policy {
using U32x = std::uint32_t;
inline constexpr U32x Mimic = 8972190u, Moon = 8972191u, Deathmatch = 8972192u, Perfumer = 8972193u, Maiden = 8972194u,
                      Coop = 8972195u, Ailment = 8972196u, ItemDamage = 8972197u, KillGauge = 8972198u, ItemRestore = 8972199u;
//  蓝(pure params, +30 virtual DEX per card), 仿身 row 47
inline constexpr U32x CastSpeed = 8972232u;
// 质变：仿身: every pick opens two private three-choices (ItemLotParam_enemy 6999650..652 -> ItemTable 4200650, rows below)
inline constexpr U32x MimicLot = 6999650u;
// card rows: 仿身 (>= 2 whitelist entries the recipient could take again), the unique ones (not held / not in an unopened reward),
// 调香师 (quest card: also closed once day 2's first shrink began, flag 7499), 指巫女 / 协力 (also: a teammate is in the room)
inline constexpr U32x MimicFlag = 19530090u, MoonFlag = 19530091u, DeathmatchFlag = 19530092u, PerfumerFlag = 19530093u,
                      MaidenFlag = 19530094u, CoopFlag = 19530095u;
constexpr bool CardFlag(U32x f) noexcept {return f >= MimicFlag && f <= CoopFlag;}
inline constexpr U32x CardOf[6] = {Mimic, Moon, Deathmatch, Perfumer, Maiden, Coop};
// 仿身's table rows: flag RowFlagFirst + k offers kMimic[k].goods. kind 0 = a stackable numeric card (held = its SpEffect = goods
// id, no cap); 1 = a repeat family root (RepeatAbilityChoice.h: held = any tier 9402000 + 100 f .. + 97, capped = + 98);
// 2 = a personal tier family's first tier (PersonalTierSelection.h: held = that tier, capped = the family's last tier).
inline constexpr U32x RowFlagFirst = 19530110u;
struct Entry {U32x goods; std::uint8_t kind, family;};
inline constexpr Entry kMimic[] = {
    {8000000u,0,0},{8010000u,0,0},{8010100u,0,0},{8020000u,0,0},{8020200u,0,0},{8100000u,0,0},{8100500u,0,0},{8120000u,0,0},
    {8200000u,0,0},{8200500u,0,0},{8230000u,0,0},{8330103u,0,0},{8440000u,0,0},{8500000u,0,0},{8972300u,0,0},{8972310u,0,0},
    {8000001u,0,0},{8010001u,0,0},{8010101u,0,0},{8020001u,0,0},{8020201u,0,0},{8100001u,0,0},{8100501u,0,0},{8120001u,0,0},
    {8200001u,0,0},{8200501u,0,0},{8230001u,0,0},{8330104u,0,0},{8360000u,0,0},{8440001u,0,0},{8972301u,0,0},{8972311u,0,0},
    {Ailment,0,0},{ItemDamage,0,0},{KillGauge,0,0},{ItemRestore,0,0},
    {8430000u,1,0},{8610000u,1,1},{8610100u,1,2},{8650000u,1,3},{8650100u,1,4},
    {8972000u,2,0},{8972010u,2,1},{8972020u,2,2},{8972030u,2,3},{8972040u,2,4},{8972033u,2,5},{CastSpeed,0,0}};
inline constexpr U32x kMimicN = static_cast<U32x>(std::size(kMimic));
static_assert(kMimicN == 48);
constexpr bool RowFlag(U32x f) noexcept {return f >= RowFlagFirst && f - RowFlagFirst < kMimicN;}
constexpr bool MimicDraw(U32x lot) noexcept {return lot >= MimicLot && lot < MimicLot + 3u;}
inline constexpr U32x kRepeatBase = 9402000u, kRepeatStride = 100u, kRepeatCap = 98u;
inline constexpr std::array<U32x, 6> kTierFirst = {8972000u, 8972010u, 8972020u, 8972030u, 8972040u, 8972033u};
inline constexpr std::array<U32x, 6> kTierLast = {8972002u, 8972012u, 8972022u, 8972032u, 8972154u, 8972035u};
// held and not at its cap: offered again by 仿身
template <class Has> bool Again(const Entry& e, Has has) noexcept {
    if (e.kind == 0) return has(e.goods);
    if (e.kind == 1) {
        const U32x first = kRepeatBase + kRepeatStride * e.family;
        if (has(first + kRepeatCap)) return false;
        for (U32x n = 0; n < kRepeatCap; ++n) if (has(first + n)) return true;
        return false;
    }
    return e.family < kTierFirst.size() && has(kTierFirst[e.family]) && !has(kTierLast[e.family]);
}
template <class Has> U32x AgainCount(Has has, U32x stopAt = kMimicN) noexcept {
    U32x n = has(8974000u) ? 1u : 0u; for (const auto& e : kMimic) if (Again(e, has) && ++n >= stopAt) break;
    return n;
}
// valid = a known recipient; has = its effects; pending = in one of its unopened local rewards; closed = quest cards closed
template <class Has, class Pending> bool Allows(U32x flag, bool valid, Has has, Pending pending, bool closed, bool room) noexcept {
    if (RowFlag(flag)) return valid && Again(kMimic[flag - RowFlagFirst], has);
    if (!CardFlag(flag)) return true;
    const U32x card = CardOf[flag - MimicFlag];
    if (flag == MimicFlag) return valid && AgainCount(has, 2) >= 2;
    const bool held = valid && (has(card) || pending(card));
    if (held) return false;
    if (flag == PerfumerFlag) return !closed;
    if (flag == MaidenFlag || flag == CoopFlag) return room;
    return true;
}
} // namespace ab10_policy
