// LAN on real Steam (the launcher sets ELDENNR_STEAM_LAN=1): teammates need not be Steam friends, so neither the friends
// list nor rich presence reaches them. The launcher knows who is in the room and already asks each teammate's launcher
// for its game's state over the room's own network; the invitations ride along. Two small files in this run's folder:
//   lan-say.txt   this game writes    "EldenNR-LanSay 1\n<invite>\n<reply>\n"
//   lan-room.txt  the launcher writes "EldenNR-LanRoom 1 <unix ms>\n", then "<steam64>\t<invite>\t<reply>\n" per teammate
// The records are abyss_lan.h's own, so everything above this file works as it does on the emulator. Worker thread only.
#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "abyss_coop_v6.h"
#include "abyss_lan.h"

namespace abyss_lan_board {
using Id = std::uint64_t;
inline constexpr char SayMagic[] = "EldenNR-LanSay 1", RoomMagic[] = "EldenNR-LanRoom 1 ";
inline constexpr wchar_t SayName[] = L"\\lan-say.txt", SayTemp[] = L"\\lan-say.tmp", RoomName[] = L"\\lan-room.txt";
inline constexpr std::uint64_t kStaleMs = 15000;   // the launcher writes every 2 s or so; older = it is closed
inline constexpr std::size_t kMaxFile = 8192;
inline constexpr std::size_t kMaxRows = 16;

struct Row { Id id{}; std::string invite, reply; };
enum class Read : std::uint8_t { None, Ok, Missing, Stale, Bad };
inline const char* Name(Read r) { return r == Read::Ok ? "ok" : r == Read::Missing ? "missing" : r == Read::Stale ? "stale" : r == Read::Bad ? "bad" : "none"; }

inline std::uint64_t UnixMs() {
    FILETIME ft{}; GetSystemTimeAsFileTime(&ft);
    return ((std::uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) - 116444736000000000ull) / 10000;
}
inline Read ParseRoom(const std::string& text, std::uint64_t now, std::vector<Row>& out) {
    out.clear();
    const std::size_t magic = sizeof RoomMagic - 1;
    if (text.compare(0, magic, RoomMagic) != 0 || text.back() != '\n') return Read::Bad;
    auto lines = abyss_lan::Split(text, '\n'); lines.pop_back();
    std::uint64_t at{};
    if (!abyss_lan::U64(lines[0].substr(magic), at) || lines.size() > kMaxRows + 1) return Read::Bad;
    if ((now > at ? now - at : at - now) > kStaleMs) return Read::Stale;
    std::vector<Row> rows;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto f = abyss_lan::Split(lines[i], '\t'); Id id{};
        if (f.size() != 3 || !abyss_lan::U64(f[0], id) || !id) return Read::Bad;
        rows.push_back({id, std::move(f[1]), std::move(f[2])});
    }
    out = std::move(rows); return Read::Ok;
}

struct Board {
    std::wstring root; std::vector<Row> rows;
    std::string invite, reply; bool unsaid = true;   // the first step writes an empty file: "this game can be invited"
    Read last = Read::None; unsigned logged{}; abyss_coop::LogFn log{};

    static bool Load(const std::wstring& path, std::string& out) {
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        out.resize(kMaxFile + 1); DWORD n{};
        const bool ok = ReadFile(h, out.data(), DWORD(out.size()), &n, nullptr) != 0;
        CloseHandle(h); out.resize(ok ? n : 0); return ok;
    }
    void Listen(std::uint64_t now) {
        std::string text;
        const Read r = !Load(root + RoomName, text) ? Read::Missing : text.empty() || text.size() > kMaxFile ? Read::Bad : ParseRoom(text, now, rows);
        if (r != Read::Ok) rows.clear();
        if (r != last && log && logged < 24) { ++logged; log("ABYSS_LAN_BOARD|room=%s|rows=%zu", Name(r), rows.size()); }
        last = r;
    }
    bool Speak() {   // replaced whole, so the launcher never reads half a record
        const std::string text = std::string(SayMagic) + "\n" + invite + "\n" + reply + "\n";
        const std::wstring temp = root + SayTemp;
        const HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        DWORD n{}; const bool ok = WriteFile(h, text.data(), DWORD(text.size()), &n, nullptr) && n == text.size();
        CloseHandle(h);
        unsaid = !(ok && MoveFileExW(temp.c_str(), (root + SayName).c_str(), MOVEFILE_REPLACE_EXISTING));
        return !unsaid;   // a refused write goes out again on the next step
    }
};
inline Board board;
inline Board* here = &board;   // tests put two ends in one process

// Net::Steam's calls. The friend count is asked once a step, first: that is when both files move.
inline int __cdecl Count(void*, int) { if (here->unsaid) here->Speak(); here->Listen(UnixMs()); return int(here->rows.size()); }
inline Id __cdecl At(void*, int i, int) { return i >= 0 && i < int(here->rows.size()) ? here->rows[i].id : 0; }
inline const char* __cdecl Presence(void*, Id id, const char* key) {
    for (const auto& r : here->rows) if (r.id == id) return std::strcmp(key, abyss_lan::InviteKey) == 0 ? r.invite.c_str() : r.reply.c_str();
    return "";
}
inline bool __cdecl SetPresence(void*, const char* key, const char* value) {
    std::string& mine = std::strcmp(key, abyss_lan::InviteKey) == 0 ? here->invite : here->reply;
    if (mine == value && !here->unsaid) return true;
    mine = value; return here->Speak();
}

inline std::wstring Env(const wchar_t* name) {
    wchar_t v[1024]{}; const DWORD n = GetEnvironmentVariableW(name, v, 1024);
    return n && n < 1024 ? std::wstring(v, n) : std::wstring();
}
inline bool Launched() {
    return Env(L"ELDENNR_STEAM_LAN") == L"1" && _wcsicmp(Env(L"ELDENNR_LAN_MODE").c_str(), L"steam") == 0 && !Env(L"ELDENNR_LAN_RUN_ROOT").empty();
}
}  // namespace abyss_lan_board
