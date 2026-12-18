// Shared UI languages for EldenNR's own in-game UI (header only, compiled into each owner DLL).
//
// Language: ELDENNR_UI_LANGUAGE if set, else the launcher's Data/language.txt found by walking up from this module's
// folder, the launcher's ASCII junction resolved first (a folder with the launcher's settings-v1.json but no language.txt =
// existing install = zh), else the Windows
// UI language. Values and the Windows rule are the launcher's (L.cs Normalize / DetectSystemLanguage): zh, zh-TW, en, ja.
// Resolved once per module.
//
// Text: the Chinese source string is the key, as in the launcher. Each owner keeps <name>.en.json (and optionally
// <name>.zh-TW.json, <name>.ja.json) and generates <name>I18n.generated.h (native_i18n.py gen), then wraps display
// strings: T("中文") returns the row for the UI language. A missing row falls back: zh-TW -> Chinese, ja -> English ->
// Chinese, en -> Chinese. printf-style keys keep the same % specifiers in order. Never pass protocol, save or
// file-grammar values through T(); translate at the display boundary only.
#pragma once
#include <windows.h>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

namespace nri {

enum class Lang : int { Zh = 0, En = 1, ZhTw = 2, Ja = 3 };

// Two-field rows ({zh, en}) from older generated headers still compile.
struct Entry { const char* zh; const char* en; const char* tw = nullptr; const char* ja = nullptr; };

namespace detail {
inline void ModuleAnchor() {}

inline bool Same(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

inline int ParseLanguage(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || static_cast<unsigned char>(text.front()) == 0xEF ||
                             static_cast<unsigned char>(text.front()) == 0xBB || static_cast<unsigned char>(text.front()) == 0xBF)) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) text.remove_suffix(1);
    for (const char* v : {"zh", "zh-cn", "zh-hans", "schinese"}) if (Same(text, v)) return static_cast<int>(Lang::Zh);
    for (const char* v : {"zh-tw", "zh-hant", "tw", "tchinese"}) if (Same(text, v)) return static_cast<int>(Lang::ZhTw);
    for (const char* v : {"en", "en-us", "english"}) if (Same(text, v)) return static_cast<int>(Lang::En);
    for (const char* v : {"ja", "ja-jp", "jp", "japanese"}) if (Same(text, v)) return static_cast<int>(Lang::Ja);
    return -1;
}

inline int ReadLanguageFile(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return -1;
    char buffer[32]{};
    DWORD read = 0;
    const BOOL ok = ReadFile(file, buffer, sizeof(buffer) - 1, &read, nullptr);
    CloseHandle(file);
    return ok ? ParseLanguage(std::string_view(buffer, read)) : -1;
}

inline Lang SystemLanguage() {
    const LANGID ui = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(ui) == LANG_JAPANESE) return Lang::Ja;
    if (PRIMARYLANGID(ui) != LANG_CHINESE) return Lang::En;
    const WORD sub = SUBLANGID(ui);
    return sub == SUBLANG_CHINESE_TRADITIONAL || sub == SUBLANG_CHINESE_HONGKONG || sub == SUBLANG_CHINESE_MACAU ? Lang::ZhTw : Lang::Zh;
}

// The launcher's choice for the install holding this file: Data/language.txt, or zh for an existing install without one; -1 if
// no install is found above it. Data/Runtime/Native/<Owner>/x.dll -> Data is 3 levels up; test copies may sit deeper.
inline int InstallLanguage(std::wstring path) {
    for (int depth = 0; depth < 8 && !path.empty(); ++depth) {
        const size_t slash = path.find_last_of(L"\\/");
        if (slash == std::wstring::npos) break;
        path.resize(slash);
        const int parsed = ReadLanguageFile(path + L"\\language.txt");
        if (parsed >= 0) return parsed;
        // Same rule as the launcher (L.cs): an existing install without language.txt stays Chinese.
        if (GetFileAttributesW((path + L"\\settings-v1.json").c_str()) != INVALID_FILE_ATTRIBUTES) return static_cast<int>(Lang::Zh);
    }
    return -1;
}

// The file's path with junctions and links resolved (\\?\ and \\?\UNC\ stripped); empty if it cannot be opened.
inline std::wstring FinalPath(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    std::wstring out(32768, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(file, out.data(), static_cast<DWORD>(out.size()), FILE_NAME_NORMALIZED);
    CloseHandle(file);
    if (length == 0 || length >= out.size()) return {};
    out.resize(length);
    if (out.rfind(L"\\\\?\\UNC\\", 0) == 0) return L"\\\\" + out.substr(8);
    if (out.rfind(L"\\\\?\\", 0) == 0) return out.substr(4);
    return out;
}

inline Lang ResolveLanguage() {
    wchar_t env[16]{};
    const DWORD envLength = GetEnvironmentVariableW(L"ELDENNR_UI_LANGUAGE", env, 16);
    if (envLength > 0 && envLength < 16) {
        char narrow[16]{};
        for (DWORD i = 0; i < envLength; ++i) narrow[i] = static_cast<char>(env[i] < 128 ? env[i] : '?');
        const int parsed = ParseLanguage(narrow);
        if (parsed >= 0) return static_cast<Lang>(parsed);
    }
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&ModuleAnchor), &self)) {
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(self, path.data(), static_cast<DWORD>(path.size()));
        if (length > 0 && length < path.size()) {
            path.resize(length);
            // A code page that cannot spell the install path makes the launcher load the DLL through an ASCII junction
            // (%LOCALAPPDATA%\EldenNR\NativePaths\<id>\x.dll, SeamlessPathCompatibility.cs). Walking up from there never
            // reaches the install, so the module showed the Windows language over a Chinese game (FB-ed8669dc).
            // The junction's target goes first.
            const int real = InstallLanguage(FinalPath(path));
            if (real >= 0) return static_cast<Lang>(real);
            const int seen = InstallLanguage(path);
            if (seen >= 0) return static_cast<Lang>(seen);
        }
    }
    return SystemLanguage();
}
}  // namespace detail

// This module's UI language. Cached; safe from any thread.
inline Lang Language() {
    static const Lang language = detail::ResolveLanguage();
    return language;
}

// True when this module's UI is English (layout choices made for English text).
inline bool English() { return Language() == Lang::En; }

// True when text not in a Chinese script is preferred: English, and Japanese (whose missing rows fall back to English).
inline bool Latin() { return Language() == Lang::En || Language() == Lang::Ja; }

// The row for a Chinese key, or nullptr.
template <size_t N>
inline const Entry* Find(const char* zh, const Entry (&table)[N]) {
    if (zh == nullptr) return nullptr;
    static const std::unordered_map<std::string_view, const Entry*> map = [&] {
        std::unordered_map<std::string_view, const Entry*> m;
        m.reserve(N);
        for (const Entry& e : table) if (e.zh != nullptr) m.emplace(e.zh, &e);
        return m;
    }();
    const auto it = map.find(zh);
    return it == map.end() ? nullptr : it->second;
}

// English row for a Chinese key regardless of the UI language, or nullptr.
template <size_t N>
inline const char* EnglishOf(const char* zh, const Entry (&table)[N]) {
    const Entry* e = Find(zh, table);
    return e != nullptr ? e->en : nullptr;
}

// The text of a row in the UI language, with the fallbacks above.
inline const char* Pick(const Entry& e) {
    switch (Language()) {
        case Lang::En: return e.en != nullptr ? e.en : e.zh;
        case Lang::ZhTw: return e.tw != nullptr ? e.tw : e.zh;
        case Lang::Ja: return e.ja != nullptr ? e.ja : e.en != nullptr ? e.en : e.zh;
        default: return e.zh;
    }
}

template <size_t N>
inline const char* Lookup(const char* zh, const Entry (&table)[N]) {
    if (zh == nullptr || Language() == Lang::Zh) return zh;
    const Entry* e = Find(zh, table);
    return e != nullptr ? Pick(*e) : zh;
}

template <size_t N>
inline const char* Lookup(const std::string& zh, const Entry (&table)[N]) { return Lookup(zh.c_str(), table); }

// Wide-string variant for Win32 dialogs and file filters (UTF-16 in, UTF-16 out).
template <size_t N>
inline std::wstring LookupWide(const wchar_t* zh, const Entry (&table)[N]) {
    if (zh == nullptr) return {};
    if (Language() == Lang::Zh) return zh;
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, zh, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return zh;
    std::string utf8(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, zh, -1, utf8.data(), bytes, nullptr, nullptr);
    utf8.resize(static_cast<size_t>(bytes - 1));
    const char* found = Lookup(utf8.c_str(), table);
    if (found == utf8.c_str()) return zh;
    const int chars = MultiByteToWideChar(CP_UTF8, 0, found, -1, nullptr, 0);
    if (chars <= 0) return zh;
    std::wstring out(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, found, -1, out.data(), chars);
    out.resize(static_cast<size_t>(chars - 1));
    return out;
}

}  // namespace nri
