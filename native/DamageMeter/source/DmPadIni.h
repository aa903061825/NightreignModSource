// F7「手柄」页的文件读写（游戏里用；界面和测试只用 DmPadConfig.h）
#pragma once
#include <windows.h>
#include "DmPadConfig.h"

namespace dm::pad {
// 表情轮盘自己从 DLL 所在目录读 EmoteWheel.ini；没加载就返回空（不猜目录：没加载时改了也不生效）
inline std::wstring IniPath() {
    const HMODULE wheel = GetModuleHandleW(L"NightreignEmoteWheel.dll");
    if (!wheel) return {};
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(wheel, path, MAX_PATH);
    if (!n || n == MAX_PATH) return {};
    wchar_t* slash = wcsrchr(path, L'\\'); if (!slash) return {};
    slash[1] = 0;
    return std::wstring(path) + L"EmoteWheel.ini";
}
inline bool ReadFileText(const std::wstring& path, std::string& text) {
    text.clear();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{}; bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1 << 20);
    if (ok) { text.resize(std::size_t(size.QuadPart)); DWORD read = 0; ok = ReadFile(f, text.data(), DWORD(text.size()), &read, nullptr) && read == text.size(); }
    CloseHandle(f);
    return ok;
}
// F7 打开时读：没加载表情轮盘 available = 0；文件没有（第一次）就按默认
inline TriggerConfig Read() {
    const std::wstring path = IniPath();
    if (path.empty()) return {};
    std::string text;
    (void)ReadFileText(path, text);
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) text.erase(0, 3);
    return Parse(text);
}
// 写临时文件再换过去（表情轮盘读到的要么是旧的要么是新的）；原来有 UTF-8 BOM 就留着
inline bool Write(const TriggerConfig& c) {
    const std::wstring path = IniPath();
    if (path.empty()) return false;
    std::string text;
    (void)ReadFileText(path, text);
    std::string bom;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) { bom = text.substr(0, 3); text.erase(0, 3); }
    const std::string out = bom + Apply(text, c);
    if (out == bom + text) return true;
    const std::wstring temp = path + L".dm.tmp";
    HANDLE f = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0; const bool ok = WriteFile(f, out.data(), DWORD(out.size()), &written, nullptr) && written == out.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}
}
