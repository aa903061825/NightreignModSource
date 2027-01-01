#pragma once
// The beast's owner decides who is carried and in which phase; every machine shows it on its own copies: the ally is placed at the mouth of
// that machine's beast on every frame. Also here: the owner's word that the beast holds the sword (衔剑), sent along with it.
// Checked offline against scripts/bake_down.py, the approved preview (src/carry_test.cpp).
#include "BeastRide.h"
#include "BeastRideSit.h"
#include "BeastCarryPose.generated.h"
#include <algorithm>
namespace beast_ride::carry {
enum class Phase : U8 { None, Up, Hold, Down, Over };
enum class Why : U8 { None, Key, Risen, Gone, Beast, Taken, Travel };
inline constexpr Ms UpMs = 1700, DownMs = 1950, OverMs = 2000, FreeMs = 1150, LowerMs = 350, SettleMs = 2500;   // FreeMs: into the way down, the ally lies on its own again
inline constexpr U32 kUpClip = 303100u, kDownClip = 303101u;
// Keep the approach distance consistent with the bite range. NoseM + ReachM - BiteAhead, so that the beast walks all the way and the ally is not dragged.
// 4.1 m in 0.55 s is 11.2 m/s at the most, just under its run (11.4): further off it would slide.
inline constexpr float ReachM = 4.f, ReachUpM = 2.5f, ChestM = .2f, NoseM = 1.3f, StepBackM = 1.3f, StepOnM = 4.1f, MouthLow = 1.62f, MouthHigh = 1.95f;
#pragma pack(push, 1)
struct Word { Id who; U32 serial; U8 phase, side, why, has; std::uint16_t ms; U8 chew, aim; };   // beast owner -> everyone; has: Blade | Hide; ms: into the phase, or into the stage of a launch; chew: bit 0 it chews: always (not in has: an older Core drops a word with a bit there it does not know), 1-2 Stage, 3-7 how far it was charged; aim: where it was let go to, 256 steps a turn. An older Core reads bit 0 alone
enum : U8 { Blade = 1, Hide = 2 };                             // 衔剑, 坚韧兽躯
#pragma pack(pop)
static_assert(sizeof(Word) == 20);
inline bool Valid(const Word& w) noexcept { return w.phase <= U8(Phase::Over) && w.side < 2 && w.why <= U8(Why::Travel) && w.has < 4 && (w.phase == U8(Phase::None) || (w.serial && w.who)); }
enum class Stage : U8 { None, Charge, Fly };
inline constexpr Ms TapMs = 250, LeastMs = 750, ChargeMs = 1200, MostMs = 2750, CryMs = 60, SpitMs = 160, FlyMs = 1450;
struct Launch { Stage stage{}; float power{}, yaw{}; };                        // power 0..1, yaw: the heading it goes to
inline U8 PackChew(bool card, Stage s, U8 power) noexcept { return U8((card ? 1 : 0) | (int(s) << 1) | ((power & 31) << 3)); }
inline Stage StageOf(const Word& w) noexcept { const int k = w.chew >> 1 & 3; return w.phase == U8(Phase::Hold) && k < 3 ? Stage(k) : Stage::None; }
inline U8 AimOf(float yaw) noexcept { return U8(std::lround(yaw * (256 / 6.2831853f)) & 255); }
inline float TurnOf(U8 aim) noexcept { return std::remainder(float(aim) * (6.2831853f / 256), 6.2831853f); }
inline Launch LetOf(const Word& w) noexcept { return {StageOf(w), float(w.chew >> 3) / 31, TurnOf(w.aim)}; }
inline bool Busy(Phase p) noexcept { return p == Phase::Up || p == Phase::Hold || p == Phase::Down; }
// Whether the mouth has the ally. One that got up is let go on every machine by itself, before the owner's word is there: it is never carried on its feet.
inline bool Holds(Phase p, Ms into, bool downed, Stage s = Stage::None) noexcept { return Busy(p) && (downed || s == Stage::Fly || (p == Phase::Down && into >= FreeMs)); }   // let go of already: it comes down where it comes down

struct Keeper {                                        // the beast owner's side
    Phase phase{}; Id who{}; U32 serial{}; U8 side{}; Why why{}; Ms at{}, freeAt{}; bool dirty{}; Stage stage{}; U8 power{}, aim{};
    bool Up() const noexcept { return Busy(phase); }
    void Go(Phase p, Ms now) noexcept { phase = p; at = now; stage = Stage::None; dirty = true; }
    bool Take(Id ally, int toSide, Ms now) noexcept {
        if (Up() || !ally || now < freeAt) return false;
        if (!++serial) ++serial;
        who = ally; side = U8(toSide & 1); why = Why::None; Go(Phase::Up, now); return true;
    }
    bool Put(Ms now) noexcept { if (phase != Phase::Hold || stage != Stage::None) return false; Go(Phase::Down, now); return true; }
    bool Charge(Ms now) noexcept { if (phase != Phase::Hold || stage != Stage::None) return false; stage = Stage::Charge; at = now; dirty = true; return true; }
    bool Ease(Ms now) noexcept { if (stage != Stage::Charge) return false; stage = Stage::None; at = now; dirty = true; return true; }   // given up: it is carried on, and chewed from the first bite again
    bool Let(float yaw, Ms now) noexcept {
        if (stage != Stage::Charge || now - at < LeastMs) return false; const float p = float(now - at) / float(ChargeMs); power = U8(p < 1 ? p * 31 + .5f : 31.f); aim = AimOf(yaw); stage = Stage::Fly; at = now; dirty = true; return true;
    }
    bool Spent(Ms now) const noexcept { return stage == Stage::Charge && now - at >= MostMs; }   // held as long as it may be
    Launch Now() const noexcept { return {stage, float(power) / 31, TurnOf(aim)}; }
    void End(Why w, Ms now) noexcept { if (!Up()) return; why = w; freeAt = now + 400; Go(Phase::Over, now); }
    void Tick(bool beastUp, bool there, bool downed, Ms now) noexcept {
        if (!Up()) return;
        if (!beastUp) End(Why::Beast, now); else if (!there) End(Why::Gone, now);
        else if (!Holds(phase, now - at, downed, stage)) End(Why::Risen, now);
        else if (stage == Stage::Fly) { if (now - at >= FlyMs) End(Why::Key, now); }
        else if (phase == Phase::Up && now - at >= UpMs) Go(Phase::Hold, now);
        else if (phase == Phase::Down && now - at >= DownMs) End(Why::Key, now);
    }
    // Two beasts on one ally: the lower id keeps it, on both machines alike.
    void Rival(Id other, Id self, Ms now) noexcept { if (Up() && other && other < self) End(Why::Taken, now); }
    bool Due(U8 has, U8 hasSent, Ms now, Ms sent) const noexcept {
        return dirty || has != hasSent || ((Up() || has || (phase == Phase::Over && now - at < OverMs)) && now - sent >= BeatMs);
    }
    Word Message(U8 has, Ms now, bool chew = false) const noexcept { return {serial ? who : 0, serial, U8(serial ? phase : Phase::None), side, U8(why), has, std::uint16_t(now - at < 65535 ? now - at : 65535), PackChew(chew, serial ? stage : Stage::None, power), U8(stage == Stage::Fly ? aim : 0)}; }
};
struct Told {                                          // the same as another machine hears it
    Word w{}; Ms at{}, heard{}; bool any{}; U8 has{}; U32 seq{};
    void Take(const Word& m, Ms now, U32 said = 0) noexcept {   // said: the number of the packet, 0 = not known
        if (!Valid(m)) return; if (any && now - heard > SilentMs) any = false;                      // as Copy: a game started anew counts from 1 again
        if (any && w.serial && (Newer(w.serial, m.serial) || (m.serial == w.serial && (m.phase < w.phase || (m.phase == w.phase && ((StageOf(w) == Stage::Fly && StageOf(m) != Stage::Fly) || (said && seq && Newer(seq, said)))))))) return;   // an old packet; a charge may be given up and begun again, so there the packets' own numbers count
        if (!any || m.phase != w.phase || m.serial != w.serial || StageOf(m) != StageOf(w)) at = now > m.ms ? now - m.ms : 0;   // the first word of a phase may be one that was said again
        w = m; has = m.has; heard = now; any = true; seq = said;
    }
    bool Shown(Ms now) const noexcept { return any && now - heard <= SilentMs && Busy(Phase(w.phase)); }
    bool Has(U8 what, Ms now) const noexcept { return any && (has & what) && now - heard < 1500; }
};

// ---- the course of it. t: ms into the phase.
inline float Ramp(float t, float a, float b) noexcept { return Smooth((t - a) / (b - a)); }
struct Course { float grip, lift, jaw, jaws, slide; };   // grip: 0 on the ground .. 1 in the mouth; lift: the raised neck; jaw: degrees open, jaws: how much of that is shown; slide: the ally to the spot under the mouth
inline Course At(Phase p, float t) noexcept {
    if (p == Phase::Up) return {Ramp(t, 750, 1150), Ramp(t, 950, 1650), WideJaw * Ramp(t, 0, 450) + (HoldJaw - WideJaw) * Ramp(t, 670, 810), Ramp(t, 0, 150), Ramp(t, 100, 700)};
    if (p == Phase::Hold) return {1, 1, HoldJaw, 1, 1};
    if (p == Phase::Down) return {1 - Ramp(t, 700, float(FreeMs)), 1 - Ramp(t, 0, 750), (HoldJaw + (WideJaw - HoldJaw) * Ramp(t, 800, 950)) * (1 - Ramp(t, 1150, 1650)), 1 - Ramp(t, 1600, float(DownMs)), 1};
    return {0, 0, 0, 0, 1};
}
// of the head, over and over while the ally is held. Every machine works it out from the time into the hold, so nothing more is sent. The same
inline constexpr Ms ChewMs = 1900, BiteAt[3] = {260, 560, 860}; inline constexpr float BiteGauge = 15, BiteHealth = .03f;   // a downed ally's gauge is 40 / 90 / 240: 3 / 6 / 16 bites, 1 / 3 / 10 s
struct Chew { float jaw{}, nod{}, shake{}, roll{}, slip{}; };   // degrees; slip: metres the ally goes down the throat
inline int Bites(Ms t) noexcept { int n = int(t / ChewMs) * 3; for (const Ms b : BiteAt) n += t % ChewMs >= b; return n; }     // closed so far
inline Chew Chewing(Ms into) noexcept {
    Chew c; const float t = float(into % ChewMs);
    for (const Ms at : BiteAt) {
        const float b = float(at), up = Ramp(t, b - 200, b - 70) * (1 - Ramp(t, b - 70, b)), shut = Ramp(t, b - 70, b) * (1 - Ramp(t, b + 40, b + 220));
        c.jaw += 22 * up - 11 * shut; c.nod += 11 * (up - .6f * shut); c.slip += .075f * (shut - up);
    }
    const float e = 30 * Ramp(t, 620, 800) * (1 - Ramp(t, 1620, 1840)), w = 6.2831853f * 3.2f * (t - 620) / 1000; c.shake = e * std::sin(w); c.roll = .8f * e * std::sin(w - .5f); return c;
}
inline Chew Part(const Chew& c, float u) noexcept { return {c.jaw * u, c.nod * u, c.shake * u, c.roll * u, c.slip * u}; }
inline U32 Fed(U32 hp, U32 full, int bites) noexcept {   // health after so many bites; the dead stay dead
    if (!hp || hp >= full || bites <= 0) return hp; const double to = double(hp) + std::ceil(double(full) * double(BiteHealth) * bites); return to < double(full) ? U32(to) : full;
}
struct Trigger {                                       // the roar key while the mouth is full: short = the roar as ever, held = the charge, let go = the launch; the interact key gives it up
    enum Out : U8 { Nothing, Roar, Begin, Let, Drop };
    Ms since{}; bool down{}, live{}, dead{};           // dead: this press counts for nothing any more
    Out Tick(bool key, bool other, bool can, Ms now) noexcept {
        if (!can || (other && (key || live))) { const bool was = live; down = live = false; dead = key; return was ? Drop : Nothing; }
        if (!key) { const Out o = live ? Let : down ? Roar : Nothing; down = live = dead = false; return o; }
        if (dead) return Nothing;
        if (!down) { down = true; since = now; }
        if (!live && now - since >= TapMs) { live = true; return Begin; }
        return Nothing;
    }
};
inline constexpr int Rears = 7;                        // Spine Spine1 Spine2 Neck Neck1 Neck2 Head
inline constexpr float RearDeg[Rears] = {5, 5, 4, 36, 38, 24, 8}, OutDeg[Rears] = {-3, -3, -2, 8, 14, 34, 44};
struct Rear { float off{}, jaw{}, jaws{1}, more[Rears]{}; };   // as in Neck
// tense: how much of the charge shows, 0..1; ms: since the key was let go, below 0 = not yet.
inline Rear Rearing(float tense, float ms) noexcept {
    const float whip = Ramp(ms, 0, 210), q = Smooth(tense) * (1 - whip), w = whip * (1 - Ramp(ms, 460, 1210)); Rear r; r.off = 1 - (1 - whip) * (1 - q);
    for (int k = 0; k < Rears; ++k) r.more[k] = RearDeg[k] * q + OutDeg[k] * w;
    r.jaw = HoldJaw - 9 * q; r.jaw += (WideJaw + 10 - r.jaw) * Ramp(ms, 110, 200); r.jaw *= 1 - Ramp(ms, 610, 1160); r.jaws = 1 - Ramp(ms, 1160, 1400); return r;
}
inline float Shiver(float tense, float ms) noexcept { const float q = Smooth(tense); return q * q * 2.4f * std::sin(6.2831853f * .011f * ms); }   // degrees
struct Shot { float ahead, up; };
inline Shot Spit(float power) noexcept { const float p = power < 0 ? 0 : power > 1 ? 1 : power; return {9 + 7.5f * p, 3.6f + p}; }   // metres a second: about 6 m .. 15 m on flat ground
inline constexpr float SpitPull = 15, WaistLow = .32f, BodyM = .35f, SlideM = 1.9f, DropM = 15, FlatMs = 600; inline constexpr float BlastGauge = 4000;   // more than any gauge holds, whatever the game makes of it for a party of two: thrown is rescued
inline U32 Worth(U32 hp, float grown) noexcept { const double v = double(hp) * .18 / (grown > .01f ? double(grown) : 1.) + .5; return v < 1 ? 1u : v > 65535 ? 65535u : U32(v); }   // 18% of the player's whole health as a beast, before what the beast's level adds
// How far the beast steps so that its jaws come down on the ally: metres along the way to it.
inline float Step(float metres) noexcept { const float d = metres - BiteAhead; return d < -StepBackM ? -StepBackM : d > StepOnM ? StepOnM : d; }
// How far the ally is from the stretch between the chest and the jaws: only one that lies in front of the beast can be taken, so it
// never has to spin round. 99: it lies behind.
inline float Reach(float ahead, float right) noexcept {
    if (ahead < 0) return 99; const float x = ahead < ChestM ? ChestM - ahead : ahead > NoseM ? ahead - NoseM : 0; return std::sqrt(x * x + right * right);
}
inline float TurnMs(float turn) noexcept { const float u = std::fabs(turn) / 1.5707963f; return 350 + 250 * (u < 1 ? u : 1.f); }   // a wider turn takes longer
// Which side the head goes: the smaller turn. turn: from the beast's heading to the ally's. 0 = the beast's left.
inline int Side(float turn) noexcept { return std::remainder(turn, 6.2831853f) > 0 ? 1 : 0; }
inline float Across(float yaw, int side) noexcept { return yaw + (side ? 1.5707963f : -1.5707963f); }

// ---- the limp body
using pose::Q; using pose::V; using pose::Bone;
inline V Add(const V& a, const V& b) noexcept { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V Sub(const V& a, const V& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V Mul(const V& a, float s) noexcept { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(const V& a, const V& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V Cross(const V& a, const V& b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Len(const V& a) noexcept { return std::sqrt(Dot(a, a)); }
inline V Norm(const V& a, const V& or_ = {0, 1, 0}) noexcept { const float n = Len(a); return n > 1e-6f ? Mul(a, 1 / n) : or_; }
inline Q Between(const V& from, const V& to) noexcept {   // the shortest turn of one direction onto another
    const V a = Norm(from), b = Norm(to), c = Cross(a, b); const float w = 1 + Dot(a, b);
    if (w < 1e-5f) { const V side = Norm(Cross(a, std::fabs(a.x) < .9f ? V{1, 0, 0} : V{0, 1, 0})); return {side.x, side.y, side.z, 0}; }
    return pose::Unit({c.x, c.y, c.z, w});
}
struct Limb { float w{}, k{}; V back{0, 1, 0}, sway[3]{{0, -1, 0}, {0, -1, 0}, {0, -1, 0}}; float sink{1}, pitch{}; };   // in the character's own space (forward -Z): w = how much of it shows, k = how far it hangs, back = where the back faces, sink = how deep each limb gives way, pitch = the whole body turned about the waist, head up +
struct Rest { V t[pose::Bones]; Q r[pose::Bones], l[pose::Bones]; };
inline const Rest& Lying() noexcept {
    static const Rest rest = [] { Rest x{}; for (int i = 0; i < pose::Bones; ++i) {
        const float* p = Limp + i * 7; const V t{p[0], p[1], p[2]}; x.l[i] = pose::Unit({p[3], p[4], p[5], p[6]}); const int up = pose::Parent[i];
        x.r[i] = up < 0 ? x.l[i] : pose::Mul(x.r[up], x.l[i]); x.t[i] = up < 0 ? t : Add(x.t[up], pose::Turn(x.r[up], t)); } return x; }();
    return rest;
}
inline V Waist(const V* t) noexcept { return Add(Mul(t[pose::Pelvis], .45f), Mul(t[pose::Spine1], .55f)); }
// The body hung up by its waist, which stays where the downed loop has it: the character is placed so that this point is in the mouth.
inline void Droop(const Limb& w, V* t, Q* r) noexcept {
    const Rest& rest = Lying(); const V back = Norm({w.back.x, w.back.y, 0}), head{0, 0, -1}; const float a = std::atan2(-back.x, back.y); const Q b{0, 0, std::sin(a / 2), std::cos(a / 2)};
    int h = 0; constexpr int hangs = int(sizeof Hang / sizeof *Hang);
    for (int i = 0; i < pose::Bones; ++i) {
        const float* p = Limp + i * 7; const V l{p[0], p[1], p[2]}; const int up = pose::Parent[i];
        r[i] = up < 0 ? pose::Mul(b, rest.l[i]) : pose::Mul(r[up], rest.l[i]); t[i] = up < 0 ? pose::Turn(b, l) : Add(t[up], pose::Turn(r[up], l));
        if (h >= hangs || Hang[h].bone != i) continue;
        const Sink& s = Hang[h++]; const bool legs = s.part == 1; const float deg = s.deg * w.sink * .01745329f;
        const V ref = Norm(pose::Turn(b, s.next < 0 ? V{0, 0, legs ? 1.f : -1.f} : Sub(rest.t[s.next], rest.t[i])));
        V g = w.sway[s.part]; g = Norm(Sub(g, Mul(head, Dot(g, head) * .6f)), {0, -1, 0});
        const V to = Norm(Add(Mul(head, (legs ? -1.f : 1.f) * std::cos(deg)), Mul(g, std::sin(deg))));
        r[i] = pose::Mul(Between(ref, Add(Mul(ref, 1 - w.k), Mul(to, w.k))), pose::Mul(b, rest.r[i]));
    }
    const V off = Sub({WaistDown[0], WaistDown[1], WaistDown[2]}, Waist(t)); for (int i = 0; i < pose::Bones; ++i) t[i] = Add(t[i], off);
    if (w.pitch != 0) { const Q p = pose::AboutX(w.pitch); const V at{WaistDown[0], WaistDown[1], WaistDown[2]}; for (int i = 0; i < pose::Bones; ++i) { t[i] = Add(at, pose::Turn(p, Sub(t[i], at))); r[i] = pose::Mul(p, r[i]); } }
}
inline void Compose(const Bone* in, const Limb& w, Bone* out) noexcept {
    V t[pose::Bones]; Q r[pose::Bones]; Droop(w, t, r);
    for (int i = 0; i < pose::Bones; ++i) {
        out[i] = in[i]; if (i >= pose::FirstExtra) continue;
        const int up = pose::Parent[i]; const float* p = Limp + i * 7; const V l = up < 0 ? t[i] : V{p[0], p[1], p[2]}; const Q q = pose::Unit(up < 0 ? r[i] : pose::Mul(pose::Inv(r[up]), r[i]));
        pose::SetRot(out[i], w.w >= 1 ? q : pose::Mix(pose::Rot(in[i]), q, w.w));
        const float at[3] = {l.x, l.y, l.z}; for (int k = 0; k < 3; ++k) out[i].t[k] += (at[k] - in[i].t[k]) * w.w;
    }
}
// Legs, arms and trunk swing on their own: a hanging weight that lags behind the mouth. pull: where a still weight would hang.
struct Swing_ { V at{0, -9.8f, 0}, v{}; };
inline constexpr float SwingRate[3] = {11.f, 9.f, 10.f}, SwingDamp[3] = {.55f, .42f, .34f};
inline V Pull(const V& acc, const V& vel) noexcept {
    const V a = Len(acc) > 28 ? Mul(acc, 28 / Len(acc)) : acc; const float v = std::sqrt(vel.x * vel.x + vel.z * vel.z), air = v > .01f ? (v / 11.4f > 1 ? 1.f : v / 11.4f) * 4.2f / v : 0;
    V p{-a.x * .2f - vel.x * air, -9.8f - a.y * .2f, -a.z * .2f - vel.z * air}; if (p.y > -6) p.y = -6; return p;
}
inline void Swings(Swing_ (&s)[3], const V& pull, float dt) noexcept {
    if (!(dt > 0)) return; const int n = dt > .02f ? int(dt / .02f) + 1 : 1; const float d = dt / float(n);
    for (int k = 0; k < 3; ++k) for (int i = 0; i < n; ++i) { const float o = SwingRate[k]; s[k].v = Add(s[k].v, Mul(Sub(Mul(Sub(pull, s[k].at), o * o), Mul(s[k].v, 2 * SwingDamp[k] * o)), d)); s[k].at = Add(s[k].at, Mul(s[k].v, d)); }
}

// ---- the way through the air, of the waist. Every machine flies its own copy from its own beast's mouth, so nothing is sent on the way.
// ray(from, to, share of the way, the surface's up): 1 = hit, 0 = clear, -1 = there is nothing to ask.
struct Body { V at; float r, h; };
struct Air { bool on{}, down{}, lost{}, hit{}, still{}; V p{}, v{}, to{}; float t{}, base{}, top{}, floor{}, under{99}, fast{}, slid{}; };   // to: the way seen from above; under: from the waist to the ground; hit: an enemy stopped it
template <class R> inline void Begin(Air& a, const V& chest, const V& mouth, float floor_, float yaw, float power, R&& ray) noexcept {
    const Shot shot = Spit(power); a = Air{}; a.on = true; a.to = {std::sin(yaw), 0, std::cos(yaw)}; a.v = {a.to.x * shot.ahead, shot.up, a.to.z * shot.ahead}; a.p = mouth; a.base = floor_;
    const V way = Sub(mouth, chest); const float m = Len(way); float f = 1; V up{}; if (m > .1f && ray(chest, mouth, f, up) > 0) a.p = Add(chest, Mul(way, std::max(0.f, f - BodyM / m)));   // the beast stood with its muzzle in a wall
    a.top = a.p.y;
}
template <class R> inline void Step(Air& a, float dt, const Body* foes, int n, R&& ray) noexcept {
    if (a.down || a.lost) return; const V was = a.p; V next = Add(was, {a.v.x * dt, a.v.y * dt - SpitPull * dt * dt / 2, a.v.z * dt}); a.v.y -= SpitPull * dt; a.t += dt; float f = 1; V up{};
    const auto land = [&](const V& p, float y) { a.fast = std::max(0.f, a.v.x * a.to.x + a.v.z * a.to.z) / Spit(1).ahead; a.floor = y; a.p = {p.x, y + WaistLow, p.z}; a.under = WaistLow; a.down = true; };
    if (!a.hit) for (int i = 0; i < n; ++i) {
        const Body& b = foes[i]; const float x = next.x - b.at.x, z = next.z - b.at.z, r = b.r + BodyM;
        if (x * x + z * z < r * r && next.y > b.at.y - .3f && next.y < b.at.y + b.h + .3f) { a.hit = true; a.v = {a.to.x * -1.2f, 1.5f, a.to.z * -1.2f}; return; }   // off its body and down
    }
    const float flat = std::sqrt(a.v.x * a.v.x + a.v.z * a.v.z); const V dir = flat > .05f ? V{a.v.x / flat, 0, a.v.z / flat} : V{}, end = Add(next, Mul(dir, BodyM));
    if (ray(was, end, f, up) > 0) {
        if (up.y >= .5f) { const V at = Add(was, Mul(Sub(end, was), f)); land(at, at.y); return; }
        a.v = {0, std::min(a.v.y, 0.f), 0}; return;                                        // a wall or a ceiling: straight down from here
    }
    const int g = ray(next, Sub(next, {0, 2.5f, 0}), f, up); a.under = g > 0 ? 2.5f * f : 99;
    if (g > 0 && a.under <= WaistLow) { if (a.v.y <= 0) { land(next, next.y - a.under); return; } next.y += WaistLow - a.under; }
    if (g < 0 && a.v.y <= 0 && next.y - WaistLow <= a.base) { land(next, a.base); return; }
    a.p = next; if (a.top - next.y > DropM || a.t > 4) a.lost = true;                      // over an edge with nothing under it
}
// On along the ground. u: seconds since it came down.
template <class R> inline void Slide(Air& a, float u, R&& ray) noexcept {
    const float want = SlideM * std::min(a.fast, 1.f) * (1 - std::exp(-u / .16f)), d = want - a.slid; if (a.still || d < 1e-4f) return; a.slid = want;
    const V next = Add(a.p, Mul(a.to, d)), lift{0, .2f, 0}; float f = 1; V up{}; if (ray(Add(a.p, lift), Add(Add(next, Mul(a.to, BodyM)), lift), f, up) > 0 && up.y < .5f) { a.still = true; return; }
    const V high = Add(next, {0, .8f, 0}); const int g = ray(high, Sub(high, {0, 2, 0}), f, up); if (!g) { a.still = true; return; }   // an edge
    if (g > 0) a.floor = high.y - 2 * f; a.p = {next.x, a.floor + WaistLow, next.z};
}
inline float OnGround(float u) noexcept { return WaistLow + (WaistDown[1] - WaistLow) * Ramp(u, 0, .2f) + .34f * std::max(0.f, std::sin(3.14159265f * std::min(u / .26f, 1.f))); }   // one bounce

// ---- the beast's neck and jaws. lift: 0..1 of the raised neck; fast: 0 walking .. 1 sprinting; jaw: degrees open; jaws: how much of that shows.
struct Neck { float lift{}, fast{}, jaw{}, jaws{}, nod{}, shake{}, roll{}, off{}, more[Rears]{}; };   // nod / shake / roll: degrees of the chew, shared out over the neck; off: how much of the raised neck the launch has taken over, more: its own degrees, Spine .. Head
inline constexpr float NodPart[4] = {0, .3f, .3f, .4f}, ShakePart[4] = {0, .25f, .35f, .4f};   // Neck, Neck1, Neck2, Head
inline Q AboutZ(float a) noexcept { return {0, 0, std::sin(a / 2), std::cos(a / 2)}; }
enum : int { SpineAt = 2, NeckAt = 5, HeadAt = 8, JawAt = 9, Links = 10 };   // in Chain
inline bool Dog(const Bone* in) noexcept {   // this skeleton and no other
    const auto far_ = [&](int k, float want) { const float* t = in[Chain[k]].t; return !(std::fabs(std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]) - want) < .05f); };
    for (const int k : Chain) { const Q q = pose::Rot(in[k]); if (!(std::fabs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < .02f)) return false; }
    return !far_(3, DogSpine[0]) && !far_(6, DogSpine[1]);
}
struct Line { V t[Links]; Q r[Links]; };
inline void Follow(const Bone* in, const Neck& n, float extra, Line& d) noexcept {
    for (int k = 0; k < Links; ++k) {
        const Bone& b = in[Chain[k]]; const V t{b.t[0], b.t[1], b.t[2]}; const Q l = pose::Rot(b);
        d.r[k] = k ? pose::Mul(d.r[k - 1], l) : l; d.t[k] = k ? Add(d.t[k - 1], pose::Turn(d.r[k - 1], t)) : t;
        if (k >= SpineAt && k < NeckAt && n.more[k - SpineAt] != 0) d.r[k] = pose::Unit(pose::Mul(pose::AboutX(n.more[k - SpineAt] * .01745329f), d.r[k]));
        if (k >= NeckAt && k <= HeadAt) {
            const int i = k - NeckAt; const float deg = (CarryDeg[i] + (FastDeg[i] - CarryDeg[i]) * n.fast + (i < 2 ? extra : 0) + n.nod * NodPart[i]) * n.lift * (1 - n.off) + n.more[k - SpineAt];
            d.r[k] = pose::Unit(pose::Mul(pose::AboutX(deg * .01745329f), d.r[k]));
            if (const float u = ShakePart[i] * n.lift * .01745329f; n.shake != 0 || n.roll != 0) d.r[k] = pose::Unit(pose::Mul(pose::Mul(pose::AboutY(n.shake * u), AboutZ(n.roll * u)), d.r[k]));
        }
    }
}
inline Q Muzzle(const Line& d, float jaw) noexcept { return pose::Mul(pose::Mul(d.r[HeadAt], pose::Inv({HeadRest[0], HeadRest[1], HeadRest[2], HeadRest[3]})), pose::AboutX(-jaw * .01745329f)); }
inline V Mouth(const Line& d, float jaw) noexcept { return Add(d.t[HeadAt], pose::Turn(Muzzle(d, jaw / 2), {MouthRest[0], MouthRest[1], MouthRest[2]})); }
// How much more the neck has to rise for the load to stay off the paws, and to come down again where the stride throws it up. now -> next frame.
inline float Clear(const Bone* in, const Neck& n, float now, float dt) noexcept {
    if (n.lift < .02f) return 0; float e = now; Line d; Neck m = n; if (n.off > 0) { m.off = 0; for (float& x : m.more) x = 0; m.jaw = HoldJaw; }   // while the launch has the neck: as it would be carried, so that it can be carried on
    for (int k = 0; k < 4; ++k) { Follow(in, m, e, d); const float y = Mouth(d, m.jaw).y; if (y < MouthLow) e += (MouthLow - y) * 24; else if (y > MouthHigh) e -= (y - MouthHigh) * 24; else break; e = e > 40 ? 40.f : e < -25 ? -25.f : e; }
    const float u = dt / .035f; return now + (e - now) * (u > 1 ? 1.f : u);
}
// The spine rears and the forelegs hang on it: the front paws stay where the game has them.
inline constexpr int Front[2][4] = {{72, 77, 80, 84}, {117, 122, 125, 129}};   // Clavicle UpperArm Forearm Hand
inline void Stand(const Bone* in, const Line& now, Bone* out) noexcept {
    Line was; Follow(in, Neck{}, 0, was); constexpr int top = NeckAt - 1;
    for (const auto& leg : Front) {
        V t[4], T[4]; Q r[4], R[4];
        for (int k = 0; k < 4; ++k) {
            const Bone& b = in[leg[k]]; const V l{b.t[0], b.t[1], b.t[2]}; const Q q = pose::Rot(b);
            t[k] = Add(k ? t[k - 1] : was.t[top], pose::Turn(k ? r[k - 1] : was.r[top], l)); r[k] = pose::Unit(pose::Mul(k ? r[k - 1] : was.r[top], q)); T[k] = Add(k ? T[k - 1] : now.t[top], pose::Turn(k ? R[k - 1] : now.r[top], l)); R[k] = pose::Unit(pose::Mul(k ? R[k - 1] : now.r[top], q));
        }
        const V upper = Sub(T[2], T[1]), lower = Sub(T[3], T[2]); const float a = Len(upper), b = Len(lower); V way = Sub(t[3], T[1]); const float m = Len(way); if (!(a > .05f && b > .05f && m > .05f)) continue;
        way = Mul(way, 1 / m); const float d = std::min(std::max(m, std::fabs(a - b) + .02f), a + b - .02f), x = (a * a + d * d - b * b) / (2 * d); const V side = Norm(Sub(upper, Mul(way, Dot(upper, way))), {0, 0, 1});   // the elbow stays on its side
        const V elbow = Add(Add(T[1], Mul(way, x)), Mul(side, std::sqrt(std::max(a * a - x * x, 0.f)))), paw = Add(T[1], Mul(way, d));
        const Q f = Between(upper, Sub(elbow, T[1])), u = pose::Unit(pose::Mul(f, R[1])), v = pose::Unit(pose::Mul(Between(pose::Turn(f, lower), Sub(paw, elbow)), pose::Mul(f, R[2])));
        pose::SetRot(out[leg[1]], pose::Unit(pose::Mul(pose::Inv(R[0]), u))); pose::SetRot(out[leg[2]], pose::Unit(pose::Mul(pose::Inv(u), v))); pose::SetRot(out[leg[3]], pose::Unit(pose::Mul(pose::Inv(v), r[3])));
    }
}
inline void Raise(const Bone* in, const Neck& n, float extra, Bone* out) noexcept {   // out already holds in
    Line d; Follow(in, n, extra, d);
    if (n.more[0] != 0 || n.more[1] != 0 || n.more[2] != 0) { for (int k = SpineAt; k < NeckAt; ++k) pose::SetRot(out[Chain[k]], pose::Unit(pose::Mul(pose::Inv(d.r[k - 1]), d.r[k]))); Stand(in, d, out); }
    for (int k = NeckAt; k <= HeadAt; ++k) pose::SetRot(out[Chain[k]], pose::Unit(pose::Mul(pose::Inv(d.r[k - 1]), d.r[k])));
    if (n.jaws > 0) { const Q to = pose::Mul(pose::Inv(d.r[HeadAt]), pose::Mul(Muzzle(d, n.jaw), {JawRest[0], JawRest[1], JawRest[2], JawRest[3]})); pose::SetRot(out[Chain[JawAt]], pose::Mix(pose::Rot(in[Chain[JawAt]]), pose::Unit(to), n.jaws)); }
}
}   // namespace beast_ride::carry
