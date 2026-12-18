// F7「按键」页的文件读写（游戏里用；界面和测试只用 DmHotkeys.h）。
// 各 MOD 从自己 DLL 所在目录读 ini：衣柜 WardrobePanel.ini（UTF-16）、表情轮盘 EmoteWheel.ini、永夜 EldenNR-Abyss.ini。
// 没加载的 MOD 不猜目录（改了也不生效），那几行写不可用。
#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include "DmHotkeys.h"

namespace dm::hotkeys {
inline constexpr const wchar_t* kModule[kOwners] = {L"WardrobePanel.dll", L"NightreignEmoteWheel.dll", L"EldenNR-Abyss.dll"};
inline constexpr const wchar_t* kIni[kOwners] = {L"WardrobePanel.ini", L"EmoteWheel.ini", L"EldenNR-Abyss.ini"};

inline std::wstring IniPath(int owner) {
    const HMODULE module = GetModuleHandleW(kModule[owner]);
    if (!module) return {};
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (!n || n == MAX_PATH) return {};
    wchar_t* slash = wcsrchr(path, L'\\'); if (!slash) return {};
    slash[1] = 0;
    return std::wstring(path) + kIni[owner];
}
// 读成 UTF-8 文本；enc 记下原来的编码，写回时照原样：0 无 BOM，1 UTF-8 BOM，2 UTF-16LE BOM（读不到时 enc 不动）
inline bool ReadText(const std::wstring& path, std::string& text, int& enc) {
    text.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{}; std::string raw;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1 << 20);
    if (ok) { raw.resize(std::size_t(size.QuadPart)); DWORD read = 0; ok = ReadFile(f, raw.data(), DWORD(raw.size()), &read, nullptr) && read == raw.size(); }
    CloseHandle(f);
    if (!ok) return false;
    if (raw.size() >= 2 && (unsigned char)raw[0] == 0xFF && (unsigned char)raw[1] == 0xFE) {
        enc = 2;
        const wchar_t* w = reinterpret_cast<const wchar_t*>(raw.data() + 2);
        const int wn = int((raw.size() - 2) / 2);
        const int n = WideCharToMultiByte(CP_UTF8, 0, w, wn, nullptr, 0, nullptr, nullptr);
        text.resize(std::size_t(std::max(0, n)));
        if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, wn, text.data(), n, nullptr, nullptr);
        return true;
    }
    enc = 0;
    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB && (unsigned char)raw[2] == 0xBF) { enc = 1; raw.erase(0, 3); }
    text = std::move(raw);
    return true;
}
// 写临时文件再换过去（对方读到的要么是旧的要么是新的）
inline bool WriteText(const std::wstring& path, const std::string& text, int enc) {
    std::string out;
    if (enc == 2) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
        std::wstring w(std::size_t(std::max(0, n)), L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), w.data(), n);
        out = "\xFF\xFE";
        out.append(reinterpret_cast<const char*>(w.data()), w.size() * sizeof(wchar_t));
    } else out = (enc == 1 ? "\xEF\xBB\xBF" : "") + text;
    const std::wstring temp = path + L".dm.tmp";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0; const bool ok = WriteFile(f, out.data(), DWORD(out.size()), &written, nullptr) && written == out.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}
// 三个 ini 的修改时间，变了就重读（别处改了键：遗物→设置、表情轮盘设置）
inline unsigned long long Stamp() {
    unsigned long long h = 0;
    for (int o = 0; o < kOwners; ++o) {
        const std::wstring path = IniPath(o);
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (!path.empty() && GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a))
            h = h * 1000003ULL ^ (static_cast<unsigned long long>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ a.nFileSizeLow;
        else h = h * 1000003ULL ^ (path.empty() ? 1 : 2);
    }
    return h;
}
inline State Load() {
    State s;
    for (int o = 0; o < kOwners; ++o) {
        const std::wstring path = IniPath(o);
        s.owner[o] = !path.empty();
        std::string text; int enc = 0;
        if (!path.empty()) (void)ReadText(path, text, enc);   // 没有文件：照各 MOD 的默认
        if (o == Wardrobe) ReadWardrobe(text, s); else if (o == Emote) ReadEmote(text, s); else ReadAbyss(text, s);
    }
    return s;
}
// 写一行；bind 所在 MOD 没加载就不写
inline bool Save(int bind, int vk) {
    const std::wstring path = IniPath(kDefs[bind].owner);
    if (path.empty()) return false;
    std::string text; int enc = kDefs[bind].owner == Wardrobe ? 2 : 0;
    (void)ReadText(path, text, enc);
    const std::string out = Write(text, bind, vk);
    return out == text || WriteText(path, out, enc);
}
}
