#include "DmUi.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>

namespace dm::ui {
namespace {
#include "DmUiAtlas.inc"

// 夜雨菜单配色（与永夜、换装面板一致）：骨白正文、灰褐次要、淡金强调、冷蓝状态、赭红提醒
constexpr ImU32 C_TEXT = IM_COL32(228, 222, 206, 255);
constexpr ImU32 C_DIM = IM_COL32(150, 146, 136, 255);
constexpr ImU32 C_GOLD = IM_COL32(204, 182, 128, 255);
constexpr ImU32 C_BLUE = IM_COL32(150, 186, 240, 255);
constexpr ImU32 C_WARN = IM_COL32(214, 128, 112, 255);
// 队员颜色：自己固定淡金，队友按 ID 顺序取
constexpr ImU32 kMember[5] = {IM_COL32(214, 186, 120, 255), IM_COL32(126, 168, 236, 255), IM_COL32(118, 196, 176, 255), IM_COL32(214, 140, 150, 255), IM_COL32(172, 152, 232, 255)};
// 属性：物理、魔力、火、雷、圣、未分类
constexpr ImU32 kElement[6] = {IM_COL32(206, 200, 188, 255), IM_COL32(104, 146, 255, 255), IM_COL32(238, 128, 66, 255), IM_COL32(236, 212, 84, 255), IM_COL32(250, 236, 186, 255), IM_COL32(92, 92, 104, 255)};
constexpr const char* kElementName[6] = {TK("物理"), TK("魔力"), TK("火"), TK("雷"), TK("圣"), TK("未分类")};   // shown via T()
// 异常：出血、冻伤、中毒、腐败、睡眠、发狂、咒死
// 技艺伤害：重演玫红（女爵）、破标青绿（铁之眼）、致命橙金；和异常、伤害分档的颜色都分得开
constexpr ImU32 kSkillColor[kSkills] = {IM_COL32(255, 255, 255, 255), IM_COL32(238, 124, 200, 255), IM_COL32(92, 222, 198, 255), IM_COL32(255, 160, 72, 255)};
constexpr ImU32 kAilment[kAilments] = {IM_COL32(214, 58, 64, 255), IM_COL32(150, 214, 246, 255), IM_COL32(128, 186, 76, 255), IM_COL32(222, 120, 64, 255), IM_COL32(140, 126, 230, 255), IM_COL32(246, 196, 64, 255), IM_COL32(150, 136, 160, 255)};

ImU32 Alpha(ImU32 c, float a) { a = std::clamp(a, 0.0f, 1.0f); return (c & 0x00FFFFFF) | (ImU32(float((c >> 24) & 0xFF) * a) << 24); }
ImU32 Tint(int r, int g, int b, float a) { return IM_COL32(r, g, b, int(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f)); }
ImU32 White(float a) { return Tint(255, 255, 255, a); }
ImU32 Mix(ImU32 x, ImU32 y, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto ch = [&](int sh) { return int(float((x >> sh) & 0xFF) + (float((y >> sh) & 0xFF) - float((x >> sh) & 0xFF)) * t); };
    return IM_COL32(ch(0), ch(8), ch(16), ch(24));
}
float Ease(float t) { t = std::clamp(t, 0.0f, 1.0f); return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }
float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
float Approach(float cur, float target, float rate, float dt) { return cur + (target - cur) * (1.0f - std::exp(-dt * rate)); }

// ---------------------------------------------------------------- 本帧绘制上下文（虚拟坐标 → 屏幕）
struct Ctx { ImDrawList* dl = nullptr; float s = 1, ox = 0, oy = 0; ImTextureID atlas{}; ImFont* body = nullptr; ImFont* bold = nullptr; ImFont* number = nullptr; };
Ctx g;
ImVec2 V(float x, float y) { return ImVec2(g.ox + x * g.s, g.oy + y * g.s); }
const SprInfo& Info(Spr id) { return kSprites[int(id)]; }
void ImgSub(Spr id, float x0, float y0, float x1, float y1, float sx0, float sy0, float sx1, float sy1, ImU32 col) {
    if (!g.atlas) return;
    const SprInfo& t = Info(id);
    const float kx = t.w / t.srcW, ky = t.h / t.srcH;
    const ImVec2 uv0((t.x + sx0 * kx) / kUiAtlasW, (t.y + sy0 * ky) / kUiAtlasH), uv1((t.x + sx1 * kx) / kUiAtlasW, (t.y + sy1 * ky) / kUiAtlasH);
    g.dl->AddImage(ImTextureRef(g.atlas), V(x0, y0), V(x1, y1), uv0, uv1, col);
}
void Img(Spr id, float x, float y, float w, float h, ImU32 col, bool flipX = false) {
    const SprInfo& t = Info(id);
    ImgSub(id, x, y, x + w, y + h, flipX ? t.srcW : 0, 0, flipX ? 0 : t.srcW, t.srcH, col);
}
// 横向三段：两端按高度等比、中段拉伸；inner 是贴图里对准目标矩形的部分，外圈光晕溢出。
void Img3H(Spr id, float x, float y, float w, float h, ImU32 col, float ix0, float iy0, float ix1, float iy1, float capL, float capR) {
    const SprInfo& t = Info(id);
    const float k = h / (iy1 - iy0);
    const float X0 = x - ix0 * k, Y0 = y - iy0 * k, Y1 = y + h + (t.srcH - iy1) * k, X3 = x + w + (t.srcW - ix1) * k;
    const float X1 = X0 + capL * k, X2 = std::max(X1, X3 - capR * k);
    ImgSub(id, X0, Y0, X1, Y1, 0, 0, capL, t.srcH, col);
    ImgSub(id, X1, Y0, X2, Y1, capL, 0, t.srcW - capR, t.srcH, col);
    ImgSub(id, X2, Y0, X3, Y1, t.srcW - capR, 0, t.srcW, t.srcH, col);
}
void Img9(Spr id, float x, float y, float w, float h, ImU32 col, float b, float k) {
    const SprInfo& t = Info(id);
    const float xs[4] = {x, x + b * k, x + w - b * k, x + w}, ys[4] = {y, y + b * k, y + h - b * k, y + h};
    const float us[4] = {0, b, t.srcW - b, t.srcW}, vs[4] = {0, b, t.srcH - b, t.srcH};
    for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) ImgSub(id, xs[i], ys[j], xs[i + 1], ys[j + 1], us[i], vs[j], us[i + 1], vs[j + 1], col);
}
float GlyphW(Spr id, float h) { const SprInfo& t = Info(id); return t.srcW / t.srcH * h; }
float Glyph(Spr id, float x, float cy, float h, ImU32 col) { const float w = GlyphW(id, h); Img(id, x, cy - h * 0.5f, w, h, col); return w; }
void Rect(float x0, float y0, float x1, float y1, ImU32 c) { g.dl->AddRectFilled(V(x0, y0), V(x1, y1), c); }
void HGrad(float x0, float y0, float x1, float y1, ImU32 l, ImU32 r) { g.dl->AddRectFilledMultiColor(V(x0, y0), V(x1, y1), l, r, r, l); }

// 从韧性条下沿往下渗紫雾，从左端起，长度是剩余时间，往左收完就是窗口结束。不碰韧性条和血条；慢慢飘，不闪。
struct Mist { bool boss = false; float W = 0, top = 0, span = 0, a = 0, time = 0; };   // top 雾从哪往下，span 剩余时间 0..1
float Rnd(int n, int salt) { const float v = std::sin(float(n * 37 + salt * 101 + 7) * 12.9898f) * 43758.547f; return v - std::floor(v); }
float Noise(float x, int salt) {   // 平滑噪声，随机数查表（每帧要算上千次）
    static const auto table = [] { std::array<float,256> r{}; for (int i = 0; i < 256; ++i) r[std::size_t(i)] = Rnd(i, 3); return r; }();
    const float f = std::floor(x), t = x - f, k = t * t * (3 - 2 * t); const unsigned n = unsigned(int(f)) + unsigned(salt) * 53u;
    return table[n & 255] * (1 - k) + table[(n + 1) & 255] * k;
}
void DrawMist(const Mist& c) {
    const float x0 = 0, x1 = c.W * std::clamp(c.span, 0.0f, 1.0f), bottom = c.top;
    const float soft = std::clamp(x1 * 0.5f, 0.5f, c.boss ? 26.0f : 14.0f), nums = c.boss ? 78.0f : 62.0f;                // 数字那一段雾淡一些
    auto ends = [&](float x) { return Smooth((x - x0) / soft) * Smooth((x1 - x) / soft); };
    auto depth = [&](float x, int layer) {
        const float n = Noise(x * (layer ? 0.040f : 0.019f) - c.time * (layer ? 0.50f : 0.28f), 20 + layer) * 0.68f + Noise(x * (layer ? 0.095f : 0.055f) + c.time * 0.36f, 30 + layer) * 0.32f;
        return std::clamp((n - 0.04f) * 1.25f, 0.0f, 1.0f) * (1.0f - 0.45f * Smooth((x - (c.W - nums - 20)) / 20));
    };
    if (x1 > 0.5f) {
        // 雾：两层，下沿飘动；每列五个高度，越往下越淡
        const float step = c.boss ? 8.0f : 4.0f, tall = (c.boss ? 27.0f : 20.0f) * std::min(1.0f, x1 / (c.boss ? 90.0f : 45.0f));   // 快收完时雾也跟着变短
        static constexpr float at[5] = {0, 0.22f, 0.48f, 0.76f, 1}, thick[5] = {1, 0.74f, 0.40f, 0.13f, 0};
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        const int columns = std::max(1, int(std::ceil((x1 - x0) / step)));
        for (int layer = 0; layer < 2; ++layer) {
            const ImU32 col = layer ? IM_COL32(186, 122, 255, 255) : IM_COL32(122, 54, 220, 255);
            g.dl->PrimReserve(columns * 24, (columns + 1) * 5);
            const unsigned first = g.dl->_VtxCurrentIdx;
            for (int k = 0; k < columns; ++k) for (unsigned row = 0; row < 4; ++row) {
                const unsigned p = first + unsigned(k) * 5 + row, q = p + 5;
                for (const unsigned id : {p, q, q + 1, p, q + 1, p + 1}) g.dl->PrimWriteIdx(ImDrawIdx(id));
            }
            for (int k = 0; k <= columns; ++k) {
                const float x = std::min(x1, x0 + step * float(k)), d = depth(x, layer), k0 = (layer ? 0.58f : 0.90f) * (0.30f + 0.70f * d) * ends(x) * c.a, deep = tall * (layer ? 0.66f : 1.0f) * (0.18f + 0.82f * d), sway = 4.0f * std::sin(x * 0.045f + c.time * 0.7f + float(layer));
                for (int row = 0; row < 5; ++row) g.dl->PrimWriteVtx(V(x + at[row] * sway, bottom + deep * at[row]), uv, Alpha(col, k0 * thick[row]));
            }
        }
        // 亮屑：跟着雾往下落，避开数字
        for (int k = 0; k < (c.boss ? 26 : 8); ++k) {
            const float q = std::fmod(c.time / (2.2f + 1.8f * Rnd(k, 12)) + Rnd(k, 13), 1.0f), x = (c.W - nums - 8) * Rnd(k, 14) + 4 + std::sin(c.time * 0.9f + float(k)) * 5, show = ends(x) * std::sin(q * 3.1416f);
            if (show > 0.02f) g.dl->AddCircleFilled(V(x, bottom + tall * 0.95f * q), (0.7f + 0.8f * Rnd(k, 15)) * g.s, Tint(212, 168, 255, 0.9f * show * c.a), 8);
        }
    }
}

// ---------------------------------------------------------------- 文字（带一层落影，压得住亮背景）
constexpr float kMinPx = 17;
float TextWRaw(ImFont* f, float px, const char* s, const char* e = nullptr) { return f->CalcTextSizeA(px, FLT_MAX, 0, s, e).x; }
float TextW(ImFont* f, float px, const char* s) { return TextWRaw(f, std::max(px, kMinPx), s); }
int Utf8Len(unsigned char c) { return c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; }
std::vector<std::string> Wrap(ImFont* f, float px, const char* text, float maxW) {
    std::vector<std::string> lines; std::string cur; float curW = 0;
    for (const char* p = text; *p;) {
        if (*p == '\n') { lines.push_back(cur); cur.clear(); curW = 0; ++p; continue; }
        const int n = Utf8Len(static_cast<unsigned char>(*p));
        std::string ch(p, size_t(n));
        const float cw = TextWRaw(f, px, ch.c_str());
        static constexpr const char* kNoStart[] = {"，", "。", "、", "；", "：", "！", "？", "」", "）", "』", "ー", "っ", "ゃ", "ゅ", "ょ", "ッ", "ャ", "ュ", "ョ", "ァ", "ィ", "ゥ", "ェ", "ォ"};   // i18n-ignore: punctuation
        bool closing = false; for (const char* c : kNoStart) closing = closing || ch == c;
        if (curW + cw > maxW && !cur.empty() && !closing) {
            const size_t space = ch == " " ? std::string::npos : cur.find_last_of(' ');
            if (space != std::string::npos && space > 0 && static_cast<unsigned char>(ch[0]) < 0x80 && static_cast<unsigned char>(cur[space - 1]) < 0x80) {
                std::string rest = cur.substr(space + 1); cur.resize(space);
                lines.push_back(cur); cur = rest; curW = TextWRaw(f, px, cur.c_str());
            } else { lines.push_back(cur); cur.clear(); curW = 0; }
            if (ch == " ") { p += n; continue; }
        }
        cur += ch; curW += cw; p += n;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
float Text(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0, float lineGap = 1.45f) {
    px = std::max(px, kMinPx);
    const std::vector<std::string> lines = wrapW > 0 ? Wrap(f, px, str, wrapW) : std::vector<std::string>{str};
    float yy = y;
    for (const auto& l : lines) {
        const float w = TextWRaw(f, px, l.c_str());
        const ImVec2 p = V(x - w * align, yy);
        g.dl->AddText(f, px * g.s, ImVec2(p.x + 1.5f * g.s, p.y + 2.0f * g.s), Alpha(IM_COL32(0, 0, 0, 200), float((col >> 24) & 0xFF) / 255.0f), l.c_str());
        g.dl->AddText(f, px * g.s, p, col, l.c_str());
        yy += px * lineGap;
    }
    return yy - y;
}
void TextMid(ImFont* f, float px, float x, float cy, ImU32 col, const char* str, float align = 0) { px = std::max(px, kMinPx); Text(f, px, x, cy - px * 0.54f, col, str, align); }
std::string Fit(ImFont* f, float px, const char* t, float maxW) {
    px = std::max(px, kMinPx);
    if (TextWRaw(f, px, t) <= maxW) return t;
    const float ell = TextWRaw(f, px, "…");
    std::string out;
    for (const char* p = t; *p;) {
        const int n = Utf8Len(static_cast<unsigned char>(*p));
        std::string next = out + std::string(p, size_t(n));
        if (TextWRaw(f, px, next.c_str()) + ell > maxW) break;
        out = next; p += n;
    }
    return out + "…";
}
void Spaced(ImFont* f, float px, float x, float y, ImU32 col, const char* s, float spacing) {
    float xx = x;
    for (const char* p = s; *p;) {
        const int n = Utf8Len(static_cast<unsigned char>(*p));
        g.dl->AddText(f, px * g.s, V(xx, y), col, p, p + n);
        xx += TextWRaw(f, px, p, p + n) + spacing; p += n;
    }
}
std::string Num(U64 v) { char b[32]; FormatNumber(v, b, sizeof b); return b; }
std::string Dur(U64 ms) { char b[32]; FormatDuration(ms, b, sizeof b); return b; }
std::string Pct(U64 part, U64 total) {
    char b[16];
    if (!total) return "—";
    const double p = 100.0 * double(part) / double(total);
    std::snprintf(b, sizeof b, p >= 10 || p == 0 ? "%.0f%%" : "%.1f%%", p);
    return b;
}
const char* NameOf(const Row& r) { return r.name[0] ? r.name : r.local ? T("我") : T("队友"); }
// 队员颜色序号：自己 0，其他人按 ID 排序
int ColorIndex(const std::vector<Row>& rows, const Row& r) {
    if (r.local) return 0;
    int rank = 0; for (const auto& o : rows) if (!o.local && o.id < r.id) ++rank;
    return 1 + rank % 4;
}
void HeroIcon(int hero, float x, float y, float size, float a) {
    Rect(x, y, x + size, y + size, Tint(4, 6, 12, 0.92f * a));
    if (hero >= 0 && hero < 10 && g.atlas) Img(Spr(int(Spr::Hero0) + hero), x, y, size, size, White(a));
    else Img(Spr::Diamond, x + size * 0.5f - size * 0.22f, y + size * 0.5f - size * 0.22f, size * 0.44f, size * 0.44f, White(0.5f * a));
    Img(Spr::CellFrame, x, y, size, size, White(0.85f * a));
}
// 染色血条（游戏的白色血条贴图）
void Bar(float x, float y, float w, float h, float frac, ImU32 col, float a) {
    Img(Spr::GaugeBg, x, y, w, h, White(0.55f * a));
    frac = std::clamp(frac, 0.0f, 1.0f);
    if (frac > 0.001f) {
        const SprInfo& t = Info(Spr::Gauge);
        ImgSub(Spr::Gauge, x, y, x + w * frac, y + h, 0, 0, t.srcW * frac, t.srcH, Alpha(col, a));
    }
}
// 异常色块：实心菱形 + 游戏菱形框
void Gem(float x, float y, float size, ImU32 col, float a) {
    const float c = size * 0.5f, r = size * 0.34f;
    g.dl->AddQuadFilled(V(x + c, y + c - r), V(x + c + r, y + c), V(x + c, y + c + r), V(x + c - r, y + c), Alpha(col, 0.95f * a));
    Img(Spr::Diamond, x, y, size, size, White(0.7f * a));
}
// 属性构成条：物理/魔力/火/雷/圣/未分类
void ElementBar(const Counters& c, float x, float y, float w, float h, float a) {
    const U64 total = c[Damage];
    Rect(x, y, x + w, y + h, Tint(10, 12, 20, 0.8f * a));
    if (!total) return;
    U64 parts[6] = {c[Phys], c[Magic], c[Fire], c[Light], c[Holy], 0};
    U64 known = 0; for (int i = 0; i < 5; ++i) known += parts[i];
    parts[5] = total > known ? total - known : 0;
    float xx = x;
    for (int i = 0; i < 6; ++i) {
        if (!parts[i]) continue;
        const float pw = w * float(double(parts[i]) / double(total));
        Rect(xx, y, std::min(x + w, xx + pw), y + h, Alpha(kElement[i], 0.92f * a));
        xx += pw;
    }
}
}

// 缩圈速度的写法：×60、×1、×1/60
namespace {
void SpeedText(int v, char* out, std::size_t size) {
    if (v < 0) std::snprintf(out, size, "\xC3\x97" "1/%d", -v);
    else std::snprintf(out, size, "\xC3\x97%d", v ? v : 1);
}
}
// ================================================================ 按键入口
void Hud::ToggleSettings() {
    // 自动弹出的结算开着时，F7 先把它转成可翻看（原来是 F9），Esc 关掉后再按 F7 才是设置
    if (!settingsOpen_ && settleShown_ && !browse_) { browse_ = true; return; }
    settingsOpen_ = !settingsOpen_;
    capture_ = -1; keyNote_ = -1; sourcesOpen_ = false;
    if (settingsOpen_) {
        browse_ = false; settleShown_ = false; settingsAt_ = time_; rowY_ = -1; panelH_ = -1; tabX_ = -1; tabAt_ = time_ - 1.0f;
        if (pause_.paused) { tab_ = kGameTab; rowOf_[kGameTab] = 0; }   // 暂停中按 F7：直接停在「继续」那一行
        else if (shrink_.paused) { tab_ = kGameTab; rowOf_[kGameTab] = 1; }   // 缩圈停着：停在暂停缩圈那一行
    }
}
bool Hud::NeedsDraw(const HudState& state) const {
    if (settingsOpen_ || settleShown_ || browse_ || state.pause.paused || state.shrink.paused || shrink_.applied || state.shrink.applied) return true;
    if (shrinkResumeNote_ && time_ - shrinkAt_ < kShrinkNoteSeconds) return true;
    if (dial_.Busy() || state.speed.value || state.speed.value != speed_.value || (speedNote_ && time_ - speedAt_ < kShrinkNoteSeconds)) return true;
    if (time_ - toastAt_ < toastSeconds_ && toast_[0]) return true;
    if (!state.popups.empty()) return true;
    if (settings.netStatus) {
        if (!state.netTags.empty()) return true;
        for (const auto& r : netRows_) if (r.t > 0) return true;
    }
    if (!state.status.installed) return false;
    if (settings.poiseBars) {
        for (const auto& bar : state.poiseBars) if (bar.valid) return true;
        for (const auto& r : rails_) if (r.shown >= 0 && time_ - r.seenAt < 0.25f) return true;
    }
    if (settings.live == 2) return false;
    if (state.live) return true;
    if (settings.live == 1) return true;
    return time_ - liveEndedAt_ < 5.0f;
}

// ================================================================ 每帧
void Hud::Frame(ImDrawList* draw, ImVec2 display, const UiInput& in, const HudState& state, const UiAssets& assets) {
    time_ += std::clamp(in.dt, 0.0f, 0.1f);
    frameDt_ = std::clamp(in.dt, 0.0f, 0.1f);
    display_ = display;
    const float s = std::min(display.x / 1920.0f, display.y / 1080.0f);
    if (s <= 0) return;
    ImFont* fallback = ImGui::GetFont();
    g.dl = draw; g.atlas = assets.atlas;
    g.body = assets.body ? assets.body : fallback; g.bold = assets.bold ? assets.bold : g.body; g.number = assets.number ? assets.number : g.bold;
    if (state.pause.paused && !pause_.paused) pauseAt_ = time_;
    pause_ = state.pause;
    if (state.shrink.applied != shrink_.applied) {
        shrinkAt_ = time_;
        shrinkResumeNote_ = !state.shrink.applied && state.shrink.reason != 2;   // 2 = 本机回圆桌，不用提示
    }
    shrink_ = state.shrink;
    if (state.speed.value != speed_.value) {
        speedAt_ = time_;
        speedNote_ = !state.speed.value && state.speed.reason != 2;
    }
    speed_ = state.speed;
    if (speed_.available != 1) dial_.Cancel();
    else { if (!settingsOpen_) dial_.Finish(time_); dial_.Tick(speed_.value, time_); }
    if (settingsOpen_) HandleSettings(in);
    else if (browse_) HandleBrowse(in, state);
    DrawNetTags(state);
    g.s = s; g.ox = 0; g.oy = 0;
    DrawPoise(state);
    g.s = s; g.ox = 0; g.oy = 0;
    DrawPopups(state);
    if (!state.yield) DrawLive(state);
    DrawSettlement(state);
    if (settingsOpen_) DrawSettings(state, in);
    g.s = s; g.ox = (display.x - 1920.0f * s) * 0.5f; g.oy = 0;
    if (pause_.paused && !settingsOpen_) { if (!pause_.quiet) DrawPauseBanner(); }
    else if (!settingsOpen_) DrawShrinkBanner();
    DrawToast();
}
// 缩圈速度：不是原速时上方一直挂一条小提示 ；回到原速再提示 3 秒
void Hud::DrawSpeedNote() {
    const float t = time_ - speedAt_;
    if (!speed_.value && (!speedNote_ || t >= kShrinkNoteSeconds)) return;
    const float a = speed_.value ? 1.0f : 1.0f - Smooth((t - (kShrinkNoteSeconds - 0.5f)) / 0.5f);
    char line[192], text[16]; SpeedText(speed_.value, text, sizeof text);
    if (!speed_.value) std::snprintf(line, sizeof line, "%s", T("缩圈速度已恢复"));
    else if (speed_.mine) std::snprintf(line, sizeof line, T("缩圈速度 %s · %s调整的"), text, T("你"));
    else std::snprintf(line, sizeof line, T("缩圈速度 %s · %s 调整的"), text, speed_.by[0] ? speed_.by : T("队友"));
    const float cx = 960, tw = TextW(g.body, 18, line), w = tw + 56, h = 34, cy = 120;
    Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.72f * a));
    Rect(cx - w * 0.5f, cy + h * 0.5f - 2, cx + w * 0.5f, cy + h * 0.5f, Alpha(C_GOLD, 0.55f * a));
    TextMid(g.body, 18, cx, cy, Alpha(C_TEXT, 0.92f * a), line, 0.5f);
}
// 暂停缩圈：刚停时和全队暂停一样的横幅（谁停的、F7 继续），4 秒后收成上方一条小提示一直挂着（游戏还在跑，不挡视线）；
// 有人继续时再提示 3 秒「缩圈已恢复」。全队暂停的横幅在时让它（同一个位置）
void Hud::DrawShrinkBanner() {
    if (shrink_.paused != shrink_.applied) return;
    const float t = time_ - shrinkAt_;
    char who[96];
    if (shrink_.mine) std::snprintf(who, sizeof who, "%s", T("你"));
    else std::snprintf(who, sizeof who, "%s", shrink_.by[0] ? shrink_.by : T("队友"));
    const float cx = 960;
    if (!shrink_.paused) {
        if (!shrinkResumeNote_ || t >= kShrinkNoteSeconds) { DrawSpeedNote(); return; }
        const float a = Ease(t / 0.25f) * (1.0f - Smooth((t - (kShrinkNoteSeconds - 0.5f)) / 0.5f)), drop = (1.0f - Ease(t / 0.3f)) * 12.0f;
        char sub[160];
        if (shrink_.reason == 1) std::snprintf(sub, sizeof sub, "%s", T("暂停缩圈的人离开了，缩圈接着走"));
        else std::snprintf(sub, sizeof sub, shrink_.mine ? T("%s恢复了缩圈") : T("%s 恢复了缩圈"), who);
        const float w = std::min(1400.0f, std::max(480.0f, TextW(g.body, 20, sub) + 260.0f)), h = 100, cy = 158 - drop;
        if (g.atlas) { Img(Spr::Banner, cx - w * 0.5f, cy - h * 0.5f, w * 0.5f, h, White(a)); Img(Spr::Banner, cx, cy - h * 0.5f, w * 0.5f, h, White(a), true); }
        else Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.85f * a));
        TextMid(g.bold, 32, cx, cy - 15, Alpha(C_TEXT, a), T("缩圈已恢复"), 0.5f);
        TextMid(g.body, 20, cx, cy + 23, Alpha(C_DIM, a), sub, 0.5f);
        return;
    }
    // 大横幅：淡入 0.25 秒，停 4 秒，0.35 秒收起；小提示跟着淡入
    const float big = t < kShrinkBannerSeconds ? Ease(t / 0.25f) : 1.0f - Ease((t - kShrinkBannerSeconds) / 0.35f);
    const float small = t < kShrinkBannerSeconds ? 0.0f : Ease((t - kShrinkBannerSeconds - 0.15f) / 0.3f);
    if (big > 0.003f) {
        const float drop = (1.0f - Ease(t / 0.3f)) * 12.0f;
        char sub[192]; std::snprintf(sub, sizeof sub, shrink_.mine ? T("%s暂停了缩圈 · 游戏照常进行 · 按 F7 继续") : T("%s 暂停了缩圈 · 游戏照常进行 · 按 F7 继续"), who);
        const float w = std::min(1400.0f, std::max(480.0f, TextW(g.body, 20, sub) + 260.0f)), h = 100, cy = 158 - drop;
        if (g.atlas) { Img(Spr::Banner, cx - w * 0.5f, cy - h * 0.5f, w * 0.5f, h, White(big)); Img(Spr::Banner, cx, cy - h * 0.5f, w * 0.5f, h, White(big), true); }
        else Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.85f * big));
        TextMid(g.bold, 32, cx, cy - 15, Alpha(C_TEXT, big), T("缩圈已暂停"), 0.5f);
        TextMid(g.body, 20, cx, cy + 23, Alpha(C_DIM, big), sub, 0.5f);
    }
    if (small > 0.003f) {
        const int secs = std::max(0, int(shrink_.heldSeconds));
        char line[192]; std::snprintf(line, sizeof line, shrink_.mine ? T("缩圈已暂停 %d:%02d · %s暂停的 · F7 继续") : T("缩圈已暂停 %d:%02d · %s 暂停的 · F7 继续"), secs / 60, secs % 60, who);
        const float tw = TextW(g.body, 18, line), w = tw + 56, h = 34, cy = 120 + (1.0f - small) * 6.0f;
        Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.72f * small));
        Rect(cx - w * 0.5f, cy + h * 0.5f - 2, cx + w * 0.5f, cy + h * 0.5f, Alpha(C_GOLD, 0.55f * small));
        TextMid(g.body, 18, cx, cy, Alpha(C_TEXT, 0.92f * small), line, 0.5f);
    }
}
// 全队暂停横幅：屏幕上方（提示条下面）；设置开着时让开（设置第一页就写着）
void Hud::DrawPauseBanner() {
    const float t = time_ - pauseAt_, a = Ease(t / 0.25f), drop = (1.0f - Ease(t / 0.3f)) * 12.0f;
    char sub[160];
    if (pause_.mine) std::snprintf(sub, sizeof sub, "%s", T("你暂停了游戏 · 按 F7 继续"));
    else if (pause_.by[0]) std::snprintf(sub, sizeof sub, T("%s 暂停了游戏 · 按 F7 继续"), pause_.by);
    else std::snprintf(sub, sizeof sub, "%s", T("队友暂停了游戏 · 按 F7 继续"));
    const float w = std::min(1400.0f, std::max(480.0f, TextW(g.body, 20, sub) + 260.0f)), h = 100;
    const float cx = 960, cy = 158 - drop;
    if (g.atlas) { Img(Spr::Banner, cx - w * 0.5f, cy - h * 0.5f, w * 0.5f, h, White(a)); Img(Spr::Banner, cx, cy - h * 0.5f, w * 0.5f, h, White(a), true); }
    else Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.85f * a));
    TextMid(g.bold, 32, cx, cy - 15, Alpha(C_TEXT, a), T("游戏已暂停"), 0.5f);
    TextMid(g.body, 20, cx, cy + 23, Alpha(C_DIM, a), sub, 0.5f);
}

// ================================================================ 锁定目标韧性（贴在游戏血条下面）
// 原生血条下沿往下 2 像素一条细条：Boss 5 像素、普通敌人 4 像素（1080p）。掉韧性时先留一截淡色残影，0.45 秒后再缩；
// 破韧时整条亮一下。Boss 血条右端下面空着（异常图标从左排），右对齐写剩余韧性。
void Hud::DrawPoise(const HudState& state) {
    const float dt = std::clamp(time_ - poiseLast_, 0.0f, 0.1f);
    poiseLast_ = time_;
    for (std::size_t i = 0; i < rails_.size(); ++i) {
        const auto& bar = state.poiseBars[i];
        auto& r = rails_[i];
        const bool live = settings.poiseBars && state.status.installed && bar.valid && bar.anchor.valid &&
            std::isfinite(bar.remaining) && std::isfinite(bar.maximum) && bar.maximum > 0 && bar.remaining >= 0 && bar.remaining <= bar.maximum;
        if (live) {
            const float frac = std::clamp(bar.remaining / bar.maximum, 0.0f, 1.0f);
            const bool open = std::isfinite(bar.breakLeft) && std::isfinite(bar.breakTotal) && bar.breakLeft > 0 && bar.breakTotal > 0;
            const float span = open ? std::clamp(bar.breakLeft / bar.breakTotal, 0.0f, 1.0f) : 0.0f;
            if (bar.key != r.key || r.shown < 0 || time_ - r.seenAt > 0.5f) {
                r.key = bar.key; r.shown = r.trail = frac; r.hitAt = r.breakAt = -100; r.fadeIn = time_; r.violet = open ? 1.0f : 0.0f; r.span = span;
            } else if (frac < r.shown - 0.0005f) {
                r.hitAt = time_;
                if (frac <= 0.0f) r.breakAt = time_;
                r.shown = frac;
            } else if (frac > r.shown + 0.0005f) {
                // 一次读数里从不满直接回满，是破韧后重置（自然恢复是慢慢涨的）
                if (frac >= 0.999f && frac - r.shown > 0.3f && time_ - r.breakAt > 1.0f) r.breakAt = time_;
                r.shown = frac; r.trail = std::min(r.trail, frac);
            }
            if (time_ - r.hitAt > 0.45f) r.trail = Approach(r.trail, r.shown, 7.0f, dt);
            r.trail = std::max(r.trail, r.shown);
            if (open) {                                              // 读数每秒 20 次，画面上慢慢靠拢；刚破韧、复破时往右张开
                if (r.violet <= 0) r.span = 0;
                r.span = Approach(r.span, span, 12.0f, dt);
            }
            r.violet = std::clamp(r.violet + (open ? dt : -dt) / 0.2f, 0.0f, 1.0f);
            r.at = bar.anchor; r.seenAt = time_;
        }
        const float since = time_ - r.seenAt;
        if (r.shown < 0 || since >= 0.25f) continue;
        const float a = live ? Smooth((time_ - r.fadeIn) / 0.15f) : 1.0f - since / 0.25f;
        if (a <= 0.003f) continue;
        const PoiseAnchor& at = r.at;
        g.s = at.scale; g.ox = at.x; g.oy = at.y;
        const float W = at.w / at.scale, y = 2, h = at.boss ? 5.0f : 4.0f;
        const ImU32 fill = IM_COL32(255, 226, 150, 255), trail = IM_COL32(255, 250, 236, 255);
        if (r.violet > 0) DrawMist({at.boss, W, y + h, r.span, r.violet * a, time_});   // 先画，韧性条压在上面
        Rect(-1, y - 1, W + 1, y + h + 1, Tint(4, 4, 6, 0.72f * a));
        Img(Spr::GaugeBg, 0, y, W, h, White(0.45f * a));
        const SprInfo& t = Info(Spr::Gauge);
        if (r.trail > r.shown + 0.001f)
            ImgSub(Spr::Gauge, W * r.shown, y, W * r.trail, y + h, t.srcW * r.shown, 0, t.srcW * r.trail, t.srcH, Alpha(trail, 0.55f * a));
        if (r.shown > 0.001f) ImgSub(Spr::Gauge, 0, y, W * r.shown, y + h, 0, 0, t.srcW * r.shown, t.srcH, Alpha(fill, a));
        const float br = time_ - r.breakAt;
        if (br >= 0 && br < 0.6f) {                                 // 破韧：整条闪白，往外晕开一点
            const float k = 1.0f - Ease(br / 0.6f), grow = 3.0f * Ease(br / 0.6f);
            Rect(-grow, y - grow, W + grow, y + h + grow, Tint(255, 244, 214, 0.55f * k * a));
            Rect(0, y, W, y + h, Tint(255, 250, 236, 0.85f * k * a));
        }
        if (settings.poiseNumbers) {
            // 小数字：剩余 / 最大，右对齐贴在细条下面（左边是游戏的异常图标）。剩余跟着条走，掉韧性时亮一下
            if (live) { r.value = bar.remaining; r.maximum = bar.maximum; }
            char left[16]{}, right[16]{};
            std::snprintf(left, sizeof left, "%.0f", std::floor(double(r.value)));
            std::snprintf(right, sizeof right, " / %.0f", std::floor(double(r.maximum)));
            const float px = (at.boss ? 16.0f : 13.0f) * at.scale, lw = g.number->CalcTextSizeA(px, FLT_MAX, 0, left).x, rw = g.number->CalcTextSizeA(px, FLT_MAX, 0, right).x;
            const ImVec2 p = V(W, y + h + (at.boss ? 2.0f : 1.5f));
            const float hit = std::clamp(1.0f - (time_ - r.hitAt) / 0.35f, 0.0f, 1.0f);
            auto shadowed = [&](float x, const char* t, ImU32 col) {
                for (const float d : {-1.0f, 1.0f}) { g.dl->AddText(g.number, px, ImVec2(x + d, p.y), Tint(0, 0, 0, 0.75f * a), t); g.dl->AddText(g.number, px, ImVec2(x, p.y + d), Tint(0, 0, 0, 0.75f * a), t); }
                g.dl->AddText(g.number, px, ImVec2(x, p.y), col, t);
            };
            shadowed(p.x - rw - lw, left, Alpha(Mix(fill, IM_COL32(255, 255, 255, 255), hit), a));
            shadowed(p.x - rw, right, Alpha(C_DIM, 0.95f * a));
        }
    }
}

// ================================================================ 实时面板
void Hud::DrawLive(const HudState& state) {
    const bool demo = settingsOpen_ && !state.live;          // 设置打开时给个样子看位置和大小
    liveBox_ = Box{};
    if (settleShown_) return;                                 // 结算面板开着时不叠实时面板
    if (!demo && (settings.live == 2 || !state.status.installed)) return;
    FightRecord sample;
    const FightRecord* rec = state.live;
    float a = 1; bool ended = false, waiting = false;
    if (demo) {
        sample.startMs = 0; sample.endMs = 83000; sample.boss = true;
        const char* names[3] = {T("我"), T("灰烬旅人"), T("夜之骑士")}; const int heroes[3] = {0, 3, 6}; const U64 dmg[3] = {48210, 39876, 21050};
        for (int i = 0; i < 3; ++i) { Row r; r.id = U64(i + 1); r.local = i == 0; r.inParty = true; r.hero = heroes[i]; std::snprintf(r.name, sizeof r.name, "%s", names[i]); r.delta[Damage] = dmg[i]; r.delta[Taken] = 1200 * U64(i + 1); sample.rows.push_back(r); }
        rec = &sample;
    } else if (!rec) {
        const float since = time_ - liveEndedAt_;
        if (since < 5.0f && !lastLive_.rows.empty()) { rec = &lastLive_; ended = true; a = since < 4.2f ? 1.0f : 1.0f - Smooth((since - 4.2f) / 0.8f); }
        else if (settings.live == 1) { waiting = true; sample.rows = state.party; rec = &sample; }
        else return;
    }
    if (a <= 0.003f) return;
    const float k = settings.size == 0 ? 0.85f : settings.size == 2 ? 1.2f : 1.0f;
    const float s = std::min(display_.x / 1920.0f, display_.y / 1080.0f);
    constexpr float W = 380, HeadH = 38, RowH = 46, Pitch = 50;
    U64 total = 0, top = 1;
    for (const auto& r : rec->rows) { total += r.delta[Damage]; top = std::max<U64>(top, r.delta[Damage]); }
    const bool unattr = rec->unattributed > 0 && !waiting;
    const int rows = int(rec->rows.size()) + (unattr ? 1 : 0);
    const bool syncNote = state.status.party > 1 && state.status.synced < state.status.party - 1;
    const float H = HeadH + 8 + float(std::max(rows, 1)) * Pitch + (syncNote ? 30.0f : 0.0f);
    const float margin = 28 * s;
    g.s = s * k;
    if (settings.position == 3 && settings.panelX >= 0) {          // 自定义：拖到哪就在哪，换分辨率也不出屏幕
        g.ox = std::clamp(settings.panelX * display_.x, 0.0f, std::max(0.0f, display_.x - W * g.s));
        g.oy = std::clamp(settings.panelY * display_.y, 0.0f, std::max(0.0f, display_.y - H * g.s));
    } else {
        g.ox = settings.position == 2 ? margin : display_.x - margin - W * g.s;
        g.oy = settings.position == 1 || settings.position == 2 ? display_.y * 0.5f - H * g.s * 0.5f : 96 * s;
    }
    liveBox_ = Box{g.ox, g.oy, W * g.s, H * g.s};
    // 底：淡淡的暗底 + 标题条
    HGrad(-10, -6, W + 10, H + 6, Tint(3, 5, 12, 0.0f), Tint(3, 5, 12, 0.0f));
    Rect(0, 0, W, H, Tint(3, 5, 12, 0.46f * a));
    Img(Spr::Strip, 0, 0, W, HeadH, White(0.9f * a));
    Img(Spr::Line, -6, HeadH - 2, W + 12, 4, White(0.8f * a));
    TextMid(g.bold, 19, 14, HeadH * 0.5f, Alpha(C_TEXT, a), demo ? T("伤害统计 · 示例") : T("伤害统计"));
    std::string right;
    ImU32 rightCol = C_TEXT;
    if (waiting) { right = T("等待战斗"); rightCol = C_DIM; }
    else if (ended) { right = T("已结束 ") + Dur(rec->DurationMs()); rightCol = C_DIM; }
    else { right = Dur(rec->DurationMs()); if (state.liveIdle && !demo) rightCol = C_DIM; }
    const float rw = TextW(g.bold, 19, right.c_str());
    TextMid(g.bold, 19, W - 14, HeadH * 0.5f, Alpha(rightCol, a), right.c_str(), 1);
    if (rec->boss && !waiting) {
        const float bx = W - 14 - rw - 12;
        TextMid(g.body, 17, bx, HeadH * 0.5f, Alpha(C_GOLD, a), "Boss", 1);
    }
    // 行
    float y = HeadH + 8;
    const U64 durMs = std::max<U64>(rec->DurationMs(), 1000);
    if (rows == 0) { TextMid(g.body, 18, W * 0.5f, y + RowH * 0.5f, Alpha(C_DIM, a), T("还没有队员数据"), 0.5f); }
    for (const auto& r : rec->rows) {
        const ImU32 col = kMember[ColorIndex(rec->rows, r)];
        Img3H(Spr::RowPlate, 0, y, W, RowH, White(0.55f * a), 0, 0, 440, 70, 60, 60);
        if (r.local) HGrad(0, y, W * 0.6f, y + RowH, Tint(204, 182, 128, 0.10f * a), Tint(204, 182, 128, 0.0f));
        HeroIcon(r.hero, 6, y + 5, 36, r.inParty ? a : 0.55f * a);
        const float nx = 52, rx = W - 12;
        // 第一行：名字 …… 伤害 占比
        const std::string pct = waiting || (!r.synced) ? "" : Pct(r.delta[Damage], total);
        const bool unsynced = !r.synced && !waiting;
        const std::string dmg = waiting ? "—" : unsynced ? T("未连上") : Num(r.delta[Damage]);
        const float pw = pct.empty() ? 0 : TextW(g.body, 17, pct.c_str()) + 10;
        const float dw = TextW(g.bold, 20, dmg.c_str());
        Text(g.bold, 20, rx - pw, y + 1, Alpha(unsynced ? C_DIM : C_TEXT, a), dmg.c_str(), 1);
        if (!pct.empty()) Text(g.body, 17, rx, y + 4, Alpha(C_DIM, a), pct.c_str(), 1);
        const std::string name = Fit(g.body, 18, NameOf(r), rx - pw - dw - 14 - nx);
        Text(g.body, 18, nx, y + 3, Alpha(r.inParty ? (r.local ? C_GOLD : C_TEXT) : C_DIM, a), name.c_str());
        // 第二行：伤害条 …… 秒伤 / 承伤
        std::string extra;
        auto add = [&](const char* label, const std::string& v) { if (!extra.empty()) extra += "  "; extra += label; extra += v; };
        if (!waiting && !unsynced) {
            if (settings.showDps) add("", Num(PerSecond(r.delta[Damage], durMs)) + T("/秒"));
            if (settings.showTaken) add(T("承伤 "), Num(r.delta[Taken]));
        }
        const float ew = extra.empty() ? 0 : TextW(g.body, 17, extra.c_str()) + 12;
        if (!extra.empty()) Text(g.body, 17, rx, y + 23, Alpha(C_DIM, a), extra.c_str(), 1);
        Bar(nx, y + 31, std::max(40.0f, rx - ew - nx), 7, float(double(r.delta[Damage]) / double(top)), col, a);
        y += Pitch;
    }
    if (unattr) {
        Img3H(Spr::RowPlate, 0, y, W, RowH, White(0.35f * a), 0, 0, 440, 70, 60, 60);
        Img(Spr::Diamond, 6 + 18 - 9, y + RowH * 0.5f - 9, 18, 18, White(0.55f * a));
        TextMid(g.body, 18, 52, y + RowH * 0.5f, Alpha(C_DIM, a), T("未归属"));
        TextMid(g.bold, 19, W - 12, y + RowH * 0.5f, Alpha(C_DIM, a), Num(rec->unattributed).c_str(), 1);
        y += Pitch;
    }
    if (syncNote) {
        char note[96];
        const int missing = state.status.party - 1 - state.status.synced;
        std::snprintf(note, sizeof note, missing == 1 ? T("有 1 位队友没连上统计") : T("有 %d 位队友没连上统计"), missing);
        const float pulse = 0.6f + 0.4f * std::sin(time_ * 2.4f);
        TextMid(g.body, 17, 12, y + 10, Alpha(C_BLUE, a * pulse), note);
        y += 30;
    }
    if (settingsOpen_) {                                     // 设置开着：面板可以拖
        const float glow = dragging_ ? 1.0f : 0.55f + 0.25f * std::sin(time_ * 3.0f);
        Img3H(Spr::RowFrame, -4, -4, W + 8, H + 8, White(glow * a), 19, 19, 885, 121, 70, 70);
        TextMid(g.body, 17, W * 0.5f, H + 22, Alpha(dragging_ ? C_TEXT : C_DIM, a), dragging_ ? T("松手就记住这个位置") : T("按住面板拖动，可以放到任意位置"), 0.5f);
    }
}

// ================================================================ 结算面板（按局）
namespace {
// 可翻看的局：打完的（旧→新）+ 进行中的这局
std::vector<const RunRecord*> RunList(const HudState& st) {
    std::vector<const RunRecord*> v;
    if (st.runs) for (const auto& r : *st.runs) v.push_back(&r);
    if (st.current && !st.current->fights.empty()) v.push_back(st.current);
    return v;
}
// 第 k 页（k ≥ 1）对应的 Boss 战在 fights 里的位置
int BossFight(const RunRecord& r, int page) {
    int n = 0;
    for (int i = 0; i < int(r.fights.size()); ++i) if (r.fights[size_t(i)].boss && ++n == page) return i;
    return -1;
}
std::string BossLabel(const RunRecord& r, int page) {
    const int i = BossFight(r, page);
    if (i >= 0 && r.fights[size_t(i)].bossName[0]) {
        std::string name = r.fights[size_t(i)].bossName;
        if (nri::English()) for (size_t at = name.find("、"); at != std::string::npos; at = name.find("、", at)) name.replace(at, 3, " & ");   // i18n-ignore: join mark
        return name;
    }
    char b[64]; std::snprintf(b, sizeof b, T("第 %d 场 Boss 战"), page); return b;
}
const char* OutcomeText(RunOutcome o) {
    switch (o) { case RunOutcome::Victory: return T("胜利"); case RunOutcome::Defeat: return T("失败"); case RunOutcome::Left: return T("中途离开"); default: return ""; }
}
// 一行里的异常：按触发次数、积累排，最多 3 个
void AilmentCell(const Counters& c, float right, float cy, float a) {
    int order[kAilments]; int n = 0;
    for (int i = 0; i < kAilments; ++i) if (c[BuildBleed + i] || c[ProcBleed + i]) order[n++] = i;
    if (!n) { TextMid(g.body, 19, right, cy, Alpha(C_DIM, 0.7f * a), "—", 1); return; }
    std::sort(order, order + n, [&](int x, int y) {
        if (c[ProcBleed + x] != c[ProcBleed + y]) return c[ProcBleed + x] > c[ProcBleed + y];
        return c[BuildBleed + x] > c[BuildBleed + y];
    });
    float x = right;
    for (int k = std::min(n, 3) - 1; k >= 0; --k) {
        const int i = order[k];
        const std::string v = Num(c[ProcBleed + i]);
        x -= TextW(g.body, 19, v.c_str()); TextMid(g.body, 19, x, cy, Alpha(Mix(C_DIM, C_TEXT, 0.55f), a), v.c_str());
        x -= 24; Gem(x, cy - 10, 20, kAilment[i], a);
        x -= 14;
    }
}
}
void Hud::ShowRun(std::uint32_t serial, int page, bool browse, bool resultAuto) {
    resultAuto_ = resultAuto;
    if (!settleShown_ || runSerial_ != serial) settleAt_ = time_;
    settleShown_ = true; browse_ = browse; runSerial_ = serial; page_ = page; pageAt_ = time_ - 1.0f;
}
void Hud::SetSettleOwner(bool owned) noexcept {
    settleOwned_ = owned;
    if (owned && resultAuto_ && !browse_) settleShown_ = false;
}
int Hud::Table(int op, std::uint32_t serial) noexcept {
    if (op == 0) return settleShown_ ? 1 : 0;
    if (op == 3) op = settleShown_ ? 2 : 1;
    if (op == 2) { settleShown_ = browse_ = false; return 0; }
    if (op != 1 || !serial) return -1;
    if (!browse_ || runSerial_ != serial) {
        settingsOpen_ = false; capture_ = -1;
        ShowRun(serial, 0, true);
    }
    return 1;
}
void Hud::ToggleHistory(const HudState& state) {
    if (browse_) { browse_ = false; settleShown_ = false; return; }
    const auto list = RunList(state);
    if (list.empty()) { Toast(T("这次启动还没有战斗记录")); return; }
    settingsOpen_ = false;
    if (settleShown_) { browse_ = true; return; }          // 自动弹出的结算：直接转成可翻看
    ShowRun(list.back()->serial, 0, true);
}
void Hud::Toast(const char* text) { Toast(text,2.4f); }
void Hud::Toast(const char* text, float seconds) {
    std::snprintf(toast_, sizeof toast_, "%s", text); toastAt_ = time_; toastSeconds_ = std::max(0.55f,seconds);
}
void Hud::FightFinished(const FightRecord& record, const RunRecord* run, bool manualOnly) {
    lastLive_ = record; liveEndedAt_ = time_;
    if ((settleOwned_ && record.resultFight) || manualOnly || settings.settle != 1 || !record.boss || !run || run->fights.empty()) return;
    if (browse_ || settingsOpen_) return;          // 正在看别的，不打断
    ShowRun(run->serial, run->BossCount(), false, record.resultFight);
}
void Hud::RunFinished(const RunRecord& run) {
    if (settleOwned_ || settings.settle == 2 || browse_ || settingsOpen_ || run.fights.empty()) return;
    ShowRun(run.serial, 0, false, true);
}
void Hud::CloseAll() { settingsOpen_ = false; browse_ = false; settleShown_ = false; capture_ = -1; }

void Hud::HandleBrowse(const UiInput& in, const HudState& state) {
    const auto list = RunList(state);
    if (list.empty()) { browse_ = false; settleShown_ = false; return; }
    int index = int(list.size()) - 1;
    for (int i = 0; i < int(list.size()); ++i) if (list[size_t(i)]->serial == runSerial_) index = i;
    const int pages = 1 + list[size_t(index)]->BossCount();
    int next = index, page = std::clamp(page_, 0, pages - 1);
    if (in.left) next = std::max(0, index - 1);
    if (in.right) next = std::min(int(list.size()) - 1, index + 1);
    if (in.prevPage || in.wheel > 0) page = std::max(0, page - 1);
    if (in.nextPage || in.wheel < 0) page = std::min(pages - 1, page + 1);
    if (in.mousePressed && in.mouseValid) {
        const ImVec2 m(in.mouse.x, in.mouse.y);
        if (arrowBoxes_.size() == 2 && arrowBoxes_[0].Contains(m)) next = std::max(0, index - 1);
        if (arrowBoxes_.size() == 2 && arrowBoxes_[1].Contains(m)) next = std::min(int(list.size()) - 1, index + 1);
        for (const auto& b : tabBoxes_) if (b.Contains(m)) page = int(b.tag);
    }
    if (next != index) { runSerial_ = list[size_t(next)]->serial; page = 0; settleAt_ = time_ - 1.0f; pageAt_ = time_; pageDir_ = next > index ? 1 : -1; page_ = 0; return; }
    if (page != page_) { pageDir_ = page > page_ ? 1 : -1; page_ = page; pageAt_ = time_; }
    if (in.back || in.confirm) { browse_ = false; settleShown_ = false; }
}
void Hud::DrawSettlement(const HudState& state) {
    if (!settleShown_) return;
    const auto list = RunList(state);
    int index = -1;
    for (int i = 0; i < int(list.size()); ++i) if (list[size_t(i)]->serial == runSerial_) index = i;
    if (index < 0) { if (!browse_ || list.empty()) { settleShown_ = false; return; } index = int(list.size()) - 1; runSerial_ = list.back()->serial; }
    const RunRecord& run = *list[size_t(index)];
    const bool inProgress = !run.finished;
    const int pages = 1 + run.BossCount();
    page_ = std::clamp(page_, 0, pages - 1);
    const FightRecord* rp = nullptr;
    if (page_ == 0) {
        const std::uint64_t key = (std::uint64_t(run.serial) << 32) ^ (std::uint64_t(run.fights.size()) << 1) ^ (inProgress ? (run.endMs * 0x9e3779b97f4a7c15ULL) | 1ULL : 0ULL);
        if (key != summaryKey_) { summary_ = run.Summary(); summaryKey_ = key; }
        rp = &summary_;
    } else rp = &run.fights[size_t(BossFight(run, page_))];
    const FightRecord& r = *rp;
    const float stay = float(Settings::kStaySeconds[std::clamp(settings.settleStay, 0, 3)]);
    const float t = time_ - settleAt_;
    float a = Ease(t / 0.3f);
    if (!browse_ && stay > 0) {
        if (t > stay) a *= 1.0f - Smooth((t - stay) / 0.5f);
        if (t > stay + 0.5f) { settleShown_ = false; return; }
    }
    const float pt = Ease((time_ - pageAt_) / 0.22f);           // 换页：表格淡入并带一点横移
    const float slide = (1.0f - pt) * 18.0f * float(pageDir_);
    const float s = std::min(display_.x / 1920.0f, display_.y / 1080.0f);
    g.s = s; g.ox = (display_.x - 1920.0f * s) * 0.5f; g.oy = 0;
    // 列：伤害 占比 秒伤 承伤 异常 击杀（保留原表格总宽）
    struct Col { const char* label; float w; int kind; };
    const Col cols[] = {{T("伤害"), 150, 0}, {T("占比"), 90, 1}, {T("秒伤"), 126, 2}, {T("承伤"), 126, 3}, {T("异常触发"), 230, 6}, {T("击杀"), 76, 7}};
    float colsW = 0; for (const auto& c : cols) colsW += c.w;
    const float NameW = 300, W = NameW + colsW + 40, X = 960 - W * 0.5f;
    const bool unattr = r.unattributed > 0;
    const float RowH = 62, Pitch = 66;
    const float top = 92 + (1.0f - a) * -16.0f;
    const float tabsY = top + 132;
    const float tableY = tabsY + 60;
    const float H = (tableY - top) + 34 + float(std::max<size_t>(r.rows.size(), 1) + (unattr ? 1 : 0)) * Pitch + 104;
    // 背板
    Rect(X, top, X + W, top + H, Tint(3, 5, 12, 0.86f * a));
    Img9(Spr::Frame9, X - 4, top - 4, W + 8, H + 8, White(0.9f * a), 36, 0.5f);
    Img(Spr::Motif, X + 6, top + 6, 224, 83, White(0.55f * a));
    Img(Spr::Motif, X + W - 230, top + 6, 224, 83, White(0.55f * a), true);
    // 标题横幅
    const float bw = 560, bh = 61, by = top + 22;
    Img(Spr::Banner, 960 - bw * 0.5f, by, bw * 0.5f, bh, White(a));
    Img(Spr::Banner, 960, by, bw * 0.5f, bh, White(a), true);
    TextMid(g.bold, 30, 960, by + bh * 0.5f, Alpha(C_TEXT, a), inProgress ? T("本局战况") : T("本局结算"), 0.5f);
    char sub[200];
    const std::string total = Num(r.TotalDamage() + r.unattributed);
    if (page_ == 0) {
        const char* oc = inProgress ? T("进行中") : OutcomeText(run.outcome);
        char fights[48];   // 只数 Boss 战，小怪不算场数
        if (run.BossCount()) std::snprintf(fights, sizeof fights, T("Boss 战 %d 场"), run.BossCount()); else std::snprintf(fights, sizeof fights, "%s", T("还没打 Boss"));
        const U64 dur = inProgress ? (run.fights.back().endMs > run.startMs ? run.fights.back().endMs - run.startMs : 0) : run.DurationMs();
        std::snprintf(sub, sizeof sub, T("%s%s用时 %s　·　%s　·　全队伤害 %s"), oc, oc[0] ? T("　·　") : "", Dur(dur).c_str(), fights, total.c_str());
    } else {
        std::snprintf(sub, sizeof sub, T("%s　·　用时 %s　·　全队伤害 %s"), BossLabel(run, page_).c_str(), Dur(r.DurationMs()).c_str(), total.c_str());
    }
    const bool won = page_ == 0 && !inProgress && run.outcome == RunOutcome::Victory;
    TextMid(g.body, 19, 960, by + bh + 22, Alpha(won || page_ > 0 ? C_GOLD : Mix(C_DIM, C_TEXT, 0.4f), a), sub, 0.5f);
    // 页签：全局 + 每场 Boss 战（多了只显示选中附近的几个）
    tabBoxes_.clear();
    {
        constexpr int Visible = 5; constexpr float TabW = 176, TabH = 40;
        const int first = std::clamp(page_ - Visible / 2, 0, std::max(0, pages - Visible));
        const int shown = std::min(Visible, pages);
        const float rowW = float(shown) * TabW;
        float x = 960 - rowW * 0.5f;
        const float cy = tabsY + TabH * 0.5f;
        if (browse_ && pages > 1) {
            Glyph(Spr::KeyQ, x - 44, cy, 30, White((page_ > 0 ? 0.9f : 0.3f) * a));
            Glyph(Spr::KeyE, x + rowW + 14, cy, 30, White((page_ + 1 < pages ? 0.9f : 0.3f) * a));
        }
        if (first > 0) Img(Spr::Chevron, x - 70, cy - 9, 12, 18, White(0.5f * a));
        if (first + shown < pages) Img(Spr::Chevron, x + rowW + 58, cy - 9, 12, 18, White(0.5f * a), true);
        for (int p = first; p < first + shown; ++p, x += TabW) {
            const bool sel = p == page_;
            Img3H(Spr::RowPlate, x + 4, tabsY, TabW - 8, TabH, White(0.4f * a), 0, 0, 440, 70, 60, 60);
            if (sel) {
                Img3H(Spr::RowFill, x + 4, tabsY, TabW - 8, TabH, White(0.85f * a), 21, 21, 883, 119, 60, 60);
                Img3H(Spr::RowFrame, x + 2, tabsY - 2, TabW - 4, TabH + 4, White(0.85f * a), 19, 19, 885, 121, 70, 70);
            }
            const std::string label = p == 0 ? std::string(T("全局")) : Fit(g.body, 18, BossLabel(run, p).c_str(), TabW - 30);
            TextMid(sel ? g.bold : g.body, 18, x + TabW * 0.5f, cy, Alpha(sel ? C_TEXT : C_DIM, a), label.c_str(), 0.5f);
            const ImVec2 p0 = V(x + 4, tabsY), p1 = V(x + TabW - 4, tabsY + TabH);
            Box b{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; b.tag = std::uint32_t(p); tabBoxes_.push_back(b);
        }
    }
    Img(Spr::Line, X + 20, tableY - 4, W - 40, 4, White(0.9f * a));
    // 表头
    float cx = X + 20 + NameW;
    TextMid(g.body, 17, X + 92, tableY + 18, Alpha(C_DIM, a), T("队员"));
    for (const auto& c : cols) { cx += c.w; TextMid(g.body, 17, cx, tableY + 18, Alpha(C_DIM, a), c.label, 1); }
    // 行
    U64 dmgTotal = 0, topDmg = 0; for (const auto& row : r.rows) { dmgTotal += row.delta[Damage]; topDmg = std::max(topDmg, row.delta[Damage]); }
    const U64 durMs = std::max<U64>(r.DurationMs(), 1000);
    float y = tableY + 34;
    for (size_t i = 0; i < r.rows.size(); ++i) {
        const Row& row = r.rows[i];
        const float ra = a * pt * Ease((t - 0.12f - float(i) * 0.06f) / 0.3f);
        Img3H(Spr::RowPlate, X + 14, y, W - 28, RowH, White(0.6f * ra), 0, 0, 440, 70, 60, 60);
        if (row.local) { Img3H(Spr::RowFill, X + 14, y, W - 28, RowH, White(0.35f * ra), 21, 21, 883, 119, 60, 60); }
        HeroIcon(row.hero, X + 26, y + 6, 50, row.inParty ? ra : 0.6f * ra);
        const ImU32 col = kMember[ColorIndex(r.rows, row)];
        const float nx = X + 92 + slide;
        std::string name = Fit(g.bold, 22, NameOf(row), NameW - 92 - 30 - (row.inParty ? 0.0f : 60.0f));
        Text(g.bold, 22, nx, y + 6, Alpha(row.local ? C_GOLD : C_TEXT, ra), name.c_str());
        if (row.delta[Damage] == topDmg && topDmg > 0 && r.rows.size() > 1) {
            const float mw = TextW(g.bold, 22, name.c_str());
            Img(Spr::EquipMark, nx + mw + 8, y + 9, 24, 25, White(ra));
        }
        if (!row.inParty) TextMid(g.body, 17, X + 20 + NameW - 8 + slide, y + 18, Alpha(C_DIM, ra), T("已离队"), 1);
        ElementBar(row.delta, nx, y + 42, NameW - 92 - 14, 7, ra);
        HGrad(nx, y + 51, nx + (NameW - 106) * float(double(row.delta[Damage]) / double(std::max<U64>(topDmg, 1))), y + 53, Alpha(col, 0.9f * ra), Alpha(col, 0.2f * ra));
        cx = X + 20 + NameW + slide;
        for (const auto& c : cols) {
            cx += c.w;
            if (c.kind == 6) { AilmentCell(row.delta, cx, y + RowH * 0.5f, ra); continue; }
            std::string v;
            switch (c.kind) {
            case 0: v = Num(row.delta[Damage]); break;
            case 1: v = Pct(row.delta[Damage], dmgTotal); break;
            case 2: v = Num(PerSecond(row.delta[Damage], durMs)); break;
            case 3: v = Num(row.delta[Taken]); break;
            default: v = Num(row.delta[Kills]); break;
            }
            TextMid(c.kind == 0 ? g.bold : g.body, c.kind == 0 ? 22.0f : 19.0f, cx, y + RowH * 0.5f, Alpha(c.kind == 0 ? C_TEXT : Mix(C_DIM, C_TEXT, 0.55f), ra), v.c_str(), 1);
        }
        y += Pitch;
    }
    if (r.rows.empty()) { TextMid(g.body, 19, 960, y + RowH * 0.5f, Alpha(C_DIM, a), T("这一页没有数据"), 0.5f); y += Pitch; }
    if (unattr) {
        const float ua = a * pt;
        Img3H(Spr::RowPlate, X + 14, y, W - 28, RowH, White(0.35f * ua), 0, 0, 440, 70, 60, 60);
        Img(Spr::Diamond, X + 26 + 25 - 12, y + RowH * 0.5f - 12, 24, 24, White(0.5f * ua));
        TextMid(g.body, 20, X + 92 + slide, y + RowH * 0.5f - 9, Alpha(C_DIM, ua), T("未归属"));
        TextMid(g.body, 17, X + 92 + slide, y + RowH * 0.5f + 14, Alpha(Alpha(C_DIM, 0.8f), ua), T("说不清是谁打的（环境、混在一起的持续伤害等）"));
        TextMid(g.bold, 22, X + 20 + NameW + cols[0].w + slide, y + RowH * 0.5f, Alpha(C_DIM, ua), Num(r.unattributed).c_str(), 1);
        y += Pitch;
    }
    // 图例：属性、异常
    float lx = X + 30; const float ly = y + 22;
    for (int i = 0; i < 6; ++i) {
        Rect(lx, ly - 6, lx + 12, ly + 6, Alpha(kElement[i], a));
        lx += 18; TextMid(g.body, 17, lx, ly, Alpha(C_DIM, a), T(kElementName[i])); lx += TextW(g.body, 17, T(kElementName[i])) + 18;
    }
    lx += 22;
    for (int i = 0; i < kAilments; ++i) {
        Gem(lx, ly - 9, 18, kAilment[i], a);
        lx += 20; TextMid(g.body, 17, lx, ly, Alpha(C_DIM, a), T(kAilmentName[i])); lx += TextW(g.body, 17, T(kAilmentName[i])) + 16;
    }
    // 底部：左边翻局，右边按键提示 / 自动关闭的进度线
    const float gy = top + H - 34;
    arrowBoxes_.clear();
    {
        char page[64]; std::snprintf(page, sizeof page, T("第 %d / %d 局"), index + 1, int(list.size()));
        float x = X + 34;
        const bool canL = index > 0, canR = index + 1 < int(list.size());
        if (browse_) x += Glyph(Spr::KeyLeft, x, gy, 30, White(0.9f * a)) + 10;
        const float lx0 = x; Img(Spr::Chevron, lx0, gy - 11, 16, 22, White((canL ? 0.95f : 0.25f) * a)); x += 28;
        TextMid(g.body, 19, x, gy, Alpha(C_TEXT, a), page); x += TextW(g.body, 19, page) + 12;
        const float rx0 = x; Img(Spr::Chevron, rx0, gy - 11, 16, 22, White((canR ? 0.95f : 0.25f) * a), true); x += 28;
        if (browse_) x += Glyph(Spr::KeyRight, x, gy, 30, White(0.9f * a)) + 10;
        if (run.wallStart > 0) {
            const std::time_t tt = static_cast<std::time_t>(run.wallStart); std::tm tm{};
            if (localtime_s(&tm, &tt) == 0) { char when[48]; std::snprintf(when, sizeof when, T("%d月%d日 %02d:%02d"), tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min); TextMid(g.body, 17, x + 8, gy, Alpha(C_DIM, a), when); }
        }
        auto box = [&](float x0) { const ImVec2 p0 = V(x0 - 10, gy - 20), p1 = V(x0 + 26, gy + 20); return Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; };
        arrowBoxes_.push_back(box(lx0)); arrowBoxes_.push_back(box(rx0));
    }
    float x = X + W - 30;
    if (browse_) {
        x -= TextW(g.body, 19, TX("关闭", "Close", "閉じる")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), TX("关闭", "Close", "閉じる")); x -= 8 + GlyphW(Spr::KeyEsc, 30); Glyph(Spr::KeyEsc, x, gy, 30, White(0.9f * a));
        if (pages > 1) {
            x -= 30 + TextW(g.body, 19, T("切换 Boss 战")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("切换 Boss 战"));
            x -= 8 + GlyphW(Spr::KeyE, 30); Glyph(Spr::KeyE, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyQ, 30); Glyph(Spr::KeyQ, x, gy, 30, White(0.9f * a));
        }
        x -= 30 + TextW(g.body, 19, T("上一局 / 下一局")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("上一局 / 下一局"));
    } else {
        x -= TextW(g.body, 19, T("翻看")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("翻看")); x -= 8 + GlyphW(Spr::KeyF7, 30); Glyph(Spr::KeyF7, x, gy, 30, White(0.9f * a));
        if (stay > 0) {
            const float left = std::clamp(1.0f - t / stay, 0.0f, 1.0f);
            const float lw = (W - 80) * left;
            Rect(960 - lw * 0.5f, top + H - 4, 960 + lw * 0.5f, top + H - 2, Alpha(C_GOLD, 0.55f * a));
        }
    }
}

// ================================================================ 设置（F7）：画面特效 / 伤害统计 / 按键 / 手柄 / 战斗 / 对局，Q / E 或点页签切换
namespace {
enum RowId { RLive, RPos, RSize, RDps, RTaken, RLockedPoise, RPoiseNum, RPopups, RPopupSize, RMerge, RStatus, RSettle, RStay, RIdle, RNet,
             RHistory, EPreset, EMateHide, ESelfHide, EMateFade, ESelfFade, GPause, GShrink, GSpeed, GRule, FDual, FDodge, FHold, PQuick, PDrop, PRise, ESources, RCount };
constexpr const char* kRowLabel[RCount] = {TK("实时面板"), TK("面板位置"), TK("面板大小"), TK("秒伤"), TK("承伤"), TK("韧性条"), TK("韧性数值"), TK("伤害数字"), TK("伤害数字大小"), TK("伤害缓存"), TK("异常数字"), TK("结算面板"), TK("结算停留"), TK("打完判定"), TK("联机延迟"),
    TK("本局结算"), TK("一键设置"), TK("精简队友特效"), TK("精简自己的特效"), TK("队友特效透明度"), TK("自己的特效透明度"), TK("暂停游戏"), TK("暂停缩圈"), TK("缩圈速度"), TK("允许调整缩圈"), TK("左手防御"), TK("按下即翻滚"), TK("长按优先锁定倒地队友"),
    TK("扳机快速松开"), TK("回弹多少算松开"), TK("再压多少算按下"), TK("按类别调整")};
constexpr const char* kRowHelp[RCount] = {
    TK("设定实时面板的显示方式。「战斗中显示」：战斗开始时显示，结束数秒后隐藏。"),
    TK("设定实时面板的位置。开启设定画面时也可直接拖动面板。"),
    TK("调整实时面板的大小。"),
    TK("设定是否在实时面板中显示每秒伤害。"),
    TK("设定是否在实时面板中显示各玩家本场受到的伤害。"),
    TK("设定敌人剩余韧性的显示方式。\n「Boss 常显」：Boss 始终显示，其他敌人锁定后显示。「只看锁定」：仅显示锁定的敌人。"),
    TK("设定是否在韧性条下方显示剩余韧性与最大韧性。"),
    TK("设定是否在命中敌人时显示自己造成的伤害。"),
    TK("调整伤害数字的大小。"),
    TK("连续攻击同一敌人时，将此时间内的伤害合并为一个数字，并标示命中次数。"),
    TK("设定是否显示自己造成的异常积累、触发与持续伤害。"),
    TK("设定一局结束时是否显示结算。也可在本页的「本局结算」中查看。"),
    TK("调整结算面板的显示时间。"),
    TK("全队在此时间内未造成伤害时，判定战斗结束。击败 Boss 后会提前结算。"),
    TK("设定是否在队友名称旁显示延迟。发生丢包时一并显示丢包率。"),
    TK("查看本局结算，也可查看之前几局与各场 Boss 战。"),
    TK("一次调整下方的特效设定。\n「省性能」：大量精简队友特效，少量精简自己的特效。「不刺眼」：队友的特效很淡，自己的半透明。"),
    TK("同类特效短时间内反复出现时只显示一个，以减轻卡顿。\n「大量」：减少更多。身上的特效与刀光不受影响。"),
    TK("减少自己反复出现的子弹与命中火花。"),
    TK("调整队友特效的透明度。"),
    TK("调整自己特效的透明度。"),
    TK("暂停全队的游戏。任何队员都可以继续。"),   // 暂停那一行的说明随状态变，见 PauseHelp
    TK("仅暂停缩圈与夜晚计时，敌人与角色照常行动。"),   // 随状态变，见 ShrinkHelp
    TK("调整缩圈与夜晚计时的速度。"),
    TK("由房主设置。"),
    TK("左手装备的不是圣印记或法杖时，按下防御键即进行防御。"),
    TK("按下按键时立即翻滚或后跃，无需松开。\n按住冲刺时，会先翻滚一次。"),
    TK("多名队友倒地时，再次长按可切换。"),
    TK("LT、RT 无需完全松开即可再次输入，便于连续施放蓄力祷告与蓄力重击。"),
    TK("设定扳机回弹多少视为松开。数值越小越易连续输入；蓄力中途误放时请调大。"),
    TK("设定松开后再按下多少视为按下。扳机抖动造成误输入时请调大。"),
    nullptr};
constexpr int kRowCount[RCount] = {3, 4, 3, 2, 2, 3, 2, 2, 3, 4, 2, 3, 4, 3, 2, 1, 4, 3, 3, 5, 5, 1, 1, 1, 2, 2, 2, 2, 2, 4, 3, 1};   // 扳机两项的档位见 pad::kDropOptions / kRiseOptions
struct Preset { int mateHide, selfHide, mateFx, selfFx; };   // 按类别调整那张表整列一个档位
constexpr Preset kPresets[3] = {{0, 0, Settings::FxShow, Settings::FxShow}, {2, 1, Settings::FxShow, Settings::FxShow}, {0, 0, Settings::FxFaint, Settings::FxHalf}};   // 原版、省性能、不刺眼
// 一页里的一行：kind 0 = 设置项，1 = 小标题（不能选中），2 = 设置项且上方加一条细线分组
struct Item { int kind; int row; const char* text; };
constexpr Item kGamePage[] = {{0, GPause, nullptr}, {0, GShrink, nullptr}, {0, GSpeed, nullptr}, {2, GRule, nullptr}};   // GRule 放最后：联机出征中少数一行就是隐藏它
constexpr Item kFightPage[] = {{0, FDual, nullptr}, {0, FDodge, nullptr}, {0, FHold, nullptr}};
constexpr Item kPadPage[] = {{0, PQuick, nullptr}, {0, PDrop, nullptr}, {0, PRise, nullptr}};
constexpr Item kEffectsPage[] = {{0, EPreset, nullptr}, {2, EMateHide, nullptr}, {0, ESelfHide, nullptr}, {2, ESources, nullptr}};
constexpr Item kMeterPage[] = {
    {0, RHistory, nullptr}, {2, RLive, nullptr}, {0, RPos, nullptr}, {0, RSize, nullptr}, {0, RDps, nullptr}, {0, RTaken, nullptr},
    {0, RLockedPoise, nullptr}, {0, RPoiseNum, nullptr}, {2, RPopups, nullptr}, {0, RPopupSize, nullptr}, {0, RMerge, nullptr}, {0, RStatus, nullptr},
    {2, RSettle, nullptr}, {0, RStay, nullptr}, {0, RIdle, nullptr}, {2, RNet, nullptr}};
constexpr const char* kTabName[kTabs] = {TK("画面特效"), TK("伤害统计"), TK("按键"), TK("手柄"), TK("战斗"), TK("对局")};   // shown via T()
constexpr const char* kEffectsNote = TK("仅改变自己的画面显示，不影响伤害与敌人的特效。");

// ---------------------------------------------------------------- 画面特效 →「按类别调整」（ 按来源隐藏的勾选， 改成每格四档）
// 表的第 0 行是「全部」，下面一行一类（Settings::FxCat 的顺序）；「普通攻击」上面画一条细线分组
constexpr int kFxRows = Settings::kFxCount + 1;
constexpr const char* kFxName[Settings::kFxCount] = {TK("潜在能力与其它"), TK("魔法与祷告"), TK("战技"), TK("技艺"), TK("绝招"), TK("投掷道具"), TK("复仇者家人"),
    TK("普通攻击"), TK("身上与武器"), TK("刀光")};
constexpr const char* kFxHelp[Settings::kFxCount] = {TK("潜在能力、遗物、天赋与武器词条触发的特效。"), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    TK("其余的子弹与命中火花，含近战的命中火花。"), TK("角色身上、武器上的光效，含挥砍时的特效。"), TK("武器挥动时的拖尾。")};
constexpr const char* kFxLevelName[Settings::kFxLevels] = {TK("显示"), TK("半透明"), TK("很淡"), TK("隐藏")};
constexpr const char* kFxNote = TK("「隐藏」的特效不会创建，可减轻负载。");
// 一列全是同一档就返回那一档，否则 -1
int FxUniform(const std::uint8_t (&fx)[Settings::kFxCount]) {
    for (int i = 1; i < Settings::kFxCount; ++i) if (fx[i] != fx[0]) return -1;
    return fx[0];
}
int FxChanged(const std::uint8_t (&fx)[Settings::kFxCount]) { int n = 0; for (const auto v : fx) n += v != Settings::FxShow ? 1 : 0; return n; }
std::string SourcesText(const Settings& s) {
    const int m = FxChanged(s.fxMate), o = FxChanged(s.fxSelf);
    if (!m && !o) return T("原样");
    char t[96];
    if (m && o) std::snprintf(t, sizeof t, T("队友 %d · 自己 %d"), m, o);
    else if (m) std::snprintf(t, sizeof t, T("队友 %d 项"), m);
    else std::snprintf(t, sizeof t, T("自己 %d 项"), o);
    return t;
}
// 每格是一条四档的刻度 每边从左到右 显示、半透明、很淡、隐藏
constexpr float kFxStopGap = 54, kFxSideGap = 66, kFxHeadH = 62;
float FxStopX(float X, float W, int side, int level) {
    const float self0 = X + W - 60 - 3 * kFxStopGap;
    return (side ? self0 : self0 - kFxSideGap - 3 * kFxStopGap) + float(level) * kFxStopGap;
}
// 钮：亮度就是这一档把特效画成多亮；「隐藏」画空心圈加一道斜线
void FxKnob(float cx, float cy, float r, int level, float a) {
    static constexpr float kBright[Settings::kFxLevels] = {1.0f, 0.5f, 0.16f, 0.0f};
    const ImU32 col = Mix(C_TEXT, C_GOLD, 0.45f);
    const float k = kBright[level], R = r * g.s;
    g.dl->AddCircleFilled(V(cx, cy), R + 1.0f * g.s, Tint(6, 8, 16, 0.95f * a), 24);   // 盖住底下的刻度线和小点
    if (level == Settings::FxShow) g.dl->AddCircleFilled(V(cx, cy), R * 1.9f, Alpha(C_GOLD, 0.14f * a), 24);
    if (k > 0) g.dl->AddCircleFilled(V(cx, cy), R, Alpha(col, k * a), 24);
    if (level != Settings::FxShow) g.dl->AddCircle(V(cx, cy), R, Alpha(col, (level == Settings::FxHide ? 0.6f : 0.45f) * a), 24, std::max(1.0f, 1.5f * g.s));
    if (level == Settings::FxHide) { const float d = r * 0.72f; g.dl->AddLine(V(cx - d, cy + d), V(cx + d, cy - d), Alpha(C_WARN, 0.9f * a), std::max(1.5f, 2.0f * g.s)); }
}
constexpr const char* kGameNote = TK("暂停时，所有玩家的画面上方会显示暂停者。暂停者断线 3 秒后自动继续。");
constexpr const char* kPadNote = TK("仅对手柄的 LT、RT 有效。");
constexpr float kHeaderH = 40;
// 「按键」页（快捷键整理）：一行一个键。kind 0 可改，1 只显示（键写死），2 恢复默认；line 为真时上方加一条细线分组
struct KeyLine { int kind; int bind; const char* label; const char* cap; bool line; };
constexpr KeyLine kKeyLines[] = {
    {1, -1, TK("MOD 设置"), "F7", false},
    {0, hotkeys::BWardrobe, TK("衣柜"), nullptr, false},
    {0, hotkeys::BLobby, TK("联机大厅"), nullptr, false},
    {0, hotkeys::BWheel, TK("表情轮盘"), nullptr, true},
    {0, hotkeys::BWheelPrev, TK("轮盘上一页"), nullptr, false},
    {0, hotkeys::BWheelNext, TK("轮盘下一页"), nullptr, false},
    {1, -1, TK("聊天"), "Enter", false},
    {0, hotkeys::BRelic, TK("遗物"), nullptr, true},
    {0, hotkeys::BQuest, TK("任务"), nullptr, false},
    {0, hotkeys::BCurse, TK("本局诅咒"), nullptr, false},
    {0, hotkeys::BRecord, TK("记录"), nullptr, false},
    {0, hotkeys::BInvite, TK("邀请队友"), nullptr, true},
    {0, hotkeys::BLan, TK("局域网面板"), nullptr, false},
    {2, -1, TK("恢复默认"), nullptr, true}};
constexpr int kKeyLineCount = int(std::size(kKeyLines));
constexpr float kKeyRowH = 40, kKeyPitch = 42;
constexpr int kKeyNoteReset = 100;   // keyNote_：刚恢复了默认
constexpr const char* kOwnerMissing[hotkeys::kOwners] = {TK("未加载衣柜，无法更改。"), TK("未加载表情轮盘，无法更改。"), TK("未加载永夜，无法更改。")};
int KeySelectable(int* lines) {
    int k = 0;
    for (int i = 0; i < kKeyLineCount; ++i) if (kKeyLines[i].kind != 1) lines[k++] = i;
    return k;
}
// 选中这一行时下面的说明（没有就不写）
const char* KeyLineHelp(int bind) {
    switch (bind) {
    case hotkeys::BWheel: return TK("按住打开。");
    case hotkeys::BWheelPrev: case hotkeys::BWheelNext: return TK("轮盘打开时有效。");
    case hotkeys::BInvite: return TK("房主打开永夜时可用。");
    case hotkeys::BLan: return TK("局域网联机时可用。");
    default: return nullptr;
    }
}
// 刚才那一下的结果；warn 为真是没改成
void KeyNoteText(int note, int other, char* out, std::size_t size, bool& warn) {
    warn = true;
    auto otherName = [&]() -> const char* {
        for (const KeyLine& l : kKeyLines) if (l.kind == 0 && l.bind == other) return T(l.label);
        return "";
    };
    switch (note) {
    case kKeyNoteReset: warn = false; std::snprintf(out, size, "%s", T("已恢复默认。")); return;
    case hotkeys::Swapped: warn = false; std::snprintf(out, size, T("已和「%s」互换。"), otherName()); return;
    case hotkeys::Native: std::snprintf(out, size, "%s", T("游戏已在用这个键。")); return;
    case hotkeys::RelicScreen: std::snprintf(out, size, "%s", T("遗物界面里在用这个键。")); return;
    case hotkeys::FunctionOnly: std::snprintf(out, size, "%s", T("只能用 F1～F12。")); return;
    case hotkeys::Conflict: std::snprintf(out, size, T("和「%s」冲突。"), otherName()); return;
    default: std::snprintf(out, size, "%s", T("这个键不能用。")); return;
    }
}
int PageItems(int tab, const Item*& items, bool hideRule) {
    if (tab == 0) { items = kEffectsPage; return int(std::size(kEffectsPage)); }
    if (tab == 1) { items = kMeterPage; return int(std::size(kMeterPage)); }
    if (tab == kPadTab) { items = kPadPage; return int(std::size(kPadPage)); }
    if (tab == kFightTab) { items = kFightPage; return int(std::size(kFightPage)); }
    if (tab == kGameTab) { items = kGamePage; return int(std::size(kGamePage)) - (hideRule ? 1 : 0); }
    items = nullptr; return 0;
}
int SelectableRows(int tab, int* rows, bool hideRule) {
    const Item* items = nullptr; const int n = PageItems(tab, items, hideRule); int k = 0;
    for (int i = 0; i < n; ++i) if (items[i].kind != 1) rows[k++] = items[i].row;
    return k;
}
const char* OptionText(int row, int v) {
    static constexpr const char* live[] = {TK("战斗中显示"), TK("一直显示"), TK("关闭")};
    static constexpr const char* pos[] = {TK("右上"), TK("右侧居中"), TK("左侧居中"), TK("自定义")};
    static constexpr const char* merge[] = {TK("关"), TK("0.6 秒"), TK("1.2 秒"), TK("2 秒")};
    static constexpr const char* size[] = {TK("小"), TK("标准"), TK("大")};
    static constexpr const char* onoff[] = {TK("隐藏"), TK("显示")};
    static constexpr const char* sw[] = {TK("关"), TK("开")};
    static constexpr const char* poise[] = {TK("关"), TK("只看锁定"), TK("Boss 常显")};
    static constexpr const char* settle[] = {TK("一局结束时"), TK("每场 Boss 战后也弹"), TK("不自动弹出")};
    static constexpr const char* stay[] = {TK("8 秒"), TK("12 秒"), TK("20 秒"), TK("不自动关")};
    static constexpr const char* idle[] = {TK("6 秒"), TK("10 秒"), TK("15 秒")};
    static constexpr const char* preset[] = {TK("原版"), TK("省性能"), TK("不刺眼"), TK("自定义")};
    static constexpr const char* hide[] = {TK("关"), TK("少量"), TK("大量")};
    switch (row) {
    case RLive: return live[v]; case RPos: return pos[v]; case RSize: case RPopupSize: return size[v];
    case RDps: case RTaken: case RNet: return onoff[v]; case RLockedPoise: return poise[v]; case RPoiseNum: case RPopups: case RStatus: return sw[v];
    case RMerge: return merge[v]; case RSettle: return settle[v]; case RStay: return stay[v];
    case RHistory: return TK("查看"); case GPause: case GShrink: return TK("暂停"); case EPreset: return preset[v]; case PQuick: case FDual: case FDodge: case FHold: case GRule: return sw[v];
    case EMateHide: case ESelfHide: return hide[v];
    default: return idle[v];
    }
}
int* Field(Settings& c, int row) {
    switch (row) {
    case RLive: return &c.live; case RPos: return &c.position; case RSize: return &c.size; case RDps: return &c.showDps; case RTaken: return &c.showTaken;
    case RLockedPoise: return &c.poiseBars; case RPoiseNum: return &c.poiseNumbers; case RPopups: return &c.popups; case RPopupSize: return &c.popupSize;
    case RMerge: return &c.popupMerge; case RStatus: return &c.statusPopups; case RSettle: return &c.settle; case RStay: return &c.settleStay;
    case RIdle: return &c.idle; case RNet: return &c.netStatus;
    case EMateHide: return &c.mateHide; case ESelfHide: return &c.selfHide; case FDodge: return &c.instantDodge; case FHold: return &c.holdLock;
    case GRule: return &c.shrinkAllow;
    default: return nullptr;
    }
}
// 扳机深度：按档位往上／往下走一档，走到头绕回来；ini 里手写的不在档位上的值也能接着走
template <std::size_t N> int StepOption(const int (&opts)[N], int cur, int delta) {
    if (delta > 0) { for (const int o : opts) if (o > cur) return o; return opts[0]; }
    for (std::size_t i = N; i-- > 0;) if (opts[i] < cur) return opts[i];
    return opts[N - 1];
}
bool IsPadRow(int row) { return row == PQuick || row == PDrop || row == PRise; }
void PadHelp(const pad::TriggerConfig& c, int row, char* out, std::size_t size) {
    if (!c.available) std::snprintf(out, size, "%s", T("未加载表情轮盘，无法更改本页设定。"));
    else if (row != PQuick && !c.quick) std::snprintf(out, size, T("%s\n需先开启「扳机快速松开」。"), T(kRowHelp[row]));
    else std::snprintf(out, size, "%s", T(kRowHelp[row]));
}
int PresetOf(const Settings& c) {
    for (int i = 0; i < 3; ++i) {
        const Preset& p = kPresets[i];
        if (c.mateHide == p.mateHide && c.selfHide == p.selfHide && FxUniform(c.fxMate) == p.mateFx && FxUniform(c.fxSelf) == p.selfFx) return i;
    }
    return 3;
}
// 暂停那一行：值和说明跟着状态走
void HeldText(float seconds, char* out, std::size_t size) {
    const int s = std::max(0, int(seconds));
    std::snprintf(out, size, "%d:%02d", s / 60, s % 60);
}
const char* PauseValue(const HudState::Pause& p) {
    if (p.paused) return T("继续");
    return p.available == 0 ? T("不可用") : p.available == 2 ? T("出征中可用") : T("暂停");
}
// 房间不允许时，暂停缩圈和缩圈速度两行共用的说明
const char* RuleHelp(const HudState::Pause& p) { return p.ruled ? T("房主已禁止调整缩圈。") : T("已关闭调整缩圈。"); }
void ShrinkHelp(const HudState::Pause& p, char* out, std::size_t size) {
    char held[16]; HeldText(p.heldSeconds, held, sizeof held);
    if (p.paused && p.mine) std::snprintf(out, size, T("你暂停了缩圈，已暂停 %s。按回车或 → 继续。"), held);
    else if (p.paused) std::snprintf(out, size, T("%s暂停了缩圈，已暂停 %s。按回车或 → 继续。"), p.by[0] ? p.by : T("队友"), held);
    else if (p.available == 0) std::snprintf(out, size, "%s", T("未加载无缝联机，无法暂停缩圈。"));
    else if (p.available == 3) std::snprintf(out, size, "%s", RuleHelp(p));
    else if (p.available == 2) std::snprintf(out, size, "%s", T("仅可在出征中暂停缩圈。"));
    else std::snprintf(out, size, "%s", T(kRowHelp[GShrink]));
}
void PauseHelp(const HudState::Pause& p, char* out, std::size_t size) {
    char held[16]; HeldText(p.heldSeconds, held, sizeof held);
    if (p.paused && p.mine) std::snprintf(out, size, T("你暂停了游戏，已暂停 %s。按回车或 → 继续。"), held);
    else if (p.paused) std::snprintf(out, size, T("%s暂停了游戏，已暂停 %s。按回车或 → 继续。"), p.by[0] ? p.by : T("队友"), held);
    else if (p.available == 0) std::snprintf(out, size, "%s", T("游戏修复组件版本过旧，更新后即可使用。"));
    else if (p.available == 2) std::snprintf(out, size, "%s", T("仅可在出征中暂停。"));
    else std::snprintf(out, size, "%s", T(kRowHelp[GPause]));
}
// 键帽：照游戏按键图标的样子画（深蓝灰底、浅色描边、切角、衬线字），图集里没有的键也能显示
float KeyCap(const char* label, float x, float cy, float h, float a) {
    const float px = std::max(kMinPx, h * 0.5f);
    const float w = std::max(h * 1.5f, TextW(g.bold, px, label) + h * 0.9f), c = h * 0.18f, y0 = cy - h * 0.5f, y1 = cy + h * 0.5f;
    const ImVec2 pts[8] = {V(x + c, y0), V(x + w - c, y0), V(x + w, y0 + c), V(x + w, y1 - c), V(x + w - c, y1), V(x + c, y1), V(x, y1 - c), V(x, y0 + c)};
    g.dl->AddConvexPolyFilled(pts, 8, Tint(58, 66, 86, 0.95f * a));
    g.dl->AddPolyline(pts, 8, Tint(186, 190, 205, 0.95f * a), ImDrawFlags_Closed, std::max(1.0f, 1.7f * g.s));
    TextMid(g.bold, px, x + w * 0.5f, cy, Tint(206, 210, 222, a), label, 0.5f);
    return w;
}
float KeyCapW(const char* label, float h) { return std::max(h * 1.5f, TextW(g.bold, std::max(kMinPx, h * 0.5f), label) + h * 0.9f); }
}
int Hud::Value(int row) const {
    if (row == EPreset) return PresetOf(settings);
    if (row == RHistory || row == GPause || row == GShrink || row == GSpeed || row == ESources) return 0;
    if (row == GRule && shrink_.ruled) return shrink_.rule > 0 ? 1 : 0;   // 队员：显示房主的
    if (row == PQuick) return pad.quick ? 1 : 0;
    if (row == FDual) return dualGuard > 0 ? 1 : 0;
    Settings copy = settings;
    const int* f = Field(copy, row);
    return f ? std::clamp(*f, 0, kRowCount[row] - 1) : 0;
}
std::string Hud::ValueText(int row) const {
    if (row == ESources) return SourcesText(settings);
    if (row == GPause) return PauseValue(pause_);
    if (row == GShrink) return shrink_.paused ? T("继续") : shrink_.available == 0 || shrink_.available == 3 ? T("不可用") : shrink_.available == 2 ? T("出征中可用") : T("暂停");
    if (row == GSpeed) {
        if (speed_.available != 1) return speed_.available == 2 ? T("出征中可用") : T("不可用");
        return "";   // 出征中画刻度条
    }
    if (IsPadRow(row) && !pad.available) return T("不可用");
    if ((row == FDual && dualGuard < 0) || (row == FDodge && !dodgeReady)) return T("不可用");
    if (row == PDrop || row == PRise) return std::to_string(row == PDrop ? pad.drop : pad.rise) + "%";
    return T(OptionText(row, Value(row)));
}
void Hud::Change(int row, int delta) {
    if (row == RHistory) { historyRequest_ = true; return; }
    if (row == ESources) { OpenSources(true); return; }
    if (row == FDual) { if (dualGuard >= 0) { dualGuard = dualGuard ? 0 : 1; dualRequest_ = dualGuard; valueAt_ = time_; valueDir_ = delta; } return; }
    if (row == FDodge && !dodgeReady) return;
    if (row == GRule && (shrink_.ruled || shrink_.ruleHidden)) return;   // 队员、联机出征途中改不了
    if (row == GPause) { if (pause_.available == 1 || pause_.paused) { pauseRequest_ = true; valueAt_ = time_; valueDir_ = delta; } return; }
    if (row == GShrink) { if (shrink_.available == 1 || shrink_.paused) { shrinkRequest_ = true; valueAt_ = time_; valueDir_ = delta; } return; }
    if (row == GSpeed) {
        SetSpeed(speed::Step(SpeedValue(), delta));
        return;
    }
    if (IsPadRow(row)) {
        if (!pad.available) return;
        if (row == PQuick) pad.quick = pad.quick ? 0 : 1;
        else if (row == PDrop) pad.drop = StepOption(pad::kDropOptions, pad.drop, delta);
        else pad.rise = StepOption(pad::kRiseOptions, pad.rise, delta);
        padChanged_ = true; valueAt_ = time_; valueDir_ = delta;
        return;
    }
    if (row == EPreset) {
        const int cur = PresetOf(settings);
        const int next = cur == 3 ? (delta > 0 ? 0 : 2) : (cur + delta + 3) % 3;
        const Preset& p = kPresets[next];
        settings.mateHide = p.mateHide; settings.selfHide = p.selfHide;
        for (int i = 0; i < Settings::kFxCount; ++i) { settings.fxMate[i] = std::uint8_t(p.mateFx); settings.fxSelf[i] = std::uint8_t(p.selfFx); }
    } else if (int* f = Field(settings, row)) {
        const int n = kRowCount[row];
        *f = ((std::clamp(*f, 0, n - 1) + delta) % n + n) % n;
    } else return;
    settingsChanged_ = true; valueAt_ = time_; valueDir_ = delta;
}
// ---------------------------------------------------------------- 缩圈速度的刻度条
float Hud::RowGrow(int row) const { return row == GSpeed && speed_.available == 1 ? 44.0f : 0.0f; }   // 名字下面一条刻度、一排数字
int Hud::SpeedStopAt(float x) const { return speed::kSteps[std::clamp(int(std::lround((x - speedX_) / speedDx_)), 0, speed::kStepCount - 1)]; }
ImVec2 Hud::SpeedStopCenter(int value) const { return ImVec2(speedX_ + speedDx_ * float(speed::Index(value)), speedBox_.y + speedBox_.h * 0.5f); }
void Hud::SetSpeed(int value) { if (speed_.available == 1 && dial_.Set(value, speed_.value, time_)) valueAt_ = time_; }
void Hud::DrawSpeedDial(float x0, float x1, float y, float focus, float a) {
    constexpr int N = speed::kStepCount, Mid = N / 2;
    const float dx = (x1 - x0) / float(N - 1), ly = y + 48, ty = y + 68;
    { const ImVec2 p0 = V(x0 - dx * 0.5f, y + 34), p1 = V(x1 + dx * 0.5f, y + 84), s0 = V(x0, y), s1 = V(x0 + dx, y);
      speedBox_ = Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; speedX_ = s0.x; speedDx_ = s1.x - s0.x; }
    const int at = speed::Index(SpeedValue()), hot = dial_.Dragging() ? at : speedHover_;
    speedKnob_ = speedKnob_ < 0 ? float(at) : Approach(speedKnob_, float(at), 30.0f, frameDt_);
    const float kx = x0 + dx * speedKnob_, mx = x0 + dx * float(Mid), k = 0.6f + 0.4f * focus;
    Rect(x0, ly - 1, x1, ly + 1, Alpha(C_DIM, 0.45f * k * a));
    Rect(std::min(kx, mx), ly - 1.5f, std::max(kx, mx), ly + 1.5f, Alpha(C_GOLD, 0.85f * k * a));
    for (int i = 0; i < N; ++i) {
        const float x = x0 + dx * float(i);
        if (i == Mid) Rect(x - 1, ly - 7, x + 1, ly + 7, Alpha(C_DIM, 0.8f * k * a));
        else g.dl->AddCircleFilled(V(x, ly), 2.5f * g.s, Alpha(i == hot ? C_TEXT : C_DIM, (i == hot ? 1.0f : 0.8f) * k * a), 12);
        char text[16]; const int v = speed::kSteps[i];
        if (v < 0) std::snprintf(text, sizeof text, "1/%d", -v); else std::snprintf(text, sizeof text, "%d", v ? v : 1);
        const ImU32 col = i == at ? (v ? C_GOLD : C_TEXT) : i == hot ? C_TEXT : C_DIM;
        TextMid(i == at ? g.bold : g.body, i == at ? 19.0f : 17.0f, x, ty, Alpha(col, (i == at || i == hot ? 1.0f : 0.85f) * k * a), text, 0.5f);
    }
    FxKnob(kx, ly, dial_.Dragging() ? 8.5f : 7.0f, Settings::FxShow, a);
}
void Hud::SwitchTab(int tab) {
    tab = (tab % kTabs + kTabs) % kTabs;
    if (tab == tab_) return;
    tabDir_ = tab > tab_ ? 1 : -1; tab_ = tab; tabAt_ = time_; rowY_ = -1;
}
void Hud::HandleSettings(const UiInput& in) {
    // 拖实时面板：按下时在面板上（且不在设置窗里）开始，松开结束
    if (in.mouseValid && in.mousePressed && liveBox_.w > 0 && liveBox_.Contains(in.mouse) && !settingsBox_.Contains(in.mouse)) {
        dragging_ = true; dragGrab_ = ImVec2(in.mouse.x - liveBox_.x, in.mouse.y - liveBox_.y);
    }
    if (dragging_) {
        if (!in.mouseDown || !in.mouseValid) { dragging_ = false; settingsChanged_ = true; }
        else if (display_.x > 0 && display_.y > 0) {
            settings.position = 3;
            settings.panelX = std::clamp((in.mouse.x - dragGrab_.x) / display_.x, 0.0f, 1.0f);
            settings.panelY = std::clamp((in.mouse.y - dragGrab_.y) / display_.y, 0.0f, 1.0f);
        }
        if (in.back) settingsOpen_ = false;
        return;
    }
    // 缩圈速度的刻度：按住拖，松手才算
    if (dial_.Dragging()) {
        if (!in.mouseDown || !in.mouseValid) dial_.Finish(time_);
        else SetSpeed(SpeedStopAt(in.mouse.x));
        if (in.back) settingsOpen_ = false;
        return;
    }
    if (sourcesOpen_) { HandleSources(in); return; }
    if (tab_ == 2 && capture_ >= 0) { HandleKeys(in); return; }   // 等按键：Q E 也是要绑的键，不换页
    if (in.prevPage) SwitchTab(tab_ - 1);
    else if (in.nextPage) SwitchTab(tab_ + 1);
    if (in.mouseValid && in.mousePressed)
        for (int i = 0; i < int(settingTabBoxes_.size()); ++i) if (settingTabBoxes_[size_t(i)].Contains(in.mouse)) SwitchTab(i);
    if (tab_ == 2) { HandleKeys(in); return; }
    int rows[24]{}; const int count = SelectableRows(tab_, rows, shrink_.ruleHidden);
    if (count > 0) {
        int& row = rowOf_[tab_];
        row = std::clamp(row, 0, count - 1);
        if (in.up) row = (row + count - 1) % count;
        if (in.down) row = (row + 1) % count;
        if (in.wheel > 0) row = std::max(0, row - 1);
        if (in.wheel < 0) row = std::min(count - 1, row + 1);
        if (in.left) Change(rows[row], -1);
        if (in.right || (in.confirm && rows[row] != GSpeed)) Change(rows[row], 1);
        if (in.confirm && rows[row] == GSpeed) { SetSpeed(0); dial_.Finish(time_); }
        speedHover_ = -1;
        if (in.mouseValid && rowBoxes_.size() == size_t(count)) {
            const ImVec2 m(in.mouse.x, in.mouse.y);
            for (int i = 0; i < count; ++i) if (rowBoxes_[size_t(i)].Contains(m)) {
                row = i;
                if (rows[i] == GSpeed) {
                    if (speed_.available != 1 || !speedBox_.Contains(m)) continue;
                    const int v = SpeedStopAt(m.x); speedHover_ = speed::Index(v);
                    if (in.mousePressed && dial_.Press(v, speed_.value, time_)) valueAt_ = time_;
                    continue;
                }
                if (in.mousePressed) Change(rows[i], i < int(leftBoxes_.size()) && leftBoxes_[size_t(i)].Contains(m) ? -1 : 1);
            }
        }
    }
    if (in.back) settingsOpen_ = false;
}
void Hud::QueueKeyWrite(int bind) {
    for (int i = 0; i < keyWriteCount_; ++i) if (keyWrites_[i] == bind) return;
    if (keyWriteCount_ < hotkeys::kBinds) keyWrites_[keyWriteCount_++] = bind;
}
// 等按键时按下了 vk：能用就改（重了就和那行互换），不能用就说为什么、接着等
void Hud::PressKey(int bind, int vk) {
    int other = -1;
    const hotkeys::Verdict v = hotkeys::Judge(keys, bind, vk, other);
    keyNote_ = v; keyNoteOther_ = other; keyNoteAt_ = time_;
    if (v == hotkeys::Ok || v == hotkeys::Swapped) {
        int changed[2]{}; const int n = hotkeys::Apply(keys, bind, vk, other, changed);
        for (int i = 0; i < n; ++i) QueueKeyWrite(changed[i]);
        capture_ = -1; valueAt_ = time_;
        if (v == hotkeys::Ok) keyNote_ = -1;
    } else if (v == hotkeys::Unchanged) { capture_ = -1; keyNote_ = -1; }
}
void Hud::HandleKeys(const UiInput& in) {
    int lines[kKeyLineCount]{}; const int count = KeySelectable(lines);
    int& sel = rowOf_[2]; sel = std::clamp(sel, 0, count - 1);
    if (capture_ >= 0) {
        if (in.back) { capture_ = -1; return; }   // Esc：这次不改
        if (in.mouseValid && in.mousePressed && !(sel < int(rowBoxes_.size()) && rowBoxes_[size_t(sel)].Contains(in.mouse))) { capture_ = -1; return; }
        if (in.key && time_ - captureAt_ > 0.12f) PressKey(capture_, in.key);   // 刚开始等的那一下不算
        return;
    }
    const int before = sel;
    if (in.up) sel = (sel + count - 1) % count;
    if (in.down) sel = (sel + 1) % count;
    if (in.wheel > 0) sel = std::max(0, sel - 1);
    if (in.wheel < 0) sel = std::min(count - 1, sel + 1);
    int act = in.confirm || in.right ? sel : -1;
    if (in.mouseValid && rowBoxes_.size() == size_t(count))
        for (int i = 0; i < count; ++i) if (rowBoxes_[size_t(i)].Contains(in.mouse)) { sel = i; if (in.mousePressed) act = i; }
    if (sel != before) keyNote_ = -1;   // 换了一行：上一行的结果不再显示
    if (act >= 0) {
        const KeyLine& l = kKeyLines[lines[act]];
        if (l.kind == 2) {
            const hotkeys::State d = hotkeys::Defaults(keys);
            for (int b = 0; b < hotkeys::kBinds; ++b)
                if (keys.owner[hotkeys::kDefs[b].owner] && keys.vk[b] != d.vk[b]) { keys.vk[b] = d.vk[b]; QueueKeyWrite(b); }
            keyNote_ = kKeyNoteReset; keyNoteAt_ = time_; valueAt_ = time_;
        } else if (!keys.owner[hotkeys::kDefs[l.bind].owner]) {
            keyNote_ = hotkeys::Unavailable; keyNoteOther_ = l.bind; keyNoteAt_ = time_;
        } else { capture_ = l.bind; captureAt_ = time_; keyNote_ = -1; }
    }
    if (in.back) settingsOpen_ = false;
}
void Hud::OpenSources(bool open) {
    if (sourcesOpen_ == open) return;
    sourcesOpen_ = open; tabAt_ = time_; tabDir_ = open ? 1 : -1; rowY_ = -1; srcColX_ = -1; srcFlip_ = -1;
    for (auto& side : srcKnob_) for (auto& k : side) k = -1;
}
// 设成某一档；「全部」那一行设整列
void Hud::SetFx(int row, int side, int level) {
    std::uint8_t (&fx)[Settings::kFxCount] = side ? settings.fxSelf : settings.fxMate;
    if (row == 0) for (auto& v : fx) v = std::uint8_t(level);
    else fx[row - 1] = std::uint8_t(level);
    srcFlip_ = row * 2 + side; srcFlipAt_ = time_; settingsChanged_ = true;
}
// ↑↓ 换行，←→ 在一行的八个档位间移动（队友四档接着自己四档），Enter 选定；鼠标直接点哪一档就是哪一档
void Hud::HandleSources(const UiInput& in) {
    constexpr int N = kFxRows, L = Settings::kFxLevels;
    srcRow_ = std::clamp(srcRow_, 0, N - 1); srcCol_ = std::clamp(srcCol_, 0, 1); srcStop_ = std::clamp(srcStop_, 0, L - 1);
    if (in.prevPage || in.nextPage) { OpenSources(false); SwitchTab(tab_ + (in.nextPage ? 1 : -1)); return; }
    if (in.up) srcRow_ = (srcRow_ + N - 1) % N;
    if (in.down) srcRow_ = (srcRow_ + 1) % N;
    if (in.wheel > 0) srcRow_ = std::max(0, srcRow_ - 1);
    if (in.wheel < 0) srcRow_ = std::min(N - 1, srcRow_ + 1);
    int at = srcCol_ * L + srcStop_;
    if (in.left) at = std::max(0, at - 1);
    if (in.right) at = std::min(2 * L - 1, at + 1);
    srcCol_ = at / L; srcStop_ = at % L;
    if (in.confirm) SetFx(srcRow_, srcCol_, srcStop_);
    if (in.mouseValid) {
        if (in.mousePressed && crumbBox_.Contains(in.mouse)) { OpenSources(false); return; }
        for (int i = 0; i < int(rowBoxes_.size()) && i < N; ++i) if (rowBoxes_[size_t(i)].Contains(in.mouse)) srcRow_ = i;
        for (const Box& b : srcBoxes_) if (b.Contains(in.mouse)) {
            srcRow_ = int(b.tag) / (2 * L); srcCol_ = int(b.tag) / L % 2; srcStop_ = int(b.tag) % L;
            if (in.mousePressed) SetFx(srcRow_, srcCol_, srcStop_);
        }
    }
    if (in.back) OpenSources(false);
}
void Hud::DrawSourcesCrumb(float X, float tabsY, float a) {
    auto box = [&](float x0, float y0, float x1, float y1) { const ImVec2 p0 = V(x0, y0), p1 = V(x1, y1); return Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; };
    float tx = X + 40;
    const char* back = T(kTabName[0]);
    const char* here = T("按类别调整");
    const float bw = TextW(g.bold, 22, back);
    TextMid(g.bold, 22, tx, tabsY, Alpha(C_DIM, 0.8f * a), back);
    crumbBox_ = box(tx - 14, tabsY - 22, tx + bw + 14, tabsY + 22);
    tx += bw + 16; Img(Spr::Chevron, tx, tabsY - 9, 13, 18, White(0.55f * a), true); tx += 13 + 16;
    const float hw = TextW(g.bold, 22, here);
    TextMid(g.bold, 22, tx, tabsY, Alpha(C_TEXT, a), here);
    Rect(tx - 4, tabsY + 17, tx + hw + 4, tabsY + 20, Alpha(C_GOLD, 0.95f * a));
    tabX_ = tx; tabW_ = hw;   // 返回时金线从这里滑回「画面特效」
}
void Hud::DrawSources(float X, float W, float listY, float hy, float a, float slide) {
    constexpr int N = kFxRows, L = Settings::kFxLevels;
    constexpr float RowH = 40, Pitch = 42, Knob = 7, CurW = 46, CurH = 30;
    auto box = [&](float x0, float y0, float x1, float y1) { const ImVec2 p0 = V(x0, y0), p1 = V(x1, y1); return Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; };
    srcRow_ = std::clamp(srcRow_, 0, N - 1); srcCol_ = std::clamp(srcCol_, 0, 1); srcStop_ = std::clamp(srcStop_, 0, L - 1);
    srcBoxes_.clear();
    // 表头：「队友」「自己」各管四档，下面一行写档名；光标所在的那一边和那一档亮
    const float sideY = listY + 14, levelY = listY + 40;
    for (int c = 0; c < 2; ++c) {
        const float x0 = FxStopX(X, W, c, 0) + slide, x3 = FxStopX(X, W, c, L - 1) + slide, mid = (x0 + x3) * 0.5f;
        const char* name = c ? T("自己") : T("队友");
        const float nw = TextW(g.body, 18, name);
        TextMid(g.body, 18, mid, sideY, Alpha(c == srcCol_ ? C_GOLD : Mix(C_DIM, C_GOLD, 0.35f), 0.95f * a), name, 0.5f);
        Rect(x0 - 16, sideY, mid - nw * 0.5f - 10, sideY + 1, Alpha(C_DIM, 0.4f * a));
        Rect(mid + nw * 0.5f + 10, sideY, x3 + 16, sideY + 1, Alpha(C_DIM, 0.4f * a));
        for (int k = 0; k < L; ++k) {
            const bool on = c == srcCol_ && k == srcStop_;
            TextMid(g.body, 15, FxStopX(X, W, c, k) + slide, levelY, Alpha(on ? C_GOLD : C_DIM, (on ? 1.0f : 0.8f) * a), T(kFxLevelName[k]), 0.5f);
        }
    }
    const float y0 = listY + kFxHeadH;
    float rowYs[N]{};
    for (int i = 0; i < N; ++i) {
        const float y = y0 + float(i) * Pitch; rowYs[i] = y;
        Img3H(Spr::RowPlate, X + 24 + slide, y, W - 48, RowH, White((i == 0 ? 0.75f : 0.6f) * a), 0, 0, 440, 70, 60, 60);
        if (i == 1 || i == 1 + Settings::FxNormal) Img(Spr::Line, X + 70 + slide, y - 3, W - 140, 3, White(0.35f * a));
        rowBoxes_.push_back(box(X + 24, y, X + W - 24, y + RowH));
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < L; ++k) {
                const float sx = FxStopX(X, W, c, k);
                Box b = box(sx - kFxStopGap * 0.5f, y, sx + kFxStopGap * 0.5f, y + RowH); b.tag = std::uint32_t((i * 2 + c) * L + k); srcBoxes_.push_back(b);
            }
    }
    rowY_ = rowY_ < 0 ? rowYs[srcRow_] : Approach(rowY_, rowYs[srcRow_], 22.0f, 1.0f / 60.0f);
    const float curX = FxStopX(X, W, srcCol_, srcStop_);
    srcColX_ = srcColX_ < 0 ? curX : Approach(srcColX_, curX, 26.0f, frameDt_);
    Img3H(Spr::RowFill, X + 24 + slide, rowY_, W - 48, RowH, White(0.85f * a), 21, 21, 883, 119, 60, 60);
    Img3H(Spr::RowFrame, X + 22 + slide, rowY_ - 2, W - 44, RowH + 4, White(0.85f * a), 19, 19, 885, 121, 70, 70);
    const float nameW = FxStopX(X, W, 0, 0) - 34 - (X + 52);
    for (int i = 0; i < N; ++i) {
        const float cy = rowYs[i] + RowH * 0.5f;
        const float f = std::clamp(1.0f - std::fabs(rowY_ - rowYs[i]) / Pitch, 0.0f, 1.0f);
        const char* name = i == 0 ? T("全部") : T(kFxName[i - 1]);
        ImFont* font = i == 0 ? g.bold : g.body;
        const float px = std::min(20.0f, 20.0f * nameW / std::max(1.0f, TextW(font, 20, name)));   // 译文太长就缩字
        TextMid(font, px, X + 52 + slide, cy, Alpha(Mix(C_DIM, C_TEXT, 0.4f + 0.6f * f), a), name);
        const float ra = a * (0.6f + 0.4f * f);
        for (int c = 0; c < 2; ++c) {
            const std::uint8_t (&fx)[Settings::kFxCount] = c ? settings.fxSelf : settings.fxMate;
            const int level = i == 0 ? FxUniform(fx) : std::min(int(fx[i - 1]), L - 1);
            const float x0 = FxStopX(X, W, c, 0) + slide, x3 = FxStopX(X, W, c, L - 1) + slide;
            // 刻度：一条左亮右暗的线，每档一个小点
            const ImU32 lit = Alpha(C_TEXT, 0.32f * ra), dark = Alpha(C_TEXT, 0.05f * ra);
            g.dl->AddRectFilledMultiColor(V(x0, cy - 1), V(x3, cy + 1), lit, dark, dark, lit);
            for (int k = 0; k < L; ++k) g.dl->AddCircleFilled(V(FxStopX(X, W, c, k) + slide, cy), 2.6f * g.s, Alpha(C_DIM, 0.85f * ra), 12);
            float& kx = srcKnob_[c][i];
            if (level < 0) {   // 「全部」：这一列档位不一，用到的档上画小圈
                kx = -1;
                for (int k = 0; k < L; ++k) {
                    bool used = false;
                    for (const auto v : fx) used = used || int(v) == k;
                    if (used) g.dl->AddCircle(V(FxStopX(X, W, c, k) + slide, cy), 5.5f * g.s, Alpha(Mix(C_DIM, C_GOLD, 0.35f), 0.9f * ra), 16, std::max(1.0f, 1.3f * g.s));
                }
                continue;
            }
            const float tx = FxStopX(X, W, c, level);
            kx = kx < 0 ? tx : Approach(kx, tx, 22.0f, frameDt_);
            // 刚改的格子 钮弹一下
            const bool flipped = srcFlip_ == i * 2 + c || (i > 0 && srcFlip_ == c);
            const float pop = flipped ? 1.0f + 0.35f * (1.0f - Ease((time_ - srcFlipAt_) / 0.22f)) : 1.0f;
            FxKnob(kx + slide, cy, Knob * pop, level, ra);
        }
    }
    // 光标：金色细框，在八个档位间滑动
    {
        const float cx = srcColX_ + slide, cy = rowY_ + RowH * 0.5f;
        g.dl->AddRect(V(cx - CurW * 0.5f, cy - CurH * 0.5f), V(cx + CurW * 0.5f, cy + CurH * 0.5f), Alpha(C_GOLD, 0.85f * a), 3.0f * g.s, 0, std::max(1.0f, 1.6f * g.s));
    }
    // 说明：这一行有就写，下面再固定两句
    float used = 0;
    if (srcRow_ > 0 && kFxHelp[srcRow_ - 1]) used = Text(g.body, 18, X + 52, hy, Alpha(C_DIM, a), T(kFxHelp[srcRow_ - 1]), 0, W - 104);
    const float ny = hy + std::max(used, 26.0f) + 14;
    const float n1 = Text(g.body, 18, X + 52, ny, Alpha(Mix(C_DIM, C_GOLD, 0.45f), a), T(kFxNote), 0, W - 104);
    Text(g.body, 18, X + 52, ny + std::max(n1, 24.0f) + 4, Alpha(Mix(C_DIM, C_GOLD, 0.45f), a), T(kEffectsNote), 0, W - 104);
}
void Hud::DrawKeysPage(float x, float y, float w, float a) {
    int lines[kKeyLineCount]{}; const int count = KeySelectable(lines);
    int& sel = rowOf_[2]; sel = std::clamp(sel, 0, count - 1);
    float lineY[kKeyLineCount]{};
    float yy = y;
    for (int i = 0; i < kKeyLineCount; ++i) {
        const KeyLine& l = kKeyLines[i];
        Img3H(Spr::RowPlate, x + 24, yy, w - 48, kKeyRowH, White((l.kind == 1 ? 0.35f : 0.6f) * a), 0, 0, 440, 70, 60, 60);
        if (l.line) Img(Spr::Line, x + 70, yy - 3, w - 140, 3, White(0.35f * a));
        if (l.kind != 1) { const ImVec2 p0 = V(x + 24, yy), p1 = V(x + w - 24, yy + kKeyRowH); rowBoxes_.push_back(Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}); }
        lineY[i] = yy; yy += kKeyPitch;
    }
    const float targetY = lineY[lines[sel]];
    rowY_ = rowY_ < 0 ? targetY : Approach(rowY_, targetY, 22.0f, 1.0f / 60.0f);
    Img3H(Spr::RowFill, x + 24, rowY_, w - 48, kKeyRowH, White(0.85f * a), 21, 21, 883, 119, 60, 60);
    Img3H(Spr::RowFrame, x + 22, rowY_ - 2, w - 44, kKeyRowH + 4, White(0.85f * a), 19, 19, 885, 121, 70, 70);
    const float right = x + w - 60, capH = 30;
    for (int i = 0; i < kKeyLineCount; ++i) {
        const KeyLine& l = kKeyLines[i];
        const float ry = lineY[i], cy = ry + kKeyRowH * 0.5f;
        const float f = std::clamp(1.0f - std::fabs(rowY_ - ry) / kKeyPitch, 0.0f, 1.0f);
        const bool clash = l.kind == 0 && capture_ != l.bind && hotkeys::Duplicate(keys, l.bind) >= 0;   // 撞键的行标红
        const ImU32 label = l.kind == 1 ? Alpha(C_DIM, 0.8f) : clash ? Mix(C_WARN, C_TEXT, 0.25f * f) : Mix(C_DIM, C_TEXT, 0.4f + 0.6f * f);
        TextMid(g.body, 20, x + 52, cy, Alpha(label, a), T(l.label));
        if (l.kind == 2) continue;
        if (l.kind == 1) { KeyCap(l.cap, right - KeyCapW(l.cap, capH), cy, capH, 0.55f * a); continue; }
        const int vk = keys.vk[l.bind];
        if (capture_ == l.bind) {
            const float pulse = 0.5f + 0.5f * std::cos((time_ - captureAt_) * 6.2832f / 1.6f);
            TextMid(g.bold, 21, right, cy, Alpha(C_GOLD, a * (0.4f + 0.6f * pulse)), T("请按键"), 1);
            continue;
        }
        if (!keys.owner[hotkeys::kDefs[l.bind].owner] || !vk) {
            TextMid(g.body, 20, right, cy, Alpha(C_DIM, 0.8f * a), keys.owner[hotkeys::kDefs[l.bind].owner] ? T("未设定") : T("不可用"), 1);
            continue;
        }
        std::string cap = hotkeys::Label(vk);
        if (l.bind == hotkeys::BWheel && keys.wheelModifier) cap = hotkeys::Label(keys.wheelModifier) + "+" + cap;
        const bool moving = time_ - valueAt_ < 0.18f;
        const float tt = moving ? Ease((time_ - valueAt_) / 0.18f) : 1.0f;
        KeyCap(cap.c_str(), right - KeyCapW(cap.c_str(), capH), cy, capH, a * (0.35f + 0.65f * tt) * (0.75f + 0.25f * f));
    }
}
void Hud::DrawSettings(const HudState&, const UiInput&) {
    const float s = std::min(display_.x / 1920.0f, display_.y / 1080.0f);
    g.s = s; g.ox = (display_.x - 1920.0f * s) * 0.5f; g.oy = (display_.y - 1080.0f * s) * 0.5f;
    const float a = Ease((time_ - settingsAt_) / 0.25f);
    g.dl->AddRectFilledMultiColor(ImVec2(0, 0), display_, Tint(0, 0, 0, 0.55f * a), Tint(0, 0, 0, 0.2f * a), Tint(0, 0, 0, 0.2f * a), Tint(0, 0, 0, 0.55f * a));
    constexpr float W = 720, RowH = 40, Pitch = 42;
    const float X = 600 - W * 0.5f + 40, top = 76 + (1.0f - a) * 14.0f;
    const float tabsY = top + 96, listY = top + 144;
    // 这一页的内容高度；面板高度跟着页面平滑伸缩
    const Item* items = nullptr; const int n = PageItems(tab_, items, shrink_.ruleHidden);
    float contentH = 0;
    for (int i = 0; i < n; ++i) contentH += items[i].kind == 1 ? kHeaderH : Pitch + RowGrow(items[i].row);
    if (tab_ == 2) contentH = kKeyLineCount * kKeyPitch;
    if (sourcesOpen_) contentH = kFxHeadH + float(kFxRows) * Pitch;
    const float helpH = tab_ == 0 || tab_ == kPadTab || tab_ == kGameTab ? 150.0f : 110.0f;
    const float targetH = (listY - top) + contentH + helpH + 50;
    panelH_ = panelH_ < 0 ? targetH : Approach(panelH_, targetH, 16.0f, frameDt_);
    const float H = panelH_;
    Rect(X, top, X + W, top + H, Tint(3, 5, 12, 0.9f * a));
    { const ImVec2 p0 = V(X, top), p1 = V(X + W, top + H); settingsBox_ = Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; }
    Img9(Spr::Frame9, X - 4, top - 4, W + 8, H + 8, White(0.9f * a), 36, 0.5f);
    Img(Spr::TitleGlow, X, top, 520, 112, White(0.5f * a));
    Text(g.bold, 32, X + 40, top + 20, Alpha(C_TEXT, a), T("MOD 设置"));
    Spaced(g.body, 13, X + 44, top + 66, Alpha(C_DIM, 0.85f * a), "SETTINGS", 5.5f);
    TextMid(g.body, 18, X + W - 40, top + 44, Alpha(C_DIM, a), T("改完立即生效"), 1);
    // 页签：Q [画面特效 伤害统计 按键 手柄 对局] E，当前页亮字加金色下划线（滑过去）
    settingTabBoxes_.clear();
    if (sourcesOpen_) DrawSourcesCrumb(X, tabsY, a);
    else {
        float tx = X + 40;
        tx += Glyph(Spr::KeyQ, tx, tabsY, 28, White(0.85f * a)) + 18;
        float curX = tx, curW = 0;
        for (int i = 0; i < kTabs; ++i) {
            const float tw = TextW(g.bold, 22, T(kTabName[i]));
            const bool on = i == tab_;
            TextMid(g.bold, 22, tx, tabsY, Alpha(on ? C_TEXT : C_DIM, a * (on ? 1.0f : 0.8f)), T(kTabName[i]));
            const ImVec2 p0 = V(tx - 14, tabsY - 22), p1 = V(tx + tw + 14, tabsY + 22);
            settingTabBoxes_.push_back(Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y});
            if (on) { curX = tx; curW = tw; }
            tx += tw + 40;
        }
        Glyph(Spr::KeyE, tx - 22, tabsY, 28, White(0.85f * a));
        if (tabX_ < 0) { tabX_ = curX; tabW_ = curW; }
        tabX_ = Approach(tabX_, curX, 20.0f, frameDt_); tabW_ = Approach(tabW_, curW, 20.0f, frameDt_);
        Rect(tabX_ - 4, tabsY + 17, tabX_ + tabW_ + 4, tabsY + 20, Alpha(C_GOLD, 0.95f * a));
    }
    Img(Spr::Line, X + 20, listY - 16, W - 40, 4, White(0.9f * a));
    // 换页：内容淡入并从切换方向滑进来
    const float ct = Ease((time_ - tabAt_) / 0.22f), ca = a * ct, slide = (1.0f - ct) * 28.0f * float(tabDir_);
    rowBoxes_.clear(); leftBoxes_.clear(); rightBoxes_.clear();
    float hy = listY + contentH + 10;
    if (sourcesOpen_) DrawSources(X, W, listY, hy, ca, slide);
    else if (tab_ == 2) {
        DrawKeysPage(X + slide, listY, W, ca);
        // 说明：刚才那一下的结果停 3.5 秒（等按键时一直留着），没有就写选中这一行的说明
        int lines[kKeyLineCount]{}; const int keyCount = KeySelectable(lines);
        const KeyLine& l = kKeyLines[lines[std::clamp(rowOf_[2], 0, keyCount - 1)]];
        char note[256]{}; bool warn = false; ImU32 color = C_DIM;
        const bool fresh = keyNote_ >= 0 && (capture_ >= 0 || time_ - keyNoteAt_ < 3.5f);
        if (fresh && keyNote_ == hotkeys::Unavailable && keyNoteOther_ >= 0) { std::snprintf(note, sizeof note, "%s", T(kOwnerMissing[hotkeys::kDefs[keyNoteOther_].owner])); color = C_WARN; }
        else if (fresh) { KeyNoteText(keyNote_, keyNoteOther_, note, sizeof note, warn); color = warn ? C_WARN : C_GOLD; }
        else if (l.kind == 0 && !keys.owner[hotkeys::kDefs[l.bind].owner]) std::snprintf(note, sizeof note, "%s", T(kOwnerMissing[hotkeys::kDefs[l.bind].owner]));
        else if (l.kind == 0 && hotkeys::Duplicate(keys, l.bind) >= 0) { KeyNoteText(hotkeys::Conflict, hotkeys::Duplicate(keys, l.bind), note, sizeof note, warn); color = C_WARN; }
        else if (l.kind == 0 && KeyLineHelp(l.bind)) std::snprintf(note, sizeof note, "%s", T(KeyLineHelp(l.bind)));
        if (note[0]) Text(g.body, 18, X + 52, hy, Alpha(color, ca), note, 0, W - 104);
    } else {
        int rows[24]{}; const int count = SelectableRows(tab_, rows, shrink_.ruleHidden);
        int& sel = rowOf_[tab_]; sel = std::clamp(sel, 0, std::max(0, count - 1));
        float rowYs[24]{}; speedBox_ = Box{};
        auto box = [&](float x0, float y0, float x1, float y1) { const ImVec2 p0 = V(x0, y0), p1 = V(x1, y1); return Box{p0.x, p0.y, p1.x - p0.x, p1.y - p0.y}; };
        float y = listY; int k = 0;
        for (int i = 0; i < n; ++i) {
            const Item& it = items[i];
            if (it.kind == 1) {
                const float cy = y + kHeaderH * 0.5f + 4;
                TextMid(g.body, 18, X + 36 + slide, cy, Alpha(C_GOLD, 0.9f * ca), T(it.text));
                const float lx = X + 36 + slide + TextW(g.body, 18, T(it.text)) + 16;
                Img(Spr::Line, lx, cy - 1.5f, std::max(0.0f, X + W - 36 - lx), 3, White(0.35f * ca));
                y += kHeaderH; continue;
            }
            const float rh = RowH + RowGrow(it.row);
            Img3H(Spr::RowPlate, X + 24 + slide, y, W - 48, rh, White(0.6f * ca), 0, 0, 440, 70, 60, 60);
            if (it.kind == 2) Img(Spr::Line, X + 70, y - 3, W - 140, 3, White(0.35f * ca));
            rowBoxes_.push_back(box(X + 24, y, X + W - 24, y + rh));
            leftBoxes_.push_back(box(X + W - 380, y, X + W - 230, y + rh));
            rightBoxes_.push_back(box(X + W - 230, y, X + W - 24, y + rh));
            rowYs[k++] = y; y += Pitch + RowGrow(it.row);
        }
        const float targetY = count > 0 ? rowYs[sel] : listY, targetRowH = RowH + (count > 0 ? RowGrow(rows[sel]) : 0.0f);
        rowH_ = rowY_ < 0 || rowH_ < 0 ? targetRowH : Approach(rowH_, targetRowH, 22.0f, 1.0f / 60.0f);
        rowY_ = rowY_ < 0 ? targetY : Approach(rowY_, targetY, 22.0f, 1.0f / 60.0f);
        if (count > 0) {
            Img3H(Spr::RowFill, X + 24 + slide, rowY_, W - 48, rowH_, White(0.85f * ca), 21, 21, 883, 119, 60, 60);
            Img3H(Spr::RowFrame, X + 22 + slide, rowY_ - 2, W - 44, rowH_ + 4, White(0.85f * ca), 19, 19, 885, 121, 70, 70);
        }
        for (int i = 0; i < count; ++i) {
            const int row = rows[i];
            const float ry = rowYs[i], cy = ry + (RowH + RowGrow(row)) * 0.5f;
            const float f = std::clamp(1.0f - std::fabs(rowY_ - ry) / Pitch, 0.0f, 1.0f);
            const bool dial = row == GSpeed && speed_.available == 1;
            TextMid(g.body, 20, X + 52 + slide, dial ? ry + RowH * 0.5f : cy, Alpha(Mix(C_DIM, C_TEXT, 0.4f + 0.6f * f), ca), T(kRowLabel[row]));
            if (dial) { DrawSpeedDial(X + 68 + slide, X + W - 68 + slide, ry, f, ca); continue; }
            const float lx = X + W - 360 + slide, rx = X + W - 70 + slide, vx = (lx + 18 + rx) * 0.5f;
            const bool moving = i == sel && time_ - valueAt_ < 0.18f;
            const float tt = moving ? Ease((time_ - valueAt_) / 0.18f) : 1.0f;
            const std::string v = ValueText(row);
            const bool custom = (row == EPreset && Value(row) == 3) || (row == GPause && !pause_.paused && pause_.available != 1) ||
                                (row == GShrink && !shrink_.paused && shrink_.available != 1) || (row == GSpeed && speed_.available != 1) || (row == GRule && shrink_.ruled) ||
                                (IsPadRow(row) && (!pad.available || (row != PQuick && !pad.quick)));
            const ImU32 vc = custom ? C_DIM : (row == GPause && pause_.paused) || (row == GShrink && shrink_.paused) ? C_GOLD : C_TEXT;
            TextMid(g.bold, 21, vx + (1.0f - tt) * 14.0f * float(valueDir_), cy, Alpha(Mix(Alpha(vc, 0.86f), vc, f), ca * (0.35f + 0.65f * tt)), v.c_str(), 0.5f);
            if (row != RHistory && row != ESources && row != GPause && row != GShrink && row != GSpeed && !(row == GRule && shrink_.ruled) && !(IsPadRow(row) && !pad.available) && !(row == FDual && dualGuard < 0) && !(row == FDodge && !dodgeReady)) Img(Spr::Chevron, lx + 18, cy - 11, 16, 22, White((0.25f + 0.65f * f) * ca));
            if (row != GSpeed && !(row == GRule && shrink_.ruled) && !(IsPadRow(row) && !pad.available) && !(row == FDual && dualGuard < 0) && !(row == FDodge && !dodgeReady)) Img(Spr::Chevron, rx + 18, cy - 11, 16, 22, White((0.25f + 0.65f * f) * ca), true);
        }
        // 说明：选中项的解释（暂停那一行跟着状态变）；对局页、画面特效页下面再固定一句
        if (count > 0) {
            char pauseHelp[512];
            const char* help = kRowHelp[rows[sel]] ? T(kRowHelp[rows[sel]]) : "";
            if (rows[sel] == GPause) { PauseHelp(pause_, pauseHelp, sizeof pauseHelp); help = pauseHelp; }
            else if (rows[sel] == GShrink) { ShrinkHelp(shrink_, pauseHelp, sizeof pauseHelp); help = pauseHelp; }
            else if (IsPadRow(rows[sel])) { PadHelp(pad, rows[sel], pauseHelp, sizeof pauseHelp); help = pauseHelp; }
            else if (rows[sel] == FDual && dualGuard < 0) help = T("未加载永夜，无法使用。");
            else if (rows[sel] == GSpeed && speed_.available != 1) help = speed_.available == 0 ? T("游戏版本不符，无法调整缩圈速度。") : speed_.available == 3 ? RuleHelp(shrink_) : T("仅可在出征中调整缩圈速度。");
            else if (rows[sel] == FDodge && !dodgeReady) help = T("游戏修复组件版本过旧，更新后即可使用。");
            const float used = Text(g.body, 18, X + 52, hy, Alpha(C_DIM, ca), help, 0, W - 104);
            const char* note = tab_ == kGameTab ? kGameNote : tab_ == kPadTab ? kPadNote : tab_ == 0 ? kEffectsNote : nullptr;
            if (note) Text(g.body, 18, X + 52, hy + std::max(used, 52.0f) + 14, Alpha(Mix(C_DIM, C_GOLD, 0.45f), ca), T(note), 0, W - 104);
        }
    }
    // 操作提示
    const float gy = top + H - 34;
    float x = X + W - 40;
    const char* escText = sourcesOpen_ ? T("返回") : tab_ == 2 && capture_ >= 0 ? T("取消") : T("完成");
    x -= TextW(g.body, 19, escText); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), escText); x -= 8 + GlyphW(Spr::KeyEsc, 30); Glyph(Spr::KeyEsc, x, gy, 30, White(0.9f * a));
    if (sourcesOpen_) {
        x -= 34 + TextW(g.body, 19, T("调整")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("调整"));
        x -= 8 + KeyCapW("Enter", 26); KeyCap("Enter", x, gy, 26, 0.9f * a);
        x -= 34 + TextW(g.body, 19, T("选择")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("选择"));
        x -= 8 + GlyphW(Spr::KeyRight, 30); Glyph(Spr::KeyRight, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyLeft, 30); Glyph(Spr::KeyLeft, x, gy, 30, White(0.9f * a));
        x -= 4 + GlyphW(Spr::KeyDown, 30); Glyph(Spr::KeyDown, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyUp, 30); Glyph(Spr::KeyUp, x, gy, 30, White(0.9f * a));
    } else if (tab_ == 2 && capture_ < 0) {
        x -= 34 + TextW(g.body, 19, T("修改")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("修改"));
        x -= 8 + KeyCapW("Enter", 26); KeyCap("Enter", x, gy, 26, 0.9f * a);
        x -= 34 + TextW(g.body, 19, T("选择")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("选择"));
        x -= 8 + GlyphW(Spr::KeyDown, 30); Glyph(Spr::KeyDown, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyUp, 30); Glyph(Spr::KeyUp, x, gy, 30, White(0.9f * a));
    } else if (tab_ != 2) {
        int rows[24]{}; const int count = SelectableRows(tab_, rows, shrink_.ruleHidden);
        if (count > 0 && rows[std::clamp(rowOf_[tab_], 0, count - 1)] == GSpeed && speed_.available == 1 && SpeedValue()) {
            x -= 34 + TextW(g.body, 19, T("恢复默认")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("恢复默认"));
            x -= 8 + KeyCapW("Enter", 26); KeyCap("Enter", x, gy, 26, 0.9f * a);
        }
        x -= 34 + TextW(g.body, 19, T("修改")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("修改"));
        x -= 8 + GlyphW(Spr::KeyRight, 30); Glyph(Spr::KeyRight, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyLeft, 30); Glyph(Spr::KeyLeft, x, gy, 30, White(0.9f * a));
        x -= 34 + TextW(g.body, 19, T("选择")); TextMid(g.body, 19, x, gy, Alpha(C_DIM, a), T("选择"));
        x -= 8 + GlyphW(Spr::KeyDown, 30); Glyph(Spr::KeyDown, x, gy, 30, White(0.9f * a)); x -= 4 + GlyphW(Spr::KeyUp, 30); Glyph(Spr::KeyUp, x, gy, 30, White(0.9f * a));
    }
}

// ================================================================ 伤害数字、异常数字
namespace {
// 伤害数字的字号跟着弹出动画连续变。ImGui 每个整数字号都要单独烘焙一套字形，几十个字号很快塞满字体贴图，
// 满了就整张重排、重建贴图，重建要等 GPU 把在途的帧做完（离线 GPU 满载实测每次约 50 ms 卡顿）。
// 所以这里只按几档字号烘焙（量宽度也走同一档，否则量的时候照样会烘焙），画出来再把顶点按比例缩到实际字号。
float BakeSize(float px) {
    static constexpr float kSteps[] = {12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 56, 64, 72, 80, 96, 112, 128, 160, 192};
    for (const float step : kSteps) if (step >= px) return step;
    return 192;
}
ImVec2 PopupTextSize(ImFont* f, float px, const char* text) {
    const float bake = BakeSize(px), k = px / bake;
    const ImVec2 size = f->CalcTextSizeA(bake, FLT_MAX, 0, text);
    return ImVec2(size.x * k, size.y * k);
}
void PopupText(ImFont* f, float px, ImVec2 at, ImU32 col, const char* text) {
    const float bake = BakeSize(px), k = px / bake;
    const int first = g.dl->VtxBuffer.Size;
    g.dl->AddText(f, bake, at, col, text);
    for (int i = first; i < g.dl->VtxBuffer.Size; ++i) {
        ImVec2& p = g.dl->VtxBuffer[i].pos;
        p = ImVec2(at.x + (p.x - at.x) * k, at.y + (p.y - at.y) * k);
    }
}
// 数字描边：先一圈宽而淡的暗晕，再一圈窄而实的暗边，亮背景上也清楚
void OutlinedText(ImFont* f, float px, ImVec2 at, ImU32 col, float a, const char* text) {
    const float o = std::max(1.0f, px * 0.045f);
    static constexpr float kDir[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f}};
    for (const auto& d : kDir) PopupText(f, px, ImVec2(at.x + d[0] * o * 2.4f, at.y + d[1] * o * 2.4f + o), Tint(0, 0, 0, 0.16f * a), text);
    for (const auto& d : kDir) PopupText(f, px, ImVec2(at.x + d[0] * o, at.y + d[1] * o), Tint(8, 6, 4, 0.8f * a), text);
    PopupText(f, px, at, Alpha(col, a), text);
}
// 以 c 为中心、宽 w 高 h（屏幕像素）、旋转 rot 弧度画一张贴图
void SpriteAt(Spr id, ImVec2 c, float w, float h, float rot, ImU32 col) {
    if (!g.atlas) return;
    const SprInfo& t = Info(id);
    const float cs = std::cos(rot), sn = std::sin(rot);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * cs - y * sn, c.y + x * sn + y * cs); };
    const ImVec2 uv0(t.x / kUiAtlasW, t.y / kUiAtlasH), uv1((t.x + t.w) / kUiAtlasW, (t.y + t.h) / kUiAtlasH);
    g.dl->AddImageQuad(ImTextureRef(g.atlas), P(-w * 0.5f, -h * 0.5f), P(w * 0.5f, -h * 0.5f), P(w * 0.5f, h * 0.5f), P(-w * 0.5f, h * 0.5f),
                       uv0, ImVec2(uv1.x, uv0.y), uv1, ImVec2(uv0.x, uv1.y), col);
}
void GemAt(ImVec2 c, float r, ImU32 col, float a) {
    g.dl->AddQuadFilled(ImVec2(c.x, c.y - r - 1.5f), ImVec2(c.x + r + 1.5f, c.y), ImVec2(c.x, c.y + r + 1.5f), ImVec2(c.x - r - 1.5f, c.y), Tint(8, 6, 4, 0.8f * a));
    g.dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), Alpha(col, a));
}
}
void Hud::DrawPopups(const HudState& state) {
    if (!settings.popups && !settings.statusPopups) return;   // 「伤害数字」管普通、技艺伤害；「异常数字」管异常积累、触发、持续伤害
    const float s = std::min(display_.x / 1920.0f, display_.y / 1080.0f);
    const float base = settings.popupSize == 0 ? 36.0f : settings.popupSize == 2 ? 56.0f : 46.0f;
    constexpr float Life = 1.3f, StatusLife = 1.1f, ProcLife = 1.7f, DotLife = float(PopupCache::kDotLife) / 1000.0f;
    constexpr float SkillLife = float(PopupCache::kSkillLife) / 1000.0f;
    // 合并的数字（连着打、持续伤害每跳）：淡入、弹一下、往上飘只在第一次出现时做（p.born），之后一直亮着、只换数值；
    // 最后一下之后过了一段才淡出（p.age）。不按每下重来，跳得快也不会一闪一闪。
    auto fadeOf = [](float born, float age, float in, float life, float hold) {
        const float a = born < in ? born / in : 1.0f;
        return age > life * hold ? a * std::max(0.0f, 1.0f - (age - life * hold) / (life * (1.0f - hold))) : a;
    };
    // 合并时的动效：数值在 0.2 秒内从旧值滚到新值；字号轻鼓一下再回来（透明度、位置都不动）。
    // 隔得久的一下鼓 10%，跳得越密鼓得越小（0.15 秒一跳约 4%），连续跳不会抖。
    auto shownOf = [](const PopupView& p) { return p.gap > 0 ? RollingAmount(p.from, p.amount, p.age / (float(PopupCache::kRollMs) / 1000.0f)) : p.amount; };
    auto bumpOf = [](const PopupView& p) { return p.gap > 0 ? 0.10f * std::clamp(p.gap / 0.4f, 0.0f, 1.0f) * (1.0f - Ease(p.age / 0.22f)) : 0.0f; };
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    for (const auto& p : state.popups) {
        if (p.age < 0) continue;
        if (p.skill > 0) {
            // 技艺伤害（重演的重放、破标）：技艺颜色的数字，下面写名字（像异常爆发）。重演在伤害数字左上、破标在右上、致命在正上，位置固定。
            // 重演几秒内陆续的重放都并进同一条：数值滚动、字号轻鼓；淡出中又并进一段时 0.25 秒内慢慢回到不透明，不一闪一闪。
            if (!settings.popups || p.skill >= kSkills || p.age >= SkillLife) continue;
            const ImU32 col = kSkillColor[p.skill];
            const bool restage = p.skill == SkillRestage;
            auto fadeAt = [&](float age) { return age > SkillLife * 0.7f ? std::max(0.0f, 1.0f - (age - SkillLife * 0.7f) / (SkillLife * 0.3f)) : 1.0f; };
            float a = fadeAt(p.age);
            if (p.gap > 0 && p.age < 0.25f) a = std::min(a, fadeAt(p.gap) + (1.0f - fadeAt(p.gap)) * Ease(p.age / 0.25f));
            if (p.born < 0.08f) a *= std::max(0.0f, p.born) / 0.08f;
            const float settle = Ease(std::min(1.0f, p.born / 0.3f));
            const float pop = 1.0f + 0.3f * (1.0f - Ease(p.born / 0.18f)) + bumpOf(p);
            const float px = base * 1.1f * (p.summon ? 0.85f : 1.0f) * pop * s;
            char num[32]; FormatNumber(shownOf(p), num, sizeof num);
            const ImVec2 ns = PopupTextSize(g.number, px, num);
            const float rise = 18.0f * s * Ease(std::min(1.0f, p.born / 0.9f));
            static constexpr float kSkillX[kSkills] = {0, -190, 196, 0}, kSkillY[kSkills] = {0, -126, -126, -194};
            const ImVec2 c(p.x + kSkillX[p.skill] * s, p.y + kSkillY[p.skill] * s - rise);
            const ImVec2 at(c.x - ns.x * 0.5f, c.y - ns.y * 0.5f);
            const float unit = base * s;   // 装饰按字号基准算，不随数值鼓
            if (restage) {
                // 重放的残影：只在第一次出现时，两层淡的同色数字从左边收拢进数字里、0.4 秒内消失（之后并进的段不再做，数字旁边不留残影）
                if (p.born < 0.4f) for (int k = 2; k >= 1; --k) {
                    const float t = p.born / 0.4f, off = float(k) * 0.35f * unit * (1.0f - Ease(t));
                    PopupText(g.number, px, ImVec2(at.x - off, at.y), Alpha(col, a * (1.0f - t) * (k == 1 ? 0.45f : 0.25f)), num);
                }
            } else if (p.skill == SkillCrit) {
                // 匕首：数字左边一把斜着朝右下的小匕首，出现时从左上扎下来，之后不动
                const float h = unit * 0.42f, w = unit * 0.095f, drop = (1.0f - Ease(p.born / 0.14f)) * unit * 0.8f;
                const ImVec2 dir(0.62f, 0.785f), side(-0.785f, 0.62f), d(at.x - unit * 0.36f - dir.x * drop, c.y + ns.y * 0.03f - dir.y * drop);
                auto pt = [&](float along, float across) { return ImVec2(d.x + dir.x * along + side.x * across, d.y + dir.y * along + side.y * across); };
                const ImU32 edge = Alpha(col, a), lit = Alpha(Mix(white, col, 0.3f), a);
                auto dagger = [&](float o, ImU32 grip, ImU32 left, ImU32 right) {   // 刃（中线分明暗两面，刃尖收窄）、护手、柄
                    const float g0 = -h * 0.3f, neck = h * 0.5f;
                    g.dl->AddQuadFilled(pt(g0, -w - o), pt(g0, 0), pt(h + o * 2, 0), pt(neck, -w * 0.8f - o), left);
                    g.dl->AddQuadFilled(pt(g0, 0), pt(g0, w + o), pt(neck, w * 0.8f + o), pt(h + o * 2, 0), right);
                    g.dl->AddLine(pt(g0, -w * 2.1f - o), pt(g0, w * 2.1f + o), grip, w * 0.8f + o * 2);
                    g.dl->AddLine(pt(g0, 0), pt(-h * 0.8f - o, 0), grip, w * 0.75f + o * 2);
                };
                const ImU32 dark = Tint(8, 6, 4, 0.8f * a);
                dagger(1.6f * s, dark, dark, dark); dagger(0, edge, lit, edge);
            } else {
                // 准星：数字左边一个小圆环 + 四道刻线，出现时从大缩到合适、转 45°，之后不动
                const ImVec2 rc(at.x - unit * 0.5f, c.y + ns.y * 0.04f);
                const float r = unit * 0.24f * (1.0f + 0.5f * (1.0f - settle)), rot = 0.785f * settle;
                g.dl->AddCircle(rc, r + 1.5f * s, Tint(8, 6, 4, 0.7f * a), 32, 4.0f * s);
                g.dl->AddCircle(rc, r, Alpha(col, a), 32, 2.0f * s);
                for (int k = 0; k < 4; ++k) {
                    const float ang = rot + float(k) * 1.5708f, dx = std::cos(ang), dy = std::sin(ang);
                    g.dl->AddLine(ImVec2(rc.x + dx * r * 0.45f, rc.y + dy * r * 0.45f), ImVec2(rc.x + dx * r * 1.45f, rc.y + dy * r * 1.45f), Alpha(col, a), 2.0f * s);
                }
            }
            OutlinedText(g.number, px, at, Mix(white, col, 0.55f + 0.45f * Ease(p.born / 0.3f)), a, num);
            const char* name = T(kSkillName[p.skill]);
            const float lpx = base * 0.5f * s;
            const ImVec2 ls = PopupTextSize(g.bold, lpx, name);
            const ImVec2 la(c.x - ls.x * 0.5f, c.y + ns.y * 0.34f);
            GemAt(ImVec2(la.x - lpx * 0.5f, la.y + ls.y * 0.55f), lpx * 0.18f, col, a);
            GemAt(ImVec2(la.x + ls.x + lpx * 0.5f, la.y + ls.y * 0.55f), lpx * 0.18f, col, a);
            OutlinedText(g.bold, lpx, la, col, a, name);
            if (p.kill) OutlinedText(g.bold, lpx * 0.9f, ImVec2(la.x + ls.x + lpx * 1.0f, la.y + lpx * 0.05f), C_WARN, a, TX("击杀", "KILL", "撃破"));
            continue;
        }
        if (p.ailment >= 0 && p.dot) {
            // 异常伤害（中毒、腐败每跳等）：只有数字，比伤害数字小，异常颜色；在伤害数字左下方往上飘，后面每跳累加、数字保持显示
            if (!settings.statusPopups || p.ailment >= kAilments || p.age >= DotLife) continue;
            const ImU32 col = kAilment[p.ailment];
            const float a = fadeOf(p.born, p.age, 0.06f, DotLife, 0.65f);
            const float pop = 1.0f + 0.25f * (1.0f - Ease(p.born / 0.14f)) + bumpOf(p);
            char num[32]; FormatNumber(shownOf(p), num, sizeof num);
            const float px = base * 0.6f * pop * s;
            const ImVec2 ns = PopupTextSize(g.number, px, num);
            // 几种同时跳（中毒 + 腐败）各走各的斜线；同一种连着跳按编号错开，不叠成一团
            static constexpr float kDotX[kAilments] = {-150, -190, -140, -200, -170, -160, -180}, kDotY[kAilments] = {30, 10, 52, 74, 20, 40, 64};
            static constexpr float kStepX[3] = {0, -26, 22}, kStepY[3] = {0, 16, 30};
            const int step = int(p.id % 3);
            const float rise = 44.0f * s * Ease(p.born / DotLife);
            const ImVec2 at(p.x + (kDotX[p.ailment] + kStepX[step]) * s - ns.x * 0.5f, p.y + (kDotY[p.ailment] + kStepY[step]) * s - rise - ns.y * 0.5f);
            OutlinedText(g.number, px, at, Mix(IM_COL32(255, 255, 255, 255), col, 0.6f + 0.4f * Ease(p.born / 0.25f)), a, num);
            continue;
        }
        if (p.ailment >= 0) {
            if (!settings.statusPopups || p.ailment >= kAilments) continue;
            const ImU32 col = kAilment[p.ailment];
            if (p.proc) {
                // 积满触发：菱形光框和烟状光环向外炸开，中间是异常颜色的触发伤害（不知道伤害就写异常名字）
                if (p.age >= ProcLife) continue;
                const float a = p.age > ProcLife - 0.5f ? (ProcLife - p.age) / 0.5f : 1.0f;
                const ImVec2 c(p.x - 190 * s, p.y - 4 * s - 26 * s * Ease(p.age / ProcLife));   // 放在伤害数字左边，不和它们叠
                const float burst = Ease(std::clamp(p.age / 0.75f, 0.0f, 1.0f)), fade = 1.0f - burst * burst;
                const float ring = (70 + 150 * burst) * s;
                SpriteAt(Spr::BurstRing, c, ring * 2, ring * 2, p.age * 0.8f, Alpha(Mix(col, white, 0.45f), fade * a));
                const float dia = (40 + 120 * burst) * s;
                SpriteAt(Spr::BurstDiamond, c, dia, dia, 0, Alpha(Mix(col, white, 0.2f), fade * a));
                const float glow = (90 - 40 * burst) * s;
                SpriteAt(Spr::DiamondGlow, c, glow, glow, 0, Alpha(Mix(col, white, 0.5f), 0.8f * fade * a));
                for (int k = 0; k < 10; ++k) {                       // 火花
                    const float ang = float(k) * 0.6283f + float(p.id % 7) * 0.31f;
                    const float r0 = (30 + 140 * burst) * s, r1 = r0 + (36 * fade + 6) * s;
                    g.dl->AddLine(ImVec2(c.x + std::cos(ang) * r0, c.y + std::sin(ang) * r0), ImVec2(c.x + std::cos(ang) * r1, c.y + std::sin(ang) * r1), Alpha(Mix(col, white, 0.4f), fade * a), 2.5f * s);
                }
                const float punch = 1.0f + 0.6f * (1.0f - Ease(p.age / 0.2f));
                const ImU32 tc = Mix(white, col, Ease(p.age / 0.35f));
                const char* name = T(kAilmentName[p.ailment]);
                if (p.amount) {
                    char num[32]; FormatNumber(p.amount, num, sizeof num);
                    const float px = base * 1.25f * punch * s;
                    const ImVec2 ns = PopupTextSize(g.number, px, num);
                    OutlinedText(g.number, px, ImVec2(c.x - ns.x * 0.5f, c.y - ns.y * 0.5f), tc, a, num);
                    const float lpx = base * 0.5f * s;
                    const ImVec2 ls = PopupTextSize(g.bold, lpx, name);
                    OutlinedText(g.bold, lpx, ImVec2(c.x - ls.x * 0.5f, c.y + ns.y * 0.34f), col, a, name);   // 异常名字写在数字下面
                } else {
                    const float px = base * 0.95f * punch * s;
                    const ImVec2 ns = PopupTextSize(g.bold, px, name);
                    OutlinedText(g.bold, px, ImVec2(c.x - ns.x * 0.5f, c.y - ns.y * 0.5f), tc, a, name);
                }
                continue;
            }
            // 积累：异常颜色的百分比，在伤害数字右侧往上飘
            if (p.age >= StatusLife) continue;
            const float a = fadeOf(p.born, p.age, 0.06f, StatusLife, 0.55f);
            static constexpr float kStatY[kAilments] = {18, -18, -54, 0, -36, -72, 36};   // 每种异常一条固定的斜线，不互相盖住
            const int lane = p.ailment;
            const float pop = 1.0f + 0.25f * (1.0f - Ease(p.born / 0.14f));
            const float px = base * 0.62f * pop * s;
            char text[16]; std::snprintf(text, sizeof text, "%d%%", int(std::clamp(p.build, 0.0f, 1.0f) * 100.0f + 0.5f));
            const ImVec2 size = PopupTextSize(g.number, px, text);
            const float rise = 50.0f * s * Ease(p.born / StatusLife);
            const ImVec2 at(p.x + (176 + 0.4f * kStatY[lane]) * s, p.y + kStatY[lane] * s - rise - size.y * 0.5f);
            GemAt(ImVec2(at.x - px * 0.34f, at.y + size.y * 0.52f), px * 0.24f, col, a);
            OutlinedText(g.number, px, at, col, a, text);
            continue;
        }
        if (!settings.popups || p.age >= Life) continue;
        const float a = fadeOf(p.born, p.age, 0.08f, Life, 0.6f);
        const U64 v = shownOf(p);
        // 按数值分档：灰、白、紫、金（旧版习惯）
        const ImU32 col = v >= 3000 ? IM_COL32(244, 204, 112, 255) : v >= 1200 ? IM_COL32(200, 164, 255, 255) : v >= 300 ? IM_COL32(244, 242, 236, 255) : IM_COL32(196, 196, 196, 255);
        const float tier = v >= 3000 ? 1.3f : v >= 1200 ? 1.15f : v >= 300 ? 1.0f : 0.85f;
        const float pop = 1.0f + 0.35f * (1.0f - Ease(p.born / 0.16f)) + bumpOf(p);
        const float px = base * tier * (p.summon ? 0.8f : 1.0f) * pop * s;
        const float rise = 72.0f * s * Ease(p.born / Life);
        char text[32]; FormatNumber(v, text, sizeof text);
        const ImVec2 size = PopupTextSize(g.number, px, text);
        // 同一个敌人身上连续跳字：按编号错开到 6 条斜线上，避免叠成一团
        static constexpr float kLaneX[6] = {0, -70, 66, -34, 104, 30}, kLaneY[6] = {0, -30, -14, -58, -40, -76};
        const int lane = int(p.id % 6);
        const ImVec2 at(p.x + kLaneX[lane] * s - size.x * 0.5f, p.y + kLaneY[lane] * s - rise - size.y * 0.5f);
        OutlinedText(g.number, px, at, col, a, text);
        float tx = at.x + size.x + 6 * s;
        if (p.hits > 1) {                                     // 伤害缓存：合了几下
            char combo[16]; std::snprintf(combo, sizeof combo, "\xC3\x97%u", p.hits);   // ×N
            const float cpx = base * 0.5f * s;
            OutlinedText(g.number, cpx, ImVec2(tx, at.y + size.y - cpx * 1.15f), Mix(col, C_DIM, 0.35f), a, combo);
            tx += PopupTextSize(g.number, cpx, combo).x + 6 * s;
        }
        if (p.kill) OutlinedText(g.bold, px * 0.45f, ImVec2(tx, at.y + size.y * 0.36f), C_WARN, a, TX("击杀", "KILL", "撃破"));
    }
}

void Hud::DrawToast() {
    const float t = time_ - toastAt_;
    if (t >= toastSeconds_ || !toast_[0]) return;
    const float ta = t < 0.15f ? t / 0.15f : t > toastSeconds_ - 0.4f ? (toastSeconds_ - t) / 0.4f : 1.0f, rise = (1.0f - Ease(t / 0.2f)) * 10.0f;
    const auto lines = Wrap(g.body,21,toast_,1580);
    float textW = 0;
    for (const auto& line : lines) textW = std::max(textW,TextW(g.body,21,line.c_str()));
    const float extraH = static_cast<float>(lines.size() - 1) * 30.45f;
    const float w = std::min(1840.0f,std::max(420.0f,textW + 260.0f)), h = 61 + extraH;
    const float cx = 960, cy = 64 + extraH * 0.5f + rise;
    if (g.atlas) { Img(Spr::Banner, cx - w * 0.5f, cy - h * 0.5f, w * 0.5f, h, White(ta)); Img(Spr::Banner, cx, cy - h * 0.5f, w * 0.5f, h, White(ta), true); }
    else Rect(cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f, Tint(4, 6, 12, 0.85f * ta));
    float lineY = cy - extraH * 0.5f;
    for (const auto& line : lines) { TextMid(g.body,21,cx,lineY,Alpha(C_TEXT,ta),line.c_str(),0.5f); lineY += 30.45f; }
}

// ================================================================ 联机延迟（贴在游戏左侧队友面板的名字那一行）
// 平时只写信号格和延迟，右端对齐到血条右端；丢包到 2% 才多写「丢包 N%」；没连上时写「连接中」（闪）／「断开」。
// 名字太长挡住时挪到名字后面。颜色：好 绿、一般 白、卡 橙、很差 红；变卡的那一下底下亮一下。
// 设置、结算、翻看历史开着时让开（那几个面板会盖到左边）。
namespace {
constexpr ImU32 C_NET_GOOD = IM_COL32(128, 204, 170, 255), C_NET_LAG = IM_COL32(232, 172, 96, 255), C_NET_BAD = IM_COL32(226, 96, 82, 255);
ImU32 NetColor(int tier) { return tier <= 0 ? C_NET_GOOD : tier == 1 ? C_TEXT : tier == 2 ? C_NET_LAG : C_NET_BAD; }
}
void Hud::DrawNetTags(const HudState& state) {
    const float dt = frameDt_;
    const bool show = settings.netStatus && !settingsOpen_ && !browse_ && !settleShown_;
    for (auto& r : netRows_) r.here = false;
    if (show) for (const auto& tag : state.netTags) {
        if (tag.rank < 0 || tag.rank >= link::PanelRows || !tag.link.Measured()) continue;
        NetRow* row = nullptr;
        for (auto& r : netRows_) if (r.tag.id == tag.id && r.t > 0) { row = &r; break; }
        if (!row) for (auto& r : netRows_) if (r.t <= 0) { r = NetRow{}; row = &r; break; }
        if (!row) continue;
        const int tier = link::Tier(tag.link);
        if (row->tier >= 0 && tier >= 2 && tier > row->tier) row->pulse = 1.4f;
        row->tier = tier; row->tag = tag; row->here = true;
    }
    bool any = false;
    for (auto& r : netRows_) {
        r.t = std::clamp(r.t + (r.here ? dt / 0.3f : -dt / 0.5f), 0.0f, 1.0f);
        r.pulse = std::max(0.0f, r.pulse - dt);
        any = any || r.t > 0;
    }
    if (!any) return;
    float s, ox, oy; NativeCanvas(display_, s, ox, oy);
    g.s = s * std::max(0.1f, state.hudScale); g.ox = ox; g.oy = oy;
    const float blink = 0.55f + 0.45f * std::sin(time_ * 6.2832f / 1.2f);
    constexpr float kPx = 17, kBarW = 3, kBarGap = 1.6f;
    for (const auto& r : netRows_) {
        if (r.t <= 0) continue;
        const float a = Smooth(r.t);
        const link::Reading& L = r.tag.link;
        const auto geo = link::Panel(r.tag.rank);
        // 游戏的名字字体比思源宋体宽，按 1.2 倍估，宁可让远一点
        const float cy = geo.lineY, nameEnd = geo.nameX + TextW(g.body, 18, r.tag.name) * 1.2f;
        const ImU32 tc = NetColor(r.tier);
        char ping[16]{}, loss[24]{};
        const char* word = L.Up() ? "" : T(link::StateWord(L));
        if (L.Up()) {
            if (L.ping >= 0) std::snprintf(ping, sizeof ping, "%dms", L.ping); else std::snprintf(ping, sizeof ping, "—");
            if (link::ShowLoss(L)) std::snprintf(loss, sizeof loss, "%d%%", L.LossPercent());
        }
        const float barsW = 4 * kBarW + 3 * kBarGap;
        const float pingW = word[0] ? TextW(g.bold, kPx, word) : TextW(g.bold, kPx, ping);
        const float lossLabelW = loss[0] ? TextW(g.body, kPx, T("丢包")) + 3 : 0, lossW = loss[0] ? lossLabelW + TextW(g.bold, kPx, loss) : 0;
        const float w = barsW + 6 + pingW + (loss[0] ? 10 + lossW : 0);
        const float x = std::max(geo.barRight - w, nameEnd + 14) - (1.0f - a) * 8.0f, mid = x + w * 0.5f;
        // 底下一层淡淡的暗影，亮背景上也看得清；变卡时这一层换成状态色亮一下（1.4 秒）
        const float k = r.pulse > 0 ? std::sin(3.1416f * r.pulse / 1.4f) : 0.0f;
        const ImU32 shade = Mix(Tint(4, 6, 12, 0.42f * a), Alpha(tc, 0.5f * a), k);
        HGrad(x - 18, cy - 11, mid, cy + 11, Alpha(shade, 0), shade);
        HGrad(mid, cy - 11, x + w + 18, cy + 11, shade, Alpha(shade, 0));
        // 信号格：好 4 格、一般 3、卡 2、很差 1，没连上全暗
        const int lit = L.Up() ? 4 - std::clamp(r.tier, 0, 3) : 0;
        for (int b = 0; b < 4; ++b) {
            const float bh = 4.5f + 2.6f * float(b), bx = x + float(b) * (kBarW + kBarGap);
            Rect(bx, cy + 6 - bh, bx + kBarW, cy + 6, b < lit ? Alpha(tc, a) : Tint(150, 146, 136, 0.32f * a));
        }
        float tx = x + barsW + 6;
        if (word[0]) {
            const bool waiting = L.state == link::Connecting || L.state == link::FindingRoute;
            TextMid(g.bold, kPx, tx, cy, Alpha(waiting ? C_NET_LAG : L.state == link::None ? C_DIM : C_NET_BAD, (waiting ? blink : 1.0f) * a), word);
            continue;
        }
        TextMid(g.bold, kPx, tx, cy, Alpha(L.ping >= 0 ? NetColor(link::PingTier(L.ping)) : C_DIM, a), ping);
        if (!loss[0]) continue;
        tx += pingW + 10;
        TextMid(g.body, kPx, tx, cy, Alpha(C_DIM, a), T("丢包"));
        TextMid(g.bold, kPx, tx + lossLabelW, cy, Alpha(NetColor(link::LossTier(L.LossPercent())), a), loss);
    }
}
}
