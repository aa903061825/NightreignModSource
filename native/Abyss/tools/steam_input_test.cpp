// Offline check of src/steam_input_mute.h:
//  - the slot reader against the game's own steam_api64.dll (mapped without running it);
//  - wrapping, chaining and reading on a stand-in interface compiled with the same
//    member-function convention as steamclient (struct results through a hidden pointer).
// usage: AbyssSteamInputTests <game steam_api64.dll>
#include "../src/steam_input_mute.h"
#include <cstdio>
#include <initializer_list>

namespace {
using steam_input::Analog;
using steam_input::Digital;
int checks = 0, failures = 0;
void Check(bool ok, const char* what) { ++checks; if (!ok) { ++failures; std::printf("FAIL %s\n", what); } }
bool Same(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

// Pad 0x111: A held, right trigger 0.8, right stick (0.5, -1). Pad 0x222: d-pad up, left trigger 0.3.
// Handles: digital 100 + index in Pad::kButtonActions, analog 200 + index in Pad::kAxisActions.
// ISteamInput006 declaration order up to GetAnalogActionData (slot 21).
class FakeInput {
public:
    virtual bool Init(bool) { return true; }
    virtual bool Shutdown() { return true; }
    virtual bool SetInputActionManifestFilePath(const char*) { return true; }
    virtual void RunFrame(bool) {}
    virtual bool BWaitForData(bool, unsigned) { return false; }
    virtual bool BNewDataAvailable() { return false; }
    virtual int GetConnectedControllers(std::uint64_t* out) { out[0] = 0x111; out[1] = 0x222; return pads; }
    virtual void EnableDeviceCallbacks() {}
    virtual void EnableActionEventCallbacks(void*) {}
    virtual std::uint64_t GetActionSetHandle(const char*) { return 1; }
    virtual void ActivateActionSet(std::uint64_t, std::uint64_t) {}
    virtual std::uint64_t GetCurrentActionSet(std::uint64_t) { return 1; }
    virtual void ActivateActionSetLayer(std::uint64_t, std::uint64_t) {}
    virtual void DeactivateActionSetLayer(std::uint64_t, std::uint64_t) {}
    virtual void DeactivateAllActionSetLayers(std::uint64_t) {}
    virtual int GetActiveActionSetLayers(std::uint64_t, std::uint64_t*) { return 0; }
    virtual std::uint64_t GetDigitalActionHandle(const char* name) {
        if (!manifest) return 0;
        for (int i = 0; i < steam_input::Pad::kButtons; ++i) if (Same(name, steam_input::Pad::kButtonActions[i])) return 100 + i;
        return 0;
    }
    virtual Digital GetDigitalActionData(std::uint64_t pad, std::uint64_t action) {
        ++digitalCalls;
        const bool a = pad == 0x111 && action == 100, up = pad == 0x222 && action == 104, rb = pad == 0x111 && action == 111;
        return Digital{a || up || rb, true};
    }
    virtual int GetDigitalActionOrigins(std::uint64_t, std::uint64_t, std::uint64_t, int*) { return 0; }
    virtual const char* GetStringForDigitalActionName(std::uint64_t) { return ""; }
    virtual std::uint64_t GetAnalogActionHandle(const char* name) {
        if (!manifest) return 0;
        for (int i = 0; i < 4; ++i) if (Same(name, steam_input::Pad::kAxisActions[i])) return 200 + i;
        return 0;
    }
    virtual Analog GetAnalogActionData(std::uint64_t pad, std::uint64_t action) {
        ++analogCalls;
        Analog r{3, 0, 0, true};
        if (pad == 0x111 && action == 201) r.x = 0.8f;
        if (pad == 0x111 && action == 203) { r.x = 0.5f; r.y = -1.0f; }
        if (pad == 0x222 && action == 200) r.x = 0.3f;
        return r;
    }
    int pads = 2, digitalCalls = 0, analogCalls = 0;
    bool manifest = true;
};
class FakeInputB : public FakeInput {};  // its own vtable, for the other wrapping order

bool blocked = false;
steam_input::Pad ours, oursB;
int ourDigital = 0, otherDigital = 0;
// Another plugin's wrapper: hides RB (pad_r_shoulder) from everyone above it.
steam_input::DigitalFn otherNext = nullptr, otherNextB = nullptr;
Digital* OtherDigital(void* self, Digital* out, std::uint64_t pad, std::uint64_t action) {
    ++otherDigital; out = otherNext(self, out, pad, action); if (action == 111) out->state = false; return out;
}
Digital* OtherDigitalB(void* self, Digital* out, std::uint64_t pad, std::uint64_t action) {
    ++otherDigital; out = otherNextB(self, out, pad, action); if (action == 111) out->state = false; return out;
}
// Same bodies as the production wrappers.
Digital* OurDigital(void* self, Digital* out, std::uint64_t pad, std::uint64_t action) {
    ++ourDigital; out = ours.digital(self, out, pad, action); if (out && blocked) out->state = false; return out;
}
Analog* OurAnalog(void* self, Analog* out, std::uint64_t pad, std::uint64_t action) {
    out = ours.analog(self, out, pad, action); if (out && blocked) out->x = out->y = 0; return out;
}
Digital* OurDigitalB(void* self, Digital* out, std::uint64_t pad, std::uint64_t action) {
    ++ourDigital; out = oursB.digital(self, out, pad, action); if (out && blocked) out->state = false; return out;
}
Analog* OurAnalogB(void* self, Analog* out, std::uint64_t pad, std::uint64_t action) {
    out = oursB.analog(self, out, pad, action); if (out && blocked) out->x = out->y = 0; return out;
}
steam_input::Methods MethodsOf(FakeInput& fake) {
    steam_input::Methods m;
    m.self = &fake; m.table = *reinterpret_cast<void***>(&fake);
    m.controllers = 6; m.digitalHandle = 16; m.digital = 17; m.analogHandle = 20; m.analog = 21;
    return m;
}
// What the game sees: a virtual call through the (patched) vtable.
void GameView(FakeInput& game, const char* order, bool expectRb) {
    char what[160];
    for (bool b : {false, true}) {
        blocked = b;
        const Digital a = game.GetDigitalActionData(0x111, 100);
        std::snprintf(what, sizeof what, "%s: game A %s", order, b ? "muted while blocked" : "passes when free");
        Check(a.state == !b && a.active, what);
        const Digital rb = game.GetDigitalActionData(0x111, 111);
        std::snprintf(what, sizeof what, "%s: other plugin's RB hide %s", order, expectRb ? "kept" : "n/a");
        Check(!rb.state, what);
        const Analog stick = game.GetAnalogActionData(0x111, 203);
        std::snprintf(what, sizeof what, "%s: game right stick %s", order, b ? "zero while blocked" : "passes when free");
        Check(b ? stick.x == 0 && stick.y == 0 && stick.active && stick.mode == 3 : stick.x == 0.5f && stick.y == -1.0f, what);
    }
    blocked = false;
}
// rbHidden: the other plugin sits below our wrapper, so our read goes through it.
void ReadView(steam_input::Pad& pad, const char* order, bool rbHidden) {
    char what[160];
    blocked = true;  // our own read sits below our wrapper
    XINPUT_STATE s{};
    std::snprintf(what, sizeof what, "%s: read sees both pads", order); Check(pad.Read(s), what);
    const XINPUT_GAMEPAD& g = s.Gamepad;
    std::snprintf(what, sizeof what, "%s: read merges A + d-pad up%s", order, rbHidden ? ", RB hidden by the plugin below" : " + RB (plugin above us)");
    Check(g.wButtons == (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_DPAD_UP | (rbHidden ? 0 : XINPUT_GAMEPAD_RIGHT_SHOULDER)), what);
    std::snprintf(what, sizeof what, "%s: read triggers", order);
    Check(g.bLeftTrigger == BYTE(0.3f * 255.0f) && g.bRightTrigger == BYTE(0.8f * 255.0f), what);
    std::snprintf(what, sizeof what, "%s: read right stick", order);
    Check(g.sThumbRX == SHORT(0.5f * 32767.0f) && g.sThumbRY == -32767 && g.sThumbLX == 0, what);
    blocked = false;
}
}  // namespace

int main(int argc, char** argv) {
    // 1. Slots from the game's own flat thunks (mapped as an image; nothing in it runs).
    HMODULE api = argc > 1 ? LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES) : nullptr;
    Check(api != nullptr, "game steam_api64.dll mapped");
    steam_input::Methods m;
    Check(steam_input::Layout(api, m), "game thunks line up with the known layout");
    Check(m.controllers == 6 && m.digitalHandle == 16 && m.digital == 17 && m.analogHandle == 20 && m.analog == 21,
        "game slots 6/16/17/20/21 (GetConnectedControllers, digital handle/data, analog handle/data)");
    Check(m.type == 37, "game slot 37 (GetInputTypeForHandle: PlayStation names in hints)");
    // A thunk someone already redirected, or code without a vtable call, is not trusted.
    const unsigned char jumped[] = {0xE9, 1, 2, 3, 4, 0xFF, 0x90, 0x88, 0, 0, 0};
    const unsigned char plain[] = {0x48, 0x8B, 0x01, 0xC3, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    const unsigned char odd[] = {0x48, 0x8B, 0x01, 0xFF, 0x60, 0x0C};
    Check(steam_input::SlotOffset(jumped) == -1 && steam_input::SlotOffset(plain) == -1 && steam_input::SlotOffset(odd) == -1,
        "redirected / non-dispatch / unaligned thunks rejected");
    Check(!steam_input::Layout(GetModuleHandleW(L"kernel32.dll"), m), "a module without the Steam Input flat API is refused");

    // 2. Another plugin wrapped first, then us.
    FakeInput game;
    steam_input::Methods fm = MethodsOf(game);
    Check(steam_input::Patch(&fm.table[17], reinterpret_cast<void*>(OtherDigital), reinterpret_cast<void**>(&otherNext)), "other plugin wraps first");
    Check(steam_input::Wrap(ours, fm, OurDigital, OurAnalog), "we wrap on top");
    Check(!steam_input::Patch(&fm.table[17], reinterpret_cast<void*>(OurDigital), reinterpret_cast<void**>(&otherNext)), "wrapping twice refused");
    GameView(game, "other-then-ours", true);
    Check(ourDigital > 0 && otherDigital > 0 && game.digitalCalls > 0, "other-then-ours: both wrappers and Steam's method ran");
    ReadView(ours, "other-then-ours", true);
    game.manifest = false;
    steam_input::Pad early; early.self = &game; early.digital = ours.digital; early.analog = ours.analog;
    early.controllers = ours.controllers; early.digitalHandle = ours.digitalHandle; early.analogHandle = ours.analogHandle;
    XINPUT_STATE none{};
    Check(!early.Read(none), "no read before the game loaded its manifest");
    game.manifest = true;
    game.pads = 0;
    XINPUT_STATE empty{};
    Check(!ours.Read(empty), "no Steam pad, no read");

    // 3. Us first, then the other plugin.
    FakeInputB gameB;
    steam_input::Methods bm = MethodsOf(gameB);
    Check(steam_input::Wrap(oursB, bm, OurDigitalB, OurAnalogB), "we wrap first");
    Check(steam_input::Patch(&bm.table[17], reinterpret_cast<void*>(OtherDigitalB), reinterpret_cast<void**>(&otherNextB)), "other plugin wraps on top");
    GameView(gameB, "ours-then-other", true);
    ReadView(oursB, "ours-then-other", false);

    std::printf("{\"status\":\"%s\",\"checks\":%d,\"failures\":%d}\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures ? 1 : 0;
}
