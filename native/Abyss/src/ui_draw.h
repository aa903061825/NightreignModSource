// 永夜 screens' shared drawing helpers: the 1920x1080 virtual canvas, sprite slicing and
// CJK text, in the same look as abyss_ui.cpp (which keeps its own copy for now).
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_internal.h"
#include "gfx_dx12.h"
#include "ui_text_scale.h"
#include "name_text.h"
#include "abyss_i18n.h"

namespace uidraw {

constexpr float kW = 1920, kH = 1080;

// palette (Nightreign menus: bone-white text, pale gold labels, cold blue accents)
constexpr ImU32 C_TEXT = IM_COL32(228, 222, 206, 255);
constexpr ImU32 C_DIM = IM_COL32(150, 146, 136, 255);
constexpr ImU32 C_GOLD = IM_COL32(204, 182, 128, 255);
constexpr ImU32 C_BLUE = IM_COL32(150, 186, 240, 255);
constexpr ImU32 C_COST = IM_COL32(214, 128, 112, 255);
constexpr ImU32 C_ABYSS = IM_COL32(176, 142, 255, 255);
constexpr ImU32 C_BOOST = IM_COL32(130, 228, 206, 255);

inline ImU32 Alpha(ImU32 c, float a) {
    a = std::clamp(a, 0.f, 1.f);
    return (c & 0x00FFFFFF) | ((ImU32)(((c >> 24) & 0xFF) * a) << 24);
}
inline ImU32 Tint(int r, int g, int b, float a) { return IM_COL32(r, g, b, (int)(std::clamp(a, 0.f, 1.f) * 255)); }
inline float Ease(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }
inline float Clamp01(float t) { return std::clamp(t, 0.f, 1.f); }

struct Rgb { float r, g, b; };
inline Rgb Mix(Rgb a, Rgb b, float t) { t = Clamp01(t); return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
inline ImU32 Col(Rgb c, float a) { return IM_COL32(int(c.r), int(c.g), int(c.b), int(Clamp01(a) * 255)); }
// enemy bars: indigo -> violet -> orchid
inline Rgb EnemyAt(float t) {
    constexpr Rgb e0{94, 86, 208}, e1{160, 120, 246}, e2{234, 140, 208};
    return t < .5f ? Mix(e0, e1, t * 2) : Mix(e1, e2, (t - .5f) * 2);
}
// 深渊's level colour: 永夜's indigo -> violet -> orchid up to 深渊 10, then to red by 16
inline Rgb AbyssLevelRgb(int level) {
    constexpr Rgb e0{94, 86, 208}, e1{160, 120, 246}, e2{234, 140, 208};
    const float t = std::min(1.f, level / 10.f);
    const Rgb e = t < .5f ? Mix(e0, e1, t * 2) : Mix(e1, e2, (t - .5f) * 2);
    return Mix(e, {236, 78, 72}, std::clamp((level - 10) / 6.f, 0.f, 1.f));
}

struct Ctx {
    ImDrawList* dl = nullptr;
    const SpriteBank* sp = nullptr;
    ImVec2 off{0, 0};
    float s = 1;
    ImVec2 P(float x, float y) const { return {off.x + x * s, off.y + y * s}; }
};
inline Ctx g;

inline void Begin(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen) {
    g.dl = dl; g.sp = sp;
    g.s = std::min(screen.x / kW, screen.y / kH);
    g.off = {(screen.x - kW * g.s) * .5f, (screen.y - kH * g.s) * .5f};
}
inline ImVec2 ToVirtual(ImVec2 m) { return m.x < 0 ? m : ImVec2{(m.x - g.off.x) / g.s, (m.y - g.off.y) / g.s}; }
//  a typing field's caret (canvas x, top y, height): where the IME's word list opens
inline void CaretAt(float x, float y, float h) { const ImVec2 p = g.P(x, y); nametext::Caret(p.x, p.y, h * g.s); }

inline void Img(const char* name, float x, float y, float w, float h, ImU32 col, ImVec2 uv0 = {0, 0}, ImVec2 uv1 = {1, 1}) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    g.dl->AddImage(t.tex, g.P(x, y), g.P(x + w, y + h), uv0, uv1, col);
}
// Horizontal 3-slice: caps keep their aspect (scaled to the target height), middle stretches.
// inner = sprite-pixel rect that maps onto (x,y,w,h); the parts outside it (glow) overhang.
inline void Img3H(const char* name, float x, float y, float w, float h, ImU32 col,
                  float ix0, float iy0, float ix1, float iy1, float capL, float capR) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float k = h / (iy1 - iy0);
    const float X0 = x - ix0 * k, Y0 = y - iy0 * k, Y1 = y + h + (t.h - iy1) * k;
    const float X3 = x + w + (t.w - ix1) * k;
    const float X1 = X0 + capL * k, X2 = X3 - capR * k;
    const float u1 = capL / t.w, u2 = 1 - capR / t.w;
    g.dl->AddImage(t.tex, g.P(X0, Y0), g.P(X1, Y1), {0, 0}, {u1, 1}, col);
    g.dl->AddImage(t.tex, g.P(X1, Y0), g.P(X2, Y1), {u1, 0}, {u2, 1}, col);
    g.dl->AddImage(t.tex, g.P(X2, Y0), g.P(X3, Y1), {u2, 0}, {1, 1}, col);
}
// 9-slice with border `b` sprite px drawn at scale `k`.
inline void Img9(const char* name, float x, float y, float w, float h, ImU32 col, float b, float k) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float xs[4] = {x, x + b * k, x + w - b * k, x + w};
    const float ys[4] = {y, y + b * k, y + h - b * k, y + h};
    const float us[4] = {0, b / t.w, 1 - b / t.w, 1};
    const float vs[4] = {0, b / t.h, 1 - b / t.h, 1};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            g.dl->AddImage(t.tex, g.P(xs[i], ys[j]), g.P(xs[i + 1], ys[j + 1]), {us[i], vs[j]}, {us[i + 1], vs[j + 1]}, col);
}
// one of the four 深渊 seals (more ornate every four levels) in its level's colour, without the number
inline void AbyssSeal(float cx, float cy, float S, int level, float a) {
    const Sprite& t = g.sp->Get("SY_SEALS");
    if (!t) return;
    const int band = std::clamp(level / 4, 0, 3);
    const float u0 = band / 4.f + .5f / t.w, u1 = (band + 1) / 4.f - .5f / t.w;
    g.dl->AddImage(t.tex, g.P(cx - S / 2, cy - S / 2), g.P(cx + S / 2, cy + S / 2), {u0, 0}, {u1, 1},
                   Col(Mix(AbyssLevelRgb(level), {255, 255, 255}, .3f), a));
}
inline void ImgCentered(const char* name, float cx, float cy, float scale, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float w = t.w * scale, h = t.h * scale;
    Img(name, cx - w / 2, cy - h / 2, w, h, col);
}
// Same, sized to a target width instead of a scale.
inline void ImgFit(const char* name, float cx, float cy, float w, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t || t.w <= 0) return;
    ImgCentered(name, cx, cy, w / t.w, col);
}

// UTF-8 aware line breaking (CJK can break anywhere; keep closing punctuation off line starts).
// WrapRaw: the text as given; Wrap: looked up first (i18n, abyss_i18n.h).
inline std::vector<std::string> WrapRaw(ImFont* f, float px, const char* text, float maxW) {
    px *= uitext::scale;   // 字号: measured as TextRaw draws it
    std::vector<std::string> lines;
    std::string cur;
    float curW = 0;
    const char* p = text;
    bool wrapped = false;
    while (*p) {
        if (*p == '\n') { lines.push_back(cur); cur.clear(); curW = 0; wrapped = false; ++p; continue; }
        if (*p == ' ' && cur.empty() && wrapped) { ++p; continue; }   // a wrapped line never starts with a space
        unsigned c = 0;
        int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        //(「15%」 broke across lines): a run of digits / letters stays whole, with "%" and, after one
        // space, its unit ("15 秒", "3 米")
        if (c < 0x80 && c != ' ') {
            n = 0;
            while (p[n] && p[n] != ' ' && p[n] != '\n' && (unsigned char)p[n] < 0x80) ++n;
            if (p[n] == ' ' && (unsigned char)p[n + 1] >= 0x80) {
                unsigned u = 0;
                const int un = ImTextCharFromUtf8(&u, p + n + 1, nullptr);
                const bool unit = u != 0x3001 && u != 0xFF0C && u != 0x3002 && un > 0;   // not 、，。
                if (unit) n += 1 + un;
            }
        }
        std::string ch(p, n);
        const float cw = f->CalcTextSizeA(px, FLT_MAX, 0, ch.c_str()).x;
        const bool closing = ch == "，" || ch == "。" || ch == "、" || ch == "；" || ch == "：" || ch == "！" || ch == "？" ||
                             ch == "」" || ch == "』" || ch == "）" || ch == "%" || ch == "·" ||
                             //  日文：行首禁则
                             ch == "ー" || ch == "ッ" || ch == "ャ" || ch == "ュ" || ch == "ョ" || ch == "ァ" || ch == "ィ" ||
                             ch == "ゥ" || ch == "ェ" || ch == "ォ" || ch == "っ" || ch == "ゃ" || ch == "ゅ" || ch == "ょ" || ch == "…";
        if (curW + cw > maxW && !cur.empty() && !closing) {
            lines.push_back(cur); cur.clear(); curW = 0; wrapped = true;
            if (ch == " ") { p += n; continue; }
        }
        cur += ch;
        curW += cw;
        p += n;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
inline std::vector<std::string> Wrap(ImFont* f, float px, const char* text, float maxW) {
    const std::string shown = abyss_i18n::Tr(text);
    return WrapRaw(f, px, shown.c_str(), maxW);
}

// align: 0 left, 0.5 center, 1 right. Returns height used. TextDraw: the text as given; TextRaw: looked up first.
inline float TextDraw(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
                      float lineGap = 1.45f, bool shadow = true) {
    const std::vector<std::string> lines = wrapW > 0 ? WrapRaw(f, px, str, wrapW) : std::vector<std::string>{str};
    const float gp = px * uitext::scale, sz = gp * g.s;   // 字号: the glyphs grow, the line advance stays px
    float yy = y;
    for (auto& l : lines) {
        const float w = f->CalcTextSizeA(gp, FLT_MAX, 0, l.c_str()).x;
        const ImVec2 p = g.P(x - w * align, yy);
        if (shadow) g.dl->AddText(f, sz, {p.x + 1.5f * g.s, p.y + 2 * g.s}, Alpha(IM_COL32(0, 0, 0, 200), ((col >> 24) & 0xFF) / 255.f), l.c_str());
        g.dl->AddText(f, sz, p, col, l.c_str());
        yy += px * lineGap;
    }
    return yy - y;
}
inline float TextRaw(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
                     float lineGap = 1.45f, bool shadow = true) {
    const std::string shown = abyss_i18n::Tr(str);
    return TextDraw(f, px, x, y, col, shown.c_str(), align, wrapW, lineGap, shadow);
}
// Nothing the player has to read is drawn below 20 virtual px (≈17 physical px in a 900p window).
constexpr float kMinReadablePx = 20;
inline float Text(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
                  float lineGap = 1.45f, bool shadow = true) {
    return TextRaw(f, std::max(px, kMinReadablePx), x, y, col, str, align, wrapW, lineGap, shadow);
}
inline float TextW(ImFont* f, float px, const char* s) {
    const std::string shown = abyss_i18n::Tr(s);
    return f->CalcTextSizeA(std::max(px, kMinReadablePx) * uitext::scale, FLT_MAX, 0, shown.c_str()).x;
}
// Text vertically centred on `cy` (the CJK glyph centre sits ~0.54 x size below the draw origin).
inline float TextMid(ImFont* f, float px, float x, float cy, ImU32 col, const char* str, float align = 0) {
    px = std::max(px, kMinReadablePx);
    return Text(f, px, x, cy - px * uitext::scale * 0.54f, col, str, align);
}
// Letter-spaced caption (UTF-8 aware); captions keep their small size.
inline void Spaced(ImFont* f, float px, float x, float y, ImU32 col, const char* s, float spacing, float align = 0) {
    const std::string shown = abyss_i18n::Tr(s); if (shown != s && abyss_i18n::Plain(shown)) spacing *= .25f; s = shown.c_str();   // translated Latin: words, not letters
    std::vector<std::string> chars;
    for (const char* p = s; *p;) {
        unsigned c;
        const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        chars.emplace_back(p, n);
        p += n;
    }
    float total = 0;
    for (auto& c : chars) total += f->CalcTextSizeA(px * uitext::scale, FLT_MAX, 0, c.c_str()).x + spacing;
    float xx = x - (total - spacing) * align;
    for (auto& c : chars) {
        TextDraw(f, px, xx, y, col, c.c_str(), 0, 0, 1, false);
        xx += f->CalcTextSizeA(px * uitext::scale, FLT_MAX, 0, c.c_str()).x + spacing;
    }
}
inline bool Hit(ImVec2 m, float x, float y, float w, float h) { return m.x >= x && m.x < x + w && m.y >= y && m.y < y + h; }

inline void Rect(float x0, float y0, float x1, float y1, ImU32 c) { g.dl->AddRectFilled(g.P(x0, y0), g.P(x1, y1), c); }
inline void Line(float x0, float y0, float x1, float y1, ImU32 c, float w) { g.dl->AddLine(g.P(x0, y0), g.P(x1, y1), c, w * g.s); }
inline void Diamond(float cx, float cy, float r, ImU32 c) {
    g.dl->AddQuadFilled(g.P(cx, cy - r), g.P(cx + r, cy), g.P(cx, cy + r), g.P(cx - r, cy), c);
}
inline void DashedLine(float x0, float y0, float x1, float y1, ImU32 c, float w, float dash, float gap) {
    const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0) return;
    for (float t = 0; t < len; t += dash + gap) {
        const float e = std::min(len, t + dash);
        Line(x0 + dx * t / len, y0 + dy * t / len, x0 + dx * e / len, y0 + dy * e / len, c, w);
    }
}
// One bar cell, gradient across the whole bar (t0..t1 is this cell's slice), filled from the left.
inline void GradCell(float x, float y, float w, float h, float frac, float t0, float t1, float a) {
    Rect(x, y, x + w, y + h, Tint(49, 47, 68, .92f * a));
    if (frac <= 0) return;
    const float fw = w * Clamp01(frac), tm = t0 + (t1 - t0) * Clamp01(frac);
    const ImU32 cIn = Col(EnemyAt(t0), a), cOut = Col(EnemyAt(tm), a);
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + fw, y + h), cIn, cOut, cOut, cIn);
}

}  // namespace uidraw
