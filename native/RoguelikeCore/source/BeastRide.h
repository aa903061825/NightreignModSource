#pragma once
// Every machine places the riders on its own copy of the beast, so a message carries who sits where and never a position
// (the floating origin differs per machine). The rider owns its own state: only it asks for a seat and leaves one. The
// beast's owner grants seats, so two riders who press at the same moment cannot share one.
#include <cstdint>
#include <cmath>
namespace beast_ride {
using Id = std::uint64_t; using Ms = std::uint64_t; using U32 = std::uint32_t; using U8 = std::uint8_t;
inline constexpr int Seats = 2;                       // 0 front, 1 rear
enum class Kind : U8 { None, Ask, On, Seated, Off };   // the rider's phase, as sent
enum class Why : U8 { None, Key, BeastGone, Down, Knocked, Refused, Silent, Travel };
// The yaw the game keeps looks along -(sin, cos) (0x39ba60 turns -Z by the body's quaternion, players and beasts alike). In here a heading
// is the direction itself, (sin, cos): Flip turns the one into the other, wherever a yaw is read from the game or given to it.
inline float Flip(float yaw) noexcept { return std::remainder(yaw + 3.14159265f, 6.2831853f); }
inline constexpr Ms OnMs = 1500, OffMs = 1100, AskMs = 1500, BeatMs = 400, SilentMs = 3000, AgainMs = 600, AimMs = 100;
inline constexpr float ReachM = 4.5f, ReachUpM = 3.0f;
// The distance to the line from the beast's own point, which lies under its chest, to the front seat.
inline float Near(float ahead, float right, float front) noexcept {
    const float f = front > 0 ? front : 0, x = ahead < 0 ? ahead : ahead > f ? ahead - f : 0; return std::sqrt(x * x + right * right);
}

// Seat point in the frame of the beast's own dummy points (both on Spine2); measured against the offline preview.
struct SeatPoint { int dmy; float x, y, z; };
// How far the rider leans with the beast's back (radians, nose up +). Running and jumping tip the back by up to 33 degrees and the
// rider stays upright; on a wall it stands at 70..80 and dives at -56, where an upright rider would sit inside it.
inline constexpr float BackRest = .4037f;   // the line from dummy 204 to dummy 5 in the standing beast
inline float Lean(float back) noexcept {
    const float a = back < 0 ? -back : back, from = .6f, to = 1.f; if (!(a > from) || a > 1.75f) return 0;
    const float u = a >= to ? 1.f : (a - from) / (to - from); return back * u * u * (3 - 2 * u);
}
inline constexpr SeatPoint Point[Seats] = {{5, -.0166f, -.0222f, .2403f}, {204, -.0129f, -.0548f, .2026f}};

#pragma pack(push, 1)
// Rider -> everyone. serial grows with every ride, so a late packet of an old ride cannot put anybody back.
// aim: how far the rider faces away from the beast's heading, 127 = 180 degrees; fight: it is using its own moves.
// face: the same as a heading in the world (0 = not told, older Cores), so a beast that turns does not turn its rider's aim.
struct Wire { Id beast; U32 serial; U8 kind, seat, side, why; std::int8_t aim; U8 fight; std::int16_t face; };
// Beast owner -> everyone: who holds each seat.
struct Grant { Id rider[Seats]; U32 serial[Seats]; };
#pragma pack(pop)
static_assert(sizeof(Wire) == 20 && sizeof(Grant) == 24);

inline bool Valid(const Wire& w) noexcept {
    return w.kind <= U8(Kind::Off) && w.seat < Seats && w.side < 2 && w.why <= U8(Why::Travel) && w.fight < 2 && w.serial && (w.beast || w.kind == U8(Kind::None));
}
inline std::int8_t Pack(float turn) noexcept { const float x = std::remainder(turn, 6.2831853f) / 3.14159265f * 127.f; return static_cast<std::int8_t>(std::lround(x > 127 ? 127.f : x < -127 ? -127.f : x)); }
inline float Unpack(std::int8_t aim) noexcept { return float(aim) / 127.f * 3.14159265f; }
inline std::int16_t PackFace(float yaw) noexcept { const long x = std::lround(std::remainder(yaw, 6.2831853f) / 3.14159265f * 32000.f); return static_cast<std::int16_t>(x ? x : 1); }
inline float UnpackFace(std::int16_t face) noexcept { return float(face) / 32000.f * 3.14159265f; }
inline bool Newer(U32 a, U32 b) noexcept { return static_cast<std::int32_t>(a - b) > 0; }

// ---- the beast owner's side
struct Owner {
    Id rider[Seats]{}; U32 serial[Seats]{}; Ms heard[Seats]{}; bool sat[Seats]{}, dirty{};   // sat: its rider got the seat and says so; until then the seat is only kept free
    int Sitting() const noexcept { int n = 0; for (int i = 0; i < Seats; ++i) n += rider[i] && sat[i]; return n; }
    void Clear() noexcept { for (int i = 0; i < Seats; ++i) if (rider[i]) { rider[i] = 0; serial[i] = 0; dirty = true; } }
    int Of(Id who) const noexcept { for (int i = 0; i < Seats; ++i) if (who && rider[i] == who) return i; return -1; }
    void Take(Id who, const Wire& w, Id self, bool beastUp, Ms now) noexcept {
        const int at = Of(who); const Kind k = Kind(w.kind);
        if (at >= 0 && Newer(serial[at], w.serial)) return;                       // an old ride's packet
        const bool mine = w.beast == self, wants = mine && (k == Kind::Ask || k == Kind::On || k == Kind::Seated);
        if (at >= 0 && (!wants || !beastUp)) { rider[at] = 0; serial[at] = 0; dirty = true; }
        if (!wants || !beastUp) return;
        if (at >= 0) { if (serial[at] != w.serial) { serial[at] = w.serial; sat[at] = false; dirty = true; } sat[at] |= k != Kind::Ask; heard[at] = now; return; }
        if (k != Kind::Ask) return;                                               // seats are only handed out on a request
        const int seat = !rider[w.seat] ? w.seat : !rider[1 - w.seat] ? 1 - w.seat : -1;
        dirty = true;                                                             // full: the answer is the unchanged list
        if (seat >= 0) { rider[seat] = who; serial[seat] = w.serial; heard[seat] = now; sat[seat] = false; }
    }
    void Tick(bool beastUp, Ms now) noexcept {
        if (!beastUp) { Clear(); return; }
        for (int i = 0; i < Seats; ++i) if (rider[i] && now - heard[i] > SilentMs) { rider[i] = 0; serial[i] = 0; dirty = true; }
    }
    Grant List() const noexcept { Grant g{}; for (int i = 0; i < Seats; ++i) { g.rider[i] = rider[i]; g.serial[i] = serial[i]; } return g; }
};

// ---- the rider's side
struct Rider {
    Kind kind{Kind::None}; Id beast{}; U32 serial{}; U8 seat{}, side{}; Why why{Why::None}; Ms at{}, grantAt{}, freeAt{}; bool dirty{}, turned{};
    std::int8_t aim{}; std::int16_t face{}, faceSent{}; bool fight{};
    // What the grant of this ride says of 兽背庇护: 1 yes, 2 no, 0 an older sender. Yes holds as long as the seat does; the marker and the offers (type 24) count as before.
    U8 cover{}; U32 coverSeq{};
    bool Covered(bool other) const noexcept { return cover == 1 || other; }
    bool Riding() const noexcept { return kind == Kind::On || kind == Kind::Seated; }
    void Go(Kind k, Ms now) noexcept { kind = k; at = now; dirty = true; if (!Riding()) { aim = 0; face = faceSent = 0; fight = false; } }
    // Where it faces and whether it fights: small steps wait for the next beat.
    void Aim(float turn, bool fighting, float world) noexcept {
        const std::int8_t a = Pack(turn); int d = a - aim; d = d > 127 ? d - 254 : d < -127 ? d + 254 : d;
        if (fighting != fight) { fight = fighting; dirty = true; aim = a; } else if (d > 3 || d < -3) { aim = a; turned = true; }
        face = PackFace(world); const float off = std::remainder(UnpackFace(face) - UnpackFace(faceSent), 6.2831853f);
        if (fighting && (off > .05f || off < -.05f)) turned = true;
    }
    // What goes out now: a new state at once, a turn at most every AimMs, else the beat.
    bool Due(Ms now, Ms sent) const noexcept { return serial && (dirty || (Riding() && turned && now - sent >= AimMs) || (kind != Kind::None && now - sent >= BeatMs)); }
    void Sent() noexcept { dirty = turned = false; faceSent = face; }
    bool Ask(Id who, int wantSeat, int fromSide, Ms now) noexcept {
        if (kind != Kind::None || !who || now < freeAt) return false;
        if (!++serial) ++serial;
        beast = who; seat = U8(wantSeat & 1); side = U8(fromSide & 1); why = Why::None; grantAt = 0; cover = 0; coverSeq = 0; Go(Kind::Ask, now); return true;
    }
    void Leave(Why w, int toSide, Ms now) noexcept {
        if (kind == Kind::Ask) { why = w; beast = 0; freeAt = now + AgainMs; Go(Kind::None, now); }
        else if (Riding()) { why = w; side = U8(toSide & 1); Go(Kind::Off, now); }
    }
    void Take(Id from, const Grant& g, Id self, Ms now, U8 back = 0, U32 seq = 0) noexcept {
        if (from != beast || (kind != Kind::Ask && !Riding())) return;
        int at_ = -1; for (int i = 0; i < Seats; ++i) if (g.rider[i] == self && g.serial[i] == serial) at_ = i;
        if (at_ >= 0) {
            grantAt = now;
            if (kind == Kind::Ask) { seat = U8(at_); Go(Kind::On, now); }
            if ((back == 1 || back == 2) && (!cover || Newer(seq, coverSeq))) {
                cover = back; coverSeq = seq;
            }
            return;
        }
        if (kind == Kind::Ask) { bool full = true; for (int i = 0; i < Seats; ++i) full = full && g.rider[i] && g.rider[i] != self; if (full) Leave(Why::Refused, side, now); }
        else if (now - at > SilentMs) Leave(Why::BeastGone, side, now);           // the owner dropped us and it is not a packet in flight
    }
    // beastUp: this machine still sees that beast transformed and alive; ok: the rider is alive and in control of itself
    void Tick(bool beastUp, bool alive, bool knocked, Ms now) noexcept {
        if (kind == Kind::Ask) { if (!beastUp || !alive) Leave(alive ? Why::BeastGone : Why::Down, side, now); else if (now - at > AskMs) Leave(Why::Silent, side, now); return; }
        if (Riding()) {
            if (!alive) Leave(Why::Down, side, now); else if (!beastUp) Leave(Why::BeastGone, side, now); else if (knocked) Leave(Why::Knocked, side, now);
            else if (grantAt && now - grantAt > SilentMs) Leave(Why::Silent, side, now);
            else if (kind == Kind::On && now - at >= OnMs) Go(Kind::Seated, now);
            return;
        }
        if (kind == Kind::Off && now - at >= (why == Why::Key ? OffMs : 0)) { beast = 0; freeAt = now + AgainMs; Go(Kind::None, now); }
    }
    Wire Message() const noexcept { return {beast, serial, U8(kind), seat, side, U8(why), aim, U8(fight ? 1 : 0), face}; }
};

// ---- asking the game whether the clips are there. The character's animations can still be loading when the first question is put,
// and the answer is then "none":  three of nine logs, no riding for the rest of the session. So "no" is only the answer for now.
struct Asking {
    bool ok{}; Ms at{}; U32 tries{};
    bool Due(Ms now) const noexcept { return !ok && (!tries || now - at >= 500); }
    bool Take(bool all, Ms now) noexcept { at = now; ++tries; ok = all; return ok || tries == 1 || tries == 20 || tries % 600 == 0; }   // true: worth a line in the log
};

// ---- a teammate as this machine shows it
struct Copy {
    Wire w{}; Ms at{}, heard{}; bool any{};
    void Take(const Wire& m, Ms now) noexcept {
        if (!Valid(m)) return; if (any && now - heard > SilentMs) any = false;                      // nothing older is still on its way, and a game started anew counts from 1 again
        if (any && Newer(w.serial, m.serial)) return;
        if (any && m.serial == w.serial && m.kind < w.kind && m.kind != U8(Kind::None)) return;   // out of order inside one ride
        if (any && m.serial == w.serial && w.kind == U8(Kind::None)) { heard = now; return; }       // this ride is over
        if (!any || m.kind != w.kind || m.serial != w.serial) at = now;
        w = m; heard = now; any = true;
    }
    bool Shown(Ms now) const noexcept { return any && now - heard <= SilentMs && (w.kind == U8(Kind::On) || w.kind == U8(Kind::Seated)); }
};

// ---- where the rider is while getting on and off: 0 = on the ground, 1 = in the seat
inline float Smooth(float u) noexcept { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); }
// The clips were made for a character that reaches the seat in 0.3 s and the ground in 0.67 s (the approved preview); a start
// farther away than the clip's own 1.75 m takes a little longer.
inline constexpr float OffMoveMs = 670.f, SideM = 1.2f, StepM = 1.75f, HeadM = 1.3f;
inline float Span(float metres) noexcept { const float x = metres - StepM; return 300.f + (x > 0 ? (x > 2.5f ? 2.5f : x) * 100.f : 0.f); }
inline float Along(bool off, float t, float span) noexcept { return off ? 1 - Smooth(t / OffMoveMs) : Smooth(t / span); }
inline float Hop(float u, float metres) noexcept { return 4 * u * (1 - u) * (metres > StepM ? .12f * (metres - StepM) : 0.f); }   // a longer jump arcs a little

// What the upper body shows of a turn: all of it up to MaxTwist. Behind that it stays on the side it is on until the other
// side is clearly nearer, so an aim around straight behind does not throw it from one side to the other.
inline constexpr float MaxTwist = 1.9f, SwapTwist = 2.6f;
inline float Twist(float turn, float now) noexcept {
    const float t = std::remainder(turn, 6.2831853f), a = std::fabs(t);
    if (a <= MaxTwist) return t;
    const bool left = t < 0, was = now < 0, keep = left != was && std::fabs(now) > .5f && a > SwapTwist;
    return (keep ? was : left) ? -MaxTwist : MaxTwist;
}
// Toward `to` along the shorter way, at most `most` radians.
inline float Toward(float from, float to, float most) noexcept {
    const float d = std::remainder(to - from, 6.2831853f); return std::remainder(from + (d > most ? most : d < -most ? -most : d), 6.2831853f);
}
// One frame of facing. turn: from the beast's heading; swung: how far the beast itself has turned since the last frame. An aiming
// rider keeps its heading in the world while the beast turns under it: a shot leaves along the facing and the game corrects
inline float Swing(float turn, float to, float swung, bool steady, float rate, float dt) noexcept {
    if (steady) turn = std::remainder(turn - swung, 6.2831853f);
    const float far_ = std::fabs(std::remainder(to - turn, 6.2831853f)), soft = dt < .05f ? far_ * dt / .05f : far_;
    return Toward(turn, to, rate * dt < soft + .002f ? rate * dt : soft + .002f);
}
// Where a shot goes. From a back 3 m up the target is below and beside the line the hand points along, so toward a target it leaves
// straight at it, up to SideAim off the facing; without one it drops to chest height LevelM ahead instead of passing over everyone.
struct Dir { float x, y, z; };
inline constexpr float SideAim = .7854f, DownAim = 1.309f, UpAim = 1.0472f, LevelM = 14.f, ChestM = 1.2f, MaxSlope = .3f;
inline bool ShotAt(const Dir& way, float faceX, float faceZ, Dir& out) noexcept {   // way: from the hand to the target
    const float flat = std::sqrt(way.x * way.x + way.z * way.z), face = std::sqrt(faceX * faceX + faceZ * faceZ);
    if (!(face > .01f) || !(flat + std::fabs(way.y) > .3f) || !(flat < 300)) return false;
    float x = faceX / face, z = faceZ / face;
    if (flat > .3f) { if ((way.x * x + way.z * z) / flat < std::cos(SideAim)) return false; x = way.x / flat; z = way.z / flat; }
    float up = std::atan2(way.y, flat); up = up > UpAim ? UpAim : up < -DownAim ? -DownAim : up;
    out = {x * std::cos(up), std::sin(up), z * std::cos(up)}; return true;
}
inline bool ShotLevel(const Dir& native, float height, Dir& out) noexcept {          // height: the hand above the beast's feet
    const float flat = std::sqrt(native.x * native.x + native.z * native.z); float slope = (height - ChestM) / LevelM; slope = slope > MaxSlope ? MaxSlope : slope;
    if (!(flat > .5f) || !(slope > 0) || native.y > .02f || -native.y / flat >= slope) return false;   // the player aims up, or lower already
    const float n = std::sqrt(1 + slope * slope); out = {native.x / flat / n, -slope / n, native.z / flat / n}; return true;
}
// When the own moves run. Every press, a locked target or a move still playing keeps them on; CalmMs after the last of those
// the rider goes back to holding on. Until then it goes on facing where it aims.
inline constexpr Ms CalmMs = 2500;
struct Fight {
    bool on{}; Ms last{};
    void Tick(bool seated, bool wants, bool acting, Ms now) noexcept {
        if (!seated) { *this = Fight{}; return; }
        if (wants || (on && acting)) last = now;
        if (wants) on = true; else if (on && now - last > CalmMs) on = false;
    }
};
struct Hurting {
    U32 hp{}, cap{}; float lost{}; Ms at{}; bool hit{};   // cap: a new maximum (level, gear, area) takes health along, that is no blow
    void Tick(U32 now_, U32 most, Ms now) noexcept {
        hit = false;
        if (cap != most) { cap = most; hp = now_; return; }
        if (now_ < hp && most) { if (now - at > 1000) lost = 0; const float part = float(hp - now_) / float(most); lost += part; at = now; hit = lost >= .02f; }
        hp = now_;
    }
};
}
