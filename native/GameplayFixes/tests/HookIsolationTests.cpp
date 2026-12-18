#include "ModuleHost.h"
#include "HookOwnership.h"
#include <cstdio>
#include <cstdlib>
using Fn=int(__fastcall*)(int);
Fn originalA{},originalB{};
__declspec(noinline) int __fastcall TargetA(int x){volatile int value=x+11;return value;}
__declspec(noinline) int __fastcall TargetB(int x){volatile int value=x+29;return value;}
__declspec(noinline) int __fastcall DetourA(int x){return originalA(x)+100;}
__declspec(noinline) int __fastcall DetourB(int x){return originalB(x)+200;}
static unsigned checks{};
static void Check(bool value,const char* name){++checks;if(!value){std::fprintf(stderr,"HOOK_ISOLATION_FAIL %s\n",name);std::exit(1);}}
static int Call(Fn function){Fn volatile entry=function;return entry(3);}
int main(){
    using namespace gameplay_hooks;constexpr auto A=Ailment;constexpr auto B=Demon;
    void* a=reinterpret_cast<void*>(&TargetA);void* b=reinterpret_cast<void*>(&TargetB);
    Check(Initialize(ModuleCount)==MH_ERROR_NOT_INITIALIZED,"invalid owner rejected");
    Check(Initialize(A)==MH_OK&&Initialize(A)==MH_OK&&Initialize(B)==MH_OK,"module initialization idempotent");
    Check(InitializeCalls()==1,"one real global initialization");
    Check(Create(A,a,reinterpret_cast<void*>(&DetourA),reinterpret_cast<void**>(&originalA))==MH_OK,"create A");
    Check(Create(B,b,reinterpret_cast<void*>(&DetourB),reinterpret_cast<void**>(&originalB))==MH_OK,"create B");
    Check(Count(A)==1&&Count(B)==1,"distinct ownership records");
    Check(Create(B,a,reinterpret_cast<void*>(&DetourB),nullptr)==MH_ERROR_ALREADY_CREATED,"cannot claim another module's target");
    Check(Enable(A,b,true)==MH_ERROR_NOT_CREATED,"foreign enable rejected");
    Check(Remove(A,b)==MH_ERROR_NOT_CREATED,"foreign removal rejected");
    Check(Queue(A,b,true)==MH_ERROR_NOT_CREATED,"foreign queue rejected");
    Check(Enable(A,MH_ALL_HOOKS,true)==MH_OK,"enable all A");
    Check(Call(TargetA)==114&&Call(TargetB)==32,"A all does not enable B");
    Check(Enable(B,MH_ALL_HOOKS,true)==MH_OK,"enable all B");
    Check(Call(TargetA)==114&&Call(TargetB)==232,"both hooks active");
    Check(Enable(A,MH_ALL_HOOKS,false)==MH_OK,"disable all A");
    Check(Call(TargetA)==14&&Call(TargetB)==232,"disable A leaves B active");
    Check(Queue(A,MH_ALL_HOOKS,true)==MH_OK&&Queue(B,MH_ALL_HOOKS,false)==MH_OK,"separate queued states");
    Check(ApplyQueued(A)==MH_OK,"apply A queue");
    Check(Call(TargetA)==114&&Call(TargetB)==232,"applying A does not flush B queue");
    Check(ApplyQueued(B)==MH_OK&&Call(TargetB)==32,"B queue applies only when requested");
    Check(Enable(B,b,true)==MH_OK&&Call(TargetB)==232,"B reenabled");
    Check(Uninitialize(A)==MH_OK,"A cleanup");
    Check(Count(A)==0&&Count(B)==1&&Call(TargetA)==14&&Call(TargetB)==232,"A cleanup preserves B hook and trampoline");
    Check(Uninitialize(A)==MH_ERROR_NOT_INITIALIZED,"A already inactive");
    Check(Initialize(A)==MH_OK&&InitializeCalls()==1,"reusing A never reinitializes common MinHook");
    Check(Create(A,nullptr,reinterpret_cast<void*>(&DetourA),nullptr)==MH_ERROR_NOT_EXECUTABLE,"simulated A creation failure");
    Check(Uninitialize(A)==MH_OK&&Call(TargetB)==232,"failed A rollback leaves B running");
    Check(Initialize(A)==MH_OK,"A registered again");
    Check(Create(A,a,reinterpret_cast<void*>(&DetourA),reinterpret_cast<void**>(&originalA))==MH_OK,"A recreated");
    Check(Enable(A,MH_ALL_HOOKS,true)==MH_OK,"A enabled after recreation");
    Check(Remove(A,MH_ALL_HOOKS)==MH_OK,"remove all A");
    Check(Count(A)==0&&Count(B)==1&&Call(TargetA)==14&&Call(TargetB)==232,"remove all scoped to A");
    Check(CreateApi(A,L"NoSuchModule-GameplayFixes.dll","absent",nullptr,nullptr,nullptr)==MH_ERROR_MODULE_NOT_FOUND,"API lookup fail closed");
    Check(Uninitialize(A)==MH_OK&&Uninitialize(B)==MH_OK,"final owner cleanup");
    Check(Call(TargetA)==14&&Call(TargetB)==32&&InitializeCalls()==1,"native targets restored without global uninitialize");
    std::printf("HOOK_ISOLATION_PASS checks=%u real_minhook=1 global_init_calls=%u\n",checks,InitializeCalls());
}
