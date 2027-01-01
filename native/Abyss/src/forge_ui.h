// the forge's own controls:
//  · Switch: 重随已有词条 开 / 关 on the native forge menu (the volcano's and 命运武器's), under its weapon grid. 4 / L3 or a click.
//    NightreignTerrainFavor.dll says when the menu is up and holds the state (forge_switch_abi.h). Never owns input.
//  · Pick: 命运武器, after a stage: the weapon's three affixes, one of them rolls again. Core says when (fate_reroll_abi.h, at a grace)
//    and what the weapon has; the choice goes back to it. Owns the input while it is up.
// Art: abyss_forge.pak (FG_*, cut from the game's menu sheets; not in this repository), abyss_weapons.pak (weapon_art.h); the rest in abyss_ui.pak.
#pragma once
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <windows.h>
#include "abyss_ui.h"
#include "fate_reroll_abi.h"
#include "forge_icons.generated.h"
#include "forge_names.generated.h"
#include "forge_switch_abi.h"
#include "ui_draw.h"
#include "weapon_art.h"

namespace forgeui {

inline constexpr float kPxPerEm = 1.437f;   // ImGui's size is the line box (loading_tips.h)

class Switch {
public:
    // The native menu, 1920x1080 virtual px (uidraw): the grid's columns start at x 106 and 212, its last row ends at y 719, the key
    // guides start at y 1000. Between two of its hairlines, like the rows of its weapon panel.
    static constexpr float kCy = 800, kH = 60, kL = 80, kR = 720, kTextX = 118, kEm = 25, kGap = 24, kKey = 30, kPadKey = 36;

    // Once per frame, before the idle check; true while a frame must be built.
    bool Update(const forge_switch_abi::View& v, bool fresh, bool blocked, const UiInput& in, ImVec2 screen) {
        const ULONGLONG now = GetTickCount64();
        const float dt = last_ ? std::min(float(now - last_) / 1000.f, .1f) : 0.f;
        last_ = now;
        const bool want = fresh && !blocked && v.serial;
        if (want) {
            if (v.serial != view_.serial) on_ = v.on ? 1.f : 0.f; else if (v.on != view_.on) flash_ = 1;
            view_ = v;
        }
        a_ = std::clamp(a_ + (want ? dt / .18f : -dt / .15f), 0.f, 1.f);
        on_ = std::clamp(on_ + (view_.on ? dt : -dt) / .14f, 0.f, 1.f);
        flash_ = std::max(0.f, flash_ - dt / .4f);
        if (in.padUsed) { pad_ = true; sony_ = in.padSony; } else if (in.keyUsed || in.mouseMoved || in.click || in.forgeKey) pad_ = false;
        bool hover = false;
        if (want && a_ > .5f) {
            hover = Over(in.mouse, screen);
            if (in.forgeKey || in.forgePad || (hover && in.click)) flip_ = view_.serial;
        }
        hover_ = std::clamp(hover_ + (hover ? dt : -dt) / .12f, 0.f, 1.f);
        return a_ > 0;
    }
    // The menu whose switch was pressed this frame (once; 0 = none) and what it asks for.
    std::uint32_t TakeFlip(std::uint32_t& on) { const std::uint32_t s = flip_; flip_ = 0; on = view_.on ? 0u : 1u; return s; }
    bool Up() const { return a_ > 0; }
    float Right() const { return right_; }   // the end of its words (the UI test)

    void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body, ImFont* bold) {
        if (a_ <= 0) return;
        uidraw::Begin(dl, sp, screen);
        using namespace uidraw;
        const float a = Ease(a_), k = Ease(on_), h = hover_, p = flash_ * flash_, y0 = kCy - kH / 2, y1 = kCy + kH / 2, lit = .3f * h + .5f * p;
        const ImU32 back = Tint(7 + int(26 * lit), 9 + int(36 * lit), 18 + int(70 * lit), .62f * a), none = back & 0x00FFFFFF;
        const float x0 = kL + 40, x1 = kL + (kR - kL) * .6f;
        dl->AddRectFilledMultiColor(g.P(kL, y0), g.P(x0, y1), none, back, back, none);
        dl->AddRectFilled(g.P(x0, y0), g.P(x1, y1), back);
        dl->AddRectFilledMultiColor(g.P(x1, y0), g.P(kR, y1), back, none, none, back);
        for (const float y : {y0, y1}) Img("MENU_In_Line_00", kL + 4, y - 2, kR - kL - 40, 4, Tint(255, 255, 255, (.85f + .15f * lit) * a));
        const float px = kEm * kPxPerEm;
        const auto put = [&](ImFont* f, float x, ImU32 c, const std::string& s) {
            const float ty = kCy - .54f * px;
            dl->AddText(f, px * g.s, g.P(x + 1, ty + 1.5f), Tint(0, 0, 0, .78f * a), s.c_str());
            dl->AddText(f, px * g.s, g.P(x, ty), c, s.c_str());
            return f->CalcTextSizeA(px, FLT_MAX, 0, s.c_str()).x;
        };
        const auto mix = [](int off, int on, float t) { return int(float(off) + float(on - off) * t); };
        float x = kTextX;
        x += put(body, x, Tint(mix(184, 232, k) + int(10 * h), mix(188, 234, k) + int(10 * h), mix(202, 242, k), a), abyss_i18n::Tr("重随已有词条")) + kGap;
        const std::string on = abyss_i18n::Tr("开"), off = abyss_i18n::Tr("关");
        const float w = std::max(bold->CalcTextSizeA(px, FLT_MAX, 0, on.c_str()).x, bold->CalcTextSizeA(px, FLT_MAX, 0, off.c_str()).x);   // the key stays put
        put(bold, x, Tint(mix(140, 120, k), mix(146, 176, k), mix(160, 255, k), a), view_.on ? on : off);
        x += w + kGap;
        const float ks = pad_ ? kPadKey : kKey;
        Img(pad_ ? sony_ ? "KG_PS_L3" : "KG_XboxSeries_L3" : "KG_Key_4", x, kCy - ks / 2, ks, ks, Tint(255, 255, 255, a));
        right_ = x + ks;
    }

private:
    bool Over(ImVec2 mouse, ImVec2 screen) const {
        if (mouse.x < 0 || screen.x <= 0 || screen.y <= 0) return false;
        const float s = std::min(screen.x / uidraw::kW, screen.y / uidraw::kH);
        const ImVec2 m{(mouse.x - (screen.x - uidraw::kW * s) * .5f) / s, (mouse.y - (screen.y - uidraw::kH * s) * .5f) / s};
        return uidraw::Hit(m, kL, kCy - kH / 2, (right_ > 0 ? right_ + 16 : 480.f) - kL, kH);
    }
    forge_switch_abi::View view_{};
    std::uint32_t flip_ = 0;
    float a_ = 0, on_ = 0, flash_ = 0, hover_ = 0, right_ = 0;
    bool pad_ = false, sony_ = false;
    ULONGLONG last_ = 0;
};

class Pick {
public:
    // The scene goes dark, the weapon on its quality's slot
    // as the game's own menus show it, its name on the lit line, its three affixes under it, the native row cursor on the chosen one.
    // A button under the affixes gives this reroll up; Q closes and keeps it.
    static constexpr float kCx = 960, kW = 470, kL = kCx - kW / 2, kSlotY = 330, kSlot = .5f, kNameCy = 495, kLineY = 430, kTop = 546, kStep = 50;
    static constexpr float kIconX = kL + 14, kIcon = 30, kTextX = kL + 58, kTextR = kL + kW - 14, kBtnY = kTop + 3 * kStep + 14, kBtnH = 42, kBtnW = 196, kKeysCy = kBtnY + kBtnH + 32;
    static constexpr float kName = 32, kLess = 28, kSmall = 24, kLeast = 21, kKeyPx = 28;
    static constexpr int kGiveUp = 3;   // the button, after the three affixes   // an affix's size: down to kLess on one line, then two at kSmall, or as many as it needs at kLeast
    static constexpr float kArm = .35f;       // nothing is taken while it comes up: a press meant for the game must not roll
    static constexpr ULONGLONG kAnswer = 1000;   // Core answers a choice on its next update

    // Once per frame, before anything else reads the input. true while a frame must be built.
    bool Update(const fate_reroll_abi::View& v, bool fresh, bool blocked, const UiInput& in, ImVec2 screen) {
        const ULONGLONG now = GetTickCount64();
        const float dt = last_ ? std::min(float(now - last_) / 1000.f, .1f) : 0.f;
        last_ = now;
        const bool want = fresh && !blocked && v.shown && v.serial;
        up_ = want;
        if (want) {
            if (v.serial != view_.serial || a_ <= 0) { t_ = 0; sent_ = 0; flash_ = 0; said_ = -1; view_ = v; sel_ = First(); }
            else if (v.version != view_.version) { if (v.rolls != view_.rolls) { flash_ = 1; sent_ = 0; } else if (v.left != view_.left) sent_ = 0; view_ = v; }
        }
        a_ = std::clamp(a_ + (want ? dt / .22f : -dt / .18f), 0.f, 1.f);
        t_ += dt; flash_ = std::max(0.f, flash_ - dt / .9f);
        if (in.padUsed) { pad_ = true; sony_ = in.padSony; } else if (in.keyUsed || in.mouseMoved || in.click) pad_ = false;
        if (want && t_ >= kArm) Input(in, screen, now);
        for (int i = 0; i < 4; ++i) rowT_[i] = std::clamp(rowT_[i] + (i == Lit() ? dt : -dt) / .12f, 0.f, 1.f);
        return a_ > 0;
    }
    bool Owns() const { return up_; }        // it takes every key and the mouse
    bool Done() const { return view_.rolls && !view_.left; }   // the last one is rolled: only its result shows
    int Selected() const { return sel_; }
    const fate_reroll_abi::View& Shown() const { return view_; }
    // A choice made this frame (once): the panel's serial (0 = none), slot 0..2, fate_reroll_abi::Back or Skip.
    std::uint32_t TakePick(std::uint32_t& slot) { if (said_ < 0) return 0; slot = std::uint32_t(said_); said_ = -1; return view_.serial; }
    AbyssUiCue TakeCue(bool& any) { any = cued_; cued_ = false; return cue_; }

    void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body, ImFont* bold) {
        if (a_ <= 0) return;
        uidraw::Begin(dl, sp, screen);
        using namespace uidraw;
        const float a = Ease(a_), hit = flash_ * flash_;
        (void)bold;
        dl->AddRectFilled({0, 0}, screen, Tint(4, 5, 10, .4f * a));
        Img("FG_SHADE", kCx - 520, 30, 1040, 1020, Tint(255, 255, 255, a));
        Img("MENU_In_Cursor_00", kCx - 257, kLineY, 514, 111, Tint(255, 255, 255, .8f * a));
        static constexpr const char* kSlots[5] = {"YY_RARITY_00", "YY_RARITY_01", "MENU_In_RaritySlot_02", "MENU_In_RaritySlot_03", "MENU_In_RaritySlot_10"};   // white .. gold, red
        const float sx = kCx - 122 * kSlot, w = 244 * kSlot, h = 278 * kSlot;   // the art's own square starts 78 px down
        if (hit > 0) Img("YY_GLOW", sx - 56, kSlotY - 56, w + 112, h + 112, Tint(150, 180, 255, .5f * hit * a));
        Img(kSlots[std::min<std::uint32_t>(view_.grade, 4)], sx, kSlotY - 78 * kSlot, 392 * kSlot, 356 * kSlot, Tint(255, 255, 255, a));
        const std::string art = weapon_art::Key(view_.icon);
        if (view_.icon && sp->Get(art.c_str())) Img(art.c_str(), sx + 2, kSlotY + (h - w) / 2, w - 3, w - 3, Tint(255, 255, 255, a));
        else ImgFit("REROLL_EMBLEM", kCx, kSlotY + h / 2, 74, Tint(255, 255, 255, .8f * a));
        const std::string weapon = view_.weaponName[0] && Known(body, view_.weaponName) ? view_.weaponName : abyss_i18n::Tr("命运武器");
        const float wpx = FitPx(body, 36, weapon, kW - 20, 24);
        TextDraw(body, wpx, kCx, kNameCy - .54f * wpx * uitext::scale, Tint(240, 238, 232, a), weapon.c_str(), .5f);
        for (int i = 0; i < 3; ++i) {
            const float y0 = kTop + kStep * float(i), cy = y0 + kStep / 2, s = Ease(rowT_[i]);
            const bool rolled = view_.rolled == std::uint32_t(i + 1);
            const float f = rolled ? std::max(hit, Done() ? .62f : 0.f) : 0.f, dim = Locked(i) || (Done() && i != Lit()) ? .42f : 1.f;
            if (s > 0) {   // the native row cursor: a pale wash in its lit frame
                const ImU32 l = Tint(96, 124, 196, .42f * s * a), m = Tint(96, 124, 196, .18f * s * a), r = Tint(96, 124, 196, .27f * s * a);
                dl->AddRectFilledMultiColor(g.P(kL, y0 + 3), g.P(kL + kW * .6f, y0 + kStep - 3), l, m, m, l);
                dl->AddRectFilledMultiColor(g.P(kL + kW * .6f, y0 + 3), g.P(kL + kW, y0 + kStep - 3), m, r, r, m);
                Img3H("MENU_In_Cursor_03", kL, y0 + 3, kW, kStep - 6, Tint(255, 255, 255, s * a), 21, 21, 883, 119, 21, 21);
            }
            if (f > 0) Img("FG_SPARK", kL - 14, cy - 42, kW + 28, 84, Tint(255, 255, 255, f * a));
            if (i < 2 && s <= 0 && rowT_[i + 1] <= 0) Img("MENU_In_Line_00", kL, y0 + kStep - 1.5f, kW, 3, Tint(255, 255, 255, .5f * a));
            if (view_.affix[i] && view_.affix[i] != ~0u) Icon(view_.affix[i], kIconX + kIcon / 2, cy, kIcon * (1 + .15f * (rolled ? hit : 0.f)), Tint(255, 255, 255, dim * a));
            const float gold = rolled ? std::max(hit, Done() ? 1.f : 0.f) : 0.f;
            const auto mix = [&](int plain, int lit, int won) { return int(plain + (lit - plain) * s + (won - lit) * gold * s); };
            Affix(body, Name(body, i), cy, Tint(mix(210, 246, 255), mix(208, 245, 238), mix(202, 241, 196), dim * a));
        }
        if (Done()) return;
        const float s = Ease(rowT_[kGiveUp]), bx = kCx - kBtnW / 2;
        const std::string word = abyss_i18n::Tr("放弃重随");
        const float px = FitPx(body, 29, word, kBtnW - 20, 20);
        dl->AddRectFilled(g.P(bx + 2, kBtnY + 2), g.P(bx + kBtnW - 2, kBtnY + kBtnH - 2), Tint(int(16 + 80 * s), int(20 + 104 * s), int(36 + 160 * s), (.62f - .26f * s) * a));
        Img3H("MENU_In_Cursor_03", bx, kBtnY, kBtnW, kBtnH, Tint(int(150 + 105 * s), int(160 + 95 * s), int(190 + 65 * s), (.5f + .5f * s) * a), 21, 21, 883, 119, 20, 20);
        TextDraw(body, px, kCx, kBtnY + kBtnH / 2 - .54f * px * uitext::scale, Tint(int(210 + 36 * s), int(208 + 37 * s), int(202 + 39 * s), a), word.c_str(), .5f);
        Keys(body, a);
    }
    // The name as drawn: the game's own words, or English when its language has letters the fonts here do not.
    std::string Name(ImFont* f, int i) const {
        const std::uint32_t id = view_.affix[i];
        if (!id || id == ~0u) return "—";
        if (view_.name[i][0] && Known(f, view_.name[i])) return view_.name[i];
        const auto* at = std::lower_bound(std::begin(kAffixNames), std::end(kAffixNames), id, [](const AffixName& x, std::uint32_t v) { return x.id < v; });
        return at != std::end(kAffixNames) && at->id == id ? at->en : "—";
    }

private:
    static bool Known(ImFont* f, const char* n) {
        for (const char* p = n; *p;) { unsigned c = 0; const int k = ImTextCharFromUtf8(&c, p, nullptr); if (k <= 0) break; if (c != ' ' && c != 0x3000 && !f->IsGlyphInFont(ImWchar(c))) return false; p += k; }
        return true;
    }
    static float FitPx(ImFont* f, float px, const std::string& s, float w, float least) {   // px, or as small as it takes; never under `least`
        const float have = f->CalcTextSizeA(px * uitext::scale, FLT_MAX, 0, s.c_str()).x;
        return have > w ? std::max(least, px * w / have) : px;
    }
    static void Affix(ImFont* f, const std::string& s, float cy, ImU32 c) {
        using namespace uidraw;
        const float w = kTextR - kTextX, one = FitPx(f, kName, s, w, 1);
        if (one >= kLess) { TextDraw(f, one, kTextX, cy - one * uitext::scale * .54f, c, s.c_str()); return; }
        float px = kSmall;
        auto lines = WrapRaw(f, px, s.c_str(), w);
        if (lines.size() > 2) lines = WrapRaw(f, px = kLeast, s.c_str(), w);
        const float step = px * std::max(1.f, uitext::scale) * .98f, y = cy - step * float(lines.size() - 1) / 2 - px * uitext::scale * .54f;
        for (size_t k = 0; k < lines.size(); ++k) TextDraw(f, px, kTextX, y + step * float(k), c, lines[k].c_str());
    }
    bool Locked(int i) const { return i != kGiveUp && (view_.locked >> i) & 1u; }
    int First() const { for (int i = 0; i < 3; ++i) if (!Locked(i)) return i; return kGiveUp; }
    int Lit() const { return Done() && view_.rolled ? int(view_.rolled) - 1 : sel_; }   // the framed card
    void Cue(AbyssUiCue c) { cue_ = c; cued_ = true; }
    void Step(int d) { for (int k = 1; k <= 4; ++k) { const int i = (sel_ + d * k + 8) % 4; if (!Locked(i)) { if (i != sel_) Cue(AbyssUiCue::Navigate); sel_ = i; return; } } }
    void Say(int slot, ULONGLONG now) { said_ = slot; sent_ = now; }
    void Input(const UiInput& in, ImVec2 screen, ULONGLONG now) {
        if (sent_ && now - sent_ < kAnswer) return;
        sent_ = 0;
        const bool ok = in.confirm || in.commit;   // commit = F, the game's own key for it
        if (Done()) { if (ok || in.back || in.click) Say(fate_reroll_abi::Back, now); return; }
        if (in.up) Step(-1); else if (in.down) Step(1);
        bool click = false, back = false;
        if (in.mouse.x >= 0 && screen.x > 0 && screen.y > 0) {
            const float s = std::min(screen.x / uidraw::kW, screen.y / uidraw::kH);
            const ImVec2 m{(in.mouse.x - (screen.x - uidraw::kW * s) * .5f) / s, (in.mouse.y - (screen.y - uidraw::kH * s) * .5f) / s};
            for (int i = 0; i < 4; ++i) if (!Locked(i) && (i == kGiveUp ? uidraw::Hit(m, kCx - kBtnW / 2, kBtnY, kBtnW, kBtnH) : uidraw::Hit(m, kL, kTop + kStep * float(i), kW, kStep))) {
                if ((in.mouseMoved || in.click) && i != sel_) { sel_ = i; Cue(AbyssUiCue::Navigate); }
                click = in.click;
            }
            if (in.click && hit_[0][2] > 0 && uidraw::Hit(m, hit_[0][0], hit_[0][1], hit_[0][2], hit_[0][3])) click = true;
            if (in.click && hit_[1][2] > 0 && uidraw::Hit(m, hit_[1][0], hit_[1][1], hit_[1][2], hit_[1][3])) back = true;
        }
        if (in.back || back) { Cue(AbyssUiCue::Cancel); Say(fate_reroll_abi::Back, now); }
        else if ((ok || click) && sel_ == kGiveUp) { Cue(AbyssUiCue::Cancel); Say(fate_reroll_abi::Skip, now); }
        else if ((ok || click) && !Locked(sel_)) { Cue(AbyssUiCue::Confirm); Say(sel_, now); }
    }
    // The affix's own icon (the game's status icons, AttachEffectParam.statusIconId).
    static void Icon(std::uint32_t id, float cx, float cy, float size, ImU32 c) {
        const auto* at = std::lower_bound(std::begin(kAffixIcons), std::end(kAffixIcons), id, [](const AffixIcon& x, std::uint32_t v) { return x.id < v; });
        const int cell = at != std::end(kAffixIcons) && at->id == id ? at->cell : 0;
        const float u = 1.f / kIconCols, v = 1.f / kIconRows, u0 = u * float(cell % kIconCols), v0 = v * float(cell / kIconCols);
        uidraw::Img("FG_ICONS", cx - size / 2, cy - size / 2, size, size, c, {u0, v0}, {u0 + u, v0 + v});
    }
    void Keys(ImFont* body, float a) {   // the native key guide: icon, colon, word; more than one reroll left: how many
        using namespace uidraw;
        const char* key[2] = {pad_ ? sony_ ? "FG_KEY_CROSS" : "FG_KEY_A" : "KG_Key_F", pad_ ? sony_ ? "FG_KEY_CIRCLE" : "FG_KEY_B" : "KG_Key_Q"};
        std::string word[2] = {":" + std::string(abyss_i18n::Tr(sel_ == kGiveUp ? "确定" : "重随")), ":" + std::string(abyss_i18n::Tr("返回"))};
        if (view_.left > 1 && sel_ != kGiveUp) word[0] += " ×" + std::to_string(view_.left);
        const auto width = [&](const std::string& s) { return 28 + body->CalcTextSizeA(kKeyPx * uitext::scale, FLT_MAX, 0, s.c_str()).x; };
        const float w[2] = {width(word[0]), width(word[1])};
        float x = kCx - (w[0] + 34 + w[1]) / 2;
        for (int i = 0; i < 2; ++i) {
            Img(key[i], x, kKeysCy - 13, 26, 26, Tint(255, 255, 255, a));
            TextDraw(body, kKeyPx, x + 28, kKeysCy - kKeyPx * uitext::scale * .54f, Tint(228, 226, 220, a), word[i].c_str());
            hit_[i][0] = x - 8; hit_[i][1] = kKeysCy - 20; hit_[i][2] = w[i] + 16; hit_[i][3] = 40;
            x += w[i] + 34;
        }
    }
    fate_reroll_abi::View view_{};
    float a_ = 0, t_ = 0, flash_ = 0, rowT_[4]{}, hit_[2][4]{};
    int sel_ = 0, said_ = -1;
    bool up_ = false, pad_ = false, sony_ = false, cued_ = false;
    AbyssUiCue cue_ = AbyssUiCue::Navigate;
    ULONGLONG last_ = 0, sent_ = 0;
};

}  // namespace forgeui
