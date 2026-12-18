#pragma once
#include <cmath>

// Wheel interaction state machine shared by the game overlay, the preview and
// InputTests. Selection follows a virtual pointer driven by relative mouse
// motion (the game's camera input is suppressed while the wheel is open), so
// it works the same in fullscreen, windowed, with or without a clipped cursor.
namespace ew::input {
constexpr int Slots = 8;
constexpr float PointerRadius = 150.0f;  // virtual units (1080p pixels)
constexpr float SelectRadius = 42.0f;    // beyond this a slot is selected
constexpr float CenterRadius = 22.0f;    // back inside: selection cleared
struct WheelInputs {
    bool focused = true, held = false, escape = false, leftClick = false, rightClick = false;
    float dx = 0, dy = 0;   // relative mouse motion since last update, 1080p units
    int scroll = 0;         // +1 next page, -1 previous page
    int pageCount = 1;
    unsigned validMask = 0xFF; // slots on the current page that hold an item
};
struct WheelStep { bool opened = false, closed = false, cancelled = false, pageChanged = false; int sendPage = -1, sendSlot = -1; };
inline int SlotForVector(float x, float y) noexcept {
    // Slot 0 at the top, clockwise; each slot spans 45 degrees.
    const float pi = 3.14159265358979323846f;
    float angle = std::atan2(y, x) + pi * 0.5f;
    if (angle < 0) angle += pi * 2;
    return static_cast<int>(std::floor((angle + pi / Slots) / (pi * 2 / Slots))) % Slots;
}
struct WheelState {
    bool open = false, waitRelease = false, heldBefore = false;
    int page = 0, hover = -1, lastPageDirection = 0;
    float px = 0, py = 0;
    WheelStep Update(const WheelInputs& in) noexcept {
        WheelStep r;
        if (in.pageCount < 1) return r;
        if (page >= in.pageCount) page = in.pageCount - 1;
        if (!in.focused) {
            if (open) { r.closed = r.cancelled = true; }
            open = false; hover = -1; waitRelease = in.held || heldBefore; heldBefore = in.held; return r;
        }
        if (waitRelease) { if (!in.held) waitRelease = false; heldBefore = in.held; return r; }
        if (in.held && !heldBefore && !open) { open = true; px = py = 0; hover = -1; r.opened = true; }
        if (open) {
            if (in.escape || in.rightClick) {
                open = false; hover = -1; r.closed = r.cancelled = true; waitRelease = in.held; heldBefore = in.held; return r;
            }
            if (in.scroll && in.pageCount > 1) {
                page = ((page + (in.scroll > 0 ? 1 : -1)) % in.pageCount + in.pageCount) % in.pageCount;
                lastPageDirection = in.scroll > 0 ? 1 : -1; r.pageChanged = true;
            }
            px += in.dx; py += in.dy;
            const float length = std::sqrt(px * px + py * py);
            if (length > PointerRadius) { px *= PointerRadius / length; py *= PointerRadius / length; }
            const float clamped = std::fmin(length, PointerRadius);
            if (clamped >= SelectRadius) {
                const int slot = SlotForVector(px, py);
                hover = (in.validMask >> slot) & 1u ? slot : -1;
            } else if (clamped < CenterRadius) hover = -1;
            if (hover >= 0 && !((in.validMask >> hover) & 1u)) hover = -1;
            const bool release = !in.held && heldBefore;
            if (in.leftClick || release) {
                if (hover >= 0) { r.sendPage = page; r.sendSlot = hover; }
                else r.cancelled = true;
                open = false; hover = -1; r.closed = true;
                waitRelease = in.held;
            }
        }
        heldBefore = in.held;
        return r;
    }
};
}
