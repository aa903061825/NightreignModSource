// Scholar's ultimate links characters; a hit or a heal on one of them is shared with the rest, scaled by how many Scholars link
// both: PlayerCommonParam has a rate for 1, 2 and 3. A larger count matches no case and keeps the default, +1.0. Two of the
// table's rates are negative, so with a fourth Scholar their meaning flips:
//  - allies take a linked enemy's damage as healing (-0.3/-0.4/-0.5): they lose the full damage of every hit instead;
//  - enemies take an ally's healing as damage (-0.2/-0.25/-0.3): they are healed in full instead.
// Both `cmp edi,1; jne default` (edi = count-2) become `jl`, so the third rate also covers four and more.
// Left alone: a linked enemy's share of damage (0x44C50D) and a downed ally's share of the revive (0x44C65F) also jump to 1.0,
// in the players' favour; an ally's share of healing (0x44D441) is 1.0 for three anyway.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace {
constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uint8_t kJne=0x75,kJl=0x7c;
// From `test edi,edi` to the movss that loads the third rate; kJumpAt is the jne inside.
constexpr size_t kJumpAt=17;
struct Site {uintptr_t rva;uint8_t bytes[27];};
constexpr Site kSites[]={
    {0x44c542,{0x85,0xff,0x74,0x2d,0x83,0xef,0x01,0x74,0x1e,0x83,0xef,0x01,0x74,0x0f,0x83,0xff,0x01,0x75,0x22,0xf3,0x0f,0x10,0x81,0xc4,0x01,0x00,0x00}},
    {0x44d3eb,{0x85,0xff,0x74,0x72,0x83,0xef,0x01,0x74,0x1e,0x83,0xef,0x01,0x74,0x0f,0x83,0xff,0x01,0x75,0x66,0xf3,0x0f,0x10,0x81,0x84,0x02,0x00,0x00}}};
static_assert(kSites[0].bytes[kJumpAt]==kJne&&kSites[1].bytes[kJumpAt]==kJne);

bool Supported(const uint8_t* image) noexcept {
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    return nt->Signature==IMAGE_NT_SIGNATURE&&nt->FileHeader.TimeDateStamp==kTimestamp&&nt->OptionalHeader.SizeOfImage==kImageSize;
}
bool SitesMatch(const uint8_t* image) noexcept {
    for(const auto& s:kSites)if(std::memcmp(image+s.rva,s.bytes,sizeof s.bytes))return false;
    return true;
}
bool WriteJump(uint8_t* at,uint8_t opcode) noexcept {
    DWORD old=0;
    if(!VirtualProtect(at,1,PAGE_EXECUTE_READWRITE,&old))return false;
    *reinterpret_cast<volatile uint8_t*>(at)=opcode;             // one byte: a running thread sees the old jump or the new one
    FlushInstructionCache(GetCurrentProcess(),at,1);
    DWORD ignored=0;VirtualProtect(at,1,old,&ignored);
    return true;
}
bool PatchAll(uint8_t* image) noexcept {
    for(const auto& s:kSites)if(!WriteJump(image+s.rva+kJumpAt,kJl)){
        for(const auto& undo:kSites)(void)WriteJump(image+undo.rva+kJumpAt,kJne);
        return false;
    }
    return true;
}

#ifndef SCHOLARLINK_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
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
    if(!PatchAll(image)){ModuleLog("PATCH_FAILED",GetLastError());return 3;}
    ModuleLog("READY_SCHOLAR_LINK_RATE|ally_damage=44C553|enemy_heal=44D3FC|v=1");
    return 0;
}
#endif
}

#ifndef SCHOLARLINK_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include "Tests.inc"
#endif
