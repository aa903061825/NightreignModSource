// 深渊 (internal: NightCurse): a pure difficulty mode under 永夜. Contract-style scoring: every curse tier adds its own
// points, every 100 points is one 深渊 level, and the enemies follow the level (no separate strength
// setting). Values are the discussion draft.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace shenyuan {

// ---- enemy strength by 深渊 level.: 深渊 0 = 深夜 3, 永夜's own floor (it was
// 深夜 1, weaker than a run without 深渊); two levels per 深夜 step, 深渊 4 = 深夜 5 (was 7); past it HP ×1.05 and attack
// ×1.02 a level (was ×1.10 / ×1.03). With the curses a boss fight now grows ~10% a level all the way (was 9% up to 深渊 7,
// 15% past it). Rewards, points and 逐级解锁 are unchanged.
struct Mult { double hp, atk; };
inline constexpr Mult kDepth[5] = {{1.55, 1.55}, {1.643, 1.845}, {1.758, 2.195}, {1.987, 3.051}, {2.106, 3.6}};   // 深夜 1–5
//the level's own HP and attack
// stop at 深渊 20; past it only the curses on the board raise them. Poise and resistances keep following the full level
// (PoiseBonus). Points, rewards and 逐级解锁 still follow the full level. Was 99.
inline constexpr int kStrengthMax = 20, kDeepBase = 2, kDeepTop = 4;   // 深渊 0 = 深夜 3 (kDepth[2]), 深渊 4 = 深夜 5
//  手动强度 (then 算分 / 面板到 20 才能调 / 深渊 50):
// once the curses reach 深渊 20 the player pulls the enemies further by hand, a level at a time up to 深渊 50's strength
// (HP ×1.05, attack ×1.02 a level, as before the cap); each level is worth 100 points like a curse level. Not in 勇敢举动.
inline constexpr int kPushMax = 30, kPushPoints = 100, kStrengthTop = kStrengthMax + kPushMax;
inline constexpr double kHpPast = 1.05, kAtkPast = 1.02;   // per level past 深夜 5
//  (高层玩家打深渊 73 太难): a 深渊 level past 50 only comes from 手动强度 (the curses
// alone stop at 43), and each such level raises the enemies HP ×1.04 / attack ×1.015 instead of ×1.05 / ×1.02. 深渊 73 =
// 7 push levels at the old rates + 23 eased: HP -20%, attack -11% against before (×1.03 / ×1.01 was option A). 50 and below unchanged.
inline constexpr int kEaseFrom = 50;
inline constexpr double kHpEase = 1.04, kAtkEase = 1.015;
// HP / attack for `past` levels beyond 深夜 5, the last `eased` of them at the eased rates
inline Mult PastScale(int past, int eased) {
    eased = std::clamp(eased, 0, std::max(0, past));
    return {std::pow(kHpPast, past - eased) * std::pow(kHpEase, eased), std::pow(kAtkPast, past - eased) * std::pow(kAtkEase, eased)};
}
// 手动强度 adds past 深渊 20's strength; up to 20 and everything but HP as any 普通 enemy. The regulation puts the 41 scarab
// NpcParam rows on correction group 7708 (vanilla: same rows as 7700, no enemy on it).
inline constexpr int kScarabGroup = 7708;
inline constexpr double kScarabShare = .20;
inline double ScarabHp(int past, int eased) {
    const double hp = PastScale(past, eased).hp, cap = std::pow(kHpPast, kStrengthMax - kDeepTop);
    return past <= kStrengthMax - kDeepTop ? hp : cap + kScarabShare * (hp - cap);
}
// Where a level sits: on 深夜 row `lo` (0-based), or `t` of the way to row lo + 1 (log scale), or `past` levels beyond 深夜 5.
struct DepthStep { int lo; double t; int past; };
inline DepthStep StepOf(int level) {
    level = std::clamp(level, 0, kStrengthTop);   // a strength: the level's own (to 20) plus 手动强度
    if (level >= kDeepTop) return {4, 0, level - kDeepTop};
    return {kDeepBase + level / 2, (level % 2) * .5, 0};
}
inline Mult Strength(int level, int eased = 0) {   // eased: how many of its levels sit past 深渊 50 (EasedOf)
    const DepthStep d = StepOf(level);
    const Mult a = kDepth[d.lo];
    if (d.past) { const Mult k = PastScale(d.past, eased); return {a.hp * k.hp, a.atk * k.atk}; }
    if (d.t <= 0) return a;
    const Mult b = kDepth[d.lo + 1];
    return {a.hp * std::pow(b.hp / a.hp, d.t), a.atk * std::pow(b.atk / a.atk, d.t)};
}
inline int DeepAnchor(int level) { const DepthStep d = StepOf(level); return d.past || d.t > 0 ? 0 : d.lo + 1; }   // 深夜 n it equals, else 0
inline int PoiseBonus(int level) { return level > 7 ? (level - 7) / 5 * 10 : 0; }   // 坚韧 / 异常抗性 +% (per level as before; the full level, not capped at 深渊 20)
// 第二天和夜晚的头目战 (夜王成型之后太简单): every 深渊 run,
// on top of the level, the curses and vanilla's own day-2 step (NpcParam.day2SpEffectID → 7400–7467: 普通 damage ×1.3–1.4,
// 精英 HP / damage ×1.4, 野外头目 ×1.3, 夜晚头目 about half ×1.2, 夜王 none), no points; the form of 头目加班 (damage
// dealt up, damage taken down, no HP; the cut covers ailment damage too).: half of the first draft (1.10 / .85, 1.10 / .80, 1.15 / .70).
struct Stage { double atk, cut; };
inline constexpr Stage kLaterDays = {1.05, .90};   // from day 2, every enemy
inline constexpr Stage kNightBoss = {1.05, .90};   // 夜晚头目, both nights
inline constexpr Stage kNightlord = {1.10, .80};   // 夜王 (on day 3, so with kLaterDays)

// ---- options (names with a wink, ailments under 敏感体质, enemy HP and attack merged per class,
// the two after-drink effects split into a 圣杯瓶 group, 特殊 / 卢恩 worth more, numbers spelled out)
enum class Group : uint8_t { Field, Ailment, Enemy, Player, Special, Resource, Flask, Team, Sinner, Count };   // Team: only with teammates (being revived, reviving), locked in solo
inline constexpr const char* kGroupName[] = {"环境", "敏感体质", "敌人", "玩家", "特殊", "资源", "圣杯瓶", "队伍", "罪人"};
enum class Target : uint8_t { None, Trash, Boss, Lord };
struct Option {
    const char* name;
    Group group;
    uint8_t tiers;          // 1 = on / off, 3 = 轻 / 中 / 重
    int points;             // per tier
    const char* effect[3];  // what each tier does (one entry when tiers == 1)
    const char* play;       // how it changes the run
    char grade;             // 'A' ready-made, 'M' one thing to verify first
    const char* how;        // design note: what it is built from
    int glyph;              // cell in the SY_GLYPHS atlas
    Target target = Target::None;
    double cutTier = 0, atkTier = 0;  // Target options: damage taken cut / attack added per tier (no HP any more)
    int req = -1;           // needs this option on first (turning that off turns this off too)
    int first = 0;          // extra points on the first tier only (仇家上门 60 / 90 / 120)
    bool lead = false;      // on the board right after its prerequisite, before that one's other unlocks (连夜追杀)
};
// Numbers follow small steps like vanilla's own +1 / +2. Where vanilla has
// the same debuff (the deep-relic negatives 68xxxxx), 中 = the vanilla value and 轻 / 重 sit either side of it.
inline constexpr Option kOptions[] = {
    // 环境: 永夜's own mechanics at their 永夜 strength
    // Storm hits trigger damage-based curses. Friendly fire is disabled for teammates
    // by AtkParam_Pc 12983000 (friendlyTarget 0).

    {"渡劫", Group::Field, 1, 100, {"战斗时身边不断落下红雷，敌人和自己都会被劈中"}, "", 'A', "永夜现成：天雷", 0},
    {"买一送一", Group::Field, 1, 100, {"打倒夜王后，另一位夜王接着登场"}, "", 'A', "永夜现成：夜王连战", 1},
    // the drain keeps HP below full, which is what 带病上阵 / 病上加病 / 越残越脆 wait for
    {"禁止摸鱼", Group::Field, 1, 90, {"不在战斗时血量慢慢流失，不会因此死亡"}, "", 'A', "永夜现成：侵蚀", 2},
    {"红温大军", Group::Field, 3, 30, {"红皮敌人变多", "红皮敌人明显变多", "红皮敌人大幅变多"}, "", 'A', "永夜现成：红皮敌人数量", 3},
    // 敏感体质: the vanilla on-hit buildups (6820000–6820600), cloned to new IDs; 中 = vanilla
    {"大动脉外露", Group::Ailment, 3, 25, {"每次受伤积累出血 30", "每次受伤积累出血 55", "每次受伤积累出血 80"}, "", 'A', "克隆原版 6820300（55）", 4},
    {"神农尝百草", Group::Ailment, 3, 25, {"每次受伤积累中毒 35", "每次受伤积累中毒 65", "每次受伤积累中毒 95"}, "", 'A', "克隆原版 6820000（65）", 5},
    {"原地开花", Group::Ailment, 3, 25, {"每次受伤积累猩红腐败 30", "每次受伤积累猩红腐败 55", "每次受伤积累猩红腐败 80"}, "", 'A', "克隆原版 6820100（55）", 6},
    {"美丽冻人", Group::Ailment, 3, 25, {"每次受伤积累冻伤 30", "每次受伤积累冻伤 55", "每次受伤积累冻伤 80"}, "", 'A', "克隆原版 6820200（55）", 7},
    {"倒头就睡", Group::Ailment, 3, 25, {"每次受伤积累睡眠 25", "每次受伤积累睡眠 50", "每次受伤积累睡眠 75"}, "", 'A', "克隆原版 6820500（50）", 8},
    {"精神状态良好", Group::Ailment, 3, 45, {"每次受伤积累发狂 25", "每次受伤积累发狂 50", "每次受伤积累发狂 75"}, "", 'A', "克隆原版 6820400（50）", 9},
    //retired. 0 tiers = never shown, drawn, packed above 0 or
    // applied; the slot stays so saved sets, presets and the packed tiers keep their order.
    {"骤死", Group::Ailment, 0, 50, {"每次受伤积累死亡 20", "每次受伤积累死亡 40", "每次受伤积累死亡 60"}, "", 'A', "克隆原版 6820600（40）", 10},
    // 敌人: one enemy class at a time, HP and attack together (出击前的修正行补丁)
    //no more HP on top of the level's.
    {"杂鱼不杂", Group::Enemy, 3, 40, {"普通敌人 造成的伤害 +10%　受到的伤害 -10%", "普通敌人 造成的伤害 +20%　受到的伤害 -20%", "普通敌人 造成的伤害 +30%　受到的伤害 -30%"}, "", 'A', "杂兵类修正行：五种攻击倍率 ×1.1／1.2／1.3，八种减伤 ×0.9／0.8／0.7", 12, Target::Trash, .10, .10},
    //  (头目加班 70)
    {"头目加班", Group::Enemy, 3, 90, {"头目、精英和夜王 造成的伤害 +10%　受到的伤害 -10%", "头目、精英和夜王 造成的伤害 +20%　受到的伤害 -20%", "头目、精英和夜王 造成的伤害 +30%　受到的伤害 -30%"}, "", 'A', "头目和精英修正行（野外、监牢、夜晚头目，普通敌人里最强的一档；不含夜晚入侵者）和夜王修正行：攻击倍率和减伤同上", 14, Target::Boss, .10, .10},
    // merged into 头目加班; retired like 骤死 (slot kept)
    {"夜王觉醒", Group::Enemy, 0, 40, {"夜王 造成的伤害 +10%　受到的伤害 -10%", "夜王 造成的伤害 +20%　受到的伤害 -20%", "夜王 造成的伤害 +30%　受到的伤害 -30%"}, "", 'A', "已并入头目加班", 16, Target::Lord, .10, .10},
    {"稳如老狗", Group::Enemy, 3, 20, {"所有敌人的强韧度 +15%", "所有敌人的强韧度 +30%", "所有敌人的强韧度 +45%"}, "", 'A', "乘敌人修正行自带的 saReceiveDamageRate（受到的削韧）", 17},
    // 圣杯瓶
    {"昏睡红茶", Group::Flask, 3, 25, {"每喝一次圣杯瓶，积累睡眠 50", "每喝一次圣杯瓶，积累睡眠 100", "每喝一次圣杯瓶，积累睡眠 150"}, "", 'A', "原版 6851000 未实装，克隆受伤睡眠改成喝瓶触发（50/100/150）", 18},
    {"喝药手软", Group::Flask, 3, 20, {"喝圣杯瓶后 5 秒内，造成的伤害 -5%", "喝圣杯瓶后 5 秒内，造成的伤害 -10%", "喝圣杯瓶后 5 秒内，造成的伤害 -15%"}, "", 'A', "参照原版 6851200（血量不满时伤害 -8.5%），喝瓶触发", 31},
    {"趁你喝药", Group::Flask, 3, 20, {"喝圣杯瓶的动作中，受到的伤害 +25%", "喝圣杯瓶的动作中，受到的伤害 +45%", "喝圣杯瓶的动作中，受到的伤害 +65%"}, "", 'A', "克隆原版 6850900（+45%）", 32},
    // 玩家
    {"元气大伤", Group::Team, 3, 25, {"被救起后 60 秒内，血量上限 -15%", "被救起后 60 秒内，血量上限 -25%", "被救起后 60 秒内，血量上限 -35%"}, "", 'A', "克隆原版 6851700（-25%）", 20},
    //merged into 强弩之末; retired like 骤死 (slot kept, saved tiers move over)
    {"越残越脆", Group::Player, 0, 30, {"血量低于一半时，受到的伤害 +15%"}, "", 'A', "已并入强弩之末", 21},
    {"纸片人", Group::Player, 3, 20, {"自己的强韧度 -10%", "自己的强韧度 -20%", "自己的强韧度 -30%"}, "", 'A', "强韧度（挨打时会不会被打断）反向；原版遗物强韧度 +1 约 5%", 22},
    {"气喘吁吁", Group::Player, 1, 20, {"精力恢复速度 -15%"}, "", 'A', "staminaRecoverChangeSpeed", 23},
    {"身体被掏空", Group::Player, 1, 25, {"精力用光时，精力恢复速度 -20，持续 2 秒"}, "", 'A', "精力为 0 时挂 2 秒 staminaRecoverChangeSpeed -20", 33},
    {"临阵忘招", Group::Player, 1, 25, {"技艺的冷却时间 +20%"}, "", 'A', "原版缩短冷却 +1 = -5%，这里反过来", 24},
    {"憋大招", Group::Player, 1, 25, {"绝招量表积累速度 -15%"}, "", 'A', "克隆原版 6840200（-15%）", 25},
    {"万人迷", Group::Player, 1, 55, {"敌人发现你的距离 +30%，追你更远、更久才放弃"}, "", 'A', "sightSearch / hearingSearch 反向；所有敌人的追击距离和忘掉你的时间 ×2（NpcThinkParam）", 26},
    // 特殊
    {"打了鸡血", Group::Special, 3, 70, {"头目和精英带振奋香药：挡下前 1 次伤害", "头目和精英带振奋香药：挡下前 2 次伤害", "头目和精英带振奋香药：挡下前 3 次伤害"}, "", 'M', "照搬 ER 振奋香药的效果行（次数和攻击加成照 ER 原值），挂到头目和精英身上", 27},
    //25 -> 40
    {"刮痧", Group::Special, 3, 50, {"攻击有 3% 的几率掠过敌人，只打出 1% 伤害", "攻击有 5% 的几率掠过敌人，只打出 1% 伤害", "攻击有 8% 的几率掠过敌人，只打出 1% 伤害"}, "", 'A', "克隆武器词条「攻击偶尔会掠过目标」+1 3%／+2 5%，第 3 档 8%", 28},
    // 资源
    {"打白工", Group::Resource, 3, 30, {"击败敌人获得的卢恩 -10%", "击败敌人获得的卢恩 -20%", "击败敌人获得的卢恩 -30%"}, "", 'A', "克隆原版 6840000（-10%）", 29},
    {"通货膨胀", Group::Resource, 3, 25, {"商人的价格 +15%", "商人的价格 +30%", "商人的价格 +50%"}, "", 'A', "出击时改 ShopLineupParam 价格倍率", 30},
    // 敏感体质 (lower the player's own ailment resistance too; appended so saved Tiers keep their order)
    {"弱不禁风", Group::Ailment, 3, 25, {"所有异常抗性 -40", "所有异常抗性 -80", "所有异常抗性 -120"}, "", 'A', "克隆原版 6850200（七种抗性各 -80 点）", 34},
    {"一病不起", Group::Ailment, 3, 25, {"异常发作时受到的伤害 +15%", "异常发作时受到的伤害 +25%", "异常发作时受到的伤害 +40%"}, "", 'A', "克隆原版 8830000（xxxDamageRate 125）", 35},
    // Additional options include vanilla 深夜 penalties. Append to keep saved tier indices stable.
    {"脆皮大学生", Group::Player, 3, 25, {"血量上限 -5%", "血量上限 -10%", "血量上限 -15%"}, "", 'A', "maxHpRate；深夜原版 8760000 是 -4%", 36},
    //merged into 药石无医; retired like 骤死 (slot kept, saved tiers move over)
    {"兑水", Group::Flask, 0, 25, {"圣杯瓶的回复量 -15%", "圣杯瓶的回复量 -25%", "圣杯瓶的回复量 -35%"}, "", 'A', "已并入药石无医", 37},
    {"三分毒", Group::Flask, 3, 20, {"喝圣杯瓶后 10 秒内，异常抗性 -40", "喝圣杯瓶后 10 秒内，异常抗性 -80", "喝圣杯瓶后 10 秒内，异常抗性 -120"}, "", 'A', "喝瓶触发（同 6850900）挂 6850200 同款抗性降低", 38},
    {"力不从心", Group::Player, 3, 20, {"精力消耗 +10%", "精力消耗 +20%", "精力消耗 +30%"}, "", 'A', "consumeStaminaRate", 39},
    {"非酋", Group::Resource, 3, 20, {"敌人掉落道具的几率 -15%", "敌人掉落道具的几率 -30%", "敌人掉落道具的几率 -45%"}, "", 'A', "itemDropRate 反向（发现力降低）", 40},
    // 越残越脆 merged in (30 + 20 × 3 -> 30 a tier)
    {"强弩之末", Group::Player, 3, 30, {"血量低于一半时，受到的伤害 +10%　造成的伤害 -10%", "血量低于一半时，受到的伤害 +15%　造成的伤害 -15%", "血量低于一半时，受到的伤害 +20%　造成的伤害 -20%"}, "", 'A', "参照原版 6810100（受到伤害）和 6851200（造成伤害），都加 conditionHp ≤ 50%", 41},
    //the rot half is 病上加病 at the end
    {"带病上阵", Group::Ailment, 1, 25, {"血量不满时，持续积累中毒"}, "", 'A', "克隆原版 6851300", 42},
    // +15 / +30 / +45% (was 25 / 45 / 65: rolling is everyone's defence)
    {"滚出破绽", Group::Player, 3, 25, {"翻滚后的一瞬间，受到的伤害 +15%", "翻滚后的一瞬间，受到的伤害 +30%", "翻滚后的一瞬间，受到的伤害 +45%"}, "", 'A', "克隆原版 6850700（+45%），轻／中减到 15／30", 43},
    {"一蹶不振", Group::Team, 3, 25, {"被救起后 60 秒内，造成的伤害 -10%", "被救起后 60 秒内，造成的伤害 -20%", "被救起后 60 秒内，造成的伤害 -30%"}, "", 'A', "克隆原版 6851700 的倒地触发，子效果换成攻击降低", 44},
    {"扶不起", Group::Team, 3, 20, {"救起倒地队友要打的量 +25%", "救起倒地队友要打的量 +50%", "救起倒地队友要打的量 +100%"}, "", 'A', "GameSystemCommonParam 救人进度 40／90／240 加倍", 45},
    {"狗急跳墙", Group::Enemy, 3, 30, {"敌人血量低于一半时，攻击 +10%", "敌人血量低于一半时，攻击 +20%", "敌人血量低于一半时，攻击 +30%"}, "", 'M', "修正行挂 cycle → conditionHp 50 攻击加成（同原版 14890）", 46},
    {"回光返照", Group::Enemy, 3, 40, {"头目和精英第一次掉到一半血以下时，回复 10% 血量", "头目和精英第一次掉到一半血以下时，回复 20% 血量", "头目和精英第一次掉到一半血以下时，回复 30% 血量"}, "", 'M', "头目和精英修正行挂 cycle → conditionHp 50 一次性回血（同原版 3513）", 47, Target::None, 0, 0, 12},
    {"落汤鸡", Group::Field, 3, 25, {"被黑夜雨淋到的伤害 ×1.5", "被黑夜雨淋到的伤害 ×2", "被黑夜雨淋到的伤害 ×2.5"}, "", 'A', "克隆深夜原版 8770000（rainDamageCorrection 2）", 48},
    {"夜长梦多", Group::Field, 1, 30, {"时间越接近夜晚，受到的伤害越高"}, "", 'A', "克隆深夜原版 8771000（原生按时间加伤）", 49},
    {"虚得发慌", Group::Player, 3, 20, {"精力不到一半时，受到的伤害 +5%", "精力不到一半时，受到的伤害 +10%", "精力不到一半时，受到的伤害 +15%"}, "", 'A', "克隆深夜原版 8813100（conditionStamina 50）", 50},
    // 兑水 merges into the penalty for every heal (25 + 25 -> 50 per tier).
    {"药石无医", Group::Player, 3, 50, {"所有回复量 -15%", "所有回复量 -25%", "所有回复量 -35%"}, "", 'A', "圣杯瓶 changeHpEstusFlaskCorrectRate（克隆原版 6840100 的 0.85）和其它恢复 hpRecoverRate 一起降", 51},
    // 罪人 (invasions like the vanilla night ones; HP / attack and poise as their own curses). Every minute in
    // the field one roll; the chance grows after each miss and resets when a sinner comes.: 5+5 / 5+10 / 10+15 (was
    // 5+10 / 10+15 / 20+20); no roll while a sinner is on the stage, except in a team of 3+ (up to 6 at once).
    // ( Core SinnerInvasion.h): the first roll 5 minutes after landing, at most 3 / 4 / 5
    // invasions a day, day-1 sinners weaker, one nobody has beaten 3 minutes after it came leaves.
    // (只留两档, ): two tiers, 轻 by day only, 重 also in the night-boss fights and the
    // nightlord's; one chance for both (5%, +5% a miss), 3 a day, 3 minutes after the stage empties (3+: after each invasion).
    // Points stay 30 a tier + first 30 (60 / 90); a saved 3 reads as 重.
    //仇家上门 is
    // 轻 alone (60); 重 is 连夜追杀 (+30, needs 仇家上门). A saved 2 or 3 reads as both (kSplit); the Core still gets one
    // 仇家上门 value, 1 + 连夜追杀 (dll_main.cpp), so it is unchanged.
    {"仇家上门", Group::Sinner, 1, 60, {"罪人入侵几率 5% 起，每分钟没来 +5%，只在白天判定"}, "落地 2 分钟后开始，每天最多 3 次，罪人走后隔 3 分钟；三人以上最多同时 6 名", 'M', "照原版黑夜入侵：显形动作 63020、提示「被其他世界的罪人入侵了！」、击败横幅；罪人池＝14 个新设计（含黑夜嘉豪）＋原版小据点入侵者 60 套；第 1 天的挂 1261008（血量 ×0.7 攻击 ×0.75）；两档，轻 不在前哨战（7501／7506）和夜王，重 也在；每天 3 次，场上清空后（三人以上：每次入侵后）冷却 3 分钟；轻为仇家上门（白天），重为仇家上门＋连夜追杀", 52},
    {"学成归来", Group::Sinner, 3, 35, {"入侵罪人 血量 +20%　攻击 +10%", "入侵罪人 血量 +40%　攻击 +20%", "入侵罪人 血量 +60%　攻击 +30%"}, "", 'M', "罪人出场时挂效果行（maxHpRate、五种攻击倍率），再补满血", 53, Target::None, 0, 0, 48},
    {"自带霸体", Group::Sinner, 3, 15, {"入侵罪人的强韧度 +25%", "入侵罪人的强韧度 +50%", "入侵罪人的强韧度 +75%"}, "", 'M', "罪人出场时挂效果行：受到的削韧 ×0.75／×0.5／×0.25（toughnessDamageCutRate）", 54, Target::None, 0, 0, 48},
    {"恼羞成怒", Group::Sinner, 3, 30, {"入侵罪人血量低于一半后，攻击 +20%", "入侵罪人血量低于一半后，攻击 +35%", "入侵罪人血量低于一半后，攻击 +50%"}, "", 'M', "罪人出场时挂效果行：conditionHp 50，五种攻击倍率 1.2／1.35／1.5", 55, Target::None, 0, 0, 48},
    {"皮糙肉厚", Group::Sinner, 3, 30, {"入侵罪人受到的伤害 -10%", "入侵罪人受到的伤害 -20%", "入侵罪人受到的伤害 -30%"}, "", 'M', "罪人出场时挂效果行：八种减伤倍率 ×0.9／×0.8／×0.7，六种异常伤害倍率 90／80／70（regulation 1261040..42）", 56, Target::None, 0, 0, 48},
    {"摇人围殴", Group::Sinner, 3, 50, {"每次入侵有 35% 几率多来一个罪人", "每次入侵有 70% 几率多来一个罪人", "每次入侵都来两个罪人"}, "", 'M', "调试运行时在同一次入侵里多生成一个罪人（各自出场、各自击败横幅）", 57, Target::None, 0, 0, 48},
    // 带病上阵's rot half on its own
    {"病上加病", Group::Ailment, 1, 40, {"血量不满时，持续积累猩红腐败"}, "", 'A', "克隆原版 6851400（原带病上阵第 2 档）", 19},
    {"百毒不侵", Group::Enemy, 3, 20, {"所有敌人 受到的异常伤害 -10%", "所有敌人 受到的异常伤害 -20%", "所有敌人 受到的异常伤害 -30%"}, "", 'M', "所有敌人修正行的出血、中毒、腐败、冻伤、睡眠、发狂伤害倍率 ×0.9／0.8／0.7，和杂鱼不杂、头目加班的减伤相乘", 58},
    //every tier also doubles deathblight (registCurseChangeRate 2); Core refreshes the
    // sinner's cached thresholds so the rows reach the first proc (SinnerBlight.h).
    {"异常免谈", Group::Sinner, 3, 15, {"入侵罪人的异常抗性 +25%，骤死抗性翻倍", "入侵罪人的异常抗性 +50%，骤死抗性翻倍", "入侵罪人的异常抗性 +75%，骤死抗性翻倍"}, "", 'M', "罪人出场时挂效果行：出血、中毒、腐败、冻伤、睡眠、发狂六种抗性倍率 ×1.25／×1.5／×1.75，咒死 ×2（registXxxChangeRate，同原版区域强度 7000 起），regulation 1261210..12", 59, Target::None, 0, 0, 48},
    // 仇家上门's old 重 on a tile of its own (see 仇家上门), right after it on the board
    {"连夜追杀", Group::Sinner, 1, 30, {"夜晚和夜王战也会判定罪人入侵"}, "", 'M', "Core 收到的仇家上门 = 1 + 本项（重档：夜晚头目战 7501／7506 和夜王 m16／m18／m19 也判定）", 60, Target::None, 0, 0, 48, 0, true},
};
inline constexpr int kOptionCount = int(std::size(kOptions));
using Tiers = std::array<uint8_t, kOptionCount>;

inline bool Shown(int i) { return kOptions[i].tiers > 0; }   // a retired option (0 tiers) has no tile and is never drawn
inline bool Unlocked(const Tiers& t, int i) { return kOptions[i].req < 0 || t[kOptions[i].req] > 0; }
inline bool Available(const Tiers& t, int i, bool solo) { return Unlocked(t, i) && !(solo && kOptions[i].group == Group::Team); }
inline void DropCoop(Tiers& t) { for (int i = 0; i < int(t.size()); ++i) if (kOptions[i].group == Group::Team) t[i] = 0; }   // solo
inline void DropLocked(Tiers& t) {   // after a change: anything whose prerequisite is off goes off (chains settle in a few passes)
    for (bool again = true; again;) {
        again = false;
        for (int i = 0; i < int(t.size()); ++i) if (t[i] && !Unlocked(t, i)) { t[i] = 0; again = true; }
    }
}
inline int OptionPoints(int i, int t) { t = std::clamp(t, 0, int(kOptions[i].tiers)); return t ? kOptions[i].points * t + kOptions[i].first : 0; }
inline int CursePoints(const Tiers& t) { int s = 0; for (int i = 0; i < kOptionCount; ++i) s += OptionPoints(i, t[i]); return s; }
inline int CurseCount(const Tiers& t) { int n = 0; for (auto v : t) n += v > 0; return n; }
inline int Total(const Tiers& t) { return CursePoints(t); }
inline int Level(int total) { return total / 100; }   // 深渊 N
// 逐级解锁: the best clear's level + 3, no clear = 深渊 3.
// best = the highest cleared total (ini BestTotal, -1 = none), so clears from before the gate count. 勇敢举动 goes no higher;
// a hand-picked board may: its rewards stop at RewardTop.
inline constexpr int kUnlockAhead = 3;
inline int UnlockedLevel(int best) { return (best < 0 ? 0 : Level(best)) + kUnlockAhead; }
inline int RewardTop(int best) { return UnlockedLevel(best) * 100 + 99; }   // the highest total that still pays
// A clear past the unlocked level moves the record at most 10 levels: a total beyond that
// records as the floor of best level + 10 (no clear = 深渊 0). Returns the new BestTotal (best itself when not higher).
inline constexpr int kRecordStep = 10;
inline int RecordedBest(int best, int total) {
    const int top = ((best < 0 ? 0 : Level(best)) + kRecordStep) * 100;
    return std::max(best, total < top + 100 ? total : top);
}
inline int StrengthTier(int level) { return std::clamp(level, 0, kStrengthMax); }
// 手动强度: a stored setting counts only while the curses alone reach 深渊 20
inline bool PushOpen(const Tiers& t) { return Level(Total(t)) >= kStrengthMax; }
inline int PushOf(const Tiers& t, int push) { return PushOpen(t) ? std::clamp(push, 0, kPushMax) : 0; }
inline int RunTotal(const Tiers& t, int push) { return Total(t) + kPushPoints * PushOf(t, push); }   // points with it
inline int RunStrength(const Tiers& t, int push) { return StrengthTier(Level(Total(t))) + PushOf(t, push); }   // 0..kStrengthTop
// the 手动强度 levels that sit past 深渊 50 (kEaseFrom), which raise the enemies at the eased rates
inline int EasedOf(int strength, int level) { return std::clamp(level - kEaseFrom, 0, std::max(0, strength - kStrengthMax)); }
inline int RunEased(const Tiers& t, int push) { return EasedOf(RunStrength(t, push), Level(RunTotal(t, push))); }
// rewards come from the total alone: 本局积分 = total, 暗痕倍率 grows linearly (深渊 0 ×1.0, 深渊 7 ×2.0)
inline double MurkMult(int total) { return 1.0 + total / 700.0; }

// ---- 勇敢举动: the player picks a 深渊 level; the curses are drawn at random up to it at 出击 and shown only
// after departure. Solo draws leave out 队伍 (no one to revive). Co-op left out 罪人 while invasions were solo only;
// co-op draws them too.
inline bool Drawable(int i, bool solo) { return Shown(i) && !(solo && kOptions[i].group == Group::Team); }
//禁用 ( → 6): up to six curses the draw
// leaves out, and with them whatever needs one of them first. Option indices in the order they were picked, -1 = an empty slot.
inline constexpr int kBanMax = 6;
using Bans = std::array<int8_t, kBanMax>;
inline constexpr Bans kNoBans = [] { Bans b{}; for (auto& v : b) v = -1; return b; }();
inline bool Banned(const Bans& b, int i) { for (auto v : b) if (v == i) return true; return false; }
inline int BanSlots(const Bans& b) { int n = 0; for (auto v : b) n += v >= 0; return n; }
// out of the draw: not drawn in this mode, banned, or behind a prerequisite that is
inline bool BanBlocked(const Bans& b, int i, bool solo) {
    for (int k = 0; i >= 0 && k <= kOptionCount; ++k, i = kOptions[i].req) if (!Drawable(i, solo) || Banned(b, i)) return true;
    return false;
}
// a ban that takes something out of this mode's draw: not one of another mode's (a 队伍 ban changes nothing in solo)
// nor one behind another ban (罪人深造 once 仇家上门 is banned)
inline bool BanCounts(const Bans& b, int v, bool solo) {
    return v >= 0 && v < kOptionCount && Drawable(v, solo) && (kOptions[v].req < 0 || !BanBlocked(b, kOptions[v].req, solo));
}
inline int BanCount(const Bans& b, bool solo) { int n = 0; for (auto v : b) n += BanCounts(b, v, solo); return n; }
// a ban list from untrusted text (ini, a teammate's draft): shown options only, no repeats, packed to the front
inline Bans CleanBans(const int* v, int n) {
    Bans b = kNoBans;
    int k = 0;
    for (int j = 0; j < n && k < kBanMax; ++j) if (v[j] >= 0 && v[j] < kOptionCount && Shown(v[j]) && !Banned(b, v[j])) b[k++] = int8_t(v[j]);
    return b;
}
inline int BraveTop(bool solo, const Bans& bans = kNoBans) {
    Tiers t{};
    for (int i = 0; i < kOptionCount; ++i) if (Drawable(i, solo) && !Banned(bans, i)) t[i] = uint8_t(kOptions[i].tiers);
    DropLocked(t);
    return Level(Total(t));
}
inline constexpr int kBraveMin = 1, kBraveDefault = 3;
// One tier at a time on a curse drawn from those that can still go up, until the total reaches 深渊 `level`. The last step
// starts at most 1 point below the level and adds at most 100 points, so the total stops inside that level. next(n) returns 0..n-1.
template <class Next> Tiers BraveDraw(int level, bool solo, Next&& next, const Bans& bans = kNoBans) {
    Tiers t{};
    const int floor = std::clamp(level, kBraveMin, BraveTop(solo, bans)) * 100;
    int open[kOptionCount];
    while (Total(t) < floor) {
        int n = 0;
        for (int i = 0; i < kOptionCount; ++i) if (Drawable(i, solo) && !Banned(bans, i) && Unlocked(t, i) && t[i] < kOptions[i].tiers) open[n++] = i;
        if (!n) break;
        ++t[open[int(next(n)) % n]];
    }
    return t;
}
constexpr bool StepsUpTo100() { for (const auto& o : kOptions) if (o.points > 100 || o.points + o.first > 100) return false; return true; }
static_assert(StepsUpTo100(), "a 勇敢举动 draw must stop inside the chosen level");
// its reward besides the opening seed: 积分 ×1.35, 5 less for each ban that counts (×1.3 … ×1.05 with all six). Was ×1.2
// with three bans;: six bans end where three did.
inline constexpr int kBravePercent = 135, kBanPercent = 5;
inline int BravePercent(int bans) { return kBravePercent - kBanPercent * std::clamp(bans, 0, kBanMax); }
inline int BravePoints(int total, int bans = 0) { return (total * BravePercent(bans) + 50) / 100; }
// enemy class multipliers after the targeted curses: attack (damage dealt) and damage taken
inline double TargetMult(const Tiers& t, Target which, bool attack) {
    double m = 1;
    for (int i = 0; i < kOptionCount; ++i) if (kOptions[i].target == which) m += attack ? kOptions[i].atkTier * t[i] : -kOptions[i].cutTier * t[i];
    return m;
}

// ---- 推荐方案: ready-made sets for players new to the page (one digit per option, option order)
inline constexpr int kCustomSlots = 4;   // the player's own sets, ini keys CustomN (tiers) and CustomNName
struct Preset { const char* name; const char* tiers; };   // taglines dropped (太AI了)
inline constexpr Preset kPresets[] = {
    {"初探", "000100000002200000000000000001"},
    {"小试", "000222000002211000000100000002"},
    {"硬仗", "100220102102222000001100000012"},
    {"深夜 5", "00032100210322200000011000002200000001"},
    {"梭哈", "9999999999999999999999999999999999999999999999999999999"},
};
// options merged into another; a saved tier on `from` moves onto `into` (the higher one stays)
struct Merged { int from, into; };
inline constexpr Merged kMerged[] = {{33, 47}, {19, 37}};   // 兑水 -> 药石无医, 越残越脆 -> 强弩之末
// an option split in two; a saved tier from `tier` up on `from` turns `into` on as well
struct Split { int from, tier, into; };
inline constexpr Split kSplit[] = {{48, 2, 57}};   // 仇家上门 重 -> 仇家上门 + 连夜追杀
// Tiers from one digit per option (presets, the ini's Tiers and CustomN): clamped to each option, merges carried over.
template <class Ch> Tiers TiersFromDigits(const Ch* v) {
    int raw[kOptionCount]{};
    for (int i = 0; i < kOptionCount && v[i]; ++i) if (v[i] >= Ch('0') && v[i] <= Ch('9')) raw[i] = int(v[i] - Ch('0'));
    Tiers t{};
    for (int i = 0; i < kOptionCount; ++i) t[i] = uint8_t(std::min(raw[i], int(kOptions[i].tiers)));
    for (const auto& m : kMerged) t[m.into] = uint8_t(std::max(int(t[m.into]), std::min(raw[m.from], int(kOptions[m.into].tiers))));
    for (const auto& m : kSplit) if (raw[m.from] >= m.tier) t[m.into] = uint8_t(std::max(int(t[m.into]), 1));
    DropLocked(t);
    return t;
}
inline Tiers PresetTiers(const Preset& p) { return TiersFromDigits(p.tiers); }

}  // namespace shenyuan
