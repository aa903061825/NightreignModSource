#pragma once
// 战绩中的潜在能力数值按单张、叠加总值和同组卡片分别显示。
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
namespace ability_values {
enum Rule : uint8_t { None, Mul, Cut, Add, Tier };   // Mul: ∏(1+v)-1, Cut: 1-∏(1-v), Add: Σv, Tier: the highest
struct Line { const char* label; const char* text; };
struct Part { const char* label; Rule rule; float per; const char* unit; const char* sign; float max; };   // max 0 = none
struct Card {
    uint32_t goods; uint16_t group, line; uint8_t lineN; uint16_t part; uint8_t partN; const char* value;
    const Line* Lines() const; const Part* Parts() const;
};
#include "ability_values.generated.h"
static_assert(std::is_sorted(std::begin(kCards), std::end(kCards), [](const Card& a, const Card& b) { return a.goods < b.goods; }));
inline const Line* Card::Lines() const { return kLines + line; }
inline const Part* Card::Parts() const { return kParts + part; }
inline const Card* Find(uint32_t goods) {   // kCards is in the order of goods
    const auto* c = std::lower_bound(std::begin(kCards), std::end(kCards), goods, [](const Card& x, uint32_t g) { return x.goods < g; });
    return c != std::end(kCards) && c->goods == goods ? c : nullptr;
}
struct Sum {   // one part over the copies held
    double product = 1, sum = 0; int copies = 0;
    void Take(const Part& p, int n) {
        const double v = p.per;
        for (int i = 0; i < n; ++i) product *= p.rule == Cut ? 1 - v / 100 : 1 + v / 100;
        sum = p.rule == Tier ? std::max(sum, v) : sum + v * n;
        copies += n;
    }
    double Value(const Part& p) const {
        const double v = p.rule == Mul ? (product - 1) * 100 : p.rule == Cut ? (1 - product) * 100 : sum;
        return p.max > 0 ? std::min(v, double(p.max)) : v;
    }
};
inline std::string Number(double v) {   // one decimal, none when it is whole
    char t[24]; sprintf_s(t, "%.1f", v);
    std::string s = t;
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    return s;
}
}  // namespace ability_values
