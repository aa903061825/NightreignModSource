// Steam Input channel: action names, masking of what the game reads, and the
// vtable slot read from the flat wrappers' code.
#include "../source/EmoteSteamInput.h"
#include <cstdio>
#include <cstring>
namespace c = ew::config;
namespace p = ew::config::pad;
namespace s = ew::steaminput;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool v, const char* e, int line) { ++checks; if (!v) { ++failures; std::printf("FAIL line %d: %s\n", line, e); } }
#define CHECK(v) Check((v), #v, __LINE__)
}
int main() {
    {   // every Button action of the game's manifest, each bit once
        std::size_t n = 0; std::uint32_t bits = 0;
        for (const s::Button* b = s::Buttons(); b->action; ++b) { ++n; CHECK((bits & b->bit) == 0); bits |= b->bit; }
        CHECK(n == s::ButtonCount);
        CHECK(bits == (p::All & ~(p::LT | p::RT)));
        CHECK(std::strcmp(s::Buttons()[0].action, "pad_c_left") == 0 && s::Buttons()[0].bit == p::View); // the default wheel button, resolved first
        CHECK(std::strcmp(s::AxisAction(s::Axis::RightStick), "right_analog_controls") == 0);
    }
    {   // handle lookup
        s::Actions a; for (std::size_t i = 0; i < s::ButtonCount; ++i) a.buttons[i] = 100 + i; for (std::size_t i = 0; i < s::AxisCount; ++i) a.axes[i] = 200 + i;
        CHECK(a.ButtonBit(100) == p::View && a.ButtonBit(103) == p::RB && a.ButtonBit(0) == 0 && a.ButtonBit(999) == 0);
        CHECK(a.AxisOf(203) == static_cast<int>(s::Axis::RightStick) && a.AxisOf(0) == -1 && a.AxisOf(100) == -1);
        s::Actions empty; CHECK(empty.ButtonBit(0) == 0 && empty.AxisOf(0) == -1);
    }
    {   // the wheel tracker drives the same mask as for XInput
        c::PadTracker t; c::PadCombo combo; combo.trigger = p::View; combo.holdMs = 300; t.Configure(combo, true);
        const s::Digital down{true, true}, up{false, true};
        CHECK(!s::MaskDigital(down, p::View, t.Mask(p::View), false).state);     // held back from the first poll
        CHECK(s::MaskDigital(down, p::RB, t.Mask(p::View), false).state);        // attack is untouched
        c::PadState pad; pad.connected = true; pad.buttons = p::View;
        t.Update(pad, 1000, false); pad.buttons = 0; t.Update(pad, 1100, false);
        CHECK(s::MaskDigital(up, p::View, t.Mask(0), false).state);              // tap replayed to the game
        pad.buttons = p::View; t.Update(pad, 2000, false); t.Update(pad, 2310, false); CHECK(t.Active());
        CHECK(!s::MaskDigital(down, p::RB, t.Mask(p::View | p::RB), false).state); // wheel open: its page key is ours
        CHECK(s::MaskDigital(down, p::X, t.Mask(p::View | p::X), false).state);
        s::Analog stick{0, 0.5f, -0.7f, true};
        const s::Analog hidden = s::MaskAnalog(stick, static_cast<int>(s::Axis::RightStick), t.Mask(p::View), false);
        CHECK(hidden.x == 0 && hidden.y == 0 && hidden.active);
        const s::Analog left = s::MaskAnalog(stick, static_cast<int>(s::Axis::LeftStick), t.Mask(p::View), false);
        CHECK(left.x == 0.5f && left.y == -0.7f);                                 // walking stays
        pad.buttons = 0; t.Update(pad, 2400, true);
        CHECK(s::MaskDigital(down, p::RB, t.Mask(p::RB), false).state);          // closed: nothing held back
    }
    {   // triggers and the settings panel
        c::PadMask m; m.hide = p::RT; m.inject = p::LT;
        s::Analog trigger{0, 0.8f, 0, true};
        CHECK(s::MaskAnalog(trigger, static_cast<int>(s::Axis::RightTrigger), m, false).x == 0);
        CHECK(s::MaskAnalog(s::Analog{0, 0, 0, true}, static_cast<int>(s::Axis::LeftTrigger), m, false).x == 1.0f);
        CHECK(s::MaskAnalog(trigger, -1, m, false).x == 0.8f);                    // unknown action passes
        CHECK(!s::MaskDigital(s::Digital{true, true}, 0, c::PadMask{}, true).state);
        CHECK(s::MaskAnalog(s::Analog{0, 1, 1, true}, static_cast<int>(s::Axis::LeftStick), c::PadMask{}, true).x == 0);
        CHECK(s::TriggerDown(0.5f) && !s::TriggerDown(0.2f));
    }
    {   // vtable slot from the flat wrapper code
        const unsigned char callDisp32[] = {0x48, 0x83, 0xEC, 0x38, 0x48, 0x8B, 0x01, 0x4C, 0x8D, 0x4C, 0x24, 0x20, 0xFF, 0x90, 0x88, 0x00, 0x00, 0x00};
        CHECK(s::VtableSlot(callDisp32, sizeof(callDisp32)) == s::DigitalDataSlot);
        const unsigned char jmpDisp32[] = {0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0, 0xA8, 0x00, 0x00, 0x00};
        CHECK(s::VtableSlot(jmpDisp32, sizeof(jmpDisp32)) == s::AnalogDataSlot);
        const unsigned char movThenJmp[] = {0x48, 0x8B, 0x01, 0x48, 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00, 0xFF, 0xE0};
        CHECK(s::VtableSlot(movThenJmp, sizeof(movThenJmp)) == s::DigitalDataSlot);
        const unsigned char disp8[] = {0x48, 0x8B, 0x01, 0xFF, 0x60, 0x30};
        CHECK(s::VtableSlot(disp8, sizeof(disp8)) == 6);
        const unsigned char ripCall[] = {0xFF, 0x15, 0x10, 0x00, 0x00, 0x00, 0xC3};
        CHECK(s::VtableSlot(ripCall, sizeof(ripCall)) == -1);
        const unsigned char stackLoad[] = {0x48, 0x8B, 0x44, 0x24, 0x28, 0xC3};
        CHECK(s::VtableSlot(stackLoad, sizeof(stackLoad)) == -1);
        const unsigned char zeros[16]{};
        CHECK(s::VtableSlot(zeros, sizeof(zeros)) == -1);
    }
    {   // trigger quick release: a partial let-up is a release, a partial pull a press
        const c::TriggerTuning on;                       // 30% drop, 10% rise
        c::TriggerShaper t;
        CHECK(t.Shape(0.0f, on) == 0.0f && !t.Pulled());
        CHECK(t.Shape(0.05f, on) == 0.0f);               // still within the first 10%
        CHECK(t.Shape(0.5f, on) == 0.5f && t.Pulled() && !t.ChangedEarly());
        CHECK(t.Shape(1.0f, on) == 1.0f);
        CHECK(t.Shape(0.85f, on) == 0.85f);              // a tired finger stays a hold (hold charge keeps charging)
        CHECK(t.Shape(0.92f, on) == 0.92f);
        CHECK(t.Shape(0.6f, on) == 0.0f && !t.Pulled() && t.ChangedEarly()); // let up 40% from the deepest: released for the game
        CHECK(t.Shape(0.55f, on) == 0.0f);               // drifting further out stays released
        CHECK(t.Shape(0.62f, on) == 0.0f);               // jitter below the 10% rise is not a pull
        CHECK(t.Shape(0.7f, on) == 0.7f && t.Pulled() && t.ChangedEarly());   // pulled again from 0.55: a new press
        CHECK(t.Shape(0.0f, on) == 0.0f && !t.Pulled() && !t.ChangedEarly()); // a full let-out is the game's own release
        // a light pull is let out at rest even though it never dropped 30%
        CHECK(t.Shape(0.2f, on) == 0.2f && t.Pulled());
        CHECK(t.Shape(0.01f, on) == 0.0f && !t.Pulled());
        // a light pull resting between 2% and its drop point passes through untouched
        CHECK(t.Shape(0.25f, on) == 0.25f && t.Shape(0.06f, on) == 0.06f && t.Pulled());
        // NaN and out-of-range reads
        c::TriggerShaper n;
        CHECK(n.Shape(std::nanf(""), on) == 0.0f && n.Shape(2.0f, on) == 1.0f && n.Shape(-1.0f, on) == 0.0f);
        // held from the first read (e.g. pulled through a loading screen): the game sees it at once
        c::TriggerShaper h; CHECK(h.Shape(1.0f, on) == 1.0f && h.Pulled());
        // switched off: raw values, and the state follows so switching on mid-hold is seamless
        c::TriggerTuning off; off.enabled = false;
        c::TriggerShaper o;
        CHECK(o.Shape(0.9f, off) == 0.9f && o.Shape(0.6f, off) == 0.6f && o.Pulled());
        CHECK(o.Shape(0.6f, on) == 0.6f && o.Shape(0.25f, on) == 0.0f);
        // XInput bytes: anything passed through comes back as the same byte
        c::TriggerShaper x; bool same = true;
        for (int b = 0; b <= 255; ++b) { const float out = x.Shape(b / 255.0f, on); if (out != 0.0f && std::lround(out * 255.0f) != b) same = false; }
        CHECK(same);
        // custom depths from the ini
        c::TriggerTuning wide; wide.releaseDrop = 0.5f; wide.pressRise = 0.2f;
        c::TriggerShaper w;
        CHECK(w.Shape(1.0f, wide) == 1.0f && w.Shape(0.6f, wide) == 0.6f && w.Shape(0.45f, wide) == 0.0f);
        CHECK(w.Shape(0.6f, wide) == 0.0f && w.Shape(0.7f, wide) == 0.7f);
    }
    std::printf("SteamInput checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
