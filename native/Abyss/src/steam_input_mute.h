// Nightreign's pad through Steam Input: read it for our UI, and mute it for the game while
// the UI owns input. Nightreign reads pads through the Steam Input action API
// (steam_input_manifest.vdf, action set fnr_controls); Steam hides the pad from the
// game's own xinput1_4, so muting XInput there does nothing and reading it sees no pad.
// The method slots come from the flat-API thunks in the game's steam_api64.dll; when they
// do not line up with the known layout, nothing is read or patched.
// The getters are wrapped by swapping their vtable entries and chaining to the previous
// entry, so several plugins stack in any order.
#pragma once
#include <windows.h>
#include <xinput.h>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace steam_input {
struct Digital { bool state, active; };
#pragma pack(push, 1)
struct Analog { int mode; float x, y; bool active; };
#pragma pack(pop)
static_assert(sizeof(Digital) == 2 && sizeof(Analog) == 13, "Steamworks action data layouts");
// Interface methods return these through a hidden pointer (MSVC x64): self, out, then the arguments.
using DigitalFn = Digital* (*)(void* self, Digital* out, std::uint64_t controller, std::uint64_t action);
using AnalogFn = Analog* (*)(void* self, Analog* out, std::uint64_t controller, std::uint64_t action);
using HandleFn = std::uint64_t (*)(void* self, const char* name);
using ControllersFn = int (*)(void* self, std::uint64_t* out);  // out holds STEAM_INPUT_MAX_COUNT (16)
using TypeFn = int (*)(void* self, std::uint64_t controller);   // ESteamInputType
// ESteamInputType values of PlayStation pads: PS4, PS3 (PS4 origins), PS5.
inline bool SonyType(int type) noexcept { return type == 5 || type == 12 || type == 13; }

// Vtable byte offset a flat thunk calls through ("call/jmp [rax+disp]"), or -1.
// A thunk that starts with a jump was patched by someone else and is not read.
inline int SlotOffset(const void* thunk) noexcept {
    const auto* p = static_cast<const unsigned char*>(thunk);
    if (p == nullptr || p[0] == 0xE9 || p[0] == 0xEB || (p[0] == 0xFF && p[1] == 0x25)) return -1;
    for (int i = 0; i < 40; ++i) {
        if (p[i] != 0xFF) continue;
        int offset = -1;
        if (p[i + 1] == 0x50 || p[i + 1] == 0x60) offset = p[i + 2];
        else if (p[i + 1] == 0x90 || p[i + 1] == 0xA0) { std::int32_t d = 0; std::memcpy(&d, p + i + 2, 4); offset = d; }
        else continue;
        return offset > 0 && offset < 0x800 && offset % 8 == 0 ? offset : -1;
    }
    return -1;
}

struct Methods {
    void* self = nullptr;
    void** table = nullptr;
    int controllers = -1, digitalHandle = -1, digital = -1, analogHandle = -1, analog = -1;  // vtable slots
    int type = -1;   // GetInputTypeForHandle, optional: -1 leaves every pad named as an Xbox one
};
// The vtable slots the flat thunks of this steam_api64 call through; false when they do not
// line up with the layout every SDK keeps: controllers before the digital handle, then
// digital handle, data, origins, name, analog handle, data.
inline bool Layout(HMODULE api, Methods& out) noexcept {
    if (api == nullptr || GetProcAddress(api, "SteamAPI_SteamInput_v006") == nullptr) return false;
    auto slot = [&](const char* name) { return SlotOffset(reinterpret_cast<const void*>(GetProcAddress(api, name))); };
    const int controllers = slot("SteamAPI_ISteamInput_GetConnectedControllers");
    const int digitalHandle = slot("SteamAPI_ISteamInput_GetDigitalActionHandle"), digital = slot("SteamAPI_ISteamInput_GetDigitalActionData");
    const int analogHandle = slot("SteamAPI_ISteamInput_GetAnalogActionHandle"), analog = slot("SteamAPI_ISteamInput_GetAnalogActionData");
    if (controllers < 0 || digitalHandle <= controllers || digital != digitalHandle + 8 ||
        analogHandle != digital + 24 || analog != analogHandle + 8) return false;
    out.controllers = controllers / 8; out.digitalHandle = digitalHandle / 8; out.digital = digital / 8;
    out.analogHandle = analogHandle / 8; out.analog = analog / 8;
    const int type = slot("SteamAPI_ISteamInput_GetInputTypeForHandle");   // after the action getters in every SDK
    out.type = type > analog ? type / 8 : -1;
    return true;
}
// 1 found; 0 Steam not signed in yet (ask again later); -1 not usable in this process.
inline int Find(Methods& out) noexcept {
    const HMODULE api = GetModuleHandleW(L"steam_api64.dll");
    if (!Layout(api, out)) return -1;
    const auto user = reinterpret_cast<int (*)()>(GetProcAddress(api, "SteamAPI_GetHSteamUser"));
    const auto find = reinterpret_cast<void* (*)(int, const char*)>(GetProcAddress(api, "SteamInternal_FindOrCreateUserInterface"));
    if (user == nullptr || find == nullptr) return -1;
    const int steamUser = user();
    if (steamUser == 0) return 0;
    void* self = find(steamUser, "SteamInput006");
    if (self == nullptr) return 0;
    out.self = self;
    out.table = *static_cast<void***>(self);
    return 1;
}
// Points one vtable entry at hook. The previous entry (Steam's method or another plugin's
// wrapper) is stored in *previous before the entry can reach the hook.
inline bool Patch(void** entry, void* hook, void** previous) noexcept {
    DWORD protect = 0;
    if (!VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &protect)) return false;
    bool done = false;
    for (int attempt = 0; attempt < 8 && !done; ++attempt) {
        void* current = *static_cast<void* volatile*>(entry);
        if (current == nullptr || current == hook) break;
        *previous = current;
        done = InterlockedCompareExchangePointer(entry, hook, current) == current;
    }
    VirtualProtect(entry, sizeof(void*), protect, &protect);
    return done;
}

// The game's fnr_controls actions as an XInput pad, all Steam-managed pads merged.
struct Pad {
    static constexpr int kButtons = 14;
    static constexpr const char* kButtonActions[kButtons] = {"pad_r_down", "pad_r_right", "pad_r_left", "pad_r_up",
        "pad_l_up", "pad_l_down", "pad_l_left", "pad_l_right", "pad_c_right", "pad_c_left",
        "pad_l_shoulder", "pad_r_shoulder", "pad_l_thumb", "pad_r_thumb"};
    static constexpr WORD kButtonBits[kButtons] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT,
        XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER,
        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB};
    static constexpr const char* kAxisActions[4] = {"pad_l_trigger", "pad_r_trigger", "left_analog_controls", "right_analog_controls"};
    void* self = nullptr;
    ControllersFn controllers = nullptr;
    HandleFn digitalHandle = nullptr, analogHandle = nullptr;
    DigitalFn digital = nullptr;   // below this plugin's own wrapper
    AnalogFn analog = nullptr;
    TypeFn type = nullptr;
    std::uint64_t buttons[kButtons]{}, axes[4]{};
    ULONGLONG resolveAt = 0;
    // The pad last used (before any input: the first one) is a PlayStation pad: hints name its buttons.
    bool sony = false;
    int lastType = -1;
    std::uint64_t typedPad = 0;
    bool Sony(std::uint64_t pad) noexcept {
        if (type == nullptr) return false;
        if (pad != typedPad) { typedPad = pad; lastType = type(self, pad); }
        return SonyType(lastType);
    }
    bool Ready() const noexcept { return self != nullptr && digital != nullptr && analog != nullptr; }
    // Action handles exist once the game has loaded its manifest; asked again every 2 s until then.
    bool Resolve() noexcept {
        if (buttons[0] != 0) return true;
        const ULONGLONG now = GetTickCount64();
        if (!Ready() || now < resolveAt) return false;
        resolveAt = now + 2000;
        for (int i = 0; i < kButtons; ++i) buttons[i] = digitalHandle(self, kButtonActions[i]);
        for (int i = 0; i < 4; ++i) axes[i] = analogHandle(self, kAxisActions[i]);
        return buttons[0] != 0;
    }
    static SHORT Thumb(float v) noexcept { return static_cast<SHORT>(std::fmax(-1.0f, std::fmin(1.0f, v)) * 32767.0f); }
    // True with a merged state when at least one Steam-managed pad is connected.
    bool Read(XINPUT_STATE& state) noexcept {
        state = {};
        if (!Resolve()) return false;
        std::uint64_t pads[16]{};
        const int count = controllers(self, pads);
        if (count <= 0) return false;
        XINPUT_GAMEPAD& g = state.Gamepad;
        int used = -1;
        for (int c = 0; c < count && c < 16; ++c) {
            WORD pressed = 0;
            for (int i = 0; i < kButtons; ++i) {
                Digital d{};
                if (buttons[i] && digital(self, &d, pads[c], buttons[i]) && d.state) pressed |= kButtonBits[i];
            }
            g.wButtons |= pressed;
            Analog a[4]{};
            for (int i = 0; i < 4; ++i) if (axes[i]) analog(self, &a[i], pads[c], axes[i]);
            g.bLeftTrigger = static_cast<BYTE>(std::fmax(g.bLeftTrigger, std::fmin(1.0f, std::fmax(0.0f, a[0].x)) * 255.0f));
            g.bRightTrigger = static_cast<BYTE>(std::fmax(g.bRightTrigger, std::fmin(1.0f, std::fmax(0.0f, a[1].x)) * 255.0f));
            if (std::fabs(a[2].x) + std::fabs(a[2].y) > 0.05f) { g.sThumbLX = Thumb(a[2].x); g.sThumbLY = Thumb(a[2].y); }
            if (std::fabs(a[3].x) + std::fabs(a[3].y) > 0.05f) { g.sThumbRX = Thumb(a[3].x); g.sThumbRY = Thumb(a[3].y); }
            if (used < 0 && (pressed || a[0].x > 0.5f || a[1].x > 0.5f || std::fabs(a[2].x) + std::fabs(a[2].y) > 0.5f)) used = c;
        }
        if (used >= 0) sony = Sony(pads[used]);
        else if (typedPad == 0) sony = Sony(pads[0]);
        return true;
    }
};
// Fills pad's readers from m and wraps both getters; true when both are wrapped.
inline bool Wrap(Pad& pad, const Methods& m, DigitalFn digitalHook, AnalogFn analogHook) noexcept {
    pad.controllers = reinterpret_cast<ControllersFn>(m.table[m.controllers]);
    pad.digitalHandle = reinterpret_cast<HandleFn>(m.table[m.digitalHandle]);
    pad.analogHandle = reinterpret_cast<HandleFn>(m.table[m.analogHandle]);
    pad.type = m.type >= 0 ? reinterpret_cast<TypeFn>(m.table[m.type]) : nullptr;
    // The hooks chain through pad.digital / pad.analog, so Patch fills them first.
    const bool d = Patch(&m.table[m.digital], reinterpret_cast<void*>(digitalHook), reinterpret_cast<void**>(&pad.digital));
    const bool a = Patch(&m.table[m.analog], reinterpret_cast<void*>(analogHook), reinterpret_cast<void**>(&pad.analog));
    if (!d) pad.digital = reinterpret_cast<DigitalFn>(m.table[m.digital]);
    if (!a) pad.analog = reinterpret_cast<AnalogFn>(m.table[m.analog]);
    pad.self = m.self;
    return d && a;
}
// Find + Wrap. False with *retry when Steam is not signed in yet, false without it when
// Steam Input cannot be used in this process.
inline bool Install(Pad& pad, DigitalFn digitalHook, AnalogFn analogHook, bool* retry, bool* muted) noexcept {
    *retry = false; *muted = false;
    Methods m;
    const int found = Find(m);
    if (found == 0) { *retry = true; return false; }
    if (found < 0) return false;
    *muted = Wrap(pad, m, digitalHook, analogHook);
    return true;
}
}  // namespace steam_input
