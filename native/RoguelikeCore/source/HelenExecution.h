#pragma once
#include <cmath>
// teammates nearby, it could use that rapid-stabbing move instead of stealing the execution」, 「summon Helen on an enemy that can
// be backstabbed, ... let's go with a cooldown」, 「executions should carry our new Lethal mechanic damage」, 「Whether to use the
// fast combo stab depends on whether the teammate wants to execute」.
// Later on 「there's no need to restrict Sacred Marks anymore」 - any weapon in hand; her damage is still a seal's, of the
// held weapon's rarity.
// With an enemy locked on, this keeps the marker kOpen on the player while Helen has something to do there. c0000.hks (ExecSummon) then answers R1 with her normal summoning gesture and the request kRequest. The
// gesture's own event calls the family module; at that one call the landing spot becomes ours:
//   standing enemy  -> behind it, the backstab (throw type 1), 20 s cooldown
//   stance-broken   -> behind it (in front for bodies that only have a front critical), the critical (throw type 25)
//   stance-broken and a teammate is on it -> her four rapid stabs from the side; the enemy does not flinch, so it stays open
// The throws are the game's own: ThrowParam 1268000.. pairs c3703 with every enemy the player can do, judges 350 / 351.

// Native facts (exe 9545e873; re/ in the task Work):
// - The slots hold the chr+78 kind of handle (0x519140 resolves it, as the module's own update does), not the chr+8 kind that
//   SN::Resolve and the lock-on use.
// - Family table [[[player+1b8]+160]+10] (0x460820 is the way in), slots +10 + i*60 (0 = Helen): +0 handle, +8 state (0 waiting unseen, 0A arriving, 0B on the
//   field), +0C BuddyParam, +14 just summoned, +20 landing point, +30 landing yaw, +54 bit 3 cleared by a summon.
// - 0x386d20(module, slot) has two ways in: the gesture's TAE event (0x413b65 -> 0x460d00 -> jne 0x386d20), the one R1 takes, and
//   What it does: picks the spot beside the player. The next module update moves the unit
//   to +20 / +30 and starts its arrival, so the original runs first and our spot then replaces its own. For a unit on the field the
//   call only brings it back to the player; that one is swallowed and she is moved directly.
// - GameplayFixes hooks the entry of 0x6c3200 and RevenantFix that of 0x386d20 (both call through) some seconds after this DLL is
//   up, so Entry() takes a jump over the first bytes. v1 compared the bare bytes and switched the whole node off in every session.
// - 0x491060(attacker's throw module, victim, request): row match by AtkChrId / DefChrId (chr+6c), throwTypeId (row+20, 0 for every
//   critical and backstab), distance, facing, the victim's open state (it tells type 1 from type 25), sphere cast; true = a throw
//   starts. The player's search (0x490a50) ends there too. 0x490cf0 is the grab attack's way in: its number is a throwTypeId and it
//   needs a victim flagged this frame (node+168 bit 0), so it never starts one of these.
// - 0x6c3200 = attack power of a weapon with an attack row, the menu's way (0x8210d0): 0x33e360 fills the defaults, 0x502830 adds
//   the active effects. Rows with isAddBaseAtk come out as flat x spell power. out: physical, magic, fire, lightning, holy.
namespace helen_exec {
namespace SN = sinner_native;
namespace PC = player_clone;
namespace UB = undertaker_blink;
namespace MR = mirror_return;
inline constexpr U32 kNode = 1268000u, kOpen = 1268001u, kRequest = 1268002u, kHold = 1268003u, kStance = 103010u;
inline constexpr U32 kModel = 3703u, kAtkBack = 1268050u, kAtkFront = 1268051u;
inline constexpr float kFlatBack = 140.f, kFlatFront = 200.f;      // atkDark of those two rows
inline constexpr int kPowerAmbush = 3450500, kPowerExecute = 3450510;   // AtkParam_Pc: holy 140 / 200 with isAddBaseAtk
inline constexpr U32 kStabs = 20030u;
inline constexpr int kBackstab = 1, kCritical = 25;
inline constexpr std::uint64_t kCooldownMs = 20000u, kLookMs = 80u, kArmMs = 1500u, kLandMs = 1500u, kTakeMs = 2000u, kRetryMs = 60u, kMoveMs = 300u;
inline constexpr std::uint64_t kThrowMs = 8000u, kStabsMs = 3300u, kBrokenMs = 6000u, kGoneMs = 500u;
inline constexpr float kFoeReach = 32.f, kSpotReach = 34.f;
inline constexpr float kPi = 3.14159265f;
inline constexpr U32 kArriving = 35u;     // her arrival clip (a004_001830) renews it for 1.67 s: throwCondition 1, no throw starts from or on her
inline constexpr U32 kHide = 1263872u;    // unseen for up to 0.4 s (the mirror's vanish): the frames between her old spot and the throw's own fade-in
// The hold points on her model (scripts/containers.ps1), metres ahead of her: the throw puts the enemy exactly there, so she lands
// at that distance and nobody slides. 231 / 233 look her way (from behind), 232 / 234 look back at her (from the front).
inline constexpr float Hold(int dmy) noexcept { return dmy == 231 ? .726f : dmy == 232 ? .778f : dmy == 233 ? 1.721f : dmy == 234 ? 1.126f : 0.f; }

enum class Mode : U8 { None, Ambush, Execute, Stabs };
struct Row { MR::Row take{}; bool front{}; int hold{}, grip{}; };      // hold = the point on her the enemy is put on, grip = the point on the enemy she is put on
struct RowSet { int chr{-1}; U8 backs{}, crits{}; Row back[4]{}, crit[12]{}; };
struct Plan { bool ok{}; SN::Position at{}; float yaw{}; int row{-1}; };

// ---- decisions (pure, self-tested) ----
// throwState: 0 = the enemy is in no throw, 2 / 4 = it is about to be / being thrown (1 / 3 = it grabs somebody itself). `broken` = it can take a critical now, `recent` = it could a moment ago (a running
// critical takes the condition away). A throw on an enemy that was never open is a grab of its own or somebody's backstab.
inline constexpr Mode Decide(bool broken, bool recent, int throwState, bool canCrit, bool canBack, bool cooled, bool mateWants) noexcept {
    if (throwState != 0) return (throwState == 2 || throwState == 4) && (broken || recent) ? Mode::Stabs : Mode::None;
    if (broken) return mateWants ? Mode::Stabs : canCrit ? Mode::Execute : Mode::None;
    return canBack && cooled ? Mode::Ambush : Mode::None;
}
// The last look, right before she acts: up to 2 s lie between the press and this, and the enemy may have got up or a teammate come in.
// Stabs stay stabs while it is open, or a teammate stepping in and out of reach would send her to and fro.
enum class Last : U8 { Go, Change, Wait };
inline constexpr Last LastLook(Mode planned, Mode now) noexcept {
    if (now == Mode::None) return Last::Wait;
    return planned == now || (planned == Mode::Stabs && now == Mode::Execute) ? Last::Go : Last::Change;
}
// Does a teammate mean to take this critical? Able to, looking at the enemy, and on the way to it or just got there. Someone who
// has stood in reach for a while without taking it is fighting on, not executing.
struct Mate { bool able{}; float dist{}, closing{}, look{}; std::uint64_t near_{}; };   // metres, m/s towards it, degrees off, ms in reach
inline constexpr bool Wants(const Mate& m) noexcept {
    if (!m.able || m.look > 60.f) return false;
    return (m.dist <= 8.f && m.closing > 1.5f) || (m.dist <= 3.5f && m.near_ <= 2500u);
}
// The facing difference (enemy - attacker, degrees) in the middle of a row's range; min > max goes through 180.
inline float Middle(float lo, float hi) noexcept { return lo <= hi ? (lo + hi) * .5f : MR::Deg(MR::Wrap(((lo + hi + 360.f) * .5f) * kPi / 180.f)); }
inline float StandOff(float reach) noexcept { return std::clamp(reach * .7f, .9f, 3.f); }

// ---- state ----
struct Seen { UP actor{}; SN::Position at{}; std::uint64_t t{}, nearSince{}; float closing{}; };
struct State {
    UP owner{};
    int phase{};                     // 0 watching, 1 pressed: waiting for the gesture, 2 landing, 3 in the throw, 4 stabbing
    std::uint64_t target{}, lookAt{}, due{}, tryAt{}, cooledAt{}, brokenAt{}, brokenSeen{}, brokenOf{}, farAt{}, goneAt{}, heldAt{}, changedAt{};   // brokenAt = when this enemy opened, brokenSeen = last seen open
    bool open{}, prevRequest{}, placed{};
    bool back{}, letGo{};      // the throw she is in: from behind; taken back, for the log
    Mode mode{Mode::None};
    Plan plan{};
    UP helen{}, familySlot{};
    std::uint64_t familyId{}, actorId{};
    recluse_tree::CloneScene scene{};
    bool stopping{};
    Seen mates[8]{};
    U32 told{~0u};                   // the last reason logged
    std::uint64_t pressedAt{}, landedAt{}, movedAt{}, thrownAt{};
    int hide{};                      // 1 = to be hidden before the move, 2 = hidden
    int poses{};                     // how many poses of this throw are in the log
    U8 from{};                       // her state at the press
    bool explained{};
};
inline State g{};
struct Asleep { UP world{}, actor{}; std::uint64_t handle{}; };
inline Asleep asleep{};                    // Helen while her own AI is off by us. Not in State: a failed reading, a new player object or a fault must not leave her standing there
inline SRWLOCK gLock = SRWLOCK_INIT;       // the gate runs inside the player's own animation events
inline std::atomic<UP> striker{};          // Helen while her throw's damage is ours
inline std::atomic<float> strikePower{};   // attack power of that hit before defence
inline std::atomic<U32> lines{};
inline bool LogOk() noexcept { return lines.fetch_add(1, std::memory_order_relaxed) < 400u; }
inline std::atomic<U32> watchLines{};      // its own share, so that looking around can't use up the lines of the summons
inline bool WatchLogOk() noexcept { return watchLines.fetch_add(1, std::memory_order_relaxed) < 300u; }
inline const char* Name(Mode m) noexcept { return m == Mode::Ambush ? "ambush" : m == Mode::Execute ? "execute" : m == Mode::Stabs ? "stabs" : "none"; }

// ---- native ----
inline constexpr UP kCallRva = 0x38618b, kSummonRva = 0x386d20, kThrowRva = 0x491060, kPowerRva = 0x6c3200, kPowerInitRva = 0x33e360, kPowerFxRva = 0x502830;
inline constexpr std::array<U8, 5> CallBytes{0xE8, 0x90, 0x0B, 0x00, 0x00};
inline constexpr UP kEventRva = 0x413b65, kEventWayRva = 0x460d00;      // call 0x460d00: mov rcx,[rcx+10]; test rcx,rcx; jne 0x386d20
inline constexpr std::array<U8, 5> EventBytes{0xE8, 0x96, 0xD1, 0x04, 0x00};
inline constexpr U8 kEventWayBytes[] = {0x48,0x8b,0x49,0x10,0x48,0x85,0xc9,0x0f,0x85,0x13,0x60,0xf2,0xff};
inline constexpr UP RelayOffset = 0xE660, RelayEvent = 0xE670, RelayLimit = 0x20;   // near page: 0xE6xx, after JiahaoSpawnHook's 0xE600 / 0xE620; checked zero before writing
inline constexpr U8 kSummonBytes[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x55,0x56,0x57,0x48,0x8d,0x68,0xa1,0x48,0x81,0xec,0xc0,0,0,0};
inline constexpr U8 kThrowBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x48,0x89,0x7c,0x24,0x18,0x55,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x50};
inline constexpr U8 kPowerBytes[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x44,0x89,0x40,0x18,0x48,0x89,0x48,0x08,0x55,0x56,0x57,0x41,0x54};
inline constexpr U8 kPowerInitBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x33,0xff,0xc7,0x41,0x08,0xff,0xff,0xff,0xff,0x48,0x89,0x39};
inline constexpr U8 kPowerFxBytes[] = {0x48,0x8b,0xc4,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xa8,0xa8,0xfd,0xff,0xff};
inline constexpr UP kThrowStateRva = 0x490e60;      // the enemy script's act(136, state): mov rcx,[rcx+10]; jmp 0x494bd0 ([+68] = edx)
inline constexpr U8 kThrowStateBytes[] = {0x48,0x8b,0x49,0x10,0xe9,0x67,0x3d,0x00,0x00};
inline constexpr UP kWayInRva = 0x460820;      // mov rcx,[rcx+10]; test rcx,rcx; jne 0x3860d0
inline constexpr U8 kWayInBytes[] = {0x48,0x8b,0x49,0x10,0x48,0x85,0xc9,0x0f,0x85,0xa3,0x58,0xf2,0xff};
inline constexpr UP kFamilyResolveRva = 0x519140;   // (WorldChrMan, handle of chr+78) -> chr
inline constexpr U8 kFamilyResolveBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x54,0x24,0x10,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x48};
// BuddyDisappear's act(2030): 3f64da -> 38b280 -> 3871f0(module, &entityId).
// The same finalizer runs directly at 387ed2 on death. It removes the unit, resets
// the slot and notifies peers. It does NOT erase the native redeploy flags of 16.
inline constexpr UP kRecallDoneRva = 0x3871f0;
inline constexpr U8 kRecallDoneBytes[] = {0x48,0x89,0x5c,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x83,0xec,0x60};
using SummonFn = void(__fastcall*)(UP module, int slot);
inline SummonFn original{};
inline bool hooked{};
inline int abi = -1;
inline bool calcOk{};      // the damage calculator is as expected; without it the numbers come from Estimate()
// A function entry as shipped, or behind another DLL's hook: a 5-byte jump (E9) or a 14-byte one (FF 25 + address), then the
// original bytes or the hook's padding, at least four of them ours.
inline bool Entry(const U8* at, const U8* want, std::size_t n) noexcept {
    const std::size_t skip = at[0] == 0xE9 ? 5u : at[0] == 0xFF && at[1] == 0x25 && !at[2] && !at[3] && !at[4] && !at[5] ? 14u : 0u;
    std::size_t same = 0;
    for (std::size_t i = skip; i < n; ++i) { if (at[i] == want[i]) ++same; else if (!skip || (at[i] != 0x90 && at[i] != 0xCC)) return false; }
    return !skip || same >= 4u;
}
inline bool EntryAt(UP rva, const U8* want, std::size_t n) noexcept {
    __try { return Entry(reinterpret_cast<const U8*>(imageBase + rva), want, n); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Abi() noexcept {
    if (abi < 0) {
        const bool mirror = MR::Abi(), take = EntryAt(kThrowRva, kThrowBytes, sizeof kThrowBytes) && EntryAt(kThrowStateRva, kThrowStateBytes, sizeof kThrowStateBytes),
                   way = ExactGuard(kRecallDoneRva, kRecallDoneBytes, sizeof kRecallDoneBytes) && EntryAt(kWayInRva, kWayInBytes, sizeof kWayInBytes) && EntryAt(kFamilyResolveRva, kFamilyResolveBytes, sizeof kFamilyResolveBytes);
        const bool calc = EntryAt(kPowerRva, kPowerBytes, sizeof kPowerBytes), init = EntryAt(kPowerInitRva, kPowerInitBytes, sizeof kPowerInitBytes),
                   fx = EntryAt(kPowerFxRva, kPowerFxBytes, sizeof kPowerFxBytes);
        calcOk = calc && init && fx;
        abi = hooked && mirror && take && way ? 1 : 0;
        Log("HELEN_EXEC_%s|hook=%u|mirror=%u|throw=%u|family=%u|power=%u%u%u", abi ? "READY" : "OFF", unsigned(hooked), unsigned(mirror), unsigned(take), unsigned(way),
            unsigned(calc), unsigned(init), unsigned(fx));
    }
    return abi == 1;
}
struct Slot { UP base{}; std::uint64_t handle{}; U8 state{0xff}; UP actor{}; };
inline UP Module(UP player) noexcept { const UP m = Read<UP>(player + 0x1b8), w = m ? Read<UP>(m + 0x160) : 0; return w ? Read<UP>(w + 0x10) : 0; }
inline Slot SlotOf(UP player) noexcept {
    Slot s{};
    __try {
        const UP m = Module(player);
        if (!m) return s;
        s.base = m + 0x10; s.handle = Read<std::uint64_t>(s.base, ~std::uint64_t{}); s.state = Read<U8>(s.base + 8);
        std::uint64_t h = s.handle;
        const UP world = SN::World();
        s.actor = world && static_cast<U32>(h >> 32) != 0xffffffffu ? Fn<UP(__fastcall*)(UP, std::uint64_t*)>(kFamilyResolveRva)(world, &h) : 0;
        if (s.actor && (Read<std::uint64_t>(s.actor + 0x78) != s.handle || Read<U32>(s.actor + 0x6c) != kModel)) s.actor = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { s = {}; }
    return s;
}
// Whose spell power her hit has: the sacred seal in hand (right first), else the plain seal of the better held weapon's rarity.
struct Arm { int seal{}, rarity{}; bool held{}; };
inline constexpr int kSeals[4] = {34000000, 34020000, 34070000, 34100000};      // white, blue, purple, gold
inline Arm Source(UP player) noexcept {
    Arm a{kSeals[0], 0, false};
    __try {
        for (const U32 hand : {1u, 0u}) {
            const int id = Fn<int(__fastcall*)(UP, U32)>(MR::kWeaponIdRva)(player, hand);
            if (id <= 0) continue;
            struct Ref { int a{-1}; int pad{}; UP row{}; int b{-1}; int pad2{}; int c{-1}; int pad3{}; UP d{}; int e{}; int pad4{}; UP tail[2]{}; } ref{};
            Fn<void(__fastcall*)(void*, U32)>(MR::kWeaponRefRva)(&ref.c, 0xffffffffu);
            Fn<void(__fastcall*)(void*, int)>(MR::kWeaponRowRva)(&ref, id);
            if (!ref.row) continue;
            const int rarity = std::min<int>(Read<U8>(ref.row + 0x240), 3);
            if (Read<std::uint16_t>(ref.row + 0x1A6) == 61) return Arm{id, rarity, true};
            if (rarity > a.rarity) a = Arm{kSeals[rarity], rarity, false};
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return a;
}
// The same number without the calculator: the Revenant's growth on a white seal at levels 1 / 8 / 15, times the rarity's share.
inline float Estimate(float flat, int rarity, int level) noexcept {
    constexpr float share[4] = {1.f, 1.48f, 2.03f, 2.76f};
    const float lv = static_cast<float>(std::clamp(level, 1, 15)), grow = lv <= 8.f ? .966f + (lv - 1.f) * (.384f / 7.f) : 1.35f + (lv - 8.f) * (.245f / 7.f);
    return flat * grow * share[std::clamp(rarity, 0, 3)];
}
inline int Level() noexcept {
    __try { const UP pg = relic_sys::PlayerData(); return pg ? Read<int>(pg + 0x68, 1) : 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 1; }
}
// Holy attack power of that seal with one of its own critical rows.
inline float Power(UP player, int atk, float flat) noexcept {
    const Arm arm = Source(player);
    const float guess = Estimate(flat, arm.rarity, Level());
    float holy = 0.f;
    if (calcOk) __try {
        alignas(16) U8 data[0x200]{};
        alignas(16) float out[16]{0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0};
        const UP effects = Read<UP>(player + 0x190);
        Fn<void*(__fastcall*)(void*)>(kPowerInitRva)(data);
        SN::Put(data, 8, atk); SN::Put(data, 0xc, 1); data[0x110] = 1;
        if (effects) Fn<void(__fastcall*)(UP, void*, int, int)>(kPowerFxRva)(effects, data, -1, -1);
        Fn<void(__fastcall*)(float*, UP, int, int, float, void*, U8, UP, U8)>(kPowerRva)(out, Read<UP>(player + 0x5a0), arm.seal, -1, 1.f, data, 1, effects, 1);
        holy = out[4];
    } __except (EXCEPTION_EXECUTE_HANDLER) { holy = 0.f; }
    const bool sane = std::isfinite(holy) && holy >= flat * .5f && holy <= flat * 8.f;
    if (LogOk()) Log("HELEN_EXEC_POWER|seal=%d|held=%u|rarity=%d|row=%d|holy=%.1f|estimate=%.1f|used=%u", arm.seal, unsigned(arm.held), arm.rarity, atk, static_cast<double>(holy), static_cast<double>(guess), unsigned(sane));
    return sane ? holy : guess;
}
inline RowSet sets[8]{};
inline U32 setsNext{};
inline const RowSet* RowsFor(int defChr) noexcept {
    for (const RowSet& s : sets) if (s.chr == defChr) return &s;
    RowSet& s = sets[setsNext++ % 8u];
    s = {};
    __try {
        const U32 count = Fn<U32(__fastcall*)()>(MR::kRowCountRva)();
        if (count > 20000u) return nullptr;
        for (U32 i = 0; i < count; ++i) {
            struct Ref { UP row{}; int id{-1}; int pad{}; UP more[2]{}; } ref{};
            Fn<void(__fastcall*)(void*, int)>(MR::kRowByIndexRva)(&ref, static_cast<int>(i));
            if (!ref.row || Read<int>(ref.row, -1) != int(kModel) || Read<int>(ref.row + 4, -1) != defChr) continue;
            const int type = Read<U8>(ref.row + 0x38);
            const Row r{MR::Row{Read<float>(ref.row + 8), Read<float>(ref.row + 0xc), Read<float>(ref.row + 0x10), Read<float>(ref.row + 0x14),
                                Read<float>(ref.row + 0x18), Read<float>(ref.row + 0x1c), Read<int>(ref.row + 0x5c, -1), ref.id},
                        Read<int>(ref.row + 0x24) == 4120, Read<std::int16_t>(ref.row + 0x3c), Read<std::int16_t>(ref.row + 0x3e)};
            if (type == kBackstab && s.backs < 4) s.back[s.backs++] = r;
            if (type == kCritical && s.crits < 12) s.crit[s.crits++] = r;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { s = {}; return nullptr; }
    s.chr = defChr;
    return &s;
}
// Where she stands for the throw: from behind when the body has such a row, where the throw itself puts the pair. Bodies measured from
// a dmy use it. The walk to the spot starts at the enemy, so a wall between the two is no spot.
// The rays stop at bodies too, hers included. v3 looked again while she stood there, found its own spot taken and moved her 57 degrees
struct Her { bool on{}; SN::Position at{}; };
inline bool Beside(const Her& her, const SN::Position& base, const SN::Position& want) noexcept {
    const float dx = her.at.x - want.x, dz = her.at.z - want.z;
    return her.on && std::fabs(her.at.y - base.y) < .6f && dx * dx + dz * dz < .81f;
}
inline bool Within(UP player, const SN::Position& at, float reach) noexcept {
    __try {
        const SN::Position p = SN::CurrentPoint(player);
        const float dx = at.x - p.x, dy = at.y - p.y, dz = at.z - p.z;
        return dx * dx + dy * dy + dz * dz <= reach * reach;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Fit(const SN::Position& base, float side, float d, const Her& her, SN::Position& out) noexcept {
    const float sx = std::sin(side), cz = std::cos(side);
    out = SN::Position{base.x + sx * d, base.y, base.z + cz * d, 1.f};
    // close up, a stout enemy itself is inside the width asked for: room further back on the same line is room in between
    for (const float t : {std::max(d, 1.25f), d}) {
        UB::Vec at{}; UB::Rejects why{};
        if (UB::Spot(UB::Vec{base.x, base.y, base.z, 1.f}, sx, cz, t, at, why) != 1 || (t > d && std::fabs(at.y - base.y) > .5f)) { if (t == d) break; continue; }
        out.y = base.y + (at.y - base.y) * (d / t);
        return Within(LocalPlayer(), out, kSpotReach);
    }
    if (!Beside(her, base, out)) return false;
    out.y = her.at.y;
    return Within(LocalPlayer(), out, kSpotReach);
}
inline int planRows{}, planTries{}, planFit{};      // the last look for a spot, for the log
inline SN::Position BaseOf(const SN::Reading& foe, const MR::Row& take) noexcept {
    SN::Position p{}, unused{};
    return take.dmy >= 0 && PC::DmyPose(foe.identity.actor, take.dmy, p, unused) ? SN::Position{p.x, foe.point.y, p.z, 1.f} : foe.point;
}
inline Plan ThrowPlan(const SN::Reading& foe, const Row* rows, int n, const Her& her) noexcept {
    const float foeYaw = SN::Yaw(foe.identity.actor);
    int tries = 0;
    planRows = n; planTries = planFit = 0;
    // `from` = what the distance counts from: the enemy itself when it is put on her, its point when she is put on that
    auto look = [&](const Row& r, const SN::Position& from, const SN::Position& base, float side, float d) -> Plan {
        SN::Position at{};
        planTries = ++tries;
        if (!Fit(from, side, d, her, at)) return {};
        ++planFit;
        const float yaw = MR::Wrap(std::atan2(at.x - base.x, at.z - base.z));
        return MR::Takes(r.take, at, yaw, base, foeYaw) ? Plan{true, at, yaw, r.take.id} : Plan{};
    };
    for (const bool front : {false, true}) for (const bool exact : {true, false}) for (int i = 0; i < n; ++i) {
        const Row& r = rows[i];
        if (r.front != front) continue;
        const SN::Position base = BaseOf(foe, r.take);
        const float mid = MR::Wrap(foeYaw - Middle(r.take.angMin, r.take.angMax) * kPi / 180.f);
        if (exact) {
            SN::Position p{}, unused{};
            if (r.grip > 0 && PC::DmyPose(foe.identity.actor, r.grip, p, unused)) {
                const float dx = p.x - foe.point.x, dz = p.z - foe.point.z, d = std::sqrt(dx * dx + dz * dz);
                if (d > .3f) if (const Plan got = look(r, foe.point, base, std::atan2(dx, dz), d); got.ok) return got;
            } else if (const float d = Hold(r.hold); d > 0.f) {
                for (const float turn : {0.f, .5f, -.5f, 1.f, -1.f}) if (const Plan got = look(r, foe.point, base, MR::Wrap(mid + turn), d); got.ok) return got;
            }
            continue;
        }
        const float want = StandOff(r.take.dist);
        for (const float turn : {0.f, .5f, -.5f, 1.f, -1.f}) for (const float add : {0.f, .3f, -.25f}) {
            const float d = want + add;
            if (d > r.take.dist - .15f || d < .8f) continue;
            if (tries >= 18) return {};
            if (const Plan got = look(r, base, base, MR::Wrap(mid + turn), d); got.ok) return got;
        }
    }
    return {};
}
// The spot she is on still does it: nothing to move.
inline bool Holds(const SN::Reading& helen, const SN::Reading& foe, const Row* rows, int n) noexcept {
    const float yaw = SN::Yaw(helen.identity.actor), foeYaw = SN::Yaw(foe.identity.actor);
    for (int i = 0; i < n; ++i) if (MR::Takes(rows[i].take, helen.point, yaw, BaseOf(foe, rows[i].take), foeYaw)) return true;
    return false;
}
// The stabs carry her about 3 m, corrected to the target by the clip itself. She takes the side away from the teammate.
inline Plan StabPlan(const SN::Reading& foe, const RowSet* set, const SN::Position* mate, const Her& her) noexcept {
    const float foeYaw = SN::Yaw(foe.identity.actor);
    float reach = 0.f;
    if (set) for (int i = 0; i < set->crits; ++i) reach = std::max(reach, set->crit[i].take.dist);
    const float want = std::max(2.6f, reach + .8f);
    float first = foeYaw + kPi * .5f;
    if (mate && std::sin(first) * (mate->x - foe.point.x) + std::cos(first) * (mate->z - foe.point.z) > 0.f) first += kPi;
    for (const float turn : {0.f, .6f, -.6f, kPi, kPi + .6f, kPi - .6f}) for (const float d : {want, want - .6f}) {
        SN::Position at{};
        const float side = MR::Wrap(first + turn);
        if (Fit(foe.point, side, d, her, at)) return Plan{true, at, side, -1};
    }
    return {};
}
inline bool Downed(UP chr) noexcept {
    bool near_ = false;
    __try {
        const UP m = Read<UP>(chr + 0x190);
        if (!m) return true;
        unsigned guard = 0;
        for (UP n = Read<UP>(m + 8); n && guard < 4096; n = Read<UP>(n + 0x38), ++guard) {
            if (Read<U32>(n + 0x68) & 0x800c0003u) continue;
            const UP row = Read<UP>(n);
            if (row && Read<std::uint16_t>(row + 0x156) == relic_sys::NearDeathState) near_ = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
    return near_;
}
// Teammates against this enemy: speed towards it and how long each has been in reach since it opened.
inline bool MateWants(UP world, const SN::Reading& foe, std::uint64_t now, SN::Position& who) noexcept {
    UP list[8]{};
    const U32 n = SN::Teammates(world, list, 8);
    bool wants = false;
    for (U32 i = 0; i < n; ++i) {
        const SN::Reading r = SN::ReadActor(world, list[i]);
        if (!r.valid) continue;
        Seen* s = nullptr;
        for (Seen& e : g.mates) if (e.actor == list[i]) { s = &e; break; }
        if (!s) { s = &g.mates[0]; for (Seen& e : g.mates) if (e.t < s->t) s = &e; *s = {}; s->actor = list[i]; }
        const float dx = foe.point.x - r.point.x, dz = foe.point.z - r.point.z, dist = std::sqrt(dx * dx + dz * dz);
        if (s->t == now) {} else if (s->t && now > s->t && now - s->t < 1000u && dist > .01f) {
            const float dt = static_cast<float>(now - s->t) * .001f, v = ((r.point.x - s->at.x) * dx + (r.point.z - s->at.z) * dz) / dist / dt;
            s->closing += (v - s->closing) * .5f;
        } else s->closing = 0.f;
        s->at = r.point; s->t = now;
        if (dist > 3.5f) s->nearSince = 0; else if (!s->nearSince || s->nearSince < g.brokenAt) s->nearSince = std::max(now, g.brokenAt);
        const float yaw = SN::Yaw(list[i]);
        Mate m{};
        m.dist = dist; m.closing = s->closing; m.near_ = s->nearSince && now > s->nearSince ? now - s->nearSince : 0;
        m.look = dist > .01f ? MR::Deg(std::acos(std::clamp((-std::sin(yaw) * dx - std::cos(yaw) * dz) / dist, -1.f, 1.f))) : 0.f;
        m.able = r.hp > 0 && !Downed(list[i]) && MR::HeldWeapon(list[i]).crits;
        if (Wants(m)) { wants = true; who = r.point; }
    }
    return wants;
}

// ---- the flow ----
inline SN::Reading Foe(UP world, std::uint64_t handle) noexcept {
    UP chr = 0;
    __try { chr = handle ? SN::Resolve(world, handle) : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { chr = 0; }
    SN::Reading r = chr ? SN::ReadActor(world, chr) : SN::Reading{};
    if (r.valid && (r.hp == 0 || r.identity.vtable != imageBase + SN::EnemyVtable)) r.valid = false;
    return r;
}
inline U32 facts{};      // what Judge saw last: 1 open, 2 open a moment ago, 4 critical rows, 8 backstab rows, 10 cooled down, 20 teammate, 100.. throw state
inline Mode Judge(UP world, const SN::Reading& foe, std::uint64_t now, Plan* plan, const Her& her = {}) noexcept {
    const UP chr = foe.identity.actor;
    const bool broken = (MR::Conditions(chr) & (1u << (MR::ConditionOf(kCritical) - 10))) != 0;
    if (broken) { if (g.brokenOf != foe.identity.handle || now - g.brokenSeen > 1000u) g.brokenAt = now; g.brokenOf = foe.identity.handle; g.brokenSeen = now; }
    const bool recent = g.brokenOf == foe.identity.handle && now - g.brokenSeen < kBrokenMs;
    const RowSet* set = RowsFor(static_cast<int>(foe.identity.model));
    SN::Position mate{};
    const bool wants = broken && MateWants(world, foe, now, mate);
    const int held = MR::ThrowStateOf(chr);
    const bool cooled = now >= g.cooledAt;
    facts = U32(broken) | U32(recent) << 1 | U32(set && set->crits) << 2 | U32(set && set->backs) << 3 | U32(cooled) << 4 | U32(wants) << 5 | U32(held & 0xff) << 8;
    const Mode m = Decide(broken, recent, held, set && set->crits, set && set->backs, cooled, wants);
    if (plan) *plan = m == Mode::Ambush ? ThrowPlan(foe, set->back, set->backs, her) : m == Mode::Execute ? ThrowPlan(foe, set->crit, set->crits, her)
                    : m == Mode::Stabs ? StabPlan(foe, set, wants ? &mate : nullptr, her) : Plan{};
    return m;
}
inline void Close(UP player) noexcept {
    if (g.open || SN::HasEffect(player, kOpen)) recluse_tree::RemoveLocal(player, kOpen, "helen_exec_closed");
    g.open = false;
}
inline void Mind(const SN::Reading& helen, bool on) noexcept {   // her own AI, off only while we place her
    if (!helen.valid || !helen.aiKnown) return;
    const SN::Identity& t = helen.identity;
    if (!on) { if (helen.aiEnabled) { asleep = {t.world, t.actor, t.handle}; (void)SN::Ai(t, false); } }
    else if (asleep.actor == t.actor && asleep.handle == t.handle && SN::Ai(t, true)) asleep = {};      // asked every time: helen.aiEnabled may be from before we switched it off
}
// Whatever ended the action before her AI was back on: tried again until it is, once she is on the field.
inline void WakeLater(UP player, UP world) noexcept {
    if (!world) return;
    if (world != asleep.world || Read<std::uint64_t>(asleep.actor + 8, ~std::uint64_t{}) != asleep.handle) { asleep = {}; return; }
    const Slot s = SlotOf(player);
    if (s.actor == asleep.actor && (s.state == 0x0A || s.state == 0x0B)) Mind(SN::ReadActor(world, s.actor), true);
}
inline void StopAction(const SN::Reading& helen) noexcept {
    __try { Fn<void(__fastcall*)(void*)>(SN::ActionStopRva)(reinterpret_cast<void*>(helen.identity.behavior + 0x1800)); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Show(UP helen) noexcept { if (g.hide == 2 && helen) (void)SN::RemoveEffect(helen, kHide); g.hide = 0; }
// Her arrival's protection refuses every throw for 1.67 s (0x496ad0: throwCondition 1 on either side). Off right before we ask; the
// clip that renews it ends with the throw.
inline bool Unshield(UP helen) noexcept {
    bool had = false;
    for (int i = 0; i < 4 && SN::HasEffect(helen, kArriving); ++i) { had = true; if (!SN::RemoveEffect(helen, kArriving)) break; }
    return had;
}
// Her clips 4110 / 4120 last 3.93 / 5.37 s. A stab that kills turns the pair to 5 / 6 (0x4939b0) and nothing took hers back when the
// clip was over (v4, second press: still set after 8 s, and the node stayed shut). Taken back the way the enemy script does it.
// `over` = the enemy died in it or her clip has given way to another; else it may only be running slowly and gets longer.
inline constexpr bool Overdue(std::uint64_t since, bool back, bool over) noexcept { return since >= (back ? 3934u : 5367u) + (over ? 300u : 1500u); }
inline constexpr bool Hers(int throwState) noexcept { return throwState > 0 && throwState % 2 == 1; }      // the thrower's side: 1 asked for, 3 running, 5 after a kill, 7 broken free of (0x493a00); 2 / 4 / 6 / 8 = somebody has her
inline void LetGo(UP helen) noexcept {
    __try { if (const UP m = MR::ThrowModule(helen)) Fn<void(__fastcall*)(UP, int)>(kThrowStateRva)(m, 0); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Alone(const char* what, UP helen, const SN::Reading& foe, std::uint64_t ms) noexcept {
    if (LogOk()) Log("HELEN_EXEC_%s|ms=%u|state=%d|anim=%d|foe=%u|foe_hp=%u|foe_state=%d", what, unsigned(ms), MR::ThrowStateOf(helen), sinner_invasion::AnimNewest(helen), unsigned(foe.valid), foe.hp,
                     foe.valid ? MR::ThrowStateOf(foe.identity.actor) : -1);
}
// Where the two stand: the enemy seen from her, metres ahead / to her right, and how it is turned against her.
inline void Pose(const SN::Reading& helen, const SN::Reading& foe, std::uint64_t ms) noexcept {
    const float yaw = SN::Yaw(helen.identity.actor), dx = foe.point.x - helen.point.x, dz = foe.point.z - helen.point.z;
    if (LogOk()) Log("HELEN_EXEC_POSE|ms=%u|ahead=%.2f|side=%.2f|dy=%.2f|turn=%.0f|helen=%.2f,%.2f,%.2f|foe=%.2f,%.2f,%.2f", unsigned(ms), double(-std::sin(yaw) * dx - std::cos(yaw) * dz),
                     double(-std::cos(yaw) * dx + std::sin(yaw) * dz), double(foe.point.y - helen.point.y), double(MR::Deg(MR::Wrap(SN::Yaw(foe.identity.actor) - yaw))),
                     double(helen.point.x), double(helen.point.y), double(helen.point.z), double(foe.point.x), double(foe.point.y), double(foe.point.z));
}
inline constexpr bool Recalling(U8 state) noexcept { return state >= 0x14 && state <= 0x16; } // 387314; 63 belongs to death
inline bool SameHelen(const Slot& s) noexcept {
    return g.helen && s.actor == g.helen && s.base == g.familySlot && s.handle == g.familyId &&
           Read<std::uint64_t>(s.actor + 8, ~g.actorId) == g.actorId;
}
inline bool LeavingScene() noexcept {
    const auto& next = recluse_tree::g_scene;
    // Crossing a field tile or reaching day two is not a load. Practice and the hall share a map.
    return (next.map != g.scene.map && !(sinner_invasion::FieldArea(next.map) && sinner_invasion::FieldArea(g.scene.map))) ||
           next.nonCombat != g.scene.nonCombat || next.hero != g.scene.hero || next.toHub != g.scene.toHub || next.toPrep != g.scene.toPrep;
}
inline bool FinishRecall(UP player, UP world) noexcept {
    __try {
        if (world != SN::World() || player != LocalPlayer()) return false;
        const Slot check = SlotOf(player);
        if (!SameHelen(check)) return false;
        if (!Recalling(check.state)) return true;
        auto id = check.handle; // chr+78, not the +8 handle used by ReadActor
        Fn<void(__fastcall*)(UP, std::uint64_t*)>(kRecallDoneRva)(check.base - 0x10, &id);
        const Slot after = SlotOf(player);
        const bool done = SameHelen(after) && !Recalling(after.state);
        if (LogOk()) Log("HELEN_EXEC_RECALL|from=%02X|to=%02X|done=%u", unsigned(check.state), unsigned(after.state), unsigned(done));
        return done;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void End(UP world, const char* why) noexcept {
    if (g.helen && world && world == g.scene.world && g.owner == LocalPlayer()) {
        const Slot s = SlotOf(g.owner);
        if (SameHelen(s)) {
            const SN::Reading h = SN::ReadActor(world, s.actor);
            if (h.valid) { Mind(h, true); Show(s.actor); }
        }
    }
    g.stopping = false; g.familySlot = 0; g.familyId = 0; g.actorId = 0;
    g.hide = 0;
    if (LogOk()) Log("HELEN_EXEC_END|%s|mode=%s", why, Name(g.mode));
    striker.store(0, std::memory_order_release);
    if (g.phase == 3) g.heldAt = g.thrownAt;
    g.phase = 0; g.target = 0; g.plan = {}; g.mode = Mode::None; g.helen = 0; g.farAt = 0; g.goneAt = 0; g.placed = false;
}
// A throw is not an AI cancel window. 387fcc / 38969e post 1840 just once.
// Finish that request only for this execution. Never infer a recall from another
// family member being present (the ultimate can deliberately summon all three).
inline void Interrupt(UP player, UP world, const Slot& s, const SN::Reading& h, std::uint64_t now, const char* why) noexcept {
    striker.store(0, std::memory_order_release);
    g.stopping = true;
    if (g.phase == 3 && Hers(MR::ThrowStateOf(s.actor))) LetGo(s.actor);
    if (g.phase == 4 && h.currentAction == kStabs) StopAction(h);
    Mind(h, true); Show(s.actor);
    // The throw state can be zero a frame before the clip exits. A recall can
    // arrive in that gap (owner down / changing map / the victim died first).
    // Keep watching the same entity, without extending the original deadline.
    if (s.state == 0x0B && h.hp && g.phase == 3 && now < g.due) {
        const int anim = sinner_invasion::AnimNewest(s.actor);
        if (anim == 4110 || anim == 4120) return;
    }
    if (Recalling(s.state) && !FinishRecall(player, world)) return;  // retry on the same binding
    End(world, why);
}
// The family module's summon, called by the gesture. Ours when a press is waiting and a spot is ready; otherwise the game's own.
// A waiting Helen is summoned by the game first (it wakes her, settles the ground and tells the session), then lands on our spot.
// 0 = not ours, 1 = ours and the original is done, 2 = ours and the original stays out (she is on the field, we move her).
inline int Claim(UP module, int slot) noexcept {
    const UP player = LocalPlayer();
    if (slot != 0 || !player || module != Module(player)) return 0;      // another player's Revenant comes through here too
    const auto now = GetTickCount64();
    if (g.phase && (g.owner != player || g.scene.world != SN::World() || g.stopping)) return 0;
    if (g.phase >= 2 && now - g.landedAt < 600u && (!g.helen || Read<U8>(module + 0x18) != 0)) return 3;               // the same event again: it would call her back to the player
    if (g.phase != 1) return 0;
    const U8 state = Read<U8>(module + 0x10 + 8);
    const bool ok = now <= g.due && g.plan.ok && (state == 0 || state == 0x0B);
    if (!ok) {
        if (LogOk()) Log("HELEN_EXEC_PLAIN_SUMMON|late=%u|plan=%u|mode=%s|state=%02X|facts=%x|rows=%d|tries=%d|fit=%d", unsigned(now > g.due),
                         unsigned(g.plan.ok), Name(g.mode), unsigned(state), facts, planRows, planTries, planFit);
        g.due = 0;                    // Step ends it
    }
    return !ok ? 0 : state == 0 ? 1 : 2;
}
inline void Land(UP module, bool waiting, const char* via) noexcept {
    const UP base = module + 0x10;
    const auto now = GetTickCount64();
    // pending, or already on her way: RevenantFix may run the module's update inside the call. A landing it finished is put right by Step.
    const U8 state = Read<U8>(base + 8);
    const bool called = !waiting || Read<U8>(base + 0x14) == 1 || state == 0x0A || state == 0x0B;
    if (waiting && called) {
        auto* p = reinterpret_cast<float*>(base + 0x20);
        p[0] = g.plan.at.x; p[1] = g.plan.at.y; p[2] = g.plan.at.z; p[3] = 1.f; p[4] = g.plan.yaw;
    }
    g.landedAt = now; g.explained = false;
    g.hide = waiting ? 0 : 1; g.movedAt = now; g.poses = 0;
    g.placed = waiting; g.phase = 2; g.due = called ? now + kLandMs : 0; g.tryAt = 0;
    if (LogOk()) Log("HELEN_EXEC_LAND|via=%s|after=%u|state=%02X|mode=%s|waiting=%u|called=%u|row=%d|at=%.2f,%.2f,%.2f|yaw=%.2f", via, unsigned(now - g.pressedAt), unsigned(state), Name(g.mode), unsigned(waiting), unsigned(called), g.plan.row,
                     double(g.plan.at.x), double(g.plan.at.y), double(g.plan.at.z), double(g.plan.yaw));
}
inline void Arrive(UP module, int slot, const char* via) {
    AcquireSRWLockExclusive(&gLock);
    int mine = 0;
    __try { mine = Claim(module, slot); } __except (EXCEPTION_EXECUTE_HANDLER) { mine = 0; }
    ReleaseSRWLockExclusive(&gLock);
    if (mine < 2) original(module, slot);
    if (mine != 1 && mine != 2) return;
    AcquireSRWLockExclusive(&gLock);
    __try { if (g.phase == 1) Land(module, mine == 1, via); } __except (EXCEPTION_EXECUTE_HANDLER) { g.due = 0; }
    ReleaseSRWLockExclusive(&gLock);
}
inline void __fastcall Gate(UP module, int slot) { Arrive(module, slot, "effect"); }
inline void __fastcall GateEvent(UP wrapper, int slot) { if (const UP module = Read<UP>(wrapper + 0x10)) Arrive(module, slot, "gesture"); }
// The request as 0x490cf0 lays it out, any row (typeId 0, row -1), no fixed victim handle, her stamina not asked.
struct ThrowAsk { int kind{1}, typeId{0}; U8 way{0}, pad[3]{}; int row{-1}; std::uint64_t only{~std::uint64_t{}}; U8 startRange{0}, noStamina{1}, tail[6]{}; };
static_assert(sizeof(ThrowAsk) == 0x20 && offsetof(ThrowAsk, row) == 0xc && offsetof(ThrowAsk, only) == 0x10 && offsetof(ThrowAsk, noStamina) == 0x19);
// > 0 = started, the ThrowParam row it took.
inline int Throw(UP helen, UP foe) noexcept {
    __try {
        const UP m = MR::ThrowModule(helen);
        ThrowAsk ask{};
        if (!m || !Fn<bool(__fastcall*)(UP, UP, ThrowAsk*)>(kThrowRva)(m, foe, &ask)) return 0;
        const UP node = Read<UP>(m + 0x10);
        return node ? std::max(Read<int>(node + 0x50, 1), 1) : 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// Why the game refused: its own tests one by one, for the row the plan was made for. Once per summon.
inline void Explain(const SN::Reading& helen, const SN::Reading& foe, int row) noexcept {
    struct Part { UP rva; U8 b[8]; };
    static constexpr Part parts[] = {{0x492f80, {0x48,0x89,0x54,0x24,0x10,0x55,0x53,0x57}}, {0x496ad0, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c}}, {0x496880, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x55}}, {0x496d70, {0x40,0x55,0x53,0x57,0x41,0x54,0x41,0x55}}, {0xea37c0, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c}}};
    __try {
        for (const Part& p : parts) if (memcmp(reinterpret_cast<const void*>(imageBase + p.rva), p.b, sizeof p.b)) { Log("HELEN_EXEC_WHY|guard=%llx", static_cast<unsigned long long>(p.rva)); return; }
        const UP a = helen.identity.actor, v = foe.identity.actor, ma = MR::ThrowModule(a), mv = MR::ThrowModule(v);
        const UP na = ma ? Read<UP>(ma + 0x10) : 0, nv = mv ? Read<UP>(mv + 0x10) : 0;
        if (!na || !nv) { Log("HELEN_EXEC_WHY|nodes=%u%u", unsigned(na != 0), unsigned(nv != 0)); return; }
        const float ya = SN::Yaw(a), yv = SN::Yaw(v), dx = foe.point.x - helen.point.x, dy = foe.point.y - helen.point.y, dz = foe.point.z - helen.point.z;
        Log("HELEN_EXEC_WHY|helen=state%d,on%u,ride%u,timer%.2f,id%u|foe=state%d,no%u,ride%u,timer%.2f,id%u,cond%02x|d=%.2f|dy=%.2f|yaw=%.2f,%.2f|off=%.0f|turn=%.0f",
            Read<int>(na + 0x68, -1), unsigned(Read<U8>(ma + 0x3b)), unsigned(Read<U8>(a + 0x1f6) & 1u), double(Read<float>(na + 0xc0)), Read<U32>(a + 0x6c),
            Read<int>(nv + 0x68, -1), unsigned(reinterpret_cast<bool(__fastcall*)(UP)>(Read<UP>(Read<UP>(v) + 0x208))(v)), unsigned(Read<U8>(v + 0x1f6) & 1u), double(Read<float>(nv + 0xc0)),
            Read<U32>(v + 0x6c), unsigned(MR::Conditions(v)), double(std::sqrt(dx * dx + dz * dz)), double(dy), double(ya), double(yv),
            double(MR::Deg(MR::Wrap(std::atan2(-dx, -dz) - ya))), double(MR::Deg(MR::Wrap(yv - ya))));
        struct Ref { UP row{}; int id{-1}; int pad{}; UP more[2]{}; } ref{};
        Fn<void(__fastcall*)(void*, int)>(0xea37c0)(&ref, row);
        ThrowAsk ask{};
        const int found = Fn<int(__fastcall*)(UP, UP, ThrowAsk*)>(0x492f80)(na, nv, &ask);
        if (!ref.row) { Log("HELEN_EXEC_WHY|found=%d|row=%d|missing", found, row); return; }
        const bool open = Fn<bool(__fastcall*)(UP, UP, UP, void*)>(0x496ad0)(na, na, nv, &ref);
        const bool near_ = Fn<bool(__fastcall*)(UP, UP, UP, void*, U8)>(0x496880)(na, a, v, &ref, 0);
        const bool clear = Fn<bool(__fastcall*)(UP, UP, UP, void*)>(0x496d70)(na, a, v, &ref);
        Log("HELEN_EXEC_WHY|found=%d|row=%d|pair=%d,%d|type=%u|open=%u|range=%u|clear=%u", found, row, Read<int>(ref.row, -1), Read<int>(ref.row + 4, -1), unsigned(Read<U8>(ref.row + 0x38)),
            unsigned(open), unsigned(near_), unsigned(clear));
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("HELEN_EXEC_WHY|fault"); }
}
inline void Watch(UP player, UP world, std::uint64_t now) noexcept {
    if (now < g.lookAt) return;
    g.lookAt = now + kLookMs;
    bool open = false;
    Mode m = Mode::None;
    std::uint64_t handle = 0;
    // Not tied to the summoning stance: 103010 is put on by the clip for a single frame (effectEndurance 0) and may be gone when
    // this runs. The script asks for kOpen inside the stance only.
    // reason, for the log: 1 no lock, 2 no Helen, 3 her state, 4 she is in a throw, 5 not an enemy, 6 too far off; 10 = judged
    U32 why = 0, detail = 0;
    {
        handle = PC::LocalLockHandle();
        const Slot s = handle ? SlotOf(player) : Slot{};
        const int held = s.actor ? MR::ThrowStateOf(s.actor) : 0;
        why = !handle ? 1u : !s.actor ? 2u : s.state != 0 && s.state != 0x0B ? 3u : held != 0 ? 4u : 0u;
        detail = s.state;
        // a throw nobody took back (she was out of reach when it should have ended) would keep the node shut for good
        if (s.actor) { if (!Hers(held)) g.heldAt = 0; else if (!g.heldAt) g.heldAt = now; else if (now - g.heldAt > kThrowMs) { g.heldAt = 0; LetGo(s.actor); if (LogOk()) Log("HELEN_EXEC_FREED|state=%d", held); } }
        if (!why) {
            const SN::Reading foe = Foe(world, handle);
            why = !foe.valid ? 5u : Within(player, foe.point, kFoeReach) ? 10u : 6u;
            if (why == 10u) { m = Judge(world, foe, now, nullptr); open = m != Mode::None; detail = facts; }
        }
        const bool stance = SN::HasEffect(player, kStance);
        const U32 tell = why << 24 | U32(stance) << 23 | (detail & 0x7fffffu);
        if (tell != g.told) { g.told = tell; if (WatchLogOk()) Log("HELEN_EXEC_WATCH|why=%u|detail=%x|stance=%u|mode=%s", why, detail, unsigned(stance), Name(m)); }
    }
    if (open && !SN::HasEffect(player, kOpen)) recluse_tree::ApplyLocal(player, kOpen, "helen_exec_open");
    if (!open) { if (g.open) Close(player); }
    if (open != g.open && WatchLogOk()) Log("HELEN_EXEC_STATE|open=%u|mode=%s", unsigned(open), Name(m));
    g.open = open; g.target = open ? handle : 0; g.mode = m;
}
inline void Step(UP player, std::uint64_t now) noexcept {
    const UP world = SN::World();
    const bool request = SN::HasEffect(player, kRequest), pressed = request && !g.prevRequest;
    g.prevRequest = request;
    if (pressed) recluse_tree::RemoveLocal(player, kRequest, "helen_exec_taken");
    if (g.phase == 0) {
        // pressed right after the lock-on moved: the enemy locked on now is the one meant
        const auto lock = pressed ? PC::LocalLockHandle() : 0;
        if (const bool moved = lock && lock != g.target; !pressed || moved) { if (moved) g.lookAt = 0; Watch(player, world, now); }
        if (!pressed) return;
        if (!g.target) { if (LogOk()) Log("HELEN_EXEC_PRESS|no_target"); return; }
        if (LogOk()) Log("HELEN_EXEC_PRESS|mode=%s", Name(g.mode));
        Close(player);
        g.scene = recluse_tree::g_scene;
        g.phase = 1; g.due = now + kArmMs; g.tryAt = 0; g.pressedAt = now; g.from = SlotOf(player).state;
    }
    const SN::Reading foe = Foe(world, g.target);
    if (g.phase == 1) {
        if (LeavingScene()) { End(world, "scene"); return; }
        // the spot follows the enemy until the gesture calls for her; the enemy may have opened, closed or been taken meanwhile
        if (now > g.due) { End(world, g.due ? "gesture_never_called" : "plain_summon"); return; }
        if (!foe.valid) { g.plan = {}; End(world, "target_gone"); return; }
        if (Downed(player)) { End(world, "player_down"); return; }
        // she is coming and neither way in told us: taken from here. On the field already there is no such sign, and a gesture that
        // was knocked out of the player's hands must not count: that case comes in through the gesture alone (v3: via=gesture, 0B).
        if (const UP module = g.plan.ok ? Module(player) : 0) {
            const U8 state = Read<U8>(module + 0x10 + 8);
            if (g.from == 0 && (Read<U8>(module + 0x10 + 0x14) == 1 || state == 0x0A || state == 0x0B)) { Land(module, state != 0x0B, "seen"); return; }
        }
        if (now < g.tryAt) return;
        g.tryAt = now + kRetryMs;
        const Slot s = SlotOf(player);
        const SN::Reading helen = s.actor && s.state == 0x0B ? SN::ReadActor(world, s.actor) : SN::Reading{};
        g.mode = Judge(world, foe, now, &g.plan, Her{helen.valid, helen.point});
        return;
    }
    const Slot s = SlotOf(player);
    if (g.helen && s.actor && !SameHelen(s)) { End(world, "replaced"); g.heldAt = 0; return; }
    const SN::Reading helen = s.actor ? SN::ReadActor(world, s.actor) : SN::Reading{};
    if (!helen.valid) {
        if (!g.goneAt) g.goneAt = now;
        if (now - g.goneAt > kGoneMs) {
            if (!g.helen) End(world, "helen_gone");
            else { g.stopping = true; striker.store(0, std::memory_order_release); }
        }
        return; // retain identity through a transient unload; never write through a cached pointer
    }
    g.goneAt = 0;
    if (!g.helen) {
        if (s.state != 0x0B) { // new summon: state 00 or 0A may precede arrival
            if (now > g.due || (s.state != 0 && s.state != 0x0A) || LeavingScene() || Downed(player)) End(world, "no_landing");
            return;
        }
        g.helen = s.actor; g.familySlot = s.base; g.familyId = s.handle; g.actorId = helen.identity.handle;
    }
    if (g.stopping || s.state != 0x0B || !helen.hp || LeavingScene() || Downed(player)) {
        Interrupt(player, world, s, helen, now, Recalling(s.state) ? "recall" : "interrupted");
        return;
    }
    if (g.phase == 2) {
        if (now > g.due || !foe.valid || helen.hp == 0) { End(world, !foe.valid ? "target_gone" : !g.due ? "summon_refused" : "not_taken"); return; }
        if (g.hide == 1) { (void)SN::ApplyFrom(s.actor, kHide, player); g.hide = 2; Mind(helen, false); return; }     // unseen first, moved on the next frame
        if (!g.placed) { g.movedAt = now; g.placed = SN::WarpTo(helen.identity, g.plan.at, SN::Position{0.f, g.plan.yaw, 0.f, 0.f}, true); Mind(helen, false); return; }
        if (s.state != 0x0B || !helen.identity.behavior) return;
        const float dx = helen.point.x - g.plan.at.x, dy = helen.point.y - g.plan.at.y, dz = helen.point.z - g.plan.at.z;
        if (const float off = dx * dx + dy * dy + dz * dz; off > .36f) {      // not where she should be: moved there directly
            if (!g.farAt) g.farAt = now;
            if (now - g.farAt < 100u) return;
            if (LogOk()) Log("HELEN_EXEC_FAR|off=%.2f|dy=%.2f", double(std::sqrt(off)), double(dy));
            g.farAt = 0; g.placed = false;
            return;
        }
        if (!g.tryAt) g.due = now + (g.from == 0 ? kTakeMs : kTakeMs / 2u);
        if (now < g.tryAt) return;
        g.tryAt = now + kRetryMs;
        Mind(helen, false);
        const RowSet* set = RowsFor(static_cast<int>(foe.identity.model));
        if (!set) return;
        auto holds = [&](Mode m) { return m != Mode::Stabs && Holds(helen, foe, m == Mode::Ambush ? set->back : set->crit, m == Mode::Ambush ? set->backs : set->crits); };
        auto move = [&](int asked, bool shield) {
            Plan again{};
            g.mode = Judge(world, foe, now, &again, Her{true, helen.point});
            g.movedAt = now;
            if (LogOk()) Log("HELEN_EXEC_RETRY|asked=%d|mode=%s|plan=%u|shield=%u", asked, Name(g.mode), unsigned(again.ok), unsigned(shield));
            if (g.mode == Mode::None || !again.ok) return;      // no better spot: she tries from where she is
            g.plan = again;
            (void)SN::WarpTo(helen.identity, again.at, SN::Position{0.f, again.yaw, 0.f, 0.f}, true);
        };
        const Mode want = Judge(world, foe, now, nullptr);
        const Last last = LastLook(g.mode, want);
        if (last == Last::Wait) return;                  // got up while the backstab cools down, or has grabbed somebody
        if (last == Last::Change) {
            if (now - g.changedAt >= kMoveMs && LogOk()) Log("HELEN_EXEC_CHANGE|%s>%s|facts=%x", Name(g.mode), Name(want), facts);
            if (!holds(want)) { if (now - g.changedAt >= kMoveMs) { g.changedAt = now; move(-2, false); } return; }
            g.mode = want;
        }
        if (g.mode == Mode::Stabs) {
            const UP helper = helen.identity.behavior + 0x1800;
            const U32 busy = Read<U32>(helper + 0x14);
            const bool on = SN::Action(helen.identity, kStabs);
            if (LogOk()) Log("HELEN_EXEC_STABS|started=%u|index=%d|busy=%u", unsigned(on), SN::ActionIndex(helen.identity.behavior, kStabs), busy);
            if (on) { g.thrownAt = now; (void)SN::ApplyFrom(foe.identity.actor, kHold, player); g.phase = 4; g.due = now + kStabsMs; }
            else if (busy) StopAction(helen);      // her arrival may still hold the slot this clip needs
            return;
        }
        const bool shield = Unshield(helen.identity.actor);
        const int asked = Throw(helen.identity.actor, foe.identity.actor);
        if (asked > 0) {
            g.thrownAt = now; g.poses = 1;
            Pose(helen, foe, 0);
            bool ambush = false, front = false;         // by the row it took
            for (int i = 0; i < set->backs; ++i) if (set->back[i].take.id == asked) { ambush = true; front = set->back[i].front; }
            for (int i = 0; i < set->crits; ++i) if (set->crit[i].take.id == asked) front = set->crit[i].front;
            strikePower.store(Power(player, ambush ? kPowerAmbush : kPowerExecute, ambush ? kFlatBack : kFlatFront), std::memory_order_relaxed);
            striker.store(helen.identity.actor, std::memory_order_release);
            if (ambush) g.cooledAt = now + kCooldownMs;
            g.phase = 3; g.due = now + kThrowMs; g.tryAt = now + 300u; g.back = !front; g.letGo = false;
            Mind(helen, true);
            if (LogOk()) Log("HELEN_EXEC_THROW|mode=%s|model=%u|row=%d|planned=%d|shield=%u|after=%u", ambush ? "ambush" : "execute", foe.identity.model, asked, g.plan.row, unsigned(shield), unsigned(now - g.landedAt));
            return;
        }
        if (!g.explained && now - g.landedAt > 300u) { g.explained = true; Explain(helen, foe, g.plan.row); }
        // Refused: she stays put while her spot still does it. Only an enemy that walked off or turned away is followed, and not every frame.
        if (now - g.movedAt >= kMoveMs && !holds(want)) move(asked, shield);
        return;
    }
    if (g.hide == 2 && now - g.thrownAt >= 60u) Show(s.actor);      // her clip fades in from nothing: shown once that has begun
    if (g.phase == 3) {
        static constexpr std::uint64_t at[] = {0, 100, 500, 1500, 2500};
        if (g.poses > 0 && g.poses < 5 && now - g.thrownAt >= at[g.poses]) { ++g.poses; if (foe.valid) Pose(helen, foe, now - g.thrownAt); else Alone("ALONE", s.actor, foe, now - g.thrownAt); }
        const std::uint64_t ms = now - g.thrownAt;
        int held = MR::ThrowStateOf(s.actor);
        if (Hers(held)) {
            const int anim = sinner_invasion::AnimNewest(s.actor);
            if (now >= g.due || Overdue(ms, g.back, held == 5 || (anim != 4110 && anim != 4120))) {
                if (!g.letGo) { g.letGo = true; Alone("HELD", s.actor, foe, ms); }
                LetGo(s.actor); held = MR::ThrowStateOf(s.actor);
            }
        }
        if (g.letGo && held == 0 && now < g.due) { Interrupt(player, world, s, helen, now, "throw_done"); return; }
        if (now >= g.due || (now >= g.tryAt && held >= 0 && !Hers(held)) || helen.hp == 0) { Alone("LEFT", s.actor, foe, ms); End(world, "throw_done"); }
        return;
    }
    if (now >= g.due || helen.hp == 0) {
        if (helen.currentAction == kStabs) StopAction(helen);
        End(world, "stabs_done");
    }
}
inline void Tick(UP player, std::uint64_t now) noexcept {
    if (g.phase == 0 && !g.open && !asleep.actor && !SN::HasEffect(player, kNode)) return;
    if (!Abi()) return;
    const UP world = SN::World();
    if (!world) return;
    AcquireSRWLockExclusive(&gLock);
    __try {
        if (g.owner != player || (g.phase && g.scene.world != world)) { const auto cooled = g.cooledAt; g = {}; g.owner = player; g.cooledAt = cooled; striker.store(0); }
        if (asleep.actor && (g.phase == 0 || g.phase == 3)) WakeLater(player, SN::World());
        if (g.phase == 0 && !SN::HasEffect(player, kNode)) Close(player);
        else Step(player, now);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (g.helen) g.stopping = true;
        else { g.phase = 0; g.mode = Mode::None; }
        striker.store(0); Log("HELEN_EXEC_FAULT");
    }
    ReleaseSRWLockExclusive(&gLock);
}

// ---- damage ----
inline bool Strike(UP attacker, U32 atk) noexcept { return attacker && (atk == kAtkBack || atk == kAtkFront) && attacker == striker.load(std::memory_order_acquire); }
inline constexpr float Rate(U32 atk, float power) noexcept { return power / (atk == kAtkBack ? kFlatBack : kFlatFront); }
// End of the game's walk over the attacker's effects (0x503390, the relay of AllKnowingOath.h): the hit is worth the seal's power,
// so the family's own damage rates, which scale her normal attacks, are replaced here.
inline void Rates(UP frame) noexcept {
    const U32 atk = static_cast<U32>(Read<int>(frame + 0x108 + 0x34));
    if (atk != kAtkBack && atk != kAtkFront) return;
    const UP mgr = Read<UP>(frame - 0x10), owner = mgr ? Read<UP>(mgr + 0x10) : 0;
    const float power = strikePower.load(std::memory_order_relaxed);
    if (!Strike(owner, atk) || !(power > 0.f)) return;
    __try {
        auto& holy = *reinterpret_cast<float*>(frame + all_knowing::Product[4]);
        if (LogOk()) Log("HELEN_EXEC_RATES|atk=%u|was=%.3f|now=%.3f", atk, double(holy), double(Rate(atk, power)));
        holy = Rate(atk, power);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool Prepare(U8* memory, UP start, std::vector<Patch>& patches) {
    if (!ExactGuard(kCallRva, CallBytes.data(), CallBytes.size()) || !EntryAt(kSummonRva, kSummonBytes, sizeof kSummonBytes)
        || !ExactGuard(kEventRva, EventBytes.data(), EventBytes.size()) || !EntryAt(kEventWayRva, kEventWayBytes, sizeof kEventWayBytes)) { Log("HELEN_EXEC_SKIP|native_guard"); return false; }
    for (UP i = 0; i < RelayLimit; ++i) if (memory[RelayOffset + i]) { Log("HELEN_EXEC_SKIP|relay_busy"); return false; }
    original = Fn<SummonFn>(kSummonRva);
    Code relay, relayEvent; relay.absolute(reinterpret_cast<UP>(&Gate)); relayEvent.absolute(reinterpret_cast<UP>(&GateEvent));
    if (relay.b.size() > RelayEvent - RelayOffset || relayEvent.b.size() > RelayOffset + RelayLimit - RelayEvent) return false;
    auto patch = JumpPatch(imageBase + kCallRva, CallBytes.data(), 5, start + RelayOffset), event = JumpPatch(imageBase + kEventRva, EventBytes.data(), 5, start + RelayEvent);
    if (!patch.address || !event.address) return false;
    memcpy(memory + RelayOffset, relay.b.data(), relay.b.size());
    memcpy(memory + RelayEvent, relayEvent.b.data(), relayEvent.b.size());
    patch.after[0] = 0xE8; event.after[0] = 0xE8; patches.push_back(patch); patches.push_back(event);
    hooked = true;
    Log("HELEN_EXEC_PREPARED|calls=%llx,%llx|relay=%llx", static_cast<unsigned long long>(kEventRva), static_cast<unsigned long long>(kCallRva), static_cast<unsigned long long>(RelayOffset));
    return true;
}

#ifdef NATIVE_SELFTEST
inline int SelfTest() noexcept {
    static_assert(Recalling(0x14) && Recalling(0x15) && Recalling(0x16) && !Recalling(0) && !Recalling(0x0B) && !Recalling(0x63));
    // broken, recent, throw, canCrit, canBack, cooled, mate
    static_assert(Decide(true, true, 0, true, true, true, false) == Mode::Execute && Decide(true, true, 0, true, true, false, false) == Mode::Execute);
    static_assert(Decide(true, true, 0, true, true, true, true) == Mode::Stabs && Decide(false, true, 4, true, true, true, false) == Mode::Stabs);
    // an enemy that grabs a teammate is not being executed; one that is dying in a throw is left alone
    static_assert(Decide(false, true, 3, true, true, true, false) == Mode::None && Decide(true, true, 3, true, true, true, true) == Mode::None && Decide(true, true, 1, true, true, true, true) == Mode::None && Decide(false, true, 2, true, true, true, false) == Mode::Stabs && Decide(false, true, 6, true, true, true, false) == Mode::None);
    static_assert(Decide(false, false, 4, true, true, true, false) == Mode::None && Decide(true, true, -1, true, true, true, false) == Mode::None);
    // the last look: got up while the backstab cools down = no throw; a teammate came = stabs, and those stay
    static_assert(LastLook(Mode::Execute, Decide(false, true, 0, true, true, false, false)) == Last::Wait && LastLook(Mode::Execute, Decide(false, true, 0, true, true, true, false)) == Last::Change);
    static_assert(LastLook(Mode::Execute, Mode::Stabs) == Last::Change && LastLook(Mode::Stabs, Mode::Execute) == Last::Go && LastLook(Mode::Stabs, Mode::Ambush) == Last::Change);
    static_assert(LastLook(Mode::Ambush, Mode::Ambush) == Last::Go && LastLook(Mode::Execute, Mode::Execute) == Last::Go && LastLook(Mode::Stabs, Mode::Stabs) == Last::Go && LastLook(Mode::Stabs, Mode::None) == Last::Wait);
    static_assert(Decide(false, false, 0, true, true, true, false) == Mode::Ambush && Decide(false, true, 0, true, true, true, true) == Mode::Ambush);
    static_assert(Decide(false, false, 0, true, true, false, false) == Mode::None && Decide(false, false, 0, true, false, true, false) == Mode::None);
    static_assert(Decide(false, false, 3, true, true, true, false) == Mode::None && Decide(true, true, 0, false, true, true, false) == Mode::None);
    static_assert(!Overdue(3933u, true, true) && Overdue(4300u, true, true) && !Overdue(4300u, false, true) && Overdue(5700u, false, true));
    static_assert(!Overdue(4300u, true, false) && Overdue(5434u, true, false) && !Overdue(5700u, false, false) && Overdue(6867u, false, false) && 6867u < kThrowMs);
    static_assert(Hers(1) && Hers(3) && Hers(5) && Hers(7) && !Hers(8) && !Hers(0) && !Hers(2) && !Hers(4) && !Hers(6) && !Hers(-1));
    static_assert(Wants(Mate{true, 6.f, 3.f, 20.f, 0}) && !Wants(Mate{true, 6.f, 0.2f, 20.f, 0}) && !Wants(Mate{true, 12.f, 5.f, 0.f, 0}));
    static_assert(Wants(Mate{true, 2.f, 0.f, 30.f, 800}) && !Wants(Mate{true, 2.f, 0.f, 30.f, 3000}) && !Wants(Mate{true, 2.f, 0.f, 120.f, 0}));
    static_assert(!Wants(Mate{false, 2.f, 3.f, 0.f, 0}) && Wants(Mate{true, 3.f, 2.f, 0.f, 9000}));
    auto same = [](float a, float b) { return std::fabs(MR::Wrap((a - b) * kPi / 180.f)) < .001f; };
    if (!same(Middle(-90.f, 90.f), 0.f) || !same(Middle(90.f, -90.f), 180.f) || !same(Middle(155.f, -155.f), 180.f) || !same(Middle(-20.f, 100.f), 40.f)) return 1;
    // a back row puts her behind, a front row in front, both looking at the enemy, for every way the enemy looks
    const Row back{MR::Row{1.8f, -90.f, 90.f, .5f, .65f, 60.f, -1, 1}, false}, front{MR::Row{1.8f, 90.f, -90.f, .5f, .65f, 60.f, -1, 2}, true};
    for (int i = 0; i < 12; ++i) for (const Row* r : {&back, &front}) {
        const float foeYaw = MR::Wrap(static_cast<float>(i) * kPi / 6.f), side = MR::Wrap(foeYaw - Middle(r->take.angMin, r->take.angMax) * kPi / 180.f), d = StandOff(r->take.dist);
        const SN::Position at{5.f + std::sin(side) * d, 1.f, -3.f + std::cos(side) * d, 1.f}, foe{5.f, 1.f, -3.f, 1.f};
        if (!MR::Takes(r->take, at, side, foe, foeYaw)) return 2;
        const float ahead = -std::sin(foeYaw) * (at.x - foe.x) - std::cos(foeYaw) * (at.z - foe.z);   // > 0 = in front of the enemy
        if (r->front ? ahead < 1.f : ahead > -1.f) return 3;
    }
    // where the throw itself puts the pair is a spot the row takes, seen from every side; a plain body is never dragged
    const Row hold231{MR::Row{1.8f, -90.f, 90.f, .65f, .65f, 90.f, -1, 1}, false, 231}, hold232{MR::Row{1.8f, 90.f, -90.f, .65f, .65f, 60.f, -1, 2}, true, 232};
    for (int i = 0; i < 12; ++i) for (const Row* r : {&hold231, &hold232}) {
        const float foeYaw = MR::Wrap(static_cast<float>(i) * kPi / 6.f), side = MR::Wrap(foeYaw - Middle(r->take.angMin, r->take.angMax) * kPi / 180.f), d = Hold(r->hold);
        const SN::Position foe{5.f, 1.f, -3.f, 1.f}, at{foe.x + std::sin(side) * d, 1.f, foe.z + std::cos(side) * d, 1.f};
        const float yaw = MR::Wrap(std::atan2(at.x - foe.x, at.z - foe.z)), px = at.x - std::sin(yaw) * d - foe.x, pz = at.z - std::cos(yaw) * d - foe.z;
        if (!MR::Takes(r->take, at, yaw, foe, foeYaw) || px * px + pz * pz > 1e-4f) return 17;
        if (std::fabs(MR::Wrap(yaw + (r->front ? kPi : 0.f) - foeYaw)) > 1e-3f) return 18;      // and the enemy keeps the way it looks
    }
    static_assert(Hold(231) == .726f && Hold(232) == .778f && Hold(233) > 1.7f && Hold(234) > 1.1f && Hold(0) == 0.f && Hold(230) == 0.f);
    // her own body never takes her spot away; a spot well off hers, or a floor away, is looked at as usual
    {
        const SN::Position foe{0.f, 0.f, 0.f, 1.f}, spot{0.f, 0.f, .726f, 1.f};
        if (!Beside(Her{true, {.1f, 0.f, .8f, 1.f}}, foe, spot) || !Beside(Her{true, {.6f, .3f, .4f, 1.f}}, foe, spot)) return 19;
        if (Beside(Her{false, spot}, foe, spot) || Beside(Her{true, {1.2f, 0.f, .8f, 1.f}}, foe, spot) || Beside(Her{true, {0.f, 2.f, .7f, 1.f}}, foe, spot)) return 20;
    }
    if (StandOff(1.f) < .89f || StandOff(1.8f) > 1.5f || StandOff(9.f) != 3.f) return 4;
    if (std::fabs(Rate(kAtkBack, 280.f) - 2.f) > 1e-5f || std::fabs(Rate(kAtkFront, 640.f) - 3.2f) > 1e-5f) return 5;
    // the damage estimate stays on the approved table: blue at level 8, purple at 15, both moves
    if (std::fabs(Estimate(140.f, 1, 8) - 280.f) > 3.f || std::fabs(Estimate(140.f, 2, 15) - 454.f) > 4.f || std::fabs(Estimate(200.f, 2, 15) - 648.f) > 6.f
        || std::fabs(Estimate(140.f, 0, 1) - 136.f) > 2.f || std::fabs(Estimate(140.f, 3, 15) - 610.f) > 8.f || Estimate(140.f, 9, 99) != Estimate(140.f, 3, 15)) return 9;
    // entries: as shipped, behind a 5-byte jump, behind a 14-byte one with padding; a changed body is refused
    {
        U8 at[sizeof kPowerBytes]; memcpy(at, kPowerBytes, sizeof at);
        if (!Entry(at, kPowerBytes, sizeof at)) return 10;
        at[0] = 0xE9; at[1] = 0x12; at[2] = 0x34; at[3] = 0x56; at[4] = 0x07;
        if (!Entry(at, kPowerBytes, sizeof at)) return 11;
        at[5] = 0x90; at[6] = 0x90; if (!Entry(at, kPowerBytes, sizeof at)) return 12;
        at[9] ^= 0xff; if (Entry(at, kPowerBytes, sizeof at)) return 13;
        U8 far_[sizeof kSummonBytes]; memcpy(far_, kSummonBytes, sizeof far_);
        const U8 jump[14] = {0xFF,0x25,0,0,0,0,1,2,3,4,5,6,7,8}; memcpy(far_, jump, sizeof jump);
        if (!Entry(far_, kSummonBytes, sizeof far_)) return 14;
        memcpy(at, kPowerBytes, sizeof at); at[3] ^= 1; if (Entry(at, kPowerBytes, sizeof at)) return 15;
        U8 none[sizeof kPowerBytes]; memset(none, 0x90, sizeof none); none[0] = 0xE9; if (Entry(none, kPowerBytes, sizeof none)) return 16;
    }
    // the hit's numbers go in only for her own throw
    alignas(16) static U8 stack[0x300], mgr[0x20];
    U8* f = stack + 0x100;
    auto put = [](U8* p, auto v) { memcpy(p, &v, sizeof v); };
    put(mgr + 0x10, UP(0x1234)); put(f - 0x10, reinterpret_cast<UP>(mgr)); put(f + 0x13C, int(kAtkBack)); put(f + all_knowing::Product[4], 9.f);
    strikePower.store(280.f); striker.store(0x9999); Rates(reinterpret_cast<UP>(f));
    if (Read<float>(reinterpret_cast<UP>(f) + all_knowing::Product[4]) != 9.f) return 6;
    striker.store(0x1234); Rates(reinterpret_cast<UP>(f));
    if (Read<float>(reinterpret_cast<UP>(f) + all_knowing::Product[4]) != 2.f || !Strike(0x1234, kAtkBack) || Strike(0x1234, 3703100u) || Strike(0x9999, kAtkBack)) return 7;
    put(f + 0x13C, 3703100); put(f + all_knowing::Product[4], 9.f); Rates(reinterpret_cast<UP>(f));
    if (Read<float>(reinterpret_cast<UP>(f) + all_knowing::Product[4]) != 9.f) return 8;
    striker.store(0); strikePower.store(0.f);
    static_assert(kEventRva + 5 + 0x4D196 == kEventWayRva && EventBytes[1] == 0x96 && EventBytes[2] == 0xD1 && EventBytes[3] == 0x04);
    static_assert(kCallRva + 5 + 0xB90 == kSummonRva && CallBytes[1] == 0x90 && CallBytes[2] == 0x0B);
    puts("HELEN_EXEC_SELFTEST_PASS|modes|teammate|sides|estimate|hooked_entries|power|owner_only|hold|own_body|last_look|release");
    return 0;
}
#endif
}
