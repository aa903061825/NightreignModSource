// input_release_guard.h — 我们的界面接管输入时，按下已经交给游戏的键，松开也照样交给游戏。
//
// 以前接管期间，DirectInput 缓冲事件和窗口按键消息整批丢掉。界面打开前按下、打开期间才松开的键
// （左键＝R1、互动键等），游戏只收到按下，一直当成按着，要再按一次才恢复。
// 处理规则如下。
// 只放这一次松开；接管期间新按下的键，按下和松开都不给游戏。
//
// 加 Raw Input 一层（玩家把锁定改成 Q：时而锁不上、时而菜单退不出；DirectInput 记的键卡成按着）：见下面 FilterRaw。
//
// 加鼠标键对齐（开过暂停／永夜／衣柜／表情界面或切过焦点后键鼠中键锁定不了，左键点一下才好）：
// 见下面 SyncMouse。
//
// 各覆盖层都需要成对转发按下和松开事件。

#pragma once
#include <windows.h>
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <dinput.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace release_guard {

constexpr unsigned kKeys = 512;   // DirectInput 按数据格式偏移记（键盘 0..255、鼠标键 12..19、手柄键 48..175），窗口消息按 VK 记

// 「游戏认为按着」的标记。
struct Held {
    std::atomic<std::uint64_t> w[kKeys / 64]{};
    bool Test(unsigned k) const noexcept { return k < kKeys && ((w[k >> 6].load(std::memory_order_relaxed) >> (k & 63)) & 1) != 0; }
    void Set(unsigned k, bool down) noexcept {
        if (k >= kKeys) return;
        const std::uint64_t bit = 1ULL << (k & 63);
        if (down) w[k >> 6].fetch_or(bit, std::memory_order_relaxed); else w[k >> 6].fetch_and(~bit, std::memory_order_relaxed);
    }
    void Clear() noexcept { for (auto& x : w) x.store(0, std::memory_order_relaxed); }
};

// 放过去的松开，每帧由覆盖层写一行日志。
struct Report {
    std::atomic<unsigned> di{0}, wm{0};        // 累计次数
    std::atomic<unsigned> lastDi{0}, lastWm{0}; // 最近一次：DirectInput 设备类型<<16 | 偏移；窗口消息 VK
    std::atomic<unsigned> devices{0};          // 见过缓冲读取的设备类型：1 鼠标 2 键盘 4 其它
    std::atomic<unsigned> sync{0}, lastSync{0}; // SyncMouse 改过东西的次数；最近一次的返回值（见 SyncMouse）
    std::atomic<unsigned> rawKey{0}, rawMouse{0}, lastRaw{0};   // FilterRaw 接管时放过的松开：键盘、鼠标次数；最近一次 键盘扫描码（E0 +0x100）或 0x10000|鼠标键位
    unsigned loggedDi = 0, loggedWm = 0, loggedDevices = 0, loggedSync = 0, loggedRaw = 0;   // 只由写日志的线程用
};
inline Report g_report;

// ------------------------------------------------------------------ DirectInput 缓冲读取（GetDeviceData）
enum : std::uint8_t { kUnknown = 0, kButton = 1, kOther = 2 };
struct Device {
    std::atomic<void*> dev{nullptr};
    std::atomic<unsigned> type{0};             // DIDEVCAPS.dwDevType 低字节
    std::atomic<std::uint8_t> kind[kKeys]{};   // 这个偏移是不是按键，查一次后记住
    Held held;
};
constexpr int kDevices = 16;
inline Device g_devices[kDevices];

// 游戏里真的设备：问 DirectInput 本身。测试换成假的。
struct DiProbe {
    static unsigned Type(void* dev) noexcept {
        DIDEVCAPS caps{}; caps.dwSize = sizeof caps;
        return SUCCEEDED(static_cast<IDirectInputDevice8W*>(dev)->GetCapabilities(&caps)) ? (caps.dwDevType & 0xFF) : 0;
    }
    static bool Button(void* dev, DWORD ofs) noexcept {
        DIDEVICEOBJECTINSTANCEW info{}; info.dwSize = sizeof info;
        return SUCCEEDED(static_cast<IDirectInputDevice8W*>(dev)->GetObjectInfo(&info, ofs, DIPH_BYOFFSET)) && (info.dwType & DIDFT_BUTTON) != 0;
    }
};

inline unsigned TypeBit(unsigned type) noexcept { return type == DI8DEVTYPE_MOUSE ? 1u : type == DI8DEVTYPE_KEYBOARD ? 2u : 4u; }

template <class Probe>
Device* Find(void* dev, Probe& probe) noexcept {
    for (auto& d : g_devices) if (d.dev.load(std::memory_order_acquire) == dev) return &d;
    for (auto& d : g_devices) {
        void* empty = nullptr;
        if (d.dev.compare_exchange_strong(empty, dev, std::memory_order_acq_rel)) {
            const unsigned type = probe.Type(dev);
            d.type.store(type, std::memory_order_relaxed);
            g_report.devices.fetch_or(TypeBit(type), std::memory_order_relaxed);
            return &d;
        }
        if (empty == dev) return &d;
    }
    return nullptr;   // 设备表满：退回旧做法（接管时整批不给）
}

// 原函数成功返回后调用：把交给游戏的事件挪到前面，返回条数（写回 *inout）。
// 不接管时全部交出，并记下哪些键游戏收到了按下；接管时只交出游戏按着的键的松开。
// DIGDD_PEEK 的事件下次还会读到，这次不改记录。
template <class Probe>
DWORD FilterDeviceData(void* dev, DWORD cb, LPDIDEVICEOBJECTDATA data, DWORD count, DWORD flags, bool blocked, Probe&& probe) noexcept {
    // 没有设备（空槽位用 nullptr 表示，也不能去问它）、只问条数或结构太小：照旧，接管时整批不给。
    if (!dev || !data || cb < offsetof(DIDEVICEOBJECTDATA, dwSequence) + sizeof(DWORD) || count == 0) return blocked ? 0 : count;
    Device* d = Find(dev, probe);
    if (!d) return blocked ? 0 : count;
    const bool peek = (flags & DIGDD_PEEK) != 0;
    auto* bytes = reinterpret_cast<BYTE*>(data);
    DWORD kept = 0;
    for (DWORD i = 0; i < count; ++i) {
        auto* e = reinterpret_cast<DIDEVICEOBJECTDATA*>(bytes + std::size_t(i) * cb);
        const DWORD ofs = e->dwOfs;
        bool button = false;
        if (ofs < kKeys) {
            std::uint8_t k = d->kind[ofs].load(std::memory_order_relaxed);
            if (k == kUnknown) { k = probe.Button(dev, ofs) ? kButton : kOther; d->kind[ofs].store(k, std::memory_order_relaxed); }
            button = k == kButton;
        }
        const bool down = (e->dwData & 0x80) != 0;
        const bool release = blocked && button && !down && d->held.Test(ofs);
        if (blocked && !release) continue;
        if (button && !peek) d->held.Set(ofs, down);
        if (release && !peek) {
            g_report.di.fetch_add(1, std::memory_order_relaxed);
            g_report.lastDi.store((d->type.load(std::memory_order_relaxed) << 16) | ofs, std::memory_order_relaxed);
        }
        if (kept != i) std::memmove(bytes + std::size_t(kept) * cb, e, cb);
        ++kept;
    }
    return kept;
}

// ------------------------------------------------------------------ 窗口消息
inline Held g_messages;   // 按 VK 记；鼠标键用 VK_LBUTTON / VK_RBUTTON / VK_MBUTTON / VK_XBUTTON1 / VK_XBUTTON2

// 按键类消息对应的键，0 表示不是按键消息。
inline unsigned MessageKey(UINT msg, WPARAM wp, bool& down) noexcept {
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: down = true; return VK_LBUTTON;
    case WM_LBUTTONUP: down = false; return VK_LBUTTON;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: down = true; return VK_RBUTTON;
    case WM_RBUTTONUP: down = false; return VK_RBUTTON;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: down = true; return VK_MBUTTON;
    case WM_MBUTTONUP: down = false; return VK_MBUTTON;
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: down = true; return GET_XBUTTON_WPARAM(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
    case WM_XBUTTONUP: down = false; return GET_XBUTTON_WPARAM(wp) == XBUTTON2 ? VK_XBUTTON2 : VK_XBUTTON1;
    case WM_KEYDOWN: case WM_SYSKEYDOWN: down = true; return unsigned(wp & 0xFF);
    case WM_KEYUP: case WM_SYSKEYUP: down = false; return unsigned(wp & 0xFF);
    default: return 0;
    }
}
// 接管期间：这条是游戏收到过按下的键的松开，照样交给游戏。
inline bool PassWhileBlocked(UINT msg, WPARAM wp) noexcept {
    bool down = false;
    const unsigned key = MessageKey(msg, wp, down);
    if (key == 0 || down || !g_messages.Test(key)) return false;
    g_report.wm.fetch_add(1, std::memory_order_relaxed);
    g_report.lastWm.store(key, std::memory_order_relaxed);
    return true;
}
// 消息交给游戏的窗口过程之前调用（接管与否都调）。窗口失去焦点时游戏收不到之后的松开，全部忘掉。
inline void Delivered(UINT msg, WPARAM wp) noexcept {
    bool down = false;
    if (const unsigned key = MessageKey(msg, wp, down)) g_messages.Set(key, down);
    else if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp)) g_messages.Clear();
}

// ------------------------------------------------------------------ 鼠标键对齐
// 游戏的鼠标键有两份「按着」：
//   1. 窗口过程里的按住位（nightreign.exe 9545e873 RVA 0x27EED80，[+0x30]），只认 WM_*BUTTONUP，失焦也不清；
//   2. 线程键状态（每帧 GetKeyboardState 读 VK 1/2/4，RVA 0x283F136），线程取到松开消息才更新。
// 界面放开指针（ClipCursor(nullptr)）后在窗口外松开键，松开消息送给了指针下面别的窗口；切走焦点（补帧工具
// Ctrl+Alt+S、输入法）时松开也一样。两份都留成「按着」，键鼠锁定（中键，要求没有别的鼠标键按着）就失灵，
// 要在游戏画面里点一下左键才恢复。键盘不受影响：键盘松开总是送到有焦点的窗口，游戏键盘走 DirectInput
// 立即状态，失焦时窗口过程也自己清；补发 Alt 的松开还会让 DefWindowProc 打开系统菜单，所以只管鼠标五键。
//
// 只在窗口线程（我们的窗口过程里）调用，send 把一条消息照常交给下游（Delivered + 原窗口过程）。
//   focusLost=false（界面接管的开、关两个边沿，窗口重新拿到焦点）：实际已经松开、游戏却按着的鼠标键补一条
//     松开；线程键状态里按着、实际已松开的鼠标键清掉（SetKeyboardState）。实际还按着的不动，它的松开照常来。
//   focusLost=true（WM_KILLFOCUS、WM_ACTIVATEAPP false）：之后的松开游戏收不到了，游戏按着的鼠标键全部补松开。
// 返回：低 5 位补了松开的键，8..12 位清了线程键状态的键（按 kButtons 顺序：左 右 中 X1 X2），16 位 = focusLost。
struct Button { unsigned vk; UINT up; WORD xbutton; WORD mk; };
inline constexpr Button kButtons[5] = {
    {VK_LBUTTON, WM_LBUTTONUP, 0, MK_LBUTTON}, {VK_RBUTTON, WM_RBUTTONUP, 0, MK_RBUTTON}, {VK_MBUTTON, WM_MBUTTONUP, 0, MK_MBUTTON},
    {VK_XBUTTON1, WM_XBUTTONUP, XBUTTON1, MK_XBUTTON1}, {VK_XBUTTON2, WM_XBUTTONUP, XBUTTON2, MK_XBUTTON2}};

// 游戏里真的系统状态。各 DLL 传自己钩子之前的 GetAsyncKeyState／GetKeyboardState（别的 DLL 接管时读到 0：
// 只会多补一次松开、少清一次，不会把实际按着的键弄丢）。测试换成假的。
struct WinSys {
    SHORT(WINAPI* async)(int) = nullptr;
    BOOL(WINAPI* keys)(PBYTE) = nullptr;
    SHORT Async(int vk) const noexcept { return async ? async(vk) : ::GetAsyncKeyState(vk); }
    bool GetKeys(BYTE* k) const noexcept { return (keys ? keys(k) : ::GetKeyboardState(k)) != FALSE; }
    bool SetKeys(BYTE* k) const noexcept { return ::SetKeyboardState(k) != FALSE; }
    bool Swapped() const noexcept { return ::GetSystemMetrics(SM_SWAPBUTTON) != 0; }
    LPARAM Point(HWND h) const noexcept {
        POINT p{};
        if (!::GetCursorPos(&p) || !::ScreenToClient(h, &p)) return 0;
        return MAKELPARAM(static_cast<short>(p.x), static_cast<short>(p.y));
    }
};

// GetAsyncKeyState 读的是物理键：左右键互换时逻辑左键是物理右键。
template <class Sys>
bool PhysicallyDown(unsigned vk, const Sys& sys, bool swapped) noexcept {
    if (swapped && vk == VK_LBUTTON) vk = VK_RBUTTON;
    else if (swapped && vk == VK_RBUTTON) vk = VK_LBUTTON;
    return (sys.Async(int(vk)) & 0x8000) != 0;
}

template <class Sys, class Send>
unsigned SyncMouse(HWND h, bool focusLost, const Sys& sys, Send&& send) noexcept {
    const bool swapped = sys.Swapped();
    unsigned down = 0, done = 0;
    for (unsigned i = 0; i < 5; ++i) if (PhysicallyDown(kButtons[i].vk, sys, swapped)) down |= 1u << i;
    for (unsigned i = 0; i < 5; ++i) {
        const Button& b = kButtons[i];
        if (!g_messages.Test(b.vk) || (!focusLost && ((down >> i) & 1))) continue;
        WPARAM wp = 0;
        for (unsigned j = 0; j < 5; ++j) if (j != i && ((down >> j) & 1)) wp |= kButtons[j].mk;
        if (sys.Async(VK_SHIFT) & 0x8000) wp |= MK_SHIFT;
        if (sys.Async(VK_CONTROL) & 0x8000) wp |= MK_CONTROL;
        if (b.xbutton) wp |= WPARAM(b.xbutton) << 16;
        g_messages.Set(b.vk, false);   // 下游的界面再触发一次对齐时不会重复补
        send(b.up, wp, sys.Point(h));
        done |= 1u << i;
    }
    if (!focusLost) {
        BYTE keys[256]{};
        if (sys.GetKeys(keys)) {
            unsigned cleared = 0;
            for (unsigned i = 0; i < 5; ++i)
                if ((keys[kButtons[i].vk] & 0x80) && !((down >> i) & 1)) { keys[kButtons[i].vk] &= 0x7F; cleared |= 1u << i; }
            if (cleared && sys.SetKeys(keys)) done |= cleared << 8;
        }
    }
    if (done) {
        g_report.sync.fetch_add(1, std::memory_order_relaxed);
        g_report.lastSync.store(done | (focusLost ? 0x10000u : 0u), std::memory_order_relaxed);
    }
    return done;
}

// 每条消息进我们的窗口过程时先调（在它被拦下或交给游戏之前）：blocked = 这条消息到的时候我们是否接管输入。
// 接管开关变了、失焦、重新拿到焦点时对齐一次。
inline bool g_wasBlocked = false;   // 窗口线程
template <class Sys, class Send>
void BeforeMessage(HWND h, UINT msg, WPARAM wp, bool blocked, const Sys& sys, Send&& send) noexcept {
    const bool lost = msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp);
    const bool back = msg == WM_SETFOCUS || (msg == WM_ACTIVATEAPP && wp);
    const bool edge = blocked != g_wasBlocked;
    g_wasBlocked = blocked;
    if (lost || back || edge) SyncMouse(h, lost, sys, send);
}

// ------------------------------------------------------------------ Raw Input（GetRawInputData）
// DirectInput 的键盘、鼠标不是即时去读硬件：dinput8 在自己的隐藏窗口 DIEmWin 上登记 Raw Input（游戏键盘是独占模式，登记带
// NOLEGACY，游戏窗口收不到按键消息，键盘全靠这条），收到 WM_INPUT 时调 user32!GetRawInputData，拿这些事件攒出
// GetDeviceState／GetDeviceData 给游戏的状态。我们挂的 GetRawInputData 是 inline 钩子，dinput8 的调用也经过它。以前接管时整包
// 返回 0：按下已经交给 DirectInput、接管期间才松开的键，DirectInput 一直当成按着，要再按一次才恢复（离线实测
// 交出按下、挡住松开、放开接管后 GetDeviceState 仍是按着）。规则和上面两条一样：
// 接管期间只放 DirectInput 收到过按下的键的松开，别的照旧不给。
//   键盘：按扫描码记（E0 前缀 +0x100；E1 序列和 0／0xFF 不记）。
//   鼠标：五个键的按下／松开位。接管时一包里只留游戏按着的键的松开位，移动、滚轮、新按下都清掉。
// 只在真正读数据（data 非空）那次调用；只问大小的那次照实回答，读数据时再决定给不给。
inline Held g_rawKeys;                        // 键盘：扫描码 | E0<<8
inline std::atomic<unsigned> g_rawButtons{0};  // 鼠标五键，位 0..4 = 左 右 中 X1 X2（RI_MOUSE_BUTTON_1..5）

inline unsigned RawKeyId(const RAWKEYBOARD& k) noexcept {
    if (k.Flags & RI_KEY_E1) return 0;
    const unsigned code = k.MakeCode;
    if (code == 0 || code >= 0xFF) return 0;
    return code | ((k.Flags & RI_KEY_E0) ? 0x100u : 0u);
}

// GetRawInputData（RID_INPUT、data 非空）原函数读到 bytes 字节后调用。返回 true：这包（可能改过）交给调用方；
// false：整包不给（调用方清零、返回 0）。不接管时总是 true，并记下按下／松开。
inline bool FilterRaw(RAWINPUT* in, UINT bytes, bool blocked) noexcept {
    if (!in || bytes < sizeof(RAWINPUTHEADER)) return !blocked;
    if (in->header.dwType == RIM_TYPEKEYBOARD && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWKEYBOARD)) {
        const unsigned id = RawKeyId(in->data.keyboard);
        const bool down = (in->data.keyboard.Flags & RI_KEY_BREAK) == 0;
        if (!blocked) { if (id) g_rawKeys.Set(id, down); return true; }
        if (!id || down || !g_rawKeys.Test(id)) return false;
        g_rawKeys.Set(id, false);
        g_report.rawKey.fetch_add(1, std::memory_order_relaxed);
        g_report.lastRaw.store(id, std::memory_order_relaxed);
        return true;
    }
    if (in->header.dwType == RIM_TYPEMOUSE && bytes >= FIELD_OFFSET(RAWINPUT, data) + sizeof(RAWMOUSE)) {
        RAWMOUSE& m = in->data.mouse;
        const unsigned flags = m.usButtonFlags;
        if (!blocked) {
            unsigned held = g_rawButtons.load(std::memory_order_relaxed);
            for (unsigned i = 0; i < 5; ++i) {
                if (flags & (1u << (2 * i))) held |= 1u << i;
                if (flags & (2u << (2 * i))) held &= ~(1u << i);
            }
            g_rawButtons.store(held, std::memory_order_relaxed);
            return true;
        }
        unsigned held = g_rawButtons.load(std::memory_order_relaxed), keep = 0, released = 0;
        for (unsigned i = 0; i < 5; ++i)
            if ((flags & (2u << (2 * i))) && (held & (1u << i))) { keep |= 2u << (2 * i); released |= 1u << i; }
        if (!keep) return false;
        g_rawButtons.store(held & ~released, std::memory_order_relaxed);
        m.usFlags = MOUSE_MOVE_RELATIVE; m.lLastX = 0; m.lLastY = 0; m.ulRawButtons = 0;
        m.usButtonFlags = static_cast<USHORT>(keep); m.usButtonData = 0;
        g_report.rawMouse.fetch_add(1, std::memory_order_relaxed);
        g_report.lastRaw.store(0x10000u | released, std::memory_order_relaxed);
        return true;
    }
    return !blocked;
}

// ------------------------------------------------------------------ 日志
// 有新情况时写一行到 out（不带换行），返回 true。只在覆盖层每帧的线程里调用。
inline bool TakeReport(char* out, std::size_t n) noexcept {
    auto& r = g_report;
    const unsigned di = r.di.load(std::memory_order_relaxed), wm = r.wm.load(std::memory_order_relaxed), dev = r.devices.load(std::memory_order_relaxed);
    const unsigned sync = r.sync.load(std::memory_order_relaxed);
    const unsigned raw = r.rawKey.load(std::memory_order_relaxed) + r.rawMouse.load(std::memory_order_relaxed);
    if (di == r.loggedDi && wm == r.loggedWm && dev == r.loggedDevices && sync == r.loggedSync && raw == r.loggedRaw) return false;
    const unsigned lastDi = r.lastDi.load(std::memory_order_relaxed);
    char devices[32] = "none";
    if (dev) std::snprintf(devices, sizeof devices, "%s%s%s", (dev & 1) ? "+mouse" : "", (dev & 2) ? "+keyboard" : "", (dev & 4) ? "+other" : "");
    std::snprintf(out, n, "di=%u wm=%u last_di=0x%02X:%u last_wm=0x%02X buffered=%s sync=%u last_sync=0x%05X raw_key=%u raw_mouse=%u last_raw=0x%05X",
        di, wm, lastDi >> 16, lastDi & 0xFFFF, r.lastWm.load(std::memory_order_relaxed), dev ? devices + 1 : devices,
        sync, r.lastSync.load(std::memory_order_relaxed), r.rawKey.load(std::memory_order_relaxed), r.rawMouse.load(std::memory_order_relaxed),
        r.lastRaw.load(std::memory_order_relaxed));
    r.loggedDi = di; r.loggedWm = wm; r.loggedDevices = dev; r.loggedSync = sync; r.loggedRaw = raw;
    return true;
}

}  // namespace release_guard
