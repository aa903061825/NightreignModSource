// 出击 screen entry: when the watch shows it (EmoteSortie.h) and where it takes clicks (EmoteUi.h).
#include "../source/EmoteSortie.h"
#include "../source/EmoteUi.h"
#include <cstdio>
namespace s = ew::sortie;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool v, const char* e, int line) { ++checks; if (!v) { ++failures; std::printf("FAIL line %d: %s\n", line, e); } }
#define CHECK(v) Check((v), #v, __LINE__)
// Feeds frames; the listed slots tick once per frame.
struct Feed {
    s::Watch watch; std::uint64_t counts[s::SlotCount]{}, frame = 0; s::Watch::State last{};
    s::Watch::State Run(int frames, bool targets, bool top, bool modal = false, bool matching = false) {
        for (int i = 0; i < frames; ++i) {
            if (targets) ++counts[s::Targets];
            if (top) ++counts[s::Top];
            if (modal) ++counts[s::MessageDialog];
            if (matching) ++counts[s::Matching];
            last = watch.Step(counts, ++frame);
        }
        return last;
    }
};
bool Hit(float w, float h, float x, float y) { return ew::ui::SortieEntryHit(ImVec2(w, h), ImVec2(x, y)); }
}
int main() {
    {   // nothing ticks: nothing shows
        Feed f; CHECK(!f.Run(100, false, false).visible);
    }
    {   // the 目标 tab shows it at once; it goes a few frames after the tab stops
        Feed f;
        CHECK(f.Run(1, true, false).visible);
        CHECK(f.Run(s::Watch::kTickFrames, false, false).visible);   // short gaps (menus tick at 60 Hz, present can run faster)
        CHECK(!f.Run(1, false, false).visible);
    }
    {   // a message box or list pop-up over the screen hides it
        Feed f;
        CHECK(f.Run(10, true, false).visible);
        const auto st = f.Run(1, true, false, true); CHECK(st.modal && !st.visible);
        CHECK(!f.Run(s::Watch::kTickFrames, true, false).visible);
        CHECK(f.Run(1, true, false).visible);
    }
    {   // the whole-screen dialog alone is not trusted before it was seen with the 目标 tab and then stopped
        Feed f;
        CHECK(!f.Run(200, false, true).visible);
        CHECK(!f.Run(100, true, true).trusted);                      // with the tab, but it never stopped
        CHECK(!f.Run(200, false, true).visible);                     // 匹配设定 tab: still only the 目标 tab shows it
    }
    {   // an object that runs everywhere never stops, so it never shows the entry on its own
        Feed f;
        f.Run(50, true, true); f.Run(500, false, true);
        CHECK(!f.last.trusted && !f.last.visible);
    }
    {   // seen with the 目标 tab, then stopped (screen closed): from then on it shows the entry on the 匹配设定 tab too
        Feed f;
        f.Run(static_cast<int>(s::Watch::kRunFrames), true, true);
        f.Run(static_cast<int>(s::Watch::kStopFrames + s::Watch::kTickFrames), false, false);
        CHECK(f.last.trusted && !f.last.visible);
        CHECK(f.Run(1, false, true).visible);                        // 匹配设定
        CHECK(!f.Run(1, false, true, true).visible);                 // pop-up over it
        CHECK(!f.Run(s::Watch::kTickFrames + 1, false, false).visible);
    }
    {   // too short a run with the tab does not count (both stay "on" kTickFrames after their last tick)
        Feed f;
        f.Run(static_cast<int>(s::Watch::kRunFrames - s::Watch::kTickFrames) - 1, true, true);
        f.Run(200, false, false);
        CHECK(!f.last.trusted);
        CHECK(!f.Run(1, false, true).visible);
    }
    {   // 匹配设定 tab (MatchingDialog with the top dialog): shown at once, no trust needed; the current tab follows the dialogs
        Feed f;
        auto st = f.Run(20, true, true);
        CHECK(st.visible && st.tab == 0);
        st = f.Run(1, false, true, false, true);                      // F2: 目标's dialog stops, MatchingDialog starts
        CHECK(st.visible && st.tab == -1);                            // 目标 ticked a frame ago: a switch in progress
        st = f.Run(static_cast<int>(s::Watch::kFreshFrames), false, true, false, true);
        CHECK(st.visible && st.tab == 1 && !st.trusted);
        st = f.Run(static_cast<int>(s::Watch::kTickFrames), false, true, false, true);
        CHECK(st.visible && st.tab == 1 && !st.targets);
        CHECK(!f.Run(1, false, true, true, true).visible);            // a pop-up over it
        CHECK(f.Run(static_cast<int>(s::Watch::kTickFrames + 1), false, false, false, true).tab == -1);   // MatchingDialog without the screen
        CHECK(!f.last.visible);
    }
    {   // hit box: on the free slot right of 匹配设定, nowhere near the tabs, F2 or the list
        CHECK(Hit(1920, 1080, 443, 187)); CHECK(Hit(1920, 1080, 407, 155)); CHECK(!Hit(1920, 1080, 479, 187));
        CHECK(!Hit(1920, 1080, 327, 187)); CHECK(!Hit(1920, 1080, 554, 187)); CHECK(!Hit(1920, 1080, 443, 300));
        CHECK(Hit(3840, 2160, 886, 374));                             // 4K: twice the size
        CHECK(Hit(2560, 1080, 763, 187) && !Hit(2560, 1080, 443, 187)); // ultrawide: the 16:9 UI sits in the middle
        CHECK(Hit(1440, 900, 332.25f, 45 + 187 * 0.75f));             // 16:10: letterboxed top and bottom
    }
    {   // the gfx slot: its own icon box (408,150)-(482,224) centred at x 445
        auto N = [](float x, float y) { return ew::ui::SortieEntryHit(ImVec2(1920, 1080), ImVec2(x, y), true); };
        CHECK(N(445, 187)); CHECK(N(408, 160)); CHECK(N(481.5f, 210)); CHECK(!N(407.5f, 187)); CHECK(!N(482, 187));
        CHECK(!N(327, 187)); CHECK(!N(445, 300));
        CHECK(ew::ui::SortieEntryHit(ImVec2(3840, 2160), ImVec2(890, 374), true));
    }
    {   // the pre-call thunk in front of the dialogs' entry 2
        char why[64] = "";
        const bool ok = s::native::testing::PreThunk(why, sizeof why);
        if (!ok) std::printf("pre-call thunk: %s\n", why);
        CHECK(ok);
    }
    std::printf("SortieTests checks=%u failures=%u\n", checks, failures);
    return failures ? 1 : 0;
}
