// 执行者's beast is its own character: every PlayerIns has a hidden c0010 (CSChrMajyuuModule, modules+0x190; +0x20 = transformed).
// NR has no player riding (the c0000 graph lost its Ride states), so the riders are ordinary characters that this machine
// places on the beast's back on every frame, playing seven clips per seat (a00.tae 108000..108013) through the AnimeTest helper.
//   Seat      dummy 5 / 204 (both on Spine2) of this machine's copy of the beast + a fixed offset
//   Placing   the marker warp on every frame (nr-place-character-every-frame). The pose read here is one frame old when the
//             character shows up, so the seat is carried on by its own last step
//   On / off  the interact key tapped near a beast (the game's own prompt line shows 坐到背上); jump or roll gets off. The beast
//   Fighting  坐着打: a press or a locked target ends the seat clip, the character's ordinary moves run and the pose keeps it seated
//             (BeastRideSit.h, BeastRideBody.inc). The character turns to its aim, the legs stay on the beast. 2.5 s later it holds on again
//   Aiming    toward the lock, the enemy the game picked, else where the camera looks; held in the world while the beast turns, since a shot
//             leaves along the facing. Shots drop from the high seat to the target
//   Leaning   on a wall the pose leans with the beast's back: the warp's own pitch never shows on a character ( v2 log)
//   Camera    the seat goes up and down 1.1 m in a sprint: the follow camera takes the beast's feet and the beast's distance
//   Shelter   兽背庇护 ( BeastShelter.h): a third node of the beast's owner. Its riders keep a tenth of every hit and of the night rain, the
//             beast takes the rest of the hits, and every rider makes the change 10 s longer
//   Carry     叼起倒地队友 and 衔剑 ( BeastCarry.h / .inc): the beast takes a downed teammate in its mouth, whose seconds stand still there;
//             a third node gives the beast the sword moves
//   King      王狼合体 ( BeastKing.h / .inc / Play.inc): allies on the back press their ultimate and become its extra heads
//             machine reads it off its copy of that player) opens the back, 踢墙跳跃 (local) lets c9997.hks wall jump. That script runs
//             on the beast and cannot see its owner's effects, so the same marker is put on the beast
// Everything runs after the game update (UpdateHook), outside TickImpl (which skips frames above 64 fps), in its own SEH:
// three faults switch riding off and nothing else.
#include "BeastRide.h"
#include "BeastRideSit.h"
#include "BeastShelter.h"
#include "BeastCarry.h"
#include "BeastKing.h"
#include "AllyToss.h"
#ifndef ELDENNR_BEAST_RIDE_TEST
#define ELDENNR_BEAST_RIDE_TEST 0
#endif
namespace beast_ride {
namespace SN = ::sinner_native;
namespace PC = ::player_clone;
using Position = SN::Position;

// ---- natives (NR 9545e873)
inline constexpr UP kModuleVtable = 0x2c13008, kBeastOfRva = 0x457e50, kFaceRva = 0x3d5ed0, kFaceBodyRva = 0x39ccc0, kKeyHeldRva = 0x3e90d0;
inline constexpr UP kFarRva = 0x458040, kPointRva = SN::PositionRva;
inline constexpr UP kFarCallRva = 0x372a3b, kPointCallRva = 0x372a8e;                  // in the follow camera's update 0x372800
struct NativeGuard { UP rva; U32 n; U8 b[36]; };
inline constexpr NativeGuard kGuards[] = {
    {kBeastOfRva, 24, {0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xdb,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x38,0x8b,0x41,0x10,0x89,0x44,0x24}},
    {kFaceRva, 9, {0x48,0x8b,0x49,0x60,0xe9,0xe7,0x6d,0xfc,0xff}},
    {kFaceBodyRva, 20, {0x48,0x8b,0x41,0x10,0x48,0x8b,0x88,0xb8,0x01,0x00,0x00,0x48,0x8b,0x49,0x68,0xe9,0xbc,0xaf,0x0c,0x00}},
    {kKeyHeldRva, 24, {0x83,0xfa,0x12,0x7d,0x0d,0x48,0x63,0xc2,0xf3,0x0f,0x10,0x84,0x81,0xb8,0x00,0x00,0x00,0xc3,0x0f,0x57,0xc0,0xc3,0x48,0x8d}},
};
inline constexpr NativeGuard kCameraGuards[] = {
    {kFarRva, 24, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x40,0x32,0xff,0x48,0x83,0xc1}},
    {0x372a22, 36, {0x88,0x83,0x00,0x05,0x00,0x00,0x48,0x8b,0x87,0xb8,0x01,0x00,0x00,0x48,0x8b,0x88,0x90,0x01,0x00,0x00,0x48,0x85,0xc9,0x74,0x07,0xe8,0x00,0x56,0x0e,0x00,0xeb,0x02,0x32,0xc0,0x88,0x83}},
    {0x372a74, 31, {0x0f,0x10,0x83,0x20,0x01,0x00,0x00,0x48,0x8d,0x55,0x00,0x49,0x8b,0xcf,0x44,0x0f,0x10,0x8b,0x30,0x01,0x00,0x00,0x0f,0x29,0x45,0x10,0xe8,0xcd,0xe3,0x05,0x00}},
};
inline constexpr U8 kFarCall[] = {0xe8,0x00,0x56,0x0e,0x00}, kPointCall[] = {0xe8,0xcd,0xe3,0x05,0x00};
template <std::size_t K> inline UP FirstBad(const NativeGuard (&g)[K]) noexcept {
    __try { for (const auto& x : g) if (!SN::Same(x.rva, x.b, x.n)) return x.rva; return 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}

inline constexpr U32 kRideNode = 1262540u, kWallNode = 1262541u;   // 天赋树 markers (reg/marker-definitions.json)
inline constexpr U32 kShelterNode = 1264118u, kGuard = 1264119u, kMore[Seats] = {1264120u, 1264121u};   // 兽背庇护: marker, the rider's row (3 s), on the beast: +10 / +20 s (c9997.hks)
// ---- clips: 108000 + seat * 7 + k. 101013 (OffL) lands on the beast's right, 101012 (OffR) on its left.
enum Clip : int { CNone = -1, CIdle = 0, CSprint, COnL, COnR, COffL, COffR, CHit };
inline constexpr U32 kFirstClip = 108000u, kClipsPerSeat = 7;
inline constexpr float kClipMs[kClipsPerSeat] = {3000, 700, 2000, 2000, 1867, 1867, 1000};
inline constexpr float kOnClipMs = 1850, kPi = 3.14159265f;
inline constexpr U32 ClipId(int seat, int k) noexcept { return kFirstClip + U32(seat) * kClipsPerSeat + U32(k); }

inline Ms Clock() noexcept {   // GetTickCount64 steps by 15.6 ms: too coarse to move a character by
    static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c{}; QueryPerformanceCounter(&c);
    return Ms(c.QuadPart / f.QuadPart) * 1000 + Ms(c.QuadPart % f.QuadPart) * 1000 / Ms(f.QuadPart);
}
inline UP Module(UP chr) noexcept {
    const UP mods = chr ? Read<UP>(chr + 0x1b8) : 0, m = mods ? Read<UP>(mods + 0x190) : 0;
    return m && Read<UP>(m) == imageBase + kModuleVtable ? m : 0;
}
inline bool Changed(UP chr) noexcept { const UP m = Module(chr); return m && Read<U8>(m + 0x20) != 0; }
inline UP BeastOf(UP chr) noexcept { const UP m = Module(chr); return m ? Fn<UP(__fastcall*)(UP)>(kBeastOfRva)(m) : 0; }
inline float Held(UP chr, int key) noexcept {   // seconds the key has been down; 0 = up
    const UP mods = Read<UP>(chr + 0x1b8), req = mods ? Read<UP>(mods + 0x80) : 0; const float v = req ? Read<float>(req + 0xb8 + UP(key) * 4) : 0.f;
    return std::isfinite(v) && v > 0 ? v : 0.f;
}
// An attack key or the item key is down. With 交互键 held the game files no request for R1 / R2 / L1 / L2 (0x3b7655: on a pad they are two-handing, 绝招 and
// 技艺 then), so Held says 0 for them; their own times (+0x100, from the bits at +0x48) go on. The native prompt drops its press on the same keys (0xf714a0).
inline bool Struck(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), req = mods ? Read<UP>(mods + 0x80) : 0; if (!req) return false;
    for (int k = 0; k < 4; ++k) if (Held(chr, k) > 0 || Read<float>(req + 0x100 + UP(k) * 4) > 0) return true;
    return Held(chr, 7) > 0;
}
inline bool Pressed(UP chr, int key) noexcept {   // one attack key, whatever else is held
    const UP mods = Read<UP>(chr + 0x1b8), req = mods ? Read<UP>(mods + 0x80) : 0; return req && (Held(chr, key) > 0 || Read<float>(req + 0x100 + UP(key) * 4) > 0);
}
inline bool Seat(UP beast, int seat, Position& out) noexcept {
    alignas(16) PC::Mat4 m{}; const int id = Point[seat].dmy; const SeatPoint& p = Point[seat];
    if (!Fn<bool(__fastcall*)(void*, const int*, PC::Mat4*)>(PC::kDmyMatrixRva)(reinterpret_cast<void*>(beast), &id, &m)) return false;
    out = {m.m[3][0] + p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0], m.m[3][1] + p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1],
           m.m[3][2] + p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2], 1.f};
    return SN::Finite(out);
}
// The slope of the beast's back against its standing pose, nose up +.
inline float Back(UP beast, float yaw) noexcept {
    Position at[Seats]{};
    for (int k = 0; k < Seats; ++k) {
        alignas(16) PC::Mat4 m{}; const int id = Point[k].dmy; if (!Fn<bool(__fastcall*)(void*, const int*, PC::Mat4*)>(PC::kDmyMatrixRva)(reinterpret_cast<void*>(beast), &id, &m)) return 0;
        at[k] = {m.m[3][0], m.m[3][1], m.m[3][2], 1.f}; if (!SN::Finite(at[k])) return 0;
    }
    const float x = at[0].x - at[1].x, z = at[0].z - at[1].z;
    return std::remainder(std::atan2(at[0].y - at[1].y, x * std::sin(yaw) + z * std::cos(yaw)) - BackRest, 2 * 3.14159265f);
}
inline float Dist(const Position& a, const Position& b) noexcept { const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return std::sqrt(x * x + y * y + z * z); }
inline float Flat(const Position& a, const Position& b) noexcept { const float x = a.x - b.x, z = a.z - b.z; return std::sqrt(x * x + z * z); }
inline Position Mix(const Position& a, const Position& b, float u) noexcept { return {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u, 1.f}; }
inline float Heading(UP chr) noexcept { return Flip(SN::Yaw(chr)); }
// Where p is in the beast's frame: ahead and to its right. yaw: its heading, so forward = (sin yaw, cos yaw), right = (cos yaw, -sin yaw).
struct Around { float ahead{}, right{}; };
inline Around From(const Position& beast, float yaw, const Position& p) noexcept {
    const float x = p.x - beast.x, z = p.z - beast.z, n = std::sin(yaw), c = std::cos(yaw); return {x * n + z * c, x * c - z * n};
}


// one while another plays swaps the two W_AnimeTest slots, i.e. it blends; sinner_native::Action waits for an idle helper.
inline UP Helper(const SN::Identity& t) noexcept {
    if (!t.behavior || Read<UP>(t.behavior + 8) != t.actor) return 0;
    const UP h = t.behavior + 0x1800; return Read<UP>(h + 8) == t.actor ? h : 0;
}
inline bool Playing(const SN::Identity& t, U32 id) noexcept { const UP h = Helper(t); return h && Read<U32>(h + 0x14) == 2 && Read<U32>(h + 0x24) == id; }
inline bool Ours(const SN::Identity& t) noexcept {
    const UP h = Helper(t); return h && Read<U32>(h + 0x14) == 2 && Read<U32>(h + 0x24) - kFirstClip < U32(Seats) * kClipsPerSeat;
}
inline bool Has(const SN::Identity& t, U32 id) noexcept { return t.behavior && SN::ActionIndex(t.behavior, id) >= 0; }
inline bool Play(const SN::Identity& t, U32 id, bool loop) noexcept {
    const UP h = Helper(t); if (!h || (Read<U8>(t.actor + 0x551) & 1) || !Has(t, id)) return false;
    if (!SN::SetValue(h + 0x24, id) || !SN::SetBit(h + 0x34, 0xff, false) || (loop && !SN::SetBit(h + 0x34, 1, true))) return false;
    return Fn<bool(__fastcall*)(void*)>(SN::ActionStartRva)(reinterpret_cast<void*>(h));
}
inline void Stop(const SN::Identity& t) noexcept {
    const UP h = Helper(t); if (!h) return;
    Fn<void(__fastcall*)(void*)>(SN::ActionStopRva)(reinterpret_cast<void*>(h)); (void)SN::SetBit(h + 0x34, 0xff, false);
}
// Character hit off (terrain only): the switch player_clone uses. Nothing can hit such a character, so it only stands in for body::NoPush where that is not to be had.
inline bool HitOff(UP chr, bool off) noexcept {
    const UP ctrl = Read<UP>(chr + 0x60);
    if (Read<UP>(chr) != imageBase + SN::PlayerVtable || !ctrl || Read<UP>(ctrl) != imageBase + PC::kPlayerCtrlVtable || Read<UP>(ctrl + 0x10) != chr || !Read<UP>(ctrl + 0x28)) return false;
    if (((Read<U32>(ctrl + 0xF8) & 1u) != 0) == off) return true;
    Fn<void(__fastcall*)(void*, U8)>(PC::kHitEnableRva)(reinterpret_cast<void*>(ctrl), U8(off ? 0 : 1));
    Fn<void(__fastcall*)(void*)>(PC::kCollisionRefreshRva)(reinterpret_cast<void*>(ctrl)); return true;
}

#include "BeastRideBody.inc"

// ---- one character on a beast, as this machine shows it
struct Rig {
    UP world{}, ctrl{}, behavior{}, mount{}; Id mountId{};
    Position origin{}, last{}, ground{}; bool sent{}, supported{}; Ms sample{}; std::uint64_t asked[4]{}; float duck{}, back{}, duckMax{}, backMax{}; bool past{};   // past: a wall stood between them when it got on
    UP chr{}; std::uint64_t handle{}; U32 serial{}; int seat{}, side{}; bool leaving{}, landed{}, off{}, stepped{}, fast{};
    Ms start{}, offAt{}; float span{300}, metres{}, bulge{}; Position from{}, seatWas{}; Ms seatAt{};
    int clip{CNone}; bool played{}; Ms clipAt{}, wantAt{}, tryAt{}, brokeAt{}, takenAt{}; U32 broke{};
    Hurting pain{}; Ms hitUntil{}; bool knocked{}, held{}; U32 hits{};
    Fight fight{}; int anim{-1}; bool acting{};
    float weight{}, act{}, turn{}, twist{}, sprint{}, idle{}, run{}, yawWas{}, gap{};
    float speed{}, low{}, lowWas{}, lean{}, leanMax{}, turnMax{}; Position beastWas{};
    U32 frames{}, warps{}, fought{}; float errSum{}, errMax{}, hMin{99}, hMax{-99}; Ms statAt{};
    Position here{}; Ms hereAt{};   // the seat off the beast's point, when it was last there
    const char* stop{};   // which check ended it, for the log
};
// What the rider itself is doing: known here for the local player, taken from its messages for everyone else.
// steady: the turn is worked out against this machine's beast on every frame, so it holds a heading in the world.
struct Order { bool fight{}, aimed{}, steady{}; float turn{}; };
inline U32 logs{};
inline bool Quiet() noexcept { return ++logs > 600; }

#include "BeastRideSafety.inc"

inline void Release(Rig& r, UP world, const char* why) noexcept {
    if (!r.chr) return;
    body::Mark(r.chr, false); body::Hide(r.chr);
    safety::Restore(r, world);
    if (!Quiet()) Log("BEAST_RIDE_FREE|chr=%p|seat=%d|why=%s|stop=%s|after_ms=%u|broke=%u|frames=%u|warps=%u|duck_max=%.2f|back_max=%.2f", reinterpret_cast<void*>(r.chr), r.seat, why, r.stop ? r.stop : "-", unsigned(Clock() - r.start), r.broke, r.frames, r.warps, double(r.duckMax), double(r.backMax));
    r = Rig{};
}
inline void Stats(Rig& r, Ms now, bool last) noexcept {
    if (!r.frames || (!last && now - r.statAt < 5000)) return;
    const auto l = body::Seen(r.chr, true); const bool mine = r.chr == LocalPlayer();
    if (!Quiet()) Log("BEAST_RIDE_FIT|chr=%p|seat=%d|frames=%u|placed=%u|err_avg_cm=%.1f|err_max_cm=%.1f|seat_height=%.2f..%.2f|speed=%.1f|clip=%d|fight=%u|anim=%d|turn=%.0f|lean=%.0f|posed=%u|kept=%u|missed=%u|turn_gap=%.0f|upright=%.2f|aim_gap=%.0f|shots=%u|lock=%u|soft=%u|level=%u|shot_off=%.0f|hits=%u|layer=%02x|grab_off=%u|steady=%u", reinterpret_cast<void*>(r.chr), r.seat, r.frames, r.warps,
        double(r.errSum / float(r.frames) * 100), double(r.errMax * 100), double(r.hMin), double(r.hMax), double(r.speed), r.clip, r.fought, r.anim, double(r.turnMax * 57.2958f), double(r.leanMax * 57.2958f), l.wrote, l.kept, l.missed, double(l.gap * 57.2958f), double(l.upright),
        double(r.gap * 57.2958f), mine ? body::shots.all.exchange(0) : 0u, mine ? body::shots.locked.exchange(0) : 0u, mine ? body::shots.soft.exchange(0) : 0u, mine ? body::shots.flat.exchange(0) : 0u, mine ? double(body::shots.off.exchange(0.f) * 57.2958f) : 0., r.hits, body::Layer(r.chr), unsigned(r.held), body::steady.exchange(0));
    r.leanMax = r.turnMax = r.gap = 0; r.frames = r.warps = r.fought = r.hits = 0; r.errSum = r.errMax = 0; r.hMin = 99; r.hMax = -99; r.statAt = now;
}
// Which clip should be playing, and keep it playing.
inline void Clips(Rig& r, const SN::Identity& t, Ms now, bool lowest) noexcept {
    const float since = float(now - r.clipAt);
    if (r.clip != CNone && r.played && !Playing(t, ClipId(r.seat, r.clip))) {
        const bool loop = r.clip == CIdle || r.clip == CSprint;
        if (loop || since < kClipMs[r.clip] - 100) {                                    // something else took the character
            if (now - r.brokeAt > 2000) r.broke = 0;
            r.brokeAt = r.takenAt = now; ++r.broke;
            if (!Quiet()) Log("BEAST_RIDE_BROKEN|chr=%p|clip=%d|after_ms=%.0f|lost=%.2f|n=%u|anim=%d", reinterpret_cast<void*>(r.chr), r.clip, double(since), double(r.pain.lost), r.broke, r.anim);
            if (r.broke > 40u) r.knocked = true;
        }
        r.clip = CNone;
    }
    if (r.fight.on && !r.leaving) { if (Ours(t)) Stop(t); r.clip = CNone; r.wantAt = 0; return; }   // its own moves have it
    int want;
    if (r.leaving) want = r.side ? COffL : COffR;
    else if (now - r.start < Ms(kOnClipMs) && !r.takenAt) want = r.side ? COnR : COnL;
    else if (now < r.hitUntil) want = CHit;
    else want = r.fast ? CSprint : CIdle;
    if (want == r.clip) { r.wantAt = 0; return; }
    if (r.leaving && r.clip == CNone && now - r.offAt > 200) return;                    // the way off was broken: do not start it over
    if (want == CSprint && r.clip == CIdle) {                                          // its first frame is the lowest point of the beast's stride
        if (!r.wantAt) r.wantAt = now;
        if (!lowest && now - r.wantAt < 800) return;
    }
    if (now < r.tryAt) return;
    r.played = Play(t, ClipId(r.seat, want), want == CIdle || want == CSprint);
    if (r.played) { r.clip = want; r.clipAt = now; r.wantAt = 0; } else r.tryAt = now + 100;
}
// Where the rider goes for progress u (0 ground, 1 seat). Left (hand 1): from facing the beast, its heading + 90 deg, to its
// heading; the way off ends the same way round, SideM beside the beast (inside its own 1.3 m body, so never in a wall).
struct Pose { Position at; float yaw; };
// bulge: getting on from the front goes round the head, on the rider's side of it.
inline Pose Where(bool leaving, float u, int side, const Position& from, const Position& next, const Position& feet, float yaw, float metres, float bulge = 0) noexcept {
    const float hand = side ? -1.f : 1.f; Position to;
    if (leaving) to = Mix({feet.x - hand * std::cos(yaw) * SideM, feet.y + .2f, feet.z + hand * std::sin(yaw) * SideM, 1.f}, next, u);
    else { to = Mix(from, next, u); to.y += Hop(u, metres); const float w = -hand * bulge * 4 * u * (1 - u); to.x += std::cos(yaw) * w; to.z -= std::sin(yaw) * w; }
    return {to, yaw + hand * (kPi / 2) * (1 - u)};
}
// A move of the character's own is playing (attack, spell, item, a hit it took); standing about and our clips are not one.
inline bool Acting(const SN::Identity& t, int& anim) noexcept {
    anim = ::sinner_invasion::AnimNewest(t.actor); if (anim < 0 || Ours(t)) return false;
    const int k = anim % 1000000; return k >= 1000 && !(k >= int(kFirstClip) && k < int(kFirstClip + U32(Seats) * kClipsPerSeat));
}
inline float Ramp(float v, bool up, float dt, float rise, float fall) noexcept { return std::clamp(v + (up ? dt / rise : -dt / fall), 0.f, 1.f); }
// How the rider sits this frame: everything the pose needs, each value moving on its own.
inline void Sitting(Rig& r, const Order& o, const SN::Identity& t, UP beast, float yaw, float u, bool lowest, float dt, Ms now) noexcept {
    const bool seated = !r.leaving && !r.landed && u >= 1 && (r.fight.on || r.takenAt || now - r.start >= Ms(kOnClipMs) - 200);
    r.weight = Ramp(r.weight, seated, dt, r.fight.on ? .12f : .2f, .15f);
    r.act = Ramp(r.act, r.fight.on || r.clip == CHit, dt, .12f, .3f); r.sprint = Ramp(r.sprint, r.fast, dt, .25f, .25f);
    const bool aims = o.aimed && r.fight.on && !r.leaving; const float to = aims ? o.turn : 0;
    r.turn = Swing(r.turn, to, std::remainder(yaw - r.yawWas, 2 * kPi), aims && o.steady, o.aimed || r.leaving ? 14.f : 5.f, dt); r.yawWas = yaw;
    if (aims && r.acting) r.gap = std::max(r.gap, std::fabs(std::remainder(to - r.turn, 2 * kPi)));
    r.twist += (Twist(r.turn, r.twist) - r.twist) * std::min(1.f, dt / .06f); if (std::fabs(r.turn) > std::fabs(r.turnMax)) r.turnMax = r.turn;
    r.idle = std::fmod(r.idle + dt, pose::IdleS); r.run = std::fmod(r.run + dt, pose::RunS);
    if (lowest && r.fast) { if (r.sprint < .3f) r.run = 0; else { const float e = std::remainder(r.run, pose::RunS); r.run = std::fmod(r.run - e * .3f + pose::RunS, pose::RunS); } }   // the loop starts at the lowest point of the stride
    if (!body::poseOn) return;
    pose::Want w{}; w.seat = r.seat; w.w = Smooth(r.weight); w.act = Smooth(r.act); w.turn = r.turn; w.twist = r.twist; w.lean = r.lean * std::clamp(u, 0.f, 1.f); w.sprint = Smooth(r.sprint); w.idle = r.idle; w.run = r.run;
    body::Show(t, beast, w);
}
inline bool Halt(Rig& r, const char* why) noexcept { r.stop = why; return false; }
// How far a seat can be from the beast's point: 5.5 m when it rears up, 7.2 m of the merged one (x1.3), and more while the beast runs away from the pose of the last frame.
inline constexpr float SeatFarM = 8.f; inline constexpr Ms SeatLostMs = 400;
inline bool SeatNow(Rig& r, const SN::Identity& t, U32 serial, UP beast, int seat, const Position& feet, Ms now, Position& at) noexcept {
    const bool there = Seat(beast, seat, at); const float far_ = there ? Dist(at, feet) : -1.f, most = SeatFarM * king::SizeOf(beast);
    if (there && far_ <= most) { r.here = {at.x - feet.x, at.y - feet.y, at.z - feet.z, 0.f}; r.hereAt = now; return true; }
    const bool wait = r.sent && r.chr == t.actor && r.serial == serial && r.hereAt && now - r.hereAt < SeatLostMs; static U32 said{};
    if (++said <= 60) Log("BEAST_RIDE_SEAT_LOST|chr=%p|there=%u|far=%.2f|most=%.2f|wait=%u", reinterpret_cast<void*>(t.actor), unsigned(there), double(far_), double(most), unsigned(wait));
    if (!wait) return false; at = {feet.x + r.here.x, feet.y + r.here.y, feet.z + r.here.z, 1.f}; return true;
}
// Place the rider for this frame. False always releases this seat, including a completed dismount.
inline bool Drive(Rig& r, UP world, const SN::Reading& me, U32 serial, int seat, int side, bool leaving, UP beast, Ms now, const Order& o) noexcept {
    const auto& t = me.identity; const Position feet = SN::CurrentPoint(beast); const float yaw = Heading(beast);
    Position at{}; if (!SN::Finite(feet) || !std::isfinite(yaw) || !SeatNow(r, t, serial, beast, seat, feet, now, at)) return Halt(r, "seat");
    if (r.chr != t.actor || r.handle != t.handle || r.serial != serial) {
        if (r.chr) Release(r, world, "new");
        if (leaving || (me.local && (Flat(me.point,feet) > ReachM+3.f || std::fabs(me.point.y-feet.y) > ReachUpM+1.f))) return Halt(r, "far");
        (void)body::Hook();
        r.world=world; r.ctrl=t.controller; r.behavior=t.behavior; r.mount=beast; r.mountId=Read<Id>(beast+8);
        r.origin=SN::Placement(t.actor);
        r.chr = t.actor; r.handle = t.handle; r.serial = serial; r.seat = seat; r.side = side; r.start = r.statAt = now; r.pain.hp = me.hp; r.from = me.point; r.stop = nullptr;
        r.metres = Flat(me.point, at); r.span = Span(r.metres); r.beastWas = feet; r.yawWas = yaw; body::Mark(r.chr, true, true);
        const Around a = From(feet, yaw, me.point); if (a.ahead - From(feet, yaw, at).ahead > .8f) r.bulge = std::max(0.f, HeadM - std::fabs(a.right));
        if (!Quiet()) Log("BEAST_RIDE_SIT|chr=%p|beast=%p|seat=%d|side=%d|from_m=%.2f|up_m=%.2f|enabled=%02x", reinterpret_cast<void*>(r.chr), reinterpret_cast<void*>(beast), seat, side, double(r.metres), double(at.y - me.point.y), unsigned(Read<U8>(beast + 0x1f2)));
    }
    if (leaving && !r.leaving) { r.leaving = true; r.side = side; r.offAt = now; Stats(r, now, true); }
    // the beast's speed and the lowest point of its stride
    const float dt = r.seatAt && now > r.seatAt ? float(now - r.seatAt) / 1000.f : 0.f;
    if (dt > 0 && dt < .25f) {
        const float v = Flat(feet, r.beastWas) / dt; if (v < 60) r.speed += (v - r.speed) * std::min(1.f, dt / .15f);
        r.fast = r.fast ? r.speed > 5.5f : r.speed > 7.5f;
    }
    const float height = at.y - feet.y; const bool lowest = r.low < r.lowWas && height >= r.low; r.lowWas = r.low; r.low = height; r.beastWas = feet;
    // carried on by the seat's own last step
    Position next = at;
    if (r.stepped && dt > 0 && dt < .1f && Dist(at, r.seatWas) < 1.5f) next = {at.x * 2 - r.seatWas.x, at.y * 2 - r.seatWas.y, at.z * 2 - r.seatWas.z, 1.f};
    r.seatWas = at; r.seatAt = now; r.stepped = true;
    if (dt > 0) { r.lean += (Lean(Back(beast, yaw)) - r.lean) * std::min(1.f, dt / .05f); if (std::fabs(r.lean) < .003f) r.lean = 0; }
    if (std::fabs(r.lean) > std::fabs(r.leanMax)) r.leanMax = r.lean;
    const float u = Along(r.leaving, float(now - (r.leaving ? r.offAt : r.start)), r.span);
    if (r.leaving && u <= 0) { r.landed = true; return false; }
    // what it does itself, and what is done to it
    r.acting = Acting(t, r.anim); r.pain.Tick(me.hp, me.maximumHp, now); if (r.pain.hit) { ++r.hits; if (now > r.hitUntil) r.hitUntil = now + Ms(kClipMs[CHit]); }
    const bool was = r.fight.on, taken = r.takenAt && now - r.takenAt < 300;
    r.fight.Tick(body::poseOn && !r.leaving && u >= 1 && now - r.start >= 1000, o.fight || taken, r.acting, now);
    if (r.fight.on != was && !Quiet()) Log("BEAST_RIDE_FIGHT|chr=%p|on=%u|ordered=%u|taken=%u|anim=%d", reinterpret_cast<void*>(r.chr), unsigned(r.fight.on), unsigned(o.fight), unsigned(taken), r.anim);
    if (!r.leaving && u >= 1) {
        const bool thrown = r.anim >= 400000 && r.anim < 500000;                            // took hold of it before it sat, or a machine where it does not sit yet let it
        if (!r.knocked && thrown) { r.knocked = true; if (!Quiet()) Log("BEAST_RIDE_GRABBED|chr=%p|lost=%.2f|anim=%d", reinterpret_cast<void*>(r.chr), double(r.pain.lost), r.anim); }
    }
    if (r.knocked) return Halt(r, "knocked");
    // A copy gets the same seat, worked out on this map, without letting a peer's terrain decide a dismount or a landing.
    const safety::Map map(t.actor); next = safety::Fit(map, r, next, feet, dt);
    if (!r.sent && !r.leaving && me.local) r.past = map.radius && !map.Clear(safety::Map::At(r.from,0,1.7f,0), safety::Map::At(feet,0,2.f,0));
    Pose p = Where(r.leaving, u, r.side, r.from, next, feet, yaw, r.metres, r.bulge);
    if (!r.leaving && u < 1) {
        if (r.past) p.at = u < .5f ? r.from : next;                                                        // never on the way inside the wall
        else if (r.duck > .01f) p.at.y = std::min(p.at.y, std::max(r.from.y, next.y));       // no hop under a low ceiling
    }
    if (me.local && !safety::Supported(map,r,feet,now)) return Halt(r, "no_ground");
    // Getting off never crosses a wall. Getting on asks nothing of the way: it ends at a spot reached from the beast (Fit).
    if (me.local && r.leaving) {
        if (u < 1 && !map.Through(me.point,p.at)) return Halt(r, "wall");
        const auto end = Where(true,0,r.side,r.from,next,feet,yaw,0);
        if (!map.Under(end.at)) return Halt(r, "drop");
    }
    Sitting(r, o, t, beast, yaw, u, lowest, dt < .1f ? dt : .1f, now);
    // Undo only our own change. A pre-existing flag belongs to the game.
    if (!(Read<U32>(t.controller + 0xf8) & body::NoPushBit())) {
        if (!body::NoPush(r.chr,true)) return Halt(r, "push");
        r.off = true;
    }
    r.held = body::NoGrab(r.chr);
    if (!SN::WarpTo(t, p.at, Position{0, Flip(p.yaw + r.turn), 0, 0}, true)) return Halt(r, "warp_refused");
    ++r.warps; r.last=p.at; r.sent=true; (void)body::Level(r.chr); safety::Request(t.controller,r.asked);
    if (!r.leaving && u >= 1) {
        const float e = Dist(me.point, at); r.errSum += e; r.errMax = std::max(r.errMax, e); ++r.frames; if (r.fight.on) ++r.fought; r.hMin = std::min(r.hMin, height); r.hMax = std::max(r.hMax, height);
        Stats(r, now, false);
    }
    Clips(r, t, now, lowest);
    return true;
}

#include "BeastChew.inc"
#include "BeastLaunch.inc"
#include "BeastCarry.inc"
#include "BeastKing.inc"

// ---- this machine
struct Mate { U32 stopped{}, trying{}; Ms triedAt{}; Id id{}; UP chr{}; std::uint64_t handle{}; Copy copy{}; Rig rig{}; Ms openAt{}, shelterAt{}, wordAt{}; U32 wordSeq{}, gauge{}; int said{}, most{}; bool up{}; carry::Told told{}; carry::Haul haul{}; };   // openAt: its player last said that its beast takes riders; word: what it last said of the change (type 24)
struct Local {
    UP world{}, me{}, data{}; Id self{1}; UP beast{}; bool open{}, wall{}; Ms nodeAt{};   // open: others may sit on this player's beast
    Rider rider{}; Owner own{}; Rig rig{}; Mate mates[6]{};
    float actWas{}, jumpWas{}, rollWas{}; bool spoiled{}, pressed{}, offered{}; Ms wishAt{}, wishSeen{}; Id wishOwner{}, wishMount{}; const char* wishFirst{}; Ms scanAt{}, wireAt{}, grantAt{}, badSince{}, pressAt{}; U32 held{}; U32 seq{}; Kind said{}; bool up{};
    bool shelter{}, spoke{}; int mostSent{}; shelter::Tally tally{}; shelter::Ledger ledger{}; shelter::Extra extra{}; Ms guardAt{}, offerAt{}; U32 due{}, borne{};
    carry::Keeper keep{}; carry::Haul haul{}; bool sword{}, tough{}, chew{}; U8 hasSent{}; Ms carryAt{}, swordAt{}, rowAt{}; Id preyWas{}; int moveWas{}; carry::Trigger roar{}; Ms keptAt{};   // 衔剑, 叼起倒地队友
      // 兽背庇护; due: health the beast still has to give
};
inline Local s{};
inline bool dead{}; inline U32 faults{}; inline int state = -1; inline Asking asking{};   // state: -1 not known yet, 0 this game cannot, 1 ready

// ---- camera (the two calls in the follow camera's update). Read by the camera, written by Frame.
struct Cam { std::atomic<bool> on{}; std::atomic<float> weight{}; std::atomic<UP> beast{}; std::atomic<std::uint64_t> handle{}; Position last{}; bool hooked{}; };
inline Cam cam{};
inline bool __fastcall CameraFar(UP module) noexcept {
    const bool own = Fn<bool(__fastcall*)(UP)>(kFarRva)(module);
    return own || (cam.on.load(std::memory_order_relaxed) && module == Module(LocalPlayer()));
}
inline Position* __fastcall CameraPoint(UP chr, Position* out) noexcept {
    Position* r = Fn<Position*(__fastcall*)(UP, Position*)>(kPointRva)(chr, out);
    const float w = cam.weight.load(std::memory_order_relaxed);
    if (chr == LocalPlayer()) toss::See(out);   // 深渊投技: the ally on the sword
    if (w <= 0 || chr != LocalPlayer()) return r;
    __try {
        const UP beast = cam.beast.load(std::memory_order_relaxed);
        if (beast && SN::Resolve(SN::World(), cam.handle.load(std::memory_order_relaxed)) == beast) { const Position p = SN::CurrentPoint(beast); if (SN::Finite(p)) cam.last = king::Lens(p); }
        if (Dist(cam.last, *out) < 12) { const float k = out->w; *out = Mix(*out, cam.last, w); out->w = k; }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return r;
}
inline void Follow(UP beast, bool on, float dt) noexcept {
    if (!on || !beast) { cam.on=false; cam.weight=0; cam.beast=0; cam.handle=0; return; }
    cam.beast = beast; cam.handle = Read<std::uint64_t>(beast + 8);
    cam.weight = std::clamp(cam.weight.load() + dt / .35f, 0.f, 1.f); cam.on = true;
}
inline std::atomic<UP> sheltered{}; inline std::atomic<U32> bled{};
// Ailment HP changes run outside ResolveHit. Observe only the local passenger's actual HP loss,
// never the buildup or the whole periodic total (which also includes the rain and self costs).
namespace ailment {
struct Window { float rate{}, flat{}; };
inline thread_local Window* current{};
inline bool Protected(UP me) noexcept {
    const UP mgr = Read<UP>(me + 0x190); if (!mgr || Read<UP>(mgr + 0x10) != me) return false;
    unsigned guard{};
    for (UP n = Read<UP>(mgr + 8); n && ++guard <= 4096; n = Read<UP>(n + 0x38)) {
        if (Read<U32>(n + 8) != kGuard || (Read<U32>(n + 0x68, ~0u) & 0x800c0003u)) continue;
        const UP row = Read<UP>(n); if (!row) return false;
        // A Core-only update with the old parameter must not send nineteen times a full-damage tick.
        for (int at : {0x147,0x15e,0x258,0x3dc,0x3dd}) if (Read<U8>(row + at) != 5) return false;
        return true;
    }
    return false;
}
inline U8 Observe(UP node, float amount, bool rate) noexcept {
    if (current && amount > 0 && std::isfinite(amount)) {
        const UP row = Read<UP>(node);
        switch (row ? Read<std::uint16_t>(row + 0x156) : 0) {
        case 2: case 5: case 6: case 260: case 437:
            (rate ? current->rate : current->flat) += amount;
        }
    }
    return Fn<U8(__fastcall*)(UP)>(0xea0f70)(node);
}
inline U8 __fastcall Percent(UP node, float v) noexcept { return Observe(node,v,true); }
inline U8 __fastcall Points(UP node, float v) noexcept { return Observe(node,v,false); }
inline void __fastcall Tick(UP module) {
    const UP me = sheltered.load(std::memory_order_acquire);
    const UP mods = me && module && Read<UP>(module + 8) == me ? Read<UP>(me + 0x1b8) : 0;
    const UP battle = mods ? Read<UP>(mods) : 0;
    const U32 hp = battle && Read<UP>(battle + 8) == me && Protected(me) ? Read<U32>(battle + 0x140) : 0;
    const U32 cap = hp ? Read<U32>(battle + 0x144) : 0;
    Window local{}; Window* previous = current;
    current = cap ? &local : nullptr;
    __try { Fn<void(__fastcall*)(UP)>(0x431b30)(module); }
    __finally { current = previous; }
    if (!cap || !(local.rate > 0 || local.flat > 0) || me != sheltered.load() || Read<UP>(battle + 8) != me) return;
    const U32 after = Read<U32>(battle + 0x140,hp);
    const float charge = float(cap) * local.rate * .01f + local.flat;
    if (after < hp && charge >= 1 && charge <= 1000000.f) bled.fetch_add(std::min(hp-after,U32(charge)));
}
// The original calls read only RCX (effect node) and return its attribute in AL.
// At these two sites XMM6 and XMM7 hold the already scaled, positive HP percent / points.
// Pass the corresponding float as the second argument, preserving both nonvolatile registers.
inline bool Prepare(U8* page, std::vector<Patch>& hooks) {
    constexpr U8 attr[] = {0x48,0x8b,0x01,0x48,0x85,0xc0,0x74,0x08,0x0f,0xb6,0x80,0x55,1,0,0,0xc3,0xb0,0xfe,0xc3};
    constexpr U8 check[] = {0x41,0x0f,0x2f,0xf0,0x76,0x12,0x48,0x8b,0xce,0xe8,0xd9,0x4f,0x99,0,
        0x48,0x8b,0x8c,0x24,0xc8,1,0,0,0x88,1,0x41,0x0f,0x2f,0xf8,0x76,0x12,0x48,0x8b,0xce,0xe8,0xc1,0x4f,0x99,0};
    if (!ExactGuard(0xea0f70,attr,sizeof attr) || !ExactGuard(0x50bf89,check,sizeof check)) return false;
    constexpr UP sites[] = {0x3dae57,0x3db0c1,0x50bf92,0x50bfaa};
    constexpr U8 calls[][5] = {{0xe8,0xd4,0x6c,5,0},{0xe8,0x6a,0x6a,5,0},{0xe8,0xd9,0x4f,0x99,0},{0xe8,0xc1,0x4f,0x99,0}};
    for (int i = 0; i < 4; ++i) {
        if (!ExactGuard(sites[i],calls[i],5)) return false;
        Code code;
        if (i == 2) code.bytes({0x0f,0x28,0xce});
        if (i == 3) code.bytes({0x0f,0x28,0xcf});
        code.absolute(i < 2 ? reinterpret_cast<UP>(&Tick) : reinterpret_cast<UP>(i == 2 ? &Percent : &Points));
        U8* target = page + 0x240 + i*0x40;
        std::memcpy(target,code.b.data(),code.b.size());
        auto hook = JumpPatch(imageBase + sites[i],calls[i],5,reinterpret_cast<UP>(target));
        if (!hook.address) return false;
        hook.after[0] = 0xe8; hooks.push_back(std::move(hook));
    }
    return true;
}
} // namespace ailment

inline UP Prepare(std::vector<Patch>& patches) {
    if (const UP bad = FirstBad(kCameraGuards)) return bad;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase); const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase + dos->e_lfanew);
    U8* page = static_cast<U8*>(NearMemory(imageBase, nt->OptionalHeader.SizeOfImage)); if (!page) return 2;
    std::vector<Patch> statusHooks; const bool shareStatus = ailment::Prepare(page,statusHooks);
    Code far_, point; far_.absolute(reinterpret_cast<UP>(&CameraFar)); point.absolute(reinterpret_cast<UP>(&CameraPoint));
    memcpy(page, far_.b.data(), far_.b.size()); memcpy(page + 0x40, point.b.data(), point.b.size());
    Code env, hud; env.absolute(reinterpret_cast<UP>(&body::Env)); hud.absolute(reinterpret_cast<UP>(&body::Draw));
    Code shot; shot.absolute(reinterpret_cast<UP>(&body::Shot));
    memcpy(page + 0x80, env.b.data(), env.b.size()); memcpy(page + 0xC0, hud.b.data(), hud.b.size()); memcpy(page + 0x100, shot.b.data(), shot.b.size());
    Code blow, dart; blow.absolute(reinterpret_cast<UP>(&body::Blow)); dart.absolute(reinterpret_cast<UP>(&body::ShotHit)); memcpy(page + 0x140, blow.b.data(), blow.b.size()); memcpy(page + 0x180, dart.b.data(), dart.b.size());
    Code pace; pace.absolute(reinterpret_cast<UP>(&body::Pace)); memcpy(page + 0x1C0, pace.b.data(), pace.b.size());
    Code grab; grab.absolute(reinterpret_cast<UP>(&body::CanBeGrabbed)); memcpy(page + 0x200, grab.b.data(), grab.b.size());
    DWORD old{}; if (!VirtualProtect(page, 0x10000, PAGE_EXECUTE_READ, &old)) return 3;
    FlushInstructionCache(GetCurrentProcess(), page, 0x240);
    auto a = JumpPatch(imageBase + kFarCallRva, kFarCall, 5, reinterpret_cast<UP>(page)), b = JumpPatch(imageBase + kPointCallRva, kPointCall, 5, reinterpret_cast<UP>(page) + 0x40);
    if (!a.address || !b.address) return 4;
    a.after[0] = b.after[0] = 0xE8; patches.push_back(std::move(a)); patches.push_back(std::move(b));
    // All optional: without the script answers the rider only holds on, without the prompt the key works unannounced, without the shots they fly level.
    if (!FirstBad(body::kGrabGuards) && ExactGuard(body::kGrabCallRva, body::kGrabCall, sizeof body::kGrabCall)) {
        auto h = JumpPatch(imageBase + body::kGrabCallRva, body::kGrabCall, 5, reinterpret_cast<UP>(page) + 0x200);
        if (h.address) { h.after[0] = 0xE8; patches.push_back(std::move(h)); }
    }
    if (ExactGuard(body::kShotCallRva, body::kShotCall, sizeof body::kShotCall) && !FirstBad(body::kShotGuards)) {
        auto p = JumpPatch(imageBase + body::kShotCallRva, body::kShotCall, 5, reinterpret_cast<UP>(page) + 0x100); if (p.address) { p.after[0] = 0xE8; patches.push_back(std::move(p)); body::shotOn = true; }
    }
    if (ExactGuard(body::kEnvEntryRva, body::kEnvEntry, sizeof body::kEnvEntry) && !FirstBad(body::kEnvGuards)) {
        auto p = JumpPatch(imageBase + body::kEnvEntryRva, body::kEnvEntry, 5, reinterpret_cast<UP>(page) + 0x80); if (p.address) { patches.push_back(std::move(p)); body::envOn = true; }
    }
    if (shareStatus) {
        FlushInstructionCache(GetCurrentProcess(),page+0x240,0x100);
        for (auto& hook : statusHooks) patches.push_back(std::move(hook));
    }
    if (::weapon_sell::lineOn.load() && ExactGuard(body::kHudCallRva, body::kHudCall, sizeof body::kHudCall) && !FirstBad(body::kHudGuards)) {
        auto p = JumpPatch(imageBase + body::kHudCallRva, body::kHudCall, 5, reinterpret_cast<UP>(page) + 0xC0); if (p.address) { p.after[0] = 0xE8; patches.push_back(std::move(p)); body::hudOn = true; }
    }
    if (ExactGuard(body::kBlowCallRva, body::kBlowCall, sizeof body::kBlowCall) && ExactGuard(body::kShotHitCallRva, body::kShotHitCall, sizeof body::kShotHitCall)) {   // the beast's own blows and what it holds: both or neither
        auto h = JumpPatch(imageBase + body::kBlowCallRva, body::kBlowCall, 5, reinterpret_cast<UP>(page) + 0x140), t = JumpPatch(imageBase + body::kShotHitCallRva, body::kShotHitCall, 5, reinterpret_cast<UP>(page) + 0x180);
        if (h.address && t.address) { h.after[0] = t.after[0] = 0xE8; patches.push_back(std::move(h)); patches.push_back(std::move(t)); body::ownOn = true; }
    }
    if (!FirstBad(body::kPaceGuards) && ExactGuard(body::kPaceCallRva, body::kPaceCall, sizeof body::kPaceCall)) {   // the stick, for a beast that charges
        auto h = JumpPatch(imageBase + body::kPaceCallRva, body::kPaceCall, 5, reinterpret_cast<UP>(page) + 0x1C0); if (h.address) { h.after[0] = 0xE8; patches.push_back(std::move(h)); body::paceOn = true; }
    }
    body::levelOn = !FirstBad(body::kLevelGuards); body::noPushOn = !FirstBad(body::kNoPushGuards); body::grabOn = !FirstBad(body::kGrabGuards); body::lockOn = !FirstBad(body::kLockGuards); body::hookOn = !FirstBad(body::kRopeGuards); body::voiceOn = !FirstBad(carry::kVoiceGuards); body::humOn = !FirstBad(carry::kHushGuards);
    return 0;
}
inline void Report(UP bad, bool ok) noexcept {
    cam.hooked = !bad && ok; if (!cam.hooked) body::envOn = body::hudOn = body::shotOn = body::ownOn = body::paceOn = false;
    Log("BEAST_MOUTH_READY|soft=%u|grab=%u|own=%u|lock=%u|hook=%u|voice=%u|hum=%u|stand=%u", unsigned(body::noPushOn), unsigned(body::grabOn), unsigned(body::ownOn), unsigned(body::lockOn), unsigned(body::hookOn), unsigned(body::voiceOn), unsigned(body::humOn), unsigned(body::paceOn));
    Log("BEAST_RIDE_CAMERA|installed=%u|guard=%llx|script=%u|prompt=%u|shots=%u|level=%u", unsigned(cam.hooked), static_cast<unsigned long long>(bad), unsigned(body::envOn), unsigned(body::hudOn), unsigned(body::shotOn), unsigned(body::levelOn));
}
bool PromptLine(int id) noexcept { return id >= body::kPromptText && id <= body::kPutText; }
const wchar_t* PromptText(int id) noexcept {   // for a game language whose text file has no such row
#if ELDENNR_BEAST_RIDE_TEST
    if (id == body::kPickText) return L"\u53fc\u8d77"; if (id == body::kPutText) return L"\u653e\u4e0b";   // 叼起 / 放下: the test build comes without the text file
#endif
    return id == body::kPickText ? L"Pick up" : id == body::kPutText ? L"Put down" : L"Climb on";
}

inline Mate* MateOf(Id id, bool make) noexcept {
    Mate* slot{}; for (auto& m : s.mates) { if (m.id == id) return &m; if (!m.id && !slot) slot = &m; }
    if (!make || !slot || !id) return nullptr;
    *slot = Mate{}; slot->id = id; return slot;
}
inline void Scan(Ms now) noexcept {
    if (now - s.scanAt < 200) return; s.scanAt = now;
    static int roster = -1; if (roster < 0) roster = SN::RosterAbi() ? 1 : 0; if (!roster) return;
    UP found[6]{}; Id ids[6]{}; const U32 n = SN::Teammates(s.world, found, 6);
    for (U32 i = 0; i < n; ++i) { ids[i] = SN::SteamOf(found[i]); if (ids[i] && ids[i] != s.self) (void)MateOf(ids[i], true); }
    for (auto& m : s.mates) {
        if (!m.id) continue;
        UP chr{}; for (U32 i = 0; i < n; ++i) if (ids[i] == m.id) chr = found[i];
        const std::uint64_t h = chr ? Read<std::uint64_t>(chr + 8) : 0;
        if (chr != m.chr || h != m.handle) { Release(m.rig, s.world, "copy"); carry::Free(m.haul, s.world, "copy"); m.chr = chr; m.handle = h; }
        if (!chr && (!m.copy.any || now - m.copy.heard > SilentMs)) m = Mate{};
    }
}
inline UP Here(const Mate& m) noexcept { return m.chr && SN::Resolve(s.world, m.handle) == m.chr ? m.chr : 0; }

#if ELDENNR_BEAST_RIDE_TEST
inline void Bear(UP chr, U32 taken, const char* who) noexcept;   // 兽背庇护
inline float Passes(UP chr) noexcept;
#include "BeastRideTest.inc"
#endif
// The beast an id owns right now on this machine, 0 when it is not changed.
// A beast with riders, its player and they themselves move on every frame here (BeastRideBody.inc EveryFrame). This player always does.
inline void Smoothly(Id owner, UP beast, UP rider, Ms now) noexcept {
    body::EveryFrame(beast, now); if (rider && rider != s.me) body::EveryFrame(rider, now);
    for (const auto& m : s.mates) if (m.id && m.id == owner) if (const UP chr = Here(m)) body::EveryFrame(chr, now);
}
inline UP BeastFor(Id id) noexcept {
    if (!id) return 0; if (id == s.self) return s.beast;
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kDog) return trial::Dog();
#endif
    for (const auto& m : s.mates) if (m.id == id) { const UP chr = Here(m); return chr && Changed(chr) ? BeastOf(chr) : 0; }
    return 0;
}
// Whether an id's beast takes riders: its own player holds the node. Two ways to know: the effect on this machine's copy, or its word.
inline bool Open(Id id) noexcept {
    if (id == s.self) return s.open;
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kDog) return true;   // stands for a teammate who holds it
#endif
    for (const auto& m : s.mates) if (m.id == id) { const UP chr = Here(m); return chr && (SN::HasEffect(chr, kRideNode) || (m.openAt && Clock() - m.openAt < 1500)); }
    return false;
}
// Whether an id's beast shelters its riders: the same two ways to know as Open.
inline bool Shelters(Id id) noexcept {
    if (id == s.self) return s.shelter;
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kDog) return true;
#endif
    for (const auto& m : s.mates) if (m.id == id) { const UP chr = Here(m); return chr && (SN::HasEffect(chr, kShelterNode) || (m.shelterAt && Clock() - m.shelterAt < 1500)); }
    return false;
}
inline void Depth(Ms now) noexcept {
    if (now - s.rowAt < 1000) return; s.rowAt = now; const auto& run = ::relic_sys::run;
    const U32 row = run.on && run.mode == 2 && run.level >= carry::kDepthFirst ? carry::kDepthRow + U32(std::min(run.level, carry::kDepthLast) - carry::kDepthFirst) : 0;
    for (U32 x = carry::kDepthRow; x <= carry::kDepthRow + U32(carry::kDepthLast - carry::kDepthFirst); ++x) if (x != row && SN::HasEffect(s.beast, x)) (void)SN::RemoveEffect(s.beast, x);   // a guest hears the room's depth late
    if (!row || SN::HasEffect(s.beast, row)) return;
    SN::ApplyHere(s.beast, row); static U32 said{}; if (++said <= 40) Log("BEAST_DEPTH|level=%d|row=%u|has=%u", run.level, row, unsigned(SN::HasEffect(s.beast, row)));
}
inline void Nodes(UP me, Ms now) noexcept {
    if (!s.beast) { s.open = s.wall = s.shelter = s.sword = s.tough = s.chew = false; s.nodeAt = 0; return; }
    if (s.nodeAt && now - s.nodeAt < 250) return;
    const bool first = !s.nodeAt, open = SN::HasEffect(me, kRideNode), wall = SN::HasEffect(me, kWallNode), shelter = open && SN::HasEffect(me, kShelterNode); s.nodeAt = now;
    if (wall != SN::HasEffect(s.beast, kWallNode)) { if (wall) SN::ApplyHere(s.beast, kWallNode); else (void)SN::RemoveEffect(s.beast, kWallNode); }
    if (first || open != s.open || wall != s.wall || shelter != s.shelter) Log("BEAST_RIDE_NODES|ride=%u|wall=%u|shelter=%u|on_beast=%u", unsigned(open), unsigned(wall), unsigned(shelter), unsigned(SN::HasEffect(s.beast, kWallNode)));
    s.open = open; s.wall = wall; s.shelter = shelter;
    const bool sword = SN::HasEffect(me, carry::kSwordNode), tough = SN::HasEffect(me, carry::kToughNode), chew = SN::HasEffect(me, carry::kChewCard); if (first || sword != s.sword || tough != s.tough || chew != s.chew) Log("BEAST_CARRY_NODES|sword=%u|tough=%u|chew=%u", unsigned(sword), unsigned(tough), unsigned(chew));
    s.sword = sword; s.tough = tough; s.chew = chew; Depth(now);
}
// 衔剑 on every beast this machine shows; a full mouth takes no sword.
inline void Armed(UP beast, bool want) noexcept {
    if (!beast || want == SN::HasEffect(beast, carry::kSwordOn)) return; if (want) SN::ApplyHere(beast, carry::kSwordOn); else (void)SN::RemoveEffect(beast, carry::kSwordOn);
    static U32 said{}; if (++said <= 40) Log("BEAST_SWORD|beast=%p|on=%u|has=%u", reinterpret_cast<void*>(beast), unsigned(want), unsigned(SN::HasEffect(beast, carry::kSwordOn)));
}
// 坚韧兽躯: what the beast deals and takes, and the row its script reads for the longer time. The owner's health is in c0000.hks.
inline void Tough(UP beast, bool want) noexcept {
    if (!beast || want == SN::HasEffect(beast, carry::kToughOn)) return; if (want) SN::ApplyHere(beast, carry::kToughOn); else (void)SN::RemoveEffect(beast, carry::kToughOn);
    static U32 said{}; if (++said <= 40) Log("BEAST_TOUGH|beast=%p|on=%u|has=%u", reinterpret_cast<void*>(beast), unsigned(want), unsigned(SN::HasEffect(beast, carry::kToughOn)));
}
// The ult gauge of a player, 0 when it cannot be read. env(387), which ends the change at 0, is this one in percent.
inline UP Skill(UP chr, float& full) noexcept {
    const UP mods = chr ? Read<UP>(chr + 0x1b8) : 0, skill = mods ? Read<UP>(mods + 0x148) : 0; full = skill && Read<UP>(skill + 8) == chr ? Read<float>(skill + 0x18) : 0.f; return full > 0 && std::isfinite(full) ? skill : 0;
}
// The others' beasts: the script that ends the change runs on each copy, so every machine has to give it the longer time (兽背庇护, 坚韧兽躯).
// How many sat on it is the owner's word, not this machine's count, and so is what is left of the gauge: a copy whose gauge runs down
// at the native pace would leave with its riders while its owner goes on.
inline void Longer(Mate& m, UP beast, Ms now) noexcept {
    if (!beast) { m.most = m.said = 0; m.gauge = 0; m.up = false; return; }
    if (!m.up) { m.up = true; for (const U32 row : kMore) if (SN::HasEffect(beast, row)) (void)SN::RemoveEffect(beast, row); }   // of its last change
    if (!m.wordAt || now - m.wordAt >= 1500) return;
    if (float full{}; m.gauge) if (const UP skill = Skill(m.chr, full)) {
        const float was = Read<float>(skill + 0x14), want = std::max(float(m.gauge) / 100, 1.f) * full / 100;   // at least a second's worth: the next word is on its way
        if (std::isfinite(was) && was + full * .005f < want) { (void)SN::SetValue(skill + 0x14, std::bit_cast<U32>(want)); static U32 said{}; if (++said <= 40) Log("BEAST_GAUGE_COPY|id=%llx|gauge=%.2f->%.2f", m.id, double(was / full * 100), double(want / full * 100)); }
    }
    if (!Shelters(m.id)) return; if (m.said > m.most) m.most = m.said;
    if (!m.most || SN::HasEffect(beast, kMore[m.most - 1])) return;
    SN::ApplyHere(beast, kMore[m.most - 1]); static U32 said{}; if (++said <= 40) Log("BEAST_SHELTER_COPY|id=%llx|riders=%d|row=%u", m.id, m.most, unsigned(SN::HasEffect(beast, kMore[m.most - 1])));
}
// Which clips the beast plays: 3000.. are its claws, 303000.. and on the blade.
inline void Moves() noexcept {
    if (!s.beast) { s.moveWas = 0; return; } const int anim = ::sinner_invasion::AnimNewest(s.beast); if (anim == s.moveWas) return; s.moveWas = anim;
    const int move = anim < 0 ? 0 : anim % 100000; if (move < 3000 || move >= 4000) return;
    static U32 said{}; if (++said <= 120) Log("BEAST_MOVE|anim=%d|sword=%u", anim, unsigned(SN::HasEffect(s.beast, carry::kSwordOn)));
}
inline void Swords(Ms now) noexcept {
    Moves(); if (now - s.swordAt < 100) return; s.swordAt = now;
    if (s.beast) { Armed(s.beast, s.sword && !s.keep.Up()); Tough(s.beast, s.tough); }
    for (auto& m : s.mates) {
        const UP beast = m.id ? BeastFor(m.id) : 0; Longer(m, beast, now); if (!beast) continue;
        Armed(beast, (SN::HasEffect(m.chr, carry::kSwordNode) || m.told.Has(carry::Blade, now)) && !m.told.Shown(now)); Tough(beast, SN::HasEffect(m.chr, carry::kToughNode) || m.told.Has(carry::Hide, now));
    }
}
struct Reach { Id id{}; UP beast{}; int seat{}, side{}; float m{99}; Around at{}; };
inline void Nearer(Reach& best, Id id, const Position& me) noexcept {
    const UP beast = BeastFor(id); if (!beast) return;
    const Position p = SN::CurrentPoint(beast); if (!SN::Finite(p)) return;
    if (Flat(p, me) > ReachM + 6 || std::fabs(p.y - me.y) > ReachUpM) return;
    const float yaw = Heading(beast); const Around a = From(p, yaw, me); Position seat[Seats]{}; float front{}, mid{};
    if (Seat(beast, 0, seat[0]) && Seat(beast, 1, seat[1])) { front = From(p, yaw, seat[0]).ahead; mid = (front + From(p, yaw, seat[1]).ahead) / 2; }
    const float m = Near(a.ahead, a.right, front); if (m > ReachM || m >= best.m) return;
    best = {id, beast, a.ahead >= mid ? 0 : 1, a.right > 0 ? 1 : 0, m, a};
}
inline const char* Name(Why w) noexcept { static const char* const n[] = {"-", "key", "beast_gone", "down", "knocked", "refused", "silent", "travel"}; return U8(w) < 8 ? n[U8(w)] : "?"; }

inline bool Full(Id id) noexcept {   // both seats taken, as far as this machine has heard
    if (id == s.self) return s.own.rider[0] && s.own.rider[1];
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kDog) return trial::dog.own.rider[0] && trial::dog.own.rider[1];
#endif
    int n{}; const Ms now = Clock(); for (const auto& m : s.mates) if (m.id && m.copy.w.beast == id && m.copy.Shown(now)) ++n; return n >= Seats;
}
// Still on the way down from a beast's mouth: that places this character every frame and takes its input filter off at the end. No seat until it stands.
inline bool Lowered(const SN::Identity& t) noexcept {
    const auto same = [&](const carry::Haul& h) { return h.ally == t.actor && h.allyId == t.handle && !h.landed; };
    if (same(s.haul)) return true;
    for (const auto& m : s.mates) if (same(m.haul)) return true;
    return toss::Holds(t.actor);
}
// It stands and only the watch for a fall is left (SettleMs): a seat ends that, before it takes the input filter itself.
inline void Unwatch(const SN::Identity& t, UP world) noexcept {
    const auto end = [&](carry::Haul& h) { if (h.ally == t.actor && h.allyId == t.handle && h.landed) carry::Free(h, world, "rides"); };
    end(s.haul); for (auto& m : s.mates) end(m.haul);
}
// The beast the prompt is about: near enough, a seat left, and this character free to get on.
inline Reach Best(const SN::Reading& me, Ms now) noexcept {
    Reach best{}; if (s.rider.kind != Kind::None || s.beast || !me.hp || carry::Downed(me.identity.actor) || Lowered(me.identity) || now < s.rider.freeAt) return best;
#if ELDENNR_BEAST_RIDE_TEST
    if (!Full(trial::kDog)) Nearer(best, trial::kDog, me.point);
#endif
    for (const auto& m : s.mates) if (m.id && !Full(m.id) && Open(m.id)) Nearer(best, m.id, me.point);
    return best;
}
// Why a teammate's beast is out and there is no prompt: a line whenever the reason changes, so the next report can be read from a log.
inline void Explain(const SN::Reading& me, const Reach& best, bool shown, Ms now) noexcept {
    static U32 lines{}; static Ms at{}; if (lines >= 80 || now - at < 500) return; at = now;
    for (auto& m : s.mates) {
        static U32 last[6]{}; static Ms since[6]{}; const auto i = &m - s.mates; U32& was = last[i]; const UP beast = m.id ? BeastFor(m.id) : 0;
        if (!beast) {   // its player says that the beast is out, and this machine's copy has not changed
            if (!m.id || !m.openAt || now - m.openAt >= 1500) { was = 0; since[i] = 0; continue; }
            if (!since[i]) since[i] = now; if (was == 128u || now - since[i] < 2000) continue; was = 128u; ++lines;
            const UP chr = Here(m), module = chr ? Module(chr) : 0; Log("BEAST_RIDE_MATE_BEAST|beast=%llx|why=80|chr=%u|module=%u|changed=%u|own=%u", m.id, unsigned(chr != 0), unsigned(module != 0), module ? unsigned(Read<U8>(module + 0x20)) : 0u, unsigned(chr && BeastOf(chr)));
            continue;
        }
        since[i] = 0;
        const UP chr = Here(m), p = Read<UP>(imageBase + body::kPromptRva); const bool node = chr && SN::HasEffect(chr, kRideNode); const Position at_ = SN::CurrentPoint(beast);
        const U32 why = (Open(m.id) ? 0u : 1u) | (Full(m.id) ? 2u : 0u) | (s.rider.kind != Kind::None ? 4u : 0u) | (s.beast ? 8u : 0u) | (me.hp ? 0u : 16u) | (best.id == m.id ? 0u : 32u) | (best.id == m.id && !shown ? 64u : 0u) | 256u;
        if (why == was) continue; was = why; ++lines;
        Log("BEAST_RIDE_MATE_BEAST|beast=%llx|why=%x|effect=%u|told=%u|flat=%.1f|up=%.1f|text=%d|shows=%u", m.id, why & 255u, unsigned(node), unsigned(m.openAt && now - m.openAt < 1500), double(Flat(at_, me.point)), double(at_.y - me.point.y),
            p ? Read<int>(p + 0x34) : 0, p ? unsigned(Read<U8>(p + 0x28)) : 0u);
    }
}
// ---- 叼起倒地队友
inline UP Carried(Id id) noexcept {   // the character that is carried, on this machine
    if (!id) return 0; if (id == s.self) return s.me;
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kPrey) return trial::Prey();
#endif
    for (const auto& m : s.mates) if (m.id == id) return Here(m);
    return 0;
}
inline bool Down(Id id, UP chr) noexcept {
#if ELDENNR_BEAST_RIDE_TEST
    if (id == trial::kPrey) return chr != 0;
#endif
    (void)id; return carry::Downed(chr);
}
inline bool Taken(Id id, Ms now) noexcept { for (const auto& m : s.mates) if (m.id && m.told.w.who == id && m.told.Shown(now)) return true; return false; }
struct Prey { Id id{}; float m{99}, turn{}; Around at{}; };
inline void Nearer(Prey& best, Id id, UP chr, const Position& feet, float yaw, Ms now) noexcept {
    if (!chr || !Down(id, chr) || Taken(id, now) || toss::Holds(chr)) return;
    const Position p = SN::CurrentPoint(chr); const float face = Heading(chr); if (!SN::Finite(p) || std::fabs(p.y - feet.y) > carry::ReachUpM) return;
    const Position waist = carry::Place(p, carry::Mul(carry::WaistAt, -1), std::isfinite(face) ? face : 0.f); const Around a = From(feet, yaw, waist); const float m = carry::Reach(a.ahead, a.right);
    if (m > carry::ReachM || m >= best.m) return;
    best = {id, m, std::remainder(std::atan2(waist.x - feet.x, waist.z - feet.z) - yaw, 2 * kPi), a};
    if (std::isfinite(face)) best.turn = std::remainder(face - (yaw + best.turn), 2 * kPi);                 // the ally's heading against the one the beast will have
}
inline bool Tapped(float act, bool other) noexcept {   // the interact key, on its own and short
    if (act > 0 && other) s.spoiled = true; const bool yes = act <= 0 && s.actWas > 0 && s.actWas < .5f && !s.spoiled; if (act <= 0) s.spoiled = false; s.actWas = act; return yes;
}
inline void Mouthful(Ms now) noexcept {   // the changed player's key
    const float act = std::max(Held(s.me, 4), Held(s.beast, 4)); const bool other = Struck(s.me) || Struck(s.beast);
    const bool tapped = Tapped(act, other); s.jumpWas = s.rollWas = 0; Prey best{}; const Position feet = SN::CurrentPoint(s.beast); const float yaw = Heading(s.beast);
    const int anim = ::sinner_invasion::AnimNewest(s.beast), move = anim < 0 ? 0 : anim % 1000000;       // standing and going about, not in the middle of a blow or a leap
    {   // 大狗嚼嚼嚼: the roar key held charges the launch, a short press is the roar as ever
        const bool full = s.chew && s.keep.phase == carry::Phase::Hold; if (full) s.keptAt = now; if (move >= 3000) body::growl = 0;
        body::hound = full || (s.keptAt && now - s.keptAt < 600) ? s.beast : 0;                                                    // a little longer than that: the press the game still remembers must not come out as a roar
        auto did = s.roar.Tick(Pressed(s.me, body::ArmRoar) || Pressed(s.beast, body::ArmRoar), act > 0, full && s.keep.stage != carry::Stage::Fly && std::isfinite(yaw), now);
        if (did == carry::Trigger::Nothing && s.keep.Spent(now)) did = carry::Trigger::Let;
        switch (did) {
        case carry::Trigger::Roar: if (move < 3000) body::growl = now + 250; break;
        case carry::Trigger::Begin: if (s.keep.Charge(now)) Log("BEAST_LAUNCH_CHARGE|ally=%llx|serial=%u", s.keep.who, s.keep.serial); break;
        case carry::Trigger::Let: if (const Ms from = s.keep.at; s.keep.Let(yaw, now)) Log("BEAST_LAUNCH_LET|ally=%llx|held_ms=%u|power=%.2f|yaw=%.0f", s.keep.who, unsigned(now - from), double(s.keep.power / 31.f), double(yaw * 57.2958f));
            else if (s.keep.Ease(now)) { if (move < 3000) body::growl = now + 250; Log("BEAST_LAUNCH_SHORT|ally=%llx|held_ms=%u", s.keep.who, unsigned(now - from)); }                       // too short for a launch: the roar after all
            break;
        case carry::Trigger::Drop: if (s.keep.Ease(now)) Log("BEAST_LAUNCH_EASE|ally=%llx", s.keep.who); break;
        default: break;
        }
        body::still = s.keep.stage == carry::Stage::Charge;
    }
    if (!s.keep.Up() && move < 3000 && SN::Finite(feet) && std::isfinite(yaw)) {
#if ELDENNR_BEAST_RIDE_TEST
        Nearer(best, trial::kPrey, trial::Prey(), feet, yaw, now);
#endif
        for (const auto& m : s.mates) if (m.id) Nearer(best, m.id, Here(m), feet, yaw, now);
    }
    body::offer = s.keep.phase == carry::Phase::Hold ? s.keep.stage == carry::Stage::None ? body::kPutText : 0 : best.id ? body::kPickText : 0;
    if (best.id != s.preyWas) { s.preyWas = best.id; static U32 said{}; if (++said <= 60) { Position mouth{}; const bool seen = carry::Point(s.beast, 306, mouth); Log("BEAST_CARRY_NEAR|ally=%llx|m=%.2f|ahead=%.2f|right=%.2f|mouth_ahead=%.2f|anim=%d|prompt=%u", best.id, double(best.id ? best.m : 0.f), double(best.at.ahead), double(best.at.right), double(seen ? From(feet, yaw, mouth).ahead : 0.f), anim, unsigned(body::hudOn)); } }
    if (!tapped) return;
    if (s.keep.Put(now)) Log("BEAST_CARRY_PUT|ally=%llx|prompt=%u", s.keep.who, unsigned(now - body::drawn.load() < 200));
    else if (best.id && s.keep.Take(best.id, carry::Side(best.turn), now)) Log("BEAST_CARRY_ASK|ally=%llx|m=%.2f|side=%u|serial=%u|prompt=%u", best.id, double(best.m), unsigned(s.keep.side), s.keep.serial, unsigned(now - body::drawn.load() < 200));
}
// Every mouthful this machine shows: its own beast's and the teammates'. Returns the beast that holds the local player.
inline UP Hauls(UP world, Ms now) noexcept {
    UP mine{}; const UP prey = Carried(s.keep.who); s.keep.Tick(s.beast != 0, prey != 0, prey && Down(s.keep.who, prey), now);
    for (const auto& m : s.mates) if (m.id && m.told.w.who == s.keep.who && m.told.Shown(now)) s.keep.Rival(m.id, s.self, now);
    static carry::Phase was{}; if (s.keep.phase != was) { Log("BEAST_CARRY_STATE|%u->%u|why=%s|ally=%llx|serial=%u", unsigned(was), unsigned(s.keep.phase), carry::Name(s.keep.why), s.keep.who, s.keep.serial); was = s.keep.phase; }
    // All of them first: of two beasts on one ally the lower id has it on every machine (Keeper::Rival), and the other lets go before the ally is placed.
    struct Mouth { carry::Haul* h; UP beast, chr; Id owner; SN::Reading r; carry::Phase phase; Ms at; int side; U32 serial; bool lead; const char* why; bool chew; UP lord; /* the player whose beast it is */ carry::Launch let; } all[1 + 6]{}; int n = 0;
    const auto add = [&](carry::Haul& h, bool on, UP beast, Id owner, Id who, carry::Phase phase, Ms at, int side, U32 serial, bool lead, const char* why, bool chew, UP lord, const carry::Launch& let) {
        UP chr = on && beast ? Carried(who) : 0; const auto r = chr ? SN::ReadActor(world, chr) : SN::Reading{}; if (!r.valid || !carry::Holds(phase, now - at, Down(who, chr), let.stage)
            || (!Down(who, chr) && (h.ally != chr || h.allyId != r.identity.handle || h.serial != serial)) || (h.ally != chr && toss::Holds(chr))) chr = 0;   // on its feet and not in this mouth: too late to take it
        all[n++] = {&h, beast, chr, owner, r, phase, at, side, serial, lead, why, chew, lord, let};
    };
    add(s.haul, s.keep.Up(), s.beast, s.self, s.keep.who, s.keep.phase, s.keep.at, s.keep.side, s.keep.serial, true, carry::Name(s.keep.why), s.chew, s.me, s.keep.Now());
    for (auto& m : s.mates) if (m.id) { const auto& w = m.told.w; add(m.haul, m.told.Shown(now), BeastFor(m.id), m.id, w.who, carry::Phase(w.phase), m.told.at, w.side, w.serial, false, "told", (w.chew & 1) != 0, Here(m), carry::LetOf(w)); }
    for (int i = 0; i < n; ++i) for (int k = 0; k < n; ++k) if (all[i].chr && all[k].chr == all[i].chr && all[k].owner < all[i].owner) { all[i].chr = 0; break; }
    for (int i = 0; i < n; ++i) if (!all[i].chr && all[i].h->ally) {
        bool held{}; for (int k = 0; k < n; ++k) held |= all[k].chr == all[i].h->ally; if (held) carry::Free(*all[i].h, world, "rival"); else carry::Finish(*all[i].h, world, all[i].why, now);
    }
    for (int i = 0; i < n; ++i) if (const auto& x = all[i]; x.chr) {
#if ELDENNR_BEAST_RIDE_TEST
        const bool own = x.chr == s.me || x.chr == trial::Prey();
#else
        const bool own = x.chr == s.me;
#endif
        const UP rope = body::Hooked(world, s.me, x.chr); if (rope && !x.h->roped && !x.h->slipped && x.h->ally == x.chr && x.h->serial == x.serial) { carry::Slip(*x.h, rope, now); if (x.lead) s.keep.End(carry::Why::Taken, now); }
        carry::Drive(*x.h, world, x.r, x.beast, x.phase, x.at, x.side, x.serial, x.lead, own, now, x.chew, x.lord, x.let); x.h->roped = rope != 0;   // a hook that was in it before it was taken up does not count
        if (x.chr == s.me && !x.h->landed && !x.h->air.on) mine = x.beast;   // in the air the camera is its own again
    }
    return mine;
}
inline constexpr Ms WishMs = 1200;
inline const char* Unfit(const Rig& rig, UP beast, Id owner) noexcept;
inline void Keys(const SN::Reading& me, Ms now) noexcept {
    if (s.beast) s.wishAt = 0;
    if (s.beast) { if (king::Reigns()) { s.actWas = 0; s.spoiled = false; s.preyWas = 0; body::offer = 0; s.roar = {}; body::hound = 0; body::growl = 0; } else Mouthful(now); return; }   // merged: the mouths are for biting
    s.preyWas = 0; s.roar = {}; body::hound = 0; body::growl = 0;
    const Reach best = Best(me, now); body::offer = best.id ? body::kPromptText : 0;
    const bool shown = body::hudOn && now - body::drawn.load() < 200;
    if (shown != s.offered) { s.offered = shown; static U32 said{}; if (++said <= 40) Log("BEAST_RIDE_PROMPT|shown=%u|beast=%llx|m=%.2f|ahead=%.1f|right=%.1f", unsigned(shown), best.id, double(best.id ? best.m : 0.f), double(best.at.ahead), double(best.at.right)); }
    Explain(me, best, shown, now);
    const float act = Held(s.me, 4), jump = Held(s.me, 6), roll = Held(s.me, 5);
    const bool tapped = Tapped(act, Struck(s.me)), getOff = (jump > 0 && s.jumpWas <= 0) || (roll > 0 && s.rollWas <= 0);
    s.jumpWas = jump; s.rollWas = roll; if (getOff && king::Inside()) { king::LeaveKey(); return; }   // the first press parts the heads, the next one gets off
    if (s.rider.kind == Kind::Seated && getOff && now - s.rig.start > 1800) { s.rider.Leave(Why::Key, s.rig.side, now); return; }
    if (tapped) {
        s.wishAt = 0;
        if (best.id && (!body::hudOn || shown)) {
            s.wishAt = s.wishSeen = now; s.wishOwner = best.id;
            s.wishMount = Read<Id>(best.beast + 8); s.wishFirst = nullptr;
        }
    }
    if (!s.wishAt) return;
    const Ms since = now - s.wishAt;
    // While waiting for a native hold to end, tolerate a gap shorter than the HUD tail.
    // The same beast must be in reach again before we ask. Never buffer past a death or transfer to another beast.
    const bool same = best.id == s.wishOwner && Read<Id>(best.beast + 8) == s.wishMount;
    if (same) s.wishSeen = now;
    const char* const wait = !same ? "gone" : safety::Pending(me.identity) ? "warp" : Unfit(Rig{}, best.beast, best.id);
    if (wait && !s.wishFirst) s.wishFirst = wait;
    if (wait && since < WishMs && (same || (!best.id && now - s.wishSeen < 200 && me.hp && !carry::Downed(s.me)
        && !Lowered(me.identity) && s.rider.kind == Kind::None && !Full(s.wishOwner) && Open(s.wishOwner)
        && BeastFor(s.wishOwner)))) return;
    s.wishAt = 0;
    if (wait) { static U32 said{}; if (++said <= 40) Log("BEAST_RIDE_NOT_ASKED|wait=%s|after_ms=%u|first=%s", wait, unsigned(since), s.wishFirst); return; }
    if (s.rider.Ask(best.id, best.seat, best.side, now)) Log("BEAST_RIDE_ASK|beast=%llx|seat=%d|side=%d|m=%.2f|ahead=%.1f|right=%.1f|serial=%u", best.id, best.seat, best.side, double(best.m), double(best.at.ahead), double(best.at.right), s.rider.serial);
}
// The camera's heading seen from above. Its own axis; which end of it looks forward is read off while the player stands well in front of it.
// With a bow drawn the camera sits at the shoulder and the way from it to the player says nothing.
inline bool CameraYaw(const Position& me, float& yaw) noexcept {
    float at[3]{}, axis[3]{}; if (!::quest::jiahao::CameraBasis(at, axis)) return false;
    float x = me.x - at[0], z = me.z - at[2]; const float far_ = std::sqrt(x * x + z * z), flat = std::sqrt(axis[0] * axis[0] + axis[2] * axis[2]);
    if (far_ > 30 || (far_ < .3f && flat < .2f)) return false;
    static float side = 1.f; const float along = axis[0] * x + axis[2] * z;
    if (far_ > 2 && std::fabs(along) > .7f * flat * far_) side = along < 0 ? -1.f : 1.f;
    if (flat > .2f) { x = axis[0] * side; z = axis[2] * side; }
    yaw = std::atan2(x, z); return true;
}

inline Order Mine(const SN::Reading& me, UP beast, Ms now) noexcept {
    Order o{}; bool press{}; for (const int k : {0, 1, 2, 3, 7, 8, 9, 10, 16, 17}) press |= !king::Mutes(k) && Held(s.me, k) > 0;
    const bool locked = body::Locked(s.me) && !king::Inside(); o.fight = body::envOn && (press || locked);
    if (press && !s.pressed) { s.pressAt = now; s.held = 0; }
    s.pressed = press;
    // The seat clip has the character when the key goes down, so the script would hear of the press too late: say it again.
    if (o.fight && s.rig.chr && !s.rig.acting && now - s.pressAt < 120) s.held |= body::Requests(s.me);
    const int pose_ = s.rig.anim % 1000000; const bool heard = s.rig.acting || (s.rig.anim >= 0 && pose_ >= 100 && pose_ < 200);   // a move began, or the guard is up
    if (s.held && (heard || now - s.pressAt > 450)) { if (!Quiet()) Log("BEAST_RIDE_PRESS|arms=%x|taken=%u|answered=%u|after_ms=%u", s.held, unsigned(heard), body::answered.exchange(0), unsigned(now - s.pressAt)); s.held = 0; }
    body::again = s.rig.fight.on && !heard ? s.held : 0u; body::player = s.me;
    const float yaw = Heading(beast); if (!std::isfinite(yaw)) return o;
    if (locked) {
        const Position goal = Read<Position>(s.me + 0xE0);
        if (SN::Finite(goal) && Flat(goal, me.point) > .3f && Flat(goal, me.point) < 200) { o.aimed = o.steady = true; o.turn = std::remainder(std::atan2(goal.x - me.point.x, goal.z - me.point.z) - yaw, 2 * kPi); return o; }
    }
    float look{}; if (!(press || s.rig.fight.on) || !CameraYaw(me.point, look)) return o;
    // without a lock the game turns an attacker to the enemy it picked; not while a bow is aimed by hand
    Position goal{}; if ((Read<U8>(s.me + 0x1f3) & 6) != 6 && body::Soft(s.me, goal) && Flat(goal, me.point) > .5f) {
        const float to = std::atan2(goal.x - me.point.x, goal.z - me.point.z); if (std::fabs(std::remainder(to - look, 2 * kPi)) < .6f) look = to;
    }
    o.aimed = o.steady = true; o.turn = std::remainder(look - yaw, 2 * kPi); return o;
}
inline Order Theirs(const Wire& w, UP beast) noexcept {
    Order o{}; o.fight = w.fight != 0; const float yaw = w.fight && w.face ? SN::Yaw(beast) : NAN;   // the yaw as the game keeps it, on the wire too
    if (std::isfinite(yaw)) { o.turn = std::remainder(UnpackFace(w.face) - yaw, 2 * kPi); o.aimed = o.steady = true; } else { o.turn = Unpack(w.aim); o.aimed = std::fabs(o.turn) > .03f; }
    return o;
}
// ---- 兽背庇护. Direct hits here, periodic ailment loss in ailment::Tick. No rain or falls.
inline U32 HitBefore(UP module) noexcept {
    const UP me = sheltered.load(std::memory_order_acquire); if (!me || !module || Read<UP>(module + 8) != me || !ailment::Protected(me)) return 0;
    const UP mods = Read<UP>(me + 0x1b8), battle = mods ? Read<UP>(mods) : 0; return battle ? Read<U32>(battle + 0x140) : 0;
}
inline void HitAfter(UP module, U32 was) noexcept {
    if (!was) return; const UP me = Read<UP>(module + 8), mods = me ? Read<UP>(me + 0x1b8) : 0, battle = mods ? Read<UP>(mods) : 0; if (!battle) return;
    const U32 hp = Read<U32>(battle + 0x140, was); if (hp < was) bled.fetch_add(was - hp);
}
// The rider's side: the guard row on this player while it rides a sheltering beast.
inline void Guard(bool on, Ms now) noexcept {
    if (on) {
        if (!s.guardAt) Log("BEAST_SHELTER_ON|beast=%llx|serial=%u", s.rider.beast, s.rider.serial);
        if (now - s.guardAt > shelter::GuardMs || !SN::HasEffect(s.me, kGuard)) { SN::ApplyEffect(s.me, kGuard); s.guardAt = now; }
        sheltered.store(s.me, std::memory_order_release);
    } else if (s.guardAt) { sheltered.store(0); (void)SN::RemoveEffect(s.me, kGuard); s.guardAt = 0; Log("BEAST_SHELTER_OFF|serial=%u|for_beast=%u", s.tally.serial, s.tally.total); }
    s.tally.Ride(on, s.rider.serial, now); if (const U32 lost = bled.exchange(0)) { s.tally.Add(lost, s.rider.beast, s.rider.serial); static U32 said{}; if (++said <= 60) Log("BEAST_SHELTER_HIT|rider_lost=%u|for_beast=%u", lost, s.tally.total); }
}
// What the effects on a character make of a blow: neutralDamageCutRate, SpEffectParam +0x28, one after the other as the game does it (0x5038e2 for the other kinds, same list, same mask).
// On the beast: 707110 x0.3 (always), 15000003 x0.65 (日兽 and the plain form), 15000008 x1.2 (影兽), whatever else it has on
template <class F> inline void Each(UP chr, F&& f) noexcept {
    const UP mgr = chr ? Read<UP>(chr + 0x190) : 0; if (!mgr || Read<UP>(mgr + 0x10) != chr) return; unsigned guard{};
    for (UP n = Read<UP>(mgr + 8); n && ++guard <= 4096; n = Read<UP>(n + 0x38)) if (const UP row = Read<U32>(n + 0x68, ~0u) & 0x800c0003u ? 0 : Read<UP>(n)) f(row, Read<U32>(n + 8));
}
inline float Passes(UP chr) noexcept { float all = 1; Each(chr, [&](UP row, U32) { const float v = Read<float>(row + 0x28, 1.f); if (std::isfinite(v) && v >= 0 && v < 100) all *= v; }); return all; }
inline void Bear(UP chr, U32 taken, const char* who) noexcept {
    const auto r = SN::ReadActor(s.world, chr); if (!r.valid || r.hp <= 1) return;
    const U32 to = shelter::After(r.hp, taken); const bool ok = SN::Hp(r.identity, to); static U32 said{}; if (++said <= 80) Log("BEAST_SHELTER_BEAR|who=%s|taken=%u|hp=%u->%u/%u|ok=%u", who, taken, r.hp, to, r.maximumHp, unsigned(ok));
}
// The owner's side, only while changed: the riders' part comes off the beast and off its owner alike, as a hit on the beast does
// (0x51f31f), and the gauge runs down slower the more riders there were.
inline void Host(UP me, bool rose) noexcept {
    if (rose) { s.extra = {}; s.ledger = {}; s.due = 0; for (const U32 row : kMore) (void)SN::RemoveEffect(s.beast, row); }
    if (!s.beast) { s.due = 0; return; }
    if (s.tough && s.extra.Tough()) Log("BEAST_TOUGH_TIME|left_s=%.1f|gauge=%.1f", double(s.extra.left), double(s.extra.was));
    s.ledger.Seat(s.own);
    if (s.shelter && s.extra.Riders(s.own.Sitting())) {
        SN::ApplyHere(s.beast, kMore[s.extra.most - 1]);
        Log("BEAST_SHELTER_TIME|riders=%d|left_s=%.1f|gauge=%.1f|row=%u", s.extra.most, double(s.extra.left), double(s.extra.was), unsigned(SN::HasEffect(s.beast, kMore[s.extra.most - 1])));
    }
    float full{}; if (const UP skill = Skill(me, full)) {
        const float now_ = Read<float>(skill + 0x14); if (std::isfinite(now_)) { const float g = now_ / full * 100, to = s.extra.Tick(g); if (to != g) (void)SN::SetValue(skill + 0x14, std::bit_cast<U32>(to * full / 100)); }
    }
    if (s.due) {
        const float hide = Passes(s.beast); const U32 part = shelter::Through(s.due, hide); static U32 said{}; if (++said <= 80) Log("BEAST_SHELTER_SHARE|due=%u|passes=%.3f|part=%u", s.due, double(hide), part);
        Bear(s.beast, part, "beast"); Bear(me, part, "owner"); s.borne += part; s.due = 0;
    }
}
#if ELDENNR_BEAST_RIDE_TEST
struct HealthSeen { UP me{}, beast{}; U32 hp{}, most{}, dog{}; Ms at{}; }; inline HealthSeen healthSeen{};
inline void HealthLog(const SN::Reading& r, Ms now) noexcept {
    auto& h = healthSeen; const UP me = r.identity.actor; SN::Reading d{}; if (s.beast) d = SN::ReadActor(s.world, s.beast);
    const U32 step = std::max(1u, r.maximumHp / 50); const auto far_ = [&](U32 a, U32 b, U32 by) { return (a > b ? a - b : b - a) >= by; };
    const bool turned = h.me != me || h.beast != s.beast || h.most != r.maximumHp;
    if (!turned && (now - h.at < 250 || (!far_(h.hp, r.hp, step) && !(d.valid && far_(h.dog, d.hp, std::max(1u, d.maximumHp / 200)))))) return;
    char by[160]{}; int at{}; Each(me, [&](UP row, U32 id) { const float v = Read<float>(row + 0x10, 1.f); if (std::isfinite(v) && v != 1 && at < int(sizeof by) - 24) if (const int n = sprintf_s(by + at, sizeof by - std::size_t(at), "%s%ux%.2f", at ? "," : "", id, double(v)); n > 0) at += n; });
    static U32 said{}; if (++said <= 400) Log("BEAST_HP|changed=%u|me=%u/%u|base=%u|dog=%u/%u|passes=%.3f|raised_by=%s", unsigned(s.beast != 0), r.hp, r.maximumHp, Read<U32>(r.identity.battle + 0x148), d.hp, d.maximumHp, double(s.beast ? Passes(s.beast) : 1.f), by);
    h = {me, s.beast, r.hp, r.maximumHp, d.hp, now};
}
#endif
#include "BeastKingPlay.inc"
#include "AllyToss.inc"   // 深渊投技 : a Tracker throws the downed teammate it hooked
inline void Travel(const char* why) noexcept {   // the player, the world or the save changed: nothing of the old one is touched unless it still resolves
    const UP world = SN::World();
    Follow(0,false,0); body::again=0; body::player=0; body::shots.on=false;
    if (s.me || s.rig.chr) Log("BEAST_RIDE_RESET|why=%s", why);
    const bool same = world && world == s.world;
    Release(s.rig, same ? world : 0, why); for (auto& m : s.mates) Release(m.rig, same ? world : 0, why);
    carry::Free(s.haul, same ? world : 0, why); for (auto& m : s.mates) carry::Free(m.haul, same ? world : 0, why);
#if ELDENNR_BEAST_RIDE_TEST
    trial::Reset(same ? world : 0);
#endif
    body::offer = false; body::again = 0; body::shots.on = false; body::hound = 0; body::growl = 0; sheltered.store(0); bled.store(0);
    if (same && s.guardAt && s.me == LocalPlayer() && s.data == LocalData()) (void)SN::RemoveEffect(s.me, kGuard);
    king::Reset(same ? world : 0); toss::Reset(same ? world : 0);
    const U32 serial = s.rider.serial, seq = s.seq; carry::Keeper keep = s.keep; keep.End(carry::Why::Travel, Clock());
    s = Local{}; s.rider.serial = serial; s.seq = seq; s.rider.dirty = serial != 0; s.keep = keep;
}
inline bool Ready(const SN::Reading& me, Ms now) noexcept {
    if (state >= 0) return state == 1;
    if (!me.identity.behavior || !asking.Due(now)) return false;
    const bool natives = PC::AbiOk(); const UP bad = natives ? FirstBad(kGuards) : 1; U32 clips{};
    if (natives && !bad) for (int i = 0; i < Seats; ++i) for (U32 k = 0; k < kClipsPerSeat; ++k) clips += Has(me.identity, ClipId(i, int(k))) ? 1u : 0u;
    const bool all = !bad && clips == U32(Seats) * kClipsPerSeat, say = asking.Take(all, now); if (all) state = 1; else if (bad) state = 0;
    if (say || bad) Log("BEAST_RIDE_READY|ok=%d|try=%u|guard=%llx|clips=%u/%u|camera=%u|script=%u|prompt=%u|test=%u", state, asking.tries, static_cast<unsigned long long>(bad), clips, U32(Seats) * kClipsPerSeat, unsigned(cam.hooked), unsigned(body::envOn), unsigned(body::hudOn), unsigned(ELDENNR_BEAST_RIDE_TEST));
    return state == 1;
}
// A grab or a transfer can interrupt even the 1.1 s dismount. Do not start another Off clip.
inline void Abort(Rider& a, Why why, Ms now) noexcept {
    if (a.kind == Kind::Off) { a.why = why; a.dirty = true; }
    else a.Leave(why,a.side,now);
}
// What keeps this beast from carrying anybody now; null = nothing does.
inline const char* Unfit(const Rig& rig, UP beast, Id owner) noexcept {
    if (!safety::Ready()) return "guards";
    if (safety::Grab(beast)) return "beast_grabbed";
    if (safety::Gone(beast)) return "beast_dead";
    if (safety::Fell(beast)) return "beast_fell";
    if (rig.chr && (rig.mount != beast || rig.mountId != Read<Id>(beast+8))) return "beast_other";
    if (rig.chr && Dist(rig.beastWas,SN::CurrentPoint(beast)) > 4.f) return "beast_moved";
    for (const auto& m : s.mates) if (m.id == owner) {
        const UP chr = Here(m);
        return !chr ? "owner_away" : carry::Downed(chr) ? "owner_downed" : safety::Gone(chr) ? "owner_dead" : safety::Grab(chr) ? "owner_grabbed" : safety::Fell(chr) ? "owner_fell" : nullptr;
    }
    return nullptr; // this machine's own beast or the offline trial
}
// What takes the local player off, whatever the beast does; null = nothing does.
inline const char* Unseated(const SN::Reading& r, UP me, UP beast) noexcept {
    if (!safety::Ready()) return "guards";
    if (!safety::Rebase(s.rig,r)) return "moved";
    if (Lowered(r.identity)) return "lowered";
    if (s.beast) return "changed";
    if (!r.hp || carry::Downed(me)) return "down";
    if (safety::Grab(me)) return "grabbed";
    if (safety::Foreign(r.identity,s.rig)) return "warp";
    if (safety::Fell(me)) return "fell";
    return beast && safety::Fell(beast) ? "beast_fell" : nullptr;
}
inline void Step() noexcept {
    const Ms now = Clock(); static Ms was{}; const float dt = was && now > was ? std::min(float(now - was) / 1000.f, .1f) : 0.f; was = now;
    const UP world = SN::World(), me = LocalPlayer(), data = LocalData();
    safety::RetryAll(world);
    if (!world || !me || !data || !::ready.load() || ::readyPlayer.load() != me) { if (s.me) Travel("not_ready"); return; }
    if (const char* wait = ::relic_sys::items::WaitWhy(); wait && !std::strcmp(wait,"cutscene")) {
        if (s.me) Travel("cutscene");
        return;
    }
    if (world != s.world || me != s.me || data != s.data) { if (s.me) Travel("changed"); s.world = world; s.me = me; s.data = data; }
    const auto r = SN::ReadActor(world, me);
    if (!r.valid && (s.rig.chr || s.rider.kind != Kind::None || body::riding)) { Travel("unreadable"); return; }
    if (!r.valid) { if (!s.badSince) s.badSince = now; else if (now - s.badSince > 1000) Travel("unreadable"); return; }
    s.badSince = 0;
    if (!Ready(r, now)) return;
    body::Unsteady(world, now);
    const auto& party = ::sinner_invasion::coop::party;
    s.self = party.count >= 2 && party.self ? party.self : 1;
    s.beast = r.hp && Changed(me) && !carry::Downed(me) ? BeastOf(me) : 0;
    const bool rose = s.beast && !s.up;
    if ((s.beast != 0) != s.up) { s.up = s.beast != 0; Log("BEAST_RIDE_BEAST|up=%u|chr=%p", unsigned(s.up), reinterpret_cast<void*>(s.beast)); }
    Nodes(me, now); Scan(now);
#if ELDENNR_BEAST_RIDE_TEST
    trial::Step(r, now);
#endif
    Keys(r, now); Swords(now);
    s.own.Tick(s.open, now); king::Rule(r, now, dt, rose); Host(me, rose);
#if ELDENNR_BEAST_RIDE_TEST
    HealthLog(r, now);
#endif
    UP beast = BeastFor(s.rider.beast);
    const bool active = s.rider.kind != Kind::None || s.rig.chr;
    const char* stop = active ? Unseated(r, me, beast) : nullptr; const bool native = stop != nullptr;
    if (active && !native) stop = beast ? Unfit(s.rig,beast,s.rider.beast) : "beast_back";
    const bool lost = active && (!beast || (!native && stop)); if (stop && s.rig.chr) s.rig.stop = stop;
    s.rider.Tick(beast && !lost, r.hp && !carry::Downed(me), s.rig.knocked, now);
    if (native || lost) Abort(s.rider, native ? Why::Travel : Why::BeastGone, now);
    const bool off = s.rider.kind == Kind::Off && s.rider.why == Why::Key;
    if (!native && !lost && beast && (s.rider.Riding() || (off && s.rig.chr))) {
        if (!s.rig.chr) Unwatch(r.identity, world);
        const Order o = off ? Order{} : Mine(r, beast, now); Smoothly(s.rider.beast, beast, 0, now);
        if (!Drive(s.rig, world, r, s.rider.serial, s.rider.seat, s.rider.side, off, beast, now, o)) {
            if (!s.rig.landed) { stop = s.rig.stop; Abort(s.rider, s.rig.knocked ? Why::Knocked : Why::Travel,now); }
        } else if (s.rider.Riding()) s.rider.Aim(s.rig.fight.on && o.aimed ? o.turn : 0.f, s.rig.fight.on, SN::Yaw(beast) + (o.aimed ? o.turn : 0.f));
    }
    if (active && !s.rider.Riding()) {
        body::again=0; body::player=0; s.held=0; s.pressed=false; body::shots.on=false;
        if (s.rig.chr && (s.rig.landed || !(s.rider.kind == Kind::Off && s.rider.why == Why::Key))) {
            Stats(s.rig,now,true);
            if (!native) safety::Land(s.rig,r);
            Release(s.rig,world,Name(s.rider.why));
        }
    }
    Guard(beast && s.rider.Riding() && s.rig.chr && s.rider.Covered(Shelters(s.rider.beast)), now);
    if (s.rider.kind != s.said) { Log("BEAST_RIDE_STATE|%u->%u|why=%s|stop=%s|seat=%u|beast=%llx|serial=%u", unsigned(s.said), unsigned(s.rider.kind), Name(s.rider.why), stop ? stop : "-", unsigned(s.rider.seat), s.rider.beast, s.rider.serial); s.said = s.rider.kind; }
    const bool shoots = body::shotOn && beast && s.rider.Riding() && s.rig.fight.on;
    if (shoots) { body::shots.feet = SN::CurrentPoint(beast).y; body::shots.level = std::fabs(s.rig.lean) < .3f; }
    body::shots.on = shoots;
    for (auto& m : s.mates) {
        if (!m.id) continue;
        const UP chr = Here(m), on = chr ? BeastFor(m.copy.w.beast) : 0; const Wire& w = m.copy.w;
        const bool leaving = m.copy.any && w.kind == U8(Kind::Off) && w.why == U8(Why::Key) && now - m.copy.at < OffMs;
        if (on && (m.copy.Shown(now) || (leaving && m.rig.chr)) && w.serial != m.stopped) {
            const auto x = SN::ReadActor(world,chr); const bool had = m.rig.chr != 0; Smoothly(w.beast, on, chr, now); if (m.trying != w.serial) { m.trying = w.serial; m.triedAt = now; }
            if (x.valid && !m.rig.chr) { if (Lowered(x.identity)) continue; Unwatch(x.identity, world); }   // the same ride again once it stands
            if (x.valid && x.hp && !carry::Downed(chr) && safety::Ready() && !safety::Grab(chr) && !safety::Fell(chr) && !safety::Foreign(x.identity,m.rig)
                && safety::Rebase(m.rig,x) && !Unfit(m.rig,on,w.beast)
                && Drive(m.rig,world,x,w.serial,w.seat,w.side,leaving,on,now,Theirs(w,on))) continue;
            if (!had) {   // not on yet: a copy the game is still placing gets a moment, or this machine would not show the ride at all
                if (m.rig.chr) Release(m.rig,world,"again");
                if (now - m.triedAt < WishMs) continue;
            }
            m.stopped = w.serial; // repeated packets for the interrupted ride must not remount a copy
        }
        if (m.rig.chr) { Stats(m.rig,now,true); Release(m.rig,world,"copy_off"); }
    }
    // Carried and mounted characters share the input list. Release all old seats first.
    const UP jaws = Hauls(world, now); toss::Frame(r, world, now);
    if (cam.hooked && (jaws || s.rider.Riding() || cam.on)) Follow(jaws ? jaws : beast, jaws || s.rider.Riding(), dt);
}
bool Together() noexcept {   // somebody else is in this run: in the room, or standing in this world
    if (::sinner_invasion::coop::party.count >= 2) return true; const UP world = SN::World(); UP mate[1]{}; return world && SN::Teammates(world, mate, 1) > 0;
}
void Frame() noexcept {
    __try {
        if (dead) { safety::RetryAll(SN::World()); return; }
        Step();
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (dead) return;
        ++faults; body::offer = false; body::again = 0; body::shots.on = false; body::hound = 0; cam.weight = 0; cam.on = false; cam.beast = 0; toss::Calm();
        Log("BEAST_RIDE_FAULT|n=%u|off=%u", faults, unsigned(faults >= 3));
        __try { Travel("fault"); } __except (EXCEPTION_EXECUTE_HANDLER) {
            for (auto& x : body::defended) x=0;
            for (auto& x : body::riders) x=0;
            body::riding=0; body::player=0; sheltered=0; s=Local{};
        }
        if (faults >= 3) dead = true;
    }
}

// ---- the room (RelicPeers channel): 19 = where a rider is, 20 = who holds a beast's seats, 24 = 兽背庇护, 25 = whom a beast carries, whether it holds the sword and has the tough hide, whether it chews, how a launch goes.
// Older Cores drop them.
#pragma pack(push, 1)
struct WireMsg { relic_sys::peers::Head h; Wire w; };
struct GrantMsg { relic_sys::peers::Head h; Grant g; };
struct BurdenMsg { relic_sys::peers::Head h; shelter::Burden b; };
struct CarryMsg { relic_sys::peers::Head h; carry::Word w; };
#pragma pack(pop)
unsigned HitBeforeHook(std::uintptr_t module) noexcept { return dead || state != 1 ? 0u : HitBefore(module); }
void HitAfterHook(std::uintptr_t module, unsigned was) noexcept { HitAfter(module, was); }
bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept {
    relic_sys::peers::Head h{}; if (n < int(sizeof h)) return false; memcpy(&h, buf, sizeof h);
    if (dead || state != 1 || !s.me) return h.type == 19 || h.type == 20 || h.type == 24 || h.type == 25 || h.type == 27 || h.type == 28 || h.type == 29;
    const Ms now = Clock(); if (h.type == 27 || h.type == 28) return king::Take(from, h, buf, n, now);   // 王狼合体
    if (h.type == 29) return toss::Take(from, h, buf, n, now);   // 深渊投技
    if (h.type == 19 && n == int(sizeof(WireMsg))) {
        WireMsg m; memcpy(&m, buf, sizeof m); if (!Valid(m.w)) return false;
        if (Mate* x = MateOf(from, true)) {
            if (now - x->copy.heard > SilentMs || Newer(m.w.serial,x->copy.w.serial)) x->stopped = 0;
            x->copy.Take(m.w, now);
        }
        s.own.Take(from, m.w, s.self, s.open, now); if (s.beast) s.ledger.Seat(s.own); return true;
    }
    if (h.type == 20 && n == int(sizeof(GrantMsg))) { GrantMsg m; memcpy(&m, buf, sizeof m); if (Mate* x = MateOf(from, true)) x->openAt = now; s.rider.Take(from, m.g, s.self, now, h.pad[0], h.seq); return true; }
    if (h.type == 25 && n == int(sizeof(CarryMsg))) { CarryMsg m; memcpy(&m, buf, sizeof m); if (!carry::Valid(m.w)) return false; if (Mate* x = MateOf(from, true)) x->told.Take(m.w, now, h.seq); return true; }
    if (h.type == 24 && n == int(sizeof(BurdenMsg))) {
        BurdenMsg m; memcpy(&m, buf, sizeof m); if (!shelter::Valid(m.b)) return false;
        if (m.b.offers) {
            if (Mate* x = m.b.beast == from ? MateOf(from, true) : nullptr; x && !(x->wordAt && now - x->wordAt < SilentMs && Newer(x->wordSeq, h.seq))) { x->shelterAt = m.b.back ? now : 0; x->wordAt = now; x->wordSeq = h.seq; x->gauge = m.b.total; x->said = m.b.most; }
        } else if (m.b.beast == s.self && s.beast && s.shelter) s.due += s.ledger.Take(from, m.b);
        return true;
    }
    return false;
}
void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG) noexcept {
    if (dead || state != 1 || !s.me) return;
    const Ms now = Clock(); king::Speak(p, now); toss::Speak(p, now);
    if (s.rider.Due(now, s.wireAt)) {
        WireMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(19), p, ++s.seq); m.w = s.rider.Message();
        relic_sys::peers::SendAll(p, &m, sizeof m); s.rider.Sent(); s.wireAt = now;
    }
    if (s.own.dirty || (s.open && now - s.grantAt >= BeatMs)) {                          // also with both seats free: it says that the beast takes riders
        GrantMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(20), p, ++s.seq); m.g = s.own.List();
        m.h.pad[0] = s.shelter ? 1 : 2; // type 20 only, no size change; type 24 still feeds legacy clients and gauges
        relic_sys::peers::SendAll(p, &m, sizeof m); s.own.dirty = false; s.grantAt = now;
    }
    const auto burden = [&](const shelter::Burden& b) { BurdenMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(24), p, ++s.seq); m.b = b; relic_sys::peers::SendAll(p, &m, sizeof m); };
    if (const bool speaks = s.beast && (s.shelter || s.tough); speaks ? now - s.offerAt >= BeatMs || s.extra.most != s.mostSent : s.spoke) {   // and once more when it is over
        float full{}; const UP skill = speaks ? Skill(s.me, full) : 0; const float left = skill ? Read<float>(skill + 0x14) / full * 10000 : 0.f;
        burden({s.self, 0, left > 0 ? U32(std::min(left, 10000.f)) : 0u, 1, U8(speaks && s.shelter), U8(speaks ? s.extra.most : 0), 0}); s.offerAt = now; s.mostSent = s.extra.most; s.spoke = speaks;
    }
    if (s.tally.Due(now)) burden(s.tally.Message(now));
    if (const U8 has = U8((s.sword ? carry::Blade : 0) | (s.tough ? carry::Hide : 0)); s.keep.Due(has, s.hasSent, now, s.carryAt)) {
        CarryMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(25), p, ++s.seq); m.w = s.keep.Message(has, now, s.chew);
        relic_sys::peers::SendAll(p, &m, sizeof m); s.keep.dirty = false; s.hasSent = has; s.carryAt = now;
    }
}
#ifdef NATIVE_SELFTEST
// Sides and headings, away from the axes: a rider standing on either side faces the beast at the start and at the end, sits
// exactly on the seat with its heading, and is asked onto the side it stands on.
inline int Fixtures() noexcept {
    if (const int bad = toss::Fixtures()) return bad;
    for (int side = 0; side < 2; ++side) for (float yaw = -3; yaw < 3.1f; yaw += .37f) {
        const Position feet{12, 3, -7, 1}, seat{12.1f, 5.6f, -7.2f, 1}; const float right = side ? 2.4f : -2.4f;
        const Position from{feet.x + right * std::cos(yaw) + .5f * std::sin(yaw), feet.y, feet.z - right * std::sin(yaw) + .5f * std::cos(yaw), 1};
        const Around a = From(feet, yaw, from); if (std::fabs(a.ahead - .5f) > .001f || std::fabs(a.right - right) > .001f) return 1;
        const Pose start = Where(false, 0, side, from, seat, feet, yaw, 2.4f), top = Where(false, 1, side, from, seat, feet, yaw, 2.4f), away = Where(true, 1, side, from, seat, feet, yaw, 0), end = Where(true, 0, side, from, seat, feet, yaw, 0);
        if (Dist(start.at, from) > .001f || Dist(top.at, seat) > .001f || Dist(away.at, seat) > .001f || std::fabs(top.yaw - yaw) > .001f || std::fabs(away.yaw - yaw) > .001f) return 2;
        const Around e = From(feet, yaw, end.at); if (std::fabs(e.right - (side ? SideM : -SideM)) > .001f || std::fabs(end.at.y - feet.y - .2f) > .001f) return 3;
        for (const Pose& p : {start, end}) { const float x = feet.x - p.at.x, z = feet.z - p.at.z, m = std::sqrt(x * x + z * z); if ((std::sin(p.yaw) * x + std::cos(p.yaw) * z) / m < .95f) return 4; }   // looks at the beast
    }
    for (float yaw = -3; yaw < 3.1f; yaw += .37f) for (int side = 0; side < 2; ++side) {   // from the front: beside the head half way, on its own side, and still onto the seat
        const Position feet{12, 3, -7, 1}, seat{feet.x + 1.8f * std::sin(yaw), 5, feet.z + 1.8f * std::cos(yaw), 1}, from{feet.x + 5.8f * std::sin(yaw), 3, feet.z + 5.8f * std::cos(yaw), 1};
        const Around half = From(feet, yaw, Where(false, .5f, side, from, seat, feet, yaw, 4, HeadM).at); if (std::fabs(half.right - (side ? HeadM : -HeadM)) > .001f || std::fabs(half.ahead - 3.8f) > .001f) return 10;
        if (Dist(Where(false, 1, side, from, seat, feet, yaw, 4, HeadM).at, seat) > .001f) return 11;
    }
    if (Along(false, 0, 300) != 0 || Along(false, 300, 300) != 1 || Along(true, 0, 300) != 1 || Along(true, OffMoveMs, 300) != 0 || Span(1) != 300 || Span(9) > 551) return 5;
    // the script answers: a rider never falls, jumps or walks off; only the local player gets its press again, and only that one
    const auto say = [](int id, bool mine, U32 mask, int arg) { return body::Answer(id, mine, mask, [arg] { return arg; }); };
    if (say(200, false, 0, -1) != 0 || say(1106, true, 0xffffffffu, 19) != 0 || say(1106, true, 1u << 1, 1) != 1 || say(1106, true, 1u << 1, 0) != -1 || say(1106, false, 1u << 1, 1) != -1) return 7;
    if (say(349, false, 0, -1) != 1 || body::Answer(349, true, 0xffffffffu, [] { return -1; }, true) != -1 || body::Answer(200, false, 0, [] { return -1; }, true) != 0) return 7;
    if (say(1106, true, 0xffffffffu, -1) != -1 || say(1106, true, 0xffffffffu, 40) != -1 || say(1109, true, 0, -1) != -1 || say(1109, true, 1, -1) != 1 || say(1116, false, 0, 100200) != 1 || say(1116, false, 0, 140) != -1 || say(1113, true, 1, 1) != -1) return 8;
    {   // on a seat it stands on the ground, whatever the game measures; in a mouth or an arm the game's own answers stay
        const auto none = [] { return -1; }; for (const int id : {201, 224, 248, 315}) if (body::Answer(id, true, 0xffffffffu, none) != -1 || body::Answer(id, false, 0, none, false, true) != (id == 201 || id == 248 ? 1 : 0)) return 80;
        const auto seat = [](UP c) { for (int i = 0; i < body::kRiders; ++i) if (body::riders[i].load() == c) return body::seated[i].load() ? 1 : 0; return -1; };
        body::Mark(0x7710, true, true); body::Mark(0x7720, true); if (seat(0x7710) != 1 || seat(0x7720) != 0) return 81; body::Mark(0x7710, true); if (seat(0x7710) != 0) return 81;   // taken off the back by a mouth
        body::Mark(0x7710, false); body::Mark(0x7720, false); body::Mark(0x7730, true); if (seat(0x7710) != -1 || seat(0x7730) != 0) return 82; body::Mark(0x7730, false); if (body::riding.load()) return 82;
        alignas(16) U8 chr[0x200]{}, mods[0x80]{}, phys[0x200]{}; *reinterpret_cast<UP*>(chr + 0x1b8) = reinterpret_cast<UP>(mods); *reinterpret_cast<UP*>(mods + 0x68) = reinterpret_cast<UP>(phys);
        *reinterpret_cast<Position*>(phys + 0x70) = {4, -70, 9, 1}; *reinterpret_cast<Position*>(phys + 0x160) = {1, 2, 3, 1}; const bool was = body::levelOn.exchange(false); const UP c = reinterpret_cast<UP>(chr);
        if (body::Level(c) || *reinterpret_cast<float*>(phys + 0x164) != 2) return 83; body::levelOn = true; const bool ok = body::Level(c) && !std::memcmp(phys + 0x160, phys + 0x70, 16);
        *reinterpret_cast<float*>(phys + 0x74) = std::numeric_limits<float>::quiet_NaN(); const bool kept = !body::Level(c) && *reinterpret_cast<float*>(phys + 0x164) == -70; body::levelOn = was; if (!ok || !kept) return 83;
    }
    if (!PromptLine(98988650) || !PromptLine(98988652) || PromptLine(98988653) || PromptLine(0) || PromptLine(-1)) return 9;
    {   // the waist goes where it is told, whichever way the character faces, and a direction comes back out of its space
        for (float yaw = -3; yaw < 3.1f; yaw += .41f) {
            const Position at{4, 2, -3, 1}, from = carry::Place(at, carry::WaistAt, yaw), back = carry::Place(from, carry::Mul(carry::WaistAt, -1), yaw); if (Dist(back, at) > .001f || std::fabs(at.y - from.y - carry::WaistAt.y) > .001f) return 12;
            const auto ahead = carry::Own({std::sin(yaw), 0, std::cos(yaw)}, yaw); if (std::fabs(ahead.x) > .001f || std::fabs(ahead.z + 1) > .001f) return 13;                                                     // forward is -Z in there
            const auto left = carry::Own({std::sin(carry::Across(yaw, 0)), 0, std::cos(carry::Across(yaw, 0))}, yaw); if (left.x < .999f) return 14;                                                                    // +X is the left hand
        }
    }
    {   // 大狗嚼嚼嚼: every bite counts once however long a frame is, and nothing jumps from one round to the next
        int n = 0; for (Ms t = 0; t < 60000; t += 7) { const int b = carry::Bites(t); if (b < n || b > n + 1) return 15; n = b; const auto a = carry::Chewing(t), z = carry::Chewing(t + 7); if (std::fabs(a.shake - z.shake) > 6 || std::fabs(a.jaw - z.jaw) > 9 || std::fabs(a.slip - z.slip) > .03f) return 16; }
        if (carry::Bites(259) != 0 || carry::Bites(260) != 1 || carry::Bites(1899) != 3 || carry::Bites(2160) != 4 || carry::Fed(100, 1000, 1) != 130 || carry::Fed(990, 1000, 1) != 1000 || carry::Fed(0, 1000, 3) != 0) return 17;
        carry::Keeper k; if (!k.Take(9, 0, 100)) return 18; const auto w = k.Message(3, 200, true); if (!carry::Valid(w) || w.chew != 1 || w.has != 3 || k.Message(0, 200).chew) return 18;
    }
    {   // 蓄力发射: the word carries the stage, how far and where to; an older Core reads the same word as a hold; the key
        using carry::Stage; using T = carry::Trigger; carry::Keeper k; if (!k.Take(9, 0, 100)) return 23; k.Tick(true, true, true, 100 + carry::UpMs); if (k.phase != carry::Phase::Hold || k.Let(1, 2000) || !k.Charge(2000) || k.Charge(2001) || k.Put(2100)) return 23;
        auto w = k.Message(0, 2500, true); if (!carry::Valid(w) || (w.chew & 1) != 1 || w.phase != U8(carry::Phase::Hold) || carry::StageOf(w) != Stage::Charge || w.ms != 500) return 24;
        if (k.Let(-2.f, 2000 + carry::LeastMs - 1) || k.stage != Stage::Charge) return 25;                                                                                                       // a click does not throw
        if (k.Spent(2000 + carry::MostMs - 1) || !k.Spent(2000 + carry::MostMs) || !k.Let(-2.f, 2900) || k.Spent(9000) || k.Ease(2901)) return 25; w = k.Message(0, 3000, true); const auto l = carry::LetOf(w); if (l.stage != Stage::Fly || std::fabs(l.power - .75f) > .02f || std::fabs(l.yaw + 2) > .013f || w.ms != 100 || l.power != k.Now().power || l.yaw != k.Now().yaw) return 25;
        k.Tick(true, true, false, 3000); if (!k.Up()) return 26; k.Tick(true, true, false, 2900 + carry::FlyMs); if (k.Up() || k.why != carry::Why::Key || carry::StageOf(k.Message(0, 5000, true)) != Stage::None) return 26;
        T t; if (t.Tick(true, false, true, 1000) != T::Nothing || t.Tick(false, false, true, 1200) != T::Roar || t.Tick(true, false, true, 2000) != T::Nothing || t.Tick(true, false, true, 2250) != T::Begin || t.Tick(false, false, true, 3000) != T::Let) return 27;
        (void)t.Tick(true, false, true, 4000); (void)t.Tick(true, false, true, 4300); if (t.Tick(false, true, true, 4400) != T::Drop || t.Tick(false, false, true, 4500) != T::Nothing) return 28;                                    // on a pad the interact key makes the other one read as let go
        if (t.Tick(true, false, false, 5000) != T::Nothing || t.Tick(true, false, true, 5600) != T::Nothing || t.Tick(false, false, true, 5700) != T::Nothing) return 28;                                                          // pressed before the mouth was full
        const auto ask = [](int row) { return body::Answer(1116, false, 0, [row] { return row; }); }; if (ask(705020) != -1 || ask(1260202) != -1 || ask(102121) != -1 || ask(100200) != 1) return 30;      // whatever gets a downed player up is heard in the mouth too
        body::Grip(77, 5, 0x1234500010ull, true); body::Grip(77, 5, 0x1234500010ull, true); body::Grip(78, 6, 0x1234500011ull, true); const body::Bite* b = body::Bitten(77); if (!b || b->beast != 5 || !body::Same(b->id, 0xffffff1234500010ull) || body::Same(b->id, 0x1234500011ull) || body::Bitten(0) || body::Bitten(5)) return 31;   // whose mouth it is in
        body::Grip(77, 6, 0x1234500011ull, true); b = body::Bitten(77); if (!b || b->beast != 6) return 31; body::Grip(77, 6, 0, false); body::Grip(78, 6, 0, false); for (const auto& x : body::bites) if (x.ally.load()) return 31;
        {   // while it charges: no step and no other key, for that beast alone; let go it walks again, and so it does when nobody says anything any more
            alignas(16) U8 ctrl[0x400]{}; const UP c = reinterpret_cast<UP>(ctrl); *reinterpret_cast<UP*>(ctrl + 0x10) = 0x5550; *reinterpret_cast<float*>(ctrl + body::kPace) = 1.f; const Ms t0 = Clock();
            if (body::Pace(c) != 1.f) return 32; body::Plant(0x5550, true, t0); body::Plant(0x6660, true, t0); if (body::Pace(c) != 0.f || !body::Planted(0x6660, t0) || body::Planted(0x7770, t0) || body::Planted(0, t0) || body::Planted(0x5550, t0 + body::RootMs)) return 32;
            body::Plant(0x5550, false, t0); if (body::Pace(c) != 1.f || !body::Planted(0x6660, t0)) return 32; body::Plant(0x6660, false, t0); for (const auto& r : body::roots) if (r.beast.load()) return 32;
            if (body::Heard(true, 6, false, true) != 0 || body::Heard(true, 19, true, true) != 0 || body::Heard(true, 2, true, true) != 1 || body::Heard(false, 6, false, true) != -1 || body::Heard(true, 6, false, false) != -1) return 33;
        }
        if (body::Heard(true, 2, false) != 0 || body::Heard(true, 2, true) != 1 || body::Heard(true, 0, true) != -1 || body::Heard(false, 2, false) != -1 || carry::Worth(2000, 1) != 360 || carry::Worth(2000, 3.55f) != 101 || carry::Worth(9999999, 1) != 65535) return 29;
    }
    {   // a rider's part goes through the beast's own effects: 0.3 x 0.65, a row that is not in force left out
        alignas(16) U8 chr[0x1a0]{}, mgr[0x20]{}, node[3][0x70]{}, row[3][0x40]{}; const float cut[3] = {.3f, .1f, .65f};
        *reinterpret_cast<UP*>(chr + 0x190) = UP(mgr); *reinterpret_cast<UP*>(mgr + 0x10) = UP(chr); *reinterpret_cast<UP*>(mgr + 8) = UP(node[0]);
        for (int i = 0; i < 3; ++i) { *reinterpret_cast<UP*>(node[i]) = UP(row[i]); *reinterpret_cast<U32*>(node[i] + 8) = 1u; *reinterpret_cast<UP*>(node[i] + 0x38) = i < 2 ? UP(node[i + 1]) : 0; *reinterpret_cast<float*>(row[i] + 0x28) = cut[i]; }
        *reinterpret_cast<U32*>(node[1] + 0x68) = 1u; if (std::fabs(Passes(UP(chr)) - .195f) > 1e-5f || Passes(0) != 1.f) return 34;
        *reinterpret_cast<UP*>(mgr + 0x10) = 0; if (Passes(UP(chr)) != 1.f) return 34;                    // not this character's list
        if (shelter::Through(900, .195f) != 175 || shelter::Through(900, .36f) != 324 || shelter::Through(900, 1.2f) != 900 || shelter::Through(900, std::nanf("")) != 900 || shelter::Through(1, .1f) != 1 || shelter::Through(0, .3f) != 0) return 35;
    }
    {   // 交互键 + 攻击键 as a pad sends it: only the key's own time runs. Not a short press; the next one alone is.
        alignas(8) static U8 chr[0x1c0]{}, mods[0x88]{}, req[0x120]{}; *reinterpret_cast<UP*>(chr + 0x1b8) = UP(mods); *reinterpret_cast<UP*>(mods + 0x80) = UP(req);
        const auto put = [](UP at, float v) { *reinterpret_cast<float*>(req + at) = v; }; const auto frame = [&] { return Tapped(Held(UP(chr), 4), Struck(UP(chr))); };
        s.actWas = 0; s.spoiled = false; if (Struck(UP(chr))) return 19;
        for (const UP at : {UP(0x100), UP(0x104), UP(0x108), UP(0x10c), UP(0xb8), UP(0xbc), UP(0xc0), UP(0xc4), UP(0xd4)}) {
            put(0xc8, .05f); if (frame()) return 20; put(at, .05f); if (!Struck(UP(chr)) || frame()) return 20; put(at, 0); put(0xc8, .2f); if (frame()) return 20; put(0xc8, 0); if (frame()) return 21;
            put(0xc8, .1f); if (frame()) return 22; put(0xc8, 0); if (!frame() || frame()) return 22;
        }
        s.actWas = 0; s.spoiled = false;
    }
    {
        Rider interrupted; interrupted.kind=Kind::Off; interrupted.why=Why::Key;
        Abort(interrupted,Why::Travel,1000); interrupted.Tick(true,true,false,1001);
        if (interrupted.kind != Kind::None) return 25;
    }
    if (const int k = king::Fixtures()) return k;
    if (ClipId(0, CIdle) != 108000u || ClipId(1, CHit) != 108013u || OffMoveMs >= float(OffMs) || Span(9) >= float(OnMs)) return 6;
    return 0;
}
#endif
}   // namespace beast_ride
