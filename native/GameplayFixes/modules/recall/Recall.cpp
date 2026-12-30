#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include "RecallAbi.h"
#include "MinHook.h"
#include "../../source/AsyncFiles.h"

using DispatchFn=void(__fastcall*)(void*,int,void*);
using RequestFn=void(__fastcall*)(void*,int);
using LocalOwnerFn=bool(__fastcall*)(void*);
static DispatchFn original=nullptr;
static RequestFn request=nullptr;
static LocalOwnerFn localOwner=nullptr;
static uintptr_t gameBase=0;
static HMODULE selfModule=nullptr;
static SRWLOCK logLock=SRWLOCK_INIT;
static LONG requestCount=0;

static void Log(const char* message,int value=0) {
    char queued[160];
    if(sprintf_s(queued,"%llu %s %d\n",GetTickCount64(),message,value)>0 && async_files::Append(async_files::Recall,queued))return;
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(selfModule,path,MAX_PATH);
    wchar_t* slash=wcsrchr(path,L'\\');
    if(!slash)return;
    wcscpy_s(slash+1,MAX_PATH-(slash+1-path),L"NightreignRevenantRecall.log");
    AcquireSRWLockExclusive(&logLock);
    FILE* f=nullptr;
    if(_wfopen_s(&f,path,L"ab")==0 && f){fprintf(f,"%llu %s %d\n",GetTickCount64(),message,value);fclose(f);}
    ReleaseSRWLockExclusive(&logLock);
}

// Run only on the game's existing HKS action thread. No polling or actor registry.
static bool HandleRecall(void* context, unsigned mask=7) {
    __try {
        if(mask>7 || !context || !request || !localOwner)return false;
        auto* actor=*reinterpret_cast<uint8_t**>(context);
        if(!actor || !localOwner(actor))return false;
        auto* modules=*reinterpret_cast<uint8_t**>(actor+0x1b8);
        if(!modules)return false;
        auto* module=*reinterpret_cast<uint8_t**>(modules+0x160);
        if(!module || *reinterpret_cast<uintptr_t*>(module)!=gameBase+kNecroVtableRva)return false;
        if(*reinterpret_cast<void**>(module+8)!=actor || !*reinterpret_cast<void**>(module+0x10))return false;
        for(int slot=0;slot<3;++slot)if(mask & (1u<<slot))request(module,slot);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

static void __fastcall HookDispatch(void* context,int command,void* lua) {
    // Keep the v2 all-slot command compatible; v3 uses one private command per slot.
    const bool selective=command>=kRecallCommand+1 && command<=kRecallCommand+3;
    if(command!=kRecallCommand && !selective){original(context,command,lua);return;}
    const unsigned mask=selective ? 1u<<(command-kRecallCommand-1) : 7u;
    const bool ok=HandleRecall(context,mask);
    const LONG count=InterlockedIncrement(&requestCount);
    if(count<=48)Log(ok?"RECALL_REQUESTED_SLOT_MASK":"RECALL_REJECTED_CONTEXT",static_cast<int>(mask));
}

#ifndef RECALL_SELF_TEST
template<size_t N> static bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) {
    return memcmp(reinterpret_cast<void*>(gameBase+rva),bytes,N)==0;
}
static DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || nt->Signature!=IMAGE_NT_SIGNATURE ||
       nt->FileHeader.TimeDateStamp!=kTimestamp || nt->OptionalHeader.SizeOfImage!=kImageSize ||
       !Match(kDispatchRva,kDispatchBytes) || !Match(kRequestRva,kRequestBytes) ||
       !Match(kLocalOwnerRva,kLocalOwnerBytes)) {Log("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    request=reinterpret_cast<RequestFn>(gameBase+kRequestRva);
    localOwner=reinterpret_cast<LocalOwnerFn>(gameBase+kLocalOwnerRva);
    if(MH_Initialize()!=MH_OK){Log("HOOK_INIT_FAILED");return 2;}
    void* target=reinterpret_cast<void*>(gameBase+kDispatchRva);
    if(MH_CreateHook(target,reinterpret_cast<void*>(HookDispatch),reinterpret_cast<void**>(&original))!=MH_OK){Log("HOOK_CREATE_FAILED");return 3;}
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);Log("HOOK_ENABLE_FAILED");return 4;}
    Log("READY_NATIVE_RECALL_NO_PLAYER_ANIMATION",kRecallCommand);
    return 0;
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){selfModule=module;DisableThreadLibraryCalls(module);HANDLE t=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(t)CloseHandle(t);}
    return TRUE;
}
#else
static int checks=0, forwards=0;
static void* expectedActor=nullptr;
static bool LocalStub(void* actor){return actor==expectedActor;}
static void ForwardStub(void*,int,void*){++forwards;}
static void Check(bool condition){++checks;if(!condition){fprintf(stderr,"FAIL check %d\n",checks);ExitProcess(1);}}
int main(){
    // Execute the exact inspected native wrapper and leaf on synthetic objects.
    auto* code=static_cast<uint8_t*>(VirtualAlloc(nullptr,128,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(code!=nullptr);
    memcpy(code,kRequestBytes,sizeof(kRequestBytes));memcpy(code+32,kNativeRequestBytes,sizeof(kNativeRequestBytes));
    *reinterpret_cast<int32_t*>(code+9)=32-13; // Relocate only the wrapper's JNE destination.
    DWORD old=0;Check(VirtualProtect(code,128,PAGE_EXECUTE_READ,&old)!=0);FlushInstructionCache(GetCurrentProcess(),code,128);
    request=reinterpret_cast<RequestFn>(code);localOwner=LocalStub;original=ForwardStub;
    alignas(16) uint8_t actor[0x1c0]{},modules[0x168]{},module[0x20]{},state[0x180]{},expected[0x180]{};
    *reinterpret_cast<uint8_t**>(actor+0x1b8)=modules;
    *reinterpret_cast<uint8_t**>(modules+0x160)=module;
    *reinterpret_cast<uintptr_t*>(module)=kNecroVtableRva;
    *reinterpret_cast<void**>(module+8)=actor;*reinterpret_cast<void**>(module+0x10)=state;
    expectedActor=actor;void* context=actor;
    for(int status=-1;status<=22;++status)for(int flags=0;flags<=255;++flags){
        memset(state,0xa5,sizeof(state));
        for(int s=0;s<3;++s){state[s*0x60+0x18]=static_cast<uint8_t>(status);state[s*0x60+0x64]=static_cast<uint8_t>(flags);}
        memcpy(expected,state,sizeof(state));
        if(status==11)for(int s=0;s<3;++s)expected[s*0x60+0x64]|=1;
        Check(HandleRecall(&context));Check(memcmp(state,expected,sizeof(state))==0);
    }
    Check(!HandleRecall(nullptr));expectedActor=nullptr;Check(!HandleRecall(&context));expectedActor=actor;
    *reinterpret_cast<uintptr_t*>(module)=0;Check(!HandleRecall(&context));*reinterpret_cast<uintptr_t*>(module)=kNecroVtableRva;
    *reinterpret_cast<void**>(module+8)=nullptr;Check(!HandleRecall(&context));*reinterpret_cast<void**>(module+8)=actor;
    *reinterpret_cast<void**>(module+0x10)=nullptr;Check(!HandleRecall(&context));*reinterpret_cast<void**>(module+0x10)=state;
    for(unsigned mask=0;mask<8;++mask)for(int status : {10,11})for(int flags : {0,2,255}){
        memset(state,0xa5,sizeof(state));
        for(int s=0;s<3;++s){state[s*0x60+0x18]=static_cast<uint8_t>(status);state[s*0x60+0x64]=static_cast<uint8_t>(flags);}
        memcpy(expected,state,sizeof(state));
        if(status==11)for(int s=0;s<3;++s)if(mask&(1u<<s))expected[s*0x60+0x64]|=1;
        Check(HandleRecall(&context,mask));Check(memcmp(state,expected,sizeof(state))==0);
    }
    Check(!HandleRecall(&context,8));
    for(int slot=0;slot<3;++slot){
        memset(state,0,sizeof(state));for(int s=0;s<3;++s)state[s*0x60+0x18]=11;
        HookDispatch(&context,kRecallCommand+1+slot,nullptr);
        for(int s=0;s<3;++s)Check(state[s*0x60+0x64]==(s==slot?1:0));
    }
    for(int command : {2002,9000,2030,990190,990195})HookDispatch(&context,command,nullptr);
    Check(forwards==5);
    printf("PASS %d native fixture and dispatch checks; not gameplay acceptance\n",checks);
    VirtualFree(code,0,MEM_RELEASE);return 0;
}
#endif
