// 「学者开大，游戏崩溃」: two crashes a minute apart, both DL_PANIC 0x14214E298 "given memory block seems to be improper or
// freed already", both from the same call chain. Static RE of nightreign.exe 9545e873 and the evidence from the two dumps:
//  - CS::CSJamaisVuManImpl (*0x143C137A0) keeps what the Duchess's Restage replays: per character, the last hits, effects,
//    positions and block moves. The map key is the character's P2P handle, chr+0x78/+0x7C.
//  - An entry appears with the first HP change, healing included. Scholar's ultimate heals everyone it links, so it makes one
//    for every player at once.
//  - The characters update in parallel, and the appends below take no lock: the game counts on one character per entry. Seamless
//    co-op players standing in the Roundtable share handles (dumps: 3 and 2 players on FFFFFFFF/6805), so their threads grow the
//    same vector together and free its old buffer twice.
// One lock around the five appends (both crashes were in the position one, the others are written the same way). They only copy
// a record into a vector, a handful of times per character and second.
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
using AppendFn=void*(__fastcall*)(void* entry,const void* record);
struct Site {uintptr_t rva;uint8_t bytes[24];};
// Hit (0x28 bytes, vector at entry+8), block move (0x20, +0xA8), position (0x30, +0x68), effect (0x78, +0x28), damage (0x70, +0x48).
constexpr Site kSites[]={
    {0x738620,{0x48,0x89,0x54,0x24,0x10,0x55,0x53,0x56,0x57,0x41,0x56,0x48,0x8b,0xec,0x48,0x83,0xec,0x50,0x48,0x8b,0xda,0x48,0x8b,0xf9}},
    {0x738ae0,{0x4c,0x8b,0xdc,0x49,0x89,0x5b,0x18,0x57,0x48,0x83,0xec,0x40,0x49,0x8d,0x43,0xd8,0x49,0x89,0x43,0x08,0x48,0x8d,0x1d,0x85}},
    {0x7389f0,{0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x55,0x48,0x8b,0xec,0x48,0x83,0xec,0x50,0x48,0x8d,0x45,0xd0,0x48,0x89}},
    {0x738ba0,{0x48,0x89,0x54,0x24,0x10,0x55,0x53,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x8d,0x6c,0x24,0xd1,0x48,0x81,0xec,0xa8,0x00,0x00}},
    {0x738750,{0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x55,0x57,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x8d,0x6c,0x24,0xc9,0x48}}};
constexpr int kSiteCount=static_cast<int>(sizeof kSites/sizeof *kSites);

AppendFn original[kSiteCount]{};
SRWLOCK appendLock=SRWLOCK_INIT;
void* volatile holder=nullptr;                                  // entry being appended to right now
volatile LONG clashes=0;                                        // a second thread arrived for that same entry: the crash, avoided
void NoteClash(LONG count,const void* entry) noexcept;

template<int I> void* __fastcall Append(void* entry,const void* record) {
    LONG clash=0;
    if(!TryAcquireSRWLockExclusive(&appendLock)){
        if(holder==entry)clash=InterlockedIncrement(&clashes);
        AcquireSRWLockExclusive(&appendLock);
    }
    void* result=nullptr;
    __try{holder=entry;result=original[I](entry,record);}
    __finally{holder=nullptr;ReleaseSRWLockExclusive(&appendLock);}
    if(clash)NoteClash(clash,entry);                             // the lock is free again, the log may take its time
    return result;
}
constexpr AppendFn kDetours[]={&Append<0>,&Append<1>,&Append<2>,&Append<3>,&Append<4>};
static_assert(sizeof kDetours/sizeof *kDetours==kSiteCount);

bool SitesMatch(const uint8_t* image) noexcept {
    for(const auto& s:kSites)if(std::memcmp(image+s.rva,s.bytes,sizeof s.bytes))return false;
    return true;
}
bool Supported(const uint8_t* image) noexcept {
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    return nt->Signature==IMAGE_NT_SIGNATURE&&nt->FileHeader.TimeDateStamp==kTimestamp&&nt->OptionalHeader.SizeOfImage==kImageSize;
}
// All five or none: a single unlocked append would still race with the others.
MH_STATUS HookAll(uint8_t* image) noexcept {
    auto status=MH_Initialize();
    if(status==MH_ERROR_ALREADY_INITIALIZED)status=MH_OK;
    for(int i=0;status==MH_OK&&i<kSiteCount;++i)
        status=MH_CreateHook(image+kSites[i].rva,reinterpret_cast<void*>(kDetours[i]),reinterpret_cast<void**>(&original[i]));
    for(int i=0;status==MH_OK&&i<kSiteCount;++i)status=MH_QueueEnableHook(image+kSites[i].rva);
    if(status==MH_OK)status=MH_ApplyQueued();
    return status;
}

#ifndef JAMAISVU_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
void NoteClash(LONG count,const void* entry) noexcept {
    if(count!=1&&count%500)return;
    uint32_t key[2]{};
    __try{std::memcpy(key,entry,sizeof key);}__except(EXCEPTION_EXECUTE_HANDLER){return;}
    char line[96]{};sprintf_s(line,"RESTAGE_APPEND_CLASH|count=%ld|handle=%08X:%08X",count,key[1],key[0]);ModuleLog(line);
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
    const auto status=HookAll(image);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    ModuleLog("READY_RESTAGE_APPEND_LOCK|hit=738620|block=738AE0|position=7389F0|effect=738BA0|damage=738750|v=1");
    return 0;
}
#endif
}

#ifndef JAMAISVU_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include "Tests.inc"
#endif
