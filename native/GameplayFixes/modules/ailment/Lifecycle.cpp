#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <iterator>
#include <atomic>
#include "MinHook.h"
#include "AilmentContract.generated.h"
#include "CoopSync.h"
#include "FateEnemyApplyInterop.h"
#include "WylderEnchantGuard.h"
#ifndef LIFECYCLE_TESTS
#include "PhantomWeaponEffects.h"
#include "../../source/AsyncFiles.h"
#endif

using ApplyFn=bool(*)(void*,int,void*,void*,void*,bool,bool,bool,bool,bool,int);
using ConflictFn=bool(*)(void*,uint16_t);
using AuxFn=bool(*)(void*,void*,void*);
using StatusGateFn=bool(*)(void*,int);
using SubstituteFn=bool(*)(void*,int,int*);
using PacketAddFn=std::uintptr_t(*)(void*,int,unsigned,float);
static ApplyFn originalApply=nullptr;
static ConflictFn originalConflict=nullptr;
static AuxFn originalAux=nullptr;
static StatusGateFn originalStatusGate=nullptr;
static SubstituteFn originalSubstitute=nullptr;
static PacketAddFn originalPacketAdd=nullptr;
static uintptr_t imageBase=0;
static HMODULE thisModule=nullptr;
using ActorKind=fate_enemy_interop::ActorClass;
struct Context {ActorKind actor=ActorKind::Unknown; int incoming=0;};
static thread_local Context context;
static std::atomic<unsigned> traceSamples{0};
static std::atomic<unsigned> gateTraceSamples{0};

template<class T> static T Read(const void* ptr,size_t offset=0) {T v;memcpy(&v,static_cast<const unsigned char*>(ptr)+offset,sizeof(v));return v;}
static bool IsPrivateDot(int id) {return id==9909431 || id==9909441;}
#ifdef LIFECYCLE_TESTS
static fate_enemy_interop::AppliedFn fateTestSink=nullptr;
static fate_enemy_interop::AppliedFn vicinityTestSink=nullptr;
#endif
static unsigned NotifyFateEnemy(void* actor,int id) noexcept {
 fate_enemy_interop::AppliedFn sink=nullptr;
#ifdef LIFECYCLE_TESTS
 sink=fateTestSink;
#else
 const HMODULE core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
 if(core)sink=reinterpret_cast<fate_enemy_interop::AppliedFn>(GetProcAddress(core,fate_enemy_interop::AppliedExport));
#endif
 if(!sink)return 0;
 __try{return sink(imageBase,actor,static_cast<std::uint32_t>(id));}
 __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
static unsigned NotifyStockReceived(void* actor,int id) noexcept {
 fate_enemy_interop::AppliedFn sink=nullptr;
#ifdef LIFECYCLE_TESTS
 sink=vicinityTestSink;
#else
 const HMODULE core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
 if(core)sink=reinterpret_cast<fate_enemy_interop::AppliedFn>(GetProcAddress(core,fate_enemy_interop::StockReceivedExport));
#endif
 if(!sink)return 0;
 __try{return sink(imageBase,actor,static_cast<std::uint32_t>(id));}
 __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
static ActorKind Actor(void* p) {
 return fate_enemy_interop::Classify(imageBase,p);
}
static int EnemyCopy(int id) {
 size_t lo=0,hi=std::size(kMappings);
 while(lo<hi){const size_t m=lo+(hi-lo)/2;if(kMappings[m].source<id)lo=m+1;else hi=m;}
 return lo<std::size(kMappings)&&kMappings[lo].source==id?kMappings[lo].enemy:id;
}
#ifndef AILMENT_RETAIN_ORIGINAL_GATES
static int IncomingState(int id) {
 const int first=kMappings[0].enemy;
 if(id<first)return 0;
 const auto index=static_cast<size_t>(id-first);
 return index<std::size(kMappings)&&kMappings[index].enemy==id?kMappings[index].state:0;
}
static bool HasActivePrivateDot(void* manager,int id) {
 if(!manager)return false;
 void* node=Read<void*>(manager,8);
 for(size_t guard=0;node&&guard<4096;guard++){
  const auto flags=Read<uint32_t>(node,0x68);
  if((flags&0x800c0003u)==0u&&Read<int>(node,8)==id)return true;
  node=Read<void*>(node,0x38);
 }
 return false;
}
#endif
[[maybe_unused]] static void Trace(const char* msg) {
#ifndef LIFECYCLE_TESTS
 if(async_files::Append(async_files::Ailment,msg))return; // settlements run on the game thread
#endif
 wchar_t path[32768];DWORD n=GetModuleFileNameW(thisModule,path,32768);
 if(!n||n>=32768)return;
 wchar_t* end=wcsrchr(path,L'\\');if(!end)return;
 wcscpy_s(end+1,32768-static_cast<size_t>(end+1-path),L"NightreignAilmentLifecycle.log");
 HANDLE h=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(h==INVALID_HANDLE_VALUE)return;
 DWORD done;WriteFile(h,msg,static_cast<DWORD>(strlen(msg)),&done,nullptr);CloseHandle(h);
}
#ifndef AILMENT_RETAIN_ORIGINAL_GATES
static bool HookStatusGate(void* manager,int kind) {
 const bool blocked=originalStatusGate(manager,kind);
 if(!blocked||context.actor!=ActorKind::Enemy)return blocked;
 const int state=IncomingState(context.incoming);
 const int privateDot=(kind==0&&state==2)?9909431:(kind==1&&state==5)?9909441:0;
 if(!privateDot||!HasActivePrivateDot(manager,privateDot))return blocked;
#ifndef LIFECYCLE_TESTS
 if(gateTraceSamples.fetch_add(1)<48){
  char line[192];sprintf_s(line,"BYPASS_ACTIVE_AILMENT_LOCK actor=2 incoming=%d kind=%d dot=%d\r\n",context.incoming,kind,privateDot);Trace(line);
 }
#endif
 return false;
}
#endif // AILMENT_RETAIN_ORIGINAL_GATES
#ifdef AILMENT_LAYER_SETTLEMENT
// The actor owns this native list for the duration of Apply. Retain no pointers
// after the call; retired DOTs cannot fund a burst, pending bursts cannot fund
// another burst before their authored cleanup has run.
static bool SnapshotLayers(void* actor,const LayerSettlement& rule,size_t& layers,bool& pending) noexcept {
 layers=0;pending=false;
 __try {
  const void* list=Read<void*>(actor,0x190);if(!list)return false;
  const void* node=Read<void*>(list,8);size_t visited=0;
  while(node) {
   if(++visited>65536)return false; // corrupt-list traversal guard, not a stack cap
   const unsigned flags=Read<unsigned>(node,0x68);const int id=Read<int>(node,8);
   if(!(flags&0x80000000u)) {
    for(const auto& other:kSettlements) {
     if(other.dot==rule.dot && id==other.output) {pending=true;break;}
    }
   }
   if(id==rule.dot && !(flags&0x800c0003u))++layers;
   const void* next=Read<void*>(node,0x38);if(next==node)return false;node=next;
  }
  return true;
 } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static std::atomic<unsigned> settlementTraceSamples{0};
#endif
static bool ReadWylderEnchant(std::uintptr_t at,void* out,std::size_t n) noexcept {
 if(at<0x10000||at>0x00007FFFFFFFFFFFULL-n)return false;
 __try {std::memcpy(out,reinterpret_cast<const void*>(at),n);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
static size_t CountPresent(void* actor,int id) noexcept;
// Uplifting Aromatic: regular and Scholar II/III bubbles replace slot 159.
// Only reject the shield itself. The separate attack buffs are still admitted.
static bool KeepRelicBubble(void* actor,int id) noexcept {
 if((id!=503500 && id!=708690) || Actor(actor)!=ActorKind::Player)return false;
 return CountPresent(actor,89795416) || CountPresent(actor,89795417) || CountPresent(actor,89795418);
}
static bool HookApply(void* actor,int id,void* source,void* arg4,void* aux,bool b6,bool b7,bool b8,bool b9,bool b10,int i11) {
 if(KeepRelicBubble(actor,id))return false;
 if(WylderEnchant::Category(id)&&Actor(actor)==ActorKind::Player&&
    WylderEnchant::Inspect(reinterpret_cast<std::uintptr_t>(actor),id,ReadWylderEnchant)!=WylderEnchant::Decision::Allow)
  return false;
 const Context previous=context;
 context={Actor(actor),id};
 if(context.actor==ActorKind::Enemy)id=EnemyCopy(id);
 size_t repetitions=1,applied=0;bool skip=false;
#ifdef AILMENT_LAYER_SETTLEMENT
 #if defined(AILMENT_LAYER_SETTLEMENT) && !defined(LIFECYCLE_TESTS)
 const int requestedId=id;
#endif
 bool settlement=false;
 if(context.actor==ActorKind::Enemy)for(const auto& rule:kSettlements)if(id==rule.input){
  size_t layers=0;bool pending=false;
  if(SnapshotLayers(actor,rule,layers,pending)){
   if(pending){skip=true;settlement=true;}
   else if(layers){id=rule.output;repetitions=layers;settlement=true;}
  }
  break;
 }
#endif
 context.incoming=id;
 const bool notifyEnemyDot=context.actor==ActorKind::Enemy&&IsPrivateDot(id);
 const bool notifyStock=context.actor==ActorKind::Player&&(id==506||id==1121);
 bool result=false;
 // The private payout rows use native category 10 so each consumed layer gets
 // an independent native damage instance. Original player rows and the engine
 // damage/cleanup timing stay intact. Never mutate a shared PARAM at runtime.
 __try {
  if(!skip)for(size_t i=0;i<repetitions;++i){
   if(!originalApply(actor,id,source,arg4,aux,b6,b7,b8,b9,b10,i11))break;
   ++applied;result=true;
  }
 }
 __finally {context=previous;}
 // This endpoint already owns native admission, immunity and enemy routing.
 // Notify only a successfully applied private DOT; neither a buildup dose nor
 // a failed application can refresh the nearby player's fate benefit.
 if(result&&applied&&notifyEnemyDot){
  #ifdef LIFECYCLE_TESTS
  (void)NotifyFateEnemy(actor,id);
#else
  const unsigned queued=NotifyFateEnemy(actor,id);
#endif
#ifndef LIFECYCLE_TESTS
  static std::atomic<unsigned> fateTraceSamples{0};
  if(fateTraceSamples.fetch_add(1)<96){char line[192];sprintf_s(line,"FATE_ENEMY_DOT_ADMITTED actor=2 id=%d admitted=%zu queued=%u\r\n",id,applied,queued);Trace(line);}
#endif
 }
 // Receipt only: leave the original player notification and all eleven ABI
 // arguments intact. The optional receiver never rejects native admission.
 if(result&&applied&&notifyStock)(void)NotifyStockReceived(actor,id);
#ifdef AILMENT_LAYER_SETTLEMENT
#ifndef LIFECYCLE_TESTS
 if(settlement && settlementTraceSamples.fetch_add(1)<32){
  char line[220];sprintf_s(line,"SETTLEMENT request=%d effect=%d expected=%zu admitted=%zu pendingSkipped=%d\r\n",requestedId,id,repetitions,applied,skip?1:0);Trace(line);
 }
#endif
#endif
#ifndef LIFECYCLE_TESTS
 if((IsPrivateDot(id) || (id>=kMappings[0].enemy && id<=kMappings[std::size(kMappings)-1].enemy) || id==8810301 || id==8810351 || id==8810401 || id==8810451 || id==6851401 || id==6851301) && traceSamples.fetch_add(1)<48){
  char line[180];sprintf_s(line,"APPLY actor=%d id=%d result=%d\r\n",static_cast<int>(Actor(actor)),id,result?1:0);Trace(line);
 }
#endif
 return result;
}
static bool HookConflict(void* existing,uint16_t incomingState) {
 // Native stateInfo 2/5 normally conflicts regardless of category 10.
 // Only an existing private enemy DOT may coexist with another proc.
 if(context.actor==ActorKind::Enemy && existing && IsPrivateDot(Read<int>(existing,8))) {
  const void* param=Read<void*>(existing);
  const auto kind=param?Read<uint16_t>(param,0x156):uint16_t(0);
  if(kind==incomingState && (kind==2 || kind==5))return false;
 }
 return originalConflict(existing,incomingState);
}
static void* SpEffectOwner(void* manager) noexcept;
#include "BreakWindow.inc"
#include "BreakWindowHooks.inc"
static bool HookAux(void* aux,void* paramWrapper,void* args) {
 const int id=Read<int>(paramWrapper,8);
 if(IsPrivateDot(id) && context.incoming==id) {
  // The input effect already crossed the native buildup threshold. This
  // zero-buildup DOT must become active, not enter the buildup gate again.
  // Unrecognized actors and players never receive private stacked DOTs.
  return context.actor!=ActorKind::Enemy;
 }
 if(break_window::enabled.load() && context.actor==ActorKind::Enemy)
  return break_window::Aux(aux,paramWrapper,args);
 return originalAux(aux,paramWrapper,args);
}

// ---- Co-op routing (see CoopSync.h) ----
// The native apply entry broadcasts the ID returned here, so an enemy copy
// chosen here reaches the other machines; HookApply's own remap then sees the
// copy and leaves it unchanged (copies are never sources).
static void* SpEffectOwner(void* manager) noexcept {
 if(!manager)return nullptr;
 __try {
  void* actor=Read<void*>(manager,coop_sync::kManagerOwnerOffset);
  if(!actor||Read<void*>(actor,coop_sync::kActorManagerOffset)!=manager)return nullptr;
  return actor;
 } __except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
static std::atomic<unsigned> substituteTraceSamples{0};
static bool HookSubstitute(void* manager,int id,int* out) {
 const bool substituted=originalSubstitute(manager,id,out);
 if(!out)return substituted;
 const int requested=substituted?*out:id;
 if(requested<0)return substituted;
 const int copy=EnemyCopy(requested);
 if(copy==requested)return substituted;
 void* actor=SpEffectOwner(manager);
 if(Actor(actor)!=ActorKind::Enemy)return substituted;
 *out=copy;
#ifndef LIFECYCLE_TESTS
 if(substituteTraceSamples.fetch_add(1)<32){char line[160];sprintf_s(line,"ROUTE_BEFORE_SYNC actor=2 request=%d copy=%d\r\n",requested,copy);Trace(line);}
#endif
 return true;
}
// Entries that still exist (not retired); a node added by this call counts.
static size_t CountPresent(void* actor,int id) noexcept {
 size_t count=0;
 __try {
  const void* list=Read<void*>(actor,coop_sync::kActorManagerOffset);if(!list)return 0;
  const void* node=Read<void*>(list,8);
  for(size_t visited=0;node&&visited<65536;++visited){
   if(Read<int>(node,8)==id&&!(Read<unsigned>(node,0x68)&0x80000000u))++count;
   const void* next=Read<void*>(node,0x38);if(next==node)break;node=next;
  }
 } __except(EXCEPTION_EXECUTE_HANDLER){}
 return count;
}
static std::atomic<unsigned> packetTraceSamples{0};
// Remote admission: the same actor context as HookApply, so the conflict hook
// lets received layers coexist; the same per-layer settlement, so the machine
// that owns the enemy pays one burst per layer it holds; the same optional
// Fate notification for a received private DOT, for this machine's player.
static std::uintptr_t HookPacketAdd(void* actor,int id,unsigned sequence,float rate) {
 if(KeepRelicBubble(actor,id))return 0;
 const Context previous=context;
 context={Actor(actor),id};
 const int requestedId=id;
 size_t repetitions=1;bool skip=false;
#ifdef AILMENT_LAYER_SETTLEMENT
 if(context.actor==ActorKind::Enemy)for(const auto& rule:kSettlements)if(id==rule.input){
  size_t layers=0;bool pending=false;
  if(SnapshotLayers(actor,rule,layers,pending)){
   if(pending)skip=true;
   else if(layers){id=rule.output;repetitions=layers;}
  }
  break;
 }
#endif
 context.incoming=id;
 const bool privateDot=context.actor==ActorKind::Enemy&&IsPrivateDot(id);
 const bool traced=context.actor==ActorKind::Enemy&&(privateDot||id!=requestedId||skip||id==9909430||id==9909440||
  (id>=kMappings[0].enemy&&id<=kMappings[std::size(kMappings)-1].enemy));
 const size_t before=privateDot?CountPresent(actor,id):0;
 std::uintptr_t result=0;
 break_window::Target visualTarget{};
 const bool visual=break_window::PeerMarker(actor,id,sequence,visualTarget);
 __try {
  if(!skip)for(size_t i=0;i<repetitions;++i)result=originalPacketAdd(actor,id,sequence,rate);
 }
 __finally {context=previous;}
 if(visual)break_window::Visual(visualTarget,break_window::PeerReceived,break_window::EarlierFor(id),rate>0&&rate<1?rate:1.);
 size_t admitted=0;
 if(privateDot){
  const size_t after=CountPresent(actor,id);admitted=after>before?after-before:0;
  if(admitted)(void)NotifyFateEnemy(actor,id);
 }
#ifndef LIFECYCLE_TESTS
 if(traced&&packetTraceSamples.fetch_add(1)<64){
  char line[200];sprintf_s(line,"REMOTE_ADD actor=2 request=%d id=%d repeat=%zu skipped=%d admitted=%zu\r\n",requestedId,id,skip?size_t(0):repetitions,skip?1:0,admitted);Trace(line);
 }
#else
 (void)traced;
#endif
 return result;
}

#ifndef LIFECYCLE_TESTS
struct HookSpec {uintptr_t rva;const unsigned char* expected;void* replacement;void** original;};
static DWORD WINAPI Install(void*) {
 imageBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
 HookSpec hooks[]={
  {kApplyRva,kApplyBytes,reinterpret_cast<void*>(&HookApply),reinterpret_cast<void**>(&originalApply)},
  {kConflictRva,kConflictBytes,reinterpret_cast<void*>(&HookConflict),reinterpret_cast<void**>(&originalConflict)},
  {kAuxRva,kAuxBytes,reinterpret_cast<void*>(&HookAux),reinterpret_cast<void**>(&originalAux)},
#ifndef AILMENT_RETAIN_ORIGINAL_GATES
  {kStatusGateRva,kStatusGateBytes,reinterpret_cast<void*>(&HookStatusGate),reinterpret_cast<void**>(&originalStatusGate)}
#endif
 };
 // All guards precede any mutation. A failed install leaves the PARAM's
 // complete native player/enemy lifecycle as a playable fallback.
 __try {
 if(memcmp(reinterpret_cast<void*>(imageBase+fate_enemy_interop::OriginalTeamGetterRva),fate_enemy_interop::OriginalTeamGetterBytes,sizeof(fate_enemy_interop::OriginalTeamGetterBytes))){
  Trace("ACTOR_TEAM_ABI_MISMATCH: hooks disabled.\r\n");return 2;}
 for(const auto& h:hooks)if(memcmp(reinterpret_cast<void*>(imageBase+h.rva),h.expected,16)){
  Trace("ABI_MISMATCH: hooks disabled; native lifecycle remains active.\r\n");return 1;}
 if(strcmp(reinterpret_cast<char*>(imageBase+kPlayerTypeNameRva),".?AVPlayerIns@CS@@") || strcmp(reinterpret_cast<char*>(imageBase+kEnemyTypeNameRva),".?AVEnemyIns@CS@@")){
  Trace("ACTOR_RTTI_MISMATCH: hooks disabled.\r\n");return 2;}
 } __except(EXCEPTION_EXECUTE_HANDLER) {
  Trace("ABI_MISMATCH: unreadable initialization signature; hooks disabled.\r\n");return 1;
 }
 if(MH_Initialize()!=MH_OK){Trace("MINHOOK_INIT_FAILED\r\n");return 3;}
 for(const auto& h:hooks)if(MH_CreateHook(reinterpret_cast<void*>(imageBase+h.rva),h.replacement,h.original)!=MH_OK){
  MH_Uninitialize();Trace("CREATE_HOOK_FAILED: all hooks rolled back.\r\n");return 4;}
 // Co-op routing is optional; each entry has its own guard (CoopSync.h).
 HookSpec coop[]={
  {coop_sync::kSubstituteRva,coop_sync::kSubstituteBytes,reinterpret_cast<void*>(&HookSubstitute),reinterpret_cast<void**>(&originalSubstitute)},
  {coop_sync::kPacketAddRva,coop_sync::kPacketAddBytes,reinterpret_cast<void*>(&HookPacketAdd),reinterpret_cast<void**>(&originalPacketAdd)},
 };
 bool coopReady[std::size(coop)]={};
 for(size_t i=0;i<std::size(coop);++i){
  bool match=false;
  __try {match=!memcmp(reinterpret_cast<void*>(imageBase+coop[i].rva),coop[i].expected,16);}
  __except(EXCEPTION_EXECUTE_HANDLER){match=false;}
  if(!match){Trace(i?"COOP_REMOTE_ADD_ABI_MISMATCH: received effects keep the native admission.\r\n":"COOP_ROUTE_ABI_MISMATCH: broadcasts keep the requested ID.\r\n");continue;}
  if(MH_CreateHook(reinterpret_cast<void*>(imageBase+coop[i].rva),coop[i].replacement,coop[i].original)!=MH_OK){
   Trace(i?"COOP_REMOTE_ADD_CREATE_FAILED\r\n":"COOP_ROUTE_CREATE_FAILED\r\n");continue;}
  coopReady[i]=true;
 }
 // Malenia phantom bullets: independent guard; a mismatch or failure drops only this fix.
 phantom_effects::base=imageBase;phantom_effects::trace=&Trace;
 if(!phantom_effects::AbiMatches())Trace("PHANTOM_WEAPON_EFFECTS_ABI_MISMATCH: phantom bullets keep native hit effects.\r\n");
 else if(MH_CreateHook(reinterpret_cast<void*>(imageBase+phantom_effects::kHitBuildRva),reinterpret_cast<void*>(&phantom_effects::Hook),reinterpret_cast<void**>(&phantom_effects::original))!=MH_OK)
  Trace("PHANTOM_WEAPON_EFFECTS_CREATE_FAILED\r\n");
 else Trace("PHANTOM_WEAPON_EFFECTS_READY\r\n");
 if(MH_EnableHook(MH_ALL_HOOKS)!=MH_OK){MH_DisableHook(MH_ALL_HOOKS);MH_Uninitialize();Trace("ENABLE_HOOK_FAILED: all hooks rolled back.\r\n");return 5;}
#ifdef AILMENT_RETAIN_ORIGINAL_GATES
 Trace("READY: native player and default immunity gates retained; expanded enemy routing; per-layer burst settlement; three ABI guards passed.\r\n");
 {char line[160];sprintf_s(line,"COOP_SYNC_READY route_before_broadcast=%d remote_admission=%d\r\n",coopReady[0]?1:0,coopReady[1]?1:0);Trace(line);}
 break_window::Install();
#else
 Trace("READY: native player lifecycle; active-ailment enemy buildup reopened; native-typed DOT stacking; four ABI guards passed.\r\n");
#endif
 return 0;
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
 if(reason==DLL_PROCESS_ATTACH){thisModule=instance;DisableThreadLibraryCalls(instance);HANDLE t=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(t)CloseHandle(t);}
 return TRUE;
}
#endif
