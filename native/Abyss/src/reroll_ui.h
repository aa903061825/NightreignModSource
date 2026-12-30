//  潜在能力 刷新  under the native 三选一
// cards, right of the native rail (v3 sat on the rail and cut it in two, ), aligned with the cards' icon and
// text columns: the refresh emblem with the charges left on its corner like an item count (charges can be gained later,
// : no pips that read as a cap), 刷新, and the key (4 / L3, the game's own key 211).
// Core says when the dialog takes input and whether this orb can be rerolled; a click goes back to Core. Never owns input.
//  on a slim plate like the cards' (soft lit edges, fading out to the right). 一掷千金 with no
// charge left: no count on the emblem, the price as the HUD's rune icon + number (red, the rest dim, when short).
// KG_PS_L3 (the game's own key-guide icons), RUNE_ICON (the game's MENU_PropertyIcon_30000), all in abyss_ui.pak.
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <windows.h>
#include "ability_reroll_abi.h"
#include "abyss_ui.h"
#include "ui_draw.h"

namespace rerollui {

// The native dialog, 1920x1080 virtual px (uidraw), measured from a 2560x1440 frame (Work preview/v1-ingame.png):
// card i spans y kCardTop + i * kCardStep .. + kCardH; the icons are centred on kIconCx, the text starts at kTextX.
inline constexpr float kCardTop = 258.75f, kCardStep = 153.75f, kCardH = 135, kCardL = 106.5f;
inline constexpr float kIconCx = 168.75f, kTextX = 218.25f;
inline constexpr float kSize = 49.5f, kGap = 18.75f, kPlateH = 63, kPlateR = 700, kPlateFade = 300;   // the emblem; the plate, its gap under the last card (= the cards')
inline constexpr float kPxPerEm = 1.437f;                  // ImGui's size is the line box (loading_tips.h)
inline constexpr float kLabelEm = 25, kCountEm = 20, kKey = 24, kPadKey = 30, kKeyGap = 12, kPriceEm = 25, kRune = 32, kPriceX = 372, kPriceGap = 30;   // the pad icons draw small in their cells
inline constexpr float kFadeIn = .18f, kFadeOut = .15f, kPulse = .45f;

class State {
public:
    // Once per frame, before the idle check (Core's view, whether the dialog took input lately, our input, the screen).
    // true while the control is on screen or fading out (a frame must be built).
    bool Update(const ability_reroll_abi::View& v, bool fresh, bool blocked, const UiInput& in, ImVec2 screen) {
        const ULONGLONG now = GetTickCount64();
        const float dt = last_ ? std::min(float(now - last_) / 1000.f, .1f) : 0.f;
        last_ = now;
        const bool want = fresh && !blocked && v.shown && (v.left > 0 || v.price) && v.dialog;
        if (want) {
            if (v.dialog != view_.dialog) { pulse_ = 0; rolls_ = v.rolls; }
            else if (v.rolls != rolls_) { pulse_ = 1; rolls_ = v.rolls; }
            view_ = v;
        }
        a_ = std::clamp(a_ + (want ? dt / kFadeIn : -dt / kFadeOut), 0.f, 1.f);
        pulse_ = std::max(0.f, pulse_ - dt / kPulse);
        if (in.padUsed) pad_ = true; else if (in.keyUsed || in.mouseMoved || in.click) pad_ = false;
        if (in.padUsed) sony_ = in.padSony;
        hover_ = false;
        if (want && a_ > .5f && in.mouse.x >= 0 && screen.x > 0 && screen.y > 0) {
            const float s = std::min(screen.x / uidraw::kW, screen.y / uidraw::kH);
            const ImVec2 m{(in.mouse.x - (screen.x - uidraw::kW * s) * .5f) / s, (in.mouse.y - (screen.y - uidraw::kH * s) * .5f) / s};
            const Box b = Bounds();
            hover_ = m.x >= b.x0 && m.x < b.x1 && m.y >= b.y0 && m.y < b.y1;
            if (hover_ && (view_.price & ability_reroll_abi::kPoor)) hover_ = false;   // short of runes: nothing to click
            if (hover_ && in.click && !click_) click_ = view_.dialog;
        }
        hoverT_ = std::clamp(hoverT_ + (hover_ ? dt / .12f : -dt / .12f), 0.f, 1.f);
        return a_ > 0;
    }
    // The dialog a click this frame was for (once); 0 = none.
    std::uint32_t TakeClick() { const std::uint32_t c = click_; click_ = 0; return c; }
    bool Up() const { return a_ > 0; }

    void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body, ImFont* bold) {
        if (a_ <= 0) return;
        uidraw::Begin(dl, sp, screen);
        using namespace uidraw;
        const float a = Ease(a_), h = hoverT_, p = pulse_ * pulse_;
        const unsigned price = view_.price & ~ability_reroll_abi::kPoor;
        const bool poor = (view_.price & ability_reroll_abi::kPoor) != 0;
        const float on = poor ? .5f : 1.f;   // short of runes: the control dims, the price stays readable
        const float cy = CenterY(), x0 = kIconCx - kSize / 2, y0 = cy - kSize / 2;
        // the plate: navy, a soft blue light along its top and bottom, fading out to the right; brighter on hover and on a roll
        const float py0 = cy - kPlateH / 2, py1 = cy + kPlateH / 2, xm = kPlateR - kPlateFade, lit = .30f * h + .55f * p;
        auto strip = [&](float ya, float yb, int r, int gr, int b, float ka, float kb) {
            const ImU32 cA = Tint(r, gr, b, ka * a), cB = Tint(r, gr, b, kb * a), none = Tint(r, gr, b, 0);
            dl->AddRectFilledMultiColor(g.P(kCardL, ya), g.P(xm, yb), cA, cA, cB, cB);
            dl->AddRectFilledMultiColor(g.P(xm, ya), g.P(kPlateR, yb), cA, none, none, cB);
        };
        strip(py0, py1, 14 + int(18 * lit), 18 + int(26 * lit), 40 + int(52 * lit), .60f, .60f);
        const float edge = (.34f + .3f * lit) * (poor ? .7f : 1.f);
        strip(py0, py0 + 10, 92, 116, 190, edge, 0);
        strip(py1 - 10, py1, 92, 116, 190, 0, edge);
        // the emblem on a cold glow; brighter on hover, a flash and a little swell when a reroll lands
        const float glowA = (.35f + .2f * h + .45f * p) * a * on, gr = 12 + 6 * p;
        Img("YY_GLOW", x0 - gr, y0 - gr, kSize + 2 * gr, kSize + 2 * gr, Tint(110, 150, 255, glowA));
        const float sw = kSize * (1 + .06f * p), sx = kIconCx - sw / 2, sy = cy - sw / 2;
        Img("REROLL_EMBLEM", sx, sy, sw, sw, Tint(255, 255, 255, a * on));
        if (p > 0) Img("REROLL_EMBLEM", sx, sy, sw, sw, Tint(170, 200, 255, .35f * p * a));
        // the charges, as an item count on the emblem's corner
        char n[12] = ""; if (!price) snprintf(n, sizeof n, "%u", view_.left);
        const float cpx = kCountEm * kPxPerEm, cw = bold->CalcTextSizeA(cpx, FLT_MAX, 0, n).x;
        const float nx = x0 + kSize - 3 - cw, ny = y0 + kSize - 2.25f - .80f * cpx;
        for (int i = 0; i < 8; ++i) {
            const float ang = i * 0.785398f, ox = 1.5f * std::cos(ang), oy = 1.5f * std::sin(ang);
            dl->AddText(bold, cpx * g.s, g.P(nx + ox, ny + oy), Tint(12, 16, 30, .9f * a), n);
        }
        dl->AddText(bold, cpx * g.s, g.P(nx, ny), Tint(240, 242, 250, a), n);
        // 刷新 and the key
        const std::string label = abyss_i18n::Tr("刷新");
        const float lpx = kLabelEm * kPxPerEm, lw = body->CalcTextSizeA(lpx, FLT_MAX, 0, label.c_str()).x, ly = cy - .54f * lpx;
        const ImU32 lc = Tint(214 + int(26 * h), 220 + int(22 * h), 238 + int(14 * h), a * on);
        dl->AddText(body, lpx * g.s, g.P(kTextX + 1, ly + 1.5f), Tint(0, 0, 0, .78f * a), label.c_str());
        dl->AddText(body, lpx * g.s, g.P(kTextX, ly), lc, label.c_str());
        const char* key = pad_ ? (sony_ ? "KG_PS_L3" : "KG_XboxSeries_L3") : "KG_Key_4";
        const float ks = pad_ ? kPadKey : kKey;
        Img(key, kTextX + lw + kKeyGap, cy - ks / 2, ks, ks, Tint(255, 255, 255, a * on));
        labelW_ = lw;
        if (price) {
            char t[16]; snprintf(t, sizeof t, "%u", price);
            const float ppx = kPriceEm * kPxPerEm, py = cy - .54f * ppx;
            const float rx = std::max(kPriceX, kTextX + lw + kKeyGap + ks + kPriceGap), px = rx + kRune + 7;
            Img("RUNE_ICON", rx, cy - kRune / 2, kRune, kRune, poor ? Tint(255, 146, 128, a) : Tint(255, 255, 255, a));
            dl->AddText(body, ppx * g.s, g.P(px + 1, py + 1.5f), Tint(0, 0, 0, .78f * a), t);
            dl->AddText(body, ppx * g.s, g.P(px, py), poor ? Tint(226, 122, 106, a) : Tint(232, 234, 242, a), t);
            labelW_ = px + body->CalcTextSizeA(ppx, FLT_MAX, 0, t).x - kTextX - kKeyGap - kPadKey;
        }
    }

private:
    struct Box { float x0, y0, x1, y1; };
    float CenterY() const {
        const float cards = float(std::clamp<std::uint32_t>(view_.cards, 1, 3));
        return kCardTop + (cards - 1) * kCardStep + kCardH + kGap + kPlateH / 2;
    }
    Box Bounds() const {
        const float cy = CenterY();
        const float w = labelW_ > 0 ? labelW_ : 60;
        return {kCardL, cy - kPlateH / 2, kTextX + w + kKeyGap + kPadKey + 16, cy + kPlateH / 2};
    }
    ability_reroll_abi::View view_{};
    std::uint32_t rolls_ = 0, click_ = 0;
    float a_ = 0, hoverT_ = 0, pulse_ = 0, labelW_ = 0;
    bool hover_ = false, pad_ = false, sony_ = false;
    ULONGLONG last_ = 0;
};

}  // namespace rerollui
