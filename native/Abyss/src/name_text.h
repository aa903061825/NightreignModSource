//  改名 (天赋预设, 器皿): typed text into a UTF-8 name, and the name in an ini value (UTF-8 as hex, so any script
// survives an ANSI ini on any code page).
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

namespace nametext {

//  打字: a field that takes typed text this frame says so (Type
// does; a field typing by hand calls Want) and where its caret is (display pixels). The host reads it after the frame: the IME
// comes on over the game's window with its word list under the caret, and keys become letters when the game sends no WM_CHAR.
// Compose(): the IME's word being put together; the typing field shows it after its text (Shown).
struct Field { bool want = false; float x = -1, y = -1, h = 0; };
inline Field& Now() { static Field f; return f; }
inline void Want() { Now().want = true; }
inline void Caret(float x, float y, float h) { Field& f = Now(); f.x = x; f.y = y; f.h = h; }
inline std::wstring& Compose() { static std::wstring s; return s; }
inline Field TakeFrame() { Field f = Now(); Now() = Field{}; return f; }   // the host, after the frame
inline std::string Shown(const std::string& s) {
    const std::wstring& c = Compose();
    if (c.empty()) return s;
    std::string o = s;
    char b[8];
    for (wchar_t w : c) { const int n = WideCharToMultiByte(CP_UTF8, 0, &w, 1, b, sizeof b, nullptr, nullptr); if (n > 0) o.append(b, size_t(n)); }
    return o;
}

inline int Chars(const std::string& s) { int n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
inline void PopChar(std::string& s) { while (!s.empty()) { const char c = s.back(); s.pop_back(); if ((uint8_t(c) & 0xC0) != 0x80) break; } }
// the frame's typed characters (UiInput::text) onto s, up to maxChars characters
inline void Type(std::string& s, const std::wstring& typed, int maxChars) {
    Want();
    for (wchar_t c : typed) {
        if (c < 0x20 || c == 0x7f || (c >= 0xD800 && c <= 0xDFFF) || Chars(s) >= maxChars) continue;
        char b[8];
        const int n = WideCharToMultiByte(CP_UTF8, 0, &c, 1, b, sizeof b, nullptr, nullptr);
        if (n > 0) s.append(b, size_t(n));
    }
}
inline std::wstring ToHex(const std::string& s) {
    static const wchar_t* d = L"0123456789ABCDEF";
    std::wstring o;
    for (unsigned char c : s) { o += d[c >> 4]; o += d[c & 15]; }
    return o;
}
inline std::string FromHex(const wchar_t* h) {
    auto v = [](wchar_t c) { return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'A' && c <= L'F' ? c - L'A' + 10 : c >= L'a' && c <= L'f' ? c - L'a' + 10 : -1; };
    std::string o;
    for (; h && h[0] && h[1]; h += 2) {
        const int a = v(h[0]), b = v(h[1]);
        if (a < 0 || b < 0) return {};
        o += char(a * 16 + b);
    }
    return o;
}

}  // namespace nametext
