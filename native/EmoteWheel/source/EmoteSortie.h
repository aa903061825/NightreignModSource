#pragma once
#include <cstddef>
#include <cstdint>

// 出击 screen watch: when the native expedition screen is up, the overlay draws a
// 「联机大厅」 entry in the free slot of its tab bar. F3 remains available.
// Read-only: counting thunks on entry 2 of
// the dialogs' vtables (their per-frame call, as EldenNR-Abyss watches the target
// list), chained to whatever was installed before; no game memory is written.
namespace ew::sortie {
enum Slot : int { Targets, Top, Matching, MessageDialog, ListSelect, SlotCount };

// Any thread, once. Classes not found stay uncounted (the entry then never shows).
void Install() noexcept;
std::uint64_t Count(int slot) noexcept;
const char* InstallSummary() noexcept;

// Native slot: 02_200_matching.gfx with the slot built in (永夜 ships it,
// ) has BackTabList/LobbyBack (dim icon) and
// TabList/LobbyTab (cursor glow, bright icon, NameZh/NameEn), all hidden. A pre-call thunk on entry 2 of MatchingTopDialog
// and MatchingTabControl (the game thread, inside the menu update) shows them as the render thread asks, through the
// game's own child lookup and SetVisible. Without that gfx (no clips found) or on another exe build (signatures differ)
// nothing changes and the overlay draws the entry itself.
namespace native {
enum Bits : unsigned { kBack = 1, kHover = 2, kEnglish = 4 };
constexpr std::uint64_t kFreshMs = 250;   // the slot counts as on screen this long after the last update that found it
void Want(unsigned bits) noexcept;        // render thread, per frame
bool Present(std::uint64_t nowMs) noexcept;
struct Stats {
    std::uint64_t topCalls = 0, tabCalls = 0, applies = 0, found = 0, missing = 0, badObject = 0;
    unsigned applied = 0; bool disabled = false; std::uint32_t faultCode = 0;
};
Stats GetStats() noexcept;
const char* Summary() noexcept;           // install result for the log
namespace testing {
// Runs the pre-call thunk in front of local functions: integer and xmm arguments arrive unchanged, the callback sees
// `self` and the kind on an aligned stack, and the result comes back. false + why on any difference.
bool PreThunk(char* why, std::size_t size) noexcept;
}
}

// Per presented frame, pure (tests drive it). Entry 2 of MatchingBossSelectDialog runs every
// menu frame while the 目标 tab shows (verified in game by Abyss), MatchingDialog's while the
// 匹配设定 tab shows (seen in game : they alternate with F2, MatchingTopDialog under both, all
// three stop when the screen closes). So the entry shows on 目标, and on 匹配设定 while the top
// dialog runs with it. MatchingTopDialog alone is trusted only after it ran ≥ kRunFrames frames
// together with the 目标 tab and later stopped (so an object updated everywhere never shows the
// entry). Message boxes and list pop-ups hide it. `tab`: the native tab whose dialog alone ticked
// within kFreshFrames (0 目标, 1 匹配设定), -1 while both or neither did (a switch in progress).
class Watch {
public:
    static constexpr std::uint64_t kTickFrames = 8, kRunFrames = 30, kStopFrames = 60, kFreshFrames = 4;
    struct State {
        bool targets = false, top = false, matching = false, modal = false, trusted = false, visible = false;
        int tab = -1;
        bool operator==(const State& o) const noexcept {
            return targets == o.targets && top == o.top && matching == o.matching && modal == o.modal && trusted == o.trusted && visible == o.visible &&
                tab == o.tab;
        }
    };
    State Step(const std::uint64_t (&counts)[SlotCount], std::uint64_t frame) noexcept {
        bool on[SlotCount]{};
        for (int i = 0; i < SlotCount; ++i) {
            if (counts[i] != last_[i]) { last_[i] = counts[i]; seen_[i] = frame; any_[i] = true; }
            on[i] = any_[i] && frame - seen_[i] <= kTickFrames;
        }
        topRun_ = on[Top] ? topRun_ + 1 : 0;
        topIdle_ = on[Top] ? 0 : topIdle_ + 1;
        if (on[Top] && on[Targets] && topRun_ >= kRunFrames) withTargets_ = true;
        if (withTargets_ && topIdle_ >= kStopFrames) stopped_ = true;
        State s;
        s.targets = on[Targets]; s.top = on[Top]; s.matching = on[Matching];
        s.modal = on[MessageDialog] || on[ListSelect];
        s.trusted = withTargets_ && stopped_;
        s.visible = !s.modal && (s.targets || (s.top && s.matching) || (s.trusted && s.top));
        const bool freshTargets = any_[Targets] && frame - seen_[Targets] <= kFreshFrames, freshMatching = any_[Matching] && frame - seen_[Matching] <= kFreshFrames;
        s.tab = s.top && freshTargets && !freshMatching ? 0 : s.top && freshMatching && !freshTargets ? 1 : -1;
        return s;
    }
private:
    std::uint64_t last_[SlotCount]{}, seen_[SlotCount]{}, topRun_ = 0, topIdle_ = 0;
    bool any_[SlotCount]{}, withTargets_ = false, stopped_ = false;
};
}
