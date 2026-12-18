// 特异地形 (then
//which special terrains a random draw may land on and how often a special one comes at
// all, one setting for all three modes. Shared by the page (odds_ui) and the draw (the map planner hook): both work out
// the same shares from the same table.
// Terrains as the game numbers them: MapPatternSet id % 10 and the pattern's flag 7600 + t; 6 = 贝瑞特 (ported).
#pragma once
#include <algorithm>
#include <cstdint>

namespace terrain {
enum Tier : int { Original, Higher, VeryHigh, Always, kTiers };   // 原版 较高 非常高 必定
constexpr int kKinds = 6, kSlots = 7;                     // the page's cards; weights by terrain 0..6
constexpr int kKindTerrain[kKinds] = {1, 2, 3, 4, 5, 6};
constexpr const char* kKindName[kKinds] = {"山顶", "火山口", "腐败森林", "大空洞", "“隐城”诺克拉缇欧", "“塔之镇”贝瑞特"};   // CL_MenuText 131111 131110 131112 131114 131113 131116
constexpr const char* kTierName[kTiers] = {"原版", "较高", "非常高", "必定"};
constexpr uint8_t kAllOn = (1u << kKinds) - 1;
inline constexpr uint8_t Bit(int terrain) { return uint8_t(1u << (terrain - 1)); }
// 贝瑞特 was off by default (frame drops, town crash); after the MAIN raise and the collision merge:
// performance is fine, so all six are on again.
constexpr uint8_t kDefaultOn = kAllOn;

struct Settings {
    uint8_t on = kDefaultOn;
    uint8_t tier = Higher;
    bool operator==(const Settings&) const = default;
};

// One draw (a nightlord target) summed by terrain. van: the unmodded game's 深夜 weights; own: this mod's (as loaded).
// 贝瑞特 has no weight of its own: it takes the mean of the four classic ones of the same table.
struct Draw {
    double van[kSlots]{}, own[kSlots]{};
    void FillBelurat() {
        for (double* w : {van, own}) {
            double s = 0; int n = 0;
            for (int t : {1, 2, 3, 5}) if (w[t] > 0) { s += w[t]; ++n; }
            w[6] = n ? s / n : 0;
        }
    }
};
// The base nightlord targets (MapPatternSet 0..5 + 1000..1005 of target 0), for the page's numbers.
inline Draw SampleDraw() {
    Draw d{{11400, 600, 600, 600, 1800, 600, 0}, {4000, 1000, 1000, 1000, 2000, 1000, 0}};
    d.FillBelurat();
    return d;
}

// How often each terrain comes (p[0] = the usual map). The tier sets the usual map's share: 原版 the unmodded game's,
// 较高 this mod's, 非常高 half of that, 必定 none. The specials split the rest by their table's proportions among the ones
// switched on; none on (or none in this draw) leaves the usual map alone.
inline void Shares(const Draw& d, uint8_t on, int tier, double p[kSlots]) {
    const double* w = tier == Original ? d.van : d.own;
    double total = 0, special = 0;
    for (int t = 0; t < 6; ++t) total += w[t];   // the game's own table: 贝瑞特 takes nothing from the usual map
    for (int t = 1; t < kSlots; ++t) if (on & Bit(t)) special += w[t];
    std::fill(p, p + kSlots, 0.0);
    if (special <= 0) { p[0] = 1; return; }
    const double usual = total > 0 ? w[0] / total : 0;
    double u = tier == Always ? 0 : tier == VeryHigh ? usual * .5 : usual;
    if (w[0] <= 0) u = 0;
    p[0] = u;
    for (int t = 1; t < kSlots; ++t) if (on & Bit(t)) p[t] = (1 - u) * w[t] / special;
}
}  // namespace terrain
