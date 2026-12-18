//  打字. Included by abyss_window_runtime.inc.
//
// Our pages' text fields (搜索, 方案 / 器皿 / 天赋预设 names, 深渊 sets) read UiInput::text, which only WM_CHAR filled; in the game
// none came. While a field takes text (nametext::Want, sent by PollInput after each frame) every route that can carry one is
// opened, and each is counted in the ABYSS_TEXT log line when typing ends:
//   - the game's keyboard read through DirectInput is let go (Unacquire; its reads see a quiet keyboard), so Windows' own key
//     messages run again; the game takes it back itself when typing ends (Acquire on its next read);
//   - a raw-input keyboard registered with RIDEV_NOLEGACY on the game's window (or none) is registered without it, then restored;
//   - a message loop that never calls TranslateMessage gets ours for the key presses (that is what makes WM_CHAR and the IME);
//   - the IME: the game's window gets one (an input context of ours when it has none); its word goes into the field
//     (nametext::Compose), its result into the text, its word list opens under the field's caret;
//   - and when still no WM_CHAR / IME arrives for a key press, the key itself becomes the letter (ToUnicodeEx, the window's
//     keyboard layout, Shift / Caps Lock): letters and digits work even if nothing above does.
#pragma comment(lib, "imm32.lib")
#include <imm.h>
#include <windowsx.h>
#include "name_text.h"
#include <array>
#include <vector>

static BOOL(WINAPI* oTranslateMessage)(const MSG*) = nullptr;

namespace text_host {
std::atomic<bool> want{false};                      // a field takes typed text (PollInput, every frame)
std::atomic<LONG> caretX{-1}, caretY{-1}, caretH{0};  // its caret, client pixels
std::atomic<bool> loopTranslates{false};            // the game's loop called TranslateMessage for a key press
thread_local bool selfTranslate = false;
UINT wakeMsg = 0;                                   // PollInput → the window's thread: want moved
struct Counts { std::atomic<unsigned> chars{0}, ime{0}, made{0}, ours{0}, keys{0}, raw{0}, di{0}; };
Counts n;
// window thread
bool on = false, swapped = false;
HIMC ours = nullptr, prev = nullptr;
std::vector<RAWINPUTDEVICE> stripped;               // as they were before (restored when typing ends)
ULONGLONG checkAt = 0;

static void PlaceIme(HWND h) {
    const LONG x = caretX.load(), y = caretY.load(), ch = caretH.load();
    if (x < 0) return;
    const HIMC c = ImmGetContext(h);
    if (!c) return;
    COMPOSITIONFORM cf{}; cf.dwStyle = CFS_POINT; cf.ptCurrentPos = {x, y};
    ImmSetCompositionWindow(c, &cf);
    CANDIDATEFORM cand{}; cand.dwIndex = 0; cand.dwStyle = CFS_EXCLUDE; cand.ptCurrentPos = {x, y + ch}; cand.rcArea = {x, y, x + 1, y + ch};
    ImmSetCandidateWindow(c, &cand);
    ImmReleaseContext(h, c);
}
static void Legacy(HWND h, bool open) {
    UINT count = 0;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == UINT(-1) || !count) { if (!open) stripped.clear(); return; }
    std::vector<RAWINPUTDEVICE> now(count);
    if (GetRegisteredRawInputDevices(now.data(), &count, sizeof(RAWINPUTDEVICE)) == UINT(-1)) return;
    now.resize(count);
    for (const RAWINPUTDEVICE& d : now) {
        if (d.usUsagePage != 1 || d.usUsage != 6) continue;   // the keyboard
        if (open) {
            if (!(d.dwFlags & RIDEV_NOLEGACY) || (d.hwndTarget && d.hwndTarget != h)) continue;   // another window's: DirectInput's own (let go above)
            RAWINPUTDEVICE w = d; w.dwFlags &= ~(RIDEV_NOLEGACY | RIDEV_APPKEYS);
            if (RegisterRawInputDevices(&w, 1, sizeof w)) { stripped.push_back(d); ++n.raw; }
        } else {
            for (const RAWINPUTDEVICE& was : stripped)
                if (d.hwndTarget == was.hwndTarget && d.dwFlags == (was.dwFlags & ~(RIDEV_NOLEGACY | RIDEV_APPKEYS))) { RAWINPUTDEVICE r = was; RegisterRawInputDevices(&r, 1, sizeof r); }
        }
    }
    if (!open) stripped.clear();
}
static void Sync(HWND h) {
    const bool w = want.load();
    if (w && !on) {
        on = true; n.chars = n.ime = n.made = n.ours = n.keys = n.raw = n.di = 0;
        const HIMC cur = ImmGetContext(h);
        if (cur) ImmReleaseContext(h, cur);
        else {
            if (!ours) ours = ImmCreateContext();
            if (ours) { prev = ImmAssociateContext(h, ours); swapped = true; }
        }
        Legacy(h, true);
        checkAt = GetTickCount64() + 500;
        PlaceIme(h);
        Log("ABYSS_TEXT|on|ime=%s|raw_stripped=%u|loop_translates=%u", cur ? "window" : swapped ? "ours" : "none", unsigned(stripped.size()), unsigned(loopTranslates.load()));
    } else if (!w && on) {
        on = false;
        if (const HIMC c = ImmGetContext(h)) { ImmNotifyIME(c, NI_COMPOSITIONSTR, CPS_CANCEL, 0); ImmReleaseContext(h, c); }
        if (swapped) { ImmAssociateContext(h, prev); swapped = false; prev = nullptr; }
        Legacy(h, false);
        gWindowInput.Compose(L"");
        Log("ABYSS_TEXT|off|wm_char=%u|ime=%u|made=%u|our_translate=%u|legacy_keys=%u|raw_stripped=%u|di_released=%u",
            n.chars.load(), n.ime.load(), n.made.load(), n.ours.load(), n.keys.load(), n.raw.load(), n.di.load());
    } else if (on && GetTickCount64() >= checkAt) {   // a keyboard taken back meanwhile (focus came back)
        checkAt = GetTickCount64() + 500;
        Legacy(h, true);
    }
}
static std::wstring ImeString(HIMC c, DWORD which) {
    const LONG bytes = ImmGetCompositionStringW(c, which, nullptr, 0);
    if (bytes <= 0) return {};
    std::wstring s(size_t(bytes) / sizeof(wchar_t), L'\0');
    ImmGetCompositionStringW(c, which, s.data(), DWORD(bytes));
    return s;
}
// hkWndProc, while typing: the IME's messages are ours (the game never sees them); true = handled, *result set
static bool Message(HWND h, UINT msg, WPARAM wp, LPARAM lp, LRESULT* result) {
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        ++n.keys;
        if (wp == VK_PROCESSKEY) gWindowInput.MarkText();   // the IME has the key: its result comes as text
        if (!loopTranslates.load()) {   // the loop makes no WM_CHAR / IME messages: ours
            MSG m{}; m.hwnd = h; m.message = msg; m.wParam = wp; m.lParam = lp; m.time = GetMessageTime();
            const DWORD p = GetMessagePos(); m.pt = {GET_X_LPARAM(p), GET_Y_LPARAM(p)};
            selfTranslate = true; TranslateMessage(&m); selfTranslate = false;
            ++n.ours;
        }
        return false;
    }
    switch (msg) {
    case WM_IME_SETCONTEXT: *result = DefWindowProcW(h, msg, wp, lp & ~LPARAM(ISC_SHOWUICOMPOSITIONWINDOW)); return true;   // the field shows the word
    case WM_IME_STARTCOMPOSITION: gWindowInput.MarkText(); PlaceIme(h); *result = 0; return true;
    case WM_IME_COMPOSITION:
        if (const HIMC c = ImmGetContext(h)) {
            if (lp & GCS_RESULTSTR) { const std::wstring r = ImeString(c, GCS_RESULTSTR); gWindowInput.Ime(r); n.ime += unsigned(r.size()); }
            if (lp & GCS_COMPSTR) gWindowInput.Compose(ImeString(c, GCS_COMPSTR));
            else if (lp & GCS_RESULTSTR) gWindowInput.Compose(L"");
            ImmReleaseContext(h, c);
        }
        PlaceIme(h);
        *result = 0; return true;
    case WM_IME_ENDCOMPOSITION: gWindowInput.Compose(L""); *result = 0; return true;
    case WM_IME_CHAR: *result = 0; return true;   // its result came with WM_IME_COMPOSITION
    case WM_IME_NOTIFY:
        if (wp == IMN_OPENCANDIDATE || wp == IMN_CHANGECANDIDATE) PlaceIme(h);
        *result = DefWindowProcW(h, msg, wp, lp); return true;
    case WM_IME_REQUEST: case WM_IME_CONTROL: case WM_IME_SELECT: case WM_IME_KEYDOWN: case WM_IME_KEYUP:
        *result = DefWindowProcW(h, msg, wp, lp); return true;
    }
    return false;
}
// the game's DirectInput keyboard (its own thread): let go while typing, taken back after; the game sees a quiet keyboard
static bool released = false;   // game input thread only
static IDirectInputDevice8W* releasedDev = nullptr;
static bool KeyboardRead(IDirectInputDevice8W* dev) {   // true: typing, the read is to be answered empty
    if (want.load()) {
        if (dev->Unacquire() == DI_OK) { ++n.di; released = true; releasedDev = dev; }
        return true;
    }
    if (released && releasedDev == dev) { released = false; releasedDev = nullptr; dev->Acquire(); }
    return false;
}
// PollInput: the key presses of this frame as letters, when no WM_CHAR / IME has come for them. A letter waits 150 ms for
// the message route; after two letters with none it goes at once (the route is dead).
struct Made { std::wstring pending; ULONGLONG at = 0; int misses = 0; };
static Made made;
static void MadeReset() { made.pending.clear(); }
static wchar_t KeyChar(int vk, HKL layout) {
    BYTE state[256]{};
    auto down = [](int k) { return (oGetAsyncKeyState ? oGetAsyncKeyState(k) : GetAsyncKeyState(k)) & 0x8000; };
    if (down(VK_CONTROL) || down(VK_MENU) || down(VK_LWIN) || down(VK_RWIN)) return 0;
    if (down(VK_SHIFT)) state[VK_SHIFT] = 0x80;
    if ((oGetKeyState ? oGetKeyState(VK_CAPITAL) : GetKeyState(VK_CAPITAL)) & 1) state[VK_CAPITAL] = 1;
    wchar_t out[4]{};
    const int r = ToUnicodeEx(UINT(vk), MapVirtualKeyExW(UINT(vk), MAPVK_VK_TO_VSC, layout), state, out, 4, 4 /* keep the dead-key state */, layout);
    return r == 1 && out[0] >= 0x20 && out[0] != 0x7f ? out[0] : 0;
}
static bool Printable(int vk) {
    return vk == VK_SPACE || (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE && vk != VK_SEPARATOR) ||
           (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
}
static std::wstring MadeText(const std::array<bool, 256>& pressed, bool typing) {
    if (!typing || gWindowInput.TextSeen()) { MadeReset(); return {}; }
    const ULONGLONG now = GetTickCount64();
    const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(gHwnd, nullptr));
    for (int vk = 1; vk < 256; ++vk)
        if (pressed[vk] && Printable(vk))
            if (const wchar_t c = KeyChar(vk, layout)) { if (made.pending.empty()) made.at = now; made.pending += c; }
    std::wstring out;
    if (!made.pending.empty() && (made.misses >= 2 || now - made.at >= 150)) {
        out.swap(made.pending);
        ++made.misses;
        n.made += unsigned(out.size());
    }
    return out;
}
}  // namespace text_host

static BOOL WINAPI hkTranslateMessage(const MSG* m) {
    if (m && !text_host::selfTranslate && (m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN) && m->hwnd == gHwnd) text_host::loopTranslates = true;
    return oTranslateMessage(m);
}
