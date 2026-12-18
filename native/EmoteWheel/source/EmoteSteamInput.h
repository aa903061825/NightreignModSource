#pragma once
// Steam Input channel. NR reads pads through ISteamInput (SteamInput006) with
// its own action manifest (Game/steam_input_manifest.vdf, action set
// fnr_controls); pads Steam manages never reach XInput. The wheel reads the
// same actions through the flat API and hides its buttons by wrapping the two
// data getters in the interface's vtable.
#include "EmoteConfig.h"
#include <cstddef>
#include <cstdint>

namespace ew::steaminput {
using Handle = std::uint64_t;
constexpr int MaxControllers = 16; // STEAM_INPUT_MAX_COUNT
// Steamworks InputDigitalActionData_t / InputAnalogActionData_t (packed to 1
// in isteaminput.h). Plain PODs so the flat C wrappers return them as declared.
#pragma pack(push, 1)
struct Digital { bool state; bool active; };
struct Analog { int mode; float x, y; bool active; };
#pragma pack(pop)
static_assert(sizeof(Digital) == 2 && sizeof(Analog) == 13, "Steamworks action data layout");
// SteamInput006 vtable slots of the two getters (isteaminput.h declaration order).
constexpr int DigitalDataSlot = 17, AnalogDataSlot = 21;

struct Button { const char* action; std::uint32_t bit; };
// fnr_controls "Button" actions; names follow the XInput button they stand for.
inline const Button* Buttons() noexcept {
    static const Button buttons[] = {
        {"pad_c_left", config::pad::View}, {"pad_c_right", config::pad::Menu},
        {"pad_l_shoulder", config::pad::LB}, {"pad_r_shoulder", config::pad::RB},
        {"pad_r_down", config::pad::A}, {"pad_r_right", config::pad::B}, {"pad_r_left", config::pad::X}, {"pad_r_up", config::pad::Y},
        {"pad_l_up", config::pad::Up}, {"pad_l_down", config::pad::Down}, {"pad_l_left", config::pad::Left}, {"pad_l_right", config::pad::Right},
        {"pad_l_thumb", config::pad::LS}, {"pad_r_thumb", config::pad::RS}, {nullptr, 0}};
    return buttons;
}
constexpr std::size_t ButtonCount = 14;
enum class Axis { LeftTrigger, RightTrigger, LeftStick, RightStick, Count };
inline const char* AxisAction(Axis axis) noexcept {
    switch (axis) {
    case Axis::LeftTrigger: return "pad_l_trigger";
    case Axis::RightTrigger: return "pad_r_trigger";
    case Axis::LeftStick: return "left_analog_controls";
    case Axis::RightStick: return "right_analog_controls";
    default: return nullptr;
    }
}
constexpr std::size_t AxisCount = static_cast<std::size_t>(Axis::Count);

// Handle -> what the game asked for. Filled once on the worker thread, then
// only read (from whichever thread the game polls on).
struct Actions {
    Handle buttons[ButtonCount]{};
    Handle axes[AxisCount]{};
    std::uint32_t ButtonBit(Handle h) const noexcept {
        if (h == 0) return 0;
        for (std::size_t i = 0; i < ButtonCount; ++i) if (buttons[i] == h) return Buttons()[i].bit;
        return 0;
    }
    int AxisOf(Handle h) const noexcept {
        if (h == 0) return -1;
        for (std::size_t i = 0; i < AxisCount; ++i) if (axes[i] == h) return static_cast<int>(i);
        return -1;
    }
};

// What the game sees for one action, given what the wheel wants hidden.
inline Digital MaskDigital(Digital d, std::uint32_t bit, const config::PadMask& m, bool blockAll) noexcept {
    if (blockAll) { d.state = false; return d; }
    if (m.hide & bit) d.state = false;
    if (m.inject & bit) d.state = true;
    return d;
}
inline Analog MaskAnalog(Analog a, int axis, const config::PadMask& m, bool blockAll) noexcept {
    if (blockAll) { a.x = 0; a.y = 0; return a; }
    const std::uint32_t trigger = axis == static_cast<int>(Axis::LeftTrigger) ? config::pad::LT
        : axis == static_cast<int>(Axis::RightTrigger) ? config::pad::RT : 0u;
    if (trigger && (m.hide & trigger)) a.x = 0;
    if (trigger && (m.inject & trigger)) a.x = 1.0f;
    if (axis == static_cast<int>(Axis::RightStick) && m.hideRightStick) { a.x = 0; a.y = 0; }
    return a;
}
// Triggers count as pressed past the same point as XInput's 64/255.
inline bool TriggerDown(float x) noexcept { return x > 64.0f / 255.0f; }

// The flat wrappers (steam_api64 SteamAPI_ISteamInput_*) load the vtable and
// call or jump through one slot: find that slot from their code. Returns -1
// when the code does not look like a plain virtual dispatch.
inline int VtableSlot(const unsigned char* code, std::size_t size) noexcept {
    for (std::size_t i = 0; i + 2 < size; ++i) {
        std::size_t at = i;
        const bool wide = (code[at] & 0xF8) == 0x48;      // REX.W
        if ((code[at] & 0xF0) == 0x40) ++at;               // REX
        if (at + 1 >= size || (code[at] != 0xFF && !(wide && code[at] == 0x8B))) continue;
        const unsigned char modrm = code[at + 1];
        const unsigned reg = (modrm >> 3) & 7, mod = modrm >> 6, rm = modrm & 7;
        if (rm == 4 || (mod != 1 && mod != 2)) continue;   // [reg+disp], no SIB (rsp-relative stack slots)
        if (code[at] == 0xFF && reg != 2 && reg != 4) continue; // call/jmp [reg+disp], or mov reg,[reg+disp] then jmp reg
        long disp = 0;
        if (mod == 1) { if (at + 2 >= size) continue; disp = static_cast<signed char>(code[at + 2]); }
        else { if (at + 5 >= size) continue; disp = static_cast<long>(static_cast<std::uint32_t>(code[at + 2]) | (static_cast<std::uint32_t>(code[at + 3]) << 8) |
                   (static_cast<std::uint32_t>(code[at + 4]) << 16) | (static_cast<std::uint32_t>(code[at + 5]) << 24)); }
        if (disp < 0 || disp % 8 != 0 || disp > 8 * 256) continue;
        return static_cast<int>(disp / 8);
    }
    return -1;
}
} // namespace ew::steaminput
