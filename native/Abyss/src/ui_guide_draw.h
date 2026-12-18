// 新手引导 (ui_guide.h): its keys, its look. Only the pages' .cpp files include this (it pulls in ui_draw.h).
#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include "abyss_ui.h"
#include "pad_names.h"
#include "ui_draw.h"
#include "ui_guide.h"

namespace uiguide {

// seen: [Guide] <key> = 1. No ini (screenshots): seen, so it never comes up by itself there
inline bool Seen(const std::wstring& ini, const wchar_t* key) { return ini.empty() || GetPrivateProfileIntW(L"Guide", key, 0, ini.c_str()) != 0; }
inline void SetSeen(const std::wstring& ini, const wchar_t* key, bool seen) {
    if (!ini.empty()) WritePrivateProfileStringW(L"Guide", key, seen ? L"1" : nullptr, ini.c_str());
}

constexpr float kPad = 14;       // the spot reaches this far round its target
constexpr float kFeather = 34;   // the dim fades in over this much outside the spot
constexpr float kNoteW = 500, kTextPx = 21, kGap = 30;

inline void Target(const Step& s, float* r) {
    if (s.w > 0) { r[0] = s.x - kPad; r[1] = s.y - kPad; r[2] = s.w + 2 * kPad; r[3] = s.h + 2 * kPad; }
    else { r[0] = 960; r[1] = 540; r[2] = 0; r[3] = 0; }
}
inline void Start(Guide& gd, std::vector<Step> steps, int from = 0) {
    gd.steps = std::move(steps);
    if (gd.steps.empty()) { gd.at = -1; return; }
    gd.at = gd.shown = std::clamp(from, 0, gd.Count() - 1);
    gd.t = 0; gd.in = 0;
    Target(gd.steps[gd.at], gd.spot);
    for (float* r : {gd.note, gd.next, gd.skip}) r[0] = r[1] = r[2] = r[3] = 0;
}

enum Result { kNone, kNext, kDone };
// Before the page's own input: while Live() every key and click is the guide's (the page takes none)
inline Result Input(Guide& gd, const UiInput& in, ImVec2 m) {
    if (!gd.Live()) return kNone;
    if (gd.t < .3f) return kNone;   // the step just came up: a press doesn't run straight through it
    auto on = [&](const float* r) { return r[2] > 0 && uidraw::Hit(m, r[0], r[1], r[2], r[3]); };
    if (in.back || in.keyEsc || (in.click && on(gd.skip))) { gd.at = -1; return kDone; }
    if (in.confirm || in.right || in.down || in.click) {
        if (gd.at + 1 >= gd.Count()) { gd.at = -1; return kDone; }
        gd.shown = ++gd.at; gd.t = 0;
        return kNext;
    }
    if ((in.left || in.up) && gd.at > 0) { gd.shown = --gd.at; gd.t = 0; return kNext; }
    return kNone;
}
inline void Tick(Guide& gd, float dt) {
    gd.t += dt;
    gd.in = std::clamp(gd.in + (gd.Live() ? dt / .3f : -dt / .2f), 0.f, 1.f);
    if (!gd.Live()) return;
    float r[4];
    Target(gd.steps[gd.at], r);
    const float k = 1 - std::exp(-dt * 11.f);
    for (int i = 0; i < 4; ++i) gd.spot[i] += (r[i] - gd.spot[i]) * k;
}

namespace detail {
using namespace uidraw;
// a quad with its own colours, split on a-c (corners of the dim put the clear corner at a: no crease)
inline void Quad(float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy, ImU32 ca, ImU32 cb, ImU32 cc, ImU32 cd) {
    ImDrawList* dl = g.dl;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(6, 4);
    const unsigned i = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(g.P(ax, ay), uv, ca); dl->PrimWriteVtx(g.P(bx, by), uv, cb);
    dl->PrimWriteVtx(g.P(cx, cy), uv, cc); dl->PrimWriteVtx(g.P(dx, dy), uv, cd);
    for (unsigned k : {0u, 1u, 2u, 0u, 2u, 3u}) dl->PrimWriteIdx(ImDrawIdx(i + k));
}
// the page dark but for the spot, its edge soft
inline void Dim(const float* s, float a) {
    const ImU32 D = Tint(2, 2, 8, .72f * a), Z = Tint(2, 2, 8, 0);
    if (s[2] < 4 || s[3] < 4) { Rect(0, 0, kW, kH, D); return; }
    const float x0 = s[0], y0 = s[1], x1 = s[0] + s[2], y1 = s[1] + s[3], f = kFeather;
    Rect(0, 0, kW, y0 - f, D); Rect(0, y1 + f, kW, kH, D);
    Rect(0, y0 - f, x0 - f, y1 + f, D); Rect(x1 + f, y0 - f, kW, y1 + f, D);
    Quad(x0, y0 - f, x1, y0 - f, x1, y0, x0, y0, D, D, Z, Z);   // top
    Quad(x0, y1, x1, y1, x1, y1 + f, x0, y1 + f, Z, Z, D, D);   // bottom
    Quad(x0 - f, y0, x0, y0, x0, y1, x0 - f, y1, D, Z, Z, D);   // left
    Quad(x1, y0, x1 + f, y0, x1 + f, y1, x1, y1, Z, D, D, Z);   // right
    Quad(x0, y0, x0 - f, y0, x0 - f, y0 - f, x0, y0 - f, Z, D, D, D);
    Quad(x1, y0, x1, y0 - f, x1 + f, y0 - f, x1 + f, y0, Z, D, D, D);
    Quad(x1, y1, x1 + f, y1, x1 + f, y1 + f, x1, y1 + f, Z, D, D, D);
    Quad(x0, y1, x0, y1 + f, x0 - f, y1 + f, x0 - f, y1, Z, D, D, D);
}
// the spot's edge: a warm light stepping out, breathing, and bright corners (as an equipped relic's frame)
inline void Edge(const float* s, float a, float time) {
    const float x = s[0], y = s[1], w = s[2], h = s[3];
    if (w < 4 || h < 4) return;
    const float p = .5f + .5f * std::sin(time * 3.2f);
    for (int i = 8; i >= 1; --i) {
        const float o = 2.2f * i, f = 1 - i / 9.f;
        g.dl->AddRect(g.P(x - o, y - o), g.P(x + w + o, y + h + o), Tint(255, 206, 130, (.13f + .08f * p) * f * f * a), (6 + o) * g.s, 0, 2.6f * g.s);
    }
    g.dl->AddRect(g.P(x, y), g.P(x + w, y + h), Tint(255, 226, 170, (.4f + .25f * p) * a), 6 * g.s, 0, 1.5f * g.s);
    const float L = std::min(24.f, std::min(w, h) * .3f), x1 = x + w, y1 = y + h;
    const ImU32 c = Tint(255, 238, 200, (.8f + .2f * p) * a);
    Line(x, y, x + L, y, c, 3); Line(x, y, x, y + L, c, 3);
    Line(x1, y, x1 - L, y, c, 3); Line(x1, y, x1, y + L, c, 3);
    Line(x, y1, x + L, y1, c, 3); Line(x, y1, x, y1 - L, c, 3);
    Line(x1, y1, x1 - L, y1, c, 3); Line(x1, y1, x1, y1 - L, c, 3);
}
inline float KeyCapW(ImFont* f, const char* key) { return std::max(TextW(f, 16, key) + 16, 26.f); }
inline void KeyCap(ImFont* f, const char* key, float x, float cy, float a) {
    const float w = KeyCapW(f, key), h = 26;
    g.dl->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * g.s);
    g.dl->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .55f * a), 4 * g.s, 0, 1.3f * g.s);
    TextMid(f, 16, x + w / 2, cy, Alpha(C_TEXT, .9f * a), key, .5f);
}
inline float ButtonW(ImFont* bold, const char* label, const char* key) { return 22 + TextW(bold, 21, label) + 10 + KeyCapW(bold, key) + 18; }
// the toolbar's mist with the words and the key; lit = the one Enter / A presses
inline void Button(ImFont* bold, float x, float y, float h, const char* label, const char* key, bool lit, bool hov, float a, float* hit) {
    const float w = ButtonW(bold, label, key), cy = y + h / 2;
    Img(lit || hov ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x, y, w, h, Tint(255, 255, 255, (lit || hov ? 1.f : .7f) * a));
    if (hov) Img("MENU_In_Line_00", x + 8, y + h - 3, w - 16, 2, Tint(236, 210, 150, .65f * a));
    TextMid(bold, 21, x + 22, cy, Alpha(lit || hov ? C_TEXT : C_GOLD, a), label);
    KeyCap(bold, key, x + 22 + TextW(bold, 21, label) + 10, cy, (hov ? 1.f : .75f) * a);
    hit[0] = x; hit[1] = y; hit[2] = w; hit[3] = h;
}
}  // namespace detail

// Over everything of the page (its toasts too). pad / sony: the keys shown as the pad's.
inline void Draw(Guide& gd, ImFont* body, ImFont* bold, ImVec2 m, float a, bool pad, bool sony, float time) {
    using namespace uidraw;
    using namespace detail;
    if (!gd.Shown() || gd.steps.empty()) return;
    const float k = Ease(gd.in) * a;
    if (k <= 0) return;
    Dim(gd.spot, k);
    Edge(gd.spot, k, time);
    const int at = std::clamp(gd.shown, 0, gd.Count() - 1);
    const Step& s = gd.steps[at];
    const bool last = at + 1 >= gd.Count();
    // the note: under the spot, else over it, else beside it; no spot: the middle of the screen
    const float W = kNoteW, tw = W - 56;
    const float textH = s.text.empty() ? 0.f : float(Wrap(body, kTextPx, s.text.c_str(), tw).size()) * kTextPx * 1.45f;
    const float H = 72 + textH + 70;
    float r[4];
    Target(s, r);
    float nx, ny;
    int side = 0;   // 1 under the spot, 2 over it, 3 right of it, 4 left of it
    if (r[2] <= 0) { nx = 960 - W / 2; ny = 540 - H / 2; }
    else {
        const float cx = r[0] + r[2] / 2, cy = r[1] + r[3] / 2;
        auto cX = [&](float x) { return std::clamp(x, 40.f, 1880.f - W); };
        auto cY = [&](float y) { return std::clamp(y, 40.f, 1040.f - H); };
        if (r[1] + r[3] + kGap + H <= 1040) { side = 1; nx = cX(cx - W / 2); ny = r[1] + r[3] + kGap; }
        else if (r[1] - kGap - H >= 40) { side = 2; nx = cX(cx - W / 2); ny = r[1] - kGap - H; }
        else if (r[0] + r[2] + kGap + W <= 1880) { side = 3; nx = r[0] + r[2] + kGap; ny = cY(cy - H / 2); }
        else { side = 4; nx = r[0] - kGap - W; ny = cY(cy - H / 2); }
    }
    // each step's note comes in from the spot's side
    const float e = gd.Live() ? Ease(gd.t / .24f) : 1.f, na = k * e, d = 12 * (1 - e);
    nx += side == 3 ? d : side == 4 ? -d : 0;
    ny += side == 1 ? d : side == 2 ? -d : side == 0 ? d : 0;
    const float x = nx, y = ny + 2 * std::sin(time * 2.f);   // it hangs, breathing (勇敢举动's note)
    const ImU32 bg = Tint(12, 11, 24, .97f * na), edge = Tint(236, 206, 150, .75f * na);
    Rect(x + 8, y + 10, x + W + 8, y + H + 10, Tint(0, 0, 0, .35f * na));
    Rect(x, y, x + W, y + H, bg);
    Img("MENU_In_Cursor_22", x - 30, y - 10, W + 60, H + 20, Tint(236, 196, 130, .22f * na));
    Img9("MENU_In_bg_17", x, y, W, H, Tint(255, 244, 226, .92f * na), 70, .5f);
    if (side) {   // the pointer to the spot
        const float sx = std::clamp(r[0] + r[2] / 2, x + 36, x + W - 36), sy = std::clamp(r[1] + r[3] / 2, y + 36, y + H - 36);
        ImVec2 t0, t1, tip;
        if (side == 1) { t0 = {sx - 13, y + 1}; t1 = {sx + 13, y + 1}; tip = {sx, y - 14}; }
        else if (side == 2) { t0 = {sx - 13, y + H - 1}; t1 = {sx + 13, y + H - 1}; tip = {sx, y + H + 14}; }
        else if (side == 3) { t0 = {x + 1, sy - 13}; t1 = {x + 1, sy + 13}; tip = {x - 14, sy}; }
        else { t0 = {x + W - 1, sy - 13}; t1 = {x + W - 1, sy + 13}; tip = {x + W + 14, sy}; }
        g.dl->AddTriangleFilled(g.P(t0.x, t0.y), g.P(t1.x, t1.y), g.P(tip.x, tip.y), bg);
        Line(t0.x, t0.y, tip.x, tip.y, edge, 1.5f); Line(tip.x, tip.y, t1.x, t1.y, edge, 1.5f);
    }
    TextMid(bold, 25, x + 28, y + 38, Alpha(C_GOLD, na), s.title.c_str());
    if (!s.text.empty()) Text(body, kTextPx, x + 28, y + 64, Alpha(C_TEXT, na), s.text.c_str(), 0, tw);
    // the foot: where it is (one diamond a step), 跳过, 下一步 / 完成
    const float fy = y + H - 58, fh = 42, fcy = fy + fh / 2;
    if (gd.Count() > 1)
        for (int i = 0; i < gd.Count(); ++i) {
            const float dx = x + 34 + i * 22;
            if (i == at) Diamond(dx, fcy, 6, Alpha(C_GOLD, na));
            else { Diamond(dx, fcy, 5, Alpha(C_DIM, .7f * na)); Diamond(dx, fcy, 3.5f, Tint(12, 11, 24, na)); }
        }
    const char* nextKey = pad ? padname::Key("A", sony) : "Enter";
    const char* skipKey = pad ? padname::Key("B", sony) : gd.backKey;
    const char* nextWord = last ? "完成" : "下一步";
    float bx = x + W - 24 - ButtonW(bold, nextWord, nextKey);
    Button(bold, bx, fy, fh, nextWord, nextKey, true, Hit(m, bx, fy, ButtonW(bold, nextWord, nextKey), fh), na, gd.next);
    if (!last) {
        const float sw = ButtonW(bold, "跳过", skipKey);
        bx -= 12 + sw;
        Button(bold, bx, fy, fh, "跳过", skipKey, false, Hit(m, bx, fy, sw, fh), na, gd.skip);
    } else gd.skip[2] = 0;
    gd.note[0] = x; gd.note[1] = y; gd.note[2] = W; gd.note[3] = H;
}

}  // namespace uiguide
