#pragma once

// a 潜在能力 card that fits how its recipient fights in this run weighs up to twice its regulation weight. Nothing ever
// weighs less, a card without a clear style and the 任务 cards stay as they are, and the inclusion flags still decide
// what can be offered at all.
// What the player does (local player only, sampled where the game settles it):
//   damage   ResolveHitObserver Complete: HP taken × the AtkParam_Pc tags the cards themselves filter on (subCategory
//            100 蓄力, 102 跳跃, 105 弓弩, 111/112 战技, 113/118/136 法术, 122 技艺, 123 绝招, 130 近战)
//   ailment  the same hits: the victim's resist module (+0x10[type] left, +0x64[type] procs) moved
//   defence  EvadeHit 0x3DF380 (i-frame of a roll / backstep against an enemy's attack), Unguard 0x43B1D9 / 0x43A1C7 (guarded or taken)
//   counts   道具 used

//   致命一击 is a damage share too, so the small enemies executed early wash out;
//   a style the equipped relics name (relic_sys::peers::StyleOfRelics) needs half the share, and starts at half the lean until the run has shown enough.
// Shares forget: half of the weight is gone after 80 hits (40 attacks met), so a new weapon moves the lean.
// Manual selections in 潜在能力倾向 double the weight of matching cards immediately.
// Use the higher of the manual and automatic weights. Blue orbs are unaffected.
//  (to ×3): 弹幕大师 weighs quest_master::Again times as much for a recipient who already holds it, on top of
//   the lean, so the +2 to +4 of a build can be found. The first one is as rare as every other card.   ×2, and 残影释放
//   (echo_release::Again) the same; holding one of the two does not raise the other.
// 执行者 has one more option there for a single card, 大狗嚼嚼嚼, which then weighs ×5 instead of ×2.
// 跳跃攻击 is a category of its own; its cards left 近战.
// A machine rolls the orbs of everyone it kills for, so each Core sends its levels and picks (RelicPeers TStyle, 21).
namespace relic_sys::items { bool Goods(U32 id) noexcept; }
namespace relic_sys::peers { bool RecipientStyle(UP actor, U8* out, U8& pick) noexcept; U32 StyleOfRelics() noexcept; }
namespace reward_eligibility { bool QuestMasterAgain(UP actor) noexcept; U32 HeldAgain(UP actor) noexcept; }   // HeldAgain: MasterHeld | EchoHeld
namespace sinner_invasion { int AnimNewest(UP actor, U32* write) noexcept; }
namespace style {
#include "StylePick.generated.h"
enum Kind : U8 { Melee, Charge, Skill, Spell, Arrow, Jump, Art, Ultimate, Ailment, Bleed, Frost, Rot, Crit, Guard, Evade, Item, Count };   // up to Crit: shares of the damage
static_assert(Count == 16);
constexpr U32 B(Kind k) noexcept { return 1u << k; }
struct Level { U8 v[Count]{}; U8 pick{}; };   // 0..100, 100 = the whole bonus; pick: the categories chosen by hand (bits, StylePick.generated.h)
static_assert(sizeof(Level) == 17);
inline constexpr U32 kBonus = 100;   // percent on top at level 100: ×2

// ---- cards. Several styles: the strongest counts. Sorted by id.
struct Card { U32 id, styles; };
inline constexpr Card Cards[] = {
    {8010001, B(Spell) | B(Skill)},                                           // 提升专注值上限
    {8010101, B(Spell) | B(Skill)},                                           // 减少专注值消耗
    {8100001, B(Melee) | B(Arrow)},                                           // 提升物理攻击力
    {8100501, B(Spell)},                                                      // 提升属性攻击力
    {8120001, B(Charge) | B(Jump)},                                           // 提升让敌人失去平衡的能力
    {8330104, B(Spell) | B(Arrow)},                                           // 提升远程攻击力
    {8330500, B(Spell)},                                                      // 延长魔法、祷告有效时间
    {8330700, B(Art)},                                                        // 卡利亚的技艺
    {8350400, B(Guard)},                                                      // 黄金律法的庇护
    {8360000, B(Ultimate)},                                                   // 强化绝招量表累积
    {8410000, B(Evade)}, {8410100, B(Evade)},                                 // 强化闪避, 王城古龙信徒的巡游
    {8420100, B(Guard)}, {8420200, B(Guard)},                                 // 拉达冈的庇护, 迷途死诞者的庇护
    {8430000, B(Melee)},                                                      // 白金之子的盟誓
    {8600300, B(Jump)},                                                       // 风暴王的盟誓
    {8610000, B(Melee)}, {8610100, B(Melee) | B(Frost)},                      // 梅瑟莫的盟誓, 雪魔女的盟誓
    {8640000, B(Crit)}, {8640100, B(Art)}, {8642000, B(Crit)},                // 致命一击的赐福, 王城古龙信徒的技艺, 腐败女神的赐福
    {8650000, B(Guard)}, {8650100, B(Guard)},                                 // 繁星的庇护, 黄金树的庇护
    {8660200, B(Crit)},                                                       // 鲜血王朝的赐福
    {8700002, B(Rot)}, {8710002, B(Bleed)},                                   // 腐败眷属的命运, 鲜血贵族的命运
    {8972040, B(Art)},                                                        // 技艺次数
    {8972160, B(Melee)}, {8972170, B(Arrow) | B(Item)},                       // 武器大师, 能工巧匠
    {8972180, B(Evade)}, {8972191, B(Frost)},                                 // 黑刀的盟誓, 月之公主的命运
    {8972199, B(Item)},                                                       // 调香师的赐福
    {8972240, B(Ultimate)}, {8972241, B(Spell)}, {8972242, B(Spell)},         // 血星, 卡利亚的盟誓, 百智
    {8972260, B(Art)},                                                        // 依照血量上限提升技艺伤害
    {8972270, B(Art) | B(Skill)},                                             // 风暴鹰的盟誓
    {8972301, B(Melee)}, {8972311, B(Skill)},                                 // 近战攻击力, 战技攻击力
    {8974002, B(Evade)}, {8974003, B(Charge) | B(Skill)}, {8974004, B(Spell)},               // 米莉森, 亚历山大, 蕾娜菈
    {8974006, B(Ultimate)}, {8974008, B(Crit)}, {8974009, B(Charge)}, {8974011, B(Spell)},   // 白狼战鬼, 处刑者, 大力, 米利耶
    {8974014, B(Ailment)},
    // the cards from here to 8974039 are built around the jump: no other style raises them, whatever their trigger names
    {8974029, B(Jump)},   // 死骑士的巡游
    {8974030, B(Jump)},   // 风暴王的庇护
    {8974031, B(Jump)},   // 失乡骑士的庇护
    {8974032, B(Jump)},   // 鸦山的庇护
    {8974033, B(Jump)},   // 落叶丹恩的盟誓
    {8974034, B(Jump)},   // 黑骑士的盟誓
    {8974035, B(Jump)},   // 葛孚雷的盟誓
    {8974036, B(Jump)},   // 石像鬼的觉悟
    {8974037, B(Jump)},   // 【无赖】跳跃攻击命中时，缩短技艺的冷却时间
    {8974038, B(Jump)},   // 神鸟战士的盟誓
    {8974039, B(Jump)},   // 【女爵】强化闪避与技艺后的跳跃攻击
    {8974102, B(Crit)},                                // 休里耶, 第六感
    {8974240, B(Charge)},   // 【追踪者】技艺后的追击视为蓄力攻击
    {8974500, B(Charge) | B(Skill)},                                          // 残影释放
    {8975102, B(Art)}, {8975106, B(Arrow)}, {8975107, B(Ultimate)}, {8975700, B(Melee)},   // 旋风嘲讽, 万用瞄准镜, 大狗嚼嚼嚼, 亮出你的剑
    {8976000, B(Ultimate)}, {8976020, B(Art)}, {8976120, B(Item)},            // 终极刷新, 回归基本功, 学者之学识
    {8979010, B(Melee)}, {8979020, B(Spell)}, {8979030, B(Art)},              // 玛莲妮亚, 蒙格, 荷莱·露
};
constexpr bool Sorted() noexcept {
    for (std::size_t i = 0; i < std::size(Cards); ++i)
        if (!Cards[i].styles || (Cards[i].styles >> Count) || (i && Cards[i - 1].id >= Cards[i].id)) return false;
    return true;
}
static_assert(Sorted());
constexpr U32 Styles(U32 goods) noexcept {
    std::size_t lo = 0, hi = std::size(Cards);
    while (lo < hi) { const std::size_t m = (lo + hi) / 2; if (Cards[m].id < goods) lo = m + 1; else hi = m; }
    return lo < std::size(Cards) && Cards[lo].id == goods ? Cards[lo].styles : 0u;
}
static_assert([] { for (U32 id = 8974029; id <= 8974039; ++id) if (Styles(id) != B(Jump)) return false; return Styles(8600300) == B(Jump); }());
static_assert(Styles(8972180) == B(Evade) && Styles(8972193) == 0 && Styles(8972454) == 0 && Styles(8972060) == 0);
constexpr U32 Best(const Level& l, U32 styles) noexcept {
    U32 best = 0;
    for (U32 k = 0; k < Count; ++k) if ((styles >> k & 1u) && l.v[k] > best) best = l.v[k];
    return best > 100 ? 100 : best;
}
// ---- the categories picked by hand. The options' ids are only what Abyss hands over with the tree (OpTree): no such SpEffects exist.
inline constexpr U32 kPickFirst = 1263240;   // reserved: SpEffectParam 1263240..1263247
inline constexpr U8 kPickAll = static_cast<U8>((1u << kPickCats) - 1u);
inline constexpr U8 kPickOwn = 64, kPickJump = 128, kPickShared = kPickAll & ~kPickOwn;   // kPickOwn: 执行者's option for 大狗嚼嚼嚼
// To teammates: the first six in a byte of their own (kPickSent), 跳跃攻击 as this value of the Jump level. Levels go out in steps of 5, so it is no level; an older Core reads it as
// one and gives the jump cards ×1.99, while a new bit or byte would make it drop all the picks.
inline constexpr U8 kPickSent = 63, kJumpSent = 99;
inline constexpr U32 kOwnLevel = 400;   // ×5
constexpr U32 PickBit(U32 sp) noexcept { return sp >= kPickFirst && sp - kPickFirst < kPickCats ? 1u << (sp - kPickFirst) : 0u; }
// as a teammate's Core sent it: the shared categories and, in a byte of its own, kPickOwn (an older Core drops a mask over 63 whole)
constexpr U8 PickMask(U32 shared, U32 own) noexcept { return shared <= kPickSent && own <= 1 ? static_cast<U8>(shared | (own ? kPickOwn : 0u)) : U8{}; }
constexpr bool PickSorted() noexcept {
    for (std::size_t i = 0; i < std::size(PickCards); ++i)
        if (!PickCards[i].cats || PickCards[i].cats > kPickAll || (i && PickCards[i - 1].id >= PickCards[i].id)) return false;
    return true;
}
static_assert(kPickCats == 8 && kPickAll == 255 && PickSorted());
constexpr U32 Cats(U32 goods) noexcept {
    std::size_t lo = 0, hi = std::size(PickCards);
    while (lo < hi) { const std::size_t m = (lo + hi) / 2; if (PickCards[m].id < goods) lo = m + 1; else hi = m; }
    return lo < std::size(PickCards) && PickCards[lo].id == goods ? PickCards[lo].cats : 0u;
}
// the general stat cards weigh ×1.5 as soon as one of the seven categories is picked,
// not for 执行者's own option; a play style that already leans further counts instead, never both.
inline constexpr U8 kGeneral = kPickShared;
inline constexpr U32 kGeneralLevel = 50;
struct Fit { U32 styles, cats; };
constexpr Fit FitOf(U32 goods) noexcept { return {Styles(goods), Cats(goods)}; }
constexpr U32 Lean(const Level& l, Fit f) noexcept {
    if (l.pick & f.cats & kPickOwn) return kOwnLevel;
    const U32 play = Best(l, f.styles);
    if (!(l.pick & f.cats)) return play;
    return f.cats != kGeneral ? 100u : play > kGeneralLevel ? play : kGeneralLevel;
}
static_assert(PickBit(1263239) == 0 && PickBit(1263240) == 1 && PickBit(1263245) == 32 && PickBit(1263246) == kPickOwn && PickBit(1263247) == kPickJump && PickBit(1263248) == 0);
static_assert(PickMask(63, 0) == 63 && PickMask(64, 0) == 0 && PickMask(0, 1) == kPickOwn && PickMask(63, 1) == 127 && PickMask(1, 2) == 0);
static_assert([] { U32 n = 0; for (const PickCard& c : PickCards) n += (c.cats & kPickOwn) != 0; return n; }() == 1 && Cats(8975107) == (4u | kPickOwn));
// every card that needs a jump, and only those; 风暴王的盟誓 is 额外特效 too
static_assert([] { U32 n = 0; for (const PickCard& c : PickCards) if (c.cats != kGeneral && (c.cats & kPickJump)) { ++n; if ((c.cats & 1) || !(Styles(c.id) & B(Jump))) return 0u; } return n; }() == 12);
static_assert(Cats(8600300) == (32u | kPickJump) && Cats(8974029) == kPickJump && Cats(8974036) == kPickJump && Cats(8974039) == kPickJump && kJumpSent % 5 != 0 && kJumpSent <= 100);
static_assert(Cats(8972195) == 16 && Cats(8979010) == 17);   // both are 生存 too
static_assert(Cats(8640100) == 36 && Cats(8972193) == 2 && Cats(8972454) == 2 && Cats(8974012) == 18 && Cats(8975700) == 18);   // 亮出你的剑 needs 40% ranged damage to be offered: 远程, not 近战
// 芦苇的命运 hands every hero a sword: 近战
static_assert([] { U32 n = 0; for (const PickCard& c : PickCards) n += c.cats == kGeneral; return n; }() == 16);
static_assert(Cats(8000001) == kGeneral && Cats(8020001) == kGeneral && Cats(8100001) == kGeneral && Cats(8972311) == kGeneral && !(kGeneral & kPickOwn) && Cats(9778630) == 1);
// blue orbs' cards; and the cards that work against a category's name (白狼战鬼: no 技艺, 米莉森: no normal guard) only lean by play; 回归基本功: no 绝招, but 生存 (血量上限)
static_assert(!Styles(8010100) && !Cats(8010100) && !Styles(8100000) && !Cats(8100000) && !Styles(8972030) && !Cats(8972030));
static_assert(Styles(8974006) && !Cats(8974006) && Styles(8976020) && Cats(8976020) == 16 && Styles(8974002) && !Cats(8974002));
inline constexpr U32 MasterHeld = 1u, EchoHeld = 2u;
constexpr U32 Repeat(U32 goods, U32 held) noexcept {
    return goods == quest_master::Card && (held & MasterHeld) ? quest_master::Again : goods == echo_release::Card && (held & EchoHeld) ? echo_release::Again : 1u;
}
static_assert(Repeat(quest_master::Card, MasterHeld) == 2 && Repeat(quest_master::Card, EchoHeld) == 1 && Repeat(echo_release::Card, EchoHeld) == 2 && Repeat(echo_release::Card, MasterHeld) == 1 && Repeat(8972193, 3) == 1);
constexpr U32 Scale(U32 weight, U32 level) noexcept { return weight * (100 + kBonus * (level > kOwnLevel ? kOwnLevel : level) / 100) / 100; }
static_assert(Scale(100, 0) == 100 && Scale(100, 50) == 150 && Scale(100, 100) == 200 && Scale(40, 100) == 80 && Scale(100, kOwnLevel) == 500 && Scale(100, 999) == 500);

// ---- what the local player did this run
struct Range { U8 from, full; };   // share in percent: the lean starts / is whole
constexpr Range RangeOf(U32 k) noexcept {
    switch (k) {
        case Art: return {10, 30};        // short bursts between cooldowns
        case Ultimate: return {5, 15};    // once every few minutes
        case Evade: return {30, 60};      // everybody rolls now and then
        case Crit: return {25, 50};       // a stance-broken boss is executed by everybody
        default: return {20, 50};
    }
}
inline constexpr U32 MinHits = 20, MinMet = 8, ItemFull = 10;
inline constexpr U32 LoneCritHits = 80;               // 致命一击 without a relic for it: the first camps alone decide nothing
inline constexpr U32 RelicStart = 50, RelicEnd = 100;  // a relic's style from the start; gone (only the play counts) after so many hits
inline constexpr double HitKeep = 0.99137, MetKeep = 0.98282;   // half after 80 / 40
struct Play {
    double all{}, part[Guard]{};   // damage, and the part of each damage style
    double met{}, guard{}, evade{};
    U32 hits{}, attacks{}, crits{}, items{};
    U32 serial{};
};
constexpr U8 Ramp(double share, Range r) noexcept {
    const double p = share * 100.0;
    if (p <= r.from) return 0;
    if (p >= r.full) return 100;
    return static_cast<U8>((p - r.from) * 100.0 / (r.full - r.from) + 0.5);
}
inline void AddHit(Play& p, U32 mask, double damage) noexcept {
    if (!(mask & ((1u << Guard) - 1u)) || damage <= 0) return;   // an unlabelled hit (a card's own projectile, a summon) says nothing
    p.all = p.all * HitKeep + damage;
    for (U32 k = 0; k < Guard; ++k) p.part[k] = p.part[k] * HitKeep + ((mask >> k & 1u) ? damage : 0.0);
    ++p.hits;
}
inline void AddMet(Play& p, bool guarded, bool evaded) noexcept {
    p.met = p.met * MetKeep + 1; p.guard = p.guard * MetKeep + (guarded ? 1 : 0); p.evade = p.evade * MetKeep + (evaded ? 1 : 0);
    ++p.attacks;
}
// relic: the styles the equipped relics name
inline Level Levels(const Play& p, U32 relic) noexcept {
    Level l{};
    const auto ramp = [&](U32 k, double share) noexcept { return Ramp((relic >> k & 1u) ? share * 2 : share, RangeOf(k)); };
    if (p.all > 0) for (U32 k = 0; k < Guard; ++k)
        if (p.hits >= (k == Crit && !(relic >> k & 1u) ? LoneCritHits : MinHits)) l.v[k] = ramp(k, p.part[k] / p.all);
    if (p.attacks >= MinMet && p.met > 0) { l.v[Guard] = ramp(Guard, p.guard / p.met); l.v[Evade] = ramp(Evade, p.evade / p.met); }
    const U32 full = (relic >> Item & 1u) ? ItemFull / 2 : ItemFull;
    l.v[Item] = static_cast<U8>((p.items > full ? full : p.items) * 100u / full);
    const U32 start = p.hits <= MinHits ? RelicStart : p.hits >= RelicEnd ? 0u : RelicStart * (RelicEnd - p.hits) / (RelicEnd - MinHits);
    for (U32 k = 0; k < Count; ++k) if ((relic >> k & 1u) && l.v[k] < start) l.v[k] = static_cast<U8>(start);
    return l;
}

// ---- the tags of one player attack
constexpr U32 TagStyle(U32 tag) noexcept {
    switch (tag) {
        case 100: return B(Charge); case 102: return B(Jump); case 105: return B(Arrow);
        case 111: case 112: return B(Skill);
        case 113: case 118: case 136: return B(Spell);
        case 122: return B(Art); case 123: return B(Ultimate); case 130: return B(Melee);
        default: return 0;
    }
}
inline U32 RowMask(UP row) noexcept {
    if (!row) return 0;
    U32 mask = 0;
    for (const UP off : {UP(0x4E), UP(0x4F), UP(0x1C8), UP(0x1C9), UP(0x1CA)}) mask |= TagStyle(Read<U8>(row + off));
    return mask;
}
using RowFn = UP (*)(U32) noexcept;
inline RowFn attackRow{};   // AtkParam_Pc (LocalRewardForge.cpp: the 震地 lookup)
struct Known { U32 attack, mask; };
inline Known known[256]{};   // under playLock; a run uses a few dozen attack ids
inline U32 AttackMask(U32 attack) noexcept {
    Known& k = known[(attack * 2654435761u) >> 24];
    if (k.attack == attack) return k.mask;
    U32 mask = 0;
    __try { mask = attackRow ? RowMask(attackRow(attack)) : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { mask = 0; }
    if (quest::SpellAttack(attack)) mask |= B(Spell);   // most spell rows carry no tag
    if (quest::ArrowAttack(attack)) mask |= B(Arrow);
    if (quest::SkillAttack(attack)) mask |= B(Skill);
    k = {attack, mask};
    return mask;
}

// ---- the victim's ailment gauges
struct Gauges { UP actor{}; int left[7]{}, procs[7]{}; bool ok{}; };
inline Gauges ReadGauges(UP actor) noexcept {
    Gauges g{}; g.actor = actor;
    __try {
        const UP mods = actor ? *reinterpret_cast<const UP*>(actor + 0x1B8) : 0;
        const UP m = mods ? *reinterpret_cast<const UP*>(mods + 0x20) : 0;
        if (!m || *reinterpret_cast<const UP*>(m) != imageBase + 0x2C113C8 || *reinterpret_cast<const UP*>(m + 8) != actor) return g;
        memcpy(g.left, reinterpret_cast<const void*>(m + 0x10), sizeof g.left);
        memcpy(g.procs, reinterpret_cast<const void*>(m + 0x64), sizeof g.procs);
        g.ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g.ok = false; }
    return g;
}
constexpr U32 GaugeStyle(U32 type) noexcept {   // poison, rot, bleed, deathblight, frost, sleep, madness
    return B(Ailment) | (type <= 1 ? B(Rot) : type == 2 ? B(Bleed) : type == 4 ? B(Frost) : 0u);
}
constexpr U32 Built(const Gauges& a, const Gauges& b) noexcept {
    if (!a.ok || !b.ok || a.actor != b.actor) return 0;
    U32 mask = 0;
    for (U32 t = 0; t < 7; ++t) if (b.left[t] < a.left[t] || b.procs[t] > a.procs[t]) mask |= GaugeStyle(t);
    return mask;
}

inline SRWLOCK playLock = SRWLOCK_INIT;   // hits, item use and defence settle on game threads
inline Play play{};
inline std::atomic<U32> relicStyles{};   // TakeRelics at the run start, 0 at the roundtable
inline Gauges lastGauge{};
inline std::uint64_t lastGaugeAt{}, lastCritAt{}, lastItemAt{};
inline U32 lastItem{};
inline std::atomic<std::uint64_t> lastEvadeAt{}, lastMetAt{};
inline std::atomic<U32> levelLogs{};
inline bool Counting() noexcept { return !quest::atHub.load(std::memory_order_relaxed); }

// Resolve-hit observer. before = the gauges ahead of the settlement. The on-hit effect that fills a gauge can also land just
// after it, so the next hit on the same enemy looks back once.
inline void Hit(const Gauges& before, UP victim, U32 attack, U32 domain, U32 damage, bool critical, std::uint64_t at) noexcept {
    if (!Counting()) return;
    const Gauges after = ReadGauges(victim);
    AcquireSRWLockExclusive(&playLock);
    if (critical && at - lastCritAt > 1500) { lastCritAt = at; ++play.crits; }
    U32 mask = domain == 1 ? AttackMask(attack) | (critical ? B(Crit) : 0u) : 0;
    if (mask) {
        mask |= Built(before, after);
        if (at - lastGaugeAt < 3000) mask |= Built(lastGauge, before);
    }
    if (after.ok) { lastGauge = after; lastGaugeAt = at; }
    AddHit(play, mask, damage);
    ReleaseSRWLockExclusive(&playLock);
}
inline Gauges Before(UP attacker, UP victim) noexcept {
    return Counting() && attacker && victim && attacker == LocalPlayer() ? ReadGauges(victim) : Gauges{};
}

// AtkParam_Npc row, once a roll (it asks every frame the hit overlaps).
inline void Evaded(UP player, UP descriptor) noexcept {
    const auto now = GetTickCount64();
    if (now - lastEvadeAt.load(std::memory_order_relaxed) < 700 || !descriptor || player != LocalPlayer() || !Counting()) return;
    const UP mods = Read<UP>(player + 0x1B8), action = mods ? Read<UP>(mods + 8) : 0;
    if (!action || !(Read<U8>(action + 0x58) & 2) || Read<int>(descriptor + 8, -1) != 0 || Read<int>(descriptor, -1) <= 0) return;
    const int anim = sinner_invasion::AnimNewest(player, nullptr) % 1000000;
    if (anim < 27000 || anim >= 28000) return;
    lastEvadeAt.store(now, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&playLock); AddMet(play, false, true); ReleaseSRWLockExclusive(&playLock);
}
// 0x43B1D9 / 0x43A1C7: a hit on the local player settles, guarded or not. A flurry counts once.
inline void Met(UP player, bool guarded) noexcept {
    const auto now = GetTickCount64();
    if (now - lastMetAt.load(std::memory_order_relaxed) < 300 || player != LocalPlayer() || !Counting()) return;
    lastMetAt.store(now, std::memory_order_relaxed);
    AcquireSRWLockExclusive(&playLock); AddMet(play, guarded, false); ReleaseSRWLockExclusive(&playLock);
}
// A 道具 leaves the bag through its use (both native paths can report one use).
inline void Used(UP player, U32 goods) noexcept {
    if (!player || player != LocalPlayer() || !relic_sys::items::Goods(goods) || !Counting()) return;
    const auto now = GetTickCount64();
    AcquireSRWLockExclusive(&playLock);
    if (goods != lastItem || now - lastItemAt > 300) ++play.items;
    lastItem = goods; lastItemAt = now;
    ReleaseSRWLockExclusive(&playLock);
}
inline std::atomic<U8> picked{};   // 潜在能力倾向 of the local tree (RelicSystem OpTree)
inline Level Own() noexcept {
    AcquireSRWLockShared(&playLock); Level l = Levels(play, relicStyles.load(std::memory_order_relaxed)); ReleaseSRWLockShared(&playLock);
    l.pick = picked.load(std::memory_order_relaxed);
    return l;
}
inline void Print(char* out, std::size_t size, const Level& l) noexcept {
    static constexpr const char* names[Count] = {"melee","charge","skill","spell","arrow","jump","art","ult","ailment","bleed","frost","rot","crit","guard","evade","item"};
    std::size_t n = 0; out[0] = 0;
    for (U32 k = 0; k < Count && n + 14 < size; ++k)
        if (l.v[k]) n += static_cast<std::size_t>(sprintf_s(out + n, size - n, "%s%s=%u", n ? "," : "", names[k], unsigned(l.v[k])));
    if (l.pick && n + 10 < size) n += static_cast<std::size_t>(sprintf_s(out + n, size - n, "%spick=%u", n ? "," : "", unsigned(l.pick)));
    if (!n) strcpy_s(out, size, "none");
}
// Relics can only be changed at the roundtable (OpEquip) and the room's rules are fixed at 出击: once a run is enough.
// RelicSystem.h Tick, where the run is live (also after a reconnect).
inline void TakeRelics() noexcept {
    const U32 named = relic_sys::peers::StyleOfRelics();
    relicStyles.store(named, std::memory_order_relaxed);
    Level by{}; for (U32 k = 0; k < Count; ++k) by.v[k] = static_cast<U8>(named >> k & 1u);
    char text[240]; Print(text, sizeof text, by);
    Log("STYLE_RELICS|%s", text);
}
// Update thread. A new expedition starts at the roundtable: nothing carries over.
inline void Tick(std::uint64_t now) noexcept {
    static std::uint64_t at{}; static Level shown{};
    if (now - at < 1000) return;
    at = now;
    if (!Counting()) {
        relicStyles.store(0, std::memory_order_relaxed);
        AcquireSRWLockExclusive(&playLock);
        const bool any = play.hits || play.attacks || play.crits || play.items;
        if (any) { const U32 serial = play.serial + 1; play = Play{}; play.serial = serial; lastGauge = Gauges{}; }
        ReleaseSRWLockExclusive(&playLock);
        if (any) { shown = Level{}; Log("STYLE_RESET|roundtable"); }
        return;
    }
    static std::uint64_t logged{};
    const Level l = Own();
    if (now - logged < 30000 || !memcmp(&l, &shown, sizeof l)) return;
    logged = now; shown = l;
    AcquireSRWLockShared(&playLock); const Play p = play; ReleaseSRWLockShared(&playLock);
    char text[240], relics[240]; Print(text, sizeof text, l);
    const U32 named = relicStyles.load(std::memory_order_relaxed);
    Level by{}; for (U32 k = 0; k < Count; ++k) by.v[k] = static_cast<U8>(named >> k & 1u);
    Print(relics, sizeof relics, by);
    if (levelLogs.fetch_add(1, std::memory_order_relaxed) < 400)
        Log("STYLE_PLAY|hits=%u|attacks_met=%u|guarded=%u|evaded=%u|crits=%u|crit_share=%u|items=%u|relics=%s|level=%s", p.hits, p.attacks,
            p.met > 0 ? U32(p.guard * 100 / p.met + 0.5) : 0u, p.met > 0 ? U32(p.evade * 100 / p.met + 0.5) : 0u, p.crits,
            p.all > 0 ? U32(p.part[Crit] * 100 / p.all + 0.5) : 0u, p.items, relics, text);
}

// ---- weights
inline constexpr U32 Pools[] = {4200600, 4200200, 4200220, 4200300, 4200680, 16511001, 16511002};   // not the blue 4200100 / 16511000
struct Row { UP row; U32 goods; Fit fit; std::uint16_t weight; };
struct Table { UP param{}; bool tried{}; U32 n{}; Row rows[768]{}; };
inline Table table{};   // game thread (reward generation)
struct Frame { bool on{}; };
struct Saved { UP row; std::uint16_t weight; };
inline thread_local Saved undo[4][768]{};   // a generation can run inside another
inline thread_local U32 undoN[4]{}, depth{};
inline std::atomic<U32> applyLogs{};
inline bool Same(const Row& r) noexcept {
    return Read<U32>(r.row + quest_odds::CategoryAt, ~0u) == quest_odds::GoodsCategory && Read<U32>(r.row + quest_odds::ItemAt, ~0u) == r.goods;
}
inline bool Load() noexcept {
    quest_odds::Group g{};
    if (!quest_odds::Abi() || !quest_odds::MakeGroup(g, Pools[0])) return false;
    if (table.param == g.param && table.tried) return table.n != 0;
    if (depth) return false;   // an outer generation's lean may still be in the rows
    table.param = g.param; table.tried = true; table.n = 0;
    U32 pools = 0, full = 0;
    for (const U32 pool : Pools) {
        quest_odds::Group h{};
        if (!quest_odds::MakeGroup(h, pool) || h.param != table.param || !h.count || h.count > 512) continue;
        ++pools;
        for (U32 i = 0; i < h.count; ++i) {
            const UP row = quest_odds::RowAt(h, i); if (!row) continue;
            const U32 goods = Read<U32>(row + quest_odds::ItemAt); const Fit fit = FitOf(goods);
            const auto weight = Read<std::uint16_t>(row + quest_odds::WeightAt);
            if (!(fit.styles | fit.cats) || !weight || Read<U32>(row + quest_odds::CategoryAt) != quest_odds::GoodsCategory) continue;
            if (table.n == std::size(table.rows)) { ++full; continue; }
            table.rows[table.n++] = {row, goods, fit, weight};
        }
    }
    Log("STYLE_ROWS|pools=%u|rows=%u|cards=%u|pick_cards=%u|dropped=%u", pools, table.n, U32(std::size(Cards)), U32(std::size(PickCards)), full);
    return table.n != 0;
}
// Every styled row = its own weight × this recipient's lean (an inner generation for somebody else must not inherit the
// outer one's). Restore puts back what was there.
// again: which of the two cards the recipient holds (MasterHeld | EchoHeld)
inline void Apply(const Level& l, U32 again, U32 lot, int source, Frame& f) noexcept {
    f.on = false;
    U32 any = l.pick; for (const U8 v : l.v) any |= v;
    if ((!any && !again && !depth) || depth >= std::size(undoN) || !Load()) return;
    const U32 d = depth++; f.on = true; undoN[d] = 0;
    U32 raised = 0;
    for (U32 i = 0; i < table.n; ++i) {
        const Row& r = table.rows[i];
        if (!Same(r)) {   // the table changed under us: take back what this pass wrote, find the rows again next time
            while (undoN[d]) { const Saved& s = undo[d][--undoN[d]]; quest_odds::Put(s.row, s.weight); }
            table.tried = false; break;
        }
        const U32 want = Scale(r.weight, Lean(l, r.fit)) * Repeat(r.goods, again);
        __try {
            auto* p = reinterpret_cast<volatile std::uint16_t*>(r.row + quest_odds::WeightAt);
            const std::uint16_t was = *p, to = static_cast<std::uint16_t>(want > 0xFFFFu ? 0xFFFFu : want);
            if (was == to) continue;
            undo[d][undoN[d]++] = {r.row, was};
            *p = to; ++raised;
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if ((any || again) && applyLogs.fetch_add(1, std::memory_order_relaxed) < 600) {
        char text[240]; Print(text, sizeof text, l);
        Log("STYLE_LEAN|lot=%u|recipient=%s|rows=%u|master_again=%u|echo_again=%u|level=%s", lot, source == 1 ? "local" : "teammate", raised, again & MasterHeld ? 1u : 0u, again & EchoHeld ? 1u : 0u, text);
    }
}
inline void Restore(Frame& f) noexcept {
    if (!f.on) return;
    f.on = false;
    const U32 d = --depth;
    while (undoN[d]) { const Saved& s = undo[d][--undoN[d]]; quest_odds::Put(s.row, s.weight); }
}
static_assert(std::is_trivially_destructible_v<Frame>);
// 1 = the local player (read now), 2 = a teammate (its Core's last message), 0 = unknown: no lean
inline int Of(UP actor, Level& l) noexcept {
    l = Level{};
    if (!actor) return 0;
    if (actor == LocalPlayer()) { l = Own(); return 1; }
    return relic_sys::peers::RecipientStyle(actor, l.v, l.pick) ? 2 : 0;
}
// The pre-open replacement and 刷新 pick for the local player with the same lean.
inline U32 Weighted(U32 goods, U32 weight) noexcept {
    const Fit fit = FitOf(goods);
    if (!(fit.styles | fit.cats)) return weight;
    return Scale(weight, Lean(Own(), fit)) * Repeat(goods, goods == quest_master::Card || goods == echo_release::Card ? reward_eligibility::HeldAgain(LocalPlayer()) : 0u);
}
} // namespace style
