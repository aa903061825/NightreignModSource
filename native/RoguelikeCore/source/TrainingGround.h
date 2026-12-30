#pragma once
// 训练场: the round table's training ground gets the F6 tools.
// The 训练用品 station's talk (m10 t607001000) opens Abyss's training page; the page asks Core here, Core does it on the
// game update. Only inside the training ground: the hub map (the world map's, N::Map; ReadRewardMap is 0xffffffff there,
// so use the world map), and the player without SpEffect 9621 ("non-combat area": m10
// event 1000002220 puts it on in the round table, 1000002221 takes it off in the training ground).
//   Weapon    the native choice reward of lot 24241000 (its CustomWeapon 11130000 row holds the chosen weapon's row for the
//             call), the packet then gets the affinity and the three AttachEffects (as F6's affix reward rewrite)
//   Talisman  dropped at the player's feet (as F6's talisman give)
//   Ability   the 潜在能力's SpEffect straight on the player (any level), off again one at a time / all; Core remembers what
//             it put on and takes it all off when the player leaves the training ground (no 训练场 ability into a run)

// the training ground's sparring dummy (c3850 38502100, ChrIns+0x68; fixed from +0x70 ChrType), else behind the player. One
//             that falls through the ground in its first 3 s goes back to that spot (Rescue); 深夜 1..5 =
//             the F6 depth effect (as F6's enemy tuning); deleted on 清除, on leaving the training ground, on a map change
// Abyss: EldenNR_TrainingRequestV1 (queue one request), EldenNR_TrainingPollV1 (inside / on the field / held / last result).
#include "TrainingCatalog.generated.h"
namespace core_services { bool RewardBusy() noexcept; }   // CoreServices.h
namespace training_ground {
namespace N = ::sinner_native;
namespace C = ::training_catalog;
enum Kind : U32 { KWeapon = 1, KTalisman, KAbilityAdd, KAbilityRemove, KAbilityClear, KEnemySpawn, KEnemyClear };
enum Result : U32 { RNone = 0, ROk = 1, RFailed = 2, ROutside = 3, RInvalid = 4 };
struct Request { U32 size, kind, serial, id, affinity, affix[3], chr, npc, think, count, level, drop[8], art; };
inline constexpr U32 kHeldMax = 128;
struct View { U32 size, inside, onField, serial, result, heldN; U32 held[kHeldMax][2]; };   // held: SpEffect id, count on the player
static_assert(sizeof(Request) == 4 * 22 && sizeof(View) == 4 * 6 + kHeldMax * 8);

inline constexpr U32 kNonCombat = 9621u, kMaxUnits = 24, kMaxBatch = 8;
inline constexpr U32 kTemplateLot = 24241000u, kTemplateCustom = 11130000u, kNone = 0xffffffffu;
inline constexpr std::uint64_t kInsideMs = 200, kPublishMs = 150, kBusyMs = 3000;

template<class T, size_t K> inline bool Has(const T (&a)[K], U32 v) noexcept {
    size_t lo = 0, hi = K; while (lo < hi) { const size_t m = (lo + hi) / 2; if (a[m] < v) lo = m + 1; else hi = m; }
    return lo < K && a[lo] == v;
}
inline bool KnownAbility(U32 id) noexcept {return Has(C::kAbilities,id)||pack_v1::Training(id);}
inline const C::Weapon* FindWeapon(U32 id) noexcept { for (const auto& w : C::kWeapons) if (w.id == id) return &w; return nullptr; }
inline const C::Enemy* FindEnemy(U32 chr, U32 npc, U32 think) noexcept {
    for (const auto& e : C::kEnemies) if (e.chr == chr && e.npc == npc && e.think == think) return &e; return nullptr;
}
// The SpEffect a 潜在能力 shows up as on the player (F6 DebugAbilityControl: 7500200 is 99832003 there).
inline U32 NodeId(U32 effect) noexcept { return effect == 7500200u ? 99832003u : effect; }

// ---- the queue (Abyss's thread) and the published view
inline SRWLOCK lock = SRWLOCK_INIT;
inline Request queue[16]{}; inline U32 qHead = 0, qSize = 0;
inline View published{};
inline std::atomic<U32> lastSerial{}, lastResult{};

// ---- game-thread state
struct Unit { UP world{}, actor{}; std::uint64_t handle{}, born{}, applied{}; U32 npc{}, desired{}, number{}; U8 phase{}, rescues{};   // phase 0 wait, 1 applied, 2 done
              N::Position home{}; float floor{}; };   // home = a point known to be free (the dummy's spot, else where the player stood), floor = the y it was put at
struct State {
    UP player{}, data{}; U32 map{}; bool inside{}, insideKnown{}, hubSkill{}, hubSword{}, hubHawk{}, hubMorgott{}; U8 hubHeroA{}, hubGough{}, hubClaw{}; U32 hubGeneral{}, hubPlayerHero{}, hubJump{}; std::uint64_t insideAt{}, publishAt{};
    Unit units[kMaxUnits]{}; U32 unitN{}, summons{};
    U32 effects[kHeldMax]{}; U32 effectN{};   // the 潜在能力 Core put on (catalog ids)
    Request busy{}; std::uint64_t busySince{}; bool waiting{};
};
inline State st{};
inline std::atomic<DWORD> updateThread{};
inline bool Inside() noexcept { return st.inside; }
inline bool listChanged = false;   // st.effects changed since the file was written (keep::Save)

inline bool Pop(Request& out) noexcept {
    AcquireSRWLockExclusive(&lock);
    const bool any = qSize != 0; if (any) { out = queue[qHead]; qHead = (qHead + 1) % 16; --qSize; }
    ReleaseSRWLockExclusive(&lock); return any;
}
inline void Done(const Request& q, Result r, const char* what) noexcept {
    lastResult.store(r, std::memory_order_relaxed); lastSerial.store(q.serial, std::memory_order_release);
    Log("TRAINING_RESULT|serial=%u|kind=%u|id=%u|result=%u|%s", q.serial, q.kind, q.id, unsigned(r), what ? what : "");
}

// ---- SpEffects on the player
template<class F> inline bool Walk(UP player, F f) noexcept {
    __try {
        const UP state = Read<UP>(player + 0x190); if (!state || Read<UP>(state + 0x10) != player) return false;
        U32 guard = 0;
        for (UP node = Read<UP>(state + 8); node; node = Read<UP>(node + 0x38)) { if (++guard > 4096) return false; f(Read<U32>(node + 8)); }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline U32 CountOn(UP player, U32 effect) noexcept { U32 n = 0; const U32 id = NodeId(effect); Walk(player, [&](U32 x) { if (x == id) ++n; }); return n; }
inline bool Apply(UP player, U32 effect) noexcept {
    __try { Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player), static_cast<int>(effect), false); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool RemoveAbi() noexcept { return N::Same(N::RemoveEffectRva, N::RemoveEffectBytes, sizeof N::RemoveEffectBytes); }
inline bool TakeOne(UP player, U32 effect) noexcept {
    if (!RemoveAbi()) return false;
    bool ok = false;
    __try { const UP state = Read<UP>(player + 0x190); ok = state && Fn<bool(__fastcall*)(void*, int)>(N::RemoveEffectRva)(reinterpret_cast<void*>(state), static_cast<int>(NodeId(effect))); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    if (ok) { ability_roots::ExplicitlyRemoved(player, effect); if (effect == 7500200u) ironeye_poison::ExplicitlyRemoved(player); }
    return ok;
}
inline U32 TakeAll(UP player, U32 effect) noexcept { U32 n = 0; while (n < 64 && TakeOne(player, effect)) ++n; return n; }
inline bool PracticeCard(UP player,U32 id) noexcept {
    if (!st.inside || st.player!=player || st.map!=lottery::kHubMap || N::Map()!=lottery::kHubMap) return false;
    for (U32 k=0;k<st.effectN;++k) if (st.effects[k]==id) return HasAbility(player,id);
    return false;
}
// 弹幕大师 (quest_master::Tiers): how far, 0..4
inline U32 MasterLevel(UP player) noexcept {
    for (U32 n = U32(quest_master::Tiers.size()); n; --n) if (CountOn(player, quest_master::Tiers[n - 1])) return n;
    return 0;
}
// 残影释放 (echo_release::Tiers): how far, 0..4
inline U32 EchoLevel(UP player) noexcept {
    for (U32 n = U32(echo_release::Tiers.size()); n; --n) if (CountOn(player, echo_release::Tiers[n - 1])) return n;
    return 0;
}
inline void Remember(U32 effect) noexcept {
    for (U32 i = 0; i < st.effectN; ++i) if (st.effects[i] == effect) return;
    if (st.effectN < kHeldMax) { st.effects[st.effectN++] = effect; listChanged = true; }
}
inline void Forget(U32 effect) noexcept {
    for (U32 i = 0; i < st.effectN; ++i) if (st.effects[i] == effect) { st.effects[i] = st.effects[--st.effectN]; listChanged = true; return; }
}
inline U32 ClearAbilities(UP player, const char* why) noexcept {
    U32 n = 0;
    if (player && RemoveAbi()) for (U32 i = 0; i < st.effectN; ++i) n += TakeAll(player, st.effects[i]);
    if (st.effectN || n) Log("TRAINING_ABILITIES_CLEAR|why=%s|kinds=%u|removed=%u", why, st.effectN, n);
    st.hubSkill = st.hubSword = st.hubHawk = st.hubMorgott = false;
    st.hubHeroA = st.hubGough = st.hubClaw = 0; st.hubGeneral = st.hubPlayerHero = st.hubJump = 0;
    if (st.effectN) listChanged = true;
    st.effectN = 0; return n;
}
//674 of the 682 are saveCategory 10, so the save keeps them and the roundtable -> expedition
// load does not drop them. The list goes to a file next to the save (EldenNR-Training-<lane>.txt, beside the relic store): a game
// closed in the training ground reads it back on the next start, and they go once the player is outside the training ground (or
// on the first update on any other map).
namespace keep {
inline bool loaded = false; inline std::uint64_t triedAt = 0;
inline bool Path(wchar_t (&out)[1024]) noexcept {
    if (!relic_sys::LanePath(out)) return false;   // Steam not ready: later
    wchar_t* p = wcsstr(out, L"EldenNR-Relics-"); if (!p) return false;
    wchar_t tail[256]{}; if (wcscpy_s(tail, p + 15)) return false;
    return swprintf_s(p, size_t(1024 - (p - out)), L"EldenNR-Training-%s", tail) > 0;
}
inline void Save() noexcept {
    if (!loaded || !listChanged) return;   // not read yet: the file still holds the last game's list
    wchar_t path[1024]{}; if (!Path(path)) return;
    listChanged = false;
    if (!st.effectN) { DeleteFileW(path); return; }
    char buf[kHeldMax * 12]{}; int n = 0;
    for (U32 i = 0; i < st.effectN && n >= 0; ++i) n += sprintf_s(buf + n, sizeof buf - size_t(n), "%u\n", st.effects[i]);
    const HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { listChanged = true; return; }
    DWORD w = 0; const BOOL ok = WriteFile(h, buf, DWORD(n > 0 ? n : 0), &w, nullptr); CloseHandle(h);
    if (!ok) listChanged = true;
}
inline void Load(std::uint64_t now) noexcept {
    if (loaded || now - triedAt < 1000) return;
    triedAt = now;
    wchar_t path[1024]{}; if (!Path(path)) return;
    loaded = true;
    const HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[kHeldMax * 12 + 1]{}; DWORD r = 0; ReadFile(h, buf, DWORD(sizeof buf - 1), &r, nullptr); CloseHandle(h);
    U32 n = 0;
    for (char* p = buf; *p;) {
        char* e = nullptr; const unsigned long v = strtoul(p, &e, 10);
        if (e == p) { ++p; continue; }
        p = e; if (v && (KnownAbility(U32(v)) || repeat_choice::BloodRank(U32(v)) || quest_master::Rank(U32(v)) || echo_release::Rank(U32(v)))) { Remember(U32(v)); ++n; }
    }
    Log("TRAINING_ABILITIES_KEPT|from_last_game=%u", n);
}
}   // namespace keep

// ---- enemies
inline bool Alive(const Unit& u) noexcept {
    __try { return u.actor && u.world && u.world == N::World() && N::Resolve(u.world, u.handle) == u.actor && Read<UP>(u.actor) == imageBase + N::EnemyVtable; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline U32 ClearEnemies(const char* why) noexcept {
    U32 gone = 0;
    for (U32 i = 0; i < st.unitN; ++i) { auto& u = st.units[i]; if (Alive(u) && relic_sys::blaidd::Delete(u.world, u.actor, u.handle)) ++gone; }
    if (st.unitN) Log("TRAINING_ENEMIES_CLEAR|why=%s|units=%u|deleted=%u", why, st.unitN, gone);
    st.unitN = 0; return gone;
}
inline void Prune() noexcept { U32 k = 0; for (U32 i = 0; i < st.unitN; ++i) if (Alive(st.units[i])) st.units[k++] = st.units[i]; st.unitN = k; }
// As F6's enemy tuning: after 0.5 s and a ready actor, the npc's depth effects off except the wanted one, it on.
inline bool Relevant(const C::Enemy* e, U32 id) noexcept {
    if (Has(C::kDepthEffects, id)) return true;
    if (e) for (U32 x : e->depth) if (x && x == id) return true;
    return false;
}
inline void Depth(Unit& u, std::uint64_t now) noexcept {
    if (u.phase >= 2 || !u.desired) return;
    if (now - u.born > 10000) { u.phase = 2; Log("TRAINING_DEPTH_TIMEOUT|n=%u|npc=%u", u.number, u.npc); return; }
    if (now - u.born < 500) return;
    const C::Enemy* e = nullptr; for (const auto& x : C::kEnemies) if (x.npc == u.npc) { e = &x; break; }
    __try {
        const UP effects = Read<UP>(u.actor + 0x190), modules = Read<UP>(u.actor + 0x1b8);
        if (!modules || !Read<UP>(modules) || !effects || Read<UP>(effects + 0x10) != u.actor) return;
        U32 ids[64]{}; U32 n = 0; bool kept = false;
        Walk(u.actor, [&](U32 id) { if (n < 64 && Relevant(e, id)) ids[n++] = id; });
        if (u.phase == 0) {
            for (U32 i = 0; i < n; ++i) {
                if (ids[i] == u.desired && !kept) { kept = true; continue; }
                Fn<bool(__fastcall*)(void*, int)>(N::RemoveEffectRva)(reinterpret_cast<void*>(effects), static_cast<int>(ids[i]));
            }
            if (!kept) Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(u.actor), static_cast<int>(u.desired), false);
            u.applied = now; u.phase = 1; return;
        }
        if (now - u.applied < 750) return;
        u.phase = 2; Log("TRAINING_DEPTH|n=%u|npc=%u|effect=%u|exact=%u", u.number, u.npc, u.desired, unsigned(n == 1 && ids[0] == u.desired));
    } __except (EXCEPTION_EXECUTE_HANDLER) { u.phase = 2; Log("TRAINING_DEPTH_FAULT|n=%u|npc=%u", u.number, u.npc); }
}
//a summoned enemy that ends up in the geometry falls through it. For its first 3 s,
// one that is 3 m below where it was put goes back to `home` (the dummy's spot, which the dummy itself stands on, or where the
// player stood when it was summoned), facing the player; twice at most. The marker warp is the sinners' (N::WarpTo).
inline constexpr std::uint64_t kRescueMs = 3000; inline constexpr float kRescueDrop = 3.0F; inline constexpr U8 kRescueMax = 2;
inline void Rescue(Unit& u, std::uint64_t now, const N::Position& me) noexcept {
    if (u.rescues >= kRescueMax || now - u.born > kRescueMs) return;
    const N::Position at = N::CurrentPoint(u.actor); if (!N::Finite(at) || at.y > u.floor - kRescueDrop) return;
    const N::Reading r = N::ReadActor(u.world, u.actor);
    const float yaw = N::Finite(me) ? std::atan2(me.x - u.home.x, me.z - u.home.z) : 0.0F;
    bool ok = false;
    if (r.valid) { __try { ok = N::WarpTo(r.identity, N::Position{u.home.x, u.home.y + 0.3F, u.home.z, 1.0F}, N::Position{0.0F, yaw, 0.0F, 0.0F}); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; } }
    ++u.rescues;
    Log("TRAINING_SPAWN_RESCUE|n=%u|npc=%u|ok=%u|valid=%u|at=%.1f,%.1f,%.1f|floor=%.1f|home=%.1f,%.1f,%.1f|ms=%llu", u.number, u.npc, unsigned(ok), unsigned(r.valid),
        static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z), static_cast<double>(u.floor),
        static_cast<double>(u.home.x), static_cast<double>(u.home.y), static_cast<double>(u.home.z), static_cast<unsigned long long>(now - u.born));
}
inline void Fill(U8* init, const C::Enemy& e, U32 map, N::Position p, float yaw, UP part) noexcept {
    memset(init, 0, N::InitBytes); p.w = 1.0F; N::Put(init, 0, p);
    N::Put(init, 0x10, N::Position{0.0F, yaw, 0.0F, 0.0F});
    N::Put(init, 0x20, N::Position{1, 1, 1, 1}); N::Put(init, 0x30, N::Position{1, 1, 1, 1});
    N::Put(init, 0x40, e.npc); N::Put(init, 0x44, e.think); N::Put(init, 0x48, 0xFFFFFFFFu); N::Put(init, 0x4c, 0xFFFFFFFFu);
    auto name = reinterpret_cast<wchar_t*>(init + 0x50); swprintf_s(name, 32, L"c%04u", e.chr);
    init[0x91] = 2; N::Put(init, 0x98, reinterpret_cast<UP>(name)); N::Put<std::uint64_t>(init, 0xa8, 5); N::Put<std::uint64_t>(init, 0xb0, 31); init[0xb8] = 1;
    if (part) N::Put(init, 0xc0, part);
    N::Put(init, 0xc8, map); N::Put<U32>(init, 0xd4, 6);
}
// the training ground's own sparring dummy, the
// marionette soldier c3850 (NpcParam 38502100, m10 entity 10000220, MSB 22.4, 9.0, 77.0 in the middle
// of the battle area 10002222). m10 event 1000002222 puts it back on its spot (2004[16]) when the player leaves the battle area
// or it falls; that spot is its placement point, chr+0x80 (set at creation, moved along with every floating-origin re-centre,
// so in the player's frame; NR floating origin note). The enemies stand there: one on the spot, a group in a ring round it.
// Found in the world's character sets: world+0x170b8[group], groups 0..0x84 (as 0x519140 looks a character up), each a
// CS::ChrSet (0x2c15d70) or CS::OpenFieldChrSet (0x2c19b48): +0x10 slot count, +0x18 slots of 16 bytes, the character at +0.
// Training posts c8130–c8132 are separate objects. Use the c3850 dummy even when a post is closer.
// ChrIns+0x68 = NpcParamId (0x3c61c2); +0x70 is ChrType enum (5 for MSB enemies, 0x3e3f38 / DebugGargoyleContext.h).
inline constexpr UP kChrSets = 0x170b8, kChrSetVt = 0x2c15d70, kOpenFieldChrSetVt = 0x2c19b48, kNpcParam = 0x68, kPlacement = 0x80;
inline constexpr U32 kChrSetGroups = 0x85, kDummyNpc = 38502100u;
inline constexpr float kSpotReach = 80.0F;
inline N::Position SafePoint(UP chr) noexcept {
    __try {
        const UP ctrl = Read<UP>(chr + 0x60), mods = Read<UP>(chr + 0x1b8);
        if (!ctrl || !mods || !Read<UP>(mods + 0x68)) return N::Position{NAN, NAN, NAN, 1.0F};
        return N::CurrentPoint(chr);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return N::Position{NAN, NAN, NAN, 1.0F}; }
}
struct Spot { N::Position at{}, now{}; U32 seen{}; float d{}; bool found{}, placed{}; };
inline Spot DummySpot(UP world, const N::Position& me) noexcept {
    Spot s{};
    __try {
        for (U32 g = 0; g < kChrSetGroups && !s.found; ++g) {
            const UP set = Read<UP>(world + kChrSets + g * 8); if (!set) continue;
            const UP vt = Read<UP>(set); if (vt != imageBase + kChrSetVt && vt != imageBase + kOpenFieldChrSetVt) continue;
            const U32 n = Read<U32>(set + 0x10); const UP table = Read<UP>(set + 0x18); if (!table || n > 4096) continue;
            for (U32 i = 0; i < n; ++i) {
                const UP chr = Read<UP>(table + static_cast<UP>(i) * 16);
                if (!chr || Read<UP>(chr) != imageBase + N::EnemyVtable || Read<U32>(chr + kNpcParam) != kDummyNpc) continue;
                ++s.seen;
                s.now = SafePoint(chr);
                const N::Position placed = Read<N::Position>(chr + kPlacement);
                // the placement point, unless it does not look like one (then where the dummy stands now)
                s.placed = N::Finite(placed) && (placed.x != 0.0F || placed.z != 0.0F) &&
                           (!N::Finite(s.now) || std::fabs(placed.x - s.now.x) + std::fabs(placed.z - s.now.z) < 60.0F);
                s.at = s.placed ? placed : s.now;
                if (!N::Finite(s.at)) continue;
                s.d = std::sqrt((s.at.x - me.x) * (s.at.x - me.x) + (s.at.z - me.z) * (s.at.z - me.z));
                s.found = true; break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { s.found = false; }
    return s;
}
inline Result Spawn(UP player, const Request& q, std::uint64_t now, U32& made) noexcept {
    made = 0;
    const C::Enemy* e = FindEnemy(q.chr, q.npc, q.think);
    if (!e || !q.count || q.count > kMaxBatch || q.level > 5) return RInvalid;
    if (st.unitN + q.count > kMaxUnits) return RFailed;
    if (N::Abi()) return RFailed;   // sinner_native guards: 0 = all exact
    if (!relic_sys::blaidd::NpcRow(static_cast<int>(e->npc))) { Log("TRAINING_SPAWN_NO_ROW|npc=%u", e->npc); return RFailed; }
    const UP world = N::World(); const U32 map = N::Map(); if (!world || !map || map == 0xffffffffu) return RFailed;
    const N::Position me = N::CurrentPoint(player); if (!N::Finite(me)) return RFailed;
    const float yaw = N::Yaw(player);
    const bool lord = (q.chr >= 7500 && q.chr < 7700) || q.chr == 4900;
    //Using forward as -(sin, cos) from BlaiddSummon's atan2 + pi, so the enemies
    // stood behind the player, facing away. The player's yaw reads forward = (sin, cos) (F6 PlayerFront, DebugVfxControl,
    // SinnerInvasion's stele); Blaidd's + pi is his own entrance. A group's ring sits past `base`, so nobody lands on the player.
    //fallback stands behind the player -(sin, cos) * dist (facing the),
    // because the player stands facing the 训练用品 tent so +forward puts enemies inside the tent.
    const float ring = q.count > 1 ? (lord ? 4.0F : 1.2F + 0.35F * static_cast<float>(q.count)) : 0.0F, dist = (lord ? 9.0F : 5.0F) + ring;
    N::Position c{me.x - std::sin(yaw) * dist, me.y, me.z - std::cos(yaw) * dist, 1.0F};
    // on the sparring dummy's spot when it is found within 80 m (one on it, a group round it); otherwise behind the player.
    const Spot spot = DummySpot(world, me);
    const bool fixed = spot.found && spot.d <= kSpotReach;
    if (fixed) c = N::Position{spot.at.x, spot.at.y, spot.at.z, 1.0F};
    Log("TRAINING_SPAWN_SPOT|anchor=%s|dummies=%u|placed=%u|spot=%.1f,%.1f,%.1f|dummy_now=%.1f,%.1f,%.1f|d=%.1f", fixed ? "dummy" : "back",
        spot.seen, unsigned(spot.placed), static_cast<double>(spot.at.x), static_cast<double>(spot.at.y), static_cast<double>(spot.at.z),
        static_cast<double>(spot.now.x), static_cast<double>(spot.now.y), static_cast<double>(spot.now.z), static_cast<double>(spot.d));
    for (U32 i = 0; i < q.count; ++i) {
        const float a = 6.2831853F * static_cast<float>(i) / static_cast<float>(q.count);
        const N::Position at{c.x + std::cos(a) * ring, c.y + 0.3F, c.z + std::sin(a) * ring, 1.0F};
        const float face = std::atan2(me.x - at.x, me.z - at.z);   // toward the player
        int count = 1; const bool placed = relic_sys::blaidd::PartSafe(player, count);
        alignas(16) U8 init[N::InitBytes]; Fill(init, *e, map, at, face, placed ? player : 0);
        const U32 number = ++st.summons;
        const UP chr = ::sinner_share::SoloCreate(world, init, number);
        UP held{};
        const bool shape = chr && chr != LocalPlayer() && Read<UP>(chr) == imageBase + N::EnemyVtable;
        const bool kept = shape && (placed || N::Detach(chr, held));
        if (!kept) {
            Log("TRAINING_SPAWN_REJECT|n=%u|npc=%u|chr=%p|why=%s", number, e->npc, reinterpret_cast<void*>(chr), shape ? "detach" : "shape");
            if (chr && chr != LocalPlayer()) (void)relic_sys::blaidd::Delete(world, chr, Read<std::uint64_t>(chr + 8));
            break;
        }
        Unit u{}; u.world = world; u.actor = chr; u.handle = Read<std::uint64_t>(chr + 8); u.born = now; u.npc = e->npc; u.number = number;
        u.desired = q.level ? e->depth[q.level - 1] : 0; u.phase = u.desired ? 0 : 2;
        u.home = fixed ? c : me; u.floor = at.y - 0.3F;
        st.units[st.unitN++] = u; ++made;
        Log("TRAINING_SPAWN|n=%u|chr=c%04u|npc=%u|think=%u|level=%u|depth=%u|actor=%p|route=%s|part_count=%d|at=%.1f,%.1f,%.1f|me=%.1f,%.1f,%.1f|yaw=%.2f|face=%.2f",
            number, e->chr, e->npc, e->think, q.level, u.desired, reinterpret_cast<void*>(chr), placed ? "f6" : "bare", count,
            static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z),
            static_cast<double>(me.x), static_cast<double>(me.y), static_cast<double>(me.z), static_cast<double>(yaw), static_cast<double>(face));
    }
    return made == q.count ? ROk : RFailed;
}

// ---- talisman (as F6's talisman give: a native accessory entry dropped at the player's feet)
namespace tal {
inline constexpr UP RecordRva = 0x56DE80, InstanceRva = 0x57B490, ExportRva = 0x578950, ReleaseRva = 0x6C1C80, DropRva = 0x574A60, SpawnRva = 0x574B50;
inline constexpr U8 RecordBytes[] = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x41,0x0F,0xB7,0xD8,0x48,0x8B,0xFA,0x48,0x8B,0xF1,0xE8,0x72,0x2D,0x15,0x00,0x66,0x89};
inline constexpr U8 InstanceBytes[] = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x54,0x24,0x10,0x57,0x48,0x83,0xEC,0x40,0x49};
inline constexpr U8 ExportBytes[] = {0x48,0x89,0x5C,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x48,0x81,0xEC,0xB0,0x00};
inline constexpr U8 ReleaseBytes[] = {0x48,0x83,0xEC,0x28,0x8B,0x01,0x85,0xC0,0x74,0x52,0x48,0x8D,0x4C,0x24,0x30,0x48};
inline constexpr U8 DropBytes[] = {0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x6C,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x81};
inline constexpr U8 SpawnBytes[] = {0x48,0x8B,0xC4,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8D,0xA8,0x88,0xFE,0xFF,0xFF,0x48,0x81,0xEC,0x40,0x02,0x00,0x00,0x0F,0x29,0x70,0xB8,0x0F};
inline int abi = -1;
inline bool Abi() noexcept {
    if (abi < 0) {
        __try {
            abi = ExactGuard(RecordRva, RecordBytes, sizeof RecordBytes) && ExactGuard(InstanceRva, InstanceBytes, sizeof InstanceBytes) &&
                  ExactGuard(ExportRva, ExportBytes, sizeof ExportBytes) && ExactGuard(ReleaseRva, ReleaseBytes, sizeof ReleaseBytes) &&
                  ExactGuard(DropRva, DropBytes, sizeof DropBytes) && ExactGuard(SpawnRva, SpawnBytes, sizeof SpawnBytes) ? 1 : 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) { abi = 0; }
        Log("TRAINING_TALISMAN_ABI|ok=%d", abi);
    }
    return abi == 1;
}
inline int Give(U32 id) noexcept {
    const U32 packed = 0x20000000u | id;
    const UP manager = Read<UP>(imageBase + 0x3C10B68);
    if (!manager || !Read<UP>(imageBase + 0x3C0F0A8)) return 0;
    alignas(16) U8 record[0x50]{}, entry[0x50]{}; U32 handle{}, exported{};
    const UP b0 = Read<UP>(manager + 0x90), e0 = Read<UP>(manager + 0x98), h0 = Read<UP>(manager + 0x38); const U32 s0 = Read<U32>(manager + 0x1C);
    __try {
        Fn<void*(__fastcall*)(void*, const U32*, std::uint16_t)>(RecordRva)(record, &packed, 1);
        Fn<UP(__fastcall*)(UP, U32*, void*)>(InstanceRva)(manager, &handle, record);
        if (!handle) return 2;
        Fn<void(__fastcall*)(void*, U32*, std::uint16_t)>(ExportRva)(entry, &handle, 1);
        Fn<void(__fastcall*)(U32*)>(ReleaseRva)(&handle); handle = 0;
        memcpy(&exported, entry, 4);
        if (exported != packed) return 2;
        Fn<void(__fastcall*)(UP, void*, U8, U8)>(DropRva)(manager, entry, 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    return Read<UP>(manager + 0x90) != b0 || Read<UP>(manager + 0x98) != e0 || Read<UP>(manager + 0x38) != h0 || Read<U32>(manager + 0x1C) != s0 ? 1 : 2;
}
}   // namespace tal

// ---- weapon (lot 24241000 -> CustomWeapon 11130000; the row holds the chosen weapon's row during the call)
namespace wpn {
struct AttachParam { UP row{}; U32 id{}, pad{}; };
struct ArtParam { U32 id{}, pad{}; UP row{}; };
struct WeaponParam { U32 id{}, pad{}; UP row{}; U32 base{}, pad2{}, reinforceId{}, pad3{}; UP reinforceRow{}; U32 paramVersion{}, pad4{}; };
static_assert(sizeof(ArtParam) == 0x10 && sizeof(WeaponParam) == 0x30);
inline constexpr U8 EffectLookupBytes[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0xc7,0x01,0x00,0x00,0x00};
inline constexpr U8 WeaponLookupBytes[] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
inline constexpr U8 ArtLookupBytes[] = {0x40,0x53,0x48,0x83,0xec,0x20,0x33,0xc0,0x48,0x8b,0xd9,0x89,0x01,0x48,0x89,0x41};
inline constexpr UP EffectLookupRva = 0xe6e150, WeaponLookupRva = 0xea7fc0, ConvertRva = 0xea72f0, ArtLookupRva = 0xea2340;
struct Ask { U32 weapon{}, affinity{}, art{}, effects[3]{}; U32 done{}, reason{}, made{}; };
inline Ask ask{};
inline bool Abi() noexcept {
    return ExactGuard(EffectLookupRva, EffectLookupBytes, sizeof EffectLookupBytes) &&
           ExactGuard(WeaponLookupRva, WeaponLookupBytes, sizeof WeaponLookupBytes) &&
           ExactGuard(ArtLookupRva, ArtLookupBytes, sizeof ArtLookupBytes);
}
inline bool Present(U32 effect) noexcept {
    __try { AttachParam a{}; Fn<UP(__fastcall*)(AttachParam*, int)>(EffectLookupRva)(&a, static_cast<int>(effect)); return a.row != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool ArtPresent(U32 art) noexcept {
    __try { ArtParam a{}; Fn<ArtParam*(__fastcall*)(ArtParam*, int)>(ArtLookupRva)(&a, static_cast<int>(art)); return a.row != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Convert(U32 weapon, U32 affinity, U32& out) noexcept {
    __try {
        WeaponParam w{}; Fn<UP(__fastcall*)(WeaponParam*, int)>(WeaponLookupRva)(&w, static_cast<int>(weapon)); if (!w.row) return false;
        out = Fn<U32(__fastcall*)(WeaponParam*, U32)>(ConvertRva)(&w, affinity);
        return out == weapon / 10000u * 10000u + affinity * 100u + weapon % 100u;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// the packet hook (PrivateRewardRuntime.h, through core_services::Rewrite): 1 = go on, -1 = drop it
inline int __cdecl Rewrite(eldennr_services::Ptr, eldennr_services::Ptr packet) noexcept {
    if (ask.done) return 1;
    __try {
        if (!packet || Read<U8>(packet) != 1 || Read<std::uint16_t>(packet + 0x50) != 1) { ask.reason = 2; return -1; }
        U8 raw[0x48]; memcpy(raw, reinterpret_cast<const void*>(packet + 8), sizeof raw);
        U32 got = 0; memcpy(&got, raw, 4);
        if ((got & 0xf0000000u) || got / 10000u != ask.weapon / 10000u || got % 100u > 25u) { ask.reason = 4; Log("TRAINING_WEAPON_GOT|got=%u|want=%u", got, ask.weapon); return -1; }
        U32 final = got;
        if (!Convert(got, ask.affinity, final)) { ask.reason = 9; return -1; }
        for (U32 id : ask.effects) if (id != kNone && !Present(id)) { ask.reason = 3; return -1; }
        if (ask.art && !ArtPresent(ask.art)) { ask.reason = 10; return -1; }
        memcpy(raw, &final, 4);
        if (ask.art) memcpy(raw + 4, &ask.art, 4);
        memcpy(raw + 8, ask.effects, sizeof ask.effects);
        raw[0x1e] &= static_cast<U8>(~3u);
        memcpy(reinterpret_cast<void*>(packet + 8), raw, sizeof raw);
        ask.made = final; ask.done = 1; return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { ask.reason = 6; return -1; }
}
}   // namespace wpn
inline Result GiveWeapon(UP data, UP player, const Request& q) noexcept {
    const C::Weapon* w = FindWeapon(q.id);
    if (!w || q.affinity >= 32 || !(w->mask & (1u << q.affinity))) return RInvalid;
    if (q.art && !Has(C::kArts, q.art)) return RInvalid;
    U32 effects[3] = {kNone, kNone, kNone}; U32 n = 0;
    for (U32 a : q.affix) { if (!a) continue; if (!Has(C::kAffixes, a)) return RInvalid; effects[n++] = a; }
    if (!wpn::Abi()) return RFailed;
    const U32 role = LocalSlot(data);
    const UP tmpl = relic_sys::shop::CwRow(static_cast<int>(kTemplateCustom)), src = relic_sys::shop::CwRow(static_cast<int>(w->custom));
    if (!role || !tmpl || !src) { Log("TRAINING_WEAPON_ROWS|role=%u|template=%u|source=%u", role, unsigned(tmpl != 0), unsigned(src != 0)); return RFailed; }
    U8 saved[relic_sys::shop::kCwSize], chosen[relic_sys::shop::kCwSize];
    if (!relic_sys::shop::Peek(tmpl, saved, sizeof saved) || !relic_sys::shop::Peek(src, chosen, sizeof chosen)) return RFailed;
    wpn::ask = {}; wpn::ask.weapon = q.id; wpn::ask.affinity = q.affinity; wpn::ask.art = q.art; memcpy(wpn::ask.effects, effects, sizeof effects);
    eldennr_services::ChoiceRequest request{};
    request.player = player; request.data = data; request.slot = role; request.map = ReadRewardMap();
    request.lot = kTemplateLot; request.packetLot = kTemplateLot % 100000000u; request.expectedCount = 1; request.flags = eldennr_services::Render;
    request.rewrite = &wpn::Rewrite;
    U32 created = 0; bool ok = false;
    if (!relic_sys::shop::Poke(tmpl, 0, chosen, sizeof chosen)) return RFailed;
    core_services::activeRequest = &request;
    __try { ok = NativeChoiceReward(player, kTemplateLot, role, created); }
    __finally { core_services::activeRequest = nullptr; relic_sys::shop::Poke(tmpl, 0, saved, sizeof saved); }
    Log("TRAINING_WEAPON|weapon=%u|custom=%u|affinity=%u|art=%u|affix=%u,%u,%u|made=%u|ok=%u|created=%u|rewritten=%u|reason=%u",
        q.id, w->custom, q.affinity, q.art, effects[0], effects[1], effects[2], wpn::ask.made, unsigned(ok), created, wpn::ask.done, wpn::ask.reason);
    return ok && wpn::ask.done ? ROk : RFailed;
}

// 褪色者的命运 comes and goes with its two cards here too (in a run: TarnishedFate.inc)
inline void Fate(UP player, U32 id) noexcept {
    namespace tf = tarnished_fate;
    if (id != tf::Basics && id != tf::Wolf) return;
    const bool pair = CountOn(player, tf::Basics) && CountOn(player, tf::Wolf), on = CountOn(player, tf::Card) != 0;
    if (pair && !on && st.effectN < kHeldMax && Apply(player, tf::Card)) Remember(tf::Card);
    if (!pair && on) { TakeAll(player, tf::Card); if (!CountOn(player, tf::Card)) Forget(tf::Card); }
}

// matching local lots here only for a fresh, explicit acquisition. Never enqueue
// an expedition payout or replay it when a saved effect is restored.
inline bool TrainingLot(U32 id) noexcept {
    return id == ReedsFate || id == TalismanScarab || id == TalismanScarabSecond;
}
#ifdef NATIVE_SELFTEST
inline auto undoPracticeEffect = TakeOne; // test fixtures own the synthetic effect list
#else
inline constexpr auto undoPracticeEffect = TakeOne;
#endif
inline Result GivePracticeLot(UP data, UP player, U32 id) {
    if (!st.inside || st.map != lottery::kHubMap || st.player != player || st.data != data ||
        !data || !player || data != LocalData() || player != LocalPlayer()) return ROutside;
    const U32 role = LocalSlot(data);
    if (!role) return RFailed;
    if (id == TalismanScarab && CountOn(player, id)) id = TalismanScarabSecond;
    if (CountOn(player, id)) return ROk;
    if (st.effectN >= kHeldMax || !Apply(player, id) || !CountOn(player, id)) return RFailed;
    Remember(id);
    const bool blade = id == ReedsFate;
    bool emptyRejection = false;
    const bool first = NativeReward(player, blade ? ReedsFateRewardLot : 89762200u, role, &emptyRejection);
    // Undo only the marker just added on a definite rejection with no reward records.
    // No automatic retries. A created pouch or partial set still belongs to this tier.
    if (!first && emptyRejection && undoPracticeEffect(player,id) && !CountOn(player,id)) Forget(id);
    const bool choice = blade || (first && NativeReward(player, 89762210u, role));
    Log("TRAINING_LOT|effect=%u|slot=%u|first=%d|choice_ok=%d", id, role, int(first), int(choice));
    // On a partial group keep the effect tracked for ordinary removal, never
    // automatically replay the first drop if the choice failed.
    return first && choice ? ROk : RFailed;
}

// ---- one request
inline Result Run(UP data, UP player, const Request& q, std::uint64_t now) noexcept {
    switch (q.kind) {
    case KWeapon: return GiveWeapon(data, player, q);
    case KTalisman: {
        if (!Has(C::kTalismans, q.id)) return RInvalid;
        if (!tal::Abi()) return RFailed;
        const int r = tal::Give(q.id); Log("TRAINING_TALISMAN|id=%u|ran=%d", q.id, r); return r == 1 ? ROk : RFailed;
    }
    case KAbilityAdd: {
        if (!KnownAbility(q.id)) return RInvalid;
        for (U32 d : q.drop) if (d && KnownAbility(d) && d != q.id) { TakeAll(player, d); Forget(d); }
        if (TrainingLot(q.id)) return GivePracticeLot(data, player, q.id);
        if (q.id == repeat_choice::bloodRoot) {
            const U32 before = recluse_latent::BloodLevel(player);
            if (before >= repeat_choice::bloodMax) return ROk;
            const U32 effect = repeat_choice::BloodNext(before);
            if (st.effectN >= kHeldMax || !Apply(player, effect)) return RFailed;
            const U32 after = recluse_latent::BloodLevel(player);
            if (CountOn(player,effect)) Remember(effect);
            Log("TRAINING_ABILITY_ADD|effect=%u|before=%u|after=%u|acquired=%u",q.id,before,after,effect);
            return after == before + 1u ? ROk : RFailed;
        }
        if (q.id == quest_master::Card) {
            const U32 before = MasterLevel(player);
            if (before >= quest_master::Tiers.size()) return ROk;
            const U32 effect = quest_master::Tiers[before];
            if (st.effectN >= kHeldMax || !Apply(player, effect)) return RFailed;
            const U32 after = MasterLevel(player);
            if (CountOn(player, effect)) Remember(effect);
            Log("TRAINING_ABILITY_ADD|effect=%u|before=%u|after=%u|acquired=%u", q.id, before, after, effect);
            return after == before + 1u ? ROk : RFailed;
        }
        if (q.id == echo_release::Card) {
            const U32 before = EchoLevel(player);
            if (before >= echo_release::Tiers.size()) return ROk;
            const U32 effect = echo_release::Tiers[before];
            if (st.effectN >= kHeldMax || !Apply(player, effect)) return RFailed;
            const U32 after = EchoLevel(player);
            if (CountOn(player, effect)) Remember(effect);
            Log("TRAINING_ABILITY_ADD|effect=%u|before=%u|after=%u|acquired=%u", q.id, before, after, effect);
            return after == before + 1u ? ROk : RFailed;
        }
        const U32 before = CountOn(player, q.id);
        if (!Apply(player, q.id)) return RFailed;
        const U32 after = CountOn(player, q.id); Remember(q.id);
        Log("TRAINING_ABILITY_ADD|effect=%u|before=%u|after=%u", q.id, before, after);
        Fate(player, q.id);
        return after > 0 ? ROk : RFailed;
    }
    case KAbilityRemove: {
        if (!KnownAbility(q.id)) return RInvalid;
        if (q.id == repeat_choice::bloodRoot) {
            const U32 level = recluse_latent::BloodLevel(player);
            if (!level) return RFailed;
            U32 effect = repeat_choice::BloodId(level);
            if (!CountOn(player,effect)) effect = q.id; // old training saves with only root copies
            const bool ok = TakeOne(player,effect);
            if (!CountOn(player,effect)) Forget(effect);
            Log("TRAINING_ABILITY_REMOVE|effect=%u|ok=%u|removed=%u",q.id,unsigned(ok),effect);
            return ok ? ROk : RFailed;
        }
        if (q.id == quest_master::Card) {
            const U32 level = MasterLevel(player);
            if (!level) return RFailed;
            const U32 effect = quest_master::Tiers[level - 1];
            const bool ok = TakeOne(player, effect);
            if (!CountOn(player, effect)) Forget(effect);
            Log("TRAINING_ABILITY_REMOVE|effect=%u|ok=%u|removed=%u", q.id, unsigned(ok), effect);
            return ok ? ROk : RFailed;
        }
        if (q.id == echo_release::Card) {
            const U32 level = EchoLevel(player);
            if (!level) return RFailed;
            const U32 effect = echo_release::Tiers[level - 1];
            const bool ok = TakeOne(player, effect);
            if (!CountOn(player, effect)) Forget(effect);
            Log("TRAINING_ABILITY_REMOVE|effect=%u|ok=%u|removed=%u", q.id, unsigned(ok), effect);
            return ok ? ROk : RFailed;
        }
        const bool ok = TakeOne(player, q.id); if (!CountOn(player, q.id)) Forget(q.id);
        Fate(player, q.id);
        Log("TRAINING_ABILITY_REMOVE|effect=%u|ok=%u", q.id, unsigned(ok)); return ok ? ROk : RFailed;
    }
    case KAbilityClear: ClearAbilities(player, "ask"); return ROk;
    case KEnemySpawn: { U32 made = 0; return Spawn(player, q, now, made); }
    case KEnemyClear: ClearEnemies("ask"); return ROk;
    default: return RInvalid;
    }
}
inline void Publish(UP player, std::uint64_t now) noexcept {
    if (now - st.publishAt < kPublishMs) return;
    st.publishAt = now;
    View v{}; v.size = sizeof(View); v.inside = st.inside ? 1u : 0u;
    U32 on = 0; for (U32 i = 0; i < st.unitN; ++i) if (Alive(st.units[i])) ++on; v.onField = on;
    for (U32 i = 0; i < st.effectN && v.heldN < kHeldMax; ++i) { if (repeat_choice::BloodRank(st.effects[i]) > 1u || quest_master::Rank(st.effects[i]) > 1u || echo_release::Rank(st.effects[i]) > 1u) continue;
        const U32 c = st.effects[i] == repeat_choice::bloodRoot ? recluse_latent::BloodLevel(player) : st.effects[i] == quest_master::Card ? MasterLevel(player) : st.effects[i] == echo_release::Card ? EchoLevel(player) : CountOn(player, st.effects[i]); if (c) { v.held[v.heldN][0] = st.effects[i]; v.held[v.heldN][1] = c; ++v.heldN; } }
    v.serial = lastSerial.load(std::memory_order_acquire); v.result = lastResult.load(std::memory_order_relaxed);
    AcquireSRWLockExclusive(&lock); published = v; ReleaseSRWLockExclusive(&lock);
}
inline void Drain(const char* why) noexcept {
    Request q{}; while (Pop(q)) Done(q, ROutside, why);
    if (st.waiting) { Done(st.busy, ROutside, why); st.waiting = false; }
}
void Tick(UP data, UP player, std::uint64_t now) noexcept {
    updateThread.store(GetCurrentThreadId(), std::memory_order_relaxed);
    keep::Load(now);
    const U32 map = N::Map();
    if (player != st.player || data != st.data || map != st.map) {
        if (map != st.map) Log("TRAINING_MAP|map=%08x|was=%08x", map, st.map);
        if (st.unitN || st.effectN) Log("TRAINING_WORLD_CHANGED|units=%u|abilities=%u|map=%08x->%08x", st.unitN, st.effectN, st.map, map);
        if (st.player == player && st.player) ClearAbilities(player, "map");   // a new player has them from the save: the list stays
        st.unitN = 0; st.player = player; st.data = data; st.map = map; st.inside = false; st.insideKnown = false;
    }
    if (map != lottery::kHubMap) {
        if (st.inside || st.publishAt) { st.inside = false; st.publishAt = 0; AcquireSRWLockExclusive(&lock); published = View{}; published.size = sizeof(View); ReleaseSRWLockExclusive(&lock); }
        if (st.effectN) ClearAbilities(player, "away");
        Drain("away"); keep::Save(); return;
    }
    if (!st.insideKnown || now - st.insideAt >= kInsideMs) {
        const bool inside = !HasAbility(player, kNonCombat);
        if (st.insideKnown && st.inside && !inside) ClearEnemies("left");
        if (st.hubSkill && !CountOn(player, relic_sys::hp_skill::Card)) {
            Forget(relic_sys::hp_skill::Card); st.hubSkill = false;
        }
        if (st.hubSword && !CountOn(player,draw_sword::Card)) { Forget(draw_sword::Card); st.hubSword=false; }
        if (st.hubHawk && !CountOn(player,relic_sys::hawk::Card)) { Forget(relic_sys::hawk::Card); st.hubHawk=false; }
        if (st.hubMorgott && !CountOn(player,relic_sys::morgott::Card)) { Forget(relic_sys::morgott::Card); st.hubMorgott=false; }
        const auto pruneGrants = [player](U32 first, U32 count, auto& mask) {
            for (U32 j=0; j<count; ++j) if ((mask & (1u<<j)) && !CountOn(player,first+j)) {
                Forget(first+j);
                mask=static_cast<std::remove_reference_t<decltype(mask)>>(mask & ~(1u<<j));
            }
        };
        pruneGrants(8974000,15,st.hubGeneral);
        pruneGrants(8974029,11,st.hubJump);
        pruneGrants(8974102,1,st.hubHeroA);
        pruneGrants(8974130,1,st.hubGough);
        pruneGrants(8974240,1,st.hubClaw);
        pruneGrants(8975100,8,st.hubPlayerHero);
        if (!inside && st.effectN) {
            // Retain only explicit whole-hub grants. Map changes still clear the full list.
            const auto retain = [](U32 id) {
                if (id==relic_sys::hp_skill::Card) return st.hubSkill;
                if (id==draw_sword::Card) return st.hubSword;
                if (id==relic_sys::hawk::Card) return st.hubHawk;
                if (id==relic_sys::morgott::Card) return st.hubMorgott;
                if ((id-8974000u<13u||id==8974014)) return (st.hubGeneral & (1u<<(id-8974000u)))!=0;
                if (id==8974130u) return st.hubGough!=0;
                if (id==8974240u) return st.hubClaw!=0;
                if ((id-8974029u<11u)) return (st.hubJump & (1u<<(id-8974029u)))!=0;
                if ((id==8974102u)) return (st.hubHeroA & (1u<<(id-8974102u)))!=0;
                if ((id==8975100||id==8975102||id==8975106||id==8975107)) return (st.hubPlayerHero & (1u<<(id-8975100u)))!=0;
                return false;
            };
            for (U32 i=0; i<st.effectN;) {
                const U32 id=st.effects[i];
                if (retain(id)) { ++i; continue; }
                if (player && RemoveAbi()) TakeAll(player,id);
                Forget(id);
            }
        }
        if (!st.insideKnown || inside != st.inside) {
            Log("TRAINING_AREA|inside=%u", unsigned(inside));
            if (inside) relic_sys::runsave::hubUsed = 0;   // 潜在能力刷新 : full again in the training ground
        }
        st.inside = inside; st.insideKnown = true; st.insideAt = now;
    }
    Prune();
    for (U32 i = 0; i < st.unitN; ++i) Depth(st.units[i], now);
    if (st.unitN) { const N::Position me = N::CurrentPoint(player); for (U32 i = 0; i < st.unitN; ++i) Rescue(st.units[i], now, me); }
    if (!st.waiting) { Request q{}; if (Pop(q)) { st.busy = q; st.busySince = now; st.waiting = true; } }
    if (st.waiting) {
        const Request q = st.busy;
        if (!st.inside) { Done(q, ROutside, "outside"); st.waiting = false; }
        else if ((q.kind == KWeapon || (q.kind == KAbilityAdd && TrainingLot(q.id))) && core_services::RewardBusy()) { if (now - st.busySince > kBusyMs) { Done(q, RFailed, "busy"); st.waiting = false; } }
        else { st.waiting = false; Result r = RFailed; __try { r = Run(data, player, q, now); } __except (EXCEPTION_EXECUTE_HANDLER) { r = RFailed; Log("TRAINING_FAULT|kind=%u", q.kind); } Done(q, r, nullptr); }
    }
    keep::Save();
    Publish(player, now);
}
inline U32 GiveHubSkill(UP player, UP data) noexcept {
    constexpr U32 id = relic_sys::hp_skill::Card;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    st.hubSkill = true;
    relic_sys::hp_skill::Frame(player);
    return 1;
}

inline U32 GiveGeneral(UP player, UP data, U32 id) noexcept {
    const bool jump=(id-8974029u<11u);
    if (!(id-8974000u<13u||id==8974014||jump)) return 0;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if ((id==8974000 || !CountOn(player, id)) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    if (jump) st.hubJump |= 1u<<(id-8974029u); else st.hubGeneral |= 1u<<(id-8974000);
    return 1;
}

inline U32 GiveHubHeroA(UP player, UP data, U32 id) noexcept {
    if (!(id==8974102u||id==8974130u||id==8974240u)) return 0;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    if (id==8974240u) st.hubClaw = 1; else if (id==8974130u) st.hubGough = 1; else st.hubHeroA |= U8(1u << (id-8974102u));
    return 1;
}

inline U32 GiveHubPlayerHero(UP player, UP data, U32 id) noexcept {
    if (id!=8975100 && id!=8975102 && id!=8975106 && id!=8975107) return 0;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    st.hubPlayerHero |= 1u << (id-8975100u);

    return 1;
}

inline U32 GiveHubHawk(UP player, UP data) noexcept {
    constexpr U32 id = relic_sys::hawk::Card;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    st.hubHawk = true;
    return 1;
}

inline U32 GiveHubMorgott(UP player, UP data) noexcept {
    constexpr U32 id = relic_sys::morgott::Card;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    st.hubMorgott = true;
    return 1;
}

inline U32 GiveDrawSword(UP player, UP data) noexcept {
    constexpr U32 id = draw_sword::Card;
    if (st.player != player || st.data != data || st.map != lottery::kHubMap ||
        !keep::loaded || !Has(C::kAbilities, id) || st.effectN >= kHeldMax) return 0;
    if (!CountOn(player, id) && !Apply(player, id)) return 0;
    if (!CountOn(player, id)) return 0;
    Remember(id);
    st.hubSword = true;
    return 1;
}

}   // namespace training_ground
// Called synchronously on the Core update dispatch. Only this card may be
// practiced in the non-combat part of the hub. Return 2 for ordinary run pickup.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingHpSkillV1(UP player, UP data) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveHubSkill(player, data);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingGeneralV1(UP player, UP data, U32 id) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveGeneral(player, data, id);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingHeroAV1(UP player, UP data, U32 id) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveHubHeroA(player, data, id);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingPlayerHeroV1(UP player, UP data, U32 id) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveHubPlayerHero(player, data, id);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingStormhawkV1(UP player, UP data) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveHubHawk(player, data);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingMorgottV1(UP player, UP data) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveHubMorgott(player, data);
    if (result == 1) keep::Save();
    return result;
}

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingDrawSwordV1(UP player, UP data) noexcept {
    using namespace training_ground;
    if (!player || !data || player != LocalPlayer() || data != LocalData() ||
        updateThread.load() != GetCurrentThreadId()) return 0;
    if (training_ground::N::Map() != lottery::kHubMap) return 2;
    const U32 result = GiveDrawSword(player, data);
    if (result == 1) keep::Save();
    return result;
}

// Abyss's training page. 1 = queued (the result comes in the view: serial, result), 0 = refused (shape, queue full).
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingRequestV1(const training_ground::Request* q) noexcept {
    using namespace training_ground;
    Request r{};
    __try {
        if (!q || (q->size != sizeof(Request) && q->size != 4 * 21)) return 0;
        memcpy(&r, q, q->size);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    AcquireSRWLockExclusive(&lock);
    const bool room = qSize < 16; if (room) { queue[(qHead + qSize) % 16] = r; ++qSize; }
    ReleaseSRWLockExclusive(&lock);
    return room ? 1u : 0u;
}
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_TrainingPollV1(training_ground::View* out) noexcept {
    using namespace training_ground;
    __try {
        if (!out || out->size != sizeof(View)) return 0;
        AcquireSRWLockShared(&lock); View v = published; ReleaseSRWLockShared(&lock);
        v.size = sizeof(View); *out = v; return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
