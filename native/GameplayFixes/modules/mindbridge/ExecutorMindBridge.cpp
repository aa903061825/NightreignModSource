#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cassert>
#include <intrin.h>
#include "../WeaponMasterFull.h"
#include "../WM6Trace.h"
#include "CopyWatch.h"
using UP=std::uintptr_t;
using Backend=int(__fastcall*)(int,void*,void*);
static UP base{};
static Backend original{};
static HMODULE self{};
static volatile LONG stopping{};
static HANDLE trace=INVALID_HANDLE_VALUE;
static volatile LONG roleMask{};
static void Log(const char* message) noexcept {if(trace!=INVALID_HANDLE_VALUE){DWORD n=0;WriteFile(trace,message,static_cast<DWORD>(std::strlen(message)),&n,nullptr);}}
static bool Read(UP at,void* out,size_t n) noexcept {
 // Direct, guarded: ReadProcessMemory cost 0.4 us a call, eight calls a query, several queries a frame per player.
 if(at<0x10000||at>=0x7fffffffffffULL)return false;
 __try {std::memcpy(out,reinterpret_cast<const void*>(at),n);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
static UP Ptr(UP at) noexcept {UP p=0;return Read(at,&p,sizeof(p))?p:0;}
// Same local and controlled actor identities as the unchanged observer.
static int Role(UP actor,UP world,UP primary,UP controlled) noexcept {
 if(!actor||!world||!primary)return -1;
 return actor==primary||(controlled&&actor==controlled)?1:0;
}
static int CurrentRole(UP actor) noexcept {
 const UP world=Ptr(base+0x3c0f0a8);if(!world)return -1;
 const UP primary=Ptr(world+0x174e8),controlled=Ptr(world+0x174f0);
 std::uint64_t handle=0,after=0;if(!Read(actor+8,&handle,8)||!handle)return -1;
 const int role=Role(actor,world,primary,controlled);
 if(!Read(actor+8,&after,8)||handle!=after||world!=Ptr(base+0x3c0f0a8)||primary!=Ptr(world+0x174e8)||controlled!=Ptr(world+0x174f0))return -1;
 return role;
}
static int Roundtable() noexcept {
 using MapFn=void(__fastcall*)(unsigned*);
 unsigned map=0xffffffffu;
 // Signature is the maintained LocalRewardForge ReadRewardMap contract.
 __try {reinterpret_cast<MapFn>(base+0x1fe1d0)(&map);}
 __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
 if(!map||map==0xffffffffu)return -1;
 return map==0x0a000000u?1:0;
}
// Stuck 处决 request. Losing the race for a teammate's execution: the throw node Update 0x494f80 finds no
// target and 0x491bb0 -> 0x4fc9f0 unregisters the node (+0x40 = 0, target handle +0x18 = -1) but leaves the state
// +0x68 at 1/2 ("requested"). Nothing resets it afterwards, so env(HasThrowRequest) = 1112 (state != 0) stays TRUE and
// c0000.hks returns before input, damage and death: the hero walks in place, ignores buttons, and never dies at 0 HP.
// Local hero only: after kStuckMs in that shape we set the node's own deferred-reset bit (+0x168 & 2), which the next
// native Update (0x494f80) turns into the normal reset 0x491be0.
constexpr ULONGLONG kStuckMs=1000,kGapMs=250,kPendingMs=3000;
struct ThrowShape{int state;unsigned char registered;long long target;};
static bool Stuck(const ThrowShape& s) noexcept {return (s.state==1||s.state==2)&&!s.registered&&s.target==-1;}
// Continuous observation: HKS asks 1112 every frame, so a gap longer than kGapMs restarts the window.
struct StuckClock{UP node;ULONGLONG since,seen;};
static bool Due(StuckClock& c,UP node,ULONGLONG now) noexcept {
 if(c.node!=node||now-c.seen>kGapMs){c.node=node;c.since=c.seen=now;return false;}
 c.seen=now;
 if(now-c.since<kStuckMs)return false;
 c.since=now;return true;
}
static volatile LONG throwReady{};
static SRWLOCK throwLock=SRWLOCK_INIT;
static StuckClock stuckClock{};
static UP pendingNode{};
static ULONGLONG pendingAt{};
static unsigned resets{};
static int(*roleOf)(UP)=CurrentRole;
static ULONGLONG(WINAPI* nowMs)()=GetTickCount64;
static UP NodeOf(UP actor) noexcept {const UP modules=Ptr(actor+0x1b8),thrower=modules?Ptr(modules+0x88):0;return thrower?Ptr(thrower+0x10):0;}
static bool RequestReset(UP node) noexcept {
 __try {_InterlockedOr8(reinterpret_cast<volatile char*>(node+0x168),2);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
static void ThrowWatch(UP actor,int result) noexcept {
 if(!result&&!pendingNode)return;
 AcquireSRWLockExclusive(&throwLock);
 const ULONGLONG now=nowMs();
 if(pendingNode&&now-pendingAt>kPendingMs)pendingNode=0;
 const UP node=(result||pendingNode)?NodeOf(actor):0;
 char line[224]{};
 if(node&&!result){
  if(node==pendingNode){sprintf_s(line,"{\"event\":\"throw_stuck_cleared\",\"node\":\"0x%llx\",\"ms\":%llu}\r\n",static_cast<unsigned long long>(node),now-pendingAt);pendingNode=0;}
 } else if(node){
  ThrowShape s{};
  const bool stuck=Read(node+0x68,&s.state,4)&&Read(node+0x40,&s.registered,1)&&Read(node+0x18,&s.target,8)&&Stuck(s);
  if(!stuck){if(node==stuckClock.node)stuckClock.node=0;}
  else if(roleOf(actor)==1&&Due(stuckClock,node,now)&&RequestReset(node)){
   pendingNode=node;pendingAt=now;const unsigned n=++resets;
   if(n<=32||n%100==0)sprintf_s(line,"{\"event\":\"throw_stuck_reset\",\"actor\":\"0x%llx\",\"node\":\"0x%llx\",\"state\":%d,\"count\":%u}\r\n",static_cast<unsigned long long>(actor),static_cast<unsigned long long>(node),s.state,n);
  }
 }
 ReleaseSRWLockExclusive(&throwLock);
 if(line[0])Log(line);
}

// The switch and diagnostics share a stable read of the same right slot, after TAE 33.
static wm6::Item RightSnapshot(UP actor) noexcept {
 wm6::Item item{};
 const UP eq=Ptr(actor+0x670);int slot=-1,weapon=-1,again=-1;
 if(!eq||!Read(eq+8,&slot,sizeof(slot))||slot<0||slot>2)return item;
 if(!Read(eq+0x9c+4u*(2u*static_cast<unsigned>(slot)+1u),&weapon,sizeof(weapon)))return item;
 if(!Read(eq+8,&again,sizeof(again))||again!=slot||Ptr(actor+0x670)!=eq)return item;
 return {weapon,slot,wm6::Field(weapon,2),wm6::Field(weapon,3)};
}
#ifdef EXECUTOR_BRIDGE_SELFTEST
static unsigned summaries=0,flickers=0;
static char lastSummary[1152]{};
#endif
static int SwitchQuery(UP actor,int query) noexcept {
 if(!actor||roleOf(actor)!=1)return 0;
 if(query==9917||query==9918){
  AcquireSRWLockShared(&wm6::lock);
  const int saved=(wm6::active.actor==actor&&wm6::active.fire)?wm6::active.after.id:-1;
  ReleaseSRWLockShared(&wm6::lock);
  const int id=saved>0?saved:RightSnapshot(actor).id;
  return query==9917?autoheavy::Lookup(id,2):autoheavy::Lookup(id,1)/100;
 }
 char line[1152]{};
 const wm6::Item item=(query>=9920&&query<=9925)?RightSnapshot(actor):wm6::Item{};
 const int result=wm6::Note(actor,query,item,nowMs(),line);
 if(line[0]){
#ifdef EXECUTOR_BRIDGE_SELFTEST
  ++summaries;strcpy_s(lastSummary,line);
#else
  gameplay_host::Log(FIX_MODULE_ID,line);
#endif
 }
 return result;
}
// Local beast-script identity. HKS represents numbers as floats, so read one 16-bit word per call.
// Reserve 0 for an unavailable handle. No change to actor memory or to network packets.
static int BeastKeyWord(int query, UP actor) noexcept {
 std::uint64_t handle{};
 if (!actor || !Read(actor+8,&handle,sizeof(handle)) || !handle || handle==~std::uint64_t{}) return 0;
 return 1+int((handle >> (16u*unsigned(query-9980))) & 0xffffu);
}
static int __fastcall Dispatch(int query,void* lua,void* actor) noexcept {
 if(query>=9980 && query<=9983)return BeastKeyWord(query,reinterpret_cast<UP>(actor));
 if(query==9917||query==9918||(query>=9920&&query<=9928)||(query>=9930&&query<=9938)||
    (query>=9941&&query<=9949)||(query>=9950&&query<=9955)||(query>=9960&&query<=9969)||
    (query>=9971&&query<=9979))return SwitchQuery(reinterpret_cast<UP>(actor),query);
 if(query==9901){const int role=CurrentRole(reinterpret_cast<UP>(actor));const LONG bit=1<<(role+1);const LONG was=InterlockedOr(&roleMask,bit);
  if(!(was&bit)){char line[192]{};sprintf_s(line,"{\"query\":9901,\"actor\":\"0x%llx\",\"role\":%d,\"actorMemoryWrites\":false}\r\n",static_cast<unsigned long long>(reinterpret_cast<UP>(actor)),role);Log(line);}return role;}
 if(query==9902)return Roundtable();
 const int result=original?original(query,lua,actor):0;
 if(query==1112){
  if(throwReady)ThrowWatch(reinterpret_cast<UP>(actor),result);
  char line[1000];
  if(copy_watch::Watch(reinterpret_cast<UP>(actor),nowMs(),line,sizeof(line))){
#ifdef EXECUTOR_BRIDGE_SELFTEST
   ++flickers;strcpy_s(lastSummary,line);
#else
   gameplay_host::Log(FIX_MODULE_ID,line);
#endif
  }
 }
 return result;
}
static bool Match(UP rva,const unsigned char* bytes,size_t n) noexcept {unsigned char got[64]{};return n<=sizeof(got)&&Read(base+rva,got,n)&&std::memcmp(got,bytes,n)==0;}
static bool Guard() noexcept {
 constexpr unsigned char env[]={0x44,0x8b,0xc9,0x4d,0x85,0xc0,0x74,0x1f,0x49,0x8b,0x80,0xb8,0x01,0,0};
 constexpr unsigned char map[]={0x48,0x8b,0x05,0xf9,0x96,0xa0,0x03,0x8b,0x90,0x64,0x01,0,0,0x48,0x8b,0xc1,0x89,0x11,0xc3};
 return Match(0x408030,env,sizeof(env))&&Match(0x1fe1d0,map,sizeof(map));
}
// Native shape the stuck-throw reset relies on; any mismatch leaves 1112 untouched.
static bool ThrowGuard() noexcept {
 // case 1112: [[chr+0x1b8]+0x88] -> 0x4909b0
 constexpr unsigned char query[]={0x48,0x8b,0x06,0x48,0x8b,0x88,0xb8,0x01,0,0,0x48,0x8b,0x89,0x88,0,0,0,0xe8,0x84,0x61,0x09,0};
 // module+0x10 = node -> 0x493930
 constexpr unsigned char module[]={0x48,0x83,0xec,0x28,0x48,0x8b,0x49,0x10,0xe8,0x73,0x2f,0,0,0x84,0xc0,0x0f,0x94,0xc0,0x48,0x83,0xc4,0x28,0xc3};
 // state = node+0x68
 constexpr unsigned char state[]={0x83,0x79,0x68,0,0x0f,0x95,0xc0,0xc3};
 // Update: +0x168 & 2 -> 0x491be0, then clears the bit
 constexpr unsigned char update[]={0x40,0x57,0x48,0x83,0xec,0x40,0x80,0xa1,0x68,0x01,0,0,0xfe,0x48,0x8b,0xf9,0xf6,0x81,0x68,0x01,0,0,0x02,0x0f,0x29,0x74,0x24,0x30,0x0f,0x29,0x7c,0x24,0x20,0x0f,0x28,0xf9,0x74,0x0c,0xe8,0x35,0xcc,0xff,0xff,0x80,0xa7,0x68,0x01,0,0,0xfd};
 // reset: state +0x68 = 0
 constexpr unsigned char reset[]={0x40,0x53,0x48,0x83,0xec,0x30,0x8b,0x41,0x68,0x48,0x8b,0xd9,0xc7,0x41,0x68,0,0,0,0};
 // unregister: tests +0x40, then +0x40 = 0 and +0x18 = -1
 constexpr unsigned char unreg[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0x79,0x40,0,0x48,0x8b,0xd9};
 constexpr unsigned char unregTail[]={0xc7,0x43,0x40,0,0,0,0,0x48,0xc7,0x43,0x18,0xff,0xff,0xff,0xff};
 return Match(0x3fa816,query,sizeof(query))&&Match(0x4909b0,module,sizeof(module))&&Match(0x493930,state,sizeof(state))&&Match(0x494f80,update,sizeof(update))
  &&Match(0x491be0,reset,sizeof(reset))&&Match(0x4fc9f0,unreg,sizeof(unreg))&&Match(0x4fca57,unregTail,sizeof(unregTail));
}
static bool SwapSlot(UP slot,void* expected,void* replacement) noexcept {
 __try {return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(slot),replacement,expected)==expected;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
[[maybe_unused]] static DWORD WINAPI Install(void*) {
 wchar_t path[32768]{};if(GetModuleFileNameW(self,path,32768)){auto slash=wcsrchr(path,L'\\');if(slash){swprintf_s(slash+1,32768-static_cast<size_t>(slash+1-path),L"ExecutorMindBridge-%lu.jsonl",GetCurrentProcessId());trace=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);}}
 base=reinterpret_cast<UP>(GetModuleHandleW(nullptr));if(!Guard()){Log("{\"event\":\"abi_guard_failed\"}\r\n");return 0;}
 original=reinterpret_cast<Backend>(base+0x408030);
 Log("{\"event\":\"abi_guard_pass\",\"builtinForwarding\":true,\"actorMemoryWrites\":false}\r\n");
 if(ThrowGuard()){InterlockedExchange(&throwReady,1);Log("{\"event\":\"throw_guard_pass\",\"query\":1112,\"stuckMs\":1000}\r\n");}
 else Log("{\"event\":\"throw_guard_failed\"}\r\n");
 for(unsigned n=0;n<144000&&!stopping;++n){
  const UP manager=Ptr(base+0x3c1d3d8),callback=manager?Ptr(manager+0x10):0;
  if(callback==base+0x408030){
   if(manager==Ptr(base+0x3c1d3d8)&&SwapSlot(manager+0x10,reinterpret_cast<void*>(callback),reinterpret_cast<void*>(&Dispatch))){Log("{\"event\":\"env_extension_installed\",\"queries\":[9901,9902,9917,9918]}\r\n");Sleep(250);continue;}
  }
  Sleep(callback==reinterpret_cast<UP>(&Dispatch)?250:25);
 }
 return 0;
}
#ifndef EXECUTOR_BRIDGE_SELFTEST
BOOL WINAPI DllMain(HMODULE module,DWORD reason,LPVOID){
 if(reason==DLL_PROCESS_ATTACH){self=module;HMODULE pinned=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&Dispatch),&pinned);DisableThreadLibraryCalls(module);auto t=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(t)CloseHandle(t);}
 if(reason==DLL_PROCESS_DETACH){InterlockedExchange(&stopping,1);const UP manager=Ptr(base+0x3c1d3d8);if(manager&&original)SwapSlot(manager+0x10,reinterpret_cast<void*>(&Dispatch),reinterpret_cast<void*>(original));}
 return TRUE;
}
#else
static int __fastcall Fake(int q,void* l,void* a){return q+static_cast<int>(reinterpret_cast<UP>(l))+static_cast<int>(reinterpret_cast<UP>(a));}
int main(){
 assert(Role(3,1,3,4)==1);assert(Role(4,1,3,4)==1);assert(Role(5,1,3,4)==0);
 assert(Role(5,0,3,4)==-1);assert(Role(5,1,0,4)==-1);assert(Role(0,1,3,4)==-1);
 original=Fake;assert(Dispatch(328,reinterpret_cast<void*>(7),reinterpret_cast<void*>(9))==344);
 assert(Dispatch(1116,reinterpret_cast<void*>(2),reinterpret_cast<void*>(3))==1121);
 base=reinterpret_cast<UP>(GetModuleHandleW(nullptr));assert(!Guard());
 void* slot=reinterpret_cast<void*>(3);
 assert(SwapSlot(reinterpret_cast<UP>(&slot),reinterpret_cast<void*>(3),reinterpret_cast<void*>(4))&&slot==reinterpret_cast<void*>(4));
 assert(!SwapSlot(reinterpret_cast<UP>(&slot),reinterpret_cast<void*>(3),reinterpret_cast<void*>(5))&&slot==reinterpret_cast<void*>(4));
 assert(!SwapSlot(0,nullptr,reinterpret_cast<void*>(4)));
 assert(!ThrowGuard());
 // Stuck shape: requested (1/2), unregistered, no target.
 assert(Stuck({1,0,-1})&&Stuck({2,0,-1}));
 assert(!Stuck({1,1,-1})&&!Stuck({1,0,5})&&!Stuck({3,0,-1})&&!Stuck({0,0,-1})&&!Stuck({4,0,-1}));
 // Window: continuous 1 s, re-armed after firing, restarted by a gap or another node.
 {StuckClock c{};assert(!Due(c,7,0));for(ULONGLONG t=200;t<1000;t+=200)assert(!Due(c,7,t));assert(Due(c,7,1000));assert(!Due(c,7,1100));
  for(ULONGLONG t=1200;t<2000;t+=200)assert(!Due(c,7,t));assert(Due(c,7,2000));
  assert(!Due(c,7,2400));for(ULONGLONG t=2600;t<3400;t+=200)assert(!Due(c,7,t));assert(Due(c,7,3400));
  assert(!Due(c,8,3500));for(ULONGLONG t=3700;t<4500;t+=200)assert(!Due(c,8,t));assert(Due(c,8,4500));}
 // Dispatch with a fake local hero whose node is stuck.
 struct alignas(16) Node{unsigned char raw[0x180];} node{};
 alignas(16) unsigned char thrower[0x20]{},modules[0x90]{},actorMem[0x1c0]{};
 const UP nodeAt=reinterpret_cast<UP>(&node),throwerAt=reinterpret_cast<UP>(thrower),modulesAt=reinterpret_cast<UP>(modules),actorAt=reinterpret_cast<UP>(actorMem);
 std::memcpy(thrower+0x10,&nodeAt,8);std::memcpy(modules+0x88,&throwerAt,8);std::memcpy(actorMem+0x1b8,&modulesAt,8);
 auto setNode=[&](int s,unsigned char reg,long long target){std::memcpy(node.raw+0x68,&s,4);node.raw[0x40]=reg;std::memcpy(node.raw+0x18,&target,8);};
 static ULONGLONG fakeNow=0;static int fakeRole=1;static Node* fakeNode=nullptr;fakeNode=&node;
 original=[](int q,void*,void*)->int{if(q!=1112)return 0;int s=0;std::memcpy(&s,fakeNode->raw+0x68,4);return s!=0;};
 roleOf=[](UP)->int{return fakeRole;};
 nowMs=[]()->ULONGLONG{return fakeNow;};
 void* const a=reinterpret_cast<void*>(actorAt);

 {alignas(16) unsigned char hPlayer[0x700]{},eq[0x200]{};
  *reinterpret_cast<UP*>(hPlayer+0x670)=reinterpret_cast<UP>(eq);
  int& equipSlot=*reinterpret_cast<int*>(eq+8);int& selected=*reinterpret_cast<int*>(eq+0x9c+4*3);
  equipSlot=1;
  for(const auto& r:autoheavy::variants){selected=r[0]*100+9;assert(Dispatch(9917,nullptr,hPlayer)==r[2]);assert(Dispatch(9918,nullptr,hPlayer)==r[1]/100);}
  for(int j=0;j<80;++j){
   fakeNow=1000; selected=j%2?8510000:2510000;Dispatch(9920,nullptr,hPlayer);
   selected=5090000;fakeNow+=100;
   assert(Dispatch(9923,nullptr,hPlayer)==27&&Dispatch(9926,nullptr,hPlayer)==169);
   assert(Dispatch(9927,nullptr,hPlayer)==50900);
   Dispatch(9930,nullptr,hPlayer);Dispatch(9941,nullptr,hPlayer);Dispatch(9951,nullptr,hPlayer);
   Dispatch(9971,nullptr,hPlayer);
   wm6::Hit(hPlayer,117801140,147000140);wm6::Wave(hPlayer,9790034,false);wm6::Wave(hPlayer,9795014,true);
   fakeNow+=780;Dispatch(9960,nullptr,hPlayer);
   assert(strstr(lastSummary,"MeleeCatalyst_ExactRoute_2")&&strstr(lastSummary,"wave=9790034")&&
          strstr(lastSummary,"reason=node-exit")&&strstr(lastSummary,"after_fire_ms=780")&&
          strstr(lastSummary,"from_grip=1H")&&strstr(lastSummary,"to=5090000"));
  }
  assert(summaries==80);puts("WM6_SWITCH_SUMMARIES_PASS count=80");puts(lastSummary);
  selected=4051809;assert(Dispatch(9918,nullptr,hPlayer)==40500);
  selected=4050310;assert(Dispatch(9918,nullptr,hPlayer)==0);
  selected=3550001;assert(Dispatch(9918,nullptr,hPlayer)==35500);
  selected=2000000;assert(Dispatch(9918,nullptr,hPlayer)==0);
  selected=3100000;assert(Dispatch(9917,nullptr,hPlayer)==3);
  selected=3550000;assert(Dispatch(9917,nullptr,hPlayer)==0);
  selected=12201800;assert(Dispatch(9917,nullptr,hPlayer)==3);
  fakeRole=0;assert(Dispatch(9918,nullptr,hPlayer)==0);assert(Dispatch(9917,nullptr,hPlayer)==0);fakeRole=1;
  equipSlot=3;assert(Dispatch(9917,nullptr,hPlayer)==0);equipSlot=0;assert(Dispatch(9917,nullptr,hPlayer)==0);
  assert(Dispatch(9917,nullptr,nullptr)==0);puts("WM_HEAVY_HANDS_PASS");
 }
 assert(NodeOf(actorAt)==nodeAt);
 // Guard failed: 1112 forwards untouched.
 setNode(1,0,-1);for(fakeNow=0;fakeNow<=2000;fakeNow+=100)assert(Dispatch(1112,nullptr,a)==1);assert(node.raw[0x168]==0);
 throwReady=1;stuckClock={};
 // Peer actor: never touched.
 fakeRole=0;for(fakeNow=10000;fakeNow<=12000;fakeNow+=100)Dispatch(1112,nullptr,a);assert(node.raw[0x168]==0&&!pendingNode);
 // Registered request (normal flow, waiting for the manager): never touched.
 fakeRole=1;stuckClock={};setNode(1,1,0x1234);for(fakeNow=20000;fakeNow<=23000;fakeNow+=100)Dispatch(1112,nullptr,a);assert(node.raw[0x168]==0);
 // Throw in progress (state 3): never touched.
 setNode(3,0,-1);for(fakeNow=30000;fakeNow<=33000;fakeNow+=100)Dispatch(1112,nullptr,a);assert(node.raw[0x168]==0);
 // Stuck local hero: bit set after 1 s, other flag bits kept.
 node.raw[0x168]=0x10;setNode(1,0,-1);
 for(fakeNow=40000;fakeNow<41000;fakeNow+=100){assert(Dispatch(1112,nullptr,a)==1);assert(node.raw[0x168]==0x10);}
 assert(Dispatch(1112,nullptr,a)==1&&node.raw[0x168]==0x12&&pendingNode==nodeAt&&resets==1);
 // Native Update resets the node: the next 1112 is FALSE and the pending reset is cleared.
 node.raw[0x168]=0x10;setNode(0,0,-1);fakeNow=41030;assert(Dispatch(1112,nullptr,a)==0&&!pendingNode);
 // Other queries never reach the watch.
 setNode(1,0,-1);for(fakeNow=50000;fakeNow<=52000;fakeNow+=100)Dispatch(1116,nullptr,a);assert(node.raw[0x168]==0x10&&resets==1);
 // Copy watch: a blade that comes and goes every frame is reported once, with the changes; play by hand never is.
 {alignas(16) unsigned char copy[0x700]{},eq[0x200]{},list[0x20]{},blade[0x80]{};
  const auto put=[](unsigned char* at,UP v){std::memcpy(at,&v,8);};
  put(copy+0x670,reinterpret_cast<UP>(eq));put(copy+0x190,reinterpret_cast<UP>(list));*reinterpret_cast<int*>(blade+8)=707060;
  int& grip=*reinterpret_cast<int*>(eq);int& right=*reinterpret_cast<int*>(eq+8);*reinterpret_cast<int*>(eq+0x9c+4*3)=9000000;right=1;grip=1;
  flickers=0;const auto frame=[&](bool out){put(list+8,out?reinterpret_cast<UP>(blade):0);fakeNow+=16;Dispatch(1112,nullptr,copy);};
  fakeNow=100000;for(int i=0;i<4000;++i){if(i%20==0)grip=grip==1?3:1;frame(i/300%2!=0);}assert(!flickers); // grip 3 times a second, blade every 5 s
  put(list+8,reinterpret_cast<UP>(blade));for(int i=0;i<40;++i)frame(true);assert(!flickers);
  for(int i=0;i<200;++i)frame(i%2!=0);assert(flickers==1&&strstr(lastSummary,"COPY_FLICKER")&&strstr(lastSummary,"|16:")&&strstr(lastSummary,",9000000,"));puts(lastSummary);
  for(int i=0;i<400;++i)frame(i%2!=0);assert(flickers==2); // at most one line in 5 s
  LARGE_INTEGER f{},t0{},t1{};QueryPerformanceFrequency(&f);QueryPerformanceCounter(&t0);char line[1000];
  for(int i=0;i<200000;++i)(void)copy_watch::Watch(reinterpret_cast<UP>(copy),fakeNow,line,sizeof(line));QueryPerformanceCounter(&t1);
  printf("COPY_WATCH_PASS ns_per_call=%.0f\n",double(t1.QuadPart-t0.QuadPart)*1e9/double(f.QuadPart)/200000);}
 // Unreadable actor: no crash, result forwarded.
 original=[](int,void*,void*)->int{return 1;};assert(Dispatch(1112,nullptr,reinterpret_cast<void*>(3))==1);
 puts("BRIDGE_PASS: local/controlled/peer/unavailable, built-in forwarding, stuck-throw reset (shape, 1 s window, peer/registered/in-progress untouched, clear); gameplay pending");
}
#endif
