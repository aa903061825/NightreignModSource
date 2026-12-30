// 夜咒 screen: 出击准备 (stackable curses → 层数; relics always count), 英雄天赋 (each hero's own round map: 绝招, 技艺,
// 能力, 属性; the hero-exclusive relic effects live here now) and 成就. Every hero spends the whole 夜烬等级 on its own
// tree and keeps its own 预设. Same canvas, sprites and palette as AbyssUI; the old
// 永夜 screen stays untouched.
#pragma once
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include "imgui.h"
#include "abyss_ui.h"
#include "yongye_model.h"
#include "plan_code.h"   //  导入's list (plan::Listed)
#include "ui_guide.h"    //  新手引导
class SpriteBank;
struct GearLook;   // a 出击 option as the game shows an item (yongye_ui.cpp)

class YongyeUI {
public:
    inline static int frameStyle = 8;   // Preview styles: 1 drawn rim, 2 YY_RING, 3–5 YY_RING_A–C, 6–7 雾 (YY_SMOKE_A/B), 8 星脉 (in-game default).
    void Init(const SpriteBank*, ImFont* body, ImFont* bold, const std::wstring& iniPath);
    void Open();
    void Close();
    bool Visible() const { return visible_; }
    void Frame(const UiInput&, float dt, ImDrawList*, ImVec2 screen);
    // icons the loaded abyss_ui.pak holds at other cells (an older pak) / does not hold; -1 = no hashes (log only)
    int iconMoved = -1, iconMissing = -1;

    yongye::CurseSet curses = 0;
    yongye::Progress progress;
    int hero = 0;               // the hero going out (its build is shown first)
    bool relics = true;         // kept for the ini and onCommit: relics always count beside the 天赋
    int Layers() const { return yongye::LayersOf(curses); }
    bool designNotes = false;   // design review: show where each effect comes from
    // 字号 (the pill at the footer's right, ini TextScale in percent). The windows
    // (a node's card, the hover tip, the pickers, 属性, the dialogs, the toast) draw scaled by it about their corner, text and
    // frame together, so nothing wraps differently; a window that would not fit the map takes less.
    static constexpr int kTextSteps = 3;
    static constexpr int kTextPct[kTextSteps] = {100, 115, 130};
    int textStep = 0;
    float TextScale() const { return kTextPct[std::clamp(textStep, 0, kTextSteps - 1)] / 100.f; }
    std::function<bool(int layers, yongye::CurseSet, bool relics)> onCommit;
    std::function<void(AbyssUiCue)> onCue;
    void Reload() { Load(); }   // in game: read the ini again without opening, for the talent flags
    void Store() { Save(); }   // after the fields above were set from outside (Open() reloads the ini)
    // After a run with the current curses and hero: pays 夜烬 (stage = bosses beaten, 3 = cleared), records the
    // clear, grants achievements and shows the summary.
    void ShowResult(int stage);
    // 预设: per hero, its whole tree
    static constexpr int kPresets = yongye::kPresets;
    struct Preset { bool used = false; yongye::Build build; bool deckSet = false; std::vector<uint32_t> deck; };   //  deck: its 潜在能力卡池; not deckSet (older, imported) = using it leaves the pool alone
    Preset presets[yongye::kHeroCount][kPresets];
    //the 查看 panel (relic_ui) draws a
    // build's nodes and cards as this page does, and at 选角 makes a preset hero h's build.
    void Lend(int h, const yongye::Build* b);   // until Lend(-1, nullptr): what is drawn reads hero h with build b
    void DrawNodeLent(int id, float x, float y, float size, float a) { DrawNode(id, x, y, size, a, false); }
    void DrawOptionLent(int id, int opt, float x, float y, float size, float a);   // one option a 多选 node took, lit
    float DrawTipLent(int id, int opt, float right, float top, float bottom, float a, bool draw);   // 星脉's card (its height)
    // the 天赋树 page's own map of hero h with build b fitted into x0..x1 / y0..y1, without the branch titles and node names
    // (the panel names the branches, the card a node); hover: the node under the mouse / keys (its path lights up as on the page)
    void DrawMapLent(int h, const yongye::Build& b, float x0, float y0, float x1, float y1, int hover, float t, float a);
    int NodeAtLent(int h, const yongye::Build& b, float x0, float y0, float x1, float y1, ImVec2 m, ImVec2* at = nullptr);
    // node id's card on that map, where the 天赋树 page puts its tip (beside the node away from the middle, else under / over it)
    void DrawMapTipLent(int h, const yongye::Build& b, int id, float x0, float y0, float x1, float y1, float a);
    int PresetOf(int h) const;                       // the preset hero h's build equals (-1: none)
    std::string PresetLine(int h, int i) const;      // as the 预设 rows say it ("空" when unused)
    std::string BuildLine(int h, const yongye::Build& b) const { Preset p; p.used = true; p.build = b; return PresetSummaryOf(h, p); }
    bool UsePreset(int h, int i);                    // false: empty, or above the 夜烬等级
    bool PutPreset(int h, int i, const yongye::Build& b);   //  方案 套用到: b becomes preset i (any 夜烬等级; using it checks)
    //kPresets 3 → 5, and a name for each 天赋预设
    // and each 器皿 (relic_ui's 遗物预设), kept in the ini (UTF-8 as hex); empty = the default name. Custom names are drawn by
    // Windows (drawName): the UI font only holds our own literals.
    static constexpr int kVesselNames = 5, kNameChars = 12;
    std::string presetName[yongye::kHeroCount][kPresets], vesselName[yongye::kHeroCount][kVesselNames];
    static const char* PresetDefault(int i);   // 预设一 … 预设五
    void RenamePreset(int h, int i, const std::string& n);
    void RenameVessel(int h, int v, const std::string& n);
    static bool SameDeck(std::vector<uint32_t> a, std::vector<uint32_t> b) { std::sort(a.begin(), a.end()); std::sort(b.begin(), b.end()); return a == b; }   // in any order
    bool UseBuild(int h, const yongye::Build& b, const std::vector<uint32_t>* deck = nullptr);
    //  导入: a 方案码's 天赋 (Ctrl+V, the 预设 window's 导入) into the build in
    // use or over a 预设; the page turns to the plan's hero first
    void ImportText(const std::string& text);
    //the window lists the 方案 library's plans that carry a 天赋
    // (onPlanList: relic_ui's own, 网页, 收藏), the clipboard's first. paste: Ctrl+V (no 方案码 there: a toast, no window)
    void ImportOpen(const std::string& text, bool paste);
    std::function<std::vector<plan::Listed>(int hero)> onPlanList;
    //保存为方案 in the 预设 window: relic_ui's dialog over this page
    // (false: nothing to save; its toast comes back by Note). While it is up the page gets no input and its foot says footOver.
    std::function<bool(int hero)> onSavePlan;
    const char* footOver = nullptr; bool footOverPad = false;
    void Note(const std::string& t, bool warn) { toast_ = t; toastT_ = 2.2f; toastWarn_ = warn; }
    // a name in the player's script (relic_ui's Windows strips); unset: our font
    std::function<float(const std::string& n, float x, float cy, float px, ImU32 col, float maxW)> drawName;

    // preview / screenshots
    void DebugImport(const std::string& code, int to) { ImportText(code); if (imp_) { if (to >= 0) impTo_ = std::min(to, kPresets); impT_ = 1; } }
    void DebugImportDo() { if (imp_) ImportDo(); }
    void DebugImportPick(int sel, int col) { if (imp_ && sel >= 0) { ImportPick(sel, false); impCol_ = col; impT_ = 1; } }
    void DebugNaming(int row, const std::string& text) { if (fly_ == kFlyPreset && row >= 0 && row < kPresets) { nameRow_ = row; nameText_ = text; } }
    void DebugSkipIntro() { openT_ = 1; tabFade_ = 1; }
    //  新手引导 (ui_guide.h): on the 天赋树's first opening; [Guide] tree in this ini (the host's EldenNR-Abyss.ini)
    std::wstring guideIni;
    void DebugGuide(int step) { GuideStart(step); guide_.t = guide_.in = 1; }   // preview: that step, settled
    void DebugGuideDue() { guideForce_ = true; }                               // preview: as a first opening
    void DebugTab(int t) { SetTab(std::clamp(t, 0, int(kTabs) - 1)); tabFade_ = 1; tabT_ = 1; }
    void DebugRow(int r) { row_ = std::clamp(r, 0, yongye::kCurseCount + 1); achFocus_ = std::clamp(r, 0, yongye::kAchCount - 1); }
    void DebugNode(int id) { nodeFocus_ = id; camSnap_ = true; tipT_ = 1; tipKeys_ = true; listKeys_ = false; }
    void DebugCam(float x, float y) { camTarget_ = cam_ = {x, y}; }
    void DebugZoom(float z) { zoom_ = zoomTarget_ = z; }
    void DebugLook(float z, float fx, float fy);   //  preview: zoom z on the point fx, fy of the tree's bounds
    void DebugDialog(int kind = 0, int target = -1) {
        dialog_ = true; dialogKind_ = kind; dialogT_ = 1; dialogFocus_ = 0;
        if (kind == kDialogSwitch) { switchTo_ = target; switchFrom_ = yongye::BlockedBy(progress.build[heroView_], target); }
    }
    void DebugResultAt(float t) { resT_ = t; res_.shownLevel = 1 << 30; }
    void DebugHover(int id) { debugHover_ = id; }   // screenshots of the hover tip
    int debugHover_ = -1;
    void DebugDirMenu() { dirMenu_ = true; dirMenuT_ = 1; }   // screenshots of the 方向 menu
    void DebugPin(int k) { dirPin_ = k; }
    void DebugLevel(int lv) { statLv_ = std::clamp(lv, 1, 30); }   // the level of the 属性 window / the 转职 table
    void DebugDir(int k) {
        dirMenu_ = true; dirMenuT_ = 1;
        route_ = k;
        if (!RouteMode() && k >= 0 && k < yongye::kDirCount[heroView_]) { OpenFly(kFlyDir, k, false); flyT_ = 1; }
        dirPin_ = k;
    }
    void DebugTextStep(int s) { textStep = std::clamp(s, 0, kTextSteps - 1); }
    void DebugHero(int h);   // with that hero's own start view, as ViewHero gives it
    void DebugFly(int kind, int target, int row) { OpenFly(kind, target, true); flyRow_ = row; flyT_ = 1; }
    void DebugDeck(int tab, int card) { DeckShow(tab); if (card >= 0) { deckRow_ = card; deckKeys_ = true; } }   // 潜在能力卡池: that tab, on that card
    std::vector<uint32_t> deckOut[yongye::kHeroCount];   //  潜在能力卡池: the 潜在能力 each hero has taken out (goods)

    // kFlyDetail = a node's window (target = slot), kFlyDir = a direction's window (target = its index);
    // kFlyStats = the 属性 window off the map's middle
    enum { kFlyNone = 0, kFlyChoice = 1, kFlyPreset = 2, kFlyDetail = 3, kFlyDir = 4, kFlyStats = 5, kFlyDeck = 6 };   //  kFlyDeck = 潜在能力卡池
    enum { kDialogSortie = 0, kDialogReset = 1, kDialogSwitch = 2 };

private:
    friend struct DeckFixture;   // tools/deck_test.cpp
    enum { kTabSetup = 0, kTabHero = 1, kTabAch = 2, kTabs = 3 };

    void Load(); void Save(); void Emit(AbyssUiCue c) { if (onCue) onCue(c); }
    void Toast(const char* text, bool warn = false) { toast_ = text; toastT_ = 2.2f; toastWarn_ = warn; }
    //  新手引导: 天赋点, the middle, 出击, 预设; due = start once the page is in
    uiguide::Guide guide_;
    bool guideDue_ = false, guideForce_ = false;
    ImVec2 guideMouse_{-1e4f, -1e4f};
    void GuideStart(int from);
    bool GuideFrame(const UiInput& in);         // before the page's input; true = it took this frame's input
    bool ArmBox(int arm, float* r) const;       // where branch arm's nodes and title are on the screen now
    bool NodeBox(int id, float* r) const;       // where node id and its name are on the screen now
    void SetTab(int t);
    bool TreeTab() const { return tab_ == kTabHero; }
    // input
    void InputSetup(const UiInput&, ImVec2 m);
    void InputTree(const UiInput&, ImVec2 m);
    void InputAch(const UiInput&, ImVec2 m);
    void InputDialog(const UiInput&, ImVec2 m);
    void InputResult(const UiInput&, ImVec2 m);
    bool InputTools(const UiInput&, ImVec2 m);   // hero switch, 预设, 重置本页 on the tab row; true = consumed
    void ToggleCurse(int i);
    void AddNode(int id);
    void SubNode(int id);
    void SwitchSet();   // the 换选择 dialog said yes: clear the set member that shut switchTo_ (and all under it), take switchTo_
    void Refunded(const yongye::Build& before, int id);   // toast what a change took back besides id
    const yongye::Def& D(int id) const { return progress.DefAt(heroView_, id); }
    const yongye::Build& B() const { return progress.build[heroView_]; }
    yongye::Rank V(int id) const { return progress.build[heroView_].v[id]; }
    void ViewHero(int h);
    void ResetPage();
    // the flyout: a small panel that opens beside a 自选 node or the 预设 button; many options → a grid
    void OpenFly(int kind, int target, bool keys);
    void CloseFly() { fly_ = kFlyNone; flyTarget_ = -1; nameRow_ = -1; }   // a pinned direction stays (the 方向 menu sets and clears it)
    bool InputFly(const UiInput&, ImVec2 m);     // true = consumed
    void FlyAct(int row, int col);
    void FlyDrop(int row);   // one copy of a 多选 option back
    int FlyRows() const;
    struct FlyGeo { float x, y, w, h, rowY, rowH; int cols; float cellW, detailY, pane; float k = 1; };   // pane: the card right of a picker's rows; k: 字号 (drawn scaled by k about x, y)
    static ImVec2 FlyLocal(const FlyGeo& L, ImVec2 m) { return {L.x + (m.x - L.x) / L.k, L.y + (m.y - L.y) / L.k}; }   // the mouse in the window's own units
    FlyGeo FlyLayout() const;
    bool FlyOwnerHit(ImVec2 m) const;
    void DrawFly(float a);
    //  潜在能力卡池 (yongye_deck.inc): tabs on the left, the tab's cards on the right (columns read downwards), one press
    // takes a card out of this hero's orbs or puts it back; the card under the cursor is described below them
    static constexpr int kDeckMax = 128;
    bool DeckNode(int id) const;                                // the node that opens it
    static int DeckTabCount();
    bool DeckOut(uint32_t goods) const { for (uint32_t g : deckOut[heroView_]) if (g == goods) return true; return false; }
    int DeckLeft(int gold) const;                               // how many more may go: 0 purple orbs, 1 gold orbs
    int DeckCards(int tab, int* out) const;                     // indices into yongye_deck::kCards
    void DeckShow(int row);
    void DeckToggle(uint32_t goods);
    ImVec4 DeckCell(const FlyGeo& L, int k, int n) const;       // where card k of n sits (x, y, w, h)
    ImVec4 DeckAll(const FlyGeo& L) const;                      // the 全部放回 button
    float DeckHeight() const;
    bool InputDeck(const UiInput&, ImVec2 m, ImVec2 mo, const FlyGeo& L, bool inside);
    void DrawDeck(float a);
    void SavePreset(int i);
    void LoadPreset(int i);
    std::string PresetSummary(const Preset& p) const { return PresetSummaryOf(heroView_, p); }
    std::string PresetSummaryOf(int h, const Preset&) const;
    // drawing
    void DrawBackground(float a);
    void DrawHeader(float a);
    // The talent page stands alone, with no title or tabs.
    // the header has the hero strip (a click goes straight to a hero, ◀ ▶ step) and the points left
    void DrawHeroStrip(float a);
    int HeroStripHit(ImVec2 m) const;   // the hero under the mouse in the strip (-1 none), -2 / -3 = ◀ / ▶
    static constexpr bool kTalentPage = true;
    void DrawTools(float a);
    void DrawFooter(float a, bool pad);
    void DrawSetup(float a);
    void DrawSetupPanel(float a);
    void DrawLevelChart(float x, float y, float w, float h, float a);
    void DrawDialog();
    void DrawResult(float a);
    void DrawMap(float a);
    void TreeAnim(int from, int to);   // 星图: each node's turn to light / go out
    void DrawTip(float a);
    void DrawHoverTip(float a);
    float NodeBoost() const;   // nodes draw larger while the whole tree is on screen (their glyphs stay readable) // the small tip beside what is under the mouse (the click window has the card)
    // one card (a node; an option of its picker, opt >= 0; or a direction, dir >= 0) at x, y; draw = false only
    // measures. plate: the status line at its foot; extra: room left under it inside the frame (a window's buttons)
    float DrawCard(int id, int opt, int dir, float x, float y, float w, float maxH, float a, bool draw, bool plate, float extra = 0,
                   bool bg = true);   // bg = false inside a panel that already has its mist
    // a 出击 option shown the way the game shows an item (frame, icon, name, 攻击, 异常状态, its 战技 / spell row);
    // false = the option has no item to show. DrawGear measures with draw = false.
    bool GearShow(int id, int opt, GearLook* out) const;
    float DrawGear(const GearLook& s, float x, float y, float w, float a, bool draw);
    int DetailAction(int id, std::string* label) const;   // the button in a node's window: 1 点亮, 2 退回, 3 换成这个, 0 none
    bool DetailBack(int id) const;   // 退回 beside 点亮 / 升一级 in a lit node's window
    void DetailAct();
    void DrawNode(int id, float sx, float sy, float size, float a, bool focus);
    void DrawNodeTag(int id, float a);
    void DrawAch(float a);
    ImVec2 ToScreen(float mx, float my) const;
    int NodeState(int id) const;   // 0 locked, 1 reachable, 2 partly lit, 3 lit (full, or picked)
    bool Affordable(int id) const;
    bool Blocked(int id) const;
    //the three above for every node, kept until the build in view, the hero or the 夜烬等级
    // changes. CanAdd / CanChoose recount the whole build each call; the map asked them for ~100 nodes twice a frame (~90 ms).
    struct NodeMemo { int8_t state = -1, afford = -1, blocked = -1; };
    mutable NodeMemo memo_[yongye::kSlotTotal];
    mutable yongye::Build memoBuild_{}; mutable int memoHero_ = -1, memoBest_ = -1; mutable long long memoEmbers_ = -1; mutable uint32_t memoAch_ = 0; mutable bool memoHeld_ = false;
    void MemoCheck() const;
    int NodeStateOf(int id) const;
    bool AffordableOf(int id) const;
    // nodes of a 技艺 form not in use are off the map (they share its spot with the form in use); the 通用 layer
    // is a list beside the map, never on it; so are nodes of
    // another 绝招 or 能力
    bool Shown(int id) const {
        return yongye::FormOk(B(), id) && yongye::UltOk(B(), id) && yongye::PassOk(B(), id) && !yongye::InPanel(id);
    }
    // the list left of the map (points, the hero's directions, 出击配装 = the 通用 layer)
    void DrawSide(float a);
    bool InputSide(const UiInput&, ImVec2 m);   // the mouse over the list; true = it took the click
    int PanelCount() const;                     // 出击配装 rows of the hero in view
    int PanelNode(int k) const;                 // its k-th row's slot
    int PanelIndex(int id) const;               // the row of a 通用 slot (-1 = none)
    float PanelRowY(int k) const;
    float DirRowY(int k) const;
    int DirHeld(int k) const;                   // points the build holds in direction k
    int DirTotal(int k) const;                  // points every node of direction k takes
    float DirDim(int id) const;                 // a direction under the mouse / pinned: the map dims everything else
    // the hero's eight stats at a level
    // 1..30 with the 转职 in use; the 转职 card compares an option with it at that level. a window the map's middle (the emblem) opens, not a panel always on
    int ClassNode() const;                      // the hero's 转职 slot (-1 = none)
    uint64_t ClassBits() const;                 // the 转职 options in use (bit k = option k; several at once)
    const char* ClassInUse() const;             //their names, 「、」 between (null = none)
    void StatsAt(int lv, uint64_t cls, int out[8]) const;   // hero in view, with the 转职 options in cls (0 = own)
    bool HubHit(ImVec2 m) const;                // the mouse on the emblem in the map's middle
    bool InputStats(const UiInput&, ImVec2 m, ImVec2 mo, const FlyGeo& L, bool inside);   // the 属性 window's input (m in its units, mo on the map)
    void SetStatLv(int lv);
    void DrawStats(float a);                    // the 属性 window
    float DrawClassTable(int id, int opt, float x, float y, float w, float a, bool draw);
    int UnitCost(int id) const;                 // the one price of every paid option of a pick (0 = they differ)
    // a hero with directions gets a list of them (plus 不分方向 and
    // 出击配装) instead of the round map; the chosen one's talents are three small top-down trees (技艺 | 绝招 | 能力)
    static constexpr bool kRoutes = false;   //the round map is back; the previous board is kept, off
    bool RouteMode() const { return kRoutes && yongye::kDirCount[heroView_] > 0; }
    int RouteKit() const { return yongye::kDirCount[heroView_]; }   // the 出击配装 entry
    struct BoardItem { int id; float x, y, size; int col, depth; };
    static constexpr int kBoardMax = 64;
    int BoardItems(BoardItem* out) const;          // the roots and the nodes of the direction in view, placed
    bool BoardPos(int id, ImVec2* at, float* size) const;
    int BranchRoot(int br) const;
    void ColumnSpan(int c, float* x0, float* x1) const;
    int FormWanted() const;                        // the 技艺 the direction in view needs (-1 = the one in use will do)
    bool FormChip(float* x, float* y, float* w, float* h, std::string* text) const;   // 换上 under the 技艺 title
    float RouteRowY(int k) const;
    float KitRowY(int k) const;
    void SetRoute(int k);
    int DefaultRoute() const;
    void ChangePick(int id, int to);               // the 技艺 / 绝招 node to option `to`: free, what only worked with the old one comes back
    void InputRoute(const UiInput&, ImVec2 m);
    void DrawRoute(float a);
    // the option in use on a pick root (the 绝招 node, the 技艺 form node)
    const yongye::Option& PickNow(int id) const { return yongye::ChoiceIn(yongye::kDefs[id])->opts[B().Pick(id)]; }
    bool OnScreen(int id) const { return tab_ == kTabHero && id >= yongye::HeroFrom(heroView_) && id < yongye::HeroTo(heroView_); }
    std::string WhereText(int id) const;
    std::string SetName(int id) const;      // a set member as the player knows it: its direction / 流派, else its name
    std::string ParentText(int id) const;   //「A」 or 「A」或「B」: what opens id
    std::string StatusText(int id, ImU32* col) const;

    const SpriteBank* sp_ = nullptr;
    ImFont* body_ = nullptr;
    ImFont* bold_ = nullptr;
    std::wstring ini_;
    bool visible_ = false, closing_ = false;
    float openT_ = 0, time_ = 0, dt_ = .016f;
    int tab_ = kTabSetup; float tabFade_ = 1, tabX_ = 110, tabFrom_ = 110, tabT_ = 1;
    // 出击准备: row_ = curse card index, kCurseCount = 英雄天赋, kCurseCount + 1 = 出击
    int row_ = 0, lastCol_ = 0; ImVec2 cardPos_{-1, -1};
    float levelPop_ = 1, modeT_ = 1, curseFx_[32]{};
    bool dialog_ = false, dialogPressed_ = false; int dialogKind_ = kDialogSortie; float dialogT_ = 0; int dialogFocus_ = 0;
    // 英雄天赋 (the camera is kept while on other tabs; a hero switch starts it fresh)
    int nodeFocus_ = -1, hover_ = -1, heroView_ = 0;
    int lendHero_ = -1, lendView_ = 0; yongye::Build lendKeep_{};   //  Lend: the build and hero view given back
    bool lentMap_ = false; float lentR_[4]{};                        // DrawMapLent: the map drawn into lentR_ (x0 y0 x1 y1)
    int sideDir_ = -1, dirPin_ = -1;   // the direction row under the mouse, the one clicked to stay lit
    int tipDir_ = -1;                   // the direction row the hover tip is on
    bool dirMenu_ = false, dirBtnHot_ = false;   // the 方向 menu is open / the mouse is on its button
    float dirMenuT_ = 0;
    int statLv_ = 15, statHot_ = 0;   // the level of the 属性 window / the 转职 table; under the mouse: 1 ◀, 2 ▶, 3 the bar
    bool statDrag_ = false; float statPop_ = 9;
    bool hubHot_ = false, pressHub_ = false;   // the mouse on the map's middle / a press began there
    int stripHot_ = -1;                        // HeroStripHit under the mouse this frame
    float stripPop_[16]{};                     // each portrait's hover swell
    ImVec4 clsStep_[2]{}; int clsHot_ = 0;     // the 转职 table's ◀ ▶ (where last drawn), the one under the mouse
    int route_ = -1, routeHover_ = -1;  // the entry in view (kDirCount = 出击配装), the one under the mouse
    bool listKeys_ = true;              // keys / pad move along the list (else on the trees)
    mutable int colHero_ = -1; mutable float colW_[3]{};   // column widths, per hero
    int litId_ = -1; float litT_ = 9, heroT_ = 1, tipT_ = 0;
    bool tipKeys_ = false;   // the card follows keyboard / pad focus; with the mouse it follows the hover only
    ImVec2 cam_{0, 0}, camTarget_{0, 0};
    float zoom_ = .6f, zoomTarget_ = .6f;
    struct View { ImVec2 cam{0, 0}, camTarget{0, 0}; float zoom = 0, zoomTarget = 0; int focus = -1; } views_[2];
    bool camSnap_ = false, dragging_ = false; ImVec2 dragLast_{0, 0};
    // a left press on the map: it pans once the mouse travels a few pixels, else it acts on release
    bool pressing_ = false; int pressNode_ = -1; ImVec2 pressAt_{0, 0};
    int switchFrom_ = -1, switchTo_ = -1;   // the 换选择 dialog
    // flyout
    int fly_ = kFlyNone, flyTarget_ = -1, flyRow_ = 0, flyCol_ = 0, flyHover_ = -1, flyHoverCol_ = -1;
    bool flyKeys_ = false; float flyT_ = 0, flyGrace_ = 0, flyFx_ = 9; int flyFxRow_ = -1;
    mutable float flyCardH_ = 0, flyPaneH_ = -1;   // the card heights of a node's window / a picker's pane (measured when drawn)
    int deckRow_ = 0, deckFullSide_ = 0; bool deckKeys_ = false, deckHot_ = false, deckAllHot_ = false; float deckFull_ = 9;   // the card described; the keys / the mouse are on the cards; it just said no
    std::vector<int> deckGone_; mutable int deckLines_ = 1;   // 已移出 as it was when opened; the longest text
    // 成就
    int achFocus_ = 0;
    // 结算
    struct Result {
        int layers = 0, stage = 0, bestBefore = -1, capBefore = 0, levelBefore = 0, gain = 0, achEmbers = 0, shownLevel = 0;
        int ach[8]{}, achCount = 0;
        long long embersBefore = 0; float popT = 9;
    };
    Result res_;
    bool result_ = false; float resT_ = 0;
    float ResRowAt(int i) const { return .35f + .2f * i; }
    int ResRows() const;
    float ResBarAt() const { return ResRowAt(ResRows()) + .15f + .7f; }
    // shared
    bool padHints_ = false;
    bool padSony_ = false;   // the pad is a PlayStation one: hints name its buttons
    std::string toast_; float toastT_ = 0; bool toastWarn_ = false;
    ImVec2 mouse_{-1, -1};
    //  导入: the plan's 天赋 and where it goes (0 当前, 1..kPresets a 预设); hover: a row, kImpOk 导入, kImpOk + 1 取消
    static constexpr int kImpOk = kPresets + 1;
    bool imp_ = false, impFits_ = false, flyImpHot_ = false; float impT_ = 0; int impTo_ = 0, impHover_ = -1, impDropped_ = 0;
    yongye::Build impBuild_{}; std::string impName_;
    // the plans on the left: the clipboard's (tag 3) first, then the library's; the one picked, the keys' column (0 方案,
    // 1 导入到), the list's scroll and the row under the mouse; read again every half second (the site's rows come later)
    std::vector<plan::Listed> impList_;
    plan::Plan impClipPlan_; std::string impClipCode_; bool impClip_ = false; int impClipDropped_ = 0;
    int impSel_ = 0, impCol_ = 1, impScroll_ = 0, impListHover_ = -1; float impListAt_ = 0;
    bool flySaveHot_ = false;   // 保存为方案 in the 预设 window's header
    void ImportList();
    void ImportPick(int i, bool first);
    void ImportDo();
    void InputImport(const UiInput&, ImVec2 m);
    void DrawImport(float a);
    //  改名: the 预设 row being named (-1 none) and its text so far; while it is up it takes every key
    int nameRow_ = -1; std::string nameText_;
    void InputNaming(const UiInput&, ImVec2 m);
    // a 预设's name at (x, cy): ours in the font, the player's by drawName; the width drawn
    float DrawPresetName(int h, int i, ImFont* f, float px, float x, float cy, ImU32 col, float maxW);
};
