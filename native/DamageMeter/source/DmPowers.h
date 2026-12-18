#pragma once
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dm {
inline bool JsonObjectOk(const std::string& s) noexcept;  // DmCore.h
constexpr std::size_t kPowersBytes = 256 * 1024, kPowerRows = 384, kPowerPlayers = 8;
using PowerList = std::vector<std::pair<std::uint64_t, std::string>>;  // 0 = 本机，其余按 Steam ID
using PowerRecordFn = std::uint32_t(__cdecl*)(std::uint32_t, std::uint64_t*, char*, std::uint32_t);

namespace powers {
constexpr std::string_view prefix = R"({"v":1,"list":[)";
// JsonObjectOk has already checked syntax, escapes and UTF-8. Walk one value without interpreting its strings.
inline std::string_view Value(std::string_view& s) {
    const auto input = s;
    int depth = 0;
    bool quoted = false;
    while (!s.empty()) {
        const char ch = s.front();
        if (quoted) {
            if (ch == '\\') s.remove_prefix(1);
            else if (ch == '"') quoted = false;
        } else if (ch == '"') quoted = true;
        else if (ch == '{' || ch == '[') ++depth;
        else if (ch == '}' || ch == ']') { if (!depth) break; --depth; }
        else if (depth == 0 && (ch == ',' || ch == ':')) break;
        s.remove_prefix(1);
    }
    auto value = input.substr(0, input.size() - s.size());
    while (value.starts_with(' ')) value.remove_prefix(1);
    while (value.ends_with(' ')) value.remove_suffix(1);
    return value;
}
inline bool RowOk(std::string_view row) {
    if (!row.starts_with('{') || !row.ends_with('}')) return false;
    row = row.substr(1, row.size() - 2);
    unsigned seen = 0;
    constexpr std::string_view fields[] = {"\"id\"", "\"n\"", "\"r\"", "\"d\"", "\"t\"", "\"c\"", "\"e\""};
    constexpr unsigned limit[] = {0xfffffff, 0, 3, 2, 65535, 65535, 0};
    while (!row.empty()) {
        const auto key = Value(row);
        if (!row.starts_with(':')) return false;
        row.remove_prefix(1);
        const auto v = Value(row);
        for (unsigned i = 0; i < std::size(fields); ++i) if (key == fields[i]) {
            if (seen & (1u << i)) return false;
            seen |= 1u << i;
            if (!limit[i]) {
                if (v.size() <= 2 || v.front() != '"') return false;
            } else {
                unsigned x = 0;
                const auto end = v.data() + v.size();
                const auto num = std::from_chars(v.data(), end, x);
                if (num.ec != std::errc{} || num.ptr != end || x > limit[i] || (!x && (i == 0 || i == 5))) return false;
            }
        }
        if (!row.empty()) row.remove_prefix(1);  // comma
    }
    return (seen & 63u) == 63u;
}
using Rows = std::vector<std::string_view>;
inline bool Parse(const std::string& json, Rows* rows = nullptr) {
    if (json.size() > kPowersBytes || !json.starts_with(prefix) || !json.ends_with("]}") || !JsonObjectOk(json)) return false;
    auto s = std::string_view(json).substr(prefix.size(), json.size() - prefix.size() - 2);
    std::size_t n = 0;
    while (!s.empty()) {
        const auto row = Value(s);
        if (++n > kPowerRows || !RowOk(row)) return false;
        if (rows) rows->push_back(row);
        if (!s.empty()) {
            if (s.front() != ',') return false;
            s.remove_prefix(1);
        }
    }
    return n != 0;
}
// 同一次出征重开游戏，本机 Core 可能从空表开始，队友仍可能同步整局。只在续记边界去掉
// 两份快照重叠的行，保留相同物品在不同时间的每一次获得。平时直接用最新原文。
inline std::string Join(const std::string& before, const std::string& live) {
    if (before.empty() || before == live) return live;
    if (live.empty()) return before;
    Rows a, b;
    if (!Parse(before, &a)) return live;
    if (!Parse(live, &b)) return before;
    std::size_t overlap = std::min(a.size(), b.size());
    while (overlap && !std::equal(a.end() - static_cast<std::ptrdiff_t>(overlap), a.end(), b.begin())) --overlap;
    if (overlap == a.size()) return live;
    if (overlap == b.size()) return before;
    const auto keep = std::min(a.size() - overlap, kPowerRows - b.size());
    if (!keep) return live;
    std::string out(prefix);
    for (std::size_t i = a.size() - overlap - keep; i < a.size() - overlap; ++i) { out += a[i]; out += ','; }
    out.append(live, prefix.size());
    return out.size() <= kPowersBytes ? out : live;
}
} // namespace powers

inline bool PowersOk(const std::string& json) { return powers::Parse(json); }
inline const std::string* PowersOf(const PowerList& list, std::uint64_t id) {
    for (const auto& [steam, json] : list) if (steam == id) return &json;
    return nullptr;
}
struct PowerCapture {
    PowerList previous, live;
    bool Read(PowerRecordFn fn) {
        if (!fn) return false;
        bool changed = false;
        std::string buf;
        for (std::uint32_t i = 0; i < 6; ++i) {
            // 名单中间也可能没有记录。大小查询和拷贝之间可能换人，只认实际拷贝时的 steam。
            const auto size = fn(i, nullptr, nullptr, 0);
            if (size < 2 || size > kPowersBytes + 1) continue;
            buf.assign(size, '\x7f');
            std::uint64_t steam = 0;
            const auto need = fn(i, &steam, buf.data(), size);
            if (need < 2 || need > size || buf[need - 1] != 0 || (i == 0) != (steam == 0)) continue;
            buf.resize(need - 1);
            auto it = std::find_if(live.begin(), live.end(), [&](const auto& p) { return p.first == steam; });
            if ((it != live.end() && it->second == buf) || !PowersOk(buf)) continue;
            if (it != live.end()) it->second = buf;
            else if (live.size() < kPowerPlayers) live.emplace_back(steam, buf);
            else continue;
            changed = true;
        }
        return changed;
    }
    PowerList Snapshot() const {
        PowerList all = previous;
        for (const auto& [id, json] : live) {
            auto it = std::find_if(all.begin(), all.end(), [&](const auto& p) { return p.first == id; });
            if (it != all.end()) it->second = powers::Join(it->second, json);
            else if (all.size() < kPowerPlayers) all.emplace_back(id, json);
        }
        return all;
    }
};
} // namespace dm
