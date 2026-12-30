// Parry success -> one-shot SpEffect token on the local player, read by c0000.hks (豪的黑夜 on the gold 追踪者的小盾).
// HKS has no way to see a parry success: env 216/217/230/239/242 return 0 and the parrier's received-damage record
// (env 202/256) is not written. The native success notify
// 0x140436FB0 (called from the parry collision 0x14043ED80 after the victim's JT5 / angle checks) checks the parrier's own
// JT18 window, sets ActionFlag +0x25C bit0 and returns 1. After it returns 1 we add the token to the parrier when the
// parrier is the local player; c0000.hks FourHeroesTrackerShieldNightParry clears it on the next frame it sees it.

// : the red relic
// 「安定的遗志」(EquipParamAntique 2071) carries 7037800 「减伤率降低时，偶尔会让敌人攻击失效」 (stateInfo 2130). Its check
// 0x140504520 (SpEffect manager = [chr+0x190]: some row has stateInfo 2130 and some live row raises a damage-cut rate above
// the threshold) has two callers: the hit 0x14043D260 at 0x14043D579 (then rolls PlayerCommonParam +0x2DC, marks the hit void
// hit+0x2C3|=2 and adds +0x2E0 = 7037805, the red flash, effectEndurance 0) and the per-frame player update 0x1403E2580 at
// 0x1403E2B87 (adds +0x2E4 = 7037806, the 0.1 s "active" icon, every frame while the condition holds). A voided hit lands no
// damage, so the Valkyrie skill counter window 718050 (c0000.hks ExecDamage: counter on HasReceivedAnyDamage) never fires and
// the skill whiffs. The HKS fallback keyed on 7037806 / 7037805, but 7037806 is the standing icon (present before the
// window, so it never counted) and 7037805 is instant. While the actor's manager holds 718050 the check answers "no chance":
// the hit lands at the window's 99.9 % cut and the HKS counter runs as for any other hit. Outside the window, and for every
// actor without 718050, the native answer is returned unchanged.
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <intrin.h>
#ifndef PARRY_SELF_TEST
#include "MinHook.h"
#else
#include <initializer_list>
#include <vector>
#endif

namespace {
uintptr_t gameBase=0;
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
// NotifyParrySuccess(DamageModule*): PUSH RBX; SUB RSP,0x20; MOV RBX,RCX; CALL owner; ... TEST AL,1; JZ fail;
// OR dword [R8+0x25C],1 (the whole function body up to the flag write; returns AL).
constexpr uintptr_t kNotifyRva=0x436fb0;
constexpr uint8_t kNotifyBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0xe8,0x62,0x51,0xff,0xff,0x48,0x8b,0x90,0xb8,0x01,0x00,0x00,
    0x4c,0x8b,0x42,0x08,0x41,0x0f,0xb6,0x40,0x58,0xc0,0xe8,0x06,0xa8,0x01,0x74,0x2c,0x41,0x83,0x88,0x5c,0x02,0x00,0x00,0x01};
// The owner getter it calls: MOV RAX,[RCX+8]; RET -> parrier ChrIns = [damageModule+8].
constexpr uintptr_t kOwnerRva=0x42c120;
constexpr uint8_t kOwnerBytes[]={0x48,0x8b,0x41,0x08,0xc3};
// SpEffect add (chr,id,0x10), the call Abyss already makes at the opening carry (abyss dll_main kRvaAddEffect).
constexpr uintptr_t kAddRva=0x3c8a40;
constexpr uint8_t kAddBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xec,0xe0,0x00,0x00,0x00};
// World global / local player (same proof as homing/MultiShot.h: 0x3D4180 reads both).
constexpr uintptr_t kLocalOwnerRva=0x3d4180;
constexpr uint8_t kLocalOwnerBytes[]={0x48,0x8b,0x05,0x21,0xaf,0x83,0x03,0x48,0x85,0xc0,0x74,0x0c,0x48,0x39,0x88,0xe8,0x74,0x01,0x00,0x75,0x03,0xb0,0x01,0xc3,0x32,0xc0,0xc3};
constexpr uintptr_t kWorldGlobalRva=0x3c0f0a8,kWorldLocalPlayer=0x174e8;
// SpEffectParam 76140032 (marker, 0.5 s, isDisableNetSync 1). Multiple of 8: HKS numbers are float32.
constexpr int32_t kToken=76140032;
constexpr uint32_t kAddSource=0x10;
static_assert(static_cast<int32_t>(static_cast<float>(kToken))==kToken,"HKS reads the token as float32");

// red-relic nullify check (bool, SpEffect manager in RCX): SUB RSP,0x38; TEST byte [RCX+0x28],0xF0; JZ no;
// MOV [RSP+0x30],RBX; MOV RBX,[RCX+8] (the row list). MinHook relocates the first two instructions (8 bytes, no RIP use).
constexpr uintptr_t kNullifyRva=0x504520;
constexpr uint8_t kNullifyBytes[]={0x48,0x83,0xec,0x38,0xf6,0x41,0x28,0xf0,0x0f,0x84,0x0f,0x01,0x00,0x00,0x48,0x89,0x5c,0x24,0x30,0x48,0x8b,0x59,0x08};
// Manager has row id (manager, id): walks [manager+8], id at entry+8, next at entry+0x38; returns AL. The whole function
// (the lookup Core's Valkyrie shield keep uses, SelectionAbi hasEffectRva).
constexpr uintptr_t kHasRva=0x509150;
constexpr uint8_t kHasBytes[]={0x48,0x8b,0x49,0x08,0x48,0x85,0xc9,0x74,0x15,0x0f,0x1f,0x80,0x00,0x00,0x00,0x00,0x39,0x51,0x08,0x74,0x0c,
    0x48,0x8b,0x49,0x38,0x48,0x85,0xc9,0x75,0xf2,0x32,0xc0,0xc3,0xb0,0x01,0xc3};
// Valkyrie skill counter window (a375 571025, 0-0.333 s; c0000.hks ExecDamage counter).
constexpr int32_t kValkyrieWindow=718050;

// Both collision paths pass (parrier DamageModule, parried ChrIns, hit).
// The original ignores RDX/R8, so capture them at the existing detour, before the call.
using NotifyFn=bool(*)(void*,void*,void*);
using AddFn=void(*)(void*,int32_t,uint32_t);
using NullifyFn=bool(*)(void*);
using HasFn=bool(*)(void*,int32_t);
NotifyFn originalNotify=nullptr;
NullifyFn originalNullify=nullptr;
HasFn managerHas=nullptr;
volatile LONG successes=0,localHits=0,faults=0,nullifyKept=0;

// Optional detail only. A mismatch must never suppress the token or the original count.
constexpr uintptr_t kReverse=0x43f215,kDirect=0x43f4cb;
constexpr uint8_t kReverseBytes[]={ // victim check on R14's module; RDX=R14 for Notify
    0x48,0x8b,0xd6,0xff,0x50,0x58,0x84,0xc0,0x74,0x66,0x48,0x8b,0x86,0xb8,0x01,0x00,0x00,
    0x4c,0x8d,0x85,0xf0,0x00,0x00,0x00,0x49,0x8b,0xd6,0x48,0x8b,0x88,0x98,0x00,0x00,0x00,0xe8,0x74,0x7d,0xff,0xff};
constexpr uint8_t kDirectBytes[]={ // victim check on RSI's module; RDX=RSI for Notify
    0x49,0x8b,0xd6,0x48,0x8b,0xcb,0xff,0x50,0x58,0x84,0xc0,0x0f,0x84,0xba,0xfd,0xff,0xff,
    0x4c,0x8b,0xc7,0x48,0x8b,0xd6,0x49,0x8b,0xcf,0xe8,0xc6,0x7a,0xff,0xff};
static_assert(kReverse+sizeof kReverseBytes==0x43f23c && kDirect+sizeof kDirectBytes==0x43f4ea);
// Same NpcParam reference as Core StrongKind: vtable slot +1A0. Read only the two
// known getter layouts, without calling an arbitrary function or retaining a live pointer.
constexpr uintptr_t kEnemyGet=0x4d1ea0,kPlayerGet=0x4d2c00;
constexpr uint8_t kEnemyGetBytes[]={0x48,0x8b,0x81,0xb8,0x05,0x00,0x00,0xc3};
constexpr uint8_t kPlayerGetBytes[]={0x48,0x8b,0x81,0x18,0x06,0x00,0x00,0xc3};
constexpr uint8_t kNpcOutBytes[]={0x41,0x89,0x76,0x08,0x49,0x89,0x3e}; // [out+8]=id, [out]=row
template<class At> bool EnemyAbi(At at) noexcept {
    auto matches=[&](uintptr_t rva,const auto& bytes){
        const auto* p=at(rva);
        return p && std::memcmp(p,bytes,sizeof bytes)==0;
    };
    return matches(kReverse,kReverseBytes)&&matches(kDirect,kDirectBytes)&&
           matches(kEnemyGet,kEnemyGetBytes)&&matches(kPlayerGet,kPlayerGetBytes)&&matches(0xe9565b,kNpcOutBytes);
}
bool enemyAbi=false;
struct ParryEnemy {
    int status=0; // 1 valid, 0 unavailable, -1 ABI, -2 caller, -3 missing data, -4 read fault
    int32_t data[4]={-1,-1,-1,-1}; // NpcParam id, rewardItemLot_1, rewardItemLot_2, chaosMatchingRewardLotId
};
ParryEnemy Snapshot(const void* victim,uintptr_t caller) noexcept {
    if(!enemyAbi)return {-1};
    if(caller!=kReverse+sizeof kReverseBytes && caller!=kDirect+sizeof kDirectBytes)return {-2};
    if(!victim)return {-3};
    __try {
        const auto* chr=static_cast<const uint8_t*>(victim);
        const auto* vt=*reinterpret_cast<const uint8_t* const*>(chr);
        if(!vt)return {-3};
        const auto getter=*reinterpret_cast<const uintptr_t*>(vt+0x1a0)-gameBase;
        if(getter!=kEnemyGet&&getter!=kPlayerGet)return {-3};
        const auto* ref=*reinterpret_cast<const uint8_t* const*>(chr+(getter==kEnemyGet?0x5b8:0x618));
        if(!ref)return {-3};
        const auto* row=*reinterpret_cast<const uint8_t* const*>(ref);
        const int32_t id=*reinterpret_cast<const int32_t*>(ref+8);
        if(!row||id<=0)return {-3};
        return {1,{id,*reinterpret_cast<const int32_t*>(row+0x6c),*reinterpret_cast<const int32_t*>(row+0x2d8),
                      *reinterpret_cast<const int32_t*>(row+0x338)}};
    } __except(EXCEPTION_EXECUTE_HANDLER){return {-4};}
}
// Non-consuming, one-based sequence = GetLocalParryCount. Publish the scalar snapshot
// before the count. No game or client calls under the lock. Stale slots never alias.
constexpr uint32_t kHistory=256;
struct ParryEntry {uint32_t seq; ParryEnemy enemy; uint64_t handle;};
constexpr uint64_t kNoHandle=~uint64_t{};
// The parried character's own handle (ChrIns+8), the key the game resolves characters by. A value, never a pointer: the
// caller resolves it again on each use, so a character that is gone simply no longer resolves.
uint64_t HandleOf(const void* victim) noexcept {
    if(!victim)return kNoHandle;
    __try{return *reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(victim)+8);}
    __except(EXCEPTION_EXECUTE_HANDLER){return kNoHandle;}
}
ParryEntry history[kHistory]{};
SRWLOCK historyLock=SRWLOCK_INIT;
void Record(const ParryEnemy& enemy,uint64_t handle=kNoHandle) noexcept {
    AcquireSRWLockExclusive(&historyLock);
    const uint32_t seq=static_cast<uint32_t>(localHits)+1u;
    history[seq%kHistory]={seq,enemy,handle};
    InterlockedIncrement(&localHits);
    ReleaseSRWLockExclusive(&historyLock);
}
int EnemyAt(long sequence,int32_t* out,uint32_t words) noexcept {
    if(sequence<=0||!out||words!=4)return 0;
    const auto seq=static_cast<uint32_t>(sequence);
    AcquireSRWLockShared(&historyLock);
    const auto entry=history[seq%kHistory];
    ReleaseSRWLockShared(&historyLock);
    if(entry.seq!=seq)return 0;
    if(entry.enemy.status==1)std::memcpy(out,entry.enemy.data,sizeof entry.enemy.data);
    return entry.enemy.status;
}

// 1 = handle written, 0 = no such parry kept or its victim could not be read.
int VictimAt(long sequence,uint64_t* handle) noexcept {
    if(sequence<=0||!handle)return 0;
    const auto seq=static_cast<uint32_t>(sequence);
    AcquireSRWLockShared(&historyLock);
    const auto entry=history[seq%kHistory];
    ReleaseSRWLockShared(&historyLock);
    if(entry.seq!=seq||entry.handle==kNoHandle)return 0;
    *handle=entry.handle;
    return 1;
}

// The red relic voids nothing while the actor's manager holds the counter window; any fault keeps the native answer.
bool NullifyAnswer(bool chance,void* manager,HasFn has) noexcept {
    if(!chance||!manager||!has)return chance;
    bool window=false;
    __try{window=has(manager,kValkyrieWindow);}
    __except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);return chance;}
    if(window){InterlockedIncrement(&nullifyKept);return false;}
    return chance;
}

#ifndef PARRY_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
void* LocalPlayer() noexcept {
    const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobalRva);
    return world?*reinterpret_cast<void* const*>(world+kWorldLocalPlayer):nullptr;
}
void Token(void* damageModule,const void* victim,uintptr_t caller) noexcept {
    __try{
        void* parrier=*reinterpret_cast<void* const*>(static_cast<uint8_t*>(damageModule)+8);
        if(parrier&&parrier==LocalPlayer()){
            const ParryEnemy enemy=Snapshot(victim,caller);
            reinterpret_cast<AddFn>(gameBase+kAddRva)(parrier,kToken,kAddSource);
            Record(enemy,HandleOf(victim));
        }
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);}
}
bool HookNotify(void* damageModule,void* victim,void* hit) {
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress())-gameBase;
    const bool ok=originalNotify(damageModule,victim,hit);
    if(ok&&damageModule){InterlockedIncrement(&successes);Token(damageModule,victim,caller);}
    return ok;
}
bool HookNullify(void* manager) {
    return NullifyAnswer(originalNullify(manager),manager,managerHas);
}
DWORD WINAPI Control(void*) {
    LONG last=-1;
    for(;;){
        Sleep(2000);
        const LONG s=successes,l=localHits,f=faults,n=nullifyKept;
        if(s+l+f+n==last)continue;
        last=s+l+f+n;
        char line[160]{};
        sprintf_s(line,"PARRY|success=%ld|local_token=%ld|faults=%ld|token=%d|valkyrie_nullify_kept=%ld",
                  static_cast<long>(s),static_cast<long>(l),static_cast<long>(f),kToken,static_cast<long>(n));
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
bool HookOne(void* target,void* detour,void** original) noexcept {
    if(MH_CreateHook(target,detour,original)!=MH_OK)return false;
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);return false;}
    return true;
}
bool EnemyBytesMatch() noexcept {
    __try {return EnemyAbi([](uintptr_t rva){return reinterpret_cast<const uint8_t*>(gameBase+rva);});}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    // The two hooks are independent: a changed entry on one side never disables the other.
    const bool parryOk=Match(kNotifyRva,kNotifyBytes)&&Match(kOwnerRva,kOwnerBytes)&&Match(kAddRva,kAddBytes)&&Match(kLocalOwnerRva,kLocalOwnerBytes);
    enemyAbi=parryOk&&EnemyBytesMatch();
    const bool nullifyOk=Match(kNullifyRva,kNullifyBytes)&&Match(kHasRva,kHasBytes);
    if(!parryOk&&!nullifyOk){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    bool parryOn=false,nullifyOn=false;
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(parryOk)parryOn=HookOne(reinterpret_cast<void*>(gameBase+kNotifyRva),reinterpret_cast<void*>(HookNotify),reinterpret_cast<void**>(&originalNotify));
        if(nullifyOk){
            managerHas=reinterpret_cast<HasFn>(gameBase+kHasRva);
            nullifyOn=HookOne(reinterpret_cast<void*>(gameBase+kNullifyRva),reinterpret_cast<void*>(HookNullify),reinterpret_cast<void**>(&originalNullify));
        }
    }
    if(parryOn)ModuleLog("READY_PARRY_TOKEN|notify=436FB0|add=3C8A40|token=76140032");
    else ModuleLog(parryOk?"PARRY_TOKEN_HOOK_FAILED":"PARRY_TOKEN_UNSUPPORTED_ABI");
    if(parryOn)ModuleLog(enemyAbi?"PARRY_ENEMY_V1|ready":"PARRY_ENEMY_V1|abi_mismatch|count_only");
    if(nullifyOn)ModuleLog("READY_VALKYRIE_NULLIFY|nullify=504520|has=509150|window=718050");
    else ModuleLog(nullifyOk?"VALKYRIE_NULLIFY_HOOK_FAILED":"VALKYRIE_NULLIFY_UNSUPPORTED_ABI");
    if(!parryOn&&!nullifyOn)return 3;
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
#endif
}

#ifndef PARRY_SELF_TEST
// 嘉豪之路 (Core QuestSystem.h jiahao): the local player's parry successes since the process started (never goes down).
extern "C" __declspec(dllexport) long GetLocalParryCount() {return localHits;}
extern "C" __declspec(dllexport) int GetLocalParryEnemyV1(long seq,int32_t* out,uint32_t words) {return EnemyAt(seq,out,words);}
//  魔女的水镜 (Core MirrorReturn.h): who the local player's parry number seq hit.
extern "C" __declspec(dllexport) int GetLocalParryVictimV1(long seq,uint64_t* handle) {return VictimAt(seq,handle);}

BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
// Self-test: the guard bytes against the real nightreign.exe on disk (TimeDateStamp / SizeOfImage pinned above), and the
// decision run through the exe's own 0x140509150 machine code (copied into executable memory) over a fake row list.
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);ExitProcess(1);}}
struct Image {
    std::vector<uint8_t> bytes;
    uint32_t stamp=0,size=0;
    const uint8_t* At(uint32_t rva) const {
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(bytes.data());
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(bytes.data()+dos->e_lfanew);
        const auto* sec=IMAGE_FIRST_SECTION(nt);
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
            if(rva>=sec[i].VirtualAddress&&rva<sec[i].VirtualAddress+sec[i].SizeOfRawData)
                return bytes.data()+sec[i].PointerToRawData+(rva-sec[i].VirtualAddress);
        return nullptr;
    }
};
Image Load() {
    Image image;
    wchar_t path[32768]{};
    const DWORD nChars=GetEnvironmentVariableW(L"ELDENNR_NR_EXE",path,32768);
    Check(nChars>0 && nChars<32768,"set ELDENNR_NR_EXE to the supported image");
    FILE* f=nullptr;_wfopen_s(&f,path,L"rb");
    Check(f!=nullptr,"real nightreign.exe readable (set ELDENNR_NR_EXE)");
    std::fseek(f,0,SEEK_END);const long n=std::ftell(f);std::fseek(f,0,SEEK_SET);
    image.bytes.resize(static_cast<size_t>(n));
    Check(std::fread(image.bytes.data(),1,image.bytes.size(),f)==image.bytes.size(),"exe read");std::fclose(f);
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image.bytes.data());
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image.bytes.data()+dos->e_lfanew);
    image.stamp=nt->FileHeader.TimeDateStamp;image.size=nt->OptionalHeader.SizeOfImage;
    return image;
}
template<size_t N> bool Same(const Image& image,uint32_t rva,const uint8_t (&want)[N]) {
    const uint8_t* p=image.At(rva);return p&&memcmp(p,want,N)==0;
}
// Fake SpEffect row list: entry+8 = id, entry+0x38 = next; manager+8 = head (layout read by 0x140509150 / 0x140504520).
struct Row {uint8_t b[0x80]{};};
struct Manager {
    uint8_t b[0x40]{};Row rows[4];
    explicit Manager(std::initializer_list<int32_t> ids) {
        Row* prev=nullptr;int i=0;
        for(int32_t id:ids){Row& r=rows[i++];memcpy(r.b+8,&id,4);
            if(prev){Row* p=&r;memcpy(prev->b+0x38,&p,8);}else{Row* p=&r;memcpy(b+8,&p,8);}prev=&r;}
    }
};
void EnemyChecks(const Image& image) {
    const int start=checks;
    auto disk=[&](uintptr_t rva){return image.At(static_cast<uint32_t>(rva));};
    Check(EnemyAbi(disk),"both collision callers, ChrIns getters and NpcParam result");
    for(uintptr_t rva:{kDirect,kReverse,kEnemyGet,kPlayerGet,uintptr_t{0xe9565b}}){
        Check(!EnemyAbi([&](uintptr_t at){return disk(at==rva?at+1:at);}),"changed ABI rejects details");
    }
    gameBase=0x140000000ull;
    Check(*reinterpret_cast<const uintptr_t*>(image.At(0x2c18120+0x1a0))==gameBase+kEnemyGet &&
          *reinterpret_cast<const uintptr_t*>(image.At(0x2c307f8+0x1a0))==gameBase+kPlayerGet,"actual vtable getters");
    struct Ref {const int32_t* row; int32_t id;};
    int32_t row[0x340/4]{};
    row[0x6c/4]=6110000;row[0x2d8/4]=6210000;row[0x338/4]=6722000;
    Ref ref{row,21400040};
    uintptr_t chr[0x620/8]{};
    chr[0]=reinterpret_cast<uintptr_t>(image.At(0x2c18120));
    chr[0x5b8/8]=reinterpret_cast<uintptr_t>(&ref);
    Record(Snapshot(chr,0x43f4ea)); // unsupported still counted
    enemyAbi=true;
    Record(Snapshot(chr,0x43f4ea));
    ref.id=51920021;row[0x6c/4]=0;
    Record(Snapshot(chr,0x43f23c));
    ref.id=-1;
    int32_t out[4]{};
    Check(localHits==3&&EnemyAt(1,out,4)==-1,"ABI fallback keeps sequence");
    Check(EnemyAt(2,out,4)==1&&out[0]==21400040&&out[1]==6110000&&out[2]==6210000&&out[3]==6722000,"direct snapshot");
    Check(EnemyAt(3,out,4)==1&&out[0]==51920021&&out[1]==0,"reverse snapshot same batch");
    Check(EnemyAt(2,out,4)==1&&out[0]==21400040,"no consumption or live pointer");
    Check(EnemyAt(4,out,4)==0&&EnemyAt(3,out,3)==0&&EnemyAt(3,nullptr,4)==0&&EnemyAt(0,out,4)==0,"no invalid read");
    Check(Snapshot(chr,0x43f4ea).status==-3&&Snapshot(nullptr,0x43f4ea).status==-3,"missing data");
    ref.id=600030120;
    chr[0]=reinterpret_cast<uintptr_t>(image.At(0x2c307f8));
    chr[0x5b8/8]=0;chr[0x618/8]=reinterpret_cast<uintptr_t>(&ref);
    Check(Snapshot(chr,0x43f4ea).data[0]==ref.id,"player-type enemy");
    Record(Snapshot(chr,0));Record(Snapshot(reinterpret_cast<void*>(uintptr_t{16}),0x43f23c));
    Check(localHits==5&&EnemyAt(4,out,4)==-2&&EnemyAt(5,out,4)==-4,"unknown caller and fault keep both counts");
    for(uint32_t i=0;i<kHistory;++i)Record(Snapshot(chr,0x43f4ea));
    Check(EnemyAt(5,out,4)==0&&EnemyAt(localHits,out,4)==1&&out[0]==ref.id,"overwritten slots never misattributed");
    uint64_t who=7;
    Check(VictimAt(localHits,&who)==0&&who==7,"a parry without a victim gives no handle");
    chr[1]=0x1234567800000042ull;
    Record(Snapshot(chr,0x43f4ea),HandleOf(chr));
    Check(VictimAt(localHits,&who)==1&&who==0x1234567800000042ull,"victim handle by sequence");
    Check(VictimAt(localHits+1,&who)==0&&VictimAt(0,&who)==0&&VictimAt(localHits,nullptr)==0,"no invalid victim read");
    Check(HandleOf(nullptr)==kNoHandle&&HandleOf(reinterpret_cast<void*>(uintptr_t{16}))==kNoHandle,"unreadable victim");
    std::printf("PARRY_ENEMY_SELF_TEST_PASS checks=%d|both_callers|actual_vtables|snapshot|abi_and_fault_fallback|wrap|NOT_GAMEPLAY\n",checks-start);
}
void Run() {
    const Image image=Load();
    Check(image.stamp==kTimestamp&&image.size==kImageSize,"exe identity = the pinned build");
    Check(Same(image,kNotifyRva,kNotifyBytes)&&Same(image,kOwnerRva,kOwnerBytes)&&Same(image,kAddRva,kAddBytes)&&Same(image,kLocalOwnerRva,kLocalOwnerBytes),"parry guards");
    Check(Same(image,kNullifyRva,kNullifyBytes),"nullify check entry");
    Check(Same(image,kHasRva,kHasBytes),"manager-has entry (whole function)");
    // The nullify check is entered from the hit (CALL at 0x14043D579) and the per-frame player update (CALL at 0x1403E2B87).
    auto callsNullify=[&](uint32_t site){const uint8_t* p=image.At(site);if(!p||p[0]!=0xe8)return false;int32_t rel;memcpy(&rel,p+1,4);
        return site+5+rel==kNullifyRva;};
    Check(callsNullify(0x43d579),"hit path calls the nullify check");
    Check(callsNullify(0x3e2b87),"player update calls the nullify check");
    // The stateInfo 2130 scan inside it (MOV EDX,0x852; CMP word [RCX+0x156],DX).
    {const uint8_t* p=image.At(0x50453f);Check(p&&p[0]==0xba&&p[1]==0x52&&p[2]==0x08&&p[3]==0&&p[4]==0,"stateInfo 2130 in the check");}
    // The exe's own lookup, copied into executable memory.
    void* code=VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE);
    Check(code!=nullptr,"exec page");memcpy(code,image.At(kHasRva),sizeof kHasBytes);
    const HasFn has=reinterpret_cast<HasFn>(code);
    Manager window({7037800,718050,707099});Manager outside({7037800,707099,707000});Manager empty(std::initializer_list<int32_t>{});
    Check(has(&window,kValkyrieWindow)&&!has(&outside,kValkyrieWindow)&&!has(&empty,kValkyrieWindow),"native lookup over the fake list");
    LONG kept=nullifyKept;
    Check(!NullifyAnswer(true,&window,has)&&nullifyKept==kept+1,"window: chance answered no, counted");
    Check(NullifyAnswer(true,&outside,has)&&nullifyKept==kept+1,"no window: native chance kept");
    Check(!NullifyAnswer(false,&window,has)&&!NullifyAnswer(false,&outside,has),"native no stays no");
    Check(NullifyAnswer(true,nullptr,has)&&NullifyAnswer(true,&window,nullptr),"no manager / no lookup: native answer");
    // A lookup that faults keeps the native answer.
    Manager broken({7037800});const uintptr_t bad=0x10;memcpy(broken.rows[0].b+0x38,&bad,8);
    LONG f0=faults;Check(NullifyAnswer(true,&broken,has)&&faults==f0+1,"faulting lookup: native answer, fault counted");
    VirtualFree(code,0,MEM_RELEASE);
    EnemyChecks(image);
}
}
int main() {Run();std::printf("VALKYRIE_NULLIFY_SELF_TEST_PASS checks=%d|real_exe_guards|native_lookup_replayed|NOT_GAMEPLAY\n",checks);return 0;}
#endif
