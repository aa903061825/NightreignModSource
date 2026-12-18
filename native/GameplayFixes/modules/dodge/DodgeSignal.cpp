// Perfect dodge -> one-shot SpEffect token on the local player, read by c0000.hks (黑刀的盟誓 gold card).
// HKS cannot see a hit that the dodge i-frames swallowed: the HP deduction is simply skipped (0x140426130) and no damage
// record is written. Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in

//  - Hit application 0x14043BE60, for every attack hit that passed collision: victim chr = owner(damage module r12);
//    unless ActionFlag +0x58 bit7, it calls the victim's virtual +0x200 (chr, &attackDescriptor) at 0x14043C4E3 and, when it
//    returns true, marks the hit "invincible" (hit+0x2B9 = 1) at 0x14043C4EE. Return address of that call: RVA 0x43C4EA.
//  - Player override of +0x200 = 0x14066D3E0: wrapper 0x1403D3DB0 (early gates) -> 0x1403DF380 (attack-aware predicate),
//    or float(chr+0x6E4) > 0 (the respawn / event invincibility timer).
//  - 0x1403DF380: F = *(u64*)(*(*(chr+0x1B8)+8)+0x58). True for F&1 (JumpTable 94 full invincibility), or, for an ordinary
//    attack (row[0x7E]>>7 == 0): chr+0x1F3&0x10, F&2 (JumpTable 8 dodge invincibility), or the state mask
//    (F bit4 / F bit59 / chr+0x1FB&4) matching the attack row's mask +0x18A.
// We hook 0x14066D3E0 and keep its result. A token is added only when it returned true at the hit application or one of the
// two hit gates below for the local player and the only reason is F&2: no early gate, F&1 / F&0x10 / F bit59 clear, chr+0x1F3&0x10 / chr+0x1FB&4 clear,
// ordinary attack row, timer chr+0x6E4 <= 0, and the newest TAE animation is a roll / backstep (a0xx_027000..027999; the
// other JumpTable 8 users are interactions, weapon arts, hero skills, getting up). At most one token per 0.1 s (the
// token only dedupes one attack's per-frame checks; c0000.hks owns the perfect-dodge window from the roll start and the 0.6 s
// lockout, so a dodge rejected there no longer blocks the next roll's).
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <intrin.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#ifndef DODGE_SELF_TEST
#include "MinHook.h"
#endif
#pragma intrinsic(_ReturnAddress)

namespace {
uintptr_t gameBase=0;
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
// Guard signatures (nightreign.exe sha256 9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a)
// player override of virtual +0x200: wrapper(chr,desc) || float(chr+0x6E4)>0
constexpr uintptr_t kPredRva=0x66d3e0;
constexpr uint8_t kPredBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0xe8,0xc2,0x69,0xd6,0xff,0x84,0xc0,0x75,0x16,0xf3,0x0f,0x10,0x8b,0xe4,0x06,
    0x00,0x00,0x0f,0x57,0xc0,0x0f,0x2f,0xc8,0x77,0x06,0x48,0x83,0xc4,0x20,0x5b,0xc3,0xb0,0x01,0x48,0x83,0xc4,0x20,0x5b,0xc3};
// hit application 0x14043BE60: victim chr = owner(r12); ActionFlag +0x58 bit7 shortcut; call [vt+0x200](chr,&desc); true -> hit+0x2B9=1
constexpr uintptr_t kSiteRva=0x43c4b2;
constexpr uint8_t kSiteBytes[]={0x49,0x8b,0xcc,0xe8,0x66,0xfc,0xfe,0xff,0x48,0x8b,0x88,0xb8,0x01,0x00,0x00,0x48,0x8b,0x41,0x08,0x0f,0xb6,0x48,0x58,0xc0,
    0xe9,0x07,0xf6,0xc1,0x01,0x75,0x1d,0x49,0x8b,0xcc,0xe8,0x47,0xfc,0xfe,0xff,0x4c,0x8b,0x00,0x48,0x8d,0x55,0xd0,0x48,0x8b,
    0xc8,0x41,0xff,0x90,0x00,0x02,0x00,0x00,0x84,0xc0,0x74,0x08,0x41,0xc6,0x86,0xb9,0x02,0x00,0x00,0x01};
constexpr uintptr_t kSiteReturnRva=0x43c4ea;   // after the 7-byte CALL [R8+0x200] at 0x14043C4E3
// The same predicate first decides whether an attack
// collision counts as a hit at all. Both gates build the attack descriptor with 0x140E6D630 ({atkId, version, table,
// AtkParam row at +0x10}, row null when there is no attack) and call [vt+0x200](chr,&desc); true -> the collision is dropped,
// so dodged attacks end here and never reach the hit application above.
//  gate 0x140436370 (callers 0x14043F1DE / F306 / F452, 0x14033C318): CALL [RAX+0x200] at 0x1404363EF, return RVA 0x4363F5
constexpr uintptr_t kGateRva=0x4363e4;
constexpr uint8_t kGateBytes[]={0x48,0x8b,0x03,0x48,0x8d,0x54,0x24,0x38,0x48,0x8b,0xcb,0xff,0x90,0x00,0x02,0x00,0x00,0x84,0xc0,0x0f,0x85,0x86,0x00,0x00,
    0x00};
constexpr uintptr_t kGateReturnRva=0x4363f5;
//  gate 0x140435EC0 (caller 0x14043F423): CALL [RAX+0x200] at 0x140436001, return RVA 0x436007
constexpr uintptr_t kGate2Rva=0x435ff6;
constexpr uint8_t kGate2Bytes[]={0x48,0x8b,0x06,0x48,0x8d,0x54,0x24,0x30,0x48,0x8b,0xce,0xff,0x90,0x00,0x02,0x00,0x00,0x84,0xc0,0x0f,0x85,0x84,0x01,0x00,
    0x00};
constexpr uintptr_t kGate2ReturnRva=0x436007;
enum Site : int {SiteHit=0,SiteGate,SiteGate2,SiteCount};
int SiteOf(uintptr_t ret) noexcept {
    return ret==kSiteReturnRva?SiteHit:ret==kGateReturnRva?SiteGate:ret==kGate2ReturnRva?SiteGate2:-1;
}
// : the hit-application site also asks about invincibility on status-only updates.
// A true result without an AtkParam row isn't evidence of an attack at any of the three sites.
bool HasAttackRow(const uint8_t* desc) noexcept {return desc&&*reinterpret_cast<const uint8_t* const*>(desc+0x10);}
// wrapper 0x1403D3DB0: early gates on *(chr+0x18) / chr+0x60 / chr+0x1F8, then tailcall 0x1403DF380(chr,desc,0)
constexpr uintptr_t kWrapRva=0x3d3db0;
constexpr uint8_t kWrapBytes[]={0x48,0x8b,0x41,0x18,0x4c,0x8b,0xc9,0x44,0x0f,0xb6,0x40,0x0a,0x41,0xf6,0xc0,0x01,0x75,0x49,0x80,0x78,0x08,0x04,0x75,0x43,
    0x41,0xf6,0xc0,0x02,0x74,0x11,0x48,0x8b,0x41,0x60,0x48,0x8b,0x88,0xc8,0x00,0x00,0x00,0xf6,0x41,0x24,0x01,0x74,0x2c,0x41,
    0xf6,0x81,0xf8,0x01,0x00,0x00,0x08,0x75,0x22,0x41,0xf6,0xc0,0x04,0x74,0x11,0x49,0x8b,0x41,0x60,0x48,0x8b,0x88,0xc8,0x00,
    0x00,0x00,0xf6,0x41,0x24,0x01,0x74,0x0b,0x45,0x33,0xc0,0x49,0x8b,0xc9,0xe9,0x75,0xb5,0x00,0x00,0xb0,0x01,0xc3};
// attack-aware predicate 0x1403DF380: F=*(ActionFlag+0x58); F&1; row[0x7E]>>7; chr+0x1F3&0x10; F&2 (JT8); mask; F>>59; chr+0x1FB&4
constexpr uintptr_t kAttackRva=0x3df380;
constexpr uint8_t kAttackBytes[]={0x40,0x55,0x56,0x41,0x56,0x48,0x83,0xec,0x30,0x48,0x8b,0x81,0xb8,0x01,0x00,0x00,0x48,0x8b,0xf1,0x45,0x0f,0xb6,0xf0,0x48,
    0x8b,0xea,0x48,0x8b,0x48,0x08,0xf6,0x41,0x58,0x01,0x0f,0x85,0xee,0x00,0x00,0x00,0x45,0x32,0xc0,0x48,0x85,0xd2,0x74,0x6a,
    0x48,0x8b,0x42,0x10,0x48,0x89,0x5c,0x24,0x58,0x48,0x89,0x7c,0x24,0x60,0x48,0x85,0xc0,0x74,0x0b,0x44,0x0f,0xb6,0x70,0x7e,
    0x41,0xc0,0xee,0x07,0xeb,0x03,0x45,0x32,0xf6,0x44,0x0f,0xb6,0x86,0xfb,0x01,0x00,0x00,0x48,0x8d,0x54,0x24,0x50,0x41,0xc0,
    0xe8,0x02,0x41,0x80,0xe0,0x01,0xe8,0xf5,0x87,0x00,0x00,0x48,0x8d,0x54,0x24,0x68,0x48,0x8b,0xcd,0x48,0x8b,0xf8,0xe8,0xe5,
    0xe1,0xa8,0x00,0x48,0x8d,0x4c,0x24,0x20,0x48,0x8b,0xd8,0xe8,0x68,0x3c,0x0f,0x00,0x8b,0x07,0x85,0x03,0x48,0x8b,0x7c,0x24,
    0x60,0x48,0x8b,0x5c,0x24,0x58,0x41,0x0f,0x95,0xc0,0x45,0x84,0xf6,0x74,0x2f,0x48,0x85,0xed,0x74,0x67,0x48,0x8b,0x45,0x10,
    0x48,0x85,0xc0,0x74,0x5e,0xf6,0x80,0x8a,0x01,0x00,0x00,0x10,0x74,0x55,0x48,0x8b,0x8e,0xb8,0x01,0x00,0x00,0x48,0x8b,0x51,
    0x08,0x48,0x8b,0x4a,0x58,0x48,0xc1,0xe9,0x3b,0xf6,0xc1,0x01,0xeb,0x32,0xf6,0x86,0xf3,0x01,0x00,0x00,0x10,0x75,0x3f,0x48,
    0x8b,0x86,0xb8,0x01,0x00,0x00,0x48,0x8b,0x48,0x08,0x48,0x8b,0x51,0x58,0x0f,0xb6,0xc2,0xd0,0xe8,0xa8,0x01,0x75,0x27,0x45,
    0x84,0xc0,0x75,0x22,0x48,0x85,0xed,0x75,0x12,0x48,0xc1,0xea,0x3b,0xf6,0xc2,0x01,0x75,0x14,0xf6,0x86,0xfb,0x01,0x00,0x00,
    0x04,0x75,0x0b,0x32,0xc0,0x48,0x83,0xc4,0x30,0x41,0x5e,0x5e,0x5d,0xc3,0xb0,0x01};
// state mask 0x1404D30C0: F bit4 -> 1, F bit59 -> 2
constexpr uintptr_t kMaskRva=0x4d30c0;
constexpr uint8_t kMaskBytes[]={0x4c,0x8b,0x4a,0x58,0x45,0x33,0xc0,0x41,0x0f,0xb6,0xc1,0x44,0x89,0x01,0xc0,0xe8,0x04,0xa8,0x01,0x74,0x09,0x41,0xb8,0x01,
    0x00,0x00,0x00,0x44,0x89,0x01,0x49,0xc1,0xe9,0x3b,0x41,0xf6,0xc1,0x01,0x74,0x06,0x41,0x8d,0x40,0x02,0x89,0x01,0x48,0x8b,
    0xc1,0xc3};
// damage module owner getter MOV RAX,[RCX+8]; RET (the victim the call site asks about)
constexpr uintptr_t kOwnerRva=0x42c120;
constexpr uint8_t kOwnerBytes[]={0x48,0x8b,0x41,0x08,0xc3};
// SpEffect add (chr,id,0x10): local "received" add, no network send (same as modules/parry)
constexpr uintptr_t kAddRva=0x3c8a40;
constexpr uint8_t kAddBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xec,0xe0,0x00,0x00,0x00};
// world global / local player (same proof as modules/parry: 0x3D4180 reads both)
constexpr uintptr_t kLocalOwnerRva=0x3d4180;
constexpr uint8_t kLocalOwnerBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00,0x75,0x03,0xb0,0x01,0xc3,
    0x32,0xc0,0xc3};
constexpr uintptr_t kWorldGlobalRva=0x3c0f0a8,kWorldLocalPlayer=0x174e8;
// player vtable 0x142C307F8: slot +0x200 holds the override (relocated pointer)
constexpr uintptr_t kPlayerVtableRva=0x2c307f8,kPredSlot=0x200;
// TimeAct module: one of the *(chr+0x1B8) module slots, identified by its vtable (Core SinnerInvasion.h AnimNewest)
constexpr uintptr_t kTimeActVtableRva=0x2c10678;
// SpEffectParam 8972181 (marker, 0.1 s, isDisableNetSync 1). HKS numbers are float32: exact below 2^24.
constexpr int32_t kToken=8972181;
constexpr uint32_t kAddSource=0x10;
constexpr ULONGLONG kCooldownMs=100;
static_assert(static_cast<int32_t>(static_cast<float>(kToken))==kToken,"HKS reads the token as float32");

enum Why : int {Dodge=0,EarlyGate,Full94,Unparriable,Other1F3,NoJT8,OtherMask,Timer6E4,NotRoll,NoTimeAct,WhyCount};
const char* const whyNames[WhyCount]={"dodge","early_gate","jt94","row7e","chr1f3","no_jt8","mask","timer6e4","not_roll","no_timeact"};

struct Probe {bool early;uint64_t flags;bool special;uint8_t c1f3,c1fb;float timer;int anim;};

// Pure decision on what the native predicate saw. Order follows 0x1403D3DB0 / 0x1403DF380.
Why Classify(const Probe& p) noexcept {
    if(p.early)return EarlyGate;
    if(p.flags&1)return Full94;
    if(p.special)return Unparriable;
    if(p.c1f3&0x10)return Other1F3;
    if(!(p.flags&2))return NoJT8;
    if((p.flags&0x10)||((p.flags>>59)&1)||(p.c1fb&4))return OtherMask;
    if(p.timer>0.0f)return Timer6E4;
    if(p.anim==-2)return NoTimeAct;
    const int a=p.anim%1000000;
    if(p.anim<0||a<27000||a>=28000)return NotRoll;
    return Dodge;
}

volatile LONG timeActSlot=-1;
uintptr_t TimeAct(const uint8_t* chr) noexcept {
    const auto* modules=*reinterpret_cast<const uint8_t* const*>(chr+0x1b8);
    if(!modules)return 0;
    const uintptr_t vt=gameBase+kTimeActVtableRva;
    LONG slot=timeActSlot;
    if(slot<0){
        for(LONG i=0;i<0x60;++i){
            const auto m=*reinterpret_cast<const uintptr_t*>(modules+i*8);
            if(m&&*reinterpret_cast<const uintptr_t*>(m)==vt){slot=i;break;}
        }
        if(slot<0)return 0;
        InterlockedExchange(&timeActSlot,slot);
    }
    const auto m=*reinterpret_cast<const uintptr_t*>(modules+slot*8);
    return m&&*reinterpret_cast<const uintptr_t*>(m)==vt?m:0;
}
// Newest queued TAE entry = group*1e6 + anim (-2: no TimeAct module found).
int AnimNewest(const uint8_t* chr) noexcept {
    const uintptr_t ta=TimeAct(chr);
    if(!ta)return -2;
    const uint32_t w=*reinterpret_cast<const uint32_t*>(ta+0xe8);
    if(w>=10)return -1;
    return *reinterpret_cast<const int32_t*>(ta+0x20+((w+9)%10)*0x14);
}
// Reads exactly what 0x1403D3DB0 / 0x1403DF380 read (the native already dereferenced the same pointers for this chr).
Probe Read(const uint8_t* chr,const uint8_t* desc) noexcept {
    Probe p{};
    const auto* x=*reinterpret_cast<const uint8_t* const*>(chr+0x18);
    const uint8_t b=x[0xa];
    auto gate=[&]()noexcept{
        const auto* m=*reinterpret_cast<const uint8_t* const*>(chr+0x60);
        const auto* s=*reinterpret_cast<const uint8_t* const*>(m+0xc8);
        return (s[0x24]&1)==0;
    };
    p.early=(b&1)||x[8]!=4||((b&2)&&gate())||(chr[0x1f8]&8)||((b&4)&&gate());
    const auto* modules=*reinterpret_cast<const uint8_t* const*>(chr+0x1b8);
    const auto* flags=*reinterpret_cast<const uint8_t* const*>(modules+8);
    p.flags=*reinterpret_cast<const uint64_t*>(flags+0x58);
    const auto* row=desc?*reinterpret_cast<const uint8_t* const*>(desc+0x10):nullptr;
    p.special=row&&(row[0x7e]>>7);
    p.c1f3=chr[0x1f3];p.c1fb=chr[0x1fb];
    p.timer=*reinterpret_cast<const float*>(chr+0x6e4);
    p.anim=p.early?-1:AnimNewest(chr);
    return p;
}

volatile LONG sitePlayer=0,siteTrue=0,tokens=0,cooled=0,faults=0,lastAnim=-1,lastRejectAnim=-1;
volatile LONG whyCount[WhyCount]{};
volatile LONG siteCount[SiteCount]{},noRow=0,otherTrue=0,otherRet=0;   // local-player true results per call site
ULONGLONG lastToken=0;
bool tokenSent=false;

// One verdict per local-player call at the hit-application site whose result was true. Returns true = add the token.
bool Decide(const uint8_t* chr,const uint8_t* desc,ULONGLONG now) noexcept {
    if(!HasAttackRow(desc)){InterlockedIncrement(&noRow);return false;}
    InterlockedIncrement(&siteTrue);
    const Probe p=Read(chr,desc);
    const Why why=Classify(p);
    InterlockedIncrement(&whyCount[why]);
    if(why!=Dodge){if(why==NotRoll)InterlockedExchange(&lastRejectAnim,p.anim);return false;}
    InterlockedExchange(&lastAnim,p.anim);
    if(tokenSent&&now-lastToken<kCooldownMs){InterlockedIncrement(&cooled);return false;}
    tokenSent=true;lastToken=now;
    return true;
}

#ifndef DODGE_SELF_TEST
using PredFn=bool(*)(void*,void*);
using AddFn=void(*)(void*,int32_t,uint32_t);
PredFn originalPred=nullptr;

void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
void* LocalPlayer() noexcept {
    const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobalRva);
    return world?*reinterpret_cast<void* const*>(world+kWorldLocalPlayer):nullptr;
}
// Every true result for the local player: known sites go to the verdict, any other caller is counted with its return RVA
// (diagnosis if dodges still go unseen).
void OnInvincible(void* chr,void* desc,uintptr_t ret) noexcept {
    __try{
        if(!chr||chr!=LocalPlayer())return;
        InterlockedIncrement(&sitePlayer);
        const int site=SiteOf(ret);
        if(site<0){InterlockedIncrement(&otherTrue);InterlockedExchange(&otherRet,static_cast<LONG>(ret));return;}
        InterlockedIncrement(&siteCount[site]);
        if(Decide(static_cast<const uint8_t*>(chr),static_cast<const uint8_t*>(desc),GetTickCount64())){
            reinterpret_cast<AddFn>(gameBase+kAddRva)(chr,kToken,kAddSource);
            InterlockedIncrement(&tokens);
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);}
}
__declspec(noinline) bool HookPred(void* chr,void* desc) {
    const bool r=originalPred(chr,desc);
    if(r)OnInvincible(chr,desc,reinterpret_cast<uintptr_t>(_ReturnAddress())-gameBase);
    return r;
}
DWORD WINAPI Control(void*) {
    LONG last=-1;
    for(;;){
        Sleep(2000);
        const LONG s=siteTrue,t=tokens,f=faults,p=sitePlayer;
        if(s+t+f+p==last)continue;
        last=s+t+f+p;
        char line[640]{};
        int n=sprintf_s(line,"DODGE|local_true=%ld|token=%ld|cooldown=%ld|faults=%ld|last_anim=%ld|last_reject_anim=%ld"
            "|player_true=%ld|hit=%ld|gate=%ld|gate2=%ld|no_row=%ld|other=%ld@%lX",
            static_cast<long>(s),static_cast<long>(t),static_cast<long>(cooled),static_cast<long>(f),static_cast<long>(lastAnim),static_cast<long>(lastRejectAnim),
            static_cast<long>(p),static_cast<long>(siteCount[SiteHit]),static_cast<long>(siteCount[SiteGate]),static_cast<long>(siteCount[SiteGate2]),
            static_cast<long>(noRow),static_cast<long>(otherTrue),static_cast<unsigned long>(otherRet));
        for(int i=0;i<WhyCount&&n>0&&n<static_cast<int>(sizeof(line))-40;++i)
            n+=sprintf_s(line+n,sizeof(line)-n,"|%s=%ld",whyNames[i],static_cast<long>(whyCount[i]));
        ModuleLog(line);
    }
}
// Same process-wide mutex the overlay DLLs take, so concurrent MinHook installs never race.
struct HookInstallLock {
    HANDLE held=nullptr;
    HookInstallLock() noexcept {
        wchar_t name[64]{};swprintf_s(name,L"Local\\EldenNR-HookInstall-%lu",GetCurrentProcessId());
        static HANDLE shared=CreateMutexW(nullptr,FALSE,name);
        const DWORD wait=shared?WaitForSingleObject(shared,3000):WAIT_FAILED;
        if(wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED)held=shared;
    }
    ~HookInstallLock(){if(held)ReleaseMutex(held);}
    HookInstallLock(const HookInstallLock&)=delete;HookInstallLock& operator=(const HookInstallLock&)=delete;
};
template<size_t N> bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<void*>(gameBase+rva),bytes,N)==0;
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kPredRva,kPredBytes)||!Match(kSiteRva,kSiteBytes)||!Match(kGateRva,kGateBytes)||!Match(kGate2Rva,kGate2Bytes)||
       !Match(kWrapRva,kWrapBytes)||!Match(kAttackRva,kAttackBytes)||
       !Match(kMaskRva,kMaskBytes)||!Match(kOwnerRva,kOwnerBytes)||!Match(kAddRva,kAddBytes)||!Match(kLocalOwnerRva,kLocalOwnerBytes)||
       *reinterpret_cast<const uintptr_t*>(gameBase+kPlayerVtableRva+kPredSlot)!=gameBase+kPredRva){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    void* pred=reinterpret_cast<void*>(gameBase+kPredRva);
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(MH_CreateHook(pred,reinterpret_cast<void*>(HookPred),reinterpret_cast<void**>(&originalPred))!=MH_OK){
            ModuleLog("HOOK_CREATE_FAILED");return 3;
        }
        if(MH_EnableHook(pred)!=MH_OK){MH_RemoveHook(pred);ModuleLog("HOOK_ENABLE_FAILED");return 4;}
    }
    ModuleLog("READY_DODGE_TOKEN|pred=66D3E0|site_return=43C4EA,4363F5,436007|anim=027000-027999|cooldown_ms=100|add=3C8A40|token=8972181|v=4");
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
#endif
}

#ifndef DODGE_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
// Self-test: fake chr / module / descriptor memory laid out at the offsets the native reads; every exclusion of the filter,
// the TimeAct lookup by vtable and ring index, and the 0.1 s dedupe.
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);ExitProcess(1);}}
struct Fake {
    alignas(16) uint8_t chr[0x800]{};alignas(16) uint8_t x[0x40]{};alignas(16) uint8_t m60[0x100]{};alignas(16) uint8_t s[0x40]{};
    alignas(16) uint8_t flags[0x80]{};alignas(16) uint8_t ta[0x100]{};alignas(16) uintptr_t modules[0x60]{};
    alignas(16) uint8_t row[0x200]{};alignas(16) uint8_t desc[0x20]{};uintptr_t taVt=0;
    Fake(int anim) {
        auto put=[](uint8_t* p,size_t o,const void* v,size_t n){memcpy(p+o,v,n);};
        const uint8_t* px=x;put(chr,0x18,&px,8);x[8]=4;x[0xa]=0;
        const uint8_t* pm=m60;put(chr,0x60,&pm,8);const uint8_t* ps=s;put(m60,0xc8,&ps,8);s[0x24]=1;
        const uintptr_t* pmod=modules;put(chr,0x1b8,&pmod,8);modules[1]=reinterpret_cast<uintptr_t>(flags);
        taVt=gameBase+kTimeActVtableRva;memcpy(ta,&taVt,8);modules[0x23]=reinterpret_cast<uintptr_t>(ta);
        const uint64_t f=2;put(flags,0x58,&f,8);
        const uint32_t w=4;put(ta,0xe8,&w,4);put(ta,0x20+3*0x14,&anim,4);   // newest = (w+9)%10 = 3
        const uint8_t* pr=row;put(desc,0x10,&pr,8);
    }
    void F(uint64_t f){memcpy(flags+0x58,&f,8);}
    Why W(){return Classify(Read(chr,desc));}
};
void Run() {
    gameBase=0x140000000;
    {Fake f(27000);Check(f.W()==Dodge,"roll with JT8 = dodge");Check(timeActSlot==0x23,"TimeAct slot found by vtable");}
    {Fake f(1027010);Check(f.W()==Dodge,"group offset kept: 1027010 is a roll");}
    {Fake f(27999);Check(f.W()==Dodge,"027999 inside");}
    {Fake f(28000);Check(f.W()==NotRoll,"028000 outside");}
    {Fake f(26999);Check(f.W()==NotRoll,"026999 outside");}
    {Fake f(60000);Check(f.W()==NotRoll,"interaction JT8 rejected");}
    {Fake f(3000);Check(f.W()==NotRoll,"getting up / knockdown rejected");}
    {Fake f(400100);Check(f.W()==NotRoll,"being thrown rejected");}
    {Fake f(27000);f.F(0);Check(f.W()==NoJT8,"true for another reason without JT8");}
    {Fake f(27000);f.F(3);Check(f.W()==Full94,"JT94 full invincibility rejected");}
    {Fake f(27000);f.F(2|0x10);Check(f.W()==OtherMask,"state bit4 rejected");}
    {Fake f(27000);f.F(2|(1ull<<59));Check(f.W()==OtherMask,"JT146 bit59 rejected");}
    {Fake f(27000);f.chr[0x1fb]=4;Check(f.W()==OtherMask,"chr+0x1FB&4 rejected");}
    {Fake f(27000);f.chr[0x1f3]=0x10;Check(f.W()==Other1F3,"chr+0x1F3&0x10 rejected");}
    {Fake f(27000);const float t=1.5f;memcpy(f.chr+0x6e4,&t,4);Check(f.W()==Timer6E4,"respawn timer rejected");}
    {Fake f(27000);f.row[0x7e]=0x80;Check(f.W()==Unparriable,"special attack row rejected");}
    {Fake f(27000);f.x[8]=3;Check(f.W()==EarlyGate,"chr state != 4 rejected");}
    {Fake f(27000);f.x[0xa]=1;Check(f.W()==EarlyGate,"chr flag bit0 rejected");}
    {Fake f(27000);f.x[0xa]=2;f.s[0x24]=0;Check(f.W()==EarlyGate,"chr flag bit1 without module bit rejected");}
    {Fake f(27000);f.x[0xa]=2;Check(f.W()==Dodge,"chr flag bit1 with module bit passes the gate");}
    {Fake f(27000);f.x[0xa]=4;f.s[0x24]=0;Check(f.W()==EarlyGate,"chr flag bit2 without module bit rejected");}
    {Fake f(27000);f.chr[0x1f8]=8;Check(f.W()==EarlyGate,"chr+0x1F8&8 rejected");}
    {Fake f(27000);const uint32_t w=10;memcpy(f.ta+0xe8,&w,4);Check(f.W()==NotRoll,"ring index out of range");}
    {Fake f(27000);f.desc[0x10]=0;memset(f.desc+0x10,0,8);Check(f.W()==Dodge,"raw flags alone do not distinguish a status tick");
     Check(!Decide(f.chr,f.desc,9700)&&!Decide(f.chr,nullptr,9800)&&!tokenSent&&noRow==2,"no hit token or cooldown on rowless updates");}
    {Fake f(27000);const uintptr_t bad=1;memcpy(f.ta,&bad,8);Check(f.W()==NoTimeAct,"TimeAct vtable changed");}
    {   // dedupe: 0.1 s between tokens, rejected verdicts never start it
        Fake f(27000);tokenSent=false;
        Check(Decide(f.chr,f.desc,10000),"first token");
        Check(!Decide(f.chr,f.desc,10099),"inside 0.1 s");
        Check(Decide(f.chr,f.desc,10100),"after 0.1 s");
        f.F(0);Check(!Decide(f.chr,f.desc,10150),"no JT8 no token");
        f.F(2);Check(!Decide(f.chr,f.desc,10199),"dedupe counts from the last token");
        Check(Decide(f.chr,f.desc,10200),"rejected verdict did not restart the dedupe");
        Check(cooled==2&&whyCount[NoJT8]>=1,"counters");
    }
    Check(sizeof(kSiteBytes)==0x44&&kSiteBytes[0x31]==0x41&&kSiteBytes[0x32]==0xff&&kSiteBytes[0x33]==0x90&&kSiteReturnRva==kSiteRva+0x38,"call site return = after CALL [R8+0x200]");
    // gates: CALL [RAX+0x200] (FF 90 00 02 00 00) at +0x0B, return = +0x11, followed by TEST AL,AL
    Check(memcmp(kGateBytes+0x0b,"\xff\x90\x00\x02\x00\x00\x84\xc0",8)==0,"gate: call [rax+0x200]; test al,al");
    Check(memcmp(kGate2Bytes+0x0b,"\xff\x90\x00\x02\x00\x00\x84\xc0",8)==0,"gate2: call [rax+0x200]; test al,al");
    Check(kGateReturnRva==kGateRva+0x11&&kGate2ReturnRva==kGate2Rva+0x11,"gate return = after the 6-byte call");
    Check(SiteOf(kSiteReturnRva)==SiteHit&&SiteOf(kGateReturnRva)==SiteGate&&SiteOf(kGate2ReturnRva)==SiteGate2&&SiteOf(0x438699)==-1&&SiteOf(0)==-1,
          "site map: three accepted returns, the desc-less callers (0x438699 / 0x44252B / 0x449950) are not");
    {Fake f(27000);Check(HasAttackRow(f.desc),"gate desc with an AtkParam row");memset(f.desc+0x10,0,8);Check(!HasAttackRow(f.desc),"gate desc without a row");
     Check(!HasAttackRow(nullptr),"no desc");}
    Check(kPredBytes[9]==0xe8&&static_cast<int32_t>(kPredBytes[10]|kPredBytes[11]<<8|kPredBytes[12]<<16|kPredBytes[13]<<24)==static_cast<int32_t>(kWrapRva-(kPredRva+14)),"override calls the wrapper");
    Check(kWrapBytes[0x56]==0xe9&&static_cast<int32_t>(kWrapBytes[0x57]|kWrapBytes[0x58]<<8|kWrapBytes[0x59]<<16|kWrapBytes[0x5a]<<24)==static_cast<int32_t>(kAttackRva-(kWrapRva+0x5b)),"wrapper tailcalls the predicate");
}
}
int main() {Run();std::printf("DODGE_SELF_TEST_PASS checks=%d\n",checks);return 0;}
#endif
