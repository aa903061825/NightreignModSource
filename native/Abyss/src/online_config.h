#pragma once
#include <windows.h>
#include <string>

namespace abyss_online {
inline std::wstring Ini() {
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&Ini), &module)) return {};
    wchar_t path[32768]{};
    const DWORD n = GetModuleFileNameW(module, path, 32768);
    if (!n || n >= 32768) return {};
    const auto cut = std::wstring(path).find_last_of(L"\\/");
    return cut == std::wstring::npos ? std::wstring{} : std::wstring(path, cut + 1) + L"abyss-online.ini";
}
inline bool Enabled(const std::wstring& ini, const wchar_t* section) {
    return !ini.empty() && GetPrivateProfileIntW(section, L"enabled", 0, ini.c_str()) == 1;
}
inline std::wstring HttpsUrl(const wchar_t* section) {
    const auto ini = Ini();
    if (!Enabled(ini, section)) return {};
    wchar_t value[2048]{};
    const auto n = GetPrivateProfileStringW(section, L"url", L"", value, 2048, ini.c_str());
    if (n <= 8 || n >= 2047 || wcsncmp(value, L"https://", 8) != 0) return {};
    std::wstring url(value, n);
    if (url.find_first_of(L" \r\n\t\"\\@") != std::wstring::npos || url[8] == L'/') return {};
    return url;
}
}
