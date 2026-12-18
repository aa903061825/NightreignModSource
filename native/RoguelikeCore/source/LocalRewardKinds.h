#pragma once
#include "AbyssRewardPolicy.generated.h"
#include "AbyssFeatureGate.h"
#include "LotteryPolicy.generated.h"
#include "QuestPolicy.generated.h"
#include "QuestJiahaoPolicy.h"   //  嘉豪之路 / quest copies
#include "AbilityBatch10Policy.h"   //  潜在能力十张
// 命运轮盘 prize lots, 大器晚成's orb lots (任务) and the 核心遗物 orbs (遗物大改, one lot per colour tuple) ride the same
// personal orb route as the Abyss lots, without the Abyss gate.
constexpr bool RelicOrbLot(std::uint32_t lot) noexcept {return lot>=89797100u&&lot<89797370u&&(lot-89797100u)%10u==0;}
// 如履薄冰's weapons (night, RelicEngine.inc PayOrb): one native pickup of a blue / purple / gold cursed weapon (
//rows 89797410 / 420 / 430, each one row (nothing follows it, so one
// weapon) drawing from ItemTable 89797500.. = the 命运轮盘 gear prize draws 2000002 / 3 / 4 mirrored with every weapon's carrier
// cloned (897970000..) with its deep-night group (curse + positive + deep positive) in the normal slots
//Was the 命运轮盘 rows Lot(1..3) + 2.
inline constexpr std::array<std::uint32_t,3> RelicThinGearLots={89797410u,89797420u,89797430u};
constexpr bool RelicThinGearLot(std::uint32_t lot) noexcept {for(const auto l:RelicThinGearLots)if(l==lot)return true;return false;}
// 一掷千金's weapons (RelicEngine.inc WheelPrize): the last row of any 命运轮盘 gear prize, white too (ItemTable 2000001..4)
constexpr bool RelicWheelGearLot(std::uint32_t lot) noexcept {return lot>=lottery_policy::Lot(0)&&lot<=lottery_policy::Lot(3)+2u&&(lot-lottery_policy::LotBase)%lottery_policy::LotStep==2u;}
// 少年得志's special blue weapon orb (RelicEngine.inc PayOrb): rows 89797400-402 = three picks from ItemTable 89797370
// (blue weapons on their 蓝+1 skill pools, so somber arts can come up), after the relic orb block 89797100-89797399
inline constexpr std::uint32_t RelicYoungGearLot=89797400u;
inline bool IsAbyssRewardLot(std::uint32_t lot) noexcept {return (abyss_feature::Enabled()&&abyss_core_policy::Allowed(lot))||lottery_policy::Allowed(lot)||quest_policy::OrbLot(lot)||RelicOrbLot(lot)||RelicThinGearLot(lot)||RelicWheelGearLot(lot)||lot==RelicYoungGearLot||quest_jiahao::Lot(lot);}
#include "CoreServiceScope.h"
// Production service lots remain explicit. External lots are authorized only
// during an identity-bound synchronous service request.
constexpr U32 TalismanScarab=8976220u;
//the card says 「最多获得两次」; the second pick is acquired as 8976221 (PersonalTierLookupHook) and gives the same two lots.
constexpr U32 TalismanScarabSecond=8976221u;
constexpr U32 ReedsFate=9778630u;
constexpr U32 ReedsFateRewardLot=9778630u;
//  能工巧匠: crossbow / ballista choice, every pick (ItemLotParam_enemy 6999640..642 -> 4200640).
constexpr U32 Craftsman=8972170u;
constexpr U32 CraftsmanRewardLot=6999640u;
constexpr bool IsChoiceService(U32 effect) noexcept {return effect==8972080u||effect==8976080u||effect==TalismanScarab||effect==TalismanScarabSecond||effect==ReedsFate||effect==Craftsman||effect==ab10_policy::Mimic||effect==quest_master::Card;}   //  任务大师 (QuestJiahaoPolicy.h)
constexpr U32 ChoiceServiceRewardLot(U32 effect) noexcept {return effect==quest_master::Card?quest_master::Lot:effect==ab10_policy::Mimic?ab10_policy::MimicLot:effect==ReedsFate?ReedsFateRewardLot:effect==Craftsman?CraftsmanRewardLot:(effect==8972080u?6999580u:6999630u);}
constexpr bool IsScarabLot(U32 lot) noexcept {return lot==89762200u||lot==89762210u;}
constexpr unsigned PrivateRewardCount(U32 lot) noexcept {return lot==89762200u||quest_policy::StoneLot(lot)?1u:3u;}
constexpr bool IsLocalRewardLot(U32 lot) noexcept {return lot==6999580u||lot==6999630u||lot==ReedsFateRewardLot||lot==CraftsmanRewardLot||lot==ab10_policy::MimicLot||lot==quest_master::Lot||IsScarabLot(lot)||quest_policy::StoneLot(lot);}
inline bool IsScopedRewardLot(U32 lot) noexcept {return IsLocalRewardLot(lot)||IsAbyssRewardLot(lot)||core_services::ActiveLot(lot);}
inline bool AuthorizedClientRewardLot(U32 lot) noexcept {return IsScopedRewardLot(lot);}
inline U32 ScopedRewardPacketLot(U32 lot) noexcept {return core_services::PacketLot(lot);}
constexpr bool CaptureTransmutedService(U32 effect,bool top,bool directChoice,bool localReady,bool transientOwned) noexcept {
 return (effect==8972080u||effect==8976080u||effect==TalismanScarab)&&top&&!directChoice&&localReady&&transientOwned;
}
U32 ReadRewardMap() noexcept;
