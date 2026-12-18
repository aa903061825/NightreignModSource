// 字号 slider. Over our full screens (永夜,
//深渊, 遗物, 夜咒 tree) the corner in the strip above their headers (their right column starts at y 45): 「字号」, the
// slider, the percent (ui_text_scale.h). OverlayCore hit-tests it before the screens get the input, so a press, a drag or
// the wheel on it never reaches them. The 遗物 设置 page's 字号 row draws the same slider (Slider / PctAt). Fixed size:
// the hit test needs no font.
#pragma once
#include <cstdio>
#include "ui_draw.h"
#include "ui_text_scale.h"

namespace textcorner {
constexpr float kCw = 280, kCh = 30, kCx = 1810 - kCw, kCy = 8;
constexpr float kTx0 = kCx + 72, kTx1 = kCx + kCw - 80;   // the track
inline ImVec2 Virt(ImVec2 screen, ImVec2 mouse) {
    const float s = std::min(screen.x / uidraw::kW, screen.y / uidraw::kH);
    return {(mouse.x - (screen.x - uidraw::kW * s) * .5f) / s, (mouse.y - (screen.y - uidraw::kH * s) * .5f) / s};
}
inline bool Hit(ImVec2 screen, ImVec2 mouse) {
    if (mouse.x < 0 || screen.x <= 0 || screen.y <= 0) return false;
    const ImVec2 v = Virt(screen, mouse);
    return v.x >= kCx && v.x < kCx + kCw && v.y >= kCy && v.y < kCy + kCh;
}
inline bool HitTrack(ImVec2 screen, ImVec2 mouse) {
    const ImVec2 v = Virt(screen, mouse);
    return Hit(screen, mouse) && v.x >= kTx0 - 12 && v.x <= kTx1 + 12;
}
inline int PctAt(float x, float x0, float x1) {
    const float t = std::clamp((x - x0) / (x1 - x0), 0.f, 1.f);
    return uitext::kMin + int(t * (uitext::kMax - uitext::kMin) + .5f);
}
// the track x0..x1 at cy, filled up to the value, the knob a diamond
inline void Slider(float x0, float x1, float cy, bool hot, float a) {
    using namespace uidraw;
    const float kx = x0 + (x1 - x0) * float(uitext::pct - uitext::kMin) / float(uitext::kMax - uitext::kMin);
    Rect(x0, cy - 1, x1, cy + 1, Tint(214, 204, 184, .32f * a));
    Rect(x0, cy - 1, kx, cy + 1, Alpha(C_GOLD, .7f * a));
    Diamond(kx, cy, hot ? 8.f : 7.f, Alpha(hot ? C_TEXT : C_GOLD, a));
}
inline void Value(ImFont* f, float px, float x, float cy, float a, float align = 1) {
    char v[8];
    sprintf_s(v, "%d%%", uitext::pct);
    uidraw::TextMid(f, px, x, cy, uidraw::Alpha(uidraw::C_GOLD, a), v, align);
}
inline void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body, ImFont* bold, bool hot, float a) {
    using namespace uidraw;
    Begin(dl, sp, screen);
    const float cy = kCy + kCh * .5f;
    g.dl->AddRectFilled(g.P(kCx, kCy), g.P(kCx + kCw, kCy + kCh), Tint(8, 8, 16, .55f * a), 4 * g.s);
    g.dl->AddRect(g.P(kCx, kCy), g.P(kCx + kCw, kCy + kCh), Tint(214, 204, 184, (hot ? .6f : .26f) * a), 4 * g.s, 0, g.s);
    TextMid(body, 20, kCx + 14, cy, Alpha(C_DIM, a), "字号");
    Slider(kTx0, kTx1, cy, hot, a);
    Value(bold, 20, kCx + kCw - 14, cy, a);
}
}  // namespace textcorner
