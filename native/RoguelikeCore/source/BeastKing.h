#pragma once
// Allies on the beast's back press their ultimate and become its extra heads. The beast's owner says who is a head and in which phase; every ally says
// where its own head looks and what it does. Their light attack is a sweep with their own weapon in the jaws, much enlarged and only there while it swings
//  , their heavy attack spits a ball of fire, their guard breathes it  ; the beast itself keeps its own combo  , and its middle head only breathes fire along with both others. Every machine poses its own copy of the beast from that, and each player's hits are its own.
// Pose space: forward -Z, the beast's left +X (the preview showed it mirrored). A turn about +Y goes to the beast's right, as a heading in the game.
#include "BeastRide.h"
#include "BeastRideSit.h"
#include "BeastCarry.h"
#include "BeastKingPose.generated.h"
#include "BeastKingSteel.generated.h"
namespace beast_ride::king {
using pose::Q; using pose::V; using pose::Bone; using carry::Add; using carry::Sub; using carry::Mul; using carry::Dot; using carry::Cross; using carry::Len; using carry::Norm;
inline constexpr float D2R = .017453293f;
enum Head : int { Left = 0, Right = 1, Middle = 2, Heads = 3 };   // the first ally is the left head, the second the right one
inline constexpr float K[Heads] = {-1, 1, 0};                      // which way a head stands out: + = the beast's right (-X)
enum class Phase : U8 { None, Grow, Reign, Over };
enum Mode : U8 { Idle = 0, Bite = 1, Fire = 2, Slash = 3, Spit = 4 };   // Bite: only for a weapon that no jaw can hold
// ---- numbers
inline constexpr Ms GrowMs = 1500, OverMs = 450, WishMs = 1500, IdleMs = 3000; inline constexpr float MoreS = 15.f;
inline constexpr float BiteS = .9f, SnapS = .34f, FireIn = .35f, FireOut = .35f, TickS = .4f, FireCd = 5.f; inline constexpr int Ticks = 5;
inline constexpr float SlashS = .95f, StrikeS = .36f, AgainS = 1.6f;   // a sweep, the moment it strikes; the next one within AgainS comes back from the other side
inline constexpr float SpitS = .95f, SpatS = .34f;                   // a ball of fire, the moment it leaves the mouth
inline constexpr float FireS = FireIn + TickS * Ticks, FireAll = FireS + FireOut;
inline constexpr float BodySize = 1.3f, SideSize = .88f, OutM = .40f, UpM = -.10f, BackM = .10f, Splay = 33 * D2R;
inline constexpr float TurnLo[Heads] = {-115 * D2R, -22 * D2R, -75 * D2R}, TurnHi[Heads] = {22 * D2R, 115 * D2R, 75 * D2R}, PitchLo = -42 * D2R, PitchHi = 48 * D2R;
inline constexpr Ms FollowMs[2] = {120, 0};                          // the left head a moment after the right one

#pragma pack(push, 1)
// A head's player -> everyone. face: heading in the world and pitch, as BeastRide's Wire keeps them; dist: cm to what it looks at. count grows with every bite and every
// breath, ms: into it. want: this ally is a head or asks to be one. follow: 1 it went along with the beast, 2 a sweep from the inside out
struct Look { Id beast; U32 serial; U8 want, mode, count, follow; std::int16_t face, pitch; std::uint16_t dist, ms; };
// The beast's owner -> everyone.
struct Crown { U32 serial; U8 phase, used, pad[2]; std::uint16_t ms, zero; Id head[2]; };   // used: it has been merged in this change
#pragma pack(pop)
static_assert(sizeof(Look) == 24 && sizeof(Crown) == 28);
inline bool Valid(const Look& l) noexcept { return l.beast && l.want < 2 && l.mode <= Spit && l.follow < 4; }
inline bool Valid(const Crown& c) noexcept { return c.phase <= U8(Phase::Over) && c.used < 2 && (c.phase == U8(Phase::None) || c.serial) && !(c.head[0] && c.head[0] == c.head[1]); }
inline bool Merged(Phase p) noexcept { return p == Phase::Grow || p == Phase::Reign; }

// ---- the owner's side: who is a head, and when it begins and ends
struct Throne {
    Phase phase{}; U32 serial{}; Id head[2]{}; Ms at{}; bool used{}, dirty{};
    int Of(Id who) const noexcept { return who && head[0] == who ? 0 : who && head[1] == who ? 1 : -1; }
    int Count() const noexcept { return (head[0] != 0) + (head[1] != 0); }
    void Go(Phase p, Ms now) noexcept { phase = p; at = now; dirty = true; if (p == Phase::Over || p == Phase::None) {} if (p == Phase::None) head[0] = head[1] = 0; }
    void Rise() noexcept { used = false; dirty = true; if (phase != Phase::None) { phase = Phase::None; head[0] = head[1] = 0; } }   // a new change into the beast
    bool Ask(Id who, Ms now) noexcept {
        if (!who || Of(who) >= 0) return false;
        if (phase == Phase::None) { used = true; if (!++serial) ++serial; head[0] = who; head[1] = 0; Go(Phase::Grow, now); return true; }
        if (!Merged(phase)) return false;
        const int free = !head[0] ? 0 : !head[1] ? 1 : -1; if (free < 0) return false; head[free] = who; dirty = true; return true;
    }
    void Leave(Id who) noexcept { const int i = Of(who); if (i >= 0 && Merged(phase)) { head[i] = 0; dirty = true; } }
    void Tick(bool beastUp, Ms now) noexcept {
        if (phase == Phase::None) return;
        if (!beastUp) { Go(Phase::None, now); return; }
        if (Merged(phase) && !Count()) { Go(Phase::Over, now); return; }
        if (phase == Phase::Grow && now - at >= GrowMs) Go(Phase::Reign, now);
        else if (phase == Phase::Over && now - at >= OverMs) Go(Phase::None, now);
    }
    // The change into the beast does not run out meanwhile.
    bool Holds() const noexcept { return Merged(phase); }
    Crown Word(Ms now) const noexcept { const Ms t = now - at; return {serial, U8(phase), U8(used), {}, std::uint16_t(t < 65535 ? t : 65535), 0, {head[0], head[1]}}; }
};
// The same as another machine hears it.
struct Heard {
    Crown c{}; Ms at{}, heard{}; bool any{};
    void Take(const Crown& m, Ms now) noexcept {
        if (!Valid(m)) return; if (any && now - heard > SilentMs) any = false;
        if (any && (Newer(c.serial, m.serial) || (m.serial == c.serial && m.phase < c.phase && m.phase != U8(Phase::None)))) return;
        if (any && m.serial == c.serial && c.phase == U8(Phase::None) && m.phase != U8(Phase::None)) return;            // that one is over
        if (!any || m.phase != c.phase || m.serial != c.serial) at = now > m.ms ? now - m.ms : 0;
        c = m; heard = now; any = true;
    }
    bool Fresh(Ms now) const noexcept { return any && now - heard <= SilentMs; }
    Phase At(Ms now) const noexcept { return Fresh(now) ? Phase(c.phase) : Phase::None; }
    int Of(Id who) const noexcept { return who && c.head[0] == who ? 0 : who && c.head[1] == who ? 1 : -1; }
};
// An ally's side: its own wish, answered by the owner's word.
struct Wish {
    bool want{}, in{}; Ms at{};
    bool Ask(Ms now) noexcept { if (want) return false; want = true; in = false; at = now; return true; }
    void Drop() noexcept { want = in = false; }
    void Tick(bool seated, bool crowned, bool merged, Ms now) noexcept {
        if (!want) return; if (!seated) { Drop(); return; }
        if (crowned && merged) in = true; else if (in || now - at > WishMs) Drop();
    }
};

// ---- what a head does. The player's own machine runs it; the others follow by the count.
constexpr float LastsOf(U8 mode) noexcept { return mode == Bite ? BiteS : mode == Slash ? SlashS : mode == Spit ? SpitS : mode == Fire ? FireAll : 0; }
struct Act {
    U8 mode{}, count{}, hand{}, queued{}; bool follow{}; float t{}, cd{}, since{9}; int ticks{};   // hand: 0 the sweep from the outside in, 1 back out; since: when the last sweep ended
    enum : int { Snap = 1, Burn = 2, Began = 4 };                      // Snap: teeth or weapon strike now, or the ball leaves
    int Begin(U8 what, bool follows) noexcept {
        if (what == Slash) hand = since < AgainS ? hand ^ 1 : 0; if (what == Fire) cd = FireCd;
        mode = what; t = 0; ticks = 0; follow = follows; queued = 0; ++count; return Began;
    }
    bool May(U8 what) const noexcept { return mode == Idle && (what != Fire || cd <= 0); }
    int Press(U8 what, bool follows = false) noexcept {
        if (May(what)) return Begin(what, follows);
        if (what != Fire && mode != Idle && !follows && t > LastsOf(mode) - .4f) queued = what;   // pressed a little early
        return 0;
    }
    int Tick(float dt) noexcept {   // what happened in it
        cd = cd > dt ? cd - dt : 0; since += dt; if (mode == Idle) return 0; t += dt; int e = 0;
        if (mode == Fire) { if (ticks < Ticks && t >= FireIn + TickS * float(ticks)) { ++ticks; e |= Burn; } }
        else if (!ticks && t >= (mode == Slash ? StrikeS : mode == Spit ? SpatS : SnapS)) { ticks = 1; e |= Snap; }
        if (t >= LastsOf(mode)) { const U8 q = queued; if (mode == Slash) since = 0; mode = Idle; t = 0; if (q) e |= Begin(q, false); }
        return e;
    }
    void Stop() noexcept { mode = Idle; t = 0; queued = 0; since = 9; }
    bool Burning() const noexcept { return mode == Fire && t >= FireIn && t < FireS; }
    // As told by another machine: a new count starts it over at the time that was sent.
    void Told(U8 mode_, U8 count_, U8 how, float into) noexcept { if (count_ == count) return; count = count_; mode = mode_; follow = how & 1; hand = how >> 1 & 1; t = into; ticks = 99; if (t >= LastsOf(mode)) mode = Idle; }
};
// The beast's own blows that a head goes along with: when the first of them lands. Three sets of clips (plain, with a relic or a node: +100000, +200000), five with the sword in its mouth.
struct Blow_ { std::uint16_t clip; float bare, blade; };
inline constexpr Blow_ Claws[] = {{3000, .767f, .70f}, {3001, .733f, .50f}, {3002, .467f, .835f}, {3003, .90f, .68f}, {3005, 1.f, 1.22f}, {3007, .90f, .80f}, {3010, .867f, .36f}, {3015, .333f, -1}, {3030, .567f, -1}, {3035, 2.767f, -1}};
constexpr bool Clawing(int clip) noexcept { return clip > 0 && clip < 900000 && clip % 100000 >= 3000 && clip % 100000 < 3040; }
constexpr float LandsAt(int clip) noexcept { if (Clawing(clip)) for (const auto& b : Claws) if (b.clip == clip % 100000) return clip / 100000 >= 3 ? b.blade : b.bare; return -1; }

// ---- where a head looks: turn (+ right of the beast) and pitch, dist in metres of the beast's own size
struct Aim { float turn{}, pitch{-.1f}, dist{6}; };
inline float Clamp(float v, float a, float b) noexcept { return v < a ? a : v > b ? b : v; }
// to: from the neck's foot to the target, pose space. in: the target lies inside what this head can reach.
inline Aim Toward(int head, V to, bool* in = nullptr) noexcept {
    const float k = K[head]; if (k != 0) { const V s = Norm({-to.z, 0, to.x}, {1, 0, 0}); to = Add(to, Mul(s, -k * .28f)); }
    const float a = std::atan2(-to.x, -to.z), e = std::atan2(to.y, std::sqrt(to.x * to.x + to.z * to.z)); Aim r{Clamp(a, TurnLo[head], TurnHi[head]), Clamp(e, PitchLo, PitchHi), Len(to)};
    if (in) *in = std::fabs(r.turn - a) < 4 * D2R; return r;
}
inline void Ease(Aim& now, const Aim& to, bool slow, float dt) noexcept {   // the neck turns at a limited pace, slower while it breathes fire
    const float m = (slow ? 120 : 420) * D2R * dt, s = 1 - std::exp(-14 * dt); now.turn += Clamp((to.turn - now.turn) * s, -m, m); now.pitch += Clamp((to.pitch - now.pitch) * s, -m, m); now.dist = to.dist;
}

// ---- the sweep: one pair of them for every weapon. Degrees. swing: how far the head is turned out (+) or in (-); hold: the blade against the snout, 0 straight ahead,
// 90 square to the outside; up: its rise; flip: which edge leads; go: the neck thrown forward (+) or drawn back; dip and roll of the head
struct Swing { float swing{}, hold{80}, up{14}, flip{}, go{}, dip{}, roll{}; };
struct At { float t, v; bool fast{}; };
template <int N> inline float Along(const At (&k)[N], float u) noexcept {
    if (u <= k[0].t) return k[0].v;
    for (int i = 1; i < N; ++i) if (u < k[i].t) { const float x = (u - k[i - 1].t) / (k[i].t - k[i - 1].t); return k[i - 1].v + (k[i].v - k[i - 1].v) * (k[i].fast ? 1 - std::pow(1 - x, 1.7f) : Smooth(x)); }
    return k[N - 1].v;
}
inline Swing SwingOf(U8 mode, float u, U8 hand) noexcept {
    if (mode != Slash) return {}; Swing s;
    if (!hand) {
        static constexpr At swing[] = {{0, 0}, {.22f, 54}, {.45f, -12, true}, {.6f, -15}, {.95f, 0}}, hold[] = {{0, 80}, {.24f, 112}, {.47f, -16, true}, {.6f, -24}, {.95f, 80}}, up[] = {{0, 14}, {.22f, 24}, {.38f, -2}, {.6f, -4}, {.95f, 14}},
            go[] = {{0, 0}, {.2f, -.25f}, {.4f, .75f}, {.58f, .6f}, {.95f, 0}}, dip[] = {{0, 0}, {.22f, 5}, {.38f, -9}, {.6f, -6}, {.95f, 0}}, roll[] = {{0, 0}, {.22f, 16}, {.45f, -14}, {.95f, 0}};
        s = {Along(swing, u), Along(hold, u), Along(up, u), 0, Along(go, u), Along(dip, u), Along(roll, u)};
    } else {
        static constexpr At swing[] = {{0, 0}, {.22f, -14}, {.45f, 52, true}, {.6f, 56}, {.95f, 0}}, hold[] = {{0, 80}, {.22f, -26}, {.47f, 96, true}, {.6f, 104}, {.95f, 80}}, up[] = {{0, 14}, {.22f, 8}, {.36f, -3}, {.6f, 16}, {.95f, 14}},
            flip[] = {{0, 0}, {.06f, 0}, {.22f, 180}, {.62f, 180}, {.9f, 0}}, go[] = {{0, 0}, {.2f, -.1f}, {.38f, .75f}, {.58f, .5f}, {.95f, 0}}, dip[] = {{0, 0}, {.22f, -3}, {.36f, -9}, {.6f, 2}, {.95f, 0}}, roll[] = {{0, 0}, {.22f, -14}, {.45f, 16}, {.95f, 0}};
        s = {Along(swing, u), Along(hold, u), Along(up, u), Along(flip, u), Along(go, u), Along(dip, u), Along(roll, u)};
    }
    return s;
}
// The weapon grows out of nothing as the sweep begins and is gone a moment after the last one.
inline float Drawn(float now, bool swings, float dt) noexcept { return swings ? std::min(1.f, now + dt / .1f) : std::max(0.f, now - dt / .2f); }

// ---- the pose
struct Curve { float pull, go, jaw, shake; };   // pull: the neck drawn back; go: thrown forward; jaw: 0..1; shake: radians
inline float Rise(float t, float from, float over) noexcept { return Smooth((t - from) / over); }
inline Curve Shape(U8 mode, float u, float time, float k, float go = 0, float drawn = 0) noexcept {   // go: of the sweep; drawn: how much of the weapon is there
    Curve c{}; if (k != 0 && mode != Fire) c.jaw = .1f * Smooth(drawn);
    if (mode == Slash) { c.go = std::max(0.f, go); c.pull = std::max(0.f, -go); }
    if (mode == Bite) { const float s = SnapS; c.pull = Rise(u, 0, .2f) * (1 - Rise(u, .21f, .1f)); c.go = Rise(u, .21f, s - .21f) * (1 - Rise(u, s + .1f, .4f)); c.jaw = Rise(u, 0, .2f) * .85f * (1 - Rise(u, s - .03f, .05f)); c.shake = u > s ? std::sin((u - s) * 42) * .16f * std::exp(-(u - s) * 9) : 0; }
    if (mode == Fire) { c.pull = .8f * Rise(u, 0, .28f) * (1 - Rise(u, .3f, .12f)); c.go = .42f * Rise(u, .3f, .12f) * (1 - Rise(u, FireS, .3f)); c.jaw = (.18f * Rise(u, 0, .28f) + .52f * Rise(u, .28f, .09f)) * (1 - Rise(u, FireS, .2f)); c.shake = u > FireIn && u < FireS ? std::sin(time * 61 + k) * .012f : 0; }
    if (mode == Spit) { c.pull = .9f * Rise(u, 0, .22f) * (1 - Rise(u, .25f, .09f)); c.go = .85f * Rise(u, .25f, .09f) * (1 - Rise(u, .46f, .42f)); c.jaw = (.3f * Rise(u, 0, .2f) + .55f * Rise(u, .24f, .08f)) * (1 - Rise(u, .48f, .24f)); c.shake = u > SpatS ? std::sin((u - SpatS) * 42) * .06f * std::exp(-(u - SpatS) * 9) : 0; }
    return c;
}
struct Part { Aim aim{}; U8 mode{}; float t{}, grown{1}; U8 hand{}; float drawn{}; };   // grown: 0 no head .. 1 its full size (a little past it while it pops out)
struct View { float size{1}, lead{1}, run{}, time{}; Part part[Heads]{}; float claw{}; };   // lead: how much of the necks follows the aim instead of the clip that plays; claw: how much of the middle one is back in the clip, for a blow of the beast itself; run: 0 standing .. 1 sprinting
struct Chain { V t[Links]; Q r[Links]; float s{1}; };               // one neck and head, in the beast's own size
struct Frame { V t[Bones]; Q r[Bones]; };                           // model space of the bones in Need
inline Q AboutZ(float a) noexcept { return carry::AboutZ(a); }
inline Q FromAxes(const V& x, const V& y, const V& z) noexcept {     // columns
    const float m00 = x.x, m10 = x.y, m20 = x.z, m01 = y.x, m11 = y.y, m21 = y.z, m02 = z.x, m12 = z.y, m22 = z.z, tr = m00 + m11 + m22; Q q;
    if (tr > 0) { const float s = std::sqrt(tr + 1) * 2; q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, s / 4}; }
    else if (m00 > m11 && m00 > m22) { const float s = std::sqrt(1 + m00 - m11 - m22) * 2; q = {s / 4, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s}; }
    else if (m11 > m22) { const float s = std::sqrt(1 + m11 - m00 - m22) * 2; q = {(m01 + m10) / s, s / 4, (m12 + m21) / s, (m02 - m20) / s}; }
    else { const float s = std::sqrt(1 + m22 - m00 - m11) * 2; q = {(m02 + m20) / s, (m12 + m21) / s, s / 4, (m10 - m01) / s}; }
    return pose::Unit(q);
}
inline Q Around(const V& axis, float a) noexcept { const float s = std::sin(a / 2); return {axis.x * s, axis.y * s, axis.z * s, std::cos(a / 2)}; }
inline bool Whole(const Bone* in) noexcept {                         // this skeleton, and a pose that can be read
    if (!carry::Dog(in)) return false;
    for (const int i : Need) { const Q q = pose::Rot(in[i]); const float n = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w; if (!(std::fabs(n - 1) < .02f) || !(std::fabs(in[i].t[0]) + std::fabs(in[i].t[1]) + std::fabs(in[i].t[2]) < 60)) return false; }
    return true;
}
inline void Stand(const Bone* in, Frame& f) noexcept {
    for (const int i : Need) { const V l{in[i].t[0], in[i].t[1], in[i].t[2]}; const Q q = pose::Unit(pose::Rot(in[i])); const int p = Parent[i]; f.r[i] = p < 0 ? q : pose::Unit(pose::Mul(f.r[p], q)); f.t[i] = p < 0 ? l : Add(f.t[p], pose::Turn(f.r[p], l)); }
}
inline V Foot(const Frame& f, int head) noexcept { const V p = f.t[Neck[0]]; const float k = K[head]; return k != 0 ? Add(p, {-k * OutM, UpM, BackM}) : p; }   // where its neck begins
inline V Tip(const Chain& c, float along) noexcept { return Add(c.t[3], Mul(pose::Turn(c.r[3], {Snout[0], Snout[1], Snout[2]}), along * c.s)); }
inline V Way(const Chain& c) noexcept { return pose::Turn(c.r[3], {Snout[0], Snout[1], Snout[2]}); }
inline float Lowest(const Chain& c) noexcept {
    float y = 99; for (const auto& p : LowHead) y = std::min(y, c.t[3].y + c.s * pose::Turn(c.r[3], {p[0], p[1], p[2]}).y);
    for (const auto& p : LowJaw) y = std::min(y, c.t[4].y + c.s * pose::Turn(c.r[4], {p[0], p[1], p[2]}).y); return y;
}
inline V Step(const Bone* in, int link) noexcept { const float* t = in[Neck[link]].t; return {t[0], t[1], t[2]}; }
// The neck and the head after the aim. foot: where the neck begins, clip: the rotations that play now. Heights are above the beast's own point, so lift keeps every snout off the ground.
inline float Solve(const Bone* in, const Frame& f, int head, const Part& p, const View& v, Chain& c) noexcept {
    const float k = K[head]; const Swing w = SwingOf(k != 0 ? p.mode : U8(Idle), p.t, p.hand); const Curve u = Shape(p.mode, p.t, v.time, k, w.go, p.drawn); const bool calm = p.mode == Idle; const V foot = Foot(f, head); c.s = k != 0 ? SideSize : 1.f;
    const float turn = p.aim.turn + u.shake + (calm ? .05f * std::sin(1.3f * v.time + k * 2) : 0) + k * w.swing * D2R, pitch = p.aim.pitch + (calm ? .035f * std::sin(1.7f * v.time + k) : 0) + w.dip * D2R;
    const V far_ = Add(foot, Mul({-std::sin(turn) * std::cos(pitch), std::sin(pitch), -std::cos(turn) * std::cos(pitch)}, std::max(5.5f, p.aim.dist)));
    const Q base = f.r[Parent[Neck[0]]]; constexpr float share[3] = {.5f, .3f, .2f}; float lift = 0, st = 1;
    for (int n = 0; n < 6; ++n) {
        const float Y = k * Splay * (1 - .65f * u.go) + turn * .82f, P = pitch * (.45f + .45f * u.go) + lift + ((.66f - .34f * v.run) + .42f * u.pull) * (1 - u.go); st = 1 + .5f * u.go - .12f * u.pull; float cum = 0;
        for (int i = 0; i < Links; ++i) {
            const Q up = i ? c.r[i - 1] : base, l = pose::Unit(pose::Rot(in[Neck[i]]));
            c.t[i] = i ? Add(c.t[i - 1], pose::Turn(up, Mul(Step(in, i), (i < 4 ? st : 1.f) * c.s))) : foot;
            c.r[i] = pose::Mul(up, i == 4 ? pose::Mul(l, pose::AboutY(-u.jaw * JawMost)) : l);
            if (i < 3) { c.r[i] = pose::Mul(pose::Mul(pose::Mul(pose::AboutY(cum + Y * share[i]), pose::AboutX(P * share[i])), pose::AboutY(-cum)), c.r[i]); cum += Y * share[i]; }
            if (i == 3) {   // the face itself always points where its player looks
                V to = Norm(Sub(far_, c.t[3])); to.y += .22f * u.pull; to = Norm(to); const V x = Norm(Cross({0, 1, 0}, to), {1, 0, 0}), y = Cross(to, x), lx{Snout[0], Snout[1], Snout[2]}, ly{Skull[0], Skull[1], Skull[2]};
                c.r[3] = pose::Mul(FromAxes(to, y, Cross(to, y)), pose::Inv(FromAxes(lx, ly, Cross(lx, ly)))); if (w.roll != 0) c.r[3] = pose::Mul(Around(to, k * w.roll * D2R), c.r[3]);
            }
            c.r[i] = pose::Unit(c.r[i]);
        }
        const float low = Lowest(c); if (low > .08f) break; lift += .05f + .3f * (.08f - low);
    }
    return st;
}
// The neck as the clip has it; a side head is the same neck once more, turned outwards at the shoulders, and rolls a little.
inline constexpr float Aside[Links] = {.62f, .30f, .08f, -.42f, 0}, AsideYaw = 42 * D2R;
inline void Mirror(const Bone* in, const Frame& f, int head, float time, Chain& c) noexcept {
    const float k = K[head]; const Q spine = f.r[Spine2], e = pose::Mul(spine, pose::Inv({SpineRest[0], SpineRest[1], SpineRest[2], SpineRest[3]})), back = pose::Inv(e); c.s = k != 0 ? SideSize : 1.f;
    for (int i = 0; i < Links; ++i) {
        const Q up = i ? c.r[i - 1] : spine; c.r[i] = pose::Mul(up, pose::Unit(pose::Rot(in[Neck[i]]))); c.t[i] = i ? Add(c.t[i - 1], pose::Turn(up, Mul(Step(in, i), c.s))) : f.t[Neck[0]];
        if (k == 0) continue;
        if (!i) c.t[0] = Add(c.t[0], pose::Turn(e, {-k * OutM, UpM, BackM}));
        if (Aside[i] != 0) { Q q = pose::AboutY(k * AsideYaw * Aside[i] + .05f * std::sin(5 * time + 2 * k) * (i == 3)); if (!i) q = pose::Mul(q, AboutZ(-k * 10 * D2R)); c.r[i] = pose::Unit(pose::Mul(pose::Mul(pose::Mul(e, q), back), c.r[i])); }
    }
}
// Between the two: the turns are mixed and the neck is laid out again.
inline void Blend(const Bone* in, const Chain& clip, const Chain& own, float st, float lead, Chain& c) noexcept {
    c.s = own.s; const float s = 1 + (st - 1) * lead;
    for (int i = 0; i < Links; ++i) { c.r[i] = lead >= 1 ? own.r[i] : lead <= 0 ? clip.r[i] : pose::Mix(clip.r[i], own.r[i], lead); c.t[i] = i ? Add(c.t[i - 1], pose::Turn(c.r[i - 1], Mul(Step(in, i), (i < 4 ? s : 1.f) * c.s))) : Add(Mul(clip.t[0], 1 - lead), Mul(own.t[0], lead)); }
}
// The whole beast: larger, and with its necks laid out. The game adds a bone's own offset to its parent without the parent's size, and only the sizes themselves
// multiply down (0x17ea360), so the size goes to Master once and to every offset. Master stays where it is: the beast grows from its own point.
inline void Compose(const Bone* in, const View& v, Bone* out, Chain (&heads)[Heads]) noexcept {
    Frame f; Stand(in, f); memcpy(out, in, sizeof(Bone) * Bones);
    for (int h = 0; h < Heads; ++h) { Chain clip, own; Mirror(in, f, h, v.time, clip); const float st = Solve(in, f, h, v.part[h], v, own); Blend(in, clip, own, st, h == Middle ? v.lead * (1 - v.claw) : v.lead, heads[h]); heads[h].s = (h == Middle ? 1.f : SideSize * std::max(v.part[h].grown, .001f)); }
    const auto put = [&](int bone, const V& pt, const Q& pr, float ps, const V& t, const Q& r, float s) { const V l = pose::Turn(pose::Inv(pr), Sub(t, pt)); out[bone].t[0] = l.x; out[bone].t[1] = l.y; out[bone].t[2] = l.z; pose::SetRot(out[bone], pose::Unit(pose::Mul(pose::Inv(pr), r))); for (int k = 0; k < 3; ++k) out[bone].s[k] = s / ps; };
    { const Chain& c = heads[Middle]; for (int i = 0; i < Links; ++i) { const int p = i ? 0 : Parent[Neck[0]]; put(Neck[i], i ? c.t[i - 1] : f.t[p], i ? c.r[i - 1] : f.r[p], 1, c.t[i], c.r[i], 1); } }
    Frame now = f; float size[Bones]; for (const int i : Need) size[i] = 1;   // the right head hangs on a bone that the left one has moved (Saddle)
    for (int h = 0; h < 2; ++h) {
        const Chain& c = heads[h]; const float g = c.s / SideSize;
        for (int i = 0; i < Links; ++i) {   // a small head has a short neck
            const int b = Own[h][i], p = Parent[b]; const V t = Add(c.t[0], Mul(Sub(c.t[i], c.t[0]), g));
            put(b, now.t[p], now.r[p], size[p], t, c.r[i], c.s); now.t[b] = t; now.r[b] = c.r[i]; size[b] = c.s;
        }
        for (int i = 1; i < Links; ++i) heads[h].t[i] = Add(c.t[0], Mul(Sub(c.t[i], c.t[0]), g));
    }
    if (v.size != 1) for (int i = 0; i < Bones; ++i) { if (Parent[i] < 0) { for (int k = 0; k < 3; ++k) out[i].s[k] = in[i].s[k] * v.size; } else for (int k = 0; k < 3; ++k) out[i].t[k] *= v.size; }
}

// ---- the weapon in the jaws. Its model: the grip at the origin, the blade along -Y, the leading edge along -X
struct Steel { float tip{}, tail{}, size{}; bool Fits() const noexcept { return size > 0; } };   // metres of the model from the grip to the tip and behind it; how much larger it is carried
constexpr Steel SteelOf(float tip, float tail) noexcept { const float s = (1.9f + .6f * tip) / tip; return {tip, tail, s < 4 ? s : 4}; }
inline constexpr float GripM = .74f, TailM = .5f;                    // along the snout, 1 = the nose; what may stick out behind the jaws
inline Steel SteelOf(int kind, int model) noexcept {
    const Length* l{}; for (const auto& x : Kinds) if (x.key == kind) l = &x; if (!l) return {}; for (const auto& x : Models) if (x.key == model) { l = &x; break; } return SteelOf(float(l->tip) / 100, float(l->tail) / 100);
}
struct Blade { V at; Q r; V tip; };                                 // pose space, with the beast at its size
// c: the head as it stands (Compose); floor: how high the beast's own point is above the ground
inline Blade Grip(const Chain& c, const V& root, int head, const Part& p, const Steel& w, float body) noexcept {
    const float k = K[head]; const Swing s = SwingOf(p.mode, p.t, p.hand); const V f = Way(c), u = pose::Turn(c.r[3], {Skull[0], Skull[1], Skull[2]}), out = Mul(Cross(u, f), k), j = Add(c.t[3], Mul(pose::Turn(c.r[3], {Snout[0] * GripM - .035f * Skull[0], Snout[1] * GripM - .035f * Skull[1], Snout[2] * GripM - .035f * Skull[2]}), c.s));
    const V at = Add(root, Mul(Sub(j, root), body)); const float th = s.hold * D2R, slip = std::max(0.f, w.tail * w.size - TailM), reach = w.tip * w.size + slip; const V flat = Add(Mul(f, std::cos(th)), Mul(out, std::sin(th))); float el = s.up * D2R; V b{}, tip{};
    for (int n = 0; n < 8; ++n) { b = Norm(Add(Mul(flat, std::cos(el)), {0, std::sin(el), 0})); tip = Add(at, Mul(b, reach)); if (tip.y > .12f) break; el += .06f; }
    V edge = Add(Mul(f, std::sin(th)), Mul(out, -std::cos(th))); edge = Norm(Sub(edge, Mul(b, Dot(edge, b)))); const V x = Mul(edge, -1), y = Mul(b, -1), z = Cross(x, y);
    return {Add(at, Mul(b, slip)), pose::Unit(pose::Mul(FromAxes(x, y, z), pose::AboutY(s.flip * D2R * k))), tip};
}
// Who carries it is a copy of a player of whom nothing is left but the weapon: every bone in one point and next to nothing in size, only the right weapon bone stands
// where the blade is wanted. In the game a parent's size is not in its children's places, but in their sizes (0x17ea360). The weapon hangs on that bone half a turn about its Z.
inline constexpr int Folk = 150, HandBone = 119, HandUp = 102; inline constexpr float Speck = 1e-3f;
inline void Wield(Bone* b, const V& at, const Q& r, float size) noexcept {
    for (int i = 0; i < Folk; ++i) { b[i].t[0] = b[i].t[1] = b[i].t[2] = 0; pose::SetRot(b[i], {0, 0, 0, 1}); b[i].s[0] = b[i].s[1] = b[i].s[2] = i ? 1.f : Speck; }
    Bone& w = b[HandBone]; w.t[0] = at.x; w.t[1] = at.y; w.t[2] = at.z; pose::SetRot(w, pose::Unit(pose::Mul(r, {0, 0, 1, 0}))); w.s[0] = w.s[1] = w.s[2] = std::max(size / Speck, 1.f);
}

// ---- how it comes and goes on the screen: worked out by every machine from the owner's word
inline float Pop(float t) noexcept { const float u = (t - .2f) / .6f; return Smooth(t / .55f) * (1 + .22f * std::sin(3.1415927f * Clamp(u, 0, 1))); }   // a little past its size
struct Growth {
    float size{1}, lead{}, since[2]{}, part[2]{}; bool on{};
    void Tick(Phase p, bool left, bool right, float dt) noexcept {
        const bool merged = Merged(p); on = merged || size > 1.001f || part[0] > 0 || part[1] > 0 || lead > 0;
        const bool has[2] = {merged && left, merged && right};
        for (int i = 0; i < 2; ++i) { if (has[i]) { since[i] += dt; part[i] = Pop(since[i]); } else { since[i] = 0; part[i] = std::max(0.f, std::min(part[i], 1.f) - dt / .4f); } }
        const float to = merged ? BodySize : 1, rate = (merged ? .2f / .9f : .3f / .4f) * dt; size += Clamp(to - size, -rate, rate);
        lead = Clamp(lead + (merged ? dt / .4f : -dt / .25f), 0, 1);
    }
};
}   // namespace beast_ride::king
