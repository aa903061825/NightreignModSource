// 遗物 page model backed by the catalog. Core owns the relics
// (relic_api.h); this file only turns its records into what the page draws.
// - A relic = colour + 品阶 I..VI + one 特色 line + two numeric lines (catalog lines, some with a variant).
// - 核心遗物 = engine + 1..3 调律 (its 品阶 = the 调律 count); every 调律 has its own value (on its step).
// - Effects: one per (line, variant), plus one per (调律, value) made when a relic needs it.
// - Vessels are plain white (every socket takes every colour); the 7th socket is the 核心遗物's.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>
#include "relic_api.h"
#include "relic_catalog.generated.h"
#include "tune_rank.h"
#include "relic_custom.generated.h"   // 自制: every AttachEffect that puts a SpEffect on, by ID (gen/build_custom.py)

namespace relic {

inline constexpr int kGrades = 6;                      // I..VI
inline constexpr const char* kGradeName[7] = {"", "I", "II", "III", "IV", "V", "VI"};
inline constexpr int kUnlockDepth[7] = {0, 0, 1, 4, 7, 9, 12};   // first clear of 深渊 N unlocks the 品阶
inline int gPrice = 900;                               // P from Core (one 购买)
inline int UpgradeCost(int from, int to) { return relic_api::UpgradeCost(gPrice, from, to); }
inline int SellPrice() { return relic_api::SellPrice(gPrice); }
inline int DrawPrice(bool color, bool dir) { return relic_api::DrawPrice(gPrice, color, dir); }

enum class Kind : uint8_t { Func, Atk, Cond, Dr, Hp, Res, Stat, Other, Tune };
enum class Group : uint8_t { Attack, Defense, Stats, Other, Func, Core };
inline Group GroupOf(Kind k) {
    switch (k) {
    case Kind::Atk: case Kind::Cond: return Group::Attack;
    case Kind::Dr: return Group::Defense;
    case Kind::Hp: case Kind::Res: case Kind::Stat: return Group::Stats;
    case Kind::Other: return Group::Other;
    case Kind::Tune: return Group::Core;
    default: return Group::Func;
    }
}

struct Effect {
    const char* text;          // the line
    Kind kind;
    const char* tag;           // short label (value chips, totals)
    const char* fmt;           // value format ("+%g%%"); nullptr = no number
    float v[6];                // value at I..VI
    int8_t minGrade = 1;       // first 品阶 it can roll at
    const char* tag2 = nullptr;
    float v2[6] = {};
    int8_t dir = -1;           // 定向's 方向 (-1 none)
    bool pick = true;          // offered in the line lists (rolls today)
    bool pool = false;         // in the 抽取 pool (the pool view lists these)
    int8_t colour = -1, slot = -1;   // the line's colour, 0 特色 / 1 number
    int16_t line = -1;         // catalog line (词条 page: desc, extra rows, 品阶 mask)
    uint8_t grades = 0;        // 品阶 it rolls at (bit g-1)
    int16_t custom = -1;       // 自制: one of the game's lines (relic_custom row); no number
    const char* row = nullptr; // a 特色's short name when it sits in a number row
    bool bane = false;         // 自身异常诅咒: a 特色 with a cost (its name reads in the cost colour)
};
inline std::vector<Effect> kEffects;
inline int eCount = 0;
inline std::deque<std::string> gText;                  // stable storage for composed texts
inline std::vector<int> gLineBase;                     // catalog line -> its first effect
inline std::unordered_map<int, int> gTuneEff;          // tune * 256 + step -> effect
inline int kUnknown = 0;                               // a line Core could not name
inline int gCustomBase = 0;                            // 自制: the game's lines start here (one effect per relic_custom row)
inline const char* Keep(std::string s) { gText.push_back(std::move(s)); return gText.back().c_str(); }
// 〈...〉 in the name takes a short label; a label with its own clause is the whole line
inline std::string Compose(const char* name, const char* label) {
    if (!label) return name;
    if (strstr(label, "，")) return label;
    const char* a = strstr(name, "〈");
    const char* b = a ? strstr(a, "〉") : nullptr;
    if (!a || !b) return label;
    return std::string(name, a) + label + (b + strlen("〉"));
}
inline void BuildEffects() {
    if (!kEffects.empty()) return;
    using namespace relic_cat_ui;
    kEffects.push_back({"—", Kind::Func, "", nullptr, {}, 1, nullptr, {}, -1, false});
    kUnknown = 0;
    gLineBase.assign(kLines, -1);
    for (unsigned i = 0; i < kLines; ++i) {
        const Line& L = kLine[i];
        gLineBase[i] = int(kEffects.size());
        const int nv = L.nvar ? L.nvar : 1;
        int minG = 1;
        while (minG <= kGrades && !((L.grades >> (minG - 1)) & 1)) ++minG;
        for (int v = 0; v < nv; ++v) {
            const char* label = L.nvar ? kVarLabel[L.varOff + v] : nullptr;
            Effect e{};
            e.text = label ? Keep(Compose(L.name, label)) : L.name;
            e.kind = Kind(uint8_t(L.kind));
            e.fmt = L.fmt;
            for (int g = 0; g < 6; ++g) e.v[g] = L.v[g];
            e.minGrade = int8_t(std::min(minG, kGrades));
            e.dir = L.dir;
            e.pick = L.impl != 0;
            e.pool = L.impl == 1;   // 2 = works on owned relics, no longer rolled
            e.colour = int8_t(L.colour); e.slot = int8_t(L.slot); e.row = L.row;
            e.line = int16_t(i); e.grades = L.grades;
            e.bane = !strncmp(L.fid, "NF-curse-", 9);   // the catalog's CURSES
            if (*L.tag) e.tag = L.tag;
            else if (e.kind == Kind::Atk && label) e.tag = strstr(L.name, "三件") ? Keep(std::string("三件") + label) : label;
            else e.tag = e.text;
            kEffects.push_back(e);
        }
    }
    gCustomBase = int(kEffects.size());   // 自制: the game's lines, said by their name (or ID when unnamed)
    for (unsigned c = 0; c < relic_custom::kRows; ++c) {
        Effect e{};
        const auto& row = relic_custom::kRow[c];
        e.text = *row.name ? row.name : Keep(std::to_string(row.ae)); e.kind = Kind::Other; e.tag = e.text; e.fmt = nullptr;
        e.pick = false; e.custom = int16_t(c);
        kEffects.push_back(e);
    }
    eCount = int(kEffects.size());
}
inline int LineEffect(int line, int var) {   // line <= -2: 自制 line -2 - row
    if (line <= -2) { const unsigned c = unsigned(-2 - line); return c < relic_custom::kRows ? gCustomBase + int(c) : -1; }
    if (line < 0 || line >= int(gLineBase.size())) return -1;
    const auto& L = relic_cat_ui::kLine[line];
    const int nv = L.nvar ? L.nvar : 1;
    return gLineBase[line] + std::clamp(var, 0, nv - 1);
}
// a 调律 at one value: "N" in the words takes the number; % lines read 提升 / 减少 from the words
inline int TuneEffect(int t, int step) {
    using namespace relic_cat_ui;
    if (t < 0 || t >= int(kTunes)) return -1;
    const auto it = gTuneEff.find(t * 256 + step);
    if (it != gTuneEff.end()) return it->second;
    const Tune& T = kTune[t];
    const float val = std::round((T.lo + T.step * float(step)) * 10.f) / 10.f;
    char num[16]; snprintf(num, sizeof num, "%g", double(val));
    Effect e{};
    e.kind = Kind::Tune; e.tag = "";
    std::string text = T.text;
    const std::string unit = T.unit;
    if (unit == "N") {
        const size_t n = text.find('N');
        if (n != std::string::npos) text.replace(n, 1, num);
        e.fmt = nullptr;
    } else if (unit == "%") e.fmt = text.find("减少") != std::string::npos ? "-%g%%" : "+%g%%";
    else if (unit == "%/层") e.fmt = "+%g%%/层";
    else if (unit == "个") e.fmt = "%g个";
    else e.fmt = "+%g";
    e.text = Keep(text);
    for (float& x : e.v) x = val;
    e.pick = false;
    kEffects.push_back(e);
    eCount = int(kEffects.size());
    gTuneEff[t * 256 + step] = eCount - 1;
    return eCount - 1;
}
inline int PlanTune(int t, int raw) {
    if (t < 0 || t >= int(relic_cat_ui::kTunes)) return -1;
    const auto& T = relic_cat_ui::kTune[t];
    const int top = T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0;
    return TuneEffect(t, tune_rank::Read(t, raw, top));
}

//  抽取's 排除 (relic_api kBan*): an entry = one effect of the pool (a 〈…〉 line's variants one by one). Its pool: its
// colour's 特色 (0..3) or the numbers (4), as Core counts them (RelicSystem.h BanPool)
inline int BanPool(int e) { const Effect& f = kEffects[e]; return f.slot == 0 && f.colour >= 0 && f.colour < 4 ? f.colour : 4; }
inline int BanCapOf(int p) {
    int n = 0;
    for (int e = 0; e < eCount; ++e) if (kEffects[e].pool && kEffects[e].line >= 0 && BanPool(e) == p) ++n;
    return relic_api::BanCap(n);
}
inline uint32_t BanKeyOf(int e) { const int l = kEffects[e].line; return relic_api::BanKey(l, e - gLineBase[l]); }
inline bool IsFunc(int e) { return e >= 0 && kEffects[e].kind == Kind::Func; }
inline bool IsNumber(int e) { return e >= 0 && kEffects[e].kind != Kind::Func && kEffects[e].kind != Kind::Tune; }
// 定向's 方向 (CL_MenuText 136111 / 136113 / 136110 / 136112)
inline constexpr int kDirs = 4;
inline constexpr const char* kDirName[kDirs] = {"攻击力", "减伤率", "能力值", "技艺／绝招"};
inline int DirOf(int e) { return e < 0 ? -1 : kEffects[e].dir; }
inline float ValueAt(int e, int grade) { return e < 0 || grade < 1 ? 0.f : kEffects[e].v[std::clamp(grade, 1, kGrades) - 1]; }
// a change from x0 to x1 of this line's number: 3 better, 4 worse, 0 the same. A line whose VI number is below its I one
// (定时补给's gap) is better lower.
inline int Trend(int e, float x0, float x1) {
    const bool lower = e >= 0 && kEffects[e].v[kGrades - 1] < kEffects[e].v[0] - .001f;
    const float d = lower ? x0 - x1 : x1 - x0;
    return d > .001f ? 3 : d < -.001f ? 4 : 0;
}
inline std::string Fmt(const char* fmt, float v) {
    std::string out;
    char num[16];
    snprintf(num, sizeof num, "%g", double(v));
    for (const char* q = fmt; *q; ++q) {
        if (q[0] == '%' && q[1] == 'g') { out += num; ++q; }
        else if (q[0] == '%' && q[1] == '%') { out += '%'; ++q; }
        else out += *q;
    }
    return out;
}
// a line's number at this 品阶 ("+16%"; "" = none)
inline std::string ValueText(int e, int grade) {
    if (e < 0) return "";
    const Effect& f = kEffects[e];
    if (!f.fmt || grade < 1) return "";
    const int k = std::clamp(grade, 1, kGrades) - 1;
    if (f.kind == Kind::Stat && f.tag2) return std::string(f.tag) + " " + Fmt(f.fmt, f.v[k]) + "  " + f.tag2 + " " + Fmt(f.fmt, f.v2[k]);
    if (f.v[k] == 0) return "";
    return Fmt(f.fmt, f.v[k]);
}

// ---- 核心遗物: the engines
enum Engine : int8_t { kLate, kHunt, kPeak, kEarly, kAscetic, kThin, kGamble, kEngineCount };   // + 如履薄冰 / 一掷千金
struct EngineDef {
    const char* name;    // what players call it
    const char* item;    // the relic's name
    const char* boon;    // 固有效果
    const char* bane;    // its cost (nullptr: none)
    const char* boon2 = nullptr, *boon3 = nullptr;   // boon3 : one more line under it (一掷千金). a second 固有效果 line, drawn under the first (少年得志 at its cap:  also the gold orb)
};
inline constexpr EngineDef kEngines[kEngineCount] = {
    {"大器晚成", "未烧成的陶罐", "升级时，获得潜在能力球", "获得的卢恩减少45%"},
    {"猎首", "刻痕兽颅", "击败恐怖强敌时，额外获得潜在能力球，获得的卢恩增加60%", "击败恐怖强敌以外的敌人时，获得的卢恩减少60%"},
    {"登峰造极", "星顶方尖碑", "等级上限提升至30，达到等级18、22、26、30时获得紫色潜在能力球", "初始日，攻击力降低15%，受到的伤害增加15%"},
    {"少年得志", "贴金的木剑", "出击时，等级提升至5，并获得金色潜在能力球和可出现失色战技的蓝色武器球", "等级上限降低至10", "达到等级上限后，获得金色潜在能力球，攻击力提升15%，减伤率提升10%"},
    {"苦行", "七符念珠", "达到等级上限后，在赐福每次升级换取一个潜在能力球", "等级上限降低至7", "每换一个球单价上涨，换取越多紫色几率越高，并可使用所有武器"},
    {"如履薄冰", "龟裂的冰镜", "升级或击败恐怖强敌时积攒潜在能力或装备，击败夜晚首领后全部获得", "倒地时失去50%的积攒，至多3个"},
    {"一掷千金", "镀金的骰子", "所有商人都可以转动命运轮盘，价格涨幅降低，装备和道具直接获得，轮盘券半价","升级所需的卢恩增加75%", "获得的卢恩增加30%，转动命运轮盘3次后可以使用紫色武器，6次后可以使用金色武器", "刷新次数不足时，可以消耗10000卢恩刷新潜在能力，价格每次增加1000"},
};
inline const char* EngineName(int k) { return k >= 0 && k < kEngineCount ? kEngines[k].name : nullptr; }

// ---- relics
enum Color : uint8_t { kRed, kBlue, kYellow, kGreen, kAny };
inline constexpr const char* kColorName[4] = {"火燃", "水滴", "光耀", "幽静"};
inline constexpr const char* kSizeName[3] = {"细腻", "端正", "辽阔"};
struct Relic {
    uint32_t uid = 0;
    uint8_t color = 0, grade = 1, shape = 0;
    int16_t func = -1;                // 特色 line (核心遗物: -1)
    int16_t val[3] = {-1, -1, -1};    // numeric lines; 核心遗物: its 调律
    int8_t core = -1;                 // a 核心遗物: its engine
    bool fav = false;
    bool fresh = false;               // new until it has been looked at
    bool lookedNew = false;           // was new and looked at while the 新 filter is on: stays in that list
    bool bad = false;                 // fails Core's legality check
    bool made = false;                // 自制 (never checked; does nothing while the room's 遗物合法性 is on)
    uint8_t why = 0;                  // a 非常规 one's relic_api::Why (0 from an older Core)
    uint8_t recast = 0;               // 重铸: the lines it may still change (bit 0 特色, 1 / 2 the numbers)
    uint32_t got = 0;                 // order acquired (higher = newer)
    bool IsCore() const { return core >= 0; }
    bool IsBlank() const { return core >= 0 && val[0] < 0 && val[1] < 0 && val[2] < 0; }
    int Size() const { return grade <= 2 ? 0 : grade <= 4 ? 1 : 2; }
    int Icon() const { return shape * 12 + Size() * 4 + color; }   // cell in RL_RELICS
    bool Has(int e) const { return e >= 0 && (func == e || val[0] == e || val[1] == e || val[2] == e); }
};
inline Relic FromRec(const relic_api::Rec& x) {
    Relic r;
    r.uid = x.uid; r.got = x.got; r.grade = x.grade;
    r.fav = x.flags & relic_api::FlagFav; r.fresh = x.flags & relic_api::FlagNew; r.bad = x.flags & relic_api::FlagBad; r.made = x.flags & relic_api::FlagMade;
    r.why = r.bad ? uint8_t(x.pad) : 0;
    r.shape = uint8_t(x.uid % 3);
    if (x.core) {
        r.core = int8_t(x.engine < kEngineCount ? x.engine : 0);
        for (int i = 0; i < 3; ++i) {   // a 非常规 value as Core puts it on (RelicEngine ReadCore: 0 .. 4x the top step)
            if (x.tune[i] < 0 || x.tune[i] >= int(relic_cat_ui::kTunes)) continue;
            const auto& T = relic_cat_ui::kTune[x.tune[i]];
            const int top = T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0;
            r.val[i] = int16_t(TuneEffect(x.tune[i], std::clamp(tune_rank::Read(x.tune[i], x.step[i], top), 0, 4 * top)));
        }
    } else {
        r.color = uint8_t(x.colour & 3);
        const int f = LineEffect(x.line[0], x.var[0]);
        r.func = int16_t(f >= 0 ? f : kUnknown);
        r.val[0] = int16_t(LineEffect(x.line[1], x.var[1]));
        r.val[1] = int16_t(LineEffect(x.line[2], x.var[2]));
        if (!r.made) for (int i = 0; i < 3; ++i)   // 重铸: only a catalog line with a choice
            if (((x.pad >> (relic_api::kRecastShift + i)) & 1) && x.line[i] >= 0 && x.line[i] < int(relic_cat_ui::kLines) && relic_cat_ui::kLine[x.line[i]].nvar > 1)
                r.recast |= uint8_t(1 << i);
    }
    return r;
}

// ---- totals of the equipped relics
struct Sum { const char* tag; float v; };
// how copies of a line add up in the game (the catalog's stack): 1 the strongest; 3 one row per copy (percents multiply, points add); 2 added;
// 4 (对异常) the same tier counts once, different tiers multiply; 5 (血量偏低时…) the 减伤 multiplies per copy, the rest
// counts once
inline const char* StackWord(int stack, const char* fmt) {
    const bool pct = fmt && strstr(fmt, "%%");
    return stack == 1 ? "不叠加" : stack == 4 ? "同档不叠加" : stack == 5 ? "仅减伤相乘" : stack == 6 ? "相乘" : stack == 3 && pct ? "相乘" : "相加";
}
inline int FeatStack(int e) {   // the catalog's stack of effect e's line (0: none)
    return e >= 0 && e < eCount && kEffects[e].line >= 0 ? relic_cat_ui::kLine[kEffects[e].line].stack : 0;
}
inline void AddTo(std::vector<Sum>& v, const char* tag, float x, bool mul) {
    for (auto& s : v) if (!strcmp(s.tag, tag)) { s.v = mul ? (1 + s.v / 100) * (1 + x / 100) * 100 - 100 : s.v + x; return; }
    v.push_back({tag, x});
}
struct Totals {
    std::vector<Sum> atk, cond, other;      // 常驻 / 有条件 per kind (as the catalog's stack: attack lines multiply); others
    std::vector<Sum> tiers;                  // stack 4: (tag, value) already counted
    float drAll = 1, drPhys = 1, drElem = 1; // damage left
    float hp = 0, fp = 1, st = 1, flask = 1;
    std::vector<Sum> stats;                  // attribute points (added)
    std::vector<int> lines;                  // numeric lines without a number (listed by name)
    struct Feat { int e, grade, n; };        // a 特色 wherever it sits (its own row or a number row): the best 品阶 counts
    std::vector<Feat> feats;                 // (copies don't stack), n = how many are worn
    float Get(const std::vector<Sum>& v, const char* t) const { for (auto& s : v) if (!strcmp(s.tag, t)) return s.v; return 0; }
    const Feat* FeatOf(int e) const { for (auto& f : feats) if (f.e == e) return &f; return nullptr; }
};
inline void AddFeat(Totals& t, int e, int grade) {
    if (e <= 0 || e >= eCount) return;
    for (auto& f : t.feats) if (f.e == e) { f.grade = std::max(f.grade, grade); ++f.n; return; }
    t.feats.push_back({e, grade, 1});
}
inline void AddLine(Totals& t, int e, int grade) {
    if (e < 0 || grade < 1) return;
    const Effect& f = kEffects[e];
    if (f.kind == Kind::Func) { AddFeat(t, e, grade); return; }   // a 特色 in a number row
    const float v = ValueAt(e, grade);
    if (!f.fmt || v == 0) { if (std::find(t.lines.begin(), t.lines.end(), e) == t.lines.end()) t.lines.push_back(e); return; }
    switch (f.kind) {
    case Kind::Atk: AddTo(t.atk, f.tag, v, f.line >= 0 && relic_cat_ui::kLine[f.line].stack == 3); break;   // 相乘 (异常累积 still adds)
    case Kind::Cond: {   // 相加 add, 不叠加 keep the strongest copy, 叠加 multiply (catalog stack)
        const int st = f.line >= 0 ? relic_cat_ui::kLine[f.line].stack : 3;
        if (st == 4) {   // 对异常: a tier already counted adds nothing
            for (auto& s : t.tiers) if (!strcmp(s.tag, f.tag) && s.v == v) return;
            t.tiers.push_back({f.tag, v});
        }
        if (st == 1) { for (auto& s : t.cond) if (!strcmp(s.tag, f.tag)) { s.v = std::max(s.v, v); return; } t.cond.push_back({f.tag, v}); }
        else AddTo(t.cond, f.tag, v, st != 2);
        break;
    }
    case Kind::Dr:
        if (!strcmp(f.tag, "物理减伤率")) t.drPhys *= 1 - v / 100;
        else if (!strcmp(f.tag, "属性减伤率")) t.drElem *= 1 - v / 100;
        else t.drAll *= 1 - v / 100;
        break;
    case Kind::Hp: t.hp += v; break;
    case Kind::Res:
        if (!strcmp(f.tag, "专注值上限")) t.fp += v / 100;   // added up first, like Core's rows
        else if (!strcmp(f.tag, "精力上限")) t.st += v / 100;
        else t.flask += v / 100;
        break;
    case Kind::Stat:
        AddTo(t.stats, f.tag, v, false);
        if (f.tag2) AddTo(t.stats, f.tag2, f.v2[std::clamp(grade, 1, kGrades) - 1], false);
        break;
    case Kind::Other: {   // as the game stacks them (before: all added)
        const auto* L = f.line >= 0 ? &relic_cat_ui::kLine[f.line] : nullptr;
        const int st = L ? L->stack : 2;
        const bool pct = f.fmt && strstr(f.fmt, "%%"), down = f.fmt && f.fmt[0] == '-';   // a reduction: v is what it takes off
        const float cap = L && L->cap > 0 ? L->cap : 1e9f;
        for (auto& s : t.other) {
            if (strcmp(s.tag, f.tag)) continue;
            if (st == 1) s.v = std::max(s.v, v);
            else if (st == 3 && pct) s.v = down ? 100 - (100 - s.v) * (1 - v / 100) : (1 + s.v / 100) * (1 + v / 100) * 100 - 100;
            else s.v += v;
            s.v = std::min(s.v, cap);
            return;
        }
        t.other.push_back({f.tag, std::min(v, cap)});
        break;
    }
    default: break;
    }
}
inline void AddRelic(Totals& t, const Relic& r) {
    if (r.IsCore()) return;   // the 核心 row shows its own lines
    if (r.func > 0) AddFeat(t, r.func, r.grade);
    AddLine(t, r.val[0], r.grade);
    AddLine(t, r.val[1], r.grade);
}

// ---- vessels: six sockets + the 核心 socket (index 6); every vessel is plain white
inline constexpr int kSlots = 7, kCore = 6;
inline constexpr int kHeroCount = 10;
inline constexpr const char* kHeroName[kHeroCount] = {"追踪者", "守护者", "铁之眼", "女爵", "无赖", "复仇者", "隐士", "执行者", "学者", "送葬者"};
inline constexpr int kVesselCount = 5;
inline constexpr const char* kVesselKind[kVesselCount] = {"%s器皿", "%s杯盅", "%s高脚杯", "熏黑的%s器皿", "封印的%s器皿"};
inline bool Fits(uint8_t socket, const Relic& r, int slot) {
    if (slot == kCore) return r.IsCore();
    if (r.IsCore()) return false;
    return socket == kAny || socket == r.color;
}

}  // namespace relic
