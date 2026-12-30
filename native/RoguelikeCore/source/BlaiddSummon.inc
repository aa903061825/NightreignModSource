//  月之公主的命运：灵体布莱泽. Included inside namespace relic_sys
// (RelicSystem.h, before AbilityBatch10.inc); ab10::MoonFrame calls Moon at its dark moon burst, ab10::Frame calls Frame, ab10::Off
// and ab10::Reset call Off.
//   Blaidd = ER character c2010 (chr/c2010.* + sd/cs_c2010.bnk; c2010.hks, script 201000_battle and his FXRs already in the base),
//   made by the sinners' native creator (SinnerNative.h 0x5180b0) as an EnemyIns: name c2010, +0xcc 0, and (B4) +0xc0 = the
//   local player with its block kept, exactly as F6 DebugEnemyCreator.h makes its (visible) enemies. B2/B3 made him as the sinners
//   (+0xc0 0, detached): he lived, played 3017 and roared but was never drawn. With +0xc0
//   set the ctor 0x427fb0 reads the player as an MSB: category 2 only (0xe3d910 count +0x728 / base +0x72c, 0xe3d6c0 pointer
//   +0x730 when an index falls below the count); a count <= 0 never dereferences, any other count goes the old way
//   (AB10_BLAIDD_SPAWN route=bare). He drops the block when the player's map changes (the block could unload under him).
//   Shared actors and copies follow the same per-machine part rule. BlaiddCoop.inc can fall back to SoloSpawn.
//   The dark moon burst is not emitted for the frostbite that summons him.
//   NpcParam kNpc = copy of 20100000 with teamType 47
//   (the Revenant family's team: fights enemies, not, enemies fight it). Think kThink (B7) = copy of 20100000 (logic 10000 / goal 201000) with the family's sight and leash (NpcThinkParam 143400000:
//   eyes 180°, back home past 20 m in a fight instead of 6 m, no admirer wait). B7 moved both rows 20109900 -> 20109910: an older
//   Blaidd package (NpcParam 20109900, no think row) under this shared Core never summons.
//   Look: 295000 (vfx 57000 -> PhantomParam 200) and SpEffect 20109902 (frost look: 300160 + 442012 on dummy 905,
//  450060 along the blade as ER enemies' body enchants (B7, ;: one 1.2 m
//   blade mesh per point, so two new c2010 dummies 12 / 13 on R_Sword, scripts/c2010_blade_dummies.ps1)), both NpcParam spEffectID1/2.
//  Strength (B8, ): level rows kDoping + the local player's
//   level (PlayerGameData +0x68, Lv 1..kDopingTop), SpEffectParam 20109921..935 = copies of the Revenant family's 290000 + L
//   (BuddyParam baseDopingSpEffectId) with a steeper curve: per level HP +15 %, attack +25 % (the family: +10 % / +12 %;
//   Lv 15: x3.25 / x4.75). His base HP 1320 and attacks (median 240) sit by Frederick's 768 / 270. 深渊: no 877801 any more; he and the
//   Revenant family wear 召唤物强度 SpEffectParam 20109940 from NpcParam (his spEffectID4), neutral outside 深渊, where Abyss
//   writes a quarter of the level's enemy strength into it (AB10_BLAIDD_BUFF summon= says whether he has it).
//   Like the family he also wears a resident row: SpEffectParam 20109903 = Frederick's 296210 (attack
//   x0.4, damage taken x0.8, poise damage x0.05), NpcParam spEffectID3.
//   In / out: the Revenant family's entrance / recall FX
//   (c4340 anim 2001830 / 2001840: 461302 on dummy 960 + 461312 on dummy 905) as SpEffects kFxIn at birth and kFxOut at the
//   recall. kFxOut carries the ER spirit-ash disappear sound and (B7) hands over to
//   the ER spirit-ash fade on its end: 295130-295139, 0.2 s each, camouflage alpha 90 % -> 0 %, then 295190 (hidden); the delete
//   waits for it (kVanishMs). The frost row comes off when the recall starts.
//   Target (B5): the frostbite notice is born at the attacker, not the frostbitten one (frost rows'
//   cycle effect 502 -> Bullet 1010; B4 test: 0.47 m beside / 1.7 m above the player's feet, so B4 placed him behind the player
//   and he leapt off). The frostbitten enemy = the nearest live hostile EnemyIns within kTargetM of the player carrying an active
//   frost row (SpEffect stateInfo 260, the RelicCurse.inc walk), found in the world's character sets (TrainingGround.h DummySpot
//   walk); none -> no summon.:
//   was the newest frostbitten one among the local player's own eligible victims of the last 2 s (resolve_observer::Complete ->
//   Hit), else the newest victim.
// Spot: with the player 0.6–0.8 m from the enemy, kLeap from the enemy would land 5.8 m behind
//   the player): ground the player stood on lately (the sinners' trail rule, SinnerInvasion.h Remember: level samples 1 m apart,
//   kTrailAgeMs), the one nearest kLeap from the enemy within kSpotNear..kSpotFar; none -> the farthest kept one within kSpotFar,
//   else the player's own spot (AB10_BLAIDD_SPAWN spot=trail|far|player).
//   Entrance: placed there, then turned to the enemy with the native warp, then Wolf's Assault
//   3017 (ER original) carries him onto it (root motion ~6.5-7 m). B6 test: the yaw atan2(dx, dz) that
//   turns the sinners to a point sent him exactly the other way (3 s probe 7 m off, opposite side) -> B7 turns him by atan2 + pi,
//   descriptor and warp alike, and logs his yaw before / after (AB10_BLAIDD_FACE / ENTRANCE).
//   AI off until he lands, then on. Gone after kLifeMs (native delete 0x51b2b0, as F6 SharedSpawn Release), kDeadHoldMs after a
//   death, or when the run / roundtable visit ends. kCooldownMs from one summon to the next.
//   Follow his AI home was the spot he was made at, so past 20 m he ran back
//   there, and past kFarM he was deleted. Now, once his AI is on, Follow (below) keeps the home on the ground the summoner
//   stood on lately and warps him there (the sinners' warp) when he is left behind. Only one who cannot be brought back for
//   kLostMs past kFarM is dropped (why=far), or at once when the summoner went between the field and an arena.
// Switched off the game switches a character off (no AI object, warps and actions
//   refused) once chr+0x424 = distance to this PC's player x 1.8 / NpcParam updateActivatePriolity (getter 0x3d1c30, 0x3dc9e4) passes a
//   limit: ~21 m in the nightlords' arenas at his old 1.8 (43 samples, 29 on up to 20.2 m, 14 off from 22.5 m). His row has the
//   nightlords' 10 now. Made while off, he lost the entrance and the only try at AI on, and stood there for good. Drive now starts his
//   clock on the first frame he is on (Unit::awake) and tries AI on until it takes; BlaiddCoop.inc: a room owner too far off to run
//   him gives the cast back.
// Logs: AB10_BLAIDD_*.
namespace ab10 { bool HoldsMoon(UP actor, std::uint64_t steam) noexcept; }
namespace blaidd {
namespace N = ::sinner_native;
inline constexpr U32 kModel = 2010u, kNpc = 20109910u /* private NpcParam row (copy of 20100000, team 47), reserved at Prepare */,
                     kThink = 20109910u /* private NpcThinkParam row (copy of 20100000), same */, kEntrance = 3017u;
inline constexpr U32 kDonor = 20100000u;   // NpcParam Blaidd the Half-Wolf (native): the lookup must find it
inline constexpr U32 kSpiritLook = 295000u, kDoping = 20109920u /* + level: own copies of the family's 290000 + L, steeper */, kDopingTop = 15u, kSummon = 20109940u /* 召唤物强度, NpcParam spEffectID4 */, kFxIn = 20109900u, kFxOut = 20109901u, kFrost = 20109902u /* private SpEffectParam rows */,
                     kHidden = 295190u /* the ER spirit-ash fade's last row */;
inline constexpr std::uint64_t kCooldownMs = 60000, kLifeMs = 30000, kDeadHoldMs = 4000, kActWindowMs = 1500, kAiAfterMs = 2900,
                               kHealAfterMs = 500, kHealGiveUpMs = 2500, kVanishMs = 2800 /* kFxOut 0.6 s + fade 10 x 0.2 s + 0.2 s */;
inline constexpr float kLeap = 6.5F, kFarM = 60.0F, kLift = 0.3F, kTargetM = 25.0F;
inline constexpr float kSpotNear = 3.5F, kSpotFar = 9.0F, kSpotRise = 2.5F, kTrailStep = 1.0F, kSteady = 0.6F, kTrailJump = 30.0F;
inline constexpr std::uint64_t kTrailMs = 250, kTrailAgeMs = 30000;
inline constexpr U32 kTrailN = 64;
inline constexpr std::uint16_t kFrostState = 260;
// Follow (header). kHomeM stays under his think row's fight leash (backhomeBattleDist 20): the home moves while he is this
// close, or idle, so a fight away from an archer is not broken off by it. kWarpM is past kTargetM: he may be summoned there.
inline constexpr float kHomeM = 16.0F, kHomeStep = 2.0F, kWarpM = 30.0F, kStuckM = 12.0F, kStuckRise = 5.0F, kStillM = 1.0F, kBeside = 3.0F, kBesideFar = 9.0F, kLevel = 0.1F;
inline constexpr std::uint64_t kFollowMs = 250, kWarpHoldMs = 800, kIdleMs = 1500, kStuckMs = 4000, kWarpAgainMs = 1500, kLostMs = 10000, kFollowLogMs = 3000;

struct Unit {
    UP world{}, actor{}, target{}; std::uint64_t handle{}, targetHandle{}, born{}, died{}; N::Position asked{}, goal{};
    bool acted{}, faced{}, aiOff{}, aiOn{}, buffed{}, healed{}, dead{}, placed{}; U32 number{}, map{}, probes{}, turns{}, aiTries{};
    std::uint64_t awake{};   // the first frame the game had him switched on (header: Switched off)
    std::uint64_t vanishAt{}; const char* why{}; float want{};
    N::Position still{}; std::uint64_t followAt{}, stillAt{}, farSince{}, lostSince{}, apartSince{}, warpAt{}, followLog{}; U32 homes{}, warps{}, refused{};
};
inline Unit solo{};
inline std::uint64_t lastAt{};
inline int abi = -1;              // -1 unknown, 0 guards differ or kNpc not in this regulation (never summon), 1 ok
inline bool homeAbi{};            // the AI home fields are where we write them; else he only warps
inline U32 summons{}, skips{};

// Some packages omit the row or chr/c2010. Summon only when the
// regulation has kNpc. The game's NpcParam lookup 0x140E954F0(out, id): out +0 row (0 = none), +8 id; table 6 at +0x66.
inline constexpr UP NpcLookupRva = 0xE954F0, NpcLookupTableRva = 0xE95556;
inline constexpr U8 NpcLookupBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                        0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x30, 0x8b, 0xf2};
inline constexpr U8 NpcLookupTable[] = {0x45, 0x33, 0xc0, 0x41, 0x8d, 0x50, 0x06};   // xor r8d,r8d ; lea edx,[r8+6]
struct NpcLook { UP row; int id; int version; };
inline UP NpcRow(int id) noexcept {
    NpcLook o{};
    __try { Fn<void(__fastcall*)(NpcLook*, int)>(NpcLookupRva)(&o, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return o.id == id ? o.row : 0;
}
inline bool Ready() noexcept {
    if (abi >= 0) return abi == 1;
    const UP bad = N::Abi();
    bool lookup = false; __try { lookup = N::Same(NpcLookupRva, NpcLookupBytes, sizeof NpcLookupBytes) && N::Same(NpcLookupTableRva, NpcLookupTable, sizeof NpcLookupTable); } __except (EXCEPTION_EXECUTE_HANDLER) { lookup = false; }
    const UP donor = lookup ? NpcRow(static_cast<int>(kDonor)) : 0, own = lookup ? NpcRow(static_cast<int>(kNpc)) : 0;
    abi = !bad && lookup && donor && own ? 1 : 0; homeAbi = abi == 1 && N::HomeAbi();
    Log("AB10_BLAIDD_READY|ok=%d|abi_rva=%llx|lookup=%u|donor_row=%u|own_row=%u|home=%u", abi, static_cast<unsigned long long>(bad), unsigned(lookup), unsigned(donor != 0), unsigned(own != 0), unsigned(homeAbi));
    return abi == 1;
}

inline bool Near(const N::Position& a, float x, float y, float z, float m) noexcept {
    const float dx = a.x - x, dy = a.y - y, dz = a.z - z; return dx * dx + dy * dy + dz * dz <= m * m;
}
inline float Flat(const N::Position& a, const N::Position& b) noexcept { const float dx = a.x - b.x, dz = a.z - b.z; return std::sqrt(dx * dx + dz * dz); }

// Ground a player stood on lately (game thread; the local one in Frame, a teammate with a summon in BlaiddCoop OwnerActor):
// a sample every kTrailMs; the previous one is kept when the
// player was level there (the samples before and after within kSteady m of its height) and kTrailStep m from the last kept.
// A kTrailJump step (warp, respawn) or a moved placement point (NR floating origin re-centre) starts it over.
struct Spot { N::Position p{}; std::uint64_t at{}; };
struct Trail { Spot s[kTrailN]{}; U32 head{}, count{}, recent{}; N::Position a{}, b{}, home{}; std::uint64_t last{}; };
inline Trail trail{};   // the local player's
inline const Spot& Back(const Trail& t, U32 back) noexcept { return t.s[(t.head + kTrailN - back) % kTrailN]; }   // back 1 = newest
inline void Remember(Trail& r, UP player, std::uint64_t now) noexcept {
    if (now - r.last < kTrailMs) return;
    r.last = now;
    const N::Position p = N::CurrentPoint(player); if (!N::Finite(p)) return;
    const N::Position home = N::Placement(player);
    if (r.recent && (Flat(p, r.b) > kTrailJump || (N::Finite(home) && N::Finite(r.home) && Flat(home, r.home) > 1.0F))) { r = Trail{}; r.last = now; }
    r.home = home;
    const bool level = r.recent >= 2 && std::fabs(r.a.y - r.b.y) < kSteady && std::fabs(p.y - r.b.y) < kSteady;
    if (level && (!r.count || Flat(r.b, Back(r, 1).p) >= kTrailStep)) { r.s[r.head] = Spot{r.b, now}; r.head = (r.head + 1) % kTrailN; if (r.count < kTrailN) ++r.count; }
    r.a = r.b; r.b = p; if (r.recent < 2) ++r.recent;
}
// Where he appears for an enemy at e: the kept spot nearest kLeap from it (kSpotNear..kSpotFar, within kSpotRise of its height;
// newest on a tie), else the farthest kept one within kSpotFar, else none.
inline const char* FromTrail(const N::Position& e, std::uint64_t now, N::Position& out) noexcept {
    float best = 1e9F, farD = -1.0F; N::Position farP{};
    for (U32 back = 1; back <= trail.count; ++back) {
        const Spot& s = Back(trail, back); if (now < s.at || now - s.at > kTrailAgeMs) break;   // newest first
        const float d = Flat(s.p, e); if (d > kSpotFar || std::fabs(s.p.y - e.y) > kSpotRise) continue;
        if (d >= kSpotNear && std::fabs(d - kLeap) < best - 0.25F) { best = std::fabs(d - kLeap); out = s.p; }
        if (d > farD) { farD = d; farP = s.p; }
    }
    if (best < 1e9F) return "trail";
    if (farD >= 0.0F) { out = farP; return "far"; }
    return nullptr;
}

// Ground beside the summoner at p: the kept spot nearest kBeside from it within kBesideFar and kSpotRise of its height (newest
// on a tie), else where it stands still now (off a lift: the trail keeps nothing within kTrailStep of its last spot). None while
// it is in the air, on a steep slope or just warped: he waits.
inline bool Beside(const Trail& t, const N::Position& p, std::uint64_t now, N::Position& out) noexcept {
    float best = 1e9F;
    for (U32 back = 1; back <= t.count; ++back) {
        const Spot& s = Back(t, back); if (now < s.at || now - s.at > kTrailAgeMs) break;
        const float d = Flat(s.p, p); if (d > kBesideFar || std::fabs(s.p.y - p.y) > kSpotRise) continue;
        if (std::fabs(d - kBeside) < best - 0.25F) { best = std::fabs(d - kBeside); out = s.p; }
    }
    if (best < 1e9F) return true;
    if (t.recent < 2 || std::fabs(t.a.y - t.b.y) > kLevel || std::fabs(p.y - t.b.y) > kLevel || Flat(t.b, p) > kBesideFar) return false;
    out = t.b; return true;
}

// An active SpEffect node whose row has stateInfo 260 (the frost rows; RelicCurse.inc States() walk: +0x190 module, list +8,
// next +0x38, flags +0x68, row +0x156).
inline bool Frostbitten(UP chr) noexcept {
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const UP row = Read<UP>(node); if (row && Read<std::uint16_t>(row + 0x156) == kFrostState) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}
// The world's character sets (TrainingGround.h DummySpot): world+0x170b8[group], groups 0..0x84, each a CS::ChrSet (0x2c15d70)
// or CS::OpenFieldChrSet (0x2c19b48): +0x10 slot count, +0x18 slots of 16 bytes, the character at +0. Team = ChrIns+0x74
// (FateEnemyApplyInterop.h); friendly teams are skipped: 1 human, 2 white phantom, 8 friend, 12 battle friend, 47 spirit summon (him).
inline constexpr UP kChrSets = 0x170b8, kChrSetVt = 0x2c15d70, kOpenFieldChrSetVt = 0x2c19b48, kTeam = 0x74;
inline constexpr U32 kChrSetGroups = 0x85;
constexpr bool Friendly(U8 team) noexcept { return team == 1 || team == 2 || team == 8 || team == 12 || team == 47; }
static_assert(Friendly(47) && Friendly(8) && !Friendly(6) && !Friendly(7), "blaidd friendly teams");
// The frostbitten enemy: the nearest live hostile EnemyIns within kTargetM of the player with a frost row (header: Target).
struct Pick { UP actor{}; std::uint64_t handle{}; N::Position point{}; U32 seen{}; };
inline Pick Target(UP world, const N::Position& me) noexcept {
    Pick best{}; float bestD2 = kTargetM * kTargetM;
    __try {
        for (U32 g = 0; g < kChrSetGroups; ++g) {
            const UP set = Read<UP>(world + kChrSets + g * 8); if (!set) continue;
            const UP vt = Read<UP>(set); if (vt != imageBase + kChrSetVt && vt != imageBase + kOpenFieldChrSetVt) continue;
            const U32 n = Read<U32>(set + 0x10); const UP table = Read<UP>(set + 0x18); if (!table || n > 4096) continue;
            for (U32 i = 0; i < n; ++i) {
                const UP chr = Read<UP>(table + static_cast<UP>(i) * 16);
                if (!chr || chr == solo.actor || chr == LocalPlayer() || Read<UP>(chr) != imageBase + N::EnemyVtable || Friendly(Read<U8>(chr + kTeam)) || !Frostbitten(chr)) continue;
                const auto r = N::ReadActor(world, chr);
                if (!r.valid || r.hp == 0 || !N::Finite(r.point)) continue;
                ++best.seen;
                const float dx = r.point.x - me.x, dy = r.point.y - me.y, dz = r.point.z - me.z, d2 = dx * dx + dy * dy + dz * dz;
                if (d2 <= bestD2) { const U32 seen = best.seen; best = Pick{chr, Read<std::uint64_t>(chr + 8), r.point, seen}; bestD2 = d2; }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return Pick{}; }
    return best;
}
// The F6 descriptor (DebugEnemyCreator.h Fill) with our rotation: name c2010, no CharaInit profile (+0xcc 0), +0xc0 part
// (the local player as F6 does, or 0 = the sinners' bare way).
inline void Fill(U8* init, U32 map, N::Position p, float yaw, UP part) noexcept {
    memset(init, 0, N::InitBytes); p.w = 1.0F; N::Put(init, 0, p);
    N::Put(init, 0x10, N::Position{0.0F, yaw, 0.0F, 0.0F});
    N::Put(init, 0x20, N::Position{1, 1, 1, 1}); N::Put(init, 0x30, N::Position{1, 1, 1, 1});
    N::Put(init, 0x40, kNpc); N::Put(init, 0x44, kThink); N::Put(init, 0x48, 0xFFFFFFFFu); N::Put(init, 0x4c, 0xFFFFFFFFu);
    auto name = reinterpret_cast<wchar_t*>(init + 0x50); swprintf_s(name, 32, L"c%04u", kModel);
    init[0x91] = 2; N::Put(init, 0x98, reinterpret_cast<UP>(name)); N::Put<std::uint64_t>(init, 0xa8, 5); N::Put<std::uint64_t>(init, 0xb0, 31); init[0xb8] = 1;
    if (part) N::Put(init, 0xc0, part);
    N::Put(init, 0xc8, map); N::Put<U32>(init, 0xd4, 6);
}
// The player read as an MSB by the ctor: category 2 count (+0x728). <= 0 = no dereference on either reader.
inline bool PartSafe(UP player, int& count) noexcept {
    count = 1; __try { count = Read<int>(player + 0x728); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return count <= 0;
}
inline U8 Byte(UP a) noexcept { __try { return Read<U8>(a); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0xee; } }
inline float YawOf(UP a) noexcept { __try { return N::Yaw(a); } __except (EXCEPTION_EXECUTE_HANDLER) { return 99.0F; } }   // log only
// Native delete (WorldChrMan, chr) for our EnemyIns; sinner_native::Delete takes PlayerIns only.
inline bool Delete(UP world, UP chr, std::uint64_t handle) noexcept {
    if (!world || !chr || chr == LocalPlayer()) return false;
    __try {
        if (N::Resolve(world, handle) != chr || Read<UP>(chr) != imageBase + N::EnemyVtable) return false;
        if (Read<U8>(chr + 0x1f3) & 0x20) return true;
        Fn<void(__fastcall*)(void*, void*)>(N::DeleteRva)(reinterpret_cast<void*>(world), reinterpret_cast<void*>(chr));
        return (Read<U8>(chr + 0x1f3) & 0x20) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
namespace sync {
    bool Team() noexcept;
    bool Pending() noexcept;
    void Reset() noexcept;
    bool Request(UP player, const N::Position& me, const N::Position& at, const Pick& t, std::uint64_t now) noexcept;
    void Step(UP player, std::uint64_t now) noexcept;
}
inline void Drop(const char* why, std::uint64_t now) noexcept {
    auto& unit = solo;
    if (!unit.actor) return;
    bool ok = false; if (unit.world && unit.world == N::World()) ok = Delete(unit.world, unit.actor, unit.handle);
    Log("AB10_BLAIDD_GONE|n=%u|why=%s|after_ms=%llu|deleted=%u", unit.number, why, now - unit.born, unsigned(ok));
    unit = Unit{};
}
void Off() noexcept {
    sync::Reset();
    if (solo.actor) Drop("off", GetTickCount64());
    trail = Trail{};
}

// Identical to the released path, including the detach and cooldown on a failed creation.
// A timeout reuses the original trigger without requiring the frost effect to still be present.
inline bool SoloSpawn(UP player, UP world, U32 map, const N::Position& me, const Pick& t, const N::Position& at,
                      const char* spot, float x, float y, float z, std::uint64_t now) noexcept {
    auto& unit = solo;
    const N::Position e = t.point;
    const float face = std::atan2(at.x - e.x, at.z - e.z);   // to the enemy (B7: atan2 + pi, see the header)
    int count = 1; const bool placed = player == LocalPlayer() && PartSafe(player, count);
    alignas(16) U8 init[N::InitBytes]; Fill(init, map, at, face, placed ? player : 0);
    const U32 number = ++summons;
    const UP chr = ::sinner_share::SoloCreate(world, init, number);
    UP held{};
    const bool shape = chr && chr != LocalPlayer() && Read<UP>(chr) == imageBase + N::EnemyVtable;
    const bool kept = shape && (placed || N::Detach(chr, held));
    lastAt = now;   // a failed try waits the cooldown too: no retry storm on a broken native
    if (!kept) {
        Log("AB10_BLAIDD_SPAWN_REJECT|n=%u|npc=%u|chr=%p|why=%s", number, kNpc, reinterpret_cast<void*>(chr), shape ? "detach" : "shape");
        if (chr && chr != LocalPlayer()) (void)Delete(world, chr, Read<std::uint64_t>(chr + 8));
        return false;
    }
    unit = Unit{}; unit.world = world; unit.actor = chr; unit.handle = Read<std::uint64_t>(chr + 8); unit.born = now; unit.asked = at; unit.number = number;
    unit.placed = placed; unit.map = map; unit.target = t.actor; unit.targetHandle = t.handle; unit.goal = e;
    Log("AB10_BLAIDD_SPAWN|n=%u|npc=%u|chr=%p|route=%s|part_count=%d|block=%u|frost_enemies=%u|spot=%s|kept=%u|leap=%.2f|enemy_dist=%.2f|at=%.1f,%.1f,%.1f|enemy=%.1f,%.1f,%.1f|frost=%.1f,%.1f,%.1f",
        number, kNpc, reinterpret_cast<void*>(chr), placed ? "f6" : "bare", count, unsigned(N::BlockObject(chr) != 0), t.seen,
        spot, trail.count, static_cast<double>(Flat(at, e)), static_cast<double>(Flat(me, e)), static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z),
        static_cast<double>(e.x), static_cast<double>(e.y), static_cast<double>(e.z), static_cast<double>(x), static_cast<double>(y), static_cast<double>(z));
    return true;
}

// ab10::MoonFrame, at a dark moon frostbite point (x, y, z) within 10 m of the local player. true = summoned (no burst then).
bool Moon(UP player, float x, float y, float z, std::uint64_t now) noexcept {
    auto& unit = solo;
    if (unit.actor || (lastAt && now - lastAt < kCooldownMs) || sync::Pending()) return false;
    if (!Ready()) return false;
    const UP world = N::World(); const U32 map = N::Map(); if (!world || !map || map == 0xffffffffu) return false;
    const N::Position me = N::CurrentPoint(player); if (!N::Finite(me)) return false;
    const Pick t = Target(world, me);
    if (!t.actor) { if (skips++ < 20) Log("AB10_BLAIDD_SKIP|why=no_frost_enemy|seen=%u|frost=%.1f,%.1f,%.1f", t.seen, static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)); return false; }
    // ground the player stood on (header: Spot)
    const N::Position e = t.point;
    N::Position q{}; const char* spot = FromTrail(e, now, q); if (!spot) { q = me; spot = "player"; }
    const N::Position at{q.x, q.y + kLift, q.z, 1.0F};
    if (sync::Team() && sync::Request(player, me, at, t, now)) return true;
    return SoloSpawn(player,world,map,me,t,at,spot,x,y,z,now);
}

// The recall: kFxOut on him (its end starts the ER spirit-ash fade), the frost off, AI off, the native delete kVanishMs later
// (Frame keeps calling until then).
inline void Vanish(const N::Reading& r, const char* why, std::uint64_t now) noexcept {
    auto& unit = solo;
    if (!unit.vanishAt) {
        unit.vanishAt = now ? now : 1; unit.why = why;
        N::ApplyHere(unit.actor, kFxOut); const bool fx = N::HasEffect(unit.actor, kFxOut);
        const bool frost = N::RemoveEffect(unit.actor, kFrost);
        if (r.aiKnown && r.aiEnabled) (void)N::Ai(r.identity, false);
        Log("AB10_BLAIDD_VANISH|n=%u|why=%s|fx=%u|frost_off=%u|after_ms=%llu", unit.number, why, unsigned(fx), unsigned(frost), now - unit.born);
        return;
    }
    if (now - unit.vanishAt >= kVanishMs) {
        int step = N::HasEffect(unit.actor, kHidden) ? 10 : -1;   // 0..9 = 295130 + step on him, 10 = 295190
        for (int i = 9; step < 0 && i >= 0; --i) if (N::HasEffect(unit.actor, 295130u + static_cast<U32>(i))) step = i;
        Log("AB10_BLAIDD_FADED|n=%u|step=%d|fx_out=%u|ms=%llu", unit.number, step, unsigned(N::HasEffect(unit.actor, kFxOut)), now - unit.vanishAt);
        Drop(unit.why, now);
    }
}

inline void Drive(Unit& unit, UP world, const N::Reading& r, std::uint64_t now, int summonerLevel) noexcept;
// Keep him with his summoner once he has landed (header: Follow). Game thread, on the machine that runs his AI.
//   home: onto the ground beside the summoner while he is within kHomeM of it, or idle (kIdleMs on one spot, no attack) anywhere.
//   warp: past kWarpM for kWarpHoldMs, or kStuckM / kStuckRise away and idle for kStuckMs (no way back to the home).
// A warp the game takes but does not carry out leaves him far, so it is made again. Warped = this call moved him.
enum class Went : U8 { Stay, Warped, Lost };
inline Went Follow(Unit& unit, const Trail& t, UP summoner, const N::Reading& r, std::uint64_t now) noexcept {
    if (!unit.aiOn || now - unit.followAt < kFollowMs) return Went::Stay;
    unit.followAt = now;
    const N::Position me = N::CurrentPoint(summoner);
    if (!N::Finite(me) || !N::Finite(r.point)) return Went::Stay;
    const bool attack = r.currentAction >= 3000u && r.currentAction < 4000u;
    if (!unit.stillAt || attack || !Near(r.point, unit.still.x, unit.still.y, unit.still.z, kStillM)) { unit.still = r.point; unit.stillAt = now; }
    const std::uint64_t idle = now - unit.stillAt;
    const float flat = Flat(me, r.point), rise = me.y - r.point.y, dist = std::sqrt(flat * flat + rise * rise);
    if (dist <= kWarpM) unit.farSince = 0; else if (!unit.farSince) unit.farSince = now;
    if (dist <= kFarM) unit.lostSince = 0; else if (!unit.lostSince) unit.lostSince = now;
    if (flat <= kStuckM && std::fabs(rise) <= kStuckRise) unit.apartSince = 0; else if (!unit.apartSince) unit.apartSince = now;
    // field <-> arena: his ground is not loaded there
    const bool stage = ::sinner_invasion::FieldArea(N::Map()) == ::sinner_invasion::FieldArea(unit.map);
    if (unit.lostSince && (!stage || now - unit.lostSince >= kLostMs)) {
        Log("AB10_BLAIDD_FOLLOW_LOST|n=%u|dist=%.1f|stage=%u|warps=%u|refused=%u|ai=%u", unit.number, static_cast<double>(dist), unsigned(stage), unit.warps, unit.refused, unsigned(r.aiKnown));
        return Went::Lost;
    }
    N::Position spot{}; const bool ground = stage && Beside(t, me, now, spot);
    const N::Position home = N::Home(unit.actor);
    if (now - unit.followLog >= kFollowLogMs) {
        unit.followLog = now;
        Log("AB10_BLAIDD_FOLLOW|n=%u|dist=%.1f|dy=%.1f|home_dist=%.1f|ground=%u|kept=%u|homes=%u|warps=%u|refused=%u|idle_ms=%llu|hp=%u|ai=%u/%u|action=%u", unit.number, static_cast<double>(dist), static_cast<double>(rise),
            static_cast<double>(Flat(home, r.point)), unsigned(ground), t.count, unit.homes, unit.warps, unit.refused, idle, r.hp, unsigned(r.aiKnown), unsigned(r.aiEnabled), r.currentAction);
    }
    if (!ground) return Went::Stay;
    const bool left = unit.farSince && now - unit.farSince >= kWarpHoldMs, stuck = unit.apartSince && now - unit.apartSince >= kStuckMs && idle >= kStuckMs;
    if ((left || stuck) && r.aiKnown && now - unit.warpAt >= kWarpAgainMs) {
        const N::Position at{spot.x, spot.y + kLift, spot.z, 1.0F};
        const float yaw = std::atan2(at.x - me.x, at.z - me.z);   // to the summoner (atan2 + pi, header: Entrance)
        unit.warpAt = now;
        const bool ok = N::WarpTo(r.identity, at, N::Position{0.0F, yaw, 0.0F, 0.0F});
        if (ok) {
            ++unit.warps; unit.farSince = unit.apartSince = 0; unit.still = at; unit.stillAt = now;
            if (homeAbi && N::MoveHome(unit.actor, spot, yaw)) ++unit.homes;
            N::ApplyHere(unit.actor, kFxIn);
        } else ++unit.refused;
        Log("AB10_BLAIDD_WARP|n=%u|ok=%u|why=%s|dist=%.1f|dy=%.1f|beside=%.1f|warps=%u|refused=%u|after_ms=%llu|to=%.1f,%.1f,%.1f", unit.number, unsigned(ok), left ? "far" : "stuck", static_cast<double>(dist), static_cast<double>(rise),
            static_cast<double>(Flat(at, me)), unit.warps, unit.refused, now - unit.born, static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z));
        return ok ? Went::Warped : Went::Stay;
    }
    if (homeAbi && (dist <= kHomeM || idle >= kIdleMs) && !Near(home, spot.x, spot.y, spot.z, kHomeStep) &&
        N::MoveHome(unit.actor, spot, std::atan2(spot.x - me.x, spot.z - me.z))) ++unit.homes;
    return Went::Stay;
}
void Frame(UP player, std::uint64_t now) noexcept {
    sync::Step(player, now);
    auto& unit = solo;
    if (player == LocalPlayer()) Remember(trail, player, now);
    if (!unit.actor) return;
    const UP world = N::World();
    if (!world || world != unit.world || N::Resolve(world, unit.handle) != unit.actor) { Log("AB10_BLAIDD_LOST|n=%u|after_ms=%llu", unit.number, now - unit.born); unit = Unit{}; return; }
    const auto r = N::ReadActor(world, unit.actor);
    if (!r.valid) { if (now - unit.born > 5000) Drop("unreadable", now); return; }
    if (r.hp == 0) {
        if (!unit.dead) { unit.dead = true; unit.died = now; Log("AB10_BLAIDD_DEAD|n=%u|after_ms=%llu", unit.number, now - unit.born); }
        else if (now - unit.died >= kDeadHoldMs) Vanish(r, "dead", now);
        return;
    }
    if (unit.vanishAt || now - unit.born >= kLifeMs) { Vanish(r, "time", now); return; }
    const N::Position me = N::CurrentPoint(player);
    if (Follow(unit, trail, player, r, now) == Went::Lost) { Drop("far", now); return; }
    // a creator character is in no block's set: the block it holds may unload under it once the player has moved on
    if (unit.placed && N::Map() != unit.map) { UP was{}; unit.placed = false; const bool ok = N::Detach(unit.actor, was); Log("AB10_BLAIDD_UNBLOCK|n=%u|ok=%u|after_ms=%llu", unit.number, unsigned(ok), now - unit.born); }
    // draw evidence at 1 s and 3 s: where he stands, his block, the character's flag bytes
    if (unit.probes < 2 && now - unit.born >= (unit.probes ? 3000u : 1000u)) {
        ++unit.probes; const UP a = unit.actor;
        const float dx = r.point.x - me.x, dy = r.point.y - me.y, dz = r.point.z - me.z;
        if (unit.target && N::Resolve(world, unit.targetHandle) == unit.target) { const auto t = N::ReadActor(world, unit.target); if (t.valid && N::Finite(t.point)) unit.goal = t.point; }
        Log("AB10_BLAIDD_PROBE|n=%u|after_ms=%llu|dist=%.2f|dy=%.2f|enemy_dist=%.2f|pos=%.1f,%.1f,%.1f|block=%u|b1f3=%02x|b1f6=%02x|b1f8=%02x|b551=%02x|b552=%02x|b29=%02x",
            unit.number, now - unit.born, static_cast<double>(std::sqrt(dx * dx + dy * dy + dz * dz)), static_cast<double>(dy), static_cast<double>(Flat(r.point, unit.goal)),
            static_cast<double>(r.point.x), static_cast<double>(r.point.y), static_cast<double>(r.point.z), unsigned(N::BlockObject(a) != 0),
            Byte(a + 0x1f3), Byte(a + 0x1f6), Byte(a + 0x1f8), Byte(a + 0x551), Byte(a + 0x552), Byte(a + 0x29));
    }
    Drive(unit, world, r, now, 0);
}
// Same effects / heal / face / Wolf's Assault / AI sequence. Only the owner drives a shared actor.
inline void Drive(Unit& unit, UP world, const N::Reading& r, std::uint64_t now, int summonerLevel) noexcept {
    if (!unit.awake) {   // nothing below works on one who is switched off
        if (!r.aiKnown) return;
        unit.awake = now;
        if (now != unit.born) Log("AB10_BLAIDD_AWAKE|n=%u|after_ms=%llu", unit.number, now - unit.born);
    }
    const std::uint64_t up = now - unit.awake;
    if (!unit.buffed) {
        unit.buffed = true;
        const bool look = N::HasEffect(unit.actor, kSpiritLook) || (N::ApplyHere(unit.actor, kSpiritLook), N::HasEffect(unit.actor, kSpiritLook));
        const UP data = LocalData(); int lv = summonerLevel ? summonerLevel : (data ? Read<int>(data + 0x68, -1) : -1);   // PlayerGameData level (RelicBuffs.inc)
        lv = lv < 1 ? 1 : (lv > static_cast<int>(kDopingTop) ? static_cast<int>(kDopingTop) : lv);
        const U32 doping = kDoping + static_cast<U32>(lv);
        N::ApplyHere(unit.actor, doping); const bool c = N::HasEffect(unit.actor, doping);
        const bool s = N::HasEffect(unit.actor, kSummon);
        N::ApplyHere(unit.actor, kFxIn); const bool fx = N::HasEffect(unit.actor, kFxIn);
        Log("AB10_BLAIDD_BUFF|n=%u|look=%u|level=%d|doping=%u|on=%u|summon=%u|fx_in=%u|hp=%u|max_hp=%u", unit.number, unsigned(look), lv, doping, unsigned(c), unsigned(s), unsigned(fx), r.hp, r.maximumHp);
    }
    // the doping's maxHpRate raises the maximum on a later update; refill once it shows (as the sinners)
    if (!unit.healed && up >= kHealAfterMs && (r.hp < r.maximumHp || up >= kHealGiveUpMs)) {
        unit.healed = true; const bool ok = r.hp != r.maximumHp && N::Hp(r.identity, r.maximumHp);
        Log("AB10_BLAIDD_HEAL|n=%u|hp=%u|max_hp=%u|set=%u", unit.number, r.hp, r.maximumHp, unsigned(ok));
    }
    if (!unit.aiOff && r.aiKnown) { unit.aiOff = true; if (r.aiEnabled) (void)N::Ai(r.identity, false); }
    // Give replicas a short head start before the owner launches 3017. No local action on replicas.
    if (summonerLevel && up < 200) return;
    if (!unit.acted && up < kActWindowMs) {
        // turn to the enemy first (the native warp, as the sinners' Face); Wolf's Assault goes the frame after
        if (!unit.faced) {
            N::Position goal = unit.goal;
            if (unit.target && N::Resolve(world, unit.targetHandle) == unit.target) { const auto t = N::ReadActor(world, unit.target); if (t.valid && N::Finite(t.point)) goal = t.point; }
            unit.goal = goal; ++unit.turns;
            const float was = YawOf(unit.actor); unit.want = std::atan2(r.point.x - goal.x, r.point.z - goal.z);   // atan2 + pi (header)
            const bool ok = N::Finite(r.point) && N::WarpTo(r.identity, r.point, N::Position{0.0F, unit.want, 0.0F, 0.0F});
            if (ok || up + 300 >= kActWindowMs) {
                unit.faced = true;
                Log("AB10_BLAIDD_FACE|n=%u|ok=%u|tries=%u|after_ms=%llu|enemy_dist=%.2f|yaw_was=%.2f|want=%.2f", unit.number, unsigned(ok), unit.turns, now - unit.born,
                    static_cast<double>(Flat(r.point, goal)), static_cast<double>(was), static_cast<double>(unit.want));
            }
        } else if (N::Action(r.identity, kEntrance)) {
            unit.acted = true;
            Log("AB10_BLAIDD_ENTRANCE|n=%u|action=%u|after_ms=%llu|yaw=%.2f|want=%.2f", unit.number, kEntrance, now - unit.born, static_cast<double>(YawOf(unit.actor)), static_cast<double>(unit.want));
        }
        else if (up + 20 >= kActWindowMs) Log("AB10_BLAIDD_ENTRANCE_MISSED|n=%u|action=%u", unit.number, kEntrance);
    }
    if (!unit.aiOn && up >= (unit.acted ? kAiAfterMs : kActWindowMs)) {   // every frame until it takes: he may be switched off just now
        bool on = false; bool enabled = false;
        if (r.aiKnown) { on = N::Ai(r.identity, true); enabled = on; } else { N::Identity t = r.identity; on = N::ReadAi(t, enabled) && (enabled || N::Ai(t, true)); }
        unit.aiOn = on;
        if (on || !unit.aiTries++) Log("AB10_BLAIDD_AI_ON|n=%u|ok=%u|after_ms=%llu", unit.number, unsigned(on), now - unit.born);
    }
}
#include "BlaiddCoop.inc"
}   // namespace blaidd
