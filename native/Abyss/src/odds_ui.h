// 出征设置 page: opened from NPC's menu and F7's 对局 page; one setting for 深夜 / 永夜 / 深渊. Two tabs:
//  特异地形  six cards (the terrain's own piece of the game's map) switched on or off, and how often a special terrain comes;
//  夜王 a column per lord: its 夜王 on top, its 永夜之王 under it (the
//            game has none for 布德奇冥 and 史柴格斯); pick one, set how often it comes. One draw picks among all eighteen.
// Every card says its chance. Full screen in the 遗物 page's look; the settings live in the host (dll_main keeps them).
#pragma once
#include <algorithm>
#include <functional>
#include "abyss_ui.h"
#include "lord_model.h"
#include "terrain_model.h"

class SpriteBank;
struct ImFont;
struct ImDrawList;

class OddsUI {
public:
    enum Page : int { Terrain, Lords, kPages };
    void Init(const SpriteBank* sp, ImFont* body, ImFont* bold) { sp_ = sp; body_ = body; bold_ = bold; }
    void Open();
    void Close();
    // Edits have already gone through onChange. Drop the modal before routing
    // this frame to the departure screen, without waiting for the Back fade.
    void YieldToDeparture() { visible_ = closing_ = false; }
    bool Visible() const { return visible_; }
    void Frame(const UiInput&, float dt, ImDrawList*, ImVec2 screen);
    terrain::Settings terrain;       // the host loads them before Open; onChange after every edit
    lords::Settings lords;
    terrain::Draw draw = terrain::SampleDraw();   // the numbers on the cards
    lords::Draw lordDraw = lords::SampleDraw();
    std::function<void()> onChange;
    std::function<void(AbyssUiCue)> onCue;
    // preview shots
    void DebugPage(int p) { page_ = std::min(p, int(Lords)); tabFrom_ = TabX(page_); tabT_ = tabFade_ = 1; Home(); selX_ = -1; }
    void DebugFocus(int row, int col) { row_ = row; col_ = col; keys_ = true; if (LordPage() && row < 2 && Entry(row, col) >= 0) sel_ = Entry(row, col); }
    void DebugSelect(int entry) { sel_ = entry; selX_ = -1; }
    void DebugSkipIntro() { openT_ = 1; SnapLit(); }
private:
    struct Fade { float back, head, body; };
    Fade Layers() const;
    static float TabX(int p);
    void Emit(AbyssUiCue c) { if (onCue) onCue(c); }
    void Input(const UiInput& in);
    void SwitchPage(int p);
    void Toggle(int k);
    void SetTier(int t);
    void Select(int entry);
    void SetLevel(int lv);
    void SnapLit();
    void DrawBackground(float a);
    void DrawHeader(float a);
    void DrawTerrain(float a);
    void DrawTier(float a);
    void DrawLords(float a);
    void DrawLordCell(int lord, int r, float a);
    void DrawLevels(float a);
    void DrawFooter(float a);
    bool LordPage() const { return page_ == Lords; }
    // the 夜王 page: column = lord 0..9, row 0 its 夜王, row 1 its 永夜之王 (-1: none); the chips are the row after
    static int Entry(int r, int lord) { return r == 0 ? lord : lords::EntryOfRow(lord + 10); }
    int ChipRow() const { return LordPage() ? 2 : 1; }
    int Cards() const { return LordPage() ? lords::kPlain : terrain::kKinds; }
    int Chips() const { return LordPage() ? lords::kLevels : terrain::kTiers; }
    void Home() { row_ = LordPage() ? int(sel_ >= lords::kPlain) : 0; col_ = LordPage() ? lords::Lord(sel_) : 0; }
    const SpriteBank* sp_ = nullptr;
    ImFont* body_ = nullptr; ImFont* bold_ = nullptr;
    bool visible_ = false, closing_ = false, keys_ = false, pad_ = false;
    float openT_ = 0, time_ = 0, tabT_ = 1, tabFade_ = 1, tabFrom_ = 0;
    int page_ = Terrain, tabDir_ = 0;
    int row_ = 0, col_ = 0;            // keys: the cards' row(s), then the chips under them (ChipRow)
    int sel_ = 0;                      // 夜王: the entry the chips set
    int hoverCard_ = -1, hoverRow_ = 0, hoverChip_ = -1, hoverTab_ = -1;
    float lit_[terrain::kKinds]{};     // each terrain card's on-ness, eased
    float shown_[terrain::kSlots]{};   // the chances as drawn, eased (they roll to the new value)
    float litL_[lords::kLords]{};
    float shownL_[lords::kLords]{};
    float pop_[lords::kLords]{};       // a card just changed: a short flash
    float deny_ = 0;                   // the last lord can't go off: the chip shakes
    float selX_ = -1;                  // the marker under the picked lord's column, eased (-1: snap)
    ImVec2 mouse_{-1, -1};
};
