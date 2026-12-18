//Offline, exact-build Nightreign extension for the x64 game.
// Cooperates with the unchanged accepted StoneCount provider; owns reward/menu transactions.
// Gameplay providers and caller-driven local reward services; no UI, catalogs or diagnostic command engine.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <tlhelp32.h>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <array>
#include <vector>
#include <atomic>
#include <algorithm>
#include "AsyncLog.h"
#include "NativeAbi.generated.h"
#include "SelectionAbi.generated.h"
using U8=std::uint8_t;using U32=std::uint32_t;using UP=std::uintptr_t;
void TickTalismanPouch(UP data,UP player,bool canDrop) noexcept;
void TickFateSignals(UP player) noexcept;
namespace ironeye_poison {void Tick(UP player) noexcept;void ExplicitlyRemoved(UP player) noexcept;}
namespace undertaker_blink {void Tick(UP player,std::uint64_t now) noexcept;}
namespace undertaker_ult_iframes {void Tick(UP player) noexcept;}
namespace private_trance {void AwakenTick(UP player) noexcept;void GroundTick(UP player) noexcept;}
void TickRaiderHitRock(UP player) noexcept;
namespace raider_rock {void AfterFlight(UP,int) noexcept;}
namespace raider_rock {bool Birth(UP body,int fx) noexcept;}
void GlintReturnPassBirth(UP body,int fx) noexcept;
void TickSinnerInvasion() noexcept;   // SinnerInvasion.h (Abyss sinner invasion, moved from the test runtime)
namespace relic_sys {void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // RelicSystem.h (遗物大改)
namespace merchant_sell {void Watch(std::uint64_t now) noexcept;}   // MerchantSell.h (who closed the sale menu)
namespace training_ground {void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // TrainingGround.h (训练场)
namespace recluse_latent {void HubReset() noexcept;void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // RecluseLatent.h
namespace recluse_tree {void WatchClones(UP player) noexcept;void Tick(UP player,std::uint64_t now) noexcept;}   // RecluseTree.h (隐士 天赋树)
#include "EffectApplyInterop.h"
#include "LocalRewardKinds.h"
#include "ReedsRewardOnce.h"
constexpr U32 Stone=10102,Forge=8972080,Energy=8976080;
constexpr U32 PackedStone=0x40002776u;
HMODULE moduleHandle{};UP imageBase{};
std::atomic<bool> installed{},ready{},faulted{};
std::atomic<UP> readyData{};
std::atomic<UP> readyPlayer{};   // 记录: the player LOCAL_READY settled on
std::atomic<int> stoneRequests{};
std::atomic<bool> stoneFaulted{};
thread_local bool passiveChoiceActive{};
std::atomic<unsigned> fixtureNotifications{};
SRWLOCK queueLock=SRWLOCK_INIT;
struct alignas(16) RecipientScope {volatile LONG thread{};U32 lotAuthorized{};UP player{};U32 lot{};U32 recipient{};U32 clientPermit{},clientEntered{};};
RecipientScope recipientScope{};
volatile LONG clientDuplicateRewardSkips{};   // SixPlayerReward.h: kill rewards players 4..6 did not generate
static_assert(sizeof(RecipientScope)==32 && offsetof(RecipientScope,clientPermit)==24);
std::atomic<U32> localSlotLimit{3};
UP sixPlayerNrscBase{};
struct RewardRequest {UP ownerData{};U32 ability{},recipient{};std::uint64_t sequence{};bool passive{};std::uint64_t chosenAt{};U32 masterStages{};};
std::array<RewardRequest,32> requests{};unsigned queueHead{},queueSize{};std::atomic<std::uint64_t> sequence{};
thread_local unsigned inventoryDepth{};
using AddFn=UP(__fastcall*)(void*,void*,int,bool,bool,bool);
using ChangeFn=UP(__fastcall*)(void*,int,int,bool);
using UpdateFn=void(__fastcall*)(void*);
AddFn originalAdd{};ChangeFn originalChange{};UpdateFn originalUpdate{};
#define ELDENNR_ASYNC_LOG
#include "../common/NativeContext.h"
#include "RunRecord.h"   // 记录: fed by the inventory and 潜在能力 hooks below; RunRecord.inc after MerchantSell.h
// 记录: the local inventory of a settled player (not the roundtable load rebuilding it)
bool RecordOwner(UP inventory) noexcept {const UP data=LocalData();return ready.load(std::memory_order_acquire)&&data&&readyData.load()==data&&
 readyPlayer.load()==LocalPlayer()&&inventory==data+0x1D8;}
int CountRaw(UP data,U32 id) {
 auto list=Fn<UP(__fastcall*)(void*)>(abi::inventoryListRva)(reinterpret_cast<void*>(data+0x1D8));
 U32 packed=0x40000000u|id;return list?Fn<int(__fastcall*)(void*,const U32*)>(abi::inventoryCountRva)(reinterpret_cast<void*>(list),&packed):-1;
}
int Count(UP data,U32 id) noexcept {if(!data||data!=LocalData())return -1;__try{return CountRaw(data,id);}__except(EXCEPTION_EXECUTE_HANDLER){return -1;}}
bool ChangeOne(UP data,U32 id) noexcept {
 if(data!=LocalData())return false;auto before=Count(data,id);if(before<1)return false;
 __try{Fn<void(__fastcall*)(int,int,int)>(abi::itemQuantityChangeRva)(static_cast<int>(selection_abi::goodsCategoryBits),static_cast<int>(id),-1);}__except(EXCEPTION_EXECUTE_HANDLER){Log("DEBIT_EXCEPTION|goods=%u|no_retry",id);faulted=true;return false;}
 auto after=Count(data,id);Log("DEBIT_READBACK|goods=%u|before=%d|after=%d",id,before,after);return after==before-1;
}
UP __fastcall AddHook(void* inventory,void* item,int amount,bool a,bool b,bool c) {
 const bool top=inventoryDepth++==0;
 const auto result=originalAdd(inventory,item,amount,a,b,c);--inventoryDepth;
 // 记录: the entry it went into (the return, -1 none)
 if(top&&amount>0&&static_cast<int>(result)>=0&&run_record::Recording()&&RecordOwner(reinterpret_cast<UP>(inventory)))
  run_record::Got(run_record::ItemAt(reinterpret_cast<UP>(inventory),static_cast<int>(result)),amount);
 return result;
}
UP __fastcall ChangeHook(void* inventory,int index,int amount,bool a) {
 const bool top=inventoryDepth++==0;
 // 记录: what the entry holds before it changes (it may go)
 const U32 recorded=top&&amount!=0&&run_record::Recording()&&RecordOwner(reinterpret_cast<UP>(inventory))?run_record::ItemAt(reinterpret_cast<UP>(inventory),index):0xFFFFFFFFu;
 const auto result=originalChange(inventory,index,amount,a);--inventoryDepth;
 if(recorded!=0xFFFFFFFFu){if(amount>0)run_record::Got(recorded,amount);else run_record::Lost(recorded,-amount);}
 return result;
}
// GoodsType11 is committed by the game's passive pickup branch, not by an inventory delta.
// The relay supplies the original selected record (RDI) without changing the game's arguments.
#include "RepeatAbilityChoice.h"

#include "AbilityRootRecovery.h"
#include "PersonalTierSelection.h"
namespace quest::master {
 U32 StartStages() noexcept;
 void Pick(UP player,U32 effect) noexcept;
}
// A committed master can leave the native list before TickReward creates the private choice.
bool QuestMasterQueued(UP actor) noexcept {
 if(!actor||actor!=LocalPlayer())return false;
 const UP data=LocalData();const U32 slot=LocalSlot(data);bool queued=false;
 AcquireSRWLockShared(&queueLock);
 for(unsigned i=0;i<queueSize;++i){
  const auto& r=requests[(queueHead+i)%requests.size()];
  if(r.ability==quest_master::Card&&r.ownerData==data&&r.recipient==slot){queued=true;break;}
 }
 ReleaseSRWLockShared(&queueLock);return queued;
}
void EnqueuePassive(UP player,U32 effect,U32 selectedItem,unsigned quantity) noexcept {
 if(!IsChoiceService(effect)||selectedItem!=(selection_abi::goodsCategoryBits|effect)||quantity==0)return;
 auto data=LocalData();auto slot=LocalSlot(data);
 if(!installed.load()||faulted.load()||!data||player!=LocalPlayer()||!slot){Log("PASSIVE_CHOICE_NOT_READY|effect=%u|raw_slot=%d|supported_slots=%u|no_replay",effect,Read<int>(data+8,-1),localSlotLimit.load());return;}
 const U32 stages=effect==quest_master::Card?quest::master::StartStages():0u;
 // Application may become visible on the next game update. Queue only this real choice; never infer one from a later effect refresh.
 AcquireSRWLockExclusive(&queueLock);
 if(effect==ReedsFate&&reeds_once::Pending(requests,queueHead,queueSize,data,slot)){ReleaseSRWLockExclusive(&queueLock);Log("REEDS_ONCE_PENDING_DUPLICATE|slot=%u|no_second_reward",slot);return;}
 if(queueSize==requests.size()){ReleaseSRWLockExclusive(&queueLock);Log("PASSIVE_CHOICE_QUEUE_FULL|effect=%u",effect);return;}
 auto& request=requests[(queueHead+queueSize)%requests.size()];request={data,effect,slot,++sequence,true,GetTickCount64(),stages};++queueSize;
 if(effect==quest_master::Card)Log("PASSIVE_CHOICE_COMMITTED|tx=%llu|ability=%u|slot=%u|inventory_token_required=0|master_stages=%u",request.sequence,effect,slot,stages);
 else Log("PASSIVE_CHOICE_COMMITTED|tx=%llu|ability=%u|slot=%u|inventory_token_required=0",request.sequence,effect,slot);
 ReleaseSRWLockExclusive(&queueLock);
}
namespace ironeye_poison {void Acquired(UP player,UP data,U32 effect,U32 item,unsigned quantity,bool nested) noexcept;}
namespace relic_sys{void OrbPicked() noexcept;namespace ab10{void MimicStart(UP player,U32 role) noexcept;}}   // ab10: 质变：仿身 (AbilityBatch10.inc) // 遗物大改: 大器晚成 runes per 潜在能力 pick (RelicSystem.h)
namespace reward_eligibility::once {
 void Second(UP player,U32 effect,U32 packed,unsigned qty,UP record) noexcept;
 void Bind(UP manager,UP before,UP packet) noexcept;
 void Attach(UP n) noexcept;
 void BeforeMenu(UP manager,UP selected) noexcept;
}
UP __fastcall PassiveChoiceHook(void* player,int effect,bool option,const void* selected) {
 const UP poisonAcquisitionData=LocalData();
 const U32 item=Read<U32>(reinterpret_cast<UP>(selected),0xFFFFFFFFu);
 const auto quantity=Read<std::uint16_t>(reinterpret_cast<UP>(selected)+0x48);
 const bool scarabOwned=(effect==static_cast<int>(TalismanScarab)&&HasAbility(reinterpret_cast<UP>(player),TalismanScarab))
  ||(effect==static_cast<int>(TalismanScarabSecond)&&HasAbility(reinterpret_cast<UP>(player),TalismanScarabSecond));
 const bool reedsOwned=effect==static_cast<int>(ReedsFate)&&HasAbility(reinterpret_cast<UP>(player),ReedsFate);
 const bool nested=passiveChoiceActive;
 if(!nested)reward_eligibility::once::Second(reinterpret_cast<UP>(player),U32(effect),item,quantity,reinterpret_cast<UP>(selected));
 // A delayed, already-open choice cannot commit a second copy or a second record.
 if(effect==8972260&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8972260u)||ability_roots::Selected(reinterpret_cast<UP>(player),8972260u)))return 0;
 passiveChoiceActive=true;
 const auto result=Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(player,effect,option);
 passiveChoiceActive=nested;
 if(!nested)relic_sys::OrbPicked();
 ability_roots::Acquired(reinterpret_cast<UP>(player),static_cast<U32>(effect),item,quantity,nested);
 ironeye_poison::Acquired(reinterpret_cast<UP>(player),poisonAcquisitionData,static_cast<U32>(effect),item,quantity,nested);
 if(!nested&&quantity&&item==(selection_abi::goodsCategoryBits|static_cast<U32>(effect)))
  quest::master::Pick(reinterpret_cast<UP>(player),static_cast<U32>(effect));
 if(!nested&&!scarabOwned&&!reedsOwned)EnqueuePassive(reinterpret_cast<UP>(player),static_cast<U32>(effect),item,quantity);
 if(!nested&&reinterpret_cast<UP>(player)==LocalPlayer())run_record::Power(item,quantity?quantity:1);   // 记录
 return result;
}
std::atomic<UP> stoneRequestData{},stoneRequestPlayer{};
std::atomic<U32> stoneRequestRole{};
std::atomic<std::uint64_t> stoneRequestAt{};
void StoneUseNotification() noexcept {
#ifdef NATIVE_SELFTEST
 ++fixtureNotifications;
#endif
 if(!installed.load(std::memory_order_acquire)||faulted.load()||stoneFaulted.load())return;
 const UP data=LocalData(),player=LocalPlayer();const U32 role=LocalSlot(data);
 if(!data||!player||!role){Log("STONE_REQUEST_REJECT|missing_local_identity|no_debit");return;}
 int empty=0;if(!stoneRequests.compare_exchange_strong(empty,-1))return;
 stoneRequestData=data;stoneRequestPlayer=player;stoneRequestRole=role;stoneRequestAt=GetTickCount64();
 stoneRequests.store(1,std::memory_order_release);
 Log("STONE_USE_REQUEST|slot=%u|ready=%d|identity_bound|automatic_deduction_exempt",role,ready.load()?1:0);
}

#include "../common/NativeMenuState.h"
enum class StoneStage {Idle,Opening,Open,Closing,DebitPending,DebitDone};
struct StoneTransaction {StoneStage stage{StoneStage::Idle};U32 ownerThread{};UP owner{};U32 role{},padding2{};std::uint64_t serial{},start{},last{};bool sawFalse{},success{},completionSeen{};U8 padding3[13]{};MenuState menu{};UP menuInstance{},ownerPlayer{};int debitBefore{};};
StoneTransaction stone{};
bool NativeMenuOpen(MenuState* m) {return Fn<bool(__fastcall*)(void*,int)>(abi::menuStatusRva)(m,44);}
bool NativeSuccess(){return Fn<bool(__fastcall*)(int)>(abi::menuSuccessRva)(8);}
#include "ForgeQuota.h"
void EndStone(const char* outcome) {
 // Native menu close is GLOBAL. It is safe only while BOTH native token parts
 // still identify our own view. Never close a replacement NPC/reward menu.
 if(OwnsStoneMenuToken())Fn<void(__fastcall*)(void*)>(abi::menuCloseRva)(&stone.menu);
 Log("STONE_END|tx=%llu|slot=%u|outcome=%s|success=%d",stone.serial,stone.role,outcome,stone.success?1:0);
 stone={};stoneRequestAt=0;stoneRequestData=0;stoneRequestPlayer=0;stoneRequestRole=0;stoneRequests.store(0,std::memory_order_release);
}
bool ConfirmStoneDebit(UP data,std::uint64_t now) {
 const int count=Count(data,Stone);
 if(stone.debitBefore>0&&count==stone.debitBefore-1){
  stone.stage=StoneStage::DebitDone;
  Log("STONE_SUCCESS_COMMITTED|tx=%llu|exactly_one_consumed|delayed_readback_supported",stone.serial);return true;
 }
 if(now>=stone.last&&now-stone.last>=10000){
  Log("STONE_DEBIT_WAIT|tx=%llu|before=%d|now=%d|submitted_once|no_resubmit|other_rewards_enabled",stone.serial,stone.debitBefore,count);stone.last=now;
 }
 return false;
}
void TickStone(UP data,U32 role,std::uint64_t now) {
 if(stone.stage==StoneStage::Idle) {
  if(stoneFaulted.load()){stoneRequests=0;return;}
  if(stoneRequests.load(std::memory_order_acquire)!=1)return;
  const auto at=stoneRequestAt.load();
  if(at&&(stoneRequestData.load()!=data||stoneRequestPlayer.load()!=LocalPlayer()||stoneRequestRole.load()!=role)){
   EndStone("REQUEST_IDENTITY_CHANGED_NO_DEBIT");return;
  }
  if(at&&now>=at&&now-at>30000){EndStone("REQUEST_EXPIRED_NO_DEBIT");return;}
  if(Count(data,Stone)<1){EndStone("NO_STONE_NO_DEBIT");return;}
  if(AnyNativeMenuOpen())return;
  stone.ownerThread=GetCurrentThreadId();stone.owner=data;stone.ownerPlayer=LocalPlayer();stone.role=role;
  stone.serial=++sequence;stone.start=now;stone.stage=StoneStage::Opening;
  Fn<void(__fastcall*)(void*)>(abi::menuOpenRva)(&stone.menu);
  stone.menuInstance=stone.menu.handle[0];
  Log("STONE_OPEN_REQUEST|tx=%llu|slot=%u|count=%d|token=%p",stone.serial,role,Count(data,Stone),reinterpret_cast<void*>(stone.menuInstance));
  if(!stone.menu.handle[0])EndStone("OPEN_NO_NATIVE_HANDLE_NO_DEBIT");
  return;
 }
 if(stone.owner!=data||stone.role!=role||stone.ownerPlayer!=LocalPlayer()){
  // An unconfirmed already-submitted debit must NEVER be automatically replayed.
  if(stone.stage==StoneStage::DebitPending)stoneFaulted=true;
  EndStone("OWNER_CHANGED_NO_REPLAY");return;
 }
 if(stone.stage==StoneStage::DebitPending){
  if(!ConfirmStoneDebit(data,now))return;
 }
 const bool globalOpen=NativeMenuOpen(&stone.menu);
 const bool owned=OwnsStoneMenuToken();const bool opened=globalOpen&&owned;
 // The exact native completion hook may run before our next menu-update poll,
 // or the view may close between polls. Its token-bound witness survives both.
 bool success=stone.completionSeen||(opened&&NativeSuccess());
 if(stone.stage==StoneStage::Opening&&!stone.completionSeen){
  if(opened){stone.stage=StoneStage::Open;stone.sawFalse=!success;Log("STONE_MENU_OPEN_ACK|tx=%llu|fresh_success_reset=%d|exact_token=1",stone.serial,stone.sawFalse?1:0);}
  else if(ActiveMenuInstance()&&!owned)EndStone("OPEN_SUPERSEDED_NO_DEBIT");
  else if(now>=stone.start&&now-stone.start>30000)EndStone("OPEN_NOT_ACKNOWLEDGED_NO_DEBIT");
  return;
 }
 if(stone.stage==StoneStage::Open||stone.stage==StoneStage::Opening){
  if(!success&&opened)stone.sawFalse=true;
  if(success&&(stone.completionSeen||stone.sawFalse)&&!stone.success){
   stone.success=true;stone.stage=StoneStage::Closing;
   Log("STONE_UPGRADE_SUCCESS_ACK|tx=%llu|latched=%d",stone.serial,stone.completionSeen?1:0);
   if(owned)Fn<void(__fastcall*)(void*)>(abi::menuCloseRva)(&stone.menu);
   stone.debitBefore=Count(data,Stone);stone.last=now;stone.stage=StoneStage::DebitPending;
   if(stone.debitBefore<1){stoneFaulted=true;EndStone("DEBIT_INPUT_UNVERIFIED_NO_REPEAT");return;}
   // Submit exactly once. A delayed count update is not a permanent fault and
   // not permission to submit again. Other reward transactions remain enabled.
   bool submitted=false;
   __try{Fn<void(__fastcall*)(int,int,int)>(abi::itemQuantityChangeRva)(static_cast<int>(selection_abi::goodsCategoryBits),static_cast<int>(Stone),-1);submitted=true;}
   __except(EXCEPTION_EXECUTE_HANDLER){Log("STONE_DEBIT_EXCEPTION|no_retry|other_rewards_enabled");}
   if(!submitted){stoneFaulted=true;EndStone("DEBIT_EXCEPTION_NO_REPEAT");return;}
   ConfirmStoneDebit(data,now);return;
  }
  if(!opened){EndStone("CANCEL_OR_REPLACED_MENU_NO_DEBIT");return;}
 }
 if(stone.stage==StoneStage::DebitDone&&!owned)EndStone("SUCCESS_ONE_CONSUMED");
}

bool TakeRequest(RewardRequest& request) noexcept {
 AcquireSRWLockExclusive(&queueLock);bool has=queueSize!=0;
 if(has){request=requests[queueHead];queueHead=(queueHead+1)%requests.size();--queueSize;}
 ReleaseSRWLockExclusive(&queueLock);return has;
}
// The fifth factory argument is NOT a generic private/shared flag.
// Native 576B90/576CCD maps it to packet+AA bit6; 572C1A rejects invisible packets.
#include "PrivateRewardRuntime.h"
constexpr bool kShowRewardOrb=true;
void TraceRewardRecords(UP manager,UP previousHead,UP player,U32 role) noexcept {
 const UP source=Read<UP>(player+8);UP node=Read<UP>(manager+0x58);unsigned records=0,visible=0,rootRenderObjects=0;
 for(unsigned limit=0;node&&node!=previousHead&&limit<64;++limit){
  const UP next=Read<UP>(node);if((Read<UP>(node+0x80)==source||(sixPlayerNrscBase&&Read<UP>(node+0x80)==source+UP(role)*100))&&(Read<U32>(node+0x78)&15)==2){
   const auto flags=Read<std::uint16_t>(node+0xCA);const U32 owner=(flags>>7)&3;const bool show=(flags&0x40)!=0;const bool grouped=Read<UP>(node+0x18)!=0;const bool render=Read<UP>(node+0xF0)!=0;
   ++records;if(show)++visible;if(!grouped&&render)++rootRenderObjects;
   Log("NATIVE_REWARD_RECORD|record=%u|slot=%u|owner=%u|visibility_bit=%d|group_parent=%d|render_object=%d|map=%08x",records,role,owner,show?1:0,grouped?1:0,render?1:0,Read<U32>(node+0x94));
  }if(next==node)break;node=next;
 }
 Log("NATIVE_REWARD_RECORDS|records=%u|visibility_enabled=%u|root_render_objects=%u|read_only_observation|screen_and_pickup_not_asserted",records,visible,rootRenderObjects);
}
void RegisterLocalRewardChain(UP root,U32 count,bool selection=false) noexcept;
bool MarkLocalRewardVisual();
bool NativeReward(UP player,U32 lot,U32 role) {
 auto manager=Read<UP>(imageBase+0x3C10B68);if(!manager)return false;
 if(!player||player!=LocalPlayer()||!role||role!=LocalSlot(LocalData())||(!IsLocalRewardLot(lot))){Log("REWARD_PREFLIGHT_REJECT|slot=%u|lot=%u|local_transaction_required",role,lot);return false;}
 privateInsert.created=0;privateInsert.rejected=0;privateGroup={};
 recipientScope.player=player;recipientScope.lot=lot;recipientScope.recipient=role;recipientScope.clientPermit=1;recipientScope.clientEntered=0;
 recipientScope.lotAuthorized=AuthorizedClientRewardLot(lot)?1u:0u;
 InterlockedExchange(&recipientScope.thread,static_cast<LONG>(GetCurrentThreadId()));
 using RewardFn=bool(__fastcall*)(void*,void*,int,bool,bool,bool,bool,const void*);
 const UP previousHead=Read<UP>(manager+0x58);
 bool accepted=false;
 __try {accepted=Fn<RewardFn>(abi::rewardFactoryRva)(reinterpret_cast<void*>(manager),reinterpret_cast<void*>(player),static_cast<int>(lot),false,kShowRewardOrb,true,false,nullptr);}
 __finally {InterlockedExchange(&recipientScope.thread,0);recipientScope.clientPermit=0;recipientScope.lotAuthorized=0;}
 Log("REWARD_ROUTE|slot=%u|lot=%u|scoped_client=%u|accepted=%d|nrsc_mapping_preserved=1",role,lot,recipientScope.clientEntered,accepted?1:0);
 if(privateInsert.created)TraceRewardRecords(manager,previousHead,player,role);
 Log("PRIVATE_REWARD_RESULT|slot=%u|lot=%u|factory_return=%d|created=%u|rejected=%u|network_dispatch=0|no_automatic_replay",role,lot,accepted?1:0,privateInsert.created,privateInsert.rejected);
 const bool complete=privateInsert.created==PrivateRewardCount(lot)&&CompletePrivateRewardGroup(PrivateRewardCount(lot));
 Log("PRIVATE_REWARD_GROUP_RESULT|slot=%u|lot=%u|choices=%u|single_group=%d|group_rejected=%u|screen_and_pickup=GAMEPLAY_PENDING",role,lot,privateGroup.count,complete?1:0,privateGroup.rejected);
 return complete;
}
bool NativeChoiceReward(UP player,U32 lot,U32 role,U32& created) {
 created=0;const auto manager=Read<UP>(imageBase+0x3C10B68);
 if(!manager||!player||player!=LocalPlayer()||!role||role!=LocalSlot(LocalData())||!(IsLocalRewardLot(lot)||IsAbyssRewardLot(lot)||core_services::ActiveLot(lot))){
  Log("CHOICE_PREFLIGHT_REJECT|slot=%u|lot=%u|local_transaction_required=1",role,lot);return false;
 }
 privateInsert.created=0;privateInsert.rejected=0;privateGroup={};
 recipientScope.player=player;recipientScope.lot=lot;recipientScope.recipient=role;recipientScope.clientPermit=1;recipientScope.clientEntered=0;
 recipientScope.lotAuthorized=AuthorizedClientRewardLot(lot)?1u:0u;
 InterlockedExchange(&recipientScope.thread,static_cast<LONG>(GetCurrentThreadId()));
 using RewardFn=bool(__fastcall*)(void*,void*,int,bool,bool,bool,bool,const void*);
 const UP previousHead=Read<UP>(manager+0x58);bool accepted=false;
 __try {accepted=Fn<RewardFn>(abi::rewardFactoryRva)(reinterpret_cast<void*>(manager),reinterpret_cast<void*>(player),static_cast<int>(lot),false,kShowRewardOrb,true,false,nullptr);}
 __finally {InterlockedExchange(&recipientScope.thread,0);recipientScope.clientPermit=0;recipientScope.lotAuthorized=0;}
 created=privateInsert.created;if(created)TraceRewardRecords(manager,previousHead,player,role);
 const U32 abyssExpected=core_services::ExpectedCount()?core_services::ExpectedCount():abyss_core_policy::ChoiceCount(lot);
 const bool complete=accepted&&created>0&&(!abyssExpected||created==abyssExpected)&&!privateInsert.rejected&&CompletePrivateRewardGroup(abyssExpected?abyssExpected:created);
 if(complete){RegisterLocalRewardChain(privateGroup.root,created,core_services::ForceSelection());
  if(IsAbyssRewardLot(lot)||lot==ab10_policy::MimicLot||lot==quest_master::Lot||core_services::WantRender()){const bool visual=MarkLocalRewardVisual();
   Log("LOCAL_NATIVE_ORB|lot=%u|choices=%u|visual=%u|native_renderer=1|no_factory_replay",lot,created,unsigned(visual));}}
 Log("LOCAL_NATIVE_CHOICE|slot=%u|lot=%u|packet_lot=%u|accepted=%d|created=%u|insert_rejected=%u|group=%u|group_rejected=%u|complete=%d",
  role,lot,ScopedRewardPacketLot(lot),accepted?1:0,created,privateInsert.rejected,privateGroup.count,privateGroup.rejected,complete?1:0);
 return complete;
}
#include "abyss_golden_seed.h"
#include "AbyssSeedQuantity.h"
#include "AbyssTalismanQuantity.h"
#include "AbyssTalismanReward.h"
#include "AbyssRewardBridge.h"
// Defined after AbyssFlagBridge.h: Abyss's hub flag 7599, -1 while unreadable.
int HubFlag() noexcept;
#include "LotteryTicket.h"
#include "QuestSystem.h"
void TickReward(UP data,UP player,U32 role) {
 if(stone.stage==StoneStage::Opening||stone.stage==StoneStage::Open||stone.stage==StoneStage::Closing||(stone.stage==StoneStage::Idle&&stoneRequests.load()))return;
 RewardRequest request;if(!TakeRequest(request))return;
 if(request.ownerData!=data||request.recipient!=role){Log("REWARD_OWNER_CHANGED|tx=%llu|token_retained|not_reassigned",request.sequence);return;}
 if(request.passive&&!HasAbility(player,request.ability)){
  // This is the same committed request, not a second award attempt. The native factory has not been called.
  if(GetTickCount64()-request.chosenAt>5000){Log("PASSIVE_EFFECT_TIMEOUT|tx=%llu|no_award_no_replay",request.sequence);return;}
  AcquireSRWLockExclusive(&queueLock);if(queueSize<requests.size()){requests[(queueHead+queueSize)%requests.size()]=request;++queueSize;}ReleaseSRWLockExclusive(&queueLock);return;
 }
 if(request.ability==TalismanScarab||request.ability==TalismanScarabSecond){
  // Two independent native pickups. A full inventory uses native overflow;
  // no shared three-choice group can discard the other half of this award.
  const bool pouch=NativeReward(player,89762200u,role);
  const bool talisman=NativeReward(player,89762210u,role);
  Log("TALISMAN_SCARAB_REWARD|tx=%llu|slot=%u|pick=%u|pouch_created=%d|talisman_created=%d|native_table=4000000|no_replay",request.sequence,role,request.ability==TalismanScarabSecond?2u:1u,pouch?1:0,talisman?1:0);return;
 }
 if(request.ability==ab10_policy::Mimic){Log("AB10_MIMIC_REWARD|tx=%llu|slot=%u",request.sequence,role);relic_sys::ab10::MimicStart(player,role);return;}   //  质变：仿身: two private choices
 if(request.ability==quest_master::Card){   //  任务大师: one private choice of the quest cards not yet taken (fewer choices when fewer qualify)
  U32 created=0;const bool ok=NativeChoiceReward(player,quest_master::Lot,role,created);
  if(ok)quest::master::Open(request,privateGroup.root,created);
  Log("QUEST_MASTER_REWARD|tx=%llu|slot=%u|lot=%u|choices=%u|complete=%d|no_replay",request.sequence,role,quest_master::Lot,created,ok?1:0);return;
 }
 const U32 lot=ChoiceServiceRewardLot(request.ability);
 const bool accepted=NativeReward(player,lot,role);
 Log("REWARD_NATIVE_RETURN|tx=%llu|slot=%u|lot=%u|accepted=%d|visual_confirmation=GAMEPLAY_PENDING",request.sequence,role,lot,accepted?1:0);
 if(!accepted){Log("REWARD_REJECTED|tx=%llu|token_retained|no_automatic_replay",request.sequence);return;}
}
#include "ResolveMaleniaRecovery.h"
#include "ResolveHoarahSkill.h"
#include "ResolveMohgBloodTrade.h"
void TickImpl() {
 if(!installed.load(std::memory_order_acquire)||faulted.load()){return;}
 static UP previousData{},previousPlayer{};static std::uint64_t stableSince{},lastTick{};
 const auto now=GetTickCount64();if(lastTick==now)return;lastTick=now;
 const UP data=LocalData(),player=LocalPlayer();const auto role=LocalSlot(data);
 {static LONG loggedSkips{};const LONG skips=clientDuplicateRewardSkips;
  if(skips!=loggedSkips){if(loggedSkips<20||skips/50!=loggedSkips/50)Log("CLIENT_KILL_REWARD_SKIP|slot=%u|total=%ld|host_and_players_1_3_generate",role,skips);loggedSkips=skips;}}
 const bool pointers=data&&player&&role&&Read<UP>(imageBase+0x3C10B68)&&Read<UP>(Read<UP>(imageBase+0x3C149D8)+8);
 // Retire actors while WorldChrMan is still available, even on frames that skip gameplay or rebind the player.
 const bool sameOwner=pointers&&data==previousData&&player==previousPlayer;
 recluse_tree::WatchClones(sameOwner&&now-stableSince>=1500?player:0);
 lottery::Hub(now);
 quest::Hub(now);
 ability_roots::Expedition(!quest::atHub.load());
 recluse_latent::HubReset();
 merchant_sell::Watch(now);
 TickTalismanPouch(data,player,pointers&&data==previousData&&player==previousPlayer&&ready.load());
 if(!sameOwner) {
  ready=false;readyData=0;readyPlayer=0;previousData=data;previousPlayer=player;stableSince=now;
  // Missing pointers during a transition are not proof that an owned request
  // or completion vanished. Rebind only after a positive different identity.
  if(stone.stage!=StoneStage::Idle&&((data&&data!=stone.owner)||(player&&player!=stone.ownerPlayer))){
   if(stone.stage==StoneStage::DebitPending)stoneFaulted=true;
   EndStone("WORLD_IDENTITY_CHANGED_NO_REPLAY");
  }else if(stone.stage==StoneStage::Idle&&stoneRequests.load()==1&&((data&&data!=stoneRequestData.load())||(player&&player!=stoneRequestPlayer.load()))){
   EndStone("PENDING_WORLD_IDENTITY_CHANGED_NO_REPLAY");
  }
  return;
 }
 if(now-stableSince<1500){return;}
 if(!ready.load()){readyData=data;readyPlayer=player;ready.store(true,std::memory_order_release);Log("LOCAL_READY|slot=%u|existing_inventory_not_replayed",role);}
 // Repeat tiers are committed by the existing pickup hook; no update-time snapshot bridge.
 resolve_malenia::Tick(player,now);
 resolve_mohg::Tick(player,now);
 resolve_hoarah::Tick(player,now);
 ability_roots::Tick(player,now);
 TickFateSignals(player);
 ironeye_poison::Tick(player);
 undertaker_blink::Tick(player,now);
 undertaker_ult_iframes::Tick(player);
 private_trance::AwakenTick(player);   // NightCurse 觉醒穿刺
 private_trance::GroundTick(player);   // NightCurse 圣土／血池
 TickRaiderHitRock(player);
 TickStone(data,role,now);
 TickReward(data,player,role);
 TickAbyssRewards(data,player,role);
 lottery::Tick(data,player,role,now);
 recluse_latent::Tick(data,player,now);
 quest::Tick(data,player,role,now);
 relic_sys::Tick(data,player,now);
 recluse_tree::Tick(player,now);
 training_ground::Tick(data,player,now);
}
void TickSafe() noexcept {__try{TickImpl();}__except(EXCEPTION_EXECUTE_HANDLER){faulted=true;ready=false;InterlockedExchange(&recipientScope.thread,0);Log("BRIDGE_EXCEPTION|disabled|no_transaction_retry");}}
void __fastcall UpdateHook(void* task){originalUpdate(task);static std::atomic<bool> seen{};if(!seen.exchange(true))Log("UPDATE_CALLBACK_ACTIVE|game_update_seen|no_inventory_replay");TickSafe();TickSinnerInvasion();core_services::Dispatch();}
// Small exact-byte trampolines. Every stolen instruction here is position independent.
#include "../common/NativePatch.h"
Code RecipientGate(UP destination) {
 Code c;c.bytes({0x41,0x52,0x41,0x53,0x49,0xBB});c.u64(reinterpret_cast<UP>(&recipientScope));
 c.bytes({0x65,0x44,0x8B,0x14,0x25,0x48,0,0,0,0x45,0x3B,0x13});auto a=c.jcc(0x85);
 c.bytes({0x4C,0x8B,0x54,0x24,0x78,0x4D,0x3B,0x53,0x08});auto b=c.jcc(0x85);
 c.bytes({0x44,0x8B,0x54,0x24,0x58,0x45,0x3B,0x53,0x10});auto d=c.jcc(0x85);
 c.bytes({0x45,0x8B,0x53,0x14,0x41,0x83,0xFA,0x01});auto e=c.jcc(0x82);
 c.bytes({0x41,0x83,0xFA,0x06});auto f=c.jcc(0x87);
 c.bytes({0x44,0x89,0xD1,0x8B,0xD1,0x41,0x5B,0x41,0x5A});c.absolute(destination);
 const auto normal=c.b.size();for(auto n:{a,b,d,e,f})c.label(n,normal);
 c.bytes({0x41,0x5B,0x41,0x5A});c.b.insert(c.b.end(),abi::recipientFinalizeBytes.begin(),abi::recipientFinalizeBytes.end());c.absolute(destination);return c;
}
#include "AbyssSeedGate.inc"
Code StoneGate(UP consume,UP skip,bool notify) {
 Code c;
 if(notify)AppendAbyssSeedGate(c,skip);
 c.bytes({0x40,0x38,0x71,0x48});auto no=c.jcc(0x8D);c.absolute(consume);c.label(no,c.b.size());c.absolute(skip);return c;
}
#include "SeamlessCompatibility.h"
#include "ThreadEnrollment.h"
#include "AbyssCoreInstallTransaction.h"
#include "TeamAiDtor.h"
#include "SixPlayerReward.h"
#include "PrivateRewardPatch.h"
#include "PrivateRewardMenu.h"
#include "NativeChoiceVisual.h"
#include "ObjectChoiceSplit.h"   // 4+ players: chest orbs grouped per share
// Cooperate with the accepted count-only provider, rather than racing its patch.
// A bridge guard failure leaves that provider's no-automatic-consumption protection intact.
bool ExistingStoneProtection(std::array<U8,6>& saved) noexcept {
 __try {
  auto site=reinterpret_cast<const U8*>(imageBase+abi::stoneUseRva);
  if(site[0]!=0xE9||site[5]!=0x90)return false;
  UP stub=imageBase+abi::stoneUseRva+5+*reinterpret_cast<const std::int32_t*>(site+1);
  const auto p=reinterpret_cast<const U8*>(stub);
  const U8 cmp[]={0x81,0x7C,0x24,0x48,0x76,0x27,0x00,0x40};
  if(memcmp(p,cmp,8)||p[8]!=0x0F||p[9]!=0x84||memcmp(p+14,abi::stoneUseBytes.data(),4)||p[18]!=0x0F||p[19]!=0x8D||p[24]!=0xE9)return false;
  if(stub+14+*reinterpret_cast<const std::int32_t*>(p+10)!=imageBase+0x1F1376||stub+24+*reinterpret_cast<const std::int32_t*>(p+20)!=imageBase+0x1F1376||stub+29+*reinterpret_cast<const std::int32_t*>(p+25)!=imageBase+0x1F1344)return false;
  memcpy(saved.data(),site,6);return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
#include "PrivateAbilityOrigin.h"
#include "NativeGrantBridge.h"
#include "FateSignals.h"
#include "GlintReturnPass.h"
#include "SkillProcPlayerSource.h"
#include "AbyssFlagBridge.h"
int HubFlag() noexcept {abyss_flag_abi::Snapshot s{};return abyss_core_flags::SnapshotNow(s)?abyss_flag_abi::Bit(s,lottery::kHubFlag):-1;}
#include "RecluseLatent.h"
#include "RewardEligibility.h"
U32 quest::master::StartStages() noexcept {
 return InExpedition()?quest_odds::Current(&reward_eligibility::PhaseFlag).Stages():0u;
}
#include "TalismanPouch.h"
#include "AbyssSeedScarab.h"
#include "UndertakerPrivateTrance.h"
#include "RaiderHitRock.h"
#include "ScholarCameraAim.h"
#include "IroneyePoisonBurst.h"
#include "UndertakerBlink.h"
#include "UndertakerQuakeOnThrow.h"   // NightCurse 震地 on the throw
#include "JiahaoSpawnHook.h"   // 嘉豪之路: 黑月大剑 wave roll + 想象中的敌人 orb tracking for the camera
#include "IroneyeTripleDamage.h"
namespace relic_sys::items {bool Paused() noexcept;}
#include "SinnerInvasion.h"
#include "UndertakerUltIframes.h"   // after the sinner runtime: shares its 绝招 i-frame table
#include "RelicSystem.h"
#include "JiahaoHaoyi.h"   // 嘉豪之路 豪意值: teammates in view (needs relic_sys::ab10's roster)
#include "PlayerClone.h"   // 玩家复制体 (隐士魔女幻步首用)
#include "RecluseTree.h"   // 隐士 天赋树原生层 (水镜／纯粹元素／契约／留痕／深红烙印／鲜血咏唱／苦修／血棘爆发)
#include "WeaponSell.h"   //局内卖武器: 地面武器球的「使用」行改「卖出」（任务：流浪商人）
#include "MerchantSell.h"   //商人处出售: 商人对话「出售」打开的强化菜单改成卖出
#include "TrainingGround.h"   // 训练场: Abyss 训练场页的武器／护符／潜在能力／敌人
#include "RunRecord.inc"   // 记录: what the run gave and took, for Abyss
#include "OrbMarkerVisibility.h"   // 4+ players: no marker for an orb nrsc hides
#include "AbyssCoreHealth.h"
DWORD WINAPI Install(void*) {
 abyss_core_health::InstallScope abyssInstallHealth;
 imageBase=reinterpret_cast<UP>(GetModuleHandleW(nullptr));const auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(imageBase);
 if(!imageBase||dos->e_magic!=IMAGE_DOS_SIGNATURE)return 0;const auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(imageBase+dos->e_lfanew);
 if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.TimeDateStamp!=0x69E0DC2A||nt->OptionalHeader.SizeOfImage!=0x07C5D600){Log("INSTALL_REJECT|unsupported_game_image");return 0;}
 Log("INSTALL_LOAD_CONTEXT|redirector=%u|nrsc=%u|revenant=%u|thread_enrollment_revision=2|network_not_probed=1",unsigned(GetModuleHandleW(L"cl_server_redirector.dll")!=nullptr),unsigned(GetModuleHandleW(L"nrsc.dll")!=nullptr),unsigned(GetModuleHandleW(L"RevenantFix.dll")!=nullptr));
 eldennr_effect_interop::InstallLock effectInstallLock;
 if(!effectInstallLock){Log("INSTALL_REJECT|effect_entry_install_lock_timeout|no_patch");return 0;}
 // Ancient Stone 10102 is a smithing material again; the item-use site keeps only the Golden Seed gate.
 if(!ExactGuard(abi::stoneUseRva,abi::stoneUseBytes.data(),abi::stoneUseBytes.size())){Log("INSTALL_REJECT|item_use_consume_site_ABI|no_patch");return 0;}
 if(!seamless_compat::AllGuards())return 0;
 const UP nrsc=reinterpret_cast<UP>(GetModuleHandleW(L"nrsc.dll"));if(!SixPlayerProviderGuards(nrsc))return 0;
 if(!ExactGuard(personal_tier::lookupCallRva,personal_tier::callBytes.data(),personal_tier::callBytes.size())||!ExactGuard(personal_tier::lookupRva,personal_tier::lookupBytes.data(),personal_tier::lookupBytes.size())){Log("INSTALL_REJECT|personal_tier_lookup_ABI");return 0;}
 if(!PrivateMenuGuards()){Log("INSTALL_REJECT|private_menu_ABI");return 0;}
 if(!PrivateRewardGuards()){Log("INSTALL_REJECT|private_reward_insertion_ABI");return 0;}
 if constexpr(abyss_core_policy::RedChoice && abyss_core_policy::RedMarkerGoods){if(!AbyssRedRewardChoiceGuards(ExactGuard,[&]{return seamless_compat::RewardFactory(nrsc);})){Log("INSTALL_REJECT|red_choice_ABI");return 0;}}
 if(!ExactGuard(selection_abi::passiveChoiceCallRva,selection_abi::passiveChoiceCallBytes.data(),selection_abi::passiveChoiceCallBytes.size())||!ExactGuard(selection_abi::hasEffectRva,selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size())){Log("INSTALL_REJECT|passive_choice_ABI");return 0;}
 const UP vtableSlot=imageBase+0x2C3ACE0;if(Read<UP>(vtableSlot)!=imageBase+abi::menuUpdateRva){Log("INSTALL_REJECT|menu_task_already_hooked");return 0;}
 U8* memory=static_cast<U8*>(NearMemory(imageBase,nt->OptionalHeader.SizeOfImage));if(!memory){Log("INSTALL_REJECT|near_memory");return 0;}const UP start=reinterpret_cast<UP>(memory);
 Code addTramp;addTramp.b.assign(abi::inventoryAddBytes.begin(),abi::inventoryAddBytes.begin()+5);addTramp.absolute(imageBase+abi::inventoryAddRva+5);memcpy(memory,addTramp.b.data(),addTramp.b.size());originalAdd=reinterpret_cast<AddFn>(start);
 Code changeTramp;changeTramp.b.assign(abi::inventoryChangeBytes.begin(),abi::inventoryChangeBytes.begin()+5);changeTramp.absolute(imageBase+abi::inventoryChangeRva+5);memcpy(memory+0x100,changeTramp.b.data(),changeTramp.b.size());originalChange=reinterpret_cast<ChangeFn>(start+0x100);
 Code addTarget;addTarget.absolute(reinterpret_cast<UP>(&AddHook));memcpy(memory+0x200,addTarget.b.data(),addTarget.b.size());
 Code changeTarget;changeTarget.absolute(reinterpret_cast<UP>(&ChangeHook));memcpy(memory+0x300,changeTarget.b.data(),changeTarget.b.size());
 auto recipient=RecipientGate(imageBase+abi::recipientFinalizeRva+abi::recipientFinalizeBytes.size());memcpy(memory+0x400,recipient.b.data(),recipient.b.size());
 auto stoneCode=StoneGate(imageBase+0x1F1344,imageBase+0x1F1376,true);memcpy(memory+0x600,stoneCode.b.data(),stoneCode.b.size());
 Code passiveRelay;passiveRelay.bytes({0x4C,0x8B,0xCF});passiveRelay.absolute(reinterpret_cast<UP>(&PassiveChoiceHook));memcpy(memory+0x900,passiveRelay.b.data(),passiveRelay.b.size());
 auto passivePatch=JumpPatch(imageBase+selection_abi::passiveChoiceCallRva,selection_abi::passiveChoiceCallBytes.data(),5,start+0x900);if(!passivePatch.address)return 0;passivePatch.after[0]=0xE8;
 std::vector<Patch> patches{JumpPatch(imageBase+abi::inventoryAddRva,abi::inventoryAddBytes.data(),5,start+0x200),JumpPatch(imageBase+abi::inventoryChangeRva,abi::inventoryChangeBytes.data(),5,start+0x300),JumpPatch(imageBase+abi::recipientFinalizeRva,abi::recipientFinalizeBytes.data(),abi::recipientFinalizeBytes.size(),start+0x400),JumpPatch(imageBase+abi::stoneUseRva,abi::stoneUseBytes.data(),6,start+0x600),passivePatch};
 Code insertRelay;insertRelay.absolute(reinterpret_cast<UP>(&PrivateRewardInsertHook));memcpy(memory+0xC00,insertRelay.b.data(),insertRelay.b.size());
 auto insertPatch=JumpPatch(imageBase+private_reward_abi::insertCallRva,private_reward_abi::insertCallBytes.data(),5,start+0xC00);if(!insertPatch.address)return 0;insertPatch.after[0]=0xE8;patches.push_back(insertPatch);
 auto localGate=PrivateRewardClientGate(imageBase+private_reward_abi::clientContinueRva,imageBase+private_reward_abi::localContinueRva,imageBase+private_reward_abi::rejectedRva);memcpy(memory+0xE00,localGate.b.data(),localGate.b.size());
 auto localPatch=JumpPatch(imageBase+private_reward_abi::clientGateRva,private_reward_abi::clientGateBytes.data(),private_reward_abi::clientGateBytes.size(),start+0xE00);if(!localPatch.address)return 0;patches.push_back(localPatch);
 Code tierRelay;tierRelay.bytes({0x4C,0x8B,0xC7});tierRelay.absolute(reinterpret_cast<UP>(&PersonalTierLookupHook));memcpy(memory+0x1100,tierRelay.b.data(),tierRelay.b.size());
 auto tierPatch=JumpPatch(imageBase+personal_tier::lookupCallRva,personal_tier::callBytes.data(),5,start+0x1100);if(!tierPatch.address)return 0;tierPatch.after[0]=0xE8;patches.push_back(tierPatch);
 Code groupRelay;groupRelay.absolute(reinterpret_cast<UP>(&PrivateRewardGroupHook));memcpy(memory+0x1400,groupRelay.b.data(),groupRelay.b.size());
 auto groupPatch=JumpPatch(imageBase+private_group_abi::callRva,private_group_abi::callBytes.data(),5,start+0x1400);if(!groupPatch.address)return 0;groupPatch.after[0]=0xE8;patches.push_back(groupPatch);
 if constexpr(abyss_core_policy::RedChoice && abyss_core_policy::RedMarkerGoods){
  Code markerVisibility;markerVisibility.absolute(reinterpret_cast<UP>(&AbyssRedRewardVisibilityHook));memcpy(memory+0x6A00,markerVisibility.b.data(),markerVisibility.b.size());
  for(const auto& site:abyss_red_v11::predicate){auto patch=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+0x6A00);if(!patch.address)return 0;patch.after[0]=0xE8;patches.push_back(patch);}
  Code markerRenderer;markerRenderer.absolute(reinterpret_cast<UP>(&AbyssRedRewardRendererHook));memcpy(memory+0x6A40,markerRenderer.b.data(),markerRenderer.b.size());
  for(const auto& site:abyss_red_v11::renderer){auto patch=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+0x6A40);if(!patch.address)return 0;patch.after[0]=0xE8;patches.push_back(patch);}
 }
 if(!PreparePrivateMenuCopies(memory,start))return 0;
 Code queryRelay;queryRelay.absolute(reinterpret_cast<UP>(&PrivateGroupQueryHook));memcpy(memory+0x1A00,queryRelay.b.data(),queryRelay.b.size());
 auto queryPatch=JumpPatch(imageBase+private_menu_abi::queryRva,private_menu_abi::queryBytes.data(),9,start+0x1A00);if(!queryPatch.address)return 0;patches.push_back(queryPatch);
 Code collectRelay;collectRelay.absolute(reinterpret_cast<UP>(&PrivateGroupCollectHook));memcpy(memory+0x1B00,collectRelay.b.data(),collectRelay.b.size());
 auto collectPatch=JumpPatch(imageBase+private_menu_abi::collectRva,private_menu_abi::collectBytes.data(),5,start+0x1B00);if(!collectPatch.address)return 0;patches.push_back(collectPatch);
 // Recovery projectiles now use native waist dummy835; do not install the old +2m origin hook.
 Log("ABILITY_ORIGIN_NATIVE_DUMMY|835|legacy_offset_hook_not_installed");
 const bool nativeGrantPrepared=AddNativeGrantBridgePatch(memory,start,patches);
 (void)AddFateSourcePatch(memory,start,patches);
 (void)AddGlintReturnPassPatch(memory,start,patches);
 (void)skill_proc::Prepare(memory,start,patches);
 if(!AddRewardEligibilityPatches(memory,start,patches)){Log("INSTALL_REJECT|reward_eligibility_required|no_partial_install");return 0;}
 if(!AddTalismanPouchPatch(memory,start,patches))return 0;
 if(!private_trance::Prepare(memory,start,patches)){Log("INSTALL_REJECT|private_trance_required|no_partial_install");return 0;}
 (void)undertaker_ult_iframes::Prepare(memory,start,patches);   // optional: 血债血偿 绝招 without i-frames
 (void)ut_quake::Prepare(memory,start,patches);   // optional: 震地 fires when the attack is made
 (void)jiahao_spawn::Prepare(memory,start,patches);   // optional: a miss leaves 黑月大剑 waves upright, camera on the fixed hold
 if(!raider_rock::Prepare(memory,start,patches)){Log("INSTALL_REJECT|raider_hit_rock_required");return 0;}
 (void)scholar_camera::Prepare(memory,start,patches);
 if(!ironeye_poison::Prepare(memory,start,patches)||!ironeye_triple::Prepare(memory,start,patches)){Log("INSTALL_REJECT|ironeye_native_damage_required");return 0;}
 (void)native_choice_visual::Prepare(memory,start,patches);
 (void)object_choice_split::Prepare(memory,start,patches);   // optional: a guard miss keeps native grouping
 const bool sinnerUltIframes=sinner_invasion::PrepareUltIframes(memory,start,patches);   // optional: a guard miss keeps native i-frames
 const bool sinnerShare=sinner_share::Prepare(memory,start,patches);   // optional: a guard miss keeps 罪人 solo-only
#if ELDENNR_COOP_TEST_BUILD
 const bool sinnerFaultTest=ELDENNR_COOP_FAULT_TEST&&sinnerShare&&sinner_share::fault_test::Prepare(memory,start,patches);   // 联机 only
#endif
 (void)relic_sys::Prepare(memory,start,patches);   // 遗物大改: optional pieces log what they could guard
 (void)relic_sys::ab10::Prepare(patches);   //  调香师 / 道具恢复: optional, own page (a guard miss leaves items as they are)
 (void)recluse_tree::Prepare(patches);   // 隐士 天赋树: optional, own page
 (void)weapon_sell::Prepare(memory,start,patches);   // optional: a guard miss keeps the native prompt
 (void)merchant_sell::Prepare(memory,start,patches);   // optional: a guard miss keeps the reinforce menu as it is
 (void)orb_marker::Prepare(memory,start,patches);   // optional: a guard miss keeps the native marker list
 U8* clientMemory=nullptr;
 if(nrsc){clientMemory=static_cast<U8*>(NearMemory(nrsc,seamless_compat::ImageSize(nrsc)));if(!clientMemory){Log("INSTALL_REJECT|client_scope_near_memory");return 0;}
  auto gate=ScopedClientRewardGate(nrsc+six_abi::acceptedRva,nrsc+six_abi::rejectedRva,LiveClientDuplicateSlots());memcpy(clientMemory,gate.b.data(),gate.b.size());
  auto patch=JumpPatch(nrsc+six_abi::gateRva,six_abi::gateBytes.data(),six_abi::gateBytes.size(),reinterpret_cast<UP>(clientMemory));if(!patch.address)return 0;patches.push_back(patch);
  DWORD old;if(!VirtualProtect(clientMemory,0x10000,PAGE_EXECUTE_READ,&old))return 0;FlushInstructionCache(GetCurrentProcess(),clientMemory,gate.b.size());}
 DWORD protection;if(!VirtualProtect(memory,0x10000,PAGE_EXECUTE_READ,&protection)){Log("INSTALL_REJECT|trampoline_protection");return 0;}FlushInstructionCache(GetCurrentProcess(),memory,0x10000);
 const UP teamDtorGuard=team_ai::Prepare(patches);
#include "AbyssCoreInstallLoop.inc"
 team_ai::Report(teamDtorGuard,ok);
 sinner_invasion::UltIframesCommit(ok&&sinnerUltIframes);sinner_share::Commit(ok&&sinnerShare);
#if ELDENNR_COOP_TEST_BUILD
 sinner_share::fault_test::Commit(ok&&sinnerFaultTest);
#endif
 Log(ok?"ACTIVE|LocalRewardForge-private-choice-menu-v5|scoped_client_gate|slots_1_to_6_with_verified_nrsc|native_reward_visibility_enabled|passive_choice_ingress|packed_goods_debit|nrsc_detours_preserved|single_local_recipient|native_orb_only|ancient_stone_use_and_volcano_quota_hooks_removed|all_gameplay_pending":"INSTALL_REJECT|prepared_transaction_not_usable|inspect_exact_failure_details|no_unsafe_retry");return 0;
}
#include "CoreServices.h"
#ifndef NATIVE_SELFTEST
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){moduleHandle=module;DisableThreadLibraryCalls(module);auto thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}return TRUE;}
#else
#include "PrivateAbilityOriginFixtures.inc"
#include "NativeTransactionFixtures.inc"
#include "SeamlessFixtures.inc"
#include "RewardVisibilityFixtures.inc"
inline bool AbyssProductionPermissionForFixture(U32 lot) noexcept {return IsLocalRewardLot(lot)||IsAbyssRewardLot(lot);}
#define IsLocalRewardLot AbyssProductionPermissionForFixture
#include "SixPlayerRewardFixtures.inc"
#undef IsLocalRewardLot
#include "PrivateRewardFixtures.inc"
#include "FateNativeFixtures.inc"
#include "GlintReturnPassFixtures.inc"
#include "SkillProcPlayerSourceFixtures.inc"
#include "RewardEligibilityInstallFixtures.inc"
#include "ReedsRewardOnceFixtures.inc"
#include "CoreServicesFixtures.h"
#include "OptionalInstallFixtures.h"
#include "SchoolOddsFixtures.inc"
int main(){
 if(school_odds_fixtures::Run()!=0)return 199;
 if(SkillProcPlayerSourceFixtures()!=0)return 197;
 if(lottery::Fixtures()!=0)return 204;
 if(abyss_feature::Enabled())return 98;
 abyss_feature::Attach();

 if(OptionalInstallFixtures()!=0)return 205;
 if(sinner_invasion::Fixtures()!=0)return 206;
 if(relic_sys::blaidd::sync::Fixtures()!=0)return 208;
 if(relic_sys::shop::AeFixtures()!=0)return 209;
 if(sinner_blight::Fixtures()!=0)return 207;
 if(CoreServicesFixtures()!=0)return 204;
 if(ThreadEnrollmentFixtures()!=0)return 203;
 if(abyss_core_health::Fixtures()!=0)return 200;
 if(abyss_talisman_reward::Fixtures()!=0)return 201;
 auto abyssRequire=[](bool ok,const char* name){if(!ok){printf("ABYSS_RED_CHOICE_FIXTURE_FAIL|%s\n",name);std::abort();}};
 if(AbyssRedRewardChoiceFixtures(abyssRequire)<148)return 202;
 if(ReedsRewardOnceFixtures()!=0)return 191;
 if(private_trance::Fixtures()!=0)return 101;
 if(undertaker_ult_iframes::Fixtures()!=0)return 102;
 if(ut_quake::Fixtures()!=0)return 103;
 if(jiahao_spawn::Fixtures()!=0)return 107;
 if(quest::jiahao::ParryFixtures()!=0)return 107;
 if(object_choice_split::Fixtures()!=0)return 105;
 if(orb_marker::Fixtures()!=0)return 106;
 if(recluse_latent::Fixtures()!=0)return 107;
 if(recluse_tree::Fixtures()!=0)return 108;
#if ELDENNR_COOP_TEST_BUILD
 if(sinner_share::fault_test::Fixtures()!=0)return 104;
#endif
 {using relic_sys::items::GroupCount;   // 出击道具: a click is one full stack at the grant's cap; partial groups stay
  const bool ok=GroupCount(6,2,4)==12&&GroupCount(2,2,4)==4&&GroupCount(6,2,2)==6&&GroupCount(1,2,4)==1&&GroupCount(3,2,4)==3&&
   GroupCount(6,2,12)==36&&GroupCount(24,8,24)==72&&GroupCount(24,8,40)==99&&GroupCount(0,2,4)==0&&GroupCount(4,0,4)==4&&
   relic_sys::items::Goods(2000300)&&relic_sys::items::Goods(301)&&relic_sys::items::Goods(1841)&&!relic_sys::items::Goods(10055)&&
   std::is_sorted(std::begin(relic_sys::items::kGoods),std::end(relic_sys::items::kGoods));
  if(!ok){printf("RELIC_ITEMS_GROUP_FIXTURE_FAIL\n");return 121;}}
 {using namespace relic_sys::items;
  std::array<U8,0xA4> row{};const UP ptr=reinterpret_cast<UP>(row.data());
  row[0xA3]=9;row[0x48]=0x40;
  bool ok=!CarryRow(ptr)&&CarryPercent(6)==150&&CarryPercent(0)==0;
  for(U32 id:{3000u,3010u,3011u,3080u,3090u})ok=ok&&Goods(id)&&!CarryPacked(0x40000000u|id);
  row[0x48]=0xC0;row[0xA3]=2;
  const int saved=carryPct.exchange(CarryPercent(6));
  ok=ok&&CarryRow(ptr)&&CarryPacked(0x40000000u|300u)&&CarryPacked(0x40000000u|2000300u)&&
     !CarryPacked(300)&&!CarryPacked(0x40000000u|10055u)&&Scale(4)==10&&Scale(2)==5&&GroupCount(2,2,Scale(4))==10;
  carryPct=0;ok=ok&&GroupCount(2,2,Scale(4))==4;carryPct=saved;
  if(!ok){printf("RELIC_ITEMS_CAP_FIXTURE_FAIL\n");return 121;}
  printf("RELIC_ITEMS_CAP_FIXTURE_PASS reusable=5 scholar=4->10 ordinary=2->5\n");}
 if(raider_rock::Fixtures()!=0)return 120;
 if(raider_rock::RecoveryScheduleFixtures()!=0)return 190;
 if(raider_rock::V10Fixtures()!=0)return 180;
 if(scholar_camera::Fixtures()!=0)return 170;
 if(RewardEligibilityInstallFixtures()!=0)return 96;
 {
  using namespace relic_sys;
  const auto priorItems=items::run;const U32 priorRunes=items::merchantRunes.load();
  items::run={};items::merchantRunes=0;
  runsave::File snap{};snap.questOnly=1;snap.spare[0]=1;snap.merchantRunes10=7000;snap.itemMs=622000;
  snap.grants=2;snap.topup=1;snap.itemN=2;snap.itemId[1]=0x40000001u;snap.itemCount[1]=3;
  runsave::ItemBack(snap);runsave::ItemBack(snap);
  bool ok=items::run.ms==622000&&items::run.grants==2&&items::run.next==1&&items::run.id[1]==0x40000001u&&items::run.count[1]==3&&items::merchantRunes.load()==70000;
  snap.itemN=0;snap.grants=3;snap.topup=~0u;snap.itemMs=901000;snap.merchantRunes10=4000;
  runsave::ItemBack(snap);
  ok=ok&&items::run.n==0&&items::run.grants==3&&items::run.ms==901000&&items::merchantRunes.load()==70000;
  snap.spare[0]=0;snap.grants=0;runsave::ItemBack(snap);
  ok=ok&&items::run.grants==3;
  items::run=priorItems;items::merchantRunes=priorRunes;
  if(!ok)return 191;
  printf("RUN_ITEM_REJOIN_PASS|partial|idempotent|empty_loadout|legacy_partial\n");
 }
 if(repeat_choice::Fixtures()!=0)return 91;
 if(NativeGrantBridgeFixtures()!=0)return 92;
 if(FateNativeRuntimeFixtures()!=0)return 93;
 if(GlintReturnPassFixtures()!=0)return 95;
 if(TalismanPouchFixtures()!=0)return 94;
 if(SixPlayerRewardFixtures()<1000)return 9;
 if(RewardVisibilityFixtures()<131000)return 8;
 if(PrivateRewardGateFixtures()<100)return 10;
 auto raw=static_cast<U8*>(VirtualAlloc(nullptr,0x4000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!raw)return 2;const UP base=reinterpret_cast<UP>(raw);
 const U8 yes[]={0xB8,1,0,0,0,0x48,0x83,0xC4,0x60,0x5E,0xC3};const U8 no[]={0x31,0xC0,0x48,0x83,0xC4,0x60,0x5E,0xC3};memcpy(raw+0x800,yes,sizeof yes);memcpy(raw+0x820,no,sizeof no);
 for(unsigned variant=0;variant<2;++variant){const auto at=base+variant*0x400;Code entry;entry.bytes({0x56,0x48,0x83,0xEC,0x60,0x89,0x54,0x24,0x48,0x44,0x88,0xC6});auto gate=StoneGate(base+0x800,base+0x820,variant!=0);entry.b.insert(entry.b.end(),gate.b.begin(),gate.b.end());memcpy(reinterpret_cast<void*>(at),entry.b.data(),entry.b.size());}
 Code boundEntry;boundEntry.bytes({0x48,0x81,0xEC,0x88,0,0,0,0x48,0x89,0x4C,0x24,0x68,0x89,0x54,0x24,0x48,0x41,0x0F,0xB6,0xC0});boundEntry.bytes({0xB9,3,0,0,0});auto gate=RecipientGate(base+0x1400);boundEntry.b.insert(boundEntry.b.end(),gate.b.begin(),gate.b.end());memcpy(raw+0x1000,boundEntry.b.data(),boundEntry.b.size());
 const U8 boundsReturn[]={0x41,0x89,0x11,0x41,0x89,0x49,0x04,0x48,0x81,0xC4,0x88,0,0,0,0xC3};memcpy(raw+0x1400,boundsReturn,sizeof boundsReturn);
 DWORD prior;if(!VirtualProtect(raw,0x4000,PAGE_EXECUTE_READ,&prior))return 3;FlushInstructionCache(GetCurrentProcess(),raw,0x4000);
 using BranchFn=int(__fastcall*)(const U8*,U32,U8);auto original=reinterpret_cast<BranchFn>(base),repaired=reinterpret_cast<BranchFn>(base+0x400);
 const U32 ids[]={0x40000000u|abyss::kGoldenSeedGoods,abyss::kGoldenSeedGoods,(0x40000000u|abyss::kGoldenSeedGoods)+1,(0x40000000u|abyss::kGoldenSeedGoods)-1,PackedStone,0x40002775,0x40002777,0x4000012C,0x00002776,0x20002776,0x4FFFFFFF,0xFFFFFFFF};unsigned checks=0;
 for(unsigned flag=0;flag<256;++flag)for(auto id:ids){std::array<U8,0x80> data{};data.fill(0xA5);data[0x48]=static_cast<U8>(flag);auto before=data;const int expected=(flag&0x80)?1:0;auto counter=fixtureNotifications.load();auto seedCounter=fixtureSeedNotifications.load();if(original(data.data(),id,0)!=expected||repaired(data.data(),id,0)!=(id==(0x40000000u|abyss::kGoldenSeedGoods)?0:expected)||data!=before||fixtureNotifications.load()!=counter||fixtureSeedNotifications.load()!=seedCounter+(id==(0x40000000u|abyss::kGoldenSeedGoods)?1:0))return 4;checks+=4;}
 using BoundsFn=void(__fastcall*)(UP,U32,U8,U32*);auto bounds=reinterpret_cast<BoundsFn>(base+0x1000);UP player=0x12345678;const U32 lot=6999580;
 for(unsigned role=0;role<8;++role)for(unsigned mode=0;mode<4;++mode)for(unsigned mismatch=0;mismatch<4;++mismatch){recipientScope.player=player;recipientScope.lot=lot;recipientScope.recipient=role;recipientScope.clientPermit=1;recipientScope.clientEntered=0;recipientScope.thread=GetCurrentThreadId();if(mismatch==1)recipientScope.thread=0;if(mismatch==2)recipientScope.player++;if(mismatch==3)recipientScope.lot++;U32 out[2]{};bounds(player,lot,static_cast<U8>(mode),out);bool match=!mismatch&&role>=1&&role<=6;U32 low=match?role:1,high=match?role:(mode==1?1:3);if(out[0]!=low||out[1]!=high){printf("GATE_FAIL role=%u mode=%u mismatch=%u got=%u,%u\n",role,mode,mismatch,out[0],out[1]);return 5;}checks+=2;}
 InterlockedExchange(&recipientScope.thread,0);VirtualFree(raw,0,MEM_RELEASE);const auto transactionChecks=TransactionFixtures();if(transactionChecks<60)return 6;if(SeamlessFixtures()<100)return 7;
 printf("STATIC_NATIVE_SELFTEST_PASS|checks=%u|actual_machine_branches|ancient_stone_ordinary_consumption|seed_notification_exact_once|ordinary_consumption_unchanged|single_recipient_and_passthrough\n",checks);return 0;
}
#endif
