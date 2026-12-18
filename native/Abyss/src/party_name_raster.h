// Player names are user text in any script. The UI font is a subset of our own literals, so a name is
// drawn once by Windows (system CJK font + font linking) into a white-on-clear strip that the UI tints.
#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include <vector>
namespace party_raster {
struct Image { int w = 0, h = 0, em = 0; std::vector<unsigned char> rgba; };
inline std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
// `em` = font size in pixels; the strip is the font's full cell height. Coverage goes to alpha.
// 记录: `face` = a font loaded with LoadPrivate (the game's item names in our serif face); a text it lacks a
// glyph for falls back to the system face whole.
inline bool LoadPrivate(const std::wstring& path) { return AddFontResourceExW(path.c_str(), FR_PRIVATE, nullptr) > 0; }
inline bool Render(const std::string& utf8, int em, bool bold, Image& out, int maxW = 1024, const wchar_t* face = nullptr) {
    const std::wstring text = Wide(utf8);
    if (text.empty() || em < 8 || em > 128) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    auto make = [&](const wchar_t* f) {
        return CreateFontW(-em, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, f);
    };
    HFONT font = make(face ? face : L"Microsoft YaHei UI");
    HGDIOBJ oldFont = SelectObject(dc, font);
    if (face) {
        std::vector<WORD> idx(text.size());
        if (GetGlyphIndicesW(dc, text.c_str(), int(text.size()), idx.data(), GGI_MARK_NONEXISTING_GLYPHS) == GDI_ERROR ||
            std::find(idx.begin(), idx.end(), WORD(0xFFFF)) != idx.end()) {
            SelectObject(dc, oldFont); DeleteObject(font);
            font = make(L"Microsoft YaHei UI"); oldFont = SelectObject(dc, font);
        }
    }
    SIZE size{}; TEXTMETRICW tm{};
    GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &size); GetTextMetricsW(dc, &tm);
    const int w = std::clamp(int(size.cx) + 4, 1, maxW), h = std::max(1, int(tm.tmHeight));
    BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        std::fill_n(static_cast<unsigned char*>(bits), size_t(w) * h * 4, 0);
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
        TextOutW(dc, 2, 0, text.c_str(), int(text.size()));
        GdiFlush();
        out.w = w; out.h = h; out.em = em; out.rgba.assign(size_t(w) * h * 4, 255);
        const unsigned char* p = static_cast<const unsigned char*>(bits);
        for (size_t i = 0; i < size_t(w) * h; ++i) out.rgba[i * 4 + 3] = std::max({p[i * 4], p[i * 4 + 1], p[i * 4 + 2]});
        SelectObject(dc, oldBmp); ok = true;
    }
    if (bmp) DeleteObject(bmp);
    SelectObject(dc, oldFont); DeleteObject(font); DeleteDC(dc);
    return ok;
}
}  // namespace party_raster
