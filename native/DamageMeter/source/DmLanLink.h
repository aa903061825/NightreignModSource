// 启动器局域网读数；纯逻辑，不依赖 Windows，也不分配内存。
#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <string_view>
#include "DmTextKey.h"

namespace dm::link {
enum class LanState { Ok, Missing, Stale, Bad };
inline const char* LanStateWord(LanState s) noexcept {
    switch (s) {
    case LanState::Ok: return "ok";
    case LanState::Missing: return "missing";
    case LanState::Stale: return "stale";
    default: return "bad";
    }
}
inline bool LanFresh(std::uint64_t stamp, std::uint64_t now) noexcept {
    return (now >= stamp ? now - stamp : stamp - now) <= 10000;
}
struct LanEntry { std::uint64_t id = 0; int loss = 0; }; // id=0 是 *；文件延迟仅校验，不使用
struct LanData {
    LanState state = LanState::Missing;
    std::uint64_t stamp = 0;
    std::array<LanEntry,16> entries{};
    std::size_t count = 0;
    int LossFor(std::uint64_t id, std::size_t remoteCount, std::uint64_t now) const noexcept {
        if (state != LanState::Ok || !LanFresh(stamp,now)) return -1;
        int fallback = -1;
        for (std::size_t i = 0; i < count; ++i) {
            if (entries[i].id == id) return entries[i].loss;
            if (!entries[i].id) fallback = entries[i].loss;
        }
        return remoteCount == 1 ? fallback : -1;
    }
};
namespace lan_detail {
inline std::string_view Line(std::string_view& text) noexcept {
    const auto end = text.find('\n');
    auto line = text.substr(0,end);
    text = end == text.npos ? std::string_view{} : text.substr(end + 1);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return line;
}
inline bool Fields(std::string_view line, std::array<std::string_view,3>& fields) noexcept {
    for (auto& field : fields) {
        const auto start = line.find_first_not_of(' ');
        if (start == line.npos) return false;
        line.remove_prefix(start);
        const auto end = line.find(' ');
        field = line.substr(0,end);
        line = end == line.npos ? std::string_view{} : line.substr(end);
    }
    return line.find_first_not_of(' ') == line.npos;
}
inline bool Number(std::string_view text, std::uint64_t& value) noexcept {
    if (text.empty() || text.front() < '0' || text.front() > '9') return false;
    const auto r = std::from_chars(text.data(),text.data() + text.size(),value);
    return r.ec == std::errc{} && r.ptr == text.data() + text.size();
}
}
inline LanData ParseLanLink(std::string_view text, std::uint64_t now) noexcept {
    LanData result; result.state = LanState::Bad;
    std::array<std::string_view,3> f{};
    const auto header = lan_detail::Line(text);
    if (header.size() > 128 || !lan_detail::Fields(header,f) || f[0] != "EldenNR-LanLink" || f[1] != "1" ||
        !lan_detail::Number(f[2],result.stamp)) return result;
    if (!LanFresh(result.stamp,now)) { result.state = LanState::Stale; return result; }
    result.state = LanState::Ok;
    while (!text.empty() && result.count < result.entries.size()) {
        const auto line = lan_detail::Line(text);
        if (line.size() > 128 || !lan_detail::Fields(line,f)) continue;
        std::uint64_t id = 0, loss = 0, ping = 0;
        if (f[0] != "*" && (!lan_detail::Number(f[0],id) || !id)) continue;
        if (!lan_detail::Number(f[1],loss) || loss > 1000 ||
            (f[2] != "-1" && (!lan_detail::Number(f[2],ping) || ping > 2147483647))) continue;
        bool duplicate = false;
        for (std::size_t i = 0; i < result.count; ++i) if (result.entries[i].id == id) duplicate = true;
        if (!duplicate) result.entries[result.count++] = {id,static_cast<int>(loss)};
    }
    return result;
}

enum class BackendVerdict { Wait, Normal, Mismatch };
inline BackendVerdict CheckLanBackend(std::uint64_t elapsed, bool loaded, bool sameFile) noexcept {
    if (elapsed < 20000) return BackendVerdict::Wait;
    if (loaded) return sameFile ? BackendVerdict::Normal : BackendVerdict::Mismatch;
    return elapsed >= 60000 ? BackendVerdict::Mismatch : BackendVerdict::Wait;
}
inline const char* LanBackendNotice(bool exists) noexcept {
    return exists ?
        TK("局域网模拟器没加载上，多半被杀毒软件拦了。这局按普通 Steam 在跑，队友看不到你。\n"
        "请到杀毒软件隔离区还原 steamclient64.dll，把「黑夜君临」文件夹加进排除项，再重启游戏。") :
        TK("局域网模拟器 steamclient64.dll 不见了，多半被杀毒软件删了。这局按普通 Steam 在跑，队友看不到你。\n"
        "请到杀毒软件隔离区还原它，把「黑夜君临」文件夹加进排除项，再重启游戏。");   // shown via T()
}
}
