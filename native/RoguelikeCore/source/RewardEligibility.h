#pragma once
#include "RewardEligibility.generated.h"
#include "AbilityDeck.h"
#include "TarnishedFate.h"
#include "RewardRouteTrace.h"
#include "LocalRewardEligibilityAbi.generated.h"
#include "RewardEligibilityExtensions.h"
#include "QuestPolicy.generated.h"
#include "QuestJiahaoPolicy.h"
#include "AbilityBatch10Policy.h"   //  潜在能力十张
#include "QuestCardOdds.h"   // ItemTable row access
#include "SchoolOdds.h"
#include "StyleLean.h"
// Read-only additional eligibility, scoped to the ACTUAL recipient passed by
// both native per-recipient factories. Never write a shared world flag or
// borrow local ownership for an unknown/remote reward recipient.
namespace reward_eligibility {
namespace card_ready {
enum : U32 { Stamina=1, Dodge=2, Mana=4, Sense=8, Observer=16, Steer=32 };
#ifdef NATIVE_SELFTEST
inline std::atomic<U32> mask{63};
#else
inline std::atomic<U32> mask{};
#endif
inline bool Ok(U32 id) noexcept {
 U32 need=0;
 switch(id){
 case 8974000:need=Stamina;break;
 case 8974002:need=Dodge;break;
 case 8974004:need=Mana;break;
 case 8974102:need=Sense|Observer;break;
 case 8974001:case 8974003:case 8974035:case 8974033:case 8974038:need=Observer;break;
 case 8974031:case 8974036:need=Dodge;break;   // blocked hits / the jump's i-frames
 case 8974034:need=Steer;break;
 case 8974029:need=Observer|Steer;break;
 default:return true;
 }
 return (mask.load()&need)==need;
}
}
inline constexpr U32 resolveFirstFlag=19539900u;
//  武器大师: inclusion flag of the rows offering card 8972160 (virtual, never stored).
inline constexpr U32 weaponMasterFlag=19530081u,weaponMasterCard=8972160u;
inline constexpr std::array<U32,4> resolveEffects={8979000u,8979010u,8979020u,8979030u};
constexpr bool ResolveFlag(U32 flag) noexcept {return flag>=resolveFirstFlag&&flag<resolveFirstFlag+resolveEffects.size();}
//  黑刀的盟誓: inclusion flag of the rows offering card 8972180 (virtual, never stored).
inline constexpr U32 blackKnifeOathFlag=19530082u,blackKnifeOathCard=8972180u;
//  等级降低时，提升攻击力: inclusion flag of the rows offering card 8972230 (virtual, never stored).
inline constexpr U32 levelDownFlag=19530084u,levelDownCard=8972230u;
//  强化之能量: its only rows (4200600 / 4299040 / 16511002) use native flag 19009871.
// Keep that prerequisite; a recipient holding the card, or with it in an unopened local reward, is not offered it.
inline constexpr U32 energyFlag=19009871u,energyCard=8976080u;
inline constexpr U32 pouchItem=10040u;
inline constexpr U32 questCardCutoffFlag=7499u; // set by common 96000231 (local, never synced); 1 = quest cards closed
inline std::atomic<int> questCardCutoffSeen{-1};
bool PouchAtCapacity(UP actor) noexcept {
 // Only a positively identified local recipient may use LocalData's slots.
 // Unknown and remote recipients retain the native no-prerequisite behavior.
 const UP local=LocalPlayer();if(!actor||!local||actor!=local)return false;
 const UP data=LocalData();return data&&Read<U8>(data+0xC6)>=2;
}
using FlagFn=U32(__fastcall*)(void*,U32);
using SetterFn=UP(__fastcall*)(void*,const U32*,bool,const void*,bool,bool);
SetterFn originalSetter{};
inline constexpr U32 setterRva=0x5E79F0;
inline constexpr std::array<U8,15> setterBytes={0x48,0x89,0x5c,0x24,0x20,0x55,0x56,0x57,0x48,0x83,0xec,0x30,0x83,0x3a,0x00};
inline constexpr U32 secondaryGenerationRva=0x581CF1;
inline constexpr std::array<U8,5> secondaryGenerationBytes={0xE8,0xBA,0x8E,0xFE,0xFF};
using GenerateFn=UP(__fastcall*)(void*,int,bool,void*,int);
FlagFn originalFlag{};thread_local UP recipient{};
std::atomic<unsigned> reports{};
thread_local U32 generationLot{};
bool ValidRecipient(UP actor) noexcept {
 const UP state=Read<UP>(actor+0x190);return actor&&state&&Read<UP>(state+0x10)==actor;
}
bool Has(UP actor,U32 effect) noexcept {
 const UP state=Read<UP>(actor+0x190);if(!state||Read<UP>(state+0x10)!=actor)return false;
 __try{if(Fn<bool(__fastcall*)(void*,int)>(selection_abi::hasEffectRva)(reinterpret_cast<void*>(state),static_cast<int>(effect)))return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return ability_roots::SavedOwns(actor,effect)||ability_roots::Selected(actor,effect);
}
inline bool PackEligible(const pack_v1::Card& card) noexcept;
#include "OnceRoute.h"
//a once-only ability that already
// sits in one of the local player's unopened rewards counts as held. Originally choices were fixed at generation.
// Two rewards could offer the same card, and 质变 (common 1900998430/31 → AwardItemLot
// 6999590/600/610 → 0x5732F0 → 0x57339D, already local-scoped) could grant an ability an unopened reward still offers.
// Unopened = private / personal enemy (+0x58) and personal object (+0x48) records still in the native manager.
// A resolved group leaves the list, so nothing is released by hand. Ownership depends on the route (once::Mine).
// During a menu check exclude the entire group under review, not other unopened offers.
namespace pending_rewards {
inline constexpr UP itemManager=0x3C10B68,choiceList=0x58;
inline constexpr unsigned capacity=256;
struct State {std::array<U32,capacity> goods{};unsigned count{};U32 records{},foreign{};bool active{};};
thread_local State state{};
std::atomic<unsigned> reports{};
void Collect(UP actor,const UP* skip=nullptr,unsigned skipCount=0) noexcept {
 state=State{};
 const UP data=LocalData();const U32 slot=LocalSlot(data);
 if(!actor||actor!=LocalPlayer()||!data||!slot)return;
 const UP source=Read<UP>(actor+8),manager=Read<UP>(imageBase+itemManager);if(!source||!manager)return;
 state.active=true;
 for(UP list:{choiceList,UP(0x48)}){
  const once::Local me{actor,source,Read<UP>(manager+list),slot};
  UP node=me.head;
  for(unsigned i=0;node&&i<4096;++i,node=Read<UP>(node)){
   if(skip&&std::find(skip,skip+skipCount,node)!=skip+skipCount)continue;
   if((Read<U32>(node+0x78)&15u)!=(list==choiceList?2u:3u))continue;
   const U32 id=once::Goods(node);if(id<8000000u||id>=10000000u)continue;
   if(!once::Mine(me,node)){++state.foreign;continue;}
   ++state.records;
   bool seen=false;
   for(unsigned n=0;n<state.count;++n)if(state.goods[n]==id){seen=true;break;}
   if(!seen&&state.count<capacity)state.goods[state.count++]=id;
  }
 }
}
bool Holds(U32 id) noexcept {
 if(!state.active)return false;
 for(unsigned n=0;n<state.count;++n)if(state.goods[n]==id)return true;
 return false;
}
}
inline bool PackHeld(UP actor,const pack_v1::Card& card) noexcept {
 if(Has(actor,card.v.effect))return true;
 for(U32 j=0;j<card.v.alsoCount;++j)if(Has(actor,card.also[j]))return true;
 return false;
}
inline bool PackEligible(const pack_v1::Card& card) noexcept {
 const UP actor=recipient;
 if(!ValidRecipient(actor)||!pack_v1::Enabled(card.owner+1)||ab10_policy::MimicDraw(generationLot))return false;
 const bool local=actor==LocalPlayer();
 if(!local&&!pack_v1::Remote(actor,card.owner))return false;
 const U32 hero=Read<U8>(Read<UP>(actor+0x5A0)+0xC7);
 const auto& v=card.v;const bool onceOnly=!(v.flags&ENR_REPEAT);
 return pack_v1::Allowed(card,true,hero,true,onceOnly&&PackHeld(actor,card),
     local&&onceOnly&&pending_rewards::Holds(v.item));
}
inline draw_sword::Verdict SwordEligibility(UP actor) noexcept {
 draw_sword::Verdict v{};v.actor=actor;
 if(actor&&actor==LocalPlayer()&&ValidRecipient(actor)){
  v.local=true;v.count=draw_sword::Snapshot();v.held=Has(actor,draw_sword::Card);
  v.pending=pending_rewards::Holds(draw_sword::Card);
 }else if(actor&&ValidRecipient(actor)&&relic_sys::peers::RecipientSword(actor)){
  // Its unopened orbs aren't known here; a second copy is swapped out when that player opens the orb (OnceMenu.h), as for every once-only card.
  v.mate=true;v.held=Has(actor,draw_sword::Card);
 }
 return v;
}
inline thread_local const draw_sword::Verdict* swordDraw{};
// 弹幕大师 (QuestJiahaoPolicy.h) is held: it weighs quest_master::Again times as much for this recipient (StyleLean.h).
bool QuestMasterAgain(UP actor) noexcept {
 for(const U32 id:quest_master::Tiers)if(Has(actor,id))return true;
 return false;
}
// 残影释放 the same way, by its own card
U32 HeldAgain(UP actor) noexcept {
 const U32 held=QuestMasterAgain(actor)?style::MasterHeld:0u;
 for(const U32 id:echo_release::Tiers)if(Has(actor,id))return held|style::EchoHeld;
 return held;
}
// 质变 draws (lot of the generation context) get their own log budget; the shared one is spent long before.
constexpr bool TransmutationLot(U32 lot) noexcept {return lot==6999590u||lot==6999600u||lot==6999610u;}
// A lot given at once (RelicEngine.inc AwardLotMade, AwardItemLot on this thread): what the generation of that lot
// made (context +0x14), ~0 while no generation of it went through here
thread_local U32 watchLot{},watchCount{~0u};
std::atomic<unsigned> transmutationReports{},pendingScanReports{},orbChoiceReports{},masterReports{};
// Mirror 8972033's Attack 122 routes. The single row in each pool is gated
// on the actual recipient's PlayerGameData, including the three transmutations.
inline bool SkillRoute(UP actor) noexcept {
 const UP data=actor?Read<UP>(actor+0x5A0):0;
 const U32 h=data?Read<U8>(data+0xC7):0;
 return h==1||h==2||h==3||h==5||h==7||h==8||h==9;
}
inline constexpr U32 maleniaResolveFlag=19530076u;
template<class HasEffect> bool AllowsMaleniaResolve(bool valid,HasEffect has) {
 // This flag belongs only to the class-8 Hoarah row. Read the actual recipient,
 //never a host/global preference. 1262500 = the tree's 技艺「强化防御」 pick; missing fails closed.
 return valid && has(1262500u) && !has(8979030u);
}
//  亚历山大 stops all status buildup, 休里耶 lives on it. Holding one, the other is not offered.
constexpr U32 Excludes(U32 id) noexcept {return id==8974003u?8974014u:id==8974014u?8974003u:0u;}
//  石像鬼的觉悟 takes the i-frames off rolls and backsteps (until the rolls themselves); 米莉森的觉悟 and 强化闪避 are about those. Holding one, the others are not offered. 女爵's 8974039 goes with it since   .
template<class HasEffect> bool Excluded(U32 id,HasEffect has) {
 if(const U32 other=Excludes(id);other&&has(other))return true;
 if(id==gargoyleCard)return has(8974002u)||has(8410000u);
 return id==8974002u&&has(gargoyleCard);
}
template<class HasEffect,class OriginalFlag> bool Evaluate(U32 flag,bool valid,HasEffect has,OriginalFlag original) {
 const Rule* found=FindRule(flag);if(!found)return original(flag);
 if(!card_ready::Ok(found->item))return false;
 if(found->item==tarnished_fate::Card)return false;   // never in an orb: 回归基本功 + 白狼战鬼的觉悟 bring it (TarnishedFate.inc)
 if(valid&&Excluded(found->item,has))return false;
 if(flag==19531000u)return true;
 if(flag==19531015u)return valid&&has(8974000u);
 if(flag==draw_sword::Flag)return valid && recipient && recipient==LocalPlayer() &&
     draw_sword::Snapshot().Qualified() && !has(draw_sword::Card);
 const auto& r=*found;
 if(personal_tier::Family(r.item)>=0)
  return personal_tier::Eligible(r.item,valid,has); // FINITE_TIER_RECIPIENT_POLICY_V1
 // ItemTable row +0x10 is an INCLUSION flag. Both native table selectors
 // skip the row on false (E797DB/E791B3). The outer ItemLot exclusion test
 // has the opposite polarity and is not the consumer of these virtual IDs.
 // Zero originally meant no prerequisite. Unknown recipients retain that
 // exact prerequisite without borrowing local/host ownership.
 const bool allowed=!r.originalFlag||original(r.originalFlag);
 return allowed&&!(valid&&has(r.ownedEffect));
}
inline constexpr U32 maleniaSkillUseFlag=19530077u;
template<class HasEffect> bool AllowsMaleniaSkillUse(bool valid,HasEffect has) {
 // Only the existing class-8 pool entries use this gate. All other classes retain their original policy.
 return valid&&has(1262500u)&&personal_tier::Eligible(8972040u,valid,has);
}
#ifdef NATIVE_SELFTEST
// Exported only by the inert test DLL; never by the shipped gameplay Core.
extern "C" __declspec(dllexport) U32 RewardEligibilityPolicyProbe(U32 flag,U32 valid,U32 owned,U32 prerequisite) {
 return Evaluate(flag,valid!=0,[&](U32){return owned!=0;},[&](U32){return prerequisite!=0;})?1u:0u;
}
#endif
}
namespace reward_eligibility {
// Event flags RecluseTree.h reads, from the game's event flag manager (the one the ItemTable pick passes)
U32 PhaseFlag(U32 flag) noexcept {
 const UP manager=Read<UP>(imageBase+quest_odds::FlagManRva);if(!manager||!originalFlag)return 0u;
 __try{return originalFlag(reinterpret_cast<void*>(manager),flag);}__except(EXCEPTION_EXECUTE_HANDLER){return 0u;}
}
#include "OnceDecision.h"
}
U32 ReadRewardInclusion(void* manager,U32 flag) {
 abyss_core_flags::Observe(manager);
 if(!abyss_core_flags::PermitRead(manager,flag))return 0u;
 int remote=-1;if(abyss_core_flags::RemoteRead(reinterpret_cast<UP>(manager),flag,remote))return U32(remote);
 using namespace reward_eligibility;
 if(const auto* card=pack_v1::Flag(flag))return PackEligible(*card)?1u:0u;
 if(flag==reeds_once::Flag){
  const UP actor=recipient;
  return reeds_once::Inclusion(ValidRecipient(actor),[&](U32 id){return Has(actor,id)||pending_rewards::Holds(id);},[&](){return originalFlag(manager,flag);});
 }
 // Improved Dodging was formerly excluded by Radahn; movement is now allowed.
 if(flag==19539904u)return ValidRecipient(recipient)&&(Has(recipient,8410000u)||pending_rewards::Holds(8410000u)||Has(recipient,gargoyleCard))?0u:1u;
 if(flag==energyFlag&&ValidRecipient(recipient)&&(Has(recipient,energyCard)||pending_rewards::Holds(energyCard)))return 0u;
 if(flag==maleniaSkillUseFlag){
  const UP actor=recipient;
  return AllowsMaleniaSkillUse(ValidRecipient(actor),[&](U32 id){return Has(actor,id);})?1u:0u;
 }
 if(flag==maleniaResolveFlag){
  const UP actor=recipient;
  return AllowsMaleniaResolve(ValidRecipient(actor),[&](U32 id){return Has(actor,id)||(id==8979030u&&pending_rewards::Holds(id));})?1u:0u;
 }
 if(flag==quest_master::Flag){
  // 弹幕大师: offered until this recipient is at +4. One waiting in an unopened orb takes nothing away from it, as with every card that
  // can be picked again; an offer that came to nothing meanwhile is swapped when its orb is opened (OnceMenu.h, reason cap).
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool full=valid&&Has(actor,quest_master::Tiers.back());
  if(masterReports.fetch_add(1,std::memory_order_relaxed)<100)Log("QUEST_MASTER_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|full=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,full?1:0);
  return full?0u:1u;
 }
 if(quest_policy::CardFlag(flag)||flag==quest_jiahao::CardFlag){
  // Quest cards (射手大师 / 升级！大饼超进化！ / 多重咏唱; 嘉豪之路): a recipient already holding the card is not offered it again.
  // A card waiting in another of the local player's unopened rewards counts as held (pending_rewards).
  // The private quest choices themselves have no day or stat adjustment.
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const U32 card=flag==quest_jiahao::CardFlag?quest_jiahao::Card:quest_policy::CardEffect[flag-quest_policy::CardFlagFirst]; // goods id = card SpEffect id
  const bool owned=valid&&Has(actor,card),pending=valid&&!owned&&pending_rewards::Holds(card);
  const bool held=owned||pending;
  if(pending&&pending_rewards::reports.fetch_add(1,std::memory_order_relaxed)<200)Log("PENDING_REWARD_HELD|lot=%u|flag=%u|item=%u|quest_card=1",generationLot,flag,card);
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("QUEST_CARD_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|held=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,held?1:0);
  return held?0u:1u;
 }
 if(flag==blackKnifeOathFlag){
  // 黑刀的盟誓 is offered once: a recipient holding the card, or with it in an unopened local reward, is not offered it.
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool owned=valid&&Has(actor,blackKnifeOathCard),pending=valid&&!owned&&pending_rewards::Holds(blackKnifeOathCard);
  if(pending&&pending_rewards::reports.fetch_add(1,std::memory_order_relaxed)<200)Log("PENDING_REWARD_HELD|lot=%u|flag=%u|item=%u|black_knife_oath=1",generationLot,flag,blackKnifeOathCard);
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("BLACK_KNIFE_OATH_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|held=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,owned||pending?1:0);
  return owned||pending?0u:1u;
 }
 if(recluse_latent::IsVirtualFlag(flag)){
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool allowed=recluse_latent::FlagAllowsPure(flag,valid,[&](U32 id){return Has(actor,id);},[&](U32 id){return pending_rewards::Holds(id);},[&](){return recluse_latent::HasStaffAndSeal(actor);});
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("RECLUSE_LATENT_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|allowed=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,allowed?1:0);
  return allowed?1u:0u;
 }
 if(flag==levelDownFlag){
  // 等级降低时，提升攻击力 is offered once: a recipient holding the card, or with it in an unopened local reward, is not offered it.
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool owned=valid&&Has(actor,levelDownCard),pending=valid&&!owned&&pending_rewards::Holds(levelDownCard);
  if(pending&&pending_rewards::reports.fetch_add(1,std::memory_order_relaxed)<200)Log("PENDING_REWARD_HELD|lot=%u|flag=%u|item=%u|level_down=1",generationLot,flag,levelDownCard);
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("LEVEL_DOWN_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|held=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,owned||pending?1:0);
  return owned||pending?0u:1u;
 }
 if(ab10_policy::CardFlag(flag)||ab10_policy::RowFlag(flag)){
  //  潜在能力十张 (AbilityBatch10Policy.h): 质变：仿身 needs two held entries it could give again, its rows one each;
  // the unique cards are not offered held or in an unopened local reward; 调香师 stays open all run (
  // 7499 no longer closes it);
  // 指巫女 / 协力 only with a teammate in the room.
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool closed=false;
  const bool allowed=ab10_policy::Allows(flag,valid,[&](U32 id){return Has(actor,id);},[&](U32 id){return pending_rewards::Holds(id);},closed,relic_sys::ab10::InRoom());
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("AB10_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|closed=%d|allowed=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,closed?1:0,allowed?1:0);
  return allowed?1u:0u;
 }
 if(flag==weaponMasterFlag){
  // 武器大师 is offered once: a recipient holding the card, or with it in an unopened local reward, is not offered it.
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool owned=valid&&Has(actor,weaponMasterCard),pending=valid&&!owned&&pending_rewards::Holds(weaponMasterCard);
  if(pending&&pending_rewards::reports.fetch_add(1,std::memory_order_relaxed)<200)Log("PENDING_REWARD_HELD|lot=%u|flag=%u|item=%u|weapon_master=1",generationLot,flag,weaponMasterCard);
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("WEAPON_MASTER_INCLUSION|lot=%u|flag=%u|recipient=%p|valid=%d|held=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,owned||pending?1:0);
  return owned||pending?0u:1u;
 }
 if(ResolveFlag(flag)){
  const UP actor=recipient;if(!ValidRecipient(actor))return 1;
  const U32 card=resolveEffects[flag-resolveFirstFlag];
  return Has(actor,card)||pending_rewards::Holds(card)?0u:1u;
 }
 if(const auto* pair=reward_eligibility_extensions::Find(flag)){
  const UP actor=recipient;const bool valid=ValidRecipient(actor);
  const bool allowed=reward_eligibility_extensions::Allows(*pair,valid,[&](U32 id){return Has(actor,id);});
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("FIA_EXCLUSIVE_REWARD|lot=%u|flag=%u|recipient=%p|valid=%d|allowed=%d|flags_written=0",generationLot,flag,reinterpret_cast<void*>(actor),valid?1:0,allowed?1:0);
  return allowed?1u:0u;
 }

 if(const auto* r=FindRule(flag);r&&!card_ready::Ok(r->item))return 0u;
 if(flag==19531000u)return 1u;
 if(flag==19531015u)return ValidRecipient(recipient)&&Has(recipient,8974000u);
 if(flag==draw_sword::Flag){
  if(swordDraw&&swordDraw->actor==recipient&&once::draw&&once::draw->site!=once::Menu)return swordDraw->Allowed();
  return SwordEligibility(recipient).Allowed();
 }
 const Rule* rule=FindRule(flag);if(!rule)return originalFlag(manager,flag);
 if(ab10_policy::MimicDraw(generationLot))return 0u;
 const UP actor=recipient;
 if(rule->item==pouchItem){
  const bool allowed=!PouchAtCapacity(actor);
  if(reports.fetch_add(1,std::memory_order_relaxed)<100)Log("POUCH_TABLE_INCLUSION_V2|recipient=%p|allowed=%d|known_local_only|flags_written=0",reinterpret_cast<void*>(actor),allowed?1:0);
  return allowed?1u:0u;
 }
 const bool valid=ValidRecipient(actor);
 // Only gate the class here. Use the common pending set, which excludes the group being opened.
 if(flag==heroAFlag&&(!valid||Read<U8>(Read<UP>(actor+0x5A0)+0xC7)!=heroAClass[flag-heroAFlag]))return 0u;
 if(HeroPlayerFlag(flag)&&(!valid||Read<U8>(Read<UP>(actor+0x5A0)+0xC7)!=heroPlayerClass[flag-heroPlayerFlag]))return 0u;
 if(flag==beastChewFlag&&!::beast_ride::Together())return 0u;   // 大狗嚼嚼嚼: alone there is nobody to take in the mouth
 if(flag==steleFlag&&(!valid||Read<U8>(Read<UP>(actor+0x5A0)+0xC7)!=5))return 0u;   // 8974037: 无赖 only
 if(flag==duchessFlag&&(!valid||Read<U8>(Read<UP>(actor+0x5A0)+0xC7)!=4))return 0u;   // 8974039: 女爵 only
 if(flag==clawFlag&&(!valid||Read<U8>(Read<UP>(actor+0x5A0)+0xC7)!=1||!(Has(actor,7020000u)||Has(actor,1267001u))))return 0u;   // 【追踪者】技艺后的追击视为蓄力攻击: 追踪者 with 火焰追斩 or 连翻重斩, the two attacks it is about
 if(flag==beastChewFlag&&Has(actor,1262501u))return 0u;   // 大狗嚼嚼嚼: with 玛莲妮亚's 水鸟回旋 as the ultimate there is no beast
 if(flag==hawkFlag&&(!valid||U32(Read<U8>(Read<UP>(actor+0x5A0)+0xC7))-1u>=10u))return 0u;
 if(flag==hpSkillFlag&&(!valid||!SkillRoute(actor)))return 0u;
 // Once-only rows (owned effect = the item itself) also count an unopened local reward offering it. Tier and
 // capped-repeat families (owned effect = a cap/next marker) stay repeatable and never read pending rewards.
 //护符皮带's row waits for the second marker 8976221, which only the choice lookup (PersonalTierLookupHook) gives;
 // 质变 draws were never checked to pass it, so they keep the once-only answer (held 8976220 -> not offered).
 const bool scarabOnce=rule->item==TalismanScarab&&TransmutationLot(generationLot);
 const U32 ownedEffect=scarabOnce?rule->item:rule->ownedEffect;
 const bool onceOnly=ownedEffect==rule->item&&personal_tier::Family(rule->item)<0;
 const bool owned=valid&&Has(actor,ownedEffect),pending=valid&&onceOnly&&!owned&&pending_rewards::Holds(rule->item);
 const bool result=Evaluate(flag,valid,[&](U32 id){return Has(actor,id==rule->ownedEffect?ownedEffect:id)||(pending&&id==rule->ownedEffect);},[&](U32 id){return originalFlag(manager,id);});
 if(pending&&pending_rewards::reports.fetch_add(1,std::memory_order_relaxed)<200)Log("PENDING_REWARD_HELD|lot=%u|flag=%u|item=%u|allowed=%d",generationLot,flag,rule->item,result?1:0);
 // the former REWARD_CHOICE_ELIGIBILITY_V2 was an AsyncLog Observation event, dropped in every build, so no player
 // pack ever said why a once-only card (夏波莉莉之祸 8976210, 腐败眷属的命运 8700002…) came back in a later orb. Inside the
 // local player's own three-choice orbs (NativeChoiceReward: 苦行, 大器晚成, Abyss…), the once-only verdict under a logged name,
 // with the pending scan it used (records / goods = the unopened local choices it saw). Read only.
 if(onceOnly&&recipientScope.thread==static_cast<LONG>(GetCurrentThreadId())&&orbChoiceReports.fetch_add(1,std::memory_order_relaxed)<600)
  Log("ORB_ONCE_ELIGIBILITY|orb=%u|lot=%u|flag=%u|item=%u|valid=%d|owned=%d|pending=%d|allowed=%d|scan=%d|records=%u|goods=%u",
   recipientScope.lot,generationLot,flag,rule->item,valid?1:0,owned?1:0,pending?1:0,result?1:0,
   pending_rewards::state.active?1:0,pending_rewards::state.records,pending_rewards::state.count);
 return result?1u:0u; // Native callers test EAX, not just AL.
}
U32 __fastcall RewardEligibilityFlagHook(void* manager,U32 flag) {
 const U32 allowed=ReadRewardInclusion(manager,flag);
 if(!allowed)reward_eligibility::once::Block(flag);
 return allowed;
}
#include "OnceMenu.h"
UP __fastcall RewardAcquisitionFlagHook(void* manager,const U32* id,bool enabled,const void* detail,bool a,bool b) {
 using namespace reward_eligibility;
 const U32 raw=Read<U32>(reinterpret_cast<UP>(id),0xFFFFFFFFu);

 if(pack_v1::Flag(raw)||ResolveFlag(raw)||raw==19539904u||raw==maleniaResolveFlag||raw==maleniaSkillUseFlag||quest_policy::CardFlag(raw)||raw==quest_jiahao::CardFlag||raw==quest_master::Flag||raw==weaponMasterFlag||raw==blackKnifeOathFlag||raw==levelDownFlag||recluse_latent::IsVirtualFlag(raw)||ab10_policy::CardFlag(raw)||ab10_policy::RowFlag(raw)){
  const U32 noStoredFlag=0;
  return originalSetter(manager,&noStoredFlag,enabled,detail,a,b);
 }
 if(reward_eligibility_extensions::Find(raw)){
  const U32 noStoredFlag=0;
  return originalSetter(manager,&noStoredFlag,enabled,detail,a,b);
 }

 if(const Rule* rule=FindRule(raw)){
  const U32 original=rule->originalFlag;
  // The normal setter already treats flag0 as no-op. Preserve all original
  // acquisition/temporary-roll flag semantics; virtual IDs are NEVER stored.
  return originalSetter(manager,&original,enabled,detail,a,b);
 }
 return originalSetter(manager,id,enabled,detail,a,b);
}
UP ScopedGenerate(void* context,int mode,bool allow,void* option,int index,UP actor,U32 site,U32 slot) {
 const UP previous=reward_eligibility::recipient;const U32 oldLot=reward_eligibility::generationLot;
 reward_eligibility::recipient=actor;reward_eligibility::generationLot=Read<U32>(reinterpret_cast<UP>(context),0xFFFFFFFFu);
 const U32 traceKey=reward_eligibility::generationLot;reward_route_trace::Record("generate_begin",traceKey,reinterpret_cast<UP>(context),actor,static_cast<UP>(index));
 const auto savedPending=reward_eligibility::pending_rewards::state;
 reward_eligibility::pending_rewards::Collect(actor);
 const auto& scan=reward_eligibility::pending_rewards::state;
 if(scan.active&&reward_eligibility::pendingScanReports.fetch_add(1,std::memory_order_relaxed)<200)
  Log("PENDING_REWARD_SCAN|lot=%u|local_records=%u|other_records=%u|goods=%u",traceKey,scan.records,scan.foreign,scan.count);
 school_odds::Frame schoolOdds{};
 style::Frame lean{};
 reward_eligibility::once::Draw drawing{};drawing.site=site;
 UP result{};
 reward_eligibility::once::equipment::Enter();
 __try {
 {const bool valid=reward_eligibility::ValidRecipient(actor);
  school_odds::Apply(actor,valid,[&](U32 id){return reward_eligibility::Has(actor,id);},traceKey,schoolOdds);
  style::Level level{};const int source=valid?style::Of(actor,level):0;
  style::Apply(level,valid?reward_eligibility::HeldAgain(actor):0u,traceKey,source,lean);}

 namespace route=reward_eligibility::once;
 drawing.batch.player=actor;drawing.batch.slot=slot;drawing.batch.lot=traceKey%100000000u;
 auto* parent=route::draw;route::draw=&drawing;
 const auto sword=reward_eligibility::SwordEligibility(actor);
 const auto* oldSword=reward_eligibility::swordDraw;reward_eligibility::swordDraw=&sword;
 draw_sword::Report(sword,traceKey,slot);
 __try {result=Fn<reward_eligibility::GenerateFn>(0x56ABB0)(context,mode,allow,option,index);}
 __finally {reward_eligibility::swordDraw=oldSword;route::draw=parent;style::Restore(lean);school_odds::Restore(schoolOdds);reward_eligibility::recipient=previous;reward_eligibility::generationLot=oldLot;reward_eligibility::pending_rewards::state=savedPending;}
 } __finally {reward_eligibility::once::equipment::Leave();}
 namespace route=reward_eligibility::once;
 if(site==route::Enemy||site==route::Object){
  route::generated=drawing.batch;
  route::equipment::CaptureResult(reinterpret_cast<UP>(context),site,schoolOdds.appliedMask,
    // F6 panel rewards carry a rewrite hook but no expected count, and Bind still compares the
    // inserted item. Workbench requests (one built item, template rows poked) are never replayed.
    !mode&&allow&&!option&&index==-1&&(!core_services::activeRequest||!core_services::activeRequest->rewrite||
    !core_services::activeRequest->expectedCount));
 }
 // Direct grants do not use a list node. Identify their selected stack records:
 // 573399 ctx=rbp-8, 5733DD packet=rbp+70; 581885 ctx=rsp+50, 5818C1 packet=rsp+90.
 if(site==route::Direct||site==route::Award)
  route::grant={reinterpret_cast<UP>(context)+(site==route::Direct?0x80u:0x48u),site,traceKey};
 reward_route_trace::Record("generate_return",traceKey,reinterpret_cast<UP>(context),actor,result);
 if(reward_eligibility::watchLot&&traceKey==reward_eligibility::watchLot)reward_eligibility::watchCount=Read<U32>(reinterpret_cast<UP>(context)+0x14);
 if(reward_eligibility::TransmutationLot(traceKey)&&reward_eligibility::transmutationReports.fetch_add(1,std::memory_order_relaxed)<600){
  // 0x5732F0 reads the result the same way: count at context+0x14, first generated entry via context+0x18.
  const UP ctx=reinterpret_cast<UP>(context);const U32 count=Read<U32>(ctx+0x14);const UP first=Read<UP>(ctx+0x18);
  Log("TRANSMUTATION_DRAW|lot=%u|recipient=%p|valid=%d|count=%u|item=%08x",traceKey,reinterpret_cast<void*>(actor),reward_eligibility::ValidRecipient(actor)?1:0,count,count&&first?Read<U32>(first):0u);
 }
 return result;
}
UP __fastcall RecipientRewardGenerate(void* context,int mode,bool allow,void* option,int index,UP actor) {
 return ScopedGenerate(context,mode,allow,option,index,actor,reward_eligibility::once::Enemy,0);
}
template<U32 Site> UP __fastcall FactoryGenerate(void* context,int mode,bool allow,void* option,int index,UP actor,U32 slot) {
 // Both native loops use the unfolded R14D for 5197E0. In solo PGD+8 can be
 // zero while the loop starts at one. Never substitute for a different slot.
 if(!actor&&slot&&slot==LocalSlot(LocalData()))actor=LocalPlayer();
 return ScopedGenerate(context,mode,allow,option,index,actor,Site,slot);
}
UP __fastcall LocalRewardGenerate(void* context,int mode,bool allow,void* option,int index) {
 const UP actor=LocalData()?LocalPlayer():0;
 const U32 site=U32(reinterpret_cast<UP>(_ReturnAddress())-imageBase-5);
 return ScopedGenerate(context,mode,allow,option,index,actor,site,LocalSlot(LocalData()));
}
Code RecipientGenerationRelay(UP callback,bool withSlot=false) {
 // Entry RSP is 8 mod16. Reserve aligned shadow space + three stack arguments.
 // BOTH factories retain current recipient PlayerIns (5197E0) in RSI:
 // 576Axx ->576B3E and 581C83->581C88->581CF1, passed to 56ACF0 as well.
 Code c;c.bytes({0x48,0x83,0xEC,0x38,0x8B,0x44,0x24,0x60,0x89,0x44,0x24,0x20,0x48,0x89,0x74,0x24,0x28});
 if(withSlot)c.bytes({0x44,0x89,0x74,0x24,0x30}); // arg7 = R14D, before owner folding
 c.bytes({0x48,0xB8});c.u64(callback);c.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x38,0xC3});return c;
}
#include "RewardEligibilityEntry.h"
bool AddRewardEligibilityPatches(U8* memory,UP start,std::vector<Patch>& patches) {
 for(const auto& site:local_eligibility_abi::additionalLocalSites)if(!ExactGuard(site.callRva,site.call.data(),site.call.size())||!ExactGuard(site.ownerRva,site.owner.data(),site.ownerLength)){Log("LOCAL_REWARD_ELIGIBILITY_REJECT|rva=%X|local_owner_ABI_changed|no_patch",site.callRva);return false;}
 if(!ExactGuard(reward_eligibility::secondaryGenerationRva,reward_eligibility::secondaryGenerationBytes.data(),reward_eligibility::secondaryGenerationBytes.size())){Log("REWARD_ELIGIBILITY_SKIPPED|secondary_factory_ABI_mismatch");return false;}
 if(!ExactGuard(fate_native_abi::generationCallRva,fate_native_abi::generationCallBytes.data(),fate_native_abi::generationCallBytes.size())){
  Log("REWARD_ELIGIBILITY_REJECT|generation_call_ABI|no_patch");return false;
 }
 Patch fp,setter;
 if(!reward_eligibility_entry::Prepare(fate_native_abi::flagRva,fate_native_abi::flagBytes,memory+0x2200,start+0x2300,fp)
  ||!reward_eligibility_entry::Prepare(reward_eligibility::setterRva,reward_eligibility::setterBytes,memory+0x2500,start+0x2600,setter))return false;
 reward_eligibility::originalFlag=reinterpret_cast<reward_eligibility::FlagFn>(start+0x2200);
 reward_eligibility::originalSetter=reinterpret_cast<reward_eligibility::SetterFn>(start+0x2500);
 Code flag;flag.absolute(reinterpret_cast<UP>(&RewardEligibilityFlagHook));memcpy(memory+0x2300,flag.b.data(),flag.b.size());
 Code setterRelay;setterRelay.absolute(reinterpret_cast<UP>(&RewardAcquisitionFlagHook));memcpy(memory+0x2600,setterRelay.b.data(),setterRelay.b.size());
 if(!reward_eligibility::once::Install(memory,start,patches))return false;
 auto objectRelay=RecipientGenerationRelay(reinterpret_cast<UP>(&FactoryGenerate<reward_eligibility::once::Object>),true);
 memcpy(memory+0x2440,objectRelay.b.data(),objectRelay.b.size());
 auto relay=RecipientGenerationRelay(reinterpret_cast<UP>(&FactoryGenerate<reward_eligibility::once::Enemy>),true);memcpy(memory+0x2400,relay.b.data(),relay.b.size());auto call=JumpPatch(imageBase+fate_native_abi::generationCallRva,fate_native_abi::generationCallBytes.data(),5,start+0x2400);if(!call.address)return false;call.after[0]=0xE8;
 auto secondary=JumpPatch(imageBase+reward_eligibility::secondaryGenerationRva,reward_eligibility::secondaryGenerationBytes.data(),5,start+0x2440);if(!secondary.address)return false;secondary.after[0]=0xE8;
 // Callsite and native local-PGD provenance are separately guarded.
 if(ExactGuard(local_eligibility_abi::probeRva,local_eligibility_abi::probeBytes.data(),5)
   &&ExactGuard(local_eligibility_abi::materializeRva,local_eligibility_abi::materializeBytes.data(),5)
   &&ExactGuard(local_eligibility_abi::probeOwnerRva,local_eligibility_abi::probeOwnerBytes.data(),local_eligibility_abi::probeOwnerBytes.size())
   &&ExactGuard(local_eligibility_abi::materializeOwnerRva,local_eligibility_abi::materializeOwnerBytes.data(),local_eligibility_abi::materializeOwnerBytes.size())) {
  Code localRelay;localRelay.absolute(reinterpret_cast<UP>(&LocalRewardGenerate));memcpy(memory+0x6800,localRelay.b.data(),localRelay.b.size());
  auto probe=JumpPatch(imageBase+local_eligibility_abi::probeRva,local_eligibility_abi::probeBytes.data(),5,start+0x6800);
  auto materialize=JumpPatch(imageBase+local_eligibility_abi::materializeRva,local_eligibility_abi::materializeBytes.data(),5,start+0x6800);
  if(!probe.address||!materialize.address)return false;
  probe.after[0]=materialize.after[0]=0xE8;patches.push_back(probe);patches.push_back(materialize);
  for(const auto& site:local_eligibility_abi::additionalLocalSites){auto patch=JumpPatch(imageBase+site.callRva,site.call.data(),site.call.size(),start+0x6800);if(!patch.address)return false;patch.after[0]=0xE8;patches.push_back(patch);}
  Log("LOCAL_REWARD_ELIGIBILITY_READY|local_paths=5|probe_materializer_and_three_local_awards|actual_local_PGD|live_or_saved_roots|no_weight_or_network_write");
 }else Log("LOCAL_REWARD_ELIGIBILITY_SKIPPED|local_caller_ABI_changed|early_recipient_filter_retained");
 patches.push_back(fp);patches.push_back(call);patches.push_back(secondary);patches.push_back(setter);Log("REWARD_ELIGIBILITY_PREPARED_V3|rules=%zu|native_recipient_factories=2|ItemTable_inclusion_AND_not_owned|native_branch_verified|no_global_flag_write|installation_pending",reward_eligibility::rules.size());return true;
}
