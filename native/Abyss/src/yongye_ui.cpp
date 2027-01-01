#include <windows.h>
#include "yongye_ui.h"
#include "ui_draw.h"
#include "ui_guide_draw.h"   //  新手引导
#include "gfx_dx12.h"
#include "pad_names.h"
#include "yongye_icons.h"
#include "yongye_stats.h"       // the 属性 panel, the 转职 table, the 武器附加 weapon card
#include "yongye_affix_weapons.h"   // the 武器附加 element picks = the weapon's 质变 row
#include "yongye_tree_prev.h"   // tree-25 slots -> tree-27
#include "yongye_tree_star.h"   // the 星脉 layout
#include "plan_code.h"          //  导入: 方案码
#include "name_text.h"          //  改名
#include "training_ui.h"        //  潜在能力 names and texts
#include "yongye_lean.generated.h"
#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace uidraw;
using namespace yongye;

namespace {

//  导入: the clipboard's text (UTF-8)
std::string ClipText() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
        if (const auto* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) { out.resize(size_t(n)); WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr); out.resize(size_t(n - 1)); }
            GlobalUnlock(h);
        }
    CloseClipboard();
    return out;
}

constexpr float kListX = 110, kListW = 900;
// the talent page has no tab row; 预设 / 重置 (which kept the tab row's y) sit in the header's right column
constexpr float kTabY = 104, kTabH = 42, kTabW = 168, kTabGap = 6;
constexpr float kStripCX = 960, kStripY = 84, kStripStep = 76, kStripR = 27, kStripSelR = 36;   // the hero strip
// 出击准备: 层数 strip, a 3 × 6 grid of curse cards, then 英雄天赋 beside 出击
constexpr float kLevelY = 240, kLevelH = 54;
constexpr int kCols = 3;
constexpr float kGridY = 312, kCardW = 292, kCardH = 76, kCardGapX = 12, kCardGapY = 8;
constexpr float kDescY = 826;
constexpr float kBtnY = 918, kBtnH = 58;
constexpr float kModeW = 430, kSegX = kListX + 96, kSegW = 160, kGoX = kListX + kModeW + 14, kGoW = kListW - kModeW - 14;
constexpr float kDetX = 1060, kDetY = 168, kDetW = 750, kDetH = kBtnY + kBtnH - kDetY;
// 英雄天赋: a list on the left (points, the hero's directions, 出击配装), the map in the middle, the card on the right
constexpr float kSideX = 110, kSideW = 336;
constexpr float kMapX0 = 60, kMapY0 = 172, kMapX1 = 1860, kMapY1 = 996;   // no list column: the map is the whole width (no tab row above it)
constexpr float kBarH = 62, kActW = 176, kActH = 42, kBackW = 92;   // 退回 beside 点亮 // a node window's button bar
constexpr float kTipX = 1352, kTipW = 460;
constexpr float kPtsY = 252, kDirHeadY = 292, kDirH = 44, kKitRowH = 32, kDirBtnH = 40;   // kDirHeadY = the 方向 button
// a hero with directions: the list (directions, 不分方向, 出击配装), the trees of the one in view, the card
constexpr float kRouteX = 110, kRouteW = 296, kRouteY = 300, kRouteH = 70, kKitGap = 26;
constexpr float kBoardX0 = 438, kBoardX1 = 1328, kBoardY1 = 980;
constexpr float kRootY = 300, kRow1Y = 512, kRowGap = 150, kSlotW = 112;
constexpr float kKitY = 300, kKitH = 60, kKitW = 520;
// tools on the tab row, right of the tabs: hero switch, 预设, 重置本页
constexpr float kHeroSwX = 790, kHeroSwW = 340,   /* r17: over the map's middle */ kPresetX = 1430, kPresetW = 183, kResetX = 1627, kResetW = 183;   // one width, the gap the pair's middle
constexpr float kSizeW = 168, kSizeX = 1810 - kSizeW, kSizeY = 1001;   // 字号: the footer's right end, level with its hints
// 潜在能力倾向: the options, the pane of cards right of them
constexpr float kLeanListW = 380, kLeanW = 800, kLeanHead = 104, kLeanRowH = 42, kLeanPx = 20, kLeanLine = 29;
// 成就: 4 × 5 cards
constexpr int kAchCols = 4;
constexpr float kAchY = 240, kAchW = 416, kAchH = 128, kAchGapX = 12, kAchGapY = 10;
constexpr float kPi = 3.14159265f;

void ImgRotated(const char* name, float cx, float cy, float size, float ang, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float h = size * .5f, c = std::cos(ang) * h, s = std::sin(ang) * h;
    g.dl->AddImageQuad(t.tex, g.P(cx - c + s, cy - s - c), g.P(cx + c + s, cy + s - c), g.P(cx + c - s, cy + s + c),
                       g.P(cx - c - s, cy - s + c), {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}
// a w × h sprite turned `ang` clockwise (0 = its top points up) about (cx, cy)
void ImgTurned(const char* name, float cx, float cy, float w, float h, float ang, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float c = std::cos(ang), s = std::sin(ang);
    auto at = [&](float x, float y) { return g.P(cx + x * c - y * s, cy + x * s + y * c); };
    const float hw = w * .5f, hh = h * .5f;
    g.dl->AddImageQuad(t.tex, at(-hw, -hh), at(hw, -hh), at(hw, hh), at(-hw, hh), {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}
// a round sprite laid into an rx × ry ellipse, its picture turned `ang` inside it (the outline stays put): a fan
// whose texture coordinates run round the sprite's inscribed circle, so they never leave it
void ImgSpinEllipse(const char* name, float cx, float cy, float rx, float ry, float ang, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    constexpr int N = 72;
    ImDrawList* dl = g.dl;
    dl->PushTextureID(t.tex);
    dl->PrimReserve(N * 3, N + 1);
    const ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    dl->PrimWriteVtx(g.P(cx, cy), {.5f, .5f}, col);
    for (int k = 0; k < N; ++k) {
        const float a = k * 2 * kPi / N;
        dl->PrimWriteVtx(g.P(cx + rx * std::cos(a), cy + ry * std::sin(a)), {.5f + .5f * std::cos(a + ang), .5f + .5f * std::sin(a + ang)}, col);
    }
    for (int k = 0; k < N; ++k) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(ImDrawIdx(base + 1 + k));
        dl->PrimWriteIdx(ImDrawIdx(base + 1 + (k + 1) % N));
    }
    dl->PopTextureID();
}
// A fine rim with
// some finish, no ornaments. YY_RING is the painted rim of style 2. Its band sits at kRingBand of
// its half size.
constexpr float kRingBand = .89f;
constexpr float kSmokeAIn = .641f, kSmokeBIn = .768f;   // YY_SMOKE_A / _B: the radius put on the rim / the half size (make_smoke.py)
constexpr float kRingAIn = .937f, kRingAOut = .987f, kRingBIn = .9f, kRingBOut = .96f, kRingCIn = .9f, kRingCOut = .988f;   // make_rings2.py
// Generated rims use the band's inner and outer edges as fractions of the half size.
struct RingArt { const char* name; float in, out, al; };
constexpr RingArt kRingArt[] = {{"YY_RING", .84f, .94f, .42f}, {"YY_RING_A", kRingAIn, kRingAOut, .55f},
                                {"YY_RING_B", kRingBIn, kRingBOut, .8f}, {"YY_RING_C", kRingCIn, kRingCOut, 1.f}};
void Plate(float x, float y, float w, float h, float a) { Img3H("ETERNAL_ROW", x, y, w, h, Tint(255, 255, 255, .78f * a), 8, 0, 431, 70, 30, 60); }
void Cursor(float x, float y, float w, float h, ImU32 col, float cap = 120) { Img3H("ETERNAL_ROW_CURSOR", x, y, w, h, col, 21, 21, 883, 119, cap, cap); }
// a panel of mist: a dark body whose edges fade out (ETERNAL_DIALOG, overhanging the box so the fade lies
// outside it), slow smoke wisps in the owner's colour, no frame lines
// mist that flows: the tileable YY_FOG scrolled sideways over a grid whose vertex alpha is thin inside the box,
// thicker toward its edges and gone `o` past them. The sampler clamps, so each seam of the tile gets a doubled column.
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
        if (u > 1) {   // the tile ends between: close it at u = 1, open the next at u = 0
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
        const float d = std::min(std::min(X - x, x + w - X), std::min(Y - y, y + h - Y));   // > 0 inside the box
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
            if (cols[c + 1].X <= cols[c].X) continue;   // the doubled column at a seam
            const unsigned i0 = base + r * nc + c, i1 = i0 + 1, i2 = i0 + nc + 1, i3 = i0 + nc;
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1)); dl->PrimWriteIdx(ImDrawIdx(i2));
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i2)); dl->PrimWriteIdx(ImDrawIdx(i3));
        }
    dl->PopTexture();
}
void MistPanel(float x, float y, float w, float h, float a, Rgb tint, float t, float seed = 0) {
    const float o = 30;
    Img9("ETERNAL_DIALOG", x - o, y - o, w + 2 * o, h + 2 * o, Tint(255, 255, 255, a), 80, .6f);
    const Rgb mist = Mix({150, 138, 226}, tint, .4f);   // faint, dark lavender; most of it on the panel itself
    FogFlow(x, y, w, h, 22, mist, .26f * a, .05f * a, t, 26, 1.1f, seed);                                // slow banks
    FogFlow(x, y, w, h, 14, Mix(mist, {255, 255, 255}, .18f), .15f * a, .025f * a, t, 52, .6f, seed + 3.1f);   // finer, faster
}
// 字号: what is drawn while it lives comes out scaled by k about (ax, ay)
struct ScaleAt {
    ImVec2 off; float s;
    ScaleAt(float ax, float ay, float k) : off(g.off), s(g.s) { g.off.x += ax * g.s * (1 - k); g.off.y += ay * g.s * (1 - k); g.s *= k; }
    ~ScaleAt() { g.off = off; g.s = s; }
    ScaleAt(const ScaleAt&) = delete; ScaleAt& operator=(const ScaleAt&) = delete;
};
void Panel(float x, float y, float w, float h, float a) {
    Rect(x, y, x + w, y + h, Tint(8, 8, 19, .76f * a));
    Img9("MENU_In_bg_17", x, y, w, h, Tint(255, 255, 255, .85f * a), 70, .5f);
}
void Rule(float x, float y, float w, float a) { Img("MENU_In_Line_00", x, y, w, 3, Tint(210, 210, 235, .55f * a)); }
std::string Fmt(const char* f, double v) { char b[64]; sprintf_s(b, f, v); return b; }
std::string Times(double v) { return Fmt("×%.2f", v); }
std::string FirstChar(const char* s) { unsigned c; const int n = ImTextCharFromUtf8(&c, s, nullptr); return n > 0 ? std::string(s, n) : std::string(); }
void Arrow(float cx, float cy, float s, bool right, ImU32 c) {
    const float d = right ? s : -s;
    g.dl->AddTriangleFilled(g.P(cx + d * .6f, cy), g.P(cx - d * .4f, cy - s * .8f), g.P(cx - d * .4f, cy + s * .8f), c);
}
// a filled band between two ellipses (angle, radius → screen through `to`), used for the wedges
template <class F> void Sector(F to, float t0, float t1, float r0, float r1, ImU32 col, int steps) {
    for (int k = 0; k < steps; ++k) {
        const float a0 = t0 + (t1 - t0) * k / steps, a1 = t0 + (t1 - t0) * (k + 1) / steps;
        const ImVec2 p0 = to(a0, r0), p1 = to(a0, r1), p2 = to(a1, r1), p3 = to(a1, r0);
        g.dl->AddQuadFilled(g.P(p0.x, p0.y), g.P(p1.x, p1.y), g.P(p2.x, p2.y), g.P(p3.x, p3.y), col);
    }
}
// one line of text cut to a width, with "…"
std::string Clip(ImFont* f, float px, const char* src, float w) {
    const std::string shown = abyss_i18n::Tr(src); const char* s = shown.c_str();   //  i18n: cut the text that is drawn
    if (TextW(f, px, s) <= w) return s;
    std::string out;
    for (const char* p = s; *p;) {
        unsigned c; const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        if (TextW(f, px, (out + std::string(p, n) + "…").c_str()) > w) break;
        out.append(p, n); p += n;
    }
    return out + "…";
}

// ---- curse cards
ImVec2 CardPos(int i) { return {kListX + (i % kCols) * (kCardW + kCardGapX), kGridY + (i / kCols) * (kCardH + kCardGapY)}; }
const char* TierName(Tier t) { return t == Tier::Reuse ? "直接用" : t == Tier::Tweak ? "改一改" : "新做"; }
ImU32 TierColor(Tier t) { return t == Tier::Reuse ? C_BOOST : t == Tier::Tweak ? C_GOLD : C_COST; }
ImVec2 AchPos(int i) { return {kListX + (i % kAchCols) * (kAchW + kAchGapX), kAchY + (i / kAchCols) * (kAchH + kAchGapY)}; }

// ---- icons: cells of the YY_ICONS atlases, looked up by sprite name
const yongye_icons::Cell* FindCell(const char* name) {
    int lo = 0, hi = yongye_icons::kCellCount - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2, c = strcmp(yongye_icons::kCells[mid].name, name);
        if (!c) return &yongye_icons::kCells[mid];
        if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
    return nullptr;
}
// Inserting a name shifts every later icon index. An older abyss_ui.pak would then show a
// neighbouring icon. Match the name to the pixels in the loaded pack
// (Cell.px). Art the pack
// does not have draws nothing (the caller's fallback). A header without px keeps its own cells.
struct PakCells { const SpriteBank* sp = nullptr; std::vector<short> at; int moved = 0, missing = 0; };
PakCells gPakCells;
const PakCells& MapPakCells(const SpriteBank* sp) {
    if (gPakCells.sp == sp && sp) return gPakCells;
    gPakCells = {sp, {}, 0, 0};
    const std::vector<uint64_t>* hs = sp ? &sp->IconCellHashes() : nullptr;
    if (!hs || hs->empty()) return gPakCells;
    std::unordered_map<uint64_t, short> where;
    for (size_t k = hs->size(); k-- > 0;) if ((*hs)[k]) where[(*hs)[k]] = short(k);   // the first cell of equal art
    gPakCells.at.resize(yongye_icons::kCellCount);
    for (int i = 0; i < yongye_icons::kCellCount; ++i) {
        const auto& c = yongye_icons::kCells[i];
        if (!c.px || (c.cell < hs->size() && (*hs)[c.cell] == c.px)) { gPakCells.at[i] = short(c.cell); continue; }
        const auto it = where.find(c.px);
        gPakCells.at[i] = it == where.end() ? short(-1) : it->second;
        ++(it == where.end() ? gPakCells.missing : gPakCells.moved);
    }
    return gPakCells;
}
int PakCell(const yongye_icons::Cell* c) {
    const PakCells& m = MapPakCells(g.sp);
    return m.at.empty() ? int(c->cell) : int(m.at[size_t(c - yongye_icons::kCells)]);
}
// "T" / "U" / "E" / "W" (+ a hero digit, + "~x") stand for hero h's 技艺 / 绝招 / emblem / weapon art (the DLC
// heroes' own art too, from the DLC menu atlas; before they showed stand-ins)
std::string IconName(const char* tok, int h) {
    if (!tok || !*tok) return "";
    if (h < 0 || !strchr("TUEW", tok[0])) return tok;
    const char* rest = tok + 1;
    if (*rest >= '0' && *rest <= '9') h = *rest++ - '0';
    if (tok[0] == 'W') return kHeroes[h].weaponIcon;
    char b[24];
    sprintf_s(b, "M%d%s", (tok[0] == 'T' ? 41150 : tok[0] == 'U' ? 41200 : 41120) + h, rest);
    return b;
}
bool IconColour(const std::string& name) { const auto* c = FindCell(name.c_str()); return c && c->colour; }
// coloured art draws as is (col = white, dimmed); line glyphs take `col` as their tint
bool DrawIcon(const std::string& name, float cx, float cy, float px, ImU32 col) {
    const auto* c = FindCell(name.c_str());
    if (!c) return false;
    const int cell = PakCell(c);
    if (cell < 0) return false;
    const char* atlas = px * g.s <= 56 ? "YY_ICONS_S" : "YY_ICONS_M";
    const Sprite& t = g.sp->Get(atlas);
    if (!t) return false;
    const int rows = std::max(1, int(t.h * yongye_icons::kCols / t.w + .5f));   // the pak's own rows (square cells)
    const int cx_ = cell % yongye_icons::kCols, cy_ = cell / yongye_icons::kCols;
    if (cy_ >= rows) return false;
    const float iu = .5f / t.w, iv = .5f / t.h, u = 1.f / yongye_icons::kCols, v = 1.f / rows;
    Img(atlas, cx - px * .5f, cy - px * .5f, px, px, col, {cx_ * u + iu, cy_ * v + iv}, {(cx_ + 1) * u - iu, (cy_ + 1) * v - iv});
    return true;
}
// A node's icon: a single pick (惯用兵器, a borrowed 能力 …) shows what it holds.
std::string NodeIcon(const Def& d, int h, Rank v) {
    // not the game's item art ("I…", the 出击 pickers' rows): the map keeps its line glyphs
    if (const Choice* c = ChoiceIn(d); c && !IsMany(*c) && v && c->opts[LowBit(v)].icon[0] != 'I') return IconName(c->opts[LowBit(v)].icon, h);
    return IconName(d.icon, h);
}

// ---- a node's details, the game's way. A line "名称=数值" is
// a stat (an optional "{icon}" first: the game's own element / ailment / status art, drawn beside the value; picked by
// tree_undertaker_r2.py STAT_ICON); any other line is a sentence that follows the description; "## " opens a section
// (点按 / 长按). In a section the sentences come first, then its stats as a table: the name left, the value right.
struct DetailRow { int kind; std::string icon, label, value; };   // kind: 0 a section, 1 a sentence, 2 a stat
// (an English tree tip half Chinese): a node's text is translated whole, then cut. The
// tables hold each text whole only, so cut first, the first line and most 名称 / 数值 pieces found no row and stayed Chinese.
// The translations keep the layout; only the marks differ: "‧ " (zh-TW), "＝" (ja), " = " (en).
std::string Shown(const char* s) { return s ? abyss_i18n::Tr(s) : std::string(); }
std::string FirstLine(const char* s) { std::string t = Shown(s); t.resize(std::min(t.size(), t.find('\n'))); return t; }
std::string Trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::vector<DetailRow> DetailRows(const char* effect, int h, bool firstSection) {
    std::vector<DetailRow> out;
    size_t from = 0;   // the current section's first row
    auto settle = [&]() { std::stable_partition(out.begin() + from, out.end(), [](const DetailRow& r) { return r.kind != 2; }); };
    const std::string shown = Shown(effect);
    for (const char* q = effect ? strchr(shown.c_str(), '\n') : nullptr; q;) {   // the first line is the effect itself
        const char* s = q + 1;
        q = strchr(s, '\n');
        std::string line = q ? std::string(s, q) : std::string(s);
        if (line.rfind("## ", 0) == 0) {
            settle();
            if (firstSection) return out;
            out.push_back({0, "", line.substr(3), ""});
            from = out.size();
            continue;
        }
        for (const char* dot : {"· ", "‧ ", "・ "}) if (line.rfind(dot, 0) == 0) { line.erase(0, strlen(dot)); break; }
        DetailRow r{1, "", "", ""};
        if (line.size() > 2 && line[0] == '{')
            if (const size_t e = line.find('}'); e != std::string::npos) { r.icon = IconName(line.substr(1, e - 1).c_str(), h); line.erase(0, e + 1); }
        size_t eq = line.find('='), eqLen = 1;
        if (const size_t wide = line.find("＝"); wide < eq) { eq = wide; eqLen = strlen("＝"); }
        if (eq != std::string::npos) { r.kind = 2; r.label = Trimmed(line.substr(0, eq)); r.value = Trimmed(line.substr(eq + eqLen)); }
        else r.label = line;
        if (!r.label.empty()) out.push_back(r);
    }
    settle();
    return out;
}
// Text never draws below kMinReadablePx. To keep wrapped lines from overlapping,
// anything that measures its wrapping or height has to use this size, not the requested one
float DrawnPx(float px) { return std::max(px, kMinReadablePx); }
// One stat at (x, y), `w` wide: the name left, the value right with its icon just before it; a value too long for the
// room the name leaves wraps, each line right-aligned. Measures only when !draw. Returns the height, `padY` above and below.
float StatLine(ImFont* f, float px, float x, float y, float w, float padY, const DetailRow& r, ImU32 nameCol, ImU32 valueCol, float a, bool draw) {
    const float lh = px * 1.45f, nameW = TextW(f, px, r.label.c_str());
    const float ic = r.icon.empty() ? 0.f : px * (r.icon[0] == 'S' ? 1.65f : 1.3f);   // the diamond status art has a wide frame
    const float room = std::max(w * .45f, w - nameW - 28 - (ic > 0 ? ic + 4 : 0.f));
    const std::vector<std::string> vl = Wrap(f, DrawnPx(px), r.value.c_str(), room);
    // a name too long for what the value leaves (translations) wraps there instead of running under the value
    float vw = 0;
    for (const std::string& s : vl) vw = std::max(vw, TextW(f, px, s.c_str()));
    const float nameRoom = w - vw - 28 - (ic > 0 ? ic + 4 : 0.f);
    const std::vector<std::string> nl = nameW > nameRoom ? Wrap(f, DrawnPx(px), r.label.c_str(), std::max(nameRoom, w * .3f)) : std::vector<std::string>{r.label};
    const float h = std::max({1.f, float(vl.size()), float(nl.size())}) * lh + 2 * padY;
    if (!draw) return h;
    const float ty = y + padY;
    for (size_t i = 0; i < nl.size(); ++i) Text(f, px, x, ty + i * lh, nameCol, nl[i].c_str());
    for (size_t i = 0; i < vl.size(); ++i) Text(f, px, x + w, ty + i * lh, valueCol, vl[i].c_str(), 1.f);
    if (ic > 0) {
        const float vw = vl.empty() ? 0.f : TextW(f, px, vl[0].c_str());
        DrawIcon(r.icon, x + w - vw - 4 - ic * .5f, ty + px * .6f, ic, Tint(255, 255, 255, a));
    }
    return h;
}

// ---- map geometry: generated into yongye_tree.h (map units, the hub at 0,0; the camera scales and pans it)
constexpr float kZoomMax = 1.6f, kHub = 60;   // the emblem disc 96 -> 60
// (雾): only a hint of each branch's hue left on pale grey-violet
constexpr Rgb kBranchTint[kBranchCount] = {{214, 190, 170}, {166, 190, 226}, {194, 176, 230}, {172, 204, 192}};
constexpr Rgb kStarTint[kBranchCount] = {{232, 194, 124}, {138, 180, 240}, {178, 150, 242}, {142, 208, 164}};   // 星脉
Rgb ArmTint(int arm) { return YongyeUI::frameStyle == 8 ? kStarTint[arm] : kBranchTint[arm]; }
constexpr Rgb kDirTint[kDirMax] = {{236, 186, 104}, {116, 196, 236}, {228, 96, 100}, {244, 228, 156}, {170, 162, 210}, {150, 210, 160}};
float gGrow = 1;   // the hero tree grows out of the emblem after a switch
float gDetail[kSlotTotal];   // 星图: 0 a node drawn as a star (zoomed out), 1 its frame and icon (zoomed in / under the mouse)
bool gInMap = false;         // 星图: DrawNode called by the map itself (not a card or a list)
// 星图: each change shows node by node. Lighting: the spark
// leaves the parent at gOnAt and lands gOnDur later (the node lit from .9 of it); going out: the node goes dark at gOffAt and
// its line drains back into the parent over gOffDur. Until gSwAt a node shows gShowSt (NodeState, while the map draws: gStOv).
int8_t gShowSt[kSlotTotal], gWasSt[kSlotTotal];
float gSwAt[kSlotTotal], gOnAt[kSlotTotal], gOnDur[kSlotTotal], gOffAt[kSlotTotal], gOffDur[kSlotTotal];
bool gStOv = false;
int gAnimKey = -1;
float gAnimSeen = -1;
struct AnimInit { AnimInit() { for (int j = 0; j < kSlotTotal; ++j) { gShowSt[j] = -1; gOnAt[j] = gOffAt[j] = -99; } } } gAnimInit;
float LitFlare(int id, float t) { const float a = t - gOnAt[id] - gOnDur[id] * .9f; return a >= 0 && a < .9f ? std::sin(kPi * a / .9f) : 0.f; }   // as its light lands
float OutFade(int id, float t) { const float a = t - gOffAt[id]; return a >= 0 && a < .6f ? 1 - Ease(a / .6f) : 0.f; }   // a star just gone out
ImVec4 gNameBox[kSlotTotal]; int gNameBoxes = 0;   // node names drawn this frame (a later name that would overlap stays hidden)
//  字号: the star map's branch titles (their glyphs' extent), placed before the node names so a name keeps off them
// (from 120 % up 静默祈祷 sat on 能力 · 感知力量)
ImVec4 gTitleBox[4]; int gTitleBoxes = 0;
bool OnTitle(float x0, float y0, float x1, float y1) {
    for (int k = 0; k < gTitleBoxes; ++k) {
        const ImVec4& b = gTitleBox[k];
        if (b.z > x0 && b.x < x1 && b.w > y0 && b.y < y1) return true;
    }
    return false;
}

struct Bounds { float x0, y0, x1, y1; };
// the rim's radius on hero h's map, just outside the farthest nodes
bool StarMap() { return YongyeUI::frameStyle == 8; }
bool gStarChart = true;   //  星图: 星脉 drawn as a star chart (straight lines, stars, the sky)
//the nodes, lines and layout back to 星脉's (icons at any zoom,
// curves, the even layout); the sky, the moving background, meteors and the node-by-node lighting stay (StarFx)
bool gStarDots = false;
bool StarFx() { return StarMap() && gStarChart; }
bool StarChart() { return StarFx() && gStarDots; }
//  every edge one straight line from the parent's frame to the
// child's (no shared stems splitting on the way); the layout is scripts/tree/even_layout.py
bool gStarLines = true;
bool StarLines() { return StarMap() && gStarLines; }
// 星脉: half the height of the nodes' box (the orbits and stars scale with it)
float RimR(int h) { return StarMap() ? (kStarBox[h][3] - kStarBox[h][1]) * .5f : kHeroOuter[h] + 50; }
Bounds TreeBounds(int h) {   // hero h's round map with its rim and the titles just outside it
    const int st = YongyeUI::frameStyle;
    if (st == 8) {   // the nodes' box with each branch's title past it (side titles ~200 wide, top / bottom ~40 high)
        Bounds b{kStarBox[h][0], kStarBox[h][1], kStarBox[h][2], kStarBox[h][3]};
        const float* t = &kStarTitle[h][0][0];
        if (t[1] < 0) b.y0 = std::min(b.y0, t[1] - 44);
        if (t[2] > 0) b.x1 = std::max(b.x1, t[2] + 210);
        if (t[5] > 0) b.y1 = std::max(b.y1, t[5] + 44);
        if (t[6] < 0) b.x0 = std::min(b.x0, t[6] - (StarChart() ? 150 : 210));   // 星图: the left title is only ever 「出击 N点」
        const float hx = std::max(-b.x0, b.x1), hy = std::max(-b.y0, b.y1);   // even round the middle
        return {-hx, -hy, hx, hy};
    }
    const float out = st >= 2 && st <= 5 ? kRingArt[st - 2].out / kRingArt[st - 2].in : st >= 6 ? 1.06f : 1.02f;   // the band's outer edge
    const float r = st == 8 ? RimR(h) + 46 : RimR(h) * out + 52;
    return {-r, -r, r, r};
}
float ZoomFit(int h) {
    const Bounds B = TreeBounds(h);
    return std::min((kMapY1 - kMapY0) / (B.y1 - B.y0), (kMapX1 - kMapX0) / (B.x1 - B.x0));
}
float ZoomStart(int h) { return std::min(ZoomFit(h), 1.1f); }
ImVec2 BasePos(int id) { return StarMap() ? ImVec2(kStarXY[id][0], kStarXY[id][1]) : ImVec2(kSlots[id].x, kSlots[id].y); }
ImVec2 MapPos(int id) { const ImVec2 p = BasePos(id); return {p.x * gGrow, p.y * gGrow}; }
ImVec2 StartCam(int h) {   // 星脉 opens on its box's middle (the middle itself)
    if (!StarMap()) return {0, 0};
    const Bounds b = TreeBounds(h);
    return {(b.x0 + b.x1) * .5f, (b.y0 + b.y1) * .5f};
}
bool IsRoot(int id) { return kSlots[id].par[0] < 0; }
const char* PickNoun(int id) { return IsFormRoot(id) ? "技艺" : IsPassRoot(id) ? "能力" : "绝招"; }   // picking a form makes it the 技艺
const Option& PickOpt(int id, int k) { const Choice* c = ChoiceIn(kDefs[id]); return c->opts[std::clamp(k, 0, c->count - 1)]; }
const char* FormNeedName(int id) {   // the 技艺 a node works with (the first, if several)
    const int root = kFormRoot[kSlotHero[id]];
    const uint32_t n = kFormNeed[id];
    if (root < 0 || !n) return "";
    int f = 0;
    while (!((n >> f) & 1)) ++f;
    return PickOpt(root, f).name;
}
const char* PassNeedName(int id) {   // the 能力 a node works with (the first, if several)
    const int root = kPassRoot[kSlotHero[id]];
    const uint32_t n = kPassNeed[id];
    if (root < 0 || !n) return "";
    int f = 0;
    while (!((n >> f) & 1)) ++f;
    return PickOpt(root, f).name;
}
bool IsPicker(const Def& d) { return d.choice && kChoices[d.choice].kind == Pick::Borrow; }
float NodeSize0(const Def& d, int id);
float NodeSize(const Def& d, int id) { return NodeSize0(d, id) * (StarMap() ? .85f : 1.f); }   // 星脉 nodes smaller
float NodeSize0(const Def& d, int id) {
    if (IsUltRoot(id)) return 80;   // the 绝招 node: the big one
    if (IsFormRoot(id) || IsPassRoot(id)) return 72;  // the 技艺 form node, the 能力 pick
    if (IsInfo(id)) return IsRoot(id) ? 72.f : 58.f;   // a branch's info node; a free hub inside a branch (携带道具)
    if ((d.flags & kFlagAttr) || IsRoot(id) || IsPicker(d)) return 66;
    if (d.flags & kFlagKey) return 62;
    if (d.choice) return 54;
    return 48;
}
Rgb NodeTint(int id) { return ArmTint(kSlots[id].arm); }
bool BigKind(const Def& d) { return d.flags & kFlagKey; }
bool RoundKind(const Def& d, int id) { return d.choice || (d.flags & (kFlagKey | kFlagAttr)) || IsRoot(id); }
constexpr float kLockedScale = .74f;   // locked nodes are drawn this much smaller (keys, attributes and roots keep their size)
float LockedScale(const Def& d, int id) { return (d.flags & (kFlagKey | kFlagAttr)) || IsRoot(id) || IsPicker(d) ? .9f : kLockedScale; }
float AngleOf(int id) { const ImVec2 p = BasePos(id); return std::atan2(p.x, -p.y); }   // 0 = up, clockwise
// a 星脉 edge from p to j is an S along its branch: both ends lean from the chord toward the branch's axis (less
// when the chord runs back against it, so it never loops)
float StarTan(int p, int j) {
    const ImVec2 a = BasePos(p), b = BasePos(j);
    const float c = std::atan2(b.x - a.x, -(b.y - a.y)), d = std::remainder(kSlots[j].arm * kPi / 2 - c, 2 * kPi);
    return c + .6f * std::clamp((kPi - std::abs(d)) / (kPi / 2), 0.f, 1.f) * d;
}
// Where a node's tag goes: 0 below, 1 right, -1 left (2 above). Across the way out from the hub, so it never sits on the
// next node; in 星脉, away from its own edges.
float gStarWay[kSlotTotal][12];   // the ways the drawn lines leave each node (0 = up, clockwise), this frame
int gStarWays[kSlotTotal];
ImVec2 gLinePt[8192];   // this frame's drawn line points (星脉), for the names to keep off
int gLinePts;
int TagSide(int id) {
    if (StarMap()) {
        const ImVec2 p = BasePos(id);
        float out[40];   // the ways its edges leave it (0 = up, clockwise)
        int n = 0;
        if (gStarWays[id] > 0) for (int k = 0; k < gStarWays[id]; ++k) out[n++] = gStarWay[id][k];
        else {
        auto chord = [&](ImVec2 q) { return std::atan2(q.x - p.x, -(q.y - p.y)); };
        if (kSlots[id].par[0] < 0) out[n++] = chord({0, 0});   // the spoke from the middle
        else out[n++] = StarTan(kSlots[id].par[0], id) + kPi;   // back along its own edge
        for (int j = 0; j < kSlotTotal && n < 40; ++j)
            for (int q : kSlots[j].par) { if (q < 0) break; if (q == id) out[n++] = StarTan(id, j); }
        }
        constexpr float kWay[4] = {kPi, kPi / 2, -kPi / 2, 0}, kPref[4] = {.25f, .12f, .12f, 0};
        constexpr int kSide[4] = {0, 1, -1, 2};
        int best = 0;
        float bestS = -1;
        for (int s = 0; s < 4; ++s) {
            float m = kPi;
            for (int k = 0; k < n; ++k) m = std::min(m, std::abs(std::remainder(out[k] - kWay[s], 2 * kPi)));
            m = std::min(m, 1.2f);   // clear enough: then below, the sides, above
            if (m + kPref[s] > bestS) { bestS = m + kPref[s]; best = s; }
        }
        return kSide[best];
    }
    const float a = AngleOf(id), x = std::sin(a), y = -std::cos(a);
    if (std::abs(x) > std::abs(y) * .9f) return 0;
    return x >= -.05f ? 1 : -1;
}
// The 二选一 … 四选一 a set member is under
const char* SetRule(int s) {
    static const char* const n[] = {"", "", "二选一", "三选一", "四选一", "五选一", "六选一"};
    return n[std::clamp(SetSize(s), 0, 6)];
}

// Where an effect comes from, in words (no IDs: those live in the design lists)
std::string SourceText(const char* src, bool hero) {
    std::string out;
    auto add = [&](const char* s) { if (out.find(s) == std::string::npos) out += (out.empty() ? "" : " · ") + std::string(s); };
    for (const char* p = src; *p;) {
        while (*p == ' ') ++p;
        const char* e = p; while (*e && *e != ' ') ++e;
        const std::string tok(p, e);
        if (tok.empty()) break;
        if (tok == "n") add("新效果（要新写）");
        else if (tok == "x") add("新机制（要改动作，工作量大）");
        else if (tok[0] == 'h') add(hero ? "英雄遗物" : "原英雄遗物，改成通用");
        else if (tok[0] == 'w') add("局内现成效果");
        else if (tok[0] == 'r') add("原版遗物");
        else add(tok.c_str());
        p = e;
    }
    return out;
}
ImU32 SourceColor(const char* s) { return strchr(s, 'x') ? C_COST : *s == 'n' ? C_GOLD : *s == 'm' || *s == 'w' ? C_BLUE : C_BOOST; }
const char* SourceShort(const char* s) {
    return *s == 'r' ? "原版遗物" : *s == 'h' ? "英雄遗物" : *s == 'w' ? "现成效果" : *s == 'x' ? "新机制" : *s == 'n' ? "新效果" : "原版";
}

// ---- 结算 layout: rows, the total, the level bar and the button stack from the top; the panel is centred
constexpr float kResX = 470, kResW = 980, kResRowH = 46;
struct ResGeo { float y, h, rows, total, level, btn; };
ResGeo ResLayout(int rows) {
    ResGeo r{};
    r.h = 168 + rows * kResRowH + 12 + 80 + 150 + 96;
    r.y = std::round(540 - r.h / 2);
    r.rows = r.y + 168; r.total = r.rows + rows * kResRowH + 12; r.level = r.total + 80 + 36; r.btn = r.y + r.h - 86;
    return r;
}

// ---- saved builds: "slot:hex," for every slot holding points ("-" = a used preset with nothing in it)
std::wstring BuildOut(const Build& b) {
    std::wstring s;
    wchar_t t[48];
    for (int j = 0; j < kSlotTotal; ++j) if (b.v[j]) { swprintf_s(t, L"%d:%llX,", j, static_cast<unsigned long long>(b.v[j])); s += t; }
    return s;
}
// an ini build is read at the largest layout it may come from (tree 37 had more slots than now), then moved by
// FromPrev / FromLast or copied; reading straight into a Build dropped the slots past kSlotTotal (送葬者's, the last hero)
inline constexpr int kReadSlots = std::max({kSlotTotal, kLastSlotTotal, kPrevSlotTotal, kSlots52, kSlots53, kSlots54, kSlots55, kSlots56, kSlots57, kSlots58, kSlots59, kSlots60, kSlots61, kSlots62, kSlots63, kSlots64, kSlots65, kSlots66, kSlots67, kSlots68, kSlots69, kSlots70, kSlots71, kSlots72});
struct RawBuild { Rank v[kReadSlots]{}; };
void BuildIn(const wchar_t* p, RawBuild& b) {
    b = RawBuild{};
    while (*p) {
        wchar_t* e = nullptr;
        const long id = wcstol(p, &e, 10);
        if (e == p || *e != L':') return;
        p = e + 1;
        const unsigned long long v = _wcstoui64(p, &e, 16);
        if (e == p) return;
        if (id >= 0 && id < kReadSlots) b.v[id] = v;
        p = e;
        if (*p == L',') ++p;
    }
}
// a node with fewer ranks now (恍惚延绵 2 -> 1) keeps what still fits instead of making Valid clear the whole hero
void ClampRanks(Build& b) {
    for (int j = 0; j < kSlotTotal; ++j) if (kDefs[j].choice <= 0 && b.v[j] > kDefs[j].ranks) b.v[j] = kDefs[j].ranks;
}
// a build of kPrevTreeVersion (tree 46, 2.8.1) read slot by slot, each point moved to its node's slot now (new nodes start empty);
// when a node that now costs more puts it over the level, that node (and what hangs under it) gives its points back
void FromPrev(const RawBuild& old, Build& b, int h, int level) {
    b = Build{};
    for (int j = 0; j < kSlotTotal; ++j) if (kFromPrev[j] >= 0) b.v[j] = old.v[kFromPrev[j]];
    ClampRanks(b);
    if (BuildSpent(h, b) <= level) return;
    for (int j : kCostUp) if (j >= 0) b.v[j] = 0;
    Prune(b);
}
// a test save of the layout before (kLastTreeVersion): each node's points moved to its slot now (matched by name); new nodes empty
void FromLast(const RawBuild& old, Build& b, const int16_t* slots) {
    b = Build{};
    for (int j = 0; j < kSlotTotal; ++j) if (slots[j] >= 0) b.v[j] = old.v[slots[j]];
    ClampRanks(b);
    Prune(b);
}
// this layout's build: the first kSlotTotal slots as saved
void FromSame(const RawBuild& old, Build& b) {
    b = Build{};
    for (int j = 0; j < kSlotTotal; ++j) b.v[j] = old.v[j];
}
// Tree 73: 执行者's own option of 潜在能力倾向 (大狗嚼嚼嚼, the 7th) is gone; 跳跃攻击, the 8th until then, is the 7th now. Before 跳跃攻击 came there was no 8th.
void MoveLean(Build& b, int h) {
    if (h != 7) return;
    for (int j = HeroFrom(h); j < HeroTo(h); ++j)
        if (!strcmp(kDefs[j].name, "潜在能力倾向")) b.v[j] = (b.v[j] & 0x3F) | ((b.v[j] >> 7 & 1) << 6);
}
void ReadBuild(const wchar_t* text, Build& b, int h, int level, bool moved, const int16_t* last) {
    RawBuild raw;
    BuildIn(text, raw);
    if (moved) FromPrev(raw, b, h, level);
    else if (last) FromLast(raw, b, last);
    else FromSame(raw, b);
    if (moved || last) MoveLean(b, h);
    FitPicks(b, h);
    FitCarryLevel(b, h, level);
}
constexpr int kIniBuf = 8192;
std::wstring gSaved[kHeroCount * (1 + kPresets)];   // what the ini holds now, so Save() only writes what changed
bool gSavedKnown = false;

}  // namespace

// ============================================================ lifecycle
void YongyeUI::Init(const SpriteBank* sprites, ImFont* body, ImFont* bold, const std::wstring& iniPath) {
    sp_ = sprites; body_ = body; bold_ = bold; ini_ = iniPath;
    if (const PakCells& m = MapPakCells(sprites); !m.at.empty()) iconMoved = m.moved, iconMissing = m.missing;
    Load();
    views_[0].zoom = views_[0].zoomTarget = ZoomStart(hero);
    views_[0].cam = views_[0].camTarget = StartCam(hero);
}

void YongyeUI::Open() {
    if (visible_ && !closing_) return;
    Load();
    if (kTalentPage) tab_ = kTabHero;
    Emit(AbyssUiCue::PanelOpen);
    visible_ = true; closing_ = false;
    heroView_ = hero;
    if (openT_ <= 0) {
        time_ = 0; cardPos_ = {-1, -1};
        views_[0] = View{}; views_[0].zoom = views_[0].zoomTarget = ZoomStart(heroView_);
        views_[0].cam = views_[0].camTarget = StartCam(heroView_);
        if (TreeTab()) { const View& v = views_[0]; cam_ = v.cam; camTarget_ = v.camTarget; zoom_ = v.zoom; zoomTarget_ = v.zoomTarget; nodeFocus_ = v.focus; }
    }
    dialog_ = dialogPressed_ = false; dialogT_ = 0;
    CloseFly();
    route_ = routeHover_ = -1; listKeys_ = true;
    tabX_ = tabFrom_ = kListX + tab_ * (kTabW + kTabGap); tabT_ = tabFade_ = 1;
    guide_.at = -1; guide_.in = 0;
    guideDue_ = guideForce_ || (kTalentPage && !uiguide::Seen(guideIni, L"tree"));   //  新手引导
}

//  新手引导 (ui_guide.h): for someone who knew the old relics: where the points come from, that the hero's own relic
// effects are lit here now, the 技艺 that switch, 出击 (what used to be the 出击时 relics), 预设
void YongyeUI::GuideStart(int from) {
    CloseFly(); hover_ = -1; dragging_ = pressing_ = false;
    const int hv = heroView_;
    std::vector<uiguide::Step> v;
    {   // 剩余点数 and its number, centred over 预设 / 重置本页 (DrawHeader), under 字号
        const float m = kPresetX + (kResetX + kResetW - kPresetX) * .5f;
        v.push_back({m - 120, 46, 240, 30, "天赋点", "出击获得夜烬，每升一级得一点。\n每个英雄分开算。"});
    }
    {   // the hero in the middle and the first ring round it
        const ImVec2 c = ToScreen(0, 0);
        const float k = zoom_ / ZoomStart(hv), rx = 230 * k, ry = 190 * k;
        v.push_back({c.x - rx, c.y - ry, 2 * rx, 2 * ry, "点亮天赋", "角色专属的遗物效果移到了这里。\n从中间往外点亮。"});
    }
    float r[4];
    {   // b: a hero whose 技艺 switches (kFormRoot): its node; any other: its 技艺
        // node next to the middle, naming the heroes that can
        int id = kFormRoot[hv];
        if (id < 0) {
            const ImVec2 c = ToScreen(0, 0);
            float best = 1e9f;
            for (int j = HeroFrom(hv); j < HeroTo(hv); ++j) {
                if (!Shown(j) || kSlots[j].arm != 1) continue;
                const ImVec2 p = MapPos(j), s = ToScreen(p.x, p.y);
                const float d = (s.x - c.x) * (s.x - c.x) + (s.y - c.y) * (s.y - c.y);
                if (d < best) { best = d; id = j; }
            }
        }
        if (id >= 0 && NodeBox(id, r)) {
            std::string t;
            if (kFormRoot[hv] >= 0) {
                t = "点这里切换技艺，不花点数。";
                const bool u = kUltCount[hv] > 1, p = kPassRoot[hv] >= 0;
                if (u || p) t += u && p ? "绝招和能力也一样。" : u ? "绝招也一样。" : "能力也一样。";
            } else {
                for (int h = 0; h < kHeroCount; ++h)
                    if (kFormRoot[h] >= 0) { if (!t.empty()) t += "、"; t += kHeroes[h].name; }
                t += "可以切换技艺，不花点数。";
            }
            v.push_back({r[0], r[1], r[2], r[3], "切换技艺", t});
        }
    }
    if (ArmBox(3, r)) v.push_back({r[0], r[1], r[2], r[3], "出击", "出击时带的道具和初始武器。"});
    v.push_back({kPresetX, kTabY, kPresetW, kTabH, "预设", "每个英雄可以存几套加点。"});
    uiguide::Start(guide_, std::move(v), from);
    guide_.backKey = "Esc";
    guideDue_ = guideForce_ = false;
}
bool YongyeUI::GuideFrame(const UiInput& in) {
    if (guideDue_ && !closing_ && openT_ >= 1 && TreeTab() && !RouteMode() && fly_ == kFlyNone && !dialog_ && !imp_ && !result_ && nameRow_ < 0 && !pressing_)
        GuideStart(0);
    uiguide::Tick(guide_, dt_);
    if (closing_ || !guide_.Live()) return false;
    const uiguide::Result r = uiguide::Input(guide_, in, guideMouse_);
    if (r == uiguide::kDone) { uiguide::SetSeen(guideIni, L"tree", true); Emit(AbyssUiCue::Confirm); }
    else if (r == uiguide::kNext) Emit(AbyssUiCue::Navigate);
    return true;   // this frame's keys were the guide's, the last press too
}
bool YongyeUI::NodeBox(int id, float* r) const {
    if (id < HeroFrom(heroView_) || id >= HeroTo(heroView_) || !Shown(id)) return false;
    const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
    const float h = NodeSize(D(id), id) * zoom_ * NodeBoost() * .5f;
    r[0] = s.x - h - 22; r[1] = s.y - h - 12; r[2] = 2 * h + 44; r[3] = 2 * h + 46;   // its name under it
    return r[0] > kMapX0 && r[1] > kMapY0 && r[0] + r[2] < kMapX1 && r[1] + r[3] < kMapY1;
}
bool YongyeUI::ArmBox(int arm, float* r) const {
    const int hv = heroView_;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    auto add = [&](float ax, float ay, float bx, float by) { x0 = std::min(x0, ax); y0 = std::min(y0, ay); x1 = std::max(x1, bx); y1 = std::max(y1, by); };
    for (int id = HeroFrom(hv); id < HeroTo(hv); ++id) {
        if (!Shown(id) || kSlots[id].arm != arm) continue;
        const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
        const float h = NodeSize(D(id), id) * zoom_ * NodeBoost() * .5f;
        add(s.x - h - 10, s.y - h - 10, s.x + h + 10, s.y + h + 10);
    }
    if (x0 > x1) return false;
    if (StarMap()) {   //its title  beside / over the point it starts from
        const ImVec2 c = ToScreen(0, 0), s = ToScreen(kStarTitle[hv][arm][0] * gGrow, kStarTitle[hv][arm][1] * gGrow);
        if (std::abs(s.y - c.y) > std::abs(s.x - c.x)) add(s.x - 90, s.y - 34, s.x + 90, s.y + 34);
        else if (s.x < c.x) add(s.x - 160, s.y - 20, s.x + 10, s.y + 20);
        else add(s.x - 10, s.y - 20, s.x + 160, s.y + 20);
    }
    x0 = std::max(x0, kMapX0 + 10); y0 = std::max(y0, kMapY0 + 10); x1 = std::min(x1, kMapX1 - 10); y1 = std::min(y1, kMapY1 - 10);
    if (x1 - x0 < 20 || y1 - y0 < 20) return false;
    r[0] = x0; r[1] = y0; r[2] = x1 - x0; r[3] = y1 - y0;
    return true;
}

void YongyeUI::Close() { if (!closing_) Emit(AbyssUiCue::PanelClose); closing_ = true; }

void YongyeUI::SetTab(int t) {
    if (t == tab_) return;
    if (TreeTab()) views_[0] = {cam_, camTarget_, zoom_, zoomTarget_, nodeFocus_};
    tabFrom_ = tabX_; tabT_ = 0; tab_ = t; tabFade_ = 0;
    if (TreeTab()) {
        const View& v = views_[0];
        cam_ = v.cam; camTarget_ = v.camTarget; zoom_ = v.zoom; zoomTarget_ = v.zoomTarget; nodeFocus_ = v.focus;
    }
    CloseFly(); hover_ = -1; dragging_ = pressing_ = false;
    Emit(AbyssUiCue::PageSwitch);
}

void YongyeUI::Load() {
    if (ini_.empty()) return;
    const wchar_t* sec = L"EldenNRNightCurse"; const wchar_t* f = ini_.c_str();
    static wchar_t v[kIniBuf];
    auto hex = [&](const wchar_t* key) { GetPrivateProfileStringW(sec, key, L"0", v, 64, f); return uint32_t(wcstoul(v, nullptr, 16)); };
    curses = hex(L"Curses") & kAllCurses;
    hero = std::clamp(int(GetPrivateProfileIntW(sec, L"Hero", 0, f)), 0, kHeroCount - 1);
    relics = true;   // relics always count beside the 天赋 now
    progress = Progress{};
    progress.best = std::clamp(int(GetPrivateProfileIntW(sec, L"Best", -1, f)), -1, MaxLayers());
    GetPrivateProfileStringW(sec, L"Embers", L"0", v, 64, f);
    progress.embers = std::max(0LL, _wcstoi64(v, nullptr, 10));
    progress.runs = std::max(0, int(GetPrivateProfileIntW(sec, L"Runs", 0, f)));
    progress.clears = std::max(0, int(GetPrivateProfileIntW(sec, L"Clears", 0, f)));
    progress.curseClears = hex(L"CurseClears") & kAllCurses;
    progress.heroClears = hex(L"HeroClears") & ((1u << kHeroCount) - 1);
    progress.achDone = hex(L"Achievements") & ((1u << kAchCount) - 1);
    {   // 字号: the step nearest the saved percent
        const int pct = int(GetPrivateProfileIntW(sec, L"TextScale", 100, f));
        textStep = 0;
        for (int i = 1; i < kTextSteps; ++i) if (std::abs(kTextPct[i] - pct) < std::abs(kTextPct[textStep] - pct)) textStep = i;
    }
    // builds only count when they were saved for this tree layout, and never past what the level allows
    const int savedTree = int(GetPrivateProfileIntW(sec, L"Tree", 0, f));
    const bool moved = savedTree == kPrevTreeVersion;   // the slots moved (kFromPrev)
    const int16_t* last = savedTree == kTree72 ? kFrom72 : savedTree == kTree71 ? kFrom71 : savedTree == kTree70 ? kFrom70 : savedTree == kTree69 ? kFrom69 : savedTree == kTree68 ? kFrom68 : savedTree == kTree67 ? kFrom67 : savedTree == kTree66 ? kFrom66 : savedTree == kTree65 ? kFrom65 : savedTree == kTree64 ? kFrom64 : savedTree == kTree63 ? kFrom63 : savedTree == kTree62 ? kFrom62 : savedTree == kTree61 ? kFrom61 : savedTree == kTree60 ? kFrom60 : savedTree == kTree59 ? kFrom59 : savedTree == kTree58 ? kFrom58 : savedTree == kTree57 ? kFrom57 : savedTree == kTree56 ? kFrom56 : savedTree == kTree55 ? kFrom55 : savedTree == kTree54 ? kFrom54 : savedTree == kTree53 ? kFrom53 : savedTree == kTree52 ? kFrom52 : savedTree == kLastTreeVersion ? kFromLast : nullptr;
    const bool same = savedTree == kTreeVersion || moved || last;
    if (!same) {   // an older layout: its allocations mean nothing here
        WritePrivateProfileStringW(sec, L"Alloc", nullptr, f);
        for (int i = 1; i <= 3; ++i) { wchar_t key[16]; swprintf_s(key, L"Preset%d", i); WritePrivateProfileStringW(sec, key, nullptr, f); }
    }
    // an older layout's builds and presets are deleted here. Left in the ini, Save saw nothing to write (they read
    // as empty) while Tree became this version, and the next Load read them as this layout (预设 crash).
    for (int h = 0; h < kHeroCount; ++h) {
        wchar_t key[24];
        swprintf_s(key, L"Build%d", h);
        if (!same) WritePrivateProfileStringW(sec, key, nullptr, f);
        GetPrivateProfileStringW(sec, key, L"", v, kIniBuf, f);
        gSaved[h * (1 + kPresets)] = same ? v : L"";
        if (same) ReadBuild(v, progress.build[h], h, progress.Level(), moved, last);
        if (!Valid(progress, h)) progress.build[h] = Build{};
        for (int i = 0; i < kPresets; ++i) {
            swprintf_s(key, L"Preset%d_%d", h, i + 1);
            if (!same) WritePrivateProfileStringW(sec, key, nullptr, f);
            GetPrivateProfileStringW(sec, key, L"", v, kIniBuf, f);
            Preset& p = presets[h][i];
            p = Preset{};
            gSaved[h * (1 + kPresets) + 1 + i] = same ? v : L"";
            if (same && *v) { p.used = true; ReadBuild(v, p.build, h, progress.Level(), moved, last); }   // v26
            if (p.used && !ValidShape(p.build, h)) p = Preset{};   // a broken preset is dropped (the next Save clears it)
        }
        for (int i = 0; i < kPresets; ++i) {   //  改名 (RenamePreset / RenameVessel write them)
            swprintf_s(key, L"PresetName%d_%d", h, i + 1);
            GetPrivateProfileStringW(sec, key, L"", v, kIniBuf, f);
            presetName[h][i] = nametext::FromHex(v);
        }
        for (int i = 0; i < kVesselNames; ++i) {
            swprintf_s(key, L"VesselName%d_%d", h, i + 1);
            GetPrivateProfileStringW(sec, key, L"", v, kIniBuf, f);
            vesselName[h][i] = nametext::FromHex(v);
        }
    }
    gSavedKnown = true;
}

void YongyeUI::Save() {
    if (ini_.empty()) return;
    const wchar_t* sec = L"EldenNRNightCurse"; const wchar_t* f = ini_.c_str();
    wchar_t v[64];
    auto put = [&](const wchar_t* key, const wchar_t* fmt, auto x) { swprintf_s(v, fmt, x); WritePrivateProfileStringW(sec, key, v, f); };
    put(L"Curses", L"%X", unsigned(curses));
    put(L"Hero", L"%d", hero);
    put(L"Relics", L"%d", int(relics));
    put(L"Best", L"%d", progress.best);
    put(L"Embers", L"%lld", progress.embers);
    put(L"Runs", L"%d", progress.runs);
    put(L"Clears", L"%d", progress.clears);
    put(L"CurseClears", L"%X", unsigned(progress.curseClears));
    put(L"HeroClears", L"%X", unsigned(progress.heroClears));
    put(L"Achievements", L"%X", unsigned(progress.achDone));
    put(L"Tree", L"%d", kTreeVersion);
    put(L"TextScale", L"%d", kTextPct[std::clamp(textStep, 0, kTextSteps - 1)]);
    auto keep = [&](int slot, const wchar_t* key, const std::wstring& text) {
        if (gSavedKnown && gSaved[slot] == text) return;
        WritePrivateProfileStringW(sec, key, text.c_str(), f);
        gSaved[slot] = text;
    };
    for (int h = 0; h < kHeroCount; ++h) {
        wchar_t key[24];
        swprintf_s(key, L"Build%d", h);
        keep(h * (1 + kPresets), key, BuildOut(progress.build[h]));
        for (int i = 0; i < kPresets; ++i) {
            swprintf_s(key, L"Preset%d_%d", h, i + 1);
            const Preset& p = presets[h][i];
            std::wstring s = p.used ? BuildOut(p.build) : L"";
            if (p.used && s.empty()) s = L"-";
            keep(h * (1 + kPresets) + 1 + i, key, s);
        }
    }
    gSavedKnown = true;
}

// ============================================================ frame
void YongyeUI::Frame(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!visible_) return;
    // Windows repeats WM_MOUSEMOVE without a move (window shown, focus changes): only a real move takes the focus
    UiInput in = raw;
    const ImVec2 lastMouse = mouse_;
    dt = std::min(dt, .1f); dt_ = dt; time_ += dt;
    openT_ = std::clamp(openT_ + (closing_ ? -dt / .22f : dt / .35f), 0.f, 1.f);
    if (closing_ && openT_ <= 0) { visible_ = closing_ = false; return; }
    tabFade_ += dt; tabT_ += dt; toastT_ -= dt; litT_ += dt; levelPop_ += dt; heroT_ += dt; modeT_ += dt; tipT_ += dt; dirMenuT_ += dt; flyT_ += dt; flyFx_ += dt; statPop_ += dt;
    if (result_) resT_ += dt;
    for (float& f : curseFx_) f += dt;
    dialogT_ = std::clamp(dialogT_ + (dialog_ ? dt / .18f : -dt / .15f), 0.f, 1.f);
    impT_ += dt;
    gGrow = .8f + .2f * Ease(heroT_ / .35f);
    Begin(dl, sp_, screen);
    mouse_ = ToVirtual(in.mouse);
    if (in.mouseMoved && std::abs(mouse_.x - lastMouse.x) < .5f && std::abs(mouse_.y - lastMouse.y) < .5f) in.mouseMoved = false;
    if (in.up || in.down || in.left || in.right || in.confirm || in.back || in.commit || in.reset || in.catPrev || in.catNext || (in.aux || in.veto)) padHints_ = in.padActive;
    else if (in.mouseMoved || in.click || in.wheel) padHints_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }
    sideDir_ = -1;   // InputSide sets it while the mouse is on a direction row
    statHot_ = clsHot_ = 0;    // the 属性 window / the 转职 table set them
    stripHot_ = -1;            // InputTools sets it
    guideMouse_ = mouse_;
    const bool guided = GuideFrame(in);   //  新手引导: it holds the page while it is up
    if (guide_.Shown()) mouse_ = {-1e4f, -1e4f};   // under it the page hovers nothing
    if (!closing_ && !guided) {
        if (result_) InputResult(in, mouse_);
        else if (dialog_) InputDialog(in, mouse_);
        else if (imp_) InputImport(in, mouse_);
        else if (nameRow_ >= 0) InputNaming(in, mouse_);   //  改名: every key is a letter
        else if (pressing_ && TreeTab()) InputTree(in, mouse_);   // a press on the map keeps the input until release
        else if (TreeTab() && in.veto && in.ctrl) ImportText(ClipText());   //  导入: Ctrl+V
        else if (fly_ != kFlyNone && InputFly(in, mouse_)) hover_ = -1;   // on a window, nothing on the map is hovered
        else if (kTalentPage) {   // one page; LT / RT step the hero like LB / RB
            if (in.catPrev) ViewHero(heroView_ - 1);
            if (in.catNext) ViewHero(heroView_ + 1);
            if (!InputTools(in, mouse_)) InputTree(in, mouse_);
        } else {
            const int step = int(in.catNext) - int(in.catPrev);
            if (step) SetTab((tab_ + kTabs + step) % kTabs);
            bool used = false;
            if (in.click)
                for (int c = 0; c < kTabs; ++c)
                    if (Hit(mouse_, kListX + c * (kTabW + kTabGap), kTabY, kTabW, kTabH)) { SetTab(c); used = true; }
            if (!used && TreeTab()) used = InputTools(in, mouse_);
            if (!used) {
                if (TreeTab()) InputTree(in, mouse_);
                else if (tab_ == kTabAch) InputAch(in, mouse_);
                else InputSetup(in, mouse_);
            }
        }
    }
    const float a = Ease(openT_);
    DrawBackground(a);
    const float fa = Ease(tabFade_ / .2f) * a;
    DrawHeader(a);
    if (TreeTab() && RouteMode()) { DrawRoute(fa); DrawTip(fa); }
    else if (TreeTab()) { DrawMap(fa); if (!kTalentPage) DrawSide(fa); }   // the card lives in the window of what was clicked (points in the header, no 方向)
    else if (tab_ == kTabSetup) DrawSetup(fa);
    else DrawAch(fa);
    DrawTools(a);
    DrawFly(fa);
    if (TreeTab() && !RouteMode()) DrawHoverTip(fa);   // on top, it is what the mouse is on
    if (imp_) DrawImport(a);
    DrawFooter(a, padHints_);
    if (toastT_ > 0 && !toast_.empty()) {
        const float ta = Clamp01(toastT_ / .3f) * Clamp01((2.2f - toastT_) / .15f + .2f) * a;
        ScaleAt scaled(960, 196, TextScale());   // 字号
        const float w = std::max(TextW(body_, 22, toast_.c_str()) + 90, 440.f);   // wide and solid enough to hide the top branch's label under it
        Rect(960 - w / 2 + 8, 172, 960 + w / 2 - 8, 220, Tint(5, 5, 12, ta));
        Img("MENU_FE_bg_00", 960 - w / 2, 168, w, 56, Tint(255, 255, 255, .95f * ta));
        TextMid(body_, 22, 960, 196, Alpha(toastWarn_ ? C_COST : C_TEXT, ta), toast_.c_str(), .5f);
    }
    if (dialogT_ > 0) DrawDialog();
    if (result_) DrawResult(a);
    uiguide::Draw(guide_, body_, bold_, guideMouse_, a, padHints_, padSony_, time_);   //  新手引导, over everything
}

// ============================================================ 出击准备: input
void YongyeUI::ToggleCurse(int i) {
    if (i < 0 || i >= kCurseCount) return;
    curses ^= 1u << i;
    curseFx_[i] = 0; levelPop_ = 0; Save(); Emit(AbyssUiCue::LayerChange);
}

void YongyeUI::InputSetup(const UiInput& in, ImVec2 m) {
    const int before = row_, modeRow = kCurseCount, goRow = kCurseCount + 1, lastRow = (kCurseCount - 1) / kCols;
    if (row_ < modeRow) {
        const int c = row_ % kCols, r = row_ / kCols;
        if (in.left && c > 0) --row_;
        if (in.right && c < kCols - 1 && row_ + 1 < kCurseCount) ++row_;
        if (in.up && r > 0) row_ -= kCols;
        if (in.down) { if (r < lastRow && row_ + kCols < kCurseCount) row_ += kCols; else { lastCol_ = c; row_ = c == 0 ? modeRow : goRow; } }
    } else if (in.up) row_ = std::min(lastRow * kCols + lastCol_, kCurseCount - 1);
    else if (in.left && row_ == goRow) row_ = modeRow;
    else if (in.right && row_ == modeRow) row_ = goRow;
    int hover = -1;
    for (int i = 0; i < kCurseCount; ++i) { const ImVec2 p = CardPos(i); if (Hit(m, p.x, p.y, kCardW, kCardH)) hover = i; }
    if (Hit(m, kListX, kBtnY, kModeW, kBtnH)) hover = modeRow;
    if (Hit(m, kGoX, kBtnY, kGoW, kBtnH)) hover = goRow;
    if ((in.mouseMoved || in.click) && hover >= 0) row_ = hover;
    bool openDialog = in.commit;
    if (row_ < modeRow) { if (in.confirm || (in.click && hover == row_)) ToggleCurse(row_); }
    else if (row_ == modeRow) {
        if (in.confirm || (in.click && hover == modeRow)) { heroView_ = hero; SetTab(kTabHero); Emit(AbyssUiCue::Confirm); return; }
    } else if (in.confirm || (in.click && hover == goRow)) openDialog = true;
    if (row_ != before) Emit(AbyssUiCue::Navigate);
    if (in.reset && curses) { curses = 0; levelPop_ = 0; Save(); Emit(AbyssUiCue::LayerChange); Toast("诅咒已全部关闭"); }
    if (openDialog) { dialog_ = true; dialogKind_ = kDialogSortie; dialogPressed_ = false; dialogFocus_ = 0; Emit(AbyssUiCue::Confirm); }
    if (in.back) { Emit(AbyssUiCue::Cancel); Close(); }
}

void YongyeUI::InputDialog(const UiInput& in, ImVec2 m) {
    const int prev = dialogFocus_;
    if (in.left || in.up) dialogFocus_ = 0;
    if (in.right || in.down) dialogFocus_ = 1;
    m = {960 + (m.x - 960) / TextScale(), 545 + (m.y - 545) / TextScale()};   // 字号: DrawDialog scales about the middle
    const bool first = Hit(m, 700, 632, 240, 58), second = Hit(m, 980, 632, 240, 58);
    if (in.mouseMoved) { if (first) dialogFocus_ = 0; if (second) dialogFocus_ = 1; }
    if (prev != dialogFocus_) Emit(AbyssUiCue::Navigate);
    if (in.back) { dialog_ = false; Emit(AbyssUiCue::Cancel); return; }
    if (in.confirm || in.commit || (in.click && (first || second))) {
        if (in.click) dialogFocus_ = first ? 0 : 1;
        if (dialogFocus_ == 1) { dialog_ = false; Emit(AbyssUiCue::Cancel); return; }
        if (dialogKind_ == kDialogReset) { dialog_ = false; ResetPage(); return; }
        if (dialogKind_ == kDialogSwitch) { dialog_ = false; SwitchSet(); return; }
        Emit(AbyssUiCue::SecondConfirm);
        dialogPressed_ = true;
        if (onCommit && !onCommit(Layers(), curses, true)) { Toast("出击失败，请再试一次", true); dialog_ = false; return; }
        Save(); dialog_ = false; Close();
    }
}

// ============================================================ the tab row's tools
bool YongyeUI::InputTools(const UiInput& in, ImVec2 m) {
    if (in.click && Hit(m, kSizeX, kSizeY - 4, kSizeW, kTabH + 8)) {   // 字号: 100 → 115 → 130 → 100
        textStep = (textStep + 1) % kTextSteps; flyPaneH_ = -1; Save(); Emit(AbyssUiCue::Navigate);
        return true;
    }
    if (kTalentPage) {   // the hero strip
        const int prev = stripHot_;
        stripHot_ = HeroStripHit(m);
        if (stripHot_ >= 0 && stripHot_ != prev && in.mouseMoved) Emit(AbyssUiCue::Navigate);
        if (in.click && stripHot_ != -1) {
            ViewHero(stripHot_ == -2 ? heroView_ - 1 : stripHot_ == -3 ? heroView_ + 1 : stripHot_);
            return true;
        }
    } else {
        if (in.click && Hit(m, kHeroSwX, kTabY, 44, kTabH)) { ViewHero(heroView_ - 1); return true; }
        if (in.click && Hit(m, kHeroSwX + kHeroSwW - 44, kTabY, 44, kTabH)) { ViewHero(heroView_ + 1); return true; }
    }
    if (in.coarseLeft) ViewHero(heroView_ - 1);
    if (in.coarseRight) ViewHero(heroView_ + 1);
    // 预设: hover opens it; P / View opens it for the keys
    if (in.click && Hit(m, kPresetX, kTabY - 4, kPresetW, kTabH + 8)) { OpenFly(kFlyPreset, 0, false); Emit(AbyssUiCue::Confirm); return true; }
    if ((in.aux || in.veto)) { OpenFly(kFlyPreset, 0, true); Emit(AbyssUiCue::Confirm); return true; }
    if (in.info && TreeTab() && !RouteMode()) {   // 属性 (the emblem's window): I / R3 open it for the keys, again folds it
        if (fly_ == kFlyStats) { CloseFly(); Emit(AbyssUiCue::Cancel); }
        else OpenFly(kFlyStats, 0, true);   // its own cue
        return true;
    }
    if (in.commit || (in.click && Hit(m, kResetX, kTabY - 4, kResetW, kTabH + 8))) {
        dialog_ = true; dialogKind_ = kDialogReset; dialogPressed_ = false; dialogFocus_ = 1; Emit(AbyssUiCue::Confirm);
        return true;
    }
    return false;
}

void YongyeUI::DebugHero(int h) {
    hero = heroView_ = std::clamp(h, 0, kHeroCount - 1);
    cam_ = camTarget_ = StartCam(heroView_); zoom_ = zoomTarget_ = ZoomStart(heroView_);
    if (TreeTab()) views_[0] = {cam_, camTarget_, zoom_, zoomTarget_, nodeFocus_};
}
void YongyeUI::DebugLook(float z, float fx, float fy) {
    const Bounds b = TreeBounds(heroView_);
    cam_ = camTarget_ = {b.x0 + (b.x1 - b.x0) * fx, b.y0 + (b.y1 - b.y0) * fy}; zoom_ = zoomTarget_ = z;
    if (TreeTab()) views_[0] = {cam_, camTarget_, zoom_, zoomTarget_, nodeFocus_};
}
void YongyeUI::ViewHero(int h) {
    h = (h + kHeroCount) % kHeroCount;
    if (h == heroView_) return;
    CloseFly();
    heroView_ = h; heroT_ = 0;   // each hero has its own map: start it fresh
    nodeFocus_ = hover_ = -1; litId_ = -1; dirPin_ = sideDir_ = -1; route_ = routeHover_ = -1; listKeys_ = true;
    cam_ = camTarget_ = StartCam(h); zoom_ = zoomTarget_ = ZoomStart(h);
    Emit(AbyssUiCue::PageSwitch);
}

// 重置本页: this hero's whole tree (the 绝招 goes back to its own)
void YongyeUI::ResetPage() {
    const int h = heroView_;
    char t[160];
    const int back = progress.HeroSpent(h);
    progress.build[h] = Build{};
    sprintf_s(t, back ? "「%s」的幽影赐福已重置，退回 %d 点" : "「%s」的幽影赐福已重置", kHeroes[h].name, back);
    litId_ = -1; Save();
    Toast(t);
    Emit(AbyssUiCue::Cancel);
}

// ============================================================ presets (per hero)
void YongyeUI::SavePreset(int i) {
    Preset& p = presets[heroView_][i];
    p.used = true; p.build = B();
    Save();
    char b[96]; sprintf_s(b, "已保存至%s", PresetDefault(i)); Toast(b);
    flyFx_ = 0; flyFxRow_ = i;
    Emit(AbyssUiCue::Confirm);
}

void YongyeUI::DeletePreset(int i) {   // the slot is empty again, its name the default one
    char b[96];
    if (!presets[heroView_][i].used) { sprintf_s(b, "%s为空", PresetDefault(i)); Toast(b, true); Emit(AbyssUiCue::LayerLimit); return; }
    if (flyDelArm_ != i) { flyDelArm_ = i; Emit(AbyssUiCue::LayerLimit); return; }   // a second press deletes
    flyDelArm_ = -1;
    presets[heroView_][i] = {};
    RenamePreset(heroView_, i, "");
    Save();
    sprintf_s(b, "已删除「%s」", PresetDefault(i)); Toast(b);
    Emit(AbyssUiCue::LayerChange);
}

void YongyeUI::LoadPreset(int i) {
    const Preset& p = presets[heroView_][i];
    char b[96];
    if (!p.used) { sprintf_s(b, "%s为空", PresetDefault(i)); Toast(b, true); Emit(AbyssUiCue::LayerLimit); return; }
    const Build old = B();
    progress.build[heroView_] = p.build;
    if (!Valid(progress, heroView_)) {
        progress.build[heroView_] = old;
        Toast("夜烬等级不足", true); Emit(AbyssUiCue::LayerLimit); return;
    }
    litId_ = -1; Save();
    sprintf_s(b, "已读取%s", PresetDefault(i)); Toast(b);
    flyFx_ = 0; flyFxRow_ = i;
    Emit(AbyssUiCue::Confirm);
}

//"英雄 20 点 · 技艺「持续风」 · 绝招「双月」"
std::string YongyeUI::PresetSummaryOf(int h, const Preset& p) const {
    if (!p.used) return "空";
    const int ult = p.build.Ult(h), set = kSkillSet[h];
    std::string out = "英雄 " + std::to_string(BuildSpent(h, p.build)) + " 点";
    for (int k = 0; set && k < SetSize(set); ++k) {
        const int m = SetMember(set, k);
        bool held = false;
        for (int j = HeroFrom(h); j < HeroTo(h) && !held; ++j) held = p.build.v[j] && Under(j, m);
        if (held) { out += std::string(" · 技艺「") + kLabelNames[kSlots[m].label] + "」"; break; }
    }
    if (const int f = p.build.Form(h); kFormRoot[h] >= 0) out += std::string(" · 技艺「") + PickOpt(kFormRoot[h], f).name + "」";
    if (kUltRoot[h] >= 0) out += std::string(" · 绝招「") + UltOption(h, ult).name + "」";
    if (const int a = p.build.Pass(h); kPassRoot[h] >= 0) out += std::string(" · 能力「") + PickOpt(kPassRoot[h], a).name + "」";
    return out;
}

// ============================================================ 查看 / 选角 (relic_ui)
void YongyeUI::Lend(int h, const Build* b) {
    if (lendHero_ >= 0) { progress.build[lendHero_] = lendKeep_; heroView_ = lendView_; lendHero_ = -1; }
    if (h < 0 || h >= kHeroCount || !b) return;
    lendHero_ = h; lendView_ = heroView_; lendKeep_ = progress.build[h];
    progress.build[h] = *b; heroView_ = h;
}
static bool SameTree(int h, const Build& a, const Build& b) {
    for (int j = HeroFrom(h); j < HeroTo(h); ++j) if (a.v[j] != b.v[j]) return false;
    return true;
}
int YongyeUI::PresetOf(int h) const {
    if (h < 0 || h >= kHeroCount) return -1;
    for (int i = 0; i < kPresets; ++i) if (presets[h][i].used && SameTree(h, presets[h][i].build, progress.build[h])) return i;
    return -1;
}
std::string YongyeUI::PresetLine(int h, int i) const {
    return h >= 0 && h < kHeroCount && i >= 0 && i < kPresets ? PresetSummaryOf(h, presets[h][i]) : std::string();
}
bool YongyeUI::UseBuild(int h, const Build& b) {
    if (h < 0 || h >= kHeroCount || lendHero_ >= 0) return false;
    const Build old = progress.build[h];
    progress.build[h] = b;
    if (!Valid(progress, h)) { progress.build[h] = old; return false; }
    litId_ = -1; Save();
    return true;
}
bool YongyeUI::UsePreset(int h, int i) {
    return h >= 0 && h < kHeroCount && i >= 0 && i < kPresets && presets[h][i].used && UseBuild(h, presets[h][i].build);
}
bool YongyeUI::PutPreset(int h, int i, const Build& b) {
    if (h < 0 || h >= kHeroCount || i < 0 || i >= kPresets || lendHero_ >= 0 || !ValidShape(b, h)) return false;
    presets[h][i].used = true; presets[h][i].build = b;
    Save();
    return true;
}

// ============================================================ 改名
const char* YongyeUI::PresetDefault(int i) {
    static const char* const n[] = {"预设一", "预设二", "预设三", "预设四", "预设五"};
    static_assert(sizeof n / sizeof n[0] == kPresets, "a default name per 预设");
    return n[std::clamp(i, 0, kPresets - 1)];
}
void YongyeUI::RenamePreset(int h, int i, const std::string& n) {
    if (h < 0 || h >= kHeroCount || i < 0 || i >= kPresets || presetName[h][i] == n) return;
    presetName[h][i] = n;
    if (ini_.empty()) return;
    wchar_t key[32]; swprintf_s(key, L"PresetName%d_%d", h, i + 1);
    WritePrivateProfileStringW(L"EldenNRNightCurse", key, n.empty() ? nullptr : nametext::ToHex(n).c_str(), ini_.c_str());
}
void YongyeUI::RenameVessel(int h, int v, const std::string& n) {
    if (h < 0 || h >= kHeroCount || v < 0 || v >= kVesselNames || vesselName[h][v] == n) return;
    vesselName[h][v] = n;
    if (ini_.empty()) return;
    wchar_t key[32]; swprintf_s(key, L"VesselName%d_%d", h, v + 1);
    WritePrivateProfileStringW(L"EldenNRNightCurse", key, n.empty() ? nullptr : nametext::ToHex(n).c_str(), ini_.c_str());
}
float YongyeUI::DrawPresetName(int h, int i, ImFont* f, float px, float x, float cy, ImU32 col, float maxW) {
    const std::string& n = presetName[std::clamp(h, 0, kHeroCount - 1)][std::clamp(i, 0, kPresets - 1)];
    if (!n.empty() && drawName) return drawName(n, x, cy, px, col, maxW);
    const std::string s = Clip(f, px, n.empty() ? PresetDefault(i) : n.c_str(), maxW);
    TextMid(f, px, x, cy, col, s.c_str());
    return TextW(f, px, s.c_str());
}
// typing a 预设's name in its row: letters go into the name, nothing else reacts; Enter / a click elsewhere keeps it
// (empty: back to the default), Esc drops it
void YongyeUI::InputNaming(const UiInput& in, ImVec2 m) {
    if (fly_ != kFlyPreset || nameRow_ < 0 || nameRow_ >= kPresets) { nameRow_ = -1; return; }
    nametext::Type(nameText_, in.text, kNameChars);
    if (in.textBack) nametext::PopChar(nameText_);
    if (in.keyEsc || (in.padActive && in.back)) { nameRow_ = -1; Emit(AbyssUiCue::Cancel); return; }
    const FlyGeo L = FlyLayout();
    const ImVec2 lm = FlyLocal(L, m);
    if (in.keyEnter || (in.padActive && in.confirm) || (in.click && !Hit(lm, L.x, L.rowY + nameRow_ * L.rowH, L.w, L.rowH))) {
        RenamePreset(heroView_, nameRow_, nameText_);
        nameRow_ = -1; Emit(AbyssUiCue::Confirm);
    }
}

// ============================================================ 导入: a plan's 天赋
// The window: on the left the plans to take it from: the clipboard's 方案码 (Ctrl+V) first, then the 方案 library's that
// carry a 天赋 (relic_ui: the player's own, the site's 网页 / 收藏). On the
// right where it goes: 当前 (the build in use; within the 夜烬等级, as 读取 a 预设) or a 预设 (overwritten), each row saying
// what it holds now. Opens on 当前 when it fits, else the first empty 预设. The page's 预设 window's look (mist, rows, plates).
namespace {
constexpr float kImW = 1160, kImListW = 520, kImX = (1920 - kImW) * .5f, kImHead = 124, kImRowH = 72, kImFoot = 96;
constexpr int kImShown = kPresets + 1;   // the list's rows on screen: as many as the right side's
constexpr float kImH = kImHead + kImShown * kImRowH + kImFoot, kImY = (1080 - kImH) * .5f;
constexpr float kImBtnW = 190, kImBtnH = 50, kImBtnY = kImY + kImH - kImFoot + 26;
const char* const kImTag[4] = {"", "网页", "收藏", "剪贴板"};
}   // namespace
void YongyeUI::ImportText(const std::string& text) { ImportOpen(text, true); }
void YongyeUI::ImportOpen(const std::string& text, bool paste) {
    if (lendHero_ >= 0) return;
    plan::Plan p;
    const plan::Read r = plan::Decode(text, p);
    const bool clip = r.ok && p.tree && p.hero >= 0 && p.hero < kHeroCount;
    if (paste && !r.ok) { Toast("剪贴板中没有方案码", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (paste && !clip) { Toast("方案中没有天赋", true); Emit(AbyssUiCue::LayerLimit); return; }
    impClip_ = clip; impClipPlan_ = p; impClipCode_ = clip ? plan::Encode(p) : std::string(); impClipDropped_ = clip ? r.dropped : 0;
    if (clip && p.hero != heroView_) { CloseFly(); ViewHero(p.hero); }
    impList_.clear(); impSel_ = 0;
    ImportList();
    if (impList_.empty()) { Toast("没有带天赋的方案", true); Emit(AbyssUiCue::LayerLimit); return; }
    CloseFly();
    impScroll_ = 0; impCol_ = clip ? 1 : 0;
    ImportPick(0, true);
    imp_ = true; impT_ = 0; impHover_ = impListHover_ = -1; hover_ = -1;
    Emit(AbyssUiCue::PanelOpen);
}
void YongyeUI::ImportList() {
    const int h = heroView_;
    const std::string keep = impSel_ >= 0 && impSel_ < int(impList_.size()) ? impList_[size_t(impSel_)].code : std::string();
    impList_.clear();
    if (impClip_ && impClipPlan_.hero == h) impList_.push_back({impClipPlan_, impClipCode_, 3});
    if (onPlanList)
        for (auto& l : onPlanList(h))
            if (!impClip_ || l.code != impClipCode_) impList_.push_back(std::move(l));
    impListAt_ = time_;
    if (impList_.empty()) { impSel_ = 0; return; }
    int at = -1;
    for (int i = 0; i < int(impList_.size()) && at < 0; ++i) if (impList_[size_t(i)].code == keep) at = i;
    if (at >= 0) impSel_ = at;
    else {   // the one picked went (signed out, or edited on the site): the one now in its place
        impSel_ = std::clamp(impSel_, 0, int(impList_.size()) - 1);
        if (imp_) ImportPick(impSel_, false);
    }
    impScroll_ = std::clamp(impScroll_, 0, std::max(0, int(impList_.size()) - kImShown));
}
void YongyeUI::ImportPick(int i, bool first) {
    if (i < 0 || i >= int(impList_.size())) return;
    impSel_ = i;
    const plan::Listed& l = impList_[size_t(i)];
    impBuild_ = l.plan.build; impName_ = l.plan.name; impDropped_ = l.tag == 3 ? impClipDropped_ : 0;
    const int h = heroView_;
    const Build old = progress.build[h];
    progress.build[h] = impBuild_;
    impFits_ = Valid(progress, h);
    progress.build[h] = old;
    if (!first) return;
    impTo_ = 0;
    if (!impFits_) { impTo_ = 1; for (int k = 0; k < kPresets; ++k) if (!presets[h][k].used) { impTo_ = k + 1; break; } }
}
void YongyeUI::ImportDo() {
    const int h = heroView_;
    std::string done;
    if (impTo_ == 0) {
        if (!UseBuild(h, impBuild_)) { Toast("夜烬等级不足", true); Emit(AbyssUiCue::LayerLimit); return; }
        done = "已导入至当前天赋";
    } else {
        if (!PutPreset(h, impTo_ - 1, impBuild_)) { Toast("无法进行这项操作。", true); Emit(AbyssUiCue::LayerLimit); return; }
        done = std::string("已导入至") + PresetDefault(impTo_ - 1);
    }
    imp_ = false;
    if (impDropped_) done += "，部分内容在当前版本中已不存在";
    Toast(done.c_str());
    Emit(AbyssUiCue::Confirm);
}
void YongyeUI::InputImport(const UiInput& in, ImVec2 m) {
    m = {960 + (m.x - 960) / TextScale(), 540 + (m.y - 540) / TextScale()};   // 字号: drawn scaled about the middle
    if (time_ - impListAt_ > .5f) ImportList();
    const int n = int(impList_.size());
    if (!n) { imp_ = false; return; }
    const float bx = kImX + kImW * .5f, rowY = kImY + kImHead, rx = kImX + kImListW, rw = kImW - kImListW;
    const int before = impHover_, beforeL = impListHover_;
    impHover_ = impListHover_ = -1;
    for (int r = 0; r < kImShown && impScroll_ + r < n; ++r) if (Hit(m, kImX + 10, rowY + r * kImRowH, kImListW - 20, kImRowH)) impListHover_ = impScroll_ + r;
    for (int r = 0; r <= kPresets; ++r) if (Hit(m, rx + 8, rowY + r * kImRowH, rw - 16, kImRowH)) impHover_ = r;
    if (Hit(m, bx - 12 - kImBtnW, kImBtnY, kImBtnW, kImBtnH)) impHover_ = kImpOk;
    if (Hit(m, bx + 12, kImBtnY, kImBtnW, kImBtnH)) impHover_ = kImpOk + 1;
    if (in.mouseMoved && ((impHover_ >= 0 && impHover_ != before) || (impListHover_ >= 0 && impListHover_ != beforeL))) Emit(AbyssUiCue::Navigate);
    if (in.wheel && Hit(m, kImX, rowY, kImListW, kImShown * kImRowH)) impScroll_ = std::clamp(impScroll_ - in.wheel, 0, std::max(0, n - kImShown));
    if (in.click) {
        if (impListHover_ >= 0) { impCol_ = 0; if (impListHover_ != impSel_) { ImportPick(impListHover_, false); Emit(AbyssUiCue::Navigate); } return; }
        if (impHover_ >= 0 && impHover_ <= kPresets) { impCol_ = 1; if (impTo_ != impHover_) { impTo_ = impHover_; Emit(AbyssUiCue::Navigate); } return; }
        if (impHover_ == kImpOk) { ImportDo(); return; }
        if (impHover_ == kImpOk + 1 || !Hit(m, kImX, kImY, kImW, kImH)) { imp_ = false; Emit(AbyssUiCue::Cancel); }
        return;
    }
    if (in.back || in.rclick) { imp_ = false; Emit(AbyssUiCue::Cancel); return; }
    if (in.confirm) { ImportDo(); return; }
    if (in.left || in.right) {   // the keys: 方案 ← → 导入到
        const int c = in.right ? 1 : 0;
        if (c != impCol_) { impCol_ = c; Emit(AbyssUiCue::Navigate); }
        return;
    }
    if (in.up || in.down) {
        const int d = in.down ? 1 : -1;
        if (impCol_ == 0) {
            const int to = std::clamp(impSel_ + d, 0, n - 1);
            if (to != impSel_) {
                ImportPick(to, false);
                if (to < impScroll_) impScroll_ = to;
                if (to >= impScroll_ + kImShown) impScroll_ = to - kImShown + 1;
                Emit(AbyssUiCue::Navigate);
            }
        } else {
            const int to = std::clamp(impTo_ + d, 0, kPresets);
            if (to != impTo_) { impTo_ = to; Emit(AbyssUiCue::Navigate); }
        }
    }
}
void YongyeUI::DrawImport(float a0) {
    const float k = Ease(impT_ / .14f), a = k * a0;
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(0, 0, 6, .5f * a));
    ScaleAt scaled(960, 540, TextScale());   // 字号
    const float x = kImX, y = kImY - (1 - k) * 8, w = kImW, rowY = y + kImHead, rx = x + kImListW, rw = w - kImListW;
    const int h = heroView_, n = int(impList_.size());
    MistPanel(x, y, w, kImH, a, {170, 140, 255}, time_, 2.1f);
    char b[96];
    sprintf_s(b, "导入天赋 · %s", kHeroes[h].name);
    Text(bold_, 28, x + 28, y + 18, Alpha(C_TEXT, a), b);
    TextMid(bold_, 22, x + 28, y + 92, Alpha(C_DIM, a), "方案");
    TextMid(bold_, 22, rx + 28, y + 92, Alpha(C_DIM, a), "导入到");
    Rule(x + 20, rowY - 8, w - 40, a);
    Line(rx, rowY + 8, rx, rowY + kImShown * kImRowH - 8, Tint(210, 210, 235, .14f * a), 1.f);
    auto lit = [&](float lx, float ry, float lw, bool warn) {   // the row picked: a warm wash and a bar
        g.dl->AddRectFilledMultiColor(g.P(lx, ry + 4), g.P(lx + lw * .62f, ry + kImRowH - 4), Tint(190, 150, 80, .22f * a),
                                      Tint(190, 150, 80, 0), Tint(190, 150, 80, 0), Tint(190, 150, 80, .22f * a));
        Rect(lx, ry + 8, lx + 3, ry + kImRowH - 8, Alpha(warn ? C_COST : C_GOLD, .95f * a));
    };
    // the plans
    for (int r = 0; r < kImShown; ++r) {
        const int i = impScroll_ + r;
        if (i >= n) break;
        const plan::Listed& l = impList_[size_t(i)];
        const float ry = rowY + r * kImRowH, lx = x + 10, lw = kImListW - 20;
        const bool on = i == impSel_, hot = i == impListHover_;
        if (on) lit(lx, ry, lw, false);
        if (hot || (on && padHints_ && impCol_ == 0)) Cursor(lx - 2, ry + 2, lw + 4, kImRowH - 4, Tint(170, 140, 255, (hot ? .75f : .6f) * a), 40);
        const char* tag = kImTag[std::clamp(l.tag, 0, 3)];
        const float tagW = tag[0] ? TextW(body_, 18, tag) + 16 : 0.f, nameW = lw - 18 - 14 - tagW;
        const ImU32 nc = Alpha(on ? Col({240, 220, 170}, 1) : C_TEXT, a);
        const std::string name = l.plan.name.empty() ? std::string("方案") : l.plan.name;
        if (drawName) drawName(name, lx + 18, ry + 22, 24, nc, nameW);
        else TextMid(bold_, 24, lx + 18, ry + 22, nc, Clip(bold_, 24, name.c_str(), nameW).c_str());
        if (tag[0]) TextMid(body_, 18, lx + lw - 14, ry + 22, Alpha(l.tag == 3 ? C_GOLD : C_DIM, a), tag, 1);
        Preset pp; pp.used = true; pp.build = l.plan.build;
        Text(body_, 20, lx + 18, ry + 41, Alpha(C_DIM, a), Clip(body_, 20, PresetSummary(pp).c_str(), lw - 36).c_str());
    }
    if (n > kImShown) {   // where the list is
        const float th = kImShown * kImRowH - 16, bh = std::max(30.f, th * kImShown / n);
        const float by = rowY + 8 + (th - bh) * float(impScroll_) / float(n - kImShown), sx = rx - 7;
        Rect(sx, rowY + 8, sx + 3, rowY + 8 + th, Tint(210, 210, 235, .08f * a));
        Rect(sx, by, sx + 3, by + bh, Tint(210, 210, 235, .4f * a));
    }
    // where it goes
    for (int r = 0; r <= kPresets; ++r) {
        const float ry = rowY + r * kImRowH, lx = rx + 10, lw = rw - 20;
        const bool on = r == impTo_, hot = r == impHover_, off = r == 0 && !impFits_;
        Preset now;
        if (r == 0) { now.used = BuildSpent(h, B()) > 0; now.build = B(); } else now = presets[h][r - 1];
        if (on) lit(lx, ry, lw, off);
        if (hot || (on && padHints_ && impCol_ == 1)) Cursor(lx - 2, ry + 2, lw + 4, kImRowH - 4, Tint(170, 140, 255, (hot ? .75f : .6f) * a), 40);
        const ImU32 nc = Alpha(off ? C_DIM : on ? Col({240, 220, 170}, 1) : now.used ? C_TEXT : C_DIM, a);
        if (r == 0) TextMid(bold_, 24, lx + 18, ry + 22, nc, "当前");
        else DrawPresetName(h, r - 1, bold_, 24, lx + 18, ry + 22, nc, lw - 18 - 170);
        Text(body_, 20, lx + 18, ry + 41, Alpha(C_DIM, a), Clip(body_, 20, PresetSummary(now).c_str(), lw - 18 - 170).c_str());
        if (off) TextMid(body_, 20, lx + lw - 16, ry + 26, Alpha(C_COST, a), "夜烬等级不足", 1);
        else if (on && now.used) TextMid(body_, 20, lx + lw - 16, ry + 26, Alpha(C_GOLD, a), "替换", 1);
    }
    Rule(x + 20, kImBtnY - 22 - (1 - k) * 8, w - 40, .6f * a);
    const float bx = x + w * .5f, by = kImBtnY - (1 - k) * 8;
    for (int i = 0; i < 2; ++i) {
        const float px = i ? bx + 12 : bx - 12 - kImBtnW;
        const bool hv = impHover_ == kImpOk + i, dim = i == 0 && impTo_ == 0 && !impFits_;
        Plate(px, by, kImBtnW, kImBtnH, a);
        if (hv) Cursor(px - 3, by - 3, kImBtnW + 6, kImBtnH + 6, Tint(170, 140, 255, .9f * a), 40);
        TextMid(bold_, 23, px + kImBtnW * .5f, by + kImBtnH * .5f, Alpha(hv ? C_TEXT : dim ? C_DIM : C_GOLD, a), i ? "取消" : "导入", .5f);
    }
}

// ============================================================ flyout
namespace {   // the 属性 window
constexpr float kStW = 400, kStPad = 26, kStLvY = 42, kStBarY = 104, kStRowY = 122, kStRowH = 36, kStH = kStRowY + 8 * kStRowH + 18;
constexpr float kStStep = 64;   // ◀ to ▶
}   // namespace
void YongyeUI::OpenFly(int kind, int target, bool keys) {
    const bool same = fly_ == kind && flyTarget_ == target;
    if (!same) flyPaneH_ = -1;
    fly_ = kind; flyTarget_ = target; flyKeys_ = keys; flyGrace_ = .25f; flyCol_ = 0; flyDelArm_ = -1;
    if (same) return;
    flyT_ = 0; flyHover_ = -1;
    flyRow_ = 0;
    leanCat_ = -1; leanKeys_ = leanHot_ = false;
    if (kind == kFlyChoice) {
        const Choice* c = ChoiceIn(D(target));
        if (c && V(target)) flyRow_ = LowBit(V(target));
    }
    if (keys) Emit(AbyssUiCue::Confirm);
}

int YongyeUI::FlyRows() const {
    if (fly_ == kFlyChoice) { const Choice* c = flyTarget_ >= 0 ? ChoiceIn(D(flyTarget_)) : nullptr; return c ? c->count : 0; }
    if (fly_ == kFlyDetail || fly_ == kFlyDir || fly_ == kFlyStats) return 1;
    return fly_ == kFlyPreset ? kPresets : 0;
}

// A list for up to ten options; more become a grid of icons with a strip for the one under the cursor.
YongyeUI::FlyGeo YongyeUI::FlyLayout() const {
    const int n = FlyRows();
    FlyGeo L{};
    // 字号: the window is drawn scaled by k about (x, y); never past the map, never below 1
    auto fit = [&](float w, float h) { return std::max(1.f, std::min({TextScale(), (kMapX1 - kMapX0 - 12) / std::max(w, 1.f), (kMapY1 - kMapY0 - 12) / std::max(h, 1.f)})); };
    if (fly_ == kFlyStats) {   // beside the emblem
        L.cols = 1; L.w = kStW; L.cellW = L.w; L.h = kStH;
        L.k = fit(L.w, L.h);
        const float W = L.w * L.k, H = L.h * L.k;
        const ImVec2 c = ToScreen(0, 0);
        const float r = kHub * zoom_;
        L.x = c.x + r + 36;
        if (L.x + W > kMapX1 - 6) L.x = c.x - r - 36 - W;
        L.x = std::clamp(L.x, kMapX0 + 6, kMapX1 - 6 - W);
        L.y = std::clamp(c.y - H * .5f, kMapY0 + 6, kMapY1 - 6 - H);
        L.rowY = L.detailY = L.y;
        return L;
    }
    if (fly_ == kFlyDetail || fly_ == kFlyDir) {   // a window = one card (+ the button bar for a node)
        L.cols = 1; L.w = kTipW; L.cellW = L.w; L.h = flyCardH_ + (fly_ == kFlyDetail ? kBarH : 0.f);
        L.k = fit(L.w, L.h);
        const float W = L.w * L.k, H = L.h * L.k;
        if (fly_ == kFlyDir) {
            L.x = kSideX + kSideW + 18;
            L.y = std::clamp(DirRowY(flyTarget_) - 30, kMapY0 + 6, kMapY1 - 6 - H);
        } else {
            const ImVec2 p = MapPos(flyTarget_), s = ToScreen(p.x, p.y);
            const float r = NodeSize(D(flyTarget_), flyTarget_) * zoom_ * NodeBoost() * .5f;
            L.x = s.x + r + 30;
            if (L.x + W > kMapX1 - 6) L.x = s.x - r - 30 - W;
            L.x = std::clamp(L.x, kMapX0 + 6, kMapX1 - 6 - W);
            L.y = std::clamp(s.y - 80, kMapY0 + 6, kMapY1 - 6 - H);
        }
        L.rowY = L.detailY = L.y;
        return L;
    }
    const bool lean = LeanFly(), grid = fly_ == kFlyChoice && n > 10, paned = fly_ == kFlyChoice;   // a picker carries its card
    L.cols = grid ? (n > 36 ? 10 : 6) : 1;   // r33: the ported 魔法／祷告 (50+) fit in six rows
    L.w = fly_ == kFlyPreset ? 860.f : grid ? (L.cols > 6 ? 820.f : 640.f) : lean ? kLeanListW : paned ? 480.f : 600.f;
    L.pane = lean ? kLeanW : paned ? kTipW : 0.f;
    L.cellW = grid ? (L.w - 40) / L.cols : L.w;
    L.rowH = fly_ == kFlyPreset ? 78.f : grid ? 80.f : paned ? 64.f : n > 6 ? 60.f : 92.f;   // paned rows: name and price only
    const float head = fly_ == kFlyPreset ? 92.f : 108.f, foot = fly_ == kFlyPreset ? 16.f : 58.f, detail = grid && !paned ? 100.f : 0.f;
    const int rows = (n + L.cols - 1) / L.cols;
    L.h = std::max(head + rows * L.rowH + detail + foot, paned ? flyPaneH_ + 24 : 0.f);
    L.k = fit(L.w + L.pane, L.h);
    const float W = L.w * L.k, H = L.h * L.k;
    ImVec2 bs; float bz;
    if (fly_ == kFlyChoice && RouteMode() && InPanel(flyTarget_)) {   // right of its row of 出击配装
        L.x = kBoardX0 + kKitW + 24;
        L.y = std::clamp(KitRowY(std::max(PanelIndex(flyTarget_), 0)) - 40, kMapY0 + 6, kMapY1 - 6 - H);
    } else if (fly_ == kFlyChoice && RouteMode() && BoardPos(flyTarget_, &bs, &bz)) {   // beside its node
        L.x = bs.x + bz * .5f + 22;
        if (L.x + W > kTipX + kTipW) L.x = bs.x - bz * .5f - 22 - W;
        L.x = std::clamp(L.x, kBoardX0, kTipX + kTipW - W);
        L.y = std::clamp(bs.y - 50, kMapY0 + 6, kMapY1 - 6 - H);
    } else if (fly_ == kFlyChoice && RouteMode()) {
        L.x = kBoardX0 + 20; L.y = kMapY0 + 20;
    } else if (fly_ == kFlyChoice && InPanel(flyTarget_)) {   // right of its row in the list
        L.x = kSideX + kSideW + 16;
        L.y = std::clamp(PanelRowY(PanelIndex(flyTarget_)) - 40, kMapY0 + 6, kMapY1 - 6 - H);
    } else if (fly_ == kFlyChoice) {
        const ImVec2 p = MapPos(flyTarget_), s = ToScreen(p.x, p.y);
        const float r = NodeSize(D(flyTarget_), flyTarget_) * zoom_ * NodeBoost() * .5f, tw = (L.w + L.pane) * L.k;
        L.x = s.x + r + 30;
        if (L.x + tw > kMapX1 - 6) L.x = s.x - r - 30 - tw;
        if (lean && L.x < kMapX0 + 6) L.x = kMapX1 - 6 - tw;   // too wide for either side: over the map, not over its own node
        L.x = std::clamp(L.x, kMapX0 + 6, kMapX1 - 6 - tw);
        L.y = std::clamp(s.y - 60, kMapY0 + 6, kMapY1 - 6 - H);
    } else {
        L.x = kPresetX + kPresetW - W; L.y = kTabY + kTabH + 10;
    }
    L.rowY = L.y + head;
    L.detailY = L.rowY + rows * L.rowH + 4;
    return L;
}

bool YongyeUI::FlyOwnerHit(ImVec2 m) const {
    if (fly_ == kFlyStats) return HubHit(m);
    if (fly_ == kFlyChoice && RouteMode()) {
        if (InPanel(flyTarget_)) return Hit(m, kBoardX0, KitRowY(std::max(PanelIndex(flyTarget_), 0)), kKitW, kKitH - 6);
        ImVec2 s; float z;
        if (!BoardPos(flyTarget_, &s, &z)) return false;
        const float r = std::max(z * .62f, 30.f), dx = m.x - s.x, dy = m.y - s.y;
        return dx * dx + dy * dy < r * r;
    }
    if (fly_ == kFlyChoice && InPanel(flyTarget_)) return Hit(m, kSideX - 8, PanelRowY(PanelIndex(flyTarget_)), kSideW + 24, kKitRowH);
    if (fly_ == kFlyDir) return Hit(m, kSideX - 8, DirRowY(flyTarget_) - 4, kSideW + 16, kDirH - 4);
    if (fly_ == kFlyChoice || fly_ == kFlyDetail) {
        const ImVec2 p = MapPos(flyTarget_), s = ToScreen(p.x, p.y);
        const float r = std::max(NodeSize(D(flyTarget_), flyTarget_) * zoom_ * NodeBoost() * .7f, 20.f), dx = m.x - s.x, dy = m.y - s.y;
        return dx * dx + dy * dy < r * r;
    }
    return Hit(m, kPresetX - 8, kTabY - 8, kPresetW + 16, kTabH + 24);
}

// The preset rows carry four buttons, 读取 保存 改名 删除, on the right.
namespace { constexpr int kPresetBtns = 4; constexpr float kPresetBtnW = 92, kPresetBtnH = 38, kImpBtnW = 156, kImpBtnH = 40, kSavBtnW = 184; }   // 保存为方案 / 导入 in the header

bool YongyeUI::InputFly(const UiInput& in, ImVec2 m) {
    const FlyGeo L = FlyLayout();
    const int n = FlyRows();
    if (!n) { CloseFly(); return false; }
    const ImVec2 mo = m;   // 字号: from here m is in the window's own (unscaled) frame; mo stays on the page
    m = FlyLocal(L, m);
    const bool inside = Hit(m, L.x - 8, L.y - 8, L.w + L.pane + 16, L.h + 16);
    flyImpHot_ = fly_ == kFlyPreset && Hit(m, L.x + L.w - 26 - kImpBtnW, L.y + 13, kImpBtnW, kImpBtnH);
    flySaveHot_ = fly_ == kFlyPreset && Hit(m, L.x + L.w - 26 - kImpBtnW - 12 - kSavBtnW, L.y + 13, kSavBtnW, kImpBtnH);
    if (fly_ == kFlyPreset && ((in.click && flyImpHot_) || in.second)) { ImportOpen(ClipText(), false); return true; }   //  导入: the library
    if (fly_ == kFlyPreset && ((in.click && flySaveHot_) || (in.padActive && in.reset))) {   //  保存为方案 (relic_ui's dialog)
        CloseFly();   // as 导入: the page under it is clear (and so is its toast after)
        if (onSavePlan) onSavePlan(heroView_);
        return true;
    }
    if (fly_ == kFlyPreset && in.rename) { FlyAct(flyHover_ >= 0 ? flyHover_ : flyRow_, 2); return true; }   //  改名: F2
    if (fly_ == kFlyStats) return InputStats(in, m, mo, L, inside);   // r64b
    if (LeanFly() && InputLean(in, m, L)) return true;
    if (fly_ == kFlyChoice && flyTarget_ == ClassNode()) {   // r64b: the 转职 table's own ◀ 等级 ▶ (← →, the wheel)
        for (int s = 0; s < 2; ++s) if (Hit(m, clsStep_[s].x, clsStep_[s].y, clsStep_[s].z, clsStep_[s].w)) clsHot_ = s + 1;
        if (in.click && clsHot_) { SetStatLv(statLv_ + (clsHot_ == 2 ? 1 : -1)); return true; }
        if (in.left || in.right) { SetStatLv(statLv_ + (in.right ? 1 : -1)); flyKeys_ = true; return true; }
        if (inside && in.wheel) { SetStatLv(statLv_ + (in.wheel > 0 ? 1 : -1)); return true; }
    }
    if (fly_ == kFlyDetail || fly_ == kFlyDir) {   // a window. Its button acts; a click on its owner goes to the owner
        std::string lab;
        const bool act = fly_ == kFlyDetail && DetailAction(flyTarget_, &lab);
        const float bx = L.x + L.w - 18 - kActW, by = L.y + flyCardH_ + (kBarH - 8 - kActH) * .5f;
        const bool back = fly_ == kFlyDetail && DetailBack(flyTarget_);
        const float kx = act ? bx - 12 - kBackW : L.x + L.w - 18 - kBackW;
        flyHover_ = act && Hit(m, bx, by, kActW, kActH) ? 0 : back && Hit(m, kx, by, kBackW, kActH) ? 1 : -1;
        if (in.click) {
            if (flyHover_ == 0) { DetailAct(); return true; }
            if (flyHover_ == 1) { SubNode(flyTarget_); return true; }
            if (inside) return true;
            if (FlyOwnerHit(mo)) return false;   // a second click on the node lights it / on the direction closes it
            CloseFly();
            return false;
        }
        if (inside && in.wheel) return true;
        if (in.back) { CloseFly(); Emit(AbyssUiCue::Cancel); return true; }
        if (fly_ == kFlyDetail && in.confirm) { DetailAct(); return true; }
        if (fly_ == kFlyDetail && (in.reset || in.rclick) && inside) { SubNode(flyTarget_); return true; }
        if (in.up || in.down || in.left || in.right) CloseFly();   // the keys move on: the window goes
        return inside;
    }
    const int rows = (n + L.cols - 1) / L.cols;
    flyHover_ = flyHoverCol_ = -1;
    if (L.cols > 1) {
        if (Hit(m, L.x + 20, L.rowY, L.cols * L.cellW, rows * L.rowH)) {
            const int k = int((m.y - L.rowY) / L.rowH) * L.cols + std::clamp(int((m.x - L.x - 20) / L.cellW), 0, L.cols - 1);
            if (k < n) flyHover_ = k;
        }
    } else if (Hit(m, L.x, L.rowY, L.w, n * L.rowH)) {
        flyHover_ = std::clamp(int((m.y - L.rowY) / L.rowH), 0, n - 1);
        if (fly_ == kFlyPreset) {
            const float by = L.rowY + flyHover_ * L.rowH + (L.rowH - kPresetBtnH) * .5f;
            for (int c = 0; c < kPresetBtns; ++c)   // 读取 保存 改名 删除
                if (Hit(m, L.x + L.w - 22 - (kPresetBtns - c) * (kPresetBtnW + 8) + 8, by, kPresetBtnW, kPresetBtnH)) flyHoverCol_ = c;
        }
    }
    if (in.mouseMoved && flyDelArm_ >= 0 && (flyHover_ != flyDelArm_ || flyHoverCol_ != 3)) flyDelArm_ = -1;   // off the button = not deleting
    if (in.mouseMoved && flyHover_ >= 0) {
        if (flyRow_ != flyHover_) Emit(AbyssUiCue::Navigate);
        flyRow_ = flyHover_; flyKeys_ = false;
    }
    if (in.click) {
        if (flyHover_ >= 0 && (fly_ != kFlyPreset || flyHoverCol_ >= 0)) { FlyAct(flyHover_, flyHoverCol_); return true; }
        if (inside) return true;
        if (FlyOwnerHit(mo)) { CloseFly(); Emit(AbyssUiCue::Cancel); return true; }
        CloseFly();
        return false;
    }
    if (in.rclick && flyHover_ >= 0 && fly_ == kFlyChoice) {   // right click on an option = take it back
        if (const Choice* c = ChoiceIn(D(flyTarget_)); c && !IsPickRoot(flyTarget_) && CanDrop(progress, heroView_, flyTarget_, flyHover_)) {
            if (IsMany(*c)) FlyDrop(flyHover_); else FlyAct(flyHover_, 0);
        }
        return true;
    }
    if (in.wheel && flyHover_ >= 0 && fly_ == kFlyChoice) {   // the wheel over a 多选 option adds / takes back a copy
        if (const Choice* c = ChoiceIn(D(flyTarget_)); c && c->kind == Pick::Multi) {
            if (in.wheel > 0) { if (CountAt(V(flyTarget_), flyHover_) < kCountMax) FlyAct(flyHover_, 0); }
            else if (CanDrop(progress, heroView_, flyTarget_, flyHover_)) FlyDrop(flyHover_);
            return true;
        }
    }
    if (inside && in.wheel) return true;
    const bool keys = in.up || in.down || in.left || in.right || in.confirm || in.back || in.reset || (in.aux || in.veto) || in.commit;
    if (!keys) return inside;   // opened by a click, it stays until a click elsewhere / Esc
    if (in.commit) return false;
    flyKeys_ = true;
    if (in.back || ((in.aux || in.veto) && fly_ == kFlyPreset)) { CloseFly(); Emit(AbyssUiCue::Cancel); return true; }
    const int before = flyRow_, colBefore = flyCol_;
    if (L.cols > 1) {
        if (in.up) flyRow_ = flyRow_ - L.cols >= 0 ? flyRow_ - L.cols : flyRow_;
        if (in.down) flyRow_ = std::min(flyRow_ + L.cols, n - 1);
        if (in.left) flyRow_ = (flyRow_ + n - 1) % n;
        if (in.right) flyRow_ = (flyRow_ + 1) % n;
    } else {
        if (in.up) flyRow_ = (flyRow_ + n - 1) % n;
        if (in.down) flyRow_ = (flyRow_ + 1) % n;
        if (fly_ == kFlyPreset && in.left) flyCol_ = std::max(flyCol_ - 1, 0);
        if (fly_ == kFlyPreset && in.right) flyCol_ = std::min(flyCol_ + 1, kPresetBtns - 1);
    }
    if (flyRow_ != before || flyCol_ != colBefore) { flyDelArm_ = -1; Emit(AbyssUiCue::Navigate); }
    if (in.confirm) FlyAct(flyRow_, fly_ == kFlyPreset ? flyCol_ : 0);
    if (in.reset && fly_ == kFlyChoice && CanDrop(progress, heroView_, flyTarget_, flyRow_)) {
        const Choice* c = ChoiceIn(D(flyTarget_));
        if (c && IsMany(*c)) FlyDrop(flyRow_); else FlyAct(flyRow_, 0);   // one copy back
    }
    return true;
}

void YongyeUI::FlyAct(int row, int col) {
    if (fly_ == kFlyPreset) {
        if (col == 3) { DeletePreset(row); return; }
        flyDelArm_ = -1;
        if (col == 2) { nameRow_ = row; nameText_ = presetName[heroView_][row]; Emit(AbyssUiCue::Confirm); }   //  改名
        else if (col == 1) SavePreset(row);
        else LoadPreset(row);
        return;
    }
    if (fly_ != kFlyChoice) return;
    char b[200];
    auto refuse = [&](const char* text) { Toast(text, true); Emit(AbyssUiCue::LayerLimit); };
    const int h = heroView_, id = flyTarget_;
    const Choice* c = ChoiceIn(D(id));
    if (!c || row < 0 || row >= c->count) return;
    const Build before = B();
    if (IsPickRoot(id)) {   // another 绝招 / form: free; nodes that only work with the old one come back. The one in use → the first
        const int now = B().Pick(id);
        ChangePick(id, now == row ? 0 : row);
        return;
    }
    const bool multi = c->kind == Pick::Multi;   // a 多选 option takes up to kCountMax copies
    if (multi ? CountAt(V(id), row) >= kCountMax : Chosen(B(), id, row)) {   // picked (all copies): a click takes it back
        while (CanDrop(progress, h, id, row)) Drop(progress, h, id, row);
        Refunded(before, id); Save(); Emit(AbyssUiCue::Cancel);
        flyFx_ = 0; flyFxRow_ = row;
        return;
    }
    switch (CanChoose(progress, h, id, row)) {
    case Why::Ok:
        Choose(progress, h, id, row);
        Refunded(before, id);
        litId_ = id; litT_ = 0; flyFx_ = 0; flyFxRow_ = row; Save();
        Emit(AbyssUiCue::Confirm);
        break;
    case Why::Locked:
        sprintf_s(b, "需要先点亮%s", ParentText(id).c_str()); refuse(b); break;
    case Why::Blocked:
        sprintf_s(b, "已选择「%s」", SetName(BlockedBy(B(), id)).c_str()); refuse(b); break;
    case Why::NoGear: refuse(GearRuleOf(id, row)->why); break;
    case Why::NoRoom: refuse("道具栏已满"); break;
    case Why::SetFull: sprintf_s(b, "最多选 %d 个", kStatPickMax); refuse(b); break;
    case Why::Clash: sprintf_s(b, "与「%s」冲突", c->opts[ClashWith(V(id), id, row)].name); refuse(b); break;
    default: {
        const int need = BuildSpent(h, AfterChoose(progress, h, id, row)) - progress.Spent(h);
        sprintf_s(b, "点数不足 · 需要 %d 点", need); refuse(b);
        break;
    }
    }
}

void YongyeUI::FlyDrop(int row) {
    const int id = flyTarget_;
    if (fly_ != kFlyChoice || !CanDrop(progress, heroView_, id, row)) return;
    const Build before = B();
    Drop(progress, heroView_, id, row);
    Refunded(before, id); Save(); Emit(AbyssUiCue::Cancel);
    flyFx_ = 0; flyFxRow_ = row;
}

// ============================================================ 天赋: state
void YongyeUI::MemoCheck() const {
    // asked thousands of times a frame (every node, edge and glow), and each time the level was counted again and the
    // whole build (3 KB) compared: 0.4-2 ms of the main thread with the tree open. DrawMap checks once and holds the answer
    // while it draws (it changes neither the build nor the hero); elsewhere what the level is made of is three compares.
    if (memoHeld_) return;
    if (memoHero_ == heroView_ && memoEmbers_ == progress.embers && memoBest_ == progress.best && memoAch_ == progress.achDone &&
        !memcmp(&memoBuild_, &B(), sizeof(Build))) return;
    memoHero_ = heroView_; memoEmbers_ = progress.embers; memoBest_ = progress.best; memoAch_ = progress.achDone; memoBuild_ = B();
    for (NodeMemo& m : memo_) m = NodeMemo{};
}
int YongyeUI::NodeState(int id) const {
    if (id < 0 || id >= kSlotTotal) return 0;
    if (gStOv && gShowSt[id] >= 0) return gShowSt[id];   // 星图: the map shows it before its turn
    MemoCheck();
    int8_t& c = memo_[id].state;
    if (c < 0) c = int8_t(NodeStateOf(id));
    return c;
}
bool YongyeUI::Affordable(int id) const {
    if (id < 0 || id >= kSlotTotal) return false;
    MemoCheck();
    int8_t& c = memo_[id].afford;
    if (c < 0) c = AffordableOf(id) ? 1 : 0;
    return c != 0;
}
bool YongyeUI::Blocked(int id) const {
    if (id < 0 || id >= kSlotTotal) return false;
    MemoCheck();
    int8_t& c = memo_[id].blocked;
    if (c < 0) c = BlockedBy(B(), id) >= 0 && !V(id) ? 1 : 0;
    return c != 0;
}
int YongyeUI::NodeStateOf(int id) const {
    const Def& d = D(id);
    if (IsLit(id) || IsDefaultPick(id)) return 3;   // always holds a 绝招 / an info node is always lit / the weapon in hand
    if (const Rank v = V(id)) return ChoiceIn(d) || int(v) >= d.ranks ? 3 : 2;
    if (GearShut(B(), id)) return 0;   // 魔法 without a 手杖 …
    return Reachable(B(), id) ? 1 : 0;
}

// Worth pointing at: it can take a point now (a 自选 node: nothing picked yet and something affordable).
bool YongyeUI::AffordableOf(int id) const {
    if (IsLit(id) || IsDefaultPick(id)) return false;
    if (const Choice* c = ChoiceIn(D(id))) {
        if (c->kind == Pick::Borrow || (V(id) && !IsMany(*c))) return false;
        for (int k = 0; k < c->count; ++k) if (CanChoose(progress, heroView_, id, k) == Why::Ok) return !V(id);
        return false;
    }
    return CanAdd(progress, heroView_, id) == Why::Ok;
}

std::string YongyeUI::SetName(int id) const {
    const int l = kSlots[id].label;
    if (l != 255 && kLabelGeo[l].head == id) return LabelOf(heroView_, B(), id);
    return D(id).name;
}

std::string YongyeUI::ParentText(int id) const {
    std::string out;
    for (int p : kSlots[id].par) {
        if (p < 0) break;
        out += std::string(out.empty() ? "「" : "或「") + D(p).name + "」";
    }
    return out;
}

// "追踪者 · 技艺", "守护者 · 技艺 · 持续风"
std::string YongyeUI::WhereText(int id) const { return kWhere[id]; }

std::string YongyeUI::StatusText(int id, ImU32* col) const {
    const Def& d = D(id);
    const int st = NodeState(id), h = heroView_;
    char b[200];
    *col = C_DIM;
    if (Blocked(id)) {
        *col = C_COST;
        sprintf_s(b, "已选择「%s」", SetName(BlockedBy(B(), id)).c_str());
        return b;
    }
    if (!UltOk(B(), id)) { sprintf_s(b, "需要绝招「%s」", UltOption(h, UltNeeded(id)).name); return b; }
    if (!FormOk(B(), id)) { sprintf_s(b, "需要技艺「%s」", FormNeedName(id)); return b; }
    if (!PassOk(B(), id)) { sprintf_s(b, "需要能力「%s」", PassNeedName(id)); return b; }
    if (!V(id) && GearShut(B(), id)) { *col = C_COST; return GearShutWhy(id); }
    if (IsDefaultPick(id) && !V(id)) {   // the hero's own weapon
        *col = C_ABYSS;
        sprintf_s(b, "使用中：「%s」", d.choice > 0 ? kChoices[d.choice].opts[0].name : "");
        return b;
    }
    if (st == 0) return "";   //the lock on the map says it
    if (IsPickRoot(id)) {
        *col = C_ABYSS;
        sprintf_s(b, "使用中：「%s」", PickNow(id).name);
        return b;
    }
    if (IsInfo(id)) { *col = C_ABYSS; return ""; }
    if (const Choice* c = ChoiceIn(d)) {
        *col = V(id) ? C_ABYSS : C_GOLD;
        if (!V(id)) return c->kind == Pick::Multi ? "同一项最多 3 份" : "";
        std::string out = "已选择 ";
        int k = 0;
        for (int i = 0; i < c->count; ++i) {
            const int n = Taken(*c, V(id), i);
            if (!n) continue;
            if (k++ < 3) out += std::string(k > 1 ? "、" : "") + c->opts[i].name + (n > 1 ? "×" + std::to_string(n) : "");
        }
        if (k > 3) out += " 等 " + std::to_string(k) + " 项";
        if (IsFree(*c)) return out;
        return out + " · 共 " + std::to_string(progress.Held(h, id)) + " 点";
    }
    if (st == 3) { *col = C_ABYSS; return d.ranks > 1 ? "已点满" : "已点亮"; }
    switch (CanAdd(progress, h, id)) {
    case Why::Ok:
        *col = C_GOLD;
        if (st == 2) sprintf_s(b, "等级 %d / %d", int(V(id)), d.ranks);
        else if (!d.cost) sprintf_s(b, "可以点亮");
        else sprintf_s(b, "可以点亮");
        return b;
    default:
        *col = C_COST;
        sprintf_s(b, "点数不足 · 需要 %d 点", d.cost);
        return b;
    }
}

// Toast what a change took back besides the node itself.
void YongyeUI::Refunded(const Build& before, int id) {
    const Build& now = B();
    int nodes = 0;
    for (int j = 0; j < kSlotTotal; ++j) if (j != id && before.v[j] && !now.v[j]) ++nodes;
    if (!nodes) return;
    const int back = BuildSpent(heroView_, before) - BuildSpent(heroView_, now);
    char b[200];
    sprintf_s(b, "一并退回 %d 项 · %d 点", nodes, std::max(back, 0));
    Toast(b);
}

void YongyeUI::AddNode(int id) {
    if (ChoiceIn(D(id)) && !Blocked(id)) { OpenFly(kFlyChoice, id, true); return; }
    char b[200];
    auto refuse = [&](const char* text) { Toast(text, true); Emit(AbyssUiCue::LayerLimit); };
    const Def& d = D(id);
    const int h = heroView_;
    if (Blocked(id)) {   // another member of its set holds points: offer to switch
        switchTo_ = id; switchFrom_ = BlockedBy(B(), id);
        dialog_ = true; dialogKind_ = kDialogSwitch; dialogPressed_ = false; dialogFocus_ = 0; Emit(AbyssUiCue::Confirm);
        return;
    }
    switch (CanAdd(progress, h, id)) {
    case Why::Ok: Add(progress, h, id); litId_ = id; litT_ = 0; Save(); Emit(AbyssUiCue::Confirm); break;
    case Why::Maxed: if (IsInfo(id)) break;
        refuse(d.ranks > 1 ? "已达到最高等级" : "已点亮"); break;
    case Why::Locked: {
        Progress t; int cost = 0;   // light the way to it as well, if the points do
        const Why w = AddWay(progress, h, id, t, cost);
        if (w == Why::Ok) {
            progress = t; litId_ = id; litT_ = 0; Save(); Emit(AbyssUiCue::Confirm);
            if (cost > d.cost) { sprintf_s(b, "已点亮 · %d 点", cost); Toast(b); }
            break;
        }
        if (w == Why::NoPoints) { sprintf_s(b, "点数不足 · 需要 %d 点", cost); refuse(b); break; }
        if (!UltOk(B(), id)) sprintf_s(b, "需要绝招「%s」", UltOption(h, UltNeeded(id)).name);
        else if (!FormOk(B(), id)) sprintf_s(b, "需要技艺「%s」", FormNeedName(id));
        else if (!PassOk(B(), id)) sprintf_s(b, "需要能力「%s」", PassNeedName(id));
        else sprintf_s(b, "需要先点亮%s", ParentText(id).c_str());
        refuse(b); break;
    }
    case Why::Blocked: break;
    case Why::NoPoints: sprintf_s(b, "点数不足 · 需要 %d 点", d.cost); refuse(b); break;
    }
}

// One level back (a 自选 node: all of it). Whatever can no longer be reached goes with it.
void YongyeUI::SubNode(int id) {
    if (!CanDrop(progress, heroView_, id)) return;
    const Build before = B();
    DropAll(progress, heroView_, id);   // every level at once, and whatever hangs on it
    if (IsPickRoot(id)) {
        char b[200];
        const int back = std::max(BuildSpent(heroView_, before) - BuildSpent(heroView_, B()), 0);
        if (back) sprintf_s(b, "已换回「%s」 · 退回 %d 点", PickNow(id).name, back);
        else sprintf_s(b, "已换回「%s」", PickNow(id).name);
        Toast(b); Save(); Emit(AbyssUiCue::Cancel);
        return;
    }
    if (ChoiceIn(D(id))) Toast("已取消全部选择");
    else {   // say what came back; a cascade says more below
        char b[200];
        sprintf_s(b, "已退回「%s」 · %d 点", D(id).name, std::max(BuildSpent(heroView_, before) - BuildSpent(heroView_, B()), 0));
        Toast(b);
    }
    Refunded(before, id);
    Save(); Emit(AbyssUiCue::Cancel);
}

void YongyeUI::SwitchSet() {
    if (switchFrom_ < 0 || switchTo_ < 0) return;
    const Build before = B();
    const std::string from = SetName(switchFrom_), to = SetName(switchTo_);
    Switch(progress, heroView_, switchTo_, switchFrom_);
    const int back = BuildSpent(heroView_, before) - BuildSpent(heroView_, B());
    char t[200];
    sprintf_s(t, "已切换为「%s」 · 退回 %d 点", to.c_str(), std::max(back, 0));
    Toast(t);
    if (V(switchTo_)) { litId_ = switchTo_; litT_ = 0; }
    nodeFocus_ = switchTo_;
    Save(); Emit(AbyssUiCue::Confirm);
    if (ChoiceIn(D(switchTo_))) OpenFly(kFlyChoice, switchTo_, true);
    switchFrom_ = switchTo_ = -1;
}

ImVec2 YongyeUI::ToScreen(float mx, float my) const {
    const float cx = lentMap_ ? (lentR_[0] + lentR_[2]) * .5f : (kMapX0 + kMapX1) * .5f, cy = lentMap_ ? (lentR_[1] + lentR_[3]) * .5f : (kMapY0 + kMapY1) * .5f;
    return {cx + (mx - cam_.x) * zoom_, cy + (my - cam_.y) * zoom_};
}

// ============================================================ 天赋: input
void YongyeUI::InputTree(const UiInput& in, ImVec2 m) {
    if (RouteMode()) { InputRoute(in, m); return; }   // the list and the three trees
    const int from = HeroFrom(heroView_), to = HeroTo(heroView_);
    const bool inView = m.x >= kMapX0 && m.x < kMapX1 && m.y >= kMapY0 && m.y < kMapY1;
    // hover: the nearest node under the cursor
    const int hoverBefore = hover_;
    hover_ = -1;
    if (!dragging_ && !pressing_ && InputSide(in, m)) return;   // the 方向 button / its menu (over the map's corner)
    hubHot_ = false;
    if (inView && !dragging_) {
        float best = 1e9f;
        for (int id = from; id < to; ++id) {
            if (!Shown(id)) continue;
            const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
            const float r = std::max(NodeSize(D(id), id) * zoom_ * NodeBoost() * .6f, 14.f), dx = m.x - s.x, dy = m.y - s.y, d = dx * dx + dy * dy;
            if (d < r * r && d < best) { best = d; hover_ = id; }
        }
    }
    if (debugHover_ >= 0 && !in.mouseMoved) hover_ = debugHover_;
    hubHot_ = inView && !dragging_ && hover_ < 0 && HubHit(m);
    if (hover_ != hoverBefore && hover_ >= 0) tipT_ = 0;
    if (in.mouseMoved) tipKeys_ = false;
    if (in.mouseMoved && hover_ >= 0 && hover_ != nodeFocus_) { nodeFocus_ = hover_; Emit(AbyssUiCue::Navigate); }
    // a press anywhere on the map (nodes too) pans once the mouse travels a few pixels; a press that stays put acts
    // on its node at release. The wheel zooms around the cursor.
    int clicked = -1;
    if (in.click && inView) { pressing_ = true; dragging_ = false; pressAt_ = dragLast_ = m; pressNode_ = hover_; pressHub_ = hubHot_; }
    if (pressing_) {
        if (!in.mouseHeld && !in.click) {   // released
            if (!dragging_) clicked = pressNode_;
            if (!dragging_ && clicked < 0 && pressHub_) {   // the emblem opens / folds the 属性 window
                if (fly_ == kFlyStats) CloseFly(); else OpenFly(kFlyStats, 0, false);
                Emit(AbyssUiCue::Confirm);
            }
            pressing_ = dragging_ = false;
        } else {
            const float tx = m.x - pressAt_.x, ty = m.y - pressAt_.y;
            if (!dragging_ && tx * tx + ty * ty > 36) { dragging_ = true; hover_ = -1; CloseFly(); }
            if (dragging_) {
                camTarget_.x -= (m.x - dragLast_.x) / zoom_; camTarget_.y -= (m.y - dragLast_.y) / zoom_;
                cam_ = camTarget_;
            }
            dragLast_ = m;
        }
    }
    if (in.wheel && inView) {
        const float before = zoomTarget_;
        zoomTarget_ = std::clamp(zoomTarget_ * (in.wheel > 0 ? 1.15f : 1 / 1.15f), ZoomFit(heroView_), kZoomMax);
        const float cx = (kMapX0 + kMapX1) * .5f, cy = (kMapY0 + kMapY1) * .5f;   // keep the map point under the cursor in place
        const float mx = camTarget_.x + (m.x - cx) / before, my = camTarget_.y + (m.y - cy) / before;
        camTarget_ = {mx - (m.x - cx) / zoomTarget_, my - (m.y - cy) / zoomTarget_};
    }
    // keys / pad: spatial moves between nodes
    const int prevFocus = nodeFocus_;
    const float dx = float(int(in.right) - int(in.left)), dy = float(int(in.down) - int(in.up));
    if (dx || dy) tipKeys_ = true;
    if (nodeFocus_ >= 0 && !OnScreen(nodeFocus_)) nodeFocus_ = -1;
    const int mapStart = kFormRoot[heroView_] >= 0 ? kFormRoot[heroView_] : kUltRoot[heroView_];
    if ((dx || dy) && nodeFocus_ < 0) nodeFocus_ = kUltRoot[heroView_];
    else if ((dx || dy) && InPanel(nodeFocus_)) {   // up / down along 出击配装, right goes back onto the map
        const int k = PanelIndex(nodeFocus_), n = PanelCount();
        if (dy) nodeFocus_ = PanelNode(std::clamp(k + int(dy), 0, n - 1));
        else if (dx > 0) nodeFocus_ = mapStart;
    } else if (dx || dy) {
        const ImVec2 c = MapPos(nodeFocus_);
        int pick = -1; float score = 1e9f;
        for (int id = from; id < to; ++id) {
            if (id == nodeFocus_ || !Shown(id)) continue;
            const ImVec2 p = MapPos(id);
            const float vx = p.x - c.x, vy = p.y - c.y, len = std::sqrt(vx * vx + vy * vy);
            const float cosA = (vx * dx + vy * dy) / (len * std::sqrt(dx * dx + dy * dy));
            if (cosA < .5f) continue;
            const float s = len * (2.4f - cosA);
            if (s < score) { score = s; pick = id; }
        }
        if (pick >= 0) nodeFocus_ = pick;
        else if (dx < 0 && PanelCount()) nodeFocus_ = PanelNode(0);   // past the map's left edge: the list
    }
    if (nodeFocus_ != prevFocus && nodeFocus_ >= 0 && InPanel(nodeFocus_)) { Emit(AbyssUiCue::Navigate); tipT_ = 0; }
    else if (nodeFocus_ != prevFocus && nodeFocus_ >= 0) {
        Emit(AbyssUiCue::Navigate); tipT_ = 0;
        // keep the focused node comfortably inside the view
        const ImVec2 p = MapPos(nodeFocus_);
        const float hw = (kMapX1 - kMapX0) * .5f / zoomTarget_ - 260 / zoomTarget_, hh = (kMapY1 - kMapY0) * .5f / zoomTarget_ - 120 / zoomTarget_;
        camTarget_.x = std::clamp(camTarget_.x, p.x - hw, p.x + hw);
        camTarget_.y = std::clamp(camTarget_.y, p.y - hh, p.y + hh);
    }
    // a click opens the node's window (a 自选 node it can use: its picker); a click on the node whose window is
    // open lights it. Enter does the same for the focused node.
    auto press = [&](int id, bool keys) {
        nodeFocus_ = id;
        if (ChoiceIn(D(id)) && !Blocked(id) && (Reachable(B(), id) || V(id))) OpenFly(kFlyChoice, id, keys);
        else if (fly_ == kFlyDetail && flyTarget_ == id) AddNode(id);
        else { OpenFly(kFlyDetail, id, keys); Emit(AbyssUiCue::Navigate); }
    };
    if (clicked >= 0) press(clicked, false);
    else if (in.confirm && nodeFocus_ >= 0) press(nodeFocus_, true);
    if (in.reset) { const int t = hover_ >= 0 ? hover_ : nodeFocus_; if (t >= 0) SubNode(t); }
    else if (in.rclick && hover_ >= 0) SubNode(hover_);   // right click = 退回 (the footer always said so)
    if (in.back) { Emit(AbyssUiCue::Cancel); Close(); }
}

// ============================================================ 成就: input
void YongyeUI::InputAch(const UiInput& in, ImVec2 m) {
    const int before = achFocus_, c = achFocus_ % kAchCols;
    if (in.left && c > 0) --achFocus_;
    if (in.right && c < kAchCols - 1 && achFocus_ + 1 < kAchCount) ++achFocus_;
    if (in.up && achFocus_ >= kAchCols) achFocus_ -= kAchCols;
    if (in.down && achFocus_ + kAchCols < kAchCount) achFocus_ += kAchCols;
    if (in.mouseMoved || in.click)
        for (int i = 0; i < kAchCount; ++i) { const ImVec2 p = AchPos(i); if (Hit(m, p.x, p.y, kAchW, kAchH)) achFocus_ = i; }
    if (achFocus_ != before) Emit(AbyssUiCue::Navigate);
    if (in.back) { Emit(AbyssUiCue::Cancel); Close(); }
}

// ============================================================ drawing: frame
// 星图 (the smoke at the right): an image as a grid whose texture coordinates sway in slow
// overlapping waves - most at the sides where the smoke is, little over the hills at the bottom, none in the middle or at
// the edges - and a faint light running up it
void FlowImage(const char* name, float w, float h, float t, float a) {
    const Sprite& T = g.sp->Get(name);
    if (!T) return;
    constexpr int NX = 48, NY = 27;
    auto smooth = [](float e0, float e1, float v) { v = Clamp01((v - e0) / (e1 - e0)); return v * v * (3 - 2 * v); };
    ImDrawList* dl = g.dl;
    dl->PushTexture(ImTextureRef(T.tex));
    dl->PrimReserve(NX * NY * 6, (NX + 1) * (NY + 1));
    const unsigned base = dl->_VtxCurrentIdx;
    for (int r = 0; r <= NY; ++r)
        for (int c = 0; c <= NX; ++c) {
            const float u = float(c) / NX, v = float(r) / NY, X = u * w, Y = v * h;
            const float k = smooth(.12f, .6f, std::abs(u - .5f) * 2) * (1 - .5f * smooth(.86f, .98f, v)) * Clamp01(std::min(std::min(u, 1 - u), std::min(v, 1 - v)) * 25);
            //ripples running up the smoke, ~50 px/s
            const float dx = k * (24 * std::sin(Y * .012f + t * .62f + u * 2) + 10 * std::sin((X + Y) * .008f - t * .4f));
            const float dy = k * (14 * std::sin(X * .01f + Y * .006f + t * .5f) + 6 * std::sin((X - Y) * .011f - t * .33f));
            const float sh = .5f + .5f * std::sin(Y * .007f + t * .9f - u * 5);   // a band of shade running up it
            dl->PrimWriteVtx(g.P(X, Y), {u + dx / w, v + dy / h}, Tint(255, 255, 255, (1 - k * .3f * sh * sh) * a));
        }
    for (int r = 0; r < NY; ++r)
        for (int c = 0; c < NX; ++c) {
            const unsigned i0 = base + r * (NX + 1) + c, i1 = i0 + 1, i2 = i0 + NX + 2, i3 = i0 + NX + 1;
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1)); dl->PrimWriteIdx(ImDrawIdx(i2));
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i2)); dl->PrimWriteIdx(ImDrawIdx(i3));
        }
    dl->PopTexture();
}
void YongyeUI::DrawBackground(float a) {
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, closing_ ? a : 1.f));
    if (StarFx()) FlowImage("ETERNAL_BACKGROUND", kW, kH, time_, a);   // 星图
    else Img("ETERNAL_BACKGROUND", 0, 0, kW, kH, Tint(255, 255, 255, a));
    Rect(96, 154, 1812, 982, Tint(1, 2, 8, .18f * a));
}

int YongyeUI::HeroStripHit(ImVec2 m) const {
    for (int h = 0; h < kHeroCount; ++h) {
        const float x = kStripCX + (h - (kHeroCount - 1) * .5f) * kStripStep, r = (h == heroView_ ? kStripSelR : kStripR) + 4;
        if ((m.x - x) * (m.x - x) + (m.y - kStripY) * (m.y - kStripY) < r * r) return h;
    }
    const float ax = kHeroCount * .5f * kStripStep + 22;
    if (Hit(m, kStripCX - ax - 22, kStripY - 24, 44, 48)) return -2;
    if (Hit(m, kStripCX + ax - 22, kStripY - 24, 44, 48)) return -3;
    return -1;
}

// every hero's portrait in a row; the one in view large in its bezel, the one under the mouse swells; the name
// under the row follows the mouse
void YongyeUI::DrawHeroStrip(float a) {
    const Sprite& P = g.sp->Get("YY_PORTRAITS");
    const float ax = kHeroCount * .5f * kStripStep + 22;
    for (int h = 0; h < kHeroCount; ++h) {
        float& pop = stripPop_[h];
        pop += ((stripHot_ == h ? 1.f : 0.f) - pop) * (1 - std::exp(-dt_ * 14.f));
        const bool sel = h == heroView_;
        const float x = kStripCX + (h - (kHeroCount - 1) * .5f) * kStripStep, r = (sel ? kStripSelR : kStripR) * (1 + .08f * pop);
        if (sel) Img("ETERNAL_LIGHT_WASH", x - 70, kStripY - 46, 140, 92, Tint(185, 150, 255, .35f * a));
        g.dl->AddCircleFilled(g.P(x, kStripY), r * g.s, Tint(6, 6, 14, .95f * a), 48);
        if (P) {
            const float u0 = (h % 4) / 4.f, v0 = (h / 4) / 3.f, cu = 1 / 4.f, cv = 1 / 3.f;   // the face: the cell's upper middle
            const float k = sel ? 1.f : .55f + .35f * pop;
            g.dl->AddImageRounded(P.tex, g.P(x - r, kStripY - r), g.P(x + r, kStripY + r), {u0 + cu * .14f, v0 + cv * .03f},
                                  {u0 + cu * .86f, v0 + cv * .75f}, Tint(int(255 * k), int(250 * k), int(255 * k), a), r * g.s);
        }
        if (sel) {
            g.dl->AddCircle(g.P(x, kStripY), r * g.s, Tint(222, 204, 160, .85f * a), 64, 1.4f * g.s);
            g.dl->AddCircle(g.P(x, kStripY), (r + 5) * g.s, Tint(222, 204, 160, .3f * a), 64, 1.f * g.s);
            Diamond(x, kStripY - r - 5, 3.f, Tint(232, 214, 170, .9f * a));
            Diamond(x, kStripY + r + 5, 3.f, Tint(232, 214, 170, .9f * a));
        } else g.dl->AddCircle(g.P(x, kStripY), r * g.s, Tint(204, 176, 112, (.3f + .4f * pop) * a), 48, 1.2f * g.s);
        if (progress.HeroSpent(h) > 0 && !sel) Diamond(x, kStripY + r + 7, 3.2f, Alpha(C_GOLD, .8f * a));   // a build is set
    }
    const bool hl = stripHot_ == -2, hr = stripHot_ == -3;
    Arrow(kStripCX - ax, kStripY, 8, false, Alpha(hl ? C_TEXT : C_GOLD, a));
    Arrow(kStripCX + ax, kStripY, 8, true, Alpha(hr ? C_TEXT : C_GOLD, a));
    const int nh = stripHot_ >= 0 ? stripHot_ : heroView_;
    TextMid(bold_, 22, kStripCX, kStripY + kStripSelR + 24, Alpha(nh == heroView_ ? C_TEXT : C_GOLD, a), kHeroes[nh].name, .5f);
}

// 星脉 trim: a fine line fading out at both ends (brightest at its middle), and a four-point sparkle
static void FadeLine(float x0, float x1, float y, ImU32 c, float h = 1.f) {
    const float m = (x0 + x1) * .5f;
    const ImU32 c0 = c & ~IM_COL32_A_MASK;
    g.dl->AddRectFilledMultiColor(g.P(x0, y), g.P(m, y + h), c0, c, c, c0);
    g.dl->AddRectFilledMultiColor(g.P(m, y), g.P(x1, y + h), c, c0, c0, c);
}
// a line whose colour runs from c0 to c1 along it, in one anti-aliased strip (a 1-px core ImGui-style: fringe only)
static void GradLine(float x0, float y0, float x1, float y1, ImU32 c0, ImU32 c1, float w = 1.f) {
    const ImVec2 a = g.P(x0, y0), b = g.P(x1, y1);
    float dx = b.x - a.x, dy = b.y - a.y;
    const float l = std::sqrt(dx * dx + dy * dy);
    if (l < .01f) return;
    dx /= l; dy /= l;
    const float nx = -dy, ny = dx, h = std::max(0.f, (w * g.s - 1) * .5f), f = h + 1;
    const ImU32 z0 = c0 & ~IM_COL32_A_MASK, z1 = c1 & ~IM_COL32_A_MASK;
    const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
    g.dl->PrimReserve(18, 8);   // first: it may start a new vertex offset (16-bit indices)
    const ImDrawIdx i0 = (ImDrawIdx)g.dl->_VtxCurrentIdx;
    const float off[4] = {-f, -h, h, f};
    for (int k = 0; k < 4; ++k) {
        const bool edge = k == 0 || k == 3;
        g.dl->PrimWriteVtx(ImVec2(a.x + nx * off[k], a.y + ny * off[k]), uv, edge ? z0 : c0);
        g.dl->PrimWriteVtx(ImVec2(b.x + nx * off[k], b.y + ny * off[k]), uv, edge ? z1 : c1);
    }
    for (int k = 0; k < 3; ++k) {   // a_k b_k a_k+1 b_k+1
        const ImDrawIdx q = (ImDrawIdx)(i0 + k * 2);
        g.dl->PrimWriteIdx(q); g.dl->PrimWriteIdx((ImDrawIdx)(q + 1)); g.dl->PrimWriteIdx((ImDrawIdx)(q + 3));
        g.dl->PrimWriteIdx(q); g.dl->PrimWriteIdx((ImDrawIdx)(q + 3)); g.dl->PrimWriteIdx((ImDrawIdx)(q + 2));
    }
}
// 星脉: a dark card, a gold line along its top with a diamond in its middle (its edge fades out, no line)
static void StarCard(float x, float y, float w, float h, float a, Rgb tint) {
    constexpr float c = 8;
    auto oct = [&](float e, ImVec2* o) {   // the card's outline grown by e
        const float L = x - e, R = x + w + e, T = y - e, B = y + h + e, k = c + e * .41f;
        o[0] = g.P(L + k, T); o[1] = g.P(R - k, T); o[2] = g.P(R, T + k); o[3] = g.P(R, B - k);
        o[4] = g.P(R - k, B); o[5] = g.P(L + k, B); o[6] = g.P(L, B - k); o[7] = g.P(L, T + k);
    };
    const ImDrawListFlags fl = g.dl->Flags;
    g.dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;   // the ramp joins the body exactly: no AA fringe between them
    constexpr float kE[5] = {-6, 0, 6, 14, 22}, kA[5] = {.95f, .66f, .3f, .08f, 0};   // smooth-ish: steep near the edge, long tail
    ImVec2 in[8], out[8];
    oct(kE[0], in);
    g.dl->AddConvexPolyFilled(in, 8, Tint(9, 9, 20, kA[0] * a));
    const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
    for (int r = 0; r < 4; ++r) {
        oct(kE[r], in); oct(kE[r + 1], out);
        const ImU32 ci = Tint(9, 9, 20, kA[r] * a), co = Tint(9, 9, 20, kA[r + 1] * a);
        g.dl->PrimReserve(48, 16);
        const ImDrawIdx i0 = (ImDrawIdx)g.dl->_VtxCurrentIdx;
        for (int q = 0; q < 8; ++q) { g.dl->PrimWriteVtx(in[q], uv, ci); g.dl->PrimWriteVtx(out[q], uv, co); }
        for (int q = 0; q < 8; ++q) {
            const ImDrawIdx a0 = (ImDrawIdx)(i0 + q * 2), b0 = (ImDrawIdx)(a0 + 1), a1 = (ImDrawIdx)(i0 + (q + 1) % 8 * 2), b1 = (ImDrawIdx)(a1 + 1);
            g.dl->PrimWriteIdx(a0); g.dl->PrimWriteIdx(a1); g.dl->PrimWriteIdx(b1);
            g.dl->PrimWriteIdx(a0); g.dl->PrimWriteIdx(b1); g.dl->PrimWriteIdx(b0);
        }
    }
    g.dl->Flags = fl;
    g.dl->PushClipRect(g.P(x, y), g.P(x + w, y + h), true);   // the branch's colour, faint, from the top
    Img("YY_GLOW", x + w * .1f, y - h * .45f, w * .8f, h * .9f, Col(tint, .12f * a));
    g.dl->PopClipRect();
    FadeLine(x + c, x + w - c, y, Tint(214, 190, 136, .6f * a));
    Diamond(x + w * .5f, y + .5f, 2.6f, Tint(236, 218, 172, .85f * a));
}
static void Sparkle(float x, float y, float r, ImU32 c) {
    const float k = r * .2f;
    const ImVec2 o = g.P(x, y);
    const ImVec2 tip[4] = {g.P(x, y - r), g.P(x + r, y), g.P(x, y + r), g.P(x - r, y)};
    const ImVec2 in[4] = {g.P(x + k, y - k), g.P(x + k, y + k), g.P(x - k, y + k), g.P(x - k, y - k)};
    for (int q = 0; q < 4; ++q) {
        g.dl->AddTriangleFilled(o, tip[q], in[q], c);
        g.dl->AddTriangleFilled(o, in[q], tip[(q + 1) % 4], c);
    }
}

void YongyeUI::DrawHeader(float a) {
    const float slide = (1 - a) * -20;
    if (kTalentPage) {   // 幽影赐福 left, the hero strip in the middle, the points over 预设 / 重置 on the right
        if (frameStyle == 8) {   // the title level with the points, its rule level with their divider; no smoke, no crescent
            TextMid(bold_, 40, 116, 58 + slide, Alpha(C_TEXT, a), "幽影赐福");
            const float dy = 86 + slide, dx = 116 + 3.5f;
            g.dl->AddQuad(g.P(dx, dy - 3.5f), g.P(dx + 3.5f, dy + .5f), g.P(dx, dy + 4.5f), g.P(dx - 3.5f, dy + .5f), Tint(214, 192, 140, .75f * a), 1.f * g.s);
            Diamond(dx, dy + .5f, 1.4f, Tint(236, 220, 180, .9f * a));
            GradLine(dx + 7, dy + .5f, dx + 330, dy + .5f, Tint(204, 182, 128, .55f * a), Tint(204, 182, 128, 0));
        } else {
            Img("ETERNAL_TITLE_VEIL", 70, 16 + slide, 500, 145, Tint(255, 255, 255, .8f * a));
            Text(bold_, 42, 122, 58 + slide, Alpha(C_TEXT, a), "幽影赐福");
        }
        g.dl->AddRectFilledMultiColor(g.P(100, 158), g.P(1820, 160), Tint(130, 115, 205, 0), Tint(130, 115, 205, .42f * a),
                                      Tint(130, 115, 205, .42f * a), Tint(130, 115, 205, 0));
        DrawHeroStrip(a);
        char num[16], tot[16];
        const int free = progress.Free(heroView_);
        sprintf_s(num, "%d", free);
        sprintf_s(tot, "/ %d", progress.Level());
        const float pop = 1 + .25f * (1 - Ease(litT_ / .25f)), tw = TextW(body_, 20, tot), numW = TextW(bold_, 36, num);
        const float pairM = kPresetX + (kResetX + kResetW - kPresetX) * .5f;   // 星脉 centres it over 预设 / 重置
        const float R = frameStyle == 8 ? pairM + (tw + 24 + numW + TextW(body_, 20, "剩余点数") + 29) * .5f : 1810;
        TextMid(body_, 20, R, 60 + slide, Alpha(C_DIM, a), tot, 1);
        TextMid(bold_, 36 * pop, R - tw - 10, 56 + slide, Alpha(free > 0 ? C_ABYSS : C_DIM, a), num, 1);
        const float lx = R - tw - 24 - numW;
        TextMid(body_, 20, lx, 60 + slide, Alpha(frameStyle == 8 ? C_TEXT : C_DIM, frameStyle == 8 ? .8f * a : a), "剩余点数", 1);
        if (frameStyle == 8) {   // a sparkle before it, a fine divider under it
            const float sx = lx - TextW(body_, 20, "剩余点数") - 20, tw2 = .5f + .5f * std::sin(time_ * 1.3f);
            ImgFit("YY_GLOW", sx, 59 + slide, 34, Tint(240, 218, 166, (.22f + .1f * tw2) * a));
            Sparkle(sx, 59 + slide, 9, Tint(246, 232, 198, .95f * a));
            const float d0 = kPresetX + 8, d1 = kResetX + kResetW - 8, dm = pairM, dy = 86 + slide;   // as wide as the pair
            FadeLine(d0, dm - 9, dy, Tint(204, 182, 128, .5f * a));
            FadeLine(dm + 9, d1, dy, Tint(204, 182, 128, .5f * a));
            g.dl->AddQuad(g.P(dm, dy - 3.5f), g.P(dm + 3.5f, dy + .5f), g.P(dm, dy + 4.5f), g.P(dm - 3.5f, dy + .5f), Tint(214, 192, 140, .75f * a), 1.f * g.s);
            Diamond(dm, dy + .5f, 1.4f, Tint(236, 220, 180, .9f * a));
        }
        return;
    }
    Img("ETERNAL_TITLE_VEIL", 70, 16 + slide, 500, 145, Tint(255, 255, 255, .8f * a));
    Text(bold_, 42, 122, 50 + slide, Alpha(C_TEXT, a), "夜咒");
    Spaced(body_, 12, 126, 122 + slide, Alpha(C_DIM, .8f * a), "NIGHT CURSE", 5.5f);
    g.dl->AddRectFilledMultiColor(g.P(100, 158), g.P(1820, 160), Tint(130, 115, 205, 0), Tint(130, 115, 205, .42f * a),
                                  Tint(130, 115, 205, .42f * a), Tint(130, 115, 205, 0));
    // 夜烬等级 with the bar toward the next level
    char num[32], sub[160];
    sprintf_s(num, "%d", progress.Level());
    int into = 0, need = 1;
    LevelFromEmbers(progress.embers, &into, &need);
    if (progress.Capped() && progress.Cap() >= kLevelMax) sprintf_s(sub, sizeof sub, "已到最高等级 %d · 按流派方向取舍加点", progress.Cap());
    else if (progress.Capped()) sprintf_s(sub, progress.best >= MaxLayers() ? "已到等级上限 %d" : "已到等级上限 %d · 通关更高的层数可以提高",
                                     progress.Cap());
    else sprintf_s(sub, "下一级 %d / %d 夜烬 · 等级上限 %d", into, need, progress.Cap());
    TextMid(bold_, 36, 1810, 66 + slide, Alpha(C_ABYSS, a), num, 1);
    TextMid(body_, 20, 1810 - TextW(bold_, 36, num) - 14, 70 + slide, Alpha(C_DIM, a), "夜烬等级", 1);
    {
        const float bx = 1560, bw = 250, f = progress.Capped() ? 1.f : float(into) / float(need);
        Rect(bx, 94 + slide, bx + bw, 99 + slide, Tint(49, 47, 68, .92f * a));
        Rect(bx, 94 + slide, bx + bw * f, 99 + slide, progress.Capped() ? Tint(204, 176, 112, .9f * a) : Alpha(C_ABYSS, a));
    }
    TextMid(body_, 20, 1810, 122 + slide, Alpha(C_DIM, .9f * a), sub, 1);
    // tabs
    static const char* const names[kTabs] = {"出击准备", "幽影赐福", "成就"};
    const float target = kListX + tab_ * (kTabW + kTabGap);
    tabX_ = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    Img("ETERNAL_LIGHT_WASH", tabX_ - 12, kTabY - 5, kTabW + 24, kTabH + 20, Tint(185, 145, 255, .56f * a));
    int achDone = 0; for (int i = 0; i < kAchCount; ++i) achDone += (progress.achDone >> i) & 1;
    for (int c = 0; c < kTabs; ++c) {
        const float x = kListX + c * (kTabW + kTabGap), cy = kTabY + kTabH * .5f;
        const float near_ = Clamp01(1 - std::abs(tabX_ - x) / (kTabW + kTabGap));
        char b[32];
        if (c == kTabSetup) sprintf_s(b, "%d 层", Layers());
        else if (c == kTabHero) sprintf_s(b, "%d 点", progress.HeroSpent(heroView_));
        else sprintf_s(b, "%d / %d", achDone, kAchCount);
        TextMid(bold_, 21, x + 18, cy, Col(Mix({150, 146, 136}, {228, 222, 206}, near_), a), names[c]);
        TextMid(body_, 20, x + kTabW - 14, cy, Alpha(c == tab_ ? C_ABYSS : C_DIM, a), b, 1);
    }
    if (tab_ == kTabAch) {
        int embers = 0, cap = 0;
        for (int i = 0; i < kAchCount; ++i) if ((progress.achDone >> i) & 1) { embers += kAchievements[i].embers; cap += kAchievements[i].cap; }
        char b[128]; sprintf_s(b, "已完成 %d / %d · 共得夜烬 %d · 等级上限 +%d", achDone, kAchCount, embers, cap);
        TextMid(body_, 20, 1810, kTabY + kTabH * .5f, Alpha(C_DIM, a), b, 1);
    }
}

// hero switch, 预设, 重置本页 (every hero has its own build)
void YongyeUI::DrawTools(float a) {
    if (!TreeTab()) return;
    const float cy = kTabY + kTabH * .5f;
    if (!kTalentPage) {   // the header's hero strip took over
        const bool hl = Hit(mouse_, kHeroSwX, kTabY, 44, kTabH), hr = Hit(mouse_, kHeroSwX + kHeroSwW - 44, kTabY, 44, kTabH);
        Img("ETERNAL_LIGHT_WASH", kHeroSwX - 12, kTabY - 5, kHeroSwW + 24, kTabH + 20, Col(kBranchTint[2], .2f * a));
        Arrow(kHeroSwX + 22, cy, 8, false, Alpha(hl ? C_TEXT : C_GOLD, a));
        Arrow(kHeroSwX + kHeroSwW - 22, cy, 8, true, Alpha(hr ? C_TEXT : C_GOLD, a));
        char b[96];
        sprintf_s(b, "%s  %d / %d", kHeroes[heroView_].name, heroView_ + 1, kHeroCount);
        const float hw = TextW(bold_, 22, kHeroes[heroView_].name) + 12 + TextW(body_, 20, b + strlen(kHeroes[heroView_].name) + 2);
        const float hx = kHeroSwX + kHeroSwW * .5f - hw * .5f + 18;
        const std::string em = IconName("E", heroView_);
        DrawIcon(em, hx - 24, cy, 36, IconColour(em) ? Tint(255, 255, 255, a) : Col(kBranchTint[2], a));
        TextMid(bold_, 22, hx, cy, Alpha(C_TEXT, a), kHeroes[heroView_].name);
        TextMid(body_, 20, hx + TextW(bold_, 22, kHeroes[heroView_].name) + 12, cy, Alpha(C_DIM, a), b + strlen(kHeroes[heroView_].name) + 2);
    }
    const bool ph = fly_ == kFlyPreset || Hit(mouse_, kPresetX, kTabY - 4, kPresetW, kTabH + 8);
    const bool rh = Hit(mouse_, kResetX, kTabY - 4, kResetW, kTabH + 8);
    if (kTalentPage) {   // faint rounded pills
        auto pill = [&](float x, float w, bool hot, const char* label, int kind = -1, float top = kTabY) {   // kind: its icon (-1: by its place)
            const float y = top + 3, h = kTabH - 6, rr = h * .5f;
            if (kind < 0) kind = x < kResetX ? 0 : 1;
            (void)rr;
            if (frameStyle == 8) {   // a soft bar, pointed tips, fine gold lines fading out toward them
                const float my = y + h * .5f, k = h * .5f, hv = hot ? 1.f : 0.f;
                if (hot) Img("YY_GLOW", x - 6, y - 8, w + 12, h + 16, Tint(176, 158, 244, .24f * a));
                // the outline on pixel centres, an odd number of rows so the tips are one pixel and the slants 45s
                const float T = y + .5f, B = y + h - 1.5f, M = (T + B) * .5f, K = M - T, L = x + .5f, R = x + w - .5f;
                const ImVec2 q[6] = {g.P(L, M), g.P(L + K, T), g.P(R - K, T), g.P(R, M), g.P(R - K, B), g.P(L + K, B)};
                g.dl->AddConvexPolyFilled(q, 6, Tint(8, 8, 18, (.34f + .14f * hv) * a));
                Img("YY_GLOW", x + k, y + 3, w - 2 * k, h - 6, Tint(96, 82, 160, (.22f + .12f * hv) * a));   // a little light in the middle, no edges
                const ImU32 gold = Tint(214, 190, 136, (.62f + .3f * hv) * a);
                const ImU32 tipC = Tint(214, 190, 136, (.48f + .25f * hv) * a), cornC = Tint(214, 190, 136, .06f * a);   // the slants fade
                GradLine(L, M, L + K, T, tipC, cornC); GradLine(L, M, L + K, B, tipC, cornC);
                GradLine(R, M, R - K, T, tipC, cornC); GradLine(R, M, R - K, B, tipC, cornC);
                FadeLine(L + K - .5f, R - K + .5f, y, gold);   // top and bottom the same length, brightest at the middle
                FadeLine(L + K - .5f, R - K + .5f, B - .5f, Tint(214, 190, 136, (.32f + .2f * hv) * a));
                for (int s = 0; s < 2; ++s) Diamond(s ? R : L, M, 2.5f, Tint(236, 218, 172, (.7f + .3f * hv) * a));   // the tips
                // the icon, the label, the key, centred together
                const char* sp = strstr(label, "  ");
                const std::string name = sp ? std::string(label, sp) : std::string(label);
                const char* key = sp ? sp + 2 : "";
                const float nw = TextW(body_, 21, name.c_str()), kw = TextW(body_, 17, key), gw = 18 + 10 + nw + 9 + kw;
                const float ix = x + w * .5f - gw * .5f + 9;
                const ImU32 ic = hot ? Tint(246, 232, 196, a) : Tint(222, 202, 156, .9f * a);
                if (kind == 0) {   // 预设: layers
                    g.dl->AddQuad(g.P(ix, my - 8), g.P(ix + 8, my - 4), g.P(ix, my), g.P(ix - 8, my - 4), ic, 1.2f * g.s);
                    for (int l = 0; l < 2; ++l) {
                        const float ly = my + l * 4;
                        const ImVec2 v[3] = {g.P(ix - 8, ly), g.P(ix, ly + 4), g.P(ix + 8, ly)};
                        g.dl->AddPolyline(v, 3, ic, 0, 1.2f * g.s);
                    }
                } else if (kind == 2) {   // 字号: a large A and a small one
                    TextRaw(bold_, 22, ix - 12, my - 12, ic, "A", 0, 0, 1.45f, false);
                    TextRaw(bold_, 15, ix + 2, my - 5, ic, "A", 0, 0, 1.45f, false);
                } else {   // 重置本页: a turning arrow
                    ImVec2 v[24];
                    for (int q = 0; q < 24; ++q) {
                        const float th = kPi * (.32f + 1.5f * q / 23.f);
                        v[q] = g.P(ix + std::cos(th) * 7.5f, my + std::sin(th) * 7.5f);
                    }
                    g.dl->AddPolyline(v, 24, ic, 0, 1.3f * g.s);
                    const float th = kPi * 1.82f, ax = ix + std::cos(th) * 7.5f, ay = my + std::sin(th) * 7.5f;
                    const float tx = -std::sin(th), ty = std::cos(th);   // along the arc at its end; the head points on
                    g.dl->AddTriangleFilled(g.P(ax + tx * 4.5f, ay + ty * 4.5f), g.P(ax - ty * 3.6f - tx * 1.2f, ay + tx * 3.6f - ty * 1.2f),
                                            g.P(ax + ty * 3.6f - tx * 1.2f, ay - tx * 3.6f - ty * 1.2f), ic);
                }
                TextMid(body_, 21, ix + 19, my, hot ? Alpha(C_TEXT, a) : Tint(222, 216, 232, .92f * a), name.c_str());
                TextMid(body_, 17, ix + 19 + nw + 9, my, Tint(196, 186, 160, (hot ? .9f : .62f) * a), key);
                return;
            }
            // a soft bar of light, no outline
            Img("YY_GLOW", x - 4, y - 3, w + 8, h + 6, Tint(150, 136, 232, (hot ? .32f : .14f) * a));
            Img("YY_GLOW", x + 14, y + 2, w - 28, h - 4, Tint(210, 202, 255, (hot ? .14f : .04f) * a));
            TextMid(body_, 21, x + w * .5f, y + h * .5f, hot ? Alpha(C_TEXT, a) : Tint(200, 196, 222, .85f * a), label, .5f);
        };
        const std::string presetLab = padHints_ ? padname::Line("预设  View", padSony_) : "预设  P";
        const std::string resetLab = !padHints_ ? "重置本页  F" : padSony_ ? padname::Line("重置  Start", true) : "重置本页  Start";   // OPTIONS is long: the bar keeps its width
        pill(kPresetX, kPresetW, ph, presetLab.c_str());
        pill(kResetX, kResetW, rh, resetLab.c_str());
        {   // 字号
            char lab[32]; sprintf_s(lab, "字号  %d%%", kTextPct[std::clamp(textStep, 0, kTextSteps - 1)]);
            pill(kSizeX, kSizeW, Hit(mouse_, kSizeX, kSizeY - 4, kSizeW, kTabH + 8), lab, 2, kSizeY);
        }
        return;
    }
    Plate(kPresetX, kTabY, kPresetW, kTabH, a);
    if (ph) Cursor(kPresetX - 3, kTabY - 3, kPresetW + 6, kTabH + 6, Tint(170, 140, 255, .8f * a), 50);
    TextMid(body_, 22, kPresetX + kPresetW * .5f, cy, Alpha(ph ? C_TEXT : C_GOLD, a), padHints_ ? padname::Line("预设  View", padSony_).c_str() : "预设  P", .5f);
    Plate(kResetX, kTabY, kResetW, kTabH, a);
    if (rh) Cursor(kResetX - 3, kTabY - 3, kResetW + 6, kTabH + 6, Tint(170, 140, 255, .8f * a), 50);
    TextMid(body_, 22, kResetX + kResetW * .5f, cy, Alpha(rh ? C_TEXT : C_GOLD, a), padHints_ ? padname::Line("重置本页  Start", padSony_).c_str() : "重置本页  F", .5f);
}

void YongyeUI::DrawFooter(float a, bool pad) {
    const char* t;
    if (footOver) { t = footOver; pad = footOverPad; }   //  relic_ui's 保存方案 over the page
    else if (nameRow_ >= 0)   //  改名
        t = pad ? "A 确定    B 取消" : "Enter 确定    Esc 取消";
    else if (imp_)   //  导入
        t = pad ? "方向键 选择    A 导入    B 取消" : "方向键 选择    Enter 导入    Esc 取消";
    else if (fly_ == kFlyStats && flyKeys_)
        t = pad ? "左右 等级    B 收起" : "← → 等级    Esc 收起";
    else if (fly_ == kFlyDetail && flyKeys_ && IsInfo(flyTarget_))   // an info node / hub has nothing to light
        t = pad ? "方向键 移开    B 收起" : "方向键 移开    Esc 收起";
    else if ((fly_ == kFlyDetail || fly_ == kFlyDir) && flyKeys_)   // a node's window opened by the keys
        t = pad ? "A 点亮    Y 退回    方向键 移开    B 收起" : "Enter 点亮    R 退回    方向键 移开    Esc 收起";
    else if (LeanFly() && flyKeys_)
        t = leanKeys_ ? (pad ? "方向键 移动    B 返回" : "方向键 移动    Esc 返回")
                      : (pad ? "方向键 选择    右 查看    A 选择 / 取消    B 收起" : "方向键 选择    → 查看    Enter 选择 / 取消    Esc 收起");
    else if (fly_ != kFlyNone && flyKeys_)
        t = fly_ == kFlyPreset ? (pad ? "方向键 选择    A 读取 / 保存 / 改名 / 删除    X 导入    Y 保存为方案    B 收起" : "方向键 选择    Enter 读取 / 保存 / 改名 / 删除    Ctrl+V 导入    Esc / P 收起")
                               : (pad ? "方向键 选择    A 选择 / 取消    Y 取消此项    B 收起" : "方向键 选择    Enter 选择 / 取消    R 取消此项    Esc 收起");
    else if (tab_ == kTabSetup)
        t = pad ? "方向键 选择    A 开关诅咒 / 切换    Y 关闭全部诅咒    LT / RT 分页    Start 出击    B 返回"
                : "方向键 选择    Enter / 点击 开关诅咒    R 关闭全部诅咒    Z / C 分页    F 出击    Esc 返回";
    else if (TreeTab() && RouteMode())
        t = pad ? "方向键 移动    A 点亮 / 选择    Y 退回    LB / RB 换英雄    View 预设    LT / RT 分页    B 返回"
                : "点击 点亮 / 选择    右键 / R 退回    [ ] 换英雄    P 预设    F 重置本页    Esc 返回";
    else if (TreeTab() && kTalentPage)
        t = pad ? "方向键 移动    A 查看 / 点亮    Y 退回    LB / RB 换英雄    View 预设    R3 属性    B 返回"
                : "点击 查看 / 点亮    右键 退回    拖动 平移    滚轮 缩放    [ ] 换英雄    P 预设    Ctrl+V 导入    I 属性    Esc 返回";
    else if (TreeTab())
        t = pad ? "方向键 移动    A 查看 / 点亮    Y 退回    LB / RB 换英雄    View 预设    LT / RT 分页    B 返回"
                : "点击 查看 / 点亮    右键 退回    拖动 平移    滚轮 缩放    [ ] 换英雄    P 预设    Esc 返回";
    else
        t = pad ? "方向键 查看    LT / RT 分页    B 返回" : "方向键 / 鼠标 查看    Z / C 分页    Esc 返回";
    if (kTalentPage)   // a hairline over the hints, like the header's
        g.dl->AddRectFilledMultiColor(g.P(100, 998), g.P(1820, 999), Tint(130, 115, 205, 0), Tint(130, 115, 205, .3f * a),
                                      Tint(130, 115, 205, .3f * a), Tint(130, 115, 205, 0));
    Text(body_, 24, 116, 1010, Alpha(C_TEXT, .78f * a), pad ? padname::Line(t, padSony_).c_str() : t);
}

// ============================================================ drawing: 出击准备
void YongyeUI::DrawSetup(float a) {
    const int layers = Layers(), modeRow = kCurseCount, goRow = kCurseCount + 1;
    // 层数 strip
    {
        const float y = kLevelY, cy = y + kLevelH * .5f, rx = kListX;
        Plate(rx, y, kListW, kLevelH, a);
        Rect(rx, y + 5, rx + 3, y + kLevelH - 5, Alpha(C_ABYSS, .9f * a));
        TextMid(bold_, 24, rx + 26, cy, Alpha(C_TEXT, a), "夜咒层数");
        TextMid(body_, 20, rx + 136, cy, Alpha(C_GOLD, .85f * a), "＝ 所选诅咒的层数之和");
        const float bx = rx + 400, bw = kListW - 400 - 150, gp = 7, cw = (bw - 44 - gp * 7) / 8;   // 0..7 = 深夜 1..5, then "+N"
        for (int j = 0; j < 8; ++j) GradCell(bx + j * (cw + gp), cy - 5, cw, 10, float(std::min(layers, 7) + 1 - j), j / 8.f, (j + 1) / 8.f, a);
        if (layers > 7) { char b[16]; sprintf_s(b, "+%d", layers - 7); TextMid(bold_, 20, bx + bw - 34, cy, Col(EnemyAt(1), a), b); }
        char num[8]; sprintf_s(num, "%d", layers);
        const float pop = 1 + .22f * (1 - Ease(levelPop_ / .2f));
        TextMid(bold_, 32 * pop, rx + kListW - 70, cy, Col(EnemyAt(std::min(1.f, layers / 14.f)), a), num, .5f);
    }
    // cards
    for (int i = 0; i < kCurseCount; ++i) {
        const ImVec2 p = CardPos(i);
        const Curse& c = kCurses[i];
        const bool on = (curses >> i) & 1, focused = row_ == i;
        const float fx = on ? Ease(curseFx_[i] / .2f) : 1 - Ease(curseFx_[i] / .15f);
        Plate(p.x, p.y, kCardW, kCardH, a);
        if (fx > 0) {
            g.dl->AddRectFilledMultiColor(g.P(p.x, p.y + 3), g.P(p.x + kCardW, p.y + kCardH - 3), Tint(150, 40, 60, .30f * fx * a),
                                          Tint(90, 30, 90, .10f * fx * a), Tint(90, 30, 90, .10f * fx * a), Tint(150, 40, 60, .30f * fx * a));
            Rect(p.x, p.y + 6, p.x + 3, p.y + kCardH - 6, Alpha(C_COST, .95f * fx * a));
        }
        const float cy = p.y + kCardH * .5f;
        TextMid(bold_, 25, p.x + 22, cy - 13, Alpha(on || focused ? C_TEXT : C_DIM, a), c.name);
        std::string tag = "+" + std::to_string(c.layers) + " 层";
        TextMid(body_, 20, p.x + 22, cy + 16, Alpha(on ? Col(EnemyAt(.6f), 1) : C_GOLD, .85f * a), tag.c_str());
        if (designNotes) TextMid(body_, 20, p.x + 22 + TextW(body_, 20, tag.c_str()) + 14, cy + 16, Alpha(TierColor(c.tier), .8f * a), TierName(c.tier));
        // one diamond per 层, lit when on
        const float pop = 1 + .3f * (1 - Ease(curseFx_[i] / .16f));
        for (int k = 0; k < c.layers; ++k) {
            const float dx = p.x + kCardW - 30 - k * 22.f;
            Diamond(dx, cy, 7 * (on ? pop : 1.f), on ? Col(Mix(EnemyAt(.45f), EnemyAt(1), k / 2.f), a) : Tint(80, 76, 104, .9f * a));
        }
    }
    // cursor glides between cards
    if (row_ < modeRow) {
        const ImVec2 t = CardPos(row_);
        if (cardPos_.x < 0) cardPos_ = t;
        const float k = 1 - std::exp(-dt_ * 18.f);
        cardPos_.x += (t.x - cardPos_.x) * k; cardPos_.y += (t.y - cardPos_.y) * k;
        Cursor(cardPos_.x - 3, cardPos_.y - 2, kCardW + 6, kCardH + 4, Tint(170, 140, 255, .7f * a), 60);
    } else cardPos_ = {-1, -1};
    // what the focused row means
    std::string d1, d2;
    if (row_ < modeRow) {
        const Curse& c = kCurses[row_];
        d1 = std::string(c.name) + "  " + c.effect;
        d2 = std::string("玩法：") + c.play;
    } else if (row_ == modeRow) {
        char b[200];
        sprintf_s(b, "「%s」的幽影赐福：夜烬等级 %d，已用 %d 点", kHeroes[hero].name, progress.Level(), progress.HeroSpent(hero));
        d1 = b;
        d2 = "遗物照常生效；确定 / 点击打开幽影赐福";
    } else {
        const Mult m = LayerMult(layers);
        d1 = "带着这些诅咒出击：夜咒 " + std::to_string(layers) + " 层，敌人血量 " + Times(m.hp) + "、攻击 " + Times(m.atk);
        d2 = "这局打满：夜烬 +" + std::to_string(RunEmbers(layers, kStageCount)) + "，输了也给打到的那部分";
        if (layers > progress.best) d2 += "；首次通关：等级上限 +" + std::to_string(CapFor(layers) - CapFor(progress.best));
    }
    Text(body_, 23, kListX + 20, kDescY, Alpha(C_TEXT, a), d1.c_str());
    Text(body_, 20, kListX + 20, kDescY + 34, Alpha(C_DIM, a), d2.c_str());
    if (designNotes && row_ < modeRow) {
        const Curse& c = kCurses[row_];
        const std::string s = std::string(TierName(c.tier)) + "：" + c.src;
        Text(body_, 20, kListX + kListW - 10, kDescY + 34, Alpha(TierColor(c.tier), .85f * a), s.c_str(), 1);
    }
    // 幽影赐福: the hero going out, its points, a way into its tree
    {
        const float cy = kBtnY + kBtnH * .5f;
        Plate(kListX, kBtnY, kModeW, kBtnH, a / .78f * .9f);
        const std::string em = IconName("E", hero);
        DrawIcon(em, kListX + 34, cy, 38, IconColour(em) ? Tint(255, 255, 255, a) : Col({176, 132, 236}, a));
        TextMid(bold_, 23, kListX + 62, cy, Alpha(row_ == modeRow ? C_TEXT : C_GOLD, a), "幽影赐福");
        char b[64];
        sprintf_s(b, "%s · %d / %d 点", kHeroes[hero].name, progress.HeroSpent(hero), progress.Level());
        TextMid(body_, 20, kListX + kModeW - 40, cy, Alpha(C_DIM, a), b, 1);
        Arrow(kListX + kModeW - 20, cy, 7, true, Alpha(row_ == modeRow ? C_TEXT : C_GOLD, a));
        if (row_ == modeRow) Cursor(kListX - 4, kBtnY - 4, kModeW + 8, kBtnH + 8, Tint(170, 140, 255, .9f * a));
    }
    Plate(kGoX, kBtnY, kGoW, kBtnH, a / .78f * .9f);
    if (row_ == goRow) Cursor(kGoX - 4, kBtnY - 4, kGoW + 8, kBtnH + 8, Tint(170, 140, 255, .9f * a));
    TextMid(bold_, 26, kGoX + kGoW / 2, kBtnY + kBtnH / 2, Alpha(C_TEXT, a), "出击", .5f);
    DrawSetupPanel(a);
}

void YongyeUI::DrawSetupPanel(float a) {
    Panel(kDetX, kDetY, kDetW, kDetH, a);
    const int layers = Layers();
    const float x = kDetX + 30, w = kDetW - 60;
    char b[220];
    sprintf_s(b, "夜咒 %d 层", layers);
    TextMid(bold_, 27, x, 207, Alpha(C_TEXT, a), b);
    TextMid(body_, 20, x + w, 207, Alpha(C_GOLD, a), DepthLabel(layers).c_str(), 1);
    Rule(x, 236, w, a);
    // enemy table
    const Mult m = LayerMult(layers), d1 = kDepth[0], prev = LayerMult(std::max(0, layers - 1));
    const float c1 = x + 400, c2 = x + 545, c3 = x + w;
    TextMid(body_, 20, x, 262, Alpha(C_BLUE, a), "敌人");
    TextMid(body_, 20, c1, 262, Alpha(C_BLUE, a), "普通远征", 1);
    TextMid(body_, 20, c2, 262, Alpha(C_BLUE, a), "深夜 1", 1);
    TextMid(body_, 20, c3, 262, Alpha(C_BLUE, a), "少一层", 1);
    struct RowV { const char* n; double v, vd, vp; ImU32 c; } rows[3] = {
        {"血量", m.hp, m.hp / d1.hp, m.hp / prev.hp, C_TEXT},
        {"攻击", m.atk, m.atk / d1.atk, m.atk / prev.atk, C_TEXT},
        {"难度（血 × 攻）", m.hp * m.atk, m.hp * m.atk / (d1.hp * d1.atk), m.hp * m.atk / (prev.hp * prev.atk), C_GOLD}};
    for (int r = 0; r < 3; ++r) {
        const float cy = float(298 + r * 32);
        TextMid(body_, 21, x, cy, Alpha(rows[r].c, a), rows[r].n);
        TextMid(body_, 21, c1, cy, Alpha(rows[r].c, a), Times(rows[r].v).c_str(), 1);
        TextMid(body_, 21, c2, cy, Alpha(rows[r].c, a), Times(rows[r].vd).c_str(), 1);
        TextMid(body_, 21, c3, cy, Alpha(layers > 0 ? rows[r].c : C_DIM, a), layers > 0 ? Times(rows[r].vp).c_str() : "--", 1);
    }
    Rule(x, 388, w, a);
    DrawLevelChart(x, 400, w, 205, a);
    Rule(x, 616, w, a);
    // curses
    TextMid(bold_, 22, x, 642, Alpha(C_GOLD, a), "夜之诅咒");
    sprintf_s(b, "已选 %d 个 · 共 %d 层 · 可以随意叠加", CurseCount(curses), layers);
    TextMid(body_, 20, x + w, 642, Alpha(C_DIM, a), b, 1);
    std::string list;
    for (int i = 0; i < kCurseCount; ++i)
        if ((curses >> i) & 1) list += (list.empty() ? "" : "　　") + std::string(kCurses[i].name) + " +" + std::to_string(kCurses[i].layers);
    if (list.empty()) list = "没有诅咒：夜咒 0 层，和深夜 1 一样强。左边每打开一个诅咒，层数就往上加。";
    Text(body_, 21, x, 668, Alpha(curses ? C_TEXT : C_DIM, a), list.c_str(), 0, w);
    Rule(x, 790, w, a);
    // 夜烬 every run; the best clear sets the level cap
    TextMid(body_, 20, x, 814, Alpha(C_DIM, a), "这局打满");
    TextMid(body_, 20, x + 250, 814, Alpha(C_DIM, a), "最高通关");
    TextMid(body_, 20, x + 480, 814, Alpha(C_DIM, a), "夜烬等级 / 上限");
    sprintf_s(b, "+%d 夜烬", RunEmbers(layers, kStageCount));
    TextMid(bold_, 32, x, 852, Alpha(C_GOLD, a), b);
    if (progress.best >= 0) sprintf_s(b, "%d 层", progress.best); else sprintf_s(b, "无");
    TextMid(bold_, 32, x + 250, 852, Alpha(C_TEXT, a), b);
    sprintf_s(b, "%d / %d", progress.Level(), progress.Cap());
    TextMid(bold_, 32, x + 480, 852, Alpha(C_TEXT, a), b);
    {   // progress toward the next level
        int into = 0, need = 1; LevelFromEmbers(progress.embers, &into, &need);
        const float bx = x + 480, bw = w - 480, f = progress.Capped() ? 1.f : float(into) / need;
        Rect(bx, 876, bx + bw, 882, Tint(49, 47, 68, .92f * a));
        Rect(bx, 876, bx + bw * f, 882, progress.Capped() ? Tint(204, 176, 112, .9f * a) : Alpha(C_ABYSS, a));
    }
    Text(body_, 20, x, 900, Alpha(C_DIM, .9f * a),
         "每局都给夜烬（输了也给打到的部分）。夜烬提升夜烬等级，每升一级得 1 点；最高通关层数决定等级上限。", 0, w);
}

void YongyeUI::DrawLevelChart(float x, float y, float w, float h, float a) {
    const int N = MaxLayers(), layers = Layers();
    const float pl = 66, pr = 14, pt = 26, pb = 32;
    const double lo = std::log(kDepth[0].hp * kDepth[0].atk) - .06;
    const Mult top = LayerMult(N);
    const double hi = std::log(top.hp * top.atk) + .06;
    auto X = [&](int L) { return x + pl + L * (w - pl - pr) / float(N); };
    auto Y = [&](double v) { return y + pt + float(1 - (std::log(v) - lo) / (hi - lo)) * (h - pt - pb); };
    for (int d = 0; d < 5; ++d) {
        const float yy = Y(kDepth[d].hp * kDepth[d].atk);
        DashedLine(x + pl, yy, x + w - pr, yy, Tint(204, 182, 128, .22f * a), 1.f, 5, 5);
    }
    for (int L = 0; L <= N; L += 3) { char b[8]; sprintf_s(b, "%d", L); TextMid(body_, 20, X(L), y + h - 12, Alpha(L == layers ? C_TEXT : C_DIM, a), b, .5f); }
    Line(X(layers), y + pt, X(layers), y + h - pb, Tint(228, 222, 206, .3f * a), 1.5f);
    for (int L = 0; L < N; ++L) {
        const Mult p = LayerMult(L), q = LayerMult(L + 1);
        Line(X(L), Y(p.hp * p.atk), X(L + 1), Y(q.hp * q.atk), Col(EnemyAt(L / float(N)), a), 3);
    }
    for (int L = 0; L <= N; ++L) {
        const Mult p = LayerMult(L);
        const float px = X(L), py = Y(p.hp * p.atk);
        if (L == layers) ImgFit("MENU_In_Circle_01", px, py, 30, Tint(225, 210, 255, a));
        else if (DepthAnchor(L)) Diamond(px, py, 6, Alpha(C_GOLD, a));
        else g.dl->AddCircleFilled(g.P(px, py), 3.2f * g.s, Tint(176, 142, 255, .85f * a));
        if (const int d = DepthAnchor(L)) {   // alternate below / above the curve so neighbours never touch
            char b[16]; sprintf_s(b, "深夜%d", d);
            if (L == 0) { TextMid(body_, 20, px - 12, py, Alpha(C_GOLD, .85f * a), b, 1); continue; }   // left of the first point
            const bool below = L == 2 || L == 6;
            TextMid(body_, 20, px + (below ? 12.f : -12.f), py + (below ? 22.f : -22.f), Alpha(C_GOLD, .85f * a), b, below ? 0.f : 1.f);
        }
    }
    TextMid(body_, 20, x + w, y + 8, Alpha(C_DIM, .8f * a), "敌人强度（血 × 攻）随夜咒层数", 1);
}

void YongyeUI::DrawDialog() {
    const float a = Ease(dialogT_);
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(0, 0, 6, .76f * a));
    ScaleAt scaled(960, 545, TextScale());   // 字号
    Img("ETERNAL_DIALOG", 575, 355, 770, 380, Tint(255, 255, 255, a));
    const char* yes = "确定";
    if (dialogKind_ == kDialogReset) {
        const std::string name = kHeroes[heroView_].name;
        const int back = progress.HeroSpent(heroView_);
        const std::string t = "重置「" + name + "」的幽影赐福？", s1 = "技艺、绝招、能力、出击的点数将全部退回";
        Text(bold_, 32, 960, 390, Alpha(C_TEXT, a), t.c_str(), .5f);
        Text(body_, 22, 960, 452, Alpha(C_TEXT, .9f * a), s1.c_str(), .5f);
        const std::string l2 = "退回 " + std::to_string(back) + " 点";
        Text(body_, 24, 960, 500, Alpha(C_ABYSS, a), l2.c_str(), .5f);
        yes = "重置";
    } else if (dialogKind_ == kDialogSwitch && switchFrom_ >= 0 && switchTo_ >= 0) {
        const std::string from = SetName(switchFrom_), to = SetName(switchTo_);
        const int set = kSlots[switchFrom_].excl;
        Text(bold_, 32, 960, 390, Alpha(C_TEXT, a), ("换成「" + to + "」？").c_str(), .5f);
        Text(body_, 22, 960, 452, Alpha(C_TEXT, .9f * a), (std::string(SetRule(set)) + " · 当前选择「" + from + "」").c_str(), .5f);
        const Loss l = LossOf(progress, heroView_, -1, Cleared(B(), switchFrom_));
        const std::string l2 = l.nodes ? "「" + from + "」的 " + std::to_string(l.nodes) + " 项将退回 · " + std::to_string(l.points) + " 点" : "";
        Text(body_, 24, 960, 500, Alpha(C_ABYSS, a), l2.c_str(), .5f);
        yes = "切换";
    } else {
        const int layers = Layers();
        Text(bold_, 32, 960, 390, Alpha(C_TEXT, a), "踏入夜咒？", .5f);
        std::string l1 = "夜咒 " + std::to_string(layers) + " 层  " + DepthLabel(layers);
        Text(body_, 24, 960, 446, Alpha(C_ABYSS, a), l1.c_str(), .5f);
        std::string l2;
        for (int i = 0; i < kCurseCount; ++i) if ((curses >> i) & 1) l2 += (l2.empty() ? "" : "、") + std::string(kCurses[i].name);
        l2 = l2.empty() ? "没有诅咒" : "诅咒：" + l2;
        Text(body_, 21, 960, 488, Alpha(C_TEXT, .85f * a), l2.c_str(), .5f, 680);
        std::string l3 = "打满可得 " + std::to_string(RunEmbers(layers, kStageCount)) + " 夜烬";
        if (layers > progress.best) l3 += "，首次通关等级上限提高到 " + std::to_string(CapFor(layers) + progress.CapBonus());
        Text(body_, 21, 960, 548, Alpha(C_DIM, a), l3.c_str(), .5f);
        const std::string l4 = "「" + std::string(kHeroes[hero].name) + "」的幽影赐福和遗物一起生效";
        Text(body_, 21, 960, 580, Alpha(C_GOLD, .9f * a), l4.c_str(), .5f);
    }
    for (int i = 0; i < 2; ++i) {
        const float bx = 700 + i * 280.f;
        const char* sprite = i != dialogFocus_ ? "ETERNAL_BUTTON_NORMAL" : dialogPressed_ && i == 0 ? "ETERNAL_BUTTON_PRESSED"
                             : i == 1 ? "ETERNAL_BUTTON_HOVER" : "ETERNAL_BUTTON_FOCUS";
        Img(sprite, bx, 632, 240, 58, Tint(255, 255, 255, a));
        Text(body_, 26, bx + 120, 642, Alpha(C_TEXT, a), i ? "取消" : yes, .5f);
    }
}

// ============================================================ drawing: 天赋
//  星图 (→→→): the 星脉 map drawn as a star chart. Straight constellation lines (lit: a fine line in a faint
// light; not yet: a row of dots), a small star where a line forks, lit nodes as stars with fine spikes, the sky behind
// in three depths with a faint band of the milky way and now and then a falling star. Light runs star to star along the
// lit lines; a node just lit gets a spark running out to it from its parent, then flares.
// Everything comes from hashes and the clock: nothing is kept between frames.
namespace treefx {
inline unsigned Hash(unsigned x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
inline float H01(unsigned x) { return (Hash(x) & 0xFFFFFF) / float(0x1000000); }
inline ImU32 Fade(ImU32 c, float f) { return (c & ~IM_COL32_A_MASK) | (ImU32(((c >> IM_COL32_A_SHIFT) & 255) * Clamp01(f)) << IM_COL32_A_SHIFT); }
constexpr Rgb kWhite{255, 255, 255};
// line widths, dashes: thicker as the view zooms in past fit (set by DrawMap; nodes grow with the zoom, lines did not)
float gW = 1;
// a thin spike from (x, y) along th (screen radians), fading out toward its tip
void Spike(float x, float y, float th, float len, float w, ImU32 col) {
    const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
    const float ux = std::cos(th), uy = std::sin(th);
    g.dl->PrimReserve(3, 3);
    const ImDrawIdx i0 = (ImDrawIdx)g.dl->_VtxCurrentIdx;
    g.dl->PrimWriteVtx(g.P(x - uy * w, y + ux * w), uv, col);
    g.dl->PrimWriteVtx(g.P(x + uy * w, y - ux * w), uv, col);
    g.dl->PrimWriteVtx(g.P(x + ux * len, y + uy * len), uv, col & ~IM_COL32_A_MASK);
    g.dl->PrimWriteIdx(i0); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 1)); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
}
// a star: four long spikes on the axes, four short ones between
void Star(float x, float y, float len, Rgb t, float al) {
    if (al <= .004f || len <= .5f) return;
    const ImU32 c = Col(Mix(t, kWhite, .6f), al);
    for (int k = 0; k < 4; ++k) Spike(x, y, k * kPi / 2, len, .9f, c);
    for (int k = 0; k < 4; ++k) Spike(x, y, k * kPi / 2 + kPi / 4, len * .38f, .6f, Fade(c, .55f));
}
// a ray out from r0 (w wide there) to r0 + len, fading out toward its tip
void Ray(float x, float y, float th, float r0, float len, float w, ImU32 col) {
    const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
    const float ux = std::cos(th), uy = std::sin(th), bx = x + ux * r0, by = y + uy * r0;
    g.dl->PrimReserve(3, 3);
    const ImDrawIdx i0 = (ImDrawIdx)g.dl->_VtxCurrentIdx;
    g.dl->PrimWriteVtx(g.P(bx - uy * w, by + ux * w), uv, col);
    g.dl->PrimWriteVtx(g.P(bx + uy * w, by - ux * w), uv, col);
    g.dl->PrimWriteVtx(g.P(x + ux * (r0 + len), y + uy * (r0 + len)), uv, col & ~IM_COL32_A_MASK);
    g.dl->PrimWriteIdx(i0); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 1)); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
}
//a lit node's glint ( the old spikes crossed the icon like cross hairs): four rays on the diagonals,
// out from its frame, so nothing crosses the icon or runs along a line on the axes; ax > 0: short ones on the axes too
void Flare(float x, float y, float r0, float len, float ax, Rgb t, float al) {
    if (al <= .004f || len <= .5f) return;
    const ImU32 c = Col(Mix(t, kWhite, .55f), al);
    for (int k = 0; k < 4; ++k) {
        const float th = kPi / 4 + k * kPi / 2;
        Ray(x, y, th, r0, len, 2.4f * gW, Fade(c, .22f));
        Ray(x, y, th, r0, len * .85f, .85f * gW, c);
        if (ax > 0) Ray(x, y, k * kPi / 2, r0, len * ax, .7f * gW, Fade(c, .7f));
    }
}
// a soft quad, a colour at each corner
void Quad(ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 c0, ImU32 c1, ImU32 c2, ImU32 c3) {
    const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
    g.dl->PrimReserve(6, 4);
    const ImDrawIdx i0 = (ImDrawIdx)g.dl->_VtxCurrentIdx;
    g.dl->PrimWriteVtx(g.P(p0.x, p0.y), uv, c0); g.dl->PrimWriteVtx(g.P(p1.x, p1.y), uv, c1);
    g.dl->PrimWriteVtx(g.P(p2.x, p2.y), uv, c2); g.dl->PrimWriteVtx(g.P(p3.x, p3.y), uv, c3);
    g.dl->PrimWriteIdx(i0); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 1)); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 2));
    g.dl->PrimWriteIdx(i0); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 2)); g.dl->PrimWriteIdx((ImDrawIdx)(i0 + 3));
}
// the sky in the map's view. pan: how far the view has been dragged, on the screen (nearer layers follow it more)
void Sky(float x0, float y0, float x1, float y1, ImVec2 pan, float time, float a) {
    const float W = x1 - x0, H = y1 - y0;
    //the milky way: a soft band in from the bottom left, out low at the right, under the branches (
    // it ran behind 技艺 and dimmed its nodes; lower, flatter and fainter now)
    {
        const float ang = -.28f, ux = std::cos(ang), uy = std::sin(ang), nx = -uy, ny = ux;
        const ImVec2 o{760 + pan.x * .04f, 960 + pan.y * .04f};
        constexpr int N = 28;
        constexpr float L0 = -900, L1 = 1500;
        struct Layer { Rgb c; float w, al; };
        static constexpr Layer kLayers[] = {{{92, 76, 170}, 210, .09f}, {{156, 140, 236}, 80, .065f}, {{214, 206, 255}, 26, .035f}};
        for (const Layer& ly : kLayers)
            for (int q = 0; q < N; ++q) {
                const float t0 = L0 + (L1 - L0) * q / N, t1 = L0 + (L1 - L0) * (q + 1) / N;
                // 星图: the swells of the band flow along it (tf)
                auto wid = [&](float t) { const float tf = t - time * 14.f; return ly.w * (.75f + .25f * std::sin(tf * .006f + 1.3f) + .12f * std::sin(tf * .017f)); };
                auto bright = [&](float t) { const float f = (t - L0) / (L1 - L0); return ly.al * a * std::sin(kPi * f) * (.8f + .2f * std::sin((t - time * 14.f) * .011f)); };
                const float w0 = wid(t0), w1 = wid(t1), b0 = bright(t0), b1 = bright(t1);
                const ImVec2 m0{o.x + ux * t0, o.y + uy * t0}, m1{o.x + ux * t1, o.y + uy * t1};
                for (int side = -1; side <= 1; side += 2) {
                    const ImVec2 e0{m0.x + nx * w0 * side, m0.y + ny * w0 * side}, e1{m1.x + nx * w1 * side, m1.y + ny * w1 * side};
                    Quad(m0, e0, e1, m1, Col(ly.c, b0), Col(ly.c, 0), Col(ly.c, 0), Col(ly.c, b1));
                }
            }
        for (int q = 0; q < 180; ++q) {   // its stars, thick down the middle of the band
            const float t = L0 + std::fmod((L1 - L0) * H01(q * 5 + 900) + time * 9.f, L1 - L0), g0 = H01(q * 5 + 901) + H01(q * 5 + 902) + H01(q * 5 + 903) - 1.5f;   // drifting along it
            const float x = o.x + ux * t + nx * g0 * 120, y = o.y + uy * t + ny * g0 * 120;
            if (x < x0 || x > x1 || y < y0 || y > y1) continue;
            const float tw = .6f + .4f * std::sin(time * (.7f + H01(q + 77)) + q);
            g.dl->AddCircleFilled(g.P(x, y), (.45f + .5f * H01(q * 5 + 904)) * g.s, Tint(214, 206, 255, (.14f + .3f * H01(q * 5 + 905)) * tw * a), 5);
        }
    }
    // stars in three depths (星图: and a dust of faint far ones); each drifts along the band, the nearer the faster,
    // round the map, fading in and out at its edges
    struct Depth { int n; float par, r0, r1, a0, a1, v; };
    static constexpr Depth kDepths[] = {{170, .03f, .55f, .95f, .2f, .45f, 4}, {80, .07f, .8f, 1.25f, .32f, .62f, 7}, {16, .13f, 1.1f, 1.5f, .55f, .85f, 12},
                                        {260, .015f, .45f, .75f, .12f, .32f, 2}};
    const float dvx = std::cos(-.28f), dvy = std::sin(-.28f);
    auto wrapTo = [](float v, float m) { v = std::fmod(v, m); return v < 0 ? v + m : v; };
    for (int d = 0; d < 4; ++d) {
        const Depth& D = kDepths[d];
        for (int q = 0; q < D.n; ++q) {
            const unsigned s = d * 1000 + q;
            const float x = x0 + wrapTo(H01(s * 3 + 1) * W + pan.x * D.par + time * D.v * dvx, W), y = y0 + wrapTo(H01(s * 3 + 2) * H + pan.y * D.par + time * D.v * dvy, H);
            const float edge = Clamp01(std::min(std::min(x - x0, x1 - x), std::min(y - y0, y1 - y)) / 40);
            const float tw = .55f + .45f * std::sin(time * (.5f + 1.2f * H01(s * 3 + 3)) + q * 2.1f);
            const float al = (D.a0 + (D.a1 - D.a0) * H01(s * 7 + 5)) * tw * a * edge, r = D.r0 + (D.r1 - D.r0) * H01(s * 7 + 6);
            if (d == 2) {   // no spikes (those mark the lit nodes); now and then one brightens a moment
                const float fl = std::pow(std::max(0.f, std::sin(time * (.2f + .15f * H01(s * 7 + 8)) + q * 1.9f)), 60.f);
                ImgFit("YY_GLOW", x, y, 10 + 14 * fl, Tint(190, 180, 255, (al * .25f + .45f * fl * a * edge)));
            }
            g.dl->AddCircleFilled(g.P(x, y), r * g.s, Tint(226, 222, 255, al), 6);
        }
    }
    // a falling star now and then (星图): it brightens in and speeds up, its tail
    // tapers and fades behind it (a soft glow round a fine core), it flares once and burns out leaving a few sparks; each
    // its own way, speed and length
    {
        constexpr float kEvery = 7;
        const float cyc = std::floor(time / kEvery), at = time - cyc * kEvery;
        const unsigned k0 = unsigned(cyc) * 13;
        const float start = .5f + 5 * H01(k0 + 1), dur = .75f + .5f * H01(k0 + 5), len = 320 + 300 * H01(k0 + 6);
        const float u = (at - start) / dur;
        if (u > 0 && u < 1.5f) {
            const float sx = x0 + W * (.3f + .65f * H01(k0 + 2)), sy = y0 + H * (.04f + .32f * H01(k0 + 3));
            const float th = kPi * (.73f + .14f * H01(k0 + 4)), cx = std::cos(th), cy = std::sin(th), nx = -cy, ny = cx;
            auto along = [&](float f) { return ImVec2(sx + cx * len * f, sy + cy * len * f); };
            auto path = [](float q) { q = Clamp01(q); return q * (.55f + .45f * q); };   // speeding up
            auto smooth = [](float e0, float e1, float v) { v = Clamp01((v - e0) / (e1 - e0)); return v * v * (3 - 2 * v); };
            const float uc = std::min(u, 1.f), f = path(uc);
            const float flare = std::exp(-(uc - .8f) * (uc - .8f) / (2 * .05f * .05f));
            const float b = smooth(0, .14f, u) * (1 - smooth(.86f, 1.f, u)) * (.75f + .5f * flare) * a;
            if (b > .004f) {
                const float tailF = std::min(f, .3f * (.4f + .6f * uc));   // longer as it speeds up
                constexpr int N = 14;
                ImVec2 P[N + 1];
                float hw[N + 1], al[N + 1];
                for (int i = 0; i <= N; ++i) {
                    const float q = float(i) / N;
                    P[i] = along(f - tailF * q);
                    hw[i] = (1.4f * (1 - q) + .15f) * (.8f + .4f * flare);
                    al[i] = b * std::pow(1 - q, 1.6f);
                }
                auto ribbon = [&](float wk, Rgb c, float ak) {   // centre bright, edges clear
                    for (int i = 0; i < N; ++i)
                        for (int sd = -1; sd <= 1; sd += 2) {
                            const ImVec2 e0{P[i].x + nx * hw[i] * wk * sd, P[i].y + ny * hw[i] * wk * sd}, e1{P[i + 1].x + nx * hw[i + 1] * wk * sd, P[i + 1].y + ny * hw[i + 1] * wk * sd};
                            treefx::Quad(P[i], e0, e1, P[i + 1], Col(c, al[i] * ak), Col(c, 0), Col(c, 0), Col(c, al[i + 1] * ak));
                        }
                };
                ribbon(4.5f, {150, 140, 240}, .22f);   // its glow
                ribbon(1.f, {236, 234, 255}, 1.f);     // the core
                ImgFit("YY_GLOW", P[0].x, P[0].y, 18 + 16 * flare, Tint(206, 198, 255, (.5f + .3f * flare) * b));
                g.dl->AddCircleFilled(g.P(P[0].x, P[0].y), (1.2f + .7f * flare) * g.s, Tint(252, 250, 255, std::min(1.f, b * 1.2f)), 8);
            }
            if (u > .86f) {   // sparks where it burnt out, drifting on and fading
                const ImVec2 E = along(path(.9f));
                const float st = (u - .86f) * dur;
                for (int q = 0; q < 4; ++q) {
                    const float ang = th + (H01(k0 + 20 + q) - .5f) * .7f, sp = 25 + 45 * H01(k0 + 30 + q), life = .3f + .25f * H01(k0 + 40 + q);
                    if (st > life) continue;
                    const float fa = (1 - st / life) * .8f * a, d = sp * st;
                    g.dl->AddCircleFilled(g.P(E.x + std::cos(ang) * d, E.y + std::sin(ang) * d), .9f * g.s, Tint(236, 232, 255, fa), 6);
                }
            }
        }
    }
}
// a lit line: a faint light round a fine bright core (w: kStarW, thicker toward the middle)
constexpr int kRunPts = 256;   // a run along curves (each up to ~42 points) over a few pieces
void LitLine(const ImVec2* p, int n, Rgb t, float al, float w) {
    ImVec2 q[kRunPts];
    n = std::min(n, kRunPts);
    for (int k = 0; k < n; ++k) q[k] = g.P(p[k].x, p[k].y);
    w *= gW;
    g.dl->AddPolyline(q, n, Col(t, .07f * al), 0, 7 * w * g.s);
    g.dl->AddPolyline(q, n, Col(t, .2f * al), 0, 2.6f * w * g.s);
    g.dl->AddPolyline(q, n, Col(Mix(t, kWhite, .5f), .95f * al), 0, (1.f + .25f * w) * g.s);
}
// the point f of the way along a polyline (by length)
ImVec2 Along(const ImVec2* p, int n, float f) {
    float L = 0;
    for (int k = 1; k < n; ++k) L += std::hypot(p[k].x - p[k - 1].x, p[k].y - p[k - 1].y);
    float want = Clamp01(f) * L;
    for (int k = 1; k < n; ++k) {
        const float l = std::hypot(p[k].x - p[k - 1].x, p[k].y - p[k - 1].y);
        if (want <= l || k == n - 1) { const float u = l > 0 ? Clamp01(want / l) : 0; return {p[k - 1].x + (p[k].x - p[k - 1].x) * u, p[k - 1].y + (p[k].y - p[k - 1].y) * u}; }
        want -= l;
    }
    return p[0];
}
// light passing along a lit line now and then, from its start to its end (seed: which line, so each keeps its own beat)
void Pass(const ImVec2* p, int n, unsigned seed, float time, Rgb t, float al) {
    const float per = 3.2f + 3.f * H01(seed * 3 + 1), ph = std::fmod(time / per + H01(seed * 3 + 2), 1.f), run = .38f;
    if (ph >= run) return;
    const float f = ph / run, fade = std::sin(kPi * f);
    for (int k = 0; k < 4; ++k) {   // the light and a short tail behind it
        const ImVec2 v = Along(p, n, f - k * .025f);
        const float ta = fade * (1 - k / 4.f) * (1 - k / 4.f);
        if (!k) ImgFit("YY_GLOW", v.x, v.y, 22, Col(t, .5f * ta * al));
        g.dl->AddCircleFilled(g.P(v.x, v.y), (k ? 1.1f : 1.6f) * g.s, Col(Mix(t, kWhite, .7f), .95f * ta * al), 6);
    }
}
}   // namespace treefx

void YongyeUI::DrawNode(int id, float x, float y, float size, float a, bool focus) {
    const Def& d = D(id);
    const int st = NodeState(id);
    const bool blocked = Blocked(id);
    if (st == 0 && !focus) { size *= LockedScale(d, id); a *= StarChart() ? .85f : .62f; }   // 星图 // not open yet: smaller and quiet, still readable
    if (blocked && !focus) a *= StarChart() ? .75f : .4f;                 //another direction holds the points (星图: still readable)
    const Choice* ch = ChoiceIn(d);
    const bool afford = !blocked && st >= 1 && Affordable(id);
    const float pulse = .5f + .5f * std::sin(time_ * 3.2f);
    const Rgb tint = NodeTint(id);
    const bool special = BigKind(d), sink = d.flags & kFlagAttr, round = RoundKind(d, id);
    if (StarChart() && gInMap) {   // 星图: zoomed out a node is a star - lit a bright one with
        // spikes, open a small pale one (ringed while affordable), locked a faint point; its frame and icon come up as the view
        // zooms in or the mouse finds it
        const float k = gDetail[id], sa = a * (1 - k);
        if (sa > .004f) {
            const float mag = special ? 1.4f : 1.f, tw = .8f + .2f * std::sin(time_ * (1.1f + .13f * (id % 9)) + id * 1.7f);
            if (st >= 2) {
                const float flare = std::max(LitFlare(id, time_), id == litId_ && litT_ < 1.3f && time_ - gOnAt[id] > 2.f ? std::sin(kPi * Clamp01((litT_ - .4f) / .9f)) : 0.f);   // 星图: as its light lands (another pick on a lit node: at once)
                ImgFit("YY_GLOW", x, y, (46 + 34 * flare) * mag, Col(tint, (.42f + .3f * flare) * sa));
                ImgFit("YY_GLOW", x, y, 16 * mag, Col(Mix(tint, {255, 255, 255}, .5f), .75f * sa));
                treefx::Star(x, y, (16 + 14 * flare) * mag * tw, tint, (.85f + .15f * flare) * sa);
                g.dl->AddCircleFilled(g.P(x, y), 3.3f * mag * g.s, Col(Mix(tint, {255, 255, 255}, .75f), sa), 12);
            } else if (st == 1) {
                ImgFit("YY_GLOW", x, y, 22 * mag, Col(tint, .22f * tw * sa));
                g.dl->AddCircleFilled(g.P(x, y), 2.6f * mag * g.s, Col(Mix(tint, {222, 218, 242}, .55f), .9f * tw * sa), 10);
                if (afford) g.dl->AddCircle(g.P(x, y), 7.5f * mag * g.s, Col(Mix(tint, {226, 222, 244}, .5f), (.3f + .3f * pulse) * sa), 20, 1.f * g.s);
            } else { ImgFit("YY_GLOW", x, y, 12 * mag, Col(tint, .1f * sa)); g.dl->AddCircleFilled(g.P(x, y), 2.1f * mag * g.s, Col(Mix(tint, {176, 174, 202}, .5f), .8f * tw * sa), 8); }
            if (const float o = st < 2 ? OutFade(id, time_) : 0.f; o > 0) {   // 星图: just gone out: its light shrinks away
                ImgFit("YY_GLOW", x, y, 46 * mag * (.4f + .6f * o), Col(tint, .42f * o * sa));
                treefx::Star(x, y, 16 * mag * o, tint, .85f * o * sa);
            }
        }
        if (k <= .004f) return;
        a *= k; size *= .55f + .45f * k;
    }
    const float r = size * .5f;
    auto diamond = [&](float rr, ImU32 col, float thick) {
        const ImVec2 q[4] = {g.P(x, y - rr), g.P(x + rr, y), g.P(x, y + rr), g.P(x - rr, y)};
        if (thick <= 0) g.dl->AddQuadFilled(q[0], q[1], q[2], q[3], col);
        else g.dl->AddQuad(q[0], q[1], q[2], q[3], col, thick * g.s);
    };
    const Rgb lit = Mix(tint, {255, 246, 230}, .35f);
    const ImU32 edge = st == 3 ? Col(lit, a) : st == 2 ? Tint(222, 216, 244, .95f * a)
                     : afford ? Tint(232, 228, 246, (.5f + .4f * pulse) * a) : st == 1 ? Tint(160, 156, 180, .7f * a) : Tint(110, 106, 128, .55f * a);
    if (frameStyle >= 6) {   // 雾: a thin line over a see-through body, a soft light once lit
        const Rgb pale{226, 222, 244};
        // 星脉 keeps the lit look; an unlit node's line, glow and icon go dim
        const Rgb lc = frameStyle == 8 ? (st >= 2 ? Mix(tint, {255, 255, 255}, .2f) : st == 1 ? Mix(tint, {120, 118, 140}, .4f) : Mix(tint, {90, 88, 110}, .55f))
                     : st >= 2 ? Mix(lit, pale, .45f) : pale;
        // 星图: keep unlit frames dimmer than lit ones.
        const float lineA = st == 3 ? .95f : st == 2 ? .8f : StarChart() ? (afford ? .55f + .18f * pulse : st == 1 ? .5f : .44f)
                          : frameStyle == 8 ? (afford ? .26f + .12f * pulse : st == 1 ? .22f : .2f)
                          : afford ? .5f + .3f * pulse : st == 1 ? .4f : .24f;
        if (StarFx() && st >= 2) {   //  星图: a lit node is a star - a glow and rays out of its frame, twinkling; one just lit flares
            const float flare = std::max(LitFlare(id, time_), id == litId_ && litT_ < 1.3f && time_ - gOnAt[id] > 2.f ? std::sin(kPi * Clamp01((litT_ - .4f) / .9f)) : 0.f);   // 星图: as its light lands (another pick on a lit node: at once)
            const float tw = .75f + .25f * std::sin(time_ * (1.1f + .13f * (id % 9)) + id * 1.7f);
            const float mag = (special ? 1.2f : 1.f) * (st == 3 ? 1.12f : 1.f);
            ImgFit("YY_GLOW", x, y, size * (2.4f + 1.6f * flare) * mag, Col(tint, (.18f + .22f * flare) * a));
            treefx::Flare(x, y, r * (round ? .9f : .8f),size * (.42f + .8f * flare) * mag * tw, flare * .7f, tint, (.62f + .3f * flare) * a);
        } else if (const float o = StarFx() ? OutFade(id, time_) : 0.f; o > 0) {   // 星图: just gone out
            ImgFit("YY_GLOW", x, y, size * 2.4f * (.5f + .5f * o), Col(tint, .18f * o * a));
            treefx::Flare(x, y, r * (round ? .9f : .8f), size * .42f * o, 0, tint, .62f * o * a);
        }
        if (st >= 2) ImgFit("YY_GLOW", x, y, size * 1.7f, Col(lc, (st == 3 ? .2f : .13f) * a));
        else if (afford && frameStyle != 8) ImgFit("YY_GLOW", x, y, size * 1.5f, Col(pale, (.04f + .05f * pulse) * a));
        const bool hot = focus && frameStyle == 8;   // 星脉 focus: its own line bright, a glow in its colour, no second ring
        const Rgb lcF = hot ? Mix(lc, {255, 255, 255}, .5f) : lc;
        const float laF = hot ? 1.f : lineA, lw = hot ? 1.7f : 1.2f;
        if (focus) ImgFit("YY_GLOW", x, y, size * (hot ? 2.1f : 1.9f), Col(hot ? Mix(tint, pale, .5f) : pale, (hot ? .3f : .2f) * a));
        const Rgb body = Mix({10, 9, 20}, tint, st >= 2 ? .14f : .05f);
        const float bodyA = StarFx() ? .78f : .55f;   //  星图: the sky stays out from under the icon
        if (round) {
            g.dl->AddCircleFilled(g.P(x, y), r * .86f * g.s, Col(body, bodyA * a), 40);
            g.dl->AddCircle(g.P(x, y), r * .86f * g.s, Col(lcF, laF * a), 48, lw * g.s);
            if ((special || sink) && st >= 1) g.dl->AddCircle(g.P(x, y), r * 1.0f * g.s, Col(lc, lineA * .3f * a), 48, 1.f * g.s);
            if (focus && !hot) g.dl->AddCircle(g.P(x, y), r * 1.14f * g.s, Col(pale, .75f * a), 48, 1.1f * g.s);
            if (ch && IsMany(*ch) && ch->count <= 12) {
                for (int k = 0; k < ch->count; ++k) {
                    const float ang = -kPi / 2 + (k - (ch->count - 1) * .5f) * (ch->count > 8 ? .24f : .36f);
                    const bool on = Taken(*ch, V(id), k) > 0;
                    g.dl->AddCircleFilled(g.P(x + std::cos(ang) * r * 1.1f, y + std::sin(ang) * r * 1.1f), size * (on ? .045f : .03f) * g.s,
                                          on ? Col(lc, a) : Tint(150, 146, 172, .6f * a), 10);
                }
            }
        } else {
            const float dd = r * 1.06f;
            diamond(dd, Col(body, bodyA * a), 0);
            diamond(dd, Col(lcF, laF * a), lw);
            if (focus && !hot) diamond(dd * 1.24f, Col(pale, .75f * a), 1.1f);
        }
    } else {
    // light behind the socket (a faint halo once it is open)
    if (st == 1 && !blocked) ImgFit("MENU_In_Circle_01", x, y, size * 1.9f, Col(tint, .2f * a));
    if (st >= 2) ImgFit(round ? "MENU_In_Motif_08" : "MENU_In_Circle_01", x, y, size * (round ? 2.2f : 2.1f), Col(lit, (st == 3 ? .5f : .3f) * a));
    if ((special || sink) && st >= 1 && !blocked) ImgRotated("MENU_FE_LockOn_00", x, y, size * 1.6f, time_ * .35f, Col(Mix(tint, {255, 230, 200}, .3f), (st >= 2 ? .85f : .35f) * a));
    if (focus) ImgRotated("MENU_FE_LockOn_01", x, y, size * (round ? 1.55f : 1.75f), time_ * .7f, Tint(205, 185, 255, .9f * a));
    const Rgb fill = Mix({14, 12, 26}, tint, st == 3 ? .26f : st == 2 ? .18f : st == 1 ? .08f : .04f);   // dark glass: the glow and the icon carry the colour
    if (round) {
        g.dl->AddCircleFilled(g.P(x, y), r * .92f * g.s, Tint(5, 5, 12, a), 40);
        ImgFit("MENU_FE_Magic_00", x, y, size * 1.12f, Tint(255, 255, 255, (st == 0 ? .5f : 1.f) * a));
        g.dl->AddCircleFilled(g.P(x, y), r * .74f * g.s, Col(fill, a), 40);
        g.dl->AddCircle(g.P(x, y), r * .74f * g.s, Col(Mix(tint, {255, 255, 255}, .2f), (st >= 2 ? .5f : .2f) * a), 40, 1.f * g.s);
        if (st == 3) ImgFit("MENU_FE_Magic_02", x, y, size * 1.22f, Col(lit, a));
        else if (st == 2) ImgFit("MENU_FE_Magic_02", x, y, size * 1.22f, Tint(190, 170, 255, .8f * a));
        else if (afford) ImgFit("MENU_FE_Magic_02", x, y, size * 1.22f, Tint(226, 222, 244, (.35f + .4f * pulse) * a));
        if (ch && IsMany(*ch) && ch->count <= 12) {   // one pip per option over its top, lit when picked
            for (int k = 0; k < ch->count; ++k) {
                const float ang = -kPi / 2 + (k - (ch->count - 1) * .5f) * (ch->count > 8 ? .24f : .36f);
                const bool on = Taken(*ch, V(id), k) > 0;
                Diamond(x + std::cos(ang) * r * 1.16f, y + std::sin(ang) * r * 1.16f, size * (on ? .075f : .055f),
                        on ? Col(Mix(lit, {255, 236, 190}, .4f), a) : Tint(110, 104, 132, .85f * a));
            }
        }
    } else {
        const float dd = r * 1.12f;   // a diamond reads smaller than a circle of the same size
        diamond(dd, Tint(5, 5, 12, .97f * a), 0);
        diamond(dd * .8f, Col(fill, a), 0);
        diamond(dd, edge, 1.3f); diamond(dd * .8f, Alpha(edge, .2f), 1.f);
    }
    }   // the old frames
    // the icon: line glyphs take the arm's colour; coloured art keeps its own and only dims until reached
    const std::string icon = NodeIcon(d, heroView_, IsPickRoot(id) ? Rank(1) << B().Pick(id) : V(id));
    const bool colour = IconColour(icon), square = colour && icon.compare(0, 4, "M401") == 0;
    const bool star = frameStyle == 8;   // 星脉 unlit icons dim
    const float dimA = StarChart() ? (st == 1 ? .88f : .78f) : .55f;   // 星图: dim, still readable
    const ImU32 ic = colour ? (st >= 2 ? Tint(255, 255, 255, a) : st == 1 ? (star ? Tint(150, 150, 166, dimA * a) : Tint(196, 196, 210, .9f * a)) : Tint(150, 148, 166, (star ? dimA : .8f) * a))
                            : star ? Col(st >= 2 ? Mix(tint, {255, 255, 255}, .4f) : st == 1 ? Mix(tint, {140, 136, 156}, .5f) : Mix(tint, {110, 106, 130}, .55f), (st >= 2 ? 1.f : dimA) * a)
                            : Col(st >= 2 ? Mix(tint, {255, 255, 255}, .62f) : st == 1 ? Mix(tint, {210, 206, 196}, .55f) : Mix(tint, {120, 116, 140}, .6f), (st == 1 ? .85f : 1.f) * a);
    const float ipx = size * (square ? .56f : colour ? (round ? .8f : .64f) : round ? .6f : .56f);
    if ((star ? st >= 2 : st >= 1) && !colour) DrawIcon(icon, x, y, ipx * 1.28f, Alpha(ic, .2f));   // a faint bloom (星脉: lit only)
    if (!DrawIcon(icon, x, y, ipx, ic)) {   // no atlas in this pak: the first character, as before
        const std::string c1 = FirstChar(d.name);
        TextMid(bold_, std::max(15.f, size * (round ? .4f : .34f)), x, y, ic, c1.c_str(), .5f);
    }
    if (!StarFx() && id == litId_ && litT_ < .5f) ImgFit(round ? "MENU_FE_Magic_02" : "MENU_In_Circle_00", x, y, size * (1.2f + litT_ * 1.8f), Tint(240, 225, 255, (1 - litT_ * 2) * a));
}

// Level pill (tiered "1/3", attributes "+5", multi picks "2/24") once it holds points or can; the name joins it when
// zoomed well in or focused. Across the lane, so it never sits on the next node.
void YongyeUI::DrawNodeTag(int id, float a) {
    const Def& d = D(id);
    const int st = NodeState(id);
    const bool big = BigKind(d), focus = id == nodeFocus_;
    const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
    int side = TagSide(id);
    const Choice* ch = ChoiceIn(d);
    float r = NodeSize(d, id) * zoom_ * NodeBoost() * .5f * (st == 0 && !focus ? LockedScale(d, id) : 1.f) * (big ? 1.2f : 1.12f) + (ch ? 6.f : 0.f);
    if (StarChart() && !lentMap_) r = 9.f + (r - 9.f) * gDetail[id];   // 星图: a star's name close by
    const float fit = ZoomFit(heroView_);
    // the card sits in its own column, so a name stays under its node; lit ones are named at any zoom
    const float nameA = focus || st >= 2 ? 1.f : Clamp01((zoom_ / fit - 1.25f) / .15f) * (st == 0 ? (StarChart() ? .9f : .7f) : 1.f);
    const float pillA = focus || V(id) ? 1.f : Clamp01((zoom_ / fit - 2.2f) / .2f) * (st >= 1 ? 1.f : 0.f);   // empty ones only up close
    const bool afford = st >= 1 && Affordable(id);
    char rk[16] = "";
    if (ch) { if (ch->kind == Pick::Multi && V(id)) sprintf_s(rk, "%d 份", TakenAll(*ch, V(id))); }   // copies in all
    else if (d.ranks > 1) sprintf_s(rk, "%d/%d", int(V(id)), d.ranks);
    ImFont* nf = big || focus ? bold_ : body_;
    const float tk = TextScale(), npx = DrawnPx(big ? 20.f : 18.f) * tk, rpx = DrawnPx(18) * tk;   // 字号
    const float pw = !*rk || pillA <= 0 ? 0.f : TextW(body_, rpx, rk) + 12 * tk, ph = 22 * tk, nh = nameA > 0 ? 25.f * tk : 0;
    const char* tagName = IsPickRoot(id) ? PickNow(id).name : d.name;
    float nw = nameA > 0 ? TextW(nf, npx, tagName) : 0;
    if (pw <= 0 && nw <= 0) return;
    // where the tag's box goes: 0 below, 2 above, 1 / -1 right / left, 3 / -3 off the lower corners, 4 / -4 the upper ones
    auto tagBox = [&](int o, float& x0, float& y0, float& w_, float& h_) {
        const bool vv = o == 0 || o == 2;
        w_ = vv ? std::max(pw, nw) : pw + (nw > 0 && pw > 0 ? 6 : 0) + nw;
        h_ = vv ? (pw > 0 ? ph : 0) + nh : std::max(ph, nh);
        x0 = s.x - w_ / 2; y0 = s.y + r + 3;
        if (o == 2) y0 = s.y - r - 3 - h_;
        else if (o == 1 || o == -1) { x0 = o > 0 ? s.x + r + 6 : s.x - r - 6 - w_; y0 = s.y - h_ / 2; }
        else if (o != 0) { x0 = o > 0 ? s.x + r * .6f + 4 : s.x - r * .6f - 4 - w_; y0 = std::abs(o) == 3 ? s.y + r * .6f : s.y - r * .6f - h_; }
    };
    if (StarMap() && gLinePts > 0) {   // the first side whose box no drawn line crosses (or a corner's)
        const int order[9] = {side, 0, 1, -1, 2, 3, -3, 4, -4};
        int best = side, bestHits = 1 << 30;
        for (int o : order) {
            float x0, y0, w_, h_;
            tagBox(o, x0, y0, w_, h_);
            int hits = 0;
            for (int k = 0; k < gLinePts; ++k) {
                const ImVec2& q = gLinePt[k];
                hits += q.x > x0 - 3 && q.x < x0 + w_ + 3 && q.y > y0 - 3 && q.y < y0 + h_ + 3;
            }
            for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j) {   // on another node, it would be hidden
                if (j == id || !Shown(j)) continue;
                const ImVec2 q = MapPos(j), u = ToScreen(q.x, q.y);
                const float rr = NodeSize(D(j), j) * zoom_ * NodeBoost() * .5f * (NodeState(j) == 0 ? LockedScale(D(j), j) : 1.f);
                if (u.x + rr > x0 && u.x - rr < x0 + w_ && u.y + rr > y0 && u.y - rr < y0 + h_) hits += 1000;
            }
            for (int k = 0; k < gNameBoxes; ++k) {   // … or on a name already down
                const ImVec4& b = gNameBox[k];
                if (b.z + 4 > x0 && b.x - 4 < x0 + w_ && b.w > y0 && b.y < y0 + h_) hits += 1000;
            }
            if (OnTitle(x0, y0, x0 + w_, y0 + h_)) hits += 1000;   // … or on a branch title
            if (hits < bestHits) { bestHits = hits; best = o; }
            if (!hits) break;
        }
        side = best;
    }
    const bool vert = side == 0 || side == 2;
    float bx, by, bw, bh;
    tagBox(side, bx, by, bw, bh);
    float px = bx, py = by, nx = bx, ny = by;
    if (vert) { px = s.x - pw / 2; nx = s.x - nw / 2; py = by; ny = by + (pw > 0 ? ph : 0); }
    else {
        py = by + (bh - ph) / 2; ny = by + (bh - nh) / 2;
        if (side > 0) { px = bx; nx = bx + pw + (pw > 0 ? 6 : 0); } else { nx = bx; px = bx + bw - pw; }
    }
    if (pw > 0) {
        g.dl->AddRectFilled(g.P(px, py), g.P(px + pw, py + ph), Tint(6, 6, 14, .82f * pillA * a), ph * .5f * g.s);
        const ImU32 tc = st == 3 && !afford ? C_ABYSS : st >= 2 ? C_TEXT : afford ? C_GOLD : C_DIM;
        TextMid(body_, rpx, px + pw / 2, py + ph / 2, Alpha(tc, pillA * a), rk, .5f);
    }
    // a name that would sit on another node stays hidden (the card names it on hover)
    if (nw > 0 && !focus)
        for (int j = HeroFrom(heroView_); j < HeroTo(heroView_) && nw > 0; ++j) {
            if (j == id || !Shown(j)) continue;
            const ImVec2 q = MapPos(j), t = ToScreen(q.x, q.y);
            const float rr = NodeSize(D(j), j) * zoom_ * NodeBoost() * .5f * (NodeState(j) == 0 ? LockedScale(D(j), j) : 1.f);
            if (t.x + rr > nx && t.x - rr < nx + nw && t.y + rr > ny && t.y - rr < ny + nh) nw = 0;
        }
    // … or on a name already down (lists of items sit close)
    if (nw > 0 && !focus)
        for (int k = 0; k < gNameBoxes && nw > 0; ++k) {
            const ImVec4& o = gNameBox[k];
            if (o.z + 4 > nx && o.x - 4 < nx + nw && o.w > ny && o.y < ny + nh) nw = 0;
        }
    if (nw > 0 && !focus) {   // … or on a branch title (its glyphs, not the whole row box)
        const float vh = npx * uitext::scale * .36f, mid = ny + nh * .5f;
        if (OnTitle(nx, mid - vh, nx + nw, mid + vh)) nw = 0;
    }
    if (nw > 0 && gNameBoxes < kSlotTotal) gNameBox[gNameBoxes++] = {nx, ny, nx + nw, ny + nh};
    if (nw > 0) {
        const ImU32 lc = big ? Col(Mix(NodeTint(id), {255, 240, 220}, .35f), 1) : st >= 2 ? C_TEXT : st == 1 ? C_GOLD : C_DIM;
        TextMid(nf, npx, nx + nw / 2, ny + nh / 2, Alpha(lc, nameA * a * (Blocked(id) ? (StarChart() ? .75f : .45f) : 1.f)), tagName, .5f);
    }
}


// 星图: lighting goes out from the lit part (dep: the parents lighting with it, in a row), going out comes back
// from the tips (hgt: the children going out with it); a node opened or shut by that follows its parent
void YongyeUI::TreeAnim(int from, int to) {
    gStOv = false;
    if (!StarFx() || lentMap_) return;
    const bool fresh = heroView_ != gAnimKey || time_ < gAnimSeen || time_ - gAnimSeen > .25f;   // another hero, or the map was away
    gAnimKey = heroView_; gAnimSeen = time_;
    int8_t now[kSlotTotal];
    for (int j = from; j < to; ++j) now[j] = int8_t(NodeState(j));
    if (fresh) {
        for (int j = 0; j < kSlotTotal; ++j) { gShowSt[j] = -1; gOnAt[j] = gOffAt[j] = -99; }
        for (int j = from; j < to; ++j) gWasSt[j] = now[j];
        gStOv = true;
        return;
    }
    bool on[kSlotTotal] = {}, off[kSlotTotal] = {}, chg[kSlotTotal] = {}, any = false;
    for (int j = from; j < to; ++j) {
        if (now[j] == gWasSt[j]) continue;
        const int8_t shown = gShowSt[j] >= 0 ? gShowSt[j] : gWasSt[j];
        chg[j] = any = true;
        on[j] = shown < 2 && now[j] >= 2;
        off[j] = shown >= 2 && now[j] < 2;
    }
    if (any) {
        int dep[kSlotTotal] = {}, hgt[kSlotTotal] = {}, maxDep = 0, maxH = 0;
        for (int it = 0, more = 1; more && it < 64; ++it) {
            more = 0;
            for (int j = from; j < to; ++j)
                for (int q : kSlots[j].par) {
                    if (q < 0) break;
                    if (q < from || q >= to) continue;
                    if (on[j] && on[q] && dep[q] + 1 > dep[j]) { dep[j] = dep[q] + 1; more = 1; }
                    if (off[j] && off[q] && hgt[j] + 1 > hgt[q]) { hgt[q] = hgt[j] + 1; more = 1; }
                }
        }
        for (int j = from; j < to; ++j) { if (on[j]) maxDep = std::max(maxDep, dep[j]); if (off[j]) maxH = std::max(maxH, hgt[j]); }
        const float T = std::clamp(1.3f / (maxDep + 1), .2f, .45f), T2 = std::clamp(1.f / (maxH + 1), .16f, .32f);
        for (int j = from; j < to; ++j) {
            if (!chg[j]) continue;
            const int8_t shown = gShowSt[j] >= 0 ? gShowSt[j] : gWasSt[j];
            if (on[j]) { gOnAt[j] = time_ + dep[j] * T; gOnDur[j] = T; gSwAt[j] = gOnAt[j] + T * .9f; gOffAt[j] = -99; }
            else if (off[j]) { gOffAt[j] = time_ + hgt[j] * T2; gOffDur[j] = T2; gSwAt[j] = gOffAt[j]; gOnAt[j] = -99; }
            else {
                float at = time_;
                for (int q : kSlots[j].par) {
                    if (q < 0) break;
                    if (q < from || q >= to) continue;
                    if (on[q]) at = std::max(at, gSwAt[q]);
                    if (off[q]) at = std::max(at, gOffAt[q]);
                }
                gSwAt[j] = at;
            }
            gShowSt[j] = gSwAt[j] > time_ ? shown : int8_t(-1);
        }
    }
    for (int j = from; j < to; ++j) {
        gWasSt[j] = now[j];
        if (gShowSt[j] >= 0 && time_ >= gSwAt[j]) gShowSt[j] = -1;
    }
    gStOv = true;
}

void YongyeUI::DrawMap(float a) {
    const int hv = heroView_, from = HeroFrom(hv), to = HeroTo(hv);
    MemoCheck();
    struct MemoHold { bool& on; explicit MemoHold(bool& b) : on(b) { on = true; } ~MemoHold() { on = false; } } memoHold(memoHeld_);
    TreeAnim(from, to);   // 星图
    struct StOvOff { ~StOvOff() { gStOv = false; } } stOvOff;
    const Bounds Bd = TreeBounds(hv);
    const float rim = RimR(hv) * gGrow;
    // smooth camera; it pans freely at any zoom, only the view's centre stays over the map (the map never leaves)
    zoom_ += (zoomTarget_ - zoom_) * (1 - std::exp(-dt_ * 12.f));
    const float hw = (kMapX1 - kMapX0) * .5f / zoomTarget_, hh = (kMapY1 - kMapY0) * .5f / zoomTarget_;
    auto clampCam = [&] {
        camTarget_.x = std::clamp(camTarget_.x, Bd.x0 + 60, Bd.x1 - 60);
        camTarget_.y = std::clamp(camTarget_.y, Bd.y0 + 60, Bd.y1 - 60);
    };
    clampCam();
    const float k = camSnap_ ? 1 : 1 - std::exp(-dt_ * 9.f);
    cam_.x += (camTarget_.x - cam_.x) * k; cam_.y += (camTarget_.y - cam_.y) * k;
    if (camSnap_ && nodeFocus_ >= 0) {   // screenshots: frame the focused node like the keyboard would
        const ImVec2 p = MapPos(nodeFocus_);
        const float mw = hw - 260 / zoomTarget_, mh = hh - 120 / zoomTarget_;
        camTarget_.x = std::clamp(camTarget_.x, p.x - mw, p.x + mw);
        camTarget_.y = std::clamp(camTarget_.y, p.y - mh, p.y + mh);
        clampCam();
        cam_ = camTarget_;
    }
    camSnap_ = false;

    if (lentMap_) g.dl->PushClipRect(g.P(lentR_[0], lentR_[1]), g.P(lentR_[2], lentR_[3]), true);   //  DrawMapLent
    else g.dl->PushClipRect(g.P(kMapX0, kMapY0), g.P(kMapX1, kMapY1), true);
    const float z = zoom_, ea = a * Ease(heroT_ / .3f);   // a new hero's tree fades in after a switch
    const ImVec2 c = ToScreen(0, 0);
    const float gk = gGrow;   // the hero tree grows out of the middle after a switch
    auto at = [&](float phi, float r) { return ToScreen(r * std::sin(phi), -r * std::cos(phi)); };
    const int groups = kBranchCount;
    const ArmGeo* geo = kBranchGeo[hv];
    auto has = [&](int dd) { return geo[dd].mid > -50; };   // this hero has the branch
    auto groupTint = [&](int dd) { return ArmTint(dd); };
    auto groupUsed = [&](int dd) { return progress.BranchSpent(hv, dd) > 0; };
    treefx::gW = StarChart() && !lentMap_ ? std::clamp(std::sqrt(zoom_ / ZoomFit(hv)), 1.f, 1.5f) : 1.f;   //  星图
    {   // 星图: stars at the whole-tree zoom, frames and icons from one wheel step in (x 1.15); the one under the mouse at once
        const float zk = Ease(Clamp01((zoom_ / ZoomFit(hv) - 1.03f) / .12f)), ek = 1 - std::exp(-dt_ * 14.f);
        for (int id = from; id < to; ++id) {
            const float tgt = !StarChart() || lentMap_ ? 1.f : std::max(zk, id == nodeFocus_ || id == hover_ ? 1.f : 0.f);
            gDetail[id] = !StarChart() || lentMap_ ? 1.f : gDetail[id] + (tgt - gDetail[id]) * ek;
        }
    }
    if (StarFx() && !lentMap_) treefx::Sky(kMapX0, kMapY0, kMapX1, kMapY1, ImVec2(-cam_.x * zoom_, -cam_.y * zoom_), time_, ea);   //  星图
    // the disc: dark glass, a soft light down each branch in its colour; the rim with a mark per branch below
    const float inner = rim - 8;
    if (frameStyle == 8) {   // an ellipse round the nodes' box
        const ImVec2 bc = ToScreen((kStarBox[hv][0] + kStarBox[hv][2]) * .5f * gGrow, (kStarBox[hv][1] + kStarBox[hv][3]) * .5f * gGrow);
        const float bx = (kStarBox[hv][2] - kStarBox[hv][0]) * .5f * gGrow * z, by = (kStarBox[hv][3] - kStarBox[hv][1]) * .5f * gGrow * z;
        constexpr int kSteps = 14;
        for (int s = 0; s < kSteps; ++s) {
            const float f = 1.15f - .75f * s / kSteps;
            g.dl->AddEllipseFilled(g.P(bc.x, bc.y), ImVec2(bx * f * g.s, by * f * g.s), Tint(3, 3, 10, .03f * a), 0, 96);
        }
    } else if (frameStyle >= 6) {   // no edge, darker toward the middle
        constexpr int kSteps = 16;
        for (int s = 0; s < kSteps; ++s)
            g.dl->AddCircleFilled(g.P(c.x, c.y), rim * (1.12f - .7f * s / kSteps) * z * g.s, Tint(3, 3, 10, .032f * a), 96);
    } else g.dl->AddCircleFilled(g.P(c.x, c.y), (rim + 6) * z * g.s, Tint(3, 3, 10, .46f * a), 96);
    if (frameStyle < 6) ImgRotated("MENU_In_Motif_07", c.x, c.y, 2.3f * inner * z, time_ * .015f, Tint(150, 130, 230, .1f * a));
    for (int m = 0; m < 3; ++m) {   // slow wisps of mist drifting across the disc
        const float ph = time_ * (.018f + .007f * m) + m * 2.1f, R = rim * z;
        const float mx = c.x + std::sin(ph) * R * .55f, my = c.y + (m - 1) * R * .5f + std::cos(ph * 1.3f) * R * .12f;
        Img("ETERNAL_TITLE_VEIL", mx - R * .7f, my - R * .2f, R * 1.4f, R * .42f, Tint(176, 156, 255, (.2f + .06f * m) * a));
    }
    for (int dd = 0; dd < groups && frameStyle < 6; ++dd) {   // not in the 雾 style (read as odd light wedges)
        if (!has(dd)) continue;
        const bool used = groupUsed(dd);
        const Rgb t = groupTint(dd);
        constexpr int bands = 10, slices = 8;
        for (int b = 0; b < bands; ++b) {   // brightest near the middle and down the arm's middle
            const float r0 = kHub + 14 + (inner - kHub - 14) * b / bands, r1 = kHub + 14 + (inner - kHub - 14) * (b + 1) / bands;
            const float fall = 1 - float(b) / bands;
            for (int q = 0; q < slices; ++q) {
                const float u = (q + .5f) / slices * 2 - 1, t0 = geo[dd].p0 + (geo[dd].p1 - geo[dd].p0) * q / slices;
                Sector(at, t0, t0 + (geo[dd].p1 - geo[dd].p0) / slices, r0, r1, Col(t, (used ? .075f : .04f) * fall * fall * (1 - .8f * u * u) * ea), 2);
            }
        }
    }
    auto ring = [&](float r, ImU32 col, float w) {
        constexpr int N = 160;
        ImVec2 pts[N];
        for (int q = 0; q < N; ++q) { const ImVec2 v = at(q * 2 * kPi / N, r); pts[q] = g.P(v.x, v.y); }
        g.dl->AddPolyline(pts, N, col, ImDrawFlags_Closed, w * g.s);
    };
    (void)ring;
    float bandMid = 9 / std::max(z, .4f) * .5f, bandOut = 9 / std::max(z, .4f);   // the band's middle / outer edge past the rim
    // the rim. Pale metal lit from the upper left (brighter there, a faint back light lower right), a fine scale
    // between two hairlines, cut open at each branch for a small diamond of its colour (filled once the branch holds points)
    {
        constexpr Rgb kMetal{206, 200, 186};
        constexpr float kLight = -.75f;   // the light's direction (map angle, 0 = up, clockwise)
        auto sheen = [&](float th) {
            const float f = std::cos(th - kLight), lit = f > 0 ? f * f : 0, back = f < 0 ? f * f * f * f : 0;
            return .42f + .58f * lit + .22f * back;
        };
        const float mk = 7.f + 3.f * z;   // the diamond's half size on screen
        auto gapAt = [&](float th, float r) {   // inside a branch mark's opening
            for (int dd = 0; dd < groups; ++dd) {
                if (!has(dd)) continue;
                float d = std::fmod(std::abs(th - geo[dd].mid), 2 * kPi);
                if (d > kPi) d = 2 * kPi - d;
                if (d * r * z < mk + 6) return true;
            }
            return false;
        };
        auto arcLine = [&](float r, float al, float w) {   // a circle drawn in short runs, each lit for its angle
            constexpr int N = 240;
            for (int q = 0; q < N; ++q) {
                const float t0 = q * 2 * kPi / N, t1 = (q + 1) * 2 * kPi / N, tm = (t0 + t1) * .5f;
                if (gapAt(tm, r)) continue;
                const ImVec2 p0 = at(t0, r), p1 = at(t1, r);
                Line(p0.x, p0.y, p1.x, p1.y, Col(kMetal, al * sheen(tm) * a), w);
            }
        };
        const char* smoke = frameStyle == 7 ? "YY_SMOKE_B" : "YY_SMOKE_A";
        if (frameStyle == 8) {   // 星脉: stars twinkling round the tree (the drawn orbits went)
            g.dl->PushClipRect(g.P(0, 160), g.P(1920, 998), false);
            for (int q = 0; q < (lentMap_ || StarFx() ? 0 : 54); ++q) {   // stars: fixed spots from a hash, each twinkling on its own beat (not in 查看)
                const unsigned hsh = (q + 1) * 2654435761u;
                const float u = ((hsh >> 4) & 1023) / 1023.f, v = ((hsh >> 14) & 1023) / 1023.f, w = ((hsh >> 24) & 255) / 255.f;
                const float rr = rim * (.35f + 1.05f * std::sqrt(u)), th = v * 2 * kPi;
                const float x = c.x + std::cos(th) * rr * 1.6f * z, y = c.y + std::sin(th) * rr * .95f * z;
                const float tw = .5f + .5f * std::sin(time_ * (.6f + w) + w * 20);
                g.dl->AddCircleFilled(g.P(x, y), (.7f + .9f * w) * g.s, Tint(220, 216, 245, (.12f + .3f * tw * w) * a), 6);
            }
            g.dl->PopClipRect();
            bandMid = 0; bandOut = 8;
        } else if (frameStyle >= 6 && g.sp->Get(smoke)) {   // a ring of smoke in two layers turning slowly against each other
            // A is thick: squashed into a wide ellipse so it stays under the header. Not cut by the map's view (its soft
            // edge would show as a line), fading as the view zooms in
            const float half = rim * 1.02f / (frameStyle == 7 ? kSmokeBIn : kSmokeAIn), sq = frameStyle == 7 ? 1.f : .8f;
            const float zf = std::clamp(1.9f - .9f * zoom_ / ZoomFit(hv), .08f, 1.f);
            g.dl->PushClipRect(g.P(0, 160), g.P(1920, 998), false);   // between the header's and the hints' hairlines
            ImgSpinEllipse(smoke, c.x, c.y, half * z, half * sq * z, time_ * .018f, Tint(255, 255, 255, .5f * zf * a));
            ImgSpinEllipse(smoke, c.x, c.y, half * 1.05f * z, half * 1.05f * sq * z, 2.4f - time_ * .011f, Tint(255, 255, 255, .2f * zf * a));
            g.dl->PopClipRect();
            bandMid = 0; bandOut = rim * .05f;
        } else if (frameStyle >= 6) {   // broken arcs at a few radii, each fading in and out along its length, drifting slowly
            struct Arc { float r, a0, span, al, spd; };
            static constexpr Arc kArcs[] = {{1.f, -.7f, 2.2f, .38f, .010f}, {1.f, 2.3f, 1.6f, .3f, .010f},
                                            {1.042f, .8f, 1.3f, .2f, -.006f}, {1.042f, 3.8f, 1.8f, .18f, -.006f},
                                            {.958f, 1.7f, 1.f, .15f, .013f}, {.958f, 4.7f, 1.2f, .13f, .013f},
                                            {1.085f, 5.3f, .9f, .11f, .004f}, {1.085f, 2.4f, .7f, .09f, .004f},
                                            {.64f, 3.3f, 1.5f, .07f, -.009f}, {.64f, .2f, .9f, .05f, -.009f}};
            constexpr Rgb kMist{218, 214, 240};
            for (const Arc& A : kArcs) {
                const float R = rim * A.r, t0 = A.a0 + time_ * A.spd;
                const int n = std::clamp(int(A.span * R * z / 6), 8, 160);
                for (int q = 0; q < n; ++q) {
                    const float u0 = float(q) / n, u1 = float(q + 1) / n, f = std::pow(std::sin(kPi * (u0 + u1) * .5f), 1.6f);
                    const ImVec2 p0 = at(t0 + A.span * u0, R), p1 = at(t0 + A.span * u1, R);
                    Line(p0.x, p0.y, p1.x, p1.y, Col(kMist, A.al * .06f * f * a), 14);   // the haze around it
                    Line(p0.x, p0.y, p1.x, p1.y, Col(kMist, A.al * .14f * f * a), 5);
                    Line(p0.x, p0.y, p1.x, p1.y, Col(kMist, A.al * .85f * f * a), 1.1f);
                }
            }
            bandMid = 0; bandOut = rim * .05f;
        }
        const RingArt* art = frameStyle >= 2 && frameStyle <= 5 && g.sp->Get(kRingArt[frameStyle - 2].name) ? &kRingArt[frameStyle - 2] : nullptr;
        if (art) {
            const float half = rim / art->in;   // its inner edge on the rim
            bandMid = half * (art->in + art->out) * .5f - rim;
            bandOut = half * art->out - rim;
            ImgRotated(art->name, c.x, c.y, 2 * half * z, 0, Col(kMetal, art->al * a));
        } else if (frameStyle < 6) {   // a dark band between two lit lines, a scale across it, a small diamond each 30°
            const float bw = 9 / std::max(z, .4f);   // the band: ~9 px on screen
            Sector(at, 0, 2 * kPi, rim, rim + bw, Tint(2, 2, 8, .8f * a), 120);
            arcLine(rim, .8f, 1.6f);
            arcLine(rim + bw, .5f, 1.1f);
            arcLine(rim - 6 / std::max(z, .4f), .14f, 1.f);
            constexpr int kTicks = 180;
            for (int t = 0; t < kTicks; ++t) {   // a long tick each 10°, short ones between
                const float th = t * 2 * kPi / kTicks;
                if (gapAt(th, rim) || t % 15 == 0) continue;
                const bool major = t % 5 == 0;
                const ImVec2 p0 = at(th, rim), p1 = at(th, rim + bw * (major ? 1.f : .42f));
                Line(p0.x, p0.y, p1.x, p1.y, Col(kMetal, (major ? .5f : .26f) * sheen(th) * a), 1);
            }
            for (int t = 0; t < 12; ++t) {
                const float th = t * kPi / 6;
                if (gapAt(th, rim)) continue;
                const ImVec2 p = at(th, rim + bw * .5f);
                Diamond(p.x, p.y, 3.2f, Col(kMetal, .85f * sheen(th) * a));
            }
        }
        auto dOut = [&](float x, float y, float r, ImU32 col, float w) {
            g.dl->AddQuad(g.P(x, y - r), g.P(x + r, y), g.P(x, y + r), g.P(x - r, y), col, w * g.s);
        };
        const float bwm = bandMid, pz = 1 / std::max(z, .4f);   // a screen px on the map
        for (int dd = 0; dd < groups && frameStyle >= 6; ++dd) {   // a small soft point where the branch meets the rim
            if (!has(dd)) continue;
            const ImVec2 q = at(geo[dd].mid, rim);
            const Rgb t = groupTint(dd);
            if (frameStyle == 8) continue;   // drawn before the title
            g.dl->AddCircleFilled(g.P(q.x, q.y), 7 * g.s, Col(t, .1f * ea), 20);
            g.dl->AddCircleFilled(g.P(q.x, q.y), 2.6f * g.s, Col(Mix(t, {255, 255, 255}, .4f), (groupUsed(dd) ? .95f : .55f) * ea), 12);
        }
        for (int dd = 0; dd < groups && frameStyle < 6; ++dd) {
            if (!has(dd)) continue;
            const float phi = geo[dd].mid;
            const ImVec2 q = at(phi, rim + bwm), o0 = at(phi, rim + bwm + (mk + 3) * pz), o1 = at(phi, rim + bwm + (mk + 14) * pz);
            const Rgb t = groupTint(dd);
            const bool used = groupUsed(dd);
            const ImU32 line = Col(Mix(t, kMetal, .45f), (used ? .9f : .6f) * ea);
            Diamond(q.x, q.y, mk, Tint(4, 4, 12, .95f * a));
            dOut(q.x, q.y, mk, line, 1.3f);
            if (used) Diamond(q.x, q.y, mk * .48f, Col(Mix(t, {255, 248, 236}, .35f), ea));
            else dOut(q.x, q.y, mk * .48f, Col(t, .45f * ea), 1.f);
            Line(o0.x, o0.y, o1.x, o1.y, Col(Mix(t, kMetal, .45f), .4f * ea), 1);
        }
    }
    // the middle: a slow ring around it (in a soft light)
    if (frameStyle >= 6) {
        ImgFit("YY_GLOW", c.x, c.y, kHub * 3.4f * z, Tint(170, 156, 250, (.11f + .02f * std::sin(time_ * 1.1f)) * ea));
        ImgFit("YY_GLOW", c.x, c.y, kHub * 2.f * z, Tint(214, 206, 255, .1f * ea));
    } else {
        ImgRotated("MENU_FE_LockOn_01", c.x, c.y, 2.5f * kHub * z, time_ * .12f, Tint(190, 176, 255, .45f * a));
        ImgFit("MENU_In_Motif_08", c.x, c.y, 2.6f * kHub * z, Tint(150, 160, 255, (.2f + .1f * std::sin(time_ * 1.2f)) * a));
    }
    // edges, cut at the sockets: bright once the child holds points, warm while it is open, a faint thread while locked
    auto vis = [&](int id) { return NodeSize(D(id), id) * z * NodeBoost() * (NodeState(id) == 0 && id != nodeFocus_ ? LockedScale(D(id), id) : 1.f); };
    float edgeW = 1;   // 星脉 edges thicker near the middle (kStarW)
    int strokeSeed = -1;   // which branch this is, for its twigs (-1: none)
    auto stroke = [&](const ImVec2* pts, int n, int state, float al, Rgb t) {
        ImVec2 q[96];
        n = std::min(n, 96);
        for (int k = 0; k < n; ++k) q[k] = g.P(pts[k].x, pts[k].y);
        auto draw = [&](ImU32 col, float w) { g.dl->AddPolyline(q, n, col, 0, w * g.s); };
        if (frameStyle == 8) {   // the branch's colour, a fine bright core once lit
            for (int k = 0; k < n && gLinePts < 8192; ++k) gLinePt[gLinePts++] = pts[k];
            if (StarChart()) {   // 星图: constellation lines - lit: a fine bright line in a faint light, now and then a light
                // running star to star; else one thin plain line (the previous drifting stars)
                if (state == 2) { treefx::LitLine(pts, n, t, al, edgeW); if (strokeSeed >= 0) treefx::Pass(pts, n, unsigned(strokeSeed), time_, t, al); }
                else if (state == 1) draw(Col(Mix(t, {188, 184, 212}, .45f), .38f * al), 1.f * treefx::gW);
                else draw(Col(Mix(t, {140, 138, 166}, .45f), .26f * al), .9f * treefx::gW);
                return;
            }
            const float w = edgeW;   // a fine core in a soft light (the light widens toward the middle)
            if (state == 2) {
                draw(Col(t, .06f * al), 10 * w); draw(Col(t, .16f * al), 3.6f * w); draw(Col(Mix(t, {255, 255, 255}, .45f), .95f * al), 1.2f + .3f * w);
                if (StarFx() && strokeSeed >= 0) treefx::Pass(pts, n, unsigned(strokeSeed), time_, t, al);   // now and then a light along it
            }
            // an edge into an unlit node a dim thread
            else if (state == 1) { draw(Col(t, .03f * al), 6 * w); draw(Col(Mix(t, {150, 148, 172}, .35f), .34f * al), 1.f + .2f * w); }
            else { draw(Col(t, .02f * al), 4 * w); draw(Col(Mix(t, {110, 108, 140}, .3f), .24f * al), 1.f); }
            return;
        }
        if (state == 2 && frameStyle >= 6) {   // a soft haze round a fine line
            draw(Col(Mix(t, {214, 206, 255}, .5f), .05f * al), 4.5f);
            draw(Col(Mix(t, {236, 232, 255}, .55f), .1f * al), 2.2f); draw(Col(Mix(t, {246, 244, 255}, .6f), .6f * al), 1.f);
        } else if (state == 2) { draw(Col(Mix(t, {176, 142, 255}, .5f), .22f * al), 7); draw(Col(Mix(t, {236, 226, 255}, .6f), .95f * al), 2); }
        else if (state == 1 && frameStyle >= 6) { draw(Tint(206, 202, 228, .3f * al), 1.f); }
        else if (state == 1) draw(Tint(196, 192, 216, .45f * al), 1.4f);
        else draw(Col(Mix(t, {130, 122, 176}, .7f), .26f * al), 1.1f);
    };
    // 星脉: an edge leaves its node outward (away from the middle) and bends into the child the same way; one
    // running round the ring stays nearly straight. Points on screen, trimmed at the sockets.
    float tan0 = 99, tan1 = 99;   // the next edge's end directions (99 = away from the middle)
    auto curve = [&](ImVec2 p0, float ri, ImVec2 p1, float rj, ImVec2* out) {
        if (StarChart() || StarLines()) {   //  星图: straight, cut at the frames along the line (points every ~10 px: the names keep off them)
            const float dx = p1.x - p0.x, dy = p1.y - p0.y, L = std::sqrt(dx * dx + dy * dy);
            if (L < 1) return 0;
            const float th = std::atan2(dx, -dy);
            auto cut = [&](float r) { return r >= 0 ? r : -r / (std::abs(std::sin(th)) + std::abs(std::cos(th))); };
            const float a0 = cut(ri), a1 = cut(rj);
            if (a0 + a1 + 2 >= L) return 0;
            const int n = std::clamp(int((L - a0 - a1) / 10) + 2, 2, 40);
            for (int k = 0; k < n; ++k) { const float f = (a0 + (L - a0 - a1) * k / (n - 1)) / L; out[k] = {p0.x + dx * f, p0.y + dy * f}; }
            return n;
        }
        const float dx = p1.x - p0.x, dy = p1.y - p0.y, L = std::sqrt(dx * dx + dy * dy);
        if (L <= (std::abs(ri) + std::abs(rj)) * .7f + 1) return 0;   // a diamond's frame is negative
        auto radial = [&](ImVec2 p) {
            const float rx = p.x - c.x, ry = p.y - c.y, l = std::sqrt(rx * rx + ry * ry);
            return l < 1 ? ImVec2(dx / L, dy / L) : ImVec2(rx / l, ry / l);
        };
        ImVec2 u0 = radial(p0), u1 = radial(p1);
        if (tan0 < 50) { u0 = ImVec2(std::sin(tan0), -std::cos(tan0)); u1 = ImVec2(std::sin(tan1), -std::cos(tan1)); }
        const float k = tan0 < 50 ? 1.f : (dx * (u0.x + u1.x) + dy * (u0.y + u1.y)) * .5f / L, s = Clamp01((k - .15f) / .5f), h = L * (tan0 < 50 ? .42f : .45f);
        const ImVec2 c0(p0.x + dx / 3 + (u0.x * h - dx / 3) * s, p0.y + dy / 3 + (u0.y * h - dy / 3) * s);
        const ImVec2 c1(p1.x - dx / 3 - (u1.x * h - dx / 3) * s, p1.y - dy / 3 - (u1.y * h - dy / 3) * s);
        constexpr int N = 40;
        auto bez = [&](float t) {
            const float m = 1 - t;
            return ImVec2(m * m * m * p0.x + 3 * m * m * t * c0.x + 3 * m * t * t * c1.x + t * t * t * p1.x,
                          m * m * m * p0.y + 3 * m * m * t * c0.y + 3 * m * t * t * c1.y + t * t * t * p1.y);
        };
        auto in = [](ImVec2 p, ImVec2 o, float r) {   // inside a ring (r > 0) or a diamond (r < 0)
            const float dx = p.x - o.x, dy = p.y - o.y;
            return r >= 0 ? dx * dx + dy * dy < r * r : std::abs(dx) + std::abs(dy) < -r;
        };
        auto cross = [&](float ta, float tb, ImVec2 o, float r) {   // where the curve crosses that frame, between ta and tb
            const bool ia = in(bez(ta), o, r);
            for (int k = 0; k < 10; ++k) { const float tm = (ta + tb) * .5f; if (in(bez(tm), o, r) == ia) ta = tm; else tb = tm; }
            return bez((ta + tb) * .5f);
        };
        int n = 0;
        float prevT = 0;
        bool prevOut = false;
        for (int q = 0; q <= N; ++q) {
            const float t = float(q) / N;
            const ImVec2 p = bez(t);
            const bool atA = in(p, p0, ri), atB = in(p, p1, rj), outside = !atA && !atB;
            if (outside && !prevOut && q > 0 && n == 0) out[n++] = cross(prevT, t, p0, ri);
            if (outside) out[n++] = p;
            else if (prevOut && atB) { out[n++] = cross(prevT, t, p1, rj); break; }
            prevT = t;
            prevOut = outside;
        }
        return n;
    };
    auto edge = [&](ImVec2 p0, float ri, ImVec2 p1, float rj, int state, float al, Rgb t) {
        if (frameStyle == 8) {
            ImVec2 pts[48];
            const int n = curve(p0, ri, p1, rj, pts);
            if (n >= 2) stroke(pts, n, state, al, t);
            return;
        }
        const float dx = p1.x - p0.x, dy = p1.y - p0.y, len = std::sqrt(dx * dx + dy * dy);
        if (len <= ri + rj) return;
        const ImVec2 pts[2] = {{p0.x + dx * ri / len, p0.y + dy * ri / len}, {p1.x - dx * rj / len, p1.y - dy * rj / len}};
        stroke(pts, 2, state, al, t);
    };
    auto screenOf0 = [&](int id) { const ImVec2 p = MapPos(id); return ToScreen(p.x, p.y); };
    auto frameR = [&](int id) {   // where an edge meets the node: its ring, or its diamond (negative), as DrawNode draws them
        const float s = vis(id) * .5f, full = RoundKind(D(id), id) ? s * .86f : -s * 1.06f;
        if (!StarChart() || gDetail[id] >= .999f) return full;
        const float gap = BigKind(D(id)) ? 9.f : 7.f;   // 星图: a star's lines stop just short of it (as it grows: about its frame)
        return gap + (std::abs(full) * (full < 0 ? .85f : 1.f) - gap) * gDetail[id];
    };
    auto frameAt = [](float r, float th) {   // from the centre to the frame along heading th (r < 0: a diamond)
        return r >= 0 ? r : -r / (std::abs(std::sin(th)) + std::abs(std::cos(th)));
    };
    auto cornerSnap = [](float r, float th) {   // a diamond takes a line at a corner (always, the nearest)
        return r >= 0 ? th : std::round(th / (kPi / 2)) * (kPi / 2);
    };
    auto addWay = [&](int id, float th) { if (gStarWays[id] < 12) gStarWay[id][gStarWays[id]++] = th; };
    auto glint = [&](ImVec2 e, int state, float al, Rgb t) {   // a small light where an edge touches a frame
        if (state <= 0 || StarChart()) return;   // 星图: none (a dot by every star)
        ImgFit("YY_GLOW", e.x, e.y, state == 2 ? 22.f : 14.f, Col(Mix(t, {255, 255, 255}, .4f), (state == 2 ? .5f : .1f) * al));   // open.22 ->.1
        g.dl->AddCircleFilled(g.P(e.x, e.y), (state == 2 ? 1.7f : 1.2f) * g.s, Col(Mix(t, {255, 255, 255}, .6f), (state == 2 ? .95f : .25f) * al), 8);
    };
    // a join's second line: an arc from p's frame into j's, coming in leaning outward along the arm (less when it
    // runs back against it), so it meets the first line as a V
    auto joinArc = [&](int p, int j, float& ta, float& tb, ImVec2* pts) {
        if (StarChart() || StarLines()) {   //  星图: straight, frame to frame
            const ImVec2 A = screenOf0(p), B = screenOf0(j);
            ta = tb = std::atan2(B.x - A.x, -(B.y - A.y));
            return curve(A, frameR(p), B, frameR(j), pts);
        }
        const ImVec2 A = screenOf0(p), B = screenOf0(j);
        const float ch = std::atan2(B.x - A.x, -(B.y - A.y)), d = std::remainder(kSlots[j].arm * kPi / 2 - ch, 2 * kPi);
        const float b = .5f * std::clamp(d, -1.f, 1.f) * std::clamp((kPi - std::abs(d)) / (kPi / 2), 0.f, 1.f);
        const float rp = frameR(p), rj = frameR(j);
        ta = cornerSnap(rp, ch - b); tb = cornerSnap(rj, ch + b);
        const float fa = frameAt(rp, ta), fb = frameAt(rj, tb);
        tan0 = ta; tan1 = tb;
        const int n = curve({A.x + std::sin(ta) * fa, A.y - std::cos(ta) * fa}, 0, {B.x - std::sin(tb) * fb, B.y + std::cos(tb) * fb}, 0, pts);
        tan0 = tan1 = 99;
        return n;
    };
    auto starEdge = [&](int p, int j, int state, float al, Rgb t) {   // from p's frame to j's, as wide as j's kStarW
        float ta, tb;
        ImVec2 pts[48];
        const int n = joinArc(p, j, ta, tb, pts);
        addWay(p, ta); addWay(j, tb + kPi);
        if (n < 2) return;
        edgeW = kStarW[j];
        strokeSeed = 3000 + p * 409 + j;
        stroke(pts, n, state, al, t);
        strokeSeed = -1;
        edgeW = 1;
        glint(pts[0], state, al, t);
        glint(pts[n - 1], state, al, t);
    };
    auto arc = [&](float r, float a0, float a1, int state, float al, Rgb t) {   // along a ring, map radius r
        const int n = std::clamp(int(std::abs(a1 - a0) * r * z / 7) + 2, 2, 96);
        ImVec2 pts[96];
        for (int k = 0; k < n; ++k) pts[k] = at(a0 + (a1 - a0) * k / (n - 1), r);
        stroke(pts, n, state, al, t);
    };
    auto screenOf = [&](int id) { const ImVec2 p = MapPos(id); return ToScreen(p.x, p.y); };
    auto trayOf = [&](int id) -> const Tray* {   // the tray id's children sit on, if any
        for (int k = 0; k < kTrays; ++k) if (kTray[k].parent == id) return &kTray[k];
        return nullptr;
    };
    // 星图: lit as shown (a node waiting for its turn shows its old state)
    auto litJ = [&](int j) { return gStOv && gShowSt[j] >= 0 ? gShowSt[j] >= 2 : V(j) != 0; };
    auto litP = [&](int p) { return gStOv && gShowSt[p] >= 0 ? gShowSt[p] >= 2 : V(p) || IsLit(p) || IsDefaultPick(p); };
    auto runOf = [&](int j, bool& head) {   // how far along the way into j the light is now: out from the parent (head: the spark) or back into it; -1 none
        head = false;
        if (!gStOv || litJ(j)) return -1.f;
        const float on = time_ - gOnAt[j], off = time_ - gOffAt[j];
        if (on >= 0 && on < gOnDur[j]) { head = true; return Ease(on / gOnDur[j]); }
        if (off >= 0 && off < gOffDur[j]) return 1 - Ease(off / gOffDur[j]);
        return -1.f;
    };
    auto runLight = [&](const ImVec2* pts, int n, float f, bool head, Rgb t, float al, float w) {   // lit from pts[0] to f of the way
        if (f <= .001f || n < 2) return;
        ImVec2 q[treefx::kRunPts];
        int m = 0;
        float L = 0;
        for (int k = 1; k < n; ++k) L += std::hypot(pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
        float want = f * L;
        q[m++] = pts[0];
        for (int k = 1; k < n && m < treefx::kRunPts; ++k) {
            const float l = std::hypot(pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
            if (want >= l) { q[m++] = pts[k]; want -= l; continue; }
            const float u = l > 0 ? want / l : 0;
            q[m++] = {pts[k - 1].x + (pts[k].x - pts[k - 1].x) * u, pts[k - 1].y + (pts[k].y - pts[k - 1].y) * u};
            break;
        }
        if (m < 2) return;
        treefx::LitLine(q, m, t, al, w);
        const ImVec2 e = q[m - 1];
        if (head) { ImgFit("YY_GLOW", e.x, e.y, 34, Col(t, .7f * al)); treefx::Star(e.x, e.y, 9, t, .8f * al); }
        else ImgFit("YY_GLOW", e.x, e.y, 18, Col(t, .4f * al));   // going out: the last of it
    };
    for (int j = from; j < to; ++j) gStarWays[j] = 0;
    gLinePts = 0;
    for (int j = from; j < to; ++j) {
        if (!Shown(j)) continue;
        const Slot& sl = kSlots[j];
        const float al = ea * (Blocked(j) ? .35f : 1.f) * DirDim(j);
        if (sl.par[0] < 0) {   // spokes from the middle to every attribute / branch root
            const ImVec2 sj = screenOf(j);
            const float dx = sj.x - c.x, dy = sj.y - c.y, len = std::max(std::sqrt(dx * dx + dy * dy), 1.f);
            const int sst = litP(j) ? 2 : 1;
            if (StarMap()) {   // ring to frame
                ImVec2 pts[48];
                const float fr = frameAt(frameR(j), std::atan2(dx, -dy));
                addWay(j, std::atan2(dx, -dy) + kPi);
                const int n = curve({c.x + dx / len * kHub * z, c.y + dy / len * kHub * z}, 0, {sj.x - dx / len * fr, sj.y - dy / len * fr}, 0, pts);
                if (n >= 2) {
                    bool head;
                    const float run = runOf(j, head);   // 星图: out of the middle / back into it
                    edgeW = 1.6f; strokeSeed = 1000 + j; stroke(pts, n, sst, al, NodeTint(j)); strokeSeed = -1;
                    runLight(pts, n, run, head, NodeTint(j), al, edgeW);
                    edgeW = 1; glint(pts[0], sst, al, NodeTint(j)); glint(pts[n - 1], sst, al, NodeTint(j));
                }
                continue;
            }
            edge({c.x + dx / len * (kHub + 6) * z, c.y + dy / len * (kHub + 6) * z}, 0, sj, vis(j) * .6f, sst, al, NodeTint(j));
            continue;
        }
        if (kSlots[sl.par[0]].bus > 0 || trayOf(sl.par[0])) continue;   // drawn with the bus / the tray below
        for (int p : sl.par) {
            if (p < 0) break;
            const int est = litJ(j) ? 2 : litP(p) ? 1 : 0;
            if (StarMap()) { if (p != sl.par[0]) starEdge(p, j, est, al, NodeTint(j)); }   // the rest are branches
            else edge(screenOf(p), vis(p) * .6f, screenOf(j), vis(j) * .6f, est, al, NodeTint(j));
        }
    }
    // 星脉 branches: each node's children hang off one stem that splits as it goes, Y by Y (the mock)
    // routed once per tree (the hero's page and
    // the nodes shown) in the map's own frame - the hero's start zoom, every node at full size - and kept. Each frame only maps
    // the route onto the screen and sets its ends on the frames as they are drawn now (a hovered node grows, the view pans and
    // zooms), so a line no longer jumps between shapes. A child straight on along a stem gets a straight line; the other
    // children branch off that line.
    struct StarSeg { ImVec2 a, b; float t0, t1, w; int p, na, nb; std::bitset<kSlotTotal> cov; };   // a, b in the route's frame; na / nb: the node an end sits on (-1: a split)
    static StarSeg segs[2 * kSlotTotal];
    static int nSeg = 0;
    static std::uint64_t segKey = ~0ull;
    static float segWay[kSlotTotal][12];
    static int segWays[kSlotTotal];
    const float zr = ZoomStart(heroView_), nbr = 1.22f;   // the route's frame: map units at the start zoom, nodes as NodeBoost draws them there
    auto R2S = [&](ImVec2 r) { return ToScreen(r.x / zr * gk, r.y / zr * gk); };
    auto onFrame = [&](int id, float th, float sg) {   // a point on id's frame as drawn now (sg -1: the side facing th's way in)
        const ImVec2 o = screenOf0(id);
        const float f = frameAt(frameR(id), th) * sg;
        return ImVec2(o.x + std::sin(th) * f, o.y - std::cos(th) * f);
    };
    auto segEnds = [&](const StarSeg& s, ImVec2& A, ImVec2& B) {
        if (StarChart() || StarLines()) {   //  星图: straight; a node's end on its frame along the line
            const ImVec2 a = s.na >= 0 ? screenOf0(s.na) : R2S(s.a), b = s.nb >= 0 ? screenOf0(s.nb) : R2S(s.b);
            const float th = std::atan2(b.x - a.x, -(b.y - a.y));
            A = s.na >= 0 ? onFrame(s.na, th, 1) : a;
            B = s.nb >= 0 ? onFrame(s.nb, th, -1) : b;
            return;
        }
        A = s.na >= 0 ? onFrame(s.na, s.t0, 1) : R2S(s.a);
        B = s.nb >= 0 ? onFrame(s.nb, s.t1, -1) : R2S(s.b);
    };
    if (StarMap()) {
        std::uint64_t key = 1469598103934665603ull;
        auto mix = [&](std::uint64_t v) { key = (key ^ v) * 1099511628211ull; };
        mix(std::uint64_t(from)); mix(std::uint64_t(to)); mix(std::uint64_t(zr * 4096));
        for (int j = from; j < to; ++j) mix(Shown(j) ? std::uint64_t(j) + 1 : 0);
        if (key != segKey) {
            segKey = key;
            nSeg = 0;
            for (int j = from; j < to; ++j) segWays[j] = 0;
            auto way = [&](int id, float th) { if (segWays[id] < 12) segWay[id][segWays[id]++] = th; };
            auto pos = [&](int id) { const ImVec2 b = BasePos(id); return ImVec2(b.x * zr, b.y * zr); };
            auto fr = [&](int id) { const float s = NodeSize(D(id), id) * zr * nbr * .5f; return RoundKind(D(id), id) ? s * .86f : -s * 1.06f; };
            auto ang = [](ImVec2 a, ImVec2 b) { return std::atan2(b.x - a.x, -(b.y - a.y)); };
            auto wrapA = [](float x) { return std::remainder(x, 2 * kPi); };
            auto unitA = [](float x) { return ImVec2(std::sin(x), -std::cos(x)); };
            float head[kSlotTotal] = {};   // the way the line runs on through each node
            bool known[kSlotTotal] = {}, built[kSlotTotal] = {}, trunk[kSlotTotal] = {};
            for (int i = from; i < to; ++i) if (kSlots[i].par[0] < 0 && Shown(i)) { head[i] = ang(ImVec2(0, 0), pos(i)); known[i] = trunk[i] = true; }
            if (StarLines()) for (int j = from; j < to && nSeg < 2 * kSlotTotal; ++j) {   //  parent to child, one each
                const int p = kSlots[j].par[0];
                if (!Shown(j) || p < 0 || !Shown(p)) continue;
                StarSeg& s = segs[nSeg++];
                s.a = pos(p); s.b = pos(j);
                s.t0 = s.t1 = ang(s.a, s.b);
                s.p = p; s.na = p; s.nb = j;
                s.w = kStarW[j];
                s.cov.reset(); s.cov.set(j);
                way(p, s.t0); way(j, s.t1 + kPi);
            }
            for (int pass = 0; pass < 16 && !StarLines(); ++pass) {
                bool any = false;
                for (int p = from; p < to; ++p) {
                    if (!known[p] || built[p]) continue;
                    built[p] = any = true;
                    int K[32], n = 0;
                    for (int j = from; j < to && n < 32; ++j) if (Shown(j) && kSlots[j].par[0] == p) K[n++] = j;
                    if (!n) continue;
                    const ImVec2 P = pos(p);
                    ImVec2 cen{0, 0};
                    for (int k = 0; k < n; ++k) { const ImVec2 q = pos(K[k]); cen.x += q.x / n; cen.y += q.y / n; }
                    auto offIn = [&](float th) {   // a diamond's children leave off a corner other than the one its line came in at
                        const float r = fr(p);
                        if (r >= 0 || kSlots[p].par[0] < 0) return cornerSnap(r, th);
                        const float c = cornerSnap(r, th), in = cornerSnap(r, head[p] + kPi);
                        if (std::abs(wrapA(c - in)) > .1f) return c;
                        const float c1 = c + kPi / 2, c2 = c - kPi / 2;
                        return std::abs(wrapA(c1 - th)) < std::abs(wrapA(c2 - th)) ? c1 : c2;
                    };
                    const float cd = ang(P, cen);   // past the trunk the stem goes toward the children, a little of the way in kept
                    const float d0 = offIn(trunk[p] ? head[p] : cd + .5f * std::clamp(wrapA(head[p] - cd), -.5f, .5f));   // the trunk's stem straight on
                    if (trunk[p] && n == 1) trunk[K[0]] = true;
                    std::sort(K, K + n, [&](int x, int y) { return wrapA(ang(P, pos(x)) - d0) < wrapA(ang(P, pos(y)) - d0); });
                    const float depthW = kSlots[p].par[0] < 0 ? 1.15f : 1.f;
                    bool sweep = false;   // the segment hangs off a trunk's axis split
                    // an arc leaving a along dA (straight = a straight line when it keeps off the other nodes)
                    auto addSeg = [&](ImVec2 a, float ra, float dA, ImVec2 b, float rb, int lo, int hi, bool straight) {
                        const float ch = ang(a, b), dev0 = std::clamp(wrapA(ch - dA), -1.1f, 1.1f) * (ra == 0 && !sweep ? .6f : 1.f);   // a Y off a split (the trunk's sweep)
                        StarSeg& s = segs[nSeg++];
                        const int self = hi - lo == 1 ? K[lo] : -1;
                        auto room = [&]() {   // how far the arc keeps off every other node's frame (as a distance, capped)
                            ImVec2 q[48];
                            tan0 = s.t0; tan1 = s.t1;
                            const int nq = curve(s.a, 0, s.b, 0, q);
                            tan0 = tan1 = 99;
                            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, m = 40 * zr;
                            for (int k = 0; k < nq; ++k) { x0 = std::min(x0, q[k].x); x1 = std::max(x1, q[k].x); y0 = std::min(y0, q[k].y); y1 = std::max(y1, q[k].y); }
                            for (int i = from; i < to; ++i) {
                                if (i == p || i == self || !Shown(i)) continue;
                                const ImVec2 o = pos(i);
                                const float rr = std::abs(fr(i)), e = rr + m;
                                if (o.x < x0 - e || o.x > x1 + e || o.y < y0 - e || o.y > y1 + e) continue;
                                for (int k = 0; k < nq; ++k) {
                                    const float d2 = (q[k].x - o.x) * (q[k].x - o.x) + (q[k].y - o.y) * (q[k].y - o.y);
                                    if (d2 < (rr + m) * (rr + m)) m = std::sqrt(d2) - rr;
                                }
                            }
                            return m;
                        };
                        auto place = [&](float dev) {
                            s.t0 = ra != 0 ? cornerSnap(ra, ch - dev) : ch - dev;   // off a node it leaves along its stem as given
                            if (ra != 0 && std::abs(wrapA(dA - (ch - dev))) < .01f) s.t0 = dA;
                            const float te = ch + (sweep ? 1.f : .4f) * dev;   // the bend near the start, in close to straight
                            s.t1 = rb < 0 ? cornerSnap(rb, ch + .4f * dev) : te;   // a diamond's corner by where it mostly heads
                            const float fa = frameAt(ra, s.t0), fb = frameAt(rb, s.t1);
                            s.a = {a.x + std::sin(s.t0) * fa, a.y - std::cos(s.t0) * fa};
                            s.b = {b.x - std::sin(s.t1) * fb, b.y + std::cos(s.t1) * fb};
                        };
                        bool done = false;
                        if (straight || std::abs(wrapA(ch - dA)) < .14f) { place(0); done = straight || room() >= 2 * zr; }   // nearly straight on = straight
                        if (!done) {
                            // straighter when the bend would run over a neighbour (else bowed a little either way)
                            const float tries[5] = {dev0, dev0 * .5f, dev0 * .2f, std::clamp(dev0 + .4f, -1.1f, 1.1f), std::clamp(dev0 - .4f, -1.1f, 1.1f)};
                            float bestRoom = -1e9f, bestDev = dev0;
                            bool clear = false;
                            for (const float dv : tries) {
                                place(dv);
                                const float m = room();
                                if (m >= 5 * zr) { clear = true; break; }
                                if (m > bestRoom + 2 * zr) { bestRoom = m; bestDev = dv; }
                            }
                            if (!clear) place(bestDev);
                        }
                        s.p = p;
                        s.na = ra != 0 ? p : -1;
                        s.nb = rb != 0 && hi - lo == 1 ? K[lo] : -1;
                        if (s.na >= 0) way(p, s.t0);
                        if (s.nb >= 0) way(s.nb, s.t1 + kPi);
                        s.w = (.85f + .28f * std::sqrt(float(hi - lo))) * depthW;
                        s.cov.reset();
                        for (int k = lo; k < hi; ++k) s.cov.set(K[k]);
                        return s.t1;
                    };
                    struct Job { int lo, hi; ImVec2 s; float d, r; bool ax; };
                    Job st[64];
                    int ns = 0;
                    float spread = 0;   // how far its children lie off the axis (a trunk's)
                    for (int k = 0; k < n; ++k) spread = std::max(spread, std::abs(wrapA(ang(P, pos(K[k])) - head[p])));
                    if (fr(p) < 0 && (!trunk[p] || spread > 1.05f)) {   // a diamond: a stem off each corner its children lie nearest (not its way in)
                        const float in = cornerSnap(-1, head[p] + kPi);
                        auto cornerOf = [&](int j) {
                            const float th = ang(P, pos(j)), c = cornerSnap(-1, th);
                            if (kSlots[p].par[0] < 0 || std::abs(wrapA(c - in)) > .1f) return c;
                            const float c1 = c + kPi / 2, c2 = c - kPi / 2;
                            return std::abs(wrapA(c1 - th)) < std::abs(wrapA(c2 - th)) ? c1 : c2;
                        };
                        for (int lo = 0; lo < n;) {
                            const float cc = cornerOf(K[lo]);
                            int hi = lo + 1;
                            while (hi < n && std::abs(wrapA(cornerOf(K[hi]) - cc)) < .1f) ++hi;
                            st[ns++] = {lo, hi, P, cc, fr(p), trunk[p] && std::abs(wrapA(cc - head[p])) < .1f};
                            lo = hi;
                        }
                    } else st[ns++] = {0, n, P, d0, fr(p), false};
                    while (ns && nSeg < 2 * kSlotTotal - 4) {
                        const Job jb = st[--ns];
                        const int m = jb.hi - jb.lo;
                        if (m == 1) {   // the twig into the child
                            const int j = K[jb.lo];
                            sweep = jb.ax;
                            head[j] = addSeg(jb.s, jb.r, jb.d, pos(j), fr(j), jb.lo, jb.hi, false);
                            known[j] = true;
                            continue;
                        }
                        {   // a child straight on along the stem: a straight line to it, the others off that line
                            int on = -1;
                            float best = .14f;
                            for (int k = jb.lo; k < jb.hi; ++k) {
                                const float dv = std::abs(wrapA(ang(jb.s, pos(K[k])) - jb.d));
                                if (dv < best) { best = dv; on = k; }
                            }
                            if (on >= 0) {
                                const int j = K[on];
                                const ImVec2 Q = pos(j);
                                const float ch = ang(jb.s, Q), len = std::hypot(Q.x - jb.s.x, Q.y - jb.s.y);
                                const float L0 = std::abs(jb.r) * 1.2f + 10 * zr, Lmax = std::max(len - std::abs(fr(j)) - 12 * zr, L0);
                                struct Side { int lo, hi; float L; } sd[2];
                                int nsd = 0;
                                auto sideL = [&](int lo, int hi) {   // as far out as the side's nearest child leaves room (as a split below)
                                    float dmin = 1e9f;
                                    for (int k = lo; k < hi; ++k) { const ImVec2 q = pos(K[k]); dmin = std::min(dmin, std::hypot(q.x - jb.s.x, q.y - jb.s.y)); }
                                    float L = std::max(dmin * .42f, L0);
                                    for (int it = 0; it < 8 && L > L0; ++it) {
                                        float mm = 1e9f;
                                        for (int k = lo; k < hi; ++k) {
                                            const ImVec2 q = pos(K[k]);
                                            mm = std::min(mm, std::hypot(q.x - jb.s.x - unitA(ch).x * L, q.y - jb.s.y - unitA(ch).y * L) - std::abs(fr(K[k])));
                                        }
                                        if (mm >= 24 * zr) break;
                                        L = std::max(L0, L * .8f);
                                    }
                                    return std::min(L, Lmax);
                                };
                                if (on > jb.lo) sd[nsd++] = {jb.lo, on, sideL(jb.lo, on)};
                                if (on + 1 < jb.hi) sd[nsd++] = {on + 1, jb.hi, sideL(on + 1, jb.hi)};
                                if (nsd == 2 && sd[1].L < sd[0].L) std::swap(sd[0], sd[1]);
                                ImVec2 a = jb.s;
                                float ra = jb.r, dA = jb.d;
                                int lo = jb.lo, hi = jb.hi;   // what lies beyond: as bright as the brightest of it
                                sweep = false;
                                for (int q = 0; q < nsd; ++q) {
                                    const ImVec2 J(jb.s.x + unitA(ch).x * sd[q].L, jb.s.y + unitA(ch).y * sd[q].L);
                                    if (std::hypot(J.x - a.x, J.y - a.y) > 1) addSeg(a, ra, dA, J, 0, lo, hi, true);   // L > the frame, so off it
                                    if (ns < 64) st[ns++] = {sd[q].lo, sd[q].hi, J, ch, 0, false};
                                    if (sd[q].lo == lo) lo = sd[q].hi; else hi = sd[q].lo;
                                    a = J; ra = 0; dA = ch;
                                }
                                head[j] = addSeg(a, ra, dA, Q, fr(j), on, on + 1, true);
                                known[j] = true;
                                trunk[j] = trunk[j] || trunk[p];
                                continue;
                            }
                        }
                        if (jb.r != 0) {   // children parting wide get a stem each, off the frame (the trunk when a side lies flat)
                            int cut = -1;
                            float wide = 1.05f;
                            for (int i = jb.lo + 1; i < jb.hi; ++i) {
                                const float gap = std::abs(wrapA(ang(jb.s, pos(K[i])) - ang(jb.s, pos(K[i - 1]))));
                                if (gap > wide) { wide = gap; cut = i; }
                            }
                            if (cut > 0) {
                                const float ax = kSlots[p].arm * kPi / 2, lean = trunk[p] ? 0.f : .3f;
                                auto sideDir = [&](int lo, int hi) {
                                    ImVec2 g{0, 0};
                                    for (int k = lo; k < hi; ++k) { const ImVec2 q = pos(K[k]); g.x += q.x / (hi - lo); g.y += q.y / (hi - lo); }
                                    return ang(jb.s, g);
                                };
                                const float g0 = sideDir(jb.lo, cut), g1 = sideDir(cut, jb.hi);
                                if (!trunk[p] || std::max(std::abs(wrapA(g0 - head[p])), std::abs(wrapA(g1 - head[p]))) > 1.13f) {
                                    st[ns++] = {jb.lo, cut, jb.s, offIn(g0 + lean * std::clamp(wrapA(ax - g0), -1.f, 1.f)), jb.r, false};
                                    st[ns++] = {cut, jb.hi, jb.s, offIn(g1 + lean * std::clamp(wrapA(ax - g1), -1.f, 1.f)), jb.r, false};
                                    continue;
                                }
                            }
                        }
                        ImVec2 cg{0, 0};
                        float dmin = 1e9f;
                        for (int k = jb.lo; k < jb.hi; ++k) {
                            const ImVec2 q = pos(K[k]);
                            cg.x += q.x / m; cg.y += q.y / m;
                            dmin = std::min(dmin, std::hypot(q.x - jb.s.x, q.y - jb.s.y));
                        }
                        const float dj = trunk[p] && jb.r != 0 ? jb.d : jb.d + .5f * wrapA(ang(jb.s, cg) - jb.d);   // a trunk splits on its axis
                        const float L0 = std::abs(jb.r) * 1.2f + 10 * zr;
                        float L = std::max(dmin * (jb.r != 0 ? .42f : .4f), L0);
                        auto room = [&](float l) {   // between the split and the nearest child's frame
                            float mm = 1e9f;
                            for (int k = jb.lo; k < jb.hi; ++k) {
                                const ImVec2 q = pos(K[k]);
                                mm = std::min(mm, std::hypot(q.x - jb.s.x - unitA(dj).x * l, q.y - jb.s.y - unitA(dj).y * l) - std::abs(fr(K[k])));
                            }
                            return mm;
                        };
                        for (int it = 0; it < 8 && L > L0 && room(L) < 24 * zr; ++it) L = std::max(L0, L * .8f);
                        const ImVec2 J(jb.s.x + unitA(dj).x * L, jb.s.y + unitA(dj).y * L);
                        sweep = jb.ax;
                        const float tJ = addSeg(jb.s, jb.r, jb.d, J, 0, jb.lo, jb.hi, false);
                        const bool axk = jb.ax || (trunk[p] && jb.r != 0 && jb.hi - jb.lo == n);
                        // split where the children part most, near the middle
                        int cut = jb.lo + m / 2;
                        float bestScore = -1e9f;
                        for (int i = jb.lo + 1; i < jb.hi; ++i) {
                            const float gap = wrapA(ang(J, pos(K[i])) - ang(J, pos(K[i - 1])));
                            const float score = std::abs(gap) - .35f * std::abs((i - jb.lo) - m * .5f) / m;
                            if (score > bestScore) { bestScore = score; cut = i; }
                        }
                        st[ns++] = {jb.lo, cut, J, tJ, 0, axk};
                        st[ns++] = {cut, jb.hi, J, tJ, 0, axk};
                    }
                }
                if (!any) break;
            }
        }
        for (int j = from; j < to; ++j) for (int k = 0; k < segWays[j]; ++k) addWay(j, segWay[j][k]);
        // this frame: the route on the screen, its ends on the frames as drawn now
        // 星图: the light running into each node lighting or going out now, over the pieces from its parent to it
        // that are not lit for another child
        int runIds[kSlotTotal], nRun = 0;
        float runF[kSlotTotal];
        bool runHead[kSlotTotal];
        for (int j = from; j < to; ++j) {
            bool hd;
            const float f = runOf(j, hd);
            if (f >= 0 && kSlots[j].par[0] >= 0 && Shown(j)) { runIds[nRun] = j; runF[nRun] = f; runHead[nRun++] = hd; }
        }
        struct Piece { ImVec2 a, b; float al, w; int who, seg; };   // seg - its curve again for the run
        Piece runPc[128];
        int nPiece = 0;
        // drawn dim first, the lit ones over them
        for (int pass = 0; pass < 3; ++pass)
            for (int k = 0; k < nSeg; ++k) {
                const StarSeg& s = segs[k];
                const bool pl = litP(s.p);
                int state = 0;
                float al = 0;
                Rgb tint = NodeTint(s.p);
                for (int j = from; j < to; ++j) {
                    if (!s.cov.test(j)) continue;
                    state = std::max(state, litJ(j) ? 2 : pl ? 1 : 0);
                    al = std::max(al, ea * (Blocked(j) ? .35f : 1.f) * DirDim(j));
                    tint = NodeTint(j);
                }
                if (al <= .004f || state != pass) continue;
                ImVec2 A, B;
                segEnds(s, A, B);
                for (int q = 0; q < nRun && state < 2 && nPiece < 128; ++q)
                    if (kSlots[runIds[q]].par[0] == s.p && s.cov.test(runIds[q])) runPc[nPiece++] = {A, B, al, s.w, q, k};
                tan0 = s.t0; tan1 = s.t1;
                ImVec2 pts[48];
                const int n = curve(A, 0, B, 0, pts);
                tan0 = tan1 = 99;
                if (n < 2) continue;
                edgeW = s.w;
                strokeSeed = 200000 + k;
                stroke(pts, n, state, al, tint);
                strokeSeed = -1;
                edgeW = 1;
                if (s.na >= 0) glint(pts[0], state, al, tint);
                if (s.nb >= 0) glint(pts[n - 1], state, al, tint);
                if (StarChart() && s.nb < 0) {   // 星图: a faint star where the line splits (every joint of a line is a star)
                    const ImVec2 v = pts[n - 1];
                    if (state == 2) ImgFit("YY_GLOW", v.x, v.y, 14, Col(tint, .3f * al));
                    g.dl->AddCircleFilled(g.P(v.x, v.y), (state == 2 ? 1.9f : 1.5f) * g.s, Col(Mix(tint, {206, 204, 226}, .5f), (state == 2 ? .9f : state == 1 ? .55f : .4f) * al), 8);
                }
            }
        for (int q = 0; q < nRun; ++q) {   // along its pieces out of the parent (the nearest it first)
            Piece mine[16];
            int m = 0;
            for (int i = 0; i < nPiece && m < 16; ++i) if (runPc[i].who == q) mine[m++] = runPc[i];
            if (!m) continue;
            const ImVec2 P0 = screenOf0(kSlots[runIds[q]].par[0]);
            std::sort(mine, mine + m, [&](const Piece& x, const Piece& y) { return std::hypot(x.a.x - P0.x, x.a.y - P0.y) < std::hypot(y.a.x - P0.x, y.a.y - P0.y); });
            ImVec2 path[treefx::kRunPts];
            int np = 0;
            if (StarChart()) {
                path[np++] = mine[0].a;
                for (int i = 0; i < m; ++i) path[np++] = mine[i].b;
            } else for (int i = 0; i < m; ++i) {   // 星脉's curves, piece by piece
                const StarSeg& s = segs[mine[i].seg];
                tan0 = s.t0; tan1 = s.t1;
                ImVec2 pts[48];
                const int n = curve(mine[i].a, 0, mine[i].b, 0, pts);
                tan0 = tan1 = 99;
                for (int k = np ? 1 : 0; k < n && np < treefx::kRunPts; ++k) path[np++] = pts[k];
            }
            runLight(path, np, runF[q], runHead[q], NodeTint(runIds[q]), mine[0].al, mine[0].w);
        }
    }
    // a root's bus: its stem down to the ring, round the ring to each child's angle, then straight out to the child;
    // a stretch of ring is as bright as the brightest child beyond it
    for (int r = from; r < to; ++r) {
        if (kSlots[r].bus <= 0 || frameStyle == 8) continue;   // 星脉 draws them as branches
        const float rb = kSlots[r].bus * gk, ar = AngleOf(r), rr = std::sqrt(kSlots[r].x * kSlots[r].x + kSlots[r].y * kSlots[r].y) * gk;
        struct Kid { float a; int st; };
        Kid kids[32]; int n = 0, top = 0;
        for (int j = from; j < to && n < 32; ++j) {
            if (kSlots[j].par[0] != r || !Shown(j)) continue;
            float d = AngleOf(j) - ar;
            while (d > kPi) d -= 2 * kPi;
            while (d < -kPi) d += 2 * kPi;
            const int st = V(j) ? 2 : V(r) || IsLit(r) || IsDefaultPick(r) ? 1 : 0;
            kids[n++] = {ar + d, st};
            top = std::max(top, st);
            const ImVec2 sj = screenOf(j), s0 = at(ar + d, rb);
            if (frameStyle == 8) starEdge(r, j, st, ea * (Blocked(j) ? .35f : 1.f) * DirDim(j), NodeTint(j));
            else edge(s0, 0, sj, vis(j) * .6f, st, ea * (Blocked(j) ? .35f : 1.f) * DirDim(j), NodeTint(j));
        }
        if (frameStyle == 8) continue;
        std::sort(kids, kids + n, [](const Kid& x, const Kid& y) { return x.a < y.a; });
        const ImVec2 sr = screenOf(r), sb = at(ar, rb);
        edge(sr, vis(r) * .6f, sb, 0, top, ea, NodeTint(r));
        for (int side = -1; side <= 1; side += 2) {   // walk out from the stem on each side
            float prev = ar;
            for (int k = side < 0 ? n - 1 : 0; k >= 0 && k < n; k += side) {
                if ((kids[k].a - ar) * side <= 0) continue;
                int st = 0;
                for (int q = k; q >= 0 && q < n; q += side) st = std::max(st, kids[q].st);
                arc(rb, prev, kids[k].a, st, ea, NodeTint(r));
                prev = kids[k].a;
            }
        }
        (void)rr;
    }
    // trays: the items of a long list sit on one band; one edge from the list's node to the band
    for (int k = 0; k < kTrays; ++k) {
        const Tray& tr = kTray[k];
        if (tr.parent < from || tr.parent >= to) continue;
        int st = V(tr.parent) ? 1 : 0;
        for (int j = from; j < to; ++j) if (kSlots[j].par[0] == tr.parent && V(j)) st = 2;
        const Rgb t = NodeTint(tr.parent);
        const float ap = AngleOf(tr.parent), r0 = tr.r0 * gk, r1 = tr.r1 * gk;
        Sector(at, tr.p0, tr.p1, r0, r1, Col(Mix({8, 8, 18}, t, st ? .08f : .03f), (st ? .7f : .5f) * ea), 24);
        arc(r0, tr.p0, tr.p1, st, ea * .8f, t);
        arc(r1, tr.p0, tr.p1, 0, ea * .7f, t);
        const ImVec2 e0[2] = {at(tr.p0, r0), at(tr.p0, r1)}, e1[2] = {at(tr.p1, r0), at(tr.p1, r1)};
        stroke(e0, 2, 0, ea * .7f, t); stroke(e1, 2, 0, ea * .7f, t);
        edge(screenOf(tr.parent), vis(tr.parent) * .6f, at(ap, r0), 0, st, ea, t);
    }
    // the path that opens the node under the mouse (its parents back to the middle) lights up
    if (hover_ >= 0 && OnScreen(hover_) && Shown(hover_) && !dragging_) {
        bool on[kSlotTotal] = {};
        int stack[kSlotTotal], ns = 0;
        stack[ns++] = hover_;
        while (ns) {
            const int q = stack[--ns];
            if (on[q]) continue;
            on[q] = true;
            for (int p : kSlots[q].par) { if (p < 0) break; if (!on[p] && ns < kSlotTotal) stack[ns++] = p; }
        }
        const float ha = ea * Ease(tipT_ / .15f) * (frameStyle >= 6 ? .85f + .15f * std::sin(time_ * 2.f) : .8f + .2f * std::sin(time_ * 5.f));
        auto hl = [&](const ImVec2* pts, int n) {
            ImVec2 q[96];
            n = std::min(n, 96);
            for (int k = 0; k < n; ++k) q[k] = g.P(pts[k].x, pts[k].y);
            if (frameStyle >= 6) {   // a fine line with a faint haze
                g.dl->AddPolyline(q, n, Tint(200, 190, 255, .08f * ha), 0, 5 * g.s);
                g.dl->AddPolyline(q, n, Tint(240, 236, 255, .8f * ha), 0, 1.4f * g.s);
                return;
            }
            g.dl->AddPolyline(q, n, Tint(190, 160, 255, .3f * ha), 0, 9 * g.s);
            g.dl->AddPolyline(q, n, Tint(246, 238, 255, .95f * ha), 0, 2.4f * g.s);
        };
        auto hlEdge = [&](ImVec2 p0, float ri, ImVec2 p1, float rj) {
            if (frameStyle == 8) {
                ImVec2 pts[48];
                const int n = curve(p0, ri, p1, rj, pts);
                if (n >= 2) hl(pts, n);
                return;
            }
            const float dx = p1.x - p0.x, dy = p1.y - p0.y, len = std::sqrt(dx * dx + dy * dy);
            if (len <= ri + rj) return;
            const ImVec2 pts[2] = {{p0.x + dx * ri / len, p0.y + dy * ri / len}, {p1.x - dx * rj / len, p1.y - dy * rj / len}};
            hl(pts, 2);
        };
        for (int k = 0; StarMap() && k < nSeg; ++k) {   // 星脉 branches on the way (the kept route)
            const StarSeg& s = segs[k];
            bool hit = false;
            for (int j = from; j < to && !hit; ++j) hit = on[j] && s.cov.test(j);
            if (!on[s.p] || !hit) continue;
            ImVec2 A, B;
            segEnds(s, A, B);
            tan0 = s.t0; tan1 = s.t1;
            hlEdge(A, 0, B, 0);
            tan0 = tan1 = 99;
        }
        for (int j = from; j < to; ++j) {
            if (!on[j] || !Shown(j)) continue;
            const Slot& sl = kSlots[j];
            if (sl.par[0] < 0) {   // the spoke from the middle
                const ImVec2 sj = screenOf(j);
                const float dx = sj.x - c.x, dy = sj.y - c.y, len = std::max(std::sqrt(dx * dx + dy * dy), 1.f);
                if (StarMap()) { const float fr = frameAt(frameR(j), std::atan2(dx, -dy)); hlEdge({c.x + dx / len * kHub * z, c.y + dy / len * kHub * z}, 0, {sj.x - dx / len * fr, sj.y - dy / len * fr}, 0); }
                else hlEdge({c.x + dx / len * (kHub + 6) * z, c.y + dy / len * (kHub + 6) * z}, 0, sj, vis(j) * .6f);
                continue;
            }
            for (int p : sl.par) {
                if (p < 0) break;
                if (!on[p] || trayOf(p)) continue;
                if (StarMap()) {   // the same S as the edge (a join's second parent; the first is a branch)
                    if (p == sl.par[0]) continue;
                    float ta, tb;
                    ImVec2 pts[48];
                    const int n = joinArc(p, j, ta, tb, pts);
                    if (n >= 2) hl(pts, n);
                }
                else if (kSlots[p].bus > 0) {   // down the stem, round the ring, out to the child
                    const float rb = kSlots[p].bus * gk, ar = AngleOf(p);
                    float d = AngleOf(j) - ar;
                    while (d > kPi) d -= 2 * kPi;
                    while (d < -kPi) d += 2 * kPi;
                    hlEdge(screenOf(p), vis(p) * .6f, at(ar, rb), 0);
                    const int n = std::clamp(int(std::abs(d) * rb * z / 7) + 2, 2, 96);
                    ImVec2 pts[96];
                    for (int k = 0; k < n; ++k) pts[k] = at(ar + d * k / (n - 1), rb);
                    hl(pts, n);
                    hlEdge(at(ar + d, rb), 0, screenOf(j), vis(j) * .6f);
                } else hlEdge(screenOf(p), vis(p) * .6f, screenOf(j), vis(j) * .6f);
            }
        }
    }
    // the middle's face: the hero's emblem
    char b[96];
    {
        const float hr = kHub * z;
        g.dl->AddCircleFilled(g.P(c.x, c.y), hr * g.s, Tint(4, 4, 12, .88f * a), 64);
        {
            DrawIcon("M" + std::to_string(41600 + 10 * hv), c.x, c.y, 2 * hr, Tint(255, 255, 255, ea));   // DLC heroes too
            const bool on = hubHot_ || fly_ == kFlyStats;   // it opens the 属性 window
            if (on) ImgFit("YY_GLOW", c.x, c.y, hr * 2.6f, Tint(232, 206, 150, .3f * a));   // round (MENU_In_Circle_01 is a diamond)
            g.dl->AddCircle(g.P(c.x, c.y), hr * g.s, Tint(226, 222, 244, (on ? .95f : .7f) * a), 64, 1.5f * g.s);
            g.dl->AddCircle(g.P(c.x, c.y), (hr + 6) * g.s, Tint(226, 222, 244, .2f * a), 64, 1.f * g.s);
            if (hubHot_ && fly_ != kFlyStats) TextMid(bold_, 20, c.x, c.y + hr + 20, Alpha(C_GOLD, a), "属性", .5f);
        }
    }
    // form titles past their lanes; the chosen member of an exclusive set bright, the shut ones dim. Their boxes are
    // kept so the branch titles can keep off them.
    constexpr int kMaxLabels = kLabels > 0 ? kLabels : 1;
    ImVec4 laneBox[kMaxLabels]; int nLaneBox = 0;
    {
        const LabelGeo* lg = kLabelGeo;
        const float px0 = std::clamp(12.f + 10.f * z, 15.f, 23.f), px = TextScale() > 1 ? DrawnPx(px0) * TextScale() : px0;   // 字号
        int held[kMaxLabels]{};
        for (int j = from; j < to; ++j) if (kSlots[j].label != 255) held[kSlots[j].label] += progress.Held(hv, j);
        for (int l = 0; l < kLabels; ++l) {
            if (lg[l].head < 0 || kSlotHero[lg[l].head] != hv) continue;   // head -1: the placeholder row when no tree has labels
            const float lphi = StarMap() ? kStarDir[lg[l].head] : lg[l].phi;
            const ImVec2 hp = BasePos(lg[l].head);
            const ImVec2 s = StarMap() ? ToScreen((hp.x + std::sin(lphi) * 64) * gk, (hp.y - std::cos(lphi) * 64) * gk) : ToScreen(lg[l].x * gk, lg[l].y * gk);
            const float dx = std::sin(lphi), dy = -std::cos(lphi);
            const float align = .5f - .5f * Clamp01((std::abs(dx) - .35f) / .4f) * (dx > 0 ? 1.f : -1.f);
            const Rgb t = ArmTint(lg[l].arm);
            const bool shut = Blocked(lg[l].head);
            const float la = ea * (shut ? .38f : 1.f);
            const char* name = kLabelNames[l];
            const float ty = s.y + dy * 6;
            TextMid(bold_, px, s.x, ty, Col(held[l] ? Mix(t, {255, 250, 240}, .5f) : Mix(t, {196, 190, 178}, .55f), (held[l] ? 1.f : .82f) * la), name, align);
            const int set = kSlots[lg[l].head].excl;
            const bool rule = set && z > ZoomFit(hv) * 1.1f;
            if (rule) TextMid(body_, px * .72f, s.x, ty + px * .95f, Alpha(shut ? C_DIM : C_GOLD, .8f * la), SetRule(set), align);
            const float lw = TextW(bold_, px, name);
            laneBox[nLaneBox++] = {s.x - lw * align, ty - px * .55f, s.x - lw * align + lw, ty + px * (rule ? 1.4f : .55f)};
        }
    }
    // nodes, then tags on top (the focused one last)
    for (int id = from; id < to; ++id) {
        if (!Shown(id)) continue;
        const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
        float sz = NodeSize(D(id), id) * z * NodeBoost();
        if (id == hover_ && !dragging_) {   // the node under the mouse swells and glows
            const float k = Ease(tipT_ / .12f);
            sz *= 1 + .16f * k;
            if (frameStyle != 8) ImgFit("MENU_In_Circle_01", s.x, s.y, sz * 2.5f, Tint(196, 170, 255, .55f * k * ea));   // 星脉 glows in DrawNode
        }
        gInMap = true;   // 星图
        DrawNode(id, s.x, s.y, sz, ea * DirDim(id), id == nodeFocus_ || id == hover_);
        gInMap = false;
    }
    // the branch titles' text (drawn last, below), and on the star map where they will sit, for the names to keep off
    auto branchTitle = [&](int dd) {
        std::string name = kBranchNames[dd];
        if (dd == 0) name += std::string(" · ") + UltOption(hv, progress.Ult(hv)).name;
        else if (dd == 1) name += std::string(" · ") + (kFormRoot[hv] >= 0 ? PickNow(kFormRoot[hv]).name : kHeroes[hv].skill);   // r12: the 技艺 picked
        else if (dd == 2) name += std::string(" · ") + (kPassRoot[hv] >= 0 ? PickNow(kPassRoot[hv]).name : kHeroes[hv].passive);   // the 能力 picked
        return name;
    };
    gTitleBoxes = 0;
    if (StarMap() && !lentMap_)
        for (int dd = 0; dd < groups && dd < 4; ++dd) {
            if (!has(dd)) continue;
            sprintf_s(b, "%d 点", progress.BranchSpent(hv, dd));
            const float w = TextW(bold_, 24, branchTitle(dd).c_str()) + 10 + TextW(body_, 18, b), h = 30;
            const float phi = dd * kPi * .5f, ux = std::sin(phi), uy = -std::cos(phi);
            const ImVec2 s = ToScreen(kStarTitle[hv][dd][0] * gk, kStarTitle[hv][dd][1] * gk);
            float bx, by;
            if (std::abs(uy) > .7f) { bx = s.x - w * .5f; by = uy < 0 ? s.y - h : s.y; }
            else { bx = ux > 0 ? s.x + 16 : s.x - w; by = s.y - h * .5f; }
            bx = std::clamp(bx, kMapX0 + 20.f, kMapX1 - 20.f - w); by = std::clamp(by, kMapY0 + 8.f, kMapY1 - 8.f - h);
            const float vh = 24 * uitext::scale * .36f + 2, mid = by + h * .5f;
            gTitleBox[gTitleBoxes++] = {bx - 22, mid - vh, bx + w, mid + vh};   // from the diamond before it
        }
    gNameBoxes = 0;
    for (int id = from; id < to && !lentMap_; ++id) if (id != nodeFocus_ && Shown(id)) DrawNodeTag(id, ea * DirDim(id));
    if (nodeFocus_ >= 0 && OnScreen(nodeFocus_) && Shown(nodeFocus_) && !lentMap_) DrawNodeTag(nodeFocus_, ea);
    // fog at the edges once zoomed in: nodes slide out of view instead of being cut
    const float ez = Clamp01((zoom_ / ZoomFit(hv) - 1) / .15f);
    if (ez > 0 && frameStyle < 6) {   // the 雾 style keeps no frame round the view
        const ImU32 solid = Tint(3, 4, 11, .9f * ez * a), clear = Tint(3, 4, 11, 0);
        constexpr float fe = 28, fv = 70;
        g.dl->AddRectFilledMultiColor(g.P(kMapX0, kMapY0), g.P(kMapX1, kMapY0 + fv), solid, solid, clear, clear);
        g.dl->AddRectFilledMultiColor(g.P(kMapX0, kMapY1 - fv), g.P(kMapX1, kMapY1), clear, clear, solid, solid);
        g.dl->AddRectFilledMultiColor(g.P(kMapX0, kMapY0), g.P(kMapX0 + fe, kMapY1), solid, clear, clear, solid);
        g.dl->AddRectFilledMultiColor(g.P(kMapX1 - fe, kMapY0), g.P(kMapX1, kMapY1), clear, solid, solid, clear);
    }
    // branch titles beside their marks: up / down beside it (above / below the ring), left / right past it. One
    // line, no how-to sub line. While zoomed in a title that would leave the view rides its edge on a dark plate.
    const float ix0 = kMapX0 + 20, ix1 = kMapX1 - 20, iy0 = kMapY0 + 8, iy1 = kMapY1 - 8;
    auto title = [&](float phi, const char* name, const char* count, Rgb t, bool used, float ta, int dd) {
        if (StarMap()) phi = dd * kPi * .5f;   // 绝招 up, 技艺 right, 能力 down, 出击 left
        const float ux = std::sin(phi), uy = -std::cos(phi);
        const float mk = 7.f + 3.f * z;
        const ImVec2 q = at(phi, rim + bandMid), qo = at(phi, rim + bandOut);
        const float nw = TextW(bold_, 24, name), cwid = TextW(body_, 18, count), w = nw + 10 + cwid, h = 30;
        float bx, by;
        if (std::abs(uy) > .7f) {   // top / bottom: right of the mark, clear of the ring
            bx = frameStyle >= 6 ? q.x - w * .5f : q.x + mk + 14;   // centred on the point
            by = uy < 0 ? qo.y - h - 2 : qo.y + 2;
        } else {                    // the sides (and between): past the band
            const float d = 16;
            bx = ux > 0 ? qo.x + ux * d : qo.x + ux * d - w;
            by = qo.y + uy * d - h * .5f;
        }
        if (StarMap()) {
            const ImVec2 s = ToScreen(kStarTitle[hv][dd][0] * gk, kStarTitle[hv][dd][1] * gk);
            if (std::abs(uy) > .7f) { bx = s.x - w * .5f; by = uy < 0 ? s.y - h : s.y; }
            else { bx = ux > 0 ? s.x + 16 : s.x - w; by = s.y - h * .5f; }
        }
        float cx = std::clamp(bx, ix0, ix1 - w), cy = std::clamp(by, iy0, iy1 - h);
        const bool plate = ez > 0 && (std::abs(cx - bx) > 2 || std::abs(cy - by) > 2);
        if (plate && StarFx()) {   // ( it sat on 未竟之葬 and 殉道之誓): along the edge to the nearest spot clear of nodes and names
            auto hits = [&](float x, float y) {
                const float x0 = x - 24, y0 = y - 4, x1 = x + w + 16, y1 = y + h + 4;   // the pill and the diamond before it
                auto over = [&](float a0, float b0, float a1, float b1) { return a0 < x1 && a1 > x0 && b0 < y1 && b1 > y0; };
                const float hr = kHub * z * 1.15f;   // the hero's emblem in the middle
                if (over(c.x - hr, c.y - hr, c.x + hr, c.y + hr)) return true;
                for (int id = from; id < to; ++id) {
                    if (!Shown(id)) continue;
                    const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
                    const float e = vis(id) * .62f + 4;
                    if (over(s.x - e, s.y - e, s.x + e, s.y + e)) return true;
                }
                for (int k = 0; k < gNameBoxes; ++k) if (over(gNameBox[k].x, gNameBox[k].y, gNameBox[k].z, gNameBox[k].w)) return true;
                for (int k = 0; k < nLaneBox; ++k) if (over(laneBox[k].x, laneBox[k].y, laneBox[k].z, laneBox[k].w)) return true;
                return false;
            };
            const bool alongX = std::abs(uy) > .7f;
            bool clear = false;
            for (int k = 0; k <= 60 && !clear; ++k)
                for (int sg = -1; sg <= 1 && !clear; sg += 2) {
                    if (!k && sg > 0) continue;
                    const float x = alongX ? std::clamp(cx + k * 14.f * sg, ix0, ix1 - w) : cx, y = alongX ? cy : std::clamp(cy + k * 14.f * sg, iy0, iy1 - h);
                    if (!hits(x, y)) { cx = x; cy = y; clear = true; }
                }
            if (!clear) ta *= .3f;   // nowhere clear: faint, the tree reads through it
        }
        bx = cx; by = cy;
        if (plate && frameStyle >= 6) {   // a faint pill
            g.dl->AddRectFilled(g.P(bx - 14, by), g.P(bx + w + 14, by + h), Tint(8, 8, 18, .6f * ez * ta), h * .5f * g.s);
            g.dl->AddRect(g.P(bx - 14, by), g.P(bx + w + 14, by + h), Col(t, .14f * ez * ta), h * .5f * g.s, 0, 1.f * g.s);
        } else if (plate) {
            g.dl->AddRectFilled(g.P(bx - 12, by - 2), g.P(bx + w + 12, by + h + 2), Tint(5, 6, 14, .82f * ez * ta), 6 * g.s);
            g.dl->AddRect(g.P(bx - 12, by - 2), g.P(bx + w + 12, by + h + 2), Col(t, .28f * ez * ta), 6 * g.s, 0, 1.f * g.s);
        } else Img("ETERNAL_LIGHT_WASH", bx - 26, by - 6, w + 52, h + 12, Col(t, (used ? .2f : .1f) * ta));
        TextMid(bold_, 24, bx, by + h * .5f, Col(used ? Mix(t, {255, 255, 255}, .4f) : Mix(t, {214, 208, 194}, .45f), ta), name);
        TextMid(body_, 18, bx + nw + 10, by + h * .5f + 1, Alpha(used ? C_TEXT : C_DIM, .9f * ta), count);
        if (frameStyle == 8) {   // a small diamond before the title, filled once the branch holds points
            const float mx = bx - 16, my = by + h * .5f;
            g.dl->AddQuad(g.P(mx, my - 5), g.P(mx + 5, my), g.P(mx, my + 5), g.P(mx - 5, my), Col(Mix(t, {255, 255, 255}, .3f), (used ? .9f : .5f) * ta), 1.f * g.s);
            if (used) Diamond(mx, my, 2.2f, Col(Mix(t, {255, 255, 255}, .4f), ta));
        }
    };
    for (int dd = 0; dd < groups && !lentMap_; ++dd) {
        if (!has(dd)) continue;
        const std::string name = branchTitle(dd);
        sprintf_s(b, "%d 点", progress.BranchSpent(hv, dd));
        title(geo[dd].mid, name.c_str(), b, ArmTint(dd), groupUsed(dd), ea, dd);
    }
    g.dl->PopClipRect();
}

// The card (a fixed column right of the map, never over it). First match: the direction under the mouse in the
// list; the option under the cursor of an open picker; the hovered / focused node; else the 技艺 in use (the 绝招).
void YongyeUI::DrawTip(float a) {
    const int hv = heroView_;
    if (RouteMode() && route_ >= RouteKit()) return;   // 出击配装 has no card (the picker says it all)
    int id = dragging_ ? -1 : hover_ >= 0 ? hover_ : tipKeys_ ? nodeFocus_ : -1;
    if (id >= 0 && !OnScreen(id)) id = -1;
    if (RouteMode() && hover_ < 0 && listKeys_) id = -1;   // the keys are on the list
    int opt = -1;   // an option of the open picker
    if (fly_ == kFlyChoice && flyTarget_ >= 0 && OnScreen(flyTarget_)) {
        const int r = flyHover_ >= 0 ? flyHover_ : flyKeys_ ? flyRow_ : -1;
        if (r >= 0 && r < FlyRows()) { id = flyTarget_; opt = r; }
    }
    int dir = sideDir_ >= 0 && sideDir_ < kDirCount[hv] ? sideDir_ : -1;
    if (id < 0 && dir < 0 && dirPin_ >= 0 && dirPin_ < kDirCount[hv]) dir = dirPin_;   // a pinned direction, nothing else in view
    if (RouteMode()) dir = id < 0 && route_ >= 0 && route_ < RouteKit() ? route_ : -1;   // nothing under the mouse: the direction in view
    if (id < 0 && dir < 0) id = kFormRoot[hv] >= 0 ? kFormRoot[hv] : kUltRoot[hv];
    DrawCard(id, opt, dir, kTipX, kMapY0, kTipW, kMapY1 - kMapY0, a, true, true);
}

// ---- a 出击 option drawn like the game's own item
// summary: the grey rarity frame (its swirl reaching up behind the name), the item icon, name, 攻击 (base attack, before
// attribute scaling), 异常状态, then the 战技 / spell row and an empty row, as the game lists them.
struct GearLook {
    const char* name; const char* icon; int atk; const char* stat; const char* status; const char* art; const char* artIcon; int rarity; bool spell;
    // the weapon in hand with 武器附加 on it:
    // each attack type before / after, the ailments it builds up (their icons, the game's way)
    bool split = false; int type[yongye_stats::kElems]{}, base[yongye_stats::kElems]{};
    int ails = 0; const char* ailIcon[10]{};
};
namespace {
const yongye_stats::Affix* AffixOf(const char* opt) {
    for (const auto& f : yongye_stats::kAffixes) if (!strcmp(f.opt, opt)) return &f;
    return nullptr;
}
}   // namespace
bool YongyeUI::GearShow(int id, int opt, GearLook* out) const {
    if (!strcmp(D(id).name, "武器附加")) {   // the weapon in hand (with its 战技), the picks and this one on it
        using namespace yongye_stats;
        const Choice* ch = ChoiceIn(D(id));
        const int h = kSlotHero[id];
        const GearView* w = nullptr;
        for (int i = 0; i < kGearViews && !w; ++i) {
            const GearView& g = kGearView[i];
            if (g.role == 1 && kSlotHero[g.slot] == h && ((InUse(B(), g.slot) >> g.opt) & 1)) w = &g;
        }
        if (!ch || !w || !GearShow(w->slot, w->opt, out)) return false;
        const uint64_t on = uint64_t(B().v[id]) | (uint64_t(1) << opt);
        // the elements make the weapon its 质变 row (yongye_affix_weapons.h: -25% original attack per element, +33% of whole attack);
        // the ailments still take x0.85 each
        int32_t wid = kOwnWeapon[h];
        for (int i = 0; i < kStartGearCount; ++i)
            if (kStartGear[i].kind == 1 && kStartGear[i].slot == w->slot && kStartGear[i].opt == w->opt) { wid = kStartGear[i].id; break; }
        const int wi = yongye_affix::IndexOf(wid);
        int combo = 0;
        float rate = 1;
        out->split = true;
        for (int k = 0; k < ch->count; ++k) {
            const Affix* f = (on >> k) & 1 ? AffixOf(ch->opts[k].name) : nullptr;
            if (!f) continue;
            if (f->elem > 0) combo |= 1 << (f->elem - 1);
            else if (out->ails < 10) out->ailIcon[out->ails++] = f->icon;
            rate *= f->rate;
        }
        for (int e = 0; e < kElems; ++e) out->base[e] = wi >= 0 ? yongye_affix::kAtk[wi][0][e] : e ? 0 : out->atk;
        out->atk = 0;
        for (int e = 0; e < kElems; ++e) {
            const int v = wi >= 0 ? yongye_affix::kAtk[wi][combo][e] : out->base[e];
            out->type[e] = int(float(v) * rate); out->atk += out->type[e];
        }
        return true;
    }
    const GearView* v = nullptr;
    for (int i = 0; i < kGearViews && !v; ++i) if (kGearView[i].slot == id && kGearView[i].opt == opt) v = &kGearView[i];
    if (!v) return false;
    const int h = kSlotHero[id];
    const Build& b = B();
    // a picked 战技 (role 3) / spell (role 4) that gear `gives` can use
    auto picked = [&](int role, uint32_t gives) -> const GearView* {
        for (int i = 0; i < kGearViews; ++i) {
            const GearView& g = kGearView[i];
            if (g.role != role || kSlotHero[g.slot] != h || !((b.v[g.slot] >> g.opt) & 1)) continue;
            const GearRule* r = GearRuleOf(g.slot, g.opt);
            if (!r || !r->needs || (r->needs & gives)) return &g;
        }
        return nullptr;
    };
    *out = {v->name, v->icon, v->atk, v->stat, v->status, v->art, v->artIcon, v->rarity, v->role == 4};
    if (v->role == 1 || v->role == 2) {   // a weapon: with the 战技 / spell picked for it
        const GearRule* own = GearRuleOf(id, opt);
        if (const GearView* p = picked(v->role == 1 ? 3 : 4, own ? own->gives : 0)) { out->art = p->art; out->artIcon = p->artIcon; out->spell = p->role == 4; }
    } else if (v->role == 3) {   // a 战技: on the weapon in hand
        const GearView* w = nullptr;
        for (int i = 0; i < kGearViews && !w; ++i) {
            const GearView& g = kGearView[i];
            if (g.role == 1 && kSlotHero[g.slot] == h && ((InUse(b, g.slot) >> g.opt) & 1)) w = &g;
        }
        if (!w) return false;
        out->name = w->name; out->icon = w->icon; out->atk = w->atk; out->stat = w->stat; out->status = w->status; out->rarity = w->rarity;
    }
    return true;
}
float YongyeUI::DrawGear(const GearLook& s, float x, float y, float w, float a, bool draw) {
    using namespace yongye_stats;
    constexpr float kFw = 96, kFh = kFw * 278 / 245, kK = kFw / 245, kRowH = 46, kGap = 14;   // the frame's inner box in the sprite: 245 x 278 at (0, 78)
    constexpr float kTypeH = 34;   // the attack types, one line whatever is picked
    const float h = kFh + kGap + (s.split ? kTypeH + 8 : 0.f) + 2 * kRowH;
    if (!draw) return h;
    Img(s.rarity >= 1 ? "YY_RARITY_01" : "YY_RARITY_00", x, y - 78 * kK, 392 * kK, 356 * kK, Tint(255, 255, 255, .95f * a));
    DrawIcon(s.icon, x + kFw * .5f, y + kFh * .5f, kFw * .98f, Tint(255, 255, 255, a));
    const float tx = x + kFw + 22, vx = std::min(x + w - 6, tx + 220), tw = w - kFw - 28;
    const ImU32 label = Alpha(Col({196, 190, 178}, 1), a), value = Alpha(Col({236, 232, 222}, 1), a);
    Text(bold_, 24, tx, y + 2, Alpha(C_TEXT, a), Clip(bold_, 24, s.name, tw).c_str());
    char b[24];
    const float ay = y + kFh - 46, sy = y + kFh - 16;
    int was = 0;
    for (int e = 0; e < kElems; ++e) was += s.base[e];
    const bool moved = s.split && s.atk != was;
    sprintf_s(b, "%d", s.atk);
    TextMid(body_, 20, tx, ay, label, s.stat && *s.stat ? s.stat : "攻击");
    TextMid(body_, 20, vx, ay, moved ? Alpha(s.atk < was ? C_COST : C_BLUE, a) : value, b, 1);
    if (moved) {   // the total before ▸ after
        const float ax = vx - TextW(body_, 20, b) - 14, k = 4.5f;
        g.dl->AddTriangleFilled(g.P(ax - k, ay - k), g.P(ax - k, ay + k), g.P(ax + k * .7f, ay), Alpha(C_DIM, a));
        sprintf_s(b, "%d", was);
        TextMid(body_, 20, ax - 10, ay, Alpha(C_DIM, a), b, 1);
    }
    TextMid(body_, 20, tx, sy, label, "异常状态");
    if (s.ails) {   // icons only, the game's way
        constexpr float kIc = 24, kStep = 27;
        const float right = std::min(x + w - 2, std::max(vx, tx + TextW(body_, 20, "异常状态") + 14 + s.ails * kStep));
        for (int i = 0; i < s.ails; ++i) DrawIcon(s.ailIcon[i], right - (s.ails - 1 - i) * kStep - kIc * .5f, sy, kIc, Tint(255, 255, 255, a));
    } else TextMid(body_, 20, vx, sy, value, *s.status ? Clip(body_, 20, s.status, vx - tx - 90).c_str() : "-", 1);
    Rule(tx, y + kFh - 31, vx - tx, .35f * a);
    float ry = y + kFh + kGap;
    if (s.split) {   // each attack type it hits with: icon and value on one line, physical red once it drops
        const float cy = ry + kTypeH * .5f;
        float cx = x;
        for (int e = 0; e < kElems; ++e) {
            if (e && !s.type[e]) continue;
            const char* ic = kElemIcon[e];
            DrawIcon(ic, cx + 12, cy, IconColour(ic) ? 24.f : 20.f, IconColour(ic) ? Tint(255, 255, 255, a) : Alpha(Col({220, 214, 200}, 1), a));
            sprintf_s(b, "%d", s.type[e]);
            TextMid(bold_, 21, cx + 30, cy, s.type[e] < s.base[e] ? Alpha(C_COST, a) : value, b);
            cx += 30 + TextW(bold_, 21, b) + 24;
        }
        Img("MENU_In_Line_00", x - 4, ry + kTypeH + 3, w + 8, 2, Tint(210, 210, 235, .22f * a));
        ry += kTypeH + 8;
    }
    for (int r = 0; r < 2; ++r, ry += kRowH) {   // the 战技 (or spell) row, then the game's empty second row
        g.dl->AddRectFilledMultiColor(g.P(x, ry), g.P(x + w, ry + kRowH - 4), Tint(16, 15, 24, .7f * a), Tint(16, 15, 24, .15f * a),
                                      Tint(16, 15, 24, .15f * a), Tint(16, 15, 24, .7f * a));
        Rect(x, ry + kRowH - 5, x + w, ry + kRowH - 4, Tint(220, 214, 200, .12f * a));
        const float bs = kRowH - 14, bx = x + 6, by = ry + (kRowH - 4 - bs) * .5f;
        Rect(bx, by, bx + bs, by + bs, Tint(0, 0, 0, .55f * a));
        g.dl->AddRect(g.P(bx, by), g.P(bx + bs, by + bs), Tint(210, 206, 196, .38f * a), 0, 0, 1 * g.s);
        const bool has = r == 0 && s.art && *s.art;
        if (has) DrawIcon(s.artIcon, bx + bs * .5f, by + bs * .5f, bs - 2, Tint(255, 255, 255, a));
        TextMid(body_, 20, bx + bs + 14, ry + (kRowH - 4) * .5f, has ? value : label, has ? s.art : "-");
    }
    return h;
}

float YongyeUI::DrawCard(int id, int opt, int dir, float x, float y, float w, float maxH, float a, bool draw, bool plate, float extra, bool bg) {
    const int hv = heroView_;
    const float ta = a;
    char b[240];
    std::string title, where, effect, cost, rule, loss, values, src, status;
    ImU32 scol = C_DIM;
    Rgb tint{196, 186, 240};
    bool big = false;
    if (dir >= 0) {
        title = kDirs[hv][dir].name;
        sprintf_s(b, "方向 · %d / %d 点", DirHeld(dir), DirTotal(dir));
        where = b;
        effect = kDirs[hv][dir].idea;
        if (!RouteMode() && dirPin_ == dir) status = "已固定";
        scol = C_GOLD; tint = kDirTint[dir];
    } else if (opt >= 0) {
        const Def& d = D(id);
        const Choice* ch = ChoiceIn(d);
        const Option& o = ch->opts[opt];
        title = std::string(d.name) + " · " + o.name;
        where = WhereText(id);
        // a grid picker (露滴) whose items cost differently shows no price on its cells: the card beside says it
        if (!plate && fly_ == kFlyChoice && ch->count > 10 && !UnitCost(id) && o.cost) where += " · " + std::to_string(o.cost) + " 点";
        effect = o.effect;
        const bool picked = Picked(hv, B(), id, opt), can = picked || CanChoose(progress, hv, id, opt) == Why::Ok;
        if (IsPickRoot(id)) {
            const int back = progress.Spent(hv) - BuildSpent(hv, WithPick(B(), id, opt));
            if (picked) status = "使用中";
            else if (back > 0) { sprintf_s(b, "将退回 %d 点", back); status = b; }
        } else if (picked) status = "已选择";
        else if (!GearOk(B(), id, opt)) status = GearRuleOf(id, opt)->why;
        else if (!can) status = "点数不足";
        else if (o.cost) { sprintf_s(b, "%d 点", o.cost); status = b; }
        scol = picked ? C_ABYSS : can ? C_GOLD : C_COST;
        tint = NodeTint(id);
    } else {
        const Def& d = D(id);
        const Choice* ch = ChoiceIn(d);
        tint = NodeTint(id); big = BigKind(d);
        if (d.flags & kFlagAttr) sprintf_s(b, "等级 %d / %d · 每级 %d 点", int(V(id)), d.ranks, d.cost);
        else if (IsPickRoot(id)) sprintf_s(b, "不消耗点数");
        else if (IsInfo(id)) b[0] = 0;   // the state line already says it
        else if (InPanel(id)) sprintf_s(b, ch && IsMany(*ch) ? "出击配装 · 可多选" : "出击配装");
        else if (ch) {
            const int unit = UnitCost(id);   // one price for all: say it (the hero's own free one aside)
            const char* kind = IsMany(*ch) ? "可多选" : "单选";
            if (unit) sprintf_s(b, IsMany(*ch) ? "%s · 每项 %d 点" : "%s · 每种 %d 点", kind, unit);
            else sprintf_s(b, "%s", kind);
        } else if (d.flags & kFlagTier) sprintf_s(b, "等级 %d / %d · 每级 %d 点", int(V(id)), d.ranks, d.cost);
        else if (!d.cost) sprintf_s(b, "不消耗点数");
        else if (BigKind(d)) sprintf_s(b, "流派终点 · 消耗 %d 点", d.cost);
        else sprintf_s(b, "消耗 %d 点", d.cost);
        cost = b;
        if (const int set = kSlots[id].excl) {
            sprintf_s(b, set == kSkillSet[hv] ? "技艺形态%s" : "同组%s", SetRule(set));
            rule = b;
        }
        else if (const uint32_t need = kUltNeed[id]) {   // only works with some 绝招
            std::string names;
            for (int u = 0; u < kUltCount[hv]; ++u) if ((need >> u) & 1) names += "「" + std::string(UltOption(hv, u).name) + "」";
            rule = "仅限绝招" + names;
        }
        if (designNotes && *d.values) values = std::string("数值：") + d.values;
        if (designNotes) src = SourceText(d.src, true);
        if (V(id) && !InPanel(id)) {   // what taking it back to 0 would also take
            Build q = B();
            q.v[id] = 0;
            Prune(q);
            if (IsPickRoot(id)) q = WithPick(B(), id, 0);
            const Loss l = LossOf(progress, hv, id, q);
            if (IsPickRoot(id)) { if (l.nodes) { sprintf_s(b, "换回「%s」将退回 %d 项 · %d 点", PickOpt(id, 0).name, l.nodes, l.points); loss = b; } }
            else if (l.nodes) { sprintf_s(b, "退回时将一并退回 %d 项 · %d 点", l.nodes, l.points); loss = b; }
        }
        // the 绝招 / 技艺 node: titled and described by the one in use
        title = IsPickRoot(id) ? std::string(d.name) + " · " + PickNow(id).name : d.name;
        where = WhereText(id);
        effect = IsPickRoot(id) ? PickNow(id).effect : d.effect;
        status = StatusText(id, &scol);
    }
    if (RouteMode() && dir < 0 && !cost.empty()) { where = cost; cost.clear(); }   // the column says where it is
    if (!plate && dir < 0 && (opt >= 0 || !(D(id).flags & (kFlagAttr | kFlagTier)))) cost.clear();   // the button / the rows say the price
    // the effect: its first line is the effect itself; the rest = sentences, stats, "## " sections (DetailRows)
    const std::string main = FirstLine(effect.c_str());   // translated whole, then cut
    const std::vector<DetailRow> rows = DetailRows(effect.c_str(), hv, false);
    const float pad = 26, tw = w - 2 * pad - 4;
    float mainPx = 23, morePx = 20, gap = 1.5f;
    // measures (draw = false) or draws the details: per section its sentences, then its stats as a table
    auto details = [&](bool draw, float x0, float y0) -> float {
        float yy = y0;
        const ImU32 sc = Alpha(Col({212, 206, 224}, 1), ta), nc = Alpha(Col({170, 164, 190}, 1), ta), vc = Alpha(Col({242, 236, 224}, 1), ta);
        for (size_t i = 0; i < rows.size(); ++i) {
            const DetailRow& r = rows[i];
            if (r.kind == 0) {   // a section heading: gold, a hairline running on to the right
                yy += i ? 16 : 4;
                if (draw) {
                    Text(bold_, morePx, x0, yy, Alpha(C_GOLD, ta), r.label.c_str());
                    const float hw = TextW(bold_, morePx, r.label.c_str());
                    if (hw + 14 < tw) Rule(x0 + hw + 14, yy + morePx * .75f, tw - hw - 14, .45f * ta);
                }
                yy += morePx * 1.6f;
                continue;
            }
            if (r.kind == 1) {   // a sentence
                if (draw) Text(body_, morePx, x0, yy, sc, r.label.c_str(), 0, tw, gap);
                yy += Wrap(body_, morePx, r.label.c_str(), tw).size() * morePx * gap;
                continue;
            }
            // no frame round the table; between two rows the game's own worn
            // rule (MENU_In_Line_00, its ends fade), faint, instead of a flat 1 px line
            if (i == 0 || rows[i - 1].kind != 2) yy += i == 0 || rows[i - 1].kind == 0 ? 2.f : 10.f;   // a table opens
            else if (draw) Img("MENU_In_Line_00", x0 - 6, yy - 1, tw + 12, 2, Tint(210, 210, 235, .3f * ta));
            yy += StatLine(body_, morePx, x0, yy, tw, 6, r, nc, vc, ta, draw);
        }
        return yy - y0;
    };
    auto lines = [&](const std::string& s, float px) { return s.empty() ? 0.f : Wrap(body_, DrawnPx(px), s.c_str(), tw).size() * DrawnPx(px) * 1.45f + 4; };
    const bool meta = !cost.empty() || !rule.empty() || !loss.empty() || !values.empty() || !src.empty();
    GearLook look{};   // a 出击 option shows its item the game's way
    const bool gear = dir < 0 && opt >= 0 && GearShow(id, opt, &look);
    const float gearH = gear ? DrawGear(look, 0, 0, tw, a, false) + 26 : 0.f;
    const bool cls = dir < 0 && opt >= 0 && id == ClassNode();   // a 转职 option: every stat against the one in use
    const float clsH = cls ? DrawClassTable(id, opt, 0, 0, tw, a, false) + 20 : 0.f;
    float h = 0;
    for (int fit = 0; fit < 3; ++fit) {   // a long card steps its type down until it fits the column
        const float mainH = Wrap(body_, mainPx, main.c_str(), tw).size() * mainPx * gap;
        const float moreH = rows.empty() ? 0 : 12 + details(false, 0, 0);
        h = pad + 76 + 16 + gearH + mainH + moreH + clsH + (meta ? 26.f : 0.f) + lines(cost, 19) + lines(rule, 19) + lines(loss, 19) + lines(values, 19) + lines(src, 19) + 12 + (status.empty() || !plate ? 0.f : 50.f);
        if (h <= maxH) break;
        mainPx -= 1; morePx -= 1; gap -= .07f;
    }
    if (!draw) return h;
    if (bg) MistPanel(x, y, w, h + extra, a, tint, time_, x * .013f);
    Img("MENU_In_Cursor_00", x + pad - 18, y + pad + 82 - 100, tw + 36, 110, Tint(255, 255, 255, .62f * a));   // smoke off the title's rule
    const float icx = x + pad + 32, icy = y + pad + 34;
    if (dir >= 0) {   // a direction: a diamond in its colour with its first character
        const ImVec2 q0 = g.P(icx, icy - 30), q1 = g.P(icx + 30, icy), q2 = g.P(icx, icy + 30), q3 = g.P(icx - 30, icy);
        g.dl->AddQuadFilled(q0, q1, q2, q3, Col(Mix({10, 10, 20}, tint, .25f), ta));
        g.dl->AddQuad(q0, q1, q2, q3, Col(tint, ta), 2 * g.s);
        TextMid(bold_, 26, icx, icy, Col(Mix(tint, {255, 255, 255}, .4f), ta), FirstChar(title.c_str()).c_str(), .5f);
    } else if (opt >= 0) {   // an option: its icon on a round socket
        g.dl->AddCircleFilled(g.P(icx, icy), 30 * g.s, Tint(5, 5, 12, ta), 40);
        ImgFit("MENU_FE_Magic_00", icx, icy, 70, Tint(255, 255, 255, ta));
        const std::string icon = IconName(ChoiceIn(D(id))->opts[opt].icon, hv);
        DrawIcon(icon, icx, icy, IconColour(icon) ? 48.f : 40.f, IconColour(icon) ? Tint(255, 255, 255, ta) : Col(Mix(tint, {255, 255, 255}, .6f), ta));
    } else DrawNode(id, icx, icy, 64, ta, false);
    Text(bold_, 27, x + pad + 82, y + pad + 4, Alpha(big ? Col(Mix(tint, {255, 240, 220}, .35f), 1) : C_TEXT, ta),
         Clip(bold_, 27, title.c_str(), w - pad * 2 - 82).c_str());
    Text(body_, 19, x + pad + 82, y + pad + 44, Alpha(dir >= 0 ? Col(Mix(tint, {220, 214, 200}, .5f), 1) : C_DIM, ta),
         Clip(body_, 19, where.c_str(), w - pad * 2 - 82).c_str());
    float yy = y + pad + 82;
    yy += 16;
    if (gear) { DrawGear(look, x + pad, yy + 8, tw, ta, true); yy += gearH; }
    yy += Text(body_, mainPx, x + pad, yy, Alpha(Col({244, 236, 222}, 1), ta), main.c_str(), 0, tw, gap);
    if (!rows.empty()) yy += 12 + details(true, x + pad, yy + 12);
    if (cls) { DrawClassTable(id, opt, x + pad, yy + 20, tw, ta, true); yy += clsH; }
    if (meta) { yy += 12; Rule(x + pad, yy, tw, .6f * ta); yy += 14; }
    if (!cost.empty()) yy += Text(body_, 19, x + pad, yy, Alpha(C_GOLD, ta), cost.c_str(), 0, tw) + 4;
    if (!rule.empty()) yy += Text(body_, 19, x + pad, yy, Alpha(C_ABYSS, ta), rule.c_str(), 0, tw) + 4;
    if (!loss.empty()) yy += Text(body_, 19, x + pad, yy, Alpha(C_COST, .9f * ta), loss.c_str(), 0, tw) + 4;
    if (!values.empty()) yy += Text(body_, 19, x + pad, yy, Alpha(C_BLUE, .95f * ta), values.c_str(), 0, tw) + 4;
    if (!src.empty()) Text(body_, 19, x + pad, yy, Alpha(SourceColor(D(id).src), .9f * ta), src.c_str(), 0, tw);
    if (status.empty() || !plate) return h;
    Img("MENU_In_bg_31", x + 2, y + h - 58, w - 4, 54, Tint(255, 255, 255, .75f * a));   // a soft band
    TextMid(body_, 20, x + w / 2, y + h - 31, Alpha(scol, ta), Clip(body_, 20, status.c_str(), w - 36).c_str(), .5f);
    return h;
}

float YongyeUI::NodeBoost() const { return 1 + .22f * Clamp01((1.5f - zoom_ / ZoomStart(heroView_)) / .5f); }

// ============================================================ the hover tip
// Small and plain: the name and price, the effect's first line, the state. Beside the node (or the list row) under the
// mouse; none for what already has its window open.
void YongyeUI::DrawHoverTip(float a) {
    if (sideDir_ < 0) tipDir_ = -1;
    if (dragging_) return;
    const int hv = heroView_, id = hover_ >= 0 && OnScreen(hover_) ? hover_ : -1, dir = id < 0 ? sideDir_ : -1;
    if (id < 0 && dir < 0) return;
    if (fly_ != kFlyNone) return;   // a window is open: it is the one description (the node still glows)
    const float k = Clamp01((tipT_ - .05f) / .1f) * a;
    if (k <= 0) return;
    std::string title, price, main, state;
    const char* full = nullptr;   // the text `main` opens, for the chips
    ImU32 sc = C_DIM;
    Rgb tint{196, 186, 240};
    auto first = [](const char* s) { return FirstLine(s); };   // translated whole, then cut
    if (dir >= 0) {
        title = kDirs[hv][dir].name;
        main = first(kDirs[hv][dir].idea);
        tint = kDirTint[dir];
        char b[48]; sprintf_s(b, "%d / %d 点", DirHeld(dir), DirTotal(dir)); price = b;
    } else {
        const Def& d = D(id);
        const Choice* ch = ChoiceIn(d);
        title = IsPickRoot(id) ? std::string(d.name) + " · " + PickNow(id).name : d.name;
        full = IsPickRoot(id) ? PickNow(id).effect : ch && V(id) && !IsMany(*ch) ? ch->opts[LowBit(V(id))].effect : d.effect;
        if (ch && V(id) && !IsMany(*ch) && !IsPickRoot(id)) main = abyss_i18n::Tr(ch->opts[LowBit(V(id))].name) + (nri::Language() == nri::Lang::En ? ": " : "：") + first(full);
        else main = first(full);
        if (d.cost && !IsLit(id) && !ch) { char b[32]; sprintf_s(b, d.ranks > 1 ? "每级 %d 点" : "%d 点", d.cost); price = b; }
        else if (const int unit = ch && !IsPickRoot(id) ? UnitCost(id) : 0) price = (IsMany(*ch) ? "每项 " : "每种 ") + std::to_string(unit) + " 点";
        state = StatusText(id, &sc);
        tint = NodeTint(id);
    }
    const bool star = frameStyle == 8;   // 星脉's card: the node, its name and state on top, a rule, the text full width
    const float icw = dir >= 0 || star ? 0.f : 56.f;   // a node's tip shows its glyph at the left
    const float w = star ? 380.f : (dir >= 0 ? 380.f : 330.f) + icw, pad = star ? 18.f : 16.f, tw = w - 2 * pad - icw;
    const float headH = !star ? 30.f : dir >= 0 ? 44.f : 66.f;
    auto lines = Wrap(body_, DrawnPx(19), main.c_str(), tw);
    // under it the first section's sentences and stats, the card's table smaller; nothing cut
    constexpr float kTipPx = 17;
    const std::vector<DetailRow> rows = full ? DetailRows(full, hv, true) : std::vector<DetailRow>{};
    auto tipRows = [&](bool draw, float x0, float y0) -> float {
        float yy = y0;
        const ImU32 sc = Alpha(Col({206, 200, 220}, 1), k), nc = Alpha(Col({166, 160, 186}, 1), k), vc = Alpha(Col({240, 232, 214}, 1), k);
        for (size_t i = 0; i < rows.size(); ++i) {
            const DetailRow& r = rows[i];
            if (r.kind == 1) {
                if (draw) Text(body_, kTipPx, x0, yy, sc, r.label.c_str(), 0, tw);
                yy += Wrap(body_, DrawnPx(kTipPx), r.label.c_str(), tw).size() * DrawnPx(kTipPx) * 1.45f;
                continue;
            }
            if (i > 0 && rows[i - 1].kind == 1) yy += 4;
            yy += StatLine(body_, kTipPx, x0, yy, tw, 2, r, nc, vc, k, draw);
        }
        return yy - y0;
    };
    const float chipH = rows.empty() ? 0.f : tipRows(false, 0, 0) + 8;
    // the whole short line, never cut
    const float h = pad + headH + lines.size() * 27.f + chipH + (state.empty() || star ? 0.f : 8 + 24) + pad - 4;
    // 字号: drawn scaled by zk about its corner, W x H on the page, never past the map
    const float zk = std::max(1.f, std::min({TextScale(), (kMapX1 - kMapX0 - 12) / w, (kMapY1 - kMapY0 - 12) / h})), W = w * zk, H = h * zk;
    float x, y;
    if (dir >= 0) { x = kSideX + kSideW + 18; y = DirRowY(dir) - 6; }
    else if (InPanel(id)) { x = kSideX + kSideW + 18; y = PanelRowY(PanelIndex(id)) - 10; }
    else {
        const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
        const float r = NodeSize(D(id), id) * zoom_ * NodeBoost() * .5f * 1.16f;
        const float cx = ToScreen(0, 0).x;   // the side away from the middle, else below / above
        x = s.x >= cx ? s.x + r + 18 : s.x - r - 18 - W;
        y = s.y - 24;
        if (x < kMapX0 + 4 || x + W > kMapX1 - 6) {
            x = s.x - W * .5f;
            y = s.y + r + 14;
            if (y + H > kMapY1 - 4) y = s.y - r - 14 - H;
        }
    }
    x = std::clamp(x, dir >= 0 || InPanel(id) ? kMapX0 - 340.f : kMapX0 + 4.f, kMapX1 - 6 - W);
    y = std::clamp(y, kMapY0 + 4, kMapY1 - 4 - H);
    ScaleAt scaled(x, y, zk);
    if (star) {
        StarCard(x, y, w, h, k, tint);
        float hx = x + pad;
        if (dir < 0) { DrawNode(id, x + pad + 22, y + pad + 24, 44, k, false); hx += 58; }
        const float ty = y + pad + (dir < 0 ? 12.f : 11.f), hw = x + w - pad - hx;
        TextMid(bold_, 22, hx, ty, Alpha(C_TEXT, k), Clip(bold_, 22, title.c_str(), hw - (price.empty() ? 0.f : TextW(body_, 19, price.c_str()) + 12)).c_str());
        if (!price.empty()) TextMid(body_, 19, x + w - pad, ty, Alpha(C_GOLD, k), price.c_str(), 1);
        if (!state.empty() && dir < 0) TextMid(body_, 17, hx, y + pad + 37, Alpha(sc, .95f * k), Clip(body_, 17, state.c_str(), hw).c_str());
        FadeLine(x + pad - 6, x + w - pad + 6, y + pad + headH - 10, Col(Mix(tint, {214, 190, 136}, .5f), .32f * k));
        float yy = y + pad + headH;
        for (const std::string& l : lines) { Text(body_, 19, x + pad, yy, Alpha(Col({222, 214, 232}, 1), k), l.c_str()); yy += 27; }
        if (!rows.empty()) tipRows(true, x + pad, yy + 4);
        return;
    }
    MistPanel(x, y, w, h, k, tint, time_, 2.7f);   // mist, no frame
    if (icw > 0) {   // the glyph on a round socket, bright once lit
        const int st = NodeState(id);
        const float icx = x + pad + 24, icy = y + h * .5f;
        ImgFit("MENU_In_Circle_01", icx, icy, 96, Col(tint, .3f * k));
        g.dl->AddCircleFilled(g.P(icx, icy), 25 * g.s, Tint(5, 5, 12, k), 40);
        ImgFit("MENU_FE_Magic_00", icx, icy, 58, Tint(255, 255, 255, (st >= 2 ? .9f : .45f) * k));
        g.dl->AddCircle(g.P(icx, icy), 25 * g.s, Col(tint, (st >= 2 ? .9f : .5f) * k), 40, 1.4f * g.s);
        const std::string icon = NodeIcon(D(id), heroView_, IsPickRoot(id) ? Rank(1) << B().Pick(id) : V(id));
        DrawIcon(icon, icx, icy, IconColour(icon) ? 40.f : 32.f, IconColour(icon) ? Tint(255, 255, 255, k)
                 : Col(Mix(tint, {255, 255, 255}, st >= 2 ? .62f : .45f), (st >= 1 ? 1.f : .75f) * k));
    }
    x += icw;
    TextMid(bold_, 22, x + pad, y + pad + 12, Alpha(C_TEXT, k), Clip(bold_, 22, title.c_str(), tw - (price.empty() ? 0.f : TextW(body_, 19, price.c_str()) + 12)).c_str());
    if (!price.empty()) TextMid(body_, 19, x + w - icw - pad, y + pad + 12, Alpha(C_GOLD, k), price.c_str(), 1);
    float yy = y + pad + 30;
    for (const std::string& l : lines) { Text(body_, 19, x + pad, yy, Alpha(Col({222, 214, 232}, 1), k), l.c_str()); yy += 27; }
    if (!rows.empty()) tipRows(true, x + pad, yy + 4);
    yy += chipH;
    if (!state.empty()) TextMid(body_, 17, x + pad, yy + 8 + 9, Alpha(sc, .95f * k), Clip(body_, 17, state.c_str(), tw).c_str());
}

//  查看: an option a 多选 node took, as a lit round node of its arm with the option's art
void YongyeUI::DrawOptionLent(int id, int opt, float x, float y, float size, float a) {
    const Choice* ch = ChoiceIn(D(id));
    if (!ch || opt < 0 || opt >= ch->count) return;
    const Rgb tint = NodeTint(id), lc = Mix(tint, {255, 255, 255}, .2f);
    const float rad = size * .5f;
    ImgFit("YY_GLOW", x, y, size * 1.7f, Col(lc, .13f * a));
    g.dl->AddCircleFilled(g.P(x, y), rad * .86f * g.s, Col(Mix({10, 9, 20}, tint, .14f), .55f * a), 40);
    g.dl->AddCircle(g.P(x, y), rad * .86f * g.s, Col(lc, .8f * a), 48, 1.2f * g.s);
    const std::string icon = IconName(ch->opts[opt].icon, heroView_);
    const bool colour = IconColour(icon);
    if (!DrawIcon(icon, x, y, size * (colour ? .8f : .6f), colour ? Tint(255, 255, 255, a) : Col(Mix(tint, {255, 255, 255}, .4f), a)))
        TextMid(bold_, std::max(15.f, size * .4f), x, y, Col(lc, a), FirstChar(ch->opts[opt].name).c_str(), .5f);
}

//  查看: the hover tip's 星脉 card for a lent build's node (opt >= 0: one option it took), its right edge at `right`,
// its top at `top` (kept above `bottom`). The state says what the build holds, never what this player could add.
float YongyeUI::DrawTipLent(int id, int opt, float right, float top, float bottom, float a, bool draw) {
    const int hv = heroView_;
    if (id < HeroFrom(hv) || id >= HeroTo(hv)) return 0;
    const Def& d = D(id);
    const Choice* ch = ChoiceIn(d);
    auto first = [](const char* s) { return FirstLine(s); };   // translated whole, then cut
    std::string title, state;
    const char* full = d.effect;
    if (opt >= 0 && ch && opt < ch->count) {
        title = std::string(d.name) + " · " + ch->opts[opt].name;
        full = ch->opts[opt].effect;
        const int n = Taken(*ch, V(id), opt);
        if (n > 1) state = "×" + std::to_string(n);
    } else if (IsPickRoot(id)) { title = std::string(d.name) + " · " + PickNow(id).name; full = PickNow(id).effect; }
    else if (ch && V(id) && !IsMany(*ch)) { title = std::string(d.name) + " · " + ch->opts[LowBit(V(id))].name; full = ch->opts[LowBit(V(id))].effect; }
    else {
        title = d.name;
        if (!ch && d.ranks > 1) { char b[32]; sprintf_s(b, "等级 %d / %d", int(V(id)), int(d.ranks)); state = b; }
    }
    const std::string main = first(full);
    const Rgb tint = NodeTint(id);
    const float w = 380.f, pad = 18.f, tw = w - 2 * pad, headH = state.empty() ? 52.f : 66.f;
    const auto lines = Wrap(body_, DrawnPx(19), main.c_str(), tw);
    constexpr float kTipPx = 17;
    const std::vector<DetailRow> rows = DetailRows(full, hv, true);
    auto tipRows = [&](bool on, float x0, float y0) -> float {
        float yy = y0;
        const ImU32 sc = Alpha(Col({206, 200, 220}, 1), a), nc = Alpha(Col({166, 160, 186}, 1), a), vc = Alpha(Col({240, 232, 214}, 1), a);
        for (size_t i = 0; i < rows.size(); ++i) {
            const DetailRow& r = rows[i];
            if (r.kind == 1) {
                if (on) Text(body_, kTipPx, x0, yy, sc, r.label.c_str(), 0, tw);
                yy += Wrap(body_, DrawnPx(kTipPx), r.label.c_str(), tw).size() * DrawnPx(kTipPx) * 1.45f;
                continue;
            }
            if (i > 0 && rows[i - 1].kind == 1) yy += 4;
            yy += StatLine(body_, kTipPx, x0, yy, tw, 2, r, nc, vc, a, on);
        }
        return yy - y0;
    };
    const float chipH = rows.empty() ? 0.f : tipRows(false, 0, 0) + 8;
    const float h = pad + headH + lines.size() * 27.f + chipH + pad - 4;
    if (!draw) return h;
    const float zk = std::max(1.f, std::min(TextScale(), (bottom - 20) / h)), W = w * zk, H = h * zk;
    const float x = right - W, y = std::clamp(top, 20.f, std::max(20.f, bottom - H));
    ScaleAt scaled(x, y, zk);
    g.dl->AddRectFilled(g.P(x, y), g.P(x + w, y + h), Tint(7, 6, 15, .9f * a), 6 * g.s);   // over the game, not the dark map
    StarCard(x, y, w, h, a, tint);
    const float hx = x + pad + 58;
    if (opt >= 0 && ch && opt < ch->count) {   // the option's own art on a round socket
        const float icx = x + pad + 22, icy = y + pad + 24;
        g.dl->AddCircleFilled(g.P(icx, icy), 21 * g.s, Tint(5, 5, 12, a), 40);
        ImgFit("MENU_FE_Magic_00", icx, icy, 48, Tint(255, 255, 255, a));
        const std::string icon = IconName(ch->opts[opt].icon, hv);
        DrawIcon(icon, icx, icy, IconColour(icon) ? 34.f : 28.f, IconColour(icon) ? Tint(255, 255, 255, a) : Col(Mix(tint, {255, 255, 255}, .6f), a));
    } else DrawNode(id, x + pad + 22, y + pad + 24, 44, a, false);
    TextMid(bold_, 22, hx, y + pad + 12, Alpha(C_TEXT, a), Clip(bold_, 22, title.c_str(), x + w - pad - hx).c_str());
    if (!state.empty()) TextMid(body_, 17, hx, y + pad + 37, Alpha(C_ABYSS, .95f * a), state.c_str());
    FadeLine(x + pad - 6, x + w - pad + 6, y + pad + headH - 10, Col(Mix(tint, {214, 190, 136}, .5f), .32f * a));
    float yy = y + pad + headH;
    for (const std::string& l : lines) { Text(body_, 19, x + pad, yy, Alpha(Col({222, 214, 232}, 1), a), l.c_str()); yy += 27; }
    if (!rows.empty()) tipRows(true, x + pad, yy + 4);
    return h;
}

// 查看's 天赋 page: DrawMap itself, the camera fitted to the nodes' box in the given rect
namespace {
struct LentFit { float zoom; ImVec2 cam; };
LentFit FitLent(int h, float x0, float y0, float x1, float y1) {
    const float bx0 = StarMap() ? kStarBox[h][0] : -RimR(h), by0 = StarMap() ? kStarBox[h][1] : -RimR(h);
    const float bx1 = StarMap() ? kStarBox[h][2] : RimR(h), by1 = StarMap() ? kStarBox[h][3] : RimR(h);
    constexpr float pad = 24;   // a node's half size past the box
    const float zoom = std::max(.1f, std::min((x1 - x0 - 2 * pad) / (bx1 - bx0), (y1 - y0 - 2 * pad) / (by1 - by0)));
    return {zoom, {(bx0 + bx1) * .5f, (by0 + by1) * .5f}};
}
float BoostAt(int h, float zoom) { return 1 + .22f * Clamp01((1.5f - zoom / ZoomStart(h)) / .5f); }   // NodeBoost at that zoom
}  // namespace
void YongyeUI::DrawMapLent(int h, const Build& b, float x0, float y0, float x1, float y1, int hover, float t, float a) {
    if (h < 0 || h >= kHeroCount || x1 <= x0 || y1 <= y0) return;
    const ImVec2 cam = cam_, camT = camTarget_;
    const float zoom = zoom_, zoomT = zoomTarget_, time = time_, heroT = heroT_, tipT = tipT_, litT = litT_, grow = gGrow;
    const int tab = tab_, hov = hover_, focus = nodeFocus_, side = sideDir_, pin = dirPin_, lit = litId_, fly = fly_;
    const bool snap = camSnap_, drag = dragging_, hub = hubHot_;
    Lend(h, &b);
    const LentFit f = FitLent(h, x0, y0, x1, y1);
    lentMap_ = true; lentR_[0] = x0; lentR_[1] = y0; lentR_[2] = x1; lentR_[3] = y1;
    cam_ = camTarget_ = f.cam; zoom_ = zoomTarget_ = f.zoom;
    time_ = t; heroT_ = 1; tipT_ = 1; litT_ = 9; litId_ = -1; gGrow = 1;
    tab_ = kTabHero; hover_ = hover >= HeroFrom(h) && hover < HeroTo(h) ? hover : -1; nodeFocus_ = -1; sideDir_ = dirPin_ = -1; fly_ = kFlyNone;
    camSnap_ = dragging_ = hubHot_ = false;
    DrawMap(a);
    lentMap_ = false;
    cam_ = cam; camTarget_ = camT; zoom_ = zoom; zoomTarget_ = zoomT; time_ = time; heroT_ = heroT; tipT_ = tipT; litT_ = litT; gGrow = grow;
    tab_ = tab; hover_ = hov; nodeFocus_ = focus; sideDir_ = side; dirPin_ = pin; litId_ = lit; fly_ = fly;
    camSnap_ = snap; dragging_ = drag; hubHot_ = hub;
    Lend(-1, nullptr);
}
int YongyeUI::NodeAtLent(int h, const Build& b, float x0, float y0, float x1, float y1, ImVec2 m, ImVec2* at) {
    if (h < 0 || h >= kHeroCount) return -1;
    Lend(h, &b);
    const LentFit f = FitLent(h, x0, y0, x1, y1);
    const float cx = (x0 + x1) * .5f, cy = (y0 + y1) * .5f, boost = BoostAt(h, f.zoom);
    int best = -1; float bd = 1e9f; ImVec2 bs{};
    for (int id = HeroFrom(h); id < HeroTo(h); ++id) {
        if (!Shown(id)) continue;
        const ImVec2 p = BasePos(id), s{cx + (p.x - f.cam.x) * f.zoom, cy + (p.y - f.cam.y) * f.zoom};
        if (at && m.x < 0) { if (id == int(m.y)) { *at = s; best = id; } continue; }   // m.x < 0: where node m.y is
        const float r = NodeSize(D(id), id) * f.zoom * boost * .6f + 4, dx = m.x - s.x, dy = m.y - s.y, d = dx * dx + dy * dy;
        if (d < r * r && d < bd) { bd = d; best = id; bs = s; }
    }
    if (at && m.x >= 0 && best >= 0) *at = bs;
    Lend(-1, nullptr);
    return best;
}
// (the card at the panel's left edge, far from the node):. Placed as DrawTip places the 天赋树
// page's tip: beside the node on the side away from the middle; when that leaves the map, under it (over it near the bottom)
void YongyeUI::DrawMapTipLent(int h, const Build& b, int id, float x0, float y0, float x1, float y1, float a) {
    if (h < 0 || h >= kHeroCount || id < HeroFrom(h) || id >= HeroTo(h)) return;
    Lend(h, &b);
    if (Shown(id)) {
        const LentFit f = FitLent(h, x0, y0, x1, y1);
        const float mx = (x0 + x1) * .5f, my = (y0 + y1) * .5f;
        const ImVec2 p = BasePos(id), s{mx + (p.x - f.cam.x) * f.zoom, my + (p.y - f.cam.y) * f.zoom};
        const float r = NodeSize(D(id), id) * f.zoom * BoostAt(h, f.zoom) * .5f * 1.16f, cx = mx - f.cam.x * f.zoom;
        const float hh = DrawTipLent(id, -1, 0, 0, y1, a, false);   // as DrawTipLent scales it
        const float zk = std::max(1.f, std::min(TextScale(), (y1 - 20) / hh)), W = 380.f * zk, H = hh * zk;
        float x = s.x >= cx ? s.x + r + 18 : s.x - r - 18 - W, y = s.y - 24;
        if (x < x0 + 4 || x + W > x1 - 6) {
            x = s.x - W * .5f;
            y = s.y + r + 14;
            if (y + H > y1 - 4) y = s.y - r - 14 - H;
        }
        x = std::clamp(x, x0 + 4, std::max(x0 + 4, x1 - 6 - W));
        y = std::clamp(y, y0 + 4, std::max(y0 + 4, y1 - 4 - H));
        DrawTipLent(id, -1, x + W, y, y1, a, true);
    }
    Lend(-1, nullptr);
}

// ============================================================ a node's window
int YongyeUI::DetailAction(int id, std::string* label) const {
    if (id < 0 || IsLit(id)) return 0;
    if (Blocked(id)) { *label = "切换"; return 3; }
    const Def& d = D(id);
    char b[64];
    if (CanAdd(progress, heroView_, id) == Why::Ok) {
        if (V(id)) sprintf_s(b, "升级 · %d 点", d.cost);
        else if (d.cost) sprintf_s(b, "点亮 · %d 点", d.cost);
        else sprintf_s(b, "点亮");
        *label = b;
        return 1;
    }
    if (V(id)) { *label = "退回"; return 2; }
    if (CanAdd(progress, heroView_, id) == Why::Locked) {   // the way to it lights with it
        Progress t; int cost = 0;
        if (AddWay(progress, heroView_, id, t, cost) == Why::Ok) { sprintf_s(b, "点亮 · %d 点", cost); *label = b; return 1; }
    }
    return 0;
}
// a lit node's window also offers 退回 beside its 点亮 / 升一级
bool YongyeUI::DetailBack(int id) const {
    std::string lab;
    return id >= 0 && !IsLit(id) && V(id) && DetailAction(id, &lab) != 2;
}

void YongyeUI::DetailAct() {
    std::string lab;
    switch (DetailAction(flyTarget_, &lab)) {
    case 1: case 3: AddNode(flyTarget_); break;
    case 2: SubNode(flyTarget_); break;
    default: break;
    }
}

// ============================================================ 属性
// a window the emblem in the map's middle opens —
// the hero's eight stats at a level (◀ ▶, ← →, the wheel, or a click / drag on the bar of 30) with the 转职 in use (raised
// blue, lowered red); the 转职 card carries its own ◀ 等级 ▶. The game's rule: HeroStatusParam anchors lerped and
// truncated, the 转职 row lerped Lv1..12 and kept above 12, the sum not below 0; Lv26 / 30 = the relic overhaul's rows.
namespace {
int LerpTrunc(int a, int b, int lv, int la, int lb) { return lb == la ? b : int(float(a) + float(b - a) * float(lv - la) / float(lb - la)); }
}   // namespace

int YongyeUI::ClassNode() const {
    for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j)
        if (ChoiceIn(D(j)) && !strcmp(D(j).name, "能力倾向")) return j;
    return -1;
}
// 转职 is a pickSet, every option picked adds
uint64_t YongyeUI::ClassBits() const {
    const int id = ClassNode();
    return id >= 0 ? uint64_t(InUse(B(), id)) : 0;
}
const char* YongyeUI::ClassInUse() const {
    static char b[128];
    const int id = ClassNode();
    const uint64_t r = ClassBits();
    if (!r) return nullptr;
    b[0] = 0;
    const Choice* c = ChoiceIn(D(id));
    for (int k = 0; k < c->count; ++k)
        if ((r >> k) & 1) { if (b[0]) strcat_s(b, "、"); strcat_s(b, c->opts[k].name); }
    return b;
}
void YongyeUI::StatsAt(int lv, uint64_t cls, int out[8]) const {
    using namespace yongye_stats;
    const int h = std::clamp(heroView_, 0, 9);
    lv = std::clamp(lv, 1, yongye_stats::kLevelMax);
    int k = 0;
    while (k < kAnchors - 2 && lv > kAnchorLv[k + 1]) ++k;   // the two anchors around lv
    const ClassMod* m[16]{};
    int mn = 0;
    const int id = ClassNode();
    const Choice* c = id >= 0 ? ChoiceIn(D(id)) : nullptr;
    for (int o = 0; c && o < c->count && mn < 16; ++o) {
        if (!((cls >> o) & 1)) continue;
        for (int i = 0; i < kClassModCount; ++i) if (kClassMods[i].hero == h && !strcmp(kClassMods[i].opt, c->opts[o].name)) { m[mn++] = &kClassMods[i]; break; }
    }
    for (int s = 0; s < kStats; ++s) {
        int v = LerpTrunc(kHero[h][k][s], kHero[h][k + 1][s], lv, kAnchorLv[k], kAnchorLv[k + 1]);
        for (int i = 0; i < mn; ++i) v += LerpTrunc(m[i]->lv1[s], m[i]->lv12[s], std::min(lv, 12), 1, 12);
        out[s] = std::max(v, 0);
    }
}
bool YongyeUI::HubHit(ImVec2 m) const {
    if (!TreeTab() || RouteMode() || m.y < kMapY0 || m.y >= kMapY1) return false;
    const ImVec2 c = ToScreen(0, 0);
    const float r = std::max(kHub * zoom_, 18.f), dx = m.x - c.x, dy = m.y - c.y;
    return dx * dx + dy * dy < r * r;
}
void YongyeUI::SetStatLv(int lv) {
    lv = std::clamp(lv, 1, yongye_stats::kLevelMax);
    if (lv == statLv_) return;
    statLv_ = lv; statPop_ = 0;
    Emit(AbyssUiCue::Navigate);
}

bool YongyeUI::InputStats(const UiInput& in, ImVec2 m, ImVec2 mo, const FlyGeo& L, bool inside) {
    const float ax1 = L.x + L.w - kStPad - 6, ax0 = ax1 - kStStep, ay = L.y + kStLvY;
    const float bx0 = L.x + kStPad, bx1 = L.x + L.w - kStPad, by = L.y + kStBarY, cw = (bx1 - bx0) / float(yongye_stats::kLevelMax);
    auto at = [&](float px) { return 1 + int(std::floor((px - bx0) / cw)); };
    if (statDrag_) {   // a press on the bar drags the level until release
        if (!in.mouseHeld && !in.click) statDrag_ = false;
        else SetStatLv(at(m.x));
        statHot_ = 3;
        return true;
    }
    statHot_ = Hit(m, ax0 - 18, ay - 18, 36, 36) ? 1 : Hit(m, ax1 - 18, ay - 18, 36, 36) ? 2 : Hit(m, bx0 - 6, by - 12, bx1 - bx0 + 12, 24) ? 3 : 0;
    if (in.click) {
        if (statHot_ == 1) SetStatLv(statLv_ - 1);
        else if (statHot_ == 2) SetStatLv(statLv_ + 1);
        else if (statHot_ == 3) { statDrag_ = true; SetStatLv(at(m.x)); }
        else if (!inside && FlyOwnerHit(mo)) { CloseFly(); Emit(AbyssUiCue::Cancel); }   // the emblem again: it folds
        else if (!inside) { CloseFly(); return false; }
        return true;
    }
    if (inside && in.wheel) { SetStatLv(statLv_ + (in.wheel > 0 ? 1 : -1)); return true; }
    if (in.left || in.right) { SetStatLv(statLv_ + (in.right ? 1 : -1)); flyKeys_ = true; return true; }
    if (in.back || in.info) { CloseFly(); Emit(AbyssUiCue::Cancel); return true; }
    if (in.up || in.down) CloseFly();   // the keys move on: the window goes
    return inside;
}

void YongyeUI::DrawStats(float a) {
    using namespace yongye_stats;
    const FlyGeo L = FlyLayout();
    const float k = Ease(flyT_ / .14f), fa = k * a, x = L.x, y = L.y - (1 - k) * 8, w = L.w;
    const int hv = heroView_;
    {   // a thread from the emblem to the window
        const ImVec2 c = ToScreen(0, 0);
        const float r = kHub * zoom_ + 4, ex = c.x < x ? x : x + w * L.k, sx = c.x < x ? c.x + r : c.x - r, ey = std::clamp(c.y, y + 24 * L.k, y + (L.h - 24) * L.k);
        Line(sx, c.y, ex, ey, Tint(220, 200, 150, .55f * fa), 1.4f);
        Diamond(ex, ey, 4.5f, Tint(232, 212, 164, fa));
    }
    ScaleAt scaled(L.x, L.y, L.k);   // 字号
    MistPanel(x, y, w, L.h, fa, Rgb{170, 140, 255}, time_, 1.7f);
    char b[64];
    DrawIcon("M" + std::to_string(41600 + 10 * hv), x + kStPad + 26, y + kStLvY, 64, Tint(255, 255, 255, fa));
    Text(bold_, 28, x + kStPad + 68, y + 14, Alpha(C_TEXT, fa), "属性");
    const char* cls = ClassInUse();
    if (cls) sprintf_s(b, "%s · %s", kHeroes[hv].name, cls); else sprintf_s(b, "%s", kHeroes[hv].name);
    Text(body_, 19, x + kStPad + 68, y + 54, Alpha(C_DIM, fa), b);
    // 等级 ◀ 15 ▶
    const float ax1 = x + w - kStPad - 6, ax0 = ax1 - kStStep, ay = y + kStLvY, s = 6;
    const bool lo = statLv_ > 1, hi = statLv_ < yongye_stats::kLevelMax;
    const ImU32 c0 = Alpha(statHot_ == 1 && lo ? C_TEXT : lo ? C_DIM : Col({80, 76, 92}, 1), fa), c1 = Alpha(statHot_ == 2 && hi ? C_TEXT : hi ? C_DIM : Col({80, 76, 92}, 1), fa);
    g.dl->AddTriangleFilled(g.P(ax0 + s * .6f, ay - s), g.P(ax0 + s * .6f, ay + s), g.P(ax0 - s * .8f, ay), c0);
    g.dl->AddTriangleFilled(g.P(ax1 - s * .6f, ay - s), g.P(ax1 - s * .6f, ay + s), g.P(ax1 + s * .8f, ay), c1);
    sprintf_s(b, "%d", statLv_);
    TextMid(bold_, 26 * (1 + .2f * (1 - Ease(statPop_ / .2f))), (ax0 + ax1) * .5f, ay - 1, Alpha(C_TEXT, fa), b, .5f);
    TextMid(body_, 18, ax0 - 16, ay, Alpha(C_DIM, fa), "等级", 1);
    // the bar of 30, lit up to the level
    const float bx0 = x + kStPad, bx1 = x + w - kStPad, by = y + kStBarY, cw = (bx1 - bx0) / float(yongye_stats::kLevelMax);
    for (int l = 1; l <= yongye_stats::kLevelMax; ++l) {
        const float lx = bx0 + (l - 1) * cw;
        const bool cur = l == statLv_;
        const ImU32 c = l <= statLv_ ? (cur ? Tint(222, 206, 255, fa) : Tint(176, 142, 255, .85f * fa)) : Tint(120, 114, 140, .3f * fa);
        Rect(lx + 1, by - (cur ? 4.f : 3.f), lx + cw - 1, by + (cur ? 4.f : 3.f), c);
    }
    if (statHot_ == 3) Rect(bx0, by + 8, bx1, by + 9, Tint(176, 142, 255, .35f * fa));
    // the eight stats in the game's order
    int now[kStats], own[kStats];
    StatsAt(statLv_, ClassBits(), now);
    StatsAt(statLv_, 0, own);
    for (int i = 0; i < kStats; ++i) {
        const float ry = y + kStRowY + i * kStRowH, cy = ry + kStRowH * .5f;
        if (i) Img("MENU_In_Line_00", bx0 - 6, ry - 1, bx1 - bx0 + 12, 2, Tint(210, 210, 235, .22f * fa));
        const int d = now[i] - own[i];
        TextMid(body_, 20, bx0, cy, Alpha(Col({176, 170, 190}, 1), fa), kStatName[i]);
        sprintf_s(b, "%d", now[i]);
        TextMid(bold_, 22, bx1, cy, Alpha(d > 0 ? C_BLUE : d < 0 ? C_COST : C_TEXT, fa), b, 1);
    }
}

// the 转职 card: every stat at its own level (◀ ▶ beside 等级), the option against the one in use
float YongyeUI::DrawClassTable(int id, int opt, float x, float y, float w, float a, bool draw) {
    using namespace yongye_stats;
    constexpr float kHead = 40, kRow = 31;
    const float h = kHead + kStats * kRow;
    if (!draw) return h;
    const uint64_t now = ClassBits(), bit = 1ull << opt;   // this option's share, beside the others in use
    int before[kStats], after[kStats];
    StatsAt(statLv_, now & ~bit, before);
    StatsAt(statLv_, now | bit, after);
    char b[32];
    const float hy = y + 16, lw = TextW(bold_, 20, "等级"), ax0 = x + lw + 24, ax1 = ax0 + 64, s = 5.5f;
    TextMid(bold_, 20, x, hy, Alpha(C_GOLD, a), "等级");
    const bool lo = statLv_ > 1, hi = statLv_ < yongye_stats::kLevelMax;
    const ImU32 c0 = Alpha(clsHot_ == 1 && lo ? C_TEXT : lo ? C_DIM : Col({80, 76, 92}, 1), a), c1 = Alpha(clsHot_ == 2 && hi ? C_TEXT : hi ? C_DIM : Col({80, 76, 92}, 1), a);
    g.dl->AddTriangleFilled(g.P(ax0 + s * .6f, hy - s), g.P(ax0 + s * .6f, hy + s), g.P(ax0 - s * .8f, hy), c0);
    g.dl->AddTriangleFilled(g.P(ax1 - s * .6f, hy - s), g.P(ax1 - s * .6f, hy + s), g.P(ax1 + s * .8f, hy), c1);
    sprintf_s(b, "%d", statLv_);
    TextMid(bold_, 21 * (1 + .2f * (1 - Ease(statPop_ / .2f))), (ax0 + ax1) * .5f, hy - 1, Alpha(C_GOLD, a), b, .5f);
    clsStep_[0] = {ax0 - 16, hy - 16, 32, 32}; clsStep_[1] = {ax1 - 16, hy - 16, 32, 32};
    Rule(ax1 + 18, hy, x + w - ax1 - 18, .45f * a);
    float yy = y + kHead;
    for (int i = 0; i < kStats; ++i, yy += kRow) {
        if (i) Img("MENU_In_Line_00", x - 6, yy - 1, w + 12, 2, Tint(210, 210, 235, .3f * a));
        const float cy = yy + kRow * .5f;
        const int d = after[i] - before[i];
        TextMid(body_, 20, x, cy, Alpha(Col({170, 164, 190}, 1), a), kStatName[i]);
        sprintf_s(b, "%d", after[i]);
        TextMid(bold_, 21, x + w, cy, Alpha(d > 0 ? C_BLUE : d < 0 ? C_COST : Col({242, 236, 224}, 1), a), b, 1);
        if (!d) continue;
        const float ax = x + w - TextW(bold_, 21, b) - 16, k = 4.5f;   // before ▸ after
        g.dl->AddTriangleFilled(g.P(ax - k, cy - k), g.P(ax - k, cy + k), g.P(ax + k * .7f, cy), Alpha(C_DIM, a));
        sprintf_s(b, "%d", before[i]);
        TextMid(body_, 20, ax - 12, cy, Alpha(C_DIM, a), b, 1);
    }
    return h;
}

int YongyeUI::UnitCost(int id) const {
    const Choice* ch = ChoiceIn(D(id));
    if (!ch || !ch->count || IsPickRoot(id) || ch->kind == Pick::Borrow) return 0;
    int unit = 0;
    for (int k = 0; k < ch->count; ++k) {
        const int c = ch->opts[k].cost;
        if (!c && k == 0) continue;   // the hero's own (free) one: 槌, 力信
        if (!unit) unit = c;
        if (!c || c != unit) return 0;
    }
    return unit;
}

// ============================================================ drawing: the list left of the map
int YongyeUI::PanelCount() const {
    int n = 0;
    for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j) n += InPanel(j);
    return n;
}
int YongyeUI::PanelNode(int k) const {
    for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j) if (InPanel(j) && k-- == 0) return j;
    return -1;
}
int YongyeUI::PanelIndex(int id) const {
    if (id < 0 || !InPanel(id) || kSlotHero[id] != heroView_) return -1;
    int k = 0;
    for (int j = HeroFrom(heroView_); j < id; ++j) k += InPanel(j);
    return k;
}
float YongyeUI::DirRowY(int k) const { return kDirHeadY + kDirBtnH + 16 + k * kDirH; }   // rows of the 方向 menu
float YongyeUI::PanelRowY(int k) const { return DirRowY(kDirCount[heroView_]) + (kDirCount[heroView_] ? 14.f : 0.f) + 40 + k * kKitRowH; }
int YongyeUI::DirHeld(int k) const {
    int t = 0;
    for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j) if ((kDirMask[j] >> k) & 1) t += progress.Held(heroView_, j);
    return t;
}
int YongyeUI::DirTotal(int k) const {
    int t = 0;
    for (int j = HeroFrom(heroView_); j < HeroTo(heroView_); ++j)
        if (((kDirMask[j] >> k) & 1) && !IsLit(j) && !ChoiceIn(D(j))) t += D(j).cost * D(j).ranks;
    return t;
}
float YongyeUI::DirDim(int id) const {
    const int k = sideDir_ >= 0 ? sideDir_ : dirPin_;
    if (kTalentPage || k < 0 || kSlots[id].par[0] < 0) return 1.f;   // roots stay: the paths start there
    return ((kDirMask[id] >> k) & 1) ? 1.f : .2f;
}

// no list column. The directions sit behind the 方向 button (under the
// points); its menu: hover a row = the map shows only it, click = pin it (+ its window), again = unpin. The pin outlives
// the menu and the window and the button names it; a right click on the button unpins. True = the mouse is on them.
bool YongyeUI::InputSide(const UiInput& in, ImVec2 m) {
    const int nd = kTalentPage ? 0 : kDirCount[heroView_];
    dirBtnHot_ = false;
    if (!nd) { dirMenu_ = false; return false; }
    if (dirMenu_ && in.back) { dirMenu_ = false; Emit(AbyssUiCue::Cancel); return true; }
    if (Hit(m, kSideX - 8, kDirHeadY, kSideW + 16, kDirBtnH)) {
        dirBtnHot_ = true;
        if (in.click) {
            dirMenu_ = !dirMenu_; dirMenuT_ = 0;
            if (!dirMenu_ && fly_ == kFlyDir) CloseFly();
            Emit(dirMenu_ ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
        } else if (in.reset && dirPin_ >= 0) { dirPin_ = -1; if (fly_ == kFlyDir) CloseFly(); Emit(AbyssUiCue::Cancel); }
        return true;
    }
    if (!dirMenu_) return false;
    if (Hit(m, kSideX - 12, DirRowY(0) - 12, kSideW + 24, nd * kDirH + 18)) {
        for (int k = 0; k < nd; ++k) {
            if (!Hit(m, kSideX - 8, DirRowY(k) - 4, kSideW + 16, kDirH - 4)) continue;
            if (tipDir_ != k) { tipDir_ = k; tipT_ = 0; if (in.mouseMoved) Emit(AbyssUiCue::Navigate); }
            sideDir_ = k;
            if (in.click) {
                if (dirPin_ == k) { dirPin_ = -1; if (fly_ == kFlyDir) CloseFly(); Emit(AbyssUiCue::Cancel); }
                else { dirPin_ = k; OpenFly(kFlyDir, k, false); Emit(AbyssUiCue::Confirm); }
            }
        }
        return true;
    }
    if (in.click) dirMenu_ = false;   // a click elsewhere folds the menu and goes on to the map
    return false;
}

void YongyeUI::DrawSide(float a) {
    const int hv = heroView_;
    char b[160];
    {   // the points left
        const int free = progress.Free(hv);
        const float pop = 1 + .25f * (1 - Ease(litT_ / .25f)), x0 = kSideX, y0 = kPtsY;
        Img("ETERNAL_LIGHT_WASH", x0 - 24, y0 - 30, 330, 60, Tint(185, 145, 255, .16f * a));
        TextMid(body_, 20, x0, y0, Alpha(C_DIM, a), "剩余点数");
        sprintf_s(b, "%d", free);
        const float nx = x0 + TextW(body_, 20, "剩余点数") + 14;
        TextMid(bold_, 34 * pop, nx, y0 - 2, Alpha(free > 0 ? C_ABYSS : C_DIM, a), b);
        sprintf_s(b, "/ %d", progress.Level());
        TextMid(body_, 20, nx + 8 + TextW(bold_, 34, std::to_string(free).c_str()), y0, Alpha(C_DIM, a), b);
    }
    auto head = [&](float y, const char* name, const char* sub) {
        Text(bold_, 22, kSideX, y, Alpha(C_TEXT, .92f * a), name);
        if (*sub) TextMid(body_, 18, kSideX + kSideW, y + 13, Alpha(C_DIM, .85f * a), sub, 1);
        Rule(kSideX, y + 32, kSideW, .55f * a);
    };
    const int cardNode = hover_ >= 0 ? hover_ : tipKeys_ ? nodeFocus_ : -1;
    const uint8_t cardDirs = cardNode >= 0 && OnScreen(cardNode) ? kDirMask[cardNode] : 0;
    if (const int nd = kDirCount[hv]) {   // the 方向 button; its menu drops below it
        const float bx = kSideX - 8, by = kDirHeadY, bw = kSideW + 16, bh = kDirBtnH, cy = by + bh * .5f;
        const bool pinned = dirPin_ >= 0 && dirPin_ < nd, hotBtn = dirBtnHot_ || dirMenu_;
        const Rgb pt = pinned ? kDirTint[dirPin_] : Rgb{170, 140, 255};
        Img("MENU_In_bg_31", bx, by, bw, bh, Tint(255, 255, 255, .75f * a));
        if (hotBtn || pinned) Img("MENU_In_Cursor_21", bx - 26, by - 14, bw + 52, bh + 28, Col(Mix({255, 255, 255}, pt, .3f), (hotBtn ? .85f : .5f) * a));
        TextMid(bold_, 21, kSideX + 4, cy, Alpha(C_TEXT, a), "方向");
        const float ax = bx + bw - 16, s = 5;   // the chevron: down while shut, up while open
        if (dirMenu_) g.dl->AddTriangleFilled(g.P(ax - s, cy + s * .5f), g.P(ax + s, cy + s * .5f), g.P(ax, cy - s * .6f), Alpha(C_TEXT, .8f * a));
        else g.dl->AddTriangleFilled(g.P(ax - s, cy - s * .5f), g.P(ax + s, cy - s * .5f), g.P(ax, cy + s * .6f), Alpha(C_DIM, .9f * a));
        if (pinned) {
            sprintf_s(b, "只看 %s · %d / %d 点", kDirs[hv][dirPin_].name, DirHeld(dirPin_), DirTotal(dirPin_));
            TextMid(body_, 19, ax - 16, cy, Col(Mix(pt, {255, 250, 240}, .45f), a), b, 1);
        } else TextMid(body_, 19, ax - 16, cy, Alpha(C_DIM, a), "全部", 1);   // no how-to line while open
        if (dirMenu_) {
            const float ka = Ease(dirMenuT_ / .14f), ma = ka * a, drop = (1 - ka) * 8;
            MistPanel(bx, DirRowY(0) - 12 - drop, bw, nd * kDirH + 14, ma, {170, 140, 255}, time_, .9f);
            for (int k = 0; k < nd; ++k) {
                const float y = DirRowY(k) - drop, rh = kDirH - 6;
                const Rgb t = kDirTint[k];
                const bool hot = sideDir_ == k, pin = dirPin_ == k, lit = (cardDirs >> k) & 1;
                if (pin || lit) g.dl->AddRectFilledMultiColor(g.P(kSideX - 6, y), g.P(kSideX + kSideW * .7f, y + rh), Col(t, (pin ? .2f : .1f) * ma),
                                                              Col(t, 0), Col(t, 0), Col(t, (pin ? .2f : .1f) * ma));
                if (hot) Img("MENU_In_Cursor_21", kSideX - 34, y - 16, kSideW + 70, rh + 32, Tint(255, 255, 255, .85f * ma));
                if (pin) Rect(kSideX - 6, y + 4, kSideX - 3, y + rh - 4, Col(t, ma));
                const int held = DirHeld(k), total = DirTotal(k);
                Diamond(kSideX + 12, y + 15, held ? 6.5f : 5.f, Col(held ? t : Mix(t, {90, 86, 110}, .6f), ma));
                TextMid(bold_, 21, kSideX + 28, y + 15, Col(held || hot || pin ? Mix(t, {255, 250, 240}, .55f) : Mix(t, {200, 196, 186}, .6f), ma), kDirs[hv][k].name);
                if (total) {
                    sprintf_s(b, "%d / %d 点", held, total);
                    TextMid(body_, 18, kSideX + kSideW, y + 15, Alpha(held ? C_TEXT : C_DIM, .9f * ma), b, 1);
                    const float px = kSideX + 28, pw = kSideW - 28, py = y + 31;
                    Rect(px, py, px + pw, py + 3, Tint(255, 255, 255, .07f * ma));
                    if (held) Rect(px, py, px + pw * std::min(1.f, float(held) / total), py + 3, Col(t, .85f * ma));
                }
            }
        }
    }
    if (const int n = PanelCount()) {
        head(PanelRowY(0) - 40, "出击配装", "不消耗点数");
        for (int k = 0; k < n; ++k) {
            const int id = PanelNode(k);
            const float y = PanelRowY(k), cy = y + kKitRowH * .5f;
            const bool hot = hover_ == id || (fly_ == kFlyChoice && flyTarget_ == id) || (tipKeys_ && nodeFocus_ == id);
            if (hot) Cursor(kSideX - 8, y, kSideW + 16, kKitRowH, Tint(170, 140, 255, .75f * a), 30);
            const Def& d = D(id);
            const Choice* ch = ChoiceIn(d);
            Diamond(kSideX + 10, cy, V(id) ? 5.5f : 4.f, V(id) ? Alpha(C_GOLD, a) : Tint(120, 114, 140, .8f * a));
            TextMid(body_, 20, kSideX + 26, cy, Alpha(V(id) || hot ? C_TEXT : Col({200, 196, 210}, 1), a), d.name);
            std::string val = "未选";
            ImU32 vc = Col({120, 116, 140}, 1);
            if (ch && V(id)) {
                const int cnt = Popcount(V(id));
                val = cnt == 1 ? ch->opts[LowBit(V(id))].name : std::to_string(cnt) + " 项";
                vc = C_GOLD;
            } else if (ch && ch->count && strstr(ch->opts[0].effect, "默认")) { val = std::string(ch->opts[0].name) + "（默认）"; vc = C_DIM; }
            const float vx = kSideX + 26 + TextW(body_, 20, d.name) + 16;
            TextMid(body_, 19, kSideX + kSideW, cy, Alpha(vc, a), Clip(body_, 19, val.c_str(), kSideX + kSideW - vx).c_str(), 1);
        }
    }
}

// ============================================================ 英雄天赋: a hero's directions instead of the round map
//a list on the left (points, each direction, 不分方向,
// 出击配装); the chosen entry's talents as three small top-down trees (技艺 | 绝招 | 能力), every name written; the card
// on the right says how the direction plays until a node is under the mouse. Nothing opens on hover, nothing pans.
namespace {
constexpr int kBoardCols = 3;
constexpr int kColBranch[kBoardCols] = {1, 0, 2};   // 技艺 | 绝招 | 能力
bool InRoute(int id, int k) { return kSlots[id].par[0] >= 0 && !InPanel(id) && kSlots[id].arm < 3 && ((kDirMask[id] >> k) & 1); }
int DepthIn(int id, int k) {   // 1 right under the branch's root; a parent inside the direction puts it one row lower
    int d = 1;
    for (int p : kSlots[id].par) {
        if (p < 0) break;
        if (InRoute(p, k) && kSlots[p].arm == kSlots[id].arm) d = std::max(d, DepthIn(p, k) + 1);
    }
    return d;
}
}

float YongyeUI::RouteRowY(int k) const { return kRouteY + k * kRouteH + (k >= RouteKit() ? kKitGap : 0.f); }
float YongyeUI::KitRowY(int k) const { return kKitY + k * kKitH; }

int YongyeUI::DefaultRoute() const {   // the direction holding the most points (the first one on a fresh page)
    int best = 0, most = 0;
    for (int k = 0; k < RouteKit(); ++k) if (const int h = DirHeld(k); h > most) { most = h; best = k; }
    return best;
}

void YongyeUI::SetRoute(int k) {
    k = std::clamp(k, 0, RouteKit());
    if (k == route_) return;
    route_ = k; hover_ = nodeFocus_ = -1; tipT_ = 0;
    CloseFly();
    Emit(AbyssUiCue::Navigate);
}

int YongyeUI::BranchRoot(int br) const {
    const int hv = heroView_;
    if (br == 1 && kFormRoot[hv] >= 0) return kFormRoot[hv];
    if (br == 0) return kUltRoot[hv];
    for (int id = HeroFrom(hv); id < HeroTo(hv); ++id) if (kSlots[id].arm == br && kSlots[id].par[0] < 0 && !InPanel(id)) return id;
    return -1;
}

// Each column as wide as its widest row in any direction (two nodes at least), so the trees keep their places when
// the direction changes.
void YongyeUI::ColumnSpan(int c, float* x0, float* x1) const {
    const int hv = heroView_;
    if (colHero_ != hv) {
        colHero_ = hv;
        for (int q = 0; q < kBoardCols; ++q) {
            int most = 2;
            for (int k = 0; k < kDirCount[hv]; ++k)
                for (int dep = 1; dep <= 8; ++dep) {
                    int n = 0;
                    for (int id = HeroFrom(hv); id < HeroTo(hv); ++id) n += kSlots[id].arm == kColBranch[q] && InRoute(id, k) && DepthIn(id, k) == dep;
                    most = std::max(most, n);
                }
            colW_[q] = float(most);
        }
    }
    const float sum = colW_[0] + colW_[1] + colW_[2], W = kBoardX1 - kBoardX0;
    float x = kBoardX0;
    for (int q = 0; q < c; ++q) x += W * colW_[q] / sum;
    *x0 = x; *x1 = x + W * colW_[c] / sum;
}

// The roots on top of their columns; below them one row per depth. A row spreads around the mean of where its nodes
// want to sit (under their parents) and stays inside its column.
int YongyeUI::BoardItems(BoardItem* out) const {
    const int hv = heroView_, k = route_;
    if (!RouteMode() || k < 0 || k >= RouteKit()) return 0;
    int n = 0, deepest = 1;
    for (int id = HeroFrom(hv); id < HeroTo(hv); ++id) if (InRoute(id, k)) deepest = std::max(deepest, DepthIn(id, k));
    const float gap = deepest > 3 ? std::min(kRowGap, (kBoardY1 - 70 - kRow1Y) / (deepest - 1)) : kRowGap;
    for (int c = 0; c < kBoardCols; ++c) {
        const int br = kColBranch[c], first = n;
        float x0, x1;
        ColumnSpan(c, &x0, &x1);
        const float cx = (x0 + x1) * .5f;
        if (const int root = BranchRoot(br); root >= 0) out[n++] = {root, cx, kRootY, 68, c, 0};
        for (int dep = 1; dep <= deepest; ++dep) {
            int ids[16]; float want[16]; int m = 0;
            for (int id = HeroFrom(hv); id < HeroTo(hv) && m < 16; ++id) {
                if (kSlots[id].arm != br || !InRoute(id, k) || DepthIn(id, k) != dep) continue;
                float sx = 0; int np = 0;
                for (int p : kSlots[id].par) {
                    if (p < 0) break;
                    for (int q = first; q < n; ++q) if (out[q].id == p) { sx += out[q].x; ++np; }
                }
                ids[m] = id; want[m] = np ? sx / np : cx; ++m;
            }
            if (!m) continue;
            for (int i = 1; i < m; ++i)   // by where they want to sit; equals keep the data order
                for (int j = i; j > 0 && want[j] < want[j - 1] - .5f; --j) { std::swap(want[j], want[j - 1]); std::swap(ids[j], ids[j - 1]); }
            float mean = 0;
            for (int i = 0; i < m; ++i) mean += want[i];
            mean /= m;
            const float slot = std::min(kSlotW, (x1 - x0 - 12) / m);
            const float left = std::clamp(mean - slot * (m - 1) * .5f, x0 + 6 + slot * .5f, x1 - 6 - slot * .5f - slot * (m - 1));
            for (int i = 0; i < m && n < kBoardMax; ++i)
                out[n++] = {ids[i], left + slot * i, kRow1Y + (dep - 1) * gap, BigKind(D(ids[i])) ? 64.f : 54.f, c, dep};
        }
    }
    return n;
}

bool YongyeUI::BoardPos(int id, ImVec2* at, float* size) const {
    BoardItem it[kBoardMax];
    const int n = BoardItems(it);
    for (int i = 0; i < n; ++i) if (it[i].id == id) { *at = {it[i].x, it[i].y}; *size = it[i].size; return true; }
    return false;
}

int YongyeUI::FormWanted() const {
    const int hv = heroView_;
    if (kFormRoot[hv] < 0 || route_ < 0 || route_ >= RouteKit()) return -1;
    int votes[32]{};
    bool any = false;
    for (int id = HeroFrom(hv); id < HeroTo(hv); ++id) {
        if (!InRoute(id, route_) || !kFormNeed[id] || FormOk(B(), id)) continue;
        any = true;
        for (int f = 0; f < 32; ++f) votes[f] += (kFormNeed[id] >> f) & 1;
    }
    if (!any) return -1;
    int best = 0;
    for (int f = 1; f < 32; ++f) if (votes[f] > votes[best]) best = f;
    return best;
}

bool YongyeUI::FormChip(float* x, float* y, float* w, float* h, std::string* text) const {
    const int f = FormWanted();
    if (f < 0) return false;
    int c = 0;
    while (c < kBoardCols - 1 && kColBranch[c] != 1) ++c;
    float x0, x1;
    ColumnSpan(c, &x0, &x1);
    *text = std::string("切换为「") + PickOpt(kFormRoot[heroView_], f).name + "」";
    *w = TextW(body_, 19, text->c_str()) + 40; *h = 36;
    *x = (x0 + x1) * .5f - *w * .5f; *y = kRootY + 66;
    return true;
}

void YongyeUI::ChangePick(int id, int to) {
    const int h = heroView_, now = B().Pick(id);
    if (to == now) { Toast("使用中"); return; }
    const Build before = B();
    Choose(progress, h, id, to);
    const int back = std::max(BuildSpent(h, before) - BuildSpent(h, B()), 0);
    char b[200];
    if (back) sprintf_s(b, "%s已切换为「%s」 · 退回 %d 点", PickNoun(id), PickOpt(id, to).name, back);
    else sprintf_s(b, "%s已切换为「%s」", PickNoun(id), PickOpt(id, to).name);
    Toast(b);
    litId_ = id; litT_ = 0; flyFx_ = 0; flyFxRow_ = to; Save();
    Emit(to == 0 ? AbyssUiCue::Cancel : AbyssUiCue::Confirm);
}

void YongyeUI::InputRoute(const UiInput& in, ImVec2 m) {
    const int hv = heroView_, kit = RouteKit();
    if (route_ < 0 || route_ > kit) route_ = DefaultRoute();
    const int hoverBefore = hover_;
    hover_ = routeHover_ = -1;
    for (int k = 0; k <= kit; ++k) if (Hit(m, kRouteX - 10, RouteRowY(k), kRouteW + 20, kRouteH - 8)) routeHover_ = k;
    BoardItem it[kBoardMax];
    const int n = BoardItems(it);
    if (routeHover_ < 0) {
        if (route_ == kit) {
            for (int r = 0, rows = PanelCount(); r < rows; ++r) if (Hit(m, kBoardX0, KitRowY(r), kKitW, kKitH - 6)) hover_ = PanelNode(r);
        } else {
            float best = 1e9f;
            for (int i = 0; i < n; ++i) {
                const float dx = m.x - it[i].x, dy = m.y - it[i].y, d = dx * dx + dy * dy, r = std::max(it[i].size * .62f, 30.f);
                if (d < r * r && d < best) { best = d; hover_ = it[i].id; }
            }
        }
    }
    if (hover_ != hoverBefore && hover_ >= 0) tipT_ = 0;
    if (in.mouseMoved) tipKeys_ = false;
    if (in.mouseMoved && hover_ >= 0 && hover_ != nodeFocus_) { nodeFocus_ = hover_; listKeys_ = false; Emit(AbyssUiCue::Navigate); }
    if (in.click) {
        float cx, cy, cw, ch;
        std::string chip;
        if (routeHover_ >= 0) { SetRoute(routeHover_); return; }
        if (FormChip(&cx, &cy, &cw, &ch, &chip) && Hit(m, cx, cy, cw, ch)) { ChangePick(kFormRoot[hv], FormWanted()); return; }
        if (hover_ >= 0) {
            nodeFocus_ = hover_;
            if (ChoiceIn(D(hover_)) && !Blocked(hover_) && (Reachable(B(), hover_) || V(hover_))) OpenFly(kFlyChoice, hover_, false);
            else AddNode(hover_);
        }
    }
    // keys / pad: along the list, then onto the trees (spatial moves); left past the trees goes back to the list
    const int dx = int(in.right) - int(in.left), dy = int(in.down) - int(in.up);
    if (dx || dy) tipKeys_ = true;
    bool onBoard = !listKeys_ && nodeFocus_ >= 0;
    if (onBoard) {
        bool found = route_ == kit ? PanelIndex(nodeFocus_) >= 0 : false;
        for (int i = 0; i < n; ++i) found |= it[i].id == nodeFocus_;
        if (!found) { nodeFocus_ = -1; onBoard = false; }
    }
    if (!onBoard) {
        if (dy) SetRoute(route_ + dy);
        if (dx > 0 || in.confirm) {
            listKeys_ = false;
            nodeFocus_ = route_ == kit ? PanelNode(0) : n ? it[0].id : -1;
            if (nodeFocus_ >= 0) { Emit(AbyssUiCue::Navigate); tipT_ = 0; }
        }
    } else if (dx || dy) {
        const int prev = nodeFocus_;
        if (route_ == kit) {
            if (dy) nodeFocus_ = PanelNode(std::clamp(PanelIndex(nodeFocus_) + dy, 0, PanelCount() - 1));
            else if (dx < 0) listKeys_ = true;
        } else {
            ImVec2 c{0, 0};
            for (int i = 0; i < n; ++i) if (it[i].id == nodeFocus_) c = {it[i].x, it[i].y};
            int pick = -1; float score = 1e9f;
            for (int i = 0; i < n; ++i) {
                if (it[i].id == nodeFocus_) continue;
                const float vx = it[i].x - c.x, vy = it[i].y - c.y, len = std::sqrt(vx * vx + vy * vy);
                const float cosA = (vx * dx + vy * dy) / (len * std::sqrt(float(dx * dx + dy * dy)));
                if (cosA < .5f) continue;
                const float s = len * (2.4f - cosA);
                if (s < score) { score = s; pick = it[i].id; }
            }
            if (pick >= 0) nodeFocus_ = pick;
            else if (dx < 0) listKeys_ = true;
        }
        if (nodeFocus_ != prev || listKeys_) { Emit(AbyssUiCue::Navigate); tipT_ = 0; }
    } else if (in.confirm) AddNode(nodeFocus_);
    if (in.reset) { const int t = hover_ >= 0 ? hover_ : onBoard && tipKeys_ ? nodeFocus_ : -1; if (t >= 0) SubNode(t); }
    else if (in.rclick && hover_ >= 0) SubNode(hover_);
    if (in.back) {
        if (onBoard && tipKeys_) { listKeys_ = true; Emit(AbyssUiCue::Cancel); }
        else { Emit(AbyssUiCue::Cancel); Close(); }
    }
}

void YongyeUI::DrawRoute(float a) {
    const int hv = heroView_, kit = RouteKit();
    if (route_ < 0 || route_ > kit) route_ = DefaultRoute();
    const float ea = a * Ease(heroT_ / .3f);
    char b[160];
    {   // the points left
        const int free = progress.Free(hv);
        const float pop = 1 + .25f * (1 - Ease(litT_ / .25f)), x0 = kRouteX, y0 = 252;
        Img("ETERNAL_LIGHT_WASH", x0 - 24, y0 - 30, 330, 60, Tint(185, 145, 255, .16f * a));
        TextMid(body_, 20, x0, y0, Alpha(C_DIM, a), "剩余点数");
        sprintf_s(b, "%d", free);
        const float nx = x0 + TextW(body_, 20, "剩余点数") + 14;
        TextMid(bold_, 34 * pop, nx, y0 - 2, Alpha(free > 0 ? C_ABYSS : C_DIM, a), b);
        sprintf_s(b, "/ %d", progress.Level());
        TextMid(body_, 20, nx + 8 + TextW(bold_, 34, std::to_string(free).c_str()), y0, Alpha(C_DIM, a), b);
    }
    // the list: each direction with its points, 不分方向, then 出击配装
    for (int k = 0; k <= kit; ++k) {
        const float y = RouteRowY(k), rh = kRouteH - 10, cy = y + 22;
        const bool sel = route_ == k, hot = routeHover_ == k, keyed = tipKeys_ && listKeys_ && sel;
        const Rgb t = k < kit ? kDirTint[k] : Rgb{204, 176, 112};
        if (k == kit) Rule(kRouteX, y - kKitGap * .5f - 4, kRouteW, .4f * a);
        if (sel) {
            g.dl->AddRectFilledMultiColor(g.P(kRouteX - 8, y), g.P(kRouteX + kRouteW + 8, y + rh), Col(t, .2f * a), Col(t, .02f * a),
                                          Col(t, .02f * a), Col(t, .2f * a));
            Rect(kRouteX - 8, y + 6, kRouteX - 4, y + rh - 6, Col(t, a));
        }
        if (hot || keyed) Cursor(kRouteX - 10, y - 2, kRouteW + 20, rh + 4, Tint(170, 140, 255, (keyed ? .9f : .6f) * a), 30);
        if (k < kit) {
            const int held = DirHeld(k), total = DirTotal(k);
            Diamond(kRouteX + 12, cy, held ? 7.f : 5.5f, Col(held ? t : Mix(t, {90, 86, 110}, .55f), a));
            TextMid(bold_, 23, kRouteX + 30, cy, Col(sel || held || hot ? Mix(t, {255, 250, 240}, .5f) : Mix(t, {200, 196, 186}, .6f), a), kDirs[hv][k].name);
            sprintf_s(b, "%d / %d", held, total);
            TextMid(body_, 19, kRouteX + kRouteW, cy, Alpha(held ? C_TEXT : C_DIM, .9f * a), b, 1);
            const float bx = kRouteX + 30, bw = kRouteW - 30, by = y + 44;
            Rect(bx, by, bx + bw, by + 3, Tint(255, 255, 255, .07f * a));
            if (held && total) Rect(bx, by, bx + bw * std::min(1.f, float(held) / total), by + 3, Col(t, .85f * a));
        } else {
            int picked = 0;
            for (int r = 0, rows = PanelCount(); r < rows; ++r) picked += V(PanelNode(r)) != 0;
            Diamond(kRouteX + 12, cy, picked ? 7.f : 5.5f, Col(picked ? t : Mix(t, {90, 86, 110}, .55f), a));
            TextMid(bold_, 23, kRouteX + 30, cy, Col(sel || hot ? Mix(t, {255, 250, 240}, .5f) : Mix(t, {200, 196, 186}, .6f), a), "出击配装");
            if (picked) sprintf_s(b, "已选择 %d 项", picked); else sprintf_s(b, "不消耗点数");
            TextMid(body_, 19, kRouteX + kRouteW, cy, Alpha(C_DIM, .9f * a), b, 1);
        }
    }
    if (route_ == kit) {   // 出击配装: one row each, a click opens its picker beside it
        for (int r = 0, rows = PanelCount(); r < rows; ++r) {
            const int id = PanelNode(r);
            const float y = KitRowY(r), rh = kKitH - 6, cy = y + rh * .5f;
            const bool hot = hover_ == id || (fly_ == kFlyChoice && flyTarget_ == id) || (tipKeys_ && !listKeys_ && nodeFocus_ == id);
            Rect(kBoardX0, y, kBoardX0 + kKitW, y + rh, Tint(255, 255, 255, .03f * ea));
            if (hot) Cursor(kBoardX0 - 4, y - 2, kKitW + 8, rh + 4, Tint(170, 140, 255, .8f * ea), 30);
            const Def& d = D(id);
            const Choice* ch = ChoiceIn(d);
            Diamond(kBoardX0 + 26, cy, V(id) ? 6.f : 4.5f, V(id) ? Alpha(C_GOLD, ea) : Tint(120, 114, 140, .8f * ea));
            TextMid(body_, 22, kBoardX0 + 48, cy, Alpha(V(id) || hot ? C_TEXT : Col({200, 196, 210}, 1), ea), d.name);
            std::string val = "未选";
            ImU32 vc = Col({120, 116, 140}, 1);
            if (ch && V(id)) {
                const int cnt = Popcount(V(id));
                val = cnt == 1 ? ch->opts[LowBit(V(id))].name : std::to_string(cnt) + " 项";
                vc = C_GOLD;
            } else if (ch && ch->count && strstr(ch->opts[0].effect, "默认")) { val = std::string(ch->opts[0].name) + "（默认）"; vc = C_DIM; }
            const float vx = kBoardX0 + 48 + TextW(body_, 22, d.name) + 20;
            TextMid(body_, 20, kBoardX0 + kKitW - 18, cy, Alpha(vc, ea), Clip(body_, 20, val.c_str(), kBoardX0 + kKitW - 18 - vx).c_str(), 1);
        }
        return;
    }
    BoardItem it[kBoardMax];
    const int n = BoardItems(it);
    // faint lines between the three trees
    for (int c = 1; c < kBoardCols; ++c) {
        float x0, x1;
        ColumnSpan(c, &x0, &x1);
        g.dl->AddRectFilledMultiColor(g.P(x0, 250), g.P(x0 + 1, kBoardY1), Tint(255, 255, 255, 0), Tint(255, 255, 255, 0),
                                      Tint(255, 255, 255, .07f * ea), Tint(255, 255, 255, .07f * ea));
    }
    // edges: down from under the parent's name, across just above the child, down into it. Faint first, lit last.
    auto stroke = [&](const ImVec2* pts, int np, int state, Rgb t) {
        ImVec2 q[8];
        for (int k = 0; k < np; ++k) q[k] = g.P(pts[k].x, pts[k].y);
        auto draw = [&](ImU32 col, float w) { g.dl->AddPolyline(q, np, col, 0, w * g.s); };
        if (state == 2) { draw(Col(Mix(t, {176, 142, 255}, .5f), .22f * ea), 7); draw(Col(Mix(t, {236, 226, 255}, .6f), .95f * ea), 2); }
        else if (state == 1) draw(Tint(214, 190, 132, .55f * ea), 1.6f);
        else draw(Col(Mix(t, {130, 122, 176}, .7f), .3f * ea), 1.2f);
    };
    for (int pass = 0; pass < 3; ++pass)
        for (int i = 0; i < n; ++i) {
            if (!it[i].depth) continue;
            const int id = it[i].id;
            for (int p : kSlots[id].par) {
                if (p < 0) break;
                for (int q = 0; q < n; ++q) {
                    if (it[q].id != p || it[q].col != it[i].col) continue;
                    const bool on = V(p) || IsLit(p) || IsDefaultPick(p);
                    const int st = !on || !FormOk(B(), id) ? 0 : V(id) ? 2 : 1;
                    if (st != pass) continue;
                    const float sy = it[q].depth ? it[q].y + it[q].size * .5f + 34 : kRootY + 108;
                    const float ty = it[i].y - it[i].size * .5f - 2, by = ty - 24;
                    if (sy >= by) continue;
                    const ImVec2 pts[4] = {{it[q].x, sy}, {it[q].x, by}, {it[i].x, by}, {it[i].x, ty}};
                    stroke(pts, 4, st, kBranchTint[kSlots[id].arm]);
                }
            }
        }
    // nodes with their names; the roots carry the column's title (and the 技艺 a direction needs)
    for (int i = 0; i < n; ++i) {
        const int id = it[i].id;
        const bool focus = hover_ == id || (tipKeys_ && !listKeys_ && nodeFocus_ == id) || (fly_ == kFlyChoice && flyTarget_ == id);
        DrawNode(id, it[i].x, it[i].y, it[i].size, ea, focus);
        if (it[i].depth) {
            const Def& d = D(id);
            const int st = NodeState(id);
            ImFont* f = BigKind(d) ? bold_ : body_;
            char rk[16] = "";
            if (d.ranks > 1 && !ChoiceIn(d)) sprintf_s(rk, " %d/%d", int(V(id)), d.ranks);
            const float nw = TextW(f, 19, d.name), rw = *rk ? TextW(body_, 17, rk) : 0.f, ty = it[i].y + it[i].size * .5f + 17;
            const float lx = it[i].x - (nw + rw) * .5f;
            const ImU32 nc = st >= 2 ? C_TEXT : st == 1 ? (Affordable(id) ? Col({236, 214, 160}, 1) : Col({196, 192, 206}, 1)) : C_DIM;
            TextMid(f, 19, lx, ty, Alpha(nc, (st == 0 ? .75f : 1.f) * ea), d.name);
            if (*rk) TextMid(body_, 17, lx + nw, ty, Alpha(V(id) ? C_ABYSS : C_DIM, ea), rk);
            continue;
        }
        const int br = kSlots[id].arm;
        std::string title = std::string(kBranchNames[br]) + " · " + (IsPickRoot(id) ? PickNow(id).name : D(id).name);
        TextMid(bold_, 23, it[i].x, kRootY + 50, Col(Mix(kBranchTint[br], {255, 250, 240}, .55f), ea), title.c_str(), .5f);
        float cx, cy, cw, chh;
        std::string chip;
        if (br == 1 && FormChip(&cx, &cy, &cw, &chh, &chip)) {
            const bool on = Hit(mouse_, cx, cy, cw, chh);
            Plate(cx, cy, cw, chh, ea);
            if (on) Cursor(cx - 3, cy - 3, cw + 6, chh + 6, Tint(170, 140, 255, .8f * ea), 40);
            TextMid(body_, 19, cx + cw * .5f, cy + chh * .5f, Alpha(on ? C_TEXT : C_GOLD, ea), chip.c_str(), .5f);
        }
    }
}

// ============================================================ drawing: the flyout
void YongyeUI::DrawFly(float a) {
    if (fly_ == kFlyNone || !FlyRows()) return;
    if (fly_ != kFlyPreset && !TreeTab()) return;
    if (fly_ == kFlyStats) { DrawStats(a); return; }   // r64b
    if (fly_ == kFlyDetail || fly_ == kFlyDir) {   // r14: a window beside its node / its row
        const int id = fly_ == kFlyDetail ? flyTarget_ : -1, dir = fly_ == kFlyDir ? flyTarget_ : -1;
        const float maxH = (kMapY1 - kMapY0 - 12) / TextScale() - (id >= 0 ? kBarH : 0.f);   // the map's height once scaled
        flyCardH_ = DrawCard(id, -1, dir, 0, 0, kTipW, maxH, a, false, dir >= 0);
        const FlyGeo L = FlyLayout();
        const float k = Ease(flyT_ / .14f), fa = k * a, y = L.y - (1 - k) * 8;
        if (id >= 0) {   // a thread from the node to its window
            const ImVec2 p = MapPos(id), s = ToScreen(p.x, p.y);
            const float r = NodeSize(D(id), id) * zoom_ * NodeBoost() * .5f + 4, ex = s.x < L.x ? L.x : L.x + L.w * L.k, sx = s.x < L.x ? s.x + r : s.x - r;
            const float ey = std::clamp(s.y, y + 24 * L.k, y + (L.h - 24) * L.k);
            Line(sx, s.y, ex, ey, Col(Mix(NodeTint(id), {255, 255, 255}, .3f), .55f * fa), 1.4f);
            Diamond(ex, ey, 4.5f, Col(Mix(NodeTint(id), {255, 255, 255}, .4f), fa));
        }
        ScaleAt scaled(L.x, L.y, L.k);   // 字号
        DrawCard(id, -1, dir, L.x, y, L.w, maxH, fa, true, dir >= 0, id >= 0 ? kBarH : 0.f);
        if (id < 0) return;
        const float by = y + flyCardH_;
        Img("MENU_In_bg_31", L.x + 2, by - 6, L.w - 4, kBarH + 4, Tint(255, 255, 255, .75f * fa));   // a soft band
        std::string lab;
        const int act = DetailAction(id, &lab);
        ImU32 sc = C_DIM;
        std::string st = StatusText(id, &sc);
        const bool back = DetailBack(id);
        const float tw = L.w - 36 - (act ? kActW + 14 : 0.f) - (back ? kBackW + 12 : 0.f);
        TextMid(body_, 19, L.x + 22, by + (kBarH - 8) * .5f, Alpha(sc, fa), Clip(body_, 19, st.c_str(), tw).c_str());
        if (back) {
            const float kx = (act ? L.x + L.w - 18 - kActW - 12 : L.x + L.w - 18) - kBackW, bty = by + (kBarH - 8 - kActH) * .5f;
            const bool on = flyHover_ == 1;
            Plate(kx, bty, kBackW, kActH, fa);
            if (on) Cursor(kx - 3, bty - 3, kBackW + 6, kActH + 6, Tint(170, 140, 255, .9f * fa), 40);
            TextMid(bold_, 21, kx + kBackW * .5f, bty + kActH * .5f, Alpha(on ? C_TEXT : C_COST, fa), "退回", .5f);
        }
        if (act) {
            const float bx = L.x + L.w - 18 - kActW, bty = by + (kBarH - 8 - kActH) * .5f;
            const bool on = flyHover_ == 0;
            Plate(bx, bty, kActW, kActH, fa);
            if (on || flyKeys_) Cursor(bx - 3, bty - 3, kActW + 6, kActH + 6, Tint(170, 140, 255, (on ? .9f : .6f) * fa), 40);
            TextMid(bold_, 21, bx + kActW * .5f, bty + kActH * .5f, Alpha(on ? C_TEXT : act == 2 ? C_COST : C_GOLD, fa), lab.c_str(), .5f);
        }
        return;
    }
    const bool lean = LeanFly();
    if (lean && flyPaneH_ < 0) flyPaneH_ = LeanHeight();
    if (fly_ == kFlyChoice && flyPaneH_ < 0) {   // the pane as tall as its tallest card
        float most = 0;
        for (int r = 0, n = FlyRows(); r < n; ++r)
            most = std::max(most, DrawCard(flyTarget_, r, -1, 0, 0, kTipW - 14, (kMapY1 - kMapY0 - 40) / TextScale(), a, false, false));
        flyPaneH_ = most;
    }
    const FlyGeo L = FlyLayout();
    const int n = FlyRows(), hv = heroView_;
    ScaleAt scaled(L.x, L.y, L.k);   // 字号
    const float k = Ease(flyT_ / .14f), fa = k * a, x = L.x, y = L.y - (1 - k) * 8, w = L.w, rowY = L.rowY - (1 - k) * 8;
    char b[200];
    const bool paned = L.pane > 0;
    MistPanel(x, y, w + L.pane, L.h, fa, fly_ == kFlyChoice ? NodeTint(flyTarget_) : Rgb{170, 140, 255}, time_, 1.3f);
    if (lean) DrawLean(L, y, fa);
    else if (paned) {   // the card of the option under the cursor (else the one in use), right of the rows
        const Choice* pc = ChoiceIn(D(flyTarget_));
        int r = flyHover_ >= 0 ? flyHover_ : flyKeys_ ? flyRow_ : V(flyTarget_) ? LowBit(V(flyTarget_)) : IsPickRoot(flyTarget_) ? B().Pick(flyTarget_) : flyRow_;
        clsStep_[0] = clsStep_[1] = ImVec4{};   // DrawClassTable puts its ◀ ▶ here
        if (pc && r >= 0 && r < pc->count) DrawCard(flyTarget_, r, -1, x + w + 2, y + 12, L.pane - 14, L.h - 24, fa, true, false, 0.f, false);
    }
    const int free = progress.Free(hv);
    // header
    const Choice* ch = fly_ == kFlyChoice ? ChoiceIn(D(flyTarget_)) : nullptr;
    const int id = flyTarget_;
    const int unitCost = ch ? UnitCost(id) : 0;
    if (ch) {
        DrawNode(id, x + 58, y + 56, 64, fa, false);
        Text(bold_, 28, x + 108, y + 20, Alpha(C_TEXT, fa), D(id).name);
        const char* how = IsPickRoot(id) ? ""
                        : InPanel(id) ? (ch->kind == Pick::Multi ? "可多选 · 同一项最多 3 份" : IsMany(*ch) ? "可多选" : "")
                        : IsMany(*ch) ? "可多选" : "";
        std::string howS = how;   // one price for every option: say it (once, not on every row)
        if (unitCost) howS = (IsMany(*ch) ? "可多选 · 每项 " : "每种 ") + std::to_string(unitCost) + " 点";
        if (StatOf(id, 0)) howS = "最多选 " + std::to_string(kStatPickMax) + " 个" + (unitCost ? " · 每项 " + std::to_string(unitCost) + " 点" : "");
        Text(body_, 19, x + 108, y + 62, Alpha(C_DIM, fa), Clip(body_, 19, howS.c_str(), w - 130).c_str());
        if (ch->kind == Pick::Multi) { sprintf_s(b, "已携带 %d 份", TakenAll(*ch, V(id))); TextMid(body_, 20, x + w - 26, y + 74, Alpha(C_DIM, fa), b, 1); }
    } else {
        sprintf_s(b, "预设 · %s", kHeroes[hv].name);
        Text(bold_, 28, x + 28, y + 18, Alpha(C_TEXT, fa), b);
        const float ix = x + w - 26 - kImpBtnW, iy = y + 13, icy = iy + kImpBtnH * .5f;   //  导入
        {   //  保存为方案, left of 导入
            const float sx = ix - 12 - kSavBtnW;
            Plate(sx, iy, kSavBtnW, kImpBtnH, fa);
            if (flySaveHot_) Cursor(sx - 3, iy - 3, kSavBtnW + 6, kImpBtnH + 6, Tint(170, 140, 255, .9f * fa), 40);
            const std::string sk = padHints_ ? padname::Line("Y", padSony_) : std::string();
            const float sw = TextW(bold_, 21, "保存为方案"), skw = sk.empty() ? 0.f : 10 + TextW(body_, 17, sk.c_str()), sgx = sx + (kSavBtnW - sw - skw) * .5f;
            TextMid(bold_, 21, sgx, icy, Alpha(flySaveHot_ ? C_TEXT : C_GOLD, fa), "保存为方案");
            if (!sk.empty()) TextMid(body_, 17, sgx + sw + 10, icy, Tint(196, 186, 160, (flySaveHot_ ? .9f : .62f) * fa), sk.c_str());
        }
        Plate(ix, iy, kImpBtnW, kImpBtnH, fa);
        if (flyImpHot_) Cursor(ix - 3, iy - 3, kImpBtnW + 6, kImpBtnH + 6, Tint(170, 140, 255, .9f * fa), 40);
        const std::string key = padHints_ ? padname::Line("X", padSony_) : "Ctrl+V";
        const float nw = TextW(bold_, 21, "导入"), kw = TextW(body_, 17, key.c_str()), gx = ix + (kImpBtnW - nw - 10 - kw) * .5f;
        TextMid(bold_, 21, gx, icy, Alpha(flyImpHot_ ? C_TEXT : C_GOLD, fa), "导入");
        TextMid(body_, 17, gx + nw + 10, icy, Tint(196, 186, 160, (flyImpHot_ ? .9f : .62f) * fa), key.c_str());
    }
    if (ch && !IsFree(*ch)) {
        sprintf_s(b, "剩余点数 %d", free);
        TextMid(bold_, 22, x + w - 26, y + 38, Alpha(free > 0 ? C_ABYSS : C_DIM, fa), b, 1);
    }
    Rule(x + 20, rowY - 8, w - 40, fa);
    // one option: its state and what it costs now
    auto option = [&](int r, bool& picked, bool& can, std::string& costText) {
        picked = Picked(hv, B(), id, r) || (IsDefaultPick(id) && !V(id) && r == 0);   // the hero's own weapon is in hand
        can = picked || CanChoose(progress, hv, id, r) == Why::Ok;
        const Option& o = ch->opts[r];
        if (picked && ch->kind == Pick::Multi) costText = "已携带 ×" + std::to_string(Taken(*ch, V(id), r));
        else if (picked) costText = IsPickRoot(id) || IsDefaultPick(id) ? "使用中" : "已选择";
        else if (IsPickRoot(id)) {   // free, but nodes for the one in use may come back
            const int back = progress.Spent(hv) - BuildSpent(hv, WithPick(B(), id, r));
            costText = back > 0 ? "退回 " + std::to_string(back) + " 点" : "免费";
        } else {
            costText = o.cost ? (unitCost ? "" : std::to_string(o.cost) + " 点") : IsFree(*ch) ? "" : "免费";   // r64: the header says the one price
            if (can && !IsMany(*ch)) {   // r19: another weapon takes back the 战技 / 魔法 it cannot use
                const Loss l = LossOf(progress, hv, id, AfterChoose(progress, hv, id, r));
                if (l.nodes) costText += (costText.empty() ? "退回 " : " · 退回 ") + std::to_string(l.nodes) + " 项";
            }
        }
    };
    // why an option cannot be taken (empty = it can): the weapon in hand, else points
    auto lockText = [&](int r, bool picked, bool can, const std::string& costText) -> std::string {
        if (picked || can) return "";
        if (!GearOk(B(), id, r)) return GearRuleOf(id, r)->why;
        const Why w = CanChoose(progress, hv, id, r);
        if (w == Why::NoRoom) return "道具栏已满";
        if (w == Why::SetFull) return "最多选 " + std::to_string(kStatPickMax) + " 个";
        if (w == Why::Clash) return std::string("与「") + ch->opts[ClashWith(V(id), id, r)].name + "」冲突";
        return costText.empty() ? std::string("点数不足") : costText + " · 点数不足";
    };
    if (ch && L.cols > 1) {   // a grid of icons, the option under the cursor described below
        const Rgb tint = NodeTint(id);
        for (int r = 0; r < n; ++r) {
            const float cx0 = x + 20 + (r % L.cols) * L.cellW, cy0 = rowY + (r / L.cols) * L.rowH, cx = cx0 + L.cellW * .5f;
            const bool hot = r == flyRow_ && (flyKeys_ || flyHover_ == r);
            bool picked, can; std::string ct;
            option(r, picked, can, ct);
            if (picked) {
                Rect(cx0 + 4, cy0 + 3, cx0 + L.cellW - 4, cy0 + L.rowH - 3, Tint(190, 150, 80, .16f * fa));
                g.dl->AddRect(g.P(cx0 + 4, cy0 + 3), g.P(cx0 + L.cellW - 4, cy0 + L.rowH - 3), Alpha(C_GOLD, .8f * fa), 4 * g.s, 0, 1.4f * g.s);
            }
            if (hot) Cursor(cx0 + 1, cy0, L.cellW - 2, L.rowH, Tint(170, 140, 255, .75f * fa), 30);
            if (flyFxRow_ == r && flyFx_ < .45f) Img("ETERNAL_LIGHT_WASH", cx0, cy0, L.cellW, L.rowH, Tint(240, 210, 150, (1 - flyFx_ / .45f) * .7f * fa));
            const std::string icon = IconName(ch->opts[r].icon, hv);
            DrawIcon(icon, cx, cy0 + 30, 40, IconColour(icon) ? Tint(255, 255, 255, (can ? 1.f : .4f) * fa)
                                                              : Col(Mix(tint, {255, 255, 255}, picked ? .7f : .45f), (can ? 1.f : .4f) * fa));
            TextMid(body_, 17, cx, cy0 + 64, Alpha(picked ? Col({240, 220, 170}, 1) : can ? C_TEXT : C_DIM, fa),
                    Clip(body_, 17, ch->opts[r].name, L.cellW - 10).c_str(), .5f);
            if (ch->kind == Pick::Multi && picked)   // how many copies
                TextMid(bold_, 18, cx0 + L.cellW - 10, cy0 + 16, Alpha(C_GOLD, fa), ("×" + std::to_string(Taken(*ch, V(id), r))).c_str(), 1);
        }
        const int r = flyHover_ >= 0 ? flyHover_ : flyRow_;
        if (!paned) Rule(x + 20, L.detailY, w - 40, fa);
        if (!paned && r >= 0 && r < n) {
            bool picked, can; std::string ct;
            option(r, picked, can, ct);
            Text(bold_, 23, x + 28, L.detailY + 12, Alpha(picked ? Col({240, 220, 170}, 1) : C_TEXT, fa), ch->opts[r].name);
            TextMid(body_, 21, x + w - 26, L.detailY + 26, Alpha(picked ? C_GOLD : can ? C_TEXT : C_COST, fa), (can || picked ? ct : lockText(r, picked, can, ct)).c_str(), 1);
            Text(body_, 20, x + 28, L.detailY + 46, Alpha(C_DIM, fa), Clip(body_, 20, ch->opts[r].effect, w - 56).c_str());
            if (designNotes && *ch->opts[r].values) Text(body_, 18, x + 28, L.detailY + 72, Alpha(C_BLUE, .9f * fa), (std::string("数值：") + ch->opts[r].values).c_str());
            if (designNotes && *ch->opts[r].src)
                TextMid(body_, 18, x + w - 26, L.detailY + 80, Alpha(SourceColor(ch->opts[r].src), .75f * fa), SourceText(ch->opts[r].src, hv >= 0).c_str(), 1);
        }
    } else for (int r = 0; r < n; ++r) {
        const float ry = rowY + r * L.rowH, cyr = ry + L.rowH * .5f;
        const bool hot = r == flyRow_ && (flyKeys_ || lean || flyHover_ == r);
        if (fly_ == kFlyPreset) {
            const Preset& p = presets[hv][r];
            const bool same = p.used && !memcmp(&p.build, &B(), sizeof(Build));
            if (same) g.dl->AddRectFilledMultiColor(g.P(x + 10, ry + 4), g.P(x + w * .6f, ry + L.rowH - 4), Tint(110, 84, 190, .24f * fa),
                                                    Tint(110, 84, 190, 0), Tint(110, 84, 190, 0), Tint(110, 84, 190, .24f * fa));
            if (flyFxRow_ == r && flyFx_ < .45f) Img("ETERNAL_LIGHT_WASH", x + 6, ry, w - 12, L.rowH, Tint(200, 180, 255, (1 - flyFx_ / .45f) * .7f * fa));
            const float nameW = w - 28 - kPresetBtns * (kPresetBtnW + 8) - 30;
            if (r == nameRow_) {   //  改名: the name being typed, a gold line under it, the caret
                float tw = 0;
                const std::string shown = nametext::Shown(nameText_);   // the IME's word after the name
                if (!shown.empty()) {
                    if (drawName) tw = drawName(shown, x + 28, ry + 22, 24, Alpha(C_TEXT, fa), nameW);
                    else { tw = TextW(bold_, 24, shown.c_str()); TextMid(bold_, 24, x + 28, ry + 22, Alpha(C_TEXT, fa), shown.c_str()); }
                }
                CaretAt(x + 31 + tw, ry + 9, 26);
                Rect(x + 24, ry + 38, x + 28 + std::max(tw + 24, 200.f), ry + 40, Alpha(C_GOLD, fa));
                if (std::fmod(time_, 1.f) < .55f) Line(x + 31 + tw, ry + 9, x + 31 + tw, ry + 35, Tint(255, 250, 244, fa), 1.5f);
            } else {
                const float tw = DrawPresetName(hv, r, bold_, 24, x + 28, ry + 22, Alpha(p.used ? C_TEXT : C_DIM, fa), nameW - 60);
                if (same) TextMid(body_, 20, x + 28 + tw + 14, ry + 24, Alpha(C_ABYSS, fa), "当前");
            }
            Text(body_, 20, x + 28, ry + 44, Alpha(C_DIM, fa), Clip(body_, 20, PresetSummary(p).c_str(), nameW).c_str());
            const float by = ry + (L.rowH - kPresetBtnH) * .5f;
            for (int c = 0; c < kPresetBtns; ++c) {
                const float bx = x + w - 22 - (kPresetBtns - c) * (kPresetBtnW + 8) + 8;
                const bool on = (flyHover_ == r && flyHoverCol_ == c) || (flyKeys_ && flyRow_ == r && flyCol_ == c);
                Plate(bx, by, kPresetBtnW, kPresetBtnH, fa);
                if (on) Cursor(bx - 3, by - 3, kPresetBtnW + 6, kPresetBtnH + 6, Tint(170, 140, 255, .9f * fa), 40);
                TextMid(body_, 21, bx + kPresetBtnW * .5f, by + kPresetBtnH * .5f, Alpha(c == 3 && flyDelArm_ == r ? C_COST : on ? C_TEXT : (c == 0 || c == 3) && !p.used ? C_DIM : C_GOLD, fa),
                        c == 3 ? (flyDelArm_ == r ? "确认" : "删除") : c == 2 ? "改名" : c ? "保存" : "读取", .5f);
            }
            continue;
        }
        bool picked, can; std::string cost;
        option(r, picked, can, cost);
        const Option& o = ch->opts[r];
        std::string name = o.name;
        if (ch->kind == Pick::Borrow) for (int q = 0; q < kHeroCount; ++q) if (!strcmp(kHeroes[q].passive, o.name)) name += std::string("（") + kHeroes[q].name + "）";
        if (hot) Cursor(x + 8, ry + 2, w - 16, L.rowH - 4, Tint(170, 140, 255, .75f * fa), 40);
        if (picked) {
            g.dl->AddRectFilledMultiColor(g.P(x + 10, ry + 4), g.P(x + w * .62f, ry + L.rowH - 4), Tint(190, 150, 80, .22f * fa),
                                          Tint(190, 150, 80, 0), Tint(190, 150, 80, 0), Tint(190, 150, 80, .22f * fa));
            Rect(x + 10, ry + 8, x + 13, ry + L.rowH - 8, Alpha(C_GOLD, .95f * fa));
        }
        if (flyFxRow_ == r && flyFx_ < .45f) Img("ETERNAL_LIGHT_WASH", x + 6, ry, w - 12, L.rowH, Tint(240, 210, 150, (1 - flyFx_ / .45f) * .7f * fa));
        const bool big = L.rowH > 70;
        const std::string icon = IconName(o.icon, hv);
        const bool colour = IconColour(icon);
        const float ipx = big ? 50.f : 42.f;
        const Rgb tint = NodeTint(id);
        DrawIcon(icon, x + 50, cyr, ipx, colour ? Tint(255, 255, 255, (can ? 1.f : .45f) * fa)
                                                : Col(Mix(tint, {255, 255, 255}, picked ? .7f : .45f), (can ? 1.f : .45f) * fa));
        const ImU32 nc = picked ? Col({240, 220, 170}, 1) : can ? C_TEXT : C_DIM;
        const float tx = x + 88, tw = w - 88 - 128;
        if (paned) {   // name and price; the card beside says the rest
            TextMid(bold_, 23, tx, cyr, Alpha(nc, fa), Clip(bold_, 23, name.c_str(), tw).c_str());
            TextMid(body_, 21, x + w - 26, cyr, Alpha(picked ? C_GOLD : can ? C_TEXT : C_COST, fa),
                    Clip(body_, 21, (can || picked ? cost : lockText(r, picked, can, cost)).c_str(), w * .58f).c_str(), 1);
            continue;
        }
        Text(bold_, 23, tx, ry + (big ? 10.f : 6.f), Alpha(nc, fa), name.c_str());
        const std::string eff1 = FirstLine(o.effect);   // translated whole, then cut
        if (big) {
            const auto lines = Wrap(body_, 20, eff1.c_str(), tw);
            for (size_t l = 0; l < std::min<size_t>(lines.size(), 2); ++l)
                Text(body_, 20, tx, ry + 42 + l * 24.f, Alpha(can ? C_DIM : Col({110, 106, 100}, 1), fa),
                     l == 1 && lines.size() > 2 ? Clip(body_, 20, (lines[1] + lines[2]).c_str(), tw).c_str() : lines[l].c_str());
        } else Text(body_, 20, tx, ry + 32, Alpha(can ? C_DIM : Col({110, 106, 100}, 1), fa), Clip(body_, 20, eff1.c_str(), tw).c_str());
        TextMid(body_, 21, x + w - 26, ry + (big ? 24.f : 20.f), Alpha(picked ? C_GOLD : can ? C_TEXT : C_COST, fa), cost.c_str(), 1);
        if (!can && !picked) TextMid(body_, 20, x + w - 26, ry + (big ? 52.f : 44.f), Alpha(C_COST, .85f * fa),
                                     lockText(r, false, false, "").c_str(), 1);
        else if (designNotes && big && (*o.values || *o.src))
            TextMid(body_, 20, x + w - 26, ry + 52, Alpha(*o.values ? C_BLUE : SourceColor(o.src), .8f * fa), *o.values ? o.values : SourceShort(o.src), 1);
    }
    if (lean) {   // what the node does and who suggested it, under the options
        const ImU32 nc = Alpha(Col({170, 164, 190}, 1), fa), vc = Alpha(Col({242, 236, 224}, 1), fa);
        float yy = rowY + n * L.rowH + 12;
        Rule(x + 20, yy, w - 40, .8f * fa);
        yy += 16;
        yy += Text(body_, 20, x + 26, yy, Alpha(Col({212, 206, 224}, 1), fa), FirstLine(D(id).effect).c_str(), 0, w - 52) + 6;
        for (const DetailRow& r : DetailRows(D(id).effect, hv, false)) yy += StatLine(body_, 20, x + 26, yy, w - 52, 5, r, nc, vc, fa, true);
    }
    // footer: where it stands (not what a row already says, no key hints: the page's footer has them)
    ImU32 fc = C_DIM;
    std::string foot;
    if (ch) {
        if (!Reachable(B(), id)) { foot = "尚未解锁"; fc = C_COST; }
        else if (!V(id) && GearShut(B(), id)) { foot = GearShutWhy(id); fc = C_COST; }
        else if (const int hr = flyHover_ >= 0 ? flyHover_ : flyRow_; hr >= 0 && hr < ch->count && !GearOk(B(), id, hr)) {
            foot = std::string("「") + ch->opts[hr].name + "」：" + GearRuleOf(id, hr)->why; fc = C_COST;   //the one under the cursor
        }
        else if (L.cols == 1) {}   // a list: its row says 使用中
        else if (IsDefaultPick(id) && !V(id)) { foot = std::string("使用中：") + ch->opts[0].name; fc = C_GOLD; }
        else if (IsPickRoot(id)) {
            sprintf_s(b, "使用中：%s", PickNow(id).name);
            foot = b; fc = C_GOLD;
        } else if (ch->kind == Pick::Multi) {
            sprintf_s(b, "已携带 %d 份", TakenAll(*ch, V(id))); foot = b; fc = C_GOLD;
        }
    }
    if (foot.empty()) return;
    Img("MENU_In_bg_31", x + 2, y + L.h - 58, w - 4, 56, Tint(255, 255, 255, .75f * fa));   // a soft band
    TextMid(body_, 20, x + w / 2, y + L.h - 30, Alpha(fc, fa), Clip(body_, 20, foot.c_str(), w - 30).c_str(), .5f);
}

// ============================================================ 潜在能力倾向: the cards of an option
namespace {
ImU32 LeanColour(uint8_t rarity) { return rarity == 3 ? IM_COL32(236, 196, 104, 255) : rarity == 9 ? IM_COL32(226, 84, 76, 255) : IM_COL32(176, 118, 240, 255); }
const yongye_lean::Text* LeanMore(uint32_t goods) { for (const auto& t : yongye_lean::kMore) if (t.goods == goods) return &t; return nullptr; }
const char* LeanName(uint32_t goods) { if (const auto* t = LeanMore(goods)) return t->name; const char* s = training::AbilityName(goods); return s ? s : ""; }
const char* LeanInfo(uint32_t goods) { if (const auto* t = LeanMore(goods)) return t->info; const char* s = training::AbilityInfo(goods, nullptr); return s ? s : ""; }
}
bool YongyeUI::LeanFly() const {
    const Choice* c = fly_ == kFlyChoice && flyTarget_ >= 0 ? ChoiceIn(D(flyTarget_)) : nullptr;
    return c && IsFree(*c) && c->count >= yongye_lean::kShared && c->count <= yongye_lean::kCats;
}
int YongyeUI::LeanCards(int cat, int* out) const {
    int n = 0;
    for (int i = 0; i < int(std::size(yongye_lean::kCards)) && n < kLeanMax; ++i)
        if (const auto& c = yongye_lean::kCards[i]; c.cats != yongye_lean::kGeneral && (c.cats >> cat & 1) && (c.heroes >> heroView_ & 1)) out[n++] = i;
    return n;
}
ImVec4 YongyeUI::LeanCell(const FlyGeo& L, int k, int n) const {
    const int rows = LeanDown(n);
    const float w = (L.pane - 14 - 36) / LeanCols(n);
    return {L.x + L.w + 18 + (k / rows) * w, L.y + 12 + kLeanHead + (k % rows) * kLeanRowH, w, kLeanRowH};
}
int YongyeUI::LeanRows() const {
    int most = 0, ids[kLeanMax];
    for (int cat = 0; cat < yongye_lean::kCats; ++cat) most = std::max(most, LeanDown(LeanCards(cat, ids)));
    return most;
}
float YongyeUI::LeanHeight() const {
    size_t lines = 1;
    for (int cat = 0; cat < yongye_lean::kCats; ++cat) {
        int ids[kLeanMax]; const int n = LeanCards(cat, ids);
        for (int k = 0; k < n; ++k) if (const char* s = LeanInfo(yongye_lean::kCards[ids[k]].goods); *s) lines = std::max(lines, Wrap(body_, kLeanPx, s, kLeanW - 72).size());
    }
    const Def& d = D(flyTarget_);   // the left column: the options (108 + 64 each, FlyLayout) and the node's own lines (DrawFly)
    float left = 108 + ChoiceIn(d)->count * 64.f + 28 + Wrap(body_, 20, FirstLine(d.effect).c_str(), kLeanListW - 52).size() * 29.f + 6;
    for (const DetailRow& r : DetailRows(d.effect, heroView_, false)) left += StatLine(body_, 20, 0, 0, kLeanListW - 52, 5, r, 0, 0, 0, false);
    return std::max(left, kLeanHead + LeanRows() * kLeanRowH + 60 + lines * kLeanLine + 12);
}
bool YongyeUI::InputLean(const UiInput& in, ImVec2 m, const FlyGeo& L) {
    if (leanCat_ != flyRow_) { leanCat_ = flyRow_; leanRow_ = 0; leanKeys_ = false; }
    int ids[kLeanMax]; const int n = LeanCards(yongye_lean::CatOf(leanCat_, ChoiceIn(D(flyTarget_))->count), ids);
    leanHot_ = false;
    for (int k = 0; k < n; ++k)
        if (const ImVec4 c = LeanCell(L, k, n); Hit(m, c.x, c.y, c.z, c.w)) {
            leanHot_ = true;
            if (in.mouseMoved) { if (leanRow_ != k) Emit(AbyssUiCue::Navigate); leanRow_ = k; leanKeys_ = flyKeys_ = false; }
        }
    if (in.mouseMoved && !leanHot_) leanKeys_ = false;
    if (!leanKeys_) {
        if (!in.right || !n) return false;
        leanKeys_ = flyKeys_ = true; Emit(AbyssUiCue::Navigate);
        return true;
    }
    const int rows = LeanDown(n), was = leanRow_;
    if (in.back || (in.left && leanRow_ < rows)) { leanKeys_ = false; Emit(in.back ? AbyssUiCue::Cancel : AbyssUiCue::Navigate); return true; }
    if (in.up) leanRow_ = (leanRow_ + n - 1) % n;
    if (in.down) leanRow_ = (leanRow_ + 1) % n;
    if (in.left) leanRow_ -= rows;
    if (in.right && leanRow_ / rows < (n - 1) / rows) leanRow_ = std::min(leanRow_ + rows, n - 1);
    if (leanRow_ != was) Emit(AbyssUiCue::Navigate);
    return in.up || in.down || in.left || in.right || in.confirm || in.reset;
}
void YongyeUI::DrawLean(const FlyGeo& L, float y, float a) {
    const Choice* ch = ChoiceIn(D(flyTarget_));
    const int cat = std::clamp(flyRow_, 0, int(ch->count) - 1);
    int ids[kLeanMax]; const int n = LeanCards(yongye_lean::CatOf(cat, ch->count), ids), at = cat == leanCat_ ? std::clamp(leanRow_, 0, std::max(n - 1, 0)) : 0;
    const float x = L.x + L.w + 2, w = L.pane - 14, dy = y - L.y;   // dy: the window sliding in
    const Option& o = ch->opts[cat];
    const Rgb tint = NodeTint(flyTarget_);
    const float icx = x + 52, icy = y + 58;
    g.dl->AddCircleFilled(g.P(icx, icy), 30 * g.s, Tint(5, 5, 12, a), 40);
    ImgFit("MENU_FE_Magic_00", icx, icy, 70, Tint(255, 255, 255, a));
    const std::string icon = IconName(o.icon, heroView_);
    DrawIcon(icon, icx, icy, IconColour(icon) ? 48.f : 40.f, IconColour(icon) ? Tint(255, 255, 255, a) : Col(Mix(tint, {255, 255, 255}, .6f), a));
    Text(bold_, 27, x + 100, y + 26, Alpha(C_TEXT, a), o.name);
    Text(body_, 20, x + 100, y + 65, Alpha(C_DIM, a), Clip(body_, 20, o.effect, w - 126).c_str());
    Rule(x + 16, y + 12 + kLeanHead - 8, w - 32, a);
    for (int k = 0; k < n; ++k) {
        const auto& c = yongye_lean::kCards[ids[k]];
        const ImVec4 r = LeanCell(L, k, n);
        const float cy = r.y + dy + r.w * .5f;
        if (k == at) Cursor(r.x + 2, r.y + dy + 1, r.z - 4, r.w - 2, Tint(170, 140, 255, (leanKeys_ || leanHot_ ? .8f : .34f) * a), 36);
        const ImU32 rc = LeanColour(c.rarity);
        Diamond(r.x + 22, cy, 8, Alpha(rc, .28f * a)); Diamond(r.x + 22, cy, 5, Alpha(rc, a));
        TextMid(body_, kLeanPx, r.x + 42, cy, Alpha(k == at ? C_TEXT : Col({206, 200, 190}, 1), a), Clip(body_, kLeanPx, LeanName(c.goods), r.z - 56).c_str());
    }
    if (!n) return;
    const auto& c = yongye_lean::kCards[ids[at]];
    float yy = y + 12 + kLeanHead + LeanRows() * kLeanRowH + 4;
    Rule(x + 16, yy, w - 32, .8f * a);
    TextMid(bold_, 23, x + 34, yy + 31, Alpha(LeanColour(c.rarity), a), Clip(bold_, 23, LeanName(c.goods), w - 68).c_str());
    yy += 52;
    for (const std::string& s : Wrap(body_, kLeanPx, LeanInfo(c.goods), kLeanW - 72)) { TextDraw(body_, kLeanPx, x + 34, yy, Alpha(Col({212, 206, 224}, 1), a), s.c_str()); yy += kLeanLine; }
}

// ============================================================ drawing: 成就
void YongyeUI::DrawAch(float a) {
    char b[96];
    for (int i = 0; i < kAchCount; ++i) {
        const ImVec2 p = AchPos(i);
        const Achievement& ac = kAchievements[i];
        const bool ok = (progress.achDone >> i) & 1;
        const int v = std::min(AchValue(progress, ac), ac.target);
        Plate(p.x, p.y, kAchW, kAchH, a);
        if (ok) {
            g.dl->AddRectFilledMultiColor(g.P(p.x, p.y + 3), g.P(p.x + kAchW, p.y + kAchH - 3), Tint(150, 120, 60, .26f * a),
                                          Tint(90, 70, 40, .06f * a), Tint(90, 70, 40, .06f * a), Tint(150, 120, 60, .26f * a));
            Rect(p.x, p.y + 6, p.x + 3, p.y + kAchH - 6, Alpha(C_GOLD, .95f * a));
        }
        // icon
        const float ix = p.x + 54, iy = p.y + kAchH * .5f;
        ImgFit("MENU_FE_Magic_00", ix, iy, 76, Tint(255, 255, 255, (ok ? 1.f : .55f) * a));
        g.dl->AddCircleFilled(g.P(ix, iy), 27 * g.s, ok ? Tint(70, 56, 30, a) : Tint(16, 14, 30, a), 40);
        TextMid(bold_, 30, ix, iy, ok ? Tint(255, 236, 190, a) : Tint(120, 116, 140, a), FirstChar(ac.name).c_str(), .5f);
        if (ok) ImgFit("MENU_FE_Magic_02", ix, iy, 84, Tint(232, 206, 150, a));
        // name + where it stands
        TextMid(bold_, 24, p.x + 104, p.y + 28, Alpha(ok ? Col({240, 220, 170}, 1) : C_TEXT, a), ac.name);
        if (ok) sprintf_s(b, "已完成");
        else if (ac.goal == Goal::ClearLayers) { if (progress.best >= 0) sprintf_s(b, "最高 %d 层", progress.best); else sprintf_s(b, "还没通关"); }
        else sprintf_s(b, "%d / %d", v, ac.target);
        TextMid(body_, 20, p.x + kAchW - 18, p.y + 28, Alpha(ok ? C_GOLD : C_DIM, a), b, 1);
        Text(body_, 20, p.x + 104, p.y + 46, Alpha(C_DIM, a), ac.desc, 0, kAchW - 124, 1.3f);
        // bar + reward
        const float bx = p.x + 104, bw = kAchW - 104 - 214, f = ok ? 1.f : ac.goal == Goal::ClearLayers ? 0.f : float(v) / ac.target;
        Rect(bx, p.y + 108, bx + bw, p.y + 114, Tint(49, 47, 68, .92f * a));
        Rect(bx, p.y + 108, bx + bw * f, p.y + 114, ok ? Tint(204, 176, 112, .9f * a) : Alpha(C_ABYSS, a));
        if (ac.cap) sprintf_s(b, "+%d 夜烬 · 上限 +%d", ac.embers, ac.cap); else sprintf_s(b, "+%d 夜烬", ac.embers);
        TextMid(body_, 20, p.x + kAchW - 18, p.y + 111, Alpha(C_GOLD, (ok ? .7f : 1.f) * a), b, 1);
    }
    const ImVec2 f = AchPos(achFocus_);
    Cursor(f.x - 3, f.y - 2, kAchW + 6, kAchH + 4, Tint(170, 140, 255, .7f * a), 60);
    Text(body_, 21, kListX, 948, Alpha(C_DIM, .9f * a), "成就完成时自动发放奖励。标着「上限」的成就会让夜烬等级上限再高一点。");
}

// ============================================================ 结算: 夜烬 after a run
void YongyeUI::ShowResult(int stage) {
    Open();   // the screen opens under the summary so the new points can be spent right away
    res_ = Result{};
    res_.layers = Layers(); res_.stage = std::clamp(stage, 0, kStageCount);
    res_.bestBefore = progress.best; res_.embersBefore = progress.embers; res_.capBefore = progress.Cap();
    res_.levelBefore = res_.shownLevel = progress.Level();
    res_.gain = RunEmbers(res_.layers, res_.stage);
    progress.embers += res_.gain;
    ++progress.runs;
    if (res_.stage >= kStageCount) {
        ++progress.clears;
        progress.curseClears |= curses;
        progress.heroClears |= 1u << hero;
        progress.best = std::max(progress.best, res_.layers);
    }
    res_.achEmbers = GrantAchievements(progress, res_.ach, 8, &res_.achCount);
    Save();
    result_ = true; resT_ = 0;
    Emit(AbyssUiCue::Points);
}

int YongyeUI::ResRows() const {
    return 1 + kStageCount + (res_.stage >= kStageCount && res_.layers > res_.bestBefore) + std::min(res_.achCount, 4);
}

void YongyeUI::InputResult(const UiInput& in, ImVec2 m) {
    const ResGeo L = ResLayout(ResRows());
    const bool btn = Hit(m, 840, L.btn, 240, 58);
    if (!(in.confirm || in.back || in.commit || (in.click && btn))) return;
    if (resT_ < ResBarAt() + 1.3f) { resT_ = ResBarAt() + 1.3f; res_.shownLevel = 1 << 30; return; }   // first press skips the count-up
    result_ = false;
    Emit(AbyssUiCue::Confirm);
    if (progress.Level() > res_.levelBefore) SetTab(kTabHero);   // new points: straight to the talents
}

void YongyeUI::DrawResult(float a) {
    const int rows = ResRows();
    const ResGeo L = ResLayout(rows);
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(0, 0, 6, .8f * a));
    Panel(kResX, L.y, kResW, L.h, a);
    const float x0 = kResX + 60, x1 = kResX + kResW - 60, cx = kResX + kResW * .5f, t = resT_;
    const bool won = res_.stage >= kStageCount;
    char b[200];
    // title
    static const char* const lost[kStageCount] = {"倒在第一夜", "倒在第二夜", "倒在夜王面前"};
    const float ta = Ease(t / .3f) * a;
    Text(bold_, 40, cx, L.y + 40 - (1 - Ease(t / .3f)) * 12, Alpha(won ? C_TEXT : Col({214, 190, 180}, 1), ta), won ? "通关" : lost[res_.stage], .5f);
    sprintf_s(b, "夜咒 %d 层 · 夜烬 ×%.1f", res_.layers, EmberMult(res_.layers));
    Text(body_, 22, cx, L.y + 100, Alpha(C_ABYSS, ta), b, .5f);
    Rule(x0, L.y + 146, x1 - x0, a);
    // rows
    float y = L.rows;
    auto row = [&](int i, const char* name, const char* calc, const char* value, ImU32 col) {
        const float ra = Ease((t - ResRowAt(i)) / .25f) * a, slide = (1 - Ease((t - ResRowAt(i)) / .25f)) * 24;
        if (ra > 0) {
            TextMid(bold_, 24, x0 + slide, y + 20, Alpha(col, ra), name);
            if (*calc) TextMid(body_, 20, x0 + 420 + slide, y + 20, Alpha(C_DIM, ra), calc);
            TextMid(bold_, 26, x1, y + 20, Alpha(col, ra), value, 1);
        }
        y += kResRowH;
    };
    row(0, "出征", "", "+5", C_TEXT);
    for (int s = 0; s < kStageCount; ++s) {
        const bool got = s < res_.stage;
        char calc[64], val[32];
        sprintf_s(calc, "%d × %.1f", kStageEmbers[s], EmberMult(res_.layers));
        if (got) sprintf_s(val, "+%d", StageEmbers(res_.layers, s)); else sprintf_s(val, "—");
        row(1 + s, kStageNames[s], got ? calc : "没打到", val, got ? C_TEXT : C_DIM);
    }
    int ri = 1 + kStageCount;
    if (won && res_.layers > res_.bestBefore) {
        sprintf_s(b, "上限 %d → %d", res_.capBefore, res_.capBefore + CapFor(res_.layers) - CapFor(res_.bestBefore));
        row(ri++, ("首次通关 夜咒 " + std::to_string(res_.layers) + " 层").c_str(), "夜烬等级上限提高", b, C_GOLD);
    }
    for (int k = 0; k < std::min(res_.achCount, 4); ++k) {
        if (k == 3 && res_.achCount > 4) {
            int rest = 0; for (int j = 3; j < std::min(res_.achCount, 8); ++j) rest += kAchievements[res_.ach[j]].embers;
            sprintf_s(b, "+%d", rest);
            row(ri++, ("还有 " + std::to_string(res_.achCount - 3) + " 个成就").c_str(), "", b, C_GOLD);
            break;
        }
        const Achievement& ac = kAchievements[res_.ach[k]];
        char calc[64] = "";
        if (ac.cap) sprintf_s(calc, "等级上限 +%d", ac.cap);
        sprintf_s(b, "+%d", ac.embers);
        row(ri++, (std::string("成就「") + ac.name + "」").c_str(), calc, b, C_GOLD);
    }
    // total
    const float tTot = ResRowAt(rows) + .15f, all = float(res_.gain + res_.achEmbers);
    Rule(x0, L.total, x1 - x0, a);
    if (t > tTot) {
        const float pa = Clamp01((t - tTot) / .2f) * a, tot = Ease((t - tTot) / .6f);
        TextMid(bold_, 26, x0, L.total + 46, Alpha(C_TEXT, pa), "本局夜烬");
        sprintf_s(b, "+%d", int(std::lround(all * tot)));
        TextMid(bold_, 44 * (1 + .15f * (1 - Ease((t - tTot - .6f) / .2f)) * (t > tTot + .6f)), x1, L.total + 46, Alpha(C_GOLD, pa), b, 1);
    }
    // 夜烬等级: 夜烬 flows into the next level; every level gained pops
    const float tBar = ResBarAt(), fa = Clamp01((t - tBar + .3f) / .3f) * a;
    if (fa > 0) {
        const float k = Ease((t - tBar) / 1.2f);
        const long long e = res_.embersBefore + (long long)std::llround(all * double(k));
        int into = 0, need = 1;
        const int earned = LevelFromEmbers(e, &into, &need), cap = progress.Cap(), target = std::min(earned, cap);
        res_.popT += dt_;
        if (target > res_.shownLevel && res_.popT > .12f) { ++res_.shownLevel; res_.popT = 0; Emit(AbyssUiCue::RankUp); }
        const int lv = std::min(res_.shownLevel, target);
        const float by = L.level;
        TextMid(bold_, 24, x0, by, Alpha(C_TEXT, fa), "夜烬等级");
        const float pop = 1 + .3f * (1 - Ease(res_.popT / .25f));
        sprintf_s(b, "%d", lv);
        const float nw = TextW(bold_, 36, b), lx = x0 + 112 + nw * .5f;
        TextMid(bold_, 36 * pop, lx, by, Alpha(C_ABYSS, fa), b, .5f);
        sprintf_s(b, "/ 上限 %d", cap);
        TextMid(body_, 22, x0 + 126 + nw, by, Alpha(C_DIM, fa), b);
        const bool capped = earned >= cap;
        if (capped) sprintf_s(b, "已到上限 · 多出的夜烬先存着");
        else sprintf_s(b, "下一级 %d / %d", into, need);
        TextMid(body_, 22, x1, by, Alpha(capped ? C_GOLD : C_DIM, fa), b, 1);
        const float bw = x1 - x0, fill = capped ? 1.f : float(into) / float(need);
        Rect(x0, by + 30, x1, by + 44, Tint(49, 47, 68, .92f * fa));
        const ImU32 c0 = capped ? Tint(150, 128, 80, fa) : Col(EnemyAt(0), fa), c1 = capped ? Tint(214, 186, 120, fa) : Col(EnemyAt(.55f), fa);
        g.dl->AddRectFilledMultiColor(g.P(x0, by + 30), g.P(x0 + bw * fill, by + 44), c0, c1, c1, c0);
        if (res_.popT < .5f) ImgFit("MENU_FE_Magic_02", lx, by, 60 + res_.popT * 140, Tint(240, 225, 255, (1 - res_.popT * 2) * fa));
        if (lv > res_.levelBefore) { sprintf_s(b, "这局升了 %d 级 · +%d 点", lv - res_.levelBefore, lv - res_.levelBefore); Text(body_, 22, x0, by + 62, Alpha(C_ABYSS, fa), b); }
        if (capped) Text(body_, 20, x1, by + 64, Alpha(C_DIM, fa), "通关更高的层数，上限提高后自动升级", 1);
    }
    // continue
    const float ba = Clamp01((t - tBar - .6f) / .3f) * a;
    if (ba > 0) {
        Img("ETERNAL_BUTTON_FOCUS", 840, L.btn, 240, 58, Tint(255, 255, 255, ba));
        Text(body_, 26, 960, L.btn + 10, Alpha(C_TEXT, ba), "继续", .5f);
    }
}

// 战绩: the local hero's tree for the damage meter's records (EldenNR_TreeRecordV1)
#include "tree_record.h"
