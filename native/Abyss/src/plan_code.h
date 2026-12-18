// 方案: one hero's 天赋树 and a set of relics to aim for, each relic line
// with its importance, and a name. Players build them without owning the relics, share them as 方案码 and 套用 them
// (plan_fill.h picks what they hold).
//
// 方案码 = "EN1" + base62 of the bits below + a 16-bit check. Everything is said by permanent ids (plan_ids.generated.h:
// tree nodes, their options, relic lines, their variants, 调律), never by slot or catalog index, which move with every
// tree / catalog version; a code made today still reads after the tree changes. Ids that no longer exist are dropped
// (Decoded.dropped) and the build is tidied the way a save is (FitPicks, Prune).
//
// bits: hero 4 | flags 2 (1 tree, 2 relics) | name length 5 + bytes (UTF-8, <= 30)
//       tree:   version 8 | nodes V | per node: id V, options? 1, then rank V or (n V, per option: its id V, count 2)
//       relics: sockets 7 | each normal one: 品阶 3, per line: on 1 (line id V, variant V, importance 2)
//                         | 核心遗物: engine 3, 调律 2, per 调律: id V, step V, importance 2
//       V = 4-bit groups, low first, each followed by a "more" bit
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "relic_api.h"
#include "relic_catalog.generated.h"
#include "yongye_model.h"
#include "plan_ids.generated.h"

namespace plan {

inline constexpr int kSockets = 7, kCoreSocket = 6, kNameMax = 30;
inline constexpr int kEngineN = int(sizeof(relic_cat_ui::kEngine) / sizeof(relic_cat_ui::kEngine[0]));
enum Imp : uint8_t { ImpNone = 0, ImpLow = 1, ImpMid = 2, ImpHigh = 3 };   // 可选 重要 必需
inline constexpr const char* kImpName[4] = {"", "可选", "重要", "必需"};
inline constexpr float kImpWeight[4] = {0.f, 1.f, 3.f, 9.f};

// A planned relic: Core's record shape (uid 0). Normal: line[i] -1 = 不限 (any line does), colour = its 特色's.
// 核心遗物: engine (0xFF = any), grade = how many 调律 are set, tune[i] / step[i].
struct PRelic {
    bool on = false;
    relic_api::Rec rec{};
    uint8_t imp[3] = {ImpMid, ImpMid, ImpMid};
    PRelic() { rec.line[0] = rec.line[1] = rec.line[2] = -1; rec.tune[0] = rec.tune[1] = rec.tune[2] = -1; rec.grade = 6; rec.engine = 0xFF; }
};
struct Plan {
    std::string name;   // UTF-8
    int hero = 0;
    bool tree = false;
    yongye::Build build{};
    PRelic relic[kSockets];
    bool Relics() const { for (const auto& r : relic) if (r.on) return true; return false; }
};
struct Read { bool ok = false; int dropped = 0; int version = 0; };
//  the 天赋树 page's 导入 list (relic_ui's library): a plan, its 方案码, where it is from (0 own, 1 网页, 2 收藏)
struct Listed { Plan plan; std::string code; int tag = 0; };

// ---- the id tables must match the data they were made from (scripts/gen_plan_ids.py)
namespace detail {
constexpr uint64_t Fnv(uint64_t h, const char* s) {
    for (; *s; ++s) { h ^= uint8_t(*s); h *= 0x100000001b3ull; }
    h ^= 0; h *= 0x100000001b3ull;
    return h;
}
constexpr uint64_t TreeHash() {
    uint64_t h = 0xcbf29ce484222325ull;
    for (int j = 0; j < yongye::kSlotTotal; ++j) h = Fnv(h, yongye::kDefs[j].name);
    for (int j = 0; j < yongye::kSlotTotal; ++j)
        if (yongye::kDefs[j].choice > 0) {
            const auto& c = yongye::kChoices[yongye::kDefs[j].choice];
            for (int k = 0; k < c.count; ++k) h = Fnv(h, c.opts[k].name);
        }
    return h;
}
constexpr uint64_t LineHash() {
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned i = 0; i < relic_cat_ui::kLines; ++i) {
        const auto& L = relic_cat_ui::kLine[i];
        h = Fnv(h, L.fid);
        for (int v = 0; v < L.nvar; ++v) h = Fnv(h, relic_cat_ui::kVarLabel[L.varOff + v] ? relic_cat_ui::kVarLabel[L.varOff + v] : "");
    }
    return h;
}
constexpr uint64_t TuneHash() {
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned i = 0; i < relic_cat_ui::kTunes; ++i) {
        const auto& T = relic_cat_ui::kTune[i];
        const char e[2] = {char('0' + T.engine), 0};
        for (const char* s = e; *s; ++s) { h ^= uint8_t(*s); h *= 0x100000001b3ull; }
        h = Fnv(h, T.text);
    }
    return h;
}
}  // namespace detail
static_assert(plan_ids::kSlots == yongye::kSlotTotal && plan_ids::kTreeVersion == yongye::kTreeVersion, "rerun scripts/gen_plan_ids.py");
static_assert(plan_ids::kLines == int(relic_cat_ui::kLines) && plan_ids::kTunes == int(relic_cat_ui::kTunes), "rerun scripts/gen_plan_ids.py");
static_assert(detail::TreeHash() == plan_ids::kTreeHash, "tree names changed: rerun scripts/gen_plan_ids.py");
static_assert(detail::LineHash() == plan_ids::kLineHash, "relic lines changed: rerun scripts/gen_plan_ids.py");
static_assert(detail::TuneHash() == plan_ids::kTuneHash, "调律 changed: rerun scripts/gen_plan_ids.py");

// ---- bits
struct Bits {
    std::vector<uint8_t> b; size_t n = 0;   // n = bits written / read
    void Put(uint32_t v, int w) { for (int i = 0; i < w; ++i, ++n) { if ((n >> 3) >= b.size()) b.push_back(0); if ((v >> i) & 1) b[n >> 3] |= uint8_t(1u << (n & 7)); } }
    void PutV(uint64_t v) { do { Put(uint32_t(v & 15), 4); v >>= 4; Put(v ? 1 : 0, 1); } while (v); }
    bool Get(int w, uint32_t& v) { v = 0; for (int i = 0; i < w; ++i, ++n) { if ((n >> 3) >= b.size()) return false; v |= uint32_t((b[n >> 3] >> (n & 7)) & 1) << i; } return true; }
    bool GetV(uint64_t& v) {
        v = 0;
        for (int s = 0; s < 64; s += 4) { uint32_t g, more; if (!Get(4, g) || !Get(1, more)) return false; v |= uint64_t(g) << s; if (!more) return true; }
        return false;
    }
};
inline uint16_t Check(const uint8_t* p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 16777619u; } return uint16_t(h ^ (h >> 16)); }

inline constexpr char kDigits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
inline constexpr const char* kPrefix = "EN1";
inline int DigitOf(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'Z' ? c - 'A' + 10 : c >= 'a' && c <= 'z' ? c - 'a' + 36 : -1; }
// bytes -> base62 (a leading 1 byte keeps leading zeros)
inline std::string ToText(const std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> num; num.reserve(bytes.size() + 1); num.push_back(1); num.insert(num.end(), bytes.begin(), bytes.end());
    std::string out;
    size_t lead = 0;
    while (lead < num.size()) {
        uint32_t rem = 0;
        for (size_t i = lead; i < num.size(); ++i) { const uint32_t cur = (rem << 8) | num[i]; num[i] = uint8_t(cur / 62); rem = cur % 62; }
        out.push_back(kDigits[rem]);
        while (lead < num.size() && !num[lead]) ++lead;
    }
    return std::string(out.rbegin(), out.rend());
}
inline bool FromText(const char* s, size_t len, std::vector<uint8_t>& bytes) {
    std::vector<uint8_t> num;   // big-endian
    for (size_t i = 0; i < len; ++i) {
        const int d = DigitOf(s[i]); if (d < 0) return false;
        uint32_t carry = uint32_t(d);
        for (size_t k = num.size(); k-- > 0;) { const uint32_t cur = uint32_t(num[k]) * 62 + carry; num[k] = uint8_t(cur & 255); carry = cur >> 8; }
        while (carry) { num.insert(num.begin(), uint8_t(carry & 255)); carry >>= 8; }
    }
    if (num.empty() || num[0] != 1) return false;
    bytes.assign(num.begin() + 1, num.end());
    return true;
}

// ---- encode
inline std::string Utf8Cut(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    while (n > 0 && (uint8_t(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}
inline std::string Encode(const Plan& p) {
    using namespace yongye;
    Bits o;
    const bool rel = p.Relics();
    o.Put(uint32_t(p.hero), 4);
    o.Put((p.tree ? 1u : 0u) | (rel ? 2u : 0u), 2);
    const std::string name = Utf8Cut(p.name, kNameMax);
    o.Put(uint32_t(name.size()), 5);
    for (char c : name) o.Put(uint8_t(c), 8);
    if (p.tree) {
        o.Put(uint32_t(kTreeVersion), 8);
        std::vector<int> js;
        for (int j = HeroFrom(p.hero); j < HeroTo(p.hero); ++j) if (p.build.v[j]) js.push_back(j);
        o.PutV(js.size());
        for (int j : js) {
            o.PutV(plan_ids::kNode[j]);
            const Choice* c = ChoiceIn(kDefs[j]);
            o.Put(c ? 1 : 0, 1);
            if (!c) { o.PutV(p.build.v[j]); continue; }
            int n = 0;
            for (int k = 0; k < c->count; ++k) n += Taken(*c, p.build.v[j], k) > 0;
            o.PutV(uint64_t(n));
            for (int k = 0; k < c->count; ++k)
                if (const int t = Taken(*c, p.build.v[j], k)) { o.PutV(plan_ids::kOpt[plan_ids::kOptFrom[j] + k]); o.Put(uint32_t(std::min(t, 3)), 2); }
        }
    }
    if (rel) {
        uint32_t mask = 0;
        for (int s = 0; s < kSockets; ++s) if (p.relic[s].on) mask |= 1u << s;
        o.Put(mask, 7);
        for (int s = 0; s < kSockets; ++s) {
            const PRelic& r = p.relic[s];
            if (!r.on) continue;
            if (s == kCoreSocket) {
                o.Put(r.rec.engine < kEngineN ? r.rec.engine : 7, 3);
                int n = 0; for (int i = 0; i < 3; ++i) n += r.rec.tune[i] >= 0 && r.rec.tune[i] < int(relic_cat_ui::kTunes);
                o.Put(uint32_t(n), 2);
                for (int i = 0; i < 3; ++i) {
                    const int t = r.rec.tune[i];
                    if (t < 0 || t >= int(relic_cat_ui::kTunes)) continue;
                    o.PutV(plan_ids::kTune[t]); o.PutV(uint64_t(std::max<int>(r.rec.step[i], 0))); o.Put(r.imp[i] & 3, 2);
                }
                continue;
            }
            o.Put(uint32_t(std::clamp<int>(r.rec.grade, 1, 6)), 3);
            for (int i = 0; i < 3; ++i) {
                const int l = r.rec.line[i];
                const bool on = l >= 0 && l < int(relic_cat_ui::kLines);
                o.Put(on ? 1 : 0, 1);
                if (!on) continue;
                const int nv = plan_ids::kVarFrom[l + 1] - plan_ids::kVarFrom[l];
                o.PutV(plan_ids::kLine[l]);
                o.PutV(nv ? plan_ids::kVar[plan_ids::kVarFrom[l] + std::clamp<int>(r.rec.var[i], 0, nv - 1)] : 0);
                o.Put(r.imp[i] & 3, 2);
            }
        }
    }
    std::vector<uint8_t> bytes = o.b;
    const uint16_t ck = Check(bytes.data(), bytes.size());
    bytes.push_back(uint8_t(ck)); bytes.push_back(uint8_t(ck >> 8));
    return kPrefix + ToText(bytes);
}

// ---- decode
inline int SlotOfNode(int hero, uint64_t id) {
    for (int j = yongye::HeroFrom(hero); j < yongye::HeroTo(hero); ++j) if (plan_ids::kNode[j] == id) return j;
    return -1;
}
inline int OptOf(int slot, uint64_t id) {
    for (int k = plan_ids::kOptFrom[slot]; k < plan_ids::kOptFrom[slot + 1]; ++k) if (plan_ids::kOpt[k] == id) return k - plan_ids::kOptFrom[slot];
    return -1;
}
inline int LineOf(uint64_t id) { for (int i = 0; i < plan_ids::kLines; ++i) if (plan_ids::kLine[i] == id) return i; return -1; }
inline int VarOf(int line, uint64_t id) {
    for (int k = plan_ids::kVarFrom[line]; k < plan_ids::kVarFrom[line + 1]; ++k) if (plan_ids::kVar[k] == id) return k - plan_ids::kVarFrom[line];
    for (int k = 0; k < plan_ids::kVarAliases; ++k)   // a variant that left the catalog (拳爪类／软鞭类 -> 短兵类)
        if (plan_ids::kVarAlias[k].line == line && plan_ids::kVarAlias[k].id == id) return plan_ids::kVarAlias[k].var;
    return plan_ids::kVarFrom[line + 1] == plan_ids::kVarFrom[line] && id == 0 ? 0 : -1;
}
inline int TuneOf(uint64_t id) { for (int i = 0; i < plan_ids::kTunes; ++i) if (plan_ids::kTune[i] == id) return i; return -1; }

inline Read DecodeBytes(const std::vector<uint8_t>& all, Plan& p) {
    using namespace yongye;
    Read r;
    if (all.size() < 3) return r;
    const std::vector<uint8_t> body(all.begin(), all.end() - 2);
    if (Check(body.data(), body.size()) != uint16_t(all[all.size() - 2] | (all[all.size() - 1] << 8))) return r;
    Bits in; in.b = body;
    p = Plan{};
    uint32_t hero, flags, nlen;
    if (!in.Get(4, hero) || !in.Get(2, flags) || !in.Get(5, nlen) || hero >= uint32_t(kHeroCount)) return r;
    p.hero = int(hero);
    for (uint32_t i = 0; i < nlen; ++i) { uint32_t c; if (!in.Get(8, c)) return r; p.name.push_back(char(c)); }
    if (flags & 1) {
        uint32_t ver; uint64_t n;
        if (!in.Get(8, ver) || !in.GetV(n) || n > 400) return r;
        r.version = int(ver);
        p.tree = true;
        for (uint64_t i = 0; i < n; ++i) {
            uint64_t id; uint32_t isChoice;
            if (!in.GetV(id) || !in.Get(1, isChoice)) return r;
            const int j = SlotOfNode(p.hero, id);
            const Choice* c = j >= 0 ? ChoiceIn(kDefs[j]) : nullptr;
            if (!isChoice) {
                uint64_t rank; if (!in.GetV(rank)) return r;
                if (j < 0 || c) { ++r.dropped; continue; }
                p.build.v[j] = Rank(std::min<uint64_t>(rank, uint64_t(std::max<int>(kDefs[j].ranks, 1))));
                continue;
            }
            uint64_t m; if (!in.GetV(m) || m > 64) return r;
            bool lost = j < 0 || !c;
            for (uint64_t q = 0; q < m; ++q) {
                uint64_t oid; uint32_t cnt;
                if (!in.GetV(oid) || !in.Get(2, cnt)) return r;
                if (lost) continue;
                const int k = OptOf(j, oid);
                if (k < 0 || k >= c->count) { ++r.dropped; continue; }
                if (c->kind == Pick::Multi) p.build.v[j] |= Rank(std::min<uint32_t>(std::max<uint32_t>(cnt, 1), kCountMax)) << (k * kCountBits);
                else p.build.v[j] |= Rank(1) << k;
            }
            if (lost) ++r.dropped;
        }
        FitPicks(p.build, p.hero);
        Prune(p.build);
        FitCarryLevel(p.build, p.hero, kLevelMax);
    }
    if (flags & 2) {
        uint32_t mask; if (!in.Get(7, mask)) return r;
        for (int s = 0; s < kSockets; ++s) {
            if (!((mask >> s) & 1)) continue;
            PRelic& x = p.relic[s];
            x.on = true;
            if (s == kCoreSocket) {
                uint32_t eng, n; if (!in.Get(3, eng) || !in.Get(2, n)) return r;
                x.rec.core = 1;
                x.rec.engine = eng < kEngineN ? uint8_t(eng) : 0xFF;
                int at = 0;
                for (uint32_t i = 0; i < n; ++i) {
                    uint64_t id, step; uint32_t imp;
                    if (!in.GetV(id) || !in.GetV(step) || !in.Get(2, imp)) return r;
                    const int t = TuneOf(id);
                    if (t < 0 || (x.rec.engine != 0xFF && relic_cat_ui::kTune[t].engine != x.rec.engine)) { ++r.dropped; continue; }
                    x.rec.tune[at] = int16_t(t); x.rec.step[at] = int16_t(std::min<uint64_t>(step, 255)); x.imp[at] = uint8_t(imp); ++at;
                }
                x.rec.grade = uint8_t(at);
                continue;
            }
            uint32_t grade; if (!in.Get(3, grade)) return r;
            x.rec.grade = uint8_t(std::clamp<uint32_t>(grade, 1, 6));
            for (int i = 0; i < 3; ++i) {
                uint32_t on; if (!in.Get(1, on)) return r;
                if (!on) continue;
                uint64_t id, var; uint32_t imp;
                if (!in.GetV(id) || !in.GetV(var) || !in.Get(2, imp)) return r;
                const int l = LineOf(id);
                const int v = l >= 0 ? VarOf(l, var) : -1;
                if (l < 0 || v < 0) { ++r.dropped; continue; }
                x.rec.line[i] = int16_t(l); x.rec.var[i] = uint8_t(v); x.imp[i] = uint8_t(imp);
            }
            if (x.rec.line[0] >= 0) x.rec.colour = relic_cat_ui::kLine[x.rec.line[0]].colour;
        }
    }
    r.ok = true;
    return r;
}
// Finds the first 方案码 in some text (a chat line, a post): "EN1" and the base62 after it. A code glued to more
// letters on the right reads as long as the check matches, so the tail is trimmed until one does.
inline Read Decode(const std::string& text, Plan& p, std::string* code = nullptr) {
    for (size_t at = text.find(kPrefix); at != std::string::npos; at = text.find(kPrefix, at + 1)) {
        size_t end = at + 3;
        while (end < text.size() && DigitOf(text[end]) >= 0) ++end;
        for (size_t e = end; e >= at + 3 + 8 && e + 12 >= end; --e) {
            std::vector<uint8_t> bytes;
            if (!FromText(text.data() + at + 3, e - at - 3, bytes)) continue;
            const Read r = DecodeBytes(bytes, p);
            if (r.ok) { if (code) *code = text.substr(at, e - at); return r; }
        }
    }
    return {};
}

}  // namespace plan
