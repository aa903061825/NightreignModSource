// 方案 web editor: compile the game rules, plan codes and relic catalog to WebAssembly.
// The page keeps no rules of its own: every click asks here (CanAdd / CanChoose …, as the 天赋树 page does) and redraws from State().
// Strings cross through one buffer each way: the page writes UTF-8 into In() and reads Out() / OutLen() after a call.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>
#include <windows.h>   // shim/windows.h
#include "yongye_model.h"
#include "yongye_tree_star.h"
#include "tree_record.h"
#include "relic_model.h"
#include "relic_record.h"
#include "plan_code.h"

#define EXPORT(n) extern "C" __attribute__((export_name(#n)))

namespace {
using namespace yongye;
using tree_record::Key;
using tree_record::Str;
Progress gP;          // a hero at the top level (方案 are made at 30)
int gHero = 0;
plan::Plan gPlan;     // the relic half (the tree half is gP.build[gHero])
std::string gOut;
char gIn[1 << 16];
bool gReady = false;

void Ready() {
    if (gReady) return;
    gReady = true;
    gP.best = 99;
    gP.embers = 1LL << 40;
    relic::BuildEffects();
}
std::string Num(long long v) { return std::to_string(v); }
// one node as the editor draws it: its spot, what it holds, and what a click on it would do (the 天赋树 page's rules)
void PutNode(std::string& o, int h, int id) {
    const Build& b = gP.build[h];
    const Def& d = DefIn(h, b, id);
    const Slot& s = kSlots[id];
    const Choice* ch = ChoiceIn(d);
    const bool pick = IsPickRoot(id);
    const Rank v = b.v[id];
    o += "{\"id\":" + Num(id) + ",\"x\":" + Num(std::lround(kStarXY[id][0])) + ",\"y\":" + Num(std::lround(kStarXY[id][1])) + ",\"a\":" + Num(s.arm) +
         ",\"z\":" + Num(tree_record::NodeSize(d, id));
    if (!tree_record::Round(d, id)) o += ",\"d\":1";
    if (!tree_record::Shown(b, id)) o += ",\"hide\":1";
    o += ",\"p\":[";
    bool fp = true;
    for (int p : s.par) { if (p < 0) break; if (!fp) o += ','; fp = false; o += Num(p); }
    o += "],";
    Key(o, "ic"); Str(o, tree_record::NodeIcon(d, h, InUse(b, id)).c_str()); o += ',';
    Key(o, "n"); Str(o, d.name); o += ',';
    Key(o, "t"); Str(o, d.effect);
    if (d.values && *d.values) { o += ','; Key(o, "v"); Str(o, d.values); }
    if (pick) o += ",\"pk\":1";
    if (IsLit(id) || IsDefaultPick(id)) o += ",\"lit\":1";
    if (IsInfo(id)) o += ",\"info\":1";
    if (v) o += ",\"c\":" + Num(Cost(d, v));
    if (ch) {
        o += ",\"ck\":" + Num(int(ch->kind)) + ",\"o\":[";
        for (int k = 0; k < ch->count; ++k) {
            const Option& op = ch->opts[k];
            if (k) o += ',';
            o += '{'; Key(o, "n"); Str(o, op.name); o += ','; Key(o, "t"); Str(o, op.effect);
            if (op.values && *op.values) { o += ','; Key(o, "v"); Str(o, op.values); }
            o += ','; Key(o, "ic"); Str(o, tree_record::IconName(op.icon, h).c_str());
            o += ",\"c\":" + Num(op.cost);
            const int tk = pick ? (b.Pick(id) == k) : Taken(*ch, v, k);
            if (tk) o += ",\"tk\":" + Num(tk);
            o += ",\"why\":" + Num(int(CanChoose(gP, h, id, k)));
            o += '}';
        }
        o += ']';
    } else {
        o += ",\"r\":" + Num(int(v)) + ",\"m\":" + Num(MaxRank(d)) + ",\"cost\":" + Num(d.cost);
        const Why w = CanAdd(gP, h, id);
        o += ",\"why\":" + Num(int(w));
        if (w == Why::Locked) {   // the way up (the 天赋树 page lights the nodes before it when the points are there)
            Progress q; int cost = 0;
            if (AddWay(gP, h, id, q, cost) == Why::Ok) o += ",\"way\":" + Num(cost);
        }
    }
    if (const int bf = BlockedBy(b, id); bf >= 0) o += ",\"bf\":" + Num(bf) + ",\"sw\":" + Num(int(CanSwitch(gP, h, id, bf)));
    if (s.excl) o += ",\"ex\":" + Num(s.excl);
    o += '}';
}
}  // namespace

EXPORT(pw_in) char* In() { return gIn; }
EXPORT(pw_out) const char* Out() { return gOut.c_str(); }
EXPORT(pw_out_len) int OutLen() { return int(gOut.size()); }
EXPORT(pw_level) int Level() { Ready(); return gP.Level(); }
EXPORT(pw_tree_version) int TreeVersion() { return kTreeVersion; }

// ---------------------------------------------------------------- the heroes and the catalogs (once per page)
EXPORT(pw_heroes) int Heroes() {
    Ready();
    gOut = "[";
    for (int h = 0; h < kHeroCount; ++h) {
        if (h) gOut += ',';
        gOut += '{'; Key(gOut, "n"); Str(gOut, kHeroes[h].name); gOut += ','; Key(gOut, "em"); Str(gOut, tree_record::IconName("E", h).c_str());
        gOut += ','; Key(gOut, "w"); Str(gOut, kHeroes[h].weaponIcon); gOut += '}';
    }
    gOut += ']';
    return OutLen();
}
// relic lines: every (line, variant) the lists offer, with its words and value per 品阶; 调律 per engine with every step;
// the engines. The page applies the same rules as the game's 方案 page (slot / 品阶 / one line once / one attack number).
//   {"e":[{"e":effect,"l":line,"var":v,"t":words,"k":kind char,"g":group (0 攻击力 1 减伤率 2 能力值 3 其他 4 特色),
//          "col":colour,"slot":0|1,"pick":1,"pool":1,"x":[value at I..VI]}],
//    "l":[{"fid","slots","grades","budget":1,"col"}],"tu":[{"en":engine,"s":[[words,value] per step]}],
//    "en":[{"n":name,"it":item,"b":boon,"p":bane}]}
EXPORT(pw_relic_catalog) int RelicCatalog() {
    Ready();
    namespace cat = relic_cat_ui;
    std::string& o = gOut;
    o = "{\"e\":[";
    bool first = true;
    for (int e = 1; e < relic::gCustomBase; ++e) {
        const relic::Effect& f = relic::kEffects[e];
        if (f.line < 0 || f.kind == relic::Kind::Tune) continue;
        if (!first) o += ',';
        first = false;
        const auto& L = cat::kLine[f.line];
        o += "{\"e\":" + Num(e) + ",\"l\":" + Num(f.line) + ",\"var\":" + Num(e - relic::gLineBase[f.line]) + ',';
        Key(o, "t"); Str(o, f.text);
        o += ",\"k\":\""; o += relic_record::KindChar(L.kind); o += "\",\"g\":" + Num(int(relic::GroupOf(f.kind)));
        o += ",\"col\":" + Num(f.colour) + ",\"slot\":" + Num(f.slot);
        if (f.pick) o += ",\"pick\":1";
        if (f.pool) o += ",\"pool\":1";   // still rolls today (the game's 词条池); pick alone = old lines that only work on owned relics
        o += ",\"x\":[";
        for (int g = 1; g <= relic::kGrades; ++g) { if (g > 1) o += ','; Str(o, relic::ValueText(e, g).c_str()); }
        o += "]}";
    }
    o += "],\"l\":[";
    for (unsigned i = 0; i < cat::kLines; ++i) {
        const auto& L = cat::kLine[i];
        if (i) o += ',';
        o += '{'; Key(o, "fid"); Str(o, L.fid);
        o += ",\"slots\":" + Num(L.slots) + ",\"grades\":" + Num(L.grades) + ",\"col\":" + Num(L.colour);
        if (L.budget) o += ",\"budget\":1";
        o += '}';
    }
    o += "],\"tu\":[";
    for (unsigned t = 0; t < cat::kTunes; ++t) {
        const auto& T = cat::kTune[t];
        const int top = T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0;
        if (t) o += ',';
        o += "{\"en\":" + Num(T.engine) + ",\"s\":[";
        for (int s = 0; s <= top; ++s) {
            std::string line;
            bool f1 = true;
            relic_record::PutTune(line, f1, int(t), s);   // {"id","t","k","x":[[label,value]]}
            if (s) o += ',';
            o += line;
        }
        o += "]}";
    }
    o += "],\"en\":[";
    for (int k = 0; k < relic::kEngineCount; ++k) {
        const auto& en = relic::kEngines[k];
        if (k) o += ',';
        o += '{'; Key(o, "n"); Str(o, en.name); o += ','; Key(o, "it"); Str(o, en.item); o += ','; Key(o, "b"); Str(o, en.boon);
        if (en.bane) { o += ','; Key(o, "p"); Str(o, en.bane); }
        o += '}';
    }
    o += "]}";
    return OutLen();
}

// ---------------------------------------------------------------- the tree (hero gHero, level 30)
EXPORT(pw_hero) void Hero(int h) { Ready(); gHero = std::clamp(h, 0, kHeroCount - 1); }
EXPORT(pw_tree_clear) void TreeClear() { Ready(); gP.build[gHero] = Build{}; }
//   {"h","hn","em","lv","pts","arms":[{"n","s","p"}],"nodes":[node]}   node: see PutNode
EXPORT(pw_state) int State() {
    Ready();
    const int h = gHero;
    const Build& b = gP.build[h];
    std::string& o = gOut;
    o = "{\"h\":" + Num(h) + ',';
    Key(o, "hn"); Str(o, kHeroes[h].name); o += ',';
    Key(o, "em"); Str(o, tree_record::IconName("E", h).c_str());
    o += ",\"lv\":" + Num(gP.Level()) + ",\"pts\":" + Num(BuildSpent(h, b, HeroFrom(h), HeroTo(h))) + ",\"arms\":[";
    for (int br = 0; br < kBranchCount; ++br) {
        if (br) o += ',';
        const char* sub = br == 0 ? UltOption(h, b.Ult(h)).name
                        : br == 1 ? (kFormRoot[h] >= 0 ? tree_record::PickNow(b, kFormRoot[h]).name : kHeroes[h].skill)
                        : br == 2 ? (kPassRoot[h] >= 0 ? tree_record::PickNow(b, kPassRoot[h]).name : kHeroes[h].passive) : "";
        int pts = 0;
        for (int id = HeroFrom(h); id < HeroTo(h); ++id) if (kSlots[id].arm == br && b.v[id]) pts += Cost(DefIn(h, b, id), b.v[id]);
        o += '{'; Key(o, "n"); Str(o, kBranchNames[br]); o += ','; Key(o, "s"); Str(o, sub); o += ",\"p\":" + Num(pts) + '}';
    }
    o += "],\"nodes\":[";
    for (int id = HeroFrom(h); id < HeroTo(h); ++id) { if (id > HeroFrom(h)) o += ','; PutNode(o, h, id); }
    o += "]}";
    return OutLen();
}
// a click: one more level (the way up lit first when the points are there); returns the Why (0 = done)
EXPORT(pw_add) int Add(int id) {
    Ready();
    if (id < HeroFrom(gHero) || id >= HeroTo(gHero)) return int(Why::Locked);
    Why w = CanAdd(gP, gHero, id);
    if (w == Why::Ok) { yongye::Add(gP, gHero, id); return 0; }
    if (w == Why::Locked) {
        Progress q; int cost = 0;
        w = AddWay(gP, gHero, id, q, cost);
        if (w == Why::Ok) { gP = q; return 0; }
    }
    return int(w);
}
EXPORT(pw_choose) int ChooseOpt(int id, int k) {
    Ready();
    if (id < HeroFrom(gHero) || id >= HeroTo(gHero)) return int(Why::Locked);
    const Why w = CanChoose(gP, gHero, id, k);
    if (w == Why::Ok) Choose(gP, gHero, id, k);
    return int(w);
}
// switch to id while set member `from` shuts it (from and what is under it come back)
EXPORT(pw_switch) int SwitchTo(int id, int from) {
    Ready();
    const Why w = CanSwitch(gP, gHero, id, from);
    if (w == Why::Ok) Switch(gP, gHero, id, from);
    return int(w);
}
EXPORT(pw_drop) void DropOne(int id, int k) { Ready(); if (CanDrop(gP, gHero, id, k)) Drop(gP, gHero, id, k); }
EXPORT(pw_drop_all) void DropAllOf(int id) { Ready(); DropAll(gP, gHero, id); }

// ---------------------------------------------------------------- the relic half
EXPORT(pw_plan_new) void PlanNew() { Ready(); gPlan = plan::Plan{}; gPlan.hero = gHero; }
// socket s (6 = 核心遗物): on, 品阶 (normal), then per row line / variant / importance (核心遗物: engine first, rows = 调律 /
// step / importance)
EXPORT(pw_plan_relic) void PlanRelic(int s, int on, int grade, int engine, int l0, int v0, int i0, int l1, int v1, int i1, int l2, int v2, int i2) {
    Ready();
    if (s < 0 || s >= plan::kSockets) return;
    plan::PRelic& r = gPlan.relic[s];
    r = plan::PRelic{};
    if (!on) return;
    r.on = true;
    const int l[3] = {l0, l1, l2}, v[3] = {v0, v1, v2}, im[3] = {i0, i1, i2};
    if (s == plan::kCoreSocket) {
        r.rec.core = 1; r.rec.engine = uint8_t(std::clamp(engine, 0, relic::kEngineCount - 1));
        int n = 0;
        for (int i = 0; i < 3; ++i)
            if (l[i] >= 0 && l[i] < int(relic_cat_ui::kTunes) && relic_cat_ui::kTune[l[i]].engine == r.rec.engine) {
                r.rec.tune[n] = int16_t(l[i]); r.rec.step[n] = int16_t(std::max(v[i], 0)); r.imp[n] = uint8_t(std::clamp(im[i], 1, 3)); ++n;
            }
        r.rec.grade = uint8_t(n);
        return;
    }
    r.rec.grade = uint8_t(std::clamp(grade, 1, relic::kGrades));
    for (int i = 0; i < 3; ++i)
        if (l[i] >= 0 && l[i] < int(relic_cat_ui::kLines)) { r.rec.line[i] = int16_t(l[i]); r.rec.var[i] = uint8_t(std::max(v[i], 0)); r.imp[i] = uint8_t(std::clamp(im[i], 1, 3)); }
    if (r.rec.line[0] >= 0) r.rec.colour = relic_cat_ui::kLine[r.rec.line[0]].colour;
}
// the relics as the 战绩 page shows them (RelicsV2: names, icons, lines with their numbers, 遗物带来的效果)
EXPORT(pw_plan_relics_view) int PlanRelicsView() {
    Ready();
    relic_api::Rec recs[plan::kSockets];
    const relic_api::Rec* ptr[plan::kSockets] = {};
    for (int s = 0; s < plan::kSockets; ++s) {
        if (!gPlan.relic[s].on) continue;
        recs[s] = gPlan.relic[s].rec;
        recs[s].uid = uint32_t(s);   // the shape: as the game's 方案 page (socket % 3)
        recs[s].flags = 0;
        ptr[s] = &recs[s];
    }
    gOut = relic_record::PutLoadout(ptr, 0, 0);
    return OutLen();
}
// the 方案码 of the whole plan: name from In() (len bytes), tree = 1 keeps the tree half
EXPORT(pw_encode) int Encode(int nameLen, int tree) {
    Ready();
    gPlan.hero = gHero;
    gPlan.name = plan::Utf8Cut(std::string(gIn, size_t(std::clamp(nameLen, 0, int(sizeof gIn)))), plan::kNameMax);
    gPlan.tree = tree != 0 && !gP.build[gHero].Empty();
    gPlan.build = gPlan.tree ? gP.build[gHero] : Build{};
    gOut = plan::Encode(gPlan);
    return OutLen();
}
// a 方案码 (or any text holding one) from In(): the tree half goes into the editor, the relic half is returned
//   {"ok":1,"dropped":n,"ver":tree version,"code":the code found,"h","name","tree":1,
//    "r":[null | {"g","e","l":[[line|调律, variant|step, importance] | null x3]}] x7}
EXPORT(pw_decode) int DecodeText(int len) {
    Ready();
    plan::Plan p;
    std::string code;
    const plan::Read r = plan::Decode(std::string(gIn, size_t(std::clamp(len, 0, int(sizeof gIn)))), p, &code);
    std::string& o = gOut;
    if (!r.ok) { o = "{\"ok\":0}"; return OutLen(); }
    gPlan = p;
    gHero = p.hero;
    gP.build[gHero] = p.tree ? p.build : Build{};
    o = "{\"ok\":1,\"dropped\":" + Num(r.dropped) + ",\"ver\":" + Num(r.version) + ',';
    Key(o, "code"); Str(o, code.c_str()); o += ",\"h\":" + Num(p.hero) + ',';
    Key(o, "name"); Str(o, p.name.c_str());
    if (p.tree) o += ",\"tree\":1";
    o += ",\"r\":[";
    for (int s = 0; s < plan::kSockets; ++s) {
        if (s) o += ',';
        const plan::PRelic& x = p.relic[s];
        if (!x.on) { o += "null"; continue; }
        o += "{\"g\":" + Num(x.rec.grade);
        if (s == plan::kCoreSocket) o += ",\"e\":" + Num(x.rec.engine);
        o += ",\"l\":[";
        for (int i = 0; i < 3; ++i) {
            if (i) o += ',';
            const int a = s == plan::kCoreSocket ? x.rec.tune[i] : x.rec.line[i], b = s == plan::kCoreSocket ? x.rec.step[i] : x.rec.var[i];
            if (a < 0) o += "null"; else o += '[' + Num(a) + ',' + Num(b) + ',' + Num(x.imp[i]) + ']';
        }
        o += "]}";
    }
    o += "]}";
    return OutLen();
}
