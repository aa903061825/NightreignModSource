// Core relic effects for executable 9545e873.
// Included inside namespace relic_sys, after the store and Apply / Remove / Has.
//   multipliers: every engine source of a kind (初始日, 等级上限, 猎首 stacks, per level / per orb, the engine's own)
//                 multiplied into one number; the matching combined row (kEngAtk / kEngCut / kEngHp / kEngSoul, 1 % steps)
//                 stays on while the run lives (250 ms, swapped when the number moves)
//   orbs        : own three-choice orbs on the personal route (NativeChoiceReward), one ItemLotParam_enemy tuple per colour
//                 combination (kOrbLot + (c0*9 + c1*3 + c2)*10), one every 1.5 s
//   level price : 0x1406C7CD0(target) hooked: caps (苦行 7 / 少年得志 10 / 登峰造极 30) answer 999,999,999; 苦行 at its cap
//                 buys ONE orb per confirmation at 8.
//                 Lv8 + 1,000 per orb already paid for, including pending orbs, less the 调律 and rounded per orb.
//                 登峰造极 16+ = the Lv15 price less its 调律
//   enemy runes : 0x140668380(player, base, deadActor, bossFlag) hooked: 猎首 multiplies the base (normal x0.4, 强敌 x1.6 since
//                →; its 调律 multiplies on top) and
//                 counts 强敌 kills: the dead NpcParam's reward lots in the purple-orb reward groups (strong-enemy-drop-evidence)
//   far kills   : a death outside the loaded area reaches the hook without the actor (x0.4 so far). The machine that had the
//                 actor tells the room what it was (RelicPeers.inc 击杀: kind + rune base); a far kill with the same base
// within 10 s is paid up to the 强敌 rate and counted (猎首)
//   level       : 0x140209E20 set level (+ the game's own 0x14020E170 / 0x14020DCD0 refresh after it, as 0x140601355 does); a raise
//                 also runs 0x140209EF0 (the weapon use level +0x10C, as the game's level-ups do; 少年得志 Lv5 had use level 1)
// 如履薄冰: a quest on the board: each new level and each 强敌 kill banks an orb (levels 96/3/1 like
//                 永夜's level-up, 强敌 purple); the bank is paid when the night boss falls (flags 7502 / 7507, or the next day),
//                 the final day pays at once. A 倒地 fails the quest and loses 50 % of the bank, rounded up, at most 3
//                 (调律: 33 %, at most 2; 倒地 counts, was only a death; 66 % / at most 5 (调律 3) until night,
//血量上限 x0.80 (gone, back).
//                 Paid out (night):
//                 each banked orb is one thing, half the time a 潜在能力 given at once, else a weapon at the player's feet,
//                 in the best of the orb's three colours (ThinPower / PayOrb).
//                倒地, one per spell of HP 0: the near-death state (stateInfo 2099, 濒死; HP reads
//                 0 there too) shows up, or HP 0 without it for 1 s (alone there is no near death) / 12 s with teammates (a
//                 throw takes HP to 0 before near death goes on). The old fallback, the level dropping (or at Lv1 the runes
//                 going to 0) within 60 s of HP 0, is gone: a level stolen after being raised counted as a death (
//and near death now counts on its own.
// 一掷千金 : the level price x2 (less its 调律), every merchant lists the 命运轮盘 ticket (RelicShop.inc), the paid
//                 spins rise 3,333 each from 33,333, no cap (was one flat 33,333; lottery::gamble, less the shop
//                 调律), the day's first spin free (调律), 攻击力 per spin (added, no cap; was multiplied);
//                 the prize comes as one thing, no three-choice orb (WheelPrize)
namespace eng {
enum E : int { Late = 0, Hunt, Peak, Young, Ascetic, Thin, Gamble };   // appended, saves store the number
inline constexpr int kEngines = kCoreEngines;
enum T : int { LateRunes = 0, LatePurple, LateGold, LateLv15Gold, LateOrbRunes, LateNPurple,
               HuntNormalRunes, HuntStrongRunes, HuntOrbGold, HuntExtraOrb, HuntStack,
               PeakPrice, PeakAtkLv, PeakHpLv, PeakOrbGold, PeakRunes,
               YoungLevel, YoungDayAtk, YoungDayCut, YoungDayRunes, YoungCapAtk, YoungCapCut,
               AscPrice, AscGold, AscNGold, AscHp, AscAtk, AscRunes,
               YoungDayHp, YoungCapShop, AscCut, AscPreRunes,     // appended, the stored numbers above stay
               ThinLose, ThinDayAtk, ThinDayCut, ThinLowCut, ThinFinal,              // 如履薄冰
               GambleShop, GambleLevel, GambleSpinAtk, GambleFree, GambleRunes };    // 一掷千金
static_assert(kTunes == 42, "调律 order changed: update eng::T");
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
//  少年得志 固有: at Lv10, x the cap 调律 on top
inline constexpr double kYoungCapAtk = 1.15, kYoungCapCut = .90;
inline constexpr float kThinHp = .80f, kThinLowHp = .40f, kThinLose = 50.f, kThinLoseTuned = 33.f;   //  night: was 66 % (调律 the same %)
inline constexpr float kHuntStrong = 1.6f;   // 猎首: 强敌 runes x1.6 (x2), the 调律 on top
inline constexpr U32 kThinCap = 3;   //  5 (调律 3); 3 / 2, back to 5 / 3, then 3 / 2 with 50 % / 33 %
inline constexpr std::uint64_t kThinDeadMs = 1000;   // HP 0 this long, not near death = dead
//  a throw takes HP to 0 and the game only puts the near-death state on when the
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
    return std::llround((static_cast<double>(base) + 1000.0 * owned) * (100.0 - V(AscPrice)) / 100.0);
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
    else if (e == Gamble && base > 0) p = std::llround(static_cast<double>(base) * 2.0 * (1.0 - V(GambleLevel) / 100.0));   // x2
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
// 0 normal, 1 强敌, 2 夜晚首领 (the dead enemy's NpcParam reward lots), 3 强敌 runes only (group or floor flag pays)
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
        const int add = cur.e == Hunt ? static_cast<int>(std::lround(base * (is - was))) : 0;   // 如履薄冰: the count only
        AddRunesFar(data, add);
        if (kind != 3) { strongKills.fetch_add(1); if (kind == 2) nightKills.fetch_add(1); }   // 群体首领: the group's flag counts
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
        if (e == Hunt || e == Thin) {   // 如履薄冰 banks an orb per 强敌 the same way 猎首 counts them
            if (kind == 1 || kind == 2) { strongKills.fetch_add(1); if (kind == 2) nightKills.fetch_add(1); }
            else if (!dead) { AcquireSRWLockExclusive(&killLock); Note(distant, distantN, 24, KillNote{base, 0, 0, 0, 0, now, 0}); ReleaseSRWLockExclusive(&killLock); }
        }
        if (e == Hunt) {
            const float k = kind ? kHuntStrong * (1.f + V(HuntStrongRunes) / 100.f) : .4f * (1.f + V(HuntNormalRunes) / 100.f);
            if (runeLogs.fetch_add(1) < 200 || kind) Log("RELIC_ENGINE_RUNES|kind=%d|loaded=%u|boss=%u|base=%.0f|x%.3f", kind, unsigned(dead != nullptr), unsigned(boss), base, k);
            base *= k;
        } else if (e == Thin && kind) Log("RELIC_ENGINE_THIN_KILL|kind=%d|loaded=%u|base=%.0f", kind, unsigned(dead != nullptr), base);
    }
    return origRune(player, base, dead, boss);
}
// a 群体首领's clear flag went on here (outpost::Tick; the flag is network-synced, so every machine counts its own): one 强敌, or
// 夜晚首领 for the night groups, as if the rune hook had seen it
inline void GroupDone(int flag, int inst, bool night) noexcept {
    const int e = live.load(std::memory_order_acquire) && on.load(std::memory_order_acquire) ? cur.e : -1;
    if (e == Hunt || e == Thin) { strongKills.fetch_add(1); if (night) nightKills.fetch_add(1); }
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
    __try {
        Fn<void(__fastcall*)(UP, int)>(SetLevelRva)(data, level);
        if (use) Fn<void(__fastcall*)(UP)>(UseLevelRva)(data);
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
// 如履薄冰's pay (night): a queued 'p' is a 潜在能力 given at once, a 'g' a weapon at the player's feet, colour c[0].
// 潜在能力: 0x581800 is the game's AwardItemLot (EMEVD 0x58E338 and the talk script's give both reach it through the thunk
// 0x5769A0 as (item manager, lot, false, 2)). It rolls the lot for the local player -- the generation call 0x5818A5 is one of
// Core's local eligibility sites (RewardEligibility.h), so owned once-only abilities and unopened offers stay out -- and gives
// each item through 0x57CA60, the route a picked choice takes: acquisition 0x57A0F0 resolves the personal tier (0x57A181) and
// puts the ability on (0x57A222 -> 0x3C7FD0), with the item notice. The lot is the last row of the orb tuple (0, 0, c)
// (kOrbLot + c*10 + 2: one ItemTable row 4200100 / 4200200 / 4200600 with nothing after it), so one ability.
// Weapons: RelicThinGearLots (LocalRewardKinds.h) on the personal route, one native pickup like the Abyss single lots.
inline constexpr char kThinPower = 'p', kThinGear = 'g';
inline constexpr char kYoungGear = 'y';   // 少年得志's special blue weapon orb (RelicYoungGearLot, three picks), paid once landed
inline constexpr U32 ThinPowerLot(U8 c) noexcept { return kOrbLot + std::min<U32>(c, 2) * 10u + 2u; }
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
enum class Paid { Done, Next, Later };
// Nothing generated (nothing in the pool the player may take) makes it a weapon; no award route makes it a three-choice orb.
inline Paid ThinPower(OrbReq& r) noexcept {
    const U32 lot = ThinPowerLot(r.c[0]);
    if (!AwardAbi()) { r.why = 'T'; Log("RELIC_ENGINE_THIN_POWER|lot=%u|route=off|now=orb", lot); return Paid::Next; }
    ::reward_eligibility::watchLot = lot; ::reward_eligibility::watchCount = ~0u;
    const int ran = AwardLot(lot);
    const U32 made = ::reward_eligibility::watchCount; ::reward_eligibility::watchLot = 0;
    Log("RELIC_ENGINE_THIN_POWER|lot=%u|ran=%d|generated=%d|try=%u", lot, ran, made == ~0u ? -1 : static_cast<int>(made), unsigned(r.tries));
    if (ran < 0) return Paid::Done;
    if (ran == 0) { if (++r.tries >= 5) { r.why = 'T'; r.tries = 0; return Paid::Next; } return Paid::Later; }
    if (made == 0) { r.why = kThinGear; r.tries = 0; return Paid::Next; }
    return Paid::Done;
}
inline void PayOrb(UP, std::uint64_t now) noexcept {
    if (!queued || now < nextOrb) return;
    OrbReq& r = queue[0];
    Paid paid;
    if (r.why == kThinPower) paid = ThinPower(r);
    else {
        const bool gear = r.why == kThinGear;
        const U32 lot = r.why == kYoungGear ? RelicYoungGearLot
                      : gear ? RelicThinGearLots[std::min<U8>(r.c[0], 2)] : kOrbLot + static_cast<U32>(r.c[0] * 9 + r.c[1] * 3 + r.c[2]) * 10u;
        const UP player = LocalPlayer(); const U32 role = LocalSlot(LocalData());
        U32 created = 0; bool ok = false;
        if (player && role) ok = NativeChoiceReward(player, lot, role, created);
        Log("RELIC_ENGINE_ORB|why=%c|lot=%u|created=%u|complete=%u|try=%u", r.why, lot, created, unsigned(ok), unsigned(r.tries));
        paid = ok || created || ++r.tries >= 5 ? Paid::Done : Paid::Later;
    }
    if (paid == Paid::Done) {
        for (U32 i = 1; i < queued; ++i) queue[i - 1] = queue[i];
        // A menu callback on another thread may be reserving the last free slots.
        if (ascThread.load()) { AcquireSRWLockExclusive(&ascLock); --queued; ReleaseSRWLockExclusive(&ascLock); }
        else --queued;
        nextOrb = now + 200;   // the next at the next tick (was 1.5 s); the game holds several choice orbs at once
    } else nextOrb = now + (paid == Paid::Next ? 200 : 1200);
}
// 一掷千金: the 命运轮盘's prize as one
// thing, no three-choice orb. ::lottery::direct points here while the run's engine is 一掷千金; lottery::Tick calls it (this
// thread) once the wheel shows the prize. The prize lot's last row (+2) is one pick: one ItemTable row, nothing after it.
//   装备 (0..3): that row on the personal route, one weapon at the player's feet (as 如履薄冰's; white too)
//   潜在能力 (4..6) / 道具 (7): AwardLot on that row, given at once with the item notice (as ThinPower); a 潜在能力 with nothing
//   left to take is the weapon of its colour (blue / purple / gold)
// 1 given, 0 not now (lottery retries, then gives the runes back), -1 no award route: the orb as before.
inline int WheelPrize(UP player, U32 role, U32 prize) noexcept {
    if (prize >= lottery_policy::PrizeCount) return -1;
    U32 gear = prize;
    if (prize >= 4) {
        const U32 lot = lottery_policy::Lot(prize) + 2u;
        if (!AwardAbi()) { Log("RELIC_ENGINE_WHEEL_PRIZE|prize=%u|lot=%u|route=off|now=orb", prize, lot); return -1; }
        ::reward_eligibility::watchLot = lot; ::reward_eligibility::watchCount = ~0u;
        const int ran = AwardLot(lot);
        const U32 made = ::reward_eligibility::watchCount; ::reward_eligibility::watchLot = 0;
        Log("RELIC_ENGINE_WHEEL_PRIZE|prize=%u|lot=%u|ran=%d|generated=%d", prize, lot, ran, made == ~0u ? -1 : static_cast<int>(made));
        if (ran < 0) return 1;   // faulted inside: the award route is off from now on; never replayed
        if (ran == 0) return 0;  // a manager missing: later
        if (prize == 7 || made != 0) return 1;
        gear = prize - 3;        // nothing left to take: the weapon of its colour
    }
    const U32 lot = lottery_policy::Lot(gear) + 2u;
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
struct Run {
    bool live{}; int e{-1}; bool started{}; int highest{}; int stacks{}; std::uint64_t stackUntil{};
    U32 row[4]{};   // atk / cut / hp / soul rows on the player
    int nightHeld{}; std::uint64_t nightHeldAt{}, nightCheckAt{}; U32 nightHeldKills{};   //  (HoldNight)
};
inline Run run{};
inline std::atomic<U32> orbPicks{};   // 潜在能力 picks since the last Tick (PassiveChoiceHook, LocalRewardForge.cpp)
// 如履薄冰 (game thread). The quest board's quest 6 of the relic ones (QuestSystem.h): count = the bank, stages = the two
// nights paid, fails / lost / paid for the 任务失败 and stage notices.
struct ThinRun {
    OrbReq bank[kQueue]{}; U32 n = 0;
    U32 nights = 0;                       // nights paid (0..2); after the second everything goes straight out
    U32 fails = 0, lost = 0, paid = 0;    // 倒地 while the quest ran; orbs lost at the last one; orbs paid at the last night
    U8 died[4]{};                         // 倒地 by day (Day() 1..3)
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
        const int step = std::clamp<int>(r->step[i], 0, 4 * kTune[t].steps);   // 合法性 off: out of range still works, within reason
        c.has[t] = true; c.v[t] = kTune[t].lo + kTune[t].step * static_cast<float>(step);
    }
    return c;
}
// ---- 如履薄冰
// one banked orb out (night): a 潜在能力 given at once or a weapon at the player's feet, in the best of its three
// colours (PayOrb); a weapon 1 in kThinGearOf (4, was 2); the weapon is a cursed one
// (RelicThinGearLots, LocalRewardKinds.h)
inline constexpr int kThinGearOf = 4;
inline bool ThinOut(U8 a, U8 b, U8 c) noexcept {
    const U8 best = std::max({a, b, c});
    const bool power = rng(kThinGearOf) != 0;
    Queue(best, best, best, power ? kThinPower : kThinGear);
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
// what a 倒地 takes now: 50 % of the bank rounded up, at most 3 (调律 ThinLose: 33 %, at most its value, 2)
inline U32 ThinLoss() noexcept {
    const bool tuned = cur.has[ThinLose];
    const U32 cap = tuned ? static_cast<U32>(std::lround(V(ThinLose))) : kThinCap;
    const U32 part = static_cast<U32>(std::ceil(static_cast<double>(thin.n) * (tuned ? kThinLoseTuned : kThinLose) / 100.0 - 1e-9));
    return std::min({thin.n, part, cap});
}
inline void Died(int day, int level, std::uint64_t now, const char* by) noexcept {
    thin.counted = true;
    const int d = std::clamp(day, 0, 3); if (thin.died[d] < 255) ++thin.died[d];
    U32 lose = 0;
    if (thin.nights < 2 && day < 3) {   // the quest is still on: 任务失败, ThinLoss() of the bank goes
        lose = ThinLoss();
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
    const U32 risk = thin.nights < 2 && day < 3 ? ThinLoss() : 0;   // the orbs a death would take now (was the %)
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
    run = Run{}; queued = 0; exchanges = 0; strongKills = 0; nightKills = 0; ground = Ground{}; levelSyncNext = 0; levelSyncs = 0;
    thin = ThinRun{}; ::lottery::gamble.store(-1); ::lottery::day.store(-1); ::lottery::direct.store(nullptr);
    ::quest::Relic(6, false, 0, 0, nullptr, 0);
}
// the world went live (Tick after RELIC_LIVE): read the engine, 少年得志's start
inline void Start(UP data, int hero) noexcept {
    { Shared l; cur = ReadCore(hero); }
    run = Run{}; run.e = cur.e; run.live = true; queued = 0; exchanges = 0; strongKills = 0; nightKills = 0; orbPicks = 0; ground = Ground{};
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
    // Use the same locked orb count and rounding as PriceHook.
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
    if (run.e == Hunt || run.e == Thin) MatchFar(data, now);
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
            if (run.e == Peak && (l == 20 || l == 25 || l == 30)) PurpleOrb(V(PeakOrbGold), 'P');
            //  少年得志 固有: the first Lv10 of the run; death
            // never lowers run.highest and the cap (RelicLevels.inc) only takes it back to 10, so once a run (RunSave keeps it)
            if (run.e == Young && l == Cap(Young)) GoldOrb('C');
            if (run.e == Thin && l >= 2 && l <= 15) Bank(Colour(3, 1), Colour(3, 1), Colour(3, 1), 'L', day);   // 永夜's level-up odds
        }
        run.highest = level;
    }
    if (run.e == Thin) {   // 如履薄冰: 强敌 (the night boss too) bank a purple orb each
        for (U32 n = strongKills.exchange(0); n; --n) Bank(1, 1, 1, 'S', day);
        nightKills = 0;
        ThinTick(chr, data, day, level, now);
    }
    // 猎首: kills the rune hook saw
    if (run.e == Hunt) HoldNight(day, now);
    for (U32 n = strongKills.exchange(0), night = nightKills.exchange(0); n; --n) {
        if (night) { --night; GoldOrb('B'); } else PurpleOrb(V(HuntOrbGold), 'S');
        if (cur.has[HuntExtraOrb] && rng(10000) < V(HuntExtraOrb) * 100) PurpleOrb(V(HuntOrbGold), 'X');
        if (cur.has[HuntStack]) { run.stacks = std::min(3, run.stacks + 1); run.stackUntil = now + 240000; Log("RELIC_ENGINE_STACK|stacks=%d", run.stacks); }
    }
    if (run.stacks && (now >= run.stackUntil || Hp(chr) == 0)) { run.stacks = 0; Log("RELIC_ENGINE_STACK|stacks=0"); }
    // the combined multipliers
    const bool day1 = day == 1;
    double atk = 1, cut = 1, hp = 1, soul = 1;
    const int ex = static_cast<int>(exchanges.load()), lv = std::max(0, run.highest - 15);
    switch (run.e) {
    case Late: soul *= .55 * (1 + V(LateRunes) / 100.0); break;
    case Hunt: if (run.stacks) atk *= 1 + run.stacks * V(HuntStack) / 100.0; break;
    case Peak:
        if (day1) { atk *= .85; cut *= 1.15; }
        atk *= std::pow(1 + V(PeakAtkLv) / 100.0, lv); hp *= std::pow(1 + V(PeakHpLv) / 100.0, lv); soul *= 1 + V(PeakRunes) / 100.0; break;
    case Young:
        if (day1) { atk *= 1 + V(YoungDayAtk) / 100.0; cut *= 1 - V(YoungDayCut) / 100.0; soul *= 1 + V(YoungDayRunes) / 100.0; hp *= 1 + V(YoungDayHp) / 100.0; }
        if (level >= 10) { atk *= kYoungCapAtk * (1 + V(YoungCapAtk) / 100.0); cut *= kYoungCapCut * (1 - V(YoungCapCut) / 100.0); }
        break;
    case Ascetic:   // 减伤 per orb: the cut rows stop at x0.50
        // per-orb 攻击／血量／减伤 add up (1 + x·orbs), no longer compound
        atk *= 1 + V(AscAtk) / 100.0 * ex; hp *= 1 + V(AscHp) / 100.0 * ex; cut *= std::max(0.5, 1 - V(AscCut) / 100.0 * ex);
        soul *= 1 + V(AscRunes) / 100.0; if (level < 7) soul *= 1 + V(AscPreRunes) / 100.0;
        break;
    case Thin: {   // 血量上限 x0.80 (gone, back); no death today / none on days 1-2 (the final day); low HP
        hp *= kThinHp;
        const int d = std::clamp(day, 0, 3);
        if (!thin.died[d]) { atk *= 1 + V(ThinDayAtk) / 100.0; cut *= 1 - V(ThinDayCut) / 100.0; }
        if (day >= 3 && !thin.died[1] && !thin.died[2]) { atk *= 1 + V(ThinFinal) / 100.0; cut *= 1 - V(ThinFinal) / 100.0; }
        if (cur.has[ThinLowCut]) {
            const UP h = Read<UP>(Read<UP>(chr + 0x1B8));
            const int hpNow = h ? Read<int>(h + 0x140, -1) : -1, hpMax = h ? Read<int>(h + 0x144, -1) : -1;
            if (hpNow > 0 && hpMax > 0 && static_cast<float>(hpNow) < kThinLowHp * static_cast<float>(hpMax)) cut *= 1 - V(ThinLowCut) / 100.0;
        }
        break;
    }
    case Gamble:   // 攻击力 per spin this expedition (lottery::runSpins), 卢恩
        //added, not multiplied; no cap of our own (the row
        // table ends at x5.00, 267 spins at the best 1.5 %)
        atk *= 1 + V(GambleSpinAtk) / 100.0 * static_cast<double>(::lottery::runSpins.load(std::memory_order_relaxed));
        soul *= 1 + V(GambleRunes) / 100.0;
        break;
    }
    {   // 少年得志 at its cap / 一掷千金: what the in-run shops ask (ShopPriceHook)
        const float want = run.e == Young && level >= 10 ? V(YoungCapShop) : run.e == Gamble ? V(GambleShop) : 0.f;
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
    auto to5 = [](const Range2& a, const Range2& b, double x) { return std::lround(x * 100.0) > a.hi ? RowFor(b, x) : RowFor(a, x); };   // x3.01..x5.00: the second range
    const U32 hpRow = std::lround(hp * 100.0) < 100 ? RowFor(kEngHp0, hp) : to5(kEngHp, kEngHp2, hp);   // x0.80..x0.99
    const U32 want[4] = {to5(kEngAtk, kEngAtk2, atk), RowFor(kEngCut, cut), hpRow, RowFor(kEngSoul, soul)};
    U8 have[4]{}; (void)Present(chr, want, 4, have, nullptr);
    for (int i = 0; i < 4; ++i) {
        if (want[i] != run.row[i]) {
            if (run.row[i]) Remove(chr, run.row[i], "engine_swap", true);
            if (want[i]) Apply(chr, want[i], "engine", true);
            Log("RELIC_ENGINE_ROW|kind=%d|%u->%u|x=%.3f", i, run.row[i], want[i], i == 0 ? atk : i == 1 ? cut : i == 2 ? hp : soul);
            run.row[i] = want[i];
        } else if (want[i] && !have[i]) Apply(chr, want[i], "engine_again", true);   // death / revive took it
    }
    if (Landed(chr, now) && (run.e != Thin || Live(chr))) PayOrb(data, now);   // 如履薄冰's night pay waits for a dead player's return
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
