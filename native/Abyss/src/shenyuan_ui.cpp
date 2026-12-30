#include <windows.h>
#include "shenyuan_ui.h"
#include "ui_draw.h"
#include "gfx_dx12.h"
#include "pad_names.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace uidraw;
using namespace shenyuan;

namespace {

// ---- layout: every curse on one page as square tiles in groups (left), details on the right, 出击 under the tiles
constexpr float kListX = 110, kListW = 910;
// (scroll rather than squeeze everything onto one page): full-size tiles, six rows in a band that
// scrolls; a group too long for one row carries on in the next
constexpr int kRows = 7;   // 罪人 on a row of its own; 敏感体质 and 玩家 each carry on into a second row
constexpr float kTile = 86, kPitch = 100, kGroupGap = 22, kTileDrop = 34, kRowH = 172, kRowY0 = 176;
constexpr float kViewTop = 150, kViewBot = 902;   // the visible band of the board
float RowY(int r) { return kRowY0 + r * kRowH; }   // group header; tiles kTileDrop below, names under the tiles
constexpr float kBoardBottom = kRowY0 + (kRows - 1) * kRowH + kTileDrop + kTile + 44;
constexpr float kScrollMax = kBoardBottom > kViewBot ? kBoardBottom - kViewBot : 0;
constexpr float kBtnY = 920, kBtnH = 56, kGoX = kListX, kGoW = kListW;

constexpr float kPanX = 1060, kPanY = 168, kPanW = 750, kPanH = kBtnY + kBtnH - kPanY;
constexpr int kAtlasCols = 8, kAtlasRows = 8;      // SY_GLYPHS: white 128 px silhouettes, Option::glyph picks the cell
// 方案 / 全部清空: two plates at the top right, the same as 永夜's 预设 / 重置本页; the library opens over the right panel
constexpr float kToolY = 84, kToolH = 44, kToolW = 200;
constexpr float kClearX = kPanX + kPanW - kToolW, kPlanBtnX = kClearX - 14 - kToolW, kBraveX = kPlanBtnX - 14 - kToolW;
// the note under 勇敢举动 (新手引导): shown on this many openings of the page; 99 = tried it or closed the note
constexpr int kTipOpens = 3, kTipDone = 99;
constexpr float kTipW = 470, kTipH = 128, kTipX = kBraveX + kToolW / 2 - 150, kTipY = kToolY + kToolH + 18, kTipClose = 44;
// 勇敢举动 in place of the tiles: the level stepper's box (board coordinates, no scrolling)
constexpr float kStepCx = kListX + kListW / 2, kStepW = 560, kStepH = 92, kStepY = 508, kStepArrow = 96;
// 勇敢举动's 禁用 row: the name, then a slot per ban (three, six since), centred under the rewards
constexpr float kBanS = 52, kBanGap = 14, kBanLabelW = 70, kBanW = kBanLabelW + shenyuan::kBanMax * kBanS + (shenyuan::kBanMax - 1) * kBanGap, kBanX = kStepCx - kBanW / 2, kBanY = 868;
constexpr float kPlanHead = 110, kPlanRowH = 62, kPlanSectionGap = 40;
constexpr float kPlanTop = kPanY + 62, kPlanBot = kPanY + kPanH - 70;   // the library's rows show between its title and its key line
constexpr float kChangeH = 31;   // a line of a suggested set's change list
constexpr int kNameMax = 8;   // characters in a saved set's name
constexpr float kRowBtnH = 36;
float PlanButtonW(int k, bool armed) { return k == 2 && armed ? 116.f : 96.f; }
float PlanButtonX(int k, bool armed) {   // 重命名 / 覆盖 / 删除, right-aligned in the row
    float x = kPanX + kPanW - 24 - 14;
    for (int j = 2; j >= k; --j) x -= PlanButtonW(j, armed) + (j < 2 ? 8 : 0);
    return x;
}
std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n);
    return w;
}
int Utf8Len(const std::string& s) { int n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
void PopUtf8(std::string& s) {
    while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
    if (!s.empty()) s.pop_back();
}
// 采纳 / 驳回 (host), 撤回 or 也建议这套 (teammate) on a 队友建议 row, right-aligned like the set buttons
float WishButtonW(const std::string& l) { return std::max(96.f, 40 + 22.f * Utf8Len(l)); }
float WishButtonX(const std::vector<std::string>& l, int k) {
    float x = kPanX + kPanW - 24 - 14;
    for (int j = int(l.size()) - 1; j >= k; --j) x -= WishButtonW(l[j]) + (j + 1 < int(l.size()) ? 8 : 0);
    return x;
}

struct Slot { float x, y; int row; };
struct GroupBox { Group gr; float x, y, w; bool cont; };   // cont: the rest of a group carried over from the row above
struct Board {
    Slot slot[kOptionCount]{};
    std::vector<GroupBox> groups;
    std::vector<int> rows[kRows];   // option indices left to right
};
const Board& Layout() {
    static const Board b = [] {
        Board b;
        // plain numbers first, the nastiest last
        // each list starts a new row; a group that does not fit wraps onto the next one
        const std::vector<std::vector<Group>> rows = {{Group::Enemy, Group::Resource}, {Group::Field, Group::Special}, {Group::Sinner}, {Group::Ailment, Group::Flask}, {Group::Player, Group::Team}};
        int r = 0;
        for (const auto& line : rows) {
            float x = kListX;
            for (Group gr : line) {
                std::vector<int> members;   // option order, except that an unlock sits right after its prerequisite
                for (int i = 0; i < kOptionCount; ++i)
                    if (Shown(i) && kOptions[i].group == gr && (kOptions[i].req < 0 || kOptions[kOptions[i].req].group != gr)) {
                        members.push_back(i);
                        for (int lead = 1; lead >= 0; --lead)   // 连夜追杀 first, then the rest in option order
                            for (int j = 0; j < kOptionCount; ++j) if (Shown(j) && kOptions[j].req == i && kOptions[j].group == gr && kOptions[j].lead == bool(lead)) members.push_back(j);
                    }
                int n = 0;
                bool cont = false;
                for (int i : members) {
                    if (n && x + (n + 1) * kPitch - (kPitch - kTile) > kListX + kListW) {   // full: close this part, wrap
                        b.groups.push_back({gr, x, RowY(r), n * kPitch - (kPitch - kTile), cont});
                        ++r; x = kListX; n = 0; cont = true;
                    }
                    b.slot[i] = {x + n * kPitch, RowY(r) + kTileDrop, r};
                    b.rows[r].push_back(i);
                    ++n;
                }
                b.groups.push_back({gr, x, RowY(r), n * kPitch - (kPitch - kTile), cont});
                x += n * kPitch + kGroupGap;
            }
            ++r;
        }
        return b;
    }();
    return b;
}

void Plate(float x, float y, float w, float h, float a) { Img3H("ETERNAL_ROW", x, y, w, h, Tint(255, 255, 255, .78f * a), 8, 0, 431, 70, 30, 60); }
void Cursor(float x, float y, float w, float h, ImU32 col, float cap = 120) {
    cap = std::min(cap, w * .5f);   // narrow buttons: the two ends must not overlap
    Img3H("ETERNAL_ROW_CURSOR", x, y, w, h, col, 21, 21, 883, 119, cap, cap);
}
// the corner brackets that mark the focused tile / chip
void Brackets(float x, float y, float w, float h, ImU32 c, float L = 15) {
    Line(x, y, x + L, y, c, 2.5f); Line(x, y, x, y + L, c, 2.5f);
    Line(x + w, y, x + w - L, y, c, 2.5f); Line(x + w, y, x + w, y + L, c, 2.5f);
    Line(x, y + h, x + L, y + h, c, 2.5f); Line(x, y + h, x, y + h - L, c, 2.5f);
    Line(x + w, y + h, x + w - L, y + h, c, 2.5f); Line(x + w, y + h, x + w, y + h - L, c, 2.5f);
}
void Panel(float x, float y, float w, float h, float a) {
    Rect(x, y, x + w, y + h, Tint(8, 8, 19, .76f * a));
    Img9("MENU_In_bg_17", x, y, w, h, Tint(255, 255, 255, .85f * a), 70, .5f);
}
void Rule(float x, float y, float w, float a) { Img("MENU_In_Line_00", x, y, w, 3, Tint(210, 210, 235, .55f * a)); }
std::string Times(double v) { char b[32]; sprintf_s(b, "×%.2f", v); return b; }
void Arc(float cx, float cy, float r, float a0, float a1, ImU32 col, float w) {
    if (a1 <= a0) return;
    g.dl->PathClear();
    g.dl->PathArcTo(g.P(cx, cy), r * g.s, a0, a1, std::max(8, int((a1 - a0) * 24)));
    g.dl->PathStroke(col, 0, w * g.s);
}
std::string FirstChar(const std::string& s) {
    unsigned c;
    const int n = ImTextCharFromUtf8(&c, s.c_str(), nullptr);
    return s.substr(0, std::max(n, 1));
}

const char* const kTierName[] = {"", "轻", "中", "重"};
// two-tier options are 轻 / 重
int TierStep(int i, int t) { return kOptions[i].tiers == 2 && t == 2 ? 3 : t; }
// one colour per tier: 轻 violet, 中 amber, 重 crimson; on/off options use crimson
Rgb TierRgb(int i, int t) {
    constexpr Rgb c[] = {{150, 140, 180}, {172, 140, 255}, {240, 164, 92}, {236, 78, 72}};
    return kOptions[i].tiers == 1 ? c[3] : c[std::clamp(TierStep(i, t), 0, 3)];
}
Rgb LevelRgb(int level) { return Mix(EnemyAt(std::min(1.f, level / 10.f)), {236, 78, 72}, Clamp01((level - 10) / 6.f)); }
std::string DepthLabel(int s) {   // s: a strength (StrengthTier of the level, plus 手动强度 since)
    s = std::clamp(s, 0, kStrengthTop);
    if (const int d = DeepAnchor(s)) return "深夜 " + std::to_string(d);
    if (s < kDeepTop) { const int lo = StepOf(s).lo + 1; return "深夜 " + std::to_string(lo) + " 与 " + std::to_string(lo + 1) + " 之间"; }
    if (s >= kStrengthTop) return "已到上限";   // 深渊 50 (the level's own stop at 深渊 20)
    return "深夜 5 之上 " + std::to_string(s - kDeepTop) + " 层";
}
std::string TierText(int i, int t) {   // "出血 中" / "天雷"
    const Option& o = kOptions[i];
    return o.tiers > 1 ? std::string(o.name) + " " + kTierName[TierStep(i, t)] : std::string(o.name);
}

// ---- co-op room, in 永夜's dress (abyss_party_ui.inc): avatar pins, short-lived bubbles, the host's gold
constexpr float kBubbleLife = 3.6f, kAnswerLife = 1.2f;
constexpr ImU32 C_HOST = IM_COL32(232, 200, 130, 255);
constexpr float kUiEmPerPx = 1000.f / 1437.f;   // a name strip drawn by Windows at em E matches UI text of size E / 0.696
float EaseBack(float t) { t = Clamp01(t); const float c = 1.9f; return 1 + (c + 1) * std::pow(t - 1, 3.f) + c * std::pow(t - 1, 2.f); }
void ImgRot(const char* name, float cx, float cy, float scale, float ang, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float hw = t.w * scale * .5f, hh = t.h * scale * .5f, cs = std::cos(ang), sn = std::sin(ang);
    auto P = [&](float x, float y) { return g.P(cx + x * cs - y * sn, cy + x * sn + y * cs); };
    g.dl->AddImageQuad(t.tex, P(-hw, -hh), P(hw, -hh), P(hw, hh), P(-hw, hh), {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}
void SoftDot(float x, float y, float size, ImU32 col) { Img("VEIL_GLOW", x - size / 2, y - size / 2, size, size, col); }
// 勇敢举动's 禁用: the page's rose accent (the header rule's), a stroke across the square and its frame in it
constexpr ImU32 C_BAN = IM_COL32(226, 118, 156, 255);
std::string BraveTimes(int bans) {   // the clear bonus: ×1.35 / ×1.3 / … / ×1.05 (was ×1.2 … ×1.05)
    const int p = BravePercent(bans);
    std::string s = "×" + std::to_string(p / 100) + "." + std::to_string(p % 100 / 10);
    if (p % 10) s += char('0' + p % 10);
    return s;
}
void BanMark(float x, float y, float S, float a) {
    const float k = S * .16f;
    g.dl->AddLine(g.P(x + k, y + k), g.P(x + S - k, y + S - k), Tint(6, 5, 12, .85f * a), std::max(1.f, S * .085f) * g.s);
    g.dl->AddLine(g.P(x + k, y + k), g.P(x + S - k, y + S - k), Alpha(C_BAN, a), std::max(1.f, S * .045f) * g.s);
    g.dl->AddRect(g.P(x, y), g.P(x + S, y + S), Alpha(C_BAN, .9f * a), 0, 0, 1.6f * g.s);
}
std::string Fit(ImFont* f, float px, const std::string& src, float maxW) {   // cut to maxW with an ellipsis
    const std::string s = abyss_i18n::Tr(src);   //  i18n: cut the text that is drawn
    if (TextW(f, px, s.c_str()) <= maxW) return s;
    std::string out;
    for (const char* p = s.c_str(); *p;) {
        unsigned c = 0;
        const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        const std::string next = out + std::string(p, size_t(n));
        if (TextW(f, px, (next + "…").c_str()) > maxW) break;
        out = next; p += n;
    }
    return out + "…";
}
bool AllGlyphs(ImFont* f, const std::string& s) {
    for (const char* p = s.c_str(); *p;) {
        unsigned c = 0;
        const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0 || !f->IsGlyphInFont(ImWchar(c))) return false;
        p += n;
    }
    return !s.empty();
}

// one silhouette from the SY_GLYPHS atlas, tinted; without the atlas the option's first character
void GlyphBox(ImFont* bold, int i, float cx, float cy, float sw, float sh, ImU32 col) {   // sw < sh: a card turning
    const Sprite& t = g.sp->Get("SY_GLYPHS");
    if (!t) { if (sw > sh * .6f) TextMid(bold, sh * .55f, cx, cy, col, FirstChar(kOptions[i].name).c_str(), .5f); return; }
    const int c = kOptions[i].glyph;
    const float u = 1.f / kAtlasCols, v = 1.f / kAtlasRows, cu = float(c % kAtlasCols), cv = float(c / kAtlasCols);
    const float iu = .5f / t.w, iv = .5f / t.h;
    g.dl->AddImage(t.tex, g.P(cx - sw / 2, cy - sh / 2), g.P(cx + sw / 2, cy + sh / 2), {cu * u + iu, cv * v + iv}, {(cu + 1) * u - iu, (cv + 1) * v - iv}, col);
}
void Glyph(ImFont* bold, int i, float cx, float cy, float s, ImU32 col) { GlyphBox(bold, i, cx, cy, s, s, col); }

// one of the four 深渊 seals (more ornate every four levels), tinted by the level, the number in its empty centre
void Seal(ImFont* bold, float cx, float cy, float S, int level, float a, float numPx) {
    const Sprite& t = g.sp->Get("SY_SEALS");
    const Rgb lc = LevelRgb(level);
    const int band = std::min(level / 4, 3);
    if (t) {
        g.dl->AddCircleFilled(g.P(cx, cy), S * .215f * g.s, Tint(5, 4, 12, .95f * a), 48);
        const float u0 = band / 4.f + .5f / t.w, u1 = (band + 1) / 4.f - .5f / t.w;
        g.dl->AddImage(t.tex, g.P(cx - S / 2, cy - S / 2), g.P(cx + S / 2, cy + S / 2), {u0, 0}, {u1, 1}, Col(Mix(lc, {255, 255, 255}, .3f), a));
    } else g.dl->AddCircle(g.P(cx, cy), S * .32f * g.s, Col(Mix(lc, {255, 255, 255}, .4f), a), 64, 2 * g.s);
    char b[8];
    sprintf_s(b, "%d", level);
    TextMid(bold, numPx, cx, cy + 1, Tint(250, 246, 240, a), b, .5f);
}
// 勇敢举动's draw at 出击
Tiers DrawBrave(int level, bool solo, const Bans& bans) {
    LARGE_INTEGER q{};
    QueryPerformanceCounter(&q);
    std::mt19937_64 rng(uint64_t(q.QuadPart) ^ (uint64_t(GetTickCount64()) << 21) ^ uint64_t(GetCurrentProcessId()));
    return BraveDraw(level, solo, [&](int n) { return int(rng() % uint64_t(n)); }, bans);
}
// a face-down card: 勇敢举动's tiles before the reveal
// a quad shaded from its top edge (corners 0, 1) to its bottom one (2, 3)
void GradQuad(const ImVec2 (&q)[4], ImU32 top, ImU32 bot) {
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    ImDrawList* d = g.dl;
    d->PrimReserve(6, 4);
    const ImDrawIdx i = ImDrawIdx(d->_VtxCurrentIdx);
    d->PrimWriteIdx(i); d->PrimWriteIdx(ImDrawIdx(i + 1)); d->PrimWriteIdx(ImDrawIdx(i + 2));
    d->PrimWriteIdx(i); d->PrimWriteIdx(ImDrawIdx(i + 2)); d->PrimWriteIdx(ImDrawIdx(i + 3));
    d->PrimWriteVtx(q[0], uv, top); d->PrimWriteVtx(q[1], uv, top); d->PrimWriteVtx(q[2], uv, bot); d->PrimWriteVtx(q[3], uv, bot);
}
float Hash(unsigned i) { i = (i ^ 61u) ^ (i >> 16); i *= 9u; i ^= i >> 4; i *= 0x27d4eb2du; i ^= i >> 15; return float(i & 0xFFFFu) / 65535.f; }
// 勇敢举动's card back, turned by ang around its centre: violet ground, a double frame and the 深渊 seal of the level
// (the page's emblem). w < w0: turning over, the seal narrows with it. glow: lit from behind, a sheen from the top.
void CardBackAt(ImFont* bold, float cx, float cy, float w, float h, float ang, int level, float a, float glow = 0, float w0 = 0) {
    if (a <= 0) return;
    if (w0 <= 0) w0 = w;
    const Rgb lc = LevelRgb(level), hot = Mix(lc, {255, 255, 255}, .3f);
    const float cs = std::cos(ang), sn = std::sin(ang), hw = w / 2, hh = h / 2;
    auto P = [&](float x, float y) { return g.P(cx + x * cs - y * sn, cy + x * sn + y * cs); };
    if (glow > 0) SoftDot(cx, cy, std::max(w0, h) * 2.4f, Col(lc, .45f * std::min(glow, 1.f) * a));
    const ImVec2 q[4] = {P(-hw, -hh), P(hw, -hh), P(hw, hh), P(-hw, hh)};
    GradQuad(q, Col(Mix(lc, {34, 22, 48}, .62f), .97f * a), Col(Mix(lc, {8, 5, 14}, .88f), .97f * a));
    g.dl->AddPolyline(q, 4, Col(hot, .85f * a), 1.6f * g.s, ImDrawFlags_Closed);
    if (w > 18) {
        const ImVec2 r[4] = {P(-hw + 5, -hh + 5), P(hw - 5, -hh + 5), P(hw - 5, hh - 5), P(-hw + 5, hh - 5)};
        g.dl->AddPolyline(r, 4, Col(lc, .45f * a), 1.f * g.s, ImDrawFlags_Closed);
    }
    const float S = std::min(w0, h) * .8f, sw = S * w / w0;
    const Sprite& seal = g.sp->Get("SY_SEALS");
    if (seal && sw > 2) {
        const int band = std::min(level / 4, 3);
        const float u0 = band / 4.f + .5f / seal.w, u1 = (band + 1) / 4.f - .5f / seal.w;
        g.dl->AddImageQuad(seal.tex, P(-sw / 2, -S / 2), P(sw / 2, -S / 2), P(sw / 2, S / 2), P(-sw / 2, S / 2), {u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}, Col(hot, .72f * a));
    } else if (!seal && w > h * .5f) TextMid(bold, h * .45f, cx, cy, Col(hot, a), "?", .5f);
    if (glow > 0) GradQuad(q, Tint(255, 255, 255, .16f * std::min(glow, 1.f) * a), Tint(255, 255, 255, 0));
}
// what a 勇敢举动 draw at this level usually comes to: the mean number of curses and the range over a fixed sample
struct BraveSpread { float mean = 0; int lo = 0, hi = 0; };
BraveSpread BraveCount(int level, bool solo, const Bans& bans) {
    static BraveSpread cache[2][100];
    static bool done[2][100];
    static Bans cachedFor[2] = {kNoBans, kNoBans};   // the bans the cache was filled under
    if (cachedFor[solo] != bans) { cachedFor[solo] = bans; for (bool& d : done[solo]) d = false; }
    level = std::clamp(level, 1, 99);
    if (done[solo][level]) return cache[solo][level];
    uint32_t seed = uint32_t(level * 7919 + (solo ? 17 : 0));
    auto next = [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); };
    BraveSpread r{0, 999, 0};
    constexpr int kSamples = 24;
    for (int s = 0; s < kSamples; ++s) {
        const int c = CurseCount(BraveDraw(level, solo, next, bans));
        r.mean += float(c); r.lo = std::min(r.lo, c); r.hi = std::max(r.hi, c);
    }
    r.mean /= kSamples;
    done[solo][level] = true;
    return cache[solo][level] = r;
}
int PresetOf(const Tiers& t, bool solo) {   // the preset these tiers match, or -1 (solo: without the co-op curses)
    for (int k = 0; k < int(std::size(kPresets)); ++k) { Tiers p = PresetTiers(kPresets[k]); if (solo) DropCoop(p); if (p == t) return k; }
    return -1;
}

// on open the tiles rise in reading order: row by row, left to right in a row. What belongs to a tile (its group's
// header, the link into it, a cursor or pin on it) comes with it. (they rose in option order, so 罪人 came
// last and headers, links and brackets stood over empty slots.)
constexpr float kRiseDrop = 14, kRiseTime = .3f;
float RiseDelay(float y, float x) {
    return .05f + .05f * std::max(0.f, (y - kRowY0 - kTileDrop) / kRowH) + .012f * std::max(0.f, (x - kListX) / kPitch);
}
float Rise(float time, float y, float x) { return Ease((time - RiseDelay(y, x)) / kRiseTime); }

}  // namespace

// ============================================================ lifecycle
// 手动强度 track geometry: DrawTrack draws it, InputPage hits it
namespace {
struct TrackGeo { float x0, x1, xDeep, xLin, xCap, ly; };   // 深夜 3, 深渊 50, 深夜 5, after the break, 深渊 20, the line
TrackGeo TrackAt(float x, float y, float w) {
    const float x0 = x + 40, x1 = x + w - 40, span = x1 - x0;
    return {x0, x1, x0 + span * .40f, x0 + span * .45f, x0 + span * .78f, y + 70};
}
constexpr float kTrackX = kPanX + 30, kTrackY = 484, kTrackW = kPanW - 60;   // where DrawPanel puts it
float TrackX(const TrackGeo& t, int L) {   // screen x of strength L
    static const auto power = [](int v) { const Mult m = Strength(v); return std::log(m.hp * m.atk); };
    static const double p0 = power(0), p4 = power(kDeepTop);
    if (L <= kDeepTop) return t.x0 + float((power(std::max(L, 0)) - p0) / (p4 - p0)) * (t.xDeep - t.x0);
    if (L <= kStrengthMax) return t.xLin + (t.xCap - t.xLin) * float(L - kDeepTop) / float(kStrengthMax - kDeepTop);
    return t.xCap + (t.x1 - t.xCap) * float(std::min(L, kStrengthTop) - kStrengthMax) / float(kPushMax);
}
int TrackPush(const TrackGeo& t, float mx) { return std::clamp(int(std::lround((mx - t.xCap) / (t.x1 - t.xCap) * kPushMax)), 0, kPushMax); }
}  // namespace

void ShenyuanUI::Init(const SpriteBank* sprites, ImFont* body, ImFont* bold, const std::wstring& iniPath) {
    sp_ = sprites; body_ = body; bold_ = bold; ini_ = iniPath;
    Load();
}

void ShenyuanUI::Open() {
    if (visible_ && !closing_) return;
    Load();
    Emit(AbyssUiCue::PanelOpen);
    visible_ = true; closing_ = false;
    if (openT_ <= 0) { time_ = 0; cursor_ = {-1, -1}; braveSeen_ = 0; shownProgress_ = shownLevel_ = trackPos_ = -1; scroll_ = scrollTarget_ = 0; seenFocus_ = -999;
                       focus_ = Hidden() ? kRowTarget : bestTotal < 0 && !CurseCount(tiers) ? kRowPlans : Layout().rows[0][0]; }
    dialog_ = dialogPressed_ = false; dialogT_ = 0;
    plansOpen_ = renaming_ = false; plansT_ = 0; undoArmed_ = false; panelPlan_ = -1;
    tipNow_ = !client && !brave && braveTip_ < kTipOpens;
    if (tipNow_) { ++braveTip_; Save(); }
}

void ShenyuanUI::Close() { if (!closing_) Emit(AbyssUiCue::PanelClose); closing_ = true; }

void ShenyuanUI::DebugRow(int r) {
    if (r >= kRowTarget && r < kOptionCount) focus_ = r;
}

void ShenyuanUI::Load() {
    if (ini_.empty()) return;
    const wchar_t* sec = L"EldenNRNightCurse"; const wchar_t* f = ini_.c_str();
    wchar_t v[128];
    bestTotal = std::max(-1, int(GetPrivateProfileIntW(sec, L"BestTotal", -1, f)));   // its own rewards follow its own unlock
    if (!client) {   // a teammate's board is the host's; only its 方案 library and best clear come from its file
        GetPrivateProfileStringW(sec, L"Tiers", L"", v, 128, f);
        tiers = TiersFromDigits(v);
        brave = GetPrivateProfileIntW(sec, L"Brave", 0, f) != 0;
        braveLevel = std::clamp(int(GetPrivateProfileIntW(sec, L"BraveLevel", kBraveDefault, f)), kBraveMin, 99);
        braveTip_ = int(GetPrivateProfileIntW(sec, L"BraveTip", 0, f));
        push = std::clamp(int(GetPrivateProfileIntW(sec, L"Push", 0, f)), 0, kPushMax);   // 手动强度
        GetPrivateProfileStringW(sec, L"BraveBan", L"", v, 128, f);   // option indices, comma separated
        int got[kBanMax]{}, n = 0;
        for (const wchar_t* c = v; *c && n < kBanMax;) {
            if (*c < L'0' || *c > L'9') { ++c; continue; }
            int x = 0;
            while (*c >= L'0' && *c <= L'9') x = std::min(x * 10 + int(*c++ - L'0'), 999);
            got[n++] = x;
        }
        braveBans = CleanBans(got, n);
    }
    for (int j = 0; j < kCustomSlots; ++j) {
        const std::wstring key = L"Custom" + std::to_wstring(j + 1);
        GetPrivateProfileStringW(sec, key.c_str(), L"", v, 128, f);
        custom_[j] = {}; customUsed_[j] = v[0] != 0;
        wchar_t nm[64];
        GetPrivateProfileStringW(sec, (key + L"Name").c_str(), L"", nm, 64, f);
        customName_[j] = nm[0] ? Utf8(nm) : "我的方案 " + std::to_string(j + 1);
        custom_[j] = TiersFromDigits(v);
    }
}

void ShenyuanUI::Save() {
    if (ini_.empty()) return;
    const wchar_t* sec = L"EldenNRNightCurse"; const wchar_t* f = ini_.c_str();
    wchar_t v[128];
    if (!client) {   // a teammate writes only its 方案 library
        swprintf_s(v, L"%d", bestTotal); WritePrivateProfileStringW(sec, L"BestTotal", v, f);
        for (int i = 0; i < kOptionCount; ++i) v[i] = wchar_t(L'0' + tiers[i]);
        v[kOptionCount] = 0;
        WritePrivateProfileStringW(sec, L"Tiers", v, f);
        WritePrivateProfileStringW(sec, L"Brave", brave ? L"1" : L"0", f);
        swprintf_s(v, L"%d", braveLevel); WritePrivateProfileStringW(sec, L"BraveLevel", v, f);
        swprintf_s(v, L"%d", braveTip_); WritePrivateProfileStringW(sec, L"BraveTip", v, f);
        swprintf_s(v, L"%d", PushOf(tiers, push)); WritePrivateProfileStringW(sec, L"Push", v, f);
        std::wstring bans;
        for (auto i : braveBans) if (i >= 0) bans += (bans.empty() ? L"" : L",") + std::to_wstring(int(i));
        WritePrivateProfileStringW(sec, L"BraveBan", bans.c_str(), f);
    }
    for (int j = 0; j < kCustomSlots; ++j) {
        const std::wstring key = L"Custom" + std::to_wstring(j + 1);
        for (int i = 0; i < kOptionCount; ++i) v[i] = wchar_t(L'0' + custom_[j][i]);
        v[customUsed_[j] ? kOptionCount : 0] = 0;
        WritePrivateProfileStringW(sec, key.c_str(), v, f);
        WritePrivateProfileStringW(sec, (key + L"Name").c_str(), customUsed_[j] ? Wide(customName_[j]).c_str() : L"", f);
    }
}

// ============================================================ frame
void ShenyuanUI::Frame(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!visible_) return;
    if (revealDebug_) {   // preview only (--sy-reveal): the departure screen's field and pit, the reveal over it, every 9 s
        time_ += std::min(dt, .1f);
        Begin(dl, sp_, screen);
        const float life = std::fmod(time_, 9.f);
        g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(0, 0, 0, 1));
        if (const Sprite& f = g.sp->Get("SY_VEIL_FIELD")) {
            const float half = .5f / 1.12f, cv = std::clamp(.421f + (.5f - 410.f / kH) / 1.12f, half, 1.f - half);
            g.dl->AddImage(f.tex, g.P(0, 0), g.P(kW, kH), {.5f - half, cv - half}, {.5f + half, cv + half}, Tint(255, 255, 255, 1));
        }
        ImgRot("SY_VEIL_EYE", 960, 410, .86f, -.09f * time_, Tint(255, 255, 255, 1));
        Text(uitext::Display(bold_), 88, 960, 700, Tint(246, 226, 232, 1), "踏入深渊", .5f);
        DrawReveal(dl, screen, revealTiers_, life, 1);
        return;
    }
    UiInput in = raw;
    const ImVec2 lastMouse = mouse_;
    dt = std::min(dt, .1f); dt_ = dt; time_ += dt;
    openT_ = std::clamp(openT_ + (closing_ ? -dt / .22f : dt / .35f), 0.f, 1.f);
    if (closing_ && openT_ <= 0) { visible_ = closing_ = false; return; }
    toastT_ -= dt; levelFx_ += dt; braveFx_ += dt; braveIn_ += dt;
    if (const int bl = Hidden() ? BraveShown() : 0; bl != braveSeen_) {
        if (bl && braveSeen_) { braveFx_ = 0; braveFrom_ = braveSeen_; braveDir_ = bl > braveSeen_ ? 1 : -1; }   // another level
        else if (bl) braveIn_ = 0;            // 勇敢举动 came up: deal the hand
        braveSeen_ = bl;
    }
    for (float& f : fx_) f += dt;
    TickParty(dt);
    dialogT_ = std::clamp(dialogT_ + (dialog_ ? dt / .18f : -dt / .15f), 0.f, 1.f);
    plansT_ = std::clamp(plansT_ + (plansOpen_ ? dt / .18f : -dt / .14f), 0.f, 1.f);
    Begin(dl, sp_, screen);
    mouse_ = ToVirtual(in.mouse);
    if (in.mouseMoved && std::abs(mouse_.x - lastMouse.x) < .5f && std::abs(mouse_.y - lastMouse.y) < .5f) in.mouseMoved = false;
    if (in.up || in.down || in.left || in.right || in.confirm || in.back || in.commit || in.reset || in.catPrev || in.catNext) padHints_ = in.padActive;
    else if (in.mouseMoved || in.click || in.wheel) padHints_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }
    mouseFocus_ = false;
    if (Solo()) DropCoop(tiers);   // 倒地／救人 curses only exist with teammates; the ini keeps them until the next change
    if (!client && push && !PushOpen(tiers)) { push = 0; pushDrag_ = false; }   // 手动强度 only from 深渊 20
    if (Hidden() && plansOpen_) { plansOpen_ = renaming_ = false; }   // 勇敢举动 has no 方案
    if (!Hidden() && (focus_ == kRowTarget || focus_ == kRowBan || (client && focus_ == kRowBrave))) focus_ = kRowGo;   // the host left 勇敢举动
    if (banPick_ && !BanPicking()) banPick_ = false;
    if (!closing_) {
        if (dialog_) InputDialog(in, mouse_);
        else if (plansOpen_) InputPlans(in, mouse_);
        else if (BanPicking()) InputBans(in, mouse_);
        else if (Hidden()) InputBrave(in, mouse_);
        else InputPage(in, mouse_);
    }
    // scrolling: a tile reached with the keys or pad comes fully into view; the band glides
    if (focus_ != seenFocus_) {
        if (focus_ >= 0 && !mouseFocus_) {
            const Slot& sl = Layout().slot[focus_];
            const float top = sl.y - kTileDrop - 10, bottom = sl.y + kTile + 40;
            if (top - scrollTarget_ < kViewTop) scrollTarget_ = top - kViewTop;
            if (bottom - scrollTarget_ > kViewBot) scrollTarget_ = bottom - kViewBot;
        } else if (focus_ == kRowPlans || focus_ == kRowClear || focus_ == kRowBrave) scrollTarget_ = 0;
        seenFocus_ = focus_;
    }
    scrollTarget_ = Hidden() && !BanPicking() ? 0.f : std::clamp(scrollTarget_, 0.f, kScrollMax);
    scroll_ += (scrollTarget_ - scroll_) * (1 - std::exp(-dt * 14.f));
    if (std::abs(scrollTarget_ - scroll_) < .3f) scroll_ = scrollTarget_;
    // the level and its ring follow the score with a short glide; a new level flashes
    const int total = ShownTotal(), level = Level(total);
    if (shownLevel_ >= 0 && level != int(shownLevel_)) levelFx_ = 0;
    shownLevel_ = float(level);
    const float target = (total % 100) / 100.f;
    if (shownProgress_ < 0) shownProgress_ = target;
    shownProgress_ += (target - shownProgress_) * (1 - std::exp(-dt * 12.f));
    const float a = Ease(openT_);
    DrawBackground(a);
    DrawHeader(a);
    // while the library is open the board shows the set under its cursor
    Tiers view;
    const auto rows = PlanRows();
    // the library's row under the cursor: the board shows that set with the tiles it would change ringed and
    // arrowed (in the teammate's colour for a 队友建议 row), the rest dimmed
    PlanScroll(rows, false);
    planScroll_ += (planScrollTarget_ - planScroll_) * (1 - std::exp(-dt * 14.f));
    if (std::abs(planScrollTarget_ - planScroll_) < .3f) planScroll_ = planScrollTarget_;
    std::string tag;
    bool swap = false;
    if (plansOpen_ && planRow_ >= 0 && planRow_ < int(rows.size()) && PlanTiers(rows[planRow_], view) && view != tiers) {
        const PlanRow& r = rows[planRow_];
        const std::string lv = "」　深渊 " + std::to_string(Level(BoardTotal(view)));
        if (r.kind == 3) {
            const Member& m = party[suggestions[r.idx].member];
            tag = (m.self ? "你建议的「" : "队友建议的「") + PlanName(r) + lv;
            diffCol_ = m.colour;
        } else {
            tag = "预览「" + PlanName(r) + lv + (client ? "　Enter 建议房主用" : "　Enter 套用");
            diffCol_ = Tint(196, 170, 255, 1);
        }
        swap = true;
    }
    if (!plansOpen_ && focus_ == kRowPlans && panelPlan_ >= 0) {   // the 方案 panel's row under the mouse
        const auto list = PanelPlans();
        if (panelPlan_ < int(list.size()) && PlanTiers(list[panelPlan_], view) && view != tiers) {
            tag = "预览「" + PlanName(list[panelPlan_]) + "」　深渊 " + std::to_string(Level(BoardTotal(view)));
            diffCol_ = Tint(196, 170, 255, 1);
            swap = true;
        }
    }
    if (BanPicking()) tag = "禁用　" + std::to_string(BanSlots(braveBans)) + " / " + std::to_string(kBanMax);
    const Tiers mine = tiers;
    if (swap) { tiers = view; diffBase_ = &mine; }
    DrawBoard(a);
    if (swap) { tiers = mine; diffBase_ = nullptr; }
    const bool toastUp = toastT_ > 0 && !toast_.empty();
    const float bannerY = party.empty() ? 104.f : kViewBot - 58;   // over the header alone; with a room the cards are there, so the foot of the board
    if (!tag.empty() && !toastUp) {   // a toast takes the banner's place while it shows
        const float tw = TextW(body_, 21, tag.c_str()) + 90, tx = kListX + kListW / 2 - tw / 2, ty = bannerY;
        Img("MENU_FE_bg_00", tx, ty, tw, 52, Tint(255, 255, 255, .95f * a));
        TextMid(body_, 21, tx + tw / 2, ty + 26, Alpha(C_TEXT, a), tag.c_str(), .5f);
    }
    if (plansT_ < 1) DrawPanel(a * (1 - Ease(plansT_)));
    if (plansT_ > 0) DrawPlans(a * Ease(plansT_));
    DrawPlansButton(a);
    if (TipLive()) DrawBraveTip(a);
    DrawFooter(a);
    if (!party.empty()) { DrawParty(a); DrawWishes(a); }
    if (toastUp) {   // on the board's banner (it sat on the page's middle, across the panel's frame)
        const float ta = Clamp01(toastT_ / .3f) * Clamp01((2.2f - toastT_) / .15f + .2f) * a;
        const float w = TextW(body_, 22, toast_.c_str()) + 90, cx = kListX + kListW / 2;
        Img("MENU_FE_bg_00", cx - w / 2, bannerY, w, 52, Tint(255, 255, 255, .95f * ta));
        TextMid(body_, 22, cx, bannerY + 26, Alpha(toastWarn_ ? C_COST : C_TEXT, ta), toast_.c_str(), .5f);
    }
    if (dialogT_ > 0) DrawDialog();
}

// ============================================================ input
void ShenyuanUI::Step(int i, int d, bool wrap) {
    if (i < 0 || i >= kOptionCount) return;
    if (Hidden()) return;
    if (client) {   // a wish from the host's value (or this player's pending one); back to the host's value withdraws
        const int max = kOptions[i].tiers, base = ownOption == i ? ownTier : tiers[i];
        int n = base + d;
        if (wrap && d > 0 && n > max) n = 0;
        n = std::clamp(n, 0, max);
        if (n == base) { Emit(AbyssUiCue::LayerLimit); return; }
        if (n == tiers[i]) { ownOption = -1; ownTier = 0; if (onSuggest) onSuggest(-1, 0); Toast("建议已撤回"); }
        else { ownOption = i; ownTier = n; if (onSuggest) onSuggest(i, n); Toast("已向房主建议"); }
        fx_[i] = 0; fxDir_[i] = n > base ? 1 : -1;
        Emit(AbyssUiCue::LayerChange);
        return;
    }
    if (d > 0 && kOptions[i].group == Group::Team && Solo()) { Toast("仅限多人出击", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (d > 0 && !Unlocked(tiers, i)) {
        static std::string msg;
        msg = std::string("要先开「") + kOptions[kOptions[i].req].name + "」";
        Toast(msg.c_str(), true); Emit(AbyssUiCue::LayerLimit);
        return;
    }
    const int max = kOptions[i].tiers, t = tiers[i];
    int n = t + d;
    if (wrap && d > 0 && n > max) n = 0;
    n = std::clamp(n, 0, max);
    if (n == t) { Emit(AbyssUiCue::LayerLimit); return; }
    const int before = Level(Total());
    const Tiers old = tiers;
    tiers[i] = uint8_t(n); fx_[i] = 0; fxDir_[i] = n > t ? 1 : -1;
    DropLocked(tiers);
    for (int k = 0; k < kOptionCount; ++k) if (old[k] && !tiers[k]) { fx_[k] = 0; fxDir_[k] = -1; }
    Save();
    Emit(Level(Total()) > before ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
}

void ShenyuanUI::ClearAll() {
    if (client || !CurseCount(tiers)) return;
    for (int i = 0; i < kOptionCount; ++i) if (tiers[i]) { fx_[i] = 0; fxDir_[i] = -1; }
    undoTiers_ = tiers; undoPush_ = push; undoArmed_ = true;
    tiers = {}; undoAfter_ = tiers;
    Save(); Emit(AbyssUiCue::LayerChange); Toast("诅咒已全部关闭");
}

void ShenyuanUI::Undo() {   // back to the board before the last 全部清空 / 套用
    const Tiers old = tiers;
    const int before = Level(Total());
    tiers = undoTiers_; push = undoPush_;
    DropLocked(tiers);
    undoArmed_ = false;
    for (int i = 0; i < kOptionCount; ++i) if (old[i] != tiers[i]) { fx_[i] = 0; fxDir_[i] = tiers[i] > old[i] ? 1 : -1; }
    Save();
    Emit(Level(Total()) > before ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
    Toast("已还原");
}

void ShenyuanUI::InputPage(const UiInput& in, ImVec2 m) {
    const Board& b = Layout();
    const int before = focus_;
    auto nearest = [&](int row, float x) {
        int best = b.rows[row][0];
        for (int i : b.rows[row]) if (std::abs(b.slot[i].x - x) < std::abs(b.slot[best].x - x)) best = i;
        return best;
    };
    if (focus_ == kRowPlans || focus_ == kRowClear || focus_ == kRowBrave) {   // the plates at the top: 勇敢举动 / 方案 / 全部清空
        if (in.down) focus_ = b.rows[0].back();
        if (in.left) focus_ = focus_ == kRowClear ? kRowPlans : focus_ == kRowPlans && !client ? kRowBrave : b.rows[0].back();
        else if (in.right) focus_ = focus_ == kRowBrave ? kRowPlans : focus_ == kRowPlans && !client ? kRowClear : focus_;
    } else if (focus_ >= 0) {
        const Slot& s = b.slot[focus_];
        const auto& row = b.rows[s.row];
        const int k = int(std::find(row.begin(), row.end(), focus_) - row.begin());
        if (in.left && k > 0) focus_ = row[k - 1];
        if (in.right && k + 1 < int(row.size())) focus_ = row[k + 1];
        else if (in.right && s.row == 0) focus_ = client ? kRowPlans : kRowBrave;
        if (in.up) focus_ = s.row > 0 ? nearest(s.row - 1, s.x) : kRowPlans;
        if (in.down) focus_ = s.row < kRows - 1 ? nearest(s.row + 1, s.x) : kRowGo;
    } else if (in.up) focus_ = nearest(kRows - 1, kGoX);
    // mouse
    int hover = -99;
    const ImVec2 mb{m.x, m.y + scroll_};   // board coordinates; only inside the visible band
    if (m.y >= kViewTop && m.y <= kViewBot)
        for (int i = 0; i < kOptionCount; ++i) if (Shown(i) && Hit(mb, b.slot[i].x - 6, b.slot[i].y - 6, kTile + 12, kTile + 40)) hover = i;
    if (Hit(m, kPlanBtnX, kToolY - 4, kToolW, kToolH + 8)) hover = kRowPlans;
    if (!client && Hit(m, kClearX, kToolY - 4, kToolW, kToolH + 8)) hover = kRowClear;
    if (!client && Hit(m, kBraveX, kToolY - 4, kToolW, kToolH + 8)) hover = kRowBrave;
    if (Hit(m, kGoX, kBtnY, kGoW, kBtnH)) hover = kRowGo;
    if (TipLive() && Hit(m, kTipX, kTipY - 14, kTipW, kTipH + 14)) {   // the note: its 关闭 closes it for good, the rest turns 勇敢举动 on
        if (in.click && Hit(m, kTipX + kTipW - kTipClose, kTipY, kTipClose, kTipClose)) { braveTip_ = kTipDone; tipNow_ = false; Save(); Emit(AbyssUiCue::Cancel); return; }
        if (in.click) { SetBrave(true); return; }
        hover = -99;
    }
    if ((in.mouseMoved || in.click || in.rclick) && hover != -99 && hover != focus_) { focus_ = hover; mouseFocus_ = true; }
    // 手动强度: Z / C or LT / RT, the arrows by the marker, a click or a drag on the rail past 深渊 20, the wheel over the track
    int wheel = in.wheel;
    if (!client) {
        const TrackGeo tg = TrackAt(kTrackX, kTrackY, kTrackW);
        const bool onRail = !plansOpen_ && Hit(m, tg.xCap - 12, tg.ly - 22, tg.x1 - tg.xCap + 24, 44);
        if (in.catPrev) PushStep(-1);
        if (in.catNext) PushStep(1);
        if (in.click && !plansOpen_) {
            for (int k = 0; k < 2; ++k) if (Hit(m, pushArrow_[k].x, pushArrow_[k].y, pushArrow_[k].z, pushArrow_[k].w)) PushStep(k ? 1 : -1);
            if (onRail && PushHere()) { PushSet(TrackPush(tg, m.x)); pushDrag_ = in.mouseHeld; }
            else if (onRail) PushStep(0);   // shut: says from where
        }
        if (pushDrag_ && (!in.mouseHeld || !PushHere())) { pushDrag_ = false; Save(); }
        else if (pushDrag_) PushSet(TrackPush(tg, m.x));
        if (wheel && !plansOpen_ && PushHere() && Hit(m, tg.x0 - 30, kTrackY, tg.x1 - tg.x0 + 60, 150)) { PushStep(wheel > 0 ? 1 : -1); wheel = 0; }
    }
    if (wheel) scrollTarget_ -= (wheel > 0 ? 1 : -1) * 2 * kRowH / 3;
    panelPlan_ = -1;   // the 方案 button's panel lists the sets: the one under the mouse shows on the board, a click uses it
    if (focus_ == kRowPlans && hover == -99 && !padHints_) {
        const auto list = PanelPlans();
        for (int k = 0; k < int(list.size()); ++k) if (Hit(m, kPanX + 16, list[k].y - 21, kPanW - 32, 42)) panelPlan_ = k;
        if (!list.empty() && list[0].y > 760 && Hit(m, kPanX + 16, 734 - 21, kPanW - 32, 42)) panelPlan_ = -2;
        if (panelPlan_ >= 0 && in.click) { UsePlan(list[panelPlan_]); panelPlan_ = -1; return; }
        if (panelPlan_ == -2 && in.click) { panelPlan_ = -1; OpenPlans(); return; }
    }
    bool openDialog = in.commit, openPlans = in.aux;
    if (!client && !suggestions.empty()) {
        if (in.second) Adopt(true);
        else if ((in.veto && !in.aux) || in.coarseRight) Adopt(false);
    }
    if (hover >= 0) {
        if (in.click) Step(hover, 1, true);
        if (in.rclick) Step(hover, -1, false);
    }
    if (in.coarseLeft && focus_ >= 0) Step(focus_, -1, false);
    if (in.confirm) {
        if (focus_ >= 0) Step(focus_, 1, true);
        else if (focus_ == kRowClear) ClearOrUndo();
        else if (focus_ == kRowPlans) openPlans = true;
        else if (focus_ == kRowBrave) { SetBrave(true); return; }
        else openDialog = true;
    }
    if (in.click && hover == kRowBrave) { SetBrave(true); return; }
    if (in.click && hover == kRowClear) ClearOrUndo();
    if (in.click && hover == kRowGo) openDialog = true;
    if (in.click && hover == kRowPlans) openPlans = true;
    if (in.reset && !in.rclick) ClearOrUndo();
    if (focus_ != before) Emit(AbyssUiCue::Navigate);
    if (client && openDialog) {   // a teammate's 出击: to the ready check once the host chose, else a nudge
        Emit(AbyssUiCue::Confirm);
        if (hostChosen) { if (onMemberGo) onMemberGo(); Close(); }
        else { if (onPoke) onPoke(); Toast("已催房主出击"); }
        openDialog = false;
    }
    if (openPlans) { OpenPlans(); return; }
    if (openDialog) { dialog_ = true; dialogPressed_ = false; dialogFocus_ = 0; Emit(AbyssUiCue::Confirm); }
    if (in.back) { Emit(AbyssUiCue::Cancel); Close(); }
}

void ShenyuanUI::ApplyTiers(const Tiers& t, const std::string& name) {
    const Tiers old = tiers;
    const int before = Level(Total());
    tiers = t;
    DropLocked(tiers);
    if (old != tiers) { undoTiers_ = old; undoPush_ = push; undoAfter_ = tiers; undoArmed_ = true; }
    for (int i = 0; i < kOptionCount; ++i) if (old[i] != tiers[i]) { fx_[i] = 0; fxDir_[i] = tiers[i] > old[i] ? 1 : -1; }
    Save();
    Emit(Level(Total()) > before ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
    static std::string msg;
    msg = "已套用「" + name + "」：深渊 " + std::to_string(Level(Total()));
    Toast(msg.c_str());
}

// ---- 方案 library: 队友建议 (whole sets teammates suggested, oldest first, each with its change list),
//the player's sets, a "save as new" row while
// there is room, then the ready-made sets. Rows sit in content coordinates; the list scrolls once it outgrows the panel.
std::vector<ShenyuanUI::PlanRow> ShenyuanUI::PlanRows() const {
    std::vector<PlanRow> rows;
    float y = kPanY + kPlanHead;
    std::vector<int> wish;
    for (int k = 0; k < int(suggestions.size()); ++k)
        if (IsPlan(suggestions[k]) && suggestions[k].member > 0 && suggestions[k].member < int(party.size())) wish.push_back(k);
    std::stable_sort(wish.begin(), wish.end(), [&](int l, int r) { return WishAge(suggestions[l]) > WishAge(suggestions[r]); });
    for (int k : wish) {
        Tiers t = suggestions[k].plan;
        DropLocked(t);
        const float h = kPlanRowH + ChangeRows(t) * kChangeH + 10;
        rows.push_back({3, k, y, h}); y += h;
    }
    if (!wish.empty()) y += kPlanSectionGap;
    int used = 0;
    for (int j = 0; j < kCustomSlots; ++j) if (customUsed_[j]) { rows.push_back({0, j, y}); y += kPlanRowH; ++used; }
    if (used < kCustomSlots) { rows.push_back({1, 0, y}); y += kPlanRowH; }
    y += kPlanSectionGap;
    for (int k = 0; k < int(std::size(kPresets)); ++k) { rows.push_back({2, k, y}); y += kPlanRowH; }
    return rows;
}
std::vector<ShenyuanUI::PlanRow> ShenyuanUI::PanelPlans() const {
    const auto rows = PlanRows();
    const bool wishes = std::any_of(rows.begin(), rows.end(), [](const PlanRow& r) { return r.kind == 3; });
    std::vector<PlanRow> out;
    float y = wishes ? 782.f : 736.f;
    for (PlanRow r : rows) {
        Tiers t{};
        if (r.kind == 3 || !PlanTiers(r, t)) continue;
        if (y > 900) break;
        r.y = y; r.h = 46; out.push_back(r); y += 46;
    }
    return out;
}
void ShenyuanUI::UsePlan(const PlanRow& r) {
    Tiers t;
    if (!PlanTiers(r, t)) return;
    if (client) {   // a teammate's set goes to the host as one suggestion
        static std::string msg;
        if (t == tiers) { Toast("房主现在就是这套", true); Emit(AbyssUiCue::LayerLimit); return; }
        ownOption = kOptionCount; ownTier = 0;
        if (onSuggestPlan) onSuggestPlan(t, PlanName(r));
        plansOpen_ = false; focus_ = kRowPlans;
        msg = "已向房主建议方案「" + PlanName(r) + "」"; Toast(msg.c_str());
        Emit(AbyssUiCue::Confirm);
        return;
    }
    ApplyTiers(t, PlanName(r));
    plansOpen_ = false;
}
bool ShenyuanUI::PlanTiers(const PlanRow& r, Tiers& out) const {
    if (r.kind == 0) { out = custom_[r.idx]; if (Solo()) DropCoop(out); return true; }
    if (r.kind == 2) { out = PresetTiers(kPresets[r.idx]); if (Solo()) DropCoop(out); return true; }
    if (r.kind == 3) { out = suggestions[r.idx].plan; DropLocked(out); return true; }
    return false;
}
std::string ShenyuanUI::PlanName(const PlanRow& r) const {
    return r.kind == 0 ? customName_[r.idx] : r.kind == 2 ? std::string(kPresets[r.idx].name) : r.kind == 3 ? suggestions[r.idx].planName : std::string();
}
std::vector<std::string> ShenyuanUI::WishButtons(const PlanRow& r) const {
    if (r.kind != 3) return {};
    if (!client) return {"采纳", "驳回"};
    return party[suggestions[r.idx].member].self ? std::vector<std::string>{"撤回"} : std::vector<std::string>{"也建议这套"};
}
void ShenyuanUI::PlanScroll(const std::vector<PlanRow>& rows, bool follow) {
    if (rows.empty()) return;
    if (follow) {   // the focused row, with its section's head when it is the first one
        const int p = std::clamp(planRow_, 0, int(rows.size()) - 1);
        const auto sec = [](int k) { return k == 3 ? 0 : k == 2 ? 2 : 1; };
        const PlanRow& r = rows[p];
        const float top = r.y - (p == 0 || sec(rows[p - 1].kind) != sec(r.kind) ? 40.f : 0.f), bottom = r.y + r.h - 6;
        if (top - planScrollTarget_ < kPlanTop) planScrollTarget_ = top - kPlanTop;
        if (bottom - planScrollTarget_ > kPlanBot) planScrollTarget_ = bottom - kPlanBot;
    }
    planScrollTarget_ = std::clamp(planScrollTarget_, 0.f, std::max(0.f, rows.back().y + rows.back().h - 6 - kPlanBot));
}
int ShenyuanUI::ChangeRows(const Tiers& to) const {
    int n = 0;
    for (int i = 0; i < kOptionCount; ++i) n += to[i] != tiers[i];
    return n ? (std::min(n, 12) + 2) / 3 : 1;
}
// what a suggested set changes against the board in use, in board order, three a line: glyph, name, 关→中
void ShenyuanUI::DrawChanges(float x, float y, float w, const Tiers& to, float a) const {
    std::vector<int> ch;
    for (int i = 0; i < kOptionCount; ++i) if (to[i] != tiers[i]) ch.push_back(i);
    if (ch.empty()) { TextMid(body_, 20, x, y, Alpha(C_DIM, a), "和现在的设置一样"); return; }
    std::stable_sort(ch.begin(), ch.end(), [](int l, int r) {
        const Slot &u = Layout().slot[l], &v = Layout().slot[r];
        return u.row != v.row ? u.row < v.row : u.x < v.x;
    });
    const auto tn = [&](int i, int v) { return v == 0 ? "关" : kOptions[i].tiers > 1 ? kTierName[TierStep(i, v)] : "开"; };
    const float cw = w / 3;
    const int cap = ch.size() > 12 ? 11 : 12;
    for (int k = 0; k < int(ch.size()) && k < cap; ++k) {
        const int i = ch[k];
        const float px = x + (k % 3) * cw, py = y + (k / 3) * kChangeH;
        const ImU32 c = to[i] > tiers[i] ? Col(Mix(TierRgb(i, to[i]), {255, 255, 255}, .25f), a) : Tint(150, 176, 210, a);
        Glyph(bold_, i, px + 13, py, 26, Alpha(C_TEXT, .85f * a));
        TextMid(body_, 20, px + 32, py, Alpha(C_TEXT, a), kOptions[i].name);
        const std::string tr = std::string(tn(i, tiers[i])) + "→" + tn(i, to[i]);
        TextMid(bold_, 20, px + 40 + TextW(body_, 20, kOptions[i].name), py, c, tr.c_str());
    }
    if (int(ch.size()) > cap) {
        char b[32];
        sprintf_s(b, "另有 %d 项", int(ch.size()) - cap);
        TextMid(body_, 20, x + 2 * cw + 32, y + 3 * kChangeH, Alpha(C_DIM, a), b);
    }
}
// opens on the suggestion asked for; else (host) the first 队友建议; else the set in use; else the first row
void ShenyuanUI::OpenPlans(int wish) {
    plansOpen_ = true; renaming_ = false; delArm_ = -1;
    const auto rows = PlanRows();
    const std::string cur = CurrentPlanName();
    int at = -1;
    for (int r = 0; r < int(rows.size()) && at < 0; ++r) if (rows[r].kind == 3 && (wish >= 0 ? rows[r].idx == wish : !client)) at = r;
    for (int r = 0; r < int(rows.size()) && at < 0; ++r) if (!cur.empty() && (rows[r].kind == 0 || rows[r].kind == 2) && PlanName(rows[r]) == cur) at = r;
    planRow_ = std::max(at, 0);
    planWishN_ = int(std::count_if(rows.begin(), rows.end(), [](const PlanRow& r) { return r.kind == 3; }));
    planScrollTarget_ = 0;
    PlanScroll(rows, true);
    planScroll_ = planScrollTarget_;
    Emit(AbyssUiCue::PanelOpen);
}
std::string ShenyuanUI::CurrentPlanName() const {
    for (int j = 0; j < kCustomSlots; ++j) {
        Tiers c = custom_[j];
        if (Solo()) DropCoop(c);
        if (customUsed_[j] && c == tiers) return customName_[j];
    }
    const int k = PresetOf(tiers, Solo());
    return k >= 0 ? kPresets[k].name : "";
}

void ShenyuanUI::InputPlans(const UiInput& in, ImVec2 m) {
    auto rows = PlanRows();
    // 队友建议 rows come and go while the library is open: the cursor stays on the set it was on
    const int wishN = int(std::count_if(rows.begin(), rows.end(), [](const PlanRow& r) { return r.kind == 3; }));
    if (planWishN_ >= 0 && wishN != planWishN_ && planRow_ >= planWishN_) { planRow_ += wishN - planWishN_; PlanScroll(rows, true); }
    planWishN_ = wishN;
    planRow_ = std::clamp(planRow_, 0, int(rows.size()) - 1);
    const PlanRow cur = rows[planRow_];
    const ImVec2 mc{m.x, m.y >= kPlanTop && m.y <= kPlanBot ? m.y + planScroll_ : -9999.f};   // the mouse on the scrolled rows
    static std::string msg;
    if (renaming_) {   // typing a name: letters go into the name, nothing else reacts
        nametext::Want();   // the host turns the IME on
        for (wchar_t c : in.text) if (Utf8Len(editName_) < kNameMax) editName_ += Utf8(std::wstring(1, c));
        if (in.textBack) PopUtf8(editName_);
        // the pad has no letters: A keeps the name, B drops the edit (E / Q stay letters: only a pad press counts)
        if (in.keyEsc || (in.padActive && in.back)) { renaming_ = false; Emit(AbyssUiCue::Cancel); }
        else if (in.keyEnter || (in.padActive && in.confirm) || (in.click && !Hit(mc, kPanX + 24, cur.y, kPanW - 48, kPlanRowH - 6))) {
            if (cur.kind == 0 && !editName_.empty()) { customName_[cur.idx] = editName_; Save(); }
            renaming_ = false; Emit(AbyssUiCue::Confirm);
        }
        return;
    }
    const int prev = planRow_;
    if (in.up) planRow_ = std::max(0, planRow_ - 1);
    if (in.down) planRow_ = std::min(int(rows.size()) - 1, planRow_ + 1);
    int hover = -1;
    for (int r = 0; r < int(rows.size()); ++r) if (Hit(mc, kPanX + 24, rows[r].y, kPanW - 48, rows[r].h - 6)) hover = r;
    if ((in.mouseMoved || in.click) && hover >= 0) planRow_ = hover;
    if (planRow_ != prev) { delArm_ = -1; Emit(AbyssUiCue::Navigate); if (planRow_ != hover) PlanScroll(rows, true); }
    if (in.wheel) { planScrollTarget_ -= (in.wheel > 0 ? 1 : -1) * kPlanRowH * 1.5f; PlanScroll(rows, false); }
    if (in.back || in.aux || (in.click && hover < 0 && !Hit(m, kPanX, kPanY, kPanW, kPanH))) {
        plansOpen_ = false; Emit(AbyssUiCue::PanelClose); return;
    }
    const PlanRow r = rows[planRow_];
    if (r.kind == 3) {   // a teammate's set: the host answers it here; a teammate seconds someone else's or takes back its own
        const Suggestion pick = suggestions[r.idx];
        const auto labels = WishButtons(r);
        int button = -1;
        for (int k = 0; k < int(labels.size()); ++k)
            if (in.click && Hit(mc, WishButtonX(labels, k), r.y + (kPlanRowH - 6 - kRowBtnH) / 2, WishButtonW(labels[k]), kRowBtnH)) button = k;
        if (!client) {
            const bool yes = in.confirm || in.second || in.overwrite || button == 0, no = (in.veto && !in.aux) || in.coarseRight || in.del || button == 1;
            if (yes || no) AnswerWish(pick, yes);
            return;
        }
        if (!in.confirm && button != 0) return;
        if (party[pick.member].self) {
            ownOption = -1;
            if (onSuggest) onSuggest(-1, 0);
            Toast("已撤回建议"); Emit(AbyssUiCue::Cancel);
            return;
        }
        Tiers t;
        PlanTiers(r, t);
        if (t == tiers) { Toast("房主现在就是这套", true); Emit(AbyssUiCue::LayerLimit); return; }
        ownOption = kOptionCount; ownTier = 0;
        if (onSuggestPlan) onSuggestPlan(t, pick.planName);
        msg = "也向房主建议了「" + pick.planName + "」"; Toast(msg.c_str());
        Emit(AbyssUiCue::Confirm);
        return;
    }
    // the row's buttons (the player's sets only): 重命名 / 覆盖 / 删除, right-aligned
    int button = -1;
    if (r.kind == 0) for (int k = 0; k < 3; ++k) if (in.click && Hit(mc, PlanButtonX(k, delArm_ == planRow_), r.y + (kPlanRowH - 6 - kRowBtnH) / 2, PlanButtonW(k, delArm_ == planRow_), kRowBtnH)) button = k;
    if (r.kind == 0 && (in.rename || button == 0)) { renaming_ = true; editName_ = customName_[r.idx]; delArm_ = -1; Emit(AbyssUiCue::Confirm); return; }
    if (r.kind == 0 && (in.overwrite || button == 1)) {
        if (!CurseCount(tiers)) { Toast("没有开启的诅咒", true); Emit(AbyssUiCue::LayerLimit); return; }
        custom_[r.idx] = tiers; Save(); Emit(AbyssUiCue::Confirm); delArm_ = -1;
        msg = "已覆盖「" + customName_[r.idx] + "」"; Toast(msg.c_str());
        return;
    }
    if (r.kind == 0 && (in.del || button == 2)) {
        if (delArm_ != planRow_) { delArm_ = planRow_; Emit(AbyssUiCue::LayerLimit); return; }   // a second press deletes
        msg = "已删除「" + customName_[r.idx] + "」";
        for (int j = r.idx; j + 1 < kCustomSlots; ++j) { custom_[j] = custom_[j + 1]; customUsed_[j] = customUsed_[j + 1]; customName_[j] = customName_[j + 1]; }
        custom_[kCustomSlots - 1] = {}; customUsed_[kCustomSlots - 1] = false; customName_[kCustomSlots - 1].clear();
        Save(); Emit(AbyssUiCue::LayerChange); Toast(msg.c_str()); delArm_ = -1;
        return;
    }
    if (!in.confirm && !(in.click && hover == planRow_)) return;
    if (r.kind == 1) {   // save the board as a new set, then let the player name it
        if (!CurseCount(tiers)) { Toast("没有开启的诅咒", true); Emit(AbyssUiCue::LayerLimit); return; }
        int j = 0;
        while (customUsed_[j]) ++j;
        int n = 1;
        for (bool taken = true; taken; ++n) {
            taken = false;
            for (int k = 0; k < kCustomSlots; ++k) if (customUsed_[k] && customName_[k] == "我的方案 " + std::to_string(n)) taken = true;
            if (!taken) break;
        }
        custom_[j] = tiers; customUsed_[j] = true; customName_[j] = "我的方案 " + std::to_string(n);
        Save(); Emit(AbyssUiCue::Confirm);
        rows = PlanRows();
        for (int k = 0; k < int(rows.size()); ++k) if (rows[k].kind == 0 && rows[k].idx == j) planRow_ = k;
        PlanScroll(rows, true);
        renaming_ = true; editName_ = customName_[j];
        return;
    }
    UsePlan(r);
}

void ShenyuanUI::InputDialog(const UiInput& in, ImVec2 m) {
    const int prev = dialogFocus_;
    if (in.left || in.up) dialogFocus_ = 0;
    if (in.right || in.down) dialogFocus_ = 1;
    const DialogBox box = Dialog();
    const bool first = Hit(m, 700, box.btnY, 240, 58), second = Hit(m, 980, box.btnY, 240, 58);
    if (in.mouseMoved) { if (first) dialogFocus_ = 0; if (second) dialogFocus_ = 1; }
    if (prev != dialogFocus_) Emit(AbyssUiCue::Navigate);
    if (in.back) { dialog_ = false; Emit(AbyssUiCue::Cancel); return; }
    if (in.confirm || in.commit || (in.click && (first || second))) {
        if (in.click) dialogFocus_ = first ? 0 : 1;
        if (dialogFocus_ == 1) { dialog_ = false; Emit(AbyssUiCue::Cancel); return; }
        Emit(AbyssUiCue::SecondConfirm);
        dialogPressed_ = true;
        toastT_ = 0;
        const bool drawn = brave && !client;
        const Tiers run = drawn ? DrawBrave(BraveShown(), Solo(), braveBans) : tiers;   // 勇敢举动: drawn now, shown after departure
        if (onCommit && !onCommit(run, drawn, drawn ? ShownBanCount() : 0, drawn ? 0 : Push())) { if (toastT_ <= 0) Toast("出击失败，请再试一次", true); dialog_ = false; return; }
        Save(); dialog_ = false; Close();
    }
}

void ShenyuanUI::Adopt(bool accept) {
    const Suggestion* s = nullptr;
    for (const auto& sg : suggestions) if (focus_ >= 0 && sg.option == focus_) { s = &sg; break; }
    if (!s) {   // the cursor is not on a suggestion: go to the oldest first, so an answer always has a target in sight
        int old = -1;   // a whole set: the library opens on its 队友建议 row
        for (int k = 0; k < int(suggestions.size()); ++k) {
            const Suggestion& sg = suggestions[k];
            if (sg.option >= 0 && sg.option <= kOptionCount && sg.member > 0 && sg.member < int(party.size()) && (old < 0 || WishAge(sg) > WishAge(suggestions[old]))) old = k;
        }
        if (old >= 0 && IsPlan(suggestions[old])) OpenPlans(old);
        else if (old >= 0) focus_ = suggestions[old].option;
        return;
    }
    AnswerWish(*s, accept);
}

void ShenyuanUI::AnswerWish(const Suggestion& s, bool accept) {
    const Suggestion pick = s;   // a copy: answering takes it off the list
    if (pick.option < 0 || pick.option > kOptionCount) return;
    static std::string msg;
    const std::string who = pick.member > 0 && pick.member < int(party.size()) ? party[pick.member].name : std::string("队友");
    if (IsPlan(pick)) {
        if (accept) {
            Tiers t = pick.plan;
            DropLocked(t);
            ApplyTiers(t, pick.planName);
            msg = "采纳了" + who + "的方案「" + pick.planName + "」：深渊 " + std::to_string(Level(Total()));
        } else { Emit(AbyssUiCue::Cancel); msg = "驳回了" + who + "的方案「" + pick.planName + "」"; }
        Toast(msg.c_str());
        if (onVerdict) onVerdict(pick.id, pick.serial, accept);
        suggestions.erase(std::remove_if(suggestions.begin(), suggestions.end(), [&](const Suggestion& x) { return x.id == pick.id && x.serial == pick.serial && x.member == pick.member && x.option == pick.option; }), suggestions.end());
        return;
    }
    if (accept) {
        const Tiers old = tiers;
        const int before = Level(Total());
        tiers[pick.option] = uint8_t(std::clamp(pick.tier, 0, int(kOptions[pick.option].tiers)));
        if (tiers[pick.option] && !Unlocked(tiers, pick.option)) tiers[kOptions[pick.option].req] = std::max<uint8_t>(tiers[kOptions[pick.option].req], 1);
        DropLocked(tiers);
        for (int i = 0; i < kOptionCount; ++i) if (old[i] != tiers[i]) { fx_[i] = 0; fxDir_[i] = tiers[i] > old[i] ? 1 : -1; }
        Save();
        Emit(Level(Total()) > before ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
        msg = "采纳了" + who + "的建议：" + (pick.tier ? TierText(pick.option, pick.tier) : std::string("关掉") + kOptions[pick.option].name);
    } else {
        Emit(AbyssUiCue::Cancel);
        msg = "驳回了" + who + "的建议";
    }
    Toast(msg.c_str());
    answers_.push_back({pick.member, pick.option, accept, 0});
    focus_ = pick.option;
    if (onVerdict) onVerdict(pick.id, pick.serial, accept);
    suggestions.erase(std::remove_if(suggestions.begin(), suggestions.end(), [&](const Suggestion& x) { return x.id == pick.id && x.serial == pick.serial; }), suggestions.end());
}

void ShenyuanUI::DrawStill(ImDrawList* dl, ImVec2 screen, float a, float dim) {
    if (!dl || a <= 0) return;
    Begin(dl, sp_, screen);
    still_ = true;
    const float time = time_;
    time_ = std::max(time_, 5.f);   // a 出击 pressed while the tiles were still rising: the still shows them risen
    DrawBackground(a);
    DrawHeader(a);
    DrawBoard(a);
    DrawPanel(a);
    // locked in, so it reads as a picture, not a page: a shade over it (a lower alpha let the links between
    // tiles show through the tiles they pass behind)
    if (dim > 0) g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, .58f * std::min(dim, 1.f) * a));
    time_ = time;
    still_ = false;
}

// ============================================================ drawing
void ShenyuanUI::DrawBackground(float a) {
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, closing_ || still_ ? a : 1.f));   // the still fades out over the native ready check
    Img(g.sp->Get("SY_BACKGROUND") ? "SY_BACKGROUND" : "ETERNAL_BACKGROUND", 0, 0, kW, kH, Tint(255, 255, 255, a));
}

void ShenyuanUI::DrawHeader(float a) {
    const float slide = (1 - a) * -20;
    Img(g.sp->Get("SY_TITLE_VEIL") ? "SY_TITLE_VEIL" : "ETERNAL_TITLE_VEIL", 70, 16 + slide, 500, 145, Tint(255, 255, 255, .8f * a));
    Text(bold_, 42, 122, 50 + slide, Alpha(C_TEXT, a), "深渊");
    Spaced(body_, 12, 126, 122 + slide, Alpha(C_DIM, .8f * a), "ABYSS", 5.5f);
    g.dl->AddRectFilledMultiColor(g.P(100, 158), g.P(1820, 160), Tint(196, 112, 150, 0), Tint(196, 112, 150, .42f * a),
                                  Tint(196, 112, 150, .42f * a), Tint(196, 112, 150, 0));
}

// ---- co-op room: 永夜's way instead of standing bubbles. A suggestion is
// an avatar pin on its tile with the tiers it would change ringed; its words float up only for a moment when it
// arrives; the panel and the footer name it when the cursor is on that tile, and only there can it be answered.
void ShenyuanUI::TickParty(float dt) {
    std::vector<Seen> next;
    for (const auto& s : suggestions) {
        Seen n{s.member, s.option, s.tier, s.id, s.serial, wishAge0_};
        for (const auto& o : seen_)
            if (s.id ? o.id == s.id && o.serial == s.serial : o.member == s.member && o.option == s.option && o.tier == s.tier) { n.age = o.age + dt; break; }
        next.push_back(n);
    }
    seen_.swap(next);
    for (auto& v : answers_) v.t += dt;
    answers_.erase(std::remove_if(answers_.begin(), answers_.end(), [](const Answer& v) { return v.t > kAnswerLife; }), answers_.end());
}

float ShenyuanUI::WishAge(const Suggestion& s) const {
    for (const auto& o : seen_)
        if (s.id ? o.id == s.id && o.serial == s.serial : o.member == s.member && o.option == s.option && o.tier == s.tier) return o.age;
    return wishAge0_;
}

std::string ShenyuanUI::WishText(const Suggestion& s) const {
    if (!s.tier) return "关掉";
    return kOptions[s.option].tiers > 1 ? std::string("开到 ") + kTierName[TierStep(s.option, s.tier)] : std::string("开启");
}

// pins sit on the tile's top-left corner (a whole set: on the 方案 button), one after another (oldest first)
ImVec2 ShenyuanUI::PinAt(const Suggestion& s) const {
    int k = 0;
    for (const auto& o : suggestions)
        if (&o != &s && o.option == s.option && o.member > 0 && o.member < int(party.size()) && (WishAge(o) > WishAge(s) || (WishAge(o) == WishAge(s) && &o < &s))) ++k;
    if (IsPlan(s)) return {kPlanBtnX + 4 + k * 22.f, kToolY + 2};
    const Slot& sl = Layout().slot[s.option];
    return {sl.x + 4 + k * 22.f, sl.y + 4};
}

const ShenyuanUI::Suggestion* ShenyuanUI::PlanWish() const {
    const Suggestion* w = nullptr;
    for (const auto& s : suggestions)
        if (IsPlan(s) && s.member > 0 && s.member < int(party.size()) && (!w || WishAge(s) > WishAge(*w))) w = &s;
    return w;
}

void ShenyuanUI::Avatar(const Member& m, float cx, float cy, float r, float a, float ring) const {
    if (a <= 0) return;
    const ImU32 mc = m.colour;
    g.dl->AddCircleFilled(g.P(cx, cy), (r + 2) * g.s, Tint(4, 4, 12, .92f * a), 40);
    if (m.avatar) g.dl->AddImageRounded(m.avatar, g.P(cx - r, cy - r), g.P(cx + r, cy + r), {0, 0}, {1, 1}, Tint(255, 255, 255, a), r * g.s);
    else {   // no picture (yet): Steam's blank head and shoulders, in the member's colour
        const int R = int((mc >> IM_COL32_R_SHIFT) & 0xFF), G = int((mc >> IM_COL32_G_SHIFT) & 0xFF), B = int((mc >> IM_COL32_B_SHIFT) & 0xFF);
        g.dl->AddCircleFilled(g.P(cx, cy), r * g.s, Tint(R / 4, G / 4, B / 4, a), 40);
        g.dl->PushClipRect(g.P(cx - r, cy - r), g.P(cx + r, cy + r), true);
        g.dl->AddCircleFilled(g.P(cx, cy - r * .22f), r * .36f * g.s, Tint(R, G, B, .85f * a), 32);
        g.dl->AddCircleFilled(g.P(cx, cy + r * .95f), r * .72f * g.s, Tint(R, G, B, .85f * a), 40);
        g.dl->PopClipRect();
    }
    if (ring <= 0) return;
    if (r >= 18) {   // the game's ring with its three studs
        const float k = (r + 3) / 70.f;
        Img("MENU_FE_Magic_02", cx - 90 * k, cy - 90 * k, 180 * k, 180 * k, Alpha(mc, ring * a));
    } else g.dl->AddCircle(g.P(cx, cy), (r + 1) * g.s, Alpha(mc, ring * a), 40, 2 * g.s);
}

// A player's name at px centred on cy, cut to maxW. Steam names come as a strip drawn by Windows; without one, the
// name in the page's font when it has every character, else a placeholder until the strip arrives.
float ShenyuanUI::DrawName(const Member& m, float x, float cy, float px, ImU32 col, float maxW) const {
    if (m.nameTex && m.nameEm > 0) {
        const float k = px * kUiEmPerPx / m.nameEm, w = (m.nameW - 4) * k, h = m.nameH * k;
        const float dots = w > maxW ? TextW(body_, px, "…") : 0, shown = std::min(w, maxW - dots);
        const float u1 = (2 * k + shown) / (m.nameW * k), y0 = cy - h * .5f, x0 = x - 2 * k;
        const float al = ((col >> 24) & 0xFF) / 255.f;
        g.dl->AddImage(m.nameTex, g.P(x0 + 1.5f, y0 + 2), g.P(x + shown + 1.5f, y0 + h + 2), {0, 0}, {u1, 1}, Tint(0, 0, 0, .78f * al));
        g.dl->AddImage(m.nameTex, g.P(x0, y0), g.P(x + shown, y0 + h), {0, 0}, {u1, 1}, col);
        if (dots > 0) TextMid(body_, px, x + shown, cy, col, "…");
        return shown + dots;
    }
    const std::string s = Fit(bold_, px, AllGlyphs(bold_, m.name) ? m.name : std::string("……"), maxW);
    TextMid(bold_, px, x, cy, col, s.c_str());
    return TextW(bold_, px, s.c_str());
}

// header: everyone in the room, as 永夜's cards (avatar in the game's ring, name, what they are doing, a hairline).
// The cards keep to the strip left of the top-right plates (with 5–6 players they covered 勇敢举动 / 方案);
// a crowded room narrows them, with a smaller avatar.
void ShenyuanUI::DrawParty(float a) {
    const int n = int(party.size());
    float right = (client ? kPlanBtnX : kBraveX) - 16;
    if (client && Hidden()) right -= 18 + TextW(body_, 20, "房主开了勇敢举动");   // DrawPlansButton's line left of 方案
    const float x0 = 300, step = std::min(232.f, (right - x0) / float(std::max(n, 1))), cy = 96;
    const bool tight = step < 200;
    const float ax = tight ? 22.f : 26.f, ar = tight ? 19.f : 22.f, tx = tight ? 48.f : 58.f, tw = step - tx - 16;
    for (int k = 0; k < n; ++k) {
        const Member& p = party[k];
        const float x = x0 + k * step;
        const Suggestion* wish = nullptr;
        if (k) for (const auto& s : suggestions) if (s.member == k && s.option >= 0 && s.option <= kOptionCount) { wish = &s; break; }
        const float age = wish ? WishAge(*wish) : 99;
        const float hop = age < .4f ? std::sin(age / .4f * IM_PI) * 6 : 0;
        if (age < kBubbleLife) SoftDot(x + ax, cy, 96, Alpha(p.colour, .2f * a));
        Avatar(p, x + ax, cy - hop, ar, a);
        DrawName(p, x + tx, cy - 13, 21, Alpha(C_TEXT, a), tw);
        std::string status = p.status;
        ImU32 sc = C_DIM;
        if (wish) {
            status = std::string(p.self ? "你建议 " : "建议 ") +
                     (IsPlan(*wish) ? "方案「" + wish->planName + "」" : wish->tier ? TierText(wish->option, wish->tier) : std::string("关掉") + kOptions[wish->option].name);
            sc = p.colour;
        }
        Text(body_, 20, x + tx, cy + 2, Alpha(sc, .95f * a), Fit(body_, 20, status, tw).c_str());
        g.dl->AddRectFilledMultiColor(g.P(x + 8, cy + 34), g.P(x + step - 22, cy + 36), Alpha(p.colour, .5f * a), Alpha(p.colour, .04f * a),
                                      Alpha(p.colour, .04f * a), Alpha(p.colour, .5f * a));
    }
}

// a suggestion's words float over its pin for a few seconds when it arrives, then the pin alone stays
void ShenyuanUI::DrawWishes(float a) {
    struct Box { float x0, y0, w, h; };
    std::vector<Box> placed;
    std::vector<const Suggestion*> order;
    for (const auto& s : suggestions)
        if (s.member > 0 && s.member < int(party.size()) && s.option >= 0 && s.option <= kOptionCount && WishAge(s) < kBubbleLife) order.push_back(&s);
    std::stable_sort(order.begin(), order.end(), [&](const Suggestion* l, const Suggestion* r) { return WishAge(*l) > WishAge(*r); });
    for (const Suggestion* s : order) {
        const Member& m = party[s->member];
        const float t = WishAge(*s), al = a * Clamp01(t / .2f) * Clamp01((kBubbleLife - t) / .5f);
        const bool plan = IsPlan(*s);
        if (plan && plansT_ > 0) continue;
        ImVec2 pin = PinAt(*s);
        if (!plan) pin.y -= scroll_;
        if ((!plan && (pin.y < kViewTop || pin.y > kViewBot)) || al <= 0) continue;
        const std::string text = (s->quip.empty() ? std::string() : s->quip + "　") + "→ " + (plan ? "方案「" + s->planName + "」" : WishText(*s));
        const float wFull = m.nameTex && m.nameEm > 0 ? (m.nameW - 4) * 20 * kUiEmPerPx / m.nameEm : TextW(bold_, 20, AllGlyphs(bold_, m.name) ? m.name.c_str() : "……");
        const float wName = std::min(wFull, 160.f), wSep = TextW(body_, 20, "："), wText = TextW(body_, 20, text.c_str());
        const float w = 14 + wName + wSep + wText + 14, h = 40, rise = (1 - EaseBack(t / .28f)) * 10;
        const float x0 = plan ? std::clamp(pin.x - w * .5f, kPanX, 1900 - w) : std::clamp(pin.x - w * .28f, kListX - 24, kListX + kListW + 24 - w);
        float y0 = plan ? kToolY + kToolH + 14 : pin.y - 26 - h;
        const float home = y0;
        for (int pass = 0; pass < 8; ++pass) {   // older bubbles keep their place, newer ones step up
            bool moved = false;
            for (const Box& p : placed)
                if (x0 < p.x0 + p.w + 4 && p.x0 < x0 + w + 4 && y0 < p.y0 + p.h + 4 && p.y0 < y0 + h + 4) { y0 = plan ? p.y0 + p.h + 6 : p.y0 - 6 - h; moved = true; }
            if (!moved) break;
        }
        placed.push_back({x0, y0, w, h});
        y0 += rise;
        const ImU32 bg = Tint(10, 10, 24, .94f * al), edge = Alpha(m.colour, .9f * al);
        const float tx = std::clamp(pin.x, x0 + 12, x0 + w - 12);
        if (std::abs(y0 - rise - home) > 1) g.dl->AddLine(g.P(pin.x, plan ? pin.y + 14 : pin.y - 14), g.P(tx, plan ? y0 : y0 + h), Alpha(m.colour, .5f * al), 1.2f * g.s);
        g.dl->AddRectFilled(g.P(x0, y0), g.P(x0 + w, y0 + h), bg, 6 * g.s);
        g.dl->AddRect(g.P(x0, y0), g.P(x0 + w, y0 + h), edge, 6 * g.s, 0, 1.3f * g.s);
        g.dl->AddRectFilled(g.P(x0 + 1, y0 + 6), g.P(x0 + 4, y0 + h - 6), edge);
        if (std::abs(y0 - rise - home) <= 1) {
            if (plan) g.dl->AddTriangleFilled(g.P(tx - 7, y0 + 1), g.P(tx + 7, y0 + 1), g.P(tx, y0 - 8), bg);
            else g.dl->AddTriangleFilled(g.P(tx - 7, y0 + h - 1), g.P(tx, y0 + h + 8), g.P(tx + 7, y0 + h - 1), bg);
        }
        float cx = x0 + 14;
        const float cy = y0 + h * .5f;
        cx += DrawName(m, cx, cy, 20, Alpha(m.colour, al), 160);
        TextMid(body_, 20, cx, cy, Alpha(C_DIM, al), "：");
        TextMid(body_, 20, cx + wSep, cy, Alpha(C_TEXT, al), text.c_str());
    }
}

void ShenyuanUI::DrawFooter(float a) {
    std::string t;
    const auto rows = plansOpen_ ? PlanRows() : std::vector<PlanRow>{};
    const bool onWish = plansOpen_ && rows[std::clamp(planRow_, 0, int(rows.size()) - 1)].kind == 3;
    if (BanPicking()) {   // 勇敢举动's 禁用 on the tiles
        t = padHints_ ? padname::Line("方向键 选择    A 禁用 / 解除    B 完成", padSony_) : "方向键 选择    左键 / Enter 禁用 / 解除    Esc 完成";
        Text(body_, 21, 116, 1012, Alpha(C_TEXT, .72f * a), t.c_str());
        return;
    }
    if (Hidden() && !plansOpen_) {   // 勇敢举动
        t = client ? (padHints_ ? (hostChosen ? "房主开了勇敢举动    Start 去准备    B 返回" : "房主开了勇敢举动    Start 催房主    B 返回")
                                : (hostChosen ? "房主开了勇敢举动    F 去准备    Esc 返回" : "房主开了勇敢举动    F 催房主    Esc 返回"))
                   : focus_ == kRowBan ? (padHints_ ? "上下 选择    A 禁用    Start 出击    B 返回" : "上下 选择    Enter 禁用    F 出击    Esc 返回")
                   : padHints_ ? "上下 选择    左右 / LB RB 调深渊等级    A 确定    Start 出击    B 返回"
                               : "上下 选择    左右 / 滚轮 调深渊等级    Enter 确定    F 出击    Esc 返回";
        if (padHints_) t = padname::Line(t, padSony_);
        Text(body_, 21, 116, 1012, Alpha(C_TEXT, .72f * a), t.c_str());
        return;
    }
    if (onWish)   // a 队友建议 row
        t = client ? (padHints_ ? "上下 选择    A 也建议 / 撤回" : "上下 选择    Enter / 按钮 也建议 / 撤回")
                   : (padHints_ ? "上下 选择    A / X 采纳    RB 驳回" : "上下 选择    Enter / X 采纳    V 驳回");
    else if (plansOpen_) {   // the focused row's own keys: 重命名 / 覆盖 / 删除 only on the player's sets
        const int kind = rows[std::clamp(planRow_, 0, int(rows.size()) - 1)].kind;
        const char* use = kind == 1 ? "保存" : client ? "建议房主用" : "套用";
        t = renaming_ ? (padHints_ ? "A 确定    B 取消" : "输入名字    Enter 确定    Esc 取消")
          : padHints_ ? std::string("上下 选择    A ") + use + (kind == 0 ? "    X 覆盖    Y 删除" : "")
                      : std::string("上下 选择    Enter / 左键 ") + use + (kind == 0 ? "    F2 重命名    X 覆盖    Del 删除" : "");
    }
    else if (client)
        t = padHints_ ? (hostChosen ? "方向键 选择    A 建议加一档    LB 建议减一档    Start 去准备    B 返回" : "方向键 选择    A 建议加一档    LB 建议减一档    Start 催房主    B 返回")
                      : (hostChosen ? "方向键 选择    左键 / Enter 建议加一档    右键 / [ 建议减一档    F 去准备    Esc 返回"
                                    : "方向键 选择    左键 / Enter 建议加一档    右键 / [ 建议减一档    F 催房主    Esc 返回");
    else {
        const bool pk = PushHere();   // 手动强度
        t = padHints_ ? std::string("方向键 选择    A 加一档    LB 减一档    ") + (pk ? "LT RT 敌人强度    " : "") + "Start 出击    B 返回"
                      : std::string("方向键 选择    左键 / Enter 加一档    右键 / [ 减一档    ") + (pk ? "Z / C 敌人强度    " : "") + "F 出击    Esc 返回";
    }
    if (padHints_) t = padname::Line(t, padSony_);
    Text(body_, 21, 116, 1012, Alpha(C_TEXT, .72f * a), t.c_str());
    if (party.empty() || client || suggestions.empty() || plansOpen_) return;
    // host: on a suggested tile, who wants what and what it does to the score, then the keys in the host's gold;
    // elsewhere one key takes the cursor to the oldest suggestion
    const Suggestion* s = nullptr;
    int others = 0;
    for (const auto& sg : suggestions)
        if (focus_ >= 0 && sg.option == focus_ && sg.member > 0 && sg.member < int(party.size())) { if (!s) s = &sg; else ++others; }
    const float cy = 1012 + 21 * .54f;
    if (!s) {
        char b[48];
        sprintf_s(b, "X 查看队友建议（%d）", int(suggestions.size()));
        TextMid(body_, 21, 1810, cy, Alpha(C_GOLD, .85f * a), padHints_ ? padname::Line(b, padSony_).c_str() : b, 1);
        return;
    }
    const std::string keyLine = padHints_ ? padname::Line("X 采纳    RB 驳回", padSony_) : "X 采纳    V 驳回";
    const char* keys = keyLine.c_str();
    Tiers after = tiers;
    after[s->option] = uint8_t(std::clamp(s->tier, 0, int(kOptions[s->option].tiers)));
    if (after[s->option] && !Unlocked(after, s->option)) after[kOptions[s->option].req] = std::max<uint8_t>(after[kOptions[s->option].req], 1);
    DropLocked(after);
    char b[96];
    if (Level(BoardTotal(after)) != Level(Total())) sprintf_s(b, "　深渊 %d → %d", Level(Total()), Level(BoardTotal(after)));
    else sprintf_s(b, "　%d 分 → %d 分", Total(), BoardTotal(after));
    std::string tail = b;
    if (others) tail += "，另有 " + std::to_string(others) + " 条";
    const Member& m = party[s->member];
    const std::string what = " 建议 " + WishText(*s);
    const float kw = TextW(body_, 21, keys), ww = TextW(body_, 21, what.c_str()), tw = TextW(body_, 21, tail.c_str());
    float x = 1810 - kw - 40 - tw - ww - std::min(TextW(bold_, 21, m.name.c_str()), 150.f);
    x += DrawName(m, x, cy, 21, Alpha(m.colour, a), 150);
    TextMid(body_, 21, x, cy, Alpha(C_TEXT, .85f * a), what.c_str()); x += ww;
    TextMid(body_, 21, x, cy, Alpha(C_DIM, a), tail.c_str());
    TextMid(body_, 21, 1810, cy, Alpha(C_HOST, (.75f + .25f * std::sin(time_ * 3.f)) * a), keys, 1);
}

void ShenyuanUI::DrawBoard(float a) {
    if (Hidden() && !BanPicking()) { DrawBraveBoard(a); return; }
    const bool ban = BanPicking();   // the tiles as 禁用 picks: no tiers, the banned ones struck through
    const Board& b = Layout();
    const ImVec2 off0 = g.off;
    g.dl->PushClipRect(g.P(kListX - 40, kViewTop), g.P(kListX + kListW + 40, kViewBot), true);
    g.off.y -= scroll_ * g.s;
    for (const GroupBox& gb : b.groups) {
        const float ga = a * Rise(time_, gb.y + kTileDrop, gb.x);   // with the group's first tile
        int pts = 0;
        for (int i = 0; i < kOptionCount; ++i) if (kOptions[i].group == gb.gr) pts += OptionPoints(i, tiers[i]);
        const bool shut = gb.gr == Group::Team && Solo();   // the whole group is locked in solo; say so where the points would be
        if (!gb.cont) TextMid(bold_, 22, gb.x, gb.y + 8, Alpha(shut ? C_DIM : C_GOLD, ga), kGroupName[int(gb.gr)]);
        if (shut) TextMid(body_, 20, gb.x + gb.w, gb.y + 8, Alpha(C_DIM, ga), "仅限多人出击", 1);
        if (pts && !ban && !gb.cont) { char s[24]; sprintf_s(s, "+%d", pts); TextMid(body_, 20, gb.x + gb.w, gb.y + 8, Col(TierRgb(0, 3), .9f * ga), s, 1); }
        g.dl->AddRectFilledMultiColor(g.P(gb.x, gb.y + 22), g.P(gb.x + gb.w, gb.y + 23), Tint(204, 182, 128, .5f * ga),
                                      Tint(204, 182, 128, .05f * ga), Tint(204, 182, 128, .05f * ga), Tint(204, 182, 128, .5f * ga));
    }
    // a prerequisite and what it unlocks: a link across the gap
    for (int i = 0; i < kOptionCount; ++i) {
        const int r = kOptions[i].req;
        if (r < 0) continue;
        const Slot &p = b.slot[r], &q = b.slot[i];
        const float in = Rise(time_, q.y, q.x);   // with the tile it leads to
        const float y = p.y + kTile / 2 + (1 - in) * kRiseDrop, open = (ban ? !BanBlocked(braveBans, r, Solo()) : tiers[r] > 0) ? 1.f : .35f;
        Line(p.x + kTile + 1, y, q.x - 1, y, Tint(204, 182, 128, .85f * open * a * in), 3);
        Diamond((p.x + kTile + q.x) / 2, y, 5, Tint(204, 182, 128, open * a * in));
    }
    for (int i = 0; i < kOptionCount; ++i) if (Shown(i)) DrawTile(i, a);
    // the still (hand-off) skips the marks but must still restore the offset and pop the band's clip below: it
    // returned here with both left set, so the panel and the waiting line under the board were clipped away
    if (!still_) {
        // the selection brackets glide between tiles
        if (focus_ >= 0) {
            const Slot& s = b.slot[focus_];
            if (cursor_.x < 0) cursor_ = {s.x, s.y};
            const float k = 1 - std::exp(-dt_ * 20.f);
            cursor_.x += (s.x - cursor_.x) * k; cursor_.y += (s.y - cursor_.y) * k;
            const float o = 7 + .8f * std::sin(time_ * 4.f), in = Rise(time_, s.y, s.x);
            Brackets(cursor_.x - o, cursor_.y - o + (1 - in) * kRiseDrop, kTile + 2 * o, kTile + 2 * o, Tint(236, 226, 255, .95f * a * in));
        } else cursor_ = {-1, -1};
        // a teammate's screen: where the host is, a gold bracket and their avatar on the tile's lower left
        if (client && !party.empty() && party[0].focus >= 0 && party[0].focus < kOptionCount) {
            const Slot& s = b.slot[party[0].focus];
            const float pulse = .5f + .5f * std::sin(time_ * 3.f), in = Rise(time_, s.y, s.x), dy = (1 - in) * kRiseDrop;
            Brackets(s.x - 4, s.y - 4 + dy, kTile + 8, kTile + 8, Alpha(C_HOST, (.45f + .3f * pulse) * a * in));
            Avatar(party[0], s.x + 4, s.y + kTile - 4 + dy, 12, a * in);
        }
        // suggestions: a pin per teammate on the tile's top-left corner; the tiers it would change ringed in their colour
        for (const auto& sg : suggestions) {
            if (sg.member <= 0 || sg.member >= int(party.size()) || sg.option < 0 || sg.option >= kOptionCount) continue;
            const Member& p = party[sg.member];
            const Option& o = kOptions[sg.option];
            const Slot& s = b.slot[sg.option];
            const float age = WishAge(sg), appear = Ease(age / .3f) * Rise(time_, s.y, s.x), pulse = .7f + .3f * std::sin(time_ * 3.2f);
            const int now = tiers[sg.option], to = std::clamp(sg.tier, 0, int(o.tiers));
            for (int k = std::min(now, to); k < std::max(now, to); ++k) {
                const float gx = s.x + kTile / 2 + (k - (o.tiers - 1) / 2.f) * 15.f, gy = s.y + kTile, r = 9.5f;
                if (to > now) Diamond(gx, gy, 5.f, Alpha(p.colour, .55f * appear * a));
                g.dl->AddQuad(g.P(gx, gy - r), g.P(gx + r, gy), g.P(gx, gy + r), g.P(gx - r, gy), Alpha(p.colour, pulse * appear * a), 1.6f * g.s);
            }
            const ImVec2 pin = PinAt(sg);
            const float drop = EaseBack(age / .32f), al = a * Clamp01(age / .15f) * Rise(time_, s.y, s.x), py = pin.y - (1 - drop) * 16;
            const float spin = time_ * (to > now ? 1.2f : -1.2f);
            ImgRot(to > now ? "MENU_FE_LockOn_00" : "MENU_FE_LockOn_01", pin.x, py, 19.f / 61.f, spin, Tint(255, 255, 255, .45f * pulse * al));
            Avatar(p, pin.x, py, 11, al);
        }
        // the host's answer plays once on the tile: taken in with a gold ring, or knocked off
        for (const Answer& v : answers_) {
            if (v.member <= 0 || v.member >= int(party.size()) || v.option < 0 || v.option >= kOptionCount) continue;
            const Slot& s = b.slot[v.option];
            const float t = v.t, px = s.x + 4, py = s.y + 4;
            if (v.yes) {
                const float sink = Clamp01(t / .35f), ring = Clamp01(t / .9f), k = .1f + .22f * Ease(ring);
                if (sink < 1) Avatar(party[v.member], px + sink * (kTile / 2 - 4), py + sink * (kTile / 2 - 4), 11 * (1 - sink), a * (1 - sink));
                Img("MENU_FE_Magic_02", s.x + kTile / 2 - 90 * k, s.y + kTile / 2 - 90 * k, 180 * k, 180 * k, Alpha(C_HOST, (1 - ring) * a));
            } else Avatar(party[v.member], px + t * 30, py + t * t * 160, 11, a * Clamp01(1 - t / .9f), .6f);
        }
    }
    g.off = off0;
    g.dl->PopClipRect();
    // more above / below: the board fades into the edge; a thin bar shows where the view is
    if (kScrollMax > 0) {
        const ImU32 clear = Tint(6, 5, 14, 0);
        const float up = Clamp01(scroll_ / 40), dn = Clamp01((kScrollMax - scroll_) / 40);
        if (up > 0) g.dl->AddRectFilledMultiColor(g.P(kListX - 40, kViewTop), g.P(kListX + kListW + 40, kViewTop + 44),
                                                 Tint(6, 5, 14, .9f * up * a), Tint(6, 5, 14, .9f * up * a), clear, clear);
        if (dn > 0) g.dl->AddRectFilledMultiColor(g.P(kListX - 40, kViewBot - 44), g.P(kListX + kListW + 40, kViewBot),
                                                 clear, clear, Tint(6, 5, 14, .9f * dn * a), Tint(6, 5, 14, .9f * dn * a));
        const float rx = kListX + kListW + 24, r0 = kViewTop + 12, r1 = kViewBot - 12, len = r1 - r0;
        const float th = len * (kViewBot - kViewTop) / (kViewBot - kViewTop + kScrollMax), ty = r0 + (len - th) * scroll_ / kScrollMax;
        Rect(rx - 1, r0, rx + 1, r1, Tint(120, 114, 148, .28f * a));
        Rect(rx - 2, ty, rx + 2, ty + th, Tint(204, 182, 128, .75f * a));
    }
    // 出击
    if (still_) return;   // the hand-off draws its own 出击 plate
    const float cy = kBtnY + kBtnH * .5f;
    Plate(kGoX, kBtnY, kGoW, kBtnH, a / .78f * .9f);
    if (focus_ == kRowGo) Cursor(kGoX - 4, kBtnY - 4, kGoW + 8, kBtnH + 8, Tint(170, 140, 255, .9f * a));
    TextMid(bold_, 27, kGoX + kGoW / 2, cy, Alpha(C_TEXT, a), ban ? "完成" : client ? (hostChosen ? "去准备" : "催房主出击") : "踏入深渊", .5f);
}

void ShenyuanUI::DrawTile(int i, float a0) {
    const Slot& s0 = Layout().slot[i];
    const Option& o = kOptions[i];
    const bool ban = BanPicking(), banned = ban && Banned(braveBans, i);
    const int t = ban ? 0 : tiers[i];
    const bool on = t > 0, locked = ban ? !banned && BanBlocked(braveBans, i, Solo()) : !Available(tiers, i, Solo()), focused = focus_ == i;
    // on open the tiles rise in one after another
    const float in = Rise(time_, s0.y, s0.x), a = a0 * in;
    const float f = Clamp01(fx_[i] / .25f), pop = fxDir_[i] > 0 ? 1 + .08f * std::sin(f * IM_PI) : 1;
    const float S = kTile * pop, x = s0.x - (S - kTile) / 2, y = s0.y + (1 - in) * kRiseDrop - (S - kTile) / 2;
    const Rgb tc = TierRgb(i, t);
    // the square: dark when off, filled with the tier colour when on
    if (on) for (int k = 1; k <= 4; ++k) Rect(x - 3 * k, y - 3 * k, x + S + 3 * k, y + S + 3 * k, Col(tc, (.05f + .02f * t) * a));
    const Rgb top = on ? Mix(tc, {20, 14, 30}, .55f) : Rgb{30, 27, 44}, bot = on ? Mix(tc, {10, 6, 16}, .82f) : Rgb{14, 12, 22};
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + S, y + S), Col(top, .97f * a), Col(top, .97f * a), Col(bot, .97f * a), Col(bot, .97f * a));
    g.dl->AddRect(g.P(x, y), g.P(x + S, y + S), on ? Col(Mix(tc, {255, 255, 255}, .25f), a) : Tint(120, 114, 148, (focused ? .8f : .45f) * a), 0, 0, (on ? 2.f : 1.2f) * g.s);
    const ImU32 ic = locked || banned ? Tint(90, 86, 108, (banned ? .8f : .5f) * a) : on ? Tint(255, 250, 244, a) : focused ? Tint(214, 208, 224, a) : Tint(156, 150, 172, .9f * a);
    Glyph(bold_, i, x + S / 2, y + S / 2 + 2, S * .64f, ic);
    if (banned) BanMark(x, y, S, a);
    if (fx_[i] < .25f) Rect(x, y, x + S, y + S, Tint(255, 255, 255, (fxDir_[i] > 0 ? .4f : .18f) * (1 - f) * a));
    if (locked) {   // padlock
        const float lx = x + S - 16, ly = y + S - 18;
        Arc(lx, ly - 4, 5, IM_PI, IM_PI * 2, Tint(204, 182, 128, .9f * a), 2);
        Rect(lx - 7, ly - 4, lx + 7, ly + 7, Tint(204, 182, 128, .9f * a));
    }
    // points in the corner
    char b[16];
    sprintf_s(b, on ? "+%d" : "%d", OptionPoints(i, on ? t : 1));   // off: what the first tier costs
    TextMid(on ? bold_ : body_, 20, x + S - 6, y + 13, on ? Tint(255, 246, 236, a) : Alpha(C_DIM, (locked ? .5f : .9f) * a), b, 1);
    if (designNotes && o.grade == 'M') Diamond(x + 9, y + 9, 4.f, Alpha(C_GOLD, a));
    // tier gems astride the bottom edge
    for (int k = 0; k < o.tiers; ++k) {
        const float gx = x + S / 2 + (k - (o.tiers - 1) / 2.f) * 15.f, gy = y + S;
        const bool lit = k < t;
        Diamond(gx, gy, 7.5f, Tint(6, 5, 12, a));
        Diamond(gx, gy, lit ? 5.5f : 4.f, lit ? Col(Mix(TierRgb(i, k + 1), {255, 255, 255}, .25f), a) : Tint(96, 90, 120, a));
    }
    {   ImFont* nf = on || focused ? bold_ : body_;   // 字号: a name stays inside its tile's pitch (大动脉外露 beside 神农尝百草)
        uitext::Cap cap(TextW(nf, 20, o.name) / uitext::scale, kPitch - 8);
        TextMid(nf, 20, s0.x + kTile / 2, y + S + 24, Alpha(locked ? Tint(120, 114, 108, 255) : banned ? C_BAN : on || focused ? C_TEXT : C_DIM, a), o.name, .5f); }
    if (diffBase_ && !still_) {   // previewing a set against the board in use: the changes stand out, the rest steps back
        const int was = (*diffBase_)[i];
        if (was == t) { Rect(x - 1, y - 1, x + S + 1, y + S + 1, Tint(4, 3, 10, .5f * a)); return; }
        const float p = .7f + .3f * std::sin(time_ * 3.2f);
        g.dl->AddRect(g.P(x - 5, y - 5), g.P(x + S + 5, y + S + 5), Alpha(diffCol_, p * a), 3 * g.s, 0, 2.f * g.s);
        const float cx = x + 3, cy = y + S - 3;
        g.dl->AddCircleFilled(g.P(cx, cy), 11 * g.s, Tint(6, 5, 12, .95f * a), 20);
        g.dl->AddCircle(g.P(cx, cy), 11 * g.s, Alpha(diffCol_, a), 20, 1.5f * g.s);
        if (t > was) g.dl->AddTriangleFilled(g.P(cx - 5, cy + 3), g.P(cx + 5, cy + 3), g.P(cx, cy - 5), Alpha(diffCol_, a));
        else g.dl->AddTriangleFilled(g.P(cx - 5, cy - 3), g.P(cx, cy + 5), g.P(cx + 5, cy - 3), Alpha(diffCol_, a));
    }
}


// the 深渊 seal: one of four silhouettes (more ornate every four levels), tinted by the level, with a glow, the progress
// ring to the next level and the number in its empty centre
void ShenyuanUI::DrawEmblem(float cx, float cy, float r, float a) {
    const int level = Level(ShownTotal());
    const Rgb lc = LevelRgb(level), hot = Mix(lc, {255, 255, 255}, .4f);
    const float flash = 1 - Ease(levelFx_ / .6f), heat = Clamp01(level / 14.f);
    // glow behind, breathing slowly
    const float breathe = .85f + .15f * std::sin(time_ * 1.6f);
    for (int k = 7; k >= 1; --k) g.dl->AddCircleFilled(g.P(cx, cy), r * (.9f + .25f * heat) * k / 7 * g.s, Col(lc, (.04f + .05f * heat) * breathe * a + .1f * flash * a), 64);
    // rays turning behind the seal from 深渊 8 on
    if (level >= 8) {
        const int n = 12;
        for (int k = 0; k < n; ++k) {
            const float ang = time_ * .05f + IM_PI * 2 * k / n, w = .05f;
            const float r1 = r * (1.15f + .25f * heat);
            g.dl->AddTriangleFilled(g.P(cx + std::cos(ang - w) * r * .5f, cy + std::sin(ang - w) * r * .5f), g.P(cx + std::cos(ang) * r1, cy + std::sin(ang) * r1),
                                    g.P(cx + std::cos(ang + w) * r * .5f, cy + std::sin(ang + w) * r * .5f), Col(lc, .16f * heat * a));
        }
    }
    Seal(uitext::Display(bold_), cx, cy, r * 1.86f * (1 + .05f * flash), level, a, 60 * (1 + .2f * flash));
    // progress ring to the next level
    const float top = -IM_PI / 2, p = Clamp01(shownProgress_), rr = r * 1.06f;
    Arc(cx, cy, rr, 0, IM_PI * 2, Tint(120, 112, 150, .3f * a), 2);
    Arc(cx, cy, rr, top, top + IM_PI * 2 * p, Col(lc, .35f * a), 8);
    Arc(cx, cy, rr, top, top + IM_PI * 2 * p, Col(hot, a), 2.5f);
    if (p > .005f) {
        const float ang = top + IM_PI * 2 * p;
        Diamond(cx + std::cos(ang) * rr, cy + std::sin(ang) * rr, 6, Col(hot, a));
    }
}


void ShenyuanUI::DrawPanel(float a) {
    Panel(kPanX, kPanY, kPanW, kPanH, a);
    const float x = kPanX + 30, w = kPanW - 60;
    const int total = ShownTotal(), level = Level(total);
    const bool hidden = Hidden();
    char b[160];
    DrawEmblem(x + 150, 326, 132, a);
    {
        const float tx = x + 330;
        sprintf_s(b, "深渊 %d", level);
        TextMid(bold_, 38, tx, 218, Col(Mix(LevelRgb(level), {255, 255, 255}, .3f), a), b);
        const std::string over = OverNote(total);   // 逐级解锁: rewards stop at the unlocked level
        if (!over.empty()) TextMid(body_, 20, tx, 258, Alpha(C_COST, a), over.c_str());
        else if (hidden) TextMid(body_, 20, tx, 258, Alpha(C_ABYSS, a), "诅咒出击时揭晓");
        else { sprintf_s(b, "再 %d 分到深渊 %d", 100 - total % 100, level + 1); TextMid(body_, 20, tx, 258, Alpha(C_DIM, a), b); }
        const Mult m = Strength(ShownStrength(), ShownEased());
        TextMid(body_, 20, tx, 316, Alpha(C_BLUE, a), "敌人强度");
        TextMid(bold_, 23, tx + 92, 316, Alpha(C_GOLD, a), DepthLabel(ShownStrength()).c_str());
        const std::string ha = "血量 " + Times(m.hp) + "　　攻击 " + Times(m.atk);
        TextMid(body_, 21, tx, 350, Alpha(C_TEXT, .9f * a), ha.c_str());
        TextMid(body_, 20, tx, 402, Alpha(C_BLUE, a), "本局积分");
        if (hidden) sprintf_s(b, "%d～%d", BravePoints(Rewarded(total), ShownBanCount()), BravePoints(Rewarded(total + 99), ShownBanCount()));
        else sprintf_s(b, "%d", Rewarded(total));
        TextMid(bold_, 26, tx + 92, 402, Alpha(C_GOLD, a), b);
        if (hidden) TextMid(body_, 20, tx + 92 + TextW(bold_, 26, b) + 12, 402, Alpha(C_ABYSS, a), ("含勇敢 " + BraveTimes(ShownBanCount())).c_str());
        TextMid(body_, 20, tx, 438, Alpha(C_BLUE, a), "暗痕倍率");
        const std::string murk = hidden ? Times(MurkMult(Rewarded(total))) + "～" + Times(MurkMult(Rewarded(total + 99))).substr(2) : Times(MurkMult(Rewarded(total)));
        TextMid(bold_, 26, tx + 92, 438, Alpha(C_TEXT, a), murk.c_str());
    }
    Rule(x, 474, w, a);
    DrawTrack(x, 484, w, a);
    Rule(x, 646, w, a);
    // ---- the focused curse: every tier spelled out (effect left, points right), the current one lit
    const bool ban = BanPicking();   // picking 禁用: the focused curse with no tier in use
    if (hidden && !(ban && focus_ >= 0)) DrawBravePanel(x, w, a);
    else if (focus_ >= 0) {
        const int i = focus_;
        const Option& o = kOptions[i];
        const int t = ban ? 0 : tiers[i];
        const bool banned = ban && Banned(braveBans, i), locked = ban ? !banned && BanBlocked(braveBans, i, Solo()) : !Available(tiers, i, Solo());
        const float is = 64, iy = 662;
        // the icon in the same dress as its tile
        const Rgb tc = TierRgb(i, t);
        const Rgb top = t ? Mix(tc, {20, 14, 30}, .55f) : Rgb{30, 27, 44}, bot = t ? Mix(tc, {10, 6, 16}, .82f) : Rgb{14, 12, 22};
        g.dl->AddRectFilledMultiColor(g.P(x, iy), g.P(x + is, iy + is), Col(top, a), Col(top, a), Col(bot, a), Col(bot, a));
        g.dl->AddRect(g.P(x, iy), g.P(x + is, iy + is), t ? Col(Mix(tc, {255, 255, 255}, .25f), a) : Tint(120, 114, 148, .6f * a), 0, 0, 1.5f * g.s);
        Glyph(bold_, i, x + is / 2, iy + is / 2, is * .66f, t ? Tint(255, 250, 244, a) : banned ? Tint(120, 114, 140, a) : Tint(200, 194, 210, a));
        if (banned) BanMark(x, iy, is, a);
        TextMid(bold_, 30, x + is + 20, iy + 18, Alpha(C_TEXT, a), o.name);
        if (t) {   // the tier in use, as a small tag after the name
            const char* tn = o.tiers > 1 ? kTierName[TierStep(i, t)] : "开启";
            const float nx = x + is + 20 + TextW(bold_, 30, o.name) + 14, pw = TextW(bold_, 20, tn) + 18;
            Rect(nx, iy + 5, nx + pw, iy + 31, Col(Mix(tc, {12, 8, 20}, .35f), a));
            TextMid(bold_, 20, nx + pw / 2, iy + 18, Tint(255, 250, 244, a), tn, .5f);
        }
        // a suggestion on this curse: who wants what, right of the title (the footer holds the keys)
        const Suggestion* wish = nullptr;
        int more = 0;
        for (const auto& sg : suggestions)
            if (sg.option == i && sg.member > 0 && sg.member < int(party.size())) { if (!wish) wish = &sg; else ++more; }
        if (wish) {
            const Member& m = party[wish->member];
            std::string what = (m.self ? std::string("你的建议：") : std::string(" 建议 ")) + WishText(*wish);
            if (more) what += "　等 " + std::to_string(more + 1) + " 条";
            const float ww = TextW(body_, 21, what.c_str()), nw = m.self ? 0 : std::min(TextW(bold_, 21, m.name.c_str()), 150.f);
            float wx = x + w - ww - nw;
            Avatar(m, wx - 18, iy + 18, 11, a);
            if (!m.self) wx += DrawName(m, wx, iy + 18, 21, Alpha(m.colour, a), 150);
            TextMid(body_, 21, wx, iy + 18, Alpha(m.self ? m.colour : C_TEXT, .9f * a), what.c_str());
        }
        std::string tag = kGroupName[int(o.group)];
        if (ban) {   // why it is out of the draw, if it is
            if (banned) tag += "　·　已禁用";
            else if (!Drawable(i, Solo())) tag += "　·　单人时不会抽到";
            else if (locked) for (int r = o.req; r >= 0; r = kOptions[r].req) if (Banned(braveBans, r)) { tag += std::string("　·　「") + kOptions[r].name + "」已禁用"; break; }
        } else {
            if (o.req >= 0) tag += std::string("　·　要先开「") + kOptions[o.req].name + "」";
            if (o.group == Group::Team) tag += Solo() ? "　·　仅限多人出击" : "　·　多人专用";
        }
        TextMid(body_, 20, x + is + 20, iy + 50, Alpha(banned ? C_BAN : locked ? C_COST : C_DIM, a), tag.c_str());
        if (o.target != Target::None && !ban) {   // what this enemy class ends up at, level and curse together
            const Mult m = Strength(ShownStrength(), ShownEased());
            const double cut = TargetMult(tiers, o.target, false);   // damage taken; the class curses add no HP
            std::string now = "现在共　血量 " + Times(m.hp) + "　攻击 " + Times(m.atk * TargetMult(tiers, o.target, true));
            if (cut < 1) now += "　受伤 -" + std::to_string(int(std::lround((1 - cut) * 100))) + "%";
            TextMid(body_, 20, x + w, iy + 50, Alpha(C_GOLD, a), now.c_str(), 1);
        }
        float ly = 754;
        for (int k = 1; k <= o.tiers; ++k) {
            const bool cur = k == t;
            const Rgb c = TierRgb(i, k);
            if (cur) g.dl->AddRectFilledMultiColor(g.P(x - 8, ly - 16), g.P(x + w, ly + 16), Col(c, .28f * a), Col(c, .02f * a), Col(c, .02f * a), Col(c, .28f * a));
            Diamond(x + 8, ly, cur ? 7.f : 5.f, cur ? Col(c, a) : Tint(90, 86, 116, a));
            if (wish && wish->tier == k) {   // the suggested tier: ringed in the suggester's colour, their pin by the points
                const ImU32 mc = Alpha(party[wish->member].colour, (.7f + .3f * std::sin(time_ * 3.2f)) * a);
                g.dl->AddQuad(g.P(x + 8, ly - 11), g.P(x + 19, ly), g.P(x + 8, ly + 11), g.P(x - 3, ly), mc, 1.6f * g.s);
                Avatar(party[wish->member], x + w - 70, ly, 10, a);
            }
            TextMid(cur ? bold_ : body_, 21, x + 26, ly, cur ? Col(Mix(c, {255, 255, 255}, .3f), a) : Alpha(C_DIM, a), o.tiers > 1 ? kTierName[TierStep(i, k)] : "开启");
            TextMid(body_, 21, x + 78, ly, Alpha(cur ? C_TEXT : C_DIM, a), o.effect[k - 1]);
            sprintf_s(b, "+%d", OptionPoints(i, k));
            TextMid(cur ? bold_ : body_, 21, x + w - 6, ly, cur ? Col(Mix(c, {255, 255, 255}, .3f), a) : Alpha(C_DIM, a), b, 1);
            ly += 34;
        }
        if (o.play && *o.play) {
            Text(body_, 21, x, ly, Alpha(C_DIM, .9f * a), o.play, 0, w);
            ly += 32;
        }
        if (designNotes) {
            const std::string how = std::string(o.grade == 'A' ? "现成：" : "待验证：") + o.how;
            Text(body_, 20, x, ly, Alpha(o.grade == 'M' ? C_GOLD : Tint(130, 126, 118, 255), a), how.c_str(), 0, w);
        }
    } else if (focus_ == kRowPlans) {
        TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), "方案");
        int wishes = 0;
        for (const auto& sg : suggestions) wishes += IsPlan(sg) && sg.member > 0 && sg.member < int(party.size());
        if (wishes) {   // teammates' sets wait in the library's 队友建议, each with what it changes
            if (panelPlan_ == -2) Cursor(kPanX + 16, 734 - 21, kPanW - 32, 42, Tint(170, 140, 255, .75f * a), 40);
            float ax = x + 14;
            for (const auto& sg : suggestions)
                if (IsPlan(sg) && sg.member > 0 && sg.member < int(party.size())) { Avatar(party[sg.member], ax, 734, 14, a); ax += 32; }
            sprintf_s(b, "队友建议 %d 套", wishes);
            TextMid(bold_, 22, ax, 734, Alpha(C_TEXT, a), b);
        }
        {   // the sets themselves, the player's own first, as the library lists them; the mouse picks one
            const auto list = PanelPlans();
            for (int k = 0; k < int(list.size()); ++k) {
                const PlanRow& r = list[k];
                const float ly = r.y;
                Tiers pt{};
                PlanTiers(r, pt);
                const int p = shenyuan::Total(pt);
                const bool on = pt == tiers, hot = k == panelPlan_;
                const std::string name = PlanName(r);
                if (hot) Cursor(kPanX + 16, ly - 21, kPanW - 32, 42, Tint(170, 140, 255, .75f * a), 40);
                Seal(bold_, x + 18, ly, 40, Level(p), a, 17);
                TextMid(bold_, 22, x + 50, ly, Alpha(on || hot ? C_TEXT : C_GOLD, a), name.c_str());
                if (on) TextMid(body_, 20, x + 50 + TextW(bold_, 22, name.c_str()) + 14, ly, Alpha(C_ABYSS, a), "当前");
                sprintf_s(b, "%d 分", p);
                TextMid(body_, 20, x + w, ly, Alpha(C_DIM, a), b, 1);
            }
        }
    } else {
        const int n = CurseCount(tiers);
        std::string l1, l2;
        if (focus_ == kRowGo) {
            l1 = "以深渊 " + std::to_string(level) + " 出击";
            l2 = n ? std::to_string(n) + " 项诅咒" : "未开启诅咒";   // the strength sits right above
        } else if (focus_ == kRowBrave) {   // what it pays, as the brave board lists it
            TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), "勇敢举动");
            const std::string rows[] = {"出击时带上「黄金种子」", abyss::kRedBallSummary, "通关积分 " + BraveTimes(ShownBanCount())};
            for (int k = 0; k < 3; ++k) {
                Diamond(x + 8, float(740 + k * 34), 4.5f, Alpha(C_GOLD, a));
                TextMid(body_, 21, x + 26, float(740 + k * 34), Alpha(C_TEXT, .9f * a), rows[k].c_str());
            }
            l1.clear();
        } else {
            if (CanUndo()) {
                l1 = "还原";
                l2 = "深渊 " + std::to_string(Level(RunTotal(undoTiers_, undoPush_))) + " · " + std::to_string(CurseCount(undoTiers_)) + " 项诅咒";
            } else {
                l1 = "关闭全部诅咒";
                l2 = n ? std::to_string(n) + " 项诅咒" : "未开启诅咒";
            }
        }
        TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), l1.c_str());
        Text(body_, 21, x, 726, Alpha(C_DIM, a), l2.c_str(), 0, w);
    }
    // ---- the best clear
    Rule(x, 912, w, a);
    if (bestTotal >= 0) sprintf_s(b, "最高通关　深渊 %d · %d 分", Level(bestTotal), bestTotal);
    else sprintf_s(b, "还没有通关记录");
    TextMid(body_, 21, x, 944, Alpha(C_DIM, a), b);
    sprintf_s(b, "已解锁深渊 %d", UnlockTop());   //逐级解锁: where the rewards stop (was )
    TextMid(body_, 21, x + w, 944, Alpha(C_ABYSS, a), b, 1);
}

// where the run sits against vanilla 深夜 3–5 (深渊 0 / 2 / 4). Distances follow the strength (log of HP × attack),
// so 深夜 3 → 4 is a long step and 4 → 5 a short one; past 深夜 5 the scale changes (a break mark) and runs on to 深渊 20,
// where the level's own strength stops. 手动强度: the line goes on to 深渊 50 at a scale of its own (a tick
// every 5); from a board at 深渊 20 the marker is the handle there (Z / C or LT / RT, the arrows by its tag, a click or a
// drag on that stretch, the wheel over the track). Below 深渊 20 the marker moves with every point, part way to the next
// level; the tag names the level (手动强度 included).
void ShenyuanUI::DrawTrack(float x, float y, float w, float a) {
    const TrackGeo tg = TrackAt(x, y, w);
    auto X = [&](int L) { return TrackX(tg, L); };
    const bool hidden = Hidden(), open = !hidden && PushOpen(tiers);   // open: the stretch past 深渊 20 is live (a teammate sees the host's)
    const int base = hidden ? BraveShown() * 100 : shenyuan::Total(tiers), lv = Level(base), pushed = Push();   // base: the curses alone
    const float target = lv >= kStrengthMax ? X(kStrengthMax + pushed) : X(lv) + (X(lv + 1) - X(lv)) * float(base % 100) / 100.f;
    if (trackPos_ < 0) trackPos_ = target;
    trackPos_ += (target - trackPos_) * (1 - std::exp(-dt_ * (pushDrag_ ? 24.f : 10.f)));
    const float px = trackPos_, ly = tg.ly;
    TextMid(body_, 20, x, y + 12, Alpha(C_BLUE, a), "敌人强度　对照深夜");
    const int level = Level(ShownTotal());
    const Rgb lc = LevelRgb(level), hot = Mix(lc, {255, 255, 255}, .4f);
    auto seg = [&](float u0, float u1, float k) {   // k: the groove's strength (the stretch past 深渊 20 is fainter while shut)
        Line(u0, ly, u1, ly, Tint(120, 112, 150, .45f * k * a), 2);
        const float e = std::min(u1, px);
        if (e > u0) { Line(u0, ly, e, ly, Col(lc, .35f * a), 8); Line(u0, ly, e, ly, Col(hot, a), 2.5f); }
    };
    seg(tg.x0, tg.xDeep, 1);
    seg(tg.xLin, tg.xCap, 1);
    seg(tg.xCap, tg.x1, open ? 1.f : .5f);
    const float bx = (tg.xDeep + tg.xLin) / 2;   // the break: the scale changes past 深夜 5
    for (int k = 0; k < 2; ++k) Line(bx - 7 + k * 8, ly + 8, bx - 1 + k * 8, ly - 8, px > bx ? Col(hot, a) : Tint(120, 112, 150, .7f * a), 2);
    for (int L = 1; L < kStrengthMax; ++L) {   // a dot a level up to 深渊 20
        if (DeepAnchor(L)) continue;
        const float dx = X(L);
        g.dl->AddCircleFilled(g.P(dx, ly), 2.5f * g.s, dx <= px + 1 ? Col(hot, a) : Tint(120, 112, 150, .7f * a), 8);
    }
    for (int L = kStrengthMax + 5; L < kStrengthTop; L += 5) {   // 手动强度: a tick every 5 levels
        const float dx = X(L);
        Line(dx, ly - 6, dx, ly + 6, dx <= px + 1 ? Col(hot, a) : Tint(120, 112, 150, (open ? .7f : .35f) * a), 2);
    }
    // nodes: 深夜 3..5, 深渊 20 and 深渊 50, each with its HP / attack on two short lines
    const int nodeLevel[5] = {0, 2, kDeepTop, kStrengthMax, kStrengthTop};
    char b[48];
    for (int k = 0; k < 5; ++k) {
        const float nx = X(nodeLevel[k]), na = k == 4 && !open ? .55f : 1.f;
        const bool passed = px >= nx - 1;
        Diamond(nx, ly, 10, Tint(6, 5, 12, a));
        Diamond(nx, ly, passed ? 7.f : 5.5f, passed ? Col(Rgb{214, 190, 132}, a) : Tint(96, 90, 120, na * a));
        const Mult m = Strength(nodeLevel[k]);
        if (k < 3) sprintf_s(b, "深夜 %d", DeepAnchor(nodeLevel[k])); else sprintf_s(b, "深渊 %d", nodeLevel[k]);
        TextMid(passed ? bold_ : body_, 20, nx, ly + 27, Alpha(passed ? C_TEXT : C_DIM, na * a), b, .5f);
        const ImU32 vc = Alpha(passed ? C_GOLD : C_DIM, (passed ? 1.f : .8f) * na * a);
        sprintf_s(b, "血 %.2f", m.hp);
        TextMid(body_, 20, nx, ly + 50, vc, b, .5f);
        sprintf_s(b, "攻 %.2f", m.atk);
        TextMid(body_, 20, nx, ly + 72, vc, b, .5f);
    }
    // the marker: 深渊 N on a tag above the line; turning 手动强度, an arrow either side of the tag
    sprintf_s(b, "深渊 %d", level);
    const bool arrows = PushHere() && !still_;
    const float tw = TextW(bold_, 20, b) + 22, aw = arrows ? 30.f : 0.f;
    const float tx = std::clamp(px - tw / 2, x + aw, x + w - tw - aw), ty = ly - 44;
    const bool grab = arrows && (pushDrag_ || Hit(mouse_, tg.xCap - 12, ly - 22, tg.x1 - tg.xCap + 24, 44));
    Rect(tx, ty, tx + tw, ty + 28, Col(Mix(lc, {12, 8, 20}, .45f), .95f * a));
    g.dl->AddRect(g.P(tx, ty), g.P(tx + tw, ty + 28), Col(hot, a), 3 * g.s, 0, (grab ? 2.f : 1.2f) * g.s);
    g.dl->AddTriangleFilled(g.P(px - 6, ty + 28), g.P(px + 6, ty + 28), g.P(px, ly - 9), Col(hot, a));
    g.dl->AddCircleFilled(g.P(px, ly), (grab ? 6.5f : 4.5f) * g.s, Col(hot, a), 12);
    TextMid(bold_, 20, tx + tw / 2, ty + 14, Tint(255, 250, 244, a), b, .5f);
    pushArrow_[0] = pushArrow_[1] = {};
    if (!arrows) return;
    for (int k = 0; k < 2; ++k) {
        const bool can = k ? pushed < kPushMax : pushed > 0;
        const float ax = k ? tx + tw + 6 : tx - 6 - 20;
        pushArrow_[k] = {ax - 5, ty - 4, 30, 36};
        const bool hv = can && Hit(mouse_, ax - 5, ty - 4, 30, 36);
        const ImVec2 u0 = k ? ImVec2{1, 0} : ImVec2{0, 0}, u1 = k ? ImVec2{0, 1} : ImVec2{1, 1};   // drawn pointing left
        const ImU32 c = !can ? Tint(96, 90, 120, .45f * a) : hv ? Tint(255, 250, 244, a) : Alpha(C_GOLD, a);
        Img("MENU_In_Arrow_04", ax, ty + 1, 20, 27, c, u0, u1);
    }
}

void ShenyuanUI::PushStep(int d) { PushSet(Push() + d); }

void ShenyuanUI::PushSet(int n) {   // a drag saves when it lets go
    if (client || Hidden()) return;
    if (!PushOpen(tiers)) { Toast("深渊 20 起可调", true); Emit(AbyssUiCue::LayerLimit); return; }
    n = std::clamp(n, 0, kPushMax);
    const int was = Push();
    if (n == was) { if (!pushDrag_) Emit(AbyssUiCue::LayerLimit); return; }
    push = n;
    if (!pushDrag_) Save();
    Emit(n > was ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
}

// 方案 / 全部清空 (top right): the plates 永夜 uses for 预设 / 重置本页; the set the board matches sits under them
void ShenyuanUI::DrawPlansButton(float a) {
    const float y = kToolY + (1 - a) * -12, cy = y + kToolH * .5f;
    const bool hidden = Hidden();
    if (!client) {   // 勇敢举动: lit while on
        const bool bh = !plansOpen_ && (focus_ == kRowBrave || Hit(mouse_, kBraveX, y - 4, kToolW, kToolH + 8));
        if (brave) Img("ETERNAL_LIGHT_WASH", kBraveX - 12, y - 5, kToolW + 24, kToolH + 20, Tint(236, 96, 120, (.32f + .2f * std::sin(time_ * 2.4f)) * a));
        else if (TipLive()) Img("ETERNAL_LIGHT_WASH", kBraveX - 12, y - 5, kToolW + 24, kToolH + 20, Tint(236, 120, 150, (.5f + .35f * std::sin(time_ * 3.f)) * a));
        Plate(kBraveX, y, kToolW, kToolH, a);
        if (bh) Cursor(kBraveX - 3, y - 3, kToolW + 6, kToolH + 6, Tint(170, 140, 255, .8f * a), 50);
        TextMid(brave ? bold_ : body_, 22, kBraveX + kToolW * .5f, cy, brave ? Tint(255, 214, 220, a) : Alpha(bh ? C_TEXT : C_GOLD, a), brave ? "勇敢举动  开" : "勇敢举动", .5f);
    }
    if (hidden) {   // 方案 / 全部清空 sit out; the line says why
        const float hx = client ? kPlanBtnX : kBraveX;
        Plate(kPlanBtnX, y, kToolW, kToolH, .45f * a);
        TextMid(body_, 22, kPlanBtnX + kToolW * .5f, cy, Alpha(C_DIM, .6f * a), padHints_ ? padname::Line("方案  View", padSony_).c_str() : "方案  P", .5f);
        if (!client) {
            Plate(kClearX, y, kToolW, kToolH, .45f * a);
            TextMid(body_, 22, kClearX + kToolW * .5f, cy, Alpha(C_DIM, .6f * a), padHints_ ? padname::Line("全部清空  Y", padSony_).c_str() : "全部清空  R", .5f);
        }
        if (client) TextMid(body_, 20, hx - 18, cy, Alpha(C_ABYSS, a), "房主开了勇敢举动", 1);   // the host's own page says it in the panel
        return;
    }
    const bool newbie = bestTotal < 0 && !CurseCount(tiers) && !plansOpen_ && !client;
    if (newbie) Img("ETERNAL_LIGHT_WASH", kPlanBtnX - 12, y - 5, kToolW + 24, kToolH + 20, Tint(185, 145, 255, (.3f + .26f * std::sin(time_ * 3.f)) * a));
    const bool ph = plansOpen_ || (focus_ == kRowPlans && !plansOpen_) || Hit(mouse_, kPlanBtnX, y - 4, kToolW, kToolH + 8);
    Plate(kPlanBtnX, y, kToolW, kToolH, a);
    if (ph) Cursor(kPlanBtnX - 3, y - 3, kToolW + 6, kToolH + 6, Tint(170, 140, 255, .8f * a), 50);
    TextMid(body_, 22, kPlanBtnX + kToolW * .5f, cy, Alpha(ph ? C_TEXT : C_GOLD, a), padHints_ ? padname::Line("方案  View", padSony_).c_str() : "方案  P", .5f);
    for (const auto& sg : suggestions) {   // whole sets suggested by teammates
        if (!IsPlan(sg) || sg.member <= 0 || sg.member >= int(party.size())) continue;
        const float age = WishAge(sg), drop = EaseBack(age / .32f), al = a * Clamp01(age / .15f);
        const ImVec2 pin = PinAt(sg);
        ImgRot("MENU_FE_LockOn_00", pin.x, pin.y - (1 - drop) * 16, 19.f / 61.f, time_ * 1.2f, Tint(255, 255, 255, (.3f + .15f * std::sin(time_ * 3.2f)) * al));
        Avatar(party[sg.member], pin.x, pin.y - (1 - drop) * 16, 11, al);
    }
    if (client) return;   // the host's 全部清空 and the set name belong to the host
    const bool any = CurseCount(tiers) > 0, undo = CanUndo();
    const bool rh = !plansOpen_ && (focus_ == kRowClear || Hit(mouse_, kClearX, y - 4, kToolW, kToolH + 8));
    Plate(kClearX, y, kToolW, kToolH, a);
    if (rh) Cursor(kClearX - 3, y - 3, kToolW + 6, kToolH + 6, Tint(170, 140, 255, .8f * a), 50);
    const std::string clearLabel = padHints_ ? padname::Line(undo ? "还原  Y" : "全部清空  Y", padSony_) : undo ? "还原  R" : "全部清空  R";
    TextMid(body_, 22, kClearX + kToolW * .5f, cy, Alpha(rh ? C_TEXT : any || undo ? C_GOLD : C_DIM, a), clearLabel.c_str(), .5f);
    const std::string cur = CurrentPlanName();
    if (!party.empty()) return;   // the room's member cards reach up to 勇敢举动
    if (any) TextMid(body_, 20, kBraveX - 18, cy, Alpha(cur.empty() ? C_DIM : C_TEXT, a), cur.empty() ? "未保存的设置" : ("方案：" + cur).c_str(), 1);
}

// 方案 library over the right panel, laid out like 永夜's 预设 list: 我的方案 (重命名 / 覆盖 / 删除 on the focused row), then 推荐方案
void ShenyuanUI::DrawPlans(float a) {
    const float slide = (1 - a) * 36, x0 = kPanX + slide;
    Rect(x0 + 10, kPanY + 12, x0 + kPanW + 10, kPanY + kPanH + 12, Tint(0, 0, 0, .35f * a));   // a soft drop shadow
    Rect(x0, kPanY, x0 + kPanW, kPanY + kPanH, Tint(10, 9, 22, .97f * a));
    Img9("MENU_In_bg_17", x0, kPanY, kPanW, kPanH, Tint(255, 255, 255, .95f * a), 70, .5f);
    const float x = x0 + 30, w = kPanW - 60;
    Text(bold_, 28, x, kPanY + 18, Alpha(C_TEXT, a), "方案");
    TextMid(body_, 20, x + w, kPanY + 32, Alpha(C_DIM, a), padHints_ ? padname::Line("B 收起", padSony_).c_str() : "Esc / P 收起", 1);
    const auto rows = PlanRows();
    int used = 0;
    for (bool u : customUsed_) used += u;
    char b[96];
    // section heads
    const auto head = [&](float y, const char* name, const char* right) {
        TextMid(bold_, 22, x, y, Alpha(C_GOLD, a), name);
        if (right) TextMid(body_, 20, x + w, y, Alpha(C_DIM, a), right, 1);
        Rule(x0 + 20, y + 16, kPanW - 40, a);
    };
    // the rows scroll under the title; the key line stays put
    const ImVec2 off0 = g.off, mc{mouse_.x, mouse_.y + planScroll_};
    g.dl->PushClipRect(g.P(x0, kPlanTop), g.P(x0 + kPanW, kPlanBot), true);
    g.off.y -= planScroll_ * g.s;
    int wishes = 0;
    for (const PlanRow& r : rows) wishes += r.kind == 3;
    const auto sec = [](int k) { return k == 3 ? 0 : k == 2 ? 2 : 1; };
    for (int ri = 0; ri < int(rows.size()); ++ri) {
        const PlanRow& r = rows[ri];
        if (ri && sec(rows[ri - 1].kind) == sec(r.kind)) continue;
        if (r.kind == 3) { sprintf_s(b, "%d 套", wishes); head(r.y - 24, "队友建议", b); }
        else if (r.kind == 2) head(r.y - 24, "推荐方案", nullptr);
        else { sprintf_s(b, "%d / %d", used, kCustomSlots); head(r.y - 24, "我的方案", b); }
    }
    for (int ri = 0; ri < int(rows.size()); ++ri) {
        const PlanRow& r = rows[ri];
        const bool f = ri == planRow_, armed = f && delArm_ == ri;
        const float ry = r.y, rh = r.h - 6, cy = ry + (kPlanRowH - 6) / 2, rx = x0 + 14, rw = kPanW - 28;
        if (ry + rh < kPlanTop + planScroll_ || ry > kPlanBot + planScroll_) continue;
        Tiers t{};
        const bool has = PlanTiers(r, t);
        const int pt = has ? shenyuan::Total(t) : 0, lv = Level(pt);
        const bool active = has && t == tiers;
        if (active) g.dl->AddRectFilledMultiColor(g.P(rx, ry + 2), g.P(rx + rw * .6f, ry + rh - 2), Tint(110, 84, 190, .24f * a),
                                                  Tint(110, 84, 190, 0), Tint(110, 84, 190, 0), Tint(110, 84, 190, .24f * a));
        if (f) Cursor(rx, ry, rw, rh, Tint(170, 140, 255, .75f * a), 40);
        if (r.kind == 3) {   // who, which set, the level it lands on, then every change it makes
            const Suggestion& sg = suggestions[r.idx];
            const Member& mb = party[sg.member];
            Rect(rx + 3, ry + 8, rx + 6, ry + rh - 8, Alpha(mb.colour, .85f * a));
            Avatar(mb, x + 20, cy, 20, a);
            float nx = x + 58;
            if (!mb.self) nx += DrawName(mb, nx, cy - 12, 22, Alpha(mb.colour, a), 170);
            const std::string what = (mb.self ? "你建议「" : " 建议「") + sg.planName + "」";
            TextMid(bold_, 22, nx, cy - 12, Alpha(C_TEXT, a), what.c_str());
            int n = 0;
            for (int i = 0; i < kOptionCount; ++i) n += t[i] != tiers[i];
            sprintf_s(b, "深渊 %d → %d · 改动 %d 项", Level(Total()), lv, n);
            TextMid(body_, 20, x + 58, cy + 14, Alpha(C_DIM, a), b);
            DrawChanges(x + 58, ry + kPlanRowH - 6 + 18, w - 58, t, a);
            if (f && !renaming_) {
                const auto labels = WishButtons(r);
                for (int k = 0; k < int(labels.size()); ++k) {
                    const float bx = WishButtonX(labels, k), bw = WishButtonW(labels[k]), by = ry + (kPlanRowH - 6 - kRowBtnH) / 2;
                    const bool hot = Hit(mc, bx, by, bw, kRowBtnH);
                    Plate(bx, by, bw, kRowBtnH, a);
                    if (hot) Cursor(bx - 3, by - 3, bw + 6, kRowBtnH + 6, Tint(170, 140, 255, .9f * a), 40);
                    const ImU32 c = !client && k == 0 ? C_HOST : C_GOLD;
                    TextMid(body_, 21, bx + bw / 2, by + kRowBtnH / 2, Alpha(hot ? C_TEXT : c, a), labels[k].c_str(), .5f);
                }
            }
            continue;
        }
        if (r.kind == 1) {   // "save as new"
            TextMid(bold_, 22, x, cy, Alpha(f ? C_TEXT : C_GOLD, a), "＋　存为新方案");
            continue;
        }
        Seal(bold_, x + 20, cy, 50, lv, a, 20);
        const float tx = x + 58;
        // the name (or the name being typed, with a caret on an underline)
        if (f && renaming_ && r.kind == 0) {
            const std::string shown = nametext::Shown(editName_);   // the IME's word after the name
            const float tw = TextW(bold_, 22, shown.c_str()), lw = std::max(tw + 30, 200.f);
            Rect(tx - 6, cy - 28, tx + lw, cy + 1, Tint(6, 5, 12, .8f * a));
            Rect(tx - 6, cy, tx + lw, cy + 2, Alpha(C_GOLD, a));
            TextMid(bold_, 22, tx, cy - 13, Alpha(C_TEXT, a), shown.c_str());
            CaretAt(tx + 2 + tw, cy - 22, 17);
            if (std::fmod(time_, 1.f) < .55f) Line(tx + 2 + tw, cy - 22, tx + 2 + tw, cy - 5, Tint(255, 250, 244, a), 1.5f);
        } else {
            const std::string name = PlanName(r);
            TextMid(bold_, 22, tx, cy - 12, Alpha(f || active ? C_TEXT : C_GOLD, a), name.c_str());
            if (active) TextMid(body_, 20, tx + TextW(bold_, 22, name.c_str()) + 14, cy - 12, Alpha(C_ABYSS, a), "当前");
        }
        int n = 0;
        for (auto v : t) n += v > 0;
        sprintf_s(b, "深渊 %d · %d 分 · %d 项诅咒", lv, pt, n);
        TextMid(body_, 20, tx, cy + 14, Alpha(C_DIM, a), b);
        if (f && r.kind == 0 && !renaming_) {   // the row's buttons
            const char* label[3] = {"重命名", "覆盖", armed ? "确认删除" : "删除"};
            for (int k = 0; k < 3; ++k) {
                const float bx = PlanButtonX(k, armed), bw = PlanButtonW(k, armed), by = ry + (rh - kRowBtnH) / 2;
                const bool hot = Hit(mc, bx, by, bw, kRowBtnH), warn = k == 2 && armed;
                Plate(bx, by, bw, kRowBtnH, a);
                if (hot) Cursor(bx - 3, by - 3, bw + 6, kRowBtnH + 6, Tint(170, 140, 255, .9f * a), 40);
                TextMid(body_, 21, bx + bw / 2, by + kRowBtnH / 2, warn ? Alpha(C_COST, a) : Alpha(hot ? C_TEXT : C_GOLD, a), label[k], .5f);
            }
        }
    }
    g.off = off0;
    g.dl->PopClipRect();
    if (planScrollTarget_ > 0 || rows.back().y + rows.back().h - 6 - planScroll_ > kPlanBot) {   // a thin bar: where the list stands
        const float total = rows.back().y + rows.back().h - 6 - (kPanY + kPlanHead - 40), view = kPlanBot - kPlanTop;
        const float bh = std::max(40.f, view * view / total), by = kPlanTop + (view - bh) * std::clamp(planScroll_ / std::max(1.f, total - view), 0.f, 1.f);
        Rect(x0 + kPanW - 12, by, x0 + kPanW - 8, by + bh, Tint(196, 170, 255, .45f * a));
    }
    // the focused row's keys are the page footer's (a second key line here repeated it)
}

// ============================================================ 勇敢举动
int ShenyuanUI::BraveShown() const {
    if (client) return std::max(hostBrave, kBraveMin);
    return std::clamp(braveLevel, kBraveMin, BraveMax());
}
int ShenyuanUI::BraveMax() const { return std::max(kBraveMin, std::min(BraveTop(Solo(), braveBans), UnlockTop())); }

// 逐级解锁: the clear that opens the next level (best level + 1 opens best + 1 + kUnlockAhead)
void ShenyuanUI::LockedToast() {
    static std::string msg;
    msg = "通关深渊 " + std::to_string(UnlockTop() - kUnlockAhead + 1) + " 后解锁深渊 " + std::to_string(UnlockTop() + 1);
    Toast(msg.c_str(), true);
}
std::string ShenyuanUI::OverNote(int total) const {
    return Level(total) > UnlockTop() ? "已解锁深渊 " + std::to_string(UnlockTop()) + "，超出无额外奖励" : std::string();
}

void ShenyuanUI::SetBrave(bool on) {
    if (client || brave == on) return;
    brave = on;
    braveLevel = BraveShown();
    if (on) { braveTip_ = kTipDone; tipNow_ = false; }
    focus_ = on ? kRowTarget : kRowBrave;
    Save();
    Emit(on ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
    Toast(on ? "勇敢举动已开启" : "已恢复自选诅咒");
}

void ShenyuanUI::BraveStep(int d) {
    if (client || !d) return;
    const int was = BraveShown(), n = std::clamp(was + d, kBraveMin, BraveMax());
    if (n == was) { if (d > 0 && was >= UnlockTop()) LockedToast(); Emit(AbyssUiCue::LayerLimit); return; }
    braveLevel = n;
    Save();
    Emit(n > was ? AbyssUiCue::RankUp : AbyssUiCue::LayerChange);
}

// focus: 勇敢举动 (host) → the level → 禁用 (host) → 出击; left / right turn the level wherever the cursor is below the
// plate, except on 禁用
void ShenyuanUI::InputBrave(const UiInput& in, ImVec2 m) {
    const int before = focus_;
    if (focus_ != kRowTarget && focus_ != kRowGo && (client || (focus_ != kRowBrave && focus_ != kRowBan))) focus_ = kRowTarget;
    if (in.up) focus_ = client || focus_ == kRowBan ? kRowTarget : focus_ == kRowGo ? kRowBan : kRowBrave;
    if (in.down) focus_ = focus_ == kRowBrave ? kRowTarget : focus_ == kRowTarget && !client ? kRowBan : kRowGo;
    if (focus_ != kRowBrave && focus_ != kRowBan) {
        if (in.left || in.coarseLeft || in.catPrev) BraveStep(-1);
        if (in.right || in.coarseRight || in.catNext) BraveStep(1);
    }
    int hover = -99;
    const float sx = kStepCx - kStepW / 2;
    if (!client && Hit(m, kBraveX, kToolY - 4, kToolW, kToolH + 8)) hover = kRowBrave;
    if (Hit(m, sx, kStepY, kStepW, kStepH)) hover = kRowTarget;
    if (Hit(m, kGoX, kBtnY, kGoW, kBtnH)) hover = kRowGo;
    if (!client && Hit(m, kBanX, kBanY - kBanS / 2 - 10, kBanW, kBanS + 20)) hover = kRowBan;
    if ((in.mouseMoved || in.click) && hover != -99 && hover != focus_) focus_ = hover;
    if (in.click && hover == kRowTarget) {
        if (Hit(m, sx, kStepY, kStepArrow, kStepH)) BraveStep(-1);
        else if (Hit(m, sx + kStepW - kStepArrow, kStepY, kStepArrow, kStepH)) BraveStep(1);
    }
    if (in.wheel && Hit(m, kListX, kViewTop, kListW, kViewBot - kViewTop)) BraveStep(in.wheel > 0 ? 1 : -1);
    bool openDialog = in.commit;
    if (in.confirm) {
        if (focus_ == kRowBrave) { SetBrave(false); return; }
        if (focus_ == kRowBan) { OpenBans(); return; }
        openDialog = true;   // on the level or on 出击
    }
    if (in.click && hover == kRowBrave) { SetBrave(false); return; }
    if (in.click && hover == kRowBan) { OpenBans(); return; }
    if (in.click && hover == kRowGo) openDialog = true;
    if (in.aux) Toast("先关闭勇敢举动", true);
    if (focus_ != before) Emit(AbyssUiCue::Navigate);
    if (client && openDialog) {   // as on the board: to the ready check once the host chose, else a nudge
        Emit(AbyssUiCue::Confirm);
        if (hostChosen) { if (onMemberGo) onMemberGo(); Close(); }
        else { if (onPoke) onPoke(); Toast("已催房主出击"); }
        openDialog = false;
    }
    if (openDialog) { dialog_ = true; dialogPressed_ = false; dialogFocus_ = 0; Emit(AbyssUiCue::Confirm); }
    if (in.back) { Emit(AbyssUiCue::Cancel); Close(); }
}

// 禁用: Enter / a click on the row brings the tiles up; a tile toggles its ban,
// 完成 / Esc goes back to the cards. A curse already out of the draw (another mode's, or behind a banned one) takes none.
void ShenyuanUI::OpenBans() {
    if (client || !Hidden()) return;
    banPick_ = true;
    focus_ = braveBans[0] >= 0 ? braveBans[0] : Layout().rows[0][0];
    cursor_ = {-1, -1}; seenFocus_ = -999; mouseFocus_ = false;
    Emit(AbyssUiCue::Confirm);
}

void ShenyuanUI::CloseBans() {
    banPick_ = false;
    focus_ = kRowBan; cursor_ = {-1, -1}; scrollTarget_ = 0;
    Emit(AbyssUiCue::Cancel);
}

void ShenyuanUI::ToggleBan(int i) {
    if (i < 0 || i >= kOptionCount || !Shown(i)) return;
    int got[kBanMax + 1]{}, n = 0;
    const bool was = Banned(braveBans, i);
    if (!was && BanBlocked(braveBans, i, Solo())) { Emit(AbyssUiCue::LayerLimit); return; }
    if (!was && BanSlots(braveBans) >= kBanMax) { Emit(AbyssUiCue::LayerLimit); Toast("最多禁用 6 项", true); return; }
    for (auto v : braveBans) if (v >= 0 && v != i) got[n++] = v;
    if (!was) got[n++] = i;
    braveBans = CleanBans(got, n);
    fx_[i] = 0; fxDir_[i] = was ? -1 : 1;
    Save();
    Emit(was ? AbyssUiCue::LayerChange : AbyssUiCue::RankUp);
}

void ShenyuanUI::InputBans(const UiInput& in, ImVec2 m) {
    const Board& b = Layout();
    const int before = focus_;
    auto nearest = [&](int row, float x) {
        int best = b.rows[row][0];
        for (int i : b.rows[row]) if (std::abs(b.slot[i].x - x) < std::abs(b.slot[best].x - x)) best = i;
        return best;
    };
    if (focus_ >= 0) {
        const Slot& s = b.slot[focus_];
        const auto& row = b.rows[s.row];
        const int k = int(std::find(row.begin(), row.end(), focus_) - row.begin());
        if (in.left && k > 0) focus_ = row[k - 1];
        if (in.right && k + 1 < int(row.size())) focus_ = row[k + 1];
        if (in.up && s.row > 0) focus_ = nearest(s.row - 1, s.x);
        if (in.down) focus_ = s.row < kRows - 1 ? nearest(s.row + 1, s.x) : kRowGo;
    } else if (focus_ != kRowGo) focus_ = b.rows[0][0];
    else if (in.up) focus_ = nearest(kRows - 1, kGoX);
    int hover = -99;
    const ImVec2 mb{m.x, m.y + scroll_};
    if (m.y >= kViewTop && m.y <= kViewBot)
        for (int i = 0; i < kOptionCount; ++i) if (Shown(i) && Hit(mb, b.slot[i].x - 6, b.slot[i].y - 6, kTile + 12, kTile + 40)) hover = i;
    if (Hit(m, kGoX, kBtnY, kGoW, kBtnH)) hover = kRowGo;
    if ((in.mouseMoved || in.click) && hover != -99 && hover != focus_) { focus_ = hover; mouseFocus_ = true; }
    if (in.wheel) scrollTarget_ -= (in.wheel > 0 ? 1 : -1) * 2 * kRowH / 3;
    if (focus_ != before) Emit(AbyssUiCue::Navigate);
    if (in.click && hover >= 0) ToggleBan(hover);
    else if (in.confirm && focus_ >= 0) ToggleBan(focus_);
    else if ((in.confirm && focus_ == kRowGo) || (in.click && hover == kRowGo) || in.commit || in.back) CloseBans();
}

// the 禁用 row on the board: kBanMax slots, a banned curse's icon struck through in each; one that takes nothing out of
// this mode's draw (a 队伍 one in solo, one behind another ban) dimmed. A teammate sees the host's, or nothing.
void ShenyuanUI::DrawBanRow(float cy, float a) {
    const Bans& b = ShownBans();
    if (client && !BanSlots(b)) { TextMid(body_, 20, kStepCx, cy, Alpha(C_DIM, a), "未禁用", .5f); return; }
    const bool focused = focus_ == kRowBan && !still_, hover = !client && !still_ && Hit(mouse_, kBanX, cy - kBanS / 2 - 10, kBanW, kBanS + 20);
    if (focused) Cursor(kBanX - 18, cy - kBanS / 2 - 12, kBanW + 36, kBanS + 24, Tint(170, 140, 255, .9f * a));
    TextMid(bold_, 24, kBanX, cy, Alpha(focused || hover ? C_TEXT : C_GOLD, a), "禁用");
    for (int k = 0; k < kBanMax; ++k) {
        const float x = kBanX + kBanLabelW + k * (kBanS + kBanGap), y = cy - kBanS / 2;
        const int i = b[k];
        const float sa = i >= 0 && !BanCounts(b, i, Solo()) ? .5f * a : a;
        g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + kBanS, y + kBanS), Tint(30, 27, 44, .97f * sa), Tint(30, 27, 44, .97f * sa),
                                      Tint(14, 12, 22, .97f * sa), Tint(14, 12, 22, .97f * sa));
        if (i >= 0) {
            Glyph(bold_, i, x + kBanS / 2, y + kBanS / 2 + 1, kBanS * .62f, Tint(150, 144, 170, sa));
            BanMark(x, y, kBanS, sa);
        } else {
            g.dl->AddRect(g.P(x, y), g.P(x + kBanS, y + kBanS), Tint(120, 114, 148, (focused || hover ? .7f : .4f) * a), 0, 0, 1.2f * g.s);
            if (!client) {   // an empty slot: a faint plus
                const float c = kBanS / 2, r = kBanS * .16f;
                Line(x + c - r, y + c, x + c + r, y + c, Tint(150, 144, 172, (focused || hover ? .8f : .45f) * a), 1.5f);
                Line(x + c, y + c - r, x + c, y + c + r, Tint(150, 144, 172, (focused || hover ? .8f : .45f) * a), 1.5f);
            }
        }
    }
}

// the board while 勇敢举动 is on: face-down cards, the level, what it pays; the tiles wait underneath
void ShenyuanUI::DrawBraveBoard(float a) {
    const int level = BraveShown();
    const float cx = kStepCx;
    char b[96];
    TextMid(bold_, 44, cx, 222, Alpha(C_TEXT, a), "勇敢举动", .5f);   // what it does: the panel's line under the level
    // the hand: as many cards as a draw at this level usually brings
    DrawBraveFan(cx, 690, 330, 70, 96, level, a);
    const BraveSpread spread = BraveCount(level, Solo(), ShownBans());
    sprintf_s(b, "通常抽到 %d～%d 项诅咒", spread.lo, spread.hi);
    TextMid(body_, 20, cx, 484, Alpha(C_DIM, a * Clamp01((braveIn_ - .55f) / .3f)), b, .5f);
    // the level
    DrawLevelSelector(cx, kStepY, level, a);
    const float sy = kStepY;
    const Mult m = Strength(StrengthTier(level));
    const std::string st = "敌人强度 " + DepthLabel(StrengthTier(level)) + "　血量 " + Times(m.hp) + "　攻击 " + Times(m.atk);
    TextMid(body_, 21, cx, sy + kStepH + 28, Alpha(C_TEXT, .85f * a), st.c_str(), .5f);
    // what it pays
    constexpr float ry = 688;
    TextMid(bold_, 26, cx, ry, Alpha(C_GOLD, a), "勇敢奖励", .5f);
    const float hw = TextW(bold_, 26, "勇敢奖励") / 2 + 18;
    g.dl->AddRectFilledMultiColor(g.P(cx - hw - 150, ry), g.P(cx - hw, ry + 1.5f), Tint(204, 182, 128, 0), Tint(204, 182, 128, .6f * a), Tint(204, 182, 128, .6f * a), Tint(204, 182, 128, 0));
    g.dl->AddRectFilledMultiColor(g.P(cx + hw, ry), g.P(cx + hw + 150, ry + 1.5f), Tint(204, 182, 128, .6f * a), Tint(204, 182, 128, 0), Tint(204, 182, 128, 0), Tint(204, 182, 128, .6f * a));
    const std::string bonus = "通关积分 " + BraveTimes(ShownBanCount());
    const char* lines[] = {"出击时带上「黄金种子」", abyss::kRedBallSummary, bonus.c_str()};
    float lw = 0;
    for (const char* l : lines) lw = std::max(lw, TextW(body_, 23, l));
    const float lx = cx - (lw + 26) / 2;
    for (int k = 0; k < 3; ++k) {
        const float y = ry + 46 + k * 36;
        Diamond(lx + 6, y, 5, Alpha(C_GOLD, a));
        TextMid(body_, 23, lx + 26, y, Alpha(C_TEXT, a), lines[k]);
    }
    DrawBanRow(kBanY, a);
    if (still_) return;   // the hand-off draws its own 出击 plate
    const float cy = kBtnY + kBtnH * .5f;
    Plate(kGoX, kBtnY, kGoW, kBtnH, a / .78f * .9f);
    if (focus_ == kRowGo) Cursor(kGoX - 4, kBtnY - 4, kGoW + 8, kBtnH + 8, Tint(170, 140, 255, .9f * a));
    sprintf_s(b, "勇敢出击　深渊 %d", level);
    TextMid(bold_, 27, kGoX + kGoW / 2, cy, Alpha(C_TEXT, a), client ? (hostChosen ? "去准备" : "催房主出击") : b, .5f);
}

// the right panel's lower half while 勇敢举动 is on
void ShenyuanUI::DrawBravePanel(float x, float w, float a) {
    const int level = BraveShown();
    char b[200];
    if (focus_ == kRowBrave) {
        TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), "勇敢举动");
        Text(body_, 21, x, 726, Alpha(C_DIM, a), "关闭后恢复自选诅咒", 0, w);
        return;
    }
    if (focus_ == kRowBan || BanPicking()) {
        TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), "禁用");
        Text(body_, 21, x, 726, Alpha(C_TEXT, .85f * a), ("通关积分 " + BraveTimes(ShownBanCount())).c_str(), 0, w);
        Text(body_, 21, x, 760, Alpha(C_DIM, a), "每禁用一项 -0.05", 0, w);
        return;
    }
    sprintf_s(b, "以深渊 %d 勇敢出击", level);
    TextMid(bold_, 28, x, 690, Alpha(C_TEXT, a), b);
    sprintf_s(b, "诅咒抽满 %d～%d 分", level * 100, level * 100 + 99);
    Text(body_, 21, x, 726, Alpha(C_TEXT, .85f * a), b, 0, w);
    if (Solo()) Text(body_, 21, x, 760, Alpha(C_DIM, a), "单人不抽「队伍」诅咒", 0, w);
}

// ============================================================ 踏入深渊
//the curses as icon chips in the tier's colour, one line
// per group (a long group wraps under itself); the dialog grows with the list. 勇敢举动 shows face-down cards instead.
ShenyuanUI::DialogBox ShenyuanUI::Dialog(std::vector<Chip>* chips) const {
    constexpr float kHead = 150, kFoot = 182, kLabelW = 110, kAvail = 1300, kChipH = 36, kRowStep = 44, kGroupGap = 6;
    DialogBox d{};
    float wide = 0;   // the longest line of chips, group name included
    if (Hidden()) { d.w = 1100; d.h = kHead + 236 + kFoot; }
    else {
        const Board& b = Layout();
        std::vector<Group> order;
        for (int r = 0; r < kRows; ++r)
            for (int i : b.rows[r]) if (std::find(order.begin(), order.end(), kOptions[i].group) == order.end()) order.push_back(kOptions[i].group);
        float y = 0;
        bool any = false;
        for (Group gr : order) {
            float x = kLabelW;
            bool head = true;
            for (int r = 0; r < kRows; ++r)
                for (int i : b.rows[r]) {
                    if (kOptions[i].group != gr || !tiers[i]) continue;
                    const float w = 40 + TextW(body_, 20, TierText(i, tiers[i]).c_str()) + 16;
                    if (!head && x + w > kAvail) { x = kLabelW; y += kRowStep; }
                    if (chips) chips->push_back({i, x, y, w, head});
                    wide = std::max(wide, x + w);
                    x += w + 10;
                    head = false;
                }
            if (!head) { y += kRowStep + kGroupGap; any = true; }
        }
        const float list = any ? y - kGroupGap - (kRowStep - kChipH) : kChipH;
        d.w = std::clamp(wide + 220, 900.f, 1520.f); d.h = kHead + list + kFoot;
    }
    d.h = std::min(d.h, 1060.f);
    d.x = 960 - d.w / 2; d.y = 540 - d.h / 2;
    d.listX = 960 - wide / 2;
    d.listY = d.y + kHead;
    d.btnY = d.y + d.h - 58 - 46;
    return d;
}

void ShenyuanUI::DrawDialog() {
    const float a = Ease(dialogT_);
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(0, 0, 6, .76f * a));
    std::vector<Chip> chips;
    const DialogBox d = Dialog(&chips);
    Img("ETERNAL_DIALOG", d.x, d.y, d.w, d.h, Tint(255, 255, 255, a));
    const bool hidden = Hidden();
    const int total = ShownTotal(), level = Level(total);
    Text(bold_, 34, 960, d.y + 34, Alpha(C_TEXT, a), "踏入深渊？", .5f);
    const std::string l1 = std::string(hidden ? "勇敢举动　·　" : "") + "深渊 " + std::to_string(level) + "　·　敌人强度 " + DepthLabel(ShownStrength());
    Text(body_, 24, 960, d.y + 88, Col(Mix(LevelRgb(level), {255, 255, 255}, .3f), a), l1.c_str(), .5f);
    if (hidden) {
        DrawBraveFan(960, d.listY + 250, 228, 48, 66, level, a);
        const std::string rw = std::string("勇敢奖励：出击时带上「黄金种子」；") + abyss::kRedBallSummary + "；通关积分 " + BraveTimes(ShownBanCount());
        Text(body_, 21, 960, d.listY + 120, Alpha(C_GOLD, .95f * a), rw.c_str(), .5f, d.w - 160);
        std::string banned;
        for (auto i : ShownBans()) if (i >= 0) banned += (banned.empty() ? "禁用：" : "、") + std::string(kOptions[i].name);
        if (!banned.empty()) Text(body_, 21, 960, d.listY + 158, Alpha(C_BAN, .95f * a), banned.c_str(), .5f, d.w - 160);
    } else if (chips.empty()) {
        Text(body_, 22, 960, d.listY + 4, Alpha(C_DIM, a), "未开启诅咒", .5f);
    } else {
        const float x0 = d.listX, h = 36;
        for (const Chip& c : chips) {
            const int i = c.i, t = tiers[i];
            const float x = x0 + c.x, y = d.listY + c.y;
            if (c.head) TextMid(bold_, 21, x0, y + h / 2, Alpha(C_GOLD, a), kGroupName[int(kOptions[i].group)]);
            const Rgb tc = TierRgb(i, t), top = Mix(tc, {20, 14, 30}, .5f), bot = Mix(tc, {10, 6, 16}, .78f);
            g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + c.w, y + h), Col(top, .95f * a), Col(top, .95f * a), Col(bot, .95f * a), Col(bot, .95f * a));
            g.dl->AddRect(g.P(x, y), g.P(x + c.w, y + h), Col(Mix(tc, {255, 255, 255}, .25f), .8f * a), 0, 0, 1.2f * g.s);
            Glyph(bold_, i, x + 20, y + h / 2, 28, Tint(255, 250, 244, a));
            TextMid(body_, 20, x + 40, y + h / 2, Tint(250, 244, 238, a), TierText(i, t).c_str());
        }
    }
    std::string l4;
    // 勇敢举动: with the bans' ×1.15 / ×1.1 / ×1.05 like the panel (it said ×1.2 whatever was banned); the line above names the ×
    if (hidden) l4 = "本局积分 " + std::to_string(BravePoints(Rewarded(total), ShownBanCount())) + "～" + std::to_string(BravePoints(Rewarded(total + 99), ShownBanCount())) + "　暗痕 " +
                     Times(MurkMult(Rewarded(total))) + "～" + Times(MurkMult(Rewarded(total + 99))).substr(2);
    else l4 = "本局积分 " + std::to_string(Rewarded(total)) + "　暗痕 " + Times(MurkMult(Rewarded(total)));
    if (const std::string over = OverNote(total); !over.empty()) l4 += "　" + over;   // 逐级解锁
    Text(body_, 21, 960, d.btnY - 48, Alpha(C_GOLD, .9f * a), l4.c_str(), .5f);
    for (int i = 0; i < 2; ++i) {
        const float bx = 700 + i * 280.f;
        const char* sprite = i != dialogFocus_ ? "ETERNAL_BUTTON_NORMAL" : dialogPressed_ && i == 0 ? "ETERNAL_BUTTON_PRESSED"
                             : i == 1 ? "ETERNAL_BUTTON_HOVER" : "ETERNAL_BUTTON_FOCUS";
        Img(sprite, bx, d.btnY, 240, 58, Tint(255, 255, 255, a));
        Text(body_, 26, bx + 120, d.btnY + 10, Alpha(C_TEXT, a), i ? "取消" : "确定", .5f);
    }
}

// ============================================================ 勇敢举动's reveal (departure screen)
// The drawn curses in the board's order, half on each side of the pit, four a row. Face-down cards come up first, then
// turn over one by one, left and right in turn (about three seconds for any number); the name and tier follow.
namespace {
// 勇敢举动 reveal timing: dealt out of the pit one after another (about a second for any number), then turned over in order
constexpr float kRevealTurn = .3f, kRevealFly = .55f, kRevealName = .3f;
struct RevealClock { float deal, flip0, step; };
RevealClock RevealTiming(int n) {
    const float deal = std::min(.06f, 1.f / float(std::max(n, 1)));
    return {deal, 1.f + deal * n + kRevealFly + .3f, std::min(.12f, 1.8f / float(std::max(n, 1)))};
}
int RevealCount(const Tiers& drawn) {
    int n = 0;
    for (int r = 0; r < kRows; ++r) for (int i : Layout().rows[r]) if (drawn[i]) ++n;
    return n;
}
}

float ShenyuanUI::RevealSeconds(const Tiers& drawn) const {
    const int n = RevealCount(drawn);
    if (!n) return 0;
    const RevealClock c = RevealTiming(n);
    return c.flip0 + c.step * float(n - 1) + kRevealTurn + kRevealName;
}

void ShenyuanUI::DrawReveal(ImDrawList* dl, ImVec2 screen, const Tiers& drawn, float life, float a) {
    if (!dl || a <= 0) return;
    Begin(dl, sp_, screen);
    std::vector<int> list;
    for (int r = 0; r < kRows; ++r) for (int i : Layout().rows[r]) if (drawn[i]) list.push_back(i);
    const int n = int(list.size());
    if (!n) return;
    constexpr float S = 64, pitchX = 122, pitchY = 100, kTurn = kRevealTurn, kFly = kRevealFly, kPitX = 960, kPitY = 410;
    constexpr int kCols = 4;
    // dealt out of the pit one after another (about a second for any number), then turned over in the same order
    const RevealClock clk = RevealTiming(n);
    const float deal = clk.deal, flip0 = clk.flip0, step = clk.step;
    const int level = Level(shenyuan::Total(drawn));
    const Rgb lc = LevelRgb(level);
    char b[64];
    sprintf_s(b, "勇敢举动　抽到 %d 项诅咒", n);
    const float headIn = Clamp01((life - 1.f) / .5f);
    TextMid(bold_, 30, 960, 58 + 8 * (1 - headIn), Tint(246, 226, 232, headIn * a), b, .5f);
    if (curseKey && *curseKey) {   // where to see them again, with what each does
        const std::string hint = std::string("按 ") + curseKey + " 查看诅咒";
        TextMid(body_, 21, 960, 100 + 8 * (1 - headIn), Tint(222, 214, 236, .85f * headIn * a), hint.c_str(), .5f);
    }
    const int left = (n + 1) / 2;
    for (int k = 0; k < n; ++k) {
        const bool right = k >= left;
        const int j = right ? k - left : k, count = right ? n - left : left;
        const int rows = (count + kCols - 1) / kCols, r = j / kCols, c = j % kCols, inRow = std::min(kCols, count - r * kCols);
        const float cx = right ? 1650.f : 270.f;
        const float x = cx - (inRow * pitchX - (pitchX - S)) / 2 + c * pitchX;
        const float y = 430 - (rows * pitchY - (pitchY - S - 30)) / 2 + r * pitchY;
        const int order = right ? 2 * j + 1 : 2 * j;
        const float launch = 1.f + deal * order, fly = Clamp01((life - launch) / kFly);
        if (fly <= 0) continue;
        if (life - launch < .35f) SoftDot(kPitX, kPitY, 220, Col(lc, .3f * (1 - (life - launch) / .35f) * a));   // the pit flares as it lets one go
        const float e = Ease(fly), sc = .3f + .7f * e;
        const float px = kPitX + (x + S / 2 - kPitX) * e, py = kPitY + (y + S / 2 - kPitY) * e - 120 * std::sin(IM_PI * e);
        const float p = Clamp01((life - flip0 - step * order) / kTurn);
        const float squash = std::max(std::abs(std::cos(p * IM_PI)), .04f), w = S * squash, xx = x + (S - w) / 2, yy = y;
        if (p < .5f) {
            CardBackAt(bold_, px, py, S * sc * squash, S * sc, (1 - e) * (right ? 1.6f : -1.6f), level, a * Clamp01(fly * 4), fly < 1 ? 1 - e : 0, S * sc);
            continue;
        }
        const int i = list[k], t = drawn[i];
        const Rgb tc = TierRgb(i, t), top = Mix(tc, {20, 14, 30}, .55f), bot = Mix(tc, {10, 6, 16}, .82f);
        const float flash = 1 - Clamp01((p - .5f) / .5f);
        for (int q = 1; q <= 3; ++q) Rect(xx - 3 * q, yy - 3 * q, xx + w + 3 * q, yy + S + 3 * q, Col(tc, (.06f + .02f * t) * a));
        g.dl->AddRectFilledMultiColor(g.P(xx, yy), g.P(xx + w, yy + S), Col(top, .97f * a), Col(top, .97f * a), Col(bot, .97f * a), Col(bot, .97f * a));
        g.dl->AddRect(g.P(xx, yy), g.P(xx + w, yy + S), Col(Mix(tc, {255, 255, 255}, .25f), a), 0, 0, 2.f * g.s);
        GlyphBox(bold_, i, xx + w / 2, yy + S / 2 + 1, w * .64f, S * .64f, Tint(255, 250, 244, a));
        if (flash > 0) Rect(xx, yy, xx + w, yy + S, Tint(255, 255, 255, .55f * flash * a));
        const float nameIn = Clamp01((life - flip0 - step * order - kTurn) / kRevealName);
        TextMid(body_, 20, x + S / 2, y + S + 20, Tint(246, 238, 236, nameIn * a), TierText(i, t).c_str(), .5f);
    }
}

// 勇敢举动's hand: as many face-down cards as a draw at this level usually brings (3..13; 深渊 2 and up all fill it),
// fanned around a pivot below. Dealt out of one stack at its centre when the view comes up; on a level change they gather and fan out again with a flare; a
// slow wave lifts one card after another, lit from behind; embers drift up over the hand.
void ShenyuanUI::DrawBraveFan(float cx, float pivotY, float R, float cw, float ch, int level, float a) {
    const int n = std::clamp(int(std::lround(BraveCount(level, Solo(), ShownBans()).mean)), 3, 13);
    const Rgb lc = LevelRgb(level);
    const float fx = braveFx_, flash = Clamp01(1 - fx / .5f);
    const float spread = fx < .14f ? 1 - .85f * Ease(fx / .14f) : .15f + .85f * EaseBack((fx - .14f) / .45f);
    const float stepA = std::min(.11f, 1.f / float(std::max(n - 1, 1)));   // radians between cards, ±0.5 at most
    const float top = pivotY - R, deck = top + ch * .35f;   // the stack the hand is dealt from
    SoftDot(cx, top + ch * .2f, R * 2.2f, Col(lc, (.16f + .05f * std::sin(time_ * 1.4f) + .3f * flash) * a));
    for (int e = 0; e < 14; ++e) {
        const float h1 = Hash(unsigned(e) * 3 + 1), h2 = Hash(unsigned(e) * 3 + 2), h3 = Hash(unsigned(e) * 3 + 3);
        const float span = R * .7f, rise = std::fmod(time_ * (16 + 22 * h2) + h1 * span, span);
        const float x = cx + (h3 - .5f) * R * 1.4f + 10 * std::sin(time_ * (.4f + h1) + float(e)), y = top + ch * .5f - rise;
        SoftDot(x, y, 6 + 10 * h2, Col(Mix(lc, {255, 220, 230}, .45f), std::sin(IM_PI * rise / span) * (.25f + .45f * h1) * a));
    }
    for (int k = 0; k < n; ++k) {
        const float in = Ease((braveIn_ - .05f * float(k)) / .38f);
        if (in <= 0) continue;
        const float off = float(k) - (n - 1) / 2.f;
        const float ang = off * stepA * spread + .015f * std::sin(time_ * .8f + k * .3f);
        const float wave = std::pow(std::max(0.f, std::sin(time_ * 1.1f - k * .45f)), 8.f);
        const float r = R + 12 * wave + 10 * flash;
        const float sx = cx + std::sin(ang) * r, sy = pivotY - std::cos(ang) * r;
        const float x = cx + (sx - cx) * in, y = deck + (sy - deck) * in - 26 * std::sin(IM_PI * in);
        CardBackAt(bold_, x, y, cw, ch, ang * in, level, a * Clamp01(in * 2), .8f * wave + flash);
    }
}

// 勇敢举动's level, in the game's own option-selector look rather than a stretched row plate: a band lit along its top and
// bottom edges (MENU_FE_bg_00 at its own proportions), violet smoke behind the level, the native chevrons either side
// (MENU_In_Arrow_04; pointed at: nudged out and lit from behind by MENU_In_Arrow_02) and the native focus flourish
// (MENU_In_Cursor_00) along the bottom edge. A step slides the new level in from its side, kicks that chevron and flares
// the smoke. At either end the chevron there goes dark.
void ShenyuanUI::DrawLevelSelector(float cx, float y, int level, float a) {
    const Rgb lc = LevelRgb(level), hot = Mix(lc, {255, 255, 255}, .35f), soft = Mix(lc, {255, 255, 255}, .55f);
    const float sx = cx - kStepW / 2, my = y + kStepH / 2;
    const bool focused = focus_ == kRowTarget && !still_, hover = !still_ && Hit(mouse_, sx, y, kStepW, kStepH);
    const float kick = braveFx_ < .32f ? 1 - braveFx_ / .32f : 0;   // 1 right after a step
    // the band and the smoke behind the level
    Img("MENU_FE_bg_00", sx, y, kStepW, kStepH, Tint(232, 222, 255, (focused || hover ? 1.f : .82f) * a));
    const float breathe = .5f + .5f * std::sin(time_ * 1.6f);
    Img("MENU_In_Cursor_22", cx - 250, my - 64, 500, 128, Col(soft, (.42f + .14f * breathe + .45f * kick) * a));
    if (focused || hover) {
        const float fa = (focused ? .85f : .45f) + .15f * breathe;
        Img("MENU_In_Cursor_00", cx - 204, y + kStepH - 146, 408, 166, Tint(236, 228, 255, fa * a));
    }
    // the level; a step slides it in from that side
    char b[32];
    const float t = Ease(Clamp01(braveFx_ / .24f));
    if (t < 1 && braveFrom_) {
        sprintf_s(b, "深渊 %d", braveFrom_);
        TextMid(bold_, 48, cx - braveDir_ * 54 * t, my - 2, Col(hot, (1 - t) * a), b, .5f);
    }
    sprintf_s(b, "深渊 %d", level);
    TextMid(bold_, 48, cx + braveDir_ * 54 * (1 - t), my - 2, Col(hot, (braveFrom_ ? t : 1.f) * a), b, .5f);
    if (client) return;   // the host turns it
    for (int s = -1; s <= 1; s += 2) {
        const bool can = s < 0 ? BraveShown() > kBraveMin : BraveShown() < BraveMax();
        const bool hv = can && !still_ && Hit(mouse_, s < 0 ? sx : sx + kStepW - kStepArrow, y, kStepArrow, kStepH);
        const float k = braveDir_ == s ? kick : 0, out = 4.f * float(hv) + 12 * std::sin(IM_PI * (1 - k)) * float(k > 0);
        const float ax = (s < 0 ? sx + kStepArrow / 2 : sx + kStepW - kStepArrow / 2) + s * out;
        const ImVec2 u0 = s < 0 ? ImVec2{0, 0} : ImVec2{1, 0}, u1 = s < 0 ? ImVec2{1, 1} : ImVec2{0, 1};   // drawn pointing left
        const float glow = std::min(1.f, (hv ? .8f : focused && can ? .25f : 0.f) + k);
        if (glow > 0) Img("MENU_In_Arrow_02", ax - 38, my - 45, 76, 90, Col(soft, glow * a), u0, u1);
        const ImU32 c = !can ? Tint(96, 90, 120, .45f * a) : hv || k > 0 ? Tint(255, 250, 244, a) : Alpha(C_GOLD, a);
        Img("MENU_In_Arrow_04", ax - 19, my - 26, 38, 52, c, u0, u1);
    }
}

// 新手引导: . A note hanging under the 勇敢举动 button on the first
// three openings of the page, until the player tries 勇敢举动 or closes the note; the button breathes while it is up.
bool ShenyuanUI::TipLive() const { return tipNow_ && !client && party.empty() && !brave && braveTip_ != kTipDone && !plansOpen_ && !dialog_ && !still_; }

void ShenyuanUI::DrawBraveTip(float a) {
    const float in = Clamp01((time_ - .8f) / .35f);
    if (in <= 0) return;
    a *= in;
    const float x = kTipX, y = kTipY - (1 - EaseBack(in)) * 12 + 2 * std::sin(time_ * 2.f), px = kBraveX + kToolW / 2;
    const bool hv = Hit(mouse_, x, y - 14, kTipW, kTipH + 14), closeHv = hv && Hit(mouse_, x + kTipW - kTipClose, y, kTipClose, kTipClose);
    const ImU32 bg = Tint(14, 11, 30, .97f * a), edge = Tint(236, 150, 170, (hv && !closeHv ? 1.f : .7f) * a);
    Rect(x + 8, y + 10, x + kTipW + 8, y + kTipH + 10, Tint(0, 0, 0, .35f * a));
    Rect(x, y, x + kTipW, y + kTipH, bg);
    Img("MENU_In_Cursor_22", x - 30, y - 10, kTipW + 60, kTipH + 20, Tint(236, 140, 170, (hv && !closeHv ? .5f : .3f) * a));
    Img9("MENU_In_bg_17", x, y, kTipW, kTipH, Tint(255, 236, 244, (hv && !closeHv ? 1.f : .9f) * a), 70, .5f);
    // the pointer up to the button
    g.dl->AddTriangleFilled(g.P(px - 12, y + 1), g.P(px + 12, y + 1), g.P(px, y - 13), bg);
    Line(px - 12, y, px, y - 13, edge, 1.5f); Line(px, y - 13, px + 12, y, edge, 1.5f);
    // what it says
    TextMid(bold_, 25, x + 24, y + 30, Alpha(C_GOLD, a), "不想自己挑诅咒？");
    Text(body_, 21, x + 24, y + 54, Alpha(C_TEXT, a), "开「勇敢举动」只选深渊等级，诅咒在出击时随机抽取，还多拿黄金种子和 ×1.35 积分。", 0, kTipW - 48);
    if (hv && !closeHv) TextMid(body_, 20, x + kTipW - 54, y + 30, Alpha(C_TEXT, a), "点击开启", 1);
    // 关闭
    const float qx = x + kTipW - kTipClose / 2, qy = y + kTipClose / 2;
    const ImU32 qc = closeHv ? Tint(255, 250, 244, a) : Alpha(C_DIM, a);
    Line(qx - 7, qy - 7, qx + 7, qy + 7, qc, 2); Line(qx + 7, qy - 7, qx - 7, qy + 7, qc, 2);
}

//============================================================ 局内「本局诅咒」
// The running expedition's curses as the departure reveal shows them: tier-coloured cards in the board's order, the name
// and tier under each, up to 12 a row (勇敢举动 at its top level draws about 50: five rows). The focused card's effect in a
// strip under them. A pause banner of the damage meter's may sit at the top (y 108-208): everything stays below y 236.
namespace {
constexpr float kRvS = 64, kRvPitchX = 130, kRvPitchY = 104, kRvNameH = 30;
constexpr int kRvPerRow = 12;
constexpr float kRvTop = 236, kRvBottom = 1000, kRvHeadH = 84, kRvHeadGap = 30, kRvDetailGap = 24, kRvDetailH = 120;
constexpr float kRvDetailW = 1180, kRvFootY = 1046, kRvHintY = 244, kRvFade = 110;
constexpr float kAskW = 780, kAskH = 320, kAskX = 960 - kAskW / 2, kAskY = 540 - kAskH / 2, kAskBtnW = 240, kAskBtnH = 58;
constexpr float kAskBtnY = kAskY + 158;
float AskBtnX(int k) { return k ? 960 + 20.f : 960 - 20 - kAskBtnW; }
std::vector<int> RunOrder(const Tiers& t) {
    std::vector<int> o;
    for (int r = 0; r < kRows; ++r) for (int i : Layout().rows[r]) if (t[i]) o.push_back(i);
    return o;
}
struct RvLayout { std::vector<ImVec2> at; std::vector<int> row; float headY, gridY, detailY; int rows; };
RvLayout RunViewLayout(int n) {
    RvLayout L;
    L.rows = std::max(1, (n + kRvPerRow - 1) / kRvPerRow);
    const int per = std::max(1, (n + L.rows - 1) / L.rows);   // rows as even as they come
    const float gridH = (L.rows - 1) * kRvPitchY + kRvS + kRvNameH;
    const float total = kRvHeadH + kRvHeadGap + gridH + kRvDetailGap + kRvDetailH;
    L.headY = std::max(kRvTop, (kRvTop + kRvBottom) / 2 - total / 2);
    L.gridY = L.headY + kRvHeadH + kRvHeadGap;
    L.detailY = L.gridY + gridH + kRvDetailGap;
    for (int k = 0; k < n; ++k) {
        const int r = k / per, c = k % per, inRow = std::min(per, n - r * per);
        L.at.push_back({960 - (inRow * kRvPitchX - (kRvPitchX - kRvS)) / 2 + c * kRvPitchX, L.gridY + r * kRvPitchY});
        L.row.push_back(r);
    }
    return L;
}
std::string RunEffect(int i, int t) {   // the tier's effect without its trailing note such as （原版）
    const Option& o = kOptions[i];
    std::string s = o.effect[std::clamp(t, 1, int(o.tiers)) - 1];
    static const std::string open = "（", close = "）";
    const size_t at = s.rfind(open);
    if (at != std::string::npos && at > 0 && s.size() >= close.size() && s.compare(s.size() - close.size(), close.size(), close) == 0) s.erase(at);
    return s;
}
// a face-up card as the reveal turns it over: tier-coloured, a faint halo, the curse's silhouette
void CardFace(ImFont* bold, int i, int t, float x, float y, float S, float a) {
    const Rgb tc = TierRgb(i, t), top = Mix(tc, {20, 14, 30}, .55f), bot = Mix(tc, {10, 6, 16}, .82f);
    for (int q = 1; q <= 3; ++q) Rect(x - 3 * q, y - 3 * q, x + S + 3 * q, y + S + 3 * q, Col(tc, (.06f + .02f * t) * a));
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + S, y + S), Col(top, .97f * a), Col(top, .97f * a), Col(bot, .97f * a), Col(bot, .97f * a));
    g.dl->AddRect(g.P(x, y), g.P(x + S, y + S), Col(Mix(tc, {255, 255, 255}, .25f), a), 0, 0, 2.f * g.s);
    Glyph(bold, i, x + S / 2, y + S / 2 + 1, S * .64f, Tint(255, 250, 244, a));
}
// dark under the text, soft at the sides; the native divider along the top and bottom edges
void RvBand(float x, float y, float w, float h, float a) {
    const ImU32 clear = Tint(6, 6, 14, 0), dark = Tint(6, 6, 14, .8f * a);
    g.dl->AddRectFilledMultiColor(g.P(x - kRvFade, y), g.P(x, y + h), clear, dark, dark, clear);
    Rect(x, y, x + w, y + h, dark);
    g.dl->AddRectFilledMultiColor(g.P(x + w, y), g.P(x + w + kRvFade, y + h), dark, clear, clear, dark);
    Img("MENU_In_Line_00", x - 60, y - 1, w + 120, 3, Tint(214, 204, 240, .5f * a));
    Img("MENU_In_Line_00", x - 60, y + h - 2, w + 120, 3, Tint(214, 204, 240, .5f * a));
}
float RvKeyW(ImFont* bold, const char* label) { return TextW(bold, 20, label) + 20; }
void RvKeyCap(ImFont* bold, const char* label, float x, float cy, float a) {
    const float w = RvKeyW(bold, label), h = 30;
    g.dl->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * g.s);
    g.dl->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .7f * a), 4 * g.s, 0, 1.4f * g.s);
    TextMid(bold, 20, x + w / 2, cy, Alpha(C_TEXT, a), label, .5f);
}
// a line of [key] label pairs and plain notes, centred on cx
struct RvHint { std::string key, text; ImU32 col; };
void RvHints(ImFont* body, ImFont* bold, const std::vector<RvHint>& items, float cx, float cy, float a) {
    float w = 0;
    for (size_t k = 0; k < items.size(); ++k)
        w += (k ? 40 : 0) + (items[k].key.empty() ? 0 : RvKeyW(bold, items[k].key.c_str()) + 10) + TextW(body, 20, items[k].text.c_str());
    float x = cx - w / 2;
    for (size_t k = 0; k < items.size(); ++k) {
        if (k) x += 40;
        if (!items[k].key.empty()) { RvKeyCap(bold, items[k].key.c_str(), x, cy, a); x += RvKeyW(bold, items[k].key.c_str()) + 10; }
        TextMid(body, 20, x, cy, Alpha(items[k].col, a), items[k].text.c_str());
        x += TextW(body, 20, items[k].text.c_str());
    }
}
}  // namespace

void ShenyuanUI::RunOpen(const RunCurseView& v) {
    if (v.coop && v.pause == 0) { runMode_ = 1; askFocus_ = 0; Emit(AbyssUiCue::PanelOpen); return; }   // a team: ask first
    if (v.pause == 0) { pauseWish_ = 1; runPaused_ = true; runPauseSeen_ = false; }                       // alone: pause at once
    runMode_ = 2; runAge_ = 0;
    Emit(AbyssUiCue::PanelOpen);
}

void ShenyuanUI::RunAnswer(bool pause) {
    if (pause) { pauseWish_ = 1; runPaused_ = true; runPauseSeen_ = false; }
    runMode_ = 2; runAge_ = 0;
    Emit(AbyssUiCue::Confirm);
}

void ShenyuanUI::RunClose(bool cue) {
    if (runPaused_) pauseWish_ = 0;   // only the pause this view asked for; the game lets go only of its own player's pause
    runPaused_ = runPauseSeen_ = false;
    if (cue) Emit(runMode_ == 1 ? AbyssUiCue::Cancel : AbyssUiCue::PanelClose);
    runMode_ = 0;
}

void ShenyuanUI::FrameRunView(const RunCurseView& v, const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    const bool on = v.curse.on;
    if (!dl) {   // state: the key, the run ending, the pause
        if (on) {
            if (v.curse.tiers != runTiers_) runFocus_ = 0;
            runTiers_ = v.curse.tiers; runBrave_ = v.curse.brave; runCoop_ = v.coop; runLevel_ = v.curse.Level(); runStrength_ = v.curse.Strength();   // a run ending keeps the last while it fades
        }
        runPause_ = v.pause;
        if (v.key && *v.key) runKey_ = v.key;
        if (runPaused_) {   // the pause this view asked for: once on, anyone letting it go or taking it over ends the claim
            if (v.pause == 1) runPauseSeen_ = true;
            else if (runPauseSeen_ || v.pause == 2 || v.pause < 0) runPaused_ = runPauseSeen_ = false;
        }
        if (!on) { if (runMode_) RunClose(false); }
        else if (in.runList) { if (runMode_) RunClose(true); else RunOpen(v); }
        runHint_ = on && !runMode_ && v.pause > 0;
        return;
    }
    dt = std::min(dt, .1f);
    runAge_ += dt;
    runT_ = std::clamp(runT_ + (runMode_ == 2 ? 1.f : -1.f) * dt / .2f, 0.f, 1.f);
    askT_ = std::clamp(askT_ + (runMode_ == 1 ? 1.f : -1.f) * dt / .16f, 0.f, 1.f);
    hintWait_ = runHint_ ? hintWait_ + dt : 0;   // not while a pause the view just let go of is still on its way out
    hintT_ = std::clamp(hintT_ + (runHint_ && hintWait_ > .35f ? 1.f : -1.f) * dt / .25f, 0.f, 1.f);
    Begin(dl, sp_, screen);
    const ImVec2 m = ToVirtual(in.mouse);
    if (runMode_ == 1) InputRunAsk(in, m);
    else if (runMode_ == 2) InputRunView(in, m);
    const float veil = std::max(Ease(runT_), Ease(askT_));
    if (veil > 0) g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 2, 8, .84f * veil));
    if (debugPauseBanner && runPause_ > 0 && !(runPaused_ && runMode_)) {   // stand-in: the meter hides its own line under this view's pause
        const float a = 1, w = 560, cx = 960, cy = 158;
        g.dl->AddRectFilledMultiColor(g.P(cx - w / 2, cy - 50), g.P(cx, cy + 50), Tint(4, 6, 12, 0), Tint(4, 6, 12, .85f * a), Tint(4, 6, 12, .85f * a), Tint(4, 6, 12, 0));
        g.dl->AddRectFilledMultiColor(g.P(cx, cy - 50), g.P(cx + w / 2, cy + 50), Tint(4, 6, 12, .85f * a), Tint(4, 6, 12, 0), Tint(4, 6, 12, 0), Tint(4, 6, 12, .85f * a));
        TextMid(bold_, 32, cx, cy - 15, Alpha(C_TEXT, a), "游戏已暂停", .5f);
        TextMid(body_, 20, cx, cy + 23, Alpha(C_DIM, a), runPause_ == 1 ? "你暂停了游戏 · 按 F7 继续" : "队友暂停了游戏 · 按 F7 继续", .5f);
    }
    if (hintT_ > 0) DrawRunHint(Ease(hintT_));
    if (runT_ > 0) DrawRunView(v, Ease(runT_));
    if (askT_ > 0) DrawRunAsk(Ease(askT_));
}

void ShenyuanUI::InputRunAsk(const UiInput& in, ImVec2 m) {
    if (in.back || in.rclick) { RunClose(true); return; }
    if (in.left || in.right) { askFocus_ ^= 1; Emit(AbyssUiCue::Navigate); }
    for (int k = 0; k < 2; ++k)
        if (Hit(m, AskBtnX(k), kAskBtnY, kAskBtnW, kAskBtnH)) {
            if (in.mouseMoved && askFocus_ != k) { askFocus_ = k; Emit(AbyssUiCue::Navigate); }
            if (in.click) { RunAnswer(k == 0); return; }
        }
    if (in.confirm) RunAnswer(askFocus_ == 0);
}

void ShenyuanUI::InputRunView(const UiInput& in, ImVec2 m) {
    if (in.back || in.rclick) { RunClose(true); return; }
    const std::vector<int> order = RunOrder(runTiers_);
    const int n = int(order.size());
    if (!n) return;
    runFocus_ = std::clamp(runFocus_, 0, n - 1);
    const RvLayout L = RunViewLayout(n);
    int f = runFocus_;
    if (in.left) f = (f + n - 1) % n;
    if (in.right) f = (f + 1) % n;
    if (in.up || in.down) {   // the nearest card of the row above / below
        const int r = L.row[f] + (in.down ? 1 : -1);
        if (r >= 0 && r < L.rows) {
            float best = 1e9f;
            for (int k = 0; k < n; ++k)
                if (L.row[k] == r && std::abs(L.at[k].x - L.at[runFocus_].x) < best) { best = std::abs(L.at[k].x - L.at[runFocus_].x); f = k; }
        }
    }
    if (in.mouseMoved || in.click)
        for (int k = 0; k < n; ++k)
            if (Hit(m, L.at[k].x - 20, L.at[k].y - 8, kRvS + 40, kRvS + kRvNameH + 8)) f = k;
    if (f != runFocus_) { runFocus_ = f; Emit(AbyssUiCue::Navigate); }
}

void ShenyuanUI::DrawRunView(const RunCurseView& v, float a) {
    (void)v;
    const std::vector<int> order = RunOrder(runTiers_);
    const int n = int(order.size());
    const RvLayout L = RunViewLayout(n);
    const int level = runLevel_;
    const float rise = (1 - a) * 16;
    {   // 深渊 N (勇敢举动), how many and how strong the enemies are
        char b[48];
        sprintf_s(b, "深渊 %d", level);
        const char* tag = "勇敢举动";
        const float tw = TextW(bold_, 36, b), gw = runBrave_ ? TextW(bold_, 20, tag) + 22 : 0, w = tw + (gw ? 16 + gw : 0);
        const float x = 960 - w / 2, cy = L.headY + 24 + rise;
        Img("VEIL_GLOW", 960 - 380, cy - 130, 760, 280, Tint(150, 110, 230, .16f * a));
        TextMid(bold_, 36, x, cy, Col(Mix(LevelRgb(level), {255, 255, 255}, .3f), a), b);
        if (gw) {
            const float tx = x + tw + 16;
            Rect(tx, cy - 15, tx + gw, cy + 15, Tint(96, 30, 62, .92f * a));
            g.dl->AddRect(g.P(tx, cy - 15), g.P(tx + gw, cy + 15), Tint(236, 150, 170, .75f * a), 0, 0, 1.2f * g.s);
            TextMid(bold_, 20, tx + gw / 2, cy, Tint(255, 228, 234, a), tag, .5f);
        }
        const std::string sub = (n ? std::to_string(n) + " 项诅咒" : std::string("没有诅咒")) + "　·　敌人强度 " + DepthLabel(runStrength_);
        TextMid(body_, 21, 960, L.headY + 66 + rise, Tint(214, 206, 232, .9f * a), sub.c_str(), .5f);
    }
    if (!n) return;
    runFocus_ = std::clamp(runFocus_, 0, n - 1);
    for (int k = 0; k < n; ++k) {   // dealt in quickly, in order
        const int i = order[k], t = runTiers_[i];
        const float in = Ease(Clamp01((runAge_ - std::min(.35f, .012f * k)) / .18f)), ka = a * in;
        const bool f = k == runFocus_;
        const float x = L.at[k].x, y = L.at[k].y + (1 - in) * 12 + rise - (f ? 3 : 0);
        if (f) SoftDot(x + kRvS / 2, y + kRvS / 2, kRvS * 2.6f, Col(TierRgb(i, t), .38f * ka));
        CardFace(bold_, i, t, x, y, kRvS, ka * (f ? 1 : .9f));
        if (f) Brackets(x - 7, y - 7, kRvS + 14, kRvS + 14, Tint(236, 226, 255, .95f * ka), 14);
        TextMid(body_, 20, x + kRvS / 2, y + kRvS + 18, f ? Tint(255, 250, 244, ka) : Tint(222, 214, 212, .8f * ka), TierText(i, t).c_str(), .5f);
    }
    {   // the focused card: what it does, how it changes the run
        const int i = order[runFocus_], t = runTiers_[i];
        const Option& o = kOptions[i];
        const Rgb tc = TierRgb(i, t);
        // as wide as this run's longest text needs (the same for every card, so moving the cursor does not resize it)
        float textW = 0;
        for (int j : order) {
            const Option& p = kOptions[j];
            textW = std::max({textW, TextW(bold_, 28, p.name) + 130, TextW(body_, 22, RunEffect(j, runTiers_[j]).c_str()), TextW(body_, 20, p.play)});
        }
        const float S = 76, w = std::clamp(36 + S + 30 + textW + 56, 720.f, kRvDetailW), x = 960 - w / 2, y = L.detailY + rise, h = kRvDetailH;
        RvBand(x, y, w, h, a);
        CardFace(bold_, i, t, x + 36, y + (h - S) / 2, S, a);
        const float x1 = x + 36 + S + 30;
        TextMid(bold_, 28, x1, y + 30, Tint(255, 250, 244, a), o.name);
        float nx = x1 + TextW(bold_, 28, o.name) + 14;
        if (o.tiers > 1) {   // the tier, and one diamond per tier lit up to it
            const char* tn = kTierName[TierStep(i, t)];
            TextMid(bold_, 24, nx, y + 31, Col(Mix(tc, {255, 255, 255}, .3f), a), tn);
            nx += TextW(bold_, 24, tn) + 16;
            for (int s = 0; s < o.tiers; ++s) Diamond(nx + 6 + s * 18.f, y + 31, 6, s < t ? Col(tc, a) : Tint(120, 112, 140, .55f * a));
        }
        TextMid(body_, 22, x1, y + 68, Alpha(C_TEXT, .96f * a), RunEffect(i, t).c_str());
        if (o.play && *o.play) TextMid(body_, 20, x1, y + 100, Alpha(C_DIM, a), o.play);
    }
    // keys, and whether the game is paused under it
    std::vector<RvHint> hints = {{"← → ↑ ↓", "选择", C_TEXT}, {runKey_, "关闭", C_TEXT}};
    if (runPause_ == 0) hints.push_back({"", runPaused_ ? "正在暂停…" : "游戏没有暂停", runPaused_ ? C_DIM : C_COST});
    else if (runPause_ == 1) hints.push_back({"", runPaused_ ? (runCoop_ ? "全队已暂停，关闭后继续" : "游戏已暂停，关闭后继续") : "游戏已暂停", C_BLUE});
    else if (runPause_ == 2) hints.push_back({"", "队友暂停了游戏", C_BLUE});
    RvHints(body_, bold_, hints, 960, kRvFootY + rise, .92f * a);
}

void ShenyuanUI::DrawRunAsk(float a) {
    const float y = kAskY + (1 - a) * 12;
    Img("ETERNAL_DIALOG", kAskX, y, kAskW, kAskH, Tint(255, 255, 255, a));
    Text(bold_, 34, 960, y + 36, Alpha(C_TEXT, a), "暂停全队？", .5f);
    const std::string sub = "暂停后，队友也可以按 " + runKey_ + " 查看本局诅咒";
    Text(body_, 22, 960, y + 94, Tint(214, 206, 232, .92f * a), sub.c_str(), .5f);
    const char* label[2] = {"暂停全队", "不暂停"};
    for (int k = 0; k < 2; ++k) {
        const float bx = AskBtnX(k), by = kAskBtnY + (y - kAskY);
        Img(k == askFocus_ ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", bx, by, kAskBtnW, kAskBtnH, Tint(255, 255, 255, a));
        Text(body_, 26, bx + kAskBtnW / 2, by + 10, Alpha(C_TEXT, a), label[k], .5f);
    }
    RvHints(body_, bold_, {{"Esc", "取消", C_DIM}}, 960, y + kAskH - 66, .9f * a);
}

void ShenyuanUI::DrawRunHint(float a) {
    //under the pause banner, no box: a faint dark band that fades out at both ends, the
    // native divider above and below it breathing slowly, [K] 查看本局诅咒 on it; drops in from the banner
    const char* text = "查看本局诅咒";
    const float kw = RvKeyW(bold_, runKey_.c_str()), tw = TextW(body_, 22, text), inner = kw + 12 + tw;
    const float w = inner + 220, h = 44, cx = 960, cy = kRvHintY - (1 - a) * 10, x = cx - w / 2, y = cy - h / 2;
    const float pulse = .5f + .5f * std::sin(runAge_ * 2.4f);
    Img("VEIL_GLOW", x - 40, y - 46, w + 80, h + 92, Tint(0, 0, 0, .42f * a));   // soft shade for bright scenes
    const ImU32 clear = Tint(8, 6, 18, 0), dark = Tint(8, 6, 18, .5f * a);
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(cx, y + h), clear, dark, dark, clear);
    g.dl->AddRectFilledMultiColor(g.P(cx, y), g.P(x + w, y + h), dark, clear, clear, dark);
    const ImU32 line = Tint(200, 180, 250, (.28f + .2f * pulse) * a);
    Img("MENU_In_Line_00", x, y - 1, w, 3, line);
    Img("MENU_In_Line_00", x, y + h - 2, w, 3, line);
    const float x0 = cx - inner / 2;
    RvKeyCap(bold_, runKey_.c_str(), x0, cy, a);
    TextMid(body_, 22, x0 + kw + 12, cy, Alpha(C_TEXT, .92f * a), text);
}
