#include <windows.h>
#include "relic_ui.h"
#include "ui_draw.h"
#include "ui_guide_draw.h"   //  新手引导
#include "text_size_corner.h"
#include "gfx_dx12.h"
#include "pad_names.h"
#include "yongye_ui.h"
#include "tree_share.h"
#include "name_text.h"
#include "favor_text.h"
#include "ability_values.h"   //  记录's numbers
#include "must_room.h"
#include <algorithm>
#include <array>
#include <map>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

using namespace uidraw;
using namespace relic;

namespace {

// ---- layout (1920 x 1080)
// the five pages
// as the game's own lit / dim glyphs (RL_GLYPHS) over their words, centred in the title row (their keys at both ends); the
// 装备 page's 角色 heads the left side under the rule, the list's actions (glyph, words, key) head the right side
constexpr int kTabs = 6;   // + 方案 (id 5, shown before 设置)
constexpr int kTabOrder[kTabs] = {0, 1, 2, 3, 5, 4};
int TabPos(int id) { for (int p = 0; p < kTabs; ++p) if (kTabOrder[p] == id) return p; return 0; }
constexpr float kTabW = 124, kTabGap = 12, kTabX = 960 - (kTabs * kTabW + (kTabs - 1) * kTabGap) * .5f;
constexpr float kTabY = 18, kTabH = 108, kTabIconY = 58, kTabWordY = 106, kTabFootY = 132;   // the tab light's rule on the header hair (y 132)
constexpr float kLeftX = 110, kLeftW = 880, kLeftR = kLeftX + kLeftW;
constexpr float kHeroX = kLeftX, kHeroY = 148, kHeroW = 310, kHeroH = 50, kHeroHit = 72;   // 角色: [ ◀ emblem name ▶ ] (the ends click)
float TabWOf(int) { return kTabW; }
constexpr float kVesselY = 244, kVesselH = 72, kVesselGap = 10, kVesselW = (kLeftW - 4 * kVesselGap) / 5;
// 核心遗物 on the left, six sockets (2 x 3) beside it: big icons
constexpr float kCoreSW = 124, kCoreSH = kCoreSW * 278 / 245, kCoreSX = 140, kCoreSY = 386;
constexpr float kSlotW = 100, kSlotH = kSlotW * 278 / 245, kSlotX0 = 424, kSlotStep = 168;
constexpr float kSlotRowY[2] = {344, 472};
constexpr float kSumY = 604, kFooterY = 1010;
// right: toolbar, condition chips, the icon grid, the detail box
constexpr float kListX = 1090, kListW = 720, kListR = kListX + kListW;
constexpr float kBarY = 150, kBarH = 44, kChipY = 232, kChipH = 34;
constexpr float kGridY = 284;
constexpr int kCols = 6, kRowsVisible = 4;
constexpr float kCell = 88, kCellH = kCell * 278 / 245, kColStep = (kListW - kCell) / (kCols - 1), kRowStep = 108;
constexpr float kDetY = 730, kDetH = 256;
constexpr float kFavX = kListR - 120, kFavY = kDetY + kDetH - 64, kFavW = 80, kFavH = 36;
// overlays (筛选, the line list): over the right side
constexpr float kPickX = 1060, kPickY = 236, kPickW = 770, kPickH = 754, kPickRowH = 48;
constexpr float kFRowY = kPickY + 96, kFRowH = 70, kFOptX = kPickX + 176;
constexpr int kFRows = 4;   // 颜色 品阶 其他 词条 (+ the button row)
// 核心遗物 view
// 7 engines in a strip of 5 places that slides (wheel / the side arrows / the chosen one kept in view)
constexpr int kEngShown = 5, kEngLast = kEngineCount > kEngShown ? kEngineCount - kEngShown : 0;
constexpr float kEngY = 240, kEngH = 184, kEngGap = 12, kEngW = (kListW - (kEngShown - 1) * kEngGap) / kEngShown, kEngStep = kEngW + kEngGap;
constexpr float kEngArrowW = 34;   // the arrows' hit width beside the strip
constexpr float kCopyY = 600, kCopyRowH = 92;   // three 调律 at the usual line gap
constexpr float kCopyFavX = kListR - 28;   // a row's 喜爱 star (卖出: its tick)
constexpr int kCopyRows = 4;
// 强化
constexpr float kNodeY = 432, kNodeR = 24, kNodeX0 = 196, kNodeStep = 142;
constexpr float kCmpY = 538, kCmpRowH = 62;
constexpr float kUpBtnX = 790, kUpBtnY = 744, kUpBtnW = 200, kUpBtnH = 56;
constexpr float kRcBtnX = kUpBtnX - kUpBtnW - 20;   // 重铸, left of 强化
// 抽取 (the whole page): chances + 保底 left, the altar in the middle, 记录 right; the reveal over all of it
// 抽取: the murk well in the middle, 定向 + the chances on the left, 记录 on the right, the buttons under the well
constexpr float kWellX = 960, kWellY = 500, kWellR = 220;
constexpr float kDrawBtnY = 850, kDrawBtnW = 230, kDrawBtnH = 60, kDrawBtnX[2] = {960 - 250, 960 + 20};
constexpr float kSkipX = 896, kSkipY = 974, kSkipW = 128;   // 跳过动画, under the buttons
constexpr float kDirX = 130, kDirY = 290, kDirW = 520, kDirLabelW = 70, kDirRowH = 64;   // 定向
constexpr float kOddsY = 500, kAutoY = 744;   // 品阶, 自动标记 (under 定向's two rows)
constexpr float kOddsRow = 46, kOddsPity = 190;  // 品阶: the second chance, 保底 (from the first chance's row)
constexpr float kSigilY = 966;   // 兑换: 为王之证 → 暗痕, under 自动标记
constexpr float kHistX = 1440, kHistY = 300, kHistW = 370, kHistRowH = 56;
constexpr int kHistRows = 10;
// the show: the well draws the murk in and bursts, each relic flies out as a light to its place and lands
constexpr float kGather = .95f, kFlyT = .5f, kFlyGap = .12f, kLinesIn = .45f, kResY = 380, kSellChipW = 96;
// 强化: the ring closes on the relic, the flash at kUpHit, the track and the lines follow until kUpShow
constexpr float kUpHit = .32f, kUpShow = 2.0f;
// 查看: a panel down the right side over the game (its shade from kViewEdge): emblems, name, 能力值, the seven rows, the foot
constexpr float kViewX = 1176, kViewW = 690, kViewR = kViewX + kViewW, kViewEdge = 1040;
constexpr float kViewPeerY = 72, kViewPeerStep = 78, kViewNameY = 140;
constexpr float kViewStatY = 172, kViewStatH = 46, kViewStatGap = 6;
constexpr float kViewListY = 290, kViewCoreH = 100, kViewRowH = 86, kViewRowGap = 4;   // 核心遗物 row: its name and three 调律
constexpr float kViewFootY = 952;
//  选角: your 器皿 / 天赋预设 as cards where 能力值 sits
constexpr float kCardH = kViewStatH * 2 + kViewStatGap, kCardGap = 8;
// confirm dialog
constexpr float kDlgX = 600, kDlgY = 380, kDlgW = 720, kDlgH = 300;
constexpr float kSigDlgY = kDlgY - 20, kSigDlgH = 340;   // 兑换
// 结算: the 抽取 results' cards, five to a row, two rows in
// view (more scroll a row at a time); the title, the cards and 确定 stand as one block in the middle of the screen.
// a card reaches kSetCardBot below its icon's centre or as far as its lines go (a 核心遗物's 调律 in words), the rows
// kSetRowGap apart
constexpr float kSetStep = 300, kSetCardW = 268, kSetIcon = 96, kSetCardTop = 58, kSetCardBot = 206, kSetRowGap = 36;
constexpr float kSetTextDy = kSetIcon * .5f + 56;   // the first line under the 品阶 (from the icon's centre)
constexpr int kSetCols = 5, kSetRows = 2;
constexpr float kSetDy = 66;   // over the result screen: below the points banner

constexpr Rgb kColorRgb[5] = {{232, 96, 84}, {98, 152, 240}, {232, 196, 96}, {108, 204, 140}, {214, 214, 226}};
// 攻击力 减伤率 能力值 其他 特色 核心
constexpr Rgb kGroupRgb[6] = {{236, 186, 110}, {130, 180, 236}, {170, 210, 170}, {190, 176, 236}, {214, 208, 194}, {250, 214, 130}};
constexpr Rgb kCoreGold = {250, 214, 130};
constexpr Rgb kBaneRgb = {222, 150, 138};
constexpr Rgb kViolet = {185, 145, 255};
// a line's words: a 特色 with a cost (诅咒) in the cost colour, as a 核心遗物's cost; anything else as given
ImU32 LineCol(int e, ImU32 c, float a) { return e > 0 && e < eCount && kEffects[size_t(e)].bane ? Col(kBaneRgb, a) : c; }
const char* const kColorWord[4] = {"红色", "蓝色", "黄色", "绿色"};   // CL_MenuText 136026..29
const char* const kSortName[4] = {"获得顺序", "品阶", "颜色", "特色"};
const char* const kFRowName[kFRows] = {"颜色", "品阶", "其他", "词条"};
const char* const kGroupHead[5] = {"攻击力", "减伤率", "能力值", "其他", "特色"};
const char* const kTabName[kTabs] = {"装备", "强化", "抽取", "图鉴", "设置", "方案"};   // by id; kTabOrder puts 方案 before 设置
const char* const kOffName[2] = {"禁用非常规遗物", "禁用自制遗物"};   // the switches: bit 0, bit 1

void Plate(float x, float y, float w, float h, float a) {   // a quiet row (was the ETERNAL_ROW smudge)
    Rect(x, y, x + w, y + h, Tint(14, 14, 28, .62f * a));
    Rect(x, y + h - 1, x + w, y + h, Tint(190, 180, 230, .16f * a));
}
void Bezel(float x, float y, float w, float h, ImU32 col);
void Cursor(float x, float y, float w, float h, ImU32 col, float = 0) {   // the key focus = the game's focus frame
    const float a = ((col >> 24) & 0xFF) / 255.f;
    Rect(x + 10, y + 6, x + w - 10, y + h - 6, Tint(120, 132, 200, .10f * a));
    Bezel(x + 10, y + 6, w - 20, h - 12, Tint(255, 255, 255, std::min(1.f, a * 1.5f)));
}
// the 夜咒 page's mist panel (yongye_ui.cpp): ETERNAL_DIALOG soft edges + the tileable YY_FOG scrolled sideways
void FogFlow(float x, float y, float w, float h, float o, Rgb col, float edgeA, float midA, float t, float pxPerSec,
             float scale, float seed) {
    const Sprite& T = g.sp->Get("YY_FOG");
    if (!T || edgeA <= 0) return;
    const float X0 = x - o, Y0 = y - o, W = w + 2 * o, H = h + 2 * o, tw = T.w * scale, th = T.h * scale;
    const float vr = std::min(H / th, 1.f), v0 = (1 - vr) * (.5f + .5f * std::sin(t * .07f + seed));
    struct Column { float X, u; };
    Column cols[140];
    int nc = 0, seams = 0;
    const int steps = std::clamp(int(W / 26), 2, 64);
    float u = seed * .37f + t * pxPerSec / tw;
    u -= std::floor(u);
    cols[nc++] = {X0, u};
    for (int i = 1; i <= steps && nc < 136; ++i) {
        const float X = X0 + W * i / steps, Xp = cols[nc - 1].X;
        u = cols[nc - 1].u + (X - Xp) / tw;
        if (u > 1) {
            const float Xs = Xp + (1 - cols[nc - 1].u) * tw;
            cols[nc++] = {Xs, 1.f};
            cols[nc++] = {Xs, 0.f};
            ++seams;
            u -= 1;
        }
        cols[nc++] = {X, u};
    }
    const int ny = std::clamp(int(H / 26), 2, 40);
    auto smooth = [](float v) { v = std::clamp(v, 0.f, 1.f); return v * v * (3 - 2 * v); };
    auto mask = [&](float X, float Y) {
        const float d = std::min(std::min(X - x, x + w - X), std::min(Y - y, y + h - Y));
        return d >= 0 ? midA + (edgeA - midA) * (1 - smooth(d / 48.f)) : edgeA * (1 - smooth(-d / o));
    };
    ImDrawList* dl = g.dl;
    dl->PushTexture(ImTextureRef(T.tex));
    dl->PrimReserve((nc - 1 - seams) * ny * 6, nc * (ny + 1));
    const unsigned base = dl->_VtxCurrentIdx;
    for (int r = 0; r <= ny; ++r) {
        const float Y = Y0 + H * r / ny, v = v0 + vr * r / ny;
        for (int c = 0; c < nc; ++c) dl->PrimWriteVtx(g.P(cols[c].X, Y), {cols[c].u, v}, Col(col, mask(cols[c].X, Y)));
    }
    for (int r = 0; r < ny; ++r)
        for (int c = 0; c + 1 < nc; ++c) {
            if (cols[c + 1].X <= cols[c].X) continue;
            const unsigned i0 = base + r * nc + c, i1 = i0 + 1, i2 = i0 + nc + 1, i3 = i0 + nc;
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1)); dl->PrimWriteIdx(ImDrawIdx(i2));
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i2)); dl->PrimWriteIdx(ImDrawIdx(i3));
        }
    dl->PopTexture();
}
void Panel(float x, float y, float w, float h, float a, float fill);
void MistPanel(float x, float y, float w, float h, float a, Rgb, float, float = 0) {   // the game's window panel, solid (pop-ups)
    Rect(x + 6, y + 6, x + w - 6, y + h - 6, Tint(6, 6, 14, .9f * a));
    Panel(x, y, w, h, a, .96f);
}
void Rule(float x, float y, float w, float a) { Img("MENU_In_Line_00", x, y, w, 3, Tint(210, 210, 235, .55f * a)); }
//the game's own menu pieces instead of glow blobs and fog.
// MENU_In_bg_17: the window panel (double rule, corner ornaments); MENU_In_Cursor_03: the focus frame (a white rule with a
// blue glow outside it, 19 px in from the sprite's edge); MENU_In_Cursor_05: the same frame with a lit fill (buttons).
void Panel(float x, float y, float w, float h, float a, float fill) {
    Rect(x + 4, y + 4, x + w - 4, y + h - 4, Tint(8, 8, 18, .55f * fill * a));
    Img9("MENU_In_bg_17", x, y, w, h, Tint(255, 255, 255, fill * a), 60, .62f);
}
void Bezel(float x, float y, float w, float h, ImU32 col) {   // the frame's rule sits on the rect
    constexpr float k = .62f, o = 19 * k;
    Img9("MENU_In_Cursor_03", x - o, y - o, w + 2 * o, h + 2 * o, col, 26, k);
}
void LitFrame(float x, float y, float w, float h, ImU32 col) {
    constexpr float k = .62f, o = 18 * k;
    Img9("MENU_In_Cursor_05", x - o, y - o, w + 2 * o, h + 2 * o, col, 28, k);
}
// a thin rule with fading ends (section heads)
void Hair(float x, float y, float w, ImU32 c) {
    const ImU32 c0 = c & 0x00FFFFFF;
    const float m = std::min(80.f, w * .25f);
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + m, y + 1), c0, c, c, c0);
    Rect(x + m, y, x + w - m, y + 1, c);
    g.dl->AddRectFilledMultiColor(g.P(x + w - m, y), g.P(x + w, y + 1), c, c0, c0, c);
}
// a section head: the words, a small diamond before them, a hairline under
void Head(ImFont* f, float x, float y, float w, const char* s, float a) {
    Diamond(x + 6, y + 15, 4.5f, Tint(214, 200, 160, .9f * a));
    TextMid(f, 23, x + 20, y + 15, Alpha(C_TEXT, a), s);
    Hair(x, y + 38, w, Tint(200, 190, 230, .38f * a));
}
void TabCursor(float x, float w, float a, float foot = kTabFootY) {   // the native tab light: a glow over a lit rule at the tab's foot
    const float ww = w + 36, k = ww / 408;
    Img("MENU_In_Cursor_00", x - 18, foot - 138 * k, ww, 166 * k, Tint(255, 255, 255, .9f * a));
}
// RL_GLYPHS uses the game's menu glyphs, 80 px cells. Each page or action has a lit cell and a dim one.
enum GlyphId { GEquip = 0, GUpgrade = 2, GDraw = 4, GLines = 6, GSettings = 8, GFilter = 10, GSort = 12, GSell = 14,
               GSword = 16, GShield = 17, GBody = 18, GItems = 19, GPlan = 20, kGlyphCount = 22 };   // + 方案 (20 lit, 21 dim)
void Glyph(int k, float cx, float cy, float px, ImU32 col) {
    const Sprite& t = g.sp->Get("RL_GLYPHS");
    const int cells = t && t.h ? int(t.w / t.h) : 0;   // 80 px cells; an older pak has 20 (no 方案 glyph: 图鉴's stands in)
    if (k >= GPlan && cells <= GPlan) k = k - GPlan + GLines;
    if (!t || k < 0 || k >= cells) return;
    const float iu = .5f / t.w, n = float(cells);
    Img("RL_GLYPHS", cx - px * .5f, cy - px * .5f, px, px, col, {k / n + iu, 0}, {(k + 1) / n - iu, 1});
}
void GlyphLit(int k, float cx, float cy, float px, float on, float a) {   // the dim cell crossfading into the lit one
    if (on < 1) Glyph(k + 1, cx, cy, px, Tint(255, 255, 255, (1 - on) * a));
    if (on > 0) Glyph(k, cx, cy, px, Tint(255, 255, 255, on * a));
}
// a key as the 命运轮盘 shows it (AbyssUI::KeyCap): a dark cap, a light rim, the key's name
float KeyCap(ImFont* f, const char* key, float x, float cy, float a, float px = 18) {
    const float w = std::max(TextW(f, px, key) + 16, px + 10), h = px + 10;
    g.dl->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * g.s);
    g.dl->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .55f * a), 4 * g.s, 0, 1.3f * g.s);
    TextMid(f, px, x + w / 2, cy, Alpha(C_TEXT, .9f * a), key, .5f);
    return w;
}
void Arrow(float cx, float cy, float s, bool right, ImU32 c) {
    const float d = right ? s : -s;
    g.dl->AddTriangleFilled(g.P(cx + d * .6f, cy), g.P(cx - d * .4f, cy - s * .8f), g.P(cx - d * .4f, cy + s * .8f), c);
}
void Outline(float x, float y, float w, float h, ImU32 c, float t) { g.dl->AddRect(g.P(x, y), g.P(x + w, y + h), c, 0, 0, t * g.s); }
void Disc(float cx, float cy, float r, ImU32 c) { g.dl->AddCircleFilled(g.P(cx, cy), r * g.s, c, 32); }
void Ring(float cx, float cy, float r, ImU32 c, float t) { g.dl->AddCircle(g.P(cx, cy), r * g.s, c, 40, t * g.s); }
// a soft round glow: full at the middle, gone at the rim (an ellipse rx x ry)
void Glow(float cx, float cy, float rx, float ry, Rgb c, float a) {
    if (a <= 0) return;
    ImDrawList* dl = g.dl;
    constexpr int n = 48;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(n * 3 + n * 6, 1 + 2 * n);
    const unsigned base = dl->_VtxCurrentIdx;
    dl->PrimWriteVtx(g.P(cx, cy), uv, Col(c, a));
    for (int i = 0; i < n; ++i) {
        const float ang = i * 6.2831853f / n, x = std::cos(ang), y = std::sin(ang);
        dl->PrimWriteVtx(g.P(cx + x * rx * .38f, cy + y * ry * .38f), uv, Col(c, .55f * a));
        dl->PrimWriteVtx(g.P(cx + x * rx, cy + y * ry), uv, Col(c, 0));
    }
    for (int i = 0; i < n; ++i) {
        const unsigned j = (i + 1) % n, i0 = base + 1 + 2 * i, i1 = base + 1 + 2 * j;
        dl->PrimWriteIdx(ImDrawIdx(base)); dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1));
        dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i0 + 1)); dl->PrimWriteIdx(ImDrawIdx(i1 + 1));
        dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1 + 1)); dl->PrimWriteIdx(ImDrawIdx(i1));
    }
}
// the drawing moved by (dx, dy) while it lives: a page or a panel sliding in
struct Nudge {
    ImVec2 d;
    Nudge(float dx, float dy) : d{dx * g.s, dy * g.s} { g.off.x += d.x; g.off.y += d.y; }
    ~Nudge() { g.off.x -= d.x; g.off.y -= d.y; }
};
// a light's tail: a tapered ribbon along its path back from p (a soft wide band under a bright thin one)
template <class F> void Streak(F at, float p, float len, int n, Rgb c, float w, float a) {
    ImVec2 prev = at(p);
    for (int j = 1; j <= n; ++j) {
        const float q = std::max(0.f, p - len * j / n), k = 1 - float(j) / n;
        const ImVec2 cur = at(q);
        g.dl->AddLine(g.P(prev.x, prev.y), g.P(cur.x, cur.y), Col(c, .16f * k * a), (w * 3.4f * k + 1) * g.s);
        g.dl->AddLine(g.P(prev.x, prev.y), g.P(cur.x, cur.y), Col(Mix(c, {255, 255, 255}, .55f), .85f * k * k * a), (w * k + .6f) * g.s);
        prev = cur;
        if (q <= 0) break;
    }
}
// a small soft light with a bright point (motes, sparks)
void Spark(float x, float y, float r, Rgb c, float a) {
    Glow(x, y, r * 3.2f, r * 3.2f, c, .55f * a);
    Disc(x, y, r * .55f, Col(Mix(c, {255, 255, 255}, .7f), .9f * a));
}
void Star(float cx, float cy, float r, ImU32 c) {   // 喜爱
    ImVec2 p[10];
    for (int i = 0; i < 10; ++i) {
        const float ang = -1.5707963f + i * 0.6283185f, rr = i % 2 ? r * .45f : r;
        p[i] = g.P(cx + std::cos(ang) * rr, cy + std::sin(ang) * rr);
    }
    for (int i = 0; i < 10; ++i) g.dl->AddTriangleFilled(g.P(cx, cy), p[i], p[(i + 1) % 10], c);
}
void Check(float x, float y, float s, ImU32 c) { Line(x, y, x + s * .35f, y + s * .35f, c, 3); Line(x + s * .35f, y + s * .35f, x + s, y - s * .45f, c, 3); }
void Lock(float cx, float cy, float s, ImU32 c) {   // a padlock: shackle + body
    g.dl->PathArcTo(g.P(cx, cy - s * .15f), s * .32f * g.s, 3.14159f, 6.28318f, 12);
    g.dl->PathStroke(c, 0, 2.f * g.s);
    Line(cx - s * .32f, cy - s * .15f, cx - s * .32f, cy + s * .05f, c, 2);
    Line(cx + s * .32f, cy - s * .15f, cx + s * .32f, cy + s * .05f, c, 2);
    Rect(cx - s * .48f, cy + s * .05f, cx + s * .48f, cy + s * .62f, c);
}
// a text button in the page's style (ETERNAL buttons)
// Draw the game's menu row underneath (MENU_In_bg_31: a dark
// band, its rules fading at both ends), the mist lit under the mouse or the keys
// a sprite stretched over (x,y,w,h), its alpha faded to 0 over `fade` at both ends (the menu row's own ends are too short when stretched)
void ImgFadeH(const char* name, float x, float y, float w, float h, ImU32 col, float fade) {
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
void ButtonPlate(float x, float y, float w, float h, bool lit, bool hov, bool off, float a) {
    ImgFadeH("MENU_In_bg_31", x - 30, y, w + 60, h, Tint(255, 255, 255, (off ? .5f : 1.f) * a), std::min(80.f, (w + 60) * .32f));
    Img(lit ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x, y, w, h, Tint(255, 255, 255, (off ? .4f : lit ? 1.f : .7f) * a));
    if (hov && !off) Img("MENU_In_Line_00", x + 8, y + h - 3, w - 16, 2, Tint(236, 210, 150, .65f * a));   // under the mouse: a gold rule (as the 命运轮盘's prompts)
}
// a soft light round a rect (outlines stepping out and fading)
void Halo(float x, float y, float w, float h, Rgb c, float a, float reach = 12, int steps = 8) {
    if (a <= 0) return;
    for (int i = steps; i >= 1; --i) {
        const float o = reach * i / steps, f = 1 - float(i) / (steps + 1);
        Outline(x - o, y - o, w + 2 * o, h + 2 * o, Col(c, .2f * f * f * a), reach / steps + 1);
    }
}
// an L at each corner, on the rect's edge
void Corners(float x, float y, float w, float h, float len, ImU32 c, float t) {
    const float x1 = x + w, y1 = y + h;
    Line(x, y, x + len, y, c, t); Line(x, y, x, y + len, c, t);
    Line(x1, y, x1 - len, y, c, t); Line(x1, y, x1, y + len, c, t);
    Line(x, y1, x + len, y1, c, t); Line(x, y1, x, y1 - len, c, t);
    Line(x1, y1, x1 - len, y1, c, t); Line(x1, y1, x1, y1 - len, c, t);
}
void Rhomb(float cx, float cy, float r, ImU32 fill, ImU32 edge, float t) {
    const ImVec2 p0 = g.P(cx, cy - r), p1 = g.P(cx + r, cy), p2 = g.P(cx, cy + r), p3 = g.P(cx - r, cy);
    if (fill & IM_COL32_A_MASK) g.dl->AddQuadFilled(p0, p1, p2, p3, fill);
    if (t > 0) g.dl->AddQuad(p0, p1, p2, p3, edge, t * g.s);
}
// 已装备 in the grid: a warm light (Halo, under the cell), a lit edge with bright corners, the socket in a diamond at the foot
constexpr Rgb kWornGlow = {255, 196, 100}, kWornEdge = {255, 226, 160};
void WornFrame(float x, float y, float w, float h, float breath, float a) {
    for (int i = 7; i >= 1; --i) {   // the light reaching in from the edge
        const float f = 1 - i / 8.f;
        Outline(x + i * 1.6f, y + i * 1.6f, w - i * 3.2f, h - i * 3.2f, Col(kWornGlow, .16f * f * f * breath * a), 2.2f);
    }
    Outline(x, y, w, h, Col(kWornEdge, (.7f + .3f * breath) * a), 1.5f);
    Corners(x - 1, y - 1, w + 2, h + 2, 14, Col({255, 242, 208}, a), 3);
}
// 非常规 in the grid / sockets: 已装备's frame in red (light reaching in from
// the edge, a red edge) and, as 查看 marks it, a red diamond in the top right corner (on a dark diamond, as the socket badge).
// Drawn over 已装备's frame: an equipped one keeps its gold corners, halo and socket badge.
constexpr Rgb kBadRgb = {232, 92, 76};
void BadMark(float x, float y, float w, float h, float a) {
    for (int i = 6; i >= 1; --i) {
        const float f = 1 - i / 7.f;
        Outline(x + i * 1.6f, y + i * 1.6f, w - i * 3.2f, h - i * 3.2f, Col(kBadRgb, .2f * f * f * a), 2.2f);
    }
    Outline(x, y, w, h, Col(kBadRgb, .95f * a), 1.8f);
    Rhomb(x + w - 15, y + 15, 9, Tint(22, 10, 12, .95f * a), Col(kBadRgb, a), 1.4f);
    Diamond(x + w - 15, y + 15, 4.5f, Col(kBadRgb, a));
}
// 自制 / 非常规自制 / 非常规 (as 查看), then why. A Core-made
// 非常规 one was legal when it was made, so the rules changed since: 旧版本
const char* WhyText(const Relic& r) {
    if (!r.bad) return nullptr;
    if (!r.made) return "旧版本";
    static const char* const k[] = {nullptr, "数据异常", "自定义词条", "缺少词条", "词条位置不符", "词条品阶不符", "词条重复", "两条攻击词条", "颜色不符", "调律不符"};
    return r.why < std::size(k) ? k[r.why] : nullptr;
}
float LegalTagW(ImFont* f, float px, const Relic& r) {   // what LegalTag takes (0: nothing)
    if (!r.bad && !r.made) return 0;
    float w = TextW(f, px, r.made ? (r.bad ? "非常规自制" : "自制") : "非常规");
    if (const char* why = WhyText(r)) w += 10 + TextW(f, px, "·") + 10 + TextW(f, px, why);
    return w;
}
// 重铸: two arrows chasing round a circle
void RecastGlyph(float cx, float cy, float r, ImU32 c, float t) {
    for (int k = 0; k < 2; ++k) {
        const float a0 = -2.7f + k * 3.14159f, a1 = a0 + 2.3f, s = r * .62f;
        g.dl->PathArcTo(g.P(cx, cy), r * g.s, a0, a1, 14);
        g.dl->PathStroke(c, 0, t * g.s);
        const float ex = cx + std::cos(a1) * r, ey = cy + std::sin(a1) * r, nx = std::cos(a1), ny = std::sin(a1);
        g.dl->AddTriangleFilled(g.P(ex - ny * s, ey + nx * s), g.P(ex + nx * s * .8f, ey + ny * s * .8f), g.P(ex - nx * s * .8f, ey - ny * s * .8f), c);
    }
}
void RecastTag(ImFont* f, float px, float x, float y, const Relic& r, float a) {   // after the 非常规 tag (y: the text's top)
    if (!r.recast) return;
    const ImU32 c = Col(kCoreGold, a);
    RecastGlyph(x + px * .45f, y + px * .62f, px * .36f, c, 1.6f);
    Text(f, px, x + px + 6, y, c, "可重铸");
}
void LegalTag(ImFont* f, float px, float x, float y, const Relic& r, float a) {
    if (!r.bad && !r.made) return;
    const char* t = r.made ? (r.bad ? "非常规自制" : "自制") : "非常规";
    Text(f, px, x, y, r.bad ? Alpha(C_COST, a) : Col(kViolet, a), t);
    if (const char* w = WhyText(r)) {
        const float dx = x + TextW(f, px, t) + 10;
        Text(f, px, dx, y, Alpha(C_DIM, a), "·");
        Text(f, px, dx + TextW(f, px, "·") + 10, y, Alpha(C_COST, .75f * a), w);
    }
}
//the keys' cursor on a cell / socket / 器皿: a cool white light round it
// and the game's lit focus frame outside the 品阶 frame, breathing; apart from 已装备's warm gold
void FocusFrame(float x, float y, float w, float h, float t, float a) {
    const float p = .5f + .5f * std::sin(t * 4.2f);
    constexpr Rgb kCool = {206, 222, 255};
    Halo(x - 6, y - 6, w + 12, h + 12, kCool, (2.4f + 1.1f * p) * a, 22, 10);
    for (int i = 6; i >= 1; --i) {   // the light reaching in from the edge (as 已装备's, cool)
        const float f = 1 - i / 7.f;
        Outline(x + i * 1.8f, y + i * 1.8f, w - i * 3.6f, h - i * 3.6f, Col(kCool, (.2f + .08f * p) * f * f * a), 2.4f);
    }
    LitFrame(x - 6, y - 6, w + 12, h + 12, Tint(255, 255, 255, (.85f + .15f * p) * a));
    Outline(x - 1, y - 1, w + 2, h + 2, Tint(255, 255, 255, (.75f + .25f * p) * a), 2);
    Corners(x - 9, y - 9, w + 18, h + 18, 16, Tint(255, 255, 255, a), 3);
}
void WornBadge(ImFont* bold, float x, float y, float w, float h, int socket, float a) {
    const float cx = x + w * .5f, cy = y + h - 2;
    Rhomb(cx, cy, 12, Tint(22, 16, 34, .96f * a), Col(kWornEdge, a), 1.6f);
    TextMid(bold, 17, cx, cy, Col(kWornEdge, a), std::to_string(socket + 1).c_str(), .5f);
}
// Command buttons (强化, 抽取, 确定…) share the toolbar layout. Centre the mist,
// the game's glyph, the label and the keyboard shortcut together.
void Button(ImFont* font, float x, float y, float w, float h, const char* label, ImVec2 m, float a, ImU32 col = C_GOLD, bool on = false,
            int glyph = -1, const char* key = nullptr) {
    const bool hov = Hit(m, x, y, w, h), off = col == C_DIM, lit = (hov || on) && !off;
    const float cy = y + h * .5f;
    ButtonPlate(x, y, w, h, lit, hov, off, a);
    const float kw = key ? 10 + std::max(TextW(font, 16, key) + 16, 26.f) : 0.f, tw = (glyph >= 0 ? 36.f : 0.f) + TextW(font, 22, label) + kw;
    float xx = x + (w - tw) * .5f;
    if (glyph >= 0) { GlyphLit(glyph, xx + 15, cy, 40, lit ? 1.f : 0.f, (off ? .5f : 1.f) * a); xx += 36; }
    TextMid(font, 22, xx, cy, Alpha(off ? C_DIM : lit ? C_TEXT : col, a), label);
    xx += TextW(font, 22, label) + 10;
    if (key) KeyCap(font, key, xx, cy, (off ? .45f : hov ? 1.f : .7f) * a, 16);
}
// a list action: the mist (lit under the mouse or while on), the game's glyph, the words, its key (keyboard only)
float ActionW(ImFont* bold, const char* label, const char* key, bool glyph = true) {
    return 12 + (glyph ? 36.f : 0.f) + TextW(bold, 21, label) + (key ? 10 + std::max(TextW(bold, 16, key) + 16, 26.f) : 0.f) + 12;
}
constexpr int kTickGlyph = -2;   //  an action that is a switch: a tick box for its glyph (on: ticked, the plate as ever)
constexpr int kPickGlyph = -3;   //  多选: two boxes, the front one ticked
bool HasGlyph(int glyph) { return glyph >= 0 || glyph == kTickGlyph || glyph == kPickGlyph; }
void Action(ImFont* bold, float x, float y, float h, int glyph, const char* label, const char* key, ImVec2 m, float a, bool on = false, ImU32 col = C_GOLD) {
    const bool tick = glyph == kTickGlyph;
    const float w = ActionW(bold, label, key, HasGlyph(glyph));
    const bool hov = Hit(m, x, y, w, h), off = col == C_DIM;
    ButtonPlate(x, y, w, h, (hov || (on && !tick)) && !off, hov, off, a);
    const float cy = y + h * .5f;
    float xx = x + 12;
    if (glyph >= 0) { GlyphLit(glyph, xx + 15, cy, 40, hov || on ? 1.f : 0.f, (off ? .5f : 1.f) * a); xx += 36; }
    if (glyph == kPickGlyph) {
        const float bs = 16, bx = xx + 4, by = cy - bs * .5f + 2;
        Outline(bx + 6, by - 6, bs, bs, Tint(185, 160, 255, (hov ? .75f : .5f) * a), 1.2f);
        Rect(bx - 1, by - 1, bx + bs + 1, by + bs + 1, Tint(14, 10, 22, .9f * a));
        Outline(bx, by, bs, bs, Alpha(C_GOLD, (hov ? 1.f : .85f) * a), 1.5f);
        Check(bx + 2.5f, by + bs * .5f, 11, Alpha(C_GOLD, (hov ? 1.f : .85f) * a));
        xx += 36;
    }
    if (tick) {
        const float bs = 20, bx = xx + 5;
        Outline(bx, cy - bs * .5f, bs, bs, on ? Alpha(C_GOLD, a) : Tint(185, 160, 255, (hov ? .7f : .45f) * a), on ? 1.5f : 1);
        if (on) Check(bx + 3, cy, 14, Alpha(C_GOLD, a));
        xx += 36;
    }
    TextMid(bold, 21, xx, cy, Alpha(off ? C_DIM : hov || on ? C_TEXT : col, a), label);
    xx += TextW(bold, 21, label) + 10;
    if (key) KeyCap(bold, key, xx, cy, (off ? .45f : hov ? 1.f : .7f) * a, 16);
}
// a toggle in a row (颜色 / 类别 / 卖出): the same mist, lit when on
void FogChip(float x, float y, float w, float h, bool on, bool hov, float a) {
    Img(on || hov ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x - 6, y - 3, w + 12, h + 6, Tint(255, 255, 255, (on ? 1.f : hov ? .85f : .6f) * a));
}
std::string Clip(ImFont* f, float px, const char* src, float w) {
    const std::string shown = abyss_i18n::Tr(src); const char* s = shown.c_str();   //  i18n: cut the text that is drawn
    if (TextW(f, px, s) <= w) return s;
    static const std::string log = [] {
        char* path=nullptr;size_t n{};
        if(_dupenv_s(&path,&n,"ABYSS_CLIP_LOG")||!path)return std::string{};
        std::string value(path);free(path);return value;
    }();   // preview checks: every text cut short, once
    if (!log.empty()) {
        static std::vector<std::string> seen;
        if (std::find(seen.begin(), seen.end(), s) == seen.end()) {
            seen.push_back(s);
            FILE* fp = nullptr;
            if (!fopen_s(&fp, log.c_str(), "ab") && fp) { fprintf(fp, "%.0f %.0f %.0f %s\n", px, TextW(f, px, s), w, s); fclose(fp); }
        }
    }
    std::string out;
    for (const char* p = s; *p;) {
        unsigned c; const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        if (TextW(f, px, (out + std::string(p, n) + "…").c_str()) > w) break;
        out.append(p, n); p += n;
    }
    return out + "…";
}
// "+18%" / "+7.5%" / "-12%"
std::string Pct(float v, bool sign = true) {
    char b[32];
    const float r = std::round(v * 2) / 2;
    const bool half = std::fabs(r - std::round(r)) > .01f;
    if (half) sprintf_s(b, sign ? "%+.1f%%" : "%.1f%%", r);
    else sprintf_s(b, sign ? "%+d%%" : "%d%%", int(std::round(r)));
    return b;
}
std::string Num(int v) {   // 18640 -> "18,640"
    char b[32]; sprintf_s(b, "%d", v);
    std::string s = b, out;
    for (size_t i = 0; i < s.size(); ++i) { if (i && (s.size() - i) % 3 == 0) out += ','; out += s[i]; }
    return out;
}
void DrawHero(int hero, float cx, float cy, float px, ImU32 col) {   // RL_HEROES: the ten emblems (M41120..M41129)
    const Sprite& t = g.sp->Get("RL_HEROES");
    if (!t || hero < 0 || hero >= kHeroCount) return;
    const float iu = .5f / t.w, iv = .5f / t.h, n = float(kHeroCount);
    Img("RL_HEROES", cx - px * .5f, cy - px * .5f, px, px, col, {hero / n + iu, iv}, {(hero + 1) / n - iu, 1 - iv});
}
void DrawVessel(int hero, int kind, float cx, float cy, float px, float a) {   // RL_VESSELS: hero x (器皿 杯盅 高脚杯)
    const Sprite& t = g.sp->Get("RL_VESSELS");
    if (!t) return;
    static constexpr int kCellOf[kVesselCount] = {0, 1, 2, 0, 0};
    const int c = hero * 3 + kCellOf[kind];
    const float iu = .5f / t.w, n = 30;
    Img("RL_VESSELS", cx - px / 2, cy - px / 2, px, px, Tint(255, 255, 255, a), {c / n + iu, 0}, {(c + 1) / n - iu, 1});
}
// 品阶 colours: the game's own rarity frames, white / blue / purple / gold / red; VI is the red frame with a gold edge
Rgb GradeRgb(int gr) {
    static constexpr Rgb k[7] = {{200, 194, 182}, {206, 200, 188}, {118, 168, 242}, {186, 136, 248}, {236, 188, 98}, {238, 108, 92}, {255, 150, 96}};
    return k[std::clamp(gr, 0, kGrades)];
}
const char* RaritySprite(int gr) {
    static const char* const k[7] = {"YY_RARITY_00", "YY_RARITY_00", "YY_RARITY_01", "MENU_In_RaritySlot_02", "MENU_In_RaritySlot_03", "MENU_In_RaritySlot_10", "MENU_In_RaritySlot_10"};
    return k[std::clamp(gr, 0, kGrades)];
}
// a relic's frame (the sprites are 392 x 356 with the square at 0..245 x 78..356): cell w x w*278/245 at x, y
void RarityFrame(int gr, float x, float y, float w, float a, float t) {
    const float k = w / 245;
    Img(RaritySprite(gr), x, y - 78 * k, 392 * k, 356 * k, Tint(255, 255, 255, a));
    if (gr >= kGrades) {   // VI: a gold edge and a slow sheen across the frame
        const float h = w * 278 / 245;
        Img9("MENU_In_Cursor_03", x - 12 * k, y - 12 * k, w + 24 * k, h + 24 * k, Tint(255, 214, 140, (.55f + .2f * std::sin(t * 2.2f)) * a), 26, .5f * k * 2);
        const float ph = std::fmod(t * .35f, 1.f), sx = x - w * .4f + ph * w * 1.8f;
        const ImU32 c0 = Tint(255, 230, 180, 0), c1 = Tint(255, 230, 180, .16f * a);
        const float l = std::max(x, sx - w * .25f), r = std::min(x + w, sx + w * .25f);
        if (r > l) {
            const float m = std::clamp(sx, l, r);
            g.dl->AddRectFilledMultiColor(g.P(l, y), g.P(m, y + h), c0, c1, c1, c0);
            g.dl->AddRectFilledMultiColor(g.P(m, y), g.P(r, y + h), c1, c0, c0, c1);
        }
    }
}
// the 品阶 on a frame's corner: the numeral alone, a soft shade behind it so the swirl does not eat it
void GradeTab(ImFont* f, int gr, float x, float y, float a, float px = 19) {
    if (gr < 1) return;
    const float w = TextW(f, px, kGradeName[gr]), cx = x + 7 + w * .5f, cy = y + px * .5f + 4;
    Glow(cx, cy, w * .5f + 18, px * .5f + 13, {3, 3, 8}, .8f * a);
    TextMid(f, px, cx + 1, cy + 1.5f, Tint(0, 0, 0, .75f * a), kGradeName[gr], .5f);
    TextMid(f, px, cx, cy, Col(Mix(GradeRgb(gr), {255, 255, 255}, .4f), a), kGradeName[gr], .5f);
}
std::string GradeText(int gr) { return std::string("品阶 ") + kGradeName[std::clamp(gr, 0, kGrades)]; }
// 抽取: the light that tells the best 品阶 of a pull (the top one shows warm)
Rgb TellRgb(int best, int top, int low) { return best == top && top != low ? Mix(GradeRgb(best), kCoreGold, .6f) : GradeRgb(best); }

// a numeric line as label + number pieces ("血量上限" "+25%"; "生命力" "+16" "耐力" "+7")
struct Piece { std::string s; bool num; bool words = false; };   // words: a line without a number, said whole
std::vector<Piece> Pieces(int e, int grade) {
    std::vector<Piece> p;
    if (e < 0) return p;
    const Effect& f = kEffects[e];
    const int k = std::clamp(grade, 1, kGrades) - 1;
    if (f.kind == Kind::Stat && f.tag2 && f.fmt) {
        p = {{f.tag, false}, {Fmt(f.fmt, f.v[k]), true}, {f.tag2, false}, {Fmt(f.fmt, f.v2[k]), true}};
        return p;
    }
    if (f.kind == Kind::Func || f.kind == Kind::Tune) {
        if (f.fmt && f.v[k] != 0) { if (*f.tag && strcmp(f.tag, f.text)) p.push_back({f.tag, false}); p.push_back({Fmt(f.fmt, f.v[k]), true}); }   // the words are the line itself: just the number
        return p;
    }
    if (!f.fmt || f.v[k] == 0) return p;   // a line without a number: its words say it
    p.push_back({f.tag, false});
    p.push_back({Fmt(f.fmt, f.v[k]), true});
    return p;
}
float PiecesW(ImFont* body, ImFont* bold, const std::vector<Piece>& p, float px) {
    float w = 0;
    for (size_t i = 0; i < p.size(); ++i) w += TextW(p[i].num ? bold : body, px, p[i].s.c_str()) + (i ? (p[i].num ? 6 : 14) : 0);
    return w;
}
// draws them from x (align 1: ending at x); numbers in col, labels dim
float DrawPieces(ImFont* body, ImFont* bold, const std::vector<Piece>& p, float x, float cy, float px, ImU32 col, float a, float align = 0, ImU32 lab = 0) {
    const float w = PiecesW(body, bold, p, px);
    float xx = x - w * align;
    for (size_t i = 0; i < p.size(); ++i) {
        if (i) xx += p[i].num ? 6 : 14;
        TextMid(p[i].num ? bold : body, px, xx, cy, p[i].num ? col : lab ? lab : p[i].words ? col : Alpha(C_DIM, a), p[i].s.c_str());
        xx += TextW(p[i].num ? bold : body, px, p[i].s.c_str());
    }
    return w;
}
// a numeric line in a small space: its number, or its words when it has none (clipped to room)
std::vector<Piece> Chips(ImFont* body, int e, int grade, float px, float room) {
    if (e >= 0 && kEffects[e].slot == 0 && kEffects[e].row) {   // a 特色 rolled as an attack line's partner
        const Effect& f = kEffects[e];
        const int k = std::clamp(grade, 1, kGrades) - 1;
        if (f.fmt && f.v[k] != 0) return {{f.row, false}, {Fmt(f.fmt, f.v[k]), true}};
        return {{f.row, false, true}};
    }
    auto p = Pieces(e, grade);
    if (p.empty() && e >= 0) p.push_back({Clip(body, px, kEffects[e].text, room), false, true});
    return p;
}

// the line list (条件): every line grouped (特色 攻击力 减伤率 能力值 其他), a 不设条件 row first. a line no longer drawn
// only while held (held: HeldCounts, as the 词条 page); drawn: the 自动标记 lists (draws roll drawn lines only).
// by: 按持有排序, most first inside each group (the 持有 column; ties keep the catalog order)
//  搜索: the query's words (split at spaces, half or full width), ASCII letters in lower case
std::vector<std::string> QueryWords(const std::string& q) {
    std::vector<std::string> w;
    std::string cur;
    for (size_t i = 0; i <= q.size();) {
        const bool end = i == q.size(), wide = !end && q.compare(i, 3, "\xE3\x80\x80") == 0;   // U+3000
        if (end || q[i] == ' ' || wide) {
            if (!cur.empty()) w.push_back(cur);
            cur.clear();
            i += wide ? 3 : 1;
            continue;
        }
        const char c = q[i++];
        cur += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    }
    return w;
}
std::string LowerAscii(const char* s) {
    std::string t = s ? s : "";
    for (char& c : t) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return t;
}
// every word is in the text (UTF-8 is self-synchronising: a byte match is a character match)
bool QueryHit(const char* text, const std::vector<std::string>& words) {
    if (words.empty()) return true;
    const std::string t = LowerAscii(text);
    for (const auto& w : words) if (t.find(w) == std::string::npos) return false;
    return true;
}

struct PickRow { int effect; int header; };   // header >= 0: a group title (kStarHead: 收藏); effect -2: 不设条件, -3: 全选
bool gPickAll = false;   //  a 全选 row (every line shown); 排除 has none (its caps)
const std::vector<int>* gPickStar = nullptr;   //  收藏: the starred lines (PickLayoutFor sets it for the list up)
constexpr int kStarHead = 5;                   //  the 收藏 group's title (past kGroupHead)
// q ( 搜索): only the lines with every word of it, no 不设条件 row
// colour / only : 颜色 (-1 任意; a colour keeps its 特色 and every number, as on 图鉴) and 类别 (-1 全部, else a kGroupHead)
//  收藏: the starred lines it shows go first, in a group of their own (in the groups' order), and not again in theirs
std::vector<PickRow> PickRows(const std::vector<int>& held, bool drawn, const std::vector<int>* by, const std::string& q = {}, int colour = -1, int only = -1) {
    std::vector<PickRow> rows;
    const auto words = QueryWords(q);
    if (words.empty()) rows.push_back({-2, -1});
    if (gPickAll) rows.push_back({-3, -1});
    const Group order[5] = {Group::Func, Group::Attack, Group::Defense, Group::Stats, Group::Other};
    const int head[5] = {4, 0, 1, 2, 3};
    auto shows = [&](int e, int k) {
        const Effect& f = kEffects[e];
        if (!f.pick || f.kind == Kind::Tune || GroupOf(f.kind) != order[k]) return false;
        if (!f.pool && (drawn || e >= int(held.size()) || held[e] <= 0)) return false;
        if (colour >= 0 && f.slot == 0 && f.colour != colour) return false;
        return QueryHit(f.text, words);
    };
    auto starred = [&](int e) { return gPickStar && std::find(gPickStar->begin(), gPickStar->end(), e) != gPickStar->end(); };
    auto sortHeld = [&](size_t at) {
        if (by) std::stable_sort(rows.begin() + at + 1, rows.end(), [&](const PickRow& a, const PickRow& b) { return (*by)[a.effect] > (*by)[b.effect]; });
    };
    if (gPickStar && !gPickStar->empty()) {
        const size_t at = rows.size();
        rows.push_back({-1, kStarHead});
        for (int k = 0; k < 5; ++k) {
            if (only >= 0 && head[k] != only) continue;
            for (int e = 0; e < eCount; ++e) if (starred(e) && shows(e, k)) rows.push_back({e, -1});
        }
        if (rows.size() == at + 1) rows.pop_back();
        else sortHeld(at);
    }
    for (int k = 0; k < 5; ++k) {
        if (only >= 0 && head[k] != only) continue;
        const size_t at = rows.size();
        rows.push_back({-1, head[k]});
        for (int e = 0; e < eCount; ++e) if (shows(e, k) && !starred(e)) rows.push_back({e, -1});
        if (rows.size() == at + 1) { rows.pop_back(); continue; }
        sortHeld(at);
    }
    if (!rows.empty() && rows.back().effect == -3) rows.pop_back();   // no line found: no 全选
    return rows;
}
// 按持有排序: the tick box at the top right of the line list (x: the box, w: box and words)
void PickSortBox(ImFont* font, float* x, float* w) {
    *w = 20 + 10 + TextW(font, 21, "按持有排序");
    *x = kPickX + kPickW - 28 - *w;
}
//  搜索: the box on the title row, between the title and 按持有排序; its × (clear) at the right end
constexpr float kSearchY = kPickY + 16, kSearchH = 40, kSearchClear = 40;
constexpr int kQueryChars = 12;
void PickSearchBox(ImFont* font, float* x, float* w) {
    float sx, sw; PickSortBox(font, &sx, &sw);
    *x = kPickX + 168; *w = sx - 36 - *x;
}
//  under the title: 颜色 chips (至少 N 条 at the right end), 类别 chips (持有 at the right end), then the lines
//  自动喜爱 / 自动卖出: a 组合 row under the title, the rest one row down (gPickCombo: InputPick / DrawPick / PickRequery
// set it for the list up)
float gPickCombo = 0;
constexpr float kPickComboY = kPickY + 84, kPickComboH = 44;
float PickColourY() { return kPickY + 84 + gPickCombo; }
float PickGroupY() { return kPickY + 128 + gPickCombo; }
float PickListY() { return kPickY + 162 + gPickCombo; }
int PickVisible() { return int((kPickH - 36 - (PickListY() - kPickY)) / kPickRowH); }
constexpr int kBanList = 5, kComboMax = 5;   // RelicUI::kBanPick, RelicUI::kCombos (static_assert in AutoTidy)
void PickLayoutFor(int ck, const std::vector<int>* star) { gPickCombo = ck == 3 || ck == 4 ? kPickComboH : 0; gPickAll = ck != kBanList; gPickStar = star; }
constexpr int kPickGroup[6] = {-1, 4, 0, 1, 2, 3};   // 全部 特色 攻击力 减伤率 能力值 其他 (kGroupHead index)
void PickColourChip(int c, float* x, float* w) { *x = kPickX + 28 + (c < 0 ? 0 : 70 + 14 + c * 106); *w = c < 0 ? 70.f : 92.f; }
float PickGroupChip(ImFont* body, int i, float* w) {   // returns x
    float x = kPickX + 28;
    for (int j = 0; j <= i; ++j) {
        *w = TextW(body, 20, kPickGroup[j] < 0 ? "全部" : kGroupHead[kPickGroup[j]]) + 36;
        if (j < i) x += *w + 14;
    }
    return x;
}
//  至少 N 条: its ‹ › centres
void PickNeedBox(ImFont* font, float* lx, float* rx, float* cy) {
    *cy = gPickCombo > 0 ? kPickComboY : PickColourY();   //  自动标记: on the 组合 row (each 组合 has its own)
    *rx = kPickX + kPickW - 40 - TextW(font, 20, "条") - 20;
    *lx = *rx - 56;
}
//  组合 chips (自动标记): 组合一 …, then ＋ while there is room (i == n); the one edited has an × while there are two or more
const char* const kComboName[kComboMax] = {"组合一", "组合二", "组合三", "组合四", "组合五"};
constexpr float kComboX = 24;   // the ×'s room
float PickComboChip(ImFont* body, int i, int n, int at, float* w) {   // returns x
    float x = kPickX + 28;
    auto width = [&](int j) { return j >= n ? 44.f : TextW(body, 20, kComboName[j]) + 36 + (j == at && n > 1 ? kComboX : 0); };
    for (int j = 0; j < i; ++j) x += width(j) + 12;
    *w = width(i);
    return x;
}
//  收藏: a line's star, left of 持有 (starred lines, and the line under the keys / the mouse)
constexpr float kStarCx = kPickX + kPickW - 40 - 66, kStarR = 9;
bool StarHit(ImVec2 m, float cy) { return Hit(m, kStarCx - 15, cy - 20, 38, 40); }   // up to 必须's
//  必须: a chip in a line's row, left of the star (ticked lines, and the line under the keys / the mouse)
constexpr float kMustW = 64, kMustH = 30, kMustX = kStarCx - 22 - kMustW;
bool MustChipHit(ImVec2 m, float cy) { return Hit(m, kMustX - 6, cy - kMustH * .5f - 4, kMustW + 12, kMustH + 8); }
//no more than a relic carries, one 特色 and two 数值 (3 in all; val[2] is a 核心遗物's
// 调律 only): 0 room, 1 a 特色 already, 2 two 数值 already, 3 three already (a line of neither slot)
constexpr int kMustMax = 3;
const char* const kMustFull[5] = {"", "一件遗物只有一条特色。", "一件遗物只有两条数值。", "必须最多 3 条。", "抽不到这种组合。"};
int MustRoom(const std::vector<int>& mu, int e, bool drawn) {
    static_assert(kMustMax == must_room::kMax);
    return must_room::Check(mu, e, [](int x) { const Effect& f = kEffects[x]; const auto* l = f.line >= 0 ? &relic_cat_ui::kLine[f.line] : nullptr; return must_room::Line{f.slot, l ? int(l->slots) : 0, l && l->budget}; }, drawn);
}
bool FontHas(ImFont* f, const std::string& s) {   // every character of s is in the page's font (else: a Windows strip)
    for (const char* p = s.c_str(); *p;) {
        unsigned c; const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0 || !f->IsGlyphInFont(ImWchar(c))) return false;
        p += n;
    }
    return true;
}
// s with the query's words lit (every match of each)
void QueryText(ImFont* f, float px, float x, float cy, const char* s, const std::vector<std::string>& words, ImU32 col, ImU32 lit) {
    if (words.empty()) { TextMid(f, px, x, cy, col, s); return; }
    const std::string str = s, low = LowerAscii(s);
    std::vector<char> on(str.size(), 0);
    for (const auto& w : words)
        for (size_t p = low.find(w); p != std::string::npos; p = low.find(w, p + 1))
            std::fill(on.begin() + p, on.begin() + p + w.size(), char(1));
    for (size_t i = 0; i < str.size();) {
        size_t j = i;
        while (j < str.size() && on[j] == on[i]) ++j;
        const std::string part = str.substr(i, j - i);
        TextMid(f, px, x, cy, on[i] ? lit : col, part.c_str());
        x += TextW(f, px, part.c_str());
        i = j;
    }
}
// 词条池: the lines a 抽取 can roll, grouped as the pick list (a colour: only its 特色; the numbers come in any colour);
// only: one group head (-1 all)
std::vector<PickRow> PoolRows(int colour, int only = -1) {
    std::vector<PickRow> rows;
    const Group order[5] = {Group::Func, Group::Attack, Group::Defense, Group::Stats, Group::Other};
    const int head[5] = {4, 0, 1, 2, 3};
    for (int k = 0; k < 5; ++k) {
        if (only >= 0 && head[k] != only) continue;
        const size_t at = rows.size();
        rows.push_back({-1, head[k]});
        for (int e = 0; e < eCount; ++e) {
            const Effect& f = kEffects[e];
            if (!f.pool || f.kind == Kind::Tune || GroupOf(f.kind) != order[k]) continue;
            if (colour >= 0 && f.slot == 0 && f.colour != colour) continue;
            rows.push_back({e, -1});
        }
        if (rows.size() == at + 1) rows.pop_back();
    }
    return rows;
}
// 筛选 options of one row, laid out left to right
struct Opt { std::string label; float x, w; bool on; int color; };
std::vector<Opt> FilterOpts(const RelicUI::Filter& f, int row, int tab, ImFont* font) {
    std::vector<Opt> o;
    float x = kFOptX;
    auto add = [&](const std::string& s, bool on, int color = -1, float pad = 38) {
        const float w = TextW(font, 21, s.c_str()) + (color >= 0 ? 54 : pad);
        o.push_back({s, x, w, on, color});
        x += w + 10;
    };
    switch (row) {
    case 0: for (int c = 0; c < 4; ++c) add(kColorWord[c], (f.colors >> c) & 1, c); break;
    case 1: add("不限", f.grades == 0); for (int g2 = 1; g2 <= kGrades; ++g2) add(kGradeName[g2], (f.grades >> g2) & 1, -1, 30); break;
    case 2: add("喜爱", f.fav); add("已装备", f.equipped); add("未装备", f.unequipped); add("新", f.fresh); add("自动喜爱", f.autoFav); (void)tab; break;
    default: o.push_back({f.lines.empty() ? "不设条件" : kEffects[f.lines[0]].text, x, kPickX + kPickW - 36 - x, !f.lines.empty(), -1});   // 词条
    }
    return o;
}
void ApplyOpt(RelicUI::Filter& f, int row, int col) {
    switch (row) {
    case 0: f.colors ^= uint8_t(1 << col); break;
    case 1: f.grades = col ? uint8_t(f.grades ^ (1 << col)) : uint8_t(0); break;
    case 2:   // 已装备 / 未装备 exclude each other
        if (col == 0) f.fav = !f.fav;
        else if (col == 1) { f.equipped = !f.equipped; if (f.equipped) f.unequipped = false; }
        else if (col == 2) { f.unequipped = !f.unequipped; if (f.unequipped) f.equipped = false; }
        else if (col == 3) f.fresh = !f.fresh;
        else if (col == 4) f.autoFav = !f.autoFav;
        else f.cores = !f.cores;
        break;
    }
}
// the chips under the toolbar: what narrows the list now (click one to drop it)
// id: 0 the chosen socket's colour 1 colours 2 品阶 3 喜爱 4 未装备 5 核心遗物 6 新 7 词条 10 重置 11 已装备
struct Chip { std::string label; float x, w; int id; int color; };
std::vector<Chip> Chips(const RelicUI::Filter& f, int fit, ImFont* font) {
    std::vector<Chip> c;
    struct P { std::string s; int id, color; };
    std::vector<P> parts;
    if (fit >= 0) parts.push_back({kColorWord[fit], 0, fit});
    if (!f.lines.empty()) {   //  词条: the first, 等 N 项, 至少 N 条
        std::string s = f.lines.size() > 1 ? Clip(font, 20, kEffects[f.lines[0]].text, 220) : std::string(kEffects[f.lines[0]].text);
        if (f.lines.size() > 1) s += "　等 " + std::to_string(f.lines.size()) + " 项";
        const int need = std::clamp(f.need, 1, std::min(3, int(f.lines.size())));
        if (need > 1) s += "　至少 " + std::to_string(need) + " 条";
        if (!f.must.empty()) s += "　必须 " + std::to_string(f.must.size()) + " 项";
        parts.push_back({s, 7, -1});
    }
    if (f.colors) {
        std::string s;
        for (int k = 0; k < 4; ++k) if ((f.colors >> k) & 1) { if (!s.empty()) s += "、"; s += kColorWord[k]; }
        parts.push_back({s, 1, -1});
    }
    if (f.grades) {
        std::string g2 = "品阶 ";
        for (int k = 1, first = 1; k <= kGrades; ++k) if ((f.grades >> k) & 1) { if (!first) g2 += "、"; g2 += kGradeName[k]; first = 0; }
        parts.push_back({g2, 2, -1});
    }
    if (f.fav) parts.push_back({"喜爱", 3, -1});
    if (f.equipped) parts.push_back({"已装备", 11, -1});
    if (f.unequipped) parts.push_back({"未装备", 4, -1});
    if (f.fresh) parts.push_back({"新", 6, -1});
    if (f.autoFav) parts.push_back({"自动喜爱", 12, -1});
    if (f.cores) parts.push_back({"核心遗物", 5, -1});
    float x = kListX;
    const float right = kListR - 90;
    for (auto& p : parts) {
        std::string label = Clip(font, 20, p.s.c_str(), p.id == 7 ? 440.f : 300.f);
        const float w = TextW(font, 20, label.c_str()) + 44 + (p.color >= 0 ? 20 : 0);
        if (x + w > right) break;
        c.push_back({label, x, w, p.id, p.color});
        x += w + 8;
    }
    if (f.Any()) c.push_back({"重置", kListR - 80, 80, 10, -1});
    return c;
}
void ClearChip(RelicUI::Filter& f, int id) {
    switch (id) {
    case 1: f.colors = 0; break;
    case 2: f.grades = 0; break;
    case 3: f.fav = false; break;
    case 4: f.unequipped = false; break;
    case 11: f.equipped = false; break;
    case 6: f.fresh = false; break;
    case 5: f.cores = false; break;
    case 7: f.lines.clear(); f.must.clear(); f.need = 1; break;
    case 12: f.autoFav = false; break;
    case 10: f = RelicUI::Filter{}; break;
    }
}
// toolbar actions (RelicUI::ToolActs, right-aligned): 筛选 排序 卖出, or in 卖出: 取消 全选 卖出
constexpr float kBtnY = kBarY + 2, kBtnH = 40;
int gConfirmFocus = 1;   // the 卖出 dialog: 0 卖出 1 取消
float NodeX(int gr) { return kNodeX0 + (gr - 1) * kNodeStep; }
void SlotRect(int s, float* x, float* y, float* w, float* h) {
    if (s == kCore) { *x = kCoreSX; *y = kCoreSY; *w = kCoreSW; *h = kCoreSH; return; }
    *x = kSlotX0 + (s % 3) * kSlotStep; *y = kSlotRowY[s / 3]; *w = kSlotW; *h = kSlotH;
}
// the grid cell under m (k = index into the shown list), or -1
int CellAt(ImVec2 m, int scroll, int n) {
    const int col = int((m.x - kListX) / kColStep), row = int((m.y - kGridY) / kRowStep);
    if (m.x < kListX || m.y < kGridY || col >= kCols || row >= kRowsVisible) return -1;
    const int k = (scroll + row) * kCols + col;
    if (k >= n || !Hit(m, kListX + col * kColStep, kGridY + row * kRowStep, kCell, kCellH)) return -1;
    return k;
}
// 抽取: when relic i leaves the well / lands; where it stands (centre x, column width); its icon size
float LaunchAt(int i) { return kGather + .1f + i * kFlyGap; }
float LandAt(int i) { return LaunchAt(i) + kFlyT; }
// 抽取 results: where relic i of n stands (its icon's centre, the column, the icon); ten stand in two rows of five,
// compact (no name line)
struct Card { float cx, cy, cw, isz; bool compact; };
Card CardAt(int i, int n) {
    if (n == 1) return {960, kResY, 460, 176, false};
    if (n <= 5) return {960 + (i - (n - 1) * .5f) * 300, kResY, 276, 140, false};
    const int row = i / 5, col = i % 5, inRow = std::min(5, n - row * 5);
    return {960 + (col - (inRow - 1) * .5f) * 300, row ? 598.f : 286.f, 276, 96, true};
}
// 结算's block for n relics (over = above the result screen): the title's centre, the first row's icon centre, 确定's top
// bot: how far the cards reach below their icon's centre (RelicUI::SettleBot); step: row to row
struct SetLay { float title, row0, btn; int rows; float bot, step; };
SetLay SettleLay(int n, bool over, float bot) {
    const int rows = std::clamp((n + kSetCols - 1) / kSetCols, 1, kSetRows);
    bot = std::max(bot, kSetCardBot);
    const float step = kSetCardTop + bot + kSetRowGap;
    const float grid = (rows - 1) * step + kSetCardTop + bot;
    const float h = 56 + 40 + grid + 34 + 60;   // title, gap, cards, gap, 确定
    const float top = over ? kSetDy : 0, y0 = std::round(top + (kH - top - h) * .5f);
    return {y0 + 20, y0 + 56 + 40 + kSetCardTop, y0 + 56 + 40 + grid + 34, rows, bot, step};
}
// a 特色 in as few lines as cw allows, the lines evened out (no lone last character); tail: room the last line keeps for the
// number after it (when some even split leaves it)
std::vector<std::string> WrapEven(ImFont* f, float px, const char* s, float cw, float tail = 0) {
    auto lines = Wrap(f, px, s, cw);
    if (lines.size() < 2) return lines;
    for (float w = cw * .5f; w < cw; w += 6) {
        auto t = Wrap(f, px, s, w);
        if (t.size() == lines.size() && (tail <= 0 || TextW(f, px, t.back().c_str()) + tail <= cw)) return t;
    }
    return lines;
}
// 定向's colour chips (centre y; -1 = 任意)
float DirRowY() { return kDirY + 84; }
void DirChip(int c, float* x, float* w) {
    *x = kDirX + kDirLabelW + (c < 0 ? 0 : 62 + 10 + c * 90);
    *w = c < 0 ? 62.f : 80.f;
}
float BanRowY() { return DirRowY() + kDirRowH; }   //  定向's 排除
float AutoRowY(int k) { return kAutoY + 84 + k * kDirRowH; }   // 自动标记: 0 喜爱 1 卖出
float ViewRowY(int k) { return k == 0 ? kViewListY : kViewListY + kViewCoreH + kViewRowGap + (k - 1) * (kViewRowH + kViewRowGap); }   // 查看: 0 核心遗物, 1..6 the sockets
float ViewRowH(int k) { return k == 0 ? kViewCoreH : kViewRowH; }
int RowSocket(int k) { return k == 0 ? kCore : k - 1; }
bool Holds(const std::vector<int>& v, int e) { return std::find(v.begin(), v.end(), e) != v.end(); }
// a sprite turned by ang (radians) round its centre; sy squashes it after the turn
void ImgRot(const char* name, float cx, float cy, float w, float h, float ang, ImU32 col, float sy = 1) {
    const Sprite& t = g.sp->Get(name);
    if (!t || !(col >> 24)) return;
    const float c = std::cos(ang), s = std::sin(ang), hw = w * .5f, hh = h * .5f;
    auto P = [&](float x, float y) { return g.P(cx + x * c - y * s, cy + (x * s + y * c) * sy); };
    g.dl->AddImageQuad(t.tex, P(-hw, -hh), P(hw, -hh), P(hw, hh), P(-hw, hh), {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}

}  // namespace

// ============================================================ lifecycle
void RelicUI::Init(const SpriteBank* sprites, ImFont* body, ImFont* bold) {
    sp_ = sprites; body_ = body; bold_ = bold;
    BuildEffects();
    for (auto& h : equip_) for (auto& v : h) for (int& s : v) s = -1;
    Refresh();
}
void RelicUI::Open(bool record) {
    if (visible_ && !closing_) return;
    Sync(true);
    if (!drawRead_) ReadDraw();
    hero_ = coreHero_; socket_ = -1; sellMode_ = false; filterOpen_ = false; condPick_ = -1; pickColour_ = pickGroup_ = -1; confirmOpen_ = false; sigilOpen_ = false; sigilT_ = 0; recastOpen_ = false; recastT_ = 0;
    pressIdx_ = pressSocket_ = dragIdx_ = dragFrom_ = -1; pullT_ = -1; keysOnGrid_ = false; vesselFocus_ = false; vesselNaming_ = -1; planSaving_ = false;
    recordOnly_ = record && !WantView();   //  记录: at the hub 记录 alone
    if (record) viewTab_ = 2; else if (viewTab_ == 2) viewTab_ = 0;
    recWho_ = ~0ull;
    if (WantView() || recordOnly_) EnterView(); else view_ = false;
    if (PlanTab()) PlanEnter();   // opened again on 方案
    visible_ = true; closing_ = false; openT_ = 0;
    murkShown_ = float(murk_);
    guide_.at = -1; guide_.in = 0;
    guideDue_ = guideForce_ || (bound_ && coreLoaded_ && !view_ && !uiguide::Seen(guideIni_, L"relic"));   //  新手引导
    if (!bound_ || !coreLoaded_) Toast("无法读取遗物。", true);
    else if (!view_ && buf_.size() >= sizeof(relic_api::Head)) {   // what the last run brought (Core added them, marked new)
        const auto* h = reinterpret_cast<const relic_api::Head*>(buf_.data());
        settle_.clear();
        for (uint32_t i = 0; i < h->settleN && i < 32; ++i) for (const Relic& r : relics_) if (r.uid == h->settle[i]) { settle_.push_back(r); break; }
        if (!settle_.empty()) { settleOpen_ = true; settleT_ = 0; settleK_ = 0; settleTop_ = settleShown_ = 0; hintSettle_ = h->settleSeq; SettleMarksInit(); setPage_ = 1; setTurn_ = 1; setCard_ = setLast_ = -1; setKeys_ = false; }
        else if (h->settleN) Req(relic_api::OpSettleSeen, 0, 0, 0, nullptr, 0);   // sold already
    }
    Emit(AbyssUiCue::PanelOpen);
}
void RelicUI::Close() {
    if (settleOnly_) {
        if (settleOpen_) { settleOpen_ = false; Req(relic_api::OpSettleSeen, 0, 0, 0, nullptr, 0); Emit(AbyssUiCue::Confirm); }
        return;
    }
    if (!closing_) Emit(AbyssUiCue::PanelClose);
    closing_ = true;
}
float RelicUI::OpenA() const { return closing_ ? openT_ * openT_ * (3 - 2 * openT_) : Ease(openT_); }
//not one sheet fading over the game. In: the backdrop first (the game goes under it
// before anything is drawn on it), the header coming down, then the page rising. Out: the page, the header, the backdrop last
// (nothing of the page is left floating over the game). openT_: 0 → 1 in .4 s, 1 → 0 in .26 s; the backdrop comes in
// slowly at first (not a cut to dark)
RelicUI::Fade RelicUI::Layers() const {
    if (!closing_) {
        auto in = [&](float from, float len) { return Ease((openT_ - from) / len); };
        const float b = Clamp01(openT_ / .55f);
        return {b * b * (3 - 2 * b), in(.18f, .62f), in(.3f, .7f)};
    }
    const float c = 1 - openT_;
    auto out = [&](float from, float len) { const float x = Clamp01((c - from) / len); return 1 - x * x * (3 - 2 * x); };
    return {out(.3f, .7f), out(.1f, .55f), out(0, .55f)};
}
float RelicUI::TabX(int t) const { const int p = TabPos(t); return kTabX + (p ? kTabW + kTabGap + (p - 1) * (TabWOf(1) + kTabGap) : 0); }
void RelicUI::DebugTab(int t) {
    tab_ = t; tabFade_ = 1; tabT_ = 1; tabFrom_ = TabX(t);
    Refresh();
    if (t == 1 && sel_ < 0) {   // a relic that can still go up
        for (int i : shown_) if (!relics_[i].IsCore() && relics_[i].grade == 2) { sel_ = i; break; }
        target_ = MaxTarget();
    }
}
void RelicUI::DebugSell(int n) {
    Refresh();
    sellMode_ = true;
    chosen_.assign(relics_.size(), 0);
    for (int i : SellPool()) if (n > 0 && Sellable(i)) { chosen_[i] = 1; --n; }
}
void RelicUI::DebugFavPick(int n, int done, float t) {   //  卖出's 喜爱 side
    Refresh();
    sellMode_ = favPick_ = true;
    chosen_.assign(relics_.size(), 0);
    if (n < 0) ChooseMany(SellPool(), 1);
    else for (int i : SellPool()) if (n > 0 && Pickable(i)) { chosen_[i] = 1; --n; }
    if (!done) return;
    FavChosen(done == 1);
    for (auto& f : fx_) f.t += t;
    debugFreeze_ = true;
}
void RelicUI::DebugPull(int n, float t, int misses) {
    misses_ = misses;
    Pull(n);
    pullT_ = t;
    debugFreeze_ = true;
    if (t >= PullEnd()) missesShown_ = misses_;
    murkShown_ = float(murk_);
    toastT_ = 0;
}
void RelicUI::DebugDrag(int k, int socket) {
    Refresh();
    if (k >= int(shown_.size())) return;
    dragIdx_ = shown_[k]; dragFrom_ = SocketOf(dragIdx_);
    debugDropAt_ = socket;
    float x, y, w, h;
    if (socket >= 0) { SlotRect(socket, &x, &y, &w, &h); debugMouse_ = {x + w * .62f, y + h * .58f}; }
    else debugMouse_ = {760, 690};
}

void RelicUI::DebugUpgradeNow(float t) {
    Upgrade();
    upFx_ = t; debugFreeze_ = true; murkShown_ = float(murk_); toastT_ = 0;
}
void RelicUI::DebugRow(int k) {   // the grid keeps only the keys' cursor in view, so the shot scrolls to it here
    Refresh();
    if (k >= int(shown_.size())) return;
    sel_ = shown_[k]; keysOnGrid_ = true;
    scroll_ = std::max(scroll_, k / kCols - kRowsVisible + 1);
    if (k / kCols < scroll_) scroll_ = k / kCols;
}
void RelicUI::DebugBox(int k0, int k1) {
    Refresh();
    sellMode_ = true;
    chosen_.assign(relics_.size(), 0);
    int pre = 2;
    for (int i : shown_) if (pre > 0 && Sellable(i)) { chosen_[i] = 1; --pre; }
    const int n = int(shown_.size());
    if (k0 >= n || k1 >= n) return;
    auto corner = [&](int k, float dx, float dy) { return ImVec2{kListX + (k % kCols) * kColStep + dx, kGridY + (k / kCols - scroll_) * kRowStep + dy}; };
    boxAt_ = corner(k0, -12, -12); boxAt_.y += scroll_ * kRowStep;
    debugMouse_ = corner(k1, kCell + 14, kCellH + 12);
    boxOn_ = boxMoved_ = debugBox_ = true; boxSet_ = 1; boxFrom_ = -1;
}
void RelicUI::DebugKeyRange(int k0, int k1) {
    Refresh();
    sellMode_ = true; keysOnGrid_ = true; padHints_ = true;
    chosen_.assign(relics_.size(), 0);
    const int n = int(shown_.size());
    if (k0 >= n || k1 >= n) return;
    keyFrom_ = k0; keyAt_ = k1; keyMoved_ = k0 != k1; keyByShift_ = false; debugBox_ = true; boxSet_ = 1;
    sel_ = shown_[k1];
}
void RelicUI::DebugEquipFx(int k, float t) {
    Refresh();
    if (k >= int(shown_.size())) return;
    Activate(shown_[k]);
    for (auto& f : fx_) f.t += t;
    debugFreeze_ = true; toastT_ = 0;
}
void RelicUI::DebugCoreFav(float t) {   // 喜爱 the 核心遗物 row under the keys, t seconds into its show
    const auto v = CoreCopies(coreEngine_);
    if (coreRow_ >= int(v.size())) return;
    const int row = coreRow_ - coreScroll_;
    ToggleFav(v[coreRow_], {kCopyFavX, kCopyY + row * kCopyRowH + (kCopyRowH - 8) * .5f});
    for (auto& f : fx_) f.t += t;
    debugFreeze_ = true; toastT_ = 2.4f - t;
}
void RelicUI::DebugSellFx(int n, float t) {
    DebugSell(n);
    SellChosen();
    for (auto& f : fx_) f.t += t;
    murkHold_ = std::max(0.f, murkHold_ - t);
    debugFreeze_ = true;
}

// ============================================================ Core (relic_api.h)
bool RelicUI::Bind() {
    if (bound_) return true;
    const HMODULE m = GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    if (!m) return false;
    poll_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::PollName));
    request_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::RequestName));
    peers_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::PeersName));   // optional: no teammates without it
    stats_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::StatsName));   // optional: no 能力值 without it
    treeShare_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::TreeShareName));   // optional: no 天赋 of teammates
    treePeers_ = reinterpret_cast<void*>(GetProcAddress(m, relic_api::TreePeersName));
    bound_ = poll_ && request_;
    return bound_;
}
// the header every frame (murk, 品阶, the hero); the whole list when Core's sequence moved. The page keeps what it
// points at (selection, hover, the last pull, 卖出 marks) by uid. Returns true when the list was read again.
bool RelicUI::Sync(bool force) {
    using relic_api::Head; using relic_api::Rec;
    if (!Bind()) return false;
    const auto poll = reinterpret_cast<relic_api::Poll>(poll_);
    Head h{};
    uint32_t need = poll(&h, sizeof h);
    if (h.size != sizeof h) return false;
    coreLoaded_ = h.loaded != 0; inRun_ = h.inRun != 0; SetCoreHero(h.hero < kHeroCount ? h.hero : 0);
    if (h.murk >= 0) murk_ = h.murk;
    sigils_ = h.sigils;
    legalMine_ = uint8_t(h.legal & 3); legalRoom_ = uint8_t(h.legal >> 2 & 3);
    legalFollow_ = (h.legal & relic_api::LegalFollow) != 0; legalHold_ = (h.legal & relic_api::LegalHold) != 0;
    guardRoom_ = h.guardRoom; guardFollow_ = (h.guardFlags & relic_api::LegalFollow) != 0; guardHold_ = (h.guardFlags & relic_api::LegalHold) != 0;
    shopOn_ = h.inRun && h.shopOn; shopFree_ = h.shopFree; shopPaid_ = h.shopPaid != 0;
    unlocked_ = std::clamp<int>(h.unlocked, 1, kGrades); misses_ = h.misses;
    if (h.price > 0) gPrice = h.price;
    if (!force && h.seq == seq_ && buf_.size() >= sizeof h) return false;
    uint32_t got = 0;
    for (int tries = 0; tries < 4; ++tries) {
        buf_.assign(size_t(need) + 32 * sizeof(Rec), 0);
        got = poll(buf_.data(), uint32_t(buf_.size()));
        if (got <= buf_.size()) break;
        need = got;
    }
    const auto* hh = reinterpret_cast<const Head*>(buf_.data());
    if (got > buf_.size() || hh->size != sizeof(Head) || sizeof(Head) + (size_t(hh->count) + hh->histN) * sizeof(Rec) > buf_.size()) return false;
    const Rec* recs = reinterpret_cast<const Rec*>(hh + 1);
    history_.clear();
    for (uint32_t k = 0; k < hh->histN; ++k) history_.push_back(FromRec(recs[hh->count + k]));
    const uint32_t uSel = UidOf(sel_), uHover = UidOf(hover_), uLast = UidOf(lastLook_), uDrag = UidOf(dragIdx_), uPress = UidOf(pressIdx_),
                   uSeen = UidOf(seenIdx_), uDbg = UidOf(debugHover_), uCoreH = UidOf(coreHover_), uPick = UidOf(lastPick_);
    std::vector<uint32_t> uPulled;
    for (int i : pulled_) uPulled.push_back(UidOf(i));
    std::unordered_map<uint32_t, char> marked, looked;
    for (int i = 0; i < int(relics_.size()); ++i) {
        if (i < int(chosen_.size()) && chosen_[i]) marked[relics_[i].uid] = 1;
        if (relics_[i].lookedNew) looked[relics_[i].uid] = 1;
    }
    relics_.clear(); relics_.reserve(hh->count);
    std::unordered_map<uint32_t, int> at;
    at.reserve(hh->count * 2 + 1);
    for (uint32_t k = 0; k < hh->count; ++k) {
        Relic r = FromRec(recs[k]);
        r.lookedNew = looked.count(r.uid) != 0;
        at[r.uid] = int(k);
        relics_.push_back(r);
    }
    auto idx = [&](uint32_t u) { if (!u) return -1; const auto it = at.find(u); return it == at.end() ? -1 : it->second; };
    for (int a = 0; a < kHeroCount; ++a)
        for (int v = 0; v < kVesselCount; ++v)
            for (int s = 0; s < kSlots; ++s) equip_[a][v][s] = idx(hh->equip[a][v][s]);
    for (int a = 0; a < kHeroCount; ++a) vessel_[a] = hh->active[a] < kVesselCount ? hh->active[a] : 0;
    sel_ = idx(uSel); hover_ = idx(uHover); lastLook_ = idx(uLast); pressIdx_ = idx(uPress); seenIdx_ = idx(uSeen);
    debugHover_ = idx(uDbg); coreHover_ = idx(uCoreH); lastPick_ = idx(uPick);
    if (uDrag && (dragIdx_ = idx(uDrag)) < 0) dragFrom_ = -1;
    for (size_t i = 0; i < pulled_.size(); ++i) pulled_[i] = idx(uPulled[i]);
    chosen_.assign(relics_.size(), 0);
    for (auto& [u, c] : marked) if (const int i = idx(u); i >= 0) chosen_[i] = 1;
    seq_ = hh->seq;
    Refresh();
    return true;
}
int32_t RelicUI::Req(uint32_t op, int a, int b, int c, const uint32_t* uids, uint32_t n) {
    if (!Bind()) return relic_api::NotLoaded;
    relic_api::Req q{};
    q.size = sizeof q; q.op = op; q.a = a; q.b = b; q.c = c; q.n = std::min<uint32_t>(n, 100);
    for (uint32_t i = 0; i < q.n; ++i) q.uid[i] = uids[i];
    const int32_t st = reinterpret_cast<relic_api::Request>(request_)(&q);
    Sync(true);
    return st;
}
bool RelicUI::ReqOk(int32_t st) {
    using namespace relic_api;
    if (st == Ok) return true;
    Toast(st == NoMurk ? "所需暗痕不足。" : st == Full ? "遗物已达持有上限。" : st == NotLoaded ? "无法读取遗物。"
          : inRun_ ? "出击中无法变更。" : "无法进行这项操作。", true);
    Emit(AbyssUiCue::LayerLimit);
    return false;
}
namespace relic_record { void Tick(); }   // b: relic_record.h (the end of this file)
void RelicUI::Pump(int bestCleared, int runMode, int runLevel) {
    const unsigned long long now = GetTickCount64();
    if (now - pumpAt_ < 500) return;
    pumpAt_ = now;
    if (!Bind()) return;
    relic_api::Head h{};
    reinterpret_cast<relic_api::Poll>(poll_)(&h, sizeof h);
    coreLoaded_ = h.size == sizeof h && h.loaded != 0;   // PollInput's page keys wait for it (the page shut too)
    if (h.size != sizeof h || !h.loaded) return;
    auto send = [&](uint32_t op, int a, int b) {
        relic_api::Req q{};
        q.size = sizeof q; q.op = op; q.a = a; q.b = b;
        return reinterpret_cast<relic_api::Request>(request_)(&q) == relic_api::Ok;
    };
    if (bestCleared > sentCleared_ && send(relic_api::OpCleared, bestCleared, 0)) sentCleared_ = bestCleared;
    if ((h.legal & 3) != OffBits()) send(relic_api::OpLegal, OffBits(), 0);   // 设置's two switches (Core forgets them per session)
    if (h.guard != GuardSent()) send(relic_api::OpGuard, GuardSent(), 0);    //  防误卖, the same way
    if (!h.inRun && (runMode != sentMode_ || runLevel != sentLevel_) && send(relic_api::OpRunInfo, runMode, runLevel)) { sentMode_ = runMode; sentLevel_ = runLevel; }
    pSettleSeq_ = h.inRun ? 0 : h.settleSeq; pSettleN_ = h.inRun ? 0 : h.settleN;
    if (h.inRun && !wasInRun_) { runSettleSeq_ = h.settleSeq; resultSent_ = false; resultAt_ = 0; teamSeen_ = relicWait_ = kudosOff_ = false; kudos_.clear(); }
    if (!h.inRun && !sellLater_.empty() && !visible_) SellLater();   //  back at the hub: what 获得的遗物 marked 卖出
    wasInRun_ = h.inRun != 0;
    if (h.inRun && resultAt_ && !resultSent_ && send(relic_api::OpResult, 0, 0)) resultSent_ = true;
    if (treeDirty_) {
        relic_api::Req q{};
        q.size = sizeof q; q.op = relic_api::OpTree; q.a = treeHero_; q.n = treeN_;
        for (uint32_t i = 0; i < treeN_; ++i) q.uid[i] = treeAe_[i];
        if (reinterpret_cast<relic_api::Request>(request_)(&q) == relic_api::Ok) treeDirty_ = false;
    }
    if (deckDirty_) {
        relic_api::Req q{};
        q.size = sizeof q; q.op = relic_api::OpDeck; q.a = deckHero_; q.n = uint32_t(std::min(deck_.size(), std::size(q.uid)));
        std::copy_n(deck_.begin(), q.n, q.uid);
        const auto r = reinterpret_cast<relic_api::Request>(request_)(&q);
        if (r == relic_api::Ok || r == relic_api::Bad) deckDirty_ = false;   // Bad: a Core without it
    }
    if (startAsk_ && !treeDirty_) { startAsk_ = false; if (!h.inRun) send(relic_api::OpStart, 0, 0); }   // once; a run loads them anyway
    settleDue_ = h.inRun && h.settleSeq != runSettleSeq_ && h.settleN > 0;
    settleIn_ = h.inRun && h.settleSeq != runSettleSeq_;   //  settled, relics or none (Core bumps settleSeq either way)
    pOldNotice_ = h.oldNotice; pOldSold_ = h.oldSold; pOldMurk_ = h.oldMurk;
    relic_record::Tick();   // 战绩: the records the DM copies out
    SetCoreHero(h.hero < kHeroCount ? h.hero : coreRaw_);
    ShareTree();
    if (!h.inRun || select_) return;
}
void RelicUI::SetTree(int hero, const uint32_t* ae, uint32_t n) {
    n = std::min<uint32_t>(n, 64);
    if (hero == treeHero_ && n == treeN_ && !memcmp(ae, treeAe_, n * sizeof(uint32_t))) return;
    treeHero_ = hero; treeN_ = n; memcpy(treeAe_, ae, n * sizeof(uint32_t)); treeDirty_ = true;
}
void RelicUI::SetDeck(int hero, const std::vector<uint32_t>& goods) {
    if (hero == deckHero_ && goods == deck_) return;
    deckHero_ = hero; deck_ = goods; deckDirty_ = true;
}
void RelicUI::AtResult() { resultAt_ = GetTickCount64(); }
bool RelicUI::WantSettle() const {   // 设置 结算动画 off: 获得的遗物 alone
    return (settleDue_ || (teamDue_ && settleMode_ == 0)) && resultAt_ && GetTickCount64() - resultAt_ < 3000;
}
bool RelicUI::OpenSettle() {
    if (visible_ || !Bind()) return false;
    Sync(true);
    if (!coreLoaded_ || buf_.size() < sizeof(relic_api::Head)) return false;
    const auto* h = reinterpret_cast<const relic_api::Head*>(buf_.data());
    runSettleSeq_ = h->settleSeq; settleDue_ = teamDue_ = false;
    settle_.clear();
    for (uint32_t i = 0; i < h->settleN && i < 32; ++i) for (const Relic& r : relics_) if (r.uid == h->settle[i]) { settle_.push_back(r); break; }
    RateRun();   //  远征结算: 战绩 first when the run's players are known
    if (settleMode_ != 0 || teamSeen_) order_.clear();   // 设置 结算动画 off: no 战绩: or it was up after the shot)
    if (settle_.empty() && order_.empty()) return false;
    SettleMarksInit();
    setPage_ = order_.empty() ? 1 : 0; setTurn_ = 1; setFocus_ = -1; landCue_ = false;
    setCard_ = setLast_ = -1; setKeys_ = false; kudosFocus_ = -1; relicWait_ = false;
    teamSeen_ = teamSeen_ || !order_.empty();
    for (auto& k : kudos_) k.t = 9;
    settleOnly_ = true; settleOpen_ = true; settleT_ = 0; settleK_ = 0; settleTop_ = settleShown_ = 0; hintSettle_ = h->settleSeq;
    view_ = false; visible_ = true; closing_ = false; openT_ = 1;
    Emit(AbyssUiCue::PanelOpen);
    return true;
}
// 战绩 now (a won shot just ended); 获得的遗物 joins it when Core has settled (FillSettle)
bool RelicUI::OpenTeamNow() {
    if (visible_ || !Bind()) return false;
    Sync(true);
    if (!coreLoaded_ || buf_.size() < sizeof(relic_api::Head)) return false;
    RateRun();
    if (order_.empty()) return false;
    settle_.clear(); setSell_.clear();
    teamSeen_ = relicWait_ = true; teamDue_ = false;
    for (auto& k : kudos_) k.t = 9;   // the ones in before it opened: counted, no flight
    setPage_ = 0; setTurn_ = 1; setFocus_ = -1; landCue_ = false;
    setCard_ = setLast_ = -1; setKeys_ = false; kudosFocus_ = -1;
    settleOnly_ = true; settleOpen_ = true; settleT_ = 0; settleK_ = 0; settleTop_ = settleShown_ = 0;
    view_ = false; visible_ = true; closing_ = false; openT_ = 1;
    Emit(AbyssUiCue::PanelOpen);
    return true;
}
void RelicUI::FillSettle() {
    relicWait_ = false;
    if (buf_.size() < sizeof(relic_api::Head)) return;
    const auto* h = reinterpret_cast<const relic_api::Head*>(buf_.data());
    runSettleSeq_ = hintSettle_ = h->settleSeq; settleDue_ = settleIn_ = false;
    settle_.clear();
    for (uint32_t i = 0; i < h->settleN && i < 32; ++i) for (const Relic& r : relics_) if (r.uid == h->settle[i]) { settle_.push_back(r); break; }
    SettleMarksInit();
}
//  at the hub: the ones 获得的遗物 marked 卖出 in the run (a 喜爱 or an equip since keeps one)
void RelicUI::SellLater() {
    std::vector<uint32_t> us, go;
    us.swap(sellLater_);
    Sync(true);
    if (!coreLoaded_) return;
    const int before = int(relics_.size());
    int paid = 0;
    for (uint32_t u : us) {
        for (int idx = 0; idx < before; ++idx)
            if (relics_[idx].uid == u) { if (Sellable(idx)) { go.push_back(u); paid += !relics_[idx].made; } break; }
    }
    for (size_t k = 0; k < go.size(); k += 100)
        if (Req(relic_api::OpSell, 0, 0, 0, go.data() + k, uint32_t(std::min<size_t>(100, go.size() - k))) != relic_api::Ok) break;
    const int sold = std::max(0, before - int(relics_.size()));
    if (!sold) return;
    char t[96];
    sprintf_s(t, "已卖出 %d 件遗物，获得 %s 暗痕。", sold, Num(std::min(sold, paid) * SellPrice()).c_str());
    soldHint_ = t;
}
const char* RelicUI::TakeHint(const char* key) {
    if (!bound_ || visible_) return nullptr;
    if (!soldHint_.empty()) { hint_.swap(soldHint_); soldHint_.clear(); return hint_.c_str(); }
    char b[160];
    if (pOldNotice_) {   // once: the old relics went for 暗痕 (the launcher's backup was there first)
        pOldNotice_ = 0;
        relic_api::Req q{}; q.size = sizeof q; q.op = relic_api::OpOldSeen;
        reinterpret_cast<relic_api::Request>(request_)(&q);
        sprintf_s(b, "旧遗物 %u 件已卖出，获得 %s 暗痕。存档已备份。", pOldSold_, Num(pOldMurk_).c_str());
        hint_ = b; return hint_.c_str();
    }
    if (pSettleN_ && pSettleSeq_ != hintSettle_) {
        hintSettle_ = pSettleSeq_;
        if (!hintOn_) return nullptr;   // 设置: 获得遗物提示 off
        sprintf_s(b, "获得了 %u 件遗物　%s 查看", pSettleN_, key);
        hint_ = b; return hint_.c_str();
    }
    return nullptr;
}
//  新手引导 (ui_guide.h): what changed for someone who knew the old relics, on 装备: what differs from the game's
// relics (+ the sale when this save had one), the sockets, 核心遗物, the totals' tips, where relics come from (抽取),
// 品阶 (强化), 图鉴, 方案
void RelicUI::GuideStart(int from) {
    if (tab_ != 0) SwitchTab(0);
    socket_ = -1; sellMode_ = false; filterOpen_ = false; condPick_ = -1; keysOnGrid_ = vesselFocus_ = saveFocus_ = false;
    std::vector<uiguide::Step> v;
    {   // b: what differs from the game's own relics, the 旧遗物 sale first when this save had one
        std::string t;
        if (pOldSold_) {
            char b[160];
            sprintf_s(b, "旧遗物 %u 件已卖出，获得 %s 暗痕。存档已备份。\n\n", pOldSold_, Num(pOldMurk_).c_str());
            t = b;
        }
        t += "格子不分颜色。遗物有 I～VI 品阶，可以强化。\n"
             "每件一条特色、两条数值，没有深层遗物。\n"
             "角色专属和出击效果移到了天赋树。\n"
             "商店不卖遗物，改用暗痕抽取。";
        v.push_back({0, 0, 0, 0, "遗物已改版", t});
    }
    const float sx = kSlotX0 - 12, sy = kSlotRowY[0] - 8;
    v.push_back({sx, sy, kSlotX0 + 2 * kSlotStep + kSlotW + 12 - sx, kSlotRowY[1] + kSlotH + 8 - sy, "装备遗物", "点右边的遗物装上，拖动换位。"});
    v.push_back({kCoreSX - 24, kCoreSY - 40, kCoreSW + 48, kCoreSH + 82, "核心遗物", "改变整局玩法，强力但有代价。"});
    // b: the totals' tips (SumCard: what it is, the equipped lines behind it) and the drag preview
    v.push_back({kLeftX - 6, kSumY - 6, kLeftW + 12, kFooterY - 22 - kSumY, "遗物带来的效果", "鼠标停在一项上看详情。\n拖动遗物时显示装上后的变化。"});
    v.push_back({TabX(2), kTabY, kTabW, kTabH, "获得遗物", "出击结算掉落，也能用暗痕抽取。"});
    v.push_back({TabX(1), kTabY, kTabW, kTabH, "品阶", "首次通关深渊 1、4、7、9、12 解锁更高品阶。\n强化只升品阶，词条不变。"});
    v.push_back({TabX(3), kTabY, kTabW, kTabH, "图鉴", "所有词条和各品阶数值。"});
    v.push_back({TabX(5), kTabY, kTabW, kTabH, "方案", "遗物和天赋树存成一套，一键套用。\n可以用方案码分享。"});
    uiguide::Start(guide_, std::move(v), from);
    guideDue_ = guideForce_ = false;
}
bool RelicUI::GuideFrame(const UiInput& in) {
    if (guideDue_ && !closing_ && openT_ >= 1 && !settleOpen_ && !confirmOpen_ && !sigilOpen_ && !recastOpen_ && !planSaving_ && vesselNaming_ < 0 && pullT_ < 0 && dragIdx_ < 0)
        GuideStart(0);
    uiguide::Tick(guide_, debugFreeze_ ? 0.f : dt_);
    if (closing_ || !guide_.Live()) return false;
    const uiguide::Result r = uiguide::Input(guide_, in, guideMouse_);
    if (r == uiguide::kDone) { uiguide::SetSeen(guideIni_, L"relic", true); Emit(AbyssUiCue::Confirm); }
    else if (r == uiguide::kNext) Emit(AbyssUiCue::Navigate);
    return true;   // this frame's keys were the guide's, the last press too
}
static int IndexOf(const std::vector<Relic>& v, uint32_t uid) {
    if (!uid) return -1;
    for (int i = 0; i < int(v.size()); ++i) if (v[i].uid == uid) return i;
    return -1;
}

// ============================================================ data
int RelicUI::FitColor() const {
    if (tab_ != 0 || socket_ < 0 || socket_ == kCore) return -1;
    const uint8_t c = SocketColor(socket_);
    return c == kAny ? -1 : c;
}
bool RelicUI::Passes(const Relic& r, int idx) const {
    const Filter& f = filter_;
    if (r.IsCore()) return false;   // 核心遗物 are chosen in the 核心遗物 view (no 强化)
    if (!r.IsCore()) {
        const int fit = FitColor();
        if (fit >= 0 && r.color != fit) return false;
        if (f.colors && !((f.colors >> r.color) & 1)) return false;
    }
    if (f.grades && !((f.grades >> r.grade) & 1)) return false;
    if (f.fav && !r.fav) return false;
    if (f.unequipped && inUse_[idx]) return false;
    if (f.equipped && !inUse_[idx]) return false;
    if (f.fresh && !r.fresh && !r.lookedNew) return false;   // looked at while listed: stays until the filter goes
    if (!f.lines.empty() && !LinesHit(r, f.lines, f.need, f.must)) return false;   //  至少 N 条 of the lines picked; 必须
    if (f.autoFav && !AutoHit(r, 0)) return false;   //  自动喜爱's 组合, as set on 抽取 now
    return true;
}
void RelicUI::Refresh() {
    if (!filter_.fresh) for (auto& r : relics_) r.lookedNew = false;
    inUse_.assign(relics_.size(), 0);
    for (auto& h : equip_) for (auto& v : h) for (int s : v) if (s >= 0 && s < int(relics_.size())) inUse_[s] = 1;
    shown_.clear();
    for (int i = 0; i < int(relics_.size()); ++i) if (Passes(relics_[i], i)) shown_.push_back(i);
    // 强化 puts 已装备 first in every order: this vessel by socket, then the other vessels, then the rest
    // (装备 keeps its order: the sockets already show what is worn, and each equip would move the list under the cursor)
    std::vector<int> worn(relics_.size(), 0);
    if (tab_ == 1) {
        for (int i = 0; i < int(relics_.size()); ++i) worn[i] = inUse_[i] ? kSlots : kSlots + 1;
        for (int s = 0; s < kSlots; ++s) { const int e = EquippedAt(s); if (e >= 0 && e < int(relics_.size())) worn[e] = s; }
    }
    std::stable_sort(shown_.begin(), shown_.end(), [&](int a, int b) {
        if (worn[a] != worn[b]) return worn[a] < worn[b];
        const Relic &x = relics_[a], &y = relics_[b];
        int kx = 0, ky = 0;
        switch (sort_) {
        case 1: kx = -x.grade; ky = -y.grade; break;
        case 2: kx = (x.IsCore() ? 4 : x.color) * 10 - x.grade; ky = (y.IsCore() ? 4 : y.color) * 10 - y.grade; break;
        case 3: kx = (x.IsCore() ? 999 : x.func) * 10 - x.grade; ky = (y.IsCore() ? 999 : y.func) * 10 - y.grade; break;
        }
        if (kx != ky) return kx < ky;
        return x.got > y.got;   // newest first
    });
    scroll_ = std::clamp(scroll_, 0, std::max(0, (int(shown_.size()) + kCols - 1) / kCols - kRowsVisible));
    if (chosen_.size() != relics_.size()) chosen_.resize(relics_.size(), 0);
}
std::vector<int> RelicUI::CoreCopies(int engine) const {
    std::vector<int> v;
    for (int i = 0; i < int(relics_.size()); ++i) if (relics_[i].core == engine) v.push_back(i);
    std::stable_sort(v.begin(), v.end(), [&](int a, int b) {
        const Relic &x = relics_[a], &y = relics_[b];
        if (x.IsBlank() != y.IsBlank()) return x.IsBlank();
        if (x.grade != y.grade) return x.grade > y.grade;
        return x.got > y.got;
    });
    return v;
}
void RelicUI::SyncCore() {
    const int eq = EquippedAt(kCore);
    if (eq >= 0) coreEngine_ = relics_[eq].core;
    const auto v = CoreCopies(coreEngine_);
    coreRow_ = 0;
    for (int i = 0; i < int(v.size()); ++i) if (v[i] == eq) coreRow_ = i;
    coreScroll_ = std::clamp(coreRow_ - kCopyRows + 1, 0, std::max(0, int(v.size()) - kCopyRows));
    CoreEngineInView(true);
}
// the strip moves only as far as it must to show the chosen engine (snap: no slide, the page just opened)
void RelicUI::CoreEngineInView(bool snap) {
    coreEngFirst_ = std::clamp(std::clamp(coreEngFirst_, coreEngine_ - kEngShown + 1, coreEngine_), 0, kEngLast);
    if (snap) coreEngOff_ = float(coreEngFirst_);
}
int RelicUI::Looked() const {
    if (dragIdx_ >= 0) return dragIdx_;
    if (sellMode_) return -1;   // 卖出: nothing goes in (the 核心遗物 view too)
    if (CoreMode()) {
        if (coreHover_ >= 0) return coreHover_;
        if (debugHover_ >= 0) return debugHover_;
        if (!keysOnGrid_) return -1;
        const auto v = CoreCopies(coreEngine_);
        return coreRow_ < int(v.size()) ? v[coreRow_] : -1;
    }
    return hover_ >= 0 ? hover_ : debugHover_ >= 0 ? debugHover_ : (keysOnGrid_ ? sel_ : -1);
}
int RelicUI::DetailIdx() const {
    if (dragIdx_ >= 0) return dragIdx_;
    if (hover_ >= 0) return hover_;
    if (debugHover_ >= 0) return debugHover_;
    if (tab_ == 0 && hoverSocket_ >= 0 && EquippedAt(hoverSocket_) >= 0) return EquippedAt(hoverSocket_);
    if (sel_ >= 0 && (tab_ != 0 || keysOnGrid_)) return sel_;
    if (tab_ == 0 && socket_ >= 0 && EquippedAt(socket_) >= 0) return EquippedAt(socket_);
    if (tab_ == 0 && lastLook_ >= 0 && lastLook_ < int(relics_.size())) return lastLook_;
    return sel_;
}
void RelicUI::SwitchTab(int t) {
    if (t == tab_) return;
    tabDir_ = TabPos(t) > TabPos(tab_) ? 1 : -1;
    tabFrom_ = TabX(tab_);
    tab_ = t; tabT_ = 0; tabFade_ = 0; scroll_ = 0; lastLook_ = -1;
    if (tab_ != 1) filter_.cores = false;
    sellMode_ = false;
    if (tab_ != 0 && socket_ == kCore) socket_ = -1;
    if (PlanTab()) PlanEnter();
    Refresh();
    if (tab_ == 1) {
        if (sel_ < 0 || relics_[sel_].IsBlank()) sel_ = shown_.empty() ? -1 : shown_[0];
        target_ = MaxTarget();
    }
    Emit(AbyssUiCue::PageSwitch);
}
RelicUI::SlotView RelicUI::Preview() const {
    SlotView v;
    if (tab_ != 0 || view_) return v;
    if (dragIdx_ >= 0) {   // dragged: the socket under the mouse if it fits; off the sockets = taken off
        v.idx = dragIdx_; v.from = dragFrom_;
        const int over = debugDropAt_ > -2 ? debugDropAt_ : SocketAt(mouse_);
        if (over >= 0 && over != dragFrom_ && FitsAt(over, relics_[dragIdx_])) {
            v.at = over;
            const int there = EquippedAt(over);
            if (dragFrom_ >= 0 && there >= 0 && FitsAt(dragFrom_, relics_[there])) v.back = there;
        } else if (over < 0 && dragFrom_ >= 0) v.off = true;
        return v;
    }
    //a relic looked at
    // (mouse / keys) no longer goes into a socket or the totals; TargetSocket() lights the socket it would go to
    return v;
}
int RelicUI::TargetSocket() const {
    if (tab_ != 0 || view_ || dragIdx_ >= 0 || sellMode_) return -1;
    const int look = Looked();
    return look >= 0 && look < int(relics_.size()) && SocketOf(look) < 0 ? Into(look) : -1;
}
int RelicUI::ViewAt(const SlotView& v, int s) const {
    const int eq = EquippedAt(s);
    if (v.at >= 0) {
        if (s == v.at) return v.idx;
        if (s == v.from) return v.back;
        return eq == v.idx ? -1 : eq;
    }
    if (v.off && s == v.from) return -1;
    return eq;
}
relic::Totals RelicUI::TotalsOf(const SlotView* v) const {
    Totals t;
    for (int s = 0; s < 6; ++s) {
        const int r = v ? ViewAt(*v, s) : Counted(s);
        if (r >= 0) AddRelic(t, R(r));
    }
    return t;
}
int RelicUI::SocketOf(int idx) const {
    for (int s = 0; s < kSlots; ++s) if (EquippedAt(s) == idx) return s;
    return -1;
}
std::string RelicUI::VesselOf(int idx) const {
    for (int hh = 0; hh < kHeroCount; ++hh)
        for (int v = 0; v < kVesselCount; ++v) {
            if (hh == hero_ && v == vessel_[hero_]) continue;
            for (int s2 = 0; s2 < kSlots; ++s2)
                if (equip_[hh][v][s2] == idx) { char b[64]; snprintf(b, sizeof b, kVesselKind[v], kHeroName[hh]); return b; }
        }
    return "";
}
int RelicUI::Into(int idx) const {
    if (idx < 0) return -1;
    const Relic& r = relics_[idx];
    if (r.IsCore()) return kCore;
    if (socket_ >= 0 && socket_ != kCore && FitsAt(socket_, r)) return socket_;
    for (int s = 0; s < 6; ++s) if (EquippedAt(s) < 0 && FitsAt(s, r)) return s;
    for (int s = 0; s < 6; ++s) if (FitsAt(s, r)) return s;
    return -1;
}
std::string RelicUI::RelicName(const Relic& r) const {
    if (r.IsCore()) return kEngines[r.core].item;
    return std::string(kSizeName[r.Size()]) + "的" + kColorName[r.color] + "情景";
}
void RelicUI::Equip(int socket, int idx, ImVec2 from, float size) {
    const int was = equip_[hero_][vessel_[hero_]][socket];
    const uint32_t u = UidOf(idx), uWas = UidOf(was);
    const Relic wasR = was >= 0 ? relics_[was] : Relic{};
    if (!ReqOk(Req(relic_api::OpEquip, hero_, vessel_[hero_], socket, u ? &u : nullptr, u ? 1 : 0))) return;
    idx = IndexOf(relics_, u);
    if (uWas && uWas != u) {   // what it held fades where it was (taken off by a drag: where it was let go)
        float x, y, w, h;
        SlotRect(socket, &x, &y, &w, &h);
        Fx f; f.kind = 2; f.t = 0; f.dur = .32f; f.r = wasR; f.socket = socket; f.s0 = w * .96f; f.s1 = w;
        f.a = idx < 0 && from.x >= 0 ? from : SlotCenter(socket);
        fx_.push_back(f);
    }
    if (idx >= 0) SpawnFly(idx, from, socket, size > 0 ? size : kCell * .96f);
    Refresh();
}
// a relic flies from where it was (from.x < 0: it only lands) into the socket on a low arc; the socket flashes
void RelicUI::SpawnFly(int idx, ImVec2 from, int socket, float size) {
    float x, y, w, h;
    SlotRect(socket, &x, &y, &w, &h);
    const Relic& r = relics_[idx];
    const Rgb c = socket == kCore ? kCoreGold : Mix(kColorRgb[r.color], {255, 255, 255}, .3f);
    float delay = 0;
    if (from.x >= 0) {
        Fx f; f.kind = 0; f.t = 0; f.dur = .26f; f.a = from; f.b = SlotCenter(socket); f.s0 = size; f.s1 = w * .96f;
        f.r = r; f.socket = socket; f.idx = idx;
        fx_.push_back(f);
        delay = f.dur;
    }
    Fx l; l.kind = 1; l.t = -delay; l.dur = .55f; l.a = SlotCenter(socket); l.s0 = w; l.socket = socket; l.c = {c.r, c.g, c.b, 0};
    fx_.push_back(l);
}
bool RelicUI::Flying(int s) const {
    for (auto& f : fx_) if (f.kind == 0 && f.socket == s && f.t < f.dur) return true;
    return false;
}
ImVec2 RelicUI::SlotCenter(int s) const {
    float x, y, w, h;
    SlotRect(s, &x, &y, &w, &h);
    return {x + w * .5f, y + h * .5f};
}
bool RelicUI::CellCenter(int idx, ImVec2* c) const {
    const auto it = std::find(shown_.begin(), shown_.end(), idx);
    if (it == shown_.end()) return false;
    const int k = int(it - shown_.begin()), row = k / kCols - scroll_;
    if (row < 0 || row >= kRowsVisible) return false;
    *c = {kListX + (k % kCols) * kColStep + kCell * .5f, kGridY + row * kRowStep + kCellH * .5f};
    return true;
}
bool RelicUI::InBox(int k) const {
    if (keyFrom_ >= 0 && keyMoved_) return k >= std::min(keyFrom_, keyAt_) && k <= std::max(keyFrom_, keyAt_);
    if (!boxOn_ || !boxMoved_) return false;
    const float mx = mouse_.x, my = mouse_.y + scroll_ * kRowStep;
    const float x0 = std::min(boxAt_.x, mx), x1 = std::max(boxAt_.x, mx), y0 = std::min(boxAt_.y, my), y1 = std::max(boxAt_.y, my);
    const float cx = kListX + (k % kCols) * kColStep, cy = kGridY + (k / kCols) * kRowStep;
    return cx < x1 && cx + kCell > x0 && cy < y1 && cy + kCellH > y0;
}
int RelicUI::SocketAt(ImVec2 m) const {
    for (int s = 0; s < kSlots; ++s) {
        float x, y, w, h;
        SlotRect(s, &x, &y, &w, &h);
        if (Hit(m, x - 6, y - 6, w + 12, h + 12)) return s;
    }
    return -1;
}
void RelicUI::Activate(int idx) {
    if (idx < 0) return;
    const int at = SocketOf(idx);
    if (at >= 0) { Equip(at, -1); Emit(AbyssUiCue::Cancel); return; }
    const int s = Into(idx);
    if (s < 0) { Toast("这个器皿没有可以装备这件遗物的位置。", true); Emit(AbyssUiCue::LayerLimit); return; }
    ImVec2 from{-1, -1};
    CellCenter(idx, &from);
    Equip(s, idx, from);
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::Drop(int idx, int from, int to) {
    if (idx < 0 || to == from) return;
    if (to < 0) {   // off the sockets: take it off
        if (from >= 0) { Equip(from, -1, mouse_); Emit(AbyssUiCue::Cancel); }
        return;
    }
    const Relic& r = relics_[idx];
    if (!FitsAt(to, r)) { Toast("无法装备在这个位置。", true); Emit(AbyssUiCue::LayerLimit); return; }
    const int there = EquippedAt(to);
    Equip(to, idx, mouse_, kCell * 1.08f);
    if (from >= 0 && there >= 0 && FitsAt(from, relics_[there])) {   // socket onto socket: swap (it flies across, no fade)
        const uint32_t got = relics_[there].got;
        fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [&](const Fx& f) { return f.kind == 2 && f.r.got == got; }), fx_.end());
        float x, y, w, h;
        SlotRect(to, &x, &y, &w, &h);
        Equip(from, there, SlotCenter(to), w * .96f);
    }
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::OpenUpgrade(int idx) {
    if (idx < 0 || relics_[idx].IsCore()) return;
    sel_ = idx;
    if (relics_[idx].IsCore()) filter_.cores = true;
    keysOnGrid_ = true;
    SwitchTab(1);
    // the grid shows it
    const auto it = std::find(shown_.begin(), shown_.end(), idx);
    if (it != shown_.end()) scroll_ = std::max(0, int(it - shown_.begin()) / kCols - 1);
    target_ = MaxTarget();
}
bool RelicUI::Sellable(int idx) const {
    const Relic& r = relics_[idx];
    return !r.fav && !inUse_[idx] && !r.IsBlank();
}
bool RelicUI::Pickable(int idx) const { return favPick_ ? !relics_[idx].IsBlank() : Sellable(idx); }
void RelicUI::SetFavPick(bool on) {
    if (favPick_ == on) return;
    favPick_ = on;
    boxOn_ = boxMoved_ = false; keyFrom_ = -1; keyMoved_ = false;
    std::vector<int> was;   // back on 卖出: the ones it can't take let go, 每种留一件 as it is
    for (int i = 0; i < int(relics_.size()) && i < int(chosen_.size()); ++i) if (chosen_[i]) { was.push_back(i); chosen_[i] = 0; }
    ChooseMany(was, 1);
    Emit(AbyssUiCue::Navigate);
}
void RelicUI::PickTitle(float* favX, float* endX) const {   // 卖出｜喜爱 (bold 24), a hairline between
    const float x = kListX + TextW(bold_, 24, "卖出") + 25;
    if (favX) *favX = x;
    if (endX) *endX = x + TextW(bold_, 24, "喜爱");
}
void RelicUI::FavChosen(bool on) {
    int picked = 0;
    std::vector<uint32_t> us;
    for (int i = 0; i < int(relics_.size()) && i < int(chosen_.size()); ++i)
        if (chosen_[i] && Pickable(i)) { ++picked; if (relics_[i].fav != on) us.push_back(relics_[i].uid); }
    if (!picked) { Toast("没有选择遗物。", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (us.empty()) { Toast(on ? "选择的遗物已经都是“喜爱”。" : "选择的遗物都没有登记成“喜爱”。", true); Emit(AbyssUiCue::LayerLimit); return; }
    // the stars come down / lift where they show (taken now: with 筛选 喜爱 the ones taken back leave the list)
    std::vector<std::pair<int, ImVec2>> at;
    if (CoreMode()) {
        const auto cs = CoreCopies(coreEngine_);
        for (int r = 0; r < kCopyRows && coreScroll_ + r < int(cs.size()); ++r) at.push_back({cs[coreScroll_ + r], {kCopyFavX, kCopyY + r * kCopyRowH + (kCopyRowH - 8) * .5f}});
    } else
        for (int i : shown_) { ImVec2 c; if (CellCenter(i, &c)) at.push_back({i, {c.x - kCell * .5f + 15, c.y + kCellH * .5f - 15}}); }
    int k = 0;
    for (const auto& [i, p] : at) {
        if (!chosen_[i] || !Pickable(i) || relics_[i].fav == on || k >= 48) continue;
        Fx f; f.kind = 5; f.t = -.02f * k; f.dur = .45f; f.a = p; f.s0 = on ? 1.f : 0.f; fx_.push_back(f);
        ++k;
    }
    int done = 0;
    for (size_t j = 0; j < us.size(); j += 100) {
        const uint32_t m = uint32_t(std::min<size_t>(100, us.size() - j));
        if (!ReqOk(Req(relic_api::OpFav, on ? 1 : 0, 0, 0, us.data() + j, m))) break;
        done += int(m);
    }
    chosen_.assign(relics_.size(), 0);
    Refresh();
    if (!done) return;
    char t[96]; sprintf_s(t, on ? "已将 %d 件遗物登记成“喜爱”。" : "已取消 %d 件遗物的“喜爱”。", done);
    Toast(t);
    Emit(AbyssUiCue::Confirm);
}
std::vector<int> RelicUI::KindOf() const {   //  每种留一件: identical = colour, 特色, the numbers (any order), 品阶, 自制
    std::map<std::array<int, 8>, int> ids;
    std::vector<int> kind(relics_.size());
    for (size_t i = 0; i < relics_.size(); ++i) {
        const Relic& r = relics_[i];
        std::array<int, 3> v = {r.val[0], r.val[1], r.val[2]};
        if (!r.IsCore()) std::sort(v.begin(), v.end());   // 核心遗物: its 调律 slots keep their order
        const std::array<int, 8> key = {r.core, r.color, r.func, v[0], v[1], v[2], r.grade, r.made ? 1 : 0};
        kind[i] = ids.emplace(key, int(ids.size())).first->second;
    }
    return kind;
}
int RelicUI::ChooseMany(const std::vector<int>& idx, char set) {
    int n = 0;
    if (!set || !keepOne_ || favPick_) {   //  喜爱: no 每种留一件
        for (int i : idx) if (i >= 0 && i < int(chosen_.size()) && Pickable(i)) { chosen_[i] = set; ++n; }
        return n;
    }
    const auto kind = KindOf();
    std::vector<int> left(relics_.size(), 0);   // per kind: copies not chosen
    for (int i = 0; i < int(relics_.size()); ++i) left[kind[i]] += !chosen_[i];
    std::vector<int> order;
    for (int i : idx) if (i >= 0 && i < int(chosen_.size()) && Pickable(i)) { if (chosen_[i]) ++n; else order.push_back(i); }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return relics_[a].got > relics_[b].got; });   // the oldest stays
    for (int i : order) {
        if (left[kind[i]] <= 1) continue;
        chosen_[i] = 1; --left[kind[i]]; ++n;
    }
    return n;
}
//every 非常规 relic that can be sold (not 喜爱, not in a vessel; under any filter) chosen,
// and the 卖出 check open; 取消 there leaves them chosen in 卖出
int RelicUI::BadSellable() const {
    int n = 0;
    for (int i = 0; i < int(relics_.size()); ++i) n += relics_[i].bad && Sellable(i);
    return n;
}
void RelicUI::ChooseBad() {
    sellMode_ = true; favPick_ = false; boxOn_ = false; lastPick_ = -1; keyFrom_ = -1;
    chosen_.assign(relics_.size(), 0);
    for (int i = 0; i < int(relics_.size()); ++i) if (relics_[i].bad && Sellable(i)) chosen_[i] = 1;
    confirmOpen_ = true; gConfirmFocus = 1; Emit(AbyssUiCue::PanelOpen);
}
void RelicUI::SellChosen(bool fx) {
    if (fx) {   // what's on screen fades, its murk flies up to the number (the number waits for it)
        const ImVec2 dst{1755, 68};
        std::vector<std::pair<int, ImVec2>> at;   // the cells, or the 核心遗物 rows (their icons)
        if (CoreMode()) {
            const auto cs = CoreCopies(coreEngine_);
            for (int i = 0; i < kCopyRows && coreScroll_ + i < int(cs.size()); ++i) at.push_back({cs[coreScroll_ + i], {kListX + 42, kCopyY + i * kCopyRowH + (kCopyRowH - 8) * .5f}});
        } else
            for (int i : shown_) { ImVec2 c; if (CellCenter(i, &c)) at.push_back({i, c}); }
        int k = 0;
        for (const auto& [i, c] : at) {
            if (i >= int(chosen_.size()) || !chosen_[i] || !Sellable(i) || k >= 48) continue;
            Fx gh; gh.kind = 2; gh.t = 0; gh.dur = .3f; gh.a = c; gh.s0 = CoreMode() ? 62 : kCell * .96f; gh.r = relics_[i];
            fx_.push_back(gh);
            Fx m; m.kind = 3; m.t = -.1f - .02f * k; m.dur = .72f; m.a = c; m.b = dst; m.s0 = float((k * 37) % 160 - 80);
            m.c = {200, 170, 255, 0};
            fx_.push_back(m);
            ++k;
        }
        if (k) {
            murkHold_ = .1f + .02f * (k - 1) + .72f;
            Fx pl; pl.kind = 4; pl.t = -(.1f + .72f) + .05f; pl.dur = .5f + .02f * (k - 1); pl.a = dst;
            fx_.push_back(pl);
        }
    }
    std::vector<uint32_t> us;
    int paid = 0;   // 自制 ones sell for nothing
    for (int i = 0; i < int(relics_.size()); ++i) if (i < int(chosen_.size()) && chosen_[i] && Sellable(i)) { us.push_back(relics_[i].uid); paid += !relics_[i].made; }
    const int before = int(relics_.size());
    for (size_t k = 0; k < us.size(); k += 100) {
        const int32_t st = Req(relic_api::OpSell, 0, 0, 0, us.data() + k, uint32_t(std::min<size_t>(100, us.size() - k)));
        if (st != relic_api::Ok) { ReqOk(st); break; }
    }
    const int sold = std::max(0, before - int(relics_.size()));
    hover_ = debugHover_ = lastLook_ = -1;
    const int gain = std::min(sold, paid) * SellPrice();
    chosen_.assign(relics_.size(), 0);
    sellMode_ = false;
    Refresh();
    char t[96]; sprintf_s(t, "已卖出 %d 件遗物，获得 %s 暗痕。", sold, Num(gain).c_str());
    Toast(t);
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::SellPulled() {
    const int n = int(pulledCopy_.size());
    const ImVec2 dst{1755, 68};
    chosen_.assign(relics_.size(), 0);
    int k = 0;
    for (int i = 0; i < n && i < int(pullSell_.size()); ++i) {
        const int idx = pulled_[i];
        if (!pullSell_[i] || idx < 0 || !Sellable(idx)) continue;
        chosen_[idx] = 1;
        const Card c = CardAt(i, n);
        Fx gh; gh.kind = 2; gh.t = 0; gh.dur = .3f; gh.a = {c.cx, c.cy}; gh.s0 = c.isz; gh.r = relics_[idx];
        fx_.push_back(gh);
        for (int j = 0; j < 3; ++j) {
            Fx m; m.kind = 3; m.t = -.1f - .03f * (k * 3 + j); m.dur = .72f; m.a = {c.cx, c.cy}; m.b = dst; m.s0 = float(((k * 3 + j) * 37) % 160 - 80);
            m.c = {200, 170, 255, 0};
            fx_.push_back(m);
        }
        ++k;
    }
    pullSell_.assign(n, 0);
    if (!k) return;
    murkHold_ = .1f + .03f * (k * 3 - 1) + .72f;
    Fx pl; pl.kind = 4; pl.t = -(.1f + .72f) + .05f; pl.dur = .5f + .03f * (k * 3 - 1); pl.a = dst;
    fx_.push_back(pl);
    SellChosen(false);
}
void RelicUI::ToggleFav(int idx, ImVec2 at) {
    if (idx < 0 || idx >= int(relics_.size())) return;
    const uint32_t u = relics_[idx].uid;
    if (!ReqOk(Req(relic_api::OpFav, relics_[idx].fav ? 0 : 1, 0, 0, &u, 1))) return;
    if ((idx = IndexOf(relics_, u)) < 0) return;
    Relic& r = relics_[idx];
    if (at.x < 0) {   // the star it shows: the detail box, else its cell
        ImVec2 c;
        if (tab_ != 2 && idx == DetailIdx()) at = {kFavX + 22, kFavY + kFavH * .5f};
        else if (CellCenter(idx, &c)) at = {c.x - kCell * .5f + 15, c.y + kCellH * .5f - 15};
    }
    if (at.x >= 0) { Fx f; f.kind = 5; f.t = 0; f.dur = .45f; f.a = at; f.s0 = r.fav ? 1.f : 0.f; fx_.push_back(f); }
    Toast(r.fav ? "已登记成“喜爱”。" : "已取消“喜爱”。");
    Emit(AbyssUiCue::Navigate);
    Refresh();
}
int RelicUI::MaxTarget() const {
    if (sel_ < 0 || sel_ >= int(relics_.size()) || relics_[sel_].IsCore()) return 0;
    return std::max(int(relics_[sel_].grade), unlocked_);
}
void RelicUI::Upgrade() {
    if (sel_ < 0 || sel_ >= int(relics_.size())) return;
    const Relic& r = relics_[sel_];
    if (r.IsCore()) return;
    if (r.bad || r.made) { Toast(r.bad ? "非常规遗物无法强化。" : "自制遗物无法强化。", true); Emit(AbyssUiCue::LayerLimit); return; }   // Core refuses them
    if (r.grade >= unlocked_) { Toast("这件遗物已强化到上限。", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (target_ <= r.grade) return;
    const int cost = UpgradeCost(r.grade, target_);
    if (murk_ < cost) { Toast("所需暗痕不足。", true); Emit(AbyssUiCue::LayerLimit); return; }
    const int from = r.grade;
    const uint32_t u = r.uid;
    if (!ReqOk(Req(relic_api::OpUpgrade, target_, 0, 0, &u, 1))) return;
    sel_ = IndexOf(relics_, u);
    upFrom_ = from;
    upFx_ = 0;
    target_ = MaxTarget();
    Toast("已强化遗物。");
    Emit(AbyssUiCue::SecondConfirm);
    Refresh();
}
void RelicUI::Pull(int n) {
    const int cost = n * Price();
    if (murk_ < cost) { Toast("所需暗痕不足。", true); Emit(AbyssUiCue::LayerLimit); return; }
    const int missesBefore = misses_;
    std::vector<uint32_t> ban;   //  排除
    for (int e : ban_) ban.push_back(BanKeyOf(e));
    if (!ReqOk(Req(relic_api::OpDraw, n, drawColor_, -1, ban.data(), uint32_t(ban.size())))) return;
    missesShown_ = missesBefore;
    std::vector<uint32_t> drawn;
    if (buf_.size() >= sizeof(relic_api::Head)) {
        const auto* h = reinterpret_cast<const relic_api::Head*>(buf_.data());
        for (uint32_t i = 0; i < h->drawN && i < 10; ++i) drawn.push_back(h->draw[i]);
    }
    std::vector<uint32_t> favs;   // 自动标记 (喜爱 wins)
    for (uint32_t u : drawn) if (const int i = IndexOf(relics_, u); i >= 0 && AutoHit(relics_[i], 0)) favs.push_back(u);
    if (!favs.empty()) Req(relic_api::OpFav, 1, 0, 0, favs.data(), uint32_t(favs.size()));
    pulled_.clear(); pulledCopy_.clear();
    pullSell_.assign(drawn.size(), 0); resFocus_ = -1;
    for (size_t k = 0; k < drawn.size(); ++k) {
        const int i = IndexOf(relics_, drawn[k]);
        if (i < 0) continue;
        const Relic& r = relics_[i];
        pullSell_[pulled_.size()] = !r.fav && AutoHit(r, 1);
        pulled_.push_back(i);
        pulledCopy_.push_back(r);
    }
    pullSell_.resize(pulled_.size());
    if (pulled_.empty()) return;
    pullN_ = n;
    pullT_ = skipShow_ ? std::max(0.f, PullEnd() - .3f) : 0;   // 跳过动画: they're already standing
    drawFocus_ = 1;
    scroll_ = 0;
    Refresh();
    Emit(AbyssUiCue::SecondConfirm);
}
//  排除 (relic_api kBan*): at most kBanMax, and each pool (a colour's 特色, the numbers) loses at most kBanPct %
bool RelicUI::BanFits(int e) const {
    if (int(ban_.size()) >= relic_api::kBanMax) return false;
    const int p = BanPool(e);
    int used = 0;
    for (int x : ban_) used += BanPool(x) == p;
    return used < BanCapOf(p);
}
bool RelicUI::BanRoom(int e) {
    if (BanFits(e)) return true;
    char b[96];
    if (int(ban_.size()) >= relic_api::kBanMax) sprintf_s(b, "最多排除 %d 项。", relic_api::kBanMax);
    else {
        const int p = BanPool(e);
        if (p < 4) sprintf_s(b, "%s特色最多排除 %d 项。", kColorWord[p], BanCapOf(p));
        else sprintf_s(b, "数值最多排除 %d 项。", BanCapOf(p));
    }
    Toast(b, true);
    return false;
}
const char* RelicUI::DrawListKey(int k) { return k == DrawFav ? "auto_fav" : k == DrawSell ? "auto_sell" : "draw_ban"; }
const char* RelicUI::DrawNeedKey(int k) { return k == DrawFav ? "auto_fav_need" : k == DrawSell ? "auto_sell_need" : nullptr; }
const char* RelicUI::DrawMoreKey(int k) { return k == DrawFav ? "auto_fav_more" : k == DrawSell ? "auto_sell_more" : nullptr; }
namespace {
// fid:variant,...; a line marked 必须: fid:variant! (an older build's atoi stops at the !: the line, not 必须)
std::string LinesText(const std::vector<int>& v, const std::vector<int>* must = nullptr) {
    std::string t;
    for (int e : v) {
        const int l = e >= 0 && e < eCount ? kEffects[e].line : -1;
        if (l < 0) continue;
        if (!t.empty()) t += ',';
        // 〈武器大类〉 lines keep the old class numbers in settings.ini (relic_cat_ui::VarToStored)
        t += relic_cat_ui::kLine[l].fid; t += ':'; t += std::to_string(relic_cat_ui::VarToStored(relic_cat_ui::kLine[l].fid, unsigned(e - gLineBase[l])));
        if (must && std::find(must->begin(), must->end(), e) != must->end()) t += '!';
    }
    return t;
}
}
std::string RelicUI::DrawListText(int k) const {   // settings.ini's [Relic] draw_ban / auto_fav / auto_sell: fid:variant,...
    if (k == DrawBan) return LinesText(ban_);
    const Combo& c = FirstCombo(k - DrawFav);
    return LinesText(c.lines, &c.must);
}
std::string RelicUI::StarText() const { return LinesText(star_); }   //  [Relic] line_star
void RelicUI::StarLine(int e) {
    if (e < 0 || e >= eCount) return;
    const auto it = std::find(star_.begin(), star_.end(), e);
    if (it != star_.end()) { star_.erase(it); Emit(AbyssUiCue::Cancel); }
    else { star_.push_back(e); Emit(AbyssUiCue::Navigate); }
}
std::string RelicUI::DrawMoreText(int k) const {   //  auto_fav_more / auto_sell_more: the 组合 after the first, need|lines;...
    if (k == DrawBan) return {};
    const Combo* first = &FirstCombo(k - DrawFav);
    std::string t;
    for (const Combo& c : auto_[k - DrawFav]) {
        if (&c == first || c.lines.empty()) continue;
        const std::string lines = LinesText(c.lines, &c.must);
        if (lines.empty()) continue;
        if (!t.empty()) t += ';';
        t += std::to_string(std::clamp(c.need, 1, 3)); t += '|'; t += lines;
    }
    return t;
}
const RelicUI::Combo& RelicUI::FirstCombo(int k) const {
    for (const Combo& c : auto_[k]) if (!c.lines.empty()) return c;
    return auto_[k][0];
}
bool RelicUI::AutoAny(int k) const { return !FirstCombo(k).lines.empty(); }
bool RelicUI::AutoHolds(int k, int e) const {
    for (const Combo& c : auto_[k]) if (Holds(c.lines, e)) return true;
    return false;
}
int RelicUI::AutoSets(int k) const {
    int n = 0;
    for (const Combo& c : auto_[k]) n += !c.lines.empty();
    return n;
}
void RelicUI::AutoTidy(int k, bool keepEdited) {
    static_assert(kCombos == kComboMax && kBanPick == kBanList, "relic_ui.cpp's copies of kCombos / kBanPick");
    auto& v = auto_[k];
    const Combo* at = autoAt_[k] >= 0 && autoAt_[k] < int(v.size()) ? &v[autoAt_[k]] : nullptr;
    std::vector<Combo> kept;
    int keptAt = 0;
    for (const Combo& c : v) {
        if ((c.lines.empty() && !(keepEdited && &c == at)) || int(kept.size()) >= kCombos) continue;
        if (&c == at) keptAt = int(kept.size());
        kept.push_back(c);
    }
    if (kept.empty()) kept.push_back(Combo{});
    v = std::move(kept);
    autoAt_[k] = std::clamp(keptAt, 0, int(v.size()) - 1);
}
bool RelicUI::ComboHit(const Relic& r, const Combo& c) { return LinesHit(r, c.lines, c.need, c.must); }
//  at least 至少 N 条 of the lines on it; and every line marked 必须 (they count toward the N)
bool RelicUI::LinesHit(const Relic& r, const std::vector<int>& lines, int need, const std::vector<int>& must) {
    if (lines.empty()) return false;
    for (int e : must) if (Holds(lines, e) && !r.Has(e)) return false;
    int n = 0;
    for (int e : lines) n += r.Has(e);
    return n >= std::clamp(need, 1, std::min(3, int(lines.size())));
}
void RelicUI::ReadDraw() {
    if (eCount <= 0) return;
    drawRead_ = true;
    // no longer in the pool: drops out. 排除 keeps its caps; 自动标记 takes the lines its list offers (pick + pool), never one
    // the other list already has
    auto parse = [&](int k, const std::string& text, std::vector<int>& v, std::vector<int>* must = nullptr) {
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find(',', at);
            if (end == std::string::npos) end = text.size();
            const std::string one = text.substr(at, end - at);
            at = end + 1;
            const size_t c = one.rfind(':');
            if (c == std::string::npos) continue;
            const std::string fid = one.substr(0, c);
            const int var = int(relic_cat_ui::VarFromStored(fid.c_str(), unsigned(atoi(one.c_str() + c + 1))));   // old 拳爪／软鞭 -> 短兵
            for (unsigned l = 0; l < relic_cat_ui::kLines; ++l) {
                if (fid != relic_cat_ui::kLine[l].fid) continue;
                const int nv = relic_cat_ui::kLine[l].nvar ? relic_cat_ui::kLine[l].nvar : 1;
                const int e = var >= 0 && var < nv ? gLineBase[l] + var : -1;
                const bool fits = e >= 0 && e < eCount && !Holds(v, e) &&
                                  (k < 0 ? kEffects[e].pick && kEffects[e].kind != Kind::Tune   //  收藏: any line the list can show
                                         : kEffects[e].pool && (k == DrawBan ? BanFits(e) : kEffects[e].pick && !AutoHolds(DrawSell - k, e)));
                if (fits) v.push_back(e);
                if (fits && must && one.back() == '!' && !MustRoom(*must, e, false)) must->push_back(e);   //  必须; a kept pair no draw gives stays: without it the list would mark more
                break;
            }
        }
    };
    if (!starText_.empty()) { star_.clear(); parse(-1, starText_, star_); }   //  收藏 (nothing kept: as it is)
    for (int k = 0; k < kDrawLists; ++k) {
        const std::string& text = drawText_[k];
        if (k == DrawBan) {
            if (text.empty()) continue;   // nothing kept: the list as it is (a preview's Debug lists stay)
            ban_.clear();
            parse(k, text, ban_);
            continue;
        }
        const std::string& more = drawMore_[k];
        if (text.empty() && more.empty()) continue;
        const int a = k - DrawFav;
        auto_[a].assign(1, Combo{});
        auto_[a][0].need = std::clamp(drawNeed_[k], 1, 3);
        autoAt_[a] = 0;
        parse(k, text, auto_[a][0].lines, &auto_[a][0].must);
        for (size_t at = 0; at < more.size();) {   //  the other 组合: need|lines;...
            size_t end = more.find(';', at);
            if (end == std::string::npos) end = more.size();
            const std::string one = more.substr(at, end - at);
            at = end + 1;
            const size_t bar = one.find('|');
            if (bar == std::string::npos || int(auto_[a].size()) >= kCombos) continue;
            Combo c;
            c.need = std::clamp(atoi(one.c_str()), 1, 3);
            parse(k, one.substr(bar + 1), c.lines, &c.must);
            auto_[a].push_back(std::move(c));
        }
        AutoTidy(a);
    }
}
// preview --relic-draw-roundtrip: the lists through settings.ini's text and back; lines gone from the catalog and a line the
// other 自动标记 list has drop out; a read is no change, a moved list is one. The lists are put back after.
// 卖出 has a second 组合 (auto_sell_more); an older build's settings (no _more) read as one 组合.
std::string RelicUI::DebugDrawRoundTrip() {
    if (ban_.empty() && !AutoAny(0) && !AutoAny(1)) {   // none given: pool lines, a 〈…〉 variant past the first first
        std::vector<int> c;
        auto usable = [](int e) { const Effect& f = kEffects[e]; return f.pool && f.pick && f.line >= 0; };
        for (int e = 1; e < eCount; ++e) if (usable(e) && e > gLineBase[kEffects[e].line]) { c.push_back(e); break; }
        for (int e = 1; e < eCount && c.size() < 16; ++e) if (usable(e) && !Holds(c, e)) c.push_back(e);
        AutoClear(0); AutoClear(1);
        Combo more;
        for (int e : c) {
            if (ban_.size() < 3 && BanFits(e)) ban_.push_back(e);
            else if (auto_[0][0].lines.size() < 3) auto_[0][0].lines.push_back(e);
            else if (auto_[1][0].lines.size() < 3) auto_[1][0].lines.push_back(e);
            else if (more.lines.size() < 2) more.lines.push_back(e);
        }
        more.lines.push_back(auto_[1][0].lines[0]);   // a line may sit in two 组合 of one list
        auto_[0][0].need = 2; auto_[1][0].need = 3; more.need = 2;
        auto_[0][0].must = {auto_[0][0].lines.back()}; more.must = {more.lines[0]};   //  必须
        auto_[1].push_back(more);
    }
    auto same = [](const std::vector<Combo>& a, const std::vector<Combo>& b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); ++i) if (a[i].lines != b[i].lines || a[i].need != b[i].need || a[i].must != b[i].must) return false;
        return true;
    };
    const std::vector<int> banWas = ban_;
    const std::vector<Combo> was[2] = {auto_[0], auto_[1]};
    std::string out;
    bool ok = true;
    auto check = [&](const char* what, bool good) { out += what; out += good ? "=ok\n" : "=FAIL\n"; ok = ok && good; };
    for (int k = 0; k < kDrawLists; ++k) {
        drawText_[k] = DrawListText(k); drawNeed_[k] = DrawNeed(k); drawMore_[k] = DrawMoreText(k);
        out += DrawListKey(k); out += '='; out += drawText_[k];
        if (DrawNeedKey(k)) { out += " need="; out += std::to_string(drawNeed_[k]); }
        if (DrawMoreKey(k) && !drawMore_[k].empty()) { out += " more="; out += drawMore_[k]; }
        out += '\n';
    }
    check("lists_set", !banWas.empty() && AutoAny(0) && AutoAny(1) && AutoSets(1) >= 2);
    ban_.clear(); AutoClear(0); AutoClear(1);
    drawRead_ = false; ReadDraw();
    check("roundtrip", ban_ == banWas && same(auto_[0], was[0]) && same(auto_[1], was[1]));
    check("read_is_no_change", !TakeDrawChanged());
    auto_[1].back().lines.pop_back();
    check("moved_is_change", TakeDrawChanged() && drawMore_[DrawSell] == DrawMoreText(DrawSell));
    check("then_quiet", !TakeDrawChanged());
    keepOne_ = !keepOne_;
    check("keep_one_is_change", TakeDrawChanged());
    keepOne_ = !keepOne_; TakeDrawChanged();
    auto_[0][0].must.clear();   //  必须 off: a change; the line stays
    check("must_is_change", TakeDrawChanged() && drawText_[DrawFav].find('!') == std::string::npos);
    auto_[0][0].must = was[0][0].must; TakeDrawChanged();
    // an older build's settings: no _more, one 组合
    const std::string moreWas = drawMore_[DrawSell];
    drawMore_[DrawSell].clear(); AutoClear(1); drawRead_ = false; ReadDraw();
    check("old_settings_one_combo", AutoSets(1) == 1 && auto_[1][0].lines == was[1][0].lines && auto_[1][0].need == was[1][0].need);
    drawMore_[DrawSell] = moreWas;
    // 卖出 given 喜爱's lines plus a line the catalog no longer has: none of them stays (the second 组合 too)
    drawText_[DrawSell] = drawText_[DrawFav] + ",zz_gone:0";
    drawMore_[DrawSell] = "2|" + drawText_[DrawFav];
    AutoClear(1); drawRead_ = false; ReadDraw();
    check("drops_stale_and_shared", !AutoAny(1) && same(auto_[0], was[0]) && ban_ == banWas);
    ban_ = banWas; auto_[0] = was[0]; auto_[1] = was[1]; autoAt_[0] = autoAt_[1] = 0;
    TakeDrawChanged();
    out += ok ? "PASS\n" : "FAIL\n";
    return out;
}
//  preview --relic-star-roundtrip: 收藏 through settings.ini's text and back; a line gone from the catalog drops out, a
// line out of the pool stays (筛选 lists held ones); a read is no change, a star moved is one. 收藏 is put back after.
std::string RelicUI::DebugStarRoundTrip() {
    const std::vector<int> starWas = star_;
    if (star_.empty()) {   // none given: a 〈…〉 variant past the first, a line out of the pool, then pool lines
        auto usable = [](int e) { const Effect& f = kEffects[e]; return f.pick && f.kind != Kind::Tune && f.line >= 0; };
        for (int e = 1; e < eCount; ++e) if (usable(e) && kEffects[e].pool && e > gLineBase[kEffects[e].line]) { star_.push_back(e); break; }
        for (int e = 1; e < eCount; ++e) if (usable(e) && !kEffects[e].pool) { star_.push_back(e); break; }
        for (int e = 1; e < eCount && star_.size() < 5; ++e) if (usable(e) && kEffects[e].pool && !Holds(star_, e)) star_.push_back(e);
    }
    const std::vector<int> given = star_;
    std::string out;
    bool ok = true;
    auto check = [&](const char* what, bool good) { out += what; out += good ? "=ok\n" : "=FAIL\n"; ok = ok && good; };
    starText_ = StarText();
    out += StarKey(); out += '='; out += starText_; out += '\n';
    check("star_set", given.size() >= 2 && !starText_.empty());
    star_.clear(); drawRead_ = false; ReadDraw();
    check("roundtrip", star_ == given);
    check("read_is_no_change", !TakeDrawChanged());
    StarLine(given[0]);
    check("unstar_is_change", TakeDrawChanged() && !Holds(star_, given[0]) && starText_ == StarText());
    check("then_quiet", !TakeDrawChanged());
    StarLine(given[0]); TakeDrawChanged();   // back, at the end now
    check("star_again", star_.size() == given.size() && star_.back() == given[0]);
    starText_ = LinesText(given) + ",zz_gone:0"; star_.clear(); drawRead_ = false; ReadDraw();
    check("drops_stale", star_ == given);
    star_ = starWas; TakeDrawChanged();
    out += ok ? "PASS\n" : "FAIL\n";
    return out;
}
bool RelicUI::AutoHit(const Relic& r, int k) const {   // any 组合 of list k
    for (const Combo& c : auto_[k]) if (ComboHit(r, c)) return true;
    return false;
}
float RelicUI::PullEnd() const { return LandAt(int(pulledCopy_.size()) - 1) + kLinesIn + .1f; }
int RelicUI::ResultFuncLines(int i) const {
    const int n = int(pulledCopy_.size());
    const Card c = CardAt(i, n);
    int k = 1;
    for (int j = 0; j < n; ++j)
        if (CardAt(j, n).cy == c.cy) k = std::max(k, std::min(c.compact ? 2 : 3, int(Wrap(body_, 20, kEffects[pulledCopy_[j].func].text, c.cw).size())));
    return k;
}
// under the last number. Big: 品阶 50, name 34, rule 24, 特色 30 + 26 a line, numbers 14 + 30, the chip 48 on.
// Compact (ten): 品阶 24, 特色 32 + 24 a line, numbers 10 + 26, the chip 38 on.
float RelicUI::ResultChipY(int i) const {
    const Card c = CardAt(i, int(pulledCopy_.size()));
    const int fl = ResultFuncLines(i);
    return c.compact ? c.cy + c.isz * .5f + 130 + 24 * fl : c.cy + c.isz * .5f + 138 + 26 * fl + 92;
}

// ============================================================ frame
void RelicUI::Frame(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!visible_) return;
    const bool reread = Sync(false);
    if (settleOnly_) {   // 获得的遗物 over the result screen: nothing else of the page
        dt = std::min(dt, .1f); time_ += dt; dt_ = dt;
        settleK_ = std::clamp(settleK_ + (settleOpen_ ? dt / .25f : -dt / .16f), 0.f, 1.f);
        if (settleOpen_ && !debugFreeze_) settleT_ += dt;
        setTurn_ = std::min(1.f, setTurn_ + dt / .35f);
        if (relicWait_ && debugWait_ >= 0 && (debugWait_ -= dt) < 0) settleIn_ = true;   // preview: Core settles now
        if (relicWait_ && settleIn_) FillSettle();   //  战绩 up first: 获得的遗物 behind 继续 now
        for (auto& k : kudos_) k.t += dt;
        if (!settleOpen_ && settleK_ <= 0) { visible_ = settleOnly_ = false; return; }
        Begin(dl, sp_, screen);
        mouse_ = debugMouse_.x >= 0 ? debugMouse_ : ToVirtual(raw.mouse);
        if (settleOpen_) { if (setPage_ == 0) InputSettleTeam(raw, mouse_); else if (setTurn_ >= 1) InputSettle(raw, mouse_); }
        tipLine_ = tipSum_ = -1; tipKey_ = false;
        DrawSettlePages(1);
        DrawTips(1);
        return;
    }
    if (bound_ && !closing_ && (recordOnly_ ? WantView() : WantView() != view_)) Close();   // set out / came back / 选角 over with the page open
    else if (view_ && reread) PollPeers(true);
    else if (view_ && ++peerTick_ % 20 == 0) PollPeers(false);
    UiInput in = raw;
    const ImVec2 last = mouse_;
    dt = std::min(dt, .1f); time_ += dt; dt_ = dt;
    // a stalled frame (Open reads every relic) holds the fade back instead of skipping its start
    openT_ = std::clamp(openT_ + std::min(dt, 1.f / 30) * (closing_ ? -1 / .26f : 1 / .4f), 0.f, 1.f);
    if (closing_ && openT_ <= 0) { visible_ = closing_ = false; return; }
    tabFade_ += dt; tabT_ += dt; toastT_ -= dt;
    if (upFx_ >= 0 && !debugFreeze_) upFx_ += dt;
    if (pullT_ >= 0) { if (!debugFreeze_) pullT_ += dt; if (pullT_ >= PullEnd()) missesShown_ = misses_; }
    if (!debugFreeze_) {
        const float gath = pullT_ >= 0 && pullT_ < kGather ? pullT_ / kGather : 0;
        spin_ += dt * (.1f + 5.f * gath * gath);   // the well turns faster as it gathers
        for (auto& f : fx_) f.t += dt;
        if (murkHold_ > 0) murkHold_ -= dt;
    }
    fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [](const Fx& f) { return f.t >= f.dur; }), fx_.end());
    if (murkHold_ <= 0) {
        murkShown_ += (murk_ - murkShown_) * std::min(1.f, dt * 7);
        if (std::fabs(murk_ - murkShown_) < 1) murkShown_ = float(murk_);
    }
    pickT_ = std::clamp(pickT_ + (condPick_ >= 0 ? dt / .18f : -dt / .14f), 0.f, 1.f);
    if (condPick_ < 0) pickTyping_ = false;   //  搜索: the list closed
    if (tab_ != 3) { lineTyping_ = false; lineQuery_.clear(); }   // 图鉴 left
    filterT_ = std::clamp(filterT_ + (filterOpen_ ? dt / .18f : -dt / .14f), 0.f, 1.f);
    confirmT_ = std::clamp(confirmT_ + (confirmOpen_ ? dt / .16f : -dt / .12f), 0.f, 1.f);
    sigilT_ = std::clamp(sigilT_ + (sigilOpen_ ? dt / .16f : -dt / .12f), 0.f, 1.f);
    recastT_ = std::clamp(recastT_ + (recastOpen_ ? dt / .16f : -dt / .12f), 0.f, 1.f);
    if (recastFx_ >= 0 && !debugFreeze_) { recastFx_ += dt; if (recastFx_ > 2) recastFx_ = -1; }
    settleK_ = std::clamp(settleK_ + (settleOpen_ ? dt / .25f : -dt / .16f), 0.f, 1.f);
    if (settleOpen_) settleT_ += dt;
    if (debugHold_ >= 0) {   // preview shots: the page's clocks t seconds after their event
        const float h = debugHold_;
        const int w = debugHoldWhat_;
        if (w & 1) openT_ = closing_ ? std::max(0.f, 1 - h / .26f) : std::min(1.f, h / .4f);
        if (w & 2) tabFade_ = tabT_ = h;
        if ((w & 4) && filterOpen_) filterT_ = std::min(1.f, h / .18f);
        if ((w & 4) && condPick_ >= 0) pickT_ = std::min(1.f, h / .18f);
        if ((w & 4) && confirmOpen_) confirmT_ = std::min(1.f, h / .16f);
        if ((w & 4) && sigilOpen_) sigilT_ = std::min(1.f, h / .16f);
        if ((w & 4) && recastOpen_) recastT_ = std::min(1.f, h / .16f);
        if ((w & 4) && settleOpen_) { settleK_ = std::min(1.f, h / .25f); settleT_ = h; }
        if ((w & 8) && !toast_.empty()) toastT_ = 2.4f - h;
    }
    Begin(dl, sp_, screen);
    mouse_ = debugMouse_.x >= 0 ? debugMouse_ : ToVirtual(in.mouse);
    if (in.mouseMoved && std::abs(mouse_.x - last.x) < .5f && std::abs(mouse_.y - last.y) < .5f) in.mouseMoved = false;
    if (in.up || in.down || in.left || in.right || in.confirm || in.back || in.reset || in.catPrev || in.catNext) padHints_ = in.padActive;
    else if (in.mouseMoved || in.click || in.wheel) padHints_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }   // any pad button (X / Y / View / R3 / LB / RB too)
    //while the keys / a pad lead, the mouse resting where it was hovers
    // nothing (its cell took the detail box and the sockets from the keys' cursor); it comes back once it moves
    if (in.up || in.down || in.left || in.right || in.confirm || in.reset || in.catPrev || in.catNext || in.padActive) keysLead_ = true;
    else if (in.mouseMoved || in.click || in.rclick || in.wheel) keysLead_ = false;
    if (keysLead_ && debugMouse_.x < 0) mouse_ = {-1e4f, -1e4f};
    if (view_) { FrameView(in); return; }
    Refresh();
    PlanPoll();   // 方案 上传's answer, on whichever page
    guideMouse_ = mouse_;
    const bool guided = GuideFrame(in);   //  新手引导: it holds the page while it is up
    if (guide_.Shown()) mouse_ = {-1e4f, -1e4f};   // under it the page hovers nothing
    if (!closing_ && !guided) {
        if (settleOpen_) InputSettle(in, mouse_);
        else if (confirmOpen_) InputConfirm(in, mouse_);
        else if (sigilOpen_) InputSigil(in, mouse_);
        else if (recastOpen_) InputRecast(in, mouse_);
        else if (condPick_ >= 0) InputPick(in, mouse_);
        else if (filterOpen_) InputFilter(in, mouse_);
        else if (tab_ == 2 && pullT_ >= 0) InputDraw(in, mouse_);   // the show / the cards hold the page
        else if (lineFocus_ >= 0 && InputFocus(in)) {}
        else if (tab_ == 4 && capture_ >= 0) InputSettings(in, mouse_);   // waiting for a key: every key is its
        else if (tab_ == 0 && vesselNaming_ >= 0) InputVesselNaming(in, mouse_);   //  改名: every key is a letter
        else if (tab_ == 0 && planSaving_) InputPlanSave(in, mouse_);   //  保存为方案's dialog (relic_plan.inc)
        else {
            int step = PlanModal() || LineTyping() || (PlanTab() && in.ctrl) ? 0 : int(in.catNext) - int(in.catPrev);   // 方案: Ctrl+C / Ctrl+V are its keys; 图鉴 搜索: Z / C are letters
            int to = step ? kTabOrder[(TabPos(tab_) + kTabs + step) % kTabs] : -1;
            if (in.click && dragIdx_ < 0 && !PlanModal())
                for (int c = 0; c < kTabs; ++c)
                    if (Hit(mouse_, TabX(c), kTabY, TabWOf(c), kTabH) && c != tab_) to = c;
            if (to >= 0) SwitchTab(to);
            else if (tab_ == 0) InputEquip(in, mouse_);
            else if (tab_ == 1) InputUpgrade(in, mouse_);
            else if (tab_ == 2) InputDraw(in, mouse_);
            else if (tab_ == 3) InputLines(in, mouse_);
            else if (PlanTab()) InputPlan(in, mouse_);
            else InputSettings(in, mouse_);
            if (in.info && tab_ < 2 && !CoreMode() && !recastOpen_ && DetailLines(nullptr, nullptr) > 0) { lineFocus_ = 0; Emit(AbyssUiCue::PanelOpen); }
        }
    }
    if (CoreMode() != wasCore_) {   // the 核心遗物 view and the list don't share a 卖出
        wasCore_ = CoreMode();
        if (sellMode_ && !confirmOpen_) { sellMode_ = false; chosen_.assign(relics_.size(), 0); }
    }
    Refresh();
    if (hover_ >= 0) lastLook_ = hover_;
    else if (tab_ == 0 && hoverSocket_ >= 0 && EquippedAt(hoverSocket_) >= 0) lastLook_ = EquippedAt(hoverSocket_);
    if (tab_ < 2) {   // a relic shown in the detail box for a moment has been seen
        const int d = DetailIdx();
        if (d == seenIdx_) seenT_ += dt; else { seenIdx_ = d; seenT_ = 0; }
        if (d >= 0 && d < int(relics_.size()) && seenT_ > .35f && !debugFreeze_ && relics_[d].fresh) {
            relics_[d].fresh = false;
            relics_[d].lookedNew = filter_.fresh;
            const uint32_t u = relics_[d].uid;
            Req(relic_api::OpSeen, 0, 0, 0, &u, 1);
        }
    }
    const Fade L = Layers();
    const float a = L.body, fa = Ease(tabFade_ / .2f) * a;
    DrawBackground(L.back);
    DrawHeader(L.head);
    tipLine_ = -1; tipKey_ = false; tipSum_ = -1;
    {
        const Nudge slide(tabDir_ * 28 * (1 - Ease(tabFade_ / .26f)), 18 * (1 - a));
        if (tab_ == 2) { DrawDraw(fa); DrawDrawButtons(fa); }
        else if (tab_ == 3) DrawLinesPage(fa);
        else if (tab_ == 4) DrawSettings(fa);
        else if (PlanTab()) DrawPlanPage(fa);
        else {
            if (CoreMode()) DrawCore(fa);
            else { DrawToolbar(fa); DrawGrid(fa); DrawDetail(fa); }
            if (tab_ == 0) {
                DrawVessels(fa); DrawSockets(fa); DrawTotals(fa);
                const float w = ActionW(bold_, "保存为方案", padHints_ ? nullptr : "N", false);   // across from the list's 筛选 / 卖出
                Action(bold_, kLeftR - w, kBtnY, kBtnH, -1, "保存为方案", padHints_ ? nullptr : "N", mouse_, fa, saveFocus_);
                if (saveFocus_) FocusFrame(kLeftR - w + 4, kBtnY + 4, w - 8, kBtnH - 8, time_, .8f * fa);   // the keys on it (↑ from the 器皿)
            }
            else DrawUpgrade(fa);
        }
    }
    if (filterOpen_ || condPick_ >= 0 || confirmOpen_ || sigilOpen_ || recastOpen_ || settleOpen_ || (tab_ == 2 && pullT_ >= 0) || (tab_ == 0 && planSaving_)) tipLine_ = tipSum_ = -1;   // under a panel
    DrawFilter(a);
    DrawPick(a);
    DrawConfirm(a);
    DrawSigil(a);
    DrawRecast(a);
    if (tab_ == 2) DrawReveal(a);
    DrawSettle(a);
    DrawFx(a);
    DrawDragged(a);
    if (tab_ == 0 && planSaving_) DrawPlanSave(a);   //  保存为方案
    DrawFooter(a);
    DrawTips(a);
    if (toastT_ > 0 && !toast_.empty()) {
        const float ta = Clamp01(toastT_ / .3f) * Clamp01((2.4f - toastT_) / .15f + .2f) * a;
        const float w = TextW(body_, 22, toast_.c_str()) + 90;
        Img("MENU_FE_bg_00", 960 - w / 2, 62, w, 56, Tint(255, 255, 255, .95f * ta));
        TextMid(body_, 22, 960, 90, Alpha(toastWarn_ ? C_COST : C_TEXT, ta), toast_.c_str(), .5f);
    }
    uiguide::Draw(guide_, body_, bold_, guideMouse_, a, padHints_, padSony_, time_);   //  新手引导, over everything
}

// ============================================================ input
// toolbar (筛选 排序 卖出 / 卖出: 取消 全选 卖出), the chips, and their keys
bool RelicUI::InputToolbar(const UiInput& in, ImVec2 m) {
    Act acts[5]; float ax[5], aw[5];
    const int na = ToolActs(acts, ax, aw);
    auto hit = [&](int k) { return in.click && k < na && Hit(m, ax[k], kBtnY, aw[k], kBtnH); };
    enum { kSellKeep = 0, kSellCancel = 1, kSellAll = 2, kSellGo = 3, kFilter = 0, kSort = 1, kSell = 2, kExport = 3, kClean = 4 };
    enum { kFavCancel = 0, kFavAll = 1, kFavOff = 2, kFavOn = 3 };   //  卖出's 喜爱 side
    auto chooseAll = [&]() {
        int can = 0;
        for (int i : SellPool()) can += Pickable(i);
        const int n = ChooseMany(SellPool(), 1);
        Toast(n ? "已全选遗物。" : favPick_ ? "没有可以选择的遗物。" : can ? "没有重复的遗物。" : "没有可以卖出的遗物。", !n);   //  每种留一件: only one of each
        Emit(n ? AbyssUiCue::Navigate : AbyssUiCue::LayerLimit);
    };
    auto sell = [&]() {
        int n = 0;
        for (char c : chosen_) n += c;
        if (!n) { Toast("没有选择要卖出的物品。", true); Emit(AbyssUiCue::LayerLimit); return; }
        confirmOpen_ = true; Emit(AbyssUiCue::PanelOpen);
    };
    if (sellMode_) {
        if (in.back && (keyFrom_ >= 0 || boxOn_)) { keyFrom_ = -1; keyMoved_ = false; boxOn_ = boxMoved_ = false; Emit(AbyssUiCue::Cancel); return true; }
        if (hit(favPick_ ? kFavCancel : kSellCancel) || in.back) { sellMode_ = favPick_ = false; chosen_.assign(relics_.size(), 0); Emit(AbyssUiCue::Cancel); return true; }
        float favX = 0, endX = 0;
        PickTitle(&favX, &endX);
        if (in.veto || (in.click && Hit(m, favPick_ ? kListX - 8 : favX - 8, kBtnY, favPick_ ? favX - kListX - 8 : endX - favX + 16, kBtnH))) {   //  卖出｜喜爱
            SetFavPick(!favPick_);
            return true;
        }
        if (favPick_) {
            if (hit(kFavAll) || (in.reset && !in.rclick)) { chooseAll(); return true; }
            if (hit(kFavOff) || in.commit) { FavChosen(false); return true; }
            if (hit(kFavOn) || in.del || (in.second && in.padActive)) { FavChosen(true); return true; }
            return false;
        }
        if (hit(kSellKeep) || in.commit) {   //  每种留一件: turned on, what is chosen keeps one of each kind
            keepOne_ = !keepOne_;
            if (keepOne_) {
                std::vector<int> was;
                for (int i = 0; i < int(relics_.size()); ++i) if (chosen_[i]) { was.push_back(i); chosen_[i] = 0; }
                ChooseMany(was, 1);
            }
            Emit(keepOne_ ? AbyssUiCue::Navigate : AbyssUiCue::Cancel);
            return true;
        }
        if (hit(kSellAll) || (in.reset && !in.rclick)) { chooseAll(); return true; }
        if (hit(kSellGo) || in.del || (in.second && in.padActive)) { sell(); return true; }
    } else if (CoreMode()) {   //卖出 only
        if (hit(0) || in.del) { sellMode_ = true; favPick_ = false; lastPick_ = -1; if (in.del) keysOnGrid_ = true; chosen_.assign(relics_.size(), 0); Emit(AbyssUiCue::PanelOpen); return true; }
    } else {
        if (hit(kFilter) || in.commit) { filterOpen_ = true; filterRow_ = 0; filterCol_ = 0; Emit(AbyssUiCue::PanelOpen); return true; }
        if (hit(kSort) || in.second) { sort_ = (sort_ + 1) % 4; scroll_ = 0; Refresh(); Emit(AbyssUiCue::Navigate); return true; }
        if (hit(kSell) || in.del) { sellMode_ = true; favPick_ = false; boxOn_ = false; lastPick_ = -1; keyFrom_ = -1; if (in.del) keysOnGrid_ = true; chosen_.assign(relics_.size(), 0); Emit(AbyssUiCue::PanelOpen); return true; }
        if (hit(kExport)) { Export(); return true; }
        if (hit(kClean)) { ChooseBad(); return true; }
        if (in.click && Hit(m, kFavX, kFavY, kFavW, kFavH)) { ToggleFav(DetailIdx()); return true; }
        if (in.veto) { ToggleFav(hover_ >= 0 ? hover_ : DetailIdx()); return true; }   // else the one the detail box shows (the keys' socket too)
        if (in.stickL && BadSellable()) { ChooseBad(); return true; }   // 清理非常规 on the pad
    }
    if (in.click && !CoreMode())
        for (auto& c : Chips(filter_, FitColor(), body_))
            if (Hit(m, c.x, kChipY, c.w, kChipH)) {
                if (c.id == 0) socket_ = -1; else ClearChip(filter_, c.id);
                scroll_ = 0; Refresh(); Emit(AbyssUiCue::Cancel);
                return true;
            }
    return false;
}

// the grid: hover, wheel, the scroll bar, keys when it has the focus. 装备: a press is resolved by InputEquip (click on
// release, or a drag); 强化 / 卖出: a click acts at once. *activated = Enter on sel_ (装备, not in 卖出)
bool RelicUI::InputGrid(const UiInput& in, ImVec2 m, bool* activated) {
    *activated = false;
    if (!sellMode_) keyFrom_ = -1;
    const auto& v = shown_;
    const int n = int(v.size()), rows = (n + kCols - 1) / kCols, maxScroll = std::max(0, rows - kRowsVisible);
    hover_ = -1;
    auto toggle = [&](int idx) {
        if (!Pickable(idx)) { Toast("现正装备中，或是登记成“喜爱”的遗物无法卖出。", true); Emit(AbyssUiCue::LayerLimit); return; }
        chosen_[idx] ^= 1;
        lastPick_ = idx;
        Emit(AbyssUiCue::Navigate);
    };
    const float bx = kListR + 14, bh = kRowsVisible * kRowStep - 10;
    if (maxScroll > 0) {
        if (in.click && Hit(m, bx - 8, kGridY, 24, bh)) dragBar_ = true;
        if (dragBar_) {
            if (!in.mouseHeld && !in.click) dragBar_ = false;
            else { scroll_ = int(std::round(Clamp01((m.y - kGridY) / bh) * maxScroll)); return true; }
        }
    }
    // 卖出: a press opens a box (框选); dragging widens it (the list scrolls at its edges) and letting go marks what it
    // covers (the first relic decides: marked -> unmark); a press that doesn't move toggles that relic. Shift + click
    // marks everything from the last one.
    if (sellMode_ && boxOn_) {
        if (in.back || in.rclick) { boxOn_ = boxMoved_ = false; Emit(AbyssUiCue::Cancel); return true; }
        const float dx = m.x - boxAt_.x, dy = m.y + scroll_ * kRowStep - boxAt_.y;
        if (!boxMoved_ && dx * dx + dy * dy > 64) boxMoved_ = true;
        if (boxMoved_ && !debugBox_) {
            const int d = m.y < kGridY - 4 ? -1 : m.y > kGridY + kRowsVisible * kRowStep ? 1 : 0;
            boxScrollT_ += dt_;
            if (d && boxScrollT_ > .07f) { scroll_ = std::clamp(scroll_ + d, 0, maxScroll); boxScrollT_ = 0; }
            if (in.wheel) scroll_ = std::clamp(scroll_ - in.wheel, 0, maxScroll);
        }
        if (!in.mouseHeld && !debugBox_) {
            if (boxMoved_) {
                int got = 0, locked = 0;
                std::vector<int> box;
                for (int k = 0; k < n; ++k)
                    if (InBox(k)) { if (Pickable(v[k])) { box.push_back(v[k]); ++got; } else ++locked; }
                ChooseMany(box, boxSet_);   //  每种留一件
                if (!got && locked) { Toast("现正装备中，或是登记成“喜爱”的遗物无法卖出。", true); Emit(AbyssUiCue::LayerLimit); }
                else if (got) Emit(AbyssUiCue::Navigate);
            } else if (boxFrom_ >= 0) toggle(boxFrom_);
            boxOn_ = boxMoved_ = false;
        }
        return true;
    }
    if (in.click && sellMode_ && Hit(m, kListX - 10, kGridY - 10, kListW + 20, kRowsVisible * kRowStep + 10)) {
        const int k = CellAt(m, scroll_, n), idx = k >= 0 ? v[k] : -1;
        if (idx >= 0) { sel_ = idx; keysOnGrid_ = false; }
        const auto last = std::find(v.begin(), v.end(), lastPick_);
        if (in.shift && idx >= 0 && last != v.end()) {   // everything between the last one and this one
            const int k0 = std::min(k, int(last - v.begin())), k1 = std::max(k, int(last - v.begin()));
            std::vector<int> range(v.begin() + k0, v.begin() + k1 + 1);
            const int got = ChooseMany(range, 1);   //  每种留一件
            lastPick_ = idx;
            Emit(got ? AbyssUiCue::Navigate : AbyssUiCue::LayerLimit);
            return true;
        }
        boxOn_ = true; boxMoved_ = false; boxAt_ = {m.x, m.y + scroll_ * kRowStep}; boxFrom_ = idx; boxScrollT_ = 0;
        boxSet_ = idx >= 0 && Pickable(idx) ? char(!chosen_[idx]) : char(1);
        return true;
    }
    if (Hit(m, kListX - 10, kGridY - 10, kListW + 20, kRowsVisible * kRowStep + 10)) {
        if (in.wheel) scroll_ = std::clamp(scroll_ - in.wheel, 0, maxScroll);
        const int k = CellAt(m, scroll_, n);
        if (k >= 0) {
            hover_ = v[k];
            if (in.click) {
                sel_ = v[k]; keysOnGrid_ = false;
                if (tab_ == 0) { pressIdx_ = sel_; pressAt_ = m; }
                return true;
            }
            if (in.rclick && tab_ == 0 && !sellMode_) { OpenUpgrade(v[k]); return true; }
        }
    }
    if ((tab_ == 0 && !keysOnGrid_ && !sellMode_) || v.empty()) return false;
    int k = int(std::find(v.begin(), v.end(), sel_) - v.begin());
    const bool had = k < n;
    if (!had) k = 0;
    const bool moving = in.up || in.down || in.left || in.right;
    // 卖出 by keys: Enter / A held (or Shift) while moving = everything from where it started to here, in the list's
    // order (the first one decides: marked -> unmark); Enter / A let go without moving toggles that one
    if (sellMode_ && keyFrom_ < 0 && (in.confirm || (in.shift && moving))) {
        keyFrom_ = keyAt_ = k; keyMoved_ = false; keyByShift_ = !in.confirm;
        boxSet_ = Pickable(v[k]) ? char(!chosen_[v[k]]) : char(1);
    }
    if (keyFrom_ >= n) keyFrom_ = -1;
    if (tab_ == 0 && !sellMode_ && in.left && k % kCols == 0) { keysOnGrid_ = false; Emit(AbyssUiCue::Cancel); return true; }   // back to the sockets
    const int before = k;
    if (in.left && k % kCols) --k;
    if (in.right && k % kCols < kCols - 1 && k + 1 < n) ++k;
    if (in.up && k >= kCols) k -= kCols;
    if (in.down && k + kCols < n) k += kCols;
    if (k != before || !had) { sel_ = v[k]; if (k != before) Emit(AbyssUiCue::Navigate); }
    //  (选中了遗物之后滚轮不能用): only the keys' cursor is kept in view; the wheel / the bar move the list freely
    if (keysLead_) {
        if (k / kCols < scroll_) scroll_ = k / kCols;
        if (k / kCols >= scroll_ + kRowsVisible) scroll_ = k / kCols - kRowsVisible + 1;
    }
    if (keyFrom_ >= 0) {
        keyAt_ = k;
        if (k != keyFrom_) keyMoved_ = true;
        if (!(keyByShift_ ? in.shift : in.confirmHeld) && !debugBox_) {
            if (keyMoved_) {
                int got = 0, locked = 0;
                std::vector<int> range;
                for (int j = std::min(keyFrom_, k); j <= std::max(keyFrom_, k); ++j)
                    if (Pickable(v[j])) { range.push_back(v[j]); ++got; } else ++locked;
                ChooseMany(range, boxSet_);   //  每种留一件
                if (!got && locked) { Toast("现正装备中，或是登记成“喜爱”的遗物无法卖出。", true); Emit(AbyssUiCue::LayerLimit); }
                else if (got) Emit(AbyssUiCue::Navigate);
                lastPick_ = v[k];
            } else if (!keyByShift_) toggle(v[keyFrom_]);
            keyFrom_ = -1; keyMoved_ = false;
        }
        return true;
    }
    if (in.confirm && tab_ == 0 && !sellMode_) *activated = true;
    return moving || (in.confirm && tab_ == 0);
}

void RelicUI::InputEquip(const UiInput& in, ImVec2 m) {
    if (in.click || in.rclick) saveFocus_ = false;
    hoverSocket_ = keysLead_ && !keysOnGrid_ && !vesselFocus_ && !saveFocus_ ? keySocket_ : SocketAt(m);
    auto choose = [&](int s, bool toggle) {
        if (toggle && socket_ == s) { socket_ = -1; Emit(AbyssUiCue::Cancel); }
        else {
            socket_ = s;
            if (s == kCore) SyncCore();   // 卖出 ends in Frame (wasCore_)
            Emit(AbyssUiCue::Navigate);
        }
        keySocket_ = s; scroll_ = 0; Refresh();
    };
    // a press on a relic / a socket: a click when it comes up where it went down, a drag once it moves
    if (pressIdx_ >= 0 || pressSocket_ >= 0) {
        const float dx = m.x - pressAt_.x, dy = m.y - pressAt_.y;
        if (dragIdx_ < 0 && in.mouseHeld && dx * dx + dy * dy > 100) {
            if (pressIdx_ >= 0) { dragIdx_ = pressIdx_; dragFrom_ = SocketOf(pressIdx_); }
            else if (EquippedAt(pressSocket_) >= 0) { dragIdx_ = EquippedAt(pressSocket_); dragFrom_ = pressSocket_; }
            if (dragIdx_ >= 0) Emit(AbyssUiCue::Navigate);
        }
        if (in.back || in.rclick) {   // let go of it
            pressIdx_ = pressSocket_ = dragIdx_ = dragFrom_ = -1;
            Emit(AbyssUiCue::Cancel);
            return;
        }
        if (!in.mouseHeld) {
            const int idx = pressIdx_, sock = pressSocket_, drag = dragIdx_, from = dragFrom_;
            pressIdx_ = pressSocket_ = dragIdx_ = dragFrom_ = -1;
            if (drag >= 0) Drop(drag, from, SocketAt(m));
            else if (idx >= 0) Activate(idx);
            else if (sock >= 0 && SocketAt(m) == sock) { choose(sock, true); keysOnGrid_ = false; vesselFocus_ = false; }
            return;
        }
        if (dragIdx_ >= 0) { hover_ = -1; return; }
    }
    // hero / vessel switches
    if (in.coarseLeft || in.coarseRight || (in.click && Hit(m, kHeroX, kHeroY, kHeroHit, kHeroH)) || (in.click && Hit(m, kHeroX + kHeroW - kHeroHit, kHeroY, kHeroHit, kHeroH))) {
        const int d = (in.coarseRight || (in.click && m.x > kHeroX + kHeroW / 2)) ? 1 : -1;
        hero_ = (hero_ + kHeroCount + d) % kHeroCount; socket_ = -1; sumScroll_ = sumShown_ = 0; Emit(AbyssUiCue::Navigate); return;
    }
    {   //  保存为方案: the 器皿 in use and the 天赋, through 方案's dialog
        const float w = ActionW(bold_, "保存为方案", padHints_ ? nullptr : "N", false);
        if (dragIdx_ < 0 && ((in.click && Hit(m, kLeftR - w, kBtnY, w, kBtnH)) || (in.keyDown == 'N' && !in.ctrl))) { PlanNew(); return; }
    }
    auto nameVessel = [&] { vesselNaming_ = vessel_[hero_]; vesselText_ = yy_->vesselName[hero_][vesselNaming_]; vesselFocus_ = false; Emit(AbyssUiCue::Confirm); };
    if (in.rename && yy_) { nameVessel(); return; }   //  改名: F2, the 器皿 in use
    for (int k = 0; k < kVesselCount; ++k)
        if (in.click && Hit(m, kLeftX + k * (kVesselW + kVesselGap), kVesselY, kVesselW, kVesselH)) {
            if (k == vessel_[hero_] && yy_ && Hit(m, kLeftX + k * (kVesselW + kVesselGap) + 56, kVesselY, kVesselW - 56, 40)) { nameVessel(); return; }   // its name
            if (k != vessel_[hero_]) { vessel_[hero_] = k; socket_ = -1; Req(relic_api::OpVessel, hero_, k, 0, nullptr, 0); Emit(AbyssUiCue::Navigate); }
            vesselFocus_ = false;
            return;
        }
    if (in.wheel && sumMax_ > 0 && Hit(m, kLeftX, kSumY + 46, kLeftW + 24, sumBottom_ - kSumY - 46)) {
        sumScroll_ = std::clamp(sumScroll_ - in.wheel * 64.f, 0.f, sumMax_);
        return;
    }
    // sockets: a press waits (click = choose, again = let go; drag = move it); right click takes the relic off
    if (const int s = SocketAt(m); s >= 0) {
        if (in.click) { pressSocket_ = s; pressAt_ = m; return; }
        if (in.rclick && EquippedAt(s) >= 0) { Equip(s, -1); Emit(AbyssUiCue::Cancel); return; }
    }
    if (CoreMode()) {
        if (InputCore(in, m)) return;
    } else {
        if (InputToolbar(in, m)) return;
        bool act = false;
        if (InputGrid(in, m, &act)) { if (act) Activate(sel_); return; }
    }
    if (keysOnGrid_) {
        if (in.back) { keysOnGrid_ = false; Emit(AbyssUiCue::Cancel); }
        return;
    }
    if (saveFocus_) {   // 保存为方案 under the keys (the pad has no key left for it on this page)
        if (in.confirm) { saveFocus_ = false; PlanNew(); return; }
        if (in.down || in.back) { saveFocus_ = false; vesselFocus_ = true; Emit(in.back ? AbyssUiCue::Cancel : AbyssUiCue::Navigate); }
        return;
    }
    if (vesselFocus_) {   // keys on the vessel row; ↑ = 保存为方案
        const int d = int(in.right) - int(in.left);
        if (d) { vessel_[hero_] = (vessel_[hero_] + kVesselCount + d) % kVesselCount; socket_ = -1; Req(relic_api::OpVessel, hero_, vessel_[hero_], 0, nullptr, 0); Emit(AbyssUiCue::Navigate); }
        if (in.up) { vesselFocus_ = false; saveFocus_ = true; Emit(AbyssUiCue::Navigate); return; }
        if (in.down || in.confirm || in.back) { vesselFocus_ = false; Emit(in.back ? AbyssUiCue::Cancel : AbyssUiCue::Navigate); }
        return;
    }
    // keys on the sockets: 核心遗物 | 2 x 3; ↑ from the top row = the vessels, → from the right column = the grid
    auto enterGrid = [&]() {
        choose(keySocket_, false);
        keysOnGrid_ = true;
        if (keySocket_ != kCore) {
            const int eq = EquippedAt(keySocket_);
            sel_ = eq >= 0 && std::find(shown_.begin(), shown_.end(), eq) != shown_.end() ? eq : (shown_.empty() ? -1 : shown_[0]);
        }
    };
    int to = keySocket_;
    const bool core = keySocket_ == kCore;
    if (in.down && !core && keySocket_ >= 3 && sumScroll_ < sumMax_) { sumScroll_ = std::min(sumMax_, sumScroll_ + 64); return; }
    if (in.up && !core && keySocket_ >= 3 && sumScroll_ > 0) { sumScroll_ = std::max(0.f, sumScroll_ - 64); return; }
    if (in.up && (core || keySocket_ < 3)) { vesselFocus_ = true; Emit(AbyssUiCue::Navigate); return; }
    if (in.right && !core && keySocket_ % 3 == 2) { enterGrid(); return; }
    if (core) { if (in.right) to = 0; }
    else if (in.left) to = keySocket_ % 3 ? keySocket_ - 1 : kCore;
    else if (in.right) to = keySocket_ + 1;
    else if (in.up) to = keySocket_ - 3;
    else if (in.down && keySocket_ < 3) to = keySocket_ + 3;
    if (to != keySocket_) { keySocket_ = to; if (socket_ >= 0) choose(to, false); else Emit(AbyssUiCue::Navigate); }
    if (in.reset && !in.rclick && EquippedAt(keySocket_) >= 0) { Equip(keySocket_, -1); Emit(AbyssUiCue::Cancel); }
    if (in.confirm) { enterGrid(); return; }
    if (in.back) { if (socket_ >= 0) { socket_ = -1; Refresh(); Emit(AbyssUiCue::Cancel); } else Close(); }
}

// the 核心遗物 view: engine cards (mouse / ← →), the copies of the chosen engine (mouse / ↑ ↓), Enter equips or takes off
bool RelicUI::InputCore(const UiInput& in, ImVec2 m) {
    coreHover_ = -1;
    if (InputToolbar(in, m)) return true;   // 卖出
    auto copies = CoreCopies(coreEngine_);
    coreRow_ = std::clamp(coreRow_, 0, std::max(0, int(copies.size()) - 1));   // sold from under it
    coreScroll_ = std::clamp(coreScroll_, 0, std::max(0, int(copies.size()) - kCopyRows));
    auto setEngine = [&](int k) {
        if (k == coreEngine_) return;
        coreEngine_ = k; copies = CoreCopies(k);
        const int eq = EquippedAt(kCore);
        coreRow_ = 0;
        for (int i = 0; i < int(copies.size()); ++i) if (copies[i] == eq) coreRow_ = i;
        coreScroll_ = std::clamp(coreRow_ - kCopyRows + 1, 0, std::max(0, int(copies.size()) - kCopyRows));
        CoreEngineInView(false);
        Emit(AbyssUiCue::Navigate);
    };
    auto activate = [&](int idx) {
        if (sellMode_) {
            if (!Pickable(idx)) {
                Toast(!relics_[idx].IsBlank() ? "现正装备中，或是登记成“喜爱”的遗物无法卖出。" : favPick_ ? "未调律的核心遗物无法登记成“喜爱”。" : "未调律的核心遗物无法卖出。", true);
                Emit(AbyssUiCue::LayerLimit); return;
            }
            if (idx < int(chosen_.size())) chosen_[idx] ^= 1;
            lastPick_ = idx; Emit(AbyssUiCue::Navigate); return;
        }
        if (EquippedAt(kCore) == idx) { Equip(kCore, -1); Emit(AbyssUiCue::Cancel); return; }
        const int row = int(std::find(copies.begin(), copies.end(), idx) - copies.begin()) - coreScroll_;
        const ImVec2 from = row >= 0 && row < kCopyRows ? ImVec2{kListX + 44, kCopyY + (row + .5f) * kCopyRowH} : ImVec2{-1, -1};
        Equip(kCore, idx, from, 64); Emit(AbyssUiCue::Confirm);
    };
    auto fav = [&](int idx) {   //V / View, or the star at the row's end; not a blank one
        if (idx < 0 || relics_[idx].IsBlank()) return;
        const int row = int(std::find(copies.begin(), copies.end(), idx) - copies.begin()) - coreScroll_;
        ToggleFav(idx, row >= 0 && row < kCopyRows ? ImVec2{kCopyFavX, kCopyY + row * kCopyRowH + (kCopyRowH - 8) * .5f} : ImVec2{-1, -1});
    };
    if constexpr (kEngLast > 0) {   // the strip slides: wheel over it, or the arrows beside it
        const auto slide = [&](int d) {
            const int f = std::clamp(coreEngFirst_ + d, 0, kEngLast);
            if (f != coreEngFirst_) { coreEngFirst_ = f; Emit(AbyssUiCue::Navigate); }
        };
        if (in.wheel && Hit(m, kListX - kEngArrowW, kEngY, kListW + 2 * kEngArrowW, kEngH)) { slide(-in.wheel); return true; }
        if (in.click && Hit(m, kListX - kEngArrowW, kEngY, kEngArrowW, kEngH)) { slide(-1); return true; }
        if (in.click && Hit(m, kListR, kEngY, kEngArrowW, kEngH)) { slide(1); return true; }
    }
    if (in.click && m.x >= kListX && m.x < kListR)
        for (int k = 0; k < kEngineCount; ++k)
            if (Hit(m, kListX + (k - coreEngOff_) * kEngStep, kEngY, kEngW, kEngH)) { setEngine(k); return true; }
    const int maxScroll = std::max(0, int(copies.size()) - kCopyRows);
    if (Hit(m, kListX, kCopyY, kListW, kCopyRows * kCopyRowH)) {
        if (in.wheel) coreScroll_ = std::clamp(coreScroll_ - in.wheel, 0, maxScroll);
        const int i = coreScroll_ + int((m.y - kCopyY) / kCopyRowH);
        if (i < int(copies.size())) {
            coreHover_ = copies[i];
            if (in.mouseMoved || in.click) coreRow_ = i;
            if (in.click && !sellMode_ && !relics_[copies[i]].IsBlank() && m.x >= kCopyFavX - 24) { fav(copies[i]); return true; }
            if (in.click) { activate(copies[i]); return true; }
        }
    }
    if (in.veto && !sellMode_) {   // the pad: its own row, not the mouse's
        const int t = coreHover_ >= 0 && !padHints_ ? coreHover_ : keysOnGrid_ && coreRow_ < int(copies.size()) ? copies[coreRow_] : -1;
        if (t >= 0) { fav(t); return true; }
    }
    if (!keysOnGrid_) return false;
    if (in.left) setEngine((coreEngine_ + kEngineCount - 1) % kEngineCount);
    if (in.right) setEngine((coreEngine_ + 1) % kEngineCount);
    if (in.up && coreRow_ > 0) { --coreRow_; Emit(AbyssUiCue::Navigate); }
    if (in.down && coreRow_ + 1 < int(copies.size())) { ++coreRow_; Emit(AbyssUiCue::Navigate); }
    if (keysLead_) coreScroll_ = std::clamp(coreScroll_, std::max(0, coreRow_ - kCopyRows + 1), std::min(coreRow_, maxScroll));   // as the grid
    if (coreRow_ < int(copies.size()) && in.confirm) activate(copies[coreRow_]);
    if (in.back) { keysOnGrid_ = false; Emit(AbyssUiCue::Cancel); }
    return true;
}

void RelicUI::InputUpgrade(const UiInput& in, ImVec2 m) {
    if (InputToolbar(in, m)) return;
    bool act = false;
    const int before = sel_;
    InputGrid(in, m, &act);
    if (sel_ != before) { target_ = MaxTarget(); upFx_ = -1; }
    if (sel_ < 0) { if (in.back) Close(); return; }
    const Relic& r = relics_[sel_];
    for (int gr = 1; gr <= kGrades; ++gr)
        if (in.click && Hit(m, NodeX(gr) - kNodeR - 8, kNodeY - kNodeR - 8, 2 * kNodeR + 16, 2 * kNodeR + 40)) {
            if (gr > unlocked_) {
                char b[64]; sprintf_s(b, "首次通关深渊%d后解锁。", kUnlockDepth[gr]);
                Toast(b, true); Emit(AbyssUiCue::LayerLimit);
            } else if (gr > r.grade) { target_ = gr; Emit(AbyssUiCue::Navigate); }
            return;
        }
    // the grid has the arrows here: [ ] / LB RB move the target 品阶
    const int lo = std::min(int(r.grade) + 1, MaxTarget()), hi = MaxTarget();
    if (in.coarseLeft && target_ > lo) { --target_; Emit(AbyssUiCue::Navigate); }
    if (in.coarseRight && target_ < hi) { ++target_; Emit(AbyssUiCue::Navigate); }
    if (CanRecast() && ((in.click && Hit(m, kRcBtnX, kUpBtnY, kUpBtnW, kUpBtnH)) || (in.reset && !in.rclick && !in.padActive) || (in.info && in.padActive))) { OpenRecast(); return; }
    if ((in.click && Hit(m, kUpBtnX, kUpBtnY, kUpBtnW, kUpBtnH)) || in.confirm) { Upgrade(); return; }
    if (in.back) Close();
}

// 抽取. The stage: 定向 (colour, 方向), 自动标记 (喜爱 / 卖出: the fields open the line list), 抽取一次 / 抽取十次,
// 跳过动画; keys: ↑ ↓ the rows, ← → inside a row, Enter. The show: a click / Enter skips to the end. The results:
// 再抽取 / 确定 (Esc = 确定); a relic's star (or V over it) = 喜爱, its chip (or Del) = 卖出.
void RelicUI::InputDraw(const UiInput& in, ImVec2 m) {
    if (in.up || in.down || in.left || in.right || in.confirm) stageKeys_ = true;
    else if (in.mouseMoved || in.click) stageKeys_ = false;
    auto close = [&]() { pullT_ = -1; missesShown_ = misses_; drawRow_ = 4; drawFocus_ = pullN_ > 1 ? 1 : 0; Emit(AbyssUiCue::Cancel); };
    const bool skipHit = Hit(m, kSkipX, kSkipY - 16, kSkipW, 32);
    if (pullT_ >= 0) {
        const float end = PullEnd();
        if (pullT_ < end) {   // the show: skip to the end
            if (in.click || in.confirm || in.back) { pullT_ = std::max(pullT_, end); missesShown_ = misses_; Emit(AbyssUiCue::Navigate); }
            return;
        }
        // the results: 喜爱 (the star), 卖出 (the chip under it; sold on 再抽取 / 确定); keys: ↑ ↓ the rows, the buttons
        const int n = int(pulledCopy_.size());
        if (int(pullSell_.size()) != n) pullSell_.assign(n, 0);
        auto mark = [&](int i) {
            const int idx = i >= 0 && i < n ? pulled_[i] : -1;
            if (idx < 0) return;
            if (!pullSell_[i] && !Sellable(idx)) { Toast("现正装备中，或是登记成“喜爱”的遗物无法卖出。", true); Emit(AbyssUiCue::LayerLimit); return; }
            pullSell_[i] ^= 1;
            Emit(pullSell_[i] ? AbyssUiCue::Navigate : AbyssUiCue::Cancel);
        };
        auto fav = [&](int i) {
            const int idx = i >= 0 && i < n ? pulled_[i] : -1;
            if (idx < 0) return;
            const Card c = CardAt(i, n);
            ToggleFav(idx, {c.cx + c.isz * .42f, c.cy - c.isz * .42f});
            pulledCopy_[i].fav = relics_[idx].fav;
            if (relics_[idx].fav) pullSell_[i] = 0;
        };
        auto leave = [&](bool again) { SellPulled(); if (again) Pull(pullN_); else close(); };
        int over = -1;
        for (int i = 0; i < n; ++i) {
            const Card c = CardAt(i, n);
            const float top = c.cy - c.isz * .5f - 20, chipY = ResultChipY(i);
            if (Hit(m, c.cx - c.cw * .5f, top, c.cw, chipY + 24 - top)) over = i;
            const ImVec2 star{c.cx + c.isz * .42f, c.cy - c.isz * .42f};
            if (in.click && Hit(m, star.x - 22, star.y - 22, 44, 44)) { fav(i); return; }
            if (in.click && Hit(m, c.cx - kSellChipW * .5f, chipY - 17, kSellChipW, 34)) { mark(i); return; }
        }
        if (in.click && skipHit) { skipShow_ = !skipShow_; Emit(AbyssUiCue::Navigate); return; }
        const int cur = stageKeys_ ? resFocus_ : over;
        if (in.veto || (in.reset && !in.rclick)) { fav(cur); return; }   // V / Y
        if (in.del) { mark(cur); return; }
        for (int b = 0; b < 2; ++b)
            if (Hit(m, kDrawBtnX[b], kDrawBtnY, kDrawBtnW, kDrawBtnH)) {
                if (in.mouseMoved) { drawFocus_ = b; resFocus_ = -1; }
                if (in.click) { leave(b == 0); return; }
            }
        if (resFocus_ >= 0) {
            if (in.left && resFocus_ > 0) { --resFocus_; Emit(AbyssUiCue::Navigate); }
            if (in.right && resFocus_ + 1 < n) { ++resFocus_; Emit(AbyssUiCue::Navigate); }
            resLast_ = resFocus_;
            if (in.up && resFocus_ >= 5) { resFocus_ -= 5; Emit(AbyssUiCue::Navigate); }
            else if (in.down) { resFocus_ = resFocus_ + 5 < n ? resFocus_ + 5 : -1; Emit(AbyssUiCue::Navigate); }
            else if (in.confirm) { mark(resFocus_); return; }
        } else if (drawFocus_ == 2) {   // 跳过动画
            if (in.up) { drawFocus_ = 1; Emit(AbyssUiCue::Navigate); }
            else if (in.confirm) { skipShow_ = !skipShow_; Emit(AbyssUiCue::Navigate); return; }
        } else {
            if (in.left) drawFocus_ = 0;
            if (in.right) drawFocus_ = 1;
            if (in.up) { resFocus_ = std::min(n > 5 && resLast_ < 5 ? resLast_ + 5 : resLast_, n - 1); Emit(AbyssUiCue::Navigate); }
            else if (in.down) { drawFocus_ = 2; Emit(AbyssUiCue::Navigate); }
            else if (in.confirm) { leave(drawFocus_ == 0); return; }
        }
        if (in.back || in.rclick) {   // marks first, then the page
            if (std::count(pullSell_.begin(), pullSell_.end(), 1)) { pullSell_.assign(n, 0); Emit(AbyssUiCue::Cancel); }
            else close();
        }
        return;
    }
    auto openAuto = [&](int k) {   // 自动标记: the line list (several can be ticked)
        AutoTidy(k); autoAt_[k] = 0;   //  its first 组合
        condPick_ = 3 + k; drawRow_ = 2 + k; pickRow_ = 0; pickScroll_ = 0; pickQuery_.clear(); pickTyping_ = false;
        Emit(AbyssUiCue::PanelOpen);
    };
    auto openPool = [&]() { drawRow_ = 7; poolColour_ = drawColor_; poolGroup_ = -1; SwitchTab(3); LinesReset(); };
    auto openBan = [&]() {   //  排除: the pool's lines (several can be ticked)
        condPick_ = kBanPick; drawRow_ = 1; pickRow_ = 0; pickScroll_ = 0; pickQuery_.clear(); pickTyping_ = false;
        Emit(AbyssUiCue::PanelOpen);
    };
    if (in.click) {
        {   const float pw = TextW(body_, 20, "词条池") + 30, px = kDirX + kDirW - pw;
            if (Hit(m, px - 8, kDirY - 4, pw + 16, 40)) { openPool(); return; } }
        for (int c = -1; c < 4; ++c) {
            float x, w;
            DirChip(c, &x, &w);
            if (!Hit(m, x, DirRowY() - 20, w, 40)) continue;
            if (drawColor_ != c) { drawColor_ = c; Emit(AbyssUiCue::Navigate); }
            drawRow_ = 0;
            return;
        }
        const float fx = kDirX + kDirLabelW, fw = kDirW - kDirLabelW;
        {   const float fy = BanRowY() - 20;
            if (!ban_.empty() && Hit(m, fx + fw - 36, fy, 36, 40)) { ban_.clear(); drawRow_ = 1; Emit(AbyssUiCue::Cancel); return; }
            if (Hit(m, fx, fy, fw, 40)) { openBan(); return; } }
        for (int k = 0; k < 2; ++k) {
            const float fy = AutoRowY(k) - 20;
            if (AutoAny(k) && Hit(m, fx + fw - 36, fy, 36, 40)) { AutoClear(k); drawRow_ = 2 + k; Emit(AbyssUiCue::Cancel); return; }
            if (Hit(m, fx, fy, fw, 40)) { openAuto(k); return; }
        }
        if (skipHit) { skipShow_ = !skipShow_; drawRow_ = 5; Emit(AbyssUiCue::Navigate); return; }
        if (sigils_ >= 0 && Hit(m, fx, kSigilY - 20, fw, 40)) { drawRow_ = 6; OpenSigil(); return; }
    }
    for (int b = 0; b < 2; ++b)
        if (Hit(m, kDrawBtnX[b], kDrawBtnY, kDrawBtnW, kDrawBtnH)) {
            if (in.mouseMoved) { drawFocus_ = b; drawRow_ = 4; }
            if (in.click) { drawFocus_ = b; Pull(b ? 10 : 1); return; }
        }
    if (in.up || in.down) {   // 词条池 颜色 排除 喜爱 卖出 兑换 the buttons 跳过动画 (row 1 was 方向, 排除 since)
        static constexpr int kOrder[] = {7, 0, 1, 2, 3, 6, 4, 5};
        constexpr int kN = int(std::size(kOrder));
        int at = 1;
        for (int i = 0; i < kN; ++i) if (kOrder[i] == drawRow_) at = i;
        int to = at + (in.down ? 1 : -1);
        if (to >= 0 && to < kN && kOrder[to] == 6 && sigils_ < 0) to += in.down ? 1 : -1;
        if (to >= 0 && to < kN) { drawRow_ = kOrder[to]; Emit(AbyssUiCue::Navigate); }
    }
    if (const int d = int(in.right) - int(in.left)) {
        if (drawRow_ == 0) { drawColor_ = (drawColor_ + 1 + d + 5) % 5 - 1; Emit(AbyssUiCue::Navigate); }
        else if (drawRow_ == 4) { drawFocus_ = d > 0; Emit(AbyssUiCue::Navigate); }
    }
    if (in.confirm) {
        if (drawRow_ == 2 || drawRow_ == 3) openAuto(drawRow_ - 2);
        else if (drawRow_ == 1) openBan();
        else if (drawRow_ == 4) Pull(drawFocus_ ? 10 : 1);
        else if (drawRow_ == 5) { skipShow_ = !skipShow_; Emit(AbyssUiCue::Navigate); }
        else if (drawRow_ == 6) OpenSigil();
        else if (drawRow_ == 7) openPool();
        else { drawRow_ = 4; Emit(AbyssUiCue::Navigate); }
        return;
    }
    if (in.back) Close();
}

// 筛选: rows of options (live: the list behind follows), 条件 rows open the line list, 重置 / 确定 at the bottom
bool RelicUI::InputFilter(const UiInput& in, ImVec2 m) {
    const float by = kPickY + kPickH - 76, okX = kPickX + kPickW - 28 - 150, resetX = okX - 166;
    auto openCond = [&]() {   // 词条: the line list (several can be ticked), the keys on its first line
        condPick_ = 0; pickQuery_.clear(); pickTyping_ = false;
        PickRequery();
        Emit(AbyssUiCue::PanelOpen);
    };
    auto press = [&](int row, int col) {
        if (row >= 3) { openCond(); return; }
        if (row == 2 && col == 4 && !filter_.autoFav && !AutoAny(0)) { Toast("没有设置自动喜爱。", true); Emit(AbyssUiCue::LayerLimit); return; }
        ApplyOpt(filter_, row, col);
        scroll_ = 0;
        Emit(AbyssUiCue::Navigate);
    };
    if (in.click) {
        for (int row = 0; row < kFRows; ++row) {
            const float y = kFRowY + row * kFRowH;
            const auto opts = FilterOpts(filter_, row, tab_, body_);
            for (int c = 0; c < int(opts.size()); ++c)
                if (Hit(m, opts[c].x, y + 10, opts[c].w, kFRowH - 20)) {
                    if (row >= 3 && !filter_.lines.empty() && m.x > opts[c].x + opts[c].w - 44) { filter_.lines.clear(); filter_.must.clear(); filter_.need = 1; scroll_ = 0; Emit(AbyssUiCue::Cancel); }
                    else press(row, c);
                    filterRow_ = row; filterCol_ = row >= 3 ? 0 : c;
                    return true;
                }
        }
        if (Hit(m, resetX, by, 150, 52)) { filter_ = Filter{}; scroll_ = 0; Emit(AbyssUiCue::Cancel); return true; }
        if (Hit(m, okX, by, 150, 52) || !Hit(m, kPickX, kPickY, kPickW, kPickH)) { filterOpen_ = false; Emit(AbyssUiCue::PanelClose); return true; }
    }
    const int was = filterRow_;
    if (in.up && filterRow_ > 0) { --filterRow_; Emit(AbyssUiCue::Navigate); }
    if (in.down && filterRow_ < kFRows) { ++filterRow_; Emit(AbyssUiCue::Navigate); }
    if (filterRow_ == 3 && was != 3) filterCol_ = 0;   //  onto 词条: its box, not its ×
    const int cols = filterRow_ == kFRows ? 2 : filterRow_ == 3 ? (filter_.lines.empty() ? 1 : 2) : int(FilterOpts(filter_, filterRow_, tab_, body_).size());
    if (in.left && filterCol_ > 0) { --filterCol_; Emit(AbyssUiCue::Navigate); }
    if (in.right && filterCol_ + 1 < cols) { ++filterCol_; Emit(AbyssUiCue::Navigate); }
    filterCol_ = std::clamp(filterCol_, 0, std::max(0, cols - 1));
    if (in.confirm) {
        if (filterRow_ == kFRows) {
            if (filterCol_ == 0) { filter_ = Filter{}; scroll_ = 0; Emit(AbyssUiCue::Cancel); }
            else { filterOpen_ = false; Emit(AbyssUiCue::PanelClose); }
        } else if (filterRow_ == 3 && filterCol_ == 1) { filter_.lines.clear(); filter_.must.clear(); filter_.need = 1; filterCol_ = 0; scroll_ = 0; Emit(AbyssUiCue::Cancel); }
        else press(filterRow_, filterCol_);
    }
    if (in.reset && !in.rclick) { filter_ = Filter{}; scroll_ = 0; Emit(AbyssUiCue::Cancel); }
    if (in.back || in.commit || in.rclick) { filterOpen_ = false; Emit(AbyssUiCue::PanelClose); }
    return true;
}

// 持有 in the line list: the relics with the line that pass the other conditions (自动标记: every relic)
std::vector<int> RelicUI::PickCounts(int ck) {
    std::vector<int> count(eCount, 0);
    if (ck >= 3) {
        for (auto& r : relics_) {
            if (r.IsCore()) continue;
            if (r.func >= 0) ++count[r.func];
            for (int e : r.val) if (e >= 0) ++count[e];
        }
    } else {
        const Filter keep = filter_;
        filter_.lines.clear();   // 词条: what each line would leave, the other conditions kept
        for (int j = 0; j < int(relics_.size()); ++j) {
            const Relic& r = relics_[j];
            if (r.IsCore() || !Passes(r, j)) continue;
            if (r.func >= 0) ++count[r.func];
            for (int e : r.val) if (e >= 0) ++count[e];
        }
        filter_ = keep;
    }
    return count;
}
//  搜索: typing (the 条件 line list, the 图鉴 page)
bool RelicUI::TypeInto(const UiInput& in, std::string& q, bool& typing, UiInput& out) {
    const std::string was = q;
    nametext::Type(q, in.text, kQueryChars);
    if (in.textBack) nametext::PopChar(q);
    out = UiInput{};
    if (in.keyEsc) { typing = false; Emit(AbyssUiCue::Cancel); return q != was; }
    out.mouse = in.mouse; out.mouseMoved = in.mouseMoved; out.click = in.click; out.rclick = in.rclick;
    out.wheel = in.wheel; out.mouseHeld = in.mouseHeld;
    out.up = out.arrowUp = in.arrowUp; out.down = out.arrowDown = in.arrowDown;   // the arrows, not W / S (the host's key state, not the game's muted one)
    out.confirm = in.keyEnter;
    return q != was;
}
// the box: a gold rule while typing, the caret; what was typed (a Windows strip when our font lacks a character of it);
// its × at the right end
void RelicUI::DrawSearchBox(float x, float y, float w, float h, const std::string& q, bool typing, float k) {
    const float cy = y + h * .5f;
    const bool hov = Hit(mouse_, x, y, w, h);
    Rect(x, y, x + w, y + h, Tint(8, 7, 16, (typing ? .82f : .6f) * k));
    Hair(x, y + h - 1, w, typing ? Alpha(C_GOLD, .95f * k) : Tint(200, 190, 230, (hov ? .55f : .32f) * k));
    const ImU32 ic = Alpha(typing || hov ? C_TEXT : C_DIM, k);
    Ring(x + 20, cy - 2, 7, ic, 1.8f);
    Line(x + 25, cy + 3, x + 30, cy + 8, ic, 2);
    const float tx = x + 42, room = w - 42 - kSearchClear;
    float tw = 0;
    const std::string shown = typing ? nametext::Shown(q) : q;   // the IME's word after the text
    if (shown.empty()) TextMid(body_, 21, tx, cy, Alpha(C_DIM, (typing ? .5f : .8f) * k), "搜索");
    else if (FontHas(body_, shown)) {
        const std::string s = Clip(body_, 21, shown.c_str(), room);
        TextMid(body_, 21, tx, cy, Alpha(C_TEXT, k), s.c_str());
        tw = TextW(body_, 21, s.c_str());
    } else tw = PlayerName(shown, tx, cy, 21, Alpha(C_TEXT, k), room);
    if (typing) CaretAt(tx + tw + 1, cy - 11, 22);
    if (typing && std::fmod(time_, 1.f) < .55f) Line(tx + tw + 1, cy - 11, tx + tw + 1, cy + 11, Tint(255, 250, 244, k), 1.5f);
    if (!q.empty()) {
        const float xx = x + w - kSearchClear * .5f;
        const ImU32 xc = Alpha(Hit(mouse_, x + w - kSearchClear, y, kSearchClear, h) ? C_TEXT : C_DIM, k);
        Line(xx - 5, cy - 5, xx + 5, cy + 5, xc, 1.5f);
        Line(xx - 5, cy + 5, xx + 5, cy - 5, xc, 1.5f);
    }
}
int RelicUI::HeldStep(const UiInput& in) {
    const int d = in.upHeld == in.downHeld ? 0 : in.upHeld ? -1 : 1;
    if (d != holdDir_) { holdDir_ = d; holdAt_ = time_ + .38f; return 0; }
    if (!d || time_ < holdAt_) return 0;
    holdAt_ = time_ + .06f;
    return d;
}
//  搜索: the query moved. the keys on the first line ticked (else the first line): 不设条件 drops them all
void RelicUI::PickRequery() {
    PickLayoutFor(condPick_, &star_);
    const auto cnt = PickCounts(condPick_);
    const auto rows = PickRows(HeldCounts(), condPick_ >= 3, pickByHeld_ ? &cnt : nullptr, pickQuery_, pickColour_, pickGroup_);
    const auto& mine = PickList(condPick_);
    pickRow_ = 0; pickScroll_ = 0;
    int first = -1, ticked = -1;
    for (int i = 0; i < int(rows.size()); ++i) {
        if (rows[i].effect < 0) continue;
        if (first < 0) first = i;
        if (ticked < 0 && Holds(mine, rows[i].effect)) ticked = i;
    }
    pickRow_ = ticked >= 0 ? ticked : first >= 0 ? first : 0;
    if (pickRow_ >= PickVisible()) pickScroll_ = std::min(std::max(0, int(rows.size()) - PickVisible()), pickRow_ - 1);
}
// the line list for 条件１~３
bool RelicUI::InputPick(const UiInput& in0, ImVec2 m) {
    const int ck = condPick_;
    const bool autoK = ck == 3 || ck == 4;   // 抽取's 自动标记: a line can't be in both
    const bool drawK = ck >= 3;              // 抽取's lists (自动标记, 排除): only lines a 抽取 can roll
    PickLayoutFor(ck, &star_);
    auto close = [&]() { condPick_ = -1; if (autoK) AutoTidy(ck - 3); };
    //  搜索: a click in the box types (its ×: clears); typing, the letters go into the query and only the arrow keys,
    // Enter (决定 the line under the keys) and Esc (stop typing) keep their jobs; the mouse works as ever. A pad can't type.
    UiInput in = in0;
    {
        float qx, qw; PickSearchBox(body_, &qx, &qw);
        if (pickTyping_ && in0.padActive) pickTyping_ = false;
        if (in0.click && Hit(m, qx, kSearchY, qw, kSearchH)) {
            if (!pickQuery_.empty() && m.x >= qx + qw - kSearchClear) { pickQuery_.clear(); PickRequery(); Emit(AbyssUiCue::Cancel); }
            else if (!pickTyping_) Emit(AbyssUiCue::Navigate);
            pickTyping_ = true;
            return true;
        }
        if (!pickTyping_ && in0.arrowUp && !in0.padActive) {   // ↑ from the top line: into the box
            const auto cnt = PickCounts(ck);
            const auto rows = PickRows(HeldCounts(), drawK, pickByHeld_ ? &cnt : nullptr, pickQuery_, pickColour_, pickGroup_);
            int top = int(rows.size());
            for (int i = 0; i < int(rows.size()); ++i) if (rows[i].effect != -1) { top = i; break; }
            if (pickRow_ <= top) { pickTyping_ = true; Emit(AbyssUiCue::Navigate); return true; }
        }
        if (pickTyping_) {
            if (TypeInto(in0, pickQuery_, pickTyping_, in)) PickRequery();
            if (!pickTyping_) return true;
        }
    }
    {   //  颜色 ([ ] / LB RB) and 类别 (Z C / LT RT), or a click on a chip
        int c = pickColour_, gi = 0;
        for (int i = 0; i < 6; ++i) if (kPickGroup[i] == pickGroup_) gi = i;
        int gg = gi;
        if (in.click) {
            for (int j = -1; j < 4; ++j) { float x, w; PickColourChip(j, &x, &w); if (Hit(m, x, PickColourY() - 18, w, 36)) c = j; }
            for (int i = 0; i < 6; ++i) { float w; const float x = PickGroupChip(body_, i, &w); if (Hit(m, x, PickGroupY() - 18, w, 36)) gg = i; }
        }
        if (in.coarseLeft || in.coarseRight) c = (c + 1 + (in.coarseRight ? 1 : -1) + 5) % 5 - 1;
        if (in.catPrev || in.catNext) gg = (gg + (in.catNext ? 1 : -1) + 6) % 6;
        if (c != pickColour_ || gg != gi) { pickColour_ = c; pickGroup_ = kPickGroup[gg]; PickRequery(); Emit(AbyssUiCue::Navigate); return true; }
    }
    if (autoK) {   //  组合: a chip (its ×: that 组合 goes), ＋ a new one; X / pad X the next (past the last: a new one)
        const int k = ck - 3, n = int(auto_[k].size()), at = autoAt_[k];
        int to = -1;
        bool drop = false;
        if (in.click)
            for (int j = 0; j <= std::min(n, kCombos - 1); ++j) {
                if (j == n && n >= kCombos) break;
                float w; const float x = PickComboChip(body_, j, n, at, &w);
                if (!Hit(m, x, kPickComboY - 18, w, 36)) continue;
                to = j; drop = j == at && n > 1 && j < n && m.x >= x + w - kComboX - 6;
            }
        if (in.second) to = at + 1 < n ? at + 1 : !AutoList(k).empty() && n < kCombos ? n : 0;
        if (drop) {
            auto_[k].erase(auto_[k].begin() + at);
            autoAt_[k] = std::min(at, int(auto_[k].size()) - 1);
            AutoTidy(k, true); scroll_ = 0; Emit(AbyssUiCue::Cancel);
            return true;
        }
        if (to >= 0) {
            if (to == n) auto_[k].push_back(Combo{});
            if (to != at) { autoAt_[k] = to; AutoTidy(k, true); PickRequery(); Emit(AbyssUiCue::Navigate); }   // its first ticked line in view
            return true;
        }
    }
    const auto cnt = PickCounts(ck);
    const auto rows = PickRows(HeldCounts(), drawK, pickByHeld_ ? &cnt : nullptr, pickQuery_, pickColour_, pickGroup_);
    const int visible = PickVisible();
    const int maxScroll = std::max(0, int(rows.size()) - visible);
    {   // 按持有排序: its box or R / Y; the focused line stays focused
        float sx, sw; PickSortBox(body_, &sx, &sw);
        if ((in.click && Hit(m, sx - 8, kPickY + 14, sw + 16, 44)) || (in.reset && !in.rclick)) {
            const int e = pickRow_ >= 0 && pickRow_ < int(rows.size()) ? rows[pickRow_].effect : -2;
            pickByHeld_ = !pickByHeld_;
            const auto r2 = PickRows(HeldCounts(), drawK, pickByHeld_ ? &cnt : nullptr, pickQuery_, pickColour_, pickGroup_);
            for (int i = 0; i < int(r2.size()); ++i) if (r2[i].header < 0 && r2[i].effect == e) pickRow_ = i;
            if (pickRow_ < pickScroll_ + 1) pickScroll_ = std::max(0, pickRow_ - 1);
            if (pickRow_ >= pickScroll_ + visible) pickScroll_ = std::min(std::max(0, int(r2.size()) - visible), pickRow_ - visible + 1);
            Emit(AbyssUiCue::Navigate);
            return true;
        }
    }
    if (ck != kBanPick) {   //  至少 N 条: ← → or its arrows
        float lx, rx, cy; PickNeedBox(body_, &lx, &rx, &cy);
        int d = int(in.right) - int(in.left);
        if (in.click && Hit(m, lx - 20, cy - 20, 40, 40)) d = -1;
        if (in.click && Hit(m, rx - 20, cy - 20, 40, 40)) d = 1;
        if (d) {
            const int n = std::clamp(Need(ck) + d, 1, NeedMax(ck));
            if (n != Need(ck)) { NeedOf(ck) = n; scroll_ = 0; Emit(AbyssUiCue::Navigate); }
            else if (in.click) Emit(AbyssUiCue::LayerLimit);
            return true;
        }
    }
    auto choose = [&](int row) {   // tick / untick (不设条件: none, and the list closes)
        if (row < 0 || row >= int(rows.size()) || rows[row].effect == -1) return;
        const int e = rows[row].effect;
        auto& v = PickList(ck);
        scroll_ = 0;
        if (e == -3) {   //  全选: every line shown (but the other 自动标记's); all of them in already: out again
            std::vector<int> can;
            for (const PickRow& r : rows) if (r.effect >= 0 && !(autoK && AutoHolds(4 - ck, r.effect))) can.push_back(r.effect);
            bool all = !can.empty();
            for (int x : can) all = all && Holds(v, x);
            if (all) {
                auto& mu = PickMust(ck);
                for (int x : can) { v.erase(std::find(v.begin(), v.end(), x)); mu.erase(std::remove(mu.begin(), mu.end(), x), mu.end()); }
                Emit(AbyssUiCue::Cancel);
            }
            else { for (int x : can) if (!Holds(v, x)) v.push_back(x); Emit(can.empty() ? AbyssUiCue::LayerLimit : AbyssUiCue::Navigate); }
            return;
        }
        if (e < 0) {
            if (autoK) AutoClear(ck - 3); else { v.clear(); PickMust(ck).clear(); NeedOf(ck) = 1; }
            Emit(AbyssUiCue::Cancel); condPick_ = -1; return;
        }
        if (autoK && AutoHolds(4 - ck, e)) { Toast("已经选择了这个效果。", true); Emit(AbyssUiCue::LayerLimit); return; }
        if (ck == kBanPick && !Holds(v, e) && !BanRoom(e)) { Emit(AbyssUiCue::LayerLimit); return; }   //  排除: the caps
        if (Holds(v, e)) {
            v.erase(std::find(v.begin(), v.end(), e));
            auto& mu = PickMust(ck);
            mu.erase(std::remove(mu.begin(), mu.end(), e), mu.end());
            Emit(AbyssUiCue::Cancel);
        }
        else { v.push_back(e); Emit(AbyssUiCue::Navigate); }
    };
    auto must = [&](int row) {   //  必须 on / off (a line not ticked yet is ticked with it)
        if (ck == kBanPick || row < 0 || row >= int(rows.size()) || rows[row].effect < 0) return;
        const int e = rows[row].effect;
        if (autoK && AutoHolds(4 - ck, e)) { Toast("已经选择了这个效果。", true); Emit(AbyssUiCue::LayerLimit); return; }
        auto& v = PickList(ck);
        auto& mu = PickMust(ck);
        scroll_ = 0;
        if (Holds(mu, e)) { mu.erase(std::find(mu.begin(), mu.end(), e)); Emit(AbyssUiCue::Cancel); return; }
        if (const int no = MustRoom(mu, e, autoK)) { Toast(kMustFull[no], true); Emit(AbyssUiCue::LayerLimit); return; }
        if (!Holds(v, e)) v.push_back(e);
        mu.push_back(e);
        Emit(AbyssUiCue::Navigate);
    };
    //  收藏 on / off: the line moves to / from the 收藏 group. Below the top the lines in view stay where they are (the
    // first other one keeps its place); the keys stay at the same place (the next line comes under them)
    auto star = [&](int row) {
        if (row < 0 || row >= int(rows.size()) || rows[row].effect < 0) return;
        const int e = rows[row].effect, at = pickRow_ - pickScroll_;
        int anchor = -1, off = 0;
        for (int i = pickScroll_; i < std::min(int(rows.size()), pickScroll_ + visible); ++i)
            if (rows[i].effect >= 0 && rows[i].effect != e) { anchor = rows[i].effect; off = i - pickScroll_; break; }
        StarLine(e);
        const auto r2 = PickRows(HeldCounts(), drawK, pickByHeld_ ? &cnt : nullptr, pickQuery_, pickColour_, pickGroup_);
        const int max2 = std::max(0, int(r2.size()) - visible);
        if (pickScroll_ > 0 && anchor >= 0)
            for (int i = 0; i < int(r2.size()); ++i) if (r2[i].header < 0 && r2[i].effect == anchor) { pickScroll_ = std::clamp(i - off, 0, max2); break; }
        pickScroll_ = std::min(pickScroll_, max2);
        if (r2.empty()) { pickRow_ = 0; return; }
        int r = std::clamp(pickScroll_ + at, 0, int(r2.size()) - 1);
        for (int d : {1, -1}) {   // a title there: the next line, else the one before
            int s = r;
            while (s >= 0 && s < int(r2.size()) && r2[s].effect == -1) s += d;
            if (s >= 0 && s < int(r2.size())) { r = s; break; }
        }
        pickRow_ = r;
    };
    if (in.wheel) pickScroll_ = std::clamp(pickScroll_ - in.wheel * 2, 0, maxScroll);
    for (int k = 0; k < visible && pickScroll_ + k < int(rows.size()); ++k) {
        const float y = PickListY() + k * kPickRowH;
        if (Hit(m, kPickX + 20, y, kPickW - 40, kPickRowH) && rows[pickScroll_ + k].effect != -1) {
            if (in.mouseMoved) pickRow_ = pickScroll_ + k;
            if (in.click && rows[pickScroll_ + k].effect >= 0 && StarHit(m, y + kPickRowH * .5f)) { star(pickScroll_ + k); return true; }
            if (in.click && ck != kBanPick && rows[pickScroll_ + k].effect >= 0 && MustChipHit(m, y + kPickRowH * .5f)) { must(pickScroll_ + k); return true; }
            if (in.click) { choose(pickScroll_ + k); return true; }
        }
    }
    auto step = [&](int d) {
        int r = pickRow_;
        do { r += d; } while (r >= 0 && r < int(rows.size()) && rows[r].effect == -1);
        if (r >= 0 && r < int(rows.size())) { pickRow_ = r; Emit(AbyssUiCue::Navigate); }
    };
    const int held = pickTyping_ ? 0 : HeldStep(in0);
    if (in.up || held < 0) step(-1);
    if (in.down || held > 0) step(1);
    if (keysLead_) {   // as the grid
        if (pickRow_ < pickScroll_ + 1) pickScroll_ = std::max(0, pickRow_ - 1);
        if (pickRow_ >= pickScroll_ + visible) pickScroll_ = std::min(maxScroll, pickRow_ - visible + 1);
    }
    pickScroll_ = std::min(pickScroll_, maxScroll);
    if (in.confirm) choose(pickRow_);
    if (in.veto) must(pickRow_);   // V / pad View
    if (in.info) star(pickRow_);   //  I / pad R3 收藏
    if (in.back || in.rclick || (in.click && !Hit(m, kPickX, kPickY, kPickW, kPickH))) { close(); Emit(AbyssUiCue::Cancel); }
    return true;
}

bool RelicUI::InputConfirm(const UiInput& in, ImVec2 m) {
    const float by = kDlgY + kDlgH - 82, yesX = 960 - 180, noX = 960 + 10;
    int& focus = gConfirmFocus;   // 0 卖出 1 取消 (the safe one first)
    if (in.left) focus = 0;
    if (in.right) focus = 1;
    if (Hit(m, yesX, by, 170, 52) && in.mouseMoved) focus = 0;
    if (Hit(m, noX, by, 170, 52) && in.mouseMoved) focus = 1;
    const bool yes = (in.click && Hit(m, yesX, by, 170, 52)) || (in.confirm && focus == 0);
    const bool no = (in.click && Hit(m, noX, by, 170, 52)) || (in.confirm && focus == 1) || in.back || in.rclick;
    if (yes) { confirmOpen_ = false; focus = 1; SellChosen(); return true; }
    if (no) { confirmOpen_ = false; focus = 1; Emit(AbyssUiCue::Cancel); }
    return true;
}

// 兑换: 为王之证 → 暗痕 (1 换 500, 数量自选), Core spends them (圆桌 only)
// 重铸 (所有武器大类任选, 每件免费改一次): the dialog. One group per
// line the relic may still change: the line as it would read, its variants as chips (3 a row; the one it has now in corners),
// the chosen 〈武器大类〉's weapons; 仅限一次 over 重铸 / 取消. ← → ↑ ↓ pick (↑ ↓ go on to the other line), Enter 重铸.
namespace {
struct RcGroup { int slot = -1, line = -1, cur = 0, nvar = 0; float y = 0; };
struct RcLayout { RcGroup gr[3]; int n = 0; float top = 0, h = 0, by = 0; };
constexpr int kRcCols = 3;
constexpr float kRcChipW = 204, kRcChipH = 46, kRcGapX = 14, kRcGapY = 12, kRcTextH = 56, kRcMembersH = 54, kRcHead = 104;
float RcChipX(int v) { return 960 - (kRcCols * kRcChipW + (kRcCols - 1) * kRcGapX) * .5f + float(v % kRcCols) * (kRcChipW + kRcGapX); }
float RcChipY(const RcGroup& gr, int v) { return gr.y + kRcTextH + float(v / kRcCols) * (kRcChipH + kRcGapY); }
float RcChipsEnd(const RcGroup& gr) { return RcChipY(gr, gr.nvar - 1) + kRcChipH; }
RcLayout RecastLayout(const Relic& r) {
    RcLayout L;
    const int16_t eff[3] = {r.func, r.val[0], r.val[1]};
    float h = kRcHead;
    for (int i = 0; i < 3; ++i) {
        if (!((r.recast >> i) & 1) || eff[i] <= 0 || eff[i] >= eCount) continue;
        const int line = kEffects[eff[i]].line;
        if (line < 0 || line >= int(relic_cat_ui::kLines)) continue;
        RcGroup gr; gr.slot = i; gr.line = line; gr.cur = eff[i] - gLineBase[line]; gr.nvar = relic_cat_ui::kLine[line].nvar; gr.y = h + (L.n ? 22 : 0);   // a rule between
        if (gr.nvar < 2) continue;
        h = RcChipsEnd(gr) + kRcMembersH;
        L.gr[L.n++] = gr;
    }
    h += 34 + 82 + 6;   // 仅限一次, the buttons
    L.h = h; L.top = std::round((kH - h) * .5f); L.by = L.top + h - 82;
    for (int k = 0; k < L.n; ++k) L.gr[k].y += L.top;
    return L;
}
const char* RcLabel(int line, int v) { const auto& Ln = relic_cat_ui::kLine[line]; return relic_cat_ui::kVarLabel[Ln.varOff + v]; }
const char* RcMembers(const char* label) {
    for (unsigned i = 0; i < relic_cat_ui::kClasses; ++i) if (label && !strcmp(label, relic_cat_ui::kClass[i].label)) return relic_cat_ui::kClass[i].members;
    return nullptr;
}
}  // namespace
bool RelicUI::CanRecast() const {
    return tab_ == 1 && !CoreMode() && !sellMode_ && sel_ >= 0 && sel_ < int(relics_.size()) && relics_[sel_].recast && !relics_[sel_].IsCore();
}
void RelicUI::OpenRecast() {
    if (!CanRecast()) return;
    if (inRun_) { Toast("出击中无法变更。", true); Emit(AbyssUiCue::LayerLimit); return; }
    const Relic& r = relics_[sel_];
    const RcLayout L = RecastLayout(r);
    if (!L.n) return;
    recastUid_ = r.uid; recastFocus_ = 0;
    for (int& p : recastPick_) p = -1;
    for (int k = 0; k < L.n; ++k) recastPick_[L.gr[k].slot] = L.gr[k].cur;
    recastOpen_ = true; Emit(AbyssUiCue::PanelOpen);
}
void RelicUI::InputRecast(const UiInput& in, ImVec2 m) {
    const int idx = IndexOf(relics_, recastUid_);
    const RcLayout L = idx >= 0 ? RecastLayout(relics_[idx]) : RcLayout{};
    if (!L.n) { recastOpen_ = false; return; }
    recastFocus_ = std::clamp(recastFocus_, 0, L.n - 1);
    const float yesX = 960 - 180, noX = 960 + 10;
    if (in.click)
        for (int k = 0; k < L.n; ++k)
            for (int v = 0; v < L.gr[k].nvar; ++v)
                if (Hit(m, RcChipX(v), RcChipY(L.gr[k], v), kRcChipW, kRcChipH)) {
                    recastFocus_ = k;
                    if (recastPick_[L.gr[k].slot] != v) { recastPick_[L.gr[k].slot] = v; Emit(AbyssUiCue::Navigate); }
                    return;
                }
    if (in.left || in.right || in.up || in.down) {
        const RcGroup& gr = L.gr[recastFocus_];
        const int v0 = std::clamp(recastPick_[gr.slot], 0, gr.nvar - 1);
        int v = v0;
        if (in.left && v % kRcCols > 0) --v;
        if (in.right && v % kRcCols < kRcCols - 1 && v + 1 < gr.nvar) ++v;
        if (in.up) { if (v >= kRcCols) v -= kRcCols; else if (recastFocus_ > 0) { --recastFocus_; Emit(AbyssUiCue::Navigate); return; } }
        if (in.down) { if (v + kRcCols < gr.nvar) v += kRcCols; else if (recastFocus_ < L.n - 1) { ++recastFocus_; Emit(AbyssUiCue::Navigate); return; } }
        if (v != v0) { recastPick_[gr.slot] = v; Emit(AbyssUiCue::Navigate); }
        return;
    }
    const bool yes = (in.click && Hit(m, yesX, L.by, 170, 52)) || in.confirm;
    const bool no = (in.click && (Hit(m, noX, L.by, 170, 52) || !Hit(m, kDlgX, L.top, kDlgW, L.h))) || in.back || in.rclick;
    if (no) { recastOpen_ = false; Emit(AbyssUiCue::Cancel); return; }
    if (yes) Recast();
}
void RelicUI::Recast() {
    const int idx = IndexOf(relics_, recastUid_);
    if (idx < 0) { recastOpen_ = false; return; }
    const RcLayout L = RecastLayout(relics_[idx]);
    const uint32_t u = recastUid_;
    int last = -1;
    for (int k = 0; k < L.n; ++k) {
        const RcGroup& gr = L.gr[k];
        const int p = recastPick_[gr.slot];
        if (p < 0 || p == gr.cur || p >= gr.nvar) continue;
        if (!ReqOk(Req(relic_api::OpRecast, gr.slot, p, 0, &u, 1))) { if (last >= 0) { recastOpen_ = false; Refresh(); } return; }
        last = gr.slot;
    }
    if (last < 0) { Emit(AbyssUiCue::LayerLimit); return; }   // nothing changed
    recastOpen_ = false;
    sel_ = IndexOf(relics_, u);
    recastFxLine_ = last; recastFx_ = 0;
    Toast("已重铸遗物。");
    Emit(AbyssUiCue::SecondConfirm);
    Refresh();
}
void RelicUI::DebugRecast(int focus, int pick) {
    Refresh();
    OpenRecast();
    recastT_ = 1;
    const int idx = IndexOf(relics_, recastUid_);
    const RcLayout L = idx >= 0 ? RecastLayout(relics_[idx]) : RcLayout{};
    if (!L.n) return;
    recastFocus_ = std::clamp(focus, 0, L.n - 1);
    if (pick >= 0) recastPick_[L.gr[recastFocus_].slot] = std::min(pick, L.gr[recastFocus_].nvar - 1);
}
void RelicUI::OpenSigil() {
    if (inRun_) { Toast("出击中无法兑换。", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (sigils_ <= 0) { Toast("为王之证不足。", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (SigilMax() <= 0) { Toast("暗痕已达上限。", true); Emit(AbyssUiCue::LayerLimit); return; }
    sigilOpen_ = true; sigilN_ = std::clamp(sigilN_, 1, SigilMax());
    Emit(AbyssUiCue::PanelOpen);
}
int RelicUI::SigilMax() const {   // what is held, what 暗痕 still has room for, what one request takes
    const int room = (999999999 - std::max(0, murk_)) / relic_api::kSigilMurk;
    return std::min({std::max(0, sigils_), room, 9999});
}
void RelicUI::InputSigil(const UiInput& in, ImVec2 m) {
    const float cy = kSigDlgY + 126, by = kSigDlgY + kSigDlgH - 82, yesX = 960 - 180, noX = 960 + 10;
    const int hi = std::max(1, SigilMax());
    int d = int(in.right) - int(in.left) + 10 * (int(in.catNext) - int(in.catPrev));
    if (in.wheel) d += in.wheel > 0 ? 1 : -1;
    if (in.click && Hit(m, 960 - 150, cy - 24, 48, 48)) d = -1;
    if (in.click && Hit(m, 960 + 102, cy - 24, 48, 48)) d = 1;
    if (d) {
        const int n = std::clamp(sigilN_ + d, 1, hi);
        if (n != sigilN_) { sigilN_ = n; Emit(AbyssUiCue::Navigate); }
        return;
    }
    const bool yes = (in.click && Hit(m, yesX, by, 170, 52)) || in.confirm;
    const bool no = (in.click && (Hit(m, noX, by, 170, 52) || !Hit(m, kDlgX, kSigDlgY, kDlgW, kSigDlgH))) || in.back || in.rclick;
    if (no) { sigilOpen_ = false; Emit(AbyssUiCue::Cancel); return; }
    if (!yes) return;
    const int n = std::clamp(sigilN_, 1, hi);
    const int32_t st = Req(relic_api::OpSigil, n, 0, 0, nullptr, 0);
    if (st != relic_api::Ok) {
        if (st == relic_api::NoSigil) { Toast("为王之证不足。", true); Emit(AbyssUiCue::LayerLimit); }
        else if (st == relic_api::Full) { Toast("暗痕已达上限。", true); Emit(AbyssUiCue::LayerLimit); }
        else ReqOk(st);
        return;
    }
    sigilOpen_ = false;
    const ImVec2 src{960, cy}, dst{1755, 68};   // the murk flies up to the number (the number waits for it)
    const int k = std::clamp(n, 3, 12);
    for (int i = 0; i < k; ++i) {
        Fx f; f.kind = 3; f.t = -.05f - .03f * i; f.dur = .72f; f.a = {src.x + float((i * 53) % 90 - 45), src.y}; f.b = dst;
        f.s0 = float((i * 37) % 160 - 80); f.c = {255, 214, 140, 0};
        fx_.push_back(f);
    }
    murkHold_ = .05f + .03f * (k - 1) + .72f;
    Fx pl; pl.kind = 4; pl.t = -murkHold_ + .05f; pl.dur = .5f; pl.a = dst;
    fx_.push_back(pl);
    Emit(AbyssUiCue::Confirm);
}

void RelicUI::InputSettle(const UiInput& in, ImVec2 m) {
    const int n = int(settle_.size()), rows = (n + kSetCols - 1) / kSetCols;
    const float most = float(std::max(0, rows - kSetRows));
    //  (pad): the arrows walk the cards and 确定 as on 抽取's results (A / Enter 卖出 on a card, Y / V 喜爱); the mouse
    // takes over once it moves
    if (in.up || in.down || in.left || in.right) { setKeys_ = true; padHints_ = in.padActive; }
    else if (in.mouseMoved || in.click || in.wheel) setKeys_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }
    if (setKeys_) m = {-1e4f, -1e4f};
    const int d = int(in.wheel < 0 || in.catNext) - int(in.wheel > 0 || in.catPrev);
    float to = std::clamp(settleTop_ + float(d), 0.f, most);
    if (setKeys_ && n) {
        const int was = setCard_;
        if (setCard_ < 0) { if (in.up) setCard_ = setLast_ >= 0 && setLast_ < n ? setLast_ : (rows - 1) * kSetCols; }
        else if (in.left) setCard_ = std::max(0, setCard_ - 1);
        else if (in.right) setCard_ = std::min(n - 1, setCard_ + 1);
        else if (in.up) setCard_ = setCard_ >= kSetCols ? setCard_ - kSetCols : setCard_;
        else if (in.down) {
            if (setCard_ + kSetCols < n) setCard_ += kSetCols;
            else if (setCard_ / kSetCols + 1 < rows) setCard_ = n - 1;
            else { setLast_ = setCard_; setCard_ = -1; }
        }
        if (setCard_ != was) Emit(AbyssUiCue::Navigate);
        if (setCard_ >= 0) { const float r = float(setCard_ / kSetCols); to = std::clamp(std::clamp(to, r - kSetRows + 1, r), 0.f, most); }
    }
    if (to != settleTop_) { if (d) Emit(AbyssUiCue::Navigate); settleTop_ = to; }
    const SetLay L = SettleLay(n, settleOnly_ && order_.empty(), SettleBot());
    //  marks: the star = 喜爱, the chip under a card = 卖出 (V / Del on the card under the mouse)
    int over = -1;
    for (int j = 0; j < n; ++j) {
        float cx, cy;
        if (!SetCardAt(j, L.bot, &cx, &cy, true)) continue;
        if (Hit(m, cx - kSetStep * .5f, cy - kSetCardTop, kSetStep, kSetCardTop + L.bot)) over = j;
        const ImVec2 star{cx + kSetIcon * .42f, cy - kSetIcon * .42f};
        const float chipY = SetChipY(j, cy);
        if (in.click && Hit(m, star.x - 22, star.y - 22, 44, 44)) { SettleFav(j, star); return; }
        if (in.click && Hit(m, cx - kSellChipW * .5f, chipY - 17, kSellChipW, 34)) { SettleMark(j); return; }
    }
    const int cur = setKeys_ ? setCard_ : over;
    if (cur >= 0 && (in.veto || (in.reset && !in.rclick))) {
        float cx, cy; SetCardAt(cur, L.bot, &cx, &cy, false);
        SettleFav(cur, {cx + kSetIcon * .42f, cy - kSetIcon * .42f}); return;
    }
    if (cur >= 0 && (in.del || (setKeys_ && in.confirm))) { SettleMark(cur); return; }
    if (in.back || in.rclick) {   // marks first, then the page (nothing sold)
        if (std::count(setSell_.begin(), setSell_.end(), 1)) { setSell_.assign(setSell_.size(), 0); Emit(AbyssUiCue::Cancel); return; }
        settleOpen_ = false; Req(relic_api::OpSettleSeen, 0, 0, 0, nullptr, 0); Emit(AbyssUiCue::Cancel);
        return;
    }
    if (in.confirm || (in.click && settleT_ > .3f && Hit(m, 960 - 115, L.btn, 230, 60))) SettleDone();
}
//  获得的遗物 under the keys / a pad: the footer as on 抽取's results
const char* RelicUI::SettleKeys() const {
    const bool card = setCard_ >= 0;
    static std::string s;
    s = padHints_ ? PadLine(card ? "方向键 选择　A 卖出／取消　Y 喜爱　B 返回" : "方向键 选择　A 决定　B 返回")
                  : Keys(card ? "方向键 选择　Enter 卖出／取消　V 喜爱　Q 返回" : "方向键 选择　Enter 决定　Q 返回");
    return s.c_str();
}
// 获得的遗物: card j's icon centre; false when its row is out of view (whole: any part of it)
bool RelicUI::SetCardAt(int j, float bot, float* cx, float* cy, bool whole) const {
    const int n = int(settle_.size());
    if (j < 0 || j >= n) return false;
    const SetLay L = SettleLay(n, settleOnly_ && order_.empty(), bot);
    const int row = j / kSetCols, col = j % kSetCols, inRow = std::min(kSetCols, n - row * kSetCols);
    const float at = float(row) - settleShown_;
    *cx = 960 + (col - (inRow - 1) * .5f) * kSetStep;
    *cy = L.row0 + at * L.step;
    return whole ? at > -.02f && at < kSetRows - 1 + .02f : at > -1 && at < kSetRows;
}

// ============================================================ drawing
// 结算 card lines: a line's words in as few lines as cw allows (at most cap, … after the last), its number after the last
// one or on a line of its own. Two lines break at a ， when both halves fit (the one nearest the middle)
std::vector<std::string> RelicUI::SetWrap(int e, int grade, float cw, size_t cap) const {
    const auto fp = Pieces(e, grade);
    const float tail = fp.empty() ? 0.f : 10 + PiecesW(body_, bold_, fp, 20);
    const std::string s = kEffects[e].text;
    std::vector<std::string> l;
    if (TextW(body_, 20, s.c_str()) + tail > cw) {
        static const std::string kComma = "，";
        float best = 1e9f;
        for (size_t p = s.find(kComma); p != std::string::npos; p = s.find(kComma, p + 1)) {
            const std::string h1 = s.substr(0, p + kComma.size()), h2 = s.substr(p + kComma.size());
            const float w1 = TextW(body_, 20, h1.c_str()), w2 = TextW(body_, 20, h2.c_str()) + tail;
            if (h2.empty() || w1 > cw || w2 > cw || std::fabs(w1 - w2) >= best) continue;
            best = std::fabs(w1 - w2); l = {h1, h2};
        }
    }
    if (l.empty()) l = WrapEven(body_, 20, s.c_str(), cw, tail);
    if (l.empty()) l.push_back(std::string());
    if (l.size() > cap) { l.resize(cap); l[cap - 1] = Clip(body_, 20, (l[cap - 1] + "…").c_str(), cw); }
    if (tail > 0 && TextW(body_, 20, l.back().c_str()) + tail > cw) l.push_back(std::string());
    return l;
}
// a card's 特色 lines (at most two); a 核心遗物: its engine's name
std::vector<std::string> RelicUI::SetFunc(const Relic& r) const {
    if (r.IsCore() || r.func < 0) return {r.IsCore() ? std::string(EngineName(r.core)) : std::string()};
    return SetWrap(r.func, r.grade, kSetCardW, 2);
}
// a card's lines from its 特色's first (fy); the number rows from vy (a row's line up under its longest 特色). A 核心遗物's
// 调律 (they have no short name, so in words) follow its engine's name, a blank one's 固有效果 and cost. Returns how
// far down the lines reach; draw = false only measures.
float RelicUI::SetLines(const Relic& r, float cx, float fy, float vy, float ia, bool draw) {
    const auto lines = SetFunc(r);
    const bool func = !r.IsCore() && r.func >= 0;
    const auto fp = func ? Pieces(r.func, r.grade) : std::vector<Piece>{};
    if (draw && func) LineHit(r.func, r.grade, cx - kSetCardW * .5f, fy - 12, kSetCardW, 24.f * lines.size());
    // words centred on cx, its number after the last line; a diamond before the first (dot != 0)
    auto words = [&](const std::vector<std::string>& wl, const std::vector<Piece>& num, float y, ImU32 tc, ImU32 dot) {
        for (size_t i = 0; i < wl.size(); ++i, y += 24) {
            if (!draw) continue;
            const bool last = i + 1 == wl.size() && !num.empty();
            const float tw = TextW(body_, 20, wl[i].c_str()), pw = last ? PiecesW(body_, bold_, num, 20) : 0.f;
            const float gap = last && tw > 0 ? 10.f : 0.f, x0 = cx - (tw + gap + pw) * .5f;
            if (i == 0 && dot) Diamond(x0 - 12, y, 3.5f, dot);
            TextMid(body_, 20, x0, y, tc, wl[i].c_str());
            if (last) DrawPieces(body_, bold_, num, x0 + tw + gap, y, 20, Alpha(C_TEXT, ia), ia);
        }
        return y;
    };
    float y = fy;
    const ImU32 fc = func ? LineCol(r.func, Alpha(C_TEXT, ia), ia) : Alpha(C_TEXT, ia);
    for (size_t i = 0; i < lines.size(); ++i, y += 24) {
        if (!draw) continue;
        if (i + 1 == lines.size() && !fp.empty()) words({lines[i]}, fp, y, fc, 0);   // the 特色's own number
        else if (!func && i == 0) TextMid(bold_, 20, cx, y, Col(kCoreGold, ia), lines[i].c_str(), .5f);
        else TextMid(body_, 20, cx, y, fc, lines[i].c_str(), .5f);
    }
    float bot = y - 12;
    if (r.IsBlank()) {
        const EngineDef& en = kEngines[r.core];
        y += 10;
        y = words(WrapEven(body_, 20, en.boon, kSetCardW), {}, y, Alpha(C_TEXT, ia), 0);
        if (en.boon2) y = words(WrapEven(body_, 20, en.boon2, kSetCardW), {}, y + 6, Alpha(C_TEXT, ia), 0);
        if (en.boon3) y = words(WrapEven(body_, 20, en.boon3, kSetCardW), {}, y + 6, Alpha(C_TEXT, ia), 0);
        if (en.bane) y = words(WrapEven(body_, 20, en.bane, kSetCardW), {}, y + 6, Col(kBaneRgb, ia), 0);
        return y - 12;
    }
    if (r.IsCore()) {
        y += 10;
        for (int e : r.val) {
            if (e < 0) continue;
            y = words(SetWrap(e, r.grade, kSetCardW - 24, 3), Pieces(e, r.grade), y, Alpha(C_TEXT, ia), Col(kCoreGold, .8f * ia)) + 6;
            bot = y - 18;
        }
        return bot;
    }
    for (int e : r.val) {
        if (e < 0) continue;
        if (draw) {
            const auto pc = Chips(body_, e, r.grade, 20, kSetCardW - 24);
            const float w = PiecesW(body_, bold_, pc, 20);
            Diamond(cx - w * .5f - 12, vy, 3.5f, Col(kGroupRgb[int(GroupOf(kEffects[e].kind))], .9f * ia));
            DrawPieces(body_, bold_, pc, cx - w * .5f + 2, vy, 20, Alpha(C_TEXT, ia), ia);
            LineHit(e, r.grade, cx - w * .5f - 20, vy - 13, w + 30, 26);
        }
        bot = vy + 13;
        vy += 26;
    }
    return bot;
}
// how far the cards reach below their icon's centre (a row's number rows line up under its longest 特色)
float RelicUI::SettleBot() {
    const int n = int(settle_.size());
    float bot = 0;
    for (int row = 0; row * kSetCols < n; ++row) {
        const int j0 = row * kSetCols, j1 = std::min(n, j0 + kSetCols);
        int fl = 0;
        for (int j = j0; j < j1; ++j) fl = std::max(fl, int(SetFunc(settle_[j]).size()));
        for (int j = j0; j < j1; ++j) bot = std::max(bot, SetLines(settle_[j], 0, kSetTextDy, kSetTextDy + 24.f * fl + 10, 0, false));
    }
    return bot + 8 + 10;   // the 卖出 chip under the longest card reaches into the row gap
}
//  获得的遗物: the 卖出 chip's centre, under card j's own last line
float RelicUI::SetChipY(int j, float cy) {
    const int n = int(settle_.size()), j0 = j / kSetCols * kSetCols, j1 = std::min(n, j0 + kSetCols);
    int fl = 0;
    for (int q = j0; q < j1; ++q) fl = std::max(fl, int(SetFunc(settle_[q]).size()));
    return cy + SetLines(settle_[j], 0, kSetTextDy, kSetTextDy + 24.f * fl + 10, 0, false) + 26;
}

// 结算: what the last run brought as the 抽取 results' cards (icon, 品阶, 特色, numbers), one after another, five to a
// row; past two rows it scrolls a row at a time (the rows past an edge fade out, a bar at the right says where)
void RelicUI::DrawSettle(float a, bool bg) {
    if (settleK_ <= 0 || settle_.empty()) return;
    const float k = Ease(settleK_) * a;
    const int n = int(settle_.size()), rows = (n + kSetCols - 1) / kSetCols;
    const SetLay L = SettleLay(n, settleOnly_ && order_.empty(), SettleBot());
    if (bg) Rect(0, 0, kW, kH, Tint(2, 2, 8, .92f * k));   // was .86 / .7 (the page's words showed through)
    {   // a dark band holds the block (as the 抽取 reveal's)
        const ImU32 c0 = Tint(4, 3, 12, 0), c1 = Tint(4, 3, 12, .8f * k);
        const float y1 = L.title - 50, y2 = L.btn + 100;
        g.dl->AddRectFilledMultiColor(g.P(0, y1 - 90), g.P(kW, y1), c0, c0, c1, c1);
        Rect(0, y1, kW, y2, c1);
        g.dl->AddRectFilledMultiColor(g.P(0, y2), g.P(kW, y2 + 90), c1, c1, c0, c0);
    }
    TextMid(bold_, 34, 960, L.title, Alpha(C_TEXT, k), "获得的遗物", .5f);
    {   // a hairline under the title, fading to both sides
        const ImU32 c0 = Tint(200, 190, 235, 0), c1 = Tint(200, 190, 235, .4f * k);
        g.dl->AddRectFilledMultiColor(g.P(960 - 220, L.title + 30), g.P(960, L.title + 31), c0, c1, c1, c0);
        g.dl->AddRectFilledMultiColor(g.P(960, L.title + 30), g.P(960 + 220, L.title + 31), c1, c0, c0, c1);
    }
    const float most = float(std::max(0, rows - kSetRows));
    settleTop_ = std::clamp(settleTop_, 0.f, most);
    settleShown_ = debugFreeze_ ? settleTop_ : settleShown_ + (settleTop_ - settleShown_) * std::min(1.f, dt_ * 14);
    if (std::fabs(settleShown_ - settleTop_) < .002f) settleShown_ = settleTop_;
    const float clipT = L.row0 - kSetCardTop - 8, clipB = L.row0 + (L.rows - 1) * L.step + L.bot + 8;
    const bool scroll = most > 0;
    if (scroll) g.dl->PushClipRect(g.P(0, clipT), g.P(kW, clipB), true);
    const int tipWas = tipLine_, gradeWas = tipGrade_;   // a row cut by an edge: no card for its hidden part
    int fl[32 / kSetCols + 2]{};   // a row's numbers line up under its longest 特色
    for (int j = 0; j < n && j / kSetCols < int(std::size(fl)); ++j) fl[j / kSetCols] = std::max(fl[j / kSetCols], int(SetFunc(settle_[j]).size()));
    for (int j = 0; j < n; ++j) {
        const Relic& r = settle_[j];
        const int row = j / kSetCols, col = j % kSetCols, inRow = std::min(kSetCols, n - row * kSetCols);
        const float at = float(row) - settleShown_;   // rows below the top of the view
        if (at <= -1 || at >= kSetRows || row >= int(std::size(fl))) continue;
        const float cx = 960 + (col - (inRow - 1) * .5f) * kSetStep, cy = L.row0 + at * L.step;
        const float edge = Clamp01(1 - std::fabs(at - std::clamp(at, 0.f, float(kSetRows - 1))) * 1.6f);
        const float since = settleT_ - .15f - .05f * std::min(j, 14);
        const float ia = Clamp01(since / .25f) * k * edge;   // one after another
        if (ia <= 0) continue;
        const Rgb gc = GradeRgb(r.grade);
        const float pop = 1 + .12f * (1 - Ease(Clamp01(since / .3f)));
        // the higher 品阶 land with more light (IV up: a flash and the glyph ring); marked 卖出: dimmed, the tick on it
        const bool sell = j < int(setSell_.size()) && setSell_[j];
        const bool hov = settleOpen_ && (setKeys_ ? j == setCard_ : Hit(mouse_, cx - kSetStep * .5f, cy - kSetCardTop, kSetStep, kSetCardTop + L.bot) && mouse_.y >= clipT && mouse_.y <= clipB);
        const float ib = ia * (sell ? .42f : 1.f);
        if (hov && setKeys_) Cursor(cx - kSetStep * .5f + 6, cy - kSetCardTop, kSetStep - 12, kSetCardTop + L.bot, Tint(170, 140, 255, .55f * ia), 50);
        if (r.grade >= 4) {
            const float fl0 = Clamp01(1 - since / .6f);
            if (fl0 > 0 && fl0 < 1) ImgRot("FX_BURST", cx, cy, kSetIcon * (2.2f + 1.4f * (1 - fl0)), kSetIcon * (2.2f + 1.4f * (1 - fl0)), j * 1.3f, Col(Mix(gc, {255, 255, 255}, .5f), fl0 * k * edge));
            ImgRot("FX_GLYPHS", cx, cy, kSetIcon * 1.45f, kSetIcon * 1.45f, time_ * .25f + j, Col(gc, .32f * ib));
        }
        if (hov) Glow(cx, cy, kSetIcon * .85f, kSetIcon * .85f, gc, .22f * ia);
        Glow(cx, cy + kSetIcon * .4f, kSetIcon * .75f, 20, gc, .45f * ib);
        DrawRelicIcon(r, cx, cy, kSetIcon * pop, ib);
        if (sell) {
            Disc(cx - kSetIcon * .38f, cy - kSetIcon * .38f, 14, Alpha(C_COST, ia));
            Check(cx - kSetIcon * .38f - 7, cy - kSetIcon * .38f, 14, Tint(255, 255, 255, ia));
        }
        const ImVec2 star{cx + kSetIcon * .42f, cy - kSetIcon * .42f};
        if (r.fav) Star(star.x, star.y, 10, Col(kCoreGold, ia));
        else if (hov) Star(star.x, star.y, 10, Alpha(Hit(mouse_, star.x - 22, star.y - 22, 44, 44) ? C_TEXT : C_DIM, .7f * ia));
        TextMid(bold_, 26, cx, cy + kSetIcon * .5f + 24, Col(Mix(gc, {255, 255, 255}, .25f), ib), kGradeName[r.grade], .5f);
        const float fy = cy + kSetTextDy;
        SetLines(r, cx, fy, fy + 24.f * fl[row] + 10, sell ? ia * .5f : ia, true);
        if (sell || hov) {   // 卖出
            const float chipY = SetChipY(j, cy), x0 = cx - kSellChipW * .5f, y0 = chipY - 17;
            const bool on = Hit(mouse_, x0, y0, kSellChipW, 34);
            FogChip(x0, y0, kSellChipW, 34, sell, on, ia);
            if (sell) Check(x0 + 14, chipY, 11, Tint(255, 255, 255, ia));
            TextMid(sell ? bold_ : body_, 20, cx + (sell ? 9 : 0), chipY, sell ? Alpha(C_TEXT, ia) : Alpha(on ? C_TEXT : C_DIM, ia), "卖出", .5f);
        }
    }
    if (scroll) {
        g.dl->PopClipRect();
        if (mouse_.y < clipT || mouse_.y > clipB) { tipLine_ = tipWas; tipGrade_ = gradeWas; }
        const float bx = 960 + 2.5f * kSetStep + 24, by = clipT + 20, bh = clipB - clipT - 40, all = float(rows);
        Rect(bx, by, bx + 3, by + bh, Tint(60, 56, 80, .7f * k));
        Rect(bx, by + bh * settleShown_ / all, bx + 3, by + bh * (settleShown_ + kSetRows) / all, Alpha(C_GOLD, .85f * k));
    }
    Button(bold_, 960 - 115, L.btn, 230, 60, "确定", mouse_, k, C_GOLD, !setKeys_ || setCard_ < 0);
    if (const int gain = SettleGain()) {   // what the marked ones sell for
        const std::string s = "暗痕 +" + Num(gain);
        TextMid(body_, 22, 960 + 115 + 30, L.btn + 30, Alpha(C_GOLD, k), s.c_str());
    }
    if (settleOnly_ && setKeys_) Text(body_, 22, 116, kFooterY, Alpha(C_TEXT, .78f * k), SettleKeys());   // over the result: the page's own footer is not drawn
}
void RelicUI::DrawBackground(float a) {
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, a));
    Img("ETERNAL_BACKGROUND", 0, 0, kW, kH, Tint(255, 255, 255, a));
    Rect(96, 128, 1812, 994, Tint(1, 2, 8, .18f * a));
}

void RelicUI::DrawHeader(float a) {
    const float slide = (1 - a) * -20;
    Img("ETERNAL_TITLE_VEIL", 70, -6 + slide, 500, 145, Tint(255, 255, 255, .55f * a));
    Text(bold_, 44, 122, 42 + slide, Alpha(C_TEXT, a), "遗物");
    Hair(100, 132, 1720, Tint(200, 190, 235, .34f * a));
    const std::string m = Num(int(std::round(murkShown_)));
    TextMid(bold_, 36, 1810, 68 + slide, Alpha(C_GOLD, a), m.c_str(), 1);
    TextMid(body_, 20, 1810 - TextW(bold_, 36, m.c_str()) - 14, 72 + slide, Alpha(C_DIM, a), "暗痕", 1);
    // the pages: glyph over the word, the tab light under the one shown; their keys at both ends
    const float target = TabX(tab_);
    const float tx = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    TabCursor(tx, kTabW, a);
    static constexpr int kTabGlyph[kTabs] = {GEquip, GUpgrade, GDraw, GLines, GSettings, GPlan};
    for (int c = 0; c < kTabs; ++c) {
        const float x = TabX(c), cx = x + kTabW * .5f;
        const bool hov = Hit(mouse_, x, kTabY, kTabW, kTabH);
        const float near_ = std::max(Clamp01(1 - std::abs(tx - x) / (kTabW + kTabGap)), hov ? .6f : 0.f);
        GlyphLit(kTabGlyph[c], cx, kTabIconY + slide, 64, near_, (.7f + .3f * near_) * a);
        TextMid(bold_, 22, cx, kTabWordY + slide, Col(Mix({140, 136, 128}, {240, 234, 218}, near_), a), kTabName[c], .5f);
        if (c == 0 && std::any_of(relics_.begin(), relics_.end(), [](const Relic& r) { return r.fresh; })) {   // something new
            const float p = .7f + .3f * std::sin(time_ * 3), nx = cx + 30, ny = kTabIconY - 22 + slide;
            Glow(nx, ny, 14, 14, kViolet, .6f * p * a);
            Disc(nx, ny, 4, Col(Mix(kViolet, {255, 255, 255}, .5f), a));
        }
    }
    {
        const char* kl = padHints_ ? PadKey("LT") : "Z";
        const char* kr = padHints_ ? PadKey("RT") : "C";
        const float cy = kTabIconY + 14 + slide, right = TabX(kTabOrder[kTabs - 1]) + kTabW;
        KeyCap(bold_, kl, kTabX - 18 - std::max(TextW(bold_, 16, kl) + 16, 26.f), cy, .7f * a, 16);
        KeyCap(bold_, kr, right + 18, cy, .7f * a, 16);
    }
    if (tab_ == 0 || PlanTab()) {   // 角色: every hero keeps their own vessels (方案: their own plans)
        const float cy = kHeroY + kHeroH * .5f;
        const bool hl = Hit(mouse_, kHeroX, kHeroY, kHeroHit, kHeroH), hr = Hit(mouse_, kHeroX + kHeroW - kHeroHit, kHeroY, kHeroHit, kHeroH);
        const char* kl = padHints_ ? PadKey("LB") : "[";
        const char* kr = padHints_ ? PadKey("RB") : "]";
        const float wr = std::max(TextW(bold_, 16, kr) + 16, 26.f);
        const float al = kHeroX + KeyCap(bold_, kl, kHeroX, cy, (hl ? .9f : .7f) * a, 16) + 22, ar = kHeroX + kHeroW - wr - 22;
        Arrow(al, cy, 9, false, Alpha(hl ? C_TEXT : C_GOLD, a));
        DrawHero(hero_, al + 50, cy, 52, Tint(255, 255, 255, a));
        TextMid(bold_, 30, al + 88, cy, Alpha(C_TEXT, a), kHeroName[hero_]);
        Arrow(ar, cy, 9, true, Alpha(hr ? C_TEXT : C_GOLD, a));
        KeyCap(bold_, kr, kHeroX + kHeroW - wr, cy, (hr ? .9f : .7f) * a, 16);
    }
}

void RelicUI::DrawFooter(float a) {
    const bool pad = padHints_;
    const char* t;
    if (view_ && shopOn_) t = pad ? "↑ ↓ 选择　LB / RB 切换玩家　Start 刷新商品　B 返回" : "↑ ↓ 选择　← → 切换玩家　F 刷新商品　Q 返回";
    else if (view_) t = pad ? "↑ ↓ 选择　LB / RB 切换玩家　B 返回" : "↑ ↓ 选择　← → 切换玩家　Q 返回";
    else if (settleOpen_ && setKeys_) { Text(body_, 22, 116, kFooterY, Alpha(C_TEXT, .78f * a), SettleKeys()); return; }
    else if (settleOpen_) t = (settle_.size() + kSetCols - 1) / kSetCols > size_t(kSetRows) ? (pad ? "方向键 选择　A 决定　B 返回" : "滚轮 滚动　Enter 确定") : (pad ? "方向键 选择　A 决定　B 返回" : "Enter 确定");
    else if (confirmOpen_) t = pad ? "方向键 选择　A 决定　B 取消" : "← → 选择　Enter 决定　Q 取消";
    else if (sigilOpen_) t = pad ? "← → 数量　LT / RT ±10　A 兑换　B 取消" : "← → 数量　Enter 兑换　Q 取消";
    else if (recastOpen_) t = pad ? "方向键 选择　A 重铸　B 取消" : "方向键 选择　Enter 重铸　Q 取消";
    else if (PlanTab()) t = PlanKeys(pad);
    else if (condPick_ >= 0 && pickTyping_) t = "↑ ↓ 选择　Enter 选择／取消　Esc 结束输入";   //  搜索
    else if (condPick_ == kBanPick) {   //  排除: no 条数;  I / pad R3 收藏
        static std::string k;
        k = pad ? "↑ ↓ 选择　LB / RB 颜色　LT / RT 类别　A 选择／取消　R3 收藏　Y 排序　B 返回"
                : std::string("点击 / Enter 选择／取消　") + KeyName(binds_[BindInfo]) + " 收藏　[ ] 颜色　Z / C 类别　R 排序　Q 返回";
        t = k.c_str();
    }
    else if (condPick_ == 3 || condPick_ == 4) {   //  组合: X / pad X
        static std::string k;
        k = pad ? "↑ ↓ 选择　← → 条数　X 组合　LB / RB 颜色　LT / RT 类别　A 选择／取消　View 必须　R3 收藏　Y 排序　B 返回"
                : std::string("点击 / Enter 选择／取消　") + KeyName(binds_[BindFav]) + " 必须　" + KeyName(binds_[BindInfo]) + " 收藏　← → 条数　" + KeyName(binds_[BindSort]) + " 组合　[ ] 颜色　Z / C 类别　R 排序　Q 返回";
        t = k.c_str();
    }
    else if (condPick_ >= 0) {   //  V / pad View 必须
        static std::string k;
        k = pad ? "↑ ↓ 选择　← → 条数　LB / RB 颜色　LT / RT 类别　A 选择／取消　View 必须　R3 收藏　Y 排序　B 返回"
                : std::string("点击 / Enter 选择／取消　") + KeyName(binds_[BindFav]) + " 必须　" + KeyName(binds_[BindInfo]) + " 收藏　← → 条数　[ ] 颜色　Z / C 类别　R 排序　Q 返回";
        t = k.c_str();
    }
    else if (filterOpen_) t = pad ? "方向键 选择　A 决定　Y 重置　B 关闭" : "点击 / Enter 决定　R 重置　F / Q 关闭";
    else if (sellMode_) {   //  V / View: 卖出｜喜爱
        static std::string k;
        const char* side = favPick_ ? " 卖出" : " 喜爱";
        if (CoreMode()) k = pad ? std::string("← → 切换　↑ ↓ 选择　A 选择／取消　View") + side
                                : std::string(keysOnGrid_ ? "← → 切换　↑ ↓ 选择　Enter 选择／取消　" : "点击 选择／取消　") + KeyName(binds_[BindFav]) + side;
        else k = pad ? std::string("A 选择／取消　按住 A 连选　View") + side : std::string("点击 选择／取消　拖动 框选　Shift 连选　") + KeyName(binds_[BindFav]) + side;
        t = k.c_str();
    }
    else if (tab_ == 2 && pullT_ >= 0 && pullT_ < PullEnd()) t = pad ? "A 跳过" : "点击 / Enter 跳过";
    else if (tab_ == 2 && pullT_ >= 0 && stageKeys_ && resFocus_ >= 0) t = pad ? "方向键 选择　A 卖出／取消　Y 喜爱　B 返回" : "方向键 选择　Enter 卖出／取消　V 喜爱　Q 返回";   // a card under the keys
    else if (tab_ == 2 && pullT_ >= 0) t = pad ? "方向键 选择　A 决定　Y 喜爱　B 返回" : "方向键 选择　Enter 决定　V 喜爱　Del 卖出　Q 返回";
    else if (tab_ == 2) t = pad ? "方向键 选择　A 决定　B 返回" : "方向键 选择　Enter 决定　Q 返回";
    else if (tab_ == 4 && capture_ >= 0) t = pad ? "按下按键　B 取消" : "按下按键　Q 取消";
    else if (tab_ == 4) t = pad ? "↑ ↓ 选择　A 更改　B 返回" : "点击 / Enter 更改　↑ ↓ 选择　Q 返回";
    else if (tab_ == 3 && lineTyping_) t = "↑ ↓ 选择　Enter 查看　Esc 结束输入";   //  搜索
    else if (tab_ == 3) {   //  I / pad R3 收藏
        static std::string k;
        k = pad ? "LB / RB 颜色　← → 类别　↑ ↓ 选择　A 查看　R3 收藏　B 返回"
                : std::string("[ ] 颜色　← → 类别　↑ ↓ 选择　Enter 查看　") + KeyName(binds_[BindInfo]) + " 收藏　Q 返回";
        t = k.c_str();
    }
    else if (lineFocus_ >= 0 && tab_ < 2) t = pad ? "↑ ↓ 选择词条　R3 / B 返回" : "↑ ↓ 选择词条　I / Q 返回";
    else if (tab_ == 0 && vesselNaming_ >= 0) t = "Enter 确定　Esc 取消";   //  改名
    else if (tab_ == 0 && planSaving_) t = PlanSaveKeys(pad);   //  保存为方案
    else if (dragIdx_ >= 0) t = dragFrom_ >= 0 ? "放到栏位 装备　放到别处 卸下　右键 / Q 取消" : "放到栏位 装备　右键 / Q 取消";
    else if (CoreMode() && keysOnGrid_) t = pad ? "← → 切换　↑ ↓ 选择　A 装备／卸下　View 喜爱　B 返回" : "← → 切换　↑ ↓ 选择　Enter 装备／卸下　V 喜爱　Q 返回";
    else if (CoreMode()) t = pad ? "方向键 选择　A 决定　B 返回" : "点击 装备／卸下　V 喜爱　Q 返回";
    else if (tab_ == 0 && saveFocus_) t = pad ? "A 保存为方案　↓ / B 返回" : "Enter 保存为方案　↓ / Q 返回";
    else if (tab_ == 0 && vesselFocus_) t = pad ? "← → 选择器皿　↑ 保存为方案　↓ / B 返回" : "← → 选择器皿　↑ 保存为方案　F2 改名　↓ / Q 返回";
    else if (tab_ == 0 && keysOnGrid_) t = pad ? "A 装备／卸下　View 喜爱　R3 详情　B 返回" : "Enter 装备／卸下　V 喜爱　I 详情　Q 返回";
    else if (tab_ == 0)
        t = pad ? "方向键 选择栏位　A 决定　B 返回" : "点击 装备／卸下　拖动 换位　右键 强化　V 喜爱　I 详情　F2 器皿改名　Q 返回";
    else if (CanRecast()) t = pad ? "方向键 选择遗物　LB / RB 品阶　A 强化　R3 重铸　B 返回" : "点击 选择遗物　[ ] 品阶　Enter 强化　R 重铸　I 详情　Q 返回";
    else t = pad ? "方向键 选择遗物　LB / RB 品阶　A 强化　R3 详情　B 返回" : "点击 选择遗物　[ ] 品阶　Enter 强化　I 详情　Q 返回";
    Text(body_, 22, 116, kFooterY, Alpha(C_TEXT, .78f * a), pad ? PadLine(t).c_str() : Keys(t).c_str());
}

void RelicUI::DrawCoreIcon(int engine, float cx, float cy, float size, float a) {
    const Sprite& c = g.sp->Get("RL_CORES");
    if (!c) return;
    const float iu = .5f / c.w, iv = .5f / c.h, k = float(engine), n = float(kEngineCount);
    Img("RL_CORES", cx - size / 2, cy - size / 2, size, size, Tint(255, 255, 255, a), {k / n + iu, iv}, {(k + 1) / n - iu, 1 - iv});
}
void RelicUI::DrawRelicIcon(const Relic& r, float cx, float cy, float size, float a) {
    if (r.IsCore()) { DrawCoreIcon(r.core, cx, cy, size * 1.06f, a); return; }
    const Sprite& t = g.sp->Get("RL_RELICS");
    if (!t) return;
    const int i = r.Icon(), c = i % 12, row = i / 12;
    const float iu = .5f / t.w, iv = .5f / t.h;
    Img("RL_RELICS", cx - size / 2, cy - size / 2, size, size, Tint(255, 255, 255, a),
        {c / 12.f + iu, row / 6.f + iv}, {(c + 1) / 12.f - iu, (row + 1) / 6.f - iv});
}
void RelicUI::DrawGradeBadge(int gr, float cx, float cy, float a, float px) {
    if (gr < 1) return;
    TextMid(bold_, px, cx, cy, Col(Mix(GradeRgb(gr), {255, 255, 255}, .15f), a), kGradeName[gr], .5f);
}
// a 核心遗物 copy's 调律, one per line, centred in h (the 核心遗物 view); a relic: 特色 on top, the two numbers under it
void RelicUI::DrawRelicLines(const Relic& r, float x, float y, float w, float a, float h) {
    if (r.IsCore()) {
        const int n = int(r.val[0] >= 0) + int(r.val[1] >= 0) + int(r.val[2] >= 0);
        const float step = 26, px = 20;
        float cy = y + h * .5f - (n - 1) * step * .5f;
        for (int e : r.val) {
            if (e < 0) continue;
            const auto p = Pieces(e, r.grade);
            const float vw = PiecesW(body_, bold_, p, px) + 12;
            TextMid(body_, px, x, cy, Alpha(C_TEXT, .9f * a), Clip(body_, px, kEffects[e].text, w - vw).c_str());
            DrawPieces(body_, bold_, p, x + w, cy, px, Col(Mix({236, 232, 222}, GradeRgb(r.grade), .5f), a), a, 1);
            cy += step;
        }
        return;
    }
    const auto fp = Pieces(r.func, r.grade);
    const float fw = fp.empty() ? 0 : PiecesW(body_, bold_, fp, 20) + 14;
    const std::string ft = r.made && r.func <= 0 ? std::string() : Clip(body_, 21, kEffects[r.func].text, w - fw);   // 自制: the 特色 may be empty
    LineHit(r.func, r.grade, x, y + 4, w, 32);
    TextMid(body_, 21, x, y + 20, LineCol(r.func, Alpha(C_TEXT, a), a), ft.c_str());
    if (!fp.empty()) DrawPieces(body_, bold_, fp, x + TextW(body_, 21, ft.c_str()) + 14, y + 20, 20, Alpha(C_TEXT, a), a);
    float xx = x;
    const bool two = r.val[0] >= 0 && r.val[1] >= 0;
    for (int i = 0; i < 2; ++i) {
        const int e = r.val[i];
        if (e < 0) continue;
        const float room = two && i == 0 ? (w - 58) * .5f : x + w - xx - 14;
        Diamond(xx + 4, y + 47, 3.5f, Col(kGroupRgb[int(GroupOf(kEffects[e].kind))], .9f * a));
        const float cw0 = 14 + DrawPieces(body_, bold_, Chips(body_, e, r.grade, 20, room), xx + 14, y + 46, 20, Alpha(C_TEXT, a), a);
        LineHit(e, r.grade, xx - 4, y + 32, cw0 + 12, 30);
        xx += cw0 + 30;
    }
}

// the hero's vessels, all at once: icon, name, and what each holds (six sockets in their colours, filled = equipped;
// the diamond = 核心遗物)
void RelicUI::DrawVessels(float a) {
    for (int k = 0; k < kVesselCount; ++k) {
        const float x = kLeftX + k * (kVesselW + kVesselGap), y = kVesselY, cy = y + kVesselH * .5f;
        const bool on = k == vessel_[hero_], hov = Hit(mouse_, x, y, kVesselW, kVesselH);
        Rect(x, y, x + kVesselW, y + kVesselH, Tint(12, 10, 22, (on ? .88f : .62f) * a));
        if (on && vesselFocus_) FocusFrame(x, y, kVesselW, kVesselH, time_, a);   // the keys' cursor
        else if (on) LitFrame(x, y, kVesselW, kVesselH, Tint(255, 255, 255, .95f * a));
        else Bezel(x, y, kVesselW, kVesselH, Tint(255, 255, 255, (hov ? .5f : .2f) * a));
        DrawVessel(hero_, k, x + 30, cy, 54, (on || hov ? 1.f : .62f) * a);
        const ImU32 nc = Alpha(on || hov ? C_TEXT : C_DIM, a);
        if (k == vesselNaming_) {   //  改名: the name being typed, a gold line under it, the caret
            const std::string shown = nametext::Shown(vesselText_);
            const float tw = shown.empty() ? 0.f : PlayerName(shown, x + 60, y + 22, 20, nc, kVesselW - 72);
            CaretAt(x + 62 + tw, y + 11, 22);
            Rect(x + 57, y + 36, x + kVesselW - 8, y + 38, Alpha(C_GOLD, a));
            if (std::fmod(time_, 1.f) < .55f) Line(x + 62 + tw, y + 11, x + 62 + tw, y + 33, Tint(255, 250, 244, a), 1.5f);
        } else {
            const float tw = DrawVesselName(hero_, k, on ? bold_ : body_, 20, x + 60, y + 24, nc, kVesselW - 66, 0);
            if (on && yy_ && Hit(mouse_, x + 56, y, kVesselW - 56, 40)) Rect(x + 60, y + 36, x + 60 + tw, y + 37, Alpha(C_GOLD, .6f * a));   // click: 改名
        }
        const int* e = equip_[hero_][k];
        float px = x + 60;
        const float py = y + 51, fa = (on ? 1.f : .75f) * a;
        for (int s = 0; s < 6; ++s) {
            const Rgb c = kColorRgb[kAny];
            if (e[s] >= 0) Rect(px, py - 5, px + 10, py + 5, Col(c, fa));
            else Outline(px, py - 5, 10, 10, Col(c, .5f * fa), 1.2f);
            px += 13;
        }
        Diamond(px + 10, py, 6, Col(kCoreGold, (e[kCore] >= 0 ? 1.f : .22f) * fa));
    }
}

// a socket: the frame, what it holds (or what would go in: violet, pulsing), its colour along the bottom
void RelicUI::DrawSlot(int s, const SlotView& v, float a) {   // the frame of what it holds (the game's rarity frames)
    float x, y, w, h;
    SlotRect(s, &x, &y, &w, &h);
    for (const Fx& f : fx_) if (f.kind == 1 && f.socket == s && f.t >= 0 && f.t < .3f) {   // just landed: settles in
        const float sc = 1 + .08f * (1 - Ease(f.t / .3f));
        x -= w * (sc - 1) * .5f; y -= h * (sc - 1) * .5f; w *= sc; h *= sc;
    }
    const bool core = s == kCore;
    const int eq = ViewAt(v, s);
    const bool preview = v.at == s || (v.at >= 0 && s == v.from && v.back >= 0);
    const bool vacated = eq < 0 && EquippedAt(s) >= 0;
    const bool chosen = s == (PlanTab() ? -1 : socket_), hovered = s == hoverSocket_ && dragIdx_ < 0;
    const bool fits = dragIdx_ >= 0 && s != dragFrom_ && FitsAt(s, R(dragIdx_));
    const float k = w / 245, pulse = .7f + .25f * std::sin(time_ * 3.2f);
    const bool arriving = eq >= 0 && eq == EquippedAt(s) && Flying(s);
    if (eq >= 0 && !arriving) {
        const Relic& r = R(eq);
        const float ia = preview ? a * (.78f + .22f * std::sin(time_ * 4)) : a;
        if (r.IsCore()) Img("YY_RARITY_00", x, y - 78 * k, 392 * k, 356 * k, Col(Mix({255, 255, 255}, kCoreGold, .7f), .95f * a));
        else RarityFrame(r.grade, x, y, w, .95f * a, time_);
        DrawRelicIcon(r, x + w * .5f, y + h * .5f, w * .96f, ia);
        if (!r.IsBlank()) GradeTab(bold_, r.grade, x + 2, y + 2, ia, 20);
        if (r.bad) BadMark(x, y, w, h, ia);
    } else {   // an empty socket: a dark well, its rule, a diamond
        Rect(x, y, x + w, y + h, Tint(8, 8, 16, (vacated ? .5f : .72f) * a));
        Bezel(x, y, w, h, core ? Col(kCoreGold, .35f * a) : Tint(255, 255, 255, .22f * a));
        Diamond(x + w * .5f, y + h * .5f, core ? 9.f : 7.f, core ? Col(kCoreGold, .45f * a) : Tint(214, 208, 194, .3f * a));
    }
    const bool keyed = keysLead_ && hovered, target = !PlanTab() && s == TargetSocket();   // the keys' cursor (DrawSockets), where it would go
    if (preview) LitFrame(x - 2, y - 2, w + 4, h + 4, Col(kViolet, pulse * a));   // a drag
    else if (keyed) {}
    else if (chosen || target) Bezel(x - 2, y - 2, w + 4, h + 4, core ? Col(kCoreGold, pulse * a) : Tint(255, 255, 255, pulse * a));
    else if (fits) Bezel(x - 2, y - 2, w + 4, h + 4, Tint(255, 255, 255, (.35f + .25f * std::sin(time_ * 4)) * a));
    else if (dragIdx_ >= 0 && s != dragFrom_ && s == (debugDropAt_ > -2 ? debugDropAt_ : SocketAt(mouse_))) Bezel(x - 2, y - 2, w + 4, h + 4, Alpha(C_COST, .9f * a));
    else if (hovered) Bezel(x - 2, y - 2, w + 4, h + 4, Tint(255, 255, 255, .5f * a));
}

void RelicUI::DrawSockets(float a) {
    const SlotView v = Preview();
    // 核心遗物 on the left, the engine it runs under it
    const float ccx = kCoreSX + kCoreSW * .5f;
    TextMid(bold_, 22, ccx, kCoreSY - 22, Col(kCoreGold, a), "核心遗物", .5f);
    const int ce = ViewAt(v, kCore);
    if (ce >= 0) TextMid(bold_, 22, ccx, kCoreSY + kCoreSH + 24, Col(kCoreGold, a), EngineName(R(ce).core), .5f);
    Line(300, kSlotRowY[0], 300, kSlotRowY[1] + kSlotH, Tint(150, 140, 210, .22f * a), 1.5f);
    for (int row = 0; row < 2; ++row) {
        const float cy = kSlotRowY[row] + kSlotH * .5f;
        Line(kSlotX0 + kSlotW * .5f, cy, kSlotX0 + 2 * kSlotStep + kSlotW * .5f, cy, Tint(150, 140, 210, .2f * a), 1.5f);
    }
    for (int s = 0; s < kSlots; ++s) DrawSlot(s, v, a);
    if (keysLead_ && hoverSocket_ >= 0 && hoverSocket_ < kSlots && dragIdx_ < 0 && !PlanTab()) {   // the keys' socket
        float x, y, w, h;
        SlotRect(hoverSocket_, &x, &y, &w, &h);
        FocusFrame(x, y, w, h, time_, a);
    }
}

// 遗物带来的效果: what the relics add up to, by kind in a gutter on the left; the hovered / dragged relic shows the change
void RelicUI::DrawTotals(float a) {
    const SlotView v = Preview();
    const bool cmp = v.Changes();
    const Totals now = TotalsOf(nullptr), then = cmp ? TotalsOf(&v) : now;
    const int core0 = Counted(kCore), core1 = cmp ? ViewAt(v, kCore) : core0;
    Text(bold_, 24, kLeftX + 6, kSumY, Alpha(C_TEXT, a), PlanTab() ? "方案带来的效果" : "遗物带来的效果");
    if (cmp) Text(body_, 21, kLeftR, kSumY + 4, Alpha(C_BOOST, a), v.off ? "卸下后" : "装备后", 1);
    Rule(kLeftX, kSumY + 40, kLeftW, a);
    // fmt 0 % 1 points 2 text 3 text + value; cat 0 攻击力 1 减伤率 2 能力值 3 其他 4 特色 5 核心遗物;
    // state 1 gained 2 lost 3 higher 4 lower 5 a new cost
    struct It { std::string label, value; float v0, v1; int fmt, cat, state; bool neg = false; int e = -1, grade = 0;   // neg: a reduction (技艺冷却 -10%); e: its line
                int n = 0; bool waste = false; };   // a 特色: copies worn; waste: the one being put on adds nothing
    std::vector<It> items;
    // 核心遗物: 固有效果 (+ its cost), then its 调律 (the same 调律 on both sides compares its value);
    // another engine: its whole group is new, the old 固有效果 struck out
    const Relic* r0 = core0 >= 0 ? &R(core0) : nullptr;
    const Relic* r1 = core1 >= 0 ? &R(core1) : nullptr;
    const bool same = r0 && r1 && r0->core == r1->core;
    if (r1) items.push_back({kEngines[r1->core].boon, "", 0, 0, 2, 5, same || !cmp ? 0 : 1});
    if (r1 && kEngines[r1->core].boon2) items.push_back({kEngines[r1->core].boon2, "", 0, 0, 2, 5, same || !cmp ? 0 : 1});
    if (r1 && kEngines[r1->core].boon3) items.push_back({kEngines[r1->core].boon3, "", 0, 0, 2, 5, same || !cmp ? 0 : 1});
    if (r1 && kEngines[r1->core].bane) items.push_back({kEngines[r1->core].bane, "", 0, 0, 2, 5, same || !cmp ? 0 : 5});
    if (r0 && !same && cmp && r0 != r1) items.push_back({kEngines[r0->core].boon, "", 0, 0, 2, 5, 2});
    if (r0 && !same && cmp && r0 != r1 && kEngines[r0->core].boon2) items.push_back({kEngines[r0->core].boon2, "", 0, 0, 2, 5, 2});
    if (r0 && !same && cmp && r0 != r1 && kEngines[r0->core].boon3) items.push_back({kEngines[r0->core].boon3, "", 0, 0, 2, 5, 2});
    auto has = [](const Relic* r, int e) { return r && (r->val[0] == e || r->val[1] == e || r->val[2] == e); };
    if (r1) for (int e : r1->val) {
        if (e < 0) continue;
        const float x1 = ValueAt(e, r1->grade), x0 = has(r0, e) ? ValueAt(e, r0->grade) : 0;
        const int st = !cmp ? 0 : !has(r0, e) ? 1 : Trend(e, x0, x1);
        items.push_back({kEffects[e].text, ValueText(e, r1->grade), x0, x1, 3, 5, st});
        items.back().e = e; items.back().grade = r1->grade;
    }
    if (r0 && cmp && r0 != r1) for (int e : r0->val)
        if (e >= 0 && !has(r1, e)) items.push_back({kEffects[e].text, ValueText(e, r0->grade), 0, 0, 3, 5, 2});
    // numbers
    auto num = [&](const std::string& l, float x0, float x1, bool pts, int cat) {
        if (std::fabs(x0) > .01f || std::fabs(x1) > .01f) items.push_back({l, "", x0, x1, pts ? 1 : 0, cat, 0});
    };
    auto tagsOf = [](const std::vector<Sum>& x, const std::vector<Sum>& y) {   // rows keep their place while comparing
        std::vector<const char*> t;
        for (auto* q : {&x, &y})
            for (auto& s : *q) if (std::find_if(t.begin(), t.end(), [&](const char* p) { return !strcmp(p, s.tag); }) == t.end()) t.push_back(s.tag);
        return t;
    };
    for (const char* t : tagsOf(now.atk, then.atk)) num(t, now.Get(now.atk, t), then.Get(then.atk, t), false, 0);
    for (const char* t : tagsOf(now.cond, then.cond)) num(t, now.Get(now.cond, t), then.Get(then.cond, t), false, 0);
    num("减伤率", (1 - now.drAll) * 100, (1 - then.drAll) * 100, false, 1);
    num("物理减伤率", (1 - now.drPhys) * 100, (1 - then.drPhys) * 100, false, 1);
    num("属性减伤率", (1 - now.drElem) * 100, (1 - then.drElem) * 100, false, 1);
    num("血量上限", now.hp, then.hp, false, 2);
    num("专注值上限", (now.fp - 1) * 100, (then.fp - 1) * 100, false, 2);
    num("精力上限", (now.st - 1) * 100, (then.st - 1) * 100, false, 2);
    num("圣杯瓶恢复量", (now.flask - 1) * 100, (then.flask - 1) * 100, false, 2);
    for (const char* t : tagsOf(now.stats, then.stats)) num(t, now.Get(now.stats, t), then.Get(then.stats, t), true, 2);
    for (const char* t : tagsOf(now.other, then.other)) {
        num(t, now.Get(now.other, t), then.Get(then.other, t), !strcmp(t, "抵抗力"), 3);
        for (int e = 0; e < eCount; ++e)
            if (kEffects[e].kind == Kind::Other && kEffects[e].fmt && !strcmp(kEffects[e].tag, t) && kEffects[e].fmt[0] == '-' && !items.empty() && items.back().label == t) items.back().neg = true;
    }
    // numeric lines without a number: by name in their kind
    auto line = [&](int e, int cat, int st) { items.push_back({kEffects[e].text, "", 0, 0, 2, cat, st}); items.back().e = e; };
    for (int e : now.lines) line(e, int(GroupOf(kEffects[e].kind)), std::find(then.lines.begin(), then.lines.end(), e) == then.lines.end() ? 2 : 0);
    for (int e : then.lines) if (std::find(now.lines.begin(), now.lines.end(), e) == now.lines.end()) line(e, int(GroupOf(kEffects[e].kind)), 1);
    // 特色: each line once wherever it sits, with the number of the copy that counts (the best 品阶); more copies
    // don't stack (×N 不叠加)
    auto feat = [&](const Totals::Feat* f0, const Totals::Feat* f1) {
        const Totals::Feat& f = f1 ? *f1 : *f0;
        const float x0 = f0 ? ValueAt(f.e, f0->grade) : 0, x1 = f1 ? ValueAt(f.e, f1->grade) : 0;
        const int st = !cmp ? 0 : !f0 ? 1 : !f1 ? 2 : Trend(f.e, x0, x1);
        items.push_back({kEffects[f.e].text, ValueText(f.e, f.grade), x0, x1, 3, 4, st});
        It& it = items.back();
        it.e = f.e; it.grade = f.grade; it.n = f.n;
        it.waste = cmp && f0 && f1 && f1->n > f0->n && st == 0 && FeatStack(f.e) < 5;   // another copy still adds 减伤 (5 低血两项合一, 6 血量偏低时，提升减伤率)
    };
    for (auto& f : now.feats) feat(&f, then.FeatOf(f.e));
    for (auto& f : then.feats) if (!now.FeatOf(f.e)) feat(nullptr, &f);
    std::stable_sort(items.begin(), items.end(), [](const It& x, const It& y) {
        static const int kOrder[6] = {1, 2, 3, 4, 5, 0};   // 核心遗物 攻击力 减伤率 能力值 其他 特色
        return kOrder[x.cat] < kOrder[y.cat];
    });
    // numbers: tiles on a four-column grid (label left, number right; a long label takes two or four columns); texts:
    // plain lines, two to a row on the same grid (one when long, wrapped when longer), a 调律's number right after its
    // words. The kinds sit in a quiet gutter (only the diamond in colour). Taller than the room: it scrolls.
    static const char* const kCat[6] = {"攻击力", "减伤率", "能力值", "其他", "特色", "核心遗物"};
    static const Rgb kCatRgb[6] = {kGroupRgb[0], kGroupRgb[1], kGroupRgb[2], kGroupRgb[3], kGroupRgb[4], kCoreGold};
    const float gx = kLeftX + 118, right = kLeftR, gap = 10, top = kSumY + 46, bottom = sumBottom_, y0 = kSumY + 54;
    const float w2 = (right - gx - gap) / 2, w4 = (w2 - gap) / 2;
    const float tileH = 28, numRow = 34, textRow = 29, catGap = 14;
    sumScroll_ = std::clamp(sumScroll_, 0.f, sumMax_);
    sumShown_ = debugFreeze_ ? sumScroll_ : sumShown_ + (sumScroll_ - sumShown_) * std::min(1.f, dt_ * 16);
    if (std::fabs(sumShown_ - sumScroll_) < .5f) sumShown_ = sumScroll_;
    const float oy = -sumShown_;
    const ImVec2 mm{mouse_.x, mouse_.y + sumLift_};
    const bool look = dragIdx_ < 0 && Hit(mm, kLeftX, top, kLeftW, bottom - top);
    // what is cut at an edge fades into it
    auto edge = [&](float cy) {
        float k = 1;
        if (sumShown_ > 1) k *= Clamp01((cy - top) / 34.f);
        if (sumMax_ - sumShown_ > 1) k *= Clamp01((bottom - cy) / 34.f);
        return k;
    };
    auto gradeOf = [&](int e) {
        for (int s = 0; s < 6; ++s) {
            const int i = cmp ? ViewAt(v, s) : Counted(s);
            if (i >= 0 && R(i).Has(e)) return int(R(i).grade);
        }
        for (int s = 0; s < 6; ++s) if (const int i = Counted(s); i >= 0 && R(i).Has(e)) return int(R(i).grade);
        return 0;
    };
    g.dl->PushClipRect(g.P(kLeftX - 8, top), g.P(kLeftR + 8, bottom), true);
    float y = y0, rowH = 0;
    int col = 0, cat = -1, rowNum = -1, k = 0;
    auto newRow = [&]() { if (col) { y += rowH; col = 0; rowH = 0; } };
    for (auto& it : items) {
        const int idx = k++;
        const bool isNum = it.fmt < 2;
        // what 装备后 / 卸下后 would change: 1 more / gained, -1 less / lost
        const int chg = isNum ? (cmp && std::fabs(it.v1 - it.v0) > .01f ? (it.v1 > it.v0 ? 1 : -1) : 0)
                              : it.state == 1 || it.state == 3 ? 1 : it.state == 2 || it.state == 4 ? -1 : 0;
        std::string val;
        std::vector<std::string> lines;
        int cells;
        char copies[24] = "";
        if (it.n > 1) sprintf_s(copies, FeatStack(it.e) == 5 ? "×%d 仅减伤相乘" : FeatStack(it.e) == 6 ? "×%d 相乘" : "×%d 不叠加", it.n);   // 低血那条的减伤每件相乘
        const float vw = (it.value.empty() ? 0 : TextW(bold_, 21, it.value.c_str()) + 34) + (*copies ? TextW(body_, 20, copies) + 14 : 0);
        if (isNum) {
            val = std::fabs(it.v1) < .01f ? "-" : it.fmt == 1 ? (it.v1 >= 0 ? "+" : "") + std::to_string(int(std::round(it.v1))) : Pct(it.v1);
            if (it.neg && val.size() > 1 && val[0] == '+') val[0] = '-';
            const float need = 10 + TextW(body_, 21, it.label.c_str()) + 12 + TextW(bold_, 21, val.c_str()) + (chg ? 26 : 10);
            cells = need <= w4 ? 1 : need <= w2 ? 2 : 4;
        } else {
            const bool wide = 12 + TextW(body_, 21, it.label.c_str()) + vw > w2;
            cells = wide ? 4 : 2;
            lines = wide ? Wrap(body_, 21, it.label.c_str(), right - gx - 10 - vw) : std::vector<std::string>{it.label};
            if (lines.empty()) lines.push_back(it.label);
        }
        const float h = isNum ? tileH : textRow * float(lines.size());
        if (it.cat != cat) {
            newRow();
            if (cat >= 0) y += catGap;
            cat = it.cat;
            const float gy = y + (isNum ? tileH : textRow) * .5f + oy;
            if (const float e = edge(gy); e > 0) {
                static constexpr int kCatGlyph[6] = {GSword, GShield, GBody, GItems, -1, -1};   // the game's buff icons, their own colours
                if (kCatGlyph[cat] >= 0) Glyph(kCatGlyph[cat], kLeftX + 13, gy, 40, Tint(255, 255, 255, e * a));
                else Diamond(kLeftX + 13, gy, 5, Col(kCatRgb[cat], e * a));
                TextMid(bold_, 21, kLeftX + 36, gy, Alpha(C_TEXT, .9f * e * a), kCat[cat]);
            }
        }
        if (col && (col + cells > 4 || rowNum != int(isNum))) newRow();
        rowNum = int(isNum);
        const float x = gx + col * (w4 + gap), w = cells * w4 + (cells - 1) * gap, yy = y + oy;
        col += cells;
        rowH = std::max(rowH, isNum ? numRow : h);
        const bool hov = look && Hit(mm, x, yy, w, h);
        if (hov) {
            if (isNum) { tipSum_ = idx; sumTip_ = {it.label, val}; tipAt_ = {x, yy - sumLift_, w, h}; }
            else if (it.e > 0 && it.e < eCount && kEffects[it.e].kind != Kind::Tune) { tipLine_ = it.e; tipGrade_ = it.grade ? it.grade : gradeOf(it.e); tipAt_ = {x, yy - sumLift_, w, h}; }
        }
        if (yy + h > top && yy < bottom) {
            const float ea = edge(yy + h * .5f) * a;
            if (isNum) {
                const float r = x + w, cy = yy + tileH * .5f;
                Rect(x, yy, r, yy + tileH, chg > 0 ? Alpha(C_BOOST, .13f * ea) : chg < 0 ? Alpha(C_COST, .13f * ea) : Tint(150, 140, 210, (hov ? .16f : .07f) * ea));
                if (hov) Bezel(x, yy, w, tileH, Tint(255, 255, 255, .28f * ea));
                const ImU32 vc = chg > 0 ? Alpha(C_BOOST, ea) : chg < 0 ? Alpha(C_COST, ea) : Alpha(C_TEXT, ea);
                const float vr = r - (chg ? 26 : 10);
                TextMid(body_, 21, x + 10, cy, Alpha(C_TEXT, (hov ? 1.f : .84f) * ea), it.label.c_str());
                TextMid(bold_, 21, vr, cy, vc, val.c_str(), 1);
                if (chg) TextMid(body_, 20, r - 8, cy, vc, chg > 0 ? "↑" : "↓", 1);
            } else {
                const float tx = x + 10;
                const bool bane = it.state == 5 || (it.cat == 5 && it.fmt == 2 && r1 && kEngines[r1->core].bane && it.label == kEngines[r1->core].bane)
                                  || (it.e > 0 && kEffects[size_t(it.e)].bane);
                if (hov && it.e > 0) Rect(x, yy + 1, x + w, yy + h - 1, Tint(150, 140, 210, .1f * ea));
                const ImU32 lc = it.state == 2 ? Alpha(C_DIM, .75f * ea) : bane ? Col(kBaneRgb, ea) : it.state == 1 ? Alpha(C_BOOST, ea) : Alpha(C_TEXT, (hov && it.e > 0 ? 1.f : .86f) * ea);
                float end = tx, cy = yy;
                for (size_t i = 0; i < lines.size(); ++i) {
                    cy = yy + textRow * (float(i) + .5f);
                    TextMid(body_, 21, tx, cy, lc, lines[i].c_str());
                    end = tx + TextW(body_, 21, lines[i].c_str());
                    if (it.state == 2) Line(tx, cy + 1, end, cy + 1, Alpha(C_COST, .7f * ea), 1.5f);
                }
                if (!it.value.empty()) {
                    const ImU32 vc = it.state == 2 ? Alpha(C_DIM, .75f * ea) : it.state == 1 || it.state == 3 ? Alpha(C_BOOST, ea) : it.state == 4 ? Alpha(C_COST, ea)
                                   : it.cat == 4 ? Alpha(C_TEXT, ea) : Col(kCoreGold, ea);
                    TextMid(bold_, 21, end + 10, cy, vc, it.value.c_str());
                    const float e2 = end + 10 + TextW(bold_, 21, it.value.c_str());
                    if (it.state == 3 || it.state == 4) TextMid(body_, 20, e2 + 6, cy, vc, it.state == 3 ? "↑" : "↓");
                    if (it.state == 2) Line(end, cy + 1, e2, cy + 1, Alpha(C_COST, .7f * ea), 1.5f);
                    end = e2 + (it.state == 3 || it.state == 4 ? 20 : 0);
                }
                if (*copies) TextMid(body_, 20, end + 14, cy, it.waste ? Alpha(C_COST, ea) : Alpha(C_DIM, (it.state == 2 ? .6f : .9f) * ea), copies);
            }
        }
        if (col >= 4) newRow();
    }
    newRow();
    g.dl->PopClipRect();
    sumMax_ = std::max(0.f, y + 6 - bottom);
    if (sumMax_ > 0) {   // where in the list
        const float bx = kLeftR + 12, bh = bottom - top, all = bh + sumMax_;
        Rect(bx, top, bx + 3, bottom, Tint(60, 56, 80, .7f * a));
        Rect(bx, top + bh * sumShown_ / all, bx + 3, top + bh * (sumShown_ + bh) / all, Alpha(C_GOLD, .85f * a));
    }
    if (items.empty()) TextMid(body_, 21, kLeftX + 6, kSumY + 72, Alpha(C_DIM, a), PlanTab() ? "未设置遗物" : "没有装备遗物");
}
// what a total covers ("" = its name says it)
static const char* SumMeaning(const std::string& t) {
    static const std::pair<const char*, const char*> kMean[] = {
        {"物理攻击力", "武器、战技、魔法与祷告的物理伤害"},
        {"属性攻击力", "魔力、火、雷、圣属性伤害"},
        {"魔法与祷告", "魔法、祷告造成的伤害"},
        {"异常状态累积", "中毒、腐败、出血、咒死、冻伤、睡眠、发狂的累积量"},
        {"减伤率", "受到的所有伤害减少"},
        {"物理减伤率", "受到的物理伤害减少"},
        {"属性减伤率", "受到的魔力、火、雷、圣属性伤害减少"},
        {"抵抗力", "中毒、腐败、出血、咒死、冻伤、睡眠、发狂的抵抗力各自提升"},
        {"专注值消耗", "战技、魔法、祷告与道具消耗的专注值减少"},
        {"技艺冷却", "技艺的冷却时间缩短"},
        {"强韧度", "受到的削韧减少，更不容易被打断"},
        {"有效时间", "魔法、祷告效果的持续时间延长"},
        {"瓦解防御", "攻击防御中的敌人时，削减更多精力"},
        {"防御强度", "防御时被削减的精力减少"},
        {"绝招量表", "绝招量表累积得更快"},
        {"黑夜雨", "被黑夜雨淋到时受到的伤害减少"},
    };
    for (auto& m : kMean) if (t == m.first) return m.second;
    return "";
}
// the hovered total: its name and number, what it covers (a 〈武器大类〉: its weapons), the equipped lines that make it
float RelicUI::SumCard(float x, float y, float w, float a, bool draw) {
    const SumTip& t = sumTip_;
    float yy = y;
    const float vw = TextW(bold_, 24, t.value.c_str());
    for (const auto& s : Wrap(bold_, 24, t.label.c_str(), w - vw - 20)) { if (draw) Text(bold_, 24, x, yy, Alpha(C_TEXT, a), s.c_str()); yy += 34; }
    if (draw) Text(bold_, 24, x + w, y, Alpha(C_TEXT, a), t.value.c_str(), 1);
    yy += 6;
    const char* members = nullptr;
    for (unsigned i = 0; i < relic_cat_ui::kClasses; ++i) if (t.label == relic_cat_ui::kClass[i].label) members = relic_cat_ui::kClass[i].members;
    if (members) {
        const float lw = TextW(body_, 20, "武器") + 18;
        if (draw) Text(body_, 20, x, yy, Alpha(C_DIM, a), "武器");
        for (const auto& s : Wrap(body_, 20, members, w - lw)) { if (draw) Text(body_, 20, x + lw, yy, Alpha(C_TEXT, .92f * a), s.c_str()); yy += 31; }
    } else if (const char* m = SumMeaning(t.label); *m) {
        for (const auto& s : Wrap(body_, 20, m, w)) { if (draw) Text(body_, 20, x, yy, Alpha(C_TEXT, .92f * a), s.c_str()); yy += 31; }
    }
    // the equipped lines behind it
    std::vector<std::pair<int, int>> src;
    for (int s = 0; s < 6; ++s) {
        const int i = Counted(s);
        if (i < 0 || R(i).IsCore()) continue;
        for (int e : R(i).val) {
            if (e <= 0 || e >= eCount) continue;
            const Effect& f = kEffects[e];
            if (f.kind == Kind::Func || f.kind == Kind::Tune || !f.fmt) continue;
            if (t.label == f.tag || (f.kind == Kind::Stat && f.tag2 && t.label == f.tag2)) src.push_back({e, R(i).grade});
        }
    }
    if (!src.empty()) {
        yy += 12;
        if (draw) Rect(x, yy, x + w, yy + 1, Tint(200, 190, 235, .14f * a));
        yy += 16;
        for (auto [e, gr] : src) {
            const std::string v = ValueText(e, gr);
            const float nw = TextW(bold_, 20, v.c_str()), gw = TextW(bold_, 20, kGradeName[gr]);
            const auto ls = Wrap(body_, 20, kEffects[e].text, w - 22 - nw - gw - 28);
            if (draw) {
                const float cy = yy + 11;
                Diamond(x + 6, cy, 3.5f, Col(kGroupRgb[int(GroupOf(kEffects[e].kind))], .9f * a));
                TextMid(bold_, 20, x + w - nw - 12, cy, Col(GradeRgb(gr), .9f * a), kGradeName[gr], 1);
                TextMid(bold_, 20, x + w, cy, Alpha(C_TEXT, a), v.c_str(), 1);
            }
            for (const auto& s : ls) { if (draw) Text(body_, 20, x + 22, yy, LineCol(e, Alpha(C_TEXT, .86f * a), .86f * a), s.c_str()); yy += 31; }
        }
        // 重复装备, as the 词条 card says it
        const auto* L = kEffects[src[0].first].line >= 0 ? &relic_cat_ui::kLine[kEffects[src[0].first].line] : nullptr;
        if (L && L->stack) {
            yy += 6;
            if (draw) {
                Text(body_, 20, x, yy, Alpha(C_DIM, a), "重复装备");
                Text(body_, 20, x + TextW(body_, 20, "重复装备") + 18, yy, Alpha(C_TEXT, .92f * a), StackWord(L->stack, kEffects[src[0].first].fmt));
            }
            yy += 31;
        }
    }
    return yy - y;
}

// the actions with their glyphs and keys (in 卖出: what the chosen ones fetch), right-aligned from the list's edge
int RelicUI::ToolActs(Act* o, float* x, float* w) const {
    const bool pad = padHints_;
    int n = 0;
    if (sellMode_ && favPick_) {   //  卖出's 喜爱 side
        int chosen = 0;
        for (char c : chosen_) chosen += c;
        if (Boxing())
            for (int k = 0; k < int(shown_.size()); ++k) if (InBox(k) && Pickable(shown_[k])) chosen += boxSet_ - chosen_[shown_[k]];
        o[n++] = {-1, "取消", pad ? PadKey("B") : "Q", false, C_GOLD};
        o[n++] = {-1, "全选", pad ? PadKey("Y") : "R", false, C_GOLD};
        o[n++] = {-1, "取消喜爱", pad ? PadKey("Start") : KeyName(binds_[BindFilter]), false, chosen ? C_GOLD : C_DIM};
        o[n++] = {-1, "喜爱", pad ? PadKey("X") : KeyName(binds_[BindSell]), false, chosen ? C_GOLD : C_DIM};
    } else if (sellMode_) {
        int chosen = 0, paid = 0;   // 自制 ones sell for nothing
        for (int i = 0; i < int(relics_.size()); ++i) { chosen += chosen_[i]; paid += chosen_[i] && !relics_[i].made; }
        if (Boxing())
            for (int k = 0; k < int(shown_.size()); ++k)
                if (InBox(k) && Pickable(shown_[k])) { chosen += boxSet_ - chosen_[shown_[k]]; if (!relics_[shown_[k]].made) paid += boxSet_ - chosen_[shown_[k]]; }
        goLabel_ = "卖出　" + Num(paid * SellPrice()) + " 暗痕";
        o[n++] = {kTickGlyph, "每种留一件", pad ? PadKey("Start") : KeyName(binds_[BindFilter]), keepOne_, C_GOLD};
        o[n++] = {-1, "取消", pad ? PadKey("B") : "Q", false, C_GOLD};
        o[n++] = {-1, "全选", pad ? PadKey("Y") : "R", false, C_GOLD};
        o[n++] = {GSell, goLabel_.c_str(), pad ? PadKey("X") : KeyName(binds_[BindSell]), false, chosen ? C_COST : C_DIM};
    } else if (CoreMode()) {
        o[n++] = {kPickGlyph, "多选", pad ? PadKey("Y") : KeyName(binds_[BindSell]), false, C_GOLD};   //  卖出 → 多选 (卖出｜喜爱 inside)
    } else {   // the keys InputToolbar takes: the pad's Start / X / Y / L3, the keyboard's as set in 设置
        o[n++] = {GFilter, "筛选", pad ? PadKey("Start") : KeyName(binds_[BindFilter]), filter_.Any(), C_GOLD};
        o[n++] = {GSort, kSortName[sort_], pad ? PadKey("X") : KeyName(binds_[BindSort]), false, C_GOLD};
        o[n++] = {kPickGlyph, "多选", pad ? PadKey("Y") : KeyName(binds_[BindSell]), false, C_GOLD};   //  卖出 → 多选 (卖出｜喜爱 inside)
        o[n++] = {-1, "导出", nullptr, false, C_GOLD};   //  (relic_export.inc)
        if (BadSellable()) o[n++] = {-1, "清理非常规", pad ? PadKey("L3") : nullptr, false, C_COST};   // v40: every 非常规 that can be sold, to the 卖出 check
    }
    // the gaps give way when the actions would run into the title (long pad names: OPTIONS)
    float total = 0;
    for (int i = 0; i < n; ++i) { w[i] = ActionW(bold_, o[i].label, o[i].key, HasGlyph(o[i].glyph)); total += w[i]; }
    const float room = kListR - ToolLeft() - 16;
    for (int i = 0; i < n && total > room; ++i) {   //  still past the title with no gaps (English, OPTIONS): 每种留一件 goes without its key
        if (o[i].glyph != kTickGlyph || !o[i].key) continue;
        total -= w[i]; o[i].key = nullptr; w[i] = ActionW(bold_, o[i].label, nullptr, true); total += w[i];
    }
    for (int i = 0; i < n - 1 && total > room; ++i) {   //  still (卖出｜喜爱 in English): the keys go from the left, the last keeps its
        if (!o[i].key) continue;
        total -= w[i]; o[i].key = nullptr; w[i] = ActionW(bold_, o[i].label, nullptr, HasGlyph(o[i].glyph)); total += w[i];
    }
    const float gap = n > 1 ? std::clamp((room - total) / (n - 1), 0.f, 12.f) : 12.f;
    float r = kListR;
    for (int i = n - 1; i >= 0; --i) { x[i] = r - w[i]; r = x[i] - gap; }
    return n;
}
float RelicUI::ToolLeft() const {   // as DrawToolbar writes them
    if (sellMode_) {
        int n = 0;
        for (char c : chosen_) n += c;
        if (Boxing())
            for (int k = 0; k < int(shown_.size()); ++k) if (InBox(k) && Pickable(shown_[k])) n += boxSet_ - chosen_[shown_[k]];
        char b[48]; sprintf_s(b, "已选择 %d", n);
        float endX = 0;
        PickTitle(nullptr, &endX);
        return endX + 16 + TextW(body_, 21, b);
    }
    if (CoreMode()) return kListX + TextW(bold_, 24, "核心遗物");
    int total = 0;
    for (auto& r : relics_) total += r.IsCore() ? 0 : 1;
    const bool narrowed = filter_.Any() || FitColor() >= 0;
    const std::string cnt = narrowed ? Num(int(shown_.size())) + "／" + Num(total) : Num(total);
    return kListX + TextW(bold_, 24, "遗物一览") + 14 + TextW(body_, 21, cnt.c_str());
}
void RelicUI::DrawToolbar(float a) {
    const float cy = kBarY + kBarH * .5f;
    if (sellMode_) DrawPickTitle(a);
    else {
        TextMid(bold_, 24, kListX, cy, Alpha(C_TEXT, a), "遗物一览");
        int total = 0;
        for (auto& r : relics_) total += r.IsCore() ? 0 : 1;   // 核心遗物 are never in the list (Passes); 强化 counted them
        const bool narrowed = filter_.Any() || FitColor() >= 0;
        const std::string cnt = narrowed ? Num(int(shown_.size())) + "／" + Num(total) : Num(total);
        TextMid(body_, 21, kListX + TextW(bold_, 24, "遗物一览") + 14, cy, Alpha(narrowed ? C_ABYSS : C_DIM, a), cnt.c_str());
    }
    DrawToolbarRest(a);
}
void RelicUI::DrawPickTitle(float a) {   // 卖出's title: 卖出｜喜爱 and how many are chosen
    const float cy = kBarY + kBarH * .5f;
    {
        int n = 0;
        for (int i = 0; i < int(relics_.size()); ++i) n += chosen_[i];
        if (Boxing())
            for (int k = 0; k < int(shown_.size()); ++k) if (InBox(k) && Pickable(shown_[k])) n += boxSet_ - chosen_[shown_[k]];
        //  卖出｜喜爱: the side on lit (卖出 red, 喜爱 gold), the other dim (a click / V / View switches)
        float favX = 0, endX = 0;
        PickTitle(&favX, &endX);
        const bool hovSell = favPick_ && Hit(mouse_, kListX - 8, kBtnY, favX - kListX - 8, kBtnH);
        const bool hovFav = !favPick_ && Hit(mouse_, favX - 8, kBtnY, endX - favX + 16, kBtnH);
        TextMid(bold_, 24, kListX, cy, Alpha(favPick_ ? (hovSell ? C_TEXT : C_DIM) : C_COST, a), "卖出");
        const float lx = favX - 12.5f;
        Rect(lx - .75f, cy - 11, lx + .75f, cy + 11, Alpha(C_DIM, .7f * a));
        TextMid(bold_, 24, favX, cy, Alpha(favPick_ ? C_GOLD : (hovFav ? C_TEXT : C_DIM), a), "喜爱");
        char b[48]; sprintf_s(b, "已选择 %d", n);
        TextMid(body_, 21, endX + 16, cy, Alpha(C_TEXT, a), b);
    }
}
void RelicUI::DrawToolbarRest(float a) {   // the actions and the chips under them
    Act acts[5]; float ax[5], aw[5];
    const int na = ToolActs(acts, ax, aw);
    for (int i = 0; i < na; ++i) Action(bold_, ax[i], kBtnY, kBtnH, acts[i].glyph, acts[i].label, acts[i].key, mouse_, a, acts[i].on, acts[i].col);
    const auto chips = Chips(filter_, FitColor(), body_);
    for (auto& c : chips) {
        const bool hov = Hit(mouse_, c.x, kChipY, c.w, kChipH), reset = c.id == 10;
        const float ccy = kChipY + kChipH * .5f;
        if (reset) { TextMid(body_, 20, c.x + c.w - 4, ccy, Alpha(hov ? C_TEXT : C_GOLD, a), c.label.c_str(), 1); continue; }
        const bool sock = c.id == 0;
        FogChip(c.x, kChipY, c.w, kChipH, false, hov, a);
        float tx = c.x + 12;
        if (sock) { Diamond(c.x + 16, ccy, 6, Col(kColorRgb[c.color], a)); tx = c.x + 30; }
        TextMid(body_, 20, tx, ccy, Alpha(C_TEXT, a), c.label.c_str());
        const float xx = c.x + c.w - 16;
        Line(xx - 4, ccy - 4, xx + 4, ccy + 4, Alpha(hov ? C_TEXT : C_DIM, a), 1.5f);
        Line(xx - 4, ccy + 4, xx + 4, ccy - 4, Alpha(hov ? C_TEXT : C_DIM, a), 1.5f);
    }
}

// a grid cell: the frame (swirled from II, tinted by 品阶), the icon, the 品阶 top left
void RelicUI::DrawCell(const Relic& r, float x, float y, float a) {   // the game's rarity frame of its 品阶
    if (r.IsCore()) Img("YY_RARITY_00", x, y - 78 * kCell / 245, 392 * kCell / 245, 356 * kCell / 245, Col(Mix({255, 255, 255}, kCoreGold, .7f), .95f * a));
    else RarityFrame(r.grade, x, y, kCell, .95f * a, time_);
    DrawRelicIcon(r, x + kCell * .5f, y + kCellH * .5f, kCell * .96f, a);
    if (!r.IsBlank()) GradeTab(bold_, r.grade, x + 2, y + 2, a);
}

void RelicUI::DrawGrid(float a) {
    const auto& v = shown_;
    const int n = int(v.size()), rows = (n + kCols - 1) / kCols;
    const bool keys = keysOnGrid_ || tab_ != 0;
    const float breath = .7f + .3f * std::sin(time_ * 2.2f);   // 已装备 breathes
    auto worn = [&](int k) { return k < n && tab_ <= 1 && !(sellMode_ && !Pickable(v[k])) ? SocketOf(v[k]) : -1; };
    for (int row = 0; row < kRowsVisible; ++row)   // 已装备's light first, under every cell (it shows in the gaps)
        for (int col = 0; col < kCols; ++col) {
            const int k = (scroll_ + row) * kCols + col;
            if (worn(k) >= 0 && v[k] != dragIdx_) Halo(kListX + col * kColStep, kGridY + row * kRowStep, kCell, kCellH, kWornGlow, 1.7f * breath * a, 18, 10);
        }
    for (int row = 0; row < kRowsVisible; ++row)
        for (int col = 0; col < kCols; ++col) {
            const int k = (scroll_ + row) * kCols + col;
            if (k >= n) break;
            const int i = v[k];
            const Relic& r = relics_[i];
            const float x = kListX + col * kColStep, y = kGridY + row * kRowStep;
            const bool locked = sellMode_ && !Pickable(i), lifted = i == dragIdx_;
            const float ka = a * (locked ? .55f : lifted ? .35f : 1.f);
            const int at = tab_ <= 1 ? SocketOf(i) : -1;   // 强化 too
            DrawCell(r, x, y, ka);
            if (at >= 0) WornFrame(x, y, kCell, kCellH, breath, ka);   // in this vessel: a lit frame (its socket after the cursor)
            else if (inUse_[i]) {   // in another vessel: the frame's corners only, an empty diamond
                Corners(x, y, kCell, kCellH, 10, Col(kWornEdge, .5f * ka), 2);
                Rhomb(x + kCell * .5f, y + kCellH - 2, 6, Tint(18, 14, 30, .95f * ka), Col(kWornEdge, .7f * ka), 1.4f);
            }
            if (r.bad) BadMark(x, y, kCell, kCellH, ka);
            if (r.recast && tab_ == 1) {   // 重铸: left of the 非常规 diamond
                const float gx = x + kCell - (r.bad ? 42 : 16), gy = y + 16;
                Disc(gx, gy, 12, Tint(14, 10, 22, .9f * ka));
                RecastGlyph(gx, gy, 7, Col(kCoreGold, ka), 1.7f);
            }
            if (r.fav) Star(x + 15, y + kCellH - 15, 8, Col(kCoreGold, ka));
            if (r.fresh) {   // new: a small light until it has been looked at
                const float p = .7f + .3f * std::sin(time_ * 3 + k), nx = x + kCell - 13, ny = y + kCellH - 13;
                Glow(nx, ny, 16, 16, kViolet, .7f * p * a);
                Disc(nx, ny, 4.5f, Col(Mix(kViolet, {255, 255, 255}, .5f), (.75f + .25f * p) * a));
            }
            if (r.IsCore()) {   // a 核心遗物: gold hairline + its engine's name
                Outline(x + 1, y + 1, kCell - 2, kCellH - 2, Col(kCoreGold, .5f * ka), 1.2f);
                Rect(x + 2, y + kCellH - 26, x + kCell - 2, y + kCellH - 2, Tint(8, 6, 4, .7f * ka));
                TextMid(bold_, 19, x + kCell * .5f, y + kCellH - 14, Col(kCoreGold, ka), EngineName(r.core), .5f);
            }
            if (sellMode_ && (Boxing() && InBox(k) && Pickable(i) ? boxSet_ : chosen_[i])) {
                if (favPick_) {   //  喜爱 side: no wash (the relic keeps its colour); a gold ring a little off the frame, a gold tick ringed dark
                    Outline(x - 4, y - 4, kCell + 8, kCellH + 8, Alpha(C_GOLD, a), 2);
                    Disc(x + kCell - 15, y + 15, 14.5f, Tint(14, 10, 22, .9f * a));
                    Disc(x + kCell - 15, y + 15, 12, Alpha(C_GOLD, a));
                    Check(x + kCell - 21, y + 15, 12, Tint(30, 22, 10, a));
                } else {
                    Rect(x, y, x + kCell, y + kCellH, Tint(120, 30, 20, .32f * a));
                    Outline(x - 1, y - 1, kCell + 2, kCellH + 2, Alpha(C_COST, a), 2);
                    Disc(x + kCell - 15, y + 15, 12, Alpha(C_COST, a));
                    Check(x + kCell - 21, y + 15, 12, Tint(255, 255, 255, a));
                }
            }
            const bool hov = (i == hover_ || i == debugHover_) && dragIdx_ < 0, sel = i == sel_ && keys;
            if (sel && !keysLead_) Bezel(x - 1, y - 1, kCell + 2, kCellH + 2, Tint(255, 255, 255, (.8f + .2f * std::sin(time_ * 3)) * a));   // the mouse's pick (强化)
            else if (hov) Bezel(x - 1, y - 1, kCell + 2, kCellH + 2, Tint(255, 255, 255, .45f * a));
        }
    const int k0 = scroll_ * kCols, k1 = std::min(n, (scroll_ + kRowsVisible) * kCols);
    if (keys && keysLead_ && dragIdx_ < 0)   // the keys' cursor over the cells (its light reaches the ones round it)
        for (int k = k0; k < k1; ++k)
            if (v[k] == sel_) FocusFrame(kListX + (k % kCols) * kColStep, kGridY + (k / kCols - scroll_) * kRowStep, kCell, kCellH, time_, a);
    for (int k = k0; k < k1; ++k)   // the sockets' numbers over that light
        if (const int at = tab_ <= 1 ? SocketOf(v[k]) : -1; at >= 0)
            WornBadge(bold_, kListX + (k % kCols) * kColStep, kGridY + (k / kCols - scroll_) * kRowStep, kCell, kCellH, at,
                      a * (sellMode_ && !Pickable(v[k]) ? .55f : v[k] == dragIdx_ ? .35f : 1.f));
    if (rows > kRowsVisible) {   // scroll bar (drag it)
        const float x = kListR + 14, y0 = kGridY, h = kRowsVisible * kRowStep - 10;
        Rect(x, y0, x + 4, y0 + h, Tint(60, 56, 80, .7f * a));
        const float th = std::max(28.f, h * kRowsVisible / rows), t0 = (h - th) * scroll_ / std::max(1, rows - kRowsVisible);
        Rect(x - 1, y0 + t0, x + 5, y0 + t0 + th, Alpha(dragBar_ ? C_TEXT : C_GOLD, .85f * a));
    }
    if (sellMode_ && boxOn_ && boxMoved_) {   // 框选 (clipped to the grid; it may reach rows scrolled away)
        const float top = kGridY - 10, bot = kGridY + kRowsVisible * kRowStep, my = mouse_.y + scroll_ * kRowStep;
        const float x0 = std::clamp(std::min(boxAt_.x, mouse_.x), kListX - 10, kListR + 10), x1 = std::clamp(std::max(boxAt_.x, mouse_.x), kListX - 10, kListR + 10);
        const float y0 = std::clamp(std::min(boxAt_.y, my) - scroll_ * kRowStep, top, bot), y1 = std::clamp(std::max(boxAt_.y, my) - scroll_ * kRowStep, top, bot);
        const Rgb bc = !boxSet_ ? kViolet : favPick_ ? Rgb{226, 196, 120} : Rgb{214, 128, 112};
        Rect(x0, y0, x1, y1, Col(bc, .1f * a));
        Outline(x0, y0, x1 - x0, y1 - y0, Col(bc, .85f * a), 1.5f);
    }
    if (v.empty()) TextMid(body_, 22, kListX + kListW * .5f, kGridY + 180, Alpha(C_DIM, a), "没有符合条件的遗物", .5f);
}

// a relic's lines as the detail box lists them: 核心遗物: 固有效果 (+ its cost) and the 调律; a relic: 特色, two numbers.
// rowH 0: px + 10; numW > 0: rows with a number end there (the rest still take w)
float RelicUI::DrawLines(const Relic& r, float x, float y, float w, float a, float px, float rowH, float numW) {
    if (rowH <= 0) rowH = px + 10;
    float yy = y;
    auto row = [&](int e, ImU32 dot, const char* text, ImU32 tc, const std::string& v, ImU32 vc) {
        const float rw = v.empty() || numW <= 0 ? w : numW;
        LineHit(e, r.grade, x, yy, rw, rowH);
        const float cy = yy + rowH * .5f;
        Diamond(x + 7, cy, 5, dot);
        const float vw = v.empty() ? 0 : TextW(bold_, px, v.c_str()) + 16;
        TextMid(body_, px, x + 22, cy, tc, Clip(body_, px, text, rw - 22 - vw).c_str());
        if (!v.empty()) TextMid(bold_, px, x + rw, cy, vc, v.c_str(), 1);
        yy += rowH;
    };
    const ImU32 gv = Col(Mix({236, 232, 222}, GradeRgb(r.grade), .5f), a);
    if (r.IsCore()) {
        const EngineDef& en = kEngines[r.core];
        row(-1, Col(kCoreGold, a), en.boon, Alpha(C_TEXT, a), "", 0);
        if (en.boon2) row(-1, Col(kCoreGold, a), en.boon2, Alpha(C_TEXT, a), "", 0);
        if (en.boon3) row(-1, Col(kCoreGold, a), en.boon3, Alpha(C_TEXT, a), "", 0);
        if (en.bane) row(-1, Col(kBaneRgb, a), en.bane, Col(kBaneRgb, a), "", 0);
        for (int e : r.val) if (e >= 0) row(e, Col(kCoreGold, .8f * a), kEffects[e].text, Alpha(C_TEXT, a), ValueText(e, r.grade), gv);
        return yy - y;
    }
    if (!r.made || r.func > 0) row(r.func, Col(kGroupRgb[4], a), kEffects[r.func].text, LineCol(r.func, Alpha(C_TEXT, a), a), ValueText(r.func, r.grade), gv);   // 自制: the 特色 may be empty
    for (int e : r.val) if (e >= 0) row(e, Col(kGroupRgb[int(GroupOf(kEffects[e].kind))], .9f * a), kEffects[e].text, Alpha(C_TEXT, a), ValueText(e, r.grade), gv);
    return yy - y;
}

void RelicUI::DrawDetail(float a) {
    const int show = DetailIdx();
    const float x = kListX, y = kDetY, w = kListW, h = kDetH;
    Panel(x, y, w, h, a, .96f);
    if (show < 0 || show >= int(relics_.size())) { TextMid(body_, 22, x + w * .5f, y + h * .5f, Alpha(C_DIM, a), "选择遗物", .5f); return; }
    const Relic& r = relics_[show];
    DrawRelicIcon(r, x + 74, y + 62, 76, a);
    Text(bold_, 26, x + 128, y + 22, Alpha(C_TEXT, a), RelicName(r).c_str());
    std::string sub = r.IsCore() ? std::string("核心遗物　") + kEngines[r.core].name : std::string("遗物　") + kColorWord[r.color];
    Text(body_, 20, x + 128, y + 58, Alpha(C_DIM, a), sub.c_str());
    LegalTag(body_, 20, x + 128 + TextW(body_, 20, sub.c_str()) + 20, y + 58, r, a);
    if (const float lw = LegalTagW(body_, 20, r); r.recast) RecastTag(body_, 20, x + 128 + TextW(body_, 20, sub.c_str()) + 20 + (lw > 0 ? lw + 20 : 0), y + 58, r, a);
    if (!r.IsBlank()) Text(bold_, 24, x + w - 44, y + 22, Col(GradeRgb(r.grade), a), GradeText(r.grade).c_str(), 1);
    if (SocketOf(show) >= 0) Text(body_, 20, x + w - 44, y + 58, Alpha(C_GOLD, a), "装备中", 1);
    else if (inUse_[show]) {   // in another vessel: which (the grid's empty diamond beside it)
        const std::string v = VesselOf(show);
        Text(body_, 20, x + w - 44, y + 58, Alpha(C_GOLD, .85f * a), v.c_str(), 1);
        Rhomb(x + w - 44 - TextW(body_, 20, v.c_str()) - 14, y + 58 + 13, 6, Tint(18, 14, 30, .95f * a), Col(kWornEdge, .7f * a), 1.4f);
    }
    const float lx = x + 44, ly = y + 104, lw = w - 100, lh = 31;   // DrawLines' rows at 21 px; the cursor reaches 12 px past them
    int rows[3], lines[3];
    const int n = DetailLines(rows, lines);
    for (int k = 0; k < n; ++k)
        if (lineFocus_ < 0 && Hit(mouse_, lx, ly + rows[k] * lh, lw, lh)) Rect(lx - 12, ly + rows[k] * lh + 1, lx + lw + 12, ly + (rows[k] + 1) * lh - 1, Tint(120, 132, 200, .12f * a));
    if (r.IsCore()) {   // up to five rows (固有效果, its cost, three 调律): closer; the 调律's numbers stop short of 喜爱
        const EngineDef& en = kEngines[r.core];   // six with 少年得志's second 固有效果: closer still
        const int nr = 1 + int(en.boon2 != nullptr) + int(en.boon3 != nullptr) + int(en.bane != nullptr) + int(r.val[0] >= 0) + int(r.val[1] >= 0) + int(r.val[2] >= 0);
        DrawLines(r, lx, nr > 5 ? y + 96 : y + 100, lw, a, 20, nr > 5 ? 24.f : 28.f, kFavX - 8 - lx);
    }
    else DrawLines(r, lx, ly, lw, a, 21);
    if (lineFocus_ >= 0 && n > 0) {   // 详情: the keys' line, its card beside the box
        const int k = std::min(lineFocus_, n - 1);
        const float ry = ly + rows[k] * lh;
        Cursor(lx - 14, ry - 1, lw + 28, lh + 2, Tint(170, 140, 255, .7f * a), 50);
        tipLine_ = lines[k]; tipGrade_ = r.grade; tipAt_ = {lx - 14, ry, lw + 28, lh}; tipKey_ = true;
    }
    if (!r.IsBlank()) {   // 喜爱
        const bool hov = Hit(mouse_, kFavX, kFavY, kFavW, kFavH);
        if (hov) Outline(kFavX, kFavY, kFavW, kFavH, Tint(228, 222, 206, .4f * a), 1);
        Star(kFavX + 22, kFavY + kFavH * .5f, 9, r.fav ? Col(kCoreGold, a) : Alpha(hov ? C_TEXT : C_DIM, .8f * a));
        TextMid(body_, 20, kFavX + 40, kFavY + kFavH * .5f, Alpha(r.fav ? C_GOLD : (hov ? C_TEXT : C_DIM), a), "喜爱");
    }
}

// the relic being dragged, under the mouse
void RelicUI::DrawDragged(float a) {
    if (dragIdx_ < 0 || dragIdx_ >= int(relics_.size())) return;
    const Relic& r = relics_[dragIdx_];
    const float cx = mouse_.x, cy = mouse_.y, s = kCell * 1.08f;
    Glow(cx, cy, s * .9f, s * .75f, kViolet, .3f * a);
    DrawRelicIcon(r, cx, cy, s, .92f * a);
}

// 强化: the relic, its 品阶 track (to the highest unlocked), 强化前 / 强化后 for each line, 所需暗痕
void RelicUI::DrawUpgrade(float a) {
    const float x = kLeftX, w = kLeftW;
    if (sel_ < 0 || relics_[sel_].IsBlank()) { TextMid(body_, 22, x + w * .5f, 560, Alpha(C_DIM, a), "选择遗物", .5f); return; }
    const Relic& r = relics_[sel_];
    // the 强化 show: the glyph ring closes on the relic, a flash (the 品阶 stamps in), a run along the track to the new
    // 品阶, then each line's new number comes up under a sweep of light
    const float t = upFx_;
    const bool anim = t >= 0 && t < kUpShow && upFrom_ >= 1 && upFrom_ < r.grade;
    const bool hit = anim && t >= kUpHit;
    const int g0 = anim && !hit ? upFrom_ : r.grade;   // the 品阶 it shows now
    const Rgb gc = GradeRgb(r.grade), lc = Mix(gc, kCoreGold, .35f);
    const float icx = x + 70, icy = 306;
    float pop = 1;
    if (anim && !hit) {
        const float p = t / kUpHit, e = Ease(p);
        Glow(icx, icy, 110, 110, gc, .45f * p * a);
        ImgRot("FX_GLYPHS", icx, icy, 280 - 130 * e, 280 - 130 * e, t * 2.6f, Col(lc, (.25f + .75f * p) * a));
        for (int j = 0; j < 12; ++j) {
            const float ang = j * .5236f + t * 4, rad = 150 * (1 - e) + 12;
            Spark(icx + std::cos(ang) * rad, icy + std::sin(ang) * rad, 2.4f, Mix(gc, {255, 255, 255}, .3f), p * a);
        }
    }
    if (hit) {
        const float sT = t - kUpHit, p = Clamp01(sT / .8f), q = (1 - p) * (1 - p);
        Glow(icx, icy, 200, 170, gc, .55f * q * a);
        ImgRot("FX_BURST", icx, icy, 300 + 380 * Ease(p), 300 + 380 * Ease(p), sT * .5f, Col(Mix(gc, {255, 255, 255}, .45f), q * a));
        ImgRot("FX_GLYPHS", icx, icy, 150 + 190 * Ease(p), 150 + 190 * Ease(p), t * 2.6f, Col(lc, .9f * (1 - p) * a));
        pop = 1 + .2f * (1 - Ease(Clamp01(sT / .35f)));
    }
    DrawRelicIcon(r, icx, icy, 124 * pop, a);
    Text(bold_, 30, x + 152, 254, Alpha(C_TEXT, a), RelicName(r).c_str());
    std::string sub = r.IsCore() ? std::string("核心遗物　") + kEngines[r.core].name : std::string("遗物　") + kColorWord[r.color];
    Text(body_, 21, x + 152, 300, Alpha(C_DIM, a), sub.c_str());
    LegalTag(body_, 21, x + 152 + TextW(body_, 21, sub.c_str()) + 20, 300, r, a);
    if (const float lw = LegalTagW(body_, 21, r); r.recast) RecastTag(body_, 21, x + 152 + TextW(body_, 21, sub.c_str()) + 20 + (lw > 0 ? lw + 20 : 0), 300, r, a);
    {   // 品阶: stamps in on the flash
        const float sT = hit ? t - kUpHit : 9.f, k = Clamp01(sT / .22f), sc = 1 + .6f * (1 - Ease(k));
        if (sT < .7f) Glow(x + w - 60, 272, 150, 46, gc, .5f * (1 - sT / .7f) * a);
        TextMid(bold_, 26 * sc, x + w - 4, 272, Col(GradeRgb(g0), (hit ? .3f + .7f * k : 1) * a), GradeText(g0).c_str(), 1);
    }
    Rule(x, 372, w, a);
    // the track (in the show: filled up to where the run has got)
    auto reachAt = [&](int gr) { return kUpHit + .12f * (gr - upFrom_); };
    auto have = [&](int gr) { return anim ? gr <= upFrom_ || (hit && gr <= r.grade && t >= reachAt(gr)) : gr <= int(r.grade); };
    int head = g0;
    if (hit) for (int gr = upFrom_ + 1; gr <= r.grade; ++gr) if (t >= reachAt(gr)) head = gr;
    for (int gr = 1; gr < kGrades; ++gr) {   // links
        const bool done = have(gr + 1), go = !anim && gr + 1 > r.grade && gr + 1 <= target_;
        Line(NodeX(gr) + kNodeR, kNodeY, NodeX(gr + 1) - kNodeR, kNodeY,
             done ? Col(GradeRgb(gr + 1), .7f * a) : go ? Col(kViolet, (.6f + .3f * std::sin(time_ * 4)) * a) : Tint(120, 112, 160, .3f * a), go ? 3.f : 2.f);
    }
    if (hit && t < reachAt(r.grade)) {   // the run: light along the link it's on
        const float u = (t - kUpHit) / .12f;
        const int k0 = upFrom_ + int(u);
        const float f = u - int(u), x0 = NodeX(k0) + kNodeR, x1 = NodeX(k0 + 1) - kNodeR, hx = x0 + (x1 - x0) * f;
        Line(x0, kNodeY, hx, kNodeY, Col(Mix(GradeRgb(k0 + 1), {255, 255, 255}, .3f), a), 3);
        Glow(hx, kNodeY, 44, 24, Mix(gc, {255, 255, 255}, .4f), .85f * a);
    }
    const int hi = MaxTarget();
    (void)hi;
    for (int gr = 1; gr <= kGrades; ++gr) {
        const float cx = NodeX(gr);
        const bool hv = have(gr), go = !anim && gr > r.grade && gr <= target_, lock = gr > unlocked_, cur = gr == head;
        const bool hov = Hit(mouse_, cx - kNodeR - 8, kNodeY - kNodeR - 8, 2 * kNodeR + 16, 2 * kNodeR + 40);
        const Rgb ngc = GradeRgb(gr);
        if (cur || go) {   // the native ring
            const float rs = (kNodeR + 10) * 216 / 62;
            Img("MENU_In_Motif_08", cx - rs * .5f, kNodeY - rs * .5f, rs, rs, cur ? Col(Mix(ngc, {255, 255, 255}, .35f), .95f * a) : Col(kViolet, .5f * a));
        }
        Disc(cx, kNodeY, kNodeR, Tint(14, 12, 24, .92f * a));
        if (hv) Disc(cx, kNodeY, kNodeR - 3, Col(Mix({30, 26, 44}, ngc, cur ? .55f : .3f), a));
        Ring(cx, kNodeY, kNodeR, lock ? Tint(120, 112, 140, .35f * a) : go ? Col(kViolet, a) : hv ? Col(ngc, .9f * a) : Tint(185, 160, 255, (hov ? .7f : .35f) * a),
             go || cur ? 2.2f : 1.4f);
        if (lock) {
            Lock(cx, kNodeY - 2, 18, Tint(150, 146, 160, .55f * a));
            char b[24]; sprintf_s(b, "深渊 %d", kUnlockDepth[gr]);
            TextMid(body_, 20, cx, kNodeY + kNodeR + 20, Alpha(C_DIM, .75f * a), b, .5f);
        } else {
            TextMid(bold_, 21, cx, kNodeY, hv || go ? Col(Mix(ngc, {255, 255, 255}, hv ? .4f : 0), a) : Alpha(C_DIM, a), kGradeName[gr], .5f);
        }
        if (hit && gr > upFrom_ && gr <= r.grade) {   // the run reaches it
            const float sT = t - reachAt(gr);
            if (sT >= 0 && sT < .5f) {
                const float p = sT / .5f;
                ImgRot("FX_BURST", cx, kNodeY, 120 + 60 * p, 120 + 60 * p, sT, Col(Mix(ngc, {255, 255, 255}, .4f), (1 - p) * a));
                Ring(cx, kNodeY, kNodeR + 30 * Ease(p), Col(ngc, (1 - p) * .9f * a), 2);
            }
        }
    }
    // 强化前 / 强化后 (in the show: the 品阶 it had -> the one it has)
    const int from = anim ? upFrom_ : r.grade, to = anim ? int(r.grade) : std::max(target_, int(r.grade));
    const bool change = to > from;
    const float cxBefore = x + 690, cxArrow = x + 742, cxAfter = x + w - 12;
    TextMid(body_, 20, cxBefore, kCmpY - 22, Alpha(C_DIM, a), "强化前", 1);
    TextMid(body_, 20, cxAfter, kCmpY - 22, Alpha(change ? C_BOOST : C_DIM, a), "强化后", 1);
    std::vector<int> lines;
    if (r.IsCore()) { for (int e : r.val) if (e >= 0) lines.push_back(e); }
    else { if (!r.made || r.func > 0) lines.push_back(r.func); for (int i = 0; i < 2; ++i) if (r.val[i] >= 0) lines.push_back(r.val[i]); }   // 自制: empty ones
    for (size_t i = 0; i < lines.size(); ++i) {
        const int e = lines[i];
        const float y = kCmpY + i * kCmpRowH, cy = y + (kCmpRowH - 10) * .5f, rh = kCmpRowH - 10;
        Plate(x, y, w, rh, .55f * a);
        const float sp = anim ? (t - (kUpHit + .22f + i * .1f)) / .45f : 1.f;   // the sweep across this row
        if (anim && sp > 0 && sp < 1) {
            const float bx = x - 100 + (w + 200) * Ease(sp);
            const ImU32 c0 = Col(gc, 0), c1 = Col(Mix(gc, {255, 255, 255}, .3f), .22f * a);
            const float l0 = std::max(x, bx - 160), l1 = std::min(x + w, bx), r1 = std::min(x + w, bx + 30);
            if (l1 > l0) g.dl->AddRectFilledMultiColor(g.P(l0, y), g.P(l1, y + rh), c0, c1, c1, c0);
            if (r1 > l1 && bx >= x) g.dl->AddRectFilledMultiColor(g.P(l1, y), g.P(r1, y + rh), c1, c0, c0, c1);
        }
        if (recastFx_ >= 0 && int(i) == recastFxLine_ && !r.IsCore()) {   // the line just recast, a gold sweep
            const float sp2 = recastFx_ / .55f, q = Clamp01(1 - recastFx_ / 1.4f);
            if (sp2 < 1) {
                const float bx = x - 100 + (w + 200) * Ease(sp2);
                const ImU32 c0 = Col(kCoreGold, 0), c1 = Col(Mix(kCoreGold, {255, 255, 255}, .35f), .3f * a);
                const float l0 = std::max(x, bx - 160), l1 = std::min(x + w, bx), r1 = std::min(x + w, bx + 30);
                if (l1 > l0) g.dl->AddRectFilledMultiColor(g.P(l0, y), g.P(l1, y + rh), c0, c1, c1, c0);
                if (r1 > l1 && bx >= x) g.dl->AddRectFilledMultiColor(g.P(l1, y), g.P(r1, y + rh), c1, c0, c0, c1);
            }
            if (q > 0) Outline(x, y, w, rh, Col(kCoreGold, .6f * q * a), 1.5f);
        }
        const Kind kd = kEffects[e].kind;
        Diamond(x + 20, cy, 5, kd == Kind::Tune ? Col(kCoreGold, a) : Col(kGroupRgb[int(GroupOf(kd))], a));
        const std::string lt = Clip(body_, 21, kEffects[e].text, 480);
        TextMid(body_, 21, x + 38, cy, LineCol(e, Alpha(C_TEXT, a), a), lt.c_str());
        if (!r.IsCore() && ((r.recast >> i) & 1)) RecastGlyph(x + 38 + TextW(body_, 21, lt.c_str()) + 18, cy, 8, Col(kCoreGold, a), 1.7f);   // 重铸
        LineHit(e, r.grade, x, y, w, rh);
        auto bare = [&](std::vector<Piece> p) {   // numbers only (attribute pairs keep their names)
            if (kd != Kind::Stat) p.erase(std::remove_if(p.begin(), p.end(), [](const Piece& q) { return !q.num; }), p.end());
            return p;
        };
        const auto p0 = bare(Pieces(e, from)), p1 = bare(Pieces(e, to));
        auto numsOf = [](const std::vector<Piece>& p) { std::string s; for (auto& q : p) if (q.num) s += q.s; return s; };
        const bool diff = numsOf(p0) != numsOf(p1);
        if (p0.empty() && p1.empty()) continue;
        DrawPieces(body_, bold_, p0, cxBefore, cy, 20, Alpha(change ? C_DIM : C_TEXT, a), a, 1);
        if (change) {
            const float k = anim ? Clamp01(sp * 2) : 1, dy = anim ? (1 - Ease(Clamp01(sp * 1.5f))) * 12 : 0;
            Arrow(cxArrow, cy, 6, true, Alpha(diff ? C_BOOST : C_DIM, .8f * (anim ? std::max(.3f, k) : 1) * a));
            if (anim && diff && sp > 0 && sp < 1.4f) Glow(cxAfter - 30, cy, 80, 22, {130, 228, 206}, .35f * Clamp01(1 - std::fabs(sp - .5f) / .9f) * a);
            if (k > 0) DrawPieces(body_, bold_, p1, cxAfter, cy + dy, 20, Alpha(diff ? C_BOOST : C_TEXT, k * a), k * a, 1);
        }
    }
    // cost
    const int upTo = std::max(target_, int(r.grade));
    const float cy = kUpBtnY + kUpBtnH * .5f;
    if (CanRecast()) Button(bold_, kRcBtnX, kUpBtnY, kUpBtnW, kUpBtnH, "重铸", mouse_, a, C_GOLD, false, -1, padHints_ ? PadKey("R3") : "R");
    if (r.bad || r.made) { TextMid(body_, 22, x + 4, cy, Alpha(C_DIM, a), r.bad ? "非常规遗物无法强化。" : "自制遗物无法强化。"); return; }   // Core refuses them
    if (r.grade >= unlocked_) {
        TextMid(body_, 22, x + 4, cy, Alpha(C_DIM, a), "这件遗物已强化到上限。");
        if (unlocked_ < kGrades) {
            char b[64]; sprintf_s(b, "首次通关深渊%d后，可强化至%s", kUnlockDepth[unlocked_ + 1], kGradeName[unlocked_ + 1]);
            TextMid(body_, 20, x + 4, cy + 34, Alpha(C_DIM, .8f * a), b);
        }
        return;
    }
    const int cost = UpgradeCost(r.grade, upTo);
    TextMid(body_, 21, x + 4, cy, Alpha(C_DIM, a), "所需暗痕");
    TextMid(bold_, 28, x + 110, cy, Alpha(murk_ >= cost ? C_GOLD : C_COST, a), Num(cost).c_str());
    char b[48]; sprintf_s(b, "%s → %s", kGradeName[r.grade], kGradeName[upTo]);
    TextMid(bold_, 22, x + 110 + TextW(bold_, 28, Num(cost).c_str()) + 28, cy, Col(GradeRgb(upTo), a), b);
    Button(bold_, kUpBtnX, kUpBtnY, kUpBtnW, kUpBtnH, "强化", mouse_, a, murk_ >= cost ? C_GOLD : C_DIM, padHints_, GUpgrade, padHints_ ? nullptr : "Enter");
}

// 抽取: the page. Left: 定向 (颜色 / 特色, 任意 by default), the two 品阶 it gives and their chances, 保底 (four pips, then the
// top 品阶). Middle: the murk well (it gathers and bursts in the show). Right: 记录. Under the well: 抽取一次 / 抽取五次.
void RelicUI::DrawDraw(float a) {
    const int top = unlocked_, low = std::max(1, unlocked_ - 1);
    const bool show = pullT_ >= 0;
    const float t = show ? pullT_ : 0, gath = show ? Clamp01(t / kGather) : 0, fb = show ? t - kGather : -1;
    int best = 1;
    for (auto& r : pulledCopy_) best = std::max(best, int(r.grade));
    const Rgb base = drawColor_ >= 0 ? Mix(kViolet, kColorRgb[drawColor_], .5f) : kViolet;
    const Rgb glow = show ? Mix(base, TellRgb(best, top, low), Clamp01((t - .3f) / .5f)) : base;
    const float breathe = .5f + .5f * std::sin(time_ * 1.3f);
    // the well: two layers of murk turning, the glyph ring, a dim light at its heart. The show pulls it in, then it bursts.
    const float wa = a * (!show || fb < 0 ? 1.f : std::max(.18f, 1 - fb / .3f));
    const float R = kWellR * (1 - .42f * Ease(gath)) * (fb > 0 ? 1 + .5f * Ease(Clamp01(fb / .4f)) : 1.f);
    Glow(kWellX, kWellY, 520, 470, glow, (.14f + .05f * breathe + .3f * gath) * wa);
    ImgRot("FX_VORTEX", kWellX, kWellY, R * 3.1f, R * 3.1f, spin_ * .45f + 1.3f, Col(Mix(glow, {70, 50, 120}, .45f), .32f * wa));
    ImgRot("FX_VORTEX", kWellX, kWellY, R * 2.25f, R * 2.25f, -spin_, Col(Mix({255, 255, 255}, glow, .3f), .95f * wa));
    ImgRot("FX_GLYPHS", kWellX, kWellY, R * 2.5f, R * 2.5f, spin_ * .12f, Col(Mix(kCoreGold, glow, .35f), (.2f + .08f * breathe + .6f * gath) * wa));
    Glow(kWellX, kWellY, R * .42f + 70 * gath, R * .42f + 70 * gath, Mix(glow, {255, 255, 255}, .45f), (.3f + .08f * breathe + .6f * gath) * wa);
    for (int i = 0; i < 20; ++i) {   // motes drift in along the turn
        const float ph = std::fmod(time_ * (.1f + .015f * (i % 4)) + i * .173f, 1.f);
        const float rad = R * (.25f + 1.35f * (1 - ph)), ang = i * 2.4f - spin_ * 1.2f + ph * 2.2f;
        Disc(kWellX + std::cos(ang) * rad, kWellY + std::sin(ang) * rad, 1.4f + (i % 3) * .6f,
             Col(Mix(glow, {255, 240, 220}, .5f), std::sin(ph * 3.14159f) * .5f * wa));
    }
    if (show && fb < 0)   // the show: wisps of murk stream into the well
        for (int j = 0; j < 12; ++j) {
            const float ph = Clamp01(gath * 1.5f - j * .04f);
            if (ph <= 0 || ph >= 1) continue;
            const float rad = R * (2.6f - 2.3f * Ease(ph)), ang = j * .5236f - ph * 2.6f;
            ImgRot("FX_WISP", kWellX + std::cos(ang) * rad, kWellY + std::sin(ang) * rad, 220 * (1 - .5f * ph), 110 * (1 - .5f * ph),
                   ang + 1.5708f, Col(Mix(glow, {255, 255, 255}, .3f), std::sin(ph * 3.14159f) * .7f * a));
        }
    // the side panels step away while the relics are up (they come back with 确定)
    const float sideA = a * (show ? Clamp01(1 - (fb + .05f) / .3f) : 1.f);
    if (sideA > 0) DrawDrawSides(sideA, show);
}

// 抽取's side panels: 定向, the chances and 保底; 记录
void RelicUI::DrawDrawSides(float a, bool show) {
    const int top = unlocked_, low = std::max(1, unlocked_ - 1);
    const float t = show ? pullT_ : 0;
    const float dx = kDirX;
    Text(bold_, 24, dx, kDirY, Alpha(C_TEXT, a), "定向");
    Rule(dx, kDirY + 42, kDirW, .7f * a);
    {   // 词条池
        const float pw = TextW(body_, 20, "词条池") + 30, px = dx + kDirW - pw, py = kDirY + 2;
        const bool hov = !show && Hit(mouse_, px - 8, py - 6, pw + 16, 40), on = stageKeys_ && drawRow_ == 7 && !show;
        if (on) Cursor(px - 16, py - 8, pw + 32, 44, Tint(170, 140, 255, .55f * a), 40);
        TextMid(body_, 20, px, py + 14, Alpha(hov || on ? C_TEXT : C_DIM, a), "词条池");
        Arrow(px + pw - 8, py + 14, 6, true, Alpha(hov || on ? C_TEXT : C_GOLD, .8f * a));
    }
    {
        const float cy = DirRowY();
        if (stageKeys_ && drawRow_ == 0 && !show) Cursor(dx - 16, cy - 28, kDirW + 32, 56, Tint(170, 140, 255, .55f * a), 50);
        TextMid(body_, 21, dx, cy, Alpha(C_DIM, a), "颜色");
        for (int c = -1; c < 4; ++c) {   // 任意 + the four colours
            float x, w;
            DirChip(c, &x, &w);
            const float y = cy - 20, h = 40;
            const bool on = drawColor_ == c, hov = !show && Hit(mouse_, x, y, w, h);
            const Rgb cc = c < 0 ? Rgb{214, 208, 194} : kColorRgb[c];
            FogChip(x, y, w, h, on, hov, a);
            const ImU32 tc = Alpha(on || hov ? C_TEXT : C_DIM, a);
            if (c < 0) TextMid(body_, 20, x + w * .5f, cy, tc, "任意", .5f);
            else {
                Diamond(x + 17, cy, 6, Col(cc, (on || hov ? 1 : .75f) * a));
                TextMid(body_, 20, x + 31, cy, tc, kColorWord[c]);
            }
        }
    }
    {   //  排除: lines a 抽取 leaves out (each one adds to its price)
        const float cy = BanRowY(), x = dx + kDirLabelW, y = cy - 20, w = kDirW - kDirLabelW, h = 40;
        const bool hov = !show && Hit(mouse_, x, y, w, h), set = !ban_.empty();
        if (stageKeys_ && drawRow_ == 1 && !show) Cursor(dx - 16, cy - 28, kDirW + 32, 56, Tint(170, 140, 255, .55f * a), 50);
        TextMid(body_, 21, dx, cy, Alpha(C_DIM, a), "排除");
        FogChip(x, y, w, h, set, hov, a);
        if (set) {
            const ImU32 mc = Alpha(C_COST, a);
            Ring(x + 18, cy, 8, mc, 1.6f);
            Line(x + 12.5f, cy + 5.5f, x + 23.5f, cy - 5.5f, mc, 1.6f);
            std::string more;
            if (ban_.size() > 1) { char b[32]; sprintf_s(b, "等 %d 项", int(ban_.size())); more = b; }
            const int paid = BanPaid();   // 定向: only its colour's 特色 and the numbers count (none: no cost shown)
            char cost[32] = ""; if (paid) sprintf_s(cost, "暗痕 +%d", relic_api::kBanMurk * paid);
            const float mw = more.empty() ? 0 : TextW(body_, 20, more.c_str()) + 14, cw = paid ? TextW(body_, 20, cost) + 14 : 0;
            TextMid(body_, 20, x + 36, cy, Alpha(C_TEXT, a), Clip(body_, 20, kEffects[ban_[0]].text, w - 36 - 40 - mw - cw).c_str());
            if (!more.empty()) TextMid(body_, 20, x + w - 40 - cw, cy, Alpha(C_DIM, a), more.c_str(), 1);
            if (paid) TextMid(body_, 20, x + w - 40, cy, mc, cost, 1);
            const bool xh = !show && Hit(mouse_, x + w - 36, y, 36, h);
            const float xx = x + w - 18;
            Line(xx - 5, cy - 5, xx + 5, cy + 5, Alpha(xh ? C_TEXT : C_DIM, a), 1.5f);
            Line(xx - 5, cy + 5, xx + 5, cy - 5, Alpha(xh ? C_TEXT : C_DIM, a), 1.5f);
        } else {
            TextMid(body_, 20, x + 14, cy, Alpha(hov ? C_TEXT : C_DIM, a), "不排除");
            Arrow(x + w - 18, cy, 6, true, Alpha(hov ? C_TEXT : C_GOLD, .8f * a));
        }
    }
    // 自动标记: a drawn relic with one of these lines comes 喜爱 / marked 卖出
    Text(bold_, 24, dx, kAutoY, Alpha(C_TEXT, a), "自动标记");
    Rule(dx, kAutoY + 42, kDirW, .7f * a);
    for (int k = 0; k < 2; ++k) {
        const float cy = AutoRowY(k), x = dx + kDirLabelW, y = cy - 20, w = kDirW - kDirLabelW, h = 40;
        const Combo& first = FirstCombo(k);   //  several 组合: the first's first line, 等 N 组
        const auto& v = first.lines;
        const int sets = AutoSets(k), firstNeed = std::clamp(first.need, 1, std::max(1, std::min(3, int(v.size()))));
        const bool hov = !show && Hit(mouse_, x, y, w, h), set = !v.empty();
        const ImU32 mc = k ? Alpha(C_COST, a) : Col(kCoreGold, a);
        if (stageKeys_ && drawRow_ == 2 + k && !show) Cursor(dx - 16, cy - 28, kDirW + 32, 56, Tint(170, 140, 255, .55f * a), 50);
        TextMid(body_, 21, dx, cy, Alpha(C_DIM, a), k ? "卖出" : "喜爱");
        FogChip(x, y, w, h, set, hov, a);
        if (set) {
            if (k) { Disc(x + 18, cy, 10, mc); Check(x + 13, cy, 10, Tint(255, 255, 255, a)); }
            else Star(x + 18, cy, 9, mc);
            std::string more, need;
            if (sets > 1) { char b[32]; sprintf_s(b, "等 %d 组", sets); more = b; }
            else {
                if (v.size() > 1) { char b[32]; sprintf_s(b, "等 %d 项", int(v.size())); more = b; }
                if (firstNeed > 1) { char b[32]; sprintf_s(b, "至少 %d 条", firstNeed); need = b; }
            }
            const float mw = more.empty() ? 0 : TextW(body_, 20, more.c_str()) + 14;
            const float nw = need.empty() ? 0 : TextW(body_, 20, need.c_str()) + 14;
            TextMid(body_, 20, x + 36, cy, LineCol(v[0], Alpha(C_TEXT, a), a), Clip(body_, 20, kEffects[v[0]].text, w - 36 - 40 - mw - nw).c_str());
            if (!more.empty()) TextMid(body_, 20, x + w - 40 - nw, cy, Alpha(C_DIM, a), more.c_str(), 1);
            if (!need.empty()) TextMid(body_, 20, x + w - 40, cy, Alpha(C_GOLD, a), need.c_str(), 1);
            const bool xh = !show && Hit(mouse_, x + w - 36, y, 36, h);
            const float xx = x + w - 18;
            Line(xx - 5, cy - 5, xx + 5, cy + 5, Alpha(xh ? C_TEXT : C_DIM, a), 1.5f);
            Line(xx - 5, cy + 5, xx + 5, cy - 5, Alpha(xh ? C_TEXT : C_DIM, a), 1.5f);
        } else {
            TextMid(body_, 20, x + 14, cy, Alpha(hov ? C_TEXT : C_DIM, a), "不设条件");
            Arrow(x + w - 18, cy, 6, true, Alpha(hov ? C_TEXT : C_GOLD, .8f * a));
        }
    }
    // 兑换: 为王之证 → 暗痕
    if (sigils_ >= 0) {
        const float cy = kSigilY, x = dx + kDirLabelW, y = cy - 20, w = kDirW - kDirLabelW, h = 40;
        const bool hov = !show && Hit(mouse_, x, y, w, h);
        Rule(dx, kSigilY - 44, kDirW, .45f * a);
        if (stageKeys_ && drawRow_ == 6 && !show) Cursor(dx - 16, cy - 28, kDirW + 32, 56, Tint(170, 140, 255, .55f * a), 50);
        TextMid(body_, 21, dx, cy, Alpha(C_DIM, a), "兑换");
        FogChip(x, y, w, h, false, hov, a);
        TextMid(body_, 20, x + 14, cy, Alpha(hov ? C_TEXT : C_DIM, a), "为王之证");
        TextMid(bold_, 21, x + w - 40, cy, Alpha(sigils_ > 0 ? C_TEXT : C_DIM, a), Num(sigils_).c_str(), 1);
        Arrow(x + w - 18, cy, 6, true, Alpha(hov ? C_TEXT : C_GOLD, .8f * a));
    }
    // the two 品阶 and their chances
    Text(bold_, 24, dx, kOddsY, Alpha(C_TEXT, a), "品阶");
    Rule(dx, kOddsY + 42, kDirW, .7f * a);
    auto chance = [&](float cy, int gr, float pct) {
        const Rgb gc = GradeRgb(gr);
        TextMid(bold_, 26, dx + 4, cy, Col(Mix(gc, {255, 255, 255}, .25f), a), kGradeName[gr]);
        const float bx = dx + kDirLabelW, bw = kDirW - kDirLabelW - 90;
        Rect(bx, cy - 2, bx + bw, cy + 2, Tint(80, 72, 120, .45f * a));
        Rect(bx, cy - 2, bx + bw * pct, cy + 2, Col(gc, .9f * a));
        char b[16]; sprintf_s(b, "%d%%", int(pct * 100 + .5f));
        TextMid(bold_, 26, dx + kDirW, cy, Alpha(C_TEXT, a), b, 1);
    };
    if (top == low) chance(kOddsY + 84, top, 1);
    else { chance(kOddsY + 84, top, .3f); chance(kOddsY + 84 + kOddsRow, low, .7f); }
    if (top != low) {   // 保底: four pips, then the top 品阶
        const float py = kOddsY + kOddsPity;
        TextMid(body_, 21, dx, py, Alpha(C_DIM, a), "保底");
        for (int i = 0; i < 4; ++i) {
            const float px = dx + kDirLabelW + 10 + i * 40;
            const bool on = i < missesShown_;
            Diamond(px, py, 9, on ? Col(kViolet, .95f * a) : Tint(120, 112, 160, .4f * a));
            if (!on) Diamond(px, py, 6, Tint(14, 12, 24, .92f * a));
        }
        const float sx = dx + kDirLabelW + 10 + 4 * 40 + 12;
        const bool next = missesShown_ >= 4;
        if (next) Glow(sx, py, 46, 30, GradeRgb(top), (.35f + .2f * std::sin(time_ * 4)) * a);
        Disc(sx, py, 18, Tint(14, 12, 24, .92f * a));
        Ring(sx, py, 18, Col(GradeRgb(top), (next ? .6f + .35f * std::sin(time_ * 4) : .6f) * a), 2);
        TextMid(bold_, 20, sx, py, Col(GradeRgb(top), a), kGradeName[top], .5f);
    }
    // 记录
    Text(bold_, 24, kHistX, kHistY - 4, Alpha(C_TEXT, a), "记录");
    Rule(kHistX, kHistY + 38, kHistW, .7f * a);
    const int skip = show && t < PullEnd() ? int(pulledCopy_.size()) : 0;   // this pull shows once it has landed
    for (int i = 0; i < kHistRows && skip + i < int(history_.size()); ++i) {
        const Relic& r = history_[skip + i];
        const float cy = kHistY + 52 + i * kHistRowH + kHistRowH * .5f, ra = a * (1 - i * .045f);
        const bool hi = r.grade == top && top != low;
        DrawRelicIcon(r, kHistX + 24, cy, 46, ra);
        DrawGradeBadge(r.grade, kHistX + 70, cy, ra, 20);
        TextMid(body_, 20, kHistX + 96, cy, LineCol(r.func, Alpha(hi ? C_TEXT : C_DIM, ra), (hi ? 1.f : .7f) * ra), Clip(body_, 20, kEffects[r.func].text, kHistW - 100).c_str());
    }
    // a row under the mouse: the whole relic beside the list
    for (int i = 0; i < kHistRows && skip + i < int(history_.size()) && !show && condPick_ < 0; ++i) {
        const float ry = kHistY + 52 + i * kHistRowH;
        if (!Hit(mouse_, kHistX, ry, kHistW, kHistRowH)) continue;
        const Relic& r = history_[skip + i];
        const float w = 470, hh = 190, x = kHistX - w - 24, y = std::clamp(ry + kHistRowH * .5f - hh * .5f, 240.f, 990 - hh);
        Rect(kHistX - 8, ry + 2, kHistX + kHistW, ry + kHistRowH - 2, Tint(185, 160, 255, .08f * a));
        Panel(x, y, w, hh, a, 1);
        DrawRelicIcon(r, x + 46, y + 44, 70, a);
        TextMid(bold_, 22, x + 92, y + 30, Alpha(C_TEXT, a), RelicName(r).c_str());
        TextMid(body_, 20, x + 92, y + 60, Alpha(C_DIM, a), (std::string("遗物　") + kColorWord[r.color]).c_str());
        TextMid(bold_, 22, x + w - 16, y + 30, Col(GradeRgb(r.grade), a), GradeText(r.grade).c_str(), 1);
        DrawLines(r, x + 16, y + 86, w - 32, a, 20);
        break;
    }
}

void RelicUI::DrawDrawButtons(float a) {
    if (pullT_ >= 0) return;
    for (int b = 0; b < 2; ++b) {
        const int n = b ? 10 : 1;
        const bool can = murk_ >= n * Price();
        Button(bold_, kDrawBtnX[b], kDrawBtnY, kDrawBtnW, kDrawBtnH, b ? "抽取十次" : "抽取一次", mouse_, a, can ? C_GOLD : C_DIM, stageKeys_ && drawRow_ == 4 && drawFocus_ == b, GDraw);
        const std::string c = "暗痕 " + Num(n * Price());
        TextMid(body_, 20, kDrawBtnX[b] + kDrawBtnW * .5f, kDrawBtnY + kDrawBtnH + 22, Alpha(can ? C_DIM : C_COST, a), c.c_str(), .5f);
    }
    DrawSkip(a, stageKeys_ && drawRow_ == 5);
}
void RelicUI::DrawSkip(float a, bool focus) {
    const bool hov = Hit(mouse_, kSkipX, kSkipY - 16, kSkipW, 32);
    const float s = 20, bx = kSkipX + 8;
    if (focus) Cursor(kSkipX - 16, kSkipY - 24, kSkipW + 32, 48, Tint(170, 140, 255, .55f * a), 40);
    Outline(bx, kSkipY - s * .5f, s, s, skipShow_ ? Alpha(C_GOLD, a) : Tint(185, 160, 255, (hov ? .7f : .4f) * a), skipShow_ ? 1.5f : 1);
    if (skipShow_) Check(bx + 3, kSkipY, 14, Alpha(C_GOLD, a));
    TextMid(body_, 20, bx + s + 10, kSkipY, Alpha(skipShow_ || hov || focus ? C_TEXT : C_DIM, a), "跳过动画");
}

// 抽取: the burst, then each relic leaves the well as a light (its 品阶's colour), flies to its place and lands under a
// shaft of light; the top 品阶 lands warm with the glyph ring behind it. Its 品阶, name and lines come up under it.
// Then 再抽取 / 确定.
void RelicUI::DrawReveal(float a) {
    if (pullT_ < 0 || pulledCopy_.empty()) return;
    const float t = pullT_, fb = t - kGather;
    const int n = int(pulledCopy_.size());
    const int top = unlocked_, low = std::max(1, unlocked_ - 1);
    int best = 1;
    for (auto& r : pulledCopy_) best = std::max(best, int(r.grade));
    const Rgb tell = TellRgb(best, top, low);
    const float bk = Clamp01((fb + .02f) / .4f);
    if (bk > 0) {   // the page steps back; a dark band holds the row
        Rect(0, 0, kW, kH, Tint(3, 3, 10, .5f * bk * a));
        const ImU32 c0 = Tint(4, 3, 12, 0), c1 = Tint(4, 3, 12, .55f * bk * a);
        const bool ten = n > 5;
        const float y1 = ten ? 180 : kResY - 150, y2 = ten ? 850 : kResY + 360, y0 = y1 - 80, y3 = y2 + 80;
        g.dl->AddRectFilledMultiColor(g.P(0, y0), g.P(kW, y1), c0, c0, c1, c1);
        Rect(0, y1, kW, y2, c1);
        g.dl->AddRectFilledMultiColor(g.P(0, y2), g.P(kW, y3), c1, c1, c0, c0);
    }
    if (fb > -.08f && fb < .9f) {   // the burst
        const float k = fb < 0 ? 1 + fb / .08f : 1 - fb / .9f, e = Ease(Clamp01(fb / .9f));
        Glow(kWellX, kWellY, 300 + 160 * e, 280 + 140 * e, tell, .32f * k * a);
        ImgRot("FX_BURST", kWellX, kWellY, 420 + 900 * e, 420 + 900 * e, fb * .3f, Col(Mix(tell, {255, 255, 255}, .55f), k * a));
    }
    int over = -1;
    for (int i = 0; i < n && t >= PullEnd(); ++i) {
        const Card c = CardAt(i, n);
        const float top0 = c.cy - c.isz * .5f - 20;
        if (Hit(mouse_, c.cx - c.cw * .5f, top0, c.cw, ResultChipY(i) + 24 - top0)) over = i;
    }
    if (stageKeys_ && t >= PullEnd()) over = resFocus_;
    for (int i = 0; i < n; ++i) {
        const Relic& r = pulledCopy_[i];
        const Card card = CardAt(i, n);
        const float cx = card.cx, cy = card.cy, cw = card.cw, isz = card.isz, chipY = ResultChipY(i);
        const bool hi = r.grade == top && top != low;
        const Rgb gc = GradeRgb(r.grade), fc = hi ? Mix(gc, kCoreGold, .6f) : gc;
        const float l0 = LaunchAt(i), l1 = LandAt(i);
        if (t < l0) continue;
        if (t < l1) {   // in flight: a light with a tail, on an arc
            auto at = [&](float p) {
                const float e = 1 - (1 - p) * (1 - p) * (1 - p);
                return ImVec2{kWellX + (cx - kWellX) * e, kWellY + (cy - kWellY) * e - std::sin(p * 3.14159f) * 90};
            };
            const float p = (t - l0) / kFlyT;
            Streak(at, p, .22f, 18, fc, 4.f, a);
            const ImVec2 q = at(p);
            Glow(q.x, q.y, 30, 30, fc, .7f * a);
            ImgRot("FX_BURST", q.x, q.y, 120, 120, t * 3 + i, Col(Mix(fc, {255, 255, 255}, .5f), .9f * a));
            Disc(q.x, q.y, 4, Tint(255, 252, 240, .95f * a));
            continue;
        }
        const float since = t - l1;
        const float pa = Clamp01(since / .15f) * a;
        const float pw = hi ? 200.f : 150.f;   // the shaft it stands in (ten: a short one, the top 品阶 only)
        const float flick = .85f + .15f * std::sin(time_ * 2 + i);
        if (!card.compact) Img("FX_PILLAR", cx - pw * .5f, cy - 380, pw, 560, Col(fc, (hi ? .5f : .3f) * flick * pa));
        else if (hi) Img("FX_PILLAR", cx - pw * .4f, cy - 110, pw * .8f, 170, Col(fc, .45f * flick * pa));
        Glow(cx, cy + isz * .4f, isz * .75f, 20, fc, .45f * pa);
        if (hi) ImgRot("FX_GLYPHS", cx, cy, isz * 1.4f, isz * 1.4f, time_ * .25f + i, Col(kCoreGold, .42f * pa));
        const float fl = Clamp01(1 - since / (hi ? .7f : .45f));
        if (fl > 0) ImgRot("FX_BURST", cx, cy, isz * (2.4f + (1 - fl) * 1.4f) * (hi ? 1.4f : 1), isz * (2.4f + (1 - fl) * 1.4f) * (hi ? 1.4f : 1), i * 1.3f,
                            Col(Mix(fc, {255, 255, 255}, .5f), fl * a));
        const bool sell = i < int(pullSell_.size()) && pullSell_[i];
        const float ia0 = Clamp01(since / .18f) * a, ia = ia0 * (sell ? .4f : 1.f), pop = 1 + .12f * (1 - Ease(Clamp01(since / .3f)));
        if (over == i) Glow(cx, cy, isz * .8f, isz * .8f, fc, .25f * a);
        DrawRelicIcon(r, cx, cy, isz * pop, ia);
        if (sell) {   // marked 卖出: dimmed, the 卖出 tick on it
            Disc(cx - isz * .38f, cy - isz * .38f, 14, Alpha(C_COST, ia0));
            Check(cx - isz * .38f - 7, cy - isz * .38f, 14, Tint(255, 255, 255, ia0));
        }
        // 喜爱 (its star shows when it's on, or under the mouse)
        const ImVec2 star{cx + isz * .42f, cy - isz * .42f};
        if (r.fav) Star(star.x, star.y, 10, Col(kCoreGold, ia0));
        else if (over == i) Star(star.x, star.y, 10, Alpha(Hit(mouse_, star.x - 22, star.y - 22, 44, 44) ? C_TEXT : C_DIM, .7f * ia));
        // its 品阶, name and lines
        const float la0 = Clamp01((since - .12f) / .3f) * a, la = la0 * (sell ? .5f : 1.f);
        if (la0 <= 0) continue;
        // a line that one of the 自动标记 caught: gold (喜爱) / red (卖出)
        const bool favHit = r.fav && AutoHit(r, 0), sellHit = sell && AutoHit(r, 1);   // only when it met 至少 N 条
        auto inHit = [&](int k, int e) {   // a line of a 组合 that hit
            for (const Combo& c : auto_[k]) if (Holds(c.lines, e) && ComboHit(r, c)) return true;
            return false;
        };
        auto caught = [&](int e, ImU32 plain) { return favHit && inHit(0, e) ? Col(kCoreGold, la) : sellHit && inHit(1, e) ? Alpha(C_COST, la) : plain; };
        const bool compact = card.compact;
        float y = cy + isz * .5f + (compact ? 24 : 50);
        TextMid(bold_, n == 1 ? 34.f : compact ? 26.f : 30.f, cx, y, Col(Mix(gc, {255, 255, 255}, .25f), la), kGradeName[r.grade], .5f);
        if (compact) y += 32;
        else {
            y += 34;
            TextMid(body_, 20, cx, y, Alpha(C_DIM, la), Clip(body_, 20, RelicName(r).c_str(), cw).c_str(), .5f);
            y += 24;
            Rect(cx - cw * .4f, y, cx + cw * .4f, y + 1, Col(gc, .35f * la));
            y += 30;
        }
        const float fy = y, fs = compact ? 24.f : 26.f;
        const size_t cap = compact ? 2 : 3;
        auto lines = WrapEven(body_, 20, kEffects[r.func].text, cw);
        if (lines.size() > cap) { lines.resize(cap); lines[cap - 1] = Clip(body_, 20, (lines[cap - 1] + "…").c_str(), cw); }
        LineHit(r.func, r.grade, cx - cw * .5f, fy - fs * .5f, cw, fs * lines.size());
        for (auto& l : lines) { TextMid(body_, 20, cx, y, caught(r.func, LineCol(r.func, Alpha(C_TEXT, la), la)), l.c_str(), .5f); y += fs; }
        float vy = fy + fs * ResultFuncLines(i) + (compact ? 10 : 14);
        for (int e : r.val) {
            if (e < 0) continue;
            const auto pc = Chips(body_, e, r.grade, 20, cw - 24);
            const float w = PiecesW(body_, bold_, pc, 20);
            const ImU32 hc = caught(e, 0);
            Diamond(cx - w * .5f - 12, vy, 3.5f, Col(kGroupRgb[int(GroupOf(kEffects[e].kind))], .9f * la));
            DrawPieces(body_, bold_, pc, cx - w * .5f + 2, vy, 20, hc ? hc : Alpha(C_TEXT, la), la, 0, hc);
            LineHit(e, r.grade, cx - w * .5f - 20, vy - 13, w + 30, 26);
            vy += compact ? 26 : 30;
        }
        // 卖出: shown when it's marked, under the mouse or the keys
        if ((sell || over == i) && t >= PullEnd()) {
            const float x0 = cx - kSellChipW * .5f, y0 = chipY - 17;
            const bool hov = Hit(mouse_, x0, y0, kSellChipW, 34) || (stageKeys_ && over == i);
            FogChip(x0, y0, kSellChipW, 34, sell, hov, la0);
            if (sell) Check(x0 + 14, chipY, 11, Tint(255, 255, 255, la0));
            TextMid(sell ? bold_ : body_, 20, cx + (sell ? 9 : 0), chipY, sell ? Alpha(C_TEXT, la0) : Alpha(hov ? C_TEXT : C_DIM, la0), "卖出", .5f);
        }
    }
    // after the last one: 再抽取 / 确定
    const float ba = Clamp01((t - PullEnd() + .15f) / .3f) * a;
    if (ba <= 0) return;
    const int gain = int(std::count(pullSell_.begin(), pullSell_.end(), 1)) * SellPrice();
    const bool can = murk_ + gain >= pullN_ * Price(), keys = stageKeys_ && resFocus_ < 0;
    Button(bold_, kDrawBtnX[0], kDrawBtnY, kDrawBtnW, kDrawBtnH, pullN_ == 10 ? "再抽取十次" : "再抽取一次", mouse_, ba, can ? C_GOLD : C_DIM, keys && drawFocus_ == 0, GDraw);
    Button(bold_, kDrawBtnX[1], kDrawBtnY, kDrawBtnW, kDrawBtnH, "确定", mouse_, ba, C_GOLD, keys && drawFocus_ == 1);
    const std::string c = "暗痕 " + Num(pullN_ * Price());
    TextMid(body_, 20, kDrawBtnX[0] + kDrawBtnW * .5f, kDrawBtnY + kDrawBtnH + 22, Alpha(can ? C_DIM : C_COST, ba), c.c_str(), .5f);
    if (gain) {   // what the marked ones sell for
        const std::string g2 = "暗痕 +" + Num(gain);
        TextMid(body_, 20, kDrawBtnX[1] + kDrawBtnW * .5f, kDrawBtnY + kDrawBtnH + 22, Alpha(C_GOLD, ba), g2.c_str(), .5f);
    }
    DrawSkip(ba, keys && drawFocus_ == 2);
}

// motion: flights into the sockets and their landing, what fades out, a sale's motes to the 暗痕 number, its pulse, the
// star of 喜爱
void RelicUI::DrawFx(float a) {
    for (const Fx& f : fx_) {
        if (f.t < 0) continue;
        const float p = Clamp01(f.t / f.dur);
        const Rgb c{f.c.x, f.c.y, f.c.z};
        switch (f.kind) {
        case 0: {   // fly: eases in on a low arc, grows to the socket's size
            const float e = Ease(p);
            const float x = f.a.x + (f.b.x - f.a.x) * e, y = f.a.y + (f.b.y - f.a.y) * e - std::sin(p * 3.14159f) * 36;
            const float sz = f.s0 + (f.s1 - f.s0) * e;
            Glow(x, y, sz * .75f, sz * .75f, kViolet, .35f * a);
            DrawRelicIcon(f.r, x, y, sz, a);
            break;
        }
        case 1: {   // land: a soft light on the card, its lit edge widening off it, a faint burst
            const float w = f.s0, h = w * 278 / 245, e = Ease(p), q = (1 - p) * (1 - p), k = w / 245;
            Glow(f.a.x, f.a.y, w * (.75f + .45f * e), h * (.7f + .4f * e), Mix(c, {255, 255, 255}, .25f), .5f * q * a);
            const float gw = w * (1 + .14f * e), gh = h * (1 + .14f * e);
            Img9("MENU_In_Cursor_03", f.a.x - gw * .5f - 12 * k, f.a.y - gh * .5f - 12 * k, gw + 24 * k, gh + 24 * k,
                 Col(Mix(c, {255, 255, 255}, .4f), q * a), 26, k);
            const float sz = w * (1.3f + .9f * p);
            ImgRot("FX_BURST", f.a.x, f.a.y, sz, sz, p * .5f, Col(Mix(c, {255, 255, 255}, .4f), q * .45f * a));
            break;
        }
        case 2: {   // ghost: the card sinks back and fades (its frame too, off a socket), a little murk lifts off it
            const float sc = 1 - .12f * Ease(p), fade = (1 - p) * (1 - p);
            if (f.s1 > 0 && !f.r.IsBlank()) {
                const float w = f.s1 * sc, h = w * 278 / 245;
                if (f.r.IsCore()) Img("YY_RARITY_00", f.a.x - w * .5f, f.a.y - h * .5f - 78 * w / 245, 392 * w / 245, 356 * w / 245, Col(Mix({255, 255, 255}, kCoreGold, .7f), .9f * fade * a));
                else RarityFrame(f.r.grade, f.a.x - w * .5f, f.a.y - h * .5f, w, .9f * fade * a, time_);
            }
            DrawRelicIcon(f.r, f.a.x, f.a.y - 4 * p, f.s0 * sc, fade * .9f * a);
            for (int j = 0; j < 5; ++j) {
                const float ang = j * 1.257f + .4f, lift = 34 * Ease(p) * (1 + (j % 3) * .35f);
                Spark(f.a.x + std::cos(ang) * f.s0 * .28f * (.5f + p), f.a.y - f.s0 * .15f - lift, 2.2f, kViolet, std::sin(p * 3.14159f) * .8f * a);
            }
            break;
        }
        case 3: {   // mote: a curve up to the 暗痕 number, a short tail
            auto at = [&](float q) {
                const float e = q * q * (3 - 2 * q), u = 1 - e;
                const ImVec2 m{(f.a.x + f.b.x) * .5f + f.s0, std::min(f.a.y, f.b.y) - 60};
                return ImVec2{u * u * f.a.x + 2 * u * e * m.x + e * e * f.b.x, u * u * f.a.y + 2 * u * e * m.y + e * e * f.b.y};
            };
            Streak(at, p, .16f, 10, c, 2.4f, a);
            const ImVec2 q = at(p);
            Spark(q.x, q.y, 3.2f, c, a);
            break;
        }
        case 4:   // the 暗痕 number takes them in
            Glow(f.a.x, f.a.y, 150, 46, kCoreGold, std::sin(p * 3.14159f) * .45f * a);
            break;
        case 5:   // 喜爱: the star comes down big into its place on a gold light; taken back, it lifts and goes
            if (f.s0 > 0) {
                const float d = Clamp01(p / .45f), sc = 1 + 1.3f * (1 - Ease(d));
                Glow(f.a.x, f.a.y, 40 + 30 * p, 40 + 30 * p, kCoreGold, .55f * (1 - p) * a);
                ImgRot("FX_BURST", f.a.x, f.a.y, 70 + 70 * p, 70 + 70 * p, p, Col(kCoreGold, (1 - p) * (1 - p) * .8f * a));
                Star(f.a.x, f.a.y, 8 * sc, Col(Mix(kCoreGold, {255, 255, 255}, .3f * (1 - d)), (.35f + .65f * d) * (1 - .3f * p) * a));
            } else {
                Star(f.a.x, f.a.y - 18 * Ease(p), 8 * (1 + .35f * p), Col(kCoreGold, (1 - p) * .85f * a));
            }
            break;
        }
    }
}

// the 核心遗物 view: five engine cards, the chosen engine's 固有效果 (+ its cost), the copies this player has
// ============================================================ 查看 (in a run, read only)
void RelicUI::EnterView() {
    view_ = true;
    member_ = 0; party_.clear();
    viewRow_ = 0; viewKeys_ = false; treeFocus_ = -1; treeKeys_ = false; mapHover_ = -1;
    pickFocus_ = 0; pickHover_ = -1;
    // 选角: the build as it was, when it is none of the presets (the first card, 当前, takes it back after a preset)
    heroMoved_ = false;
    treeKeep_.reset(); treeKeepHero_ = -1;
    if (select_ && yy_ && yy_->PresetOf(coreHero_) < 0) { treeKeep_ = std::make_shared<yongye::Build>(yy_->progress.build[coreHero_]); deckKeep_ = yy_->deckOut[coreHero_]; treeKeepHero_ = coreHero_; }
    PollPeers(true);
    if (Picking()) { pickFocus_ = std::max(0, PickOn()); viewRow_ = -1; }   // 选角: on the cards
    tabFrom_ = ViewTabX(member_); tabT_ = 1;
}
// at 选角 the cards are the hero the game counts as picked (dll_main nc_tree::PickedHero), not Core's
void RelicUI::SetCoreHero(int core) {
    coreRaw_ = core;
    const int h = select_ && selectHero_ >= 0 && selectHero_ < kHeroCount ? selectHero_ : core;
    if (h != coreHero_) { coreHero_ = h; heroMoved_ = true; }
}
void RelicUI::ViewHeroMoved() {
    heroMoved_ = false;
    treeKeep_.reset(); treeKeepHero_ = -1;
    if (select_ && yy_ && yy_->PresetOf(coreHero_) < 0) { treeKeep_ = std::make_shared<yongye::Build>(yy_->progress.build[coreHero_]); deckKeep_ = yy_->deckOut[coreHero_]; treeKeepHero_ = coreHero_; }
    PollPeers(true);
    pickHover_ = -1;
    if (Picking()) { pickFocus_ = std::max(0, PickOn()); viewRow_ = -1; }
}
// Steam names (the game's steam_api64; ISteamFriends v017 as abyss_party_net.h)
static bool SteamNameRaw(uint64_t id, char* out, size_t cap) {
    using FriendsFn = void*(__cdecl*)(); using OwnFn = const char*(__cdecl*)(void*); using OtherFn = const char*(__cdecl*)(void*, uint64_t);
    static FriendsFn friends = nullptr; static OwnFn own = nullptr; static OtherFn other = nullptr;
    out[0] = 0;
    if (!friends) {
        const HMODULE m = GetModuleHandleW(L"steam_api64.dll"); if (!m) return false;
        friends = reinterpret_cast<FriendsFn>(GetProcAddress(m, "SteamAPI_SteamFriends_v017"));
        own = reinterpret_cast<OwnFn>(GetProcAddress(m, "SteamAPI_ISteamFriends_GetPersonaName"));
        other = reinterpret_cast<OtherFn>(GetProcAddress(m, "SteamAPI_ISteamFriends_GetFriendPersonaName"));
        if (!friends) return false;
    }
    __try {
        void* f = friends(); if (!f) return false;
        const char* s = id ? (other ? other(f, id) : nullptr) : (own ? own(f) : nullptr);
        if (!s) return false;
        size_t n = 0; while (n + 1 < cap && s[n]) { out[n] = s[n]; ++n; } out[n] = 0;
        while (n && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) out[n--] = 0;   // a cut UTF-8 character
        return n > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
std::string (*RelicUI::debugName)(uint64_t) = nullptr;
static std::string SteamName(uint64_t id) { if (RelicUI::debugName) return RelicUI::debugName(id); char b[96]; return SteamNameRaw(id, b, sizeof b) ? std::string(b) : std::string(); }
void RelicUI::FillOwn(Member& m, int vessel) const {
    m.relics.clear(); m.bad = m.made = 0;
    std::fill(m.equip, m.equip + kSlots, -1);
    const int* e = equip_[m.hero][std::clamp(vessel, 0, kVesselCount - 1)];
    for (int s = 0; s < kSlots; ++s) {
        if (e[s] < 0 || e[s] >= int(relics_.size())) continue;
        m.equip[s] = int(m.relics.size());
        m.relics.push_back(relics_[e[s]]);
        if (relics_[e[s]].bad) m.bad |= uint8_t(1 << s);
        if (relics_[e[s]].made) m.made |= uint8_t(1 << s);
    }
}
void RelicUI::PollPeers(bool force) {
    relic_api::Peer p[5]{};
    const uint32_t n = peers_ && !recordOnly_ ? std::min<uint32_t>(reinterpret_cast<relic_api::Peers>(peers_)(p, 5), 5) : 0;
    uint32_t sig = 2166136261u ^ n;
    for (uint32_t i = 0; i < n; ++i) sig = (sig ^ (uint32_t(p[i].steam) + p[i].seq * 131u + p[i].bad)) * 16777619u;
    if (!force && sig == peerSig_) { PollStats(); PollTreePeers(); return; }
    peerSig_ = sig;
    const uint64_t shown = member_ >= 0 && member_ < int(party_.size()) ? party_[member_].steam : 0;
    party_.clear();
    Member me;   // you: what the vessel holds now
    me.name = SteamName(0);
    me.hero = coreHero_;
    FillOwn(me, vessel_[me.hero]);
    party_.push_back(me);
    WantName(me.name);
    for (uint32_t i = 0; i < n; ++i) {   // teammates: what they sent, Core's check in bad
        Member m;
        m.steam = p[i].steam; m.name = SteamName(p[i].steam);
        m.hero = p[i].hero < kHeroCount ? p[i].hero : 0;
        for (int s = 0; s < kSlots; ++s) {
            if (!((p[i].has >> s) & 1)) continue;
            relic::Relic r = relic::FromRec(p[i].rec[s]);
            r.bad = (p[i].bad >> s) & 1; r.fav = r.fresh = false;
            if (r.made) m.made |= uint8_t(1 << s);
            m.equip[s] = int(m.relics.size());
            m.relics.push_back(r);
        }
        m.bad = p[i].bad;
        WantName(m.name);
        party_.push_back(m);
    }
    const int was = member_;
    member_ = 0;
    for (int k = 0; k < int(party_.size()); ++k) if (party_[k].steam == shown) member_ = k;
    if (member_ != was) { tabFrom_ = ViewTabX(member_); tabT_ = 1; }
    PollStats();
    PollTreePeers();
}
// a name in our font when it is plain ASCII; otherwise its Windows strip (the party room's DrawName), "……" until it is up
static bool AsciiName(const std::string& n) { return std::all_of(n.begin(), n.end(), [](char c) { return c >= 32 && c < 127; }); }
void RelicUI::WantName(const std::string& n) {
    if (n.empty() || AsciiName(n)) return;
    const auto it = names_.find(n);
    if (it != names_.end()) { it->second.used = nameTick_; return; }
    names_[n].used = nameTick_; nameWant_.push_back(n);
}
float RelicUI::DrawPlayerName(const std::string& n, float x, float cy, float px, ImU32 col, float maxW) {
    constexpr float kUiEmPerPx = 1000.f / 1437.f;
    WantName(n);   // keeps it (TakeStaleNames), or asks again for one that went
    const auto it = names_.find(n);
    if (it != names_.end() && it->second.tex && it->second.em > 0) {
        const NameStrip& m = it->second;
        const float k = px * kUiEmPerPx / m.em, w = (m.w - 4) * k, h = m.h * k;
        const float dots = w > maxW ? TextW(body_, px, "…") : 0, shown = std::min(w, maxW - dots);
        const float u1 = (2 * k + shown) / (m.w * k), y0 = cy - h * .5f, x0 = x - 2 * k;
        const float al = ((col >> 24) & 0xFF) / 255.f;
        g.dl->AddImage(m.tex, g.P(x0 + 1.5f, y0 + 2), g.P(x + shown + 1.5f, y0 + h + 2), {0, 0}, {u1, 1}, Tint(0, 0, 0, .78f * al));
        g.dl->AddImage(m.tex, g.P(x0, y0), g.P(x + shown, y0 + h), {0, 0}, {u1, 1}, col);
        if (dots > 0) TextMid(body_, px, x + shown, cy, col, "…");
        return shown + dots;
    }
    const std::string s = Clip(bold_, px, AsciiName(n) ? n.c_str() : "……", maxW);
    TextMid(bold_, px, x, cy, col, s.c_str());
    return TextW(bold_, px, s.c_str());
}
float RelicUI::PlayerNameW(const std::string& n, float px, float maxW) const {
    constexpr float kUiEmPerPx = 1000.f / 1437.f;
    const auto it = names_.find(n);
    if (it != names_.end() && it->second.tex && it->second.em > 0) return std::min(maxW, (it->second.w - 4) * px * kUiEmPerPx / it->second.em);
    return TextW(bold_, px, Clip(bold_, px, AsciiName(n) ? n.c_str() : "……", maxW).c_str());
}
//  改名
std::string RelicUI::VesselName(int h, int v) const {
    h = std::clamp(h, 0, kHeroCount - 1); v = std::clamp(v, 0, kVesselCount - 1);
    if (yy_ && !yy_->vesselName[h][v].empty()) return yy_->vesselName[h][v];
    std::string nm = kVesselKind[v];
    nm.erase(nm.find("%s"), 2);
    return nm;
}
float RelicUI::DrawVesselName(int h, int v, ImFont* f, float px, float x, float cy, ImU32 col, float maxW, float align) {
    const std::string n = VesselName(h, v);
    if (yy_ && !yy_->vesselName[std::clamp(h, 0, kHeroCount - 1)][std::clamp(v, 0, kVesselCount - 1)].empty()) {
        const float w = PlayerNameW(n, px, maxW);
        PlayerName(n, x - w * align, cy, px, col, maxW);
        return w;
    }
    const std::string s = Clip(f, px, n.c_str(), maxW);
    TextMid(f, px, x, cy, col, s.c_str(), align);
    return TextW(f, px, s.c_str());
}
float RelicUI::DrawTreePresetName(int h, int i, ImFont* f, float px, float x, float cy, ImU32 col, float maxW) {
    if (yy_) {
        const std::string& n = yy_->presetName[std::clamp(h, 0, kHeroCount - 1)][std::clamp(i, 0, yongye::kPresets - 1)];
        if (!n.empty()) return PlayerName(n, x, cy, px, col, maxW);
    }
    const std::string s = Clip(f, px, YongyeUI::PresetDefault(i), maxW);
    TextMid(f, px, x, cy, col, s.c_str());
    return TextW(f, px, s.c_str());
}
// typing a 器皿's name on 装备: letters go into the name, nothing else reacts; Enter / a click elsewhere keeps it (empty:
// back to the game's name), Esc drops it
void RelicUI::InputVesselNaming(const UiInput& in, ImVec2 m) {
    const int v = vesselNaming_;
    if (!yy_ || v < 0 || v >= kVesselCount) { vesselNaming_ = -1; return; }
    nametext::Type(vesselText_, in.text, YongyeUI::kNameChars);
    if (in.textBack) nametext::PopChar(vesselText_);
    if (in.keyEsc || (in.padActive && in.back)) { vesselNaming_ = -1; Emit(AbyssUiCue::Cancel); return; }
    if (in.keyEnter || (in.padActive && in.confirm) || (in.click && !Hit(m, kLeftX + v * (kVesselW + kVesselGap), kVesselY, kVesselW, kVesselH))) {
        yy_->RenameVessel(hero_, v, vesselText_);
        vesselNaming_ = -1; Emit(AbyssUiCue::Confirm);
    }
}
void RelicUI::PollStats() {
    relic_api::Stats st[6]{};
    const uint32_t n = stats_ ? std::min<uint32_t>(reinterpret_cast<relic_api::StatsFn>(stats_)(st, 6), 6) : 0;
    for (Member& m : party_) {
        m.stats = false;
        for (uint32_t i = 0; i < n; ++i) {
            if (st[i].steam != m.steam) continue;
            m.stats = true; m.level = st[i].level;
            for (int k = 0; k < 8; ++k) { m.base[k] = st[i].base[k]; m.total[k] = st[i].total[k]; }
        }
    }
}
// 查看: a panel down the right side over the game, the left of
// the screen left alone. Top: the players' emblems (the gold ring on the one shown), the name, 等级; 能力值 in two rows; the
// seven sockets as rows (核心遗物 first); at the foot 刷新商品 and the room's switches. A click left of it closes it.
float RelicUI::ViewTabW() const { return 64; }
float RelicUI::ViewTabX(int k) const { return kViewX + 34 + k * kViewPeerStep; }   // an emblem's centre
int RelicUI::ViewLook() const {
    if (viewHover_ >= 0) return viewHover_;
    return viewKeys_ && viewRow_ >= 0 && viewTab_ == 0 ? RowSocket(viewRow_) : -1;
}
// the page reads the shown player's relics through the 装备 page's own fields: they are swapped in for the frame
void RelicUI::FrameView(const UiInput& in) {
    if (heroMoved_) ViewHeroMoved();
    if (party_.empty()) return;
    member_ = std::clamp(member_, 0, int(party_.size()) - 1);
    for (int k = 0; k < kVesselCount; ++k) {   // the 器皿 cards (before the swap below takes the row in use)
        vesselHas_[k] = 0;
        for (int s = 0; s < kSlots; ++s) if (equip_[coreHero_][k][s] >= 0) vesselHas_[k] |= uint8_t(1 << s);
    }
    Member look;   // 选角: a 器皿 card looked at lists what that vessel holds
    const int lookVessel = Picking() && viewTab_ == 0 ? PickLook() : -1;
    if (lookVessel >= 0) { look = party_[member_]; FillOwn(look, lookVessel); }
    Member& m = lookVessel >= 0 ? look : party_[member_];
    const int keepHero = hero_, keepSocket = socket_, keepHover = hoverSocket_;
    std::swap(relics_, m.relics);
    hero_ = m.hero;
    int* row = equip_[hero_][vessel_[hero_]];
    int keep[kSlots];
    std::copy(row, row + kSlots, keep);
    std::copy(m.equip, m.equip + kSlots, row);
    viewBad_ = m.bad; viewMade_ = m.made;
    if (!closing_) InputView(in, mouse_);
    socket_ = ViewLook(); hoverSocket_ = -1;
    const Fade L = Layers();   //  the shade first, the panel after it
    const float a = L.body, fa = Ease(tabFade_ / .2f) * a;
    tipLine_ = tipSum_ = -1;
    DrawViewShade(L.back);
    {
        const Nudge slide((1 - a) * 48, 0);
        DrawViewHeader(a);
        if (viewTab_ == 2) DrawViewRecord(fa);   //  记录
        else {
            if (Picking()) DrawViewPick(fa); else DrawViewStats(fa);
            if (viewTab_ == 0) DrawViewList(fa); else DrawViewTree(fa);
        }
        DrawViewFoot(a);
    }
    if (viewTab_ == 0) DrawTips(a);
    if (toastT_ > 0 && !toast_.empty()) {   // over the panel (查看 had none: nothing in it changed anything before)
        const float ta = Clamp01(toastT_ / .3f) * Clamp01((2.4f - toastT_) / .15f + .2f) * a, cx = kViewX + kViewW * .5f;
        const float w = TextW(body_, 22, toast_.c_str()) + 90;
        Img("MENU_FE_bg_00", cx - w / 2, kViewFootY - 74, w, 56, Tint(255, 255, 255, .95f * ta));
        TextMid(body_, 22, cx, kViewFootY - 46, Alpha(toastWarn_ ? C_COST : C_TEXT, ta), toast_.c_str(), .5f);
    }
    std::copy(keep, keep + kSlots, row);
    std::swap(relics_, m.relics);
    hero_ = keepHero; socket_ = keepSocket; hoverSocket_ = keepHover;
    if (pickWant_ >= 0) { const int k = pickWant_; pickWant_ = -1; UsePick(k); }   // after the swap: it reads the list again
}
void RelicUI::InputView(const UiInput& in, ImVec2 m) {
    const int n = int(party_.size());
    //  遗物 / 天赋 (/ 记录): Z / C (LT / RT) or a click on the page's name; at the hub 记录 alone
    if (!recordOnly_) {
        int tabTo = (viewTab_ + int(in.catNext) - int(in.catPrev) + 3) % 3;
        if (in.click) for (int t = 0; t < 3; ++t) if (viewTabW_[t] > 0 && Hit(m, viewTabX_[t] - 8, kViewPeerY - 26, viewTabW_[t] + 16, 52)) tabTo = t;
        if (tabTo != viewTab_) { ViewPage(tabTo); return; }
    }

    // ← → always move along the cards, wherever the focus is; 记录: ← → are its tabs)
    int step = int(in.coarseRight) - int(in.coarseLeft) + (Picking() || viewTab_ == 2 ? 0 : int(in.right) - int(in.left));
    if (in.click)
        for (int k = 0; k < n; ++k)
            if (k != member_ && Hit(m, ViewTabX(k) - 34, kViewPeerY - 34, 68, 68)) step = k - member_;
    if (step && n > 1) {
        tabFrom_ = ViewTabX(member_);
        member_ = ((member_ + step) % n + n) % n;
        tabT_ = 0; tabFade_ = 0;
        if (viewRow_ < 0) viewRow_ = 0;
        treeFocus_ = treeKeys_ ? 0 : -1; mapHover_ = -1; pickHover_ = -1;
        if (Picking()) { pickFocus_ = std::max(0, PickOn()); viewRow_ = -1; }
        Emit(AbyssUiCue::PageSwitch);
        return;
    }
    if (viewTab_ == 2) {   //  记录
        viewHover_ = -1; pickHover_ = -1;
        InputViewRecord(in, m);
        if (in.back || (in.click && m.x < kViewEdge + 40)) Close();
        return;
    }
    pickHover_ = -1;
    if (Picking()) {   // 选角: your 器皿 / 天赋预设. Looked at (mouse / keys) = shown below; click / Enter = taken
        const int pc = PickCount();
        pickFocus_ = std::clamp(pickFocus_, 0, pc - 1);
        if (in.left || in.right) {
            const int to = viewKeys_ && viewRow_ < 0 ? std::clamp(pickFocus_ + (in.right ? 1 : -1), 0, pc - 1) : pickFocus_;
            viewKeys_ = true; viewRow_ = -1; treeKeys_ = false;
            if (to != pickFocus_) { pickFocus_ = to; Emit(AbyssUiCue::Navigate); }
        }
        if (viewRow_ < 0 && in.confirm) pickWant_ = pickFocus_;
        for (int k = 0; k < pc; ++k)
            if (Hit(m, PickX(k), kViewStatY, PickW(), kCardH)) {
                pickHover_ = k;
                if (in.click) { pickFocus_ = k; pickWant_ = k; }
            }
        if (pickHover_ >= 0 && in.mouseMoved) viewKeys_ = false;
    }
    if (viewTab_ == 1) InputTree(in, m);
    else {
        if (in.up || in.down) {
            if (viewKeys_) viewRow_ = std::clamp(viewRow_ + (in.down ? 1 : -1), Picking() ? -1 : 0, 6);
            viewKeys_ = true;
            Emit(AbyssUiCue::Navigate);
        }
        viewHover_ = -1;
        for (int k = 0; k < 7; ++k) if (Hit(m, kViewX, ViewRowY(k), kViewW, ViewRowH(k))) viewHover_ = RowSocket(k);
        if (viewHover_ >= 0 && in.mouseMoved) viewKeys_ = false;
    }
    for (int k = 0; k < 2; ++k)   // the room's switches, 刷新商品 (where the foot drew them)
        if (in.click && viewOffW_[k] > 0 && Hit(m, viewOffX_[k], kViewFootY, viewOffW_[k], 40)) { ToggleOff(k); return; }
    if (in.padActive && in.second) { ToggleOff(1); return; }                // the pad: X the left switch (自制),
    if (in.padActive && (in.reset || in.del)) { ToggleOff(0); return; }     // Y the right one (非常规)
    if (shopOn_ && ((in.click && viewShopW_ > 0 && Hit(m, viewShopX_, kViewFootY, viewShopW_, 40)) || in.commit)) { RefreshShop(); return; }
    if (in.back || (in.click && m.x < kViewEdge + 40)) Close();
}
float RelicUI::OffW(int k) const {   // with the pad its key in front (X left, Y right), unless it can't move here
    const float key = padHints_ && !OffLocked() ? 10 + std::max(TextW(bold_, 16, PadKey(k ? "X" : "Y")) + 16, 26.f) : 0.f;
    return key + TextW(bold_, 26, (legalRoom_ >> k) & 1 ? "开启" : "关闭") + 14 + TextW(body_, 20, kOffName[k]);
}
// this player's switch k (bit 0 非常规遗物失效, bit 1 自制遗物失效): the 设置 one (the ini keeps it), to Core at once.
//  the room's are the owner's (a member can't move them here) and fixed in a run
// (Core legalHold). No Sync here: the 查看 page has a teammate's relics swapped in while it reads input.
void RelicUI::ToggleOff(int k) {
    if (OffLocked()) { Toast(legalHold_ ? "出击中无法变更。" : "由房主设置", true); Emit(AbyssUiCue::LayerLimit); return; }
    bool& v = k ? offMade_ : offOdd_;
    v = !v;
    if (Bind()) {
        relic_api::Req q{}; q.size = sizeof q; q.op = relic_api::OpLegal; q.a = OffBits();
        if (reinterpret_cast<relic_api::Request>(request_)(&q) == relic_api::Ok) legalMine_ = OffBits();
    }
    legalRoom_ = uint8_t(OffBits());
    Emit(v ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
}
void RelicUI::ShopLabel(const char*& st, unsigned& col, float a) const {
    static char buf[24];
    if (shopFree_ > 0) { snprintf(buf, sizeof buf, "免费 %d", shopFree_); st = buf; col = Alpha(C_BOOST, a); }
    else if (shopPaid_) { st = "10,000"; col = Alpha(C_TEXT, a); }
    else { st = "已用完"; col = Alpha(C_DIM, a); }
}
void RelicUI::RefreshShop() {
    if (!Bind() || !shopOn_) return;
    relic_api::Req q{}; q.size = sizeof q; q.op = relic_api::OpShop;
    const int32_t r = reinterpret_cast<relic_api::Request>(request_)(&q);
    if (r == relic_api::Ok) { Emit(AbyssUiCue::Confirm); Toast("商品已刷新。", false); return; }
    Emit(AbyssUiCue::LayerLimit);
    Toast(r == relic_api::NoRunes ? "卢恩不足。" : "无法刷新。", true);
}
// the shade the panel sits on: from clear at kViewEdge to dark, then dark to the screen's right edge
void RelicUI::DrawViewShade(float a) {
    const float x0 = g.P(kViewEdge, 0).x, x1 = g.P(kViewX - 40, 0).x, bottom = g.off.y * 2 + kH * g.s, right = g.off.x * 2 + kW * g.s;
    const ImU32 c0 = Tint(3, 3, 10, 0), c1 = Tint(3, 3, 10, (select_ ? 1.f : .96f) * a);   // 选角: the native relic list under it stays hidden
    g.dl->AddRectFilledMultiColor({x0, 0}, {x1, bottom}, c0, c1, c1, c0);
    g.dl->AddRectFilled({x1, 0}, {right, bottom}, c1);
}

void RelicUI::DrawViewHeader(float a) {
    const int n = int(party_.size());
    const float target = ViewTabX(member_), rx = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    for (int k = 0; k < n; ++k) {
        const Member& p = party_[k];
        const float cx = ViewTabX(k), cy = kViewPeerY;
        const bool on = k == member_, hov = Hit(mouse_, cx - 34, cy - 34, 68, 68);
        Disc(cx, cy, 30, Tint(14, 12, 26, .92f * a));
        Ring(cx, cy, 30, Tint(200, 190, 235, (hov && !on ? .6f : .26f) * a), 1.4f);
        DrawHero(p.hero, cx, cy, 46, Tint(255, 255, 255, (on ? 1.f : hov ? .8f : .5f) * a));
        if (p.bad || p.made) Diamond(cx + 22, cy - 22, 5.5f, p.bad ? Alpha(C_COST, a) : Col(kViolet, a));
    }
    Glow(rx, kViewPeerY, 50, 50, kCoreGold, .22f * a);
    Ring(rx, kViewPeerY, 32, Col(kCoreGold, .95f * a), 2.2f);
    DrawViewTabs(a);   // 遗物 / 天赋 (/ 记录) where the players' keys were (the: [ ] / ← →, the foot says it)
    const Member& p = party_[std::clamp(member_, 0, n - 1)];
    if (p.name.empty()) TextMid(bold_, 26, kViewX, kViewNameY, Alpha(C_TEXT, a), kHeroName[p.hero]);
    else {
        const float nw = DrawPlayerName(p.name, kViewX, kViewNameY, 26, Alpha(C_TEXT, a), kViewW - 300);
        TextMid(body_, 20, kViewX + nw + 14, kViewNameY + 2, Alpha(C_DIM, a), kHeroName[p.hero]);
    }
    if (p.stats) {
        char lv[16]; sprintf_s(lv, "%d", p.level);
        TextMid(bold_, 30, kViewR, kViewNameY, Alpha(C_GOLD, a), lv, 1);
        TextMid(body_, 20, kViewR - TextW(bold_, 30, lv) - 12, kViewNameY + 2, Alpha(C_DIM, a), "等级", 1);
    }
}
// 能力值: the status page's eight, four to a row; raised by its effects blue, lowered red; its Core sends none: dashes
void RelicUI::DrawViewStats(float a) {
    static const char* const kStat[8] = {"生命力", "集中力", "耐力", "力气", "灵巧", "智力", "信仰", "感应"};
    const Member& m = party_[std::clamp(member_, 0, int(party_.size()) - 1)];
    const float cw = (kViewW - 3 * kViewStatGap) / 4;
    for (int k = 0; k < 8; ++k) {
        const float x = kViewX + (k % 4) * (cw + kViewStatGap), y = kViewStatY + (k / 4) * (kViewStatH + kViewStatGap), cy = y + kViewStatH * .5f;
        Plate(x, y, cw, kViewStatH, a);
        TextMid(body_, 21, x + 14, cy, Alpha(C_DIM, a), kStat[k]);
        char b[16];
        if (m.stats) sprintf_s(b, "%d", m.total[k]); else strcpy_s(b, "—");
        const ImU32 c = !m.stats ? Alpha(C_DIM, a) : m.total[k] > m.base[k] ? Alpha(C_BOOST, a) : m.total[k] < m.base[k] ? Alpha(C_COST, a) : Alpha(C_TEXT, a);
        TextMid(bold_, 25, x + cw - 14, cy, c, b, 1);
    }
    Rule(kViewX, kViewListY - 16, kViewW, .8f * a);
}
// the seven sockets as rows: icon, name, 品阶, the lines (核心遗物 first)
void RelicUI::DrawViewList(float a) {
    const int look = ViewLook();
    for (int k = 0; k < 7; ++k) {
        const int s = RowSocket(k), idx = EquippedAt(s);
        const float x = kViewX, y = ViewRowY(k), w = kViewW, h = ViewRowH(k), cy = y + h * .5f;
        const bool on = s == look, bad = idx >= 0 && ((viewBad_ >> s) & 1), made = idx >= 0 && ((viewMade_ >> s) & 1), off = idx >= 0 && OffAt(s);
        Rect(x, y, x + w, y + h, Tint(12, 10, 22, (on ? .8f : .5f) * a));
        if (on) LitFrame(x, y, w, h, bad ? Alpha(C_COST, a) : s == kCore ? Col(Mix(kCoreGold, {255, 255, 255}, .4f), .95f * a) : Tint(255, 255, 255, .95f * a));
        else if (bad) Bezel(x, y, w, h, Alpha(C_COST, .85f * a));
        if (idx < 0) { Diamond(x + 44, cy, 6, s == kCore ? Col(kCoreGold, .3f * a) : Tint(214, 214, 226, .28f * a)); continue; }
        const Relic& r = relics_[idx];
        const float ia = off ? .45f * a : a, tx = x + 90, tw = w - 104;
        DrawRelicIcon(r, x + 44, cy, 72, ia);
        const std::string name = RelicName(r);
        Text(bold_, 21, tx, y + 6, r.IsCore() ? Col(kCoreGold, ia) : Alpha(C_TEXT, ia), name.c_str());
        if (r.IsCore()) Text(body_, 19, tx + TextW(bold_, 21, name.c_str()) + 12, y + 8, Alpha(C_DIM, ia), EngineName(r.core));
        float rx = x + w - 12;
        if (!r.IsBlank()) {
            const std::string gt = GradeText(r.grade);
            Text(bold_, 20, rx, y + 7, Col(GradeRgb(r.grade), ia), gt.c_str(), 1);
            rx -= TextW(bold_, 20, gt.c_str()) + 14;
        }
        if (bad || made) {   // 自制 / 非常规自制 / 非常规 (+ 失效 while the room has it off)
            std::string t = made ? (bad ? "非常规自制" : "自制") : "非常规";
            if (const char* why = bad ? WhyText(r) : nullptr) (t += " · ") += why;   // 旧版本 / the rule (a teammate's 自制: Core's own check, no rule)
            if (off) t += "　失效";
            Text(bold_, 19, rx, y + 8, bad || off ? Alpha(C_COST, a) : Col(kViolet, a), t.c_str(), 1);
        }
        const float la = off ? .55f * a : a;
        if (r.IsCore()) {
            const EngineDef& en = kEngines[r.core];
            const ImU32 gv = Col(Mix({236, 232, 222}, GradeRgb(r.grade), .5f), la);
            if (r.IsBlank()) {   // no 调律: its 固有效果 (up to three lines) and cost
                const char* ts[4]{}; int nt = 0;
                for (const char* t : {en.boon, en.boon2, en.boon3, en.bane}) if (t) ts[nt++] = t;
                const float px = nt > 3 ? 17.f : 19.f;
                for (int i = 0; i < nt; ++i) {
                    const float ly = nt > 3 ? y + 38 + i * 18 : nt > 2 ? y + 42 + i * 23 : y + 46 + i * 26;
                    TextMid(body_, px, tx, ly, ts[i] != en.bane ? Alpha(C_TEXT, .9f * la) : Col(kBaneRgb, la), Clip(body_, px, ts[i], tw).c_str());
                }
                continue;
            }
            const int nt = int(r.val[0] >= 0) + int(r.val[1] >= 0) + int(r.val[2] >= 0);
            for (int i = 0; i < 3; ++i) {
                const float ly = nt > 2 ? y + 42 + i * 23 : y + 46 + i * 26;
                const int e = r.val[i];
                if (e < 0) continue;
                const std::string v = ValueText(e, r.grade);
                const std::string t = Clip(body_, 19, kEffects[e].text, tw - TextW(bold_, 19, v.c_str()) - 12);
                TextMid(body_, 19, tx, ly, Alpha(C_TEXT, .9f * la), t.c_str());
                TextMid(bold_, 19, tx + TextW(body_, 19, t.c_str()) + 10, ly, gv, v.c_str());
            }
        } else DrawRelicLines(r, tx, y + 25, tw, la);
    }
}
// the foot: 刷新商品 (in a run with the shop open) on the left, the room's switches on the right (click: this player's), the keys
void RelicUI::DrawViewFoot(float a) {
    Rule(kViewX, kViewFootY - 14, kViewW, .6f * a);
    if (viewTab_ == 2) {
        const char* t = party_.size() > 1 ? (padHints_ ? "← → 分类　↑ ↓ 滚动　LB / RB 切换玩家　B 返回" : "← → 分类　↑ ↓ 滚动　[ ] 切换玩家　Q 返回")
                                          : (padHints_ ? "← → 分类　↑ ↓ 滚动　B 返回" : "← → 分类　↑ ↓ 滚动　Q 返回");
        Text(body_, 20, kViewX, kViewFootY + 52, Alpha(C_TEXT, .7f * a), padHints_ ? PadLine(t).c_str() : Keys(t).c_str());
        viewOffW_[0] = viewOffW_[1] = viewShopW_ = 0;
        return;
    }
    const float cy = kViewFootY + 20;
    float xr = kViewR;
    for (int k = 0; k < 2; ++k) {
        const bool on = (legalRoom_ >> k) & 1, hov = !OffLocked() && Hit(mouse_, xr - OffW(k), kViewFootY, OffW(k), 40);
        const char* st = on ? "开启" : "关闭";
        TextMid(bold_, 22, xr, cy, on ? Alpha(C_COST, a) : Alpha(hov ? C_TEXT : C_DIM, a), st, 1);
        TextMid(body_, 19, xr - TextW(bold_, 22, st) - 10, cy, Alpha(hov ? C_TEXT : C_DIM, a), kOffName[k], 1);
        if (padHints_ && !OffLocked()) KeyCap(bold_, PadKey(k ? "X" : "Y"), xr - OffW(k), cy, .7f * a, 16);
        viewOffX_[k] = xr - OffW(k); viewOffW_[k] = OffW(k);
        xr -= OffW(k) + 32;
    }
    viewShopW_ = 0;
    if (shopOn_) {
        const char* sv; unsigned sc; ShopLabel(sv, sc, a);
        const char* key = padHints_ ? PadKey("Start") : KeyName(binds_[BindFilter]);   // InputView: in.commit
        const float w = ActionW(bold_, "刷新商品", key, false) + TextW(bold_, 20, sv) + 12;
        const bool hov = Hit(mouse_, kViewX, kViewFootY, w, 40);
        Img(hov ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", kViewX - 10, kViewFootY - 5, w + 20, 50, Tint(255, 255, 255, a));
        float x = kViewX + 12;
        TextMid(bold_, 21, x, cy, Alpha(hov ? C_TEXT : C_GOLD, a), "刷新商品");
        x += TextW(bold_, 21, "刷新商品") + 12;
        TextMid(bold_, 20, x, cy, sc, sv);
        x += TextW(bold_, 20, sv) + 10;
        KeyCap(bold_, key, x, cy, (hov ? 1.f : .7f) * a, 16);
        viewShopX_ = kViewX; viewShopW_ = w;
    }
    // the players by [ ] / ← → (LB / RB); on the 器皿 / 预设 row ← → choose
    const bool many = party_.size() > 1, pick = Picking();
    const char* t = pick && many ? (padHints_ ? "← → 选择　A 使用　LB / RB 切换玩家　B 返回" : "← → 选择　Enter 使用　[ ] 切换玩家　Q 返回")
                  : pick ? (padHints_ ? "← → 选择　A 使用　B 返回" : "← → 选择　Enter 使用　Q 返回")
                  : many ? (padHints_ ? "← → 切换玩家　↑ ↓ 查看　B 返回" : "← → 切换玩家　↑ ↓ 查看　Q 返回")
                  : (padHints_ ? "↑ ↓ 查看　B 返回" : "↑ ↓ 查看　Q 返回");
    Text(body_, 20, kViewX, kViewFootY + 52, Alpha(C_TEXT, .7f * a), padHints_ ? PadLine(t).c_str() : Keys(t).c_str());
}

void RelicUI::DrawCore(float a0) {
    const float x = kListX, w = kListW;
    const int eq = EquippedAt(kCore), eqEngine = eq >= 0 ? relics_[eq].core : -1;
    {
        const float cy = kBarY + kBarH * .5f;
        if (sellMode_) DrawPickTitle(a0);   // as DrawToolbar
        else TextMid(bold_, 24, x, cy, Col(kCoreGold, a0), "核心遗物");
        g.dl->AddRectFilledMultiColor(g.P(x, kBarY + kBarH - 2), g.P(x + w, kBarY + kBarH), Col(kCoreGold, .55f * a0), Col(kCoreGold, 0),
                                      Col(kCoreGold, 0), Col(kCoreGold, .55f * a0));
        Act acts[5]; float ax[5], aw[5];
        const int na = ToolActs(acts, ax, aw);
        for (int i = 0; i < na; ++i) Action(bold_, ax[i], kBtnY, kBtnH, acts[i].glyph, acts[i].label, acts[i].key, mouse_, a0, acts[i].on, acts[i].col);
    }
    coreEngOff_ += (coreEngFirst_ - coreEngOff_) * std::min(1.f, dt_ * 14);
    if (std::fabs(coreEngFirst_ - coreEngOff_) < .002f) coreEngOff_ = float(coreEngFirst_);
    const bool inStrip = mouse_.x >= x && mouse_.x < x + w;
    g.dl->PushClipRect(g.P(x - 12, kEngY - 12), g.P(x + w + 12, kEngY + kEngH + 16), true);
    for (int k = 0; k < kEngineCount; ++k) {
        const float x0 = x + (k - coreEngOff_) * kEngStep, cx = x0 + kEngW * .5f, y = kEngY;
        const float vis = Clamp01(std::min(x0 + kEngW - x, x + w - x0) / kEngW);   // a card past the strip's ends fades as it goes
        if (vis <= 0) continue;
        const float a = vis * a0;
        const bool on = k == coreEngine_, hov = inStrip && Hit(mouse_, x0, y, kEngW, kEngH);
        Rect(x0, y, x0 + kEngW, y + kEngH, Tint(9, 8, 15, (on ? .85f : .6f) * a));
        const float glow = (on ? .2f : hov ? .1f : .04f) * a;
        g.dl->AddRectFilledMultiColor(g.P(x0, y + kEngH * .4f), g.P(x0 + kEngW, y + kEngH), Col(kCoreGold, 0), Col(kCoreGold, 0), Col(kCoreGold, glow), Col(kCoreGold, glow));
        if (on) LitFrame(x0, y, kEngW, kEngH, Col(Mix(kCoreGold, {255, 255, 255}, .3f), .95f * a));
        else Bezel(x0, y, kEngW, kEngH, Col(kCoreGold, (hov ? .55f : .22f) * a));
        DrawCoreIcon(k, cx, y + 80, std::min(124.f, kEngW + 4), (on || hov ? 1.f : .6f) * a);
        TextMid(bold_, 22, cx, y + 150, on ? Col(kCoreGold, a) : Alpha(C_TEXT, (hov ? 1.f : .75f) * a), kEngines[k].name, .5f);
        char b[24]; sprintf_s(b, "持有 %d", int(CoreCopies(k).size()));
        TextMid(body_, 20, cx, y + 174, Alpha(C_DIM, a), b, .5f);
        if (k == eqEngine) {
            Rect(cx - 36, y - 1, cx + 36, y + 24, Col(Mix({26, 20, 8}, kCoreGold, .22f), .95f * a));
            TextMid(bold_, 20, cx, y + 12, Col(kCoreGold, a), "装备中", .5f);
        }
        if (on) g.dl->AddTriangleFilled(g.P(cx - 9, y + kEngH + 4), g.P(cx + 9, y + kEngH + 4), g.P(cx, y + kEngH + 13), Col(kCoreGold, .85f * a));
    }
    g.dl->PopClipRect();
    if constexpr (kEngLast > 0) {   // more on that side
        const float cy = kEngY + kEngH * .5f;
        const bool hl = Hit(mouse_, x - kEngArrowW, kEngY, kEngArrowW, kEngH), hr = Hit(mouse_, x + w, kEngY, kEngArrowW, kEngH);
        const float la = Clamp01(coreEngOff_), ra = Clamp01(kEngLast - coreEngOff_);
        if (la > 0) Arrow(x - 18, cy, 10, false, Alpha(hl ? C_TEXT : C_GOLD, la * a0));
        if (ra > 0) Arrow(x + w + 18, cy, 10, true, Alpha(hr ? C_TEXT : C_GOLD, ra * a0));
    }
    const float a = a0;
    const EngineDef& en = kEngines[coreEngine_];
    const bool three = en.boon2 && en.bane;   //  少年得志: a second 固有效果 line
    const bool four = three && en.boon3;      //  一掷千金: a third one
    const float step = four ? 26.f : three ? 28.f : 32.f;
    float ey = four ? 475.f : three ? 484.f : 492.f;
    TextMid(body_, 20, x + 4, four ? 447.f : three ? 452.f : 456.f, Alpha(C_DIM, a), "固有效果");
    for (const char* t : {en.boon, en.boon2, en.boon3}) {
        if (!t) continue;
        Diamond(x + 10, ey, 5, Col(kCoreGold, a));
        TextMid(body_, 22, x + 26, ey, Alpha(C_TEXT, a), t);
        ey += step;
    }
    if (en.bane) {
        Diamond(x + 10, ey, 5, Col(kBaneRgb, a));
        TextMid(body_, 22, x + 26, ey, Col(kBaneRgb, a), en.bane);
    }
    Rule(x, four ? 570.f : three ? 560.f : 556.f, w, .6f * a);
    const auto copies = CoreCopies(coreEngine_);
    TextMid(body_, 20, x + 4, four ? 584.f : three ? 580.f : 578.f, Alpha(C_DIM, a), "持有");
    for (int i = 0; i < kCopyRows && coreScroll_ + i < int(copies.size()); ++i) {
        const int idx = copies[coreScroll_ + i];
        const Relic& r = relics_[idx];
        const float ry = kCopyY + i * kCopyRowH, rh = kCopyRowH - 8, cy = ry + rh * .5f;
        const bool focus = (keysOnGrid_ && coreScroll_ + i == coreRow_) || coreHover_ == idx || debugHover_ == idx, worn = idx == eq;
        const bool picked = sellMode_ && idx < int(chosen_.size()) && chosen_[idx];
        const float ra = sellMode_ && !Pickable(idx) ? .55f * a0 : a0;   // 卖出: what can't go, dimmed
        Plate(x, ry, w, rh, .7f * a0);
        if (picked && favPick_) {   //  喜爱 side: as the grid (a gold ring, a gold tick; no wash)
            Outline(x - 3, ry - 3, w + 6, rh + 6, Alpha(C_GOLD, ra), 2);
            Disc(x + w - 28, cy, 14.5f, Tint(14, 10, 22, .9f * ra));
            Disc(x + w - 28, cy, 12, Alpha(C_GOLD, ra));
            Check(x + w - 34, cy, 12, Tint(30, 22, 10, ra));
        } else if (picked) {
            Rect(x, ry, x + w, ry + rh, Tint(120, 30, 20, .32f * ra));
            Outline(x - 1, ry - 1, w + 2, rh + 2, Alpha(C_COST, ra), 2);
            Disc(x + w - 28, cy, 12, Alpha(C_COST, ra));
            Check(x + w - 34, cy, 12, Tint(255, 255, 255, ra));
        }
        if (focus) {
            Bezel(x, ry, w, rh, Col(Mix(kCoreGold, {255, 255, 255}, .3f), (.8f + .15f * std::sin(time_ * 3)) * a0));
        }
        if (worn) Rect(x, ry + 5, x + 3, ry + rh - 5, Col(kCoreGold, ra));
        const bool longTune = r.core == kAscetic && nri::English() && !r.IsBlank();   // 471 px for the 464 px stamina line
        DrawCoreIcon(r.core, x + (longTune ? 34.f : 42.f), cy, longTune ? 56.f : 62.f, ra);
        const float cx = x + (longTune ? 100.f : 110.f), lx = x + (longTune ? 144.f : 160.f), ty = r.IsBlank() ? cy : cy + 14;
        if (!r.IsBlank()) DrawGradeBadge(r.grade, cx, worn ? cy - 13 : cy, ra, 22);
        if (worn) TextMid(bold_, 20, cx, ty, Col(kCoreGold, ra), "装备中", .5f);
        if (!r.IsBlank()) DrawRelicLines(r, lx, ry, kCopyFavX - (longTune ? 24.f : 28.f) - lx, ra, rh);
        else TextMid(body_, 21, lx, cy, Alpha(C_DIM, ra), kEngines[r.core].item);
        if (!r.IsBlank() && !picked) {
            const bool sh = !sellMode_ && Hit(mouse_, kCopyFavX - 24, ry, 48, rh);
            if (r.fav) Star(kCopyFavX, cy, sh ? 10.f : 9.f, Col(kCoreGold, ra));
            else if (!sellMode_ && (focus || sh)) Star(kCopyFavX, cy, 9, Alpha(sh ? C_TEXT : C_DIM, .8f * a0));
        }
    }
    if (int(copies.size()) > kCopyRows) {
        const float sx = x + w + 14, h = kCopyRows * kCopyRowH - 8;
        Rect(sx, kCopyY, sx + 4, kCopyY + h, Tint(60, 56, 80, .7f * a));
        const float th = std::max(28.f, h * kCopyRows / copies.size()), t0 = (h - th) * coreScroll_ / std::max(1, int(copies.size()) - kCopyRows);
        Rect(sx - 1, kCopyY + t0, sx + 5, kCopyY + t0 + th, Alpha(C_GOLD, .85f * a));
    }
}

// 筛选
void RelicUI::DrawFilter(float a) {
    if (filterT_ <= 0) return;
    const float k = Ease(filterT_) * a;
    const Nudge rise(0, 18 * (1 - Ease(filterT_)));
    Rect(kPickX - 14, kPickY - 14, kPickX + kPickW + 14, kPickY + kPickH + 14, Tint(4, 4, 12, .82f * k));
    MistPanel(kPickX, kPickY, kPickW, kPickH, k, {170, 140, 255}, time_, 2.9f);
    Text(bold_, 28, kPickX + 28, kPickY + 18, Alpha(C_TEXT, k), "筛选");
    const std::string cnt = "符合条件的遗物　" + Num(int(shown_.size()));
    Text(body_, 21, kPickX + kPickW - 28, kPickY + 26, Alpha(C_DIM, k), cnt.c_str(), 1);
    Rule(kPickX + 28, kPickY + 72, kPickW - 56, .6f * k);
    const bool keys = padHints_ || !Hit(mouse_, kPickX, kPickY, kPickW, kPickH);
    for (int row = 0; row < kFRows; ++row) {
        const float y = kFRowY + row * kFRowH, cy = y + kFRowH * .5f;
        const bool focus = keys && row == filterRow_;
        if (focus) Cursor(kPickX + 16, y + 4, kPickW - 32, kFRowH - 8, Tint(170, 140, 255, .4f * k), 50);
        TextMid(bold_, 21, kPickX + 36, cy, Alpha(row >= 3 ? C_GOLD : C_DIM, k), kFRowName[row]);
        const auto opts = FilterOpts(filter_, row, tab_, body_);
        for (int c = 0; c < int(opts.size()); ++c) {
            const Opt& o = opts[c];
            const float oy = y + 12, oh = kFRowH - 24;
            const bool hov = Hit(mouse_, o.x, oy, o.w, oh), cur = focus && c == filterCol_;
            const bool xKey = row >= 3 && o.on && focus && filterCol_ == 1;   //  词条's ×, under the keys
            FogChip(o.x, oy, o.w, oh, o.on, hov, k);
            if (cur) Bezel(o.x, oy, o.w, oh, Tint(236, 232, 222, .9f * k));
            if (xKey) Bezel(o.x + o.w - 44, oy + 4, 40, oh - 8, Tint(236, 232, 222, .9f * k));
            float tx = o.x + 19;
            if (o.color >= 0) { Diamond(o.x + 20, cy, 6, Col(kColorRgb[o.color], k)); tx = o.x + 34; }
            if (row >= 3) {   //  词条: as 自动标记's row (the first line, 等 N 项, 至少 N 条)
                std::string more, need;
                if (filter_.lines.size() > 1) { char b[32]; sprintf_s(b, "等 %d 项", int(filter_.lines.size())); more = b; }
                if (o.on && Need(0) > 1) { char b[32]; sprintf_s(b, "至少 %d 条", Need(0)); need = b; }
                const float mw = more.empty() ? 0 : TextW(body_, 20, more.c_str()) + 14, nw = need.empty() ? 0 : TextW(body_, 20, need.c_str()) + 14;
                const std::string s = Clip(body_, 21, o.label.c_str(), o.w - 80 - mw - nw);
                TextMid(body_, 21, tx, cy, Alpha(o.on ? C_TEXT : C_DIM, k), s.c_str());
                if (!more.empty()) TextMid(body_, 20, o.x + o.w - 56 - nw, cy, Alpha(C_DIM, k), more.c_str(), 1);
                if (!need.empty()) TextMid(body_, 20, o.x + o.w - 56, cy, Alpha(C_GOLD, k), need.c_str(), 1);
                if (o.on) {
                    const float xx = o.x + o.w - 22;
                    const ImU32 xc = Alpha(xKey || (hov && mouse_.x > o.x + o.w - 44) ? C_TEXT : C_DIM, k);
                    Line(xx - 5, cy - 5, xx + 5, cy + 5, xc, 1.5f);
                    Line(xx - 5, cy + 5, xx + 5, cy - 5, xc, 1.5f);
                } else Arrow(o.x + o.w - 22, cy, 6, true, Alpha(C_DIM, k));
            } else if (row == 1 && c > 0) TextMid(bold_, 21, o.x + o.w * .5f, cy, o.on ? Col(GradeRgb(c), k) : Col(GradeRgb(c), (hov ? .9f : .6f) * k), o.label.c_str(), .5f);
            else TextMid(body_, 21, tx, cy, Alpha(o.on ? C_TEXT : (hov ? C_TEXT : C_DIM), k), o.label.c_str());
        }
    }
    {   //  the lines picked, under the 词条 row
        const auto& v = filter_.lines;
        const float x0 = kFOptX + 19, y0 = kFRowY + kFRows * kFRowH + 6, step = 36;
        const int room = int((kPickY + kPickH - 96 - y0) / step), n = int(v.size());
        for (int i = 0; i < n && i < room; ++i) {
            const float cy = y0 + i * step + step * .5f;
            if (i == room - 1 && n > room) { char b[32]; sprintf_s(b, "等 %d 项", n - i); TextMid(body_, 20, x0, cy, Alpha(C_DIM, k), b); break; }
            const Effect& f = kEffects[v[i]];
            const bool must = Holds(filter_.must, v[i]);   //  必须: gold, 必须 at the right
            const float rx = kPickX + kPickW - 40;
            Diamond(x0 + 4, cy, 5, Col(kColorRgb[f.colour >= 0 && f.colour < 4 ? f.colour : 4], .9f * k));
            TextMid(body_, 20, x0 + 20, cy, Alpha(must ? C_GOLD : C_DIM, k), Clip(body_, 20, f.text, rx - (must ? 70 : 0) - 20 - x0).c_str());
            if (must) TextMid(body_, 20, rx, cy, Alpha(C_GOLD, k), "必须", 1);
        }
    }
    const float by = kPickY + kPickH - 76, okX = kPickX + kPickW - 28 - 150, resetX = okX - 166;
    const bool rowB = keys && filterRow_ == kFRows;
    Button(bold_, resetX, by, 150, 52, "重置", mouse_, k, C_GOLD, rowB && filterCol_ == 0);
    Button(bold_, okX, by, 150, 52, "确定", mouse_, k, C_GOLD, rowB && filterCol_ == 1);
}

/// the line lists: 筛选's 词条, 抽取's 自动喜爱 / 自动卖出 (tick boxes, how many relics each line would leave)
void RelicUI::DrawPick(float a) {
    if (condPick_ >= 0) pickLast_ = condPick_;
    if (pickT_ <= 0) return;
    const float k = Ease(pickT_) * a;
    const Nudge rise(0, 18 * (1 - Ease(pickT_)));
    const int ck = pickLast_;
    const bool autoK = ck == 3 || ck == 4;   // 抽取's 自动标记 喜爱 / 卖出
    const bool banK = ck == kBanPick;        //  抽取's 排除
    PickLayoutFor(ck, &star_);
    Rect(kPickX - 14, kPickY - 14, kPickX + kPickW + 14, kPickY + kPickH + 14, Tint(4, 4, 12, .86f * k));
    MistPanel(kPickX, kPickY, kPickW, kPickH, k, {170, 140, 255}, time_, 2.3f);
    const std::vector<int> count = PickCounts(ck);   // shared with the input (按持有排序)
    Text(bold_, 28, kPickX + 28, kPickY + 18, Alpha(C_TEXT, k), banK ? "排除" : autoK ? (ck == 3 ? "自动喜爱" : "自动卖出") : "词条");
    {   //  颜色 / 类别 (as on 图鉴)
        auto chip = [&](float x, float cy, float w, bool on) {
            const bool hov = Hit(mouse_, x, cy - 18, w, 36);
            FogChip(x, cy - 18, w, 36, on, hov, k);
            return Alpha(on || hov ? C_TEXT : C_DIM, k);
        };
        for (int c = -1; c < 4; ++c) {
            float x, w; PickColourChip(c, &x, &w);
            const ImU32 tc = chip(x, PickColourY(), w, pickColour_ == c);
            if (c < 0) TextMid(body_, 20, x + w * .5f, PickColourY(), tc, "任意", .5f);
            else { Diamond(x + 17, PickColourY(), 6, Col(kColorRgb[c], k)); TextMid(body_, 20, x + 31, PickColourY(), tc, kColorWord[c]); }
        }
        for (int i = 0; i < 6; ++i) {
            float w; const float x = PickGroupChip(body_, i, &w);
            const ImU32 tc = chip(x, PickGroupY(), w, pickGroup_ == kPickGroup[i]);
            TextMid(body_, 20, x + w * .5f, PickGroupY(), tc, kPickGroup[i] < 0 ? "全部" : kGroupHead[kPickGroup[i]], .5f);
        }
        TextMid(body_, 20, kPickX + kPickW - 40, PickGroupY(), Alpha(C_DIM, k), "持有", 1);
        if (autoK) {   //  组合: 组合一 … ＋ (the one edited lit, its × while there are two or more)
            const int ak = ck - 3, n = int(auto_[ak].size()), at = autoAt_[ak];
            const float cy = kPickComboY;
            for (int j = 0; j <= n && j < kCombos; ++j) {
                float w; const float x = PickComboChip(body_, j, n, at, &w);
                const ImU32 tc = chip(x, cy, w, j == at);
                if (j == n) {   // ＋
                    const float px = x + w * .5f;
                    Line(px - 7, cy, px + 7, cy, tc, 1.5f);
                    Line(px, cy - 7, px, cy + 7, tc, 1.5f);
                    continue;
                }
                const bool empty = auto_[ak][j].lines.empty();
                TextMid(body_, 20, x + 18, cy, empty && j != at ? Alpha(C_DIM, .6f * k) : tc, kComboName[j]);
                if (j == at && n > 1) {
                    const bool xh = Hit(mouse_, x + w - kComboX - 6, cy - 18, kComboX + 6, 36);
                    const float xx = x + w - kComboX * .5f - 6;
                    Line(xx - 4, cy - 4, xx + 4, cy + 4, Alpha(xh ? C_TEXT : C_DIM, k), 1.5f);
                    Line(xx - 4, cy + 4, xx + 4, cy - 4, Alpha(xh ? C_TEXT : C_DIM, k), 1.5f);
                }
            }
        }
    }
    if (banK) {   //  排除: how many of kBanMax, what they add to each 抽取
        const float cy = PickColourY(), rx = kPickX + kPickW - 40;
        const int n = int(ban_.size());
        const std::string cnt = Num(n) + " / " + Num(relic_api::kBanMax);
        TextMid(bold_, 22, rx, cy, Alpha(n ? C_GOLD : C_DIM, k), cnt.c_str(), 1);
        if (const int paid = BanPaid()) {
            char cost[32]; sprintf_s(cost, "暗痕 +%d", relic_api::kBanMurk * paid);
            TextMid(body_, 20, rx - TextW(bold_, 22, cnt.c_str()) - 18, cy, Alpha(C_COST, k), cost, 1);
        }
    } else {   //  至少 N 条
        const int n = Need(ck), hi = NeedMax(ck);
        float lx, rx, cy; PickNeedBox(body_, &lx, &rx, &cy);
        const bool lOn = n > 1, rOn = n < hi, live = hi > 1;
        const bool lh = lOn && Hit(mouse_, lx - 20, cy - 20, 40, 40), rh = rOn && Hit(mouse_, rx - 20, cy - 20, 40, 40);
        TextMid(body_, 20, lx - 26, cy, Alpha(C_DIM, k), "至少", 1);
        Arrow(lx, cy, 7, false, Alpha(lh ? C_TEXT : C_GOLD, (lOn ? .9f : .25f) * k));
        Arrow(rx, cy, 7, true, Alpha(rh ? C_TEXT : C_GOLD, (rOn ? .9f : .25f) * k));
        TextMid(bold_, 22, (lx + rx) * .5f, cy, Alpha(live ? (n > 1 ? C_GOLD : C_TEXT) : C_DIM, k), Num(n).c_str(), .5f);
        TextMid(body_, 20, rx + 20, cy, Alpha(C_DIM, k), "条");
    }
    {   // 按持有排序
        float sx, sw; PickSortBox(body_, &sx, &sw);
        const float cy = kPickY + 36, bs = 20;
        const bool hov = Hit(mouse_, sx - 8, kPickY + 14, sw + 16, 44);
        Outline(sx, cy - bs * .5f, bs, bs, pickByHeld_ ? Alpha(C_GOLD, k) : Tint(185, 160, 255, (hov ? .7f : .4f) * k), pickByHeld_ ? 1.5f : 1);
        if (pickByHeld_) Check(sx + 3, cy, 14, Alpha(C_GOLD, k));
        TextMid(body_, 21, sx + bs + 10, cy, Alpha(pickByHeld_ || hov ? C_TEXT : C_DIM, k), "按持有排序");
    }
    {   //  搜索
        float qx, qw; PickSearchBox(body_, &qx, &qw);
        DrawSearchBox(qx, kSearchY, qw, kSearchH, pickQuery_, pickTyping_ && condPick_ >= 0, k);
    }
    const auto words = QueryWords(pickQuery_);
    const auto rows = PickRows(HeldCounts(), ck >= 3, pickByHeld_ ? &count : nullptr, pickQuery_, pickColour_, pickGroup_);
    if (rows.empty()) TextMid(body_, 22, kPickX + kPickW * .5f, PickListY() + 60, Alpha(C_DIM, k), "没有符合的词条", .5f);
    const int visible = PickVisible();
    const auto& mine = PickList(ck);
    for (int i = 0; i < visible && pickScroll_ + i < int(rows.size()); ++i) {
        const PickRow& pr = rows[pickScroll_ + i];
        const float y = PickListY() + i * kPickRowH, cy = y + kPickRowH * .5f;
        if (pr.header == kStarHead) {   //  收藏
            Star(kPickX + 34, cy + 3, 8, Col(kCoreGold, k));
            TextMid(bold_, 21, kPickX + 48, cy + 4, Col(kCoreGold, k), "收藏");
            const float hw = TextW(bold_, 21, "收藏");
            Rule(kPickX + 48 + hw + 16, cy + 4, kPickW - 140 - hw, .5f * k);
            continue;
        }
        if (pr.header >= 0) {
            Diamond(kPickX + 34, cy + 4, 5, Col(kGroupRgb[pr.header], k));
            TextMid(bold_, 21, kPickX + 48, cy + 4, Col(kGroupRgb[pr.header], k), kGroupHead[pr.header]);
            const float hw = TextW(bold_, 21, kGroupHead[pr.header]);
            Rule(kPickX + 48 + hw + 16, cy + 4, kPickW - 140 - hw, .5f * k);
            continue;
        }
        const bool focus = pickScroll_ + i == pickRow_;
        if (focus) Cursor(kPickX + 20, y + 2, kPickW - 40, kPickRowH - 4, Tint(170, 140, 255, .7f * k), 50);
        if (pr.effect == -2) { TextMid(body_, 22, kPickX + 48, cy, Alpha(focus ? C_TEXT : C_DIM, k), banK ? "不排除" : "不设条件"); continue; }
        if (pr.effect == -3) {   //  全选: ticked when every line shown is, a bar when some are
            int can = 0, in = 0;
            for (const PickRow& r : rows) if (r.effect >= 0 && !(autoK && AutoHolds(4 - ck, r.effect))) { ++can; in += Holds(mine, r.effect); }
            const bool all = can && in == can;
            const float bx = kPickX + 44, bs = 20;
            Outline(bx, cy - bs * .5f, bs, bs, in ? Alpha(C_GOLD, k) : Tint(185, 160, 255, .45f * k), in ? 1.5f : 1);
            if (all) Check(bx + 3, cy, 14, Alpha(C_GOLD, k));
            else if (in) Rect(bx + 5, cy - 1.5f, bx + bs - 5, cy + 1.5f, Alpha(C_GOLD, k));
            TextMid(body_, 22, kPickX + 86, cy, Alpha(focus || in ? C_TEXT : C_DIM, k), "全选");
            continue;
        }
        const bool cur = Holds(mine, pr.effect), theirs = (autoK && AutoHolds(4 - ck, pr.effect)) || (banK && !cur && !BanFits(pr.effect));
        const ImU32 on = banK ? C_COST : C_GOLD;   //  排除: ticked in the cost colour; one its caps leave no room for, dim
        {   // its tick box
            const float bx = kPickX + 44, bs = 20;
            Outline(bx, cy - bs * .5f, bs, bs, cur ? Alpha(on, k) : Tint(185, 160, 255, (theirs ? .15f : .45f) * k), cur ? 1.5f : 1);
            if (cur) Check(bx + 3, cy, 14, Alpha(on, k));
        }
        const Effect& f = kEffects[pr.effect];
        //  必须: lit when on; off, only on the line under the keys / the mouse (全选: not a column of them)
        const bool rowHov = Hit(mouse_, kPickX + 20, y, kPickW - 40, kPickRowH);
        const bool mOn = !banK && cur && Holds(PickMust(ck), pr.effect);
        const bool must = !banK && !theirs && (mOn || focus || rowHov);
        //  收藏: lit when starred; off, only on the line under the keys / the mouse
        const bool starred = Holds(star_, pr.effect), starShown = starred || focus || rowHov;
        if (starShown) {
            const bool sHov = rowHov && StarHit(mouse_, cy);
            if (starred) Star(kStarCx, cy, sHov ? kStarR + 1 : kStarR, Col(kCoreGold, k));
            else Star(kStarCx, cy, kStarR, Alpha(sHov ? C_TEXT : C_DIM, (sHov ? 1.f : .7f) * k));
        }
        const std::string text = must ? Clip(body_, 22, f.text, kMustX - 16 - (kPickX + 100))
                               : starShown ? Clip(body_, 22, f.text, kStarCx - kStarR - 16 - (kPickX + 100)) : std::string(f.text);
        if (must) {
            const bool mHov = rowHov && MustChipHit(mouse_, cy);
            if (mOn || mHov) FogChip(kMustX, cy - kMustH * .5f, kMustW, kMustH, mOn, mHov, k);
            if (mOn) Outline(kMustX, cy - kMustH * .5f, kMustW, kMustH, Alpha(C_GOLD, .9f * k), 1.5f);
            TextMid(mOn ? bold_ : body_, 20, kMustX + kMustW * .5f, cy, Alpha(mOn ? C_GOLD : mHov ? C_TEXT : C_DIM, (mOn || mHov ? 1.f : cur ? .8f : .55f) * k), "必须", .5f);
        }
        Diamond(kPickX + 86, cy, 5, Col(kColorRgb[f.colour >= 0 && f.colour < 4 ? f.colour : 4], (theirs ? .4f : .95f) * k));   //  its colour (a number: none)
        QueryText(body_, 22, kPickX + 100, cy, text.c_str(), words, Alpha(theirs ? C_DIM : cur ? on : LineCol(pr.effect, focus ? C_TEXT : Col({214, 208, 194}, 1), 1), k),
                  Alpha(cur ? C_TEXT : C_GOLD, (theirs ? .6f : 1.f) * k));   //  搜索: the words found, lit
        const std::string v = theirs && autoK ? (ck == 3 ? "卖出" : "喜爱") : Num(count[pr.effect]);
        TextMid(body_, 21, kPickX + kPickW - 40, cy, Alpha(C_DIM, k), v.c_str(), 1);
    }
    if (int(rows.size()) > visible) {
        const float x = kPickX + kPickW - 14, y0 = PickListY(), h = visible * kPickRowH;
        Rect(x, y0, x + 3, y0 + h, Tint(60, 56, 80, .7f * k));
        const float f0 = float(pickScroll_) / rows.size(), f1 = float(pickScroll_ + visible) / rows.size();
        Rect(x, y0 + h * f0, x + 3, y0 + h * std::min(1.f, f1), Alpha(C_GOLD, .85f * k));
    }
}

// 卖出 (CL_Dialogues 136005)
void RelicUI::DrawConfirm(float a) {
    if (confirmT_ <= 0) return;
    const float k = Ease(confirmT_) * a;
    Rect(0, 0, kW, kH, Tint(2, 2, 8, .55f * k));
    const Nudge rise(0, 14 * (1 - Ease(confirmT_)));
    MistPanel(kDlgX, kDlgY, kDlgW, kDlgH, k, {200, 120, 110}, time_, .7f);
    int n = 0, paid = 0;
    for (int i = 0; i < int(relics_.size()); ++i) if (i < int(chosen_.size()) && chosen_[i]) { ++n; paid += !relics_[i].made; }
    char l1[96], l2[96];
    sprintf_s(l1, "将以总共%s暗痕，", Num(paid * SellPrice()).c_str());
    sprintf_s(l2, "卖出所选择的 %d 件遗物。", n);
    TextMid(body_, 24, 960, kDlgY + 62, Alpha(C_TEXT, k), l1, .5f);
    TextMid(body_, 24, 960, kDlgY + 100, Alpha(C_TEXT, k), l2, .5f);
    TextMid(body_, 24, 960, kDlgY + 138, Alpha(C_TEXT, k), "您确定吗？", .5f);
    const int hiG = std::max(2, unlocked_ - 1);
    int hiN = 0;
    for (int i = 0; i < int(relics_.size()); ++i) if (i < int(chosen_.size()) && chosen_[i] && !relics_[i].IsCore() && relics_[i].grade >= hiG) ++hiN;   // a 核心遗物's grade = its 调律
    if (hiN) {
        char l3[96]; sprintf_s(l3, "含品阶 %s 以上的遗物 %d 件", kGradeName[hiG], hiN);
        TextMid(body_, 22, 960, kDlgY + 180, Alpha(C_COST, k), l3, .5f);
    }
    const float by = kDlgY + kDlgH - 82;
    Button(bold_, 960 - 180, by, 170, 52, "卖出", mouse_, k, C_COST, gConfirmFocus == 0, GSell);
    Button(bold_, 960 + 10, by, 170, 52, "取消", mouse_, k, C_GOLD, gConfirmFocus == 1);
}

// 兑换: the count between two arrows, what it brings, 兑换 / 取消
void RelicUI::DrawSigil(float a) {
    if (sigilT_ <= 0) return;
    const float k = Ease(sigilT_) * a, y0 = kSigDlgY, cy = y0 + 126, by = y0 + kSigDlgH - 82;
    Rect(0, 0, kW, kH, Tint(2, 2, 8, .55f * k));
    const Nudge rise(0, 14 * (1 - Ease(sigilT_)));
    MistPanel(kDlgX, y0, kDlgW, kSigDlgH, k, {220, 190, 120}, time_, .3f);
    TextMid(bold_, 26, 960, y0 + 56, Alpha(C_TEXT, k), "兑换为王之证", .5f);
    const int hi = std::max(1, SigilMax());
    const bool lOn = sigilN_ > 1, rOn = sigilN_ < hi;
    const bool lh = lOn && Hit(mouse_, 960 - 150, cy - 24, 48, 48), rh = rOn && Hit(mouse_, 960 + 102, cy - 24, 48, 48);
    Arrow(960 - 126, cy, 10, false, Alpha(lh ? C_TEXT : lOn ? C_GOLD : C_DIM, (lOn ? 1 : .35f) * k));
    Arrow(960 + 126, cy, 10, true, Alpha(rh ? C_TEXT : rOn ? C_GOLD : C_DIM, (rOn ? 1 : .35f) * k));
    TextMid(bold_, 40, 960, cy, Alpha(C_TEXT, k), Num(sigilN_).c_str(), .5f);
    char b[64];
    sprintf_s(b, "持有 %s", Num(std::max(0, sigils_)).c_str());
    TextMid(body_, 20, 960, cy + 42, Alpha(C_DIM, k), b, .5f);
    sprintf_s(b, "暗痕 +%s", Num(sigilN_ * relic_api::kSigilMurk).c_str());
    TextMid(bold_, 24, 960, y0 + 214, Alpha(C_GOLD, k), b, .5f);
    Button(bold_, 960 - 180, by, 170, 52, "兑换", mouse_, k, C_GOLD, padHints_);
    Button(bold_, 960 + 10, by, 170, 52, "取消", mouse_, k, C_GOLD);
}

void RelicUI::DrawRecast(float a) {
    if (recastT_ <= 0) return;
    const int idx = IndexOf(relics_, recastUid_);
    const RcLayout L = idx >= 0 ? RecastLayout(relics_[idx]) : RcLayout{};
    if (!L.n) return;
    const float k = Ease(recastT_) * a;
    Rect(0, 0, kW, kH, Tint(2, 2, 8, .55f * k));
    const Nudge rise(0, 14 * (1 - Ease(recastT_)));
    MistPanel(kDlgX, L.top, kDlgW, L.h, k, {220, 190, 120}, time_, .3f);
    RecastGlyph(960 - TextW(bold_, 26, "重铸") * .5f - 24, L.top + 56, 10, Col(kCoreGold, k), 2);
    TextMid(bold_, 26, 960, L.top + 56, Alpha(C_TEXT, k), "重铸", .5f);
    bool changed = false;
    for (int gi = 0; gi < L.n; ++gi) {
        const RcGroup& gr = L.gr[gi];
        const int pick = recastPick_[gr.slot] >= 0 ? std::min(recastPick_[gr.slot], gr.nvar - 1) : gr.cur;
        changed |= pick != gr.cur;
        const int e = gLineBase[gr.line] + pick;
        if (gi > 0) Rule(kDlgX + 60, gr.y - 14, kDlgW - 120, .6f * k);
        TextMid(body_, 22, 960, gr.y + 22, LineCol(e, Alpha(C_TEXT, k), k), Clip(body_, 22, kEffects[e].text, kDlgW - 80).c_str(), .5f);
        for (int v = 0; v < gr.nvar; ++v) {
            const float x = RcChipX(v), y = RcChipY(gr, v), cy = y + kRcChipH * .5f;
            const bool on = v == pick, hov = Hit(mouse_, x, y, kRcChipW, kRcChipH);
            FogChip(x, y, kRcChipW, kRcChipH, on, hov, k);
            if (v == gr.cur && !on) Corners(x + 2, y + 2, kRcChipW - 4, kRcChipH - 4, 9, Alpha(C_GOLD, .75f * k), 1.6f);   // what it is now
            if (on && L.n > 1 && gi == recastFocus_ && padHints_) FocusFrame(x, y, kRcChipW, kRcChipH, time_, .8f * k);
            TextMid(body_, 21, x + kRcChipW * .5f, cy, Alpha(on ? C_TEXT : hov ? C_TEXT : C_DIM, k), Clip(body_, 21, RcLabel(gr.line, v), kRcChipW - 20).c_str(), .5f);
        }
        if (const char* mem = RcMembers(RcLabel(gr.line, pick)))
            TextMid(body_, 20, 960, RcChipsEnd(gr) + 28, Alpha(C_DIM, k), Clip(body_, 20, mem, kDlgW - 80).c_str(), .5f);
    }
    TextMid(body_, 20, 960, L.by - 22, Alpha(C_DIM, .85f * k), "仅限一次", .5f);
    Button(bold_, 960 - 180, L.by, 170, 52, "重铸", mouse_, k, changed ? C_GOLD : C_DIM, padHints_ && changed);
    Button(bold_, 960 + 10, L.by, 170, 52, "取消", mouse_, k, C_GOLD);
}

// ============================================================ 词条: every line, its number at each 品阶, how copies
// stack, what it does, how many the player holds; the 核心遗物 engines with their 调律. A line under the mouse anywhere
// shows its card; 详情 (I / R3) walks the detail box's lines with the keys, the same card beside each.
namespace {
constexpr int kLineGroups = 7;
constexpr int kLineGroup[kLineGroups] = {-1, 4, 0, 1, 2, 3, 5};   // 全部 特色 攻击力 减伤率 能力值 其他 核心遗物
constexpr float kLnX = kLeftX, kLnW = kLeftW, kLnColourY = 196, kLnGroupY = 246, kLnListY = 284, kLnRowH = 46;
constexpr int kLnRows = 14;
constexpr float kLdX = kListX, kLdY = 178, kLdW = kListW, kLdH = 812;
constexpr float kHoldW = 160, kHoldH = 52, kHoldX = kLdX + kLdW - 48 - kHoldW, kHoldY = kLdY + kLdH - 40 - kHoldH;
constexpr float kTipW = 520, kTipPad = 32;
const char* LineGroupName(int g) { return g < 0 ? "全部" : g == 5 ? "核心遗物" : kGroupHead[g]; }
float LineGroupChip(ImFont* body, int i, float* w) {   // returns x
    float x = kLnX;
    for (int j = 0; j <= i; ++j) {
        *w = TextW(body, 20, LineGroupName(kLineGroup[j])) + 36;
        if (j < i) x += *w + 14;
    }
    return x;
}
void LineColourChip(int c, float* x, float* w) { *x = kLnX + (c < 0 ? 0 : 70 + 14 + c * 106); *w = c < 0 ? 70.f : 92.f; }
//  收藏: a line's star, left of 持有 (as the line list's)
constexpr float kLnStarCx = kLnX + kLnW - 44 - 66;
bool LnStarHit(ImVec2 m, float cy) { return Hit(m, kLnStarCx - 20, cy - 20, 40, 40); }
struct LnRow { int e; int head; };   // e > 0 a line, e <= -10 the engine -10 - e; head >= 0 a title (kGroupHead, 5 核心遗物, 6 不再出现, 7 收藏)
constexpr int kLnStarHead = 7;
const char* LnHead(int h) { return h == 5 ? "核心遗物" : h == 6 ? "不再出现" : h == kLnStarHead ? "收藏" : kGroupHead[h]; }
// what a 抽取 can roll (a colour: only its 特色, the numbers come on any colour), the engines, then lines no longer
// drawn that the player still holds
// q (搜索): only what has every word of it (an engine: its name, relic, 固有效果 or cost)
constexpr float kLnQX = kLnX + 540, kLnQW = kLnW - 540, kLnQY = kLnColourY - 20, kLnQH = 40;   // the box, right of the colours
bool EngineHit(int k, const std::vector<std::string>& words) {
    const EngineDef& d = kEngines[k];
    const std::string all = std::string(d.name) + "\n" + d.item + "\n" + d.boon + "\n" + (d.bane ? d.bane : "") + "\n" + (d.boon2 ? d.boon2 : "") + "\n" + (d.boon3 ? d.boon3 : "");
    return QueryHit(all.c_str(), words);
}
//  收藏 (star: the line list's): the starred lines it shows go first in a group of their own, not again in theirs
std::vector<LnRow> LineRows(int colour, int only, const std::vector<int>& held, const std::string& q = {}, const std::vector<int>* star = nullptr) {
    std::vector<LnRow> rows;
    const Group order[5] = {Group::Func, Group::Attack, Group::Defense, Group::Stats, Group::Other};
    const int head[5] = {4, 0, 1, 2, 3};
    const auto words = QueryWords(q);
    auto fits = [&](const Effect& f) { return (colour < 0 || f.slot != 0 || f.colour == colour) && QueryHit(f.text, words); };
    auto starred = [&](int e) { return star && std::find(star->begin(), star->end(), e) != star->end(); };
    auto inGroup = [&](int e, int k) { const Effect& f = kEffects[e]; return f.pool && f.kind != Kind::Tune && GroupOf(f.kind) == order[k] && fits(f); };
    auto gone = [&](int e) { const Effect& f = kEffects[e]; return e < int(held.size()) && !f.pool && f.custom < 0 && f.kind != Kind::Tune && held[e] > 0 && fits(f); };
    if (star && !star->empty()) {
        const size_t at = rows.size();
        rows.push_back({-1, kLnStarHead});
        for (int k = 0; k < 5; ++k) {
            if (only >= 0 && head[k] != only) continue;
            for (int e = 1; e < eCount; ++e) if (starred(e) && inGroup(e, k)) rows.push_back({e, -1});
        }
        if (only < 0) for (int e = 1; e < eCount; ++e) if (starred(e) && gone(e)) rows.push_back({e, -1});
        if (rows.size() == at + 1) rows.pop_back();
    }
    for (int k = 0; k < 5; ++k) {
        if (only >= 0 && head[k] != only) continue;
        const size_t at = rows.size();
        rows.push_back({-1, head[k]});
        for (int e = 1; e < eCount; ++e) if (inGroup(e, k) && !starred(e)) rows.push_back({e, -1});
        if (rows.size() == at + 1) rows.pop_back();
    }
    if ((only < 0 && colour < 0) || only == 5) {
        const size_t at = rows.size();
        rows.push_back({-1, 5});
        for (int k = 0; k < kEngineCount; ++k) if (EngineHit(k, words)) rows.push_back({-10 - k, -1});
        if (rows.size() == at + 1) rows.pop_back();
    }
    if (only < 0) {
        const size_t at = rows.size();
        rows.push_back({-1, 6});
        for (int e = 1; e < eCount; ++e) if (gone(e) && !starred(e)) rows.push_back({e, -1});
        if (rows.size() == at + 1) rows.pop_back();
    }
    return rows;
}
// a 调律 with its range ("获得的卢恩增加　+3～8%")
std::string TuneRange(const relic_cat_ui::Tune& t) {
    auto num = [](float v) { char b[16]; snprintf(b, sizeof b, "%g", double(std::round(v * 10) / 10)); return std::string(b); };
    const std::string u = t.unit;
    std::string r = num(t.lo);
    if (t.hi != t.lo) r += "～" + num(t.hi);
    if (u == "N") { std::string s = t.text; const size_t n = s.find('N'); if (n != std::string::npos) s.replace(n, 1, r); return s; }
    std::string v;
    if (u == "%") v = std::string(strstr(t.text, "减少") ? "-" : "+") + r + "%";
    else if (u == "%/层") v = "+" + r + "%/层";
    else if (u == "级") v = "+" + r + " 级";
    else if (u == "个") v = r + " 个";
    else v = r;
    return std::string(t.text) + "　" + v;
}
}  // namespace

std::vector<int> RelicUI::HeldCounts() const {   // relics holding each line (a relic counts once)
    std::vector<int> n(size_t(eCount), 0);
    for (const Relic& r : relics_) {
        if (r.IsCore()) continue;
        const int l[3] = {r.func, r.val[0], r.val[1]};
        for (int i = 0; i < 3; ++i)
            if (l[i] > 0 && l[i] < eCount && (i == 0 || l[i] != l[0]) && (i < 2 || l[2] != l[1])) ++n[size_t(l[i])];
    }
    return n;
}
void RelicUI::LinesReset() {
    const auto rows = LineRows(poolColour_, poolGroup_, HeldCounts(), lineQuery_, &star_);
    lineScroll_ = 0; lineRow_ = -1; lineHover_ = -1;
    for (int i = 0; i < int(rows.size()); ++i) if (rows[i].head < 0) { lineRow_ = i; break; }
}
void RelicUI::DebugLineRow(int k) {
    LinesReset();
    const auto rows = LineRows(poolColour_, poolGroup_, HeldCounts(), lineQuery_, &star_);
    for (int i = 0, n = 0; i < int(rows.size()); ++i) if (rows[i].head < 0 && n++ == k) { lineRow_ = i; break; }
    lineScroll_ = std::clamp(lineRow_ - kLnRows / 2, 0, std::max(0, int(rows.size()) - kLnRows));
}
// 词条 → 装备: the grid narrowed to the relics with this line (an engine: its 核心遗物 view)
void RelicUI::ShowHolders(int e) {
    SwitchTab(0);
    if (e <= -10) { socket_ = kCore; coreEngine_ = -10 - e; coreRow_ = 0; coreScroll_ = 0; keysOnGrid_ = true; CoreEngineInView(true); Refresh(); return; }
    filter_ = Filter{}; filter_.lines = {e}; scroll_ = 0; socket_ = -1;
    Refresh();
    sel_ = shown_.empty() ? -1 : shown_[0];
    keysOnGrid_ = true;
}
void RelicUI::InputLines(const UiInput& in0, ImVec2 m) {
    //  搜索: as the 条件 line list's (a click in the box, or ↑ from the top line; Esc stops; a pad ends it)
    UiInput in = in0;
    if (lineTyping_ && in0.padActive) lineTyping_ = false;
    if (in0.click && Hit(m, kLnQX, kLnQY, kLnQW, kLnQH)) {
        if (!lineQuery_.empty() && m.x >= kLnQX + kLnQW - kSearchClear) { lineQuery_.clear(); LinesReset(); Emit(AbyssUiCue::Cancel); }
        else if (!lineTyping_) Emit(AbyssUiCue::Navigate);
        lineTyping_ = true;
        return;
    }
    if (lineTyping_) {
        if (TypeInto(in0, lineQuery_, lineTyping_, in)) LinesReset();
        if (!lineTyping_) return;
    } else if (in0.arrowUp && !in0.padActive) {
        const auto rows = LineRows(poolColour_, poolGroup_, HeldCounts(), lineQuery_, &star_);
        int top = int(rows.size());
        for (int i = 0; i < int(rows.size()); ++i) if (rows[i].head < 0) { top = i; break; }
        if (lineRow_ <= top) { lineTyping_ = true; Emit(AbyssUiCue::Navigate); return; }
    }
    const auto held = HeldCounts();
    int gi = 0;
    for (int i = 0; i < kLineGroups; ++i) if (kLineGroup[i] == poolGroup_) gi = i;
    int c = poolColour_, gg = gi;
    if (in.click) {
        for (int j = -1; j < 4; ++j) { float x, w; LineColourChip(j, &x, &w); if (Hit(m, x, kLnColourY - 18, w, 36)) c = j; }
        for (int i = 0; i < kLineGroups; ++i) { float w; const float x = LineGroupChip(body_, i, &w); if (Hit(m, x, kLnGroupY - 18, w, 36)) gg = i; }
    }
    if (in.coarseLeft || in.coarseRight) c = (c + 1 + (in.coarseRight ? 1 : -1) + 5) % 5 - 1;
    if (in.left || in.right) gg = (gg + (in.right ? 1 : -1) + kLineGroups) % kLineGroups;
    if (c != poolColour_ || gg != gi) { poolColour_ = c; poolGroup_ = kLineGroup[gg]; LinesReset(); Emit(AbyssUiCue::Navigate); return; }
    const auto rows = LineRows(poolColour_, poolGroup_, held, lineQuery_, &star_);
    if (lineRow_ >= int(rows.size()) || (lineRow_ >= 0 && rows[size_t(lineRow_)].head >= 0) || (lineRow_ < 0 && !rows.empty())) LinesReset();
    const int n = int(rows.size()), maxScroll = std::max(0, n - kLnRows);
    //  收藏 on / off: the line moves to / from the 收藏 group; below the top the lines in view stay where they are. The
    // chosen line stays chosen (a click on another row's star); with the keys the choice keeps its place (the next line comes)
    auto star = [&](int k, bool keys) {
        if (k < 0 || k >= n || rows[size_t(k)].e <= 0) return;
        const int e = rows[size_t(k)].e, at = lineRow_ - lineScroll_;
        const int chosen = lineRow_ >= 0 && lineRow_ < n ? rows[size_t(lineRow_)].e : 0;
        int anchor = 0, off = 0;
        for (int i = lineScroll_; i < std::min(n, lineScroll_ + kLnRows); ++i)
            if (rows[size_t(i)].head < 0 && rows[size_t(i)].e != e) { anchor = rows[size_t(i)].e; off = i - lineScroll_; break; }
        StarLine(e);
        const auto r2 = LineRows(poolColour_, poolGroup_, held, lineQuery_, &star_);
        const int n2 = int(r2.size()), max2 = std::max(0, n2 - kLnRows);
        if (lineScroll_ > 0 && anchor)
            for (int i = 0; i < n2; ++i) if (r2[size_t(i)].head < 0 && r2[size_t(i)].e == anchor) { lineScroll_ = std::clamp(i - off, 0, max2); break; }
        lineScroll_ = std::min(lineScroll_, max2);
        lineHover_ = -1;
        if (!keys) { for (int i = 0; i < n2; ++i) if (r2[size_t(i)].head < 0 && r2[size_t(i)].e == chosen) { lineRow_ = i; return; } }
        int r = std::clamp(lineScroll_ + at, 0, std::max(0, n2 - 1));
        for (int d : {1, -1}) {   // a title there: the next line, else the one before
            int s = r;
            while (s >= 0 && s < n2 && r2[size_t(s)].head >= 0) s += d;
            if (s >= 0 && s < n2) { r = s; break; }
        }
        lineRow_ = n2 ? r : -1;
    };
    lineHover_ = -1;
    for (int i = 0; i < kLnRows && lineScroll_ + i < n; ++i) {
        const int k = lineScroll_ + i;
        if (rows[size_t(k)].head >= 0 || !Hit(m, kLnX, kLnListY + i * kLnRowH, kLnW, kLnRowH)) continue;
        lineHover_ = k;
        if (in.click && rows[size_t(k)].e > 0 && LnStarHit(m, kLnListY + i * kLnRowH + kLnRowH * .5f)) { star(k, false); return; }
        if (in.click && lineRow_ != k) { lineRow_ = k; Emit(AbyssUiCue::Navigate); }
    }
    if (in.info && !lineTyping_) { star(lineRow_, true); return; }   // I / pad R3
    if (in.wheel) lineScroll_ = std::clamp(lineScroll_ - in.wheel * 2, 0, maxScroll);
    const int rep = lineTyping_ ? 0 : HeldStep(in0);
    if ((in.up || in.down || rep) && lineRow_ >= 0) {
        const int d = in.down || (!in.up && rep > 0) ? 1 : -1;
        int k = lineRow_ + d;
        while (k >= 0 && k < n && rows[size_t(k)].head >= 0) k += d;
        if (k >= 0 && k < n) { lineRow_ = k; Emit(AbyssUiCue::Navigate); }
        if (lineRow_ <= lineScroll_) lineScroll_ = std::max(0, lineRow_ - 1);   // the title above comes along
        if (lineRow_ >= lineScroll_ + kLnRows) lineScroll_ = std::min(maxScroll, lineRow_ - kLnRows + 1);
    }
    if (lineRow_ >= 0 && lineRow_ < n) {
        const int e = rows[size_t(lineRow_)].e;
        const int have = e <= -10 ? int(CoreCopies(-10 - e).size()) : e > 0 ? held[size_t(e)] : 0;
        if (have > 0 && (in.confirm || (in.click && Hit(m, kHoldX, kHoldY, kHoldW, kHoldH)))) { Emit(AbyssUiCue::Confirm); ShowHolders(e); return; }
    }
    if (in.back || in.rclick) Close();
}

// a line, all of it: name, colour and kind, its number at each 品阶 (hl: the one to mark), how copies stack, what it
// does. big: the 词条 page, else a tip. draw false: the height only.
float RelicUI::LineCard(int e, int hl, float x, float y, float w, float a, bool big, bool draw) {
    if (e <= 0 || e >= eCount) return 0;
    const Effect& f = kEffects[e];
    const relic_cat_ui::Line* L = f.line >= 0 ? &relic_cat_ui::kLine[f.line] : nullptr;
    const float S = uitext::scale;   // 字号: the card's height is measured, so its lines part as they grow
    const float tp = big ? 26.f : 21.f, px = 20.f, rh = (big ? 36.f : 30.f) * (1 + (S - 1) * .8f), lw0 = big ? 140.f : 100.f;
    float lw = lw0;   // the name column fits the card's longest row name (up to +50)
    if (f.fmt) {
        auto fit = [&](const char* s) { if (s) lw = std::max(lw, std::min(TextW(body_, px, s) + 12, (lw0 + 50) * S)); };
        fit(L && L->label ? L->label : (f.tag && *f.tag && strcmp(f.tag, f.text)) ? f.tag : "数值");
        if (f.kind == Kind::Stat && f.tag2) fit(f.tag2);
        for (unsigned i = 0; i < relic_cat_ui::kExtras; ++i) if (relic_cat_ui::kExtra[i].line == f.line) fit(relic_cat_ui::kExtra[i].label);
    }
    const float cw = (w - lw) / kGrades;
    float yy = y;
    for (const auto& s : Wrap(bold_, tp, f.text, w)) { if (draw) Text(bold_, tp, x, yy, f.bane ? Col(kBaneRgb, a) : Alpha(C_TEXT, a), s.c_str()); yy += tp * S + 10; }
    if (f.custom >= 0) {   // 自制: one of the game's lines, its ID (an unnamed one is said by it already)
        if (!*relic_custom::kRow[f.custom].name) return yy - y;
        if (draw) {
            char id[24]; sprintf_s(id, "ID %u", relic_custom::kRow[f.custom].ae);
            TextMid(body_, px, x, yy + px * S * .5f + 2, Alpha(C_DIM, .8f * a), id);
        }
        return yy + px * S + 6 - y;
    }
    {   // colour, kind
        const float cy = yy + px * S * .5f + 2;
        float xx = x;
        if (f.colour >= 0 && f.colour < 4) {
            if (draw) {
                Diamond(xx + 6, cy, 5.5f, Col(kColorRgb[f.colour], a));
                TextMid(body_, px, xx + 18, cy, Alpha(C_DIM, a), kColorWord[f.colour]);
            }
            xx += 18 + TextW(body_, px, kColorWord[f.colour]) + 18;
        }
        const int gi = f.slot == 0 ? 4 : int(GroupOf(f.kind));
        const char* kind = L && !strncmp(L->fid, "NQ-", 3) ? "任务" : kGroupHead[gi];
        if (draw) {
            TextMid(body_, px, xx, cy, Col(kGroupRgb[gi], a), kind);
            if (!f.pool) TextMid(body_, px, xx + TextW(body_, px, kind) + 18, cy, Alpha(C_DIM, .8f * a), "不再出现");
        }
        yy += px * S + (big ? 22 : 16);
    }
    // 品阶 and the numbers at each
    int extras = 0;
    for (unsigned i = 0; i < relic_cat_ui::kExtras; ++i) extras += relic_cat_ui::kExtra[i].line == f.line;
    const int nRows = 1 + (f.fmt ? 1 + int(f.kind == Kind::Stat && f.tag2) + extras : 0);
    auto colX = [&](int gr) { return x + lw + cw * (gr - .5f); };
    const uint8_t mask = f.grades;
    // a value wider than its column (每秒回血 "0.15% +2") goes on two lines, split at its space
    auto tall = [&](const char* fmt, const float* v) {
        if (!fmt || !strchr(fmt, ' ')) return false;
        for (int gr = 1; gr <= kGrades; ++gr) if (TextW(bold_, px, Fmt(fmt, v[gr - 1]).c_str()) > cw - 6) return true;
        return false;
    };
    float extraH = 0;
    if (f.fmt) {
        extraH += tall(f.fmt, f.v) ? rh * .7f : 0;
        if (f.kind == Kind::Stat && f.tag2) extraH += tall(f.fmt, f.v2) ? rh * .7f : 0;
        for (unsigned i = 0; i < relic_cat_ui::kExtras; ++i)
            if (relic_cat_ui::kExtra[i].line == f.line) extraH += tall(relic_cat_ui::kExtra[i].fmt, relic_cat_ui::kExtra[i].v) ? rh * .7f : 0;
    }
    if (draw) {
        if (hl >= 1 && hl <= kGrades) Rect(colX(hl) - cw * .5f + 4, yy, colX(hl) + cw * .5f - 4, yy + rh * nRows + extraH, Tint(255, 255, 255, .07f * a));
        Rect(x, yy + rh - 1, x + w, yy + rh, Tint(200, 190, 235, .14f * a));
        const float cy = yy + rh * .5f;
        TextMid(body_, px, x, cy, Alpha(C_DIM, a), "品阶");
        for (int gr = 1; gr <= kGrades; ++gr) {
            const bool on = (mask >> (gr - 1)) & 1;
            TextMid(bold_, px, colX(gr), cy, on ? Col(GradeRgb(gr), (gr > unlocked_ ? .5f : 1.f) * a) : Tint(120, 116, 130, .4f * a), kGradeName[gr], .5f);
        }
    }
    yy += rh;
    if (f.fmt) {
        auto row = [&](const char* label, const char* fmt, const float* v) {
            const bool two = tall(fmt, v);
            const float h = two ? rh * 1.7f : rh;
            if (draw) {
                const float cy = yy + h * .5f;
                TextMid(body_, px, x, cy, Alpha(C_DIM, a), Clip(body_, px, label, lw - 12).c_str());
                for (int gr = 1; gr <= kGrades; ++gr) {
                    const bool on = ((mask >> (gr - 1)) & 1) && v[gr - 1] != 0;
                    const std::string s = on ? Fmt(fmt, v[gr - 1]) : "—";
                    const ImU32 c = on ? Alpha(C_TEXT, (gr > unlocked_ ? .55f : 1.f) * a) : Tint(120, 116, 130, .4f * a);
                    const size_t sp = two && on ? s.find(' ') : std::string::npos;
                    if (sp == std::string::npos) TextMid(on ? bold_ : body_, px, colX(gr), cy, c, s.c_str(), .5f);
                    else {
                        TextMid(bold_, px, colX(gr), yy + rh * .5f, c, s.substr(0, sp).c_str(), .5f);
                        TextMid(body_, px, colX(gr), yy + rh * 1.2f, c, s.substr(sp + 1).c_str(), .5f);
                    }
                }
            }
            yy += h;
        };
        const char* lab = L && L->label ? L->label : (f.tag && *f.tag && strcmp(f.tag, f.text)) ? f.tag : "数值";
        row(lab, f.fmt, f.v);
        if (f.kind == Kind::Stat && f.tag2) row(f.tag2, f.fmt, f.v2);
        for (unsigned i = 0; i < relic_cat_ui::kExtras; ++i)
            if (relic_cat_ui::kExtra[i].line == f.line) row(relic_cat_ui::kExtra[i].label, relic_cat_ui::kExtra[i].fmt, relic_cat_ui::kExtra[i].v);
    }
    if (L && L->stack) {   // 重复装备
        yy += 6;
        if (draw) {
            const float cy = yy + rh * .5f;
            std::string s = StackWord(L->stack, f.fmt);
            if (L->stack == 2 && L->cap > 0) s += "，上限 " + Fmt(f.fmt ? f.fmt : "%g", L->cap);
            TextMid(body_, px, x, cy, Alpha(C_DIM, a), "重复装备");
            TextMid(body_, px, x + lw, cy, Alpha(C_TEXT, a), s.c_str());
        }
        yy += rh;
    }
    if (L && L->desc) {
        yy += big ? 18 : 10;
        const char* whole = abyss_i18n::Exact(L->desc);   // the table has the whole text, not its lines
        for (const char* p = whole ? whole : L->desc; *p;) {
            const char* q = strchr(p, '\n');
            const std::string para = q ? std::string(p, q) : std::string(p);
            for (const auto& s : Wrap(body_, px, para.c_str(), w)) { if (draw) Text(body_, px, x, yy, Alpha(C_TEXT, .92f * a), s.c_str()); yy += px * S + 11; }
            if (!q) break;
            p = q + 1;
        }
    }
    return yy - y;
}
// a 核心遗物 engine: its relic, 固有效果 and cost, every 调律 it can carry with the range
float RelicUI::EngineCard(int k, float x, float y, float w, float a) {
    const EngineDef& en = kEngines[k];
    float yy = y;
    DrawCoreIcon(k, x + 42, yy + 42, 92, a);
    Text(bold_, 26, x + 104, yy + 6, Col(kCoreGold, a), en.name);
    Text(body_, 20, x + 104, yy + 46, Alpha(C_DIM, a), en.item);
    yy += 108;
    auto para = [&](Rgb dot, const char* s, ImU32 c, float px) {
        bool first = true;
        for (const auto& l : Wrap(body_, px, s, w - 22)) {
            if (first) Diamond(x + 6, yy + px * .5f + 2, 5, Col(dot, a));
            Text(body_, px, x + 22, yy, c, l.c_str());
            yy += px + 11; first = false;
        }
        yy += 6;
    };
    para(kCoreGold, en.boon, Alpha(C_TEXT, a), 21);
    if (en.boon2) para(kCoreGold, en.boon2, Alpha(C_TEXT, a), 21);
    if (en.boon3) para(kCoreGold, en.boon3, Alpha(C_TEXT, a), 21);
    if (en.bane) para(kBaneRgb, en.bane, Col(kBaneRgb, a), 21);
    yy += 14;
    Rect(x, yy, x + w, yy + 1, Tint(200, 190, 235, .14f * a));
    yy += 16;
    Text(body_, 20, x, yy, Alpha(C_DIM, a), "调律");
    yy += 36;
    for (unsigned t = 0; t < relic_cat_ui::kTunes; ++t)
        if (relic_cat_ui::kTune[t].engine == k) para({214, 200, 150}, TuneRange(relic_cat_ui::kTune[t]).c_str(), Alpha(C_TEXT, .92f * a), 20);
    return yy - y;
}
void RelicUI::DrawLinesPage(float a) {
    const auto held = HeldCounts();
    const auto rows = LineRows(poolColour_, poolGroup_, held, lineQuery_, &star_);
    auto chip = [&](float x, float cy, float w, bool on, Rgb cc) {
        const float y = cy - 18, h = 36;
        const bool hov = Hit(mouse_, x, y, w, h);
        (void)cc;
        FogChip(x, y, w, h, on, hov, a);
        return Alpha(on || hov ? C_TEXT : C_DIM, a);
    };
    for (int c = -1; c < 4; ++c) {   // 颜色
        float x, w;
        LineColourChip(c, &x, &w);
        const Rgb cc = c < 0 ? Rgb{214, 208, 194} : kColorRgb[c];
        const ImU32 tc = chip(x, kLnColourY, w, poolColour_ == c, cc);
        if (c < 0) TextMid(body_, 20, x + w * .5f, kLnColourY, tc, "任意", .5f);
        else { Diamond(x + 17, kLnColourY, 6, Col(cc, a)); TextMid(body_, 20, x + 31, kLnColourY, tc, kColorWord[c]); }
    }
    for (int i = 0; i < kLineGroups; ++i) {   // 类别
        float w;
        const float x = LineGroupChip(body_, i, &w);
        const int gq = kLineGroup[i];
        const Rgb cc = gq < 0 ? Rgb{214, 208, 194} : gq == 5 ? kCoreGold : kGroupRgb[gq];
        const ImU32 tc = chip(x, kLnGroupY, w, poolGroup_ == gq, cc);
        TextMid(body_, 20, x + w * .5f, kLnGroupY, tc, LineGroupName(gq), .5f);
    }
    TextMid(body_, 20, kLnX + kLnW - 44, kLnGroupY, Alpha(C_DIM, a), "持有", 1);
    DrawSearchBox(kLnQX, kLnQY, kLnQW, kLnQH, lineQuery_, LineTyping(), a);   //  搜索
    const auto words = QueryWords(lineQuery_);
    for (int i = 0; i < kLnRows && lineScroll_ + i < int(rows.size()); ++i) {
        const int k = lineScroll_ + i;
        const LnRow& rw = rows[size_t(k)];
        const float y = kLnListY + i * kLnRowH, cy = y + kLnRowH * .5f;
        if (rw.head >= 0) {
            const Rgb hc = rw.head == 5 || rw.head == kLnStarHead ? kCoreGold : rw.head == 6 ? Rgb{160, 156, 170} : kGroupRgb[rw.head];
            if (rw.head == kLnStarHead) Star(kLnX + 8, cy + 3, 8, Col(hc, a));   //  收藏
            else Diamond(kLnX + 8, cy + 4, 5, Col(hc, a));
            TextMid(bold_, 21, kLnX + 22, cy + 4, Col(hc, a), LnHead(rw.head));
            const float hw = TextW(bold_, 21, LnHead(rw.head));
            Rule(kLnX + 22 + hw + 16, cy + 4, kLnW - 40 - hw, .5f * a);
            continue;
        }
        const bool sel = k == lineRow_, hov = k == lineHover_;
        if (sel) Cursor(kLnX, y + 3, kLnW, kLnRowH - 6, Tint(170, 140, 255, .7f * a), 50);
        else if (hov) Rect(kLnX + 10, y + 5, kLnX + kLnW - 10, y + kLnRowH - 5, Tint(120, 132, 200, .09f * a));
        int have;
        if (rw.e <= -10) {
            const int en = -10 - rw.e;
            DrawCoreIcon(en, kLnX + 38, cy, 40, a);
            QueryText(body_, 21, kLnX + 66, cy, kEngines[en].name, words, Col(kCoreGold, a), Alpha(C_TEXT, a));
            QueryText(body_, 19, kLnX + 66 + TextW(body_, 21, kEngines[en].name) + 14, cy, kEngines[en].item, words, Alpha(C_DIM, a), Alpha(C_GOLD, a));
            have = int(CoreCopies(en).size());
        } else {
            const Effect& f = kEffects[rw.e];
            const Rgb dc = kColorRgb[f.colour >= 0 && f.colour < 4 ? f.colour : 4];   // a number: no colour
            const bool banned = Holds(ban_, rw.e);   //  抽取's 排除: its mark instead of the colour
            if (banned) { const ImU32 mc = Alpha(C_COST, .9f * a); Ring(kLnX + 34, cy, 7, mc, 1.5f); Line(kLnX + 29.5f, cy + 4.5f, kLnX + 38.5f, cy - 4.5f, mc, 1.5f); }
            else Diamond(kLnX + 34, cy, 5, Col(dc, .95f * a));
            //  收藏: lit when starred; off, only on the chosen line and the one under the mouse
            const bool starred = Holds(star_, rw.e), starShown = starred || sel || hov;
            if (starShown) {
                const bool sHov = hov && LnStarHit(mouse_, cy);
                if (starred) Star(kLnStarCx, cy, sHov ? 10.f : 9.f, Col(kCoreGold, a));
                else Star(kLnStarCx, cy, 9, Alpha(sHov ? C_TEXT : C_DIM, (sHov ? 1.f : .7f) * a));
            }
            QueryText(body_, 21, kLnX + 52, cy, Clip(body_, 21, f.text, kLnW - 52 - 110 - (starShown ? 24 : 0)).c_str(), words,
                      banned ? Alpha(C_COST, (sel || hov ? 1.f : .8f) * a) : f.bane ? Col(kBaneRgb, a) : sel || hov ? Alpha(C_TEXT, a) : Col({214, 208, 194}, a), Alpha(C_GOLD, a));
            have = held[size_t(rw.e)];
        }
        TextMid(have ? bold_ : body_, 21, kLnX + kLnW - 44, cy, have ? Alpha(C_TEXT, a) : Alpha(C_DIM, .5f * a), have ? Num(have).c_str() : "—", 1);
    }
    if (int(rows.size()) > kLnRows) {
        const float x = kLnX + kLnW + 10, y0 = kLnListY, h = kLnRows * kLnRowH;
        Rect(x, y0, x + 3, y0 + h, Tint(60, 56, 80, .7f * a));
        const float f0 = float(lineScroll_) / rows.size(), f1 = float(lineScroll_ + kLnRows) / rows.size();
        Rect(x, y0 + h * f0, x + 3, y0 + h * std::min(1.f, f1), Alpha(C_GOLD, .85f * a));
    }
    if (rows.empty()) TextMid(body_, 22, kLnX + kLnW * .5f, kLnListY + 120, Alpha(C_DIM, a), "没有符合条件的词条", .5f);
    // the card of the line under the mouse, else the chosen one
    Panel(kLdX, kLdY, kLdW, kLdH, a, .96f);
    const int show = lineHover_ >= 0 ? lineHover_ : lineRow_;
    if (show < 0 || show >= int(rows.size()) || rows[size_t(show)].head >= 0) return;
    const int e = rows[size_t(show)].e;
    const float cx = kLdX + 50, cw = kLdW - 100;
    if (e <= -10) EngineCard(-10 - e, cx, kLdY + 44, cw, a);
    else LineCard(e, 0, cx, kLdY + 46, cw, a, true, true);
    const int have = e <= -10 ? int(CoreCopies(-10 - e).size()) : held[size_t(e)];
    const float cy = kHoldY + kHoldH * .5f;
    Rect(cx, kHoldY - 22, cx + cw, kHoldY - 21, Tint(200, 190, 235, .14f * a));
    TextMid(body_, 20, cx, cy, Alpha(C_DIM, a), "持有");
    TextMid(bold_, 28, cx + TextW(body_, 20, "持有") + 16, cy, have ? Alpha(C_TEXT, a) : Alpha(C_DIM, a), Num(have).c_str());
    if (have > 0 && show == lineRow_) Button(bold_, kHoldX, kHoldY, kHoldW, kHoldH, "查看", mouse_, a, C_GOLD, padHints_);
}
// a line under the mouse (drawn this frame): its card after a moment
void RelicUI::LineHit(int e, int grade, float x, float y, float w, float h) {
    if (e > 0 && e < eCount && kEffects[e].kind != Kind::Tune && Hit(mouse_, x, y, w, h)) { tipLine_ = e; tipGrade_ = grade; tipAt_ = {x, y, w, h}; }
}
void RelicUI::DrawTips(float a) {
    const bool sum = tipLine_ <= 0 && tipSum_ >= 0;
    const int key = sum ? 1000000 + tipSum_ : tipLine_;
    if (key != tipPrev_) { tipPrev_ = key; tipT_ = 0; } else tipT_ += dt_;
    if (dragIdx_ >= 0) return;
    const float pad = kTipPad, tw = kTipW * uitext::scale;   // 字号: the card widens with its text (the 品阶 columns keep apart)
    if ((tipLine_ > 0 || sum) && (tipT_ > .2f || tipKey_ || debugMouse_.x >= 0)) {
        const float k = debugMouse_.x >= 0 ? 1.f : tipKey_ ? Clamp01(tipT_ / .1f) : Clamp01((tipT_ - .2f) / .12f), iw = tw - 2 * pad;
        const float h = (sum ? SumCard(0, 0, iw, 1, false) : LineCard(tipLine_, tipGrade_, 0, 0, iw, 1, false, false)) + 2 * pad;
        const ImVec4& r = tipAt_;   // beside the line it is about, on the page's open side
        float x = r.x + r.z * .5f > kW * .5f ? r.x - 32 - tw : r.x + r.z + 32;
        x = std::clamp(x, 16.f, kW - 16 - tw);
        const float y = std::clamp(r.y + r.w * .5f - 60, 16.f, kFooterY - 14 - h);   // above the key hints
        Rect(x + 6, y + 6, x + tw - 6, y + h - 6, Tint(6, 6, 14, .94f * k * a));
        Panel(x, y, tw, h, k * a, 1);
        if (sum) SumCard(x + pad, y + pad, iw, k * a, true);
        else LineCard(tipLine_, tipGrade_, x + pad, y + pad, iw, k * a, false, true);
    }
}

// 详情: the detail box's lines a card can show, as rows of DrawLines (row 0 the 特色, then the numbers)
int RelicUI::DetailLines(int* rows, int* lines) const {
    const int d = DetailIdx();
    if (d < 0 || d >= int(relics_.size())) return 0;
    const Relic& r = relics_[size_t(d)];
    if (r.IsCore() || r.IsBlank()) return 0;
    int row = 0, n = 0;
    auto take = [&](int e) {
        if (e > 0 && e < eCount && kEffects[e].kind != Kind::Tune) { if (rows) rows[n] = row; if (lines) lines[n] = e; ++n; }
        ++row;
    };
    take(r.func);
    for (int e : r.val) if (e >= 0) take(e);
    return n;
}
// 详情 held: ↑ ↓ walk the lines; I / R3 / B leave; the mouse or any other key leaves and goes on as usual
bool RelicUI::InputFocus(const UiInput& in) {
    const int n = DetailLines(nullptr, nullptr);
    if (n <= 0 || tab_ > 1 || CoreMode() || in.mouseMoved || in.click || in.wheel) { lineFocus_ = -1; return false; }
    lineFocus_ = std::min(lineFocus_, n - 1);
    if (in.info || in.back) { lineFocus_ = -1; Emit(AbyssUiCue::PanelClose); return true; }
    if (in.up || in.down) {
        const int k = std::clamp(lineFocus_ + (in.down ? 1 : -1), 0, n - 1);
        if (k != lineFocus_) { lineFocus_ = k; Emit(AbyssUiCue::Navigate); }
        return true;
    }
    if (in.left || in.right || in.confirm || in.catPrev || in.catNext || in.del || in.reset) { lineFocus_ = -1; return false; }
    return true;
}

// ============================================================ 设置: the page's own keys, two switches; 联机 (right column):
// 自制遗物失效 / 非常规遗物失效.: 快捷键 (遗物 任务 本局诅咒 邀请) over
// 遗物界面 (its keys, with a 手柄 column) on the left; 联机, 显示, 其他 and 恢复默认 on the right. The rows run down the
// left column, then the right.
namespace {
constexpr float kKbX = kLeftX, kKbW = 620, kKbHeadY = 196, kKbListY = 234, kKbRowH = 56;
constexpr float kKbKeyW = 150, kKbKeyH = 38, kKbResetW = 180, kKbResetH = 46, kKb2X = kListX;
constexpr float kKbChipW = 130, kKbChipGap = 14;
constexpr float kKbPadX = kKbX + kKbW - 30 - kKbChipW, kKbKeyX = kKbPadX - kKbChipGap - kKbChipW;   // 键盘 | 手柄
constexpr int kKbOpen = RelicUI::BindFilter;   // 快捷键: the rows before it
constexpr int kKbNet = RelicUI::kBinds, kKbGuard = kKbNet + 2, kKbGuardSec = kKbGuard + 1, kKbText = kKbGuardSec + 1, kKbTips = kKbText + 1, kKbOther = kKbTips + 1, kKbSettle = kKbOther + 2, kKbGuide = kKbSettle + 1, kKbReset = kKbGuide + 1;
constexpr int kKbRows = kKbReset + 1;   // the keys, 联机 ×4 ( 防误卖 / 锁定时间), 字号, 加载提示 , 其他 ×2, 结算动画 , 新手引导 , 恢复默认
const char* const kBindName[RelicUI::kBinds] = {"遗物", "任务", "本局诅咒", "邀请", "记录", "筛选", "排序", "喜爱", "多选", "详情"};   //  卖出 → 多选
const int kBindDefault[RelicUI::kBinds] = {VK_OEM_3, 'J', 'K', VK_F9, 'L', 'F', 'X', 'V', VK_DELETE, 'I'};
const unsigned short kPadDefault[RelicUI::kPadBinds] = {padname::kStart, padname::kX, padname::kView, padname::kY, padname::kR3};
constexpr unsigned short kPadRole[RelicUI::kPadBinds] = {padname::kStart, padname::kX, padname::kView, padname::kY, padname::kR3};   // what each row's button did
constexpr unsigned short kPadDpad = 0x000F;
const char* const kPrefName[RelicUI::kPrefs] = {"跳过抽取动画", "获得遗物提示", "禁用自制遗物", "禁用非常规遗物"};
const bool kPrefDefault[RelicUI::kPrefs] = {false, true, false, false};
const char* const kGuardName[4] = {"全部", "蓝色以上", "紫色以上", "金色"};   //  防误卖: the lowest rarity that waits
int KbPref(int r) {   // the right column's switches: 联机's two, 字号, 其他's two
    return r == kKbNet ? RelicUI::PrefOffMade : r == kKbNet + 1 ? RelicUI::PrefOffOdd : r == kKbOther ? RelicUI::PrefSkip : r == kKbOther + 1 ? RelicUI::PrefHint : -1;
}
bool KbRight(int r) { return r >= kKbNet; }
bool KbPadRow(int r) { return r >= kKbOpen && r < RelicUI::kBinds; }
float KbBindHeadY() { return kKbListY + kKbOpen * kKbRowH + 30; }   // 遗物界面
float KbShowHeadY() { return kKbListY + (kKbText - kKbNet) * kKbRowH + 30; }   // 显示, under 联机
float KbOtherHeadY() { return KbShowHeadY() + 38 + 2 * kKbRowH + 30; }   // 其他, under 字号 and 加载提示
float KbRowX(int r) { return KbRight(r) ? kKb2X : kKbX; }
float KbRowY(int r) {
    if (r < kKbOpen) return kKbListY + r * kKbRowH;
    if (r < RelicUI::kBinds) return KbBindHeadY() + 38 + (r - kKbOpen) * kKbRowH;
    if (r < kKbText) return kKbListY + (r - kKbNet) * kKbRowH;
    if (r < kKbOther) return KbShowHeadY() + 38 + (r - kKbText) * kKbRowH;   // 字号, 加载提示
    return KbOtherHeadY() + 38 + (r - kKbOther) * kKbRowH;
}
float KbResetY() { return KbRowY(kKbGuide) + kKbRowH + 26; }
constexpr float kTextTx0 = kKb2X + 200, kTextTx1 = kKb2X + kKbW - 30 - kKbKeyW - 10;   // 字号's track, the % in the 开 / 关 column
void KbHead(ImFont* f, float y, const char* t, float a, float x = kKbX, float w = kKbW) {
    Diamond(x + 8, y, 5, Alpha(C_GOLD, a));
    TextMid(f, 21, x + 22, y, Alpha(C_GOLD, a), t);
    const float hw = TextW(f, 21, t);
    Rule(x + 22 + hw + 16, y, w - 40 - hw, .5f * a);
}
}  // namespace

bool RelicUI::KeyCandidate(int vk) {
    return (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') || (vk >= VK_F1 && vk <= VK_F12) ||
           vk == VK_DELETE || vk == VK_INSERT || vk == VK_HOME || vk == VK_END || vk == VK_OEM_3;
}
const char* RelicUI::KeyName(int vk) {
    static char names[256][8];
    if (vk <= 0 || vk > 255) return "";
    char* n = names[vk];
    if (!n[0]) {
        if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { n[0] = char(vk); n[1] = 0; }
        else if (vk >= VK_F1 && vk <= VK_F12) sprintf_s(n, 8, "F%d", vk - VK_F1 + 1);
        else strcpy_s(n, 8, vk == VK_DELETE ? "Del" : vk == VK_INSERT ? "Ins" : vk == VK_HOME ? "Home" : vk == VK_END ? "End" : vk == VK_OEM_3 ? "～" : "?");
    }
    return n;
}
const char* RelicUI::BindKey(int b) {
    static const char* const k[kBinds] = {"open_key", "list_key", "curse_key", "invite_key", "key", "filter_key", "sort_key", "fav_key", "sell_key", "info_key"};   // open_key (was key, default L)
    return b >= 0 && b < kBinds ? k[b] : "";
}
const char* RelicUI::BindSection(int b) {   // 任务 / 本局诅咒 / 邀请 stay where they were before this page had them
    return b == BindQuest ? "Quest" : b == BindCurse ? "Shenyuan" : b == BindInvite ? "Party" : b == BindRecord ? "Record" : "Relic";
}
int RelicUI::BindDefault(int b) { return b >= 0 && b < kBinds ? kBindDefault[b] : 0; }
const char* RelicUI::PadBindKey(int i) {
    static const char* const k[kPadBinds] = {"filter_pad", "sort_pad", "fav_pad", "sell_pad", "info_pad"};
    return i >= 0 && i < kPadBinds ? k[i] : "";
}
void RelicUI::SetPadBinds(const unsigned short* b) {   // one of the six each, no two alike: else its default, else one left
    unsigned short used = 0;
    for (int i = 0; i < kPadBinds; ++i) {
        unsigned short v = b[i];
        if (!v || (v & (v - 1)) || !(v & padname::kMovable) || (v & used)) v = kPadDefault[i];
        if (v & used)
            for (unsigned short c : {padname::kStart, padname::kX, padname::kView, padname::kY, padname::kR3, padname::kL3})
                if (!(c & used)) { v = c; break; }
        padBinds_[i] = v; used |= v;
    }
}
unsigned short RelicUI::PadPhys(unsigned short xbox) const {
    for (int i = 0; i < kPadBinds; ++i) if (xbox == kPadRole[i]) return padBinds_[i];
    if (xbox != padname::kL3) return xbox;
    unsigned short left = padname::kMovable;   // 清理非常规: the button no row took
    for (unsigned short p : padBinds_) left &= static_cast<unsigned short>(~p);
    return left ? static_cast<unsigned short>(left & (~left + 1)) : padname::kL3;
}
uint8_t RelicUI::GuardFix(int g) {
    const int s = (g >> 2) & 15;
    const bool ok = s == 3 || s == 5 || s == 10 || s == 15;
    return uint8_t((g & (relic_api::kGuardOn | 3)) | (ok ? s : relic_api::GuardSeconds(relic_api::kGuardDefault)) << 2);
}
//  防误卖: 关 → 全部 → 蓝色以上 → 紫色以上 → 金色 → 关 (the rarity stays while off); 锁定时间 3 → 5 → 10 → 15 → 3 (only while on)
void RelicUI::GuardStep(int r, int dir) {
    if (GuardLocked()) { Toast(guardFollow_ ? "由房主设置" : "出击中无法变更。", true); Emit(AbyssUiCue::LayerLimit); return; }
    const bool on = (guard_ & relic_api::kGuardOn) != 0;
    if (r == 0) {
        int k = on ? 1 + relic_api::GuardRarity(guard_) : 0;   // 0 关, 1..4 全部..金色
        k = (k + dir + 5) % 5;
        guard_ = uint8_t((guard_ & ~(relic_api::kGuardOn | 3)) | (k ? relic_api::kGuardOn | (k - 1) : relic_api::GuardRarity(guard_)));
    } else {
        if (!on) { Emit(AbyssUiCue::LayerLimit); return; }
        int i = 1;
        for (int j = 0; j < 4; ++j) if (kGuardSecs[j] == relic_api::GuardSeconds(guard_)) i = j;
        i = (i + dir + 4) % 4;
        guard_ = uint8_t((guard_ & ~(15 << 2)) | kGuardSecs[i] << 2);
    }
    Emit(AbyssUiCue::Navigate);
}
const char* RelicUI::PrefKey(int o) {
    static const char* const k[kPrefs] = {"skip_anim", "settle_hint", "off_made", "off_odd"};
    return o >= 0 && o < kPrefs ? k[o] : "";
}
// the keys every screen of ours moves with (W A S D E Q, Z / C pages, R, P) and the host's other screens' keys
bool RelicUI::KeyBlocked(int vk) const {
    static const int fixed[] = {'W', 'A', 'S', 'D', 'E', 'Q', 'Z', 'C', 'R', 'P', VK_F2, VK_F8};
    for (int f : fixed) if (vk == f) return true;
    for (int r : reserved_) if (vk == r) return true;
    return !KeyCandidate(vk);
}
// the footers name F / X / V / Del / I: the keys as set here
std::string RelicUI::Keys(const char* t) const {
    std::string s = t;
    static const struct { const char* tok; int len, bind; } kTok[] = {
        {"F 筛选", 1, BindFilter}, {"F / Q 关闭", 1, BindFilter}, {"F 刷新商品", 1, BindFilter}, {"X 排序", 1, BindSort},
        {"V 喜爱", 1, BindFav}, {"Del 卖出", 3, BindSell}, {"I 详情", 1, BindInfo}, {"I / Q 返回", 1, BindInfo}};
    for (const auto& k : kTok) {
        const size_t at = s.find(k.tok);
        if (at != std::string::npos) s.replace(at, size_t(k.len), KeyName(binds_[k.bind]));
    }
    return s;
}
// the screens name the Xbox buttons; 设置's pad column moves 筛选 排序 喜爱 卖出 详情 (and 清理非常规) among six of them
const char* RelicUI::PadKey(const char* xbox) const {
    const unsigned short bit = padname::BitOf(xbox);
    if (bit & padname::kMovable) xbox = padname::NameOf(PadPhys(bit));
    return padname::Key(xbox, padSony_);
}
std::string RelicUI::PadLine(const char* t) const { return padname::LineWith(t, [this](const char* w) { return PadKey(w); }); }

void RelicUI::InputSettings(const UiInput& in, ImVec2 m) {
    if (textDrag_ && !in.mouseHeld) textDrag_ = false;
    if (textDrag_) {   // 字号's slider follows the mouse while the button is down
        const int p0 = uitext::pct;
        uitext::Set(textcorner::PctAt(m.x, kTextTx0, kTextTx1));
        if (uitext::pct / uitext::kStep != p0 / uitext::kStep) Emit(AbyssUiCue::Navigate);
        uitext::held = true;
        return;
    }
    if (capture_ >= 0) {   // waiting for a key / a button: Esc / Q / B / right click / a click elsewhere let go
        const float kx = capturePad_ ? kKbPadX : kKbKeyX;
        if (in.back || in.rclick || in.keyDown == VK_ESCAPE || (in.click && !Hit(m, kx - kKbChipGap * .5f, KbRowY(capture_), kKbChipW + kKbChipGap, kKbRowH))) {
            capture_ = -1; Emit(AbyssUiCue::Cancel);
            return;
        }
        if (capturePad_) {
            if (const unsigned short b = in.padDown & padname::kMovable) {
                const unsigned short to = static_cast<unsigned short>(b & (~b + 1)), was = padBinds_[capture_ - kKbOpen];
                for (auto& p : padBinds_) if (p == to) p = was;   // swap
                padBinds_[capture_ - kKbOpen] = to; bindsChanged_ = true; capture_ = -1;
                Emit(AbyssUiCue::Confirm);
            } else if (in.padActive && ((in.padDown & ~(padname::kA | kPadDpad)) || in.catPrev || in.catNext)) {
                Toast("这个键不能用。", true); Emit(AbyssUiCue::LayerLimit);
            }
            return;
        }
        const int vk = in.keyDown;
        if (vk && vk != VK_ESCAPE && vk != 'Q' && vk != VK_BACK) {
            if (KeyBlocked(vk)) { Toast("这个键不能用。", true); Emit(AbyssUiCue::LayerLimit); return; }
            for (int b = 0; b < kBinds; ++b) if (b != capture_ && binds_[b] == vk) binds_[b] = binds_[capture_];   // swap
            binds_[capture_] = vk; bindsChanged_ = true; capture_ = -1;
            Emit(AbyssUiCue::Confirm);
        }
        return;
    }
    setHover_ = -1;
    for (int r = 0; r < kKbReset; ++r) if (Hit(m, KbRowX(r), KbRowY(r), kKbW, kKbRowH)) setHover_ = r;
    if (Hit(m, kKb2X + 10, KbResetY(), kKbResetW, kKbResetH)) setHover_ = kKbReset;
    setHoverPad_ = setHover_ >= 0 && KbPadRow(setHover_) && m.x >= kKbPadX - kKbChipGap * .5f;
    if (in.up || in.down) {
        const int k = std::clamp(setRow_ + (in.down ? 1 : -1), 0, kKbRows - 1);
        if (k != setRow_) { setRow_ = k; Emit(AbyssUiCue::Navigate); }
    }
    if ((setRow_ == kKbGuard || setRow_ == kKbGuardSec) && (in.left || in.right)) { GuardStep(setRow_ - kKbGuard, in.right ? 1 : -1); return; }
    if (setRow_ == kKbText && (in.left || in.right)) {   // 字号: ← → step, a press on the track drags
        const int p0 = uitext::pct;
        uitext::Step(in.right ? 1 : -1);
        if (uitext::pct != p0) Emit(AbyssUiCue::Navigate);
        return;
    }
    const int act = in.click && setHover_ >= 0 ? setHover_ : in.confirm ? setRow_ : -1;
    if (act >= 0) {
        setRow_ = act;
        if (act < kBinds) {   // the pad's column on a click there, or under the pad's A
            capture_ = act; capturePad_ = KbPadRow(act) && (in.click ? setHoverPad_ : padHints_);
            Emit(AbyssUiCue::PanelOpen);
        } else if (const int o = KbPref(act); o >= 0) {
            if (PrefLocked(o)) { Toast(legalFollow_ ? "由房主设置" : "出击中无法变更。", true); Emit(AbyssUiCue::LayerLimit); return; }
            if (o == PrefSkip) skipShow_ = !skipShow_;
            else if (o == PrefHint) hintOn_ = !hintOn_;
            else if (o == PrefOffMade) offMade_ = !offMade_;
            else offOdd_ = !offOdd_;
            Emit(AbyssUiCue::Navigate);
        } else if (act == kKbText) {
            if (in.click && m.x >= kTextTx0 - 12 && m.x <= kTextTx1 + 12) {
                const int p0 = uitext::pct;
                textDrag_ = uitext::held = true;
                uitext::Set(textcorner::PctAt(m.x, kTextTx0, kTextTx1));
                if (uitext::pct != p0) Emit(AbyssUiCue::Navigate);
            }
        } else if (act == kKbGuard || act == kKbGuardSec) {   //  防误卖 / 锁定时间: the next one
            GuardStep(act - kKbGuard, 1);
        } else if (act == kKbTips) {   //  加载提示
            tipsOn_ = !tipsOn_; Emit(AbyssUiCue::Navigate);
        } else if (act == kKbSettle) {
            settleMode_ ^= 1; Emit(AbyssUiCue::Navigate);
        } else if (act == kKbGuide) {   //  新手引导 重看: this page's now (over 装备), the 天赋树's on its next opening
            uiguide::SetSeen(guideIni_, L"relic", false); uiguide::SetSeen(guideIni_, L"tree", false);
            GuideStart(0); Emit(AbyssUiCue::Confirm);
        } else {
            for (int b = 0; b < kBinds; ++b) { bindsChanged_ |= binds_[b] != kBindDefault[b]; binds_[b] = kBindDefault[b]; }
            for (int i = 0; i < kPadBinds; ++i) { bindsChanged_ |= padBinds_[i] != kPadDefault[i]; padBinds_[i] = kPadDefault[i]; }
            skipShow_ = kPrefDefault[PrefSkip]; hintOn_ = kPrefDefault[PrefHint];
            offMade_ = kPrefDefault[PrefOffMade]; offOdd_ = kPrefDefault[PrefOffOdd]; settleMode_ = 1; guard_ = relic_api::kGuardDefault;
            tipsOn_ = true; uitext::Set(uitext::kMin);
            Toast("已恢复默认。"); Emit(AbyssUiCue::Confirm);
        }
        return;
    }
    if (in.back || in.rclick) Close();
}

void RelicUI::DrawSettings(float a) {
    auto row = [&](int r) {
        const float y = KbRowY(r), x = KbRowX(r);
        if (r == setRow_) Cursor(x, y + 3, kKbW, kKbRowH - 6, Tint(170, 140, 255, .7f * a), 50);
        else if (r == setHover_) Rect(x + 10, y + 5, x + kKbW - 10, y + kKbRowH - 5, Tint(120, 132, 200, .09f * a));
        return y + kKbRowH * .5f;
    };
    auto chip = [&](float x, float cy, bool wait, bool hot, const char* name) {
        FogChip(x, cy - kKbKeyH * .5f, kKbChipW, kKbKeyH, wait, hot, a);
        if (wait) TextMid(bold_, 30, x + kKbChipW * .5f, cy - 4, Alpha(C_TEXT, (.55f + .45f * std::sin(time_ * 6)) * a), "…", .5f);
        else TextMid(bold_, 22, x + kKbChipW * .5f, cy, Alpha(C_GOLD, a), name, .5f);
    };
    KbHead(bold_, kKbHeadY, "快捷键", a, kKbX, kKbKeyX - 14 - kKbX);
    TextMid(body_, 18, kKbKeyX + kKbChipW * .5f, kKbHeadY, Alpha(C_DIM, a), "键盘", .5f);
    TextMid(body_, 18, kKbPadX + kKbChipW * .5f, kKbHeadY, Alpha(C_DIM, a), "手柄", .5f);
    KbHead(bold_, KbBindHeadY(), "遗物界面", a);
    for (int r = 0; r < kBinds; ++r) {
        const float cy = row(r);
        const bool cur = r == setHover_ || r == setRow_, padOn = KbPadRow(r) && (r == setHover_ ? setHoverPad_ : padHints_);
        TextMid(body_, 22, kKbX + 40, cy, Alpha(C_TEXT, a), kBindName[r]);
        chip(kKbKeyX, cy, r == capture_ && !capturePad_, cur && !padOn, KeyName(binds_[r]));
        if (KbPadRow(r)) chip(kKbPadX, cy, r == capture_ && capturePad_, cur && padOn, padname::Key(padname::NameOf(padBinds_[r - kKbOpen]), padSony_));
        else if (r == BindInvite) TextMid(bold_, 20, kKbPadX + kKbChipW * .5f, cy, Alpha(C_DIM, a), "L3+R3", .5f);   // the pad's, fixed
    }
    KbHead(bold_, kKbHeadY, "联机", a, kKb2X);
    KbHead(bold_, KbShowHeadY(), "显示", a, kKb2X);
    KbHead(bold_, KbOtherHeadY(), "其他", a, kKb2X);
    for (int r = kKbNet; r < kKbReset; ++r) {
        const int o = KbPref(r);
        if (o < 0) continue;
        const float cy = row(r), kx = kKb2X + kKbW - 30 - kKbKeyW;
        const bool on = PrefShown(o);   // the room's while locked
        TextMid(body_, 22, kKb2X + 40, cy, Alpha(C_TEXT, a), kPrefName[o]);
        if (PrefLocked(o) && legalFollow_) TextMid(body_, 18, kx - 14, cy, Alpha(C_DIM, a), "房主", 1.f);
        FogChip(kx, cy - kKbKeyH * .5f, kKbKeyW, kKbKeyH, on, r == setHover_ || r == setRow_, a);
        TextMid(bold_, 22, kx + kKbKeyW * .5f, cy, Alpha(on ? C_TEXT : C_DIM, a), on ? "开" : "关", .5f);
    }
    {   const float cy = row(kKbText);
        TextMid(body_, 22, kKb2X + 40, cy, Alpha(C_TEXT, a), "字号");
        textcorner::Slider(kTextTx0, kTextTx1, cy, textDrag_ || kKbText == setHover_ || kKbText == setRow_, a);
        textcorner::Value(bold_, 22, kKb2X + kKbW - 30 - kKbKeyW * .5f, cy, a, .5f);
    }
    {   const uint8_t g = GuardShown();   //  防误卖 / 锁定时间;  the room's (GuardShown)
        const bool on = (g & relic_api::kGuardOn) != 0, locked = GuardLocked();
        for (int k = 0; k < 2; ++k) {
            const int r = kKbGuard + k;
            const float cy = row(r), kx = kKb2X + kKbW - 30 - kKbKeyW;
            const bool hot = r == setHover_ || r == setRow_, live = k == 0 || on;
            TextMid(body_, 22, kKb2X + 40, cy, Alpha(live ? C_TEXT : C_DIM, a), k ? "锁定时间" : "防误卖");
            if (k == 0 && guardFollow_) TextMid(body_, 18, kx - 14, cy, Alpha(C_DIM, a), "房主", 1.f);   // the owner's
            FogChip(kx, cy - kKbKeyH * .5f, kKbKeyW, kKbKeyH, k == 0 && on, hot, a);
            char sec[16]; snprintf(sec, sizeof sec, "%d 秒", relic_api::GuardSeconds(g));
            const char* t = k ? sec : on ? kGuardName[relic_api::GuardRarity(g)] : "关";
            TextMid(bold_, 22, kx + kKbKeyW * .5f, cy, Alpha(live && (k || on) ? C_TEXT : C_DIM, a), t, .5f);
            if (hot && live && !locked) {   // ← → step it
                const unsigned c = Alpha(C_GOLD, .8f * a);
                Arrow(kx + 16, cy, 7, false, c);
                Arrow(kx + kKbKeyW - 16, cy, 7, true, c);
            }
        }
    }
    {   const float cy = row(kKbTips), kx = kKb2X + kKbW - 30 - kKbKeyW;   //  加载提示
        TextMid(body_, 22, kKb2X + 40, cy, Alpha(C_TEXT, a), "加载提示");
        FogChip(kx, cy - kKbKeyH * .5f, kKbKeyW, kKbKeyH, tipsOn_, kKbTips == setHover_ || kKbTips == setRow_, a);
        TextMid(bold_, 22, kx + kKbKeyW * .5f, cy, Alpha(tipsOn_ ? C_TEXT : C_DIM, a), tipsOn_ ? "开" : "关", .5f);
    }
    {   const float cy = row(kKbSettle), kx = kKb2X + kKbW - 30 - kKbKeyW;   //  结算动画
        const bool on = settleMode_ == 0;
        TextMid(body_, 22, kKb2X + 40, cy, Alpha(C_TEXT, a), "结算动画");
        FogChip(kx, cy - kKbKeyH * .5f, kKbKeyW, kKbKeyH, on, kKbSettle == setHover_ || kKbSettle == setRow_, a);
        TextMid(bold_, 22, kx + kKbKeyW * .5f, cy, Alpha(on ? C_TEXT : C_DIM, a), on ? "开" : "关", .5f);
    }
    {   const float cy = row(kKbGuide), kx = kKb2X + kKbW - 30 - kKbKeyW;
        const bool hot = kKbGuide == setHover_ || kKbGuide == setRow_;
        TextMid(body_, 22, kKb2X + 40, cy, Alpha(C_TEXT, a), "新手引导");
        FogChip(kx, cy - kKbKeyH * .5f, kKbKeyW, kKbKeyH, false, hot, a);
        TextMid(bold_, 22, kx + kKbKeyW * .5f, cy, Alpha(hot ? C_TEXT : C_GOLD, a), "重看", .5f);
    }
    Button(bold_, kKb2X + 10, KbResetY(), kKbResetW, kKbResetH, "恢复默认", mouse_, a, C_GOLD, setRow_ == kKbReset);
}

//  查看's 天赋 page and 选角's 器皿 / 天赋预设 row
#include "relic_view_tree.inc"

// 战绩: the equipped relics for the damage meter's records (EldenNR_RelicRecordV1)
#include "relic_record.h"

#include "relic_plan.inc"   //  方案
#include "relic_export.inc"   //  导出
#include "relic_view_record.inc"   //  记录 v2: 查看's 记录 page
#include "relic_settle.inc"   //  远征结算: 战绩 before 获得的遗物
