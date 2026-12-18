// the Tuner below is no longer used: the 出征设置 page's terrain draw happens in the map chooser
// (abyss_terrain_draw.h), which only reads KindOf / VanillaWeight from here. What follows is the old menu's design.
// 深夜 terrain odds, chosen in NPC's 扩展功能 → 特异地形: 特异地形出现概率 (山顶, 火山口, 腐败森林, 隐城) and
// 大空洞出现概率, five levels each (her talk script keeps the level codes on 7435..7437 and 7438..7440).
// The expedition's map is drawn from MapPatternSet (MAP_PATTERN_SET_PARAM_ST, 440-byte rows). Row id % 10 is the
// terrain: 0 the usual map, 1 山顶, 2 火山口, 3 腐败森林, 4 大空洞, 5 “隐城”诺克拉缇欧; (id % 1000) / 10 is the
// nightlord target, whose draw takes both its 0–75 rows and its 1000s rows (the DLC added a second usual map and
// 大空洞 there). 深夜 (and so 永夜) reads chaosMatchWeight (s16 at +14); normal expeditions read other columns and are
// left alone. Per target, each level gives its kind a share of the draw:
//   不出现 none; 原版 the unmodded game's share (abyss_map_pattern_vanilla.generated.h); 较高 this mod's own share
//   (the table as loaded); 非常高 twice that; 必定出现 all of it, and then the other kind none (both 必定出现: they
//   split by this mod's own shares).
// Shares over the whole draw are scaled down together; the usual map takes what is left. Within a kind the rows keep
// the proportions of the table the share came from. Both 较高 puts the loaded values back.
// The table is found once by a memory scan on a worker thread; writes go to the live table. The host's draw decides
// the map in co-op.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>
#include "abyss_map_pattern_vanilla.generated.h"

namespace map_pattern {
enum Level : int { Higher, Never, Original, VeryHigh, Always, LevelCount };   // the code on the flags; 0 = default
constexpr char kType[] = "MAP_PATTERN_SET_PARAM_ST";
constexpr size_t kRowSize = 440, kWeight = 14;
enum Kind : int { Usual, Shifting, Hollow, KindCount, None = -1 };

inline Kind KindOf(int id) {
    const int terrain = id % 10;
    return terrain == 0 ? Usual : terrain == 4 ? Hollow : terrain <= 5 ? Shifting : None;
}
inline int16_t VanillaWeight(int id) {
    for (const auto& r : kVanilla) if (r.id == id) return r.weight;
    return 0;
}

class Tuner {
public:
    bool Located() const { return base_ != nullptr; }
    int Rows() const { return int(rows_.size()); }
    // Worker thread: scan committed read-write memory for the table's header. Slow; never on the render thread.
    bool Locate() {
        SYSTEM_INFO si{};
        GetSystemInfo(&si);
        auto* at = static_cast<uint8_t*>(si.lpMinimumApplicationAddress);
        auto* end = static_cast<uint8_t*>(si.lpMaximumApplicationAddress);
        MEMORY_BASIC_INFORMATION mbi{};
        while (at < end && VirtualQuery(at, &mbi, sizeof mbi) == sizeof mbi) {
            auto* begin = static_cast<uint8_t*>(mbi.BaseAddress);
            auto* stop = begin + mbi.RegionSize;
            if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE && Scan(begin, stop)) return true;
            at = stop;
        }
        return false;
    }
    // Worker thread: make the live table match the two levels. Returns false when the table is gone (scan again).
    bool Apply(int shifting, int hollow, int& writes, int& targets) {
        writes = targets = 0;
        if (!base_ || !Valid(base_, size_)) { base_ = nullptr; rows_.clear(); return false; }
        if (shifting < 0 || shifting >= LevelCount) shifting = Higher;
        if (hollow < 0 || hollow >= LevelCount) hollow = Higher;
        std::map<int, std::vector<size_t>> draws;
        for (size_t i = 0; i < rows_.size(); ++i) if (KindOf(rows_[i].id) != None) draws[rows_[i].id % 1000 / 10].push_back(i);
        for (auto& [target, members] : draws) {
            std::vector<int16_t> want(members.size());
            for (size_t j = 0; j < members.size(); ++j) want[j] = rows_[members[j]].loaded;
            if (shifting != Higher || hollow != Higher) targets += Plan(members, shifting, hollow, want);
            for (size_t j = 0; j < members.size(); ++j) writes += Write(rows_[members[j]].data + kWeight, want[j]);
        }
        return true;
    }
private:
    struct Row { int id; uint8_t* data; int16_t loaded, vanilla; };
    // One target's new weights (out of 10000). Returns 0 and leaves `want` as loaded when the draw has nothing to shape.
    int Plan(const std::vector<size_t>& members, int shifting, int hollow, std::vector<int16_t>& want) const {
        double loaded[KindCount]{}, vanilla[KindCount]{};
        for (size_t i : members) {
            loaded[KindOf(rows_[i].id)] += rows_[i].loaded;
            vanilla[KindOf(rows_[i].id)] += rows_[i].vanilla;
        }
        double loadedAll = 0, vanillaAll = 0;
        for (int k = 0; k < KindCount; ++k) { loadedAll += loaded[k]; vanillaAll += vanilla[k]; }
        if (loadedAll <= 0) return 0;
        const int level[KindCount] = {Higher, shifting, hollow};
        double share[KindCount]{};
        bool useVanilla[KindCount]{};
        for (int k = Shifting; k < KindCount; ++k) {
            const double own = loaded[k] / loadedAll;
            switch (level[k]) {
            case Never: share[k] = 0; break;
            case Original: share[k] = vanillaAll > 0 ? vanilla[k] / vanillaAll : own; useVanilla[k] = vanilla[k] > 0; break;
            case VeryHigh: share[k] = own * 2; break;
            case Always: share[k] = 1; break;
            default: share[k] = own; break;
            }
            if ((useVanilla[k] ? vanilla[k] : loaded[k]) <= 0) share[k] = 0;   // the target has no row of this kind
        }
        const bool always[KindCount] = {false, level[Shifting] == Always && share[Shifting] > 0, level[Hollow] == Always && share[Hollow] > 0};
        if (always[Shifting] && always[Hollow]) {
            const double sum = loaded[Shifting] + loaded[Hollow];
            share[Shifting] = loaded[Shifting] / sum;
            share[Hollow] = loaded[Hollow] / sum;
        } else if (always[Shifting]) share[Hollow] = 0;
        else if (always[Hollow]) share[Shifting] = 0;
        const double taken = share[Shifting] + share[Hollow];
        if (taken > 1) { share[Shifting] /= taken; share[Hollow] /= taken; }
        share[Usual] = std::max(0.0, 1 - share[Shifting] - share[Hollow]);
        useVanilla[Usual] = shifting == Original && hollow == Original && vanilla[Usual] > 0;
        if (share[Usual] > 0 && loaded[Usual] <= 0 && !useVanilla[Usual]) {   // no usual map: the kinds take it all
            if (taken <= 0) return 0;
            share[Shifting] /= taken; share[Hollow] /= taken; share[Usual] = 0;
        }
        for (size_t j = 0; j < members.size(); ++j) {
            const Row& r = rows_[members[j]];
            const int k = KindOf(r.id);
            const double from = useVanilla[k] ? r.vanilla : r.loaded, total = useVanilla[k] ? vanilla[k] : loaded[k];
            want[j] = int16_t(total > 0 ? std::lround(10000 * share[k] * from / total) : 0);
        }
        return 1;
    }
    static bool Valid(uint8_t* p, size_t available) {
        __try {
            if (available < 0x58) return false;
            const uint16_t count = *reinterpret_cast<uint16_t*>(p + 0xA);
            const uint64_t type = *reinterpret_cast<uint64_t*>(p + 0x10);
            const uint64_t first = *reinterpret_cast<uint64_t*>(p + 0x48);
            const size_t directory = 0x40 + size_t(count) * 24;
            if (!count || directory > available || type < directory || type + sizeof kType > available ||
                memcmp(p + type, kType, sizeof kType) || first < directory || first + count * kRowSize > type) return false;
            for (int i = 0; i < count; ++i)   // {u32 id, u32 pad, u64 data, u64 name}, rows back to back in id order
                if (*reinterpret_cast<uint64_t*>(p + 0x48 + 24 * i) != first + uint64_t(i) * kRowSize ||
                    (i && *reinterpret_cast<int32_t*>(p + 0x40 + 24 * i) <= *reinterpret_cast<int32_t*>(p + 0x40 + 24 * (i - 1)))) return false;
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool Scan(uint8_t* begin, uint8_t* stop) {
        __try {
            for (uint8_t* p = begin; p + 0x58 <= stop; p += 16) {
                const uint64_t type = *reinterpret_cast<uint64_t*>(p + 0x10);
                if (type < 0x58 || type + sizeof kType > size_t(stop - p) || p[type] != 'M' || !Valid(p, size_t(stop - p))) continue;
                Adopt(p, size_t(stop - p));
                return true;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        return false;
    }
    void Adopt(uint8_t* p, size_t available) {
        base_ = p; size_ = available; rows_.clear();
        const uint16_t count = *reinterpret_cast<uint16_t*>(p + 0xA);
        for (int i = 0; i < count; ++i) {
            const int id = *reinterpret_cast<int32_t*>(p + 0x40 + 24 * i);
            uint8_t* data = p + *reinterpret_cast<uint64_t*>(p + 0x48 + 24 * i);
            int16_t loaded;
            memcpy(&loaded, data + kWeight, 2);
            rows_.push_back({id, data, loaded, VanillaWeight(id)});
        }
    }
    static int Write(uint8_t* at, int16_t value) {
        __try {
            int16_t now;
            memcpy(&now, at, 2);
            if (now == value) return 0;
            memcpy(at, &value, 2);
            return 1;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }
    uint8_t* base_ = nullptr;
    size_t size_ = 0;
    std::vector<Row> rows_;
};
}  // namespace map_pattern
