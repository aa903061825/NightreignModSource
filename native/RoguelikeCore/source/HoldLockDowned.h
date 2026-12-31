#pragma once
#include <cmath>
#include <cstdint>

// One gesture belongs to the native lock action. Its elapsed value is the value BEFORE
// this sample, and the caller adds dt only when down is set. Never change its clock.
namespace hold_downed {
using Id = std::uint64_t;
enum class Mode : unsigned char { Off, On };
enum class Result : unsigned char {
    Waiting, Off, Chord, Chat, Disabled, NoPoints, NoAlly, Sinner, NotLockable,
    Range, Wall, Left, Invalid, Expired, Switched, OnlyCurrent, Fault
};
inline const char* Name(Result r) noexcept {
    switch (r) {
    case Result::Off: return "off";
    case Result::Chord: return "L3+R3";
    case Result::Chat: return "chat";
    case Result::Disabled: return "native-disabled";
    case Result::NoPoints: return "empty";
    case Result::NoAlly: return "no-downed-ally";
    case Result::Sinner: return "sinner";
    case Result::NotLockable: return "not-lockable";
    case Result::Range: return "distance";
    case Result::Wall: return "occluded";
    case Result::Left: return "departed";
    case Result::Invalid: return "invalid-list";
    case Result::Expired: return "expired";
    case Result::Switched: return "selected";
    case Result::OnlyCurrent: return "already-locked";
    case Result::Fault: return "read-fault";
    default: return "no-manager-update";
    }
}
struct Press {
    bool active{}, longEnough{}, done{}, changes{};
    Mode first{}, setting{};
    Result why{Result::Waiting}, veto{Result::Waiting};
    Id me{}, posted{};
    float seconds{};
    void Option(Mode option) noexcept {
        changes |= setting != option;
        setting = option;
    }
    void Down(float before, float dt, Mode option, Result blocked) noexcept {
        if (!active) { active = true; setting = first = option; }
        Option(option);
        seconds = before + dt;
        // 18 frames at 60 Hz, 36 at 120 Hz. Tolerate float accumulation only.
        longEnough |= seconds >= .3f - 1.e-6f;
        if (blocked != Result::Waiting && veto == Result::Waiting) veto = blocked;
        if (done) return;
        if (option == Mode::Off) { why = Result::Off; return; }
        if (veto != Result::Waiting) why = veto;
        else if (why == Result::Off) why = Result::Waiting;
    }
    bool Wants() const noexcept {
        return active && longEnough && setting != Mode::Off && !done && veto == Result::Waiting;
    }
    bool Tap(bool nativeTap) const noexcept {
        // Until the hold has acted, every release is the game's own tap, also with
        // L3 down (surge sprint) or chat open. Once it has acted, never a second time.
        return nativeTap && !done;
    }
};
// Distances as updated by 757D20. For a point out of view apply the same inequalities
// as for an aligned camera/player (758CB6..758D49). Do not award a new target the
// current target's time allowance, or treat a stale obstruction bit as a new ray.
struct Volume {
    float player, camera, margin, maxPlayer, nearPlayer, farPlayer, nearCamera, farCamera, offset;
    bool Within() const noexcept {
        if (!(player >= 0 && camera >= 0 && player <= margin + maxPlayer)) return false;
        return player <= nearPlayer + margin || player <= farPlayer + margin ||
               camera <= nearCamera + margin ||
               (camera <= farCamera + margin && player + offset <= farCamera + margin);
    }
};
struct Pick {
    std::uintptr_t node{};
    Id id{};
    float dot{}, distance{};
    bool MoreCentral(const Pick& other) const noexcept {
        if (dot != other.dot) return dot > other.dot;
        if (distance != other.distance) return distance < other.distance;
        return id < other.id;
    }
};
// Maximise the camera forward dot, not the player's facing dot. After the camera
// turns, ordering by angle again can starve the third player. Cycle by stable ID
// starting at the actual locked player and collapse multiple points on one actor.
struct Choices {
    Id current{};
    Pick centre{}, next{}, wrap{};
    void Add(Pick p) noexcept {
        if (!centre.node || p.MoreCentral(centre)) centre = p;
        if (p.id == current) return;
        Pick& slot = p.id > current ? next : wrap;
        if (!slot.node || p.id < slot.id || (p.id == slot.id && p.MoreCentral(slot))) slot = p;
    }
    Pick Best() const noexcept {
        if (!current) return centre;
        return next.node ? next : wrap.node ? wrap : centre;
    }
};
#ifdef NATIVE_SELFTEST
inline bool Fixtures() noexcept {
    for (Mode m : {Mode::Off, Mode::On}) {
        for (int n : {3, 15, 18, 22, 27, 34}) {
            Press p{};
            for (int k = 0; k < n; ++k) {
                p.Down(k / 60.f, 1 / 60.f, m, Result::Waiting);
                if (p.Wants() != (m != Mode::Off && k == 17) || p.Tap(false)) return false;
                p.done |= p.Wants();
            }
            if (p.Tap(n < 30) != (n < 30 && (m == Mode::Off || n < 18))) return false;
        }
    }
    Press p{};
    p.Down(.29f,.02f,Mode::On,Result::Waiting);
    if (!p.Wants() || !p.Tap(true)) return false;
    p.Down(.31f,.01f,Mode::Off,Result::Waiting);
    if (p.Wants() || !p.Tap(true)) return false;
    p.Down(.32f,.01f,Mode::On,Result::Chord);
    p.Down(.33f,.01f,Mode::On,Result::Waiting);
    if (p.Wants() || !p.Tap(true)) return false;
    p.done=true;p.Option(Mode::Off);
    if (p.Wants() || p.Tap(true)) return false;
    Choices c{};
    c.current=20;
    c.Add({1,30,-1.f,3}); c.Add({2,10,.5f,1}); c.Add({3,20,.99f,1});
    if (c.Best().id != 30) return false;
    puts("HOLD_LOCK_RULES_PASS|native-clock|threshold|on-off|chord|cycle");
    return true;
}
#endif
} // namespace hold_downed
