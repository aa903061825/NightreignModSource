#pragma once
// A sitting rider attacks and casts with the character's ordinary animations. Their legs stand, so below the waist the pose
// is replaced by the seat clips' (BeastRidePose.generated.h); above it every bone keeps the native local pose, and the spine keeps
// the direction it has in the native pose, so a swing goes where it would on the ground. Checked offline against re/atk.py.
//   turn   how far the character faces away from the beast's heading: the whole character turns, the legs are turned back
//   twist  how much of that the upper body shows, spread over the three spine bones
//   lean   the beast's back (nose up +)
// Pose space: right-handed maths, forward -Z, up +Y. The game shows it turned by 180 deg about Y, so angles about Y are the same.
#include <cmath>
#include <initializer_list>
#include "BeastRidePose.generated.h"
namespace beast_ride::pose {
struct Bone { float t[4], r[4], s[4]; };   // hkQsTransform
static_assert(sizeof(Bone) == 48);
struct Q { float x, y, z, w; };
struct V { float x, y, z; };
struct Want { int seat{}; float w{}, act{}, turn{}, twist{}, lean{}, sprint{}, idle{}, run{}; };   // idle / run: seconds into each loop
enum : int { Master = 0, RootPos = 7, Pelvis = 8, RootRotY = 45, RootRotXZ = 46, Spine = 47, Spine1 = 48, Spine2 = 50, Neck = 85, FirstExtra = 130 };
inline constexpr float IdleS = 3.f, RunS = .7f;
inline constexpr int IdleN = 16, RunN = 22;
static_assert(Parent[Spine2] == Spine1 && Parent[Spine1] == Spine && Parent[Spine] == RootRotXZ && Parent[RootRotXZ] == RootRotY && Parent[RootRotY] == RootPos && Parent[RootPos] == Master);
static_assert(Parent[Pelvis] == RootPos && Parent[Neck] == Spine2 && Parent[Master] == -1);

inline Q Mul(const Q& a, const Q& b) noexcept {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Q Inv(const Q& a) noexcept { return {-a.x, -a.y, -a.z, a.w}; }
inline Q Unit(const Q& a) noexcept { const float n = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w); return n > 1e-6f ? Q{a.x / n, a.y / n, a.z / n, a.w / n} : Q{0, 0, 0, 1}; }
inline Q Mix(const Q& a, const Q& b, float u) noexcept {
    const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.f : 1.f, v = 1 - u;
    return Unit({a.x * v + b.x * s * u, a.y * v + b.y * s * u, a.z * v + b.z * s * u, a.w * v + b.w * s * u});
}
inline V Turn(const Q& q, const V& v) noexcept {
    const float tx = 2 * (q.y * v.z - q.z * v.y), ty = 2 * (q.z * v.x - q.x * v.z), tz = 2 * (q.x * v.y - q.y * v.x);
    return {v.x + q.w * tx + q.y * tz - q.z * ty, v.y + q.w * ty + q.z * tx - q.x * tz, v.z + q.w * tz + q.x * ty - q.y * tx};
}
inline Q AboutY(float a) noexcept { return {0, std::sin(a / 2), 0, std::cos(a / 2)}; }
inline Q AboutX(float a) noexcept { return {std::sin(a / 2), 0, 0, std::cos(a / 2)}; }
inline Q Rot(const Bone& b) noexcept { return {b.r[0], b.r[1], b.r[2], b.r[3]}; }
inline void SetRot(Bone& b, const Q& q) noexcept { b.r[0] = q.x; b.r[1] = q.y; b.r[2] = q.z; b.r[3] = q.w; }
inline bool Upper(int i) noexcept {
    static const auto table = [] { struct T { bool on[Bones]; } t{}; for (int k = 0; k < Bones; ++k) t.on[k] = k == Spine || (Parent[k] >= 0 && t.on[Parent[k]]); return t; }();
    return table.on[i];
}

struct Seat { Q r[Bones]; V t[Bones]; };
inline void At(const std::int16_t* data, int frames, float at, float length, int k, Q& out) noexcept {
    float x = at / length; x = (x - std::floor(x)) * float(frames - 1); int i = int(x); if (i > frames - 2) i = frames - 2;
    const auto q = [&](int f) { const std::int16_t* p = data + (f * Keys + k) * 4; return Unit({float(p[0]), float(p[1]), float(p[2]), float(p[3])}); };
    out = Mix(q(i), q(i + 1), x - float(i));
}
inline void Sit(const Want& w, Seat& s) noexcept {
    for (int i = 0; i < Bones; ++i) { const float* p = Reference + i * 7; s.t[i] = {p[0], p[1], p[2]}; s.r[i] = {p[3], p[4], p[5], p[6]}; }
    const bool front = w.seat == 0; const float* ti = front ? FrontIdleT : RearIdleT; const float* tr = front ? FrontSprintT : RearSprintT;
    for (int k = 0; k < Keys; ++k) {
        const int i = Key[k]; Q a, b; At(front ? FrontIdleR : RearIdleR, IdleN, w.idle, IdleS, k, a);
        const float* p = ti + k * 3; const float* q = tr + k * 3; const float u = w.sprint;
        if (u > 0) { At(front ? FrontSprintR : RearSprintR, RunN, w.run, RunS, k, b); a = Mix(a, b, u); }
        s.r[i] = a; s.t[i] = {p[0] + (q[0] - p[0]) * u, p[1] + (q[1] - p[1]) * u, p[2] + (q[2] - p[2]) * u};
    }
}
// How upright the character is in its own animation: the rise from the waist to the neck, 1 standing, 0 lying.
inline float Upright(const Bone* in) noexcept {
    Q r{0, 0, 0, 1}; float up = 0, all = 0;
    for (const int i : {int(Master), int(RootPos), int(RootRotY), int(RootRotXZ), int(Spine)}) r = Mul(r, Rot(in[i]));
    for (const int i : {int(Spine1), int(Spine2), int(Neck)}) {
        const V v = Turn(r, {in[i].t[0], in[i].t[1], in[i].t[2]}); up += v.y; all += std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); r = Mul(r, Rot(in[i]));
    }
    return all > 1e-4f ? up / all : 1.f;
}
inline bool FinitePose(const Bone* in) noexcept {
    for (int i = 0; i < FirstExtra; ++i) {
        const Q q = Rot(in[i]); const float n = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        if (!(std::fabs(n - 1) < .02f) || !(std::fabs(in[i].t[0]) + std::fabs(in[i].t[1]) + std::fabs(in[i].t[2]) < 100)) return false;
    }
    return true;
}
inline bool OriginalWaist(const Bone* in) noexcept {
    return std::fabs(in[Spine].t[1] - Reference[Spine * 7 + 1]) < .05f;
}
inline bool Sane(const Bone* in) noexcept { return FinitePose(in) && OriginalWaist(in); }
// For seated players only, with c0000 hierarchy and names checked by the caller.
// Ratios use this pose's bones. RootPos moves during attacks, so don't use standing height.
inline bool RiderProportions(const Bone* in) noexcept {
    const auto length = [&](int i) { const float* p = in[i].t; return std::sqrt(p[0]*p[0] + p[1]*p[1] + p[2]*p[2]); };
    const float left = length(11) + length(15), right = length(31) + length(35);
    const float leg = (left + right) * .5f;
    if (!(leg > .25f && leg < 2.f && std::fabs(left-right) < leg*.15f && in[10].t[1] > 0 && in[30].t[1] < 0)) return false;
    for (int i : {11,15,31,35}) if (in[i].t[0] < .25f*leg || length(i) > .75f*leg) return false;
    const float trunk = length(Spine1) + length(Spine2) + length(Neck);
    const float arm = length(58) + length(61), other = length(99) + length(102);
    return trunk > .2f*leg && trunk < .8f*leg && arm > .3f*leg && arm < .95f*leg
        && std::fabs(arm-other) < .15f*leg && length(Spine) < .5f*leg && length(Pelvis) < .45f*leg;
}
inline void Compose(const Bone* in, const Want& w, Bone* out) noexcept {
    Seat s; Sit(w, s);
    const bool retargeted = !OriginalWaist(in);
    const Q face = Mul(AboutY(-w.turn), AboutX(w.lean));
    // the spine: native directions, in the frame of the legs, turned by the part of the twist each bone carries
    Q native{0, 0, 0, 1}; for (const int i : {int(Master), int(RootPos), int(RootRotY), int(RootRotXZ)}) native = Mul(native, Rot(in[i]));
    Q base = face; for (const int i : {int(Master), int(RootPos), int(RootRotY), int(RootRotXZ)}) base = Mul(base, s.r[i]);
    Q spine[3], from = base; const int at[3] = {Spine, Spine1, Spine2}; const float share[3] = {.4f, .75f, 1.f};
    for (int k = 0; k < 3; ++k) {
        native = Mul(native, Rot(in[at[k]])); const Q to = Mul(Mul(face, AboutY(w.twist * share[k])), native);
        spine[k] = Unit(Mul(Inv(from), to)); from = to;
    }
    for (int i = 0; i < Bones; ++i) {
        out[i] = in[i]; if (i >= FirstExtra) continue;
        Q r = s.r[i]; V t = s.t[i];
        if (Upper(i)) {
            const Q own = i == Spine ? spine[0] : i == Spine1 ? spine[1] : i == Spine2 ? spine[2] : Rot(in[i]);
            r = Mix(r, own, w.act);
            if (i != Spine) t = {t.x + (in[i].t[0] - t.x) * w.act, t.y + (in[i].t[1] - t.y) * w.act, t.z + (in[i].t[2] - t.z) * w.act};
        } else if (i == Master) { r = Mul(face, r); t = Turn(face, t); }
        // Keep local joint offsets of the retargeted frame. Only the seat anchor follows the clip.
        if (retargeted && i != Master && i != RootPos) t = {in[i].t[0], in[i].t[1], in[i].t[2]};
        SetRot(out[i], w.w >= 1 ? Unit(r) : Mix(Rot(in[i]), r, w.w));
        out[i].t[0] += (t.x - in[i].t[0]) * w.w; out[i].t[1] += (t.y - in[i].t[1]) * w.w; out[i].t[2] += (t.z - in[i].t[2]) * w.w;
    }
}
}
