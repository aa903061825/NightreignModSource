#include "../src/core.hpp"
#include "../src/roguelike_effect_observer.hpp"
#include <array>
#include <thread>
#include <atomic>
using namespace revenantfix::internal;
namespace {
unsigned checks{},nativeCalls{},spawnCalls{},cleanupCalls{};bool destroyOnCleanup{},convertOnCleanup{};
std::array<uint8_t,0x200> reward{},otherReward{};std::array<uint8_t,0x600> manager{};
void* selected=reward.data();constexpr uint32_t Id=0x123402;
void Require(bool ok,const char* text){++checks;if(!ok){std::fprintf(stderr,"REWARD_INTEROP_FAIL check=%u %s\n",checks,text);std::abort();}}
void* __fastcall Find(void* m,uint32_t id){return m==manager.data()&&id==Id?selected:nullptr;}
void __fastcall Spawn(void*,void*,uint8_t,int16_t){++spawnCalls;}
void __fastcall Cleanup(void*,void* node){++cleanupCalls;if(convertOnCleanup){auto* p=static_cast<uint8_t*>(node)+0xca;uint16_t flags;std::memcpy(&flags,p,2);flags=static_cast<uint16_t>(flags&~0x0180);std::memcpy(p,&flags,2);}if(destroyOnCleanup)selected=nullptr;}
uint8_t __fastcall Native(void*,uint32_t,uint8_t){++nativeCalls;return 0x73;}
void Put16(std::array<uint8_t,0x200>& a,size_t at,uint16_t v){std::memcpy(a.data()+at,&v,2);}
void Put32(std::array<uint8_t,0x200>& a,size_t at,uint32_t v){std::memcpy(a.data()+at,&v,4);}
void Put64(std::array<uint8_t,0x200>& a,size_t at,uint64_t v){std::memcpy(a.data()+at,&v,8);}
void ResetReward(){reward={};otherReward={};selected=reward.data();spawnCalls=cleanupCalls=0;destroyOnCleanup=convertOnCleanup=false;ForgetLocalRewardDiscardRequest(Id);reward[0x20]=1;Put32(reward,0x78,Id);Put64(reward,0x80,0x123456);Put32(reward,0x28,0x40002776);Put32(reward,0x70,1);Put16(reward,0xca,0x40c0);}
void Absolute(uint8_t* out,void* target){const uint8_t j[]={0xff,0x25,0,0,0,0};std::memcpy(out,j,6);std::memcpy(out+6,&target,8);}
}
int main(int argc,char** argv){
 Require(argc==2,"fixture module path required");
 const HMODULE fixture=LoadLibraryA(argv[1]);Require(fixture!=nullptr,"load test-owned fixture module");
 using ResetFn=void(__cdecl*)(ApplySpEffectFn);using CountFn=uint32_t(__cdecl*)(uint32_t);
 const auto reset=reinterpret_cast<ResetFn>(GetProcAddress(fixture,"Reset"));const auto count=reinterpret_cast<CountFn>(GetProcAddress(fixture,"Count"));
 const auto before=reinterpret_cast<eldennr_effect_interop::BeforeFn>(GetProcAddress(fixture,"Before"));
 const auto after=reinterpret_cast<eldennr_effect_interop::AfterFn>(GetProcAddress(fixture,"After"));
 const auto inlineEntry=reinterpret_cast<ApplySpEffectFn>(GetProcAddress(fixture,"Inline"));
 Require(reset&&count&&before&&after&&inlineEntry,"fixture exports exist");
 g_game_base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
 const eldennr_effect_interop::Observer valid{sizeof(eldennr_effect_interop::Observer),1,g_game_base,before,after};
 // Exercise the actual RF relocation/HookApplySpEffect implementation against
 // owned executable memory, not an attached process or game executable.
 for(bool coreFirst:{true,false}){
  InterlockedExchangePointer(&g_rogue_observer_published,nullptr);InterlockedExchange(&g_rogue_effect_hook_ready,0);g_rogue_observer_storage={};reset(&Native);nativeCalls=0;
  auto* code=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));Require(code!=nullptr,"owned code allocation");
  if(coreFirst){
   // Exact 19-byte shape emitted by NativeGrantEntryPatch: 14 NOP then E9.
   std::memset(code,0x90,14);code[14]=0xe9;const int32_t displacement=0x100-19;std::memcpy(code+15,&displacement,4);Absolute(code+0x100,reinterpret_cast<void*>(inlineEntry));
  }else{
   const uint8_t prefix[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xec,0xe0,0,0,0};
   std::memcpy(code,prefix,sizeof(prefix));size_t at=sizeof(prefix);
   code[at++]=0x48;code[at++]=0xb8;void* target=reinterpret_cast<void*>(&Native);std::memcpy(code+at,&target,8);at+=8;code[at++]=0xff;code[at++]=0xd0;
   const uint8_t tail[]={0x48,0x8b,0x9c,0x24,0xf0,0,0,0,0x48,0x8b,0xb4,0x24,0xf8,0,0,0,0x48,0x81,0xc4,0xe0,0,0,0,0x5f,0xc3};std::memcpy(code+at,tail,sizeof(tail));
  }
  FlushInstructionCache(GetCurrentProcess(),code,4096);
  InlineHook hook{};
  {eldennr_effect_interop::InstallLock lock;Require(static_cast<bool>(lock),"install lock acquired");Require(InstallInlineHook(hook,reinterpret_cast<uintptr_t>(code),reinterpret_cast<void*>(&HookApplySpEffect),19,reinterpret_cast<void**>(&g_apply_sp_effect),"selftest_owned_effect_entry"),"production RF installer");InterlockedExchange(&g_rogue_effect_hook_ready,1);}
  if(!coreFirst){
   auto bad=valid;bad.version=2;Require(EldenNR_RegisterCoreEffectObserverV1(&bad)==0,"wrong protocol rejected");bad=valid;bad.gameBase++;Require(EldenNR_RegisterCoreEffectObserverV1(&bad)==0,"wrong image rejected");
   Require(EldenNR_RegisterCoreEffectObserverV1(&valid)==1,"RF-first observer registered");Require(EldenNR_RegisterCoreEffectObserverV1(&valid)==2,"same registration idempotent");
  }
  const auto call=reinterpret_cast<ApplySpEffectFn>(code);
  for(unsigned slot=1;slot<=6;++slot)for(uint32_t effect:{8972080u,8976080u,8976220u,31u}){
   const auto old=nativeCalls;const auto c=call(reinterpret_cast<void*>(static_cast<uintptr_t>(slot)),effect,0);
   Require(c==0x73&&nativeCalls==old+1,"native result and exactly one call preserved");
   Require(count(0)==nativeCalls&&count(1)==nativeCalls&&count(2)==0,"one before and one after in both load orders");
  }
  VirtualFree(code,0,MEM_RELEASE);
 }
 // A concurrent installer cannot pass while another thread owns the same lock.
 std::atomic<bool> attempted{},entered{};std::thread worker;
 {eldennr_effect_interop::InstallLock lock;Require(static_cast<bool>(lock),"outer lock");worker=std::thread([&]{attempted=true;eldennr_effect_interop::InstallLock inner;if(inner)entered=true;});while(!attempted)Sleep(1);Sleep(20);Require(!entered,"concurrent entry waits");}
 worker.join();Require(entered,"concurrent entry resumes after release");
 // Return-width regression: a false AL with nonzero upper RAX is still false.
 auto* width=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));Require(width!=nullptr,"return-width code memory");
 const uint8_t returnFalse[]={0x48,0xb8,0x00,0x12,0x34,0x56,0x78,0x9a,0xbc,0xde,0xc3};std::memcpy(width,returnFalse,sizeof(returnFalse));FlushInstructionCache(GetCurrentProcess(),width,16);
 g_reward_entry_available=reinterpret_cast<RewardEntryAvailableFn>(width);Require(SafeRewardEntryAvailable(reward.data()+0x20)==0,"native AL false excludes undefined upper bits");
 width[2]=1;FlushInstructionCache(GetCurrentProcess(),width,16);Require(SafeRewardEntryAvailable(reward.data()+0x20)==1,"native AL true");VirtualFree(width,0,MEM_RELEASE);g_reward_entry_available=nullptr;
 g_reward_find_by_id=&Find;g_reward_spawn_map_node=&Spawn;g_reward_local_discard_apply=&Cleanup;g_config.fix_reward_discard=true;
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);const auto untouched=reward;TryClientRewardDiscardFallback(manager.data(),Id,g_reward_local_discard_apply_count,6);Require(reward==untouched&&spawnCalls==0&&cleanupCalls==0,"asynchronous return cannot spawn or consume");
 ResetReward();const auto remote=reward;HookRewardLocalDiscardApply(manager.data(),reward.data());Require(spawnCalls==0&&cleanupCalls==1&&reward==remote,"unrequested native cleanup not suppressed or mutated");
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);const auto nativeInput=reward;HookRewardLocalDiscardApply(manager.data(),reward.data());Require(spawnCalls==0&&cleanupCalls==1&&!HasRecentLocalRewardDiscardRequest(Id),"authorized discard must not create a second synchronized world node");Require(reward==nativeInput,"native conversion keeps original visibility and payload intact");
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);Put64(reward,0x80,0x9999);const auto changedSource=reward;HookRewardLocalDiscardApply(manager.data(),reward.data());Require(spawnCalls==0&&reward==changedSource,"recycled handle source cannot consume old request");
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);selected=otherReward.data();Require(!OwnsBoundLocalDiscardRequest(manager.data(),reward.data(),Id),"new node address rejected");
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);g_reward_spawn_map_node=nullptr;const auto failed=reward;HookRewardLocalDiscardApply(manager.data(),reward.data());Require(reward==failed&&cleanupCalls==1,"failed replacement does not disable original flags");g_reward_spawn_map_node=&Spawn;
 ResetReward();RememberLocalRewardDiscardRequest(manager.data(),Id);destroyOnCleanup=true;HookRewardLocalDiscardApply(manager.data(),reward.data());Require(selected==nullptr&&spawnCalls==0&&cleanupCalls==1,"released selected node not dereferenced after cleanup");
 // Emulate only the observed native flag conversion, not a network session.
 // Both local requests and remote applications must receive identical input,
 // with no supplemental node and no suppression of the 0x0040 display bit.
 for(bool local:{false,true})for(uint16_t flags:{0u,0x40u,0x80u,0xc0u,0x100u,0x140u,0x180u,0x1c0u,0x40c0u,0xffffu})for(uint8_t entries:{0,1,8,9}){
  ResetReward();convertOnCleanup=true;reward[0x20]=entries;Put16(reward,0xca,flags);auto expected=reward;Put16(expected,0xca,static_cast<uint16_t>(flags&~0x0180));if(local)RememberLocalRewardDiscardRequest(manager.data(),Id);
  HookRewardLocalDiscardApply(manager.data(),reward.data());Require(spawnCalls==0&&cleanupCalls==1&&reward==expected&&!HasRecentLocalRewardDiscardRequest(Id),"local/remote native conversion is sole node and flag owner");
 }
 std::printf("REWARD_INTEROP_SELFTEST_PASS checks=%u production_hooks_and_installer=1 load_orders=2 slots=6 scoped_discard_async_recycle_failure=PASS native_flag_matrix=80 AL_return=PASS NOT_GAMEPLAY\n",checks);
 return 0;
}
