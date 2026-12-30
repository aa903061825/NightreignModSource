// 遗物 page (design preview): replaces the native 遗物仪式. Three tabs on the 夜咒 page's canvas:
// 装备 (the hero's vessels, the 核心遗物 + six sockets as big icons, what the relics add up to, the icon grid,
// one detail box), 强化 (raise a relic's 品阶, lines kept) and 抽取 (暗痕 for relics of the two highest unlocked 品阶;
// the whole page is the draw: chances, 保底, the altar, the reveal, 记录).
// interaction: choosing a socket narrows the grid to what fits it; hovering a relic shows it in the socket it would
// go into and the totals mark the change; click equips / takes off; drag a relic onto a socket, a socket onto another
// (swap) or off the sockets (take off); right click a relic opens it in 强化.
// 卖出 takes a box drag (框选) and Shift ranges; 抽取 = 定向 (colour / 特色) + the murk well (no cards); equip,
// take off, 卖出, 喜爱 and 强化 move (fx_).
// 抽取 = 定向 (colour only since) + 自动标记 (lines that mark a drawn relic 喜爱 / 卖出), 抽取一次 / 十次, 跳过动画; ten
// results stand in two rows of five.
// 查看 (in a run): your relics and every teammate's, read only. Player tabs on top; left = the 装备 page's sockets
// (plain white vessel) and 遗物带来的效果; right = each socket's relic with its lines. A relic that fails the legality check
//is framed red: 「非常规」 (words, 「自制」 / 「非常规自制」 / 「非常规」; + 「失效」 while the room has it
// switched off - then it leaves the totals too).
// Every word is the game's own where one exists (CL_MenuText 1360xx, 104120 强化前 / 104130 强化后, 142010 所需暗痕).
//自制 relics come from EldenNR-RelicMaker.exe; the page only shows them.
// Rules: relic_model.h. In the game: the relics are Core's (relic_api.h); every change is a request,
// and the page re-reads Core's list when its sequence moves.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "imgui.h"
#include "abyss_ui.h"
#include "relic_model.h"
#include "plan_fill.h"   //  方案
#include "plan_net.h"
#include "ui_text_scale.h"
#include "ui_guide.h"    //  新手引导
class SpriteBank;
class YongyeUI;
namespace yongye { struct Build; }

class RelicUI {
public:
    void Init(const SpriteBank*, ImFont* body, ImFont* bold);
    void Open(bool record = false);    // record: 查看 on its 记录 page (at the hub, 选角 aside: 记录 alone, only yours)
    void Close();
    // 记录: the page's key (~) and 记录's (L). Closed: open
    // on that page; open on the other page of 查看: go there; open on it: close
    void RelicKey();
    void RecordKey();
    bool RecordShown() const { return visible_ && !closing_ && view_ && viewTab_ == 2; }   // the log
    bool Visible() const { return visible_; }
    // for the log: Core exports found / Core store loaded / relics on the page
    bool Bound() const { return bound_; }
    bool CoreLoaded() const { return coreLoaded_; }
    int Count() const { return int(relics_.size()); }
    void Frame(const UiInput&, float dt, ImDrawList*, ImVec2 screen);
    // every frame, page open or not: Core learns the run about to start (mode 0 普通 2 深渊, level) and the best 深渊 clear
    void Pump(int bestCleared, int runMode, int runLevel);
    // 天赋树: the local hero and the AttachEffect ids of its picked relic nodes; Pump hands them to Core (OpTree)
    void SetTree(int hero, const uint32_t* ae, uint32_t n);
    //  潜在能力卡池: what the local hero took out of the orbs; Pump hands it to Core (OpDeck)
    void SetDeck(int hero, const std::vector<uint32_t>& goods);
    // the tree closed with other 出击 picks; Pump asks Core (OpStart, after OpTree) to rerun the game's relic refresh at the hub
    void AskStart() { startAsk_ = true; }
    // at the hub, our screens closed: a line for the hub once (the last run's relics / the 旧遗物 sale), else nullptr
    const char* TakeHint(const char* key);
    // the native result screen is up (every frame it is): Core settles a won run now; this run's relics wait for it
    void AtResult();
    bool WantSettle() const;
    bool OpenSettle();                 // 获得的遗物 alone (no page behind), over the result screen
    //  远征结算 (relic_settle.inc): 战绩 before 获得的遗物 over the result screen. The players with the damage meter's
    // numbers (-1 = not known: an older meter, numbers that never came); titles as the launcher's 战绩 gives them
    struct SettleMate {
        std::string name; int hero = 0; bool local = false, left = false;
        uint64_t steamId = 0;   // the lineup's id
        double damage = 0, taken = 0, poise = -1, aggroMs = -1;
        int kills = 0, procs = 0, rescues = -1, downs = -1;
        std::vector<std::string> titles;
    };
    struct SettleRun { std::vector<SettleMate> mates; bool won = false; };
    void SetSettleRun(SettleRun r) { run_ = std::move(r); }   // before OpenSettle
    std::function<void()> onMeter_;   // 伤害统计: the damage meter's table
    //  镜头叠字: over the camera on the MVP (WardrobePanel's settle shot), drawn page or no page; SetSettleRun first
    //  onLocal = the camera is on this machine's player (WardrobePanel shoots self): their card, MVP only when they are it
    void ShowMvpIntro(bool onLocal = false, uint64_t focusSteam = 0);   // focusSteam: the one the shot centres on (group shot)
    // the room's lineup decides the MVP (the host's pick, the one in the middle of the shot); off = this machine's own
    void SetMvpSteam(bool on, uint64_t id) { mvpOver_ = on; mvpSteam_ = id; }
    void SyncIntro(float t, float len) { introClock_ = t; introLen_ = len; }   // the shot's clock, each frame it runs
    void EndIntro() { if (introOn_) introLen_ = std::min(introLen_, introT_ + .55f); }   // the shot ended early: fade now
    void SetTeamDue() { teamDue_ = true; }   // the run's players are in (SetSettleRun): 战绩 at the result even with no relic
    // with 结算动画 on, 战绩 right after a won shot,
    // over the world (not at the result screen ~15 s on); 获得的遗物 behind 继续 once Core has settled (继续 waits till then).
    // Core sells at the hub only (OpSell is NotAllowed in a run, and 获得的遗物 is up before the hub): 确定 keeps the marked
    // ones and they go there (TakeHint says so)
    bool OpenTeamNow();
    bool TeamSeen() const { return teamSeen_; }
    //  who 战绩 crowned, for the run's record (0 = nobody); false = no team, or the MVP's Steam id is not known
    bool TeamMvp(uint64_t& id) const;
    //  赞: on 战绩, one to each teammate; the room's come in by Steam id
    // onKudos_ answers whether the meter took it (dll_main sets it once both meter exports are there; unset = no rings)
    std::function<bool(uint64_t to)> onKudos_;
    void KudosIn(uint64_t from, uint64_t to);
    void DebugKudosGive();   // preview: the first teammate's ring, as a click
    void DebugSettleWait(float s) { debugWait_ = s; }   // preview: Core settles s seconds after 战绩 opens
    //  设置 结算动画: 0 = on (the shot, its
    // words, 战绩, 获得的遗物), 1 = off (获得的遗物 alone; the damage meter's table pops as before). WardrobePanel asks
    // EldenNR_SettleModeV1 before its shot (non-zero: no shot). [Relic] settle_anim = 1 on
    int SettleMode() const { return settleMode_; }
    void SetSettleMode(int m) { settleMode_ = savedSettle_ = std::clamp(m, 0, 1); }
    //  设置 → 显示 → 加载提示 ( default on): off, loading_tips.h draws nothing.
    // The host keeps it in the player's settings.ini, [Display] loading_tips.
    bool LoadingTips() const { return tipsOn_; }
    void SetLoadingTips(bool on) { tipsOn_ = savedTips_ = on; }
    //  流浪商人「防误卖」
    // this player's byte as the ini keeps it ([Relic] merchant_guard): relic_api's bits, kGuardOn = on; off keeps the rarity and
    // the seconds for the next time it is turned on. Core gets GuardSent() (0 off); the room's = the owner's (Core).
    static constexpr int kGuardSecs[4] = {3, 5, 10, 15};
    uint8_t GuardIni() const { return guard_; }
    uint8_t GuardSent() const { return (guard_ & relic_api::kGuardOn) ? guard_ : 0; }
    void SetGuardIni(int g) { guard_ = savedGuard_ = GuardFix(g); }
    //  the default went from 5 s to 15 s. Updates keep the player's ini, which has every setting once one was changed: a byte
    // still at the old default (on, or switched off) takes the new seconds, once (the host's merchant_guard_v). Anything else stays.
    static int GuardMoved(int g) { return g < 0 ? relic_api::kGuardDefault : (g & ~relic_api::kGuardOn) == (1 | 5 << 2) ? (g & relic_api::kGuardOn) | (relic_api::kGuardDefault & ~relic_api::kGuardOn) : g; }
    static uint8_t GuardFix(int g);   // a byte the UI can show: the seconds one of kGuardSecs (else the default's)
    bool IntroOn() const { return introOn_; }
    void FrameMvpIntro(float dt, ImDrawList*, ImVec2 screen);
    // over the result screen: -1 not up, 0 战绩, 1 获得的遗物 (the points banner stays for 战绩, goes for 获得的遗物)
    int SettlePage() const { return visible_ && settleOnly_ && settleOpen_ && !order_.empty() ? (setPage_ == 0 ? 0 : 1) : -1; }
    void DebugSettlePage(int p) { if (p == 1 && !settle_.empty()) { setPage_ = 1; setTurn_ = 1; settleT_ = 0; } }   // preview
    void DebugSettleMarks(int every) {   // preview: every Nth of 获得的遗物 marked 卖出
        for (int j = 0; every > 0 && j < int(setSell_.size()); ++j) if (j % every == every - 1 && SettleIdx(j) >= 0 && Sellable(SettleIdx(j))) setSell_[j] = 1;
    }
    std::function<void(AbyssUiCue)> onCue;
    //查看 has 遗物 / 天赋
    // pages; while the native 选角 screen is up it opens there too, and your own row picks the hero's 器皿 and 天赋预设.
    void SetVoteReasons(std::uint32_t reasons) { voteReasons_ = reasons; }
    std::uint32_t VoteReasons() const { return voteReasons_; }
    void LinkTree(YongyeUI* yy) { yy_ = yy; }   // the 天赋树 page: your builds and presets, its node look
    // every frame: the native 选角 screen (HeroSelectDialog / TrainingAreaHeroSelectDialog) is up, and the hero picked on it
    // (0..9, -1 unknown;: the cards follow it, not Core's hero)
    void SetHeroSelect(bool on, int hero = -1);
    void SetWorldMap(bool on);                   // every frame: the native map (WorldMapDialog) is up
    // 选角 / the map in a run, 查看 closed: its key under 准备完毕 / on the native prompts' row
    bool KeyHintOn() const { return bound_ && !visible_ && (select_ || (worldMap_ && inRun_)); }
    void FrameKeyHint(const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen);
    // 记录: a player's 记录 (steam 0 = you; null = none), and its names drawn the 记录 way (AbyssUI::RecordNameOn:
    // the game's names, not in our font) on this page's canvas
    std::function<const RecordBoard*(uint64_t steam)> recordOf;
    std::function<float(ImDrawList*, ImVec2 off, float s, const char* name, float x, float cy, float px, ImU32 col, float maxW)> recordName;

    // preview / screenshots
    void DebugSkipIntro() { openT_ = 1; tabFade_ = 1; }
    void DebugCoreLoaded(bool on) { coreLoaded_ = on; }   //  tests: Core has the save's relics
    void DebugHold(float t, int what) { debugHold_ = t; debugHoldWhat_ = what; debugFreeze_ = true; }   // preview: a clock held t s after its event (1 page 2 tab 4 overlays 8 toast)
    void DebugTabFrom(int from) { tabFrom_ = TabX(from); }
    void DebugClose() { closing_ = true; }
    void DebugFav(int k, float t) { Refresh(); if (k < int(shown_.size())) ToggleFav(shown_[k], {-1, -1}); for (auto& f : fx_) f.t += t; debugFreeze_ = true; }
    void DebugToast(const char* t) { Toast(t); }
    void DebugSigil() { sigilOpen_ = true; }
    void DebugRecast(int focus, int pick);   // 重铸 open on the selected relic: the keys on its focus-th line, that line on variant pick (-1 as it is)
    void DebugRecastNow(int pick, float t) { DebugRecast(0, pick); Recast(); recastT_ = 0; recastFx_ = t; debugFreeze_ = true; }   // 重铸 done, t s into the row's sweep
    void DebugTab(int t);
    void DebugHero(int h) { hero_ = h; }
    void DebugVessel(int k) { vessel_[hero_] = k; }
    void DebugSocket(int s) { socket_ = s; keySocket_ = s; if (s == relic::kCore) SyncCore(); Refresh(); wasCore_ = CoreMode(); }
    void DebugKeysOn(int where) { keysLead_ = true; vesselFocus_ = where == 1; saveFocus_ = where == 2; }   // 1 the 器皿 row, 2 保存为方案
    void DebugCore(int engine, int row) { coreEngine_ = engine; coreRow_ = row; coreScroll_ = row < 4 ? 0 : row - 3; keysOnGrid_ = true; CoreEngineInView(true); }   // 4 rows show
    void DebugRow(int k);   // the k-th of the list chosen and in view
    void DebugHoverAt(int k) { Refresh(); debugHover_ = k < int(shown_.size()) ? shown_[k] : -1; }
    void DebugDrag(int k, int socket);   // the k-th relic of the grid dragged over a socket (-1: over nothing)
    void DebugCond(int e) { filter_.lines = {e}; }
    void DebugLines(const std::vector<int>& v, int need) { filter_.lines = v; filter_.need = need; }   //  筛选's 词条, 至少 N 条
    void DebugPickChips(int colour, int group) { pickColour_ = colour; pickGroup_ = group; }   //  the line list's 颜色 / 类别
    void DebugGrades(int bits) { filter_.grades = uint8_t(bits); }
    void DebugFilterPanel(int row) { filterOpen_ = true; filterT_ = 1; filterRow_ = row; }
    void DebugPickSort(bool on) { pickByHeld_ = on; }
    void DebugCondPick(int k, int row) { condPick_ = k; pickRow_ = row; pickT_ = 1; if (k < 3) { condPick_ = 0; filterOpen_ = true; filterT_ = 1; } }
    void DebugPickQuery(const std::string& q, bool typing) { pickQuery_ = q; pickTyping_ = typing; PickRequery(); }   //  搜索
    void DebugLineQuery(const std::string& q, bool typing) { lineQuery_ = q; lineTyping_ = typing; LinesReset(); }   //  图鉴 搜索
    void DebugSell(int n);         // 卖出 with the first n sellable relics of the list chosen
    void DebugCoreFav(float t);    // 喜爱 the 核心遗物 row under the keys, t s into its show
    void DebugConfirm() { confirmOpen_ = true; confirmT_ = 1; }
    std::string ExportText() const;   //  the list as shown and the 核心遗物, as text (relic_export.inc)
    void DebugClean() { Refresh(); ChooseBad(); confirmT_ = 1; }   // 清理非常规 pressed
    void DebugBind(void* poll, void* request) { poll_ = poll; request_ = request; bound_ = true; }   // preview: a stand-in Core
    void DebugPeers(void* peers) { peers_ = peers; }   // preview: stand-in teammates (查看)
    void DebugStats(void* stats) { stats_ = stats; }   // preview: their 能力值
    void DebugMember(int k) { member_ = k; }
    void DebugTreePeers(void* f) { treePeers_ = f; }   // preview: their 天赋树
    void DebugSelect(bool on) { select_ = on; }        // preview: the 选角 screen
    void DebugRecord(int tab, int rows) { viewTab_ = 2; recTab_ = tab; recDebug_ = rows * 38.f; }   // preview: 记录's tab, scrolled
    void DebugVesselNaming(const std::string& t) { vesselNaming_ = vessel_[hero_]; vesselText_ = t; }   // the 器皿 in use being named
    void DebugWorldMap(bool on) { worldMap_ = on; }   // preview: the native map in a run (查看's key hint)
    void DebugViewTab(int t) { viewTab_ = t; }         // 0 遗物 1 天赋 2 记录
    void DebugTreeTile(int k) { treeFocus_ = k; treeKeys_ = true; viewRow_ = 0; viewKeys_ = true; }
    void DebugPick(int k) { pickFocus_ = k; viewRow_ = -1; viewKeys_ = true; }
    void DebugPool(int colour, int group) { poolColour_ = colour; poolGroup_ = group; DebugTab(3); LinesReset(); }
    void DebugLineRow(int k);            // 词条: the k-th line of the list chosen
    void DebugInfo(int k) { lineFocus_ = k; }   // 详情: the detail box's k-th line under the keys
    void DebugPull(int n, float t, int misses);   // 抽取 n now (保底 count before it), t seconds into the show
    void DebugTarget(int g) { target_ = g; }
    void DebugUpgraded(float t) { upFx_ = t; }   // the 强化 flash, t seconds in
    void DebugUpgradeNow(float t);               // 强化 the selected relic to target_, t seconds into its show
    void DebugBox(int k0, int k1);               // 卖出: a box dragged from cell k0 to cell k1 (still held)
    void DebugDirected(int color) { drawColor_ = color; }
    void DebugAuto(const std::vector<int>& fav, const std::vector<int>& sell, int favNeed = 1, int sellNeed = 1) { auto_[0] = {{fav, favNeed}}; auto_[1] = {{sell, sellNeed}}; autoAt_[0] = autoAt_[1] = 0; }
    void DebugCombo(int k, const std::vector<int>& lines, int need) { auto_[k].push_back({lines, need}); }   //  one more 组合 for list k
    void DebugMust(int ck, int combo, const std::vector<int>& must) {   //  必须: ck 0 筛选's 词条, 3 / 4 that 组合 of 自动喜爱 / 自动卖出
        if (ck == 0) filter_.must = must; else if ((ck == 3 || ck == 4) && combo >= 0 && combo < int(auto_[ck - 3].size())) auto_[ck - 3][combo].must = must;
    }
    void DebugComboAt(int k, int at) { autoAt_[k] = std::clamp(at, 0, int(auto_[k].size()) - 1); }
    void DebugKeepOne(bool on) { keepOne_ = on; }   //  卖出's 每种留一件
    void DebugFavFilter() { filter_.autoFav = true; scroll_ = 0; }   //  筛选 其他: 自动喜爱
    void DebugSellAll() { Refresh(); sellMode_ = true; chosen_.assign(relics_.size(), 0); ChooseMany(SellPool(), 1); }   //  卖出 + 全选
    //  卖出's 喜爱 side: n < 0 every one in the list chosen, else the first n; done 1 / 2: 喜爱 / 取消喜爱 applied, t s in
    void DebugFavPick(int n, int done = 0, float t = 0);
    void DebugBan(const std::vector<int>& v) { ban_ = v; drawRead_ = true; }   //  排除
    void DebugStar(const std::vector<int>& v) { star_ = v; drawRead_ = true; }   //  收藏
    std::string DebugStarRoundTrip();            //  收藏 through settings.ini's text and back (report, PASS / FAIL)
    std::string DebugDrawRoundTrip();            // 排除 / 自动标记 through settings.ini's text and back (report, PASS / FAIL)
    void DebugSkipShow() { skipShow_ = true; }
    void DebugStageRow(int row) { drawRow_ = row; stageKeys_ = true; }
    void DebugEquipFx(int k, float t);           // the k-th relic of the grid equipped, t seconds into its flight
    void DebugSellFx(int n, float t);            // n relics sold, t seconds into the motes
    void DebugMouse(float x, float y) { debugMouse_ = {x, y}; }
    void DebugSettleScroll(float s) { settleTop_ = settleShown_ = s; }   // preview: 获得的遗物 scrolled
    void DebugSumScroll(float s) { sumScroll_ = sumShown_ = s; sumMax_ = 1e6f; }   // preview: 遗物带来的效果 scrolled
    void DebugKeyRange(int k0, int k1);          // 卖出 by keys: held from cell k0 to cell k1
    void DebugPullSell(int bits, int focus) { pullSell_.assign(pulledCopy_.size(), 0); for (int i = 0; i < int(pullSell_.size()); ++i) pullSell_[i] = (bits >> i) & 1; if (focus >= 0) { resFocus_ = focus; stageKeys_ = true; } }
    void DebugFilterNew() { filter_.fresh = true; }
    void DebugFilterWorn() { filter_.equipped = true; Refresh(); }
    void DebugFilterFav(bool on = true) { filter_.fav = on; Refresh(); }
    //  新手引导 (ui_guide.h): on the page's first opening; [Guide] relic in this ini (the host's EldenNR-Abyss.ini)
    void SetGuideIni(const std::wstring& ini) { guideIni_ = ini; }
    void DebugGuide(int step, uint32_t oldSold, int oldMurk) { pOldSold_ = oldSold; pOldMurk_ = oldMurk; GuideStart(step); guide_.t = guide_.in = 1; }   // preview
    void DebugGuideDue(uint32_t oldSold, int oldMurk) { pOldSold_ = oldSold; pOldMurk_ = oldMurk; guideForce_ = true; }   // preview: as a first opening
    // 查看: one player of the party (party_[0] = you)
    struct Member {
        std::string name;
        uint64_t steam = 0;                 // 0 = you
        int hero = 0;
        std::vector<relic::Relic> relics;   // what equip points into
        int equip[relic::kSlots] = {-1, -1, -1, -1, -1, -1, -1};
        uint8_t bad = 0;                    // bit s: the relic in socket s fails the check (非常规)
        uint8_t made = 0;                   // bit s: the relic in socket s is 自制 (no mark)
        bool stats = false; int level = 0, base[8]{}, total[8]{};   // 能力值 (relic_api::Stats; false = its Core sends none)
        //  天赋: the build (nullptr: none came), the hero it is for, its preset (-1 none); other = another tree version
        std::shared_ptr<yongye::Build> tree; int treeHero = -1, treePreset = -1; bool treeOther = false; uint32_t treeSeq = 0;
    };
    void EnterView();                    // 查看: in a run, your relics and the teammates' (Core sends / receives them), read only
    void PollPeers(bool force);          // the teammates again when Core's copy moved (keeps the shown player)
    void SetCoreHero(int core);          // Core's hero; coreHero_ = it, or at 选角 the hero picked there
    void ViewHeroMoved();                // 查看 open while coreHero_ changed: your row, the 当前 card and the focus again
    void PollStats();                    // everyone's 等级 / 能力值 (each poll; they move with level-ups and effects)
    void DebugViewRow(int row) { viewRow_ = row; viewKeys_ = true; }   // 0 核心遗物, 1..6 the sockets
    // 查看's player names: user text in any script, and the UI font is a subset of
    // our own literals. As in the party room (party_name_raster.h) a name is drawn once by Windows into a strip: the host
    // takes the names wanted and hands each strip back (sprite, its pixel size, the em it was drawn at).
    std::vector<std::string> TakeNameWants() { std::vector<std::string> v; v.swap(nameWant_); return v; }
    // the same for another page (天赋树 导入's plan name): asks for the strip, draws it once it is up
    float PlayerName(const std::string& n, float x, float cy, float px, ImU32 col, float maxW) { WantName(n); return DrawPlayerName(n, x, cy, px, col, maxW); }
    // 方案: the player's plans, one 方案码 a line in planFile; 上传 sends one to the community site as a draft with the
    // pass the launcher leaves in linkFile while it is signed in to an account (plan_net.h)
    void SetPlanFiles(const std::wstring& planFile, const std::wstring& linkFile) { planFile_ = planFile; planLink_ = linkFile; plansRead_ = false; }
    std::function<bool(int hero, const yongye::Build&)> onApplyTree;   // 套用: false = not enough points
    std::function<bool(int hero, yongye::Build&)> onCurrentTree;       // 保存当前: the hero's build now
    void DebugPlans(const std::vector<std::string>& codes, int sel, const std::string& web = {});   // preview (web: as the site answers)
    void DebugPlanRename(const char* text) { planNaming_ = true; planName_ = text; }
    void DebugPlanTo(int vessel, int tree, int row) { PlanToOpen(); planToVessel_ = vessel; planToTree_ = tree; planToRow_ = row; planToT_ = 1; }   // preview
    void DebugPlanApply(int vessel, int tree) { PlanApply(vessel, tree); }   // preview: 套用 there at once
    void DebugPlanSave(const char* name) { PlanNew(); if (planSaving_ && name) planDraft_.name = name; planSaveT_ = 1; }   // preview: 保存当前's dialog
    //保存为方案 from the 天赋树 page:
    // the same dialog over that page (the host frames it there, FrameOver, while the page gets no input); its toasts go to
    // that page (TakeOverNote)
    bool OpenSaveOver(int hero);
    bool SaveOver() const { return saveOver_; }
    void CancelOver() { saveOver_ = planSaving_ = false; }
    void FrameOver(const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen);
    const char* SaveOverKeys() { overKeys_ = padHints_ ? PadLine(PlanSaveKeys(true)) : PlanSaveKeys(false); return overKeys_.c_str(); }   // the pad column's buttons
    bool OwnsPad() const { return visible_ || saveOver_; }   // the host moves the pad's buttons as 设置 has them (PadPhys)
    bool OverPad() const { return padHints_; }
    bool TakeOverNote(std::string& text, bool& warn) {
        if (overNote_.empty()) return false;
        text.swap(overNote_); overNote_.clear(); warn = overWarn_;
        return true;
    }
    //  the 天赋树 page's 导入: hero's plans that carry a 天赋 (own, then the site's 网页 / 收藏, fetched as the 方案 page does)
    std::vector<plan::Listed> TreePlans(int hero);
    void DebugSaveOver(int hero, int rel, int tree) {
        OpenSaveOver(hero); planSaveT_ = 1;
        if (rel >= 0) planSaveRel_ = rel && planDraft_.Relics();
        if (tree >= 0) planSaveTree_ = tree && planDraft_.tree;
    }
    void SetNameStrip(const std::string& name, ImTextureID tex, float w, float h, float em) { names_[name] = {tex, w, h, em, nameTick_}; }
    //once a frame. Names not wanted or drawn for `keep` calls leave (a rename made one per
    // keystroke); the caller frees their textures. Drawn again later = asked for again.
    std::vector<std::string> TakeStaleNames(unsigned keep) {
        ++nameTick_;
        std::vector<std::string> v;
        for (auto it = names_.begin(); it != names_.end();)
            if (nameTick_ - it->second.used > keep) { v.push_back(it->first); it = names_.erase(it); } else ++it;
        return v;
    }
    bool HasName(const std::string& name) const { return names_.count(name) != 0; }
    static std::string (*debugName)(uint64_t steam);   // preview: names without Steam (0 = you)
    // 设置: the page's own keys, kept by the host in the ini ([Relic] open_key / filter_key /...). While the page is up
    // the host reads the filter / sort / fav / sell / info keys from here instead of F / X / V / Del / I.
    // 任务 / 本局诅咒 / 邀请队友 too ([Quest] list_key, [Shenyuan] curse_key, [Party] invite_key, BindSection).
    // 记录 ([Record] key)
    enum Bind { BindOpen, BindQuest, BindCurse, BindInvite, BindRecord, BindFilter, BindSort, BindFav, BindSell, BindInfo, kBinds };
    int BindVk(int b) const { return b >= 0 && b < kBinds ? binds_[b] : 0; }
    void SetBinds(const int* vk) { for (int b = 0; b < kBinds; ++b) if (KeyCandidate(vk[b])) binds_[b] = vk[b]; }
    void SetReserved(const int* vk, int n) { reserved_.assign(vk, vk + n); }   // the host's other keys (局域网 F10)
    static int BindDefault(int b);
    //  the pad column: 筛选 排序 喜爱 卖出 详情 on Start X View Y R3 by default ([Relic] filter_pad ...); a row takes
    // any of Start X View Y R3 L3 and 清理非常规 has the one left over. While the page is up the host reads the pad
    // through PadPhys: the button now doing what the Xbox-named one did (the screens and their hints keep the Xbox names).
    static constexpr int kPadBinds = BindInfo - BindFilter + 1;
    unsigned short PadBind(int i) const { return i >= 0 && i < kPadBinds ? padBinds_[i] : 0; }
    void SetPadBinds(const unsigned short* b);
    unsigned short PadPhys(unsigned short xbox) const;
    static const char* PadBindKey(int i);   // its ini name
    // 其他: 跳过抽取动画 (the 抽取 page's 跳过动画 box, the same switch), 获得遗物提示 (the hub's hint after a run),
    // 自制遗物失效 / 非常规遗物失效 (this player's switches; the room's = the owner's since, Core)
    enum Pref { PrefSkip, PrefHint, PrefOffMade, PrefOffOdd, kPrefs };
    bool PrefOn(int o) const { return o == PrefSkip ? skipShow_ : o == PrefHint ? hintOn_ : o == PrefOffMade ? offMade_ : o == PrefOffOdd && offOdd_; }
    void SetPrefs(const bool* v) {
        skipShow_ = savedSkip_ = v[PrefSkip]; hintOn_ = savedHint_ = v[PrefHint];
        offMade_ = savedOffMade_ = v[PrefOffMade]; offOdd_ = savedOffOdd_ = v[PrefOffOdd];
    }
    static const char* PrefKey(int o);    // its ini name
    // 字号 : 100–140 % (; was 120) (ui_text_scale.h), ini [Display] text_scale; every screen takes it at once. This page's
    // row and the corner over the full screens (text_size_corner.h) share uitext::pct; the host writes the ini when it moves.
    int TextSize() const { return uitext::pct; }
    void SetTextSize(int p) { uitext::Set(p); }
    // 抽取's 排除 and 自动标记 喜爱 / 卖出 with their 至少 N 条: kept by the host in the player's settings.ini, not the
    // install's ini, which every package brings anew (自动标记 was kept
    // nowhere before). [Relic] draw_ban / auto_fav / auto_sell = "fid:variant,..." (lines no longer in the pool drop out),
    // auto_fav_need / auto_sell_need.
    //  组合: auto_fav / auto_sell = the first 组合 (as before: older builds read it), auto_fav_more / auto_sell_more = the
    // others, "need|fid:variant,...;need|...". sell_keep_one = 卖出's 每种留一件.
    enum DrawList { DrawBan, DrawFav, DrawSell, kDrawLists };
    static const char* DrawListKey(int k);      // its ini name
    static const char* DrawNeedKey(int k);      // 至少 N 条's ini name (nullptr: 排除 has none)
    static const char* DrawMoreKey(int k);      //  the other 组合's ini name (nullptr: 排除 has none)
    std::string DrawListText(int k) const;
    std::string DrawMoreText(int k) const;
    void SetDrawMore(int k, const std::string& t) { drawMore_[k] = t; drawRead_ = false; }
    bool KeepOne() const { return keepOne_; }
    void SetKeepOne(bool on) { keepOne_ = savedKeep_ = on; }
    int DrawNeed(int k) const { return k == DrawBan ? 1 : FirstCombo(k - DrawFav).need; }
    void SetDraw(int k, const std::string& t, int need) { drawText_[k] = t; drawNeed_[k] = need; drawRead_ = false; }
    //  收藏 lines starred in the line list sit in a 收藏 group at its
    // top (筛选's 词条, 抽取's 排除 / 自动标记); the star is the player's alone (no list takes the line by it). Kept with the
    // lists above: settings.ini [Relic] line_star = "fid:variant,..." (lines gone from the catalog drop out).
    static const char* StarKey() { return "line_star"; }
    std::string StarText() const;
    void SetStar(const std::string& t) { starText_ = t; drawRead_ = false; }
    bool TakeDrawChanged() {             // 排除 / 自动标记 / 收藏 moved since the last call (the host writes settings.ini)
        if (!drawRead_) return false;    // not read yet: the empty lists are not the player's
        bool c = false;
        for (int k = 0; k < kDrawLists; ++k) {
            std::string t = DrawListText(k);
            if (t != drawText_[k] || DrawNeed(k) != drawNeed_[k]) { drawText_[k] = std::move(t); drawNeed_[k] = DrawNeed(k); c = true; }
            std::string more = DrawMoreText(k);
            if (more != drawMore_[k]) { drawMore_[k] = std::move(more); c = true; }
        }
        if (keepOne_ != savedKeep_) { savedKeep_ = keepOne_; c = true; }
        if (std::string s = StarText(); s != starText_) { starText_ = std::move(s); c = true; }
        return c;
    }
    bool TakeSettingsChanged() {         // keys or switches moved since the last call (the host writes the ini)
        const bool c = bindsChanged_ || skipShow_ != savedSkip_ || hintOn_ != savedHint_ || offMade_ != savedOffMade_ || offOdd_ != savedOffOdd_ ||
                       settleMode_ != savedSettle_ || guard_ != savedGuard_ || tipsOn_ != savedTips_;
        bindsChanged_ = false; savedSkip_ = skipShow_; savedHint_ = hintOn_; savedOffMade_ = offMade_; savedOffOdd_ = offOdd_; savedSettle_ = settleMode_;
        savedGuard_ = guard_; savedTips_ = tipsOn_;
        return c;
    }
    static const char* KeyName(int vk);
    static bool KeyCandidate(int vk);    // a key the page can take: letters, digits, F1..F12, Del / Ins / Home / End, ~
    static const char* BindKey(int b);   // its ini name
    static const char* BindSection(int b);   // its ini section
    // a row waits for a key, or a name is being typed: the open key does not close
    bool WaitingKey() const { return visible_ && (capture_ >= 0 || planNaming_ || planSaving_ || vesselNaming_ >= 0 || (pickTyping_ && condPick_ >= 0) || LineTyping()); }
    void DebugSetting(int row, int capture) { DebugTab(4); setRow_ = row; capture_ = capture ? row : -1; capturePad_ = capture == 2; }
    void DebugFresh(int n) { for (int i = int(relics_.size()) - 1; i >= 0 && n > 0; --i) if (!relics_[i].IsCore() && !inUse_[i]) { relics_[i].fresh = true; --n; } }

    struct Filter {
        uint8_t colors = 0;      // bit = colour; 0 = any
        uint8_t grades = 0;      // bit g = 品阶 g; 0 = any
        bool fav = false, unequipped = false, fresh = false, cores = false;   // cores: 强化 lists only 核心遗物
        bool equipped = false;   // 已装备 (in any vessel); never together with unequipped
        //the lines picked, and how many of
        // them a relic must have (1 .. lines picked, at most the 3 a relic has; kept while lines come and go)
        std::vector<int> lines;
        int need = 1;
        std::vector<int> must;   //of lines, the ones a relic must carry (and 至少 N 条 still holds)
        bool autoFav = false;    //only relics any 自动喜爱 组合 hits (as set now)
        bool Any() const { return colors || grades || fav || unequipped || equipped || fresh || cores || !lines.empty() || autoFav; }
    };

private:
    friend struct DeckFixture;   // tools/deck_test.cpp
    // Core
    bool Bind();                       // finds Core's exports (false: no relics)
    bool Sync(bool force);             // reads the header; the whole list when Core's sequence moved
    int32_t Req(uint32_t op, int a, int b, int c, const uint32_t* uids, uint32_t n);
    bool ReqOk(int32_t st);            // a refused request: its toast; true = done
    uint32_t UidOf(int idx) const { return idx >= 0 && idx < int(relics_.size()) ? relics_[idx].uid : 0; }
    float TabX(int t) const;
    float OpenA() const;   // the page in: eased; out: evenly
    struct Fade { float back, head, body; };
    Fade Layers() const;   //  the page's layers in / out one after another (backdrop, header, the page)
    void Emit(AbyssUiCue c) { if (onCue) onCue(c); }
    void Toast(const std::string& t, bool warn = false) {
        if (saveOver_) { overNote_ = t; overWarn_ = warn; return; }   // the dialog is over the 天赋树 page; it shows them
        toast_ = t; toastT_ = 2.4f; toastWarn_ = warn;
    }
    // data
    void Refresh();                    // shown_ (filter + sort) and inUse_
    bool Passes(const relic::Relic&, int idx) const;
    int Looked() const;                // the relic looked at (hover / drag / key focus), or -1
    int TargetSocket() const;          // where Enter / a click would put it (the socket keeps what it holds), or -1
    int DetailIdx() const;             // what the detail box shows, or -1
    bool CoreMode() const { return tab_ == 0 && socket_ == relic::kCore; }
    // 方案: the plan page shows the plan's relics in the sockets; R reads a relic by index either way
    static constexpr int kPlanBase = 1 << 20;
    bool PlanTab() const { return tab_ == 5 && !view_; }   // 查看 keeps tab_ as the page left it
    const relic::Relic& R(int i) const { return i >= kPlanBase ? planRel_[i - kPlanBase] : relics_[i]; }
    std::vector<int> SellPool() const { return CoreMode() ? CoreCopies(coreEngine_) : shown_; }   // what 全选 takes
    int FitColor() const;              // the chosen socket's colour while it narrows the list (-1: none)
    std::vector<int> CoreCopies(int engine) const;
    void SyncCore();
    void SwitchTab(int t);
    // what the sockets would hold if the hovered / dragged relic went in now (the sockets and totals preview it)
    struct SlotView {
        int at = -1, idx = -1;   // idx goes into socket at (-1: nowhere)
        int from = -1, back = -1;   // a socket it leaves (dragged out of it); back = what moves into from (a swap)
        bool off = false;        // dragged off the sockets: from empties
        bool Changes() const { return at >= 0 || off; }
    };
    SlotView Preview() const;
    int ViewAt(const SlotView&, int s) const;
    relic::Totals TotalsOf(const SlotView*) const;   // nullptr: as equipped
    uint8_t SocketColor(int) const { return relic::kAny; }   // every vessel is plain white
    int Counted(int s) const { return view_ && OffAt(s) ? -1 : EquippedAt(s); }   // what the totals count
    bool FitsAt(int s, const relic::Relic& r) const { return relic::Fits(SocketColor(s), r, s); }
    int EquippedAt(int s) const { return PlanTab() ? (planOn_[s] ? kPlanBase + s : -1) : equip_[hero_][vessel_[hero_]][s]; }
    int SocketOf(int relicIdx) const;  // where this vessel holds it, or -1
    std::string VesselOf(int relicIdx) const;   // the other vessel that holds it ("送葬者杯盅"), or ""
    int Into(int relicIdx) const;      // where equipping it would put it, or -1
    int SocketAt(ImVec2 m) const;      // the socket under the mouse, or -1
    void Equip(int socket, int relicIdx, ImVec2 from = {-1, -1}, float size = 0);   // from: where it flies in from / fades (-1: none)
    void Activate(int relicIdx);       // 装备 tab: equip / take off
    void Drop(int relicIdx, int from, int to);   // a drag ends: from / to sockets (-1: the grid / nowhere)
    void OpenUpgrade(int relicIdx);
    bool Sellable(int idx) const;
    bool Pickable(int idx) const;      //  卖出 / its 喜爱 side: what a click, 框选 or 全选 may take
    void SetFavPick(bool on);          //  卖出｜喜爱: the side switched (the chosen ones it can't take let go)
    void FavChosen(bool on);           //  喜爱 / 取消喜爱 on the chosen ones (the mode stays)
    void PickTitle(float* favX, float* endX) const;   //  卖出｜喜爱: where 喜爱 starts, where the title ends
    void SellChosen(bool fx = true);   // fx: the grid's cells fade, their murk flies up
    void SellPulled();                 // 抽取 results: the ones marked 卖出
    int ResultFuncLines(int i) const;  // 抽取 results: lines of the longest 特色 in relic i's row (the numbers line up under it)
    float ResultChipY(int i) const;    // 抽取 results: relic i's 卖出 chip
    // 自动标记: 0 喜爱 1 卖出.: each list is up to kCombos 组合, each its own lines
    // and 至少 N 条; a drawn relic is marked when any 组合 hits. AutoList = the 组合 the picker edits.
    struct Combo { std::vector<int> lines; int need = 1; std::vector<int> must; };   // must: 必须 (of lines)
    static constexpr int kCombos = 5;
    std::vector<int>& AutoList(int k) { return auto_[k][autoAt_[k]].lines; }
    const std::vector<int>& AutoList(int k) const { return auto_[k][autoAt_[k]].lines; }
    const Combo& FirstCombo(int k) const;          // the first 组合 with lines (else the first)
    bool AutoAny(int k) const;                     // any 组合 of list k has lines
    bool AutoHolds(int k, int e) const;            // any 组合 of list k has line e
    int AutoSets(int k) const;                     // 组合 with lines
    void AutoClear(int k) { auto_[k].assign(1, Combo{}); autoAt_[k] = 0; }
    void AutoTidy(int k, bool keepEdited = false); // empty 组合 go (one stays; keepEdited: the edited one too), the edited one kept in range
    static bool ComboHit(const relic::Relic& r, const Combo& c);
    static bool LinesHit(const relic::Relic& r, const std::vector<int>& lines, int need, const std::vector<int>& must);   //  至少 N 条 + 必须
    //  至少 N 条: how many of list k a drawn relic must carry (1 .. lines picked, at most the 3 a relic has)
    int AutoNeedMax(int k) const { return NeedMax(3 + k); }
    int AutoNeed(int k) const { return Need(3 + k); }
    //  the line lists (all take several lines now): ck 0 筛选's 词条, 3 / 4 自动喜爱 / 自动卖出
    //  ck 5: 抽取's 排除 (no 至少 N 条)
    static constexpr int kBanPick = 5;
    std::vector<int>& PickList(int ck) { return ck == kBanPick ? ban_ : ck >= 3 ? AutoList(ck - 3) : filter_.lines; }
    const std::vector<int>& PickList(int ck) const { return ck == kBanPick ? ban_ : ck >= 3 ? AutoList(ck - 3) : filter_.lines; }
    std::vector<int>& PickMust(int ck) {   //  必须 of the list (排除: none)
        static std::vector<int> none; none.clear();
        return ck == kBanPick ? none : ck >= 3 ? auto_[ck - 3][autoAt_[ck - 3]].must : filter_.must;
    }
    int& NeedOf(int ck) { static int one; one = 1; return ck == kBanPick ? one : ck >= 3 ? auto_[ck - 3][autoAt_[ck - 3]].need : filter_.need; }
    int NeedMax(int ck) const { return ck == kBanPick ? 1 : std::clamp(int(PickList(ck).size()), 1, 3); }
    int Need(int ck) const { return ck == kBanPick ? 1 : std::clamp(ck >= 3 ? auto_[ck - 3][autoAt_[ck - 3]].need : filter_.need, 1, NeedMax(ck)); }
    void ReadDraw();                   // 排除 / 自动标记: settings.ini's entries, once the catalog is up
    bool BanFits(int e) const;         // 排除 one more: within kBanMax and its pool's kBanPct %
    bool BanRoom(int e);               // the same, else its toast
    bool AutoHit(const relic::Relic& r, int k) const;
    void ToggleFav(int idx, ImVec2 at = {-1, -1});   // at: where its star is (the pop)
    void Pull(int n);                  // 抽取
    void Upgrade();
    int MaxTarget() const;             // the highest 品阶 the selected relic can reach now
    float PullEnd() const;             // when the last relic of the pull has landed and its lines are up
    int Price() const { return relic::DrawPrice(drawColor_ >= 0, false) + relic_api::kBanMurk * BanPaid(); }
    //the 排除 a 抽取 pays for: a 定向 colour, its own 特色 and the numbers (Core BanPaid)
    int BanPaid() const { int n = 0; for (int e : ban_) { const int p = relic::BanPool(e); n += drawColor_ < 0 || p == 4 || p == drawColor_; } return n; }
    bool InBox(int k) const;           // 框选 (or a key range): cell k of shown_ is inside it
    bool Boxing() const { return (boxOn_ && boxMoved_) || (keyFrom_ >= 0 && keyMoved_); }
    bool CellCenter(int idx, ImVec2* c) const;   // where the grid shows this relic (false: scrolled away)
    ImVec2 SlotCenter(int s) const;
    void SpawnFly(int idx, ImVec2 from, int socket, float size);   // a relic flies into a socket and lands
    void DrawFx(float a);
    bool Flying(int socket) const;     // a relic is still on its way into this socket
    // input
    void InputEquip(const UiInput&, ImVec2 m);
    void InputUpgrade(const UiInput&, ImVec2 m);
    void InputDraw(const UiInput&, ImVec2 m);
    bool InputToolbar(const UiInput&, ImVec2 m);
    bool InputGrid(const UiInput&, ImVec2 m, bool* activated);
    bool InputCore(const UiInput&, ImVec2 m);
    bool InputFilter(const UiInput&, ImVec2 m);
    bool InputPick(const UiInput&, ImVec2 m);
    bool InputConfirm(const UiInput&, ImVec2 m);
    void OpenSigil();
    int SigilMax() const;
    void InputSigil(const UiInput&, ImVec2 m);
    bool CanRecast() const;            // the selected relic has a line it may still change (重铸)
    void OpenRecast();
    void InputRecast(const UiInput&, ImVec2 m);
    void Recast();
    // drawing
    void DrawBackground(float a);
    void DrawHeader(float a);
    void DrawFooter(float a);
    void DrawVessels(float a);
    void DrawSlot(int s, const SlotView&, float a);
    void DrawSockets(float a);
    void DrawTotals(float a);
    void DrawToolbar(float a);
    void DrawPickTitle(float a);       //  卖出's title (卖出｜喜爱, 已选择 N): the list and the 核心遗物 view
    void DrawToolbarRest(float a);
    struct Act { int glyph; const char* label; const char* key; bool on; unsigned col; };
    int ToolActs(Act* out, float* x, float* w) const;   // the list's actions as drawn (right-aligned from the list's edge)
    float ToolLeft() const;      // where the list's title and count end (the actions keep right of it)
    int BadSellable() const;                            // 非常规 relics that 卖出 would take
    void ChooseBad();                                   // 清理非常规 = those chosen, the 卖出 check open
    void Export();                                      //  导出: ExportText on the clipboard
    mutable std::string goLabel_;                       // 卖出: what the chosen ones fetch (ToolActs points at it)
    void DrawGrid(float a);
    void DrawDetail(float a);
    void DrawUpgrade(float a);
    void DrawDraw(float a);            // 抽取: chances, 保底, the altar, the buttons, 记录
    void DrawReveal(float a);          // 抽取: the show and the relics
    void DrawDrawSides(float a, bool show);   // 抽取: 定向, chances, 保底, 记录
    void DrawDrawButtons(float a);     // 抽取: 抽取一次 / 抽取十次, 跳过动画
    void DrawSkip(float a, bool focus);   // 抽取: the 跳过动画 box
    void DrawCore(float a);
    void DrawFilter(float a);
    void DrawPick(float a);
    void DrawConfirm(float a);
    void DrawSigil(float a);
    void DrawRecast(float a);
    void DrawDragged(float a);
    void DrawRelicIcon(const relic::Relic&, float cx, float cy, float size, float a);
    void DrawCoreIcon(int engine, float cx, float cy, float size, float a);
    void DrawGradeBadge(int grade, float cx, float cy, float a, float px = 20);
    void DrawCell(const relic::Relic&, float x, float y, float a);   // a grid cell's frame + icon + 品阶
    float DrawLines(const relic::Relic&, float x, float y, float w, float a, float px = 20, float rowH = 0, float numW = 0);   // the detail box's lines
    void DrawRelicLines(const relic::Relic&, float x, float y, float w, float a, float h = 0);   // 核心遗物 copies (centred in h)
    std::string RelicName(const relic::Relic&) const;
    // 查看
    float ViewTabX(int k) const;
    float ViewTabW() const;
    int ViewLook() const;              // the socket hovered / under the keys, or -1
    void FrameView(const UiInput&);
    void InputView(const UiInput&, ImVec2 m);
    void DrawViewHeader(float a);
    void DrawViewList(float a);
    void DrawViewStats(float a);         // 能力值
    void DrawViewShade(float a);         // 查看 is a panel down the right side
    void DrawViewFoot(float a);
    // 记录: 查看's third page, viewTab_ 2 (relic_view_record.inc)
    void ViewPage(int p);               // to 遗物 / 天赋 / 记录
    void InputViewRecord(const UiInput&, ImVec2 m);
    void DrawViewRecord(float a);
    float RecordNameAt(const char* n, float x, float cy, float px, ImU32 col, float maxW);
    bool recordOnly_ = false;           // at the hub on 记录's key: 记录 alone, only yours
    int recTab_ = 0, recHoldDir_ = 0; uint32_t recSerial_ = 0; uint64_t recWho_ = ~0ull;
    float recScroll_ = 0, recScrollTo_ = 0, recContent_ = 0, recArea_ = 1, recHoldAt_ = 0;
    //  the row looked at (its 潜在能力's text in a tip): the keys' row (↑ ↓) or the one under the mouse; rows counted
    // from the top of the tab's list as drawn
    int recFocus_ = 0, recHover_ = -1, recTop_ = 0, recCount_ = 0, recTipPrev_ = -2; bool recKeys_ = false; float recTipT_ = 0;
    float recTabX_[5]{}, recTabW_[5]{};
    float recDebug_ = 0;   // preview: where a new list opens
    std::vector<std::pair<int, int>> recOrder_;   //  the tab's rows as drawn: {group, row}
    float viewOffX_[2]{}, viewOffW_[2]{}, viewShopX_ = 0, viewShopW_ = 0;   // the foot's switches / 刷新商品 as drawn (clicks)
    // 遗物 / 天赋 pages, 选角. the 天赋 page draws the 天赋树 page's own map; a
    // card under the mouse / keys shows below what it holds before it is taken (click / Enter)
    bool WantView() const { return inRun_ || select_; }
    bool Picking() const;              // 选角 and the shown player is you: the 器皿 / 天赋预设 row instead of 能力值
    int PickCount() const;             // its cards: 5 器皿, or the presets (+ 当前 when the build at open matched none)
    int PickOn() const;                // the card in use (-1: none)
    int PickLook() const;              // the card looked at (mouse / keys), when it is not the one in use (-1)
    float PickX(int k) const; float PickW() const;
    void UsePick(int k);
    void DrawViewTabs(float a);
    void DrawViewPick(float a);
    const yongye::Build* TreeShown(const Member&, int& hero) const;   // what the 天赋 page draws (a looked-at preset's build)
    void LayoutTree(const Member&);    // arms_ and treeOrder_ for what the page draws
    void DrawViewTree(float a);
    void InputTree(const UiInput&, ImVec2 m);
    std::uint32_t voteReasons_ = 0;  // live HUD subject, not the local lock
    void ShareTree();                  // Pump: your build to Core (TreeShare) when it changed
    void PollTreePeers();              // the teammates' builds onto party_
    void FillOwn(Member& m, int vessel) const;   // your relics as that vessel holds them
    YongyeUI* yy_ = nullptr;
    void* treePeers_ = nullptr; void* treeShare_ = nullptr;
    bool select_ = false;
    float viewTabX_[3]{}, viewTabW_[3]{};   // 遗物 / 天赋 / 记录 as drawn (clicks)
    int viewTab_ = 0, pickFocus_ = 0, pickWant_ = -1, pickHover_ = -1;   // pickWant_: a card chosen this frame (used after the frame's swap)
    uint8_t vesselHas_[relic::kVesselCount]{};   // the 器皿 cards: socket bits that hold a relic (read before the frame's swap)
    std::shared_ptr<yongye::Build> treeKeep_; std::vector<uint32_t> deckKeep_; int treeKeepHero_ = -1;   // 选角: the build before a preset was taken (当前)
    std::vector<uint8_t> treeSent_; unsigned long long treeShareAt_ = 0;
    struct ArmRow { int arm = 0; std::string head; int pts = 0; };
    std::vector<ArmRow> arms_; std::vector<int> treeOrder_;   // the branches' heads; the lit nodes branch by branch (↑ ↓)
    int treeFocus_ = -1, mapHover_ = -1; bool treeKeys_ = false;

    const SpriteBank* sp_ = nullptr;
    ImFont* body_ = nullptr;
    ImFont* bold_ = nullptr;
    bool visible_ = false, closing_ = false;
    float openT_ = 0, time_ = 0, tabFade_ = 1, tabT_ = 1, tabFrom_ = 0, toastT_ = 0;
    int tabDir_ = 1;             // the last page switch went right (1) / left (-1): the page slides in from there
    std::string toast_; bool toastWarn_ = false;
    int tab_ = 0;                // 0 装备, 1 强化, 2 抽取, 3 词条, 4 设置, 5 方案 (shown before 设置)
    int hero_ = 9;
    int vessel_[relic::kHeroCount] = {};
    int equip_[relic::kHeroCount][relic::kVesselCount][relic::kSlots];
    std::vector<relic::Relic> relics_;
    std::vector<int> shown_;     // the list after 筛选 + 排序
    std::vector<char> inUse_;    // equipped in any vessel
    int socket_ = -1;            // chosen socket (装备); kCore = the 核心遗物 socket; -1 = none
    int keySocket_ = 0;          // keyboard focus on the sockets
    int sel_ = -1;               // selected relic (index into relics_)
    int hover_ = -1, debugHover_ = -1, hoverSocket_ = -1;
    int lastLook_ = -1;          // 装备: the detail box keeps the last relic looked at (no flicker between cells)
    int seenIdx_ = -1; float seenT_ = 0;   // a relic looked at this long loses its new mark
    Filter filter_;
    int sort_ = 0;               // 0 获得顺序 1 品阶 2 颜色 3 特色
    int scroll_ = 0;             // grid rows scrolled
    bool dragBar_ = false;
    bool keysOnGrid_ = false;    // keyboard focus: grid / 核心遗物 view (true) or sockets
    bool vesselFocus_ = false;
    bool saveFocus_ = false;     // the keys on 保存为方案 (↑ from the 器皿 row)
    bool keysLead_ = false;      // the keys / a pad were used last: the resting mouse hovers nothing until it moves
    // mouse press → click or drag
    int pressIdx_ = -1, pressSocket_ = -1;   // what the left button went down on (a relic of the grid / a socket)
    ImVec2 pressAt_{0, 0};
    int dragIdx_ = -1, dragFrom_ = -1;       // dragging this relic (from this socket, -1: the grid)
    int debugDropAt_ = -2;                   // DebugDrag: the socket it hangs over (-2: no debug drag)
    ImVec2 debugMouse_{-1, -1};              // screenshots: a fixed mouse (x < 0: the real one)
    float debugHold_ = -1; int debugHoldWhat_ = 0;
    bool debugFreeze_ = false;               // screenshots: the 抽取 show holds still
    int murk_ = 0;
    int sigils_ = -1;            // 为王之证 held (-1: Core cannot read it)
    float murkShown_ = 0;        // the header's number rolls to murk_
    int unlocked_ = 1;           // highest 品阶 unlocked
    int misses_ = 0;             // 抽取: draws since the last top 品阶
    uint32_t nextGot_ = 0;
    // Core
    void* poll_ = nullptr; void* request_ = nullptr; void* peers_ = nullptr; void* stats_ = nullptr;
    uint32_t peerSig_ = 0; int peerTick_ = 0;
    bool bound_ = false, coreLoaded_ = false, inRun_ = false;
    uint32_t seq_ = 0, settleSeq_ = 0;
    int sentCleared_ = -1, sentMode_ = -1, sentLevel_ = -1;
    int treeHero_ = -1; uint32_t treeAe_[64]{}, treeN_ = 0; bool treeDirty_ = false, startAsk_ = false;   // SetTree / AskStart, not yet taken by Core
    unsigned long long pumpAt_ = 0, resultAt_ = 0;
    bool wasInRun_ = false, resultSent_ = false, settleDue_ = false, settleOnly_ = false;
    uint32_t runSettleSeq_ = 0;        // Core's settleSeq as this run began: a new one = this run's relics
    int coreHero_ = 0;
    int deckHero_ = -1; std::vector<uint32_t> deck_; bool deckDirty_ = false;   // SetDeck, not yet taken by Core
    int coreRaw_ = 0, selectHero_ = -1;   // Core's hero; the one picked at 选角 (-1 unknown)
    bool heroMoved_ = false;              // coreHero_ changed: 查看 catches up on its next frame
    std::vector<uint8_t> buf_;
    // 核心遗物 view
    int coreEngine_ = 0, coreRow_ = 0, coreScroll_ = 0, coreHover_ = -1;
    int coreEngFirst_ = 0; float coreEngOff_ = 0;   // the engine strip: its first place, and where it is drawn (slides to it)
    void CoreEngineInView(bool snap);
    // 筛选 and its line list
    bool filterOpen_ = false; float filterT_ = 0; int filterRow_ = 0, filterCol_ = 0;
    bool pickByHeld_ = false;   // 按持有排序 (the line list, this session)
    int condPick_ = -1, pickRow_ = 0, pickScroll_ = 0, pickLast_ = 0; float pickT_ = 0;   // condPick_ 0: 筛选's 词条, 3 / 4: 抽取's 自动标记 喜爱 / 卖出
    //the list's 颜色 (-1 任意; a colour keeps its
    // 特色 and every number) and 类别 (-1 全部, else a kGroupHead), as on 图鉴; kept while the page is open
    int pickColour_ = -1, pickGroup_ = -1;
    //  搜索: the line list's search box; typed words narrow it (every word must be in
    // the line). Typing starts on a click in the box (or ↑ from the top row); letters are letters then, ↑ ↓ Enter Esc keep theirs
    int HeldStep(const UiInput& in);   //  ↑ / ↓ held: -1 / 1 now and then (after a pause), else 0
    int holdDir_ = 0; float holdAt_ = 0;
    std::string pickQuery_; bool pickTyping_ = false;
    void PickRequery();                // the query moved: the key focus on the first line found, the list at its top
    // the same on the 图鉴 page (its box right of the colours); the query goes when the page is left
    std::string lineQuery_; bool lineTyping_ = false;
    bool LineTyping() const { return lineTyping_ && tab_ == 3; }
    // shared: the frame's typing into q (out: what the list sees then: the arrow keys ↑ ↓, Enter as confirm, the mouse;
    // Esc stops typing and leaves out empty); true when q moved
    bool TypeInto(const UiInput& in, std::string& q, bool& typing, UiInput& out);
    void DrawSearchBox(float x, float y, float w, float h, const std::string& q, bool typing, float a);
    // 卖出
    bool sellMode_ = false, confirmOpen_ = false;
    //卖出's title is 卖出｜喜爱 (click, or V / View); on the
    // 喜爱 side the same 框选 / 全选 / ranges take any relic (喜爱, 装备中 too), and 喜爱 / 取消喜爱 mark the chosen ones
    bool favPick_ = false;
    //  每种留一件: while on, 全选 / 框选 / ranges never take the last copy of a kind
    // (the same colour, lines, 品阶, 自制); copies outside the list or not for sale count as kept. A single click still can.
    std::vector<int> KindOf() const;               // per relic: its kind (the same number for identical ones)
    int ChooseMany(const std::vector<int>& idx, char set);    // bulk: these (the sellable ones) chosen = set, each kind keeping one
                                                              // while on; returns how many of them are chosen = set
    bool wasCore_ = false;             // 卖出 ends on entering / leaving the 核心遗物 view
    std::vector<char> chosen_;
    float confirmT_ = 0;
    // 为王之证 → 暗痕
    bool sigilOpen_ = false; float sigilT_ = 0; int sigilN_ = 1;
    // 重铸 (relic_api::OpRecast): the relic (uid), per line the variant picked (-1 not a line it may change), the line the keys are on;
    // afterwards a light sweeps that row of 强化
    bool recastOpen_ = false; float recastT_ = 0; uint32_t recastUid_ = 0; int recastPick_[3] = {-1, -1, -1}, recastFocus_ = 0;
    float recastFx_ = -1; int recastFxLine_ = -1;
    // 强化
    int target_ = 0;             // 品阶 to raise the selected relic to
    float upFx_ = -1;            // seconds since the last 强化 (the flash)
    int upFrom_ = 0;
    // 抽取
    std::vector<int> pulled_;    // the last pull (indices into relics_)
    std::vector<relic::Relic> pulledCopy_;   // as drawn (the cards; selling can't break them)
    float pullT_ = -1;           // seconds into the show (-1: none)
    int pullN_ = 1;              // 1 / 10: what 再抽取 repeats
    int missesShown_ = 0;        // 保底 pips: catch up when the cards have turned
    int drawFocus_ = 0;          // stage: 0 抽取一次 1 抽取十次; results: 0 再抽取 1 确定 2 跳过动画
    int drawRow_ = 4;            // stage keys: 0 颜色 (1 unused) 2 自动喜爱 3 自动卖出 4 the buttons 5 跳过动画 6 为王之证
    bool stageKeys_ = false;     // the stage shows its key focus
    int drawColor_ = -1;         // 定向 (-1: 任意)
    int poolColour_ = -1, poolGroup_ = -1;   // 词条 筛选: colour (-1 任意), group head (-1 全部, 5 核心遗物)
    // 词条: the list (rows of LineRows), the line under the mouse; tips: the line under the mouse anywhere
    int lineRow_ = -1, lineScroll_ = 0, lineHover_ = -1;
    // 设置: the keys; the row under the keys / the mouse; the row waiting for a key
    int binds_[kBinds] = {0xC0, 'J', 'K', 0x78, 'L', 'F', 'X', 'V', 0x2E, 'I'};   // 0xC0 = VK_OEM_3 (~), 0x78 = VK_F9, 0x2E = VK_DELETE
    unsigned short padBinds_[kPadBinds] = {0x0010, 0x4000, 0x0020, 0x8000, 0x0080};   // Start X View Y R3
    std::vector<int> reserved_;
    bool bindsChanged_ = false, hintOn_ = true, savedSkip_ = false, savedHint_ = true;
    bool offMade_ = false, offOdd_ = false, savedOffMade_ = false, savedOffOdd_ = false;   // 自制遗物失效 / 非常规遗物失效
    int OffBits() const { return (offOdd_ ? 1 : 0) | (offMade_ ? 2 : 0); }   // as Core takes them (OpLegal)
    uint8_t guard_ = relic_api::kGuardDefault, savedGuard_ = relic_api::kGuardDefault;   //  防误卖 (GuardIni)
    uint8_t guardRoom_ = 0; bool guardFollow_ = false, guardHold_ = false;               // the room's, from Core's Head
    //   what the room uses is what the page shows; the owner's while
    // following, the run's once 出击 (as the 查看 foot's switches, OffLocked), and then it can't move here
    bool GuardLocked() const { return guardFollow_ || guardHold_; }
    uint8_t GuardShown() const { return GuardLocked() ? guardRoom_ : guard_; }
    void GuardStep(int row, int dir);   // 设置: 防误卖 (row 0: 关 全部 蓝 紫 金) / 锁定时间 (row 1) one step
    int setRow_ = 0, setHover_ = -1, capture_ = -1;
    bool capturePad_ = false, setHoverPad_ = false;   // the waiting row's pad column; the mouse on a row's pad column
    bool textDrag_ = false;   // 字号's slider held
    bool KeyBlocked(int vk) const;
    void InputSettings(const UiInput&, ImVec2 m);
    void DrawSettings(float a);
    std::string Keys(const char* t) const;   // a footer with the page's own keys
    int lineFocus_ = -1;         // 详情 (I / R3): the detail box's line under the keys, its card beside it
    int tipLine_ = -1, tipGrade_ = 0, tipPrev_ = -1;
    bool tipKey_ = false;        // the tip comes from the keys: no delay
    ImVec4 tipAt_{0, 0, 0, 0};   // the hovered line's rect (x, y, w, h)
    float tipT_ = 0;
    void InputLines(const UiInput&, ImVec2 m);
    void DrawLinesPage(float a);
    void LinesReset();
    void ShowHolders(int e);           // 词条 → 装备 narrowed to the relics with line e (an engine: its 核心遗物 view)
    std::vector<int> HeldCounts() const;
    std::vector<int> PickCounts(int ck);   // the line list's 持有 (shared by its input and drawing)
    float LineCard(int e, int grade, float x, float y, float w, float a, bool big, bool draw);
    struct SumTip { std::string label, value; };
    SumTip sumTip_;                  // the hovered total (遗物带来的效果): what it is, where it comes from
    int tipSum_ = -1;
    float SumCard(float x, float y, float w, float a, bool draw);
    float EngineCard(int engine, float x, float y, float w, float a);
    void LineHit(int e, int grade, float x, float y, float w, float h);
    void DrawTips(float a);
    int DetailLines(int* rows, int* lines) const;   // the detail box's lines a card can show: row, line (none for a 核心遗物)
    bool InputFocus(const UiInput& in);
    std::vector<Combo> auto_[2] = {std::vector<Combo>(1), std::vector<Combo>(1)};   // 自动标记 喜爱 / 卖出: its 组合 (one at least)
    int autoAt_[2] = {0, 0};               //  the 组合 the picker edits
    std::string drawMore_[kDrawLists];     //  the other 组合 as settings.ini has them
    bool keepOne_ = false, savedKeep_ = false;   //  卖出's 每种留一件 (settings.ini sell_keep_one)
    std::vector<int> ban_;                 //  排除: pool effects a 抽取 leaves out (each adds kBanMurk to it)
    std::string drawText_[kDrawLists];     // 排除 / 自动喜爱 / 自动卖出 as settings.ini has them
    int drawNeed_[kDrawLists] = {1, 1, 1};
    std::vector<int> star_;                //  收藏: the line list's starred lines
    std::string starText_;                 // as settings.ini has them
    void StarLine(int e);                  // 收藏 on / off (the line list: its 收藏 group)
    bool drawRead_ = false;
    bool skipShow_ = false;                // 跳过动画
    float spin_ = 0;             // the well's turn (speeds up in the show)
    std::vector<relic::Relic> history_;   // 记录, newest first (Core keeps it)
    std::vector<char> pullSell_; // results marked 卖出 (sold on 再抽取 / 确定)
    int resFocus_ = -1, resLast_ = 0;   // results: keys on a relic (-1: the buttons)
    // 卖出: 框选 (anchor in grid content coordinates: y + scroll_ * row step) and Shift ranges
    bool boxOn_ = false, boxMoved_ = false, debugBox_ = false;
    ImVec2 boxAt_{0, 0};
    int boxFrom_ = -1, lastPick_ = -1;
    char boxSet_ = 1;
    float boxScrollT_ = 0, dt_ = 0;
    int keyFrom_ = -1, keyAt_ = -1;      // 卖出 by keys: Enter / A (or Shift) held from cell keyFrom_ of shown_
    bool keyMoved_ = false, keyByShift_ = false;
    // motion: flights into sockets, landings, take-offs, motes, flashes
    struct Fx {
        int kind;                // 0 fly 1 land 2 ghost (taken off / sold) 3 mote 4 murk pulse 5 star pop
        float t, dur;            // t < 0: not started yet
        ImVec2 a, b;             // from / to (virtual px)
        float s0 = 0, s1 = 0;    // icon size from / to (ghost: s1 = its card width when the frame goes with it)
        relic::Relic r;
        int socket = -1, idx = -1;
        ImVec4 c{185, 145, 255, 0};   // colour (0..255)
    };
    std::vector<Fx> fx_;
    float murkHold_ = 0;         // the header's number waits for the motes
    ImVec2 mouse_{-1, -1};
    bool padHints_ = false;
    float keyHintT_ = 0; bool keyHintPad_ = false, worldMap_ = false;   // FrameKeyHint: how long 选角 / the map has been up; a pad used last
    bool padSony_ = false;       // the pad is a PlayStation one: hints name its buttons
    const char* PadKey(const char* xbox) const;   // a button's name for the pad in use (and its 设置 column)
    std::string PadLine(const char* t) const;      // a hint line written with Xbox names, the same way
    // 查看
    bool view_ = false, viewKeys_ = false;
    uint8_t legalMine_ = 0, legalRoom_ = 0;   // the switches (bit 0 非常规遗物失效, bit 1 自制遗物失效): Core's copy of this player's / the room's
    bool legalFollow_ = false, legalHold_ = false;   //  (Core Head.legal): the room's are the owner's / fixed for the run
    bool OffLocked() const { return legalFollow_ || legalHold_; }   // the 查看 foot's switches can't move here
    //  ( with 防误卖): 设置's 禁用自制／非常规 rows show the room's too while locked, and can't move then
    bool PrefLocked(int o) const { return (o == PrefOffMade || o == PrefOffOdd) && OffLocked(); }
    bool PrefShown(int o) const { return !PrefLocked(o) ? PrefOn(o) : ((legalRoom_ >> (o == PrefOffMade ? 1 : 0)) & 1) != 0; }
    float OffW(int k) const;     // a header switch's width
    void ToggleOff(int k);
    void RefreshShop();                // 刷新商品 (Core does it on its next tick)
    void ShopLabel(const char*& st, unsigned& col, float a) const;
    bool shopOn_ = false, shopPaid_ = false; int shopFree_ = 0;   // 刷新商品 in a run (Core)
    std::vector<Member> party_;
    struct NameStrip { ImTextureID tex{}; float w = 0, h = 0, em = 0; unsigned used = 0; };
    unsigned nameTick_ = 0;   // TakeStaleNames' clock
    std::unordered_map<std::string, NameStrip> names_;   // by name; tex 0 = asked, not here yet
    std::vector<std::string> nameWant_;
    void WantName(const std::string& n);
    float DrawPlayerName(const std::string& n, float x, float cy, float px, ImU32 col, float maxW);
    float PlayerNameW(const std::string& n, float px, float maxW) const;   // what DrawPlayerName would take
    //  改名: a 器皿's name is the player's (YongyeUI::vesselName, F2 or a click on
    // the name of the one in use on 装备) or the game's; a 天赋预设's likewise (named on the 天赋树 page). Toasts keep the
    // game's names (the font only has ours).
    int vesselNaming_ = -1; std::string vesselText_;   // the 器皿 being named on 装备, its text so far
    void InputVesselNaming(const UiInput& in, ImVec2 m);
    std::string VesselName(int h, int v) const;   // without the hero: 高脚杯 / 熏黑的器皿, or the player's
    float DrawVesselName(int h, int v, ImFont* f, float px, float x, float cy, ImU32 col, float maxW, float align);
    float DrawTreePresetName(int h, int i, ImFont* f, float px, float x, float cy, ImU32 col, float maxW);
    int member_ = 0, viewRow_ = 0, viewHover_ = -1;
    uint8_t viewBad_ = 0, viewMade_ = 0;
    bool OffAt(int s) const { return (((viewBad_ >> s) & 1) && (legalRoom_ & 1)) || (((viewMade_ >> s) & 1) && (legalRoom_ & 2)); }   // switched off for the room
    float sumBottom_ = 1000;     // 遗物带来的效果 stops here (查看 draws it higher up)
    float sumLift_ = 0;          // ... and how much higher (the mouse is moved by it)
    float sumScroll_ = 0, sumShown_ = 0, sumMax_ = 0;   // it scrolls when taller than the room
    // 方案 (relic_plan.inc)
    std::wstring planFile_, planLink_;
    bool plansRead_ = false;
    std::vector<plan::Plan> plans_;      // every hero's, in the file's order
    int planSel_[relic::kHeroCount] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // index into plans_
    int planHover_ = -1, planScroll_ = 0;
    bool planNaming_ = false; std::string planName_;
    int planDelArm_ = -1; float planDelT_ = 0;
    // 保存当前: a dialog first, its name typed in place,
    // the relics and 天赋 that go in (the 自制 / 非常规 ones that cannot: dim); 保存 adds the plan
    bool planSaving_ = false; float planSaveT_ = 0; int planSaveMute_ = 0, planSaveSkip_ = 0;
    plan::Plan planDraft_;
    // its relics: the one picked (click / pad ← →) or under the mouse
    // shows its lines, whose ◆ set the importance (pad: ↑ ↓ a line, X)
    int planSaveSel_ = 0, planSaveHover_ = -1, planSaveRow_ = 0, planSaveLine_ = -1, planSavePip_ = -1;
    // what goes in: the 遗物 and the 天赋 each by a switch (on when there are any); the one under the mouse (0 / 1)
    bool planSaveRel_ = true, planSaveTree_ = true; int planSaveTog_ = -1;
    bool saveOver_ = false, overWarn_ = false; std::string overNote_, overKeys_;   // over the 天赋树 page (OpenSaveOver)
    const char* PlanSaveKeys(bool pad) const;
    int PlanOwnCount() const;
    bool PlanSaveCan() const { return (planSaveRel_ && planDraft_.Relics()) || (planSaveTree_ && planDraft_.tree); }
    float DrawSaveSwitch(float x, float cy, const char* label, bool on, bool can, bool hot, const char* padKey, float k);
    // the 方案 page: a click on a planned socket keeps its lines in the box; the ◆ under the mouse there
    int planPin_ = -1, planPipLine_ = -1, planPip_ = -1;
    // 套用方案's 换上: what each socket of the chosen 器皿
    // gets, worked out again when the 器皿 or Core's list moves; the tile under the mouse shows the planned lines
    plan::Fill planToFill_; int planToFillV_ = -2; uint32_t planToFillSeq_ = 0; int planToTile_ = -1;
    std::vector<std::string> planSiteCodes_;   // the account's own plans on the site (route game 'm'): local ones there are 已上传
    // 套用到: 套用 and 导入 open a panel that
    // picks which 器皿 takes the relics and where the 天赋 goes (当前 = the build in use, or one of the 天赋预设), each row
    // with 不套用 at its end
    bool planTo_ = false; float planToT_ = 0;
    int planToRow_ = 0;                  // the keys' row: 0 遗物, 1 天赋 (a plan without one: the other)
    int planToVessel_ = 0;               // 0..kVesselCount-1, kVesselCount = 不套用
    int planToTree_ = 0;                 // 0 当前, 1..kPresets 预设, kPresets + 1 = 不套用
    int planToHover_ = -1;               // row * 16 + card under the mouse
    relic::Relic planRel_[relic::kSlots];  // what the sockets show (a plan's relics as the page draws them)
    bool planOn_[relic::kSlots] = {};
    plan::Fill planFill_;                // how the player's relics meet it
    uint32_t planFillSeq_ = 0; int planFillOf_ = -2;
    plan_net::Post planUp_;              // 上传 under way (one at a time)
    int planUpOf_ = -1;
    // the account's plans on the site (网页) and its favourites (收藏), read when the page opens (plan_net route game):
    // after the player's own in plans_, never written to the plans file, only 套用 / 复制
    std::vector<uint8_t> planWeb_;       // parallel to plans_: 0 own, 1 网页, 2 收藏
    std::vector<std::string> planWebCode_;   // a site row's code as the site has it (复制 gives this one)
    plan_net::Post planGet_;
    float planGetAt_ = -1e9f;            // the wall clock (s), as the 天赋树 page asks while this page is closed
    bool planNoFetch_ = false;           // preview: the site is never asked
    bool PlanWeb(int i) const { return i >= 0 && i < int(planWeb_.size()) && planWeb_[i] != 0; }
    int PlanLocal() const;               // how many of plans_ are the player's own (they come first)
    int PlanAddLocal(const plan::Plan& p);   // a new own plan, after the others; returns its index
    void PlanFetch();                    // ask the site for the account's plans (on entering the page)
    void PlanTakeWeb(const std::string& lines);   // the site's answer: the 网页 / 收藏 rows again
    bool PlanModal() const { return PlanTab() && (planNaming_ || planSaving_ || planTo_ || planDelArm_ >= 0); }   // naming / 套用到 / 删除: the tabs stay
    void PlanEnter();
    void PlanLoad();
    void PlanSave();
    std::vector<int> PlanRows() const;   // this hero's plans (indices into plans_)
    plan::Plan* PlanCur();
    void PlanShow(int idx);              // the sockets / totals show this plan (-1: the selected one)
    void PlanRefill(bool force);
    plan::Fill PlanSolve(int vessel);   // the player's relics against the selected plan (that vessel's relics win ties)
    void PlanApply(int vessel, int tree);   // 套用到: vessel (kVesselCount: none), tree (0 当前, 1.. 预设, past them: none)
    void PlanToOpen();
    void InputPlanTo(const UiInput&, ImVec2 m);
    void DrawPlanTo(float a);
    void PlanNew();                      // 保存当前: its dialog
    void PlanSaveDo();                   // ... 保存 there
    void InputPlanSave(const UiInput&, ImVec2 m);
    void DrawPlanSave(float a);
    const plan::Fill& PlanToFill();      // 套用方案: the chosen 器皿's fill
    // a planned relic's lines (f: whether the player holds them, none in 保存方案); hotLine / hotPip: the ◆ under the mouse,
    // focusRow: the pad's row
    int DrawPlanLines(const plan::PRelic& pr, int s, const plan::Fill* f, float x, float rowY, float w, float rowH, float a, int hotLine = -1, int hotPip = -1, int focusRow = -1);
    int PlanLineRow(const plan::PRelic& pr, int s, int i) const;   // the row line i is drawn on (-1: none)
    bool PlanPipAt(const plan::PRelic& pr, int s, float x, float rowY, float w, float rowH, ImVec2 m, int* line, int* pip) const;
    void DrawPlanToTip(float a, int s, float tx, float ty);
    void PlanImport();
    void PlanCopy(int idx);
    void PlanUpload(int idx);
    void PlanPoll();                     // every frame: an upload's answer
    void PlanDelete(int idx);
    void InputPlan(const UiInput&, ImVec2 m);
    void DrawPlanPage(float a);
    void DrawPlanList(float a);
    void DrawPlanTree(float a);
    void DrawPlanSocket(float a, int s);
    void DrawPlanName(float a);
    const char* PlanKeys(bool pad) const;   // the footer's keys on the plan page
    // 结算: the last run's relics, over the page the first time it opens after the run
    std::vector<relic::Relic> settle_;
    bool settleOpen_ = false;
    float settleT_ = 0, settleK_ = 0;   // seconds since it opened / its fade
    float settleTop_ = 0, settleShown_ = 0;   // its scroll (px): where it goes / where it is
    void InputSettle(const UiInput&, ImVec2 m);
    const char* SettleKeys() const;
    void DrawSettle(float a, bool bg = true);
    std::vector<std::string> SetWrap(int e, int grade, float cw, size_t cap) const;
    std::vector<std::string> SetFunc(const relic::Relic& r) const;
    float SetLines(const relic::Relic& r, float cx, float fy, float vy, float ia, bool draw);
    float SettleBot();
    SettleRun run_;
    struct MateRate { float score = 0, axis[6]{}; int grade = 0, rank = 0; bool mvp = false; };
    std::vector<MateRate> rate_;
    std::vector<int> order_;          // the cards left to right (three: the best in the middle)
    int setPage_ = 1, setFocus_ = -1; // 0 战绩, 1 获得的遗物; 战绩's buttons (0 伤害统计, 1 继续)
    int setCard_ = -1, setLast_ = -1; //  获得的遗物 under the keys / a pad: the card (-1 确定), the last one before 确定
    bool setKeys_ = false;            // the keys / a pad lead there (the resting mouse hovers nothing until it moves)
    int settleMode_ = 1, savedSettle_ = 1;   // 设置 结算动画: off
    bool tipsOn_ = true, savedTips_ = true;  // 设置 加载提示: on
    float setTurn_ = 1;               // 战绩 → 获得的遗物
    std::vector<uint8_t> setSell_;    // 获得的遗物: marked 卖出
    bool relicWait_ = false, teamSeen_ = false, settleIn_ = false;   //  战绩 before Core settled / shown this run / Core settled
    float debugWait_ = -1;
    std::vector<uint32_t> sellLater_;   //  marked 卖出 in a run: sold at the hub
    std::string soldHint_;
    void FillSettle();
    void SellLater();
    struct Kudos { uint64_t from, to; float t; };
    std::vector<Kudos> kudos_;          //  赞 this run, the room's (t: since it came, for its flight)
    int kudosFocus_ = -1;               // the slot whose 赞 is under the keys, -1 the buttons
    bool kudosOff_ = false;             //  the meter refused one this run: no rings to give until the next run
    bool KudosLive() const { return onKudos_ && !kudosOff_; }
    int KudosGot(int i) const;
    bool KudosGave(int from, int to) const;
    int LocalMate() const;
    bool KudosOk(int i) const;          // a teammate this player can still give one to
    void KudosGive(int i);
    ImVec2 KudosAt(int slot) const;
    void DrawKudos(int i, int slot, float a, float since);
    void DrawKudosFx(float a);
    bool introOn_ = false, landCue_ = false, introLocal_ = false, teamDue_ = false, mvpOver_ = false;
    uint64_t mvpSteam_ = 0, introSteam_ = 0;
    float introT_ = 0, introClock_ = -1, introLen_ = 4.2f;
    void RateRun();
    float TeamEnter(int i) const;
    float TeamAllIn() const;
    void DrawTeamCard(int i, int slot, float a, float t);
    void DrawSettleTeam(float a);
    void InputSettleTeam(const UiInput&, ImVec2 m);
    void DrawSettlePages(float a);
    int SettleIdx(int j) const;
    void SettleMark(int j);
    void SettleFav(int j, ImVec2 at);
    int SettleGain() const;
    void SettleDone();
    void SettleMarksInit();
    bool SetCardAt(int j, float bot, float* cx, float* cy, bool whole) const;
    float SetChipY(int j, float cy);
    // what Pump saw (for TakeHint)
    uint32_t pSettleSeq_ = 0, pSettleN_ = 0, pOldNotice_ = 0, pOldSold_ = 0, hintSettle_ = 0;
    int pOldMurk_ = 0;
    //  新手引导: the steps over 装备 (the 旧遗物 sale first when this save had one); due = start once the page is in
    uiguide::Guide guide_;
    std::wstring guideIni_;
    bool guideDue_ = false, guideForce_ = false;
    ImVec2 guideMouse_{-1e4f, -1e4f};    // the mouse for the guide (the page's own is put away under it)
    void GuideStart(int from);
    bool GuideFrame(const UiInput& in);   // before the page's input: start it when due; true = it took this frame's input
    std::string hint_;
};
