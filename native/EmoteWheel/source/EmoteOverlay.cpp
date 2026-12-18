#include "EmoteApi.h"
#include "EmoteFocusTrace.h"
#include "EmoteLog.h"
#include "EmoteConfig.h"
#include "EmoteGpu.h"
#include "EmoteLibrary.h"
#include "EmoteMute.h"
#include "EmotePages.h"
#include "EmotePicker.h"
#include "EmoteProjection.h"
#include "EmoteSerifFont.h"
#include "EmoteSettingsUi.h"
#include "EmoteSortie.h"
#include "EmoteSteamInput.h"
#include "EmoteTsf.h"
#include "EmoteUi.h"
#include "EmoteWheelInput.h"
#include "EmoteWords.h"
#include "InGameLobbyClient.h"
#include "InGameLobbyReader.h"
#include "input_release_guard.h"
#include "key_capture.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <Xinput.h>
#include <imm.h>
#include <shellapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <intrin.h>
#include <string>
#include <vector>
#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"
#include "MinHook.h"

namespace ew {
namespace {
constexpr UINT kMaxFrames = 8;
constexpr UINT kDescriptorCount = 256;
constexpr UINT kImGuiDescriptors = 16;   // only ImGui's font textures take these (several at once while the atlas grows)
using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(__stdcall*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ExecuteFn = void(__stdcall*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using AsyncKeyFn = SHORT(WINAPI*)(int);
using CursorFn = BOOL(WINAPI*)(int, int);
using GetCursorFn = BOOL(WINAPI*)(LPPOINT);
using ClipFn = BOOL(WINAPI*)(const RECT*);
using RawDataFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using RawBufferFn = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);
using XInputStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

struct Settings {
    int wheelKey = VK_TAB, wheelModifier = 0, prevPageKey = 'Q', nextPageKey = 'E', diagnosticsKey = VK_F11;
    int lobbyKey = VK_F3;         // 游戏内联机大厅; 0 = off
    bool diagnostics = false, diagnosticsHotkey = false;   // the key is ignored (and left to the game) unless DiagnosticsHotkey=1
    bool gamepad = true; config::PadCombo padWheel{};
    float sensitivity = 1.0f;     // virtual pointer units per raw mouse count
    float headHeight = 2.05f;     // metres above the actor origin for the bubble tail
    float maxHeadDistance = 90.0f;
    int mirror = -1;              // -1 auto (calibrated from native name tags), 0/1 forced
    std::uint32_t durationMs = 3000;
    ui::HudLayout hud{};
};
struct FrameContext {
    ID3D12Resource* target = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
};
// Command allocators and ImGui's vertex buffers cycle through their own ring,
// deeper than any swapchain frame latency. A busy GPU therefore never forces a
// frame out without the overlay. Dropping these frames makes the wheel flicker.
constexpr UINT kRing = 8;
struct RingSlot { ID3D12CommandAllocator* allocator = nullptr; UINT64 fence = 0; };

HMODULE g_module = nullptr;
std::wstring g_directory;
Settings g_settings;
SRWLOCK g_renderLock = SRWLOCK_INIT;
SRWLOCK g_queueLock = SRWLOCK_INIT;
std::atomic_bool g_capture{false};
// Stamped by every input pass on the render thread. Everything that hides input
// from the game (keys, mouse capture, pad buttons, the panel and the chat box)
// applies only while that pass keeps running, so a stalled or broken overlay
// can never leave the game without input.
std::atomic<UINT64> g_inputBeat{0};
bool InputAlive() noexcept { return config::InputFresh(g_inputBeat.load(std::memory_order_relaxed), GetTickCount64()); }
bool Capturing() noexcept { return g_capture.load(std::memory_order_acquire) && InputAlive(); }
std::atomic_bool g_inputFocusLost{false};
std::atomic_bool g_needQueue{true};
volatile LONG g_started = 0;
template<class Function> struct PresentPath {std::atomic<void*> target{nullptr};std::atomic<Function> original{nullptr};std::array<unsigned char,8> patch{},pristine{};logging::RepeatState rearmLog;};
std::atomic<void*> g_presentEntry{nullptr},g_present1Entry{nullptr};   // dxgi Present/Present1 entries; the chain is re-walked from here
std::array<PresentPath<PresentFn>,8> g_presentPaths{};
std::array<PresentPath<Present1Fn>,8> g_present1Paths{};
SRWLOCK g_presentHookLock=SRWLOCK_INIT;
ResizeFn g_resize = nullptr;
ExecuteFn g_execute = nullptr;
AsyncKeyFn g_asyncKey = nullptr;
CursorFn g_cursor = nullptr;
GetCursorFn g_getCursor = nullptr;
ClipFn g_clip = nullptr;
RawDataFn g_rawData = nullptr;
RawBufferFn g_rawBuffer = nullptr;
struct QueueCandidate { ID3D12CommandQueue* queue=nullptr; UINT64 seen=0; };
std::array<QueueCandidate, 16> g_queueCandidates{};
std::atomic<UINT64> g_executeCalls{0},g_presentCalls{0},g_present1Calls{0},g_initAttempts{0},g_inputChecks{0};
std::atomic_bool g_rendererReady{false};
std::atomic<const char*> g_initReason{"waiting_for_present"};
ID3D12CommandQueue* g_queue = nullptr;
// The probe swapchain's queue (and the private device in the fallback), held
// for the process lifetime: see WaitForGameQueue.
ID3D12CommandQueue* g_probeQueue = nullptr;
ID3D12Device* g_probeDevice = nullptr;
DWORD g_probeQueueWaitMs = 20000;
IDXGISwapChain3* g_swap = nullptr;
ID3D12Device* g_device = nullptr;
ID3D12DescriptorHeap* g_rtvHeap = nullptr;
ID3D12GraphicsCommandList* g_list = nullptr;
ID3D12Fence* g_fence = nullptr;
HANDLE g_fenceEvent = nullptr;
std::array<FrameContext, kMaxFrames> g_frames{};
std::array<RingSlot, kRing> g_ring{};
std::array<UINT64, kRing> g_drawFences{};
UINT64 g_draws = 0;
gpu::DescriptorPool g_pool;
gpu::StickerCache g_cache;
UINT g_frameCount = 0;
UINT64 g_fenceValue = 0, g_submissions = 0;
UINT64 g_skipped = 0, g_idleFrames = 0, g_fenceWaits = 0;
std::atomic<UINT64> g_nestedPresents{0};
bool g_prewarmDone = false; UINT64 g_prewarmNext = 0;
ImGuiContext* g_context = nullptr;
bool g_dx12 = false, g_win32 = false, g_ready = false, g_broken = false;
HWND g_window = nullptr;
WNDPROC g_oldWndProc = nullptr;
RECT g_oldClip{};
POINT g_oldCursor{};
bool g_hasClip = false, g_hasCursor = false;

// ---- UI state (render thread) -------------------------------------------------
ui::Renderer g_renderer;
ui::Fonts g_fonts;
input::WheelState g_wheel;
std::vector<ui::WheelPage> g_pages;
std::uint64_t g_pagesVersion = 0;
bool g_wasDiagnostics = false, g_wasLeft = false, g_wasRight = false, g_wasQ = false, g_wasE = false, g_offlineNoticeShown = false;
UINT64 g_cooldownUntil = 0;
struct LivePopup { ui::Popup popup; Member member{}; std::uint32_t durationMs = 3000; bool readySeen = false; };
std::vector<LivePopup> g_live;
std::vector<LivePopup> g_offline; // local-only popups while no party roster exists
int g_mirror = -1; int g_mirrorVotes[2]{};
bool g_externalInput = false; // offline fixture drives g_wheel itself

// ---- Mouse capture (input hooks run on the game's threads) ----------------------
SRWLOCK g_inputLock = SRWLOCK_INIT;
struct MouseAccumulator { float dx = 0, dy = 0; int rawWheel = 0, messageWheel = 0; bool rawSeen = false; } g_mouse;

template<class T> void Release(T*& object) noexcept {
    if (object != nullptr) object->Release();
    object = nullptr;
}
bool KeyDown(int key) noexcept {
    return ((g_asyncKey != nullptr ? g_asyncKey(key) : GetAsyncKeyState(key)) & 0x8000) != 0;
}
BOOL MoveCursor(int x, int y) noexcept { return g_cursor != nullptr ? g_cursor(x, y) : SetCursorPos(x, y); }
BOOL ConfineCursor(const RECT* rect) noexcept { return g_clip != nullptr ? g_clip(rect) : ClipCursor(rect); }
UINT RawData(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header) noexcept {
    return g_rawData != nullptr ? g_rawData(input, command, data, size, header) : GetRawInputData(input, command, data, size, header);
}
bool ClientCenter(POINT& center) noexcept {
    RECT rect{};
    if (g_window == nullptr || !GetClientRect(g_window, &rect)) return false;
    center = {(rect.right - rect.left) / 2, (rect.bottom - rect.top) / 2};
    return ClientToScreen(g_window, &center) != FALSE;
}
// Where the game's own GetCursorPos calls see the pointer while our page owns the input (WheelGetCursor).
std::atomic<LONG> g_frozenX{0}, g_frozenY{0};
bool g_captureCentred = false;
// centre: the wheel and the settings panel take the pointer to the middle and give it back on close; the lobby (a page
// used with the pointer, often opened by clicking the 出击 slot) leaves it where it is.
void SetCaptureMode(bool active, bool focused = true, bool centre = true) noexcept {
    if (active == g_capture.load(std::memory_order_acquire)) return;
    if (active) {
        g_hasClip = GetClipCursor(&g_oldClip) != FALSE;
        g_hasCursor = GetCursorPos(&g_oldCursor) != FALSE;
        if (g_hasCursor) { g_frozenX.store(g_oldCursor.x, std::memory_order_relaxed); g_frozenY.store(g_oldCursor.y, std::memory_order_relaxed); }
        (void)ConfineCursor(nullptr);
        g_captureCentred = centre;
        POINT center{}; if (centre && ClientCenter(center)) (void)MoveCursor(center.x, center.y);
        AcquireSRWLockExclusive(&g_inputLock); g_mouse = {}; ReleaseSRWLockExclusive(&g_inputLock);
    } else {
        // Restore the game's cursor state only while the game still owns focus.
        // Restoring its old clip after Alt+Tab would trap the desktop cursor.
        if (focused && g_hasCursor && g_captureCentred) (void)MoveCursor(g_oldCursor.x, g_oldCursor.y);
        (void)ConfineCursor(focused && g_hasClip ? &g_oldClip : nullptr);
        g_hasCursor = false;
        g_hasClip = false;
    }
    g_capture.store(active, std::memory_order_release);
    Trace("OVERLAY_INPUT", "capture=%u|focused=%u", active ? 1U : 0U, focused ? 1U : 0U);
}
// Keeps the pointer inside the game window while a page of ours uses it (settings panel, chat box).
void ConfineToWindow() noexcept {
    RECT client{}; POINT a{}, b{};
    if (g_window && GetClientRect(g_window, &client)) {
        a = {client.left, client.top}; b = {client.right, client.bottom};
        if (ClientToScreen(g_window, &a) && ClientToScreen(g_window, &b)) { const RECT area{a.x, a.y, b.x, b.y}; (void)ConfineCursor(&area); }
    }
}
// Keys the game must not see: the wheel key always (foreground; a modifier of a
// combo still reaches the game), and while the wheel is open Esc (cancel) plus
// the page keys. Movement keys pass. Read on the game's input threads.
std::atomic<UINT> g_ownWheelKey{VK_TAB}, g_ownDiagnosticsKey{VK_F11}, g_ownPrevKey{'Q'}, g_ownNextKey{'E'}, g_ownLobbyKey{VK_F3};
// The settings panel owns the whole keyboard and pad while open. Esc and the pad
// buttons used to close it stay hidden from the game until they are released.
std::atomic_bool g_panelOpen{false}, g_escUntilUp{false};
// 游戏内联机大厅 (launcher's lobby page drawn in the game) owns keyboard, mouse and pads the same way.
std::atomic_bool g_lobbyOpen{false};
// The pointer is on the 出击 screen's 联机大厅 entry (render thread -> window thread): its left click is ours.
std::atomic_bool g_sortieHot{false};
bool g_sortieDownTaken = false;   // window thread: the press went to the entry, so its release does too
bool OwnsEverything() noexcept { return g_panelOpen.load(std::memory_order_relaxed) || g_lobbyOpen.load(std::memory_order_relaxed); }
// F1 / F2 (the native tab bar's LeftArrow / RightArrow) with the 联机大厅 slot as a third tab:
// 目标 ⇄ 匹配设定 ⇄ 联机大厅, wrapping like the native pair. The render thread publishes:
//   g_sortieArmKey  - on the bar: F2 on 匹配设定 / F1 on 目标 opens the lobby; the game never sees that key there;
//   g_sortiePassKey - in the lobby opened from the bar: the one key whose native step lands on the neighbour tab
//                     (F2 when the bar is on 匹配设定 -> 目标, F1 when on 目标 -> 匹配设定) reaches the game and closes
//                     the lobby; the other one just closes it;
//   g_fKeysUntilUp  - bit 1 F1, 2 F2: the key that opened or closed the lobby stays hidden until released (no repeats).
std::atomic<UINT> g_sortieArmKey{0}, g_sortiePassKey{0}, g_fKeysUntilUp{0};
UINT FKeyBit(UINT key) noexcept { return key == VK_F1 ? 1U : key == VK_F2 ? 2U : 0U; }
// The chat typing box (Enter) also owns the keyboard; the Enter that sent the
// line stays hidden from the game until released.
std::atomic_bool g_chatOpen{false}, g_enterUntilUp{false};
// Enter alone opens that box only while the game's camera has the mouse. The game
// pulls the mouse back to the window centre every 0.5 s then (0xF675CC), never while
// a menu wants the pointer (title screen included), so menus keep their Enter.
constexpr UINT64 kCameraMouseMs = 800;
std::atomic<UINT64> g_cameraMouseAt{0};
std::atomic_bool g_enterPressed{false}; // a fresh Enter reached the window with no text surface open
// : the chat box or the settings panel (page names, key recording) take keys: the other MODs' hotkeys stand still
// (key_capture.h). Another MOD's page taking keys (F7「按键」waiting for one, 遗物→设置) stops the lobby key, the wheel
// key and Enter-to-chat here the same way.
key_capture::Holder g_keyHold;
// IME while typing (window thread). The game calls ImmDisableIME(0) on its
// window thread at startup. That kills every IME there (Microsoft Pinyin, Rime):
// an IMM context handle survives but nothing is behind it, and TSF gets no keys.
// ME3 loads this DLL after Arxan, before the game's own startup code, so DllMain
// turns that call into a no-op (HoldImeOpen). Instead the game window has no
// input context while playing, and the default one, switched on, while a text
// box is open. If the hook came too late the box writes through its own TSF
// document and passes it the keys (EmoteTsf.h).
constexpr UINT kChatImeMessage = WM_APP + 0x3E7; // w: 0 close, 1 open, 2 TSF changed, 3 window found, 4 place the candidate list again
std::atomic<LONG> g_imeX{0}, g_imeY{0};
std::atomic<LONG> g_imeDisableCalls{0};
std::atomic<DWORD> g_imeDisableThread{0};
const char* g_imeHold = "not_run";        // how ImmDisableIME was neutralized (DllMain)
bool g_imeAlive = false, g_imeGameOff = false, g_imeRestoreNull = false; // window thread
unsigned g_imeCompositions = 0;           // window thread; for the CHAT_IME log
std::atomic_bool g_imeActive{false};      // a text box owns IME messages (window thread writes)
focus_trace::Recorder g_focusTrace;
bool g_imeWanted = false;                 // render thread: last open/close asked for
std::string g_composition; // UTF-8, guarded by g_textLock
// UI-less IME (tsf::WatchUi): while the game fills its monitor (fullscreen drops to the desktop when the IME's
// candidate window shows), the IME keeps its windows to itself and the overlay draws the candidate page.
std::atomic_bool g_imeFullscreen{false};   // render thread, refreshed every 500 ms
std::vector<std::string> g_candidates;     // UTF-8, guarded by g_textLock; empty = no list
int g_candidateSelected = -1;              // guarded by g_textLock
std::atomic<std::uint32_t> g_padUntilUp{0};
SRWLOCK g_textLock = SRWLOCK_INIT;
std::vector<wchar_t> g_textChars; std::vector<std::pair<int, bool>> g_textKeys;
bool SwallowKey(UINT key, bool capture) noexcept {
    if (key == 0 || !InputAlive()) return false;
    if (const UINT bit = FKeyBit(key)) {
        if (g_fKeysUntilUp.load(std::memory_order_relaxed) & bit) return true;
        if (key == g_sortiePassKey.load(std::memory_order_relaxed)) return false;
        if (key == g_sortieArmKey.load(std::memory_order_relaxed)) return true;
    }
    if (OwnsEverything() || g_chatOpen.load(std::memory_order_relaxed)) return true;
    if (key == VK_ESCAPE && g_escUntilUp.load(std::memory_order_relaxed)) return true;
    if (key == VK_RETURN && g_enterUntilUp.load(std::memory_order_relaxed)) return true;
    if (key == g_ownWheelKey.load(std::memory_order_relaxed) || key == g_ownDiagnosticsKey.load(std::memory_order_relaxed) ||
        key == g_ownLobbyKey.load(std::memory_order_relaxed)) return true;
    return capture && (key == VK_ESCAPE || key == VK_RETURN || key == g_ownPrevKey.load(std::memory_order_relaxed) || key == g_ownNextKey.load(std::memory_order_relaxed));
}
// A key whose press reached the game always gets its release there too, or the game keeps it held (F1 passed on
// 匹配设定, the bar settled on 目标 while it was still down, F1 became the arm key and its release was eaten; from then on
// F1/F2 no longer switched tabs). Set on a passed press, cleared by UpdateInput once the key has been up a while.
std::atomic<std::uint64_t> g_gameDown[4]{};
bool GameDown(UINT key) noexcept { return key < 256 && ((g_gameDown[key >> 6].load(std::memory_order_relaxed) >> (key & 63)) & 1) != 0; }
bool SwallowKeyEvent(UINT key, bool down, bool capture) noexcept {
    if (!down && GameDown(key)) return false;
    const bool swallow = SwallowKey(key, capture);
    if (down && !swallow && key != 0 && key < 256) g_gameDown[key >> 6].fetch_or(1ULL << (key & 63), std::memory_order_relaxed);
    return swallow;
}
void PublishKeys() noexcept {
    g_ownWheelKey.store(static_cast<UINT>(g_settings.wheelKey)); g_ownDiagnosticsKey.store(g_settings.diagnosticsHotkey ? static_cast<UINT>(g_settings.diagnosticsKey) : 0U);
    g_ownPrevKey.store(static_cast<UINT>(g_settings.prevPageKey)); g_ownNextKey.store(static_cast<UINT>(g_settings.nextPageKey));
    g_ownLobbyKey.store(static_cast<UINT>(g_settings.lobbyKey));
}
void AccumulateMouse(const RAWMOUSE& mouse) noexcept {
    AcquireSRWLockExclusive(&g_inputLock);
    g_mouse.rawSeen = true;
    if (!(mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) { g_mouse.dx += static_cast<float>(mouse.lLastX); g_mouse.dy += static_cast<float>(mouse.lLastY); }
    if (mouse.usButtonFlags & RI_MOUSE_WHEEL) g_mouse.rawWheel += static_cast<SHORT>(mouse.usButtonData) < 0 ? 1 : -1;
    ReleaseSRWLockExclusive(&g_inputLock);
}
void NeutralizeMouse(RAWMOUSE& mouse) noexcept {
    mouse.lLastX = 0; mouse.lLastY = 0; mouse.ulButtons = 0; mouse.ulRawButtons = 0;
}
void NeutralizeKey(RAWKEYBOARD& key) noexcept { key.VKey = 0xFF; key.MakeCode = 0; }

bool IsMouseMessage(UINT message) noexcept {
    return (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_SETCURSOR;
}
bool IsImeMessage(UINT message) noexcept {
    return (message >= WM_IME_STARTCOMPOSITION && message <= WM_IME_COMPOSITION) || (message >= WM_IME_SETCONTEXT && message <= WM_IME_KEYUP);
}
void PlaceIme(HIMC himc) noexcept {
    COMPOSITIONFORM composition{}; composition.dwStyle = CFS_FORCE_POSITION;
    composition.ptCurrentPos = {g_imeX.load(std::memory_order_relaxed), g_imeY.load(std::memory_order_relaxed)};
    (void)ImmSetCompositionWindow(himc, &composition);
    CANDIDATEFORM candidate{}; candidate.dwStyle = CFS_CANDIDATEPOS; candidate.ptCurrentPos = composition.ptCurrentPos;
    (void)ImmSetCandidateWindow(himc, &candidate);
}
void SetComposition(std::string text) {
    AcquireSRWLockExclusive(&g_textLock); g_composition.swap(text); ReleaseSRWLockExclusive(&g_textLock);
}
// ImmDisableIME → TRUE without disabling anything.
BOOL WINAPI KeepImeEnabled(DWORD thread) noexcept {
    g_imeDisableCalls.fetch_add(1, std::memory_order_relaxed);
    g_imeDisableThread.store(thread == 0 ? GetCurrentThreadId() : thread, std::memory_order_relaxed);
    return TRUE;
}
bool HideImeUi() noexcept { return g_imeActive.load(std::memory_order_relaxed) && g_imeFullscreen.load(std::memory_order_relaxed); }
void PublishCandidates(const std::vector<std::wstring>& items, int selected) {
    std::vector<std::string> utf8;
    utf8.reserve(items.size());
    for (const auto& item : items) utf8.push_back(ui::Narrow(item));
    AcquireSRWLockExclusive(&g_textLock); g_candidates.swap(utf8); g_candidateSelected = selected; ReleaseSRWLockExclusive(&g_textLock);
}
void ClearCandidates() noexcept {
    AcquireSRWLockExclusive(&g_textLock); g_candidates.clear(); g_candidateSelected = -1; ReleaseSRWLockExclusive(&g_textLock);
}
// The window thread's own IME state, once the window is known. Runs on the window's thread.
void ImeWindowFound(HWND window) noexcept {
    const char* stage = nullptr;
    const HRESULT ui = tsf::WatchUi(HideImeUi, PublishCandidates, stage);
    Trace("IME_UILESS", "hr=%08lx|stage=%s", static_cast<unsigned long>(ui), stage != nullptr ? stage : "-");
    g_imeAlive = ImmGetDefaultIMEWnd(window) != nullptr;
    g_imeGameOff = g_imeDisableCalls.load(std::memory_order_relaxed) > 0;
    // The game wanted no IME while playing: WASD must not start compositions.
    if (g_imeAlive && g_imeGameOff && !g_imeActive.load(std::memory_order_relaxed)) (void)ImmAssociateContext(window, nullptr);
    Trace("IME_STATE", "hold=%s|disable_calls=%ld|caller_is_window_thread=%u|alive=%u|game_off=%u", g_imeHold,
        g_imeDisableCalls.load(std::memory_order_relaxed), g_imeDisableThread.load(std::memory_order_relaxed) == GetCurrentThreadId() ? 1U : 0U,
        g_imeAlive ? 1U : 0U, g_imeGameOff ? 1U : 0U);
}
void PushText(const std::wstring& text) {
    AcquireSRWLockExclusive(&g_textLock);
    for (wchar_t ch : text) if (g_textChars.size() < 256) g_textChars.push_back(ch);
    ReleaseSRWLockExclusive(&g_textLock);
}
void TsfChanged() noexcept { if (g_window != nullptr) (void)PostMessageW(g_window, kChatImeMessage, 2, 0); }
RECT TsfCaret() noexcept {
    const LONG x = g_imeX.load(std::memory_order_relaxed), y = g_imeY.load(std::memory_order_relaxed);
    return RECT{x, y - 26, x + 1, y};
}
void TakeTsfText() {
    std::wstring committed, composition;
    tsf::Take(committed, composition);
    if (!committed.empty()) PushText(committed);
    SetComposition(ui::Narrow(composition));
}
unsigned long long ImeLayout() noexcept { return static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(GetKeyboardLayout(0))); }
// A fresh context starts closed, and closed Microsoft Pinyin types Latin only.
void TurnImeOn(HWND window, const char* when) noexcept {
    BOOL before = FALSE, after = FALSE;
    if (HIMC himc = ImmGetContext(window)) {
        PlaceIme(himc);
        before = ImmGetOpenStatus(himc);
        if (!before) (void)ImmSetOpenStatus(himc, TRUE);
        after = ImmGetOpenStatus(himc);
        (void)ImmReleaseContext(window, himc);
    }
    Trace("CHAT_IME", "open=1|path=imm|when=%s|open_before=%u|open_after=%u|hkl=%08llx", when, before ? 1U : 0U, after ? 1U : 0U, ImeLayout());
}
// Runs on the window's thread (IMM and TSF calls are bound to it).
void ChatIme(HWND window, bool open) noexcept {
    if (open) {
        if (g_imeActive.exchange(true, std::memory_order_relaxed)) return;
        focus_trace::timing = {};
        g_imeCompositions = 0;
        (void)tsf::TakeUiStats();
        ClearCandidates();
        if (g_imeAlive) {
            HIMC himc = ImmGetContext(window);
            g_imeRestoreNull = g_imeGameOff || himc == nullptr;
            if (himc != nullptr) (void)ImmReleaseContext(window, himc);
            if (g_imeRestoreNull) (void)ImmAssociateContextEx(window, nullptr, IACE_DEFAULT);
            TurnImeOn(window, "box");
            return;
        }
        const char* stage = nullptr;
        const HRESULT hr = tsf::Open(window, TsfChanged, TsfCaret, true, stage);
        Trace("CHAT_IME", "open=1|path=tsf|hr=%08lx|stage=%s|hkl=%08llx", static_cast<unsigned long>(hr), stage != nullptr ? stage : "-", ImeLayout());
    } else {
        if (!g_imeActive.exchange(false, std::memory_order_relaxed)) return;
        focus_trace::timing = {};
        if (tsf::IsOpen()) tsf::Close();
        if (HIMC himc = ImmGetContext(window)) { (void)ImmNotifyIME(himc, NI_COMPOSITIONSTR, CPS_CANCEL, 0); (void)ImmReleaseContext(window, himc); }
        if (g_imeRestoreNull) { (void)ImmAssociateContext(window, nullptr); g_imeRestoreNull = false; }
        try { SetComposition({}); } catch (...) {}
        ClearCandidates();
        const tsf::UiStats ui = tsf::TakeUiStats();
        Trace("CHAT_IME", "open=0|compositions=%u|hkl=%08llx|fullscreen=%u|ui_begun=%u|ui_hidden=%u|lists=%u|list_updates=%u", g_imeCompositions, ImeLayout(),
            g_imeFullscreen.load(std::memory_order_relaxed) ? 1U : 0U, ui.begun, ui.hidden, ui.lists, ui.updates);
    }
}
// IME messages while a text box is open go to the default handling (the game
// would swallow them); the text being composed is copied for the box, which
// draws it itself (the IME keeps only its candidate list).
LRESULT ChatImeMessage(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
    if (message == WM_IME_SETCONTEXT && w) l &= ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW);
    if (message == WM_IME_STARTCOMPOSITION) {
        ++g_imeCompositions;
        if (HIMC himc = ImmGetContext(window)) { PlaceIme(himc); (void)ImmReleaseContext(window, himc); }
    }
    if (message == WM_IME_COMPOSITION && (l & GCS_COMPSTR)) {
        if (HIMC himc = ImmGetContext(window)) {
            wchar_t text[128]{};
            const LONG bytes = ImmGetCompositionStringW(himc, GCS_COMPSTR, text, sizeof(text) - sizeof(wchar_t));
            (void)ImmReleaseContext(window, himc);
            try { SetComposition(bytes > 0 ? ui::Narrow(std::wstring(text, static_cast<std::size_t>(bytes) / sizeof(wchar_t))) : std::string()); } catch (...) {}
        }
    }
    if (message == WM_IME_ENDCOMPOSITION) { try { SetComposition({}); } catch (...) {} }
    return DefWindowProcW(window, message, w, l);
}
// ---- 游戏内联机大厅 -------------------------
// The launcher renders its own 联机 page offscreen (same React code, same state: nothing to keep in sync) and hands
// each frame over as shared textures (InGameLobbyReader.h); mouse, keys and IME text go back through a pipe
// (InGameLobbyClient.h, launcher side InGameLobbyHost.cs). While open it owns the keyboard, mouse and pads like the
// settings panel. The client is never destroyed: its pipe thread must not be joined while the process exits.
igl::Client& LobbyClient() { static igl::Client* client = new igl::Client(); return *client; }
std::atomic_bool g_lobbyHasFrame{false};   // the page is on screen (until then Esc closes here)
std::atomic_bool g_lobbyEscape{false};     // window thread -> render thread: close
std::wstring g_lobbyTsfComposition;        // window thread
wchar_t g_lobbyHighSurrogate = 0;          // window thread
int LobbyMods() noexcept {   // DevTools protocol bits: 1 alt, 2 ctrl, 8 shift
    return ((GetKeyState(VK_MENU) & 0x8000) ? 1 : 0) | ((GetKeyState(VK_CONTROL) & 0x8000) ? 2 : 0) | ((GetKeyState(VK_SHIFT) & 0x8000) ? 8 : 0);
}
std::wstring ImeString(HIMC himc, DWORD kind) {
    const LONG bytes = ImmGetCompositionStringW(himc, kind, nullptr, 0);
    if (bytes <= 0) return {};
    std::wstring text(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
    (void)ImmGetCompositionStringW(himc, kind, text.data(), bytes);
    return text;
}
// TSF fallback (no IMM behind the window): committed and unfinished text go to the page.
void LobbyTsfText() {
    std::wstring committed, composition;
    tsf::Take(committed, composition);
    if (!committed.empty()) LobbyClient().Text(committed);
    if (composition != g_lobbyTsfComposition) { g_lobbyTsfComposition = composition; LobbyClient().Ime(composition, static_cast<int>(composition.size())); }
}
// Window thread. True: the lobby took the message (mouse is polled on the render thread, like the panel).
bool LobbyMessage(HWND window, UINT message, WPARAM w, LPARAM l, LRESULT& result) {
    result = 0;
    switch (message) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        if (w == VK_PROCESSKEY) return true;                          // the input method has it
        if (message == WM_SYSKEYDOWN && w == VK_F4) return false;      // Alt+F4 stays the game's
        const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
        if (static_cast<UINT>(w) == g_ownLobbyKey.load(std::memory_order_relaxed)) return true;   // the render thread closes on it
        if (FKeyBit(static_cast<UINT>(w)) != 0 && g_sortiePassKey.load(std::memory_order_relaxed) != 0)
            return static_cast<UINT>(w) != g_sortiePassKey.load(std::memory_order_relaxed);   // the bar's keys (UpdateSortie)
        if (w == VK_ESCAPE && !g_lobbyHasFrame.load(std::memory_order_acquire)) { if (down) g_lobbyEscape.store(true, std::memory_order_release); return true; }
        LobbyClient().Key(down, static_cast<int>(w), static_cast<int>((l >> 16) & 0xFF), ((l >> 24) & 1) != 0, LobbyMods(), down && ((l >> 30) & 1) != 0);
        return true;
    }
    case WM_CHAR: case WM_SYSCHAR: {
        const wchar_t ch = static_cast<wchar_t>(w);
        if (IS_HIGH_SURROGATE(ch)) { g_lobbyHighSurrogate = ch; return true; }
        std::wstring text;
        if (IS_LOW_SURROGATE(ch)) { if (g_lobbyHighSurrogate != 0) text = {g_lobbyHighSurrogate, ch}; }
        else if (ch >= 32 || ch == L'\r') text.assign(1, ch);
        g_lobbyHighSurrogate = 0;
        if (!text.empty() && message == WM_CHAR) LobbyClient().Char(text, LobbyMods());
        return true;
    }
    case WM_DEADCHAR: case WM_SYSDEADCHAR: case WM_IME_CHAR: return true;   // IME results go as text
    case WM_IME_SETCONTEXT:
        // The page shows the unfinished text itself; the IME keeps only its candidate list.
        result = DefWindowProcW(window, message, w, w ? l & ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW) : l);
        return true;
    case WM_IME_STARTCOMPOSITION:
        if (HIMC himc = ImmGetContext(window)) { PlaceIme(himc); (void)ImmReleaseContext(window, himc); }
        return true;
    case WM_IME_COMPOSITION:
        if (HIMC himc = ImmGetContext(window)) {
            if (l & GCS_RESULTSTR) { const std::wstring text = ImeString(himc, GCS_RESULTSTR); if (!text.empty()) LobbyClient().Text(text); }
            if (l & GCS_COMPSTR) {
                const std::wstring text = ImeString(himc, GCS_COMPSTR);
                const LONG caret = (l & GCS_CURSORPOS) ? ImmGetCompositionStringW(himc, GCS_CURSORPOS, nullptr, 0) : static_cast<LONG>(text.size());
                LobbyClient().Ime(text, static_cast<int>(std::clamp<LONG>(caret, 0, static_cast<LONG>(text.size()))));
            }
            (void)ImmReleaseContext(window, himc);
        }
        return true;
    case WM_IME_ENDCOMPOSITION:
        LobbyClient().Ime(L"", 0);
        return true;
    }
    return false;
}
// Every message the game's window procedure gets goes through here, so input_release_guard.h knows which keys
// and mouse buttons the game holds.
LRESULT GameWndProc(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
    release_guard::Delivered(message, w);
    return g_oldWndProc != nullptr ? CallWindowProcW(g_oldWndProc, window, message, w, l) : DefWindowProcW(window, message, w, l);
}
LRESULT CALLBACK WheelWndProc(HWND window, UINT message, WPARAM w, LPARAM l) noexcept {
    // Snapshot before releases, cancellation or calls back into the game. Never consume a message here.
    if (focus_trace::IsLoss(message, w)) {
        g_focusTrace.Capture(window, message, w, l, g_chatOpen.load(std::memory_order_relaxed), g_imeActive.load(std::memory_order_relaxed));
    } else if (IsImeMessage(message) && g_imeActive.load(std::memory_order_relaxed)) {
        focus_trace::timing.ObserveImm(message, w);
    }
    // 接管开关变了、失焦、重新拿到焦点：游戏的鼠标键按住位和线程键状态跟实际对齐（input_release_guard.h SyncMouse，）
    release_guard::BeforeMessage(window, message, w,
        Capturing() || OwnsEverything() || g_chatOpen.load(std::memory_order_relaxed) || g_imeActive.load(std::memory_order_relaxed),
        release_guard::WinSys{g_asyncKey, nullptr}, [&](UINT m, WPARAM mw, LPARAM ml) { (void)GameWndProc(window, m, mw, ml); });
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && w == FALSE)) {
        g_inputFocusLost.store(true,std::memory_order_release);
        SetCaptureMode(false, false);
    }
    const bool capture = Capturing();
    // A key or mouse button whose press reached the game gets its release there too, whatever owns the input now
    // (input_release_guard.h, as in 永夜, 衣柜 and 伤害统计). The chat box, the settings panel, the lobby and the
    // wheel's mouse capture took it, and after they closed the game kept walking or holding R1.
    const bool keysTaken = OwnsEverything() || g_chatOpen.load(std::memory_order_relaxed) || g_imeActive.load(std::memory_order_relaxed);
    if ((keysTaken || (capture && IsMouseMessage(message))) && release_guard::PassWhileBlocked(message, w))
        return GameWndProc(window, message, w, l);
    if (message == WM_INPUT) {
        RAWINPUT raw{}; UINT size = sizeof(raw);
        const UINT got = RawData(reinterpret_cast<HRAWINPUT>(l), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER));
        if (got != UINT(-1) && got >= sizeof(RAWINPUTHEADER)) {
            // Mouse motion drives the wheel pointer and never reaches the camera.
            if (capture && raw.header.dwType == RIM_TYPEMOUSE) { AccumulateMouse(raw.data.mouse); return DefWindowProcW(window, message, w, l); }
            if (raw.header.dwType == RIM_TYPEKEYBOARD && SwallowKeyEvent(raw.data.keyboard.VKey, !(raw.data.keyboard.Flags & RI_KEY_BREAK), capture))
                return DefWindowProcW(window, message, w, l);
        }
    }
    if (capture) {
        if (message == WM_MOUSEWHEEL) {
            AcquireSRWLockExclusive(&g_inputLock); g_mouse.messageWheel += GET_WHEEL_DELTA_WPARAM(w) < 0 ? 1 : -1; ReleaseSRWLockExclusive(&g_inputLock);
            return 0;
        }
        if (IsMouseMessage(message)) return message == WM_SETCURSOR ? TRUE : 0;
    }
    if (message == kChatImeMessage) {
        if (w == 2) { try { if (g_lobbyOpen.load(std::memory_order_relaxed)) LobbyTsfText(); else TakeTsfText(); } catch (...) {} }
        else if (w == 3) ImeWindowFound(window);
        else if (w == 4) { if (g_imeActive.load(std::memory_order_relaxed) && g_imeAlive) if (HIMC himc = ImmGetContext(window)) { PlaceIme(himc); (void)ImmReleaseContext(window, himc); } }
        else ChatIme(window, w != 0);
        return 0;
    }
    if (g_lobbyOpen.load(std::memory_order_relaxed) && InputAlive()) {
        try {
            if ((message == WM_KEYDOWN || message == WM_KEYUP) && g_imeActive.load(std::memory_order_relaxed) && tsf::IsOpen() && tsf::Key(message, w, l)) {
                MSG made{};   // the IME took the key; the WM_CHAR TranslateMessage queued for it goes too
                if (message == WM_KEYDOWN) (void)PeekMessageW(&made, window, WM_CHAR, WM_DEADCHAR, PM_REMOVE | PM_NOYIELD);
                return 0;
            }
            LRESULT result = 0;
            if (LobbyMessage(window, message, w, l, result)) return result;
        } catch (...) { return 0; }
    }
    // A click on the 出击 screen's 联机大厅 entry (UpdateInput opens the lobby); the native bar has nothing there.
    if (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) { g_sortieDownTaken = g_sortieHot.load(std::memory_order_relaxed); if (g_sortieDownTaken) return 0; }
    else if (message == WM_LBUTTONUP && g_sortieDownTaken) { g_sortieDownTaken = false; return 0; }
    const bool chatOpen = g_chatOpen.load(std::memory_order_relaxed) && InputAlive();
    if (g_imeActive.load(std::memory_order_relaxed)) {
        if (IsImeMessage(message)) return ChatImeMessage(window, message, w, l);
        // Win+Space or Ctrl+Shift while typing: the switch happens in the default
        // handling, and the input method switched to must be on as well.
        if (message == WM_INPUTLANGCHANGEREQUEST) return DefWindowProcW(window, message, w, l);
        if (message == WM_INPUTLANGCHANGE && g_imeAlive) TurnImeOn(window, "language");
        if ((message == WM_KEYDOWN || message == WM_KEYUP) && tsf::IsOpen() && tsf::Key(message, w, l)) {
            // The IME took the key; the WM_CHAR TranslateMessage already queued for it goes too.
            MSG made{};
            if (message == WM_KEYDOWN) (void)PeekMessageW(&made, window, WM_CHAR, WM_DEADCHAR, PM_REMOVE | PM_NOYIELD);
            return 0;
        }
    }
    if (((g_panelOpen.load(std::memory_order_relaxed) && InputAlive()) || chatOpen) && (message == WM_CHAR || message == WM_KEYDOWN || message == WM_KEYUP)) {
        // Text editing in the panel (page names) or the chat box; ImGui runs on the render thread.
        AcquireSRWLockExclusive(&g_textLock);
        if (message == WM_CHAR && g_textChars.size() < 64) g_textChars.push_back(static_cast<wchar_t>(w));
        else if (message != WM_CHAR && g_textKeys.size() < 64) g_textKeys.push_back({static_cast<int>(w), message == WM_KEYDOWN});
        ReleaseSRWLockExclusive(&g_textLock);
        return 0;
    }
    if (message == WM_KEYDOWN && w == VK_RETURN && (l & 0x40000000) == 0) g_enterPressed.store(true, std::memory_order_relaxed);
    if ((message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) &&
        SwallowKeyEvent(static_cast<UINT>(w), message == WM_KEYDOWN || message == WM_SYSKEYDOWN, capture)) return 0;
    return GameWndProc(window, message, w, l);
}
SHORT WINAPI WheelAsyncKey(int key) noexcept {
    // Games poll many keys per frame: only our own keys pay for the window check.
    const bool capture = Capturing();
    if (!GameDown(static_cast<UINT>(key)) && SwallowKey(static_cast<UINT>(key), capture) && g_window != nullptr && GetForegroundWindow() == g_window) return 0;
    if (capture && (key == VK_LBUTTON || key == VK_RBUTTON || key == VK_MBUTTON || key == VK_XBUTTON1 || key == VK_XBUTTON2)) return 0;
    return g_asyncKey != nullptr ? g_asyncKey(key) : 0;
}
// The game polls the pointer for its menus (hover highlight and sound): while our lobby or settings page owns the input,
// calls from the game's own code see it where it was when the page opened.
// Every other caller (this DLL with ImGui, other mods) sees the real pointer.
std::uintptr_t g_exeLo = 0, g_exeHi = 0;
BOOL WINAPI WheelGetCursor(LPPOINT point) noexcept {
    const BOOL ok = g_getCursor != nullptr ? g_getCursor(point) : FALSE;
    // The chat box's pointer too: the camera must not follow it.
    if (ok && point != nullptr && (OwnsEverything() || g_chatOpen.load(std::memory_order_relaxed)) && Capturing()) {
        const auto from = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
        if (from >= g_exeLo && from < g_exeHi) { point->x = g_frozenX.load(std::memory_order_relaxed); point->y = g_frozenY.load(std::memory_order_relaxed); }
    }
    return ok;
}
BOOL WINAPI WheelSetCursor(int x, int y) noexcept {
    if (Capturing()) { g_cameraMouseAt.store(GetTickCount64(), std::memory_order_relaxed); return TRUE; }
    const BOOL moved = g_cursor != nullptr ? g_cursor(x, y) : FALSE;
    // Another mod's open panel may refuse this further down the hook chain: the mouse stays put.
    POINT at{};
    if (moved && (!GetCursorPos(&at) || (std::abs(at.x - x) <= 64 && std::abs(at.y - y) <= 64))) g_cameraMouseAt.store(GetTickCount64(), std::memory_order_relaxed);
    return moved;
}
BOOL WINAPI WheelClip(const RECT* rect) noexcept {
    if (Capturing()) return TRUE;
    return g_clip != nullptr ? g_clip(rect) : FALSE;
}
UINT WINAPI WheelRawData(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header) noexcept {
    const UINT result = g_rawData != nullptr ? g_rawData(input, command, data, size, header) : UINT(-1);
    if (command == RID_INPUT && data != nullptr && result != UINT(-1) && result >= sizeof(RAWINPUTHEADER)) {
        auto* raw = static_cast<RAWINPUT*>(data);
        const bool capture = Capturing();
        if (capture && raw->header.dwType == RIM_TYPEMOUSE && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE)) {
            AccumulateMouse(raw->data.mouse); NeutralizeMouse(raw->data.mouse);
        } else if (raw->header.dwType == RIM_TYPEKEYBOARD && result >= sizeof(RAWINPUTHEADER) + sizeof(RAWKEYBOARD) &&
                   SwallowKeyEvent(raw->data.keyboard.VKey, !(raw->data.keyboard.Flags & RI_KEY_BREAK), capture) && g_window != nullptr &&
                   GetForegroundWindow() == g_window) {
            NeutralizeKey(raw->data.keyboard);
        }
    }
    return result;
}
UINT WINAPI WheelRawBuffer(PRAWINPUT data, PUINT size, UINT header) noexcept {
    const UINT count = g_rawBuffer != nullptr ? g_rawBuffer(data, size, header) : UINT(-1);
    if (data != nullptr && count != UINT(-1) && count > 0 && header == sizeof(RAWINPUTHEADER)) {
        const bool capture = Capturing();
        const bool foreground = g_window != nullptr && GetForegroundWindow() == g_window;
        PRAWINPUT item = data;
        for (UINT i = 0; i < count && item != nullptr; ++i) {
            if (capture && item->header.dwType == RIM_TYPEMOUSE) { AccumulateMouse(item->data.mouse); NeutralizeMouse(item->data.mouse); }
            else if (item->header.dwType == RIM_TYPEKEYBOARD && foreground &&
                     SwallowKeyEvent(item->data.keyboard.VKey, !(item->data.keyboard.Flags & RI_KEY_BREAK), capture)) NeutralizeKey(item->data.keyboard);
            item = reinterpret_cast<PRAWINPUT>((reinterpret_cast<ULONG_PTR>(item) + item->header.dwSize + 7) & ~static_cast<ULONG_PTR>(7)); // NEXTRAWINPUTBLOCK (x64)
        }
    }
    return count;
}

// ---- Gamepad ---------------------------------------------------------------------
// Slots 0-3 are XInput pads; the last slot stands for every pad the game reads
// through Steam Input (one tracker, buttons merged).
constexpr DWORD kSteamSlot = XUSER_MAX_COUNT, kPadSlots = XUSER_MAX_COUNT + 1;
config::PadTracker g_pads[kPadSlots];
XInputStateFn g_xinputState = nullptr, g_xinputStateEx = nullptr;   // originals (trampolines)
XInputStateFn g_xinputRead = nullptr;                                // our own unmasked read
std::atomic<UINT64> g_gamePadReads{0}, g_steamGameReads{0};
thread_local bool t_ownPadRead = false;
config::PadState g_padStates[kPadSlots];
UINT64 g_padProbeAt[XUSER_MAX_COUNT]{};
bool g_padOpened = false; // wheel currently opened from a gamepad
// XInput on an empty slot can stall for milliseconds, so the render thread
// only reads slots the worker thread has found connected.
std::atomic_bool g_padPresent[XUSER_MAX_COUNT]{};
std::atomic_bool g_padEnabled{true};

// ---- Trigger quick release (config::TriggerShaper) ---------------------------
// Applied to every trigger read of the game, Steam Input or XInput, whether or
// not the overlay is drawing: it is not a takeover, so it does not fail open.
std::atomic_bool g_triggerQuick{true};
std::atomic<int> g_triggerDropPct{30}, g_triggerRisePct{10};
std::atomic_bool g_triggerEarlyLogged{false};
std::atomic<UINT64> g_triggerEarly{0};
SRWLOCK g_triggerLock = SRWLOCK_INIT;
struct SteamTriggers { std::uint64_t controller = 0; bool used = false; config::TriggerShaper axis[2]; };   // [0] left, [1] right
SteamTriggers g_steamTriggers[16];
config::TriggerShaper g_xinputTriggers[XUSER_MAX_COUNT][2];
config::TriggerTuning TriggerTuningNow() noexcept {
    config::TriggerTuning t;
    t.enabled = g_triggerQuick.load(std::memory_order_relaxed);
    t.releaseDrop = g_triggerDropPct.load(std::memory_order_relaxed) / 100.0f;
    t.pressRise = g_triggerRisePct.load(std::memory_order_relaxed) / 100.0f;
    return t;
}
void NoteTriggerEarly(const char* path, int right, float raw, float out) noexcept {
    g_triggerEarly.fetch_add(1, std::memory_order_relaxed);
    if (!g_triggerEarlyLogged.exchange(true, std::memory_order_relaxed))
        Trace("TRIGGER_QUICK_RELEASE", "first=1|path=%s|axis=%s|raw=%.2f|out=%.2f", path, right ? "RT" : "LT", raw, out);
}
float ShapeSteamTrigger(std::uint64_t controller, int right, float raw) noexcept {
    const config::TriggerTuning t = TriggerTuningNow();
    AcquireSRWLockExclusive(&g_triggerLock);
    SteamTriggers* slot = nullptr; SteamTriggers* empty = nullptr;
    for (auto& s : g_steamTriggers) {
        if (s.used && s.controller == controller) { slot = &s; break; }
        if (!s.used && empty == nullptr) empty = &s;
    }
    if (slot == nullptr) { slot = empty != nullptr ? empty : &g_steamTriggers[0]; *slot = {}; slot->controller = controller; slot->used = true; }
    config::TriggerShaper& shaper = slot->axis[right ? 1 : 0];
    const float out = shaper.Shape(raw, t);
    const bool early = shaper.ChangedEarly();
    ReleaseSRWLockExclusive(&g_triggerLock);
    if (early) NoteTriggerEarly("steam", right, raw, out);
    return out;
}
BYTE ShapeXInputTrigger(DWORD index, int right, BYTE raw) noexcept {
    const config::TriggerTuning t = TriggerTuningNow();
    const float in = raw / 255.0f;
    AcquireSRWLockExclusive(&g_triggerLock);
    config::TriggerShaper& shaper = g_xinputTriggers[index][right ? 1 : 0];
    const float out = shaper.Shape(in, t);
    const bool early = shaper.ChangedEarly();
    ReleaseSRWLockExclusive(&g_triggerLock);
    if (early) NoteTriggerEarly("xinput", right, in, out);
    return static_cast<BYTE>(std::lround(out * 255.0f));   // a passed-through value comes back as the same byte
}

void MaskPad(DWORD index, DWORD result, XINPUT_STATE* state) noexcept {
    if (t_ownPadRead || result != ERROR_SUCCESS || state == nullptr || index >= XUSER_MAX_COUNT) return;
    g_gamePadReads.fetch_add(1, std::memory_order_relaxed);
    XINPUT_GAMEPAD& g = state->Gamepad;
    const XINPUT_GAMEPAD before = g;
    g.bLeftTrigger = ShapeXInputTrigger(index, 0, g.bLeftTrigger);
    g.bRightTrigger = ShapeXInputTrigger(index, 1, g.bRightTrigger);
    // Wheel and panel takeovers below fail open when the overlay stops drawing.
    if (!InputAlive()) { /* triggers stay shaped, nothing else is touched */ }
    else if (OwnsEverything()) g = {};
    else {
        if (std::uint32_t held = g_padUntilUp.load(std::memory_order_relaxed)) {
            held &= config::PadBits(before.wButtons, before.bLeftTrigger, before.bRightTrigger);   // released by the hand, not by quick release
            g_padUntilUp.store(held, std::memory_order_relaxed);
            g.wButtons = static_cast<WORD>(g.wButtons & ~(held & 0xFFFFu));
            if (held & config::pad::LT) g.bLeftTrigger = 0;
            if (held & config::pad::RT) g.bRightTrigger = 0;
        }
        const std::uint32_t raw = config::PadBits(g.wButtons, g.bLeftTrigger, g.bRightTrigger);
        const config::PadMask m = g_pads[index].Mask(raw);
        g.wButtons = static_cast<WORD>((g.wButtons & ~(m.hide & 0xFFFFu)) | (m.inject & 0xF3FFu));
        if (m.hide & config::pad::LT) g.bLeftTrigger = 0;
        if (m.hide & config::pad::RT) g.bRightTrigger = 0;
        if (m.inject & config::pad::LT) g.bLeftTrigger = 255;
        if (m.inject & config::pad::RT) g.bRightTrigger = 255;
        if (m.hideRightStick) { g.sThumbRX = 0; g.sThumbRY = 0; }
    }
    // Only an edited state gets a different packet number (the game must notice it);
    // a poll the wheel does not touch reaches the game exactly as XInput gave it.
    // The top bit is flipped rather than adding 1: edited packet N+1 would equal the
    // next untouched packet N+1, and the game would skip that real change (for
    // example a trigger pulled again after a quick release).
    if (std::memcmp(&before, &g, sizeof(g)) != 0) state->dwPacketNumber ^= 0x80000000u;
}
DWORD WINAPI WheelXInputState(DWORD index, XINPUT_STATE* state) noexcept {
    const DWORD r = g_xinputState != nullptr ? g_xinputState(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    MaskPad(index, r, state); return r;
}
DWORD WINAPI WheelXInputStateEx(DWORD index, XINPUT_STATE* state) noexcept {
    const DWORD r = g_xinputStateEx != nullptr ? g_xinputStateEx(index, state) : ERROR_DEVICE_NOT_CONNECTED;
    MaskPad(index, r, state); return r;
}

// ---- Steam Input -------------------------------------------------------------------
using SteamInputGetter = void*(__cdecl*)();
using SteamControllersFn = int(__cdecl*)(void*, steaminput::Handle*);
using SteamActionHandleFn = steaminput::Handle(__cdecl*)(void*, const char*);
using SteamDigitalFn = steaminput::Digital(__cdecl*)(void*, steaminput::Handle, steaminput::Handle);
using SteamAnalogFn = steaminput::Analog(__cdecl*)(void*, steaminput::Handle, steaminput::Handle);
struct SteamInputApi {
    SteamInputGetter get = nullptr; SteamControllersFn controllers = nullptr;
    SteamActionHandleFn digitalHandle = nullptr, analogHandle = nullptr;
    SteamDigitalFn digital = nullptr; SteamAnalogFn analog = nullptr;
    void* self = nullptr;
};
SteamInputApi g_steam;
steaminput::Actions g_steamActions;
std::atomic_bool g_steamReady{false};
std::atomic<int> g_steamPads{0};
std::atomic<std::uint32_t> g_steamRaw{0};
UINT64 g_steamReadyAt = 0;
// The interface's own getters, wrapped in its vtable. Member functions so the
// compiler uses the same convention as steamclient (hidden return buffer).
struct SteamInputHook {
    steaminput::Digital Digital(steaminput::Handle controller, steaminput::Handle action) noexcept;
    steaminput::Analog Analog(steaminput::Handle controller, steaminput::Handle action) noexcept;
};
using SteamDigitalMember = steaminput::Digital (SteamInputHook::*)(steaminput::Handle, steaminput::Handle) noexcept;
using SteamAnalogMember = steaminput::Analog (SteamInputHook::*)(steaminput::Handle, steaminput::Handle) noexcept;
static_assert(sizeof(SteamDigitalMember) == sizeof(void*) && sizeof(SteamAnalogMember) == sizeof(void*), "plain member function pointers");
SteamDigitalMember g_steamDigitalOriginal = nullptr;
SteamAnalogMember g_steamAnalogOriginal = nullptr;
config::PadMask SteamMask() noexcept {
    config::PadMask m = g_pads[kSteamSlot].Mask(g_steamRaw.load(std::memory_order_relaxed));
    m.hide |= g_padUntilUp.load(std::memory_order_relaxed); // still held since the settings panel closed
    return m;
}
steaminput::Digital SteamInputHook::Digital(steaminput::Handle controller, steaminput::Handle action) noexcept {
    const steaminput::Digital d = (this->*g_steamDigitalOriginal)(controller, action);
    if (t_ownPadRead) return d;
    g_steamGameReads.fetch_add(1, std::memory_order_relaxed);
    if (!InputAlive()) return d;
    return steaminput::MaskDigital(d, g_steamActions.ButtonBit(action), SteamMask(), OwnsEverything());
}
steaminput::Analog SteamInputHook::Analog(steaminput::Handle controller, steaminput::Handle action) noexcept {
    steaminput::Analog a = (this->*g_steamAnalogOriginal)(controller, action);
    if (t_ownPadRead) return a;
    const int axis = g_steamActions.AxisOf(action);
    if (axis == static_cast<int>(steaminput::Axis::LeftTrigger) || axis == static_cast<int>(steaminput::Axis::RightTrigger))
        a.x = ShapeSteamTrigger(controller, axis == static_cast<int>(steaminput::Axis::RightTrigger) ? 1 : 0, a.x);
    if (!InputAlive()) return a;
    return steaminput::MaskAnalog(a, axis, SteamMask(), OwnsEverything());
}
template<class T> bool ReadSafe(const void* at, T& value) noexcept {
    __try { std::memcpy(&value, at, sizeof(value)); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
int FlatSlot(void* function) noexcept {
    unsigned char code[64]{};
    return function != nullptr && ReadSafe(function, code) ? steaminput::VtableSlot(code, sizeof(code)) : -1;
}
template<class Member> bool PatchSteamSlot(void** vtable, int slot, void* hook, Member& original) noexcept {
    void** entry = vtable + slot; void* current = nullptr; HMODULE owner = nullptr;
    if (!ReadSafe(entry, current) || current == nullptr || current == hook ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(current), &owner)) return false;
    DWORD old = 0;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &old)) return false;
    // Compare-exchange: a wrapper another overlay publishes after our read stays below ours.
    bool done = false;
    for (int attempt = 0; attempt < 8 && !done && current != nullptr && current != hook; ++attempt) {
        std::memcpy(&original, &current, sizeof(current)); // set before the slot can reach the hook
        void* seen = InterlockedCompareExchangePointer(entry, hook, current);
        done = seen == current; current = seen;
    }
    DWORD ignored = 0; (void)VirtualProtect(entry, sizeof(void*), old, &ignored);
    return done;
}
// Worker thread: waits for the game's SteamInput006, then resolves its action
// handles, wraps the getters and keeps the pad count fresh.
void SteamInputTick(UINT64 now) noexcept {
    static UINT64 next = 0; static bool missingLogged = false;
    if (now < next) return;
    next = now + 1000;
    if (g_steamReady.load(std::memory_order_acquire)) {
        steaminput::Handle pads[steaminput::MaxControllers]{};
        t_ownPadRead = true; const int n = g_steam.controllers(g_steam.self, pads); t_ownPadRead = false;
        g_steamPads.store(std::clamp(n, 0, steaminput::MaxControllers), std::memory_order_relaxed);
        return;
    }
    HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    if (api == nullptr) return;
    SteamInputApi s;
    s.get = reinterpret_cast<SteamInputGetter>(GetProcAddress(api, "SteamAPI_SteamInput_v006"));
    s.controllers = reinterpret_cast<SteamControllersFn>(GetProcAddress(api, "SteamAPI_ISteamInput_GetConnectedControllers"));
    s.digitalHandle = reinterpret_cast<SteamActionHandleFn>(GetProcAddress(api, "SteamAPI_ISteamInput_GetDigitalActionHandle"));
    s.analogHandle = reinterpret_cast<SteamActionHandleFn>(GetProcAddress(api, "SteamAPI_ISteamInput_GetAnalogActionHandle"));
    s.digital = reinterpret_cast<SteamDigitalFn>(GetProcAddress(api, "SteamAPI_ISteamInput_GetDigitalActionData"));
    s.analog = reinterpret_cast<SteamAnalogFn>(GetProcAddress(api, "SteamAPI_ISteamInput_GetAnalogActionData"));
    if (!s.get || !s.controllers || !s.digitalHandle || !s.analogHandle || !s.digital || !s.analog) {
        if (!missingLogged) { missingLogged = true; Trace("STEAM_INPUT", "available=0|reason=flat_api_missing"); }
        next = now + 10000; return;
    }
    s.self = s.get();
    if (s.self == nullptr) return; // SteamAPI not started yet
    steaminput::Actions actions;
    t_ownPadRead = true;
    for (std::size_t i = 0; i < steaminput::ButtonCount; ++i) actions.buttons[i] = s.digitalHandle(s.self, steaminput::Buttons()[i].action);
    for (std::size_t i = 0; i < steaminput::AxisCount; ++i) actions.axes[i] = s.analogHandle(s.self, steaminput::AxisAction(static_cast<steaminput::Axis>(i)));
    t_ownPadRead = false;
    if (actions.buttons[0] == 0) return; // the game's action manifest is not loaded yet
    g_steam = s; g_steamActions = actions;
    // Hide the wheel's buttons from the game only when both getters sit where
    // the SDK declares them; otherwise the wheel still reads the pad.
    const int digitalSlot = FlatSlot(reinterpret_cast<void*>(s.digital)), analogSlot = FlatSlot(reinterpret_cast<void*>(s.analog));
    bool hooked = false;
    void** vtable = nullptr;
    if (digitalSlot == steaminput::DigitalDataSlot && analogSlot == steaminput::AnalogDataSlot && ReadSafe(s.self, vtable) && vtable != nullptr) {
        auto digitalHook = &SteamInputHook::Digital; auto analogHook = &SteamInputHook::Analog;
        void* d = nullptr; void* a = nullptr; std::memcpy(&d, &digitalHook, sizeof(d)); std::memcpy(&a, &analogHook, sizeof(a));
        hooked = PatchSteamSlot(vtable, steaminput::DigitalDataSlot, d, g_steamDigitalOriginal) &&
                 PatchSteamSlot(vtable, steaminput::AnalogDataSlot, a, g_steamAnalogOriginal);
    }
    g_steamReadyAt = now;
    g_steamReady.store(true, std::memory_order_release);
    int found = 0; for (auto h : actions.buttons) found += h ? 1 : 0;
    Trace("STEAM_INPUT", "available=1|buttons=%d/%zu|digital_slot=%d|analog_slot=%d|masked=%u", found, steaminput::ButtonCount, digitalSlot, analogSlot, hooked ? 1U : 0U);
}
// Render thread: every Steam Input pad, merged into one slot.
void PollSteamPads() noexcept {
    auto& s = g_padStates[kSteamSlot];
    const bool was = s.connected;
    s = {};
    if (g_steamReady.load(std::memory_order_acquire) && g_padEnabled.load(std::memory_order_relaxed)) {
        steaminput::Handle pads[steaminput::MaxControllers]{};
        t_ownPadRead = true;
        const int n = std::clamp(g_steam.controllers(g_steam.self, pads), 0, steaminput::MaxControllers);
        for (int c = 0; c < n; ++c) {
            for (std::size_t i = 0; i < steaminput::ButtonCount; ++i)
                if (g_steamActions.buttons[i] && g_steam.digital(g_steam.self, pads[c], g_steamActions.buttons[i]).state) s.buttons |= steaminput::Buttons()[i].bit;
            const auto axis = [&](steaminput::Axis a) {
                const auto h = g_steamActions.axes[static_cast<std::size_t>(a)];
                return h ? g_steam.analog(g_steam.self, pads[c], h) : steaminput::Analog{};
            };
            if (steaminput::TriggerDown(axis(steaminput::Axis::LeftTrigger).x)) s.buttons |= config::pad::LT;
            if (steaminput::TriggerDown(axis(steaminput::Axis::RightTrigger).x)) s.buttons |= config::pad::RT;
            const auto r = axis(steaminput::Axis::RightStick), l = axis(steaminput::Axis::LeftStick);
            if (std::fabs(r.x) + std::fabs(r.y) > std::fabs(s.rx) + std::fabs(s.ry)) { s.rx = std::clamp(r.x, -1.0f, 1.0f); s.ry = std::clamp(r.y, -1.0f, 1.0f); }
            if (std::fabs(l.x) + std::fabs(l.y) > std::fabs(s.lx) + std::fabs(s.ly)) { s.lx = std::clamp(l.x, -1.0f, 1.0f); s.ly = std::clamp(l.y, -1.0f, 1.0f); }
        }
        t_ownPadRead = false;
        s.connected = n > 0;
    }
    g_steamRaw.store(s.buttons, std::memory_order_relaxed);
    if (s.connected != was) Trace("GAMEPAD", "source=steam_input|connected=%u|game_reads=%llu", s.connected ? 1U : 0U, g_steamGameReads.load());
}

// ---- XInput hook timing ------------------------------------------------------------
// A player with a Steam-managed pad could not attack (until the first death)
// while this DLL patched xinput1_4, and could once it left xinput1_4 alone.
// Steam-managed pads never show in the game's xinput1_4, so xinput1_4 is only
// patched once an unpatched xinput1_4 read has found a pad on two checks a
// second apart, with no Steam Input pad at that moment. Checks start once Steam
// Input is resolved (or after 30 s without it); a pad switched on later still
// counts. Until then the wheel reads XInput unpatched.
bool InstallInputHooks2() noexcept;
bool InstallXInputHooks() noexcept;
void XInputHookTick(UINT64 now) noexcept {
    static bool decided = false; static UINT64 since = 0, next = 0, seenAt = 0;
    if (decided || g_xinputRead == nullptr || !g_padEnabled.load(std::memory_order_relaxed)) return;
    if (since == 0) since = now;
    const bool steam = g_steamReady.load(std::memory_order_acquire);
    if ((!steam && now - since < 30000) || now < next) return;
    next = now + 1000;
    bool xinputPad = false;
    for (const auto& present : g_padPresent) xinputPad = xinputPad || present.load(std::memory_order_acquire);
    if (!xinputPad || (steam && g_steamPads.load(std::memory_order_relaxed) > 0)) { seenAt = 0; return; }
    if (seenAt == 0) { seenAt = now; return; }
    decided = true;
    (void)InstallXInputHooks();
}
// Worker thread: finds newly connected pads (every 2 s).
void ProbePads(UINT64 now) noexcept {
    SteamInputTick(now);
    XInputHookTick(now);
    if (!g_xinputRead || !g_padEnabled.load(std::memory_order_relaxed)) return;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        if (g_padPresent[i].load(std::memory_order_acquire) || now < g_padProbeAt[i]) continue;
        XINPUT_STATE st{};
        t_ownPadRead = true; const DWORD r = g_xinputRead(i, &st); t_ownPadRead = false;
        if (r == ERROR_SUCCESS) { Trace("GAMEPAD", "index=%lu|connected=1|game_reads=%llu", i, g_gamePadReads.load()); g_padPresent[i].store(true, std::memory_order_release); }
        else g_padProbeAt[i] = now + 2000;
    }
}
// Render thread: reads connected pads only.
void PollPads(UINT64) noexcept {
    const bool enabled = g_padEnabled.load(std::memory_order_relaxed);
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& s = g_padStates[i];
        if (!g_xinputRead || !enabled || !g_padPresent[i].load(std::memory_order_acquire)) { s = {}; continue; }
        XINPUT_STATE st{};
        t_ownPadRead = true; const DWORD r = g_xinputRead(i, &st); t_ownPadRead = false;
        if (r != ERROR_SUCCESS) { Trace("GAMEPAD", "index=%lu|connected=0", i); s = {}; g_padPresent[i].store(false, std::memory_order_release); continue; }
        s.connected = true;
        s.buttons = config::PadBits(st.Gamepad.wButtons, st.Gamepad.bLeftTrigger, st.Gamepad.bRightTrigger);
        s.rx = config::Stick(st.Gamepad.sThumbRX); s.ry = config::Stick(st.Gamepad.sThumbRY);
        s.lx = config::Stick(st.Gamepad.sThumbLX); s.ly = config::Stick(st.Gamepad.sThumbLY);
    }
    PollSteamPads();
    // Buttons held when the settings panel closed stay hidden only until they
    // are released. The XInput hook clears them too; Steam pads rely on this.
    std::uint32_t down = 0; for (const auto& p : g_padStates) down |= p.buttons;
    std::uint32_t held = g_padUntilUp.load(std::memory_order_relaxed);
    while ((held & ~down) && !g_padUntilUp.compare_exchange_weak(held, held & down, std::memory_order_relaxed)) {}
}

bool Subclass(HWND window) noexcept {
    if (g_window == window && g_oldWndProc != nullptr) return true;
    SetCaptureMode(false);
    if (g_window != nullptr && g_oldWndProc != nullptr && IsWindow(g_window) &&
        reinterpret_cast<WNDPROC>(GetWindowLongPtrW(g_window, GWLP_WNDPROC)) == WheelWndProc) {
        (void)SetWindowLongPtrW(g_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_oldWndProc));
    }
    g_oldWndProc = nullptr;
    g_window = window;
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR prior = SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WheelWndProc));
    if (prior == 0 && GetLastError() != ERROR_SUCCESS) return false;
    g_oldWndProc = reinterpret_cast<WNDPROC>(prior);
    (void)PostMessageW(window, kChatImeMessage, 3, 0);
    return true;
}

// ---- Party chat (render thread) ---------------------------------------------------
ui::ChatInput g_chatInput;
std::vector<ui::ChatLine> g_chatLines;   // the log, oldest first
std::uint64_t g_chatSeen = 0;            // newest network line already in the log
UINT64 g_chatPendingUntil = 0;           // own lines may still change delivery state until then
bool g_chatNoticeShown = false, g_wasEnter = false;
UINT64 g_chatEscape = 0; bool g_chatEscapeHeld = true;
bool g_chatEscapeKey = false; // an Esc key message reached the box (one taken by the IME never does)
bool g_textKeysStale = false; // a text surface just opened; ImGui's key state is from the last one
bool g_chatEnterHeld = false; UINT64 g_chatEnterWait = 0; // the Enter that opened the box, until let go
constexpr UINT64 kChatEnterWaitMs = 100; // its messages arrive within a frame or two of the key state
UINT64 g_chatOpenedAt = 0; unsigned g_chatKeyCount = 0, g_chatCharCount = 0; // for the CHAT_BOX log
// 指着屏蔽: the open box takes the mouse from the camera and shows the pointer; a click on a
// teammate's line or bubble opens 屏蔽发言 / 屏蔽表情 for him (ui::Renderer). A button held when the box opened counts once let go.
bool g_pointArmed = false, g_pointWasDown = false;
// Render thread: asks the window thread to open or close the IME for a text box.
void WantIme(bool want) noexcept {
    if (want == g_imeWanted) return;
    g_imeWanted = want;
    if (g_window != nullptr) (void)PostMessageW(g_window, kChatImeMessage, want ? 1 : 0, 0);
}
void OpenChat(UINT64 now) {
    g_chatInput.Open(now);
    AcquireSRWLockExclusive(&g_textLock); g_textChars.clear(); g_textKeys.clear(); g_composition.clear(); ReleaseSRWLockExclusive(&g_textLock);
    g_chatEscapeHeld = true; g_chatEscapeKey = false; // the Esc of an earlier close must be released first
    g_textKeysStale = true;
    g_chatEnterHeld = true; g_chatEnterWait = now + kChatEnterWaitMs;
    g_chatOpenedAt = now; g_chatKeyCount = g_chatCharCount = 0;
    g_chatOpen.store(true, std::memory_order_release);
    g_pointArmed = g_pointWasDown = false;
    SetCaptureMode(true);
    ConfineToWindow();
    WantIme(true);
    Trace("CHAT_BOX", "open=1");
}
void CloseChat(UINT64 now, bool focused, const char* reason) {
    g_chatInput.Close(now);
    g_escUntilUp.store(focused && KeyDown(VK_ESCAPE), std::memory_order_relaxed);
    g_enterUntilUp.store(focused && KeyDown(VK_RETURN), std::memory_order_relaxed);
    g_chatOpen.store(false, std::memory_order_release);
    g_renderer.CloseMenu();
    SetCaptureMode(false, focused);
    WantIme(false);
    // Counts only: keys=0 means nothing reached the window, keys>0 with chars=0 means no text came out of them.
    Trace("CHAT_BOX", "open=0|reason=%s|open_ms=%llu|keys=%u|chars=%u", reason, static_cast<unsigned long long>(now - g_chatOpenedAt), g_chatKeyCount, g_chatCharCount);
}
// Another program took the foreground. No foreground window (mid-switch) or one
// of the game's own (an IME's) is not leaving: the typed line would be lost.
bool LeftGame() noexcept {
    const HWND top = GetForegroundWindow();
    if (top == nullptr || top == g_window) return false;
    DWORD process = 0;
    (void)GetWindowThreadProcessId(top, &process);
    return process != GetCurrentProcessId();
}
// Fullscreen, or a borderless window over the whole monitor.
bool CoversMonitor() noexcept {
    RECT r{}; MONITORINFO info{}; info.cbSize = sizeof(info);
    if (g_window == nullptr || IsIconic(g_window) || !GetWindowRect(g_window, &r)) return false;
    const HMONITOR monitor = MonitorFromWindow(g_window, MONITOR_DEFAULTTONULL);
    if (monitor == nullptr || !GetMonitorInfoW(monitor, &info)) return false;
    return r.left <= info.rcMonitor.left && r.top <= info.rcMonitor.top && r.right >= info.rcMonitor.right && r.bottom >= info.rcMonitor.bottom;
}
// Worker only. Leave headroom in Trace's 1536-byte body for ten UTF-8 names and all numeric fields.
std::string FocusField(const wchar_t* value) {
    std::string field = ui::Narrow(value);
    if (field.empty()) return "-";
    if (field.size() > 95) {
        std::size_t end = 95;
        while (end && (static_cast<unsigned char>(field[end]) & 0xc0) == 0x80) --end;
        field.resize(end);
    }
    for (char& c : field) if (static_cast<unsigned char>(c) < 32 || c == '|' || c == '=') c = '_';
    return field;
}
std::string FocusExe(DWORD pid) {
    HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!process) return "-";
    wchar_t path[1024]{};
    DWORD size = static_cast<DWORD>(std::size(path));
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok) return "-";
    const wchar_t* slash = std::wcsrchr(path, L'\\');
    return FocusField(slash ? slash + 1 : path);
}
void TraceActivation(const focus_trace::Sample& s) noexcept {
    try {
        DWORD peerPid = s.peer.pid;
        if (!peerPid && s.peer.tid) {
            // WM_ACTIVATEAPP can precede the other thread acquiring an active HWND.
            if (HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, s.peer.tid)) {
                peerPid = GetProcessIdOfThread(thread);
                CloseHandle(thread);
            }
        }
        std::string above;
        for (unsigned i = 0; i < s.count; ++i) {
            const auto& window = s.above[i];
            char fields[256]{};
            _snprintf_s(fields, _TRUNCATE, "|z%u_pid=%lu|z%u_exe=%s|z%u_class=%s|z%u_topmost=%u",
                i + 1, window.pid, i + 1, FocusExe(window.pid).c_str(), i + 1, FocusField(window.cls).c_str(), i + 1, window.topmost ? 1U : 0U);
            above += fields;
        }
        Trace("ACTIVATE_LOST", "event_time=%02u:%02u:%02u.%03u|msg=%s|chat=%u|ime=%u|composing=%u|comp_ms=%lld|list_ms=%lld"
            "|exclusive=%d|exclusive_ms=%lld|iconic=%u|peer_src=%s|peer_tid=%lu|peer_pid=%lu|peer_exe=%s|peer_class=%s"
            "|fg_pid=%lu|fg_exe=%s|fg_class=%s|above=%u|scan_limit=%u%s",
            s.at.wHour, s.at.wMinute, s.at.wSecond, s.at.wMilliseconds, s.message, s.chat ? 1U : 0U, s.ime ? 1U : 0U,
            s.composing ? 1U : 0U, s.compositionMs, s.listMs, s.exclusive, s.exclusiveMs, s.iconic ? 1U : 0U,
            s.source, s.peer.tid, peerPid, FocusExe(peerPid).c_str(), FocusField(s.peer.cls).c_str(),
            s.foreground.pid, FocusExe(s.foreground.pid).c_str(), FocusField(s.foreground.cls).c_str(), s.count, s.scanLimit ? 1U : 0U, above.c_str());
    } catch (...) {}
}
// Who took the game away while a text box was open (typing drops some players to the desktop).
void TraceForeground(const char* surface) noexcept {
    const HWND top = GetForegroundWindow();
    DWORD process = 0;
    if (top != nullptr) (void)GetWindowThreadProcessId(top, &process);
    wchar_t cls[64]{}, path[MAX_PATH]{};
    if (top != nullptr) (void)GetClassNameW(top, cls, 64);
    DWORD size = MAX_PATH;
    if (HANDLE h = process != 0 ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process) : nullptr) {
        if (!QueryFullProcessImageNameW(h, 0, path, &size)) path[0] = 0;
        CloseHandle(h);
    }
    const wchar_t* exe = std::wcsrchr(path, L'\\');
    try {
        Trace("FOCUS_LOST", "surface=%s|exe=%s|class=%s|iconic=%u", surface, ui::Narrow(exe != nullptr ? exe + 1 : path).c_str(),
            ui::Narrow(cls).c_str(), g_window != nullptr && IsIconic(g_window) ? 1U : 0U);
    } catch (...) {}
}
void SubmitChat(const std::string& raw, bool phrase, UINT64 now) {
    const std::string text = chat::Clean(raw.data(), raw.size());
    if (text.empty()) return;
    // 屏蔽词: not sent, not shown (only the size is logged, never the text).
    if (words::Blocked(text)) { Trace("CHAT_BLOCKED", "bytes=%zu|phrase=%u", text.size(), phrase ? 1U : 0U); g_renderer.Toast(T("这句话发不出去"), now, true); return; }
    switch (ChatSubmit(text, phrase)) {
    case chat::SubmitResult::Sent: g_chatPendingUntil = now + chat::LifetimeMs + 600; break;
    case chat::SubmitResult::LocalOnly: {
        Snapshot snapshot{}; NetworkSnapshot(snapshot);
        if (!g_chatNoticeShown) {
            g_chatNoticeShown = true;
            g_renderer.Toast(!snapshot.rosterReady ? T("队伍未连接，消息只有自己看得到") : T("队友还没连上表情轮盘，这句只有自己看得到"), now);
        }
        break; }
    case chat::SubmitResult::TooFast: g_renderer.Toast(T("发送太快了，请稍后再试"), now, true); break;
    default: g_renderer.Toast(T("这句话发不出去"), now, true); break;
    }
}

// ---- Sending ------------------------------------------------------------------
void ShowOffline(const Choice& choice, UINT64 now) {
    LivePopup live; live.popup.memberId = 1; live.popup.serial = now; live.popup.gesture = choice.gesture;
    live.popup.hasSticker = protocol::HasSticker(choice.sticker); live.popup.sticker = choice.sticker;
    live.popup.receivedAtMs = now; live.popup.expiresAtMs = now + choice.durationMs; live.durationMs = choice.durationMs;
    live.member.id = 1; live.member.local = true;
    g_offline.clear(); g_offline.push_back(live);
}
void Submit(int page, int slot, UINT64 now) {
    if (page < 0 || page >= static_cast<int>(g_pages.size())) return;
    const ui::WheelItem& item = g_pages[static_cast<std::size_t>(page)].items[static_cast<std::size_t>(slot)];
    if (!item.used) return;
    if (!item.phrase.empty()) { g_renderer.NotifySent(page, slot, now); SubmitChat(item.phrase, true, now); return; }
    Choice choice; choice.durationMs = g_settings.durationMs;
    if (item.sticker) choice.sticker = item.hash; else choice.gesture = item.gesture;
    g_renderer.NotifySent(page, slot, now);
    if (NetworkSubmit(choice)) { g_cooldownUntil = now + protocol::SendCooldownMs; return; }
    Snapshot snapshot{};
    NetworkSnapshot(snapshot);
    switch (snapshot.lastSubmitFailure) {
    case SubmitFailure::RosterUnavailable:
        // Solo or party not bound yet: still play the gesture and show it locally.
        if (choice.gesture >= 0 && !QueueGesture(choice.gesture)) { g_renderer.Toast(T("人物动作暂不可用，请站稳后再试"), now, true); return; }
        ShowOffline(choice, now); g_cooldownUntil = now + protocol::SendCooldownMs;
        if (!g_offlineNoticeShown) { g_offlineNoticeShown = true; g_renderer.Toast(T("队伍未连接，表情仅本地显示"), now); }
        Trace("EVENT_OFFLINE", "gesture=%d|sticker=%u|reason=roster_unavailable", choice.gesture, protocol::HasSticker(choice.sticker) ? 1U : 0U);
        break;
    case SubmitFailure::Cooldown: g_renderer.Toast(T("发送太快了，请稍后再试"), now, true); break;
    case SubmitFailure::GestureUnavailable: g_renderer.Toast(T("人物动作暂不可用，请站稳后再试"), now, true); break;
    case SubmitFailure::StickerUnavailable: g_renderer.Toast(T("这个表情文件已不可用"), now, true); break;
    case SubmitFailure::InvalidChoice: g_renderer.Toast(T("此表情暂不可用，请重新选择"), now, true); break;
    default: g_renderer.Toast(T("本次未发送"), now, true); break;
    }
}

ui::Layout g_layout;
std::uint64_t g_iniStamp = 0, g_layoutStamp = 0;
// The worker thread watches the files; the render thread reloads when told.
std::atomic_bool g_configReady{false}, g_reloadIni{false}, g_reloadLayout{false}, g_reloadMutes{false}, g_openFolder{false};
std::uint64_t g_watchIni = 0, g_watchLayout = 0, g_watchMutes = 0;
void ApplySettings(const config::Settings& c) noexcept {
    g_settings.wheelKey = c.wheel.key; g_settings.wheelModifier = c.wheel.modifier;
    g_settings.prevPageKey = c.prevPageKey; g_settings.nextPageKey = c.nextPageKey;
    g_settings.diagnosticsKey = c.diagnosticsKey; g_settings.diagnosticsHotkey = c.diagnosticsHotkey; g_settings.lobbyKey = c.lobbyKey;
    g_settings.gamepad = c.gamepad; g_settings.padWheel = c.padWheel;
    g_settings.sensitivity = c.sensitivity; g_settings.headHeight = c.headHeight; g_settings.maxHeadDistance = c.maxHeadDistance;
    g_settings.mirror = c.mirror; g_settings.durationMs = c.durationMs;
    g_settings.hud.x = c.hudX; g_settings.hud.y = c.hudY; g_settings.hud.spacing = c.hudSpacing;
    for (auto& pad : g_pads) pad.Configure(g_settings.padWheel, g_settings.gamepad);
    g_padEnabled.store(g_settings.gamepad, std::memory_order_relaxed);
    g_triggerDropPct.store(c.triggerDropPct, std::memory_order_relaxed);
    g_triggerRisePct.store(c.triggerRisePct, std::memory_order_relaxed);
    g_triggerQuick.store(c.triggerQuick, std::memory_order_relaxed);
    PublishKeys();
}
void LoadSettings(bool initial) noexcept {
    const std::wstring ini = g_directory + L"\\EmoteWheel.ini";
    g_iniStamp = config::WriteStamp(ini);
    const config::Settings c = config::Load(ini);
    const bool diagnostics = g_settings.diagnostics;
    ApplySettings(c);
    g_settings.diagnostics = initial ? c.diagnostics : diagnostics;
    Trace("TRIGGER_QUICK_RELEASE", "enabled=%u|release_drop=%d|press_rise=%d|early_so_far=%llu", c.triggerQuick ? 1U : 0U, c.triggerDropPct, c.triggerRisePct,
        static_cast<unsigned long long>(g_triggerEarly.load(std::memory_order_relaxed)));
    if (!initial) Trace("SETTINGS_RELOADED", "wheel=%d+%d|pages=%d,%d|gamepad=%u|pad=%s|hold_ms=%u|sensitivity=%.2f|duration_ms=%u", g_settings.wheelModifier, g_settings.wheelKey,
        g_settings.prevPageKey, g_settings.nextPageKey, g_settings.gamepad ? 1U : 0U, config::PadComboId(g_settings.padWheel).c_str(), g_settings.padWheel.holdMs, g_settings.sensitivity, g_settings.durationMs);
}
void LoadLayoutFile() noexcept {
    const std::wstring path = g_directory + L"\\" + ui::LayoutFileName;
    g_layoutStamp = config::WriteStamp(path);
    try { ui::LoadLayout(path, g_layout); } catch (...) { g_layout = {}; }
    g_pagesVersion = 0;
    Trace("LAYOUT_LOADED", "present=%u|pages=%zu|append_unplaced=%u", g_layout.present ? 1U : 0U, g_layout.pages.size(), g_layout.appendUnplaced ? 1U : 0U);
}
// 屏蔽名单.txt: who this PC hides (see EmoteMute.h).
void PurgeMuted() noexcept;
void LoadMuteFile(bool initial) noexcept {
    const std::wstring path = g_directory + L"\\" + mute::FileName;
    g_watchMutes = config::WriteStamp(path);
    try {
        std::vector<mute::Entry> list; (void)mute::Load(path, list);
        const std::size_t count = list.size();
        mute::Replace(std::move(list));
        if (!initial) PurgeMuted();
        Trace("MUTES_LOADED", "people=%zu", count);
    } catch (...) {}
}
// The settings tool saves while the game runs; changes apply within a second.
void WatchConfig() noexcept {
    if (!g_configReady.load(std::memory_order_acquire)) return;
    const std::uint64_t ini = config::WriteStamp(g_directory + L"\\EmoteWheel.ini");
    const std::uint64_t layout = config::WriteStamp(g_directory + L"\\" + ui::LayoutFileName);
    const std::uint64_t mutes = config::WriteStamp(g_directory + L"\\" + mute::FileName);
    if (ini != g_watchIni) { g_watchIni = ini; g_reloadIni.store(true, std::memory_order_release); }
    if (layout != g_watchLayout) { g_watchLayout = layout; g_reloadLayout.store(true, std::memory_order_release); }
    if (mutes != g_watchMutes) { g_watchMutes = mutes; g_reloadMutes.store(true, std::memory_order_release); }
}
void ReloadIfChanged(UINT64) noexcept {
    if (g_reloadMutes.exchange(false, std::memory_order_acq_rel)) LoadMuteFile(false);
    if (g_wheel.open) return;
    if (g_reloadIni.exchange(false, std::memory_order_acq_rel)) LoadSettings(false);
    if (g_reloadLayout.exchange(false, std::memory_order_acq_rel)) LoadLayoutFile();
}
void RefreshPages() {
    const std::uint64_t version = library::Version();
    if (version == g_pagesVersion && !g_pages.empty()) return;
    if (g_wheel.open && !g_pages.empty()) return; // never reshuffle under the pointer
    g_pagesVersion = version;
    try { g_pages = ui::BuildPages(library::Wheel(), g_layout); ui::AppendSettingsPage(g_pages); } catch (...) {}
    g_prewarmDone = false;
}
// ---- Settings panel (render thread) -----------------------------------------------
settings::Panel g_panel;
bool g_panelMouseArmed = false;
settings::Host PanelHost();
// ImGui's caret for a panel text field, for the IME candidate list (the chat box sets its own).
void PanelImeData(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data) {
    if (data == nullptr || !data->WantVisible || g_chatInput.IsOpen()) return;
    g_imeX.store(static_cast<LONG>(data->InputPos.x), std::memory_order_relaxed);
    g_imeY.store(static_cast<LONG>(data->InputPos.y + data->InputLineHeight), std::memory_order_relaxed);
}
void OpenPanel(UINT64 now) {
    g_panel.Open(PanelHost(), now);
    g_panelMouseArmed = false;
    AcquireSRWLockExclusive(&g_textLock); g_textChars.clear(); g_textKeys.clear(); ReleaseSRWLockExclusive(&g_textLock);
    g_textKeysStale = true;
    g_panelOpen.store(true, std::memory_order_release);
    SetCaptureMode(true);
    ConfineToWindow();
    Trace("SETTINGS_PANEL", "open=1");
}
void ClosePanel(UINT64 now, bool focused) {
    g_panel.Close(now);
    std::uint32_t held = 0; for (const auto& p : g_padStates) held |= p.buttons;
    g_padUntilUp.store(held, std::memory_order_relaxed);
    g_escUntilUp.store(focused && KeyDown(VK_ESCAPE), std::memory_order_relaxed);
    g_panelOpen.store(false, std::memory_order_release);
    SetCaptureMode(false, focused);
    Trace("SETTINGS_PANEL", "open=0");
}

// ---- 游戏内联机大厅 (render thread) ----------------------------------------------------------
igl::FrameReader g_lobbyReader;
bool g_lobbyStarted = false, g_lobbyAttached = false, g_lobbyDrew = false, g_wasLobbyKey = false;
int g_lobbyX = 0, g_lobbyY = 0, g_lobbyW = 0, g_lobbyH = 0;   // the panel (client pixels)
unsigned g_lobbyTexW = 0, g_lobbyTexH = 0;                    // the page's frame (launcher pixels; equal once it caught up)
UINT64 g_lobbyOpenedAt = 0, g_lobbyShownAt = 0, g_lobbyLastDown = 0;
POINT g_lobbyLast{-1, -1}, g_lobbyDownAt{};
int g_lobbyButtons = 0, g_lobbyHeld = 0;   // buttons down now / pressed on the page (their release goes there too)
bool g_lobbyInside = false, g_lobbyMouseArmed = false, g_lobbyEditing = false;
long long g_lobbyCursor = 32512;           // the page's cursor (IDC_*)
int g_sortieBarTab = -1;    // UpdateSortie: the native tab while the 出击 bar takes F1/F2 and clicks (0 目标, 1 匹配设定), else -1
int g_lobbyTab = -1;        // the lobby is the bar's third tab: the native tab under it, else -1
// The launcher's phase op: the game is in an expedition. The lobby is for the round table:
// F3 there only says so, and an expedition that starts with it open (a host who set off) closes it.
bool g_lobbyAway = false;
// Frame statistics while the lobby is up (its close line): game frames that drew it, page frames among them, the gaps.
unsigned g_lobbyDraws = 0;
long long g_lobbyFirstPage = -1, g_lobbyLastPage = -1;
LARGE_INTEGER g_lobbyDrawAt{};
double g_lobbyMaxGapMs = 0, g_lobbyGapSumMs = 0;
unsigned g_lobbySlowFrames = 0;   // gaps over 25 ms
constexpr UINT64 kLobbyFirstFrameMs = 15000, kLobbyFadeMs = 160;

// Once the renderer is up (again): the pipe starts once, the reader binds to this device.
void LobbyAttach() {
    if (!g_lobbyStarted) { LobbyClient().Start(GetCurrentProcessId(), g_device->GetAdapterLuid()); g_lobbyStarted = true; }
    if (g_lobbyAttached) return;
    g_lobbyReader.Attach(g_device, igl::Descriptors{
        [](D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) { return g_pool.Allocate(cpu, gpu); },
        [](D3D12_CPU_DESCRIPTOR_HANDLE cpu) { g_pool.Free(cpu); }}, GetCurrentProcessId());
    g_lobbyAttached = true;
}
void ConfineToClient() noexcept {
    RECT client{}; POINT a{}, b{};
    if (g_window && GetClientRect(g_window, &client)) {
        a = {client.left, client.top}; b = {client.right, client.bottom};
        if (ClientToScreen(g_window, &a) && ClientToScreen(g_window, &b)) { const RECT area{a.x, a.y, b.x, b.y}; (void)ConfineCursor(&area); }
    }
}
void OpenLobby(UINT64 now) {
    if (!LobbyClient().Connected()) {
        g_renderer.Toast(T("联机大厅要开着启动器才能用"), now, true);
        Trace("INGAME_LOBBY", "open=0|reason=no_launcher");
        return;
    }
    if (g_lobbyAway) {
        g_renderer.Toast(T("远征中不能打开联机大厅，回到圆桌再打开"), now, true);
        Trace("INGAME_LOBBY", "open=0|reason=expedition");
        return;
    }
    RECT client{};
    if (g_window == nullptr || !GetClientRect(g_window, &client) || client.right < 640 || client.bottom < 400) return;
    const double scale = std::clamp(client.bottom / 1080.0, 0.75, 3.0);
    g_lobbyH = static_cast<int>(client.bottom * 0.9);
    g_lobbyW = static_cast<int>(std::min(client.right * 0.94, g_lobbyH * 1.85));
    g_lobbyX = (client.right - g_lobbyW) / 2; g_lobbyY = (client.bottom - g_lobbyH) / 2;
    LobbyClient().Open(g_lobbyW, g_lobbyH, scale);
    g_lobbyTexW = g_lobbyTexH = 0;
    g_lobbyOpenedAt = now; g_lobbyShownAt = 0; g_lobbyLast = {-1, -1};
    g_lobbyButtons = g_lobbyHeld = 0; g_lobbyInside = g_lobbyMouseArmed = g_lobbyEditing = false; g_lobbyCursor = 32512;
    g_lobbyHasFrame.store(false, std::memory_order_release); g_lobbyEscape.store(false, std::memory_order_release);
    AcquireSRWLockExclusive(&g_inputLock); g_mouse = {}; ReleaseSRWLockExclusive(&g_inputLock);
    g_lobbyDraws = 0; g_lobbyFirstPage = g_lobbyLastPage = -1; g_lobbyDrawAt = {}; g_lobbyMaxGapMs = g_lobbyGapSumMs = 0; g_lobbySlowFrames = 0;
    g_lobbyOpen.store(true, std::memory_order_release);
    SetCaptureMode(true, true, false);
    ConfineToClient();
    g_lobbyTab = g_sortieBarTab;
    g_sortiePassKey.store(g_lobbyTab == 1 ? VK_F2 : g_lobbyTab == 0 ? VK_F1 : 0U, std::memory_order_relaxed);
    Trace("INGAME_LOBBY", "open=1|panel=%dx%d|scale=%.2f|bar_tab=%d", g_lobbyW, g_lobbyH, scale, g_lobbyTab);
}
void CloseLobby(UINT64 now, bool focused, const char* reason) {
    if (!g_lobbyOpen.load(std::memory_order_acquire)) return;
    LobbyClient().Close();
    g_lobbyReader.Release();   // every frame that sampled it is already on the queue
    std::uint32_t held = 0; for (const auto& p : g_padStates) held |= p.buttons;
    g_padUntilUp.store(held, std::memory_order_relaxed);
    g_escUntilUp.store(focused && KeyDown(VK_ESCAPE), std::memory_order_relaxed);
    g_lobbyOpen.store(false, std::memory_order_release);
    g_lobbyHasFrame.store(false, std::memory_order_release);
    g_lobbyEditing = false;
    WantIme(false);
    SetCaptureMode(false, focused);
    g_lobbyTab = -1;
    g_sortiePassKey.store(0, std::memory_order_relaxed);
    const long long pageFrames = g_lobbyFirstPage >= 0 ? g_lobbyLastPage - g_lobbyFirstPage : 0;
    Trace("INGAME_LOBBY", "open=0|reason=%s|open_ms=%llu|draws=%u|page_frames=%lld|avg_ms=%.1f|max_ms=%.1f|slow=%u", reason,
        static_cast<unsigned long long>(now - g_lobbyOpenedAt), g_lobbyDraws, pageFrames, g_lobbyDraws > 1 ? g_lobbyGapSumMs / (g_lobbyDraws - 1) : 0.0,
        g_lobbyMaxGapMs, g_lobbySlowFrames);
}
// Client pixels -> the frame's pixels. False: outside the panel.
bool LobbyToFrame(int cx, int cy, int& fx, int& fy) noexcept {
    if (g_lobbyW <= 0 || g_lobbyH <= 0) return false;
    const double tw = g_lobbyTexW ? g_lobbyTexW : g_lobbyW, th = g_lobbyTexH ? g_lobbyTexH : g_lobbyH;
    fx = static_cast<int>(std::floor((cx - g_lobbyX) * tw / g_lobbyW));
    fy = static_cast<int>(std::floor((cy - g_lobbyY) * th / g_lobbyH));
    return cx >= g_lobbyX && cy >= g_lobbyY && cx < g_lobbyX + g_lobbyW && cy < g_lobbyY + g_lobbyH;
}
// A text field on the page got or lost the caret: IME on/off, candidate list under the caret.
void LobbyCaret(const igl::Client::Event& e) {
    g_lobbyEditing = e.editing;
    if (e.editing) {
        const double sx = g_lobbyTexW ? static_cast<double>(g_lobbyW) / g_lobbyTexW : 1, sy = g_lobbyTexH ? static_cast<double>(g_lobbyH) / g_lobbyTexH : 1;
        g_imeX.store(g_lobbyX + static_cast<LONG>(e.x * sx), std::memory_order_relaxed);
        g_imeY.store(g_lobbyY + static_cast<LONG>((e.y + e.h) * sy), std::memory_order_relaxed);
    }
    WantIme(e.editing);
    if (e.editing && g_window != nullptr) (void)PostMessageW(g_window, kChatImeMessage, 4, 0);
}
void PumpLobby(UINT64 now, bool focused) {
    igl::Client::Event e;
    while (LobbyClient().Poll(e)) {
        const bool open = g_lobbyOpen.load(std::memory_order_acquire);
        if (e.op == "close") CloseLobby(now, focused, "page");
        else if (e.op == "cursor") g_lobbyCursor = e.cursor ? e.cursor : 32512;
        else if (e.op == "caret") { if (open) LobbyCaret(e); }
        else if (e.op == "phase") {
            if (e.expedition != g_lobbyAway) Trace("INGAME_LOBBY", "phase=%s", e.expedition ? "expedition" : "roundtable");
            g_lobbyAway = e.expedition;
            if (g_lobbyAway && open) { g_renderer.Toast(T("出击了，联机大厅先关了"), now, true); CloseLobby(now, focused, "expedition"); }
        }
        else if (e.op == "failed") {
            if (open) { g_renderer.Toast(e.message.empty() ? T("联机大厅打不开") : e.message.c_str(), now, true); CloseLobby(now, focused, "failed"); }
        } else if (e.op == "disconnected") {
            if (open) { g_renderer.Toast(T("启动器关了，联机大厅也关了"), now, true); CloseLobby(now, focused, "launcher_gone"); }
            g_lobbyAway = false;
            Trace("INGAME_LOBBY", "launcher=0");
        } else if (e.op == "connected") Trace("INGAME_LOBBY", "launcher=1");
    }
}
// Polled like the panel's mouse (the game may take raw mouse input only): moves, buttons, wheel.
void LobbyMouse(UINT64 now) {
    POINT p{};
    if (!GetCursorPos(&p) || !ScreenToClient(g_window, &p)) return;
    int fx = 0, fy = 0;
    const bool inside = LobbyToFrame(p.x, p.y, fx, fy);
    const int mods = (KeyDown(VK_MENU) ? 1 : 0) | (KeyDown(VK_CONTROL) ? 2 : 0) | (KeyDown(VK_SHIFT) ? 8 : 0);
    int buttons = (KeyDown(VK_LBUTTON) ? 1 : 0) | (KeyDown(VK_RBUTTON) ? 2 : 0) | (KeyDown(VK_MBUTTON) ? 4 : 0);
    // A button held when the lobby opened must be let go first.
    if (!g_lobbyMouseArmed) { if (buttons == 0) g_lobbyMouseArmed = true; buttons = 0; }
    igl::Client& client = LobbyClient();
    if (p.x != g_lobbyLast.x || p.y != g_lobbyLast.y) {
        if (inside || g_lobbyHeld) client.Mouse("move", fx, fy, buttons, mods);
        else if (g_lobbyInside) client.Mouse("leave", 0, 0, 0, 0);
        g_lobbyInside = inside;
        g_lobbyLast = p;
    }
    static constexpr struct { int bit; const char* down; const char* up; } kButtons[] = {{1, "ldown", "lup"}, {2, "rdown", "rup"}, {4, "mdown", "mup"}};
    for (const auto& b : kButtons) {
        const bool was = (g_lobbyButtons & b.bit) != 0, is = (buttons & b.bit) != 0;
        if (is && !was && inside) {
            const char* kind = b.down;
            if (b.bit == 1) {
                // The second press of a double click (selecting a word) goes as one.
                const bool twice = g_lobbyLastDown != 0 && now - g_lobbyLastDown <= GetDoubleClickTime() &&
                    std::abs(p.x - g_lobbyDownAt.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 && std::abs(p.y - g_lobbyDownAt.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
                if (twice) { kind = "ldbl"; g_lobbyLastDown = 0; } else { g_lobbyLastDown = now; g_lobbyDownAt = p; }
            }
            client.Mouse(kind, fx, fy, buttons, mods);
            g_lobbyHeld |= b.bit;
        } else if (!is && was && (g_lobbyHeld & b.bit)) {
            client.Mouse(b.up, fx, fy, buttons, mods);
            g_lobbyHeld &= ~b.bit;
        }
    }
    g_lobbyButtons = buttons;
    AcquireSRWLockExclusive(&g_inputLock);
    const int wheel = g_mouse.rawSeen ? g_mouse.rawWheel : g_mouse.messageWheel;   // + = down
    g_mouse.dx = g_mouse.dy = 0; g_mouse.rawWheel = g_mouse.messageWheel = 0;
    ReleaseSRWLockExclusive(&g_inputLock);
    if (wheel != 0 && inside) client.Mouse("wheel", fx, fy, buttons, mods, -wheel * WHEEL_DELTA);
}
ImGuiMouseCursor LobbyImGuiCursor() noexcept {
    if (!g_lobbyInside) return ImGuiMouseCursor_Arrow;
    switch (g_lobbyCursor) {
    case 32513: return ImGuiMouseCursor_TextInput;    // IDC_IBEAM
    case 32649: return ImGuiMouseCursor_Hand;
    case 32646: return ImGuiMouseCursor_ResizeAll;
    case 32645: return ImGuiMouseCursor_ResizeNS;
    case 32644: return ImGuiMouseCursor_ResizeEW;
    case 32643: return ImGuiMouseCursor_ResizeNESW;
    case 32642: return ImGuiMouseCursor_ResizeNWSE;
    case 32648: return ImGuiMouseCursor_NotAllowed;
    default: return ImGuiMouseCursor_Arrow;
    }
}
// Over everything else; the pointer is ImGui's (shape from the page).
void DrawLobby(UINT64 now, const ImVec2& display, float scale) {
    ImDrawList* d = ImGui::GetForegroundDrawList();
    const float dim = std::clamp(static_cast<float>(now - g_lobbyOpenedAt) / kLobbyFadeMs, 0.0f, 1.0f);
    d->AddRectFilled(ImVec2(0, 0), display, IM_COL32(4, 6, 12, static_cast<int>(120 * dim)));
    igl::FrameReader::Frame frame{};
    if (g_lobbyReader.Acquire(&frame)) {
        g_lobbyTexW = frame.width; g_lobbyTexH = frame.height;
        if (!g_lobbyHasFrame.exchange(true, std::memory_order_acq_rel)) {
            g_lobbyShownAt = now;
            Trace("INGAME_LOBBY", "shown_ms=%llu|frame=%ux%u", static_cast<unsigned long long>(now - g_lobbyOpenedAt), frame.width, frame.height);
        }
        const float a = std::clamp(static_cast<float>(now - g_lobbyShownAt) / kLobbyFadeMs, 0.0f, 1.0f);
        const ImVec2 p0(static_cast<float>(g_lobbyX), static_cast<float>(g_lobbyY));
        const ImVec2 p1(p0.x + static_cast<float>(g_lobbyW), p0.y + static_cast<float>(g_lobbyH));
        d->AddRectFilled(ImVec2(p0.x + 6 * scale, p0.y + 12 * scale), ImVec2(p1.x - 6 * scale, p1.y + 12 * scale), IM_COL32(0, 0, 0, static_cast<int>(80 * a)), 18 * scale);
        // Premultiplied page drawn with ImGui's straight blend: only the antialiased corner edge comes out a little darker.
        d->AddImage(ImTextureRef(static_cast<ImTextureID>(frame.srv.ptr)), p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, static_cast<int>(255 * a)));
        g_lobbyDrew = true;
        LARGE_INTEGER at{}, freq{}; (void)QueryPerformanceCounter(&at); (void)QueryPerformanceFrequency(&freq);
        if (g_lobbyDrawAt.QuadPart != 0 && freq.QuadPart > 0) {
            const double gap = static_cast<double>(at.QuadPart - g_lobbyDrawAt.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
            g_lobbyGapSumMs += gap; g_lobbyMaxGapMs = std::max(g_lobbyMaxGapMs, gap); if (gap > 25.0) ++g_lobbySlowFrames;
        }
        g_lobbyDrawAt = at; ++g_lobbyDraws;
        if (g_lobbyFirstPage < 0) g_lobbyFirstPage = frame.frames;
        g_lobbyLastPage = frame.frames;
    } else {
        ImFont* font = g_fonts.regular != nullptr ? g_fonts.regular : ImGui::GetFont();
        const float fs = 22 * scale;
        const char* text = T("正在打开联机大厅…");
        const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, text);
        d->AddText(font, fs, ImVec2((display.x - size.x) * 0.5f, (display.y - size.y) * 0.5f), IM_COL32(236, 220, 186, static_cast<int>(255 * dim)), text);
    }
    ImGui::SetMouseCursor(LobbyImGuiCursor());
}

// ---- 出击 screen entry ----
sortie::Watch g_sortieWatch;
sortie::Watch::State g_sortieState{};
UINT64 g_sortieFrame = 0, g_sortieLast = 0;
float g_sortieAppear = 0, g_sortieHover = 0;
bool g_sortieWasLeft = true;   // a button already held never counts as a click
int g_sortieLogs = 0;
bool g_sortieNative = false;   // the gfx slot is on screen (EmoteSortie.h native): the overlay only does hover and click
bool g_sortieWasF1 = true, g_sortieWasF2 = true, g_sortieF1Pressed = false, g_sortieF2Pressed = false;   // held at start: not a press
bool g_sortieNativeOff = false;
void TraceSortieNative(const char* why) {
    const sortie::native::Stats st = sortie::native::GetStats();
    Trace("SORTIE_NATIVE", "why=%s|present=%u|top_calls=%llu|tab_calls=%llu|applies=%llu|found=%llu|missing=%llu|bad=%llu|applied=%u|disabled=%u|fault=0x%08X",
        why, g_sortieNative ? 1U : 0U, static_cast<unsigned long long>(st.topCalls), static_cast<unsigned long long>(st.tabCalls),
        static_cast<unsigned long long>(st.applies), static_cast<unsigned long long>(st.found), static_cast<unsigned long long>(st.missing),
        static_cast<unsigned long long>(st.badObject), st.applied, st.disabled ? 1U : 0U, st.faultCode);
}
// Per presented frame, before anything else in UpdateInput: the watch counts frames even while panels are open.
void UpdateSortie(UINT64 now, bool focused) {
    std::uint64_t counts[sortie::SlotCount]{};
    for (int i = 0; i < sortie::SlotCount; ++i) counts[i] = sortie::Count(i);
    const sortie::Watch::State state = g_sortieWatch.Step(counts, ++g_sortieFrame);
    if (!(state == g_sortieState) && g_sortieLogs < 400) {
        ++g_sortieLogs;
        Trace("SORTIE_WATCH", "targets=%u|top=%u|matching=%u|modal=%u|trusted=%u|visible=%u|tab=%d", state.targets ? 1U : 0U, state.top ? 1U : 0U,
            state.matching ? 1U : 0U, state.modal ? 1U : 0U, state.trusted ? 1U : 0U, state.visible ? 1U : 0U, state.tab);
        TraceSortieNative("watch");
    }
    g_sortieState = state;
    const bool native = sortie::native::Present(now);
    if (native != g_sortieNative && g_sortieLogs < 400) { ++g_sortieLogs; g_sortieNative = native; TraceSortieNative("present"); }
    g_sortieNative = native;
    if (!g_sortieNativeOff && sortie::native::GetStats().disabled) { g_sortieNativeOff = true; TraceSortieNative("fault"); }
    const bool shown = state.visible && g_settings.lobbyKey != 0 && !g_lobbyOpen.load(std::memory_order_relaxed) && !g_panel.IsOpen() &&
        !g_chatInput.IsOpen() && !g_wheel.open;
    const float dt = g_sortieLast ? std::min(0.1f, static_cast<float>(now - g_sortieLast) / 1000.0f) : 0.0f;
    g_sortieLast = now;
    // The gfx slot draws itself: the overlay entry stays at 0 while it is on screen.
    g_sortieAppear = native ? 0.0f : std::clamp(g_sortieAppear + (shown ? dt / 0.18f : -dt / 0.12f), 0.0f, 1.0f);
    bool hot = false;
    if (shown && focused && (native || g_sortieAppear > 0.5f)) {
        POINT p{}; RECT client{};
        hot = GetCursorPos(&p) && ScreenToClient(g_window, &p) && GetClientRect(g_window, &client) &&
            ui::SortieEntryHit(ImVec2(static_cast<float>(client.right), static_cast<float>(client.bottom)), ImVec2(static_cast<float>(p.x), static_cast<float>(p.y)), native);
    }
    g_sortieHot.store(hot, std::memory_order_relaxed);
    // F1 / F2: the slot is the bar's third tab (see g_sortieArmKey). Only with the native slot on screen and a known tab.
    const bool bar = native && shown && focused && state.tab >= 0;
    g_sortieBarTab = bar ? state.tab : -1;
    g_sortieArmKey.store(bar ? (state.tab == 1 ? VK_F2 : VK_F1) : 0U, std::memory_order_relaxed);
    const bool f1 = focused && KeyDown(VK_F1), f2 = focused && KeyDown(VK_F2);
    g_sortieF1Pressed = f1 && !g_sortieWasF1; g_sortieF2Pressed = f2 && !g_sortieWasF2;
    g_sortieWasF1 = f1; g_sortieWasF2 = f2;
    if (const UINT held = g_fKeysUntilUp.load(std::memory_order_relaxed); held != 0)
        g_fKeysUntilUp.store(held & ((f1 ? 1U : 0U) | (f2 ? 2U : 0U)), std::memory_order_relaxed);
    // The dim icon whenever the lobby is on (it lives in the 出击 movie, so it shows exactly with the native tabs); the lit one on
    // hover and while the lobby is open as the bar's tab.
    unsigned want = 0;
    if (g_settings.lobbyKey != 0) want |= sortie::native::kBack;
    if (hot || (g_lobbyOpen.load(std::memory_order_relaxed) && g_lobbyTab >= 0)) want |= sortie::native::kHover;
    if (nri::Latin()) want |= sortie::native::kEnglish;   // the native art has Chinese and English names only
    sortie::native::Want(want);
    g_sortieHover = std::clamp(g_sortieHover + (hot ? dt : -dt) / 0.12f, 0.0f, 1.0f);
    const bool left = focused && KeyDown(VK_LBUTTON);
    const bool click = hot && left && !g_sortieWasLeft;
    g_sortieWasLeft = left;
    if (click) {
        Trace("SORTIE_ENTRY", "click=1|tab=%s|bar_tab=%d|native=%u", state.targets ? "targets" : "top", g_sortieBarTab, native ? 1U : 0U);
        g_sortieHot.store(false, std::memory_order_relaxed);
        OpenLobby(now);
    } else if (bar && (state.tab == 1 ? g_sortieF2Pressed : g_sortieF1Pressed)) {
        const UINT key = state.tab == 1 ? VK_F2 : VK_F1;
        g_fKeysUntilUp.fetch_or(FKeyBit(key), std::memory_order_relaxed);
        Trace("SORTIE_ENTRY", "key=%s|bar_tab=%d", key == VK_F2 ? "F2" : "F1", state.tab);
        OpenLobby(now);
        g_sortieF1Pressed = g_sortieF2Pressed = false;   // the press that opened it must not close it in the same frame
    }
}
void UpdateInput(UINT64 now) noexcept {
    ++g_inputChecks;
    {   // releases let through to the game while one of our screens had the input (input_release_guard.h)
        char line[160];
        if (release_guard::TakeReport(line, sizeof line)) { for (char* c = line; *c; ++c) if (*c == ' ') *c = '|'; Trace("INPUT_RELEASE_PASS", "%s", line); }
    }
    const bool focused = g_window != nullptr && GetForegroundWindow() == g_window;
    g_keyHold.Frame(g_chatInput.IsOpen() || g_panel.IsOpen() || g_lobbyOpen.load(std::memory_order_relaxed),
                    [](int vk) -> SHORT { return KeyDown(vk) ? SHORT(-32768) : SHORT(0); }, now);
    const bool othersTakeKeys = key_capture::Active() && !g_keyHold.Mine();
    static UINT64 fullscreenAt = 0;
    if (now - fullscreenAt >= 500) {
        fullscreenAt = now;
        g_imeFullscreen.store(CoversMonitor(), std::memory_order_relaxed);
        // Render thread only. Monitor coverage also includes borderless windows.
        if (g_swap && !g_focusTrace.Full()) {
            BOOL exclusive = FALSE;
            try {
                if (g_swap->GetFullscreenState(&exclusive, nullptr) == S_OK)
                    g_focusTrace.Fullscreen(GetTickCount64(), exclusive != FALSE);
            } catch (...) {}
        }
    }
    // g_gameDown: forgotten once the key has been up for 300 ms (its release events are through by then).
    static UINT64 upSince[256]{};
    for (UINT word = 0; word < 4; ++word) {
        for (std::uint64_t bits = g_gameDown[word].load(std::memory_order_relaxed); bits != 0; bits &= bits - 1) {
            const UINT key = word * 64 + static_cast<UINT>(std::countr_zero(bits));
            if (KeyDown(static_cast<int>(key))) upSince[key] = 0;
            else if (upSince[key] == 0) upSince[key] = now;
            else if (now - upSince[key] >= 300) { g_gameDown[word].fetch_and(~(1ULL << (key & 63)), std::memory_order_relaxed); upSince[key] = 0; }
        }
    }
    UpdateSortie(now, focused);
    const bool enterPressed = g_enterPressed.exchange(false, std::memory_order_relaxed);
    if (g_escUntilUp.load(std::memory_order_relaxed) && !KeyDown(VK_ESCAPE)) g_escUntilUp.store(false, std::memory_order_relaxed);
    if (g_enterUntilUp.load(std::memory_order_relaxed) && !KeyDown(VK_RETURN)) g_enterUntilUp.store(false, std::memory_order_relaxed);
    PumpLobby(now, focused);
    const bool lobbyKey = focused && g_settings.lobbyKey != 0 && KeyDown(g_settings.lobbyKey);
    const bool lobbyPressed = lobbyKey && !g_wasLobbyKey && !othersTakeKeys;
    g_wasLobbyKey = lobbyKey;
    if (g_lobbyOpen.load(std::memory_order_relaxed)) {
        // The page takes all input; leaving the game window closes it (as the settings panel).
        PollPads(now);
        for (auto& p : g_pads) p.Suspend();
        if (!focused || g_inputFocusLost.exchange(false, std::memory_order_acq_rel)) { TraceForeground("lobby"); CloseLobby(now, focused, "left_game"); }
        else if (lobbyPressed) CloseLobby(now, focused, "key");
        else if (g_lobbyTab >= 0 && (g_sortieF1Pressed || g_sortieF2Pressed)) {
            // F2 -> 目标, F1 -> 匹配设定. The passing key already went to the game (one native step); the other stays ours until released.
            const UINT key = g_sortieF2Pressed ? VK_F2 : VK_F1;
            if (key != g_sortiePassKey.load(std::memory_order_relaxed)) g_fKeysUntilUp.fetch_or(FKeyBit(key), std::memory_order_relaxed);
            CloseLobby(now, focused, key == VK_F2 ? "tab_f2" : "tab_f1");
        }
        else if (g_lobbyEscape.exchange(false, std::memory_order_acq_rel)) CloseLobby(now, focused, "esc");
        else if (!g_lobbyHasFrame.load(std::memory_order_acquire) && now - g_lobbyOpenedAt > kLobbyFirstFrameMs) {
            g_renderer.Toast(T("启动器没有响应，联机大厅先关了"), now, true);
            CloseLobby(now, focused, "no_frame");
        } else LobbyMouse(now);
        return;
    }
    if (g_chatInput.IsOpen()) {
        // The box takes the keyboard (pads still reach the game); leaving the game cancels it.
        PollPads(now);
        for (auto& p : g_pads) p.Suspend();
        g_inputFocusLost.store(false, std::memory_order_release);
        if (LeftGame()) { TraceForeground("chat"); CloseChat(now, focused, "left_game"); }
        else if (focused && !g_capture.load(std::memory_order_acquire)) { SetCaptureMode(true, true, false); ConfineToWindow(); } // focus came back (an IME window)
        return;
    }
    if (g_panel.IsOpen()) {
        // The panel takes all input; leaving the game window closes it.
        PollPads(now);
        for (auto& p : g_pads) p.Suspend();
        if (!focused || g_inputFocusLost.exchange(false, std::memory_order_acq_rel)) ClosePanel(now, focused);
        return;
    }
    const bool capture = g_capture.load(std::memory_order_acquire);
    input::WheelInputs in;
    in.focused = focused && !g_inputFocusLost.exchange(false, std::memory_order_acq_rel);
    ReloadIfChanged(now);
    const bool keyHeld = focused && !othersTakeKeys && KeyDown(g_settings.wheelKey) && (g_settings.wheelModifier == 0 || KeyDown(g_settings.wheelModifier));
    // Gamepad: any connected pad whose combo is held opens the wheel.
    PollPads(now);
    config::PadOutput pad{};
    bool padTimedOut = false;
    for (DWORD i = 0; i < kPadSlots; ++i) {
        if (!focused) { g_pads[i].Suspend(); continue; } // nothing hidden while the game is in the background
        const auto o = g_pads[i].Update(g_padStates[i], now, g_wheel.open);
        if (o.held && !pad.held) pad = o;
        if (o.timedOut) {
            padTimedOut = true;
            Trace("GAMEPAD_STUCK", "slot=%lu|source=%s|buttons=0x%X|held_ms=%llu", i, i == kSteamSlot ? "steam_input" : "xinput", g_padStates[i].buttons, static_cast<unsigned long long>(config::PadTracker::MaxOpenMs));
        }
    }
    if (padTimedOut) pad.cancel = true;
    if (!g_wheel.open) g_padOpened = pad.held && !keyHeld;
    in.held = keyHeld || pad.held;
    in.escape = focused && capture && (KeyDown(VK_ESCAPE) || pad.cancel);
    // Enter while the wheel is open: close it and type a line for the party.
    const bool enter = focused && KeyDown(VK_RETURN);
    const bool chatKey = capture && g_wheel.open && enter && !g_wasEnter;
    g_wasEnter = enter;
    if (chatKey) in.escape = true;
    const bool left = focused && KeyDown(VK_LBUTTON), right = focused && KeyDown(VK_RBUTTON);
    const bool q = focused && g_settings.prevPageKey && KeyDown(g_settings.prevPageKey), e = focused && g_settings.nextPageKey && KeyDown(g_settings.nextPageKey);
    in.leftClick = capture && left && !g_wasLeft; in.rightClick = capture && right && !g_wasRight;
    g_wasLeft = left; g_wasRight = right;
    MouseAccumulator mouse;
    AcquireSRWLockExclusive(&g_inputLock); mouse = g_mouse; g_mouse.dx = g_mouse.dy = 0; g_mouse.rawWheel = g_mouse.messageWheel = 0; ReleaseSRWLockExclusive(&g_inputLock);
    if (capture) {
        // Prefer raw counts; fall back to cursor motion re-centred every frame.
        POINT cursor{}, center{};
        const bool cursorOk = GetCursorPos(&cursor) && ClientCenter(center);
        if (mouse.rawSeen) { in.dx = mouse.dx * g_settings.sensitivity; in.dy = mouse.dy * g_settings.sensitivity; }
        else if (cursorOk) {
            RECT client{}; GetClientRect(g_window, &client);
            const float unit = 1080.0f / std::max(1.0f, static_cast<float>(client.bottom - client.top));
            in.dx = static_cast<float>(cursor.x - center.x) * unit; in.dy = static_cast<float>(cursor.y - center.y) * unit;
        }
        if (cursorOk && (cursor.x != center.x || cursor.y != center.y)) (void)MoveCursor(center.x, center.y);
        const int wheel = mouse.rawSeen ? mouse.rawWheel : mouse.messageWheel;
        in.scroll = wheel > 0 ? 1 : wheel < 0 ? -1 : 0;
        const char* source = in.scroll ? "scroll" : nullptr;
        if (q && !g_wasQ) { in.scroll = -1; source = "key"; }
        if (e && !g_wasE) { in.scroll = 1; source = "key"; }
        if (pad.page) { in.scroll = pad.page; source = "pad"; }
        if (pad.send) in.leftClick = true;
        if (pad.aim) {
            // Right stick points straight at a slot.
            in.dx = pad.ax * input::PointerRadius - g_wheel.px; in.dy = pad.ay * input::PointerRadius - g_wheel.py;
        }
        if (source && g_wheel.open) Trace("WHEEL_PAGE", "from=%d|step=%d|pages=%zu|source=%s", g_wheel.page, in.scroll, g_pages.size(), source);
    }
    g_wasQ = q; g_wasE = e;
    RefreshPages();
    in.pageCount = std::max(1, static_cast<int>(g_pages.size()));
    in.validMask = g_pages.empty() ? 0 : g_pages[static_cast<std::size_t>(std::clamp(g_wheel.page, 0, in.pageCount - 1))].Mask();
    // The last tab opens the settings tool on a click (or A); releasing just closes.
    const bool settingsClick = g_wheel.open && in.leftClick && !g_pages.empty() &&
        g_pages[static_cast<std::size_t>(std::clamp(g_wheel.page, 0, in.pageCount - 1))].settings;
    const auto step = g_wheel.Update(in);
    if (step.opened) { SetCaptureMode(true); Trace("WHEEL_OPEN", "device=%s|pages=%zu", g_padOpened ? "gamepad" : "keyboard", g_pages.size()); }
    if (step.closed || !focused) SetCaptureMode(false, focused);
    if (settingsClick && step.closed && focused) OpenPanel(now);
    if (chatKey && step.closed && focused) OpenChat(now);
    else if (enterPressed && focused && !othersTakeKeys && !g_wheel.open && !step.closed) {
        const UINT64 age = now - g_cameraMouseAt.load(std::memory_order_relaxed);
        Trace("CHAT_ENTER", "opened=%u|camera_ms=%llu", age < kCameraMouseMs ? 1U : 0U, static_cast<unsigned long long>(age));
        if (age < kCameraMouseMs) OpenChat(now);
    }
    if (step.sendSlot >= 0) Submit(step.sendPage, step.sendSlot, now);
    if (lobbyPressed && focused && !g_wheel.open && !step.closed) OpenLobby(now);
    const bool diagnostics = g_settings.diagnosticsHotkey && focused && KeyDown(g_settings.diagnosticsKey);
    if (diagnostics && !g_wasDiagnostics) g_settings.diagnostics = !g_settings.diagnostics;
    g_wasDiagnostics = diagnostics;
}

// ---- Anchors -------------------------------------------------------------------
struct AnchorDebug { std::uint64_t id = 0; const char* source = "none"; float x = 0, y = 0, depth = 0; };
std::array<AnchorDebug, 16> g_anchorDebug{};
UINT64 g_nextAnchorLog = 0;
void BuildMembers(const Snapshot& snapshot, const ImVec2& display, std::vector<ui::Member>& out, UINT64 now) {
    out.clear();
    projection::Camera camera;
    const bool cameraOk = projection::ReadCamera(camera);
    for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i) if (snapshot.members[i].local) {
        float p[3]{};
        if (cameraOk && projection::ReadActorPosition(snapshot.members[i].actor, snapshot.members[i].handle, p)) projection::Orient(camera, p);
    }
    const bool mirror = g_settings.mirror >= 0 ? g_settings.mirror == 1 : g_mirror == 1;
    int hudSlot = 0;
    for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i) {
        const Member& source = snapshot.members[i];
        ui::Member m; m.id = source.id; m.local = source.local; m.name = source.name; m.hudSlot = source.local ? -1 : hudSlot++;
        AnchorDebug& debug = g_anchorDebug[i]; debug = {}; debug.id = source.id;
        float p[3]{};
        if (projection::ReadActorPosition(source.actor, source.handle, p)) {
            const float head[3] = {p[0], p[1] + g_settings.headHeight, p[2]};
            const projection::Screen s = cameraOk ? projection::Project(camera, head, display.x, display.y, mirror) : projection::Screen{};
            float tx = 0, ty = 0;
            const bool tag = !source.local && projection::ReadTag(source.handle, tx, ty);
            if (tag && cameraOk && g_settings.mirror < 0 && g_mirror < 0) {
                // Calibrate the camera's right-axis sign once against the native name tag.
                const auto plain = projection::Project(camera, head, display.x, display.y, false);
                const auto flipped = projection::Project(camera, head, display.x, display.y, true);
                if (plain.inFront) {
                    const float e0 = std::fabs(plain.x - tx * display.x), e1 = std::fabs(flipped.x - tx * display.x);
                    if (std::min(e0, e1) < display.x * 0.08f && std::max(e0, e1) > 2 * std::min(e0, e1) + 8) {
                        const int vote = e1 < e0 ? 1 : 0;
                        if (++g_mirrorVotes[vote] >= 12 && g_mirrorVotes[1 - vote] * 4 < g_mirrorVotes[vote]) {
                            g_mirror = vote;
                            Trace("PROJECTION_CALIBRATED", "mirror=%d|votes=%d/%d|err_plain=%.1f|err_mirror=%.1f", vote, g_mirrorVotes[1], g_mirrorVotes[0], e0, e1);
                        }
                    }
                }
            }
            const float dx = p[0] - camera.position[0], dy = p[1] - camera.position[1], dz = p[2] - camera.position[2];
            m.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float margin = display.y * 0.04f;
            if (tag) {
                // The native name tag sits over the teammate; the bubble goes just above it.
                m.headVisible = true; m.headX = tx * display.x; m.headY = ty * display.y - display.y * 0.012f;
                debug.source = "tag"; debug.x = m.headX; debug.y = m.headY; debug.depth = s.depth;
            } else if (cameraOk && s.inFront && m.distance <= g_settings.maxHeadDistance &&
                       s.x >= -margin && s.x <= display.x + margin && s.y >= -margin && s.y <= display.y + margin) {
                m.headVisible = true; m.headX = s.x; m.headY = s.y;
                debug.source = "projection"; debug.x = s.x; debug.y = s.y; debug.depth = s.depth;
            } else { debug.source = cameraOk ? "hud_offscreen" : "hud_no_camera"; debug.x = s.x; debug.y = s.y; debug.depth = s.depth; }
        } else debug.source = "hud_no_actor";
        out.push_back(std::move(m));
    }
    if (now >= g_nextAnchorLog && snapshot.memberCount) {
        g_nextAnchorLog = now + 5000;
        for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i)
            Trace("ANCHOR", "peer=%llu|local=%u|source=%s|x=%.0f|y=%.0f|depth=%.1f|camera=%u|mirror=%d|display=%.0fx%.0f", g_anchorDebug[i].id, snapshot.members[i].local ? 1U : 0U,
                g_anchorDebug[i].source, g_anchorDebug[i].x, g_anchorDebug[i].y, g_anchorDebug[i].depth, cameraOk ? 1U : 0U, g_settings.mirror >= 0 ? g_settings.mirror : g_mirror, display.x, display.y);
    }
}

// ---- Popups ----------------------------------------------------------------------
ui::StickerRef LookupSticker(const Hash& hash, UINT64 now) {
    ui::StickerRef ref = g_cache.Get(hash, now);
    if (ref.state == ui::StickerState::Missing) {
        float progress = 0;
        const int status = StickerTransfer(hash, progress);
        if (status == 1 || status == 2) { ref.state = ui::StickerState::Loading; ref.progress = progress; }
        else if (status == 3) ref.state = ui::StickerState::Failed;
    }
    return ref;
}
// Remote stickers may still be downloading when the event arrives: the bubble
// waits (showing progress) and then plays for the full duration once ready.
void MergePopups(const Snapshot& snapshot, UINT64 now, std::vector<ui::Popup>& out) {
    for (UINT i = 0; i < std::min(snapshot.popupCount, 16U); ++i) {
        const Popup& source = snapshot.popups[i];
        auto it = std::find_if(g_live.begin(), g_live.end(), [&](const LivePopup& p) { return p.popup.memberId == source.member.id; });
        if (it != g_live.end() && (it->popup.serial == source.serial || it->popup.receivedAtMs > source.receivedAt)) continue;
        LivePopup live; live.member = source.member; live.durationMs = source.choice.durationMs;
        live.popup.memberId = source.member.id; live.popup.serial = source.serial; live.popup.gesture = source.choice.gesture;
        live.popup.hasSticker = protocol::HasSticker(source.choice.sticker); live.popup.sticker = source.choice.sticker;
        live.popup.receivedAtMs = source.receivedAt; live.popup.expiresAtMs = source.expiresAt; live.popup.remote = source.remote;
        if (it != g_live.end()) *it = live; else g_live.push_back(live);
    }
    if (snapshot.rosterReady) g_offline.clear();
    for (auto& live : g_offline) {
        auto it = std::find_if(g_live.begin(), g_live.end(), [&](const LivePopup& p) { return p.popup.memberId == live.popup.memberId; });
        if (it != g_live.end()) *it = live; else g_live.push_back(live);
    }
    g_offline.clear();
    for (auto& live : g_live) {
        if (!live.popup.hasSticker || live.readySeen) continue;
        const auto state = LookupSticker(live.popup.sticker, now).state;
        if (state == ui::StickerState::Ready) { live.readySeen = true; live.popup.expiresAtMs = std::max(live.popup.expiresAtMs, now + live.durationMs); }
        else if (state != ui::StickerState::Failed) live.popup.expiresAtMs = std::max(live.popup.expiresAtMs, std::min(now + 400, live.popup.receivedAtMs + 15000));
    }
    // Members that left the party lose their bubble immediately.
    g_live.erase(std::remove_if(g_live.begin(), g_live.end(), [&](const LivePopup& p) {
        if (now > p.popup.expiresAtMs + 500) return true;
        if (p.member.local && p.member.id == 1) return false; // offline local popup
        for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i) if (snapshot.members[i].id == p.popup.memberId) return false;
        return true;
    }), g_live.end());
    out.clear();
    for (const auto& live : g_live) out.push_back(live.popup);
}

// New chat lines go to the log and pop a bubble over the sender (or at the
// party list). Own lines are re-read for a few seconds: delivery results arrive later.
void PullChat(const Snapshot& snapshot, UINT64 now) {
    const std::uint64_t newest = ChatSerial();
    const bool pending = now < g_chatPendingUntil;
    if (newest == g_chatSeen && !pending) return;
    std::uint64_t after = g_chatSeen;
    if (pending) for (const auto& line : g_chatLines) if (line.local && !line.system && line.serial && now < line.atMs + chat::LifetimeMs + 600) after = std::min(after, line.serial - 1);
    static std::array<chat::Line, chat::LineCount> lines{};
    const std::size_t count = ChatLines(after, lines.data(), lines.size());
    std::uint64_t localId = 1;
    for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i) if (snapshot.members[i].local) localId = snapshot.members[i].id;
    for (std::size_t i = 0; i < count; ++i) {
        const chat::Line& source = lines[i];
        if (source.serial <= g_chatSeen) {
            for (auto& line : g_chatLines) if (line.serial == source.serial) line.missed = source.failed;
            continue;
        }
        g_chatSeen = source.serial;
        if (!source.local && mute::Hides(source.member, mute::Chat)) continue; // 屏蔽发言 (the sender still got the ACK)
        ui::ChatLine line; line.serial = source.serial; line.atMs = source.at; line.local = source.local;
        line.memberId = source.local ? localId : source.member; line.name = source.name; line.text = ui::ShowPhrase(std::string(source.text, source.length)); line.missed = source.failed;
        g_chatLines.push_back(line);
        LivePopup live; live.popup.memberId = line.memberId; live.popup.serial = (1ULL << 63) | source.serial; live.popup.text = line.text;
        live.popup.receivedAtMs = source.at;
        live.popup.expiresAtMs = source.at + ui::ChatBubbleMs(chat::Codepoints(source.text, source.length), g_settings.durationMs);
        live.popup.remote = !source.local; live.durationMs = static_cast<std::uint32_t>(live.popup.expiresAtMs - source.at); live.readySeen = true;
        live.member.id = line.memberId; live.member.local = source.local;
        auto it = std::find_if(g_live.begin(), g_live.end(), [&](const LivePopup& p) { return p.popup.memberId == live.popup.memberId; });
        if (it != g_live.end()) *it = live; else g_live.push_back(live);
    }
    if (g_chatLines.size() > chat::LineCount) g_chatLines.erase(g_chatLines.begin(), g_chatLines.end() - static_cast<std::ptrdiff_t>(chat::LineCount));
}
// A new mute also takes that person's lines and bubbles already on screen (render thread).
void PurgeMuted() noexcept {
    g_chatLines.erase(std::remove_if(g_chatLines.begin(), g_chatLines.end(), [](const ui::ChatLine& l) { return !l.local && !l.system && mute::Hides(l.memberId, mute::Chat); }), g_chatLines.end());
    g_live.erase(std::remove_if(g_live.begin(), g_live.end(), [](const LivePopup& p) {
        if (!p.popup.remote) return false;
        const bool chatBubble = (p.popup.serial >> 63) != 0;
        return mute::Hides(p.popup.memberId, chatBubble ? mute::Chat : mute::Emote);
    }), g_live.end());
}
static_assert(ui::MuteChat == mute::Chat && ui::MuteEmote == mute::Emote);
std::uint8_t MuteFlagsOf(std::uint64_t id) { return mute::Flags(id); }
// 指着屏蔽: a choice in the pointer menu, saved like the 屏蔽队友 page (only real Steam IDs reach the file).
void ApplyPointMute(const ui::MuteChange& change, UINT64 now) {
    auto list = mute::With(mute::Snapshot(), change.memberId, change.flags, change.name);
    mute::Replace(list);
    const bool real = mute::SteamPerson(change.memberId);
    bool saved = false;
    if (real) {
        const std::wstring path = g_directory + L"\\" + mute::FileName;
        saved = mute::Save(path, list);
        if (saved) g_watchMutes = config::WriteStamp(path);
        else g_renderer.Toast(T("保存失败：文件夹没有写入权限"), now, true);
    }
    PurgeMuted();
    Trace("POINT_MUTE", "id=%llu|flags=%u|steam=%u|saved=%u", static_cast<unsigned long long>(change.memberId), static_cast<unsigned>(change.flags), real ? 1U : 0U, saved ? 1U : 0U);
}

// ---- Descriptors / renderer lifetime ---------------------------------------------
void AllocateDescriptor(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu) noexcept { (void)g_pool.Allocate(cpu, gpu, true); }
void FreeDescriptor(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE) noexcept { g_pool.Free(cpu); }

bool SameDevice(IUnknown* left, IUnknown* right) noexcept {
    if (left == nullptr || right == nullptr) return false;
    IUnknown* a = nullptr;
    IUnknown* b = nullptr;
    const bool okay = SUCCEEDED(left->QueryInterface(IID_PPV_ARGS(&a))) &&
        SUCCEEDED(right->QueryInterface(IID_PPV_ARGS(&b))) && a == b;
    Release(a);
    Release(b);
    return okay;
}
// Existing telemetry's bounded DXGI queue-association guard. No game offsets.
// Runs only during renderer initialization (not per frame).
bool ReferencesQueue(IDXGISwapChain3* swap, ID3D12CommandQueue* queue) noexcept {
    IUnknown* identity = nullptr;
    (void)queue->QueryInterface(IID_PPV_ARGS(&identity));
    const auto base = reinterpret_cast<std::uintptr_t>(swap);
    bool found = false;
    for (SIZE_T offset = 0; offset < 512 * sizeof(void*); offset += sizeof(void*)) {
        MEMORY_BASIC_INFORMATION info{};
        const auto address = base + offset;
        if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &info, sizeof(info)) != sizeof(info) ||
            info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 ||
            reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize < address + sizeof(void*)) break;
        const DWORD protection = info.Protect & 0xff;
        if (protection != PAGE_READONLY && protection != PAGE_READWRITE && protection != PAGE_WRITECOPY &&
            protection != PAGE_EXECUTE_READ && protection != PAGE_EXECUTE_READWRITE && protection != PAGE_EXECUTE_WRITECOPY) break;
        const void* candidate = nullptr;
        memcpy(&candidate, reinterpret_cast<LPCVOID>(address), sizeof(candidate));
        if (candidate == queue || (identity != nullptr && candidate == identity)) { found = true; break; }
    }
    Release(identity);
    return found;
}

bool WaitIdle() noexcept {
    if (g_queue == nullptr || g_fence == nullptr || g_device == nullptr) return true;
    if (FAILED(g_device->GetDeviceRemovedReason())) return true;
    const UINT64 value = ++g_fenceValue;
    if (FAILED(g_queue->Signal(g_fence, value))) return false;
    if (g_fence->GetCompletedValue() >= value) return true;
    if (g_fenceEvent == nullptr || FAILED(g_fence->SetEventOnCompletion(value, g_fenceEvent))) return false;
    return WaitForSingleObject(g_fenceEvent, 2000) == WAIT_OBJECT_0;
}
void ReleaseRender() noexcept {
    // Caller has already established GPU idle (or device removal).
    SetCaptureMode(false, g_window != nullptr && GetForegroundWindow() == g_window);
    g_inputFocusLost.store(true,std::memory_order_release);
    if (g_context != nullptr) ImGui::SetCurrentContext(g_context);
    if (g_dx12) { ImGui_ImplDX12_Shutdown(); g_dx12 = false; }
    g_cache.Detach();
    for (auto& frame : g_frames) {
        Release(frame.target);
        frame = {};
    }
    for (auto& slot : g_ring) { Release(slot.allocator); slot = {}; }
    Release(g_list);
    Release(g_rtvHeap);
    if (g_lobbyOpen.load(std::memory_order_acquire)) {
        LobbyClient().Close();
        g_lobbyOpen.store(false, std::memory_order_release);
        g_lobbyHasFrame.store(false, std::memory_order_release);
        WantIme(false);
        Trace("INGAME_LOBBY", "open=0|reason=renderer_reset");
    }
    if (g_lobbyAttached) { g_lobbyReader.Detach(); g_lobbyAttached = false; }
    g_lobbyDrew = false;
    g_pool.Destroy();
    Release(g_fence);
    Release(g_swap);
    Release(g_device);
    Release(g_queue);
    if (g_fenceEvent != nullptr) CloseHandle(g_fenceEvent);
    g_fenceEvent = nullptr;
    g_frameCount = 0;
    g_fenceValue = 0;
    g_submissions = 0;
    g_draws = 0;
    g_drawFences.fill(0);
    g_prewarmDone = false;
    g_ready = false;
    g_rendererReady.store(false,std::memory_order_release);
    g_needQueue.store(true, std::memory_order_release);
}

void RememberQueue(ID3D12CommandQueue* queue) noexcept {
    if(queue==nullptr||queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT)return;
    ID3D12CommandQueue* evicted=nullptr;
    AcquireSRWLockExclusive(&g_queueLock);
    QueueCandidate* target=nullptr;
    for(auto& entry:g_queueCandidates)if(entry.queue==queue){target=&entry;break;}
    if(target==nullptr)for(auto& entry:g_queueCandidates)if(entry.queue==nullptr){target=&entry;break;}
    if(target==nullptr)target=&*std::min_element(g_queueCandidates.begin(),g_queueCandidates.end(),[](const auto& a,const auto& b){return a.seen<b.seen;});
    if(target->queue!=queue){queue->AddRef();evicted=target->queue;target->queue=queue;}
    target->seen=GetTickCount64();
    ReleaseSRWLockExclusive(&g_queueLock);
    Release(evicted);
}
ID3D12CommandQueue* AcquireAssociatedQueue(IDXGISwapChain3* swap,ID3D12Device* device) noexcept {
    std::array<ID3D12CommandQueue*,16> candidates{};
    AcquireSRWLockShared(&g_queueLock);
    for(std::size_t i=0;i<candidates.size();++i){candidates[i]=g_queueCandidates[i].queue;if(candidates[i])candidates[i]->AddRef();}
    ReleaseSRWLockShared(&g_queueLock);
    ID3D12CommandQueue* selected=nullptr;
    for(auto*& candidate:candidates){
        if(candidate==nullptr)continue;
        ID3D12Device* owner=nullptr;
        const bool matches=selected==nullptr&&SUCCEEDED(candidate->GetDevice(IID_PPV_ARGS(&owner)))&&SameDevice(device,owner)&&ReferencesQueue(swap,candidate);
        Release(owner);
        if(matches){selected=candidate;candidate=nullptr;}
        Release(candidate);
    }
    return selected;
}
bool InitWait(const char* reason) noexcept {
    static UINT64 next=0;
    const char* previous=g_initReason.exchange(reason,std::memory_order_acq_rel);
    const UINT64 now=GetTickCount64();
    if(std::strcmp(previous,reason)!=0||now>=next){next=now+5000;Trace("OVERLAY_INIT_WAIT","reason=%s|present=%llu|present1=%llu|execute=%llu|attempts=%llu",reason,g_presentCalls.load(),g_present1Calls.load(),g_executeCalls.load(),g_initAttempts.load());}
    return false;
}
std::string FontPath(const wchar_t* file) {
    wchar_t windows[MAX_PATH]{};
    (void)GetWindowsDirectoryW(windows, MAX_PATH);
    const std::wstring wide = std::wstring(windows) + L"\\Fonts\\" + file;
    char path[MAX_PATH * 3]{};
    (void)WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, path, static_cast<int>(sizeof(path)), nullptr, nullptr);
    return path;
}
bool InitializeRender(IDXGISwapChain* swap) {
    ++g_initAttempts;
    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swap->QueryInterface(IID_PPV_ARGS(&g_swap))) ||
        FAILED(g_swap->GetDevice(IID_PPV_ARGS(&g_device))) ||
        FAILED(g_swap->GetDesc(&desc)) || desc.BufferCount == 0 || desc.BufferCount > kMaxFrames) {
        ReleaseRender();
        return InitWait("swapchain_query_or_buffer_count");
    }
    g_queue=AcquireAssociatedQueue(g_swap,g_device);
    if(g_queue==nullptr){ReleaseRender();return InitWait("matching_direct_queue");}
    if(g_probeQueue!=nullptr&&g_probeQueue!=g_queue)Trace("OVERLAY_PROBE_QUEUE","renderer_queue_differs=1|probe=%p|renderer=%p",static_cast<void*>(g_probeQueue),static_cast<void*>(g_queue));
    g_frameCount = desc.BufferCount;
    D3D12_DESCRIPTOR_HEAP_DESC rtv{};
    rtv.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtv.NumDescriptors = g_frameCount;
    if (!g_pool.Create(g_device, kDescriptorCount, kImGuiDescriptors) ||
        FAILED(g_device->CreateDescriptorHeap(&rtv, IID_PPV_ARGS(&g_rtvHeap))) ||
        FAILED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence))) ||
        (g_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr)) == nullptr) {
        ReleaseRender();
        return InitWait("descriptor_heap_or_fence");
    }
    const UINT rtvSize = g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    auto handle = g_rtvHeap->GetCPUDescriptorHandleForHeapStart();
    DXGI_FORMAT format = desc.BufferDesc.Format;
    for (auto& slot : g_ring) {
        if (FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator)))) {
            ReleaseRender();
            return InitWait("backbuffer_or_allocator");
        }
    }
    for (UINT i = 0; i < g_frameCount; ++i) {
        if (FAILED(g_swap->GetBuffer(i, IID_PPV_ARGS(&g_frames[i].target)))) {
            ReleaseRender();
            return InitWait("backbuffer_or_allocator");
        }
        if (format == DXGI_FORMAT_UNKNOWN) format = g_frames[i].target->GetDesc().Format;
        g_device->CreateRenderTargetView(g_frames[i].target, nullptr, handle);
        g_frames[i].rtv = handle;
        handle.ptr += rtvSize;
    }
    if (FAILED(g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
            g_ring[0].allocator, nullptr, IID_PPV_ARGS(&g_list))) || FAILED(g_list->Close())) {
        ReleaseRender();
        return InitWait("command_list");
    }
    g_cache.Attach(g_device, g_pool.Callbacks());
    if (g_context == nullptr) {
        IMGUI_CHECKVERSION();
        g_context = ImGui::CreateContext();
        if (g_context == nullptr) { if (WaitIdle()) ReleaseRender(); return InitWait("imgui_context"); }
        ImGui::SetCurrentContext(g_context);
        ImGui::StyleColorsDark();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse;
        g_fonts.regular = io.Fonts->AddFontFromFileTTF(FontPath(L"msyh.ttc").c_str(), 20.0f);   // first font: ImGui's default
        g_fonts.bold = io.Fonts->AddFontFromFileTTF(FontPath(L"msyhbd.ttc").c_str(), 20.0f);
        // Windows without Microsoft YaHei: Segoe UI still covers the English UI.
        if (g_fonts.regular == nullptr) g_fonts.regular = io.Fonts->AddFontFromFileTTF(FontPath(L"segoeui.ttf").c_str(), 20.0f);
        if (g_fonts.bold == nullptr && g_fonts.regular != nullptr) g_fonts.bold = io.Fonts->AddFontFromFileTTF(FontPath(L"segoeuib.ttf").c_str(), 20.0f);
        if (g_fonts.regular == nullptr) g_fonts.regular = io.Fonts->AddFontDefault();
        if (g_fonts.bold == nullptr) g_fonts.bold = g_fonts.regular;
        {   // The 出击 entry's name, in the serif the native bar uses (embedded subset, Noto Serif SC).
            ImFontConfig serif; serif.FontDataOwnedByAtlas = false;
            g_fonts.serif = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(kSerifFont), static_cast<int>(kSerifFontSize), 20.0f, &serif);
        }
        g_renderer.SetFonts(g_fonts);
        g_panel.SetFonts(g_fonts);
        g_chatInput.SetFonts(g_fonts);
        ImGuiStyle& style = ImGui::GetStyle();
        style.WindowRounding = 12; style.WindowBorderSize = 1;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.065f, 0.085f, 0.92f);
        style.Colors[ImGuiCol_Border] = ImVec4(0.84f, 0.72f, 0.47f, 0.45f);
        style.Colors[ImGuiCol_Separator] = ImVec4(0.84f, 0.72f, 0.47f, 0.25f);
    }
    ImGui::SetCurrentContext(g_context);
    if (!g_win32 || g_window != desc.OutputWindow) {
        if (g_win32) { ImGui_ImplWin32_Shutdown(); g_win32 = false; }
        if (!Subclass(desc.OutputWindow) || !ImGui_ImplWin32_Init(desc.OutputWindow)) {
            if (WaitIdle()) ReleaseRender();
            return InitWait("window_subclass_or_win32_backend");
        }
        g_win32 = true;
        ImGui::GetPlatformIO().Platform_SetImeDataFn = PanelImeData;
    }
    ImGui_ImplDX12_InitInfo info{};
    info.Device = g_device;
    info.CommandQueue = g_queue;
    info.NumFramesInFlight = static_cast<int>(kRing);
    info.RTVFormat = format;
    info.SrvDescriptorHeap = g_pool.Heap();
    info.SrvDescriptorAllocFn = AllocateDescriptor;
    info.SrvDescriptorFreeFn = FreeDescriptor;
    if (!ImGui_ImplDX12_Init(&info)) { if (WaitIdle()) ReleaseRender(); return InitWait("dx12_backend"); }
    g_dx12 = true;
    LobbyAttach();
    g_ready = true;
    g_rendererReady.store(true,std::memory_order_release);
    g_initReason.store("ready",std::memory_order_release);
    g_needQueue.store(false, std::memory_order_release);
    Trace("OVERLAY_READY", "buffers=%u|ring=%u|format=%u|queue_association=1|idle_skip=1|descriptors=%u", g_frameCount, kRing, static_cast<UINT>(format), kDescriptorCount);
    return true;
}

void KeyLabel(int key, char* output, size_t size) noexcept {
    if (key == VK_TAB) (void)strcpy_s(output,size,"Tab");
    else if (key >= VK_F1 && key <= VK_F24) (void)sprintf_s(output, size, "F%d", key - VK_F1 + 1);
    else if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z')) (void)sprintf_s(output, size, "%c", key);
    else (void)sprintf_s(output, size, "VK 0x%02X", key);
}
void DrawDiagnostics(const Snapshot& snapshot, float scale) {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 470 * scale, 24 * scale), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(446 * scale, 0), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * scale, 13 * scale));
    ImGui::PushFont(g_fonts.regular, 17 * scale);
    ImGui::Begin("EmoteSyncDiagnostics", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoInputs |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    const ImVec4 gold(0.92f, 0.78f, 0.5f, 1), muted(0.66f, 0.64f, 0.6f, 1);
    ImGui::PushFont(g_fonts.bold, 19 * scale); ImGui::TextColored(gold, T("表情轮盘 测试版 v6")); ImGui::PopFont();
    ImGui::Text(T("同步 %s  ·  队伍 %s  ·  动作 %s"), snapshot.transportReady ? T("就绪") : T("等待"), snapshot.rosterReady ? T("就绪") : T("等待"), snapshot.gestureReady ? T("就绪") : T("等待"));
    ImGui::Text(T("队伍 %u  ·  已连接 %u  ·  兼容 %u"), snapshot.memberCount, snapshot.connectedPeers, snapshot.compatiblePeers);
    ImGui::Text(T("TX %llu  RX %llu  ACK %llu  拒绝 %llu"), snapshot.tx, snapshot.rx, snapshot.acks, snapshot.rejected);
    const auto counts = library::Count();
    const auto gpuStats = g_cache.Snapshot();
    ImGui::Text(T("表情 内置 %u · 自定义 %u · 收到 %u · 失败 %u"), counts.builtin, counts.custom, counts.received, counts.failed);
    ImGui::Text(T("传输 接收中 %llu · 发送中 %llu · 完成 %llu · 失败 %llu"), snapshot.transferIncoming, snapshot.transferStreams, snapshot.transferCompleted, snapshot.transferFailed);
    ImGui::Text(T("聊天 发出 %llu · 收到 %llu · 确认 %llu · 未送达 %llu · 拒绝 %llu"), snapshot.chatSent, snapshot.chatReceived, snapshot.chatAcks, snapshot.chatExpired, snapshot.chatRejected);
    ImGui::Text(T("显存 %u 张 %.1f MB · 描述符 %u/%u · 跳帧 %llu"), gpuStats.textures, gpuStats.bytes / 1048576.0, g_pool.Used(), g_pool.Capacity(), g_skipped);
    ImGui::Text(T("绘制 %llu · 空闲 %llu · 等待 GPU %llu · 嵌套 Present %llu"), g_draws, g_idleFrames, g_fenceWaits, g_nestedPresents.load());
    ImGui::Text(T("动作已执行 %llu · 投影镜像 %d"), GesturesDispatched(), g_settings.mirror >= 0 ? g_settings.mirror : g_mirror);
    ImGui::Separator();
    for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i) {
        const auto& m = snapshot.members[i];
        ImGui::Text("%s %s  ·  %s", m.local ? T("自己") : T("队友"), m.name[0] ? m.name : T("等待姓名"), g_anchorDebug[i].source);
    }
    if (snapshot.status[0] != '\0') ImGui::TextColored(muted, "%s", snapshot.status);
    ImGui::Separator();
    char diagnostics[24]{};
    KeyLabel(g_settings.diagnosticsKey, diagnostics, sizeof(diagnostics));
    const std::string wheel = config::ComboName({g_settings.wheelModifier, g_settings.wheelKey});
    ImGui::TextColored(muted, T("按住 %s 打开轮盘 · %s / %s 或滚轮翻页"), wheel.c_str(), config::KeyName(g_settings.prevPageKey).c_str(), config::KeyName(g_settings.nextPageKey).c_str());
    int pads = 0; for (const auto& p : g_padStates) pads += p.connected ? 1 : 0;
    ImGui::TextColored(muted, T("手柄 %s · 已连接 %d（Steam %d）· 游戏读取 %llu / Steam %llu"), g_settings.gamepad ? config::PadComboName(g_settings.padWheel).c_str() : T("已关闭"),
        pads, g_steamPads.load(), g_gamePadReads.load(), g_steamGameReads.load());
    ImGui::TextColored(muted, T("金色圆点 = 左上队友栏锚点（可在 ini 调整）"));
    ImGui::TextColored(muted, T("设置：翻到轮盘最后一页「设置」，点一下打开"));
    ImGui::TextColored(muted, T("%s 显示／隐藏此面板"), diagnostics);
    ImGui::End();
    ImGui::PopFont();
    ImGui::PopStyleVar();
}
void DrawUi(UINT64 now) {
    Snapshot snapshot{};
    NetworkSnapshot(snapshot);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float scale = std::clamp(display.y / 1080.0f, 0.7f, 1.6f);
    static std::vector<ui::Member> members;
    static std::vector<ui::Popup> popups;
    BuildMembers(snapshot, display, members, now);
    PullChat(snapshot, now);
    MergePopups(snapshot, now, popups);
    if (members.empty()) { ui::Member self; self.id = 1; self.local = true; members.push_back(self); }
    ui::Frame frame;
    frame.nowMs = now; frame.display = display; frame.scale = scale;
    frame.wheel = &g_wheel; frame.pages = &g_pages; frame.members = &members; frame.popups = &popups;
    frame.lookup = [now](const ui::Hash& hash) { return LookupSticker(hash, now); };
    frame.hud = g_settings.hud; frame.showHudMarkers = g_settings.diagnostics;
    frame.cooldown = now < g_cooldownUntil ? static_cast<float>(g_cooldownUntil - now) / protocol::SendCooldownMs : 0.0f;
    frame.chat = &g_chatLines; frame.chatExpanded = g_wheel.open || g_chatInput.IsOpen();
    // 指着屏蔽: the box's pointer (FeedPanelInput draws it); a button press counts once both were up since the box opened.
    if (g_chatInput.IsOpen() && Capturing()) {
        const ImVec2 at = ImGui::GetIO().MousePos;
        const bool down = KeyDown(VK_LBUTTON) || KeyDown(VK_RBUTTON);
        if (!down) g_pointArmed = true;
        frame.pointing = ImGui::IsMousePosValid(&at);
        frame.pointer = at;
        frame.click = frame.pointing && g_pointArmed && down && !g_pointWasDown;
        frame.muted = &MuteFlagsOf;
        g_pointWasDown = down;
    }
    frame.actionHint = T("松开发送 · 左键立即发送 · 右键/Esc 取消 · 回车 打字");
    static std::string pageHint;
    if (g_padOpened) {
        frame.selectHint = T("右摇杆选择"); frame.pageHint = T("LB / RB 翻页"); frame.actionHint = T("松开发送 · A 立即发送 · B 取消");
        frame.settingsHint = T("A 打开表情轮盘设置 · 松开关闭");
    } else {
        pageHint = config::KeyName(g_settings.prevPageKey) + " / " + config::KeyName(g_settings.nextPageKey) + T(" 或滚轮 翻页");
        frame.pageHint = pageHint.c_str();
    }
    if (g_settings.diagnostics) DrawDiagnostics(snapshot, scale);
    // Under the settings panel's backdrop while it is up, so the closing wheel never paints over it.
    const bool lobby = g_lobbyOpen.load(std::memory_order_relaxed);
    g_renderer.Draw(g_panel.Visible(now) || lobby ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList(), frame);
    for (ui::MuteChange change; g_renderer.TakeMuteChange(change);) ApplyPointMute(change, now);
    if (g_panel.Visible(now)) {
        settings::PadInput pad;
        for (const auto& p : g_padStates) if (p.connected) {
            ++pad.connected; pad.buttons |= p.buttons;
            if (std::fabs(p.rx) + std::fabs(p.ry) > std::fabs(pad.rx) + std::fabs(pad.ry)) { pad.rx = p.rx; pad.ry = p.ry; }
            if (std::fabs(p.lx) + std::fabs(p.ly) > std::fabs(pad.lx) + std::fabs(pad.ly)) { pad.lx = p.lx; pad.ly = p.ly; }
        }
        settings::Host host = PanelHost();
        for (UINT i = 0; i < std::min(snapshot.memberCount, 16U); ++i)
            if (!snapshot.members[i].local && snapshot.members[i].id) host.party.push_back({snapshot.members[i].id, snapshot.members[i].name});
        const settings::Result r = g_panel.Draw(host, now, display, pad);
        // Saved changes apply at once (the file watcher would also pick them up).
        if (r.settingsSaved) LoadSettings(false);
        if (r.layoutSaved) LoadLayoutFile();
        if (r.mutesChanged) { g_watchMutes = config::WriteStamp(g_directory + L"\\" + mute::FileName); PurgeMuted(); }
        if (r.closed) ClosePanel(now, g_window != nullptr && GetForegroundWindow() == g_window);
        else if (g_imeWanted && !g_chatInput.IsOpen()) {
            // A panel text field: the IME's unfinished text sits on the field's caret.
            std::string composition;
            AcquireSRWLockShared(&g_textLock); composition = g_composition; ReleaseSRWLockShared(&g_textLock);
            if (!composition.empty()) {
                ImFont* font = g_fonts.regular != nullptr ? g_fonts.regular : ImGui::GetFont();
                const float fs = 18 * scale;
                const ImVec2 size = font->CalcTextSizeA(fs, FLT_MAX, 0.0f, composition.c_str());
                // Over the field line; the candidate list opens below it.
                const ImVec2 at(static_cast<float>(g_imeX.load(std::memory_order_relaxed)), static_cast<float>(g_imeY.load(std::memory_order_relaxed)) - fs - 6 * scale);
                ImDrawList* d = ImGui::GetForegroundDrawList();
                d->AddRectFilled(ImVec2(at.x - 6 * scale, at.y - 3 * scale), ImVec2(at.x + size.x + 6 * scale, at.y + fs + 6 * scale), IM_COL32(18, 16, 12, 235), 4 * scale);
                d->AddText(font, fs, at, IM_COL32(232, 200, 120, 255), composition.c_str());
                d->AddLine(ImVec2(at.x, at.y + fs + 2 * scale), ImVec2(at.x + size.x, at.y + fs + 2 * scale), IM_COL32(232, 200, 120, 200), 1.2f * scale);
            }
        }
    }
    // Text fields of the panel get the IME too (the chat box asks on open/close).
    if (!g_chatInput.IsOpen() && !lobby) WantIme(g_panel.IsOpen() && ImGui::GetIO().WantTextInput);
    if (g_chatInput.Visible(now)) {
        // Esc closes the box. It comes from the key messages: an Esc that cancels
        // an IME composition is taken by the IME and never arrives. One still
        // held from before the box opened does not count.
        if (!KeyDown(VK_ESCAPE)) g_chatEscapeHeld = false;
        bool escape = g_chatEscapeKey && !g_chatEscapeHeld;
        g_chatEscapeKey = false;
        // Esc closes the pointer menu first; the box waits for that Esc to be let go (key repeat).
        if (escape && g_renderer.MenuOpen()) { g_renderer.CloseMenu(); escape = false; g_chatEscapeHeld = true; }
        std::string composition;
        AcquireSRWLockShared(&g_textLock); composition = g_composition; ReleaseSRWLockShared(&g_textLock);
        const ui::ChatInputResult r = g_chatInput.Draw(display, scale, now, escape, composition.c_str(), T("输入要发给队友的话，回车发送，Esc 取消"));
        g_imeX.store(static_cast<LONG>(g_chatInput.caret.x), std::memory_order_relaxed); g_imeY.store(static_cast<LONG>(g_chatInput.caret.y), std::memory_order_relaxed);
        const bool focused = g_window != nullptr && GetForegroundWindow() == g_window;
        if (r.submitted) { SubmitChat(r.text, false, now); CloseChat(now, focused, "sent"); }
        else if (r.cancelled) CloseChat(now, focused, escape ? "esc" : "empty_enter");
    }
    if (g_sortieAppear > 0.0f && !lobby) {
        ui::SortieEntryLook look; look.appear = g_sortieAppear; look.hover = g_sortieHover;
        static std::string key; key = config::KeyName(g_settings.lobbyKey);
        look.label = T("联机大厅"); look.key = key.c_str();
        ui::DrawSortieEntry(ImGui::GetBackgroundDrawList(), display, g_fonts, look);
    }
    if (lobby) DrawLobby(now, display, scale);
    if (g_imeWanted) {
        std::vector<std::string> candidates; int selected = -1;
        AcquireSRWLockShared(&g_textLock); candidates = g_candidates; selected = g_candidateSelected; ReleaseSRWLockShared(&g_textLock);
        if (!candidates.empty())
            ui::DrawImeCandidates(ImGui::GetForegroundDrawList(), display, scale, g_fonts,
                ImVec2(static_cast<float>(g_imeX.load(std::memory_order_relaxed)), static_cast<float>(g_imeY.load(std::memory_order_relaxed))),
                g_chatInput.IsOpen() ? 44 * scale : 30 * scale, candidates, selected);
    }
}
settings::Host PanelHost() {
    settings::Host host;
    host.root = g_directory;
    host.lookup = [](const ui::Hash& hash) { return LookupSticker(hash, GetTickCount64()); };
    host.keyDown = [](int key) { return KeyDown(key); };
    host.openCustomFolder = [] { g_openFolder.store(true, std::memory_order_release); };
    host.pickImages = [] { picker::Open(g_window); };
    host.takeNotice = [](std::string& text) { return picker::TakeNotice(text); };
    host.recycleCustom = [](const std::wstring& file) { picker::Recycle(file); };
    return host;
}
// Mouse, wheel and typed text for the panel, fed before ImGui starts the frame.
ImGuiKey TextKey(int vk) noexcept {
    switch (vk) {
    case VK_BACK: return ImGuiKey_Backspace; case VK_DELETE: return ImGuiKey_Delete; case VK_LEFT: return ImGuiKey_LeftArrow;
    case VK_RIGHT: return ImGuiKey_RightArrow; case VK_HOME: return ImGuiKey_Home; case VK_END: return ImGuiKey_End;
    case VK_RETURN: return ImGuiKey_Enter; case VK_CONTROL: return ImGuiKey_LeftCtrl; case VK_SHIFT: return ImGuiKey_LeftShift;
    case 'A': return ImGuiKey_A; case 'C': return ImGuiKey_C; case 'V': return ImGuiKey_V; case 'X': return ImGuiKey_X; case 'Z': return ImGuiKey_Z;
    default: return ImGuiKey_None;
    }
}
void FeedPanelInput() {
    ImGuiIO& io = ImGui::GetIO();
    // A key let go while no text surface was open never reached ImGui, which goes on
    // treating it as held and repeating: a leftover Enter closed the next empty box.
    if (g_textKeysStale) { g_textKeysStale = false; io.ClearEventsQueue(); io.ClearInputKeys(); }
    if (g_lobbyOpen.load(std::memory_order_relaxed)) {
        // Only the pointer is ImGui's; everything else goes to the page (UpdateInput).
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse; io.MouseDrawCursor = true;
        POINT cursor{};
        if (GetCursorPos(&cursor) && ScreenToClient(g_window, &cursor)) io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
        return;
    }
    if (!g_panel.IsOpen()) {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse; io.MouseDrawCursor = false;
        if (!g_chatInput.IsOpen()) return;
        // The chat box: the keyboard, and the pointer for 指着屏蔽. ImGui gets no buttons (a click must not take the
        // text field's focus); the clicks are read in DrawUi.
        if (Capturing()) {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse; io.MouseDrawCursor = true;
            POINT cursor{};
            if (GetCursorPos(&cursor) && ScreenToClient(g_window, &cursor)) io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
            io.AddMouseButtonEvent(0, false); io.AddMouseButtonEvent(1, false);
            AcquireSRWLockExclusive(&g_inputLock); g_mouse.dx = g_mouse.dy = 0; g_mouse.rawWheel = g_mouse.messageWheel = 0; ReleaseSRWLockExclusive(&g_inputLock);
        }
        std::vector<wchar_t> chars; std::vector<std::pair<int, bool>> keys;
        AcquireSRWLockExclusive(&g_textLock); chars.swap(g_textChars); keys.swap(g_textKeys); ReleaseSRWLockExclusive(&g_textLock);
        for (const auto& [vk, down] : keys) {
            if (down) ++g_chatKeyCount;
            if (vk == VK_ESCAPE && down) g_chatEscapeKey = true;
            // The Enter that opened the box does not count: its message can come
            // after the box is up, and it repeats while held. It must be let go first.
            if (vk == VK_RETURN) { if (!down) g_chatEnterHeld = false; else if (g_chatEnterHeld) continue; }
            if (vk == VK_CONTROL) io.AddKeyEvent(ImGuiMod_Ctrl, down);
            if (vk == VK_SHIFT) io.AddKeyEvent(ImGuiMod_Shift, down);
            if (const ImGuiKey k = TextKey(vk); k != ImGuiKey_None) io.AddKeyEvent(k, down);
        }
        // Let go before the box came up: no release message is left to wait for.
        if (g_chatEnterHeld && GetTickCount64() >= g_chatEnterWait && !KeyDown(VK_RETURN)) g_chatEnterHeld = false;
        for (wchar_t ch : chars) if (ch >= 32) { ++g_chatCharCount; io.AddInputCharacterUTF16(ch); }
        return;
    }
    io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse; io.MouseDrawCursor = true;
    POINT cursor{};
    if (GetCursorPos(&cursor) && ScreenToClient(g_window, &cursor)) io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
    bool left = KeyDown(VK_LBUTTON), right = KeyDown(VK_RBUTTON);
    // The click that opened the panel must not land on it.
    if (!g_panelMouseArmed) { if (!left && !right) g_panelMouseArmed = true; left = right = false; }
    io.AddMouseButtonEvent(0, left); io.AddMouseButtonEvent(1, right);
    AcquireSRWLockExclusive(&g_inputLock);
    const int wheel = g_mouse.rawSeen ? g_mouse.rawWheel : g_mouse.messageWheel;
    g_mouse.dx = g_mouse.dy = 0; g_mouse.rawWheel = g_mouse.messageWheel = 0;
    ReleaseSRWLockExclusive(&g_inputLock);
    if (wheel) io.AddMouseWheelEvent(0, static_cast<float>(-wheel));
    std::vector<wchar_t> chars; std::vector<std::pair<int, bool>> keys;
    AcquireSRWLockExclusive(&g_textLock); chars.swap(g_textChars); keys.swap(g_textKeys); ReleaseSRWLockExclusive(&g_textLock);
    for (const auto& [vk, down] : keys) {
        if (vk == VK_CONTROL) io.AddKeyEvent(ImGuiMod_Ctrl, down);
        if (vk == VK_SHIFT) io.AddKeyEvent(ImGuiMod_Shift, down);
        if (const ImGuiKey k = TextKey(vk); k != ImGuiKey_None) io.AddKeyEvent(k, down);
    }
    for (wchar_t ch : chars) if (ch >= 32) io.AddInputCharacterUTF16(ch);
}

// Waits (bounded) for a fence value instead of dropping the overlay from a frame.
bool WaitFence(UINT64 value, DWORD ms) noexcept {
    if (g_fence->GetCompletedValue() >= value) return true;
    if (ms == 0 || g_fenceEvent == nullptr || FAILED(g_fence->SetEventOnCompletion(value, g_fenceEvent))) return false;
    ++g_fenceWaits;
    const UINT64 deadline = GetTickCount64() + ms;
    while (g_fence->GetCompletedValue() < value) {
        const UINT64 t = GetTickCount64();
        if (t >= deadline) return false;
        (void)WaitForSingleObject(g_fenceEvent, static_cast<DWORD>(deadline - t));
    }
    return true;
}
// Anything on screen this frame? When not, the overlay records and submits nothing.
bool NeedsFrame(UINT64 now) {
    return g_wheel.open || g_panel.Visible(now) || g_lobbyOpen.load(std::memory_order_relaxed) || g_sortieAppear > 0.0f || g_settings.diagnostics || !g_live.empty() || !g_offline.empty() || g_renderer.Active(now) || NetworkPopupActive() ||
        g_chatInput.Visible(now) || now < g_chatPendingUntil || ChatSerial() != g_chatSeen || (!g_chatLines.empty() && now < g_chatLines.back().atMs + ui::ChatLineMs);
}
// Uploads wheel stickers ahead of time (normally during the title screen), one
// every few frames, so opening the wheel or turning a page never uploads.
constexpr std::uint64_t kPrewarmBudget = 128ull * 1024 * 1024;
bool PrewarmWanted(UINT64 now) {
    if (g_prewarmDone || now < g_prewarmNext) return false;
    g_prewarmNext = now + 50;
    if (g_cache.Snapshot().bytes >= kPrewarmBudget) { g_prewarmDone = true; return false; }
    bool waiting = false;
    for (const auto& page : g_pages) for (const auto& item : page.items)
        if (item.used && item.sticker && g_cache.Get(item.hash, now).state == ui::StickerState::Loading) waiting = true;
    if (g_cache.Pending()) return true;
    if (!waiting) {
        g_prewarmDone = true;
        const auto stats = g_cache.Snapshot();
        Trace("STICKER_PREWARM", "textures=%u|gpu_mb=%.1f", stats.textures, stats.bytes / 1048576.0);
    }
    return false;
}
// ImGui's DX12 backend doesn't check its descriptor allocation: a new font texture (the atlas grows while
// typing new characters) without one gets its view written to address 0 inside the driver.
// Not enough left: this frame isn't drawn, but old textures are still destroyed so a later frame fits.
UINT64 g_descriptorFullLogAt = 0; unsigned g_descriptorFull = 0;
bool ImGuiTexturesFit(UINT64 now) {
    ImDrawData* data = ImGui::GetDrawData();
    if (data == nullptr || data->Textures == nullptr) return true;
    unsigned want = 0;
    for (ImTextureData* t : *data->Textures) if (t->Status == ImTextureStatus_WantCreate) ++want;
    if (want <= g_pool.Available(true)) return true;
    for (ImTextureData* t : *data->Textures) if (t->Status != ImTextureStatus_OK && t->Status != ImTextureStatus_WantCreate) ImGui_ImplDX12_UpdateTexture(t);
    ++g_descriptorFull;
    if (now >= g_descriptorFullLogAt) {
        g_descriptorFullLogAt = now + 10000;
        Trace("OVERLAY_DESCRIPTORS_FULL", "want=%u|free=%u|used=%u/%u|stickers=%u|skipped=%u", want, g_pool.Available(true), g_pool.Used(), g_pool.Capacity(), g_cache.Snapshot().textures, g_descriptorFull);
    }
    return false;
}
void RenderFrame() {
    if (!g_ready || g_broken) return;
    const UINT64 now = GetTickCount64();
    g_inputBeat.store(now, std::memory_order_relaxed);
    if (!g_externalInput) UpdateInput(now); else RefreshPages();
    const bool visible = NeedsFrame(now);
    const bool warm = !visible && PrewarmWanted(now);
    if (!visible && !warm) {
        ++g_idleFrames;
        if (g_cache.HasGarbage()) g_cache.Retire(g_fence->GetCompletedValue());
        return;
    }
    if (FAILED(g_device->GetDeviceRemovedReason())) return;
    const UINT index = g_swap->GetCurrentBackBufferIndex();
    if (index >= g_frameCount) return;
    FrameContext& frame = g_frames[index];
    RingSlot& slot = g_ring[g_submissions % kRing];
    // Warm-up never waits; a visible frame waits briefly rather than going out without the overlay.
    if (!WaitFence(slot.fence, warm ? 0 : 50) || (visible && !WaitFence(g_drawFences[g_draws % kRing], 50))) { ++g_skipped; return; }
    g_cache.Retire(g_fence->GetCompletedValue());
    if (FAILED(slot.allocator->Reset()) || FAILED(g_list->Reset(slot.allocator, nullptr))) return;
    const UINT64 signal = g_fenceValue + 1;
    if (warm) {
        g_cache.Record(g_list, signal);
        if (FAILED(g_list->Close())) { g_broken = true; Trace("OVERLAY_DISABLED", "reason=command_close"); return; }
        ID3D12CommandList* lists[] = {g_list};
        g_queue->ExecuteCommandLists(1, lists);
        if (FAILED(g_queue->Signal(g_fence, signal))) { g_broken = true; Trace("OVERLAY_DISABLED", "reason=fence_signal"); return; }
        g_fenceValue = signal; slot.fence = signal; ++g_submissions;
        return;
    }
    ImGui::SetCurrentContext(g_context);
    g_lobbyDrew = false;
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    FeedPanelInput();
    ImGui::NewFrame();
    DrawUi(now);
    ImGui::Render();
    // Sticker uploads (at most one per frame) are recorded before the UI draws.
    g_cache.Record(g_list, signal);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = frame.target;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_list->ResourceBarrier(1, &barrier);
    g_list->OMSetRenderTargets(1, &frame.rtv, FALSE, nullptr);
    ID3D12DescriptorHeap* heaps[] = {g_pool.Heap()};
    g_list->SetDescriptorHeaps(1, heaps);
    if (ImGuiTexturesFit(now)) ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), g_list);
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g_list->ResourceBarrier(1, &barrier);
    if (FAILED(g_list->Close())) { g_broken = true; Trace("OVERLAY_DISABLED", "reason=command_close"); return; }
    ID3D12CommandList* lists[] = {g_list};
    g_queue->ExecuteCommandLists(1, lists);
    if (g_lobbyDrew) { g_lobbyDrew = false; g_lobbyReader.Submitted(g_queue); }
    if (FAILED(g_queue->Signal(g_fence, signal))) { g_broken = true; Trace("OVERLAY_DISABLED", "reason=fence_signal"); return; }
    g_fenceValue = signal;
    slot.fence = signal;
    g_drawFences[g_draws % kRing] = signal;
    ++g_draws;
    ++g_submissions;
}

void __stdcall WheelExecute(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) noexcept {
    ++g_executeCalls;
    if (g_needQueue.load(std::memory_order_acquire)) RememberQueue(queue);
    if (g_execute != nullptr) g_execute(queue, count, lists);
}
// Hook probes (ours and other modules') present a 64x64 hidden swapchain on the
// game's queue; the renderer must not bind to one.
bool ProbeSwapchain(IDXGISwapChain* swap) noexcept {
    DXGI_SWAP_CHAIN_DESC desc{};
    return FAILED(swap->GetDesc(&desc)) || desc.BufferDesc.Width < 320 || desc.BufferDesc.Height < 200;
}
void PresentOverlay(IDXGISwapChain* swap,UINT flags) noexcept {
    if ((flags & DXGI_PRESENT_TEST) == 0 && TryAcquireSRWLockExclusive(&g_renderLock)) {
        try {
            if (g_ready && g_swap != swap) {
                DXGI_SWAP_CHAIN_DESC other{};
                // A movie or another overlay can present its own swapchain.
                // Retain the selected game window while it still exists.
                if (SUCCEEDED(swap->GetDesc(&other)) && other.OutputWindow != g_window && IsWindow(g_window)) {
                    ReleaseSRWLockExclusive(&g_renderLock);
                    return;
                }
                if (WaitIdle()) ReleaseRender();
            }
            static UINT64 lastAttempt = 0;
            if (!g_ready && !g_broken && GetTickCount64() - lastAttempt >= 1000 && !ProbeSwapchain(swap)) {
                lastAttempt = GetTickCount64();
                (void)InitializeRender(swap);
            }
            if (g_ready && g_swap == swap) RenderFrame();
        } catch (...) {
            g_broken = true;
            SetCaptureMode(false);
            Trace("OVERLAY_DISABLED", "reason=cpp_exception");
        }
        ReleaseSRWLockExclusive(&g_renderLock);
    }
}
// Another overlay may chain two of our entries into one Present call: only the
// outermost one draws.
// The hook chain is never re-checked from inside Present (2 s stutter with RTSS on):
// RTSS writes the original bytes back before calling down the chain and its jump again after, so
// from inside the call our spot always looked restored. Each "rearm" (MH_DisableHook +
// MH_EnableHook) froze every game thread twice, about 200 ms on the render thread every 2 s,
// and RTSS overwrote it again right away. Only the OverlayWorker watchdog re-walks the chain,
// after 2 s without any Present.
thread_local int t_presentDepth = 0;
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
template<std::size_t Path> HRESULT __stdcall WheelPresent(IDXGISwapChain* swap, UINT interval, UINT flags) noexcept {
    const bool outer = t_presentDepth++ == 0;
    if (outer) { ++g_presentCalls; PresentOverlay(swap,flags); } else ++g_nestedPresents;
    const auto original=g_presentPaths[Path].original.load(std::memory_order_acquire);
    const HRESULT result=original!=nullptr?original(swap,interval,flags):E_FAIL;
    --t_presentDepth;
    return result;
}
template<std::size_t Path> HRESULT __stdcall WheelPresent1(IDXGISwapChain1* swap, UINT interval, UINT flags,const DXGI_PRESENT_PARAMETERS* parameters) noexcept {
    const bool outer = t_presentDepth++ == 0;
    if (outer) { ++g_present1Calls; PresentOverlay(swap,flags); } else ++g_nestedPresents;
    const auto original=g_present1Paths[Path].original.load(std::memory_order_acquire);
    const HRESULT result=original!=nullptr?original(swap,interval,flags,parameters):E_FAIL;
    --t_presentDepth;
    return result;
}
bool HookBytes(const void* address,void* output,std::size_t bytes) noexcept {
    __try{std::memcpy(output,address,bytes);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ExecutableAddress(const void* address) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if(VirtualQuery(address,&info,sizeof(info))!=sizeof(info)||info.State!=MEM_COMMIT||(info.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
    const DWORD p=info.Protect&0xFF;
    return p==PAGE_EXECUTE||p==PAGE_EXECUTE_READ||p==PAGE_EXECUTE_READWRITE||p==PAGE_EXECUTE_WRITECOPY;
}
template<class Function,std::size_t Count>
void* PresentChainEntry(void* source,const std::array<PresentPath<Function>,Count>& paths) noexcept {
    // Each hooking overlay takes two hops (patched spot + relay); Steam, RTSS, Abyss, emote, damage meter and
    // wardrobe together are well past 8.
    std::array<void*,32> seen{};void* current=source;
    for(std::size_t depth=0;depth<seen.size();++depth){
        if(!ExecutableAddress(current))return nullptr;
        std::array<unsigned char,8> bytes{};if(!HookBytes(current,bytes.data(),bytes.size()))return nullptr;
        for(const auto& path:paths)if(path.target.load(std::memory_order_acquire)==current&&path.patch==bytes)return current;
        for(std::size_t i=0;i<depth;++i)if(seen[i]==current)return nullptr;
        seen[depth]=current;
        const auto address=reinterpret_cast<std::uintptr_t>(current);
        if(bytes[0]==0xE9){std::int32_t displacement=0;std::memcpy(&displacement,bytes.data()+1,4);current=reinterpret_cast<void*>(address+5+static_cast<std::intptr_t>(displacement));}
        else if(bytes[0]==0xEB){current=reinterpret_cast<void*>(address+2+static_cast<std::intptr_t>(static_cast<std::int8_t>(bytes[1])));}
        else if(bytes[0]==0xFF&&bytes[1]==0x25){
            std::int32_t displacement=0;std::memcpy(&displacement,bytes.data()+2,4);
            const auto cell=reinterpret_cast<const void*>(address+6+static_cast<std::intptr_t>(displacement));
            if(!HookBytes(cell,&current,sizeof(current)))return nullptr;
        }else return current;
    }
    return nullptr;
}
template<class Function,std::size_t Count>
bool InstallPresentPath(void* source,std::array<PresentPath<Function>,Count>& paths,const std::array<Function,Count>& detours,const char* name) noexcept {
    HookInstallLock installLock;
    AcquireSRWLockExclusive(&g_presentHookLock);
    void* target=PresentChainEntry(source,paths);
    if(target==nullptr){
        ReleaseSRWLockExclusive(&g_presentHookLock);
        static std::atomic<bool> logged{false};
        if(!logged.exchange(true))Trace("OVERLAY_PRESENT_CHAIN_UNWALKABLE","entry=%s|source=%p",name,source);
        return false;
    }
    PresentPath<Function>* free=nullptr;std::size_t index=0;
    for(std::size_t i=0;i<Count;++i){
        if(paths[i].target.load()==target){
            // The tail is still a spot we hooked, but another overlay put the original bytes back (RTSS
            // re-hooking wiped the wardrobe's jump and it never saw Present again). Only when the bytes really are
            // the original ones, cycle the same MinHook hook to write our jump again.
            std::array<unsigned char,8> now{};
            bool alive=HookBytes(target,now.data(),now.size())&&now==paths[i].patch;
            if(!alive&&now==paths[i].pristine){
                (void)MH_DisableHook(target);
                const MH_STATUS enabled=MH_EnableHook(target);
                alive=enabled==MH_OK&&HookBytes(target,now.data(),now.size())&&now==paths[i].patch;
                if(paths[i].rearmLog.ShouldLog(alive?1U:0U,GetTickCount64()))
                    Trace("OVERLAY_PRESENT_PATH_REARMED","entry=%s|path=%zu|target=%p|ok=%u",name,i,target,alive?1U:0U);
            }
            ReleaseSRWLockExclusive(&g_presentHookLock);
            return alive;
        }
        if(free==nullptr&&paths[i].target.load()==nullptr){free=&paths[i];index=i;}
    }
    bool okay=false;
    if(free!=nullptr){
        void* original=nullptr;
        if(MH_CreateHook(target,reinterpret_cast<void*>(detours[index]),&original)==MH_OK&&HookBytes(target,free->pristine.data(),free->pristine.size())){
            free->original.store(reinterpret_cast<Function>(original),std::memory_order_release);
            const auto enabled=MH_EnableHook(target);
            okay=enabled==MH_OK||enabled==MH_ERROR_ENABLED;
            if(okay){okay=HookBytes(target,free->patch.data(),free->patch.size());if(okay)free->target.store(target,std::memory_order_release);}
            if(!okay){(void)MH_RemoveHook(target);free->original.store(nullptr);}
        }
    }
    ReleaseSRWLockExclusive(&g_presentHookLock);
    Trace(okay?"OVERLAY_PRESENT_PATH":"OVERLAY_PRESENT_PATH_FAILED","entry=%s|path=%zu|source=%p|target=%p|existing_jump_chain_preserved=1",name,index,source,target);
    return okay;
}
bool RefreshPresentEntries() noexcept {
    static const std::array<PresentFn,8> present={WheelPresent<0>,WheelPresent<1>,WheelPresent<2>,WheelPresent<3>,WheelPresent<4>,WheelPresent<5>,WheelPresent<6>,WheelPresent<7>};
    static const std::array<Present1Fn,8> present1={WheelPresent1<0>,WheelPresent1<1>,WheelPresent1<2>,WheelPresent1<3>,WheelPresent1<4>,WheelPresent1<5>,WheelPresent1<6>,WheelPresent1<7>};
    void* const entry=g_presentEntry.load(std::memory_order_acquire);
    void* const entry1=g_present1Entry.load(std::memory_order_acquire);
    const bool base=entry!=nullptr&&InstallPresentPath(entry,g_presentPaths,present,"Present");
    const bool extended=entry1==nullptr||InstallPresentPath(entry1,g_present1Paths,present1,"Present1");
    return base&&extended;
}
bool RefreshSwapPresentHooks(IDXGISwapChain* swap) noexcept {
    const auto table=*reinterpret_cast<void***>(swap);
    g_presentEntry.store(table[8],std::memory_order_release);
    IDXGISwapChain1* one=nullptr;
    if(SUCCEEDED(swap->QueryInterface(IID_PPV_ARGS(&one)))){
        g_present1Entry.store((*reinterpret_cast<void***>(one))[22],std::memory_order_release);
        Release(one);
    }
    return RefreshPresentEntries();
}
HRESULT __stdcall WheelResize(IDXGISwapChain* swap, UINT count, UINT width, UINT height, DXGI_FORMAT format, UINT flags) noexcept {
    AcquireSRWLockExclusive(&g_renderLock);
    if (g_swap == swap) {
        if (!WaitIdle()) {
            ReleaseSRWLockExclusive(&g_renderLock);
            Trace("OVERLAY_RESIZE_DEFERRED", "reason=gpu_busy|old_resources_retained=1");
            return DXGI_ERROR_WAS_STILL_DRAWING;
        }
        ReleaseRender();
    }
    const HRESULT result = g_resize != nullptr ? g_resize(swap, count, width, height, format, flags) : E_FAIL;
    ReleaseSRWLockExclusive(&g_renderLock);
    Trace("OVERLAY_RESIZE", "result=0x%08lX|width=%u|height=%u", static_cast<unsigned long>(result), width, height);
    return result;
}

bool Install(void* target, void* detour, void** original) noexcept {
    if (target == nullptr) return false;
    HookInstallLock lock;
    const MH_STATUS created = MH_CreateHook(target, detour, original);
    if (created != MH_OK) return false;
    const MH_STATUS enabled = MH_EnableHook(target);
    if (enabled != MH_OK && enabled != MH_ERROR_ENABLED) { (void)MH_RemoveHook(target); return false; }
    return true;
}
void InstallInputHooks() noexcept {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (user == nullptr) return;
    const bool key = Install(reinterpret_cast<void*>(GetProcAddress(user, "GetAsyncKeyState")),
        reinterpret_cast<void*>(WheelAsyncKey), reinterpret_cast<void**>(&g_asyncKey));
    const bool cursor = Install(reinterpret_cast<void*>(GetProcAddress(user, "SetCursorPos")),
        reinterpret_cast<void*>(WheelSetCursor), reinterpret_cast<void**>(&g_cursor));
    if (const auto* image = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr))) {
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
        g_exeLo = reinterpret_cast<std::uintptr_t>(image); g_exeHi = g_exeLo + nt->OptionalHeader.SizeOfImage;
    }
    const bool getCursor = Install(reinterpret_cast<void*>(GetProcAddress(user, "GetCursorPos")),
        reinterpret_cast<void*>(WheelGetCursor), reinterpret_cast<void**>(&g_getCursor));
    const bool clip = Install(reinterpret_cast<void*>(GetProcAddress(user, "ClipCursor")),
        reinterpret_cast<void*>(WheelClip), reinterpret_cast<void**>(&g_clip));
    const bool raw = Install(reinterpret_cast<void*>(GetProcAddress(user, "GetRawInputData")),
        reinterpret_cast<void*>(WheelRawData), reinterpret_cast<void**>(&g_rawData));
    const bool buffer = Install(reinterpret_cast<void*>(GetProcAddress(user, "GetRawInputBuffer")),
        reinterpret_cast<void*>(WheelRawBuffer), reinterpret_cast<void**>(&g_rawBuffer));
    Trace("OVERLAY_MOUSE_HOOKS", "async=%u|cursor=%u|get_cursor=%u|clip=%u|raw=%u|raw_buffer=%u", key, cursor, getCursor, clip, raw, buffer);
    (void)InstallInputHooks2();
}
// XInput: the game imports xinput1_4; GetState may be called by name or as the
// ordinal-100 extended variant. At start only the read is bound (unpatched);
// InstallXInputHooks patches both later (see XInputHookTick). Our own reads
// bypass the mask.
HMODULE g_xinputModule = nullptr;
bool InstallInputHooks2() noexcept {
    g_xinputModule = GetModuleHandleW(L"xinput1_4.dll");
    if (g_xinputModule == nullptr) g_xinputModule = LoadLibraryW(L"xinput1_4.dll");
    if (g_xinputModule == nullptr) { Trace("GAMEPAD_HOOKS", "xinput=0"); return false; }
    g_xinputRead = reinterpret_cast<XInputStateFn>(GetProcAddress(g_xinputModule, "XInputGetState"));
    Trace("GAMEPAD_HOOKS", "xinput=1|read=%u|patched=0", g_xinputRead != nullptr ? 1U : 0U);
    return g_xinputRead != nullptr;
}
bool InstallXInputHooks() noexcept {
    if (g_xinputModule == nullptr) return false;
    void* state = reinterpret_cast<void*>(GetProcAddress(g_xinputModule, "XInputGetState"));
    void* stateEx = reinterpret_cast<void*>(GetProcAddress(g_xinputModule, reinterpret_cast<LPCSTR>(100)));
    const bool a = Install(state, reinterpret_cast<void*>(WheelXInputState), reinterpret_cast<void**>(&g_xinputState));
    const bool b = stateEx != nullptr && stateEx != state &&
        Install(stateEx, reinterpret_cast<void*>(WheelXInputStateEx), reinterpret_cast<void**>(&g_xinputStateEx));
    if (g_xinputState != nullptr) g_xinputRead = g_xinputState;
    Trace("GAMEPAD_HOOKS", "xinput=1|patched=1|get_state=%u|get_state_ex=%u|steam_input=%u", a ? 1U : 0U, b ? 1U : 0U, g_steamReady.load() ? 1U : 0U);
    return a || b;
}

// RTSS 7.3.4 and older keep the queue of the most recently created swapchain as
// a raw pointer and build their D3D11On12 OSD device on it seconds later. A
// probe swapchain on a private queue released afterwards leaves that pointer
// dangling, and RTSS then crashes inside d3d11.dll. The
// probe therefore uses the game's own queue: a DIRECT queue that has kept
// executing for a second (startup queues the game drops do not).
ID3D12CommandQueue* WaitForGameQueue(DWORD waitMs) noexcept {
    std::array<ID3D12CommandQueue*,16> tracked{};
    std::array<UINT64,16> since{};
    const UINT64 start=GetTickCount64();
    for(;;){
        const UINT64 now=GetTickCount64();
        ID3D12CommandQueue* pick=nullptr;
        AcquireSRWLockShared(&g_queueLock);
        for(std::size_t i=0;i<g_queueCandidates.size();++i){
            const auto& entry=g_queueCandidates[i];
            if(entry.queue==nullptr||entry.seen+250<now){tracked[i]=nullptr;continue;}
            if(tracked[i]!=entry.queue){tracked[i]=entry.queue;since[i]=now;}
            if(pick==nullptr&&now-since[i]>=1000){pick=entry.queue;pick->AddRef();}
        }
        ReleaseSRWLockShared(&g_queueLock);
        if(pick!=nullptr||now-start>=waitMs)return pick;
        Sleep(50);
    }
}
bool InstallDx12Hooks() noexcept {
    const wchar_t* className = L"EldenNR_EmoteWheel_DX12_Probe";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = g_module;
    wc.lpszClassName = className;
    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    HWND window = CreateWindowExW(0, className, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, g_module, nullptr);
    IDXGIFactory4* factory = nullptr;
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    IDXGISwapChain1* swap = nullptr;
    bool okay = false;
    if (window != nullptr && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
        D3D12_COMMAND_QUEUE_DESC q{};
        q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (SUCCEEDED(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue))) &&
            Install((*reinterpret_cast<void***>(queue))[10], reinterpret_cast<void*>(WheelExecute), reinterpret_cast<void**>(&g_execute))) {
            const UINT64 waitStart = GetTickCount64();
            ID3D12CommandQueue* game = WaitForGameQueue(g_probeQueueWaitMs);
            // No game queue in time: the private queue and device stay alive instead.
            if (game == nullptr) { queue->AddRef(); device->AddRef(); g_probeDevice = device; }
            g_probeQueue = game != nullptr ? game : queue;
            Trace("OVERLAY_PROBE_QUEUE", "source=%s|queue=%p|wait_ms=%llu", game != nullptr ? "game" : "private_kept", static_cast<void*>(g_probeQueue), GetTickCount64() - waitStart);
            DXGI_SWAP_CHAIN_DESC1 d{};
            d.Width = 64;
            d.Height = 64;
            d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            d.SampleDesc.Count = 1;
            d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            d.BufferCount = 2;
            d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            // Composition first: the same dxgi swapchain class (identical Present/Present1/ResizeBuffers
            // entries) without going through the overlays' CreateSwapChainForHwnd hooks. NVIDIA Smooth Motion's ForHwnd hook kept a jump to an older overlay hook's
            // freed stub, so this probe crashed every launch ~10 s in. The window path stays as fallback.
            HRESULT made = factory->CreateSwapChainForComposition(g_probeQueue, &d, nullptr, &swap);
            const bool composed = SUCCEEDED(made);
            if (!composed) { swap = nullptr; made = factory->CreateSwapChainForHwnd(g_probeQueue, window, &d, nullptr, nullptr, &swap); }
            Trace("OVERLAY_PROBE_SWAPCHAIN", "kind=%s|hr=0x%08lX", composed ? "composition" : "hwnd", static_cast<unsigned long>(made));
            if (SUCCEEDED(made) && swap != nullptr) {
                // Let an existing graphics overlay finish installing its entry
                // before attaching after its established unconditional jumps.
                (void)swap->Present(0,0);
                auto** sv = *reinterpret_cast<void***>(swap);
                // Install Present last: initialization cannot race incomplete trampoline setup.
                okay = Install(sv[13], reinterpret_cast<void*>(WheelResize), reinterpret_cast<void**>(&g_resize)) &&
                    RefreshSwapPresentHooks(swap);
            }
        }
    }
    Release(swap);
    Release(queue);
    Release(device);
    Release(factory);
    if (window != nullptr) DestroyWindow(window);
    UnregisterClassW(className, g_module);
    return okay;
}

DWORD WINAPI OverlayWorker(void*) noexcept {
    wchar_t filename[32768]{};
    const DWORD length = GetModuleFileNameW(g_module, filename, static_cast<DWORD>(std::size(filename)));
    if (length == 0 || length >= std::size(filename)) { Trace("OVERLAY_FAILED", "reason=module_path"); return 0; }
    g_directory.assign(filename, length);
    const size_t slash = g_directory.find_last_of(L"\\/");
    g_directory.resize(slash == std::wstring::npos ? 0 : slash);
    LoadSettings(true);
    LoadLayoutFile();
    LoadMuteFile(true);
    g_watchIni = g_iniStamp; g_watchLayout = g_layoutStamp;
    g_configReady.store(true, std::memory_order_release);
    const MH_STATUS initialized = MH_Initialize();
    if (initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED) {
        Trace("OVERLAY_FAILED", "reason=minhook|status=%d", initialized);
        return 0;
    }
    InstallInputHooks();
    if (!InstallDx12Hooks()) { Trace("OVERLAY_FAILED", "reason=dx12_hooks"); return 0; }
    sortie::Install();
    Trace("SORTIE_WATCH", "install=%s", sortie::InstallSummary());
    Trace("SORTIE_NATIVE", "install=%s", sortie::native::Summary());
    Trace("OVERLAY_HOOKS_READY", "wheel=%d+%d|pages=%d,%d|gamepad=%u|pad=%s|hold_ms=%u|diagnostics_key=%d|diagnostics=%u|sensitivity=%.2f|head=%.2f|mirror=%d|hud=%.3f,%.3f,%.3f",
        g_settings.wheelModifier, g_settings.wheelKey, g_settings.prevPageKey, g_settings.nextPageKey, g_settings.gamepad ? 1U : 0U,
        config::PadComboId(g_settings.padWheel).c_str(), g_settings.padWheel.holdMs, g_settings.diagnosticsKey, g_settings.diagnostics ? 1U : 0U, g_settings.sensitivity, g_settings.headHeight, g_settings.mirror, g_settings.hud.x, g_settings.hud.y, g_settings.hud.spacing);
    // This is the only place that re-walks the Present chain. It checks every second: after 2 s without a single
    // Present it re-walks the chain from the dxgi entry. While Presents still arrive we are on the chain and it is
    // left alone: RTSS re-hooking briefly restores the entry, and hooking in that window would put us on the chain
    // twice (and, done on the render thread, froze the game for ~200 ms each time).
    UINT64 seen = g_presentCalls.load(std::memory_order_relaxed) + g_present1Calls.load(std::memory_order_relaxed);
    int quiet = 0;
    for (;;) {
        Sleep(1000);
        const UINT64 calls = g_presentCalls.load(std::memory_order_relaxed) + g_present1Calls.load(std::memory_order_relaxed);
        quiet = calls == seen ? quiet + 1 : 0;
        seen = calls;
        if (quiet < 2) continue;
        HookInstallLock lock(0);
        if (lock.held != nullptr) (void)RefreshPresentEntries();
    }
}
} // namespace

void HoldImeOpen() noexcept {
    HMODULE imm = GetModuleHandleW(L"imm32.dll");
    auto* entry = imm != nullptr ? reinterpret_cast<std::uint8_t*>(GetProcAddress(imm, "ImmDisableIME")) : nullptr;
    if (entry == nullptr) { g_imeHold = "no_export"; return; }
    void* const detour = reinterpret_cast<void*>(&KeepImeEnabled);
    DWORD old = 0;
    const std::uint8_t* jump = entry[0] == 0x48 ? entry + 1 : entry; // REX.W is optional
    if (jump[0] == 0xFF && jump[1] == 0x25) {
        // Windows 11: the export is only `jmp [slot]` into win32u; the slot points at us now.
        std::int32_t displacement = 0; std::memcpy(&displacement, jump + 2, sizeof(displacement));
        void** slot = reinterpret_cast<void**>(const_cast<std::uint8_t*>(jump) + 6 + displacement);
        if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) { g_imeHold = "slot_protect"; return; }
        (void)InterlockedExchangePointer(slot, detour);
        (void)VirtualProtect(slot, sizeof(void*), old, &old);
        g_imeHold = "slot";
        return;
    }
    // A real function: its start becomes an absolute jump (never returned to). Too short to tell → left alone.
    std::uint8_t patch[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; // mov rax, detour; jmp rax
    const auto address = reinterpret_cast<std::uint64_t>(detour); std::memcpy(patch + 2, &address, sizeof(address));
    for (std::size_t i = 0; i < sizeof(patch); ++i) if (entry[i] == 0xC3 || entry[i] == 0xCC || entry[i] == 0xE9 || entry[i] == 0xEB) { g_imeHold = "entry_short"; return; }
    if (!VirtualProtect(entry, sizeof(patch), PAGE_EXECUTE_READWRITE, &old)) { g_imeHold = "entry_protect"; return; }
    std::memcpy(entry, patch, sizeof(patch));
    (void)VirtualProtect(entry, sizeof(patch), old, &old);
    (void)FlushInstructionCache(GetCurrentProcess(), entry, sizeof(patch));
    g_imeHold = "entry";
}
void StartOverlay(HMODULE module) noexcept {
    if (InterlockedCompareExchange(&g_started, 1, 0) != 0) return;
    g_module = module;
    Trace("IME_HOLD", "hook=%s|disable_calls=%ld", g_imeHold, g_imeDisableCalls.load(std::memory_order_relaxed));
    HANDLE thread = CreateThread(nullptr, 0, OverlayWorker, nullptr, 0, nullptr);
    if (thread != nullptr) CloseHandle(thread);
    else Trace("OVERLAY_FAILED", "reason=worker_thread|error=%lu", GetLastError());
}
void OverlayTick() noexcept {
    while (const auto* sample = g_focusTrace.Take()) TraceActivation(*sample);
    static UINT64 nextHealth = 0, nextScan = 0, nextWatch = 0;
    const UINT64 now = GetTickCount64();
    // File and device checks live here, off the game's render thread.
    if (g_openFolder.exchange(false, std::memory_order_acq_rel)) (void)ShellExecuteW(nullptr, L"open", library::CustomDirectory().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (now >= nextWatch) { nextWatch = now + 1000; WatchConfig(); }
    ProbePads(now);
    // Custom stickers can be added while the game runs.
    const bool asked = library::TakeScanRequest(); // files just added from the panel
    if (asked || now >= nextScan) { nextScan = now + 2000; try { (void)library::Scan(); } catch (...) {} }
    if (now < nextHealth) return;
    nextHealth = now + 60000;
    const auto stats = g_cache.Snapshot();
    Trace("OVERLAY_HEALTH","ready=%u|present=%llu|present1=%llu|nested=%llu|execute=%llu|init_attempts=%llu|input_checks=%llu|last_init=%s|gpu_textures=%u|gpu_mb=%.1f|drawn=%llu|idle=%llu|waits=%llu|skipped=%llu|descriptors=%u/%u|descriptor_waits=%u|imgui_full=%u",g_rendererReady.load()?1U:0U,g_presentCalls.load(),g_present1Calls.load(),g_nestedPresents.load(),g_executeCalls.load(),g_initAttempts.load(),g_inputChecks.load(),g_initReason.load(),stats.textures,stats.bytes/1048576.0,g_draws,g_idleFrames,g_fenceWaits,g_skipped,g_pool.Used(),g_pool.Capacity(),stats.descriptorWaits,g_descriptorFull);
    static UINT64 earlyLogged = 0;
    const UINT64 early = g_triggerEarly.load(std::memory_order_relaxed);
    if (early != earlyLogged) { earlyLogged = early; Trace("TRIGGER_QUICK_RELEASE", "early=%llu", static_cast<unsigned long long>(early)); }
}
} // namespace ew
