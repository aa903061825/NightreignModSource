// Offline: the teammate invitation (card → corner badge) and the key that opens / closes the teammate
// screen, through the real AbyssUI and OverlayCore-like frames. No game, Steam, window or GPU.
#include <windows.h>
#include <iostream>
#include <stdexcept>
#include "gfx_dx12.h"
#include "abyss_ui.h"
static int checks = 0;
static void Check(bool p, const char* text) { ++checks; if (!p) throw std::runtime_error(text); }
int main() {
 try {
    ImGui::CreateContext(); auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
    io.DisplaySize = {1920, 1080}; io.DeltaTime = 1.f / 60; ImFont* f = io.Fonts->AddFontDefault();
    unsigned char* pixels = nullptr; int width = 0, height = 0; io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height); io.Fonts->SetTexID(1);
    SpriteBank empty; AbyssUI u; u.Init(&empty, f, f, L""); u.client = true;
    abyss_party::View room; room.active = true; room.count = 3;
    for (int i = 0; i < 3; ++i) { auto& m = room.members[i]; m.id = 76561198000000001ull + i; m.host = i == 0; m.self = i == 1; m.name = "P"; }
    u.party = &room;
    int cues = 0; u.onCue = [&](AbyssUiCue) { ++cues; };
    PartyInvite st; st.host = room.Host(); st.key = "F9";
    // One overlay frame: BuildFrame draws the invitation whenever it wants to show, else only follows the room.
    auto frame = [&](const UiInput& in, float dt) {
        const bool draw = (st.hostOpen && st.allowed) || u.InviteActive();
        if (!draw) { u.FrameInvite(st, in, dt, nullptr, {}); return; }
        ImGui::NewFrame(); u.FrameInvite(st, in, dt, ImGui::GetForegroundDrawList(), io.DisplaySize); ImGui::Render();
    };
    auto run = [&](float seconds) { UiInput none{}; for (float t = 0; t < seconds; t += .05f) frame(none, .05f); };
    UiInput key{}; key.invite = true;

    st.allowed = true; run(1);
    Check(u.InviteStage() == 0 && !u.InviteActive(), "invitation without the host's screen");
    st.hostOpen = true; run(.5f);
    Check(u.InviteStage() == 1 && u.InviteShown() && cues == 1, "host opened 永夜: no card (or no cue)");
    frame(key, .05f);
    Check(u.TakeInviteOpen() && !u.TakeInviteOpen(), "key on the card did not ask once to open");
    run(10.5f);
    Check(u.InviteStage() == 2 && u.InviteShown(), "card did not fold into the corner badge after 10 s");
    frame(key, .05f); Check(u.TakeInviteOpen(), "key on the badge did not open");
    st.hostOpen = false; run(1);
    Check(u.InviteStage() == 0 && !u.InviteActive(), "badge outlived the host's screen");
    frame(key, .05f); Check(!u.TakeInviteOpen(), "key opened with the host's screen closed");
    st.hostOpen = true; run(.5f);
    Check(u.InviteStage() == 2 && cues == 3, "reopened within 45 s: expected the badge (no second card)");
    // Our own screen up: the invitation goes away and the key does nothing here.
    st.allowed = false; frame(key, .05f); Check(!u.TakeInviteOpen(), "key acted under our own screen");
    run(1); Check(!u.InviteActive(), "invitation stayed over our own screen");
    // The host closes and reopens while nothing of ours is drawn (null draw list): still followed.
    st.hostOpen = false; run(.2f); st.hostOpen = true; run(.2f);
    st.allowed = true; run(.5f);
    Check(u.InviteStage() == 2, "after our screen closed: expected the badge, not a card or nothing");
    // A click on the badge (screen pixels) opens; a click elsewhere does not.
    UiInput miss{}; miss.click = true; miss.mouse = {400, 600}; frame(miss, .05f); Check(!u.TakeInviteOpen(), "stray click opened");
    UiInput hit{}; hit.click = true; hit.mouse = {1700, 127}; frame(hit, .05f); Check(u.TakeInviteOpen(), "click on the badge did not open");
    // No room owner known yet: nothing to show.
    { AbyssUI v; v.Init(&empty, f, f, L""); PartyInvite none; none.hostOpen = none.allowed = true;
      ImGui::NewFrame(); v.FrameInvite(none, key, .05f, ImGui::GetForegroundDrawList(), io.DisplaySize); ImGui::Render();
      Check(!v.InviteActive() && !v.TakeInviteOpen(), "invitation without a host"); }
    // The key toggles the teammate screen; the host's own screen ignores it.
    auto screen = [&](AbyssUI& s, const UiInput& in) { ImGui::NewFrame(); s.Frame(in, 1.f / 60, ImGui::GetForegroundDrawList(), io.DisplaySize); ImGui::Render(); };
    { AbyssUI s; s.Init(&empty, f, f, L""); s.client = true; s.Open(); s.DebugSkipIntro(); screen(s, {});
      screen(s, key); for (int n = 0; n < 30; ++n) screen(s, {});
      Check(!s.Visible(), "key did not close the teammate screen"); }
    { AbyssUI s; s.Init(&empty, f, f, L""); s.client = false; s.Open(); s.DebugSkipIntro(); screen(s, {});
      screen(s, key); for (int n = 0; n < 30; ++n) screen(s, {});
      Check(s.Visible(), "key closed the host's own screen"); }
    std::cout << "{\"status\":\"PASS\",\"checks\":" << checks << ",\"gameLaunched\":false,\"osInputSent\":false}" << std::endl;
    ImGui::DestroyContext(); return 0;
 } catch (const std::exception& e) { std::cerr << "INVITE_TEST_FAILED: " << e.what() << std::endl; return 1; }
}
