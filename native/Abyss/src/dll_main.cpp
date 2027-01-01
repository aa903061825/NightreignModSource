#include "online_config.h"
// EldenNR-Abyss.dll — me3 native. Draws the 漫步深渊 screen over Nightreign's D3D12 swapchain.
//   native sortie entry only; F8 test diagnostics, Ctrl+F8 test day2 transition.
// The UI retains Raw Input/window events before muting the game, with polling as a fallback.
// While the screen is up, game input is muted (Steam Input, DirectInput8, WM_INPUT,
// GetKeyboardState; XInput only when the game reads the pad there) and the game's cursor
// recentring is suppressed so the mouse can be used.
// HDR10 / scRGB swapchains get the UI through an SDR offscreen target + PQ composite.
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#include <iterator>
#include <d3d12.h>
#include "ecl_probe.h"
#include <dxgi1_6.h>
#include <xinput.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <atomic>
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <share.h>
#include <random>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <thread>
#include <array>
#include <cstring>
#include <utility>
#include "MinHook.h"
#include "pack_quests.h"
#include "game_probe.h"
#include "abyss_native_menu.h"
#include "abyss_native_entry.h"
#include "abyss_native_departure.h"
#include "abyss_coop.h"
#include "abyss_native_detail.h"
#include "abyss_native_rank.h"
#include "abyss_native_status.h"
#include "abyss_native_sound.h"
#include "abyss_native_murk.h"
#include "abyss_red_spawn_probe.h"
#include "abyss_world_generation.h"
#include "abyss_native_loading.h"
#include "abyss_solo_matching.h"
#include "abyss_native_lord.h"
#include "abyss_lord_follow.h"
#include "abyss_lord_guard.h"
#include "abyss_lord_repeat.h"
#include "abyss_belurat.h"        // 贝瑞特 (the author's BeluratRoute / GraceRespawn, rewritten)
#include "abyss_terrain_draw.h"   // 出征设置 特异地形 in the native map chooser
#include "deep_night.h"
#include "yongye_affix_weapons.h"   // 武器附加 魔力／火／雷／圣 = the starting weapon's 质变 row
#include <intrin.h>
#include "abyss_starter_stack.h"   // 出击武器附加 stacking (replaces NightreignStarterRelicStack.dll)
#include "abyss_window_input.h"
#include "steam_input_mute.h"
static abyss_menu::Snapshot gMenuSnapshot{};
static bool gMenuAbiChecked=false,gMenuAbiReady=false;
#include "param_patch.h"
#include "abyss_tuning.h"
#include "abyss_session.h"
#include "abyss_departure.h"
#include "nr_readonly.h"
#include "abyss_lottery_api.h"
#include "abyss_quest_api.h"
#include "abyss_record_api.h"
#include "ability_reroll_abi.h"
#include "fate_reroll_abi.h"
#include "forge_switch_abi.h"
#include "record_names.h"
#include "abyss_reward_api.h"
#include "abyss_lottery_sfx.h"
#include "abyss_npc_talk.h"
#include "training_api.h"
#include "coop_guard_abi.h"   //  修改器投票: RevenantFix finds and counts, this draws
#include "abyss_training_more.h"
#include "abyss_map_pattern.h"
#include <filesystem>
#include <cerrno>
#include <cwchar>
#include "event_flags.h"
#include "abyss_rank.h"
#include "hdr_composite.h"
#include "overlay_core.h"
#include "pad_names.h"   //  遗物 设置's pad column in the ini
#include "gpu_submission.h"

#pragma comment(lib, "dinput8.lib")
#pragma comment(lib, "dxguid.lib")

// ------------------------------------------------------------------ globals
static HMODULE gSelf;
static std::wstring gDir, gIni;
static FILE* gLog;
#include "present_gap.h"
static present_gap::Trace gPresentGap;
static thread_local bool tGamePresent=false;

static void Log(const char* fmt, ...) {
    if (!gLog) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(gLog, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(gLog, fmt, ap);
    va_end(ap);
    fputc('\n', gLog);
    fflush(gLog);
}

//  guest 4 Hz hitch: the present frame by stage, RunPoll by
// step and the room pump, timed. Nothing is written until one of them takes kSlowMs; then one ABYSS_SLOW line per
// 10 s with the slowest of each. RunPoll state is shared by the present thread and the headless fallback, which
// both hold gRenderMx; frame state is the present thread's; the pump counts are atomics in abyss_coop.
namespace abyss_slow {
inline constexpr double kSlowMs=20.0;
inline constexpr ULONGLONG kWindowMs=10000;
inline double NowMs(){
    static const double perMs=[]{LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return double(f.QuadPart)/1000.0;}();
    LARGE_INTEGER c{};QueryPerformanceCounter(&c);return double(c.QuadPart)/perMs;
}
enum Step{Pre,Flags,Session,Network,Rest,Steps};
inline constexpr const char* kStepNames[Steps]={"pre","flags","session","network","rest"};
struct PollTiming{double total=0,step[Steps]{},restoreMs=0;};
inline PollTiming poll{},worstPoll{};
inline unsigned slowPolls=0,suspendRestores=0,suspendSkips=0;
inline double worstRestoreMs=0;
inline constexpr int kFrameStages=11;   // kStageNames
inline double frameStage[kFrameStages]{},frameStart=0,frameMark=0,worstFrame=0,worstFrameStage[kFrameStages]{};
inline int frameAt=0;inline unsigned slowFrames=0;
inline ULONGLONG windowAt=0;
void Report(ULONGLONG now);   // after kStageNames
struct PollScope{
    double mark=NowMs();Step at=Pre;
    PollScope(){poll={};}
    void Enter(Step s){const double now=NowMs();poll.step[at]+=now-mark;mark=now;at=s;}
    ~PollScope(){
        Enter(at);double t=0;for(const double v:poll.step)t+=v;poll.total=t;
        if(t>=kSlowMs){++slowPolls;if(t>worstPoll.total)worstPoll=poll;}
        Report(GetTickCount64());
    }
};
// SuspendCoopClient: restored = this session's rows were in the tables and went back (ms = Restore()).
inline void NoteSuspend(bool restored,double ms){
    if(!restored){++suspendSkips;return;}
    ++suspendRestores;poll.restoreMs+=ms;if(ms>worstRestoreMs)worstRestoreMs=ms;
}
inline void FrameStage(int s){
    const double now=NowMs();if(frameAt>=0&&frameAt<kFrameStages)frameStage[frameAt]+=now-frameMark;frameMark=now;frameAt=s;
}
inline void FrameBegin(){frameStart=frameMark=NowMs();frameAt=0;for(auto& v:frameStage)v=0;}
inline void FrameEnd(){
    FrameStage(frameAt);const double t=frameMark-frameStart;
    if(t>=kSlowMs){++slowFrames;if(t>worstFrame){worstFrame=t;std::copy(std::begin(frameStage),std::end(frameStage),worstFrameStage);}}
}
}

// config
static bool gTestDebug=false,gDebugVisible=false,gForceSecondDay=false,gClient=false;
static bool gNativeEntryWanted=false;
static abyss::WindowInput gWindowInput;
static std::wstring gProgressIni;
static unsigned gDeepDepth=5;  // plain 深夜 depth picked on the expedition list; progress ini [DeepNight] Level
static bool LocalAuthority();
static void PartyRoomBindUi();   // abyss_party_room.inc
static void MemberReadyFromRoom();
static const RecordBoard* PollRecordPeer(std::uint64_t steam);   // 记录
static int gHdrSetting = -1;   // [Display] hdr: -1 auto, 0 off, 1 force PQ
static float gUiNits = 200.f;  // [Display] ui_nits

// render state
static ID3D12CommandQueue* gQueue;
static ID3D12Device* gDevice;
static IUnknown* gRenderSwapIdentity=nullptr;
static bool RenderSwapMatches(IDXGISwapChain3* sc){
    if(!gRenderSwapIdentity)return true;
    IUnknown* id=nullptr;
    if(!sc||FAILED(sc->QueryInterface(IID_PPV_ARGS(&id))))return false;
    const bool same=id==gRenderSwapIdentity;id->Release();return same;
}
static OverlayCore gCore;
static HdrComposite gHdr;
static bool gCoreFailed;
static DXGI_FORMAT gRtvFormat = DXGI_FORMAT_UNKNOWN;
static DXGI_COLOR_SPACE_TYPE gColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
struct FrameCtx {
    ID3D12CommandAllocator* alloc = nullptr;
    ID3D12Resource* back = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
    UINT64 fence = 0;
};
static std::vector<FrameCtx> gFrames;
static UINT gBbW, gBbH;
static ID3D12DescriptorHeap* gRtvHeap;
static ID3D12GraphicsCommandList* gCl;
static ID3D12Fence* gFence;
static UINT64 gFenceVal;
static HANDLE gFenceEvent;
static bool gOverlaySubmissionUnfenced;
static HWND gHwnd;
static WNDPROC gOrigWndProc;
static std::recursive_mutex gRenderMx;
static abyss_loading::Observer gLoading;

static void QueueLog(const char* line) { Log("ABYSS_ECL|%s", line); }
#ifdef ABYSS_OFFLINE_GRAPHICS_FIXTURE
static constexpr ULONGLONG kRenderSettleMs = 0;
#else
static constexpr ULONGLONG kRenderSettleMs = 10000;
#endif
// The probe swapchain's queue (and the private device in the fallback), held for the process
// lifetime: see WaitForGameQueue.
static ID3D12CommandQueue* gProbeQueue;
static ID3D12Device* gProbeDevice;
#ifdef ABYSS_OFFLINE_GRAPHICS_FIXTURE
static constexpr ULONGLONG kProbeQueueWaitMs = 0;
#else
static constexpr ULONGLONG kProbeQueueWaitMs = 20000;
#endif
static std::atomic<int> gFrameStage{0};  // where OnPresent currently is (hang watchdog)
static std::atomic<bool> gCommitted{false};     // oath screen 确定 pressed (render thread consumes)
static bool gArmingAttempted=false,gArmingFailed=false;
static uint64_t gCommitSerial=0;
static abyss::Layers gCommitLayers{};
static abyss_curse::Spec gCommitCurse{};   // the confirmed 深渊 curse (off = 永夜)
static std::atomic<bool> gAutoStartReq{false};  // set on commit from the expedition entry
static HANDLE gLocateKick;                      // wakes the param locator early (on commit)
static std::atomic<bool> gDumpReq{false};
static std::atomic<bool> gObjDumpReq{false};
static std::atomic<bool> gUiVisible{false};
static std::atomic<bool> gUiHandoff{false};
static std::atomic<ULONGLONG> gBlockUntil{0};
static std::atomic<bool> gSortieVisible{false};  // expedition target list on screen
static std::atomic<bool> gSortieFocused{false};  // our 漫步深渊 row owns the cursor
static std::atomic<bool> gLanOwnsInput{false};   // the LAN 邀请队友 list is open (abyss_lan_room.inc)
static std::atomic<bool> gLotteryOwnsInput{false};   // the 命运轮盘 panel is open (abyss_lottery_ui.inc)
static std::atomic<bool> gCreditsOwnsInput{false};   // full-screen 致谢, same input hooks as the wheel
static std::atomic<bool> gRunOwnsInput{false};       // 深渊's 本局诅咒 (or its 暂停全队？ question) is up, same hooks
static bool InputBlocked() {
    // Only the bounded release debounce may outlive our current input owner.
    // A stale/foreign future deadline must not swallow native dialog controls.
    const auto now=GetTickCount64(),until=gBlockUntil.load();
    const bool releaseQuiet=until>now&&until-now<=300;
    return gUiVisible.load() || gUiHandoff.load() || gSortieFocused.load() || gLanOwnsInput.load() || gLotteryOwnsInput.load() || gCreditsOwnsInput.load() || gRunOwnsInput.load() ||
           abyss_entry::runtime.Pending() || releaseQuiet;
}

// ------------------------------------------------------------------ originals
using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ResizeBuffers1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT, const UINT*, IUnknown* const*);
using SetColorSpace1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE);
using CreateSCFn = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
using CreateSCForHwndFn = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*,
                                                      const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
using XGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using DIGetStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPVOID);
using DIGetDataFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
using GetKbStateFn = BOOL(WINAPI*)(PBYTE);
using GetKeyStateFn = SHORT(WINAPI*)(int);
using GetRawDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawBufferFn = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
using SetCursorPosFn = BOOL(WINAPI*)(int, int);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
using GetCursorPosFn = BOOL(WINAPI*)(LPPOINT);

static PresentFn oPresent;
static void* gPresentEntry = nullptr;
static void* gPresent1Entry = nullptr;
static Present1Fn oPresent1;
static ResizeBuffersFn oResizeBuffers;
static ResizeBuffers1Fn oResizeBuffers1;
static SetColorSpace1Fn oSetColorSpace1;
static CreateSCFn oCreateSC;
static CreateSCForHwndFn oCreateSCForHwnd;
static std::atomic<HWND> gCreatedWindow{}, gCreatedWindow1{};
static XGetStateFn gPadRead;                  // our own xinput copy (xinput1_3 / xinput9_1_0)
using LanPadFn = DWORD(WINAPI*)(XINPUT_STATE*, int*);
static LanPadFn gLanPad;                      // LAN mode: EldenNRLanSteam's SDL pad (PlayStation / Switch: only the emulator sees them); kind 1 = PlayStation
static XGetStateFn oXGetState, oXGetStateEx;  // the game's xinput1_4, only once it carries the pad
static int gPadSlot = -1;                     // last XInput slot our reader saw
// Teammate invitation (abyss_party_invite.inc): [Party] invite_key (遗物 设置's 邀请 row since), or L3+R3 on a pad.
static int gInviteVk = VK_F9;
static char gInviteKey[8] = "F9";   // its name as shown (RelicUI::KeyName)
static std::atomic<bool> gInviteListening{false};  // card or badge up: the Steam pad is read for L3+R3 with no screen of ours
static bool gInvitePadHints = false;               // a pad was used last: the hint says L3+R3

//  修改器投票: RevenantFix checks this game, runs the teammates' vote and closes the game it voted
// out; this only shows the card and sends this player's 请离 (F9 / L3+R3 / a click on the card).
static abyss_party::Member gVoteTarget;static char gVoteDetail[64]{};
static abyss_party::Member PartyMemberLook(abyss_coop::Id id,bool self);
static void FillCheatVote(HudState& hud){
    gCore.rl.SetVoteReasons(0);
    namespace G=eldennr::coop_guard_abi;
    static G::StatusFn status=nullptr;static G::VoteFn vote=nullptr;static G::SilentFn silent=nullptr;static ULONGLONG nextBind=0;
    if(!status){
        const ULONGLONG now=GetTickCount64();
        if(now<nextBind)return;
        nextBind=now+5000;
        if(const HMODULE rf=GetModuleHandleW(L"RevenantFix.dll")){
            status=reinterpret_cast<G::StatusFn>(GetProcAddress(rf,G::StatusExport));
            vote=reinterpret_cast<G::VoteFn>(GetProcAddress(rf,G::VoteExport));
            silent=reinterpret_cast<G::SilentFn>(GetProcAddress(rf,G::SilentExport));
            Log("ABYSS_COOP_GUARD|bound=%u|vote=%u|silent=%u",unsigned(status!=nullptr),unsigned(vote!=nullptr),unsigned(silent!=nullptr));
        }
        if(!status)return;
    }
    G::StatusV1 st{};
    if(!status(&st))return;
    const bool cast=gCore.ui.TakeVoteCast();
    if(cast&&vote&&st.stage==G::Voting&&!st.self&&!st.voted){
        const auto sent=vote(st.voteId);
        Log("ABYSS_COOP_GUARD_VOTE|subject=%016llx|vote=%08x|sent=%u|votes=%u|need=%u",static_cast<unsigned long long>(st.subject),st.voteId,sent,st.votes,st.need);
        if(sent){st.voted=1;++st.votes;}
    }
    static std::uint32_t loggedSerial=0,loggedStage=0;
    if(st.stage!=loggedStage||(st.stage&&st.serial!=loggedSerial)){
        loggedStage=st.stage;loggedSerial=st.serial;
        Log("ABYSS_COOP_GUARD_CARD|stage=%u|self=%u|subject=%016llx|votes=%u|need=%u|voted=%u|left_ms=%u|reasons=0x%x|locked=%u|subjectReasons=0x%x",
            st.stage,st.self,static_cast<unsigned long long>(st.subject),st.votes,st.need,st.voted,st.leftMs,st.reasons,st.locked,st.subjectReasons);
    }
    auto& v=hud.vote;
    if(!st.stage){
        std::uint64_t who=0;std::uint32_t serial=0;static std::uint32_t loggedSilent=0;
        if(!silent||!silent(&who,&serial)||!who)return;
        if(serial!=loggedSilent){loggedSilent=serial;Log("ABYSS_COOP_GUARD_SILENT|subject=%016llx|serial=%u",static_cast<unsigned long long>(who),serial);}
        v.stage=5;v.serial=serial;gVoteTarget=PartyMemberLook(who,false);v.target=&gVoteTarget;
        return;
    }
    v.reasons=st.subjectReasons ? st.subjectReasons : (st.self ? st.reasons : 0u);
    gCore.rl.SetVoteReasons(v.reasons);
    v.stage=int(st.stage);v.self=st.self!=0;v.votes=int(st.votes);v.need=std::max(1,int(st.need));v.voted=st.voted!=0;
    v.total=std::max(1.f,st.totalMs/1000.f);v.left=st.leftMs/1000.f;v.pad=gInvitePadHints;v.key=gInviteKey;v.serial=st.serial;
    std::memcpy(gVoteDetail,st.detail,sizeof gVoteDetail);gVoteDetail[sizeof gVoteDetail-1]=0;v.detail=gVoteDetail;
    gVoteTarget=PartyMemberLook(st.subject,st.self!=0);v.target=&gVoteTarget;
}
static bool gPadChord = false;                     // this frame's invitation press was L3+R3
// LAN invitations (abyss_lan_room.inc): [Lan] enabled, panel_key (F10); L3+R3 opens the list when no card takes it;
// native_invite (1): the game's own 邀请成员 opens it too (abyss_lan_native_invite.h).
static bool gLanEnabled = true;
static bool gLanRunning = false;                   // enabled, and the game was started in LAN compatibility mode
static int gLanPanelVk = VK_F10;
static char gLanPanelKey[8] = "F10";
// 任务 list (abyss_quest_ui.inc): [Quest] list_key (J; 遗物 设置's 任务 row since), always (0 = a line shows only while it moves)
static int gQuestVk = 'J';
static char gQuestKey[8] = "J";
static bool gQuestAlways = false;
// 深渊's 本局诅咒 (shenyuan_ui.cpp FrameRunView): [Shenyuan] curse_key (K; 遗物 设置's 本局诅咒 row since)
static int gCurseVk = 'K';
static char gCurseKey[8] = "K";
// 记录 (abyss_record_ui.inc): [Record] key (L; 遗物 设置's 记录 row); 0 = none (the ini gave a taken key and L was taken too)
static int gRecordVk = 'L';
static char gRecordKey[8] = "L";
// 遗物 (遗物大改): [Relic] key (L; a letter A-Z or F1-F12 other than the keys above)
static int gRelicVk = VK_OEM_3;   // ~ (was L)
static void PollKeysIni();   //the keys above read again when the ini changes on disk
static int gTextSaved = 100;   // 字号 % as the ini has it (LoadConfig)
static std::atomic<bool> gLanListening{false};     // the list or a card can take L3+R3: the Steam pad is read
static steam_input::Pad gSteamPad;
static DIGetStateFn oDIGetState;
static DIGetDataFn oDIGetData;
static GetKbStateFn oGetKeyboardState;
static GetKeyStateFn oGetAsyncKeyState, oGetKeyState;
static GetRawDataFn oGetRawInputData;
static GetRawBufferFn oGetRawInputBuffer;
static SetCursorPosFn oSetCursorPos;
static ClipCursorFn oClipCursor;
static GetCursorPosFn oGetCursorPos, oGetPhysicalCursorPos;

#include "abyss_window_runtime.inc"
#include "gpu_removed.inc"

// ------------------------------------------------------------------ render
static bool WaitGpu() {
    if (!gFence) return true;
    const UINT64 completed = gFence->GetCompletedValue();
    if (completed == UINT64_MAX) {
        abyss_removed::Report(gDevice, "wait-fence", DXGI_ERROR_DEVICE_REMOVED);
        return true; // removed device has no executing GPU work
    }
    if (gOverlaySubmissionUnfenced) return false;
    if (completed >= gFenceVal) return true;
    const HRESULT hr = gFence->SetEventOnCompletion(gFenceVal, gFenceEvent);
    if (FAILED(hr)) { abyss_removed::Report(gDevice, "wait-event", hr); return false; }
    const DWORD waited = WaitForSingleObject(gFenceEvent, 2000);
    if (waited != WAIT_OBJECT_0) {
        abyss_removed::Report(gDevice, "wait", HRESULT_FROM_WIN32(waited == WAIT_FAILED ? GetLastError() : waited));
        return false;
    }
    const UINT64 after = gFence->GetCompletedValue();
    if (after == UINT64_MAX) abyss_removed::Report(gDevice, "wait-readback", DXGI_ERROR_DEVICE_REMOVED);
    return abyss_gpu::Completed(after, gFenceVal);
}

static void ReleaseTargets() {
    std::lock_guard<std::recursive_mutex> lk(gRenderMx);
    if (!WaitGpu()) { Log("overlay target release deferred: GPU submission incomplete; resources retained"); return; }
    for (auto& f : gFrames) {
        if (f.back) f.back->Release();
        if (f.alloc) f.alloc->Release();
    }
    gFrames.clear();
    if (gRtvHeap) { gRtvHeap->Release(); gRtvHeap = nullptr; }
    if (gCl) { gCl->Release(); gCl = nullptr; }
}

static bool CreateTargets(IDXGISwapChain3* sc) {
    DXGI_SWAP_CHAIN_DESC sd;
    if (FAILED(sc->GetDesc(&sd))) return false;
    UINT n = sd.BufferCount;
    gBbW = sd.BufferDesc.Width;
    gBbH = sd.BufferDesc.Height;
    if (!gHdr.Resize(gBbW, gBbH)) return false;
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, n};
    if (FAILED(gDevice->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gRtvHeap)))) return false;
    UINT inc = gDevice->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    gFrames.resize(n);
    for (UINT i = 0; i < n; ++i) {
        FrameCtx& f = gFrames[i];
        if (FAILED(gDevice->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc)))) return false;
        if (FAILED(sc->GetBuffer(i, IID_PPV_ARGS(&f.back)))) return false;
        f.rtv.ptr = gRtvHeap->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T)i * inc;
        D3D12_RENDER_TARGET_VIEW_DESC rd{};
        rd.Format = gRtvFormat;
        rd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        gDevice->CreateRenderTargetView(f.back, &rd, f.rtv);
    }
    if (FAILED(gDevice->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, gFrames[0].alloc, nullptr, IID_PPV_ARGS(&gCl)))) return false;
    gCl->Close();
    return true;
}

static HdrComposite::Mode DetectHdr(IDXGISwapChain3* sc, DXGI_FORMAT fmt) {
    if (gHdrSetting == 0) return HdrComposite::kNone;
    if (fmt == DXGI_FORMAT_R16G16B16A16_FLOAT) return HdrComposite::kScRGB;
    if (fmt != DXGI_FORMAT_R10G10B10A2_UNORM) return HdrComposite::kNone;
    if (gHdrSetting == 1 || gColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) return HdrComposite::kPQ;
    // A 10-bit swapchain alone is not HDR: with in-game HDR off, Nightreign still presents sRGB into
    // R10G10B10A2 while Windows itself runs in HDR (verified from an F8 frame dump). Only a seen
    // SetColorSpace1(ST.2084) or [Display] hdr=1 selects PQ; the output's mode is logged for reference.
    IDXGIOutput* out = nullptr;
    if (SUCCEEDED(sc->GetContainingOutput(&out))) {
        IDXGIOutput6* o6 = nullptr;
        DXGI_OUTPUT_DESC1 d{};
        if (SUCCEEDED(out->QueryInterface(IID_PPV_ARGS(&o6))) && SUCCEEDED(o6->GetDesc1(&d)))
            Log("output colorspace=%d maxLum=%.0f (10-bit backbuffer treated as SDR)", (int)d.ColorSpace, d.MaxLuminance);
        if (o6) o6->Release();
        out->Release();
    }
    return HdrComposite::kNone;
}

static std::atomic<std::uint32_t> gHostSessionToken{0};
static std::atomic<ULONGLONG> gHostCommitAt{0}; // own confirmation time; bounds the wait for peer receipts
static std::atomic<bool> gSessionAllowed{false},gSessionRevoked{false};
static std::atomic<bool> gOrdinarySeparated{false};
// A co-op departure the game gave up after HeroSelect was retired (RetireFailedDeparture); the render
static std::atomic<bool> gDepartureFailedUi{false};
// Render thread: each time the expedition list comes up (or a row of it opens our screen). Only the
// round table shows that list, so it ends a departure whose native B is already gone.
static std::atomic<std::uint32_t> gSortieShownSerial{0};
struct EncounterCommitSnapshot {abyss::Layers layers{};std::uint32_t token=0;std::uint64_t generation=0;bool valid=false;};
static std::mutex gEncounterCommitMx;
static EncounterCommitSnapshot gEncounterCommit;
static EncounterCommitSnapshot ReadEncounterCommit(){std::lock_guard<std::mutex> lock(gEncounterCommitMx);return gEncounterCommit;}
static bool BeginHostSessionFromUi(int liveListState);
static int gBeginReject=0; // why the last BeginHostSessionFromUi said no: 1 member, 2 multiplayer list without a readable room, 3 flags
static void ClearVolatileSession();
static void RevokeSessionNative();
static bool NativeSessionPermission();
static bool RetainNativeSession(std::uintptr_t target);
static void TraceNativeFlow(const char* stage,std::uintptr_t target,bool keep);
static std::uintptr_t gSettingsDialog=0;
static bool ResetAbortedProvisionalFromUi();
static bool gHostCommitVeil=true; // false: party departure, veil plays with followers on arrival
static constexpr const char* kDeepNightMissing="深夜没有准备好，永夜现在没法出发，请重启游戏后再试。";
static constexpr const char* kDeepNightMissingCurse="深夜没有准备好，深渊现在没法出发，请重启游戏后再试。";
// Core owns the event-flag bridge; when its install was rejected the bridge never becomes ready and
// "press again later" never helps (Core INSTALL_REJECT|client_scope_near_memory).
static constexpr const char* kCoreNotInstalled="组件没装好，这次出发不了。重启电脑后再试，还不行请发诊断包。";
static std::uint32_t CoreInstallHealth();
// Deep Night comes from the built-in provider, or from Nighter when the launcher loads it
// (the built-in one yields to Nighter, whose level is its own). Offline fixtures replace it.
static bool (*gDeepNightAvailable)()=[]{return abyss_deepnight::Ready()||GetModuleHandleW(L"nighter.dll")!=nullptr;};
// Teammates only receive 永夜 through the Seamless lobby. Without Seamless (the private-server
// profile) a native party would leave them on ordinary values, so 永夜 stays solo there.
static bool (*gSeamlessLoaded)()=[]{return GetModuleHandleW(L"nrsc.dll")!=nullptr;};
static constexpr const char* kPartyNeedsSeamless="这个模式下永夜不能组队，请一个人出发。";
static constexpr const char* kPartyNeedsSeamlessCurse="这个模式下深渊不能组队，请一个人出发。";
static constexpr const char* kPartyModeAlone="房间中没有其他玩家，请将无缝模式修改为单人。";
// Ordinary expeditions: alone with Seamless on multiplayer, the native party branch waits for
// teammates until matchmaking fails (players kept hitting it). Only a hint: the
// departure itself stays the game's. The hook runs on the game thread; the room read and the
// banner happen on the render thread.
static constexpr const char* kSoloPartyHint="房间里只有你一个人，多人模式会一直等队友。一个人玩请把无缝模式改成单人再出击。";
static std::atomic<bool> gSoloPartyHintReq{false};
static void OrdinaryPartyConfirmNative(){gSoloPartyHintReq.store(true,std::memory_order_release);}
// Second trigger: the native party standby (3) for 2 s with only this player in the
// room, whichever row departs. 永夜 has its own refusal before that state, so its flow is skipped.
static constexpr ULONGLONG kSoloStandbyHintMs=2000,kSoloHintRepeatMs=20000;
static void PumpSoloPartyHint(){
    static ULONGLONG shownAt=0,standbyHandled=0;static int loggedMode=-2,loggedMatching=-2;
    const ULONGLONG now=GetTickCount64();auto& native=abyss_departure::runtime;
    const ULONGLONG seen=native.listModeSeen.load(std::memory_order_acquire),since=native.listModeSince.load(std::memory_order_acquire);
    const int mode=seen&&now-seen<1000?native.listMode.load(std::memory_order_relaxed):-1;
    const int matching=mode>=0?native.listMatching.load(std::memory_order_relaxed):-1;
    if(mode!=loggedMode||matching!=loggedMatching){loggedMode=mode;loggedMatching=matching;
        if(mode>=0)Log("ABYSS_LIST_PARTY_MODE|mode=%d|matching=%d|abyss_flow=%d",mode,matching,int(native.OwnsFlow()));}
    const bool confirm=gSoloPartyHintReq.exchange(false,std::memory_order_acq_rel);
    const bool standby=mode==3&&!native.OwnsFlow()&&since!=standbyHandled&&now-since>=kSoloStandbyHintMs;
    if(standby)standbyHandled=since;
    if(!confirm&&!standby)return;
    const auto room=abyss_coop::runtime.Read();
    const bool alone=gSeamlessLoaded()&&room.party.Valid()&&room.party.count==1&&!room.uncertain&&!room.suspended;
    const bool show=alone&&(!shownAt||now-shownAt>=kSoloHintRepeatMs);
    Log("ABYSS_SOLO_PARTY_HINT|trigger=%s|shown=%d|alone=%d|seamless=%d|valid=%d|members=%d|uncertain=%d|suspended=%d",confirm?"confirm":"standby",
        int(show),int(alone),int(gSeamlessLoaded()),int(room.party.Valid()),room.party.count,int(room.uncertain),int(room.suspended));
    if(show){shownAt=now;gCore.ui.ShowSortieHint(kSoloPartyHint);}
}
static bool CommitRun(const abyss::Layers& layers,const abyss_curse::Spec& curse){
    gCore.ui.SetCommitError("");
    if(!abyss::ValidLayers(layers)){gCore.ui.SetCommitError("有一项层数超出了范围，请调整后再试。");return false;}
    if(!abyss_departure::runtime.Enabled()){
        const auto& native=abyss_departure::runtime;
        Log("ABYSS_COMMIT_REJECT|reason=native_install|stage=%s|rva=%08X|code=%d|visible_error=1",abyss_departure::StageName(native.installStage.load()),native.installRva.load(),native.installCode.load());
        gCore.ui.SetCommitError(abyss_departure::Message(abyss_departure::Error::Unsupported));return false;
    }
    if(const auto health=CoreInstallHealth();health&abyss_reward_abi::InstallRejected){
        Log("ABYSS_COMMIT_REJECT|reason=core_install_rejected|health=%u|visible_error=1",health);
        gCore.ui.SetCommitError(kCoreNotInstalled);return false;
    }
    // 永夜 departs through 深夜 at depth 5; without a 深夜 provider the arming step would
    // cancel the commit on the next frame and the player would only see a lost-session error.
    if(!gDeepNightAvailable()){
        Log("ABYSS_COMMIT_REJECT|reason=deep_night_provider|state=%s|visible_error=1",abyss_deepnight::StatusText());
        gCore.ui.SetCommitError(curse.on?kDeepNightMissingCurse:kDeepNightMissing);return false;
    }
    // The tracked native state only follows a dialog after a request; read this one directly.
    int partyState=-1;
    const bool partyStateKnown=gSettingsDialog&&abyss_departure::Get(gSettingsDialog+0x19C8,partyState);
    if(!gSeamlessLoaded()&&partyStateKnown&&partyState>=2){
        Log("ABYSS_COMMIT_REJECT|reason=party_without_seamless|native_state=%d|visible_error=1",partyState);
        gCore.ui.SetCommitError(curse.on?kPartyNeedsSeamlessCurse:kPartyNeedsSeamless);return false;
    }
    // Seamless's multiplayer option waits for everyone in the room to get ready; alone in the
    // Only a current room read counts; a stale one may still be catching up with a teammate.
    const auto room=abyss_coop::runtime.Read();
    if(gSeamlessLoaded()&&partyStateKnown&&partyState==2&&room.party.Valid()&&room.party.count==1&&!room.uncertain&&!room.suspended){
        Log("ABYSS_COMMIT_REJECT|reason=party_mode_alone|native_state=%d|members=%d|lobby=%llu|visible_error=1",partyState,room.party.count,room.party.lobby);
        gCore.ui.SetCommitError(kPartyModeAlone);return false;
    }
    if(!ResetAbortedProvisionalFromUi()){
        gCore.ui.SetCommitError("上一局还没结束干净，请稍等一下再试。");return false;
    }
    if(!BeginHostSessionFromUi(partyStateKnown&&partyState>=0&&partyState<=3?partyState:-1)){
        //a multiplayer list whose room never reads asked for 「稍后再按」 forever. The first
        // miss may be the room catching up; from the second in a row within 2 min, say what is wrong.
        static int roomMisses=0;static ULONGLONG roomMissAt=0;const auto now=GetTickCount64();
        if(gBeginReject==2){roomMisses=roomMissAt&&now-roomMissAt<120000?roomMisses+1:1;roomMissAt=now;}else roomMisses=0;
        const char* text=gBeginReject==1?"你不是房主，请等房主出击，大家会一起出发。":
            roomMisses>=2?"读不到联机房间，请把无缝模式改成单人，或重建房间。":"还没准备好，请稍后再按一次确定，不用退出设置。";
        gCore.ui.SetCommitError(text);
        Log("ABYSS_COMMIT_REJECT|native_flag_owner_not_ready|reason=%d|room_misses=%d|visible_error=1|retry_enabled=1|heap_scan=0",gBeginReject,roomMisses);return false;
    }
    gClient=false;gCommitLayers=layers;gCommitCurse=curse;gArmingAttempted=false;gArmingFailed=false;
    ++gCommitSerial;
    {std::lock_guard<std::mutex> lock(gEncounterCommitMx);gEncounterCommit={layers,gHostSessionToken.load(),gCommitSerial,true};}
    gCommitted=true;gAutoStartReq=true;gHostCommitAt=GetTickCount64();
    gCore.ui.SetHandoffGeneration(gCommitSerial);
    abyss_coop::runtime.SetCurse(curse);
    abyss_coop::runtime.Publish(gHostSessionToken.load(),layers,abyss_coop::Stage::Armed);
    if(gLocateKick)SetEvent(gLocateKick);
    // With teammates the native ready check stays visible; everyone gets the
    // veil together on arrival (presentation Consume) instead of the host alone now.
    const auto party=abyss_coop::runtime.Read();
    const bool coop=party.party.Valid()?party.party.count>1:abyss_departure::runtime.nativeState.load()>=2;
    gHostCommitVeil=!coop;gCore.ui.commitVeil=gHostCommitVeil;
    Log("layers committed: Lv=%d request=%llu; fresh session; native departure queued; party=%u",abyss::DifficultyLevel(layers),static_cast<unsigned long long>(gCommitSerial),unsigned(coop));
    if(curse.on)Log("ABYSS_CURSE_COMMIT|level=%d|total=%d|strength=%d|push=%d|brave=%d|bans=%d|points=%d|tiers=%s",curse.Level(),curse.Total(),curse.Strength(),curse.Push(),int(curse.brave),curse.bans,curse.Points(),abyss_curse::PackHex(curse.tiers).c_str());
    return true;
}
static bool CommitFromUi(const abyss::Layers& layers){return CommitRun(layers,{});}
// 深渊's 出击: a 永夜 run on the layers its curses name, then the same hand-off as 永夜's own 确定.
static bool CommitCurseFromUi(const shenyuan::Tiers& tiers,bool brave,int bans,int push){
    abyss_curse::Spec spec{};spec.on=true;spec.tiers=tiers;spec.brave=brave;spec.bans=brave?std::clamp(bans,0,shenyuan::kBanMax):0;shenyuan::DropLocked(spec.tiers);
    spec.push=spec.brave?0:shenyuan::PushOf(spec.tiers,push);   // 手动强度
    if(!CommitRun(abyss_curse::DerivedLayers(spec.tiers),spec)){gCore.sy.Notice(gCore.ui.CommitError().empty()?"出击失败，请再试一次":gCore.ui.CommitError());return false;}
    gCore.ui.AdoptCommit(spec);
    return true;
}
// 致谢's music box at the game's own music volume. The sound manager keeps the settings as linear 0..1:
// +0xA4 master, +0xA8 in-game master, +0xAC music, +0xB0 effects, +0xB4 voice. No match, no manager yet or a value out of
// range: 1. channel is the byte offset of the third factor.
static float GameVolume(uintptr_t channel){
    namespace R=nr_readonly;
    static const unsigned char update[]={0x48,0x8B,0x0D,0xBF,0x46,0xD3,0x02,0x49,0x8B,0xD4,0xE8,0xCF,0x85,0x01,0x00};   // 0xEF60A2 mov rcx,[manager]; call 0xF0E680
    static const unsigned char master[]={0xF3,0x0F,0x11,0x83,0xA4,0x00,0x00,0x00};   // 0xF0D44C movss [rbx+0xA4],xmm0
    static const unsigned char ingame[]={0xF3,0x0F,0x11,0xB3,0xA8,0x00,0x00,0x00};   // 0xF0D22F movss [rbx+0xA8],xmm6
    const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto exact=[&](uintptr_t rva,const unsigned char* bytes,size_t n){unsigned char seen[16]{};return R::Copy(base+rva,seen,n)&&!std::memcmp(seen,bytes,n);};
    uintptr_t man=0;float v[3]{};
    if(channel<0xAC||channel>0xB4||(channel&3)||!exact(0xEF60A2,update,sizeof update)||!exact(0xF0D44C,master,sizeof master)||!exact(0xF0D22F,ingame,sizeof ingame)||
       !R::Read(base+0x3C2A768,man)||!R::Pointer(man)||!R::Copy(man+0xA4,v,8)||!R::Copy(man+channel,v+2,4))return 1.f;
    for(const float x:v)if(!(x>=0.f&&x<=1.f))return 1.f;
    return v[0]*v[1]*v[2];
}
static float GameMusicVolume(){return GameVolume(0xAC);}
//命运轮盘 at the game's volume (in-game music level): the synth
// follows 音效, the reveal voices follow 人声. Read at most every 2 s, not on every tick of a spin.
static float LotteryGameVolume(bool voice){
    static std::atomic<ULONGLONG> at[2]{};static std::atomic<float> cached[2]{1.f,1.f};
    const ULONGLONG now=GetTickCount64();
    if(now-at[voice].load()>=2000){cached[voice].store(GameVolume(voice?0xB4:0xB0));at[voice].store(now);}
    return cached[voice].load();
}
enum class RenderInit { Ready, Wait, Fail };
static ULONGLONG gRenderSettleSince = 0;  // first present from a game-sized visible swapchain
static RenderInit RenderWait(const char* reason) {
    static const char* last = "";
    static ULONGLONG next = 0;
    const ULONGLONG now = GetTickCount64();
    if (strcmp(last, reason) != 0 || now >= next) {
        last = reason; next = now + 5000;
        Log("ABYSS_RENDER_DEFER|reason=%s|since_first_present_ms=%llu", reason,
            (unsigned long long)(now - gRenderSettleSince));
    }
    return RenderInit::Wait;
}
static RenderInit InitRenderer(IDXGISwapChain3* sc) {
    const ULONGLONG now = GetTickCount64();
    if (!gRenderSettleSince) gRenderSettleSince = now;
    if (now - gRenderSettleSince < kRenderSettleMs) return RenderWait("startup_settle");
    ID3D12Device* device = nullptr;
    if (FAILED(sc->GetDevice(IID_PPV_ARGS(&device)))) { Log("swapchain GetDevice failed"); return RenderInit::Fail; }
    const HRESULT removed = device->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        abyss_removed::Report(device, "init", removed, sc, removed);
        device->Release();
        Log("ABYSS_RENDER_REJECT|reason=device_removed|hr=0x%08X|overlay_disabled=1", unsigned(removed));
        return RenderInit::Fail;
    }
    static ULONGLONG nextScan = 0;
    if (now < nextScan) { device->Release(); return RenderInit::Wait; }
    auto* queue = ecl_probe::RenderQueue(sc, device, QueueLog);
    if (!queue) {
        device->Release();
        nextScan = now + 500;
        return RenderWait("swapchain_queue");
    }
    gDevice = device;
    gQueue = queue;
    Log("ABYSS_RENDER_QUEUE|queue=%p|match=swapchain|since_first_present_ms=%llu", gQueue,
        (unsigned long long)(now - gRenderSettleSince));
    if (gProbeQueue && gProbeQueue != gQueue) Log("ABYSS_PROBE_QUEUE|renderer_queue_differs=1|probe=%p|renderer=%p", gProbeQueue, gQueue);
    if(FAILED(sc->QueryInterface(IID_PPV_ARGS(&gRenderSwapIdentity))))return RenderInit::Fail;
    DXGI_SWAP_CHAIN_DESC sd;
    sc->GetDesc(&sd);
    gHwnd = sd.OutputWindow;
    gRtvFormat = sd.BufferDesc.Format;
    Log("swapchain %ux%u fmt=%d buffers=%u hwnd=%p colorspace=%d", sd.BufferDesc.Width, sd.BufferDesc.Height,
        (int)sd.BufferDesc.Format, sd.BufferCount, gHwnd, (int)gColorSpace);
    if (FAILED(gDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gFence)))) { Log("CreateFence failed"); return RenderInit::Fail; }
    gFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    HdrComposite::Mode hm = DetectHdr(sc, sd.BufferDesc.Format);
    DXGI_FORMAT uiFormat = hm == HdrComposite::kNone ? gRtvFormat : DXGI_FORMAT_R8G8B8A8_UNORM;
    gCore.sprites.onGpuFailure = [](const char* step, HRESULT hr) { abyss_removed::Report(gDevice, step, hr); };
    if (!gCore.Init(gHwnd, gDevice, gQueue, (int)sd.BufferCount, uiFormat, gDir, gProgressIni)) {
        Log("overlay init failed: %s", gCore.error.c_str());
        return RenderInit::Fail;
    }
    gCore.ui.SetMurkState(abyss_native_murk::runtime.Ready() ? MurkUiState::Pending : MurkUiState::Unavailable);
    gCore.credits.onList=[](size_t n,const char* source){Log("ABYSS_NPC_CREDITS|names=%zu|source=%s",n,source);};
    gCore.credits.musicGain=[]{const float v=GameMusicVolume();Log("ABYSS_NPC_CREDITS_MUSIC|volume=%.2f",v);return v;};
    gCore.ui.deferCommitVeil=true;
    gCore.recordPeer=PollRecordPeer;   // 记录: the teammates' lists on 遗物 查看's 记录 page
    gHdr.nits = gUiNits;
    if (!gHdr.Init(gDevice, gRtvFormat, hm, &gCore.heap)) { Log("hdr composite init failed: %s", gHdr.error.c_str()); return RenderInit::Fail; }
    Log("output path: %s (ui %.0f nits)", hm == HdrComposite::kPQ ? "HDR10 PQ" : hm == HdrComposite::kScRGB ? "scRGB" : "SDR", gUiNits);
    if (!CreateTargets(sc)) { Log("CreateTargets failed"); return RenderInit::Fail; }

    gCore.ui.onCommit=CommitFromUi;
    gCore.sy.onCommit=CommitCurseFromUi;
    gCore.ui.curseStill=[](ImDrawList* dl,ImVec2 screen,float a,float dim){gCore.sy.DrawStill(dl,screen,a,dim);};
    gCore.ui.curseReveal=[](ImDrawList* dl,ImVec2 screen,const shenyuan::Tiers& t,float life,float a){gCore.sy.DrawReveal(dl,screen,t,life,a);};
    gCore.ui.curseRevealSeconds=[](const shenyuan::Tiers& t){return gCore.sy.RevealSeconds(t);};
    PartyRoomBindUi();
    gCore.ui.onMemberReady=MemberReadyFromRoom;
    // Our screen replays the native list's own cursor/decide/back sounds.
    gCore.ui.onCue=[](AbyssUiCue cue){
        using K=abyss_sound::Kind;
        switch(cue){
        case AbyssUiCue::Navigate:case AbyssUiCue::LayerChange:case AbyssUiCue::PageSwitch:abyss_sound::runtime.Play(K::Cursor);break;
        case AbyssUiCue::Confirm:case AbyssUiCue::SecondConfirm:abyss_sound::runtime.Play(K::Decide);break;
        case AbyssUiCue::Cancel:abyss_sound::runtime.Play(K::Back);break;
        default:break;
        }
    };
    gCore.sy.onCue=gCore.ui.onCue;
    gCore.od.onCue=gCore.ui.onCue;
    gCore.tr.onCue=gCore.ui.onCue;
    gCore.sy.curseKey=gCurseKey;   // the departure reveal names 本局诅咒's key (the buffer is filled from the ini before any run)
    gCore.ui.onDeepDepth=[](int depth){
        gDeepDepth=unsigned(std::clamp(depth,1,5));
        const bool saved=!gProgressIni.empty()&&[]{wchar_t v[4];swprintf_s(v,L"%u",gDeepDepth);
            return WritePrivateProfileStringW(L"DeepNight",L"Level",v,gProgressIni.c_str())!=FALSE;}();
        Log("DEEPNIGHT_DEPTH_CHOSEN|depth=%u|saved=%u",gDeepDepth,unsigned(saved));
    };
    gOrigWndProc = (WNDPROC)SetWindowLongPtrW(gHwnd, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
    Log("renderer ready (queue %p)", gQueue);
    return RenderInit::Ready;
}

// ------------------------------------------------------------------ debug: F8 dumps the presented frame


static void DumpBackbuffer(FrameCtx& f) {
    D3D12_RESOURCE_DESC d = f.back->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    UINT64 total;
    gDevice->GetCopyableFootprints(&d, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    ID3D12Resource* rb = nullptr;
    if (FAILED(gDevice->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)))) return;
    WaitGpu();
    f.alloc->Reset();
    gCl->Reset(f.alloc, nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition.pResource = f.back;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    gCl->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{rb, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION src{f.back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    gCl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    gCl->ResourceBarrier(1, &b);
    gCl->Close();
    ID3D12CommandList* lists[] = {gCl};
    gQueue->ExecuteCommandLists(1, lists);
    gQueue->Signal(gFence, ++gFenceVal);
    f.fence = gFenceVal;
    WaitGpu();
    static int n = 0;
    wchar_t path[MAX_PATH];
    swprintf_s(path, L"%s\\abyss_dump_%d.raw", gDir.c_str(), n++);
    FILE* out = nullptr;
    if (_wfopen_s(&out, path, L"wb") == 0 && out) {
        uint32_t hdr[4] = {(uint32_t)d.Width, d.Height, (uint32_t)d.Format, (uint32_t)gColorSpace};
        fwrite(hdr, 4, 4, out);
        uint8_t* p = nullptr;
        rb->Map(0, nullptr, (void**)&p);
        for (UINT y = 0; y < d.Height; ++y) fwrite(p + fp.Offset + (size_t)y * fp.Footprint.RowPitch, 4, (size_t)d.Width, out);
        rb->Unmap(0, nullptr);
        fclose(out);
        Log("dumped backbuffer %ls (fmt %d)", path, (int)d.Format);
    }
    rb->Release();
}

// ------------------------------------------------------------------ probe: which dialog vfuncs tick
static const char* kProbeClasses[] = {".?AVMatchingTopDialog@CS@@", ".?AVMatchingBossSelectDialog@CS@@",
                                      ".?AVMatchingDialog@CS@@", ".?AVMatchingTabControl@CS@@"};

// F9: dump the live dialog objects plus one level of pointed-to blocks, for offline diffing
static bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    if (!(mbi.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE))) return false;
    return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}

static void DumpObjects() {
    static int n = 0;
    wchar_t path[MAX_PATH];
    swprintf_s(path, L"%s\\abyss_obj_%d.bin", gDir.c_str(), n++);
    FILE* out = nullptr;
    if (_wfopen_s(&out, path, L"wb") || !out) return;
    auto rec = [&](uint64_t tag, const void* p, uint32_t len) {
        if (!Readable(p, len)) return;
        uint64_t addr = (uint64_t)p;
        fwrite(&tag, 8, 1, out);
        fwrite(&addr, 8, 1, out);
        fwrite(&len, 4, 1, out);
        fwrite(p, 1, len, out);
    };
    for (int s = 0; s < 4; ++s) {
        auto* obj = (const uint8_t*)probe::LastThis(s);
        if (!obj || !Readable(obj, 0x1000)) continue;
        rec(s, obj, 0x1000);
        for (int off = 0; off < 0x1000; off += 8) {
            const void* q = *(const void* const*)(obj + off);
            if ((uint64_t)q > 0x10000 && (uint64_t)q < 0x7FFFFFFFFFFF && Readable(q, 0x400)) rec(((uint64_t)s << 32) | off | 0x100000000000ull, q, 0x400);
        }
    }
    fclose(out);
    Log("dumped dialog objects to %ls", path);
}

static DWORD WINAPI ProbeThread(LPVOID) {
    const int n = (int)(sizeof kProbeClasses / sizeof *kProbeClasses);
    for (int s = 0; s < n; ++s) {
        int cnt = 0;
        void** vt = probe::FindVtable(kProbeClasses[s], &cnt);
        Log("probe %s: vtable %p entries %d", kProbeClasses[s], vt, cnt);
        if (vt && cnt > 0) probe::Instrument(s, vt, cnt);
    }
    uint64_t last[8][64] = {};
    for (;;) {
        Sleep(500);
        if (gObjDumpReq.exchange(false)) DumpObjects();
        for (int s = 0; s < n; ++s) {
            char line[1024];
            int len = 0;
            for (int i = 0; i < probe::Entries(s); ++i) {
                uint64_t c = probe::Count(s, i);
                if (c != last[s][i] && len < 900) len += sprintf_s(line + len, sizeof line - len, " [%d]+%llu", i, c - last[s][i]);
                last[s][i] = c;
            }
            if (len) Log("tick %s%s", kProbeClasses[s] + 4, line);
        }
    }
}

// ------------------------------------------------------------------ expedition list (出击) tracking
// CS::MatchingBossSelectDialog::vfunc[2] runs once per menu frame while the target list tab is shown
// (it stops on the F2 settings tab and when the menu closes). Fields found by diffing live objects:
//   +0x10C0 int row count, +0x10C4 int selected row, +0x10CC int visible rows.
// A per-frame vfunc of a modal dialog (message box / list popup) hides the entry while it is up.
enum { kSlotBossSelect = 4, kSlotModalA = 5, kSlotModalB = 6 };
static const char* kModalClasses[] = {".?AVMessageBoxDialog@CS@@", ".?AVGenericListSelectDialog@CS@@"};
static void** gModalVtables[2]{};
static std::atomic<uint64_t> gDispatchGeneration{0},gDispatchFrame{0},gDispatchModalCount[2]{};
static std::atomic<std::uintptr_t> gDispatchTarget{0};
static uint64_t gBackendReleasedGeneration=0;

static void InstallMenuWatch() {
    int cnt = 0;
    void** vt = probe::FindVtable(".?AVMatchingBossSelectDialog@CS@@", &cnt);
    bool ok = vt && cnt > 2 && probe::InstrumentOne(kSlotBossSelect, vt, 2);
    Log("expedition list watch: vtable %p entries %d -> %s", vt, cnt, ok ? "ok" : "unavailable");
    for (int i = 0; i < 2; ++i) {
        void** mv = probe::FindVtable(kModalClasses[i], &cnt);
        bool mok = mv && cnt > 2 && probe::InstrumentOne(kSlotModalA + i, mv, 2);
        gModalVtables[i]=mok?mv:nullptr;
        Log("modal watch %s: %s", kModalClasses[i], mok ? "ok" : "unavailable");
    }
}

static bool ReadInt(const uint8_t* base, int off, int& out) {
    MEMORY_BASIC_INFORMATION mbi;
    const uint8_t* p = base + off;
    if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    if (p + 4 > (const uint8_t*)mbi.BaseAddress + mbi.RegionSize) return false;
    out = *(const int*)p;
    return true;
}

// Counted in presented frames, not milliseconds: one long frame of our own (arming takes ~0.2 s)
// must not look like the menu closing. Menus update at 60 Hz; present can run faster.
static uint64_t gFrameNo = 0;
static bool Ticking(int slot, int index, uint64_t& last, uint64_t& seen) {
    uint64_t c = probe::Count(slot, index);
    if (c != last) { last = c; seen = gFrameNo; }
    return seen && gFrameNo - seen <= 8;
}

// The result screen's deep-night progress page (CS::RewardChaosRateDialog): after an abyss expedition
// the overlay draws the abyss points over it. Visible while any of its virtual functions is being called.
enum { kSlotRatePage = 11 };
static bool gLastRunAbyss = false;  // the most recent departure was an abyss expedition

// Screens showing the native depth diamond during an expedition: character select and the map.
// "Shown" needs activity on several consecutive frames, so one-off calls while a menu is built or torn
// down do not flash the mark.
struct ScreenWatch {
    const char* cls;
    int slot;
    uint64_t entries = ~0ull;  // the vtable entries counted (all by default)
    const char* tag = "";
    uint64_t last = 0, lastFrame = 0;
    int run = 0;  // consecutive active frames (gaps of up to 8 frames allowed)
    bool shown = false;
};
static ScreenWatch gHeroSelect{".?AVHeroSelectDialog@CS@@", 7}, gWorldMap{".?AVWorldMapDialog@CS@@", 10};
static ScreenWatch gTrainSelect{".?AVTrainingAreaHeroSelectDialog@CS@@", 12};   // 训练场's 选角, for 查看 only (its prompts say 遗物与天赋 too)
//  选角 查看: after a pick both 选角 dialogs keep updating through the fade to black until
// they are deleted (圆桌 换人 ~3 s), so the whole vtable said 选角 there too. Entries 4 7 9 21 23 run every menu frame while the screen
// is drawn and stop on the pick; 2 5 10 14 15 go on. Same slots, read only.
constexpr uint64_t kSelectDrawn = (1ull << 4) | (1ull << 7) | (1ull << 9) | (1ull << 21) | (1ull << 23);
static ScreenWatch gHeroSelectDrawn{".?AVHeroSelectDialog@CS@@", 7, kSelectDrawn, " drawn"};
static ScreenWatch gTrainSelectDrawn{".?AVTrainingAreaHeroSelectDialog@CS@@", 12, kSelectDrawn, " drawn"};

static void InstallScreenWatch(ScreenWatch& w) {
    int cnt = 0;
    void** vt = probe::FindVtable(w.cls, &cnt);
    bool ok = vt && cnt > 0 && probe::Instrument(w.slot, vt, cnt);
    Log("screen watch %s: vtable %p entries %d -> %s", w.cls, vt, cnt, ok ? "ok" : "unavailable");
}

static bool ScreenShown(ScreenWatch& w) {
    uint64_t sum = 0;
    for (int i = 0; i < probe::Entries(w.slot); ++i) if ((w.entries >> i) & 1) sum += probe::Count(w.slot, i);
    if (sum != w.last) {
        w.last = sum;
        w.run = gFrameNo - w.lastFrame <= 8 ? w.run + 1 : 1;
        w.lastFrame = gFrameNo;
    }
    bool shown = w.lastFrame && gFrameNo - w.lastFrame <= 8 && w.run >= 3;
    if (shown != w.shown) Log("%s%s %s", w.cls, w.tag, shown ? "shown" : "hidden");
    w.shown = shown;
    return shown;
}
static void CaptureNativeDispatch(std::uintptr_t target,std::uint64_t generation){
    // Called on the game's update thread immediately before 9EB570. These
    // baselines exclude a modal which was already present before this request.
    for(int i=0;i<2;++i){
        gDispatchModalCount[i]=probe::Count(kSlotModalA+i,2);
    }
    gDispatchTarget=target;gDispatchFrame=0;gDispatchGeneration=generation;
}
// 命运轮盘 (render thread, once per frame): a used ticket opens the panel, a new paid spin starts
// the wheel, and the panel's price / runes follow Core. 转动 and the wheel's stop go back to Core.
// 潜在能力 刷新 : Core's view of the native 三选一 dialog for the control (reroll_ui.h); its click goes back to Core.
static ability_reroll_abi::Press gRerollPress=nullptr;
static void PollReroll(){
    namespace R=ability_reroll_abi;
    static R::Poll poll=nullptr;static ULONGLONG retryAt=0;
    if(!poll){
        gCore.rerollFresh=false;
        if(GetTickCount64()<retryAt)return;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return;
        poll=reinterpret_cast<R::Poll>(GetProcAddress(core,R::PollName));
        gRerollPress=reinterpret_cast<R::Press>(GetProcAddress(core,R::PressName));
        if(!poll||!gRerollPress){poll=nullptr;gRerollPress=nullptr;return;}   // an older Core: no control
        Log("ABYSS_REROLL_ABI|ready=1");
    }
    R::View v{};
    gCore.rerollFresh=poll(&v)!=0;
    if(gCore.rerollFresh)gCore.rerollView=v;
    static std::uint32_t lastDialog=0,lastLeft=~0u;static unsigned lines=0;
    if(gCore.rerollFresh&&v.shown&&(v.dialog!=lastDialog||v.left!=lastLeft)&&lines<400){
        lastDialog=v.dialog;lastLeft=v.left;++lines;
        Log("ABYSS_REROLL_SHOWN|dialog=%08X|left=%u|cards=%u|rolls=%u",v.dialog,v.left,v.cards,v.rolls);
    }
}
// the forge menu's 重随已有词条 switch (NightreignTerrainFavor.dll) and 命运武器's pick panel (Core): forge_ui.h.
static forge_switch_abi::Set gForgeSet=nullptr;
static fate_reroll_abi::Pick gFatePick=nullptr;
static void PollForge(){
    static forge_switch_abi::Poll sw=nullptr;static fate_reroll_abi::Poll pick=nullptr;static ULONGLONG retryAt=0;
    if((!sw||!pick)&&GetTickCount64()>=retryAt){
        retryAt=GetTickCount64()+2000;
        const auto get=[](const wchar_t* dll,const char* a,const char* b,FARPROC& x,FARPROC& y){
            const auto m=GetModuleHandleW(dll);if(!m)return false;
            x=GetProcAddress(m,a);y=GetProcAddress(m,b);return x&&y;   // an older one: no control
        };
        FARPROC x=nullptr,y=nullptr;
        if(!sw&&get(L"NightreignTerrainFavor.dll",forge_switch_abi::PollName,forge_switch_abi::SetName,x,y)){
            gForgeSet=reinterpret_cast<forge_switch_abi::Set>(y);sw=reinterpret_cast<forge_switch_abi::Poll>(x);Log("ABYSS_FORGE_SWITCH_ABI|ready=1");}
        if(!pick&&get(L"NightreignRoguelikeCore.dll",fate_reroll_abi::PollName,fate_reroll_abi::PickName,x,y)){
            gFatePick=reinterpret_cast<fate_reroll_abi::Pick>(y);pick=reinterpret_cast<fate_reroll_abi::Poll>(x);Log("ABYSS_FATE_PICK_ABI|ready=1");}
    }
    forge_switch_abi::View s{};const bool was=gCore.forgeFresh;
    gCore.forgeFresh=sw&&sw(&s)!=0;if(gCore.forgeFresh)gCore.forgeView=s;
    if(gCore.forgeFresh&&!was){static unsigned lines=0;if(++lines<=200)Log("ABYSS_FORGE_SWITCH|serial=%u|on=%u|fate=%u",s.serial,s.on,s.fate);}
    fate_reroll_abi::View p{};
    gCore.pickFresh=pick&&pick(&p)!=0;if(gCore.pickFresh)gCore.pickView=p;
}
// After the frame: the switch pressed, an affix picked.
static void ForgeAnswers(){
    std::uint32_t on=0,slot=0;
    if(const std::uint32_t serial=gCore.forge.TakeFlip(on)){
        const std::uint32_t taken=gForgeSet?gForgeSet(serial,on):0;
        if(taken&&gCore.ui.onCue)gCore.ui.onCue(AbyssUiCue::Navigate);
        Log("ABYSS_FORGE_SWITCH_SET|serial=%u|on=%u|taken=%u",serial,on,taken);
    }
    if(const std::uint32_t serial=gCore.pick.TakePick(slot)){
        const std::uint32_t queued=gFatePick?gFatePick(serial,slot):0;
        Log("ABYSS_FATE_PICK|serial=%u|slot=%u|queued=%u",serial,slot,queued);
    }
    gForgeUp=gCore.forge.Up();
    static bool shown=false;
    if(gCore.pick.Owns()!=shown){shown=!shown;Log("ABYSS_FATE_PANEL|open=%u|serial=%u|left=%u|rolls=%u",unsigned(shown),gCore.pickView.serial,gCore.pickView.left,gCore.pickView.rolls);}
}
// 深渊投掷: Core says whether this player hangs on the Tracker's sword, and how many of its presses counted (toss_hint.h).
static void PollToss(){
    namespace T=ally_toss_abi;
    static T::Poll poll=nullptr;static ULONGLONG retryAt=0;
    if(!poll){
        gCore.tossFresh=false;
        if(GetTickCount64()<retryAt)return;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return;
        poll=reinterpret_cast<T::Poll>(GetProcAddress(core,T::PollName));
        if(!poll)return;   // an older Core: no hint
        Log("ABYSS_TOSS_ABI|ready=1");
    }
    T::View v{};
    const bool was=gCore.tossFresh;gCore.tossFresh=poll(&v)!=0;
    if(was!=gCore.tossFresh){static unsigned lines=0;if(++lines<=200)Log("ABYSS_TOSS_HINT|on=%u|pressed=%u/%u",unsigned(gCore.tossFresh),v.pressed,v.most);}
    if(gCore.tossFresh)gCore.tossView=v;
}
static void PollLottery(){
    namespace L=abyss_lottery_abi;
    static L::Poll poll=nullptr;static L::PollV3 poll3=nullptr;static L::Request request=nullptr;static L::Reveal reveal=nullptr;
    static abyss_record_abi::LotteryDirect direct=nullptr;   // 一掷千金; off without it
    static ULONGLONG retryAt=0;static std::uint32_t seenOpen=0,seenSpin=0,nextAsk=0,lastSpin=0;static bool first=true;
    if(!poll){
        if(GetTickCount64()<retryAt)return;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return;
        poll=reinterpret_cast<L::Poll>(GetProcAddress(core,L::PollName));
        request=reinterpret_cast<L::Request>(GetProcAddress(core,L::RequestName));
        reveal=reinterpret_cast<L::Reveal>(GetProcAddress(core,L::RevealName));
        if(!poll||!request||!reveal){poll=nullptr;return;}
        poll3=reinterpret_cast<L::PollV3>(GetProcAddress(core,L::PollV3Name));   // 轮盘券; V2 without it
        direct=reinterpret_cast<abyss_record_abi::LotteryDirect>(GetProcAddress(core,abyss_record_abi::LotteryDirectName));
        gCore.ui.onLotterySpin=[]{
            if(!++nextAsk)++nextAsk;
            request(nextAsk);
            Log("ABYSS_LOTTERY_ASK|id=%u",nextAsk);
            return nextAsk;
        };
        gCore.ui.onLotteryReveal=[](LotteryPrize prize){
            reveal(lastSpin);
            Log("ABYSS_LOTTERY_REVEAL|spin=%u|prize=%u",lastSpin,unsigned(prize));
        };
        // 快速转动 is kept with the player's progress: [Lottery] quick
        gCore.ui.SetLotteryQuick(!gProgressIni.empty()&&GetPrivateProfileIntW(L"Lottery",L"quick",0,gProgressIni.c_str())!=0);
        gCore.ui.onLotteryQuick=[](bool on){
            const bool saved=!gProgressIni.empty()&&WritePrivateProfileStringW(L"Lottery",L"quick",on?L"1":L"0",gProgressIni.c_str())!=FALSE;
            Log("ABYSS_LOTTERY_QUICK|on=%u|saved=%u",unsigned(on),unsigned(saved));
        };
        // the wheel's own sounds, built off the render thread; [Sound] lottery_volume 0..100 (default 45, was 60 before
        // it followed the game's volume), times the game's own volume
        static lottery_sfx::Player sfx;
        gCore.ui.onLotterySfx=[](LotSfx s,float gain,float pitch){sfx.Play(s,gain*LotteryGameVolume(s>=LotSfx::Reveal1),pitch);};
        if(HANDLE h=CreateThread(nullptr,0,[](void*)->DWORD{
            const float volume=float(std::clamp(int(GetPrivateProfileIntW(L"Sound",L"lottery_volume",45,gIni.c_str())),0,100))/100;
            const bool ok=sfx.Init(volume);
            Log("ABYSS_LOTTERY_SFX|ready=%u|volume=%.2f",unsigned(ok),volume);
            return 0;
        },nullptr,0,nullptr))CloseHandle(h);
        Log("ABYSS_LOTTERY_API_READY|%s|panel",poll3?"v3":"v2");
    }
    L::ViewV3 v{};
    if(poll3){if(poll3(&v)!=3)return;}
    else{L::View& b=v;b.size=sizeof(L::View);if(poll(&b)!=2)return;}
    if(first){first=false;seenSpin=v.spin;}   // a spin from before this poll is never replayed
    if(v.open!=seenOpen){
        seenOpen=v.open;
        gCore.ui.OpenLottery();
        Log("ABYSS_LOTTERY_OPEN|open=%u|price=%u|runes=%u|coupon=%u",v.open,v.price,v.runes,v.coupon);
    }
    gCore.ui.SetLotteryView({v.price,v.runes,v.spins,v.answered,v.status,v.free,v.coupon,direct&&gCore.ui.LotteryActive()?direct():0u});
    if(v.spin!=seenSpin){
        seenSpin=v.spin;
        if(v.prize>=std::uint32_t(LotteryPrize::Count)){Log("ABYSS_LOTTERY_BAD_PRIZE|spin=%u|prize=%u|no_wheel",v.spin,v.prize);return;}
        lastSpin=v.spin;
        gCore.ui.StartLottery(LotteryPrize(v.prize),v.seed);
        Log("ABYSS_LOTTERY_WHEEL|spin=%u|prize=%u|seed=%08x|paid=%u",v.spin,v.prize,v.seed,v.paid);
    }
}
// Core's view -> the panel's rows (a row whose name Core's table had no room for is left out)
static int RecordRows(const abyss_record_abi::View& view,RecordRow* rows){
    namespace R=abyss_record_abi;
    int n=0;
    for(std::uint32_t i=0;i<view.rows&&i<R::kRows;++i){
        const R::Row& r=view.row[i];
        if(r.name>=view.names)continue;
        RecordRow& x=rows[n++];
        x.name=view.name[r.name];x.kind=r.kind==R::KindPower?RecordKind::Power:r.kind==R::KindGear?RecordKind::Gear:RecordKind::Item;
        x.tier=r.tier<=3?std::int8_t(r.tier):std::int8_t(-1);x.lost=r.lost!=0;x.day=r.day;x.count=int(r.count);x.sec=int(r.sec);x.item=r.item;x.from=std::uint8_t(r.from);
    }
    return n;
}
// 记录 (render thread, once per frame): Core's list -> the panel's rows. Core is asked only while the panel is up or
// its key was pressed this frame, and the rows are rebuilt only when Core's token moved; otherwise nothing. Null only
// while Core's export is missing (the key then does nothing).
static const RecordBoard* PollRecord(bool wanted){
    namespace R=abyss_record_abi;
    static R::Poll poll=nullptr;static ULONGLONG retryAt=0;
    static R::View view;static RecordRow rows[R::kRows];static RecordBoard board;static std::uint32_t token=0,serial=0;
    if(!poll){
        if(GetTickCount64()<retryAt)return nullptr;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return nullptr;
        poll=reinterpret_cast<R::Poll>(GetProcAddress(core,R::PollName));
        if(!poll)return nullptr;
        Log("ABYSS_RECORD_API_READY|v1|view=%u|key=%s",unsigned(sizeof(R::View)),gRecordKey);
    }
    board.key=gRecordKey;
    if(!wanted)return &board;
    const std::uint32_t now=poll(&view,token);
    if(!now){Log("ABYSS_RECORD_API_SIZE|view=%u|off",unsigned(sizeof(R::View)));poll=nullptr;retryAt=~0ull;return nullptr;}
    if(now==token)return &board;
    token=now;
    const int n=RecordRows(view,rows);
    board.rows=rows;board.count=n;board.serial=view.serial;
    if(view.serial!=serial||gCore.rl.RecordShown()){
        serial=view.serial;
        Log("ABYSS_RECORD_VIEW|serial=%u|version=%u|rows=%u|shown=%d|names=%u",view.serial,view.version,view.rows,n,view.names);
    }
    return &board;
}
// 记录: a teammate's list (遗物 查看's 记录 page on their tab), asked only while that page shows them. One copy per
// teammate (five, the least recently shown goes); rebuilt only when Core's token for them moved. Null = none from them
// (an older Core, not heard yet).
static const RecordBoard* PollRecordPeer(std::uint64_t steam){
    namespace R=abyss_record_abi;
    struct Mate{std::uint64_t steam=0;std::uint32_t token=0;ULONGLONG used=0;R::View view;RecordRow rows[R::kRows];RecordBoard board;};
    static R::PeerPoll poll=nullptr;static ULONGLONG retryAt=0;static Mate mates[5];static std::uint32_t logs=0;
    if(!poll){
        if(GetTickCount64()<retryAt)return nullptr;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return nullptr;
        poll=reinterpret_cast<R::PeerPoll>(GetProcAddress(core,R::PeerPollName));
        if(!poll)return nullptr;
        Log("ABYSS_RECORD_PEER_API_READY|v1|view=%u",unsigned(sizeof(R::View)));
    }
    Mate* m=nullptr;Mate* old=&mates[0];
    for(auto& x:mates){if(x.steam==steam){m=&x;break;}if(x.used<old->used)old=&x;}
    if(!m){m=old;m->steam=steam;m->token=0;m->board=RecordBoard{};}
    m->used=GetTickCount64();
    const std::uint32_t now=poll(steam,&m->view,m->token);
    if(!now){Log("ABYSS_RECORD_PEER_API_SIZE|view=%u|off",unsigned(sizeof(R::View)));poll=nullptr;retryAt=~0ull;return nullptr;}
    if(now==1){m->token=0;return nullptr;}
    if(now!=m->token){
        m->token=now;
        const int n=RecordRows(m->view,m->rows);
        m->board.rows=m->rows;m->board.count=n;m->board.serial=m->view.serial;m->board.key=gRecordKey;
        if(logs++<200)Log("ABYSS_RECORD_PEER_VIEW|steam=%llx|serial=%u|version=%u|rows=%u|shown=%d|names=%u",(unsigned long long)steam,m->view.serial,m->view.version,m->view.rows,n,m->view.names);
    }
    return &m->board;
}
// 记录's names (record_names.h): drawn into one atlas while the panel asks; use the local serif font when installed.
static void RecordNames(){
    static record_names::Atlas atlas;
    if(!gCore.ready)return;
    static const std::vector<std::wstring> fonts={gDir+L"\\fonts\\"};
    std::string what;const size_t before=atlas.Drawn();
    atlas.Frame(gCore.ui,gCore.sprites,gDevice,gQueue,gCore.heap,{float(gBbW),float(gBbH)},fonts,what);
    if(!what.empty())Log("ABYSS_RECORD_NAMES|%s|em=%d|serif=%d|drawn=%zu|ms_per_name=%.3f",what.c_str(),atlas.Em(),atlas.Serif(),atlas.Drawn(),atlas.MsPerName());
    else if(atlas.Drawn()!=before&&(before==0||atlas.Drawn()%50==0))   // the first, then every 50th
        Log("ABYSS_RECORD_NAMES|drawn|em=%d|serif=%d|drawn=%zu|ms_per_name=%.3f",atlas.Em(),atlas.Serif(),atlas.Drawn(),atlas.MsPerName());
}
// 任务 (render thread, once per frame): Core's quest state -> the tracker lines and the list. Names, rules and
// rewards are fixed here; counts, stages paid and goals come from Core. While no quest is held the board is empty
// (count 0), so the lines and notices of the last expedition clear; null only while Core's export is missing.
static const QuestBoard* PollQuests(bool atHub){
    namespace Q=abyss_quest_abi;
    static Q::Poll poll=nullptr;static ULONGLONG retryAt=0;
    static std::uint32_t seenHeld=0,seenDone[Q::QuestCount]{},seenFails=0;
    static QuestView views[Q::QuestCount];static QuestBoard board;
    if(!poll){
        if(GetTickCount64()<retryAt)return nullptr;
        retryAt=GetTickCount64()+2000;
        const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
        if(!core)return nullptr;
        poll=reinterpret_cast<Q::Poll>(GetProcAddress(core,Q::PollName));
        if(!poll)return nullptr;
        Log("ABYSS_QUEST_API_READY|v11|view=%u|list_key=%s|always=%u",unsigned(sizeof(Q::View)),gQuestKey,unsigned(gQuestAlways));
    }
    Q::View v{};
    if(poll(&v)!=1)return nullptr;
    bool moved=v.held!=seenHeld||v.fails[Q::Thin]!=seenFails;for(std::uint32_t q=0;q<Q::QuestCount;++q)moved|=v.done[q]!=seenDone[q];
    if(moved){
        Log("ABYSS_QUEST_VIEW|held=%x|counts=%u,%u,%u,%u,%u|done=%u,%u,%u,%u,%u|level=%u|dropped=%x|relic=%u,%u,%u,%u,%u,%u|relic_done=%u,%u,%u,%u,%u,%u",
            v.held,v.count[0],v.count[1],v.count[2],v.count[3],v.count[4],v.done[0],v.done[1],v.done[2],v.done[3],v.done[4],v.level,v.dropped[0],
            v.count[5],v.count[6],v.count[7],v.count[8],v.count[9],v.count[10],v.done[5],v.done[6],v.done[7],v.done[8],v.done[9],v.done[10]);
        if(v.held&(1u<<Q::Thin))Log("ABYSS_QUEST_THIN|bank=%u|nights=%u|fails=%u|lost=%u|paid=%u|risk=%u",
            v.count[Q::Thin],v.done[Q::Thin],v.fails[Q::Thin],v.lost[Q::Thin],v.paid[Q::Thin],v.risk[Q::Thin]);
        if(v.held&(1u<<Q::Merchant))Log("ABYSS_QUEST_MERCHANT|runes=%u|done=%u|goals=%u,%u,%u,%u,%u",v.count[Q::Merchant],v.done[Q::Merchant],v.goal[Q::Merchant][0],v.goal[Q::Merchant][1],v.goal[Q::Merchant][2],v.goal[Q::Merchant][3],v.goal[Q::Merchant][4]);
        if(v.held&(1u<<Q::Jiahao))Log("ABYSS_QUEST_JIAHAO|parries=%u|done=%u",v.count[Q::Jiahao],v.done[Q::Jiahao]);
        if(v.held&(1u<<Q::Perfumer))Log("ABYSS_QUEST_PERFUMER|uses=%u|done=%u|goals=%u,%u,%u",v.count[Q::Perfumer],v.done[Q::Perfumer],v.goal[Q::Perfumer][0],v.goal[Q::Perfumer][1],v.goal[Q::Perfumer][2]);
        if(v.held&(1u<<Q::Witch))Log("ABYSS_QUEST_WITCH|stacks=%u|done=%u",v.count[Q::Witch],v.done[Q::Witch]);
        if(v.held&(1u<<Q::Fate))Log("ABYSS_QUEST_FATE|weapon=%u|seconds=%u|done=%u|quality=%u|state=%u",v.fails[Q::Fate],v.count[Q::Fate],v.done[Q::Fate],v.paid[Q::Fate],v.lost[Q::Fate]);
        seenHeld=v.held;seenFails=v.fails[Q::Thin];for(std::uint32_t q=0;q<Q::QuestCount;++q)seenDone[q]=v.done[q];
    }
    int n=0;
    for(std::uint32_t q=0;q<Q::QuestCount;++q){
        if(!(v.held&(1u<<q))||(Q::Retired>>q&1u))continue;
        QuestView& x=views[n++];x=QuestView{};
        x.id=q+1;x.count=int(v.count[q]);x.done=int(v.done[q]);x.fails=int(v.fails[q]);x.lost=int(v.lost[q]);x.paid=int(v.paid[q]);
        static_assert(Q::MaxTiers<=std::uint32_t(kQuestMaxTiers),"QuestView holds every stage Core reports");
        for(std::uint32_t t=0;t<Q::MaxTiers&&v.goal[q][t];++t){
            x.tier[t].goal=int(v.goal[q][t]);x.tiers=int(t+1);x.tier[t].dropped=(v.dropped[q]>>t)&1u;
        }
        if(q==0){
            x.name="锻造之路";x.measure="击败敌人";x.rule="击败敌人，按数量获得锻造石";
            static const char* const r[3]={"锻造石【1】","锻造石【2】","古龙岩锻造石"};
            for(int t=0;t<x.tiers&&t<3;++t){x.tier[t].reward=r[t];x.tier[t].look=QuestLook::Item;}
        }else if(q==Q::Thin){
            // 如履薄冰, the 核心遗物's bank of orbs. Core banks one per
            // level and 强敌, pays the bank when the night boss falls; a death takes risk orbs of it and the quest goes on.
            //risk = the orbs a death would take now, no tag when nothing.
            static char tag[32];
            if(v.risk[q])sprintf_s(tag,"倒地失去 %u",v.risk[q]);else tag[0]=0;
            x.name="如履薄冰";x.measure="积攒";x.rule="升级或击败恐怖强敌时积攒，击败夜晚首领后获得";
            x.tag=tag;x.tagCost=true;x.bank=true;
            //  night: each banked one pays a 潜在能力 or a weapon
            for(int t=0;t<x.tiers;++t){x.tier[t].reward="潜在能力或装备";x.tier[t].look=QuestLook::Purple;}
        }else if(q==Q::Merchant){
            // v7: 流浪商人, count =
            // the runes weapon sales brought in this run (the merchant's sale menu and the ground); the stages are Core's goals,
            // the % Core's kMerchantPct (RelicItems.inc).
            //  tune: five stages (+125 / +150 % at 120000 / 170000).
            //every stage doubled, Core kMerchantPct 60/100/200/250/300.
            //Core goals 40000/70000/110000/160000/220000, kMerchantPct 50/100/175/225/275.
            static const char* const r[5]={"武器卖价 +50%","武器卖价 +100%","武器卖价 +175%","武器卖价 +225%","武器卖价 +275%"};
            static const char* const b[5]={"卖价 +50%","卖价 +100%","卖价 +175%","卖价 +225%","卖价 +275%"};
            x.name="流浪商人";x.measure="累计卖出";x.rule="全队累计卖出越多，武器卖价越高";   //  全队均分: the whole sale counts, not one share;  the room's progress
            x.tag=x.done>0?r[std::clamp(x.done,1,5)-1]:"";
            for(int t=0;t<x.tiers&&t<5;++t){x.tier[t].reward=r[t];x.tier[t].brief=b[t];x.tier[t].look=QuestLook::Boost;}
        }else if(q==Q::Perfumer){
            // v8 (潜在能力 任务：调香师的赐福): count = consumables used this run (kept ones too); the stages are Core's
            // goals (AbilityBatch10.inc kPerfumerGoals), the chances its kPerfumerPct.
            static const char* const r[3]={"不消耗机率 35%","不消耗机率 50%","不消耗机率 65%"};
            static const char* const b[3]={"机率 35%","机率 50%","机率 65%"};
            x.name="调香师之路";x.measure="使用消耗道具";x.rule="使用消耗道具，按次数提高不消耗数量的机率";
            x.tag=x.done>0?r[std::clamp(x.done,1,3)-1]:"不消耗机率 20%";
            for(int t=0;t<x.tiers&&t<3;++t){x.tier[t].reward=r[t];x.tier[t].brief=b[t];x.tier[t].look=QuestLook::Boost;}
        }else if(q==Q::Jiahao){
            // v9 (潜在能力 任务：嘉豪之路): count = parries
            // while the card is held; each stage drops one weapon at the player's feet (Core QuestSystem.h jiahao).
            //count = 豪意值 (rescues, parries + teammates in view, air ults).
            static const char* const r[4]={"嘉豪的小圆盾","诺克斯仪式匕首","阿史米之刃","黑月大剑"};
            static const char* const b[4]={"小圆盾","仪式匕首","阿史米之刃","黑月大剑"};
            static const QuestLook look[4]={QuestLook::Gold,QuestLook::Purple,QuestLook::Purple,QuestLook::Gold};
            x.name="嘉豪之路";x.measure="豪意值";x.rule="救援、弹反、空中施放绝招，按豪意值获得武器";
            for(int t=0;t<x.tiers&&t<4;++t){x.tier[t].reward=r[t];x.tier[t].brief=b[t];x.tier[t].look=look[t];}
        }else if(q==Q::Witch){
            // v10 (【隐士】任务：魔女之路): 0-buff stack counter 0..500, +0.1% additive per stack on Sorceries/Incantations/Cocktails.
            //  (Core kWitchPermillePerStack 3, kWitchMaxStacks 200, goals 40..200): +0.3% per stack, 200 stacks = +60%.
            static char tag[40];
            const unsigned pct10=std::min<unsigned>(v.count[q],200u)*3u;
            sprintf_s(tag,"当前威力 +%u.%u%%",pct10/10u,pct10%10u);
            static const char* const r[5]={"魔法、祷告威力 +12%","魔法、祷告威力 +24%","魔法、祷告威力 +36%","魔法、祷告威力 +48%","魔法、祷告威力 +60%"};
            static const char* const b[5]={"威力 +12%","威力 +24%","威力 +36%","威力 +48%","威力 +60%"};
            x.name="魔女之路";x.measure="收集属性痕";x.rule="收集属性痕，每层提升魔法、祷告威力 +0.3%（至多200层）";
            x.tag=tag;
            for(int t=0;t<x.tiers&&t<5;++t){x.tier[t].reward=r[t];x.tier[t].brief=b[t];x.tier[t].look=QuestLook::Boost;}
        }else if(q==Q::Fate){
            // the forged weapon in hand; every stage raises it one quality, the last one is gold (Core FateWeapon.h).
            FillFateQuest(x,v.lost[q]==Q::FateUnforged,v.lost[q]==Q::FateAway,v.lost[q]==Q::FateLost,
                v.risk[q],atHub);   // risk: rerolls waiting
        }else if(q>=Q::RelicFirst){
            // the 据点 lines and 升级补给. Core counts the layers /
            // the level; reaching a stage pays nothing more than the line already does.
            static const char* const kName[6]={"据点讨伐","大教堂与锻造村","营地与沼泽","要塞与遗迹","魔法师塔与寺院","定时补给"};
            static const char* const kRule[5]={"击败据点强敌，每层攻击力 +1.5%",
                "击败大教堂、锻造村的强敌，每层血量上限 +5%、受到的伤害 -5%",
                "击败大型营地、沼泽的强敌，每层感应 +4、异常状态抵抗力 +30",
                "击败要塞、遗迹的强敌，每层精力上限 +7.5%、强韧度 +10%",
                "解开魔法师塔、寺院的机关，每层专注值上限 +18%、获得的卢恩 +5.5%"};
            const std::uint32_t k=q-Q::RelicFirst;
            x.name=kName[k];x.compact=true;
            if(k<5){
                x.measure="层数";x.rule=kRule[k];
                for(int t=0;t<x.tiers;++t){x.tier[t].reward="层数已满";x.tier[t].look=QuestLook::Boost;}
            }else{
                // 定时补给, goals = seconds of the run (Core RelicItems.inc), every grant the same gap;
                // no last grant, the goals are the grants so far and the next one (the last 29 of them)
                static char rule[64];
                const int gap=x.tiers>=2?x.tier[1].goal-x.tier[0].goal:x.tiers>=1?x.tier[0].goal:0;
                sprintf_s(rule,"每 %d 分钟获得出击时持有的道具",gap/60);
                x.measure="时间";x.rule=rule;x.clock=true;
                for(int t=0;t<x.tiers;++t){x.tier[t].reward="出击道具";x.tier[t].brief="补给";x.tier[t].look=QuestLook::Item;}
            }
        }else{
            x.name="大器晚成";x.measure="等级";x.rule="每次升级时获得潜在能力";
            x.cost="接取后获取的卢恩减少";x.tag="获取的卢恩减少";x.tagCost=true;x.level=true;
            // every level pays a 永夜 level-up orb; at Lv 12 one choice is purple, at Lv 15 one is gold
            // (Core QuestPolicy Lots, from make_prepare.py of)
            for(int t=0;t<x.tiers;++t){
                QuestTierView& s=x.tier[t];
                if(s.goal==12){s.reward="潜在能力（含紫色）";s.brief="含紫色";s.look=QuestLook::Purple;}
                else if(s.goal==15){s.reward="潜在能力（含金色）";s.brief="含金色";s.look=QuestLook::Gold;}
                else{s.reward="潜在能力";s.brief="潜在能力";s.look=QuestLook::Blue;}
            }
        }
    }
    board.quests=views;board.count=n;board.key=gQuestKey;board.pad=false;board.always=gQuestAlways;
    // No damage meter box or results flag is exported yet: nothing to keep clear of, never held.
    board.avoidL=board.avoidT=board.avoidR=board.avoidB=0;board.hold=false;
    return pack_bridge::Append(board);
}
static bool NativeBackendReceipt(SortieState& st){
    const auto generation=gDispatchGeneration.load(std::memory_order_acquire);
    const auto& native=abyss_departure::runtime;
    const auto phase=native.phase.load(std::memory_order_acquire);
    if(!generation||generation==gBackendReleasedGeneration||!gCommitted||gClient||
       generation!=gCommitSerial||generation!=native.serial.load()||
       gDispatchTarget.load()!=native.dialog.load()||!native.confirmCalls.load()||
       phase!=abyss_departure::Phase::Submitted)return false;
    // Stamp the first render observation, never read the render frame counter
    // on the native update thread. HeroSelect must be active after this stamp.
    if(!gDispatchFrame.load())gDispatchFrame=gFrameNo;
    bool interactive=false;
    for(int i=0;i<2&&!interactive;++i){
        const int slot=kSlotModalA+i;
        const auto* object=probe::LastThis(slot);
        std::uintptr_t vtable=0;
        // A native dialog may reuse an object address. Its identified vtable
        // and a fresh instrumented callback after this dispatch are the receipt.
        interactive=gModalVtables[i]&&object&&
          probe::Count(slot,2)>gDispatchModalCount[i].load()&&
          abyss_menu::ReadProcess(nullptr,reinterpret_cast<std::uintptr_t>(object),&vtable,sizeof vtable)&&
          vtable==reinterpret_cast<std::uintptr_t>(gModalVtables[i]);
    }
    if(!interactive){
        interactive=ScreenShown(gHeroSelect)&&
          gHeroSelect.lastFrame>gDispatchFrame.load(std::memory_order_acquire);
    }
    if(!interactive)return false;
    st.nativeBackendOwnsControls=true;st.nativeBackendGeneration=generation;
    return true;
}

static void InstallRatePageWatch() {
    int cnt = 0;
    void** vt = probe::FindVtable(".?AVRewardChaosRateDialog@CS@@", &cnt);
    bool ok = vt && cnt > 0 && probe::Instrument(kSlotRatePage, vt, cnt);
    Log("result progress page watch: vtable %p entries %d -> %s", vt, cnt, ok ? "ok" : "unavailable");
}

static bool RatePageShown() {
    static uint64_t last = 0, seen = 0;
    uint64_t sum = 0;
    for (int i = 0; i < probe::Entries(kSlotRatePage); ++i) sum += probe::Count(kSlotRatePage, i);
    if (sum != last) { last = sum; seen = gFrameNo; }
    return seen && gFrameNo - seen <= 8;
}

// ------------------------------------------------------------------ arming an abyss expedition
// Arm on oath confirmation while 深夜 is selected, before native matchmaking
// draws the map challenge. Restore on another selection or the next menu opening.
static ParamPatcher gPatcher;
// 罪人 curses for the debug runtime's invasion: bits 0..1 仇家上门, 2..3 罪人深造,
// 4..5 罪人强韧, 6..7 罪人狂暴, bit 8 = no teammates, bit 9 = a team (the Core shares the sinners with teammates),
// 10..11 罪人坚甲, 12..13 罪人结伴, 14..15 罪人打过疫苗;: bits 0..1 = 仇家上门 + 连夜追杀 (its old 重); 0 unless a 深渊 run's parameters are applied. Refreshed on the present thread.
static std::atomic<std::uint32_t> gSinnerTiers{0};
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_ShenyuanSinnerV1(){return gSinnerTiers.load(std::memory_order_acquire);}
// 战绩里的本局模式和难度：伤害统计在出征地图里每秒读一次。
// 和遗物结算同一处算（RunModeRecord，present 线程）：深渊 = 这局的诅咒（成员也是房主那份），永夜 = 这局的夜咒层数，
// 深夜 = 房主／自己选的深度，其余 = 普通。bits 0..3 模式（1 普通 2 深夜 3 永夜 4 深渊），8..15 等级（深渊含手动强度，
// 普通 0），bit 16 勇敢举动；0 = 还不知道（永夜已定、这局还没开始）。
static std::atomic<std::uint32_t> gRunMode{0};
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RunModeV1(){return gRunMode.load(std::memory_order_acquire);}
//  遗物 设置 结算动画（[Relic] settle_anim，默认关）：开 = 0、关 = 1。衣柜开拍前问这个（settle_abi.h kSettleModeName），非 0 不拍。
static std::atomic<int> gSettleMode{1};
extern "C" __declspec(dllexport) int __cdecl EldenNR_SettleModeV1(){return gSettleMode.load(std::memory_order_acquire);}
#include "power_record.h"
#include "curse_record.h"   //  战绩: this run's 深渊 curses (EldenNR_RunCursesV1), noted beside gRunMode
inline std::uint32_t RunModeRecord(unsigned kind,int level,bool brave){
    return kind?(kind&15u)|(std::uint32_t(std::clamp(level,0,255))<<8)|(brave?1u<<16:0u):0u;
}
// The room for the Core's 罪人联机 (its own P2P channel 19824): role 1 solo / 2 host / 3 client, owner, self, members.
struct SinnerPartyV1 {std::uint32_t size,role;std::uint64_t lobby,owner,self;std::uint64_t members[6];std::uint32_t count,pad;};
static_assert(sizeof(SinnerPartyV1)==88);
static std::mutex gSinnerPartyLock;static SinnerPartyV1 gSinnerParty{};
extern "C" __declspec(dllexport) int __cdecl EldenNR_ShenyuanSinnerPartyV1(void* out,std::uint32_t size){
    if(!out||size<sizeof(SinnerPartyV1))return 0;
    std::lock_guard<std::mutex> lock(gSinnerPartyLock);std::memcpy(out,&gSinnerParty,sizeof gSinnerParty);return gSinnerParty.count?1:0;
}
static void PublishSinner(const abyss_curse::Spec& c,const abyss_coop::Party& party){
    const auto role=party.GetRole();const bool team=role==abyss_coop::Role::Host||role==abyss_coop::Role::Client;
    const std::uint32_t v=c.on&&gPatcher.Applied()?std::uint32_t((c.Tier(abyss_curse::Feud)+c.Tier(abyss_curse::FeudNight))|c.Tier(abyss_curse::Training)<<2|c.Tier(abyss_curse::Hardened)<<4|c.Tier(abyss_curse::Berserk)<<6|
        c.Tier(abyss_curse::Armored)<<10|c.Tier(abyss_curse::Company)<<12|c.Tier(abyss_curse::Vaccine)<<14|(team?0x200:0x100)):0u;
    if(gSinnerTiers.exchange(v,std::memory_order_acq_rel)!=v)Log("ABYSS_SINNER_PUBLISH|feud=%u|training=%u|hardened=%u|berserk=%u|armored=%u|pack=%u|vaccine=%u|solo=%u|team=%u|role=%s",v&3,v>>2&3,v>>4&3,v>>6&3,v>>10&3,v>>12&3,v>>14&3,v>>8&1,v>>9&1,abyss_coop::RoleName(role));
    SinnerPartyV1 p{};p.size=sizeof p;
    if(party.Valid()){p.role=std::uint32_t(role);p.lobby=party.lobby;p.owner=party.owner;p.self=party.self;p.count=std::uint32_t(party.count);for(int i=0;i<party.count&&i<6;++i)p.members[i]=party.members[i];}
    std::lock_guard<std::mutex> lock(gSinnerPartyLock);gSinnerParty=p;
}
static bool BeforeNativeRollFromNative(std::uintptr_t target,std::uint64_t generation){
    const auto intent=ReadEncounterCommit(); // never hold the snapshot mutex over Core or PARAM calls
    const auto& native=abyss_departure::runtime;
    const auto current=[&]{return native.phase.load(std::memory_order_acquire)==abyss_departure::Phase::Executing&&
        native.serial.load(std::memory_order_acquire)==generation&&native.dialog.load(std::memory_order_acquire)==target&&
        gHostSessionToken.load(std::memory_order_acquire)==intent.token;};
    const auto party=abyss_coop::runtime.Read();
    const bool owner=intent.valid&&intent.token&&intent.generation==generation&&target&&current()&&
        party.party.GetRole()!=abyss_coop::Role::Client&&LocalAuthority()&&NativeSessionPermission();
    bool ok=false;
    if(owner)ok=gPatcher.BeforeNativeRoll(intent.layers,false);
    const auto red=abyss_red_spawn::Inspect(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
    const auto report=gPatcher.Report();
    Log("ABYSS_ENCOUNTER_BEFORE_DISPATCH|generation=%llu|token=%u|target=%p|owner=%u|replay_ok=%u|layer6=%d|layer7=%d|native_mode_known=%u|native_mode=%d|result_sampling_not_observed=1|report=%s",
        static_cast<unsigned long long>(generation),intent.token,reinterpret_cast<void*>(target),unsigned(owner),unsigned(ok),
        int(intent.layers[6]),int(intent.layers[7]),unsigned(red.valid),red.valid?int(red.mode):-1,report.c_str());
    if(ok&&!current()){
        if(ReadEncounterCommit().generation==generation)gPatcher.Restore();
        return false;
    }
    return ok;
}
// World generation (abyss_world_generation.h, game thread): a player coming back into a running
// 永夜 expedition generates that world on its own game before its room poll re-arms the run.
// When RevenantFix's A/B proves the world is this run's, the run's PARAM transaction is put in
// place before the native setup draws red-skin enemies (third LAN test: the rejoiner's
// parameters came back ~4 s after its world was generated; it rolled vanilla red-skin counts).
// The poll paths that would only suspend these parameters leave them while the room poll
// catches up (WorldGenerationHold), bounded by kWorldGenerationKeepMs.
static std::atomic<bool> gWorldGenerationLater{false};
static std::atomic<std::uint32_t> gWorldGenerationToken{0};
static std::atomic<ULONGLONG> gWorldGenerationAt{0};
static constexpr ULONGLONG kWorldGenerationKeepMs=20000;
// Entering the game: the expedition matchmaking mode starts as 单人 (abyss_solo_matching.h). The
// first Roundtable world of the process; with a room the game itself switches it back to 多人.
static void SoloMatchingOnEntry(){
    static bool done=false;if(done)return;done=true;
    if(!gSeamlessLoaded()){Log("ABYSS_SOLO_MATCHING_DEFAULT|result=skipped|seamless=0");return;}
    int was=-1;const auto result=abyss_solo_matching::Apply(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)),was);
    Log("ABYSS_SOLO_MATCHING_DEFAULT|result=%s|was=%d|seamless=1",abyss_solo_matching::Name(result),was);
}
#include "abyss_lord_guard.inc"
static void PrepareWorldGeneration(std::uint32_t map){
    abyss_lord_guard::Note(false,{});
    gLoading.WorldGeneration(map);
    if(map==abyss_world_generation::RoundtableMap){SoloMatchingOnEntry();return;}
    const auto red=abyss_red_spawn::Inspect(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
    abyss_coop::Packet run;bool liveRoom=false;
    abyss_coop::WorldLord lord{};
    const bool candidate=abyss_coop::runtime.WorldGenerationCandidate(run,liveRoom,&lord);
    abyss_reconnect::Snapshot t{};
    const bool bridged=candidate&&abyss_coop::runtime.TransportNow(t);
    const auto proof=bridged?abyss_coop::WorldGenerationProof(run,liveRoom,t):abyss_coop::WorldProof::None;
    abyss_lord_follow::AtWorld(map,run,proof,t,lord,Log);
    RepairMissingLord("world_unset",map);
    // world: the owner and the members who are setting out are no candidates yet (still Departing), and their strength moves too.
    std::string detail;
    const auto result=gPatcher.PrepareWorld(proof!=abyss_coop::WorldProof::None,run.layers,run.curse,gWorldGenerationLater.load(),1500,detail);
    const bool before=result==ParamPatcher::NativeApply::Already;
    const char* action="refused";
    switch(result){
    case ParamPatcher::NativeApply::Already:action="already_applied";break;
    case ParamPatcher::NativeApply::Unproven:action="no_proven_run";break;
    case ParamPatcher::NativeApply::Applied:action="applied";gWorldGenerationAt=GetTickCount64();gWorldGenerationToken=run.token;break;
    case ParamPatcher::NativeApply::Busy:action="busy";break;
    default:break;
    }
    std::array<std::uint16_t,5> quota{};const bool read=gPatcher.MutationQuota(1000,quota,50);
    Log("ABYSS_WORLD_GENERATION|map=%08X|native_mode=%d|candidate=%u|run=%llu|token=%u|Lv=%d|red_layer=%d|later=%u|proof=%s|live_room=%u|native_live=%u|master_match=%u|expedition_match=%u|params_before=%u|action=%s|params=%u|row1000_quota=%u,%u,%u,%u,%u|quota_read=%u|report=%s",
        map,red.valid?int(red.mode):-1,unsigned(candidate),candidate?run.run:0ull,candidate?run.token:0u,candidate?abyss::DifficultyLevel(run.layers):0,candidate?int(run.layers[6]):0,
        unsigned(gWorldGenerationLater.load()),abyss_coop::WorldProofName(proof),unsigned(liveRoom),unsigned(t.nativeLive!=0),
        unsigned(t.master&&t.master==run.master),unsigned(t.expedition&&t.expedition==run.expedition),unsigned(before),action,unsigned(gPatcher.Applied()),
        unsigned(quota[0]),unsigned(quota[1]),unsigned(quota[2]),unsigned(quota[3]),unsigned(quota[4]),unsigned(read),
        detail.empty()?"-":detail.c_str());
}
static bool WorldGenerationHold(ULONGLONG now){
    const auto token=gWorldGenerationToken.load();if(!token)return false;
    const auto at=gWorldGenerationAt.load();abyss_coop::Packet run;bool liveRoom=false;
    if(now<at||now-at>kWorldGenerationKeepMs||!abyss_coop::runtime.WorldGenerationCandidate(run,liveRoom)||run.token!=token){
        Log("ABYSS_WORLD_GENERATION_HOLD|edge=released|token=%u|held_ms=%llu|candidate_token=%u",token,now>=at?now-at:0ull,run.token);
        gWorldGenerationToken=0;return false;
    }
    return true;
}
static abyss::Layers gArmedLayers{};


static DWORD WINAPI LocateThread(LPVOID) {
    // Stay available when map transitions retire a PARAM allocation. Restore
    // invalidates its address rather than writing into a reused heap block.
    // a teammate's co-op poll kicks every frame while the tables are missing (a stale regulation
    // never matches), so a failed scan rests at least 3 s (twice its own length) before the next, kicked or not.
    // with the game's own table pointers a look costs next to nothing, so it looks every second, also for tables that
    // moved while a run is on.
    ULONGLONG restUntil = 0;
    const bool native = ParamPatcher::NativeUsable();
    std::string logged;
    for (int attempt = 0; ; ++attempt) {
        WaitForSingleObject(gLocateKick, native ? 1000 : attempt ? 10000 : 3000);
        if (native && gPatcher.FollowMoved()) Log("%s", gPatcher.Report().c_str());
        if (gPatcher.Located()) continue;
        if (const ULONGLONG now = GetTickCount64(); now < restUntil) {
            Sleep(DWORD(restUntil - now));
            if (gPatcher.Located()) continue;
        }
        const ULONGLONG t0 = GetTickCount64();
        const bool ok = gPatcher.Locate();
        const ULONGLONG took = GetTickCount64() - t0;
        restUntil = ok ? 0 : GetTickCount64() + (native ? 1000ull : (std::max)(3000ull, 2 * took));
        const std::string report = gPatcher.Report();
        if (!native || ok || report != logged) Log("%s in %llu ms", report.c_str(), took);   // a wait of minutes is one line
        logged = report;
    }
    return 0;
}

// ------------------------------------------------------------------ expedition lifecycle
// An expedition counts as running from departure until the native result screen appears
// (CS::ResultSummaryViewParts / ResultTrackViewParts get any virtual call), which also disarms the
// patches so the hub (and its shop prices) are back to normal right away.
enum { kSlotResultSummary = 8, kSlotResultTrack = 9 };
static const char* kResultClasses[] = {".?AVResultSummaryViewParts@CS@@", ".?AVResultTrackViewParts@CS@@"};
static std::atomic<bool> gRunActive{false};

static void InstallResultWatch() {
    for (int i = 0; i < 2; ++i) {
        int cnt = 0;
        void** vt = probe::FindVtable(kResultClasses[i], &cnt);
        bool ok = vt && cnt > 0 && probe::Instrument(kSlotResultSummary + i, vt, cnt);
        Log("result watch %s: %s", kResultClasses[i], ok ? "ok" : "unavailable");
    }
}

static std::atomic<ULONGLONG> gResultSeenAt{0};   // the native result screen was last seen working (遗物: 获得的遗物 shows there)
static bool ResultScreenSeen() {
    static bool primed = false;
    static uint64_t last = 0;
    uint64_t sum = 0;
    for (int slot = kSlotResultSummary; slot <= kSlotResultTrack; ++slot)
        for (int i = 0; i < probe::Entries(slot); ++i) sum += probe::Count(slot, i);
    bool seen = primed && sum != last;
    primed = true;
    last = sum;
    if (seen) gResultSeenAt = GetTickCount64();
    return seen;
}

// ------------------------------------------------------------------ 深渊积分 (points)
// Progress comes from the game's own expedition flags, read through the EMEVD beacon (event_flags.h):
//   7500 day 1, 7505 day 2, 7510 day 3 (nightlord battle), 7512 nightlord defeated, 7516 expedition failed.
// A run is settled at the result screen; one still pending at launch (game closed mid-run) counts as a
// defeat at the last known stage. Each mode keeps its own points: abyss_walk.ini [Rank] (漫步深渊) and
// [RankAscetic] (深渊苦行).
#include "abyss_runtime.inc"
// Core's health export only reads atomics, so the UI thread may ask it directly. The pointer is
// resolved by the runtime poll; before that the commit keeps its old path.
static std::uint32_t CoreInstallHealth(){const auto health=gRewardHealthApi;return health?health():0;}

static DWORD WINAPI FlagThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    bool was = false;
    std::string lastReport;
    for (;;) {
        bool ready = gFlags.Update();
        std::string report = gFlags.Report();
        if (ready != was || report != lastReport) {
            Log("%s", report.c_str());
            was = ready;
            lastReport = std::move(report);
        }
        Sleep(100);
    }
}

// Native departure: no SendInput, keys, or input timing guesses.
static struct {int phase=0;ULONGLONG t=0;int tries=0;ULONGLONG tLocate=0;} gAuto;
static int gAutoResult=0;
static ULONGLONG gAutoResultAt=0;
static abyss::DepartureHandoff gDepartureHandoff;
static uint64_t gDepartureBeginFrame=0;
// Party veil: plays once everyone is ready (the native party moves to its expedition
// lobby) and holds until HeroSelect; the arrival veil is then skipped for that token.
static bool gPartyVeilHold=false;
static std::uint32_t gPartyVeilToken=0;
static ULONGLONG gPartyVeilAt=0;
static uint64_t gPartyVeilFrame=0;
static bool PlayerBackRecent(){const auto at=gLastBackAt.load();return at&&GetTickCount64()-at<2000;}
static void AutoAbort(const char* why,bool playerLeft=false){
    abyss_departure::runtime.Cancel();gAutoStartReq=false;
    RestoreAbyss(why,!gClient);gRun={};gRunActive=false;gLastRunAbyss=false;SaveRank(false);
    gDepartureHandoff.Reset();gAuto.phase=0;gAutoResult=playerLeft?0:3;gAutoResultAt=GetTickCount64();
    if(gCore.ready){
        if(playerLeft){gCore.ui.DepartureLeft();gCore.ui.curse={};}
        else if(gCore.ui.curse.on){gCore.ui.CurseDepartureFailed();gCore.sy.client=false;gCore.sy.Open();gCore.sy.Notice(why);gUiVisible=true;abyss_entry::runtime.uiOwnsInput=true;}
        else{gCore.ui.DepartureFailed(why);gUiVisible=true;abyss_entry::runtime.uiOwnsInput=true;}
    }
    Log("ABYSS_NATIVE_DEPARTURE_ABORT|reason=%s|native_state=%d|native_allowed=%d|error=%d|pid=%lu|visible_error=%u|manual_retry=1|synthetic_input=0",why,abyss_departure::runtime.nativeState.load(),abyss_departure::runtime.nativeAllowed.load(),int(abyss_departure::runtime.error.load()),GetCurrentProcessId(),unsigned(!playerLeft));
}
//「房主或队伍有变化」 only where a party really is involved; a solo player gets a plain retry.
static std::string DepartureErrorText(abyss_departure::Error error){
    const auto coop=abyss_coop::runtime.Read();
    const bool party=coop.party.Valid()&&coop.party.count>1;
    if(error==abyss_departure::Error::PeersUnready&&coop.buildMismatch)
        return std::string("你和队友的版本不一样（你：")+abyss_coop::LocalBuildId+"，队友："+coop.peerBuild+"），请装成同一版本再试。";
    if(error==abyss_departure::Error::PeersUnready&&!party)return "房间信息还没同步好，这次没有出发，请再试一次。";
    if(error==abyss_departure::Error::AuthorityLost){
        if(coop.party.GetRole()==abyss_coop::Role::Client)return "你不是房主，请等房主出击，大家会一起出发。";
        if(!party)return abyss_departure::Message(abyss_departure::Error::Timeout);
    }
    return abyss_departure::Message(error,gCommitCurse.on);
}
static bool ResetAbortedProvisionalFromUi(){
    if(!gRun.active)return true;
    // An accepted native callback can be followed by a user cancellation in
    // HeroSelect. Only a new, genuine own-UI entry in the known hub retires that
    // provisional run. Unknown loading state and live expeditions cannot.
    const bool hub=gFlags.Ready()&&LocalAuthority()&&gFlags.Get(abyss::kHubFlag)==1&&
        gFlags.Get(abyss::kDay1Flag)==0&&gFlags.Get(abyss::kDay2Flag)==0&&gFlags.Get(abyss::kDay3Flag)==0;
    if(gRun.confirmed||!hub||!(gCore.ui.Visible()||gCore.sy.Visible())||!abyss_departure::runtime.UiOriginMatches(gSettingsDialog))return false;
    const auto previous=gHostSessionToken.load();
    RunSettle(false);RestoreAbyss("explicit own entry after cancelled native selection",true);
    gRun={};gRunActive=false;gLastRunAbyss=false;gDepartureHandoff.Reset();gAuto.phase=0;gAutoResult=0;
    Log("ABYSS_PROVISIONAL_REENTRY_RESET|previous_token=%u|known_hub=1|new_own_ui_origin=1|points_not_awarded=1",previous);
    return true;
}
static void AutoStarted(){
    gDepartureHandoff.Submitted(GetTickCount64());gAuto.phase=0;
    gAutoResult=2;gAutoResultAt=GetTickCount64();
    Log("ABYSS_NATIVE_DEPARTURE_SUBMITTED|request=%llu|token=%u|ID=100|depth=5|entry=009EB570|accepted_not_called_by_adapter=1|native_update_thread=%lu|synthetic_input=0|day_one_not_yet_asserted",static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load(),abyss_departure::runtime.executionThread.load());
    bool mode=false;abyss::Layers imported{};const bool read=gFlags.ReadNetwork(mode,imported);
    std::string values;for(size_t i=0;i<abyss::kOptionCount;++i){if(i)values+=',';values+=std::to_string(int(imported[i]));}
    Log("ABYSS_NATIVE_SUBMISSION_PARAMS|request=%llu|report=%s|host_import_read=%u|host_import_mode=%u|host_layers=%s",static_cast<unsigned long long>(gCommitSerial),gPatcher.Report().c_str(),unsigned(read),unsigned(mode),values.c_str());
}
static int AutoDepartState(){
    if(gAuto.phase)return 1;
    if(abyss_departure::runtime.OwnsFlow())return GetTickCount64()-abyss_departure::runtime.handedAt.load()<1400?2:0;
    if(gDepartureHandoff.Active())return 1;
    if(gAutoResult==3)return 3;
    return gAutoResult==2&&GetTickCount64()-gAutoResultAt<3000?2:0;
}
// Game thread, before the native row selection: another row picked while our submission
// still waits (solo or party leader) means the player chose that one. 永夜 steps aside.
// 遗物结算: the expedition row this player last confirmed (100 = native 深夜)
static std::atomic<int> gPickedRow{-1};
static void OrdinaryRowPicked(std::uintptr_t dialog,int id){
    if(gPickedRow.exchange(id)!=id)Log("RELIC_PICKED_ROW|row=%d|depth=%u",id,gDeepDepth);
    auto& native=abyss_departure::runtime;
    if(!native.OwnsFlow()||native.acceptedAt.load()||!dialog||dialog!=native.dialog.load())return;
    TraceNativeFlow("ordinary_row_picked",dialog,false);
    Log("ABYSS_SEPARATE_ORDINARY|row=%d|token=%u|pending_eternal_night_revoked=1",id,gHostSessionToken.load());
    RevokeSessionNative();
}
// The player left 永夜 for an ordinary expedition, or the game gave up our co-op departure:
static void DropDepartureHandoff(const char* line){
    const bool released=gCore.ui.ReleaseNativeHandoff(gCommitSerial);
    if(released){gUiVisible=false;gUiHandoff=false;gSortieFocused=false;abyss_entry::runtime.uiOwnsInput=false;gBlockUntil=0;gWindowInput.DiscardPresses();}
    gDepartureHandoff.Reset();gAuto.phase=0;gAutoResult=0;gAutoStartReq=false;gPartyVeilHold=false;gCore.ui.EndPartyHold();
    Log("%s|ui_released=%u|handoff_reset=1|error_screen=0",line,unsigned(released));
}
static void UpdateDepartureHandoff(const SortieState& state){
    auto& party=abyss_departure::runtime;
    if(gOrdinarySeparated.exchange(false))DropDepartureHandoff("ABYSS_SEPARATE_ORDINARY_RENDER");
    if(gDepartureFailedUi.exchange(false))DropDepartureHandoff("ABYSS_DEPARTURE_FAILED_RENDER");
    // Every release below needs the owner's receipt. If the room turns this host into a
    //member after the confirm  ,
    // or the game goes on to HeroSelect or the expedition without one, the waiting screen
    // would cover the game for good. It only steps aside; the run itself is untouched.
    {
        static ULONGLONG waitSince=0,memberSince=0;
        const auto now=GetTickCount64();
        if(!gCore.ui.PartyWaiting()||!gCore.ui.HandoffActive()){waitSince=memberSince=0;}
        else{
            if(!waitSince)waitSince=now;
            memberSince=gClient?(memberSince?memberSince:now):0;
            const bool hero=ScreenShown(gHeroSelect)&&gHeroSelect.lastFrame>=gDepartureBeginFrame;
            const bool day=gFlags.Ready()&&(gFlags.Get(abyss::kDay1Flag)==1||gFlags.Get(abyss::kDay2Flag)==1||gFlags.Get(abyss::kDay3Flag)==1);
            const bool member=memberSince&&now-memberSince>=1500;
            const bool stale=now-waitSince>=90000;
            if((hero||day||member||stale)&&gCore.ui.DropHandoff()){
                gUiVisible=false;gUiHandoff=false;gSortieFocused=false;
                abyss_entry::runtime.uiOwnsInput=false;gBlockUntil=0;gWindowInput.DiscardPresses();
                Log("ABYSS_PARTY_WAIT_DROPPED|request=%llu|token=%u|native_hero=%u|day=%u|now_member=%u|waited_ms=%llu|phase=%d|dispatch_state=%d|run=%u",
                    static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load(),unsigned(hero),unsigned(day),unsigned(member),
                    static_cast<unsigned long long>(now-waitSince),static_cast<int>(party.phase.load()),party.dispatchState.load(),unsigned(gRun.active));
                waitSince=memberSince=0;
            }
        }
    }
    // a solo hand-off holds the departure veil until the game takes over (before, the veil played out after 30 s
    // and left the board's still over the game). Neither the veil nor the input it holds may outlive a departure the
    // game never finishes (multiplayer matchmaking alone, a missed receipt): after 60 s it steps aside like the wait above.
    {
        static ULONGLONG soloSince=0;
        const auto now=GetTickCount64();
        if(!gCore.ui.HandoffActive()||gCore.ui.PartyWaiting())soloSince=0;
        else{
            if(!soloSince)soloSince=now;
            if(now-soloSince>=60000&&gCore.ui.DropHandoff()){
                gUiVisible=false;gUiHandoff=false;gSortieFocused=false;
                abyss_entry::runtime.uiOwnsInput=false;gBlockUntil=0;gWindowInput.DiscardPresses();
                Log("ABYSS_SOLO_HANDOFF_DROPPED|request=%llu|token=%u|waited_ms=%llu|phase=%d|dispatch_state=%d|accepted=%u|native_hero=%u|run=%u",
                    static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load(),static_cast<unsigned long long>(now-soloSince),
                    static_cast<int>(party.phase.load()),party.dispatchState.load(),unsigned(party.acceptedAt.load()!=0),
                    unsigned(ScreenShown(gHeroSelect)&&gHeroSelect.lastFrame>=gDepartureBeginFrame),unsigned(gRun.active));
                soloSince=0;
            }
        }
    }
    // A party submission (state 2) waits on teammates inside the native screens.
    // Hand them back at once: no veil or settings screen over the ready check.
    const bool partySubmitted=gCommitted&&!gClient&&gHostSessionToken.load()&&gCommitSerial&&
        party.serial.load()==gCommitSerial&&gDispatchGeneration.load()==gCommitSerial&&
        party.dispatchState.load()==2&&party.phase.load()==abyss_departure::Phase::Submitted&&party.dialog.load();
    if(partySubmitted&&gCore.ui.ReleaseNativeHandoff(gCommitSerial)){
        gUiVisible=false;gUiHandoff=false;gSortieFocused=false;
        abyss_entry::runtime.uiOwnsInput=false;gBlockUntil=0;
        gBackendReleasedGeneration=gCommitSerial;gWindowInput.DiscardPresses();
        Log("ABYSS_PARTY_HANDOFF_RELEASE|request=%llu|token=%u|native_ready_check_visible=1|run_waits_for_party_departure=1",
            static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load());
    }
    // The party branch never calls accepted(). HeroSelect after our submission
    // means every member is ready; the native departing state usually says so first.
    if(partySubmitted&&!party.acceptedAt.load()&&ScreenShown(gHeroSelect)&&gHeroSelect.lastFrame>=gDepartureBeginFrame)
        party.PartyAccepted(party.dialog.load(),"party_heroselect");
    // Submission is only a native dispatcher receipt. Begin the host run on
    if(!gRun.active&&abyss_departure::runtime.acceptedAt.load()&&gHostSessionToken.load()&&
       abyss_departure::runtime.startedTarget.load()==abyss_departure::runtime.dialog.load()){
        bool mode=false;abyss::Layers imported{};const bool read=gFlags.ReadNetwork(mode,imported);
        std::string values;for(size_t i=0;i<abyss::kOptionCount;++i){if(i)values+=',';values+=std::to_string(int(imported[i]));}
        Log("ABYSS_NATIVE_ACCEPTED_PARAMS|request=%llu|report=%s|host_import_read=%u|host_import_mode=%u|host_layers=%s|party=%u",static_cast<unsigned long long>(gCommitSerial),gPatcher.Report().c_str(),unsigned(read),unsigned(mode),values.c_str(),unsigned(abyss_departure::runtime.acceptedNativeState.load()==2));
        RunBegin();
    }
    if(gRun.active&&gRun.confirmed){
        auto& native=abyss_departure::runtime;
        // A native modal or HeroSelect can complete without a rendered sample.
        // Use the positively confirmed current run, not a hidden list/timeout,
        // to release the matching UI BEFORE Cancel retires the native receipt.
        const bool ownAccepted=gCommitted&&!gClient&&gHostSessionToken.load()&&
            gCommitSerial&&native.serial.load()==gCommitSerial&&
            gDispatchGeneration.load()==gCommitSerial&&native.acceptedAt.load()&&
            native.dialog.load()&&native.startedTarget.load()==native.dialog.load();
        if(ownAccepted&&gCore.ui.ReleaseNativeHandoff(gCommitSerial)){
            gUiVisible=false;gUiHandoff=false;gSortieFocused=false;
            abyss_entry::runtime.uiOwnsInput=false;gBlockUntil=0;
            gBackendReleasedGeneration=gCommitSerial;gWindowInput.DiscardPresses();
            Log("ABYSS_SCENE_INPUT_RELEASE|request=%llu|token=%u|confirmed_day=%d|accepted_same_request=1|missed_native_controls_receipt=1|gameplay_parameters_retained=1",
                static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load(),gRun.stage);
        }
        if(native.OwnsFlow())TraceNativeFlow("scene_confirmed",native.dialog.load(),true);
        native.Cancel();gDepartureHandoff.Reset();return;
    }
    // Native co-op preparation can close and reopen this list as part of the
    // normal handshake. Neither that nor a 10-second wait is failure evidence.
    if(abyss_departure::runtime.OwnsFlow()){
        if(abyss_departure::runtime.phase==abyss_departure::Phase::Failed){
            AutoAbort(DepartureErrorText(abyss_departure::runtime.error.load()).c_str(),abyss_departure::runtime.playerLeft.exchange(false));return;
        }
        // Accepted is a native start receipt. A delayed room read after this
        // point cannot safely roll the expedition back to ordinary night.
        return;
    }
    const bool hero=ScreenShown(gHeroSelect)&&gHeroSelect.lastFrame>=gDepartureBeginFrame;
    const auto ended=gDepartureHandoff.Observe(GetTickCount64(),state.visible,hero);
    if(ended==abyss::DepartureHandoff::End::None)return;
    Log("ABYSS_DEPARTURE_HANDOFF_END|reason=%d|native_hero=%u|list=%u",static_cast<int>(ended),hero?1u:0u,state.visible?1u:0u);
    gAutoResult=0;
    if((ended==abyss::DepartureHandoff::End::ListReopened||ended==abyss::DepartureHandoff::End::Timeout)&&!gRun.confirmed){
        AutoAbort(ended==abyss::DepartureHandoff::End::Timeout?
            abyss_departure::Message(abyss_departure::Error::Timeout):
            "游戏回到了出击列表，这次没有出发，可以再试一次。",ended==abyss::DepartureHandoff::End::ListReopened&&PlayerBackRecent());
    }
}


static bool DepartureTransactionStep(const SortieState& st){
    const auto now=GetTickCount64();
    if(gAutoStartReq.exchange(false)){
        const auto dialog=gSettingsDialog?gSettingsDialog:reinterpret_cast<std::uintptr_t>(st.nativeDialog);
        if(gClient||!LocalAuthority()){
            AutoAbort(DepartureErrorText(abyss_departure::Error::AuthorityLost).c_str());return false;
        }
        if(!abyss_departure::runtime.Request(dialog,gCommitSerial)){
            Log("ABYSS_NATIVE_DEPARTURE_REQUEST_REJECT|request=%llu|dialog=%p|settings_dialog=%u|installed=%u",static_cast<unsigned long long>(gCommitSerial),
                reinterpret_cast<void*>(dialog),unsigned(gSettingsDialog!=0),unsigned(abyss_departure::runtime.Enabled()));
            AutoAbort(abyss_departure::Message(abyss_departure::Error::DialogRetired,gCommitCurse.on));return false;
        }
        gAuto={1,now,0,now};gAutoResult=0;gDepartureHandoff.Begin(now);gDepartureBeginFrame=gFrameNo;
        Log("ABYSS_NATIVE_DEPARTURE_QUEUED|request=%llu|native_thread_only=1",static_cast<unsigned long long>(gCommitSerial));
    }
    if(!gAuto.phase)return false;
    const auto phase=abyss_departure::runtime.phase.load(std::memory_order_acquire);
    if(phase==abyss_departure::Phase::Failed){
        AutoAbort(DepartureErrorText(abyss_departure::runtime.error.load()).c_str(),abyss_departure::runtime.playerLeft.exchange(false));return false;
    }
    if(phase==abyss_departure::Phase::Submitted){AutoStarted();return false;}
    if(!gHostSessionToken.load()){AutoAbort(DepartureErrorText(abyss_departure::Error::AuthorityLost).c_str());return false;}
    if(gArmingFailed){AutoAbort("这次没能准备好，设置已取消，可以再试一次。");return false;}
    if(now-gAuto.t>20000){
        const auto coop=abyss_coop::runtime.Read();
        const char* reason=coop.buildMismatch?"build_mismatch":!coop.party.Valid()?"room_unknown":coop.uncertain?"native_pair_unknown":coop.suspended?"proposal_suspended":!coop.fresh?"proposal_unverified":!coop.allAck?"peer_config_unapplied":"native_not_ready";
        Log("ABYSS_DEPARTURE_GATES|request=%llu|token=%u|located=%u|applied=%u|attempted=%u|committed=%u|local_host=%u|allowed=%u|list=%u|ui=%u|native_allowed=%d|confirms=%u|report=%s",
            static_cast<unsigned long long>(gCommitSerial),gHostSessionToken.load(),unsigned(gPatcher.Located()),unsigned(gPatcher.Applied()),
            unsigned(gArmingAttempted),unsigned(gCommitted),unsigned(LocalAuthority()),unsigned(gSessionAllowed.load()),unsigned(st.visible),
            unsigned(gCore.ui.Visible()||gCore.sy.Visible()),abyss_departure::runtime.nativeAllowed.load(),
            abyss_departure::runtime.confirmCalls.load(),gPatcher.Report().c_str());
        Log("ABYSS_COOP_DEPARTURE_TIMEOUT|reason=%s|role=%s|lobby=%llu|master=%llu|expedition=%llu|run=%llu|members=%d|acks=%d|token=%u|native_stage=%d|local_build=%s|peer_build=%s",reason,abyss_coop::RoleName(coop.party.GetRole()),coop.party.lobby,coop.packet.master,coop.packet.expedition,coop.packet.run,coop.party.count,coop.acked,gHostSessionToken.load(),int(phase),abyss_coop::LocalBuildId,coop.peerBuild.c_str());
        std::string message;
        if(coop.buildMismatch)message=std::string("你和队友的版本不一样（你：")+abyss_coop::LocalBuildId+"，队友："+coop.peerBuild+"），请装成同一版本再试。";
        else if(!coop.party.Valid())message="暂时读不到房间信息，这次没有出发，请回到大厅再试。";
        else if(coop.uncertain||coop.suspended)message="联机还在同步，这次没有出发，请再试一次。";
        else if(!coop.fresh)message="还没收到房主的设置，这次没有出发，请再试一次。";
        else if(!coop.allAck)message=gCommitCurse.on?"队友还没收到深渊设置，这次没有出发，等队友准备好再试。":"队友还没收到永夜设置，这次没有出发，等队友准备好再试。";
        else message=abyss_departure::Message(abyss_departure::Error::Timeout);
        AutoAbort(message.c_str());return false;
    }
    if(phase==abyss_departure::Phase::Prepared&&gArmingAttempted&&gCommitted&&!gClient&&
       !gPatcher.Applied()&&gPatcher.Located()&&LocalAuthority()){
        const auto intent=ReadEncounterCommit();
        if(intent.valid&&intent.generation==gCommitSerial&&intent.token==gHostSessionToken.load()&&
           abyss_departure::runtime.serial.load()==gCommitSerial&&NativeSessionPermission()&&
           gPatcher.ResumePrepared(gCommitSerial,intent.layers,gCommitCurse))
            Log("ABYSS_DEPARTURE_REAPPLIED|request=%llu|token=%u|report=%s",
                static_cast<unsigned long long>(gCommitSerial),intent.token,gPatcher.Report().c_str());
    }
    if(phase==abyss_departure::Phase::Prepared&&gPatcher.Applied()&&gArmingAttempted&&NativeSessionPermission()&&!gCore.ui.Visible()&&!gCore.sy.Visible()){
        const auto coop=abyss_coop::runtime.Read();
        // The roster is frozen at the confirm. Someone who entered the room after it would run
        // plain 深夜 (no opening seed, no orbs); a new confirm puts everyone in the roster.
        if(coop.party.Valid()&&coop.party.count>1&&coop.rosterMissing>0&&coop.packet.token==gHostSessionToken.load()){
            Log("ABYSS_COOP_DEPARTURE_ROSTER_STALE|lobby=%llu|run=%llu|token=%u|members=%d|roster=%u|missing=%d|stage=%u|reconfirm_required=1",
                coop.party.lobby,coop.packet.run,coop.packet.token,coop.party.count,coop.packet.rosterCount,coop.rosterMissing,unsigned(coop.packet.stage));
            AutoAbort(gCommitCurse.on?"有队友在你按确定后才进房间，这次没有出发。再按一次确定，大家就都能进深渊。":
                "有队友在你按确定后才进房间，这次没有出发。再按一次确定，大家就都能进永夜。");return false;
        }
        if(coop.party.Valid()&&coop.party.count>1&&gAuto.tries==0&&CoopPeersReady()){
            abyss_coop::runtime.Publish(gHostSessionToken.load(),gCommitLayers,abyss_coop::Stage::Departing);
            gAuto.tries=1;
            Log("ABYSS_COOP_DEPARTURE_PROPOSED|lobby=%llu|master=%llu|run=%llu|token=%u|armed_receipts=%d|await_departing_receipts=1",coop.party.lobby,coop.packet.master,coop.packet.run,coop.packet.token,coop.acked);
        }
        if((!coop.party.Valid()||coop.party.count<=1||gAuto.tries==1)&&CoopPeersReady()&&
           (coop.party.count<=1||coop.packet.stage>=abyss_coop::Stage::Departing||PeerGraceOver())){
            abyss_departure::runtime.Ready();gAuto.phase=2;
        }
    }
    return true;
}

static void UpdateArming(const SortieState& st) {
    static bool wasList=false;
    const bool settingsOwnMenu=gUiVisible.load()||gUiHandoff.load()||gAuto.phase!=0||gAutoStartReq.load()||abyss_departure::runtime.OwnsFlow();
    const bool listStillOpen=st.visible||((st.blockedByModal||settingsOwnMenu)&&wasList);
    if(st.visible&&!wasList){
        const bool remotePreparing=gClient&&((gRemoteSessionToken.load()&&gSessionAllowed.load())||MemberHoldsProposal());
        if(gRun.active&&!settingsOwnMenu&&!remotePreparing)RunSettle(false);
        if(!settingsOwnMenu&&!remotePreparing){RestoreAbyss("expedition list reopened",!gClient);gAutoStartReq=false;}
        gArmingAttempted=false;
    }
    if(st.visible&&!gClient){
        if(!st.nighterReady||!st.deepNightConfirmed){
            // A pending departure says why here instead of later as a lost session.
            if(gAuto.phase||gAutoStartReq.load())AutoAbort(st.nighterReady?abyss_departure::Message(abyss_departure::Error::DialogRetired,gCommitCurse.on):
                gCommitCurse.on?kDeepNightMissingCurse:kDeepNightMissing);
            else if(gPatcher.Applied()||gCommitted)RestoreAbyss("native DeepNight target not confirmed");
            gCommitted=false;gAutoStartReq=false;gArmingAttempted=false;
        }else if(gCommitted){
            if(st.nativeSelectedId!=abyss_entry_contract::menuId&&gAuto.phase==0&&
               !abyss_departure::runtime.OwnsFlow()){RestoreAbyss("another native target selected");gArmingAttempted=false;}
            else if(!gArmingAttempted&&gPatcher.Located()&&LocalAuthority()){
                gArmedLayers=gCommitLayers;gRuntimeLayers=gArmedLayers;SetRuntimeCurse(gCommitCurse);
                const bool applied=gPatcher.Apply(gArmedLayers,false,gCommitSerial);
                const bool localWritten=applied&&gFlags.SetLocal(true,gArmedLayers);
                bool localMode=false;abyss::Layers localBack{};
                const bool localRead=gFlags.ReadLocal(localMode,localBack);
                const bool published=localWritten&&localRead&&localMode&&localBack==gArmedLayers;
                gArmingAttempted=true;gArmingFailed=!published;gAppliedLater=false;
                Log("ABYSS_LOCAL_PACKET|request=%llu|SetLocal=%u|readback=%u|mode=%u|matches=%u|version7970=%d|bits=%d",static_cast<unsigned long long>(gCommitSerial),localWritten?1u:0u,localRead?1u:0u,localMode?1u:0u,localRead&&localBack==gArmedLayers?1u:0u,gFlags.Get(abyss::kVersionFlag),abyss::kProtocolPayloadBits);
                for(size_t i=8;i<abyss::kFieldOptionCount;++i)Log("ABYSS_PLAYER_LOCAL|option=%zu|value=%d|stored=%d|firstL=%d|firstN=%d",i,int(gArmedLayers[i]),int(gArmedLayers[i])-abyss::MinLayer(i),abyss::LocalFlag(1+int(i)*6),abyss::NetworkFlag(1+int(i)*6));
                if(!published){const std::string why=applied?std::string("local packet"):gPatcher.Report();gPatcher.Restore();Log("arming refused: parameter or local-packet guard; %s",why.c_str());}
                else Log("armed day1: request=%llu; %s",static_cast<unsigned long long>(gCommitSerial),gPatcher.Report().c_str());
            }
        }
    }
    // Only the native accepted-callback receipt may start the provisional run.
    // A vanished menu is never accepted as departure by itself.
    wasList=listStillOpen;
}

// ------------------------------------------------------------------ hang watchdog
// OnPresent records which stage it is in; if one frame stays inside the DLL for more than 4 s the
// watchdog logs the stage. No in-process minidump: MiniDumpWriteDump suspends the other threads and
// deadlocks when one of them holds the heap/loader lock, freezing the game for good (black screen).
static std::atomic<ULONGLONG> gFrameSince{0};  // start of the current OnPresent, 0 = not inside
static std::atomic<DWORD> gPresentThread{0};
static const char* kStageNames[] = {"waiting for render lock", "renderer setup", "input", "expedition list",
                                    "auto departure", "run tracking", "result screen", "expedition arming",
                                    "param arming (Apply)", "ui build", "gpu submit"};

struct FrameScope {
    FrameScope() { gFrameStage = 0; gPresentThread = GetCurrentThreadId(); gFrameSince = GetTickCount64(); abyss_slow::FrameBegin(); }
    ~FrameScope() { gFrameSince = 0; abyss_slow::FrameEnd(); }
};
static void FrameStage(int stage) { gFrameStage = stage; abyss_slow::FrameStage(stage); }
static_assert(std::size(kStageNames) == abyss_slow::kFrameStages);
void abyss_slow::Report(ULONGLONG now) {
    if (!windowAt) {
        windowAt = now;
        Log("ABYSS_SLOW_WATCH|threshold_ms=%.0f|window_s=%llu|guest_suspend_restore=applied_only", kSlowMs, kWindowMs / 1000);
        return;
    }
    if (now - windowAt < kWindowMs) return;
    std::uint32_t pumps = 0, pumpMaxUs = 0;
    abyss_coop::runtime.TakeSlowPumps(pumps, pumpMaxUs);
    if (slowFrames || slowPolls || pumps) {
        int top = 0, second = -1;
        for (int i = 1; i < kFrameStages; ++i) if (worstFrameStage[i] > worstFrameStage[top]) top = i;
        for (int i = 0; i < kFrameStages; ++i) if (i != top && (second < 0 || worstFrameStage[i] > worstFrameStage[second])) second = i;
        const auto& p = worstPoll;
        Log("ABYSS_SLOW|window_s=%.1f|frames=%u|frame_max_ms=%.1f|frame_top=%d:%s:%.1f|frame_next=%d:%s:%.1f|frame_poll_ms=%.1f|"
            "polls=%u|poll_max_ms=%.1f|%s=%.1f|%s=%.1f|%s=%.1f|%s=%.1f|%s=%.1f|poll_restore_ms=%.1f|"
            "suspend_restores=%u|suspend_skips=%u|restore_max_ms=%.1f|pumps=%u|pump_max_ms=%.1f",
            double(now - windowAt) / 1000.0, slowFrames, worstFrame, top, kStageNames[top], worstFrameStage[top],
            second, kStageNames[second], worstFrameStage[second], worstFrameStage[5],
            slowPolls, p.total, kStepNames[Pre], p.step[Pre], kStepNames[Flags], p.step[Flags], kStepNames[Session], p.step[Session],
            kStepNames[Network], p.step[Network], kStepNames[Rest], p.step[Rest], p.restoreMs,
            suspendRestores, suspendSkips, worstRestoreMs, pumps, double(pumpMaxUs) / 1000.0);
    }
    windowAt = now; worstPoll = {}; slowPolls = suspendRestores = suspendSkips = 0; worstRestoreMs = 0;
    worstFrame = 0; for (auto& v : worstFrameStage) v = 0; slowFrames = 0;
}

static DWORD WINAPI WatchdogThread(LPVOID) {
    for (;;) {
        Sleep(500);
        gPresentGap.Poll(GetTickCount64(),Log);
        ULONGLONG since = gFrameSince.load();
        if (!since || GetTickCount64() - since < 4000) continue;
        int stage = gFrameStage.load();
        Log("watchdog: a frame has been stuck for %llu ms in stage %d (%s); auto departure phase %d; render thread %lu",
            GetTickCount64() - since, stage, stage >= 0 && stage < (int)std::size(kStageNames) ? kStageNames[stage] : "?",
            gAuto.phase, gPresentThread.load());
        while (gFrameSince.load() == since) Sleep(250);
        Log("watchdog: the frame finished after %llu ms", GetTickCount64() - since);
    }
}

#ifdef ABYSS_OFFLINE_GRAPHICS_FIXTURE
static SortieState gOfflineSortieState{};
static bool gOfflineSortieEnabled=false;
#endif
static void MapNativeSortie(SortieState& st,const abyss_menu::Snapshot& selection,void* dialog){
    st.visible=true;st.nativeCount=selection.count;st.nativeSel=selection.selected;st.visibleRows=selection.visibleRows;
    st.nativeDialog=dialog;st.nativeSelectedId=selection.selectedId;
    st.deepNightConfirmed=selection.confirmed();
    const bool custom=st.nativeEntry&&abyss_entry::runtime.Enabled()&&selection.confirmed()&&
        selection.abyssIndex>=0&&selection.selectedId==abyss_entry_contract::menuId;
    st.nativeAbyssSelected=custom;
    st.nativeDetailSuppressed=custom&&abyss_detail::runtime.HiddenFor(reinterpret_cast<uintptr_t>(dialog));
}
static SortieState ReadSortie() {
#ifdef ABYSS_OFFLINE_GRAPHICS_FIXTURE
    if(gOfflineSortieEnabled)return gOfflineSortieState;
#endif
    static uint64_t lastBoss, lastModal[2];
    static uint64_t seenBoss, seenModal[2];
    SortieState st;
    st.nighterReady=gDeepNightAvailable();
    const bool boss=Ticking(kSlotBossSelect,2,lastBoss,seenBoss);
    const bool modal=Ticking(kSlotModalA,2,lastModal[0],seenModal[0])||Ticking(kSlotModalB,2,lastModal[1],seenModal[1]);
    st.blockedByModal=modal;
    const auto image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(!gMenuAbiChecked){
        gMenuAbiReady=abyss_menu::GuardGame(image);gMenuAbiChecked=true;
        Log("native menu ABI: %s",gMenuAbiReady?"pinned accessors verified":"unsupported image; entrance disabled");
    }
    auto* dlg=probe::LastThis(kSlotBossSelect);
    if(!boss||modal||!dlg||!gMenuAbiReady)return st;
    const auto previous=gMenuSnapshot.status;
    gMenuSnapshot=abyss_menu::Inspect(image,reinterpret_cast<uintptr_t>(dlg));
    st.nativeEntry=gNativeEntryWanted;
    if(abyss_entry::runtime.Enabled()){
        auto native=abyss_menu::Inspect(image,reinterpret_cast<uintptr_t>(dlg),abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId);
        if(native.confirmed())gMenuSnapshot=native;
    }
    if(previous!=gMenuSnapshot.status)Log("native menu identity: %s; count=%d selected=%d selected_id=%d deep_index=%d last=%d",abyss_menu::StatusText(gMenuSnapshot.status),gMenuSnapshot.count,gMenuSnapshot.selected,gMenuSnapshot.selectedId,gMenuSnapshot.deepNightIndex,gMenuSnapshot.lastTarget);
    if(!gMenuSnapshot.readable)return st;
    MapNativeSortie(st,gMenuSnapshot,dlg);
    static unsigned lastHidden=0,lastRestored=0,lastRejected=0;
    const unsigned hidden=abyss_detail::runtime.hidden.load(),restored=abyss_detail::runtime.restored.load(),rejected=abyss_detail::runtime.rejected.load();
    if(hidden!=lastHidden||restored!=lastRestored||rejected!=lastRejected){
        Log("ABYSS_NATIVE_DETAIL|enabled=%u|hidden_requests=%u|restores=%u|rejected=%u|custom=%u|suppression_requested=%u",abyss_detail::runtime.Enabled()?1u:0u,hidden,restored,rejected,st.nativeAbyssSelected?1u:0u,st.nativeDetailSuppressed?1u:0u);
        lastHidden=hidden;lastRestored=restored;lastRejected=rejected;
    }
    return st;
}

// Time spent inside OnPresent while the Abyss UI or expedition list is up, logged every 10 s.
struct OverlayCost {
    LARGE_INTEGER start{};
    OverlayRenderTiming stages{};
    bool busySkip = false;
    inline static OverlayRenderTiming accumulated{}, maxima{};
    inline static double total = 0, worst = 0, otherTotal = 0, otherWorst = 0;
    inline static unsigned long long frames = 0, busySkips = 0, sampledFrames = 0;
    inline static double sampledWorst = 0, sampledUiWorst = 0, sampledRecordWorst = 0, sampledFenceWorst = 0;
    inline static OverlayRenderTiming lastStages{};
    inline static double lastTotal = 0;
    inline static unsigned long long sampledBusySkips = 0;
    inline static ULONGLONG since = 0;
    static double Ms(LARGE_INTEGER begin) {
        static LARGE_INTEGER freq{}; if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
        LARGE_INTEGER end{}; QueryPerformanceCounter(&end);
        return double(end.QuadPart - begin.QuadPart) * 1000.0 / double(freq.QuadPart);
    }
    OverlayCost() { QueryPerformanceCounter(&start); }
    ~OverlayCost() {
        if (!gUiVisible && !gSortieVisible) {
            // Hidden time does not lower the reported UI FPS or carry an old spike
            // into the next menu opening.
            accumulated = maxima = {}; total = worst = otherTotal = otherWorst = 0;
            frames = busySkips = since = 0; return;
        }
        const double ms = Ms(start);
        const double other = (std::max)(0.0, ms - stages.uiBuildMs - stages.recordMs - stages.fenceWaitMs - stages.uploadMs);
        total += ms; worst = (std::max)(worst, ms); ++frames;
        otherTotal += other; otherWorst = (std::max)(otherWorst, other);
        accumulated.uiBuildMs += stages.uiBuildMs; maxima.uiBuildMs = (std::max)(maxima.uiBuildMs, stages.uiBuildMs);
        accumulated.recordMs += stages.recordMs; maxima.recordMs = (std::max)(maxima.recordMs, stages.recordMs);
        accumulated.fenceWaitMs += stages.fenceWaitMs; maxima.fenceWaitMs = (std::max)(maxima.fenceWaitMs, stages.fenceWaitMs);
        accumulated.uploadMs += stages.uploadMs; maxima.uploadMs = (std::max)(maxima.uploadMs, stages.uploadMs);
        accumulated.uploads += stages.uploads;
        if (busySkip) ++busySkips;
        ++sampledFrames; sampledWorst = (std::max)(sampledWorst, ms);
        lastStages = stages; lastTotal = ms;
        if (busySkip) ++sampledBusySkips;
        sampledUiWorst = (std::max)(sampledUiWorst, stages.uiBuildMs);
        sampledRecordWorst = (std::max)(sampledRecordWorst, stages.recordMs);
        sampledFenceWorst = (std::max)(sampledFenceWorst, stages.fenceWaitMs);
        const ULONGLONG now = GetTickCount64();
        if (!since) since = now;
        if (now - since >= 10000) {
            Log("overlay cost: avg %.3f ms, max %.3f ms; UI build avg/max %.3f/%.3f ms; command record avg/max %.3f/%.3f ms; fence wait avg/max %.3f/%.3f ms; upload avg/max %.3f/%.3f ms (%u); other avg/max %.3f/%.3f ms; busy skips %llu over %llu frames (%.1f fps)",
                total / frames, worst, accumulated.uiBuildMs / frames, maxima.uiBuildMs, accumulated.recordMs / frames, maxima.recordMs,
                accumulated.fenceWaitMs / frames, maxima.fenceWaitMs, accumulated.uploadMs / frames, maxima.uploadMs, accumulated.uploads,
                otherTotal / frames, otherWorst, busySkips, frames, frames * 1000.0 / double(now - since));
            accumulated = maxima = {}; total = worst = otherTotal = otherWorst = 0;
            frames = busySkips = 0; since = now;
        }
    }
};
#include "abyss_party_room.inc"
//遗物「查看」's player names: drawn by Windows like the party room's
// (party_raster::Render), sent with the same async batch; a busy batch keeps them for the next frame
static std::vector<std::pair<std::string,party_raster::Image>> gRelicNames;
//a rename asked for a texture per keystroke and none went back; after ~134 every new name stayed
// "……" until restart. Names RelicUI has not drawn for ~2 s are retired here and freed once the overlay fence
// passes; a name that did not fit is tried again a second later (by then the retired ones have made room).
static std::vector<std::string> gRelicNameRetire;
static ULONGLONG gRelicNameRetryAt=0;
static bool gRelicNameFull=false;
static std::string RelicNameKey(const std::string& n){std::uint64_t h=1469598103934665603ull;for(unsigned char c:n)h=(h^c)*1099511628211ull;
    char k[40];sprintf_s(k,"RELIC_NAME_%016llX",static_cast<unsigned long long>(h));return std::string(k);}
// the picture of the weapon 命运武器's panel shows (abyss_weapons.pak): read as the panel opens, sent like the names below
// without waiting, kept until another weapon's takes its place.
static void ForgeArt(){
    static std::uint32_t have=0,bad=0;static ULONGLONG retryAt=0;
    const std::uint32_t want=gCore.pickFresh?gCore.pickView.icon:0;
    if(!want||want==bad||!gCore.ready||gOverlaySubmissionUnfenced||GetTickCount64()<retryAt)return;
    const auto loaded=[](std::uint32_t icon){return bool(gCore.sprites.Get(weapon_art::Key(icon).c_str()));};
    if(loaded(want)){have=want;return;}
    if(have&&loaded(have)&&!gCore.sprites.Retire(weapon_art::Key(have),gFenceVal))return;   // a batch is still copying
    have=0;
    std::vector<unsigned char> px;
    if(!gCore.weaponArt.Read(want,px)){bad=want;Log("ABYSS_WEAPON_ART_MISSING|icon=%u|pictures=%zu",want,gCore.weaponArt.Count());return;}
    if(gCore.sprites.AddRgbaAsync({{weapon_art::Key(want),weapon_art::kSize,weapon_art::kSize,px.data()}},gDevice,gQueue,gCore.heap)){have=want;Log("ABYSS_WEAPON_ART|icon=%u",want);return;}
    if(gCore.sprites.error.empty())return;   // the previous batch is still copying: next frame
    retryAt=GetTickCount64()+1000;Log("ABYSS_WEAPON_ART_FAILED|icon=%u|error=%s",want,gCore.sprites.error.c_str());
}
static void RelicNameUpload(){
    for(auto& n:gCore.rl.TakeStaleNames(120)){
        std::erase_if(gRelicNames,[&](const auto& e){return e.first==n;});
        gRelicNameRetire.push_back(std::move(n));
    }
    if(gCore.ready&&!gOverlaySubmissionUnfenced){
        std::erase_if(gRelicNameRetire,[](const std::string& n){   // asked for again meanwhile: its texture is still the one
            return gCore.rl.HasName(n)||gCore.sprites.Retire(RelicNameKey(n),gFenceVal)||!gCore.sprites.Get(RelicNameKey(n).c_str());});
        if(gCore.sprites.Retired()&&gFence)gCore.sprites.Reclaim(gFence->GetCompletedValue());
    }
    for(const auto& n:gCore.rl.TakeNameWants()){
        if(std::any_of(gRelicNames.begin(),gRelicNames.end(),[&](const auto& e){return e.first==n;}))continue;
        party_raster::Image im;
        if(party_raster::Render(n,abyss_party_net::kNameEm,true,im))gRelicNames.emplace_back(n,std::move(im));
        else Log("RELIC_NAME_RASTER_FAILED|bytes=%zu",n.size());
    }
    if(gRelicNames.empty()||!gCore.ready||GetTickCount64()<gRelicNameRetryAt)return;
    std::vector<SpriteBank::RgbaItem> items;
    for(const auto& [n,im]:gRelicNames)items.push_back({RelicNameKey(n),UINT(im.w),UINT(im.h),im.rgba.data()});
    const bool sent=gCore.sprites.AddRgbaAsync(items,gDevice,gQueue,gCore.heap);
    if(!sent&&gCore.sprites.error.empty())return;   // the previous batch is still copying: next frame
    size_t got=0;
    if(sent)std::erase_if(gRelicNames,[&](const auto& e){
        const Sprite& sp=gCore.sprites.Get(RelicNameKey(e.first).c_str());
        if(!sp)return false;
        gCore.rl.SetNameStrip(e.first,sp.tex,float(e.second.w),float(e.second.h),float(e.second.em));++got;return true;});
    if(gRelicNames.empty()){
        Log("RELIC_NAME_TEXTURES|count=%zu|got=%zu",items.size(),got);gRelicNameFull=false;return;
    }
    if(!gRelicNameFull)Log("RELIC_NAME_TEXTURES_FAILED|error=%s|count=%zu|got=%zu|retired=%zu",gCore.sprites.error.c_str(),items.size(),got,gCore.sprites.Retired());
    gRelicNameFull=true;gRelicNameRetryAt=GetTickCount64()+1000;
}
#include "abyss_lan_room.inc"

// 同行者 at the roundtable (render thread, once per frame). Everything she says is her talk script's (the game's
// own voice and subtitles); here only the line is chosen (abyss_npc_talk.h). The next line's number + 1 is kept
// on 7417..7422 for the script to read when she is spoken to; once she has begun it the script raises 7400 and the
// line counts as said (the next one is announced). Store the first meeting in [Npc] welcomed. Keep the expedition result
// until the next talk at the hub.
// 出征设置 (odds_ui.h): her menu's 特异地形 raises 7435 and the page opens full screen (the tree's input
// ownership); when it closes 7436 tells her script (an F7 entry was tried and dropped).
// One setting for 深夜 / 永夜 / 深渊: which special terrains a draw may land on and how often (abyss_terrain_draw.h), and
// each nightlord row's level (abyss_lord_repeat.h).
// Store odds and 左手防御 beside 永夜 progress in %APPDATA%\Nightreign\EldenNR-Abyss\settings.ini.
// Replacing the install ini during updates would reset these settings.
// The first load takes the install ini's [Odds] or the old [Npc]
// terrain_odds / hollow_odds over.
static bool AtHub(){return gFlags.Get(abyss::kHubFlag)==1;}
static terrain::Settings gTerrainSet;
static lords::Settings gLordSet;
static std::wstring gUserIni;
static bool gTipsIni=true;   //  [Display] loading_tips as read or last written: the launcher writes it too, so 设置 only writes its own change
static bool OddsPageFree(){return !gCore.od.Visible()&&!gCore.tr.Visible()&&!gCore.yy.Visible()&&!gCore.credits.Active()&&!gCore.rl.Visible()&&!gCore.ui.Visible()&&!gCore.sy.Visible();}
static void PublishOdds(){
    terrain_draw::packed.store(terrain_draw::Pack(gTerrainSet),std::memory_order_release);
    abyss_lord_repeat::levels.store(abyss_lord_repeat::Pack(gLordSet),std::memory_order_release);
}
static std::string OddsLine(){
    char line[96];int at=sprintf_s(line,"on=%02x|tier=%u|lords=",unsigned(gTerrainSet.on),unsigned(gTerrainSet.tier));
    for(int e=0;e<lords::kLords&&at>0;++e)at+=sprintf_s(line+at,sizeof line-size_t(at),"%u",unsigned(gLordSet.level[e]));
    return line;
}
static void SaveOdds(){
    if(gUserIni.empty())return;
    std::wstring levels;for(int e=0;e<lords::kLords;++e){if(e)levels+=L',';levels+=std::to_wstring(gLordSet.level[e]);}
    WritePrivateProfileStringW(L"Odds",L"terrain_on",std::to_wstring(gTerrainSet.on).c_str(),gUserIni.c_str());
    WritePrivateProfileStringW(L"Odds",L"terrain_tier",std::to_wstring(gTerrainSet.tier).c_str(),gUserIni.c_str());
    WritePrivateProfileStringW(L"Odds",L"lords",levels.c_str(),gUserIni.c_str());
}
// [Odds] of one file; false: it has none
static bool ReadOdds(const std::wstring& ini){
    const int on=int(GetPrivateProfileIntW(L"Odds",L"terrain_on",-1,ini.c_str()));
    if(on<0)return false;
    gTerrainSet.on=uint8_t(on&terrain::kAllOn);
    gTerrainSet.tier=uint8_t(std::clamp(int(GetPrivateProfileIntW(L"Odds",L"terrain_tier",terrain::Higher,ini.c_str())),0,terrain::kTiers-1));
    wchar_t text[128]{};GetPrivateProfileStringW(L"Odds",L"lords",L"",text,128,ini.c_str());
    int e=0;for(const wchar_t* c=text;*c&&e<lords::kLords;++c)if(*c>=L'0'&&*c<=L'9')gLordSet.level[e++]=uint8_t(std::min(*c-L'0',int(lords::VeryHigh)));
    return true;
}
// Before the hooks: the hook reads the published copy from the first expedition on.
// The player's settings.ini beside plans.txt: every package brings its own install ini, so what a player sets lives here
// (出征设置, 左手防御, 抽取's 排除 / 自动标记). LoadConfig finds it first.
static void FindUserIni(){
    if(!gUserIni.empty()||gIni.empty())return;
    wchar_t appdata[32768]{};const DWORD n=GetEnvironmentVariableW(L"APPDATA",appdata,32768);
    std::error_code error;
    const auto folder=std::filesystem::path(n&&n<32768?appdata:L"")/L"Nightreign"/L"EldenNR-Abyss";
    if(n&&n<32768)std::filesystem::create_directories(folder,error);
    gUserIni=n&&n<32768&&!error?(folder/L"settings.ini").wstring():gIni;   // no APPDATA: the install's ini, as before
}
// 抽取's 排除 / 自动标记 ([Relic] in settings.ini; ASCII: catalog ids)
static void SaveDrawLists(){
    char line[400]{};int at=0;
    for(int k=0;k<RelicUI::kDrawLists;++k){
        const char* name=RelicUI::DrawListKey(k);const std::string t=gCore.rl.DrawListText(k);
        WritePrivateProfileStringW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),std::wstring(t.begin(),t.end()).c_str(),gUserIni.c_str());
        const int n=t.empty()?0:int(std::count(t.begin(),t.end(),','))+1;
        if(at>=0)at+=sprintf_s(line+at,sizeof line-size_t(at),"%s%s=%d",k?"|":"",name,n);
        if(const char* need=RelicUI::DrawNeedKey(k)){
            WritePrivateProfileStringW(L"Relic",std::wstring(need,need+strlen(need)).c_str(),std::to_wstring(gCore.rl.DrawNeed(k)).c_str(),gUserIni.c_str());
            if(at>=0)at+=sprintf_s(line+at,sizeof line-size_t(at),"|%s=%d",need,gCore.rl.DrawNeed(k));
        }
        if(const char* mk=RelicUI::DrawMoreKey(k)){   //  the other 组合 (empty: the key goes)
            const std::string m=gCore.rl.DrawMoreText(k);
            WritePrivateProfileStringW(L"Relic",std::wstring(mk,mk+strlen(mk)).c_str(),m.empty()?nullptr:std::wstring(m.begin(),m.end()).c_str(),gUserIni.c_str());
            const int sets=m.empty()?0:int(std::count(m.begin(),m.end(),';'))+1;
            if(at>=0)at+=sprintf_s(line+at,sizeof line-size_t(at),"|%s=%d",mk,sets);
        }
    }
    WritePrivateProfileStringW(L"Relic",L"sell_keep_one",gCore.rl.KeepOne()?L"1":L"0",gUserIni.c_str());   //  卖出's 每种留一件
    if(at>=0)at+=sprintf_s(line+at,sizeof line-size_t(at),"|sell_keep_one=%d",gCore.rl.KeepOne()?1:0);
    {   //  the line list's 收藏
        const char* key=RelicUI::StarKey();const std::string s=gCore.rl.StarText();
        WritePrivateProfileStringW(L"Relic",std::wstring(key,key+strlen(key)).c_str(),std::wstring(s.begin(),s.end()).c_str(),gUserIni.c_str());
        if(at>=0)at+=sprintf_s(line+at,sizeof line-size_t(at),"|%s=%d",key,s.empty()?0:int(std::count(s.begin(),s.end(),','))+1);
    }
    Log("RELIC_DRAW_LISTS|%s",line);
}
static void LoadDrawLists(){
    FindUserIni();
    if(gUserIni.empty())return;
    //  s kept 排除 in the install's ini: taken over once, while settings.ini has none
    const wchar_t* from=gUserIni.c_str();bool moved=false;
    wchar_t probe[8]{};   // "?": settings.ini has no draw_ban at all (an empty one is a cleared 排除)
    GetPrivateProfileStringW(L"Relic",L"draw_ban",L"?",probe,8,gUserIni.c_str());
    if(gUserIni!=gIni&&wcscmp(probe,L"?")==0&&GetPrivateProfileStringW(L"Relic",L"draw_ban",L"",probe,8,gIni.c_str())){from=gIni.c_str();moved=true;}
    for(int k=0;k<RelicUI::kDrawLists;++k){
        const char* name=RelicUI::DrawListKey(k);const wchar_t* file=k==RelicUI::DrawBan?from:gUserIni.c_str();
        std::vector<wchar_t> buf(32768);wchar_t* text=buf.data();   // 自动标记 has no cap: every pool line ticked fits
        GetPrivateProfileStringW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),L"",text,DWORD(buf.size()),file);
        std::string t;for(const wchar_t* c=text;*c;++c)if(*c<128)t+=char(*c);
        int need=1;
        if(const char* nk=RelicUI::DrawNeedKey(k))need=int(GetPrivateProfileIntW(L"Relic",std::wstring(nk,nk+strlen(nk)).c_str(),1,gUserIni.c_str()));
        gCore.rl.SetDraw(k,t,need);   // the page reads them once the catalog is up
        if(const char* mk=RelicUI::DrawMoreKey(k)){   //  the other 组合
            GetPrivateProfileStringW(L"Relic",std::wstring(mk,mk+strlen(mk)).c_str(),L"",text,DWORD(buf.size()),gUserIni.c_str());
            std::string m;for(const wchar_t* c=text;*c;++c)if(*c<128)m+=char(*c);
            gCore.rl.SetDrawMore(k,m);
        }
        if(moved&&k==RelicUI::DrawBan){
            WritePrivateProfileStringW(L"Relic",L"draw_ban",text,gUserIni.c_str());
            WritePrivateProfileStringW(L"Relic",L"draw_ban",nullptr,gIni.c_str());
        }
    }
    gCore.rl.SetKeepOne(GetPrivateProfileIntW(L"Relic",L"sell_keep_one",0,gUserIni.c_str())!=0);   //  卖出's 每种留一件
    {   //  the line list's 收藏 (the page reads it with the lists)
        const char* key=RelicUI::StarKey();std::vector<wchar_t> buf(32768);
        GetPrivateProfileStringW(L"Relic",std::wstring(key,key+strlen(key)).c_str(),L"",buf.data(),DWORD(buf.size()),gUserIni.c_str());
        std::string s;for(const wchar_t* c=buf.data();*c;++c)if(*c<128)s+=char(*c);
        gCore.rl.SetStar(s);
    }
    Log("RELIC_DRAW_LISTS_LOAD|from=%s|file=%ls|keep_one=%d",moved?"install":"user",gUserIni.c_str(),gCore.rl.KeepOne()?1:0);
}
static void LoadOdds(){
    if(gIni.empty())return;
    FindUserIni();
    gTerrainSet={};gLordSet={};
    const char* from="user";
    if(ReadOdds(gUserIni)){}
    else if(gUserIni!=gIni&&ReadOdds(gIni)){from="install";SaveOdds();}
    else{
        // the old menu's codes (Higher 0, Never 1, Original 2, VeryHigh 3, Always 4): 不出现 turns its kind off, the
        // strongest of the rest is the tier
        const int shifting=int(GetPrivateProfileIntW(L"Npc",L"terrain_odds",0,gIni.c_str())),hollow=int(GetPrivateProfileIntW(L"Npc",L"hollow_odds",0,gIni.c_str()));
        auto rank=[](int code){return code==2?terrain::Original:code==3?terrain::VeryHigh:code==4?terrain::Always:code==1?-1:terrain::Higher;};
        const int rs=rank(shifting),rh=rank(hollow);
        if(rs<0)for(int t:{1,2,3,5})gTerrainSet.on&=uint8_t(~terrain::Bit(t));
        if(rh<0)gTerrainSet.on&=uint8_t(~terrain::Bit(4));
        if(rs<0&&rh<0)gTerrainSet.on=0;
        gTerrainSet.tier=uint8_t(rs>=0&&rs!=terrain::Higher?rs:rh>=0?rh:terrain::Higher);
        from=shifting||hollow?"old_menu":"default";
        if(shifting||hollow)SaveOdds();
    }
    PublishOdds();
    Log("ABYSS_ODDS_LOAD|from=%s|file=%ls|%s",from,gUserIni.c_str(),OddsLine().c_str());
}
static void PollOdds(){
    namespace T=npc_talk;
    static bool open=false,primed=false;
    // The host can open odds while waiting for teammates. As soon as the party
    // actually departs, release keyboard/pad ownership and let the existing 7436
    // handshake finish. HeroSelect also covers a missed or expired party veil.
    const bool leaving=gPartyVeilHold||ScreenShown(gHeroSelect);
    if(leaving&&gCore.od.Visible())gCore.od.YieldToDeparture();
    if(!gCore.ready||!gFlags.Ready()){primed=false;return;}
    const bool hub=AtHub();
    // 7435..7437 held the old 特异地形 level code (PollTerrain wrote the ini's level back into them at the hub), so a
    // save from before can still have 7435 on: the first look at the hub after a load or a match drops it.
    bool talk=false;
    if(!hub)primed=false;
    else if(!primed){primed=true;if(gFlags.Get(T::kFlagOddsOpen)==1&&gFlags.SetTalk(T::kFlagOddsOpen,0))Log("ABYSS_ODDS_STALE_REQUEST");}
    else talk=gFlags.Get(T::kFlagOddsOpen)==1&&gFlags.SetTalk(T::kFlagOddsOpen,0);
    if(talk&&!leaving&&OddsPageFree()){
        gCore.od.terrain=gTerrainSet;gCore.od.lords=gLordSet;
        terrain::Draw draw;const bool liveTerrain=terrain_draw::PageDraw(draw);
        if(liveTerrain)gCore.od.draw=draw;
        lords::Draw lordDraw;const bool liveLords=abyss_lord_repeat::ReadWeights(5,lordDraw.w);
        if(liveLords)gCore.od.lordDraw=lordDraw;
        gCore.od.onChange=[]{gTerrainSet=gCore.od.terrain;gLordSet=gCore.od.lords;PublishOdds();SaveOdds();};
        gCore.od.Open();
        gCreditsOwnsInput=true;open=true;
        gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);
        Log("ABYSS_ODDS_OPEN|live_terrain=%u|live_lords=%u|%s",unsigned(liveTerrain),unsigned(liveLords),OddsLine().c_str());
    }else if(talk)gFlags.SetTalk(T::kFlagOddsClosed,1);   // asked while another page is up: let her script go on
    if(open&&!gCore.od.Visible()&&gFlags.SetTalk(T::kFlagOddsClosed,1)){open=false;Log("ABYSS_ODDS_CLOSED|%s",OddsLine().c_str());}
}
// 训练场: the round table's 训练用品 (m10 t607001000) raises 7437; Abyss takes it and opens
// the training page when Core says the player is in the training ground, else the game's menu (7439). The page's commands go to
// Core (training_api.h), the held 潜在能力 and the enemies up come back from it. Page shut: 7438 (the script ends), or 7439 after
// the page's 训练用品 (the script opens the game's menu).
namespace training_link {
inline training_api::RequestFn request{};inline training_api::PollFn poll{};inline ULONGLONG bindAt=0;
inline uint32_t serial=0,waiting=0;inline bool native=false;
inline bool Bind(){
    if(request&&poll)return true;
    const ULONGLONG now=GetTickCount64();if(bindAt&&now-bindAt<2000)return false;bindAt=now;
    const HMODULE core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");if(!core)return false;
    request=reinterpret_cast<training_api::RequestFn>(GetProcAddress(core,"EldenNR_TrainingRequestV1"));
    poll=reinterpret_cast<training_api::PollFn>(GetProcAddress(core,"EldenNR_TrainingPollV1"));
    Log("ABYSS_TRAINING_BIND|request=%u|poll=%u",unsigned(request!=nullptr),unsigned(poll!=nullptr));
    if(!request||!poll){request=nullptr;poll=nullptr;}
    return request&&poll;
}
inline bool Send(const training::Command& c,const std::vector<training::Held>& held){
    using D=training::Do;namespace A=training_api;
    if(c.kind==D::NativeMenu){native=true;return true;}
    if(!Bind())return false;
    A::Request q{};q.size=sizeof q;q.serial=serial+1;
    switch(c.kind){
    case D::Weapon:q.kind=A::KWeapon;q.id=c.id;q.affinity=c.affinity;q.art=c.art;for(int k=0;k<3;++k)q.affix[k]=c.affix[k];break;
    case D::Talisman:q.kind=A::KTalisman;q.id=c.id;break;
    case D::AbilityAdd:{
        q.kind=A::KAbilityAdd;q.id=training::AbilityEffect(c.id);if(!q.id)return false;
        // another level of the same ability goes: the pick takes its place
        const int line=training::AbilityLine(c.id);int n=0;
        if(line>=0)for(const auto& h:held)if(h.goods!=c.id&&n<8&&training::AbilityLine(h.goods)==line)q.drop[n++]=training::AbilityEffect(h.goods);
        break;}
    case D::AbilityRemove:q.kind=A::KAbilityRemove;q.id=training::AbilityEffect(c.id);if(!q.id)return false;break;
    case D::AbilityClear:q.kind=A::KAbilityClear;break;
    case D::EnemySpawn:
        q.kind=A::KEnemySpawn;if(!training::EnemyIds(int(c.id),q.chr,q.npc,q.think))return false;
        q.id=c.id;q.count=uint32_t(std::clamp(c.count,1,8));q.level=uint32_t(std::clamp(c.level,0,5));break;
    case D::EnemyClear:q.kind=A::KEnemyClear;break;
    default:return false;
    }
    // A Core from before the 战技 slot only takes the 21-word request: send that whenever no art is picked, and fall back to it
    // (the weapon without the art) when the Core turns the 22-word one down.
    if(!q.art)q.size=offsetof(A::Request,art);
    bool ok=request(&q)!=0;
    bool artDropped=false;
    if(!ok&&q.art){q.size=offsetof(A::Request,art);ok=request(&q)!=0;artDropped=ok;}
    if(ok){serial=q.serial;waiting=q.serial;}
    Log("ABYSS_TRAINING_ASK|serial=%u|kind=%u|id=%u|affinity=%u|art=%u|affix=%u,%u,%u|npc=%u|count=%u|level=%u|drop0=%u|size=%u|art_dropped=%u|queued=%u",
        q.serial,q.kind,q.id,q.affinity,q.art,q.affix[0],q.affix[1],q.affix[2],q.npc,q.count,q.level,q.drop[0],q.size,unsigned(artDropped),unsigned(ok));
    return ok;
}
inline void Show(const training_api::View& v){
    auto& tr=gCore.tr;
    tr.held.clear();
    for(uint32_t i=0;i<v.heldN&&i<training_api::kHeldMax;++i)
        if(const uint32_t goods=training::AbilityGoods(v.held[i][0]))tr.held.push_back({goods,int(v.held[i][1])});
    tr.onField=int(v.onField);
    if(waiting&&v.serial==waiting){
        if(v.result!=training_api::ROk)tr.Toast(v.result==training_api::ROutside?"不在训练场":"失败");
        Log("ABYSS_TRAINING_RESULT|serial=%u|result=%u|held=%u|on_field=%u",v.serial,v.result,v.heldN,v.onField);
        waiting=0;
    }
}
}  // namespace training_link
static void InstallTrainingMore();   // after HookInstallLock
static void PollTraining(){
    namespace T=npc_talk;namespace L=training_link;
    static bool open=false,primed=false;
    if(!gCore.ready||!gFlags.Ready()){primed=false;return;}
    const bool hub=AtHub();
    if(hub&&!training_more::tried)InstallTrainingMore();
    //「更多」 picked in the game's menu: the script closes that menu (MORE) and the page opens as after OPEN
    const bool more=training_more::picked.exchange(false,std::memory_order_acq_rel);
    if(more)Log("ABYSS_TRAINING_MORE|hub=%u|flag=%u",unsigned(hub),unsigned(hub&&gFlags.SetTalk(T::kFlagTrainingMore,1)));
    bool talk=more&&hub;
    if(!hub)primed=false;
    else if(!primed){primed=true;if(gFlags.Get(T::kFlagTrainingOpen)==1&&gFlags.SetTalk(T::kFlagTrainingOpen,0))Log("ABYSS_TRAINING_STALE_REQUEST");}
    else talk=(gFlags.Get(T::kFlagTrainingOpen)==1&&gFlags.SetTalk(T::kFlagTrainingOpen,0))||talk;
    if(!talk&&!open)return;
    training_api::View v{};v.size=sizeof v;
    const bool live=L::Bind()&&L::poll(&v)!=0;
    if(talk){
        const bool free=OddsPageFree();
        if(live&&v.inside&&free){
            auto& tr=gCore.tr;tr.preview=false;L::native=false;L::waiting=0;
            tr.onCommand=[](const training::Command& c){return training_link::Send(c,gCore.tr.held);};
            L::Show(v);tr.Open();
            gCreditsOwnsInput=true;open=true;
            gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);
            Log("ABYSS_TRAINING_OPEN|held=%u|on_field=%u",v.heldN,v.onField);
        }else{
            const bool ok=gFlags.SetTalk(free?T::kFlagTrainingNative:T::kFlagTrainingClosed,1);
            Log("ABYSS_TRAINING_NATIVE|core=%u|inside=%u|page_free=%u|flag=%u",unsigned(live),unsigned(v.inside),unsigned(free),unsigned(ok));
        }
    }
    if(!open)return;
    if(live)L::Show(v);
    if(!gCore.tr.Visible()&&gFlags.SetTalk(L::native?T::kFlagTrainingNative:T::kFlagTrainingClosed,1)){
        open=false;Log("ABYSS_TRAINING_CLOSED|native=%u",unsigned(L::native));
    }
}
// 希罗's two switches: 打开百科 (a pulse: open the wiki once, off the game thread) and 双持防御 (kept like the terrain levels:
// after a load the stored value is what counts, then the script's writes are saved). (renamed 左手防御): F7's 战斗 page switches it too, anywhere (the match's EMEVD follows 7442 every second), through
// EldenNR_DualGuardV1; stored in the user file (settings.ini [Npc] dual_guard), the install ini's taken over once.
static std::atomic<int> gDualShown{-1};   // what F7 shows: -1 not ready, 0 off, 1 on
static std::atomic<int> gDualAsk{-1};     // F7's switch, taken by PollSwitches
// set -1: ask; 0 / 1: switch. Returns what it is (or will be on Abyss's next frame); -1 not ready.
extern "C" __declspec(dllexport) int __cdecl EldenNR_DualGuardV1(int set){
    const int now=gDualShown.load(std::memory_order_acquire);
    if(now<0||set<0)return now;
    gDualAsk.store(set?1:0,std::memory_order_release);
    return set?1:0;
}
static int LoadDual(){
    const int mine=int(GetPrivateProfileIntW(L"Npc",L"dual_guard",-1,gUserIni.c_str()));
    if(mine>=0)return mine!=0;
    const int old=GetPrivateProfileIntW(L"Npc",L"dual_guard",0,gIni.c_str())!=0;
    if(!gUserIni.empty())WritePrivateProfileStringW(L"Npc",L"dual_guard",old?L"1":L"0",gUserIni.c_str());
    return old;
}
static void PollSwitches(){
    namespace T=npc_talk;
    static int dual=-1,written=-1;
    if(!gCore.ready||!gFlags.Ready()){written=-1;gDualAsk.store(-1,std::memory_order_release);return;}
    static bool rolling=false;
    if(gFlags.Get(T::kFlagCredits)==1&&gFlags.SetTalk(T::kFlagCredits,0)&&!gCore.credits.Active()){
        gCore.credits.Open();gCreditsOwnsInput=true;rolling=true;
        gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);
    }
    if(rolling&&!gCore.credits.Active()&&gFlags.SetTalk(T::kFlagCreditsDone,1)){   // she thanks after the roll
        rolling=false;Log("ABYSS_NPC_CREDITS_CLOSED|music=%d",gCore.credits.MusicState());
    }
    if(dual<0)dual=LoadDual();
    const int ask=gDualAsk.exchange(-1,std::memory_order_acq_rel);
    if(ask>=0&&ask!=dual){
        dual=ask;
        WritePrivateProfileStringW(L"Npc",L"dual_guard",dual?L"1":L"0",gUserIni.c_str());
        Log("ABYSS_NPC_DUAL_GUARD|on=%d|by=f7",dual);
    }
    const int have=gFlags.Get(T::kFlagDualGuard);
    // only her menu at the hub (or F7) changes it. Elsewhere the bit is put back to the stored value (the match's EMEVD
    // follows the bit, and the departure clear would otherwise switch it off)
    if(written<0||!AtHub()||ask>=0)written=(have==dual||gFlags.SetTalk(T::kFlagDualGuard,dual))?dual:-1;
    else if(have>=0&&have!=written&&AtHub()){
        written=dual=have;
        WritePrivateProfileStringW(L"Npc",L"dual_guard",dual?L"1":L"0",gUserIni.c_str());
        Log("ABYSS_NPC_DUAL_GUARD|on=%d|by=talk",dual);
    }
    gDualShown.store(dual,std::memory_order_release);
    if(gFlags.Get(T::kFlagWiki)==1&&gFlags.SetTalk(T::kFlagWiki,0)){
        const auto wiki = abyss_online::HttpsUrl(L"Wiki");
        if (!wiki.empty()) std::thread([wiki]{
            const HRESULT co=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
            const auto r=reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",wiki.c_str(),nullptr,nullptr,SW_SHOWNORMAL));
            Log("ABYSS_NPC_WIKI|result=%lld",static_cast<long long>(r));
            if(SUCCEEDED(co))CoUninitialize();
        }).detach();
    }
    static const struct{int flag;const char* kind;}probes[]={{T::kFlagProbeEarly,"early"},{T::kFlagProbeEnded,"ended"},{T::kFlagProbeTimeout,"timeout"}};
    for(const auto& p:probes)
        if(gFlags.Get(p.flag)==1&&gFlags.SetTalk(p.flag,0))Log("ABYSS_NPC_TALK_END|kind=%s",p.kind);
}
//夜咒 talent tree. 同行者's menu 「天赋树」 raises 7448; the tree
// opens full screen (same input ownership as the thank-you roll) on the local hero's page; when it closes 7449 tells her script.
// The lit nodes that are already built in game become flags 7450+ (common EMEVD keeps their marker SpEffects on the
// player; c0000.hks reads the markers). Test build: the tree has its own ini with full points.
namespace nc_tree {
constexpr int kFlagOpen=7448,kFlagClosed=7449,kUndertaker=9;   // 9 = 送葬者 in yongye_tree.h
// Each hero has a tree. The local hero index is PlayerGameData+0xC7 - 1 (0..9, or -1 until read).
// The 出击 picks, the weapons and the relic nodes (OpTree) follow it; the marker flags below are 送葬者's own nodes.
inline int localHero=-1;
struct Built{const char* name;int flag;int rank=1;};   // rank: the node's points needed (恍惚延绵 has two)
constexpr Built kBuilt[]={{"黄金闪烁",7450},{"黄金恩宠",7451},{"黄金恩宠",7452},{"未竟之葬",7453},{"安魂之触",7454},
                          {"琉璃恍惚",7455},{"鲜血恍惚",7456},   // 玻璃恍惚／猩红恍惚 → 琉璃恍惚／鲜血恍惚; 技艺 form picks (FormIs)
                          {"沉沦",7457,1},{"沉沦",7458,2},
                          // the crimson branch and the 绝招 nodes (markers 1260031..1260037)
                          {"血之狂热",7459},{"放血",7460},{"溅血",7461},{"鲜血欢愉",7462},{"鲜血献祭",7463},
                          {"殉道之誓",7464},{"终末葬仪",7465},
                          // the glass branch's key node (marker 1260074)
                          {"琉璃迸裂",7466},
                          // the glass branch (markers 1260086..1260089)
                          {"琉璃之躯",7467},{"琉璃之心",7468},{"背水",7469},{"琉璃之刃",7470},
                          // 第 2 批 力信·恍惚加成 (markers 1260095..1260099, 1260125)
                          {"宿命一击",7471},{"势如破竹",7472},{"磐石",7473},{"祝圣兵刃",7474},{"不祥重压",7475},{"黄金碎地",7476},
                          // 血焰穿刺 (marker 1260138; the crimson 绝招 package moved here from the form)
                          {"血焰穿刺",7477},
                          // 圣咏爆发 (marker 1260141; golden spears on the 绝招's hits)
                          {"黄金圣枪",7478},   // 圣枪 → 黄金圣枪 (血焰圣枪 under 鲜血恍惚 / 血焰穿刺, same flag)
                          // 锋芒 (marker 1260149), 速战 (marker 1260150; Core shortens the trance)
                          {"锋芒",7479},{"刹那恍惚",7480},
                          // 迅捷 (marker 1260153; HKS holds the synced speed row 1260154 during the trance)
                          {"狂热",7481},
                          // 第 4 批 祷告, second flag range 7064..7095 (markers 1260155..1260158)
                          {"残光绽放",7064},{"不祥圣咏",7065},{"血祭咏唱",7066},{"不祥印记",7067},
                          // 第 5 批 绝招命中 (markers 1260174..1260179), 第 6 批 感知 (markers 1260180..1260185)
                          {"贯穿重生",7068},{"不祥重锤",7069},{"神启",7070},{"收割",7071},{"猩红裁决",7072},{"救世骨矛",7073},
                          {"感知共鸣",7074},{"战意共鸣",7075},{"虔信不移",7076},{"异常共鸣",7077},{"静默祈祷",7078},{"死亡接力",7079},
                          // 追影 (marker 1260267; HKS keeps the combo count through a dodge). renames keep
                          // their flags; 黄金恩宠 = 不断咏唱 + 闪烁换位 lights both (7451, 7452)
                          {"追影",7080}};
static_assert(std::size(kBuilt)<=63,"talent mask is 64 bits; all ones means not read yet");
inline std::wstring TestIni(){return gDir+L"\\EldenNR-NightCurse-Test.ini";}
inline void TestPoints(int hero){   // full 夜烬 level for testing, written only into the tree's own test ini; opens on hero
    const std::wstring f=TestIni();const wchar_t* s=L"EldenNRNightCurse";
    if(int(GetPrivateProfileIntW(s,L"Best",-1,f.c_str()))<33)WritePrivateProfileStringW(s,L"Best",L"33",f.c_str());   // UINT: -1 read as 4294967295 previously
    wchar_t v[64]{};GetPrivateProfileStringW(s,L"Embers",L"0",v,64,f.c_str());
    if(_wcstoi64(v,nullptr,10)<99999)WritePrivateProfileStringW(s,L"Embers",L"99999",f.c_str());
    if(hero>=0)WritePrivateProfileStringW(s,L"Hero",std::to_wstring(hero).c_str(),f.c_str());
}
inline bool FormIs(const yongye::Build& b,const char* name){   // the picked option of 送葬者's 技艺 form node
    const int root=yongye::kFormRoot[kUndertaker];
    if(root<0)return false;
    const yongye::Choice& c=yongye::kChoices[yongye::kDefs[root].choice];
    const int k=b.Form(kUndertaker);
    return c.opts&&k>=0&&k<int(c.count)&&!strcmp(c.opts[k].name,name);
}
inline bool Lit(const yongye::Build& b,const char* name,int rank=1){   // 送葬者's node
    for(int id=yongye::HeroFrom(kUndertaker);id<yongye::HeroTo(kUndertaker);++id){
        if(strcmp(yongye::kDefs[id].name,name))continue;   // the base name (a crimson twin keeps its flag)
        return int(yongye::InUse(b,id))>=rank&&yongye::FormOk(b,id)&&yongye::Reachable(b,id);
    }
    return FormIs(b,name);
}
// the 出击 picks are
// the relic lines. yongye_tree.h kStartFx = per option our copy of the relic's SpEffect (carried items: base +
// count 1..3, amount x count). The game reads stateInfo 2102 at 0x673AF0 and 2105/2128 at 0x673F40, both from the
// player's live SpEffect list, right after 0x670070 refreshed the relic controller.
// The opening carry detour runs StartBeforeCarry there:
// it adds the picked rows with the controller's own add 0x3C8A40(player,id,0x10) and removes rows of ours the build no
// longer has (0x504E80(manager,id)) — only while the local hero (PlayerIns+0x5A0 -> +0xC7, heroes 1..10) is the one the set
// was read for.: the band grew to 1262500 (转职 of the other heroes, 1262400 + 10h + k).
constexpr int32_t kStartBand0=1262000,kStartBand1=1262500;
//  (壶／大壶 nodes): carried items past the first block take rows 1263000 + 4i + count.
constexpr int32_t kStartBand2=1263000,kStartBand3=1263200;
constexpr bool InStartBand(int32_t id){return (id>=kStartBand0&&id<kStartBand1)||(id>=kStartBand2&&id<kStartBand3);}
static_assert(InStartBand(1262000)&&InStartBand(1263147)&&!InStartBand(1262500)&&!InStartBand(1263200)&&!InStartBand(1262999));
//  (魔法学派 / 祷告信仰): 1263200..1263214 (7 sorcery + 7 incantation + child 1263214).
// Applied solely by RoguelikeCore via OpTree (synced 0x3C7FD0, isDisableNetSync=0); StartBeforeCarry (local 0x3C8A40) skips them.
constexpr int32_t kSchoolBand0=1263200,kSchoolBand1=1263215;
// Power-only picks also belong to Core. Only their primaries cross OpTree.
// 潜在能力倾向: 1263240 + option are no rows, only what Core reads (StyleLean.h PickBit); never added here.
constexpr bool IsLeanPick(int32_t id){return id>=1263240&&id<1263248;}   // 1263246 is free; 1263247: 跳跃攻击
constexpr bool IsSchoolSp(int32_t id){return (id>=kSchoolBand0&&id<kSchoolBand1)||id==1263222||id==1263223||IsLeanPick(id);}
static_assert(IsSchoolSp(1263222)&&IsSchoolSp(1263223)&&!IsSchoolSp(1263221)&&!IsSchoolSp(1263224));
static_assert(IsSchoolSp(1263240)&&IsSchoolSp(1263247)&&!IsSchoolSp(1263239)&&!IsSchoolSp(1263248)&&!InStartBand(1263240));
static_assert(IsSchoolSp(1263200)&&IsSchoolSp(1263213)&&IsSchoolSp(1263214)&&!IsSchoolSp(1263199)&&!IsSchoolSp(1263215));
// (tree 武器附加): option rows 1262350 + 5i are copies (stateInfo 2101). The game tags the
// starting weapon with the row id and its modifier 0x4CBDB0 adds / removes id+1..+4 by the weapon's grade
//so those rows belong to their option row: kept while it is picked, removed with it.
constexpr int32_t kAffixFrom=1262350,kAffixTo=1262400;
constexpr int32_t StartOwner(int32_t id){return id>=kAffixFrom&&id<kAffixTo?id-(id-kAffixFrom)%5:id;}
//the rows that act for the whole run - 2101 武器附加 roots (the
// starter stack keeps a root's payloads only while it is carried), 2122 潜在能力, 2123 转职. Death / revive / a new day take
// them off and no refresh puts them back, so PollTree hands them to Core, which keeps them on like the node effects. The
// others (2102 goods, 2105 战技, 2128 魔法) are read once by the refresh. Checked against the regulation by
// scripts/tree/start_keep_check.py.: 潜在能力 调香瓶／格斗术 copies 1262248／1262249.
constexpr bool StartKeep(int32_t id){
    return (id>=kAffixFrom&&id<kAffixTo&&(id-kAffixFrom)%5==0)||(id>=1262210&&id<=1262249)||(id>=1262340&&id<=1262342)||
           (id>=1262400&&id<kStartBand1);
}
static_assert(StartKeep(1262350)&&!StartKeep(1262351)&&StartKeep(1262395)&&StartKeep(1262210)&&StartKeep(1262249)&&!StartKeep(1262250)&&StartKeep(1262341)&&StartKeep(1262483)&&
              !StartKeep(1262001)&&!StartKeep(1262300)&&!StartKeep(1262324)&&!StartKeep(1262500));
static_assert(StartOwner(1262350)==1262350&&StartOwner(1262354)==1262350&&StartOwner(1262399)==1262395&&StartOwner(1262342)==1262342&&
              StartOwner(1262400)==1262400&&StartOwner(1262403)==1262403);
constexpr int kNativeUndertaker=10;
constexpr uintptr_t kRvaAddEffect=0x3C8A40,kRvaRemoveEffect=0x504E80;
inline SRWLOCK startLock=SRWLOCK_INIT;
inline int32_t startIds[128]{};
inline int startCount=-1;   // -1 = no build read yet: leave the player's rows alone
inline int startHero=-1;    // the hero (0..9) startIds / startGear were read for
inline int StartFx(const yongye::Build& b,int hero,int32_t* out,int max){
    int n=0;
    for(int i=0;i<yongye::kStartFxCount&&n<max;++i){
        const yongye::StartFx& r=yongye::kStartFx[i];
        const int id=r.slot;
        if(id<yongye::HeroFrom(hero)||id>=yongye::HeroTo(hero)||!b.v[id])continue;
        const yongye::Choice* c=yongye::ChoiceIn(yongye::kDefs[id]);
        if(!c||r.opt>=c->count||!yongye::FormOk(b,id)||!yongye::Reachable(b,id)||!yongye::GearOk(b,id,r.opt))continue;
        const int t=yongye::Taken(*c,b.v[id],r.opt);
        if(t<=0)continue;
        // the pouch's row adds one pouch whatever its amount (a fresh 10055 stack
        // is clamped to maxNum 1), so count t = its rows 1..t, one pouch each, one more bar slot each
        bool each=false;for(int k=0;k<yongye::kCarryCount;++k)each|=yongye::kCarry[k].slot==r.slot&&yongye::kCarry[k].opt==r.opt&&yongye::kCarry[k].pouch;
        if(each&&c->kind==yongye::Pick::Multi){for(int k=1;k<=(t<3?t:3)&&n<max;++k)out[n++]=r.sp+k;continue;}
        out[n++]=c->kind==yongye::Pick::Multi?r.sp+(t<3?t:3):r.sp;
    }
    return n;
}
// what the 出击 gear picks write in game (kStartGear; applied by GearApply below).
//elem = the 武器附加 elements picked (bit i = option row kAffixFrom + 5i: 魔力 火 雷 圣).
// The right hand 1 weapon goes in as its 质变 row (yongye_affix_weapons.h): -25% original attack per element, +33% of whole attack as that element.
// The option rows stay on the player (their grade payloads no longer add attack); right / art logic keep the starting weapon.
struct Gear{int32_t right=-1,extra=-1,art=-1,magic=-1;int elem=0;};
inline bool SameGear(const Gear& a,const Gear& b){return a.right==b.right&&a.extra==b.extra&&a.art==b.art&&a.magic==b.magic&&a.elem==b.elem;}
inline int AffixElems(const int32_t* t,int n){
    int m=0;
    for(int j=0;j<n;++j)for(int i=0;i<4;++i)if(t[j]==kAffixFrom+5*i)m|=1<<i;
    return m;
}
inline Gear startGear{};
inline bool StartFxOf(int slot,int opt){   // the option has a relic copy (kStartFx)
    for(int i=0;i<yongye::kStartFxCount;++i)if(yongye::kStartFx[i].slot==slot&&yongye::kStartFx[i].opt==opt)return true;
    return false;
}
// (0x673F40). hero * 10000 + 战技, for the heroes' own weapons; a pair it does take after all is written twice with the same value.
inline bool ArtRefused(int hero,int art){
    static constexpr int pairs[]={10119,10207,10208,10224,10606,11028,20101,20102,20103,20106,20119,20207,20224,20501,20502,20600,20606,20607,20700,20800,21028,30207,40101,40102,40119,40224,40606,41028,50101,50102,50119,50207,50208,50224,50606,51028,60101,60102,60103,60106,60119,60224,60501,60502,60600,60606,60607,60700,60800,61028,70207,80207,90101,90102,90119,90207,90224,90606,91028};
    for(int p:pairs)if(p==hero*10000+art)return true;
    return false;
}
inline Gear StartGearOf(const yongye::Build& b,int hero){
    Gear g;
    bool artCopy=false;
    for(int i=0;i<yongye::kStartGearCount;++i){
        const yongye::StartGear& r=yongye::kStartGear[i];
        const int id=r.slot;
        if(id<yongye::HeroFrom(hero)||id>=yongye::HeroTo(hero)||!b.v[id])continue;
        const yongye::Choice* c=yongye::ChoiceIn(yongye::kDefs[id]);
        if(!c||r.opt>=c->count||!yongye::FormOk(b,id)||!yongye::Reachable(b,id)||!yongye::GearOk(b,id,r.opt))continue;
        if(yongye::Taken(*c,b.v[id],r.opt)<=0)continue;
        if(r.kind==1)g.right=r.id;else if(r.kind==2)g.extra=r.id;else if(r.kind==3){g.art=r.id;artCopy=StartFxOf(r.slot,r.opt);}else if(r.kind==4)g.magic=r.id;
    }
    // the hero's own weapon takes the 战技 through the relic copy (2105) when the option has one. 战技 100／109／114／115／504／651／802 have no vanilla relic, so no copy; those are
    // written here, as on a replaced weapon
    if((g.right<=0||g.right==yongye::kOwnWeapon[hero])&&artCopy&&!ArtRefused(hero,g.art))g.art=-1;
    if(g.extra<=0)g.magic=-1;
    return g;
}
inline bool PublishStart(const yongye::Build& b,int hero){   // true = the set changed
    int32_t t[128];const int n=StartFx(b,hero,t,128);
    Gear g=StartGearOf(b,hero);
    g.elem=AffixElems(t,n);
    AcquireSRWLockExclusive(&startLock);
    const bool changed=hero!=startHero||n!=startCount||memcmp(t,startIds,sizeof(int32_t)*size_t(n))!=0||!SameGear(g,startGear);
    memcpy(startIds,t,sizeof(int32_t)*size_t(n));startCount=n;startGear=g;startHero=hero;
    ReleaseSRWLockExclusive(&startLock);
    return changed;
}
struct StartResult{int hero=-1,want=-1,had=0,added=0,removed=0;bool fault=false;};
inline StartResult StartApply(uintptr_t player,uintptr_t image){
    StartResult r;
    int32_t want[128];int n,hero;
    AcquireSRWLockShared(&startLock);n=startCount;hero=startHero;if(n>0)memcpy(want,startIds,sizeof(int32_t)*size_t(n));ReleaseSRWLockShared(&startLock);
    r.want=n;
    if(n<0)return r;
    const bool weaponRun=abyss_starter_stack::boundRun.load()&&!abyss_starter_stack::Rebuilt();   // a rebuilt loadout needs its roots for the tag
    using AddFn=void(*)(void*,int32_t,uint32_t);using RemoveFn=void(*)(void*,int32_t);
    const auto add=reinterpret_cast<AddFn>(image+kRvaAddEffect);
    const auto remove=reinterpret_cast<RemoveFn>(image+kRvaRemoveEffect);
    __try{
        const uintptr_t data=*reinterpret_cast<const uintptr_t*>(player+0x5a0);
        const uintptr_t mgr=*reinterpret_cast<const uintptr_t*>(player+0x190);
        if(!data||!mgr)return r;
        r.hero=*reinterpret_cast<const uint8_t*>(data+0xc7);
        if(r.hero!=hero+1)n=0;   // not the hero the set was read for (yet): drop ours
        int32_t have[256];int h=0;
        for(uintptr_t node=*reinterpret_cast<const uintptr_t*>(mgr+8);node&&h<256;node=*reinterpret_cast<const uintptr_t*>(node+0x38)){
            const int32_t id=*reinterpret_cast<const int32_t*>(node+8);
            if(weaponRun && abyss_starter_stack::Payload(id))continue;
            if(InStartBand(id))have[h++]=id;
        }
        r.had=h;
        for(int i=0;i<h;++i){
            bool keep=false,seen=false;
            for(int j=0;j<n;++j)if(want[j]==StartOwner(have[i]))keep=true;   // a 2101 payload goes with its option row
            for(int j=0;j<i;++j)if(have[j]==have[i])seen=true;
            if(!keep&&!seen){remove(reinterpret_cast<void*>(mgr),have[i]);++r.removed;}
        }
        for(int j=0;j<n;++j){
            if(IsSchoolSp(want[j]) || (weaponRun && abyss_starter_stack::Bit(want[j])))continue;
            bool present=false;
            for(int i=0;i<h;++i)if(have[i]==want[j])present=true;
            if(!present){add(reinterpret_cast<void*>(player),want[j],0x10);++r.added;}
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){r.fault=true;}
    return r;
}

// every hero (their row = heroId +0xDE); a row of a hero no longer played gets its own weapons back (RestoreRows).
// 转职 rides kStartFx: copies of the 【送葬者】 stat relics (stateInfo 2123 + heroStatusModifier -> HeroStatusParam deltas).
// Weapons: the game equips the six weapon slots from the player's CharaInitParam row (0x202AA0 on init / map load; 0x7FA120
// re-equips the six slots from that row and then runs 0x670070). We write the picked weapons into the local 送葬者's row
// (right hand 1 +0x4, left hand 2 +0x10; heroId +0xDE) and, while her slots still hold an untouched opening loadout that
// differs, let 0x7FA120 re-equip. Slots = the equip inventory's weapon ids (PlayerGameData+0x1D8 +0x134; 0..5 = L1 R1 L2 R2
// L3 R3; empty = 110000). 战技 on the replaced weapon / sorcery on the 手杖 = the item instance's skill (+0x1C) / spell (+0x2C),
// written as 0x673F40 does (0x1F20D0 slot handle, 0x6A1D70 item ref, 0x6A23B0 / 0x6A23A0). The game's own 2105 / 2128 only
// touch [Hero] weapons and the first catalyst (her seal), so they keep working beside these. Evidence:
//  and re/evidence/start-relic. (Gear / StartGearOf sit before PublishStart.)
constexpr uintptr_t kRvaInitLookup=0xE88090,kRvaReequip=0x7FA120,kRvaSlotHandle=0x1F20D0,kRvaItemRef=0x6A1D70,
    kRvaSetArt=0x6A23B0,kRvaSetMagic=0x6A23A0;
constexpr int32_t kFists=110000;
struct InitRow{uintptr_t row=0;int32_t right=-1,extra=-1;};   // a row's own values before we wrote it
inline std::vector<InitRow> initRows;   // keyed by CharaInitParam row, including each outfit, not just the ten heroes
inline SRWLOCK initLock=SRWLOCK_INIT;
// Called under initLock. Never evict a patched row: we need its original weapon when the pick is cleared.
inline InitRow* RememberInitRow(InitRow original) noexcept {
    try { initRows.push_back(original);return &initRows.back(); }
    catch(...) { return nullptr; }
}
inline int32_t StartingRight(int native,int32_t original,const Gear& g){
    int32_t base=g.right>0?g.right:original;
    // Only the +0 cosmetic Scholar rapiers share the standard blade's 15 elemental rows.
    if(native==9&&g.elem>0&&(base==5760000||base==5770000||base==5780000))base=5750000;
    return yongye_affix::Weapon(base,g.elem);
}
inline uintptr_t InitRowOf(uintptr_t image,uintptr_t data){   // the row 0x7FA120 equips from
    int32_t id=*reinterpret_cast<const int32_t*>(data+0x868);
    if(id<0)id=*reinterpret_cast<const int32_t*>(data+0xE8);
    if(id<0)return 0;
    struct Ref{int32_t id,pad;uintptr_t row,spare;} ref{-1,0,0,0};
    reinterpret_cast<void(*)(Ref*,int32_t)>(image+kRvaInitLookup)(&ref,id);
    return ref.row;
}
// Writes the picked weapons into the row of `native` (heroId 1..10); returns the row's own values.
inline bool PatchInitRow(uintptr_t row,int native,const Gear& g,InitRow& own){
    if(!row||native<1||*reinterpret_cast<const uint8_t*>(row+0xDE)!=native)return false;
    bool ok=false;
    AcquireSRWLockExclusive(&initLock);
    __try{   // never leave the lock held on a fault
    InitRow* b=nullptr;
    for(auto& r:initRows)if(r.row==row){b=&r;break;}
    if(!b)b=RememberInitRow({row,*reinterpret_cast<const int32_t*>(row+4),*reinterpret_cast<const int32_t*>(row+0x10)});
    if(b){
        const int32_t right=StartingRight(native,b->right,g),extra=g.extra>0?g.extra:b->extra;
        if(*reinterpret_cast<const int32_t*>(row+4)!=right)*reinterpret_cast<volatile int32_t*>(row+4)=right;
        if(*reinterpret_cast<const int32_t*>(row+0x10)!=extra)*reinterpret_cast<volatile int32_t*>(row+0x10)=extra;
        own=*b;ok=true;
    }
    }__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
    ReleaseSRWLockExclusive(&initLock);
    return ok;
}
inline bool PatchLocalRow(uintptr_t image,uintptr_t data,int native,const Gear& g){   // PollTree: ready before the next native equip
    __try{InitRow own;return PatchInitRow(InitRowOf(image,data),native,g,own);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
//the 选角 cards followed Core's hero
// (PlayerGameData+0xC7). The hero the game itself counts as picked is the CharaInitParam row of +0x868 (-1 none), else of
// +0xE8: what it sends the room (0xDE1AD0, packet 0x2A) and equips from (0x7FA120). A pick that rebuilds the data
// (0x202AA0) sets +0xE8 / +0xC7 and clears +0x868. 0..9 = that row's heroId (+0xDE) - 1; -1 = not read.
// RELIC_SELECT_HERO logs it with +0xC7 and +0x868 while 选角 is up.
inline int PickedHero(uintptr_t image,uintptr_t data){
    __try{
        const uintptr_t row=InitRowOf(image,data);
        const int id=row?*reinterpret_cast<const uint8_t*>(row+0xDE):0;
        return id>=1&&id<=yongye::kHeroCount?id-1:-1;
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
//none of +0x868 / +0xE8 / +0xC7 moves while 选角 is up (
//  log: RELIC_SELECT_HERO stayed hero=7 for the 16 s of 选角, the run then started as 8); the pick reaches PlayerGameData
// only after the dialog closes (0xB4C410 -> 0x202AA0). The hero on screen is the dialog's own cursor, as 0x9DA010 reads it for
// packet 0x80: index = [dialog+0xDE8+0xD4] (0x781A50), 0 when outside [0, [dialog+0xEB8]); list = vfunc[0xC8], the 0x8D1F70 list
// (vtable kRvaHeroList) at +0x17B0 in HeroSelectDialog, +0x1798 in TrainingAreaHeroSelectDialog; entry = begin (+0x10) + index*0x20,
// its +0x10 -> +4 = CharaInitParam id -> row (0xE88090) -> heroId +0xDE. Static RE:
constexpr uintptr_t kRvaHeroList=0x2C48478;
constexpr size_t kHeroListAt=0x17B0,kTrainHeroListAt=0x1798;
inline int CursorHero(uintptr_t image,const void* dialog,size_t listAt){
    if(!dialog)return -1;
    __try{
        const uintptr_t d=reinterpret_cast<uintptr_t>(dialog),list=d+listAt;
        if(*reinterpret_cast<const uintptr_t*>(list)!=image+kRvaHeroList)return -1;
        const uintptr_t begin=*reinterpret_cast<const uintptr_t*>(list+0x10),end=*reinterpret_cast<const uintptr_t*>(list+0x18);
        const int32_t count=*reinterpret_cast<const int32_t*>(d+0xEB8);
        int32_t index=*reinterpret_cast<const int32_t*>(d+0xDE8+0xD4);
        if(index<0||index>=count)index=0;
        if(!begin||end<=begin||static_cast<uintptr_t>(index)>=(end-begin)/0x20)return -1;
        const uintptr_t ref=*reinterpret_cast<const uintptr_t*>(begin+static_cast<uintptr_t>(index)*0x20+0x10);
        if(!ref)return -1;
        const int32_t initId=*reinterpret_cast<const int32_t*>(ref+4);
        if(initId<0)return -1;
        struct Ref{int32_t id,pad;uintptr_t row,spare;} r{-1,0,0,0};
        reinterpret_cast<void(*)(Ref*,int32_t)>(image+kRvaInitLookup)(&r,initId);
        const int id=r.row?*reinterpret_cast<const uint8_t*>(r.row+0xDE):0;
        return id>=1&&id<=yongye::kHeroCount?id-1:-1;
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
inline int RestoreRows(int native){   // the rows of the other heroes back to their own weapons; returns how many were written
    int n=0;
    AcquireSRWLockExclusive(&initLock);
    __try{
        for(auto& r:initRows){
            if(!r.row||*reinterpret_cast<const uint8_t*>(r.row+0xDE)==native)continue;
            if(*reinterpret_cast<const int32_t*>(r.row+4)!=r.right){*reinterpret_cast<volatile int32_t*>(r.row+4)=r.right;++n;}
            if(*reinterpret_cast<const int32_t*>(r.row+0x10)!=r.extra){*reinterpret_cast<volatile int32_t*>(r.row+0x10)=r.extra;++n;}
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){n=-1;}
    ReleaseSRWLockExclusive(&initLock);
    return n;
}
inline bool OpeningWeapon(int32_t v,int32_t own,int kind){   // a weapon the opening loadout can hold in that slot
    v=yongye_affix::BaseOf(v);   // a 质变 row of a starting weapon counts as that weapon
    if(v==(own<0?kFists:own))return true;
    for(int i=0;i<yongye::kStartGearCount;++i)if(yongye::kStartGear[i].kind==kind&&yongye::kStartGear[i].id==v)return true;
    return false;
}
inline bool WriteInstance(uintptr_t image,uintptr_t equip,int index,uintptr_t setter,int32_t value){
    uint32_t handle=0;
    reinterpret_cast<void(*)(uintptr_t,uint32_t*,uint32_t)>(image+kRvaSlotHandle)(equip,&handle,uint32_t(index));
    if(!handle)return false;
    alignas(8) unsigned char ref[0x20]{};
    reinterpret_cast<void(*)(void*,const uint32_t*)>(image+kRvaItemRef)(ref,&handle);
    if(!*reinterpret_cast<const uintptr_t*>(ref+8))return false;
    reinterpret_cast<void(*)(void*,int32_t)>(image+setter)(ref,value);
    return true;
}
inline bool reequipping=false;   // game thread only: 0x7FA120 runs 0x670070 again, which comes back here
enum GearAction{GearNone=0,GearSet=1,GearReequip=2,GearLooted=3,GearNoRow=4};
struct GearResult{int action=GearNone,init=-1,art=0,magic=0;int32_t slots[6]{};bool fault=false;};
inline GearResult GearApply(uintptr_t image,uintptr_t data,bool mayReequip){
    GearResult r;
    Gear g;int ready,hero;
    AcquireSRWLockShared(&startLock);g=startGear;ready=startCount;hero=startHero;ReleaseSRWLockShared(&startLock);
    if(ready<0||hero<0)return r;
    __try{
        r.init=*reinterpret_cast<const int32_t*>(data+0x868);if(r.init<0)r.init=*reinterpret_cast<const int32_t*>(data+0xE8);
        const uintptr_t row=InitRowOf(image,data);
        InitRow own;
        if(!PatchInitRow(row,hero+1,g,own)){r.action=GearNoRow;return r;}
        const uintptr_t equip=data+0x1D8;
        const int32_t* cur=reinterpret_cast<const int32_t*>(equip+0x134);
        auto at=[row](size_t o){const int32_t v=*reinterpret_cast<const int32_t*>(row+o);return v<0?kFists:v;};
        const int32_t want[6]={at(0xC),at(0x4),at(0x10),at(0x8),at(0x18),at(0x14)};
        bool same=true;
        for(int i=0;i<6;++i){r.slots[i]=cur[i];same=same&&cur[i]==want[i];}
        if(same){
            r.action=GearSet;
            if(g.art>0)r.art=WriteInstance(image,equip,1,kRvaSetArt,g.art)?1:-1;
            if(g.magic>0){r.magic=-1;for(int i=0;i<6;++i)if(cur[i]==g.extra){r.magic=WriteInstance(image,equip,i,kRvaSetMagic,g.magic)?1:-1;break;}}
        }else if(mayReequip&&!reequipping&&cur[0]==want[0]&&cur[3]==want[3]&&cur[4]==want[4]&&cur[5]==want[5]&&
                 OpeningWeapon(cur[1],own.right,1)&&OpeningWeapon(cur[2],own.extra,2)){
            r.action=GearReequip;
            reequipping=true;
            reinterpret_cast<void(*)()>(image+kRvaReequip)();
            reequipping=false;
        }else r.action=GearLooted;   // the hero holds something the opening loadout never gives: leave her weapons alone
    }__except(EXCEPTION_EXECUTE_HANDLER){reequipping=false;r.fault=true;}
    return r;
}
// OpStart reruns the refresh at the hub and the 2102 consumer gives the goods again. It
// first takes off the goods it gives itself (EquipParamGoods +0x6F bit 1 = showLogCondType, set on nearly all, the pouch 10055
// too) with the loop below; the 出击 goods without that bit (稚幼祖灵头部／恶兆幼子像／王室恶兆幼子像) would pile up, so at the
// hub those go first, the same way. scripts/tree/start_goods_check.py checks this list against the regulation.
// the 壶 node adds ten pots without the bit (粪便／苍蝇／结冰／毒／诱敌／引兽／火山／催眠／怨魂／腐败).
// the 油脂 node's ERR batch-3 greases without it: 骤死 1380, 癫火 1390, 永眠 2001450, 龙飨 2001480. 扇形暗器 1750.
constexpr int32_t kStartGoodsKept[]={330,340,360,370,390,391,600,640,650,670,1380,1390,1750,3000,3010,3011,2001450,2001480};
constexpr uintptr_t kRvaInvList=0x1F29C0,kRvaListCount=0x1F5A60,kRvaInvEntry=0x1F2340,kRvaInvRemove=0x1F2B60;
inline int ClearStartGoods(uintptr_t image,uintptr_t data){   // stacks taken off (-1: fault)
    int n=0;
    __try{
        void* inv=reinterpret_cast<void*>(data+0x1D8);
        const uintptr_t list=reinterpret_cast<uintptr_t(*)(void*)>(image+kRvaInvList)(inv);
        const int count=reinterpret_cast<int(*)(uintptr_t)>(image+kRvaListCount)(list);
        for(int i=0;i<count;++i){
            uint32_t out[2]{};
            const uint32_t* e=reinterpret_cast<const uint32_t*(*)(void*,uint32_t*,int)>(image+kRvaInvEntry)(inv,out,i);
            if(!e||(*e&0xF0000000u)!=0x40000000u)continue;
            const int32_t id=int32_t(*e&0x0FFFFFFFu);
            bool ours=false;for(const int32_t g:kStartGoodsKept)ours|=g==id;
            if(!ours)continue;
            reinterpret_cast<void(*)(void*,int,int,int)>(image+kRvaInvRemove)(inv,i,1,0);
            ++n;
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
    return n;
}
// The 技艺 name / 简介 / 说明 the game shows follow the tree's
// form. HeroParam row 10 (送葬者) holds the text ids at +0x1C title, +0x20 summary, +0x90 description (row getter 0xE785B0, same
// shape as the CharaInit one). 猩红恍惚 / 玻璃恍惚 point at our CL_MenuText_dlc01 entries
// (make_prepare.py FMG, 98988350..98988355); 恍惚 gets the row's own ids back. Text already on screen keeps its old string.
constexpr uintptr_t kRvaHeroLookup=0xE785B0;
inline int32_t heroTextOwn[3]{};
inline bool heroTextHave=false;
inline int ApplySkillText(uintptr_t image,int form){   // form 0 恍惚, 1 猩红恍惚, 2 玻璃恍惚; returns the title id now set (-1: none)
    __try{
        struct Ref{int32_t id,pad;uintptr_t row,spare;} ref{-1,0,0,0};
        reinterpret_cast<void(*)(Ref*,int32_t)>(image+kRvaHeroLookup)(&ref,kNativeUndertaker);
        if(!ref.row)return -1;
        volatile int32_t* at[3]={reinterpret_cast<int32_t*>(ref.row+0x1C),reinterpret_cast<int32_t*>(ref.row+0x20),reinterpret_cast<int32_t*>(ref.row+0x90)};
        if(!heroTextHave){for(int i=0;i<3;++i)heroTextOwn[i]=*at[i];heroTextHave=true;}
        for(int i=0;i<3;++i){
            const int32_t want=form==1?98988350+i:form==2?98988353+i:heroTextOwn[i];
            if(*at[i]!=want)*at[i]=want;
        }
        return *at[0];
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
// 执行者's HeroParam row 8 follows his own tree's picks on this machine. 技艺 = 冷却 (+0x74), its texts and
// icon (+0x24), 绝招 = 量表 (+0x70), its texts and icon (+0x30), 能力 = its texts (title, summary, description, the type-8 alternate
// title). Texts: CL_MenuText_dlc01 98988360..78 (scripts/tree/exec_fmg.ps1): the native side = the official menu_dlc01's (the Malenia
// mod wrote hers over the vanilla ids), hers = her titles / 技艺 and 绝招 summaries from the mod and our descriptions (the mod's
// only said). Icons: hers = 47916 / 47917 (private atlas SB_MenuIcon_Malenia_).
// The regulation row holds her 20 s cooldown, read once; the native 技艺 has none (vanilla 0 s).
// 量表: 兽 1300 (the package's value, the regulation row keeps it), 水鸟回旋 1000.
//her 技艺 / 能力 titles are 「水鸟架势」／「玛莲妮亚意志」 (98988379 / 98988380, not the mod's 411017 / 415017).
constexpr int kNativeExecutor=8,kExecutor=7;   // HeroParam row / yongye_tree.h hero
struct ExecPart{int off[4];int32_t native[4],hers[4];int iconOff;int32_t iconNative,iconHers;};
constexpr ExecPart kExecPart[3]={
    {{0x1C,0x20,0x8C,0xA0},{98988360,98988361,98988362,98988369},{98988379,412007,98988375,98988372},0x24,41157,47916},   // 技艺: 妖刀 / 水鸟架势
    {{0x28,0x2C,0x90,0xA4},{98988363,98988364,414107,98988370},{413017,414007,98988378,98988373},0x30,41207,47917},     // 绝招: 熔炉百相之兽 / 水鸟回旋
    {{0x7C,0x80,0x94,0x9C},{98988366,98988367,98988368,98988371},{98988380,98988376,98988377,98988374},-1,0,0}};         // 能力: 不屈 / 玛莲妮亚意志
constexpr float kGaugeBeast=1300.f,kGaugeWaterfowl=1000.f;
inline float execOwnCool=0;inline bool execHave=false;
inline int ApplyExecutorParam(uintptr_t image,bool skill,bool ult,bool pass){   // true = 玛莲妮亚's; returns the skill title id (-1: none)
    __try{
        struct Ref{int32_t id,pad;uintptr_t row,spare;} ref{-1,0,0,0};
        reinterpret_cast<void(*)(Ref*,int32_t)>(image+kRvaHeroLookup)(&ref,kNativeExecutor);
        if(!ref.row)return -1;
        volatile float* gauge=reinterpret_cast<float*>(ref.row+0x70);volatile float* cool=reinterpret_cast<float*>(ref.row+0x74);
        if(!execHave){execOwnCool=*cool;execHave=true;}
        const bool mine[3]={skill,ult,pass};
        for(int p=0;p<3;++p){
            const ExecPart& e=kExecPart[p];
            for(int i=0;i<4;++i){
                volatile int32_t* at=reinterpret_cast<int32_t*>(ref.row+e.off[i]);
                const int32_t want=mine[p]?e.hers[i]:e.native[i];
                if(*at!=want)*at=want;
            }
            if(e.iconOff>=0){
                volatile int32_t* at=reinterpret_cast<int32_t*>(ref.row+e.iconOff);
                const int32_t want=mine[p]?e.iconHers:e.iconNative;
                if(*at!=want)*at=want;
            }
        }
        const float g=ult?kGaugeWaterfowl:kGaugeBeast,c=skill?execOwnCool:0.f;
        if(*gauge!=g)*gauge=g;
        if(*cool!=c)*cool=c;
        return *reinterpret_cast<const int32_t*>(ref.row+0x1C);
    }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}
}
static void StartBeforeCarry(void* actor,uintptr_t caller){
    // only the relic refresh's own call (0x670070 -> 0x673AF0, local player); other callers keep the engine's behaviour
    const uintptr_t image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if(caller!=image+abyss_opening_contract::carryCallerReturn)return;
    // A character or hub reload
    // reads PlayerGameData+0xC7 as 1 for 5..17 s on PollTree's thread, so PollTree published 追踪者's empty set and this refresh
    // dropped every pick as "another hero"; nothing refreshed after the load, only the weapon's own 2101 tag (the last 附加) was
    // left. The refresh's own hero byte is the truth: publish that hero's set here, on the game thread, before applying.
    if(gCore.ready){
        uintptr_t data=0;uint8_t id=0;
        if(abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,data)&&data&&
           abyss_menu::Read(abyss_menu::ReadProcess,nullptr,data+0xc7,id)&&id>=1&&id<=yongye::kHeroCount&&id-1!=nc_tree::startHero){
            const bool changed=nc_tree::PublishStart(gCore.yy.progress.build[id-1],id-1);
            Log("ABYSS_NC_START_SYNC|hero=%d|count=%d|changed=%d",id-1,nc_tree::startCount,int(changed));
        }
    }
    if(AtHub()){   // OpStart's refresh gives the 出击 goods again
        uintptr_t data=0;
        if(abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,data)&&data){
            const int c=nc_tree::ClearStartGoods(image,data);
            if(c)Log("ABYSS_NC_START_GOODS_CLEAR|stacks=%d",c);
        }
    }
    const nc_tree::StartResult r=nc_tree::StartApply(reinterpret_cast<uintptr_t>(actor),image);
    static int quiet=0;
    if(r.fault||r.added||r.removed||quiet<4){++quiet;
        Log("ABYSS_NC_START|hero=%d|want=%d|had=%d|added=%d|removed=%d|fault=%u|native_add=3C8A40|before_673AF0",r.hero,r.want,r.had,r.added,r.removed,unsigned(r.fault));}
    // 初始武器 / 额外初始武器 / 战技 / 魔法 on the local player (0x670070 itself returns early for anyone else). The re-equip
    // 0x7FA120 works on GameDataMan+8, so it only runs when that is this actor's data.: the hero the set was read for.
    if(r.hero<1||r.hero!=nc_tree::startHero+1)return;
    uintptr_t data=0,manager=0,mine=0;
    if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,data)||!data)return;
    const bool same=abyss_menu::Read(abyss_menu::ReadProcess,nullptr,image+abyss_native_contract::managerRva,manager)&&manager&&
        abyss_menu::Read(abyss_menu::ReadProcess,nullptr,manager+abyss_native_contract::managerDataOffset,mine)&&mine==data;
    const nc_tree::GearResult gr=nc_tree::GearApply(image,data,same&&(!abyss_starter_stack::liveRun.load()||abyss_starter_stack::Rebuilt()));
    static int lastAction=-1,gearLogs=0;
    if(gr.action!=nc_tree::GearNone&&(gr.fault||gr.action!=nc_tree::GearSet||gr.action!=lastAction||gr.art<0||gr.magic<0||gearLogs<6)){++gearLogs;
        Log("ABYSS_NC_GEAR|action=%d|init=%d|slots=%d,%d,%d,%d,%d,%d|right=%d|extra=%d|art=%d:%d|magic=%d:%d|fault=%u",gr.action,gr.init,
            gr.slots[0],gr.slots[1],gr.slots[2],gr.slots[3],gr.slots[4],gr.slots[5],nc_tree::startGear.right,nc_tree::startGear.extra,
            nc_tree::startGear.art,gr.art,nc_tree::startGear.magic,gr.magic,unsigned(gr.fault));}
    lastAction=gr.action;
}
namespace tree_record{void Note(int,const yongye::Progress&);}   // tree_record.h (included at the end of yongye_ui.cpp)
// 方案 套用 (relic_plan.inc) wrote a build: publish it as when the tree closes
static bool gPlanTreeApplied=false;
static void PollTree(){
    namespace N=nc_tree;
    static bool open=false;static ULONGLONG checkAt=0;static unsigned long long want=~0ull;
    if(!gCore.ready||!gFlags.Ready()){want=~0ull;return;}
    const uintptr_t image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto local=abyss_player_level::Inspect(image);
    if(local.valid){   // the hero being played (1..10 at PlayerGameData+0xC7)
        uint8_t id=0;
        if(abyss_menu::Read(abyss_menu::ReadProcess,nullptr,local.data+0xc7,id)&&id>=1&&id<=yongye::kHeroCount&&id-1!=N::localHero){
            Log("ABYSS_NC_TREE_HERO|hero=%d|was=%d",id-1,N::localHero);
            N::localHero=id-1;
        }
    }
    if(gFlags.Get(N::kFlagOpen)==1&&gFlags.SetTalk(N::kFlagOpen,0)&&!gCore.yy.Visible()&&!gCore.credits.Active()){
        N::TestPoints(N::localHero);
        gCore.yy.Open();gCore.yy.DebugTab(1);
        gCreditsOwnsInput=true;open=true;
        gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);
        Log("ABYSS_NC_TREE_OPEN|hero=%d|level_embers=%lld",gCore.yy.hero,gCore.yy.progress.embers);
    }
    bool closed=false;   // this pass publishes what the tree just saved
    if(open&&!gCore.yy.Visible()&&gFlags.SetTalk(N::kFlagClosed,1)){open=false;want=~0ull;closed=true;Log("ABYSS_NC_TREE_CLOSED");}
    if(gPlanTreeApplied&&!gCore.yy.Visible()){gPlanTreeApplied=false;want=~0ull;closed=true;Log("ABYSS_PLAN_TREE_APPLIED");}
    if(gCore.yy.Visible())return;
    const ULONGLONG now=GetTickCount64();
    if(want!=~0ull&&now<checkAt)return;
    checkAt=now+500;
    if(want==~0ull)gCore.yy.Reload();
    const int hero=N::localHero;
    if(hero<0)return;   // nothing read yet: leave flags, picks and rows as they are
    tree_record::Note(hero,gCore.yy.progress);   // 战绩: the tree the DM writes into the record (tree_record.h)
    unsigned long long mask=0;   // 64 bits (flags 7450..7481, 7064..7095);: 送葬者's nodes, off on another hero
    if(hero==N::kUndertaker)
        for(size_t i=0;i<std::size(N::kBuilt);++i)if(N::Lit(gCore.yy.progress.build[hero],N::kBuilt[i].name,N::kBuilt[i].rank))mask|=1ull<<i;
    bool ok=true;
    for(size_t i=0;i<std::size(N::kBuilt);++i){
        const int on=int((mask>>i)&1ull);
        if(gFlags.Get(N::kBuilt[i].flag)!=on)ok=gFlags.SetTalent(N::kBuilt[i].flag,on!=0)&&ok;
    }
    if(ok&&mask!=want){want=mask;Log("ABYSS_NC_TALENTS|mask=%llX",mask);}
    const auto& build=gCore.yy.progress.build[hero];
    if(N::PublishStart(build,hero)){   // the 出击 picks for the opening carry detour
        // closed with other picks -> at the hub Core reruns the
        // game's relic refresh (OpStart), which comes back through StartBeforeCarry; a run only loads them.
        if(closed)gCore.rl.AskStart();
        char ids[512]{};int at=0;
        for(int i=0;i<N::startCount&&at<480;++i)at+=snprintf(ids+at,sizeof(ids)-size_t(at),i?",%d":"%d",N::startIds[i]);
        // no RestoreRows here any more: a reload's transient hero put the played hero's row back to its own weapons just
        // before the load equipped from it. Another hero's patched row is never used by this player (teammates equip from their
        // own machine); a hero's own row is rewritten from its picks when it is played again.
        const int restored=0;
        Log("ABYSS_NC_START_SET|hero=%d|count=%d|ids=%s|right=%d|extra=%d|art=%d|magic=%d|elem=%d|restored=%d",hero,N::startCount,ids,
            N::startGear.right,N::startGear.extra,N::startGear.art,N::startGear.magic,N::startGear.elem,restored);
    }
    {   // the picked nodes that hang a hero relic's effect go to Core (OpTree), which applies them like 自制 lines
        uint32_t ae[64];uint32_t n=0;
        for(int i=0;i<yongye::kNodeFxCount&&n<64;++i){
            const int id=yongye::kNodeFx[i].slot;
            if(id<yongye::HeroFrom(hero)||id>=yongye::HeroTo(hero))continue;
            if(int(yongye::InUse(build,id))>=1&&yongye::FormOk(build,id)&&yongye::Reachable(build,id)){const int v=yongye::kNodeFx[i].ae;ae[n++]=v<0?0x80000000u|uint32_t(-v):uint32_t(v);}   // <0: a bare SpEffect
        }
        for(int i=0;i<yongye::kPickFxCount&&n<64;++i){   // a pick's option in use (执行者's 玛莲妮亚 picks)
            const yongye::PickFx& f=yongye::kPickFx[i];
            if(f.slot<yongye::HeroFrom(hero)||f.slot>=yongye::HeroTo(hero))continue;
            if(build.Pick(f.slot)==f.opt)ae[n++]=0x80000000u|uint32_t(f.sp);
        }
        {int32_t t[128];const int k=N::StartFx(build,hero,t,128);   // the 出击 rows that act for the whole run
         for(int i=0;i<k&&n<64;++i)if(N::StartKeep(t[i])||N::IsSchoolSp(t[i]))ae[n++]=0x80000000u|uint32_t(t[i]);}
        gCore.rl.SetTree(hero,ae,n);
    }
    {   // write the picks into the local hero's CharaInitParam row now, so a native equip (map load) already uses them
        N::Gear g;AcquireSRWLockShared(&N::startLock);g=N::startGear;ReleaseSRWLockShared(&N::startLock);
        if(local.valid)(void)N::PatchLocalRow(image,local.data,hero+1,g);
        const auto& b=gCore.yy.progress.build[N::kUndertaker];   // 送葬者's 技艺 text follows her own build
        const int form=N::FormIs(b,"鲜血恍惚")?1:N::FormIs(b,"琉璃恍惚")?2:0;
        static int textForm=-1;
        const int title=N::ApplySkillText(image,form);
        if(form!=textForm&&title>=0){textForm=form;Log("ABYSS_NC_SKILL_TEXT|form=%d|title=%d|hero_param=10",form,title);}
        const auto& eb=gCore.yy.progress.build[N::kExecutor];   // 执行者's row follows his own build
        const int picks=(eb.Form(N::kExecutor)==1?1:0)|(eb.Ult(N::kExecutor)==1?2:0)|(eb.Pass(N::kExecutor)==1?4:0);
        static int execPicks=-1;
        const int execTitle=N::ApplyExecutorParam(image,(picks&1)!=0,(picks&2)!=0,(picks&4)!=0);
        if(picks!=execPicks&&execTitle>=0){execPicks=picks;Log("ABYSS_NC_EXECUTOR_PARAM|picks=%d|title=%d|hero_param=8",picks,execTitle);}
    }
}
static void PollNpc(){
    namespace T=npc_talk;
    static T::Director director{uint32_t(GetTickCount64())*2654435761u};
    static bool met=false,metRead=false,runLive=false;
    static int outcome=0;static ULONGLONG checkAt=0;
    static T::Director::Result result=T::Director::Result::None;
    static std::wstring metIni;
    PollOdds();
    PollTraining();
    PollSwitches();
    PollTree();
    if(!gCore.ready||!gFlags.Ready())return;
    if(metIni!=gProgressIni){metIni=gProgressIni;metRead=!metIni.empty();met=metRead&&GetPrivateProfileIntW(L"Npc",L"welcomed",0,metIni.c_str())!=0;}
    // The expedition's outcome, answered on the first talk back at the hub. As in ExpeditionSession, a run
    // counts once a day is live with the result flags cleared (they keep the last run's result until then);
    // a run that ends with neither (left early) counts as lost.
    const int hub=gFlags.Get(abyss::kHubFlag);
    if(hub==0){
        const int won=gFlags.Get(abyss::kWonFlag),lost=gFlags.Get(abyss::kLostFlag);
        const bool day=gFlags.Get(abyss::kDay1Flag)==1||gFlags.Get(abyss::kDay2Flag)==1||gFlags.Get(abyss::kDay3Flag)==1;
        if(!runLive){if(day&&won==0&&lost==0){runLive=true;outcome=0;}}
        else if(won==1)outcome=1;else if(lost==1&&!outcome)outcome=2;
    }else if(hub==1&&runLive){runLive=false;result=outcome==1?T::Director::Result::Won:T::Director::Result::Lost;}
    if(hub!=1)return;
    const int part=T::Director::PartOfDay();
    if(gFlags.Get(T::kFlagSaid)==1){
        const int line=director.Choose(met,result,part);   // the line the script read
        const auto& l=npc_lines::kLines[line];
        director.Commit(line,part);
        result=T::Director::Result::None;
        if(l.pool==npc_lines::Pool::First&&!met){
            met=true;
            if(metRead)WritePrivateProfileStringW(L"Npc",L"welcomed",L"1",metIni.c_str());
        }
        const bool cleared=gFlags.SetTalk(T::kFlagSaid,false);
        Log("ABYSS_NPC_SAID|line=%s|pool=%u|part=%d|cleared=%u",l.key,unsigned(l.pool),part,unsigned(cleared));
        checkAt=0;
    }
    // announce the next line (re-read a few times a second: a load or the script may have changed the bits)
    if(const ULONGLONG now=GetTickCount64();now>=checkAt){
        checkAt=now+250;
        const int want=director.Choose(met,result,part)+1;
        int have=0;
        for(int b=0;b<T::kLineBits;++b)have|=(gFlags.Get(T::kFlagLineBit0+b)==1)<<b;
        if(have!=want){
            bool ok=true;
            for(int b=0;b<T::kLineBits;++b)ok=gFlags.SetTalk(T::kFlagLineBit0+b,(want>>b)&1)&&ok;
            Log("ABYSS_NPC_NEXT|line=%s|was=%d|flags=%u",npc_lines::kLines[want-1].key,have,unsigned(ok));
        }
    }
}
// A teammate's press on the 永夜 row (abyss_departure::HookConfirm, game thread) opens the screen in
// teammate mode: the owner's live values, read-only, plus suggestions when the room is on.
static std::atomic<bool> gMemberEntryAsked{false};
static std::uintptr_t gMemberReadyList=0;   // render thread: the list a teammate's 准备 goes to (0 = none)
static void MemberReadyFromRoom(){
    const auto list=gMemberReadyList;if(!list)return;
    abyss_departure::runtime.memberReadyAt=GetTickCount64();abyss_departure::runtime.memberReady=list;
    Log("ABYSS_MEMBER_READY_ASKED|dialog=%p|token=%u|native_update_thread_dispatch=1",reinterpret_cast<void*>(list),gRemoteSessionToken.load());
}
static void MemberRoomEntry(std::uintptr_t dialog){
    const bool client=gClient;
    const bool asked=client&&abyss_entry::runtime.RequestMember(dialog);
    if(asked)gMemberEntryAsked=true;
    Log("ABYSS_MEMBER_ENTRY|asked=%u|client=%u|room=%u",unsigned(asked),unsigned(client),unsigned(gPartyRoomEnabled));
}
// The invitation's key, or a click on its card / badge: the teammate screen (read-only, the owner's
// live values, suggestions) anywhere at the hub, not only from the 永夜 row of the expedition list.
// A teammate follows the owner's page (its draft, else its armed proposal); the owner and a solo
// player open the screen of the row they pressed.
static bool CurseRoomForMember(){
    const auto s=abyss_party_net::net.Read();
    if(s.draftSeen&&s.draft.open)return s.draft.curse;
    const auto c=abyss_coop::runtime.Read();
    if(c.packet.token&&c.packet.stage!=abyss_coop::Stage::Off&&!c.terminal)return c.packet.curse.on;
    return s.draftSeen&&s.draft.curse;
}
static void OpenSortieScreen(bool pressedCurse){
    const bool curse=gClient?CurseRoomForMember():pressedCurse;
    if(curse){gCore.sy.client=gClient;gCore.sy.Open();}
    else gCore.ui.Open(kModeWalk);
    Log("ABYSS_SORTIE_SCREEN|screen=%s|client=%u|pressed_curse=%u",curse?"shenyuan":"yongye",unsigned(gClient),unsigned(pressedCurse));
}
static void OpenFromInvite(bool listVisible){
    const bool ok=gClient&&(gPartyHostOpen||gPartyChosenOpen)&&!gCore.ui.Visible()&&!gCore.sy.Visible()&&!gRun.active&&!abyss_entry::runtime.Pending();
    Log("ABYSS_PARTY_INVITE_OPEN|opened=%u|client=%u|host_open=%u|chosen=%u|list_visible=%u|pad=%u",unsigned(ok),unsigned(gClient),
        unsigned(gPartyHostOpen),unsigned(gPartyChosenOpen),unsigned(listVisible),unsigned(gInvitePadHints));
    if(!ok)return;
    OpenSortieScreen(false);gUiVisible=true;
    abyss_entry::runtime.uiOwnsInput=true;
    gWindowInput.DiscardPresses();
    if(oClipCursor)oClipCursor(nullptr);
}
static void PadTick();
// The owner's 永夜 party has reached the run's expedition lobby, and a member's receipt for the run
// still has not come (that member's Abyss never got Present, so it never armed and ran
// the run on plain 深夜). Only a hint, once per run; leaving or waiting stays the owner's call.
// Receipts also travel over Steam P2P (abyss_coop_p2p.h), so stalled lobby
// metadata alone does not trigger this hint.

// Until the wait counted from the owner's arrival in the expedition lobby (the moment the party veil starts),
// not from the departure; since then a seat unanswered there is judged after the map (below).
//  LAN diagnostics, two hints in one evening and both false: while
// the owner waited in the room after the pick, members dropped in and out of it, and members who had
// joined seconds before the pick never answered there; every seat's receipt then came within 2.6 s of
// the expedition lobby, before HeroSelect (about 8.8 s after it). A run that has had every seat's
// receipt there is settled: loading the map pauses receipts for ~10 s.
static std::string PeerNotReadyHint(int missing){
    const char* who=missing>1?"他们":"他";
    return std::to_string(missing)+"位队友没连上"+(gCommitCurse.on?"深渊":"永夜")+"，出发后"+who+"是普通深夜。建议发诊断给制作组喵";
}
static constexpr ULONGLONG kPeerNotReadyHintMs=10000;
//a seat still unanswered at the expedition lobby is judged 10 s
//after the map, not 10 s after the lobby. the member's receipt was missing for the lobby's
// 10 s, came during the load and for Playing 0.5 s after the owner's scene_confirmed; he played 深渊
// while the owner had been told he was on plain 深夜.
static void PumpPeerNotReadyHint(){
    static std::uint32_t settled=0,watched=0,pending=0;static ULONGLONG since=0;
    const auto token=gHostSessionToken.load();auto& native=abyss_departure::runtime;
    // The same departure the party veil plays for (OnPresent), still before the map is confirmed.
    const bool departing=token&&gCommitted&&!gClient&&!gRun.confirmed&&gCommitSerial&&native.serial.load()==gCommitSerial&&
        native.dispatchState.load()==2&&(native.phase.load()==abyss_departure::Phase::Submitted||native.acceptedAt.load());
    // That departure's world is up: the owner's run is confirmed outside the hub.
    const bool loaded=token&&pending==token&&!gClient&&gRun.active&&gRun.confirmed&&!gRun.client;
    if((!departing&&!loaded)||settled==token)return;
    const auto coop=abyss_coop::runtime.Read();
    if(!coop.party.Valid()||coop.party.GetRole()!=abyss_coop::Role::Host||coop.packet.token!=token||
        coop.uncertain||coop.suspended||coop.terminal)return;
    if(!coop.nativeLive||!coop.packet.expedition||coop.party.lobby!=coop.packet.expedition)return;
    // Every roster seat is here and has answered (the owner may be first in the lobby; a seat that
    // left for good is judged on who is here when the wait ends).
    const int missing=coop.party.count-coop.acked;
    const bool all=missing<=0&&coop.party.count>=int(coop.packet.rosterCount);
    if(departing){if(all)settled=token;else pending=token;return;}
    const ULONGLONG now=GetTickCount64();
    if(watched!=token){watched=token;since=now;}
    if(all){
        settled=token;
        Log("ABYSS_PEER_READY_AFTER_LOAD|token=%u|lobby=%llu|members=%d|acks=%d|after_map_ms=%llu",token,
            static_cast<unsigned long long>(coop.party.lobby),coop.party.count,coop.acked,static_cast<unsigned long long>(now-since));
        return;
    }
    if(now-since<kPeerNotReadyHintMs)return;
    settled=token;
    if(missing<=0)return;
    Log("ABYSS_PEER_NOT_READY_HINT|token=%u|lobby=%llu|members=%d|roster=%u|acks=%d|waited_ms=%llu|since=map",token,
        static_cast<unsigned long long>(coop.party.lobby),coop.party.count,coop.packet.rosterCount,coop.acked,static_cast<unsigned long long>(now-since));
    gCore.ui.ShowSortieHint(PeerNotReadyHint(missing).c_str());
}
// 深夜 depth. 永夜 always departs at native depth 5; plain 深夜 uses this player's pick,
// or the room owner's in a party. Only re-evaluated at the hub, so a run keeps its depth.
static void SyncDeepNightDepth(SortieState& sortie,const decltype(abyss_coop::runtime.Read())& presentationParty){
    const bool eternal=gCommitted||gPatcher.Applied()||gRun.active||gAuto.phase!=0||
        abyss_departure::runtime.OwnsFlow()||(gClient&&gCoopClientArmedToken.load());
    const unsigned host=presentationParty.party.GetRole()==abyss_coop::Role::Client?abyss_coop::runtime.HostDepth():0;
    const unsigned level=eternal?5u:host?host:gDeepDepth;
    abyss_coop::runtime.SetLocalDepth(level);
    const bool hub=sortie.visible||(gFlags.Ready()&&gFlags.Get(abyss::kHubFlag)==1);
    if(hub&&level!=abyss_deepnight::Level()){
        abyss_deepnight::SetLevel(level);
        Log("DEEPNIGHT_DEPTH|level=%u|source=%s|picked=%u|host=%u",level,eternal?"eternal":host?"host":"picked",gDeepDepth,host);
    }
    sortie.deepDepth=abyss_deepnight::Ready()?int(host?host:gDeepDepth):0;
    sortie.deepDepthFollow=host!=0;
}

// because the session poll, arming, settlement and 深夜 depth all ran inside OnPresent. When no
// Present has run them for a second (probe or renderer failed, a non-D3D12 or foreign swapchain,
// a window that stopped presenting), this thread runs the same steps under the render lock,
// without input, UI or drawing. Once Present runs them again it steps aside by itself.
static std::atomic<unsigned long long> gPresentCalls{0};
static std::atomic<ULONGLONG> gPresentLogicAt{0};
static std::atomic<ULONGLONG> gLogicInitAt{0};
static std::atomic<bool> gHeadlessLogic{false};
static constexpr ULONGLONG kHeadlessAfterMs=1000,kHeadlessBootGraceMs=20000;
//深渊's 本局诅咒 pauses through the damage meter's team pause  its exports, by module and name,
// looked up again every 2 s until found. Request(want, quiet): 1 pause the team (only when nobody has), 0 let go of this
// player's own pause; quiet: this player's banner stays hidden (the view says it). State(): -1 none to be had, 0 running,
// 1 paused by this player, 2 by someone else. A meter without them: -1, the view opens without pausing.
namespace dm_pause {
using RequestFn=int(__cdecl*)(int,int);
using StateFn=int(__cdecl*)();
static RequestFn request=nullptr;static StateFn state=nullptr;static ULONGLONG nextLookup=0;
static bool Ready(){
    if(request&&state)return true;
    const ULONGLONG now=GetTickCount64();
    if(now<nextLookup)return false;
    nextLookup=now+2000;
    const HMODULE m=GetModuleHandleW(L"NightreignDamageMeter.dll");
    if(!m)return false;
    request=reinterpret_cast<RequestFn>(reinterpret_cast<void*>(GetProcAddress(m,"DamageMeterTeamPause")));
    state=reinterpret_cast<StateFn>(reinterpret_cast<void*>(GetProcAddress(m,"DamageMeterTeamPauseState")));
    static bool logged=false;
    if(!request||!state){request=nullptr;state=nullptr;if(!logged){logged=true;Log("ABYSS_RUN_CURSES_PAUSE|provider=missing_exports");}return false;}
    Log("ABYSS_RUN_CURSES_PAUSE|provider=damage_meter");
    return true;
}
static int State(){return Ready()?state():-1;}
static int Request(int want,int quiet){return Ready()?request(want,quiet):-2;}
//  its 统计 panel steps aside while 本局诅咒 / 遗物 are open (every
// frame, so a meter that loads late still hears it); a meter without DamageMeterYield is looked up again every 2 s
using YieldFn=void(__cdecl*)(int);
static YieldFn yield=nullptr;static ULONGLONG nextYieldLookup=0;
static void GiveWay(bool on){
    if(!yield){
        const ULONGLONG now=GetTickCount64();
        if(now<nextYieldLookup)return;
        nextYieldLookup=now+2000;
        const HMODULE m=GetModuleHandleW(L"NightreignDamageMeter.dll");
        if(!m||!(yield=reinterpret_cast<YieldFn>(reinterpret_cast<void*>(GetProcAddress(m,"DamageMeterYield")))))return;
        Log("ABYSS_DM_YIELD|provider=damage_meter");
    }
    yield(on?1:0);
}
}

static void MarkPresentLogic(){
    gPresentLogicAt.store(GetTickCount64(),std::memory_order_release);
    if(gHeadlessLogic.exchange(false))Log("ABYSS_HEADLESS_LOGIC|on=0|reason=present_resumed");
}
// test-only: the local player's 无赖树 rows 1262560..1262894, the hero level
//markers 221..235 and a few native states, logged whenever the set changes, so a test run shows whether 「墓碑附近」1262815,
// the node markers and the trigger rows are on. kRaiderDiag goes false before the component is accepted.
constexpr bool kRaiderDiag=false;
static void RaiderDiagTick(){
    if(!kRaiderDiag)return;
    static ULONGLONG next=0;static unsigned lines=0;static std::vector<int> last;
    const ULONGLONG now=GetTickCount64();
    if(now<next||lines>=20000)return;
    next=now+100;
    nr_readonly::gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    std::vector<int> cur;
    auto take=[&](int first,int lastId){const auto r=nr_readonly::LocalEffectRange(first,lastId);if(!r.valid)return false;
        for(unsigned i=0;i<r.count;++i)cur.push_back(r.ids[i]);return true;};
    if(!take(1262560,1262894)||!take(221,235))return;
    for(int id:{103020,704011,704301,7310000,9489961})if(!take(id,id))return;
    std::sort(cur.begin(),cur.end());
    if(cur==last)return;
    std::string on,off;
    for(int id:cur)if(!std::binary_search(last.begin(),last.end(),id)){if(!on.empty())on+=',';on+=std::to_string(id);}
    for(int id:last)if(!std::binary_search(cur.begin(),cur.end(),id)){if(!off.empty())off+=',';off+=std::to_string(id);}
    last=cur;++lines;
    Log("ABYSS_RAIDER_DIAG|on=%s|off=%s|n=%u",on.c_str(),off.c_str(),unsigned(cur.size()));
}
static void HeadlessLogicTick(){
    const ULONGLONG init=gLogicInitAt.load();
    if(!init||GetTickCount64()-init<kHeadlessBootGraceMs)return;
    if(GetTickCount64()-gPresentLogicAt.load(std::memory_order_acquire)<kHeadlessAfterMs)return;
    std::lock_guard<std::recursive_mutex> lock(gRenderMx);
    const ULONGLONG now=GetTickCount64(),last=gPresentLogicAt.load(std::memory_order_acquire);
    if(now-last<kHeadlessAfterMs)return;  // a frame ran them while this waited for the lock
    if(!gHeadlessLogic.exchange(true))
        Log("ABYSS_HEADLESS_LOGIC|on=1|present_logic_age_ms=%llu|present_logic_ever=%u|core_ready=%u|core_failed=%u|present_calls=%llu",
            last?static_cast<unsigned long long>(now-last):0ull,unsigned(last!=0),unsigned(gCore.ready),unsigned(gCoreFailed),
            static_cast<unsigned long long>(gPresentCalls.load(std::memory_order_relaxed)));
    ++gFrameNo;  // the screen watches count in frames; this thread's frame is its 250 ms tick
    SortieState sortie=ReadSortie();
    RunPoll(false);RaiderDiagTick();
    const bool ratePage=RatePageShown();
    const bool ended=(ResultScreenSeen()&&(gRun.win||gRun.defeat))||(ratePage&&gRun.active&&gRun.confirmed);
    if(ended)RunSettle(true);
    if(gAwaitRestore&&ratePage)RestoreAbyss("post-reward progress page",!gClient);
    UpdateArming(sortie);
    SyncDeepNightDepth(sortie,abyss_coop::runtime.Read());
}
//  结算 WardrobePanel's settle shot -> the intro over it, on its clock; the
// damage meter's numbers -> 战绩 at the result screen, its table only on 伤害统计. By export (settle_abi.h); one missing = that
// part skipped. Present thread only.
#include "settle_abi.h"
namespace settle_link {
settle_abi::ShotFn shot = nullptr; settle_abi::RunFn run = nullptr; settle_abi::TableFn table = nullptr; settle_abi::OwnerFn owner = nullptr;
settle_abi::LineupFn lineup = nullptr;
// 赞: sent and read through the damage meter (DMK1 to the whole party; its list includes ours). runSeq = RunV1.seq
// of the run 战绩 shows; kudosSeen = how many of its pairs are in RelicUI already
settle_abi::SendKudosFn sendKudos = nullptr; settle_abi::KudosFn kudos = nullptr;
uint32_t runSeq = 0, kudosSeen = 0;
settle_abi::ShownFn crowned = nullptr;   // who 战绩 crowned, told once per run (told = its seq), for the launcher's record
uint32_t told = 0;
ULONGLONG lookedAt = 0;
uint32_t session = 0;
bool live = false, fresh = false;
int source = 0;                      // the running shot's: 1 Ctrl+8, 2 flag 7513
ULONGLONG teamAfter = 0;             //  a won 7513 shot ended here: 战绩 as soon as 7512 is in (not at the result screen)
void Resolve() {
    if (shot && run && table && owner && lineup && sendKudos && kudos) return;
    const ULONGLONG now = GetTickCount64();
    if (lookedAt && now - lookedAt < 2000) return;
    lookedAt = now;
    if (!shot) if (const HMODULE m = GetModuleHandleW(L"WardrobePanel.dll")) shot = reinterpret_cast<settle_abi::ShotFn>(GetProcAddress(m, settle_abi::kShotName));
    if (const HMODULE m = GetModuleHandleW(L"NightreignDamageMeter.dll")) {
        if (!run) run = reinterpret_cast<settle_abi::RunFn>(GetProcAddress(m, settle_abi::kRunName));
        if (!table) table = reinterpret_cast<settle_abi::TableFn>(GetProcAddress(m, settle_abi::kTableName));
        if (!lineup) lineup = reinterpret_cast<settle_abi::LineupFn>(GetProcAddress(m, settle_abi::kLineupName));
        if (!owner) owner = reinterpret_cast<settle_abi::OwnerFn>(GetProcAddress(m, settle_abi::kOwnerName));
        if (!sendKudos) sendKudos = reinterpret_cast<settle_abi::SendKudosFn>(GetProcAddress(m, settle_abi::kSendKudosName));
        if (!kudos) kudos = reinterpret_cast<settle_abi::KudosFn>(GetProcAddress(m, settle_abi::kKudosName));
        if (!crowned) crowned = reinterpret_cast<settle_abi::ShownFn>(GetProcAddress(m, settle_abi::kShownName));
    }
    // (an older damage meter has no 赞: looked for again every 2 s, logged once per change)
    static unsigned logged = ~0u;
    const unsigned have = unsigned(!!shot) | unsigned(!!run) << 1 | unsigned(!!table) << 2 | unsigned(!!owner) << 3 | unsigned(!!lineup) << 4 | unsigned(!!sendKudos) << 5 | unsigned(!!kudos) << 6;
    if (have && have != logged) {
        logged = have;
        Log("SETTLE_LINK|shot=%u|run=%u|table=%u|owner=%u|lineup=%u|kudos=%u", unsigned(!!shot), unsigned(!!run), unsigned(!!table), unsigned(!!owner), unsigned(!!lineup),
            unsigned(sendKudos && kudos));
    }
}
// the run's 赞 as the damage meter has them, into 战绩 (RelicUI keeps each (from, to) once; ours is in already)
void PollKudos() {
    if (!kudos || !runSeq) return;
    static settle_abi::KudosV1 k;
    k = {}; k.size = sizeof k;
    if (!kudos(&k) || k.seq != runSeq) return;
    const uint32_t n = std::min<uint32_t>(k.count, uint32_t(std::size(k.pairs)));
    if (n < kudosSeen) kudosSeen = 0;
    for (uint32_t i = kudosSeen; i < n; ++i) gCore.rl.KudosIn(k.pairs[i].from, k.pairs[i].to);
    if (n > kudosSeen) Log("SETTLE_KUDOS_IN|seq=%u|count=%u", k.seq, n);
    kudosSeen = n;
}
void TellMvp() {
    if (!crowned || !runSeq || told == runSeq || !gCore.rl.TeamSeen()) return;
    told = runSeq;
    uint64_t id = 0;
    if (!gCore.rl.TeamMvp(id)) return;
    const bool ok = crowned(runSeq, id);
    Log("SETTLE_MVP_TOLD|seq=%u|mvp=%llu|ok=%u", runSeq, (unsigned long long)id, unsigned(ok));
}
RelicUI::SettleRun Pull(bool won) {
    RelicUI::SettleRun out; out.won = won;
    static settle_abi::RunV1 r;
    r = {}; r.size = sizeof r;
    if (!run || !run(&r)) return out;
    if (r.seq != runSeq) { runSeq = r.seq; kudosSeen = 0; }
    for (uint32_t i = 0; i < r.count && i < 4; ++i) {
        const settle_abi::MateV1& m = r.mates[i];
        RelicUI::SettleMate p;
        p.name.assign(m.name, strnlen(m.name, sizeof m.name));
        p.hero = std::clamp(int(m.hero), 0, 9); p.local = m.local != 0; p.left = m.left != 0;
        p.damage = m.damage; p.taken = m.taken; p.poise = m.poise; p.aggroMs = m.aggroMs;
        p.kills = m.kills; p.procs = m.procs; p.rescues = m.rescues; p.downs = m.downs; p.steamId = m.steamId;
        for (const auto& t : m.titles) if (t[0]) p.titles.emplace_back(t, strnlen(t, sizeof t));
        Log("SETTLE_MATE|i=%u|hero=%d|local=%u|left=%u|damage=%.0f|taken=%.0f|poise=%.0f|aggro_ms=%.0f|kills=%d|procs=%d|rescues=%d|downs=%d|titles=%u",
            i, int(m.hero), unsigned(m.local), unsigned(m.left), m.damage, m.taken, m.poise, m.aggroMs, m.kills, m.procs, m.rescues, m.downs, unsigned(p.titles.size()));
        out.mates.push_back(std::move(p));
    }
    return out;
}
// the room's lineup (the host's pick): the MVP for 战绩 and the intro, and who the shot centres on. focus = 0: the shot is
// on this machine's player alone (solo, one standing, no lineup in time, or this player not in it)
struct Pick { bool on = false; uint64_t mvp = 0, focus = 0; };
Pick ReadLineup(bool any) {
    Pick k;
    if (!lineup) return k;
    settle_abi::LineupV1 l{}; l.size = sizeof l;
    if (!lineup(&l) || l.state <= 0 || !l.count || l.ageMs > (any ? 10000u : 60000u) || (!any && l.trigger != 2)) return k;
    k.on = true;
    int stand = 0; bool localIn = false; uint64_t mid = 0;
    for (uint32_t i = 0; i < l.count && i < 4; ++i) {
        const auto& m = l.mates[i];
        if (m.mvp) k.mvp = m.steamId;
        if (m.slot >= 0) { ++stand; if (m.local) localIn = true; if (m.slot == 0) mid = m.steamId; }
    }
    if (stand > 1 && localIn) k.focus = mid;
    Log("SETTLE_LINEUP|serial=%u|state=%d|trigger=%d|age_ms=%u|count=%u|stand=%d|local_in=%u|mvp=%llu|focus=%llu", l.serial, l.state, l.trigger,
        l.ageMs, l.count, stand, unsigned(localIn), (unsigned long long)k.mvp, (unsigned long long)k.focus);
    return k;
}
bool Won() { return gFlags.Ready() && (gFlags.Get(7512) == 1 || gFlags.Get(7513) == 1 || gFlags.Get(FlagReader::kWon) == 1); }
// each frame, before the result screen's 获得的遗物 check
void Tick(bool resultFresh) {
    Resolve();
    if (!gCore.rl.onMeter_) gCore.rl.onMeter_ = [] { const int on = table ? table(3) : -1; Log("SETTLE_METER|shown=%d", on); };
    //  rings only with both meter exports; the ring turns gold only when the meter took it (RelicUI::KudosGive)
    if (!gCore.rl.onKudos_ && sendKudos && kudos) gCore.rl.onKudos_ = [](uint64_t to) {
        const bool ok = sendKudos(to);
        Log("SETTLE_KUDOS_SEND|to=%llu|ok=%u", (unsigned long long)to, unsigned(ok));
        return ok;
    };
    PollKudos();
    TellMvp();
    if (owner) {   // 结算动画 on: 战绩 holds the table (伤害统计 / I); off: it pops at the result as before
        static int sent = -1;
        const int want = gCore.rl.SettleMode() == 0 ? 1 : 0;
        if (want != sent) { owner(want); sent = want; Log("SETTLE_OWNER|on=%d", want); }
    }
    if (shot) {
        settle_abi::ShotV1 s{}; s.size = sizeof s;
        if (shot(&s)) {
            if (s.phase >= 2 && s.session != session && !gCore.rl.Visible() && gCore.rl.SettleMode() == 0) {   // the black has begun: who and what to show, as of now
                session = s.session; live = true; source = s.source; teamAfter = 0;
                gCore.rl.SetSettleRun(Pull(s.source == 1 || Won()));
                const Pick k = ReadLineup(true);
                gCore.rl.SetMvpSteam(k.on, k.mvp);
                gCore.rl.ShowMvpIntro(true, k.focus);
                Log("SETTLE_INTRO|session=%u|source=%d|duration_ms=%d|on=%u", s.session, s.source, s.durationMs, unsigned(gCore.rl.IntroOn()));
            }
            if (live && s.session == session && s.phase >= 2) gCore.rl.SyncIntro(float(std::max(s.elapsedMs, 0)) / 1000.f, float(std::max(s.durationMs, 1000)) / 1000.f);
            else if (live) {
                live = false; gCore.rl.EndIntro(); Log("SETTLE_INTRO_END|session=%u|phase=%d|reason=%d", session, s.phase, s.endReason);
                if (source == 2 && s.phase == 0 && s.endReason == 0 && gCore.rl.SettleMode() == 0) teamAfter = GetTickCount64();   // shot through, not cut
            }
        }
    }
    // 战绩 straight after the shot, once the win is
    // certain (7512 / 深渊's 7595: ~5 s after 7513, as the shot ends; a 连战's first lord or a 7513 that leaked never brings it)
    if (teamAfter) {
        const ULONGLONG now = GetTickCount64();
        const bool won = gFlags.Ready() && (gFlags.Get(7512) == 1 || gFlags.Get(FlagReader::kWon) == 1);
        const bool lost = gFlags.Ready() && gFlags.Get(7516) == 1;
        if (lost || now - teamAfter > 9000) { teamAfter = 0; Log("SETTLE_TEAM_NOW|shown=0|lost=%u", unsigned(lost)); }
        else if (won && !gCore.rl.Visible() && !gCore.rl.IntroOn() && !gCore.ui.Visible() && !gCore.sy.Visible() && !gCore.ui.LanPanelOpen()) {
            teamAfter = 0;
            auto r = Pull(true);
            const unsigned n = unsigned(r.mates.size());
            const Pick k = ReadLineup(false);
            gCore.rl.SetMvpSteam(k.on, k.mvp);
            gCore.rl.SetSettleRun(std::move(r));
            const bool shown = n && gCore.rl.OpenTeamNow();
            Log("SETTLE_TEAM_NOW|shown=%u|mates=%u|f7512=%d", unsigned(shown), n, gFlags.Get(7512));
        }
    }
    // the result screen: the run's players for 战绩 (fresh numbers: 救人 may be in by now); none = 获得的遗物 alone.: not
    // when 战绩 was up already after the shot
    const bool edge = resultFresh && !fresh && !gCore.rl.Visible() && !gCore.rl.TeamSeen();
    fresh = resultFresh;
    if (edge) {
        const bool won = Won();
        auto r = Pull(won);
        const unsigned n = unsigned(r.mates.size());
        const Pick k = ReadLineup(false);
        gCore.rl.SetMvpSteam(k.on, k.mvp);
        gCore.rl.SetSettleRun(std::move(r));
        if (n && gCore.rl.SettleMode() == 0) gCore.rl.SetTeamDue();   // 设置 结算动画: 战绩 only when on
        Log("SETTLE_RESULT|mates=%u|won=%u|f7512=%d|f7513=%d|f7516=%d", n, unsigned(won),
            gFlags.Ready() ? gFlags.Get(7512) : -1, gFlags.Ready() ? gFlags.Get(7513) : -1, gFlags.Ready() ? gFlags.Get(7516) : -1);
    }
}
}  // namespace settle_link
static DWORD WINAPI LogicFallbackThread(LPVOID){
    for(;;){
        Sleep(250);
        {   // Watch the native slot even during boot or when the game stops presenting.
            std::unique_lock<std::recursive_mutex> lock(gRenderMx,std::try_to_lock);
            if(lock) gLoading.Poll(abyss_loading::Source::Fallback);
        }
        HeadlessLogicTick();
    }
}
static void OnPresent(IDXGISwapChain3* sc) {
#ifndef ABYSS_OFFLINE_GRAPHICS_FIXTURE
    // An already published game chain can let graphics startup overlap InitThread.
    if (!gLogicInitAt.load(std::memory_order_acquire)) return;
#endif
    OverlayCost cost;
    FrameScope frame;std::lock_guard<std::recursive_mutex> lock(gRenderMx);FrameStage(1);
    if(!RenderSwapMatches(sc))return;
    if(gRenderSwapIdentity) {
        tGamePresent=true;
        gPresentGap.Begin(GetTickCount64());
        gLoading.Poll(abyss_loading::Source::Present);
    }
    belurat::OnPresent();  //  ABYSS_BELURAT_FPS
    if(gCoreFailed)return;
    if(!gCore.ready){
        // A present from a swapchain without a D3D12 device (startup splash, another overlay) is
        // skipped instead of disabling the overlay for the whole session.
        ID3D12Device* device=nullptr;
        if(FAILED(sc->GetDevice(IID_PPV_ARGS(&device)))){
            static bool logged=false;if(!logged){logged=true;Log("present from a non-D3D12 swapchain %p skipped",sc);}
            return;
        }
        device->Release();
        // Other overlays create (and some present) a 64x64 probe swapchain on a hidden
        // window. Binding to it rejects the game swapchain for the whole session: no
        // UI, no session polling, no co-op arming (two-PC test).
        DXGI_SWAP_CHAIN_DESC probe{};
        if(FAILED(sc->GetDesc(&probe))||!probe.OutputWindow||!IsWindowVisible(probe.OutputWindow)||
           probe.BufferDesc.Width<320||probe.BufferDesc.Height<200){
            static int skipped=0;
            if(skipped<4){++skipped;Log("ABYSS_RENDER_SKIP|reason=probe_swapchain|size=%ux%u|hwnd=%p|visible=%u|bound=0",
                probe.BufferDesc.Width,probe.BufferDesc.Height,probe.OutputWindow,unsigned(probe.OutputWindow&&IsWindowVisible(probe.OutputWindow)));}
            return;
        }
        // Until bound, count only candidates that passed the D3D12/window/probe checks above.
        if(!gRenderSwapIdentity) gLoading.Poll(abyss_loading::Source::Unbound);
        const RenderInit init=InitRenderer(sc);
        if(init==RenderInit::Wait)return;
        if(init==RenderInit::Fail){abyss_removed::Report(gDevice,"init-failed",E_FAIL,sc);Log("renderer init failed; overlay disabled");gCoreFailed=true;return;}
        Log("fixed font atlas ready: %ux%u (r8, scale %.3f, text %.2f, px %s); build %.3f ms, initial upload %.3f ms, initial fence wait %.3f ms; total renderer init %.3f ms; visible frames use no texture uploads",
            gCore.fontAtlasWidth, gCore.fontAtlasHeight, gCore.fontScale, uitext::scale, gCore.fontSizes, gCore.fontBuildMs, gCore.initialUploadMs, gCore.initialFenceWaitMs, OverlayCost::Ms(cost.start));
        // moved>0 = an older abyss_ui.pak than this DLL (icons found by their pixels); missing = art it lacks
        Log("ICON_PAK|moved=%d|missing=%d",gCore.yy.iconMoved,gCore.yy.iconMissing);
        // stale>0 = abyss_ui_bc7.pak older than abyss_ui.pak (those sprites load as RGBA; rebuild it)
        Log("SPRITE_PAK|bc7=%u|rgba=%u|stale=%u|mb=%.1f|hash_ms=%.1f",gCore.sprites.bc7Sprites,gCore.sprites.rgbaSprites,gCore.sprites.staleBc7,gCore.sprites.spriteMB,gCore.sprites.hashMs);
        // Initialization has its own line. Visible-frame samples start after the
        // one-time asset/font/PSO preparation, not with the cold initialization.
        QueryPerformanceCounter(&cost.start);
    }
    if(gFrames.empty()&&!CreateTargets(sc)){abyss_removed::Report(gDevice,"resize-targets",E_FAIL,sc);Log("CreateTargets after resize failed");gCoreFailed=true;return;}
    FrameStage(2);PadTick();PollKeysIni();UiInput in{};PollInput(in);PollPhase2Debug();
    gKeyHold.Frame(gCore.rl.WaitingKey()||text_host::want.load(),[](int vk)->SHORT{return ReadUiAsyncKeyState(vk);},GetTickCount64());
    FrameStage(3);++gFrameNo;SortieState sortie=ReadSortie();UpdateDepartureHandoff(sortie);
    if(abyss_entry::runtime.Pending()){
        void* list=sortie.visible?probe::LastThis(kSlotBossSelect):nullptr;
        const auto wanted=abyss_entry::runtime.Requested();
        const bool open=abyss_entry::runtime.Consume(list);
        if(gMemberEntryAsked.exchange(false))
            Log("ABYSS_MEMBER_ENTRY_OPEN|opened=%u|client=%u|same_dialog=%u|list_visible=%u",unsigned(open),unsigned(gClient),
                unsigned(wanted&&wanted==reinterpret_cast<std::uintptr_t>(list)),unsigned(sortie.visible));
        if(open){
            // a row of the round table's list opens this screen. A departure the game gave up
            // (native B gone, nothing played) ends here, before the screen picks owner or member.
            if(FailedDepartureWatched()){
                ++gSortieShownSerial;RunPoll(true);
                if(gDepartureFailedUi.exchange(false))DropDepartureHandoff("ABYSS_DEPARTURE_FAILED_RENDER");
            }
            gSettingsDialog=reinterpret_cast<std::uintptr_t>(sortie.nativeDialog);
            const bool originBound=abyss_departure::runtime.RememberUiOrigin(gSettingsDialog);
            Log("ABYSS_UI_ORIGIN|dialog=%p|bound=%u|native_row_at_open=3000|later_hover_not_authority=1",reinterpret_cast<void*>(gSettingsDialog),unsigned(originBound));
            OpenSortieScreen(abyss_entry::runtime.ConsumedCurse());gUiVisible=true;
            abyss_entry::runtime.uiOwnsInput=true;
            abyss_sound::runtime.NativeConfirmed();
            gWindowInput.DiscardPresses();
            if(oClipCursor)oClipCursor(nullptr);
            UiInput quiet{};quiet.mouse=in.mouse;in=quiet;
            Log("native Abyss entrance handed to Abyss UI; mouse/keyboard/controller owned");
        }
    }
    FrameStage(4);const bool transactionPending=DepartureTransactionStep(sortie);if(transactionPending){UiInput quiet{};quiet.mouse=in.mouse;in=quiet;}
    FrameStage(5);RunPoll(false);RaiderDiagTick();FrameStage(6);
    const bool ratePage=RatePageShown();
    const bool ended=(ResultScreenSeen()&&(gRun.win||gRun.defeat))||(ratePage&&gRun.active&&gRun.confirmed);
    if(ended)RunSettle(true);
    // Gameplay fields remain until the post-reward progress page or hub/list return.
    if(gAwaitRestore&&ratePage)RestoreAbyss("post-reward progress page",!gClient);
    FrameStage(7);UpdateArming(sortie);FrameStage(9);MarkPresentLogic();
    gCore.ui.points[0]=gPoints[0];gCore.ui.walker[0]=gWalker[0];gCore.ui.client=gClient;
    abyss_status::runtime.Publish(gPoints[0],gWalker[0],CurseBest());
    gCore.ui.baseline=gPatcher.Baseline();if(gClient)gCore.ui.layers=gRuntimeLayers;
    const auto presentationParty=abyss_coop::runtime.Read();
    const bool presentationCoop=presentationParty.party.Valid()?presentationParty.party.count>1:abyss_departure::runtime.nativeState.load()>=2;
    {   // ✓ on the chosen row (永夜 or 深渊) in the native list while the party's choice is ours (both ride on 深夜's ID 100).
        const auto& p=presentationParty;
        const bool proposed=p.packet.token&&p.packet.stage>=abyss_coop::Stage::Armed&&(p.fresh||p.retained)&&!p.terminal&&!p.buildMismatch;
        const bool eternal=gClient?proposed:gHostSessionToken.load()&&abyss_departure::runtime.OwnsFlow();
        // 永夜 and 深渊 both depart as 永夜; the proposal (guest) or this commit (host) says which row was picked.
        const bool curse=eternal&&(gClient?p.packet.curse.on:gCommitCurse.on);
        const bool curseChanged=abyss_status::runtime.partyCurse.exchange(curse)!=curse;
        const bool changed=abyss_status::runtime.partyEternal.exchange(eternal)!=eternal;
        if(changed||curseChanged){
            // The host's choice reached this guest: the read-only settings close for the native ready check.
            const bool closed=changed&&gClient&&eternal&&(gCore.ui.Visible()||gCore.sy.Visible());if(closed){gCore.ui.Close();gCore.sy.Close();}
            Log("ABYSS_PARTY_CHECK|on=%u|curse=%u|role=%s|token=%u|stage=%d|guest_settings_closed=%u",unsigned(eternal),unsigned(curse),gClient?"client":"host",p.packet.token,int(p.packet.stage),unsigned(closed));
        }
        gCore.ui.partyChosen=gClient&&eternal;gCore.sy.hostChosen=gClient&&eternal;
    }
    {   // Teammate after the owner chose 永夜: with this player's list behind the screen, still at the
        // party state 2 with the owner's 100 in its request, 准备 readies there (the same callback as its 永夜 row).
        const auto list=sortie.visible?reinterpret_cast<std::uintptr_t>(sortie.nativeDialog):std::uintptr_t{};
        abyss_departure::Targets targets{};int state=-1;
        const bool ready=gCore.ui.partyChosen&&list&&abyss_departure::ReadTargets(list,targets)&&abyss_departure::HasDeepNight(targets)&&
            abyss_departure::Get(list+0x19C8,state)&&state==2;
        gMemberReadyList=ready?list:0;gCore.ui.memberReady=ready;
    }
    SyncDeepNightDepth(sortie,presentationParty);
    const bool atHub=sortie.visible||(gFlags.Ready()&&gFlags.Get(abyss::kHubFlag)==1);
    PartyRoomFrame(presentationParty,atHub);
    LanFrame(atHub);
    RelicNameUpload();
    ForgeArt();
    gCore.ui.deferCommitVeil=true;
    const auto presentationNow=GetTickCount64();
    abyss_presentation::runtime.Refresh(gClient?gRemoteSessionToken.load():gHostSessionToken.load(),
        abyss::DifficultyLevel(gRuntimeLayers),presentationCoop,
        gSessionAllowed.load()&&gPatcher.Applied()&&!gAwaitRestore,presentationNow,RuntimeCurse().on?RuntimeCurse().Level():-1);
    {   // Everyone ready: the native party has moved to its expedition lobby. The veil plays now,
        // before HeroSelect, for 10 s at most (ends early at HeroSelect); arrival does not replay it.
        const auto& p=presentationParty;auto& native=abyss_departure::runtime;
        const std::uint32_t token=p.packet.token;
        const bool ours=gClient?token&&token==gCoopClientArmedToken.load():
            token&&token==gHostSessionToken.load()&&gCommitSerial&&native.serial.load()==gCommitSerial&&native.dispatchState.load()==2&&
            (native.phase.load()==abyss_departure::Phase::Submitted||native.acceptedAt.load());
        const bool allReady=presentationCoop&&p.nativeLive&&p.packet.expedition&&p.packet.stage>=abyss_coop::Stage::Departing;
        if(ours&&allReady&&!gRun.confirmed&&token!=gPartyVeilToken&&gCore.ready){
            gPartyVeilToken=token;gPartyVeilAt=presentationNow;gPartyVeilFrame=gFrameNo;gCore.ui.layers=gRuntimeLayers;gCore.ui.curse=RuntimeCurse();
            gPartyVeilHold=gCore.ui.StartPartyDeparture((std::uint64_t(token)<<32)^0x9A27u);
            Log("ABYSS_PARTY_VEIL_BEGIN|role=%s|token=%u|expedition=%llu|members=%d|started=%u|max_ms=10000",
                gClient?"client":"host",token,static_cast<unsigned long long>(p.packet.expedition),p.party.count,unsigned(gPartyVeilHold));
        }
        if(gPartyVeilHold){
            const bool hero=ScreenShown(gHeroSelect)&&gHeroSelect.lastFrame>=gPartyVeilFrame;
            const bool gone=!token||token!=gPartyVeilToken,late=presentationNow-gPartyVeilAt>=10000;
            if(hero||gone||late){
                gPartyVeilHold=false;gCore.ui.EndPartyHold();
                Log("ABYSS_PARTY_VEIL_RELEASE|token=%u|reason=%s|held_ms=%llu",gPartyVeilToken,hero?"heroselect":gone?"token_changed":"timeout",
                    static_cast<unsigned long long>(presentationNow-gPartyVeilAt));
            }
        }
    }
    if(const auto departure=gRun.confirmed?abyss_presentation::runtime.Consume(presentationNow):abyss_presentation::Departure{};departure.token){
        const auto eventId=(std::uint64_t(departure.token)<<32)^(departure.serial&0xffffffffu);
        // A solo host already played the veil at its own confirmation; a party already saw it when everyone was ready.
        const bool partyPlayed=departure.token==gPartyVeilToken;
        gCore.ui.layers=gRuntimeLayers;gCore.ui.curse=RuntimeCurse();const bool started=(gClient||!gHostCommitVeil)&&!partyPlayed&&gCore.ui.StartNativeDeparture(eventId);
        Log("ABYSS_NATIVE_VEIL_BEGIN|role=%s|token=%u|serial=%llu|event=%llu|phase=%d|carry_to_present_ms=%llu|started=%u|party_veil_played=%u|native_loading_unchanged=1",gClient?"client":"host",departure.token,static_cast<unsigned long long>(departure.serial),static_cast<unsigned long long>(eventId),int(abyss_departure::runtime.phase.load()),static_cast<unsigned long long>(presentationNow-departure.at),unsigned(started),unsigned(partyPlayed));
    }
    if(gBannerPending&&gCore.ready){gBannerPending=false;gCore.ui.ShowResultOnce(gBannerEventId,gBanner);}
    sortie.effectsReady=gPatcher.Located()&&LocalAuthority();sortie.effectsArmed=gPatcher.Applied();sortie.effectsFailed=gArmingFailed;sortie.depart=AutoDepartState();
    if(gSortieVisible&&!sortie.visible&&!gUiVisible&&!gUiHandoff&&!transactionPending&&!gRun.confirmed)abyss_sound::runtime.NativeClosed();
    if(sortie.visible&&!gSortieVisible)++gSortieShownSerial;
    if(sortie.visible!=gSortieVisible)Log("expedition list %s rows=%d sel=%d native-target=%s",sortie.visible?"shown":"hidden",sortie.nativeCount,sortie.nativeSel,sortie.deepNightConfirmed?"DeepNight":"unconfirmed");
    if(gSortieVisible&&!sortie.visible)Log("ABYSS_LIST_SUMMARY|status_rows=%u|row_frames=%u|checks_moved=%u|status_values=%u|deep_night_mark_cleared=%u|failed=%u|ui_sound_played=%llu|muted=%llu",
        abyss_status::runtime.rows.load(),abyss_status::runtime.rowFrames.load(),abyss_status::runtime.checksMoved.load(),abyss_status::runtime.values.load(),abyss_entry::runtime.marksCleared.load(),abyss_entry::runtime.markClearFailed.load(),
        static_cast<unsigned long long>(abyss_sound::runtime.played.load()),static_cast<unsigned long long>(abyss_sound::runtime.muted.load()));
    const bool backendReceipt=NativeBackendReceipt(sortie);
    gSortieVisible=sortie.visible;const bool settingsWereUp=gUiVisible.load();const bool wasBlocking=gUiVisible||gUiHandoff||gSortieFocused||gLanOwnsInput||gLotteryOwnsInput||gCreditsOwnsInput||gRunOwnsInput;
    HudState hud{};hud.rankPage=ratePage&&gLastRunAbyss;hud.client=gClient;hud.layers=gRuntimeLayers;hud.curse=RuntimeCurse();
    PublishSinner(hud.curse,presentationParty.party);
    {   // 深渊's 本局诅咒: the running expedition's curses (a teammate has the host's), the team pause from the meter
        auto& run=hud.run;
        run.curse=gRun.active&&gRun.curse.on?gRun.curse:abyss_curse::Spec{};
        run.coop=presentationCoop||gClient;run.key=gCurseKey;
        run.pause=run.curse.on?dm_pause::State():-1;
    }
    hud.gameplay=false;hud.show=gDebugVisible;hud.debug=gDebugVisible;
    if(gDebugVisible)hud.debugText=DebugText(sortie);
    {   // Teammate: the room owner's 永夜 screen is up → an invitation card, then a corner badge.
        auto& inv=hud.invite;
        inv.hostOpen=gPartyInviteEnabled&&(gPartyHostOpen||gPartyChosenOpen);inv.chosen=gPartyChosenOpen;
        inv.allowed=gClient&&!gCore.ui.Visible()&&!gCore.sy.Visible()&&!gCore.ui.HandoffActive()&&!gCore.ui.LeaveActive()&&!gCore.ui.DepartActive()&&
            !gCore.ui.ResultActive()&&!gCore.ui.RankPageActive()&&!gRun.active&&!transactionPending&&!abyss_entry::runtime.Pending();
        inv.host=gPartyView.Host();inv.pad=gInvitePadHints;inv.key=gInviteKey;
        inv.curse=inv.hostOpen&&CurseRoomForMember();
    }
    FillCheatVote(hud);
    if(gLanRunning){
        hud.lan=&gLanView;
        // L3+R3 with no invitation card to answer opens (or closes) the 邀请队友 list.
        using LanStage=abyss_lan::CardStage;const auto lanStage=gLanView.card.stage;
        const bool cardTakes=(gCore.ui.LanCardShown()&&(lanStage==LanStage::Invited||lanStage==LanStage::Failed))||gCore.ui.InviteShown()||gCore.ui.VoteActive();
        if(gPadChord&&!gCore.ui.Visible()&&!gCore.sy.Visible()&&(gCore.ui.LanPanelOpen()||(!cardTakes&&gLanView.panel.ready))){in.lanPanel=true;in.invite=false;}
        // The game's own 邀请成员 (expedition table) asked for Steam's invite window: the list opens instead.
        if(abyss_lan_native::TakeOpen()){
            const bool open=!gCore.ui.Visible()&&!gCore.sy.Visible()&&!gCore.ui.LanPanelOpen()&&gLanView.panel.lan;
            if(open){in.lanPanel=true;in.invite=false;}
            Log("ABYSS_LAN_NATIVE_OPEN|opened=%u|already=%u|abyss_screen=%u|ready=%u",unsigned(open),unsigned(gCore.ui.LanPanelOpen()),
                unsigned(gCore.ui.Visible()),unsigned(gLanView.panel.ready));
        }
    }
    PollLottery();
    PollReroll();
    PollForge();
    PollToss();
    training::SyncPacks();
    hud.quests=PollQuests(atHub);
    power_record::Tick(atHub);   // battle records, including when the panel is closed
    hud.record=PollRecord(in.recordPanel||gCore.rl.Visible());   // 记录: 遗物 查看's 记录 page (Core copies only when it moved)
    RecordNames();
    PumpSoloPartyHint();
    PumpPeerNotReadyHint();
    PollNpc();
    {   // 遗物: Core settles by the run's mode / level and unlocks 品阶 by the best 深渊 clear
        const int best=CurseBest();
        const bool abyssRun=gCommitted||gRun.active;
        const abyss_curse::Spec& c=gRun.active?gRun.curse:gCore.ui.curse;
        // 深夜 = the row the owner / solo player confirmed, at the depth they picked; a member reads both from the room
        // (DeepRowKey / DepthKey, kept through the run while the room is unreadable).
        abyss_coop::runtime.SetLocalDeep(gPickedRow.load()==100);
        const int hostDeep=abyss_coop::runtime.HostDeep();const unsigned hostDepth=abyss_coop::runtime.HostDepth();
        const bool deep=!(abyssRun&&c.on)&&(hostDeep>=0?hostDeep==1:!gClient&&gPickedRow.load()==100);
        const int deepLevel=hostDeep>=0&&hostDepth?int(hostDepth):int(gDeepDepth);
        // 战绩（EldenNR_RunModeV1）：永夜／深渊只认这局的（gRun），定了还没出发时是 0
        gRunMode.store(abyssRun?(gRun.active?RunModeRecord(gRun.curse.on?4u:3u,gRun.curse.on?gRun.curse.Level():abyss::DifficultyLevel(gRun.layers),gRun.curse.on&&gRun.curse.brave):0u)
            :RunModeRecord(deep?2u:1u,deep?deepLevel:0,false),std::memory_order_release);
        curse_record::Note(gRun.active,gRun.curse);   //  战绩: the curses beside the level (EldenNR_RunCursesV1)
        {const ULONGLONG rs=gResultSeenAt.load();const bool fresh=rs&&GetTickCount64()-rs<1500;if(fresh)gCore.rl.AtResult();settle_link::Tick(fresh);}
        (void)ScreenShown(gHeroSelect);   // still every frame: the departure checks read its lastFrame / run
        const bool heroDrawn=ScreenShown(gHeroSelectDrawn),trainDrawn=ScreenShown(gTrainSelectDrawn);   // drawn, not the fade after a pick
        const bool select=heroDrawn||trainDrawn;
        // the hero under 选角's cursor (nc_tree::CursorHero); the one PlayerGameData holds (PickedHero) only when
        // the dialog can't be read, since that moves after the pick
        int picked=-1;
        static int seen=-2,seenCursor=-2,seenStored=-2,seenLoaded=-2,seenPending=-2;   // the log: once per change, again each time 选角 opens
        if(!select)seen=seenCursor=seenStored=seenLoaded=seenPending=-2;
        else{
            const uintptr_t image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            const int cursor=heroDrawn?nc_tree::CursorHero(image,probe::LastThis(gHeroSelectDrawn.slot),nc_tree::kHeroListAt)
                                      :nc_tree::CursorHero(image,probe::LastThis(gTrainSelectDrawn.slot),nc_tree::kTrainHeroListAt);
            int stored=-1;uint8_t loaded=0;int32_t pending=-1;   // loaded +0xC7 (1..10), pending +0x868
            if(const auto local=abyss_player_level::Inspect(image);local.valid){
                stored=nc_tree::PickedHero(image,local.data);
                (void)abyss_menu::Read(abyss_menu::ReadProcess,nullptr,local.data+0xc7,loaded);
                (void)abyss_menu::Read(abyss_menu::ReadProcess,nullptr,local.data+0x868,pending);
            }
            picked=cursor>=0?cursor:stored;
            if(picked!=seen||cursor!=seenCursor||stored!=seenStored||loaded!=seenLoaded||pending!=seenPending){
                seen=picked;seenCursor=cursor;seenStored=stored;seenLoaded=loaded;seenPending=pending;
                Log("RELIC_SELECT_HERO|hero=%d|cursor=%d|stored=%d|loaded=%d|pending=%d",picked,cursor,stored,int(loaded)-1,int(pending));
            }
        }
        gCore.rl.SetHeroSelect(select,picked);   // 查看 opens at 选角 too (器皿 / 天赋预设 there)
        if(const bool take=select&&gCore.rl.Bound();take!=gSelectMapKey){gSelectMapKey=take;Log("RELIC_SELECT_MAP_KEY|on=%u",unsigned(take));}   // M / View open it there
        gCore.rl.SetWorldMap(ScreenShown(gWorldMap));       // the map in a run shows 查看's key
        gKeyHintUp=gCore.rl.KeyHintOn();
        gCore.rl.Pump(best>=0?shenyuan::Level(best):-1,abyssRun&&c.on?2:deep?1:0,abyssRun&&c.on?std::min(c.Level(),shenyuan::UnlockedLevel(best)):deep?deepLevel:0);   // 逐级解锁: past the unlocked level no better relics
        // the result screen is up and Core has settled this run: 获得的遗物 over it, under the points banner
        if(gCore.rl.WantSettle()&&!gCore.rl.Visible()&&!gCore.ui.Visible()&&!gCore.sy.Visible()&&!gCore.ui.LotteryOwnsInput()&&!gCore.ui.LanPanelOpen()&&
           !gCore.sy.RunViewOwnsInput()&&gCore.rl.OpenSettle())Log("RELIC_RESULT_SETTLE|shown=1");
        // 遗物仪式 (the round table's table and the map's entry): its script raises 7448 where the native menu opened
        if(gFlags.Ready()&&gFlags.Get(npc_talk::kFlagRelicRite)==1&&gFlags.SetTalk(npc_talk::kFlagRelicRite,0)){
            const bool open=!gCore.rl.Visible();if(open)in.relicPanel=true;
            Log("RELIC_RITE_OPEN|opened=%u|abyss_screen=%u",unsigned(open),unsigned(gCore.ui.Visible()||gCore.sy.Visible()||gCore.ui.LanPanelOpen()));
        }
        if(gCore.rl.TakeSettingsChanged()&&!gIni.empty()){   // 设置: the keys and switches go to the ini
            char line[640]{};int at=0;
            auto wide=[](const char* t){return std::wstring(t,t+strlen(t));};
            for(int b=0;b<RelicUI::kBinds&&at>=0;++b){   // 任务 / 本局诅咒 / 邀请 in their own sections
                const char* name=RelicUI::BindKey(b);const int bv=gCore.rl.BindVk(b);const char* key=bv==VK_OEM_3?"~":RelicUI::KeyName(bv);   // the ini takes one byte per char: ~, not the ～ shown
                WritePrivateProfileStringW(wide(RelicUI::BindSection(b)).c_str(),wide(name).c_str(),wide(key).c_str(),gIni.c_str());
                at+=sprintf_s(line+at,sizeof line-size_t(at),"%s%s=%s",b?",":"",name,key);
            }
            for(int i=0;i<RelicUI::kPadBinds&&at>=0;++i){   //  the pad column
                const char* name=RelicUI::PadBindKey(i),*key=padname::NameOf(gCore.rl.PadBind(i));
                WritePrivateProfileStringW(L"Relic",wide(name).c_str(),wide(key).c_str(),gIni.c_str());
                at+=sprintf_s(line+at,sizeof line-size_t(at),",%s=%s",name,key);
            }
            for(int o=0;o<RelicUI::kPrefs&&at>=0;++o){
                const char* name=RelicUI::PrefKey(o);const bool on=gCore.rl.PrefOn(o);
                WritePrivateProfileStringW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),on?L"1":L"0",gIni.c_str());
                at+=sprintf_s(line+at,sizeof line-size_t(at),",%s=%u",name,unsigned(on));
            }
            {const int sm=gCore.rl.SettleMode();gSettleMode=sm;   //  结算动画 (settle_mode: the test builds' three-way, gone)
             WritePrivateProfileStringW(L"Relic",L"settle_anim",sm==0?L"1":L"0",gIni.c_str());WritePrivateProfileStringW(L"Relic",L"settle_mode",nullptr,gIni.c_str());
             at+=at>=0?sprintf_s(line+at,sizeof line-size_t(at),",settle_anim=%d",int(sm==0)):0;}
            {const bool on=gCore.rl.LoadingTips();   //  加载提示: the player's settings.ini, kept across updates
             if(on!=gTipsIni){gTipsIni=on;WritePrivateProfileStringW(L"Display",L"loading_tips",on?L"1":L"0",(gUserIni.empty()?gIni:gUserIni).c_str());}
             at+=at>=0?sprintf_s(line+at,sizeof line-size_t(at),",loading_tips=%d",int(on)):0;}
            {const int g=gCore.rl.GuardIni();wchar_t v[8];swprintf_s(v,L"%d",g);   //  流浪商人 防误卖 (the launcher reads it for the lobby)
             WritePrivateProfileStringW(L"Relic",L"merchant_guard",v,gIni.c_str());
             at+=at>=0?sprintf_s(line+at,sizeof line-size_t(at),",merchant_guard=%d",g):0;}
            WritePrivateProfileStringW(L"Relic",L"key",nullptr,gIni.c_str());   // the legacy entry, now open_key
            gRelicVk=gCore.rl.BindVk(RelicUI::BindOpen);
            gQuestVk=gCore.rl.BindVk(RelicUI::BindQuest);strcpy_s(gQuestKey,RelicUI::KeyName(gQuestVk));
            gCurseVk=gCore.rl.BindVk(RelicUI::BindCurse);strcpy_s(gCurseKey,RelicUI::KeyName(gCurseVk));
            gInviteVk=gCore.rl.BindVk(RelicUI::BindInvite);strcpy_s(gInviteKey,RelicUI::KeyName(gInviteVk));
            gRecordVk=gCore.rl.BindVk(RelicUI::BindRecord);strcpy_s(gRecordKey,RelicUI::KeyName(gRecordVk));
            Log("RELIC_KEYS|%s",line);
        }
        if(gCore.rl.TakeDrawChanged()&&!gUserIni.empty())SaveDrawLists();   // 抽取's 排除 / 自动标记 go to settings.ini
        if(uitext::pct!=gTextSaved&&!uitext::held&&!gIni.empty()){   // 字号 (遗物 设置 or the corner), once the slider is let go
            gTextSaved=uitext::pct;
            WritePrivateProfileStringW(L"Display",L"text_scale",std::to_wstring(gTextSaved).c_str(),gIni.c_str());
            Log("UI_TEXT_SCALE|pct=%d",gTextSaved);
        }
        // back at the hub with our screens closed for a few seconds: the last run's relics / the 旧遗物 sale, once
        static ULONGLONG idleSince=0;const ULONGLONG now=GetTickCount64();
        const bool idle=!abyssRun&&gFlags.Ready()&&gFlags.Get(abyss::kHubFlag)==1&&!gCore.rl.Visible()&&!gCore.ui.Visible()&&!gCore.sy.Visible()&&
            !gCore.ui.LotteryOwnsInput()&&!gCore.ui.LanPanelOpen();
        if(!idle)idleSince=0;else if(!idleSince)idleSince=now;
        if(idleSince&&now-idleSince>=4000){
            if(const char* h=gCore.rl.TakeHint(RelicUI::KeyName(gRelicVk))){gCore.ui.ShowSortieHint(h);Log("RELIC_HUB_HINT|%s",h);}
        }
    }
    gLoading.BuildFrame();
    const bool drew=gCore.BuildFrame(in,gCore.ui.Visible()||gCore.sy.Visible()||gCore.ui.LanPanelOpen()||gCore.ui.LotteryOwnsInput()||gCore.sy.RunViewOwnsInput()||gCore.rl.Visible()||gCore.yy.Visible()||gCore.od.Visible()||gCore.tr.Visible(),{float(gBbW),float(gBbH)},&sortie,&hud);
    if(const std::uint32_t d=gCore.reroll.TakeClick()){
        const std::uint32_t queued=gRerollPress?gRerollPress(d):0;
        Log("ABYSS_REROLL_CLICK|dialog=%08X|queued=%u",d,queued);
    }
    ForgeAnswers();
    gRerollUp=gCore.reroll.Up()||gForgeUp;
    gTossUp=gCore.toss.Up();
    if(const bool lot=gCore.ui.LotteryOwnsInput();lot!=gLotteryOwnsInput){   // the panel takes the keys and frees the mouse
        if(lot){gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);}
        gLotteryOwnsInput=lot;
        Log("ABYSS_LOTTERY_PANEL|open=%u",unsigned(lot));
    }
    {static bool relicShown=false;if(gCore.rl.Visible()!=relicShown){relicShown=gCore.rl.Visible();
        Log("ABYSS_RELIC_PAGE|open=%u|bound=%u|loaded=%u|relics=%d",unsigned(relicShown),unsigned(gCore.rl.Bound()),unsigned(gCore.rl.CoreLoaded()),gCore.rl.Count());}}
    if(const bool own=gCore.sy.RunViewOwnsInput()||gCore.rl.Visible()||gCore.pick.Owns();own!=gRunOwnsInput){   // 本局诅咒 / 遗物 / 记录 take the keys and free the mouse
        if(own){gWindowInput.DiscardPresses();if(oClipCursor)oClipCursor(nullptr);}
        gRunOwnsInput=own;
        Log("ABYSS_RUN_CURSES|open=%u|relic=%u|record=%u|coop=%u|pause=%d|curses=%d|brave=%u",unsigned(own),unsigned(gCore.rl.Visible()),unsigned(gCore.rl.RecordShown()),unsigned(hud.run.coop),hud.run.pause,
            shenyuan::CurseCount(hud.run.curse.tiers),unsigned(hud.run.curse.brave));
    }
    dm_pause::GiveWay(gRunOwnsInput||gCore.rl.IntroOn());   //  and over the settle shot
    if(const int wish=gCore.sy.TakePauseWish();wish>=0){
        const int result=dm_pause::Request(wish,1);
        Log("ABYSS_RUN_CURSES_PAUSE|want=%d|result=%d|state=%d",wish,result,hud.run.pause);
    }
    gCreditsOwnsInput=gCore.credits.Active()||gCore.yy.Visible()||gCore.od.Visible()||gCore.tr.Visible();
    cost.stages.uiBuildMs = gCore.timing.uiBuildMs;
    if(gCore.ui.TakeInviteOpen())OpenFromInvite(sortie.visible);
    LanAfterFrame();
    gInviteListening=gCore.ui.InviteShown()||gCore.ui.VoteActive();
    if(static int inviteStage=0;gCore.ui.InviteStage()!=inviteStage){
        inviteStage=gCore.ui.InviteStage();
        Log("ABYSS_PARTY_INVITE|stage=%s|host_open=%u|allowed=%u|list_visible=%u",inviteStage==1?"card":inviteStage==2?"badge":"none",
            unsigned(hud.invite.hostOpen),unsigned(hud.invite.allowed),unsigned(sortie.visible));
    }
    gUiVisible=gCore.ui.Visible()||gCore.sy.Visible();gUiHandoff=gCore.ui.HandoffActive();gSortieFocused=gCore.ui.SortieFocused();
    abyss_entry::runtime.uiOwnsInput=gUiVisible||gUiHandoff||gLanOwnsInput||gLotteryOwnsInput||gCreditsOwnsInput||gRunOwnsInput;
    {   // Native list moves teach the cursor sound; our open screen mutes the list behind it.
        static int soundSel=-1;
        const bool listing=sortie.visible&&!gUiVisible&&!gUiHandoff&&!gCore.ui.DepartActive();
        const bool moved=listing&&soundSel>=0&&sortie.nativeSel!=soundSel;
        soundSel=listing?sortie.nativeSel:-1;
        abyss_sound::runtime.Frame(listing,moved,gUiVisible);
    }
    if(backendReceipt&&!gUiHandoff){gBackendReleasedGeneration=gCommitSerial;gWindowInput.DiscardPresses();
        Log("ABYSS_NATIVE_BACKEND_CONTROLS|request=%llu|dialog_or_hero=1|ui_released=1",static_cast<unsigned long long>(gCommitSerial));}
    if(wasBlocking&&!gUiVisible&&!gUiHandoff&&!gSortieFocused&&!gLanOwnsInput&&!gLotteryOwnsInput&&!gCreditsOwnsInput&&!gRunOwnsInput){
        gBlockUntil=GetTickCount64()+300;
        if(settingsWereUp)abyss_entry::runtime.settleUntil=GetTickCount64()+800;  // the 300 ms above, then 500 ms of a list that has only just come back
    }
    if(!drew)return;
    FrameStage(10);
    UINT bi = sc->GetCurrentBackBufferIndex();
    if (bi >= gFrames.size()) return;
    FrameCtx& f = gFrames[bi];
    LARGE_INTEGER fenceBegin{}; QueryPerformanceCounter(&fenceBegin);
    const UINT64 completed = gFence->GetCompletedValue();
    cost.stages.fenceWaitMs += OverlayCost::Ms(fenceBegin);
    if (completed == UINT64_MAX) {
        abyss_removed::Report(gDevice, "draw-fence", DXGI_ERROR_DEVICE_REMOVED, sc);
        Log("overlay draw stopped: GPU device removed");
        gCoreFailed = true; return;
    }
    // Protect the allocator AND the exact ImGui upload-buffer slot. Busy frames
    // still process UI/input/state above, but never wait for the game queue here.
    if (!abyss_gpu::Completed(completed, f.fence)) { cost.busySkip = true; return; }
    LARGE_INTEGER recordBegin{}; QueryPerformanceCounter(&recordBegin);
    bool recorded = true, executed = false;
    const auto submission = abyss_gpu::Submit(
        [&]() { return f.alloc->Reset(); },
        [&]() { return gCl->Reset(f.alloc, nullptr); },
        [&]() {
            const bool hdr = gHdr.mode != HdrComposite::kNone;
            if (hdr) { gHdr.BeginUi(gCl); recorded = gCore.Render(gCl, bi); }
            if (!recorded) return;
            D3D12_RESOURCE_BARRIER b{};
            b.Transition.pResource = f.back;
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            gCl->ResourceBarrier(1, &b);
            if (hdr) gHdr.Composite(gCl, f.rtv);
            else { gCl->OMSetRenderTargets(1, &f.rtv, FALSE, nullptr); recorded = gCore.Render(gCl, bi); }
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            gCl->ResourceBarrier(1, &b);
        },
        [&]() { const HRESULT hr = gCl->Close(); return FAILED(hr) ? hr : (recorded ? S_OK : E_FAIL); },
        [&]() { ID3D12CommandList* lists[] = {gCl}; gQueue->ExecuteCommandLists(1, lists); executed = true; },
        [&]() { return gQueue->Signal(gFence, gFenceVal + 1); });
    cost.stages.recordMs = OverlayCost::Ms(recordBegin);
    if (!submission) {
        if (executed) gOverlaySubmissionUnfenced = true;
        abyss_removed::Report(gDevice, abyss_gpu::Name(submission.step), submission.code, sc);
        Log("overlay draw stopped: %s hr=0x%08X; %s", abyss_gpu::Name(submission.step), unsigned(submission.code), gCore.error.c_str());
        gCoreFailed = true; return;
    }
    f.fence = ++gFenceVal;
    gLoading.Submitted();
}

// ------------------------------------------------------------------ swapchain hooks
// Present can reach us twice in one frame (entry hook plus a tail hook added by the watchdog below, when
// another overlay's trampoline still carries the old jump). Only the outermost call draws.
static thread_local int tPresentDepth = 0;
static HRESULT STDMETHODCALLTYPE hkPresent(IDXGISwapChain3* sc, UINT sync, UINT flags) {
    if (tPresentDepth++ == 0) {
        ++gPresentCalls; tGamePresent=false;
        if (!(flags & DXGI_PRESENT_TEST)) OnPresent(sc);
        if (tGamePresent) gPresentGap.Forward();
    }
    const HRESULT r = oPresent(sc, sync, flags);
    if (--tPresentDepth==0 && tGamePresent) gPresentGap.End(GetTickCount64(),unsigned(r));
    return r;
}
static HRESULT STDMETHODCALLTYPE hkPresent1(IDXGISwapChain3* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) {
    if (tPresentDepth++ == 0) {
        ++gPresentCalls; tGamePresent=false;
        if (!(flags & DXGI_PRESENT_TEST)) OnPresent(sc);
        if (tGamePresent) gPresentGap.Forward();
    }
    const HRESULT r = oPresent1(sc, sync, flags, p);
    if (--tPresentDepth==0 && tGamePresent) gPresentGap.End(GetTickCount64(),unsigned(r));
    return r;
}
// Spots on the Present / Present1 jump chains that we have hooked: [0] is the dxgi entry hooked at startup,
// the rest are chain tails taken by the watchdog. `patch` = our jump as written, `pristine` = the bytes before.
struct ChainHook { std::atomic<void*> target{nullptr}; std::atomic<void*> original{nullptr}; std::array<unsigned char, 8> patch{}, pristine{}; };
static std::array<ChainHook, 8> gPresentChain{}, gPresent1Chain{};
template<std::size_t N> static HRESULT STDMETHODCALLTYPE hkTailPresent(IDXGISwapChain3* sc, UINT sync, UINT flags) {
    const auto original = reinterpret_cast<PresentFn>(gPresentChain[N].original.load(std::memory_order_acquire));
    if (tPresentDepth++ == 0) {
        ++gPresentCalls; tGamePresent=false;
        if (!(flags & DXGI_PRESENT_TEST)) OnPresent(sc);
        if (tGamePresent) gPresentGap.Forward();
    }
    const HRESULT r = original ? original(sc, sync, flags) : E_FAIL;
    if (--tPresentDepth==0 && tGamePresent) gPresentGap.End(GetTickCount64(),unsigned(r));
    return r;
}
template<std::size_t N> static HRESULT STDMETHODCALLTYPE hkTailPresent1(IDXGISwapChain3* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) {
    const auto original = reinterpret_cast<Present1Fn>(gPresent1Chain[N].original.load(std::memory_order_acquire));
    if (tPresentDepth++ == 0) {
        ++gPresentCalls; tGamePresent=false;
        if (!(flags & DXGI_PRESENT_TEST)) OnPresent(sc);
        if (tGamePresent) gPresentGap.Forward();
    }
    const HRESULT r = original ? original(sc, sync, flags, p) : E_FAIL;
    if (--tPresentDepth==0 && tGamePresent) gPresentGap.End(GetTickCount64(),unsigned(r));
    return r;
}
static HRESULT STDMETHODCALLTYPE hkResizeBuffers(IDXGISwapChain3* sc, UINT n, UINT w, UINT h, DXGI_FORMAT fmt, UINT fl) {
    if(!RenderSwapMatches(sc))return oResizeBuffers(sc,n,w,h,fmt,fl);
    if (gRenderSwapIdentity) gPresentGap.Resizing(GetTickCount64(),1);
    std::lock_guard<std::recursive_mutex> lock(gRenderMx);
    ReleaseTargets();
    HRESULT r = oResizeBuffers(sc, n, w, h, fmt, fl);
    if (gRenderSwapIdentity) gPresentGap.Resized(GetTickCount64(),unsigned(r));
    if (FAILED(r)) abyss_removed::Report(gDevice, "resize", r, sc);
    Log("ResizeBuffers %ux%u fmt=%d -> 0x%08X", w, h, (int)fmt, (unsigned)r);
    if (fmt != DXGI_FORMAT_UNKNOWN && gCore.ready && fmt != gRtvFormat) {
        Log("backbuffer format changed; overlay disabled until restart");
        gCoreFailed = true;
    }
    return r;
}
static HRESULT STDMETHODCALLTYPE hkResizeBuffers1(IDXGISwapChain3* sc, UINT n, UINT w, UINT h, DXGI_FORMAT fmt, UINT fl,
                                                  const UINT* mask, IUnknown* const* queues) {
    if(!RenderSwapMatches(sc))return oResizeBuffers1(sc,n,w,h,fmt,fl,mask,queues);
    if (gRenderSwapIdentity) gPresentGap.Resizing(GetTickCount64(),2);
    std::lock_guard<std::recursive_mutex> lock(gRenderMx);
    ReleaseTargets();
    const HRESULT r = oResizeBuffers1(sc, n, w, h, fmt, fl, mask, queues);
    if (gRenderSwapIdentity) gPresentGap.Resized(GetTickCount64(),unsigned(r));
    if (FAILED(r)) abyss_removed::Report(gDevice, "resize1", r, sc);
    return r;
}
static HRESULT STDMETHODCALLTYPE hkSetColorSpace1(IDXGISwapChain3* sc, DXGI_COLOR_SPACE_TYPE cs) {
    if(!RenderSwapMatches(sc))return oSetColorSpace1(sc,cs);
    gColorSpace = cs;
    Log("SetColorSpace1 %d", (int)cs);
    return oSetColorSpace1(sc, cs);
}
// A window alone can predate D3D12 by many seconds (LAN). Inspect the *returned*
// swapchain, including when width/height in the caller's descriptor were zero.
// Never retain the factory's queue or chain, which can be temporary.
static void NoteGameChain(IDXGISwapChain* sc, std::atomic<HWND>& created) {
    DXGI_SWAP_CHAIN_DESC d{};
    DWORD pid = 0;
    if (!sc || FAILED(sc->GetDesc(&d)) || !d.OutputWindow ||
        d.BufferDesc.Width < 320 || d.BufferDesc.Height < 200 ||
        !GetWindowThreadProcessId(d.OutputWindow, &pid) || pid != GetCurrentProcessId()) return;
    ID3D12Device* device = nullptr;
    if (FAILED(sc->GetDevice(IID_PPV_ARGS(&device))) || !device) return;
    device->Release();
    created.store(d.OutputWindow);
}
static HRESULT STDMETHODCALLTYPE hkCreateSC(IDXGIFactory* f, IUnknown* dev, DXGI_SWAP_CHAIN_DESC* d, IDXGISwapChain** sc) {
    const HRESULT hr = oCreateSC(f, dev, d, sc);
    if (SUCCEEDED(hr) && sc) NoteGameChain(*sc, gCreatedWindow);
    return hr;
}
static HRESULT STDMETHODCALLTYPE hkCreateSCForHwnd(IDXGIFactory2* f, IUnknown* dev, HWND hwnd, const DXGI_SWAP_CHAIN_DESC1* d,
                                                   const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fd, IDXGIOutput* out, IDXGISwapChain1** sc) {
    const HRESULT hr = oCreateSCForHwnd(f, dev, hwnd, d, fd, out, sc);
    if (SUCCEEDED(hr) && sc) NoteGameChain(*sc, gCreatedWindow1);
    return hr;
}

// ------------------------------------------------------------------ install
// Our overlay DLLs (EmoteWheel, Wardrobe, DamageMeter, Abyss) hook the same system entries
// within the same second, each with its own MinHook. MinHook copies an entry when it creates a
// hook and writes its jump when it enables it: two DLLs doing that at once both get MH_OK, but
// the first jump is overwritten. Losing the ExecuteCommandLists callback would prevent
// Abyss from opening 永夜. Serialize hook installation across DLLs with this
// process-wide mutex; a wait of 0 only tries.
struct HookInstallLock {
    HANDLE held = nullptr;
    explicit HookInstallLock(DWORD waitMs = 3000) noexcept {
        static const HANDLE shared = CreateMutexW(nullptr, FALSE, (L"Local\\EldenNR-HookInstall-" + std::to_wstring(GetCurrentProcessId())).c_str());
        const DWORD wait = shared != nullptr ? WaitForSingleObject(shared, waitMs) : WAIT_FAILED;
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) held = shared;
    }
    ~HookInstallLock() { if (held != nullptr) ReleaseMutex(held); }
    HookInstallLock(const HookInstallLock&) = delete;
    HookInstallLock& operator=(const HookInstallLock&) = delete;
};
static void InstallTrainingMore(){
    HookInstallLock lock;
    (void)training_more::Install(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),Log);
}
static bool Hook(void* target, void* detour, void** orig, const char* name) {
    if (!target) { Log("hook %s: no target", name); return false; }
    HookInstallLock lock;
    MH_STATUS s = MH_CreateHook(target, detour, orig);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("hook %s @%p: %s", name, target, MH_StatusToString(s));
    return s == MH_OK;
}

static bool ChainBytes(const void* at, void* out, std::size_t n) noexcept {
    __try { std::memcpy(out, at, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool ChainExecutable(const void* at) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(at, &info, sizeof info) != sizeof info || info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const DWORD p = info.Protect & 0xFF;
    return p == PAGE_EXECUTE || p == PAGE_EXECUTE_READ || p == PAGE_EXECUTE_READWRITE || p == PAGE_EXECUTE_WRITECOPY;
}
// Follows unconditional jumps from the dxgi entry. Returns the first spot that is one of our live hooks
// (`live` set) or the first real code (the tail); null if the chain cannot be read.
static void* ChainEnd(void* at, const std::array<ChainHook, 8>& hooks, bool& live) noexcept {
    live = false;
    std::array<void*, 32> seen{};   // each hooking overlay adds two hops (patched spot + relay)
    for (std::size_t depth = 0; depth < seen.size(); ++depth) {
        std::array<unsigned char, 8> bytes{};
        if (!ChainExecutable(at) || !ChainBytes(at, bytes.data(), bytes.size())) return nullptr;
        for (const auto& h : hooks) if (h.target.load() == at && h.patch == bytes) { live = true; return at; }
        for (std::size_t i = 0; i < depth; ++i) if (seen[i] == at) return nullptr;
        seen[depth] = at;
        const auto a = reinterpret_cast<std::uintptr_t>(at);
        if (bytes[0] == 0xE9) { std::int32_t d = 0; std::memcpy(&d, bytes.data() + 1, 4); at = reinterpret_cast<void*>(a + 5 + std::intptr_t(d)); }
        else if (bytes[0] == 0xEB) at = reinterpret_cast<void*>(a + 2 + std::intptr_t(std::int8_t(bytes[1])));
        else if (bytes[0] == 0xFF && bytes[1] == 0x25) {
            std::int32_t d = 0; std::memcpy(&d, bytes.data() + 2, 4);
            if (!ChainBytes(reinterpret_cast<const void*>(a + 6 + std::intptr_t(d)), &at, sizeof at)) return nullptr;
        } else return at;
    }
    return nullptr;
}
// Hooks `target` with MinHook and remembers our jump and the bytes it replaced in `h`.
static bool ChainHookAt(ChainHook& h, void* target, void* detour) {
    void* original = nullptr;
    if (MH_CreateHook(target, detour, &original) != MH_OK) return false;
    if (!ChainBytes(target, h.pristine.data(), h.pristine.size())) { MH_RemoveHook(target); return false; }
    h.original.store(original, std::memory_order_release);
    if (MH_EnableHook(target) != MH_OK || !ChainBytes(target, h.patch.data(), h.patch.size())) {
        MH_RemoveHook(target); h.original.store(nullptr); return false;
    }
    h.target.store(target, std::memory_order_release);
    return true;
}
// RTSS puts its own jump back on the Present entry after we hook it, and other overlays re-hook the
// chain; either can route around our hook for good (offline with RTSS running: Abyss saw one
// Present and then none, so 永夜 could not open). Called after 2 s without a Present: if our jump was put
// back to the original bytes it is written again, otherwise the chain tail gets a spare detour.
template<class Fn>
static void RefreshPresentChain(void* entry, std::array<ChainHook, 8>& hooks, const std::array<Fn, 8>& detours, const char* name) {
    if (!entry || !hooks[0].target.load()) return;
    bool live = false;
    void* end = ChainEnd(entry, hooks, live);
    if (!end) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) Log("ABYSS_PRESENT_CHAIN|entry=%s|action=unwalkable", name);
        return;
    }
    if (live) return;
    for (std::size_t i = 0; i < hooks.size(); ++i) {
        if (hooks[i].target.load() != end) continue;
        std::array<unsigned char, 8> now{};
        bool ok = false;
        if (ChainBytes(end, now.data(), now.size()) && now == hooks[i].pristine) {
            (void)MH_DisableHook(end);
            ok = MH_EnableHook(end) == MH_OK && ChainBytes(end, now.data(), now.size()) && now == hooks[i].patch;
        }
        Log("ABYSS_PRESENT_CHAIN|entry=%s|action=rearm|slot=%zu|target=%p|ok=%d", name, i, end, ok ? 1 : 0);
        return;
    }
    for (std::size_t i = 1; i < hooks.size(); ++i) {
        if (hooks[i].target.load() != nullptr) continue;
        const bool ok = ChainHookAt(hooks[i], end, reinterpret_cast<void*>(detours[i]));
        Log("ABYSS_PRESENT_CHAIN|entry=%s|action=tail|slot=%zu|target=%p|ok=%d", name, i, end, ok ? 1 : 0);
        return;
    }
    Log("ABYSS_PRESENT_CHAIN|entry=%s|action=no_free_slot|target=%p", name, end);
}
static void RefreshPresentChains() {
    static const std::array<PresentFn, 8> present{hkPresent, hkTailPresent<1>, hkTailPresent<2>, hkTailPresent<3>,
                                                  hkTailPresent<4>, hkTailPresent<5>, hkTailPresent<6>, hkTailPresent<7>};
    static const std::array<Present1Fn, 8> present1{hkPresent1, hkTailPresent1<1>, hkTailPresent1<2>, hkTailPresent1<3>,
                                                    hkTailPresent1<4>, hkTailPresent1<5>, hkTailPresent1<6>, hkTailPresent1<7>};
    RefreshPresentChain(gPresentEntry, gPresentChain, present, "Present");
    RefreshPresentChain(gPresent1Entry, gPresent1Chain, present1, "Present1");
}

static unsigned InstallFactoryHook() {
    // Nightreign calls slot 10, which does not have to pass through slot 15.
    unsigned installed = 0;
    IDXGIFactory2* fac = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&fac)))) {
        if (Hook((*(void***)fac)[10], hkCreateSC, (void**)&oCreateSC, "IDXGIFactory::CreateSwapChain")) installed |= 1;
        if (Hook((*(void***)fac)[15], hkCreateSCForHwnd, (void**)&oCreateSCForHwnd, "IDXGIFactory2::CreateSwapChainForHwnd")) installed |= 2;
        fac->Release();
    }
    return installed;
}

// RTSS 7.3.4 and older keep the queue of the most recently created swapchain as a raw pointer and
// build their D3D11On12 OSD device on it seconds later. A probe swapchain on a private queue that
// is released afterwards leaves that pointer dangling, and RTSS then crashes inside d3d11.dll
// . The probe therefore uses the game's own queue: a DIRECT queue that has
// kept executing for a second (startup queues the game drops do not). Owned reference or null.
// One probe attempt; false when no swapchain vtable was reached (GraphicsThread retries).
static bool InstallGraphicsHooks(int attempt = 1) {
    WNDCLASSEXW wc{sizeof(wc), CS_HREDRAW | CS_VREDRAW, DefWindowProcW, 0, 0, GetModuleHandleW(nullptr)};
    wc.lpszClassName = L"AbyssWalkDummy";
    RegisterClassExW(&wc);
    HWND w = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);

    ID3D12Device* dev = nullptr;
    ID3D12CommandQueue* q = nullptr;
    IDXGIFactory4* fac = nullptr;
    IDXGISwapChain1* sc = nullptr;
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = sd.Height = 64;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    bool probed = false;
    const char* step = "device";
    HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev));
    if (SUCCEEDED(hr)) { step = "queue"; hr = dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)); }
    if (SUCCEEDED(hr)) { step = "factory"; hr = CreateDXGIFactory1(IID_PPV_ARGS(&fac)); }
    if (SUCCEEDED(hr)) {
        const ULONGLONG waitStart = GetTickCount64();
        auto* game = ecl_probe::WaitForGameQueue(q, dev, fac, kProbeQueueWaitMs, QueueLog);
        // No game queue in time: the private queue and device stay alive instead.
        if (!game) { q->AddRef(); dev->AddRef(); gProbeDevice = dev; }
        gProbeQueue = game ? game : q;
        Log("ABYSS_PROBE_QUEUE|source=%s|queue=%p|wait_ms=%llu", game ? "game" : "private_kept", gProbeQueue,
            (unsigned long long)(GetTickCount64() - waitStart));
        step = "swapchain";
        // Composition first: the same dxgi swapchain class (identical Present/Present1/ResizeBuffers entries)
        // without going through the overlays' CreateSwapChainForHwnd hooks. NVIDIA
        // Smooth Motion's ForHwnd hook kept a jump to an older overlay hook's freed stub, so every ForHwnd probe
        // crashed ~10 s into the launch. The window path stays as the fallback.
        hr = fac->CreateSwapChainForComposition(gProbeQueue, &sd, nullptr, &sc);
        const bool composed = SUCCEEDED(hr);
        if (!composed) {
            sc = nullptr;
            hr = oCreateSCForHwnd ? oCreateSCForHwnd(fac, gProbeQueue, w, &sd, nullptr, nullptr, &sc)
                                  : fac->CreateSwapChainForHwnd(gProbeQueue, w, &sd, nullptr, nullptr, &sc);
        }
        Log("ABYSS_PROBE_SWAPCHAIN|kind=%s|hr=0x%08lX", composed ? "composition" : "hwnd", (unsigned long)hr);
        probed = SUCCEEDED(hr) && sc != nullptr;
        // Even the failure paths may have handed a raw pointer to an overlay.
    }
    if (probed) {
        ecl_probe::Learn(sc, gProbeQueue, QueueLog);
        void** scv = *(void***)sc;
        // The entry hooks are slot 0 of the chain records, so the watchdog can tell later whether they are still ours.
        gPresentEntry = scv[8]; gPresent1Entry = scv[22];
        {
            HookInstallLock lock;
            ChainHook& h = gPresentChain[0];
            const bool read = ChainBytes(scv[8], h.pristine.data(), h.pristine.size());
            if (Hook(scv[8], hkPresent, (void**)&oPresent, "IDXGISwapChain::Present") && read && ChainBytes(scv[8], h.patch.data(), h.patch.size()))
                h.target.store(scv[8], std::memory_order_release);
        }
        Hook(scv[13], hkResizeBuffers, (void**)&oResizeBuffers, "IDXGISwapChain::ResizeBuffers");
        {
            HookInstallLock lock;
            ChainHook& h = gPresent1Chain[0];
            const bool read = ChainBytes(scv[22], h.pristine.data(), h.pristine.size());
            if (Hook(scv[22], hkPresent1, (void**)&oPresent1, "IDXGISwapChain1::Present1") && read && ChainBytes(scv[22], h.patch.data(), h.patch.size()))
                h.target.store(scv[22], std::memory_order_release);
        }
        Hook(scv[38], hkSetColorSpace1, (void**)&oSetColorSpace1, "IDXGISwapChain3::SetColorSpace1");
        Hook(scv[39], hkResizeBuffers1, (void**)&oResizeBuffers1, "IDXGISwapChain3::ResizeBuffers1");
    } else {
        Log("ABYSS_GRAPHICS_PROBE_FAIL|attempt=%d|step=%s|hr=0x%08lX|window=%d", attempt, step, (unsigned long)hr, w != nullptr ? 1 : 0);
    }
    if (sc) sc->Release();
    if (fac) fac->Release();
    if (q) q->Release();
    if (dev) dev->Release();
    if (w) DestroyWindow(w);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return probed;
}
//  player diag: the probe failed once before queue capture (HRESULT not
// logged then) and that whole game ran without Present: no session poll, no lease, no receipt, so
// 永夜 never armed on that PC while the party left on it. Other boots of the same PC probed fine.
static constexpr int kGraphicsAttempts = 30, kGraphicsQuickAttempts = 10;
static constexpr DWORD kGraphicsQuickRetryMs = 3000, kGraphicsSlowRetryMs = 20000;

// Diagnostics only: keep window_at_load comparable across launches. Never use it to authorize a probe.
static BOOL CALLBACK FindGameWindow(HWND w, LPARAM found) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    RECT r{};
    if (pid == GetCurrentProcessId() && IsWindowVisible(w) && GetWindowRect(w, &r) && r.right - r.left >= 640) {
        *reinterpret_cast<bool*>(found) = true;
        return FALSE;
    }
    return TRUE;
}
static bool GameWindowExists() {
    bool found = false;
    EnumWindows(FindGameWindow, reinterpret_cast<LPARAM>(&found));
    return found;
}
static bool VisibleGameWindow(HWND w) {
    DWORD pid = 0;
    RECT r{};
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId() &&
           IsWindowVisible(w) && GetClientRect(w, &r) && r.right >= 320 && r.bottom >= 200;
}

// A late load or an overlay can miss both factory calls. On the supported EXE use the
// game's published swapchain list as an independent witness. Read data only: never
// call through, retain, or hook a pointer sampled from a game-owned record.
static bool HasGameChainLayout(std::uintptr_t image) {
    static constexpr unsigned char manager[] = {0x48,0x89,0x05,0xb4,0x2f,0xb1,0x02}; // -> 4697D08
    static constexpr unsigned char list[] = {0x48,0x8b,0xb9,0xc8,0x01,0,0,0x45,0x32,0xff,0x48,0x8b,0xf1,0x48,0x3b,0xb9,0xd0,0x01,0,0};
    static constexpr unsigned char append[] = {0x49,0x81,0x47,0x10,0x88,0x01,0,0};
    auto matches = [image](std::uintptr_t rva, const auto& bytes) {
        unsigned char actual[sizeof(bytes)]{};
        return abyss_menu::ReadProcess(nullptr, image + rva, actual, sizeof actual) && !memcmp(actual, bytes, sizeof actual);
    };
    return matches(0x1B84D4D, manager) && matches(0x1B8AE60, list) && matches(0x1B87AF0, append);
}
static HWND PublishedGameWindow(std::uintptr_t image) {
    using Address = std::uintptr_t;
    auto read = [](Address at, auto& value) { return abyss_menu::Read(abyss_menu::ReadProcess, nullptr, at, value); };
    Address manager = 0;
    struct { Address begin, end; } list{};
    constexpr Address stride = 0x188;
    if (!image || !read(image + 0x4697D08, manager) || !manager || !read(manager + 0x1C8, list) ||
        !list.begin || list.end <= list.begin || (list.end - list.begin) % stride || list.end - list.begin > 8 * stride)
        return nullptr;
    for (Address at = list.begin; at < list.end; at += stride) {
        // 1B87974: wrapper at +0, desc at +10 (window +28). 212AC35 copies
        // the CreateSwapChain output to wrapper[0] only on the success path.
        Address wrapper = 0, swap = 0, table = 0;
        HWND w = nullptr;
        void* present = nullptr;
        if (read(at, wrapper) && wrapper && read(wrapper, swap) && swap && read(swap, table) && table &&
            read(table + 8 * sizeof(void*), present) && ChainExecutable(present) &&
            read(at + 0x38, w) && VisibleGameWindow(w)) return w;
    }
    return nullptr;
}
static HWND GameChainWindow(std::uintptr_t image, const char*& source) {
    if (HWND w = gCreatedWindow.load(); VisibleGameWindow(w)) { source = "CreateSwapChain"; return w; }
    if (HWND w = gCreatedWindow1.load(); VisibleGameWindow(w)) { source = "CreateSwapChainForHwnd"; return w; }
    source = "game_list";
    return PublishedGameWindow(image);
}
// NvPresent64 (LAN, ): no elapsed time or visible window alone authorizes a
// D3D12 probe. Keep the Steam/RTSS settling interval after positive evidence.
static void WaitForGameChain(std::uintptr_t image) {
    const ULONGLONG start = GetTickCount64();
    HWND pending = nullptr;
    ULONGLONG since = start, report = 15000;
    const char* source = nullptr;
    for (;;) {
        const HWND w = GameChainWindow(image, source);
        const ULONGLONG now = GetTickCount64();
        if (pending != w) {
            pending = w; since = now;
            if (w) Log("ABYSS_GAME_SWAPCHAIN|source=%s|hwnd=%p|wait_ms=%llu", source, w, now - start);
        }
        if (w && now - since >= 3000) {
            Log("installing graphics hooks (%s, %llu ms after wait start)", source, now - start);
            return;
        }
        if (now - start >= report) {
            Log("ABYSS_GRAPHICS_PENDING|wait_ms=%llu|game_list=%d|hwnd=%p", now - start, image != 0, w);
            report += 30000;
        }
        Sleep(50);
    }
}
static DWORD WINAPI GraphicsThread(LPVOID gameImage) {
    WaitForGameChain(reinterpret_cast<std::uintptr_t>(gameImage));
    for (int attempt = 1; !InstallGraphicsHooks(attempt); ++attempt) {
        if (attempt >= kGraphicsAttempts) { Log("dummy D3D12 setup failed; overlay unavailable|attempts=%d", attempt); break; }
        Sleep(attempt < kGraphicsQuickAttempts ? kGraphicsQuickRetryMs : kGraphicsSlowRetryMs);
    }
    // Watchdog: after 2 s without a single Present, look at the jump chain again (see RefreshPresentChain).
    // While Presents arrive the chain is left alone: RTSS re-hooking briefly restores the entry, and hooking in
    // that window would put us on the chain twice.
    unsigned long long seen = gPresentCalls.load(std::memory_order_relaxed);
    int quiet = 0;
    for (;;) {
        Sleep(1000);
        const unsigned long long calls = gPresentCalls.load(std::memory_order_relaxed);
        quiet = calls == seen ? quiet + 1 : 0;
        seen = calls;
        if (quiet < 2) continue;
        HookInstallLock lock(0);
        if (lock.held != nullptr) RefreshPresentChains();
    }
}

// The game's pad goes through Steam Input; muted like the keyboard while our UI owns input.
static steam_input::Digital* hkSteamDigital(void* self, steam_input::Digital* out, std::uint64_t pad, std::uint64_t action) {
    out = gSteamPad.digital(self, out, pad, action);
    if (!out || tOwnPadRead) return out;   // our own reads, whatever route they took to get here
    if (InputBlocked()) out->state = false;
    else if (gSelectMapKey && action && action == gSteamPad.buttons[9]) out->state = false;   // pad_c_left (View): 选角's map key opens 查看
    if (action && action == gSteamPad.buttons[11]) pad_held::Game(pad_held::kSteam, pad_held::kRB, out->state);   // pad_r_shoulder
    return out;
}
static steam_input::Analog* hkSteamAnalog(void* self, steam_input::Analog* out, std::uint64_t pad, std::uint64_t action) {
    out = gSteamPad.analog(self, out, pad, action);
    if (!out || tOwnPadRead) return out;
    if (InputBlocked()) out->x = out->y = 0;
    if (action && action == gSteamPad.axes[1]) pad_held::Game(pad_held::kSteam, pad_held::kRT, out->x > .5f);   // pad_r_trigger
    return out;
}
// The game's xinput1_4 is patched only after it has shown the pad twice in a row: then the
// game reads that pad through XInput. A Steam-managed pad never shows there, and patching
// xinput1_4 under Steam Input left players unable to attack until their first death.
static bool MuteGameXInput() {
    static int seen = 0;
    HMODULE xi = GetModuleHandleW(L"xinput1_4.dll");
    if (!xi) return true;
    auto game = (XGetStateFn)GetProcAddress(xi, "XInputGetState");
    XINPUT_STATE s{};
    if (!game || gPadSlot < 0 || game(DWORD(gPadSlot), &s) != ERROR_SUCCESS) { seen = 0; return false; }
    if (++seen < 2) return false;
    void* ex = (void*)GetProcAddress(xi, (LPCSTR)100);  // XInputGetStateEx (guide button)
    Hook((void*)game, (void*)hkXGetState, (void**)&oXGetState, "XInputGetState");
    if (ex && ex != (void*)game) Hook(ex, (void*)hkXGetStateEx, (void**)&oXGetStateEx, "XInputGetStateEx");
    Log("pad: the game reads xinput slot %d, muted there while the UI is open", gPadSlot);
    return true;
}
// Once a second from the frame: Steam signs in after this DLL loads, and the XInput
// decision waits until Steam Input had its chance (or 30 s without it).
static void PadTick() {
    static ULONGLONG start = 0, next = 0; static bool steamDone = false, xinputDone = false;
    const ULONGLONG now = GetTickCount64();
    if (!start) start = now;
    if ((steamDone && xinputDone) || now < next) return;
    next = now + 1000;
    if (!steamDone) {
        bool retry = false, muted = false;
        if (steam_input::Install(gSteamPad, hkSteamDigital, hkSteamAnalog, &retry, &muted)) {
            steamDone = true;
            Log("steam input: pad readable, %s", muted ? "muted while the UI is open" : "NOT muted (getters could not be wrapped)");
        } else if (!retry || now - start > 120000) {
            steamDone = true;
            Log("steam input: not available");
        }
    }
    if (!xinputDone && (steamDone || now - start > 30000)) xinputDone = MuteGameXInput();
}

static void InstallInputHooks() {
    // Steam hides the pad from the game's xinput1_4; a copy loaded here still sees it.
    for (const wchar_t* name : {L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        HMODULE xi = LoadLibraryW(name);
        gPadRead = xi ? (XGetStateFn)GetProcAddress(xi, "XInputGetState") : nullptr;
        if (gPadRead) {   // which build (newer Windows' xinput1_3 reads through xinput1_4)
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(reinterpret_cast<const BYTE*>(xi) + reinterpret_cast<const IMAGE_DOS_HEADER*>(xi)->e_lfanew);
            Log("pad reader: %ls image=%lu stamp=%08lX", name, nt->OptionalHeader.SizeOfImage, nt->FileHeader.TimeDateStamp);
            break;
        }
    }
    if (!gPadRead) Log("pad reader: none (xinput1_3 / xinput9_1_0 missing), DirectInput only");
    if (const HMODULE lan = GetModuleHandleW(L"EldenNRLanSteam.dll"))   // loaded before us (load_early), LAN launches only
        if ((gLanPad = reinterpret_cast<LanPadFn>(GetProcAddress(lan, "EldenNRLanSteamPad"))) != nullptr) Log("pad reader: lan bridge");
    IDirectInput8W* di = nullptr;
    if (SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, (void**)&di, nullptr))) {
        IDirectInputDevice8W* kb = nullptr;
        if (SUCCEEDED(di->CreateDevice(GUID_SysKeyboard, &kb, nullptr))) {
            void** v = *(void***)kb;
            Hook(v[9], hkDIGetState, (void**)&oDIGetState, "IDirectInputDevice8::GetDeviceState");
            Hook(v[10], hkDIGetData, (void**)&oDIGetData, "IDirectInputDevice8::GetDeviceData");
            kb->Release();
        }
        di->Release();
    }
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    Hook((void*)GetProcAddress(u32, "GetKeyboardState"), hkGetKeyboardState, (void**)&oGetKeyboardState, "GetKeyboardState");
    Hook((void*)GetProcAddress(u32, "GetAsyncKeyState"), hkGetAsyncKeyState, (void**)&oGetAsyncKeyState, "GetAsyncKeyState");
    Hook((void*)GetProcAddress(u32, "GetKeyState"), hkGetKeyState, (void**)&oGetKeyState, "GetKeyState");
    Hook((void*)GetProcAddress(u32, "TranslateMessage"), hkTranslateMessage, (void**)&oTranslateMessage, "TranslateMessage");   //  打字: does the game's loop make WM_CHAR
    Hook((void*)GetProcAddress(u32, "GetRawInputData"), hkGetRawInputData, (void**)&oGetRawInputData, "GetRawInputData");
    Hook((void*)GetProcAddress(u32, "GetRawInputBuffer"), hkGetRawInputBuffer, (void**)&oGetRawInputBuffer, "GetRawInputBuffer");
    Hook((void*)GetProcAddress(u32, "SetCursorPos"), hkSetCursorPos, (void**)&oSetCursorPos, "SetCursorPos");
    Hook((void*)GetProcAddress(u32, "ClipCursor"), hkClipCursor, (void**)&oClipCursor, "ClipCursor");
    Hook((void*)GetProcAddress(u32, "GetCursorPos"), hkGetCursorPos, (void**)&oGetCursorPos, "GetCursorPos");
    Hook((void*)GetProcAddress(u32, "GetPhysicalCursorPos"), hkGetPhysicalCursorPos, (void**)&oGetPhysicalCursorPos, "GetPhysicalCursorPos");
}

// the keys (one reading for every key 遗物 设置 can set): a letter / digit, ~, F1-F12, Del / Ins / Home / End
static int ParseIniKey(const wchar_t* k){
    int n=0;
    if(k[0]&&!k[1]&&(iswalpha(k[0])||iswdigit(k[0])))return int(towupper(k[0]));
    if(k[0]&&!k[1]&&(k[0]==L'~'||k[0]==L'`'))return VK_OEM_3;
    if((k[0]==L'F'||k[0]==L'f')&&swscanf_s(k+1,L"%d",&n)==1&&n>=1&&n<=12)return VK_F1+n-1;
    return !_wcsicmp(k,L"Del")?VK_DELETE:!_wcsicmp(k,L"Ins")?VK_INSERT:!_wcsicmp(k,L"Home")?VK_HOME:!_wcsicmp(k,L"End")?VK_END:0;
}
//read at start and again when the ini changes on disk (F7「按键」in the damage meter writes these rows;
// PollKeysIni). Each read starts from the defaults, as a fresh start does.
static void ReadKeys(){
    gInviteVk=VK_F9;gLanPanelVk=VK_F10;strcpy_s(gLanPanelKey,"F10");gQuestVk='J';gCurseVk='K';gRelicVk=VK_OEM_3;
    wchar_t key[16]{};int n=0;   // the invitation (遗物 设置's 邀请 row since); anything else keeps F9
    GetPrivateProfileStringW(L"Party",L"invite_key",L"F9",key,16,gIni.c_str());
    if(const int vk=ParseIniKey(key))gInviteVk=vk;
    strcpy_s(gInviteKey,RelicUI::KeyName(gInviteVk));
    key[0]=0;n=0;   // F1-F12 other than the invitation key; anything else keeps F10
    GetPrivateProfileStringW(L"Lan",L"panel_key",L"F10",key,16,gIni.c_str());
    if((key[0]==L'F'||key[0]==L'f')&&swscanf_s(key+1,L"%d",&n)==1&&n>=1&&n<=12&&VK_F1+n-1!=gInviteVk){gLanPanelVk=VK_F1+n-1;sprintf_s(gLanPanelKey,"F%d",n);}
    key[0]=0;   // 任务 list (遗物 设置's 任务 row): a key other than the invitation / LAN keys; anything else keeps J
    GetPrivateProfileStringW(L"Quest",L"list_key",L"J",key,16,gIni.c_str());
    if(const int vk=ParseIniKey(key);vk&&vk!=gInviteVk&&vk!=gLanPanelVk)gQuestVk=vk;
    strcpy_s(gQuestKey,RelicUI::KeyName(gQuestVk));
    key[0]=0;   // 深渊's 本局诅咒 (its row): a key other than the invitation / LAN / 任务 keys; anything else keeps K
    GetPrivateProfileStringW(L"Shenyuan",L"curse_key",L"K",key,16,gIni.c_str());
    if(const int vk=ParseIniKey(key);vk&&vk!=gInviteVk&&vk!=gLanPanelVk&&vk!=gQuestVk)gCurseVk=vk;
    strcpy_s(gCurseKey,RelicUI::KeyName(gCurseVk));
    key[0]=0;
    GetPrivateProfileStringW(L"Relic",L"key",L"",key,16,gIni.c_str());   // before: written with every 设置 save, so L there is the old default
    if(const int vk=ParseIniKey(key);vk&&vk!='L'&&vk!=gInviteVk&&vk!=gLanPanelVk&&vk!=gQuestVk&&vk!=gCurseVk)gRelicVk=vk;
    {   // 遗物 设置: the page's own keys, written there; 打开遗物 = [Relic] open_key. 任务 / 本局诅咒 / 邀请 are its
        // rows too (read above, in their own sections)
        key[0]=0;
        GetPrivateProfileStringW(L"Relic",L"open_key",L"",key,16,gIni.c_str());
        if(const int vk=ParseIniKey(key);vk&&vk!=gInviteVk&&vk!=gLanPanelVk&&vk!=gQuestVk&&vk!=gCurseVk)gRelicVk=vk;
        key[0]=0;   // 记录: [Record] key, a key the ones above don't have; else L while that is free, else none
        GetPrivateProfileStringW(L"Record",L"key",L"L",key,16,gIni.c_str());
        auto recordFree=[](int v){return v&&v!=gInviteVk&&v!=gLanPanelVk&&v!=gQuestVk&&v!=gCurseVk&&v!=gRelicVk;};
        if(const int rv=ParseIniKey(key);recordFree(rv))gRecordVk=rv;else gRecordVk=recordFree('L')?'L':0;
        strcpy_s(gRecordKey,gRecordVk?RelicUI::KeyName(gRecordVk):"");
        int vk[RelicUI::kBinds]{};
        vk[RelicUI::BindOpen]=gRelicVk;vk[RelicUI::BindQuest]=gQuestVk;vk[RelicUI::BindCurse]=gCurseVk;vk[RelicUI::BindInvite]=gInviteVk;vk[RelicUI::BindRecord]=gRecordVk;
        for(int b=RelicUI::BindFilter;b<RelicUI::kBinds;++b){
            const char* name=RelicUI::BindKey(b);wchar_t k[16]{};
            GetPrivateProfileStringW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),L"",k,16,gIni.c_str());
            vk[b]=ParseIniKey(k);if(vk[b]==gLanPanelVk)vk[b]=0;
            for(int c=0;c<b;++c)if(vk[b]&&vk[b]==vk[c])vk[b]=0;   // a hand-edited ini: the later one keeps its default
        }
        gCore.rl.SetBinds(vk);gCore.rl.SetReserved(&gLanPanelVk,1);
    }
}
// the keys can change on disk; looked at once a second, read again unless 遗物 设置 waits for a key or a field
// takes text (the next look does it then)
static void PollKeysIni(){
    static ULONGLONG nextAt=0;static FILETIME seen{};static bool have=false;
    const ULONGLONG now=GetTickCount64();
    if(now<nextAt||gIni.empty())return;
    nextAt=now+1000;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if(!GetFileAttributesExW(gIni.c_str(),GetFileExInfoStandard,&a))return;
    if(!have){have=true;seen=a.ftLastWriteTime;return;}
    if(CompareFileTime(&a.ftLastWriteTime,&seen)==0||gCore.rl.WaitingKey())return;
    seen=a.ftLastWriteTime;
    const int before[6]={gInviteVk,gLanPanelVk,gQuestVk,gCurseVk,gRelicVk,gRecordVk};
    ReadKeys();
    const int after[6]={gInviteVk,gLanPanelVk,gQuestVk,gCurseVk,gRelicVk,gRecordVk};
    if(memcmp(before,after,sizeof before)!=0)
        Log("ABYSS_KEYS_RELOADED|invite=%s|lan=%s|quest=%s|curse=%s|relic=%s|record=%s",gInviteKey,gLanPanelKey,gQuestKey,gCurseKey,RelicUI::KeyName(gRelicVk),gRecordKey);
}

static void LoadConfig() {
    // Row 3000 is the only entrance that can depart (Request needs it). Updates keep a player's
    // existing ini, and older ones lack [NativeEntry], so the old switch is no longer read.
    gNativeEntryWanted=true;
    gHdrSetting=GetPrivateProfileIntW(L"Display",L"hdr",-1,gIni.c_str());
    gUiNits=float(GetPrivateProfileIntW(L"Display",L"ui_nits",200,gIni.c_str()));
    gTestDebug=GetPrivateProfileIntW(L"Debug",L"test_debug",0,gIni.c_str())!=0;
    gDebugVisible=gTestDebug&&GetPrivateProfileIntW(L"Debug",L"show_on_start",0,gIni.c_str())!=0;
    gPartyRoomEnabled=GetPrivateProfileIntW(L"Party",L"room",1,gIni.c_str())!=0;
    gPartyInviteEnabled=GetPrivateProfileIntW(L"Party",L"invite",1,gIni.c_str())!=0;
    gLanEnabled=GetPrivateProfileIntW(L"Lan",L"enabled",1,gIni.c_str())!=0;
    gLanRunning=gLanEnabled&&abyss_lan_net::Net::LanLaunch();
    abyss_lan_native::state.wanted=GetPrivateProfileIntW(L"Lan",L"native_invite",1,gIni.c_str())!=0;
    gQuestAlways=GetPrivateProfileIntW(L"Quest",L"always",0,gIni.c_str())!=0;
    ReadKeys();
    {   // 遗物 设置's pad column ([Relic] filter_pad ...: Start X View Y R3 L3) and switches
        unsigned short pad[RelicUI::kPadBinds]{};
        for(int i=0;i<RelicUI::kPadBinds;++i){   // a button name as the page writes it; anything else keeps its default
            const char* name=RelicUI::PadBindKey(i);wchar_t k[16]{};char ascii[16]{};
            GetPrivateProfileStringW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),L"",k,16,gIni.c_str());
            for(int j=0;j<15&&k[j];++j)ascii[j]=k[j]<128?char(k[j]):'?';
            pad[i]=padname::BitOf(ascii);
        }
        gCore.rl.SetPadBinds(pad);
        bool opt[RelicUI::kPrefs]{};   // 跳过抽取动画 off, 获得遗物提示 on unless set there
        for(int o=0;o<RelicUI::kPrefs;++o){const char* name=RelicUI::PrefKey(o);
            opt[o]=GetPrivateProfileIntW(L"Relic",std::wstring(name,name+strlen(name)).c_str(),o==RelicUI::PrefHint?1:0,gIni.c_str())!=0;}
        gCore.rl.SetPrefs(opt);
        gCore.rl.SetSettleMode(GetPrivateProfileIntW(L"Relic",L"settle_anim",0,gIni.c_str())?0:1);gSettleMode=gCore.rl.SettleMode();
        {int g=int(GetPrivateProfileIntW(L"Relic",L"merchant_guard",-1,gIni.c_str()));   //  防误卖
         if(GetPrivateProfileIntW(L"Relic",L"merchant_guard_v",0,gIni.c_str())<2){   //  the 15 s default, written at once: the launcher's lobby reads it here
            const int was=g;g=RelicUI::GuardMoved(g);wchar_t v[8];swprintf_s(v,L"%d",g);
            WritePrivateProfileStringW(L"Relic",L"merchant_guard",v,gIni.c_str());WritePrivateProfileStringW(L"Relic",L"merchant_guard_v",L"2",gIni.c_str());
            Log("RELIC_GUARD_DEFAULT|was=%d|now=%d",was,g);}
         gCore.rl.SetGuardIni(g<0?relic_api::kGuardDefault:g);}
        FindUserIni();   //  加载提示: settings.ini, on unless set there
        {const wchar_t* ui=(gUserIni.empty()?gIni:gUserIni).c_str();
         gTipsIni=GetPrivateProfileIntW(L"Display",L"loading_tips",1,ui)!=0;gCore.rl.SetLoadingTips(gTipsIni);
         gCore.tips.size=loadtips::ClampSize(int(GetPrivateProfileIntW(L"Display",L"loading_tip_size",loadtips::kSizeDefault,ui)));}   //  字号 (launcher)
        LoadDrawLists();   // 抽取's 排除 / 自动标记: settings.ini
    }
    gCore.rl.SetTextSize(int(GetPrivateProfileIntW(L"Display",L"text_scale",uitext::kMin,gIni.c_str())));   // 字号 %, before the font atlas is baked
    {   // Local plans stay beside the save. Online access uses a separate opt-in file.
        wchar_t appdata[32768]{};const DWORD n=GetEnvironmentVariableW(L"APPDATA",appdata,32768);
        if(n&&n<32768){
            const auto folder=std::filesystem::path(appdata)/L"Nightreign"/L"EldenNR-Abyss";
            std::error_code error;std::filesystem::create_directories(folder,error);
            gCore.rl.SetPlanFiles((folder/L"plans.txt").wstring(),abyss_online::Ini());
        }
        gCore.rl.onCurrentTree=[](int hero,yongye::Build& b){
            if(hero<0||hero>=yongye::kHeroCount)return false;
            b=gCore.yy.progress.build[hero];return !b.Empty();
        };
        gCore.rl.onApplyTree=[](int hero,const yongye::Build& b){   // the tree's own rule (LoadPreset): only within the 夜烬等级
            if(hero<0||hero>=yongye::kHeroCount)return false;
            auto& pr=gCore.yy.progress;const yongye::Build old=pr.build[hero];
            pr.build[hero]=b;
            if(!yongye::Valid(pr,hero)){pr.build[hero]=old;return false;}
            gCore.yy.Store();gPlanTreeApplied=true;
            Log("ABYSS_PLAN_TREE|hero=%d|spent=%d|level=%d",hero,yongye::BuildSpent(hero,b),pr.Level());
            return true;
        };
    }
    gTextSaved=uitext::pct;
}

// 0x673F40 (2105 / 2128, tail of the refresh) first puts the default 战技 back on the first [Hero] weapon and the default
// spell on the first catalyst, then sets a 2105 skill only if that skill's SwordArtsParam weapon-type bits (0xEA2380, by wepType)
// take the weapon. NR sets those bits for the heroes' own weapon types, so on a replaced 曲剑 / 特大剑 / 直剑… GearApply's 战技
// (written before, at 0x673AF0) went back to the default. GearApply now also runs right after 0x673F40, writing only.
using StartWeaponFn=void(*)(void*);
static StartWeaponFn oStartWeapon=nullptr;
extern "C" __declspec(dllexport) int __cdecl EldenNR_StarterRunV1(uintptr_t data,int proof){
    return abyss_starter_stack::RunMode(data,proof);
}
static void StartWeaponDetour(void* actor){
    namespace stack=abyss_starter_stack;
    const uintptr_t caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const uintptr_t base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    // 670070 ends in a tail jump, so this is its caller. Only a handed-out opening loadout and
    // the editable hub can create a new tag (stack::Before). A restore is never a new roll.
    uintptr_t keepData=0;
    (void)abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,keepData);
    const stack::Refresh refresh=stack::Before(keepData,caller-base,AtHub());
    oStartWeapon(actor);
    {
        uintptr_t now=0;
        if(keepData&&abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,now)&&now==keepData)stack::After(keepData,refresh);
    }
    __try{
        const uintptr_t image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        uintptr_t data=0;
        if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,reinterpret_cast<uintptr_t>(actor)+0x5a0,data)||!data)return;
        const auto local=abyss_player_level::Inspect(image);
        if(!local.valid||local.data!=data)return;
        uint8_t id=0;
        if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,data+0xc7,id)||id<1||id!=nc_tree::startHero+1)return;
        const nc_tree::GearResult gr=nc_tree::GearApply(image,data,false);
        if(stack::MayStamp(refresh) && gr.action==nc_tree::GearSet && !gr.fault && stack::Ready()) {
            int32_t chosen[128];int n=0;
            AcquireSRWLockShared(&nc_tree::startLock);
            if(id==nc_tree::startHero+1 && nc_tree::startCount>0){
                n=nc_tree::startCount;
                memcpy(chosen,nc_tree::startIds,sizeof(int32_t)*size_t(n));
            }
            ReleaseSRWLockShared(&nc_tree::startLock);
            stack::Stamp(data,gr.slots[1],chosen,n);
        }
        // one line whenever the starter's tag, or the way it got here, changes
        if(stack::Ready()){
            static int32_t lastRow=-2,lastTag=-2;static unsigned lastWay=~0u;static int tagLogs=0;
            const stack::Weapon w=stack::Slot(data,1);
            const unsigned way=unsigned(refresh.fresh)|unsigned(refresh.opening)<<1|unsigned(stack::liveRun.load())<<2|unsigned(stack::boundRun.load())<<3;
            if((w.row!=lastRow||w.tag!=lastTag||way!=lastWay)&&tagLogs<64){++tagLogs;lastRow=w.row;lastTag=w.tag;lastWay=way;
                Log("ABYSS_STARTER_TAG|weapon=%d|tag=%d|mask=%d|before=%d|caller=%llx|rebuilt=%u|opening=%u|live=%u|bound=%u|gear=%d",w.row,w.tag,
                    stack::Code(w.tag)?w.tag-stack::TagBase:-1,refresh.kept[1].tag,static_cast<unsigned long long>(caller-base),unsigned(refresh.fresh),
                    unsigned(refresh.opening),unsigned(stack::liveRun.load()),unsigned(stack::boundRun.load()),gr.action);}
        }
        static int logs=0;
        if((gr.art||gr.magic||gr.fault)&&logs<12){++logs;
            Log("ABYSS_NC_GEAR_AFTER|action=%d|art=%d:%d|magic=%d:%d|fault=%u|after_673F40",gr.action,nc_tree::startGear.art,gr.art,
                nc_tree::startGear.magic,gr.magic,unsigned(gr.fault));}
    }__except(EXCEPTION_EXECUTE_HANDLER){}
}
static bool InstallStartWeaponHook(uintptr_t image){
    static constexpr unsigned char kBytes[16]={0x48,0x89,0x5C,0x24,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57};
    unsigned char cur[16]{};
    if(!abyss_menu::ReadProcess(nullptr,image+0x673F40,cur,sizeof cur)||memcmp(cur,kBytes,sizeof kBytes)){
        Log("ABYSS_NC_GEAR_HOOK_REJECT|rva=673F40|bytes_changed");return false;}
    return Hook(reinterpret_cast<void*>(image+0x673F40),reinterpret_cast<void*>(&StartWeaponDetour),reinterpret_cast<void**>(&oStartWeapon),"673F40 start weapon (tree 战技／魔法 after the relic consumer)");
}
static DWORD WINAPI InitThread(LPVOID) {
    gDir = ModuleDir(gSelf);
    gIni = gDir + L"\\EldenNR-Abyss.ini";
    const auto processLog=gDir+L"\\EldenNR-Abyss-"+std::to_wstring(GetCurrentProcessId())+L".log";
    gLog = _wfsopen(processLog.c_str(), L"w", _SH_DENYNO); // separate host/client logs, readable live
    Log("EldenNR-Abyss native-departure-v11r10 enter-play build=%s loaded from %ls",abyss_coop::LocalBuildId,gDir.c_str());
#ifdef ABYSS_BUILD_INPUT_SHA256
    Log("build input identity: %s", ABYSS_BUILD_INPUT_SHA256);
#endif
    (void)belurat::InstallSceneHeap(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),Log);   // before the scene is built
    LoadConfig();
    Log("ABYSS_PARTY_INVITE_CONFIG|room=%u|invite=%u|key=%s|pad=L3+R3",unsigned(gPartyRoomEnabled),unsigned(gPartyInviteEnabled),gInviteKey);
    LoadRank();
    if (MH_Initialize() != MH_OK) { Log("MH_Initialize failed"); return 0; }
    LoadLibraryW(L"d3d12.dll");
    LoadLibraryW(L"dxgi.dll");
    gLoading.Init(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),Log);
    const unsigned hooks = InstallFactoryHook();
    const auto image=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const bool layout = HasGameChainLayout(image);
    Log("ABYSS_GRAPHICS_WAIT|factory_hook=%u|window_at_load=%d|fallback=%s|factory=%u|factory_hwnd=%u",
        hooks >> 1, int(GameWindowExists()), layout ? "game_list" : "factory_only", hooks & 1, hooks >> 1);
    if (HANDLE gt = CreateThread(nullptr, 0, GraphicsThread, layout ? reinterpret_cast<void*>(image) : nullptr, 0, nullptr)) CloseHandle(gt);
    InstallInputHooks();
    gMenuAbiReady=abyss_menu::GuardGame(image);gMenuAbiChecked=true;
    abyss_opening::runtime.beforeCarry=StartBeforeCarry;   // NightCurse 出击 picks (set before the hook goes live)
    (void)abyss_opening::runtime.Install(image,Log);
    (void)InstallStartWeaponHook(image);   // tree 战技／魔法 kept after 0x673F40
    (void)abyss_starter_stack::Install(image,Log);   // every carried stateInfo-2101 root on the starting weapon (tree + relics)
    abyss_opening::runtime.beforeTake=RefreshClientOpeningAuthorization;
    abyss_opening::runtime.authorizeLocalOriginal=[](std::uint32_t token,int tier){
        bool mode=false;abyss::Layers network{};std::uint32_t published=0;std::uint16_t sequence=0;
        const auto identity=gFlags.Identity();
        abyss_opening::LocalOriginalLease lease{};
        lease.hostToken=gHostSessionToken.load(std::memory_order_acquire);
        lease.remoteToken=gRemoteSessionToken.load(std::memory_order_acquire);
        lease.committedTier=abyss_curse::Tier(gCommitLayers,gCommitCurse);
        lease.sessionAllowed=gSessionAllowed.load(std::memory_order_acquire);
        lease.localHost=gFlags.LocalHost();
        lease.ownerReadable=identity.role==1&&identity.data!=0;
        lease.sessionReadable=gFlags.ReadSession(true,published,sequence);
        lease.publishedToken=published;
        lease.networkReadable=gFlags.ReadNetwork(mode,network);
        lease.networkMode=mode;
        lease.networkTier=TierOf(network);
        lease.layersMatch=network==gCommitLayers;
        lease.patchApplied=gPatcher.Applied();lease.armingAttempted=gArmingAttempted;
        lease.acceptedCurrentCommit=abyss_departure::runtime.acceptedAt.load(std::memory_order_acquire)!=0&&
            abyss_departure::runtime.startedTarget.load(std::memory_order_acquire)!=0&&
            abyss_departure::runtime.serial.load(std::memory_order_acquire)==gCommitSerial;
        lease.client=gClient;
        lease.remotePending=gCoopClientLobby||gCoopClientOwner||gCoopClientArmedToken.load(std::memory_order_acquire);
        lease.revoked=gSessionRevoked.load(std::memory_order_acquire);
        return lease.Permits(token,tier)&&NativeSessionPermission();
    };
    abyss_opening::runtime.onNativeTake=[](std::uint32_t token,std::uint64_t serial,bool firstPass){
        Log("ABYSS_NATIVE_OPENING_GRANTED|token=%u|serial=%llu|first_pass=%u|presentation_not_triggered_by_carry=1",token,static_cast<unsigned long long>(serial),unsigned(firstPass));
    };
    abyss_opening::runtime.onNativeCarry=[](std::uint32_t token,std::uint64_t serial){
        if(abyss_presentation::runtime.NativeCarry(token,serial,GetTickCount64()))
            Log("ABYSS_NATIVE_PRESENTATION_CARRY|token=%u|ticket=%llu|original_carry_complete=1|grant_independent=1",token,static_cast<unsigned long long>(serial));
    };
    abyss_coop::runtime.Start(Log);
    if(gPartyRoomEnabled)abyss_party_net::net.Start(Log);
    LanStart();
    abyss_departure::runtime.permission=NativeSessionPermission;
    abyss_departure::runtime.openingPending=NativeOpeningPending;
    abyss_departure::runtime.openingReady=NativeOpeningReady;
    abyss_departure::runtime.openingStarted=NativeOpeningStarted;
    abyss_departure::runtime.retainSession=RetainNativeSession;
    abyss_departure::runtime.trace=TraceNativeFlow;
    abyss_departure::runtime.playerBack=PlayerBackRecent;
    abyss_departure::runtime.onDispatch=CaptureNativeDispatch;
    abyss_departure::runtime.beforeNativeRoll=BeforeNativeRollFromNative;
    abyss_departure::runtime.ordinaryDeparture=RevokeSessionNative;
    abyss_departure::runtime.partyMember=PartyMemberNative;
    abyss_departure::runtime.ordinaryPartyConfirm=OrdinaryPartyConfirmNative;
    abyss_departure::runtime.memberEntry=MemberRoomEntry;
    abyss_entry::runtime.ordinaryPicked=OrdinaryRowPicked;
    // One line per press on our row: if the screen ever comes back by itself, this names what asked for it.
    abyss_entry::runtime.confirmSeen=[](std::uintptr_t dialog,bool dropped){
        void* frames[6]{};const USHORT n=RtlCaptureStackBackTrace(1,6,frames,nullptr);
        const auto image=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        char stack[128]{};int at=0;
        for(USHORT i=0;i<n&&at<100;++i)at+=sprintf_s(stack+at,sizeof stack-at,"%llX ",static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(frames[i])-image));
        const auto last=gLastBackAt.load();
        Log("ABYSS_ENTRY_CONFIRM|dialog=%p|dropped=%u|since_back_ms=%lld|stack=%s",reinterpret_cast<void*>(dialog),unsigned(dropped),last?static_cast<long long>(GetTickCount64()-last):-1ll,stack);
    };
    const bool v11NativeDeparture=abyss_departure::runtime.Install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)),Log);
    Log("ABYSS_NATIVE_DEPARTURE_INSTALL|ready=%u|confirm_entry=009EB570|accepted_observer=009EB2B0|cancel_observer=009EB530|update_owner=009E81D0|synthetic_input=0",unsigned(v11NativeDeparture));
    (void)abyss_world_generation::Install(image,PrepareWorldGeneration,Log);
    (void)abyss_lord_guard::Install(image,BeforeArenaLoad,AfterArenaLoad,Log);
    const bool nativeEntry=gNativeEntryWanted&&abyss_entry::runtime.Install(image);
    // Row 3000 carries its own native name, description, background and icon; the
    // game draws its detail like 深夜. Hiding it for the old custom panel is opt-in.
    const bool hideNativeDetail=GetPrivateProfileIntW(L"Presentation",L"hide_native_detail",0,gIni.c_str())==1;
    const bool nativeDetail=nativeEntry&&hideNativeDetail&&abyss_detail::runtime.Install(image);
    Log("native Abyss entrance: %s (row=%d)",nativeEntry?"installed":(gNativeEntryWanted?"unsupported or conflicted; native menu preserved":"disabled"),abyss_entry_contract::menuId);
    Log("native Abyss detail: %s",nativeDetail?"hidden for the custom panel":"game-drawn");
    // Rank emblem, gauge and points in the game's own Deep Night frames (ini opt-out). The row field
    // is 永夜's own frame 17 of the packaged 02_200_matching.gfx (opt-out keeps 深夜's frame 16).
    abyss_status::runtime.eternalRowFrame.store(GetPrivateProfileIntW(L"Presentation",L"eternal_row_frame",1,gIni.c_str())==1);
    abyss_status::runtime.curseRowFrame.store(GetPrivateProfileIntW(L"Presentation",L"shenyuan_row_frame",1,gIni.c_str())==1);
    const bool nativeStatus=nativeEntry&&!nativeDetail&&
        GetPrivateProfileIntW(L"Presentation",L"native_rank_status",1,gIni.c_str())==1&&abyss_status::runtime.Install(image,Log);
    Log("native Abyss status: %s",nativeStatus?"Deep Night frames with 永夜 rank values":"ordinary boss frames");
    if(GetPrivateProfileIntW(L"Sound",L"enabled",1,gIni.c_str())==1)(void)abyss_sound::runtime.Install(gIni,Log);
    wchar_t nativeGamePath[32768]{};
    GetModuleFileNameW(nullptr,nativeGamePath,32768);
    (void)abyss_native_murk::runtime.Install(image, nativeGamePath, Log);
    const bool rankAssets=GetPrivateProfileIntW(L"Presentation",L"native_rank_numerals",1,gIni.c_str())==1;
    (void)abyss_native_rank::runtime.Install(image,nativeGamePath,rankAssets,Log);
    LoadOdds();   // 出征设置: the hooks below read the published copy
    {HookInstallLock lock;(void)abyss_lord_repeat::Install(image,Log,GetPrivateProfileIntW(L"Nightlord",L"repeat_protection",1,gIni.c_str())==1);}
    {HookInstallLock lock;(void)belurat::Install(image,Log);(void)terrain_draw::Install(image,Log);}
    InstallMenuWatch();
    InstallResultWatch();
    InstallRatePageWatch();
    InstallScreenWatch(gHeroSelect);
    InstallScreenWatch(gWorldMap);
    InstallScreenWatch(gTrainSelect);
    abyss_deepnight::Start(Log);
    gLocateKick = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (HANDLE lt = CreateThread(nullptr, 0, LocateThread, nullptr, 0, nullptr)) CloseHandle(lt);
    if (HANDLE ft = CreateThread(nullptr, 0, FlagThread, nullptr, 0, nullptr)) CloseHandle(ft);
    if (HANDLE wt = CreateThread(nullptr, 0, WatchdogThread, nullptr, 0, nullptr)) CloseHandle(wt);
    gLogicInitAt.store(GetTickCount64());
    if (HANDLE ht = CreateThread(nullptr, 0, LogicFallbackThread, nullptr, 0, nullptr)) CloseHandle(ht);
    if (GetPrivateProfileIntW(L"Debug", L"probe", 0, gIni.c_str())) {
        HANDLE t = CreateThread(nullptr, 0, ProbeThread, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        gSelf = mod;
        DisableThreadLibraryCalls(mod);
        HANDLE t = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
