#include "EmoteUi.h"
#include "EmoteChat.h"
#include "EmoteGif.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace ew::ui {
namespace {
constexpr float Pi = 3.14159265358979323846f;
float Clamp01(float v) noexcept { return v < 0 ? 0 : v > 1 ? 1 : v; }
float EaseOutCubic(float t) noexcept { t = Clamp01(t); const float u = 1 - t; return 1 - u * u * u; }
float EaseInCubic(float t) noexcept { t = Clamp01(t); return t * t * t; }
float EaseOutBack(float t, float s = 1.70158f) noexcept { t = Clamp01(t) - 1; return 1 + (s + 1) * t * t * t + s * t * t; }
// Damped spring 0 -> 1 with ~12% overshoot at a third of the way.
float Spring(float t) noexcept { t = Clamp01(t); return 1 - std::exp(-6.5f * t) * std::cos(9.5f * t); }
float Approach(float current, float target, float dt, float speed) noexcept { return current + (target - current) * (1 - std::exp(-speed * dt)); }
ImU32 Rgba(int r, int g, int b, float a) noexcept { return IM_COL32(r, g, b, static_cast<int>(Clamp01(a) * 255.0f + 0.5f)); }
ImU32 Mix(int r0, int g0, int b0, int r1, int g1, int b1, float t, float a) noexcept {
    t = Clamp01(t);
    return Rgba(static_cast<int>(r0 + (r1 - r0) * t), static_cast<int>(g0 + (g1 - g0) * t), static_cast<int>(b0 + (b1 - b0) * t), a);
}
// Palette: dark ink panels with a warm gold accent, in the spirit of NR's HUD.
struct C { int r, g, b; };
constexpr C Gold{230, 196, 128}, GoldDeep{150, 116, 62}, Ink{12, 13, 18}, Panel{21, 23, 30}, PanelHi{36, 39, 50}, Text{240, 234, 222}, Muted{164, 158, 147};
ImU32 Col(C c, float a) noexcept { return Rgba(c.r, c.g, c.b, a); }

// Annular sector with per-vertex inner/outer colors. A constant pixel gap is
// kept between neighbors, so the angular gap differs on inner and outer edges.
void Sector(ImDrawList* d, ImVec2 c, float r0, float r1, float a0, float a1, ImU32 inner, ImU32 outer, float gapPx = 0) {
    if (r1 <= r0 || a1 <= a0) return;
    const float g0 = r0 > 1 ? gapPx * 0.5f / r0 : 0, g1 = gapPx * 0.5f / r1;
    const float i0 = a0 + g0, i1 = a1 - g0, o0 = a0 + g1, o1 = a1 - g1;
    if (o1 <= o0) return;
    const int seg = std::max(6, static_cast<int>((a1 - a0) * r1 / 6.0f));
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    d->PrimReserve(seg * 6, (seg + 1) * 2);
    const auto base = static_cast<ImDrawIdx>(d->_VtxCurrentIdx);
    for (int i = 0; i <= seg; ++i) {
        const float t = static_cast<float>(i) / seg;
        const float ai = i0 + (i1 - i0) * t, ao = o0 + (o1 - o0) * t;
        d->PrimWriteVtx(ImVec2(c.x + std::cos(ai) * r0, c.y + std::sin(ai) * r0), uv, inner);
        d->PrimWriteVtx(ImVec2(c.x + std::cos(ao) * r1, c.y + std::sin(ao) * r1), uv, outer);
    }
    for (int i = 0; i < seg; ++i) {
        const auto k = static_cast<ImDrawIdx>(base + i * 2);
        d->PrimWriteIdx(k); d->PrimWriteIdx(static_cast<ImDrawIdx>(k + 1)); d->PrimWriteIdx(static_cast<ImDrawIdx>(k + 3));
        d->PrimWriteIdx(k); d->PrimWriteIdx(static_cast<ImDrawIdx>(k + 3)); d->PrimWriteIdx(static_cast<ImDrawIdx>(k + 2));
    }
}
void SectorOutline(ImDrawList* d, ImVec2 c, float r0, float r1, float a0, float a1, ImU32 col, float thickness, float gapPx) {
    const float g0 = gapPx * 0.5f / std::max(r0, 1.0f), g1 = gapPx * 0.5f / r1;
    d->PathArcTo(c, r1, a0 + g1, a1 - g1, 0);
    d->PathArcTo(c, r0, a1 - g0, a0 + g0, 0);
    d->PathStroke(col, ImDrawFlags_Closed, thickness);
}
void Arc(ImDrawList* d, ImVec2 c, float r, float a0, float a1, ImU32 col, float thickness) {
    d->PathArcTo(c, r, a0, a1, 0); d->PathStroke(col, 0, thickness);
}
// Slowly turning gear for the settings tab.
void Gear(ImDrawList* d, ImVec2 c, float r, ImU32 color, ImU32 hole, float t) {
    constexpr int Teeth = 8;
    const float rot = t * 0.5f, w = Pi / Teeth;
    d->AddCircleFilled(c, r * 0.76f, color, 48);
    for (int i = 0; i < Teeth; ++i) {
        const float a = rot + i * 2 * Pi / Teeth;
        auto at = [&](float angle, float radius) { return ImVec2(c.x + std::cos(angle) * radius, c.y + std::sin(angle) * radius); };
        d->AddQuadFilled(at(a - w * 0.62f, r * 0.7f), at(a - w * 0.42f, r), at(a + w * 0.42f, r), at(a + w * 0.62f, r * 0.7f), color);
    }
    d->AddCircleFilled(c, r * 0.34f, hole, 32);
}
// Soft radial falloff: solid core then a gradient ring to transparent.
void Glow(ImDrawList* d, ImVec2 c, float core, float radius, C color, float alpha) {
    if (alpha <= 0.001f) return;
    if (core > 0) Sector(d, c, 0, core, 0, 2 * Pi, Col(color, alpha), Col(color, alpha));
    Sector(d, c, core, radius, 0, 2 * Pi, Col(color, alpha), Col(color, 0));
}
void Shadow(ImDrawList* d, ImVec2 a, ImVec2 b, float rounding, float alpha, float spread) {
    for (int i = 3; i >= 1; --i) {
        const float e = spread * i / 3.0f, oy = spread * 0.35f;
        d->AddRectFilled(ImVec2(a.x - e, a.y - e + oy), ImVec2(b.x + e, b.y + e + oy), Col(Ink, alpha * (0.32f / i)), rounding + e);
    }
}
ImVec2 TextSize(ImFont* font, float size, const char* text) { return font->CalcTextSizeA(size, FLT_MAX, 0, text); }
void TextCentered(ImDrawList* d, ImFont* font, float size, ImVec2 center, ImU32 color, const char* text, float shadowAlpha = 0.7f) {
    if (!text || !*text || !font) return;
    const ImVec2 s = TextSize(font, size, text);
    const ImVec2 p(std::floor(center.x - s.x * 0.5f), std::floor(center.y - s.y * 0.5f));
    if (shadowAlpha > 0) d->AddText(font, size, ImVec2(p.x, p.y + std::max(1.0f, size * 0.06f)), IM_COL32(0, 0, 0, static_cast<int>(((color >> IM_COL32_A_SHIFT) & 0xFF) * shadowAlpha)), text);
    d->AddText(font, size, p, color, text);
}
float Alpha(ImU32 c) noexcept { return ((c >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f; }
}

const char* GestureName(int g) noexcept {
    switch (g) {
    case 0: return TK("敬礼"); case 2: return TK("致谢"); case 7: return TK("挥手"); case 8: return TK("打招呼");
    case 20: return TK("向前指"); case 21: return TK("向上指"); case 22: return TK("向下指"); case 23: return TK("过来");
    case 24: return TK("等一下"); case 30: return TK("点头称是"); case 50: return TK("欢呼"); case 52: return TK("以剑立誓");
    case 60: return TK("拍手"); case 70: return TK("开心到跳起来"); case 71: return TK("举手欢呼");
    case 91: return TK("盘腿坐"); case 98: return TK("有何贵干");
    default: return TK("动作");
    }
}
const char* Renderer::GlyphText() noexcept { // i18n-ignore-begin: glyph set, not text
    return "敬礼致谢挥手打招呼向前指上下过来等一点头称是欢呼以剑立誓拍开心到跳起举盘腿坐有何贵干表情动作包接收中加载失败松发送左键立即右取消滚轮切换移鼠标选择"
           "队友自己冷却伍尚未就绪请稍后再试暂不可用站稳此已提交本次检查状态定义文件夹同步诊断显示隐藏面板连接兼容拒绝图片解码缓存内置无效旋转"
           "传输进度标定头顶量表位置未知错误网络重新玩家名称快捷语跟我来这边有好东西准备了谢等先撤救你回车打字没收到对方开版本较旧只看得：，、·／（）…%0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-+/.:[]<>|";
} // i18n-ignore-end

std::vector<std::string> WrapText(ImFont* font, float size, const std::string& text, float width, std::size_t maxLines, float firstWidth) {
    std::vector<std::string> lines;
    if (!font || text.empty() || !maxLines || width <= 1) return lines;
    const char* p = text.data(); const char* const end = p + text.size();
    auto advance = [&](const char* q, char32_t& c) { const std::size_t n = chat::NextCodepoint(q, static_cast<std::size_t>(end - q), c); return n ? n : std::size_t{1}; };
    auto latin = [](char32_t c) { return c < 0x80 && c != ' '; };
    // Punctuation that must not start a line: it takes the character before it along.
    auto closing = [](char32_t c) { return std::u32string_view(U"，。、！？；：）」』】》…,.!?;:)").find(c) != std::u32string_view::npos; };
    while (p < end && lines.size() < maxLines) {
        while (p < end && *p == ' ') ++p; // no leading space on a wrapped line
        const float room = lines.empty() && firstWidth >= 0 ? firstWidth : width;
        const char* q = p; const char* space = nullptr; const char* before = nullptr; float x = 0; char32_t previous = 0;
        while (q < end) {
            char32_t c = 0; const std::size_t n = advance(q, c);
            const float w = font->CalcTextSizeA(size, FLT_MAX, 0, q, q + n).x;
            if (x + w > room && (q > p || room < width)) {
                // Mid-word in Latin text: go back to the last space when there is one.
                if (latin(c) && latin(previous) && space && space > p) q = space;
                else if (closing(c) && before && before > p) q = before;
                break;
            }
            if (c == ' ') space = q;
            x += w; before = q; q += n; previous = c;
        }
        lines.emplace_back(p, q);
        p = q;
    }
    while (p < end && *p == ' ') ++p;
    if (p < end && !lines.empty()) {
        // Out of lines: end the last one with an ellipsis that still fits.
        std::string& last = lines.back();
        const float dots = font->CalcTextSizeA(size, FLT_MAX, 0, "…").x, room = lines.size() == 1 && firstWidth >= 0 ? firstWidth : width;
        while (!last.empty() && font->CalcTextSizeA(size, FLT_MAX, 0, last.c_str()).x + dots > room) {
            std::size_t cut = last.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(last[cut]) & 0xC0) == 0x80) --cut;
            last.resize(cut);
        }
        last += "…";
    }
    return lines;
}
std::vector<std::string> BalancedWrap(ImFont* font, float size, const std::string& text, float width, std::size_t maxLines) {
    auto lines = WrapText(font, size, text, width, maxLines);
    auto cut = [](const std::vector<std::string>& v) { const std::string& l = v.back(); return l.size() >= 3 && l.compare(l.size() - 3, 3, "…") == 0; };
    if (lines.size() < 2 || cut(lines)) return lines;
    // Narrowest width that keeps the same number of lines without cutting the text.
    float lo = width * 0.35f, hi = width;
    for (int i = 0; i < 10; ++i) {
        const float mid = (lo + hi) * 0.5f;
        auto tried = WrapText(font, size, text, mid, maxLines);
        if (tried.size() == lines.size() && !cut(tried)) { lines = std::move(tried); hi = mid; }
        else lo = mid;
    }
    return lines;
}
// Speech bubble with three dots: the mark of a quick phrase.
void DrawPhraseIcon(ImDrawList* d, ImVec2 c, float size, ImU32 color) {
    const float w = size * 0.92f, h = size * 0.64f, th = std::max(1.4f, size * 0.07f);
    const ImVec2 a(c.x - w * 0.5f, c.y - h * 0.62f), b(c.x + w * 0.5f, c.y + h * 0.38f);
    d->AddRect(a, b, color, h * 0.32f, 0, th);
    const ImVec2 t0(c.x - w * 0.22f, b.y - th * 0.5f), t1(c.x - w * 0.02f, b.y - th * 0.5f), tip(c.x - w * 0.3f, b.y + h * 0.36f);
    d->AddTriangleFilled(t0, t1, tip, color);
    for (int i = -1; i <= 1; ++i) d->AddCircleFilled(ImVec2(c.x + i * w * 0.22f, (a.y + b.y) * 0.5f), std::max(1.2f, size * 0.06f), color, 12);
}
ImVec2 ChatAnchor(ImVec2 display, float scale) noexcept {
    (void)scale;
    return ImVec2(std::floor(display.y * 0.045f), std::floor(display.y * 0.705f));
}
namespace {
float ChatWidth(ImVec2 display, float scale) noexcept { return std::min(560.0f * scale, display.x * 0.42f); }
}

bool DrawSticker(ImDrawList* d, const StickerRef& ref, ImVec2 center, float size, float alpha, U64 timeMs, float rounding) {
    if (alpha <= 0.002f) return ref.state == StickerState::Ready;
    if (ref.state != StickerState::Ready || !ref.texture.id || !ref.texture.width || !ref.texture.height) {
        // Placeholder: rotating arc (loading/receiving) or a muted cross (failed).
        const float r = size * 0.22f;
        if (ref.state == StickerState::Failed) {
            d->AddCircle(center, r, Col(Muted, alpha * 0.6f), 0, std::max(1.5f, size * 0.03f));
            d->AddLine(ImVec2(center.x - r * 0.5f, center.y - r * 0.5f), ImVec2(center.x + r * 0.5f, center.y + r * 0.5f), Col(Muted, alpha * 0.6f), std::max(1.5f, size * 0.03f));
            if (size >= 60) TextCentered(d, ImGui::GetFont(), std::max(11.0f, size * 0.12f), ImVec2(center.x, center.y + r + size * 0.14f), Col(Muted, alpha), T("加载失败"), 0.5f);
        } else {
            const float a = (timeMs % 1000) / 1000.0f * 2 * Pi;
            d->AddCircle(center, r, Col(Muted, alpha * 0.18f), 0, std::max(2.0f, size * 0.035f));
            Arc(d, center, r, a, a + Pi * 0.8f, Col(Gold, alpha * 0.9f), std::max(2.0f, size * 0.035f));
            if (size >= 60) {
                char text[48];
                if (ref.progress > 0) std::snprintf(text, sizeof(text), T("接收中 %d%%"), static_cast<int>(ref.progress * 100));
                else std::snprintf(text, sizeof(text), "%s", ref.state == StickerState::Missing ? T("等待接收") : T("加载中"));
                TextCentered(d, ImGui::GetFont(), std::max(11.0f, size * 0.13f), ImVec2(center.x, center.y + r + size * 0.14f), Col(Muted, alpha), text, 0.5f);
            }
        }
        return false;
    }
    const auto& t = ref.texture;
    const float aspect = static_cast<float>(t.width) / static_cast<float>(t.height);
    const float w = aspect >= 1 ? size : size * aspect, h = aspect >= 1 ? size / aspect : size;
    const std::size_t frame = gif::FrameAt(t.delays, t.frames, t.totalMs, timeMs);
    const unsigned col = static_cast<unsigned>(frame % t.cols), row = static_cast<unsigned>(frame / t.cols);
    const ImVec2 uv0(col * t.cellU + t.padU, row * t.cellV + t.padV), uv1(uv0.x + t.cellU - 2 * t.padU, uv0.y + t.cellV - 2 * t.padV);
    const ImVec2 p0(center.x - w * 0.5f, center.y - h * 0.5f), p1(center.x + w * 0.5f, center.y + h * 0.5f);
    const ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(Clamp01(alpha) * 255));
    if (rounding > 0) d->AddImageRounded(ImTextureRef(t.id), p0, p1, uv0, uv1, tint, rounding);
    else d->AddImage(ImTextureRef(t.id), p0, p1, uv0, uv1, tint);
    return true;
}

// Minimal pictograms for native gestures: a figure built from rounded strokes.
void DrawGestureIcon(ImDrawList* d, int g, ImVec2 c, float size, ImU32 color, float t, float hover) {
    const float s = size * 0.5f, th = std::max(1.6f, size * 0.085f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * s, c.y + y * s); };
    auto L = [&](ImVec2 a, ImVec2 b) { d->AddLine(a, b, color, th); d->AddCircleFilled(a, th * 0.5f, color); d->AddCircleFilled(b, th * 0.5f, color); };
    const float wob = hover > 0.01f ? std::sin(t * 9.0f) * hover : 0.0f;
    float lift = 0, lean = 0;
    if (g == 70 || g == 71 || g == 50) lift = -std::fabs(std::sin(t * 6.0f)) * 0.12f * hover;
    if (g == 0 || g == 2) lean = 0.18f + 0.1f * hover * (0.5f + 0.5f * std::sin(t * 4.0f));
    if (g == 91) lift = 0.24f + std::sin(t * 3.0f) * 0.015f * hover; // seated: whole figure lower, gentle sway
    if (g == 98) lean = -0.08f;
    const ImVec2 hip = P(0, 0.22f + lift), neck = P(lean * 0.9f, -0.34f + lift + lean * 0.25f);
    const ImVec2 head = P(lean * 1.35f, -0.6f + lift + lean * 0.45f), sh = P(lean * 0.75f, -0.26f + lift + lean * 0.2f);
    d->AddCircle(head, s * 0.17f, color, 0, th);
    L(hip, neck);
    const bool jump = g == 70 || g == 71 || g == 50;
    if (jump) { L(hip, P(-0.2f, 0.52f + lift)); L(P(-0.2f, 0.52f + lift), P(-0.12f, 0.8f + lift)); L(hip, P(0.2f, 0.52f + lift)); L(P(0.2f, 0.52f + lift), P(0.12f, 0.8f + lift)); }
    else if (g == 91) { L(hip, P(-0.48f, 0.66f)); L(P(-0.48f, 0.66f), P(0.22f, 0.8f)); L(hip, P(0.48f, 0.66f)); L(P(0.48f, 0.66f), P(-0.22f, 0.8f)); } // crossed legs
    else { L(hip, P(-0.2f, 0.82f)); L(hip, P(0.2f, 0.82f)); }
    switch (g) {
    case 7: case 8: { // wave
        L(sh, P(-0.3f, 0.12f));
        const float a = -1.15f + wob * 0.35f;
        const ImVec2 elbow = P(0.34f, -0.18f), hand = ImVec2(elbow.x + std::cos(a) * s * 0.42f, elbow.y + std::sin(a) * s * 0.42f);
        L(sh, elbow); L(elbow, hand);
        Arc(d, hand, s * 0.2f, -2.4f, -1.4f, color, th * 0.6f); Arc(d, hand, s * 0.32f, -2.3f, -1.5f, color, th * 0.45f);
        break; }
    case 0: case 2: // bow / thanks: arms in front, body leaning
        L(sh, P(lean + 0.12f, 0.12f)); L(sh, P(lean - 0.05f, 0.14f));
        if (g == 2) L(P(lean + 0.12f, 0.12f), P(lean * 0.6f, -0.1f));
        break;
    case 23: { // beckon
        L(sh, P(-0.28f, 0.12f)); const ImVec2 e = P(0.36f, -0.12f); L(sh, e); L(e, P(0.3f + wob * 0.06f, -0.42f));
        Arc(d, P(0.3f, -0.42f), s * 0.22f, Pi * 0.6f, Pi * 1.3f, color, th * 0.5f); break; }
    case 24: // wait: palm out
        L(sh, P(-0.28f, 0.12f)); L(sh, P(0.56f, -0.3f));
        d->AddRectFilled(P(0.56f, -0.5f), P(0.68f, -0.16f), color, th * 0.6f); break;
    case 20: case 21: case 22: { // point
        L(sh, P(-0.28f, 0.12f));
        const ImVec2 tip = g == 21 ? P(0.3f, -0.98f) : g == 22 ? P(0.5f, 0.42f) : P(0.82f, -0.3f);
        L(sh, tip);
        const ImVec2 dir(tip.x - sh.x, tip.y - sh.y); const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y) + 1e-3f;
        const ImVec2 u(dir.x / len, dir.y / len), n(-u.y, u.x); const float k = s * 0.14f;
        d->AddTriangleFilled(ImVec2(tip.x + u.x * k, tip.y + u.y * k), ImVec2(tip.x - u.x * k * 0.3f + n.x * k * 0.7f, tip.y - u.y * k * 0.3f + n.y * k * 0.7f),
            ImVec2(tip.x - u.x * k * 0.3f - n.x * k * 0.7f, tip.y - u.y * k * 0.3f - n.y * k * 0.7f), color);
        break; }
    case 60: { // clap
        const float gap = 0.06f + 0.06f * (0.5f + 0.5f * std::sin(t * 14.0f)) * hover;
        L(sh, P(-0.26f, -0.04f)); L(P(-0.26f, -0.04f), P(-gap, -0.2f));
        L(sh, P(0.26f, -0.04f)); L(P(0.26f, -0.04f), P(gap, -0.2f));
        for (int i = 0; i < 3; ++i) { const float a = -Pi * 0.5f + (i - 1) * 0.6f; L(P(std::cos(a) * 0.36f, -0.2f + std::sin(a) * 0.36f), P(std::cos(a) * 0.5f, -0.2f + std::sin(a) * 0.5f)); }
        break; }
    case 91: // crossed legs: hands resting on the knees
        L(sh, P(-0.36f, 0.42f)); L(P(-0.36f, 0.42f), P(-0.46f, 0.6f));
        L(sh, P(0.36f, 0.42f)); L(P(0.36f, 0.42f), P(0.46f, 0.6f));
        break;
    case 98: { // "what do you want?": arms folded, a question mark by the head
        L(sh, P(-0.3f, -0.06f)); L(P(-0.3f, -0.06f), P(0.2f, -0.14f));
        L(sh, P(0.28f, 0.0f)); L(P(0.28f, 0.0f), P(-0.2f, -0.06f));
        const float q = size * 0.42f;
        d->AddText(ImGui::GetFont(), q, ImVec2(head.x + s * 0.22f, head.y - s * 0.34f - q * 0.5f + wob * s * 0.04f), color, "?");
        break; }
    case 30: // nod
        L(sh, P(-0.26f, 0.12f)); L(sh, P(0.26f, 0.12f)); break;
    case 52: // sword oath
        L(sh, P(0.28f, -0.05f)); L(P(0.28f, -0.05f), P(0.28f, -0.95f)); L(P(0.16f, -0.25f), P(0.4f, -0.25f)); L(sh, P(-0.26f, 0.12f)); break;
    default: // arms raised (cheer / jump for joy)
        L(sh, P(-0.42f, -0.82f + lift)); L(sh, P(0.42f, -0.82f + lift));
        if (jump) L(P(-0.5f, 0.92f), P(0.5f, 0.92f));
        break;
    }
}

void Renderer::Toast(const char* text, U64 nowMs, bool warning) { toast_ = text ? text : ""; toastAt_ = nowMs; toastWarning_ = warning; }

void Renderer::Draw(ImDrawList* draw, const Frame& f) {
    const float dt = lastMs_ ? std::clamp((f.nowMs - lastMs_) / 1000.0f, 0.0f, 0.1f) : 0.016f;
    lastMs_ = f.nowMs;
    if (!fonts_.regular) fonts_.regular = ImGui::GetFont();
    if (!fonts_.bold) fonts_.bold = fonts_.regular;
    hits_.clear();
    if (!f.pointing) menu_.open = false;
    DrawPopups(draw, f, dt);
    DrawWheel(draw, f, dt);
    DrawChatLog(draw, f, dt); // after the wheel: its backdrop must not dim the log
    DrawToast(draw, f);
    DrawMuteMenu(draw, f);
    if (f.showHudMarkers) {
        const float H = f.display.y, s = f.scale;
        for (int k = 0; k < 3; ++k) {
            const ImVec2 p(f.hud.x * H, (f.hud.y + k * f.hud.spacing) * H);
            draw->AddCircle(p, 7 * s, Col(Gold, 0.9f), 0, 2 * s);
            char label[16]; std::snprintf(label, sizeof(label), "%d", k + 1);
            TextCentered(draw, fonts_.bold, 13 * s, ImVec2(p.x + 16 * s, p.y), Col(Gold, 0.95f), label);
        }
    }
}

void Renderer::DrawItem(ImDrawList* d, const Frame& f, const WheelItem& item, ImVec2 c, float size, float alpha, float hover, bool large) {
    if (!item.used) return;
    if (!item.phrase.empty()) {
        if (large) { DrawPhraseIcon(d, c, size, Col(Gold, alpha)); return; }
        DrawPhraseIcon(d, ImVec2(c.x, c.y - size * 0.32f), size * 0.36f, Col(Gold, alpha * (0.65f + 0.35f * hover)));
        const float fs = std::max(12.0f, 15.0f * f.scale);
        const auto lines = BalancedWrap(fonts_.regular, fs, ShowPhrase(item.phrase), size * 1.45f, 2);
        float y = c.y + size * 0.12f - (static_cast<float>(lines.size()) - 1) * fs * 0.58f;
        const ImU32 color = Mix(Text.r, Text.g, Text.b, 255, 226, 166, hover, alpha * (0.85f + 0.15f * hover));
        for (const auto& line : lines) { TextCentered(d, fonts_.regular, fs, ImVec2(c.x, y), color, line.c_str()); y += fs * 1.16f; }
        return;
    }
    if (item.sticker) {
        const StickerRef ref = f.lookup ? f.lookup(item.hash) : StickerRef{};
        DrawSticker(d, ref, c, size, alpha, f.nowMs, size * 0.08f);
        if (!item.label.empty() && !large)
            TextCentered(d, fonts_.regular, std::max(11.0f, 12.5f * f.scale), ImVec2(c.x, c.y + size * 0.5f + 9 * f.scale), Col(Text, alpha * (0.75f + 0.25f * hover)), item.label.c_str());
    } else {
        const float icon = large ? size : size * 0.78f;
        const ImU32 color = Mix(Text.r, Text.g, Text.b, 255, 226, 166, hover, alpha);
        DrawGestureIcon(d, item.gesture, ImVec2(c.x, c.y - (large ? 0 : size * 0.14f)), icon, color, f.nowMs / 1000.0f, large ? 1.0f : hover);
        if (!large) TextCentered(d, fonts_.regular, std::max(12.0f, 15.0f * f.scale), ImVec2(c.x, c.y + size * 0.42f), Col(Text, alpha * (0.8f + 0.2f * hover)), GestureLabel(item.gesture));
    }
}

void Renderer::DrawWheel(ImDrawList* d, const Frame& f, float dt) {
    const input::WheelState* w = f.wheel;
    if (!w || !f.pages || f.pages->empty()) return;
    const bool open = w->open;
    if (open && !wasOpen_) { openedAt_ = f.nowMs; shownPage_ = previousPage_ = w->page; pageSwitchAt_ = 0; pointerX_ = pointerY_ = 0; for (auto& h : hoverAnim_) h = 0; }
    if (!open && wasOpen_) closedAt_ = f.nowMs;
    wasOpen_ = open;
    const float pOpen = (f.nowMs - openedAt_) / 200.0f, pClose = (f.nowMs - closedAt_) / 150.0f;
    if (!open && pClose >= 1) return;
    const float alpha = open ? Clamp01(pOpen * 1.7f) : 1 - EaseInCubic(pClose);
    const float grow = open ? 0.86f + 0.14f * EaseOutBack(pOpen, 2.0f) : 1 - 0.07f * EaseOutCubic(pClose);
    const float s = f.scale;
    const ImVec2 c = f.wheelCenter.x >= 0 ? f.wheelCenter : ImVec2(f.display.x * 0.5f, f.display.y * 0.5f);
    const float R0 = WheelInnerRadius * s * grow, R1 = WheelOuterRadius * s * grow, RI = 166 * s * grow, gap = 5 * s;
    if (w->page != shownPage_) { previousPage_ = shownPage_; shownPage_ = w->page; pageSwitchAt_ = f.nowMs; pageDirection_ = w->lastPageDirection ? w->lastPageDirection : 1; }
    const float pSwitch = pageSwitchAt_ ? Clamp01((f.nowMs - pageSwitchAt_) / 220.0f) : 1.0f;
    const auto& pages = *f.pages;
    const int page = std::clamp(shownPage_, 0, static_cast<int>(pages.size()) - 1);
    const WheelPage& current = pages[static_cast<std::size_t>(page)];
    const int hover = open ? w->hover : (sentPage_ == page && f.nowMs - sentAt_ < 400 ? sentSlot_ : -1);
    for (int i = 0; i < input::Slots; ++i) hoverAnim_[i] = Approach(hoverAnim_[i], i == hover ? 1.0f : 0.0f, dt, 16.0f);
    pointerX_ = Approach(pointerX_, w->px, dt, 30.0f); pointerY_ = Approach(pointerY_, w->py, dt, 30.0f);

    // Backdrop: soft vignette that focuses the wheel without hiding the game.
    if (!f.editor) {
        d->AddRectFilled(ImVec2(0, 0), f.display, Col(Ink, 0.28f * alpha));
        Glow(d, c, R1 * 0.9f, R1 * 1.75f, Ink, 0.55f * alpha);
    }

    // Decorative rings.
    d->AddCircle(c, R1 + 9 * s, Col(Gold, 0.16f * alpha), 128, 1.2f * s);
    d->AddCircle(c, R0 - 8 * s, Col(Gold, 0.12f * alpha), 96, 1.0f * s);

    const float step = 2 * Pi / input::Slots;
    for (int i = 0; i < input::Slots; ++i) {
        const float h = hoverAnim_[i];
        const bool used = current.items[static_cast<std::size_t>(i)].used;
        const float a0 = -Pi * 0.5f + (i - 0.5f) * step, a1 = a0 + step;
        const float out = R1 + 12 * s * h;
        const float fill = current.settings ? 0.4f : used ? 1.0f : 0.6f;
        const ImU32 inner = Mix(Panel.r, Panel.g, Panel.b, 70, 56, 33, h, 0.94f * alpha * fill);
        const ImU32 outer = Mix(PanelHi.r, PanelHi.g, PanelHi.b, GoldDeep.r, GoldDeep.g, GoldDeep.b, h, 0.96f * alpha * fill);
        if (h > 0.02f) {
            Sector(d, c, out, out + 26 * s, a0, a1, Col(Gold, 0.30f * h * alpha), Col(Gold, 0), gap);
            Sector(d, c, R0 - 4 * s, R0 + 2 * s, a0, a1, Col(Gold, 0.0f), Col(Gold, 0.35f * h * alpha), gap);
        }
        Sector(d, c, R0, out, a0, a1, inner, outer, gap);
        SectorOutline(d, c, R0, out, a0, a1, Col(Gold, (0.10f + 0.55f * h) * alpha * fill), (1.0f + 1.2f * h) * s, gap);
        if (h > 0.02f) Arc(d, c, out - 1.5f * s, a0 + gap / out, a1 - gap / out, Col(Gold, 0.95f * h * alpha), 3.0f * s);
        // Sent feedback: brief bright flash on the chosen sector while closing.
        if (!open && i == sentSlot_ && sentPage_ == page && f.nowMs - sentAt_ < 300)
            Sector(d, c, R0, out, a0, a1, Col(Gold, 0.35f * (1 - (f.nowMs - sentAt_) / 300.0f)), Col(Gold, 0.15f), gap);
    }

    // Items, with a staggered pop on open and a rotate/fade between pages.
    auto drawPage = [&](const WheelPage& pg, float rotation, float pageAlpha) {
        for (int i = 0; i < input::Slots; ++i) {
            const auto& item = pg.items[static_cast<std::size_t>(i)];
            if (!item.used) continue;
            const float pop = open ? EaseOutBack((f.nowMs - openedAt_ - i * 18.0f) / 240.0f, 2.2f) : 1.0f;
            if (pop <= 0.001f) continue;
            const float h = hoverAnim_[i];
            const float angle = -Pi * 0.5f + i * step + rotation;
            const float r = RI + 8 * s * h;
            const ImVec2 p(c.x + std::cos(angle) * r, c.y + std::sin(angle) * r);
            const float size = (item.sticker ? 76.0f : 70.0f) * s * (1 + (item.phrase.empty() ? 0.16f : 0.08f) * h) * pop * grow;
            DrawItem(d, f, item, p, size, alpha * pageAlpha * Clamp01(pop * 1.5f), h, false);
        }
    };
    if (pSwitch < 1 && previousPage_ >= 0 && previousPage_ < static_cast<int>(pages.size()) && previousPage_ != page) {
        const float e = EaseOutCubic(pSwitch);
        drawPage(pages[static_cast<std::size_t>(previousPage_)], -pageDirection_ * 0.5f * e, 1 - e);
        drawPage(current, pageDirection_ * 0.5f * (1 - e), e);
    } else drawPage(current, 0, 1);

    // Center disc with a large animated preview of the hovered item.
    Glow(d, c, 0, R0 - 6 * s, Ink, 0.0f);
    d->AddCircleFilled(c, R0 - 14 * s, Col(Ink, 0.96f * alpha), 96);
    d->AddCircle(c, R0 - 14 * s, Col(Gold, 0.38f * alpha), 96, 1.5f * s);
    if (f.cooldown > 0.001f) Arc(d, c, R0 - 20 * s, -Pi * 0.5f, -Pi * 0.5f + 2 * Pi * f.cooldown, Col(Gold, 0.55f * alpha), 2.5f * s);
    const int shownHover = open ? w->hover : -1;
    if (shownHover >= 0 && current.items[static_cast<std::size_t>(shownHover)].used) {
        const auto& item = current.items[static_cast<std::size_t>(shownHover)];
        const float pulse = 1 + 0.03f * std::sin(f.nowMs / 1000.0f * 5.0f);
        DrawItem(d, f, item, c, (item.sticker ? 112.0f : item.phrase.empty() ? 84.0f : 64.0f) * s * grow * pulse, alpha, 1, true);
        if (f.editor) {
            // The settings panel keeps its own help text under the wheel.
        } else if (!item.phrase.empty()) {
            // The whole phrase under the wheel, as it will appear to the party.
            const auto lines = BalancedWrap(fonts_.bold, 22 * s, ShowPhrase(item.phrase), 520 * s, 2);
            float y = c.y + R1 + 46 * s;
            for (const auto& line : lines) { TextCentered(d, fonts_.bold, 22 * s, ImVec2(c.x, y), Col(Gold, alpha), line.c_str()); y += 27 * s; }
        } else {
            const char* name = item.sticker ? item.label.c_str() : GestureLabel(item.gesture);
            if (*name) TextCentered(d, fonts_.bold, 22 * s, ImVec2(c.x, c.y + R1 + 46 * s), Col(Gold, alpha), name);
        }
    } else if (current.settings) {
        const float pulse = 0.5f + 0.5f * std::sin(f.nowMs / 1000.0f * 3.0f);
        d->AddCircle(c, R0 - 6 * s + 3 * s * pulse, Col(Gold, (0.25f + 0.3f * pulse) * alpha), 96, 2.0f * s);
        Gear(d, ImVec2(c.x, c.y - 12 * s), 30 * s, Col(Gold, 0.95f * alpha), Col(Ink, alpha), f.nowMs / 1000.0f);
        TextCentered(d, fonts_.bold, 17 * s, ImVec2(c.x, c.y + 34 * s), Col(Text, alpha), T("表情轮盘设置"));
    } else {
        TextCentered(d, fonts_.bold, 21 * s, ImVec2(c.x, c.y - 9 * s), Col(Text, alpha), current.title.c_str());
        if (f.selectHint && *f.selectHint) TextCentered(d, fonts_.regular, 14 * s, ImVec2(c.x, c.y + 17 * s), Col(Muted, alpha), f.selectHint);
    }
    // Direction cue on the inner rim.
    const float plen = std::sqrt(pointerX_ * pointerX_ + pointerY_ * pointerY_);
    if (open && plen > 8) {
        const float a = std::atan2(pointerY_, pointerX_), rr = R0 - 8 * s, k = 7 * s;
        const ImVec2 tip(c.x + std::cos(a) * (rr + k), c.y + std::sin(a) * (rr + k));
        const ImVec2 n(-std::sin(a), std::cos(a)), b(c.x + std::cos(a) * (rr - k * 0.4f), c.y + std::sin(a) * (rr - k * 0.4f));
        d->AddTriangleFilled(tip, ImVec2(b.x + n.x * k, b.y + n.y * k), ImVec2(b.x - n.x * k, b.y - n.y * k), Col(Gold, alpha * Clamp01(plen / input::SelectRadius)));
    }

    // Page tabs above the wheel.
    if (pages.size() > 1 && !f.editor) {
        const float y = c.y - R1 - 44 * s, gapX = 14 * s, fs = 16 * s;
        float total = 0;
        for (const auto& pg : pages) total += TextSize(fonts_.bold, fs, pg.title.c_str()).x + 28 * s;
        total += gapX * (pages.size() - 1);
        float x = c.x - total * 0.5f;
        for (std::size_t i = 0; i < pages.size(); ++i) {
            const float tw = TextSize(fonts_.bold, fs, pages[i].title.c_str()).x + 28 * s;
            const bool active = static_cast<int>(i) == page;
            const ImVec2 a(x, y - 15 * s), b(x + tw, y + 15 * s);
            d->AddRectFilled(a, b, active ? Col(GoldDeep, 0.85f * alpha) : Col(Panel, 0.78f * alpha), 15 * s);
            d->AddRect(a, b, Col(Gold, (active ? 0.9f : 0.22f) * alpha), 15 * s, 0, 1.2f * s);
            TextCentered(d, fonts_.bold, fs, ImVec2(x + tw * 0.5f, y), active ? Col(Text, alpha) : Col(Muted, alpha), pages[i].title.c_str());
            x += tw + gapX;
        }
        if (f.pageHint && *f.pageHint) TextCentered(d, fonts_.bold, 15 * s, ImVec2(c.x, y - 33 * s), Col(Gold, 0.9f * alpha), f.pageHint);
    }
    const char* action = current.settings ? f.settingsHint : f.actionHint;
    if (!f.editor && action && *action) TextCentered(d, fonts_.regular, 15 * s, ImVec2(c.x, c.y + R1 + 82 * s), current.settings ? Col(Gold, 0.95f * alpha) : Col(Muted, 0.9f * alpha), action);
}

void Renderer::DrawPopups(ImDrawList* d, const Frame& f, float dt) {
    const float s = f.scale, H = f.display.y;
    // Merge incoming popup list into animation records.
    if (f.popups) for (const auto& p : *f.popups) {
        if (f.nowMs >= p.expiresAtMs) continue;
        PopupAnim* found = nullptr;
        for (auto& a : popups_) if (a.memberId == p.memberId && !a.leaving) {
            if (a.serial != p.serial) { a.leaving = true; a.endMs = std::min(a.endMs, f.nowMs); }
            else found = &a;
        }
        if (!found) { PopupAnim a; a.memberId = p.memberId; a.serial = p.serial; a.startMs = f.nowMs; a.endMs = p.expiresAtMs; a.data = p; popups_.push_back(a); }
        else { found->endMs = p.expiresAtMs; found->data = p; }
    }
    // Popups that disappeared from the source list (member left) end now.
    for (auto& a : popups_) if (!a.leaving) {
        bool present = false;
        if (f.popups) for (const auto& p : *f.popups) if (p.memberId == a.memberId && p.serial == a.serial && f.nowMs < p.expiresAtMs) present = true;
        if (!present) { a.leaving = true; a.endMs = std::min(a.endMs, f.nowMs); }
    }
    popups_.erase(std::remove_if(popups_.begin(), popups_.end(), [&](const PopupAnim& a) { return f.nowMs > a.endMs + 320; }), popups_.end());

    struct Layout {
        PopupAnim* a; const Member* m; bool head; ImVec2 pivot, p0, p1; float k, alpha, age; StickerRef ref; const char* gestureName; float pad, tail;
        std::vector<std::string> lines; // chat text, wrapped in local units
    };
    constexpr float TextSize18 = 18, TextLine = 23, TextPad = 13, TextWidth = 300;
    std::vector<Layout> layouts;
    for (auto& a : popups_) {
        const Member* m = nullptr;
        if (f.members) for (const auto& x : *f.members) if (x.id == a.memberId) m = &x;
        // Anchor: above the head when visible, else the teammate's HUD row (top-left).
        bool head = false; ImVec2 target;
        if (m && m->headVisible) { head = true; target = ImVec2(m->headX, m->headY); }
        else if (m && m->local) { head = true; target = ImVec2(f.display.x * 0.5f, f.display.y * 0.62f); }
        else { const int slot = m && m->hudSlot >= 0 ? m->hudSlot : 0; target = ImVec2(f.hud.x * H, (f.hud.y + slot * f.hud.spacing) * H); }
        if (!a.placed) { a.x = target.x; a.y = target.y; a.placed = true; a.head = head; }
        else if (a.head != head) { a.head = head; a.x = Approach(a.x, target.x, dt, 10); a.y = Approach(a.y, target.y, dt, 10); }
        else { a.x = Approach(a.x, target.x, dt, 28); a.y = Approach(a.y, target.y, dt, 28); }
        const float age = static_cast<float>(f.nowMs - a.startMs);
        const float leave = f.nowMs > a.endMs ? Clamp01((f.nowMs - a.endMs) / 300.0f) : 0.0f;
        const float grow = Spring(age / 520.0f) * (1 - 0.3f * EaseInCubic(leave));
        const float alpha = Clamp01(age / 110.0f) * (1 - leave);
        if (alpha <= 0.003f || grow <= 0.003f) continue;
        const float bob = std::sin(age / 1700.0f * 2 * Pi) * 2.5f * s * Clamp01((age - 400) / 300.0f);
        const ImVec2 pivot(a.x, a.y - 14 * s * EaseOutCubic(leave) + bob);
        const bool sticker = a.data.hasSticker;
        const StickerRef ref = sticker && f.lookup ? f.lookup(a.data.sticker) : StickerRef{};
        const char* gestureName = a.data.gesture >= 0 ? GestureLabel(a.data.gesture) : nullptr;
        // Card layout in unscaled local units relative to the pivot (tail tip).
        const float pad = 9, content = 112, tail = 11;
        float cw, ch;
        std::vector<std::string> lines;
        if (!a.data.text.empty()) {
            lines = BalancedWrap(fonts_.regular, TextSize18, ShowPhrase(a.data.text), TextWidth, 3);
            float widest = 0; for (const auto& line : lines) widest = std::max(widest, TextSize(fonts_.regular, TextSize18, line.c_str()).x);
            cw = std::max(64.0f, widest + TextPad * 2); ch = static_cast<float>(lines.size()) * TextLine + TextPad * 2 - 4;
        } else if (sticker) {
            float aspect = 1;
            if (ref.state == StickerState::Ready && ref.texture.height) aspect = static_cast<float>(ref.texture.width) / ref.texture.height;
            cw = (aspect >= 1 ? content : content * aspect) + pad * 2; ch = (aspect >= 1 ? content / aspect : content) + pad * 2;
            cw = std::max(cw, 72.0f); ch = std::max(ch, 72.0f);
        } else {
            const float tw = TextSize(fonts_.bold, 18, gestureName ? gestureName : "").x;
            cw = 48 + tw + pad * 2 + 6; ch = 58;
        }
        ImVec2 local0, local1;   // card rect relative to pivot
        if (head) { local0 = ImVec2(-cw * 0.5f, -tail - ch); local1 = ImVec2(cw * 0.5f, -tail); }
        else { local0 = ImVec2(tail + 4, -ch * 0.5f); local1 = ImVec2(tail + 4 + cw, ch * 0.5f); }
        const float k = s * grow * (head ? 1.0f : lines.empty() ? 0.7f : 0.85f);
        ImVec2 p0(pivot.x + local0.x * k, pivot.y + local0.y * k), p1(pivot.x + local1.x * k, pivot.y + local1.y * k);
        // Keep the card on screen; the tail stays at the anchor.
        const float margin = 8 * s;
        float sx = 0, sy = 0;
        if (p0.x < margin) sx = margin - p0.x;
        if (p1.x > f.display.x - margin) sx = f.display.x - margin - p1.x;
        if (p0.y < margin) sy = margin - p0.y;
        if (p1.y > f.display.y - margin) sy = f.display.y - margin - p1.y;
        p0.x += sx; p1.x += sx; p0.y += sy; p1.y += sy;
        layouts.push_back({&a, m, head, pivot, p0, p1, k, alpha, age, ref, gestureName, pad, tail, std::move(lines)});
    }
    // Party-list cards share a narrow column: push overlapping ones apart
    // (their tails keep pointing at their own row).
    std::vector<Layout*> column;
    for (auto& l : layouts) if (!l.head) column.push_back(&l);
    std::sort(column.begin(), column.end(), [](const Layout* x, const Layout* y) { return x->pivot.y < y->pivot.y; });
    for (std::size_t i = 1; i < column.size(); ++i) {
        const float minimum = column[i - 1]->p1.y + 6 * s;
        if (column[i]->p0.y < minimum) { const float shift = minimum - column[i]->p0.y; column[i]->p0.y += shift; column[i]->p1.y += shift; }
    }
    for (const auto& l : layouts) {
        const ImVec2 p0 = l.p0, p1 = l.p1, pivot = l.pivot; const float k = l.k, alpha = l.alpha, pad = l.pad, tail = l.tail;
        const float round = 14 * k;
        // A teammate's bubble can be pointed at (Frame::pointing) while it is not leaving.
        const bool pickable = l.a->data.remote && l.m && !l.m->local && !l.a->leaving;
        const bool lit = pickable && (Pointed(f, p0, p1) || Picked(l.m->id));
        if (pickable) hits_.push_back({l.m->id, l.m->name, p0, p1, true});
        Shadow(d, p0, p1, round, alpha, 10 * k);
        d->AddRectFilled(p0, p1, Col(Ink, 0.90f * alpha), round);
        // Subtle top sheen.
        d->AddRectFilledMultiColor(ImVec2(p0.x + round * 0.5f, p0.y + 1), ImVec2(p1.x - round * 0.5f, p0.y + (p1.y - p0.y) * 0.45f),
            Col(PanelHi, 0.55f * alpha), Col(PanelHi, 0.55f * alpha), Col(PanelHi, 0), Col(PanelHi, 0));
        d->AddRect(p0, p1, Col(Gold, (lit ? 1.0f : 0.55f) * alpha), round, 0, (lit ? 2.6f : 1.5f) * k);
        // Tail.
        if (l.head) {
            const float tx = std::clamp(pivot.x, p0.x + round + 6 * k, p1.x - round - 6 * k);
            d->AddTriangleFilled(ImVec2(tx - 9 * k, p1.y - 1), ImVec2(tx + 9 * k, p1.y - 1), ImVec2(tx, p1.y + tail * k), Col(Ink, 0.90f * alpha));
            d->AddLine(ImVec2(tx - 9 * k, p1.y), ImVec2(tx, p1.y + tail * k), Col(Gold, 0.55f * alpha), 1.5f * k);
            d->AddLine(ImVec2(tx + 9 * k, p1.y), ImVec2(tx, p1.y + tail * k), Col(Gold, 0.55f * alpha), 1.5f * k);
        } else {
            const float ty = std::clamp(pivot.y, p0.y + round + 6 * k, p1.y - round - 6 * k);
            const ImVec2 tip(p0.x - tail * k, std::clamp(pivot.y, p0.y - tail * k, p1.y + tail * k));
            d->AddTriangleFilled(ImVec2(p0.x + 1, ty - 9 * k), ImVec2(p0.x + 1, ty + 9 * k), tip, Col(Ink, 0.90f * alpha));
            d->AddLine(ImVec2(p0.x, ty - 9 * k), tip, Col(Gold, 0.55f * alpha), 1.5f * k);
            d->AddLine(ImVec2(p0.x, ty + 9 * k), tip, Col(Gold, 0.55f * alpha), 1.5f * k);
        }
        const ImVec2 mid((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        if (!l.lines.empty()) {
            float y = p0.y + (TextPad - 2) * k;
            for (const auto& line : l.lines) {
                // A single short line is centred; wrapped text reads from the left.
                const float x = l.lines.size() == 1 ? mid.x - TextSize(fonts_.regular, TextSize18 * k, line.c_str()).x * 0.5f : p0.x + TextPad * k;
                d->AddText(fonts_.regular, TextSize18 * k, ImVec2(std::floor(x), std::floor(y)), Col(Text, alpha), line.c_str());
                y += TextLine * k;
            }
        } else if (l.a->data.hasSticker) {
            const float inner = std::min(p1.x - p0.x, p1.y - p0.y) - pad * 2 * k;
            const float box = std::max(p1.x - p0.x, p1.y - p0.y) - pad * 2 * k;
            DrawSticker(d, l.ref, mid, l.ref.state == StickerState::Ready ? box : inner, alpha, f.nowMs - l.a->startMs, 8 * k);
        } else {
            DrawGestureIcon(d, l.a->data.gesture, ImVec2(p0.x + (pad + 22) * k, mid.y), 40 * k, Col(Gold, alpha), l.age / 1000.0f, 1.0f);
            d->AddText(fonts_.bold, 18 * k, ImVec2(p0.x + (pad + 48) * k, mid.y - 12 * k), Col(Text, alpha), l.gestureName ? l.gestureName : "");
        }
        // Name chip over head bubbles (party-list cards already sit next to the name).
        if (l.head && l.m && !l.m->local && !l.m->name.empty()) {
            const float fs = 14.5f * k;
            const ImVec2 ts = TextSize(fonts_.bold, fs, l.m->name.c_str());
            const ImVec2 chip0(p0.x + 6 * k, p0.y - ts.y - 6 * k);
            d->AddRectFilled(ImVec2(chip0.x - 7 * k, chip0.y - 2 * k), ImVec2(chip0.x + ts.x + 7 * k, chip0.y + ts.y + 3 * k), Col(GoldDeep, 0.92f * alpha), 8 * k);
            d->AddText(fonts_.bold, fs, chip0, Col(Text, alpha), l.m->name.c_str());
        }
    }
}

void Renderer::DrawChatLog(ImDrawList* d, const Frame& f, float dt) {
    chatPanel_ = Approach(chatPanel_, f.chatExpanded ? 1.0f : 0.0f, dt, 14.0f);
    chatUntil_ = 0;
    if (!f.chat || f.chat->empty()) return;
    const float s = f.scale, fs = 17 * s, lineH = std::floor(fs * 1.34f), pad = 9 * s, noteFs = 14 * s;
    const float width = ChatWidth(f.display, s) - pad * 2;
    const ImVec2 anchor = ChatAnchor(f.display, s);
    struct Row { const ChatLine* line; std::string label; float labelW; std::vector<std::string> wrapped; std::string note; float alpha; };
    std::vector<Row> rows;
    for (auto it = f.chat->rbegin(); it != f.chat->rend() && rows.size() < ChatLogLines; ++it) {
        const U64 age = f.nowMs >= it->atMs ? f.nowMs - it->atMs : 0;
        chatUntil_ = std::max(chatUntil_, it->atMs + ChatLineMs);
        float a = age < ChatLineMs ? Clamp01(age / 160.0f) * Clamp01((ChatLineMs - age) / 1000.0f) : 0.0f;
        a = std::max(a, chatPanel_);
        if (a <= 0.01f) { if (!f.chatExpanded) break; continue; }
        Row r; r.line = &*it; r.alpha = a;
        if (!it->system) r.label = (it->name.empty() ? std::string(it->local ? T("我") : T("队友")) : it->name) + T("：");
        r.labelW = r.label.empty() ? 0 : TextSize(fonts_.bold, fs, r.label.c_str()).x;
        // The name takes the start of the first line; wrapped lines run under it.
        r.wrapped = WrapText(fonts_.regular, fs, it->text, width, 3, width - r.labelW);
        if (it->local && it->missed) r.note = std::to_string(it->missed) + T(" 位队友没收到（对方没开表情轮盘或版本较旧）");
        rows.push_back(std::move(r));
    }
    if (rows.empty()) return;
    // Newest at the bottom, just above the typing box.
    float bottom = anchor.y - 8 * s;
    for (const auto& r : rows) {
        const float h = static_cast<float>(r.wrapped.size()) * lineH + (r.note.empty() ? 0 : noteFs * 1.3f);
        const float top = bottom - h - pad;
        float widest = 0;
        for (std::size_t i = 0; i < r.wrapped.size(); ++i) widest = std::max(widest, TextSize(fonts_.regular, fs, r.wrapped[i].c_str()).x + (i == 0 ? r.labelW : 0));
        if (!r.note.empty()) widest = std::max(widest, TextSize(fonts_.regular, noteFs, r.note.c_str()).x);
        const ImVec2 a(anchor.x, top), b(anchor.x + widest + pad * 2, bottom);
        const bool pickable = !r.line->local && !r.line->system && r.line->memberId != 0;
        const bool lit = pickable && (Pointed(f, a, b) || Picked(r.line->memberId));
        if (pickable) hits_.push_back({r.line->memberId, r.line->name, a, b, false});
        d->AddRectFilled(a, b, lit ? Col(PanelHi, 0.95f * r.alpha) : Col(Ink, (0.52f + 0.2f * chatPanel_) * r.alpha), 8 * s);
        if (lit) d->AddRect(a, b, Col(Gold, 0.85f * r.alpha), 8 * s, 0, 1.4f * s);
        if (r.line->local) d->AddRectFilled(a, ImVec2(a.x + 3 * s, b.y), Col(GoldDeep, 0.9f * r.alpha), 8 * s, ImDrawFlags_RoundCornersLeft);
        float y = top + pad * 0.5f + (lineH - fs) * 0.5f;
        for (std::size_t i = 0; i < r.wrapped.size(); ++i) {
            float x = a.x + pad;
            if (i == 0 && !r.label.empty()) {
                const ImU32 nameColor = r.line->local ? Rgba(214, 190, 146, r.alpha) : Col(Gold, r.alpha);
                d->AddText(fonts_.bold, fs, ImVec2(x, y + 1 * s), Col(Ink, 0.7f * r.alpha), r.label.c_str());
                d->AddText(fonts_.bold, fs, ImVec2(x, y), nameColor, r.label.c_str());
                x += r.labelW;
            }
            const ImU32 color = r.line->system ? Col(Muted, r.alpha) : Col(Text, r.alpha);
            d->AddText(fonts_.regular, fs, ImVec2(x, y + 1 * s), Col(Ink, 0.7f * r.alpha), r.wrapped[i].c_str());
            d->AddText(fonts_.regular, fs, ImVec2(x, y), color, r.wrapped[i].c_str());
            y += lineH;
        }
        if (!r.note.empty()) d->AddText(fonts_.regular, noteFs, ImVec2(a.x + pad, y - (lineH - fs) * 0.5f), Rgba(220, 140, 110, r.alpha), r.note.c_str());
        bottom = top - 4 * s;
    }
}

namespace {
int ChatTextCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCharFilter)
        return data->EventChar < 0x20 || !chat::AllowedCodepoint(static_cast<char32_t>(data->EventChar)) ? 1 : 0;
    if (data->EventFlag == ImGuiInputTextFlags_CallbackEdit) {
        // Keep within the character limit (the buffer already caps the bytes).
        std::size_t at = 0, count = 0; const std::size_t size = static_cast<std::size_t>(data->BufTextLen);
        while (at < size && count < chat::MaximumCodepoints) { char32_t c = 0; const std::size_t n = chat::NextCodepoint(data->Buf + at, size - at, c); at += n ? n : 1; ++count; }
        if (at < size) data->DeleteChars(static_cast<int>(at), static_cast<int>(size - at));
    }
    return 0;
}
}
ChatInputResult ChatInput::Draw(ImVec2 display, float s, U64 now, bool escape, const char* composition, const char* hint) {
    ChatInputResult r;
    if (!Visible(now)) return r;
    const float appear = open_ ? EaseOutCubic((now - openedAt_) / 140.0f) : 1 - Clamp01((now - closedAt_) / 160.0f);
    const float alpha = Clamp01(appear);
    const ImVec2 anchor = ChatAnchor(display, s);
    const float w = ChatWidth(display, s), h = 44 * s;
    const ImVec2 p0(anchor.x, anchor.y + 8 * s * (1 - appear)), p1(p0.x + w, p0.y + h);
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    ImFont* regular = fonts_.regular ? fonts_.regular : ImGui::GetFont(); ImFont* bold = fonts_.bold ? fonts_.bold : regular;
    Shadow(bg, p0, p1, 12 * s, alpha, 10 * s);
    bg->AddRectFilled(p0, p1, Col(Ink, 0.93f * alpha), 12 * s);
    bg->AddRectFilledMultiColor(ImVec2(p0.x + 6 * s, p0.y + 1), ImVec2(p1.x - 6 * s, p0.y + h * 0.45f), Col(PanelHi, 0.5f * alpha), Col(PanelHi, 0.5f * alpha), Col(PanelHi, 0), Col(PanelHi, 0));
    bg->AddRect(p0, p1, Col(Gold, 0.7f * alpha), 12 * s, 0, 1.5f * s);
    // "队伍" chip: who receives the line.
    const char* chip = T("队伍"); const float chipFs = 15 * s; const ImVec2 cs = TextSize(bold, chipFs, chip);
    const ImVec2 c0(p0.x + 8 * s, p0.y + (h - cs.y) * 0.5f - 3 * s), c1(c0.x + cs.x + 16 * s, c0.y + cs.y + 6 * s);
    bg->AddRectFilled(c0, c1, Col(GoldDeep, 0.92f * alpha), 7 * s);
    bg->AddText(bold, chipFs, ImVec2(c0.x + 8 * s, c0.y + 3 * s), Col(Text, alpha), chip);
    const std::size_t used = chat::Codepoints(buffer_, std::strlen(buffer_));
    char counter[16]; std::snprintf(counter, sizeof(counter), "%zu/%zu", used, chat::MaximumCodepoints);
    const float counterFs = 13 * s; const ImVec2 counterSize = TextSize(regular, counterFs, counter);
    bg->AddText(regular, counterFs, ImVec2(p1.x - counterSize.x - 12 * s, p0.y + (h - counterSize.y) * 0.5f), used >= chat::MaximumCodepoints ? Rgba(220, 140, 110, alpha) : Col(Muted, 0.85f * alpha), counter);
    const float textX = c1.x + 8 * s, textW = p1.x - counterSize.x - 20 * s - textX, fs = 19 * s;
    if (!open_) {
        // Closing: the last text fades with the box.
        bg->AddText(regular, fs, ImVec2(textX + 4 * s, p0.y + (h - fs) * 0.5f - 1 * s), Col(Text, 0.8f * alpha), buffer_);
        return r;
    }
    ImGui::SetNextWindowPos(ImVec2(textX, p0.y));
    ImGui::SetNextWindowSize(ImVec2(textW, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4 * s, std::floor((h - fs) * 0.5f) - 1 * s));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, Col(Text, 1));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, Col(GoldDeep, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_InputTextCursor, Col(Gold, 1));
    ImGui::Begin("##ew_chat_input", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImGui::PushFont(regular, fs);
    if (focus_ > 0) { ImGui::SetKeyboardFocusHere(); --focus_; }
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputText("##ew_chat_text", buffer_, chat::MaximumTextBytes + 1,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackCharFilter | ImGuiInputTextFlags_CallbackEdit, ChatTextCallback);
    const ImVec2 itemMin = ImGui::GetItemRectMin(), itemMax = ImGui::GetItemRectMax();
    const float typed = TextSize(regular, fs, buffer_).x;
    const float caretX = std::min(itemMin.x + 4 * s + typed, itemMax.x - 4 * s);
    caret = ImVec2(caretX, itemMax.y);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float textY = itemMin.y + std::floor((h - fs) * 0.5f) - 1 * s;
    if (composition && *composition) {
        // IME text still being composed: gold, underlined, at the end of the line.
        const ImVec2 size = TextSize(regular, fs, composition);
        d->AddText(regular, fs, ImVec2(caretX + 2 * s, textY), Col(Gold, 1), composition);
        d->AddLine(ImVec2(caretX + 2 * s, textY + fs + 2 * s), ImVec2(caretX + 2 * s + size.x, textY + fs + 2 * s), Col(Gold, 0.8f), 1.2f * s);
    } else if (!buffer_[0] && hint && *hint) d->AddText(regular, fs * 0.84f, ImVec2(itemMin.x + 6 * s, textY + fs * 0.08f), Col(Muted, 0.9f), hint);
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(3);
    if (enter) {
        r.text = chat::Clean(buffer_, std::strlen(buffer_));
        if (r.text.empty()) r.cancelled = true; else r.submitted = true; // Enter on an empty box just closes it
    } else if (escape) r.cancelled = true;
    return r;
}

void DrawImeCandidates(ImDrawList* d, ImVec2 display, float s, const Fonts& fonts, ImVec2 caret, float lineHeight,
    const std::vector<std::string>& items, int selected) {
    if (items.empty()) return;
    ImFont* font = fonts.regular ? fonts.regular : ImGui::GetFont();
    const float fs = 19 * s, numFs = 13 * s, pad = 8 * s, gap = 4 * s, itemPad = 7 * s, h = fs + 2 * pad;
    std::vector<float> widths(items.size());
    float w = pad * 2 - gap;
    for (std::size_t i = 0; i < items.size(); ++i) {
        char num[4]; std::snprintf(num, sizeof(num), "%zu", (i + 1) % 10);
        widths[i] = TextSize(font, numFs, num).x + 4 * s + TextSize(font, fs, items[i].c_str()).x + itemPad * 2;
        w += widths[i] + gap;
    }
    ImVec2 p0(std::clamp(caret.x - pad, 8 * s, std::max(8 * s, display.x - w - 8 * s)), caret.y + 6 * s);
    if (p0.y + h > display.y - 8 * s) p0.y = caret.y - lineHeight - h - 6 * s;
    const ImVec2 p1(p0.x + w, p0.y + h);
    Shadow(d, p0, p1, 8 * s, 1, 8 * s);
    d->AddRectFilled(p0, p1, Col(Ink, 0.95f), 8 * s);
    d->AddRect(p0, p1, Col(Gold, 0.55f), 8 * s, 0, 1.2f * s);
    float x = p0.x + pad;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const bool on = static_cast<int>(i) == selected;
        if (on) d->AddRectFilled(ImVec2(x, p0.y + 4 * s), ImVec2(x + widths[i], p1.y - 4 * s), Col(GoldDeep, 0.9f), 5 * s);
        char num[4]; std::snprintf(num, sizeof(num), "%zu", (i + 1) % 10);
        const float nx = x + itemPad;
        d->AddText(font, numFs, ImVec2(nx, p0.y + pad + (fs - numFs) * 0.6f), on ? Col(Text, 0.85f) : Col(Muted, 0.85f), num);
        d->AddText(font, fs, ImVec2(nx + TextSize(font, numFs, num).x + 4 * s, p0.y + pad), on ? Col(Text, 1) : Col(Text, 0.92f), items[i].c_str());
        x += widths[i] + gap;
    }
}

void Renderer::DrawToast(ImDrawList* d, const Frame& f) {
    if (toast_.empty() || f.nowMs < toastAt_) return;
    const float age = static_cast<float>(f.nowMs - toastAt_);
    if (age > 2600) return;
    const float alpha = Clamp01(age / 140.0f) * (1 - Clamp01((age - 2200) / 400.0f));
    const float s = f.scale, fs = 17 * s;
    const ImVec2 ts = TextSize(fonts_.regular, fs, toast_.c_str());
    const float y = f.display.y * 0.80f - 8 * s * (1 - EaseOutCubic(age / 220.0f));
    const ImVec2 a(f.display.x * 0.5f - ts.x * 0.5f - 22 * s, y - 20 * s), b(f.display.x * 0.5f + ts.x * 0.5f + 22 * s, y + 20 * s);
    Shadow(d, a, b, 20 * s, alpha, 8 * s);
    d->AddRectFilled(a, b, Col(Ink, 0.9f * alpha), 20 * s);
    d->AddRect(a, b, toastWarning_ ? Rgba(220, 120, 96, 0.7f * alpha) : Col(Gold, 0.5f * alpha), 20 * s, 0, 1.3f * s);
    TextCentered(d, fonts_.regular, fs, ImVec2(f.display.x * 0.5f, y), Col(Text, alpha), toast_.c_str());
}

// ---- 指着屏蔽: the pointer menu ---------------------------------------------------
bool Renderer::Pointed(const Frame& f, ImVec2 a, ImVec2 b) const noexcept {
    if (!f.pointing) return false;
    const ImVec2 p = f.pointer;
    if (menu_.open && p.x >= menu_.p0.x && p.x <= menu_.p1.x && p.y >= menu_.p0.y && p.y <= menu_.p1.y) return false;
    return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y;
}
bool Renderer::HitCenter(U64 memberId, bool bubble, ImVec2& out) const noexcept {
    for (const auto& h : hits_) if (h.memberId == memberId && h.bubble == bubble) { out = ImVec2((h.a.x + h.b.x) * 0.5f, (h.a.y + h.b.y) * 0.5f); return true; }
    return false;
}
bool Renderer::MenuRowCenter(int row, ImVec2& out) const noexcept {
    if (!menu_.open || row < 0 || row > 1) return false;
    out = ImVec2((menu_.p0.x + menu_.p1.x) * 0.5f, menu_.rowTop + (row + 0.5f) * menu_.rowH);
    return true;
}
bool Renderer::TakeMuteChange(MuteChange& out) {
    if (changes_.empty()) return false;
    out = std::move(changes_.front());
    changes_.erase(changes_.begin());
    return true;
}
// A click on a teammate's line or bubble opens his menu at the pointer; a click on a row switches it (the owner
// saves the change, the next frame's Frame::muted shows it); a click anywhere else closes the menu.
void Renderer::DrawMuteMenu(ImDrawList* d, const Frame& f) {
    if (!f.pointing) return;
    const ImVec2 p = f.pointer;
    const auto inside = [&](ImVec2 a, ImVec2 b) { return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y; };
    std::uint8_t shown = menu_.open && f.muted ? f.muted(menu_.memberId) : 0;
    if (f.click) {
        if (menu_.open && inside(menu_.p0, menu_.p1)) {
            const int row = p.y >= menu_.rowTop && menu_.rowH > 0 ? static_cast<int>((p.y - menu_.rowTop) / menu_.rowH) : -1;
            if (row == 0 || row == 1) {
                shown = static_cast<std::uint8_t>(shown ^ (row == 0 ? MuteChat : MuteEmote));
                changes_.push_back({menu_.memberId, menu_.name, shown});
            }
        } else {
            const PointHit* hit = nullptr;
            for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) if (inside(it->a, it->b)) { hit = &*it; break; }
            if (hit) {
                menu_ = {}; menu_.open = true; menu_.memberId = hit->memberId; menu_.name = hit->name; menu_.at = p; menu_.openedAt = f.nowMs;
                shown = f.muted ? f.muted(hit->memberId) : 0;
            } else menu_.open = false;
        }
    }
    if (!menu_.open) return;
    const float s = f.scale, pad = 12 * s, nameFs = 16 * s, fs = 17 * s, rowH = 34 * s, box = 16 * s, gap = 10 * s, margin = 8 * s;
    const char* labels[2] = {T("屏蔽发言"), T("屏蔽表情")};
    const std::string name = menu_.name.empty() ? std::string(T("队友")) : menu_.name;
    float w = TextSize(fonts_.bold, nameFs, name.c_str()).x;
    for (const char* label : labels) w = std::max(w, box + gap + TextSize(fonts_.regular, fs, label).x);
    w = std::max(w + pad * 2, 168 * s);
    const float headH = nameFs + pad * 1.4f, h = headH + rowH * 2 + pad * 0.5f;
    // Right of the pointer, or left of it near the right edge; always on screen.
    ImVec2 p0(menu_.at.x + 10 * s, menu_.at.y - 8 * s);
    if (p0.x + w > f.display.x - margin) p0.x = menu_.at.x - 10 * s - w;
    p0.x = std::max(margin, p0.x);
    p0.y = std::clamp(p0.y, margin, std::max(margin, f.display.y - margin - h));
    const ImVec2 p1(p0.x + w, p0.y + h);
    menu_.p0 = p0; menu_.p1 = p1; menu_.rowTop = p0.y + headH; menu_.rowH = rowH;
    const float alpha = Clamp01((f.nowMs - menu_.openedAt) / 90.0f);
    Shadow(d, p0, p1, 10 * s, alpha, 10 * s);
    d->AddRectFilled(p0, p1, Col(Ink, 0.96f * alpha), 10 * s);
    d->AddRect(p0, p1, Col(Gold, 0.6f * alpha), 10 * s, 0, 1.3f * s);
    d->AddText(fonts_.bold, nameFs, ImVec2(p0.x + pad, p0.y + pad * 0.7f), Col(Gold, alpha), name.c_str());
    d->AddLine(ImVec2(p0.x + pad * 0.6f, menu_.rowTop - 1), ImVec2(p1.x - pad * 0.6f, menu_.rowTop - 1), Col(Gold, 0.25f * alpha), 1.0f * s);
    for (int i = 0; i < 2; ++i) {
        const ImVec2 r0(p0.x + 4 * s, menu_.rowTop + i * rowH), r1(p1.x - 4 * s, menu_.rowTop + (i + 1) * rowH);
        if (inside(r0, r1)) d->AddRectFilled(r0, r1, Col(GoldDeep, 0.45f * alpha), 6 * s);
        const bool on = (shown & (i == 0 ? MuteChat : MuteEmote)) != 0;
        const float mid = (r0.y + r1.y) * 0.5f;
        const ImVec2 b0(p0.x + pad, mid - box * 0.5f), b1(b0.x + box, b0.y + box);
        if (on) {
            d->AddRectFilled(b0, b1, Col(Gold, alpha), 3 * s);
            const ImVec2 tick[3] = {ImVec2(b0.x + box * 0.22f, b0.y + box * 0.52f), ImVec2(b0.x + box * 0.42f, b0.y + box * 0.72f), ImVec2(b0.x + box * 0.78f, b0.y + box * 0.30f)};
            d->AddPolyline(tick, 3, Col(Ink, alpha), ImDrawFlags_None, 2.0f * s);
        } else d->AddRect(b0, b1, Col(Gold, 0.75f * alpha), 3 * s, 0, 1.4f * s);
        d->AddText(fonts_.regular, fs, ImVec2(b1.x + gap, mid - fs * 0.5f - 1 * s), Col(Text, alpha), labels[i]);
    }
}

// ---- 出击 screen entry ----------------------------------------------------------
namespace {
// Native tab bar, 1080p UI px (measured on a 1440x810 frame of 2.7.x): F1 box centre (101,187), tab icons at
// x 210 / 327 (117 apart), F2 box x 530..579, bar lines at y 151 / 221, the current tab's name above its icon.
constexpr float kEntryX = 443, kEntryY = 187, kEntryHalfW = 36, kEntryHalfH = 32, kBarBottom = 221, kNameMid = 144;
constexpr float kSlotX = 445, kSlotHalfW = 37;   // the gfx slot: third icon box 408..482 (native boxes 172 / 290)
struct UiSpace {
    float s = 1; ImVec2 off{};
    explicit UiSpace(ImVec2 display) noexcept : s(std::min(display.x / 1920.0f, display.y / 1080.0f)), off((display.x - 1920 * s) * 0.5f, (display.y - 1080 * s) * 0.5f) {}
    ImVec2 P(float x, float y) const noexcept { return ImVec2(off.x + x * s, off.y + y * s); }
};
ImU32 Mix(const int a[3], const int b[3], float t, float alpha) noexcept {
    auto c = [&](int i) { return static_cast<int>(std::lround(a[i] + (b[i] - a[i]) * t)); };
    return IM_COL32(c(0), c(1), c(2), static_cast<int>(std::lround(255 * std::clamp(alpha, 0.0f, 1.0f))));
}
}
bool SortieEntryHit(ImVec2 display, ImVec2 point, bool nativeSlot) noexcept {
    const UiSpace u(display);
    const float x = nativeSlot ? kSlotX : kEntryX, half = nativeSlot ? kSlotHalfW : kEntryHalfW;
    const ImVec2 a = u.P(x - half, kEntryY - kEntryHalfH), b = u.P(x + half, kEntryY + kEntryHalfH);
    return point.x >= a.x && point.x < b.x && point.y >= a.y && point.y < b.y;
}
void DrawSortieEntry(ImDrawList* d, ImVec2 display, const Fonts& fonts, const SortieEntryLook& look) {
    const float alpha = std::clamp(look.appear, 0.0f, 1.0f), hover = std::clamp(look.hover, 0.0f, 1.0f);
    if (alpha <= 0.0f) return;
    const UiSpace u(display); const float s = u.s;
    const ImVec2 c = u.P(kEntryX, kEntryY);
    // Native colours: unselected icon, selected icon, tab name, key box fill and rim.
    static const int idle[3] = {135, 148, 168}, lit[3] = {226, 230, 240}, name[3] = {186, 199, 232}, keyFill[3] = {28, 42, 64}, keyRim[3] = {174, 181, 198};
    if (hover > 0.0f) {
        for (int i = 0; i < 7; ++i) d->AddCircleFilled(c, (34.0f - i * 4.0f) * s, IM_COL32(150, 172, 225, static_cast<int>(10 * hover * alpha)), 40);
        // The bar's lower line brightens under it, fading out both ways.
        const float y = u.P(0, kBarBottom).y, h = std::max(1.0f, 1.5f * s), w = 52 * s;
        const ImU32 clear = IM_COL32(200, 214, 245, 0), bright = IM_COL32(200, 214, 245, static_cast<int>(190 * hover * alpha));
        d->AddRectFilledMultiColor(ImVec2(c.x - w, y - h * 0.5f), ImVec2(c.x, y + h * 0.5f), clear, bright, bright, clear);
        d->AddRectFilledMultiColor(ImVec2(c.x, y - h * 0.5f), ImVec2(c.x + w, y + h * 0.5f), bright, clear, clear, bright);
    }
    // Two busts, the front one cut out of the back one by a dark rim (the native glyphs are flat fills).
    const ImU32 front = Mix(idle, lit, hover, alpha), back = Mix(idle, lit, hover, 0.78f * alpha), rim = IM_COL32(14, 16, 22, static_cast<int>(200 * alpha));
    auto at = [&](float x, float y) { return ImVec2(c.x + x * s, c.y + y * s); };
    d->AddCircleFilled(at(8, -10), 6.0f * s, back, 24);
    d->AddRectFilled(at(-1, 0), at(17, 14), back, 8.5f * s, ImDrawFlags_RoundCornersTop);
    const float g = 1.8f;
    d->AddCircleFilled(at(-5, -6), (7.6f + g) * s, rim, 24);
    d->AddRectFilled(at(-19 - g, 4 - g), at(9 + g, 18), rim, (10 + g) * s, ImDrawFlags_RoundCornersTop);
    d->AddCircleFilled(at(-5, -6), 7.6f * s, front, 24);
    d->AddRectFilled(at(-19, 4), at(9, 18), front, 10 * s, ImDrawFlags_RoundCornersTop);
    ImFont* const font = fonts.serif != nullptr ? fonts.serif : fonts.regular;
    if (hover <= 0.0f || font == nullptr) return;
    // Name above the icon, where the bar names its current tab, and the key right of it. ImGui sizes are line heights:
    // Noto Serif SC's line is 1.45 em, so 33 px gives the native label's ~22.7 px characters. The name is centred on the
    // icon alone: with the key in the middle too, 「联机大厅」 would touch 「匹配设定」 when that tab is current.
    const float a = alpha * hover, fs = 33 * s, boxH = 26 * s, padX = 8 * s, gap = 10 * s;
    const ImVec2 nameSize = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, look.label);
    const float mid = u.P(0, kNameMid).y, left = c.x - nameSize.x * 0.5f;
    d->AddText(font, fs, ImVec2(left, mid - nameSize.y * 0.5f), Mix(name, name, 0, a), look.label);
    if (look.key == nullptr || look.key[0] == '\0') return;
    // Key names in plain ASCII (F3) take the serif too, as the native F1 / F2 boxes; others (localised names) the UI font.
    bool ascii = true;
    for (const char* k = look.key; *k; ++k) ascii = ascii && static_cast<unsigned char>(*k) < 0x80;
    ImFont* const keyFont = ascii ? font : fonts.regular != nullptr ? fonts.regular : font;
    const float ks = (ascii ? 19 : 15) * s;
    const ImVec2 keySize = keyFont->CalcTextSizeA(ks, FLT_MAX, 0.0f, look.key);
    const ImVec2 b0(left + nameSize.x + gap, mid - boxH * 0.5f), b1(b0.x + keySize.x + padX * 2, mid + boxH * 0.5f);
    d->AddRectFilled(b0, b1, Mix(keyFill, keyFill, 0, 0.92f * a), 2.5f * s);
    d->AddRect(b0, b1, Mix(keyRim, keyRim, 0, a), 2.5f * s, 0, std::max(1.0f, 1.2f * s));
    d->AddText(keyFont, ks, ImVec2(b0.x + padX, mid - keySize.y * 0.5f), Mix(keyRim, keyRim, 0, a), look.key);
}
}
