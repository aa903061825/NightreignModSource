#pragma once
#include <cmath>
// The mirror's dodge leaves the player 4-5 m from the enemy it parried. While that enemy is open to a critical this keeps the
// marker kReady on the player; c0000.hks (EldenNRRecluseMirrorReturn) answers an R1 press with the vanish kVanish and the
// request kRequest. kHideMs later the player is placed in front of the enemy, facing it, and the game's own critical search
// runs until it takes, so one press does both. The enemy's real state decides, never a timer: the marker goes the moment it
// gets up. Local player only; teammates see the move through the normal position sync and the throw through the native one.
// metres of the way, one where she steps out. As shots of the player they reach teammates like any other.
// Staves and seals: the game gives them critical damage rows (judges 500 / 510 of 3300 / 3400) but their enableThrow is 0. A
// Recluse mostly holds a staff, so this one search runs with the bit lent to the held row and taken back right after; nothing
// else reads it later (0x4930e8 / 0x49315b are its only readers, both inside the search). They play the straight sword's move.

// Native facts (exe 9545e873, re/ in the task Work):
// - R1 -> 0x39dd50 -> 0x490a50(throw module [[chr+1b8]+88]): tries every hostile character, true = a throw was requested.
// - Row match 0x492f80: AtkChrId/DefChrId = [chr+6c], throwType against the enemy's SpEffect throwCondition (0x5091b0:
//   type 20..25 = condition 10..15), weapon enableThrow (EquipParamWeapon +109 bit 4), stamina > 0 ([data+15c]).
// - Range 0x496880: base points (dmy +58 / +5c when set), upper/lowerYRange, Dist, the attacker's facing (+1c), and the
//   facing difference DiffAngMin..Max, which wraps when min > max. Then a sphere cast between the two (0x496d70).
namespace mirror_return {
namespace SN = sinner_native;
namespace PC = player_clone;
namespace UB = undertaker_blink;
inline constexpr U32 kReady = 1263870u, kRequest = 1263871u, kVanish = 1263872u, kAppear = 1263873u;
// no R1. For that moment the spot she already stands on counts too: with an ordinary weapon it is otherwise left to her own R1.
inline constexpr U32 kNodeAuto = 1263874u;
inline constexpr std::uint64_t kAutoMs = 1800u;       // the script stops asking 1.5 s after the success
inline constexpr bool AutoOpen(bool node, std::uint64_t mirrorAt, std::uint64_t now) noexcept { return node && mirrorAt && now - mirrorAt <= kAutoMs; }
inline constexpr U32 kMirrorSuccess = 1262961u, kMirrorGrace = 1262964u, kNodeMirror = 1262927u;
inline constexpr std::uint64_t kHideMs = 250u;
inline constexpr std::uint64_t kThrowTryMs = 400u;    // placed -> give up asking for the critical
inline constexpr std::uint64_t kParryLinkMs = 1200u;  // a parry this close to the mirror's success is the mirror's (its wave parries too)
inline constexpr std::uint64_t kVictimMs = 8000u;     // forget a parried enemy that never opened
inline constexpr std::uint64_t kPlanMs = 100u;        // landing spot re-checked this often while ready
inline constexpr float kReach = 14.f;                 // farther than this is not "going back"
inline constexpr float kMargin = 0.25f;               // stay this far inside the row's Dist
inline constexpr float kBody = 0.9f;                  // never closer than this to the enemy's base point
inline constexpr float kPi = 3.14159265f;
inline constexpr U32 kFxVanish = 1263833u, kFxStep = 1263834u, kFxAppear = 1263835u;   // BehaviorParam_PC -> Bullet, same ids
inline constexpr float kFxGap = 1.07f;                // one step effect per this many metres
inline constexpr std::uint64_t kFxLeadMs = 33u;       // the arrival mirror opens this long before she shows
inline constexpr int kFxMaxSteps = 13;
inline constexpr std::uint64_t kRevealMs = 90u;       // after the move at most this much longer hidden
inline constexpr int kSpotTries = 24;                 // body-fit tests per plan (each up to 30 rays)

struct Row { float dist{}, angMin{}, angMax{}, up{}, low{}, face{}; int dmy{-1}; int id{-1}; };
struct Plan { bool ok{}, here{}; SN::Position at{}; float yaw{}; int row{-1}; float gap{}; };
struct Victim { std::uint64_t handle{}, at{}; };
struct State {
    Victim victims[6]{};
    long seen{-1};
    std::uint64_t mirrorAt{}, planAt{}, due{}, tryUntil{};
    bool prevSuccess{}, prevGrace{}, prevRequest{}, ready{};
    std::uint64_t target{};
    Plan plan{};
    UP owner{};
    int phase{};   // 0 idle, 1 hidden, 2 placed: asking for the critical
    SN::Position from{}, shown{};      // the way's start, for the step effects; where she comes back into view
    std::uint64_t pressAt{};
    int steps{}, stepsDone{};
    bool opened{};                     // the arrival mirror is out
    std::uint64_t hideUntil{};         // hidden until she is seen at the new spot, or this moment
};
inline State g{};
inline std::atomic<U32> g_lines{};
inline bool LogOk() noexcept { return g_lines.fetch_add(1, std::memory_order_relaxed) < 200u; }

// ---- pure geometry (self-tested) ----
inline float Wrap(float a) noexcept { return std::remainder(a, 2.f * kPi); }
inline float Deg(float a) noexcept { return a * 180.f / kPi; }
// The game's test at 0x496a40..0x496a8d: difference in degrees within [min,max]; min > max means through 180.
inline bool AngleIn(float deg, float lo, float hi) noexcept {
    if (lo > hi) return deg >= lo || deg <= hi;
    return deg >= lo && deg <= hi;
}
inline constexpr bool CriticalType(int throwType) noexcept { return throwType >= 20 && throwType <= 25; }
inline constexpr int ConditionOf(int throwType) noexcept { return throwType - 10; }
inline constexpr bool Catalyst(int wepType) noexcept { return wepType == 57 || wepType == 61; }   // staff, sacred seal
// The step effects: how many, when (after the press) and how far along the way (0..1). Same layout as the preview.
inline int StepCount(float way) noexcept { return way < 0.3f ? 0 : std::clamp(static_cast<int>(std::lround(way / kFxGap)), 1, kFxMaxSteps); }
inline std::uint64_t StepAt(int i, int n) noexcept { return 42u + (kHideMs - 75u) * static_cast<std::uint64_t>(i) / static_cast<std::uint64_t>(n); }
inline float StepShare(int i, int n) noexcept { return (static_cast<float>(i) + 0.5f) / static_cast<float>(n); }
// A shot flies along +z of its rotation = (sin, cos), the opposite of a character's forward: along the way, or, when she stays
// where she is, where she faces.
inline float FxYaw(const SN::Position& from, const SN::Position& to, float faceYaw) noexcept {
    const float dx = to.x - from.x, dz = to.z - from.z;
    return dx * dx + dz * dz < 0.09f ? Wrap(faceYaw + kPi) : std::atan2(dx, dz);
}

// ---- native reads ----
inline constexpr UP kSearchRva = 0x490a50, kRowByIndexRva = 0xea3920, kRowCountRva = 0xea3640, kWeaponIdRva = 0x3cf0c0;
inline constexpr UP kWeaponRowRva = 0xea7fc0, kWeaponRefRva = 0xea9a60, kExtraHandRva = 0x3d4c10;
inline constexpr U8 kSearchBytes[] = {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x55,0x48,0x8d,0x6c,0x24,0xa9,0x48,0x81,0xec,0x90,0,0,0,
                                      0x48,0x8b,0xd9,0x80,0x79,0x38,0x00};
inline constexpr U8 kRowByIndexBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x8b,0xda,0x48,0x8b,0xf9,0x85,0xd2};
inline constexpr U8 kRowCountBytes[] = {0x48,0x83,0xec,0x28,0x48,0x8b,0x0d};
inline constexpr U8 kWeaponIdBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x01,0x33,0xdb,0x85,0xd2};
inline constexpr U8 kWeaponRowBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x41,0x54,0x41,0x56};
inline constexpr U8 kWeaponRefBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x30,0x8b,0xfa};
inline constexpr U8 kExtraHandBytes[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x01,0x48,0x8b,0xd9,0xff,0x90,0x78,0x01,0,0,0x3c,0x08};
inline int g_abi = -1;
inline bool Abi() noexcept {
    if (g_abi < 0) {
        bool ok = PC::AbiOk() && UB::Abi();
        __try {
            ok = ok && SN::Same(kSearchRva, kSearchBytes, sizeof kSearchBytes) && SN::Same(kRowByIndexRva, kRowByIndexBytes, sizeof kRowByIndexBytes)
                 && SN::Same(kRowCountRva, kRowCountBytes, sizeof kRowCountBytes) && SN::Same(kWeaponIdRva, kWeaponIdBytes, sizeof kWeaponIdBytes)
                 && SN::Same(kWeaponRowRva, kWeaponRowBytes, sizeof kWeaponRowBytes) && SN::Same(kWeaponRefRva, kWeaponRefBytes, sizeof kWeaponRefBytes)
                 && SN::Same(kExtraHandRva, kExtraHandBytes, sizeof kExtraHandBytes);
        } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
        g_abi = ok ? 1 : 0;
        Log(ok ? "MIRROR_RETURN_READY|guards=ok" : "MIRROR_RETURN_OFF|native_guard_mismatch");
    }
    return g_abi == 1;
}
// GF export: chr+8 handle of the enemy in the local player's parry number `seq` (1-based, as GetLocalParryCount).
using VictimFn = int(__cdecl*)(long, std::uint64_t*);
inline VictimFn g_victim{};
inline std::uint64_t g_victimLookupAt{};
inline bool VictimOf(long seq, std::uint64_t now, std::uint64_t& handle) noexcept {
    if (!g_victim && now >= g_victimLookupAt) {
        g_victimLookupAt = now + 5000u;
        if (const HMODULE m = GetModuleHandleW(L"NightreignGameplayFixes.dll"))
            g_victim = reinterpret_cast<VictimFn>(GetProcAddress(m, "GetLocalParryVictimV1"));
        Log("MIRROR_RETURN_VICTIM_SOURCE|found=%u", g_victim ? 1u : 0u);
    }
    if (!g_victim) return false;
    __try { return g_victim(seq, &handle) == 1 && static_cast<U32>(handle) != 0xffffffffu; }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_victim = nullptr; return false; }
}
// Bits 0..5 = SpEffect throwCondition 10..15 live on the character (the walk of 0x5091b0).
inline U8 Conditions(UP chr) noexcept {
    U8 bits = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190);
        if (!m || Read<UP>(m + 0x10) != chr) return 0;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x800c0003u) continue;
            const UP row = Read<UP>(node);
            const int c = row ? Read<U8>(row + 0x15c) : 0;
            if (c >= 10 && c <= 15) bits |= static_cast<U8>(1u << (c - 10));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return bits;
}
// Critical rows for one enemy model, by condition; the table never changes in a run, so one scan per model is kept.
struct RowSet { int chr{-1}; U8 n[6]{}; Row rows[6][10]{}; };
inline RowSet g_rows[8]{};
inline U32 g_rowsNext{};
inline const RowSet* RowsFor(int atkChr, int defChr) noexcept {
    for (const RowSet& s : g_rows) if (s.chr == defChr) return &s;
    RowSet& s = g_rows[g_rowsNext++ % 8u];
    s = {};
    __try {
        const U32 count = Fn<U32(__fastcall*)()>(kRowCountRva)();
        if (count > 20000u) return nullptr;
        for (U32 i = 0; i < count; ++i) {
            struct Ref { UP row{}; int id{-1}; int pad{}; UP more[2]{}; } ref{};
            Fn<void(__fastcall*)(void*, int)>(kRowByIndexRva)(&ref, static_cast<int>(i));
            if (!ref.row || Read<int>(ref.row, -1) != atkChr || Read<int>(ref.row + 4, -1) != defChr) continue;
            const int type = Read<U8>(ref.row + 0x38);
            if (!CriticalType(type)) continue;
            const int c = ConditionOf(type) - 10;
            if (s.n[c] >= 10) continue;
            s.rows[c][s.n[c]++] = Row{Read<float>(ref.row + 8), Read<float>(ref.row + 0xc), Read<float>(ref.row + 0x10),
                                      Read<float>(ref.row + 0x14), Read<float>(ref.row + 0x18), Read<float>(ref.row + 0x1c),
                                      Read<int>(ref.row + 0x5c, -1), ref.id};
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { s = {}; return nullptr; }
    s.chr = defChr;
    return &s;
}
// The attacking hand's weapon may do criticals (EquipParamWeapon +0x109 bit 4), the same question 0x493078..0x493168 asks:
// no row = yes, and the extra-hand state (0x3d4c10) reads weapon slot 6 instead.
// `lend`: the row of a staff or seal, which only this return may use.
struct Weapon { bool crits{}; UP lend{}; };
inline Weapon WeaponRowOf(int id) noexcept {
    struct Ref { int a{-1}; int pad{}; UP row{}; int b{-1}; int pad2{}; int c{-1}; int pad3{}; UP d{}; int e{}; int pad4{}; UP tail[2]{}; } ref{};
    static_assert(offsetof(Ref, row) == 8 && offsetof(Ref, c) == 0x18 && offsetof(Ref, d) == 0x20 && offsetof(Ref, e) == 0x28);
    Fn<void(__fastcall*)(void*, U32)>(kWeaponRefRva)(&ref.c, 0xffffffffu);
    Fn<void(__fastcall*)(void*, int)>(kWeaponRowRva)(&ref, id);
    if (!ref.row || (Read<U8>(ref.row + 0x109) & 0x10u)) return {true, 0};
    return {false, Catalyst(Read<std::uint16_t>(ref.row + 0x1A6)) ? ref.row : 0};
}
inline Weapon HeldWeapon(UP player) noexcept {
    __try {
        const UP vt = Read<UP>(player);
        const int style = reinterpret_cast<int(__fastcall*)(UP)>(Read<UP>(vt + 0x278))(player);
        if (Fn<bool(__fastcall*)(UP)>(kExtraHandRva)(player))
            return WeaponRowOf(reinterpret_cast<int(__fastcall*)(UP, U32)>(Read<UP>(vt + 0x250))(player, 6u));
        return WeaponRowOf(Fn<int(__fastcall*)(UP, U32)>(kWeaponIdRva)(player, style == 2 ? 0u : 1u));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
// The native critical search, true = it asked for one. -1 = it faulted.
inline int Search(UP module, UP lend) noexcept {
    __try {
        U8* const flag = lend ? reinterpret_cast<U8*>(lend + 0x109) : nullptr;
        const U8 kept = flag ? *flag : U8{};
        bool asked = false;
        __try {
            if (flag) *flag = static_cast<U8>(kept | 0x10u);
            asked = Fn<bool(__fastcall*)(UP)>(kSearchRva)(module);
        } __finally { if (flag) *flag = kept; }
        return asked ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
inline UP ThrowModule(UP player) noexcept {
    const UP modules = Read<UP>(player + 0x1b8);
    return modules ? Read<UP>(modules + 0x88) : 0;
}
// 0 = no throw asked for or running on this character ([module+10]+68).
inline int ThrowStateOf(UP chr) noexcept {
    const UP m = ThrowModule(chr), node = m ? Read<UP>(m + 0x10) : 0;
    return node ? Read<int>(node + 0x68, -1) : -1;
}
inline int Stamina(UP player) noexcept { const UP d = SN::DataModule(player); return d ? Read<int>(d + 0x15c, 0) : 0; }

// The game's own test (0x496880) for a character standing at `at` with `yaw`: height, distance, facing, facing difference.
inline bool Takes(const Row& row, const SN::Position& at, float yaw, const SN::Position& base, float foeYaw) noexcept {
    const float dx = base.x - at.x, dy = base.y - at.y, dz = base.z - at.z;
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(dy < row.up && dy > -row.low && len < row.dist && len > 0.001f)) return false;
    if (!((-std::sin(yaw) * dx - std::cos(yaw) * dz) / len > std::cos(row.face * kPi / 180.f))) return false;
    return AngleIn(Deg(Wrap(foeYaw - yaw)), row.angMin, row.angMax);
}
// Where to stand for a critical on this enemy: inside the row's reach on the side the player comes from, or the nearest side
// the row accepts, with room for the body. `here`: the critical already works from where the player stands, R1 alone does it. Rows with a reference dmy (big bodies) measure from it.
// `lent`: a staff or seal, whose R1 never does it, or 镜返, which waits for no R1: in reach already = done from where she stands.
inline Plan PlanFor(UP player, const SN::Reading& me, const SN::Reading& foe, U8 conditions, bool lent) noexcept {
    Plan best{};
    const RowSet* set = RowsFor(static_cast<int>(Read<U32>(player + 0x6c)), static_cast<int>(Read<U32>(foe.identity.actor + 0x6c)));
    if (!set) return best;
    const float foeYaw = SN::Yaw(foe.identity.actor), myYaw = SN::Yaw(player);
    UB::Vec start{};
    int tries = 0;
    if (!UB::Current(player, start)) return best;
    for (int c = 0; c < 6 && !best.ok; ++c) {
        if (!(conditions & (1u << c))) continue;
        for (int i = 0; i < set->n[c] && !best.ok; ++i) {
            const Row& row = set->rows[c][i];
            SN::Position base = foe.point, unused{};
            if (row.dmy >= 0) { SN::Position p{}; if (PC::DmyPose(foe.identity.actor, row.dmy, p, unused)) base = p; }
            if (Takes(row, me.point, myYaw, base, foeYaw)) {
                if (lent) return Plan{true, true, me.point, myYaw, row.id, 0.f};
                best.here = true;
                return best;
            }
            const float mine = std::atan2(me.point.x - base.x, me.point.z - base.z);
            const float reach = std::max(kBody, row.dist - kMargin);
            // sides to try: where the player is, then turning away from it in 30 degree steps
            for (int k = 0; k < 12 && !best.ok; ++k) {
                const float side = mine + (k % 2 ? 1.f : -1.f) * static_cast<float>((k + 1) / 2) * (kPi / 6.f);
                const float yaw = Wrap(side);   // forward = -(sin, cos) of the yaw, so this looks back at the enemy
                if (!AngleIn(Deg(Wrap(foeYaw - yaw)), row.angMin, row.angMax)) continue;
                for (float d = reach; d >= kBody - 0.001f; d -= 0.3f) {
                    if (++tries > kSpotTries) return best;
                    const float x = base.x + std::sin(side) * d, z = base.z + std::cos(side) * d;
                    const float dx = x - start.x, dz = z - start.z, len = std::sqrt(dx * dx + dz * dz);
                    UB::Vec out{}; UB::Rejects why{};
                    int fits = 0;
                    if (len < 0.3f) { out = start; fits = 1; }
                    else fits = UB::Spot(start, dx / len, dz / len, len, out, why);
                    if (fits < 0) return best;
                    if (!fits) continue;
                    if (!Takes(row, SN::Position{out.x, out.y, out.z, 1.f}, yaw, base, foeYaw)) continue;
                    best = Plan{true, false, SN::Position{out.x, out.y, out.z, 1.f}, yaw, row.id, len};
                    break;
                }
            }
        }
    }
    return best;
}

inline void Drop(UP player, const char* why) noexcept {
    if (g.ready || SN::HasEffect(player, kReady)) recluse_tree::RemoveLocal(player, kReady, why);
    g.ready = false;
}
inline void Remember(std::uint64_t handle, std::uint64_t now) noexcept {
    Victim* slot = &g.victims[0];
    for (Victim& v : g.victims) {
        if (v.handle == handle) { v.at = now; return; }
        if (v.at < slot->at) slot = &v;
    }
    *slot = {handle, now};
}
// The mirror's parries: every count step within kParryLinkMs of its success (the native parry comes just before, the wave after).
inline void WatchParries(UP player, std::uint64_t now) noexcept {
    const bool ok = SN::HasEffect(player, kMirrorSuccess), grace = SN::HasEffect(player, kMirrorGrace);
    if ((ok && !g.prevSuccess) || (grace && !g.prevGrace)) g.mirrorAt = now;
    g.prevSuccess = ok; g.prevGrace = grace;
    const long n = recluse_tree::LocalParryCount(now);
    if (n < 0) return;
    if (g.seen < 0) { g.seen = n; return; }
    const bool linked = g.mirrorAt && now - g.mirrorAt <= kParryLinkMs;
    // a parry the mirror has not confirmed yet waits; one older than the link time is somebody else's
    static std::uint64_t waiting{};
    if (n > g.seen && !waiting) waiting = now;
    if (n > g.seen && linked) {
        for (long s = std::max(g.seen + 1, n - 5); s <= n; ++s) {
            std::uint64_t h = 0;
            if (VictimOf(s, now, h)) Remember(h, now);
        }
        g.seen = n; waiting = 0;
    } else if (waiting && now - waiting > 300u) { g.seen = n; waiting = 0; }
}
inline bool Usable(UP world, const Victim& v, std::uint64_t now, const SN::Reading& me, SN::Reading& foe, U8& cond, float& dist) noexcept {
    if (!v.handle || now - v.at > kVictimMs) return false;
    UP chr = 0;
    __try { chr = SN::Resolve(world, v.handle); } __except (EXCEPTION_EXECUTE_HANDLER) { chr = 0; }
    if (!chr) return false;
    foe = SN::ReadActor(world, chr);
    if (!foe.valid || foe.hp == 0) return false;
    cond = Conditions(chr);
    if (!cond || ThrowStateOf(chr) != 0) return false;
    const float dx = foe.point.x - me.point.x, dy = foe.point.y - me.point.y, dz = foe.point.z - me.point.z;
    dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    return dist <= kReach;
}
inline void Emit(UP player, U32 row, const SN::Position& at) noexcept {
    const SN::Position rot{0.f, FxYaw(g.from, g.plan.at, g.plan.yaw), 0.f, 1.f};
    PC::ShotInfo info{};
    const bool ok = PC::EmitAsPlayer(player, row, at, rot, PC::kSourceNone, &info);
    if (LogOk()) Log("MIRROR_RETURN_FX|row=%u|ok=%u|bullet=%d|at=%.2f,%.2f,%.2f|yaw=%.2f", row, unsigned(ok), info.bullet, static_cast<double>(at.x),
                     static_cast<double>(at.y), static_cast<double>(at.z), static_cast<double>(rot.y));
}
inline void Finish(const char* why) noexcept {
    if (LogOk()) Log("MIRROR_RETURN_END|%s", why);
    g.phase = 0; g.target = 0; g.plan = {};
}
// Keep the fast critical. When its target is in the throw at the muzzle frame,
// hold only the gravity shot, never the overload probe or a second copy of the spell.
struct MirrorOrb {
    UP player{};
    std::uint64_t cast{}, target{}, captured{};
    SN::Position pos{}, rot{};
};
inline MirrorOrb orb{};
inline recluse_tree::CloneScene orbScene{};
inline constexpr bool SameOrbCast(std::uint64_t trigger, std::uint64_t cast, std::uint64_t press) noexcept {
    return trigger && cast >= trigger && cast - trigger <= 300u && press >= cast && press - trigger <= kAutoMs;
}
inline constexpr bool OrbStep(const PC::Step& st) noexcept {
    return st.kind == PC::kStepMagic && st.id == 8020u && st.slot == 0;
}
inline void ArmOrb(UP player, std::uint64_t target, std::uint64_t now) noexcept {
    const auto& clone = recluse_tree::g_localClone;
    const auto trigger = recluse_tree::g_st.mirrorCocktailAt;
    if (!orb.captured && target && clone.bulletOwner == player && clone.script == &recluse_tree::kPhantomScripts[10] &&
        SameOrbCast(trigger, clone.castAtMs, now)) {
        orb = {player, clone.castAtMs, target};
        orbScene = recluse_tree::g_scene;
    }
}
inline bool DeferOrb(UP player, std::uint64_t cast, const PC::Step& st, const SN::Position& pos, const SN::Position& rot) noexcept {
    if (!OrbStep(st) || !cast || orb.cast != cast || orb.player != player || !orb.target || orb.captured) return false;
    const UP victim = SN::Resolve(SN::World(), orb.target);
    if (!victim || Read<std::uint64_t>(victim + 8) != orb.target || ThrowStateOf(player) <= 0 || ThrowStateOf(victim) <= 0) return false;
    orb.pos = pos; orb.rot = rot; orb.captured = GetTickCount64();
    if (LogOk()) Log("MIRROR_ORB_HOLD|cast=%llu|target=%llx", cast, orb.target);
    return true;
}
enum class OrbAction { Wait, Cancel, Release };
inline constexpr OrbAction OrbDue(bool sameScene, bool alive, bool throwing, std::uint64_t age) noexcept {
    if (!sameScene || !alive) return OrbAction::Cancel;
    return throwing && age < kVictimMs ? OrbAction::Wait : OrbAction::Release;
}
inline void TickOrb(UP player, std::uint64_t now) noexcept {
    if (!orb.cast) return;
    const auto& scene = recluse_tree::g_scene;
    const bool same = orb.player == player && scene.player == player && scene.world == SN::World() &&
        scene.Open() && scene.hero == 6 && !scene.Changed(orbScene);
    if (!orb.captured) {
        if (!same || now - orb.cast > kVictimMs) orb = {};
        return;
    }
    int hp = 0, cap = 0;
    const bool alive = same && recluse_tree::ReadHp(player, hp, cap) && hp > 0;
    const UP victim = alive ? SN::Resolve(scene.world, orb.target) : 0;
    const bool throwing = victim && Read<std::uint64_t>(victim + 8) == orb.target && ThrowStateOf(victim) > 0;
    const auto age = now >= orb.captured ? now - orb.captured : 0u;
    const auto action = OrbDue(same, alive, throwing, age);
    if (action == OrbAction::Wait) return;
    const auto shot = orb;
    orb = {}; // consume before calling into the engine
    const bool fired = action == OrbAction::Release &&
        PC::EmitMagicAsPlayer(player, 8020u, 0, shot.pos, shot.rot, PC::kSourceTechnique);
    if (LogOk()) Log("MIRROR_ORB_END|cast=%llu|held=%llu|release=%u|fired=%u", shot.cast, age,
                     unsigned(action == OrbAction::Release), unsigned(fired));
}

inline void Tick(UP player, std::uint64_t now) noexcept {
    TickOrb(player, now);
    if (g.owner != player) { const long seen = g.seen; g = {}; g.owner = player; g.seen = seen; }
    if (!SN::HasEffect(player, kNodeMirror)) { if (g.ready) Drop(player, "mirror_return_no_node"); g.phase = 0; return; }
    WatchParries(player, now);
    if (g.hideUntil) {
        // shown the frame she stands there, so neither the old spot nor the start of the critical flickers
        const SN::Position p = SN::CurrentPoint(player);
        const float dx = p.x - g.shown.x, dy = p.y - g.shown.y, dz = p.z - g.shown.z;
        if (now >= g.hideUntil || dx * dx + dy * dy + dz * dz < 0.64f) {
            if (SN::HasEffect(player, kVanish)) recluse_tree::RemoveLocal(player, kVanish, "mirror_return_shown");
            g.hideUntil = 0;
        }
    }
    const bool request = SN::HasEffect(player, kRequest);
    const bool pressed = request && !g.prevRequest;
    g.prevRequest = request;
    const bool autoOpen = AutoOpen(SN::HasEffect(player, kNodeAuto), g.mirrorAt, now);
    const UP world = SN::World();
    if (g.phase == 0 && !pressed && !g.victims[0].handle && !g.victims[1].handle && !g.ready) return;
    if (!Abi()) return;
    const SN::Reading me = SN::ReadActor(world, player);
    if (!me.valid || !me.local || me.hp == 0) { Drop(player, "mirror_return_down"); if (g.phase) Finish("player_down"); return; }

    if (g.phase == 0) {
        // nearest parried enemy that is open right now; the landing spot is looked for again only every kPlanMs
        SN::Reading foe{}, closest{}; U8 cond = 0, nearCond = 0; float dist = 0, nearDist = 1e9f; std::uint64_t handle = 0;
        for (Victim& v : g.victims) {
            if (v.handle && now - v.at > kVictimMs) v = {};
            if (Usable(world, v, now, me, foe, cond, dist) && dist < nearDist) { closest = foe; nearCond = cond; nearDist = dist; handle = v.handle; }
        }
        const Weapon held = handle ? HeldWeapon(player) : Weapon{};
        const bool able = handle && ThrowStateOf(player) == 0 && Stamina(player) > 0 && (held.crits || held.lend);
        if (able && (now >= g.planAt || g.target != handle || pressed)) {
            g.planAt = now + kPlanMs;
            g.target = handle;
            g.plan = PlanFor(player, me, closest, nearCond, held.lend != 0 || autoOpen);
        }
        const bool open = able && g.plan.ok;
        if (open != g.ready) {
            if (open) recluse_tree::ApplyLocal(player, kReady, "mirror_return_ready"); else Drop(player, "mirror_return_closed");
            g.ready = open;
            if (LogOk()) Log("MIRROR_RETURN_STATE|ready=%u|here=%u|cond=%02X|dist=%.2f|row=%d|chr=%u", unsigned(open), unsigned(g.plan.here), unsigned(nearCond),
                             handle ? static_cast<double>(nearDist) : -1.0, g.plan.row, closest.identity.model);
        } else if (open && !SN::HasEffect(player, kReady)) recluse_tree::ApplyLocal(player, kReady, "mirror_return_ready_again");
        if (pressed) {
            if (!open) { if (LogOk()) Log("MIRROR_RETURN_LATE|the enemy closed between the press and this frame"); return; }
            if (autoOpen) ArmOrb(player, handle, now);
            g.phase = 1; g.due = now + kHideMs; g.pressAt = now; g.from = me.point; g.opened = false;
            g.steps = StepCount(g.plan.gap); g.stepsDone = 0;
            Emit(player, kFxVanish, g.from);
            Drop(player, "mirror_return_used");
            if (LogOk()) Log("MIRROR_RETURN_PRESS|dist=%.2f|row=%d|move=%.2f|lent=%u|steps=%d|auto=%u|after=%llu", static_cast<double>(nearDist), g.plan.row,
                             static_cast<double>(g.plan.gap), held.lend ? 1u : 0u, g.steps, unsigned(autoOpen), now - g.mirrorAt);
        }
        return;
    }
    if (g.phase == 1) {
        if (ThrowStateOf(player) != 0) {   // her own R1 got there first, or something grabbed her: never move her out of a throw
            if (SN::HasEffect(player, kVanish)) recluse_tree::RemoveLocal(player, kVanish, "mirror_return_thrown");
            Finish("already_in_a_throw");
            return;
        }
        for (; g.stepsDone < g.steps && now >= g.pressAt + StepAt(g.stepsDone, g.steps); ++g.stepsDone) {
            const float k = StepShare(g.stepsDone, g.steps);
            Emit(player, kFxStep, SN::Position{g.from.x + (g.plan.at.x - g.from.x) * k, g.from.y + (g.plan.at.y - g.from.y) * k,
                                               g.from.z + (g.plan.at.z - g.from.z) * k, 1.f});
        }
        if (!g.opened && now + kFxLeadMs >= g.due) {
            Victim v{g.target, now}; SN::Reading foe{}; U8 cond = 0; float dist = 0;
            // the enemy may have slid since the press: aim again; if that finds no room, the spot from the press still stands
            if (Usable(world, v, now, me, foe, cond, dist)) {
                const Plan again = PlanFor(player, me, foe, cond, HeldWeapon(player).lend != 0 || autoOpen);
                if (again.ok) g.plan = again;
            }
            g.opened = true;
            Emit(player, kFxAppear, g.plan.at);
        }
        if (now < g.due) return;
        const bool moved = SN::WarpTo(me.identity, g.plan.at, SN::Position{0.f, g.plan.yaw, 0.f, 0.f}, true);
        recluse_tree::ApplyLocal(player, kAppear, "mirror_return_appear");
        if (LogOk()) Log("MIRROR_RETURN_MOVE|submitted=%u|row=%d|to=%.2f,%.2f,%.2f|yaw=%.2f", unsigned(moved), g.plan.row,
                         static_cast<double>(g.plan.at.x), static_cast<double>(g.plan.at.y), static_cast<double>(g.plan.at.z), static_cast<double>(g.plan.yaw));
        g.shown = g.plan.at; g.hideUntil = moved ? now + kRevealMs : now;
        if (!moved) { Finish("warp_refused"); return; }
        g.phase = 2; g.tryUntil = now + kThrowTryMs;
        return;
    }
    // placed: the native search each frame until it asks for the critical (the first frames may still hold the old pose)
    if (ThrowStateOf(player) != 0) { Finish("critical"); return; }
    if (now >= g.tryUntil) { Finish("critical_not_taken"); return; }
    if (const UP module = ThrowModule(player)) {
        const int asked = Search(module, HeldWeapon(player).lend);
        if (asked) Finish(asked > 0 ? "critical" : "search_fault");
    }
}

#ifdef NATIVE_SELFTEST
inline int SelfTest() noexcept {
    static_assert(SameOrbCast(1000, 1016, 1219) && !SameOrbCast(0, 16, 219) && !SameOrbCast(1000, 1500, 1700));
    static_assert(OrbStep(recluse_tree::kPhantomScripts[10].steps[0]) && !OrbStep(recluse_tree::kPhantomScripts[10].steps[1]));
    static_assert(OrbDue(true,true,true,1200) == OrbAction::Wait && OrbDue(true,true,false,1400) == OrbAction::Release);
    static_assert(OrbDue(true,true,true,kVictimMs) == OrbAction::Release && OrbDue(false,true,false,50) == OrbAction::Cancel &&
                  OrbDue(true,false,false,50) == OrbAction::Cancel);
    puts("MIRROR_ORB_PASS|only_gravity_main|throw_end|timeout|map|death");
    // front-only rows are written (90,-90): facing each other = 180 passes, same way = 0 fails
    if (!AngleIn(180.f, 90.f, -90.f) || !AngleIn(-170.f, 90.f, -90.f) || AngleIn(0.f, 90.f, -90.f) || AngleIn(45.f, 90.f, -90.f)) return 1;
    if (!AngleIn(0.f, -90.f, 90.f) || AngleIn(120.f, -90.f, 90.f) || !AngleIn(-179.f, -180.f, 180.f)) return 2;
    static_assert(CriticalType(20) && CriticalType(25) && !CriticalType(1) && !CriticalType(70) && ConditionOf(20) == 10 && ConditionOf(25) == 15);
    // standing on any side of the enemy: forward -(sin, cos) points at it, and an enemy looking back differs by 180
    for (int i = 0; i < 8; ++i) {
        const float side = static_cast<float>(i) * kPi / 4.f, yaw = Wrap(side), foeYaw = Wrap(side + kPi);
        const float px = std::sin(side) * 1.5f, pz = std::cos(side) * 1.5f;   // the player, the enemy at the origin
        if (-std::sin(yaw) * -px + -std::cos(yaw) * -pz < 1.499f) return 3;
        if (-std::sin(foeYaw) * px + -std::cos(foeYaw) * pz < 1.499f) return 4;
        if (!AngleIn(Deg(Wrap(foeYaw - yaw)), 90.f, -90.f) || AngleIn(Deg(Wrap(yaw - yaw)), 90.f, -90.f)) return 7;
    }
    // a plain parried row (1.8 m, front only, 60 degrees): in front works, behind, turned away, too far or too high does not
    const Row plain{1.8f, 90.f, -90.f, 0.65f, 0.65f, 60.f, -1, 1};
    const SN::Position foe{0.f, 0.f, 0.f, 1.f}, front{0.f, 0.f, -1.5f, 1.f}, back{0.f, 0.f, 1.5f, 1.f};   // yaw 0 looks along -z
    if (!Takes(plain, front, kPi, foe, 0.f) || Takes(plain, back, 0.f, foe, 0.f) || Takes(plain, front, 0.f, foe, 0.f)) return 8;
    if (Takes(plain, {0.f, 0.f, -1.9f, 1.f}, kPi, foe, 0.f) || Takes(plain, {0.f, 0.7f, -1.5f, 1.f}, kPi, foe, 0.f)) return 9;
    static_assert(kHideMs + 50u <= 300u, "press to critical stays about 0.3 s");
    static_assert(AutoOpen(true, 1000u, 1000u) && AutoOpen(true, 1000u, 1000u + kAutoMs) && !AutoOpen(true, 1000u, 1001u + kAutoMs)
                  && !AutoOpen(true, 0u, 5u) && !AutoOpen(false, 1000u, 1000u), "镜返 only follows the mirror's own success");
    static_assert(Catalyst(57) && Catalyst(61) && !Catalyst(3) && !Catalyst(87) && !Catalyst(0));
    // the effects: +z runs from the start to the landing spot; standing still, toward the enemy she faces
    if (std::fabs(Wrap(FxYaw({0.f, 0.f, 0.f, 1.f}, {3.f, 0.f, 0.f, 1.f}, 0.f) - kPi / 2.f)) > 0.001f) return 10;
    if (std::fabs(Wrap(FxYaw({1.f, 0.f, 1.f, 1.f}, {1.f, 0.f, 1.f, 1.f}, 0.f) - kPi)) > 0.001f) return 11;
    if (StepCount(0.f) != 0 || StepCount(1.f) != 1 || StepCount(4.f) != 4 || StepCount(100.f) != kFxMaxSteps) return 12;
    for (int n = 1; n <= kFxMaxSteps; ++n) for (int i = 0; i < n; ++i) {
        if (StepAt(i, n) + kFxLeadMs > kHideMs || StepShare(i, n) <= 0.f || StepShare(i, n) >= 1.f) return 13;
        if (i && StepAt(i, n) < StepAt(i - 1, n)) return 14;
    }
    g = {}; Remember(5, 100); Remember(6, 200); Remember(5, 300);
    if (g.victims[0].handle != 5 || g.victims[0].at != 300 || g.victims[1].handle != 6) return 5;
    for (std::uint64_t h = 10; h < 16; ++h) Remember(h, 400 + h);
    for (const Victim& v : g.victims) if (v.handle < 10) return 6;   // the oldest go first
    g = {};
    puts("MIRROR_RETURN_SELFTEST_PASS|angles|facing|types|victims|effects|1229_auto");
    return 0;
}
#endif
}
