// key_capture.h: one copy each in DamageMeter, WardrobePanel, EldenNR-Abyss and NightreignEmoteWheel; keep them the same

//
// A MOD page takes raw keys: F7「按键」or 遗物→设置 waiting for a key, a text field. While it does, the other MODs'
// hotkeys stand still, so pressing J to bind it doesn't also open 任务, and F3 doesn't open the lobby. One manual-reset
// event per process. The page that takes keys holds it until every key is up again: the key it took is still down when it
// stops waiting, and a hotkey that reads a held key (the wheel) would otherwise fire right after.
#pragma once
#include <windows.h>
#include <string>

namespace key_capture {

inline HANDLE Event() noexcept {
    static const HANDLE h = CreateEventW(nullptr, TRUE, FALSE, (L"Local\\EldenNR-KeyCapture-" + std::to_wstring(GetCurrentProcessId())).c_str());
    return h;
}

// A page (ours or another MOD's) takes keys, or just did and a key is still down. Hotkeys: skip the press, keep tracking
// whether the key is held (a key pressed now must not fire once this ends).
inline bool Active() noexcept {
    const HANDLE h = Event();
    return h != nullptr && WaitForSingleObject(h, 0) == WAIT_OBJECT_0;
}

// The page side, once per frame: taking = this DLL's page takes keys now. async reads the real key state (the unhooked
// GetAsyncKeyState). After taking ends the event stays set while any keyboard key is down, at most 2 s.
class Holder {
public:
    using Async = SHORT (WINAPI*)(int);
    void Frame(bool taking, Async async, ULONGLONG now) noexcept {
        if (taking) {
            tail_ = 0;
            if (!set_) { set_ = true; if (const HANDLE h = Event()) SetEvent(h); }
            return;
        }
        if (!set_) return;
        if (tail_ == 0) tail_ = now;
        bool down = false;
        if (async != nullptr && now - tail_ < 2000)
            for (int vk = 0x08; vk < 0xFF && !down; ++vk) down = (async(vk) & 0x8000) != 0;
        if (down) return;
        set_ = false; tail_ = 0;
        if (const HANDLE h = Event()) ResetEvent(h);
    }
    bool Mine() const noexcept { return set_; }   // set by this DLL (its own page, or its tail)
private:
    bool set_ = false;
    ULONGLONG tail_ = 0;
};

}  // namespace key_capture
