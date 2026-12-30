// 本机伤害的明细：按来源（普攻、战技、技艺、绝招……）、按招式、按打的是谁分。只记自己的，不进联机帧，也不进 .dmh，只写进战绩 JSON。
// 分类用游戏自己算加成时看的那份标签：命中数据 +0x122 种类、+0x124 起 256 位标签（0xE70350 写、0x50F230 读），
// 所以和「提升战技攻击力」这类词条认的是同一批招式，换了参数也不用跟着改表。
// 工作线程独占；游戏线程只在命中时把编号抄进事件。纯逻辑，单元测试直接用。
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dm::detail {
using U64 = std::uint64_t;
enum Source : std::uint8_t { Other, Normal, Skill, Art, Ult, Spell, Item, SummonHit, DotTick, kSources };
constexpr const char* kKey[kSources] = {"other", "normal", "skill", "art", "ult", "spell", "item", "summon", "dot"};

struct Tags {
    std::uint8_t kind = 0;                  // 1／2 右左手武器、3 魔法、4 祷告、5 道具、9 踢、10 萨满、12 武器战技
    std::array<std::uint32_t, 8> bits{};
    bool Has(unsigned tag) const noexcept { return tag < 256 && ((bits[tag >> 5] >> (tag & 31)) & 1U) != 0; }
    template<class... T> bool Any(T... tag) const noexcept { return (Has(static_cast<unsigned>(tag)) || ...); }
};
// 战技、技艺、绝招的命中多半也带 130（近战武器攻击），所以普攻放在最后认
inline Source Classify(const Tags& t) noexcept {
    if (t.Has(123)) return Ult;
    if (t.Has(122)) return Art;
    if (t.Any(111, 112) || t.kind == 12) return Skill;
    if (t.Any(240, 241, 242) || t.kind == 5) return Item;
    if (t.kind == 3 || t.kind == 4 || t.kind == 10 || t.Any(118, 136)) return Spell;
    if (t.kind == 1 || t.kind == 2 || t.kind == 9 || t.Any(105, 130)) return Normal;
    return Other;
}

inline U64 Plus(U64 a, U64 b) noexcept { return b > UINT64_MAX - a ? UINT64_MAX : a + b; }
struct Sum {
    U64 damage = 0, hits = 0; std::uint32_t best = 0;
    void Add(const Sum& o) noexcept { damage = Plus(damage, o.damage); hits = Plus(hits, o.hits); best = std::max(best, o.best); }
};
struct Attack { std::uint32_t id = 0, weapon = 0; Source source = Other; Sum sum; };
struct Best { std::uint32_t amount = 0, attack = 0, weapon = 0; Source source = Other; };
struct Part {   // 打在某个敌人（或一组敌人）身上的
    U64 damage = 0, dot = 0; std::array<U64, 7> procs{};
    void Add(const Part& o) noexcept { damage = Plus(damage, o.damage); dot = Plus(dot, o.dot); for (std::size_t i = 0; i < 7; ++i) procs[i] = Plus(procs[i], o.procs[i]); }
};
struct Target { U64 handle = 0; Part part; };
// 和 native::SameHandle 一样：高 32 位是 0 或全 1 时只比低 32 位
inline bool SameBody(U64 a, U64 b) noexcept {
    const auto valid = [](U64 h) { return h && static_cast<std::uint32_t>(h) != UINT32_MAX; };
    const auto plain = [](U64 h) { return (h >> 32) == 0 || (h >> 32) == UINT32_MAX; };
    return valid(a) && valid(b) && (a == b || (plain(a) && plain(b) && static_cast<std::uint32_t>(a) == static_cast<std::uint32_t>(b)));
}

struct Detail {
    static constexpr std::size_t kAttacks = 96, kTargets = 96;   // 满了把最小的并进「其余」，总数不丢
    std::array<Sum, kSources> sources{};
    std::vector<Attack> attacks;    // 直接命中；id 0 = 放不下的合在一起
    std::vector<Target> targets;    // handle 0 = 放不下的合在一起
    Best best;

    bool Empty() const noexcept { return targets.empty() && attacks.empty(); }
    U64 Damage() const noexcept { U64 n = 0; for (const auto& s : sources) n = Plus(n, s.damage); return n; }
    void Clear() noexcept { sources = {}; attacks.clear(); targets.clear(); best = {}; }
    void Hit(U64 target, Source source, std::uint32_t attack, std::uint32_t weapon, std::uint32_t amount, bool counted) {
        if (!amount) return;
        Sum one{amount, counted ? 1ULL : 0ULL, amount};
        sources[source].Add(one);
        AddAttack({attack, weapon, source, one});
        if (amount > best.amount) best = {amount, attack, weapon, source};
        Part part; part.damage = amount; AddTarget(target, part);
    }
    void Dot(U64 target, U64 amount) {
        if (!amount) return;
        sources[DotTick].Add({amount, 0, 0});
        Part part; part.damage = part.dot = amount; AddTarget(target, part);
    }
    void Proc(U64 target, int ailment, U64 count) {
        if (!count || ailment < 0 || ailment >= 7) return;
        Part part; part.procs[static_cast<std::size_t>(ailment)] = count; AddTarget(target, part);
    }
    void Merge(const Detail& o) {
        for (std::size_t i = 0; i < kSources; ++i) sources[i].Add(o.sources[i]);
        for (const auto& a : o.attacks) AddAttack(a);
        for (const auto& t : o.targets) AddTarget(t.handle, t.part);
        if (o.best.amount > best.amount) best = o.best;
    }
    // 打在这些身体上的合计（Boss 本体，不含旁边的小怪）
    Part On(const std::vector<U64>& bodies) const noexcept {
        Part out;
        for (const auto& t : targets) for (const U64 b : bodies) if (SameBody(t.handle, b)) { out.Add(t.part); break; }
        return out;
    }

private:
    void AddAttack(const Attack& a) {
        for (auto& x : attacks) if (x.id == a.id && x.weapon == a.weapon && x.source == a.source) { x.sum.Add(a.sum); return; }
        if (attacks.size() < kAttacks) { attacks.push_back(a); return; }
        auto smallestEntry = std::min_element(attacks.begin(), attacks.end(), [](const Attack& l, const Attack& r) { return (l.id ? l.sum.damage : UINT64_MAX) < (r.id ? r.sum.damage : UINT64_MAX); });
        const Attack old = *smallestEntry; *smallestEntry = a;
        for (auto& x : attacks) if (!x.id) { x.sum.Add(old.sum); return; }
        // 还没有「其余」：再挤一个最小的出来当它
        smallestEntry = std::min_element(attacks.begin(), attacks.end(), [](const Attack& l, const Attack& r) { return l.sum.damage < r.sum.damage; });
        smallestEntry->sum.Add(old.sum); smallestEntry->id = smallestEntry->weapon = 0; smallestEntry->source = Other;
    }
    void AddTarget(U64 handle, const Part& part) {
        for (auto& t : targets) if (t.handle == handle || SameBody(t.handle, handle)) { t.part.Add(part); return; }
        if (targets.size() < kTargets) { targets.push_back({handle, part}); return; }
        auto least = [&] { return std::min_element(targets.begin(), targets.end(), [](const Target& l, const Target& r) { return (l.handle ? l.part.damage : UINT64_MAX) < (r.handle ? r.part.damage : UINT64_MAX); }); };
        auto smallestEntry = least(); const Part old = smallestEntry->part; *smallestEntry = {handle, part};
        for (auto& t : targets) if (!t.handle) { t.part.Add(old); return; }
        smallestEntry = least(); smallestEntry->part.Add(old); smallestEntry->handle = 0;
    }
};
// 一场的明细：打完那一刻定下
struct Fight { Detail all; bool bossKnown = false; Part boss; };

// ---------------------------------------------------------------- 战绩 JSON（只写进本机那一行）
inline void SourcesJson(std::string& out, const Detail& d) {
    out += ",\"sources\":{"; bool first = true;
    for (std::size_t i = 0; i < kSources; ++i) {
        const auto& s = d.sources[i];
        if (!s.damage) continue;
        if (!first) out += ',';
        first = false; out += '"'; out += kKey[i]; out += "\":[" + std::to_string(s.damage) + ',' + std::to_string(s.hits) + ',' + std::to_string(s.best) + ']';
    }
    out += '}';
}
inline void PartJson(std::string& out, const Part& p) {
    out += "{\"damage\":" + std::to_string(p.damage) + ",\"dot\":" + std::to_string(p.dot) + ",\"procs\":[";
    for (std::size_t i = 0; i < 7; ++i) { if (i) out += ','; out += std::to_string(p.procs[i]); }
    out += "]}";
}
inline void BestJson(std::string& out, const Best& b) {
    out += ",\"best\":{\"amount\":" + std::to_string(b.amount) + ",\"attack\":" + std::to_string(b.attack) + ",\"weapon\":" + std::to_string(b.weapon) + ",\"source\":\""; out += kKey[b.source]; out += '"';
}
// 伤害最高的若干招：[攻击编号, 武器, 来源, 伤害, 命中, 最高一击]
inline void AttacksJson(std::string& out, const Detail& d, std::size_t limit) {
    auto list = d.attacks;
    std::stable_sort(list.begin(), list.end(), [](const Attack& a, const Attack& b) { return a.sum.damage > b.sum.damage; });
    if (list.size() > limit) list.resize(limit);
    out += ",\"attacks\":[";
    for (std::size_t i = 0; i < list.size(); ++i) {
        const auto& a = list[i];
        if (i) out += ',';
        out += '[' + std::to_string(a.id) + ',' + std::to_string(a.weapon) + ",\"" + kKey[a.source] + "\"," + std::to_string(a.sum.damage) + ',' + std::to_string(a.sum.hits) + ',' + std::to_string(a.sum.best) + ']';
    }
    out += ']';
}
}
