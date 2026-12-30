//  潜在能力十张. Included inside namespace relic_sys (RelicSystem.h, after
// RelicWeaponLevel.inc); ids and the virtual inclusion flags in AbilityBatch10Policy.h. Pure params: 提升异常状态积累量 8972196,
// 提升消耗道具的伤害 8972197, 打倒敌人时，累积绝招量表 8972198. Here:
//   质变：仿身 8972190   a choice service (LocalRewardKinds.h): TickReward hands the pick to MimicStart, which opens the private
//                        three-choice 6999650 (NativeChoiceReward: two choices when only two entries qualify) and a second one
//                        kMimicGapMs later from Frame.
//   月之公主的命运 8972191 FateSignals.h FateFlightFxHook -> FlightFx: the native frostbite notice (Bullet 1010: fx -1, atk 2,
//                        life .5, radius 7, spEffectId0 503) born within 10 m of the local player -> FrostBirth; Frame (1.5 s apart) puts on the
//                        emitter row of this slot (8973000 + slot - 1 -> BehaviorParam_PC 979300001.. -> Bullet 9793000..,
//                        FXR 450522) and the self rows 8973007 (精力 25 %, 专注值 15) / 8973008 (20 s poise damage taken -25 %, negation
// +15 %) / 8973009 (20 s FP 0.4 % every 0.5 s) (不提升攻击力，改为提升强韧度与减伤率，并且持续回复法力值);
//                        ClaimBurst moves this slot's burst to the frostbitten one when it is born (as FateSignals ClaimOrigin).
//no burst any more; the frostbite summons
//                        灵体布莱泽 instead (BlaiddSummon.inc). The emitter rows and ClaimBurst stay, unused.
//                        Nor the self rows 8973007-009: the card is its fire negation / frostbite buildup and the summon; the rows stay, unused.
//   死斗的赐福 8972192   every poll: flask charges used of the cap (LocalData +0xFF) >= 20 / 40 / 60 / 80 % / none left ->
//                        tier row 8973010..014 (attack and every damage negation 4..20 %), none below 20 %.
//   任务：调香师的赐福 8972193 / 使用消耗道具时… 8972199: the game's consume of a used item 0x140670430 (player, item, 1), called
//                        once from 0x14040D1A7 after its local-player check; the 145 道具 of items::kGoods only (bag drops go
//                        0x574A60 and never come here). A use counts for the quest (no-consume ones too, quest board 13,
//                        goals 10 / 25 / 50); it is not taken with 20 / 35 / 50 / 65 % (stages done before it). 8972199 x N
//                        (purple,: per copy, 10% of max HP, 10% of max FP and 25% of max stamina
//                        (rows 8973052..8973056 = x1 x2 x4 x8 x16) and the skill cooldown 5N s shorter
//                        (a full charge counts, the rest carries), 0.8 s apart.
//                        Goods the use does not take (EquipParamGoods isConsume 0: 召咒魂铃,
//                        恶兆幼子像, 稚幼祖灵头部, 海摩裁决) reach the same two hooks, which sit before the game's isConsume test
//                        (0x1401F12B0 under 0x140669AE0); they restore at most every 8 s and neither count for 调香师 nor are kept.
//   指巫女的赐福 8972194 / 协力的赐福 8972195: the settlement 0x14043BE60 of a teammate's hit on a downed player (IroneyeTripleDamage.h):
//                        the revive deduct 0x14066DEC0 reads the hit's +0x150; x1.6 while the attacker holds 指巫女 (its card
//                        on its copy or in its TRescue bits). The downed player's machine tells the attacker of each hit
//                        (event 1, 0.4 s apart per attacker: 协力 +1 stack) and, when the near-death state 2099 ends with HP,
//                        the reviver (its handle at +0x728, else the last rescuer within 5 s) of the revive (event 2, 5 s
//                        apart: 指巫女 40 % HP + 30 % FP + 1 skill charge + 90 s buff 8973017; 协力 +10 stacks); a revived
//                        player whose reviver holds 指巫女 gets 8973016 (30 % FP) + 1 skill charge + 8973017 itself.
//                        协力 stacks: row 8973020 + n - 1 (all eight stats +n, 45 s), n <= 30, put on again at each stack.
// Logs: AB10_*.
namespace ab10 {
using namespace ab10_policy;
inline constexpr U32 kMoonEmit = 8973000u, kMoonSelf = 8973007u, kMoonBuff = 8973008u, kMoonRegen = 8973009u, kMoonAtk = 9793000u;
inline constexpr int kMoonFx = 450522, kFrostSignal = 503;
inline constexpr U32 kDeathTier = 8973010u;
inline constexpr U32 kMaidenSelf = 8973015u, kMaidenMate = 8973016u, kMaidenBuff = 8973017u;
inline constexpr U32 kCoopStack = 8973020u, kCoopMax = 30u;
inline constexpr U32 kRestore = 8973052u, kRestoreRows = 5u;
inline constexpr std::uint64_t kMoonIcdMs = 1500, kMoonClaimMs = 1500, kRestoreIcdMs = 800, kPermanentIcdMs = 8000, kCoopHitMs = 400, kCoopMs = 45000,
                               kReviveIcdMs = 5000, kRescuerMs = 5000, kMimicGapMs = 1500, kPollMs = 100, kMateMs = 500, kBitsMs = 2000;
inline constexpr float kMoonRange2 = 100.0f, kRescueScale = 1.6f, kRestoreSkillSec = 5.0f;
inline constexpr U32 kPerfumerGoals[3] = {10u, 25u, 50u}, kPerfumerPct[4] = {20u, 35u, 50u, 65u};
inline constexpr U32 kQuestIndex = quest::kPerfumerSlot;   // quest::Relic k (board quest 13)
inline constexpr U8 kPeerType = 10;      // RelicPeers.inc message type (older Cores drop it)
inline constexpr U8 BitMaiden = 1, BitCoop = 2, BitMoon = 4;
enum : U32 { HMimic = 1, HMoon = 2, HDeath = 4, HPerfumer = 8, HMaiden = 16, HCoop = 32, HRestore = 64 };
inline constexpr U32 kHeldIds[7] = {Mimic, Moon, Deathmatch, Perfumer, Maiden, Coop, ItemRestore};

inline std::atomic<U32> heldMask{}, restoreN{}, uses{}, restoreAsk{}, logs{};
inline std::atomic<bool> room{}, live{}, selfDown{}, consumeOk{};
bool InRoom() noexcept { return room.load(std::memory_order_relaxed); }
inline bool Budget(U32 n = 400) noexcept { return logs.fetch_add(1, std::memory_order_relaxed) < n; }
// timed buffs (spCategory 0): taken off first, so a renewal is one node with a fresh timer
inline void Renew(UP chr, U32 id, const char* why) noexcept { if (Has(chr, id)) Remove(chr, id, why, true); Apply(chr, id, why, true); }

// ---- teammates (Frame writes, the settlement reads) and the TRescue bits they sent
inline SRWLOCK mateLock = SRWLOCK_INIT;
inline UP mateActor[6]{}; inline std::uint64_t mateSteam[6]{}; inline U32 mateN{};
struct PeerBits { std::uint64_t steam{}; U8 bits{}; ULONGLONG at{}; };
inline PeerBits peerBits[6]{};
inline int rosterAbi = -1;
inline bool Mate(UP actor, std::uint64_t& steam) noexcept {
    bool found = false; steam = 0;
    AcquireSRWLockShared(&mateLock);
    for (U32 i = 0; i < mateN; ++i) if (mateActor[i] == actor) { found = true; steam = mateSteam[i]; break; }
    ReleaseSRWLockShared(&mateLock);
    return found;
}
inline U8 BitsOf(std::uint64_t steam) noexcept {
    if (!steam) return 0;
    U8 b = 0; const ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&mateLock);
    for (const auto& p : peerBits) if (p.steam == steam && now - p.at < 3 * kBitsMs) { b = p.bits; break; }
    ReleaseSRWLockShared(&mateLock);
    return b;
}
inline bool MateHolds(UP actor, std::uint64_t steam, U8 bit, U32 card) noexcept { return (BitsOf(steam) & bit) || Has(actor, card); }

bool HoldsMoon(UP actor, std::uint64_t steam) noexcept { return MateHolds(actor, steam, BitMoon, Moon); }

// ---- P2P outbox (the settlement queues, PeerTick sends)
struct Out { U8 event{}; std::uint64_t to{}; U8 level{}; };   // level: event 2 / 3's down level (嘉豪之路 豪意值)
inline SRWLOCK outLock = SRWLOCK_INIT; inline Out outbox[16]{}; inline U32 outN{};
inline void Queue(U8 event, std::uint64_t to, U8 level = 0) noexcept {
    if (!to) return;
    AcquireSRWLockExclusive(&outLock); if (outN < 16) outbox[outN++] = Out{event, to, level}; ReleaseSRWLockExclusive(&outLock);
}
//  嘉豪之路 豪意值: a downed player's down level. Entering near-death the game raises PlayerIns+0x730 (byte, capped at 3) and
// takes the revive gauge from RequiredReviveProgress_Level<it> (0x14066F3DD..0x14066F4BF), so while down it is this down's level.
inline U8 DownLevel(UP chr) noexcept {
    U8 l = 0;
    __try { l = Read<U8>(chr + 0x730); } __except (EXCEPTION_EXECUTE_HANDLER) { l = 0; }
    return static_cast<U8>(l < 1 ? 1 : l > 3 ? 3 : l);
}

// ---- 指巫女 / 协力: the settlement of a hit on a downed player
struct HitNote { std::uint64_t steam{}; std::uint64_t at{}; };
inline SRWLOCK rescueLock = SRWLOCK_INIT;
inline HitNote lastRescuer{}; inline HitNote coopSent[6]{};
inline std::atomic<unsigned> rescueLogs{};
// A downed ally with no player behind it (F6's rescue
// target, the m35_90 tutorial ally) is settled here, on this machine: a PlayerIns that is neither the local player nor a roster
// teammate, near-death byte +0x710 == 1, rescue gauge +0x714 > 0, HP 0 (as F6 DebugRescueNpcPatch ReadHitFrame). Its hits: 指巫女
// x1.6 here; RescueAfter reads the gauge again, and a hit that took it down is a rescue hit (协力 +1 stack), one that emptied it
// the revive (the reviver's side as Revived; the ally gets 8973016 + 8973017). Frame does both (LocalFrame), not the settlement.
struct LocalDown { UP victim{}; float gauge{}; };
inline LocalDown localHit{};                       // the game thread: RescueBefore sets it, RescueAfter of the same settlement takes it
inline std::atomic<U32> localHits{}; inline std::atomic<UP> localRevive{};
inline bool LocalAlly(UP victim, float& gauge) noexcept {
    gauge = 0.f; std::uint64_t steam = 0;
    if (Mate(victim, steam)) return false;
    __try {
        if (Read<UP>(victim) != imageBase + sinner_native::PlayerVtable || Read<U8>(victim + 0x710) != 1 || Hp(victim) != 0) return false;
        gauge = Read<float>(victim + 0x714);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return gauge > 0.f && gauge < 1.0e6f;
}
bool RescueBefore(UP module, UP attacker, UP hit, float& saved) noexcept {
    saved = 0.f; localHit = LocalDown{};
    if (!live.load(std::memory_order_relaxed) || !module || !attacker || !hit) return false;
    const UP victim = Read<UP>(module + 8), local = LocalPlayer();
    if (!victim || !local || victim == attacker) return false;
    std::uint64_t steam = 0; bool scale = false; const char* side = "";
    const std::uint64_t now = GetTickCount64();
    if (victim == local) {   // the downed player's machine settles the teammate's hit
        if (!selfDown.load(std::memory_order_relaxed) || !Mate(attacker, steam)) return false;
        AcquireSRWLockExclusive(&rescueLock);
        lastRescuer = HitNote{steam, now};
        HitNote* slot = nullptr; HitNote* oldest = &coopSent[0];
        for (auto& c : coopSent) { if (c.steam == steam) { slot = &c; break; } if (c.at < oldest->at) oldest = &c; }
        if (!slot) { slot = oldest; *slot = HitNote{steam, 0}; }
        const bool send = steam && now - slot->at >= kCoopHitMs;
        if (send) slot->at = now;
        ReleaseSRWLockExclusive(&rescueLock);
        if (send) Queue(1, steam);
        scale = MateHolds(attacker, steam, BitMaiden, Maiden); side = "owner";
    } else if (attacker == local) {
        const U32 held = heldMask.load(std::memory_order_relaxed); float gauge = 0.f;
        if (Mate(victim, steam)) {   // a teammate's copy: its machine settles the hit, this is in case ours does too
            if (!(held & HMaiden) || Hp(victim) != 0) return false;
            scale = true; side = "attacker";
        } else if ((held & (HMaiden | HCoop)) && LocalAlly(victim, gauge)) {
            localHit = LocalDown{victim, gauge};
            scale = (held & HMaiden) != 0; side = "local";
        } else return false;
    } else return false;
    if (scale) {
        __try {
            float& v = *reinterpret_cast<float*>(hit + 0x150);
            if (v > 0.f && v < 1.0e7f) { saved = v; v = v * kRescueScale; }
        } __except (EXCEPTION_EXECUTE_HANDLER) { saved = 0.f; }
        if (saved > 0.f && rescueLogs.fetch_add(1, std::memory_order_relaxed) < 200)
            Log("AB10_RESCUE_SCALE|side=%s|steam=%llx|attack=%u|value=%.3f->%.3f", side, static_cast<unsigned long long>(steam), Read<U32>(hit + 0x40), static_cast<double>(saved), static_cast<double>(saved * kRescueScale));
    }
    return saved > 0.f || localHit.victim != 0;
}
void RescueAfter(UP hit, float saved) noexcept {
    if (saved > 0.f) { __try { *reinterpret_cast<float*>(hit + 0x150) = saved; } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    const LocalDown d = localHit; localHit = LocalDown{};
    if (!d.victim) return;
    float after = d.gauge;
    __try { after = Read<float>(d.victim + 0x714, d.gauge); } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!(after < d.gauge)) return;   // no rescue progress: not a rescue hit
    localHits.fetch_add(1, std::memory_order_relaxed);
    if (after <= 0.f) localRevive.store(d.victim, std::memory_order_relaxed);
    if (rescueLogs.fetch_add(1, std::memory_order_relaxed) < 200)
        Log("AB10_LOCAL_RESCUE|ally=%p|gauge=%.1f->%.1f|scaled=%d", reinterpret_cast<void*>(d.victim), static_cast<double>(d.gauge), static_cast<double>(after), saved > 0.f ? 1 : 0);
}

// ---- 月之公主的命运
struct Frost { float x{}, y{}, z{}; std::uint64_t at{}; };
inline SRWLOCK moonLock = SRWLOCK_INIT;
inline Frost frost[8]{}; inline U32 frostN{};
inline Frost claim{}; inline U32 claimSlot{}; inline bool claimOn{};
inline std::uint64_t moonAt{};
void FrostBirth(float x, float y, float z, std::uint64_t now) noexcept {
    if (!live.load(std::memory_order_relaxed) || !(heldMask.load(std::memory_order_relaxed) & HMoon)) return;
    AcquireSRWLockExclusive(&moonLock); if (frostN < 8) frost[frostN++] = Frost{x, y, z, now}; ReleaseSRWLockExclusive(&moonLock);
}
bool ClaimBurst(UP body, int attack, UP param, std::uint64_t now) noexcept {
    if (attack < static_cast<int>(kMoonAtk) || attack > static_cast<int>(kMoonAtk + 5)) return false;
    if (std::fabs(Read<float>(param + 0x10) - .25F) > .0001F) return false;
    const U32 slot = static_cast<U32>(attack) - kMoonAtk + 1u;
    const UP data = LocalData();
    bool match = false; Frost c{};
    AcquireSRWLockExclusive(&moonLock);
    if (claimOn && claimSlot == slot && slot == LocalSlot(data) && now >= claim.at && now - claim.at < kMoonClaimMs) { match = true; c = claim; claimOn = false; }
    ReleaseSRWLockExclusive(&moonLock);
    if (match) { const float p[3] = {c.x, c.y + .05F, c.z}; __try { memcpy(reinterpret_cast<void*>(body + 0x10), p, sizeof p); } __except (EXCEPTION_EXECUTE_HANDLER) { match = false; } }
    if (Budget()) Log("AB10_MOON_BURST|slot=%u|moved=%d", slot, match ? 1 : 0);
    return match;
}
// every flight fx (FateSignals.h FateFlightFxHook, before the fate bridge): the frostbite notice, and this slot's burst
void FlightFx(UP body, int fx) noexcept {
    if (!body || (fx != -1 && fx != kMoonFx) || !live.load(std::memory_order_relaxed) || !(heldMask.load(std::memory_order_relaxed) & HMoon)) return;
    const UP param = ::fate_signals::Param(body); if (!param) return;
    const int attack = Read<int>(param, -1); const std::uint64_t now = GetTickCount64();
    if (fx == kMoonFx) { (void)ClaimBurst(body, attack, param, now); return; }
    if (attack != 2 || Read<int>(param + 4) != -1 || Read<int>(param + ::fate_native_abi::signalOffset) != kFrostSignal
        || std::fabs(Read<float>(param + 0x10) - .5F) > .0001F || std::fabs(Read<float>(param + ::fate_native_abi::radiusOffset) - 7.0F) > .0001F) return;
    const ::fate_signals::Position p = Read<::fate_signals::Position>(body + 0x10);
    if (::fate_signals::Valid(p)) FrostBirth(p.x, p.y, p.z, now);
}
inline void MoonFrame(UP chr, std::uint64_t now) noexcept {
    Frost got[8]{}; U32 n = 0;
    AcquireSRWLockExclusive(&moonLock); n = frostN; for (U32 i = 0; i < n; ++i) got[i] = frost[i]; frostN = 0; ReleaseSRWLockExclusive(&moonLock);
    if (!n || !(heldMask.load() & HMoon) || now - moonAt < kMoonIcdMs || Hp(chr) <= 0) return;
    ::fate_signals::Position me{}; if (!::fate_signals::GetPosition(chr, me)) return;
    const U32 slot = LocalSlot(LocalData()); if (!slot || slot > 6) return;
    for (U32 i = 0; i < n; ++i) {
        const float dx = got[i].x - me.x, dy = got[i].y - me.y, dz = got[i].z - me.z, d2 = dx * dx + dy * dy + dz * dz;
        if (!(d2 <= kMoonRange2) || now - got[i].at > 1000) continue;
        moonAt = now;
        // no dark moon burst (header); the frostbite summons 灵体布莱泽 (BlaiddSummon.inc) when he is off cooldown
        const bool summoned = blaidd::Moon(chr, got[i].x, got[i].y, got[i].z, now);
        if (Budget()) Log("AB10_MOON|slot=%u|distance=%.2f|queued=%u|summoned=%u", slot, static_cast<double>(std::sqrt(d2)), n, unsigned(summoned));
        break;
    }
}

// ---- 死斗的赐福
inline U32 deathRow{}; inline unsigned againLogs{};
inline void DeathFrame(UP chr, UP data) noexcept {
    U32 tier = 0; int cur = -1, cap = 0;
    if ((heldMask.load() & HDeath) && items::FlaskNative()) {
        cur = items::FlaskCount(chr); cap = Read<U8>(data + 0xFF);
        if (cur >= 0 && cap > 0) {
            const int used = (cap - std::min(cur, cap)) * 100;
            tier = cur == 0 ? 5u : used >= 80 * cap ? 4u : used >= 60 * cap ? 3u : used >= 40 * cap ? 2u : used >= 20 * cap ? 1u : 0u;
        }
    }
    const U32 want = tier ? kDeathTier + tier - 1u : 0u;
    if (want == deathRow) {
        if (want && Hp(chr) > 0 && !Has(chr, want)) {   //diag: a row that keeps falling off shows here
            Apply(chr, want, "deathmatch_again", true);
            if (againLogs++ < 20) Log("AB10_DEATHMATCH_AGAIN|row=%u|on=%u", want, unsigned(Has(chr, want)));
        }
        return;
    }
    if (deathRow) Remove(chr, deathRow, "deathmatch_swap", true);
    if (want) Apply(chr, want, "deathmatch", true);
    Log("AB10_DEATHMATCH|row=%u->%u|flask=%d/%d|on=%u", deathRow, want, cur, cap, want ? unsigned(Has(chr, want)) : 0u);
    deathRow = want;
}

// ---- 协力的赐福 stacks
inline U32 coopN{}, coopRow{}; inline std::uint64_t coopUntil{}, coopHitAt{}, reviveAt{};
inline void CoopSet(UP chr, U32 n, std::uint64_t now, const char* why) noexcept {
    if (coopRow && Has(chr, coopRow)) Remove(chr, coopRow, why, true);
    coopN = std::min(n, kCoopMax); coopRow = coopN ? kCoopStack + coopN - 1u : 0u;
    if (coopRow) Apply(chr, coopRow, why, true);
    coopUntil = coopN ? now + kCoopMs : 0;
    if (Budget()) Log("AB10_COOP|stacks=%u|why=%s|on=%u", coopN, why, coopRow ? unsigned(Has(chr, coopRow)) : 0u);
}
inline void CoopFrame(UP chr, std::uint64_t now) noexcept {
    if (!coopN) return;
    if (now >= coopUntil || (Hp(chr) > 0 && !Has(chr, coopRow))) { if (coopRow && Has(chr, coopRow)) Remove(chr, coopRow, "coop_end", true); coopN = 0; coopRow = 0; coopUntil = 0; Log("AB10_COOP|stacks=0|why=end"); }
}
inline bool SkillOne(UP chr) noexcept { const UP s = skillcharge::Module(chr); int c = -1, cap = -1; return s && skillcharge::GiveOne(s, c, cap); }
// the reviver's side (event 2 from the revived player)
inline void Revived(std::uint64_t from, std::uint64_t now) noexcept {
    const UP chr = LocalPlayer(); const U32 m = heldMask.load();
    if (!chr || !live.load() || !(m & (HMaiden | HCoop)) || now - reviveAt < kReviveIcdMs) return;
    reviveAt = now;
    bool skill = false;
    if (m & HMaiden) { Apply(chr, kMaidenSelf, "maiden_self", true); skill = SkillOne(chr); Renew(chr, kMaidenBuff, "maiden_buff"); }
    if (m & HCoop) CoopSet(chr, coopN + 10u, now, "coop_revive");
    Log("AB10_REVIVED_MATE|mate=%llx|maiden=%u|coop=%u|skill=%d|buff=%u", static_cast<unsigned long long>(from), (m & HMaiden) ? 1u : 0u, (m & HCoop) ? 1u : 0u, skill ? 1 : 0, unsigned(Has(chr, kMaidenBuff)));
}
inline void CoopHit(std::uint64_t from, std::uint64_t now) noexcept {
    const UP chr = LocalPlayer();
    if (!chr || !live.load() || !(heldMask.load() & HCoop) || now - coopHitAt < kCoopHitMs) return;
    coopHitAt = now; CoopSet(chr, coopN + 1u, now, "coop_hit");
    (void)from;
}
// what the settlement saw on a downed ally this machine settles (RescueAfter)
inline UP allyUp{}; inline std::uint64_t allyUntil{};   // the revived ally's rows wait for its HP (it comes back a moment later)
inline void LocalFrame(std::uint64_t now) noexcept {
    if (localHits.exchange(0, std::memory_order_relaxed)) CoopHit(0, now);
    if (const UP ally = localRevive.exchange(0, std::memory_order_relaxed)) {
        const U32 m = heldMask.load();
        quest::jiahao::Rescued(DownLevel(ally), "local");   //  嘉豪之路 豪意值
        Revived(0, now);
        if (m & HMaiden) { allyUp = ally; allyUntil = now + 5000; }
        Log("AB10_LOCAL_REVIVE|ally=%p|maiden=%u|coop=%u|coop_stacks=%u", reinterpret_cast<void*>(ally), (m & HMaiden) ? 1u : 0u, (m & HCoop) ? 1u : 0u, coopN);
    }
    if (!allyUp) return;
    int hp = -1; bool same = false;
    __try { same = Read<UP>(allyUp) == imageBase + sinner_native::PlayerVtable; hp = same ? Hp(allyUp) : -1; } __except (EXCEPTION_EXECUTE_HANDLER) { same = false; }
    if (same && now < allyUntil && hp > 0) { Apply(allyUp, kMaidenMate, "maiden_ally", true); Renew(allyUp, kMaidenBuff, "maiden_ally_buff"); Log("AB10_LOCAL_ALLY_BUFF|ally=%p|hp=%d|on=%u", reinterpret_cast<void*>(allyUp), hp, unsigned(Has(allyUp, kMaidenBuff))); allyUp = 0; }
    else if (!same || now >= allyUntil) { Log("AB10_LOCAL_ALLY_BUFF|ally=%p|dropped=%s", reinterpret_cast<void*>(allyUp), same ? "timeout" : "gone"); allyUp = 0; }
}
// 嘉豪之路: revives by a revive marker, not by hits:
// 705020 不朽进军 (Revenant ult, bullet 30905005) and 1260202 (its copy: 夜咒 救世骨矛, Guardian ult blast / landing pull-up
// 1262656). HKS NearDeathCommonFunction gets up the moment one is on and no hit settles here, so found no rescuer
// (AB10_SELF_UP|no_rescuer). A poll that sees one while down (not the down's first poll: 705020 stays on until the next down's
// NearDeathStart_onActivate puts 705021 on, so that poll may still see the old one) or at the poll that sees the player up (705020 is
// still on then, 1260202 lasts 1 s) picks the reviver once: among living teammates within kMarkRange m the nearest one carrying the
// same marker (the caster gets it too: effectTargetSelf 1), else the nearest. That teammate gets event 3 = the revive for 嘉豪之路
// only (指巫女 / 协力 stay with revives by hits). The marker wins over a hit-rescuer of the last kRescuerMs.
inline constexpr U32 kReviveMarks[2] = {705020u, 1260202u};
inline constexpr std::uint64_t kMarkMs = 5000;
inline constexpr float kMarkRange = 60.f;
struct MarkNote { std::uint64_t steam{}, at{}; U32 mark{}; float distance{}; bool carries{}; U32 mates{}; };
inline MarkNote markNote{};
inline MarkNote MarkReviver(UP chr, U32 mark, std::uint64_t now) noexcept {
    MarkNote best{}; best.at = now; best.mark = mark; best.distance = -1.f;
    UP actor[6]{}; std::uint64_t steam[6]{}; U32 n = 0;
    // A revive mark is rare. Resolve the current group before asking for positions.
    const UP world = sinner_native::World();
    if (world && sinner_native::RosterAbi()) n = sinner_native::Teammates(world, actor, 6);
    for (U32 i = 0; i < n; ++i) steam[i] = sinner_native::SteamOf(actor[i]);
    best.mates = n;
    ::fate_signals::Position me{};
    if (!::fate_signals::GetPosition(chr, me)) return best;
    for (U32 i = 0; i < n; ++i) {
        ::fate_signals::Position p{};
        if (!actor[i] || !steam[i] || !::fate_signals::Alive(actor[i]) || !::fate_signals::GetPosition(actor[i], p)) continue;
        const float d = std::sqrt(::fate_signals::Distance2(p, me));
        if (!(d <= kMarkRange)) continue;
        const bool carries = Has(actor[i], mark);
        if (best.steam && (best.carries > carries || (best.carries == carries && best.distance <= d))) continue;
        best.steam = steam[i]; best.distance = d; best.carries = carries;
    }
    return best;
}
// the revived player's side: near-death 2099 ended with HP
inline bool wasDown{};
inline U8 downLevel{};   //  嘉豪之路 豪意值: this down's level, sent to the reviver with event 2 / 3
inline void DownFrame(UP chr, std::uint64_t now) noexcept {
    bool nd = false; U8 marks[2]{};
    if (!Present(chr, kReviveMarks, 2, marks, &nd, false)) return;
    const bool was = wasDown; wasDown = nd; selfDown = nd;
    if (nd) { const U8 l = DownLevel(chr); if (!was || l > downLevel) downLevel = l; }
    if (nd && !was) markNote = MarkNote{};
    if (was && !markNote.at && (marks[0] || marks[1])) {
        markNote = MarkReviver(chr, marks[0] ? kReviveMarks[0] : kReviveMarks[1], now);
        Log("AB10_REVIVE_MARK|mark=%u|reviver=%llx|distance=%.1f|carries=%d|mates=%u|down=%d", markNote.mark, static_cast<unsigned long long>(markNote.steam), static_cast<double>(markNote.distance), markNote.carries ? 1 : 0, markNote.mates, nd ? 1 : 0);
    }
    if (!was || nd || Hp(chr) <= 0) return;
    if (markNote.at && now - markNote.at <= kMarkMs) {
        const MarkNote k = markNote; markNote = MarkNote{};
        if (k.steam) Queue(3, k.steam, downLevel);
        Log("AB10_SELF_UP|mark=%u|reviver=%llx|down_level=%u", k.mark, static_cast<unsigned long long>(k.steam), unsigned(downLevel));
        return;
    }
    markNote = MarkNote{};
    HitNote last{};
    AcquireSRWLockShared(&rescueLock); last = lastRescuer; ReleaseSRWLockShared(&rescueLock);
    if (!last.at || now - last.at > kRescuerMs) { Log("AB10_SELF_UP|no_rescuer"); return; }
    const UP handle = Read<UP>(chr + 0x728);
    UP actor = 0; std::uint64_t steam = last.steam;
    AcquireSRWLockShared(&mateLock);
    for (U32 i = 0; i < mateN; ++i) if (handle && Read<UP>(mateActor[i] + 8) == handle) { actor = mateActor[i]; if (mateSteam[i]) steam = mateSteam[i]; }
    if (!actor) for (U32 i = 0; i < mateN; ++i) if (mateSteam[i] == last.steam) actor = mateActor[i];
    ReleaseSRWLockShared(&mateLock);
    const bool maiden = actor && MateHolds(actor, steam, BitMaiden, Maiden);
    bool skill = false;
    if (maiden) { Apply(chr, kMaidenMate, "maiden_mate", true); skill = SkillOne(chr); Renew(chr, kMaidenBuff, "maiden_buff"); }
    Queue(2, steam, downLevel);
    Log("AB10_SELF_UP|reviver=%llx|by_handle=%d|maiden=%d|skill=%d|down_level=%u", static_cast<unsigned long long>(steam), actor && handle && Read<UP>(actor + 8) == handle ? 1 : 0, maiden ? 1 : 0, skill ? 1 : 0, unsigned(downLevel));
}

// ---- 调香师 / 道具恢复: the consume of a used item
//the game takes a used item in two places. 0x140670430 (packed
// item, amount) by item; throwables (壶) and the eaten goods (腌龟脖 1100, 煮螃蟹 820, 肉块 ...) go through 0x140669AE0 instead
// (PlayerIns vtable +0x2E8: player, &packed item, inventory index -> 0x1401F12B0(inventory, index, ..) -> the same
// 0x1401F06B0(inventory, index, -1); true back), which neither counted nor 道具恢复 saw. Both hooks share Decide(); one use
// that reaches both within kSameUseMs counts once and gets the same answer (kept = the original is skipped, as before).
using ConsumeFn = void(__fastcall*)(UP, U32, int);
using ConsumeAtFn = bool(__fastcall*)(UP, const U32*, int);
inline ConsumeFn consumeOriginal{};
inline ConsumeAtFn consumeAtOriginal{};
inline constexpr UP ConsumeRva = 0x670430, ConsumeAtRva = 0x669AE0;
inline constexpr U8 ConsumeBytes[15] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20};
inline constexpr U8 ConsumeAtBytes[16] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x60, 0x41, 0x8B, 0xF0};
inline constexpr std::uint64_t kSameUseMs = 100;
inline std::atomic<U32> lastUseId{};
inline std::atomic<std::uint64_t> lastUseAt{};
inline std::atomic<bool> lastUseKept{}, consumeAtOk{};
inline std::atomic<std::uint64_t> permanentAt{};
// a goods the use does not take (EquipParamGoods isConsume, +0x48 bit 7, clear): 召咒魂铃 and the like
inline bool Permanent(U32 id) noexcept {
    struct { int id{-1}; U32 occurrence{}; UP fields{}; } r;
    __try {
        Fn<UP(__fastcall*)(void*, int)>(personal_tier::lookupRva)(&r, static_cast<int>(id));
        return r.fields && Read<std::int8_t>(r.fields + 0x48) >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline U32 PerfumerPct(U32 before) noexcept { U32 st = 0; while (st < 3 && before >= kPerfumerGoals[st]) ++st; return kPerfumerPct[st]; }
inline U32 UseId(U32 item) noexcept { return (item & 0xF0000000u) == 0x40000000u ? (item & 0x0FFFFFFFu) : item; }
inline bool Counts(UP player, U32 id, U32 m) noexcept {
    return live.load(std::memory_order_relaxed) && player && player == LocalPlayer() && (m & (HPerfumer | HRestore)) && items::Goods(id);
}
// true = keep the item (skip the original)
inline bool Decide(U32 id, U32 m, const char* path) noexcept {
    const std::uint64_t now = GetTickCount64();
    if (lastUseId.load() == id && now - lastUseAt.load() < kSameUseMs) {
        if (Budget()) Log("AB10_ITEM_USE_SAME|goods=%u|path=%s|kept=%d", id, path, lastUseKept.load() ? 1 : 0);
        return lastUseKept.load();
    }
    const bool permanent = Permanent(id);
    U32 restore = 0;   // 1 = asked, 2 = a permanent item within the 8 s interval
    if (m & HRestore) {
        if (!permanent || now - permanentAt.load() >= kPermanentIcdMs) { restoreAsk.store(1); restore = 1; if (permanent) permanentAt.store(now); }
        else restore = 2;
    }
    bool keep = false; U32 before = 0, pct = 0;
    if ((m & HPerfumer) && !permanent) { before = uses.fetch_add(1); pct = PerfumerPct(before); keep = static_cast<U32>(rng(100)) < pct; }
    lastUseId.store(id); lastUseAt.store(now); lastUseKept.store(keep);
    if (Budget()) Log("AB10_ITEM_USE|goods=%u|path=%s|permanent=%d|perfumer=%u|count=%u|pct=%u|kept=%d|restore=%u", id, path, permanent ? 1 : 0,
                      ((m & HPerfumer) && !permanent) ? 1u : 0u, before + 1u, pct, keep ? 1 : 0, restore);
    return keep;
}
void __fastcall ConsumeHook(UP player, U32 item, int amount) noexcept {
    const U32 id = UseId(item), m = heldMask.load(std::memory_order_relaxed);
    if (amount == 1) ::style::Used(player, id);
    if (amount != 1 || !Counts(player, id, m) || !Decide(id, m, "item")) consumeOriginal(player, item, amount);
}
//0x140669AE0 also takes the bag item a
// ground swap gives up; keeping it there copied the item. Only the item-use pass 0x140410220 (TAE; call [rax+2E8] at
// 0x1404103D6) is a use, and so is GF 能工巧匠's take of an item it fires from a crossbow (TakeLikeThrow calls the same vtable
// slot so 调香师 applies to it); any other caller takes the item natively and is logged with its return address.
inline constexpr UP ConsumeAtUseRet = 0x4103DC;
inline bool UseCaller(UP ret) noexcept {
    if (ret == imageBase + ConsumeAtUseRet) return true;
    HMODULE from = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(ret), &from)) return false;
    return from && from == GetModuleHandleW(L"NightreignGameplayFixes.dll");
}
bool __fastcall ConsumeAtHook(UP player, const U32* item, int index) noexcept {
    const UP ret = reinterpret_cast<UP>(_ReturnAddress());   // reached by jumps, so this is the native caller
    U32 packed = 0;
    __try { packed = item ? *item : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { packed = 0; }
    const U32 id = UseId(packed), m = heldMask.load(std::memory_order_relaxed);
    if (packed && index >= 0 && UseCaller(ret)) ::style::Used(player, id);
    if (!packed || index < 0 || !Counts(player, id, m)) return consumeAtOriginal(player, item, index);
    if (!UseCaller(ret)) {
        if (Budget()) Log("AB10_ITEM_TAKE_NOT_USE|goods=%u|index=%d|ret=%llX", id, index, static_cast<unsigned long long>(ret - imageBase));
        return consumeAtOriginal(player, item, index);
    }
    if (!Decide(id, m, "slot")) return consumeAtOriginal(player, item, index);
    return true;   // the native result of a done use
}
bool Prepare(std::vector<Patch>& patches) noexcept {
    const bool g1 = ExactGuard(ConsumeRva, ConsumeBytes, sizeof ConsumeBytes), g2 = ExactGuard(ConsumeAtRva, ConsumeAtBytes, sizeof ConsumeAtBytes);
    if (!g1 && !g2) { Log("AB10_PREPARE|consume=0|consume_at=0|guard"); return false; }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase); const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase + dos->e_lfanew);
    U8* page = static_cast<U8*>(NearMemory(imageBase, nt->OptionalHeader.SizeOfImage)); if (!page) { Log("AB10_PREPARE|consume=0|near_memory"); return false; }
    const UP at = reinterpret_cast<UP>(page);
    Patch p1{}, p2{};
    if (g1) {   // trampoline page+0, relay page+0x40
        Code t; t.b.assign(ConsumeBytes, ConsumeBytes + sizeof ConsumeBytes); t.absolute(imageBase + ConsumeRva + sizeof ConsumeBytes); memcpy(page, t.b.data(), t.b.size());
        Code r; r.absolute(reinterpret_cast<UP>(&ConsumeHook)); memcpy(page + 0x40, r.b.data(), r.b.size());
        p1 = JumpPatch(imageBase + ConsumeRva, ConsumeBytes, sizeof ConsumeBytes, at + 0x40);
    }
    if (g2) {   // trampoline page+0x80, relay page+0xC0
        Code t; t.b.assign(ConsumeAtBytes, ConsumeAtBytes + sizeof ConsumeAtBytes); t.absolute(imageBase + ConsumeAtRva + sizeof ConsumeAtBytes); memcpy(page + 0x80, t.b.data(), t.b.size());
        Code r; r.absolute(reinterpret_cast<UP>(&ConsumeAtHook)); memcpy(page + 0xC0, r.b.data(), r.b.size());
        p2 = JumpPatch(imageBase + ConsumeAtRva, ConsumeAtBytes, sizeof ConsumeAtBytes, at + 0xC0);
    }
    DWORD old = 0;
    if (!VirtualProtect(page, 0x10000, PAGE_EXECUTE_READ, &old)) { Log("AB10_PREPARE|consume=0|protect"); return false; }
    FlushInstructionCache(GetCurrentProcess(), page, 0x100);
    if (p1.address) { consumeOriginal = reinterpret_cast<ConsumeFn>(at); patches.push_back(p1); consumeOk = true; }
    if (p2.address) { consumeAtOriginal = reinterpret_cast<ConsumeAtFn>(at + 0x80); patches.push_back(p2); consumeAtOk = true; }
    Log("AB10_PREPARE|consume=%d|consume_at=%d|rva=%llX,%llX", consumeOk.load() ? 1 : 0, consumeAtOk.load() ? 1 : 0,
        static_cast<unsigned long long>(ConsumeRva), static_cast<unsigned long long>(ConsumeAtRva));
    return consumeOk.load() || consumeAtOk.load();
}
inline bool Shorten(UP chr, float seconds, int& before, int& after) noexcept {
    before = after = -1;
    const UP s = skillcharge::Module(chr); if (!s) return false;
    __try {
        std::int8_t& cur = *reinterpret_cast<std::int8_t*>(s + 0x20); const int cap = *reinterpret_cast<std::int8_t*>(s + 0x21);
        float& acc = *reinterpret_cast<float*>(s + 0x24); const float cd = *reinterpret_cast<float*>(s + 0x28);
        before = after = cur;
        if (cur < 0 || cap <= 0 || cur >= cap || !(cd > .1f && cd < 1000.f) || !(acc >= 0.f && acc < 1000.f)) return false;
        float a = acc + seconds; int c = cur;
        while (c < cap && a >= cd) { a -= cd; ++c; }
        if (c >= cap) a = 0.f;
        cur = static_cast<std::int8_t>(c); acc = a; after = c;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline std::uint64_t restoreAt{};
inline void RestoreFrame(UP chr, std::uint64_t now) noexcept {
    if (!restoreAsk.load(std::memory_order_relaxed) || now - restoreAt < kRestoreIcdMs) return;
    restoreAsk.store(0);
    const U32 n = std::min<U32>(restoreN.load(), (1u << kRestoreRows) - 1u);
    if (!n || Hp(chr) <= 0) return;
    restoreAt = now;
    for (U32 b = 0; b < kRestoreRows; ++b) if (n >> b & 1u) Apply(chr, kRestore + b, "item_restore", true);
    int before = -1, after = -1; const bool ok = Shorten(chr, kRestoreSkillSec * static_cast<float>(n), before, after);
    if (Budget()) Log("AB10_ITEM_RESTORE|copies=%u|skill=%d|charges=%d->%d", n, ok ? 1 : 0, before, after);
}

// ---- 质变：仿身
struct MimicJob { UP player{}; U32 role{}; std::uint64_t at{}; };
inline MimicJob mimicJob{};
void MimicStart(UP player, U32 role) noexcept {
    U32 created = 0; const bool ok = NativeChoiceReward(player, MimicLot, role, created);
    Log("AB10_MIMIC|choice=1|created=%u|complete=%d", created, ok ? 1 : 0);
    mimicJob = MimicJob{player, role, GetTickCount64() + kMimicGapMs};
}
inline void MimicFrame(UP data, UP chr, std::uint64_t now) noexcept {
    if (!mimicJob.at || now < mimicJob.at) return;
    if (mimicJob.player != chr || mimicJob.role != LocalSlot(data)) { Log("AB10_MIMIC|choice=2|dropped=player_changed"); mimicJob = MimicJob{}; return; }
    if (stone.stage != StoneStage::Idle || stoneRequests.load()) return;
    U32 created = 0; const bool ok = NativeChoiceReward(chr, MimicLot, mimicJob.role, created);
    Log("AB10_MIMIC|choice=2|created=%u|complete=%d", created, ok ? 1 : 0);
    mimicJob = MimicJob{};
}

// ---- per frame while the run is live (RelicSystem.h Tick), and at the hub
// quest::Tick runs before this module's 100 ms poll and departure Off. Retire only this
// card on a station change, including the shared hooks' cached answer for the last use.
inline void PracticePerfumer(bool on, const char* why) noexcept {
    if (!on) heldMask.fetch_and(~U32(HPerfumer));
    const U32 previous = uses.exchange(0);
    lastUseId = 0; lastUseAt = 0; lastUseKept = false;
    if (on) heldMask.fetch_or(HPerfumer);
    quest::Relic(kQuestIndex, on, 0, 0, kPerfumerGoals, 3);
    Log("AB10_PERFUMER_PRACTICE|on=%u|why=%s|previous_uses=%u", on ? 1u : 0u, why, previous);
}
inline std::uint64_t pollAt{}, mateAt{};
inline U32 heldLogged{~0u};
inline U32 NodeCount(UP chr, U32 id) noexcept {
    U32 n = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return 0;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) if (Read<U32>(node + 8) == id) ++n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return n;
}
inline void Poll(UP chr, std::uint64_t now, bool hub) noexcept {
    U8 on[7]{}; U32 m = 0;
    if (Present(chr, kHeldIds, 7, on, nullptr)) for (U32 i = 0; i < 7; ++i) if (on[i]) m |= 1u << i;
    const U32 n = (m & HRestore) ? NodeCount(chr, ItemRestore) : 0u;
    heldMask.store(m); restoreN.store(n);
    if (m != heldLogged) { heldLogged = m; Log("AB10_HELD|mask=%x|restore_copies=%u|consume_hook=%u|consume_at_hook=%u", m, n, consumeOk.load() ? 1u : 0u, consumeAtOk.load() ? 1u : 0u); }
    if (now - mateAt >= kMateMs) {
        mateAt = now;
        const UP world = sinner_native::World(); UP found[6]{};
        const U32 k = world ? sinner_native::Teammates(world, found, 6) : 0u;
        if (rosterAbi < 0) rosterAbi = sinner_native::RosterAbi() ? 1 : 0;
        std::uint64_t steam[6]{}; for (U32 i = 0; i < k && i < 6; ++i) steam[i] = rosterAbi > 0 ? sinner_native::SteamOf(found[i]) : 0;
        AcquireSRWLockExclusive(&mateLock); mateN = std::min<U32>(k, 6); for (U32 i = 0; i < 6; ++i) { mateActor[i] = i < mateN ? found[i] : 0; mateSteam[i] = i < mateN ? steam[i] : 0; } ReleaseSRWLockExclusive(&mateLock);
        const bool r = mateN > 0 || sinner_invasion::coop::party.count >= 2;
        if (room.exchange(r) != r) Log("AB10_ROOM|on=%d|mates=%u", r ? 1 : 0, mateN);
    }
    if (!hub || (quest::state.practice & quest::kPracticePerfumer)) {
        const U32 count = uses.load();
        quest::Relic(kQuestIndex, (m & HPerfumer) != 0, count, count, kPerfumerGoals, 3);
    }
}
// RelicSystem.h runs Frame in the roundtable
// too, and Off at the run's start so nothing from there rides in.
void Frame(UP data, UP chr, std::uint64_t now, bool hub) noexcept {
    if (!chr || chr != LocalPlayer()) return;
    live = true;
    if (now - pollAt >= kPollMs) { pollAt = now; Poll(chr, now, hub); DownFrame(chr, now); DeathFrame(chr, data); }
    MoonFrame(chr, now); RestoreFrame(chr, now); LocalFrame(now); CoopFrame(chr, now); MimicFrame(data, chr, now);
    blaidd::Frame(chr, now);
}
void Off(UP chr) noexcept {
    if (live.exchange(false)) Log("AB10_OFF|uses=%u|coop=%u|death_row=%u", uses.load(), coopN, deathRow);
    if (chr) { if (deathRow && Has(chr, deathRow)) Remove(chr, deathRow, "hub", true); if (coopRow && Has(chr, coopRow)) Remove(chr, coopRow, "hub", true); }
    deathRow = coopN = coopRow = 0; coopUntil = 0; uses = 0; restoreAsk = 0; heldMask = 0; restoreN = 0; selfDown = false; wasDown = false; downLevel = 0; markNote = MarkNote{};
    blaidd::Off();
    mimicJob = MimicJob{}; heldLogged = ~0u; localHit = LocalDown{}; localHits = 0; localRevive = 0; allyUp = 0; againLogs = 0;
    AcquireSRWLockExclusive(&moonLock); frostN = 0; claimOn = false; ReleaseSRWLockExclusive(&moonLock);
    quest::Relic(kQuestIndex, false, 0, 0, nullptr, 0);
}
void Reset() noexcept {   // another player object: forget its rows (they went with it)
    blaidd::Off();
    deathRow = coopN = coopRow = 0; coopUntil = 0; selfDown = false; wasDown = false; downLevel = 0; markNote = MarkNote{}; heldMask = 0; restoreN = 0; heldLogged = ~0u;
}

// ---- RelicPeers.inc: TRescue (type 10). event 0 = the sender's card bits (every 2 s and on change), 1 = "your hit on me, downed,
// counted" (to the attacker), 2 = "you revived me" (to the reviver;: pad[0] = the down level 1..3). Sent as 40 bytes.
#pragma pack(push, 1)
struct Msg { peers::Head h; U8 event, bits, pad[2]; std::uint64_t to; };
#pragma pack(pop)
static_assert(sizeof(Msg) == 40);
inline U32 pseq{}; inline ULONGLONG bitsAt{}; inline U8 bitsSent{0xFF};
inline U8 MyBits() noexcept { const U32 m = heldMask.load(); return static_cast<U8>(((m & HMaiden) ? BitMaiden : 0) | ((m & HCoop) ? BitCoop : 0) | ((m & HMoon) ? BitMoon : 0)); }
void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept {
    const U8 b = MyBits();
    if (b != bitsSent || now - bitsAt >= kBitsMs) {
        Msg m{}; m.h = peers::Make(static_cast<peers::Type>(kPeerType), p, ++pseq); m.event = 0; m.bits = b;
        peers::SendAll(p, &m, sizeof m); bitsSent = b; bitsAt = now;
    }
    Out take[16]{}; U32 n = 0;
    AcquireSRWLockExclusive(&outLock); n = outN; for (U32 i = 0; i < n; ++i) take[i] = outbox[i]; outN = 0; ReleaseSRWLockExclusive(&outLock);
    for (U32 i = 0; i < n; ++i) {
        if (!sinner_invasion::coop::Member(take[i].to) || take[i].to == p.self) continue;
        Msg m{}; m.h = peers::Make(static_cast<peers::Type>(kPeerType), p, ++pseq); m.event = take[i].event; m.bits = b; m.to = take[i].to;
        m.pad[0] = take[i].level;   // event 2 / 3's down level (older Cores send 0 = level 1 and ignore it)
        const bool ok = peers::s.net.Send(take[i].to, &m, sizeof m);
        if (Budget()) Log("AB10_PEER_SEND|event=%u|to=%llx|ok=%d", unsigned(m.event), static_cast<unsigned long long>(m.to), ok ? 1 : 0);
    }
}
bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept {
    if (n != static_cast<int>(sizeof(Msg))) return false;
    Msg m{}; memcpy(&m, buf, sizeof m);
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&mateLock);
    PeerBits* slot = nullptr; PeerBits* oldest = &peerBits[0];
    for (auto& x : peerBits) { if (x.steam == from) { slot = &x; break; } if (x.at < oldest->at) oldest = &x; }
    if (!slot) slot = oldest;
    *slot = PeerBits{from, m.bits, now};
    ReleaseSRWLockExclusive(&mateLock);
    if (m.event && m.to != sinner_invasion::coop::party.self) return true;
    if (m.event == 1) CoopHit(from, now);
    else if (m.event == 2) { quest::jiahao::Rescued(m.pad[0], "peer"); Revived(from, now); }   //  嘉豪之路 豪意值
    else if (m.event == 3) quest::jiahao::Rescued(m.pad[0], "mark");   //  a revive by 705020 / 1260202 (DownFrame), 嘉豪之路 only
    if (m.event && Budget()) Log("AB10_PEER_TAKE|event=%u|from=%llx|bits=%u", unsigned(m.event), static_cast<unsigned long long>(from), unsigned(m.bits));
    return true;
}
} // namespace ab10
