// 仅网络工作线程调用；渲染线程只接收判定结果。
#pragma once
#include <windows.h>
#include "DmLanLink.h"

namespace dm::link {
inline std::uint64_t UnixMs() noexcept {
    FILETIME ft{}; GetSystemTimeAsFileTime(&ft);
    const auto ticks = (std::uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return ticks / 10000 - 11644473600000ULL;
}
inline LanData ReadLanFile(const wchar_t* path, std::uint64_t now) noexcept {
    LanData result;
    if (!path[0]) return result;
    const HANDLE file = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return result;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file,&size)) { CloseHandle(file); return result; }
    if (size.QuadPart > 4096) { CloseHandle(file); result.state = LanState::Bad; return result; }
    char bytes[4096]; DWORD read = 0;
    const bool ok = ReadFile(file,bytes,sizeof(bytes),&read,nullptr) != FALSE;
    CloseHandle(file);
    if (!ok || read != static_cast<DWORD>(size.QuadPart)) return result;
    return ParseLanLink(std::string_view(bytes,read),now);
}
inline bool SameLanFile(const wchar_t* a, const wchar_t* b) noexcept {
    wchar_t fullA[1024]{}, fullB[1024]{};   // 更长的路径直接比文件身份
    const DWORD nA = GetFullPathNameW(a,1024,fullA,nullptr), nB = GetFullPathNameW(b,1024,fullB,nullptr);
    if (nA && nA < 1024 && nB && nB < 1024 && _wcsicmp(fullA,fullB) == 0) return true;
    const HANDLE ha = CreateFileW(a,FILE_READ_ATTRIBUTES,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    const HANDLE hb = CreateFileW(b,FILE_READ_ATTRIBUTES,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    BY_HANDLE_FILE_INFORMATION ia{}, ib{};
    const bool same = ha != INVALID_HANDLE_VALUE && hb != INVALID_HANDLE_VALUE &&
        GetFileInformationByHandle(ha,&ia) && GetFileInformationByHandle(hb,&ib) &&
        ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber && ia.nFileIndexHigh == ib.nFileIndexHigh && ia.nFileIndexLow == ib.nFileIndexLow;
    if (ha != INVALID_HANDLE_VALUE) CloseHandle(ha);
    if (hb != INVALID_HANDLE_VALUE) CloseHandle(hb);
    return same;
}
inline bool LanFileExists(const wchar_t* path) noexcept {
    const DWORD attributes = GetFileAttributesW(path);
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}
}
