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

using ApplyFn=bool(*)(void*,int,void*,void*,void*,bool,bool,bool,bool,bool,int);
using ConflictFn=bool(*)(void*,uint16_t);
using AuxFn=bool(*)(void*,void*,void*);
using StatusGateFn=bool(*)(void*,int);
static ApplyFn originalApply=nullptr;
static ConflictFn originalConflict=nullptr;
static AuxFn originalAux=nullptr;
static StatusGateFn originalStatusGate=nullptr;
static uintptr_t imageBase=0;
static HMODULE thisModule=nullptr;
enum class ActorKind {Unknown,Player,Enemy};
struct Context {ActorKind actor=ActorKind::Unknown; int incoming=0;};
static thread_local Context context;
static std::atomic<unsigned> traceSamples{0};
static std::atomic<unsigned> gateTraceSamples{0};

template<class T> static T Read(const void* ptr,size_t offset=0) {T v;memcpy(&v,static_cast<const unsigned char*>(ptr)+offset,sizeof(v));return v;}
static bool IsPrivateDot(int id) {return id==9909431 || id==9909441;}
static ActorKind Actor(void* p) {
 if(!p)return ActorKind::Unknown;
 const auto vt=Read<uintptr_t>(p);
 if(vt==imageBase+kPlayerVtableRva)return ActorKind::Player;
 if(vt==imageBase+kEnemyVtableRva)return ActorKind::Enemy;
 return ActorKind::Unknown;
}
static int EnemyCopy(int id) {
 size_t lo=0,hi=std::size(kMappings);
 while(lo<hi){const size_t m=lo+(hi-lo)/2;if(kMappings[m].source<id)lo=m+1;else hi=m;}
 return lo<std::size(kMappings)&&kMappings[lo].source==id?kMappings[lo].enemy:id;
}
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
static void Trace(const char* msg) {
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
static bool HookApply(void* actor,int id,void* source,void* arg4,void* aux,bool b6,bool b7,bool b8,bool b9,bool b10,int i11) {
 const Context previous=context;
 context={Actor(actor),id};
 if(context.actor==ActorKind::Enemy)id=EnemyCopy(id);
 size_t repetitions=1,applied=0;bool skip=false;
#ifdef AILMENT_LAYER_SETTLEMENT
 const int requestedId=id;bool settlement=false;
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
static bool HookAux(void* aux,void* paramWrapper,void* args) {
 const int id=Read<int>(paramWrapper,8);
 if(IsPrivateDot(id) && context.incoming==id) {
  // The input effect already crossed the native buildup threshold. This
  // zero-buildup DOT must become active, not enter the buildup gate again.
  // Unrecognized actors and players never receive private stacked DOTs.
  return context.actor!=ActorKind::Enemy;
 }
 return originalAux(aux,paramWrapper,args);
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
 for(const auto& h:hooks)if(memcmp(reinterpret_cast<void*>(imageBase+h.rva),h.expected,16)){
  Trace("ABI_MISMATCH: hooks disabled; native lifecycle remains active.\r\n");return 1;}
 if(strcmp(reinterpret_cast<char*>(imageBase+kPlayerTypeNameRva),".?AVPlayerIns@CS@@") || strcmp(reinterpret_cast<char*>(imageBase+kEnemyTypeNameRva),".?AVEnemyIns@CS@@")){
  Trace("ACTOR_RTTI_MISMATCH: hooks disabled.\r\n");return 2;}
 if(MH_Initialize()!=MH_OK){Trace("MINHOOK_INIT_FAILED\r\n");return 3;}
 for(const auto& h:hooks)if(MH_CreateHook(reinterpret_cast<void*>(imageBase+h.rva),h.replacement,h.original)!=MH_OK){
  MH_Uninitialize();Trace("CREATE_HOOK_FAILED: all hooks rolled back.\r\n");return 4;}
 if(MH_EnableHook(MH_ALL_HOOKS)!=MH_OK){MH_DisableHook(MH_ALL_HOOKS);MH_Uninitialize();Trace("ENABLE_HOOK_FAILED: all hooks rolled back.\r\n");return 5;}
#ifdef AILMENT_RETAIN_ORIGINAL_GATES
 Trace("READY: native player and immunity gates retained; expanded enemy routing; per-layer burst settlement; three ABI guards passed.\r\n");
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
