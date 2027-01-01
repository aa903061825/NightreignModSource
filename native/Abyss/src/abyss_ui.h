// EldenNR Abyss layer screen, adapted from the authorized author's UI framework.
// Rendering remains an ImDrawList in the author's 1920x1080 virtual canvas.
#pragma once
#include <cstdint>
#include <array>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "imgui.h"
#include "abyss_model.h"
#include "abyss_curse.h"
#include "abyss_input.h"
#include "abyss_party.h"
#include "coop_guard_abi.h"
#include "abyss_lan.h"
class SpriteBank;
// Local semantic cues. The host maps these to verified native game sounds and
// calls playback on its own UI/audio thread at the game's effects volume.
enum class AbyssUiCue : uint8_t { Navigate, LayerChange, LayerLimit, PageSwitch,
    PanelOpen, PanelClose, Confirm, Cancel, SecondConfirm, Departure, Points, RankUp };
enum class MurkUiState : uint8_t { Pending, Unavailable, Applied };
enum AbyssMode { kModeWalk = 0, kModeCount = 1 };
// 命运轮盘 prizes (abyss_lottery_ui.inc): 装备 白..金, 能力 蓝..金, 道具.
enum class LotteryPrize : uint8_t { GearWhite, GearBlue, GearPurple, GearGold, SkillBlue, SkillPurple, SkillGold, Item, Count };
// The wheel's own sounds (abyss_lottery_sfx.h); Reveal0..3 follow the prize tier 白 蓝 紫 金.
enum class LotSfx : uint8_t { Open, Hover, Spin, Tick, Brake, Skip, Close, Deny, Reveal0, Reveal1, Reveal2, Reveal3, Count };
// What Core reports for the panel (abyss_lottery_api.h View, minus the ABI fields). free: a 轮盘券 spin is waiting (no runes);
// coupon: the panel came from a 轮盘券 and allows that one spin only.
// direct: 一掷千金 is worn: the prize comes as itself (a weapon at the feet; an ability or item at once), no orb.
struct LotteryPanelView { uint32_t price=0, runes=0, spins=0, answered=0, status=0, free=0, coupon=0, direct=0; };
// 任务 (abyss_quest_ui.inc): a few abilities hand the player a quest. Core counts and pays out;
// the UI only shows the state it is given and works out "just taken" / "stage reached" by itself.
enum class QuestLook : uint8_t { Item, Blue, Purple, Gold, Boost };
constexpr int kQuestMaxTiers = 32;   // 大器晚成 pays every level (14 stages); 升级补给 every level to 30 (29)
struct QuestTierView { int goal=0; const char* reward=""; QuestLook look=QuestLook::Item;
    const char* brief="";     // short form for the list's stage row ("" = reward)
    bool plain=false;         // no reward glyph: the words in the look's colour (命运武器: a quality, not an orb)
    bool dropped=false;       // paid to the ground instead of the inventory (item bar full)
    const char* note="";      // a second line on its notice (命运武器: a reroll waits at the next grace), "" none
};
struct QuestView {
    uint32_t id=0;            // one per quest kind; an id not seen before = just taken
    const char* name="";      // 锻造之路
    const char* measure="";   // tracker label: 击败敌人 / 弓箭命中 / 等级
    const char* rule="";      // the whole condition in one line (banner, list)
    const char* cost="";      // what taking it costs, "" none (banner, list)
    const char* tag="";       // standing effect beside the name (卢恩减少, 箭矢 +1), "" none
    bool tagCost=false;       // the tag is a cost rather than a gain
    bool level=false;         // goals are levels: "Lv 3", count shown as the level
    bool clock=false;         // goals are seconds of the run (定时补给): "6:00", count shown as m:ss
    bool staged=false;        // a clock quest with a last stage (命运武器, v11): all its stages show, like a counted one
    const char* state="";     // in place of the count while it does not run yet (未锻造), "" none
    const char* hint="";      // the tracker's words for that state (未锻造，前往赐福锻造), "" = state itself
    bool compact=false;       // the list shows no stage row (a relic line's layers / levels: the count says it all)
    bool bank=false;          // count = orbs banked, no goal; stages = nights (如履薄冰, v6)
    int fails=0, lost=0, paid=0;   // v6: times failed (it goes on); what the last failure took; what the last stage gave
    int count=0;              // kills / hits / level now
    int done=0;               // stages paid out
    int tiers=0;
    QuestTierView tier[kQuestMaxTiers]{};
};
// 命运武器 (quest 16): its words, shared by the DLL and the preview. The goals are set already.
// rerolls: stages paid whose affix is still to be picked; hub: the training ground, where the panel comes by itself
inline void FillFateQuest(QuestView& x, bool unforged, bool away, bool gone, unsigned rerolls = 0, bool hub = false) {
    static const char* const r[3]={"品质提升至蓝色","品质提升至紫色","品质提升至金色"};
    static const char* const b[3]={"蓝色","紫色","金色"};
    static const QuestLook look[3]={QuestLook::Blue,QuestLook::Purple,QuestLook::Gold};
    x.name="命运武器"; x.measure="战斗时间"; x.clock=x.staged=true; x.fails=x.lost=x.paid=0;
    x.rule=unforged?"前往赐福锻造":"使用锻造的武器战斗，每3分钟提升一档品质";
    x.state=unforged?"未锻造":""; x.hint=unforged?"未锻造，前往赐福锻造":""; x.tag=away?"未装备":gone?"未持有":rerolls&&!unforged?"可重随词条":"";
    x.compact=unforged;
    for(int t=0;t<x.tiers&&t<3;++t){const int k=3-x.tiers+t; if(k<0)break; x.tier[t].reward=r[k]; x.tier[t].brief=b[k]; x.tier[t].look=look[k]; x.tier[t].plain=true; x.tier[t].note=rerolls&&!hub?"前往赐福重随词条":"";}   // the last stage is gold
}
// avoid: a box another overlay keeps, in the 1920×1080 canvas (right <= left = none). Meant for the damage
// meter's live panel at its size for the whole party, so the tracker doesn't move when a fight starts.
// hold: another overlay's full panel is up (damage meter results): the lines and list step aside and wait.
// always: keep every quest's line on screen (ini); default = a line shows only for a while after it moves.
struct QuestBoard { const QuestView* quests=nullptr; int count=0; bool pad=false; const char* key="J";
    float avoidL=0, avoidT=0, avoidR=0, avoidB=0; bool hold=false; bool always=false; bool extended=false; };
struct QuestSpan { float r=0, top=0, bottom=0; };   // a column on screen: right edge, highest top, bottom it hangs from
// 记录: what this expedition gave and took (abyss_record_ui.inc). Rows oldest first, as they happened.
enum class RecordKind : uint8_t { Power, Gear, Item };   // 潜在能力 / 装备 / 道具
struct RecordRow {
    const char* name="";   // the game's name, UTF-8 (drawn by Windows: not in our font subset)
    RecordKind kind=RecordKind::Item;
    int8_t tier=-1;        // 0 白 1 蓝 2 紫 3 金, -1 none
    bool lost=false;       // taken away (卖出, 丢下, …)
    uint8_t day=0;         // 0 第一天 1 第二天 2 最终日
    int count=1;           // ×N (the same thing several times at once)
    int sec=0;             // s into the expedition
    uint32_t item=0;       // Core's packed id (category << 28 | id); 0 = unknown (the preview's rows)
    uint8_t from=0;        //  潜在能力 only, what gave it: 1 自己拿的 2 别的潜在能力 3 天赋 4 遗物 5 其他, 0 = an older Core
};
// serial: changes with each expedition (the list goes back to its top)
struct RecordBoard { const RecordRow* rows=nullptr; int count=0; const char* key="L"; uint32_t serial=0; };
struct UiInput {
    bool up=false, down=false, left=false, right=false;
    bool confirm=false, back=false, commit=false;
    bool leftHeld=false, rightHeld=false, shift=false, reset=false;
    bool coarseLeft=false, coarseRight=false;
    bool coarseLeftHeld=false, coarseRightHeld=false;  // LB / RB held: repeat by 5
    bool mouseHeld=false;                              // left button held: repeat on − / +
    bool confirmHeld=false;                            // credits: Space / Enter / pad A held
    bool catPrev=false, catNext=false;   // previous / next category tab (Z/C, PageUp/PageDown, LT/RT)
    bool second=false, veto=false;       // party: X / pad X = 采纳 (host) or 附议 (teammate); V / pad Back = 驳回 (host)
    bool invite=false;                   // teammate: F9 (ini) / L3+R3 opens the host's 永夜 screen from the invitation, and closes it again
    bool lanPanel=false;                 // LAN mode: F10 (ini [Lan] panel_key) opens / closes the 邀请队友 list
    bool questPanel=false;               // 任务 list: J (ini) opens / closes it
    bool runList=false;                  // 深渊: K (ini [Shenyuan] curse_key) opens / closes 本局诅咒
    bool recordPanel=false;              // 记录: L (ini [Record] key) opens / closes 遗物 查看 on its 记录 page
    bool relicPanel=false;               // 遗物: L (ini [Relic] key) opens / closes the relic page
    int wheel=0;
    ImVec2 mouse{-1,-1};
    bool mouseMoved=false, click=false, padActive=false;
    bool padUsed=false, keyUsed=false;   // a pad button / a key pressed this frame, on any screen (查看's key hint hides for the pad)
    bool padSony=false;  // PlayStation pad (DirectInput or Steam Input): ×/○/△ labels
    // 深渊 screen: P / pad View = 方案, right click = one tier down, typed text for a set's name,
    // bare Enter / Esc / Backspace while typing, F2 rename, X / pad X overwrite, Del / pad Y delete.
    bool aux=false, rclick=false, textBack=false, keyEnter=false, keyEsc=false, rename=false, overwrite=false, del=false;
    bool info=false;                     // 遗物: I / pad R3 = 说明; 天赋树: 属性
    bool forgeKey=false, forgePad=false; // 4 / pad L3 while the forge menu's 重随已有词条 switch is up (forge_ui.h)
    bool stickL=false;                   // pad L3 alone (遗物: 清理非常规)
    int keyDown=0;                      // 遗物 设置: a key pressed this frame (VK), while the page is up
    unsigned short padDown=0;           // 遗物 设置: pad buttons first pressed this frame, as wired (XINPUT_GAMEPAD_* bits)
    // Ctrl held, ↑ / ↓ pressed (not W / S). From the host's own key state: the game's GetAsyncKeyState reads 0 while a
    // screen of ours owns input, so the pages must not ask it
    bool ctrl=false, arrowUp=false, arrowDown=false;
    bool upHeld=false, downHeld=false;   //  ↑ / ↓ (W S, the d-pad, the stick) held: the long lists step on by themselves
    std::wstring text;
};
struct SortieState {
    bool visible=false, blockedByModal=false;
    bool effectsReady=true, effectsArmed=false, effectsFailed=false;
    bool nighterReady=false, deepNightConfirmed=false;
    int nativeSel=0, nativeCount=0, visibleRows=9, depart=0;
    int nativeSelectedId=-1; // direct native target ID; row 3000 alone owns this entry
    bool nativeEntry=false; // the game owns the entrance row and its focus
    bool nativeAbyssSelected=false; // confirmed unique native entrance ID, not a row index
    bool nativeDetailSuppressed=false; // native ItemList visibility hook accepted this dialog
    // Caller verified this generation's accepted native transition to an
    // interactive confirmation/party dialog or HeroSelect. Never infer it
    // from list visibility, a modal flag, or elapsed time.
    bool nativeBackendOwnsControls=false;
    uint64_t nativeBackendGeneration=0;
    void* nativeDialog=nullptr;
    // Plain 深夜 depth 1..5 shown beside native row ID 100; 0 hides it (provider not ours).
    int deepDepth=0;
    bool deepDepthFollow=false; // a party member sees the room owner's depth, read-only
};
// Teammate at the hub while the room owner has its 永夜 screen up: an invitation card, then a corner badge.
struct PartyInvite {
    bool hostOpen=false;   // the owner's 永夜 screen is up (party room draft), or it already confirmed 永夜
    bool chosen=false;     // the owner already confirmed 永夜: the badge says so; the room only looks and points
    bool curse=false;      // the owner's screen / choice is 深渊's: the card and badge say 深渊
    bool allowed=false;    // our own screens are closed and no run is on: the card / badge may show
    const abyss_party::Member* host=nullptr;
    bool pad=false;        // key hint for the device used last
    const char* key="F9";
};
// 深渊's 本局诅咒: the running expedition's curses for their own key, and the team pause the view asks for
struct RunCurseView {
    abyss_curse::Spec curse{};   // off outside a 深渊 expedition
    bool coop=false;             // others in the session: opening the view asks whether to pause everyone
    int pause=-1;                // the team pause: -1 none to be had, 0 running, 1 paused by this player, 2 by someone else
    const char* key="K";         // its key, as the hints name it
};
// 修改器投票 abyss_cheat_vote.inc): a teammate's game found a modifier; the others vote 请离.
struct CheatVote {
    std::uint32_t reasons=0;     // coop_guard_abi::Reason bits of this card
    int stage=0;           // 0 none, 1 voting, 2 请离 passed, 3 closed without enough votes, 4 notice (self: found outside co-op), 5 a teammate not running the check (host)
    bool self=false;       // this machine is the one found: it sees the count, never votes
    const abyss_party::Member* target=nullptr;   // who was found (self: this player)
    int votes=0,need=1;    // 请离 votes so far / needed (half the others, rounded down, at least 1)
    bool voted=false;      // this player already voted
    float left=60,total=60;   // seconds left of the vote
    bool pad=false;
    const char* key="F9";
    const char* detail=nullptr;   // notice: the program found (UTF-8 file name), may be empty
    unsigned serial=0;            // a new notice with the same stage shows the card again
};
struct HudState {
    bool show=false,client=false,rankPage=false;
    bool gameplay=true,debug=false;
    std::string debugText;
    abyss::Layers layers{};
    abyss_curse::Spec curse{};   // a 深渊 run: the HUD shows 深渊 N
    RunCurseView run;            // 本局诅咒 (run.curse off outside a 深渊 expedition)
    PartyInvite invite;
    CheatVote vote;
    const abyss_lan::View* lan=nullptr;   // LAN mode: the 邀请队友 list and the invitation card
    const QuestBoard* quests=nullptr;      // 任务 tracker, banners and list; null = none taken
    const RecordBoard* record=nullptr;     // 记录 (遗物 查看's 记录 page); null = nothing kept
};
struct RankResult {
    int mode=kModeWalk;
    abyss::Layers layers{};
    abyss_curse::Spec curse{};
    bool victory=false;
    int stage=0;
    uint64_t before=0, after=0, earned=0;
    int score=0;
    bool settled=true, abandoned=false;
    bool walkerBefore=false, walkerAfter=false;
};
class AbyssUI {
public:
    static constexpr int kOptionCount=int(abyss::kOptionCount);
    void Init(const SpriteBank*,ImFont*,ImFont*,const std::wstring&);
    void SetStoragePath(const std::wstring& path){ini_=path;Load();}
    void Open(int mode=-1);
    void Close();
    void SetCommitError(const char* reason){commitFailure_=reason?reason:"";}
    void DepartureFailed(const char* reason){handoff_=partyWait_=false;handoffGeneration_=0;leaveT_=0;Open();SetCommitError(reason);departing_=departHoldForHandoff_=partyHold_=false;departT_=0;committed_=false;}

    // The player backed out of the native list: same reset, without bringing the settings back.
    void DepartureLeft(){handoff_=partyWait_=false;handoffGeneration_=0;leaveT_=0;departing_=departHoldForHandoff_=partyHold_=false;departT_=0;committed_=false;}

    bool Visible()const{return visible_;}
    bool HandoffActive()const{return handoff_;}
    bool LeaveActive()const{return leaveT_>0;}   // party waiting screen fading out; draws only, owns no input
    // A banner over the expedition list (and the native wait after it); draws only, owns no input.
    void ShowSortieHint(const char* text){sortieHint_=text?text:"";sortieHintT_=sortieHint_.empty()?0.f:kSortieHintLife;}
    bool SortieHintActive()const{return sortieHintT_>0;}
    void FrameSortieHint(float dt,ImDrawList*,ImVec2);
    bool PartyWaiting()const{return partyWait_||leaveT_>0;}
    // 深渊's board steps back over the first half second of the party wait (and stays back while it fades out)
    float PartyWaitDim()const{const float v=std::clamp(partyWaitT_/.5f,0.f,1.f);return v*v*(3.f-2.f*v);}
    // Both native-controls observation and confirmed own-scene entry can end
    // this lease. An unrelated/stale generation must never release another UI.
    bool ReleaseNativeHandoff(uint64_t generation){
        if(!handoff_||!generation||generation!=handoffGeneration_)return false;
        return DropHandoff();
    }
    // The waiting screen is presentation only: when the game has visibly moved on without
    // any receipt for this generation, it steps aside whatever the lease says.
    bool DropHandoff(){
        if(!handoff_)return false;
        handoff_=false;handoffGeneration_=0;
        if(partyWait_){partyWait_=false;leaveT_=1;}  // party: fade out instead of vanishing
        visible_=closing_=dialog_=false;openT_=dialogT_=0;
        committed_=false;sortieRow_=-1;sortieT_=0;sortieDrawn_=false;
        return true;
    }

    void SetHandoffGeneration(uint64_t generation){pendingHandoffGeneration_=generation;}
    void Frame(const UiInput&,float,ImDrawList*,ImVec2);
    void FrameSortie(const SortieState&,const UiInput&,float,ImDrawList*,ImVec2);
    bool SortieFocused()const{return sortieRow_>=0;}
    bool SortieDrawn()const{return sortieDrawn_;}
    bool FrameHud(const HudState&,float,ImDrawList*,ImVec2);
    bool HudActive()const{return hudT_>0;}
    // Teammate invitation; a null draw list only follows the room (a host screen opening while
    // nothing is drawn still counts). The key or a click on it asks for TakeInviteOpen.
    void FrameInvite(const PartyInvite&,const UiInput&,float,ImDrawList*,ImVec2);
    bool InviteActive()const{return inviteVis_>0;}
    bool InviteShown()const{return inviteVis_>.2f;}            // the key works (and the pad is read for it)
    int InviteStage()const{return inviteVis_<=0?0:inviteCard_?1:2;} // 0 none, 1 card, 2 corner badge
    bool TakeInviteOpen(){const bool r=inviteOpen_;inviteOpen_=false;return r;}
    // 修改器投票: the card takes F9 / L3+R3 / a click before the invitation (cleared from `in` when used).
    // Keep the reason through the same fade as voteTarget_ (FrameVote may get an empty card).
    void PresentVote(const CheatVote& v,UiInput& in,float dt,ImDrawList* dl,ImVec2 screen){
        if(v.stage)voteReasons_=v.reasons;
        FrameVote(v,in,dt,dl,screen);
        if(!VoteActive())voteReasons_=0;
    }
    void FrameVote(const CheatVote&,UiInput& in,float,ImDrawList*,ImVec2);
    bool VoteActive()const{return voteVis_>0;}
    bool TakeVoteCast(){const bool r=voteCast_;voteCast_=false;return r;}
    // LAN invitations (abyss_lan_ui.inc). The list opens on UiInput::lanPanel and owns the keys while
    // up; the card takes F9 / L3+R3 / a click before the 永夜 invitation (cleared from `in` when used).
    void FrameLan(const abyss_lan::View&,UiInput& in,float,ImDrawList*,ImVec2);
    void OpenLanPanel();
    void CloseLanPanel();
    bool LanPanelOpen()const{return lanOpen_;}
    bool LanActive()const{return lanPanelT_>0||lanCardVis_>0;}
    bool LanCardShown()const{return lanCardVis_>.2f;}
    bool TakeLanInvite(uint64_t& id){id=lanInvite_;lanInvite_=0;return id!=0;}
    bool TakeLanAccept(){const bool r=lanAccept_;lanAccept_=false;return r;}
    // 命运轮盘: the ticket opens the panel; 转动 asks Core for a paid spin (onLotterySpin returns the
    // request id, 0 = not sent). Core decides the prize, StartLottery spins the wheel onto it; the player
    // may 停下 or 跳过. onLotteryReveal fires once when it stops: Core hands out the orb then.
    void OpenLottery();
    void SetLotteryView(const LotteryPanelView&);
    void StartLottery(LotteryPrize prize,uint32_t seed);
    bool FrameLottery(UiInput&,float,ImDrawList*,ImVec2);
    bool LotteryActive()const{return lotPanel_||lotPanelT_>0;}
    bool LotteryOwnsInput()const{return lotPanel_;}
    // 任务: a small line on the right (clear of QuestBoard::avoid) for a while after a quest moves or pays out,
    // and the full list on UiInput::questPanel. Draws nothing and costs nothing while no quest is held.
    bool FrameQuests(const QuestBoard&,const UiInput&,float,ImDrawList*,ImVec2);
    bool QuestsActive()const{return questVis_>0||questPanelT_>0;}
    // something is about to show (a quest moved, the list key, ini 常显): the overlay builds a frame for it
    // (an unfinished quest keeps its small resting row, so a held quest keeps the overlay frame)
    bool QuestsWanted()const{if(questPanel_||questToastN_)return true;for(const auto& f:questFx_)if(f.live&&!f.finished)return true;return false;}
    bool QuestPanelOpen()const{return questPanel_;}
    void DebugQuestsClearBanners(){for(auto& f:questFx_){f.awake=0;f.vis=0;f.mini=1;f.quiet=99;f.glow=0;}questToastN_=0;questToastT_=0;}
    // 记录: the list is 遗物 查看's 记录 page (RelicUI); here only its names, on that screen's canvas (遗物 查看's 记录 page): its draw list, offset and scale
    float RecordNameOn(ImDrawList* dl,ImVec2 off,float s,const char* n,float x,float cy,float px,ImU32 col,float maxW);
    // the names it wants drawn; the host rasterises them (record_names.h) and hands back where each strip is (w, h:
    // the strip's pixels, 2 px clear each side; em: the size it was drawn at). Clear: the host's atlas started over.
    struct NameStrip { ImTextureID tex{}; float u0=0,v0=0,u1=1,v1=1,w=0,h=0,em=0; };
    std::vector<std::string> TakeRecordNameWants(){std::vector<std::string> v;v.swap(recWant_);return v;}
    void SetRecordNameStrip(const std::string& n,const NameStrip& s){recNames_[n]=s;}
    void ClearRecordNames(){recNames_.clear();recWant_.clear();}
    std::function<uint32_t()> onLotterySpin;
    std::function<void(LotteryPrize)> onLotteryReveal;
    std::function<void(LotSfx,float gain,float pitch)> onLotterySfx;
    // 快速转动 (the checkbox under the odds): a ~1 s token spin. The host keeps the choice between sessions.
    std::function<void(bool)> onLotteryQuick;
    void SetLotteryQuick(bool on){lotQuick_=on;}
    bool FrameDepart(const SortieState&,float,ImDrawList*,ImVec2);
    bool DepartActive()const{return departing_||departT_>0;}
    void DebugDepart(float life){departing_=true;departT_=1;departLife_=life;departHold_=0;departFrozen_=true;}
    void DebugDepartLoop(float hold){debugLoopHold_=hold;debugLoopGap_=0;StartNativeDeparture();}
    void StartNativeDeparture();
    bool StartNativeDeparture(uint64_t eventId);
    // Party: everyone is ready; hold the veil until EndPartyHold (HeroSelect), 10 s in total at most.
    bool StartPartyDeparture(uint64_t eventId){if(!StartNativeDeparture(eventId))return false;partyHold_=true;return true;}
    void EndPartyHold(){partyHold_=false;}
    void SetFullDeparturePreview(bool enabled){fullDeparturePreview_=enabled;}
    bool deferCommitVeil=false; // Multiplayer presentation waits for native initialization.
    // 深渊: its own screen (ShenyuanUI) confirmed. The same hand-off as this screen's 确定: the veil,
    // or with a party the waiting screen over 深渊's board (curseStill draws it) until the ready check.
    void AdoptCommit(const abyss_curse::Spec& spec);
    abyss_curse::Spec curse{};                 // the confirmed run's curse; off = 永夜
    std::function<void(ImDrawList*,ImVec2,float,float)> curseStill;   // draws 深渊's board, input-free, at this opacity; the board dimmed by the last (0..1)
    std::function<void(ImDrawList*,ImVec2,const shenyuan::Tiers&,float,float)> curseReveal;   // 勇敢举动: the drawn curses turn over (tiers, seconds in, opacity)
    std::function<float(const shenyuan::Tiers&)> curseRevealSeconds;   // how long that takes; the veil holds at least that long
    const std::string& CommitError()const{return commitFailure_;}
    // 深渊's departure failed: the hand-off ends here and 深渊's own page reopens with the reason.
    void CurseDepartureFailed(){handoff_=partyWait_=false;handoffGeneration_=0;leaveT_=0;departing_=departHoldForHandoff_=partyHold_=false;departT_=0;committed_=false;curse={};}
    const char* ModeWord()const{return curse.on?"深渊":"永夜";}
    bool commitVeil=true;       // Party departures play the veil with everyone at arrival instead.
    void ShowResult(const RankResult& r);
    bool ShowResultOnce(uint64_t eventId,const RankResult& r);
    void SetMurkState(MurkUiState state){murkState_=state;murkConnected=state==MurkUiState::Applied;}
    MurkUiState GetMurkState()const{return murkState_;}
    bool FrameRankPage(bool,float,ImDrawList*,ImVec2);
    bool RankPageActive()const{return pageT_>0;}
    void DebugRankPage(const RankResult& r,float life){page_=r;havePage_=true;pageT_=1;pageLife_=life;}
    void DebugPageReplay(const RankResult& r){page_=r;havePage_=true;pageLife_=0;}  // preview loop: fades in with the show flag
    bool FrameResult(float,ImDrawList*,ImVec2);
    bool ResultActive()const{return resultOn_;}
    void HoldResult(){resultHold_=true;}   //  远征结算: this frame 战绩 is up (the banner stays)
    void EndResult(){resultEnd_=true;}     // this frame 获得的遗物 is up (the banner goes)
    void DebugResult(const RankResult& r,float life){ShowResult(r);resultT_=1;resultLife_=life;}
    void DebugSortieFocus(int row){sortieRow_=row;sortieShown_=row>=0?row:0;sortieT_=row>=0?1.f:0.f;rowT_[0]=row>=0?1.f:0.f;sortieAppear_=1;}
    void DebugSetFocus(int f);  // option table index, or kOptionCount for the 出击 button
    void DebugPresetTab(int slot=0);  // preview: slot 0..3, or 4 for 出击
    int FocusIndex()const{return focus_<=kOptionCount?focus_:-1;}  // the same index; the party room shares the host's
    void DebugOpenDialog(){dialog_=true;dialogT_=1;dialogFocus_=0;}
    void DebugDialogFocus(int value){dialogFocus_=value?1:0;}
    void DebugDialogPressed(){dialogPressed_=true;dialogFocus_=0;}
    void DebugClearPresentation(){visible_=closing_=dialog_=resultOn_=departing_=partyHold_=partyWait_=handoff_=false;debugLoopHold_=leaveT_=0;
        openT_=dialogT_=resultT_=pageT_=departT_=departLife_=departHold_=0;
        havePage_=false;dialogPressed_=false;sortieRow_=-1;sortieT_=0;departFrozen_=false;}
    void DebugSkipIntro(){openT_=1;time_=5;}
    int mode=kModeWalk;
    abyss::Layers layers{};
    float cursorCap=120;   // cap width (sprite px) of the focus frame; preview: --cursor-cap N
    bool unlocked=true, client=false, murkConnected=false;
    bool partyChosen=false; // guest: the host already chose 永夜; the button only leaves for the native ready check
    bool memberReady=false; // guest after the host chose: the 永夜 list is behind this screen and this player is not ready yet
    std::function<void()> onMemberReady;                 // guest: 准备 on the list behind (the game's own ready)
    uint64_t points[kModeCount]{};
    bool walker[kModeCount]{};
    abyss::PanelStats baseline{};
    std::function<bool(const abyss::Layers&)> onCommit;
    std::function<void(AbyssUiCue)> onCue;
    std::function<void(int)> onDeepDepth; // player picked a new 深夜 depth (1..5)
    // 永夜 party room, refreshed by the caller every frame; null or !On() = the solo screen.
    const abyss_party::View* party=nullptr;
    std::function<void(int option,int target,uint64_t seconded)> onSuggest; // teammate: option -1 withdraws
    std::function<void()> onPoke;                                            // teammate: 催房主
    std::function<void(uint64_t member,uint32_t serial,bool accept)> onVerdict; // host: 采纳 / 驳回
    friend struct AbyssUiFixtureAccess;
private:
    bool PartyOn()const{return party&&party->On();}
    void PartyTick(float dt);
    void PartyInput(UiInput& in,const UiInput& raw,int hover,bool onButton);
    void DrawPartyStrip(float a);
    void DrawRowParty(int option,float rx,float bx,float bw,float cy,float la);
    void DrawPartyOverlay(float a);
    void Stamp(float x,float cy,bool yes,float t,float la);
    void DrawHostMarker(float a);
    void DrawTabParty(int tab,float x,float cy,float nameW,float a);
    float PartyButtonShake()const;
    void DrawPartyPokes(float a);
    bool PartyDescription(float a);
    bool PartyFooter(float a);
    struct PartyFx {
        uint64_t id=0;uint32_t serial=0,pokes=0;int option=-1,target=0;
        abyss_party::Verdict verdict{};
        float age=99,verdictT=99,pokeT=99,seenT=0,hostSawAt=-1;
        int pokeBurst=0,verdictOption=-1,verdictTarget=0;unsigned pokeQuip=0;
        bool again=false;                       // this suggestion repeats a row the host just turned down
        int base=0;                             // the host's value when it was made: its line keeps that direction
        float withdrawT=99;int withdrawOption=-1,withdrawTarget=0;unsigned withdrawQuip=0;
    };
    struct PartyBubble { float x,y; bool below; int member; std::string text; ImU32 col; float t,life; };
    PartyFx* Fx(uint64_t id);
    ImU32 MemberColor(uint64_t id)const;
    void Avatar(const abyss_party::Member&,float cx,float cy,float r,float a,float ring=1);
    void AvatarIn(const abyss_party::Member&,float cx,float cy,float r,float a,float ring,ImU32 color);
    float NameWidth(const abyss_party::Member&,float px)const;
    float DrawName(const abyss_party::Member&,float x,float cy,float px,ImU32 col,float maxW);
    std::array<PartyFx,abyss_party::kMaxMembers> partyFx_{};
    std::vector<PartyBubble> bubbles_;
    float pokeCooldown_=0,partyClock_=0,hostMarkY_=-1;
    void DrawInvite(const PartyInvite&,float a);
    float KeyCap(const char* label,float x,float cy,float a);
    abyss_party::Member inviteHost_{};   // kept for the fade-out after the room goes away
    float inviteVis_=0,inviteMorph_=1,inviteAge_=99,inviteClock_=0,inviteNudge_=99,inviteFlash_=0;
    uint64_t inviteCardAt_=0;            // GetTickCount64 of the last card (wall clock: nothing is drawn in between)
    bool inviteHostWas_=false,inviteCard_=false,inviteOpen_=false;
    void DrawVote(float a);
    std::uint32_t voteReasons_=0;
    abyss_party::Member voteTarget_{};
    float voteVis_=0,voteAge_=99,voteResultT_=99,voteClock_=0,voteFlash_=0,voteLeft_=0,voteTotal_=60,voteY_=80;
    int voteStage_=0,voteShownStage_=0,voteVotes_=0,voteNeed_=1;
    bool voteSelf_=false,voteVoted_=false,votePad_=false,voteCast_=false;
    const char* voteKey_="F9";
    std::string voteDetail_;unsigned voteSerial_=0;
    void DrawLanCard(const abyss_lan::Card&,float a);
    void DrawLanPanel(const abyss_lan::Panel&,float a);
    float LanCardShift()const;
    abyss_party::Member lanFrom_{};       // kept for the fade-out
    abyss_lan::CardStage lanStageWas_{};uint32_t lanSerialWas_=0;
    float lanClock_=0,lanCardVis_=0,lanCardMorph_=1,lanCardAge_=99,lanFlash_=0,lanPanelT_=0;
    bool lanCard_=false,lanOpen_=false,lanAccept_=false,lanFocusInit_=false,lanPad_=false;
    const char* lanKey_="F9";
    int lanFocus_=0;uint64_t lanInvite_=0;
    std::vector<float> lanRowT_;          // a row's flash after its invitation went out
    void Load(); void Save(); void Adjust(int,int);
    void LoadPresets(); void UsePreset(int slot,bool save);
    void DrawPresets(float); void DrawPresetDetail(float);
    struct Preset { abyss::Layers layers{}; std::string saved; bool Present()const{return !saved.empty();} };
    static constexpr int kPresetCount=4,kPresetTab=2;
    std::array<Preset,kPresetCount> presets_{};
    std::array<float,kPresetCount> presetFlash_{};
    std::array<std::string,kPresetCount> presetNotice_{};
    void Emit(AbyssUiCue cue);
    void BuildTabs(); void SetTab(int); void DrawTabs(float); void UpdateAnim(float);
    void Cursor(float x,float y,float w,float h,ImU32 col);   // MENU_In_Cursor_19 focus frame (wide caps)
    void BeginCanvas(ImDrawList*,ImVec2);
    void DrawBackground(float);void DrawHeader(float);void DrawList(float);void DrawDetail(float);
    void DrawButton(float);void DrawFooter(float);void DrawDialog();void DrawLocked(float);void DrawPartyWait(float);
    void DrawSortiePreview(const SortieState&,float);
    void DrawDeepDepth(const SortieState&,const UiInput&,float);
    void DrawDepartLoading(const SortieState&);
    void DrawAbyssLoading(const SortieState&);   // 深渊's own loading screen (SY_VEIL_*), same timing
    static constexpr float kVeilIn=1.8f,kVeilOut=.6f; // loading intro, exit (s)
    static constexpr float kLeaveFade=.8f;            // party waiting screen fade-out (s)
    void DepthGauge(float,float,float,uint64_t,bool,float);
    float RewardLines(float,float,float,float,float,const abyss::Layers&);
    const SpriteBank* sp_=nullptr;ImFont* body_=nullptr;ImFont* bold_=nullptr;
    std::wstring ini_;
    bool visible_=false,closing_=false,handoff_=false;
    bool partyWait_=false;float partyWaitT_=0,leaveT_=0; // party host: confirmed, teammates still receiving
    uint64_t pendingHandoffGeneration_=0,handoffGeneration_=0;
    float openT_=0,time_=0;
    int focus_=0;float focusY_=-1;
    // category tabs: display order is grouped by category; option indices stay table indices
    int tab_=0,tabFocus_[3]{};std::array<std::vector<int>,3> tabItems_;bool tabsReady_=false;
    float scroll_=0,scrollTarget_=0,dt_=.016f;
    // tab plate slide / list fade, and the animated (chasing) layer values
    float tabX_=110,tabFrom_=110,tabT_=1,tabFade_=1;int tabDir_=1;
    float shown_[kOptionCount]{},flashT_[kOptionCount]{};
    int lastSide_[kOptionCount]{},lastFull_[kOptionCount]{},flashCell_[kOptionCount]{},flashSide_[kOptionCount]{};
    float fx_[kOptionCount]{};
    bool dialog_=false,dialogPressed_=false;float dialogT_=0;int dialogFocus_=0;
    float commitFailT_=0;
    std::string commitFailure_;
    bool padHints_=false,padSony_=false;ImVec2 mouseV_{-1,-1};
    abyss::LayerRepeat layerRepeat_;
    int sortieRow_=-1,sortieShown_=0;bool sortieDrawn_=false;
    float sortieT_=0,rowT_[kModeCount]{},sortieAppear_=0,toastT_=0;
    int toastMode_=kModeWalk;bool committed_=false;int prevNativeSel_=-1;
    float depthFlash_=0;
    float hudT_=0;
    bool departOnCommit_=false,departing_=false,departHoldForHandoff_=false,partyHold_=false;
    float debugLoopHold_=0,debugLoopGap_=0;
    float departT_=0,departLife_=0,departHold_=0,failT_=0;
    static constexpr float kSortieHintLife=8.f;
    std::string sortieHint_;float sortieHintT_=0;
    bool fullDeparturePreview_=false;
    bool departFrozen_=false;
    uint64_t lastDepartureEvent_=0,lastResultEvent_=0;
    MurkUiState murkState_=MurkUiState::Pending;
    float cueClock_=0, lastLayerCue_=-1, lastLimitCue_=-1;
    bool lotOn_=false,lotRevealed_=false;LotteryPrize lotPrize_{};uint32_t lotSeed_=0;int lotSeg_=0,lotLastTick_=0;
    float lotLife_=0,lotAngle_=0,lotFrom_=0,lotTo_=0,lotOvershoot_=0,lotKick_=0,lotTickClock_=0;
    enum class LotPhase : uint8_t { Closed, Idle, Waiting, Spinning, Revealed };
    LotPhase lotPhase_=LotPhase::Closed;LotteryPanelView lotView_{};
    bool lotPanel_=false,lotSkipInput_=false,lotBraking_=false,lotSkipped_=false,lotNoteBad_=false;
    int lotHover_=-1;bool lotHubHover_=false;float lotItemX_[2]{},lotItemW_[2]{};uint32_t lotAsk_=0;std::string lotNote_;
    float lotPanelT_=0,lotClock_=0,lotNoteT_=0,lotAskAt_=0,lotStopAt_=0,lotRevealAt_=0;
    void LotSound(LotSfx s,float gain=1,float pitch=1){if(onLotterySfx)onLotterySfx(s,gain,pitch);}
    struct QuestFx {
        uint32_t id=0; int done=0, count=0;
        float shown=0, rollFrom=0, rollT=1;   // the count rolls to its new value
        float fill=0, glow=0;                 // bar toward the next stage; light on the stage just paid
        float awake=0, vis=0, quiet=0;        // s left on screen after the last move; eased visibility; s since it moved
        float mini=0;                         // eased visibility of the small resting row
        bool finished=false, live=false;      // finished: every stage paid; never shown again (the list keeps it)
        int fails=0;                          // failures seen: a new one gets its notice
    };
    std::array<QuestFx,32> questFx_{};
    // A stage paid: a short notice at the top centre, one after another.
    struct QuestToast { uint32_t id=0; int tier=0, tiers=0; bool last=false, dropped=false, failed=false;
        char name[160]{}, reward[192]{}; QuestLook look=QuestLook::Item;
        char note[64]{};             // a second line under the reward
        char text[32]{};             // the reward line made here (潜在能力 ×5 / 潜在能力 -3), over `reward`
        QuestLook looks[4]{};        // the stage marks (up to four stages)
        int goal=0; bool level=false, clock=false, plain=false; };   // more than four stages: "Lv n" (or n / m) instead of marks; clock: "10:00"
    std::array<QuestToast,6> questToast_{};
    int questToastN_=0; float questToastT_=0;   // queued; s into the front one
    void QuestToastPush(const QuestView&,int tier,bool failed=false);
    void DrawQuestToast(float a);
    float questClock_=0,questVis_=0,questPanelT_=0;
    bool questPanel_=false;
    QuestSpan questAt_{},questPanelAt_{};   // where the lines / list sit now (ease toward the target)
    float questHold_=0;                     // another overlay's panel is up
    bool questAlways_=false;                // QuestBoard::always as last seen
    void DrawQuestLines(const QuestBoard&,float a);
    void DrawQuestPanel(const QuestBoard&,float a);
    struct RecNameHash{using is_transparent=void;size_t operator()(std::string_view s)const noexcept{return std::hash<std::string_view>{}(s);}};
    std::unordered_map<std::string,NameStrip,RecNameHash,std::equal_to<>> recNames_;std::vector<std::string> recWant_;   // found by view: no copy a row
    float RecordName(const char* n,float x,float cy,float px,ImU32 col,float maxW);
    float lotBrakeAt_=0,lotBrakeFrom_=0,lotBrakeDist_=0,lotBrakeTime_=1;float lotPress_[2]{};
    bool lotQuick_=false,lotQuickHover_=false;float lotWind_=.3f,lotSpinT_=4.8f,lotPull_=.14f,lotQuickPress_=0;
    void BrakeLottery();void SkipLottery();void LotteryNote(const char*,bool);
    void DrawLottery(float);void DrawLotteryOdds(float);void DrawLotteryQuick(float);void DrawLotteryControls(float);
    RankResult result_,page_;bool havePage_=false;
    float pageT_=0,pageLife_=0;bool resultOn_=false;float resultT_=0,resultLife_=0;bool resultHold_=false,resultEnd_=false;
    ImDrawList* dl_=nullptr;ImVec2 screen_{1920,1080},off_{0,0};float s_=1;
};
