#include "../source/EmoteWheelInput.h"
#include <cstdio>
namespace i = ew::input;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool v, const char* e, int line) { ++checks; if (!v) { ++failures; std::printf("FAIL line %d: %s\n", line, e); } }
#define CHECK(v) Check((v), #v, __LINE__)
i::WheelInputs Held(float dx = 0, float dy = 0) { i::WheelInputs in; in.held = true; in.dx = dx; in.dy = dy; in.pageCount = 3; return in; }
i::WheelInputs Released() { i::WheelInputs in; in.held = false; in.pageCount = 3; return in; }
}
int main() {
    // Slot geometry: 0 top, 2 right, 4 bottom, 6 left (screen y grows down).
    CHECK(i::SlotForVector(0, -1) == 0); CHECK(i::SlotForVector(1, 0) == 2); CHECK(i::SlotForVector(0, 1) == 4); CHECK(i::SlotForVector(-1, 0) == 6);
    CHECK(i::SlotForVector(1, -1) == 1); CHECK(i::SlotForVector(-1, -1) == 7);
    {   // hold, move right, release -> send slot 2 on page 0
        i::WheelState w; auto s = w.Update(Held()); CHECK(s.opened && w.open);
        s = w.Update(Held(30, 0)); CHECK(w.hover == -1);
        s = w.Update(Held(30, 0)); CHECK(w.hover == 2);
        s = w.Update(Held(500, 0)); CHECK(w.px <= i::PointerRadius + 0.01f);
        s = w.Update(Released()); CHECK(s.closed && s.sendSlot == 2 && s.sendPage == 0 && !w.open);
    }
    {   // released at center -> cancel without sending
        i::WheelState w; w.Update(Held()); w.Update(Held(60, 0)); auto s = w.Update(Held(-55, 0)); CHECK(w.hover == -1);
        s = w.Update(Released()); CHECK(s.closed && s.cancelled && s.sendSlot < 0);
    }
    {   // escape / right click cancel, then the held key must be released before reopening
        i::WheelState w; w.Update(Held()); w.Update(Held(0, -80)); auto in = Held(); in.escape = true; auto s = w.Update(in);
        CHECK(s.cancelled && !w.open); s = w.Update(Held()); CHECK(!w.open && !s.opened);
        w.Update(Released()); s = w.Update(Held()); CHECK(s.opened);
        in = Held(80, 0); in.rightClick = true; s = w.Update(in); CHECK(s.cancelled && !w.open && s.sendSlot < 0);
    }
    {   // left click sends immediately while the key is still held, no double send on release
        i::WheelState w; w.Update(Held()); w.Update(Held(0, 90)); auto in = Held(); in.leftClick = true; auto s = w.Update(in);
        CHECK(s.sendSlot == 4 && s.closed); s = w.Update(Released()); CHECK(s.sendSlot < 0 && !s.opened);
    }
    {   // page scroll wraps both ways, keeps pointer and hover
        i::WheelState w; w.Update(Held()); w.Update(Held(90, 0)); auto in = Held(); in.scroll = 1; auto s = w.Update(in);
        CHECK(s.pageChanged && w.page == 1 && w.hover == 2); in.scroll = 1; w.Update(in); CHECK(w.page == 2); w.Update(in); CHECK(w.page == 0);
        in.scroll = -1; w.Update(in); CHECK(w.page == 2);
        s = w.Update(Released()); CHECK(s.sendPage == 2 && s.sendSlot == 2);
    }
    {   // empty slots cannot be hovered or sent
        i::WheelState w; auto in = Held(); in.validMask = 0x0F; w.Update(in); in.dx = -90; w.Update(in); CHECK(w.hover == -1);
        auto out = Released(); out.validMask = 0x0F; auto s = w.Update(out); CHECK(s.cancelled && s.sendSlot < 0);
    }
    {   // focus loss cancels and requires release
        i::WheelState w; w.Update(Held()); w.Update(Held(90, 0)); auto in = Held(); in.focused = false; auto s = w.Update(in);
        CHECK(s.cancelled && !w.open); s = w.Update(Held()); CHECK(!s.opened); w.Update(Released()); s = w.Update(Held()); CHECK(s.opened);
    }
    {   // page count shrinking clamps the current page
        i::WheelState w; w.page = 5; auto in = Held(); in.pageCount = 2; w.Update(in); CHECK(w.page == 1);
    }
    std::printf("Input checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
