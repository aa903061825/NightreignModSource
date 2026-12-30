// 王狼合体, the natives behind it (rules and maths: BeastKing.h; who does what: BeastKingPlay.inc). Included by BeastRide.inc inside namespace beast_ride, after BeastCarry.inc.
//   Pose    the same EndFrame as the riders' and the carrying neck's (BeastRideBody.inc), after them: every bone of a merged beast is laid out again
//   Parts   the two extra heads are meshes #02# and #03# of c0010. Each frame the game asks a character which parts to show (vtable +0x458) and
//           changes the model when the answer differs; for a merged beast ours adds the two bits, and only once the pose has put bones under them
//   Hush    what the scripts hear of the attack keys (body::Env): a head's player sits still
//   Arm     the weapon in a head's jaws: BeastKingArm.inc
//   Shoot   a sweep, a bite, a ball or a tick of fire is a bullet of the player whose head it is, on that player's machine: its hits, its numbers, its name.
//           The game sends it to the others as it does every shot of a player (0x384bc0 sets params +0x44 bit 3), so they see the ball fly and burst
//   Scale   a sweep is worth a heavy blow of that player's own weapon. The other rows deal 120 before the enemy's defence: what is settled is
//           brought to the head's share and to the beast's growth
//   Rates   fire counts as a sorcery and an incantation for the boosts of the player it comes from: BeastKingRates.inc
//   Flame   one FXR per breath on every machine, carried along with the mouth and turned with the head
//   Voice   the beast's own sounds (type 1, bank hero08) and the game's (type 5), 0x4c4450 as TAE 129 plays them
namespace king {
inline constexpr U32 kNode = 1264176u, kOn = 1264177u, kVeil = 1264178u;
inline constexpr U32 kBlow = 1264180u;
enum Blow : U32 { Sweep, SweepFollow, Bite_, FireMid, FireSide, Free_, Ball, Blows };
inline constexpr float Share[Blows] = {0, 0, .5f, 88.f / 120, 56.f / 120, 1.f, 50.f / 120};   // of 120, five ticks to a breath; the sweeps: their player's own weapon
inline constexpr U32 kFlame[2] = {41003050u, 41003051u}, kBurst = 41003054u, kKindle = 41003055u;   // the middle head's breath, a side head's; the burst as a head grows; the fire that gathers in the mouth before a ball (the ball itself and its burst are in the Bullet rows)
inline constexpr float FlameS = 2.85f;

// ---- what an attack of raw power a does to an enemy of defence 100, and with it what the settled number has to be multiplied by when the beast is g times as strong
constexpr float Through(float a) noexcept {
    const float r = a / 100; if (r < .125f) return .1f * a; if (r < 1) return (19.2f / 49 * (r - .125f) * (r - .125f) + .1f) * a;
    if (r < 2.5f) return (-.4f / 3 * (r - 2.5f) * (r - 2.5f) + .7f) * a; if (r < 8) return (-.8f / 121 * (r - 8) * (r - 8) + .9f) * a; return .9f * a;
}
inline constexpr float Raw = 120;
constexpr float Worth(U32 blow, float g) noexcept { return Share[blow] * Through(Raw * g) / Through(Raw); }
inline std::atomic<float> strong{1.f};
inline bool Scale(U32 attack, U32& num, U32& den) noexcept {
    if (attack - kBlow >= U32(Blows) || attack - kBlow <= SweepFollow) return false; num = U32(Worth(attack - kBlow, std::clamp(strong.load(std::memory_order_relaxed), .5f, 20.f)) * 10000 + .5f); den = 10000; return true;
}
#include "BeastKingRates.inc"
// The beast's own growth: its level row, 影兽 and 坚韧兽躯 as this machine's copy has them, and the depth of this run.
inline float Strength(UP beast) noexcept {
    float f = 1; __try {
        const UP m = Read<UP>(beast + 0x190); if (!m || Read<UP>(m + 0x10) != beast) return 1; unsigned guard = 0;
        for (UP n = Read<UP>(m + 8); n && guard < 4096; n = Read<UP>(n + 0x38), ++guard) {
            const U32 id = Read<U32>(n + 8); if ((id - 1264128u >= 30u && id - 707200u >= 16u && id != 15000008u && id != carry::kToughOn) || (Read<U32>(n + 0x68, ~0u) & 0x800C0003u)) continue;
            const UP row = Read<UP>(n); const float x = row ? Read<float>(row + 0x38) : 0.f; if (x >= .5f && x < 20) f *= x;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
    const auto& run = ::relic_sys::run; return run.on && run.mode == 2 && run.level >= carry::kDepthFirst ? f * std::pow(1.02f, float(std::min(run.level, carry::kDepthLast) - 4)) : f;
}

// ---- parts
inline constexpr UP kPartsSlotRva = 0x2c18578, kPartsRva = 0x4daa60;
inline constexpr NativeGuard kPartsGuards[] = {{kPartsRva, 23, {0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x83,0xec,0x50,0x48,0x8b,0x05,0xf7,0xb4,0x60,0x03,0x48,0x33,0xc4,0x48,0x89,0x44}}};
inline constexpr U32 PartOf[2] = {1u << 2, 1u << 3};
inline constexpr int kStages = 8;
inline std::atomic<UP> shown[kStages]{}, partsBefore{}; inline std::atomic<U32> parts[kStages]{}; inline std::atomic<int> showing{}; inline std::atomic<bool> partsOn{};
inline U32* __fastcall Parts(UP chr, U32* out) {
    U32* r = reinterpret_cast<U32*(__fastcall*)(UP, U32*)>(partsBefore.load(std::memory_order_relaxed))(chr, out);
    if (showing.load(std::memory_order_relaxed)) for (int i = 0; i < kStages; ++i) if (shown[i].load(std::memory_order_relaxed) == chr) { r[0] |= parts[i].load(std::memory_order_relaxed); break; }
    return r;
}
inline void Parade(int i, UP chr, U32 bits) noexcept {
    if (!bits) chr = 0; if (shown[i].load() == chr && parts[i].load() == bits) return;
    shown[i] = 0; parts[i] = bits; shown[i] = chr; int n = 0; for (const auto& x : shown) n += x.load() != 0; showing = n;
}

// ---- the pose
struct Stage {
    UP chr{}, behavior{}; std::uint64_t handle{}; View view{}; U32 bits{}; bool on{}, have{}, put{}, laid{}; U32 wrote{}, kept{}, missed{}; V foot[Heads]{}, way[Heads]{}; float low{99};
    Bone native[Bones], last[Bones], out[Bones]; Chain heads[Heads];
};
inline Stage stages[kStages]{}; inline U32 layFaults{};
inline void Before(Stage& x) noexcept {
    const int at = int(&x - stages); x.put = false; const UP world = SN::World(); if (!world || SN::Resolve(world, x.handle) != x.chr) { Parade(at, 0, 0); x.chr = 0; return; }
    Bone* p = body::PoseOf(x.chr, x.behavior, Bones); if (!p) { ++x.missed; x.have = false; if (!x.on) { Parade(at, 0, 0); x.chr = 0; } return; }
    const bool same = x.have && !memcmp(p, x.last, sizeof x.last);                          // the engine skipped this character's animation this frame
    if (same) ++x.kept; else if (Whole(p)) memcpy(x.native, p, sizeof x.native); else { ++x.missed; x.have = false; return; }
    if (!x.on) { if (same) memcpy(p, x.native, sizeof x.native); x.have = false; Parade(at, 0, 0); x.chr = 0; return; }
    Compose(x.native, x.view, x.out, x.heads); memcpy(p, x.out, sizeof x.out); x.put = x.laid = true; ++x.wrote;
    Frame f; Stand(x.native, f); for (int h = 0; h < Heads; ++h) { x.foot[h] = Foot(f, h); x.way[h] = Way(x.heads[h]); }
    x.low = std::min(x.low, Lowest(x.heads[Middle])); Parade(at, x.chr, x.bits);
}
inline void Arms() noexcept;                                                            // BeastKingArm.inc: the weapons, after the necks that hold them
inline void After(Stage& x) noexcept { if (!x.put) return; const Bone* p = body::PoseOf(x.chr, x.behavior, Bones); x.have = p != nullptr; if (p) memcpy(x.last, p, sizeof x.last); }
inline void Lay(bool after) noexcept {   // under body::gate
    __try { for (auto& x : stages) if (x.chr) { if (after) After(x); else Before(x); } if (!after) Arms(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { for (int i = 0; i < kStages; ++i) { stages[i].chr = 0; Parade(i, 0, 0); } if (++layFaults >= 3) partsOn = false; }
}
inline bool Hook() noexcept {   // once, at the first merge this machine shows
    static bool tried{}; if (tried) return partsOn; tried = true; const UP bad = FirstBad(kPartsGuards); UP was{}; bool ok{};
    if (!bad && body::Hook()) __try {
        auto* slot = reinterpret_cast<UP*>(imageBase + kPartsSlotRva); DWORD old{}, unused{}; was = *slot;
        if (was && VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
            partsBefore = was; ok = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(slot), LONG64(reinterpret_cast<UP>(&Parts)), LONG64(was)) == LONG64(was);
            VirtualProtect(slot, sizeof *slot, old, &unused);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    partsOn = ok; Log("BEAST_KING_READY|parts=%u|guard=%llx|pose=%u|vanilla=%u|keys=%u", unsigned(ok), static_cast<unsigned long long>(bad), unsigned(body::poseOn), unsigned(was == imageBase + kPartsRva), unsigned(body::envOn)); return ok;
}
struct Seen { bool laid{}; V foot[Heads]{}, way[Heads]{}; };
inline Seen Put(int at, const SN::Identity& t, const View& v, U32 bits) noexcept {
    Seen r{}; AcquireSRWLockExclusive(&body::gate); Stage& x = stages[at];
    if (x.chr != t.actor || x.handle != t.handle) { x.have = x.put = x.laid = false; x.wrote = x.kept = x.missed = 0; x.low = 99; Parade(at, 0, 0); }
    x.chr = t.actor; x.handle = t.handle; x.behavior = t.behavior; x.view = v; x.bits = bits; x.on = true;
    r.laid = x.laid; if (r.laid) { memcpy(r.foot, x.foot, sizeof r.foot); memcpy(r.way, x.way, sizeof r.way); }
    ReleaseSRWLockExclusive(&body::gate); return r;
}
inline void Lower(int at) noexcept { AcquireSRWLockExclusive(&body::gate); if (stages[at].chr) stages[at].on = false; ReleaseSRWLockExclusive(&body::gate); }   // the game's own pose is put back at the next frame
inline float SizeOf(UP beast) noexcept { float f = 1; AcquireSRWLockShared(&body::gate); for (const auto& x : stages) if (beast && x.chr == beast) f = std::max(f, x.view.size); ReleaseSRWLockShared(&body::gate); return f; }   // of the pose it stands in now
struct Tally { U32 wrote{}, kept{}, missed{}; float low{}; };
inline Tally Count(int at) noexcept { AcquireSRWLockExclusive(&body::gate); Stage& x = stages[at]; const Tally t{x.wrote, x.kept, x.missed, x.low}; x.wrote = x.kept = x.missed = 0; x.low = 99; ReleaseSRWLockExclusive(&body::gate); return t; }

// ---- the camera of an ally that is a head: a step toward that head's side of the beast. Read by the camera, written by the frame.
inline std::atomic<float> lensX{}, lensZ{};
inline Position Lens(Position p) noexcept { p.x += lensX.load(std::memory_order_relaxed); p.z += lensZ.load(std::memory_order_relaxed); return p; }

// ---- effects and sounds
namespace fx = ::relic_sys::hawk;
inline void Flame(UP& h, U32 id, const Position& at, const V& to) noexcept {              // shows it, or carries it on
    const float yaw = std::atan2(to.x, to.z), pitch = std::atan2(to.y, std::sqrt(to.x * to.x + to.z * to.z));
    if (!h) { if (const UP me = LocalPlayer()) h = fx::Show(me, id, {at.x, at.y, at.z, 1}, std::sin(yaw), std::cos(yaw)); }
    if (h) { fx::Pose q{}; q.pos = {at.x, at.y, at.z, 1}; q.yaw = yaw; q.pitch = pitch; (void)fx::Place(h, id, q); }
}
struct Tone { U32 type, id; };
inline constexpr Tone kBite{1, 808003}, kRoar{1, 808011}, kBurn{5, 524543}, kSwing[2] = {{1, 318106000}, {1, 318106004}};   // kSwing: as its own clips on the blade (303001: at the stroke)
inline constexpr UP kSayRva = 0x4c4450, kSaidRva = 0x183460; inline bool voiceOff{};
inline constexpr NativeGuard kVoiceGuards[] = {
    {kSayRva, 24, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x81,0xec,0x80}},
    {kSaidRva, 24, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x39,0x48,0x85,0xff}},
};
inline void Say(UP beast, const Tone& tone, int dmy) noexcept {
    static int ok = -1; if (ok < 0) { ok = FirstBad(kVoiceGuards) ? 0 : 1; Log("BEAST_KING_VOICE|ok=%d", ok); } if (!ok || voiceOff || !tone.id) return;
    __try { UP handle{}; Fn<UP(__fastcall*)(UP*, UP, const Tone*, const int*, U8)>(kSayRva)(&handle, beast, &tone, &dmy, 1); Fn<void(__fastcall*)(UP*)>(kSaidRva)(&handle); }
    __except (EXCEPTION_EXECUTE_HANDLER) { voiceOff = true; Log("BEAST_KING_VOICE_FAULT"); }
}

// ---- a blow of one head
#if ELDENNR_BEAST_RIDE_TEST
inline void Nearest(UP who, U32 blow, const Position& from) noexcept;                     // BeastKingTest.inc: who stood nearest to it
#endif
inline bool Shoot(UP who, U32 blow, const Position& from, const V& to, int source = PC::kSourceNone) noexcept {
    if (!who || !SN::Finite(from)) return false; const V d = Norm(to, {0, 0, 1}); const float l = std::sqrt(d.x * d.x + d.z * d.z); if (!(l > .01f)) return false; alignas(16) PC::Mat4 m{};
    const float right[3] = {d.z / l, 0, -d.x / l}, up[3] = {d.y * right[2], d.z * right[0] - d.x * right[2], -d.y * right[0]};
    for (int i = 0; i < 3; ++i) { m.m[0][i] = right[i]; m.m[1][i] = up[i]; }
    m.m[2][0] = d.x; m.m[2][1] = d.y; m.m[2][2] = d.z; m.m[3][0] = from.x; m.m[3][1] = from.y; m.m[3][2] = from.z; m.m[3][3] = 1;
    Position p{}, rot{}; PC::ShotInfo si{}; const bool ok = PC::MatrixPose(m, p, rot) && PC::EmitAsPlayer(who, kBlow + blow, from, rot, source, &si);
    static U32 said{}; if (++said <= 120) Log("BEAST_KING_BLOW|kind=%u|ok=%u|bullet=%d|source=%d|weapon=%d|stat=%.2f,%.2f,%.2f,%.2f|strong=%.2f|times=%.3f|at=%.1f,%.1f,%.1f|to=%.2f,%.2f,%.2f", blow, unsigned(ok), si.bullet, si.src, si.weapon,
        double(si.stat[0]), double(si.stat[1]), double(si.stat[2]), double(si.stat[3]), double(strong.load()), double(blow <= SweepFollow ? 1.f : Worth(blow, strong.load())), double(from.x), double(from.y), double(from.z), double(d.x), double(d.y), double(d.z));
#if ELDENNR_BEAST_RIDE_TEST
    Nearest(who, blow, from);
#endif
    return ok;
}
// Every blow of ours that reaches somebody, also one that does nothing (IroneyeTripleDamage.h Settlement).
inline void Hit(UP module, UP hit) noexcept {
    const U32 attack = Read<U32>(hit + 0x40); if (attack - kBlow >= U32(Blows) || Read<U32>(hit + 0x44, ~0u) != 1) return;
    static std::atomic<U32> said{}; if (said.fetch_add(1) >= 200) return; const UP v = Read<UP>(module + 8), data = v ? Read<UP>(Read<UP>(v + 0x1B8)) : 0;
    Log("BEAST_KING_HIT|kind=%u|victim=%p|npc=%u|hp=%u/%u|damage=%d", attack - kBlow, reinterpret_cast<void*>(v), v ? Read<U32>(v + 0x68) : 0u, data ? Read<U32>(data + 0x140) : 0u, data ? Read<U32>(data + 0x144) : 0u, Read<int>(hit + 0x280, -1));
}
inline constexpr int MouthOf[Heads] = {308, 310, 306};                                    // between the jaws of the left, the right and the middle head
// BeastKingPlay.inc: this player's wish or place as a head, whether a key is ours meanwhile, off it again, whether this player's own is merged
inline bool Inside() noexcept; inline bool Mutes(int key) noexcept; inline void LeaveKey() noexcept; inline bool Reigns() noexcept;
}   // namespace king
#include "BeastKingArm.inc"
