#pragma once
// The Tracker pulls a downed teammate in with the grapple, presses the heavy attack, and does with it what Artorias does: the sword through it, the abyss
// gathered, up and over the shoulder, once round and away. Every machine shows it on its own copies: the clip of its own copy of the Tracker is the clock, the
// ally hangs on that copy's sword, and only this is sent: who it is, where it comes down, how long it flies, and where it would lie if it is flung back.
// Not up yet after the blast, it is flung back to the Tracker; whether it is, the ally's own machine says, which alone knows its gauge.
// Never over an edge: see AllyTossGround.h and AllyTossSafety.inc.
#include "BeastCarry.h"
#include "AllyTossPose.generated.h"
#include <atomic>
namespace beast_ride::toss {
using pose::Q; using pose::V; using pose::Bone; using carry::Add; using carry::Sub; using carry::Mul; using carry::Len; using carry::Ramp;
inline constexpr U32 kClip = 318500050u;
inline constexpr float PinS = 15.f / ClipHz, AimS = 171.f / ClipHz, LetS = 191.f / ClipHz, LandS = LetS + 20.f / PoseHz, LungeS = 12.f / ClipHz, TellS = 72.f / ClipHz;   // seconds of the clip: the sword goes in, the aim is fixed, it lets go; LandS: of the table, where the ally touches the ground
inline constexpr float EndS = 240.f / ClipHz, TurnEndS = 183.f / ClipHz, HoldEndS = 186.f / ClipHz, JoinS = 9.f / ClipHz;
inline constexpr float PoseFrame(float sec) noexcept { return sec < LetS ? sec * ClipHz : 191.f + (sec - LetS) * PoseHz; }
inline constexpr float NearM = 4.5f, NearUpM = 1.5f, LungeM = 1.6f, BackM = .7f, WithoutM = 8.f, LeastM = 4.f, MostM = 14.f, ShortM = 1.5f, Pull = 24.f, LieM = .37f, BodyM = .35f, FarM = 6.f;   // WithoutM: how far without a lock; LieM: of the chest as it comes down
inline constexpr float RiseS = .28f, OverS = .5f, QuietS = .3f; inline constexpr Ms WatchMs = 2500, HookMs = 1500, StaleMs = 1500, SayMs = 150;   // RiseS .. OverS: after the fall, from the last of the table to the pose of its own
inline constexpr float DropM = 1.5f, DropPer = .25f, RiseM = 2.5f, RingM = .8f, RingDrop = 1.2f, AheadM = .45f, StepM = 1.2f;   // an edge: how far below the thrower it may come down (and more for every metre of the way), solid ground this far round it, and this far ahead of the thrower
inline constexpr float StillS = 4.f / 60, SkidS = 26.f / 60, SkidM = .62f, NearestM = 1.f; inline constexpr Ms GraceMs = 5000, LateMs = 1200;   // flung back: pressed into the ground, sliding out; its seconds stand still as long after it; an answer later than that is not shown any more
inline constexpr float MashGauge = 3; inline constexpr int MashMost = 10;                         // on the sword the ally strikes for itself: of the gauge for each press, and how often
inline constexpr float PullM = 1.1f, PullInS = .76f, PullOutS = .64f, PullTillS = 2.96f;             // the camera stands further back for both of them
inline constexpr float StabS[] = {PinS, 70.f / ClipHz}, StabGauge = 15, LandGauge = 60, SplashGauge = 30, BlastM = 4;      // of the rescue gauge: each time the sword goes in, as it comes down for the ally, and for whoever else lies within the blast (90 total, up to 120 with 10 presses)
inline constexpr int Stabs = 2;

enum class Phase : U8 { None, Hold, Fly, Over, Cut };                                          // Over: it has come down and the blow is out; Cut: nothing came of it, no blow and no rescue
enum Kind_ : U8 { Ground, Foe, Wall, Feet, Kinds };                                                // what the ally comes down on: where it was thrown, short of it, at the thrower's feet
#pragma pack(push, 1)
struct Word { Id who; U32 serial; U8 phase, kind; std::uint16_t ms; std::int16_t face, at[3]; std::uint16_t fly; U8 back; std::int16_t rest[3]; };   // the Tracker -> everyone. ms: of the clip; at: the ground it comes down on, from where the Tracker stood as the aim was fixed, cm along the axes of the world; fly: ms in the air; back: there is a safe place in front of the Tracker for one that is flung back, rest: the ground there, as at
struct Answer { Id lord; U32 serial; };                                                            // the ally -> everyone: this throw of that Tracker did not get it up, it flies back
#pragma pack(pop)
static_assert(sizeof(Word) == 33 && sizeof(Answer) == 12);
inline bool Aimed(const Word& w) noexcept { return w.phase == U8(Phase::Fly) || w.phase == U8(Phase::Over); }   // it says where to
inline bool Valid(const Word& w) noexcept { return w.phase <= U8(Phase::Cut) && w.kind < Kinds && w.back < 2 && (w.phase == U8(Phase::None) || (w.who && w.serial)) && (!Aimed(w) || (w.fly >= 50 && w.fly <= 2000)); }
struct Told {                                                                                     // as another machine hears it
    Word w{}; Ms at{}, heard{}; bool any{}; U32 seq{}, floor{};                                      // floor: the last throw heard of from this player, before it left and came back
    void Take(const Word& m, U32 said, Ms now) noexcept {                                          // every word travels twice, and one may be seconds late. Serials go on from the wall clock (Frame), so a game started anew is ahead of its old words
        if (!Valid(m) || !m.serial || (floor && !Newer(m.serial, floor))) return;
        if (any && (Newer(w.serial, m.serial) || (m.serial == w.serial && (m.phase < w.phase || (m.phase == w.phase && !Newer(said, seq)))))) return;
        const Ms from = now > m.ms ? now - m.ms : 0; at = any && m.serial == w.serial && from > at ? at : from;   // the word that was the least on its way is right: the clip does not go back
        w = m; heard = now; seq = said; any = true;
    }
    bool Live(Ms now) const noexcept { return any && now - heard < StaleMs && (w.phase == U8(Phase::Hold) || Aimed(w)); }
};
// The clip as the character's queue has it. An ended one stays in there for a few pushes and stands still while the queue goes on; in a pause the queue stands still as well.
struct Clip {
    bool on{}, spent{}; float t{}, seen{-1}; U32 write{99}; Ms movedAt{}; U32 count{};               // spent: this one has been dealt with
    void Read(bool found, float at, U32 w, Ms now) noexcept {
        if (!found) { if (on && now - movedAt > 100) on = false; if (!on) seen = -1; write = w; return; }
        const bool moved = std::fabs(at - seen) > 1e-4f;
        if (on) { if (moved && at < t - .2f) { ++count; spent = false; } if (moved || w == write) movedAt = now; else if (now - movedAt > 100) on = false; }
        else if (moved && (seen < 0 || at < seen)) { on = true; spent = false; ++count; movedAt = now; }
        if (on) t = at; seen = at; write = w;
    }
};

// ---- the way through the air, of the chest
struct Flight { V from{}, to{}; float s{}, up{}; };
inline Flight Throw(const V& from, const V& to, float seconds) noexcept { return {from, to, seconds, (to.y - from.y) / seconds + Pull * seconds / 2}; }
inline V At(const Flight& f, float t) noexcept { t = t < 0 ? 0 : t > f.s ? f.s : t; const float u = t / f.s; return {f.from.x + (f.to.x - f.from.x) * u, f.from.y + f.up * t - Pull * t * t / 2, f.from.z + (f.to.z - f.from.z) * u}; }
inline float FlyS(float metres) noexcept { return std::clamp(.217f + (metres - 4) * .0317f, .15f, .6f); }
inline V Out(const V& v, float yaw) noexcept { return pose::Turn(pose::AboutY(yaw + 3.14159265f), v); }   // the character's own space (forward -Z) -> the world. yaw: its heading
struct Blow { V at{}; float s{}, metres{}; U8 kind{}; };                                            // at: the ground
// ---- edges. ray: as carry::Air. Without one (-1) the ground is taken to be level
template <class R> inline bool Under(R&& ray, const V& p, float up, float down, float& y) noexcept {   // the ground at p, no more than this above or below it
    float f = 1; V n{}; const V top{p.x, p.y + up, p.z}; const int hit = ray(top, Sub(top, {0, up + down, 0}), f, n); if (hit < 0) { y = p.y; return true; }
    if (!hit || n.y < .5f || f < .01f) return false; y = top.y - (up + down) * f; return true;
}
template <class R> inline bool Firm(R&& ray, const V& p) noexcept {                                // coarse edge test only; ground::Test decides actual clearance and support
    for (int i = 0; i < 8; ++i) { const float a = float(i) * .78539816f; const V d{RingM * std::cos(a), 0, RingM * std::sin(a)}, from{p.x, p.y + .5f, p.z}; float f = 1, y{}; V n{}; if (ray(from, Add(from, d), f, n) > 0) continue; if (!Under(ray, Add(p, d), RingDrop, RingDrop, y)) return false; }
    return true;
}
inline V Stand(const float (&down)[3], float size, float heading) noexcept { return Out({-down[0] * size, 0, -down[2] * size}, heading); }   // from the chest of one that lies there to its own point
#include "AllyTossGround.h"
// Where it comes down: as far as wanted, or shorter until there is firm ground and nothing in the way; the first enemy on the way stops it.
template <class R> inline Blow Trajectory(const V& feet, float yaw, float want, float size, const carry::Body* foes, int n, R&& ray) noexcept {
    const V to{std::sin(yaw), 0, std::cos(yaw)}, from = Add(feet, Out(Mul({OffAt[0], OffAt[1], OffAt[2]}, size), yaw)), own = Stand(ChestDown, size, yaw + LayEnd); float f = 1, short_ = 1e9f; V up{};
    const auto floor_ = [&](float m, float& y) {
        const V c{feet.x + to.x * m, feet.y, feet.z + to.z * m}; if (!Under(ray, c, RiseM, DropM + DropPer * std::fabs(m), y)) return false;
        const V at{c.x + own.x, y, c.z + own.z}; float on{}; return Under(ray, at, RingDrop, RingDrop, on) && Firm(ray, {at.x, on, at.z});
    };
    const auto close = [&](float m) {                                                              // no such place out there: just in front of the thrower, or behind (it has come from there), and at worst where the thrower stands
        const V waist{feet.x, feet.y + .8f, feet.z}; for (float y{}; m > -1.3f; m -= .25f) if (V n{}; floor_(m, y) && ray(waist, Add(waist, Mul(to, m)), f, n) <= 0) return Blow{{feet.x + to.x * m, y, feet.z + to.z * m}, FlyS(m), m, U8(Feet)};
        return Blow{{feet.x - own.x, feet.y, feet.z - own.z}, FlyS(0), 0, U8(Feet)};
    };
    if (const V chest{feet.x, feet.y + 1.3f * size, feet.z}; ray(chest, from, f, up) > 0)                // the sword itself reaches into a wall: it comes down on this side of it
        return close(std::clamp(((from.x - feet.x) * to.x + (from.z - feet.z) * to.z) * f - BodyM, .3f, ShortM));
    int void_ = 0; for (float m = .5f; m < want; m += .5f) { float y{}; if (Under(ray, {feet.x + to.x * m, feet.y, feet.z + to.z * m}, RiseM, DropM + DropPer * m, y)) void_ = 0; else if (++void_ == 2) { short_ = std::max(0.f, m - 1); break; } }   // not across a chasm either: the thrower could not follow
    for (float m = std::min(want, short_); m >= ShortM; m -= .5f) {
        float y{}; if (!floor_(m, y)) continue;
        const Flight w = Throw(from, {feet.x + to.x * m, y + LieM, feet.z + to.z * m}, FlyS(m)); constexpr int parts = 12; V was = from; bool blocked = false;
        for (int i = 1; i <= parts && !blocked; ++i) {
            const V next = At(w, w.s * float(i) / parts);
            for (int k = 0; k < n; ++k) {
                const carry::Body& b = foes[k]; const float r = b.r + BodyM, x = next.x - b.at.x, z = next.z - b.at.z; if (x * x + z * z >= r * r || next.y < b.at.y - .3f || next.y > b.at.y + b.h + .3f) continue;
                const float there = std::max(ShortM, (was.x - feet.x) * to.x + (was.z - feet.z) * to.z); float g{}; if (!floor_(there, g)) { blocked = true; break; }   // it stands over nothing
                return {{feet.x + to.x * there, g, feet.z + to.z * there}, FlyS(there), there, U8(Foe)};
            }
            if (blocked) break; if (ray(was, next, f, up) > 0 && !(i == parts && up.y >= .5f)) blocked = true;
            was = next;
        }
        if (!blocked) return {{feet.x + to.x * m, y, feet.z + to.z * m}, FlyS(m), m, U8(m < want ? Wall : Ground)};
    }
    return close(ShortM);
}
// Preserve the old range, timing and enemy hit test. Only shorten a blocked throw.
template <class R> inline Blow Aim(const V& feet, float yaw, float want, float size, const carry::Body* foes, int n, R&& ray, float allySize = 0) noexcept {
    Blow b = Trajectory(feet, yaw, want, size, foes, n, ray);
    const float scale = allySize > 0 ? allySize : size;
    const V off = Stand(ChestDown, scale, yaw + LayEnd);
    const auto r = ground::Find(ray, feet, Add(b.at, off), scale, off);
    if (r.ok && r.changed) {
        b.at = Sub(r.p, off);
        b.metres = (b.at.x - feet.x) * std::sin(yaw) + (b.at.z - feet.z) * std::cos(yaw);
        b.s = FlyS(b.metres);
        if (b.kind != Foe) b.kind = Wall;
    }
    return b;
}
inline float WalkAt(float sec) noexcept { const float x = std::clamp(sec * WalkHz, 0.f, float(WalkN - 1) - .001f); const int i = int(x); return Walk[i] + (Walk[i + 1] - Walk[i]) * (x - float(i)); }

// ---- flung back: over in one turn, down again, and it slides out in front of the Tracker
inline float SkidOf(float way) noexcept { return SkidM * std::min(1.f, way / 2); }
struct Over_ { V from{}, fall{}, rest{}; float s{}, floor{}, size{1}; };                                // from: the chest as it leaves; fall, rest: the ground under the chest where it is down again and where it lies; floor: the ground it leaves
inline Over_ Fling(const V& chest, float floor, const V& rest, float size) noexcept {
    const float x = rest.x - chest.x, z = rest.z - chest.z, m = std::sqrt(x * x + z * z), k = m > .01f ? SkidOf(m) / m : 0; return {chest, {rest.x - x * k, rest.y, rest.z - z * k}, rest, std::clamp(.40f + .045f * m, .45f, .95f), floor, size};
}
inline float RowAt(const Over_& h, float t) noexcept { return t < 0 ? 0 : t < h.s ? t / h.s * BackAir : BackAir + (t - h.s) * PoseHz; }   // of the table Back
inline float Tab(const float* v, int n, float x) noexcept { x = x < 0 ? 0 : x > float(n - 1) ? float(n - 1) : x; int i = int(x); if (i > n - 2) i = n - 2; return v[i] + (v[i + 1] - v[i]) * (x - float(i)); }
inline V BackAt(const Over_& h, float t) noexcept {                                                  // the chest, t seconds after it has left
    if (t <= 0) return h.from; if (t >= h.s) { const float r = std::min(1.f, (t - h.s) / SkidS), k = 1 - std::pow(1 - r, 2.4f); return {h.fall.x + (h.rest.x - h.fall.x) * k, h.rest.y + Tab(Rise, BackN - BackAir, (t - h.s) * PoseHz) * h.size, h.fall.z + (h.rest.z - h.fall.z) * k}; }
    const float u = t / h.s, end = h.rest.y + Rise[0] * h.size, y = h.from.y + (end - h.from.y) * u + Pull / 2 * t * (h.s - t), low = h.floor + (h.rest.y - h.floor) * u + Tab(Low, BackAir + 1, u * BackAir) * h.size; return {h.from.x + (h.fall.x - h.from.x) * u, std::max(y, low), h.from.z + (h.fall.z - h.from.z) * u};
}
inline float BackTurn(const Over_& h, float t) noexcept { return LayEnd + std::remainder(LayBack - LayEnd, 6.2831853f) * Ramp(t, .2f * h.s, .9f * h.s); }   // the ally's heading against the thrower's; the pose turns the other way
inline float BackFades(float down, bool risen) noexcept { return 1 - (risen ? Ramp(down, .08f, .35f) : Ramp(down, .36f, .5f)); }   // down: since it is down again
struct Spot { bool any{}; V at{}; };
// Where one that is flung back is to lie: in front of the Tracker as it will stand after its last step, to the right, else to the left, else nearer. from: the ground it comes from. Nowhere firm, or hardly any way to go: it stays where it is.
template <class R> inline Spot Rest(const V& feet, float yaw, float walk, const V& from, float size, const carry::Body* foes, int n, R&& ray) noexcept {
    const V to{std::sin(yaw), 0, std::cos(yaw)}; float y{}; for (; walk > 0; walk -= .2f) if (Under(ray, Add(feet, Mul(to, walk + AheadM)), 1, StepM, y)) break;
    const V me = Add(feet, Mul(to, std::max(0.f, walk))), own = Stand(LoopDown, size, yaw + LayBack); Spot second{};
    constexpr float places[][2] = {{1.05f, 2.f}, {-1.05f, 2.f}, {1.05f, 1.4f}, {-1.05f, 1.4f}, {0, 2.f}};
    for (const auto& c : places) {
        V p = Add(me, Out({c[0], 0, -c[1]}, yaw)); const V way{p.x - from.x, 0, p.z - from.z}; const float m = Len(way); if (m < NearestM) continue;
        if (!Under(ray, p, StepM, StepM, p.y)) continue; const V at{p.x + own.x, p.y, p.z + own.z}; float on{}, g{}; if (!Under(ray, at, StepM, StepM, on) || std::fabs(on - p.y) > .7f || !Firm(ray, {at.x, on, at.z})) continue;
        const V fall = Sub(p, Mul(way, SkidOf(m) / m)); if (!Under(ray, fall, .7f, .7f, g)) continue; float f = 1; V up{};
        if (const V a{me.x, me.y + 1, me.z}; ray(a, {p.x, p.y + 1, p.z}, f, up) > 0) continue;       // a wall between the two
        const Over_ h = Fling({from.x, from.y + LieM, from.z}, from.y, p, size); constexpr int parts = 10; V was = h.from; bool blocked = false; for (int i = 1; i <= parts && !blocked; ++i) { const V next = BackAt(h, h.s * float(i) / parts); blocked = ray(was, next, f, up) > 0 && up.y < .5f; was = next; } if (blocked) continue;
        if (!ground::Test(ray, feet, at, size).ok || !ground::Test(ray, feet, Add(fall, own), size).ok) continue;
        bool taken = false; for (int k = 0; k < n; ++k) { const carry::Body& b = foes[k]; const float r = b.r + BodyM, x = p.x - b.at.x, z = p.z - b.at.z; taken |= x * x + z * z < r * r && p.y + 1 > b.at.y && p.y < b.at.y + b.h; }
        if (!taken) return {true, p}; if (!second.any) second = {true, p};
    }
    return second;
}

// ---- the cameras. The ally's own stands on a point that goes after it evenly instead of on its body, which is swung about; w: how much of that shows
struct Damped {                                                                                    // a spring without any swing, exact for any step
    V at{}, v{};
    void Step(const V& to, float k, float dt) noexcept { const float e = std::exp(-k * dt); const V d = Sub(at, to), j = Add(v, Mul(d, k)); at = Add(to, Mul(Add(d, Mul(j, dt)), e)); v = Mul(Sub(v, Mul(j, k * dt)), e); }
};
inline constexpr float HeldK = 7, FlungK = 5.2f, BackK = 4.6f, BackBlendS = .3f;                    // how fast it goes after the thrower, after the ally in the air, and to where the ally will lie
struct Eye { std::atomic<float> w{}, x{}, y{}, z{}; };
inline Eye eye{};
template <class P> inline void See(P* out) noexcept {                                              // in the follow camera's update, for this player's own point
    const float w = eye.w.load(std::memory_order_relaxed); if (!(w > 0)) return; const float x = eye.x.load(std::memory_order_relaxed) - out->x, y = eye.y.load(std::memory_order_relaxed) - out->y, z = eye.z.load(std::memory_order_relaxed) - out->z;
    if (!(x * x + y * y + z * z < 40 * 40)) return; out->x += x * w; out->y += y * w; out->z += z * w;
}

// ---- the keys of an ally on the sword
struct Mash {
    bool any{}, was[4]{}; int n{};
    int Press(const bool (&down)[4]) noexcept { int more = 0; for (int k = 0; k < 4; ++k) { if (any && down[k] && !was[k] && n < MashMost) { ++n; ++more; } was[k] = down[k]; } any = true; return more; }   // what was down before does not count
};

inline constexpr V Middle(const V& a, const V& b) noexcept { return {(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2}; }
inline bool Caught(const V& spot, const V& root, const V& chest) noexcept { for (const V& p : {root, chest, Middle(root, chest)}) if (Len(Sub(p, spot)) <= BlastM + BodyM) return true; return false; }   // one that lies there, by the blast
inline int Unpaid(U8 stabs) noexcept { int n = 0; for (int i = 0; i < Stabs; ++i) n += !(stabs >> i & 1); return n; }

// ---- the ally on the sword
inline float Look(const float* v, int n, float x) noexcept { x = x < 0 ? 0 : x > float(n - 1) ? float(n - 1) : x; int i = int(x); if (i > n - 2) i = n - 2; const float u = x - float(i); return v[i] + (v[i + 1] - v[i]) * u; }
inline float AlongAt(float sec) noexcept { return Look(Along, AlongN, sec * ClipHz); }              // metres down the blade from the grip
inline float Grip(float sec) noexcept { return Ramp(sec, .048f, PinS); }                            // 0 as it lies .. 1 on the sword
inline float LayAt(float sec) noexcept { return LayStart + std::remainder(LayEnd - LayStart, 6.2831853f) * Ramp(sec, TellS, 2.24f); }   // the ally's heading against the thrower's; nothing of it shows, the pose turns the other way
inline float SpinAt(float sec) noexcept { return 1 - Ramp(sec, .24f, .8f); }                        // it is pinned down whichever way it lies, and turns about the blade on the way up
inline V SlideAt(float u) noexcept { const float x = u * PoseHz; V v{}; float* const o[3] = {&v.x, &v.y, &v.z}; int i = int(x < 0 ? 0 : x); if (i > SlideN - 2) i = SlideN - 2; const float k = std::clamp(x - float(i), 0.f, 1.f); for (int a = 0; a < 3; ++a) *o[a] = Slide[i][a] + (Slide[i + 1][a] - Slide[i][a]) * k; return v; }
inline float Fades(float u, bool risen) noexcept { return 1 - (risen ? Ramp(u, .08f, .35f) : Ramp(u, RiseS, OverS)); }   // how much of the table shows after the fall; risen: somebody got it up on the way, so it stands up at once
inline V Down(const float (&v)[3], float size) noexcept { return {v[0] * size, v[1] * size, v[2] * size}; }

struct Local_ { V t[pose::FirstExtra]; Q r[pose::FirstExtra]; };
inline void Table(float sec, Local_& o) noexcept {
    float x = PoseFrame(sec); x = x < 0 ? 0 : x > float(PoseN - 1) ? float(PoseN - 1) : x; int i = int(x); if (i > PoseN - 2) i = PoseN - 2; const float u = x - float(i);
    for (int k = 0; k < pose::FirstExtra; ++k) { const float* p = carry::Limp + k * 7; o.t[k] = {p[0], p[1], p[2]}; o.r[k] = {Still[k][0], Still[k][1], Still[k][2], Still[k][3]}; }
    const auto q = [&](int f, int k) { const std::int16_t* p = Pose[f] + k * 4; return pose::Unit({float(p[0]), float(p[1]), float(p[2]), float(p[3])}); };
    for (int k = 0; k < Turns; ++k) o.r[Turning[k]] = pose::Mix(q(i, k), q(i + 1, k), u);
    for (int k = 0; k < Slides; ++k) { const std::int16_t *a = Place[i] + k * 3, *b = Place[i + 1] + k * 3; o.t[Sliding[k]] = {(float(a[0]) + float(b[0] - a[0]) * u) * 1e-4f, (float(a[1]) + float(b[1] - a[1]) * u) * 1e-4f, (float(a[2]) + float(b[2] - a[2]) * u) * 1e-4f}; }
    o.t[0] = {};
}
inline void BackTable(float x, float mix, Local_& o) noexcept {                                    // mix: how much of it over what is there
    x = x < 0 ? 0 : x > float(BackN - 1) ? float(BackN - 1) : x; int i = int(x); if (i > BackN - 2) i = BackN - 2; const float u = x - float(i);
    const auto q = [&](int f, int k) { const std::int16_t* p = Back[f] + k * 4; return pose::Unit({float(p[0]), float(p[1]), float(p[2]), float(p[3])}); };
    for (int k = 0; k < Turns; ++k) { Q& r = o.r[Turning[k]]; const Q to = pose::Mix(q(i, k), q(i + 1, k), u); r = mix >= 1 ? to : pose::Mix(r, to, mix); }
    for (int k = 0; k < Slides; ++k) { const std::int16_t *a = BackPlace[i] + k * 3, *b = BackPlace[i + 1] + k * 3; V& t = o.t[Sliding[k]]; const V to{(float(a[0]) + float(b[0] - a[0]) * u) * 1e-4f, (float(a[1]) + float(b[1] - a[1]) * u) * 1e-4f, (float(a[2]) + float(b[2] - a[2]) * u) * 1e-4f}; t = Add(t, Mul(Sub(to, t), mix)); }
}
inline constexpr int kWeapon = 119;
static_assert(pose::Parent[pose::Spine2] == pose::Spine1 && pose::Parent[kWeapon] >= 0);
struct Joint { V t{}; Q r{0, 0, 0, 1}; };
template <class T, class R> inline Joint Follow(int bone, T&& t, R&& r) noexcept {                // where a bone is in the character's own space
    int way[24]{}, n = 0; for (int k = bone; k >= 0 && n < 24; k = pose::Parent[k]) way[n++] = k; Joint j;
    while (n) { const int k = way[--n]; j.t = Add(j.t, pose::Turn(j.r, t(k))); j.r = pose::Mul(j.r, r(k)); } j.r = pose::Unit(j.r); return j;
}
inline Joint BoneAt(const Bone* p, int bone) noexcept { return Follow(bone, [p](int k) { return V{p[k].t[0], p[k].t[1], p[k].t[2]}; }, [p](int k) { return pose::Rot(p[k]); }); }
inline V ChestAt(const Bone* p) noexcept { return Add(Mul(BoneAt(p, pose::Spine1).t, .67f), Mul(BoneAt(p, pose::Spine2).t, .33f)); }
inline V BladeAt(const Bone* p, float along) noexcept { const Joint j = BoneAt(p, kWeapon); return Add(j.t, pose::Turn(j.r, {0, along, 0})); }
struct Want { float sec{}, w{}, turn{}; V chest{}; float back{}, mix{}; };                                              // turn: the whole body about Y; chest: where it is to be, in the ally's own space
inline void Compose(const Bone* in, const Want& w, Bone* out) noexcept {
    Local_ l; Table(w.sec, l); if (w.mix > 0) BackTable(w.back, w.mix, l); l.r[0] = pose::Mul(pose::AboutY(w.turn), l.r[0]);
    const auto at = [&](int bone) { return Follow(bone, [&](int k) { return l.t[k]; }, [&](int k) { return l.r[k]; }).t; };
    l.t[0] = Sub(w.chest, Add(Mul(at(pose::Spine1), .67f), Mul(at(pose::Spine2), .33f)));
    for (int i = 0; i < pose::Bones; ++i) {
        out[i] = in[i]; if (i >= pose::FirstExtra) continue; pose::SetRot(out[i], w.w >= 1 ? pose::Unit(l.r[i]) : pose::Mix(pose::Rot(in[i]), l.r[i], w.w));
        const float to[3] = {l.t[i].x, l.t[i].y, l.t[i].z}; for (int k = 0; k < 3; ++k) out[i].t[k] += (to[k] - in[i].t[k]) * w.w;
    }
}
}   // namespace beast_ride::toss
