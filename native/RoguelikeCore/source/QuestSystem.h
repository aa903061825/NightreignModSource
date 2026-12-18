#pragma once
// 任务 (/06): a relic line gives the player a quest for the expedition.
// The line's passive SpEffect is the quest's marker; while the local player has it, Core counts and pays:
// 0 锻造之路 team kills -> a smithing stone per stage through the game's get-item route
//   1 射手大师  bow hits (arrow AtkParam) -> arrow tier marker N (GF MultiShot fires N extra pellets per shot)
//   2 大器晚成  level (rune cut = the line's second passive, vanilla 6840000) -> a three-choice ability orb every level
// (永夜's level-up odds
//                   96/3/1 per choice; at Lv 12 one choice is purple, at Lv 15 one is gold; the quest's own lots)
//   3 升级！大饼超进化！ weapon-skill projectile hits (SkillAtk) -> skill tier marker N (GF MultiShot skill family adds N
//                   copies of every skill projectile, fanned out beside it)
//   4 多重咏唱  spell / incantation projectile hits (SpellAtk) -> spell tier marker N (GF MultiShot spell family, same way)
// Hits come from the resolve-hit observer (ResolveHitObserver.h Complete: before/after HP of the victim, attacker =
// the local). Kills (poison and bleed included,
//every enemy the team kills) = the game's own team 「打倒的敌人」 result counter, with the
// observer's kills as a floor. A quest whose last stage is paid stops counting (a finished quest must not come back).
// Everything resets at the Roundtable Hold, like the 命运轮盘 price.
// Abyss polls EldenNR_QuestPollV1 for the tracker and list; the goals come from QuestPolicy.generated.h.
// Relic-line quests follow the
// policy quests on the board: 5 据点讨伐 · 6 教堂与锻造村 · 7 营地与沼泽 · 8 要塞与遗迹 · 9 塔与寺院 · 10 定时补给. relic_sys counts and
// gives (RelicOutpost.inc layers, RelicItems.inc top-ups) and hands its numbers over through Relic() on this update thread;
// their stages pay nothing here. 11 如履薄冰, the 核心遗物's quest (RelicEngine.inc): count = the orbs banked,
// stages = the nights paid; a death fails it (fails / lost) and it goes on; paid = the orbs the last night gave; risk = the orbs
// a death would take now (was the %). 12 流浪商人 (RelicItems.inc merchant): count = the runes weapon
// sales brought in this run (merchant menu and ground), stages 40000 / 70000 / 110000 / 160000 / 220000 (a weapon then sells for +50 / +100 / +175 / +225 / +275 %).
// 14 嘉豪之路 (namespace jiahao below, relic slot 9); 射手大师 / 升级！大饼超进化！ / 多重咏唱 take at most five
// hits a second (Rated) and have five stages: +1 copy, +12 copy damage, +1 copy, +12 copy damage, +1 copy; copies deal 25 / 37 / 49 % (copySteps -> the
// settlement, IroneyeTripleDamage.h ScaleCopy).
#include "QuestPolicy.generated.h"
#include "QuestSomberAtk.generated.h"
#include "QuestJiahaoPolicy.h"   //  嘉豪之路 / quest copies
#include <cmath>
// Defined later in this translation unit (TalismanPouch.h -> UsableItemOverflow.h).
namespace usable_item_overflow {bool Usable(U32 packed) noexcept; bool FullWithoutStackRoom(UP data, U32 packed, unsigned offered) noexcept;}
namespace talisman_pouch {bool GroundAbi() noexcept;}
namespace relic_sys {namespace eng {bool AwardAbi() noexcept; int AwardLot(U32 lot) noexcept; int AwardLotMade(U32 lot, int& made) noexcept; bool Landed(UP chr, std::uint64_t now) noexcept;}}
namespace relic_sys {namespace eng {int StrongKindForNpc(int npc, const int* lots) noexcept;}}
namespace training_ground {bool PracticeCard(UP player,U32 id) noexcept; void ClearBoost(UP player,U32 q) noexcept;}
namespace recluse_latent {void OverlayTrainingWitch(U32& held, U32* count, U32* done, U32* goalRow, U32 maxTiers, U32 viewCount) noexcept;}
bool ExactGuard(UP rva, const U8* data, std::size_t length);   // ../common/NativePatch.h
namespace quest {
using quest_policy::QuestCount;using quest_policy::MaxTiers;
inline constexpr U32 kRelicQuests = 11, kQuests = QuestCount + kRelicQuests, kTiers = 29;   // 升级补给 every level 2..30; +10 魔女之路
static_assert(MaxTiers <= kTiers && kTiers <= 32 && kQuests <= 32);
inline constexpr std::uint64_t kPollMs = 250, kRetryMs = 2000, kPayGapMs = 1200, kHubPollMs = 1000;
inline constexpr U32 kTries = 5;
// Shared with Abyss (abyss_quest_api.h); the layout is the ABI (v2 = 92 bytes, adds `dropped`; v4 = 356 bytes: 14 stages,
// `dropped` per quest, bit = stage; v5 = 1424 bytes: eleven quests (the relic ones), 29 stages; v6 = 1744 bytes: twelve
// quests (如履薄冰), fails / lost / paid / risk per quest; v7 = 1888 bytes: thirteen quests (流浪商人)).
template <U32 N> struct ViewOf {U32 size, serial, held, level; U32 count[N], done[N], goal[N][kTiers]; U32 dropped[N];
                                 U32 fails[N], lost[N], paid[N], risk[N];};
using View = ViewOf<kQuests>;
static_assert(sizeof(View) == 16 + 4 * kQuests * (7 + kTiers) && sizeof(View) == 2320);   // sixteen quests (魔女之路)
// an Abyss still on v6 gets the first twelve quests (no 流浪商人), so a Core ahead of its Abyss keeps the board;
// v8 the same for an Abyss on v7 (no 调香师), v9 for an Abyss on v8 (no 嘉豪之路), v10 for an Abyss on v9 (no 魔女之路).
using ViewV9 = ViewOf<kQuests - 1>;
static_assert(sizeof(ViewV9) == 2176);
using ViewV8 = ViewOf<kQuests - 2>;
static_assert(sizeof(ViewV8) == 2032);
using ViewV7 = ViewOf<kQuests - 3>;
static_assert(sizeof(ViewV7) == 1888);
using ViewV6 = ViewOf<kQuests - 4>;
static_assert(sizeof(ViewV6) == 1744);
using TierGoals = std::array<U32, kTiers>;
struct State {
    bool practice{};
    U32 serial{}, held{}, level{}, tries{}; std::array<U32, kQuests> count{}, done{}, dropped{};   // dropped: bit per stage
    std::array<U32, kQuests> fails{}, lost{}, paid{}, risk{};   // v6, relic quests only (如履薄冰)
    std::array<TierGoals, kRelicQuests> relicGoal{};   // the relic quests' stage goals as relic_sys gave them
    int killBase{-1}; U32 killNative{}, killSeen{};   // native counter at the start / native delta / observer kills
    U32 killCarry{};   //  the kills from before a rejoin (Fold), on top of the two above
    UP data{}; std::uint64_t lastPoll{}, nextPay{};
    std::array<std::array<std::uint64_t, quest_boost::RateHits>, QuestCount> recent{};   // when the last counted hits came
    std::array<U32, QuestCount> recentAt{}, rateDropped{};
};
// relic_sys -> board (update thread only). reach = what the goals are judged by: the layers, or for 定时补给 the grants
// made (grants × gap; the goals are the grant times so far and the next one, count = the run's clock in seconds).
struct RelicIn {U32 count{}, done{}; TierGoals goal{}; U32 fails{}, lost{}, paid{}, risk{};};
inline U32 relicHeld{};
inline std::array<RelicIn, kRelicQuests> relicIn{};
inline void Relic(U32 k, bool held, U32 count, U32 reach, const U32* goals, U32 n, U32 fails = 0, U32 lost = 0, U32 paid = 0, U32 risk = 0) noexcept {
    if (k >= kRelicQuests) return;
    if (!held || !goals || !n) {relicHeld &= ~(1u << k); return;}
    RelicIn r{}; r.count = count; r.fails = fails; r.lost = lost; r.paid = paid; r.risk = risk;
    for (U32 t = 0; t < n && t < kTiers; ++t) {r.goal[t] = goals[t]; if (reach >= goals[t]) ++r.done;}
    relicIn[k] = r; relicHeld |= 1u << k;
}
inline State state{};
inline SRWLOCK lock = SRWLOCK_INIT;
// Written from the hit path, folded into the state on the update thread. heldMask leaves finished quests out.
inline std::atomic<U32> heldMask{0}, kills{0}, hits{0}, skillHits{0}, spellHits{0};
// Kept for the existing StatsMsg bow-share field. Reward weights no longer use it.
inline std::atomic<U32> runHits{0}, runArrowHits{0};
inline std::atomic<unsigned> observed{0}, killLogs{0}, rateLogs{0};
// the copies' damage steps of the local player's quests (byte c = quest_boost::Copies[c]), read by the settlement.
inline std::atomic<U32> copySteps{0};
// The settled damage of copy row `attack` becomes num / den of itself (false: leave it): every family's copies deal
// quest_boost::Percent(steps) % of their source; the rows deal Copies[c].row %.
inline bool CopyScale(U32 attack, U32& num, U32& den) noexcept {
    const U32 steps = copySteps.load(std::memory_order_relaxed);
    for (U32 c = 0; c < quest_boost::Copies.size(); ++c) {
        const auto& r = quest_boost::Copies[c];
        if (attack < r.first || attack > r.last) continue;
        num = quest_boost::Percent(steps >> (8 * c) & 0xFFu); den = r.row;
        return num != den;
    }
    return false;
}

inline U32 Goal(const State& s, U32 q, U32 t) noexcept {
    if (q < QuestCount) return t < MaxTiers ? quest_policy::Goals[q][t] : 0;
    return q < kQuests && t < kTiers ? s.relicGoal[q - QuestCount][t] : 0;
}
inline U32 Stages(const State& s, U32 q) noexcept {U32 n = 0; while (n < kTiers && Goal(s, q, n)) ++n; return n;}
inline U32 FinishedMask(const State& s) noexcept {U32 m = 0; for (U32 q = 0; q < kQuests; ++q) if (s.done[q] >= Stages(s, q)) m |= 1u << q; return m;}
inline bool ArrowAttack(U32 attack) noexcept {
    return std::binary_search(std::begin(quest_policy::ArrowAtk), std::end(quest_policy::ArrowAtk), attack);
}
inline bool SkillAttack(U32 attack) noexcept {   //  + the spread copies' rows of skills rolled onto other weapons
    return std::binary_search(std::begin(quest_policy::SkillAtk), std::end(quest_policy::SkillAtk), attack) ||
           std::binary_search(std::begin(quest_somber::SkillAtk), std::end(quest_somber::SkillAtk), attack);
}
inline bool SpellAttack(U32 attack) noexcept {
    return std::binary_search(std::begin(quest_policy::SpellAtk), std::end(quest_policy::SpellAtk), attack);
}
// Resolve-hit observer, after a settled hit by the local player (or its possessed body) on an enemy.
inline void Observe(U32 attack, U32 domain, U32 hpBefore, U32 hpAfter) noexcept {
    runHits.fetch_add(1, std::memory_order_relaxed);
    if (ArrowAttack(attack)) runArrowHits.fetch_add(1, std::memory_order_relaxed);
    const U32 held = heldMask.load(std::memory_order_relaxed);
    if (!held) return;
    const bool kill = hpBefore > 0 && hpAfter == 0, arrow = ArrowAttack(attack), skill = SkillAttack(attack), spell = SpellAttack(attack);
    if ((held & 1u) && kill) kills.fetch_add(1, std::memory_order_relaxed);
    if ((held & 2u) && arrow) hits.fetch_add(1, std::memory_order_relaxed);
    if ((held & 8u) && skill) skillHits.fetch_add(1, std::memory_order_relaxed);
    if ((held & 16u) && spell) spellHits.fetch_add(1, std::memory_order_relaxed);
    if (observed.fetch_add(1, std::memory_order_relaxed) < 24 || ((skill || spell) && observed.load(std::memory_order_relaxed) < 64))
        Log("QUEST_HIT|attack=%u|domain=%u|arrow=%u|skill=%u|spell=%u|kill=%u|hp=%u->%u|held=%x", attack, domain, arrow ? 1u : 0u, skill ? 1u : 0u, spell ? 1u : 0u, kill ? 1u : 0u, hpBefore, hpAfter, held);
}
//The team's 「打倒的敌人」: ResultGameData+0x40, the result screen's team header (summary +0x10, field +0x30,
// property 21000). Death processing 0x1403DD3D0 adds 1 there (0x1402125D0) for every enemy that dies in this game, once
// per character, whoever killed it; the same pass adds to the local player's own count +0x9C (0x140212510)
// only when the death credits the local player (0x140436330), so a teammate's last hit took the kill away.
// An enemy a teammate kills in a block this game hasn't loaded arrives as a death record (0x14051DA30 -> 0x140526300,
// skipped while the block is loaded) and adds to +0x40 there, so every teammate's count moves together.
// Same objects and vtable checks as DM ResultObjects.
inline constexpr UP kGameDataMan = 0x3C078D0, kResultGameVt = 0x2BE6ED8, kSummaryDataVt = 0x2C81AA8, kTeamKills = 0x40, kOwnKills = 0x9C;
inline int ResultCount(UP field) noexcept {
    const UP g = Read<UP>(imageBase + kGameDataMan); if (!g) return -1;
    const UP rg = Read<UP>(g + 0x40); if (!rg) return -1;
    if (Read<UP>(rg) != imageBase + kResultGameVt || Read<UP>(rg + 8) != imageBase + kSummaryDataVt) return -1;
    const U32 n = Read<U32>(rg + field, 0xFFFFFFFFu);
    return n > 100000u ? -1 : static_cast<int>(n);
}
inline void Publish(const State& s) noexcept {AcquireSRWLockExclusive(&lock); state = s; ReleaseSRWLockExclusive(&lock);}
inline void Reset(State& s, const char* why) noexcept {
    if (s.held || s.count != std::array<U32, kQuests>{} || s.done != std::array<U32, kQuests>{})
        Log("QUEST_RESET|%s|counts=%u,%u,%u,%u,%u|done=%u,%u,%u,%u,%u", why, s.count[0], s.count[1], s.count[2], s.count[3], s.count[4], s.done[0], s.done[1], s.done[2], s.done[3], s.done[4]);
    const U32 serial = s.serial + 1; const UP data = s.data;
    s = State{}; s.serial = serial; s.data = data;
    heldMask.store(0); kills.store(0); hits.store(0); skillHits.store(0); spellHits.store(0); copySteps.store(0);
}
//a member back into the same run (title -> roundtable ->
// the room's run again, or a restart) found the board's own quests (0..4) and 嘉豪之路 at 0: the roundtable and a new
// world reset them. Kept = their numbers in this run (the update thread, while one is on the board; never at the hub, after
// a reset or while a restore is still being decided). relic_sys's run file carries it (RelicRunSave.inc v7, also over the
// roundtable when the run was left unsettled) and hands it back once the run id matches; Fold adds it on the next Tick.
// Payouts wait while that is open, so a stage paid before the drop is not paid again.
struct Keep {U32 held{}; U32 count[QuestCount]{}, done[QuestCount]{}, dropped[QuestCount]{}; U32 kills{}, jiahaoCount{}, jiahaoDone{};};
static_assert(sizeof(Keep) == 4 * (4 + 3 * QuestCount));
inline Keep kept{}, back{};
inline bool backDue{};
inline std::atomic<bool> restoreOpen{};   // relic_sys has a run file and no run id yet
inline bool Kept(const Keep& k) noexcept {
    if (k.held || k.kills || k.jiahaoCount || k.jiahaoDone) return true;
    for (U32 q = 0; q < QuestCount; ++q) if (k.count[q] || k.done[q]) return true;
    return false;
}
// relic_sys (runsave), the same update thread: a file to judge / the run id is known (k = its numbers when it is this run)
inline void RestoreOpen() noexcept {restoreOpen = true;}
inline void RestoreDecided(const Keep* k) noexcept {
    restoreOpen = false;
    if (k) {back = *k; backDue = Kept(*k);}
    else {kept = Keep{}; backDue = false;}   // another run: what was kept belongs to the last one
}
// a hit of quest q counts when fewer than RateHits were counted in the last RateMs; the rest are dropped.
inline U32 Rated(State& s, U32 q, U32 got, std::uint64_t now) noexcept {
    U32 n = 0;
    while (n < got) {
        std::uint64_t& oldest = s.recent[q][s.recentAt[q]];
        if (oldest && now - oldest < quest_boost::RateMs) break;
        oldest = now; s.recentAt[q] = (s.recentAt[q] + 1) % quest_boost::RateHits; ++n;
    }
    if (n < got) {
        s.rateDropped[q] += got - n;
        if (rateLogs.fetch_add(1, std::memory_order_relaxed) < 40) Log("QUEST_RATE|quest=%u|hits=%u|counted=%u|dropped_total=%u", q, got, n, s.rateDropped[q]);
    }
    return n;
}
// Roundtable Hold: a new expedition starts every quest again, and nothing is held or counted while there
// (relic passives may be on at the hub too). Called every update before the reward gate, which can stay
// closed at the hub; judged like the 命运轮盘 price (Abyss's hub flag 7599, else the fixed hub map).
inline std::atomic<bool> atHub{false};
// 嘉豪之路: while the local player holds card 8972453, every parry GF's parry module counts for the local
// player (NotifyParrySuccess 0x140436FB0, export GetLocalParryCount) adds one; 12 / 24 / 36 / 48 give one weapon each at the
// player's feet (quest_jiahao::Lots on the personal route, like 如履薄冰's weapons). Parries made without the card are not counted.
// (→「黄色特色」): the yellow relic line 任务：嘉豪之路 runs it too (its marker
// quest_jiahao::RelicMarker, on while the relic is equipped); the card has left the pools.
// The board shows it as relic quest slot 9 (quest 14). Off at the Roundtable Hold (Hub) and on a new world.
// 豪意值 uses the enemy of each individual parry. Goals 500 / 1000 / 3000 / 9000.
namespace jiahao {
using ParryFn = long(__cdecl*)();
// GetLocalParryEnemyV1(sequence, out, 4): NpcParam id and the three StrongKind lots.
using ParryEnemyFn = int(__cdecl*)(long, std::int32_t*, U32);
struct Run {
    U32 count{}, done{}, tries{}, starterTries{};
    long seen{};
    bool seeded{}, shown{}, starterDone{};
    UP data{};
    std::uint64_t nextPay{}, lastPoll{}, lastImaginaryCountAt{}, lastAirUltAt{};
};
inline Run run{};
//  rescues reach here from AbilityBatch10.inc (the network thread for a teammate's event 2, the game thread for a local
// rescue target) and are folded into the count by Tick.
inline std::atomic<U32> rescuePending{0};
inline U32 MatesInView(UP player) noexcept;   // JiahaoHaoyi.h (after RelicSystem.h: the teammate roster is relic_sys::ab10's)
inline void Rescued(U32 level, const char* from) noexcept {
    const U32 v = quest_jiahao::RescueValue(level);
    rescuePending.fetch_add(v, std::memory_order_relaxed);
    Log("QUEST_JIAHAO_RESCUE|from=%s|level=%u|value=%u", from, level, v);
}
inline ParryFn parryFn{};
inline ParryEnemyFn parryEnemyFn{};
inline std::uint64_t parryLookup{};
inline unsigned parryLogs{}, weaponLogs{};
// Weapon runtime (active both in expeditions and at the Roundtable Hold / Training Ground)
struct WeaponState {
    UP player{};
    long parrySeen{};
    bool parrySeeded{};
    std::uint64_t lastImaginarySeenAt{}, lastAsimiCrossAt{};
};
inline WeaponState wstate{};
inline std::atomic<bool> critPending{false};
inline std::atomic<U32> critAttack{0};
inline constexpr UP kRemoveEffectRva = 0x504E80;
inline constexpr std::array<U8, 8> kRemoveEffectBytes = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83};
inline int removeAbi = -1;

inline bool ApplyEffect(UP player, U32 id) noexcept {
    __try {Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player), static_cast<int>(id), false); return true;}
    __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline void RemoveSignal(UP player, U32 id) noexcept {
    if (removeAbi < 0) removeAbi = ExactGuard(kRemoveEffectRva, kRemoveEffectBytes.data(), kRemoveEffectBytes.size()) ? 1 : 0;
    if (removeAbi != 1) return;
    __try {
        const UP m = Read<UP>(player + 0x190);
        if (m) for (int k = 0; k < 4 && HasAbility(player, id); ++k)
            Fn<bool(__fastcall*)(void*, int)>(kRemoveEffectRva)(reinterpret_cast<void*>(m), static_cast<int>(id));
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// While a wave of 想象中的敌人 orbs is in flight the local
// camera pulls back. The wave is c0000.hks FourHeroesTrackerShieldNightPhantom putting 76140040 (0.1 s, local) on the player.
// The follow camera reads LockCamParam through row pointers every update (0x375177 / 0x375241: accessor 0xE91990 = +0x00
// camDistTarget), so the rows' camDistTarget is raised in memory by CamExtra (ramped) and written back afterwards.
// Table: SoloParamRepository [0x3C28880] slot 0x20 (name table 0x39B3E40 "LockCamParam"; 0xE91D46..0xE91D69 reads it the
// same way), row offsets as 0xE91DD2 decodes them. Local only: the rows are this machine's, and the wave runs only on the
// locally controlled character.
namespace cam {
inline constexpr UP RepoRva = 0x3C28880;
inline constexpr std::array<U8, 14> GetterBytes = {0x48, 0x8B, 0x0D, 0x33, 0x6B, 0xD9, 0x02, 0x45, 0x33, 0xC0, 0x41, 0x8D, 0x50, 0x20};   // 0xE91D46
inline constexpr std::array<U8, 14> ChainBytes = {0x48, 0x8B, 0x80, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x90, 0x80, 0x00, 0x00, 0x00}; // 0xE91D62
inline constexpr std::array<U8, 13> DistBytes = {0x48, 0x8B, 0x01, 0x48, 0x85, 0xC0, 0x74, 0x05, 0xF3, 0x0F, 0x10, 0x00, 0xC3};       // 0xE91990
inline constexpr int Index = 0x20;
inline constexpr unsigned MaxRows = 1024;
struct Saved {UP row; float base, wrote;};
inline std::array<Saved, MaxRows> saved{};
inline unsigned count{};
inline UP file{};
inline float applied{};
inline std::uint64_t waveAt{}, last{};
inline unsigned waveBirths{};
inline bool waveOn{};
inline int abi = -1;
inline unsigned logs{};
// the real local orbs of the waves in flight. JiahaoSpawnHook.h adds each at birth with its
// bullet handle; its per-frame look hook (LookBuild) reports the bullet's position (BulletIns +0x10) every frame it moves.
struct Orb {UP handle{}; float x{}, y{}, z{}, minD{1.e9f}; std::uint64_t born{}, seen{};};
inline std::array<Orb, 16> orbs{};
inline SRWLOCK orbLock = SRWLOCK_INIT;
inline std::atomic<bool> spawnHooked{false}, lookHooked{false};
inline std::atomic<unsigned> orbBirths{}, orbSeenLogs{};
inline std::atomic<std::uint64_t> orbLast{};   // newest birth: the look hook skips the lock when no orb can be out
inline void AddOrb(UP handle, float x, float y, float z, std::uint64_t now) noexcept {
    if (!handle || handle == ~UP{0} || !(std::isfinite(x) && std::isfinite(y) && std::isfinite(z))) return;
    if (!now) now = 1;
    AcquireSRWLockExclusive(&orbLock);
    Orb* slot = &orbs[0];
    for (auto& o : orbs) {if (!o.born) {slot = &o; break;} if (o.born < slot->born) slot = &o;}
    *slot = Orb{handle, x, y, z, 1.e9f, now, 0};
    ReleaseSRWLockExclusive(&orbLock);
    orbLast.store(now, std::memory_order_relaxed);
    orbBirths.fetch_add(1, std::memory_order_relaxed);
}
// From the bullet update (any thread): an orb we follow was moved this frame to p.
inline void SeeOrb(UP handle, const float* p, std::uint64_t now) noexcept {
    const auto newest = orbLast.load(std::memory_order_relaxed);
    if (!newest || now < newest || now - newest > quest_jiahao::OrbLifeMs) return;
    if (!(std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]))) return;
    bool first = false;
    AcquireSRWLockExclusive(&orbLock);
    for (auto& o : orbs) if (o.born && o.handle == handle) {first = !o.seen; o.x = p[0]; o.y = p[1]; o.z = p[2]; o.seen = now; break;}
    ReleaseSRWLockExclusive(&orbLock);
    if (first && orbSeenLogs.fetch_add(1, std::memory_order_relaxed) < 10) Log("JIAHAO_CAM_ORB_SEEN|handle=%llx|at=%.1f,%.1f,%.1f", static_cast<unsigned long long>(handle), double(p[0]), double(p[1]), double(p[2]));
}
struct alignas(16) Pos {float x{}, y{}, z{}, w{};};
// 0x3D0E60(chr, out): the character's position (RaiderHitRock.h PositionOf, same space as bullet spawn matrices).
inline bool Chest(UP player, Pos& p) noexcept {
    __try {Fn<void*(__fastcall*)(void*, Pos*)>(0x3D0E60)(reinterpret_cast<void*>(player), &p);} __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
    if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) || std::fabs(p.x) > 1.e6f || std::fabs(p.y) > 1.e6f || std::fabs(p.z) > 1.e6f) return false;
    p.y += quest_jiahao::OrbChest;
    return true;
}
// One update over the followed orbs. hit: one ended at the player (then the whole wave is dropped: its pull-back is over).
struct Step {unsigned left{}, hit{}, gone{}, passed{}, expired{};};
inline Step StepOrbs(const Pos* chest, std::uint64_t now) noexcept {
    Step s{};
    AcquireSRWLockExclusive(&orbLock);
    for (auto& o : orbs) {
        if (!o.born) continue;
        if (now > o.born && now - o.born >= quest_jiahao::OrbLifeMs) {o = Orb{}; ++s.expired; continue;}
        float d = -1.f;
        if (chest) {const float dx = chest->x - o.x, dy = chest->y - o.y, dz = chest->z - o.z; d = std::sqrt(dx * dx + dy * dy + dz * dz);}
        const std::uint64_t ref = o.seen ? o.seen : o.born;
        if (now > ref && now - ref >= (o.seen ? quest_jiahao::OrbGoneMs : quest_jiahao::OrbUnseenMs)) {
            if (o.seen && d >= 0.f && d <= quest_jiahao::OrbNearM) ++s.hit; else ++s.gone;
            o = Orb{};
            continue;
        }
        if (o.seen && d >= 0.f) {
            if (d < o.minD) o.minD = d;
            else if (d > o.minD + quest_jiahao::OrbPassM) {o = Orb{}; ++s.passed; continue;}
        }
        ++s.left;
    }
    if (s.hit) {for (auto& o : orbs) o = Orb{}; s.left = 0;}
    ReleaseSRWLockExclusive(&orbLock);
    if ((s.hit || s.gone || s.passed || s.expired) && logs++ < 80)
        Log("JIAHAO_CAM_ORBS|left=%u|hit=%u|gone=%u|passed=%u|expired=%u", s.left, s.hit, s.gone, s.passed, s.expired);
    return s;
}
// The decode of 0xE91DD2: format byte +0x2D (low 7 bits), +0x2E bit 1 = 64-bit data offsets.
inline UP RowAt(UP pf, unsigned i) noexcept {
    const U8 f = Read<U8>(pf + 0x2D);
    const bool wide = (Read<U8>(pf + 0x2E) & 2u) != 0;
    switch (f & 0x7Fu) {
        case 2: return pf + Read<U32>(pf + 0x34 + i * 12ull);
        case 3: return pf + Read<U32>(pf + 0x44 + i * 12ull);
        case 4: return wide ? pf + Read<std::uint64_t>(pf + 0x48 + i * 24ull) : pf + Read<U32>(pf + 0x44 + i * 12ull);
        case 5: return (f & 0x80u) && wide ? pf + Read<std::uint64_t>(pf + 0x48 + i * 24ull) : pf + Read<U32>(pf + 0x44 + i * 12ull);
        default: return 0;
    }
}
inline UP File() noexcept {
    const UP repo = Read<UP>(imageBase + RepoRva);
    if (!repo) return 0;
    const UP slot = repo + static_cast<UP>(Index) * 0x48;
    if (!Read<U32>(slot + 0x80)) return 0;
    const UP cap = Read<UP>(slot + 0x88);
    const UP inner = cap ? Read<UP>(cap + 0x80) : 0;
    return inner ? Read<UP>(inner + 0x80) : 0;
}
inline bool WriteFloat(UP at, float v) noexcept {
    __try {*reinterpret_cast<float*>(at) = v; return true;} __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// Rows are captured once per table; a value someone else changed since our last write becomes the new base.
inline bool Apply(float offset) noexcept {
    const UP pf = File();
    if (!pf) return false;
    if (pf != file) {
        const unsigned n = Read<std::uint16_t>(pf + 0x0A);
        if (!n || n > MaxRows) {if (logs++ < 4) Log("JIAHAO_CAM_OFF|rows=%u", n); return false;}
        count = 0;
        for (unsigned i = 0; i < n; ++i) {
            const UP row = RowAt(pf, i);
            if (!row) {count = 0; if (logs++ < 4) Log("JIAHAO_CAM_OFF|format=%u", static_cast<unsigned>(Read<U8>(pf + 0x2D))); return false;}
            const float d = Read<float>(row, -1.f);
            saved[count++] = {row, d, d};
        }
        file = pf;
        if (logs++ < 8) Log("JIAHAO_CAM_TABLE|rows=%u|row0=%.2f", count, count ? saved[0].base : 0.f);
    }
    for (unsigned i = 0; i < count; ++i) {
        Saved& s = saved[i];
        const float now = Read<float>(s.row, s.wrote);
        if (now != s.wrote) s.base = now;
        if (!(s.base > 0.f && s.base < 100.f)) continue;
        const float v = s.base + offset;
        if (WriteFloat(s.row, v)) s.wrote = v;
    }
    return true;
}
inline void Tick(UP player, std::uint64_t now) noexcept {
    if (abi < 0) {
        abi = ExactGuard(0xE91D46, GetterBytes.data(), GetterBytes.size()) && ExactGuard(0xE91D62, ChainBytes.data(), ChainBytes.size()) &&
              ExactGuard(0xE91990, DistBytes.data(), DistBytes.size()) ? 1 : 0;
        Log("JIAHAO_CAM_ABI|ok=%d", abi);
    }
    if (abi != 1) return;
    const std::uint64_t dt = last && now > last ? std::min<std::uint64_t>(now - last, 100u) : 0u;
    last = now;
    const bool wave = player && HasAbility(player, quest_jiahao::PhantomWave);
    if (wave && !waveOn) {
        waveAt = now;
        waveBirths = orbBirths.load(std::memory_order_relaxed);
        if (logs++ < 80) Log("JIAHAO_CAM_WAVE|spawn_hook=%u|look_hook=%u", spawnHooked.load() ? 1u : 0u, lookHooked.load() ? 1u : 0u);
    }
    waveOn = wave;
    // the real orbs decide (OrbWaitMs only bridges their 0.8 s flight out); one ending at the player ends the wave.
    // Without both hooks: the fixed hold.
    const bool tracked = spawnHooked.load(std::memory_order_relaxed) && lookHooked.load(std::memory_order_relaxed);
    Pos c{};
    const bool at = tracked && player && Chest(player, c);
    const Step s = tracked ? StepOrbs(at ? &c : nullptr, now) : Step{};
    if (s.hit && waveAt) {waveAt = 0; if (logs++ < 80) Log("JIAHAO_CAM_WAVE_END|orb_at_player=1");}
    const bool born = tracked && orbBirths.load(std::memory_order_relaxed) != waveBirths;
    const bool waiting = waveAt && now - waveAt < (born ? quest_jiahao::OrbWaitMs : quest_jiahao::CamFallbackMs);
    const float target = player && (s.left || waiting) ? quest_jiahao::CamExtra : 0.f;
    if (applied == target) return;
    const float rate = quest_jiahao::CamExtra / static_cast<float>(target > applied ? quest_jiahao::CamRampInMs : quest_jiahao::CamRampOutMs);
    const float step = rate * static_cast<float>(dt);
    const float next = target > applied ? std::min(target, applied + step) : std::max(target, applied - step);
    if (next == applied) return;
    if (Apply(next)) {
        applied = next;
        if (next == target && logs++ < 40) Log("JIAHAO_CAM_%s|extra=%.2f|rows=%u", target > 0.f ? "OUT" : "BACK", next, count);
    }
}
}
// Called from ResolveHitObserver.h Complete when a settled local-player hit has throwFlag == 2
// (both real ripostes/backstabs AND Black Moon Greatsword waves/beams). Drained next frame on the game thread.
inline void OnCritHit(UP player, U32 attack, std::uint64_t) noexcept {
    if (!player) return;
    critAttack.store(attack, std::memory_order_relaxed);
    critPending.store(true, std::memory_order_release);
}
// GF's local parry count, -1 while GF (or its export) is missing.
inline long Parries(std::uint64_t now) noexcept {
    if (!parryFn && now >= parryLookup) {
        parryLookup = now + 5000;
        parryEnemyFn = nullptr;
        if (const HMODULE m = GetModuleHandleW(L"NightreignGameplayFixes.dll")) {
            parryFn = reinterpret_cast<ParryFn>(GetProcAddress(m, "GetLocalParryCount"));
            const auto detail = GetProcAddress(m, "GetLocalParryEnemyV1");
            MEMORY_BASIC_INFORMATION page{};
            if (detail && VirtualQuery(reinterpret_cast<const void*>(detail), &page, sizeof page) &&
                page.AllocationBase == m && page.Type == MEM_IMAGE && page.State == MEM_COMMIT)
                parryEnemyFn = reinterpret_cast<ParryEnemyFn>(detail);
        }
        if (parryFn || parryLogs < 3) {++parryLogs; Log("QUEST_JIAHAO_PARRY_SOURCE|found=%u|enemy_v1=%u", parryFn ? 1u : 0u, parryEnemyFn ? 1u : 0u);}
    }
    if (!parryFn) return -1;
    __try {return parryFn();} __except (EXCEPTION_EXECUTE_HANDLER) {parryFn = nullptr; return -1;}
}
inline void Off(const char* why) noexcept {
    if (run.count || run.done || run.shown || run.starterDone)
        Log("QUEST_JIAHAO_RESET|%s|count=%u|done=%u|starter=%u", why, run.count, run.done, run.starterDone ? 1u : 0u);
    const UP data = run.data; run = Run{}; run.data = data;
    rescuePending.store(0, std::memory_order_relaxed);
    Relic(quest_jiahao::Slot, false, 0, 0, nullptr, 0);
}
// Runs every frame on the game update thread (including Training Ground):
// - 诺克斯仪式匕首 (6-slot passive 89762400): real or imaginary parry -> +5% ult gauge (89762401) (no crit orbs)
// - 阿史米之刃 (6-slot passive 89762403): crit hit -> derived 王者十字 (89762404 + 89762405, 5s CD)
// - Also returns whether an imaginary-orb parry signal arrived this frame so expedition jiahao::Tick can count it (15s CD).
inline bool WeaponsFrame(UP player, std::uint64_t now) noexcept {
    if (player != wstate.player) {
        wstate = WeaponState{};
        wstate.player = player;
        critPending.store(false, std::memory_order_relaxed);
    }
    const bool hasNox = HasAbility(player, quest_jiahao::NoxPassive);
    const bool hasAsimi = HasAbility(player, quest_jiahao::AsimiCritPassive);

    // 1) Real enemy parries (GF GetLocalParryCount) -> Nox +5% ult gauge
    const long n = Parries(now);
    if (n >= 0) {
        if (!wstate.parrySeeded || n < wstate.parrySeen) {wstate.parrySeen = n; wstate.parrySeeded = true;}
        else if (n > wstate.parrySeen) {
            const U32 d = static_cast<U32>(n - wstate.parrySeen);
            wstate.parrySeen = n;
            if (hasNox) {
                const U32 times = std::min<U32>(d, 3u);
                for (U32 i = 0; i < times; ++i) ApplyEffect(player, quest_jiahao::NoxParryUlt);
                if (weaponLogs++ < 60) Log("JIAHAO_NOX_PARRY_ULT|source=real|count=%u", times);
            }
        }
    }

    // 2) Imaginary-orb parry signal (76140112 from c0000.hks, once per wave) -> remove immediately, Nox +5% ult, return true for quest count
    bool imaginaryParry = false;
    if (HasAbility(player, quest_jiahao::ImaginaryParrySignal)) {
        RemoveSignal(player, quest_jiahao::ImaginaryParrySignal);
        if (quest_jiahao::CooldownReady(now, wstate.lastImaginarySeenAt, quest_jiahao::ImaginaryParryDebounceMs)) {
            wstate.lastImaginarySeenAt = now;
            imaginaryParry = true;
            if (hasNox) {
                ApplyEffect(player, quest_jiahao::NoxParryUlt);
                if (weaponLogs++ < 60) Log("JIAHAO_NOX_PARRY_ULT|source=imaginary|count=1");
            }
        }
    }

    // 3) Critical-hit procs (real riposte/backstab OR Black Moon wave/beam with throwFlag=2)
    if (critPending.exchange(false, std::memory_order_acq_rel)) {
        const U32 atk = critAttack.load(std::memory_order_relaxed);
        if (hasAsimi && quest_jiahao::CooldownReady(now, wstate.lastAsimiCrossAt, quest_jiahao::AsimiCrossCooldownMs)) {
            wstate.lastAsimiCrossAt = now;
            ApplyEffect(player, quest_jiahao::AsimiCrossEmitL);
            ApplyEffect(player, quest_jiahao::AsimiCrossEmitR);
            if (weaponLogs++ < 60) Log("JIAHAO_ASIMI_CRIT_CROSS|atk=%u", atk);
        }
    }
    return imaginaryParry;
}
inline void AddHaoyi(U32 value, const char* src, U32 mates, bool held, U32 tier = 0, int npc = -1, long seq = 0, const char* detail = "") noexcept {
    if (!held || run.done >= quest_jiahao::Stages || !value) return;
    run.count += value;
    if (tier) Log("QUEST_JIAHAO_HAOYI|src=%s|add=%u|mates=%u|count=%u|done=%u|tier=%u|npc=%d|seq=%ld|detail=%s",
                  src, value, mates, run.count, run.done, tier, npc, seq, detail);
    else Log("QUEST_JIAHAO_HAOYI|src=%s|add=%u|mates=%u|count=%u|done=%u", src, value, mates, run.count, run.done);
}
struct ParryInfo {
    int npc = -1;
    U32 tier = quest_jiahao::ParryPoints;
    const char* detail = "legacy_gf";
};
inline ParryInfo EnemyFor(long seq, ParryEnemyFn read) noexcept {
    if (!read) return {};
    std::int32_t fields[4]{};
    int status = 0;
    __try {status = read(seq, fields, 4);}
    __except (EXCEPTION_EXECUTE_HANDLER) {status = -4;}
    if (status != 1 || fields[0] <= 0) {
        const char* why = status == 0 ? "missing_seq" : status == -1 ? "abi_mismatch" : status == -2 ? "unknown_caller" :
                          status == -4 ? "read_fault" : "missing_npc";
        return {-1, quest_jiahao::ParryPoints, why};
    }
    const int id = fields[0];
    if (quest_jiahao::IsNightlord(id)) return {id, quest_jiahao::NightlordPoints, "nightlord"};
    const int kind = relic_sys::eng::StrongKindForNpc(id, fields + 1);
    if (kind) return {id, quest_jiahao::StrongPoints, kind == 2 ? "night_boss" : kind == 3 ? "group" : "strong"};
    return {id, quest_jiahao::ParryPoints, "normal"};
}
inline void ScoreParry(long seq, U32 visible, bool held) noexcept {
    const U32 mates = std::min(visible, quest_jiahao::MateCap);
    const auto info = seq ? EnemyFor(seq, parryEnemyFn) : ParryInfo{-1, quest_jiahao::ParryPoints, "orb"};
    AddHaoyi(quest_jiahao::ParryValue(info.tier, mates), seq ? "parry" : "imaginary_parry", mates, held,
             info.tier, info.npc, seq, info.detail);
}
inline void ScoreBatch(long previous, long current, U32 visible, bool held) noexcept {
    // GF's monotonically increasing count is authoritative, including absent/expired detail.
    while (previous < current) ScoreParry(++previous, visible, held);
}
#ifdef NATIVE_SELFTEST
inline int ParryFixtures() {
    const Run saved = run;
    const auto savedFn = parryEnemyFn;
    run = Run{};
    parryEnemyFn = [](long seq, std::int32_t* out, U32 words) -> int {
        if (words != 4) return 0;
        out[0] = 41810010;  // Maris' jellyfish
        switch (seq) {
        case 1: break;
        case 2: out[1] = 6110000; break;
        case 3: out[2] = 6210000; break;
        case 4: out[0] = 51920021; break;
        case 5: out[0] = 75002210; out[1] = 6210000; break; // split overrides reward lot
        case 6: out[3] = 6722000; break;
        case 7: return 0;
        case 8: return -1;
        case 9: RaiseException(0xe0000001, 0, 0, nullptr); return 0;
        case 10: out[0] = -1; out[1] = 6110000; break;
        default: return 0;
        }
        return 1;
    };
    int failed = 0;
    auto check = [&](bool ok, const char* name) {
        if (!ok) {++failed; printf("JIAHAO_PARRY_FIXTURE_FAIL|%s\n", name);}
    };
    for (int id : quest_jiahao::NightlordNpc) check(quest_jiahao::IsNightlord(id), "nightlord");
    check(quest_jiahao::IsNightlord(75001110) && quest_jiahao::IsNightlord(75400010) && quest_jiahao::IsNightlord(49000040), "raid_encounter");
    check(!quest_jiahao::IsNightlord(76209000) && !quest_jiahao::IsNightlord(76500010) && !quest_jiahao::IsNightlord(51108010) &&
          !quest_jiahao::IsNightlord(41810010), "summons");
    check(std::strcmp(EnemyFor(3, parryEnemyFn).detail, "night_boss") == 0 &&
          std::strcmp(EnemyFor(4, parryEnemyFn).detail, "group") == 0, "strong_kind");
    ScoreBatch(0, 5, 2, true);
    check(run.count == 150 + 600 + 600 + 600 + 900, "mixed_batch");
    ScoreBatch(5, 6, 1, true);
    check(run.count == 3250, "chaos_lot");
    ScoreBatch(6, 10, 0, true);
    check(run.count == 3450, "expired_abi_seh_invalid");
    ScoreParry(0, 4, true);
    check(run.count == 3600, "orb_cap");
    parryEnemyFn = nullptr;
    ScoreBatch(10, 12, 1, true);
    check(run.count == 3800, "legacy_gf");
    ScoreBatch(12, 12, 2, true);
    ScoreParry(0, 1, false);
    run.done = quest_jiahao::Stages;
    ScoreParry(1, 2, true);
    check(run.count == 3800, "no_replay_unheld_done");
    run = saved;
    parryEnemyFn = savedFn;
    if (!failed) printf("JIAHAO_PARRY_FIXTURES_PASS|nightlord_ids=%zu|mixed=2850|strong_kind=1,2,3|orb_cap|legacy|missing|fault|NOT_GAMEPLAY\n", quest_jiahao::NightlordNpc.size());
    return failed;
}
#endif
inline void Tick(UP data, UP player, U32 role, std::uint64_t now, bool imaginaryParry) noexcept {
    if (data != run.data) {Off("world_changed"); run.data = data;}
    const bool card = HasAbility(player, quest_jiahao::Card), relic = HasAbility(player, quest_jiahao::RelicMarker), held = card || relic;
    //  an air ult (c0000.hks ExecAirUlt puts AirUltSignal on the local player as it starts one) and the rescues
    if (HasAbility(player, quest_jiahao::AirUltSignal)) {
        RemoveSignal(player, quest_jiahao::AirUltSignal);
        if (quest_jiahao::CooldownReady(now, run.lastAirUltAt, quest_jiahao::AirUltDebounceMs)) {run.lastAirUltAt = now; AddHaoyi(quest_jiahao::AirUltPoints, "air_ult", 0, held);}
    }
    if (const U32 r = rescuePending.exchange(0, std::memory_order_relaxed)) AddHaoyi(r, "rescue", 0, held);
    // Imaginary-orb parries count like real ones, at most one per 15 s (against farming them)
    if (imaginaryParry && held && run.done < quest_jiahao::Stages) {
        if (quest_jiahao::CooldownReady(now, run.lastImaginaryCountAt, quest_jiahao::ImaginaryParryCooldownMs)) {
            run.lastImaginaryCountAt = now;
            ScoreParry(0, MatesInView(player), held);
        } else {
            Log("QUEST_JIAHAO_IMAGINARY_PARRY_CD|count=%u|wait_ms=%llu", run.count,
                static_cast<unsigned long long>(quest_jiahao::ImaginaryParryCooldownMs - (now - run.lastImaginaryCountAt)));
        }
    }
    if (now - run.lastPoll < kPollMs) return;
    run.lastPoll = now;
    const long n = Parries(now);
    if (n >= 0) {
        if (!run.seeded || n < run.seen) {run.seen = n; run.seeded = true;}
        else if (n > run.seen) {
            const long previous = run.seen; run.seen = n;
            if (held && run.done < quest_jiahao::Stages) ScoreBatch(previous, n, MatesInView(player), held);
        }
    }
    if (held && !run.shown) {run.shown = true; Log("QUEST_JIAHAO_HELD|count=%u|parry_source=%u|slot=%u|card=%u|relic=%u", run.count, n >= 0 ? 1u : 0u, role, card ? 1u : 0u, relic ? 1u : 0u);}
    // Starter Buckler for non-Wylder heroes starting an expedition with 嘉豪之路
    if (held && !run.starterDone && now >= run.nextPay && stone.stage == StoneStage::Idle && !stoneRequests.load()) {
        const U8 hero = Read<U8>(data + 0xC7, 0);
        if (hero == quest_jiahao::WylderHeroType) {
            run.starterDone = true;
            Log("QUEST_JIAHAO_STARTER_SKIP|hero=1|wylder");
        } else if (hero >= 2u && hero <= 10u && relic_sys::eng::Landed(player, now)) {
            // a call that ran said nothing about what it gave; the
            // lot's generation count decides now (-1 = no generation of it was seen). Nothing made: the feet drop as a failed call.
            bool done = false;
            const char* route = "award_lot";
            int made = -1;
            if (relic_sys::eng::AwardAbi()) {
                const int ran = relic_sys::eng::AwardLotMade(quest_jiahao::StarterBucklerLot, made);
                if (ran < 0 || (ran > 0 && made > 0)) done = true;   // faulted inside: never replayed (as before)
            }
            if (!done) {
                route = "choice_drop";
                U32 created = 0;
                const bool ok = NativeChoiceReward(player, quest_jiahao::StarterBucklerLot, role, created);
                done = ok || created;
            }
            Log("QUEST_JIAHAO_STARTER_BUCKLER|hero=%u|lot=%u|route=%s|award_made=%d|done=%u|try=%u",
                static_cast<unsigned>(hero), quest_jiahao::StarterBucklerLot, route, made, done ? 1u : 0u, run.starterTries);
            if (done || ++run.starterTries >= kTries) {
                run.starterDone = true;
                run.nextPay = now + kPayGapMs;
            } else {
                run.nextPay = now + kRetryMs;
            }
        }
    }
    // One stage at a time, like the policy quests; the native stone / menu transaction stays authoritative.
    if (held && run.done < quest_jiahao::Stages && run.count >= quest_jiahao::Goals[run.done] && now >= run.nextPay &&
        stone.stage == StoneStage::Idle && !stoneRequests.load()) {
        const U32 lot = quest_jiahao::Lots[run.done]; U32 created = 0;
        const bool ok = NativeChoiceReward(player, lot, role, created);
        Log("QUEST_PAY|quest=%u|stage=%u|lot=%u|weapon=1|created=%u|complete=%u|try=%u", QuestCount + quest_jiahao::Slot, run.done + 1, lot, created, ok ? 1u : 0u, run.tries);
        if (ok || created || ++run.tries >= kTries) {
            if (!ok && !created) Log("QUEST_PAY_GAVE_UP|quest=%u|stage=%u|tries=%u", QuestCount + quest_jiahao::Slot, run.done + 1, run.tries);
            ++run.done; run.tries = 0; run.nextPay = now + kPayGapMs;
        } else run.nextPay = now + kRetryMs;
    }
    const U32 reach = run.done ? quest_jiahao::Goals[run.done - 1] : 0;   // the board's stages = the weapons given
    Relic(quest_jiahao::Slot, run.shown, run.count, reach, quest_jiahao::Goals.data(), quest_jiahao::Stages);
}
} // namespace jiahao
//flag 7599 turns on 1 .. 34 s after the Roundtable Hold has loaded (diagnostics 454365b6 / 21ecf863:
// world map 0a000000 at LOCAL_READY, QUEST_HUB later). Meanwhile the run's modules went on: there the game reads the
// level as the native cap, so 登峰造极 queued its Lv20/25/30 orbs, 大器晚成 its Lv15 gold one, 苦行 its exchanges, and the
// orb was made in the hall (a 潜在能力 picked there stays). The world map (SinnerNative.h Map, world map +0x2c) turning
// into m10_00 is the hub at once.
// A falling flag alone cannot signal departure. On return the
// flag flickers as the hall loads, including a zero on the same poll that first sees m10_00.
// Clearing the hub state then would activate field rewards and relic effects in the hall.
// Keep the hub state until another map loads.
inline constexpr UP kHubWorldMapRva = 0x3c123f8;   // = sinner_native::WorldMapRva
inline U32 HubWorldMap() noexcept { const UP m = Read<UP>(imageBase + kHubWorldMapRva); return m ? Read<U32>(m + 0x2c, 0xffffffffu) : 0xffffffffu; }
inline std::atomic<bool> hubMapEntered{false};
// a real local master pick freezes the phase in RewardRequest. Only a successful
// private group can arm a start, and only a committed choice from its offered goods can consume it.
// Seeing a marker (practice, direct grant, death recovery) never creates a start.
namespace master {
struct Choice {std::uint64_t tx{}; U32 stages{}, mask{};};
inline Choice open{};
inline std::array<Choice, QuestCount> picks{};  // separate picks can land before the next board poll
inline bool InExpedition() noexcept {
    const U32 map = HubWorldMap();
    return !atHub.load() && !hubMapEntered.load() && map && map != 0xffffffffu && map != lottery::kHubMap;
}
inline U32 PendingMask() noexcept { // under the board lock
    U32 mask = 0;
    for (const auto& c : quest_boost::Copies) if (picks[c.quest].tx) mask |= 1u << c.quest;
    return mask;
}
constexpr U32 Quest(U32 effect) noexcept {
    for (const auto& c : quest_boost::Copies) if (quest_policy::Marker[c.quest] == effect) return c.quest;
    return QuestCount;
}
inline void Open(const RewardRequest& request, UP node, U32 created) noexcept {
    if (!InExpedition()) return;
    U32 mask = 0;
    for (U32 i = 0; node && i < created; ++i, node = Read<UP>(node + 0x10)) {
        const U32 item = Read<U32>(node + 0x28);
        if ((item & 0xF0000000u) != selection_abi::goodsCategoryBits) continue;
        const U32 q = Quest(item & 0x0FFFFFFFu);
        if (q < QuestCount) mask |= 1u << q;
    }
    AcquireSRWLockExclusive(&lock);
    open = {request.sequence, request.masterStages, mask};
    ReleaseSRWLockExclusive(&lock);
}
inline void Pick(UP player, U32 effect) noexcept {
    const U32 q = Quest(effect);
    if (q == QuestCount || !player || player != LocalPlayer() || !InExpedition()) return;
    AcquireSRWLockExclusive(&lock);
    if (open.mask & (1u << q)) {
        if (!(state.held & (1u << q))) {picks[q] = open; state.lastPoll = 0;}
        open = {};
    }
    ReleaseSRWLockExclusive(&lock);
}
inline void Clear() noexcept {
    AcquireSRWLockExclusive(&lock); open = {}; picks = {}; ReleaseSRWLockExclusive(&lock);
}
} // namespace master
inline void Hub(std::uint64_t now) noexcept {
    static std::uint64_t last{};
    static U32 lastMap = 0xffffffffu;
    const U32 map = HubWorldMap();
    if (map != lastMap) {
        const bool into = map == lottery::kHubMap;
        if (into && !hubMapEntered.exchange(true)) { last = 0; Log("QUEST_HUB_MAP|into=1|was=%08x", lastMap); }   // decide this frame
        if (!into && map != 0xffffffffu) hubMapEntered = false;
        lastMap = map;
    }
    if (now - last < kHubPollMs) return;
    last = now;
    const int flag = HubFlag();
    const bool hub = flag == 1 || ReadRewardMap() == lottery::kHubMap || hubMapEntered.load();
    if (hub != atHub.exchange(hub)) {
        if (hub) master::Clear();
        Log("QUEST_HUB|at=%u|flag7599=%d|map=%08x", hub ? 1u : 0u, flag, map);
    }
    if (!hub) return;
    if (state.practice) return; // Tick retires individual practice cards and their boosts
    heldMask.store(0); runHits.store(0); runArrowHits.store(0);
    jiahao::Off("roundtable");
    AcquireSRWLockShared(&lock); const bool any = state.held || state.count != std::array<U32, kQuests>{} || state.done != std::array<U32, kQuests>{};
    ReleaseSRWLockShared(&lock);
    if (!any && !kills.load() && !hits.load() && !skillHits.load() && !spellHits.load()) return;
    AcquireSRWLockExclusive(&lock); Reset(state, flag == 1 ? "roundtable|flag7599" : "roundtable|map"); ReleaseSRWLockExclusive(&lock);
}
inline bool Apply(UP player, U32 id) noexcept {
    __try {Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player), static_cast<int>(id), false); return true;}
    __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
// Use the game's get-item route to show acquisitions.
// 0x57CA60 is what MapItemMan runs for a ground pickup (0x575785), an NPC gift (0x57C560) and
// EMEVD AwardItemLot (0x58E338 -> 0x5769A0 -> 0x581800, CS::MapItemManImpl::_RequestRegistGetItem): acquisition
// 0x57A0F0 (through Core's pouch / full-bar hook at 0x57CB42), the unreceived remainder dropped at the player's feet
// through 0x574B50 (the remainder site 0x57CBBB is in GroundAbi), and the item-get notice 0xB30910 for what was received.
// Arguments as 0x581800 passes them: a packet whose count byte must be 0 or 1 followed by one 0x50 record (0x56DE80, the
// talisman pouch drop's record), source {kind 2, 0, 0} (0x56E440 zeroes the other two), block -1 and the constructor's
// default position (12 bytes at 0x46A9490, runtime data). Runs on the game update thread like the other Core rewards.
namespace get_item {
inline constexpr U32 giveRva = 0x57CA60, noticeRva = 0x57CC80, recordRva = 0x56DE80;
inline constexpr std::array<U8, 64> giveBytes = {
    0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8D,0x6C,0x24,0xF9,0x48,0x81,0xEC,0xE8,0x00,0x00,
    0x00,0x48,0x8B,0x05,0xE8,0x94,0x56,0x03,0x48,0x33,0xC4,0x48,0x89,0x45,0xEF,0x4C,0x89,0x4C,0x24,0x60,0x4D,0x8B,0xF0,0x48,
    0x8B,0xD9,0x48,0x89,0x4C,0x24,0x40,0x48,0x8B,0x45,0x6F,0x48,0x89,0x44,0x24,0x50};
// 0x57CC80..0x57CCE2: the notice manager load (0x3C17248), its +0x10 and the call to 0xB30910.
inline constexpr std::array<U8, 99> noticeBytes = {
    0x48,0x8B,0x0D,0xC1,0xA5,0x69,0x03,0x48,0x85,0xC9,0x75,0x2E,0x48,0x8D,0x0D,0x54,0x7A,0x68,0x03,0xE8,0xE8,0x66,0xBD,0x01,
    0x4C,0x8B,0xC8,0x4C,0x8D,0x05,0x9E,0xA7,0xD6,0x02,0xBA,0xB8,0x00,0x00,0x00,0x48,0x8D,0x0D,0x22,0xD4,0x65,0x02,0xE8,0x1D,
    0x15,0xBD,0x01,0x48,0x8B,0x0D,0x8E,0xA5,0x69,0x03,0x41,0x8B,0x46,0x08,0x89,0x44,0x24,0x28,0x41,0x8B,0x46,0x04,0x89,0x44,
    0x24,0x20,0x44,0x8B,0xCB,0x45,0x8B,0xC4,0x48,0x8B,0xD7,0x48,0x8B,0x49,0x10,0xE8,0x34,0x3C,0x5B,0x00,0xB1,0x01,0xE8,0x5D,
    0x29,0x13,0x00};
// MapItemMan (as NativeReward / the pouch drop), the notice manager and WorldChrMan: 0x57CA60 dereferences all three
// without a null check (its missing-singleton branch only reports), so the route waits until they exist.
inline constexpr UP kItemMan = 0x3C10B68, kNoticeMan = 0x3C17248, kWorldChrMan = 0x3C0F0A8, kDefaultPos = 0x46A9490;
struct Packet {std::array<U8, 8> header{}; std::array<U8, 0x50> item{};};
static_assert(offsetof(Packet, item) == 8 && sizeof(Packet) == 0x58);
struct Source {int kind{2}, from{}, owner{};};
using GiveFn = void(__fastcall*)(void*, const void*, const void*, const int*, const float*, bool, int);
inline std::atomic<int> abi{-1};   // -1 unchecked, 0 mismatch (old silent route), 1 checked
inline bool Abi() noexcept {
    int v = abi.load();
    if (v < 0) {
        v = ExactGuard(giveRva, giveBytes.data(), giveBytes.size()) && ExactGuard(noticeRva, noticeBytes.data(), noticeBytes.size()) && talisman_pouch::GroundAbi() ? 1 : 0;
        abi.store(v);
        Log("QUEST_GET_ITEM_ABI|ok=%d|route=%s", v, v ? "native_57CA60" : "quantity_endpoint_fallback");
    }
    return v == 1;
}
// 1 = the native route ran, 0 = not called (a manager missing), -1 = faulted inside (never replayed).
inline int Give(U32 packed) noexcept {
    const UP manager = Read<UP>(imageBase + kItemMan);
    if (!manager || !Read<UP>(imageBase + kNoticeMan) || !Read<UP>(imageBase + kWorldChrMan)) return 0;
    Packet packet{}; packet.header[0] = 1;
    const Source source{};
    const int block = -1;
    std::array<float, 4> pos{};
    const std::uint64_t xy = Read<std::uint64_t>(imageBase + kDefaultPos); const U32 z = Read<U32>(imageBase + kDefaultPos + 8);
    memcpy(pos.data(), &xy, 8); memcpy(pos.data() + 2, &z, 4);
    __try {
        Fn<void*(__fastcall*)(void*, const U32*, std::uint16_t)>(recordRva)(packet.item.data(), &packed, 1);
        Fn<GiveFn>(giveRva)(reinterpret_cast<void*>(manager), &packet, &source, &block, pos.data(), false, -1);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {return -1;}
}
} // namespace get_item
//  end of Tick. The numbers from before the drop go on top of the ones made since the rejoin (the board
// started again at 0); the stages paid stay paid. 大器晚成 counts the level, so only its stages come back.
inline bool Fold(State& s) noexcept {
    if (!backDue) return false;
    backDue = false;
    const Keep& k = back; constexpr U32 policy = (1u << QuestCount) - 1;
    s.held |= k.held & policy;
    for (U32 q = 0; q < QuestCount; ++q) {
        s.done[q] = std::max(s.done[q], k.done[q]); s.dropped[q] |= k.dropped[q];
        if (q != 0 && q != 2) s.count[q] += k.count[q];
    }
    s.killCarry += k.kills; s.count[0] = std::max(s.killSeen, s.killNative) + s.killCarry;
    jiahao::run.count += k.jiahaoCount; jiahao::run.done = std::max(jiahao::run.done, k.jiahaoDone);
    Log("QUEST_RESTORED|held=%x|counts=%u,%u,%u,%u,%u|done=%u,%u,%u,%u,%u|kills=%u|jiahao=%u/%u", s.held, s.count[0], s.count[1], s.count[2],
        s.count[3], s.count[4], s.done[0], s.done[1], s.done[2], s.done[3], s.done[4], k.kills, jiahao::run.count, jiahao::run.done);
    return true;
}
inline void Note(const State& s) noexcept {
    if (atHub.load() || restoreOpen.load() || backDue) return;
    Keep k{}; k.held = s.held & ((1u << QuestCount) - 1);
    for (U32 q = 0; q < QuestCount; ++q) {k.count[q] = s.count[q]; k.done[q] = s.done[q]; k.dropped[q] = s.dropped[q];}
    k.kills = s.count[0]; k.jiahaoCount = jiahao::run.count; k.jiahaoDone = jiahao::run.done;
    if (k.held || k.jiahaoCount || k.jiahaoDone) kept = k;   // nothing on the board (a reset): the last numbers stay
}
// A smithing stone: the native get-item route above (notice, or the stone at the player's feet when the bar is full),
// judged by the held count. Without that route (bytes changed), the previous quantity endpoint and single native pickup.
// Sets `drop` when the stone went to the ground.
//the full-bar overflow (UsableItemOverflow.h) took only
// 【3】; 【1】【2】 went the native way and a full bar hid them. While this gives one, every stone counts (world pickups of
// 【1】【2】 stay native). Set by Pay around the call (no unwinding object next to __try).
inline thread_local U32 barStone{};
inline bool GiveStone(UP player, UP data, U32 role, U32 lot, U32 goods, bool& drop) noexcept {
    drop = false;
    const U32 packed = selection_abi::goodsCategoryBits | goods;
    const int before = Count(data, goods);
    if (before >= 0 && get_item::Abi()) {
        const int ran = get_item::Give(packed);
        const int after = Count(data, goods);
        Log("QUEST_STONE_NATIVE|goods=%u|held=%d->%d|ran=%d", goods, before, after, ran);
        if (ran > 0) {drop = after >= 0 && after <= before; return true;}   // not received = dropped at the feet natively
        if (ran < 0) return true;   // faulted inside the native route: never risk a second stone
    }                               // not called (a manager missing): the previous route below
    const bool full = usable_item_overflow::Usable(packed) && usable_item_overflow::FullWithoutStackRoom(data, packed, 1);
    if (before >= 0 && !full) {
        bool called = false;
        __try {
            Fn<void(__fastcall*)(int, int, int)>(abi::itemQuantityChangeRva)(static_cast<int>(selection_abi::goodsCategoryBits), static_cast<int>(goods), 1);
            called = true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {Log("QUEST_STONE_EXCEPTION|goods=%u|no_replay", goods);}
        const int after = Count(data, goods);
        Log("QUEST_STONE_DIRECT|goods=%u|held=%d->%d|called=%u", goods, before, after, called ? 1u : 0u);
        if (called && after > before) return true;
        if (called && after < 0) return true;   // called but unreadable: never risk a second stone
    } else Log("QUEST_STONE_BAR_FULL|goods=%u|held=%d|full=%u", goods, before, full ? 1u : 0u);
    drop = true;
    return NativeReward(player, lot, role);
}
// One stage reward. Stones: into the inventory (else a single native pickup); orbs: a personal three-choice orb (命运轮盘 route).
inline bool Pay(UP player, UP data, U32 role, U32 quest, U32 stage, bool& drop) noexcept {
    drop = false;
    const U32 lot = quest_policy::Lots[quest][stage];
    if (!lot) return true;
    if (quest_policy::StoneLot(lot)) {
        barStone = selection_abi::goodsCategoryBits | quest_policy::Goods[quest][stage];
        const bool ok = GiveStone(player, data, role, lot, quest_policy::Goods[quest][stage], drop);
        barStone = 0;
        Log("QUEST_PAY|quest=%u|stage=%u|lot=%u|stone=1|dropped=%u|ok=%u", quest, stage + 1, lot, drop ? 1u : 0u, ok ? 1u : 0u);
        return ok;
    }
    U32 created = 0;
    const bool complete = NativeChoiceReward(player, lot, role, created);
    Log("QUEST_PAY|quest=%u|stage=%u|lot=%u|orb=1|created=%u|complete=%u", quest, stage + 1, lot, created, complete ? 1u : 0u);
    return complete || created;
}
// The three copy quests pay through BoostTier and DamageSteps in this same poll.
// Record the ordinary count/done pair in Keep. Never add a start on top of a restored stage.
inline bool StartMasterQuests(State& s, U32 held, UP player, UP data, U32 role) noexcept {
    std::array<master::Choice, QuestCount> starts{};
    AcquireSRWLockExclusive(&lock);
    for (const auto& c : quest_boost::Copies) if (held & (1u << c.quest)) {
        starts[c.quest] = master::picks[c.quest]; master::picks[c.quest] = {};
    }
    ReleaseSRWLockExclusive(&lock);
    bool changed = false;
    for (const auto& c : quest_boost::Copies) {
        const U32 q = c.quest;
        const auto& start = starts[q];
        if (!start.tx) continue;
        if (start.stages && !s.done[q]) {
            s.count[q] += quest_policy::Goals[q][start.stages - 1]; // keep real hits during a pending restore
            while (s.done[q] < start.stages) {
                bool drop = false;
                if (!Pay(player, data, role, q, s.done[q], drop)) break;
                ++s.done[q];
                Log("QUEST_STAGE|quest=%u|stage=%u|count=%u|goal=%u|finished=0|master=1", q, s.done[q], s.count[q], quest_policy::Goals[q][s.done[q]-1]);
            }
            changed = true;
        }
        Log("QUEST_MASTER_START|tx=%llu|quest=%u|count=%u|stages=%u|done=%u", start.tx, q, s.count[q], start.stages, s.done[q]);
    }
    return changed;
}
inline void Tick(UP data, UP player, U32 role, std::uint64_t now) noexcept {
    AcquireSRWLockShared(&lock);
    State s = state;
    const U32 starting = master::PendingMask();
    ReleaseSRWLockShared(&lock);
    constexpr U32 cardMask = (1u<<1)|(1u<<3)|(1u<<4);
    const bool hub = atHub.load();
    U32 practice = 0;
    if (hub) for (U32 q=0;q<QuestCount;++q)
        if ((cardMask>>q&1) && training_ground::PracticeCard(player,quest_policy::Marker[q])) practice |= 1u<<q;
    bool practiceChanged=false;
    if (s.practice) for (U32 q=0;q<QuestCount;++q) if ((s.held & cardMask & ~practice)>>q&1) {
        training_ground::ClearBoost(player,q);
        s.held &= ~(1u<<q); heldMask.fetch_and(~(1u<<q)); s.count[q]=s.done[q]=0; s.recent[q]={}; s.lastPoll=0;
        if(q==1) hits=0;
        if(q==3) skillHits=0;
        if(q==4) spellHits=0;
        practiceChanged=true;
    }
    if (s.practice != (practice!=0)) {
        Reset(s,"training_boundary"); s.practice=practice!=0;
    } else if (data != s.data && (hub || !s.held)) Reset(s,"world_changed");
    s.data=data;
    const bool imgParry = jiahao::WeaponsFrame(player, now);   // Nox/Asimi weapon procs active everywhere (incl. Training Ground)
    jiahao::cam::Tick(player, now);   //  camera pulls back while 想象中的敌人 orbs fly
    if (!atHub.load()) jiahao::Tick(data, player, role, now, imgParry);   // Feed relic slot 9 before the board loop below.
    bool changed = practiceChanged;
    U32 finished = FinishedMask(s);
    // Hits and kills arrive between polls; a finished quest takes no more (Observe already skips it).
    if (const U32 k = kills.exchange(0); k && !(finished & 1u)) s.killSeen += k;
    if (const U32 h = hits.exchange(0); h && !(finished & 2u)) if (const U32 n = Rated(s, 1, h, now)) {s.count[1] += n; changed = true;}
    if (const U32 h = skillHits.exchange(0); h && !(finished & 8u)) if (const U32 n = Rated(s, 3, h, now)) {s.count[3] += n; changed = true;}
    if (const U32 h = spellHits.exchange(0); h && !(finished & 16u)) if (const U32 n = Rated(s, 4, h, now)) {s.count[4] += n; changed = true;}
    const bool startReady = starting && !hub && !restoreOpen.load() && !backDue;
    if (now - s.lastPoll >= kPollMs || (startReady && (starting & s.held))) {
        s.lastPoll = now;
        // A selected quest stays active when the actor loses its marker on a fall.
        // Outside a run the only eligible cards are those added by the training station.
        U32 held = hub ? practice : (s.held & cardMask);
        if (!hub) for (U32 q = 0; q < QuestCount; ++q) if (HasAbility(player, quest_policy::Marker[q])) held |= 1u << q;
        if (held & ~s.held) {   // new ones only: the board also holds relic quests, and nothing ever leaves it in an expedition
            Log("QUEST_HELD|mask=%x->%x|counts=%u,%u,%u,%u,%u|done=%u,%u,%u,%u,%u|slot=%u", s.held, s.held | held, s.count[0], s.count[1], s.count[2], s.count[3], s.count[4], s.done[0], s.done[1], s.done[2], s.done[3], s.done[4], role);
            s.held |= held; changed = true;   // a quest stays on the board for the expedition once seen
        }
        if (startReady && StartMasterQuests(s, held, player, data, role)) changed = true;
        heldMask.store(held & ~finished);
        if ((held & 1u) && !(finished & 1u)) {
            const int native = ResultCount(kTeamKills);
            if (native >= 0) {
                if (s.killBase < 0 || native < s.killBase + static_cast<int>(s.killNative)) s.killBase = native - static_cast<int>(s.killNative);
                s.killNative = static_cast<U32>(native - s.killBase);
            }
        }
        const int level = Read<int>(data + quest_policy::LevelOffset, -1);
        if (level >= 1 && level <= 999 && static_cast<U32>(level) != s.level) {s.level = static_cast<U32>(level); changed = true;}
        if ((held & 4u) && !(finished & 4u)) {if (s.count[2] != s.level) {s.count[2] = s.level; changed = true;}}
        // 射手大师 / 升级！大饼超进化！ / 多重咏唱: the tier marker GF reads stays on while the quest is held (re-applied after death or a reload).
        for (U32 q = 0; q < QuestCount; ++q) {
            if (!(held & (1u << q)) || !s.done[q] || !quest_policy::BoostTier[q][0]) continue;
            const U32 tier = quest_policy::BoostTier[q][std::min<U32>(s.done[q], quest_policy::BoostTiers) - 1];
            if (!HasAbility(player, tier)) {const bool ok = Apply(player, tier); Log("QUEST_BOOST_TIER|quest=%u|tier=%u|marker=%u|applied=%u", q, s.done[q], tier, ok ? 1u : 0u);}
        }
        // the copies' damage steps (stages 2 and 4) of the quests held now.
        U32 steps = 0;
        for (U32 c = 0; c < quest_boost::Copies.size(); ++c) {const U32 q = quest_boost::Copies[c].quest; if (held >> q & 1) steps |= quest_boost::DamageSteps(s.done[q]) << (8 * c);}
        if (copySteps.exchange(steps) != steps) Log("QUEST_COPY_DAMAGE|steps=%06x", steps);
    }
    if (!(finished & 1u)) {
        const U32 k = std::max(s.killSeen, s.killNative) + s.killCarry;
        if (k != s.count[0]) {
            if (killLogs.fetch_add(1, std::memory_order_relaxed) < 40)
                Log("QUEST_KILLS|count=%u->%u|team=%u|observed=%u|base=%d|own_result=%d", s.count[0], k, s.killNative, s.killSeen, s.killBase, ResultCount(kOwnKills));
            s.count[0] = k; changed = true;
        }
    }
    // Relic-line quests: relic_sys's numbers as they are now; once seen a quest stays on the board for the expedition.
    if (!atHub.load()) for (U32 k = 0; k < kRelicQuests; ++k) {
        if (!(relicHeld >> k & 1)) continue;
        const U32 q = QuestCount + k; const RelicIn& r = relicIn[k];
        if (!(s.held >> q & 1)) {s.held |= 1u << q; changed = true; Log("QUEST_RELIC_HELD|quest=%u|count=%u|done=%u", q, r.count, r.done);}
        if (s.count[q] == r.count && s.done[q] == r.done && s.relicGoal[k] == r.goal && s.fails[q] == r.fails && s.lost[q] == r.lost && s.paid[q] == r.paid && s.risk[q] == r.risk) continue;
        if (s.done[q] != r.done) Log("QUEST_STAGE|quest=%u|stage=%u|count=%u|relic=1|paid=%u", q, r.done, r.count, r.paid);
        if (s.fails[q] != r.fails) Log("QUEST_FAILED|quest=%u|fails=%u|lost=%u|count=%u", q, r.fails, r.lost, r.count);
        s.count[q] = r.count; s.done[q] = r.done; s.relicGoal[k] = r.goal; s.fails[q] = r.fails; s.lost[q] = r.lost; s.paid[q] = r.paid; s.risk[q] = r.risk; changed = true;
    }
    // Stage payouts, one at a time; the native stone/menu transaction stays authoritative, as for the 命运轮盘 orbs.
    if (now >= s.nextPay && stone.stage == StoneStage::Idle && !stoneRequests.load() && !restoreOpen.load()) {   // not before the restore is decided
        for (U32 q = 0; q < QuestCount; ++q) {
            if (starting & (1u << q)) continue; // first Fold, then the start, then any hits earned during the rejoin
            if (!(s.held & (1u << q)) || !(heldMask.load() & (1u << q))) continue;
            const U32 stage = s.done[q];
            if (stage >= MaxTiers || !quest_policy::Goals[q][stage] || s.count[q] < quest_policy::Goals[q][stage]) continue;
            bool drop = false;
            if (Pay(player, data, role, q, stage, drop) || ++s.tries >= kTries) {
                if (s.tries >= kTries) Log("QUEST_PAY_GAVE_UP|quest=%u|stage=%u|tries=%u", q, stage + 1, s.tries);
                if (drop) s.dropped[q] |= 1u << stage;
                ++s.done[q]; s.tries = 0; s.nextPay = now + kPayGapMs;
                Log("QUEST_STAGE|quest=%u|stage=%u|count=%u|goal=%u|finished=%u", q, s.done[q], s.count[q], quest_policy::Goals[q][stage], s.done[q] >= Stages(s, q) ? 1u : 0u);
                if (s.done[q] >= Stages(s, q)) heldMask.fetch_and(~(1u << q));
            } else s.nextPay = now + kRetryMs;
            changed = true;
            break;
        }
    }
    if (!hub && Fold(s)) changed = true;
    Note(s);
    if (changed) ++s.serial;
    Publish(s);
}
} // namespace quest

// Abyss polls every frame (a copy under a shared lock); returns 1 when filled.
namespace quest {
template <U32 N> U32 Fill(ViewOf<N>* out) noexcept {
    AcquireSRWLockShared(&lock); const State s = state; ReleaseSRWLockShared(&lock);
    out->serial = s.serial; out->held = s.held & ((1u << N) - 1); out->level = s.level;
    for (U32 q = 0; q < N; ++q) {
        out->count[q] = s.count[q]; out->done[q] = s.done[q]; out->dropped[q] = s.dropped[q];
        out->fails[q] = s.fails[q]; out->lost[q] = s.lost[q]; out->paid[q] = s.paid[q]; out->risk[q] = s.risk[q];
        for (U32 t = 0; t < kTiers; ++t) out->goal[q][t] = Goal(s, q, t);
    }
    if constexpr (N > QuestCount + 10u) {
        recluse_latent::OverlayTrainingWitch(out->held, out->count, out->done, out->goal[QuestCount + 10u], kTiers, N);
    }
    return 1;
}
} // namespace quest
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_QuestPollV1(quest::View* out) noexcept {
    if (!out) return 0;
    if (out->size == sizeof(quest::View)) return quest::Fill(out);
    if (out->size == sizeof(quest::ViewV9)) return quest::Fill(reinterpret_cast<quest::ViewV9*>(out));
    if (out->size == sizeof(quest::ViewV8)) return quest::Fill(reinterpret_cast<quest::ViewV8*>(out));
    if (out->size == sizeof(quest::ViewV7)) return quest::Fill(reinterpret_cast<quest::ViewV7*>(out));
    if (out->size == sizeof(quest::ViewV6)) return quest::Fill(reinterpret_cast<quest::ViewV6*>(out));
    return 0;
}
