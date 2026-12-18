#pragma once
// 嘉豪之路的任务进度、奖励和触发上限。
#include <algorithm>
#include <array>
#include <cstdint>
namespace quest_jiahao {
// 嘉豪之路: the potential-ability card 8972453 (goods id = card SpEffect id) runs it. Its ItemTable rows carry the virtual
// inclusion flag 19530083, answered like the other quest cards (RewardEligibility.h): not offered to a recipient holding it,
// nor after day 2's first shrink.
inline constexpr std::uint32_t Card = 8972453u, CardFlag = 19530083u;
// (→「黄色特色」): the card left the purple pools
// (weight 0) and the quest is the yellow relic line 任务：嘉豪之路 (relic generator); while equipped, the relic system keeps this
// marker on (a copy of 锻造之路's 8972433: no effect, never synced). The card still runs it (F6, old saves).
inline constexpr std::uint32_t RelicMarker = 89798478u;
// The board: relic quest slot 9 (QuestSystem.h; board quest 14).
inline constexpr std::uint32_t Slot = 9u, Stages = 4u;
// ( + intrinsic upgrades to the 3 reward weapons):
// 豪意值: the count is 豪意值, not parries. A revive of a teammate gives RescuePoints by its down level (PlayerIns+0x730, 1..3,
// sent by the revived player's machine; AbilityBatch10.inc).: repeat the enemy tier once per visible teammate (max 2);
// imaginary orbs use the lowest tier, 15 s apart. Air ult (c0000.hks ExecAirUlt -> AirUltSignal) gives 100.
//  goals 500/1000/3000/9000; revives by a revive marker (复仇者绝招
// 不朽进军 705020, 1260202) count for the teammate picked by AbilityBatch10.inc MarkReviver.
inline constexpr std::array<std::uint32_t, Stages> Goals = {500u, 1000u, 3000u, 9000u};
inline constexpr std::uint32_t ParryPoints = 50u, StrongPoints = 200u, NightlordPoints = 300u, MateCap = 2u, AirUltPoints = 100u;
#include "QuestJiahaoNightlords.generated.h"
// 夜王 = the same NpcParam id bands the strong mark uses (
// assets/reg/make_ops.py nightlord()): also the field raid / random-encounter nightlords; 76209xxx = 哈尔莫妮亚 summons.
// NightlordNpc (the final-battle roster) is only checked against it.
constexpr bool IsNightlord(int id) noexcept {
    return (id >= 75000000 && id < 76300000 && !(id >= 76209000 && id < 76210000)) || (id >= 49000000 && id < 49020000) ||
           (id >= 46410000 && id < 46420000);
}
inline constexpr std::array<std::uint32_t, 3> RescuePoints = {100u, 200u, 300u};
inline constexpr std::uint32_t AirUltSignal = 76140120u;            // float32-exact HKS signal, local, 0.8 s; Core takes it off
inline constexpr std::uint64_t AirUltDebounceMs = 1500u;            // one ult = one signal; covers a signal that could not be removed
inline constexpr float ViewRange = 50.f, ViewCos = 0.766f;          // within 50 m, inside 40° of the camera's view on the ground plane
constexpr std::uint32_t ParryValue(std::uint32_t tier, std::uint32_t mates) noexcept {return tier * (1u + (mates < MateCap ? mates : MateCap));}
constexpr std::uint32_t RescueValue(std::uint32_t level) noexcept {return RescuePoints[(level < 1u ? 1u : level > 3u ? 3u : level) - 1u];}
// One CustomWeapon each (ItemLotParam_enemy, lotItemCategory01 6) on the personal route, at the player's feet like 如履薄冰's
// weapons: 嘉豪的小圆盾 76140000 / 诺克斯仪式匕首 1973600111 / 阿史米之刃 3250000 / 黑月大剑 4130000.
// StarterBucklerLot: white Buckler (CustomWeapon 89762350 -> 30000000 with guaranteed 303 小圆盾格挡) for non-Wylder heroes at expedition start.
inline constexpr std::array<std::uint32_t, Stages> Lots = {89762360u, 89762370u, 89762380u, 89762390u};
inline constexpr std::uint32_t StarterBucklerLot = 89762400u;
inline constexpr std::uint32_t ImaginaryParrySignal = 76140112u;   // float32-exact HKS signal on imaginary-orb parry (once per wave)
inline constexpr std::uint64_t ImaginaryParryCooldownMs = 15000u;  // prevents AFK farming on imaginary orbs
inline constexpr std::uint64_t ImaginaryParryDebounceMs = 1000u;   // one event per parried wave
inline constexpr std::uint8_t WylderHeroType = 1u;
// c0000.hks puts PhantomWave (0.1 s) on the player when a wave of
// 想象中的敌人 fires; the orbs spawn ~24 m out (Bullet 76140040/76140072 at 0.8 s) and fly back at a constant 3.5 m/s (76140048).
// While they fly the local LockCamParam rows get +CamExtra m camDistTarget (ramped in / out).
// held a fixed 8.5 s. Now the hold follows the orbs: each local orb's birth point
// comes from the bullet spawn hook (JiahaoSpawnHook.h), it is moved toward the player's chest at OrbSpeed every update and ends
// within OrbReach m (parried / hit) or after OrbLifeMs (its param life). The camera returns once none is left; OrbWaitMs covers
// the 0.8 s before they exist. Without the spawn hook the fixed hold (CamFallbackMs) is used.
// the simulation (constant 3.5 m/s to the
// chest) missed the real orbs (76140048 speeds up 2 -> 4.2 m/s, FollowType 5 back to the player, ends on what it meets), so the
// camera stayed out after they were gone. Now the real bullets are followed: the spawn hook gives each local orb's handle, the
// per-frame look hook reports where it is. An orb not reported for OrbGoneMs (OrbUnseenMs before its first report) has ended;
// the first one that ends within OrbNearM of the chest (reached / hit / parried at the player) ends the pull-back for the wave,
// as does no orb left. One that moves OrbPassM past its closest approach no longer holds it. Without the look hook: hold.
inline constexpr std::uint32_t PhantomWave = 76140040u;
inline constexpr int PhantomOrbBullet = 76140048;
inline constexpr float CamExtra = 3.0f, OrbChest = 1.0f, OrbNearM = 2.5f, OrbPassM = 5.0f;
inline constexpr std::uint64_t OrbGoneMs = 300u, OrbUnseenMs = 1000u;
inline constexpr std::uint64_t OrbLifeMs = 12000u, OrbWaitMs = 1500u, CamFallbackMs = 8500u;
inline constexpr std::uint64_t CamRampInMs = 600u, CamRampOutMs = 800u;

// 诺克斯仪式匕首 (1220000..1222000, AttachEffect 97735032 isPersistentEffect=1 -> passiveSpEffectId_1)
//  the crit homing orbs are gone; parries still give +5% Ultimate Art gauge.
inline constexpr std::uint32_t NoxPassive = 89762400u;
inline constexpr std::uint32_t NoxParryUlt = 89762401u;            // +5% Ultimate Art gauge

// 阿史米之刃 (3250000..3251800, AttachEffect 12003014 isPersistentEffect=1 -> passiveSpEffectId_1)
inline constexpr std::uint32_t AsimiCritPassive = 89762403u;       // +18% critical damage (throwAttackParamChange=1)
inline constexpr std::uint32_t AsimiCrossEmitL = 89762404u;        // derived 王者十字 left arm
inline constexpr std::uint32_t AsimiCrossEmitR = 89762405u;        // derived 王者十字 right arm
inline constexpr std::uint64_t AsimiCrossCooldownMs = 5000u;

// 黑月大剑 (4130000..4139999): normal-attack slash wave / thrust beam (Scheme C: throwFlag=2)
// Firing them through SpEffect behaviours from
// dummy 905 with the native R2's ground-sliding look carrier gives every swing the same upright wave on the ground. Now the
// swing's own TAE fires them (a26.tae / a137.tae Type2, gated by StateInfo): when the attack is made
// (AfterBuild) this puts a 0.3 s local marker on the player, SlashMarker (stateInfo 2411: two blade-tip probes 1 and 3 frames
// in, then the wave from dummy 220 at 4 frames) or ThrustMarker (stateInfo 2412: the beam at 4 frames). The spawn hook turns
// the wave so it lies along the blade's path between the two probes. TAE bullets also carry the weapon's attack power.
inline constexpr std::uint32_t BlackMoonBase = 4130000u;
inline constexpr std::uint32_t BlackMoonSlashMarker = 89762406u;
inline constexpr std::uint32_t BlackMoonThrustMarker = 89762408u;
inline constexpr int BlackMoonProbeBullet = 89762424, BlackMoonWaveBullet = 89762420;
inline constexpr int BlackMoonProbeBulletL = 89762425, BlackMoonWaveBulletL = 89762426;
inline constexpr std::uint64_t BlackMoonWaveCooldownMs = 250u;
// The 8 native R2 / charged-R2 melee AtkParam_Pc IDs that already fire a995.tae waves (skip duplicating them here).
inline constexpr std::array<int, 8> BlackMoonNativeR2Atks = {
    99645737, 99645738, 99645742, 99645743, 400110, 400115, 400310, 400315
};

constexpr bool Lot(std::uint32_t lot) noexcept {
    if (lot == StarterBucklerLot) return true;
    for (const auto l : Lots) if (l == lot) return true;
    return false;
}
constexpr bool IsBlackMoonWeapon(int weaponId) noexcept {
    return weaponId >= static_cast<int>(BlackMoonBase) && weaponId < static_cast<int>(BlackMoonBase + 10000u);
}
constexpr bool IsBlackMoonNativeR2(int atkId) noexcept {
    for (const int id : BlackMoonNativeR2Atks) if (id == atkId) return true;
    return false;
}
constexpr bool CooldownReady(std::uint64_t now, std::uint64_t lastAt, std::uint64_t cdMs) noexcept {
    return !lastAt || (now >= lastAt && now - lastAt >= cdMs);
}
static_assert(Goals[0] == 500u && Goals[1] == 1000u && Goals[2] == 3000u && Goals[3] == 9000u);
static_assert(std::is_sorted(NightlordNpc.begin(), NightlordNpc.end()));
static_assert(std::all_of(NightlordNpc.begin(), NightlordNpc.end(), IsNightlord));
static_assert(ParryValue(ParryPoints, 0) == 50 && ParryValue(ParryPoints, 1) == 100 && ParryValue(ParryPoints, 2) == 150);
static_assert(ParryValue(StrongPoints, 0) == 200 && ParryValue(StrongPoints, 1) == 400 && ParryValue(StrongPoints, 2) == 600);
static_assert(ParryValue(NightlordPoints, 0) == 300 && ParryValue(NightlordPoints, 1) == 600 && ParryValue(NightlordPoints, 5) == 900);
static_assert(AirUltPoints == 100 && ImaginaryParryCooldownMs == 15000);
static_assert(RescueValue(0u) == 100u && RescueValue(1u) == 100u && RescueValue(2u) == 200u && RescueValue(3u) == 300u && RescueValue(9u) == 300u);
static_assert(AirUltSignal % 8u == 0u);
static_assert(Lot(StarterBucklerLot) && Lot(89762360u) && !Lot(StarterBucklerLot + 1u));
static_assert(IsBlackMoonWeapon(4130000) && IsBlackMoonWeapon(4131800) && !IsBlackMoonWeapon(4120000) && !IsBlackMoonWeapon(4140000));
static_assert(IsBlackMoonNativeR2(99645737) && IsBlackMoonNativeR2(400315) && !IsBlackMoonNativeR2(99645734) && !IsBlackMoonNativeR2(400130));
static_assert(CooldownReady(1000, 0, 15000) && !CooldownReady(15999, 1000, 15000) && CooldownReady(16000, 1000, 15000));
}
//  任务大师: the purple card 8972454 (goods id = card SpEffect id) is a choice service
// (LocalRewardKinds.h): each pick opens one private choice, ItemLotParam_enemy 6999670..672 -> ItemTable 4200670 = 射手大师 /
// 升级！大饼超进化！ / 多重咏唱 with their own inclusion flags 19530078..80 (held or in an unopened reward: not offered; two left = two
// choices). It took the 射手大师 row of the purple pools, with the virtual inclusion flag Flag (RewardEligibility.h); the other
// quest rows are weight 0. Each weighted card gets one day weight (QuestCardOdds.h). 调香师之路 stays a card of its own.
namespace quest_master {
inline constexpr std::uint32_t Card = 8972454u, Flag = 19530085u, Lot = 6999670u;
inline constexpr std::array<std::uint32_t, 3> Quests = {8972447u, 8972448u, 8972449u};
// taken: bit k = Quests[k] held or waiting in an unopened reward. Only one unresolved master or private choice at a time.
constexpr std::uint32_t Free(std::uint32_t taken) noexcept {std::uint32_t n = 0; for (std::uint32_t k = 0; k < Quests.size(); ++k) if (!(taken >> k & 1u)) ++n; return n;}
constexpr bool Offered(std::uint32_t taken, bool waiting) noexcept {return !waiting && Free(taken) != 0u;}
static_assert(Offered(0u, false) && Offered(3u, false) && !Offered(7u, false) && !Offered(0u, true) && !Offered(1u, true) && !Offered(3u, true) && Free(5u) == 1u);
}
namespace quest_boost {
// 射手大师 / 升级！大饼超进化！ / 多重咏唱 (policy quests 1 / 3 / 4): at most RateHits hits count in any RateMs (sliding window);
// a cast that hits thirty times at once counts five, the rest are dropped (not banked).
inline constexpr std::uint32_t RateHits = 5u;
inline constexpr std::uint64_t RateMs = 1000;
// Stages 1 / 3 / 5 add a copy (tier markers 1 / 2 / 3, QuestPolicy BoostTier); stages 2 and 4 raise the copies' damage by
// DamageStep points of their source's.: every family's copies deal Target % of their
// source, so 25 -> 37 -> 49 %. The copy rows themselves deal `row` % (arrows 25, skills / spells 30), so Core scales the settled
// hit of a copy row by Percent(steps) / row (IroneyeTripleDamage.h ScaleCopy), the 30 % rows from stage 1 on.
inline constexpr std::uint32_t Target = 25u, DamageStep = 12u;
// AtkParam_Pc rows of the copies (GF MultiShot pellet rows and their children; made by
// make_prepare.py: arrows ATK0 209769000, skills SK_ATK0 209786000, spells SP_ATK0 209808000). 209796000-001 are 伟哉菈妮's own
// waves, not copies, and stay outside.
struct CopyRange {std::uint32_t quest, first, last, row;};
inline constexpr std::array<CopyRange, 3> Copies = {{{1u, 209769000u, 209769999u, 25u}, {3u, 209786000u, 209787999u, 30u}, {4u, 209808000u, 209809999u, 30u}}};
constexpr std::uint32_t DamageSteps(std::uint32_t done) noexcept {return (done >= 2u ? 1u : 0u) + (done >= 4u ? 1u : 0u);}
constexpr std::uint32_t Percent(std::uint32_t steps) noexcept {return Target + DamageStep * steps;}
static_assert(Percent(0u) == 25u && Percent(1u) == 37u && Percent(2u) == 49u);
static_assert(DamageSteps(1u) == 0u && DamageSteps(2u) == 1u && DamageSteps(3u) == 1u && DamageSteps(4u) == 2u && DamageSteps(5u) == 2u);
}
