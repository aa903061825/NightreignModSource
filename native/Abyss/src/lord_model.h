// 夜王出现概率: for each row of the
// random nightlord draw (深夜 / 永夜 / 深渊, the hook on 0xE7DDB0) a level that scales its weight. The draw picks one row
// among all of them, so a 夜王 and its 永夜之王 are separate entries. Shared by the page (odds_ui) and the draw.
// Entries: NightBossMenuParam rows 0..9 (the lords), then the 永夜之王 rows 10..16 and 18 (row = lord + 10; the game has
// none for 布德奇冥 and 史柴格斯).
#pragma once
#include <algorithm>
#include <cstdint>

namespace lords {
constexpr int kLords = 18, kPlain = 10;                  // entries; the first kPlain are the lords themselves
enum Level : int { Off, Lower, Default, Higher, VeryHigh, kLevels };   // 关闭 较低 默认 较高 非常高
constexpr double kMul[kLevels] = {0, .5, 1, 2, 4};
constexpr const char* kLevelName[kLevels] = {"关闭", "较低", "默认", "较高", "非常高"};
constexpr int kRow[kLords] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18};
constexpr int Lord(int e) { return kRow[e] % 10; }           // the lord an entry is (names, backdrop)
constexpr const char* kName[kPlain] = {"格拉狄乌斯", "艾德雷", "格诺斯塔", "玛利斯", "利普拉",
                                       "弗格尔", "卡莉果", "布德奇冥", "哈尔莫妮亚", "史柴格斯"};   // CL_MenuText 131060..131069
constexpr const char* kTitle[kPlain] = {"三头野兽", "碎身巨颚", "慧心虫", "征兆", "平衡律法的魔物",
                                        "暗中飞驰的猎人", "雾中裂缝", "黑夜化形者", "安定者们", "废弃物之王"};   // 131050..131059
constexpr bool Dlc(int e) { return Lord(e) >= 8; }
inline int EntryOfRow(int row) { for (int e = 0; e < kLords; ++e) if (kRow[e] == row) return e; return -1; }

struct Settings {
    uint8_t level[kLords];
    Settings() { std::fill(level, level + kLords, uint8_t(Default)); }
    bool operator==(const Settings&) const = default;
};

// One draw's weights by entry (its row's weight at the draw's grade) and whether the DLC lords can come.
struct Draw {
    double w[kLords]{};
    bool dlc = true;
    bool Can(int e) const { return w[e] > 0 && (dlc || !Dlc(e)); }
};
// This mod's table at grade 5 (what 永夜 / 深渊 draw at), for the page's numbers until the game's table is read.
inline Draw SampleDraw() { return {{500, 500, 500, 50, 500, 500, 500, 1000, 500, 1000, 500, 500, 500, 50, 500, 500, 500, 500}, true}; }

inline double Weight(const Draw& d, const Settings& s, int e) { return d.Can(e) ? d.w[e] * kMul[std::min<int>(s.level[e], VeryHigh)] : 0; }
// How often each entry comes. Nothing left on: the game's own draw (everything at 默认).
inline void Shares(const Draw& d, const Settings& s, double p[kLords]) {
    double total = 0;
    for (int e = 0; e < kLords; ++e) total += Weight(d, s, e);
    for (int e = 0; e < kLords; ++e) p[e] = total > 0 ? Weight(d, s, e) / total : 0;
    if (total > 0) return;
    for (int e = 0; e < kLords; ++e) total += d.Can(e) ? d.w[e] : 0;
    for (int e = 0; e < kLords; ++e) p[e] = total > 0 && d.Can(e) ? d.w[e] / total : 0;
}
// Can entry e be switched off and leave something to draw?
inline bool OthersOn(const Draw& d, const Settings& s, int e) {
    for (int j = 0; j < kLords; ++j) if (j != e && Weight(d, s, j) > 0) return true;
    return false;
}
}  // namespace lords
