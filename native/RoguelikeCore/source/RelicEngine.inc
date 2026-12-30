// Core relic effects for executable 9545e873.
// Included inside namespace relic_sys, after the store and Apply / Remove / Has.
//   multipliers: every engine source of a kind (初始日, 等级上限, 猎首 stacks, per level / per orb, the engine's own)
//                 multiplied into one number; the matching combined row (attack / cut / HP / runes / stamina / healing, 1 % steps)
//                 stays on while the run lives (250 ms, swapped when the number moves)
//   orbs        : own three-choice orbs on the personal route (NativeChoiceReward), one ItemLotParam_enemy tuple per colour
//                 combination (kOrbLot + (c0*9 + c1*3 + c2)*10), one every 1.5 s
//   level price : 0x1406C7CD0(target) hooked: caps (苦行 7 / 少年得志 10 / 登峰造极 30) answer 999,999,999; 苦行 at its cap
//                 buys ONE orb per confirmation at 8.
//                 Lv8 + 2,000 per orb already paid for, including pending orbs. Only per-orb stats stop at 20.
//                 登峰造极 16+ = the Lv15 price less its 调律
//   enemy runes : 0x140668380(player, base, deadActor, bossFlag) hooked: 猎首 multiplies the base (normal x0.4, 强敌 x1.6 since
//                →; its 调律 multiplies on top) and
//                 counts 强敌 kills: the dead NpcParam's reward lots in the purple-orb reward groups (strong-enemy-drop-evidence)
//   far kills   : a death outside the loaded area reaches the hook without the actor (x0.4 so far). The machine that had the
//                 actor tells the room what it was (RelicPeers.inc 击杀: kind + rune base); a far kill with the same base
// within 10 s is paid up to the 强敌 rate and counted (猎首)
//   level       : 0x140209E20 set level (+ the game's own 0x14020E170 / 0x14020DCD0 refresh after it, as 0x140601355 does); a raise
//                 also runs 0x140209EF0 (the weapon use level +0x10C, as the game's level-ups do;  少年得志 Lv5 had use level 1);
//                 a lower brings +0x10C down to the new level if above it ( 苦行 result screen Lv8: the exchange buy's native
//                 level-up had raised it to 8)
//                 永夜's level-up, 强敌 purple); the bank is paid when the night boss falls (flags 7502 / 7507, or the next day),
//                 the final day pays at once. A 倒地 fails the quest and loses 50 % of the bank, rounded up, at most 3
//                 (调律: the first down each day costs nothing, but ends the no-down bonuses).
//                 Paid out ( night, ):
//                 each banked orb is a weapon at the player's feet 1 in 4 (the best of the orb's three colours), else the
//                 three-choice 潜在能力 orb it was banked as ( ; PayOrb).
//                倒地, one per spell of HP 0: the near-death state (stateInfo 2099, 濒死; HP reads
//                 0 there too) shows up, or HP 0 without it for 1 s (alone there is no near death) / 12 s with teammates (a
//                 throw takes HP to 0 before near death goes on). The old fallback, the level dropping (or at Lv1 the runes
//                 「被偷等级也会算死亡，失去球」), and near death now counts on its own.
//   一掷千金    : (v44) the level price x1.75, every merchant lists the 命运轮盘 ticket (RelicShop.inc), the paid
//                 spins rise 3,333 each from 33,333, no cap ( was one flat 33,333; lottery::gamble, less the shop
//                 调律), the day's first spin free (调律), 攻击力 per spin (added, no cap; was multiplied);
//                 gear and items come as one thing, no three-choice orb ( WheelPrize; 潜在能力 is an orb again since
//                 ); runes x1.30 (固有, ), its
//                 调律 「增加获得的卢恩」 on top; 潜在能力 刷新 with no charge left costs 10,000 runes,
//                 1,000 more each time (固有, , AbilityReroll.h)
namespace runsave {
inline bool AscSpent() noexcept;
inline bool Ended() noexcept;
inline void PaidChanged(ULONGLONG now, bool inserted) noexcept;
}
namespace eng {
enum E : int { Late = 0, Hunt, Peak, Young, Ascetic, Thin, Gamble };   // appended, saves store the number
inline constexpr int kEngines = kCoreEngines;
enum T : int { LateRunes = 0, LatePurple, LateGold, LateLv15Gold, LateOrbRunes, LateNPurple,
               HuntNormalRunes, HuntStrongRunes, HuntOrbGold, HuntExtraOrb, HuntStack,
               PeakPrice, PeakAtkLv, PeakHpLv, PeakHealLv, PeakRunes,
               YoungLevel, YoungDayAtk, YoungDayStamina, YoungDayRunes, YoungCapAtk, YoungCapCut,
               AscStamina, AscGold, AscNGold, AscHp, AscAtk, AscRunes,
               YoungDayHp, YoungHeldAtk, AscHeal, AscEarlyRunes,     // v41 : appended, the stored numbers above stay
               ThinLose, ThinDayAtk, ThinDayCut, ThinLowCut, ThinClaimHp,              // v44 如履薄冰
               GambleShop, GambleLow, GambleSpinAtk, GambleFree, GambleRunes,
               ThinBankAtk, GambleSpinHp };  // v71: always append
static_assert(AscStamina == 22 && kTune[AscStamina].steps == 10 && kTune[AscStamina].engine == Ascetic);
static_assert(AscHeal == 30 && kTune[AscHeal].steps == 5 && kTune[AscHeal].engine == Ascetic);
static_assert(AscEarlyRunes == 31 && kTune[AscEarlyRunes].steps == 15 && kTune[AscEarlyRunes].lo == 15.f && kTune[AscEarlyRunes].engine == Ascetic);
static_assert(ThinBankAtk == 42 && GambleSpinHp == 43 && kTunes == 44, "调律 order changed: update eng::T");
constexpr bool TunesFit() noexcept { for (const auto& t : kTune) if (t.engine >= kEngines) return false; return kTune[kTunes - 1].engine == kEngines - 1; }
static_assert(TunesFit(), "核心遗物 count changed: update eng::E");
inline constexpr UP PriceRva = 0x6C7CD0, RuneRva = 0x668380, SetLevelRva = 0x209E20, RefreshARva = 0x20E170, RefreshBRva = 0x20DCD0;
inline constexpr U8 PriceBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0xD9};                     // push rbx; sub rsp,50h; mov ebx,ecx
inline constexpr U8 RuneBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x60};    // push rbx,rbp,rsi,rdi,r14; sub rsp,60h
inline constexpr U8 SetLevelBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x89, 0x51, 0x68, 0x44, 0x8B, 0xC2};
inline constexpr U8 RefreshABytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
inline constexpr U8 RefreshBBytes[] = {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC};
//PlayerGameData +0x10C = the use level every weapon check reads (RelicWeaponLevel.inc),
// apart from the level +0x68. Only 0x140209EF0 writes it: mode bit GameMan+0xD8 off = copy +0x68, on = raise only (the main player's
// raise also records the level, tail 0x140212780). The game runs it after its level-ups (menu 0x1407ECE4B, effect-driven 0x1406710FA:
// set level, this, the two refreshes), not after the death level-down (0x1406012F0). SetLevel did not, so 少年得志's Lv5 start kept
// use level 1 (蓝色 needs 3) until the first real level-up.
inline constexpr UP UseLevelRva = 0x209EF0;
inline constexpr U8 UseLevelBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0xE8, 0xC2, 0x42, 0xFF, 0xFF,   // push rbx; sub rsp,20h; mov rbx,rcx; call 0x1401FE1C0
    0x8B, 0x53, 0x68, 0x84, 0xC0, 0x75, 0x0C, 0x89, 0x93, 0x0C, 0x01, 0x00, 0x00};                                         // mov edx,[rbx+68h]; test al,al; jne; mov [rbx+10Ch],edx
inline constexpr int kUseLevelOff = 0x10C;
// Teammates learn a level only from packet 0x29 sub-type 13: 0x1404F2920 sends [13][this player's PGD +0x68] to the room
// (their copy runs 0x1404F1CAE -> SetLevel + refresh). The game calls it after its own SetLevel (death level-down at
// 0x140601387, level-up menu at 0x1407ECF86) around a scratch lock built on the stack: ctor 0x1421888F0, vtable
// 0x142C0C0F0, dtor 0x142188960. Without it 少年得志's Lv5 stayed Lv1 on the teammate's status page (co-op test).
inline constexpr UP SendLevelRva = 0x4F2920, SendLevelSubRva = 0x4F2988, SendLevelTypeRva = 0x4F2A2A, LockCtorRva = 0x21888F0,
    LockDtorRva = 0x2188960, LockVtableRva = 0x2C0C0F0, SendLevelUseRva = 0x601387;
inline constexpr U8 SendLevelBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30};
inline constexpr U8 SendLevelSub[] = {0xC6, 0x00, 0x0D};                // mov byte ptr [rax],0Dh
inline constexpr U8 SendLevelType[] = {0xBA, 0x29, 0x00, 0x00, 0x00};   // mov edx,29h
inline constexpr U8 LockCtorBytes[] = {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9};
inline constexpr U8 LockDtorBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8D, 0x05};
// lea rax,[0x142C0C0F0] ; mov [rsp+20h],rax ; lea rcx,[rsp+20h] ; call 0x1404F2920
inline constexpr U8 SendLevelUse[] = {0x48, 0x8D, 0x05, 0x62, 0xAD, 0x60, 0x02, 0x48, 0x89, 0x44, 0x24, 0x20, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0xE8};
inline constexpr std::uint64_t LevelSyncFirstMs = 5000, LevelSyncEveryMs = 30000;   // again after a set: late or rejoining teammates
// Core near page after RelicSystem's relay (0xF800..0xF880): price trampoline / relay, rune trampoline / relay
inline constexpr UP PriceTramp = 0xF880, PriceRelay = 0xF8B0, RuneTramp = 0xF8D0, RuneRelay = 0xF900, NearEnd = 0xF940;
// 少年得志: 0x140E9BC40(row wrapper) = a ShopLineupParam row's price, what every
// in-run merchant shows and charges. Hooked: x(1 - cut) while on.
// A menu already open keeps the prices it was built with. Near page after RelicWeaponLevel (..0xFC50), checked zero.
inline constexpr UP ShopRva = 0xE9BC40, ShopTramp = 0xFC50, ShopRelay = 0xFC70, ShopEnd = 0xFC80;
inline constexpr U8 ShopBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20};   // push rbx; sub rsp,20h
inline constexpr U8 ShopNext[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x8B, 0xD9};   // mov rax,[rcx+8]; mov rbx,rcx (guard only)
inline constexpr int kLevelOff = 0x68;
//  苦行 (a): the grace level-up menu (CS::PlayerLevelUpDialog) holds its own level
// (+0x3E7C, level + 8 stats) and what is being bought (+0x3EA0). A buy commits the bought level (0x1407ECD70: SetLevel(data,
// [request])); then its done callback 0x140A401D0 (std::function slot 2 of vtable 0x142C65A48, self +8 = the dialog) copies bought
// into held and asks held + 1 next, never reading PGD again. Tick set the level back to 7, the menu still held 8, so its next buy
// wrote 9 = two exchanges for one level: the k-th buy without closing the menu gave k orbs at the price of level 7 + k(k+1)/2.
// Restore the cap before the dialog copies the purchase and refreshes its price list.
inline constexpr UP LevelDoneRva = 0xA401D0, LevelCopyRva = 0xA40270;
inline constexpr U8 LevelDoneBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x60};   // mov [rsp+10h],rbx; mov [rsp+18h],rsi; push rdi; sub rsp,60h
// mov rcx,[rdi+8]; movups xmm0,[rcx+3EA0h]; movups [rcx+3E7Ch],xmm0; .. +3EB0h -> +3E8Ch; mov eax,[rcx+3EC0h]; mov [rcx+3E9Ch],eax (guard only)
inline constexpr U8 LevelCopyBytes[] = {0x48, 0x8B, 0x4F, 0x08, 0x0F, 0x10, 0x81, 0xA0, 0x3E, 0x00, 0x00, 0x0F, 0x11, 0x81, 0x7C, 0x3E, 0x00, 0x00,
    0x0F, 0x10, 0x89, 0xB0, 0x3E, 0x00, 0x00, 0x0F, 0x11, 0x89, 0x8C, 0x3E, 0x00, 0x00, 0x8B, 0x81, 0xC0, 0x3E, 0x00, 0x00, 0x89, 0x81, 0x9C, 0x3E, 0x00, 0x00};
inline constexpr int kMenuHeld = 0x3E7C, kMenuBought = 0x3EA0, kMenuStatus = 0x24;
inline constexpr int kMenuCost = 0x41B4;   // observed on the grace menu, log only
inline constexpr UP LevelDoneTramp = 0xFF40, LevelDoneRelay = 0xFF60, LevelDoneEnd = 0xFF70;   // near page after OrbMarkerVisibility (..0xFF40), checked zero
// NpcParam: rewardItemLot_1 +0x6C, rewardItemLot_2 +0x2D8, chaosMatchingRewardLotId +0x338 (NpcParam.xml offsets, getSoul +0x2C
// read the same way at 0x1403DE7AD). The 43 reward groups NpcParam points at that hold the purple pool (4200200).
inline constexpr int kStrongGroups[] = {6110000, 6110010, 6601200, 6601210, 6200000, 6701100, 6701110, 6124000, 6852000, 6110200, 6110210,
    6640000, 6703100, 6703110, 6702200, 6702210, 6100100, 6100110, 6121000, 6124100, 6124110, 6640100, 6640110, 6830050, 6830000,
    6830010, 6310000, 6310010, 6122000, 6122010, 6850000, 6122500, 6122510, 6703200, 6703210, 6702100, 6702110, 6122100, 6122110,
    6600100, 6600110, 6721000, 6721010,
    //  the other native 强敌 rewards the purple-only scan missed. 6210000 = the
    // night-boss group most night bosses point at (44 NpcParam rows: 双神皮夜王, 玛莲妮亚, 拉达冈 ...; gold 4200600 / 4200680),
    // 6420000/10 high-tier evergaol and 6430000/10 the oldest gaol (4200220 + gold). Scan:
    6210000, 6420000, 6420010, 6430000, 6430010,
    // 塔之镇 腐败树灵 59600088 (reward group "GH Castle Roof Unused", the only NpcParam row that uses it in the maps; audit by the
    6722000};
inline constexpr int kNightBossGroups[] = {6200000, 6210000};   // 夜晚首领
inline constexpr U32 kNightFlag[2] = {7502, 7507};   // night 1 / night 2 boss dead (group 7, reset each run)
//群体首领 = a map boss event (90015002) whose character is an MSB group: 大空洞西方地底要塞
// 的双神皮、东方的双腐败骑士, 营地／废墟／锻造村／大教堂／野外的群体首领, the NB1 / NB2 夜晚首领组. Their NpcParam rows have no reward
// lots (the map event pays), so StrongKind saw normal enemies: x0.4 runes under 猎首 and no orb. Now a member's kill pays 强敌 runes
// (kind 3, by the NpcParam id the game's own lookup 0x140E954F0 leaves at ref +8, EnemyIns +0x5B8), and the group's clear flag
// (read by outpost::Tick with the stronghold flags) counts one 强敌, or 夜晚首领 for the night groups, per map instance (GroupDone).
// Table generated from the maps and events: RelicGroupBoss.generated.h.
#include "RelicGroupBoss.generated.h"
inline constexpr bool GroupNpcSorted() noexcept {
    for (size_t i = 1; i < std::size(kGroupBossNpc); ++i) if (kGroupBossNpc[i - 1] >= kGroupBossNpc[i]) return false;
    return true;
}
static_assert(GroupNpcSorted(), "kGroupBossNpc must be sorted");
//  如履薄冰 an enemy whose NpcParam reward
// lots hold the blue orb (kind 4, 蓝球敌人) counts half a 强敌 for 如履薄冰 only: every kThinBluePer of them bank one purple orb. 猎首 and
#include "RelicBlueGroups.generated.h"
inline constexpr U32 kThinBluePer = 2;
inline constexpr bool BlueGroupsSorted() noexcept {
    for (size_t i = 1; i < std::size(kBlueGroups); ++i) if (kBlueGroups[i - 1] >= kBlueGroups[i]) return false;
    for (int b : kBlueGroups) for (int s : kStrongGroups) if (b == s) return false;
    return true;
}
static_assert(BlueGroupsSorted(), "kBlueGroups must be sorted and hold no kStrongGroups entry");
static_assert(std::size(kBlueGroups) > 100 && std::binary_search(std::begin(kBlueGroups), std::end(kBlueGroups), 6100000) &&
              !std::binary_search(std::begin(kBlueGroups), std::end(kBlueGroups), 6100100), "blue: low-tier field boss in, mid-tier (strong) out");
//  少年得志 固有: at Lv10, x the cap 调律 on top
inline constexpr double kYoungCapAtk = 1.15, kYoungCapCut = .90;
//  一掷千金 固有 runes x1.30, x its 调律 on top
inline constexpr double kGambleRunes = 1.30;
inline constexpr float kThinLowHp = .40f;
inline constexpr float kHuntStrong = 1.6f;   // 猎首: 强敌 runes x1.6 (x2, then ), the 调律 「击败强敌时，增加获得的卢恩」 on top
inline constexpr U32 kThinCap = 3;
inline constexpr std::uint64_t kThinDeadMs = 1000;   // HP 0 this long, not near death = dead
//   a throw takes HP to 0 and the game only puts the near-death state on when the
// throw ends, so with teammates a spell of HP 0 that has not been near death yet waits this long (throws end well inside it);
// alone there is no near death, HP 0 is death at once. Since near death counts itself, so a throw counts when it ends.
inline constexpr std::uint64_t kThinThrowMs = 12000;

struct Cur { int e = -1; bool has[kTunes]{}; float v[kTunes]{}; };
inline Cur cur{};                       // the run's 核心遗物 (read when the run goes live; game thread)
inline std::atomic<bool> on{};          // a run is live with an engine: the hooks act
inline std::atomic<bool> live{};        // a run is live (with or without an engine): the rune hook reports 强敌 kills
inline bool posAbi = false;             // the native position getter is as expected (landing check)
inline std::atomic<bool> hold{};        // 少年得志's start waits: the run may be one this game comes back into (RelicRunSave.inc)
inline std::atomic<U32> exchanges{};    // 苦行 orbs: stat stacks, purple odds and the guaranteed gold cadence
inline std::atomic<U32> ascPurchases{}; // one paid confirmation per orb (older saves count batches). Logs and RunSave only.
inline std::atomic<bool> levelDoneHook{};
inline std::atomic<unsigned> menuLogs{};
using LevelDoneFn = void(__fastcall*)(void*);
inline LevelDoneFn origLevelDone = nullptr;
inline std::atomic<DWORD> ascThread{};  // set only during a local 苦行 run
// A paid purchase can reach the dialog before the game thread ticks. Include it in the next quote
// immediately. Only the game thread lowers the level, rolls rewards and touches the run save.
inline SRWLOCK ascLock = SRWLOCK_INIT;
inline std::atomic<U32> ascPending{};   // paid orbs reserved against kQueue until the game thread rolls them
inline bool ascResetting{}, ascTickFirst{};
inline void AscStart(DWORD thread) noexcept {
    AcquireSRWLockExclusive(&ascLock);
    ascThread.store(thread); ascPurchases = 0; ascPending = 0; ascResetting = ascTickFirst = false;
    ReleaseSRWLockExclusive(&ascLock);
}
inline std::atomic<U32> strongKills{}, nightKills{};   // from the rune hook, taken by Tick
inline std::atomic<U32> blueKills{};                   //  如履薄冰's 蓝球敌人 (kind 4), taken by Tick
inline std::atomic<bool> priceHook{}, runeHook{}, levelAbi{}, syncAbi{}, useLevelAbi{};
inline std::uint64_t levelSyncNext = 0; inline U32 levelSyncs = 0;   // game thread
inline std::atomic<unsigned> runeLogs{}, priceLogs{};
using PriceFn = std::int64_t(__fastcall*)(int);
using RuneFn = int(__fastcall*)(void*, float, void*, unsigned char);
using ShopPriceFn = U32(__fastcall*)(void*);
inline PriceFn origPrice = nullptr;
inline RuneFn origRune = nullptr;
inline ShopPriceFn origShopPrice = nullptr;
inline std::atomic<bool> shopHook{};
inline std::atomic<float> shopCut{};      // percent off in-run shop prices (0: none); Tick sets it, Off clears it
inline std::atomic<unsigned> shopLogs{};

inline float V(int t) noexcept { return cur.has[t] ? cur.v[t] : 0.f; }
inline int Cap(int e) noexcept { return e == Ascetic ? 7 : e == Young ? 10 : e == Peak ? 30 : 15; }
inline const char* Name(int e) noexcept {
    static const char* const n[kEngines] = {"late", "hunt", "peak", "young", "ascetic", "thin", "gamble"};
    return e >= 0 && e < kEngines ? n[e] : "none";
}

// ---- hooks
inline std::int64_t AscUnit(std::int64_t base, U32 owned) noexcept {
    return base + 2000LL * owned;
}
inline std::int64_t __fastcall PriceHook(int target) noexcept {
    const std::int64_t base = origPrice(target);
    const int e = on.load(std::memory_order_acquire) ? cur.e : -1;
    std::int64_t p = base;
    // Without the completion hook, the menu must not charge for a purchase we cannot confirm.
    if (e == Ascetic && target == 8 && levelDoneHook.load()) {
        // AscDrainLocked moves paid orbs between the two counters. Read the pair in one snapshot.
        AcquireSRWLockShared(&ascLock);
        const U32 owned = exchanges.load() + ascPending.load();
        ReleaseSRWLockShared(&ascLock);
        p = AscUnit(base, owned);
    } else if (target > Cap(e)) p = 999999999;
    else if (e == Peak && target >= 16) p = static_cast<std::int64_t>(static_cast<double>(origPrice(15)) * (1.0 - V(PeakPrice) / 100.0));
    else if (e == Gamble && base > 0) p = std::llround(static_cast<double>(base) * 1.75);
    if (p != base && priceLogs.fetch_add(1) < 60) Log("RELIC_ENGINE_PRICE|engine=%s|target=%d|native=%lld|now=%lld", Name(e), target, static_cast<long long>(base), static_cast<long long>(p));
    return p;
}
inline U32 __fastcall ShopPriceHook(void* w) noexcept {
    const U32 base = origShopPrice(w);
    const float c = shopCut.load(std::memory_order_acquire);
    if (!(c > 0.f) || static_cast<int>(base) <= 0) return base;
    const U32 p = static_cast<U32>(std::max<long>(1, std::lround(static_cast<double>(static_cast<int>(base)) * (1.0 - c / 100.0))));
    if (shopLogs.fetch_add(1, std::memory_order_relaxed) < 40) Log("RELIC_ENGINE_SHOP_PRICE|native=%u|now=%u|cut=%g", base, p, c);
    return p;
}
// 90015460 applies these zero-rune rows only to the two Great Hollow towers.
// If a positive rune callback does arrive, keep the multiplier but leave the orb to
// the floor's network flag (also on peers receiving the kind-3 kill note).
inline bool HollowFloorActor(UP chr) noexcept {
    constexpr U32 ids[] = {98300,98301,98302,98303,98304,98305, 98310,98311,98312,98313,98314,98315,
                           98320,98321,98322,98323,98324,98325};
    U8 found[std::size(ids)]{};
    if (!Present(chr, ids, static_cast<U32>(std::size(ids)), found, nullptr)) return false;
    for (U8 flag : found) if (flag) return true;
    return false;
}
// 0 normal, 1 强敌, 2 夜晚首领 (the dead enemy's NpcParam reward lots), 3 强敌 runes only (group or floor flag pays);
// StrongKind (the rune hook) adds 4 蓝球敌人 (kBlueGroups, 如履薄冰 only; 猎首 pays it as normal)
// Shared with 嘉豪之路: GF snapshots these four NpcParam fields while the parried ChrIns is live.
inline int StrongKindForNpc(int npc, const int* lots) noexcept {
    int kind = 0;
    for (int i = 0; i < 3; ++i) for (int g : kStrongGroups) if (lots[i] == g) kind = std::max(kind, std::find(std::begin(kNightBossGroups), std::end(kNightBossGroups), g) != std::end(kNightBossGroups) ? 2 : 1);
    if (!kind && std::binary_search(std::begin(kGroupBossNpc), std::end(kGroupBossNpc), npc)) kind = 3;
    return kind;
}
inline int StrongKind(void* dead) noexcept {
    __try {
        const UP vt = Read<UP>(reinterpret_cast<UP>(dead)); if (!vt) return 0;
        const UP fn = Read<UP>(vt + 0x1A0); if (!fn) return 0;
        const UP ref = reinterpret_cast<UP(__fastcall*)(void*)>(fn)(dead); if (!ref) return 0;
        const UP row = Read<UP>(ref); if (!row) return 0;
        const int lots[3] = {Read<int>(row + 0x6C, -1), Read<int>(row + 0x2D8, -1), Read<int>(row + 0x338, -1)};
        int kind = StrongKindForNpc(Read<int>(ref + 8, -1), lots);
        if ((kind == 1 || kind == 2) && HollowFloorActor(reinterpret_cast<UP>(dead))) return 3;
        if (!kind) for (int i = 0; i < 3 && !kind; ++i) if (std::binary_search(std::begin(kBlueGroups), std::end(kBlueGroups), lots[i])) kind = 4;
        return kind;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline void AddRunesFar(UP data, int n) noexcept {
    if (!data || n <= 0) return;
    __try { auto* b = reinterpret_cast<volatile int*>(data + 0x6C); const long long next = static_cast<long long>(*b) + n; *b = static_cast<int>(std::min<long long>(next, 999999999)); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// kill notes (game thread: the rune hook writes, the peers tick / engine tick read)
struct KillNote { float base; U8 kind, used; std::uint16_t pad; U32 seq; std::uint64_t at, from; };
inline SRWLOCK killLock = SRWLOCK_INIT;
inline KillNote outbox[16]{}; inline U32 outN = 0;    // 强敌 seen here with the actor: to tell the room
inline KillNote distant[24]{};    inline U32 distantN = 0;    // kills here without the actor (paid as normal so far)
inline KillNote heard[32]{};  inline U32 heardN = 0;  // the room's reports
inline U32 farPaid{};
inline bool Near(float a, float b) noexcept { return std::fabs(a - b) <= std::max(1.f, .005f * std::max(a, b)); }
inline void Note(KillNote* a, U32& n, U32 cap, const KillNote& k) noexcept { if (n < cap) a[n++] = k; else { for (U32 i = 1; i < cap; ++i) a[i - 1] = a[i]; a[cap - 1] = k; } }
inline U32 TakeOutbox(KillNote* out, U32 cap) noexcept {
    AcquireSRWLockExclusive(&killLock);
    const U32 n = std::min(outN, cap); for (U32 i = 0; i < n; ++i) out[i] = outbox[i];
    outN = 0; ReleaseSRWLockExclusive(&killLock);
    return n;
}
// a teammate's report: the same message can come twice (both Steam APIs) and two machines can see the same kill
inline void Heard(std::uint64_t from, U32 seq, U8 kind, float base, std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&killLock);
    bool dup = false;
    for (U32 i = 0; i < heardN && !dup; ++i) {
        const KillNote& h = heard[i];
        dup = (h.from == from && h.seq == seq) || (h.from != from && h.kind == kind && Near(h.base, base) && now - h.at < 3000);
    }
    if (!dup) Note(heard, heardN, 32, KillNote{base, kind, 0, 0, seq, now, from});
    ReleaseSRWLockExclusive(&killLock);
}
inline void MatchFar(UP data, std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&killLock);
    for (U32 i = 0; i < distantN;) { if (now - distant[i].at > 10000) distant[i] = distant[--distantN]; else ++i; }
    for (U32 i = 0; i < heardN;) { if (now - heard[i].at > 10000) heard[i] = heard[--heardN]; else ++i; }
    for (U32 h = 0; h < heardN; ++h) {
        if (heard[h].used) continue;
        int best = -1;
        for (U32 f = 0; f < distantN; ++f) if (!distant[f].used && Near(distant[f].base, heard[h].base) && (best < 0 || distant[f].at < distant[best].at)) best = static_cast<int>(f);
        if (best < 0) continue;
        distant[best].used = heard[h].used = 1;
        const float base = distant[best].base; const int kind = heard[h].kind;
        const float was = .4f * (1.f + V(HuntNormalRunes) / 100.f), is = kHuntStrong * (1.f + V(HuntStrongRunes) / 100.f);
        const int add = cur.e == Hunt && kind != 4 ? static_cast<int>(std::lround(base * (is - was))) : 0;   // 如履薄冰: the count only
        AddRunesFar(data, add);
        if (kind == 4) { if (cur.e == Thin) blueKills.fetch_add(1); }   //  蓝球敌人: 如履薄冰 only
        else if (kind != 3) { strongKills.fetch_add(1); if (kind == 2) nightKills.fetch_add(1); }   // 群体首领: the group's flag counts
        ++farPaid;
        Log("RELIC_ENGINE_FAR_KILL|kind=%d|base=%.0f|from=%llx|runes=+%d|late_ms=%llu", kind, base, heard[h].from, add, now - distant[best].at);
    }
    ReleaseSRWLockExclusive(&killLock);
}
inline int __fastcall RuneHook(void* player, float base, void* dead, unsigned char boss) noexcept {
    if (live.load(std::memory_order_acquire) && reinterpret_cast<UP>(player) == LocalPlayer() && base > 0) {
        const int kind = dead ? StrongKind(dead) : (boss ? 1 : 0);   // a death outside the loaded area: only the boss flag
        const std::uint64_t now = GetTickCount64();
        if (dead && kind) { AcquireSRWLockExclusive(&killLock); Note(outbox, outN, 16, KillNote{base, static_cast<U8>(kind), 0, 0, 0, now, 0}); ReleaseSRWLockExclusive(&killLock); }
        const int e = on.load(std::memory_order_acquire) ? cur.e : -1;
        if (e == Hunt || e == Thin || (e == Young && Day() == 1)) {   // v44 如履薄冰 banks an orb per 强敌 the same way 猎首 counts them
            if (kind == 1 || kind == 2) { strongKills.fetch_add(1); if (kind == 2) nightKills.fetch_add(1); }
            else if (kind == 4) { if (e == Thin) blueKills.fetch_add(1); }   //  蓝球敌人
            else if (!dead) { AcquireSRWLockExclusive(&killLock); Note(distant, distantN, 24, KillNote{base, 0, 0, 0, 0, now, 0}); ReleaseSRWLockExclusive(&killLock); }
        }
        if (e == Hunt) {
            const float k = kind && kind != 4 ? kHuntStrong * (1.f + V(HuntStrongRunes) / 100.f) : .4f * (1.f + V(HuntNormalRunes) / 100.f);
            if (runeLogs.fetch_add(1) < 200 || (kind && kind != 4)) Log("RELIC_ENGINE_RUNES|kind=%d|loaded=%u|boss=%u|base=%.0f|x%.3f", kind, unsigned(dead != nullptr), unsigned(boss), base, k);
            base *= k;
        } else if (e == Thin && kind) Log("RELIC_ENGINE_THIN_KILL|kind=%d|loaded=%u|base=%.0f", kind, unsigned(dead != nullptr), base);
    }
    return origRune(player, base, dead, boss);
}
// a 群体首领's clear flag went on here (outpost::Tick; the flag is network-synced, so every machine counts its own): one 强敌, or
// 夜晚首领 for the night groups, as if the rune hook had seen it
inline void GroupDone(int flag, int inst, bool night) noexcept {
    const int e = live.load(std::memory_order_acquire) && on.load(std::memory_order_acquire) ? cur.e : -1;
    if (e == Hunt || e == Thin || (e == Young && Day() == 1)) { strongKills.fetch_add(1); if (night) nightKills.fetch_add(1); }
    Log("RELIC_ENGINE_GROUP_BOSS|flag=%d|instance=%d|night=%u|engine=%d", flag, inst, unsigned(night), e);
}

// ---- level
// Tell the room this player's level, the way the game does after its own SetLevel.
inline bool SendLevel() noexcept {
    if (!syncAbi.load()) return false;
    alignas(16) U8 lock[0x40] = {};
    __try {
        Fn<void*(__fastcall*)(void*, int)>(LockCtorRva)(lock, -1);
        *reinterpret_cast<UP*>(lock) = imageBase + LockVtableRva;
        Fn<void(__fastcall*)(void*)>(SendLevelRva)(lock);
        Fn<void(__fastcall*)(void*)>(LockDtorRva)(lock);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { syncAbi = false; Log("RELIC_LEVEL_SYNC_EXCEPTION|off=1"); return false; }
}
inline bool SetLevel(UP data, int level) noexcept {
    if (!levelAbi.load() || !data || level < 1 || level > 99) return false;
    const int was = Read<int>(data + kLevelOff, 0);
    const bool use = level > was && useLevelAbi.load();   // a raise moves the use level too, as the game's level-ups do
    // A lower is 苦行 back to 7 or a cap (RelicLevels): the native level-up that went past it already raised the use level, so bring
    // it down too ( 苦行 showed Lv8 on the result screen). Weapons above the cap still work: RelicWeaponLevel lowers their need
    // to the cap. The native death level-down keeps its use level; that path is not ours.
    const bool drop = level < was && useLevelAbi.load();
    __try {
        Fn<void(__fastcall*)(UP, int)>(SetLevelRva)(data, level);
        if (use) Fn<void(__fastcall*)(UP)>(UseLevelRva)(data);
        else if (drop && *reinterpret_cast<int*>(data + kUseLevelOff) > level) *reinterpret_cast<int*>(data + kUseLevelOff) = level;
        Fn<void(__fastcall*)(UP)>(RefreshARva)(data);
        Fn<void(__fastcall*)(UP)>(RefreshBRva)(data);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_ENGINE_LEVEL_EXCEPTION|level=%d", level); return false; }
    const bool sent = SendLevel(); levelSyncNext = GetTickCount64() + LevelSyncFirstMs;
    Log("RELIC_LEVEL_SYNC|level=%d|sent=%u|use_level=%d", level, unsigned(sent), Read<int>(data + kUseLevelOff, -1));
    return true;
}

// ---- orbs
struct OrbReq { U8 c[3]; char why; U8 tries; };
inline constexpr U32 kQueue = 64;   // 如履薄冰 pays its whole bank at once
inline OrbReq queue[kQueue]; inline U32 queued = 0;
inline std::uint64_t nextOrb = 0;
inline void Queue(U8 a, U8 b, U8 c, char why) noexcept {
    if (queued < kQueue) queue[queued++] = {{a, b, c}, why, 0};
    Log("RELIC_ENGINE_ORB_QUEUED|why=%c|colours=%u%u%u|queued=%u", why, a, b, c, queued);
}
inline U8 Colour(float purple, float gold) noexcept { const int r = rng(10000); return r < gold * 100 ? 2 : r < (gold + purple) * 100 ? 1 : 0; }
inline void PurpleOrb(float goldPct, char why) noexcept { U8 c[3]; for (U8& x : c) x = rng(10000) < goldPct * 100 ? 2 : 1; Queue(c[0], c[1], c[2], why); }
inline void GoldOrb(char why) noexcept { Queue(2, 2, 2, why); }
inline void LevelOrb(int level) noexcept {   // 大器晚成: each choice blue / purple / gold (96 / 3 / 1 + 调律)
    const float p = 3.f + V(LatePurple), g = 1.f + V(LateGold);
    U8 c[3] = {Colour(p, g), Colour(p, g), Colour(p, g)};
    if (cur.has[LateNPurple] && level >= static_cast<int>(V(LateNPurple)) + 1 && c[0] < 1) c[0] = 1;   // 等级N以后: a purple at least
    if (cur.has[LateLv15Gold] && level == 15) c[0] = 2;
    Queue(c[0], c[1], c[2], 'L');
}
inline void AddRunes(UP data, int n) noexcept {   // written straight, as the 命运轮盘 refund
    if (!data || n <= 0) return;
    __try { auto* b = reinterpret_cast<volatile int*>(data + 0x6C); const long long next = static_cast<long long>(*b) + n; *b = static_cast<int>(std::min<long long>(next, 999999999)); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// the sortie drop: an orb made in the air falls out of reach. Landed = the player dropped well below the highest
// point seen, then held a height (no fast rise / fall) for 1.5 s. A run joined on the ground (no drop) waits 40 s;
// no position at all: 20 s.
struct Ground { bool seen{}, landed{}; float top{}, last{}; std::uint64_t from{}, still{}; };
inline Ground ground{};
inline bool Landed(UP chr, std::uint64_t now) noexcept {
    if (ground.landed) return true;
    if (!ground.from) ground.from = now;
    const std::uint64_t since = now - ground.from;
    fate_signals::Position p{};
    const bool got = posAbi && chr && fate_signals::GetPosition(chr, p);
    if (got) {
        if (!ground.seen) { ground.seen = true; ground.top = ground.last = p.y; ground.still = now; }
        if (std::fabs(p.y - ground.last) > .6f) ground.still = now;   // .6 m in 250 ms: falling, not walking a slope
        ground.top = std::max(ground.top, p.y); ground.last = p.y;
    }
    const bool dropped = ground.seen && ground.top - ground.last > 15.f, held = ground.seen && now - ground.still >= 1500;
    ground.landed = (held && (dropped || since >= 40000)) || (!ground.seen && since >= 20000) || since >= 120000;
    if (ground.landed) Log("RELIC_ENGINE_LANDED|after_ms=%llu|top=%.1f|y=%.1f|seen=%u|pos_abi=%u", since, ground.top, ground.last, unsigned(ground.seen), unsigned(posAbi));
    return ground.landed;
}
// 如履薄冰's pay: a queued 'T' is the three-choice 潜在能力 orb of its colour tuple, a 'g' a weapon at the player's feet, colour c[0].
//  ..  the 潜在能力 was given at once ('p'); a run saved then still holds 'p' entries, paid as the orb of their colour.
// AwardLot (items of the 命运轮盘, 嘉豪之路's 小圆盾): 0x581800 is the game's AwardItemLot (EMEVD 0x58E338 and the talk script's give
// both reach it through the thunk 0x5769A0 as (item manager, lot, false, 2)). It rolls the lot for the local player -- the generation
// call 0x5818A5 is one of Core's local eligibility sites (RewardEligibility.h) -- and gives each item through 0x57CA60 with the notice.
// Weapons: RelicThinGearLots (LocalRewardKinds.h) on the personal route, one native pickup like the Abyss single lots.
inline constexpr char kThinOrb = 'T', kThinGear = 'g';
inline constexpr char kYoungGear = 'y';   // 少年得志's special blue weapon orb (RelicYoungGearLot, three picks), paid once landed
inline constexpr UP AwardLotRva = 0x581800, AwardThunkRva = 0x5769A0;
inline constexpr U8 AwardLotBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,
    0x48, 0x8D, 0x6C, 0x24, 0xA0, 0x48, 0x81, 0xEC, 0x60, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x05, 0x45, 0x47, 0x56, 0x03, 0x48, 0x33, 0xC4,
    0x48, 0x89, 0x45, 0x50, 0x45, 0x8B, 0xE9, 0x44, 0x88, 0x44, 0x24, 0x40, 0x44, 0x8B, 0xE2, 0x4C, 0x8B, 0xF1};
inline constexpr U8 AwardThunkBytes[] = {0xE9, 0x5B, 0xAE, 0x00, 0x00};   // jmp 0x140581800
inline int awardAbi = -1;   // -1 unchecked, 0 off, 1 checked (game thread)
inline bool AwardAbi() noexcept {
    if (awardAbi < 0) {
        awardAbi = ExactGuard(AwardLotRva, AwardLotBytes, sizeof AwardLotBytes) && ExactGuard(AwardThunkRva, AwardThunkBytes, sizeof AwardThunkBytes) &&
                   ::quest::get_item::Abi() ? 1 : 0;
        Log("RELIC_ENGINE_AWARD_ABI|ok=%d", awardAbi);
    }
    return awardAbi == 1;
}
// 1 = ran, 0 = not called (a manager missing), -1 = faulted inside (the route goes off; never replayed)
inline int AwardLot(U32 lot) noexcept {
    namespace gi = ::quest::get_item;
    const UP manager = Read<UP>(imageBase + gi::kItemMan);
    if (!manager || !Read<UP>(imageBase + gi::kNoticeMan) || !Read<UP>(imageBase + gi::kWorldChrMan)) return 0;
    __try { Fn<void(__fastcall*)(void*, int, bool, int)>(AwardLotRva)(reinterpret_cast<void*>(manager), static_cast<int>(lot), false, 2); return 1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { awardAbi = 0; return -1; }
}
// AwardLot plus what that lot's generation made (context +0x14); -1 = no generation of it went through the reward hook
inline int AwardLotMade(U32 lot, int& made) noexcept {
    ::reward_eligibility::watchLot = lot; ::reward_eligibility::watchCount = ~0u;
    const int ran = AwardLot(lot);
    const U32 n = ::reward_eligibility::watchCount; ::reward_eligibility::watchLot = 0;
    made = n == ~0u ? -1 : static_cast<int>(n);
    return ran;
}
// the lot a queued entry drops at the player's feet
inline U32 PayLot(const OrbReq& r) noexcept {
    if (r.why == kYoungGear) return RelicYoungGearLot;
    if (r.why == kThinGear) return RelicThinGearLots[std::min<U8>(r.c[0], 2)];
    return kOrbLot + static_cast<U32>(r.c[0] * 9 + r.c[1] * 3 + r.c[2]) * 10u;
}
inline void PayOrb(UP chr, std::uint64_t now) noexcept {
    if (!queued || now < nextOrb) return;
    OrbReq& r = queue[0];
    // Landed() remembers the first descent. A teammate may kill a boss during a later flight.
    // Keep the rolled Hunt reward at the head without spending retries or creating an airborne pickup.
    if ((r.why == 'S' || r.why == 'X' || r.why == 'B') && (!chr || !::echo_release::Grounded(chr))) return;
    const U32 lot = PayLot(r);
    const UP player = LocalPlayer(); const U32 role = LocalSlot(LocalData());
    U32 created = 0; bool ok = false;
    const bool paid = r.why == 'A' || r.why == 'N';
    // Landed only remembers the first descent. A delayed order can outlive
    // another flight, a down or even the end of the expedition.
    if (paid && player && (runsave::Ended() || !Live(chr) || !::echo_release::Grounded(chr))) return;
    if (player && role) ok = NativeChoiceReward(player, lot, role, created);
    Log("RELIC_ENGINE_ORB|why=%c|lot=%u|created=%u|complete=%u|try=%u", r.why, lot, created, unsigned(ok), unsigned(r.tries));
    // A and N are paid ascetic purchases, already counted by AscDrainLocked.
    // Keep the same roll on zero inserts. Never replay a partially created group.
    if (!ok && !created && r.tries >= 4 && paid) {
        if (r.tries < 255) ++r.tries;
        const OrbReq pending = r;
        for (U32 i = 1; i < queued; ++i) queue[i - 1] = queue[i];
        queue[queued - 1] = pending;
        nextOrb = now + (queued > 1 ? 1200 : 5000);
        return;
    }
    if (ok || created || ++r.tries >= 5) {
        for (U32 i = 1; i < queued; ++i) queue[i - 1] = queue[i];
        // A menu callback on another thread may be reserving the last free slots.
        if (ascThread.load()) { AcquireSRWLockExclusive(&ascLock); --queued; ReleaseSRWLockExclusive(&ascLock); }
        else --queued;
        nextOrb = now + 200;   // the next at the next tick (was 1.5 s); the game holds several choice orbs at once
        if (paid) runsave::PaidChanged(now, true);
    } else {
        nextOrb = now + 1200;
        if (paid && r.tries == 1) runsave::PaidChanged(now, false);
    }
}
// 一掷千金 ( ;  the 潜在能力 is a
// three-choice orb again): the 命运轮盘's gear and items as one thing. ::lottery::direct points here while the run's engine is
// 一掷千金; lottery::Tick calls it (this thread) once the wheel shows the prize. The prize lot's last row (+2) is one pick: one
// ItemTable row, nothing after it.
//   装备 (0..3): that row on the personal route, one weapon at the player's feet (as 如履薄冰's; white too)
//   潜在能力 (4..6): -1, the wheel's own three-choice orb
//   道具 (7): AwardLot on that row, given at once with the item notice
// 1 given, 0 not now (lottery retries, then gives the runes back), -1 the orb.
inline int WheelPrize(UP player, U32 role, U32 prize) noexcept {
    if (prize >= lottery_policy::PrizeCount || (prize >= 4 && prize <= 6)) return -1;
    const U32 lot = lottery_policy::Lot(prize) + 2u;
    if (prize == 7) {
        if (!AwardAbi()) { Log("RELIC_ENGINE_WHEEL_PRIZE|prize=%u|lot=%u|route=off|now=orb", prize, lot); return -1; }
        int made = -1;
        const int ran = AwardLotMade(lot, made);
        Log("RELIC_ENGINE_WHEEL_PRIZE|prize=%u|lot=%u|ran=%d|generated=%d", prize, lot, ran, made);
        return ran ? 1 : 0;      // -1 = faulted inside: the award route is off from now on; never replayed. 0 = a manager missing: later
    }
    U32 created = 0;
    const bool ok = NativeChoiceReward(player, lot, role, created);
    Log("RELIC_ENGINE_WHEEL_PRIZE|prize=%u|lot=%u|weapon=1|created=%u|complete=%u", prize, lot, created, unsigned(ok));
    return ok || created ? 1 : 0;
}
static_assert(RelicWheelGearLot(lottery_policy::Lot(0) + 2u) && RelicWheelGearLot(lottery_policy::Lot(3) + 2u) &&
              !RelicWheelGearLot(lottery_policy::Lot(4) + 2u) && !RelicWheelGearLot(lottery_policy::Lot(1)) &&
              !RelicWheelGearLot(lottery_policy::Lot(2) + 1u) && !RelicThinGearLot(lottery_policy::Lot(1) + 2u) &&
              !RelicWheelGearLot(RelicThinGearLots[0]) && !RelicOrbLot(RelicThinGearLots[0]) && RelicThinGearLots[0] != RelicYoungGearLot,
              "命运轮盘 lot rows changed");

// ---- run
inline constexpr U32 kRowCount = 6;
inline constexpr U32 kAscBonusOrbs = 20;
// All four tunes are in tenths of one percent. Add first, then pick the nearest 1% row
// (a half goes up, including +0.5% on the first orb even when 1.005 * 100 falls just below 100.5).
inline double AscFactor(T tune, U32 counted) noexcept {
    const long tenths = std::lround(V(tune) * 10.0) * static_cast<long>(counted);
    return 1.0 + ((tenths + 5) / 10) / 100.0;
}
struct Run {
    bool live{}; int e{-1}; bool started{}; int highest{}; int stacks{}; std::uint64_t stackUntil{};
    U32 youngStrong{}, youngOutpost{};   // day 1 events only, never reset by death
    U32 lastLayer[5]{~0u}; int lastLevel{-1}, lastDay{-1}, lastWallet{-1};
    U32 row[kRowCount]{};   // atk / cut / hp / soul / stamina / healing, not serialized
    int nightHeld{}; std::uint64_t nightHeldAt{}, nightCheckAt{}; U32 nightHeldKills{};   //  (HoldNight)
};
inline Run run{};
inline std::atomic<U32> orbPicks{};   // 潜在能力 picks since the last Tick (PassiveChoiceHook, LocalRewardForge.cpp)
// 如履薄冰 (game thread). The quest board's quest 6 of the relic ones (QuestSystem.h): count = the bank, stages = the two
// nights paid, fails / lost / paid for the 任务失败 and stage notices.
struct ThinRun {
    OrbReq bank[kQueue]{}; U32 n = 0;
    U32 claimed{};  // ThinOut transfers, including final-day instant rewards
    U32 nights = 0;                       // nights paid (0..2); after the second everything goes straight out
    U32 fails = 0, lost = 0, paid = 0;    // 倒地 while the quest ran; orbs lost at the last one; orbs paid at the last night
    U8 died[4]{};                         // 倒地 by day (Day() 1..3)
    U32 blue = 0;                         //  蓝球敌人 not yet paired (< kThinBluePer; not in the run save)
    std::uint64_t zeroAt = 0, flagsAt = 0;
    bool zero = false, counted = false; std::uint64_t bareAt = 0;   // in a spell of HP 0 / it was counted / HP 0, not near death, since
    bool down = false;   // near death seen in this spell of HP 0
};
inline ThinRun thin{};
inline U32 RowFor(const Range2& r, double x) noexcept {
    const int v = static_cast<int>(std::lround(x * 100.0));
    if (v == 100) return 0;
    return r.base + static_cast<U32>(std::clamp(v, r.lo, r.hi) - r.lo);
}
// the hero's equipped 核心遗物 (active vessel, socket 6)
inline Cur ReadCore(int hero) noexcept {
    Cur c{};
    if (hero < 0 || hero >= kHeroes) return c;
    const Rec* r = Find(store.equip[hero][store.active[hero] % kVessels][kCoreSlot]);
    if (!r || !r->core || !Works(*r) || r->engine < 0 || r->engine >= kEngines) return c;
    c.e = r->engine;
    for (int i = 0; i < 3; ++i) {
        const int t = r->tune[i]; if (t < 0 || t >= static_cast<int>(kTunes)) continue;
        const int step = std::clamp(tune_rank::Read(t, r->step[i], kTune[t].steps), 0, 4 * kTune[t].steps);   // 合法性 off: out of range still works, within reason
        c.has[t] = true; c.v[t] = kTune[t].lo + kTune[t].step * static_cast<float>(step);
    }
    return c;
}
// ---- 如履薄冰
// one banked orb out: the three-choice 潜在能力 orb in its own three colours  or a weapon at the player's feet in the best
// of them (PayOrb); a weapon 1 in kThinGearOf (4, was 2, ); the weapon is a cursed one
// (RelicThinGearLots, LocalRewardKinds.h)
inline constexpr int kThinGearOf = 4;
inline bool ThinOut(U8 a, U8 b, U8 c) noexcept {
    const U8 best = std::max({a, b, c});
    const bool power = rng(kThinGearOf) != 0;
    const U32 before = queued;
    if (power) Queue(a, b, c, kThinOrb); else Queue(best, best, best, kThinGear);
    if (queued > before) ++thin.claimed;  // retrying the same reward cannot add another layer
    return power;
}
inline void Bank(U8 a, U8 b, U8 c, char why, int day) noexcept {
    if (day >= 3 || thin.nights >= 2 || thin.n >= kQueue) { ThinOut(a, b, c); return; }   // the final day: at once
    thin.bank[thin.n++] = {{a, b, c}, why, 0};
    Log("RELIC_ENGINE_THIN_BANK|why=%c|colours=%u%u%u|bank=%u|day=%d", why, a, b, c, thin.n, day);
}
inline void PayNight(U32 night, const char* by) noexcept {
    U32 moved = 0, power = 0;
    for (; moved < thin.n && queued < kQueue; ++moved) { const OrbReq& r = thin.bank[moved]; power += ThinOut(r.c[0], r.c[1], r.c[2]) ? 1u : 0u; }
    const U32 left = thin.n - moved;
    for (U32 i = 0; i < left; ++i) thin.bank[i] = thin.bank[moved + i];
    thin.n = left; thin.paid = moved; thin.nights = night;
    Log("RELIC_ENGINE_THIN_PAID|night=%u|by=%s|orbs=%u|power=%u|gear=%u|left=%u|fails=%u", night, by, moved, power, moved - power, left, thin.fails);
}
inline bool FreeDown(int day) noexcept {
    return cur.has[ThinLose] && day >= 1 && day <= 3 && !thin.died[day];
}
inline U32 ThinLoss(int day) noexcept {
    return FreeDown(day) ? 0 : std::min((thin.n + 1u) / 2u, kThinCap);
}
inline void Died(int day, int level, std::uint64_t now, const char* by) noexcept {
    thin.counted = true;
    const int d = std::clamp(day, 0, 3);
    const bool waived = FreeDown(d);
    const U32 lose = thin.nights < 2 && day < 3 ? ThinLoss(d) : 0;
    if (thin.died[d] < 255) ++thin.died[d];
    if (thin.nights < 2 && day < 3 && !waived) {
        for (U32 k = 0; k < lose; ++k) { const U32 i = static_cast<U32>(rng(static_cast<int>(thin.n))); thin.bank[i] = thin.bank[--thin.n]; }
        ++thin.fails; thin.lost = lose;
    }
    Log("RELIC_ENGINE_THIN_DEATH|by=%s|day=%d|level=%d|lost=%u|bank=%u|fails=%u|zero_ms=%llu", by, day, level, lose, thin.n, thin.fails, now - thin.zeroAt);
}
inline int NightsDone() noexcept {
    abyss_flag_abi::Snapshot s{}; if (!abyss_core_flags::SnapshotNow(s)) return -1;
    return Flag(s, kNightFlag[1]) == 1 ? 2 : Flag(s, kNightFlag[0]) == 1 ? 1 : 0;
}
inline void ThinTick(UP chr, UP, int day, int level, std::uint64_t now) noexcept {
    // 倒地, one per spell of HP 0 (being raised ends the spell; the next HP 0 counts again): near death shows up, or HP 0
    // without it for 1 s (alone) / 12 s (teammates: a throw).: no level / rune rule any more (a stolen level counted).
    const int hp = Hp(chr);
    if (hp == 0) {
        if (!thin.zero) { thin.zero = true; thin.counted = false; thin.bareAt = 0; thin.down = false; }
        thin.zeroAt = now;
        bool down = false;
        const bool read = Present(chr, nullptr, 0, nullptr, &down);
        if (read && down) { thin.down = true; thin.bareAt = 0; if (!thin.counted) Died(day, level, now, "down"); }
        else if (read) { if (!thin.bareAt) thin.bareAt = now; }
        else thin.bareAt = 0;   // the list unreadable: not yet
        const bool mates = sinner_invasion::coop::party.count > 1;
        const std::uint64_t wait = mates ? kThinThrowMs : kThinDeadMs;
        if (!thin.counted && thin.bareAt && now - thin.bareAt >= wait) Died(day, level, now, mates ? "hp_long" : "hp");
    } else if (hp > 0) { thin.zero = false; thin.bareAt = 0; }
    // the night boss fell (its flag, else the next day began): the bank comes out
    if (thin.nights < 2 && now - thin.flagsAt >= 1000) {
        thin.flagsAt = now;
        const int flags = NightsDone();
        const int reach = std::max(flags, day >= 2 ? day - 1 : 0);
        for (int k = static_cast<int>(thin.nights) + 1; k <= std::min(reach, 2); ++k) PayNight(static_cast<U32>(k), flags >= k ? "flag" : "day");
    }
    if (day >= 3 && thin.n) PayNight(std::max<U32>(thin.nights, 2), "final_day");
    static constexpr U32 kGoals[2] = {1, 2};
    const U32 risk = thin.nights < 2 && day < 3 ? ThinLoss(day) : 0;   // the orbs a death would take now (was the %)
    ::quest::Relic(6, true, thin.n, thin.nights, kGoals, 2, thin.fails, thin.lost, thin.paid, risk);
}
//the night-1 双黑夜骑兵 are 31500020 (Glaive, reward group
// 6200000 = 夜晚首领) and 31501020 (Flail, no reward lot), so the Glaive's kill alone was a 夜晚首领 and paid 猎首's gold orb with one
// rider still up (the Flail's kill paid nothing; a pair whose rows both carry the group would pay twice). 夜晚首领 kills made while
// the night's boss fight is on (7501 day 1 / 7506 day 2) and its boss flag (kNightFlag) is still off now wait for that flag: one
// 夜晚首领 (one gold orb) when the whole night boss is down. Field kills, day 3 and a flag already on pay at once as before. The
// next day or kNightHoldMs without the flag pays it anyway.
inline constexpr std::uint64_t kNightHoldMs = 600000;
inline void HoldNight(int day, std::uint64_t now) noexcept {
    if (run.nightHeld && now - run.nightCheckAt >= 500) {
        run.nightCheckAt = now;
        const int done = NightsDone();
        const char* why = done >= run.nightHeld ? "flag" : day > run.nightHeld ? "next_day" : now - run.nightHeldAt >= kNightHoldMs ? "timeout" : nullptr;
        if (why) {
            strongKills.fetch_add(1); nightKills.fetch_add(1);
            Log("RELIC_ENGINE_NIGHT_PAID|night=%d|by=%s|kills=%u|after_ms=%llu", run.nightHeld, why, run.nightHeldKills, now - run.nightHeldAt);
            run.nightHeld = 0; run.nightHeldKills = 0;
        }
    }
    const U32 n = nightKills.load();
    if (!n || day < 1 || day > 2) return;
    abyss_flag_abi::Snapshot s{};
    if (!abyss_core_flags::SnapshotNow(s) || Flag(s, day == 1 ? 7501 : 7506) != 1 || Flag(s, kNightFlag[day - 1]) == 1) return;
    const U32 take = nightKills.exchange(0);
    U32 strong = strongKills.load();
    const U32 off = std::min(take, strong);
    while (!strongKills.compare_exchange_weak(strong, strong - std::min(off, strong))) {}
    if (!run.nightHeld) { run.nightHeld = day; run.nightHeldAt = now; run.nightCheckAt = now; }
    run.nightHeldKills += take;
    Log("RELIC_ENGINE_NIGHT_HOLD|night=%d|kills=%u|held=%u", day, take, run.nightHeldKills);
}
inline void Off(UP chr, const char* why) noexcept {
    on.store(false, std::memory_order_release); live.store(false, std::memory_order_release); hold = false; shopCut.store(0.f, std::memory_order_release);
    AscStart(0);
    if (farPaid) Log("RELIC_ENGINE_FAR_END|paid=%u", farPaid);
    AcquireSRWLockExclusive(&killLock); outN = distantN = heardN = 0; farPaid = 0; ReleaseSRWLockExclusive(&killLock);
    for (U32& id : run.row) { if (id && chr) Remove(chr, id, why, true); id = 0; }
    if (run.e >= 0) Log("RELIC_ENGINE_OFF|why=%s|engine=%s|highest=%d|exchanges=%u|stacks=%d|queued=%u", why, Name(run.e), run.highest, exchanges.load(), run.stacks, queued);
    if (run.e == Thin) Log("RELIC_ENGINE_THIN_END|bank=%u|nights=%u|fails=%u|died=%u,%u,%u", thin.n, thin.nights, thin.fails, thin.died[1], thin.died[2], thin.died[3]);
    run = Run{}; queued = 0; exchanges = 0; strongKills = 0; nightKills = 0; blueKills = 0; ground = Ground{}; levelSyncNext = 0; levelSyncs = 0;
    thin = ThinRun{}; ::lottery::gamble.store(-1); ::lottery::day.store(-1); ::lottery::direct.store(nullptr);
    ::quest::Relic(6, false, 0, 0, nullptr, 0);
}
// the world went live (Tick after RELIC_LIVE): read the engine, 少年得志's start
inline void Start(UP data, int hero) noexcept {
    { Shared l; cur = ReadCore(hero); }
    run = Run{}; run.e = cur.e; run.live = true; queued = 0; exchanges = 0; strongKills = 0; nightKills = 0; blueKills = 0; orbPicks = 0; ground = Ground{};
    levelSyncNext = 0; levelSyncs = 0;
    const int level = data ? Read<int>(data + kLevelOff, 0) : 0;
    run.highest = level;
    thin = ThinRun{};
    AcquireSRWLockExclusive(&killLock); outN = distantN = heardN = 0; farPaid = 0; ReleaseSRWLockExclusive(&killLock);
    live.store(true, std::memory_order_release);
    AscStart(cur.e == Ascetic ? GetCurrentThreadId() : 0);
    if (cur.e < 0) { Log("RELIC_ENGINE|none|hero=%d", hero); return; }
    char t[160] = {}; size_t o = 0;
    for (U32 i = 0; i < kTunes; ++i) if (cur.has[i]) o += static_cast<size_t>(sprintf_s(t + o, sizeof t - o, "%u=%g ", i, cur.v[i]));
    Log("RELIC_ENGINE|engine=%s|hero=%d|level=%d|tunes=%s|price_hook=%u|rune_hook=%u|level_abi=%u|use_abi=%u", Name(cur.e), hero, level, t, unsigned(priceHook.load()), unsigned(runeHook.load()), unsigned(levelAbi.load()), unsigned(useLevelAbi.load()));
    on.store(true, std::memory_order_release);
}
// native already charged levels through 7 and exactly one orb.
// Reserve that orb without touching the balance. Only a full queue refunds the orb price,
// with no rune credit event and no overwrite of concurrent balance changes.
inline bool AscBuyLocked(UP data, std::int64_t base) noexcept {
    // Use the same locked orb count and price as PriceHook.
    const U32 owned = exchanges.load() + ascPending.load();
    const auto unit = AscUnit(base, owned);
    if (unit <= 0 || unit > 999999999) return false;
    const U32 k = ascPurchases.load() + 1;
    const bool full = queued + ascPending.load() >= kQueue;
    const U32 count = full ? 0u : 1u;
    __try {
        auto* balance = reinterpret_cast<volatile LONG*>(data + ::lottery::kRuneOffset);
        for (;;) {
            const LONG paid = *balance;
            if (paid < 0) return false;
            const auto before = paid + unit;
            LONG after = paid;
            if (full) {
                after = static_cast<LONG>(std::min<std::int64_t>(before, 999999999));
                if (after != paid && InterlockedCompareExchange(balance, after, paid) != paid) continue;
            } else {
                ++ascPending;
                ascPurchases = k;
            }
            Log("RELIC_ENGINE_EXCHANGE|k=%u|unit=%lld|before=%lld|count=%u|after=%ld|exchanges=%u|truncated=%u",
                k, unit, before, count, after, exchanges.load() + ascPending.load(), unsigned(full));
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_ENGINE_EXCHANGE_EXCEPTION|k=%u", k); return false; }
}
// Only on the game thread, under ascLock. Also drain before taking a run snapshot: the save
// tick can fall between a worker's purchase and the next engine tick.
inline void AscDrainLocked() noexcept {
    const U32 count = ascPending.exchange(0);
    const U32 first = exchanges.fetch_add(count);
    const int every = static_cast<int>(V(AscNGold));
    for (U32 k = 0; k < count; ++k) {
        const U32 n = first + k + 1;
        if (cur.has[AscNGold] && every > 0 && n % static_cast<U32>(every) == 0) {
            GoldOrb('N');
            continue;
        }
        // AscGold uses whole percentages. Split only the non-gold range, in exact 1/10000 units.
        const int gold = static_cast<int>(V(AscGold));
        const int pct = 50 + 5 * static_cast<int>(std::min<U32>(n - 1, 10));
        const int purpleEnd = gold * 100 + (100 - gold) * pct;
        U8 c[3];
        for (U8& x : c) {
            const int r = rng(10000);
            x = r < gold * 100 ? 2 : r < purpleEnd ? 1 : 0;
        }
        Queue(c[0], c[1], c[2], 'A');
    }
}
// A level change alone is not proof of payment. Tick can lower the level before the dialog
// finishes, but only the purchase callback may spend runes. A failed reset only retries the reset.
inline void AscSettle(UP data) noexcept {
    if (!data || run.e != Ascetic || !run.live || ascResetting) return;
    AcquireSRWLockExclusive(&ascLock);
    const int level = Read<int>(data + kLevelOff, 0);
    // A previous worker purchase can still be pending when Tick beats the NEXT done callback.
    if (level == 8) ascTickFirst = true;
    ReleaseSRWLockExclusive(&ascLock);
    if (level < 1 || level > 99) return;
    ascResetting = true;
    if (level > 7) SetLevel(data, 7);
    ascResetting = false;
    const int after = Read<int>(data + kLevelOff, 0);
    if (after < 1 || after > 7) return;
    run.highest = 7;
    AcquireSRWLockExclusive(&ascLock);
    AscDrainLocked();
    ReleaseSRWLockExclusive(&ascLock);
}
inline void MenuBought(UP self) noexcept {
    const DWORD owner = ascThread.load();
    if (!owner || !on.load(std::memory_order_acquire) || !self) return;
    __try {
        const UP dlg = Read<UP>(self + 8); if (!dlg) return;
        const auto* held = reinterpret_cast<const int*>(dlg + kMenuHeld);
        auto* bought = reinterpret_cast<int*>(dlg + kMenuBought);
        const int was = held[0], got = bought[0];
        if (was < 1 || was > 7 || got != 8) return;
        const UP data = PlayerData();
        if (!data) return;
        const bool same = GetCurrentThreadId() == owner;
        const auto base = origPrice(8);
        AcquireSRWLockExclusive(&ascLock);
        const int level = Read<int>(data + kLevelOff, 0);
        const bool active = ascThread.load() == owner && on.load();
        const bool reserve = active && (level == got || (level == 7 && ascTickFirst)) && AscBuyLocked(data, base);
        if (active) ascTickFirst = false;
        ReleaseSRWLockExclusive(&ascLock);
        if (!active) return;
        if (was == 7) memcpy(bought, held, kMenuStatus);
        else bought[0] = 7; // crossing the cap: the held block is still below 7
        if (same && reserve) AscSettle(data);
        if (menuLogs.fetch_add(1, std::memory_order_relaxed) < 200)
            Log("RELIC_ENGINE_MENU_BUY|held=%d|bought=%d|level=%d|same_thread=%u|reserved=%u|price_count=%u|menu_cost=%d",
                was, got, level, unsigned(same), unsigned(reserve), ascPurchases.load(), Read<int>(dlg + kMenuCost, -1));
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_ENGINE_MENU_BUY_EXCEPTION"); }
}
inline void __fastcall LevelDoneHook(void* self) noexcept {
    MenuBought(reinterpret_cast<UP>(self));
    origLevelDone(self);
}
inline void Tick(UP chr, UP data, int day, std::uint64_t now) noexcept {
    if (run.live && data && levelSyncNext && now >= levelSyncNext) {
        const bool sent = SendLevel(); levelSyncNext = now + LevelSyncEveryMs;
        if (++levelSyncs <= 3) Log("RELIC_LEVEL_SYNC|again=%u|level=%d|sent=%u", levelSyncs, Read<int>(data + kLevelOff, 0), unsigned(sent));
    }
    //  潜在能力 等级降低时，提升攻击力 (RelicBuffs.inc LevelDown) compares the level with run.highest with no 核心遗物 on too.
    // The engines below raise it themselves (苦行 past 7 = an exchange, never a new highest); Core's own caps lower it with the level
    // (RelicLevels.inc); RunSave keeps it over a rejoin.
    if (run.live && run.e < 0 && data) { const int lv = Read<int>(data + kLevelOff, 0); if (lv > run.highest && lv <= 99) run.highest = lv; }
    if (!run.live || run.e < 0 || !data) { orbPicks = 0; return; }
    if (const U32 picks = orbPicks.exchange(0); picks && cur.has[LateOrbRunes]) {
        AddRunes(data, static_cast<int>(V(LateOrbRunes)) * static_cast<int>(picks));
        Log("RELIC_ENGINE_ORB_RUNES|picks=%u|each=%g", picks, V(LateOrbRunes));
    }
    const int level = Read<int>(data + kLevelOff, 0);
    if (run.e == Hunt || run.e == Thin || run.e == Young) MatchFar(data, now);
    // 少年得志: start at Lv5 (+1) with a gold orb and a special blue weapon orb; one more gold orb at the first Lv10, once (not before a run this game comes back
    // into is known); both wait in the queue until the sortie drop has landed (Landed)
    if (run.e == Young && !run.started && !hold.load()) {
        run.started = true;
        const int want = 5 + (cur.has[YoungLevel] ? static_cast<int>(V(YoungLevel)) : 0);
        const bool set = level < want && SetLevel(data, want);
        GoldOrb('Y');
        Queue(1, 1, 1, kYoungGear);
        run.highest = Read<int>(data + kLevelOff, level);
        Log("RELIC_ENGINE_YOUNG_START|level=%d->%d|set=%u", level, run.highest, unsigned(set));
        return;
    }
    if (run.e == Ascetic && (level > 7 || ascPending.load())) {
        AscSettle(data);
    } else if (level > run.highest) {   // new levels
        for (int l = run.highest + 1; l <= level; ++l) {
            if (run.e == Late && l >= 2 && l <= 15) LevelOrb(l);
            if (run.e == Peak && (l == 18 || l == 22 || l == 26 || l == 30)) PurpleOrb(0.f, 'P');
            //  少年得志 固有: the first Lv10 of the run; death
            // never lowers run.highest and the cap (RelicLevels.inc) only takes it back to 10, so once a run (RunSave keeps it)
            if (run.e == Young && l == Cap(Young)) GoldOrb('C');
            if (run.e == Thin && l >= 2 && l <= 15) Bank(Colour(3, 1), Colour(3, 1), Colour(3, 1), 'L', day);   // 永夜's level-up odds
        }
        run.highest = level;
    }
    if (run.e == Thin) {   // 如履薄冰: 强敌 (the night boss too) bank a purple orb each
        for (U32 n = strongKills.exchange(0); n; --n) Bank(1, 1, 1, 'S', day);
        if (const U32 b = blueKills.exchange(0)) {   // every kThinBluePer 蓝球敌人 bank one, the same purple orb
            thin.blue += b;
            Log("RELIC_ENGINE_THIN_BLUE|kills=%u|pending=%u|per=%u", b, thin.blue, kThinBluePer);
            for (; thin.blue >= kThinBluePer; thin.blue -= kThinBluePer) Bank(1, 1, 1, 'b', day);
        }
        nightKills = 0;
        ThinTick(chr, data, day, level, now);
    }
    // 猎首: kills the rune hook saw
    // Young enrolls only day-one events at the source (including far-kill matches).
    // A night held until the day flag flips still belongs to the first night.
    if (run.e == Hunt || run.e == Young) HoldNight(day, now);
    for (U32 n = strongKills.exchange(0), night = nightKills.exchange(0); n; --n) {
        if (run.e == Young) { run.youngStrong += n; break; }
        if (night) { --night; GoldOrb('B'); } else PurpleOrb(V(HuntOrbGold), 'S');
        if (cur.has[HuntExtraOrb] && rng(10000) < V(HuntExtraOrb) * 100) PurpleOrb(V(HuntOrbGold), 'X');
        if (cur.has[HuntStack]) { run.stacks = std::min(3, run.stacks + 1); run.stackUntil = now + 240000; Log("RELIC_ENGINE_STACK|stacks=%d", run.stacks); }
    }
    if (run.stacks && (now >= run.stackUntil || Hp(chr) == 0)) { run.stacks = 0; Log("RELIC_ENGINE_STACK|stacks=0"); }
    // the combined multipliers
    const bool day1 = day == 1;
    double atk = 1, cut = 1, hp = 1, soul = 1, stamina = 1, heal = 1;
    const int lv = std::clamp(run.highest - 15, 0, 15);
    const int wallet = run.e == Young || run.e == Gamble ? Read<int>(data + 0x6C, -1) : -1;
    const U32 held = level >= Cap(Young) && wallet >= 0 ? static_cast<U32>(wallet / 100000) : 0u;
    const U32 spins = run.e == Gamble ? ::lottery::runSpins.load(std::memory_order_relaxed) : 0u;
    // One decimal percent per layer. Round only after multiplying independent sources.
    auto bonus = [](T tune, U32 count) { return 1.0 + std::round(V(tune) * 10.0) * count / 1000.0; };
    switch (run.e) {
    case Late: soul *= .55 * (1 + V(LateRunes) / 100.0); break;
    case Hunt: if (run.stacks) atk *= 1 + run.stacks * V(HuntStack) / 100.0; break;
    case Peak:
        if (day1) { atk *= .85; cut *= 1.15; }
        atk *= bonus(PeakAtkLv, static_cast<U32>(lv));
        hp *= bonus(PeakHpLv, static_cast<U32>(lv));
        heal *= bonus(PeakHealLv, static_cast<U32>(lv));
        soul *= 1 + V(PeakRunes) / 100.0; break;
    case Young:
        if (day1) soul *= 1 + V(YoungDayRunes) / 100.0;
        atk *= bonus(YoungDayAtk, run.youngStrong) * bonus(YoungHeldAtk, held);
        hp *= bonus(YoungDayHp, run.youngStrong);
        stamina *= bonus(YoungDayStamina, run.youngOutpost);
        if (level >= 10) { atk *= kYoungCapAtk * (1 + V(YoungCapAtk) / 100.0); cut *= kYoungCapCut * (1 - V(YoungCapCut) / 100.0); }
        break;
    case Ascetic: {
        // AscSettle drains paid orbs into exchanges. Prices and color rolls keep the full count.
        const U32 counted = std::min(exchanges.load(), kAscBonusOrbs);
        atk = AscFactor(AscAtk, counted);
        hp = AscFactor(AscHp, counted);
        stamina = AscFactor(AscStamina, counted);
        heal = AscFactor(AscHeal, counted);
        soul *= 1 + V(AscRunes) / 100.0;
        if (!runsave::AscSpent()) soul *= 1 + V(AscEarlyRunes) / 100.0;   // v72: until this run has earned 100,000 runes
        break;
    }
    case Thin: {
        hp *= bonus(ThinClaimHp, thin.claimed);
        atk *= bonus(ThinBankAtk, thin.n);
        const int d = std::clamp(day, 0, 3);
        if (!thin.died[d]) { atk *= 1 + V(ThinDayAtk) / 100.0; cut *= 1 - V(ThinDayCut) / 100.0; }
        if (cur.has[ThinLowCut]) {
            const UP h = Read<UP>(Read<UP>(chr + 0x1B8));
            const int hpNow = h ? Read<int>(h + 0x140, -1) : -1, hpMax = h ? Read<int>(h + 0x144, -1) : -1;
            if (hpNow > 0 && hpMax > 0 && static_cast<float>(hpNow) < kThinLowHp * static_cast<float>(hpMax)) cut *= 1 - V(ThinLowCut) / 100.0;
        }
        break;
    }
    case Gamble:
        atk *= bonus(GambleSpinAtk, spins);
        hp *= bonus(GambleSpinHp, spins);
        if (wallet >= 0 && wallet < 30000) {
            atk *= 1 + V(GambleLow) / 100.0;
            cut *= 1 - V(GambleLow) / 100.0;
        }
        soul *= kGambleRunes * (1 + V(GambleRunes) / 100.0);
        break;
    }
    {   // 一掷千金: what the in-run shops ask (ShopPriceHook)
        const float want = run.e == Gamble ? V(GambleShop) : 0.f;
        if (want != shopCut.load(std::memory_order_relaxed)) { shopCut.store(want, std::memory_order_release); Log("RELIC_ENGINE_SHOP|cut=%g|level=%d", want, level); }
    }
    if (run.e == Gamble) {   // the wheel: its own slow rise (lottery::GamblePrice) less the shop 调律, the day's first spin free (调律)
        const int off = static_cast<int>(std::lround(V(GambleShop)));
        const int free = cur.has[GambleFree] ? std::max(day, 0) : -1;
        if (off != ::lottery::gamble.load() || free != ::lottery::day.load()) {
            ::lottery::gamble.store(off); ::lottery::day.store(free);
            Log("RELIC_ENGINE_WHEEL|cut=%d|price=%u|step=%u|free_day=%d|spins=%u", off, ::lottery::GamblePrice(0, off),
                ::lottery::GamblePrice(1, off) - ::lottery::GamblePrice(0, off), free, ::lottery::runSpins.load());
        }
        if (::lottery::direct.load() != &WheelPrize) { ::lottery::direct.store(&WheelPrize, std::memory_order_release); Log("RELIC_ENGINE_WHEEL_DIRECT|on=1"); }
    }
    const bool tuned = run.e == Peak || run.e == Young || run.e == Thin || run.e == Gamble;
    const double factors[kRowCount] = {atk, cut, hp, soul, stamina, heal};
    // Half-percent ties (including 1.005) go up. Preserve the old path for untouched engines.
    auto row = [tuned](const Range2& a, const Range2* b, double x) -> U32 {
        if (tuned) x = std::floor(x * 100.0 + .500000001) / 100.0;
        if (b && x > a.hi / 100.0 && (tuned || std::lround(x * 100.0) > a.hi)) return RowFor(*b, std::min(x, b->hi / 100.0));
        return RowFor(a, x);
    };
    const U32 want[kRowCount] = {row(kEngAtk, &kEngAtk2, atk), row(kEngCut, nullptr, cut),
        hp < .995 ? RowFor(kEngHp0, hp) : row(kEngHp, &kEngHp2, hp), row(kEngSoul, nullptr, soul),
        row(kEngStamina, &kEngStamina2, stamina), row(kEngHeal, &kEngHeal2, heal)};
    static constexpr const char* names[kRowCount] = {"atk", "cut", "hp", "soul", "stamina", "heal"};
    const U32 layers[] = {run.youngStrong, run.youngOutpost, thin.claimed, thin.n, spins};
    const int walletBand = run.e == Young ? static_cast<int>(held) : (wallet >= 0 && wallet < 30000 ? 1 : 0);
    if (tuned && (level != run.lastLevel || day != run.lastDay || walletBand != run.lastWallet || memcmp(run.lastLayer, layers, sizeof layers))) {
        memcpy(run.lastLayer, layers, sizeof layers); run.lastLevel = level; run.lastDay = day; run.lastWallet = walletBand;
        Log("RELIC_ENGINE_LAYERS|e=%d|day=%d|level=%d|peak=%d|strong=%u|outpost=%u|wallet=%d|held=%u|claimed=%u|bank=%u|spins=%u|rows=%u,%u,%u,%u,%u,%u|factors=%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",
            run.e, day, level, lv, run.youngStrong, run.youngOutpost, wallet, held, thin.claimed, thin.n, spins,
            want[0], want[1], want[2], want[3], want[4], want[5], atk, cut, hp, soul, stamina, heal);
        const int hi[kRowCount] = {kEngAtk2.hi, kEngCut.hi, kEngHp2.hi, kEngSoul.hi, kEngStamina2.hi, kEngHeal2.hi};
        for (U32 i = 0; i < kRowCount; ++i) if (factors[i] * 100.0 + 1e-9 >= hi[i] + .5)
            Log("RELIC_ENGINE_CLAMP|name=%s|x=%.6f|limit=%d|row=%u", names[i], factors[i], hi[i], want[i]);
    }
    U8 have[kRowCount]{}; (void)Present(chr, want, kRowCount, have, nullptr);
    for (U32 i = 0; i < kRowCount; ++i) {
        const U32 old = run.row[i];
        const bool again = old == want[i] && old && !have[i];   // death / revive took it
        if (old == want[i] && !again) continue;
        if (old && !again) Remove(chr, old, "engine_swap", true);
        if (want[i]) Apply(chr, want[i], again ? "engine_again" : "engine", true);
        Log("RELIC_ENGINE_ROW|kind=%u|%u->%u|x=%.3f|name=%s|again=%u", i, old, want[i], factors[i], names[i], unsigned(again));
        run.row[i] = want[i];
    }
    if (Landed(chr, now) && (run.e != Thin || Live(chr))) PayOrb(chr, now);   // 如履薄冰's night pay waits for a dead player's return
}
// Prepare: the two entry hooks (each guarded alone; a miss only turns its own part off) and the level ABI
inline void Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    levelAbi = ExactGuard(SetLevelRva, SetLevelBytes, sizeof SetLevelBytes) && ExactGuard(RefreshARva, RefreshABytes, sizeof RefreshABytes) &&
               ExactGuard(RefreshBRva, RefreshBBytes, sizeof RefreshBBytes);
    useLevelAbi = levelAbi.load() && ExactGuard(UseLevelRva, UseLevelBytes, sizeof UseLevelBytes);
    syncAbi = levelAbi.load() && ExactGuard(SendLevelRva, SendLevelBytes, sizeof SendLevelBytes) && ExactGuard(SendLevelSubRva, SendLevelSub, sizeof SendLevelSub) &&
              ExactGuard(SendLevelTypeRva, SendLevelType, sizeof SendLevelType) && ExactGuard(LockCtorRva, LockCtorBytes, sizeof LockCtorBytes) &&
              ExactGuard(LockDtorRva, LockDtorBytes, sizeof LockDtorBytes) && ExactGuard(SendLevelUseRva, SendLevelUse, sizeof SendLevelUse);
    posAbi = ExactGuard(fate_native_abi::positionRva, fate_native_abi::positionBytes.data(), fate_native_abi::positionBytes.size());
    bool clean = true; for (UP i = PriceTramp; i < NearEnd; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("RELIC_ENGINE_PREPARE|near_page_used|hooks=0"); return; }
    if (ExactGuard(PriceRva, PriceBytes, sizeof PriceBytes)) {
        Code t; t.b.assign(PriceBytes, PriceBytes + sizeof PriceBytes); t.absolute(imageBase + PriceRva + sizeof PriceBytes);
        Code r; r.absolute(reinterpret_cast<UP>(&PriceHook));
        if (t.b.size() <= PriceRelay - PriceTramp && r.b.size() <= RuneTramp - PriceRelay) {
            memcpy(memory + PriceTramp, t.b.data(), t.b.size()); memcpy(memory + PriceRelay, r.b.data(), r.b.size());
            origPrice = reinterpret_cast<PriceFn>(start + PriceTramp);
            auto p = JumpPatch(imageBase + PriceRva, PriceBytes, sizeof PriceBytes, start + PriceRelay);
            if (p.address) { patches.push_back(p); priceHook = true; }
        }
    }
    if (ExactGuard(RuneRva, RuneBytes, sizeof RuneBytes)) {
        Code t; t.b.assign(RuneBytes, RuneBytes + sizeof RuneBytes); t.absolute(imageBase + RuneRva + sizeof RuneBytes);
        Code r; r.absolute(reinterpret_cast<UP>(&RuneHook));
        if (t.b.size() <= RuneRelay - RuneTramp && r.b.size() <= NearEnd - RuneRelay) {
            memcpy(memory + RuneTramp, t.b.data(), t.b.size()); memcpy(memory + RuneRelay, r.b.data(), r.b.size());
            origRune = reinterpret_cast<RuneFn>(start + RuneTramp);
            auto p = JumpPatch(imageBase + RuneRva, RuneBytes, sizeof RuneBytes, start + RuneRelay);
            if (p.address) { patches.push_back(p); runeHook = true; }
        }
    }
    bool shopClean = true; for (UP i = ShopTramp; i < ShopEnd; ++i) shopClean &= memory[i] == 0;
    if (shopClean && ExactGuard(ShopRva, ShopBytes, sizeof ShopBytes) && ExactGuard(ShopRva + sizeof ShopBytes, ShopNext, sizeof ShopNext)) {
        Code t; t.b.assign(ShopBytes, ShopBytes + sizeof ShopBytes); t.absolute(imageBase + ShopRva + sizeof ShopBytes);
        Code r; r.absolute(reinterpret_cast<UP>(&ShopPriceHook));
        if (t.b.size() <= ShopRelay - ShopTramp && r.b.size() <= ShopEnd - ShopRelay) {
            memcpy(memory + ShopTramp, t.b.data(), t.b.size()); memcpy(memory + ShopRelay, r.b.data(), r.b.size());
            origShopPrice = reinterpret_cast<ShopPriceFn>(start + ShopTramp);
            auto p = JumpPatch(imageBase + ShopRva, ShopBytes, sizeof ShopBytes, start + ShopRelay);
            if (p.address) { patches.push_back(p); shopHook = true; }
        }
    }
    bool doneClean = true; for (UP i = LevelDoneTramp; i < LevelDoneEnd; ++i) doneClean &= memory[i] == 0;
    if (doneClean && priceHook.load() && levelAbi.load() && ExactGuard(LevelDoneRva, LevelDoneBytes, sizeof LevelDoneBytes) && ExactGuard(LevelCopyRva, LevelCopyBytes, sizeof LevelCopyBytes)) {
        Code t; t.b.assign(LevelDoneBytes, LevelDoneBytes + sizeof LevelDoneBytes); t.absolute(imageBase + LevelDoneRva + sizeof LevelDoneBytes);
        Code r; r.absolute(reinterpret_cast<UP>(&LevelDoneHook));
        if (t.b.size() <= LevelDoneRelay - LevelDoneTramp && r.b.size() <= LevelDoneEnd - LevelDoneRelay) {
            memcpy(memory + LevelDoneTramp, t.b.data(), t.b.size()); memcpy(memory + LevelDoneRelay, r.b.data(), r.b.size());
            origLevelDone = reinterpret_cast<LevelDoneFn>(start + LevelDoneTramp);
            auto p = JumpPatch(imageBase + LevelDoneRva, LevelDoneBytes, sizeof LevelDoneBytes, start + LevelDoneRelay);
            if (p.address) { patches.push_back(p); levelDoneHook = true; }
        }
    }
    Log("RELIC_ENGINE_PREPARE|price=%u|runes=%u|level=%u|pos=%u|level_sync=%u|shop=%u|level_menu=%u", unsigned(priceHook.load()), unsigned(runeHook.load()), unsigned(levelAbi.load()), unsigned(posAbi), unsigned(syncAbi.load()), unsigned(shopHook.load()), unsigned(levelDoneHook.load()));
}
} // namespace eng
