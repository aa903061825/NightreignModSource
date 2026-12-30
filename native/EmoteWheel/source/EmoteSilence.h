#pragma once
// DLL (LobbyService.GameMute.cs): the unix second it ends. Until then my lines, quick phrases and stickers are not sent;
// gestures still play. No file = not muted.
#include <Windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ew::silence {
inline std::atomic<std::int64_t> until{0};
inline std::int64_t Now() noexcept {
    FILETIME t{}; GetSystemTimeAsFileTime(&t);
    return static_cast<std::int64_t>(((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime) / 10000000ULL) - 11644473600LL;
}
inline bool Active() noexcept { return until.load() > Now(); }
// The worker calls this once a second. A file being written right now (locked or still empty) keeps what we knew.
inline void Read(const wchar_t* path) noexcept {
    const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) until = 0;
        return;
    }
    char text[24]{}; DWORD size = 0;
    const bool read = ReadFile(file, text, sizeof(text) - 1, &size, nullptr) && size;
    CloseHandle(file);
    if (read) until = std::strtoll(text, nullptr, 10);
}
// When it ends, local time: " 08:00".
inline std::string When() {
    const std::uint64_t at = static_cast<std::uint64_t>(until.load() + 11644473600LL) * 10000000ULL;
    FILETIME t{static_cast<DWORD>(at), static_cast<DWORD>(at >> 32)}; SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&t, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};
    char text[24]; std::snprintf(text, sizeof(text), "%02u-%02u %02u:%02u", local.wMonth, local.wDay, local.wHour, local.wMinute);
    return text;
}
}
