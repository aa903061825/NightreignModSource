#pragma once
// 战绩: this run's 深渊 curses as JSON for the damage meter's battle record
// (DM writes it as the run's "curses"). Self-describing like tree_record.h: names, words, icons (SY_GLYPHS cell) and points
// are this build's, so an old record keeps them after a curse is renamed, merged or retired. Chinese source text: a record is
// saved data, and abyss_i18n only translates where text is drawn.
//   {"v":1,"lv":深渊 level,"pts":points (curses + 手动强度),"push":手动强度 levels (only when > 0),"brave":1 (勇敢举动 only),
//    "list":[{"n":name,"g":SY_GLYPHS cell,"s":tier step 1 轻 2 中 3 重 (0 = an on/off curse),"tn":tier word ("" on/off),
//             "e":what that tier does,"grp":group,"p":points}]}   group order (the 深渊 page's), then option order
// Note() runs on the present thread every frame (dll_main.cpp, beside EldenNR_RunModeV1) and rebuilds only when the spec
// changes; the export, called on the DM's thread, copies the kept JSON. Empty outside a 深渊 run.
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "abyss_curse.h"

namespace curse_record {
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
inline const char* const kTierWord[] = {"", "轻", "中", "重"};
inline int Step(int i, int t) { return shenyuan::kOptions[i].tiers == 1 ? 0 : shenyuan::kOptions[i].tiers == 2 && t == 2 ? 3 : t; }   // as shenyuan_ui.cpp TierStep
inline std::string Build(const abyss_curse::Spec& c) {
    using namespace shenyuan;
    std::string o = "{\"v\":1,\"lv\":" + std::to_string(c.Level()) + ",\"pts\":" + std::to_string(c.Total());
    if (c.Push() > 0) o += ",\"push\":" + std::to_string(c.Push());
    if (c.brave) o += ",\"brave\":1";
    o += ",\"list\":[";
    bool first = true;
    for (int g = 0; g < int(Group::Count); ++g)
        for (int i = 0; i < kOptionCount; ++i) {
            const Option& op = kOptions[i];
            const int t = std::clamp(int(c.tiers[i]), 0, int(op.tiers));
            if (!t || int(op.group) != g) continue;
            if (!first) o += ',';
            first = false;
            const int s = Step(i, t);
            o += "{\"n\":"; Str(o, op.name);
            o += ",\"g\":" + std::to_string(op.glyph) + ",\"s\":" + std::to_string(s) + ",\"tn\":"; Str(o, kTierWord[s]);
            o += ",\"e\":"; Str(o, op.effect[std::min(t, int(op.tiers)) - 1]);
            o += ",\"grp\":"; Str(o, kGroupName[g]);
            o += ",\"p\":" + std::to_string(OptionPoints(i, t)) + '}';
        }
    o += "]}";
    return o;
}
// kept for the export: rebuilt when the spec changes, cleared outside a 深渊 run
struct Cache { SRWLOCK lock = SRWLOCK_INIT; std::string json; };
inline Cache& Kept() { static Cache c; return c; }
inline void Note(bool run, const abyss_curse::Spec& c) noexcept {
    static bool had = false;
    static abyss_curse::Spec last{};
    const bool on = run && c.on;
    if (on == had && (!on || c == last)) return;
    try {
        std::string s = on ? Build(c) : std::string();
        Cache& k = Kept();
        AcquireSRWLockExclusive(&k.lock);
        k.json.swap(s);
        ReleaseSRWLockExclusive(&k.lock);
        had = on; last = c;
    } catch (...) {}
}
}  // namespace curse_record

// Returns the bytes the JSON needs with its NUL (0: not in a 深渊 run); writes it when cap is enough.
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RunCursesV1(char* out, std::uint32_t cap) noexcept {
    curse_record::Cache& c = curse_record::Kept();
    AcquireSRWLockShared(&c.lock);
    const std::uint32_t need = c.json.empty() ? 0 : std::uint32_t(c.json.size() + 1);
    if (need && out && cap >= need) memcpy(out, c.json.c_str(), need);
    ReleaseSRWLockShared(&c.lock);
    return need;
}
