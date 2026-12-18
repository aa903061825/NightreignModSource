// F7「手柄」页：手柄扳机快速松开的设置。真正执行的是表情轮盘（NightreignEmoteWheel.dll 包着游戏读手柄），
// 设置也只存在它的 EmoteWheel.ini 里（GamepadTriggerQuickRelease / GamepadTriggerReleaseDrop / GamepadTriggerPressRise），
// 这里只读写这三个键，别的键和注释原样留着；表情轮盘每秒看一次文件，改了约 1 秒内自己重新加载。
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace dm::pad {
struct TriggerConfig {
    int available = 0;          // 0 没加载表情轮盘（改了也没用），1 可用
    int quick = 1;              // 扳机快速松开：1 开
    int drop = 30, rise = 10;   // 回弹百分之几算松开（10~90）、松开后再压百分之几算按下（5~50）
    bool operator==(const TriggerConfig&) const = default;
};
// 表情轮盘读 ini 时的范围和默认值，和它一致（超出范围它按默认算）
constexpr int kDropMin = 10, kDropMax = 90, kRiseMin = 5, kRiseMax = 50;
constexpr int kDropOptions[] = {20, 30, 45, 60};
constexpr int kRiseOptions[] = {5, 10, 20};

inline std::string Trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
// 和表情轮盘一样解析：不分段，key=value，; # 开头是注释；超出范围按默认
inline TriggerConfig Parse(const std::string& text) {
    TriggerConfig c; c.available = 1;
    auto take = [](const std::string& value, int fallback, int low, int high) {
        if (value.empty()) return fallback;
        char* end = nullptr; const long v = std::strtol(value.c_str(), &end, 0);
        return end != value.c_str() && v >= low && v <= high ? int(v) : fallback;
    };
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        const std::string line = Trim(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        const auto eq = line.find('=');
        if (!line.empty() && line[0] != ';' && line[0] != '#' && line[0] != '[' && eq != std::string::npos) {
            const std::string key = Trim(line.substr(0, eq)), value = Trim(line.substr(eq + 1));
            if (key == "GamepadTriggerQuickRelease") c.quick = take(value, 1, 0, 1);
            else if (key == "GamepadTriggerReleaseDrop") c.drop = take(value, 30, kDropMin, kDropMax);
            else if (key == "GamepadTriggerPressRise") c.rise = take(value, 10, kRiseMin, kRiseMax);
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return c;
}
// 只改这三个键：有就原地换成 key=value，没有就接在 GamepadHoldMs 那行后面，再没有就放末尾
inline std::string Apply(const std::string& text, const TriggerConfig& c) {
    const std::string keys[3] = {"GamepadTriggerQuickRelease", "GamepadTriggerReleaseDrop", "GamepadTriggerPressRise"};
    const std::string values[3] = {std::to_string(c.quick ? 1 : 0), std::to_string(c.drop), std::to_string(c.rise)};
    bool done[3] = {};
    std::string out, missingAfterHold; std::size_t holdEnd = std::string::npos;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start + 1);
        const std::string t = Trim(line);
        const auto eq = t.find('=');
        if (!t.empty() && t[0] != ';' && t[0] != '#' && eq != std::string::npos) {
            const std::string key = Trim(t.substr(0, eq));
            for (int i = 0; i < 3; ++i) if (key == keys[i]) { line = key + "=" + values[i] + "\r\n"; done[i] = true; break; }
            if (key == "GamepadHoldMs") { if (line.back() != '\n') line += "\r\n"; out += line; holdEnd = out.size(); line.clear(); }
        }
        out += line;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    std::string missing;
    for (int i = 0; i < 3; ++i) if (!done[i]) missing += keys[i] + "=" + values[i] + "\r\n";
    if (missing.empty()) return out;
    if (holdEnd != std::string::npos) return out.insert(holdEnd, missing);
    if (out.find("[EmoteWheel]") == std::string::npos) out = "[EmoteWheel]\r\n" + out;
    if (!out.empty() && out.back() != '\n') out += "\r\n";
    return out + missing;
}
}
