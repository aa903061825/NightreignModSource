#include <windows.h>
#include "odds_ui.h"
#include "ui_draw.h"
#include "gfx_dx12.h"
#include "pad_names.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace uidraw;
using terrain::kKinds; using terrain::kSlots; using terrain::kTiers; using terrain::Bit; using terrain::kKindTerrain;
using lords::kLords; using lords::kLevels; using lords::kPlain;

namespace {
constexpr const char* kPageName[OddsUI::kPages] = {"特异地形", "夜王"};
// layout (1920 x 1080 canvas)
constexpr float kTabW = 168, kTabGap = 20, kTabX = 960 - (float(OddsUI::kPages) * kTabW + (OddsUI::kPages - 1) * kTabGap) * .5f;
constexpr float kTabY = 18, kTabH = 108, kTabWordY = 80, kTabFootY = 132;
constexpr float kCardW = 270, kCardGap = 18, kCardX = 960 - (kKinds * kCardW + (kKinds - 1) * kCardGap) * .5f, kCardY = 222, kCardH = 470;
constexpr float kRowW = kKinds * kCardW + (kKinds - 1) * kCardGap;
constexpr float kArtIn = 12, kArtW = kCardW - 2 * kArtIn, kArtH = kArtW * 1.25f;   // TR_MAPS cells are 256 x 320
constexpr float kLordW = 158, kLordGap = (kRowW - kPlain * kLordW) / (kPlain - 1), kLordArtW = kLordW - 2 * kArtIn;   // the same row, ten cards (fewer: centred)
constexpr float kMedal = 112;
// the 夜王 page: a column per lord, its name over two cells (夜王, 永夜之王) as tall as the terrain cards together
constexpr float kNameY = 172, kCellH = 230, kCellGap = 10, kCellArtH = 156;
constexpr float CellY(int r) { return kCardY + r * (kCellH + kCellGap); }
constexpr float kColBot = kCardY + 2 * kCellH + kCellGap;
constexpr float kRowY = 796, kChipX = kCardX + 176, kChipW = 150, kChipH = 54, kChipGap = 14;
constexpr float kFooterY = 1010;
constexpr Rgb kGold = {250, 214, 130}, kLitEdge = {255, 226, 160};

void Hair(float x, float y, float w, ImU32 c) {
    const ImU32 c0 = c & 0x00FFFFFF;
    const float m = std::min(80.f, w * .25f);
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + m, y + 1), c0, c, c, c0);
    Rect(x + m, y, x + w - m, y + 1, c);
    g.dl->AddRectFilledMultiColor(g.P(x + w - m, y), g.P(x + w, y + 1), c, c0, c0, c);
}
void TabCursor(float x, float w, float a) {   // the native tab light at the tab's foot
    const float ww = w + 36, k = ww / 408;
    Img("MENU_In_Cursor_00", x - 18, kTabFootY - 138 * k, ww, 166 * k, Tint(255, 255, 255, .9f * a));
}
float KeyCap(ImFont* f, const char* key, float x, float cy, float a, float px = 16) {
    const float w = std::max(TextW(f, px, key) + 16, px + 10), h = px + 10;
    g.dl->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * g.s);
    g.dl->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .55f * a), 4 * g.s, 0, 1.3f * g.s);
    TextMid(f, px, x + w / 2, cy, Alpha(C_TEXT, .9f * a), key, .5f);
    return w;
}
void Outline(float x, float y, float w, float h, ImU32 c, float t) { g.dl->AddRect(g.P(x, y), g.P(x + w, y + h), c, 0, 0, t * g.s); }
void Bezel(float x, float y, float w, float h, ImU32 col) {
    constexpr float k = .62f, o = 19 * k;
    Img9("MENU_In_Cursor_03", x - o, y - o, w + 2 * o, h + 2 * o, col, 26, k);
}
void LitFrame(float x, float y, float w, float h, ImU32 col) {
    constexpr float k = .62f, o = 18 * k;
    Img9("MENU_In_Cursor_05", x - o, y - o, w + 2 * o, h + 2 * o, col, 28, k);
}
void Halo(float x, float y, float w, float h, Rgb c, float a, float reach = 12, int steps = 8) {
    if (a <= 0) return;
    for (int i = steps; i >= 1; --i) {
        const float o = reach * i / steps, f = 1 - float(i) / (steps + 1);
        Outline(x - o, y - o, w + 2 * o, h + 2 * o, Col(c, .2f * f * f * a), reach / steps + 1);
    }
}
void Corners(float x, float y, float w, float h, float len, ImU32 c, float t) {
    const float x1 = x + w, y1 = y + h;
    Line(x, y, x + len, y, c, t); Line(x, y, x, y + len, c, t);
    Line(x1, y, x1 - len, y, c, t); Line(x1, y, x1, y + len, c, t);
    Line(x, y1, x + len, y1, c, t); Line(x, y1, x, y1 - len, c, t);
    Line(x1, y1, x1 - len, y1, c, t); Line(x1, y1, x1, y1 - len, c, t);
}
void FocusFrame(float x, float y, float w, float h, float t, float a) {   // the keys' cursor, as the 遗物 page's
    const float p = .5f + .5f * std::sin(t * 4.2f);
    constexpr Rgb kCool = {206, 222, 255};
    Halo(x - 6, y - 6, w + 12, h + 12, kCool, (2.4f + 1.1f * p) * a, 22, 10);
    LitFrame(x - 6, y - 6, w + 12, h + 12, Tint(255, 255, 255, (.85f + .15f * p) * a));
    Outline(x - 1, y - 1, w + 2, h + 2, Tint(255, 255, 255, (.75f + .25f * p) * a), 2);
    Corners(x - 9, y - 9, w + 18, h + 18, 16, Tint(255, 255, 255, a), 3);
}
void Rhomb(float cx, float cy, float r, ImU32 fill, ImU32 edge, float t) {
    const ImVec2 p0 = g.P(cx, cy - r), p1 = g.P(cx + r, cy), p2 = g.P(cx, cy + r), p3 = g.P(cx - r, cy);
    g.dl->AddQuadFilled(p0, p1, p2, p3, fill);
    if (t > 0) g.dl->AddQuad(p0, p1, p2, p3, edge, t * g.s);
}
void Check(float x, float y, float s, ImU32 c) { Line(x, y, x + s * .35f, y + s * .35f, c, 2.4f); Line(x + s * .35f, y + s * .35f, x + s, y - s * .45f, c, 2.4f); }
void ImgFadeH(const char* name, float x, float y, float w, float h, ImU32 col, float fade) {   // the menu row, faded at both ends
    const Sprite& t = g.sp->Get(name);
    if (!t || w <= 0) return;
    fade = std::min(fade, w * .5f);
    const float xs[4] = {x, x + fade, x + w - fade, x + w};
    const ImU32 c0 = col & ~IM_COL32_A_MASK, cs[4] = {c0, col, col, c0};
    ImDrawList* dl = g.dl;
    dl->PushTexture(t.tex);
    dl->PrimReserve(18, 8);
    const unsigned base = dl->_VtxCurrentIdx;
    for (int i = 0; i < 4; ++i) {
        const float u = (xs[i] - x) / w;
        dl->PrimWriteVtx(g.P(xs[i], y), {u, 0}, cs[i]);
        dl->PrimWriteVtx(g.P(xs[i], y + h), {u, 1}, cs[i]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned v = base + 2 * i;
        for (unsigned d : {0u, 2u, 3u, 0u, 3u, 1u}) dl->PrimWriteIdx(ImDrawIdx(v + d));
    }
    dl->PopTexture();
}
struct Nudge {
    ImVec2 d;
    Nudge(float dx, float dy) : d{dx * g.s, dy * g.s} { g.off.x += d.x; g.off.y += d.y; }
    ~Nudge() { g.off.x -= d.x; g.off.y -= d.y; }
};
// a cell of a sprite sheet laid out in one row of n
void Cell(const char* sheet, int i, int n, float vTop, float vBot, float x, float y, float w, float h, ImU32 col) {
    const Sprite& t = g.sp->Get(sheet);
    if (!t) { Rect(x, y, x + w, y + h, Tint(40, 38, 46, ((col >> 24) & 0xFF) / 255.f)); return; }
    const float iu = .5f / t.w, iv = .5f / t.h;
    Img(sheet, x, y, w, h, col, {i / float(n) + iu, vTop + iv}, {(i + 1) / float(n) - iu, vBot - iv});
}
// TR_MAPS: 6 cells (the cards' order) of 256 x 320, the coloured row over the grey one
void MapArt(int k, bool grey, float x, float y, float w, float h, ImU32 col) { Cell("TR_MAPS", k, kKinds, grey ? .5f : 0, grey ? 1 : .5f, x, y, w, h, col); }
std::string Pct(double p) {
    char b[16];
    if (p > 0 && p < .005) return "<1%";
    sprintf_s(b, "%.0f%%", p * 100);
    return b;
}
float CardX(int k) { return kCardX + k * (kCardW + kCardGap); }
float LordX(int i, int n) { return 960 - (n * kLordW + (n - 1) * kLordGap) * .5f + i * (kLordW + kLordGap); }
float ChipX(int t) { return kChipX + t * (kChipW + kChipGap); }
}  // namespace

float OddsUI::TabX(int p) { return kTabX + p * (kTabW + kTabGap); }

void OddsUI::Open() {
    if (visible_ && !closing_) return;
    visible_ = true; closing_ = false; openT_ = 0;
    Home(); keys_ = false;
    tabFrom_ = TabX(page_); tabT_ = tabFade_ = 1;
    SnapLit();
    Emit(AbyssUiCue::PanelOpen);
}
void OddsUI::Close() {
    if (!closing_) Emit(AbyssUiCue::PanelClose);
    closing_ = true;
}
void OddsUI::SnapLit() {
    for (int k = 0; k < kKinds; ++k) lit_[k] = terrain.on & Bit(kKindTerrain[k]) ? 1.f : 0.f;
    double p[kSlots];
    terrain::Shares(draw, terrain.on, terrain.tier, p);
    for (int t = 0; t < kSlots; ++t) shown_[t] = float(p[t]);
    double q[kLords];
    lords::Shares(lordDraw, lords, q);
    for (int i = 0; i < kLords; ++i) { shownL_[i] = float(q[i]); litL_[i] = lords::Weight(lordDraw, lords, i) > 0 ? 1.f : 0.f; }
    selX_ = -1;
}
// as the 遗物 page: the backdrop first, the header coming down, then the page rising; out in the other order
OddsUI::Fade OddsUI::Layers() const {
    if (!closing_) {
        auto in = [&](float from, float len) { return Ease((openT_ - from) / len); };
        const float b = Clamp01(openT_ / .55f);
        return {b * b * (3 - 2 * b), in(.18f, .62f), in(.3f, .7f)};
    }
    const float c = 1 - openT_;
    auto out = [&](float from, float len) { const float x = Clamp01((c - from) / len); return 1 - x * x * (3 - 2 * x); };
    return {out(.3f, .7f), out(.1f, .55f), out(0, .55f)};
}

void OddsUI::SwitchPage(int p) {
    if (p == page_) return;
    tabDir_ = p > page_ ? 1 : -1;
    tabFrom_ = TabX(page_);   // the light slides from the old tab
    page_ = p; tabT_ = 0; tabFade_ = 0;
    Home(); selX_ = -1;
    Emit(AbyssUiCue::PageSwitch);
}
void OddsUI::Toggle(int k) {
    terrain.on ^= Bit(kKindTerrain[k]);
    pop_[k] = 1;
    Emit(terrain.on & Bit(kKindTerrain[k]) ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
    if (onChange) onChange();
}
void OddsUI::SetTier(int t) {
    if (terrain.tier == t) return;
    terrain.tier = uint8_t(t);
    Emit(AbyssUiCue::Confirm);
    if (onChange) onChange();
}
void OddsUI::Select(int e) {
    if (e < 0 || e == sel_) return;
    sel_ = e;
    Emit(AbyssUiCue::Navigate);
}
void OddsUI::SetLevel(int lv) {
    const int e = sel_;
    if (lords.level[e] == lv) return;
    if (lv == lords::Off && !lords::OthersOn(lordDraw, lords, e)) { deny_ = 1; Emit(AbyssUiCue::Cancel); return; }   // something must be left to draw
    lords.level[e] = uint8_t(lv);
    pop_[e] = 1;
    Emit(lv == lords::Off ? AbyssUiCue::Cancel : AbyssUiCue::Confirm);
    if (onChange) onChange();
}

void OddsUI::Input(const UiInput& in) {
    if (in.back) { Close(); return; }
    if (in.up || in.down || in.left || in.right || in.confirm || in.catPrev || in.catNext) pad_ = in.padActive;   // Navigation switches to the active input device, as in relic_ui.
    if (in.padActive) pad_ = true;
    else if (in.mouseMoved) pad_ = false;
    const bool L = LordPage();
    const int chipRow = ChipRow();
    // the mouse: what it is over
    hoverCard_ = hoverChip_ = hoverTab_ = -1; hoverRow_ = 0;
    for (int k = 0; k < Cards(); ++k) {
        if (!L) { if (Hit(mouse_, CardX(k), kCardY, kCardW, kCardH)) hoverCard_ = k; continue; }
        for (int r = 0; r < 2; ++r)
            if (Entry(r, k) >= 0 && Hit(mouse_, LordX(k, kPlain), CellY(r), kLordW, kCellH)) { hoverCard_ = k; hoverRow_ = r; }
    }
    for (int t = 0; t < Chips(); ++t) if (Hit(mouse_, ChipX(t), kRowY - kChipH / 2, kChipW, kChipH)) hoverChip_ = t;
    for (int p = 0; p < kPages; ++p) if (Hit(mouse_, TabX(p), kTabY, kTabW, kTabH)) hoverTab_ = p;
    if (in.mouseMoved && (hoverCard_ >= 0 || hoverChip_ >= 0)) {
        keys_ = false;
        if (hoverCard_ >= 0) { row_ = hoverRow_; col_ = hoverCard_; } else { row_ = chipRow; col_ = hoverChip_; }
    }
    if (in.click) {
        if (hoverTab_ >= 0) SwitchPage(hoverTab_);
        else if (hoverCard_ >= 0) { if (L) Select(Entry(hoverRow_, hoverCard_)); else Toggle(hoverCard_); }
        else if (hoverChip_ >= 0) { if (L) SetLevel(hoverChip_); else SetTier(hoverChip_); }
        return;
    }
    const int step = int(in.catNext) - int(in.catPrev);
    if (step) { SwitchPage((page_ + kPages + step) % kPages); return; }
    const int cur = L ? int(lords.level[sel_]) : int(terrain.tier);   // the chip that is picked
    if (in.left || in.right) {
        keys_ = true;
        const int d = in.right ? 1 : -1;
        int c = col_;
        if (row_ == chipRow) c = std::clamp(col_ + d, 0, Chips() - 1);
        else if (!L) c = std::clamp(col_ + d, 0, Cards() - 1);
        else for (int k = col_ + d; k >= 0 && k < Cards(); k += d) if (Entry(row_, k) >= 0) { c = k; break; }   // 永夜之王: past the lords without one
        if (c != col_) { col_ = c; Emit(AbyssUiCue::Navigate); }
        if (row_ < chipRow && L) sel_ = Entry(row_, col_);
        if (row_ == chipRow) {   // the chips: one is always picked, the cursor picks it
            if (L) { SetLevel(col_); col_ = lords.level[sel_]; } else SetTier(col_);
        }
    }
    if (in.up || in.down) {
        keys_ = true;
        int r = std::clamp(row_ + (in.down ? 1 : -1), 0, chipRow);
        if (L && r == 1 && row_ == 0 && Entry(1, col_) < 0) r = chipRow;   // no 永夜之王 under this one
        if (r != row_) {
            const int from = row_;
            row_ = r;
            if (r == chipRow) col_ = cur;
            else if (L) { if (from == chipRow) Home(); sel_ = Entry(row_, col_); }
            else col_ = std::clamp(int(std::lround(col_ * (kKinds - 1) / float(kTiers - 1))), 0, kKinds - 1);
            Emit(AbyssUiCue::Navigate);
        }
    }
    if (in.confirm) {
        keys_ = true;
        if (row_ < chipRow) {
            if (!L) Toggle(col_);
            else { Select(Entry(row_, col_)); row_ = chipRow; col_ = lords.level[sel_]; Emit(AbyssUiCue::Navigate); }   // A on a lord: down to its chips
        } else if (L) { SetLevel(col_); col_ = lords.level[sel_]; }
        else SetTier(col_);
    }
}

void OddsUI::Frame(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!visible_) return;
    dt = std::min(dt, .1f); time_ += dt;
    openT_ = std::clamp(openT_ + std::min(dt, 1.f / 30) * (closing_ ? -1 / .26f : 1 / .4f), 0.f, 1.f);
    if (closing_ && openT_ <= 0) { visible_ = closing_ = false; return; }
    tabT_ += dt; tabFade_ += dt;
    Begin(dl, sp_, screen);
    mouse_ = ToVirtual(raw.mouse);
    if (!closing_) Input(raw);
    // eased: the cards' on-ness and the numbers (they roll to the new value)
    const float kE = std::min(1.f, dt * 12), kL = std::min(1.f, dt * 10);
    double p[kSlots];
    terrain::Shares(draw, terrain.on, terrain.tier, p);
    for (int t = 0; t < kSlots; ++t) shown_[t] += (float(p[t]) - shown_[t]) * kE;
    for (int k = 0; k < kKinds; ++k) lit_[k] += ((terrain.on & Bit(kKindTerrain[k]) ? 1.f : 0.f) - lit_[k]) * kL;
    double q[kLords];
    lords::Shares(lordDraw, lords, q);
    for (int i = 0; i < kLords; ++i) {
        shownL_[i] += (float(q[i]) - shownL_[i]) * kE;
        litL_[i] += ((lords::Weight(lordDraw, lords, i) > 0 ? 1.f : 0.f) - litL_[i]) * kL;
    }
    const float selWant = LordX(lords::Lord(sel_), kPlain) + kLordW * .5f;
    selX_ = selX_ < 0 ? selWant : selX_ + (selWant - selX_) * std::min(1.f, dt * 16);
    for (float& f : pop_) f = std::max(0.f, f - dt / .45f);
    deny_ = std::max(0.f, deny_ - dt / .4f);
    const Fade F = Layers();
    DrawBackground(F.back);
    DrawHeader(F.head);
    {
        const float fa = Ease(tabFade_ / .2f) * F.body;
        const Nudge slide(tabDir_ * 28 * (1 - Ease(tabFade_ / .26f)), 18 * (1 - F.body));
        if (LordPage()) { DrawLords(fa); DrawLevels(fa); }
        else { DrawTerrain(fa); DrawTier(fa); }
    }
    DrawFooter(F.body);
}

void OddsUI::DrawBackground(float a) {
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, a));
    Img("ETERNAL_BACKGROUND", 0, 0, kW, kH, Tint(255, 255, 255, a));
    Rect(96, 128, 1812, 994, Tint(1, 2, 8, .18f * a));
}

void OddsUI::DrawHeader(float a) {
    const float slide = (1 - a) * -20;
    Img("ETERNAL_TITLE_VEIL", 70, -6 + slide, 500, 145, Tint(255, 255, 255, .55f * a));
    Text(bold_, 44, 122, 42 + slide, Alpha(C_TEXT, a), "出征设置");
    Hair(100, 132, 1720, Tint(200, 190, 235, .34f * a));
    const float target = TabX(page_);
    const float tx = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    if (tabT_ >= .18f) tabFrom_ = target;
    TabCursor(tx, kTabW, a);
    for (int p = 0; p < kPages; ++p) {
        const float x = TabX(p), cx = x + kTabW * .5f;
        const float near_ = std::max(Clamp01(1 - std::abs(tx - x) / (kTabW + kTabGap)), hoverTab_ == p ? .6f : 0.f);
        TextMid(bold_, 30, cx, kTabWordY + slide, Col(Mix({140, 136, 128}, {240, 234, 218}, near_), a), kPageName[p], .5f);
    }
    const char* kl = pad_ ? padname::Key("LT", false) : "Z";
    const char* kr = pad_ ? padname::Key("RT", false) : "C";
    const float cy = kTabWordY + slide;
    KeyCap(bold_, kl, kTabX - 18 - std::max(TextW(bold_, 16, kl) + 16, 26.f), cy, .7f * a);
    KeyCap(bold_, kr, TabX(kPages - 1) + kTabW + 18, cy, .7f * a);
}

void OddsUI::DrawTerrain(float a) {
    for (int k = 0; k < kKinds; ++k) {
        const float x = CardX(k), y = kCardY, w = kCardW, h = kCardH, cx = x + w * .5f;
        const float l = lit_[k];
        const bool hov = hoverCard_ == k && !keys_;
        const bool focus = keys_ && row_ == 0 && col_ == k;
        Rect(x, y, x + w, y + h, Tint(9, 8, 15, (.62f + .2f * l) * a));
        const float glow = (.05f + .17f * l + (hov ? .06f : 0)) * a;
        g.dl->AddRectFilledMultiColor(g.P(x, y + h * .5f), g.P(x + w, y + h), Col(kGold, 0), Col(kGold, 0), Col(kGold, glow), Col(kGold, glow));
        // the map: coloured when on, grey and darker when off
        const float ax = x + kArtIn, ay = y + kArtIn;
        if (l < 1) MapArt(k, true, ax, ay, kArtW, kArtH, Tint(255, 255, 255, (1 - l) * (hov ? .8f : .62f) * a));
        if (l > 0) MapArt(k, false, ax, ay, kArtW, kArtH, Tint(255, 255, 255, l * a));
        g.dl->AddRectFilledMultiColor(g.P(ax, ay + kArtH * .62f), g.P(ax + kArtW, ay + kArtH), Tint(9, 8, 15, 0), Tint(9, 8, 15, 0),
                                      Tint(9, 8, 15, .7f * a), Tint(9, 8, 15, .7f * a));
        Outline(ax, ay, kArtW, kArtH, Tint(0, 0, 0, .55f * a), 1.5f);
        // the frame: the lit one when on
        if (l < 1) Bezel(x, y, w, h, Col(kGold, (hov ? .55f : .22f) * (1 - l) * a));
        if (l > 0) LitFrame(x, y, w, h, Col(Mix(kGold, {255, 255, 255}, .3f), .95f * l * a));
        if (pop_[k] > 0) Halo(x, y, w, h, kLitEdge, pop_[k] * pop_[k] * 3 * a, 16, 8);
        // on: a gold diamond with a tick in the map's corner
        if (l > .02f) {
            const float bx = ax + kArtW - 22, by = ay + 22;
            Rhomb(bx, by, 15 * (.6f + .4f * l), Tint(22, 16, 10, .92f * l * a), Col(kLitEdge, l * a), 1.6f);
            Check(bx - 6.5f, by + .5f, 13, Col({255, 242, 208}, l * a));
        }
        const float nameY = ay + kArtH + 34;
        TextMid(bold_, terrain::kKindName[k][0] == '\xE2' ? 21.f : 24.f, cx, nameY, Col(Mix({150, 146, 136}, {244, 236, 216}, l), a), terrain::kKindName[k], .5f);
        const float pY = nameY + 56;
        const float pc = shown_[kKindTerrain[k]];
        if (l > .5f) TextMid(bold_, 34, cx, pY, Col(kGold, (l - .5f) * 2 * a), Pct(pc).c_str(), .5f);
        else TextMid(body_, 22, cx, pY, Alpha(C_DIM, (1 - l * 2) * .8f * a), "关闭", .5f);
        if (focus) FocusFrame(x, y, w, h, time_, a);
    }
}

void OddsUI::DrawTier(float a) {
    Hair(kCardX, kRowY - 52, kRowW, Tint(200, 190, 230, .3f * a));
    TextMid(bold_, 24, kCardX + 4, kRowY, Alpha(C_TEXT, a), "出现概率");
    for (int t = 0; t < kTiers; ++t) {
        const float x = ChipX(t), y = kRowY - kChipH / 2;
        const bool on = terrain.tier == t, hov = hoverChip_ == t && !keys_, focus = keys_ && row_ == 1 && col_ == t;
        ImgFadeH("MENU_In_bg_31", x - 24, y, kChipW + 48, kChipH, Tint(255, 255, 255, a), 60);
        Img(on ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x, y, kChipW, kChipH, Tint(255, 255, 255, (on ? 1.f : hov ? .85f : .6f) * a));
        if (on) Img("MENU_In_Line_00", x + 10, y + kChipH - 3, kChipW - 20, 2, Tint(236, 210, 150, .8f * a));
        TextMid(bold_, 22, x + kChipW * .5f, kRowY, on ? Col(kGold, a) : Alpha(C_TEXT, (hov ? .95f : .7f) * a), terrain::kTierName[t], .5f);
        if (focus) FocusFrame(x, y, kChipW, kChipH, time_, a);
    }
    // the usual map: what is left
    const float right = kCardX + kRowW;
    const std::string u = Pct(shown_[0]);
    TextMid(bold_, 30, right, kRowY, Alpha(C_TEXT, .9f * a), u.c_str(), 1);
    TextMid(body_, 22, right - TextW(bold_, 30, u.c_str()) - 14, kRowY + 1, Alpha(C_DIM, a), "普通地图", 1);
}

void OddsUI::DrawLords(float a) {
    for (int i = 0; i < kPlain; ++i) {
        const float cx = LordX(i, kPlain) + kLordW * .5f;
        const float l = std::max(litL_[i], Entry(1, i) >= 0 ? litL_[Entry(1, i)] : 0.f);
        TextMid(bold_, 22, cx, kNameY, Col(Mix({150, 146, 136}, {244, 236, 216}, l), a), lords::kName[i], .5f);
        TextMid(body_, 16, cx, kNameY + 26, Alpha(C_DIM, (.55f + .3f * l) * a), lords::kTitle[i], .5f);
        DrawLordCell(i, 0, a);
        DrawLordCell(i, 1, a);
    }
}

// one cell: the expedition's backdrop (purple under a 永夜之王), the game's round portrait, four marks for the level, the chance
void OddsUI::DrawLordCell(int lord, int r, float a) {
    const int e = Entry(r, lord);
    const float x = LordX(lord, kPlain), y = CellY(r), w = kLordW, h = kCellH, cx = x + w * .5f;
    if (e < 0) {   // 布德奇冥 / 史柴格斯: no 永夜之王
        Rect(x, y, x + w, y + h, Tint(9, 8, 15, .32f * a));
        Bezel(x, y, w, h, Col(kGold, .08f * a));
        return;
    }
    const float l = litL_[e];
    const bool can = lordDraw.Can(e);
    const bool hov = hoverCard_ == lord && hoverRow_ == r && !keys_, picked = sel_ == e;
    const bool focus = keys_ && row_ == r && col_ == lord;
    Rect(x, y, x + w, y + h, Tint(9, 8, 15, (.62f + .2f * l) * a));
    const float glow = (.05f + .17f * l + (hov || picked ? .06f : 0)) * a;
    g.dl->AddRectFilledMultiColor(g.P(x, y + h * .5f), g.P(x + w, y + h), Col(kGold, 0), Col(kGold, 0), Col(kGold, glow), Col(kGold, glow));
    const float ax = x + kArtIn, ay = y + kArtIn, aw = kLordArtW, ah = kCellArtH;
    {   // the backdrop's middle (cells are 128 x 284)
        const Sprite& t = g.sp->Get("LR_BACKS");
        const float k = (.22f + .78f * l) * (hov && l < 1 ? 1.2f : 1.f) * a;
        const ImU32 tint = r ? Col({150, 118, 214}, k) : Tint(255, 255, 255, k);
        if (t) {
            const float span = ah / aw * 128.f / 284.f, v0 = .46f - span * .5f, iu = .5f / t.w;
            Img("LR_BACKS", ax, ay, aw, ah, tint, {lord / float(kPlain) + iu, v0}, {(lord + 1) / float(kPlain) - iu, v0 + span});
        } else Rect(ax, ay, ax + aw, ay + ah, Tint(40, 38, 46, a));
    }
    g.dl->AddRectFilledMultiColor(g.P(ax, ay + ah * .5f), g.P(ax + aw, ay + ah), Tint(9, 8, 15, 0), Tint(9, 8, 15, 0),
                                  Tint(9, 8, 15, .78f * a), Tint(9, 8, 15, .78f * a));
    const float my = ay + ah * .45f;
    {   // a soft dark ring so the portrait sits on the colour
        const ImVec2 c = g.P(cx, my);
        for (int i = 0; i < 6; ++i) g.dl->AddCircle(c, (kMedal * .5f + 2 + i * 2.2f) * g.s, Tint(0, 0, 0, (.16f - i * .025f) * a), 64, 2.4f * g.s);
    }
    const float mk = .38f + .62f * l;
    Cell("LR_MEDALS", e, kLords, 0, 1, cx - kMedal * .5f, my - kMedal * .5f, kMedal, kMedal, Col(Mix({150, 150, 164}, {255, 255, 255}, l), mk * a));
    Outline(ax, ay, aw, ah, Tint(0, 0, 0, .55f * a), 1.5f);
    const int lv = lords.level[e];   // the level: four marks under the portrait (默认 = two)
    if (can && lv > lords::Off)
        for (int s = 0; s < kLevels - 1; ++s) {
            const float px = cx + (s - 1.5f) * 18, py = ay + ah - 13;
            const bool fill = s < lv;
            Rhomb(px, py, 6, fill ? Col(kGold, .95f * l * a) : Tint(16, 14, 22, .8f * a), fill ? Col(kLitEdge, l * a) : Col(kGold, .45f * a), 1.2f);
        }
    // the frame: the lit one when on; the picked one brighter
    if (l < 1) Bezel(x, y, w, h, Col(kGold, (hov || picked ? .55f : .22f) * (1 - l) * a));
    if (l > 0) LitFrame(x, y, w, h, Col(Mix(kGold, {255, 255, 255}, picked ? .55f : .3f), (picked ? 1.f : .8f) * l * a));
    if (picked) Halo(x, y, w, h, kLitEdge, 1.4f * a, 14, 7);
    if (pop_[e] > 0) Halo(x, y, w, h, kLitEdge, pop_[e] * pop_[e] * 3 * a, 16, 8);
    const float pY = ay + ah + (y + h - ay - ah) * .5f;
    if (!can) TextMid(body_, 20, cx, pY, Alpha(C_DIM, .8f * a), "未拥有", .5f);
    else if (l > .5f) TextMid(bold_, 30, cx, pY, Col(kGold, (l - .5f) * 2 * a), Pct(shownL_[e]).c_str(), .5f);
    else TextMid(body_, 20, cx, pY, Alpha(C_DIM, (1 - l * 2) * .8f * a), "关闭", .5f);
    if (focus) FocusFrame(x, y, w, h, time_, a);
}

void OddsUI::DrawLevels(float a) {
    const float hy = kRowY - 52;
    Hair(kCardX, hy, kRowW, Tint(200, 190, 230, .3f * a));
    // the marker on the line under the picked lord: the chips are its
    Line(selX_, kColBot + 6, selX_, hy - 9, Col(kGold, .35f * a), 1.2f);
    Rhomb(selX_, hy, 8, Tint(22, 16, 10, .95f * a), Col(kLitEdge, a), 1.6f);
    const char* name = lords::kName[lords::Lord(sel_)];
    if (sel_ >= kPlain) {
        TextMid(body_, 17, kCardX + 4, kRowY - 15, Col({196, 170, 240}, .9f * a), "永夜之王");
        TextMid(bold_, 24, kCardX + 4, kRowY + 12, Col(kGold, a), name);
    } else TextMid(bold_, 24, kCardX + 4, kRowY, Col(kGold, a), name);
    const int cur = lords.level[sel_];
    for (int t = 0; t < kLevels; ++t) {
        const float shake = t == lords::Off && deny_ > 0 ? std::sin(deny_ * 40) * 7 * deny_ : 0;
        const float x = ChipX(t) + shake, y = kRowY - kChipH / 2;
        const bool on = cur == t, hov = hoverChip_ == t && !keys_, focus = keys_ && row_ == ChipRow() && col_ == t;
        ImgFadeH("MENU_In_bg_31", x - 24, y, kChipW + 48, kChipH, Tint(255, 255, 255, a), 60);
        Img(on ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x, y, kChipW, kChipH, Tint(255, 255, 255, (on ? 1.f : hov ? .85f : .6f) * a));
        if (on) Img("MENU_In_Line_00", x + 10, y + kChipH - 3, kChipW - 20, 2, Tint(236, 210, 150, .8f * a));
        const ImU32 tc = deny_ > 0 && t == lords::Off ? Col(Mix({236, 120, 100}, {200, 196, 186}, 1 - deny_), a)
                         : on ? Col(kGold, a) : Alpha(C_TEXT, (hov ? .95f : .7f) * a);
        TextMid(bold_, 22, x + kChipW * .5f, kRowY, tc, lords::kLevelName[t], .5f);
        if (focus) FocusFrame(x, y, kChipW, kChipH, time_, a);
    }
}

void OddsUI::DrawFooter(float a) {
    const bool chips = row_ == ChipRow() && keys_;
    const char* t = LordPage()
        ? (pad_ ? "方向键 选择　A 出现概率　LT / RT 切换　B 返回"
                : chips ? "← → 出现概率　↑ 选择　Z / C 切换　Q 返回" : "点击 / 方向键 选择　Enter 出现概率　Z / C 切换　Q 返回")
        : (pad_ ? "方向键 选择　A 开启／关闭　LT / RT 切换　B 返回"
                : chips ? "← → 出现概率　↑ 地形　Z / C 切换　Q 返回" : "点击 / Enter 开启／关闭　↓ 出现概率　Z / C 切换　Q 返回");
    Text(body_, 22, 116, kFooterY, Alpha(C_TEXT, .78f * a), t);
}
