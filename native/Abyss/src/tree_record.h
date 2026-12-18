#pragma once
// 战绩: the local hero's 天赋树 as JSON for the damage meter's battle
// record (DM writes it as that player's "tree" and sends it to the teammates, who write it into theirs). Self-describing
// like relic_record.h: the map (星脉 spots, edges), names, icons by sprite name and the picked nodes' words are this
// build's, so a record keeps them after later tree versions.
// Note() runs on Abyss's own thread (PollTree, every 500 ms) and keeps the JSON when the build changes; the export,
// called on the DM's thread, copies the kept one.
//   {"v":1,"h":hero,"hn":name,"em":emblem icon,"lv":points the hero has,"pts":points spent,
//    "arms":[{"n":"绝招","s":what is in use,"p":points}] x4,
//    "nodes":[{"x","y":星脉 spot,"p":[parents (indices into nodes); none = from the hub],"a":arm,"z":size,"d":1 diamond,
//              "ic":icon,"n":name,"r":rank / options taken,"m":max rank,"c":points held,"lit":1 lit without points,
//              lit / taken ones also "t":words (first line the effect; "· 名=值" stats, "## " sections),
//              "o":[{"n":option,"k":copies,"t":words}] the options taken}]}
// Only the nodes the map shows for this build (another 技艺 form's, 绝招's or 能力's nodes are off it).
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "yongye_model.h"
#include "yongye_tree_star.h"

namespace tree_record {
inline void Str(std::string& o, const char* s) {
    o += '"';
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s ? s : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') { o += '\\'; o += char(*p); }
        else if (*p == '\n') o += "\\n";
        else if (*p < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", unsigned(*p)); o += b; }
        else o += char(*p);
    }
    o += '"';
}
inline void Key(std::string& o, const char* k) { o += '"'; o += k; o += "\":"; }
// as yongye_ui.cpp IconName: "T" / "U" / "E" / "W" (+ a hero digit, + "~x") = hero h's 技艺 / 绝招 / emblem / weapon art
inline std::string IconName(const char* tok, int h) {
    using namespace yongye;
    if (!tok || !*tok) return "";
    if (h < 0 || !strchr("TUEW", tok[0])) return tok;
    const char* rest = tok + 1;
    if (*rest >= '0' && *rest <= '9') h = *rest++ - '0';
    if (tok[0] == 'W') return kHeroes[h].weaponIcon;
    char b[24];
    snprintf(b, sizeof b, "M%d%s", (tok[0] == 'T' ? 41150 : tok[0] == 'U' ? 41200 : 41120) + h, rest);
    return b;
}
// as yongye_ui.cpp NodeIcon: a single pick shows what it holds (not the 出击 pickers' item art "I…")
inline std::string NodeIcon(const yongye::Def& d, int h, yongye::Rank v) {
    using namespace yongye;
    if (const Choice* c = ChoiceIn(d); c && !IsMany(*c) && v && c->opts[LowBit(v)].icon[0] != 'I') return IconName(c->opts[LowBit(v)].icon, h);
    return IconName(d.icon, h);
}
// as yongye_ui.cpp NodeSize0 x .85 (星脉) and RoundKind
inline int NodeSize(const yongye::Def& d, int id) {
    using namespace yongye;
    const bool root = kSlots[id].par[0] < 0, picker = d.choice && kChoices[d.choice].kind == Pick::Borrow;
    const float s = IsUltRoot(id) ? 80.f : IsFormRoot(id) || IsPassRoot(id) ? 72.f : IsInfo(id) ? (root ? 72.f : 58.f)
                  : (d.flags & kFlagAttr) || root || picker ? 66.f : (d.flags & kFlagKey) ? 62.f : d.choice ? 54.f : 48.f;
    return int(s * .85f + .5f);
}
inline bool Round(const yongye::Def& d, int id) { return d.choice || (d.flags & (yongye::kFlagKey | yongye::kFlagAttr)) || yongye::kSlots[id].par[0] < 0; }
inline bool Shown(const yongye::Build& b, int id) { return yongye::FormOk(b, id) && yongye::UltOk(b, id) && yongye::PassOk(b, id) && !yongye::InPanel(id); }
inline const yongye::Option& PickNow(const yongye::Build& b, int id) {
    const yongye::Choice* c = yongye::ChoiceIn(yongye::kDefs[id]);
    return c->opts[std::clamp(b.Pick(id), 0, c->count - 1)];
}
inline std::string Build(int h, const yongye::Progress& pr) {
    using namespace yongye;
    if (h < 0 || h >= kHeroCount) return {};
    const yongye::Build& b = pr.build[h];
    const int from = HeroFrom(h), to = HeroTo(h);
    int index[kSlotTotal];
    int n = 0;
    for (int id = from; id < to; ++id) index[id] = Shown(b, id) ? n++ : -1;
    std::string o = "{\"v\":1,\"h\":" + std::to_string(h) + ',';
    Key(o, "hn"); Str(o, kHeroes[h].name); o += ',';
    Key(o, "em"); Str(o, IconName("E", h).c_str());
    o += ",\"lv\":" + std::to_string(pr.Level()) + ",\"pts\":" + std::to_string(BuildSpent(h, b, from, to)) + ",\"arms\":[";
    for (int br = 0; br < kBranchCount; ++br) {
        if (br) o += ',';
        const char* sub = br == 0 ? UltOption(h, b.Ult(h)).name
                        : br == 1 ? (kFormRoot[h] >= 0 ? PickNow(b, kFormRoot[h]).name : kHeroes[h].skill)
                        : br == 2 ? (kPassRoot[h] >= 0 ? PickNow(b, kPassRoot[h]).name : kHeroes[h].passive) : "";
        int pts = 0;
        for (int id = from; id < to; ++id) if (kSlots[id].arm == br && b.v[id]) pts += Cost(DefIn(h, b, id), b.v[id]);
        o += '{'; Key(o, "n"); Str(o, kBranchNames[br]); o += ','; Key(o, "s"); Str(o, sub); o += ",\"p\":" + std::to_string(pts) + '}';
    }
    o += "],\"nodes\":[";
    bool first = true;
    for (int id = from; id < to; ++id) {
        if (index[id] < 0) continue;
        const Def& d = DefIn(h, b, id);
        const Slot& s = kSlots[id];
        const Choice* ch = ChoiceIn(d);
        const bool pick = IsPickRoot(id), lit = IsLit(id) || IsDefaultPick(id);
        const Rank v = b.v[id];
        const int rank = pick ? 0 : ch ? TakenAll(*ch, v) : int(v);
        if (!first) o += ',';
        first = false;
        char num[96];
        snprintf(num, sizeof num, "{\"x\":%d,\"y\":%d,\"a\":%d,\"z\":%d", int(std::lround(kStarXY[id][0])), int(std::lround(kStarXY[id][1])), int(s.arm), NodeSize(d, id));
        o += num;
        if (!Round(d, id)) o += ",\"d\":1";
        o += ",\"p\":[";
        bool fp = true;
        for (int p : s.par) {
            if (p < 0) break;
            if (p < from || p >= to || index[p] < 0) continue;
            if (!fp) o += ',';
            fp = false;
            o += std::to_string(index[p]);
        }
        o += "],";
        Key(o, "ic"); Str(o, NodeIcon(d, h, InUse(b, id)).c_str()); o += ',';
        const std::string name = pick ? std::string(d.name) + " · " + PickNow(b, id).name : d.name;
        Key(o, "n"); Str(o, name.c_str());
        if (rank) o += ",\"r\":" + std::to_string(rank);
        if (!pick && !ch && d.ranks > 1) o += ",\"m\":" + std::to_string(int(d.ranks));
        if (v) if (const int c = Cost(d, v)) o += ",\"c\":" + std::to_string(c);
        if (lit) o += ",\"lit\":1";
        if (pick) { o += ','; Key(o, "t"); Str(o, PickNow(b, id).effect); }
        else if (rank || lit) {
            o += ','; Key(o, "t"); Str(o, d.effect);
            if (ch) {   // the options taken (a default pick with nothing taken: its option 0)
                const Rank u = InUse(b, id);
                o += ",\"o\":[";
                bool fo = true;
                for (int k = 0; k < ch->count; ++k) {
                    const int t = ch->kind == Pick::Multi ? CountAt(u, k) : int((u >> k) & 1);
                    if (!t) continue;
                    if (!fo) o += ',';
                    fo = false;
                    o += '{'; Key(o, "n"); Str(o, ch->opts[k].name);
                    if (t > 1) o += ",\"k\":" + std::to_string(t);
                    o += ','; Key(o, "t"); Str(o, ch->opts[k].effect); o += '}';
                }
                o += ']';
            }
        }
        o += '}';
    }
    o += "]}";
    return o;
}
// kept for the export: rebuilt when the hero, its points or the level change
struct Cache { SRWLOCK lock = SRWLOCK_INIT; std::string json; };
inline Cache& Kept() { static Cache c; return c; }
void Note(int h, const yongye::Progress& pr) {   // declared in dll_main.cpp (PollTree); this header is included once, at the end of yongye_ui.cpp
    static int lastHero = -2, lastLevel = -1;
    static yongye::Build last{};
    if (h < 0 || h >= yongye::kHeroCount) return;
    if (h == lastHero && pr.Level() == lastLevel && !memcmp(&last, &pr.build[h], sizeof last)) return;
    try {
        std::string s = Build(h, pr);
        Cache& c = Kept();
        AcquireSRWLockExclusive(&c.lock);
        c.json.swap(s);
        ReleaseSRWLockExclusive(&c.lock);
        lastHero = h; lastLevel = pr.Level(); last = pr.build[h];
    } catch (...) {}
}
}  // namespace tree_record

// Returns the bytes the JSON needs with its NUL (0: nothing yet); writes it when cap is enough.
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_TreeRecordV1(char* out, std::uint32_t cap) noexcept {
    tree_record::Cache& c = tree_record::Kept();
    AcquireSRWLockShared(&c.lock);
    const std::uint32_t need = c.json.empty() ? 0 : std::uint32_t(c.json.size() + 1);
    if (need && out && cap >= need) memcpy(out, c.json.c_str(), need);
    ReleaseSRWLockShared(&c.lock);
    return need;
}
