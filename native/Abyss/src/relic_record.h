#pragma once
// 战绩 (→): one player's equipped relics as JSON for the
// damage meter's battle record (DM writes it as that player's "relics" as it is). Words and numbers are this build's, as the
// relic page shows them, so a record keeps them after later balance changes; the ids are catalog IDs (fid:variant, ae<AttachEffect>,
// t<调律>:<step>, as Core's relic file) for tools.
// Built on Abyss's own thread (Tick, from RelicUI::Pump: the sums use relic_model's built effects, which only that thread
// builds and grows) and kept; the export, called on the DM's thread, copies the kept one.
//   {"v":2,"slots":[S x6],"core":C,"sum":[..]}   sum: PutSum; S / C: null (empty socket) or
//   {"n":name,"i":icon cell (RL_RELICS: shape*12+size*4+colour),"c":colour,"g":品阶,"l":[L],
//    "m":1 自制,"b":1 非常规,"w":why,"off":1 switched off in that room}; C also "e":engine,"en":engine name, no "i"/"c"
//   L: {"id":..,"t":words,"k":f 特色 | a 攻击 | d 减伤 | s 能力值 | o 其他 | c 调律 | u 固有效果 | p 代价,"x":[[label,number]]}
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "relic_api.h"
#include "relic_model.h"

namespace relic_record {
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
inline char KindChar(relic_cat_ui::Kind k) {
    using K = relic_cat_ui::Kind;
    switch (k) {
    case K::Atk: case K::Cond: return 'a';
    case K::Dr: return 'd';
    case K::Hp: case K::Res: case K::Stat: return 's';
    case K::Other: return 'o';
    default: return 'f';
    }
}
struct Pair { std::string label, value; };
inline void PutLine(std::string& o, bool& first, const std::string& id, const std::string& text, char kind, const std::vector<Pair>& x) {
    if (!first) o += ',';
    first = false;
    o += '{'; Key(o, "id"); Str(o, id.c_str()); o += ','; Key(o, "t"); Str(o, text.c_str()); o += ",\"k\":\""; o += kind; o += '"';
    if (!x.empty()) {
        o += ",\"x\":[";
        for (size_t i = 0; i < x.size(); ++i) { if (i) o += ','; o += '['; Str(o, x[i].label.c_str()); o += ','; Str(o, x[i].value.c_str()); o += ']'; }
        o += ']';
    }
    o += '}';
}
// a relic's line (catalog line + variant, or a 自制 game line) at this 品阶: as relic_model LineEffect / Pieces, plus the
// 词条 page's extra numbers
inline void PutCatalog(std::string& o, bool& first, int line, int var, int grade) {
    namespace cat = relic_cat_ui;
    if (line <= -2) {
        const unsigned c = unsigned(-2 - line);
        if (c >= relic_custom::kRows) return;
        const auto& row = relic_custom::kRow[c];
        const std::string id = "ae" + std::to_string(row.ae);
        PutLine(o, first, id, *row.name ? std::string(row.name) : std::to_string(row.ae), 'o', {});
        return;
    }
    if (line < 0 || line >= int(cat::kLines)) return;
    const cat::Line& L = cat::kLine[line];
    const int nv = L.nvar ? L.nvar : 1, v = std::clamp(var, 0, nv - 1), g = std::clamp(grade, 1, relic::kGrades) - 1;
    const std::string text = relic::Compose(L.name, L.nvar ? cat::kVarLabel[L.varOff + v] : nullptr);
    std::vector<Pair> x;
    if (L.fmt && L.v[g] != 0) x.push_back({L.kind == cat::Kind::Func && L.label ? L.label : "", relic::Fmt(L.fmt, L.v[g])});
    for (unsigned i = 0; i < cat::kExtras; ++i) {
        const cat::Extra& X = cat::kExtra[i];
        if (X.line == line && X.fmt && X.v[g] != 0) x.push_back({X.label ? X.label : "", relic::Fmt(X.fmt, X.v[g])});
    }
    PutLine(o, first, std::string(L.fid) + ":" + std::to_string(v), text, KindChar(L.kind), x);
}
// a 调律 at its step: as relic_model TuneEffect (a 非常规 step as Core puts it on: 0 .. 4x the top one)
inline void PutTune(std::string& o, bool& first, int t, int step) {
    namespace cat = relic_cat_ui;
    if (t < 0 || t >= int(cat::kTunes)) return;
    const cat::Tune& T = cat::kTune[t];
    const int top = T.step > 0 ? int(std::lround((T.hi - T.lo) / T.step)) : 0, s = std::clamp(tune_rank::Read(t, step, top), 0, 4 * top);
    const float val = std::round((T.lo + T.step * float(s)) * 10.f) / 10.f;
    char num[16]; snprintf(num, sizeof num, "%g", double(val));
    std::string text = T.text;
    const std::string unit = T.unit;
    const char* fmt = nullptr;
    if (unit == "N") { const size_t n = text.find('N'); if (n != std::string::npos) text.replace(n, 1, num); }
    else if (unit == "%") fmt = text.find("减少") != std::string::npos ? "-%g%%" : "+%g%%";
    else if (unit == "%/层") fmt = "+%g%%/层";
    else if (unit == "个") fmt = "%g个";
    else fmt = "+%g";
    std::vector<Pair> x;
    if (fmt) x.push_back({"", relic::Fmt(fmt, val)});
    PutLine(o, first, "t" + std::to_string(t) + ":" + std::to_string(tune_rank::LegacyTop(t) ? step : s), text, 'c', x);
}
// 非常规: why (as the page's WhyText); a Core-made one was legal when it was made, so the rules changed since
inline const char* Why(bool made, unsigned why) {
    if (!made) return "旧版本";
    static const char* const k[] = {nullptr, "数据异常", "自定义词条", "缺少词条", "词条位置不符", "词条品阶不符", "词条重复", "两条攻击词条", "颜色不符", "调律不符"};
    return why < std::size(k) ? k[why] : nullptr;
}
// room: the room's switches (bit 0 非常规遗物失效, bit 1 自制遗物失效)
inline void PutRelic(std::string& o, const relic_api::Rec& r, bool bad, unsigned room) {
    const bool made = (r.flags & relic_api::FlagMade) != 0;
    o += '{';
    if (r.core) {
        const int e = r.engine < relic::kEngineCount ? r.engine : 0;
        const auto& en = relic::kEngines[e];
        Key(o, "n"); Str(o, en.item); o += ",\"e\":" + std::to_string(e) + ','; Key(o, "en"); Str(o, en.name);
    } else {
        const int colour = r.colour & 3, size = r.grade <= 2 ? 0 : r.grade <= 4 ? 1 : 2, shape = int(r.uid % 3);
        const std::string name = std::string(relic::kSizeName[size]) + "的" + relic::kColorName[colour] + "情景";
        Key(o, "n"); Str(o, name.c_str()); o += ",\"i\":" + std::to_string(shape * 12 + size * 4 + colour) + ",\"c\":" + std::to_string(colour);
    }
    o += ",\"g\":" + std::to_string(unsigned(r.grade)) + ",\"l\":[";
    bool first = true;
    if (r.core) {
        const auto& en = relic::kEngines[r.engine < relic::kEngineCount ? r.engine : 0];
        PutLine(o, first, "", en.boon, 'u', {});
        if (en.boon2) PutLine(o, first, "", en.boon2, 'u', {});
        if (en.boon3) PutLine(o, first, "", en.boon3, 'u', {});
        if (en.bane) PutLine(o, first, "", en.bane, 'p', {});
        for (int i = 0; i < 3; ++i) PutTune(o, first, r.tune[i], r.step[i]);
    } else for (int i = 0; i < 3; ++i) PutCatalog(o, first, r.line[i], r.var[i], r.grade);
    o += ']';
    if (made) o += ",\"m\":1";
    if (bad) {
        o += ",\"b\":1";
        if (const char* w = Why(made, r.pad)) { o += ','; Key(o, "w"); Str(o, w); }
    }
    if ((bad && (room & 1)) || (made && (room & 2))) o += ",\"off\":1";
    o += '}';
}
// "+18%" / "+7.5%" / "-12%" (as the page's Pct)
inline std::string PctText(float v) {
    char b[32];
    const float r = std::round(v * 2) / 2;
    if (std::fabs(r - std::round(r)) > .01f) snprintf(b, sizeof b, "%+.1f%%", double(r));
    else snprintf(b, sizeof b, "%+d%%", int(std::round(r)));
    return b;
}
inline bool OffIn(const relic_api::Rec& r, bool bad, unsigned room) { return (bad && (room & 1)) || ((r.flags & relic_api::FlagMade) && (room & 2)); }
// 遗物带来的效果 as the page's DrawTotals lists it (no comparing): the relics that count (a room's switched-off ones don't)
// added up by kind, 核心遗物 first. Uses relic_model's built effects: Abyss's own thread only (Tick).
//   "sum":[[kind,[{"t":words,"v":number,"n":copies worn (特色, more don't stack),"p":1 代价}]]]
inline void PutSum(std::string& o, const relic_api::Rec* const* recs, unsigned bad, unsigned room) {
    using relic::kEffects;
    relic::Totals t;
    for (int s = 0; s < relic_api::kCoreSlot; ++s)
        if (recs[s] && !recs[s]->core && !OffIn(*recs[s], (bad >> s) & 1, room)) relic::AddRelic(t, relic::FromRec(*recs[s]));
    struct It { std::string t, v; int n = 0; bool bane = false; };
    std::vector<It> cat[6];   // 核心遗物 攻击力 减伤率 能力值 其他 特色
    if (const relic_api::Rec* c = recs[relic_api::kCoreSlot]; c && c->core && !OffIn(*c, (bad >> relic_api::kCoreSlot) & 1, room)) {
        const relic::Relic r = relic::FromRec(*c);
        const auto& en = relic::kEngines[r.core >= 0 && r.core < relic::kEngineCount ? r.core : 0];
        cat[0].push_back({en.boon, ""});
        if (en.boon2) cat[0].push_back({en.boon2, ""});
        if (en.boon3) cat[0].push_back({en.boon3, ""});
        if (en.bane) { cat[0].push_back({en.bane, ""}); cat[0].back().bane = true; }
        for (int e : r.val) if (e >= 0 && e < relic::eCount) cat[0].push_back({kEffects[e].text, relic::ValueText(e, r.grade)});
    }
    auto num = [&](int k, const char* label, float x, bool pts, bool neg) {
        if (std::fabs(x) <= .01f) return;
        std::string v = pts ? (x >= 0 ? "+" : "") + std::to_string(int(std::round(x))) : PctText(x);
        if (neg && v.size() > 1 && v[0] == '+') v[0] = '-';
        cat[k].push_back({label, v});
    };
    for (const auto& s : t.atk) num(1, s.tag, s.v, false, false);
    for (const auto& s : t.cond) num(1, s.tag, s.v, false, false);
    num(2, "减伤率", (1 - t.drAll) * 100, false, false);
    num(2, "物理减伤率", (1 - t.drPhys) * 100, false, false);
    num(2, "属性减伤率", (1 - t.drElem) * 100, false, false);
    num(3, "血量上限", t.hp, false, false);
    num(3, "专注值上限", (t.fp - 1) * 100, false, false);
    num(3, "精力上限", (t.st - 1) * 100, false, false);
    num(3, "圣杯瓶恢复量", (t.flask - 1) * 100, false, false);
    for (const auto& s : t.stats) num(3, s.tag, s.v, true, false);
    for (const auto& s : t.other) {
        bool neg = false;
        for (int e = 0; e < relic::eCount; ++e)
            if (kEffects[e].kind == relic::Kind::Other && kEffects[e].fmt && !strcmp(kEffects[e].tag, s.tag) && kEffects[e].fmt[0] == '-') { neg = true; break; }
        num(4, s.tag, s.v, !strcmp(s.tag, "抵抗力"), neg);
    }
    for (int e : t.lines) {   // numeric lines without a number: by name in their kind
        const int g = int(relic::GroupOf(kEffects[e].kind));
        cat[g == 4 ? 5 : g == 5 ? 0 : g + 1].push_back({kEffects[e].text, ""});
    }
    for (const auto& f : t.feats) { cat[5].push_back({kEffects[f.e].text, relic::ValueText(f.e, f.grade)}); cat[5].back().n = f.n; }
    static const char* const kCat[6] = {"核心遗物", "攻击力", "减伤率", "能力值", "其他", "特色"};
    o += ",\"sum\":[";
    bool firstCat = true;
    for (int k = 0; k < 6; ++k) {
        if (cat[k].empty()) continue;
        if (!firstCat) o += ',';
        firstCat = false;
        o += '['; Str(o, kCat[k]); o += ",[";
        for (size_t i = 0; i < cat[k].size(); ++i) {
            const It& it = cat[k][i];
            if (i) o += ',';
            o += '{'; Key(o, "t"); Str(o, it.t.c_str());
            if (!it.v.empty()) { o += ','; Key(o, "v"); Str(o, it.v.c_str()); }
            if (it.n > 1) o += ",\"n\":" + std::to_string(it.n);
            if (it.bane) o += ",\"p\":1";
            o += '}';
        }
        o += "]]";
    }
    o += ']';
}
// recs: socket 0..6 (6 = 核心遗物), nullptr = empty; bad: bit per socket
inline std::string PutLoadout(const relic_api::Rec* const* recs, unsigned bad, unsigned room) {
    std::string o = "{\"v\":2,\"slots\":[";
    for (int s = 0; s < relic_api::kCoreSlot; ++s) {
        if (s) o += ',';
        if (recs[s] && !recs[s]->core) PutRelic(o, *recs[s], (bad >> s) & 1, room); else o += "null";
    }
    o += "],\"core\":";
    const relic_api::Rec* c = recs[relic_api::kCoreSlot];
    if (c && c->core) PutRelic(o, *c, (bad >> relic_api::kCoreSlot) & 1, room); else o += "null";
    PutSum(o, recs, bad, room);
    o += '}';
    return o;
}
// index 0: me (the hero in play, its active vessel); 1..: the teammates on Core's 查看 list. Empty: nothing known.
inline std::string Build(std::uint32_t index, std::uint64_t& steam) {
    steam = 0;
    const HMODULE core = GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    const auto poll = core ? reinterpret_cast<relic_api::Poll>(GetProcAddress(core, relic_api::PollName)) : nullptr;
    if (!poll) return {};
    relic_api::Head h{};
    if (poll(&h, sizeof h) < sizeof h || !h.loaded) return {};
    const unsigned room = (h.legal >> 2) & 3;
    const relic_api::Rec* recs[relic_api::kSlots] = {};
    if (index == 0) {
        std::vector<std::uint8_t> buf;
        for (int tries = 0; tries < 3; ++tries) {   // the list may grow between the two polls
            const std::uint32_t need = poll(nullptr, 0);
            if (need < sizeof h) return {};
            buf.assign(need + 64 * sizeof(relic_api::Rec), 0);
            if (poll(buf.data(), std::uint32_t(buf.size())) <= buf.size()) break;
            buf.clear();
        }
        if (buf.empty()) return {};
        const auto* hd = reinterpret_cast<const relic_api::Head*>(buf.data());
        const auto* all = reinterpret_cast<const relic_api::Rec*>(hd + 1);
        if (!hd->loaded || hd->hero >= relic_api::kHeroes || sizeof *hd + std::size_t(hd->count) * sizeof(relic_api::Rec) > buf.size()) return {};
        const unsigned vessel = hd->active[hd->hero] < relic_api::kVessels ? hd->active[hd->hero] : 0;
        unsigned bad = 0;
        for (int s = 0; s < relic_api::kSlots; ++s) {
            const std::uint32_t uid = hd->equip[hd->hero][vessel][s];
            if (!uid) continue;
            for (std::uint32_t i = 0; i < hd->count; ++i) if (all[i].uid == uid) { recs[s] = &all[i]; break; }
            if (recs[s] && (recs[s]->flags & relic_api::FlagBad)) bad |= 1u << s;
        }
        return PutLoadout(recs, bad, room);
    }
    const auto peers = reinterpret_cast<relic_api::Peers>(GetProcAddress(core, relic_api::PeersName));
    if (!peers) return {};
    relic_api::Peer list[8]{};
    const std::uint32_t n = std::min<std::uint32_t>(peers(list, 8), 8);
    if (index > n) return {};
    const relic_api::Peer& p = list[index - 1];
    steam = p.steam;
    for (int s = 0; s < relic_api::kSlots; ++s) if ((p.has >> s) & 1) recs[s] = &p.rec[s];
    return PutLoadout(recs, p.bad, room);
}
// b (遗物带来的效果 in the record): built on Abyss's own thread every 2 s (RelicUI::Pump, the thread that builds and
// grows relic_model's effects), kept here; the DM's thread only copies it out.
inline constexpr std::uint32_t kKept = 6;
struct Cache { SRWLOCK lock = SRWLOCK_INIT; std::string json[kKept]; std::uint64_t steam[kKept]{}; };
inline Cache& Kept() { static Cache c; return c; }
void Tick() {   // declared above RelicUI::Pump (this header is included once, at the end of relic_ui.cpp)
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 2000;
    try {
        relic::BuildEffects();
        std::string json[kKept];
        std::uint64_t steam[kKept]{};
        for (std::uint32_t i = 0; i < kKept; ++i) {
            json[i] = Build(i, steam[i]);
            if (i && json[i].empty()) break;
        }
        Cache& c = Kept();
        AcquireSRWLockExclusive(&c.lock);
        for (std::uint32_t i = 0; i < kKept; ++i) { c.json[i].swap(json[i]); c.steam[i] = steam[i]; }
        ReleaseSRWLockExclusive(&c.lock);
    } catch (...) {}
}
}  // namespace relic_record

// Returns the bytes the JSON needs with its NUL (0: no such player / nothing known); writes it when cap is enough.
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RelicRecordV1(std::uint32_t index, std::uint64_t* steam, char* out, std::uint32_t cap) noexcept {
    if (steam) *steam = 0;
    if (index >= relic_record::kKept) return 0;
    relic_record::Cache& c = relic_record::Kept();
    AcquireSRWLockShared(&c.lock);
    const std::string& s = c.json[index];
    const std::uint32_t need = s.empty() ? 0 : std::uint32_t(s.size() + 1);
    if (need && steam) *steam = c.steam[index];
    if (need && out && cap >= need) memcpy(out, s.c_str(), need);
    ReleaseSRWLockShared(&c.lock);
    return need;
}
