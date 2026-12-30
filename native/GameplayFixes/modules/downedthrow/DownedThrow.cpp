// 「救人好像好容易出处决动作？在身后救援队友的时候」: R1 behind a downed teammate played the backstab instead of the rescue hit.
//  - The downed clips carry SpEffect 102180 [Near Death], the only effect of the whole table with changeTeamType 77. To a player
//    team 77 is hostile, so the R1 backstab search (0x490a50) looks at a downed teammate like at any enemy.
//  - What keeps the teammate safe is "may not be thrown", PlayerIns vt+0x208 = 0x66D440: dead (0x427260), or the byte the downed HKS
//    states set every frame, act(103, 255). 0x427260 also answers "not dead" while an instant heal is waiting to be applied
//    (0x5090B0), so one heal on a downed teammate leaves only the per-frame byte.
// So the answer no longer hangs on those two: a hero who is down cannot be thrown. Everybody else gets the game's own answer.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MinHook.h"

namespace {
constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uintptr_t kNoThrowRva=0x66d440,kTeamRva=0x3d1b30;
constexpr uint8_t kNoThrowBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0xe8,0x52,0x6a,0xd6,0xff,0x84,0xc0,0x75,0x16,0xf3,0x0f,0x10,0x8b,0xe4,0x06,0x00,0x00};
constexpr uint8_t kTeamBytes[]={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x0f,0xb6,0x41,0x74,0x48,0x8b,0xf9,0x88,0x02};
constexpr uint8_t kDownedState=1,kDownedTeam=77;                // PlayerIns+0x710: 0 up, 1 down, 2 getting up

using NoThrowFn=uint8_t(__fastcall*)(void* player);
using TeamFn=uint8_t*(__fastcall*)(void* chr,uint8_t* out);     // the team in effect, SpEffects included
NoThrowFn original=nullptr;
TeamFn effectiveTeam=nullptr;
void NoteRefused(const uint8_t* player,uint8_t state,uint8_t team) noexcept;

uint8_t __fastcall NoThrow(void* player) {
    if(const uint8_t refused=original(player))return refused;
    const auto* p=static_cast<const uint8_t*>(player);
    const uint8_t state=p[0x710];uint8_t team=0;
    effectiveTeam(player,&team);
    if(state!=kDownedState&&team!=kDownedTeam)return 0;
    NoteRefused(p,state,team);
    return 1;
}

bool SitesMatch(const uint8_t* image) noexcept {
    return !std::memcmp(image+kNoThrowRva,kNoThrowBytes,sizeof kNoThrowBytes)&&!std::memcmp(image+kTeamRva,kTeamBytes,sizeof kTeamBytes);
}
bool Supported(const uint8_t* image) noexcept {
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    return nt->Signature==IMAGE_NT_SIGNATURE&&nt->FileHeader.TimeDateStamp==kTimestamp&&nt->OptionalHeader.SizeOfImage==kImageSize;
}
MH_STATUS Hook(uint8_t* image) noexcept {
    effectiveTeam=reinterpret_cast<TeamFn>(image+kTeamRva);
    auto status=MH_Initialize();
    if(status==MH_ERROR_ALREADY_INITIALIZED)status=MH_OK;
    if(status==MH_OK)status=MH_CreateHook(image+kNoThrowRva,reinterpret_cast<void*>(&NoThrow),reinterpret_cast<void**>(&original));
    if(status==MH_OK)status=MH_QueueEnableHook(image+kNoThrowRva);
    if(status==MH_OK)status=MH_ApplyQueued();
    return status;
}

#ifndef DOWNEDTHROW_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
// The game would have let this one through. hp<=0: a heal was waiting; hp>0: the copy never lost its HP. At most a line per 5 s.
void NoteRefused(const uint8_t* player,uint8_t state,uint8_t team) noexcept {
    static volatile LONG count=0;static volatile LONG64 last=0;
    const LONG n=InterlockedIncrement(&count);
    const LONG64 now=static_cast<LONG64>(GetTickCount64()),before=last;
    if((before&&now-before<5000)||InterlockedCompareExchange64(&last,now,before)!=before)return;
    int32_t hp=0;uint32_t handle=0;float gauge=0;uint8_t block=0;
    __try{
        const auto* stats=**reinterpret_cast<const uint8_t* const* const*>(player+0x1b8);
        const auto* flags=*reinterpret_cast<const uint8_t* const*>(*reinterpret_cast<const uint8_t* const*>(player+0x60)+0xc8);
        std::memcpy(&hp,stats+0x140,4);std::memcpy(&handle,player+8,4);std::memcpy(&gauge,player+0x714,4);block=flags[0x21];
    }__except(EXCEPTION_EXECUTE_HANDLER){}
    char line[160]{};
    sprintf_s(line,"DOWNED_THROW_REFUSED|count=%ld|handle=%08X|state=%u|team=%u|hp=%d|hks_block=%u|gauge=%.1f|level=%u",
        n,handle,state,team,hp,block,gauge,player[0x730]);
    ModuleLog(line);
}
// The other DLLs take the same mutex while they install; a cold start has been seen to hold it for over 3 s.
struct HookInstallLock {
    HANDLE held=nullptr;
    HookInstallLock() noexcept {
        wchar_t name[64]{};swprintf_s(name,L"Local\\EldenNR-HookInstall-%lu",GetCurrentProcessId());
        static HANDLE shared=CreateMutexW(nullptr,FALSE,name);
        const DWORD wait=shared?WaitForSingleObject(shared,20000):WAIT_FAILED;
        if(wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED)held=shared;
    }
    ~HookInstallLock(){if(held)ReleaseMutex(held);}
    HookInstallLock(const HookInstallLock&)=delete;HookInstallLock& operator=(const HookInstallLock&)=delete;
};
DWORD WINAPI Install(void*) {
    auto* const image=reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if(!Supported(image)){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    HookInstallLock lock;
    if(!lock.held){ModuleLog("HOOK_LOCK_FAILED");return 2;}
    if(!SitesMatch(image)){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    const auto status=Hook(image);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    ModuleLog("READY_DOWNED_NO_THROW|site=66D440|team=77|v=1");
    return 0;
}
#endif
}

#ifndef DOWNEDTHROW_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include "Tests.inc"
#endif
