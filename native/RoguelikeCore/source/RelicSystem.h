#pragma once
//遗物大改实装.
// Replaces RelicDirectM0.h. Our relics live in our own file (one per save lane); Core puts their effects straight on the
// local player (0x3C7FD0, sent to peers), keeps them there (250 ms, after death / revive / day change) and takes them off
// in the hub. Native relics stay off (M0: unequip all + controller slot patch + status pages); Abyss draws the pages
// (relic_api.h). Effects come from RelicCatalog.generated.h (r21-lines.json):
//   native  - the line's own SpEffects (grade step / variant)
//   cond    - 有条件 attack: k copies -> the chain cloned with rate^k
//   axis    - sum axes: one row for the total (same kind adds); copy axes: rows per (value, copy) so the game multiplies
//   set     - 〈武器大类〉 / 三件: one axis per native weapon type
// Settlement: when an expedition ends Core rolls new relics by how far the run got (days 7592..7594, a nightlord flag
// turning on) and the run's tier (Abyss reports 深渊 / 深夜 at departure). Logs RELIC_*.
#include "relic_api.h"
#include "RelicCatalog.generated.h"
#include "tune_rank.h"
#include "RelicCustom.generated.h"   // 自制 lines (gen/build_custom.py)
#include "TreeSavedFx.generated.h"   // 天赋树 SpEffects the save keeps (scripts/tree/core_treefx.py)
#include "CopyRowWatch.generated.h"  //  c0000.hks rows a teammate's copy keeps
#include <bcrypt.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <iterator>
#include <string>
#include <unordered_map>
namespace relic_sys {
using std::int16_t; using std::int32_t; using std::uint16_t;
using namespace relic_cat;
inline constexpr int kHeroes = relic_api::kHeroes, kVessels = relic_api::kVessels, kSlots = relic_api::kSlots, kCoreSlot = relic_api::kCoreSlot;
inline constexpr int kPrice = 900;   // P: the native 情景原石 price (keep the current single-draw price)
inline constexpr U32 kMaxRelics = 10000;   // 6000 -> 10000
inline constexpr int kCoreEngines = 7;   // 核心遗物 engines (eng::E; + 如履薄冰 / 一掷千金)
inline constexpr U32 ReviveReady = 540155, ReviveTrigger = 540150, NearDeathState = 2099;
inline constexpr UP GateRva = 0x4FF046, StartCallRva = 0x6700F4, CarryRva = 0x673AF0, AddRva = 0x3C8A40, RemoveRva = 0x504E80, CreditRva = 0x209730, GdmRva = 0x3C078D0;
inline constexpr U8 GateBytes[] = {0xBA, 0x18, 0, 0, 0, 0x32, 0xDB, 0xE8, 0xFE, 0xF8, 0, 0};
inline constexpr U8 StartCallBytes[] = {0x48, 0x8B, 0xCB, 0xE8, 0xF4, 0x39, 0, 0, 0x48, 0x8B, 0xCB};
inline constexpr U8 AddBytes[] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x57, 0x48, 0x81, 0xEC, 0xE0, 0, 0, 0};
inline constexpr U8 CreditBytes[] = {0x44, 0x8B, 0x81, 0xD0, 0, 0, 0, 0x4C, 0x8B, 0xD1, 0xB9, 0xFF, 0xC9, 0x9A, 0x3B};
inline constexpr UP RelayOffset = 0xF800, RelayLimit = 0x80;
inline std::atomic<bool> gate{}, startHook{}, removeOk{}, creditOk{};
inline std::atomic<unsigned> applyLogs{}, startLogs{};
//  OpStart. Closing the tree in the roundtable reruns the game's
// relic refresh 0x670070 (controllers, then the 2102 goods / 2101 / 2105 / 2128 consumers, where Abyss's StartBeforeCarry puts the
// 出击 rows on and swaps the weapons), as a load does. It starts with 0x3D4180 (the local player only). Game thread: Tick runs it.
inline constexpr UP RefreshRva = 0x670070;
inline constexpr U8 RefreshBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9};
inline std::atomic<bool> refreshOk{}, refreshAsk{};

// ---------------------------------------------------------------- the effect list on a character (as M0)
inline bool Present(UP chr, const U32* ids, U32 n, U8* out, bool* nearDeath, bool activeOnly = false) noexcept {
    for (U32 i = 0; i < n; ++i) out[i] = 0;
    if (nearDeath) *nearDeath = false;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            // A1: any node counts (pending 2 too), else spCategory 10 rows get put on twice; near-death wants active ones
            const bool active = !(Read<U32>(node + 0x68) & 0x80000003u);
            if (activeOnly && !active) continue;
            const U32 id = Read<U32>(node + 8);
            for (U32 i = 0; i < n; ++i) if (ids[i] == id) out[i] = 1;
            if (nearDeath && active) { const UP row = Read<UP>(node); if (row && Read<std::uint16_t>(row + 0x156) == NearDeathState) *nearDeath = true; }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Has(UP chr, U32 id) noexcept { U8 o = 0; return Present(chr, &id, 1, &o, nullptr) && o; }
// diag: A1 showed up as extra copies of spCategory 10
// rows (every put-on adds a node). DupScan counts the copies of the wanted rows, the once-lines and every row in the relic band
// (HKS payloads too) on the local player and logs RELIC_DUP|id:copies/active,... whenever that list changes (none = single again).
inline void DupScan(UP chr, const U32* ids, U32 n, const U32* once, U32 onceN) noexcept {
    static char last[1024]; static unsigned lines = 0;
    U32 id[256]; std::uint16_t cnt[256], act[256]; U32 k = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            const U32 x = Read<U32>(node + 8);
            bool watch = (x >= 89790000u && x < 89800000u) || x == 89779904u || x == 89779912u;
            for (U32 i = 0; i < n && !watch; ++i) watch = ids[i] == x;
            for (U32 i = 0; i < onceN && !watch; ++i) watch = once[i] == x;
            if (!watch) continue;
            U32 j = 0; while (j < k && id[j] != x) ++j;
            if (j == k) { if (k == 256) continue; id[k] = x; cnt[k] = act[k] = 0; ++k; }
            ++cnt[j]; if (!(Read<U32>(node + 0x68) & 0x80000003u)) ++act[j];
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    char buf[1024]{}; int len = 0; U32 dups = 0;
    for (U32 j = 0; j < k; ++j) {
        if (cnt[j] < 2) continue;
        ++dups;
        if (len < 900) { const int c = _snprintf_s(buf + len, sizeof buf - len, _TRUNCATE, "%s%u:%u/%u", dups > 1 ? "," : "", id[j], unsigned(cnt[j]), unsigned(act[j])); if (c > 0) len += c; }
    }
    if (!strcmp(buf, last)) return;
    strcpy_s(last, buf);
    if (lines++ < 300) Log("RELIC_DUP|rows=%u|dup=%u|%s", k, dups, dups ? buf : "none");
}
// diag: the ids Core puts on (RELIC_WANT only had the count), 80 a line
inline void IdList(bool once, const U32* ids, U32 n) noexcept {
    for (U32 at = 0; at < n; at += 80) {
        char buf[1024]{}; int len = 0;
        for (U32 i = at; i < n && i < at + 80; ++i) { const int c = _snprintf_s(buf + len, sizeof buf - len, _TRUNCATE, "%s%u", i > at ? "," : "", ids[i]); if (c > 0) len += c; }
        if (once) Log("RELIC_WANT_ONCE|from=%u|n=%u|%s", at, n, buf); else Log("RELIC_WANT_IDS|from=%u|n=%u|%s", at, n, buf);
    }
}
//  队友副本对齐 (a teammate's status page showed 9059 attack and the same effect five times). The game sends a synced row's add to the room, never its removal, so every row Core takes off the local
// (tier swaps of 核心遗物 / 据点 / 塔, trigger cooldowns, 泡泡盾 layers, 圣杯瓶 buffs, stuck re-adds, unequipped relics) stayed
// on the teammates' copies, and each re-add put one more node there. Every id Core puts on or takes off the local player is
// kept here; RelicPeers.inc (Rows) sends how many nodes of each this player has, and the others take the extra ones off their
// copy. Ids the player has had none of for RetainMs drop out (the list stays small over a long session).
namespace rowsync {
inline constexpr U32 kMax = 400;
inline constexpr ULONGLONG RetainMs = 120000;
inline SRWLOCK lock = SRWLOCK_INIT;
inline U32 ids[kMax]{};
inline ULONGLONG lastOn[kMax]{};   // last time the player had a node of it (or when it came into the list)
inline U8 put[kMax]{};             // 1: Core's own (a copy that has none gets one); 0: copy_row_watch, extra nodes come off only
inline U32 n{};
inline void Add(U32 id, bool core, ULONGLONG now) noexcept {   // under lock
    U32 i = 0; while (i < n && ids[i] != id) ++i;
    if (i == n) {
        if (n < kMax) ++n;
        else { i = 0; for (U32 k = 1; k < n; ++k) if (lastOn[k] < lastOn[i]) i = k; }   // full: the one gone longest
        ids[i] = id; put[i] = 0;
    }
    lastOn[i] = now; if (core) put[i] = 1;
}
inline void Touch(UP chr, U32 id) noexcept {
    if (!id || !chr || chr != LocalPlayer()) return;
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&lock); Add(id, true, now); ReleaseSRWLockExclusive(&lock);
}
inline void TouchAll(UP chr, const U32* id, U32 count) noexcept { for (U32 i = 0; i < count; ++i) Touch(chr, id[i]); }   // what Core wants on
} // namespace rowsync
//Core puts the relic rows on 3 s after landing, again after a death,
// and swaps 登峰造极's row on a level-up (Remove + Apply). A row that raises max HP leaves the current HP where it was, so a
// full bar became short. Every frame (Tick): the max went up, the HP did not move, the bar was full the frame before and Core
// put on / took off a row in the last 4 s -> HP = the new max. Nothing else (damage, heals, HKS rows like 89798200) is touched.
namespace hpfill {
inline std::atomic<std::uint64_t> putAt{};   // GetTickCount64 of Core's last Apply / Remove
struct Seen { UP chr{}; int hp{-1}, mx{-1}; };
inline Seen last{};
// the last batch of missing wanted rows Core put on this actor (sortie, respawn, a new day, the roundtable); game thread only.
inline UP batchChr{}; inline std::uint64_t batchAt{};
inline unsigned logs = 0;
inline constexpr std::uint64_t kWindowMs = 4000;
inline void Note() noexcept { putAt.store(GetTickCount64(), std::memory_order_relaxed); }
inline void Batch(UP chr) noexcept { batchChr = chr; batchAt = GetTickCount64(); }
constexpr bool Want(int wasHp, int wasMax, int hp, int mx, std::uint64_t now, std::uint64_t at, bool batch = false) noexcept {
    // after a respawn too, and the max can follow the batch by up to 3 s there (848/1200 at 2812 ms), so it holds for the window.
    const bool sameOrTick = hp == wasHp || (batch && hp > wasHp && hp < mx);
    return hp > 0 && wasMax > 0 && mx > wasMax && sameOrTick && wasHp == wasMax && at && now >= at && now - at <= kWindowMs;
}
static_assert(Want(500, 500, 500, 600, 2000, 1000) && !Want(499, 500, 499, 600, 2000, 1000) && !Want(500, 500, 450, 600, 2000, 1000) &&
              !Want(500, 500, 500, 500, 2000, 1000) && !Want(500, 500, 500, 600, 6000, 1000) && !Want(500, 500, 500, 600, 2000, 0) &&
              Want(840, 840, 848, 1200, 3812, 1000, true) && !Want(840, 840, 848, 1200, 3812, 1000) && !Want(800, 840, 848, 1200, 3812, 1000, true), "hp fill rule");
inline void Frame(UP chr, std::uint64_t now) noexcept {
    UP h = 0; int hp = -1, mx = -1;
    __try { h = chr ? Read<UP>(Read<UP>(chr + 0x1B8)) : 0; if (h && Read<UP>(h + 8) == chr) { hp = Read<int>(h + 0x140, -1); mx = Read<int>(h + 0x144, -1); } }
    __except (EXCEPTION_EXECUTE_HANDLER) { h = 0; }
    if (!h || hp < 0 || mx <= 0) { last = {}; return; }
    const Seen was = last; last = {chr, hp, mx};
    const std::uint64_t at = putAt.load(std::memory_order_relaxed);
    // distinguish a short first sample after loading from a later increase during a restat.
    static unsigned seenLogs = 0;
    if (seenLogs < 64 && (was.chr != chr || was.mx != mx)) {
        ++seenLogs;
        Log("RELIC_HP_SEEN|new=%u|was=%d/%d|hp=%d/%d|ref=%d|since_put=%llu",
            unsigned(was.chr != chr), was.hp, was.mx, hp, mx, Read<int>(h + 0x178, -1), at && now >= at ? now - at : ~0ull);
    }
    if (was.chr != chr) return;
    const bool batch = batchChr == chr && batchAt && now >= batchAt && now - batchAt <= kWindowMs;
    if (!Want(was.hp, was.mx, hp, mx, now, at, batch)) return;
    bool ok = false;
    __try { *reinterpret_cast<int*>(h + 0x140) = mx; ok = *reinterpret_cast<int*>(h + 0x140) == mx; } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    if (ok) last.hp = mx;
    if (logs < 200) { ++logs; Log("RELIC_HP_FILL|hp=%d|max_before=%d|max=%d|since_put=%llu|ok=%d", hp, was.mx, mx, now - at, ok ? 1 : 0); }
}
}  // namespace hpfill
inline void Apply(UP chr, U32 id, const char* why, bool quiet = false) noexcept {
    rowsync::Touch(chr, id); hpfill::Note();
    __try { Fn<void(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(chr), static_cast<int>(id), false); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_APPLY_EXCEPTION|id=%u|why=%s", id, why); return; }
    if (!quiet && applyLogs.fetch_add(1) < 800) Log("RELIC_APPLY|id=%u|why=%s|now=%u", id, why, unsigned(Has(chr, id)));
}
inline void Remove(UP chr, U32 id, const char* why, bool quiet = false) noexcept {
    rowsync::Touch(chr, id); hpfill::Note();
    if (!removeOk.load()) return;
    // A1: the game's remove takes the first node with the id only; take every copy
    __try { const UP m = Read<UP>(chr + 0x190); if (m) for (int k = 0; k < 16 && Has(chr, id); ++k) Fn<bool(__fastcall*)(void*, int)>(RemoveRva)(reinterpret_cast<void*>(m), static_cast<int>(id)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_REMOVE_EXCEPTION|id=%u|why=%s", id, why); return; }
    if (!quiet && applyLogs.fetch_add(1) < 800) Log("RELIC_REMOVE|id=%u|why=%s|now=%u", id, why, unsigned(Has(chr, id)));
}
//  (天赋树 潜在能力 = stateInfo 2122): an enemy's drops are rolled by the machine that owns it (the host), once
// per player, from that player's character there: 0x14056ACF0 takes weaponTypeDiscovery (+0x3E4) of the first node with
// stateInfo 2122 (0x1405072D0, active or not), else the hero's HeroParam default, and the ItemTable pick 0xE79680 keeps only
// rows of that type. Abyss puts the tree's 出击 rows on with the controller's local add 0x3C8A40, which never reaches the
// room, and Present() then counts them as on: a teammate's pick never reached the host's copy of them. At sortie these rows
// go on again through Apply (0x3C7FD0, sent). No refresh runs inside a run, and a death strip comes back as "missing" (sent).
inline constexpr std::uint16_t RoomState = 2122;
inline U32 RoomRows(UP chr, const U32* ids, U32 n, U32* out, U32 max) noexcept {
    U32 k = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return 0;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            const UP row = Read<UP>(node); if (!row) continue;
            const U32 id = Read<U32>(node + 8);
            if (Read<std::uint16_t>(row + 0x156) != RoomState && !school_odds::IsSchoolEffect(id)) continue;
            bool want = false, seen = false;
            for (U32 i = 0; i < n; ++i) want |= ids[i] == id;
            for (U32 i = 0; i < k; ++i) seen |= out[i] == id;
            if (want && !seen && k < max) out[k++] = id;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return k;
}
inline int Hp(UP chr) noexcept { const UP h = Read<UP>(Read<UP>(chr + 0x1B8)); return h ? Read<int>(h + 0x140, -1) : -1; }
inline bool Live(UP chr) noexcept {
    const UP h = Read<UP>(Read<UP>(chr + 0x1B8)); if (!h || Read<UP>(h + 8) != chr) return false;
    const int hp = Read<int>(h + 0x140, -1), mx = Read<int>(h + 0x144, -1); return hp > 0 && mx > 0 && hp <= mx;
}
inline int Flag(const abyss_flag_abi::Snapshot& s, U32 f) noexcept { return abyss_flag_abi::Bit(s, f); }
inline int Day() noexcept {
    abyss_flag_abi::Snapshot s{}; if (!abyss_core_flags::SnapshotNow(s)) return -1;
    if (Flag(s, 7594) == 1) return 3; if (Flag(s, 7593) == 1) return 2; if (Flag(s, 7592) == 1) return 1; return 0;
}
// nightlord flags (ItemLot 46000 uses the same ones), previously nightlordLines order
inline constexpr U32 NightlordFlags[10] = {9070, 9071, 9072, 9073, 9074, 9075, 9076, 9080, 9081, 9082};
inline U32 NightlordMask() noexcept;   // after RelicOutpost.inc: 9070.. are outside the 7000–7999 snapshot
// ItemTable 45000's rows, one flag each (9090..9099): logged with the nightlord flags to learn whether they name the run's lord
inline constexpr U32 TableFlags[10] = {9090, 9091, 9092, 9093, 9094, 9095, 9096, 9097, 9098, 9099};
inline U32 TableMask() noexcept;
inline UP PlayerData() noexcept { const UP g = Read<UP>(imageBase + GdmRva); return g ? Read<UP>(g + 8) : 0; }
inline int Murk() noexcept { const UP pg = PlayerData(); return pg ? Read<int>(pg + 0xD0, -1) : -1; }
inline bool Spend(int amount, UP pg = PlayerData(), int* debit = nullptr) noexcept {
    if (amount <= 0) return true;
    if (!creditOk.load()) return false;
    if (!pg) return false;
    const int have = Read<int>(pg + 0xD0, -1); if (have < amount) return false;
    int delta = 0;
    __try { delta = Fn<int(__fastcall*)(UP, int)>(CreditRva)(pg, -amount); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    // 0x209788 returns the signed change from this call, even when clamped.
    if (debit) {
        *debit = delta < 0 && delta >= -amount ? -delta : 0;
        return *debit == amount;
    }
    return Read<int>(pg + 0xD0, -1) == have - amount;
}
// 为王之证: PlayerGameData +0x5C, changed by the game's own 0x140209970 (the shop's costType 5 path, 0x1407EDC30)
inline constexpr UP SigilRva = 0x209970;
inline constexpr U8 SigilBytes[] = {0x44, 0x8B, 0x41, 0x5C, 0x4C, 0x8B, 0xD1, 0xB9, 0xFF, 0xC9, 0x9A, 0x3B, 0x41, 0x8D, 0x04, 0x10};
inline std::atomic<bool> sigilOk{};
inline int Sigils() noexcept { const UP pg = PlayerData(); return pg ? Read<int>(pg + 0x5C, -1) : -1; }
inline bool SpendSigils(int n) noexcept {
    if (n <= 0 || !sigilOk.load()) return false;
    const UP pg = PlayerData(); if (!pg) return false;
    const int have = Read<int>(pg + 0x5C, -1); if (have < n) return false;
    __try { Fn<int(__fastcall*)(UP, int)>(SigilRva)(pg, -n); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return Read<int>(pg + 0x5C, -1) == have - n;
}
inline bool Gain(int amount, UP pg = PlayerData(), bool exact = false) noexcept {
    if (amount <= 0 || !creditOk.load()) return amount == 0;
    if (!pg) return false;
    __try {
        const int delta = Fn<int(__fastcall*)(UP, int)>(CreditRva)(pg, amount);
        return !exact || delta == amount;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// native hero byte is 1-based (heroType: 1 追踪者 .. 4 女爵, 5 无赖 (RaiderHitRock) .. 10 送葬者); ours 0..9 in that order
inline int Hero() noexcept { const UP pg = PlayerData(); const int h = pg ? Read<U8>(pg + 0xC7, 0) : 0; return h >= 1 && h <= kHeroes ? h - 1 : -1; }

// ---------------------------------------------------------------- random
struct Rng {
    std::uint64_t s{};
    void Seed() noexcept { if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&s), sizeof s, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !s) s = GetTickCount64() * 0x9E3779B97F4A7C15ull + 1; }
    U32 Next() noexcept { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return static_cast<U32>(s >> 16); }
    int operator()(int n) noexcept { return n > 0 ? static_cast<int>(Next() % static_cast<U32>(n)) : 0; }
};
inline Rng rng{};

// ---------------------------------------------------------------- store
using relic_api::Rec;
// ( 自制 → 记下原因): why a relic became 自制 and when, kept per relic in the file
// ('x' uid why unix-time; older Cores skip the line and drop it when they save) and listed at each start in
// EldenNR-RelicSeal-<lane>.log next to Core, which diag ZIPs take. 1 its file line's signature is missing or wrong; 2 an
// older Core (no signatures) saved the file and the line matches nothing in the ledger; 3 its record changed in memory;
// 4 EldenNR-RelicMaker.exe (the inbox)
enum MadeWhy : std::uint8_t { MadeSig = 1, MadeOldCore = 2, MadeMemory = 3, MadeMaker = 4 };
struct MadeNote { std::uint8_t why; std::int64_t at; };
struct Store {
    bool loaded{}, dirty{}, fromBak{};
    wchar_t path[1024]{};
    std::vector<Rec> relics;
    U32 nextUid{1}, nextGot{1}, seq{1};
    U8 unlocked{1}, misses{}, gift{}, oldSale{};
    U8 active[kHeroes]{};
    U32 equip[kHeroes][kVessels][kSlots]{};
    U32 drawSeq{}, drawN{}, draw[10]{};
    U32 settleSeq{}, settleN{}, settle[32]{};
    U8 runMode{}, runLevel{};
    std::vector<Rec> hist;   // 抽取记录: copies as drawn, newest first (selling one keeps its line here)
    int oldMurk{}; U32 oldSold{}; U8 oldNotice{};   // the one-time 旧遗物 sale and whether its notice is still due
    std::vector<U32> worn;   // relic / tree rows Core has put on this character (they stay in the game's save; see Hub)
    std::uint64_t salt{};                             // the file's signing salt ('k')
    std::unordered_map<U32, std::uint64_t> seal;      // uid -> content hash of each relic Core vouches for (seal::Mem)
    std::unordered_map<U32, MadeNote> madeWhy;        // uid -> why / when it became 自制 (the first reason stays)
    std::unordered_map<U32, U8> recast;               // 重铸: uid -> the lines it may still change (bit per line; 'g')
    bool recastSeen{};                                // the file had its 'g' line (else Load looks for them)
};
inline constexpr size_t kHistMax = 60;
inline Store store{};
#if __has_include("CoopTestBuild.h")
#include "CoopTestBuild.h"
#endif
// 品阶 open for draws / upgrades / settlement. 联机 (CoopTestBuild.h): all six, without writing it to the save.
#if defined(ELDENNR_COOP_TEST_BUILD) && ELDENNR_COOP_TEST_BUILD
inline int Unlocked() noexcept { return 6; }
#else
inline int Unlocked() noexcept { return store.unlocked; }
#endif
inline SRWLOCK storeLock = SRWLOCK_INIT;
struct Exclusive { Exclusive() { AcquireSRWLockExclusive(&storeLock); } ~Exclusive() { ReleaseSRWLockExclusive(&storeLock); } };
struct Shared { Shared() { AcquireSRWLockShared(&storeLock); } ~Shared() { ReleaseSRWLockShared(&storeLock); } };

inline int LineIndex(const char* fid) noexcept { for (U32 i = 0; i < kLines; ++i) if (!strcmp(kLine[i].fid, fid)) return static_cast<int>(i); return -1; }
inline Rec* Find(U32 uid) noexcept { if (!uid) return nullptr; for (auto& r : store.relics) if (r.uid == uid) return &r; return nullptr; }
inline bool Equipped(U32 uid) noexcept {
    for (auto& h : store.equip) for (auto& v : h) for (U32 u : v) if (u == uid) return true;
    return false;
}
// legality: slot, grades, budgets, variant; the relic's colour = its 特色's (numbers have no colour)
//the first rule it breaks (relic_api::Why); Legal = none
inline U8 LineWhy(int line, int slot, int grade, int var) noexcept {
    using namespace relic_api;
    if (line <= -2) return WhyCustom;
    if (line < 0 || line >= static_cast<int>(kLines)) return WhyMissing;
    const Line& L = kLine[line];
    if (!((L.slots >> slot) & 1)) return WhySlot;
    if (!((L.grades >> (grade - 1)) & 1)) return WhyGrade;
    return var >= 0 && var < L.nvar ? WhyOk : WhyData;
}
inline U8 WhyNot(const Rec& r) noexcept {
    using namespace relic_api;
    if (r.core) {
        if (r.engine >= kCoreEngines || r.grade > 3) return WhyData;   // grade 0 = the blank one (no 调律)
        std::uint64_t seen = 0;   // 42 调律 (one bit each; 64 room)
        static_assert(kTunes <= 64);
        for (int i = 0; i < 3; ++i) {
            if (i >= r.grade) { if (r.tune[i] >= 0) return WhyTune; continue; }
            if (r.tune[i] < 0 || r.tune[i] >= static_cast<int>(kTunes)) return WhyTune;
            if (kTune[r.tune[i]].engine != r.engine || (seen >> r.tune[i] & 1)) return WhyTune;
            seen |= std::uint64_t{1} << r.tune[i];
            if (!tune_rank::Legal(r.tune[i], r.step[i], kTune[r.tune[i]].steps)) return WhyTune;
        }
        return WhyOk;
    }
    if (r.grade < 1 || r.grade > 6 || r.colour > 3) return WhyData;
    for (int i = 0; i < 3; ++i) if (const U8 w = LineWhy(r.line[i], i ? 1 : 0, r.grade, r.var[i])) return w;
    if (r.line[1] == r.line[2] || r.line[0] == r.line[1] || r.line[0] == r.line[2]) return WhySame;
    const Line &f = kLine[r.line[0]], &a = kLine[r.line[1]], &b = kLine[r.line[2]];
    if (a.budget && b.budget) return WhyAttack;   // one attack number at most; the 特色 doesn't count
    if (f.colour != r.colour) return WhyColour;
    return WhyOk;
}
inline bool Legal(const Rec& r) noexcept { return WhyNot(r) == relic_api::WhyOk; }
inline void Check(Rec& r) noexcept {   // 非常规 and why
    const U8 w = WhyNot(r);
    r.flags = static_cast<U8>(w ? r.flags | relic_api::FlagBad : r.flags & ~relic_api::FlagBad); r.pad = w;
}
//---- 签名. A player's live editor
// (实时遗物修改器-) rewrote equipped relics in memory, cleared FlagMade and called Core's own Legal and Save, so
// Core wrote them with its mark. What Core makes is sealed now:
//   memory - each relic Core vouches for keeps its content hash (key drawn per process) apart from the record; Audit() (every
//            second, before each save and each request) turns one whose content no longer matches into 自制 for good;
//   file   - version 3: a 'k' salt line, and on every marked line a keyed signature of its fields (flags aside); a marked line
//            without its signature loads as 自制;
//   ledger - %LOCALAPPDATA%\EldenNR\RelicSeal\<path hash>.bin keeps the salt and every signature the file has had, so a file
//            that comes back unsigned (an older Core saved it, a backup from before, the signatures stripped) keeps the relics
//            that match one and turns the rest into 自制.
// A version 2 file with no ledger is taken as it is (this Core's first start on it: what was edited before can't be told
// apart) and signed at its next save. All of it lives on the player's machine: it stops tools that edit the records, not
// someone who digs the keys out of this DLL.
namespace seal {
using U64 = std::uint64_t;
inline U64 Rotl(U64 x, int b) noexcept { return (x << b) | (x >> (64 - b)); }
inline U64 Sip(U64 k0, U64 k1, const void* p, size_t n) noexcept {   // SipHash-2-4
    U64 v0 = 0x736f6d6570736575ull ^ k0, v1 = 0x646f72616e646f6dull ^ k1, v2 = 0x6c7967656e657261ull ^ k0, v3 = 0x7465646279746573ull ^ k1;
    auto round = [&] {
        v0 += v1; v1 = Rotl(v1, 13); v1 ^= v0; v0 = Rotl(v0, 32); v2 += v3; v3 = Rotl(v3, 16); v3 ^= v2;
        v0 += v3; v3 = Rotl(v3, 21); v3 ^= v0; v2 += v1; v1 = Rotl(v1, 17); v1 ^= v2; v2 = Rotl(v2, 32);
    };
    const U8* b = static_cast<const U8*>(p); const size_t whole = n - n % 8;
    for (size_t i = 0; i < whole; i += 8) { U64 m; memcpy(&m, b + i, 8); v3 ^= m; round(); round(); v0 ^= m; }
    U64 last = static_cast<U64>(n & 0xff) << 56;
    for (size_t i = 0; i < n % 8; ++i) last |= static_cast<U64>(b[whole + i]) << (8 * i);
    v3 ^= last; round(); round(); v0 ^= last; v2 ^= 0xff; round(); round(); round(); round();
    return v0 ^ v1 ^ v2 ^ v3;
}
inline U64 Random() noexcept {
    U64 v = 0;
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&v), sizeof v, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !v) {
        LARGE_INTEGER q{}; QueryPerformanceCounter(&q); v = Sip(static_cast<U64>(q.QuadPart), GetTickCount64(), &q, sizeof q) | 1;
    }
    return v;
}
inline U64 memKey[2]{};   // under storeLock, like every caller
inline U64 Mem(const Rec& r) noexcept {   // the content: flags (收藏 / 新 / the marks) and pad (Why) aside
    if (!memKey[0]) { memKey[1] = Random(); memKey[0] = Random(); }
    Rec c = r; c.flags = 0; c.pad = 0;
    return Sip(memKey[0], memKey[1], &c, sizeof c);
}
// a line's fields as the file has them (kind, uid, colour / engine, grade, got, the three tokens), flags aside
inline U64 File(U64 salt, char k, unsigned uid, unsigned a, unsigned g, unsigned got, const char* t0, const char* t1, const char* t2) noexcept {
    char m[512]; const int n = _snprintf_s(m, _TRUNCATE, "%c %u %u %u %u %s %s %s", k, uid, a, g, got, t0, t1, t2);
    const U64 k0 = Rotl(0x8f3a61c2d95e07b4ull, 11) ^ salt, k1 = (0x2b7d19e4a6c3f580ull * 0x9e3779b97f4a7c15ull) ^ Rotl(salt, 29);
    return n > 0 ? Sip(k0, k1, m, static_cast<size_t>(n)) : 0;
}
struct Ledger { U64 salt{}; std::vector<U32> sigs; };   // sigs: low 32 bits, sorted
inline Ledger ledger{};
inline bool LedgerPath(wchar_t (&out)[700], const wchar_t* file, bool make) noexcept {
    wchar_t app[MAX_PATH]{}; if (!GetEnvironmentVariableW(L"LOCALAPPDATA", app, MAX_PATH)) return false;
    U64 h = 1469598103934665603ull;
    for (const wchar_t* p = file; *p; ++p) {
        const wchar_t c = (*p >= L'A' && *p <= L'Z') ? static_cast<wchar_t>(*p + 32) : *p;
        h = (h ^ static_cast<U8>(c)) * 1099511628211ull; h = (h ^ static_cast<U8>(c >> 8)) * 1099511628211ull;
    }
    if (make) {
        swprintf_s(out, L"%s\\EldenNR", app); CreateDirectoryW(out, nullptr);
        swprintf_s(out, L"%s\\EldenNR\\RelicSeal", app); CreateDirectoryW(out, nullptr);
    }
    return swprintf_s(out, L"%s\\EldenNR\\RelicSeal\\%016llx.bin", app, h) > 0;
}
inline void LedgerRead(const wchar_t* file) noexcept {   // "ENRSEAL1", salt, then the signatures
    ledger = Ledger{};
    wchar_t lp[700]; if (!LedgerPath(lp, file, false)) return;
    HANDLE h = CreateFileW(lp, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER sz{}; GetFileSizeEx(h, &sz);
    if (sz.QuadPart >= 16 && sz.QuadPart < (16ll << 20) && (sz.QuadPart - 16) % 4 == 0) {
        std::vector<U8> b(static_cast<size_t>(sz.QuadPart)); DWORD n = 0;
        if (ReadFile(h, b.data(), static_cast<DWORD>(b.size()), &n, nullptr) && n == b.size() && !memcmp(b.data(), "ENRSEAL1", 8)) {
            memcpy(&ledger.salt, b.data() + 8, 8);
            ledger.sigs.resize((b.size() - 16) / 4); memcpy(ledger.sigs.data(), b.data() + 16, ledger.sigs.size() * 4);
            std::sort(ledger.sigs.begin(), ledger.sigs.end());
        }
    }
    CloseHandle(h);
}
inline bool Known(U64 sig) noexcept { return std::binary_search(ledger.sigs.begin(), ledger.sigs.end(), static_cast<U32>(sig)); }
inline void LedgerAdd(const wchar_t* file, U64 salt, std::vector<U32>& add) noexcept {   // after a save: its signatures join
    const bool fresh = ledger.salt != salt;
    std::sort(add.begin(), add.end());
    std::vector<U32> all; all.reserve((fresh ? 0 : ledger.sigs.size()) + add.size());
    if (fresh) all.assign(add.begin(), add.end());
    else std::set_union(ledger.sigs.begin(), ledger.sigs.end(), add.begin(), add.end(), std::back_inserter(all));
    all.erase(std::unique(all.begin(), all.end()), all.end());
    if (!fresh && all.size() == ledger.sigs.size()) return;   // nothing new
    wchar_t lp[700], tmp[720]; if (!LedgerPath(lp, file, true)) return;
    swprintf_s(tmp, L"%s.tmp", lp);
    std::string b("ENRSEAL1", 8); b.append(reinterpret_cast<const char*>(&salt), 8); b.append(reinterpret_cast<const char*>(all.data()), all.size() * 4);
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log("RELIC_SEAL_LEDGER_FAILED|open|err=%lu", GetLastError()); return; }
    DWORD n = 0; const bool ok = WriteFile(h, b.data(), static_cast<DWORD>(b.size()), &n, nullptr) && n == b.size(); CloseHandle(h);
    if (!ok || !MoveFileExW(tmp, lp, MOVEFILE_REPLACE_EXISTING)) { Log("RELIC_SEAL_LEDGER_FAILED|write|err=%lu", GetLastError()); DeleteFileW(tmp); return; }
    ledger.salt = salt; ledger.sigs.swap(all);
}
}  // namespace seal
// a relic turned 自制 here: why and when (under storeLock; the seal log is rewritten on the next tick)
struct SealStats { U32 v, ok, broken, trusted, byLedger, ledger; std::int64_t at; };   // this start's file check
inline SealStats sealStats{};
inline bool sealLogDue = false;
inline void NoteMade(U32 uid, std::uint8_t why) noexcept {
    if (!uid) return;
    store.madeWhy.emplace(uid, MadeNote{why, static_cast<std::int64_t>(_time64(nullptr))});
    sealLogDue = true;
}
// a relic Core vouches for whose content changed behind its back -> 自制 (under storeLock). slice: the per-second tick goes
// round the store this many at a time (a 6000-relic store whole is ~0.5 ms on the game thread); saves and requests check all.
inline size_t auditCursor = 0;
inline U32 Audit(const char* where, size_t slice = 0) noexcept {
    U32 n = 0;
    const size_t total = store.relics.size(), count = slice && slice < total ? slice : total;
    for (size_t i = 0; i < count; ++i) {
        auto& r = store.relics[(auditCursor + i) % total];
        if (r.flags & relic_api::FlagMade) continue;
        const auto it = store.seal.find(r.uid);
        if (it != store.seal.end() && it->second == seal::Mem(r)) continue;
        r.flags |= relic_api::FlagMade; Check(r); store.seal.erase(r.uid); NoteMade(r.uid, MadeMemory);
        if (++n <= 20) Log("RELIC_SEAL_BROKEN|uid=%u|core=%u|grade=%u|where=%s", r.uid, unsigned(r.core), unsigned(r.grade), where);
    }
    auditCursor = total ? (auditCursor + count) % total : 0;
    if (n) { store.dirty = true; ++store.seq; Log("RELIC_SEAL_AUDIT|broken=%u|where=%s", n, where); }
    return n;
}
// ---- 排除: the entries one 抽取 leaves out (relic_api kBan*), a bit per variant of each catalog line
struct Ban { std::uint16_t var[kLines]; int n; int used[5]; };   // used: entries per pool (BanPool)
inline U32 VarMask(U32 line) noexcept { return (1u << kLine[line].nvar) - 1; }
inline bool Banned(const Ban* ban, U32 line) noexcept { return ban && ban->var[line] && (ban->var[line] & VarMask(line)) == VarMask(line); }
// the pool a line is drawn from: its colour's 特色 (0..3), the numbers (4)
inline int BanPool(const Line& L) noexcept { return L.slot == 0 && L.colour < 4 ? L.colour : 4; }
// OpDraw's uid[0..n) -> ban; false: refused (too many, twice, not in the pool, or a pool over kBanPct %)
inline bool ReadBan(const relic_api::Req* q, Ban& ban) noexcept {
    ban = Ban{};
    if (q->n > static_cast<U32>(relic_api::kBanMax)) return false;
    int size[5]{}; int* used = ban.used;
    for (U32 i = 0; i < kLines; ++i) if (kLine[i].impl == 1) size[BanPool(kLine[i])] += kLine[i].nvar;
    for (U32 k = 0; k < q->n; ++k) {
        const U32 line = q->uid[k] & 0xffffu, var = q->uid[k] >> 16;
        if (line >= kLines || kLine[line].impl != 1 || var >= kLine[line].nvar || ((ban.var[line] >> var) & 1)) return false;
        ban.var[line] = static_cast<std::uint16_t>(ban.var[line] | 1u << var); ++ban.n;
        const int p = BanPool(kLine[line]);
        if (++used[p] > relic_api::BanCap(size[p])) return false;
    }
    return true;
}
// what a 抽取 pays for: a 定向 colour counts its own 特色 and the numbers; 任意 counts all.
// Every entry still stays out (another colour's 特色 can come as a number's partner).
inline int BanPaid(const Ban& ban, int colour) noexcept { return colour >= 0 && colour < 4 ? ban.used[colour] + ban.used[4] : ban.n; }
inline U8 RollVar(int line, const Ban* ban) noexcept {   // one of the variants not left out
    const int nv = kLine[line].nvar; const U32 off = ban ? ban->var[line] : 0u;
    int left = 0; for (int v = 0; v < nv; ++v) if (!((off >> v) & 1)) ++left;
    if (!left) return static_cast<U8>(rng(nv));
    int k = static_cast<int>(rng(left));
    for (int v = 0; v < nv; ++v) if (!((off >> v) & 1) && !k--) return static_cast<U8>(v);
    return 0;
}
// ---- generation: a legal relic of this grade (colour / 方向 fixed when >= 0)
// notBudget: a bit per budget already taken (1 常驻 attack, 2 有条件 attack); ban: 抽取's 排除 (nullptr: none)
inline bool Pick(int slot, int grade, int colour, int dir, int notLine, int notBudget, int& out, const Ban* ban = nullptr) noexcept {
    int cand[160]; int n = 0;
    for (U32 i = 0; i < kLines && n < 160; ++i) {
        const Line& L = kLine[i];
        if (L.impl != 1 || L.slot != slot || !((L.grades >> (grade - 1)) & 1)) continue;   // 2 = works, not rolled
        if (Banned(ban, i)) continue;
        if (colour >= 0 && L.colour != colour) continue;
        if (dir >= 0 && L.dir != dir) continue;
        if (static_cast<int>(i) == notLine || (L.budget && ((notBudget >> L.budget) & 1))) continue;
        cand[n++] = static_cast<int>(i);
    }
    if (!n) return false;
    out = cand[rng(n)]; return true;
}
// an attack number's partner, half the time a
// non-attack number, half a 特色 that is legal as a number (slots bit 1, no budget; build_catalog PAIR_OFF keeps the rest out)
inline bool PickPartner(int grade, int f, int attack, int& out, const Ban* ban = nullptr) noexcept {
    int cand[160]; int n = 0; const bool feat = rng(2) != 0;
    for (U32 i = 0; i < kLines && n < 160; ++i) {
        const Line& L = kLine[i];
        if (L.impl != 1 || L.budget || !((L.grades >> (grade - 1)) & 1) || Banned(ban, i)) continue;
        if (static_cast<int>(i) == f || static_cast<int>(i) == attack) continue;
        if (feat ? !(L.slot == 0 && ((L.slots >> 1) & 1)) : L.slot != 1) continue;
        cand[n++] = static_cast<int>(i);
    }
    if (!n) return Pick(1, grade, -1, -1, attack, 1 << 1 | 1 << 2, out, ban);
    out = cand[rng(n)]; return true;
}
inline bool Roll(Rec& r, int grade, int colour, int dir, const Ban* ban = nullptr) noexcept {
    r = Rec{}; for (int i = 0; i < 3; ++i) { r.line[i] = -1; r.tune[i] = -1; }
    r.grade = static_cast<U8>(grade);
    if (colour < 0) colour = static_cast<int>(rng(4));   // the four colours alike, however many 特色 each has
    int f = -1; if (!Pick(0, grade, colour, -1, -1, 0, f, ban) && !Pick(0, grade, -1, -1, -1, 0, f, ban)) return false;
    r.line[0] = static_cast<int16_t>(f); r.colour = kLine[f].colour;
    int a = -1; // the first number: the 方向 when chosen (any number if it has none left)
    if (!(dir >= 0 && Pick(1, grade, -1, dir, -1, 0, a, ban)) && !Pick(1, grade, -1, -1, -1, 0, a, ban)) return false;
    int b = -1;
    if (kLine[a].budget) { if (!PickPartner(grade, f, a, b, ban)) return false; }
    else {
        if (!Pick(1, grade, -1, -1, a, 0, b, ban)) return false;
        // the second came out an attack -> it goes first and the first number is re-drawn as its partner (not the 方向's)
        if (kLine[b].budget && dir < 0) { a = b; if (!PickPartner(grade, f, a, b, ban)) return false; }
    }
    r.line[1] = static_cast<int16_t>(a); r.line[2] = static_cast<int16_t>(b);
    for (int i = 0; i < 3; ++i) r.var[i] = RollVar(r.line[i], ban);
    return Legal(r);
}
inline int DrawGrade() noexcept {
    const int g = Unlocked(); if (g <= 1) { store.misses = 0; return 1; }
    const bool top = store.misses >= 4 || rng(100) < 30;
    store.misses = top ? 0 : static_cast<U8>(store.misses + 1);
    return top ? g : g - 1;
}
//  kMaxRelics only stops 抽取 and the maker's inbox; settlement and gifts always go in (force),
// they used to vanish without a word once the store was full.
inline bool StoreFull(size_t more = 1) noexcept { return store.relics.size() + more > kMaxRelics; }
inline U32 Add(Rec r, bool fresh, bool force = false) noexcept {
    if (!force && StoreFull()) return 0;
    r.uid = store.nextUid++; r.got = store.nextGot++; if (fresh) r.flags |= relic_api::FlagNew;
    if (!(r.flags & relic_api::FlagMade)) store.seal[r.uid] = seal::Mem(r);
    store.relics.push_back(r); store.dirty = true; ++store.seq; return r.uid;
}
// ---- 核心遗物: engine + 1..3 调律 (count by 深渊 0-3 / 4-8 / 9+), values on their step
// engine: given (Settlement's extra one, the run's worn engine) or none = any of kCoreEngines (was rng(5), so the engines
// 如履薄冰 / 一掷千金 never dropped)
inline bool RollCore(Rec& r, int count, int engine = -1) noexcept {
    r = Rec{}; for (int i = 0; i < 3; ++i) { r.line[i] = -1; r.tune[i] = -1; }
    if (engine < 0 || engine >= kCoreEngines) engine = static_cast<int>(rng(kCoreEngines));
    r.core = 1; r.engine = static_cast<U8>(engine); r.grade = static_cast<U8>(count);
    int pool[12]; int n = 0;
    for (U32 i = 0; i < kTunes; ++i) if (kTune[i].engine == r.engine) pool[n++] = static_cast<int>(i);
    for (int i = 0; i < count && n; ++i) {
        const int k = rng(n); r.tune[i] = static_cast<int16_t>(pool[k]); pool[k] = pool[--n];
        r.step[i] = static_cast<int16_t>(tune_rank::Store(r.tune[i], rng(kTune[r.tune[i]].steps + 1)));
    }
    return Legal(r);
}

// ---- file: text, one record a line; lines are stored by their id so the catalog can be reordered
// The local Steam account from steam_api64's flat API (the session table behind SteamOf is empty when playing alone).
// 0 = not known yet; ~0 = no Steam API in this process (the file then stays next to Core).
using SteamUserFn = void* (__cdecl*)(); using SteamIdFn = unsigned long long (__cdecl*)(void*);
inline unsigned long long CallSteam(SteamUserFn user, SteamIdFn id) noexcept {
    __try { void* u = user(); return u ? id(u) : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline unsigned long long LocalSteam() noexcept {
    const HMODULE s = GetModuleHandleW(L"steam_api64.dll"); if (!s) return ~0ull;
    static const char* const kUser[] = {"SteamAPI_SteamUser_v023", "SteamAPI_SteamUser_v022", "SteamAPI_SteamUser_v021", "SteamAPI_SteamUser_v020"};
    SteamUserFn user = nullptr; for (const char* n : kUser) if ((user = reinterpret_cast<SteamUserFn>(GetProcAddress(s, n))) != nullptr) break;
    const auto id = reinterpret_cast<SteamIdFn>(GetProcAddress(s, "SteamAPI_ISteamUser_GetSteamID"));
    return user && id ? CallSteam(user, id) : ~0ull;
}
inline bool LanePath(wchar_t (&out)[1024]) noexcept {
    wchar_t seamless[1024]{}, lane[128]{}, app[MAX_PATH]{};
    const auto coop = GetModuleHandleW(L"nrsc.dll");
    if (coop && GetModuleFileNameW(coop, seamless, 1000)) { wchar_t* q = wcsrchr(seamless, L'\\'); if (q) { q[1] = 0; wcscat_s(seamless, L"nrsc_settings.ini"); GetPrivateProfileStringW(L"SAVE", L"save_file_extension", L"", lane, 128, seamless); } }
    bool safe = lane[0] != 0; for (const wchar_t* p = lane; *p; ++p) if (!((*p >= L'a' && *p <= L'z') || (*p >= L'A' && *p <= L'Z') || (*p >= L'0' && *p <= L'9'))) safe = false;
    if (!safe) wcscpy_s(lane, L"local");
    const unsigned long long steam = LocalSteam(); if (!steam) return false;   // Steam not ready: ask again later
    if (steam != ~0ull && GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH)) {   // next to the saves: launcher backups and package updates keep it
        wchar_t dir[1024]{}; swprintf_s(dir, L"%s\\Nightreign\\%llu", app, steam);
        if (GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES) return swprintf_s(out, L"%s\\EldenNR-Relics-%s.txt", dir, lane) > 0;
    }
    wchar_t dll[1024]{}; if (!GetModuleFileNameW(moduleHandle, dll, 1000)) return false;
    wchar_t* leaf = wcsrchr(dll, L'\\'); if (!leaf) return false; leaf[1] = 0;
    return swprintf_s(out, L"%sEldenNR-Relics-%s.txt", dll, lane) > 0;
}
//the store sits in the account's save folder
// (%APPDATA%\Nightreign\<steam>, LanePath), 永夜 progress does not (EldenNR-Abyss\progress-<lane>.ini), and the launcher's save
// copy (SaveFileService.CopyAsync: Rebind to the account the game runs as) moves NR0000.<lane> only. So when this account's folder
// holds the lane's save but no store, the newest store of that lane in another account folder is copied in (the source stays).
// A fresh account (no save of the lane yet) starts empty as before. v3 lines are signed with the file's own salt ('k'), so the
// copy reads back unmarked. Pure part (fixtures): an account folder name.
constexpr bool AccountName(const wchar_t* s) noexcept {
    size_t n = 0; for (; s[n]; ++n) if (s[n] < L'0' || s[n] > L'9') return false;
    return n >= 15 && n <= 20;
}
static_assert(AccountName(L"76561198000000001") && !AccountName(L"EldenNR-RelicBackup") && !AccountName(L"") && !AccountName(L"1234")
              && !AccountName(L"7656119800000000x"), "account folders are Steam ids");
inline void AdoptOtherAccount(const wchar_t* path) noexcept {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return;
    wchar_t dir[1024]{}; wcscpy_s(dir, path); wchar_t* leaf = wcsrchr(dir, L'\\'); if (!leaf) return; *leaf = 0;
    const wchar_t* file = leaf + 1; const wchar_t* tag = L"EldenNR-Relics-"; const size_t tagN = wcslen(tag);
    if (wcsncmp(file, tag, tagN)) return;
    wchar_t lane[160]{}; wcsncpy_s(lane, file + tagN, _TRUNCATE); if (wchar_t* ext = wcsrchr(lane, L'.')) *ext = 0;
    wchar_t* acct = wcsrchr(dir, L'\\'); if (!acct || !AccountName(acct + 1)) return;   // next to Core (no Steam): nothing to adopt
    wchar_t save[1100]{}; swprintf_s(save, L"%s\\NR0000.%s", dir, lane);
    if (GetFileAttributesW(save) == INVALID_FILE_ATTRIBUTES) return;                     // no save of this lane here: a fresh start
    *acct = 0; const wchar_t* self = acct + 1;   // dir = %APPDATA%\Nightreign
    wchar_t pat[1100]{}; swprintf_s(pat, L"%s\\*", dir);
    WIN32_FIND_DATAW f{}; HANDLE h = FindFirstFileW(pat, &f); if (h == INVALID_HANDLE_VALUE) return;
    wchar_t best[1400]{}, from[64]{}; FILETIME bestAt{}; U32 seen = 0;
    do {
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || !AccountName(f.cFileName) || !wcscmp(f.cFileName, self)) continue;
        wchar_t cand[1400]{}; swprintf_s(cand, L"%s\\%s\\%s", dir, f.cFileName, file);
        WIN32_FILE_ATTRIBUTE_DATA a{}; if (!GetFileAttributesExW(cand, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !a.nFileSizeLow) continue;
        ++seen;
        if (!best[0] || CompareFileTime(&a.ftLastWriteTime, &bestAt) > 0) { wcscpy_s(best, cand); wcsncpy_s(from, f.cFileName, _TRUNCATE); bestAt = a.ftLastWriteTime; }
    } while (FindNextFileW(h, &f));
    FindClose(h);
    if (!best[0]) return;
    const bool ok = CopyFileW(best, path, TRUE) != FALSE;
    Log("RELIC_STORE_ADOPT|ok=%u|err=%lu|from=%ls|to=%ls|lane=%ls|candidates=%u", unsigned(ok), ok ? 0ul : GetLastError(), from, self, lane, seen);
}
// one relic as a line: r (colour, the three lines as fid:variant; 自制 lines as ae<AttachEffect id>:0) or c (engine, the 调律 as
// index:step). Flags kept: 1 收藏, 2 新, 16 the mark (file version 2, the relics Core made carry it, 自制 ones
// don't); a version 1 file said 8 for 自制 instead. Version 3: a marked line ends with its signature (seal::File, hex)
// and a 'k' line holds the salt; older Cores read it (the extra token and line are skipped) and write version 2.
inline constexpr U32 kFileFlags = relic_api::FlagFav | relic_api::FlagNew, kFileMark = 16, kFileMadeV1 = 8;
inline U32 fileVersion = 2;   // of the file being read
inline U32 FileFlags(const Rec& r) noexcept { return (r.flags & kFileFlags) | ((r.flags & relic_api::FlagMade) ? 0 : kFileMark); }
inline const char* LineTok(char (&b)[24], int l) noexcept {
    if (l >= 0 && l < static_cast<int>(kLines)) return kLine[l].fid;
    if (l <= -2 && static_cast<unsigned>(-2 - l) < relic_custom::kRows) { sprintf_s(b, "ae%u", relic_custom::kRow[-2 - l].ae); return b; }
    return "-";
}
// salt: sign it when Core vouches for it (returns the signature, 0 = none)
// (〈武器大类〉 regrouped): the file keeps the old class numbers; old 拳爪 / 软鞭 read as 短兵, 大剑 is written as 9
// (relic_cat::VarToStored / VarFromStored). The signature covers the written text, so it stays valid both ways.
inline unsigned StoredVar(int l, unsigned v) noexcept { return l >= 0 && l < static_cast<int>(kLines) ? VarToStored(kLine[l].fid, v) : v; }
inline std::uint64_t RecLine(char* b, size_t cap, const Rec& r, std::uint64_t salt = 0) noexcept {
    char t[3][96]; const char k = r.core ? 'c' : 'r'; const unsigned a = r.core ? r.engine : r.colour;
    for (int i = 0; i < 3; ++i) {
        if (r.core) sprintf_s(t[i], "%d:%d", r.tune[i], r.step[i]);
        else { char lb[24]; sprintf_s(t[i], "%s:%u", LineTok(lb, r.line[i]), StoredVar(r.line[i], r.var[i])); }
    }
    int n = sprintf_s(b, cap, "%c %u %u %u %u %u %s %s %s", k, r.uid, a, unsigned(r.grade), FileFlags(r), r.got, t[0], t[1], t[2]);
    std::uint64_t sig = 0;
    if (salt && !(r.flags & relic_api::FlagMade) && n > 0) {
        sig = seal::File(salt, k, r.uid, a, r.grade, r.got, t[0], t[1], t[2]);
        n += sprintf_s(b + n, cap - static_cast<size_t>(n), " %016llx", sig);
    }
    if (n > 0) sprintf_s(b + n, cap - static_cast<size_t>(n), "\n");
    return sig;
}
// Draws alone couple an external wallet to this file. Stage the complete write
// before charging, and keep the balance change adjacent to the atomic replace.
struct DrawPayment { UP pg; int cost; int charged{}; };
inline bool Save(DrawPayment* payment = nullptr) noexcept {
    Audit("save");
    if (!store.salt) store.salt = seal::Random();
    std::string t; t.reserve(96 + store.relics.size() * 80);
    char b[320];
    sprintf_s(b, "EldenNR.Relics 3\nm %u %u %u %u %u %u\nk %016llx\n", store.unlocked, store.misses, store.nextUid, store.nextGot, store.gift, store.oldSale, store.salt); t += b;
    for (int h = 0; h < kHeroes; ++h) { sprintf_s(b, "v %d %u\n", h, store.active[h]); t += b; }
    for (int h = 0; h < kHeroes; ++h) for (int v = 0; v < kVessels; ++v) {
        const U32* e = store.equip[h][v]; bool any = false; for (int s = 0; s < kSlots; ++s) any |= e[s] != 0;
        if (!any) continue;
        sprintf_s(b, "e %d %d %u %u %u %u %u %u %u\n", h, v, e[0], e[1], e[2], e[3], e[4], e[5], e[6]); t += b;
    }
    std::vector<U32> sigs; sigs.reserve(store.relics.size());
    for (const auto& r : store.relics) { if (const auto s = RecLine(b, sizeof b, r, store.salt)) sigs.push_back(static_cast<U32>(s)); t += b; }
    for (const auto& r : store.relics) {   // why each 自制 one is 自制 (sold ones drop out)
        if (!(r.flags & relic_api::FlagMade)) continue;
        const auto it = store.madeWhy.find(r.uid); if (it == store.madeWhy.end()) continue;
        sprintf_s(b, "x %u %u %lld\n", r.uid, unsigned(it->second.why), static_cast<long long>(it->second.at)); t += b;
    }
    for (const auto& r : store.hist) { RecLine(b, sizeof b, r); t += 'h'; t += b; }
    if (store.settleN) { sprintf_s(b, "s %u", store.settleN); t += b; for (U32 i = 0; i < store.settleN; ++i) { sprintf_s(b, " %u", store.settle[i]); t += b; } t += '\n'; }
    if (store.oldSold || store.oldNotice) { sprintf_s(b, "o %d %u %u\n", store.oldMurk, store.oldSold, store.oldNotice); t += b; }
    if (!store.worn.empty()) { t += 'w'; for (U32 id : store.worn) { sprintf_s(b, " %u", id); t += b; } t += '\n'; }
    if (store.recastSeen) {   // 重铸: always (an empty one says they were looked for)
        t += 'g';
        for (const auto& r : store.relics) if (const auto it = store.recast.find(r.uid); it != store.recast.end() && it->second) { sprintf_s(b, " %u:%u", r.uid, unsigned(it->second)); t += b; }
        t += '\n';
    }
    wchar_t tmp[1100]{}, bak[1100]{}; swprintf_s(tmp, L"%s.tmp", store.path); swprintf_s(bak, L"%s.bak", store.path);
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log("RELIC_SAVE_FAILED|open|err=%lu", GetLastError()); return false; }
    DWORD n = 0; const bool ok = WriteFile(h, t.data(), static_cast<DWORD>(t.size()), &n, nullptr) && n == t.size() && FlushFileBuffers(h); CloseHandle(h);
    if (!ok) { Log("RELIC_SAVE_FAILED|write"); return false; }
    if (!store.fromBak && GetFileAttributesW(store.path) != INVALID_FILE_ATTRIBUTES) CopyFileW(store.path, bak, FALSE);   // never a blank file over the good copy
    if (payment) {
        if (!quest::atHub.load() || PlayerData() != payment->pg || !Spend(payment->cost, payment->pg, &payment->charged)) return false;
    }
    if (!MoveFileExW(tmp, store.path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { Log("RELIC_SAVE_FAILED|replace|err=%lu", GetLastError()); return false; }
    store.dirty = store.fromBak = false;
    seal::LedgerAdd(store.path, store.salt, sigs);
    return true;
}
inline U32 customLost = 0;   // 自制 lines whose AttachEffect is no longer in the list (the line comes back empty)
inline int CustomIndex(U32 ae) noexcept {   // the list is sorted by AE id
    const auto* end = relic_custom::kRow + relic_custom::kRows;
    const auto* it = std::lower_bound(relic_custom::kRow, end, ae, [](const relic_custom::Row& r, U32 v) { return r.ae < v; });
    return it != end && it->ae == ae ? static_cast<int>(it - relic_custom::kRow) : -1;
}
inline bool ParseLine(const char* tok, int16_t& line, U8& var) noexcept {
    char fid[64]{}; unsigned v = 0;
    const char* c = strchr(tok, ':'); if (!c || c - tok >= 63) return false;
    memcpy(fid, tok, static_cast<size_t>(c - tok)); v = static_cast<unsigned>(atoi(c + 1));
    if (fid[0] == 'a' && fid[1] == 'e' && fid[2] >= '0' && fid[2] <= '9') {
        const int k = CustomIndex(static_cast<U32>(strtoul(fid + 2, nullptr, 10)));
        if (k < 0) ++customLost;
        line = static_cast<int16_t>(k < 0 ? -1 : -2 - k); var = 0; return true;
    }
    line = static_cast<int16_t>(fid[0] == '-' ? -1 : LineIndex(fid)); var = static_cast<U8>(VarFromStored(fid, v)); return true;
}
// salt: the file's; *sealed = the line carries a signature and it is that of its own fields
inline bool ParseRec(char k, const char* s, Rec& r, std::uint64_t salt = 0, bool* sealed = nullptr, std::uint64_t* ledgerSig = nullptr) noexcept {
    r = Rec{}; for (int i = 0; i < 3; ++i) { r.line[i] = -1; r.tune[i] = -1; }
    unsigned uid, a, g, fl, got; char t0[64], t1[64], t2[64], sg[24]{};
    const int n = sscanf_s(s, "%u %u %u %u %u %63s %63s %63s %23s", &uid, &a, &g, &fl, &got, t0, 64u, t1, 64u, t2, 64u, sg, 24u);
    if (n != 8 && n != 9) return false;
    if (sealed) *sealed = n == 9 && salt && strlen(sg) == 16 && _strtoui64(sg, nullptr, 16) == seal::File(salt, k, uid, a, g, got, t0, t1, t2);
    if (ledgerSig && seal::ledger.salt) *ledgerSig = seal::File(seal::ledger.salt, k, uid, a, g, got, t0, t1, t2);
    r.uid = uid; r.grade = static_cast<U8>(g); r.flags = static_cast<U8>(fl & kFileFlags); r.got = got;
    if (fileVersion >= 2 ? !(fl & kFileMark) : (fl & kFileMadeV1) != 0) r.flags |= relic_api::FlagMade;   // no mark: 自制
    if (k == 'r') {
        r.colour = static_cast<U8>(a);
        return ParseLine(t0, r.line[0], r.var[0]) && ParseLine(t1, r.line[1], r.var[1]) && ParseLine(t2, r.line[2], r.var[2]);
    }
    if (k != 'c') return false;
    r.core = 1; r.engine = static_cast<U8>(a); const char* ts[3] = {t0, t1, t2};
    for (int i = 0; i < 3; ++i) { int x = -1, y = 0; if (sscanf_s(ts[i], "%d:%d", &x, &y) == 2) { r.tune[i] = static_cast<int16_t>(x); r.step[i] = static_cast<int16_t>(y); } }
    return true;
}
//  FB-cf9d62fa: only a file that is not there is a new lane. Anything else that cannot be read waits (1 s retry): the
// starter gift was saved over the player's own relics. An empty or zeroed file is a write the power cut: its .bak takes over.
enum class FileRead : U8 {Ok, None, Blank, Busy};
inline FileRead ReadStoreFile(const wchar_t* path, std::string& t, DWORD& error) noexcept {
    error = ERROR_SUCCESS; t.clear();
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { error = GetLastError(); return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? FileRead::None : FileRead::Busy; }
    LARGE_INTEGER sz{}; DWORD n = 0; FileRead got = FileRead::Busy;
    if (!GetFileSizeEx(h, &sz)) error = GetLastError();
    else if (sz.QuadPart >= (64ll << 20)) error = ERROR_FILE_TOO_LARGE;
    else if (sz.QuadPart <= 0) got = FileRead::Blank;
    else {
        t.resize(static_cast<size_t>(sz.QuadPart));
        if (!ReadFile(h, t.data(), static_cast<DWORD>(t.size()), &n, nullptr)) error = GetLastError();
        else if (n != t.size()) error = ERROR_HANDLE_EOF;
        else got = t[0] ? FileRead::Ok : FileRead::Blank;
    }
    CloseHandle(h); return got;
}
inline void Load() noexcept {
    static bool warned = false;
    std::string t; DWORD error = 0; FileRead got = ReadStoreFile(store.path, t, error); bool backup = false;
    if (got == FileRead::Blank) {
        wchar_t bak[1100]{}; swprintf_s(bak, L"%s.bak", store.path);
        const FileRead was = ReadStoreFile(bak, t, error);
        backup = was == FileRead::Ok; got = backup ? FileRead::Ok : was == FileRead::Busy ? FileRead::Busy : FileRead::None;
        if (got != FileRead::Busy) Log("RELIC_STORE|blank_file|from_backup=%u", unsigned(backup));
    }
    if (got == FileRead::Busy) { if (!warned) Log("RELIC_STORE|read_failed|err=%lu|retry=1", error); warned = true; return; }
    warned = false;
    store.relics.clear(); store.hist.clear(); store.worn.clear(); store.settleN = 0; store.loaded = true; customLost = 0; fileVersion = 2;   // no header: not a file Core wrote (every one has it), so nothing in it has the mark
    store.seal.clear(); store.madeWhy.clear(); store.recast.clear(); store.recastSeen = false; seal::LedgerRead(store.path); store.salt = seal::ledger.salt ? seal::ledger.salt : seal::Random();
    store.fromBak = backup; store.dirty = store.dirty || backup;
    if (got == FileRead::None) { store.recastSeen = true; Log("RELIC_STORE|new|path=%ls", store.path); return; }
    U32 bad = 0, lines = 0, sealOk = 0, sealBroken = 0, sealTrusted = 0, sealLedger = 0;
    std::uint64_t fileSalt = 0;
    for (size_t p = 0; p < t.size();) {
        size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
        std::string l = t.substr(p, e - p); p = e + 1; ++lines;
        while (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty()) continue;
        const char k = l[0];
        if (k == 'E') { unsigned v; if (sscanf_s(l.c_str(), "EldenNR.Relics %u", &v) == 1) fileVersion = v; }
        else if (k == 'k') { unsigned long long v = 0; if (sscanf_s(l.c_str() + 1, "%llx", &v) == 1) fileSalt = v; }
        else if (k == 'm') { unsigned a, b, c, d, f, g; if (sscanf_s(l.c_str() + 1, "%u %u %u %u %u %u", &a, &b, &c, &d, &f, &g) == 6) { store.unlocked = static_cast<U8>(a < 1 ? 1 : a > 6 ? 6 : a); store.misses = static_cast<U8>(b > 4 ? 4 : b); store.nextUid = c; store.nextGot = d; store.gift = static_cast<U8>(f); store.oldSale = static_cast<U8>(g); } }
        else if (k == 'v') { int hh; unsigned v; if (sscanf_s(l.c_str() + 1, "%d %u", &hh, &v) == 2 && hh >= 0 && hh < kHeroes && v < kVessels) store.active[hh] = static_cast<U8>(v); }
        else if (k == 'e') { int hh, v; unsigned u[7]; if (sscanf_s(l.c_str() + 1, "%d %d %u %u %u %u %u %u %u", &hh, &v, &u[0], &u[1], &u[2], &u[3], &u[4], &u[5], &u[6]) == 9 && hh >= 0 && hh < kHeroes && v >= 0 && v < kVessels) for (int s = 0; s < kSlots; ++s) store.equip[hh][v][s] = u[s]; }
        else if (k == 'h') { Rec r{}; if (store.hist.size() < kHistMax && l.size() > 1 && ParseRec(l[1], l.c_str() + 2, r)) store.hist.push_back(r); }
        else if (k == 's') {   // the last settlement, not looked at yet
            const char* sc = l.c_str() + 1; char* se = nullptr; const unsigned long sn = strtoul(sc, &se, 10); store.settleN = 0;
            while (se && store.settleN < sn && store.settleN < 32) { sc = se; const unsigned long u = strtoul(sc, &se, 10); if (se == sc) break; store.settle[store.settleN++] = static_cast<U32>(u); }
            if (store.settleN) ++store.settleSeq;
        }
        else if (k == 'o') { int m; unsigned a, b; if (sscanf_s(l.c_str() + 1, "%d %u %u", &m, &a, &b) == 3) { store.oldMurk = m; store.oldSold = a; store.oldNotice = static_cast<U8>(b); } }
        else if (k == 'x') { unsigned u = 0, w = 0; long long at = 0; if (sscanf_s(l.c_str() + 1, "%u %u %lld", &u, &w, &at) == 3 && u && w >= MadeSig && w <= MadeMaker) store.madeWhy.emplace(u, MadeNote{static_cast<std::uint8_t>(w), at}); }
        else if (k == 'g') {   // 重铸: uid:mask...
            store.recastSeen = true;
            const char* c = l.c_str() + 1;
            for (;;) { unsigned u = 0, m = 0; int used = 0; if (sscanf_s(c, " %u:%u%n", &u, &m, &used) != 2 || used <= 0) break; if (u && (m & 7)) store.recast[u] = static_cast<U8>(m & 7); c += used; }
        }
        else if (k == 'w') { const char* c = l.c_str() + 1; char* x = nullptr; for (;;) { const unsigned long id = strtoul(c, &x, 10); if (x == c) break; if (id && store.worn.size() < 512) store.worn.push_back(static_cast<U32>(id)); c = x; } }
        else if (k == 'r' || k == 'c') {
            Rec r{}; bool sealed = false; std::uint64_t old = 0; std::uint8_t broke = 0;
            if (!ParseRec(k, l.c_str() + 1, r, fileVersion >= 3 ? fileSalt : 0, &sealed, fileVersion >= 3 ? nullptr : &old)) { ++bad; continue; }
            if (!(r.flags & relic_api::FlagMade)) {   // Core's mark: is it Core's? (see seal)
                bool theirs = sealed;
                if (fileVersion < 3) { if (!seal::ledger.salt) { theirs = true; ++sealTrusted; } else if ((theirs = seal::Known(old)) != false) ++sealLedger; }
                if (theirs) ++sealOk; else { r.flags |= relic_api::FlagMade; ++sealBroken; broke = fileVersion >= 3 ? MadeSig : MadeOldCore; }
            }
            Check(r);   // 非常规: 自制 ones too
            if (!(r.flags & relic_api::FlagMade)) store.seal[r.uid] = seal::Mem(r);
            store.relics.push_back(r);
            if (broke) NoteMade(r.uid, broke);
            if (r.uid >= store.nextUid) store.nextUid = r.uid + 1;
            if (r.got >= store.nextGot) store.nextGot = r.got + 1;
        }
    }
    if (fileVersion >= 3 && fileSalt) store.salt = fileSalt;
    if (!store.recastSeen) {   // 重铸: a file from before the 〈武器大类〉 regroup: the lines whose class it changed (old 刀剑 / 拳爪 / 软鞭)
        U32 found = 0;
        for (const auto& r : store.relics) {
            if (r.core || (r.flags & relic_api::FlagMade)) continue;
            U8 m = 0;
            for (int i = 0; i < 3; ++i) {
                const int l = r.line[i];
                if (l < 0 || l >= static_cast<int>(kLines) || !StoredVarLine(kLine[l].fid)) continue;
                if (r.var[i] == kVarFromStored[0] || r.var[i] == kVarFromStored[3] || r.var[i] == kVarFromStored[4]) m = static_cast<U8>(m | 1u << i);
            }
            if (m) { store.recast[r.uid] = m; ++found; }
        }
        store.recastSeen = true; store.dirty = true;
        Log("RELIC_RECAST_FOUND|relics=%u", found);
    }
    U32 illegal = 0, made = 0; for (auto& r : store.relics) { if (r.flags & relic_api::FlagBad) ++illegal; if (r.flags & relic_api::FlagMade) ++made; }
    Log("RELIC_STORE|loaded|v=%u|relics=%zu|illegal=%u|made=%u|custom_lost=%u|unparsed=%u|lines=%u|unlocked=%u|path=%ls", fileVersion, store.relics.size(), illegal, made, customLost, bad, lines, store.unlocked, store.path);
    Log("RELIC_SEAL|loaded|v=%u|ok=%u|broken=%u|trusted=%u|by_ledger=%u|ledger=%zu", fileVersion, sealOk, sealBroken, sealTrusted, sealLedger, seal::ledger.sigs.size());
    sealStats = SealStats{fileVersion, sealOk, sealBroken, sealTrusted, sealLedger, static_cast<U32>(seal::ledger.sigs.size()), static_cast<std::int64_t>(_time64(nullptr))};
    sealLogDue = true;
    if (sealBroken || fileVersion < 3) store.dirty = true;   // signed (and in the ledger) at once
}
// EldenNR-RelicSeal-<lane>.log next to Core, rewritten at each start and when a relic turns 自制: this start's file
// check and every 自制 relic with its reason (1 sig, 2 old_core, 3 memory, 4 maker, 0 none kept: made before or the
// note lost to an older Core's save) and when. Diag ZIPs take the module logs beside the DLLs (newest 64), so a report
// carries it without asking for the save. Under storeLock.
inline void SealLog() noexcept {
    sealLogDue = false;
    wchar_t p[1100]{}; if (!GetModuleFileNameW(moduleHandle, p, 1000)) return;
    wchar_t* dir = wcsrchr(p, L'\\'); const wchar_t* leaf = wcsrchr(store.path, L'\\'); if (!dir || !leaf) return;
    wchar_t lane[160]{}; const wchar_t* tag = L"EldenNR-Relics-";
    if (!wcsncmp(leaf + 1, tag, wcslen(tag))) wcsncpy_s(lane, leaf + 1 + wcslen(tag), _TRUNCATE); else wcsncpy_s(lane, leaf + 1, _TRUNCATE);
    if (wchar_t* ext = wcsrchr(lane, L'.')) *ext = 0;
    swprintf_s(dir + 1, std::size(p) - static_cast<size_t>(dir + 1 - p), L"EldenNR-RelicSeal-%s.log", lane);
    auto when = [](std::int64_t at, char (&o)[24]) {
        tm t{}; const __time64_t v = at;
        if (at <= 0 || _localtime64_s(&t, &v)) { strcpy_s(o, "-"); return; }
        strftime(o, sizeof o, "%Y-%m-%d_%H:%M:%S", &t);
    };
    U32 made = 0, noted = 0; for (const auto& r : store.relics) if (r.flags & relic_api::FlagMade) { ++made; noted += store.madeWhy.count(r.uid) ? 1u : 0u; }
    std::string t; char b[400], w0[24], w1[24];
    when(sealStats.at, w0); when(static_cast<std::int64_t>(_time64(nullptr)), w1);
    sprintf_s(b, "EldenNR relic seal | file %ls\nloaded %s | v=%u relics=%zu made=%u noted=%u | ok=%u broken=%u trusted=%u by_ledger=%u ledger=%u\nwritten %s\n"
                 "why: 1 sig  2 old_core  3 memory  4 maker  0 none\nuid why when | line\n",
              store.path, w0, sealStats.v, store.relics.size(), made, noted, sealStats.ok, sealStats.broken, sealStats.trusted, sealStats.byLedger, sealStats.ledger, w1);
    t += b;
    for (const auto& r : store.relics) {
        if (!(r.flags & relic_api::FlagMade)) continue;
        const auto it = store.madeWhy.find(r.uid);
        char at[24]; when(it == store.madeWhy.end() ? 0 : it->second.at, at);
        sprintf_s(b, "%u %u %s | ", r.uid, it == store.madeWhy.end() ? 0u : unsigned(it->second.why), at); t += b;
        char l[320]; RecLine(l, sizeof l, r); t += l;
    }
    HANDLE h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { Log("RELIC_SEAL_LOG_FAILED|err=%lu", GetLastError()); return; }
    DWORD n = 0; WriteFile(h, t.data(), static_cast<DWORD>(t.size()), &n, nullptr); CloseHandle(h);
}
//自制: EldenNR-RelicMaker.exe appends relic lines (the file's own format, uid / got 0)
// to <file>.inbox; Core takes them in the hub as new relics without the mark. The inbox is renamed before it is read, so a
// line the maker writes meanwhile waits for the next go; saved before the taken file goes (a crash between = taken twice).
inline void TakeInbox() noexcept {
    if (!store.loaded || !store.path[0] || StoreFull()) return;   // full: the inbox waits until the player sells some
    wchar_t in[1100]{}, taking[1100]{}; swprintf_s(in, L"%s.inbox", store.path); swprintf_s(taking, L"%s.inbox.taking", store.path);
    if (GetFileAttributesW(taking) == INVALID_FILE_ATTRIBUTES) {
        if (GetFileAttributesW(in) == INVALID_FILE_ATTRIBUTES || !MoveFileExW(in, taking, 0)) return;   // nothing, or the maker is writing
    }
    HANDLE h = CreateFileW(taking, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER sz{}; GetFileSizeEx(h, &sz);
    std::string t(static_cast<size_t>(sz.QuadPart < (1ll << 20) ? sz.QuadPart : 0), '\0'); DWORD n = 0;
    const bool ok = !t.empty() && ReadFile(h, t.data(), static_cast<DWORD>(t.size()), &n, nullptr) && n == t.size(); CloseHandle(h);
    U32 added = 0, bad = 0, odd = 0, full = 0; size_t rest = std::string::npos;
    const U32 ver = fileVersion; fileVersion = 2;
    for (size_t p = 0; ok && p < t.size();) {
        const size_t s = p;
        size_t e = t.find('\n', p); if (e == std::string::npos) e = t.size();
        std::string l = t.substr(p, e - p); p = e + 1;
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.size() < 2 || (l[0] != 'r' && l[0] != 'c')) continue;
        Rec r{};
        if (!ParseRec(l[0], l.c_str() + 1, r)) { ++bad; continue; }
        r.flags = relic_api::FlagMade; Check(r); if (r.pad) ++odd;
        if (const U32 u = Add(r, true)) { ++added; NoteMade(u, MadeMaker); } else { full = 1; rest = s; break; }
    }
    fileVersion = ver;
    if (added) Save();
    // the lines a full store didn't take stay in .taking for the next try (they used to be deleted with the file);
    // the ones taken are saved above, so .taking is rewritten with the rest only (tmp + replace), never kept whole
    bool kept = false;
    if (rest != std::string::npos) {
        wchar_t tmp[1100]{}; swprintf_s(tmp, L"%s.inbox.taking.tmp", store.path);
        HANDLE w = CreateFileW(tmp, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (w != INVALID_HANDLE_VALUE) {
            const DWORD want = static_cast<DWORD>(t.size() - rest); DWORD wrote = 0;
            const bool wok = WriteFile(w, t.data() + rest, want, &wrote, nullptr) && wrote == want && FlushFileBuffers(w);
            CloseHandle(w);
            kept = wok && MoveFileExW(tmp, taking, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            if (!kept) DeleteFileW(tmp);
        }
    }
    if (!kept) DeleteFileW(taking);
    Log("RELIC_INBOX|added=%u|odd=%u|unparsed=%u|full=%u|kept=%d|count=%zu", added, odd, bad, full, kept ? 1 : 0, store.relics.size());
}
// 每个存档送一组低阶新遗物 (旧遗物): two grade I relics of each colour
// and every engine's blank 核心遗物 (no 调律; owned from the start, never sold) - gift 2, also for saves gifted before;
// gift 3: the new engines' blanks for saves that had gift 2
inline void Gift() noexcept {
    if (store.gift < 1) {
        U32 n = 0;
        for (int c = 0; c < 4; ++c) for (int k = 0; k < 2; ++k) { Rec r{}; for (int t = 0; t < 20; ++t) if (Roll(r, 1, c, -1)) { if (Add(r, true, true)) ++n; break; } }
        store.gift = 1; store.dirty = true; ++store.seq;
        Log("RELIC_GIFT|relics=%u", n);
    }
    if (store.gift < 3) {
        U32 n = 0;
        for (int e = 0; e < kCoreEngines; ++e) {
            bool have = false; for (const auto& x : store.relics) have |= x.core && x.engine == e && x.grade == 0;
            if (have) continue;
            Rec r{}; for (int i = 0; i < 3; ++i) { r.line[i] = -1; r.tune[i] = -1; }
            r.core = 1; r.engine = static_cast<U8>(e); r.grade = 0;
            if (Add(r, false, true)) ++n;
        }
        store.gift = 3; store.dirty = true; ++store.seq;
        Log("RELIC_GIFT_CORE|blank=%u|engines=%d", n, kCoreEngines);
    }
}
//「自制遗物失效」/「非常规遗物失效」: two
// switches per player (bit 0 非常规, bit 1 自制; Abyss keeps them in its ini and sends them). A relic without the mark
// (自制) stops while the room's 自制 bit is on, one failing Legal() (非常规, 自制 or not) while its 非常规 bit is; otherwise it
// works as long as its indices are in range.
//  the room's = the owner's (房主) switches, no longer everyone's OR'd;
// this player's own when alone, when it is the owner, or while the owner's Core is silent (RelicPeers.inc). legalFollow:
// the room's are the owner's (Abyss: the switches can't be moved here). legalHold: fixed for the run, taken at 出击 and
// let go at the hub (Tick), so neither a switch moved in a run nor an owner who leaves changes what is on.
inline std::atomic<U8> legalLocal{}, legalRoom{};
inline std::atomic<bool> legalFollow{}, legalHold{};
inline bool legalHubSeen{};   // game thread (Tick): a hub was seen since Core started
// 防误卖 shares the legal switches' hub / departure boundaries, but an old owner can send legal without guard.
// Only the game thread resolves the room. The local preference may change at any time, including during a run.
inline std::atomic<U8> guardLocal{relic_api::kGuardDefault}, guardRoom{relic_api::kGuardDefault};
inline std::atomic<bool> guardFollow{};
inline bool ValidGuard(int g) noexcept { return g == 0 || (g >= 0x80 && g <= 0xBF && relic_api::GuardSeconds(U8(g)) != 0); }
//  (a ): a member whose owner's Core is silent (old version, not heard yet) took
// its own byte, so a seller who set 关 for itself sold everything. A member now takes the default instead; only the owner or a
// lone player uses its own. A run held before the owner was heard still takes the owner's once (follow off -> on), as legal
inline void ResolveGuard(bool follow, U8 owner = 0, bool member = false) noexcept {
    const bool late = legalHold.load() && follow && !guardFollow.load();
    if (legalHold.load() && !late) return;   // fixed for the run once the owner's is in
    const U8 mine = guardLocal.load(), room = follow ? owner : member ? relic_api::kGuardDefault : mine;
    if (late) Log("RELIC_GUARD_HOLD_LATE_OWNER|room=%u|was=%u", unsigned(room), unsigned(guardRoom.load()));
    const bool changed = guardFollow.exchange(follow) != follow;
    if (guardRoom.exchange(room) != room || changed)
        Log("RELIC_GUARD_ROOM|room=%u|mine=%u|follow=%u|member=%u", unsigned(room), unsigned(mine), unsigned(follow), unsigned(member));
}
inline void HoldRoomRules(bool departing) noexcept {
    if (!departing) legalHubSeen = true;
    const bool hold = departing && legalHubSeen;
    if (legalHold.exchange(hold) == hold) return;
    if (!hold) Log("RELIC_LEGAL_HOLD|on=0|room=%u", unsigned(legalRoom.load()));
    Log("RELIC_GUARD_HOLD|on=%u|room=%u|follow=%u", unsigned(hold), unsigned(guardRoom.load()), unsigned(guardFollow.load()));
}
inline bool Safe(const Rec& r) noexcept {
    if (r.core) { if (r.engine >= kCoreEngines || r.grade > 3) return false; for (int i = 0; i < 3; ++i) if (r.tune[i] >= static_cast<int>(kTunes)) return false; return true; }
    if (r.grade < 1 || r.grade > 6) return false;
    for (int i = 0; i < 3; ++i) {
        const int l = r.line[i];
        if (l <= -2) { if (static_cast<unsigned>(-2 - l) >= relic_custom::kRows) return false; continue; }
        if (l >= static_cast<int>(kLines) || (l >= 0 && r.var[i] >= kLine[l].nvar)) return false;
    }
    return true;
}
inline bool Works(const Rec& r) noexcept {
    const U32 f = r.flags & (relic_api::FlagBad | relic_api::FlagMade); if (!f) return true;
    const U32 room = legalRoom.load(std::memory_order_relaxed);
    if (((f & relic_api::FlagBad) && (room & 1)) || ((f & relic_api::FlagMade) && (room & 2))) return false;
    return Safe(r);
}

// ---------------------------------------------------------------- effects of the equipped relics
struct Want {
    U32 ids[192]{}; U32 n{};
    U32 sortie[8]{}; U32 sortieN{};
    Trig trig[8]{}; U32 trigN{};   // triggers with a cooldown (kept apart: Core takes them off while cooling)
    bool revive{};
    U8 outpost{};   // 据点 lines equipped (bit 0 A, 1 B, 2 D, 3 E, 4 C 塔与寺院: the native 7060101 line, counted by Core)
    U8 carryGrade{}, regrantGrade{}, pickupGrade{};   // 黄色道具 lines (highest grade equipped)
    U8 shopMoreGrade{}, shopFreeGrade{};              // 商店 lines (多出售, 免费刷新)
    U8 flaskCapGrade{};                               // 圣杯瓶次数＋1 (RelicItems.inc FlaskTick)
    U8 merchantGrade{};                               // 任务：流浪商人 (RelicItems.inc MerchantTick, WeaponSell.h)
    U8 bubbleGrade{}, flaskGrade{};                   // 泡泡盾, 圣杯瓶随机增益 (RelicBuffs.inc)
    bool aid{};                                       // 圣杯瓶援护 (RelicBuffs.inc puts its bullets on per drink)
    U8 allyGrade{};                                   // 我方人物陷入濒死时 (RelicBuffs.inc)
    U8 curse{};                                       // 自身异常诅咒 equipped (RelicCurse.inc: curse::RotKin... curse::Mad)
    U32 schoolMask{};                                 //  魔法学派／祷告信仰 bitmask (bits 0..13 -> 1263200..1263213)
    U8 stamCopies[8]{};                               // 提升〈武器大类〉的攻击力: copies per class (精力消耗 while one is in hand, RelicClassStamina.inc)
    U32 treeN{}, treeOnceN{};   //  记录: ids[0..treeN) and once[0..treeOnceN) are the 天赋树's, the rest the relics' (WantFrom)
    U32 once[64]{}; U32 onceN{};   // 自制 game lines' SpEffects that don't stay on: put on once (as the native relic controller)
    void add(U32 id) noexcept { for (U32 i = 0; i < n; ++i) if (ids[i] == id) return; if (n < 192) ids[n++] = id; }
    void addOnce(U32 id) noexcept { for (U32 i = 0; i < onceN; ++i) if (once[i] == id) return; if (onceN < 64) once[onceN++] = id; }
};
// 天赋树: the nodes of the local hero's tree that hang a game relic effect (AttachEffect ids, Abyss sends them with
// OpTree; not saved - Abyss sends again). They go on as 自制 game lines do, before the relics, and no relic switch stops them.
// An entry with bit 31 set is a bare SpEffect id (a node with no relic line behind it, e.g. 淬毒匕首 7500200): kept on as is.
struct Tree { int hero{-1}; U32 ae[64]{}; U32 n{}; };   // 64 (the 出击 rows Abyss keeps on ride here too)
inline Tree tree{};
inline std::atomic<U32> treeSeq{};
inline void Compute(int hero, Want& w, bool weaponBound = false) noexcept {
    w = Want{};
    if (hero < 0 || hero >= kHeroes) return;
    const U32* e = store.equip[hero][store.active[hero] % kVessels];
    int natGrade[kLines]{}; U8 natVar[kLines]{}; U8 condN[kLines]{}; U8 hksN[kLines]{}; int condV2[kLines]{};
    std::int16_t condC[kLines][6]{};   // each copy's value (x2), for the 相乘 lines
    int sum2[kAxes]{}; int copies[kAxes][6]{}; U8 copyN[kAxes]{};
    int excl[50]{}; U32 exclN = 0;   // exclusivityIds taken by tree nodes and 自制 game lines
    auto axisAdd = [&](int ax, int v2) { if (kAxis[ax].kind == AxSum) sum2[ax] += v2; else if (copyN[ax] < 6) copies[ax][copyN[ax]++] = v2; };
    // a game line: as the game's relic controller - passives only, its hero bits, first of an exclusivityId
    auto gameLine = [&](unsigned k) {
        if (k >= relic_custom::kRows) return;
        const relic_custom::Row& c = relic_custom::kRow[k];
        if (!(c.heroes >> hero & 1)) return;
        if (c.excl >= 0) { bool seen = false; for (U32 x = 0; x < exclN; ++x) seen |= excl[x] == c.excl; if (seen) return; if (exclN < 50) excl[exclN++] = c.excl; }
        for (int x = 0; x < 3; ++x) if (c.sp[x]) { if (c.once >> x & 1) w.addOnce(c.sp[x]); else w.add(c.sp[x]); }
    };
    if (tree.hero == hero) for (U32 i = 0; i < tree.n; ++i) {
        if (tree.ae[i] >> 31) {
            const U32 sp = tree.ae[i] & 0x7fffffffu;
            if (::style::PickBit(sp)) continue;   // 潜在能力倾向: no row behind it, OpTree gave it to StyleLean.h
            // Keep the 2101 tree roots on the player only in legacy expeditions.
            // Payloads belong to the equipment controllers. Do not touch the four elements.
            if (weaponBound && sp >= 1262370u && sp <= 1262395u && (sp-1262370u)%5u == 0) continue;
            w.add(sp);
            if (const U32 child = school_odds::ChildEffect(sp)) w.add(child);
            if (const U32 first = school_odds::AllChildFirst(sp))
                for (U32 k = 0; k < school_odds::kAllChildren; ++k) w.add(first + k);
            w.schoolMask |= school_odds::EffectBit(sp);
            continue;
        }
        const int k = CustomIndex(tree.ae[i]); if (k >= 0) gameLine(static_cast<unsigned>(k));
    }
    w.treeN = w.n; w.treeOnceN = w.onceN;
    struct Feat { int li; U8 var, grade; }; Feat feat[18]{}; U32 featN = 0;   // 特色 don't stack - the best copy of each counts
    auto featAt = [&](int li, U8 var) -> Feat* { for (U32 x = 0; x < featN; ++x) if (feat[x].li == li && feat[x].var == var) return &feat[x]; return nullptr; };
    for (int s = 0; s < 6; ++s) {
        const Rec* r = Find(e[s]); if (!r || r->core || !Works(*r)) continue;
        for (int i = 0; i < 3; ++i) {
            const int li = r->line[i]; if (li < 0 || kLine[li].slot != 0) continue;
            Feat* f = featAt(li, r->var[i]);
            if (!f && featN < 18) { f = &feat[featN++]; *f = Feat{li, r->var[i], 0}; }
            if (f && r->grade > f->grade) f->grade = r->grade;
        }
    }
    // 血量偏低时，提升减伤率… (a 特色) - its 减伤 is one row per copy and the copies multiply, as the game's
    // 7012300 does; every copy counts (the regen part is still the best copy, kNat)
    static const int classAtk = LineIndex("NF-7330000");   // v67: its copies per class also lower stamina use (RelicClassStamina.inc)
    static const int shoot = LineIndex("NF-8340000"); U8 shootGrade = 0;
    static const int lowHp = LineIndex("NF-7012200"), lowHp2 = LineIndex("NF-7012300"); U32 lowHpN = 0;   // v65: 血量偏低时，提升减伤率 (NF-7012300) counts too
    for (int s = 0; s < 6; ++s) {
        const Rec* r = Find(e[s]); if (!r || r->core || !Works(*r)) continue;
        for (int i = 0; i < 3; ++i) {
            const int li = r->line[i];
            if (li <= -2) { gameLine(static_cast<unsigned>(-2 - li)); continue; }   // 自制
            if (li < 0) continue;
            const Line& L = kLine[li]; if (!L.impl) continue;
            if ((li == lowHp || li == lowHp2) && lowHpN < kLowHpDrN) ++lowHpN;
            if (li == shoot && r->grade > shootGrade) shootGrade = r->grade;
            if (li == classAtk && r->var[i] < kClassStamVars && w.stamCopies[r->var[i]] < 6) ++w.stamCopies[r->var[i]];
            if (L.slot == 0) { Feat* f = featAt(li, r->var[i]); if (!f || f->grade != r->grade) continue; f->grade = 0; }   // a later copy: skipped
            const int v2 = kVal2[li * 6 + r->grade - 1];
            switch (L.eff) {
            case EffNative: case EffTrigger: if (r->grade > natGrade[li]) { natGrade[li] = r->grade; natVar[li] = r->var[i]; } break;
            case EffCond: if (condN[li] < 6) { condC[li][condN[li]] = static_cast<std::int16_t>(v2); ++condN[li]; condV2[li] += v2; } break;   // the copies add up
            case EffHks: if (hksN[li] < 6) ++hksN[li]; break;   // k copies -> marker k (HKS puts on payload k = rate^k)
            case EffAxis: axisAdd(L.a, v2); break;
            case EffAxisSet: { const Range& st = kSet[L.a + r->var[i]]; for (U32 k = 0; k < st.n; ++k) axisAdd(kAxIdx[st.off + k], v2); break; }
            case EffRevive: w.revive = true; break;
            case EffOutpost: w.outpost = static_cast<U8>(w.outpost | 1u << L.a); break;
            case EffItem: { U8& g = L.a == 5 ? w.merchantGrade : L.a == 4 ? w.flaskCapGrade : L.a == 3 ? w.shopFreeGrade : L.a == 2 ? w.shopMoreGrade : L.a ? w.pickupGrade : w.regrantGrade; if (r->grade > g) g = r->grade; break; }
            case EffBubble: if (r->grade > w.bubbleGrade) w.bubbleGrade = r->grade; break;
            case EffFlaskBuff: if (r->grade > w.flaskGrade) w.flaskGrade = r->grade; break;
            case EffAllyDown: if (r->grade > w.allyGrade) w.allyGrade = r->grade; break;
            //the root also stays on for the run. Abyss's starter
            // stack keeps a root's payloads only while the root is carried; death / revive / a new day take it off, and only
            // the weapon's own tag (the last 附加) survived.
            case EffSortie2101: { const Range& rg = kNat[L.a + r->var[i] * 6 + r->grade - 1]; for (U32 k = 0; k < rg.n; ++k) { if (w.sortieN < 8) w.sortie[w.sortieN++] = kIds[rg.off + k]; w.add(kIds[rg.off + k]); } break; }
            default: break;
            }
        }
    }
    for (U32 k = 0; k < lowHpN; ++k) w.add(kLowHpDrRow + k);   // rows 1..n for n copies
    if (shootGrade) w.add(kShootDistRow + (shootGrade - 1u) / 2u);   // v74: I-II 30 %, III-IV 40 %, V-VI 50 %
    { static const int carry = LineIndex("NF-7050100"); if (carry >= 0) w.carryGrade = static_cast<U8>(natGrade[carry]); }
    { static const int aid = LineIndex("NF-item-support"); if (aid >= 0) w.aid = natGrade[aid] != 0; }
    { static const int cl[5] = {LineIndex("NF-curse-rot-kin"), LineIndex("NF-curse-blood"), LineIndex("NF-curse-frost"),   // bit k = curse k
                                LineIndex("NF-curse-sleep"), LineIndex("NF-curse-madness")};
      for (int k = 0; k < 5; ++k) if (cl[k] >= 0 && natGrade[cl[k]]) w.curse = static_cast<U8>(w.curse | 1u << k); }
    // C 塔与寺院 (native line): RelicOutpost.inc counts the towers and holds the chain rows; its marker 7060101 stays off
    // (common 1403 reads it once when the map's events start, before Core puts anything on)
    static const int towerLine = LineIndex("NF-outpost-resource-growth");
    if (towerLine >= 0 && natGrade[towerLine]) w.outpost = static_cast<U8>(w.outpost | 16u);
    for (U32 li = 0; li < kLines; ++li) {
        const Line& L = kLine[li];
        if (natGrade[li] && L.eff == EffTrigger) { const Trig& t = kTrig[L.a + natGrade[li] - 1]; if (t.trigger && w.trigN < 8) w.trig[w.trigN++] = t; }
        else if (natGrade[li] && static_cast<int>(li) != towerLine) { const Range& rg = kNat[L.a + natVar[li] * 6 + natGrade[li] - 1]; for (U32 k = 0; k < rg.n; ++k) w.add(kIds[rg.off + k]); }
        if (hksN[li]) { const Range& rg = kNat[L.a + hksN[li] - 1]; for (U32 k = 0; k < rg.n; ++k) w.add(kIds[rg.off + k]); }
        if (condN[li]) {
            const Cond& c = kCond[L.a];
            if (c.stacks == 2) {   // 相乘: a row set per copy (the j-th copy of a value has its own rows; the same tier shares them)
                U8 used[8]{};
                for (U32 j = 0; j < condN[li]; ++j)
                    for (U32 x = 0; x < c.nTot && x < 8; ++x) {
                        if (kCondTot[c.totOff + x] != condC[li][j]) continue;
                        if (used[x] < 6) { const U32 at = c.cloneOff + (x * 6 + used[x]++) * c.n; for (U32 k = 0; k < c.n; ++k) w.add(kIds[at + k]); }
                        break;
                    }
            } else if (c.nTot) {   // 相加: the copy for the largest total <= the sum of the copies (totals ascending)
                int t = -1; for (U32 x = 0; x < c.nTot; ++x) if (kCondTot[c.totOff + x] <= condV2[li]) t = static_cast<int>(x);
                if (t >= 0) for (U32 k = 0; k < c.n; ++k) w.add(kIds[c.cloneOff + static_cast<U32>(t) * c.n + k]);
            } else if (condN[li] >= 2 && c.stacks) for (U32 k = 0; k < c.n; ++k) w.add(kIds[c.cloneOff + (condN[li] - 2) * c.n + k]);
            else for (U32 k = 0; k < c.n; ++k) w.add(kIds[c.rootOff + k]);
        }
    }
    for (U32 ax = 0; ax < kAxes; ++ax) {
        const Axis& A = kAxis[ax];
        if (A.kind == AxSum && sum2[ax] > 0) {
            int t = sum2[ax]; if (A.cap2 > 0 && t > A.cap2) t = A.cap2;
            int best = -1; for (U32 i = 0; i < A.n; ++i) if (kAxVals[A.off + i] <= t) best = static_cast<int>(i);
            if (best >= 0) w.add(A.base + static_cast<U32>(best));
        } else if (A.kind == AxCopy) {
            int used[64]{};
            for (U32 c = 0; c < copyN[ax]; ++c) {
                for (U32 i = 0; i < A.n && i < 64; ++i) if (kAxVals[A.off + i] == copies[ax][c]) { if (used[i] < 6) w.add(A.base + i * 6 + static_cast<U32>(used[i]++)); break; }
            }
        }
    }
}

//  记录: what puts this SpEffect on: 1 the 天赋树, 2 a relic, 0 neither. An effect both hang is the tree's.
inline int WantFrom(const Want& w, U32 id) noexcept {
    for (U32 i = 0; i < w.n; ++i) if (w.ids[i] == id) return i < w.treeN ? 1 : 2;
    for (U32 i = 0; i < w.onceN; ++i) if (w.once[i] == id) return i < w.treeOnceN ? 1 : 2;
    for (U32 i = 0; i < w.sortieN; ++i) if (w.sortie[i] == id) return 2;
    for (U32 i = 0; i < w.trigN; ++i) if (w.trig[i].trigger == id) return 2;
    return 0;
}

// ---------------------------------------------------------------- native relics off (M0, kept as it was)
#include "RelicNativeOff.inc"
#include "RelicOldSale.inc"
#include "RelicEngine.inc"
#include "RelicOutpost.inc"
#include "RelicItems.inc"
#include "RelicShop.inc"
#include "RelicBuffs.inc"   // 泡泡盾, 自身辅助, 圣杯瓶随机增益
#include "RelicClassStamina.inc"   // 〈武器大类〉 in hand -> 精力消耗 row
#include "RelicCurse.inc"   // 自身异常诅咒 (毒箭, 鲜血, 深眠, 癫火)
#include "RelicLevels.inc"
#include "RelicSkillCharge.inc"   // 大量消耗绝招量表时技艺恢复 1 次，按量表降幅判定
#include "HpSkill.inc"
namespace runsave { inline U32 PublishedRun() noexcept; }
#include "RelicPeers.inc"
#include "Stormhawk.inc"
#include "Morgott.inc"
#include "HeroA.inc"
#include "PlayerHero.inc"
#include "RelicWeaponLevel.inc"   // weapons above the own level cap (苦行 金色)
#include "BlaiddSummon.inc"
#include "JumpCards.inc"
#include "GeneralAbilities.inc"
#include "AbilityBatch10.inc"
// flags outside the snapshot, through the game's own reader (RelicOutpost.inc guards it); ~0u: unreadable
inline U32 FlagMask(const U32* f, int n) noexcept {
    if (!outpost::abi.load()) return ~0u;
    const UP man = Read<UP>(imageBase + outpost::FlagManRva); if (!man) return ~0u;
    U32 m = 0;
    __try { for (int i = 0; i < n; ++i) if (outpost::On(man, static_cast<int>(f[i]))) m |= 1u << i; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return ~0u; }
    return m;
}
inline U32 NightlordMask() noexcept { return FlagMask(NightlordFlags, 10); }
inline U32 TableMask() noexcept { return FlagMask(TableFlags, 10); }
inline std::atomic<std::uint64_t> resultAt{};   // OpResult: the native result screen came up (0: not this run)
// first clear of 深渊 N: the 品阶 it unlocks (OpCleared, and a won 深渊 run before its own roll); caller holds Exclusive
inline bool Unlock(int depth) noexcept {
    const int g = depth >= 12 ? 6 : depth >= 9 ? 5 : depth >= 7 ? 4 : depth >= 4 ? 3 : depth >= 1 ? 2 : 1;
    if (g <= store.unlocked) return false;
    Log("RELIC_UNLOCK|depth=%d|grade=%u->%d", depth, store.unlocked, g); store.unlocked = static_cast<U8>(g); store.dirty = true;
    return true;
}

// ---------------------------------------------------------------- sortie: 出击时武器附加 (stateInfo 2101) before the carry
inline bool StartAdd(void* actor, U32 id) noexcept {
    __try { Fn<void(__fastcall*)(void*, int, U32)>(AddRva)(actor, static_cast<int>(id), 0x10); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_SORTIE_EXCEPTION|id=%u|native_carry_still_called", id); return false; }
}
inline void __fastcall StartHook(void* actor) noexcept {
    const UP chr = reinterpret_cast<UP>(actor);
    items::NoteStacks(chr && chr == LocalPlayer());   // the stacks this 0x673AF0 lays down, for 定时补给
    if (!chr || chr != LocalPlayer()) return;
    Want w; { Shared l; if (!store.loaded) return; const int hero = Hero(); if (hero < 0) return; Compute(hero, w); }
    // 0x673AF0 sizes and grants the stacks now. The first live Tick only runs after the resupply snapshot.
    items::PublishCarry(w.carryGrade, "grant");
    if (ReadRewardMap() == lottery::kHubMap) return;
    for (U32 i = 0; i < w.sortieN; ++i) {
        if (Has(chr, w.sortie[i]) || !StartAdd(actor, w.sortie[i])) continue;
        if (startLogs.fetch_add(1) < 40) Log("RELIC_SORTIE_2101|id=%u|now=%u|before_673AF0", w.sortie[i], unsigned(Has(chr, w.sortie[i])));
    }
}

void OrbPicked() noexcept { if (eng::run.live) eng::orbPicks.fetch_add(1, std::memory_order_relaxed); }   // declared above PassiveChoiceHook
bool Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    (void)PrepareNativeOff(patches);
    (void)PrepareOldSale();
    FirstBackup();   // before the game reads a save
    eng::Prepare(memory, start, patches);
    outpost::Prepare();
    shop::Prepare();
    items::Prepare(memory, start, patches);
    levels::Prepare(memory, start, patches);
    wlv::Prepare(memory, start, patches);
    if (ExactGuard(GateRva, GateBytes, 7)) { Patch p; p.address = imageBase + GateRva; p.before = {0xBA, 0x18, 0, 0, 0}; p.after = {0xBA, 0, 0, 0, 0}; patches.push_back(p); gate = true; }
    bool clean = true; for (UP i = 0; i < RelayLimit; ++i) clean &= memory[RelayOffset + i] == 0;
    if (clean && ExactGuard(StartCallRva, StartCallBytes, sizeof StartCallBytes) && ExactGuard(AddRva, AddBytes, sizeof AddBytes)) {
        Code c;
        c.bytes({0x51}); c.bytes({0x48, 0x83, 0xEC, 0x20});
        c.bytes({0x48, 0xB8}); c.u64(reinterpret_cast<UP>(&StartHook)); c.bytes({0xFF, 0xD0});
        c.bytes({0x48, 0x83, 0xC4, 0x20}); c.bytes({0x59});
        c.absolute(imageBase + CarryRva);
        if (c.b.size() <= RelayLimit) {
            memcpy(memory + RelayOffset, c.b.data(), c.b.size());
            auto p = JumpPatch(imageBase + StartCallRva + 3, StartCallBytes + 3, 5, start + RelayOffset);
            if (p.address) { p.after[0] = 0xE8; patches.push_back(p); startHook = true; }
        }
    }
    removeOk = sinner_native::Same(sinner_native::RemoveEffectRva, sinner_native::RemoveEffectBytes, sizeof sinner_native::RemoveEffectBytes);
    creditOk = ExactGuard(CreditRva, CreditBytes, sizeof CreditBytes) || Read<U8>(imageBase + CreditRva) == 0xE9;   // Abyss MinHooks it (passthrough unless armed)
    sigilOk = ExactGuard(SigilRva, SigilBytes, sizeof SigilBytes);
    refreshOk = ExactGuard(RefreshRva, RefreshBytes, sizeof RefreshBytes);
    rng.Seed();
    Log("RELIC_PREPARE|v1|native_relic_gate=%u|start_hook=%u|remove=%u|credit=%u|old_sale=%u|sigil=%u|outpost=%u|refresh=%u|lines=%u|axes=%u|base=%u|span=%u", unsigned(gate.load()), unsigned(startHook.load()), unsigned(removeOk.load()), unsigned(creditOk.load()), unsigned(saleAbi.load()), unsigned(sigilOk.load()), unsigned(outpost::abi.load()), unsigned(refreshOk.load()), kLines, kAxes, kBase, kSpan);
    return true;
}

// ---------------------------------------------------------------- settlement (结算)
struct SettleRow { int row; float e[4]; };
inline constexpr SettleRow Settle[] = {{1000, {2, 2.5f, 4, 5.7f}}, {5100, {3.5f, 7.5f, 8.5f, 9.5f}}, {5200, {4.5f, 9.5f, 9.5f, 10.5f}},
                                       {5300, {4.5f, 9.5f, 10.5f, 11.5f}}, {5400, {5.5f, 11.5f, 11.5f, 12.5f}}, {5500, {6.5f, 11.5f, 12.5f, 13.5f}}};
inline int TierOf(int mode, int level) noexcept {
    if (mode == 2) return level <= 0 ? 1 : level <= 3 ? 2 : level <= 6 ? 3 : level <= 8 ? 4 : level <= 11 ? 5 : 6;
    if (mode == 1) return level <= 2 ? 2 : level <= 4 ? 3 : 4;
    return 1;
}
inline const SettleRow& RowOf(int mode, int level) noexcept {
    if (mode == 2) return Settle[5];
    if (mode == 1) return Settle[level < 1 ? 1 : level > 5 ? 5 : level];
    return Settle[0];
}
inline int GradeFor(int tier) noexcept { const int h = tier < Unlocked() ? tier : Unlocked(); return h <= 1 ? 1 : rng(100) < 30 ? h : h - 1; }
// 夜王特色词条 (nightlordLines, same order as NightlordFlags): ids + the variant for 〈〉 lines
struct NlLine { const char* fid; int var; };
inline constexpr NlLine Nightlord[10][3] = {
    {{"NF-hit-stamina", 0}, {"NF-7120000", 1}, {nullptr, 0}},
    {{"NF-7040200", 0}, {"NF-critical-cycle", 0}, {"NF-6035100", 0}},
    {{"NF-6610500", 0}, {"NF-7120000", 5}, {"NF-6600000", 0}},
    {{"NF-6610400", 0}, {"NF-item-support", 0}, {"NF-7050100", 0}},
    {{"NF-economy", 0}, {"NF-fp-rest-madness", 0}, {nullptr, 0}},
    {{"NF-6610600", 0}, {"NF-7150000", 0}, {"NF-6160000", 0}},
    {{"NF-7260700", 0}, {"NF-6260000", 0}, {nullptr, 0}},
    {{"NF-7035700", 0}, {"NF-7035800", 0}, {"NF-10002", 0}},
    {{"NF-7006600", 0}, {"NF-7006700", 0}, {"NF-passive-fp", 0}},
    {{"NF-damage-trigger-rot-enchant", 0}, {"NF-7260900", 0}, {"NF-7037700", 0}},
};
// 夜王那件: grade H, one of this nightlord's lines (only ones H can roll), its colour; the rest random
inline bool RollNightlord(Rec& r, int nl, int grade) noexcept {
    int cand[3]; int n = 0;
    for (const auto& x : Nightlord[nl]) { if (!x.fid) continue; const int li = LineIndex(x.fid); if (li >= 0 && kLine[li].impl && ((kLine[li].grades >> (grade - 1)) & 1)) cand[n++] = li; }
    if (!n) return false;
    const int li = cand[rng(n)]; const Line& L = kLine[li];
    for (int t = 0; t < 40; ++t) {
        if (!Roll(r, grade, L.slot == 0 ? L.colour : -1, -1)) continue;
        int var = 0; for (const auto& x : Nightlord[nl]) if (x.fid && LineIndex(x.fid) == li) var = x.var;
        if (L.slot == 0) { r.line[0] = static_cast<int16_t>(li); r.var[0] = static_cast<U8>(var < L.nvar ? var : 0); }
        else { if (r.line[2] == li) continue; r.line[1] = static_cast<int16_t>(li); r.var[1] = static_cast<U8>(var < L.nvar ? var : 0); }
        if (Legal(r)) return true;
    }
    return false;
}
struct Run {
    U8 raider{}; bool raiderPulse{}, raiderDirty{}; UP raiderChr{}; ULONGLONG raiderCheck{};
    bool on{}, live{}; int maxDay{}; U32 nlStart{~0u}, nlNow{}; int mode{}, level{}; std::uint64_t liveAt{};
    bool armed{}, settled{}; U8 end{};   // armed: 7595 / 7596 seen off this run; end 1 won 2 lost
    std::uint64_t endAt{}; U32 tableStart{~0u};
};
inline Run run{};

// 百战不殆: the expedition owns the count. A character's row is only its current projection.
// The short, owner-only pulse is emitted once per enhanced Retaliate by c0000.hks.
constexpr U8 RaiderNext(U8 level, bool hit, bool prev) noexcept {
    return U8(level + ((hit && !prev && level < 50) ? 1 : 0));
}
static_assert(RaiderNext(0,true,false)==1 && RaiderNext(1,true,true)==1 &&
              RaiderNext(49,true,false)==50 && RaiderNext(50,true,false)==50 && RaiderNext(23,false,false)==23);
inline void RaiderFrame(UP chr, ULONGLONG now, bool hub) noexcept {
    if (!chr || chr != LocalPlayer() || !Live(chr)) return;
    if (hub && !run.raider && !run.raiderDirty) return;
    if (!hub && !run.live) return;
    if (now < run.raiderCheck && chr == run.raiderChr) return;
    run.raiderCheck = now + 100;
    const bool changed = chr != run.raiderChr;
    run.raiderChr = chr;
    constexpr U32 raiderGate[]{1264002,1264015};
    U8 on[2]{};
    if (!Present(chr,raiderGate,2,on,nullptr)) return;
    const bool hit = on[1]!=0;
    const U8 old = run.raider;
    if (hub) run.raider=0;
    else if (on[0] && !run.settled) run.raider=RaiderNext(old,hit,run.raiderPulse);
    run.raiderPulse=hit;
    if (old!=run.raider) Log("RAIDER_ENDURANCE|from=%u|to=%u|hub=%d",unsigned(old),unsigned(run.raider),int(hub));
    if (!changed && !old && !run.raider && !run.raiderDirty) return;
    const U32 target = !hub && on[0] && run.raider ? 1264015u + run.raider : 0;
    if (!changed && !run.raiderDirty && old==run.raider && target && Has(chr,target)) return;
    U32 ids[50]{}; U8 seen[50]{};
    for(U32 j=0;j<50;++j) ids[j]=1264016u+j;
    run.raiderDirty=true;
    if (!Present(chr,ids,50,seen,nullptr)) return;
    bool have=false;
    for(U32 j=0;j<50;++j) if(seen[j]){
        if(ids[j]==target) have=true;
        else { Remove(chr,ids[j],"raider-retire",true); if(Has(chr,ids[j])) return; }
    }
    if(target && !have) Apply(chr,target,"raider-endurance");
    run.raiderDirty=false;
}

// once per run: when it ends (won / lost, Tick), else at the hub
inline void Settlement(const char* why) noexcept {
    if (run.settled) return;
    run.settled = true;
    if (!run.live) { Log("RELIC_SETTLE|skipped|never_live|why=%s", why); return; }
    const bool won = run.end == 1;
    int progress = run.maxDay < 1 ? 0 : run.maxDay > 3 ? 3 : run.maxDay;
    int nl = -1;
    if (run.nlStart != ~0u && run.nlNow != ~0u) { const U32 turned = run.nlNow & ~run.nlStart; for (int i = 0; i < 10; ++i) if (turned >> i & 1) { nl = i; break; } }
    if (won || nl >= 0) progress = 4;
    const SettleRow& row = RowOf(run.mode, run.level);
    const int tier = TierOf(run.mode, run.level);
    Exclusive l;
    if (won && run.mode == 2) Unlock(run.level);   // this clear's 品阶 counts for its own roll (Abyss's OpCleared comes later)
    store.settleN = 0;
    if (progress > 0) {
        const float e = row.e[progress - 1]; int count = static_cast<int>(e); if (rng(1000) < static_cast<int>((e - static_cast<float>(count)) * 1000)) ++count;
        for (int i = 0; i < count && store.settleN < 32; ++i) { Rec r{}; const int g = GradeFor(tier); for (int t = 0; t < 20; ++t) if (Roll(r, g, -1, -1)) { const U32 u = Add(r, true, true); if (u) store.settle[store.settleN++] = u; break; } }
        if (progress == 4) {
            Rec r{}; const int h = tier < Unlocked() ? tier : Unlocked();
            if (nl >= 0 && RollNightlord(r, nl, h)) { const U32 u = Add(r, true, true); if (u && store.settleN < 32) store.settle[store.settleN++] = u; }
            const int cores = run.mode == 2 ? (run.level >= 9 ? 3 : run.level >= 4 ? 2 : 1) : 1;
            // any engine; then one more of the engine worn this run (
            const int worn = eng::cur.e;
            for (int k = 0; k < (worn >= 0 ? 2 : 1); ++k) {
                Rec c{}; if (!RollCore(c, cores, k ? worn : -1)) continue;
                const U32 u = Add(c, true, true); if (u && store.settleN < 32) store.settle[store.settleN++] = u;
                Log("RELIC_SETTLE_CORE|engine=%u|worn=%d|extra=%d|tunes=%d", unsigned(c.engine), worn, k, cores);
            }
        }
    }
    ++store.settleSeq; ++store.seq;
    Log("RELIC_SETTLE|why=%s|end=%u|mode=%d|level=%d|tier=%d|unlocked=%u|max_day=%d|nightlord=%d|nl_start=%x|nl_end=%x|table=%x->%x|progress=%d|row=%d|relics=%u", why, run.end, run.mode, run.level, tier, store.unlocked, run.maxDay, nl, run.nlStart, run.nlNow, run.tableStart, TableMask(), progress, row.row, store.settleN);
    if (store.dirty) Save();
}

// ---------------------------------------------------------------- per-frame (Core bridge tick, game thread)
struct State {
    UP player{}; bool hub{true}, dying{}, fired{}, charge{}; U8 legal{}; int day{-1};
    std::uint64_t hubAt{}, lastPoll{}, nextApply{}, lastHubCheck{}, lastBeat{}, nearAt{}, lastRevive{}, lastWait{}, sortieAt{}, lastSave{}, loadTry{}, inboxAt{}, auditAt{};
    U32 failStreak{}, revives{}, seenSeq{}, seenTree{}, readyTries{}; int hero{-2}; bool sortieChecked{}, readyRejected{}, loadWaitLogged{}, wornSwept{}, wantNew{};
    Want want{}; U32 applied[192]{}; U32 appliedN{};
    std::uint64_t stuckCheck{}, stuckAt[192]{}; U32 stuckId[192]{};   // A1: on but never active (see the main loop)
    std::uint64_t dupCheck{};   // diag: copies of relic rows (DupScan)
    U32 onceDone[64]{}; U32 onceN{}; int onceDay{-2}, onceHero{-3};   // 自制 once-lines put on since the last reset
    struct TrigOn { Trig t{}; bool on{}; std::uint64_t until{}; U32 fired{}; } trig[8]{}; U32 trigN{};
};
inline State st{};
#include "RelicRunSave.inc"

// The weapon alone carries the ailments. Only the compatibility
// decision for receiving an old client's weapon has to outlive the last drop.
// Keep one local positive witness keyed like runsave::RerollTick. No loadout,
// handles or talents in this record, no change to the v7 file or peer traffic.
namespace starter_format {
struct Witness { U32 magic{}, key{}; std::uint64_t stamp{}; };
static_assert(sizeof(Witness)==16);
inline bool bound{}, tried{}, saved{};
inline ULONGLONG retry{};
inline Witness Current(UP data) noexcept {
    const UP rg=runsave::AscResult(data);
    if (!rg) return {};
    return {0x314d4153u, ::Read<U32>(rg+0x14), ::Read<std::uint64_t>(rg+0x18)};
}
inline bool Match(const Witness& current,const Witness& old) noexcept {
    return current.stamp && current.magic==old.magic && current.stamp==old.stamp && current.key==old.key;
}
inline bool Evidence(Witness current, bool write) noexcept {
    wchar_t p[1100]{};
    if (!current.stamp || !runsave::Path(p)) return false;
    wchar_t* q=wcsrchr(p,L'\\');
    if (!q) return false;
    wcscpy_s(q,1100u-static_cast<size_t>(q-p),L"\\EldenNR-StarterFormat.bin");
    HANDLE h=CreateFileW(p,write?GENERIC_WRITE:GENERIC_READ,FILE_SHARE_READ,nullptr,
                         write?CREATE_ALWAYS:OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    DWORD n=0; Witness old{};
    const BOOL ok=write?WriteFile(h,&current,sizeof(current),&n,nullptr):ReadFile(h,&old,sizeof(old),&n,nullptr);
    CloseHandle(h);
    return ok && n==sizeof(current) && (write || Match(current,old));
}
inline int Mode(UP data,int proof) noexcept {
    const auto mod=GetModuleHandleW(L"EldenNR-Abyss.dll");
    using Api=int(__cdecl*)(UP,int);
    const auto fn=mod?reinterpret_cast<Api>(GetProcAddress(mod,"EldenNR_StarterRunV1")):nullptr;
    return fn?fn(data,proof):0;
}
inline void Reset() noexcept {
    Mode(0,-1);
    if (bound) ++treeSeq;
    bound=tried=saved=false; retry=0;
}
inline void Observe(UP data,ULONGLONG now) noexcept {
    if (bound && saved) return;
    const Witness current=Current(data);
    if (!bound && !tried && current.stamp) { tried=true; saved=Evidence(current,false); }
    if (!bound && Mode(data,saved?1:0)==1) {
        bound=true; ++treeSeq;
        Log("RELIC_STARTER_WEAPON|bound=1|resume=%u",unsigned(saved));
    }
    if (bound && !saved && current.stamp && now>=retry) {
        saved=Evidence(current,true);
        retry=now+5000;
        if (!saved) Log("RELIC_STARTER_WEAPON|format_save_failed");
    }
}
} // namespace starter_format

// triggers with a cooldown (绝招命中回血 10 s, 出血连锁 3 s): the sentinel row (the heal / the bullet spawn) shows the
// trigger fired; Core takes the trigger off at once (checked every frame) and puts it back when the cooldown is over.
inline void TrigSync(UP chr, const Want& w) noexcept {
    for (U32 i = 0; i < st.trigN; ++i) {
        bool keep = false; for (U32 k = 0; k < w.trigN; ++k) keep |= w.trig[k].trigger == st.trig[i].t.trigger;
        if (!keep) { if (Has(chr, st.trig[i].t.trigger)) Remove(chr, st.trig[i].t.trigger, "unequipped"); st.trig[i] = st.trig[--st.trigN]; --i; }
    }
    for (U32 k = 0; k < w.trigN; ++k) {
        bool known = false; for (U32 i = 0; i < st.trigN; ++i) known |= st.trig[i].t.trigger == w.trig[k].trigger;
        if (!known && st.trigN < 8) { st.trig[st.trigN] = {}; st.trig[st.trigN++].t = w.trig[k]; }
    }
}
inline void TrigFrame(UP chr, std::uint64_t now) noexcept {
    for (U32 i = 0; i < st.trigN; ++i) {
        auto& x = st.trig[i];
        if (!x.on || !Has(chr, x.t.sentinel)) continue;
        Remove(chr, x.t.trigger, "cooldown", true); x.on = false; x.until = now + x.t.ms;
        if (++x.fired <= 20 || x.fired % 50 == 0) Log("RELIC_TRIGGER|trigger=%u|sentinel=%u|fired=%u|cooldown_ms=%u", x.t.trigger, x.t.sentinel, x.fired, x.t.ms);
    }
}
inline void TrigPoll(UP chr, std::uint64_t now) noexcept {
    for (U32 i = 0; i < st.trigN; ++i) {
        auto& x = st.trig[i];
        if (!x.on && now < x.until) continue;
        if (!Has(chr, x.t.trigger)) Apply(chr, x.t.trigger, x.on ? "trigger_missing" : "trigger_ready", true);
        x.on = Has(chr, x.t.trigger);
    }
}
inline void TakeOffAll(UP chr, const char* why) noexcept {
    for (U32 i = 0; i < st.trigN; ++i) if (Has(chr, st.trig[i].t.trigger)) Remove(chr, st.trig[i].t.trigger, why, true);
    st.trigN = 0;
    U32 n = 0; for (U32 i = 0; i < st.appliedN; ++i) if (Has(chr, st.applied[i])) { Remove(chr, st.applied[i], why); ++n; }
    if (Has(chr, ReviveReady)) Remove(chr, ReviveReady, why);
    st.appliedN = 0; if (n) Log("RELIC_TAKE_OFF|why=%s|removed=%u", why, n);
}
inline constexpr U32 ReviveGoods = 700;
constexpr bool SpentReady(bool charge, bool dying, int goods) noexcept { return !charge && !dying && goods == 0; }
static_assert(SpentReady(false, false, 0) && !SpentReady(false, false, 1) && !SpentReady(false, false, -1) && !SpentReady(true, false, 0) && !SpentReady(false, true, 0));
inline void NearDeath(UP chr, std::uint64_t now) noexcept {
    bool dyingNow = false; U8 o = 0; const U32 id = ReviveReady; if (!Present(chr, &id, 1, &o, &dyingNow)) return;
    if (dyingNow && !st.dying) { st.dying = true; st.nearAt = now; st.revives = 0; Log("RELIC_NEAR_DEATH|charge=%u|day=%d|hp=%d", unsigned(st.charge), st.day, Hp(chr)); if (st.charge) { st.charge = false; st.fired = true; } }
    else if (!dyingNow && st.dying) { st.dying = false; Log("RELIC_NEAR_DEATH_END|ms=%llu|fired=%u|applied=%u", now - st.nearAt, unsigned(st.fired), st.revives); st.fired = false; }
    if (st.dying && st.fired && st.revives < 8 && (st.revives == 0 || now - st.lastRevive >= 250)) { st.lastRevive = now; ++st.revives; Apply(chr, ReviveTrigger, "near_death"); }
}
// 圆桌: the equipped relics' staying
// SpEffects and their triggers go on in the roundtable as the game's own relics did, within half a second of a change; the
// run-only parts (据点, 商店, 道具, 泡泡盾, 圣杯瓶, 自动复苏, 核心遗物, once-lines) still wait for a run. The tree's go on too
// (执行者's 玛莲妮亚 picks and node markers show their stance; 追踪者's 追斩 node works on the sparring ground) - all
// of it is Compute's list, the same as in a run.
// These are saveCategory 10 rows: they stay in the game's save, and the character is rebuilt between the roundtable and a run,
// so a list in memory loses them. store.worn (the relic file) keeps every row Core has put on; here, and when a run goes live,
// whatever of it nothing wants any more comes off (WornSweep).
inline void WornAdd(const Want& w) noexcept {   // store.worn takes in every row w puts on
    Exclusive l; bool grew = false;
    auto add = [&](U32 id) { if (!id || store.worn.size() >= 512) return; for (U32 x : store.worn) if (x == id) return; store.worn.push_back(id); grew = true; };
    for (U32 i = 0; i < w.n; ++i) add(w.ids[i]);
    for (U32 i = 0; i < w.trigN; ++i) add(w.trig[i].trigger);
    if (grew) store.dirty = true;
}
inline bool Wants(const Want& w, U32 id) noexcept {
    for (U32 k = 0; k < w.n; ++k) if (w.ids[k] == id) return true;
    for (U32 k = 0; k < w.trigN; ++k) if (w.trig[k].trigger == id) return true;
    return false;
}
// what Core put on (this session or an earlier one) that w doesn't want: off, and out of the list once it is gone
inline U32 WornSweep(UP chr, const Want& w, const char* why) noexcept {
    std::vector<U32> v; { Shared l; v = store.worn; }
    U32 off = 0; std::vector<U32> gone;
    for (U32 id : v) {
        if (Wants(w, id)) continue;
        if (Has(chr, id)) { Remove(chr, id, why); ++off; }
        if (!Has(chr, id)) gone.push_back(id);
    }
    if (!gone.empty()) {
        Exclusive l;
        store.worn.erase(std::remove_if(store.worn.begin(), store.worn.end(), [&](U32 id) { return std::find(gone.begin(), gone.end(), id) != gone.end(); }), store.worn.end());
        store.dirty = true;
    }
    return off;
}
inline Want hubWant{}; inline U32 hubSeq = 0, hubTreeSeq = 0; inline int hubHero = -2; inline U8 hubLegal = 0xFF; inline bool hubSwept = false;
inline void Hub(UP chr, std::uint64_t now) noexcept {
    TrigFrame(chr, now);   // every frame: a trigger that fired cools down
    skillcharge::Frame(chr);   // Track gauge drops at the Roundtable sparring ground as well as during expeditions.
    static std::uint64_t at = 0; if (now - at < 500) return; at = now;
    bool changed = false;
    { Shared l; const int hero = Hero();
      if (hubSeq != store.seq || hubTreeSeq != treeSeq.load() || hubHero != hero || hubLegal != legalRoom.load()) {
          hubSeq = store.seq; hubTreeSeq = treeSeq.load(); hubHero = hero; hubLegal = legalRoom.load(); Compute(hero, hubWant); changed = true;
          Log("RELIC_HUB_WANT|hero=%d|ids=%u|triggers=%u|tree=%u", hero, hubWant.n, hubWant.trigN, tree.hero == hero ? tree.n : 0u); IdList(false, hubWant.ids, hubWant.n);
      } }
    if (hubHero < 0 || hubHero >= kHeroes) return;   // not before the hero is known (an empty list would take everything off)
    const Want& w = hubWant;
    if (changed) items::PublishCarry(w.carryGrade, "hub");
    if (changed || !hubSwept) { hubSwept = true; const U32 off = WornSweep(chr, w, "hub_off"); if (off) Log("RELIC_HUB_OFF|removed=%u", off); }
    //  (灵火爆炸／血之献礼 worked unlit): the tree's rows from before store.worn (Core build7 .. this one)
    {   U8 on[tree_fx::kSavedN];
        if (Present(chr, tree_fx::kSaved, tree_fx::kSavedN, on, nullptr)) for (U32 i = 0; i < tree_fx::kSavedN; ++i)
            if (on[i] && !Wants(w, tree_fx::kSaved[i])) Remove(chr, tree_fx::kSaved[i], "hub_stale");
    }
    if (changed) { WornAdd(w); rowsync::TouchAll(chr, w.ids, w.n); }
    U8 have[192]{}; if (!Present(chr, w.ids, w.n, have, nullptr)) return;
    for (U32 i = 0; i < w.n; ++i) if (!have[i]) { hpfill::Batch(chr); Apply(chr, w.ids[i], "hub"); }
    TrigSync(chr, w); TrigPoll(chr, now);
}
inline void HubRefresh(UP chr) noexcept {   // OpStart, on the game thread
    refreshAsk = false;
    if (!refreshOk.load() || chr != LocalPlayer()) return;
    __try { Fn<void(__fastcall*)(UP)>(RefreshRva)(chr); Log("RELIC_HUB_REFRESH|done"); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_HUB_REFRESH|exception"); }
}
//  test diagnostic: the tree's markers next to what c0000.hks turns on from them; one line whenever the set changes.
inline constexpr U32 kTreeFxWatch[] = {
    1262500, 1262501, 1262502, 1262503, 1262504, 1262505, 1262506, 1262507, 1262508, 1262509, 1262510, 1262511, 1262512,
    1262513, 1262514, 1262515, 1262516, 1262517, 1267000, 1267001, 1267020, 1268000,
    7034400, 7034500, 7011700, 7500700, 7501100, 7501200, 9702804, 9702805, 9702806, 9791602, 9791603, 9791605,
    331800, 707072, 707073, 3198, 3318, 3148, 3158, 3183, 7172120, 707095};
inline void TreeFxWatch(UP chr, std::uint64_t now) noexcept {
    constexpr U32 n = sizeof kTreeFxWatch / sizeof kTreeFxWatch[0];
    static std::uint64_t at = 0; static U8 last[n]{}; static UP who = 0; static bool seen = false;
    if (now - at < 1000) return; at = now;
    U8 on[n]; if (!Present(chr, kTreeFxWatch, n, on, nullptr)) return;
    if (seen && who == chr && memcmp(on, last, n) == 0) return;
    seen = true; who = chr; memcpy(last, on, n);
    char b[512]; int k = sprintf_s(b, "TREE_FX|hub=%d|hero=%d|on=", int(quest::atHub.load()), Hero());
    for (U32 i = 0; i < n && k > 0 && k < 480; ++i) if (on[i]) k += sprintf_s(b + k, sizeof b - k, "%u,", kTreeFxWatch[i]);
    Log("%s", b);
}
void Tick(UP data, UP chr, std::uint64_t now) noexcept {
    if (chr == LocalPlayer()) hpfill::Frame(chr, now);   // before anything below may put a row on this frame
    // Before the hub return, store loading and run warmup. Nothing to clear
    // when the card leaves: the multiplier belongs to that exact node.
    if (chr && chr == LocalPlayer()) hp_skill::Frame(chr);
    morgott::Frame(chr && chr == LocalPlayer() ? chr : 0, now);
    hawk::Frame(chr && chr == LocalPlayer() ? chr : 0, now);
    general_v1::Frame(chr,now);
    jump_cards::Frame(chr && chr == LocalPlayer() ? chr : 0, now);
    hero_a::Frame(chr && chr == LocalPlayer() ? chr : 0, now);
    if (Live(chr)) TreeFxWatch(chr, now);
    if (!store.loaded) {
        if (now - st.loadTry < 1000) return; st.loadTry = now;
        Exclusive l;
        if (!LanePath(store.path)) { if (!st.loadWaitLogged) { st.loadWaitLogged = true; Log("RELIC_STORE|wait_steam"); } return; }
        AdoptOtherAccount(store.path);   // the save came from another account's folder, its relics did not
        Load();
        if (!store.loaded) return;   // retry via st.loadTry before any grants or writes
        TakeInbox(); Gift(); if (store.dirty) Save();
    }
    if (now - st.auditAt >= 1000) { st.auditAt = now; Exclusive l; Audit("tick", 512); }   // 签名: a record changed behind Core's back -> 自制
    if (sealLogDue) { Exclusive l; SealLog(); }   // why the 自制 ones are 自制 (each start, and when one turns)
    if (chr != st.player) { st.player = chr; buffs::Reset(); stam::Reset(); curse::Reset(); skillcharge::was = false; ab10::Reset(); hubSwept = false; st.wornSwept = false; st.appliedN = 0; st.trigN = 0; st.dying = st.fired = false; st.nextApply = 0; st.failStreak = 0; st.seenSeq = 0; st.hero = -2; st.onceN = 0; st.onceDay = -2; }
    TearTick(chr, now);   // 回忆任务：持有银色泪滴 = 标记 9760
    peers::s.info = run.on ? peers::PackRun(run.mode, run.level) : 0;
    const bool hubNow = quest::atHub.load();
    if (hubNow) HoldRoomRules(false);
    peers::Tick(now, hubNow != st.hub);   // refresh the owner on both transitions, even within the 100 ms tick
    wlv::Refresh(chr, !quest::atHub.load() && run.on, now);   // 武器使用等级：等级上限低于它时按上限算
    if (hubNow) {
        if (!st.hub) {
            starter_format::Reset();
            runsave::End();
            run.raiderCheck=0; RaiderFrame(chr,now,true);   // before the modules forget the run
            run_record::Hub();   // 记录: the list stays for the roundtable
            eng::Off(chr, "hub"); outpost::Off(chr); items::Off(); levels::Off(chr); shop::Off(); buffs::Off(chr); stam::Off(chr, "hub"); curse::Off(); ab10::Off(chr);
            TakeOffAll(chr, "hub");
            run.on = false; Settlement("hub"); run = Run{};
        }
        if (!st.hub || now - st.lastHubCheck >= 10000) { st.lastHubCheck = now; NativeRelicsOff("hub"); }
        if (!st.hub) st.hubAt = now;
        if (now - st.hubAt >= 8000) OldSale(now);   // 旧遗物 -> 暗痕, once per save lane
        st.hub = true; st.day = -1; st.charge = false; st.sortieChecked = false;
        if (now - st.inboxAt >= 1000) { st.inboxAt = now; Exclusive l; TakeInbox(); }   // 自制 (EldenNR-RelicMaker.exe)
        if (now - st.lastSave >= 2000) { Exclusive l; if (store.dirty) { st.lastSave = now; Save(); } }
        buffs::SpendGrace();   // the training ground: 命运武器 runs there too
        if (Live(chr)) { Hub(chr, now); curse::Frame(chr, hubWant.curse, now); ab10::Frame(data, chr, now, true); if (hubHero >= 0) stam::Poll(chr, hubWant, now); }   // the cost rows are on here too, so the payoffs are
        //  the roundtable / sparring ground swaps 能力倾向 too; the game re-sums only when their COUNT changes
        { static std::uint64_t classAt = 0; if (now - classAt >= 250) { classAt = now; levels::Class(chr, data); } }
        if (refreshAsk.load() && Live(chr)) HubRefresh(chr);
        return;
    }
    if (st.hub) {
        run_record::Expedition();   // 记录: a new list
        ab10::Off(chr); hubHero = -2; hubSwept = false; st.wornSwept = false;   // the roundtable's rows ride into the run; WornSweep sorts them out once it is live
        { Exclusive l; if (store.dirty) Save(); }
        st.hub = false; st.sortieAt = now; run = Run{}; run.on = true; resultAt = 0;
        { Shared l; run.mode = store.runMode; run.level = store.runLevel; }
        // the room's switches stay as they were at 出击 until the hub (peers::Tick took them this frame). Not before a
        // hub was seen: a Core that starts outside one has no switches from Abyss yet, so they keep following.
        HoldRoomRules(true);
        Log("RELIC_EXPEDITION|mode=%d|level=%d|hero=%d|legal_room=%u|hold=%u", run.mode, run.level, Hero(), unsigned(legalRoom.load()), unsigned(legalHold.load()));
    }
    {   // a member settles by the owner's mode / depth (peers::OwnerRunInfo)
        int m = 0, l = 0;
        if (!run.settled && peers::OwnerRunInfo(m, l) && (m != run.mode || l != run.level)) {
            Log("RELIC_RUN_FROM_OWNER|mode=%d|level=%d|was=%d/%d", m, l, run.mode, run.level); run.mode = m; run.level = l;
        }
    }
    RaiderFrame(chr,now,false);
    if (run.live && now - run.liveAt >= 3000) { TrigFrame(chr, now); buffs::Frame(chr); skillcharge::Frame(chr); curse::Frame(chr, st.want.curse, now); ab10::Frame(data, chr, now, false); }   // every frame: a multi-hit attack must not fire twice; a slow drink (0.1 s row)
    if (now - st.lastPoll < 250) return; st.lastPoll = now;
    const int dayNow = Day();
    if (!run.live) {   // nothing touches the player until the world is live (day flag + sane HP, then 3 s)
        if (!(dayNow >= 1 && Live(chr))) { if (now - st.lastWait >= 5000) { st.lastWait = now; Log("RELIC_WAIT|day=%d|hp=%d|since_ms=%llu", dayNow, Hp(chr), now - st.sortieAt); } return; }
        run.live = true; run.liveAt = now; run.nlStart = NightlordMask(); run.tableStart = TableMask();
        Log("RELIC_LIVE|day=%d|hp=%d|after_ms=%llu|nightlord_flags=%x|table_flags=%x", dayNow, Hp(chr), now - st.sortieAt, run.nlStart, run.tableStart);
    }
    starter_format::Observe(data, now);
    if (now - run.liveAt < 3000) return;
    if (!st.sortieChecked) { st.sortieChecked = true; NativeRelicsOff("sortie");
        {   // a client that comes back into a run has no st.want yet, and items::Start needs the 携带上限 grade
            Want w; bool known = false; { Shared l; const int hero = Hero(); if (store.loaded && hero >= 0) { Compute(hero, w); known = true; } }
            if (known) items::PublishCarry(w.carryGrade, "start");
        }
        eng::Start(data, Hero()); outpost::Start(); items::Start(data); levels::Start(); shop::Start(now); runsave::Start(now); ::style::TakeRelics(); }
    runsave::Tick(now);   // run id, comes-back restore, the 5 s keep
    if (dayNow > run.maxDay) run.maxDay = dayNow;
    { const U32 m = NightlordMask(); if (m != ~0u) { if (m != run.nlNow) Log("RELIC_NIGHTLORD_FLAGS|%x->%x|day=%d", run.nlNow, m, dayNow); run.nlNow = m; } }
    // the run ended: lost settles at once; won once its nightlord flag turns, the result screen is up (+2 s), or 25 s on
    if (!run.settled) {
        abyss_flag_abi::Snapshot s{};
        if (abyss_core_flags::SnapshotNow(s)) {
            const int won = Flag(s, 7595), lost = Flag(s, 7596);
            if (won == 0 && lost == 0) run.armed = true;   // the last run's result stays until a day goes live
            else if (run.armed && !run.end && (won == 1 || lost == 1)) {
                run.end = won == 1 ? 1 : 2; run.endAt = now;
                Log("RELIC_RUN_END|won=%d|lost=%d|day=%d|nightlord_flags=%x|table_flags=%x", won, lost, dayNow, run.nlNow, TableMask());
            }
        }
        const std::uint64_t rs = resultAt.load();
        const bool known = run.nlStart != ~0u && run.nlNow != ~0u && (run.nlNow & ~run.nlStart) != 0;
        if (run.end == 2) Settlement("lost");
        else if (run.end == 1 && (known || (rs && now >= rs + 2000) || now - run.endAt >= 25000)) Settlement(known ? "won" : rs ? "won_result" : "won_timeout");
    }
    eng::Tick(chr, data, dayNow, now);   // 核心遗物
    levels::Tick(chr, data);             // 等级上限、执行者标记
    // what the equipped relics want (recomputed when the store changes)
    { Shared l; const int hero = Hero(); if (st.seenSeq != store.seq || st.seenTree != treeSeq.load() || st.hero != hero || st.legal != legalRoom.load()) { st.seenSeq = store.seq; st.seenTree = treeSeq.load(); st.hero = hero; st.legal = legalRoom.load(); Compute(hero, st.want, starter_format::bound); st.wantNew = true; Log("RELIC_WANT|hero=%d|ids=%u|revive=%u|sortie=%u|triggers=%u|tree=%u", Hero(), st.want.n, unsigned(st.want.revive), st.want.sortieN, st.want.trigN, tree.hero == hero ? tree.n : 0u); IdList(false, st.want.ids, st.want.n); IdList(true, st.want.once, st.want.onceN); } }
    const Want& w = st.want;
    // Read the grace flag before buffs::Tick consumes it. This diagnostic never clears it or grants a heal.
    { static unsigned hpLogs = 0; static bool graceWasOn = false;
      if (hpLogs < 64) {
          const bool graceOn = shop::FlagOn(relic_cat::kGraceFlag);
          if (!st.wornSwept || (graceOn && !graceWasOn)) {
              ++hpLogs;
              Log("RELIC_HP_CHECK|entry=%u|grace=%u|level=%d|hp=%d/%d|pg=%d/%d/%d",
                  unsigned(!st.wornSwept), unsigned(graceOn), Read<int>(data + eng::kLevelOff, -1), hpfill::last.hp, hpfill::last.mx,
                  Read<int>(data + 0x10, -1), Read<int>(data + 0x14, -1), Read<int>(data + 0x18, -1));
          }
          graceWasOn = graceOn;
      } }
    if (!st.wornSwept) {   // live: the rows from the roundtable (or a session before) the run doesn't want come off; the ones it
        st.wornSwept = true;   // wants are Core's now, so the end of the run takes them off
        const U32 off = WornSweep(chr, w, "sortie_off");
        U8 on[192]{}; U32 kept = 0;
        if (Present(chr, w.ids, w.n, on, nullptr)) for (U32 i = 0; i < w.n; ++i) {
            if (!on[i]) continue;
            bool known = false; for (U32 k = 0; k < st.appliedN; ++k) known |= st.applied[k] == w.ids[i];
            if (!known && st.appliedN < 192) { st.applied[st.appliedN++] = w.ids[i]; ++kept; }
        }
        WornAdd(w); rowsync::TouchAll(chr, w.ids, w.n);   // rows that came through the load are on the copies only by Rows
        // Both all-school picks can contribute ten extra synced rows.
        U32 room[8 + 2 * school_odds::kAllChildren];
        const U32 roomN = RoomRows(chr, w.ids, w.n, room, U32(sizeof(room) / sizeof(room[0])));   // 潜在能力 has to reach the room
        for (U32 i = 0; i < roomN; ++i) { Remove(chr, room[i], "room"); Apply(chr, room[i], "room"); }
        Log("RELIC_SORTIE_WORN|removed=%u|kept=%u|want=%u|room=%u", off, kept, w.n, roomN);
    } else if (st.wantNew) { WornAdd(w); rowsync::TouchAll(chr, w.ids, w.n); }   // the run wants something new (a teammate's room switch, another hero)
    st.wantNew = false;
    TrigSync(chr, w); TrigPoll(chr, now);
    outpost::Tick(chr, w.outpost, now);
    runsave::KeepTuning(now);
    shop::Tick(chr, data, w.shopMoreGrade, w.shopFreeGrade, w.schoolMask, dayNow, now);   // 真随机货物／多出售／刷新商品／轮盘券／学派权重
    buffs::Tick(chr, data, w.bubbleGrade, w.flaskGrade, w.allyGrade, w.aid, now);  // 泡泡盾／自身辅助／圣杯瓶随机增益与援护／我方濒死
    buffs::LevelDown(chr, data, Has(chr, buffs::kLevelDownCard));                   //  潜在能力 等级降低时，提升攻击力
    stam::Poll(chr, w, now);                                                         // 〈武器大类〉 in hand: 精力消耗
    { static const int regrant = LineIndex("NF-levelup-regrant"), pickup = LineIndex("NF-pickup-extra");
      items::Tick(data, w.carryGrade, regrant, regrant >= 0 ? w.regrantGrade : 0, pickup, pickup >= 0 ? w.pickupGrade : 0,
                 now); }   // 定时补给: on the run's clock
    run_record::Clock(items::run.ms / 1000, dayNow);   // 记录: live from here (the starting kit is in), on the same clock
    items::FlaskTick(data, chr, w.flaskCapGrade, runsave::rs.decided);   // 圣杯瓶次数＋1
    items::MerchantTick(w.merchantGrade);                                 // 任务：流浪商人
    // take off what is no longer wanted
    for (U32 i = 0; i < st.appliedN;) {
        bool keep = false; for (U32 k = 0; k < w.n; ++k) keep |= w.ids[k] == st.applied[i];
        if (keep) { ++i; continue; }
        Remove(chr, st.applied[i], "unequipped"); st.applied[i] = st.applied[--st.appliedN];
    }
    // put on what is missing (died, revived, a new day, just equipped)
    U8 have[192]{}; if (!Present(chr, w.ids, w.n, have, nullptr)) return;
    // A1 safety net: a row that is on but stays inactive (state bits 0x80000003) for 10 s while alive comes off (every
    // copy) and goes on once more, so counting any node can never leave a relic dead after a death
    if (!st.dying && Live(chr) && now - st.stuckCheck >= 1000) {
        st.stuckCheck = now; U8 act[192]{};
        if (Present(chr, w.ids, w.n, act, nullptr, true)) for (U32 i = 0; i < w.n && i < 192; ++i) {
            const bool idle = have[i] && !act[i];
            if (st.stuckId[i] != w.ids[i] || !idle) { st.stuckId[i] = w.ids[i]; st.stuckAt[i] = idle ? now : 0; continue; }
            if (!st.stuckAt[i]) { st.stuckAt[i] = now; continue; }
            if (now - st.stuckAt[i] < 10000) continue;
            Remove(chr, w.ids[i], "stuck"); Apply(chr, w.ids[i], "stuck"); st.stuckAt[i] = 0;
        }
    }
    // diag: copies of every relic row, every 2 s (alive or not: deaths are where A1 piled them up)
    if (now - st.dupCheck >= 2000) { st.dupCheck = now; DupScan(chr, w.ids, w.n, w.once, w.onceN); }
    // 自制 once-lines: again after a reset (a kept-on SpEffect had to go back on, a new day, another hero), else only new ones
    { bool reset = dayNow != st.onceDay || st.hero != st.onceHero; for (U32 i = 0; i < w.n && !reset; ++i) reset = !have[i];
      if (reset) { st.onceDay = dayNow; st.onceHero = st.hero; st.onceN = 0; }
      for (U32 i = 0; i < w.onceN; ++i) {
          bool done = false; for (U32 k = 0; k < st.onceN; ++k) done |= st.onceDone[k] == w.once[i];
          if (done) continue;
          Apply(chr, w.once[i], "once", true);
          if (st.onceN < 64) st.onceDone[st.onceN++] = w.once[i];
      } }
    if (now >= st.nextApply) {
        bool rejected = false;
        for (U32 i = 0; i < w.n; ++i) {
            if (have[i]) continue;
            hpfill::Batch(chr);
            Apply(chr, w.ids[i], st.appliedN ? "missing" : "sortie");
            if (!Has(chr, w.ids[i])) rejected = true;
            bool known = false; for (U32 k = 0; k < st.appliedN; ++k) known |= st.applied[k] == w.ids[i];
            if (!known && st.appliedN < 192) st.applied[st.appliedN++] = w.ids[i];
        }
        if (rejected) { ++st.failStreak; const U32 s = st.failStreak < 4 ? st.failStreak : 4; std::uint64_t d = 1000ull << s >> 1; if (d > 10000) d = 10000; st.nextApply = now + d; if (st.failStreak == 1 || st.failStreak % 10 == 0) Log("RELIC_APPLY_REJECTED|streak=%u|retry_ms=%llu|day=%d", st.failStreak, d, dayNow); }
        else st.failStreak = 0;
    }
    // 陷入濒死时，自动复苏: once a day (7592..7594), as 赐福余光 (540155 ready / 540150 trigger)
    if (w.revive) {
        if (dayNow > 0 && dayNow != st.day) { st.day = dayNow; st.charge = true; st.readyTries = 0; st.readyRejected = false; Log("RELIC_REVIVE_DAY|day=%d", dayNow); }
        NearDeath(chr, now);
        if (st.charge && !st.readyRejected && !Has(chr, ReviveReady)) { Apply(chr, ReviveReady, "revive_ready"); if (!Has(chr, ReviveReady) && ++st.readyTries >= 3) { st.readyRejected = true; Log("RELIC_REVIVE_READY_REJECTED|trigger_still_armed"); } }
        else if (!st.charge && !st.dying && Has(chr, ReviveReady) && SpentReady(st.charge, st.dying, Count(LocalData(), ReviveGoods))) Remove(chr, ReviveReady, "revive_spent");
    }
    if (now - st.lastBeat >= 30000) { st.lastBeat = now; U32 on = 0; for (U32 i = 0; i < w.n; ++i) on += have[i]; Log("RELIC_HAVE|want=%u|have=%u|day=%d|hero=%d", w.n, on, dayNow, Hero()); }
}

// ---------------------------------------------------------------- exports for Abyss
inline U32 PollImpl(void* out, U32 cap) noexcept {
    Shared l;
    const U32 need = static_cast<U32>(sizeof(relic_api::Head) + (store.relics.size() + store.hist.size()) * sizeof(Rec));
    if (!out || cap < sizeof(relic_api::Head)) return need;
    auto* h = static_cast<relic_api::Head*>(out); memset(h, 0, sizeof *h);
    h->size = sizeof *h; h->version = 1; h->seq = store.seq; h->loaded = store.loaded ? 1 : 0;
    h->murk = Murk(); h->unlocked = static_cast<U8>(Unlocked()); h->misses = store.misses; { const int hero = Hero(); h->hero = static_cast<U8>(hero < 0 ? 0 : hero); }
    h->inRun = quest::atHub.load() ? 0 : 1; memcpy(h->active, store.active, sizeof h->active); memcpy(h->equip, store.equip, sizeof h->equip);
    h->drawSeq = store.drawSeq; h->drawN = store.drawN; memcpy(h->draw, store.draw, sizeof h->draw);
    h->settleSeq = store.settleSeq; h->settleN = store.settleN; memcpy(h->settle, store.settle, sizeof h->settle);
    h->price = kPrice;
    h->oldMurk = store.oldMurk; h->oldSold = store.oldSold; h->oldNotice = store.oldNotice;
    h->sigils = Sigils();
    h->legal = static_cast<U8>((legalLocal.load() & 3) | (legalRoom.load() & 3) << 2 | (legalFollow.load() ? relic_api::LegalFollow : 0) | (legalHold.load() ? relic_api::LegalHold : 0));
    h->guard = guardLocal.load(); h->guardRoom = guardRoom.load();
    h->guardFlags = U8((guardFollow.load() ? relic_api::LegalFollow : 0) | (legalHold.load() ? relic_api::LegalHold : 0));
    h->shopOn = shop::on.load(); h->shopFree = shop::freeLeft.load(); h->shopPaid = shop::paidLeft.load(); h->shopSeq = shop::seq.load();
    if (cap >= need) {
        h->count = static_cast<U32>(store.relics.size()); h->histN = static_cast<U32>(store.hist.size());
        Rec* o = reinterpret_cast<Rec*>(h + 1);
        if (h->count) memcpy(o, store.relics.data(), store.relics.size() * sizeof(Rec));
        if (!store.recast.empty())   // 重铸: the lines it may still change, over Why
            for (U32 i = 0; i < h->count; ++i)
                if (const auto it = store.recast.find(o[i].uid); it != store.recast.end()) o[i].pad = static_cast<std::uint16_t>((o[i].pad & 0xFFu) | unsigned(it->second) << relic_api::kRecastShift);
        if (h->histN) memcpy(o + h->count, store.hist.data(), store.hist.size() * sizeof(Rec));
    }
    return need;
}
inline int32_t RequestImpl(const relic_api::Req* q) noexcept {
    using namespace relic_api;
    if (!q || q->size != sizeof(Req) || q->n > 100) return Bad;
    if (q->op == OpGuard) {   // the startup preference is independent of loading a relic save
        if (!ValidGuard(q->a)) return Bad;
        const U8 g = U8(q->a);
        if (guardLocal.exchange(g) != g) Log("RELIC_GUARD_SWITCH|mine=%u|rarity=%d|seconds=%d", unsigned(g), GuardRarity(g), GuardSeconds(g));
        return Ok;
    }
    Exclusive l;
    if (!store.loaded) return NotLoaded;
    Audit("request");   // nothing (强化 above all) goes ahead on a record changed behind Core's back
    const bool hub = quest::atHub.load();
    int32_t res = Ok;
    switch (q->op) {
    case OpEquip: {
        if (!hub) return NotAllowed;
        const int h = q->a, v = q->b, s = q->c; if (h < 0 || h >= kHeroes || v < 0 || v >= kVessels || s < 0 || s >= kSlots) return Bad;
        U32* e = store.equip[h][v]; const U32 uid = q->n ? q->uid[0] : 0;
        if (uid) { const Rec* r = Find(uid); if (!r || !Safe(*r) || bool(r->core) != (s == kCoreSlot)) return NotAllowed;
            for (int k = 0; k < kSlots; ++k) if (k != s && e[k] == uid) e[k] = 0; }   // moved within the vessel (the page swaps with a second request)
        e[s] = uid; break;
    }
    case OpVessel: if (q->a < 0 || q->a >= kHeroes || q->b < 0 || q->b >= kVessels) return Bad; store.active[q->a] = static_cast<U8>(q->b); break;
    case OpFav: for (U32 i = 0; i < q->n; ++i) if (Rec* r = Find(q->uid[i])) { if (q->a) r->flags |= FlagFav; else r->flags &= static_cast<U8>(~FlagFav); } break;
    case OpSeen: for (U32 i = 0; i < q->n; ++i) if (Rec* r = Find(q->uid[i])) r->flags &= static_cast<U8>(~FlagNew); break;
    case OpSell: {
        if (!hub) return NotAllowed;
        U32 sold = 0, paid = 0;   // the list keeps its order: the page mirrors it; 自制 ones give no 暗痕
        auto gone = [&](const Rec& r) {
            if ((r.flags & FlagFav) || (r.core && r.grade == 0)) return false;   // blank 核心遗物 stay
            bool asked = false; for (U32 i = 0; i < q->n && !asked; ++i) asked = q->uid[i] == r.uid;
            if (!asked || Equipped(r.uid)) return false;
            if (!(r.flags & FlagMade)) ++paid;
            return true;
        };
        const size_t before = store.relics.size();
        store.relics.erase(std::remove_if(store.relics.begin(), store.relics.end(), gone), store.relics.end());
        sold = static_cast<U32>(before - store.relics.size());
        if (paid) Gain(static_cast<int>(paid) * SellPrice(kPrice));
        Log("RELIC_SELL|asked=%u|sold=%u|murk=%d", q->n, sold, Murk()); break;
    }
    case OpUpgrade: {
        if (!hub) return NotAllowed;
        Rec* r = q->n ? Find(q->uid[0]) : nullptr; if (!r || r->core || (r->flags & (FlagBad | FlagMade))) return Bad;
        const int to = q->a; if (to <= r->grade || to > Unlocked()) return NotAllowed;
        Rec up = *r; up.grade = static_cast<U8>(to); if (!Legal(up)) return NotAllowed;
        if (!Spend(UpgradeCost(kPrice, r->grade, to))) return NoMurk;
        Log("RELIC_UPGRADE|uid=%u|%u->%d|murk=%d", r->uid, r->grade, to, Murk()); r->grade = static_cast<U8>(to);
        store.seal[r->uid] = seal::Mem(*r); break;   // audited above: it was Core's
    }
    case OpRecast: {   // 重铸: free, that line once, any variant of it
        if (!hub) return NotAllowed;
        Rec* r = q->n ? Find(q->uid[0]) : nullptr; if (!r || r->core || (r->flags & FlagMade)) return Bad;
        const int s = q->a; if (s < 0 || s > 2) return Bad;
        const auto it = store.recast.find(r->uid); if (it == store.recast.end() || !((it->second >> s) & 1)) return NotAllowed;
        const int ln = r->line[s]; if (ln < 0 || ln >= static_cast<int>(kLines) || !StoredVarLine(kLine[ln].fid)) return Bad;
        if (q->b < 0 || q->b >= kLine[ln].nvar || q->b == r->var[s]) return Bad;
        Rec up = *r; up.var[s] = static_cast<U8>(q->b); if (Legal(*r) && !Legal(up)) return NotAllowed;
        Log("RELIC_RECAST|uid=%u|line=%d|fid=%s|%u->%d", r->uid, s, kLine[ln].fid, unsigned(r->var[s]), q->b);
        r->var[s] = static_cast<U8>(q->b); Check(*r);
        store.seal[r->uid] = seal::Mem(*r);   // audited above: it was Core's
        it->second = static_cast<U8>(it->second & ~(1u << s)); if (!it->second) store.recast.erase(it);
        break;
    }
    case OpDraw: {
        if (!hub) return NotAllowed;
        const int n = q->a == 10 ? 10 : 1; const int colour = q->b >= 0 && q->b < 4 ? q->b : -1, dir = -1;   // pools by colour only
        Ban ban; if (!ReadBan(q, ban)) { Log("RELIC_DRAW_BAN_REFUSED|n=%u", q->n); return Bad; }   //  排除
        if (StoreFull(static_cast<size_t>(n))) return Full;
        DrawPayment pay{PlayerData(), (DrawPrice(kPrice, colour >= 0, dir >= 0) + kBanMurk * BanPaid(ban, colour)) * n};
        if (!pay.pg || !creditOk.load() || Read<int>(pay.pg + 0xD0, -1) < pay.cost) return NoMurk;
        // Exclusive is held. Only the appended records, their seals and this small
        // amount of draw state can change. Keep existing unsaved edits intact.
        const auto size = store.relics.size();
        const auto uidBefore = store.nextUid, gotBefore = store.nextGot, seqBefore = store.seq;
        const auto misses = store.misses;
        const bool dirty = store.dirty;
        const auto previousN = store.drawN;
        U32 previous[10]; memcpy(previous, store.draw, sizeof previous);
        auto history = store.hist;
        const auto randomBefore = rng;
        store.drawN = 0;
        for (int i = 0; i < n; ++i) { Rec r{}; const int g = DrawGrade(); for (int t = 0; t < 30; ++t) if (Roll(r, g, colour, dir, ban.n ? &ban : nullptr)) { const U32 u = Add(r, true); if (u) store.draw[store.drawN++] = u; break; } }
        for (U32 i = 0; i < store.drawN; ++i) if (const Rec* r = Find(store.draw[i])) { Rec c = *r; c.flags &= static_cast<U8>(~(relic_api::FlagNew | relic_api::FlagFav)); store.hist.insert(store.hist.begin(), c); }
        if (store.hist.size() > kHistMax) store.hist.resize(kHistMax);
        if (store.drawN != static_cast<U32>(n) || !Save(&pay)) {
            bool rollback = !pay.charged;
            if (pay.charged && PlayerData() == pay.pg) {
                rollback = Read<int>(pay.pg + 0xD0, -1) >= 0 && Gain(pay.charged, pay.pg, true);
            }
            Log("RELIC_DRAW_FAILED|n=%d|got=%u|charged=%d|rollback=%d", n, store.drawN, pay.charged != 0, rollback);
            if (rollback) {
                while (store.relics.size() > size) {
                    store.seal.erase(store.relics.back().uid);
                    store.relics.pop_back();
                }
                store.nextUid = uidBefore; store.nextGot = gotBefore; store.seq = seqBefore;
                store.misses = misses; store.dirty = dirty; store.hist.swap(history);
                store.drawN = previousN; memcpy(store.draw, previous, sizeof previous);
                rng = randomBefore;
            } else {
                // A refund could not be confirmed. Never throw away paid records or
                // credit a replacement profile. The regular dirty-save path retries.
                store.dirty = true;
            }
            return Bad;
        }
        ++store.seq;
        ++store.drawSeq; Log("RELIC_DRAW|n=%d|colour=%d|dir=%d|ban=%d|paid=%d|got=%u|misses=%u|murk=%d", n, colour, dir, ban.n, BanPaid(ban, colour), store.drawN, store.misses, Murk()); return Ok;
    }
    case OpRunInfo: store.runMode = static_cast<U8>(q->a < 0 || q->a > 2 ? 0 : q->a); store.runLevel = static_cast<U8>(q->b < 0 ? 0 : q->b > 99 ? 99 : q->b);
        Log("RELIC_RUN_INFO|mode=%u|level=%u", store.runMode, store.runLevel); return Ok;
    case OpCleared: {
        if (!Unlock(q->a)) return Ok;
        break;
    }
    case OpSettleSeen: store.settleN = 0; break;
    case OpResult:
        if (!hub && !resultAt.load()) { resultAt = GetTickCount64(); Log("RELIC_RESULT_SCREEN|end=%u|settled=%u", run.end, unsigned(run.settled)); }
        return Ok;
    case OpOldSeen: store.oldNotice = 0; break;
    case OpSigil: {   // 为王之证 -> 暗痕 (小壶商店: 1 换 500)
        if (!hub) return NotAllowed;
        const int n = q->a, have = Sigils(), murk = Murk(); if (n <= 0 || n > 9999) return Bad;
        if (have < n) return NoSigil;
        if (murk < 0 || !creditOk.load()) return Bad;
        if (static_cast<long long>(murk) + static_cast<long long>(n) * kSigilMurk > 999999999) return Full;
        if (!SpendSigils(n)) { Log("RELIC_SIGIL_FAILED|n=%d|have=%d|abi=%u", n, have, unsigned(sigilOk.load())); return Bad; }
        Gain(n * kSigilMurk);
        Log("RELIC_SIGIL|n=%d|sigils=%d->%d|murk=%d->%d", n, have, Sigils(), murk, Murk());
        return Ok;
    }
    case OpShop: {   // 刷新商品 (in a run; Core does it on the next game tick)
        if (hub) return NotAllowed;
        const int32_t r = shop::Ask(PlayerData());
        Log("RELIC_SHOP_ASK|res=%d|free=%u|paid=%u", r, unsigned(shop::freeLeft.load()), unsigned(shop::paidLeft.load()));
        return r;
    }
    case OpStart: {   // the refresh itself waits for the hub tick (game thread)
        if (!hub) return NotAllowed;
        if (!refreshOk.load()) return Bad;
        refreshAsk = true; Log("RELIC_HUB_REFRESH_ASK");
        return Ok;
    }
    case OpTree: {
        Tree t{}; t.hero = q->a >= 0 && q->a < kHeroes ? q->a : -1; U32 unknown = 0;
        for (U32 i = 0; i < q->n; ++i) { const U32 u = q->uid[i]; if (u >> 31 ? !(u & 0x7fffffffu) : CustomIndex(u) < 0) { ++unknown; continue; } if (t.n < 64) t.ae[t.n++] = u; }
        if (t.hero == tree.hero && t.n == tree.n && !memcmp(t.ae, tree.ae, t.n * sizeof(U32))) return Ok;
        tree = t; ++treeSeq;
        { bool poison = false; for (U32 i = 0; i < t.n; ++i) poison |= t.ae[i] == (0x80000000u | ironeye_poison::InnateEffect); ironeye_poison::innateWanted.store(poison); }
        U32 pick = 0; if (t.hero >= 0) for (U32 i = 0; i < t.n; ++i) if (t.ae[i] >> 31) pick |= ::style::PickBit(t.ae[i] & 0x7fffffffu);
        ::style::picked.store(static_cast<U8>(pick), std::memory_order_relaxed);
        Log("RELIC_TREE|hero=%d|nodes=%u|unknown=%u|pick=%u", t.hero, t.n, unknown, pick);
        return Ok;
    }
    case OpLegal: {
        const U8 on = static_cast<U8>(q->a & 3);
        if (legalLocal.exchange(on) != on) Log("RELIC_LEGAL_SWITCH|mine=%u", unsigned(on));
        return Ok;
    }
    default: return Bad;
    }
    store.dirty = true; ++store.seq;
    // murk / unlocks at once (the game keeps its own murk); the rest with the hub tick
    if (hub && (q->op == OpSell || q->op == OpUpgrade || q->op == OpRecast || q->op == OpCleared)) Save();
    return res;
}
} // namespace relic_sys
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RelicPollV1(void* out, std::uint32_t cap) noexcept { return relic_sys::PollImpl(out, cap); }
extern "C" __declspec(dllexport) std::int32_t __cdecl EldenNR_RelicRequestV1(const relic_api::Req* q) noexcept { return relic_sys::RequestImpl(q); }
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RelicPeersV1(relic_api::Peer* out, std::uint32_t cap) noexcept { return relic_sys::peers::Export(out, cap); }
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_RelicStatsV1(relic_api::Stats* out, std::uint32_t cap) noexcept { return relic_sys::peers::ExportStats(out, cap); }   // 能力值
extern "C" __declspec(dllexport) void __cdecl EldenNR_TreeShareV1(const void* blob, std::uint32_t size) noexcept { relic_sys::peers::ShareTree(blob, size); }   //  天赋树 (查看 / 选角)
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_TreePeersV1(relic_api::TreePeer* out, std::uint32_t cap) noexcept { return relic_sys::peers::ExportTrees(out, cap); }
