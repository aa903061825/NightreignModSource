// Included after the production input globals/originals; fixtures use this same body.
#include "input_release_guard.h"
#include "key_capture.h"
#include "text_input_host.inc"   //  打字
// ------------------------------------------------------------------ input hooks (mute the game)
//at 选角 the game's map key (KeyAssignParam row 2: M, pad 2012 = View; there it opens 原版「默认一览」, the vessel
// presets our relics replaced) opens 查看 instead and the game never sees it. Its prompt reads 遗物与天赋 (select_fmg.ps1).
// Set every frame by dll_main (选角 up, 查看 bound); a key rebound in the game's own settings is not followed.
static std::atomic<bool> gSelectMapKey{false};
// 查看's key hint is up (选角 / the map in a run): the pad is read so the hint can hide for it, the mouse at 选角 for its click.
static std::atomic<bool> gKeyHintUp{false};
//  潜在能力 刷新's control is up (reroll_ui.h): the mouse is read for its hover and click; the game still gets it all.
static std::atomic<bool> gRerollUp{false};
static std::atomic<bool> gForgeUp{false};   // the forge menu's 重随已有词条 switch is up (forge_ui.h; gRerollUp is set with it): 4 / L3 are read
static std::atomic<bool> gTossUp{false};   // 深渊投掷's hint is up (toss_hint.h): the pad is read for whose key it shows
//   (RT = 重击 and 地图放大): RB / RT as the game
// got them from our hooks. One held for 20 s while no screen of ours owns input is logged once (ABYSS_PAD_HELD), with what
// our own read of the pad says and who sits around us on Steam Input's getters; ABYSS_PAD_HELD_END when it lets go.
namespace pad_held {
enum { kSteam, kXInput, kPaths };
enum { kRB, kRT, kKeys };
struct Key { std::atomic<ULONGLONG> since{0}, seen{0}; };
static Key gKeys[kPaths][kKeys];
static void Game(int path, int key, bool down) {
    Key& k = gKeys[path][key];
    const ULONGLONG now = GetTickCount64();
    if (!down) k.since.store(0, std::memory_order_relaxed);
    else if (!k.since.load(std::memory_order_relaxed)) k.since.store(now, std::memory_order_relaxed);
    k.seen.store(now, std::memory_order_relaxed);
}
static void Game(int path, bool rb, bool rt) { Game(path, kRB, rb); Game(path, kRT, rt); }
}  // namespace pad_held
//  our own pad reads pass the mutes below. Newer Windows builds ship an xinput1_3.dll (192 KB, 2026) that, like
// xinput9_1_0 (LoadLibraryExW XInput1_4.dll + GetProcAddress), calls xinput1_4's XInputGetState, the export MuteGameXInput
// patches: while one of our screens owned input our reader got the game's zeros (players' diags: LAN / no Steam Input, every
// screen of ours dead to the pad, the native list fine). Those shims call it on the caller's thread.
static thread_local bool tOwnPadRead = false;   // set around PollInput's reads
// The game's xinput1_4 is only patched once it is seen to carry the pad (see MuteGameXInput).
static DWORD WINAPI hkXGetState(DWORD idx, XINPUT_STATE* st) {
    DWORD r = oXGetState(idx, st);
    if (tOwnPadRead) return r;
    if (r == ERROR_SUCCESS && InputBlocked()) { DWORD pkt = st->dwPacketNumber; memset(st, 0, sizeof *st); st->dwPacketNumber = pkt; }
    else if (r == ERROR_SUCCESS && gSelectMapKey) st->Gamepad.wButtons &= ~XINPUT_GAMEPAD_BACK;
    if (r == ERROR_SUCCESS && st) pad_held::Game(pad_held::kXInput, (st->Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0, st->Gamepad.bRightTrigger > 128);
    return r;
}
static DWORD WINAPI hkXGetStateEx(DWORD idx, XINPUT_STATE* st) {
    DWORD r = oXGetStateEx(idx, st);
    if (tOwnPadRead) return r;
    if (r == ERROR_SUCCESS && InputBlocked()) { DWORD pkt = st->dwPacketNumber; memset(st, 0, sizeof *st); st->dwPacketNumber = pkt; }
    else if (r == ERROR_SUCCESS && gSelectMapKey) st->Gamepad.wButtons &= ~XINPUT_GAMEPAD_BACK;
    if (r == ERROR_SUCCESS && st) pad_held::Game(pad_held::kXInput, (st->Gamepad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0, st->Gamepad.bRightTrigger > 128);
    return r;
}
// DirectInput pads (DualShock/DualSense without Steam Input) arrive through the same
// GetDeviceState. The UI reads their real buttons; while it owns input the game sees the
// pad at rest: axes as they were before blocking (zero is full deflection on 0..65535
// ranges), no buttons, POV centred.
struct DiPadSnapshot { std::atomic<ULONGLONG> at{0}; std::atomic<DWORD> buttons{0}, pov{0xFFFFFFFF}; std::atomic<bool> sony{false}; };
static DiPadSnapshot gDiPad;
static IDirectInputDevice8W* gDiPadDevice = nullptr;  // game input thread only
static DIJOYSTATE gDiPadRest{};
static bool gDiPadRestSeen = false;
static void CaptureDiPad(IDirectInputDevice8W* dev, const DIJOYSTATE& s, bool blocked) {
    if (gDiPadDevice != dev) {
        DIDEVICEINSTANCEW info{}; info.dwSize = sizeof info;
        gDiPad.sony = SUCCEEDED(dev->GetDeviceInfo(&info)) && LOWORD(info.guidProduct.Data1) == 0x054C;
        gDiPadDevice = dev; gDiPadRestSeen = false;
    }
    DWORD buttons = 0;
    for (int i = 0; i < 32; ++i) if (s.rgbButtons[i] & 0x80) buttons |= 1u << i;
    gDiPad.buttons = buttons; gDiPad.pov = s.rgdwPOV[0]; gDiPad.at = GetTickCount64();
    if (!blocked) { gDiPadRest = s; gDiPadRestSeen = true; }
}
static HRESULT STDMETHODCALLTYPE hkDIGetState(IDirectInputDevice8W* dev, DWORD cb, LPVOID data) {
    if (cb == 256 && data && text_host::KeyboardRead(dev)) { memset(data, 0, cb); return DI_OK; }   //  typing: the keyboard let go
    HRESULT r = oDIGetState(dev, cb, data);
    if (FAILED(r) || !data) return r;
    const bool blocked = InputBlocked();
    if (cb == sizeof(DIJOYSTATE) || cb == sizeof(DIJOYSTATE2)) {
        auto* pad = static_cast<DIJOYSTATE*>(data);
        CaptureDiPad(dev, *pad, blocked);
        if (blocked) {
            if (gDiPadRestSeen && gDiPadDevice == dev)
                memcpy(pad, &gDiPadRest, offsetof(DIJOYSTATE, rgdwPOV));  // axes and sliders
            for (DWORD& pov : pad->rgdwPOV) pov = 0xFFFFFFFF;
            memset(pad->rgbButtons, 0, sizeof pad->rgbButtons);
            if (cb == sizeof(DIJOYSTATE2)) memset(static_cast<DIJOYSTATE2*>(data)->rgbButtons, 0, sizeof(DIJOYSTATE2::rgbButtons));
        } else if (gSelectMapKey) {   // View: share and the touchpad on a Sony pad, else index 6 (DiPadButtons' order)
            if (gDiPad.sony) pad->rgbButtons[8] = pad->rgbButtons[13] = 0; else pad->rgbButtons[6] = 0;
        }
    } else if (blocked) memset(data, 0, cb);
    else if (cb == 256 && gSelectMapKey) static_cast<BYTE*>(data)[DIK_M] = 0;   // the keyboard
    return r;
}
// Sony DInput order: square, cross, circle, triangle, L1, R1, L2, R2, share, options, L3, R3, PS, touchpad.
// The touchpad is View too: Steam Input's PlayStation layouts put the game's View there.
// Others follow the XInput-style order: A, B, X, Y, LB, RB, back, start.
static WORD DiPadButtons(bool& lt, bool& rt) {
    lt = rt = false;
    if (GetTickCount64() - gDiPad.at.load() > 500) return 0;
    const DWORD b = gDiPad.buttons.load(), pov = gDiPad.pov.load();
    auto on = [&](int i) { return ((b >> i) & 1) != 0; };
    WORD w = 0;
    struct Map { int button; WORD bit; };
    static constexpr Map sony[] = {{1, XINPUT_GAMEPAD_A}, {2, XINPUT_GAMEPAD_B}, {0, XINPUT_GAMEPAD_X}, {3, XINPUT_GAMEPAD_Y},
        {4, XINPUT_GAMEPAD_LEFT_SHOULDER}, {5, XINPUT_GAMEPAD_RIGHT_SHOULDER}, {8, XINPUT_GAMEPAD_BACK}, {9, XINPUT_GAMEPAD_START},
        {10, XINPUT_GAMEPAD_LEFT_THUMB}, {11, XINPUT_GAMEPAD_RIGHT_THUMB}, {13, XINPUT_GAMEPAD_BACK}};
    static constexpr Map other[] = {{0, XINPUT_GAMEPAD_A}, {1, XINPUT_GAMEPAD_B}, {2, XINPUT_GAMEPAD_X}, {3, XINPUT_GAMEPAD_Y},
        {4, XINPUT_GAMEPAD_LEFT_SHOULDER}, {5, XINPUT_GAMEPAD_RIGHT_SHOULDER}, {6, XINPUT_GAMEPAD_BACK}, {7, XINPUT_GAMEPAD_START},
        {8, XINPUT_GAMEPAD_LEFT_THUMB}, {9, XINPUT_GAMEPAD_RIGHT_THUMB}};
    const bool isSony = gDiPad.sony.load();
    for (const Map& m : isSony ? std::span<const Map>(sony) : std::span<const Map>(other)) if (on(m.button)) w |= m.bit;
    if (isSony) { lt = on(6); rt = on(7); }
    if (LOWORD(pov) != 0xFFFF) {
        if (pov >= 31500 || pov <= 4500) w |= XINPUT_GAMEPAD_DPAD_UP;
        if (pov >= 4500 && pov <= 13500) w |= XINPUT_GAMEPAD_DPAD_RIGHT;
        if (pov >= 13500 && pov <= 22500) w |= XINPUT_GAMEPAD_DPAD_DOWN;
        if (pov >= 22500 && pov <= 31500) w |= XINPUT_GAMEPAD_DPAD_LEFT;
    }
    return w;
}
// gSelectMapKey: the keyboard's M presses are taken out (its releases still go, so nothing is left held).
static DWORD DropSelectMapKey(IDirectInputDevice8W* dev, DWORD cb, LPDIDEVICEOBJECTDATA data, DWORD count) {
    if (!gSelectMapKey || !dev || !data || count == 0 || cb < offsetof(DIDEVICEOBJECTDATA, dwSequence) + sizeof(DWORD)) return count;
    release_guard::DiProbe probe;
    const release_guard::Device* d = release_guard::Find(dev, probe);
    if (!d || d->type.load(std::memory_order_relaxed) != DI8DEVTYPE_KEYBOARD) return count;
    auto* bytes = reinterpret_cast<BYTE*>(data);
    DWORD kept = 0;
    for (DWORD i = 0; i < count; ++i) {
        auto* e = reinterpret_cast<DIDEVICEOBJECTDATA*>(bytes + std::size_t(i) * cb);
        if (e->dwOfs == DIK_M && (e->dwData & 0x80)) continue;
        if (kept != i) std::memmove(bytes + std::size_t(kept) * cb, e, cb);
        ++kept;
    }
    return kept;
}
static HRESULT STDMETHODCALLTYPE hkDIGetData(IDirectInputDevice8W* dev, DWORD cb, LPDIDEVICEOBJECTDATA data, LPDWORD inout, DWORD flags) {
    {   //  typing: the keyboard let go (it reads as quiet)
        release_guard::DiProbe probe;
        const release_guard::Device* d = dev ? release_guard::Find(dev, probe) : nullptr;
        if (d && d->type.load(std::memory_order_relaxed) == DI8DEVTYPE_KEYBOARD && text_host::KeyboardRead(dev)) { if (inout) *inout = 0; return DI_OK; }
    }
    HRESULT r = oDIGetData(dev, cb, data, inout, flags);
    // Drained but not delivered while we own input, except the release of a key whose press the game already
    // had (input_release_guard.h): dropping it left the game holding that key (R1) until it was pressed again.
    if (SUCCEEDED(r) && inout) *inout = release_guard::FilterDeviceData(dev, cb, data, *inout, flags, InputBlocked(), release_guard::DiProbe{});
    if (SUCCEEDED(r) && inout) *inout = DropSelectMapKey(dev, cb, data, *inout);
    return r;
}
static BOOL WINAPI hkGetKeyboardState(PBYTE keys) {
    BOOL r = oGetKeyboardState(keys);
    if (r && InputBlocked()) memset(keys, 0, 256);
    else if (r && gSelectMapKey) keys['M'] = 0;
    return r;
}
static SHORT ReadUiAsyncKeyState(int vk) {
    // PollInput owns a separate copy. Calling the muted export here would make
    // its polling fallback blind while the settings screen owns input.
    return oGetAsyncKeyState ? oGetAsyncKeyState(vk) : GetAsyncKeyState(vk);
}
static SHORT WINAPI hkGetAsyncKeyState(int vk) {
    const SHORT state = oGetAsyncKeyState(vk);
    return InputBlocked() ? 0 : state;
}
static SHORT WINAPI hkGetKeyState(int vk) {
    const SHORT state = oGetKeyState(vk);
    return InputBlocked() ? 0 : state;
}
static BOOL WINAPI hkSetCursorPos(int x, int y) { return (gUiVisible||gUiHandoff||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput) ? TRUE : oSetCursorPos(x, y); }
static BOOL WINAPI hkClipCursor(const RECT* r) { return (gUiVisible||gUiHandoff||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput) ? oClipCursor(nullptr) : oClipCursor(r); }

// The native menu behind our screen hit-tests the polled cursor even with mouse
// messages muted; moving over its rows played their hover sound. Hold
// the position it last saw while we own input; our own reads use the original.
static std::atomic<bool> gCursorHeld{false};
static std::atomic<LONG64> gHeldCursor{0};
static BOOL HeldCursor(GetCursorPosFn original, LPPOINT point) {
    if (!original) return FALSE;
    if (!point || !InputBlocked()) { gCursorHeld = false; return original(point); }
    if (!gCursorHeld.load()) {
        POINT now{};
        if (!original(&now)) return FALSE;
        gHeldCursor = (LONG64(now.x) << 32) | LONG64(ULONG(now.y));
        gCursorHeld = true;
    }
    const LONG64 held = gHeldCursor.load();
    point->x = LONG(held >> 32); point->y = LONG(ULONG(held & 0xffffffff));
    return TRUE;
}
static BOOL WINAPI hkGetCursorPos(LPPOINT point) { return HeldCursor(oGetCursorPos, point); }
static BOOL WINAPI hkGetPhysicalCursorPos(LPPOINT point) { return HeldCursor(oGetPhysicalCursorPos, point); }
static bool ClientCursor(HWND h,POINT& point){
    const BOOL read=oGetCursorPos?oGetCursorPos(&point):GetCursorPos(&point);
    return read&&ScreenToClient(h,&point);
}
static UINT ReadUiRawInputData(HRAWINPUT input, UINT command, LPVOID data, PUINT bytes, UINT header) {
    return oGetRawInputData ? oGetRawInputData(input, command, data, bytes, header) :
                             GetRawInputData(input, command, data, bytes, header);
}
static void PreserveRawInput(const RAWINPUT* input, UINT bytes, HWND h) {
    if (!(gUiVisible || gSortieFocused || gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput) || bytes < sizeof(RAWINPUTHEADER) ||
        input->header.dwSize > bytes || input->header.dwSize < sizeof(RAWINPUTHEADER)) return;
    const auto now = GetTickCount64();
    if (input->header.dwType == RIM_TYPEMOUSE && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWMOUSE)) {
        const auto flags = input->data.mouse.usButtonFlags;
        POINT point{}; const bool hasPoint = ClientCursor(h, point);
        if (flags & RI_MOUSE_LEFT_BUTTON_DOWN) gWindowInput.Mouse(true, true, now, hasPoint ? &point : nullptr);
        if (flags & RI_MOUSE_LEFT_BUTTON_UP) gWindowInput.Mouse(false, true, now, nullptr);
        if (flags & RI_MOUSE_RIGHT_BUTTON_DOWN) gWindowInput.Key(VK_RBUTTON, true, true, now);
        if (flags & RI_MOUSE_RIGHT_BUTTON_UP) gWindowInput.Key(VK_RBUTTON, false, true, now);
        if (flags & RI_MOUSE_WHEEL) gWindowInput.Wheel(static_cast<SHORT>(input->data.mouse.usButtonData), true, now);
    } else if (input->header.dwType == RIM_TYPEKEYBOARD && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD)) {
        const auto& key = input->data.keyboard;
        gWindowInput.Key(key.VKey, (key.Flags & RI_KEY_BREAK) == 0, true, now);
    }
}
// DirectInput（dinput8 的 DIEmWin）的键盘、鼠标也从这里读：只问大小的那次照实回答；读数据时接管中只放它收到过按下的键的松开
// （input_release_guard.h FilterRaw， Q 键锁定）。
static UINT WINAPI hkGetRawInputData(HRAWINPUT input, UINT command, LPVOID data, PUINT bytes, UINT header) {
    const UINT result = oGetRawInputData(input, command, data, bytes, header);
    if (result == UINT(-1) || command != RID_INPUT || !data) return result;
    const bool blocked = InputBlocked();
    if (result >= sizeof(RAWINPUTHEADER) && release_guard::FilterRaw(static_cast<RAWINPUT*>(data), result, blocked)) return result;
    if (blocked) {
        // Our WndProc reads the original directly before it disposes WM_INPUT.
        // Preserve the original error/size contract when unblocked, and hide a
        // successful packet from callers that bypass the window-message route.
        if (data && result) memset(data, 0, result);
        if (bytes) *bytes = 0;
        return 0;
    }
    return result;
}
static UINT WINAPI hkGetRawInputBuffer(PRAWINPUT data, PUINT bytes, UINT header) {
    const UINT capacity = bytes ? *bytes : 0;
    const UINT result = oGetRawInputBuffer(data, bytes, header);
    if (result != UINT(-1) && InputBlocked()) {
        // Buffered reads remove WM_INPUT packets. Retain them for our UI before
        // draining them from the native caller, including down/up within a frame.
        if (data) {
            UINT offset = 0;
            for (UINT i = 0; i < result && offset <= capacity && capacity - offset >= sizeof(RAWINPUTHEADER); ++i) {
                auto* input = reinterpret_cast<const RAWINPUT*>(reinterpret_cast<const BYTE*>(data) + offset);
                const UINT size = input->header.dwSize;
                if (size < sizeof(RAWINPUTHEADER) || size > capacity - offset) break;
                PreserveRawInput(input, size, gHwnd);
                // Native x64 RAWINPUT blocks use pointer-sized alignment. Some
                // SDK NEXTRAWINPUTBLOCK definitions require an undeclared QWORD.
                const uint64_t next = (uint64_t(offset) + size + sizeof(void*) - 1) & ~uint64_t(sizeof(void*) - 1);
                if (next <= offset || next > capacity) break;
                offset = static_cast<UINT>(next);
            }
            if (capacity) memset(data, 0, capacity);
        }
        if (bytes) *bytes = 0;
        return 0;
    }
    return result;
}
static LRESULT CALLBACK hkWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    //接管开关变了、失焦、重新拿到焦点：游戏的鼠标键按住位和线程键状态跟实际对齐（input_release_guard.h SyncMouse）
    release_guard::BeforeMessage(h, msg, wp, InputBlocked(), release_guard::WinSys{oGetAsyncKeyState, oGetKeyboardState},
        [&](UINT m, WPARAM w, LPARAM l) { release_guard::Delivered(m, w); CallWindowProcW(gOrigWndProc, h, m, w, l); });
    //  打字: a field takes text (text_input_host.inc): the IME and the key messages on, its messages ours
    if (text_host::wakeMsg && msg == text_host::wakeMsg) { text_host::Sync(h); return 0; }
    if (text_host::on || text_host::want.load()) {
        text_host::Sync(h);
        LRESULT r = 0;
        if (text_host::on && text_host::Message(h, msg, wp, lp, &r)) return r;
    }
    // Keep a private copy for the screen that owns input. RIDEV_NOLEGACY does
    // not send WM_LBUTTONDOWN, and a short raw down/up can finish between frames.
    if(gUiVisible||gSortieFocused||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput){
        const auto now=GetTickCount64();
        if(msg==WM_INPUT){
        RAWINPUT input{};UINT bytes=sizeof input;
        const UINT read = ReadUiRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER));
        if(read!=UINT(-1)) PreserveRawInput(&input, read, h);
        }else if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP||msg==WM_LBUTTONDBLCLK){
            POINT point{static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};
            gWindowInput.Mouse(msg!=WM_LBUTTONUP,false,now,&point);
        }else if(msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN||msg==WM_KEYUP||msg==WM_SYSKEYUP){
            gWindowInput.Key(static_cast<int>(wp),msg==WM_KEYDOWN||msg==WM_SYSKEYDOWN,false,now);
        }else if(msg==WM_MOUSEWHEEL){gWindowInput.Wheel(GET_WHEEL_DELTA_WPARAM(wp),false,now);}
        else if(msg==WM_RBUTTONDOWN||msg==WM_RBUTTONUP||msg==WM_RBUTTONDBLCLK){gWindowInput.Key(VK_RBUTTON,msg!=WM_RBUTTONUP,false,now);}
        else if(msg==WM_CHAR){gWindowInput.Char(static_cast<wchar_t>(wp));if(text_host::on)++text_host::n.chars;}   // 深渊 set names, 遗物 / 天赋树 search and names (every screen of ours)
    }
    // F10 is the LAN list key; Windows would also take it as the menu key and stall the window.
    if (gLanRunning && gLanPanelVk == VK_F10 && (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) && wp == VK_F10) return 0;
    if (InputBlocked()) {
        switch (msg) {
        case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: case WM_CHAR: case WM_SYSCHAR:
        case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP:
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MOUSEWHEEL: case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK: case WM_XBUTTONDBLCLK:
        case WM_MOUSEHWHEEL:
            if (release_guard::PassWhileBlocked(msg, wp)) break;  // the game saw this key go down: its release goes through
            return 0;
        case WM_INPUT:  // keep raw input away from the game while the screen is up
            return DefWindowProcW(h, msg, wp, lp);
        case WM_SETCURSOR:
            if (gUiVisible || gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput) { SetCursor(nullptr); return TRUE; }  // ImGui draws its own cursor
            break;
        }
    }
    release_guard::Delivered(msg, wp);
    return CallWindowProcW(gOrigWndProc, h, msg, wp, lp);
}

// Pad diagnostics. A player's pad did nothing on 永夜设置 and
// 命运轮盘 while the game itself took it; a pad that never reaches our screens left no trace in this log.
// ABYSS_PAD|open: what each pad path sees when one of our screens starts taking input. ABYSS_PAD|close: what
// came through while it was up. At most kOpens screens per process, a few reads each, nothing per frame but counters.
namespace pad_diag {
constexpr unsigned kOpens = 60;
struct State {
    bool owning = false; unsigned opens = 0, screens = 0; ULONGLONG since = 0;
    unsigned frames = 0, background = 0, xinput = 0, steam = 0, dinput = 0, lan = 0, padPresses = 0, keyPresses = 0, clicks = 0;
};
static State g;
static unsigned Screens() {   // 1 永夜设置, 2 出击列表, 4 局域网列表, 8 命运轮盘, 16 致谢／天赋树, 32 本局诅咒
    return (gUiVisible ? 1u : 0u) | (gSortieVisible ? 2u : 0u) | (gLanOwnsInput ? 4u : 0u) | (gLotteryOwnsInput ? 8u : 0u) | (gCreditsOwnsInput ? 16u : 0u) |
           (gRunOwnsInput ? 32u : 0u);
}
static void Utf8(const wchar_t* w, char* out, size_t n) {
    out[0] = 0;
    if (w && WideCharToMultiByte(CP_UTF8, 0, w, -1, out, int(n), nullptr, nullptr) <= 0) out[0] = 0;
    for (char* c = out; *c; ++c) if (*c == '|' || *c == '\r' || *c == '\n') *c = '_';
}
static void BaseName(const wchar_t* path, char* out, size_t n) {
    const wchar_t* b = path;
    for (const wchar_t* c = path; *c; ++c) if (*c == L'\\' || *c == L'/') b = c + 1;
    Utf8(b, out, n);
}
static void ReaderName(char* out, size_t n) {
    snprintf(out, n, "none");
    HMODULE m = nullptr; wchar_t path[MAX_PATH]{};
    if (gPadRead && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(gPadRead), &m) && GetModuleFileNameW(m, path, MAX_PATH)) BaseName(path, out, n);
}
static void ForegroundName(char* out, size_t n) {   // the window that has the keyboard instead of the game
    snprintf(out, n, "none");
    const HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w || !GetWindowThreadProcessId(w, &pid)) return;
    snprintf(out, n, "pid%lu", pid);
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[MAX_PATH]{}; DWORD len = MAX_PATH;
        if (QueryFullProcessImageNameW(p, 0, path, &len)) BaseName(path, out, n);
        CloseHandle(p);
    }
}
static unsigned Slots(XGetStateFn fn) {   // connected XInput slots as bits; empty slots are slow, so only here
    unsigned bits = 0;
    for (DWORD i = 0; fn && i < XUSER_MAX_COUNT; ++i) { XINPUT_STATE s{}; if (fn(i, &s) == ERROR_SUCCESS) bits |= 1u << i; }
    return bits;
}
static void Open(bool foreground) {
    char reader[64], fg[96] = "game";
    ReaderName(reader, sizeof reader);
    if (!foreground) ForegroundName(fg, sizeof fg);
    const unsigned ours = Slots(gPadRead);
    int game = -1;   // -1: the game has no xinput1_4 loaded
    if (const HMODULE xi = GetModuleHandleW(L"xinput1_4.dll"))
        if (const auto fn = reinterpret_cast<XGetStateFn>(GetProcAddress(xi, "XInputGetState"))) game = int(Slots(fn));
    int handles = -1, controllers = -1, active = -1;   // -1: Steam Input not hooked / not asked
    if (gSteamPad.Ready()) {
        handles = gSteamPad.Resolve() ? 1 : 0;
        std::uint64_t pads[16]{};
        controllers = gSteamPad.controllers ? gSteamPad.controllers(gSteamPad.self, pads) : -1;
        if (handles == 1 && controllers > 0) {   // the game's action set is live on the first pad when the action is active
            steam_input::Digital d{};
            gSteamPad.digital(gSteamPad.self, &d, pads[0], gSteamPad.buttons[0]);
            active = d.active ? 1 : 0;
        }
    }
    int lanPad = -1;   // -1: no LAN bridge, 0: no pad on it, else its kind (1 PlayStation, 2 Nintendo, 3 other)
    if (gLanPad) { XINPUT_STATE s{}; int kind = 0; lanPad = gLanPad(&s, &kind) == ERROR_SUCCESS ? kind : 0; }
    const ULONGLONG diAt = gDiPad.at.load();
    const long long diAge = diAt ? static_cast<long long>(GetTickCount64() - diAt) : -1;
    Log("ABYSS_PAD|open|n=%u|screens=%u|foreground=%s|reader=%s|xinput_slots=%X|game_xinput_slots=%d|game_xinput_muted=%u|steam_hooked=%u|steam_handles=%d|steam_controllers=%d|steam_action_active=%d|dinput_age_ms=%lld|dinput_sony=%u|steam_type=%d|lan_pad=%d",
        g.opens, g.screens, fg, reader, ours, game, oXGetState ? 1u : 0u, gSteamPad.Ready() ? 1u : 0u, handles, controllers, active, diAge, gDiPad.sony.load() ? 1u : 0u,
        gSteamPad.type ? gSteamPad.lastType : -2, lanPad);
}
static void Frame(bool foreground, int source, bool padPress, bool keyPress, bool click) {
    const unsigned screens = Screens();
    if (screens && !g.owning) {
        const unsigned opens = g.opens + 1;
        g = State{}; g.owning = true; g.opens = opens; g.screens = screens; g.since = GetTickCount64();
        if (opens <= kOpens) Open(foreground);
    } else if (!screens && g.owning) {
        g.owning = false;
        if (g.opens <= kOpens)
            Log("ABYSS_PAD|close|n=%u|screens=%u|ms=%llu|frames=%u|background=%u|xinput=%u|steam=%u|dinput=%u|lan=%u|pad_presses=%u|key_presses=%u|clicks=%u",
                g.opens, g.screens, static_cast<unsigned long long>(GetTickCount64() - g.since), g.frames, g.background,
                g.xinput, g.steam, g.dinput, g.lan, g.padPresses, g.keyPresses, g.clicks);
    }
    if (!g.owning) return;
    g.screens |= screens;
    ++g.frames;
    if (!foreground) ++g.background;
    if (source == 1) ++g.xinput; else if (source == 2) ++g.steam; else if (source == 3) ++g.dinput; else if (source == 4) ++g.lan;
    if (padPress) ++g.padPresses;
    if (keyPress) ++g.keyPresses;
    if (click) ++g.clicks;
}
}  // namespace pad_diag
//  (pad_held above): once a second from PollInput. ownRB / ownRT: our own read of the pad this frame (-1 none), from
// own_source (pad_diag's numbering); top / below: the modules over and under our Steam Input getter for that key.
namespace pad_held {
static void ModuleOf(const void* at, char* out, size_t n) {
    snprintf(out, n, "none");
    HMODULE m = nullptr; wchar_t path[MAX_PATH]{};
    if (at && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(at), &m) &&
        GetModuleFileNameW(m, path, MAX_PATH)) pad_diag::BaseName(path, out, n);
}
static void Report(int ownRB, int ownRT, int source) {
    static ULONGLONG next = 0, reported[kPaths][kKeys]{};
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 1000;
    static const char* const kPathName[kPaths] = {"steam", "xinput"};
    static const char* const kKeyName[kKeys] = {"RB", "RT"};
    for (int p = 0; p < kPaths; ++p) for (int k = 0; k < kKeys; ++k) {
        const ULONGLONG since = gKeys[p][k].since.load(std::memory_order_relaxed), seen = gKeys[p][k].seen.load(std::memory_order_relaxed);
        const bool live = since && seen && now - seen < 2000;   // the game still reads it held
        ULONGLONG& r = reported[p][k];
        if (r && (!live || since != r)) { Log("ABYSS_PAD_HELD_END|path=%s|key=%s|ms=%llu", kPathName[p], kKeyName[k], static_cast<unsigned long long>(now - r)); r = 0; }
        if (r || !live || now - since < 20000 || InputBlocked()) continue;
        r = since;
        char top[64] = "n/a", below[64] = "n/a";
        if (p == kSteam && gSteamPad.Ready()) {
            ModuleOf(k == kRB ? reinterpret_cast<const void*>(gSteamPad.digital) : reinterpret_cast<const void*>(gSteamPad.analog), below, sizeof below);
            steam_input::Methods m;
            if (steam_input::Find(m) == 1) ModuleOf(m.table[k == kRB ? m.digital : m.analog], top, sizeof top);
        }
        Log("ABYSS_PAD_HELD|path=%s|key=%s|ms=%llu|own=%d|own_source=%d|top=%s|below=%s", kPathName[p], kKeyName[k],
            static_cast<unsigned long long>(now - since), k == kRB ? ownRB : ownRT, source, top, below);
    }
}
}  // namespace pad_held

// 遗物 设置 waiting for a key / a field taking text holds the shared signal (key_capture.h)
static key_capture::Holder gKeyHold;
static std::atomic<ULONGLONG> gLastBackAt{0};  // a physical back press on any screen, ours or the game's
static void PollInput(UiInput& in) {
    static POINT previousMouse{-1,-1};
    {char line[160];if(release_guard::TakeReport(line,sizeof line)){for(char* c=line;*c;++c)if(*c==' ')*c='|';Log("ABYSS_INPUT_RELEASE|%s",line);}}
    const bool foreground=GetForegroundWindow()==gHwnd;
    for(int vk:{VK_F8,VK_CONTROL,VK_SHIFT,VK_UP,VK_DOWN,VK_LEFT,VK_RIGHT,int('W'),int('S'),int('A'),int('D'),VK_RETURN,VK_SPACE,int('E'),VK_ESCAPE,int('Q'),VK_BACK,int('F'),int('R'),VK_LBUTTON,int('Z'),VK_PRIOR,int('C'),VK_NEXT,int('X'),int('V'),int('P'),int('I'),VK_RBUTTON,VK_F2,VK_DELETE,VK_OEM_4,VK_OEM_6})
        gWindowInput.Sample(vk,foreground&&(ReadUiAsyncKeyState(vk)&0x8000)!=0,GetTickCount64());
    gWindowInput.Sample(gInviteVk,foreground&&(ReadUiAsyncKeyState(gInviteVk)&0x8000)!=0,GetTickCount64());
    if(gLanRunning)gWindowInput.Sample(gLanPanelVk,foreground&&(ReadUiAsyncKeyState(gLanPanelVk)&0x8000)!=0,GetTickCount64());
    gWindowInput.Sample(gQuestVk,foreground&&(ReadUiAsyncKeyState(gQuestVk)&0x8000)!=0,GetTickCount64());   // 任务 list
    gWindowInput.Sample(gCurseVk,foreground&&(ReadUiAsyncKeyState(gCurseVk)&0x8000)!=0,GetTickCount64());   // 深渊's 本局诅咒
    if(gRecordVk)gWindowInput.Sample(gRecordVk,foreground&&(ReadUiAsyncKeyState(gRecordVk)&0x8000)!=0,GetTickCount64());   // 记录
    gWindowInput.Sample(gRelicVk,foreground&&(ReadUiAsyncKeyState(gRelicVk)&0x8000)!=0,GetTickCount64());   // 遗物
    gWindowInput.Sample('M',foreground&&(ReadUiAsyncKeyState('M')&0x8000)!=0,GetTickCount64());   // 选角's map key (gSelectMapKey)
    if(gCore.rl.Visible())   // 遗物 设置: the page's own keys, and any key a row may wait for
        for(int vk=1;vk<256;++vk)if(RelicUI::KeyCandidate(vk))gWindowInput.Sample(vk,foreground&&(ReadUiAsyncKeyState(vk)&0x8000)!=0,GetTickCount64());
    //  打字: did a field take text last frame (it stays on 150 ms: a frame without input doesn't end it); its caret
    static ULONGLONG wantAt=0;
    const nametext::Field field=nametext::TakeFrame();
    if(field.want)wantAt=GetTickCount64();
    const bool typing=wantAt&&GetTickCount64()-wantAt<150;
    if(typing!=text_host::want.load()){
        text_host::want=typing;
        if(!text_host::wakeMsg)text_host::wakeMsg=RegisterWindowMessageW(L"EldenNR.Abyss.Typing");
        if(gHwnd)PostMessageW(gHwnd,text_host::wakeMsg,0,0);
    }
    if(typing){
        RECT rc{};
        if(field.x>=0&&gHwnd&&GetClientRect(gHwnd,&rc)&&gBbW>0&&gBbH>0){
            text_host::caretX=LONG(field.x*rc.right/gBbW);text_host::caretY=LONG(field.y*rc.bottom/gBbH);text_host::caretH=LONG(field.h*rc.bottom/gBbH);
        }
        for(int vk=1;vk<256;++vk)if(text_host::Printable(vk))gWindowInput.Sample(vk,foreground&&(ReadUiAsyncKeyState(vk)&0x8000)!=0,GetTickCount64());
    }
    const auto input=gWindowInput.Drain(foreground);
    nametext::Compose()=input.compose;   // the field shows the IME's word
    auto held=[&](int vk){return input.held[vk];};
    auto edge=[&](int vk){return input.pressed[vk];};
    const bool debug=edge(VK_F8);
    if(gTestDebug&&debug){if(held(VK_CONTROL)){gForceSecondDay=true;gDebugVisible=true;}else gDebugVisible=!gDebugVisible;}
    const bool up=edge(VK_UP)|edge('W'),down=edge(VK_DOWN)|edge('S');
    const bool left=edge(VK_LEFT)|edge('A'),right=edge(VK_RIGHT)|edge('D');
    const bool confirm=edge(VK_RETURN)|edge(VK_SPACE)|edge('E'),back=edge(VK_ESCAPE)|edge('Q')|edge(VK_BACK);
    if(back)gLastBackAt=GetTickCount64();
    const bool commit=edge('F'),reset=edge('R'),click=edge(VK_LBUTTON);
    const bool catPrev=edge('Z')|edge(VK_PRIOR),catNext=edge('C')|edge(VK_NEXT);
    const bool second=edge('X'),veto=edge('V');   // 永夜 party room: 附议 / 采纳, 驳回
    // pad_diag counts this frame on either way out below.
    int diagSource=0;   // 1 xinput, 2 steam input, 3 a DirectInput pad the game polled in the last 0.5 s
    struct DiagFrame{const bool fg;const int& source;const UiInput& in;const bool keys,click;
        ~DiagFrame(){pad_diag::Frame(fg,source,in.padActive,keys,click);}}
    diagFrame{foreground,diagSource,in,up||down||left||right||confirm||back||commit||reset||catPrev||catNext||second||veto,click};
    // The teammate invitation key works with no screen of ours up; the card only shows it.
    //another MOD's page waits for a key or takes text  pressing J there
    // must not open 任务 too. The presses are still drained, so they don't fire once it ends.
    const bool hotkeys=!(key_capture::Active()&&!gKeyHold.Mine());
    in.invite=hotkeys&&edge(gInviteVk);gPadChord=false;
    in.lanPanel=hotkeys&&gLanRunning&&edge(gLanPanelVk);
    in.forgeKey=hotkeys&&gForgeUp&&edge('4');
    // until Core has the save's relics (the first time a character is in the world) these pages have nothing to
    // show, and at the title J K L ～ are letters of the save's name being typed: the press goes to the game alone.
    const bool pages=hotkeys&&(gCore.rl.CoreLoaded()||gCore.rl.Visible());
    if(hotkeys&&!pages&&(edge(gQuestVk)||edge(gCurseVk)||(gRecordVk&&edge(gRecordVk))||edge(gRelicVk))){
        static unsigned dropped=0;if(dropped<5)Log("ABYSS_PAGE_KEY_BEFORE_SAVE|n=%u",++dropped);
    }
    in.questPanel=pages&&edge(gQuestVk);
    in.runList=pages&&edge(gCurseVk);
    in.recordPanel=pages&&gRecordVk&&edge(gRecordVk);
    in.relicPanel=pages&&edge(gRelicVk);
    const bool selectKey=gSelectMapKey&&!gCore.rl.Visible();   // opens 查看, never closes it (the native list it replaces closes on back)
    if(selectKey&&edge('M'))in.relicPanel=true;
    if(up||down||left||right||confirm||back||commit||in.invite||in.lanPanel)gInvitePadHints=false;
    in.keyUsed=up||down||left||right||confirm||back||commit||reset||catPrev||catNext||in.relicPanel;
    static int wheelRemainder=0;
    if(gUiVisible||gSortieVisible||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput){
        in.up=up;in.down=down;in.left=left;in.right=right;in.confirm=confirm;in.back=back;in.commit=commit;in.reset=reset;
        in.catPrev=catPrev;in.catNext=catNext;in.second=second;in.veto=veto;
        in.aux=edge('P');in.info=edge('I');in.rclick=edge(VK_RBUTTON);in.textBack=edge(VK_BACK);in.keyEnter=edge(VK_RETURN);in.keyEsc=edge(VK_ESCAPE);
        in.rename=edge(VK_F2);in.overwrite=edge('X');in.del=edge(VK_DELETE);in.coarseLeft|=edge(VK_OEM_4);in.coarseRight|=edge(VK_OEM_6);in.text=input.text;
        in.text+=text_host::MadeText(input.pressed,typing);   // keys as letters when the game sends no WM_CHAR
        in.ctrl=held(VK_CONTROL);in.arrowUp=edge(VK_UP);in.arrowDown=edge(VK_DOWN);
        if(typing&&input.composing){   // the IME has the keys: its Enter / Esc / Backspace / arrows are not the field's
            in.textBack=in.keyEnter=in.keyEsc=false;in.up=in.down=in.left=in.right=in.arrowUp=in.arrowDown=in.confirm=in.back=false;
        }
        if(gCore.rl.Visible()){   // 遗物: its own keys (设置) for 筛选 排序 喜爱 卖出 详情; the key a waiting row takes
            in.commit=edge(gCore.rl.BindVk(RelicUI::BindFilter));in.second=edge(gCore.rl.BindVk(RelicUI::BindSort));
            in.veto=edge(gCore.rl.BindVk(RelicUI::BindFav));in.del=edge(gCore.rl.BindVk(RelicUI::BindSell));in.info=edge(gCore.rl.BindVk(RelicUI::BindInfo));
            for(int vk=1;vk<256&&!in.keyDown;++vk)if(edge(vk)&&(RelicUI::KeyCandidate(vk)||vk==VK_ESCAPE||vk==VK_BACK))in.keyDown=vk;
        }
        in.leftHeld=held(VK_LEFT)||held('A');in.rightHeld=held(VK_RIGHT)||held('D');in.upHeld=held(VK_UP)||held('W');in.downHeld=held(VK_DOWN)||held('S');in.shift=held(VK_SHIFT);in.mouseHeld=held(VK_LBUTTON);in.confirmHeld=held(VK_SPACE)||held(VK_RETURN);
        wheelRemainder+=input.wheel;in.wheel=wheelRemainder/WHEEL_DELTA;wheelRemainder%=WHEEL_DELTA;
        POINT p{};RECT rc{};
        const bool hasPoint=foreground&&ClientCursor(gHwnd,p);
        if(click&&input.clickPoint)p=input.point;
        if((hasPoint||(click&&input.clickPoint))&&GetClientRect(gHwnd,&rc)&&rc.right>0&&rc.bottom>0){
            in.mouse={p.x*float(gBbW)/rc.right,p.y*float(gBbH)/rc.bottom};in.mouseMoved=previousMouse.x>=0&&(p.x!=previousMouse.x||p.y!=previousMouse.y);in.click=click;previousMouse=p;
            if(in.click&&gUiVisible)Log("Abyss UI click: x=%.0f y=%.0f client=%d",in.mouse.x,in.mouse.y,gClient);
        }
    }else if((gKeyHintUp&&gSelectMapKey)||gRerollUp){   // 选角's hint: hover and a click open 查看; the game still gets the mouse
        wheelRemainder=0;POINT p{};RECT rc{};
        const bool hasPoint=foreground&&ClientCursor(gHwnd,p);
        if(click&&input.clickPoint)p=input.point;
        if((hasPoint||(click&&input.clickPoint))&&GetClientRect(gHwnd,&rc)&&rc.right>0&&rc.bottom>0){
            in.mouse={p.x*float(gBbW)/rc.right,p.y*float(gBbH)/rc.bottom};in.mouseMoved=previousMouse.x>=0&&(p.x!=previousMouse.x||p.y!=previousMouse.y);in.click=click;previousMouse=p;
        }
    }else{previousMouse={-1,-1};wheelRemainder=0;}
    static WORD prior=0;static bool priorLT=false,priorRT=false;XINPUT_STATE state{};
    // The first connected pad, not only slot 0. Empty slots are slow to poll, so a lost
    // pad is searched for at most once a second.
    static DWORD pad=0;static ULONGLONG nextScan=0;static int padSource=0;
    // these reads pass our own mutes (gPadRead may call the game's patched xinput1_4, see tOwnPadRead).
    const bool ownWas=tOwnPadRead;tOwnPadRead=true;
    DWORD read=foreground&&gPadRead?gPadRead(pad,&state):ERROR_DEVICE_NOT_CONNECTED;
    if(read!=ERROR_SUCCESS&&foreground&&gPadRead&&GetTickCount64()>=nextScan){
        nextScan=GetTickCount64()+1000;
        for(DWORD i=0;i<XUSER_MAX_COUNT&&read!=ERROR_SUCCESS;++i)if(i!=pad&&(read=gPadRead(i,&state))==ERROR_SUCCESS)pad=i;
    }
    // LAN mode: the pads only the emulator sees (PlayStation, Switch), from EldenNRLanSteam's SDL bridge, like XInput at any time.
    bool lan=false;int lanKind=0;
    if(read!=ERROR_SUCCESS&&foreground&&gLanPad&&gLanPad(&state,&lanKind)==ERROR_SUCCESS){read=ERROR_SUCCESS;lan=true;}
    // Pads Steam manages without an XInput device (PlayStation, Switch) are read through
    // Steam Input while our screens are up.
    bool steam=false;
    if(read!=ERROR_SUCCESS&&foreground&&(gUiVisible||gSortieVisible||gInviteListening||gLanListening||gSelectMapKey||gKeyHintUp||gRerollUp||gTossUp||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput)&&gSteamPad.Ready()&&gSteamPad.Read(state)){read=ERROR_SUCCESS;steam=true;}
    tOwnPadRead=ownWas;
    if(read==ERROR_SUCCESS&&!steam&&!lan)gPadSlot=int(pad);
    const int source=read!=ERROR_SUCCESS?0:steam?2:lan?4:1;
    if(source&&source!=padSource){padSource=source;if(steam)Log("pad: steam input type=%d",gSteamPad.lastType);else if(lan)Log("pad: lan bridge kind=%d",lanKind);else Log("pad: xinput slot %lu",pad);}
    WORD now=0;bool lt=false,rt=false;
    if(read==ERROR_SUCCESS){
        now=state.Gamepad.wButtons;
        lt=state.Gamepad.bLeftTrigger>128;rt=state.Gamepad.bRightTrigger>128;
        if(state.Gamepad.sThumbLY>16000)now|=XINPUT_GAMEPAD_DPAD_UP;if(state.Gamepad.sThumbLY< -16000)now|=XINPUT_GAMEPAD_DPAD_DOWN;
        if(state.Gamepad.sThumbLX< -16000)now|=XINPUT_GAMEPAD_DPAD_LEFT;if(state.Gamepad.sThumbLX>16000)now|=XINPUT_GAMEPAD_DPAD_RIGHT;
        in.padSony=steam?gSteamPad.sony:lan&&lanKind==1;   // hints name a PlayStation pad's buttons
    }else if(foreground){now=DiPadButtons(lt,rt);in.padSony=gDiPad.sony.load();}
    diagSource=source?source:GetTickCount64()-gDiPad.at.load()<=500?3:0;
    pad_held::Report(read==ERROR_SUCCESS?int((now&XINPUT_GAMEPAD_RIGHT_SHOULDER)!=0):-1,read==ERROR_SUCCESS?int(rt):-1,source);
    if(read!=ERROR_SUCCESS&&!now&&!lt&&!rt){prior=0;priorLT=priorRT=false;return;}
    auto pressed=[&](WORD bit){return (now&bit)&&!(prior&bit);};
    if(pressed(XINPUT_GAMEPAD_B))gLastBackAt=GetTickCount64();
    constexpr WORD sticks=XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB;   // L3+R3: the invitation key on a pad
    if((now&sticks)==sticks&&(prior&sticks)!=sticks)in.invite=gPadChord=true;
    if(gForgeUp&&pressed(XINPUT_GAMEPAD_LEFT_THUMB)&&!(now&XINPUT_GAMEPAD_RIGHT_THUMB))in.forgePad=true;
    if((now&&now!=prior)||(lt&&!priorLT)||(rt&&!priorRT))gInvitePadHints=in.padUsed=true;
    if(selectKey&&pressed(XINPUT_GAMEPAD_BACK))in.relicPanel=in.padActive=true;   // View: the panel opens with pad hints
    if(gUiVisible||gSortieVisible||gLanOwnsInput||gLotteryOwnsInput||gRunOwnsInput||gCreditsOwnsInput){
        // 遗物 设置: its pad column moves 筛选 排序 喜爱 卖出 详情 (清理非常规: the button left over) among Start X View Y
        // R3 L3 while the page is up; a stick held with the other (L3+R3, the invitation) does nothing alone
        const bool relicPad=gCore.rl.OwnsPad();   // the page, or its 保存为方案 over the 天赋树 page
        auto act=[&](WORD xbox){const WORD b=relicPad?WORD(gCore.rl.PadPhys(xbox)):xbox;
            return pressed(b)&&!(b==XINPUT_GAMEPAD_RIGHT_THUMB&&(now&XINPUT_GAMEPAD_LEFT_THUMB))&&!(b==XINPUT_GAMEPAD_LEFT_THUMB&&(now&XINPUT_GAMEPAD_RIGHT_THUMB));};
        in.up|=pressed(XINPUT_GAMEPAD_DPAD_UP);in.down|=pressed(XINPUT_GAMEPAD_DPAD_DOWN);in.left|=pressed(XINPUT_GAMEPAD_DPAD_LEFT);in.right|=pressed(XINPUT_GAMEPAD_DPAD_RIGHT);
        in.leftHeld|=(now&XINPUT_GAMEPAD_DPAD_LEFT)!=0;in.rightHeld|=(now&XINPUT_GAMEPAD_DPAD_RIGHT)!=0;in.upHeld|=(now&XINPUT_GAMEPAD_DPAD_UP)!=0;in.downHeld|=(now&XINPUT_GAMEPAD_DPAD_DOWN)!=0;
        in.confirmHeld|=(now&XINPUT_GAMEPAD_A)!=0;in.confirm|=pressed(XINPUT_GAMEPAD_A);in.back|=pressed(XINPUT_GAMEPAD_B);in.reset|=act(XINPUT_GAMEPAD_Y);in.commit|=act(XINPUT_GAMEPAD_START);
        in.coarseLeft|=pressed(XINPUT_GAMEPAD_LEFT_SHOULDER);in.coarseRight|=pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER);
        in.second|=act(XINPUT_GAMEPAD_X);in.veto|=act(XINPUT_GAMEPAD_BACK);
        in.aux|=act(XINPUT_GAMEPAD_BACK);in.info|=act(XINPUT_GAMEPAD_RIGHT_THUMB);in.stickL|=act(XINPUT_GAMEPAD_LEFT_THUMB);in.overwrite|=act(XINPUT_GAMEPAD_X);in.del|=act(XINPUT_GAMEPAD_Y);
        in.padDown=WORD(now&~prior);   // as wired: the button a 设置 row waits for
        in.coarseLeftHeld|=(now&XINPUT_GAMEPAD_LEFT_SHOULDER)!=0;in.coarseRightHeld|=(now&XINPUT_GAMEPAD_RIGHT_SHOULDER)!=0;
        in.catPrev|=lt&&!priorLT;in.catNext|=rt&&!priorRT;
        if((now!=prior&&now)||(lt&&!priorLT)||(rt&&!priorRT))in.padActive=true;
    }
    prior=now;priorLT=lt;priorRT=rt;
}

