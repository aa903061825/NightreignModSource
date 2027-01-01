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
namespace jiahao_spawn {inline void PerfumeTick(UP player) noexcept;}
namespace private_trance {void AwakenTick(UP player) noexcept;void GroundTick(UP player) noexcept;}
void TickRaiderHitRock(UP player) noexcept;
namespace raider_rock {void AfterFlight(UP,int) noexcept;}
namespace raider_rock {bool Birth(UP body,int fx) noexcept;}
void GlintReturnPassBirth(UP body,int fx) noexcept;
void TickSinnerInvasion() noexcept;   // SinnerInvasion.h (Abyss sinner invasion, moved from the test runtime)
namespace relic_sys::hawk {inline void Between(UP player) noexcept;}   // Stormhawk.inc
namespace relic_sys {void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // RelicSystem.h (遗物大改)
namespace merchant_sell {void Watch(std::uint64_t now) noexcept;}
namespace training_ground {inline bool Inside() noexcept;void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // TrainingGround.h (训练场, )
namespace recluse_latent {void HubReset() noexcept;void Tick(UP data,UP player,std::uint64_t now) noexcept;}   // RecluseLatent.h
namespace blind_sword {inline int Bonus(UP,U32,int,std::uint64_t) noexcept;inline void Watch() noexcept;inline void Between(UP) noexcept;inline void Tick(UP,std::uint64_t) noexcept;}
namespace echo_release {   // EchoRelease.h (残影释放, )
inline bool Grounded(UP chr) noexcept;
inline bool IsStrike(UP attacker,UP hit) noexcept;inline bool Own(UP attacker,UP hit) noexcept;inline int StrikeAmount(UP module) noexcept;inline void Record(UP module,UP attacker,UP hit) noexcept;inline bool ShotScale(U32 attack,U32& num,U32& den) noexcept;
inline void Watcher() noexcept;inline void Frame(UP player) noexcept;inline void Tick(UP player,std::uint64_t now) noexcept;}
namespace ability_keep {void Tick(UP player,std::uint64_t now) noexcept;}   // AbilityKeep.h
namespace mirror_return {inline void Tick(UP player,std::uint64_t now) noexcept;}   // MirrorReturn.h (魔女的水镜 弹反后瞬移处决)
namespace helen_exec {inline void Tick(UP player,std::uint64_t now) noexcept;inline bool Strike(UP attacker,U32 atk) noexcept;inline void Rates(UP frame) noexcept;}   // HelenExecution.h (复仇者 海伦处决／背刺, )
namespace recluse_tree {void WatchClones(UP player) noexcept;void Tick(UP player,std::uint64_t now) noexcept;}   // RecluseTree.h (隐士 r21 天赋树)
#include "EffectApplyInterop.h"
#include "LocalRewardKinds.h"
#include "ReedsRewardOnce.h"
#include "TarnishedFate.h"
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
// The panels read our state on the render thread. A tick that faulted with the lock in hand must not hang the picture too (TickGuard.h): 2 ms, then "not now".
inline bool PollShared(SRWLOCK& lock) noexcept {
 if(TryAcquireSRWLockShared(&lock))return true;
 LARGE_INTEGER f{},a{},b{};QueryPerformanceFrequency(&f);QueryPerformanceCounter(&a);
 do{for(int i=0;i<64;++i)YieldProcessor();if(TryAcquireSRWLockShared(&lock))return true;QueryPerformanceCounter(&b);}while((b.QuadPart-a.QuadPart)*500<f.QuadPart);
 return false;
}
struct alignas(16) RecipientScope {volatile LONG thread{};U32 lotAuthorized{};UP player{};U32 lot{};U32 recipient{};U32 clientPermit{},clientEntered{};};
RecipientScope recipientScope{};
volatile LONG clientDuplicateRewardSkips{};   // SixPlayerReward.h: kill rewards players 4..6 did not generate
static_assert(sizeof(RecipientScope)==32 && offsetof(RecipientScope,clientPermit)==24);
std::atomic<U32> localSlotLimit{3};
UP sixPlayerNrscBase{};
struct RewardRequest {UP ownerData{};U32 ability{},recipient{};std::uint64_t sequence{};bool passive{};std::uint64_t chosenAt{};U32 scarabMissing{};UP scarabPlayer{};};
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
void EnqueuePassive(UP player,U32 effect,U32 selectedItem,unsigned quantity) noexcept {
 if(!IsChoiceService(effect)||selectedItem!=(selection_abi::goodsCategoryBits|effect)||quantity==0)return;
 auto data=LocalData();auto slot=LocalSlot(data);
 if(!installed.load()||faulted.load()||!data||player!=LocalPlayer()||!slot){Log("PASSIVE_CHOICE_NOT_READY|effect=%u|raw_slot=%d|supported_slots=%u|no_replay",effect,Read<int>(data+8,-1),localSlotLimit.load());return;}
 // Application may become visible on the next game update. Queue only this real choice; never infer one from a later effect refresh.
 AcquireSRWLockExclusive(&queueLock);
 if(effect==ReedsFate&&reeds_once::Pending(requests,queueHead,queueSize,data,slot)){ReleaseSRWLockExclusive(&queueLock);Log("REEDS_ONCE_PENDING_DUPLICATE|slot=%u|no_second_reward",slot);return;}
 if(queueSize==requests.size()){ReleaseSRWLockExclusive(&queueLock);Log("PASSIVE_CHOICE_QUEUE_FULL|effect=%u",effect);return;}
 auto& request=requests[(queueHead+queueSize)%requests.size()];request={data,effect,slot,++sequence,true,GetTickCount64()};++queueSize;
 Log("PASSIVE_CHOICE_COMMITTED|tx=%llu|ability=%u|slot=%u|inventory_token_required=0",request.sequence,effect,slot);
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
 if((U32(effect)-8974001u<12u||(U32(effect)-8974029u<11u)||effect==8974014||effect==8974102||effect==8974130||effect==8974240)&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),U32(effect))||ability_roots::Selected(reinterpret_cast<UP>(player),U32(effect))))return 0;
 if(effect==8975700&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8975700u)||ability_roots::Selected(reinterpret_cast<UP>(player),8975700u)))return 0;
 if(effect==8974300&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8974300u)||ability_roots::Selected(reinterpret_cast<UP>(player),8974300u)))return 0;
 if(U32(effect)==tarnished_fate::Card&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),tarnished_fate::Card)||ability_roots::Selected(reinterpret_cast<UP>(player),tarnished_fate::Card)))return 0;
 // 8976020 stacks with itself, so a second copy (an orb rolled before) would double its stats.
 if(U32(effect)==tarnished_fate::Basics&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    HasAbility(reinterpret_cast<UP>(player),tarnished_fate::Card)&&HasAbility(reinterpret_cast<UP>(player),tarnished_fate::Basics))return 0;
 if(effect==8972270&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8972270u)||ability_roots::Selected(reinterpret_cast<UP>(player),8972270u)))return 0;
 if(effect==8975300&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8975300u)||ability_roots::Selected(reinterpret_cast<UP>(player),8975300u)))return 0;
 if(effect==8972260&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),8972260u)||ability_roots::Selected(reinterpret_cast<UP>(player),8972260u)))return 0;
 if((effect==8975100||effect==8975102||effect==8975106||effect==8975107)&&reinterpret_cast<UP>(player)==LocalPlayer()&&
    (HasAbility(reinterpret_cast<UP>(player),U32(effect))||ability_roots::Selected(reinterpret_cast<UP>(player),U32(effect))))return 0;
 UP result{};
 {
  run_record::ChoiceScope record(reinterpret_cast<UP>(player)==LocalPlayer()?reinterpret_cast<UP>(player):0,item,U32(effect),quantity?quantity:1);
  passiveChoiceActive=true;
  result=Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(player,effect,option);
  passiveChoiceActive=nested;
 }
 run_record::PostScope post;
 if(!nested&&!tarnished_fate::giving)relic_sys::OrbPicked();
 ability_roots::Acquired(reinterpret_cast<UP>(player),static_cast<U32>(effect),item,quantity,nested);
 ironeye_poison::Acquired(reinterpret_cast<UP>(player),poisonAcquisitionData,static_cast<U32>(effect),item,quantity,nested);
 if(!nested&&quantity&&(U32(effect)==tarnished_fate::Basics||U32(effect)==tarnished_fate::Wolf)&&item==(selection_abi::goodsCategoryBits|U32(effect))&&
    reinterpret_cast<UP>(player)==LocalPlayer())tarnished_fate::taken=true;
 if(!nested&&!scarabOwned&&!reedsOwned)EnqueuePassive(reinterpret_cast<UP>(player),static_cast<U32>(effect),item,quantity);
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
void CloseOwnedStone() noexcept {
 if(!OwnsStoneMenuToken())return;
 __try {Fn<void(__fastcall*)(void*)>(abi::menuCloseRva)(&stone.menu);}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("STONE_CLOSE_EXCEPTION|tx=%llu|success=%d",stone.serial,stone.success?1:0);}
}
void EndStone(const char* outcome) {
 // Native menu close is GLOBAL. It is safe only while BOTH native token parts
 // still identify our own view. Never close a replacement NPC/reward menu.
 CloseOwnedStone();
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
   if(owned)CloseOwnedStone(); // success was witnessed before the close, submit the debit once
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
bool NativeReward(UP player,U32 lot,U32 role,bool* emptyRejection=nullptr) {
 if(emptyRejection)*emptyRejection=true; // preflight can return before calling the factory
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
 if(emptyRejection)*emptyRejection=!accepted&&!privateInsert.created&&!privateGroup.count&&!privateGroup.root;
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
  if(IsAbyssRewardLot(lot)||lot==ab10_policy::MimicLot||core_services::WantRender()){const bool visual=MarkLocalRewardVisual();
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
void StyleTick(std::uint64_t now) noexcept;   // StyleLean.h, included further down
#include "LotteryTicket.h"
#include "DrawSword.h"
#include "FateWeaponPolicy.h"
namespace fate_weapon {void Tick(UP data, UP player, std::uint64_t now) noexcept;}   // FateWeapon.h
namespace run_counts {void Poll(std::uint64_t now,bool hub,U32 map) noexcept;}   // RunCounts.h
#include "QuestSystem.h"
#include "TarnishedFate.inc"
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
  // FB-eb04fde4. Never replay a created or ambiguous group. If only one lot was
  // explicitly rejected without a single record, keep just that half for one more tick.
  constexpr U32 pouchBit=1u,choiceBit=2u;
  const bool retry=request.scarabMissing!=0;
  if(retry&&(player!=request.scarabPlayer||GetTickCount64()-request.chosenAt>5000))return;
  const U32 send=retry?request.scarabMissing:(pouchBit|choiceBit);
  bool pouchEmpty=false,choiceEmpty=false;
  const bool pouch=(send&pouchBit)&&NativeReward(player,89762200u,role,&pouchEmpty);
  const bool talisman=(send&choiceBit)&&NativeReward(player,89762210u,role,&choiceEmpty);
  const U32 missing=(pouchEmpty?pouchBit:0u)|(choiceEmpty?choiceBit:0u);
  bool queued=false;
  if(!retry&&missing&&GetTickCount64()-request.chosenAt<=5000){
   request.scarabMissing=missing;request.scarabPlayer=player;
   AcquireSRWLockExclusive(&queueLock);
   if(queueSize<requests.size()){requests[(queueHead+queueSize)%requests.size()]=request;++queueSize;queued=true;}
   ReleaseSRWLockExclusive(&queueLock);
  }
  Log("TALISMAN_SCARAB_REWARD|tx=%llu|slot=%u|pick=%u|pouch_created=%d|talisman_created=%d|native_table=4000000|attempt_mask=%u|empty_mask=%u|queued=%d|retry=%d",
      request.sequence,role,request.ability==TalismanScarabSecond?2u:1u,pouch?1:0,talisman?1:0,send,missing,int(queued),int(retry));return;
 }
 if(request.ability==ab10_policy::Mimic){Log("AB10_MIMIC_REWARD|tx=%llu|slot=%u",request.sequence,role);relic_sys::ab10::MimicStart(player,role);return;}   //  质变：仿身: two private choices
 const U32 lot=ChoiceServiceRewardLot(request.ability);
 const bool accepted=NativeReward(player,lot,role);
 Log("REWARD_NATIVE_RETURN|tx=%llu|slot=%u|lot=%u|accepted=%d|visual_confirmation=GAMEPLAY_PENDING",request.sequence,role,lot,accepted?1:0);
 if(!accepted){Log("REWARD_REJECTED|tx=%llu|token_retained|no_automatic_replay",request.sequence);return;}
}
#include "ResolveMaleniaRecovery.h"
#include "ResolveHoarahSkill.h"
#include "ResolveMohgBloodTrade.h"
#include "TickGuard.h"
void TickImpl() {
 if(!installed.load(std::memory_order_acquire)||faulted.load()){return;}
 static UP previousData{},previousPlayer{};static std::uint64_t stableSince{},lastTick{};
 static tick_guard::Step sceneWatch{"clone_scene"},hubWatch{"quest_hub"};
 static tick_guard::Step relics{"relics"},blind{"blind_sword"},echo{"echo_release"},recluse{"recluse_tree"},spins{"lottery"},quests{"quest"},latent{"recluse_latent"},roots{"ability_roots"};
 const auto now=GetTickCount64();
 if(lastTick==now){
  if(const UP p=LocalPlayer();p&&p==previousPlayer&&ready.load()&&LocalData()==previousData){TICK_STEP(relics,relic_sys::hawk::Between(p));if(now>=sceneWatch.until){TICK_STEP(blind,blind_sword::Between(p));TICK_STEP(echo,echo_release::Frame(p));}}
  return;
 }
 lastTick=now;
 const UP data=LocalData(),player=LocalPlayer();const auto role=LocalSlot(data);
 {static LONG loggedSkips{};const LONG skips=clientDuplicateRewardSkips;
  if(skips!=loggedSkips){if(loggedSkips<20||skips/50!=loggedSkips/50)Log("CLIENT_KILL_REWARD_SKIP|slot=%u|total=%ld|host_and_players_1_3_generate",role,skips);loggedSkips=skips;}}
 const bool pointers=data&&player&&role&&Read<UP>(imageBase+0x3C10B68)&&Read<UP>(Read<UP>(imageBase+0x3C149D8)+8);
 // Retire actors while WorldChrMan is still available, even on frames that skip gameplay or rebind the player.
 const bool sameOwner=pointers&&data==previousData&&player==previousPlayer;
 TICK_STEP(sceneWatch,recluse_tree::WatchClones(sameOwner&&now-stableSince>=1500?player:0));
 if(now>=sceneWatch.until){
  TICK_STEP(blind,blind_sword::Watch());
  TICK_STEP(echo,echo_release::Watcher());
 }
 TICK_STEP(spins,lottery::Hub(now));
 TICK_STEP(hubWatch,quest::Hub(now));
 TICK("StyleTick",StyleTick(now));
 TICK_STEP(roots,ability_roots::Expedition(!quest::atHub.load()));
 TICK_STEP(latent,recluse_latent::HubReset());
 TICK("merchant_sell",merchant_sell::Watch(now));
 TICK("TickTalismanPouch",TickTalismanPouch(data,player,pointers&&data==previousData&&player==previousPlayer&&ready.load()));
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
 TICK("resolve_malenia",resolve_malenia::Tick(player,now));
 TICK("resolve_mohg",resolve_mohg::Tick(player,now));
 TICK("resolve_hoarah",resolve_hoarah::Tick(player,now));
 TICK_STEP(roots,ability_roots::Tick(player,now));
 TICK("TickFateSignals",TickFateSignals(player));
 TICK("ironeye_poison",ironeye_poison::Tick(player));
 TICK("undertaker_blink",undertaker_blink::Tick(player,now));
 TICK("undertaker_ult_iframes",undertaker_ult_iframes::Tick(player));
 TICK("private_trance",private_trance::AwakenTick(player));   // NightCurse 觉醒穿刺 (v17)
 TICK("jiahao_spawn",jiahao_spawn::PerfumeTick(player));
 TICK("private_trance",private_trance::GroundTick(player));   // NightCurse 圣土／血池 (v53)
 TICK("TickRaiderHitRock",TickRaiderHitRock(player));
 TICK("TickStone",TickStone(data,role,now));
 TICK("TickReward",TickReward(data,player,role));
 TICK("TickAbyssRewards",TickAbyssRewards(data,player,role));
 TICK_STEP(spins,lottery::Tick(data,player,role,now));
 TICK_STEP(latent,recluse_latent::Tick(data,player,now));
 TICK("fate_weapon",fate_weapon::Tick(data,player,now));   // before relic_sys::Tick: it reads the grace flag that one clears
 if(now>=hubWatch.until){TICK_STEP(quests,quest::Tick(data,player,role,now));}
 TICK("tarnished_fate",tarnished_fate::Tick(player,now));
 TICK_STEP(relics,relic_sys::Tick(data,player,now));
 if(now>=sceneWatch.until){
  TICK_STEP(recluse,recluse_tree::Tick(player,now));
   TICK("mirror_return",mirror_return::Tick(player,now));   // after the mirror settled its parry
  TICK("helen_exec",helen_exec::Tick(player,now));
  TICK_STEP(blind,blind_sword::Tick(player,now));
  TICK_STEP(echo,echo_release::Tick(player,now));
 }
 TICK("training_ground",training_ground::Tick(data,player,now));
 TICK("ability_keep",ability_keep::Tick(player,now));
}
template<class F> void Guarded(std::uint64_t t,F tick) noexcept {
 if(tick_guard::check&&!faulted.load()){
  if(const char* held=tick_guard::Held()){
   if(!tick_guard::stuckAt||tick_guard::waitingOn!=held){tick_guard::waitingOn=held;tick_guard::stuckAt=t;}
   else if(t-tick_guard::stuckAt>=3000){faulted=true;ready=false;Log("BRIDGE_EXCEPTION|disabled|lock=%s",held);}
   return;
  }
  tick_guard::check=false;tick_guard::stuckAt=0;tick_guard::waitingOn=nullptr;
 }
 if(t<tick_guard::whole.until)return;
 __try{tick();}
 __except(tick_guard::Filter(GetExceptionInformation(),recipientScope.thread==static_cast<LONG>(GetCurrentThreadId()))){
  InterlockedExchange(&recipientScope.thread,0);recipientScope.clientPermit=0;recipientScope.lotAuthorized=0;inventoryDepth=0;
  if(tick_guard::Faulted(t)){faulted=true;ready=false;Log("BRIDGE_EXCEPTION|disabled|no_transaction_retry");}
 }
}
void TickSafe() noexcept {Guarded(GetTickCount64(),&TickImpl);}
namespace beast_ride {void Frame() noexcept;}   // 队友骑大狗: every frame (TickImpl skips some above 64 fps)
#include "PackRuntime.h"
void __fastcall UpdateHook(void* task){originalUpdate(task);static std::atomic<bool> seen{};if(!seen.exchange(true))Log("UPDATE_CALLBACK_ACTIVE|game_update_seen|no_inventory_replay");TickSafe();beast_ride::Frame();TickSinnerInvasion();core_services::Dispatch();if(pack_v1::active.load())pack_v1::Tick();}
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
#include "ObjectChoiceSplit.h"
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
#include "SkillProcCooldown.h"   // 技艺辉剑／技艺雷击: 同一敌人 0.3 秒／1 秒一次
#include "AbyssFlagBridge.h"
int HubFlag() noexcept {abyss_flag_abi::Snapshot s{};return abyss_core_flags::SnapshotNow(s)?abyss_flag_abi::Bit(s,lottery::kHubFlag):-1;}
#include "RecluseLatent.h"
// Id09788f. Affinity replaces the only fixed AttachEffect. Do not make a shared
// affinity persistent or edit a rolled affix. Native carriers always take priority.
inline void quest::jiahao::AffinityPassives(UP player) noexcept {
    if (!player || !recluse_latent::EquipAbiOk()) return;
    const UP equip=Read<UP>(player+recluse_latent::kEquipOffset);
    if (!equip) return;
    constexpr U32 nox=1u,asimi=2u;
    U32 lost=0,native=0;
    for (UP i=0;i<6;++i) {
        const int id=Read<int>(equip+recluse_latent::kEquipIds+4*i,INT_MIN);
        if (id==INT_MIN) return;
        if (id<=0) continue;
        const U32 row=U32(id)&0x0FFFFFFFu;
        if (row%100u>25u) continue;
        const U32 aff=row/100u%100u;
        if (row/10000u==122u) {
            if (!aff) native|=nox;
            else if (aff==1 || aff==2 || (aff>=5 && aff<=11) || (aff>=14 && aff<=18) || aff==20) lost|=nox;
        } else if (row/10000u==325u) {
            if (aff==1 || aff==2 || (aff>=5 && aff<=8) || aff==13 || aff==16 || aff==18) lost|=asimi;
            else if (!aff || (aff>=9 && aff<=11) || aff==14 || aff==15 || aff==17) native|=asimi;
        }
    }
    if (!lost && !wstate.supplied) return;
    const auto restore=[&](U32 family,U32 bit,U32 effect) {
        if (native&family) return;
        if (lost&family) {
            if (!HasAbility(player,effect) && ApplyEffect(player,effect)) wstate.supplied|=bit;
        } else if (wstate.supplied&bit) {
            RemoveSignal(player,effect);
            if (!HasAbility(player,effect)) wstate.supplied&=~bit;
        }
    };
    restore(nox,1,quest_jiahao::NoxPassive);
    restore(asimi,2,quest_jiahao::AsimiCritPassive);
    restore(nox,4,97730028u); // Arcane +2 was moved into 97735032 with the parry effect.
}
#include "AllKnowingOath.h"
#include "CatalystCrit.h"   // 法杖、圣印记处决 算魔法 / 祷告
#include "RewardEligibility.h"
#include "TalismanPouch.h"
#include "AbyssSeedScarab.h"
#include "UndertakerPrivateTrance.h"
#include "RaiderHitRock.h"
#include "ScholarCameraAim.h"
#include "IroneyePoisonBurst.h"
#include "UndertakerBlink.h"
#include "UndertakerQuakeOnThrow.h"   // NightCurse v48 震地 on the throw
inline UP StyleAttackRow(U32 attack) noexcept {return ut_quake::lookup?ut_quake::Row(ut_quake::PcTable,int(attack)):0;}
void StyleTick(std::uint64_t now) noexcept {style::attackRow=&StyleAttackRow;style::Tick(now);}
#include "JiahaoSpawnHook.h"   //  嘉豪之路 v3: 黑月大剑 wave roll + 想象中的敌人 orb tracking for the camera
#include "IroneyeTripleDamage.h"
namespace relic_sys::items {bool Paused() noexcept;}
#include "SinnerInvasion.h"
namespace ironeye_triple::crit_vital {
inline bool PlayerSinner(UP actor,Victim& v,U32& npc) noexcept {
 sinner_blight::Look s{};
 if(!actor||actor==LocalPlayer()||!sinner_blight::See(actor,s)||!s.player||!s.handle||s.handle==~std::uint64_t{})return false;
 v={};v.actor=actor;v.handle=s.handle;v.hp=s.hp;v.maximum=s.maxHp;npc=s.npc;return true;   // v.enemy stays false
}
}
#include "UndertakerUltIframes.h"   // after the sinner runtime: shares its 绝招 i-frame table
#include "RelicSystem.h"
#include "JiahaoHaoyi.h"   //  嘉豪之路 豪意值 v5: teammates in view (needs relic_sys::ab10's roster)
#include "PlayerClone.h"   // 玩家复制体 (r21v6, 隐士魔女幻步首用)
#include "JumpCardsBurst.h"   // 落叶丹恩的盟誓: the shockwave on the enemy the skill hit
#include "RecluseTree.h"   // 隐士 r21 天赋树原生层 (水镜／纯粹元素／契约／留痕／深红烙印／鲜血咏唱／苦修／血棘爆发)
#include "MirrorReturn.h"   // 隐士 魔女的水镜: 弹反后按 R1 瞬移回去处决
#include "HelenExecution.h"   // 复仇者 召唤海伦处决／背刺
#include "BlindSword.h"   // 执行者 盲剑节点 (影切／重影斩／斩厄立身)
#include "EchoRelease.h"   // 潜在能力 残影释放
#include "AbilityQuietShake.h"   // actors called by a potential ability never shake the camera
#include "WeaponSell.h"   // 局内卖武器: 地面武器球的「使用」行改「卖出」（任务：流浪商人）
#include "MerchantSell.h"   // 商人处出售: 商人对话「出售」打开的强化菜单改成卖出
#include "AbilityReroll.h"
#include "TrainingGround.h"   // 训练场 : Abyss 训练场页的武器／护符／潜在能力／敌人
#include "BeastRide.inc"   // 队友骑执行者大狗
#include "FateWeapon.h"   // 命运武器
#include "RunRecord.inc"   // 记录 : what the run gave and took, for Abyss
#include "FateRerollText.inc"   // 命运武器
#include "RunCounts.h"   // what is alive, once a minute
#include "OrbMarkerVisibility.h"
#include "AbyssCoreHealth.h"
#include "KillStackRecovery.h"
#include "AbilityKeep.h"   // abilities past the 50th save slot across a reconnect
#include "TickGuardLocks.inc"   // every lock the tick can take
#include "HoldLockDowned.inc"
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
 (void)skill_proc_cooldown::Prepare(memory,start,patches);   // optional : a miss leaves every hit striking
 (void)relic_sys::general_v1::Prepare(patches);
 (void)relic_sys::jump_cards::Prepare(patches);   // optional: without it the two cards that fly are not offered
 if(!AddRewardEligibilityPatches(memory,start,patches)){Log("INSTALL_REJECT|reward_eligibility_required|no_partial_install");return 0;}
 if(!AddTalismanPouchPatch(memory,start,patches))return 0;
 if(!private_trance::Prepare(memory,start,patches)){Log("INSTALL_REJECT|private_trance_required|no_partial_install");return 0;}
 (void)undertaker_ult_iframes::Prepare(memory,start,patches);   // optional: 血债血偿 绝招 without i-frames
 (void)ability_shake::Prepare(memory,start,patches);
 (void)ut_quake::Prepare(memory,start,patches);   // optional (v48): 震地 fires when the attack is made
 (void)helen_exec::Prepare(memory,start,patches);   // optional : a miss leaves the family summons as they are
 (void)jiahao_spawn::Prepare(memory,start,patches);   // optional : a miss leaves 黑月大剑 waves upright, camera on the fixed hold
 if(!raider_rock::Prepare(memory,start,patches)){Log("INSTALL_REJECT|raider_hit_rock_required");return 0;}
 (void)scholar_camera::Prepare(memory,start,patches);
 relic_sys::hero_a::Install(memory,start,patches);
 if(!ironeye_poison::Prepare(memory,start,patches)||!ironeye_triple::Prepare(memory,start,patches)){Log("INSTALL_REJECT|ironeye_native_damage_required");return 0;}
 if(!ability_save::Prepare(memory,start,patches))Log("ABILITY_SAVE_SKIP|writer_guard");
 (void)native_choice_visual::Prepare(memory,start,patches);
 (void)object_choice_split::Prepare(memory,start,patches);   // optional: a guard miss keeps native grouping
 const bool sinnerUltIframes=sinner_invasion::PrepareUltIframes(memory,start,patches);   // optional: a guard miss keeps native i-frames
 const bool sinnerShare=sinner_share::Prepare(memory,start,patches);   // optional: a guard miss keeps 罪人 solo-only
#if ELDENNR_COOP_TEST_BUILD
 const bool sinnerFaultTest=ELDENNR_COOP_FAULT_TEST&&sinnerShare&&sinner_share::fault_test::Prepare(memory,start,patches);   // 联机 only
#endif
 (void)relic_sys::Prepare(memory,start,patches);   // 遗物大改: optional pieces log what they could guard
 (void)relic_sys::ab10::Prepare(patches);   //  调香师 / 道具恢复: optional, own page (a guard miss leaves items as they are)
 (void)relic_sys::skillcharge::b2b::Prepare(patches);   //  回归基本功: optional, own page (a guard miss only stops healing at a full gauge)
 (void)recluse_tree::Prepare(patches);   // 隐士 r21 天赋树: optional, own page
 (void)echo_release::tint::Prepare(patches);   // 残影释放: optional, own page, no entry of GameplayFixes (a guard miss leaves its effects as bright as the player's)
 (void)weapon_sell::Prepare(memory,start,patches);   // optional: a guard miss keeps the native prompt
 (void)merchant_sell::Prepare(memory,start,patches);   // optional: a guard miss keeps the reinforce menu as it is
 if(ability_reroll::Prepare(memory,start,patches)){
  ability_reroll::gear::Install(memory,start,patches);
  relic_sys::peers::placeReady=ability_reroll::gear::place::Install(memory,start,patches);
  Log("ABILITY_PLACE_PREPARED|wire_v1=%u",unsigned(relic_sys::peers::placeReady));
 }
 (void)orb_marker::Prepare(memory,start,patches);   // optional: a guard miss keeps the native marker list
 U8* clientMemory=nullptr;
 if(nrsc){clientMemory=static_cast<U8*>(NearMemory(nrsc,seamless_compat::ImageSize(nrsc)));if(!clientMemory){Log("INSTALL_REJECT|client_scope_near_memory");return 0;}
  auto gate=ScopedClientRewardGate(nrsc+six_abi::acceptedRva,nrsc+six_abi::rejectedRva,LiveClientDuplicateSlots());memcpy(clientMemory,gate.b.data(),gate.b.size());
  auto patch=JumpPatch(nrsc+six_abi::gateRva,six_abi::gateBytes.data(),six_abi::gateBytes.size(),reinterpret_cast<UP>(clientMemory));if(!patch.address)return 0;patches.push_back(patch);
  DWORD old;if(!VirtualProtect(clientMemory,0x10000,PAGE_EXECUTE_READ,&old))return 0;FlushInstructionCache(GetCurrentProcess(),clientMemory,gate.b.size());}
 DWORD protection;if(!VirtualProtect(memory,0x10000,PAGE_EXECUTE_READ,&protection)){Log("INSTALL_REJECT|trampoline_protection");return 0;}FlushInstructionCache(GetCurrentProcess(),memory,0x10000);
 const UP teamDtorGuard=team_ai::Prepare(patches);
 const UP rideCameraGuard=beast_ride::Prepare(patches);   // optional: a guard miss keeps the native camera
 const bool killStackPrepared=kill_stack::Prepare(patches);
 hold_downed::InstallPlan downedLock; downedLock.Prepare(patches);
 // two patches over the same bytes silently drop one feature (技艺雷击 lost its callsite to 毒爆 this way).
 for(std::size_t i=0;i<patches.size();++i)for(std::size_t j=i+1;j<patches.size();++j)
  if(patches[i].address<patches[j].address+patches[j].before.size()&&patches[j].address<patches[i].address+patches[i].before.size())
   Log("INSTALL_PATCH_OVERLAP|first=%zu|second=%zu|rva=%llX|rva2=%llX",i,j,static_cast<unsigned long long>(patches[i].address-imageBase),static_cast<unsigned long long>(patches[j].address-imageBase));
#include "AbyssCoreInstallLoop.inc"
 downedLock.Report();
 team_ai::Report(teamDtorGuard,ok);
 beast_ride::Report(rideCameraGuard,ok);
 Log("KILL_STACK_INSTALL|guard=%u|installed=%u",unsigned(killStackPrepared),
     unsigned(ok&&killStackPrepared&&Read<UP>(imageBase+kill_stack::playerSlot)==reinterpret_cast<UP>(&kill_stack::Hook)));
 sinner_invasion::UltIframesCommit(ok&&sinnerUltIframes);sinner_share::Commit(ok&&sinnerShare);
#if ELDENNR_COOP_TEST_BUILD
 sinner_share::fault_test::Commit(ok&&sinnerFaultTest);
#endif
 Log(ok?"ACTIVE|LocalRewardForge-private-choice-menu-v5|scoped_client_gate|slots_1_to_6_with_verified_nrsc|native_reward_visibility_enabled|passive_choice_ingress|packed_goods_debit|nrsc_detours_preserved|single_local_recipient|native_orb_only|ancient_stone_use_and_volcano_quota_hooks_removed|all_gameplay_pending":"INSTALL_REJECT|prepared_transaction_not_usable|inspect_exact_failure_details|no_unsafe_retry");return 0;
}
#include "CoreServices.h"
#include "PackApi.h"
#ifndef NATIVE_SELFTEST
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){moduleHandle=module;DisableThreadLibraryCalls(module);auto thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}return TRUE;}
#else
#include "PrivateAbilityOriginFixtures.inc"
#include "RunRecordFixtures.inc"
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
#include "KillStackRecoveryFixtures.inc"
#include "AbilityKeepFixtures.inc"
#include "TickGuardFixtures.inc"
#include "AllKnowingOathFixtures.inc"
#include "AscFirstRunesFixtures.inc"
#include "FateWeaponFixtures.inc"
#include "RelicShootFixtures.inc"
#include "RelicPayFixtures.inc"
int main(){
 if(!run_counts::Test())return 218;
 if(relic_shoot_fixtures::Run()!=0)return 216;
 if(asc_first_test::Check()!=0)return 214;
 if(relic_pay_test::Check()!=0)return 217;
 if(run_record::Fixtures()!=0)return 210;
 if(fate_weapon::Fixtures()!=0)return 211;
 if(kill_stack_test::Run()!=0)return 198;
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
 if(ability_shake::Fixtures()!=0)return 205;
 if(jiahao_spawn::Fixtures()!=0)return 107;
 if(quest::jiahao::ParryFixtures()!=0)return 107;
 if(object_choice_split::Fixtures()!=0)return 105;
 if(orb_marker::Fixtures()!=0)return 106;
 if(recluse_latent::Fixtures()!=0)return 107;
 if(all_knowing_test::Run()!=0)return 207;
 if(recluse_tree::Fixtures()!=0)return 108;
 if(const int back=mirror_return::SelfTest()){printf("MIRROR_RETURN_FIXTURE_FAIL|%d\n",back);return 208;}
 if(const int crit=catalyst_crit::SelfTest()){printf("CATALYST_CRIT_FIXTURE_FAIL|%d\n",crit);return 209;}
 if(const int wait=skill_proc_cooldown::SelfTest()){printf("SKILL_PROC_COOLDOWN_FAIL|%d\n",wait);return 219;}
 if(const int helen=helen_exec::SelfTest()){printf("HELEN_EXEC_FIXTURE_FAIL|%d\n",helen);return 210;}
 if(!hold_downed::Fixtures()){puts("HOLD_LOCK_FIXTURE_FAIL");return 220;}
 if(const int ride=beast_ride::Fixtures()){printf("BEAST_RIDE_FIXTURE_FAIL|%d\n",ride);return 109;}
#if ELDENNR_COOP_TEST_BUILD
 if(sinner_share::fault_test::Fixtures()!=0)return 104;
#endif
 {
   // a try increments the counter, a deferred request must remain completely untouched.
   namespace orb = relic_sys::eng;
   alignas(UP) U8 actor[0x1c0]{},modules[0x70]{},physics[0xa0]{};
   const UP who=reinterpret_cast<UP>(actor);
   *reinterpret_cast<UP*>(actor+0x1b8)=reinterpret_cast<UP>(modules);
   *reinterpret_cast<UP*>(modules+0x68)=reinterpret_cast<UP>(physics);
   *reinterpret_cast<UP*>(physics+8)=who;
   const auto oldGround=orb::ground; const auto oldNext=orb::nextOrb;
   const auto oldHead=orb::queue[0];
   if(orb::queued || LocalPlayer())return 201;
   orb::ground.landed=true;
   bool ok=true;
   for(char why : {'S','X','B','L'}){
     orb::queued=0;orb::nextOrb=0;orb::Queue(1,2,1,why);
     physics[0x92]=physics[0x93]=0;
     for(U32 step=1;step<=6;++step){
       if(orb::Landed(who,step*2000u))orb::PayOrb(who,step*2000u);
       if(why=='L')break;
     }
     const auto& head=orb::queue[0];
     if(why=='L'){ok=ok&&head.tries==1;continue;}
     ok=ok&&orb::queued==1&&head.why==why&&head.c[0]==1&&head.c[1]==2&&head.c[2]==1&&head.tries==0&&orb::nextOrb==0;
     physics[why=='B'?0x93:0x92]=1;
     orb::PayOrb(who,14000);
     ok=ok&&orb::queued==1&&head.tries==1&&orb::nextOrb==15200;
   }
   orb::queued=0;orb::queue[0]=oldHead;orb::nextOrb=oldNext;orb::ground=oldGround;
   printf("HUNT_ORB_GROUND_%s|S,X,B wait in air, retry on landing; L unchanged\n",ok?"PASS":"FAIL");
   if(!ok)return 202;
 }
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
 {
   namespace fill=relic_sys::hpfill;
   const auto savedLast=fill::last;const auto savedAt=fill::putAt.load();
   const auto savedLogs=fill::logs;const auto savedChr=fill::batchChr;const auto savedBatch=fill::batchAt;
   alignas(UP) U8 actor[0x1c0]{},health[0x180]{};
   const UP who=reinterpret_cast<UP>(actor);UP module=reinterpret_cast<UP>(health);
   *reinterpret_cast<UP*>(actor+0x1b8)=reinterpret_cast<UP>(&module);
   *reinterpret_cast<UP*>(health+8)=who;
   int& hp=*reinterpret_cast<int*>(health+0x140);
   int& mx=*reinterpret_cast<int*>(health+0x144);
   auto check=[&](int oldHp,int curr,int maximum,bool batch,int expected,std::uint64_t age=32){
     fill::last={who,oldHp,260};
     fill::batchChr=who;fill::batchAt=batch?9427593:0;
     hp=curr;mx=maximum;fill::putAt.store(9427593);
     fill::Frame(who,9427593+age);
     return hp==expected&&fill::last.hp==expected;
   };
   bool ok=check(260,267,1044,true,1044)&&check(260,267,1044,false,267)
      &&check(250,267,1044,true,267)&&check(260,259,1044,true,259)
      &&check(260,267,1044,true,267,4001)&&check(260,260,1044,false,1044)
      &&check(260,260,260,true,260)&&check(260,1044,1044,true,1044)
      &&check(260,0,1044,true,0);
   fill::last={who+8,260,260};
   fill::batchChr=who;fill::batchAt=9427593;
   hp=267;mx=1044;fill::Frame(who,9427625);
   ok=ok&&hp==267;
   fill::last={who,260,260};fill::batchChr=who+8;   // another actor's batch
   hp=267;mx=1044;fill::Frame(who,9427625);ok=ok&&hp==267;
   // a whole death as logged (0/1200 -> 840/840, rows on, the max 2.8 s later with a tick), then damage inside the window
   fill::last={who,0,1272};fill::batchAt=0;fill::putAt.store(9000000);
   hp=0;mx=1200;fill::Frame(who,9427000);hp=840;mx=840;fill::Frame(who,9427500);ok=ok&&hp==840;
   fill::batchChr=who;fill::batchAt=9427593;fill::putAt.store(9427593);
   for(int f=1;f<88;++f){fill::Frame(who,9427593+f*32);ok=ok&&hp==840;}
   hp=848;mx=1200;fill::Frame(who,9427593+2812);ok=ok&&hp==1200;
   hp=900;fill::Frame(who,9427593+2844);ok=ok&&hp==900;
   hp=908;mx=1300;fill::Frame(who,9427593+2876);ok=ok&&hp==908;
   fill::last=savedLast;fill::putAt.store(savedAt);fill::logs=savedLogs;fill::batchChr=savedChr;fill::batchAt=savedBatch;
   printf("RELIC_ENTRY_HP_%s|260/260 -> 267/1044; respawn 840/840 -> 848/1200; normal, wounded, damaged, expired, dead and owner changes protected\n",ok?"PASS":"FAIL");
   if(!ok)return 203;
 }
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
 {   // every snapshot (5 s keep and the title-trip End both go through Fill) carries savedAt, and Start's rule takes it back
  using namespace relic_sys;
  runsave::File f{};runsave::Fill(f,GetTickCount64());
  const std::int64_t t=runsave::Unix();
  bool ok=f.savedAt>0&&t>=f.savedAt&&t-f.savedAt<=2&&runsave::Fresh(f);
  runsave::File g=f;g.savedAt=0;ok=ok&&!runsave::Fresh(g);                       // old files: never taken back
  g.savedAt=t-runsave::MaxAgeS+60;ok=ok&&runsave::Fresh(g);                       // 3 h window, inside
  g.savedAt=t-runsave::MaxAgeS-60;ok=ok&&!runsave::Fresh(g);                      // outside
  g.savedAt=t+600;ok=ok&&!runsave::Fresh(g);                                      // from the future
  if(!ok){printf("RUN_SAVE_STAMP_FAIL\n");return 210;}
  printf("RUN_SAVE_STAMP_PASS|fill_stamps|fresh|zero_rejected|stale_rejected|future_rejected\n");
 }
 {   //  无赖反馈 百战不殆 byte after the v7 run file (only when non-zero), v7 readers keep the prefix
  using namespace relic_sys;
  wchar_t prior[1024]{};wcscpy_s(prior,store.path);
  wchar_t dir[MAX_PATH]{};GetTempPathW(MAX_PATH,dir);swprintf_s(store.path,L"%sraider-runsave.relics",dir);
  wchar_t file[1100]{};bool ok=runsave::Path(file);
  auto bytes=[&]{WIN32_FILE_ATTRIBUTE_DATA a{};return GetFileAttributesExW(file,GetFileExInfoStandard,&a)?a.nFileSizeLow:0u;};
  const U8 priorRaider=run.raider;
  runsave::File f{},g{};
  run.raider=17;runsave::Fill(f,GetTickCount64());
  ok=ok&&f.size==runsave::RaiderBaseBytes&&f.raider==17&&runsave::Write(f)&&bytes()==runsave::RaiderBaseBytes+1;
  ok=ok&&runsave::Read(g)&&g.raider==17&&g.size==runsave::RaiderBaseBytes&&g.savedAt==f.savedAt;
  run.raider=0;runsave::Fill(f,GetTickCount64());
  ok=ok&&runsave::Write(f)&&bytes()==runsave::RaiderBaseBytes&&runsave::Read(g)&&g.raider==0;
  f.raider=51;ok=ok&&runsave::Write(f)&&!runsave::Read(g);
  f.raider=0;f.version=6;f.size=runsave::SizeV6;
  {HANDLE h=CreateFileW(file,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);DWORD put=0;
   ok=ok&&h!=INVALID_HANDLE_VALUE&&WriteFile(h,&f,runsave::SizeV6,&put,nullptr)&&put==runsave::SizeV6;if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
  g.raider=9;ok=ok&&runsave::Read(g)&&g.version==runsave::Version&&g.size==runsave::RaiderBaseBytes&&g.raider==0;
  DeleteFileW(file);run.raider=priorRaider;wcscpy_s(store.path,prior);
  if(!ok){printf("RUN_SAVE_RAIDER_FAIL\n");return 213;}
  printf("RUN_SAVE_RAIDER_PASS|v7=%u|trailer|zero_omitted|over50_rejected|v6_upgrade\n",unsigned(runsave::RaiderBaseBytes));
 }
 {   // 定时补给 at the stack size without 携带上限 (items::BaseOf / RegrantCount / the stack notes)
  using namespace relic_sys::items;
  bool ok=ScaleBy(2,150)==5&&ScaleBy(3,150)==8&&ScaleBy(8,150)==20&&ScaleBy(2,25)==3&&ScaleBy(4,150)==10&&ScaleBy(2,0)==2;
  ok=ok&&BaseOf(5,2,4,150)==2&&BaseOf(10,2,4,150)==4&&BaseOf(8,3,6,150)==3&&BaseOf(7,2,4,150)==0&&BaseOf(4,2,4,0)==4;
  ok=ok&&RegrantCount(15,5,2)==6&&RegrantCount(60,20,8)==24&&RegrantCount(24,8,3)==9&&RegrantCount(9,3,2)==6
      &&RegrantCount(1,5,2)==1&&RegrantCount(99,20,8)==40&&RegrantCount(6,2,2)==6&&RegrantCount(0,5,2)==0;
  unsigned cases=0;   // every bag size the 道具 rows have (ordinary 1..12, scholar 2..12), every grade, 1..3 clicks
  for(int base=1;base<=12&&ok;++base)for(int other=1;other<=12&&ok;++other)for(int p:{25,50,75,100,125,150})for(U32 clicks=1;clicks<=3;++clicks){
   const int cap=ScaleBy(base,p);const U32 held=clicks*static_cast<U32>(cap);
   ok=ok&&BaseOf(cap,base,other,p)==base&&BaseOf(cap,other,base,p)==base&&(held>99||RegrantCount(held,cap,base)==clicks*static_cast<U32>(base));++cases;
  }
  NoteStacks(true);NoteStack(0x4000012Cu,5,2);int c=0,b=0;ok=ok&&StackOf(0x4000012Cu,c,b)&&c==5&&b==2;
  NoteStack(0x4000012Cu,10,4);ok=ok&&StackOf(0x4000012Cu,c,b)&&c==10&&b==4;   // the newer grant of the same 道具 wins
  NoteStack(0x400006A4u,20,20);ok=ok&&!StackOf(0x400006A4u,c,b);               // no raise: not noted
  NoteStacks(false);NoteStack(0x400006A4u,20,8);ok=ok&&!StackOf(0x400006A4u,c,b); // not the local player's grant
  ok=ok&&StackOf(0x4000012Cu,c,b);NoteStacks(true);ok=ok&&!StackOf(0x4000012Cu,c,b);NoteStacks(false);
  if(!ok){printf("REGRANT_BASE_FAIL\n");return 211;}
  printf("REGRANT_BASE_PASS|cases=%u|scale|base_of|count|notes\n",cases);
  {   // back in the run without a sortie grant (ResumeCount), and the kept supply once the owner's id comes late (SupplyBack)
   const Run prior=run;
   bool good=ResumeCount(9,5,2)==4&&ResumeCount(5,5,2)==2&&ResumeCount(15,5,2)==6&&ResumeCount(3,5,2)==2&&ResumeCount(2,5,2)==2&&ResumeCount(1,5,2)==1&&
    ResumeCount(4,3,1)==2&&ResumeCount(30,15,6)==12&&ResumeCount(6,2,2)==6&&ResumeCount(0,5,2)==0;
   for(int base=1;base<=12;++base)for(int p:{25,50,75,100,125,150}){const int cap=ScaleBy(base,p);U32 last=0;
    for(U32 held=0;held<=99;++held){const U32 g=ResumeCount(held,cap,base);good=good&&g<=held&&g>=last&&(held%static_cast<U32>(cap)||g==held/static_cast<U32>(cap)*static_cast<U32>(base));last=g;}}
   NoteStacks(true);good=good&&!AnyStack();NoteStack(0x4000012Cu,5,2);good=good&&AnyStack();NoteStacks(true);NoteStacks(false);good=good&&!AnyStack();
   const U32 id[]={0x40000564u,0x40000DACu},count[]={4,2};
   run=Run{};run.n=2;run.id[0]=0x40000DACu;run.count[0]=9;run.id[1]=0x40002B05u;run.count[1]=3;run.ms=130000;
   SupplyBack(id,count,2,1000000,2);   // idle: kept counts, the bag's own 道具 drops out, the missing one waits
   good=good&&run.n==3&&run.count[0]==2&&run.count[1]==0&&run.id[2]==0x40000564u&&run.count[2]==4&&run.ms==1130000&&run.grants==2&&run.next>=run.n;
   run=Run{};run.n=2;run.id[0]=0x40000DACu;run.count[0]=9;run.id[1]=0x40000564u;run.count[1]=10;run.next=1;run.grants=1;run.ms=490000;run.pass=Pass{1,8,false};
   SupplyBack(id,count,2,480000,1);   // in the middle of a pass
   good=good&&run.n==2&&run.next==1&&run.count[1]==4&&run.pass.left==4&&run.grants==2&&run.ms==970000;
   SupplyBack(id,count,49,1,1);good=good&&run.grants==2;   // a broken file changes nothing
   run=prior;
   if(!good){printf("REGRANT_RESUME_FAIL\n");return 211;}
   printf("REGRANT_RESUME_PASS|bag|late_owner|mid_pass|bad_count\n");
  }
  {   // 定时补给 one slot a call against a bag that takes one slot a call (0x57A0F0), and the wait in the air / cutscene
   using namespace relic_sys::items;unsigned bags=0,oldFell=0;bool good=true;
   for(int cap=1;cap<=12;++cap)for(int open=0;open<cap;++open)for(int slots=0;slots<=6;++slots)for(U32 n=1;n<=40;++n){
    const auto native=[cap](int& part,int& empty,U32 give)->U32{   // the open stack first, else one new stack; -> taken
     if(part){const U32 in=std::min<U32>(give,static_cast<U32>(cap-part));part=(part+static_cast<int>(in))%cap;return in;}
     if(!empty)return 0;
     --empty;const U32 in=std::min<U32>(give,static_cast<U32>(cap));part=static_cast<int>(in)%cap;return in;};
    int part=open,empty=slots;U32 got=0,calls=0,piles=0;Pass p{0,n,false};
    for(bool done=false;!done;){
     const U32 share=SlotShare(p,part?cap-part:0,cap);if(!share||++calls>64){good=false;break;}
     const U32 in=native(part,empty,share);got+=in;piles+=in<share;done=Took(p,share,in);}
    const U32 room=static_cast<U32>((open?cap-open:0)+slots*cap);
    good=good&&got==std::min(n,room)&&piles<=2;++bags;
    int part1=open,empty1=slots;oldFell+=native(part1,empty1,n)<std::min(n,room);
   }
   good=good&&oldFell>0&&SlotShare(Pass{0,6,false},0,2)==2&&SlotShare(Pass{0,6,false},1,2)==1&&SlotShare(Pass{0,1,false},2,5)==1&&
    SlotShare(Pass{0,4,true},0,2)==4&&SlotShare(Pass{0,4,false},0,0)==4;
   ULONGLONG since=0;
   good=good&&!Hold(since,false,1000)&&!since&&Hold(since,true,1000)&&since==1000&&Hold(since,true,1000+kHoldMaxMs-1)&&
    !Hold(since,true,1000+kHoldMaxMs)&&!Hold(since,true,5000+kHoldMaxMs)&&!Hold(since,false,6000+kHoldMaxMs)&&!since&&Hold(since,true,7000+kHoldMaxMs);
   if(!good){printf("REGRANT_SLOT_FAIL\n");return 211;}
   printf("REGRANT_SLOT_PASS|bags=%u|one_record_fell=%u|hold\n",bags,oldFell);
  }
 }
 { // 72-net: a temporarily unreadable relic file must never be treated as a new lane.
   namespace rs = relic_sys;
   wchar_t folder[MAX_PATH]{}, file[MAX_PATH]{};
   const DWORD size=GetTempPathW(MAX_PATH,folder);
   if(!size || size>=MAX_PATH || !GetTempFileNameW(folder,L"r72",0,file))return 212;
   HANDLE writer=CreateFileW(file,GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   if(writer==INVALID_HANDLE_VALUE)return 212;
   constexpr char sample[]="EldenNR.Relics 3\nm 4 0 88 88 3 1\nv 0 1\ne 0 1 87 0 0 0 0 0 0\ng\n";
   DWORD n=0;
   const bool wrote=WriteFile(writer,sample,sizeof(sample)-1,&n,nullptr)&&n==sizeof(sample)-1;
   auto prev=std::move(rs::store);
   auto ledger=std::move(rs::seal::ledger);
   const auto stats=rs::sealStats;
   const auto version=rs::fileVersion,lost=rs::customLost;
   const bool due=rs::sealLogDue;
   auto reset=[&](){rs::store=rs::Store{};wcscpy_s(rs::store.path,file);};
   reset();
   rs::Load();
   const bool premature=rs::store.loaded;
   CloseHandle(writer);
   if(premature){rs::Gift();if(rs::store.dirty)rs::Save();}
   if(!rs::store.loaded)rs::Load();
   const bool recovered=rs::store.loaded&&rs::store.unlocked==4&&rs::store.active[0]==1&&rs::store.equip[0][1][0]==87;
   HANDLE reader=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   char buf[sizeof sample]{};
   const bool intact=reader!=INVALID_HANDLE_VALUE&&ReadFile(reader,buf,sizeof buf,&n,nullptr)&&n==sizeof(sample)-1&&!memcmp(buf,sample,n);
   if(reader!=INVALID_HANDLE_VALUE)CloseHandle(reader);
   reset();
   HANDLE empty=CreateFileW(file,GENERIC_WRITE,0,nullptr,TRUNCATE_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   if(empty!=INVALID_HANDLE_VALUE)CloseHandle(empty);
   wchar_t bak[1100]{};swprintf_s(bak,L"%s.bak",file);
   auto put=[&](const wchar_t* path,const void* data,DWORD size){HANDLE f=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);DWORD k=0;const bool done=f!=INVALID_HANDLE_VALUE&&(!size||(WriteFile(f,data,size,&k,nullptr)&&k==size));if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);return done;};
   auto has=[&](const wchar_t* path){HANDLE f=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);char x[4096]{};DWORD k=0;const bool ok=f!=INVALID_HANDLE_VALUE&&ReadFile(f,x,sizeof x-1,&k,nullptr)&&strstr(x,"e 0 1 87 ")!=nullptr;if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);return ok;};
   DeleteFileW(bak);rs::Load();
   bool deferEmpty=empty!=INVALID_HANDLE_VALUE&&rs::store.loaded&&rs::store.recastSeen&&!rs::store.fromBak;   // no copy: nothing to wait for
   constexpr char zero[sizeof sample]{};
   for(const DWORD blank:{0ul,static_cast<DWORD>(sizeof zero)}){   // cut off, or all zero: the copy takes over and is kept until the file is whole again
    reset();const bool set=put(file,zero,blank)&&put(bak,sample,sizeof(sample)-1);rs::Load();
    const bool back=set&&rs::store.loaded&&rs::store.fromBak&&rs::store.dirty&&rs::store.equip[0][1][0]==87;
    const bool saved=rs::Save()&&has(file)&&has(bak)&&!rs::store.fromBak;
    deferEmpty=deferEmpty&&back&&saved;
   }
   {wchar_t nowhere[1100]{};swprintf_s(nowhere,L"%s.none\\x.txt",file);reset();wcscpy_s(rs::store.path,nowhere);rs::Load();deferEmpty=deferEmpty&&rs::store.loaded;}   // no folder yet: a new lane
   {wchar_t lp[700]{};if(rs::seal::LedgerPath(lp,file,false))DeleteFileW(lp);}   // the saves above signed into a ledger of their own
   DeleteFileW(bak);reset();
   const bool removed=DeleteFileW(file)!=FALSE;
   rs::Load();
   const bool fresh=removed&&rs::store.loaded&&rs::store.recastSeen;
   rs::store=std::move(prev);rs::seal::ledger=std::move(ledger);
   rs::sealStats=stats;rs::sealLogDue=due;rs::fileVersion=version;rs::customLost=lost;
   const bool ok=wrote&&!premature&&recovered&&intact&&deferEmpty&&fresh;
   printf("RELIC_STORE_RETRY_%s|opened_locked=%d|intact=%d|recovered=%d|blank_from_backup=%d|fresh=%d\n",
          ok?"PASS":"FAIL",premature,intact,recovered,deferEmpty,fresh);
   if(!ok)return 212;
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
 InterlockedExchange(&recipientScope.thread,0);VirtualFree(raw,0,MEM_RELEASE);const auto transactionChecks=TransactionFixtures();if(transactionChecks<60)return 6;if(SeamlessFixtures()<100)return 7;if(TickGuardFixtures()<20)return 8;
 printf("STATIC_NATIVE_SELFTEST_PASS|checks=%u|actual_machine_branches|ancient_stone_ordinary_consumption|seed_notification_exact_once|ordinary_consumption_unchanged|single_recipient_and_passthrough\n",checks);return 0;
}
#endif
