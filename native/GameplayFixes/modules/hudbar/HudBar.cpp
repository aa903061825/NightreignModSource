// "Invincible above 5000 HP probably because the health bar is too high to see".
// The bar shows value / MenuCommonParam limit (playerMaxHpLimit 3000 in our regulation, FP 825, stamina 480), and the ratio
// stops at full: with 5000 HP the first 2000 lost never move it. A bar whose own maximum is over the limit now takes that
// maximum as its limit, so it is full at full HP and moves with every hit. Bars at or under the limit are drawn as before.

// Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in
//  - 0x9A4030(hud, dt, data) hands each gauge (value, second value, own maximum, limit). HP: data +0x10 / +0x14 / +0x1C, and
//    the current maximum +0x18; FP maximum +0x34; stamina maximum +0x48. The regain gauge 0x9A48E0 draws its frame with
//    value = own maximum, so every part of one bar gets the same maximum here and stays aligned.
//  - They all end in BasicGaugeBarViewParts::Set 0x98DCA0(rcx=part, edx=value, r8d=maximum, r9d=limit), slot 3 of the
//    vtables 0x2C56D70 and 0x2C57530 (no direct callers).
//  - The draw step 0x98FAC0 turns (value, limit) into a frame with 0x7D19B0 / 0x7D1920: value >= limit -> the full frame.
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
constexpr int BarLimit(int maximum,int limit) noexcept {return limit>0&&maximum>limit?maximum:limit;}

constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uintptr_t kSetRva=0x98dca0,kFrameRva=0x7d19bd,kHudRva=0x9a4117,kFrameBarRva=0x9a48e0;
constexpr uintptr_t kSetSlots[]={0x2c56d70+0x18,0x2c57530+0x18};
// MOV [RCX+38],EDX; MOV [RCX+3C],R8D; MOV [RCX+40],R9D; RET
constexpr uint8_t kSetBytes[]={0x89,0x51,0x38,0x44,0x89,0x41,0x3c,0x44,0x89,0x49,0x40,0xc3};
// value <= 0 -> empty frame; limit <= value -> full frame
constexpr uint8_t kFrameBytes[]={0x45,0x85,0xd2,0x7f,0x04,0x41,0x8b,0xc0,0xc3,0x45,0x3b,0xda,0x7f,0x04,0x41,0x8b,0xc1,0xc3};
// the HP gauge's call: [RSP+20]=limit, R9D=[RSI+1C], R8D=[RSI+14], EDX=[RSI+10]
constexpr uint8_t kHudBytes[]={0x49,0x8b,0x04,0x24,0x44,0x89,0x74,0x24,0x20,0x44,0x8b,0x4e,0x1c,0x44,0x8b,0x46,0x14,0x8b,0x56,0x10,
    0x49,0x8b,0xcc,0xff,0x50,0x18};
// the regain gauge: R9D (own maximum) kept in EBP, limit from the stack
constexpr uint8_t kFrameBarBytes[]={0x48,0x89,0x6c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x41,0x8b,0xe9,
    0x48,0x8b,0xf1,0x44,0x8b,0x4c,0x24,0x50};

template<size_t N> bool Match(const uint8_t* at,const uint8_t (&bytes)[N]) noexcept {return at&&std::memcmp(at,bytes,N)==0;}
// at(rva) -> readable bytes of the image (the live module, or the exe file in the self test); base = where it is loaded.
template<class At> bool SitesMatch(At&& at,uint64_t base) noexcept {
    if(!Match(at(kSetRva),kSetBytes)||!Match(at(kFrameRva),kFrameBytes)||!Match(at(kHudRva),kHudBytes)||
       !Match(at(kFrameBarRva),kFrameBarBytes))return false;
    for(const uintptr_t slot:kSetSlots){
        uint64_t target{};const uint8_t* p=at(slot);if(!p)return false;
        std::memcpy(&target,p,8);if(target!=base+kSetRva)return false;
    }
    return true;
}
using SetFn=void(__fastcall*)(void*,int,int,int);
SetFn originalSet=nullptr;
#ifndef HUDBAR_SELF_TEST
LONG logBudget=8;int lastLogged=0;   // menu thread only
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
#endif
void __fastcall Set(void* part,int value,int maximum,int limit) {
    const int used=BarLimit(maximum,limit);
#ifndef HUDBAR_SELF_TEST
    if(used!=limit&&maximum!=lastLogged&&logBudget>0){
        lastLogged=maximum;--logBudget;
        char line[96]{};sprintf_s(line,"BAR_OVER_LIMIT|value=%d|max=%d|limit=%d",value,maximum,limit);ModuleLog(line);
    }
#endif
    originalSet(part,value,maximum,used);
}

#ifndef HUDBAR_SELF_TEST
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
    if(!SitesMatch([&](uintptr_t rva){return image+rva;},reinterpret_cast<uint64_t>(image))){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    auto status=MH_Initialize();
    if(status==MH_OK)status=MH_CreateHook(image+kSetRva,reinterpret_cast<void*>(&Set),reinterpret_cast<void**>(&originalSet));
    if(status==MH_OK)status=MH_EnableHook(image+kSetRva);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    ModuleLog("READY_HUD_BAR|set=98DCA0|v=1");
    return 0;
}
#endif
}

#ifndef HUDBAR_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
#include <fstream>
#include <vector>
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
// share of the bar that is filled, with the game's own end cases (kFrameBytes)
double Filled(int value,int limit) {return value<=0?0.0:value>=limit?1.0:static_cast<double>(value)/limit;}
struct Part {uint8_t before[0x38];int value,maximum,limit;uint8_t after[0x10];};
static_assert(offsetof(Part,value)==0x38&&offsetof(Part,maximum)==0x3c&&offsetof(Part,limit)==0x40);
void Bars() {
    struct Case {int value,maximum,limit;double shown,now;const char* what;};
    const Case cases[]={
        {5000,5000,3000,1.0,1.0,"full at full HP"},
        {4000,5000,3000,1.0,0.8,"the reported case: a lost fifth used to look like nothing"},
        {3000,6000,3000,1.0,0.5,"half gone used to look full"},
        {1500,5000,3000,0.5,0.3,"low HP"},
        {0,5000,3000,0.0,0.0,"dead"},
        {3000,3000,3000,1.0,1.0,"exactly at the limit"},
        {600,1200,3000,0.2,0.2,"a normal bar is untouched"},
        {900,1000,825,1.0,0.9,"FP"},
        {1,1,1,1.0,1.0,"the reset state"},
        {5,9,0,1.0,1.0,"no limit row: left alone"}};
    for(const auto& c:cases){
        Part p;std::memset(&p,0xa5,sizeof p);Part q=p;
        originalSet(&q,c.value,c.maximum,c.limit);
        Check(Filled(q.value,q.limit)==c.shown,"the game's own result");
        Set(&p,c.value,c.maximum,c.limit);
        Check(Filled(p.value,p.limit)==c.now,c.what);
        Check(p.value==c.value&&p.maximum==c.maximum,"value and maximum unchanged");
        if(c.maximum<=c.limit||c.limit==0)Check(!std::memcmp(&p,&q,sizeof p),"at or under the limit: identical");
        Check(!std::memcmp(p.before,q.before,sizeof p.before)&&!std::memcmp(p.after,q.after,sizeof p.after),"nothing else written");
    }
    // every hit on a 5000 HP bar moves it, and all parts of one bar share one limit
    double last=2.0;
    for(int hp=5000;hp>0;hp-=100){const double f=Filled(hp,BarLimit(5000,3000));Check(f<last,"moves with every hit");last=f;}
    Check(BarLimit(5000,3000)==BarLimit(5000,3000)&&Filled(5000,BarLimit(5000,3000))==1.0,"frame part is the full length");
}
}
int main(int argc,char** argv) {
    Check(argc==2,"usage: HudBarTests nightreign.exe");
    Exe exe(argv[1]);const uint64_t base=exe.nt->OptionalHeader.ImageBase;
    Check(exe.nt->FileHeader.TimeDateStamp==kTimestamp&&exe.nt->OptionalHeader.SizeOfImage==kImageSize,"supported exe");
    Check(SitesMatch([&](uintptr_t rva){return exe.At(rva);},base),"all sites match the game");
    for(const uintptr_t site:{kSetRva,kFrameRva,kHudRva,kFrameBarRva,kSetSlots[0],kSetSlots[1]}){
        std::vector<uint8_t> moved;
        Check(!SitesMatch([&](uintptr_t rva)->const uint8_t*{
            if(rva!=site)return exe.At(rva);
            moved.assign(exe.At(rva),exe.At(rva)+64);moved[2]^=1;return moved.data();},base),"a changed site is refused");
    }
    // run the game's own Set bytes
    void* code=VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);Check(code!=nullptr,"code page");
    std::memcpy(code,exe.At(kSetRva),sizeof kSetBytes);DWORD old;Check(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old)!=0,"executable");
    originalSet=reinterpret_cast<SetFn>(code);
    Bars();
    std::printf("HUDBAR_SELF_TEST_PASS checks=%d native_set_replayed=1 NOT_GAMEPLAY\n",checks);return 0;
}
#endif
