// 字号  a slider, 100–140 %, on the 遗物 设置 page's
// 字号 row and in the corner over our full screens (text_size_corner.h); ini [Display] text_scale (percent).
// The text helpers (ui_draw.h, abyss_ui.cpp) draw and measure glyphs `scale` times the asked size (after the 20 px floor);
// line advances and every other position stay in the asked size, so the pages' own height maths still holds. A CJK glyph
// fills ~0.7 of its size, so the usual 1.45 line gap still parts lines at 1.4x. overlay_core.cpp bakes the font atlas for
// the scale set at start; a change made while running draws from the nearest bakes until the next start (no uploads while
// frames run).

#pragma once

struct ImFont;

namespace uitext {
constexpr int kMin = 100, kMax = 140, kStep = 5;   // percent; ← → / the wheel move by kStep, a drag by 1
inline int pct = kMin;
inline float scale = 1.f;
inline bool held = false;   // a slider is being dragged this frame: the host writes the ini once it lets go
inline void Set(int p) { pct = p < kMin ? kMin : p > kMax ? kMax : p; scale = pct / 100.f; }
inline void Step(int d) { Set(d > 0 ? (pct / kStep + 1) * kStep : ((pct + kStep - 1) / kStep - 1) * kStep); }
// A label boxed into a fixed width (a tile's name, a value before the next column): the draws in this scope grow only as
// far as `room` allows, never below the 100 % size. w100 = its width at 100 %.
struct Cap {
    float old;
    Cap(float w100, float room) : old(scale) {
        if (w100 > 0 && w100 * scale > room) { const float k = room / w100; scale = k < 1.f ? 1.f : k; }
    }
    ~Cap() { scale = old; }
    Cap(const Cap&) = delete;
    Cap& operator=(const Cap&) = delete;
};
// the few display-size texts (the 深渊 seal's level, 踏入深渊, the 结算 grade letters) draw from a font of their own,
// a handful of glyphs baked at those sizes (overlay_core.cpp). The  letter bakes sat on the bold font with 8 glyphs:
// sizes being locked, any bold text from ~54 px up took that bake and drew nothing (the seal number, 踏入深渊).
inline ImFont* display = nullptr;
inline ImFont* Display(ImFont* bold) { return display ? display : bold; }
}  // namespace uitext
