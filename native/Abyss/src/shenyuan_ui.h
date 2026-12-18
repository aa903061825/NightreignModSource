// 深渊 出击页: every curse as square icon tiles on the left (grouped), the details on the right with
// where the level sits against vanilla 深夜 1–5. 方案 / 全部清空 (top right, P / R, styled like 永夜's 预设 / 重置本页); 方案 opens a library over the right panel: the player's
// own sets (save, rename, overwrite, delete) and ready-made ones; the board previews the set under the cursor.
// Curse points add up to 深渊 N and the enemies follow the level. Same canvas, sprites and palette as YongyeUI.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "imgui.h"
#include "abyss_ui.h"
#include "shenyuan_model.h"
class SpriteBank;

class ShenyuanUI {
public:
    void Init(const SpriteBank*, ImFont* body, ImFont* bold, const std::wstring& iniPath);
    void SetStoragePath(const std::wstring& path) { ini_ = path; Load(); }
    void Open();
    void Close();
    bool Visible() const { return visible_; }
    void Frame(const UiInput&, float dt, ImDrawList*, ImVec2 screen);

    shenyuan::Tiers tiers{};
    int bestTotal = -1;          // highest cleared total (-1 = none yet), this player's own (a teammate's too)
    // 逐级解锁: 勇敢举动 goes up to this level; a hand-picked board past it earns nothing more
    int UnlockTop() const { return shenyuan::UnlockedLevel(bestTotal); }
    int Rewarded(int total) const { return std::min(total, shenyuan::RewardTop(bestTotal)); }   // the total the rewards follow
    bool designNotes = false;    // design review: show what each option is built from
    // 手动强度 (ini Push): enemy strength levels past 深渊 20 (0..kPushMax), 100 points each; it counts only while the
    // curses reach 深渊 20 (dropping below clears it) and never in 勇敢举动. A teammate's is the host's.
    int push = 0;
    int Push() const { return Hidden() ? 0 : shenyuan::PushOf(tiers, push); }
    int Total() const { return shenyuan::Total(tiers) + shenyuan::kPushPoints * Push(); }
    int BoardTotal(const shenyuan::Tiers& t) const { return shenyuan::RunTotal(t, push); }   // another set on this board, 手动强度 kept
    // 勇敢举动: the player sets only the 深渊 level; 出击 draws the curses at random and nobody sees them before
    // departure (the loading screen turns them over). The board's own tiers stay as they were. ini Brave / BraveLevel.
    bool brave = false;
    int braveLevel = shenyuan::kBraveDefault;
    int hostBrave = 0;           // teammate: the host's page is in 勇敢举动 at this level (0 = off)
    // 勇敢举动's 禁用: curses the draw leaves out (ini BraveBan); a teammate sees the host's
    shenyuan::Bans braveBans = shenyuan::kNoBans, hostBans = shenyuan::kNoBans;
    int BraveLevelNow() const { return BraveShown(); }   // the level 出击 would draw at (the bans can lower the top)
    // 出击: the tiers to run (the draw, for 勇敢举动), whether they were drawn, the bans that counted and 手动强度
    std::function<bool(const shenyuan::Tiers&, bool brave, int bans, int push)> onCommit;
    std::function<void(AbyssUiCue)> onCue;
    void Store() { Save(); }

    // co-op room as the page sees it (preview: a fixed sample; the game fills it from the room every frame)
    struct Member {
        std::string name, status; ImU32 colour;
        bool self = false;
        int focus = -1;                       // the curse this member has the cursor on; -1 = none / not known
        ImTextureID avatar{}, nameTex{};      // Steam picture; the name drawn by Windows (the page's fonts are subsets). 0 = not ready
        float nameW = 0, nameH = 0, nameEm = 0;
    };
    // option = kOptionCount: a whole set from the teammate's 方案 library (plan / planName), answered on the 方案 button
    struct Suggestion { int member, option, tier; std::string quip; uint64_t id = 0; uint32_t serial = 0; shenyuan::Tiers plan{}; std::string planName; };
    std::vector<Member> party;          // empty = playing alone; [0] = the host
    std::vector<Suggestion> suggestions;   // pending ones only
    bool client = false;                // a teammate: the host's tiers, shown only; a press suggests instead
    bool hostChosen = false;            // teammate: the host already confirmed these tiers
    int ownOption = -1, ownTier = 0;    // teammate: its own pending suggestion (kOptionCount = a whole set)
    std::function<void(int option, int tier)> onSuggest;   // teammate; option -1 withdraws
    std::function<void(const shenyuan::Tiers&, const std::string& name)> onSuggestPlan;   // teammate: a set from its library
    std::function<void()> onPoke, onMemberGo;              // teammate: 催房主 / leave for the native ready check
    std::function<void(uint64_t id, uint32_t serial, bool accept)> onVerdict;   // host: 采纳 / 驳回
    int FocusOption() const { return focus_ >= 0 ? focus_ : focus_ == kRowGo ? shenyuan::kOptionCount : -1; }
    // A message for the player (a refused 出击 says why), longer than the page's own notes.
    void Notice(const std::string& text, bool warn = true) { toast_ = text; toastT_ = 4.f; toastWarn_ = warn; }
    // The page as it stands, no input and no cursor: the backdrop of the hand-off after 出击.
    void DrawStill(ImDrawList*, ImVec2 screen, float a, float dim = 0);   // dim 0..1: the board and panel step back (waiting for teammates)
    // 勇敢举动's reveal on the departure screen: the drawn curses turn over one by one on both sides of the pit.
    // life: seconds since the screen came up.
    void DrawReveal(ImDrawList*, ImVec2 screen, const shenyuan::Tiers& drawn, float life, float a);
    // Seconds until the last drawn card has turned over and shows its name (0: nothing drawn).
    float RevealSeconds(const shenyuan::Tiers& drawn) const;
    //局内「本局诅咒」: the
    // running 深渊 expedition's curses as cards, as the departure reveal shows them, and below them what the one under the
    // cursor does. Its own key (K; J is the 任务 list). Opening it pauses the game: alone at once, in a team after asking
    // (暂停全队 / 不暂停). While the team is paused a line under the pause banner names the key, so everyone can look.
    // Called twice a frame like FrameQuests: state (no draw list, dt 0: the key, the run ending, the pause), then drawing
    // (the cursor, the mouse). Nothing to draw while RunViewActive() is false.
    void FrameRunView(const RunCurseView&, const UiInput&, float dt, ImDrawList*, ImVec2 screen);
    bool RunViewOwnsInput() const { return runMode_ != 0; }   // the view or its question is up: the game gets no keys
    bool RunViewActive() const { return runMode_ != 0 || runT_ > 0 || askT_ > 0 || hintT_ > 0 || runHint_; }
    // the team pause the view wants since the last call: -1 nothing new, 0 let it go (the view paused and is closing), 1 pause
    int TakePauseWish() { const int w = pauseWish_; pauseWish_ = -1; return w; }
    const char* curseKey = "K";      // the reveal names it (ini [Shenyuan] curse_key)
    bool debugPauseBanner = false;   //preview: a stand-in for the damage meter's 「游戏已暂停」 banner

    // preview / screenshots
    void DebugSkipIntro() { openT_ = 1; time_ = 5; }
    void DebugWishAge(float t) { wishAge0_ = t; }   // screenshots: suggestions already this old (past their bubble)
    void DebugRow(int r);
    void DebugStep(int i) { if (i >= 0) Step(i, 1, false); else BraveStep(1); }   // one step up (-1: 勇敢举动's level), as a press would
    void DebugNoTip() { braveTip_ = 99; tipNow_ = false; }                          // shots: as after the note was closed
    void DebugDialog() { dialog_ = true; dialogT_ = 1; dialogFocus_ = 0; }
    void DebugBrave(int level) { brave = level > 0; if (level > 0) braveLevel = level; focus_ = kRowTarget; }
    void DebugBans(const shenyuan::Bans& b, bool pick) { braveBans = b; if (pick) { banPick_ = true; focus_ = b[0] >= 0 ? b[0] : 0; } else focus_ = kRowBan; }
    void DebugTip() { braveTip_ = 0; Save(); }   // before Open (which reloads the ini): the note shows as on a first visit
    void DebugReveal(const shenyuan::Tiers& t) { revealDebug_ = true; revealTiers_ = t; time_ = 0; }   // preview: the reveal alone
    void DebugRunFocus(int k, int ask) { runFocus_ = k; askFocus_ = ask; }
    void DebugPlans(int row) { plansOpen_ = true; plansT_ = 1; planRow_ = row; planWishN_ = -1; PlanScroll(PlanRows(), true); planScroll_ = planScrollTarget_; }
    void SetCustom(int j, const shenyuan::Tiers& t, const std::string& name) { custom_[j] = t; customUsed_[j] = true; customName_[j] = name; }
    void DebugPush(int n) { push = n; }

    // focus: an option index or one of the buttons
    static constexpr int kRowTarget = -5, kRowBrave = -4, kRowPlans = -3, kRowClear = -2, kRowGo = -1;   // kRowTarget: 勇敢举动's level
    static constexpr int kRowBan = -6;   // 勇敢举动's 禁用 row

private:
    void Load(); void Save(); void Emit(AbyssUiCue c) { if (onCue) onCue(c); }
    void Adopt(bool accept);   // host: answer the focused tile's suggestion; off one, go to the oldest first
    void AnswerWish(const Suggestion& pick, bool accept);   // host: 采纳 / 驳回 one suggestion
    void OpenPlans(int wish = -1);                          // the library; wish: open on that suggested set's row
    void Toast(const char* text, bool warn = false) { toast_ = text; toastT_ = 2.2f; toastWarn_ = warn; }
    void Step(int i, int d, bool wrap);   // one option a tier up / down; wrap: a press past the top tier turns it off
    void ClearAll();
    bool CanUndo() const { return undoArmed_ && !client && undoAfter_ == tiers; }   // the last 全部清空 / 套用 still stands
    void Undo();
    void ClearOrUndo() { if (CanUndo()) Undo(); else ClearAll(); }
    void SetBrave(bool on);
    void BraveStep(int d);   // 勇敢举动's level up / down
    bool Hidden() const { return client ? hostBrave > 0 : brave; }   // the board face down: 勇敢举动
    int BraveShown() const;                                          // its level as this page shows it
    int BraveMax() const;                                            // the highest it turns to: the draw's top, the unlocked level
    void LockedToast();
    std::string OverNote(int total) const;                           // past the unlocked level:, else ""
    int ShownTotal() const { return Hidden() ? BraveShown() * 100 : Total(); }
    int ShownStrength() const { return Hidden() ? shenyuan::StrengthTier(BraveShown()) : shenyuan::RunStrength(tiers, push); }
    int ShownEased() const { return Hidden() ? 0 : shenyuan::RunEased(tiers, push); }   // its levels past 深渊 50
    bool PushHere() const { return !client && !Hidden() && shenyuan::PushOpen(tiers); }   // this player turns 手动强度 now
    void PushStep(int d);
    void PushSet(int n);
    const shenyuan::Bans& ShownBans() const { return client ? hostBans : braveBans; }
    int ShownBanCount() const { return shenyuan::BanCount(ShownBans(), Solo()); }   // the bans that cost
    bool BanPicking() const { return banPick_ && Hidden() && !client; }             // the tiles are up to pick 禁用
    void InputBrave(const UiInput&, ImVec2 m);
    void InputBans(const UiInput&, ImVec2 m);
    void OpenBans();
    void CloseBans();
    void ToggleBan(int i);
    void InputPage(const UiInput&, ImVec2 m);
    void InputDialog(const UiInput&, ImVec2 m);
    void InputPlans(const UiInput&, ImVec2 m);
    void ApplyTiers(const shenyuan::Tiers& t, const std::string& name);
    // kind 0 the player's set idx, 1 "save as new", 2 ready-made set idx, 3 a teammate's suggested set (suggestions[idx])
    struct PlanRow { int kind, idx; float y, h = 62; };
    std::vector<PlanRow> PlanRows() const;
    std::vector<PlanRow> PanelPlans() const;   // the 方案 button's panel: the player's and ready-made sets that fit, y = row centre
    void UsePlan(const PlanRow& r);           // 套用 (host) / 建议房主用 (teammate)
    bool PlanTiers(const PlanRow& r, shenyuan::Tiers& out) const;
    std::string PlanName(const PlanRow& r) const;
    std::string CurrentPlanName() const;   // the set the board matches, "" when none
    std::vector<std::string> WishButtons(const PlanRow& r) const;   // the buttons on a focused 队友建议 row
    void PlanScroll(const std::vector<PlanRow>& rows, bool follow); // clamp; follow: bring the focused row into view
    int ChangeRows(const shenyuan::Tiers& to) const;                // lines the change list of a suggested set takes
    void DrawChanges(float x, float y, float w, const shenyuan::Tiers& to, float a) const;   // 名 关→中 …, three a line
    void DrawBackground(float a);
    void DrawHeader(float a);
    void DrawParty(float a);
    void DrawWishes(float a);   // a new suggestion's bubble, over everything
    void TickParty(float dt);
    float WishAge(const Suggestion& s) const;
    std::string WishText(const Suggestion& s) const;   // 开到 中 / 开 / 关掉
    ImVec2 PinAt(const Suggestion& s) const;           // its avatar pin: board coordinates on a tile, screen ones on 方案
    const Suggestion* PlanWish() const;                // the oldest pending whole-set suggestion
    static bool IsPlan(const Suggestion& s) { return s.option == shenyuan::kOptionCount; }
    void Avatar(const Member& m, float cx, float cy, float r, float a, float ring = 1) const;
    float DrawName(const Member& m, float x, float cy, float px, ImU32 col, float maxW) const;
    void DrawFooter(float a);
    void DrawBoard(float a);
    void DrawTile(int i, float a);
    void DrawPanel(float a);
    void DrawEmblem(float cx, float cy, float r, float a);
    void DrawTrack(float x, float y, float w, float a);
    void DrawPlansButton(float a);
    void DrawPlans(float a);
    void DrawBraveBoard(float a);    // 勇敢举动 in place of the tiles: face-down cards, the level, the rewards
    void DrawBravePanel(float x, float w, float a);
    void DrawBraveFan(float cx, float pivotY, float R, float cw, float ch, int level, float a);   // the face-down hand
    void DrawLevelSelector(float cx, float y, int level, float a);
    void DrawBraveTip(float a);                                      // the note pointing new players at 勇敢举动
    void DrawBanRow(float cy, float a);                              // 禁用: kBanMax slots on the 勇敢举动 board
    bool TipLive() const;
    void DrawDialog();
    // 踏入深渊 (the curses as one line of text ran past the dialog): the curses as icon chips, one line per group
    struct Chip { int i; float x, y, w; bool head; };   // head: the first of its group (the group's name sits before it)
    struct DialogBox { float x, y, w, h, listY, btnY, listX; };   // listX: where the group names start (the list is centred)
    DialogBox Dialog(std::vector<Chip>* chips = nullptr) const;

    const SpriteBank* sp_ = nullptr;
    ImFont* body_ = nullptr;
    ImFont* bold_ = nullptr;
    std::wstring ini_;
    bool visible_ = false, closing_ = false;
    float openT_ = 0, time_ = 0, dt_ = .016f;
    int focus_ = 0;
    ImVec2 cursor_{-1, -1};
    float levelFx_ = 9, shownProgress_ = -1, shownLevel_ = -1, fx_[shenyuan::kOptionCount]{};
    int fxDir_[shenyuan::kOptionCount]{};
    bool dialog_ = false, dialogPressed_ = false; float dialogT_ = 0; int dialogFocus_ = 0;
    shenyuan::Tiers custom_[shenyuan::kCustomSlots]{};
    bool customUsed_[shenyuan::kCustomSlots]{};
    std::string customName_[shenyuan::kCustomSlots];
    bool plansOpen_ = false, renaming_ = false; float plansT_ = 0; int planRow_ = 0, delArm_ = -1;
    std::string editName_;
    float trackPos_ = -1;
    bool pushDrag_ = false;              // 手动强度: the handle held on the rail
    ImVec4 pushArrow_[2]{};              // its arrows as last drawn (x, y, w, h), for the mouse
    int undoPush_ = 0;                   // 手动强度 before the last 全部清空 / 套用
    bool padHints_ = false;
    bool padSony_ = false;   // the pad is a PlayStation one: hints name its buttons
    std::string toast_; float toastT_ = 0; bool toastWarn_ = false;
    ImVec2 mouse_{-1, -1};
    bool Solo() const { return party.size() < 2; }
    // the board scrolls; keyboard focus pulls its tile into view, the mouse never does
    float scroll_ = 0, scrollTarget_ = 0;
    int seenFocus_ = -999; bool mouseFocus_ = false;
    bool still_ = false;
    const shenyuan::Tiers* diffBase_ = nullptr; ImU32 diffCol_ = 0;   // previewing a set: the board in use, and the colour that marks changes
    float planScroll_ = 0, planScrollTarget_ = 0;   // the library scrolls once 队友建议 makes it longer than the panel
    int planWishN_ = -1;                             // 队友建议 rows last frame: ones coming and going keep the cursor on its row
    int panelPlan_ = -1;                             // the 方案 panel row under the mouse (PanelPlans index)
    shenyuan::Tiers undoTiers_{}, undoAfter_{}; bool undoArmed_ = false;   // one step back from 全部清空 / 套用
    // co-op room: when each pending suggestion first showed up (its bubble, the card's hop), and answers playing out
    struct Seen { int member, option, tier; uint64_t id; uint32_t serial; float age; };
    std::vector<Seen> seen_;
    struct Answer { int member, option; bool yes; float t; };
    std::vector<Answer> answers_;
    float wishAge0_ = 0;
    bool revealDebug_ = false; shenyuan::Tiers revealTiers_{};
    float braveFx_ = 9, braveIn_ = 9;   // since 勇敢举动's level last changed / since its view came up (the deal)
    int braveSeen_ = 0;                 // the level shown last frame, 0 = not in 勇敢举动
    int braveFrom_ = 0, braveDir_ = 1;  // the level before the last step and the step's side (the selector's slide)
    int braveTip_ = 0;                  // ini BraveTip: openings of the page that showed the note (99 = tried or closed)
    bool banPick_ = false;              // 勇敢举动: the tiles are up to pick 禁用 (focus_ on a tile, kRowGo = 完成)
    bool tipNow_ = false;               // this opening shows it
    //局内「本局诅咒」: runMode_ 0 closed, 1 asking whether to pause the team, 2 open
    void RunOpen(const RunCurseView& v);
    void RunAnswer(bool pause);
    void RunClose(bool cue);
    void InputRunView(const UiInput&, ImVec2 m);
    void InputRunAsk(const UiInput&, ImVec2 m);
    void DrawRunView(const RunCurseView& v, float a);
    void DrawRunAsk(float a);
    void DrawRunHint(float a);
    int runMode_ = 0;
    float runT_ = 0, askT_ = 0, hintT_ = 0, hintWait_ = 0, runAge_ = 9;
    bool runHint_ = false;                    // the team is paused and the view is closed: the line under the banner
    bool runPaused_ = false, runPauseSeen_ = false;   // the view asked for the pause (let it go on closing); it came on
    int pauseWish_ = -1, runFocus_ = 0, askFocus_ = 0, runPause_ = -1;
    bool runCoop_ = false, runBrave_ = false;
    shenyuan::Tiers runTiers_{};
    int runLevel_ = 0, runStrength_ = 0;   // the running Spec's level and strength (手动强度 included)
    std::string runKey_ = "K";
};
