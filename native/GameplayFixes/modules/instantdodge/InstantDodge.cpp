// Roll on press  . The game rolls when the dodge / dash button is let go, so every roll waits for
// the finger. Switched on, the press itself rolls. Off by default; NightreignDamageMeter keeps the setting and hands it over
// 「能不能做成通用功能，键盘的也能用」 — so it sits where the game decides, after keyboard, XInput and Steam Input have merged.

// Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in
//  - 0x1403B9C30(rcx=pad manipulator, xmm1=frame seconds) is the only code that requests ACTION_ARM_ROLLING (19) and
//    ACTION_ARM_BACKSTEP (18). Its only caller is the player's input update 0x1403B6FC0 (call at 0x1403B7C16).
//    +0x100 seconds held; +0x1AD armed by the press; +0x1AC armed by a press with the stick at rest; both cleared on release.
//    Released within 0.4 s with the stick out: roll. Released with the stick at rest: backstep. Held past 0.4 s: dash.
//  - +0x1A4 index into the last sticks, x at +0x104 and y at +0x154 (float each); at rest = both within the float at 0x3C0B9C4.
//  - *(*(*(manipulator+0xA8)+0x1B8)+0x80) = action request module, +0x10 this frame's action bits. 0x1403E9830 only sets a bit
//    there; 0x1403E9A30, later in the same update, turns it into the request c0000.hks sees.
//  - 0x1404554E0(*(*(chr+0x1B8)+0x78)) = HKS env 283 IsOnLadder. c0000.hks ExecLadderMove lets go of the ladder on a backstep
//    request that arrives with the button up, so a press made on a ladder stays the game's own.
// We call the original first and look at what it armed. Firing clears both flags, so the release does nothing more, while the
// hold keeps counting: holding on still turns into the dash.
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
constexpr size_t kChr=0xa8,kHeld=0x100,kStickX=0x104,kStickY=0x154,kStickIndex=0x1a4,kRestArmed=0x1ac,kArmed=0x1ad;
constexpr int kSticks=(kStickY-kStickX)/4;
constexpr int kBackstep=18,kRoll=19;
// The button often lands a frame or two before the stick: this long a press at rest may still become a roll.
constexpr float kStickGrace=0.05f;

struct Press {bool waiting=false;float waited=0.0f;};
bool AtRest(const uint8_t* pad,float limit) noexcept {
    int32_t i;std::memcpy(&i,pad+kStickIndex,4);
    if(i<0||i>=kSticks)return false;
    float x,y;std::memcpy(&x,pad+kStickX+i*4,4);std::memcpy(&y,pad+kStickY+i*4,4);
    return (x<0?-x:x)<=limit&&(y<0?-y:y)<=limit;
}
// After the game's own pass over this frame's input. Returns the action to request now, 0 for none.
template<class Ladder>
int Decide(uint8_t* pad,bool wasArmed,float seconds,float restLimit,Press& press,Ladder&& onLadder) {
    if(!pad[kArmed]){press={};return 0;}                       // let go (the game has dealt with it) or already fired
    if(!wasArmed){press={};press.waiting=!onLadder();}
    else if(press.waiting)press.waited+=seconds>0?seconds:0;
    if(!press.waiting)return 0;
    const bool rest=AtRest(pad,restLimit);
    if(rest&&press.waited<kStickGrace)return 0;
    pad[kRestArmed]=pad[kArmed]=0;press={};
    return rest?kBackstep:kRoll;
}

constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uintptr_t kEvasionRva=0x3b9c30,kCallRva=0x3b7c10,kTimerRva=0x3ba0d0,kRequestRva=0x3e9830,kModuleRva=0x3a3600,
    kLadderRva=0x4554e0,kLadderCallRva=0x3f8b72,kRestCompareRva=0x3ba02c,kRestLimitRva=0x3c0b9c4;
constexpr uint8_t kEvasionBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x70,0x18,0x55,0x57,0x41,0x54,0x41,0x56,0x41,0x57,
    0x48,0x8d,0x6c,0x24,0xa0,0x48,0x81,0xec,0x60};
// MOVSS XMM1,[R13+8]; CALL 0x3B9C30
constexpr uint8_t kCallBytes[]={0xf3,0x41,0x0f,0x10,0x4d,0x08,0xe8,0x15,0x20,0x00,0x00};
// MOVSS XMM0,[RBX+100]; MOVSS XMM1,[0.4]; COMISS XMM0,XMM1; JBE; OR dword [R14+11C],4
constexpr uint8_t kTimerBytes[]={0xf3,0x0f,0x10,0x83,0x00,0x01,0x00,0x00,0xf3,0x0f,0x10,0x0d,0xa0,0x04,0x5d,0x03,0x0f,0x2f,0xc1,0x76,
    0x3d,0x41,0x83,0x8e,0x1c,0x01,0x00,0x00};
// bit setter on [module+10]
constexpr uint8_t kRequestBytes[]={0x4c,0x8b,0xc9,0xb8,0x01,0x00,0x00,0x00,0x8b,0xca,0x48,0xd3,0xe0,0x49,0x8b,0x51,0x10,0x45,0x84,0xc0,
    0x74,0x08,0x48,0x0b,0xd0,0x49,0x89,0x51};
// MOV RAX,[RCX+A8]; MOV RAX,[RAX+1B8]; MOV RAX,[RAX+80]; RET
constexpr uint8_t kModuleBytes[]={0x48,0x8b,0x81,0xa8,0x00,0x00,0x00,0x48,0x8b,0x80,0xb8,0x01,0x00,0x00,0x48,0x8b,0x80,0x80,0x00,0x00,
    0x00,0xc3};
constexpr uint8_t kLadderBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x40,0x32,0xff,0xe8,0x2b,0x6c,0xfd,
    0xff,0x48,0x8b,0xc8,0x48,0x8b,0x10,0xff};
// env 283: MOV RAX,[RSI]; MOV RCX,[RAX+1B8]; MOV RCX,[RCX+78]; CALL 0x4554E0
constexpr uint8_t kLadderCallBytes[]={0x48,0x8b,0x06,0x48,0x8b,0x88,0xb8,0x01,0x00,0x00,0x48,0x8b,0x49,0x78,0xe8,0x5b,0xc9,0x05,0x00};
// MOVSS XMM0,[0x3C0B9C4]
constexpr uint8_t kRestCompareBytes[]={0xf3,0x0f,0x10,0x05,0x90,0x19,0x85,0x03};

struct Site {uintptr_t rva;const uint8_t* bytes;size_t size;};
constexpr Site kSites[]={{kEvasionRva,kEvasionBytes,sizeof kEvasionBytes},{kCallRva,kCallBytes,sizeof kCallBytes},
    {kTimerRva,kTimerBytes,sizeof kTimerBytes},{kRequestRva,kRequestBytes,sizeof kRequestBytes},{kModuleRva,kModuleBytes,sizeof kModuleBytes},
    {kLadderRva,kLadderBytes,sizeof kLadderBytes},{kLadderCallRva,kLadderCallBytes,sizeof kLadderCallBytes},
    {kRestCompareRva,kRestCompareBytes,sizeof kRestCompareBytes}};
// at(rva) -> readable bytes of the image (the live module, or the exe file in the self test).
template<class At> bool SitesMatch(At&& at) noexcept {
    for(const auto& s:kSites){const uint8_t* p=at(s.rva);if(!p||std::memcmp(p,s.bytes,s.size))return false;}
    return true;
}

#ifndef INSTANTDODGE_SELF_TEST
using EvasionFn=void(__fastcall*)(uint8_t*,float);
using RequestFn=void(__fastcall*)(void*,int,bool);
using LadderFn=bool(__fastcall*)(void*);
EvasionFn originalEvasion=nullptr;RequestFn request=nullptr;LadderFn onLadder=nullptr;
const float* restLimit=nullptr;
volatile LONG installed=0,enabled=0;
Press press;uint8_t* pressPad=nullptr;                          // the player's input update only
LONG rolls=0,backsteps=0,ladders=0,faultBudget=4;

void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
void NoteFired(int action) noexcept {
    LONG& n=action==kRoll?rolls:backsteps;
    if(++n!=1&&n%200)return;                                    // the first of each, then every 200th
    char line[112]{};sprintf_s(line,"INSTANT_DODGE_FIRED|rolls=%ld|backsteps=%ld|on_ladder=%ld",rolls,backsteps,ladders);ModuleLog(line);
}
void After(uint8_t* pad,bool wasArmed,float seconds) noexcept {
    __try{
        if(pad!=pressPad){pressPad=pad;press={};}
        auto* const chr=*reinterpret_cast<uint8_t**>(pad+kChr);
        auto* const modules=chr?*reinterpret_cast<uint8_t**>(chr+0x1b8):nullptr;
        if(!modules)return;
        const int action=Decide(pad,wasArmed,seconds,*restLimit,press,[&]{
            void* const ladder=*reinterpret_cast<void**>(modules+0x78);
            const bool on=ladder&&onLadder(ladder);if(on)++ladders;return on;});
        if(!action)return;
        request(*reinterpret_cast<void**>(modules+0x80),action,true);
        NoteFired(action);
    }__except(EXCEPTION_EXECUTE_HANDLER){
        InterlockedExchange(&enabled,0);if(faultBudget>0){--faultBudget;ModuleLog("FAULT_SWITCHED_OFF",GetExceptionCode());}
    }
}
void __fastcall Evasion(uint8_t* pad,float seconds) {
    const bool on=enabled!=0;
    const bool wasArmed=on&&pad[kArmed]!=0;
    originalEvasion(pad,seconds);
    if(on)After(pad,wasArmed,seconds);else pressPad=nullptr;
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
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    HookInstallLock lock;
    if(!lock.held){ModuleLog("HOOK_LOCK_FAILED");return 2;}
    if(!SitesMatch([&](uintptr_t rva){return image+rva;})){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    request=reinterpret_cast<RequestFn>(image+kRequestRva);onLadder=reinterpret_cast<LadderFn>(image+kLadderRva);
    restLimit=reinterpret_cast<const float*>(image+kRestLimitRva);
    auto status=MH_Initialize();
    if(status==MH_OK)status=MH_CreateHook(image+kEvasionRva,reinterpret_cast<void*>(&Evasion),reinterpret_cast<void**>(&originalEvasion));
    if(status==MH_OK)status=MH_EnableHook(image+kEvasionRva);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    InterlockedExchange(&installed,1);
    ModuleLog("READY_INSTANT_DODGE|evasion=3B9C30|v=1");
    return 0;
}
#endif
}

#ifndef INSTANTDODGE_SELF_TEST
// on: 1 / 0 switches, -1 only asks. Returns the switch, -1 while the hook isn't in place (the caller asks again later).
extern "C" __declspec(dllexport) int SetInstantDodge(int on) {
    if(!installed)return -1;
    if(on==0||on==1){
        if(InterlockedExchange(&enabled,on)!=on)ModuleLog(on?"INSTANT_DODGE_ON":"INSTANT_DODGE_OFF");
    }
    return enabled!=0;
}
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include "Tests.inc"
#endif
