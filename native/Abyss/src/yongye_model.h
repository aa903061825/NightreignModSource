// 夜咒: a new mode beside the old numeric 永夜. Curses stack freely and their sum is the 层数; the 层数 sets enemy
// stats (anchored on 深夜). Relics stay; each hero also has its own 天赋树. 夜烬 from every run raises the 夜烬等级,
// one 天赋点 per level; the highest cleared 层数 caps the level. Pure data and rules; no game or UI dependency.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "yongye_tree.h"

namespace yongye {

// ============================================================ 层数 → enemy stats
// Vanilla 深夜 normal-enemy multipliers (SpEffect 877001–877005), relative to a normal expedition.
struct Mult { double hp, atk; };
inline constexpr Mult kDepth[5] = {{1.55, 1.55}, {1.643, 1.845}, {1.758, 2.195}, {1.987, 3.051}, {2.106, 3.6}};
// Past 7 层 (= 深夜 5) every 层 adds a little attack and more health.
inline constexpr double kHpPerLayer = 1.08, kAtkPerLayer = 1.025;

// 0 = 深夜 1, 1 = 深夜 2, 2 = 深夜 3, 3–6 climb smoothly (log scale) to 深夜 4, 7 = 深夜 5, then on.
inline Mult LayerMult(int layers) {
    layers = std::max(layers, 0);
    if (layers <= 2) return kDepth[layers];
    auto lerp = [](double a, double b, double t) { return std::exp(std::log(a) + (std::log(b) - std::log(a)) * t); };
    if (layers <= 6) {
        const double t = (layers - 2) / 4.0;
        return {lerp(kDepth[2].hp, kDepth[3].hp, t), lerp(kDepth[2].atk, kDepth[3].atk, t)};
    }
    const int n = layers - 7;
    return {kDepth[4].hp * std::pow(kHpPerLayer, n), kDepth[4].atk * std::pow(kAtkPerLayer, n)};
}
// The 深夜 depth (1..5) a 层数 sits exactly on, else 0.
inline int DepthAnchor(int layers) { return layers == 0 ? 1 : layers == 1 ? 2 : layers == 2 ? 3 : layers == 6 ? 4 : layers == 7 ? 5 : 0; }
// "= 深夜 5" / "深夜 3 → 4" / "深夜 5 之上 3 层"
inline std::string DepthLabel(int layers) {
    char b[64];
    if (const int d = DepthAnchor(layers)) sprintf_s(b, "= 深夜 %d", d);
    else if (layers < 6) sprintf_s(b, "深夜 3 → 4");
    else sprintf_s(b, "深夜 5 之上 %d 层", layers - 7);
    return b;
}

// ============================================================ curses
// Where a curse comes from: reuse an existing 永夜 mechanic, turn a deep-relic downside into a curse, or new work.
enum class Tier : uint8_t { Reuse, Tweak, Original };
struct Curse {
    const char* name;
    const char* effect;   // what happens
    const char* play;     // how it changes play
    uint8_t layers;       // 层数 it adds
    Tier tier;
    const char* src;      // design note: the mechanic or relic downside it reuses
};
inline constexpr Curse kCurses[] = {
    {"天雷", "战斗时身边不断落下红雷，敌我都会被劈", "不能站桩输出，要边打边走位，还能引雷劈怪", 3, Tier::Reuse, "永夜现有「天雷」"},
    {"连战", "第三天连打两个夜王，中间不休息", "药和技艺要留到第二个夜王", 3, Tier::Reuse, "永夜现有「夜王连战」"},
    {"侵蚀", "不在战斗时血量慢慢流失，不会因此死亡", "不能慢慢跑图，要连着打", 1, Tier::Reuse, "永夜现有「侵蚀」"},
    {"群魔", "红皮敌人变多", "路线要绕开或专门清理", 2, Tier::Reuse, "永夜现有「红皮敌人数量」"},
    {"血咒", "受到伤害时积累出血", "不能硬吃伤害，连续挨打会爆血", 2, Tier::Tweak, "遗物负面 6820300"},
    {"霜咒", "受到伤害时积累冻伤", "冻伤后受伤更多", 2, Tier::Tweak, "遗物负面 6820200"},
    {"腐咒", "受到伤害时积累猩红腐败", "腐败持续掉血，需要备解药", 2, Tier::Tweak, "遗物负面 6820100"},
    {"眠咒", "受到伤害时积累睡眠", "被打太多会睡着，团战非常危险", 3, Tier::Tweak, "遗物负面 6820500"},
    {"狂咒", "受到伤害时积累发狂", "发狂掉血又掉专注，法系压力大", 2, Tier::Tweak, "遗物负面 6820400"},
    {"迟滞", "闪避结束的瞬间受到伤害增加", "不能乱滚，要看准再闪", 2, Tier::Tweak, "遗物负面 6850700"},
    {"疲影", "连续闪避时受到伤害增加", "用跑位和防御代替连滚", 2, Tier::Tweak, "遗物负面 6850800"},
    {"破瓶", "喝圣杯瓶的动作中受到伤害增加", "找安全时机再喝", 1, Tier::Tweak, "遗物负面 6850900"},
    {"枯瓶", "圣杯瓶恢复量降低", "回血更依赖技能和道具", 1, Tier::Tweak, "遗物负面 6840100"},
    {"残躯", "血量不满时造成伤害降低", "奖励无伤；挨打后先回血再输出", 1, Tier::Tweak, "遗物负面 6851200"},
    {"断魂", "濒死时血量上限降低", "倒地代价大，救人后要护着队友", 2, Tier::Tweak, "遗物负面 6851700"},
    {"滞怒", "绝招量表累积变慢", "绝招要省着用", 1, Tier::Tweak, "遗物负面 6840200"},
    {"贪夜", "获得的卢恩减少", "升级变慢，要更会挑怪", 1, Tier::Tweak, "遗物负面 6840000"},
    {"余烬", "敌人死亡时原地留下短暂火焰", "近战击杀后要立刻离开", 2, Tier::Original, "新做：敌人死亡时生成火焰子弹"},
};
inline constexpr int kCurseCount = int(sizeof(kCurses) / sizeof(kCurses[0]));
using CurseSet = uint32_t;  // bit i = kCurses[i]
inline constexpr CurseSet kAllCurses = (1u << kCurseCount) - 1;

inline constexpr int CurseCount(CurseSet s) { int n = 0; for (int i = 0; i < kCurseCount; ++i) n += (s >> i) & 1; return n; }
// The 层数 is just the sum of the chosen curses; they all stack.
inline constexpr int LayersOf(CurseSet s) { int l = 0; for (int i = 0; i < kCurseCount; ++i) if ((s >> i) & 1) l += kCurses[i].layers; return l; }
inline constexpr int MaxLayers() { return LayersOf(kAllCurses); }

// ============================================================ 夜烬 and 夜烬等级
// Every run pays 夜烬, win or lose. 夜烬 is experience: it raises the 夜烬等级, one 天赋点 per level, each level a
// little dearer than the last. The highest 层数 ever cleared sets the level cap (a few achievements add to it);
// 夜烬 past the cap stays banked and counts as soon as the cap rises.
inline constexpr int kCapBase = 6, kCapPerLayer = 2;
inline constexpr int kLevelMax = 30;   // Level cap per hero
inline int CapFor(int bestCleared) { return kCapBase + kCapPerLayer * (std::max(bestCleared, -1) + 1); }
inline constexpr int kLevelCostBase = 40, kLevelCostStep = 5;
inline int LevelCost(int k) { return kLevelCostBase + kLevelCostStep * k; }   // 夜烬 from level k to k+1
// Level 夜烬 reaches, ignoring the cap; *into = 夜烬 already put toward the next level, *need = its price.
inline int LevelFromEmbers(long long embers, int* into = nullptr, int* need = nullptr) {
    int k = 0;
    while (embers >= LevelCost(k)) embers -= LevelCost(k++);
    if (into) *into = int(embers);
    if (need) *need = LevelCost(k);
    return k;
}
// One run: stage = bosses beaten (0 none, 1 第一夜, 2 第二夜, 3 夜王 = cleared). More 层数 pay more.
inline constexpr int kStageCount = 3;
inline constexpr int kStageEmbers[kStageCount] = {20, 30, 50};
inline constexpr const char* kStageNames[kStageCount] = {"第一夜 Boss", "第二夜 Boss", "夜王"};
inline double EmberMult(int layers) { return 1 + .1 * std::max(layers, 0); }
inline int StageEmbers(int layers, int s) { return int(std::lround(kStageEmbers[s] * EmberMult(layers))); }
inline int RunEmbers(int layers, int stage) { int e = 5; for (int s = 0; s < std::min(stage, kStageCount); ++s) e += StageEmbers(layers, s); return e; }

// ============================================================ 天赋
// One tree per hero (绝招 / 技艺 / 能力 / 属性), each allocated with the hero's own points; relics stay as they are, the
// hero-exclusive relic effects moved into these trees. Data and map layout are generated into yongye_tree.h: all heroes'
// slots share one table, hero h owns kHeroFrom[h] .. kHeroFrom[h + 1]. A node opens as soon as one of its parents holds a
// point; taking a node back to 0 takes back everything that can no longer be reached. A tiered node's levels replace
// each other. Siblings of an exclusive set (a 技艺's forms) shut each other: while one of them, or anything under it,
// holds points, the others stay closed. The 绝招 node (and a branch's info node) is lit from the start and holds the 绝招 in use; a node that only
// works with some 绝招 (kUltNeed) stays closed under the others.
inline constexpr int kTreeVersion = 71;   // kFrom70 maps builds saved before wall jumps became part of the ultimate.
                                          // 28: 追踪者 飞索 (改# split); tree-27 test saves move by node name (kFromLast)
                                          // 29: + 铁之眼 毒矢、致命洞察 (28 never shipped: kFromLast still maps tree-27 saves)
                                          // 30: r66 + 技艺次数 (追踪者／铁之眼)、绝境桩击、女爵 长幕／连演／轻步; kFromLast maps tree-29 (v4) saves
// (was 24)   // r33: 多选 options keep a count (2 bits each); tree-23 saves are widened on load
// (was 23)   // r32: 送葬者 祷告 hangs on 行囊 (祷告／战技 slots swapped); r29: generic trunk
//   // r24: 送葬者 燃血 / 速战 / 最后一程 / 乘势 / 孤注一掷 added, 3 绝招 hubs (slots moved)
// (was 15)   // r12: 送葬者's 通用 slots moved behind the map's
// (was 14)   // saved beside the builds; another layout's builds are dropped
inline constexpr int kPresets = 5;        // per hero (3 → 5, )

using Rank = uint64_t;   // a node's level; a 自选 node keeps its picked options as bits
// a 多选 option (the 出击 carry items) is taken up to kCountMax times;
// option k keeps its count in bits k * kCountBits .. k * kCountBits + 1. A single pick keeps one bit per option.
inline constexpr int kCountBits = 2, kCountMax = 3;
inline int CountAt(Rank v, int k) { return int((v >> (k * kCountBits)) & Rank(kCountMax)); }

inline const Choice* ChoiceIn(const Def& d) { return d.choice > 0 ? &kChoices[d.choice] : nullptr; }
inline int Popcount(uint64_t v) { int n = 0; for (; v; v &= v - 1) ++n; return n; }
inline int LowBit(uint64_t v) { int k = 0; if (!v) return -1; while (!((v >> k) & 1)) ++k; return k; }
// How many times option k is taken (a single pick: 0 or 1); all of them (a 多选 node: the copies in all).
inline int Taken(const Choice& c, Rank v, int k) { return c.kind == Pick::Multi ? CountAt(v, k) : int((v >> k) & 1); }
// several options at once (多选 with counts, or Set: each once, one bit per option like 单选)
inline bool IsMany(const Choice& c) { return c.kind == Pick::Multi || c.kind == Pick::Set; }
//  潜在能力倾向: a set whose every option is free shows no price and no points left
inline bool IsFree(const Choice& c) { if (c.kind != Pick::Set) return false; for (int k = 0; k < c.count; ++k) if (c.opts[k].cost) return false; return true; }
inline int TakenAll(const Choice& c, Rank v) { int t = 0; for (int k = 0; k < c.count; ++k) t += Taken(c, v, k); return t; }
inline int SetSize(int s) { return kSetStart[s] - kSetStart[s - 1]; }
inline int SetMember(int s, int k) { return kSetList[kSetStart[s - 1] + k]; }
inline int HeroFrom(int h) { return kHeroFrom[h]; }
inline int HeroTo(int h) { return kHeroFrom[h + 1]; }
inline bool IsUltRoot(int id) { return id == kUltRoot[kSlotHero[id]]; }
// Lit from the start without points: the 绝招 node and a branch's info node (技艺 / 能力: what the branch is about).
inline bool IsInfo(int id) { return (kDefs[id].flags & kFlagInfo) != 0; }
// The 技艺 form node: like the 绝招 node, a free pick of one form; nodes of the other forms are hidden and closed.
inline bool IsFormRoot(int id) { return id == kFormRoot[kSlotHero[id]]; }
// the 能力 pick (执行者 不屈／玛莲妮亚的意志): a free one-of like the 绝招 node; nodes of the other option show locked
inline bool IsPassRoot(int id) { return id == kPassRoot[kSlotHero[id]]; }
// A branch's free one-of picker (the 绝招 node, the 技艺 form node): option 0 counts as picked while nothing else is.
inline bool IsPickRoot(int id) { return IsUltRoot(id) || IsFormRoot(id) || IsPassRoot(id); }
inline bool IsLit(int id) { return IsPickRoot(id) || IsInfo(id); }
// the 通用 layer (转职, weapons, 战技 …) sits in a list beside the map; every item there is open from the start.
inline bool InPanel(int id) { return kSlots[id].arm == 3 && kCommonPanel[kSlotHero[id]]; }

// One hero's points (only its own slots hold any).
struct Build {
    Rank v[kSlotTotal]{};
    // the 绝招 in use: option k of hero h's 绝招 node (0 = the hero's own, also while nothing is picked)
    int Ult(int h) const { return Pick(kUltRoot[h]); }
    // the option in use on a pick root (0 = the first, also while nothing is picked)
    int Pick(int id) const { return v[id] ? LowBit(v[id]) : 0; }
    int Form(int h) const { return kFormRoot[h] >= 0 ? Pick(kFormRoot[h]) : 0; }
    int Pass(int h) const { return kPassRoot[h] >= 0 ? Pick(kPassRoot[h]) : 0; }
    bool Empty() const { for (Rank x : v) if (x) return false; return true; }
};

// a node as the 技艺 in use shows it (kFormAlt: 圣槌 → 血槌 under 猩红恍惚; same slot, points and effect)
// or once another node is taken (圣枪 → 猩红枪 with 血染穿刺)
inline const Def* FormAltOf(int h, const Build& b, int id) {
    for (int i = 0; i < kFormAltCount; ++i)
        if (kFormAlt[i].slot == id && ((kFormAlt[i].forms >> b.Form(h)) & 1) && (kFormAlt[i].need < 0 || b.v[kFormAlt[i].need]))
            return &kFormAlt[i].def;
    return nullptr;
}
inline const Def& DefIn(int h, const Build& b, int id) { const Def* a = FormAltOf(h, b, id); return a ? *a : kDefs[id]; }
inline const Def& DefOf(int h, const Build& b, int id) { return DefIn(h, b, id); }
// The direction a slot sits in (nullptr = none).
inline const char* LabelOf(int, const Build&, int id) { const int l = kSlots[id].label; return l == 255 ? nullptr : kLabelNames[l]; }
// 绝招 u of hero h.
inline const Option& UltOption(int h, int u) { const Choice* c = ChoiceIn(kDefs[kUltRoot[h]]); return c->opts[std::clamp(u, 0, c->count - 1)]; }
// The 绝招 node's option k is the one in use.
inline bool Picked(int h, const Build& b, int id, int k) {
    if (IsPickRoot(id)) return b.Pick(id) == k;
    if (const Choice* c = ChoiceIn(kDefs[id])) return Taken(*c, b.v[id], k) > 0;
    return ((b.v[id] >> k) & 1) != 0;
}
// The node works with the 绝招 in use.
inline bool UltOk(const Build& b, int id) { const uint32_t n = kUltNeed[id]; return !n || ((n >> b.Ult(kSlotHero[id])) & 1); }
// The node belongs to the 技艺 form in use (else it is hidden).
inline bool FormOk(const Build& b, int id) { const uint32_t n = kFormNeed[id]; return !n || ((n >> b.Form(kSlotHero[id])) & 1); }
// The node works with the 能力 in use.
inline bool PassOk(const Build& b, int id) { const uint32_t n = kPassNeed[id]; return !n || ((n >> b.Pass(kSlotHero[id])) & 1); }
//The first 绝招 a node works with  .
inline int UltNeeded(int id) { return kUltNeed[id] ? LowBit(kUltNeed[id]) : -1; }
inline int MaxRank(const Def& d) { return d.ranks; }
// Points a node holds at rank r.
inline int Cost(const Def& d, Rank r) {
    if (const Choice* c = ChoiceIn(d)) { int t = 0; for (int k = 0; k < c->count; ++k) t += c->opts[k].cost * Taken(*c, r, k); return t; }
    return d.cost * int(r);
}
inline int BuildSpent(int h, const Build& b, int from = 0, int to = kSlotTotal) {
    int t = 0;
    for (int j = from; j < to; ++j) if (b.v[j]) t += Cost(DefIn(h, b, j), b.v[j]);
    return t;
}
// ------------------------------------------------------------ 出击 gear
// A default pick (送葬者's own weapon) has option 0 in hand while nothing is picked: it counts as lit for its children.
inline bool IsDefaultPick(int id) { return kSlotDefault[id] != 0; }
// The options of a pick in use: the picked ones, or option 0 of a default pick while nothing is picked.
inline Rank InUse(const Build& b, int id) { return b.v[id] ? b.v[id] : IsDefaultPick(id) ? Rank(1) : Rank(0); }
// The gear hero h has in hand with this build (bit k = kGearName[k]).
inline uint32_t GearOf(const Build& b, int h) {
    uint32_t t = 0;
    for (int i = 0; i < kGearRules; ++i) {
        const GearRule& r = kGear[i];
        if (r.gives && kSlotHero[r.slot] == h && ((InUse(b, r.slot) >> r.opt) & 1)) t |= r.gives;
    }
    return t;
}
inline const GearRule* GearRuleOf(int id, int k) {
    for (int i = 0; i < kGearRules; ++i) if (kGear[i].slot == id && kGear[i].opt == k) return &kGear[i];
    return nullptr;
}
// Option k of pick id can be taken with the gear in hand (a 战技 the weapon can take, 魔法 with a 手杖 …).
inline bool GearOk(const Build& b, int id, int k) {
    const GearRule* r = GearRuleOf(id, k);
    return !r || !r->needs || (r->needs & GearOf(b, kSlotHero[id])) != 0;
}
// A pick none of whose options the gear in hand allows (魔法 without a 手杖).
inline bool GearShut(const Build& b, int id) {
    const Choice* c = ChoiceIn(kDefs[id]);
    if (!c || IsPickRoot(id)) return false;
    for (int k = 0; k < c->count; ++k) if (GearOk(b, id, k)) return false;
    return true;
}
// What a shut pick says: its options' common reason, else that the weapon in hand has none.
inline const char* GearShutWhy(int id) {
    const Choice* c = ChoiceIn(kDefs[id]);
    const char* why = nullptr;
    for (int k = 0; c && k < c->count; ++k) {
        const GearRule* r = GearRuleOf(id, k);
        if (!r || !r->needs) return "";
        if (why && strcmp(why, r->why)) return "当前武器无可用选项";
        why = r->why;
    }
    return why ? why : "";
}

inline bool Reachable(const Build& b, int id) {
    if (!UltOk(b, id) || !FormOk(b, id) || !PassOk(b, id)) return false;
    const Slot& s = kSlots[id];
    if (s.par[0] < 0 || InPanel(id)) return true;
    for (int p : s.par) if (p >= 0 && (b.v[p] || IsLit(p) || IsDefaultPick(p))) return true;   // the 绝招 node and info nodes are always lit
    return false;
}
inline bool Under(int id, int head) { for (int x : kHeads[id]) if (x == head) return true; return false; }
// The set member that shuts id (another member of a set above id holds points somewhere under it), else -1.
inline int BlockedBy(const Build& b, int id) {
    for (int head : kHeads[id]) {
        if (head < 0) break;
        const int s = kSlots[head].excl;
        for (int j = 0; j < kSlotTotal; ++j) {
            if (!b.v[j]) continue;
            for (int x : kHeads[j])
                if (x >= 0 && x != head && kSlots[x].excl == s) return x;
        }
    }
    return -1;
}
// Drops every node that can no longer be reached.
// every carried stack takes a slot of
// the item bar, 4 + one per 小型随身包 held (PlayerCommonParam 4 + PlayerGameData+0xD9). A stack
// with no free slot stays out of the bar, and the 黄金种子 comes after the carried goods: the picks leave it one.
inline constexpr int kBarSlots = 4, kBarKept = 1;
inline int CarryTaken(const Build& b, const CarryUse& e) {
    const Choice* c = b.v[e.slot] ? ChoiceIn(kDefs[e.slot]) : nullptr;
    return c ? std::min(Taken(*c, b.v[e.slot], e.opt), 3) : 0;
}
inline int CarryUsed(const Build& b) {
    int n = 0;
    for (int i = 0; i < kCarryCount; ++i) if (const int t = CarryTaken(b, kCarry[i])) n += kCarry[i].used[t - 1];
    return n;
}
inline int CarryRoom(const Build& b) {
    int n = kBarSlots - kBarKept;
    for (int i = 0; i < kCarryCount; ++i) if (kCarry[i].pouch) n += CarryTaken(b, kCarry[i]);
    return n;
}
inline void Prune(Build& b) {
    for (bool again = true; again;) {
        again = false;
        for (int j = 0; j < kSlotTotal; ++j) if (b.v[j] && !IsLit(j) && !Reachable(b, j)) { b.v[j] = 0; again = true; }
        // options the gear in hand no longer allows (another weapon: 战技 it cannot take; no 手杖: 魔法) come back
        for (int i = 0; i < kGearRules; ++i) {
            const GearRule& r = kGear[i];
            if (r.needs && ((b.v[r.slot] >> r.opt) & 1) && !GearOk(b, r.slot, r.opt)) { b.v[r.slot] &= ~(Rank(1) << r.opt); again = true; }
        }
        // carried goods past the bar (a pouch taken back) come back, the last ones first
        for (int i = kCarryCount - 1; i >= 0 && CarryUsed(b) > CarryRoom(b); --i) {
            const CarryUse& e = kCarry[i];
            while (!e.pouch && CarryTaken(b, e) && CarryUsed(b) > CarryRoom(b)) { b.v[e.slot] -= Rank(1) << (e.opt * kCountBits); again = true; }
        }
    }
}
// The build with set member `head` and everything under it cleared (switching to another member of its set).
inline Build Cleared(const Build& b, int head) {
    Build q = b;
    for (int j = 0; j < kSlotTotal; ++j) if (Under(j, head)) q.v[j] = 0;
    Prune(q);
    return q;
}
// The build with hero h's 绝招 k in use: nodes for the other 绝招 come back.
inline Build WithPick(const Build& b, int id, int k) {
    Build q = b;
    q.v[id] = k == 0 ? 0 : Rank(1) << k;
    Prune(q);
    return q;
}
inline Build WithUlt(int h, const Build& b, int k) { return WithPick(b, kUltRoot[h], k); }

// ============================================================ achievements
// Rewards are 夜烬, and for the hard ones a slightly higher level cap. Never skins, never hero unlocks.
enum class Goal : uint8_t { ClearLayers, CurseClears, Heroes, Runs, Clears, Embers, Level };
struct Achievement {
    const char* name; const char* desc; const char* group;
    Goal goal; uint32_t arg; int target;   // ClearLayers: arg = 层数; CurseClears: arg = curse mask; others: target count
    int embers, cap;
};
inline constexpr Achievement kAchievements[] = {
    {"初入长夜", "第一次通关夜咒（几层都行）", "通关", Goal::ClearLayers, 0, 1, 50, 0},
    {"渐入佳境", "通关夜咒 5 层", "通关", Goal::ClearLayers, 5, 1, 100, 0},
    {"夜咒行者", "通关夜咒 10 层", "通关", Goal::ClearLayers, 10, 1, 150, 1},
    {"深夜之主", "通关夜咒 15 层", "通关", Goal::ClearLayers, 15, 1, 200, 0},
    {"长夜无尽", "通关夜咒 20 层", "通关", Goal::ClearLayers, 20, 1, 300, 1},
    {"万咒加身", "通关夜咒 25 层", "通关", Goal::ClearLayers, 25, 1, 400, 0},
    {"夜咒终焉", "打开全部诅咒通关（33 层）", "通关", Goal::ClearLayers, uint32_t(MaxLayers()), 1, 600, 2},
    {"雷霆不惧", "开着「天雷」通关", "诅咒", Goal::CurseClears, 1u << 0, 1, 80, 0},
    {"连战连捷", "开着「连战」通关", "诅咒", Goal::CurseClears, 1u << 1, 1, 80, 0},
    {"百毒不侵", "分别开着血咒、霜咒、腐咒、眠咒、狂咒通关（可以分几局）", "诅咒", Goal::CurseClears, 0x1F0u, 5, 200, 0},
    {"步步为营", "分别开着迟滞、疲影、破瓶通关（可以分几局）", "诅咒", Goal::CurseClears, 0xE00u, 3, 150, 0},
    {"诅咒收藏家", "每一种诅咒都至少开着通关过一次", "诅咒", Goal::CurseClears, kAllCurses, kCurseCount, 400, 1},
    {"三人成行", "用 3 名不同的英雄通关", "英雄", Goal::Heroes, 0, 3, 100, 0},
    {"群英荟萃", "全部 10 名英雄都通关过", "英雄", Goal::Heroes, 0, kHeroCount, 300, 1},
    {"夜行初阶", "出击 10 次（输赢都算）", "历练", Goal::Runs, 0, 10, 80, 0},
    {"夜不能寐", "出击 50 次（输赢都算）", "历练", Goal::Runs, 0, 50, 250, 0},
    {"身经百战", "通关 25 次", "历练", Goal::Clears, 0, 25, 300, 0},
    {"积薪成火", "累计获得 5000 夜烬", "历练", Goal::Embers, 0, 5000, 200, 0},
    {"燎原之火", "累计获得 20000 夜烬", "历练", Goal::Embers, 0, 20000, 500, 0},
    {"登峰造极", "夜烬等级达到最高的 30 级", "历练", Goal::Level, 0, kLevelMax, 300, 0},
};
inline constexpr int kAchCount = int(sizeof(kAchievements) / sizeof(kAchievements[0]));

// ============================================================ player progress
struct Progress {
    int best = -1;                 // highest 层数 cleared (-1 = none yet)
    long long embers = 0;          // 夜烬 earned over all runs (levels never spend it)
    int runs = 0, clears = 0;
    uint32_t curseClears = 0;      // curses that were on in at least one clear
    uint32_t heroClears = 0;       // heroes that cleared at least once
    uint32_t achDone = 0;          // achievements already granted
    Build build[kHeroCount];       // every hero spends the full 夜烬等级 on its own tree

    int CapBonus() const { int t = 0; for (int i = 0; i < kAchCount; ++i) if ((achDone >> i) & 1) t += kAchievements[i].cap; return t; }
    int Cap() const { return std::min(kLevelMax, CapFor(best) + CapBonus()); }
    int Earned() const { return LevelFromEmbers(embers); }
    int Level() const { return std::min(Cap(), Earned()); }   // 夜烬等级 = 天赋点 each hero gets
    bool Capped() const { return Earned() >= Cap(); }
    const Def& DefAt(int h, int id) const { return DefIn(h, build[h], id); }
    Rank V(int h, int id) const { return build[h].v[id]; }
    int Held(int h, int id) const { return Cost(DefAt(h, id), build[h].v[id]); }
    int Spent(int h) const { return BuildSpent(h, build[h]); }
    int HeroSpent(int h) const { return Spent(h); }
    int Free(int h) const { return Level() - Spent(h); }
    int BranchSpent(int h, int br) const { int t = 0; for (int j = HeroFrom(h); j < HeroTo(h); ++j) if (kSlots[j].arm == br) t += Held(h, j); return t; }
    int Ult(int h) const { return build[h].Ult(h); }
};

// Where an achievement stands (0..target).
inline int AchValue(const Progress& p, const Achievement& a) {
    switch (a.goal) {
    case Goal::ClearLayers: return p.best >= int(a.arg) ? 1 : 0;
    case Goal::CurseClears: return Popcount(p.curseClears & a.arg);
    case Goal::Heroes: return Popcount(p.heroClears);
    case Goal::Runs: return p.runs;
    case Goal::Clears: return p.clears;
    case Goal::Embers: return int(std::min<long long>(p.embers, 1 << 30));
    case Goal::Level: return p.Level();
    }
    return 0;
}
// Grants every newly met achievement (its 夜烬 can complete another, so repeat until nothing changes).
// Returns the 夜烬 granted; the indices land in out[] (up to max).
inline int GrantAchievements(Progress& p, int* out = nullptr, int max = 0, int* count = nullptr) {
    int total = 0, n = 0;
    for (bool again = true; again;) {
        again = false;
        for (int i = 0; i < kAchCount; ++i) {
            if ((p.achDone >> i) & 1 || AchValue(p, kAchievements[i]) < kAchievements[i].target) continue;
            p.achDone |= 1u << i; p.embers += kAchievements[i].embers; total += kAchievements[i].embers;
            if (out && n < max) out[n] = i;
            ++n; again = true;
        }
    }
    if (count) *count = n;
    return total;
}

// ============================================================ allocation rules (hero h's build)
enum class Why : uint8_t { Ok, Maxed, Locked, Blocked, NoPoints, NoGear, NoRoom, SetFull, Clash };   // SetFull / Clash = 转职 rules // NoGear = the weapon in hand cannot take it; NoRoom = the item bar is full

// One more level (not for 自选 nodes: see CanChoose).
inline Why CanAdd(const Progress& p, int h, int id) {
    const Build& b = p.build[h];
    const Def& d = p.DefAt(h, id);
    if (ChoiceIn(d)) return Why::Locked;
    if (IsInfo(id) || int(b.v[id]) >= MaxRank(d)) return Why::Maxed;
    if (!Reachable(b, id)) return Why::Locked;
    if (BlockedBy(b, id) >= 0) return Why::Blocked;
    return p.Free(h) < d.cost ? Why::NoPoints : Why::Ok;
}
inline void Add(Progress& p, int h, int id) { ++p.build[h].v[id]; }

//the unlit nodes between a locked node and the lit part of
// its tree, the cheapest way up (each once, one level). A 自选 node, a shut set, or a node for another 绝招 / 技艺 / 能力
// ends a way. WayTo puts them in out[] nearest the root first and returns how many (-1: no way, 0: it is reachable).
inline bool WayOpen(const Progress& p, int h, int j) {
    const Build& b = p.build[h];
    const Def& d = p.DefAt(h, j);
    return !ChoiceIn(d) && !IsInfo(j) && !b.v[j] && MaxRank(d) >= 1 && UltOk(b, j) && FormOk(b, j) && PassOk(b, j) && BlockedBy(b, j) < 0;
}
inline int WayCost(const Progress& p, int h, int j, int16_t* memo, int16_t* via) {
    if (memo[j] != -2) return memo[j];
    memo[j] = -1;
    const Build& b = p.build[h];
    const Slot& s = kSlots[j];
    int best = -1, pick = -1;
    if (s.par[0] < 0 || InPanel(j)) best = 0;
    else for (int q : s.par) {
        if (q < 0) continue;
        if (b.v[q] || IsLit(q) || IsDefaultPick(q)) { best = 0; pick = -1; break; }
        if (!WayOpen(p, h, q)) continue;
        const int c = WayCost(p, h, q, memo, via);
        if (c < 0) continue;
        const int t = c + p.DefAt(h, q).cost;
        if (best < 0 || t < best) { best = t; pick = q; }
    }
    memo[j] = int16_t(best); via[j] = int16_t(pick);
    return best;
}
inline int WayTo(const Progress& p, int h, int id, int* out, int max) {
    const Build& b = p.build[h];
    if (!UltOk(b, id) || !FormOk(b, id) || !PassOk(b, id)) return -1;
    int16_t memo[kSlotTotal], via[kSlotTotal];
    for (int j = 0; j < kSlotTotal; ++j) { memo[j] = -2; via[j] = -1; }
    if (WayCost(p, h, id, memo, via) < 0) return -1;
    int n = 0;
    for (int q = via[id]; q >= 0; q = via[q]) { if (n >= max) return -1; out[n++] = q; }
    for (int a = 0, z = n - 1; a < z; ++a, --z) std::swap(out[a], out[z]);
    return n;
}
// The build with the way to id and id itself lit, and what it all costs; Why::Ok only if every step can be taken.
inline Why AddWay(const Progress& p, int h, int id, Progress& out, int& cost) {
    int way[64];
    const int n = WayTo(p, h, id, way, 64);
    out = p; cost = 0;
    if (n < 0) return Why::Locked;
    for (int k = 0; k < n; ++k) cost += p.DefAt(h, way[k]).cost;
    cost += p.DefAt(h, id).cost;
    if (p.Free(h) < cost) return Why::NoPoints;
    for (int k = 0; k < n; ++k) { if (CanAdd(out, h, way[k]) != Why::Ok) return Why::Locked; Add(out, h, way[k]); }
    const Why w = CanAdd(out, h, id);
    if (w == Why::Ok) Add(out, h, id);
    return w;
}

inline bool Chosen(const Build& b, int id, int k) {
    const Choice* c = ChoiceIn(kDefs[id]);
    return c ? Taken(*c, b.v[id], k) > 0 : ((b.v[id] >> k) & 1) != 0;
}
// a tree-23 save kept one bit per 多选 option; each picked one becomes a count of 1.
inline void WidenCounts(Build& b) {
    for (int j = 0; j < kSlotTotal; ++j) {
        const Choice* c = ChoiceIn(kDefs[j]);
        if (!c || c->kind != Pick::Multi || !b.v[j]) continue;
        Rank w = 0;
        for (int k = 0; k < c->count; ++k) if ((b.v[j] >> k) & 1) w |= Rank(1) << (k * kCountBits);
        b.v[j] = w;
    }
}
// 转职 options carry the stats they raise / lower
// (kOptStat). At most kStatPickMax per node; two clash when one raises a stat the other raises or lowers.
inline const OptStat* StatOf(int id, int k) {
    for (int i = 0; i < kOptStatCount; ++i) if (kOptStat[i].slot == id && kOptStat[i].opt == k) return &kOptStat[i];
    return nullptr;
}
inline bool Clash(const OptStat& a, const OptStat& b) { return (a.up & (b.up | b.down)) || (a.down & b.up); }
inline int ClashWith(Rank v, int id, int k) {   // the picked option of node id that option k clashes with, -1 = none
    const OptStat* s = StatOf(id, k);
    if (!s) return -1;
    for (int i = 0; i < kOptStatCount; ++i) {
        const OptStat& t = kOptStat[i];
        if (t.slot == id && t.opt != k && (v >> t.opt & 1) && Clash(*s, t)) return t.opt;
    }
    return -1;
}
inline int StatPicks(Rank v, int id) {
    int n = 0;
    for (int i = 0; i < kOptStatCount; ++i) n += kOptStat[i].slot == id && (v >> kOptStat[i].opt & 1);
    return n;
}

// The build after choosing option k: a single pick swaps (the old pick comes back); another 绝招 drops the nodes it
// does not work with.
inline Build AfterChoose(const Progress& p, int h, int id, int k) {
    if (IsPickRoot(id)) return WithPick(p.build[h], id, k);
    Build q = p.build[h];
    const Choice& c = *ChoiceIn(p.DefAt(h, id));
    if (c.kind == Pick::Multi) { if (CountAt(q.v[id], k) < kCountMax) q.v[id] += Rank(1) << (k * kCountBits); }   // one more
    else if (c.kind == Pick::Set) q.v[id] |= Rank(1) << k;   // one more option, the others stay
    else q.v[id] = Rank(1) << k;
    Prune(q);   // another weapon takes back the 战技 / 魔法 / 祷告 it cannot use
    return q;
}
inline Why CanChoose(const Progress& p, int h, int id, int k) {
    const Build& b = p.build[h];
    const Choice* c = ChoiceIn(p.DefAt(h, id));
    if (!c || k < 0 || k >= c->count) return Why::Locked;
    if (c->kind == Pick::Multi ? CountAt(b.v[id], k) >= kCountMax : Picked(h, b, id, k)) return Why::Maxed;
    if (!Reachable(b, id)) return Why::Locked;
    if (BlockedBy(b, id) >= 0) return Why::Blocked;
    if (!GearOk(b, id, k)) return Why::NoGear;
    if (StatOf(id, k)) {   // 转职
        if (StatPicks(b.v[id], id) >= kStatPickMax) return Why::SetFull;
        if (ClashWith(b.v[id], id, k) >= 0) return Why::Clash;
    }
    for (int i = 0; i < kCarryCount; ++i) {   // one more of a carried item still has to fit the bar (before Prune would trim)
        const CarryUse& e = kCarry[i];
        if (e.slot != id || e.opt != k || e.pouch) continue;
        const int t = CarryTaken(b, e);
        if (t < 3 && CarryUsed(b) - (t ? e.used[t - 1] : 0) + e.used[t] > CarryRoom(b)) return Why::NoRoom;
    }
    const Build q = AfterChoose(p, h, id, k);
    return BuildSpent(h, q) > p.Level() ? Why::NoPoints : Why::Ok;
}
inline void Choose(Progress& p, int h, int id, int k) { p.build[h] = AfterChoose(p, h, id, k); }

// Switching to id while set member `from` shuts it: from and everything under it come back first.
inline Why CanSwitch(const Progress& p, int h, int id, int from) {
    Progress t = p;
    t.build[h] = Cleared(p.build[h], from);
    if (BlockedBy(t.build[h], id) >= 0 || !Reachable(t.build[h], id)) return Why::Blocked;
    const Def& d = t.DefAt(h, id);
    if (ChoiceIn(d)) return Why::Ok;   // the picker opens after the switch
    return t.Free(h) < d.cost ? Why::NoPoints : Why::Ok;
}
inline void Switch(Progress& p, int h, int id, int from) {
    p.build[h] = Cleared(p.build[h], from);
    if (!ChoiceIn(p.DefAt(h, id)) && CanAdd(p, h, id) == Why::Ok) Add(p, h, id);
}

// The build after taking one level back (a 自选 node: option k, or everything with k < 0). Whatever can no longer be
// reached goes too.
inline Build AfterDrop(const Progress& p, int h, int id, int k = -1) {
    if (IsPickRoot(id)) return WithPick(p.build[h], id, 0);   // back to the first (the hero's own 绝招, 普通恍惚)
    Build q = p.build[h];
    const Def& d = p.DefAt(h, id);
    if (const Choice* c = ChoiceIn(d)) {
        if (k >= 0 && c->kind == Pick::Multi) { if (CountAt(q.v[id], k)) q.v[id] -= Rank(1) << (k * kCountBits); }   // one fewer
        else if (k >= 0 && c->kind == Pick::Set) q.v[id] &= ~(Rank(1) << k);   // that option only
        else q.v[id] = 0;
    } else if (q.v[id]) --q.v[id];
    Prune(q);
    return q;
}
inline bool CanDrop(const Progress& p, int h, int id, int k = -1) {
    const Rank v = p.build[h].v[id];
    return k >= 0 ? Chosen(p.build[h], id, k) : v != 0;
}
inline void Drop(Progress& p, int h, int id, int k = -1) { p.build[h] = AfterDrop(p, h, id, k); }
// the whole node back at once (every level, every pick); whatever can
// no longer be reached goes with it
inline Build AfterDropAll(const Progress& p, int h, int id) {
    if (IsPickRoot(id)) return WithPick(p.build[h], id, 0);
    Build q = p.build[h];
    q.v[id] = 0;
    Prune(q);
    return q;
}
inline void DropAll(Progress& p, int h, int id) { p.build[h] = AfterDropAll(p, h, id); }

// What a change takes back besides the node itself: how many other nodes and how many points in all.
struct Loss { int nodes, points; };
inline Loss LossOf(const Progress& p, int h, int id, const Build& q) {
    Loss l{0, p.Spent(h) - BuildSpent(h, q)};
    for (int j = 0; j < kSlotTotal; ++j) if (j != id && p.build[h].v[j] && !q.v[j]) ++l.nodes;
    return l;
}

// a saved build may break a pick rule it was made without (a 单选 holding several, 转职 over the limit or clashing,
// as older saves can): keep the first options that fit instead of letting Valid clear the whole hero.
inline void FitPicks(Build& b, int h) {
    for (int j = HeroFrom(h); j < HeroTo(h); ++j) {
        if (!(b.v[j] & (b.v[j] - 1))) continue;
        const Choice* c = ChoiceIn(DefIn(h, b, j));
        if (!c) continue;
        if (!IsMany(*c)) { b.v[j] &= ~(b.v[j] - 1); continue; }
        if (c->kind != Pick::Set) continue;
        Rank keep = 0;
        for (int k = 0; k < c->count; ++k)
            if ((b.v[j] >> k & 1) && (!StatOf(j, k) || (StatPicks(keep, j) < kStatPickMax && ClashWith(keep, j, k) < 0))) keep |= Rank(1) << k;
        b.v[j] = keep;
    }
}

// carried goods that cost more now (1 -> 2) can put a saved build
// over the level; they come back, the last ones first, instead of letting Valid clear the whole hero.
inline void FitCarryLevel(Build& b, int h, int level) {
    for (int i = kCarryCount - 1; i >= 0; --i) {
        const CarryUse& e = kCarry[i];
        if (e.slot < HeroFrom(h) || e.slot >= HeroTo(h)) continue;
        while (CarryTaken(b, e) && BuildSpent(h, b) > level) b.v[e.slot] -= Rank(1) << (e.opt * kCountBits);
    }
    Prune(b);
}

// Saved builds may come from an older layout or be hand-edited: every point must sit in the hero's own tree, be
// reachable, within its limits and paid for. An invalid build is cleared on load.
// the shape alone (no level check) — presets may hold more than the level allows until they are read.
inline bool ValidShape(const Build& b, int h) {
    for (int j = 0; j < kSlotTotal; ++j) {
        if (!b.v[j]) continue;
        if (j < HeroFrom(h) || j >= HeroTo(h)) return false;
        const Def& d = DefIn(h, b, j);
        if (const Choice* c = ChoiceIn(d)) {
            const int bits = c->kind == Pick::Multi ? c->count * kCountBits : c->count;
            if (bits < 64 && (b.v[j] >> bits)) return false;
            if (!IsMany(*c) && (b.v[j] & (b.v[j] - 1))) return false;   // Set keeps several bits
            if (StatPicks(b.v[j], j) > kStatPickMax) return false;   // 转职
            for (int k = 0; k < c->count; ++k) if ((b.v[j] >> k & 1) && ClashWith(b.v[j], j, k) >= 0) return false;
            for (int k = 0; k < c->count; ++k) if (Taken(*c, b.v[j], k) && !IsPickRoot(j) && !GearOk(b, j, k)) return false;
        } else if (b.v[j] > Rank(MaxRank(d))) return false;
        if (!IsPickRoot(j) && (!Reachable(b, j) || BlockedBy(b, j) >= 0)) return false;
    }
    // Shared builds can predate the extra grease rows. The local save loader already prunes overflow.
    return CarryUsed(b) <= CarryRoom(b);
}
inline bool Valid(const Progress& p, int h) { return ValidShape(p.build[h], h) && BuildSpent(h, p.build[h]) <= p.Level(); }

}  // namespace yongye
