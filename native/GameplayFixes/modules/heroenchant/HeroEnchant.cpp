// Blade effects of a hero weapon while a whip is held. Feedback FB-8e337391 「右手握持鞭子时，执行者拔出平静/力量形态的妖刀会导致
// keep stacking effects.
// The game asks which weapon is in hand, not which weapon the effect sits on. With a whip there, every enchant effect is
// drawn the whip way: one copy per sample point along the whole dummy chain. The 妖刀 effects (dummies 5300..) are each a
// full blade already, so the copies pile up. An effect on a hero weapon now always takes the normal way (one per entry).
// Greases and buffs on the whip itself (dummy groups 0, , 20-23) keep the whip way.

// Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in
//  - 0x4B42A0(mgr, vfx row, chr) spawns SpEffectVfx rows with effectType 1/2. 0x4B4398 reads wepmotionCategory (+0xE7) of
//    the weapon in hand; 0x4B4580 loads the entry's enchantStartDmyId into EBX.
//  - 0x4B45CA: CMP SIL,2B (43 = whip) / JNE 0x4B46B9. Whip: class 0x4CA4E0, whose update 0x4CA830 counts the consecutive
//    dummies, samples them (0xC81DC0) and creates that many copies (0xEDE820). Otherwise: class 0x4C9030.
//  - 0xCA9C20: dummy id / 1000 picks the model; hero weapon slot n = (n + 3) * 1000, so 3000..8999.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MinHook.h"

extern "C" {
void HeroEnchantGate();
void* heroEnchantOriginal=nullptr;   // the game's own CMP/JNE (MinHook trampoline)
void* heroEnchantNormal=nullptr;     // 0x4B46B9
}
namespace {
constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uintptr_t kGateRva=0x4b45ca,kNormalRva=0x4b46b9,kCategoryRva=0x4b4398,kStartRva=0x4b4580;
constexpr uint8_t kGateBytes[]={0x40,0x80,0xfe,0x2b,0x0f,0x85,0xe5,0x00,0x00,0x00};
constexpr uint8_t kNormalBytes[]={0x33,0xf6,0x45,0x85,0xe4,0x78,0x11,0x45,0x8b,0xc4,0x8d,0x56,0x0e,0x49,0x8b,0xcf};
constexpr uint8_t kCategoryBytes[]={0x0f,0xb6,0xb0,0xe7,0x00,0x00,0x00};
constexpr uint8_t kStartBytes[]={0x42,0x8b,0x1c,0x30,0x41,0x8b,0x3e,0x83,0xfb,0xff};
static_assert(kGateRva+sizeof kGateBytes+0xe5==kNormalRva);

template<size_t N> bool Match(const uint8_t* at,const uint8_t (&bytes)[N]) noexcept {return at&&std::memcmp(at,bytes,N)==0;}
template<class At> bool SitesMatch(At&& at) noexcept {
    return Match(at(kGateRva),kGateBytes)&&Match(at(kNormalRva),kNormalBytes)&&
        Match(at(kCategoryRva),kCategoryBytes)&&Match(at(kStartRva),kStartBytes);
}
MH_STATUS Hook(uint8_t* gate,uint8_t* normal) noexcept {
    heroEnchantNormal=normal;   // before the gate can run
    auto status=MH_Initialize();
    if(status==MH_OK)status=MH_CreateHook(gate,reinterpret_cast<void*>(&HeroEnchantGate),&heroEnchantOriginal);
    if(status==MH_OK)status=MH_EnableHook(gate);
    return status;
}
#ifndef HEROENCHANT_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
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
    const auto status=Hook(image+kGateRva,image+kNormalRva);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    ModuleLog("READY_HERO_ENCHANT|gate=4B45CA|v=1");
    return 0;
}
#endif
}

#ifndef HEROENCHANT_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include <fstream>
#include <vector>
extern "C" int RunGate(void* code,int category,int startDummy);
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);ExitProcess(1);}}
struct Exe {
    std::vector<uint8_t> file;const IMAGE_SECTION_HEADER* sections{};unsigned count{};const IMAGE_NT_HEADERS64* nt{};
    explicit Exe(const char* path) {
        std::ifstream in(path,std::ios::binary|std::ios::ate);Check(in.good(),"open nightreign.exe");
        file.resize(static_cast<size_t>(in.tellg()));in.seekg(0);in.read(reinterpret_cast<char*>(file.data()),static_cast<std::streamsize>(file.size()));
        nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data()+reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data())->e_lfanew);
        sections=IMAGE_FIRST_SECTION(nt);count=nt->FileHeader.NumberOfSections;
    }
    const uint8_t* At(uintptr_t rva) const {
        for(unsigned i=0;i<count;++i){const auto& s=sections[i];if(rva>=s.VirtualAddress&&rva<s.VirtualAddress+s.SizeOfRawData)return file.data()+s.PointerToRawData+(rva-s.VirtualAddress);}
        return nullptr;
    }
};
constexpr int kNormalWay=1,kWhipWay=2,kWhip=43;
void Landing(uint8_t* at,int result) {at[0]=0xb8;std::memcpy(at+1,&result,4);at[5]=0xc3;}   // MOV EAX,result; RET
}
int main(int argc,char** argv) {
    Check(argc==2,"usage: HeroEnchantTests nightreign.exe");
    Exe exe(argv[1]);
    Check(exe.nt->FileHeader.TimeDateStamp==kTimestamp&&exe.nt->OptionalHeader.SizeOfImage==kImageSize,"supported exe");
    Check(SitesMatch([&](uintptr_t rva){return exe.At(rva);}),"all sites match the game");
    for(const uintptr_t site:{kGateRva,kNormalRva,kCategoryRva,kStartRva}){
        std::vector<uint8_t> moved;
        Check(!SitesMatch([&](uintptr_t rva)->const uint8_t*{
            if(rva!=site)return exe.At(rva);
            moved.assign(exe.At(rva),exe.At(rva)+32);moved[2]^=1;return moved.data();}),"a changed site is refused");
    }
    // The game's own CMP/JNE with a landing pad on each side, at the game's distance.
    auto* page=static_cast<uint8_t*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(page!=nullptr,"code page");
    uint8_t* const gate=page+0x100;uint8_t* const normal=gate+(kNormalRva-kGateRva);
    std::memcpy(gate,exe.At(kGateRva),sizeof kGateBytes);Landing(gate+sizeof kGateBytes,kWhipWay);Landing(normal,kNormalWay);
    DWORD old;Check(VirtualProtect(page,4096,PAGE_EXECUTE_READ,&old)!=0,"executable");
    const int hero[]={5300,5310,5320,5330,6300,3000,8999},held[]={100,110,2999,9000,10100,10120,10300,11100,13300,20100,20300,21100,23300};
    const int others[]={0,20,23,29,41,42,44,255};
    for(const int d:hero)Check(RunGate(gate,kWhip,d)==kWhipWay,"before: the reported fault, a hero weapon drawn the whip way");
    Check(Hook(gate,normal)==MH_OK,"hook installed");
    for(const int d:hero)Check(RunGate(gate,kWhip,d)==kNormalWay,"a hero weapon is drawn the normal way with a whip in hand");
    for(const int d:held)Check(RunGate(gate,kWhip,d)==kWhipWay,"the whip's own greases keep the whip way");
    for(const int c:others){
        for(const int d:hero)Check(RunGate(gate,c,d)==kNormalWay,"other weapons in hand: unchanged");
        for(const int d:held)Check(RunGate(gate,c,d)==kNormalWay,"other weapons' own greases: unchanged");
    }
    Check(MH_DisableHook(gate)==MH_OK&&!std::memcmp(gate,kGateBytes,sizeof kGateBytes),"removal restores the game's bytes");
    std::printf("HEROENCHANT_SELF_TEST_PASS checks=%d native_gate_replayed=1 NOT_GAMEPLAY\n",checks);return 0;
}
#endif
