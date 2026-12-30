#pragma once
#include <cstdint>

// 任务: a relic line hands the player a quest for the expedition. Core counts (kills,
// bow hits, level, projectile skill hits, spell hits) and pays every stage out by itself (QuestSystem.h); the overlay only reads this view.
// the 据点 lines and 升级补给 are quests too (5..10); Core counts their layers / levels, their stages pay nothing.
// 11 如履薄冰, the 核心遗物's quest: count = orbs banked, stages = nights paid; fails / lost / paid per quest.
// 12 流浪商人 (relic line 任务：流浪商人): count = weapons sold this run, one stage (30: weapon sale price +25%).
// 13 调香师的赐福 (潜在能力 任务：调香师的赐福, Core AbilityBatch10.inc): count = consumables used this run,
//             stages 10 / 25 / 50 = the chance a used consumable is kept 35 / 50 / 65 % (20 % before the first).
// 14 嘉豪之路 (潜在能力 任务：嘉豪之路, Core QuestSystem.h jiahao): count = parries, stages 12 / 24 / 36 / 48 = a
//             weapon each.
// v11 : 16 命运武器 (潜在能力, Core FateWeapon.h): count / goals = seconds fought with the forged weapon, a stage each three
//             minutes raises its quality; fails = the weapon, lost = what the clock waits for (Fate*), paid = its quality (4 = red).
namespace abyss_quest_abi {
inline constexpr const char* PollName = "EldenNR_QuestPollV1";
// 0 锻造之路 · 1, 3, 4 retired (射手大师 / 升级！大饼超进化！ / 多重咏唱 are one plain card, 弹幕大师) · 2 大器晚成 ·
// 5 据点讨伐 · 6 教堂与锻造村 · 7 营地与沼泽 · 8 要塞与遗迹 · 9 塔与寺院 · 10 定时补给 (count / goals = seconds of the run) ·
// 11 如履薄冰 (v6) · 12 流浪商人 (v7) · 13 调香师的赐福 (v8) · 14 嘉豪之路 (v9) · 15 魔女之路 (v10) · 16 命运武器 (v11)
inline constexpr std::uint32_t QuestCount = 17, MaxTiers = 29, RelicFirst = 5, Thin = 11, Merchant = 12, Perfumer = 13, Jiahao = 14, Witch = 15, Fate = 16;
inline constexpr std::uint32_t Retired = 1u << 1 | 1u << 3 | 1u << 4;
inline constexpr std::uint32_t FateFighting = 0, FateUnforged = 1, FateAway = 2, FateLost = 3, FateResting = 4;
// Layout shared with Core QuestSystem.h quest::View (v9: 2176 bytes, fifteen quests; v8: 2032 bytes, fourteen quests; v7: 1888 bytes, thirteen quests, 29 stages (升级补给: every level to 30),
// `dropped` per quest, fails / lost / paid / risk; Core checks `size`, so an older Core or Abyss shows no quests rather than garbage).
struct View {
    std::uint32_t size = sizeof(View);
    std::uint32_t serial = 0;                  // bumps whenever anything below moves
    std::uint32_t held = 0;                    // bit per quest the player has this expedition
    std::uint32_t level = 0;                   // the player's level now
    std::uint32_t count[QuestCount]{};         // kills / bow hits / level / projectile skill hits / spell hits / layers / level
    std::uint32_t done[QuestCount]{};          // stages paid out (reached)
    std::uint32_t goal[QuestCount][MaxTiers]{};   // 0 = no such stage
    std::uint32_t dropped[QuestCount]{};       // bit per stage: that stage's stone went to the ground (bar full)
    std::uint32_t fails[QuestCount]{};         // v6: times the quest failed (如履薄冰: deaths), it goes on
    std::uint32_t lost[QuestCount]{};          // v6: what the last failure took (orbs)
    std::uint32_t paid[QuestCount]{};          // v6: what the last stage gave (orbs)
    std::uint32_t risk[QuestCount]{};          // what a failure would take now (如履薄冰: orbs, was the %)
};
static_assert(sizeof(View) == 2464);
using Poll = std::uint32_t(__cdecl*)(View* out);   // returns 1 when filled
} // namespace abyss_quest_abi
