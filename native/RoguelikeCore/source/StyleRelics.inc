//  the styles the relics we have on name. Included by RelicPeers.inc.
// Only lines that say how to fight; attack / survival / economy lines, 核心遗物 and 自制 lines say nothing here.
namespace style_relics {
struct Hint { const char* fid; U32 styles; int var; };   // var -1: every variant
using namespace ::style;
inline constexpr Hint kHints[] = {
    {"NF-7006600", B(Melee), -1}, {"NF-7040000", B(Melee), -1}, {"NF-8320000", B(Melee), -1}, {"NF-finisher-attack", B(Melee), -1},   // 近战, 轻攻击第一记, 连续攻击的最后攻击
    {"NF-8320100", B(Charge), -1}, {"NF-8320400", B(Charge), -1}, {"NF-8610300", B(Charge), -1}, {"NF-halberd-charge-whirlwind", B(Charge), -1},   // 蓄力攻击
    {"NF-8320300", B(Jump), -1},                                                                                                     // 跳跃攻击
    {"NF-7006700", B(Skill), -1},                                                                                                    // 战技
    {"NF-6611200", B(Spell), -1}, {"NF-7006400", B(Spell), -1}, {"NF-8330200", B(Spell), -1}, {"NF-8330400", B(Spell), -1},           // 魔法与祷告
    {"NF-8330900", B(Spell), -1}, {"NF-charged-spell-guard", B(Spell), -1}, {"NF-three-catalysts-fp", B(Spell), -1}, {"NF-7043000", B(Spell), -1},
    {"NF-8340000", B(Arrow), -1}, {"NF-8340100", B(Arrow), -1},                                                                      // 射击
    {"NF-7330000", B(Arrow), 5}, {"NF-7080000", B(Arrow), 5}, {"NF-weapon-find-bias", B(Arrow), 5}, {"NF-weapon-find-bias", B(Spell), 6},   // 弓弩, 法器
    {"NF-7000800", B(Art), -1}, {"NF-skill-charge", B(Art), -1}, {"NF-skill-cooldown-defense", B(Art), -1},                          // 技艺
    {"NF-skill-ultimate-damage", B(Art) | B(Ultimate), -1}, {"NF-ultimate-skill-reset", B(Art) | B(Ultimate), -1},
    {"NF-6090000", B(Ultimate), -1}, {"NF-ultimate-charge-rate", B(Ultimate), -1}, {"NF-ultimate-attack", B(Ultimate), -1},          // 绝招
    {"NF-ultimate-max-hp", B(Ultimate), -1}, {"NF-ultimate-hit-heal", B(Ultimate), -1}, {"NF-ultimate-team-heal", B(Ultimate), -1}, {"NF-ultimate-full-attack", B(Ultimate), -1},
    {"NF-ailment-buildup", B(Ailment), -1}, {"NF-6600000", B(Ailment), -1}, {"NF-7260900", B(Ailment), -1}, {"NF-6260000", B(Ailment), -1},   // 异常状态
    {"NF-6260300", B(Ailment) | B(Rot), -1}, {"NF-damage-trigger-rot-enchant", B(Ailment) | B(Rot), -1},                             // 腐败
    {"NF-6260400", B(Ailment) | B(Frost), -1}, {"NF-7260700", B(Ailment) | B(Frost), -1}, {"NF-bleed-chain", B(Ailment) | B(Bleed), -1},   // 冻伤, 出血
    {"NF-7120000", B(Ailment) | B(Frost), 4}, {"NF-7120000", B(Ailment), 5}, {"NF-7120000", B(Ailment) | B(Bleed), 6},               // 出击时的武器: 冻伤, 中毒, 出血
    {"NF-6030600", B(Guard), -1}, {"NF-guard-heal", B(Guard), -1}, {"NF-8652000", B(Guard), -1}, {"NF-8220000", B(Guard), -1},       // 防御
    {"NF-7030700", B(Guard), -1}, {"NF-6040100", B(Guard), -1}, {"NF-7150000", B(Guard), -1}, {"NF-three-shields-hp", B(Guard), -1}, {"NF-weapon-find-bias", B(Guard), 7},
    {"NF-7040200", B(Crit), -1}, {"NF-6035100", B(Crit), -1}, {"NF-critical-cycle", B(Crit), -1}, {"NF-backstab-stealth", B(Crit), -1},   // 致命一击
    {"NF-6040300", B(Item), -1}, {"NF-7050100", B(Item), -1},                                                                        // 道具
};
constexpr bool Is(const char* a, const char* b) noexcept { while (*a && *a == *b) { ++a; ++b; } return !*a && !*b; }
constexpr int IndexOf(const char* fid) noexcept { for (int i = 0; i < static_cast<int>(kLines); ++i) if (Is(kLine[i].fid, fid)) return i; return -1; }
struct Entry { std::int16_t line; std::int16_t var; U32 styles; };
struct Built { Entry e[std::size(kHints)]{}; bool ok{true}; };
constexpr Built Build() noexcept {
    Built t{};
    for (std::size_t i = 0; i < std::size(kHints); ++i) {
        const int at = IndexOf(kHints[i].fid);
        if (at < 0 || !kHints[i].styles || kHints[i].var >= kLine[at].nvar) { t.ok = false; return t; }
        t.e[i] = {static_cast<std::int16_t>(at), static_cast<std::int16_t>(kHints[i].var), kHints[i].styles};
    }
    return t;
}
inline constexpr Built kTable = Build();
static_assert(kTable.ok, "a relic line is gone or lost a variant: update kHints");
constexpr U32 OfLine(int line, U32 var) noexcept {
    U32 mask = 0;
    for (const Entry& e : kTable.e) if (e.line == line && (e.var < 0 || static_cast<U32>(e.var) == var)) mask |= e.styles;
    return mask;
}
inline U32 Of(const Rec& r) noexcept {
    if (r.core || !Works(r)) return 0;
    U32 mask = 0;
    for (int i = 0; i < 3; ++i) if (r.line[i] >= 0) mask |= OfLine(r.line[i], r.var[i]);
    return mask;
}
} // namespace style_relics
inline U32 StyleOfHero(int hero) noexcept {
    if (hero < 0 || hero >= kHeroes) return 0;
    U32 mask = 0;
    Shared l;
    const U32* e = store.equip[hero][store.active[hero] % kVessels];
    for (int k = 0; k < kSlots; ++k) if (const Rec* r = Find(e[k])) mask |= style_relics::Of(*r);
    return mask;
}
U32 StyleOfRelics() noexcept { return StyleOfHero(Hero()); }
