// Candidate-local Bagcraft eligibility adaptation. No changes to HeroID or item data.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>
#include "../../../source/AsyncLog.h"

namespace {
using U8=std::uint8_t; using UP=std::uintptr_t;
enum class Kind {Actor,Rdx,Rbx,Rax,R14,Rsi};
struct Site {std::uint32_t rva;Kind kind;unsigned size;U8 expected[8];const char* purpose;};
#include "Sites.generated.h"
constexpr std::uint32_t kImageSize=0x07C5D600, kTimeStamp=0x69E0DC2A;
constexpr UP kWorldRva=0x03C0F0A8,kGameDataRva=0x03C078D0;
constexpr int kCard=8976120,kWitness=8976121;
constexpr std::uint64_t kArithmeticFlags=0x8D5;
UP gBase=0; HMODULE gModule=nullptr; volatile LONG gEverQualified=0,gPrimaryItemQualified=0;
#ifdef NATIVE_SELFTEST
UP gTestActor=0,gTestPrimary=0,gTestPGD=0;
#endif
void Trace(const char* message) {async_log::Log("NRSCHOLAR|selected14-fix01|%s",message);}
template<class T> bool Read(UP p,T& out) noexcept {
 if(p<0x10000 || p>0x00007FFFFFFFFFFFULL)return false;
 __try {out=*reinterpret_cast<const T*>(p);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
UP LocalPGD() noexcept {
#ifdef NATIVE_SELFTEST
 return gTestPGD;
#else
 UP man=0,pgd=0;if(Read(gBase+kGameDataRva,man)&&Read(man+8,pgd))return pgd;return 0;
#endif
}
UP LocalActor() noexcept {
#ifdef NATIVE_SELFTEST
 return gTestActor;
#else
 UP world=0,primary=0,over=0;
 if(!Read(gBase+kWorldRva,world))return 0;
 Read(world+0x174E8,primary);Read(world+0x174F0,over);
 return over>=0x10000 ? over : primary;
#endif
}
UP PrimaryActor() noexcept {
#ifdef NATIVE_SELFTEST
 return gTestPrimary ? gTestPrimary : gTestActor;
#else
 // The successful-use caller at 0x384B06 uses native 0x3D4180, which
 // accepts WorldChrMan+0x174E8 only; it does not select the override body.
 UP world=0,primary=0;
 if(Read(gBase+kWorldRva,world)&&Read(world+0x174E8,primary))return primary;
 return 0;
#endif
}
bool HasCard(UP actor) noexcept {
 // Exact layout/read-state mask independently read from native SpEffect lookup 0x508DF0.
 UP effects=0,node=0;if(!Read(actor+0x190,effects)||!Read(effects+8,node))return false;
 for(unsigned n=0;node&&n<4096;++n){
  int id=-1;std::uint32_t flags=~0u;UP next=0;
  if(!Read(node+8,id)||!Read(node+0x68,flags)||!Read(node+0x38,next))return false;
  if((id==kCard||id==kWitness)&&(flags&0x800C0003u)==0){
   if(InterlockedCompareExchange(&gEverQualified,1,0)==0)Trace("OWNED_EFFECT_SEEN|native_bagcraft_eligibility_enabled");
   return true;
  }
  if(next==node)return false;node=next;
 }
 return false;
}
bool HasLocalLearningCard() noexcept {
 const UP primary=PrimaryActor(),active=LocalActor();
 return (primary>=0x10000&&HasCard(primary)) ||
        (active>=0x10000&&active!=primary&&HasCard(active));
}
U8 __fastcall PgdHero(void* pointer) noexcept {
 U8 hero=0;const UP pgd=reinterpret_cast<UP>(pointer);
 if(!Read(pgd+0xC7,hero))return 0;
 if(hero==9)return hero;
 if(pgd==LocalPGD()&&HasLocalLearningCard())return 9;
 return hero;
}
U8 __fastcall ActorHero(void* pointer) noexcept {
 // The original virtual call is made, not replaced globally. This wrapper is used at 3 item-only callers.
 const UP actor=reinterpret_cast<UP>(pointer);UP vt=0,fn=0;
 if(!Read(actor,vt)||!Read(vt+0x178,fn)||fn<0x10000)return 0;
 const U8 hero=reinterpret_cast<U8(__fastcall*)(void*)>(fn)(pointer);
 if(hero==9)return hero;
 const UP primary=PrimaryActor(),active=LocalActor();
 if((actor==primary||actor==active)&&HasLocalLearningCard()){
  if(actor==primary&&actor!=active&&InterlockedCompareExchange(&gPrimaryItemQualified,1,0)==0)
   Trace("PRIMARY_ITEM_OWNER_QUALIFIED|native_primary_item_caller_and_active_card_body_reconciled|xp_values_native");
  return 9;
 }
 return hero;
}
void Put(std::vector<U8>& v,std::initializer_list<U8> b){v.insert(v.end(),b);}
void Qword(std::vector<U8>& v,UP x){const auto p=reinterpret_cast<const U8*>(&x);v.insert(v.end(),p,p+8);}
void AbsJump(std::vector<U8>& v,UP x){Put(v,{0xFF,0x25,0,0,0,0});Qword(v,x);}
void LoadArgument(std::vector<U8>& v,Kind k){
 switch(k){
  case Kind::Rdx:Put(v,{0x48,0x8B,0xCA});break;
  case Kind::Rbx:Put(v,{0x48,0x8B,0xCB});break;
  case Kind::Rax:Put(v,{0x48,0x8B,0xC8});break;
  case Kind::R14:Put(v,{0x49,0x8B,0xCE});break;
  case Kind::Rsi:Put(v,{0x48,0x8B,0xCE});break;
  default:break;
 }
}
std::vector<U8> Thunk(Kind kind,UP resume) {
 std::vector<U8> v;
 if(kind==Kind::Actor){AbsJump(v,reinterpret_cast<UP>(&ActorHero));return v;}
 // Preserve all volatile registers, XMM0..5 and original non-arithmetic flags at the interior CMP.
 // Preserve the original frame and align dynamically: inventory leaf callers may have RSP mod16=8.
 Put(v,{0x9C,0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53});
 Put(v,{0x55,0x48,0x8B,0xEC,0x48,0x83,0xE4,0xF0,0x48,0x81,0xEC,0x80,0,0,0});
 for(unsigned i=0;i<6;i++)Put(v,{0xF3,0x0F,0x7F,static_cast<U8>(0x44+i*8),0x24,static_cast<U8>(0x20+i*16)});
 LoadArgument(v,kind);Put(v,{0x48,0xB8});Qword(v,reinterpret_cast<UP>(&PgdHero));Put(v,{0xFF,0xD0});
 // Reproduce the native 8-bit CMP flags for the effective qualification result.
 Put(v,{0x3C,0x09,0x9C,0x58,0x25,0xD5,0x08,0,0});
 Put(v,{0x48,0x81,0x65,0x40,0x2A,0xF7,0xFF,0xFF});
 Put(v,{0x48,0x09,0x45,0x40});
 for(unsigned i=0;i<6;i++)Put(v,{0xF3,0x0F,0x6F,static_cast<U8>(0x44+i*8),0x24,static_cast<U8>(0x20+i*16)});
 Put(v,{0x48,0x8B,0xE5,0x5D,0x41,0x5B,0x41,0x5A,0x41,0x59,0x41,0x58,0x5A,0x59,0x58,0x9D});
 AbsJump(v,resume);return v;
}
bool Expected(UP base) noexcept {
 __try {
  const auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
  const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
  if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.TimeDateStamp!=kTimeStamp||nt->OptionalHeader.SizeOfImage!=kImageSize)return false;
  for(const auto& s:kSites)if(memcmp(reinterpret_cast<const void*>(base+s.rva),s.expected,s.size)!=0)return false;
  return true;
 } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void* AllocateNear(UP base) {
 const UP first=(base+kImageSize+0xFFFF)&~UP(0xFFFF);
 for(UP delta=0;delta<0x60000000;delta+=0x10000){
  void* p=VirtualAlloc(reinterpret_cast<void*>(first+delta),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
  if(p)return p;
 }
 return nullptr;
}
bool Apply(UP base) {
 if(!Expected(base))return false;
 auto slab=static_cast<U8*>(AllocateNear(base));if(!slab){Trace("FAIL|near_code_allocation");return false;}
 std::array<std::array<U8,8>,sizeof(kSites)/sizeof(Site)> patches{};
 unsigned index=0;
 for(const auto& s:kSites){
  U8* at=slab+index*512;const auto v=Thunk(s.kind,base+s.rva+s.size);
  if(v.size()>512){VirtualFree(slab,0,MEM_RELEASE);return false;}
  memcpy(at,v.data(),v.size());auto& p=patches[index];p.fill(0x90);
  p[0]=s.kind==Kind::Actor?0xE8:0xE9;
  const auto distance=reinterpret_cast<std::intptr_t>(at)-static_cast<std::intptr_t>(base+s.rva+5);
  if(distance<INT32_MIN||distance>INT32_MAX){VirtualFree(slab,0,MEM_RELEASE);return false;}
  const auto rel=static_cast<std::int32_t>(distance);memcpy(p.data()+1,&rel,4);++index;
 }
 DWORD old=0;if(!VirtualProtect(slab,0x10000,PAGE_EXECUTE_READ,&old)){VirtualFree(slab,0,MEM_RELEASE);return false;}
 FlushInstructionCache(GetCurrentProcess(),slab,0x10000);
 // One all-or-nothing precondition before touching the narrow instruction set.
 if(!Expected(base)){VirtualFree(slab,0,MEM_RELEASE);return false;}
 unsigned changed=0;
 for(const auto& s:kSites){
  auto target=reinterpret_cast<U8*>(base+s.rva);DWORD protection=0;
  if(!VirtualProtect(target,s.size,PAGE_EXECUTE_READWRITE,&protection))break;
  memcpy(target,patches[changed].data(),s.size);DWORD discard=0;VirtualProtect(target,s.size,protection,&discard);
  FlushInstructionCache(GetCurrentProcess(),target,s.size);++changed;
 }
 if(changed!=std::size(kSites)){
  for(unsigned i=0;i<changed;++i){const auto& s=kSites[i];DWORD p=0,q=0;
   if(VirtualProtect(reinterpret_cast<void*>(base+s.rva),s.size,PAGE_EXECUTE_READWRITE,&p)){
    memcpy(reinterpret_cast<void*>(base+s.rva),s.expected,s.size);VirtualProtect(reinterpret_cast<void*>(base+s.rva),s.size,p,&q);FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(base+s.rva),s.size);
   }
  }
  // Keep the slab mapped even on rollback so no transient return target becomes invalid.
  Trace("FAIL|eligibility_patch_rolled_back");return false;
 }
 HMODULE pinned=nullptr;GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&Apply),&pinned);
 Trace("INSTALLED|sites=12|actor_item_calls=3|inventory_and_ui_checks=9|hero_data_writes=0|xp_or_cap_value_writes=0");return true;
}
DWORD WINAPI Initialize(void*) {
 gBase=reinterpret_cast<UP>(GetModuleHandleW(nullptr));
 for(unsigned retry=0;retry<200;++retry){
  if(LocalActor()!=0){Trace("FAIL|late_load_with_active_player|no_patches_applied");return 0;}
  if(Expected(gBase)){if(!Apply(gBase))Trace("FAIL|installation");return 0;}
  Sleep(100);
 }
 Trace("FAIL|unsupported_executable_or_changed_native_site|no_patches_applied");return 0;
}
#ifdef NATIVE_SELFTEST
U8 __fastcall FakeHero(void* actor){return static_cast<U8*>(actor)[0xC7];}
using FixtureFn=std::uint64_t(__fastcall*)(void*);
struct Fixture {U8* mem;unsigned position;unsigned size;Kind kind;std::vector<U8> before;};
Fixture MakeFixture(Kind kind,bool leafAlignment) {
 auto p=static_cast<U8*>(VirtualAlloc(nullptr,0x2000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
 std::vector<U8> v;Put(v,{0x53,0x56,0x41,0x56,0x48,0x83,0xEC,static_cast<U8>(leafAlignment?0x28:0x20)}); // preserve RBX,RSI,R14 and align stack
 if(kind==Kind::Actor){Put(v,{0x48,0x8B,0x01});}
 else switch(kind){
  case Kind::Rdx:Put(v,{0x48,0x8B,0xD1});break;
  case Kind::Rbx:Put(v,{0x48,0x8B,0xD9});break;
  case Kind::Rax:Put(v,{0x48,0x8B,0xC1});break;
  case Kind::R14:Put(v,{0x4C,0x8B,0xF1});break;
  case Kind::Rsi:Put(v,{0x48,0x8B,0xF1});break;
  default:break;
 }
 const unsigned position=static_cast<unsigned>(v.size());
 if(kind==Kind::Actor){Put(v,{0xFF,0x90,0x78,0x01,0,0});}
 else {
  if(kind==Kind::R14)Put(v,{0x41});
  U8 mod=kind==Kind::Rdx?0xBA:kind==Kind::Rbx?0xBB:kind==Kind::Rax?0xB8:0xBE;
  Put(v,{0x80,mod,0xC7,0,0,0,9});
 }
 const unsigned size=static_cast<unsigned>(v.size())-position;
 if(kind==Kind::Actor)Put(v,{0x3C,9});
 Put(v,{0x9C,0x58,0x25,0xD5,0x08,0,0,0x48,0x83,0xC4,static_cast<U8>(leafAlignment?0x28:0x20),0x41,0x5E,0x5E,0x5B,0xC3});
 memcpy(p,v.data(),v.size());FlushInstructionCache(GetCurrentProcess(),p,v.size());
 return {p,position,size,kind,v};
}
void PatchFixture(const Fixture& f) {
 const auto t=Thunk(f.kind,reinterpret_cast<UP>(f.mem+f.position+f.size));memcpy(f.mem+0x800,t.data(),t.size());
 U8* s=f.mem+f.position;memset(s,0x90,f.size);s[0]=f.kind==Kind::Actor?0xE8:0xE9;
 const std::int32_t rel=0x800-static_cast<std::int32_t>(f.position+5);memcpy(s+1,&rel,4);FlushInstructionCache(GetCurrentProcess(),f.mem,0x2000);
}
int SelfTest() {
 std::array<U8,0x300> pgd{},remote{},actor{};std::array<UP,64> vt{};std::array<U8,0x80> root{},node{};
 vt[0x178/8]=reinterpret_cast<UP>(&FakeHero);*reinterpret_cast<UP*>(actor.data())=reinterpret_cast<UP>(vt.data());
 *reinterpret_cast<UP*>(actor.data()+0x190)=reinterpret_cast<UP>(root.data());*reinterpret_cast<UP*>(root.data()+8)=reinterpret_cast<UP>(node.data());
 *reinterpret_cast<int*>(node.data()+8)=kCard;gTestActor=reinterpret_cast<UP>(actor.data());gTestPGD=reinterpret_cast<UP>(pgd.data());
 unsigned checks=0;
 for(unsigned alignment=0;alignment<2;++alignment) for(Kind kind:{Kind::Rdx,Kind::Rbx,Kind::Rax,Kind::R14,Kind::Rsi,Kind::Actor}){
  if(alignment==1&&kind==Kind::Actor)continue; auto f=MakeFixture(kind,alignment!=0);auto fun=reinterpret_cast<FixtureFn>(f.mem);auto target=kind==Kind::Actor?actor.data():pgd.data();
  std::array<std::uint64_t,256> expected{};
  for(unsigned h=0;h<256;h++){target[0xC7]=static_cast<U8>(h);expected[h]=fun(target);}
  PatchFixture(f);
  for(unsigned h=0;h<256;h++){
   target[0xC7]=static_cast<U8>(h);*reinterpret_cast<int*>(node.data()+8)=-1;
   if(fun(target)!=expected[h]){printf("FAIL flags without card kind=%u hero=%u\n",unsigned(kind),h);return 1;}checks++;
   *reinterpret_cast<int*>(node.data()+8)=kCard;
   if(fun(target)!=expected[9]){printf("FAIL active card kind=%u hero=%u\n",unsigned(kind),h);return 2;}checks++;
   *reinterpret_cast<std::uint32_t*>(node.data()+0x68)=0x80000000u;
   if(fun(target)!=expected[h]){printf("FAIL expired card\n");return 3;}checks++;
   *reinterpret_cast<std::uint32_t*>(node.data()+0x68)=0;
  }
  if(kind!=Kind::Actor){remote[0xC7]=3;if(fun(remote.data())!=expected[3])return 4;checks++;}
  target[0xC7]=2;*reinterpret_cast<int*>(node.data()+8)=kWitness;if(fun(target)!=expected[9])return 5;checks++;
  *reinterpret_cast<int*>(node.data()+8)=-1;if(fun(target)!=expected[2])return 6;checks++;
  VirtualFree(f.mem,0,MEM_RELEASE);
 }
 // An owned effect on a different actor does not authorize the local inventory.
 actor[0xC7]=2;*reinterpret_cast<int*>(node.data()+8)=kCard;gTestActor=0;
 if(ActorHero(actor.data())!=2||PgdHero(pgd.data())!=pgd[0xC7])return 7;checks+=2;
 // Reproduce the exact selector disagreement: native item XP accepts the
 // primary actor while the owned card lives on the active override body.
 std::array<U8,0x300> primary{},other{};
 *reinterpret_cast<UP*>(primary.data())=reinterpret_cast<UP>(vt.data());
 *reinterpret_cast<UP*>(other.data())=reinterpret_cast<UP>(vt.data());
 primary[0xC7]=3;other[0xC7]=4;pgd[0xC7]=3;
 gTestPrimary=reinterpret_cast<UP>(primary.data());gTestActor=reinterpret_cast<UP>(actor.data());
 auto primaryFixture=MakeFixture(Kind::Actor,false);auto primaryCall=reinterpret_cast<FixtureFn>(primaryFixture.mem);
 primary[0xC7]=9;const auto scholarFlags=primaryCall(primary.data());primary[0xC7]=3;const auto nativeFlags=primaryCall(primary.data());PatchFixture(primaryFixture);
 if(primaryCall(primary.data())!=scholarFlags||ActorHero(actor.data())!=9||PgdHero(pgd.data())!=9||ActorHero(other.data())!=4)return 8;checks+=4;
 *reinterpret_cast<int*>(node.data()+8)=-1;
 if(primaryCall(primary.data())!=nativeFlags||ActorHero(actor.data())!=2||PgdHero(pgd.data())!=3)return 9;checks+=3;
 *reinterpret_cast<int*>(node.data()+8)=kWitness;
 if(primaryCall(primary.data())!=scholarFlags||PgdHero(pgd.data())!=9)return 10;checks+=2;
 *reinterpret_cast<std::uint32_t*>(node.data()+0x68)=0x80000000u;
 if(primaryCall(primary.data())!=nativeFlags||PgdHero(pgd.data())!=3)return 11;checks+=2;
 VirtualFree(primaryFixture.mem,0,MEM_RELEASE);
 printf("PRIMARY_OVERRIDE_ITEM_OWNER_SELFTEST_PASS card_witness_expired_removed_remote_native_flags=PASS checks=11\n");
 printf("STATIC_NATIVE_SELFTEST_PASS checks=%u kinds=6 stack_alignments=2 hero_values=256 unowned_native_card_expired_remote_marker_removal=PASS hero_writes=0\n",checks);
 return 0;
}
#endif
}
#ifdef NATIVE_SELFTEST
int main(){return SelfTest();}
#else
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID){
 if(reason==DLL_PROCESS_ATTACH){gModule=module;DisableThreadLibraryCalls(module);HANDLE thread=CreateThread(nullptr,0,Initialize,nullptr,0,nullptr);if(thread)CloseHandle(thread);else Trace("FAIL|initialization_thread");}
 return TRUE;
}
#endif
