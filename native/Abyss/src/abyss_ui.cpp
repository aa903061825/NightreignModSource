#include <windows.h>
#include "abyss_ui.h"
#include "v65_authored_data.h"
#include "abyss_rank.h"
#include "gfx_dx12.h"
#include "ui_text_scale.h"
#include "imgui_internal.h"
#include "abyss_i18n.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

const char* const kModeName[kModeCount] = {"永夜"};
const char* const kModeLatin[kModeCount] = {"INTO ETERNAL NIGHT"};
const char* const kModeGo[kModeCount] = {"踏入永夜"};

constexpr float kW = 1920, kH = 1080;
// list / detail layout (virtual px)
constexpr float kListX = 110, kListW = 900;
constexpr float kTabY = 178, kTabH = 44, kTabW = 200, kTabGap = 8;
constexpr float kRowTop = 242, kRowBottom = 840;
constexpr float kDescY = 854;
constexpr float kBtnY = 918, kBtnH = 58;
constexpr float kDetX = 1060, kDetY = 168, kDetW = 750, kDetH = kBtnY + kBtnH - kDetY;

// palette (Nightreign menus: bone-white text, pale gold labels, cold blue accents)
constexpr ImU32 C_TEXT = IM_COL32(228, 222, 206, 255);
constexpr ImU32 C_DIM = IM_COL32(150, 146, 136, 255);
constexpr ImU32 C_GOLD = IM_COL32(204, 182, 128, 255);
constexpr ImU32 C_BLUE = IM_COL32(150, 186, 240, 255);
constexpr ImU32 C_COST = IM_COL32(214, 128, 112, 255);
constexpr ImU32 C_ABYSS = IM_COL32(176, 142, 255, 255);
constexpr ImU32 C_FINAL = IM_COL32(232, 92, 78, 255);

ImU32 Alpha(ImU32 c, float a) {
    a = std::clamp(a, 0.f, 1.f);
    return (c & 0x00FFFFFF) | ((ImU32)(((c >> 24) & 0xFF) * a) << 24);
}
ImU32 Tint(int r, int g, int b, float a) { return IM_COL32(r, g, b, (int)(std::clamp(a, 0.f, 1.f) * 255)); }
float Ease(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }

// --- tiny draw helpers bound to the current frame ---
struct Ctx {
    ImDrawList* dl;
    const SpriteBank* sp;
    ImVec2 off;
    float s;
    ImVec2 P(float x, float y) const { return {off.x + x * s, off.y + y * s}; }
};
Ctx g;

void Img(const char* name, float x, float y, float w, float h, ImU32 col,
         ImVec2 uv0 = {0, 0}, ImVec2 uv1 = {1, 1}) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    g.dl->AddImage(t.tex, g.P(x, y), g.P(x + w, y + h), uv0, uv1, col);
}

// Horizontal 3-slice: caps keep their aspect (scaled to the target height), middle stretches.
// inner = sprite-pixel rect that maps onto (x,y,w,h); the parts outside it (glow) overhang.
void Img3H(const char* name, float x, float y, float w, float h, ImU32 col,
           float ix0, float iy0, float ix1, float iy1, float capL, float capR) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    float k = h / (iy1 - iy0);
    float X0 = x - ix0 * k, Y0 = y - iy0 * k, Y1 = y + h + (t.h - iy1) * k;
    float X3 = x + w + (t.w - ix1) * k;
    float X1 = X0 + capL * k, X2 = X3 - capR * k;
    float u1 = capL / t.w, u2 = 1 - capR / t.w;
    g.dl->AddImage(t.tex, g.P(X0, Y0), g.P(X1, Y1), {0, 0}, {u1, 1}, col);
    g.dl->AddImage(t.tex, g.P(X1, Y0), g.P(X2, Y1), {u1, 0}, {u2, 1}, col);
    g.dl->AddImage(t.tex, g.P(X2, Y0), g.P(X3, Y1), {u2, 0}, {1, 1}, col);
}

// 9-slice with border `b` sprite px drawn at scale `k`.
void Img9(const char* name, float x, float y, float w, float h, ImU32 col, float b, float k) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    float xs[4] = {x, x + b * k, x + w - b * k, x + w};
    float ys[4] = {y, y + b * k, y + h - b * k, y + h};
    float us[4] = {0, b / t.w, 1 - b / t.w, 1};
    float vs[4] = {0, b / t.h, 1 - b / t.h, 1};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
            g.dl->AddImage(t.tex, g.P(xs[i], ys[j]), g.P(xs[i + 1], ys[j + 1]), {us[i], vs[j]}, {us[i + 1], vs[j + 1]}, col);
}

void ImgCentered(const char* name, float cx, float cy, float scale, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    float w = t.w * scale, h = t.h * scale;
    Img(name, cx - w / 2, cy - h / 2, w, h, col);
}

// UTF-8 aware line breaking (CJK can break anywhere; keep closing punctuation off line starts).
//  i18n: a run of letters / digits stays whole (English wraps at spaces, as ui_draw.h); WrapRaw: the text as given,
// Wrap: looked up first (abyss_i18n.h).
std::vector<std::string> WrapRaw(ImFont* f, float px, const char* text, float maxW) {
    px *= uitext::scale;   // 字号: measured as TextRaw draws it
    std::vector<std::string> lines;
    std::string cur;
    float curW = 0;
    const char* p = text;
    bool wrapped = false;
    while (*p) {
        if (*p == '\n') { lines.push_back(cur); cur.clear(); curW = 0; wrapped = false; ++p; continue; }
        if (*p == ' ' && cur.empty() && wrapped) { ++p; continue; }
        unsigned c = 0;
        int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        if (c < 0x80 && c != ' ') { n = 0; while (p[n] && p[n] != ' ' && p[n] != '\n' && (unsigned char)p[n] < 0x80) ++n; }
        std::string ch(p, n);
        float cw = f->CalcTextSizeA(px, FLT_MAX, 0, ch.c_str()).x;
        bool closing = ch == "，" || ch == "。" || ch == "、" || ch == "；" || ch == "：" || ch == "！" || ch == "？" || ch == "」" || ch == "』" || ch == "）" ||
                       ch == "ー" || ch == "ッ" || ch == "ャ" || ch == "ュ" || ch == "ョ" || ch == "っ" || ch == "ゃ" || ch == "ゅ" || ch == "ょ" || ch == "…";
        if (curW + cw > maxW && !cur.empty() && !closing) {
            lines.push_back(cur); cur.clear(); curW = 0; wrapped = true;
            if (ch == " ") { p += n; continue; }
        }
        cur += ch;
        curW += cw;
        p += n;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
std::vector<std::string> Wrap(ImFont* f, float px, const char* text, float maxW) {
    const std::string shown = abyss_i18n::Tr(text);
    return WrapRaw(f, px, shown.c_str(), maxW);
}

// align: 0 left, 0.5 center, 1 right. Returns height used. TextDraw: the text as given; TextRaw: looked up first.
float TextDraw(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
               float lineGap = 1.45f, bool shadow = true) {
    std::vector<std::string> lines = wrapW > 0 ? WrapRaw(f, px, str, wrapW) : std::vector<std::string>{str};
    const float gp = px * uitext::scale, sz = gp * g.s;   // 字号: the glyphs grow, the line advance stays px
    float yy = y;
    for (auto& l : lines) {
        float w = f->CalcTextSizeA(gp, FLT_MAX, 0, l.c_str()).x;
        float xx = x - w * align;
        ImVec2 p = g.P(xx, yy);
        if (shadow) g.dl->AddText(f, sz, {p.x + 1.5f * g.s, p.y + 2 * g.s}, Alpha(IM_COL32(0, 0, 0, 200), ((col >> 24) & 0xFF) / 255.f), l.c_str());
        g.dl->AddText(f, sz, p, col, l.c_str());
        yy += px * lineGap;
    }
    return yy - y;
}
float TextRaw(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
              float lineGap = 1.45f, bool shadow = true) {
    const std::string shown = abyss_i18n::Tr(str);
    return TextDraw(f, px, x, y, col, shown.c_str(), align, wrapW, lineGap, shadow);
}

// Nothing the player has to read is drawn below this size (virtual 1080p px); at a 900p window
// it is still ~17 physical px. Letter-spaced captions keep their size.
constexpr float kMinReadablePx = 20;
float Text(ImFont* f, float px, float x, float y, ImU32 col, const char* str, float align = 0, float wrapW = 0,
           float lineGap = 1.45f, bool shadow = true) {
    return TextRaw(f, std::max(px, kMinReadablePx), x, y, col, str, align, wrapW, lineGap, shadow);
}
float TextWRaw(ImFont* f, float px, const char* s) { return f->CalcTextSizeA(px * uitext::scale, FLT_MAX, 0, s).x; }
float TextW(ImFont* f, float px, const char* s) { const std::string shown = abyss_i18n::Tr(s); return TextWRaw(f, std::max(px, kMinReadablePx), shown.c_str()); }

// Letter-spaced caption (UTF-8 aware).
void Spaced(ImFont* f, float px, float x, float y, ImU32 col, const char* s, float spacing, float align = 0) {
    const std::string shown = abyss_i18n::Tr(s); if (shown != s && abyss_i18n::Plain(shown)) spacing *= .25f; s = shown.c_str();   // translated Latin: words, not letters
    std::vector<std::string> chars;
    for (const char* p = s; *p;) {
        unsigned c;
        int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        chars.emplace_back(p, n);
        p += n;
    }
    float total = 0;
    for (auto& c : chars) total += TextWRaw(f, px, c.c_str()) + spacing;
    float xx = x - (total - spacing) * align;
    for (auto& c : chars) {
        TextDraw(f, px, xx, y, col, c.c_str(), 0, 0, 1, false);
        xx += TextWRaw(f, px, c.c_str()) + spacing;
    }
}

bool Hit(ImVec2 m, float x, float y, float w, float h) { return m.x >= x && m.x < x + w && m.y >= y && m.y < y + h; }

// Text vertically centred on `cy`. ImGui's font size is the full line height (ascent+descent), so the CJK glyph
// centre sits ~0.54 x size below the draw origin  .
float TextMid(ImFont* f, float px, float x, float cy, ImU32 col, const char* str, float align = 0) {
    px = std::max(px, kMinReadablePx);
    return Text(f, px, x, cy - px * uitext::scale * 0.54f, col, str, align);
}
// Shrink a value's font only when it would not fit `maxW`.
float FitPx(ImFont* f, float px, const char* s, float maxW) {
    while (px > kMinReadablePx && TextW(f, px, s) > maxW) px -= 1;
    return px;
}

// One category page: rows share the viewport; sparse pages get roomier rows, a page that cannot fit scrolls.
struct PageLayout { float pitch = 60, gap = 8, rowH = 52, contentH = 0, maxScroll = 0; };
PageLayout MakeLayout(int n) {
    PageLayout L;
    const float avail = kRowBottom - kRowTop;
    if (n > 0) L.pitch = std::clamp(std::floor(avail / n), 60.f, 108.f);
    L.gap = L.pitch >= 90 ? 12.f : 8.f;
    L.rowH = L.pitch - L.gap;
    L.contentH = n > 0 ? n * L.pitch - L.gap : 0;
    L.maxScroll = std::max(0.f, L.contentH - avail);
    return L;
}
int PosIn(const std::vector<int>& v, int idx) {
    for (size_t k = 0; k < v.size(); ++k) if (v[k] == idx) return int(k);
    return -1;
}
constexpr int kTabs = 3;  // 敌人 / 玩家 / 预设 (keep in sync with the array sizes in abyss_ui.h)
int PageOf(int option) { return std::clamp(int(abyss::kOptions[option].category), 0, kTabs - 1); }
bool IsSwitch(const abyss::Option& o) { return o.cap == 1 && o.boostCap == 0; }
// one cell per layer up to 10 layers, otherwise one cell per 5 layers
int CellsOf(int cap) { return std::min(10,std::max(1,cap)); }

// Direction colours: boosting = cold teal (good), weakening = amber -> red (cost), one-way enemy bars = indigo -> violet -> orchid.
struct Rgb { float r, g, b; };
Rgb Mix(Rgb a, Rgb b, float t) { t = std::clamp(t, 0.f, 1.f); return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
ImU32 Col(Rgb c, float a) { return IM_COL32(int(c.r), int(c.g), int(c.b), int(std::clamp(a, 0.f, 1.f) * 255)); }
// = ui_draw.h AbyssLevelRgb: 深渊's level colour, 永夜's indigo -> violet -> orchid up to 深渊 10, then to red by 16
Rgb AbyssLevelRgb(int level) {
    constexpr Rgb e0{94, 86, 208}, e1{160, 120, 246}, e2{234, 140, 208};
    const float t = std::min(1.f, level / 10.f);
    const Rgb e = t < .5f ? Mix(e0, e1, t * 2) : Mix(e1, e2, (t - .5f) * 2);
    return Mix(e, {236, 78, 72}, std::clamp((level - 10) / 6.f, 0.f, 1.f));
}
constexpr Rgb kBoostIn{58, 168, 158}, kBoostOut{150, 236, 216};
constexpr Rgb kWeakIn{228, 176, 98}, kWeakOut{214, 100, 92};
constexpr Rgb kEnemy0{94, 86, 208}, kEnemy1{160, 120, 246}, kEnemy2{234, 140, 208};
constexpr ImU32 C_BOOST = IM_COL32(130, 228, 206, 255);   // text colour of the boosting side (weakening uses C_COST)
Rgb BoostAt(float t) { return Mix(kBoostIn, kBoostOut, t); }
Rgb WeakAt(float t) { return Mix(kWeakIn, kWeakOut, t); }
Rgb EnemyAt(float t) { return t < .5f ? Mix(kEnemy0, kEnemy1, t * 2) : Mix(kEnemy1, kEnemy2, (t - .5f) * 2); }

// One bar cell. The gradient runs across the whole bar (t0..t1 is this cell's slice); a partial fill grows from
// the left edge (growRight) or from the right edge (growing leftwards, used by the boost half).
void GradCell(float x, float y, float w, float h, float frac, bool growRight, float t0, float t1, Rgb (*at)(float), float a) {
    g.dl->AddRectFilled(g.P(x, y), g.P(x + w, y + h), Tint(49, 47, 68, .92f * a));
    if (frac <= 0) return;
    const float fw = w * frac, tm = t0 + (t1 - t0) * frac;
    const ImU32 cIn = Col(at(t0), a), cOut = Col(at(tm), a);
    if (growRight) g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + fw, y + h), cIn, cOut, cOut, cIn);
    else g.dl->AddRectFilledMultiColor(g.P(x + w - fw, y), g.P(x + w, y + h), cOut, cIn, cIn, cOut);
}

// 漫步永夜 emblem (assets/src/abyss_icon_art.webp: thorned iron ring, shadow wolf, the sword over the
// abyss) with a slow cold-blue pulse behind it so the dark iron reads on dark menus. `r` = half-size.
// The overlay has no mipmaps, so the sprite closest to the on-screen size is used.
// Soft radial glow: stacked translucent discs, densest at the centre.
void Glow(float cx, float cy, float r, int cr, int cg, int cb, float a) {
    constexpr int kSteps = 12;
    for (int i = 0; i < kSteps; ++i) {
        float k = 1 - i / (float)kSteps;
        g.dl->AddCircleFilled(g.P(cx, cy), r * k * g.s, Tint(cr, cg, cb, a / kSteps), 64);
    }
}

// 永夜等级 icon (tier 0..8 = Ⅰ..Ⅸ, 9 = 永夜漫步者), centred, `size` = sprite square in virtual px.
// art (224 canvas centred on 256 / 96 px copies); the small copies serve on-screen sizes up to ~100 px.
// `shade` < 255 dims the art (a lost run).
void LevelIcon(int tier, float cx, float cy, float size, float a, int shade = 255) {
    bool compact = size * g.s <= 100;  // 150 px pages use the full art, not the 96 px copy stretched
    char name[24];
    if (tier >= abyss_rank::kWalkerTier) sprintf_s(name, "RANK_ETERNAL_X");
    else sprintf_s(name, compact ? "RANK_%d_S" : "RANK_%d", std::clamp(tier, 0, 8) + 1);
    Img(name, cx - size / 2, cy - size / 2, size, size, Tint(shade, shade, shade, a));
}

// "永夜Ⅲ" / "永夜漫步者"
std::string TierLabel(int tier) {
    if (tier >= abyss_rank::kWalkerTier) return "永夜漫步者";
    return std::string("永夜") + abyss_rank::LevelNumeral(tier);
}

void Emblem(float cx, float cy, float r, uint32_t unused, float time, float a) {
    (void)unused;
    float pulse = 0.5f + 0.5f * sinf(time * 1.6f);
    Glow(cx, cy, r * 1.05f, 50, 70, 200, (0.45f + 0.25f * pulse) * a);
    Glow(cx, cy, r * 0.55f, 110, 130, 255, (0.25f + 0.20f * pulse) * a);
    float size = r * 2, px = size * g.s;
    const char* name = px <= 160 ? "ABYSS_ICON_S" : px <= 400 ? "ABYSS_ICON_M" : "ABYSS_ICON";
    if (!g.sp->Get(name)) name = "ABYSS_ICON";
    Img(name, cx - r, cy - r, size, size, Tint(255, 255, 255, a));
}

}  // namespace

// ============================================================ state
void AbyssUI::Init(const SpriteBank* sprites, ImFont* body, ImFont* bold, const std::wstring& iniPath) {
    sp_ = sprites;
    body_ = body;
    bold_ = bold;
    ini_ = iniPath;
    Load();
}

void AbyssUI::Emit(AbyssUiCue cue) { if (onCue) onCue(cue); }

void AbyssUI::StartNativeDeparture() {
    departing_=true;departT_=0;departLife_=departHold_=0;departFrozen_=false;departHoldForHandoff_=partyHold_=false;
    Emit(AbyssUiCue::Departure);
}
bool AbyssUI::StartNativeDeparture(uint64_t eventId) {
    if(eventId==0||eventId==lastDepartureEvent_)return false;
    lastDepartureEvent_=eventId;StartNativeDeparture();return true;
}

void AbyssUI::ShowResult(const RankResult& r) {
    result_=r;resultT_=0;resultLife_=0;resultOn_=true;page_=r;havePage_=true;
    if(r.settled && r.victory) {
        Emit(AbyssUiCue::Points);
        if(abyss_rank::Tier(r.after,r.walkerAfter)>abyss_rank::Tier(r.before,r.walkerBefore))
            Emit(AbyssUiCue::RankUp);
    }
}
bool AbyssUI::ShowResultOnce(uint64_t eventId,const RankResult& r) {
    if(eventId==0||eventId==lastResultEvent_)return false;
    lastResultEvent_=eventId;ShowResult(r);return true;
}


void AbyssUI::Load() {
    LoadPresets();
    if(client)return; // remote choices are never written into the local preference file

    if (ini_.empty()) return;
    // Layout 2 = 18 two-way options. Older files kept other player options at the same keys; keep only the enemy rows.
    const bool twoWay=GetPrivateProfileIntW(L"EldenNRAbyss",L"Layout",1,ini_.c_str())==2;
    for (size_t i=0;i<abyss::kOptionCount;++i) {
        if(!twoWay&&abyss::kOptions[i].category!=abyss::Category::Enemy){layers[i]=0;continue;}
        wchar_t key[32],value[32]; swprintf_s(key,L"Layer%zu",i);
        GetPrivateProfileStringW(L"EldenNRAbyss",key,L"0",value,32,ini_.c_str());   // read as text: boost layers are negative
        layers[i]=int8_t(std::clamp(_wtoi(value),abyss::MinLayer(i),abyss::MaxLayer(i)));
    }
}

void AbyssUI::LoadPresets() {
    presets_={};
    if(ini_.empty())return;
    for(int s=0;s<kPresetCount;++s){
        wchar_t section[40],saved[32];swprintf_s(section,L"EldenNRAbyssPreset%d",s+1);
        GetPrivateProfileStringW(section,L"Saved",L"",saved,32,ini_.c_str());
        for(const wchar_t* c=saved;*c;++c)presets_[s].saved+=*c<128?char(*c):'?';
        for(size_t i=0;i<abyss::kOptionCount;++i){
            wchar_t key[32],value[32];swprintf_s(key,L"Layer%zu",i);
            GetPrivateProfileStringW(section,key,L"0",value,32,ini_.c_str());
            presets_[s].layers[i]=int8_t(std::clamp(_wtoi(value),abyss::MinLayer(i),abyss::MaxLayer(i)));
        }
    }
}

void AbyssUI::UsePreset(int s,bool save) {
    if(s<0||s>=kPresetCount)return;
    auto notice=[&](const char* text,AbyssUiCue cue){presetNotice_[s]=text;presetFlash_[s]=1.6f;Emit(cue);};
    if(client){notice("由房主设置",AbyssUiCue::LayerLimit);return;}
    if(!save){
        if(!presets_[s].Present()){Emit(AbyssUiCue::LayerLimit);return;}
        for(int i=0;i<kOptionCount;++i)if(layers[i]!=presets_[s].layers[i])fx_[i]=0;
        layers=presets_[s].layers;layerRepeat_.Reset();
        notice("已读取",AbyssUiCue::Confirm);return;
    }
    if(ini_.empty()){notice("保存失败",AbyssUiCue::LayerLimit);return;}
    wchar_t section[40],stamp[32];swprintf_s(section,L"EldenNRAbyssPreset%d",s+1);
    SYSTEMTIME now{};GetLocalTime(&now);
    swprintf_s(stamp,L"%04u-%02u-%02u %02u:%02u",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute);
    // One section write replaces the whole slot, with Saved marking even an all-zero preset as occupied.
    std::wstring block;
    for(size_t i=0;i<abyss::kOptionCount;++i){
        wchar_t entry[64];swprintf_s(entry,L"Layer%zu=%d",i,int(layers[i]));
        block+=entry;block.push_back(L'\0');
    }
    block+=L"Saved=";block+=stamp;block.push_back(L'\0');block.push_back(L'\0');
    if(!WritePrivateProfileSectionW(section,block.c_str(),ini_.c_str())){notice("保存失败",AbyssUiCue::LayerLimit);return;}
    presets_[s].layers=layers;presets_[s].saved.clear();
    for(const wchar_t* p=stamp;*p;++p)presets_[s].saved.push_back(static_cast<char>(*p));
    notice("已保存",AbyssUiCue::Confirm);
}

void AbyssUI::Save() {
    if(client)return; // remote choices are never written into the local preference file

    if (ini_.empty()) return;
    for (size_t i=0;i<abyss::kOptionCount;++i) {
        wchar_t key[32],value[16];swprintf_s(key,L"Layer%zu",i);swprintf_s(value,L"%d",int(layers[i]));
        WritePrivateProfileStringW(L"EldenNRAbyss",key,value,ini_.c_str());
    }
    WritePrivateProfileStringW(L"EldenNRAbyss",L"Layout",L"2",ini_.c_str());
}

void AbyssUI::Open(int) {
    if (visible_&&!closing_) return;
    handoff_=partyWait_=false;handoffGeneration_=pendingHandoffGeneration_=0;leaveT_=0;
    Emit(AbyssUiCue::PanelOpen);
    departOnCommit_=true;Load();visible_=true;closing_=false;curse={};
    if (openT_<=0) {time_=0;focusY_=-1;}
    presetFlash_={};presetNotice_={};
    dialog_=false;dialogPressed_=false;dialogT_=0;commitFailT_=0;commitFailure_.clear();layerRepeat_.Reset();
    for (int i=0;i<kOptionCount;++i){shown_[i]=float(layers[i]);flashT_[i]=99;}   // no fill animation on open
    partyFx_={};bubbles_.clear();hostMarkY_=-1;   // the room as it is now; only later changes animate
    UpdateAnim(0);
    tabX_=tabFrom_=kListX+tab_*(kTabW+kTabGap);tabT_=tabFade_=1;
}

void AbyssUI::Close() { if(!closing_)Emit(AbyssUiCue::PanelClose); closing_ = true; }

void AbyssUI::AdoptCommit(const abyss_curse::Spec& spec) {
    curse=spec;visible_=closing_=dialog_=false;openT_=dialogT_=0;leaveT_=0;departOnCommit_=true;
    committed_=true;handoff_=deferCommitVeil;
    handoffGeneration_=handoff_?pendingHandoffGeneration_:0;
    pendingHandoffGeneration_=0;
    if(commitVeil){StartNativeDeparture();departHoldForHandoff_=handoff_;}
    if(handoff_&&!commitVeil){partyWait_=true;partyWaitT_=0;}
}

void AbyssUI::Adjust(int i,int delta) {
    if (i<0||i>=kOptionCount) return;
    const int next=std::clamp(int(layers[i])+delta,abyss::MinLayer(i),abyss::MaxLayer(i));
    if(next!=layers[i]) {
        layers[i]=int8_t(next);fx_[i]=0;
        if(cueClock_-lastLayerCue_>=.11f){Emit(AbyssUiCue::LayerChange);lastLayerCue_=cueClock_;}
    } else if(delta && cueClock_-lastLimitCue_>=.32f) {
        Emit(AbyssUiCue::LayerLimit);lastLimitCue_=cueClock_;
    }
}

// Display order: grouped by category, table order inside a group. Layers are always read/written by table index.
void AbyssUI::BuildTabs() {
    for (auto& p : tabItems_) p.clear();
    for (int i = 0; i < kOptionCount; ++i) tabItems_[PageOf(i)].push_back(i);
    for(int s=0;s<kPresetCount;++s)tabItems_[kPresetTab].push_back(kOptionCount+1+s);
    for (int c = 0; c < kTabs; ++c) tabFocus_[c] = tabItems_[c].empty() ? kOptionCount : tabItems_[c].front();
    tabsReady_ = true;
}

void AbyssUI::SetTab(int p) {
    if (p == tab_ || p < 0 || p >= kTabs) return;
    Emit(AbyssUiCue::PageSwitch);
    if (focus_ != kOptionCount) tabFocus_[tab_] = focus_;
    tabDir_ = p > tab_ ? 1 : -1;
    tabFrom_ = tabX_; tabT_ = 0; tabFade_ = 0;   // plate slides, list fades/slides in
    tab_ = p;
    scroll_ = scrollTarget_ = 0;
    if (focus_ != kOptionCount) focus_ = tabItems_[p].empty() ? kOptionCount : tabFocus_[p];
    focusY_ = -1;
}

// focus value: option table index, or kOptionCount for the 出击 button.
void AbyssUI::DebugSetFocus(int f) {
    if (!tabsReady_) BuildTabs();
    focus_ = std::clamp(f, 0, kOptionCount);
    if (focus_ < kOptionCount) { tab_ = PageOf(focus_); tabFocus_[tab_] = focus_; }
    tabX_ = tabFrom_ = kListX + tab_ * (kTabW + kTabGap); tabT_ = tabFade_ = 1;
    scroll_ = scrollTarget_ = 0;
    focusY_ = -1;
}

void AbyssUI::DebugPresetTab(int slot) {
    if(!tabsReady_)BuildTabs();
    SetTab(kPresetTab);
    focus_=slot>=kPresetCount?kOptionCount:kOptionCount+1+std::clamp(slot,0,kPresetCount-1);
    if(focus_!=kOptionCount)tabFocus_[kPresetTab]=focus_;
    tabX_=tabFrom_=kListX+kPresetTab*(kTabW+kTabGap);tabT_=tabFade_=1;focusY_=-1;
}

// Displayed layer value chases the target (dt based, so held keys and +-5 never queue); a boost->weaken sweep passes through 0.
void AbyssUI::UpdateAnim(float dt) {
    const float k = 1 - std::exp(-dt * 18.f);
    for (int i = 0; i < kOptionCount; ++i) {
        const float target = float(layers[i]);
        shown_[i] += (target - shown_[i]) * k;
        if (std::abs(target - shown_[i]) < .004f) shown_[i] = target;
        flashT_[i] += dt;
        const float s = shown_[i];
        const int side = s < -.001f ? -1 : s > .001f ? 1 : 0;
        if (side) {
            const auto& o = abyss::kOptions[i];
            const int cap = std::max(1, side < 0 ? int(o.boostCap) : int(o.cap));
            const float per = float(cap) / CellsOf(cap);
            const int full = int(std::floor(std::abs(s) / per + .002f));
            if (side == lastSide_[i] && full > lastFull_[i]) { flashCell_[i] = full - 1; flashSide_[i] = side; flashT_[i] = 0; }
            lastSide_[i] = side; lastFull_[i] = full;
        } else { lastSide_[i] = 0; lastFull_[i] = 0; }
    }
}

// Focus frame: wide caps so the whole end ornament is kept at its own scale instead of being stretched with the middle.
void AbyssUI::Cursor(float x, float y, float w, float h, ImU32 col) {
    const float cap = std::clamp(cursorCap, 20.f, 400.f);
    Img3H("ETERNAL_ROW_CURSOR", x, y, w, h, col, 21, 21, 883, 119, cap, cap);
}

void AbyssUI::BeginCanvas(ImDrawList* dl, ImVec2 screen) {
    dl_ = dl;
    screen_ = screen;
    s_ = std::min(screen.x / kW, screen.y / kH);
    off_ = {(screen.x - kW * s_) * 0.5f, (screen.y - kH * s_) * 0.5f};
    g = {dl, sp_, off_, s_};
    bubbles_.clear();
}

void AbyssUI::Frame(const UiInput& raw,float dt,ImDrawList* dl,ImVec2 screen) {
    UiInput in=raw;
    const bool lock=client;  // guests may browse (focus, tabs) but never edit or depart
    if(lock){dialog_=false;in.left=in.right=in.leftHeld=in.rightHeld=in.coarseLeft=in.coarseRight=in.coarseLeftHeld=in.coarseRightHeld=in.mouseHeld=in.reset=in.commit=in.confirm=false;in.wheel=0;}

    if(!visible_)return;
    if(!tabsReady_)BuildTabs();
    dt=std::min(dt,.1f);dt_=dt;time_+=dt;cueClock_+=dt;commitFailT_=std::max(0.f,commitFailT_-dt);for(float& f:fx_)f+=dt;
    for(float& t:presetFlash_)t=std::max(0.f,t-dt);
    PartyTick(dt);
    tabT_+=dt;tabFade_+=dt;
    openT_=std::clamp(openT_+(closing_?-dt/.22f:dt/.35f),0.f,1.f);
    if(closing_&&openT_<=0){visible_=false;closing_=false;Load();return;}
    dialogT_=std::clamp(dialogT_+(dialog_?dt/.18f:-dt/.15f),0.f,1.f);
    BeginCanvas(dl,screen);
    if(in.mouse.x>=0)mouseV_={(in.mouse.x-off_.x)/s_,(in.mouse.y-off_.y)/s_};
    if(in.up||in.down||in.left||in.right||in.confirm||in.back||in.commit||in.reset||in.coarseLeft||in.coarseRight||in.catPrev||in.catNext||in.second)padHints_=in.padActive;
    else if(in.mouseMoved||in.click||in.wheel)padHints_=false;
    if(in.padActive){padHints_=true;padSony_=in.padSony;}
    if(!closing_){
        if(dialog_){
            const int previousDialogFocus=dialogFocus_;
            if(in.left||in.up)dialogFocus_=0;
            if(in.right||in.down)dialogFocus_=1;
            const bool first=Hit(mouseV_,700,612,240,58),second=Hit(mouseV_,980,612,240,58);
            if(in.mouseMoved){if(first)dialogFocus_=0;if(second)dialogFocus_=1;}
            if(previousDialogFocus!=dialogFocus_)Emit(AbyssUiCue::Navigate);
            if(in.back){dialog_=false;Emit(AbyssUiCue::Cancel);}
            else if(in.confirm||in.commit||(in.click&&(first||second))){
                if(in.click)dialogFocus_=first?0:1;
                if(dialogFocus_==0){
                    Emit(AbyssUiCue::SecondConfirm);
                    dialogPressed_=true;
                    if(onCommit&&!onCommit(layers)){commitFailT_=4;}
                    else{Save();committed_=true;handoff_=deferCommitVeil;
                        handoffGeneration_=handoff_?pendingHandoffGeneration_:0;
                        pendingHandoffGeneration_=0;
                        //「踏入永夜」 starts at this confirmation and holds on night
                        // until the game's own departure screen takes over. With a
                        // party the native screens stay open for the ready check.
                        if(departOnCommit_&&commitVeil){StartNativeDeparture();departHoldForHandoff_=handoff_;}
                        dialog_=false;
                        // Party: the screen stays while teammates receive the
                        // settings, then fades out over the native ready check.
                        if(handoff_&&!commitVeil){partyWait_=true;partyWaitT_=leaveT_=0;visible_=false;}
                        else Close();}
                }
                else {dialog_=false;Emit(AbyssUiCue::Cancel);}
            }
        }else{
            const int cnt=kOptionCount;
            const int previousFocus=focus_;
            if(focus_<cnt)tab_=PageOf(focus_);
            // ---- category tabs: Z/C, PageUp/PageDown, LT/RT, or click a tab
            const int step=int(in.catNext)-int(in.catPrev);
            if(step)SetTab((tab_+kTabs+(step>0?1:-1))%kTabs);
            if(in.click)for(int c=0;c<kTabs;++c)if(Hit(mouseV_,kListX+c*(kTabW+kTabGap),kTabY,kTabW,kTabH))SetTab(c);
            const auto& list=tabItems_[tab_];
            const PageLayout L=MakeLayout(int(list.size()));
            auto rowY=[&](int pos){return kRowTop+pos*L.pitch-scroll_;};
            // ---- vertical focus: rows of this tab, then the 出击 button below them
            if(in.up||in.down){
                if(focus_==cnt){if(in.up)focus_=tabFocus_[tab_];}
                else{
                    const int p=PosIn(list,focus_);
                    if(in.up){if(p>0)focus_=list[p-1];}
                    else focus_=(p>=0&&p+1<int(list.size()))?list[p+1]:cnt;
                }
            }
            // ---- mouse
            int hover=-1;
            if(mouseV_.y>=kRowTop&&mouseV_.y<kRowBottom)
                for(int k=0;k<int(list.size());++k)if(Hit(mouseV_,kListX,rowY(k),kListW,L.rowH))hover=list[k];
            if(Hit(mouseV_,kListX,kBtnY,kListW,kBtnH))hover=cnt;
            if(in.mouseMoved&&hover>=0)focus_=hover;
            if(in.click&&hover>=0)focus_=hover;
            // ---- edit the focused option (left = smaller = boost side, right = larger = weaken side)
            const bool onButton=focus_==cnt;
            if(PartyOn()&&(tab_!=kPresetTab||onButton||raw.commit))PartyInput(in,raw,hover,onButton);
            bool openDlg=in.commit;
            const int cur=focus_!=cnt?PosIn(list,focus_):-1;
            if(tab_==kPresetTab&&cur>=0){
                const float y=rowY(cur);const bool clicked=raw.click&&hover==focus_;
                const bool readClick=clicked&&Hit(mouseV_,kListX+kListW-196,y+26,80,44);
                const bool saveClick=clicked&&Hit(mouseV_,kListX+kListW-100,y+26,80,44);
                if(raw.second||saveClick)UsePreset(cur,true);
                else if(raw.confirm||readClick)UsePreset(cur,false);
                layerRepeat_.Reset();
            }else if(cur>=0){
                const int idx=focus_;const auto& o=abyss::kOptions[idx];const bool toggle=IsSwitch(o);
                const float y=rowY(cur);
                const bool ctlClick=in.click&&!lock&&hover==idx;
                int delta=0;bool flip=false;
                if(toggle){  // switches: a single press flips, never auto-repeats
                    if(in.left||in.right||in.coarseLeft||in.coarseRight||in.confirm)flip=true;
                    if(ctlClick&&mouseV_.x>=kListX+270)flip=true;
                    if(hover==idx&&in.wheel){const bool want=in.wheel>0;if(want!=(layers[idx]!=0))flip=true;}
                    layerRepeat_.Reset();
                }else{
                    if(in.left)delta-=in.shift?5:1;
                    if(in.right)delta+=in.shift?5:1;
                    if(in.coarseLeft)delta-=5;
                    if(in.coarseRight)delta+=5;
                    const bool minus=Hit(mouseV_,kListX+kListW-178,y,56,L.rowH),plus=Hit(mouseV_,kListX+kListW-62,y,56,L.rowH);
                    if(ctlClick){
                        if(minus)delta-=in.shift?5:1;
                        if(plus)delta+=in.shift?5:1;
                    }
                    if(hover==idx&&in.wheel)delta+=in.wheel;   // wheel up = larger
                    // Held: arrows / D-pad repeat by 1 (Shift by 5), LB / RB by 5, the mouse on − / + like the arrows.
                    int direction=int(in.rightHeld)-int(in.leftHeld);bool fast=in.shift;
                    if(!direction&&(in.coarseLeftHeld||in.coarseRightHeld)){direction=int(in.coarseRightHeld)-int(in.coarseLeftHeld);fast=true;}
                    if(!direction&&in.mouseHeld&&hover==idx)direction=int(plus)-int(minus);
                    delta+=layerRepeat_.Tick(direction,idx,fast,dt);
                }
            if(in.reset){if(layers[idx]!=0){fx_[idx]=0;layers[idx]=0;Emit(AbyssUiCue::LayerChange);}layerRepeat_.Reset();}
                else if(toggle){if(flip)Adjust(idx,layers[idx]?-1:1);}
                else Adjust(idx,delta);
                if(!toggle&&in.confirm)focus_=cnt;  // 确定 on a slider steps down to 出击
            }else layerRepeat_.Reset();
            if(onButton&&in.confirm)openDlg=true;
            if(in.click&&!lock&&hover==cnt)openDlg=true;
            if(focus_!=cnt)tabFocus_[tab_]=focus_;
            if(previousFocus!=focus_)Emit(AbyssUiCue::Navigate);
            if(openDlg){dialog_=true;dialogPressed_=false;dialogFocus_=0;Emit(AbyssUiCue::Confirm);}
            const bool leave=lock&&partyChosen&&(raw.commit||(onButton&&raw.confirm)||(raw.click&&hover==cnt));
            //Before the host chooses, the guest's dim 「等待房主出击」 says why it does nothing.
            const bool waitPress=lock&&!partyChosen&&(raw.commit||(onButton&&raw.confirm)||(raw.click&&hover==cnt));
            if(waitPress&&!PartyOn())commitFailure_="你不是房主，请等房主出击，大家会一起出发。";  // a room pokes the host instead
            // The invitation key toggles: it opened this teammate screen, it also puts it away.
            // After the host chose: the button (or F, where 催房主 was) readies on the list behind, like its 永夜 row.
            if(leave&&memberReady&&onMemberReady){onMemberReady();Emit(AbyssUiCue::Confirm);Close();}
            else if(in.back||leave||(lock&&raw.invite)){Emit(AbyssUiCue::Cancel);Close();}
        }
    }
    UpdateAnim(dt);
    const float a=Ease(openT_);
    DrawBackground(a);DrawHeader(a);DrawList(a);DrawDetail(a);DrawButton(a);DrawFooter(a);
    DrawPartyOverlay(a);
    if(dialogT_>0)DrawDialog();
}

// ============================================================ drawing
void AbyssUI::DrawBackground(float a) {
    // Own the complete screen from the first opening frame, including the
    // letterbox margins. Content keeps its existing fade; the modal backdrop
    // only fades away when closing, while input remains owned until hidden.
    dl_->AddRectFilled({0,0},screen_,Tint(2,3,10,closing_||leaveT_>0?a:1.f));
    Img("ETERNAL_BACKGROUND",0,0,kW,kH,Tint(255,255,255,a));
    // The approved background already contains the side wisps and low horizon.
    // Keep the central content legible without changing that artwork.
    dl_->AddRectFilled(g.P(96,154),g.P(1812,982),Tint(1,2,8,.18f*a));
}

void AbyssUI::DrawHeader(float a) {
    const float slide=(1-a)*-20;
    Img("ETERNAL_TITLE_VEIL",70,16+slide,500,145,Tint(255,255,255,.8f*a));
    Text(bold_,42,122,50+slide,Alpha(C_TEXT,a),"永夜");
    Spaced(body_,12,126,122+slide,Alpha(C_DIM,.8f*a),"ETERNAL NIGHT",5.5f);
    if(client){dl_->AddRect(g.P(270,60+slide),g.P(444,92+slide),Alpha(C_GOLD,.7f*a));TextMid(body_,18,357,76+slide,Alpha(C_GOLD,a),"由房主设置",.5f);}
    dl_->AddRectFilledMultiColor(g.P(100,158),g.P(1820,160),Tint(130,115,205,0),Tint(130,115,205,.42f*a),Tint(130,115,205,.42f*a),Tint(130,115,205,0));
    DrawPartyStrip(a);
}

void AbyssUI::DrawTabs(float a) {
    static const char* const names[kTabs] = {"敌人", "玩家", "预设"};
    const float target = kListX + tab_ * (kTabW + kTabGap);
    tabX_ = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    Img("ETERNAL_LIGHT_WASH",tabX_-12,kTabY-5,kTabW+24,kTabH+20,Tint(185,145,255,.56f*a));
    for (int c = 0; c < kTabs; ++c) {
        const float x = kListX + c * (kTabW + kTabGap), cy = kTabY + kTabH * .5f;
        const float nearness = std::clamp(1 - std::abs(tabX_ - x) / (kTabW + kTabGap), 0.f, 1.f);
        int changed = 0;
        if(c==kPresetTab){for(const auto& p:presets_)if(p.Present())++changed;}
        else for(int i:tabItems_[c])if(layers[i])++changed;
        char b[48];
        if(c==kPresetTab)sprintf_s(b,"已存 %d / 4",changed);
        else sprintf_s(b, "%d / %d", changed, int(tabItems_[c].size()));
        TextMid(bold_, 21, x + 22, cy, Col(Mix({150, 146, 136}, {228, 222, 206}, nearness), a), names[c]);
        if(c!=kPresetTab)DrawTabParty(c, x, cy, TextW(bold_, 21, names[c]), a);
        TextMid(body_, 14, x + kTabW - 18, cy, Alpha(changed ? C_ABYSS : C_DIM, a), b, 1);
    }
    TextMid(body_, 14, kListX + kListW, kTabY+kTabH*.5f, Alpha(C_DIM, a), padHints_ ? (padSony_ ? "L2 / R2 切换分类" : "LT / RT 切换分类") : "Z / C 切换分类", 1);
}

void AbyssUI::DrawList(float a) {
    if (!tabsReady_) BuildTabs();
    DrawTabs(a);
    if(tab_==kPresetTab){DrawPresets(a);return;}
    const auto& list = tabItems_[tab_];
    const PageLayout L = MakeLayout(int(list.size()));
    const int focusPos = focus_ < kOptionCount ? PosIn(list, focus_) : -1;
    const float avail = kRowBottom - kRowTop;
    // scroll only when a tab cannot fit; the focused row is kept inside the viewport
    if (L.maxScroll <= 0) scrollTarget_ = 0;
    else if (focusPos >= 0) {
        const float top = focusPos * L.pitch, bottom = top + L.rowH;
        if (top < scrollTarget_) scrollTarget_ = top; else if (bottom > scrollTarget_ + avail) scrollTarget_ = bottom - avail;
    }
    scrollTarget_ = std::clamp(scrollTarget_, 0.f, L.maxScroll);
    scroll_ += (scrollTarget_ - scroll_) * (1 - std::exp(-dt_ * 14.f));
    if (std::abs(scrollTarget_ - scroll_) < .05f) scroll_ = scrollTarget_;
    if (focusPos >= 0) {
        const float target = kRowTop + focusPos * L.pitch - scroll_;
        if (focusY_ < 0) focusY_ = target;
        focusY_ += (target - focusY_) * (1 - std::exp(-dt_ * 17.f));
    }
    // tab change: the list fades in while sliding a few px in the direction of travel
    const float fa = Ease(tabFade_ / .18f), ox = tabDir_ * 16.f * (1 - fa), la = a * fa;
    const bool clip = L.maxScroll > 0;
    if (clip) dl_->PushClipRect(g.P(kListX - 30, kRowTop), g.P(kListX + kListW + 30, kRowBottom), true);
    auto rowY = [&](size_t pos) { return kRowTop + pos * L.pitch - scroll_; };
    // pass 1: plates, pass 2: the cursor above all plates (so neighbours never cover its glow), pass 3: contents
    for (size_t pos = 0; pos < list.size(); ++pos) {
        const float y = rowY(pos);
        if (y + L.rowH < kRowTop - 40 || y > kRowBottom + 40) continue;
        Img3H("ETERNAL_ROW", kListX + ox, y, kListW, L.rowH, Tint(255, 255, 255, .78f * la), 8, 0, 431, 70, 30, 60);
    }
    if (focusPos >= 0 && !PartyWaiting()) Cursor(kListX + ox - 3, focusY_ - 2, kListW + 6, L.rowH + 4, Tint(170, 140, 255, .65f * la));
    for (size_t pos = 0; pos < list.size(); ++pos) {
        const int i = list[pos]; const auto& o = abyss::kOptions[i];
        const float y = rowY(pos), h = L.rowH, cy = y + h * .5f, rx = kListX + ox;
        if (y + h < kRowTop - 40 || y > kRowBottom + 40) continue;
        const int v = layers[i]; const float s = shown_[i];
        const bool focused = focus_ == i, sw = IsSwitch(o), sl = o.boostCap > 0;
        if (v) dl_->AddRectFilled(g.P(rx, y + 5), g.P(rx + 3, y + h - 5), Alpha(v < 0 ? C_BOOST : sl ? C_COST : C_ABYSS, .9f * la));
        const bool tag = o.period != abyss::Period::AllDays;
        const float spread = (uitext::scale - 1) * 9;   // 字号: the name and its period line part as they grow
        TextMid(bold_, 24, rx + 26, tag ? cy - 8 - spread : cy, Alpha(focused ? C_TEXT : C_DIM, la), o.name);
        if (tag) TextMid(body_, 14, rx + 26, cy + 13 + spread, Alpha(C_GOLD, .85f * la), abyss::PeriodLabel(o.period));
        // ---- bar
        const float bx = rx + 270, bw = kListW - 270 - 184, by = cy - 5;
        const bool flashOn = flashT_[i] < .28f; const float flash = flashOn ? 1 - flashT_[i] / .28f : 0;
        auto outline = [&](int side, int cell, float x, float cw) {
            if (flashOn && flashSide_[i] == side && flashCell_[i] == cell) dl_->AddRect(g.P(x - 1, by - 1), g.P(x + cw + 1, by + 11), Tint(224, 240, 255, flash * la));
        };
        if (sl) {   // two-way slider: boost cells grow left from the 0 mark, weaken cells grow right
            const float mid = bx + bw / 2, hw = bw / 2 - 9, sg = 6;
            const int nb = CellsOf(o.boostCap), nw = CellsOf(o.cap);
            const float pb = float(o.boostCap) / nb, pw = float(o.cap) / nw;
            const float cwb = (hw - sg * (nb - 1)) / nb, cww = (hw - sg * (nw - 1)) / nw;
            for (int j = 0; j < nb; ++j) {
                const float x = mid - 9 - (j + 1) * cwb - j * sg;
                GradCell(x, by, cwb, 10, std::clamp((-s - j * pb) / pb, 0.f, 1.f), false, float(j) / nb, float(j + 1) / nb, BoostAt, la);
                outline(-1, j, x, cwb);
            }
            for (int j = 0; j < nw; ++j) {
                const float x = mid + 9 + j * (cww + sg);
                GradCell(x, by, cww, 10, std::clamp((s - j * pw) / pw, 0.f, 1.f), true, float(j) / nw, float(j + 1) / nw, WeakAt, la);
                outline(1, j, x, cww);
            }
            dl_->AddRectFilled(g.P(mid - 1.5f, cy - 13), g.P(mid + 1.5f, cy + 13), Tint(228, 222, 206, .92f * la));   // the 0 mark
            dl_->AddTriangleFilled(g.P(mid, cy - 19), g.P(mid + 4.5f, cy - 13), g.P(mid - 4.5f, cy - 13), Tint(228, 222, 206, .92f * la));
        } else {    // one-way bar (switch = a single cell)
            const int n = sw ? 1 : CellsOf(o.cap); const float per = float(o.cap) / n, gp = 7, cw = (bw - gp * (n - 1)) / n;
            for (int j = 0; j < n; ++j) {
                const float x = bx + j * (cw + gp);
                GradCell(x, by, cw, 10, std::clamp((s - j * per) / per, 0.f, 1.f), true, float(j) / n, float(j + 1) / n, EnemyAt, la);
                outline(1, j, x, cw);
            }
        }
        // ---- arrows + number (boost "+n 增强", weaken "-n 削弱", 0 dim)
        if (!client || (PartyOn() && focused)) {   // a teammate's arrows suggest, in gold
            const float ax = rx + kListW - 150, bxr = rx + kListW - 34;
            const ImU32 on = client ? Alpha(C_GOLD, .8f * la) : Alpha(C_TEXT, la), off = Alpha(C_DIM, la);
            dl_->AddTriangleFilled(g.P(ax - 7, cy), g.P(ax + 7, cy - 9), g.P(ax + 7, cy + 9), v > abyss::MinLayer(i) ? on : off);
            dl_->AddTriangleFilled(g.P(bxr + 7, cy), g.P(bxr - 7, cy + 9), g.P(bxr - 7, cy - 9), v < abyss::MaxLayer(i) ? on : off);
        }
        char num[16]; ImU32 ncol = C_DIM; const char* label = nullptr;
        if (sw) { sprintf_s(num, "%s", v ? "开" : "关"); if (v) ncol = Col(EnemyAt(.55f), 1); }
        else if (sl) {
            if (v < 0) { sprintf_s(num, "+%d", -v); ncol = C_BOOST; label = "增强"; }
            else if (v > 0) { sprintf_s(num, "-%d", v); ncol = C_COST; label = "削弱"; }
            else sprintf_s(num, "0");
        } else { sprintf_s(num, "%d", v); if (v) ncol = Col(EnemyAt(float(v) / o.cap), 1); }
        const float pop = 1 + .18f * (1 - Ease(fx_[i] / .16f));
        TextMid(bold_, (sw ? 28.f : 30.f) * pop * (label ? .93f : 1.f), rx + kListW - 91, label ? cy - 6 : cy, Alpha(ncol, la), num, .5f);
        if (label) TextMid(body_, 13, rx + kListW - 91, cy + 15, Alpha(ncol, .85f * la), label, .5f);
        if (PartyOn()) DrawRowParty(i, rx, bx, bw, cy, la);
    }
    if (clip) {
        dl_->PopClipRect();
        const ImU32 solid = Tint(4, 5, 10, .9f * a), clear = Tint(4, 5, 10, 0);
        if (scroll_ > 1) dl_->AddRectFilledMultiColor(g.P(kListX, kRowTop), g.P(kListX + kListW, kRowTop + 22), solid, solid, clear, clear);
        if (scroll_ < L.maxScroll - 1) dl_->AddRectFilledMultiColor(g.P(kListX, kRowBottom - 22), g.P(kListX + kListW, kRowBottom), clear, clear, solid, solid);
        const float th = std::max(30.f, avail * avail / L.contentH), ty = kRowTop + (avail - th) * (scroll_ / L.maxScroll);
        dl_->AddRectFilled(g.P(kListX + kListW + 10, kRowTop), g.P(kListX + kListW + 14, kRowBottom), Tint(60, 52, 100, .5f * a));
        dl_->AddRectFilled(g.P(kListX + kListW + 10, ty), g.P(kListX + kListW + 14, ty + th), Tint(176, 142, 255, .9f * a));
    }
    DrawHostMarker(a);
    // ---- focused option: what it does in the direction it currently points, and what that pays
    if (focus_ < kOptionCount) {
        using abyss::Effect;
        const auto& o = abyss::kOptions[focus_]; const int v = layers[focus_]; char t1[256], t2[256];
        float cx = kListX + 20;
        auto seg = [&](const char* str, ImU32 col, float px) { Text(body_, px, cx, kDescY + (px < 20 ? 31 : 0), Alpha(col, a), str); cx += TextW(body_, px, str); };
        const bool partyLine = PartyDescription(a);   // a room's suggestions take the second line
        auto seg2 = [&](const char* str) { if (!partyLine) seg(str, C_DIM, 17); };
        if (o.boostCap > 0) {
            if (v < 0) {
                seg("增强  ", C_BOOST, 23); seg(o.boostSummary, C_TEXT, 23);
                sprintf_s(t1, "  ·  %d / %d 层", -v, int(o.boostCap)); seg(t1, C_DIM, 23);
                cx = kListX + 20; sprintf_s(t2, "每增强一层，奖励 -%.1f%%，难度值 -%d", o.boostCost * 100, o.boostDifficultyWeight); seg2(t2);
            } else if (v > 0) {
                seg("削弱  ", C_COST, 23); seg(o.summary, C_TEXT, 23);
                sprintf_s(t1, "  ·  %d / %d 层", v, int(o.cap)); seg(t1, C_DIM, 23);
                cx = kListX + 20;
                if (v >= abyss::MaxLayer(focus_)) sprintf_s(t2, "这一项让奖励 +%.1f%%（已加满）", abyss::OptionReward(focus_, v) * 100);
                else sprintf_s(t2, "这一项让奖励 +%.1f%%，再加一层 +%.1f%%", abyss::OptionReward(focus_, v) * 100, abyss::RewardStep(focus_, v) * 100);
                seg2(t2);
            } else {
                seg("← 增强  ", C_BOOST, 23); seg(o.boostSummary, C_TEXT, 23); seg("   |   ", C_DIM, 23);
                seg("削弱  ", C_COST, 23); seg(o.summary, C_TEXT, 23); seg("  →", C_COST, 23);
                cx = kListX + 20;
                sprintf_s(t2, "往右削弱一层，奖励 +%.1f%%；往左每增强一层，奖励 -%.1f%%，难度值 -%d", abyss::RewardStep(focus_, 0) * 100, o.boostCost * 100, o.boostDifficultyWeight); seg2(t2);
            }
        } else {
            const unsigned n = unsigned(v);
            if (o.effect == Effect::Health || o.effect == Effect::Attack) {
                const char* type = o.effect == Effect::Health ? "血量" : "攻击力";
                // Relative to a normal expedition: the depth-3 row of the panel's group times this option.
                const double base = o.effect == Effect::Health ? baseline.health : baseline.attack[0];
                if (baseline.ready && base > 0)
                    sprintf_s(t1, "敌人%s +%.0f%%/层，50层后 +%.0f%%/层 · %u 层，普通远征的 %.1f 倍", type, o.perLayer * 100, o.perLayer * 200, n, base * abyss::OptionFactor(focus_, v));
                else sprintf_s(t1, "敌人%s +%.0f%%/层，50层后 +%.0f%%/层 · %u 层，共 +%.0f%%", type, o.perLayer * 100, o.perLayer * 200, n, (abyss::OptionFactor(focus_, v) - 1.0) * 100);
            } else if (o.cap == 1) sprintf_s(t1, "%s  ·  %s", o.summary, n ? "已开启" : "未开启");
            else sprintf_s(t1, "%s  ·  %u / %u 层", o.summary, n, unsigned(o.cap));
            seg(t1, C_TEXT, 23); cx = kListX + 20;
            if (o.cap == 1) sprintf_s(t2, "%s奖励 +%.1f%%", n ? "现在" : "开启后", abyss::OptionReward(focus_, 1) * 100);
            else if (v >= abyss::MaxLayer(focus_)) sprintf_s(t2, "这一项让奖励 +%.1f%%（已加满）", abyss::OptionReward(focus_, v) * 100);
            else if (v == 0) sprintf_s(t2, "加一层，奖励 +%.1f%%", abyss::RewardStep(focus_, 0) * 100);
            else sprintf_s(t2, "这一项让奖励 +%.1f%%，再加一层 +%.1f%%", abyss::OptionReward(focus_, v) * 100, abyss::RewardStep(focus_, v) * 100);
            seg2(t2);
        }
    }
}

void AbyssUI::DrawPresets(float a) {
    const PageLayout L=MakeLayout(kPresetCount);
    const int pos=PosIn(tabItems_[kPresetTab],focus_);
    const float fa=Ease(tabFade_/.18f),ox=tabDir_*16.f*(1-fa),la=a*fa,rx=kListX+ox;
    if(pos>=0){
        const float target=kRowTop+pos*L.pitch;
        if(focusY_<0)focusY_=target;
        focusY_+=(target-focusY_)*(1-std::exp(-dt_*17.f));
    }
    for(int s=0;s<kPresetCount;++s){
        const float y=kRowTop+s*L.pitch;
        Img3H("ETERNAL_ROW",rx,y,kListW,L.rowH,Tint(255,255,255,.78f*la),8,0,431,70,30,60);
        if(presetFlash_[s]>0){
            const float pulse=std::min(1.f,presetFlash_[s]/.8f)*(.65f+.35f*sinf(presetFlash_[s]*10));
            dl_->AddRectFilled(g.P(rx,y),g.P(rx+kListW,y+L.rowH),Alpha(C_ABYSS,.18f*pulse*la));
        }
    }
    if(pos>=0&&!PartyWaiting())Cursor(rx-3,focusY_-2,kListW+6,L.rowH+4,Tint(170,140,255,.65f*la));
    for(int s=0;s<kPresetCount;++s){
        const auto& p=presets_[s];const float y=kRowTop+s*L.pitch,cy=y+L.rowH*.5f;
        char line[160];sprintf_s(line,"预设 %d",s+1);
        TextMid(bold_,26,rx+26,cy-14,Alpha(pos==s?C_TEXT:C_DIM,la),line);
        if(presetFlash_[s]>0)TextMid(body_,20,rx+155,cy-14,Alpha(client?C_GOLD:C_BOOST,la*std::min(1.f,presetFlash_[s]/.8f)),presetNotice_[s].c_str());
        if(p.Present()){
            const int changed=int(std::count_if(p.layers.begin(),p.layers.end(),[](int v){return v!=0;}));
            sprintf_s(line,"难度 Lv.%d · 改了 %d 项",abyss::DifficultyLevel(p.layers),changed);
            TextMid(body_,21,rx+26,cy+19,Alpha(C_DIM,la),line);
            const auto stamp=p.saved.size()==16?p.saved.substr(5):p.saved;
            TextMid(body_,20,rx+kListW-228,cy+19,Alpha(C_DIM,la),stamp.c_str(),1);
        }else TextMid(body_,21,rx+26,cy+19,Alpha(C_DIM,la),"空");
        for(int b=0;b<2;++b){
            const float x=rx+kListW-196+b*96;const bool hover=Hit(mouseV_,x,y+26,80,44);
            Img(hover&&!client?"ETERNAL_BUTTON_HOVER":"ETERNAL_BUTTON_NORMAL",x,y+26,80,44,Tint(255,255,255,(client?.45f:.9f)*la));
            TextMid(body_,22,x+40,y+48,Alpha(client?C_DIM:C_TEXT,la),b?"保存":"读取",.5f);
        }
    }
    Text(body_,21,kListX+20,kDescY,Alpha(client?C_GOLD:C_DIM,a),client?"由房主设置":"保存当前设置，下次可以直接读取。");
}

void AbyssUI::DrawPresetDetail(float a) {
    const float x=kDetX+30,w=kDetW-60;
    dl_->AddRectFilled(g.P(kDetX,kDetY),g.P(kDetX+kDetW,kDetY+kDetH),Tint(8,8,19,.76f*a));
    Img9("MENU_In_bg_17",kDetX,kDetY,kDetW,kDetH,Tint(255,255,255,.85f*a),70,.5f);
    int s=PosIn(tabItems_[kPresetTab],focus_);
    if(s<0)s=std::clamp(tabFocus_[kPresetTab]-kOptionCount-1,0,kPresetCount-1);
    const auto& p=presets_[s];char line[200];sprintf_s(line,"预设 %d",s+1);
    TextMid(bold_,28,x,207,Alpha(C_TEXT,a),line);
    if(!p.Present()){
        Text(body_,24,x,272,Alpha(C_DIM,a),"空");
        const char* hint=client?"由房主设置":padHints_?(padSony_?"把现在的设置存到这里：□ 保存":"把现在的设置存到这里：手柄 X 保存"):
            "把现在的设置存到这里：X 键保存";
        Text(body_,23,x,326,Alpha(client?C_GOLD:C_TEXT,a),hint,0,w);return;
    }
    TextMid(body_,20,x+w,207,Alpha(C_DIM,a),p.saved.c_str(),1);
    sprintf_s(line,"难度 Lv.%d · 难度值 %d",abyss::DifficultyLevel(p.layers),abyss::DifficultyPoints(p.layers));
    Text(body_,25,x,258,Alpha(C_ABYSS,a),line);
    sprintf_s(line,"胜利可得 %llu 永夜积分，输了或退出都不扣分",static_cast<unsigned long long>(abyss::WinPoints(p.layers)));
    Text(body_,21,x,302,Alpha(C_DIM,a),line);
    Img("MENU_In_Line_00",x,348,w,3,Tint(210,210,235,.55f*a));
    TextMid(bold_,23,x,378,Alpha(C_GOLD,a),"改过的选项");
    float cy=418;bool changed=false;
    for(int i=0;i<kOptionCount;++i){
        const int v=p.layers[i];if(!v)continue;changed=true;const auto& o=abyss::kOptions[i];
        TextMid(body_,22,x,cy,Alpha(C_TEXT,a),o.name);
        ImU32 col=C_ABYSS;
        if(IsSwitch(o))sprintf_s(line,"%s",v?"开":"关");
        else if(o.boostCap){sprintf_s(line,v<0?"+%d 增强":"-%d 削弱",std::abs(v));col=v<0?C_BOOST:C_COST;}
        else sprintf_s(line,"%d",v);
        TextMid(bold_,22,x+w,cy,Alpha(col,a),line,1);cy+=28;
    }
    if(!changed)Text(body_,22,x,412,Alpha(C_DIM,a),"没有改动");
}

// Right panel: (1) what the difficulty tiers pay out, (2) what the run pays, (3) how the run differs from a normal one.
void AbyssUI::DrawDetail(float a) {
    if(tab_==kPresetTab){DrawPresetDetail(a);return;}
    using namespace abyss;
    const float x = kDetX + 30, w = kDetW - 60;
    dl_->AddRectFilled(g.P(kDetX, kDetY), g.P(kDetX + kDetW, kDetY + kDetH), Tint(8, 8, 19, .76f * a));
    Img9("MENU_In_bg_17", kDetX, kDetY, kDetW, kDetH, Tint(255, 255, 255, .85f * a), 70, .5f);
    const int p = DifficultyPoints(layers), lv = DifficultyLevel(p), next = NextDifficultyThreshold(p);
    char line[200];
    TextMid(bold_, 27, x, 207, Alpha(C_TEXT, a), "难度奖励");
    sprintf_s(line, "难度 Lv.%d · 难度值 %d", lv, p); TextMid(body_, 18, x + w, 207, Alpha(C_DIM, a), line, 1);

    // ---- tier rewards: reached rows light up, the next tier fills as the difficulty climbs
    TextMid(body_, 15, x + w, 242, Alpha(C_DIM, a), "120 点以后，每多 50 点再升一级", 1);
    for (int i = 0; i < int(std::size(kDifficultyRewards)); ++i) {
        const float ty = float(262 + i * 38), h = 32, cy = ty + h * .5f;
        const int thr = kDifficultyThresholds[i], lo = i ? kDifficultyThresholds[i - 1] : 0;
        const bool on = p >= thr, isNext = !on && p >= lo;
        dl_->AddRectFilled(g.P(x - 8, ty), g.P(x + w + 8, ty + h), Tint(14, 13, 30, .55f * a));
        if (on) {
            dl_->AddRectFilled(g.P(x - 8, ty), g.P(x + w + 8, ty + h), Tint(118, 99, 212, .20f * a));
            dl_->AddRectFilled(g.P(x - 8, ty), g.P(x - 5, ty + h), Tint(176, 142, 255, a));
        } else if (isNext) {
            const float f = std::clamp(float(p - lo) / float(std::max(1, thr - lo)), 0.f, 1.f);
            dl_->AddRectFilledMultiColor(g.P(x - 8, ty), g.P(x - 8 + (w + 16) * f, ty + h), Tint(118, 99, 212, .30f * a), Tint(118, 99, 212, .14f * a), Tint(118, 99, 212, .14f * a), Tint(118, 99, 212, .30f * a));
            dl_->AddRect(g.P(x - 8, ty), g.P(x + w + 8, ty + h), Tint(204, 182, 128, .55f * a));
        }
        ImgCentered(on ? "MENU_In_Circle_01" : "MENU_In_Circle_00", x + 16, cy, .32f, Tint(on ? 205 : 130, on ? 175 : 130, 255, a));
        sprintf_s(line, "Lv.%d", i + 1); TextMid(bold_, 21, x + 40, cy, Alpha(on ? C_ABYSS : isNext ? C_GOLD : C_DIM, a), line);
        sprintf_s(line, "%d 点", thr); TextMid(body_, 15, x + 100, cy, Alpha(C_DIM, a), line);
        TextMid(body_, 22, x + 170, cy, on ? Alpha(C_TEXT, a) : isNext ? Alpha(C_TEXT, .85f * a) : Alpha(C_DIM, a), kDifficultyRewards[i]);
        if (on) TextMid(body_, 15, x + w, cy, Alpha(C_ABYSS, .85f * a), "已达成", 1);
        else if (isNext) { sprintf_s(line, "还差 %d", thr - p); TextMid(bold_, 17, x + w, cy, Alpha(C_GOLD, a), line, 1); }
    }
    Img("MENU_In_Line_00", x, 458, w, 3, Tint(210, 210, 235, .55f * a));

    // ---- point and murk multipliers use distinct formulas.
    const double mult = RewardMultiplier(layers);
    char m[32]; sprintf_s(m, mult > 1000 ? "%.0f" : "%.2f", mult);
    TextMid(body_, 16, x, 480, Alpha(C_DIM, a), "积分倍率");
    sprintf_s(line, "×%s", m); TextMid(bold_, 32, x, 512, Alpha(C_GOLD, a), line);
    sprintf_s(line,"暗痕 ×%.2f · %s",1.0+(mult-1.0)/3.0,
        murkState_==MurkUiState::Applied?"已加上":murkState_==MurkUiState::Unavailable?"这次没有加成":"结算时加成");
    {   uitext::Cap cap(TextW(body_, 14, line) / uitext::scale, w * .55f - 170 - 14);   // 字号: stops short of 胜利积分's number
        TextMid(body_, 14, x+170, 514, Alpha(murkState_==MurkUiState::Applied?C_BOOST:murkState_==MurkUiState::Unavailable?C_COST:C_DIM, a), line); }
    TextMid(body_, 16, x + w * .55f, 480, Alpha(C_DIM, a), "胜利积分");
    sprintf_s(line, "+%llu", static_cast<unsigned long long>(WinPoints(layers))); TextMid(bold_, 32, x + w * .55f, 512, Alpha(C_ABYSS, a), line);
    Img("MENU_In_Line_00", x, 546, w, 3, Tint(210, 210, 235, .55f * a));

    // ---- what is different: bright = changed by the current choices, dim = same as with nothing chosen
    TextMid(bold_, 22, x, 566, Alpha(C_GOLD, a), "与普通远征的不同");
    TextMid(body_, 15, x + w, 568, Alpha(C_DIM, a), "亮的是你改过的", 1);
    const float colW = 335, lx = x, rx = x + w - colW;
    TextMid(bold_, 17, lx, 598, Alpha(C_BLUE, a), "敌人");
    TextMid(body_, 16, lx + 215, 598, Alpha(C_BLUE, a), "第一日", 1);
    TextMid(body_, 16, lx + colW, 598, Alpha(C_BLUE, a), "第二日起", 1);
    TextMid(bold_, 17, rx, 598, Alpha(C_BLUE, a), "玩家");

    const Layers zero{};
    const RunPanel rp = ScaleRun(layers), r0 = ScaleRun(zero);
    {   // how many layers go each way (player sliders)
        char b1[32], b2[32]; sprintf_s(b1, "增强 %d 层", rp.boostLayers); sprintf_s(b2, "削弱 %d 层", rp.weakenLayers);
        const float w2 = TextW(body_, 15, b2);
        TextMid(body_, 15, rx + colW, 598, Alpha(rp.weakenLayers ? C_COST : C_DIM, a), b2, 1);
        TextMid(body_, 15, rx + colW - w2 - 18, 598, Alpha(rp.boostLayers ? C_BOOST : C_DIM, a), b1, 1);
    }
    auto fmt = [](double v) { char b[32]; snprintf(b, sizeof b, "%.2f", v); return std::string(b); };
    auto times = [&](double v) { return "×" + fmt(v); };
    std::string cur[4][2], base[4][2];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 2; ++c) cur[r][c] = base[r][c] = "--";
    if (baseline.ready) {
        auto multi = [](double v) { if (!std::isfinite(v)) return std::string("--"); char b[64]; snprintf(b, sizeof b, "%.2f", v); return std::string(b); };
        auto range = [&](const auto& values) { const auto [lo, hi] = std::minmax_element(values.begin(), values.end()); return std::abs(*hi - *lo) < .0001 ? multi(*lo) : multi(*lo) + "~" + multi(*hi); };
        auto fill = [&](std::string (&dst)[4][2], const PanelStats& d1, const PanelStats& d2) {
            dst[0][0] = multi(d1.health); dst[0][1] = multi(d2.health);
            dst[1][0] = range(d1.attack); dst[1][1] = range(d2.attack);
            dst[2][0] = multi(d1.toughness); dst[2][1] = multi(d2.toughness);
            dst[3][0] = range(BuildupRates(d1)); dst[3][1] = range(BuildupRates(d2));
        };
        fill(cur, ScalePanel(baseline, layers, false), ScalePanel(baseline, layers, true));
        fill(base, ScalePanel(baseline, zero, false), ScalePanel(baseline, zero, true));
    }
    // rows the focused option feeds into (band tinted by the direction it points)
    int hlE[7] = {0, 0, 0, 0, 0, 0, 0}; bool hlP[10] = {};
    ImU32 hlc = C_GOLD;
    if (focus_ < kOptionCount) {
        const auto& fo = kOptions[focus_];
        if (fo.boostCap > 0) hlc = layers[focus_] < 0 ? C_BOOST : layers[focus_] > 0 ? C_COST : C_GOLD;
        const int day = fo.period == Period::FirstDay ? 1 : fo.period == Period::LaterDays ? 2 : 3;
        switch (fo.effect) {
            case Effect::Health: hlE[0] = day; break;
            case Effect::Attack: hlE[1] = day; break;
            case Effect::Toughness: hlE[2] = 3; break;
            case Effect::Resistance: hlE[3] = 3; break;
            case Effect::Mutation: hlE[4] = 3; break;
            case Effect::SkyThunder: hlE[5] = 3; break;
            case Effect::NightlordChain: hlE[6] = 3; break;
            case Effect::PlayerAttack: hlP[0] = true; break;
            case Effect::PlayerHealth: hlP[1] = true; break;
            case Effect::PlayerDamageTaken: hlP[2] = true; break;
            case Effect::Stamina: hlP[3] = true; break;
            case Effect::Flask: hlP[4] = true; break;
            case Effect::Ultimate: hlP[5] = true; break;
            case Effect::Heal: hlP[6] = true; break;
            case Effect::Rune: hlP[7] = true; break;
            case Effect::StatusResist: hlP[8] = true; break;
            case Effect::Erosion: hlP[9] = true; break;
            default: break;
        }
    }
    const float row0 = 625, pitch = 27;
    auto band = [&](float x0, float cy, float width) {
        dl_->AddRectFilled(g.P(x0 - 8, cy - 12), g.P(x0 + width + 8, cy + 12), Alpha(hlc, .16f * a));
        dl_->AddRectFilled(g.P(x0 - 8, cy - 12), g.P(x0 - 5, cy + 12), Alpha(hlc, a));
    };
    auto value = [&](float rightX, float cy, float maxW, const std::string& s, bool lit, ImU32 litCol) {
        const float px = FitPx(bold_, 23, s.c_str(), maxW);
        TextMid(bold_, px, rightX, cy, Alpha(lit ? litCol : C_DIM, a), s.c_str(), 1);
    };
    const char* en[7] = {"血量", "攻击", "受到削韧", "异常积累", "红皮敌人数量", "天雷", "夜王连战"};
    for (int r = 0; r < 7; ++r) {
        const float cy = row0 + r * pitch;
        bool c1 = false, c2 = false; std::string v1, v2;
        if (r < 4) { v1 = cur[r][0]; v2 = cur[r][1]; c1 = cur[r][0] != base[r][0]; c2 = cur[r][1] != base[r][1]; }
        else if (r == 4) { v2 = times(rp.mutation * abyss::kRedMutationTestFactor); c2 = v2 != times(r0.mutation); }
        else if (r == 5) { v2 = rp.skyThunder ? "开" : "关"; c2 = rp.skyThunder != r0.skyThunder; }
        else { v2 = rp.nightlordChain ? "开" : "关"; c2 = rp.nightlordChain != r0.nightlordChain; }
        if (hlE[r]) band(lx, cy, colW);
        TextMid(body_, 21, lx, cy, Alpha(c1 || c2 || hlE[r] ? C_TEXT : C_DIM, a), en[r]);
        if (r < 4) value(lx + 215, cy, 112, v1, c1, C_TEXT);
        else TextMid(body_, 14, lx + 215, cy, Alpha(C_DIM, .8f * a), "全程", 1);
        value(lx + colW, cy, 112, v2, c2, C_ABYSS);
    }
    if (baseline.ready) {
        TextMid(body_, 14, lx, row0 + 7 * pitch + 14, Alpha(C_DIM, a), "普通远征都是 1.00");
        TextMid(body_, 14, lx, row0 + 7 * pitch + 40, Alpha(C_DIM, a), "削韧和异常这两行，越低敌人越难对付");
    } else TextMid(body_, 16, lx, row0 + 7 * pitch + 14, Alpha(C_COST, a), "正在读取敌人数据");
    // player column: colour says whether the change helps (teal) or costs (red)
    const char* pn[10] = {"攻击", "血量上限", "受到伤害", "精力消耗", "圣杯瓶恢复", "绝招积累", "其它恢复", "卢恩获取", "异常抗性", "侵蚀"};
    const bool higherIsGood[10] = {true, true, false, false, true, true, true, true, true, false};
    const double pvn[10] = {rp.attack, rp.health, rp.damageTaken, rp.stamina, rp.flask, rp.ultimate, rp.heal, rp.rune, double(rp.statusResist), rp.erosion ? 1.0 : 0.0};
    const double pzn[10] = {r0.attack, r0.health, r0.damageTaken, r0.stamina, r0.flask, r0.ultimate, r0.heal, r0.rune, double(r0.statusResist), r0.erosion ? 1.0 : 0.0};
    for (int r = 0; r < 10; ++r) {
        const float cy = row0 + r * pitch;
        std::string s;
        if (r == 8) { char b[16]; snprintf(b, sizeof b, "%+d", rp.statusResist); s = b; }
        else if (r == 9) s = rp.erosion ? "开" : "关";
        else s = times(pvn[r]);
        const bool ch = std::abs(pvn[r] - pzn[r]) > 1e-9, good = (pvn[r] > pzn[r]) == higherIsGood[r];
        if (hlP[r]) band(rx, cy, colW);
        TextMid(body_, 21, rx, cy, Alpha(ch || hlP[r] ? C_TEXT : C_DIM, a), pn[r]);
        value(rx + colW, cy, 150, s, ch, good ? C_BOOST : C_COST);
    }
    DepthGauge(x, 890, w, points[0], walker[0], a);
}

void AbyssUI::DrawButton(float a) {
    if(PartyWaiting()){DrawPartyWait(a);return;}
    const bool focused=focus_==kOptionCount;
    const float sx=PartyButtonShake();   // teammates knocking on 出击
    if(PartyOn()){
        float glow=0;for(const auto& f:partyFx_)if(f.id&&f.pokeT<1.2f)glow=std::max(glow,1-f.pokeT/1.2f);
        if(glow>0)Img("MENU_FE_Warning",kListX-90+sx,kBtnY-38,kListW+180,kBtnH+76,Tint(255,255,255,.9f*glow*a));
    }
    Img3H("ETERNAL_ROW",kListX+sx,kBtnY,kListW,kBtnH,Tint(255,255,255,.9f*a),8,0,431,70,30,60);
    if(focused)Cursor(kListX-4+sx,kBtnY-4,kListW+8,kBtnH+8,Tint(170,140,255,.9f*a));
    const bool waitHost=client&&!partyChosen;
    const bool ready=client&&partyChosen&&memberReady;
    TextMid(bold_,26,kListX+kListW/2+sx,kBtnY+kBtnH/2,Alpha(waitHost?C_DIM:C_TEXT,a),waitHost?"等待房主出击":ready?"准备出发":client?"返回":"出击",.5f);
    if(waitHost&&PartyOn())TextMid(body_,20,kListX+kListW-26+sx,kBtnY+kBtnH/2,Alpha(C_GOLD,.85f*a),padHints_?(padSony_?"OPTIONS 催一下":"Start 催一下"):"F 催一下",1);
    if(ready)TextMid(body_,20,kListX+kListW-26+sx,kBtnY+kBtnH/2,Alpha(C_GOLD,.85f*a),padHints_?(padSony_?"OPTIONS 准备":"Start 准备"):"F 准备",1);
    DrawPartyPokes(a);
}

void AbyssUI::DrawFooter(float a) {
    if(!commitFailure_.empty())Text(body_,19,116,978,Alpha(C_COST,a),commitFailure_.c_str(),0,1692);
    if(tab_==kPresetTab){
        const char* hint=padHints_?(padSony_?"× 读取    □ 保存    L2 / R2 分类    OPTIONS 出击    ○ 返回"
            :"A 读取    X 保存    LT / RT 分类    Start 出击    B 返回")
            :"Enter 读取    X 保存    Z / C 分类    F 出击    Esc 返回";
        Text(body_,24,116,1010,Alpha(C_TEXT,.78f*a),hint);return;
    }
    if(PartyOn()&&client){PartyFooter(a);return;}
    const char* text=client&&partyChosen&&memberReady?(padHints_?(padSony_?"L2 / R2 分类    OPTIONS 准备    ○ 返回":"LT / RT 分类    Start 准备    B 返回"):"Z / C 分类    F 准备    Esc 返回")
        :client?(padHints_?(padSony_?"L2 / R2 分类    ○ 返回":"LT / RT 分类    B 返回"):"Z / C 分类    Esc 返回")
        :padHints_?(padSony_?"方向键 ±1    L1 / R1 ±5    △ 归零    L2 / R2 分类    × 选定    OPTIONS 出击    ○ 返回"
                            :"方向键 ±1    LB / RB ±5    Y 归零    LT / RT 分类    A 选定    Start 出击    B 返回")
        :"← → ±1    Shift ±5    R 归零    滚轮 ±1    Z / C 分类    Enter 选定    F 出击    Esc 返回";
    Text(body_,24,116,1010,Alpha(C_TEXT,.78f*a),text);
    if(!client&&!PartyFooter(a))Text(body_,19,1808,1014,Alpha(C_DIM,a),"按住不放可以连续调整",1);
}

void AbyssUI::DrawDialog() {
    const float a=Ease(dialogT_);dl_->AddRectFilled({0,0},screen_,Tint(0,0,6,.76f*a));
    Img("ETERNAL_DIALOG",575,365,770,350,Tint(255,255,255,a));
    Text(bold_,32,960,406,Alpha(C_TEXT,a),"踏入永夜？",.5f);
    if(!commitFailure_.empty())Text(body_,16,960,551,Alpha(C_COST,a),commitFailure_.c_str(),.5f,730);
    char b[128];sprintf_s(b,"难度 Lv.%d · 难度值 %d",abyss::DifficultyLevel(layers),abyss::DifficultyPoints(layers));
    Text(body_,24,960,465,Alpha(C_ABYSS,a),b,.5f);
    sprintf_s(b,"胜利可得 %llu 永夜积分，输了或退出都不扣分",static_cast<unsigned long long>(abyss::WinPoints(layers)));
    Text(body_,21,960,511,Alpha(C_DIM,a),b,.5f);
    for(int i=0;i<2;++i){
        const float x=float(700+i*280);
        const char* sprite=i!=dialogFocus_?"ETERNAL_BUTTON_NORMAL":
            dialogPressed_&&i==0?"ETERNAL_BUTTON_PRESSED":
            i==1?"ETERNAL_BUTTON_HOVER":"ETERNAL_BUTTON_FOCUS";
        Img(sprite,x,612,240,58,Tint(255,255,255,a));
        Text(body_,26,x+120,622,Alpha(C_TEXT,a),i?"取消":"确定",.5f);
    }
}

void AbyssUI::DrawLocked(float) {}

// ============================================================ points
void AbyssUI::DepthGauge(float x,float y,float w,uint64_t pts,bool walkerTier,float a) {
    using namespace abyss_rank;
    const int lv=Level(pts),lo=LevelFloor(lv),hi=LevelCeil(lv);walkerTier=walkerTier||ReachesWalker(pts);
    const float fraction=walkerTier?1.f:std::clamp(float(pts-uint64_t(lo))/float(std::max(1,hi-lo)),0.f,1.f);
    dl_->AddRectFilled(g.P(x,y),g.P(x+w,y+8),Tint(40,36,70,.9f*a));
    if(fraction>0)dl_->AddRectFilledMultiColor(g.P(x,y),g.P(x+w*fraction,y+8),Tint(120,90,255,a),Tint(200,160,255,a),Tint(200,160,255,a),Tint(120,90,255,a));
    LevelIcon(Tier(pts,walkerTier),x+17,y+33,46,a);
    const auto title=TierLabel(Tier(pts,walkerTier));Text(bold_,21,x+46,y+15,Alpha(C_TEXT,a),title.c_str());
    char b[96];sprintf_s(b,"积分 %llu",static_cast<unsigned long long>(pts));Text(body_,19,x+46,y+44,Alpha(C_ABYSS,a),b);
    if(walkerTier)sprintf_s(b,"永夜漫步者已解锁");else sprintf_s(b,"下一级 %d",hi);
    Text(body_,17,x+w,y+18,Alpha(C_DIM,a),b,1);
}

float AbyssUI::RewardLines(float x,float y,float w,float px,float a,const abyss::Layers& selected) {
    char b[160];const double mult=abyss::RewardMultiplier(selected);
    char m[32];sprintf_s(m,mult>1000?"%.0f":"%.2f",mult);
    sprintf_s(b,"积分 ×%s · 暗痕 ×%.2f · %s",m,1.0+(mult-1.0)/3.0,
        murkState_==MurkUiState::Applied?"已加上":murkState_==MurkUiState::Unavailable?"这次没有加成":"结算时加成");
    Text(body_,px,x,y,Alpha(C_GOLD,a),b,0,w);
    sprintf_s(b,"胜利 +%llu 永夜积分",static_cast<unsigned long long>(abyss::WinPoints(selected)));
    Text(body_,px,x,y+31,Alpha(C_ABYSS,a),b,0,w);
    return 66;
}

// ============================================================ expedition-list entries
namespace {
// Native layout of the expedition screen (1080p virtual px), measured from a 4K frame of the game.
constexpr float kNatRowX = 88, kNatRowW = 457, kNatRowY0 = 296, kNatRowStep = 72, kNatRowH = 68;
constexpr float kNatTextX = 98;
constexpr float kNatListBottom = 915;
constexpr float kNatHintTop = 997;  // the native key hints (F:确定 Q:关闭 ...) start below this
constexpr float kEntryGap = 4;      // reserved native row gap
constexpr float kNatPanelX = 632, kNatPanelY = 222, kNatPanelW = 668, kNatPanelH = 390;
}  // namespace

void AbyssUI::FrameSortie(const SortieState& st, const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    sortieDrawn_ = false;
    dt = std::min(dt, 0.1f);
    if(st.nativeBackendOwnsControls&&ReleaseNativeHandoff(st.nativeBackendGeneration)&&leaveT_<=0)return;
    if(leaveT_>0&&!visible_&&dl){   // party: the waiting screen fades out over the native ready check
        leaveT_=std::max(0.f,leaveT_-dt/kLeaveFade);
        BeginCanvas(dl,screen);time_+=dt;partyWaitT_+=dt;
        const float a=leaveT_*leaveT_*(3-2*leaveT_);   // even fade, no late drop
        if(curse.on&&curseStill){curseStill(dl_,screen_,a,PartyWaitDim());DrawButton(a);}
        else{DrawBackground(a);DrawHeader(a);DrawList(a);DrawDetail(a);DrawButton(a);}
        sortieDrawn_=true;return;
    }
    if(handoff_&&!visible_&&!DepartActive()&&dl){
        BeginCanvas(dl,screen);time_+=dt;
        if(partyWait_){   // input waits meanwhile, so the key hints fade away
            partyWaitT_+=dt;dialogT_=std::max(0.f,dialogT_-dt/.15f);
            if(curse.on&&curseStill){curseStill(dl_,screen_,1.f,PartyWaitDim());DrawButton(1.f);}
            else{
                DrawBackground(1.f);DrawHeader(1.f);DrawList(1.f);DrawDetail(1.f);DrawButton(1.f);
                DrawFooter(std::max(0.f,1-partyWaitT_/.3f));
                if(dialogT_>0)DrawDialog();
            }
            sortieDrawn_=true;return;
        }
        const bool failed=st.depart==3||st.effectsFailed;
        const char* failure=st.depart==3?"没能出发，请再试一次":curse.on?"深渊没准备好，请再试一次":"永夜没准备好，请再试一次";
        if(curse.on&&curseStill)curseStill(dl_,screen_,1.f,0.f);
        else{DrawBackground(1.f);DrawHeader(1.f);DrawList(1.f);DrawDetail(1.f);}
        dl_->AddRectFilled(g.P(108,913),g.P(1810,978),Tint(5,5,12,.9f));
        const char* status=failed?failure:st.effectsArmed?"准备好了，马上出发":curse.on?"正在准备深渊":"正在准备永夜";
        TextMid(bold_,28,960,931,Alpha(failed?C_COST:C_TEXT,1.f),status,.5f);
        sortieDrawn_=true;return;
    }
    if (st.nativeEntry || !st.visible || !st.nighterReady || !st.deepNightConfirmed) {
        sortieRow_ = -1;
        sortieT_ = 0;
        for (float& t : rowT_) t = 0;
        sortieAppear_ = 0;
        prevNativeSel_ = -1;
        if(st.nativeEntry&&st.nativeAbyssSelected&&st.nativeSelectedId==3000&&st.visible&&
           !st.blockedByModal&&!visible_&&!DepartActive()&&dl){
            committed_=false;
            // The game draws row 3000 and its detail with the 永夜 art. The custom
            // panel only replaces a detail view that was explicitly hidden.
            if(st.nativeDetailSuppressed){BeginCanvas(dl,screen);time_+=dt;DrawSortiePreview(st,1.f);sortieDrawn_=true;}
        }
        if(st.nativeEntry&&st.nativeSelectedId==100&&st.deepDepth>0&&st.visible&&
           !st.blockedByModal&&!visible_&&!DepartActive()&&dl){
            BeginCanvas(dl,screen);time_+=dt;DrawDeepDepth(st,in,dt);sortieDrawn_=true;
        }else depthFlash_=0;
        return;
    }
    if (committed_) {  // came back from the layer screen via 确定: hand focus back to the native list
        committed_ = false;
        sortieRow_ = -1;
        toastT_ = 3.f;
        toastMode_ = mode;
    }
    toastT_ = std::max(0.f, toastT_ - dt);
    failT_ = std::max(0.f, failT_ - dt);
    sortieAppear_ = std::min(1.f, sortieAppear_ + dt / 0.25f);
    if (visible_) return;  // the layer screen covers everything

    BeginCanvas(dl, screen);
    time_ += dt;
    if (in.mouse.x >= 0) mouseV_ = {(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_};
    if (in.up || in.down || in.confirm || in.back || in.commit) padHints_ = in.padActive;
    if (in.padActive) padSony_ = in.padSony;
    else if (in.mouseMoved || in.click) padHints_ = false;

    // One added row, only after both Nighter and the native Deep Night target are confirmed.
    int rowsShown = std::min(st.nativeCount, st.visibleRows);
    float top = st.nativeCount < st.visibleRows ? kNatRowY0 + kNatRowStep * st.nativeCount - kNatRowH / 2
                                                : kNatListBottom - 3;
    float rowH = std::min(kNatRowH, kNatHintTop - top - 8), step = rowH;
    const float k = rowH / kNatRowH;
    auto rowY = [&](int i) { return top + i * step; };
    bool onLast = st.nativeCount > 0 && st.nativeSel == st.nativeCount - 1;
    // Down only enters the entries when the native cursor was already on 深夜 before this press;
    // otherwise the press that moves the native cursor onto 深夜 would also be taken here.
    bool wasOnLast = onLast && prevNativeSel_ == st.nativeSel;
    prevNativeSel_ = st.nativeSel;
    int hover = -1;
    for (int i = 0; i < kModeCount; ++i)
        if (Hit(mouseV_, kNatRowX, rowY(i), kNatRowW, rowH)) hover = i;

    // ---------------- input
    const int previousSortieRow=sortieRow_;
    if (sortieRow_ < 0) {
        if (in.down && wasOnLast) sortieRow_ = kModeWalk;
        else if (in.mouseMoved && hover >= 0) sortieRow_ = hover;
        if (in.click && hover >= 0) {
            sortieRow_ = hover;
            if (unlocked) { Open(hover); departOnCommit_ = true; }
        }
    } else {
        bool leaveByMouse = in.mouseMoved && hover < 0 && Hit(mouseV_, 66, 230, 520, kNatListBottom - 230);
        if (in.mouseMoved && hover >= 0) sortieRow_ = hover;
        if (in.back || leaveByMouse || (in.up && sortieRow_ == 0)) sortieRow_ = -1;
        else if (in.up) --sortieRow_;
        else if (in.down) sortieRow_ = std::min(sortieRow_ + 1, kModeCount - 1);
        else if ((in.confirm || in.commit || (in.click && hover >= 0)) && unlocked) {
            if (in.click) sortieRow_ = hover;
            Open(sortieRow_);
            departOnCommit_ = true;
        }
    }
    if(previousSortieRow!=sortieRow_)Emit(AbyssUiCue::Navigate);
    if (sortieRow_ >= 0) sortieShown_ = sortieRow_;
    sortieT_ = std::clamp(sortieT_ + (sortieRow_ >= 0 ? dt / 0.12f : -dt / 0.12f), 0.f, 1.f);
    for (int i = 0; i < kModeCount; ++i)
        rowT_[i] = std::clamp(rowT_[i] + (sortieRow_ == i ? dt / 0.12f : -dt / 0.12f), 0.f, 1.f);
    sortieDrawn_ = true;

    float a = Ease(sortieAppear_);
    float f = Ease(sortieT_);

    const float textPx = k > 0.9f ? 30.f : 24.f;

    Img("MENU_In_Line_00",kNatRowX,top-6*k,kNatRowW,4,Tint(255,255,255,.35f*a));
    const float ry=rowY(0),cy=ry+rowH/2,h=Ease(rowT_[0]);
    Img3H("MENU_In_bg_31",kNatRowX,ry,kNatRowW,rowH,Tint(255,255,255,.9f*a),8,0,431,70,30,60);
    dl_->PushClipRect(g.P(kNatRowX,ry),g.P(kNatRowX+kNatRowW,ry+rowH),true);
    ImgCentered("MENU_In_Motif_07",300,cy,.42f*k,Tint(170,120,255,(.25f+.45f*h)*a));
    if(h>0){
        const float br=.85f+.15f*sinf(time_*2.6f);
        Img3H("MENU_In_Cursor_19",kNatRowX,ry,kNatRowW,rowH,Tint(170,140,255,.85f*h*br*a),21,21,883,119,30,30);
        Img("MENU_In_Cursor_21",kNatRowX-10,ry-4*k,kNatRowW+20,rowH+8*k,Tint(255,255,255,.8f*h*a));
    }
    Emblem(392,cy,33*std::max(k,.7f),0,time_,a);
    dl_->PopClipRect();
    Text(body_,textPx,kNatTextX,cy-textPx*.73f,Alpha(C_TEXT,a),"永夜");
    char badge[96];sprintf_s(badge,"Lv %d",abyss::DifficultyLevel(layers));
    if(failT_>0)sprintf_s(badge,"没能出发，请再试一次");
    else if(toastT_>0)sprintf_s(badge,"设置已保存");
    Text(body_,17,kNatRowX+kNatRowW-12,cy-12,Alpha(failT_>0?C_COST:C_ABYSS,a),badge,1);
    if(sortieRow_<0&&st.nativeSelectedId==100&&st.deepDepth>0&&!st.blockedByModal)DrawDeepDepth(st,in,dt);
    if(f<=0)return;
    if(rowsShown>0&&onLast){const float ly=kNatRowY0+kNatRowStep*(rowsShown-1)-kNatRowH/2;dl_->AddRectFilled(g.P(kNatRowX,ly),g.P(kNatRowX+kNatRowW,ly+kNatRowH),Tint(4,4,10,.6f*f));}
    DrawSortiePreview(st,f);
    dl_->AddRectFilled(g.P(70,kNatHintTop),g.P(600,1046),Tint(5,5,10,f));
    dl_->AddRectFilledMultiColor(g.P(600,kNatHintTop),g.P(800,1046),Tint(5,5,10,f),Tint(5,5,10,0),Tint(5,5,10,0),Tint(5,5,10,f));
    float hx=96,hy=1015;
    auto hint=[&](const char* keySprite,const char* padGlyph,const char* label){
        if(padHints_){const float r=14;dl_->AddCircleFilled(g.P(hx+r,hy),r*s_,Tint(230,226,214,f),32);Text(bold_,18,hx+r,hy-13,Tint(20,20,26,f),padGlyph,.5f,0,1,false);hx+=2*r;}
        else{Img(keySprite,hx,hy-15,30,30,Tint(255,255,255,f));hx+=30;}
        Text(body_,24,hx+1,hy-17,Alpha(C_TEXT,f),":");hx+=TextW(body_,24,":")+3;
        Text(body_,24,hx,hy-17,Alpha(C_TEXT,f),label);hx+=TextW(body_,24,label)+16;
    };
    hint("KG_Key_F",padSony_?"×":"A","永夜设置");hint("KG_Key_Q",padSony_?"○":"B","返回");
}

// Over everything else on the expedition screen, so the native party wait cannot hide it.
void AbyssUI::FrameSortieHint(float dt,ImDrawList* dl,ImVec2 screen){
    if(sortieHintT_<=0)return;
    sortieHintT_=std::max(0.f,sortieHintT_-std::min(dt,0.1f));
    if(!dl)return;
    BeginCanvas(dl,screen);
    const float age=kSortieHintLife-sortieHintT_;
    const float a=std::clamp(std::min(age/.2f,sortieHintT_/.5f),0.f,1.f);
    const float w=std::min(1500.f,TextW(body_,26,sortieHint_.c_str())+120);
    dl_->AddRectFilled(g.P(960-w/2,96),g.P(960+w/2,170),Tint(8,6,14,.88f*a));
    Img("MENU_In_Line_00",960-w/2,96,w,4,Tint(255,255,255,.5f*a));
    Img("MENU_In_Line_00",960-w/2,166,w,4,Tint(255,255,255,.5f*a));
    TextMid(body_,26,960,133,Alpha(C_TEXT,a),sortieHint_.c_str(),.5f);
}

// Side panel beside the native list, laid out like the game's own 深夜 panel: a translucent band with
// soft edges, lilac rules, the numbered rank icon on the left and a broad grey progress bar.
// NativeEntry hides the game-owned ItemList before this is drawn; this band is never an occlusion mask.
void AbyssUI::DrawSortiePreview(const SortieState& st,float f) {
    using namespace abyss_rank;
    const float px=kNatPanelX,py=kNatPanelY,pw=kNatPanelW,ph=kNatPanelH,fade=28;
    const ImU32 band=Tint(6,6,12,.48f*f),clear=Tint(6,6,12,0);
    dl_->AddRectFilledMultiColor(g.P(px,py-fade),g.P(px+pw,py),clear,clear,band,band);
    dl_->AddRectFilled(g.P(px,py),g.P(px+pw,py+ph),band);
    dl_->AddRectFilledMultiColor(g.P(px,py+ph),g.P(px+pw,py+ph+fade),band,band,clear,clear);
    dl_->PushClipRect(g.P(px,py-fade),g.P(px+pw,py+ph+fade),true);
    // The same native swirl used by the Deep Night detail view; keep its aspect and let the right side crop.
    Img("ETERNAL_SIDE",px+40,py-40,730,365,Tint(255,255,255,.72f*f));
    dl_->PopClipRect();
    auto Rule=[&](float y,float k){Img("MENU_In_Line_00",px+20,y,pw-40,4,Tint(190,170,240,k*f));};
    Rule(py-2,.45f);
    Text(body_,28,px+30,py+14,Alpha(C_TEXT,f),"永夜");
    Rule(py+58,.7f);

    const uint64_t pts=points[0];const bool walk=walker[0]||ReachesWalker(pts);
    const int tier=Tier(pts,walk),lv=Level(pts),lo=LevelFloor(lv),hi=LevelCeil(lv);
    LevelIcon(tier,px+88,py+118,168,f);
    if(tier<kWalkerTier){char number[12];sprintf_s(number,"%d",tier+1);TextMid(bold_,38,px+88,py+112,Alpha(C_TEXT,f),number,.5f);}
    const float bx=px+150,bw=pw-150-40;
    Text(body_,21,bx,py+76,Alpha(tier==kWalkerTier?C_ABYSS:C_TEXT,f),TierLabel(tier).c_str());
    const float fraction=walk?1.f:std::clamp(float(pts-uint64_t(lo))/float(std::max(1,hi-lo)),0.f,1.f);
    dl_->AddRectFilled(g.P(bx,py+110),g.P(bx+bw,py+122),Tint(126,127,140,.58f*f));
    if(fraction>0)dl_->AddRectFilled(g.P(bx,py+110),g.P(bx+bw*fraction,py+122),Tint(190,170,240,.72f*f));
    char b[128];
    if(walk)sprintf_s(b,"%llu",static_cast<unsigned long long>(pts));
    else sprintf_s(b,"%llu / %d",static_cast<unsigned long long>(pts),hi);
    Text(body_,28,bx+bw,py+134,Alpha(C_TEXT,f),b,1);
    Text(body_,18,bx,py+142,Alpha(C_DIM,f),"永夜积分");
    Rule(py+184,.55f);

    Text(body_,26,px+30,py+204,Tint(236,234,230,f),"所谓“永夜”，正是黑夜永不结束\n黑夜必将停留，为我而留",0,pw-60,1.9f);
    char m[32];const double mult=abyss::RewardMultiplier(layers);sprintf_s(m,mult>1000?"%.0f":"%.2f",mult);
    sprintf_s(b,"难度 Lv.%d · 奖励 ×%s · 胜利 +%llu 永夜积分",abyss::DifficultyLevel(layers),m,static_cast<unsigned long long>(abyss::WinPoints(layers)));
    Text(body_,20,px+30,py+304,Alpha(C_ABYSS,f),b);
    const char* status=client?"房主正在设置，你可以先看看各项层数。":
        st.effectsFailed?"永夜没准备好，请重启游戏后再试。":
        !st.effectsReady?"正在准备永夜……":"按确定键调整难度，确认后出发。";
    Text(body_,20,px+30,py+344,Alpha(st.effectsFailed||!st.effectsReady?C_COST:C_BLUE,f),status,0,pw-60,1.35f);
    Rule(py+ph-2,.45f);
}

// 深夜 depth under the game's own 深夜 detail (native row ID 100): ← → or a click on a diamond
// picks 1–5. A party member sees the room owner's depth, read-only. 永夜 has no strip; it always
// departs at native depth 5.
void AbyssUI::DrawDeepDepth(const SortieState& st,const UiInput& in,float dt) {
    if (in.mouse.x >= 0) mouseV_ = {(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_};
    if (in.left || in.right || in.up || in.down) padHints_ = in.padActive;
    if (in.padActive) padSony_ = in.padSony;
    const float px=kNatPanelX,py=kNatPanelY+kNatPanelH+26,pw=kNatPanelW,ph=104,fade=22;
    const float dx=px+236,step=88,dy=py+40;
    const bool follow=st.deepDepthFollow;
    const int depth=std::clamp(st.deepDepth,1,5);
    int hover=-1;
    for(int i=0;i<5;++i)if(Hit(mouseV_,dx+i*step-step/2,py+4,step,ph-8))hover=i;
    int shown=depth;
    if(!follow){
        const int want=in.left?depth-1:in.right?depth+1:in.click&&hover>=0?hover+1:depth;
        if(want<1||want>5)Emit(AbyssUiCue::LayerLimit);
        else if(want!=depth){shown=want;depthFlash_=1;Emit(AbyssUiCue::LayerChange);if(onDeepDepth)onDeepDepth(want);}
    }
    depthFlash_=std::max(0.f,depthFlash_-dt/.4f);
    const ImU32 band=Tint(6,6,12,.48f),clear=Tint(6,6,12,0);
    dl_->AddRectFilledMultiColor(g.P(px,py-fade),g.P(px+pw,py),clear,clear,band,band);
    dl_->AddRectFilled(g.P(px,py),g.P(px+pw,py+ph),band);
    dl_->AddRectFilledMultiColor(g.P(px,py+ph),g.P(px+pw,py+ph+fade),band,band,clear,clear);
    Img("MENU_In_Line_00",px+20,py-2,pw-40,4,Tint(190,170,240,.45f));
    Img("MENU_In_Line_00",px+20,py+ph-2,pw-40,4,Tint(190,170,240,.45f));
    Text(bold_,30,px+30,py+16,C_TEXT,"深度");
    Text(body_,22,px+30,py+60,follow?C_DIM:Alpha(C_TEXT,.78f),follow?"跟随房主":"← → 调整");
    for(int i=0;i<5;++i){
        const float cx=dx+i*step;const bool on=i+1==shown,below=i+1<shown,hot=hover==i&&!follow&&!on;
        if(on){
            const float br=.85f+.15f*sinf(time_*2.6f);
            ImgCentered("VEIL_GLOW",cx,dy,1.1f+.25f*depthFlash_,Tint(190,170,255,(.3f+.35f*depthFlash_)*br));
            ImgCentered("MENU_In_Circle_01",cx,dy,.82f+.1f*depthFlash_,Tint(255,255,255,1));
        }else if(below)ImgCentered("MENU_In_Circle_01",cx,dy,.62f,Tint(205,195,235,.5f));
        else ImgCentered("MENU_In_Circle_00",cx,dy,1.f,Tint(255,255,255,hot?.95f:.55f));
        char n[4];sprintf_s(n,"%d",i+1);
        TextMid(bold_,on?26.f:22.f,cx,py+84,on?C_TEXT:C_DIM,n,.5f);
    }
}

// ============================================================ in-run badge
bool AbyssUI::FrameHud(const HudState& hud,float dt,ImDrawList* dl,ImVec2 screen) {
    dt=std::min(dt,.1f);hudT_=std::clamp(hudT_+((hud.show&&hud.gameplay)?dt/.25f:-dt/.3f),0.f,1.f);
    if(!dl||(hudT_<=0&&!hud.debug))return false;
    BeginCanvas(dl,screen);
    if(hud.debug){
        const int lines=1+int(std::count(hud.debugText.begin(),hud.debugText.end(),'\n'));
        dl->AddRectFilled(g.P(14,14),g.P(925,float(30+lines*21)),IM_COL32(4,5,10,220));
        TextRaw(body_,17,24,23,IM_COL32(226,230,240,255),hud.debugText.c_str(),0,0,1.35f,false);
    }
    //深渊 shows nothing at the top right in a run; 永夜 keeps its emblem
    if(hudT_>0&&!hud.curse.on){const float a=Ease(hudT_);char b[96];
        Emblem(1787,191,25,0,time_,a);sprintf_s(b,"永夜 · Lv %d",abyss::DifficultyLevel(hud.layers));Text(body_,21,1748,177,Alpha(C_ABYSS,a),b,1);}
    return true;
}

// ============================================================ result: shared drawing
namespace {
float Hash01(unsigned n) {
    n *= 2654435761u; n ^= n >> 13; n *= 0x5bd1e995u; n ^= n >> 15;
    return float(n & 0xffffu) / 65535.f;
}
// Image drawn rotated about its centre (virtual px).
void ImgRot(const char* name, float cx, float cy, float scale, float ang, ImU32 col) {
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    float hw = t.w * scale * 0.5f, hh = t.h * scale * 0.5f, cs = cosf(ang), sn = sinf(ang);
    auto P = [&](float x, float y) { return g.P(cx + x * cs - y * sn, cy + x * sn + y * cs); };
    g.dl->AddImageQuad(t.tex, P(-hw, -hh), P(hw, -hh), P(hw, hh), P(-hw, hh), {0, 0}, {1, 0}, {1, 1}, {0, 1}, col);
}
float Clamp01(float v) { return std::clamp(v, 0.f, 1.f); }
float Smooth(float v) { v = Clamp01(v); return v * v * (3.f - 2.f * v); }
constexpr ImU32 C_RANKUP = IM_COL32(236, 208, 146, 255);

// Dark band with no outline: a solid core and eased fades on all four sides.
void SoftBand(float cx, float cy, float halfW, float fadeW, float halfH, float fadeH, int r, int gg, int b, float a) {
    if (a <= 0) return;
    constexpr int n = 6;  // control points per fade (smoothstep), so the fade has no visible kinks
    float xs[2 * n], ax[2 * n], ys[2 * n], ay[2 * n];
    for (int i = 0; i < n; ++i) {
        const float u = i / float(n - 1), f = 1 - u, k = u * u * (3 - 2 * u);
        xs[i] = cx - halfW - fadeW * f; xs[2 * n - 1 - i] = cx + halfW + fadeW * f; ax[i] = ax[2 * n - 1 - i] = k;
        ys[i] = cy - halfH - fadeH * f; ys[2 * n - 1 - i] = cy + halfH + fadeH * f; ay[i] = ay[2 * n - 1 - i] = k;
    }
    for (int j = 0; j < 2 * n - 1; ++j)
        for (int i = 0; i < 2 * n - 1; ++i) {
            auto c = [&](int x, int y) { return Tint(r, gg, b, a * ax[x] * ay[y]); };
            g.dl->AddRectFilledMultiColor(g.P(xs[i], ys[j]), g.P(xs[i + 1], ys[j + 1]), c(i, j), c(i + 1, j), c(i + 1, j + 1), c(i, j + 1));
        }
}
// Horizontal light that is brightest at the centre and fades to both ends.
void Streak(float cx, float cy, float halfLen, float thick, int r, int gg, int b, float a) {
    if (a <= 0 || halfLen <= 0) return;
    const ImU32 on = Tint(r, gg, b, a), off = Tint(r, gg, b, 0);
    g.dl->AddRectFilledMultiColor(g.P(cx - halfLen, cy - thick / 2), g.P(cx, cy + thick / 2), off, on, on, off);
    g.dl->AddRectFilledMultiColor(g.P(cx, cy - thick / 2), g.P(cx + halfLen, cy + thick / 2), on, off, off, on);
}
void SoftDot(float x, float y, float size, ImU32 col) { Img("VEIL_GLOW", x - size / 2, y - size / 2, size, size, col); }
}  // namespace

// Party host after confirming: the 出击 plate dissolves stands alone in drifting
// drifting mist; the type blinks slowly (1.6 s) so the wait never looks frozen.
void AbyssUI::DrawPartyWait(float a) {
    const auto smooth=[](float v){v=std::clamp(v,0.f,1.f);return v*v*(3.f-2.f*v);};
    const float t=partyWaitT_,in=smooth(t/.6f)*a;
    const float cx=kListX+kListW/2,cy=kBtnY+kBtnH/2;
    if(const float plate=(1.f-smooth(t/.4f))*a;plate>0)
        Img3H("ETERNAL_ROW",kListX,kBtnY,kListW,kBtnH,Tint(255,255,255,.9f*plate),8,0,431,70,30,60);
    for(unsigned i=0;i<9;++i){   // wide soft banks drifting both ways, breathing a little
        const float h1=Hash01(i*5+11),h2=Hash01(i*5+12),h3=Hash01(i*5+13),dir=(i&1)?1.f:-1.f;
        const float x=cx+(h1-.5f)*560.f+dir*(40.f+50.f*h2)*sinf(t*(.18f+.14f*h3)+h1*6.28f);
        const float y=cy+(h2-.5f)*34.f+6.f*sinf(t*(.3f+.2f*h1)+h3*6.28f);
        const float rx=150.f+150.f*h3,ry=34.f+26.f*h1;
        const float k=(.16f+.12f*h2)*(.75f+.25f*sinf(t*(.5f+.3f*h3)+h2*6.28f));
        const bool pale=i%3==0;
        if(curse.on&&pale)Img("VEIL_GLOW",x-rx,y-ry,2*rx,2*ry,Tint(200,60,90,k*in));   // 深渊: violet banks, a crimson one among them
        else Img("VEIL_GLOW",x-rx,y-ry,2*rx,2*ry,Tint(pale?150:118,pale?126:100,pale?230:200,k*in));
    }
    const float blink=.5f+.5f*cosf(t*6.2832f/1.6f);
    const char* label=curse.on?"深渊准备中……":"永夜准备中……";
    TextMid(bold_,36,cx,cy,Alpha(curse.on?IM_COL32(240,150,160,255):C_ABYSS,a*(.35f+.65f*blink)),label,.5f);
    // A faint light passes over the type, left to right, every 3.2 s: the text is redrawn brighter
    // through thin clip strips whose weight falls off around the moving centre.
    const float pass=fmodf(t/3.2f,1.f),sx=cx-190.f+380.f*smooth(pass),glow=sinf(3.1416f*pass)*in;
    if(glow>.01f){
        Img("VEIL_GLOW",sx-90.f,cy-34.f,180.f,68.f,curse.on?Tint(235,110,130,.08f*glow):Tint(150,130,235,.08f*glow));
        for(int k=-6;k<=6;++k){
            const float x0=sx+k*7.f-3.5f,w=expf(-float(k*k)/8.f);
            dl_->PushClipRect(g.P(x0,cy-30.f),g.P(x0+7.f,cy+30.f),true);
            TextMid(bold_,36,cx,cy,curse.on?Tint(255,228,228,.6f*glow*w):Tint(240,234,255,.6f*glow*w),label,.5f);
            dl_->PopClipRect();}}
}
namespace {
float SpacedW(ImFont* f, float px, const char* s, float spacing) {
    float total = 0;
    int n = 0;
    for (const char* p = s; *p; ++n) {
        unsigned c;
        const int k = ImTextCharFromUtf8(&c, p, nullptr);
        if (k <= 0) break;
        total += TextWRaw(f, px, std::string(p, k).c_str()) + spacing;
        p += k;
    }
    return n ? total - spacing : 0;
}
// Letter-spaced text centred on (cx, cy) at `zoom` (titles that flare or settle).
void SpacedAt(ImFont* f, float px, float cx, float cy, ImU32 col, const char* s, float spacing, float zoom) {
    Spaced(f, px * zoom, cx, cy - px * zoom * .54f, col, s, spacing * zoom, .5f);
}
// Soft halo hugging the strokes: eight faint offset copies (no doubled image).
void SpacedHalo(ImFont* f, float px, float cx, float cy, ImU32 col, const char* s, float spacing, float zoom, float r) {
    if (((col >> 24) & 0xFF) == 0) return;
    for (int i = 0; i < 8; ++i) {
        const float ang = i * .785398f;
        SpacedAt(f, px, cx + r * cosf(ang), cy + r * sinf(ang), col, s, spacing, zoom);
    }
}
// Rank-up, `q` s after the count ends: the old emblem swells and fades, the new one lands in a flash with a ring.
void RankBurst(int from, int to, float cx, float cy, float size, float q, float a) {
    if (q < .3f) LevelIcon(from, cx, cy, size * (1 + .3f * Ease(q / .3f)), (1 - q / .3f) * a);
    if (q >= .12f) { const float n = Clamp01((q - .12f) / .45f); LevelIcon(to, cx, cy, size * (1.3f - .3f * Ease(n)), Ease(n) * a); }
    const float b = Clamp01((q - .1f) / .9f);
    if (b > 0 && b < 1) {
        SoftDot(cx, cy, size * 1.8f, Tint(255, 224, 176, .75f * (1 - Smooth(b)) * std::min(1.f, b * 8) * a));
        const float rr = size * (.36f + .34f * Ease(b)) * g.s, ra = (1 - b) * (1 - b) * a;
        g.dl->AddCircle(g.P(cx, cy), rr, Tint(255, 228, 184, .16f * ra), 64, 7.f * g.s);
        g.dl->AddCircle(g.P(cx, cy), rr, Tint(255, 236, 200, .45f * ra), 64, 1.4f * g.s);
    }
}
}  // namespace

// ============================================================ result page: abyss progress
// Drawn over the native "深夜的进行度" block of the result screen (CS::RewardChaosRateDialog), in its
// layout - measured from a 4K screenshot: title (617,404), depth diamond centred (684,541), bar x 787..1288
// at y 540, "+N" above the bar's right end, "points / next" below it.
// the cover keeps an opaque core (it hides the native block) but has no outline and fades out at its edges.
// A win counts up with a light at the head of the bar and bursts into a new tier; a loss dims the emblem and the bar.
bool AbyssUI::FrameRankPage(bool show,float dt,ImDrawList* dl,ImVec2 screen) {
    using namespace abyss_rank;
    dt=std::min(dt,.1f);pageT_=std::clamp(pageT_+(show?dt/.25f:-dt/.25f),0.f,1.f);
    if(show)pageLife_+=dt;else if(pageT_<=0)pageLife_=0;
    if(pageT_<=0||!dl)return false;
    BeginCanvas(dl,screen);const float a=Ease(pageT_),L=pageLife_;
    RankResult r=page_;if(!havePage_){r={};r.layers=layers;r.before=r.after=points[0];r.settled=false;}
    const bool win=r.settled&&r.victory,lost=r.settled&&!r.victory;
    const float x0=596,y0=400,x1=1324,y1=650;
    SoftBand((x0+x1)/2,(y0+y1)/2,(x1-x0)/2,64,(y1-y0)/2,26,1,1,5,a);
    Text(body_,30,617,404,Alpha(C_TEXT,a),"永夜的进行度",0,0,1,false);
    const uint64_t delta=r.after>=r.before?r.after-r.before:0;
    const float k=win&&delta>0?Ease(Clamp01((L-.4f)/1.3f)):1.f;
    const uint64_t shown=k>=1?r.after:r.before+static_cast<uint64_t>(static_cast<long double>(delta)*k);
    const bool walkerShown=k>=1?r.walkerAfter:r.walkerBefore;
    const int tierBefore=Tier(r.before,r.walkerBefore),tierAfter=Tier(r.after,r.walkerAfter);
    const bool rankUp=win&&tierAfter>tierBefore;
    const float q=L-1.7f;  // the count ends at 1.7 s
    const bool upNow=rankUp&&q>=.12f;
    const int tier=rankUp?(upNow?tierAfter:tierBefore):Tier(shown,walkerShown);
    const int lv=Level(shown),lo=LevelFloor(lv),hi=LevelCeil(lv);
    if(rankUp&&q>=0)RankBurst(tierBefore,tierAfter,684,528,150,q,a);
    else LevelIcon(tier,684,528,150,a,lost?150:255);
    Text(bold_,24,684,606,Alpha(upNow?C_RANKUP:tier==kWalkerTier?C_ABYSS:lost?C_DIM:C_TEXT,a),TierLabel(tier).c_str(),.5f);
    char line[128];
    if(r.curse.on)sprintf_s(line,r.curse.brave?"深渊 %d · 积分 %d（勇敢举动）":"深渊 %d · 积分 %d",r.curse.Level(),r.curse.Points());
    else sprintf_s(line,"难度 Lv.%d · 难度值 %d",abyss::DifficultyLevel(r.layers),abyss::DifficultyPoints(r.layers));
    Text(body_,21,787,481,Alpha(C_DIM,a),line);
    const float bx0=787,bx1=1288,by=536,fw=(bx1-bx0)*(walkerShown?1.f:Clamp01(float(shown-uint64_t(lo))/float(std::max(1,hi-lo))));
    dl_->AddRectFilled(g.P(bx0,by),g.P(bx1,by+8),Tint(40,36,70,.95f*a));
    if(fw>0){
        if(lost)dl_->AddRectFilled(g.P(bx0,by),g.P(bx0+fw,by+8),Tint(96,90,126,a));
        else dl_->AddRectFilledMultiColor(g.P(bx0,by),g.P(bx0+fw,by+8),Tint(120,90,255,a),Tint(200,160,255,a),Tint(200,160,255,a),Tint(120,90,255,a));
        if(win&&k>0&&k<1)SoftDot(bx0+fw,by+4,44,Tint(236,222,255,.95f*a));  // light at the head while it counts
    }
    if(win){const float e=Ease(Clamp01((L-.2f)/.4f));sprintf_s(line,"+ %llu",static_cast<unsigned long long>(delta));Text(body_,30,bx1,439+8*(1-e),Alpha(C_ABYSS,e*a),line,1);}
    if(tier==kWalkerTier)sprintf_s(line,"%llu",static_cast<unsigned long long>(shown));
    else sprintf_s(line,"%llu  /  %d",static_cast<unsigned long long>(shown),hi);
    Text(body_,28,bx1,561,Alpha(lost?C_DIM:C_TEXT,a),line,1);
    std::string note=!r.settled?"没读到这局的结果，这次不计分":r.victory?"胜利，积分已加上":r.abandoned?"中途离开，积分不变":"没有获胜，积分不变";
    if(upNow)note=std::string("等级提升 · ")+TierLabel(tierAfter);
    Text(body_,18,bx0,611,Alpha(upNow?C_RANKUP:!r.settled?C_COST:win?C_ABYSS:C_DIM,a*(upNow?Ease(Clamp01((q-.12f)/.4f)):1.f)),note.c_str());
    return true;
}

// ============================================================ points banner
// no box. Over the top of the result screen a soft-edged dark band opens from a streak of light.
// Win: the emblem lands with a flash, the title flares, the points count up and motes rise; on a new tier the
// emblem bursts into it and "等级提升" appears under the band. Loss: slower and darker, a faint red mist, the
// title sinks in and slowly looms, ash falls; the emblem is dimmed and the points stay as they were.
bool AbyssUI::FrameResult(float dt,ImDrawList* dl,ImVec2 screen) {
    if(!resultOn_)return false;
    dt=std::min(dt,.1f);resultLife_+=dt;
    //  远征结算: it stays while 战绩 shows (resultHold_), goes when 获得的遗物 comes (resultEnd_)
    if(resultEnd_&&resultLife_<8.5f)resultLife_=8.5f;
    const float hold=resultHold_?std::max(8.5f,resultLife_+1):8.5f;
    resultHold_=resultEnd_=false;
    resultT_=std::clamp(resultLife_<hold?resultT_+dt/.4f:resultT_-dt/.6f,0.f,1.f);
    if(resultLife_>=hold&&resultT_<=0){resultOn_=false;return false;}
    if(!dl)return true;
    BeginCanvas(dl,screen);using namespace abyss_rank;
    const RankResult& r=result_;const float a=Ease(resultT_),L=resultLife_;
    const bool win=r.victory,lost=!r.victory&&!r.abandoned;
    const float slow=win?1.f:1.6f;
    const float exitK=L<hold?1.f:a, open=Smooth(L/(.55f*slow))*exitK;
    constexpr float cx=960,cy=158,ex=724,x0=844,x1=1284;
    constexpr float kIcon=176,kTitle=52,kCount0=.9f,kCount=1.3f;

    // band (the loss gets a faint red mist under its core), then the opening streak
    SoftBand(cx,cy,420,330,82*open,44,win?6:5,win?5:3,win?16:8,(win?.84f:.88f)*open);
    if(lost)Img("MENU_FE_Warning",cx-760,cy-86*open,1520,172*open,Tint(255,255,255,.42f*open));
    {const float q=Clamp01(L/(.7f*slow)),len=780*Ease(q),fa=(1-Smooth((q-.35f)/.65f))*exitK;
     const int sr=win?226:lost?206:170,sg=win?206:lost?92:166,sb=win?255:lost?80:186;
     Streak(cx,cy,len,16,sr,sg,sb,.22f*fa);Streak(cx,cy,len,2,sr,sg,sb,.9f*fa);}

    // motes rise on a win; ash (with a few embers on a loss) drifts down otherwise
    if(win){
        const float in=Clamp01((L-.4f)/.6f);
        for(int i=0;i<18&&in>0;++i){
            const float u0=(L-.4f)/3.2f+i/18.f;const int cyc=int(u0);const float u=u0-cyc;
            const unsigned h=unsigned(i*977+cyc*131);
            const float sz=10+14*Hash01(h+7),fa=sinf(3.14159f*u)*.55f*a*in;
            SoftDot(560+800*Hash01(h),cy+66-150*u,sz,Hash01(h+3)<.45f?Tint(255,214,150,fa):Tint(186,156,255,fa));
        }
    }else{
        const float in=Clamp01(L/1.2f);
        for(int i=0;i<20;++i){
            const float u0=L/5.f+i/20.f;const int cyc=int(u0);const float u=u0-cyc;
            const unsigned h=unsigned(i*613+cyc*89);
            const bool ember=lost&&Hash01(h+9)<.3f;
            const float sz=6+8*Hash01(h+5),fa=sinf(3.14159f*u)*(ember?.5f:.35f)*a*in;
            SoftDot(520+880*Hash01(h)+16*sinf(u*5+i),cy-80+190*u,sz,ember?Tint(214,96,64,fa):Tint(150,140,140,fa));
        }
    }

    // emblem over a slowly turning vortex (still and grey on a loss)
    const uint64_t delta=r.after>=r.before?r.after-r.before:0;
    const float k=win&&r.settled&&delta>0?Ease(Clamp01((L-kCount0)/kCount)):1.f;
    const uint64_t shown=k>=1?r.after:r.before+static_cast<uint64_t>(static_cast<long double>(delta)*k);
    const bool walkerShown=k>=1?r.walkerAfter:r.walkerBefore;
    const int tierBefore=Tier(r.before,r.walkerBefore),tierAfter=Tier(r.after,r.walkerAfter);
    const bool rankUp=win&&r.settled&&tierAfter>tierBefore;
    const float q=L-(kCount0+kCount);  // the count has ended
    const bool upNow=rankUp&&q>=.12f;
    ImgRot("VEIL_VORTEX",ex,cy,.40f,win?L*.18f:.6f,win?(r.curse.on?Tint(226,70,92,.42f*open):Tint(170,140,255,.42f*open)):Tint(118,104,126,.24f*open));
    const float eq=Clamp01((L-(win?.15f:.4f))/(win?.6f:1.f)),eA=Ease(eq)*a;
    if(win)SoftDot(ex,cy,300,Tint(214,190,255,.55f*(1-Smooth((L-.15f)/.8f))*Clamp01((L-.1f)/.1f)*a));
    if(rankUp&&q>=0)RankBurst(tierBefore,tierAfter,ex,cy,kIcon,q,eA);
    else LevelIcon(rankUp?tierBefore:Tier(shown,walkerShown),ex,cy,kIcon*(win?1.18f-.18f*Ease(eq):1.f),eA,win?255:150);

    // caption and title: a win flares outward, a loss sinks in and slowly looms
    char line[128];
    if(r.curse.on)sprintf_s(line,"深渊  ·  %d",r.curse.Level());
    else sprintf_s(line,"永夜  ·  难度 Lv.%d",abyss::DifficultyLevel(r.layers));
    Text(body_,20,x0+2,68,Alpha(win?(r.curse.on?IM_COL32(232,160,168,255):IM_COL32(178,162,220,255)):IM_COL32(150,144,150,255),Clamp01((L-.2f*slow)/.5f)*a),line,0,0,1.45f,false);
    const char* title=win?"胜利":"远征结束";
    const float tsp=win?16.f:8.f,tcx=x0+SpacedW(bold_,kTitle,title,tsp)/2,tcy=124;
    const float tq=Ease(Clamp01((L-(win?.3f:.5f))/(win?.5f:1.1f)));
    const float zoom=win?1.06f-.06f*tq:1.f+.035f*Clamp01(L/hold),ty=win?0.f:-10*(1-tq);
    if(win){const float gq=Clamp01((L-.3f)/1.2f);SpacedHalo(bold_,kTitle,tcx,tcy,Tint(255,214,150,.30f*(1-gq)*(1-gq)*tq*a),title,tsp,zoom,3.f);}
    else if(lost)SpacedHalo(bold_,kTitle,tcx,tcy+ty,Tint(150,36,30,.20f*tq*a),title,tsp,zoom,2.5f);
    SpacedAt(bold_,kTitle,tcx,tcy+ty,Alpha(win?IM_COL32(240,224,190,255):IM_COL32(200,190,178,255),tq*a),title,tsp,zoom);
    if(win&&r.settled){
        const float pq=Ease(Clamp01((L-.7f)/.45f));
        sprintf_s(line,"+%llu",static_cast<unsigned long long>(delta));
        Text(bold_,46,x1,98+10*(1-pq),Alpha(C_ABYSS,pq*a),line,1);
    }else{
        const char* note=!r.settled?"这局没有计分":r.abandoned?"积分不变":"输了不扣分";
        Text(body_,22,x1,112,Alpha(win?C_DIM:IM_COL32(176,168,160,255),Ease(Clamp01((L-1.1f)/.8f))*a),note,1);
    }

    // progress line: draws out from the left; while counting a light rides its head
    const int level=Level(shown),lo=LevelFloor(level),hi=LevelCeil(level);
    const float fraction=walkerShown?1.f:Clamp01(float(shown-uint64_t(lo))/float(std::max(1,hi-lo)));
    const float barA=Clamp01((L-.5f*slow)/.6f)*a,grow=Ease(Clamp01((L-.45f*slow)/.7f)),by=184,fw=(x1-x0)*fraction*grow;
    dl_->AddRectFilled(g.P(x0,by-1),g.P(x0+(x1-x0)*grow,by+2),Tint(70,62,104,.6f*barA));
    if(fw>0){
        if(win){
            dl_->AddRectFilledMultiColor(g.P(x0,by-1),g.P(x0+fw,by+2),Tint(120,90,255,barA),Tint(214,184,255,barA),Tint(214,184,255,barA),Tint(120,90,255,barA));
            SoftDot(x0+fw,by,k>0&&k<1?40.f:20.f,Tint(236,222,255,(k>0&&k<1?.95f:.6f)*barA));
        }else dl_->AddRectFilled(g.P(x0,by-1),g.P(x0+fw,by+2),Tint(104,96,132,barA));
    }
    const float lq=Clamp01((L-.6f*slow)/.6f)*a;
    Text(bold_,22,x0,198,Alpha(upNow?C_RANKUP:win?C_TEXT:IM_COL32(180,172,164,255),lq),TierLabel(rankUp?(upNow?tierAfter:tierBefore):Tier(shown,walkerShown)).c_str());
    sprintf_s(line,"积分 %llu",static_cast<unsigned long long>(shown));
    Text(body_,21,x1,199,Alpha(C_DIM,lq),line,1);

    // 等级提升 under the band
    if(rankUp&&q>=.2f){
        const float f=Ease(Clamp01((q-.2f)/.5f)),gq=Clamp01((q-.2f)/.9f);
        const std::string text=std::string("等级提升  ·  ")+TierLabel(tierAfter);
        SoftBand(cx,314,200,240,18*f,22,6,5,16,.84f*f*a);
        SpacedHalo(bold_,30,cx,314,Tint(255,214,150,.32f*(1-gq)*(1-gq)*f*a),text.c_str(),3,1.04f-.04f*f,2.5f);
        SpacedAt(bold_,30,cx,314,Alpha(C_RANKUP,f*a),text.c_str(),3,1.04f-.04f*f);
    }
    return true;
}

// ============================================================ departure veil

bool AbyssUI::FrameDepart(const SortieState& st, float dt, ImDrawList* dl, ImVec2 screen) {
    dt=std::clamp(dt,0.f,.1f);
    if(st.depart==3 && departing_ && !departFrozen_) { departing_=false;departT_=0;failT_=5; }
    // Preview loop: replay with a fixed hold after a short black gap.
    if(debugLoopHold_>0&&!departing_&&(debugLoopGap_+=dt)>=.8f){debugLoopGap_=0;StartNativeDeparture();}
    if(departing_ && !departFrozen_) {
        const float duration=fullDeparturePreview_?20.5f:kVeilIn+kVeilOut;
        // the exit plays once the native screen owns input again.
        // Party all-ready veil: 10 s at most in total, then it plays out even before HeroSelect.
        // no cap on the hand-off hold any more. At 30 s it used to play out and leave the board's still with a status
        constexpr float kPartyMaxHold=10.f-kVeilIn-kVeilOut;
        // 勇敢举动: the veil stays until the last drawn card has turned over (about 5 s at most);
        // before, the intro clock stopped during the hold and the cards froze mid-flight.
        const bool reveal=curse.on&&curse.brave&&curseRevealSeconds&&
            departLife_+departHold_<std::min(curseRevealSeconds(curse.tiers),8.f);
        const bool waiting=reveal||(debugLoopHold_>0?departHold_<debugLoopHold_:
            (departHoldForHandoff_&&handoff_)||(partyHold_&&departHold_<kPartyMaxHold));
        const bool hold=!fullDeparturePreview_&&waiting&&departLife_>=kVeilIn;
        if(hold)departHold_+=dt;
        else departLife_=std::min(duration,departLife_+dt);
        if(departLife_>=duration-.0001f){departing_=false;departHoldForHandoff_=partyHold_=false;}
    }
    departT_=(departing_||departFrozen_)?std::clamp(departT_+dt/.12f,0.f,1.f):0.f;
    if(departT_<=0 || !dl)return false;
    BeginCanvas(dl,screen);
    if(!fullDeparturePreview_){DrawDepartLoading(st);return true;}
    // The authored sequence, kept for the full-length preview.
    const float t=std::min(std::max(0.f,departLife_),20.5f);
    const auto smooth=[](float v){v=std::clamp(v,0.f,1.f);return v*v*(3.f-2.f*v);};
    const float opacity=departT_;
    // Held time only advances the drape loop, so motion stays continuous into the exit.
    const float exit=std::max(0.f,t-18.f), tl=(t<6.f?t-6.f:t<18.f?t-6.f:6.f+exit)+(t>=6.f?departHold_:0.f);
    constexpr float tau=6.2831853071795864769f,horizon=802.f/1080.f;
    const float phase=tau*tl/6.f;
    const float exitFade=1.f-smooth((exit-.4f)/1.9f);
    dl_->AddRectFilled(g.P(0,0),g.P(kW,kH),Tint(0,0,0,opacity));
    constexpr int columns=128,rows=72;
    struct GridPoint {
        float dusk[3], grad[3], haze, drapeGain, below, x, y;
    };
    static const auto grid=[&] {
        std::array<GridPoint,(columns+1)*(rows+1)> points{};
        for(int row=0;row<=rows;++row)for(int column=0;column<=columns;++column){
            const float x=float(column)/columns,y=float(row)/rows;
            const float center=expf(-powf((x-.5f)/.55f,2.f));
            const float wide=expf(-powf((y-horizon)/.13f,2.f));
            const float middle=expf(-powf((y-horizon)/.05f,2.f));
            const float narrow=expf(-powf((y-horizon)/.016f,2.f));
            const float below=smooth((y-horizon)/.05f);
            GridPoint& p=points[row*(columns+1)+column];
            p.x=x;p.y=y;p.below=below;
            const float dim=1.f-.72f*below;
            p.dusk[0]=(6.f+24.f*y+(64.f*wide+70.f*middle+96.f*narrow)*center)*dim;
            p.dusk[1]=(6.f+14.f*y+(40.f*wide+46.f*middle+70.f*narrow)*center)*dim;
            p.dusk[2]=(16.f+30.f*y+(66.f*wide+44.f*middle+46.f*narrow)*center)*dim;
            p.grad[0]=2.f+9.f*y;p.grad[1]=2.f+7.f*y;p.grad[2]=7.f+17.f*y;
            p.haze=expf(-powf((y-horizon)/.05f,2.f))*expf(-powf((x-.5f)/.33f,2.f));
            p.drapeGain=.25f+.75f*powf(y,1.4f);
        }
        return points;
    }();
    std::array<ImU32,(columns+1)*(rows+1)> sky{};
    const float front=-.3f+1.6f*smooth((t-.7f)/3.6f);
    for(size_t index=0;index<grid.size();++index){
        const GridPoint& p=grid[index];
        float dr=0.f,total=0.f;
        for(const V65Drape& term:kV65Drape){
            const float motion=term.a+term.direction*phase;
            dr+=term.amplitude*sinf(tau*term.f*p.x+1.8f*sinf(term.g*p.y+motion)+motion);
            total+=term.amplitude;
        }
        dr=(dr/total)*p.drapeGain;
        const float haze=p.haze*(.85f+.15f*sinf(phase));
        const float pos=std::max(0.f,dr),dim=1.f-.6f*p.below;
        const float night[3]={
            (p.grad[0]*(1.f+.35f*dr)+7.f*pos+30.f*haze)*dim,
            (p.grad[1]*(1.f+.35f*dr)+5.f*pos+22.f*haze)*dim,
            (p.grad[2]*(1.f+.35f*dr)+16.f*pos+54.f*haze)*dim};
        float rgb[3];
        if(t<6.f){
            float fold=0.f;
            for(int i=0;i<4;++i)fold+=sinf(tau*kV65Fold[i].frequency*p.x+kV65Fold[i].phase+.4f*t)/(1.f+i);
            const float wave=front+.07f*fold;
            const float density=1.f/(1.f+expf(-std::clamp((wave-p.y)/.045f,-30.f,30.f)));
            const float lip=expf(-powf((wave-p.y)/.035f,2.f));
            const float duskWeight=smooth(t/1.1f)*(1.f-density);
            const float nightWeight=(.1f+.9f*smooth((t-.4f)/2.2f))*density;
            for(int c=0;c<3;++c)rgb[c]=(p.dusk[c]*duskWeight+night[c]*nightWeight)*(1.f-.15f*lip);
        }else for(int c=0;c<3;++c)rgb[c]=night[c]*(t<18.f?1.f:exitFade);
        sky[index]=Tint(int(std::lround(std::clamp(rgb[0],0.f,255.f))),
                        int(std::lround(std::clamp(rgb[1],0.f,255.f))),
                        int(std::lround(std::clamp(rgb[2],0.f,255.f))),opacity);
    }
    for(int row=0;row<rows;++row)for(int column=0;column<columns;++column){
        const int top=row*(columns+1)+column,bottom=top+columns+1;
        dl_->AddRectFilledMultiColor(g.P(column*kW/columns,row*kH/rows),
            g.P((column+1)*kW/columns,(row+1)*kH/rows),
            sky[top],sky[top+1],sky[bottom+1],sky[bottom]);
    }
    // Stars retain the authored seed, phase and seven by seven Gaussian footprint.
    const float starGain=t<6.f?(.1f+.9f*smooth((t-.4f)/2.2f)):t<18.f?1.f:exitFade;
    for(const V65Star& star:kV65Star){
        const float cx=star.x*959.f,cy=star.y*539.f;
        const int ix=int(cx),iy=int(cy);
        if(iy<3||ix<3||iy+4>540||ix+4>960)continue;
        float localGain=starGain;
        if(t<6.f){
            float fold=0.f;
            for(int i=0;i<4;++i)fold+=sinf(tau*kV65Fold[i].frequency*star.x+
                kV65Fold[i].phase+.4f*t)/(1.f+i);
            const float wave=front+.07f*fold;
            const float density=1.f/(1.f+expf(-std::clamp((wave-star.y)/.045f,-30.f,30.f)));
            const float lip=expf(-powf((wave-star.y)/.035f,2.f));
            localGain*=density*(1.f-.15f*lip);
        }
        const float pulse=star.brightness*(.55f+.45f*sinf(star.speed*phase+star.phase));
        for(int sy=-3;sy<=3;++sy)for(int sx=-3;sx<=3;++sx){
            const float gaussian=expf(-((sx+ix-cx)*(sx+ix-cx)+(sy+iy-cy)*(sy+iy-cy))/(2.f*.75f*.75f));
            const float alpha=std::clamp(gaussian*pulse*localGain*opacity,0.f,1.f);
            if(alpha<.004f)continue;
            dl_->AddRectFilled(g.P((ix+sx)*2.f,(iy+sy)*2.f),g.P((ix+sx+1)*2.f,(iy+sy+1)*2.f),
                Tint(150,150,190,alpha));
        }
    }
    const Sprite& title=sp_->Get("V65_FINAL_TYPE");
    if(title){
        const auto slice=[&](float x0,float y0,float x1,float y1,float destX,float destY,ImU32 color){
            dl_->AddImage(title.tex,g.P(destX,destY),g.P(destX+x1-x0,destY+y1-y0),
                {x0/1920.f,y0/1080.f},{x1/1920.f,y1/1080.f},color);
        };
        const float titleExit=t>=18.f?exit:0.f;
        for(int i=0;i<4;++i){
            const auto part=kV65Title[i];
            if(t<6.f){
                const float sil=smooth((t-.9f-.12f*std::abs(i-1.5f))/.9f);
                const float f=smooth((t-2.3f-.18f*i)/1.f);
                if(sil>0.f)slice(float(part.x0),698,float(part.x1),764,float(part.x0),698,Tint(5,5,12,sil*opacity));
                if(f>0.f)for(int y=698;y<764;y+=2){
                    const float v=(763.f-(y+.5f))/66.f, advance=f*1.25f;
                    const float lit=smooth((advance-v)/.12f);
                    const float edge=expf(-powf((advance-v-.05f)/.06f,2.f))*(1.f-f);
                    if(lit>0.f)slice(float(part.x0),float(y),float(part.x1),float(std::min(y+2,764)),float(part.x0),float(y),
                        Tint(255,255,255,lit*opacity));
                    if(edge>.01f)slice(float(part.x0),float(y),float(part.x1),float(std::min(y+2,764)),float(part.x0),float(y),
                        Tint(255,214,160,std::min(1.f,.8f*edge)*opacity));
                }
            }else{
                const float e=t<18.f?0.f:smooth((titleExit-.25f-.12f*i)/1.1f);
                slice(float(part.x0),698,float(part.x1),764,float(part.x0),698-14.f*e,
                    Tint(int(255.f*(1.f-.35f*e)+.35f*e*89.f),
                         int(255.f*(1.f-.35f*e)+.35f*e*102.f),
                         int(255.f*(1.f-.35f*e)+.35f*e*153.f),(1.f-e)*opacity));
            }
        }
        // Authored line reveal, two-sided pulse, idle shimmer, and closing mask.
        const float lineEntry=t<6.f?smooth((t-2.8f)/.8f):1.f;
        const float lineExit=t>=18.f?1.f-smooth((titleExit-1.4f)/.4f):1.f;
        const float radius=330.f*smooth((t-2.8f)/1.f);
        const float loopP=fmodf(tl/6.f+100.f,1.f);
        const float close=t>=18.f?smooth((titleExit-.3f)/1.4f):0.f;
        for(int x=kV65Line.x0;x<kV65Line.x1;x+=4){
            const float center=x+2.f;
            const float pulse=t<6.f?1.f+1.6f*expf(-powf((fabsf(center-960.f)-radius)/40.f,2.f))*(1.f-smooth((t-3.4f)/.6f)):1.f;
            const float shimmer=t>4.5f?1.f+.9f*sinf(3.14159265358979323846f*loopP)*
                expf(-powf((center-(640.f+640.f*loopP))/70.f,2.f)):1.f;
            const float mask=t>=18.f?smooth((330.f*(1.f-close)-fabsf(center-960.f))/30.f):1.f;
            const float glow=t>=18.f?1.f+1.4f*close*expf(-powf((center-960.f)/(60.f+200.f*(1.f-close)),2.f)):1.f;
            const float alpha=std::clamp(lineEntry*lineExit*mask*opacity,0.f,1.f);
            if(alpha>0.f){
                slice(float(x),794,float(std::min(x+4,kV65Line.x1)),812,float(x),794,
                    Tint(255,255,255,alpha));
                const float boost=std::max(0.f,pulse*shimmer*glow-1.f);
                if(boost>.01f)slice(float(x),794,float(std::min(x+4,kV65Line.x1)),812,float(x),794,
                    Tint(255,255,255,std::min(boost,1.f)*alpha));
            }
        }
        const float latinIn=smooth((t-3.2f)/1.3f),latinOut=t>=18.f?1.f-smooth(titleExit/.9f):1.f;
        for(const auto& part:kV65Latin){
            const float center=.5f*(part.x0+part.x1);
            const float dx=t<6.f?(center-960.f)*.6f*(1.f-latinIn):0.f;
            const float dy=t>=18.f?-4.f*(1.f-latinOut):0.f;
            slice(float(part.x0),766,float(part.x1),788,float(part.x0)+dx,766+dy,
                Tint(255,255,255,powf(latinIn,1.4f)*latinOut*opacity));
        }
        for(int i : {1,3}){
            const auto part=kV65Tally[i];
            const float in=smooth((t-3.9f-.16f*i)/.8f);
            const float out=t>=18.f?1.f-smooth(titleExit/.9f):1.f;
            slice(float(part.x0),850,float(part.x1),888,float(part.x0),850+8.f*(1.f-in)-4.f*(1.f-out),
                Tint(255,255,255,in*out*opacity));
        }
        for(int i=0;i<6;++i){
            const auto dot=kV65Dots[i];
            const float p=fmodf(2.f*tl/6.f-i/8.f+100.f,1.f);
            const float blink=.28f+.72f*powf(.5f-.5f*cosf(tau*p),1.5f);
            const float in=smooth((t-5.f-.1f*i)/.4f);
            const float out=t>=18.f?1.f-smooth(titleExit/.9f):1.f;
            slice(float(dot.x0),906,float(dot.x1),938,float(dot.x0),906,Tint(255,255,255,in*out*blink*opacity));
        }
    }
    // Tally remains live game data; the three authored groups stagger separately.
    char group[3][64];
    sprintf_s(group[0],"难度 Lv.%d",abyss::DifficultyLevel(layers));
    sprintf_s(group[1],"难度值 %d",abyss::DifficultyPoints(layers));
    sprintf_s(group[2],"胜利积分 +%llu",static_cast<unsigned long long>(abyss::WinPoints(layers)));
    for(int i=0;i<3;++i){
        const int segment=i*2;
        const float in=smooth((t-3.9f-.16f*segment)/.8f);
        const float out=t>=18.f?1.f-smooth(exit/.9f):1.f;
        Text(body_,24,.5f*(kV65Tally[segment].x0+kV65Tally[segment].x1),
             850.f+8.f*(1.f-in)-4.f*(1.f-out),Alpha(C_ABYSS,in*out*opacity),group[i],.5f);
    }
    const char* status=st.depart==2?"出击":
        !st.effectsReady?(curse.on?"正在准备深渊":"正在准备永夜"):(curse.on?"正在前往深渊":"正在前往永夜");
    const float statusIn=smooth((t-4.6f)/.8f),statusOut=t>=18.f?1.f-smooth(exit/.9f):1.f;
    Text(body_,20,.5f*(kV65Status.x0+kV65Status.x1),906.f-4.f*(1.f-statusOut),
         Alpha(C_BLUE,statusIn*statusOut*opacity),status,.5f);
    return true;
}

// Loading screen after 确定: the night field, a slowly turning vortex, the 踏入永夜 type and
// the run summary, held until the game's own screen takes over, then pulled into the night.
void AbyssUI::DrawDepartLoading(const SortieState& st) {
    if(curse.on&&sp_->Get("SY_VEIL_FIELD")){DrawAbyssLoading(st);return;}
    const auto smooth=[](float v){v=std::clamp(v,0.f,1.f);return v*v*(3.f-2.f*v);};
    const float life=std::max(0.f,departLife_),clock=life+departHold_;
    const float out=smooth((life-kVeilIn)/kVeilOut);
    const float opacity=departT_*(1.f-out);
    dl_->AddRectFilled(g.P(0,0),g.P(kW,kH),Tint(0,0,0,opacity));
    // Night field: fades up from black and settles from a slight zoom, then breathes.
    const float fieldIn=smooth(life/.7f);
    if(const Sprite& field=sp_->Get("VEIL_FIELD")){
        const float zoom=1.06f-.05f*smooth(life/1.8f)+.012f*sinf(clock*.23f)+.04f*out;
        const float half=.5f/zoom;
        dl_->AddImage(field.tex,g.P(0,0),g.P(kW,kH),{.5f-half,.5f-half},{.5f+half,.5f+half},Tint(255,255,255,fieldIn*opacity));
    }
    const Sprite& glow=sp_->Get("VEIL_GLOW");
    const auto bloom=[&](float x,float y,float rx,float ry,ImU32 col){
        if(glow)dl_->AddImage(glow.tex,g.P(x-rx,y-ry),g.P(x+rx,y+ry),{0,0},{1,1},col);
    };
    // Vortex: two counter-turning layers over a violet bloom; the exit draws it inward.
    constexpr float cx=960.f,cy=372.f;
    const float vortexIn=smooth((life-.1f)/1.1f),pull=1.f+.45f*out*out;
    const float pulse=.5f+.5f*sinf(clock*1.3f);
    bloom(cx,cy,560.f*pull,470.f*pull,Tint(96,70,220,(.30f+.06f*pulse)*vortexIn*opacity));
    ImgRot("VEIL_VORTEX",cx,cy,1.22f*(.9f+.1f*vortexIn)*pull,-.05f*clock+.9f,Tint(255,255,255,.3f*vortexIn*opacity));
    ImgRot("VEIL_VORTEX",cx,cy,.98f*(.86f+.14f*vortexIn)*pull,.11f*clock,Tint(255,255,255,vortexIn*opacity));
    bloom(cx,cy,70.f,70.f,Tint(0,0,0,.7f*vortexIn*opacity));
    // Motes rise through the field.
    if(glow)for(unsigned i=0;i<56;++i){
        const float h1=Hash01(i*3+1),h2=Hash01(i*3+2),h3=Hash01(i*3+3);
        constexpr float span=1240.f;
        const float y=1110.f-fmodf(clock*(16.f+34.f*h2)+h1*span,span);
        const float x=60.f+1800.f*h3+28.f*sinf(clock*(.25f+.35f*h1)+float(i));
        const float r=2.f+6.f*h2*h2;
        const float a=(.2f+.6f*h1)*smooth((1110.f-y)/180.f)*smooth((y+20.f)/260.f)*(.65f+.35f*sinf(clock*(1.f+h3)+h2*6.f));
        bloom(x,y,r*2.4f,r*2.4f,Tint(196,178,255,a*fieldIn*opacity));
    }
    // Title from the authored type, enlarged, glyphs rising in turn.
    const Sprite& type=sp_->Get("V65_FINAL_TYPE");
    constexpr float titleScale=1.55f,titleY=700.f,titleH=66.f*titleScale;
    bloom(960.f,titleY+titleH*.5f,420.f,120.f,Tint(6,4,18,.55f*fieldIn*opacity));
    if(curse.on){   // the authored type says 踏入永夜; 深渊 sets its own words in the same place
        const char* word="踏入深渊";
        const float in=smooth((life-.35f)/.6f);
        Text(uitext::Display(bold_),titleH*.86f,960.f,titleY+4.f+14.f*(1.f-in)-10.f*out,Tint(236,228,255,in*opacity),word,.5f);
        const float latinIn=smooth((life-.8f)/.6f);
        Text(body_,22.f,960.f,titleY+titleH+12.f,Alpha(C_DIM,.85f*latinIn*opacity),"INTO THE ABYSS",.5f);
    }else if(type){
        const auto slice=[&](float x0,float y0,float x1,float y1,float scale,float spread,float destY,float alpha){
            if(alpha<=.003f)return;
            const float dx=960.f+(x0-960.5f)*scale+spread;
            dl_->AddImage(type.tex,g.P(dx,destY),g.P(dx+(x1-x0)*scale,destY+(y1-y0)*scale),
                {x0/1920.f,y0/1080.f},{x1/1920.f,y1/1080.f},Tint(255,255,255,alpha));
        };
        for(int i=0;i<4;++i){
            const auto part=kV65Title[i];
            const float in=smooth((life-.35f-.1f*i)/.6f);
            slice(float(part.x0),698,float(part.x1),764,titleScale,0,titleY+14.f*(1.f-in)-10.f*out,in*opacity);
        }
        const float latinIn=smooth((life-.8f)/.6f);
        for(const auto& part:kV65Latin)
            slice(float(part.x0),766,float(part.x1),788,1.2f,(.5f*(float(part.x0)+float(part.x1))-960.5f)*.35f*(1.f-latinIn),
                  titleY+titleH+16.f,.85f*latinIn*opacity);
    }
    // Divider opens from a small diamond at the centre.
    const float lineIn=smooth((life-.95f)/.7f);
    if(lineIn>0.f){
        const float halfW=330.f*lineIn,y=titleY+titleH+66.f;
        const ImU32 mid=Tint(190,170,255,.7f*lineIn*opacity),edge=Tint(190,170,255,0);
        dl_->AddRectFilledMultiColor(g.P(960.f-halfW,y),g.P(960.f,y+1.5f),edge,mid,mid,edge);
        dl_->AddRectFilledMultiColor(g.P(960.f,y),g.P(960.f+halfW,y+1.5f),mid,edge,edge,mid);
        dl_->AddQuadFilled(g.P(960.f,y-5.f),g.P(965.f,y+.75f),g.P(960.f,y+6.5f),g.P(955.f,y+.75f),Tint(220,206,255,lineIn*opacity));
    }
    // Run summary: labels dim, values in the 永夜 violet.
    char level[24],points[24],reward[32];
    if(curse.on){
        sprintf_s(level,"%d",curse.Level());sprintf_s(points,"%d",curse.Points());
        sprintf_s(reward,"×%.2f",shenyuan::MurkMult(curse.RewardTotal()));
    }else{
        sprintf_s(level,"Lv.%d",abyss::DifficultyLevel(layers));
        sprintf_s(points,"%d",abyss::DifficultyPoints(layers));
        sprintf_s(reward,"+%llu",static_cast<unsigned long long>(abyss::WinPoints(layers)));
    }
    const struct {const char* label;const char* value;} groups[]={{curse.on?"深渊":"难度",level},{curse.on?"积分":"难度值",points},{curse.on?"暗痕":"胜利积分",reward}};
    constexpr float labelPx=24.f,valuePx=28.f,gap=10.f,sep=64.f;
    float total=sep*2;
    for(const auto& item:groups)total+=TextW(body_,labelPx,item.label)+gap+TextW(bold_,valuePx,item.value);
    const float summaryIn=smooth((life-1.1f)/.6f),summaryY=titleY+titleH+96.f+8.f*(1.f-summaryIn);
    float x=960.f-total*.5f;
    for(int i=0;i<3;++i){
        Text(body_,labelPx,x,summaryY+4.f,Alpha(C_DIM,summaryIn*opacity),groups[i].label);
        x+=TextW(body_,labelPx,groups[i].label)+gap;
        Text(bold_,valuePx,x,summaryY,Alpha(C_ABYSS,summaryIn*opacity),groups[i].value);
        x+=TextW(bold_,valuePx,groups[i].value);
        if(i<2){bloom(x+sep*.5f,summaryY+19.f,4.f,4.f,Tint(176,142,255,summaryIn*opacity));x+=sep;}
    }
    // Loading mark, bottom right like the game's own: a small turning vortex and the status.
    const float markIn=smooth((life-.6f)/.6f);
    constexpr float mx=1806.f,my=992.f;
    bloom(mx,my,48.f,48.f,Tint(110,84,230,.45f*markIn*opacity));
    ImgRot("VEIL_VORTEX",mx,my,66.f/768.f,1.9f*clock,Tint(255,255,255,markIn*opacity));
    const char* status=st.depart==2?"出击":!partyHold_&&!st.effectsReady?(curse.on?"正在准备深渊":"正在准备永夜"):(curse.on?"正在前往深渊":"正在前往永夜");
    Text(body_,24,mx-58.f,my-17.f,Alpha(C_TEXT,markIn*opacity),status,1.f);
}


// 深渊's loading screen: the same timing as 永夜's, its own look. Looking down into the abyss, a pit
// ring turning over its crimson glow, the 深渊 seal of this level slowly turning around it, embers
// rising out of the depth; 踏入深渊 rises glyph by glyph; the exit sinks everything into the pit.
void AbyssUI::DrawAbyssLoading(const SortieState& st) {
    const auto smooth=[](float v){v=std::clamp(v,0.f,1.f);return v*v*(3.f-2.f*v);};
    const float life=std::max(0.f,departLife_),clock=life+departHold_;
    const float out=smooth((life-kVeilIn)/kVeilOut);
    const float opacity=departT_*(1.f-out);
    dl_->AddRectFilled(g.P(0,0),g.P(kW,kH),Tint(0,0,0,opacity));
    // The pit sits at v .421 of SY_VEIL_FIELD; the view is shifted so it lands on cy.
    constexpr float cx=960.f,cy=410.f,pitV=.421f;
    const float fieldIn=smooth(life/.7f);
    if(const Sprite& field=sp_->Get("SY_VEIL_FIELD")){
        const float zoom=1.15f-.05f*smooth(life/1.8f)+.012f*sinf(clock*.21f)+.10f*out;
        const float half=.5f/zoom,cv=std::clamp(pitV+(.5f-cy/kH)/zoom,half,1.f-half);
        dl_->AddImage(field.tex,g.P(0,0),g.P(kW,kH),{.5f-half,cv-half},{.5f+half,cv+half},Tint(255,255,255,fieldIn*opacity));
    }
    const Sprite& glow=sp_->Get("VEIL_GLOW");
    const auto bloom=[&](float x,float y,float rx,float ry,ImU32 col){
        if(glow)dl_->AddImage(glow.tex,g.P(x-rx,y-ry),g.P(x+rx,y+ry),{0,0},{1,1},col);
    };
    const float ringIn=smooth((life-.1f)/1.2f),sink=1.f-.55f*out*out;
    const float pulse=.5f+.5f*sinf(clock*1.1f);
    bloom(cx,cy,520.f*sink,430.f*sink,Tint(150,26,58,(.30f+.08f*pulse)*ringIn*opacity));
    ImgRot("SY_VEIL_EYE",cx,cy,1.18f*(.92f+.08f*ringIn)*sink,.04f*clock+.6f,Tint(255,255,255,.28f*ringIn*opacity));
    ImgRot("SY_VEIL_EYE",cx,cy,.86f*(.88f+.12f*ringIn)*sink,-.09f*clock,Tint(255,255,255,ringIn*opacity));
    // The seal of this level (the 深渊 page's dial, same colour rule), turning very slowly around the hole.
    if(const Sprite& seals=sp_->Get("SY_SEALS")){
        const int level=curse.Level(),band=std::min(level/4,3);
        const float sealIn=smooth((life-.45f)/.9f),S=300.f*sink*(.94f+.06f*sealIn),ang=-.025f*clock;
        const Rgb lr=Mix(AbyssLevelRgb(level),{255,255,255},.3f);
        const ImVec4 c{lr.r,lr.g,lr.b,0};
        const float u0=band/4.f+.5f/seals.w,u1=(band+1)/4.f-.5f/seals.w,cs=cosf(ang),sn=sinf(ang);
        const auto P=[&](float x,float y){return g.P(cx+x*cs-y*sn,cy+x*sn+y*cs);};
        const float h=S*.5f;
        bloom(cx,cy,S*.62f,S*.62f,Tint(int(c.x*.6f),int(c.y*.25f),int(c.z*.35f),.35f*sealIn*opacity));
        dl_->AddImageQuad(seals.tex,P(-h,-h),P(h,-h),P(h,h),P(-h,h),{u0,0},{u1,0},{u1,1},{u0,1},
                          Tint(int(c.x),int(c.y),int(c.z),.5f*sealIn*opacity));
    }
    bloom(cx,cy,78.f*sink,78.f*sink,Tint(0,0,0,.8f*ringIn*opacity));
    // Embers rise out of the depth and drift aside.
    if(glow)for(unsigned i=0;i<48;++i){
        const float h1=Hash01(i*3+1),h2=Hash01(i*3+2),h3=Hash01(i*3+3);
        constexpr float span=1240.f;
        const float y=1110.f-fmodf(clock*(14.f+30.f*h2)+h1*span,span);
        const float x=60.f+1800.f*h3+30.f*sinf(clock*(.22f+.3f*h1)+float(i));
        const float r=1.6f+5.f*h2*h2;
        const float a=(.2f+.6f*h1)*smooth((1110.f-y)/180.f)*smooth((y+20.f)/260.f)*(.6f+.4f*sinf(clock*(1.2f+h3)+h2*6.f));
        bloom(x,y,r*2.4f,r*2.4f,Tint(255,128+int(60*h3),110,a*fieldIn*opacity));
    }
    // 踏入深渊, each glyph rising out of a red haze in turn.
    constexpr float titleY=700.f,titlePx=88.f,track=22.f;
    bloom(960.f,titleY+titlePx*.5f,430.f,120.f,Tint(10,2,8,.6f*fieldIn*opacity));
    {
        const char* glyphs[]={"踏","入","深","渊"};
        float w=-track;
        ImFont* const big=uitext::Display(bold_);
        for(const char* gph:glyphs)w+=TextW(big,titlePx,gph)+track;
        float x=960.f-w*.5f;
        for(int i=0;i<4;++i){
            const float in=smooth((life-.35f-.12f*i)/.65f),gw=TextW(big,titlePx,glyphs[i]);
            bloom(x+gw*.5f,titleY+titlePx*.55f,gw*.9f,titlePx*.62f,Tint(190,30,60,.32f*in*opacity));
            Text(big,titlePx,x,titleY+16.f*(1.f-in)-10.f*out,Tint(246,226,232,in*opacity),glyphs[i]);
            x+=gw+track;
        }
        const float latinIn=smooth((life-.8f)/.6f);
        Text(body_,22.f,960.f,titleY+titlePx+18.f,Tint(214,170,184,.8f*latinIn*opacity),"INTO  THE  ABYSS",.5f);
    }
    const float lineIn=smooth((life-.95f)/.7f);
    if(lineIn>0.f){
        const float halfW=330.f*lineIn,y=titleY+titlePx+66.f;
        const ImU32 mid=Tint(226,140,160,.7f*lineIn*opacity),edge=Tint(226,140,160,0);
        dl_->AddRectFilledMultiColor(g.P(960.f-halfW,y),g.P(960.f,y+1.5f),edge,mid,mid,edge);
        dl_->AddRectFilledMultiColor(g.P(960.f,y),g.P(960.f+halfW,y+1.5f),mid,edge,edge,mid);
        dl_->AddQuadFilled(g.P(960.f,y-5.f),g.P(965.f,y+.75f),g.P(960.f,y+6.5f),g.P(955.f,y+.75f),Tint(246,196,210,lineIn*opacity));
    }
    // 勇敢举动: the drawn curses turn over on both sides of the pit
    if(curse.brave&&curseReveal)curseReveal(dl_,screen_,curse.tiers,clock,opacity);   // the whole clock: it keeps going while the veil holds
    char level[24],points[24],reward[32];
    sprintf_s(level,"%d",curse.Level());sprintf_s(points,"%d",curse.Points());
    sprintf_s(reward,"×%.2f",shenyuan::MurkMult(curse.RewardTotal()));
    const struct {const char* label;const char* value;} groups[]={{"深渊",level},{"积分",points},{"暗痕",reward}};
    constexpr float labelPx=24.f,valuePx=28.f,gap=10.f,sep=64.f;
    float total=sep*2;
    for(const auto& item:groups)total+=TextW(body_,labelPx,item.label)+gap+TextW(bold_,valuePx,item.value);
    const float summaryIn=smooth((life-1.1f)/.6f),summaryY=titleY+titlePx+96.f+8.f*(1.f-summaryIn);
    float x=960.f-total*.5f;
    for(int i=0;i<3;++i){
        Text(body_,labelPx,x,summaryY+4.f,Alpha(C_DIM,summaryIn*opacity),groups[i].label);
        x+=TextW(body_,labelPx,groups[i].label)+gap;
        Text(bold_,valuePx,x,summaryY,Tint(240,160,176,summaryIn*opacity),groups[i].value);
        x+=TextW(bold_,valuePx,groups[i].value);
        if(i<2){bloom(x+sep*.5f,summaryY+19.f,4.f,4.f,Tint(240,140,160,summaryIn*opacity));x+=sep;}
    }
    // Loading mark, bottom right: a small turning pit and the status.
    const float markIn=smooth((life-.6f)/.6f);
    constexpr float mx=1806.f,my=992.f;
    bloom(mx,my,48.f,48.f,Tint(170,34,70,.45f*markIn*opacity));
    ImgRot("SY_VEIL_EYE",mx,my,72.f/768.f,-1.6f*clock,Tint(255,255,255,markIn*opacity));
    const char* status=st.depart==2?"出击":!partyHold_&&!st.effectsReady?"正在准备深渊":"正在前往深渊";
    Text(body_,24,mx-58.f,my-17.f,Alpha(C_TEXT,markIn*opacity),status,1.f);
}

#include "abyss_party_ui.inc"
#include "abyss_party_invite.inc"
#include "abyss_cheat_vote.inc"
#include "abyss_lan_ui.inc"
#include "abyss_lottery_ui.inc"
#include "abyss_quest_ui.inc"
#include "abyss_record_ui.inc"
