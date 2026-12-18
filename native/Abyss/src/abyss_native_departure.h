// Native confirm adapter. Native code owns party readiness and departure.
// The accepted callback is observed, NEVER manufactured as the entry point.
#pragma once
#include <atomic>
#include <mutex>
#include <array>
#include <cstdint>
#include <cstring>
#include <Windows.h>
#include <MinHook.h>
#include "abyss_native_menu.h"
#include "native_departure_contract.h"
#include "deep_night.h"
namespace abyss_departure {
using Address=std::uintptr_t;
enum class InstallStage:int {NotAttempted,ImagePath,HashRead,HashMismatch,MenuContract,RelocationContract,SignatureRead,SignatureBytes,ConfirmVtable,CreateHook,QueueHook,ApplyHooks,Ready};
inline const char* StageName(InstallStage s){switch(s){
 case InstallStage::ImagePath:return "image_path";case InstallStage::HashRead:return "hash_read";
 case InstallStage::HashMismatch:return "hash_mismatch";case InstallStage::MenuContract:return "menu_contract";
 case InstallStage::RelocationContract:return "relocation_contract";case InstallStage::SignatureRead:return "signature_read";
 case InstallStage::SignatureBytes:return "signature_bytes";case InstallStage::ConfirmVtable:return "confirm_vtable";
 case InstallStage::CreateHook:return "create_hook";case InstallStage::QueueHook:return "queue_hook";
 case InstallStage::ApplyHooks:return "apply_hooks";case InstallStage::Ready:return "ready";
 default:return "not_attempted";}}
struct InstallIssue {InstallStage stage=InstallStage::NotAttempted;std::uint32_t rva{};int code{},expected=-1,actual=-1;};
enum class Phase:int {Idle,Queued,Prepared,Ready,Executing,Submitted,Failed};
enum class Error:int {None,Unsupported,DialogRetired,TargetMissing,SelectionFailed,NativeBusy,AuthorityLost,NativeException,Timeout,PeersUnready,EncounterInputs};
inline const char* Message(Error error,bool curse=false){switch(error){
 case Error::EncounterInputs:return "敌人数据没准备好，这次没有出发，请再试一次。";
 case Error::PeersUnready:return curse?"还在等队友同步深渊设置，这次没有出发，请再试一次。":"还在等队友同步永夜设置，这次没有出发，请再试一次。";
 case Error::Unsupported:return "这次没能出发，请重启游戏后再试。";
 case Error::DialogRetired:return curse?"出击菜单变了，请重新打开深渊。":"出击菜单变了，请重新打开永夜。";
 case Error::TargetMissing:return "暂时没法出发，请回到出击列表再试。";
 case Error::SelectionFailed:return "这次没能出发，请再试一次。";
 case Error::NativeBusy:return "现在还不能出发，请先关掉其它确认框或队伍操作。";
 case Error::AuthorityLost:return curse?"房主或队伍有变化，这次的深渊设置已取消。":"房主或队伍有变化，这次的永夜设置已取消。";
 case Error::NativeException:return "出发时出了问题，设置已取消，请重新打开菜单。";
 case Error::Timeout:return "这次没能出发，设置已取消，可以再试一次。";
 default:return "";}}
struct Bindings {
 using Update=void(__fastcall*)(void*,float,void*);
 using Accepted=void(__fastcall*)(void*);
 using CanDepart=bool(__fastcall*)(void*);
 using Toggle=void(__fastcall*)(void*);
 using Changed=void(__fastcall*)(void*,int,int);
 using InsertTarget=Address(__fastcall*)(void*,Address,const int*);
 Update update{};Accepted accepted{},confirm{},cancel{};CanDepart canDepart{};Toggle toggle{};Changed changed{};
 InsertTarget insertTarget{};
};
inline bool Put(Address at,const void* bytes,std::size_t size){SIZE_T done=0;return at&&WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(at),bytes,size,&done)&&done==size;}
template<class T>inline bool Get(Address at,T& out){return abyss_menu::ReadProcess(nullptr,at,&out,sizeof(out));}
template<class T>inline bool Set(Address at,const T& value){return Put(at,&value,sizeof(value));}
inline bool CallToggle(Bindings::Toggle fn,void* dialog) noexcept {__try{fn(dialog);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
inline bool CallChanged(Bindings::Changed fn,void* dialog,int old,int next) noexcept {__try{fn(dialog,old,next);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
inline int CallAllowed(Bindings::CanDepart fn,void* dialog) noexcept {__try{return fn(dialog)?1:0;}__except(EXCEPTION_EXECUTE_HANDLER){return -1;}}
inline bool CallAccepted(Bindings::Accepted fn,void* functor) noexcept {__try{fn(functor);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
inline bool CallInsertTarget(Bindings::InsertTarget fn,Address vector,Address position,const int* value) noexcept {
 __try {if(!fn)return false;fn(reinterpret_cast<void*>(vector),position,value);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
struct Targets {Address settings{},begin{},end{},capacity{};int count{};std::array<int,64> ids{};};
inline bool ReadTargets(Address dialog,Targets& out){
 if(!Get(dialog+0xFC8,out.settings)||!out.settings||!Get(out.settings+0x58,out.begin)||!Get(out.settings+0x60,out.end)||!Get(out.settings+0x68,out.capacity)||out.end<out.begin||out.capacity<out.end||(out.end-out.begin)%4||(out.capacity-out.begin)%4||out.capacity-out.begin>256)return false;
 out.count=int((out.end-out.begin)/4);return !out.count||abyss_menu::ReadProcess(nullptr,out.begin,out.ids.data(),std::size_t(out.count)*4);
}
inline bool OnlyDeepNight(const Targets& targets){return targets.count==1&&targets.ids[0]==100;}
// A member who opens the list only after the owner departed finds more than the owner's [100]
// there ([100,?], two runs on plain 深夜 while the party played 深渊). The owner's pick is
// what departs, so for a member 100 anywhere in it is the owner's 深夜／永夜／深渊.
inline bool HasDeepNight(const Targets& targets){
 for(int i=0;i<targets.count&&i<int(targets.ids.size());++i)if(targets.ids[i]==100)return true;
 return false;
}
inline bool DeepNightRequest(const Targets& targets,bool member){return member?HasDeepNight(targets):OnlyDeepNight(targets);}
class Runtime {
public:
 Address image{};Bindings original{};
 struct UiOrigin {Address dialog{},settings{},rows{};int count{};bool operator==(const UiOrigin&)const=default;};
 std::mutex originMutex;UiOrigin uiOrigin{},requestOrigin{};
 bool ReadOrigin(Address target,UiOrigin& out,abyss_menu::Snapshot* observed=nullptr){
  const auto s=abyss_menu::Inspect(image,target,abyss_menu::ReadProcess,nullptr,3000);
  Address settings=0,rows=0;
  if(!s.confirmed()||!Get(target+0xFC8,settings)||!settings||
     !Get(target+abyss_menu_contract::modelOffset+16,rows)||!rows)return false;
  out={target,settings,rows,s.count};if(observed)*observed=s;return true;
 }
 bool RememberUiOrigin(Address target){
  UiOrigin value{};abyss_menu::Snapshot s{};
  if(!ReadOrigin(target,value,&s)||s.selectedId!=3000)return false;
  std::lock_guard<std::mutex> lock(originMutex);uiOrigin=value;return true;
 }
 bool UiOriginMatches(Address target){
  UiOrigin value{};if(!ReadOrigin(target,value))return false;
  std::lock_guard<std::mutex> lock(originMutex);return uiOrigin.dialog&&uiOrigin==value;
 }
 bool RequestOriginMatches(Address target){
  UiOrigin value{};if(!ReadOrigin(target,value))return false;
  std::lock_guard<std::mutex> lock(originMutex);return requestOrigin.dialog&&requestOrigin==value;
 }

 bool(*permission)(){};void(*ordinaryDeparture)(){};
 void(*ordinaryPartyConfirm)(){}; // an ordinary row confirmed in the native party mode (2)
 bool(*playerBack)(){};std::atomic<bool> playerLeft{false}; // a physical back press just before the list closed
  bool(*partyMember)(){}; // in someone else's room: the owner picks the expedition
  void(*memberEntry)(Address){}; // a member's press on the 永夜 row: open the room's 永夜 screen
  bool(*retainSession)(Address){};void(*trace)(const char*,Address,bool){};
  void(*onDispatch)(Address,std::uint64_t){};
  bool(*beforeNativeRoll)(Address,std::uint64_t){};
 bool(*openingPending)(){};bool(*openingReady)(){};
 void(*openingStarted)(){};std::atomic<Address> startedTarget{};
 std::atomic<bool> installed{false};
 std::atomic<InstallStage> installStage{InstallStage::NotAttempted};
 std::atomic<std::uint32_t> installRva{};std::atomic<int> installCode{};
 abyss_deepnight::LogFn installLog{};
 bool Reject(InstallIssue issue){
  installRva=issue.rva;installCode=issue.code;installStage.store(issue.stage,std::memory_order_release);
  if(installLog)installLog("ABYSS_DEPARTURE_INSTALL_REJECT|stage=%s|rva=%08X|code=%d|expected=%d|actual=%d|base=%p|no_bypass=1",StageName(issue.stage),issue.rva,issue.code,issue.expected,issue.actual,reinterpret_cast<void*>(image));
  return false;
 }
 std::atomic<Phase> phase{Phase::Idle};std::atomic<Error> error{Error::None};
 std::atomic<Address> dialog{};std::atomic<std::uint64_t> serial{};
 std::atomic<ULONGLONG> requestedAt{};
 std::atomic<DWORD> executionThread{};
 std::atomic<int> nativeState{-1},nativeAllowed{-2};
 std::atomic<int> acceptedNativeState{-1},dispatchState{-1};
 std::atomic<bool> nativeOwnsFlow{false};
 std::atomic<ULONGLONG> handedAt{},acceptedAt{};
 std::atomic<unsigned> confirmCalls{},acceptedCalls{};
 Address stagedSettings{},stagedTarget{};Targets originalTargets{};
 std::atomic<DWORD> updateThread{};std::atomic<bool> rollbackPending{false};
 ULONGLONG observeAt{};Address observedDialog{};int observedState=-1;
 // Any list dialog, 永夜 or not: its native party mode, 4x a second, for the solo-room hint.
 // A confirm press alone is insufficient. The native party
 // standby (3) is the state where an empty room waits forever.
 std::atomic<int> listMode{-1},listMatching{-1};std::atomic<ULONGLONG> listModeSince{},listModeSeen{};ULONGLONG listObserveAt{};
 void ObserveListMode(void* current){
  const auto now=GetTickCount64();if(now<listObserveAt)return;listObserveAt=now+250;
  int value=-1;Address vt=0;const auto address=reinterpret_cast<Address>(current);
  if(!address||!image||!Get(address,vt)||vt!=image+abyss_menu_contract::dialogVtableRva||
     !Get(address+0x19C8,value)||value<0||value>3)value=-1;
  // The request the list departs with: +0x49 matchmaking 0 多人 / 1 双人 / 2 单人 (abyss_solo_matching.h).
  int matching=-1;Address request=0;std::uint8_t requestMode=0xFF;
  if(value>=0&&Get(address+0xFC8,request)&&request&&Get(request+0x49,requestMode)&&requestMode<=2)matching=requestMode;
  listMatching.store(matching,std::memory_order_relaxed);
  if(value!=listMode.load(std::memory_order_relaxed)){listMode.store(value,std::memory_order_relaxed);listModeSince.store(now,std::memory_order_release);}
  listModeSeen.store(now,std::memory_order_release);
 }
 bool OwnsFlow()const{return nativeOwnsFlow.load(std::memory_order_acquire);}
 bool Keep(Address target){
  if(!target)return false;
  // Once the real accepted callback has started the native departure, a late
  // metadata or retired menu read must not turn that run into ordinary night.
  const bool member=partyMember&&partyMember();
  if(startedTarget.load()==target&&acceptedAt.load()){
   const auto visible=abyss_menu::Inspect(image,target,abyss_menu::ReadProcess,nullptr,3000);
   Targets actual{};const bool targetsKnown=ReadTargets(target,actual);
   if(targetsKnown&&actual.count>0&&!DeepNightRequest(actual,member))return false;
   // Hover behind our modal can change a visible row; only a different native
   // request vector is positive evidence of a replacement expedition.
   if(!visible.confirmed()||visible.selectedId==3000||
      (targetsKnown&&DeepNightRequest(actual,member)&&(RequestOriginMatches(target)||(retainSession&&retainSession(target)))))return true;
   return false;
  }
  // A member's ready press comes whenever that player gets to it. Real Steam room data
  // flickers, so a member keeps the owner's armed proposal (retainSession) without the
  // strict same-instant opening check; the owner's own departure still needs it.
  Targets selected{};if(!ReadTargets(target,selected)||!DeepNightRequest(selected,member))return false;
  if(!member&&openingPending&&openingPending()&&openingReady&&!openingReady())return false;
  return retainSession?retainSession(target):OwnsFlow()&&target==dialog.load()&&(!permission||permission());
 }
 // Party states (2) never call accepted(): the native party branch waits for
 // teammates and moves on by itself. HeroSelect after our submission is the
 // receipt. State 3 is the native standby ("waiting to depart"), not all-ready.
 bool PartyAccepted(Address target,const char* evidence){
  if(!target||dispatchState.load()!=2||phase.load()!=Phase::Submitted||dialog.load()!=target||
     acceptedAt.load()||!OwnsFlow()||!(openingPending&&openingPending()))return false;
  acceptedNativeState=dispatchState.load();acceptedAt=GetTickCount64();startedTarget=target;
  stagedSettings=stagedTarget=0;originalTargets={};rollbackPending=false;
  Trace(evidence,target,true);
  if(openingStarted)openingStarted();
  return true;
 }
 bool BlockOpening(Address target){Targets selected{};return openingPending&&openingPending()&&target&&ReadTargets(target,selected)&&OnlyDeepNight(selected);}
 void Trace(const char* stage,Address target,bool keep){if(trace)trace(stage,target,keep);}
 void Observe(void* current){
  const auto now=GetTickCount64();if(now<observeAt)return;observeAt=now+250;
  const auto address=reinterpret_cast<Address>(current);int value=-1;Targets targets{};
  if(!address||address!=dialog.load(std::memory_order_acquire)||!ReadTargets(address,targets)||!OnlyDeepNight(targets)||
     !Get(address+0x19C8,value)||value<0||value>3)return;
  if(value!=observedState||address!=observedDialog){observedState=value;observedDialog=address;nativeState=value;Trace("native_state",address,OwnsFlow());}
 }
 bool Enabled()const{return installed.load(std::memory_order_acquire);}
 bool Request(Address wanted,std::uint64_t request){
  const auto state=phase.load();if(!Enabled()||!wanted||state==Phase::Executing)return false;
  UiOrigin origin{};abyss_menu::Snapshot observed{};
  if(!ReadOrigin(wanted,origin,&observed))return false;
  {std::lock_guard<std::mutex> lock(originMutex);
   if(observed.selectedId!=3000&&(!uiOrigin.dialog||uiOrigin!=origin))return false;}
  Cancel();
  {std::lock_guard<std::mutex> lock(originMutex);requestOrigin=origin;}
  error=Error::None;dialog=wanted;serial=request;requestedAt=GetTickCount64();confirmCalls=0;acceptedCalls=0;phase.store(Phase::Queued,std::memory_order_release);return true;
 }
 void RestoreStaged(){
  if(GetCurrentThreadId()!=updateThread.load()){rollbackPending=true;return;}
  rollbackPending=false;
  if(!stagedSettings||!originalTargets.settings)return;
  const auto target=stagedTarget;Targets current{};
  // A retired dialog or a native mutation belongs to the game. Never write it.
  if(target&&ReadTargets(target,current)&&current.settings==stagedSettings&&OnlyDeepNight(current)&&
     current.capacity-current.begin>=Address(originalTargets.count)*4){
   if(!originalTargets.count||Put(current.begin,originalTargets.ids.data(),std::size_t(originalTargets.count)*4))
    Set(current.settings+0x60,current.begin+Address(originalTargets.count)*4);
  }
  stagedSettings=stagedTarget=0;originalTargets={};
 }
 void Cancel(){RestoreStaged();nativeOwnsFlow=false;handedAt=0;acceptedAt=0;startedTarget=0;acceptedNativeState=-1;dispatchState=-1;phase.store(Phase::Idle,std::memory_order_release);dialog=0;}
 bool Ready(){auto expected=Phase::Prepared;return phase.compare_exchange_strong(expected,Phase::Ready);}
 void Fail(Error why){RestoreStaged();error.store(why,std::memory_order_release);phase.store(Phase::Failed,std::memory_order_release);}
 bool Prepare(Address target){
  const auto snapshot=abyss_menu::Inspect(image,target,abyss_menu::ReadProcess,nullptr,3000);
  if(!snapshot.confirmed()){Fail(Error::TargetMissing);return false;}
  int state=-1;
  if(!Get(target+0x19C8,state)){Fail(Error::DialogRetired);return false;}
  nativeState=state;
  // The pinned 9E8D20 predicate accepts 0 and 2 outright; 1 and 3 have
  // native party-readiness branches. Never reinterpret this enum as busy.
  // Preserve the native ordering: select/prepare the target first, then call
  // canDepart immediately before the original confirm dispatcher. Selection may affect readiness.
  nativeAllowed=-2;
  Targets previous{};if(!ReadTargets(target,previous)){Fail(Error::SelectionFailed);return false;}
  // The native dispatcher and accepted callback consume settings+0x58..0x68
  // (the pending target vector), not the visible row index at dialog+0x10C4.
  // Stage the engine's ID 100 internally while the selected row stays 3000.
  if(installLog)installLog("ABYSS_TARGET_PREPARE|request=%llu|selected=%d|selected_id=%d|custom_index=%d|targets=%d|begin=%p|end=%p|capacity=%p|native_state=%d",
   static_cast<unsigned long long>(serial.load()),snapshot.selected,snapshot.selectedId,snapshot.abyssIndex,previous.count,
   reinterpret_cast<void*>(previous.begin),reinterpret_cast<void*>(previous.end),reinterpret_cast<void*>(previous.capacity),state);
  if(!RequestOriginMatches(target)){Fail(Error::DialogRetired);return false;}
  if(stagedTarget&&stagedTarget!=target){stagedSettings=stagedTarget=0;originalTargets={};rollbackPending=false;}
  originalTargets=previous;stagedSettings=previous.settings;stagedTarget=target;rollbackPending=false;
  bool okay=false;
  if(previous.capacity-previous.begin>=4){
   okay=Set(previous.begin,100)&&Set(previous.settings+0x60,previous.begin+4);
  }else if(!previous.begin&&!previous.end&&!previous.capacity&&!previous.count){
   // A fresh native menu has an EMPTY vector, not a retired dialog. The old
   // native toggle used the same allocator-aware insertion routine. Call only
   // that routine, never change the visible selector or invoke its toggle UI.
   Address allocator=0,vtable=0,allocate=0;
   const bool allocatorReady=Get(previous.settings+0x50,allocator)&&allocator&&Get(allocator,vtable)&&vtable&&Get(vtable+0x50,allocate)&&allocate;
   const int deepNight=100;
   okay=allocatorReady&&CallInsertTarget(original.insertTarget,previous.settings+0x50,0,&deepNight);
   if(installLog)installLog("ABYSS_TARGET_STORAGE|request=%llu|was_empty=1|native_allocator=%u|insert_success=%u|selector_writes=0",
    static_cast<unsigned long long>(serial.load()),unsigned(allocatorReady),unsigned(okay));
  }
  Targets current{};okay=okay&&ReadTargets(target,current)&&current.settings==previous.settings&&OnlyDeepNight(current);
  const auto after=abyss_menu::Inspect(image,target,abyss_menu::ReadProcess,nullptr,3000);
  okay=okay&&after.confirmed()&&RequestOriginMatches(target);
  if(!okay){
   Fail(Error::SelectionFailed);return false;
  }
  Trace("target_prepared",target,false);phase.store(Phase::Prepared,std::memory_order_release);return true;
 }
 // A lost session lease and a room that has not caught up are different failures; keep them apart.
 bool GateFailed(Address target){
  const Error why=permission&&!permission()?Error::AuthorityLost:openingReady&&!openingReady()?Error::PeersUnready:Error::None;
  if(why==Error::None)return false;
  Trace(why==Error::AuthorityLost?"gate_session_lost":"gate_room_not_ready",target,false);Fail(why);return true;
 }
 void Pump(void* currentDialog){
  const auto target=dialog.load(std::memory_order_acquire);if(!Enabled()||!target||target!=reinterpret_cast<Address>(currentDialog))return;
  auto state=phase.load(std::memory_order_acquire);
  if(state==Phase::Queued){Prepare(target);return;}
  if(state!=Phase::Ready)return;
  if(!phase.compare_exchange_strong(state,Phase::Executing))return;
  const auto generation=serial.load(std::memory_order_acquire);
  if(GateFailed(target))return;
  const auto snapshot=abyss_menu::Inspect(image,target,abyss_menu::ReadProcess,nullptr,3000);Targets targets{};
  if(!snapshot.confirmed()||!RequestOriginMatches(target)||!ReadTargets(target,targets)||!OnlyDeepNight(targets)){Fail(Error::DialogRetired);return;}
  if(beforeNativeRoll&&!beforeNativeRoll(target,generation)){
   if(serial.load()==generation&&dialog.load()==target){
    auto executing=Phase::Executing;
    if(phase.compare_exchange_strong(executing,Phase::Failed)){
     error.store(Error::EncounterInputs,std::memory_order_release);RestoreStaged();
    }
   }
   return;
  }
  // The callback may have performed slow PARAM validation. A cancellation or
  // replacement request during it must never enter either original call.
  if(phase.load()!=Phase::Executing||serial.load()!=generation||dialog.load()!=target)return;
  if(GateFailed(target))return;
  int currentState=-1;if(Get(target+0x19C8,currentState)&&currentState>=0&&currentState<=3)nativeState=currentState;
  const int allowed=CallAllowed(original.canDepart,currentDialog);nativeAllowed=allowed;
  if(allowed!=1){Fail(allowed<0?Error::NativeException:Error::NativeBusy);return;}
  if(phase.load()!=Phase::Executing||serial.load()!=generation||dialog.load()!=target)return;
  if(GateFailed(target))return;
  // Registered native confirm lambda 2C5E600 -> 9EB570. This dispatches
  // states 0/1/2/3 to native confirmation/party branches; it is NOT 9EB2B0.
  struct ConfirmFunctor {Address vtable,dialog;} confirm{image+abyss_departure_contract::confirmVtableRva,target};
   executionThread=GetCurrentThreadId();handedAt=GetTickCount64();dispatchState=currentState;nativeOwnsFlow=true;
   if(onDispatch)onDispatch(target,serial.load(std::memory_order_acquire));
   ++confirmCalls;
  Trace("confirm_dispatch",target,true);
  if(!original.confirm||!CallAccepted(original.confirm,&confirm)){nativeOwnsFlow=false;Fail(Error::NativeException);return;}
  // Hand-off only. A native confirmation dialog or party readiness wait may
  // remain. Never auto-accept it, synthesize ready, or timeout the party at 10s.
  if(phase.load()==Phase::Executing)phase.store(Phase::Submitted,std::memory_order_release);
 }
 // A teammate's 准备 from the 永夜 room screen. It is the same confirm lambda the press on the 永夜
 // row reaches (a member's native ready), on the game's update thread, and only where that press
 // would be a ready: a member, this list in party state 2 with the owner's 100, the proposal kept.
 std::atomic<Address> memberReady{};std::atomic<ULONGLONG> memberReadyAt{};
 void PumpMemberReady(void* currentDialog){
  Address target=memberReady.load(std::memory_order_acquire);
  if(!target||target!=reinterpret_cast<Address>(currentDialog)||!memberReady.compare_exchange_strong(target,Address{}))return;
  const bool fresh=GetTickCount64()-memberReadyAt.load()<2000;
  Targets targets{};int state=-1;
  const bool member=partyMember&&partyMember();
  const bool eligible=fresh&&Enabled()&&member&&!OwnsFlow()&&ReadTargets(target,targets)&&HasDeepNight(targets)&&
   Get(target+0x19C8,state)&&state==2&&Keep(target);
  if(!eligible){Trace("member_ready_refused",target,false);return;}
  const int allowed=CallAllowed(original.canDepart,currentDialog);
  if(allowed!=1){Trace("member_ready_native_busy",target,false);return;}
  struct ConfirmFunctor {Address vtable,dialog;} confirm{image+abyss_departure_contract::confirmVtableRva,target};
  ++confirmCalls;
  Trace("member_ready_dispatch",target,true);
  if(!original.confirm||!CallAccepted(original.confirm,&confirm))Trace("member_ready_exception",target,false);
 }
 //a member pressed 确定 on the owner's 永夜 119 times; every press reached the
 // native confirm, none was accepted and the list stayed open. Record the game's own verdict for such a
 // press (party state, canDepart, matching), at most once per 2 s, so the next pack says why. Read only.
 ULONGLONG memberPressAt{};
 void ProbeMemberPress(Address target){
  const auto now=GetTickCount64();if(!target||now-memberPressAt<2000)return;memberPressAt=now;
  int state=-1;Get(target+0x19C8,state);
  const bool updateThreadNow=GetCurrentThreadId()==updateThread.load();
  const int allowed=updateThreadNow&&original.canDepart?CallAllowed(original.canDepart,reinterpret_cast<void*>(target)):-3;
  if(installLog)installLog("ABYSS_MEMBER_PRESS|state=%d|allowed=%d|matching=%d|confirm_calls=%u|accepted=%u|update_thread=%u",
   state,allowed,listMatching.load(),confirmCalls.load(),acceptedCalls.load(),unsigned(updateThreadNow));
 }
 bool Install(Address base,abyss_deepnight::LogFn log=nullptr);
 // Production and isolated mapped-image fixtures share the same complete
 // file-hash, relocated-memory, vtable and transactional hook installer.
 bool Install(const abyss_deepnight::ModuleView& module,abyss_deepnight::LogFn log=nullptr);
};
inline Runtime runtime;
inline void __fastcall HookUpdate(void* dialog,float dt,void* input){
 runtime.updateThread=GetCurrentThreadId();runtime.original.update(dialog,dt,input);
 if(runtime.rollbackPending.load()&&runtime.stagedTarget==reinterpret_cast<Address>(dialog))runtime.RestoreStaged();
 runtime.Observe(dialog);runtime.ObserveListMode(dialog);runtime.Pump(dialog);runtime.PumpMemberReady(dialog);
}
inline Address FunctorDialog(void* closure){Address target=0;Get(reinterpret_cast<Address>(closure)+8,target);return target;}
inline bool CustomSelected(Address target){
 const auto snapshot=target?abyss_menu::Inspect(runtime.image,target,abyss_menu::ReadProcess,nullptr,3000):abyss_menu::Snapshot{};
 return snapshot.confirmed()&&snapshot.selectedId==3000&&snapshot.selected==snapshot.abyssIndex;
}
inline bool OrdinarySelected(Address target){
 const auto selection=target?abyss_menu::Inspect(runtime.image,target,abyss_menu::ReadProcess,nullptr,3000):abyss_menu::Snapshot{};
 return selection.confirmed()&&selection.selectedId>=0&&selection.selectedId!=3000;
}
// 永夜 and 深夜 both depart through ID 100, so the target vector cannot tell them
// apart. While our submission still waits (solo or party leader), the player
// pressing the native departure on another row has chosen that row instead.
inline bool OrdinaryReplacement(Address target){
 int state=-1;
 return target&&runtime.OwnsFlow()&&!runtime.acceptedAt.load()&&target==runtime.dialog.load()&&
  OrdinarySelected(target)&&Get(target+0x19C8,state)&&(state==0||state==2);
}
// The request vector naming another expedition. ID 100 is 深夜 and 永夜 alike.
inline bool OtherTarget(Address target,bool member=false){Targets t{};return target&&ReadTargets(target,t)&&t.count>0&&!DeepNightRequest(t,member);}
// The room owner (or a solo player) picks by the row it confirms. A member's hover is not a
// pick, and neither is the owner's own callback while the native party standby (3) waits for
// teammates; for those only another target in the request vector leaves 永夜.
inline bool OrdinaryChoice(Address target){
 if(!OrdinarySelected(target))return false;
 int state=-1;
 const bool standby=runtime.OwnsFlow()&&!runtime.acceptedAt.load()&&target==runtime.dialog.load()&&
  Get(target+0x19C8,state)&&state==3;
 const bool member=runtime.partyMember&&runtime.partyMember();
 if(standby||member)return OtherTarget(target,member);
 return true;
}
inline void __fastcall HookConfirm(void* confirm){
 const auto target=FunctorDialog(confirm);const bool replaced=OrdinaryReplacement(target);
 const bool keep=!replaced&&runtime.Keep(target);
 runtime.Trace(replaced?"ordinary_row_departure":"native_confirm",target,keep);
 // In someone else's room the press on the 永夜 row reaches this ready callback, not the list
 // confirm that opens 永夜. It was swallowed, so teammates never saw the room.
 if(!keep&&!runtime.OwnsFlow()&&CustomSelected(target)){
  const bool member=runtime.partyMember&&runtime.partyMember()&&runtime.memberEntry;
  runtime.Trace(member?"member_custom_row_opens_room":"custom_row_native_callback_deferred",target,false);
  if(member)runtime.memberEntry(target);
  return;
 }
 // Never swallow the game's own departure. On real Steam the room handshake can
 // lag or flicker; stranding the player in the menu is worse than an unsynced run.
 if(!keep&&runtime.BlockOpening(target))runtime.Trace("opening_unverified_confirm_passed",target,false);
 // An unreadable closure is neither proof of an ordinary selection nor proof
 // that the accepted custom run ended. Let the game process its callback.
  if(keep){++runtime.confirmCalls;if(runtime.partyMember&&runtime.partyMember())runtime.ProbeMemberPress(target);}
  else if(OrdinaryChoice(target)){runtime.Cancel();if(runtime.ordinaryDeparture)runtime.ordinaryDeparture();}
  else if(OrdinarySelected(target))runtime.Trace("hover_not_a_choice",target,false);
 // Seamless multiplayer chosen for an ordinary expedition; the caller checks whether anyone else is in the room.
 {int state=-1;if(!keep&&runtime.ordinaryPartyConfirm&&OrdinarySelected(target)&&!(runtime.partyMember&&runtime.partyMember())&&
   Get(target+0x19C8,state)&&state==2)runtime.ordinaryPartyConfirm();}
 runtime.original.confirm(confirm);
}
inline void __fastcall HookAccepted(void* accepted){
 const auto target=FunctorDialog(accepted);const bool keep=runtime.Keep(target);
 if(!keep&&!runtime.OwnsFlow()&&CustomSelected(target)){runtime.Trace("custom_row_accepted_deferred",target,false);return;}
 Targets acceptedTargets{};int acceptedMode=-1;
 if(!keep||!target||!ReadTargets(target,acceptedTargets)||!DeepNightRequest(acceptedTargets,runtime.partyMember&&runtime.partyMember())||
    !Get(target+0x19C8,acceptedMode)||acceptedMode<0||acceptedMode>3)acceptedMode=-1;
 runtime.Trace("native_accepted",target,keep);
 if(!keep&&runtime.BlockOpening(target))runtime.Trace("opening_unverified_accepted_passed",target,false);
  if(keep&&acceptedMode>=0)++runtime.acceptedCalls;
  else if(OrdinaryChoice(target)){runtime.Cancel();if(runtime.ordinaryDeparture)runtime.ordinaryDeparture();}
  else if(OrdinarySelected(target))runtime.Trace("hover_not_a_choice",target,false);
 runtime.original.accepted(accepted);
 if(keep&&runtime.openingPending&&runtime.openingPending()){
  runtime.acceptedNativeState=acceptedMode;runtime.acceptedAt=GetTickCount64();runtime.startedTarget=target;
  // The game now owns its request vector; later UI retirement cannot roll it back.
  runtime.stagedSettings=runtime.stagedTarget=0;runtime.originalTargets={};runtime.rollbackPending=false;
  if(runtime.openingStarted)runtime.openingStarted();
 }
}
 inline void __fastcall HookCancel(void* cancelled){
  const auto target=FunctorDialog(cancelled);const bool ours=runtime.OwnsFlow()&&target==runtime.dialog.load();
  // Inspect before the original callback can retire the object. A confirmed
  // different selected mission and target vector is positive new-run evidence.
  const bool ordinary=OrdinaryChoice(target),other=OtherTarget(target);
  int closingState=-1;const bool standby=ours&&Get(target+0x19C8,closingState)&&closingState==3;
  runtime.Trace("native_cancel",target,ours);
  runtime.original.cancel(cancelled);
  if(runtime.startedTarget.load()==target&&runtime.acceptedAt.load()){
   if(ordinary){runtime.Cancel();if(runtime.ordinaryDeparture)runtime.ordinaryDeparture();runtime.Trace("accepted_run_replaced_by_ordinary",target,false);return;}
   runtime.Trace("accepted_run_ui_retired",target,true);return;
 }
 // The list closing in the native standby state is neither a receipt nor a
 // failure; HeroSelect or a new choice decides. The hover may have drifted
 // while waiting; only another target in the request vector is a new choice.
 if(standby&&!other){runtime.Trace("party_standby_list_closed",target,true);return;}
 // The player's own back press closed the list: leaving is not a failed departure.
 if(ours){runtime.playerLeft=runtime.playerBack&&runtime.playerBack();runtime.Fail(Error::DialogRetired);}
}
inline bool Guard(Address base,InstallIssue* issue=nullptr){
 auto fail=[&](InstallStage stage,std::uint32_t rva=0,int expected=-1,int actual=-1){if(issue)*issue={stage,rva,0,expected,actual};return false;};
 if(!base||!abyss_menu::GuardGame(base))return fail(InstallStage::MenuContract);
 for(const auto& sig:abyss_departure_contract::signatures){
  auto expected=sig.bytes;std::array<unsigned char,64> actual{};
  if(!sig.size||sig.size>expected.size()||sig.rva>abyss_menu_contract::gameImageSize-sig.size)return fail(InstallStage::RelocationContract,sig.rva);
  // No wildcard bytes. Only exact DIR64 slots exported from the SHA-pinned PE
  // relocation table are rebased; the full expected pointer is still checked.
  for(const auto& rel:abyss_departure_contract::relocatedPointers){
   if(rel.rva>=sig.rva+sig.size||rel.rva+8<=sig.rva)continue;
   if(rel.rva<sig.rva||rel.rva+8>sig.rva+sig.size||rel.targetRva>=abyss_menu_contract::gameImageSize)return fail(InstallStage::RelocationContract,rel.rva);
   std::uint64_t disk=0;std::memcpy(&disk,expected.data()+rel.rva-sig.rva,8);
   if(disk!=abyss_departure_contract::preferredImageBase+rel.targetRva)return fail(InstallStage::RelocationContract,rel.rva);
   const std::uint64_t relocated=base+rel.targetRva;
   std::memcpy(expected.data()+rel.rva-sig.rva,&relocated,8);
  }
  if(!abyss_menu::ReadProcess(nullptr,base+sig.rva,actual.data(),sig.size))return fail(InstallStage::SignatureRead,sig.rva);
  for(unsigned i=0;i<sig.size;++i)if(actual[i]!=expected[i])return fail(InstallStage::SignatureBytes,sig.rva+i,expected[i],actual[i]);
 }
 return true;
}
inline bool Runtime::Install(Address base,abyss_deepnight::LogFn log){
 if(Enabled())return image==base;installLog=log;image=base;
 wchar_t path[32768]{};const DWORD length=GetModuleFileNameW(reinterpret_cast<HMODULE>(base),path,32768);
 if(!length||length>=32768)return Reject({InstallStage::ImagePath,0,int(GetLastError())});
 return Install(abyss_deepnight::ModuleView{base,path},log);
}
inline bool Runtime::Install(const abyss_deepnight::ModuleView& module,abyss_deepnight::LogFn log){
 const auto base=module.base;if(Enabled())return image==base;image=base;installLog=log;
 std::string hash;
 if(!abyss_deepnight::FileSha256(module.path,hash))return Reject({InstallStage::HashRead});
 if(hash!=abyss_departure_contract::gameSha256)return Reject({InstallStage::HashMismatch});
 InstallIssue issue{};if(!Guard(base,&issue))return Reject(issue);
 Address invoke=0;if(!Get(base+abyss_departure_contract::confirmVtableRva+16,invoke)||invoke!=base+abyss_departure_contract::confirmRva)return Reject({InstallStage::ConfirmVtable,abyss_departure_contract::confirmVtableRva+16});
 original.canDepart=reinterpret_cast<Bindings::CanDepart>(base+abyss_departure_contract::canDepartRva);
 original.toggle=reinterpret_cast<Bindings::Toggle>(base+abyss_departure_contract::toggleRva);
 original.insertTarget=reinterpret_cast<Bindings::InsertTarget>(base+abyss_departure_contract::insertTargetRva);
 original.changed=reinterpret_cast<Bindings::Changed>(base+abyss_departure_contract::selectionChangedRva);
 struct Site{std::uint32_t rva;void* hook;void** original;};
 const Site sites[]={
  {abyss_departure_contract::updateRva,reinterpret_cast<void*>(HookUpdate),reinterpret_cast<void**>(&original.update)},
  {abyss_departure_contract::acceptedRva,reinterpret_cast<void*>(HookAccepted),reinterpret_cast<void**>(&original.accepted)},
  {abyss_departure_contract::confirmRva,reinterpret_cast<void*>(HookConfirm),reinterpret_cast<void**>(&original.confirm)},
  {abyss_departure_contract::cancelRva,reinterpret_cast<void*>(HookCancel),reinterpret_cast<void**>(&original.cancel)}};
 unsigned created=0;bool ok=true;
 for(const auto& site:sites){const auto status=MH_CreateHook(reinterpret_cast<void*>(base+site.rva),site.hook,site.original);
  if(status!=MH_OK){issue={InstallStage::CreateHook,site.rva,int(status)};ok=false;break;}++created;}
 if(ok)for(const auto& site:sites){const auto status=MH_QueueEnableHook(reinterpret_cast<void*>(base+site.rva));
  if(status!=MH_OK){issue={InstallStage::QueueHook,site.rva,int(status)};ok=false;break;}}
 if(ok){const auto status=MH_ApplyQueued();if(status!=MH_OK){issue={InstallStage::ApplyHooks,0,int(status)};ok=false;}}
 if(!ok){
  for(unsigned i=0;i<created;++i)MH_QueueDisableHook(reinterpret_cast<void*>(base+sites[i].rva));
  MH_ApplyQueued();for(unsigned i=0;i<created;++i)MH_RemoveHook(reinterpret_cast<void*>(base+sites[i].rva));
  original={};return Reject(issue);
 }
 installRva=0;installCode=0;installStage=InstallStage::Ready;
 installed.store(true,std::memory_order_release);
 if(installLog)installLog("ABYSS_DEPARTURE_INSTALL_READY|base=%p|game_sha256=%s|relocated_pointer=009EB595|target=base+00593C40|exact_rebased_bytes=1|hooks=4|Core_5E79F0_untouched=1",reinterpret_cast<void*>(base),hash.c_str());
 return true;
}
}
