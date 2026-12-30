// What the ally on the sword sees during 深渊投掷.
// the attack key, 连按, and one mark for each press that counts. Core says when (EldenNR_AllyTossMashV1). Takes no input.
// Art: KG_Mouse_Left, KG_XboxSeries_R1 / KG_PS_R1 (the game's own key-guide icons), VEIL_GLOW, MENU_In_Line_00, all in abyss_ui.pak.
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <string>
#include <windows.h>
#include "abyss_ui.h"
#include "ui_draw.h"

namespace ally_toss_abi {
inline constexpr const char* PollName = "EldenNR_AllyTossMashV1";
// Layout shared with Core beast_ride::toss::hint::View.
struct View { std::uint32_t size = sizeof(View), shown = 0, pressed = 0, most = 0; };
static_assert(sizeof(View) == 16);
using Poll = std::uint32_t(__cdecl*)(View* out);   // 1 = this player hangs on the sword and is still down
}  // namespace ally_toss_abi

namespace tossui {

inline constexpr float kCx = 960, kCy = 922, kH = 84, kSide = 200, kKey = 46, kKeyGap = 14, kEm = 30, kStep = 17, kMark = 5;   // 1920x1080 virtual px (uidraw)
inline constexpr float kPxPerEm = 1.437f;                  // ImGui's size is the line box (loading_tips.h)
inline constexpr float kFade = .15f, kPush = .12f, kFull = .35f;   // kFull: how long it stays once every press has been made
inline constexpr std::uint32_t kMostMarks = 20;

class State {
public:
    // Once per frame, before the idle check. true while it is on screen or fading out (a frame must be built).
    bool Update(const ally_toss_abi::View& v, bool fresh, bool blocked, const UiInput& in) {
        const ULONGLONG now = GetTickCount64();
        const float dt = last_ ? std::min(float(now - last_) / 1000.f, .1f) : 0.f;
        last_ = now;
        const bool on = fresh && v.shown && v.most;
        if (!on) full_ = 0;
        else {
            if (a_ <= 0) { push_ = 0; full_ = 0; } else if (v.pressed > view_.pressed) push_ = 1;
            view_ = v; view_.most = std::min(v.most, kMostMarks); view_.pressed = std::min(v.pressed, view_.most);
            if (view_.pressed >= view_.most) full_ += dt; else full_ = 0;
        }
        const bool want = on && !blocked && full_ < kFull;
        a_ = std::clamp(a_ + (want ? dt : -dt) / kFade, 0.f, 1.f);
        push_ = std::max(0.f, push_ - dt / kPush);
        if (in.padUsed) { pad_ = true; sony_ = in.padSony; } else if (in.keyUsed || in.mouseMoved || in.click) pad_ = false;
        return a_ > 0;
    }
    bool Up() const { return a_ > 0; }

    void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body) {
        if (a_ <= 0) return;
        uidraw::Begin(dl, sp, screen);
        using namespace uidraw;
        const std::string label = abyss_i18n::Tr("连按");
        const float px = kEm * kPxPerEm, tw = body->CalcTextSizeA(px, FLT_MAX, 0, label.c_str()).x, a = a_;
        const float marks = kStep * float(view_.most - 1) + 2 * kMark, inner = std::max(kKey + kKeyGap + tw, marks), w = inner + kSide, x0 = kCx - (kKey + kKeyGap + tw) / 2, y0 = kCy - 12, top = kCy - kH / 2;
        Img("VEIL_GLOW", kCx - w / 2 - 60, top - 50, w + 120, kH + 100, Tint(0, 0, 0, .62f * a));
        constexpr int kParts = 24;   // the band: dark in the middle, gone at both ends
        const auto dark = [&](int i) { return Tint(8, 6, 18, .647f * a * std::pow(std::sin(3.14159265f * float(i) / kParts), .8f)); };
        for (int i = 0; i < kParts; ++i) {
            const ImU32 l = dark(i), r = i + 1 < kParts ? dark(i + 1) : Tint(8, 6, 18, 0);
            dl->AddRectFilledMultiColor(g.P(kCx - w / 2 + w * float(i) / kParts, top), g.P(kCx - w / 2 + w * float(i + 1) / kParts, top + kH), i ? l : Tint(8, 6, 18, 0), r, r, i ? l : Tint(8, 6, 18, 0));
        }
        for (const float y : {top - 1, top + kH - 2}) Img("MENU_In_Line_00", kCx - w / 2, y, w, 3, Tint(200, 180, 250, .6f * a));
        // the key gives a little with every press that counts
        const float ks = kKey * (pad_ ? 1.12f : 1.f) * (1 - .14f * push_), kx = x0 + kKey / 2;
        Img(pad_ ? sony_ ? "KG_PS_R1" : "KG_XboxSeries_R1" : "KG_Mouse_Left", kx - ks / 2, y0 - ks / 2, ks, ks, Tint(255, 255, 255, a));
        const float tx = x0 + kKey + kKeyGap, ty = y0 - .54f * px;
        dl->AddText(body, px * g.s, g.P(tx + 1.5f, ty + 1.5f), Tint(0, 0, 0, .59f * a), label.c_str());
        dl->AddText(body, px * g.s, g.P(tx, ty), Tint(240, 238, 246, .96f * a), label.c_str());
        const float mx = kCx - kStep * float(view_.most - 1) / 2, my = kCy + 27;
        for (std::uint32_t i = 0; i < view_.most; ++i) {
            const bool lit = i < view_.pressed; const float x = mx + kStep * float(i), r = kMark + (lit && i + 1 == view_.pressed ? 3 * push_ : 0.f);
            const ImVec2 p[4] = {g.P(x, my - r), g.P(x + r, my), g.P(x, my + r), g.P(x - r, my)};
            dl->AddConvexPolyFilled(p, 4, lit ? Tint(206, 186, 255, .98f * a) : Tint(30, 26, 44, .78f * a));
            dl->AddPolyline(p, 4, Tint(225, 214, 255, (lit ? 1.f : .47f) * a), ImDrawFlags_Closed, std::max(1.f, g.s));
        }
    }

private:
    ally_toss_abi::View view_{};
    float a_ = 0, push_ = 0, full_ = 0;
    bool pad_ = false, sony_ = false;
    ULONGLONG last_ = 0;
};

}  // namespace tossui
