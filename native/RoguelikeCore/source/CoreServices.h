#pragma once
// The complete Core side of the optional consumer boundary. In the unbound
// state Dispatch is one null load on the existing gameplay update; it starts
// no thread, installs no hook, discovers no module and performs no I/O.
namespace core_services {
using namespace eldennr_services;
inline std::atomic<TickFn> consumer{};
inline std::atomic<HMODULE> consumerModule{};
inline SRWLOCK bindLock=SRWLOCK_INIT;
bool RewardBusy() noexcept {
 AcquireSRWLockShared(&queueLock);const bool queued=queueSize!=0;ReleaseSRWLockShared(&queueLock);
 return queued||stone.stage!=StoneStage::Idle||stoneRequests.load()!=0||recipientScope.thread!=0;
}
inline SRWLOCK frameLock=SRWLOCK_INIT;
inline Frame published{};
// Non-atomic gameplay transaction state is read ONLY by the game-update owner.
// Worker-thread capability queries consume the last published frame instead.
Frame LiveFrame() noexcept {
 Frame value{};value.tick=GetTickCount64();
 const bool active=installed.load(std::memory_order_acquire);
 if(active){value.image=imageBase;value.flags|=Installed;value.player=LocalPlayer();value.data=LocalData();value.slot=LocalSlot(value.data);
  if(ready.load(std::memory_order_acquire)&&readyData.load()==value.data&&value.player&&value.data&&value.slot)value.flags|=Ready;
  if(RewardBusy())value.flags|=Busy;
 }
 if(faulted.load(std::memory_order_acquire)){value.flags|=Faulted;value.flags&=~Ready;}
 return value;
}
U32 __cdecl Snapshot(Frame* out) noexcept {
 if(!out)return 0;
 __try {
  if(out->size!=sizeof(Frame)||out->revision!=Revision)return 0;
  Frame value{};
  if(dispatching)value=LiveFrame();
  else {
   AcquireSRWLockShared(&frameLock);value=published;ReleaseSRWLockShared(&frameLock);
   value.tick=GetTickCount64();
   if(installed.load(std::memory_order_acquire)){value.image=imageBase;value.flags|=Installed;}
   else {value.image=0;value.flags&=~(Installed|Ready);}
   if(!ready.load(std::memory_order_acquire))value.flags&=~Ready;
   if(faulted.load(std::memory_order_acquire)){value.flags|=Faulted;value.flags&=~Ready;}
  }
  *out=value;return 1;
 }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
U32 __cdecl Bind(const Consumer* request) noexcept {
 TickFn tick{};
 __try {if(!request||request->size!=sizeof(Consumer)||request->revision!=Revision||!request->tick)return 0;tick=request->tick;}
 __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 HMODULE owner{};
 if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(tick),&owner))return 0;
 AcquireSRWLockExclusive(&bindLock);
 const auto old=consumer.load(std::memory_order_relaxed);
 const bool accepted=!old||old==tick;
 if(accepted){consumerModule.store(owner,std::memory_order_relaxed);consumer.store(tick,std::memory_order_release);}
 ReleaseSRWLockExclusive(&bindLock);return accepted?1u:0u;
}
U32 __cdecl Unbind(TickFn tick) noexcept {
 if(!tick)return 0;AcquireSRWLockExclusive(&bindLock);
 const bool owned=consumer.load(std::memory_order_relaxed)==tick;
 if(owned){consumer.store(nullptr,std::memory_order_release);consumerModule.store(nullptr,std::memory_order_release);}
 ReleaseSRWLockExclusive(&bindLock);return owned?1u:0u;
}
inline U32 RunChoice(const ChoiceRequest& request,ChoiceReceipt& result,const Frame& now) noexcept {
 if((now.flags&(Ready|Busy|Faulted))!=Ready||request.player!=now.player||request.data!=now.data||request.slot!=now.slot||request.map!=ReadRewardMap())return 0;
 if(!request.lot||!request.packetLot||request.packetLot>=100000000u||request.packetLot!=request.lot%100000000u||request.expectedCount>32||(request.flags&~(Selectable|Render)))return 0;
 activeRequest=&request;lastLocalChoiceRendered=false;
 __try {
  result.completed=NativeChoiceReward(request.player,request.lot,request.slot,result.created)?1u:0u;
  result.rejected=privateInsert.rejected+privateGroup.rejected;
  result.root=privateGroup.root;result.manager=privateGroup.manager;
  result.rendered=lastLocalChoiceRendered?1u:0u;
 }__except(EXCEPTION_EXECUTE_HANDLER){result.completed=0;++result.rejected;}
 activeRequest=nullptr;
 return result.completed;
}
U32 __cdecl CreateChoice(const ChoiceRequest* input,ChoiceReceipt* output) noexcept {
 if(!dispatching||activeRequest||!input||!output||!consumer.load(std::memory_order_acquire))return 0;
 ChoiceRequest request{};
 __try {
  if(input->size!=sizeof(ChoiceRequest)||input->revision!=Revision||output->size!=sizeof(ChoiceReceipt)||output->revision!=Revision)return 0;
  request=*input;*output=ChoiceReceipt{};
 }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 if(request.rewrite){HMODULE owner{};
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(request.rewrite),&owner)||owner!=consumerModule.load(std::memory_order_acquire))return 0;
 }
 ChoiceReceipt result{};
 Frame now{};if(!Snapshot(&now))return 0;
 (void)RunChoice(request,result,now);
 __try {*output=result;}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 return result.completed;
}
U32 __cdecl AbilityRemoved(Ptr player,U32 effect) noexcept {
 if(!player||player!=LocalPlayer())return 0;
 __try {ability_roots::ExplicitlyRemoved(player,effect);if(effect==7500200u)ironeye_poison::ExplicitlyRemoved(player);return 1;}
 __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
__declspec(noinline) bool InvokeConsumer(TickFn tick,const Frame* frame) noexcept {
 __try {tick(frame);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void Dispatch() noexcept {
 const auto tick=consumer.load(std::memory_order_acquire);if(!tick||dispatching)return;
 const Frame frame=LiveFrame();
 AcquireSRWLockExclusive(&frameLock);published=frame;ReleaseSRWLockExclusive(&frameLock);
 dispatching=true;
 const bool completed=InvokeConsumer(tick,&frame);
 dispatching=false;
 if(!completed){auto expected=tick;consumer.compare_exchange_strong(expected,nullptr,std::memory_order_acq_rel);Log("CONSUMER_CALLBACK_DISABLED|exception|gameplay_owner_unchanged=1");}
}
inline const Api table{sizeof(Api),Revision,Capabilities,&Snapshot,&Bind,&CreateChoice,&Unbind,reinterpret_cast<Ptr>(&NativeAppliedEffectHook),&AbilityRemoved};
}
extern "C" __declspec(dllexport) const eldennr_services::Api* __cdecl EldenNR_CoreServicesV1(std::uint32_t size,std::uint32_t revision) noexcept {
 return size==sizeof(eldennr_services::Api)&&revision==eldennr_services::Revision?&core_services::table:nullptr;
}
