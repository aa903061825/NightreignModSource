// Stronghold relic effects (据点). Included inside namespace relic_sys.
// Core reads the clear flags itself through the game's own reader (0x1405E7260 on CSEventFlagMan 0x143C115A8), at every map
// instance (flag + 100000000 x 0..9, the way common 1401 / 1404 list the evergaol and tower instances; m60 field flags have
// instance 0 only). what counts is what the game's own relic events count. kUnits is generated from the base's map
// events (RelicOutpostUnits.generated.h): every flag the
// stronghold (90015050 / 90015051), evergaol (90045002), stronghold-invader (90015304), field-invader (90005390) and tower
// (map events -> 8140) events wait on. Before the table was written by hand and had no invaders and no towers.
// a map's stronghold flags are its map variations' bosses (the game's
// counter calls sit in IsMapVariation branches), so an instance lights one of them: a unit is on when ANY of its flags is on,
// once per instance. The groups (锻造村 m50_10 / m50_11, m38_00 / m38_10) were four
// variations each and could never complete. MMV's marsh / 锻造村 counter calls wait on the boss's character id, which no
// event sets: the table uses the flag the boss's death event sets. 大空洞 underground forts (m53) have no counter event at
// all; their stronghold bosses (log 11200) count as 要塞. Flags already on when the run goes live do not count.
//塔之镇 advances 8155 in its own map events instead of 90015304; its two invaders are
// the last row, an `each` unit (bit i = flag i, +2 each). Their flags are set where the player is in the arena, so a room
// needs the owner's set like any other. Layers:
//   A 任意据点 (30)    : +1 a stronghold, 封印监牢 +2, 罪人 +2 (the game's invaders, and Core's own sinner deaths)
//   B 大教堂／锻造村 (10) : Church        D 大型营地／沼泽 (10): Camp        E 要塞／遗迹 (10): Fort
//   C 塔与寺院 (7)      : a tower's mechanism. Core holds the layer's rows of the three native chains (专注 7069101.. /
//                         卢恩 7069301.. / 发现力 7069401.., common 1403's payloads). The line's native marker 7060101 is no
//                         longer put on: 1403 checks it once when the map's events start, before Core puts anything on, so it
//                         ended at once and the line never moved.
// Each equipped A/B/D/E line keeps its exact layer row on (kOutpost, spCategory 0).
// The game's own counters 8140 / 8145 / 8165 / 8170 / 8175 / 8610 are logged next to ours for comparison.
// 任务 board: every equipped line's layers go to quest::Relic (k = A 0,
// B 1, D 2, E 3, C 4), one stage = the most it takes.
// In a room: what a machine sees go on is 'seen'; a member sends its seen set to the
// owner, the owner counts each instance once and sends everyone the counted set ('ok', RelicPeers.inc 据点). Only counted
// instances add layers. Solo, as the owner, or when the owner's Core is silent: seen is counted here at once.
namespace outpost {
using U16 = std::uint16_t;
inline constexpr UP FlagManRva = 0x3C115A8, FlagReadRva = 0x5E7260;
inline constexpr U8 FlagReadBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x83, 0x3A, 0x00, 0x48, 0x8B, 0xDA};
enum Kind : U8 { Fort, Camp, Church, Other, Gaol, Sinner, Tower };   // E / D / B / A only / A +2 / A +2 / C
struct Unit { int flag[6]; U8 n, kind, inst; bool each{}; };   // any flag on = the unit; inst: map instances to read (10, or 1 for m60 field flags); each: bit i = flag i, inst = n
#include "RelicOutpostUnits.generated.h"
inline constexpr U32 kN = sizeof kUnits / sizeof kUnits[0];
//  the 群体首领 clear flags (eng::kGroupBoss) are read here with the units; a fresh one = eng::GroupDone (猎首 /
// 如履薄冰's 强敌). They add no 据点 layers.
inline constexpr U32 kG = sizeof eng::kGroupBoss / sizeof eng::kGroupBoss[0];
// 90015443 sets these six network flags at the actual kill. 90015469
// awards the floor's runes separately. The tower variants use purple 685xxxx
// lots, not a night clear. Do not alter outpost layers or the peer bitset.
inline constexpr int kHollowFloors[] = {1028400201,1028400206,1028400211,1056400201,1056400206,1056400211};
struct HollowFloors {
    bool ready{};
    U16 seen{};
    constexpr U16 Observe(U16 mask) noexcept {
        const U16 fresh = ready ? static_cast<U16>(mask & ~seen) : U16{};
        seen |= mask; ready = true;
        return fresh;
    }
};
static_assert([] {
    HollowFloors h{};
    return !h.Observe(1) && h.Observe(3) == 2 && !h.Observe(0) && !h.Observe(3) && h.Observe(63) == 60;
}(), "Tower clears: ignore pre-lit floors on entry/rejoin, pay each new floor once");
inline constexpr int kNative[6] = {8140, 8145, 8165, 8170, 8175, 8610};
inline constexpr int kMax[4] = {30, 10, 10, 10};
inline constexpr U32 kTowerMax = 7, kTowerChain[3] = {7069100, 7069300, 7069400};   // layer row = chain + layer
struct Run {
    bool live{}; U16 base[kN]{}, done[kN]{}, ok[kN]{};   // done = seen here, ok = counted
    U16 gBase[kG]{}, gDone[kG]{};                        // 群体首领: on at the start / seen here
    HollowFloors hollow{};
    int n[4]{};          // A / B / D / E layers
    U32 sinners{}, nat{~0u}, row[4]{}, towers{}, towerRow{};
    bool towerMiss{};
    std::uint64_t next{}, towerAt{};
};
inline Run run{};
inline std::atomic<bool> abi{};
inline std::atomic<bool> member{};   // a room member with a live owner: count what the owner counts (peers sets it)
inline bool On(UP man, int id) noexcept { int f = id; return Fn<bool(__fastcall*)(UP, int*)>(FlagReadRva)(man, &f); }
inline U16 Mask(UP man, const Unit& u) noexcept {   // bit i: instance i has one of the unit's flags on
    U16 m = 0;
    if (u.each) { for (int i = 0; i < u.n; ++i) if (On(man, u.flag[i])) m = static_cast<U16>(m | 1u << i); return m; }
    for (int i = 0; i < u.inst; ++i) {
        bool any = false;
        for (int k = 0; k < u.n && !any; ++k) any = On(man, u.flag[k] + i * 100000000);
        if (any) m = static_cast<U16>(m | 1u << i);
    }
    return m;
}
inline bool Scan(U16* out, U32& nat, U16* group, U16& floors) noexcept {
    const UP man = Read<UP>(imageBase + FlagManRva); if (!man) return false;
    __try {
        for (U32 u = 0; u < kN; ++u) out[u] = Mask(man, kUnits[u]);
        for (U32 g = 0; g < kG; ++g) {
            U16 m = 0; const eng::GroupBoss& x = eng::kGroupBoss[g];
            for (int i = 0; i < x.inst; ++i) if (On(man, x.flag + i * 100000000)) m = static_cast<U16>(m | 1u << i);
            group[g] = m;
        }
        nat = 0; for (int c = 0; c < 6; ++c) for (int b = 0; b < 4; ++b) if (On(man, kNative[c] + b)) nat |= 1u << (c * 4 + b);
        floors = 0;
        if (On(man, 7604)) {
            for (U32 i = 0; i < std::size(kHollowFloors); ++i)
                if (On(man, kHollowFloors[i])) floors = static_cast<U16>(floors | (1u << i));
            floors = run.hollow.Observe(floors);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Prepare() noexcept { abi = ExactGuard(FlagReadRva, FlagReadBytes, sizeof FlagReadBytes); }
// C: every row of the three chains (layers 1..10), and which of them are on
inline bool TowerRows(UP chr, U32 (&ids)[30], U8 (&has)[30]) noexcept {
    for (U32 c = 0; c < 3; ++c) for (U32 k = 0; k < 10; ++k) ids[c * 10 + k] = kTowerChain[c] + 1 + k;
    return Present(chr, ids, 30, has, nullptr);
}
inline void Off(UP chr) noexcept {
    for (U32 k = 0; k < 5; ++k) quest::Relic(k, false, 0, 0, nullptr, 0);
    for (U32& id : run.row) { if (id && chr) Remove(chr, id, "outpost_hub", true); id = 0; }
    if (run.towerRow && chr) { U32 ids[30]; U8 has[30]{}; if (TowerRows(chr, ids, has)) for (U32 j = 0; j < 30; ++j) if (has[j]) Remove(chr, ids[j], "outpost_hub", true); }
    if (run.live) Log("RELIC_OUTPOST_END|a=%d|b=%d|d=%d|e=%d|c=%u", run.n[0], run.n[1], run.n[2], run.n[3], run.towers);
    run = Run{};
}
inline void Start() noexcept {
    run = Run{}; run.live = true; run.sinners = sinner_invasion::relicKills.load();
    U32 on = 0;
    U32 gOn = 0;
    U16 floors{};
    if (abi.load() && Scan(run.base, run.nat, run.gBase, floors)) {
        for (U32 u = 0; u < kN; ++u) on += run.base[u] ? 1u : 0u;
        for (U32 g = 0; g < kG; ++g) gOn += run.gBase[g] ? 1u : 0u;
    }
    Log("RELIC_OUTPOST_START|abi=%u|units=%u|sig=%08x|already_on=%u|native=%06x|groups=%u|group_sig=%08x|groups_on=%u", unsigned(abi.load()),
        kN, kUnitsSig, on, run.nat, kG, eng::kGroupBossSig, gOn);
}
inline void Add(int which, int k, const char* why, int flag, int inst) noexcept {
    // Use A's deduplicated local / owner increments, before the relic's own 30-layer cap.
    if (which == 0 && k > 0 && eng::run.live && eng::run.e == eng::Young && Day() == 1)
        eng::run.youngOutpost += static_cast<U32>(k);
    const int before = run.n[which]; run.n[which] = std::min(kMax[which], run.n[which] + k);
    if (run.n[which] != before) Log("RELIC_OUTPOST|line=%c|%d->%d|why=%s|flag=%d|instance=%d", "ABDE"[which], before, run.n[which], why, flag, inst);
}
// one instance counted (once a run): its layers
inline void Count(U32 u, int i, const char* by) noexcept {
    if (u >= kN || i < 0 || i >= kUnits[u].inst || (run.ok[u] >> i & 1)) return;
    run.ok[u] = static_cast<U16>(run.ok[u] | 1u << i);
    const Unit& x = kUnits[u]; const int f = x.flag[x.each ? i : 0];
    switch (x.kind) {
    case Tower:
        if (run.towers < kTowerMax) { Log("RELIC_OUTPOST|line=C|%u->%u|why=%s|flag=%d|instance=%d", run.towers, run.towers + 1, by, f, i); ++run.towers; }
        return;
    case Gaol: case Sinner: Add(0, 2, by, f, i); return;
    default: break;
    }
    Add(0, 1, by, f, i);
    if (x.kind == Church) Add(1, 1, by, f, i); else if (x.kind == Camp) Add(2, 1, by, f, i); else if (x.kind == Fort) Add(3, 1, by, f, i);
}
// C: the rows of the layer, nothing else of the three chains (taking the others off first keeps the game's same-group step,
// existing row + 1 in 0x1405077A0, out of it)
inline void TowerTick(UP chr, bool want, std::uint64_t now) noexcept {
    if (now < run.towerAt) return; run.towerAt = now + 1000;
    const U32 n = std::min(run.towers, kTowerMax), wantN = want ? n : 0;
    if (!wantN && !run.towerRow) return;   // never touch chain rows Core did not put on
    U32 ids[30]; U8 has[30]{}; if (!TowerRows(chr, ids, has)) return;
    bool exact = true;
    for (U32 j = 0; j < 30; ++j) exact &= (has[j] != 0) == (wantN && j % 10 + 1 == wantN);
    if (exact) { run.towerRow = wantN; return; }
    for (U32 j = 0; j < 30; ++j) if (has[j]) Remove(chr, ids[j], "outpost_tower", true);
    for (U32 c = 0; wantN && c < 3; ++c) Apply(chr, kTowerChain[c] + wantN, "outpost_tower", true);
    if (wantN != run.towerRow) Log("RELIC_OUTPOST_ROW|line=C|layers=%u->%u", run.towerRow, wantN);
    if (wantN && !run.towerMiss) {
        U8 now3[30]{}; if (TowerRows(chr, ids, now3)) for (U32 c = 0; c < 3; ++c) if (!now3[c * 10 + wantN - 1]) {
            run.towerMiss = true; Log("RELIC_OUTPOST_TOWER_MISS|row=%u|layers=%u", kTowerChain[c] + wantN, wantN);
        }
    }
    run.towerRow = wantN;
}
inline void Tick(UP chr, U8 want, std::uint64_t now) noexcept {
    if (!run.live) return;
    if (abi.load() && now >= run.next) {
        run.next = now + 1000;
        U16 m[kN], gm[kG], floors{}; U32 nat = 0;
        if (Scan(m, nat, gm, floors)) {
            for (U32 i = 0; i < std::size(kHollowFloors); ++i)
                if ((floors >> i) & 1) eng::GroupDone(kHollowFloors[i], 0, false);
            for (U32 u = 0; u < kN; ++u) {
                const U16 fresh = static_cast<U16>(m[u] & ~run.base[u] & ~run.done[u]); if (!fresh) continue;
                run.done[u] = static_cast<U16>(run.done[u] | fresh);
                for (int i = 0; i < 10; ++i) if (fresh >> i & 1) Log("RELIC_OUTPOST_SEEN|flag=%d|kind=%u|instance=%d|member=%u", kUnits[u].flag[kUnits[u].each ? i : 0], unsigned(kUnits[u].kind), i, unsigned(member.load()));
            }
            for (U32 g = 0; g < kG; ++g) {
                const U16 fresh = static_cast<U16>(gm[g] & ~run.gBase[g] & ~run.gDone[g]); if (!fresh) continue;
                run.gDone[g] = static_cast<U16>(run.gDone[g] | fresh);
                for (int i = 0; i < 10; ++i) if (fresh >> i & 1) eng::GroupDone(eng::kGroupBoss[g].flag, i, eng::kGroupBoss[g].night != 0);
            }
            if (nat != run.nat) { Log("RELIC_OUTPOST_NATIVE|%06x->%06x|order=8140,8145,8165,8170,8175,8610", run.nat, nat); run.nat = nat; }
        }
    }
    if (!member.load())   // solo / the owner / the owner silent: what was seen here counts now
        for (U32 u = 0; u < kN; ++u) if (const U16 left = static_cast<U16>(run.done[u] & ~run.ok[u])) for (int i = 0; i < 10; ++i) if (left >> i & 1) Count(u, i, "seen");
    if (const U32 s = sinner_invasion::relicKills.load(); s != run.sinners) { const U32 d = s - run.sinners; run.sinners = s; Add(0, static_cast<int>(2 * d), "sinner", 0, -1); }
    // the equipped lines' rows
    U32 wantRow[4]{};
    for (int i = 0; i < 4; ++i) if ((want >> i & 1) && run.n[i] > 0) wantRow[i] = kOutpost[i].base + static_cast<U32>(std::min(run.n[i], kOutpost[i].n) - 1);
    U8 have[4]{}; (void)Present(chr, wantRow, 4, have, nullptr);
    for (int i = 0; i < 4; ++i) {
        if (wantRow[i] != run.row[i]) {
            if (run.row[i]) Remove(chr, run.row[i], "outpost_swap", true);
            if (wantRow[i]) Apply(chr, wantRow[i], "outpost", true);
            Log("RELIC_OUTPOST_ROW|line=%c|%u->%u|layers=%d", "ABDE"[i], run.row[i], wantRow[i], run.n[i]);
            run.row[i] = wantRow[i];
        } else if (wantRow[i] && !have[i]) Apply(chr, wantRow[i], "outpost_again", true);
    }
    TowerTick(chr, (want >> 4 & 1) != 0, now);
    for (U32 i = 0; i < 4; ++i) { const U32 top = static_cast<U32>(kMax[i]), n = static_cast<U32>(run.n[i]); quest::Relic(i, (want >> i & 1) != 0, n, n, &top, 1); }
    { const U32 top = kTowerMax, n = std::min(run.towers, kTowerMax); quest::Relic(4, (want >> 4 & 1) != 0, n, n, &top, 1); }
}
} // namespace outpost
