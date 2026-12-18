#pragma once
// 屏蔽队友: teammates whose chat lines and/or emote
// bubbles this PC no longer shows. Local only: the sender still gets the chat ACK and is never told. Muting
// emotes also stops fetching that person's stickers; their native gesture is the game's own sync and still plays.
//
// File 屏蔽名单.txt next to the DLL (UTF-8, written by the settings panel, may be edited by hand), one person a line:
//   76561198000000000 发言,表情 名字
// first the Steam ID, then what is hidden (发言 = chat lines, 表情 = stickers and gesture bubbles), then the name
// last seen (display only). # starts a comment. Only individual Steam IDs are kept, so the preview's simulated
// teammates never reach the file.
#include "EmoteConfig.h"
#include <cstdint>
#include <string>
#include <vector>

namespace ew::mute {
constexpr std::uint8_t Chat = 1, Emote = 2;
constexpr const wchar_t* FileName = L"屏蔽名单.txt"; // i18n-ignore: file name
constexpr std::size_t MaximumEntries = 200;
struct Entry { std::uint64_t id = 0; std::uint8_t flags = 0; std::string name; };

// An individual Steam account (universe public, type individual, instance desktop).
inline bool SteamPerson(std::uint64_t id) noexcept { return (id >> 32) == 0x01100001ULL && (id & 0xFFFFFFFFULL) != 0; }

inline std::vector<Entry> Parse(const std::string& text) { // i18n-ignore-begin: file grammar
    std::vector<Entry> out;
    std::size_t at = 0;
    while (at < text.size() && out.size() < MaximumEntries) {
        std::size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size();
        std::string line = config::Trim(text.substr(at, end - at)); at = end + 1;
        if (line.empty() || line[0] == '#') continue;
        const std::size_t a = line.find_first_of(" \t");
        Entry e;
        const std::string idText = line.substr(0, a);
        if (idText.empty() || idText.size() > 20 || idText.find_first_not_of("0123456789") != std::string::npos) continue;
        e.id = std::strtoull(idText.c_str(), nullptr, 10);
        if (!SteamPerson(e.id)) continue;
        std::string rest = a == std::string::npos ? std::string() : config::Trim(line.substr(a));
        const std::size_t b = rest.find_first_of(" \t");
        const std::string what = rest.substr(0, b);
        if (what.find("发言") != std::string::npos || what.find("chat") != std::string::npos) e.flags |= Chat;
        if (what.find("表情") != std::string::npos || what.find("emote") != std::string::npos) e.flags |= Emote;
        if (!e.flags) continue;
        e.name = b == std::string::npos ? std::string() : config::Trim(rest.substr(b)).substr(0, 95);
        bool merged = false;
        for (auto& old : out) if (old.id == e.id) { old.flags |= e.flags; if (!e.name.empty()) old.name = e.name; merged = true; }
        if (!merged) out.push_back(std::move(e));
    }
    return out;
}
inline std::string Format(const std::vector<Entry>& list) {
    std::string t =
        "# 屏蔽队友（由表情轮盘设置的「屏蔽队友」页保存，也可以手动编辑；删掉一行即解除）\r\n"
        "# 每行：Steam ID  屏蔽什么（发言、表情，用逗号隔开）  名字（只作备注）\r\n"
        "# 只在这台电脑上生效，对方不会知道。\r\n";
    for (const auto& e : list) {
        if (!SteamPerson(e.id) || !e.flags) continue;
        std::string name;
        for (char c : e.name) name += (c == '\r' || c == '\n' || c == '\t') ? ' ' : c;
        t += std::to_string(e.id) + " " + ((e.flags & Chat) && (e.flags & Emote) ? "发言,表情" : (e.flags & Chat) ? "发言" : "表情");
        if (!name.empty()) t += " " + name;
        t += "\r\n";
    }
    return t;
} // i18n-ignore-end
inline bool Load(const std::wstring& path, std::vector<Entry>& out) {
    std::string text; out.clear();
    if (!config::ReadText(path, text)) return false;
    out = Parse(text);
    return true;
}
inline bool Save(const std::wstring& path, const std::vector<Entry>& list) { return config::WriteText(path, Format(list)); }

// The list in force for this process: the render thread replaces it, the network worker and the
// overlay ask per line or event.
struct Store {
    SRWLOCK lock = SRWLOCK_INIT; std::vector<Entry> list; std::atomic<std::uint64_t> version{0};
};
inline Store& Current() { static Store store; return store; }
inline std::uint8_t Flags(std::uint64_t id) noexcept {
    if (!id) return 0;
    Store& s = Current(); std::uint8_t flags = 0;
    AcquireSRWLockShared(&s.lock);
    for (const auto& e : s.list) if (e.id == id) { flags = e.flags; break; }
    ReleaseSRWLockShared(&s.lock);
    return flags;
}
inline bool Hides(std::uint64_t id, std::uint8_t what) noexcept { return (Flags(id) & what) != 0; }
inline void Replace(std::vector<Entry> list) {
    Store& s = Current();
    AcquireSRWLockExclusive(&s.lock); s.list.swap(list); ReleaseSRWLockExclusive(&s.lock);
    s.version.fetch_add(1, std::memory_order_acq_rel);
}
inline std::vector<Entry> Snapshot() {
    Store& s = Current();
    AcquireSRWLockShared(&s.lock); std::vector<Entry> copy = s.list; ReleaseSRWLockShared(&s.lock);
    return copy;
}
// Sets what is hidden for one person (0 removes them); keeps the newest name. Returns the new list.
inline std::vector<Entry> With(std::vector<Entry> list, std::uint64_t id, std::uint8_t flags, const std::string& name) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Entry& e) { return e.id == id; });
    if (!flags) { if (it != list.end()) list.erase(it); return list; }
    if (it == list.end()) { if (list.size() >= MaximumEntries) list.erase(list.begin()); list.push_back({id, flags, name}); }
    else { it->flags = flags; if (!name.empty()) it->name = name; }
    return list;
}
}
