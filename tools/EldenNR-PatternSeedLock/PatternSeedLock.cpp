#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "MinHook.h"
#include "SeedLockCore.h"
#include "NativeIdentity.h"
#include "SeedSpec.generated.h"

namespace {
HMODULE self=nullptr;
HANDLE logFile=INVALID_HANDLE_VALUE;
ULONGLONG startTick=0;
std::uintptr_t image=0;
struct Reader {bool operator()(std::uintptr_t address,void* data,std::size_t size) const noexcept {SIZE_T actual=0;return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),data,size,&actual)!=FALSE && actual==size;}};
struct Observation {LONG64 sequence=0;std::int32_t original=-1,selected=-1;nrseed::Decision decision=nrseed::Decision::InvalidOriginal;std::uintptr_t manager=0;} observation;
SRWLOCK observationLock=SRWLOCK_INIT;
void log(const char* event,const char* extra="") noexcept {
    char text[1400]{};
    const int n=std::snprintf(text,sizeof text,"{\"schema\":\"EldenNR.PatternSeedLock.v1\",\"event\":\"%s\",\"pid\":%lu,\"ms\":%llu,\"target\":%d%s}\n",event,GetCurrentProcessId(),GetTickCount64()-startTick,seed_spec::pattern,extra);
    if(n<=0 || static_cast<std::size_t>(n)>=sizeof text)return;
    OutputDebugStringA(text);
    if(logFile!=INVALID_HANDLE_VALUE){DWORD written=0;(void)WriteFile(logFile,text,static_cast<DWORD>(n),&written,nullptr);(void)FlushFileBuffers(logFile);}
}
std::int32_t __fastcall choose(std::int32_t original) noexcept {
    Reader read;
    const auto choice=nrseed::choose(read,image,original,seed_spec::pattern,seed_spec::patternCount);
    AcquireSRWLockExclusive(&observationLock);
    observation.original=original;observation.selected=choice.selected;observation.decision=choice.decision;observation.manager=choice.manager;
    ++observation.sequence;
    ReleaseSRWLockExclusive(&observationLock);
    return choice.selected;
}
DWORD body() {
    startTick=GetTickCount64();
    auto path=nrseed::module_path(self);
    const auto slash=path.find_last_of(L"\\/");
    if(slash!=std::wstring::npos){path.resize(slash+1);path+=L"PatternSeedLock-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(startTick)+L".jsonl";logFile=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);}
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    image=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    Reader read;std::array<std::uint8_t,18> live{};
    if(!nrseed::file_sha256(nrseed::module_path(nullptr),seed_spec::gameSha256) || !read(image+nrseed::selectionRva,live.data(),live.size()) || live!=nrseed::selectionBytes){log("REJECTED",",\"reason\":\"IMAGE_GUARD\",\"selectionWrites\":0");return 0;}
    HMODULE core=nullptr;
    for(unsigned retry=0;retry<120 && !core;++retry){core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");if(!core)Sleep(500);}
    if(!core || !nrseed::file_sha256(nrseed::module_path(core),seed_spec::coreSha256)){log("REJECTED",",\"reason\":\"FORMAL_CORE_IDENTITY\",\"selectionWrites\":0");return 0;}
    const auto code=nrseed::relay(reinterpret_cast<std::uintptr_t>(&choose),image+nrseed::continuationRva,image+nrseed::boundsRva);
    void* relay=VirtualAlloc(nullptr,code.bytes.size(),MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if(!relay){log("REJECTED",",\"reason\":\"RELAY_ALLOCATION\"");return 0;}
    std::memcpy(relay,code.bytes.data(),code.bytes.size());DWORD old=0;
    if(!VirtualProtect(relay,code.bytes.size(),PAGE_EXECUTE_READ,&old) || !FlushInstructionCache(GetCurrentProcess(),relay,code.bytes.size())){log("REJECTED",",\"reason\":\"RELAY_PROTECTION\"");return 0;}
    HMODULE pinned=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&body),&pinned)){log("REJECTED",",\"reason\":\"MODULE_PIN\"");return 0;}
    void* trampoline=nullptr;const auto target=reinterpret_cast<void*>(image+nrseed::selectionRva);
    const auto init=MH_Initialize();
    if((init!=MH_OK && init!=MH_ERROR_ALREADY_INITIALIZED) || MH_CreateHook(target,relay,&trampoline)!=MH_OK || MH_EnableHook(target)!=MH_OK){log("REJECTED",",\"reason\":\"HOOK_INSTALL\"");return 0;}
    log("ARMED",",\"originalBossConfigurationUnchanged\":true,\"coreIdentity\":\"FORMAL_EXACT\",\"gameFunctionCalls\":0,\"flagWrites\":0");
    LONG64 previous=0;ULONGLONG heartbeat=GetTickCount64()+30000;
    for(;;) {
        AcquireSRWLockShared(&observationLock);
        const auto snapshot=observation;
        ReleaseSRWLockShared(&observationLock);
        if(snapshot.sequence && snapshot.sequence!=previous) {
            char fields[256]{};
            (void)std::snprintf(fields,sizeof fields,",\"original\":%d,\"selected\":%d,\"decision\":%d,\"sequence\":%lld",snapshot.original,snapshot.selected,static_cast<int>(snapshot.decision),snapshot.sequence);
            log(snapshot.decision==nrseed::Decision::Applied?"SEED_SELECTED":"SELECTION_SKIPPED",fields);previous=snapshot.sequence;
        }
        if(GetTickCount64()>=heartbeat){log("HEARTBEAT");heartbeat=GetTickCount64()+30000;}
        Sleep(100);
    }
}
DWORD WINAPI worker(void*) noexcept {try{return body();}catch(...){log("OBSERVER_EXCEPTION");return 0;}}
}
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){self=module;DisableThreadLibraryCalls(module);HANDLE thread=CreateThread(nullptr,0,worker,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
