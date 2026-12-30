// Merchant smithing table: one Ancient Dragon Smithing Stone (Goods 10102) can stand in for the ordinary stone of any step.
// The ordinary stone is always spent first; 10102 is asked for only when the player lacks it. Runes, the legendary cap and
// the purple -> gold step (already 10102 in EquipMtrlSetParam 3/102/201) stay as they are.

// Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in
//  - 0x1407E9C50(rcx=out cost, rdx=&weapon id) -> out builds what the table charges for the next step. Its only caller is
//    the table's list filter 0x140984270 (call at 0x1409842BA), which copies the result into the menu item (+0x18),
//    then greys the item out when 0x140825D10 says it can't be paid.
//  - Cost: +0x08 currency, +0x0C runes, +0x18/+0x20 materials begin/end. Material (0x18 bytes): +0x08 item id with its
//    category (0x4....... = goods), +0x0C count.
//  - The confirm step 0x1409845C0 checks and pays that same copy, and the material's own draw method 0x1408EF6E0 reads id
//    and count from it, so the panel, the check and the payment all follow the id written here.
//  - 0x1407E9900(&item id) = how many of it the player carries (0x140825D10 uses the same call).
// None of these bytes is checked or patched by RestoredLegendaryStones.dll (purple -> gold gate) or NightreignTerrainFavor.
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
constexpr uint32_t kGoods=0x40000000u;
constexpr uint32_t kStone1=kGoods|10100u,kStone2=kGoods|10101u,kAncient=kGoods|10102u;
constexpr size_t kMaterialsBegin=0x18,kMaterialsEnd=0x20,kMaterialSize=0x18,kMaterialId=0x08,kMaterialCount=0x0c;

// Pure decision: an ordinary stone the player is short of, and an ancient stone in the bag.
bool UseAncient(uint32_t material,uint32_t need,int have,int ancient) noexcept {
    if(material!=kStone1&&material!=kStone2)return false;
    return (have<0?0u:static_cast<uint32_t>(have))<need&&ancient>0;
}
struct Swap {uint32_t from;int have,ancient;};
// Rewrites the cost's single material in place. Not noexcept: a fault must reach the caller's __except.
template<class Count>
bool SwapMaterial(uint8_t* cost,Count&& count,Swap& done) {
    auto* const begin=*reinterpret_cast<uint8_t**>(cost+kMaterialsBegin);
    auto* const end=*reinterpret_cast<uint8_t**>(cost+kMaterialsEnd);
    if(!begin||end!=begin+kMaterialSize)return false;   // the table's steps ask for exactly one material
    auto& id=*reinterpret_cast<uint32_t*>(begin+kMaterialId);
    auto& need=*reinterpret_cast<uint32_t*>(begin+kMaterialCount);
    if(id!=kStone1&&id!=kStone2)return false;
    const int have=count(id),ancient=count(kAncient);
    if(!UseAncient(id,need,have,ancient))return false;
    done={id,have,ancient};
    id=kAncient;need=1;
    return true;
}

constexpr uint32_t kTimestamp=0x69e0dc2a,kImageSize=0x7c5d600;
constexpr uintptr_t kCostRva=0x7e9c50,kCountRva=0x7e9900,kFilterRva=0x9842a9,kDrawRva=0x8ef750;
constexpr uint8_t kCostBytes[]={0x48,0x89,0x5c,0x24,0x20,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x56,0x41,0x57,
    0x48,0x8d,0x6c,0x24,0xc9,0x48,0x81,0xec,0xc0,0x00,0x00,0x00};
constexpr uint8_t kCountBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x83,0x3d,0xca,0xb0,0x42,0x03,0x00,0x48,0x8b,0xd9};
// MOV EAX,[RBX+54]; MOV [RSP+24],EAX; LEA RDX,[RSP+24]; LEA RCX,[RSP+30]; CALL 0x7E9C50
constexpr uint8_t kFilterBytes[]={0x8b,0x43,0x54,0x89,0x44,0x24,0x24,0x48,0x8d,0x54,0x24,0x24,0x48,0x8d,0x4c,0x24,0x30,
    0xe8,0x91,0x59,0xe6,0xff};
// the material's draw method: MOV EAX,[R13+8] (item id); CMP EAX,-1
constexpr uint8_t kDrawBytes[]={0x41,0x8b,0x45,0x08,0x83,0xf8,0xff};

template<size_t N> bool Match(const uint8_t* at,const uint8_t (&bytes)[N]) noexcept {return at&&std::memcmp(at,bytes,N)==0;}
// at(rva) -> readable bytes of the image (the live module, or the exe file in the self test).
template<class At> bool SitesMatch(At&& at) noexcept {
    return Match(at(kCostRva),kCostBytes)&&Match(at(kCountRva),kCountBytes)&&
           Match(at(kFilterRva),kFilterBytes)&&Match(at(kDrawRva),kDrawBytes);
}

#ifndef ANCIENTSTONE_SELF_TEST
using CostFn=uint8_t*(__fastcall*)(uint8_t*,const uint32_t*);
using CountFn=int(__fastcall*)(const uint32_t*);
CostFn originalCost=nullptr;CountFn countItem=nullptr;
uint64_t lastLogged=~0ull;LONG logBudget=64,faultBudget=4;   // menu thread only

void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
bool TrySwap(uint8_t* cost,Swap& done) noexcept {
    __try{return SwapMaterial(cost,[](uint32_t id){return countItem(&id);},done);}
    __except(EXCEPTION_EXECUTE_HANDLER){if(faultBudget>0){--faultBudget;ModuleLog("FAULT",GetExceptionCode());}return false;}
}
uint8_t* __fastcall Cost(uint8_t* out,const uint32_t* weapon) {
    const uint32_t id=weapon?*weapon:0xffffffffu;
    uint8_t* const cost=originalCost(out,weapon);
    Swap done{};
    if(cost&&TrySwap(cost,done)){
        const uint64_t key=(static_cast<uint64_t>(id)<<16)|static_cast<uint16_t>(done.ancient);
        if(key!=lastLogged&&logBudget>0){
            lastLogged=key;--logBudget;
            char line[160]{};
            sprintf_s(line,"ANCIENT_STONE_STANDS_IN|weapon=%u|instead_of=%u|have=%d|ancient=%d",id,done.from&0x0fffffffu,done.have,done.ancient);
            ModuleLog(line);
        }
    }
    return cost;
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
    countItem=reinterpret_cast<CountFn>(image+kCountRva);
    auto status=MH_Initialize();
    if(status==MH_OK)status=MH_CreateHook(image+kCostRva,reinterpret_cast<void*>(&Cost),reinterpret_cast<void**>(&originalCost));
    if(status==MH_OK)status=MH_EnableHook(image+kCostRva);
    if(status!=MH_OK){ModuleLog("HOOK_INSTALL_FAILED",static_cast<DWORD>(status));(void)MH_Uninitialize();return 3;}
    ModuleLog("READY_ANCIENT_STONE|cost=7E9C50|count=7E9900|ordinary_first=1|v=1");
    return 0;
}
#endif
}

#ifndef ANCIENTSTONE_SELF_TEST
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
struct Bag {
    int stone1,stone2,ancient;
    int operator()(uint32_t id) const noexcept {return id==kStone1?stone1:id==kStone2?stone2:id==kAncient?ancient:0;}
};
struct FakeCost {
    alignas(8) uint8_t cost[0x40]{};alignas(8) uint8_t mats[kMaterialSize*2]{};
    FakeCost(uint32_t id,uint32_t need,size_t n=1) {
        std::memset(cost,0xa5,sizeof cost);std::memset(mats,0x5a,sizeof mats);
        *reinterpret_cast<uint8_t**>(cost+kMaterialsBegin)=n?mats:nullptr;
        *reinterpret_cast<uint8_t**>(cost+kMaterialsEnd)=n?mats+n*kMaterialSize:nullptr;
        for(size_t i=0;i<n;++i){std::memcpy(mats+i*kMaterialSize+kMaterialId,&id,4);std::memcpy(mats+i*kMaterialSize+kMaterialCount,&need,4);}
    }
    uint32_t Id() const {uint32_t v;std::memcpy(&v,mats+kMaterialId,4);return v;}
    uint32_t Need() const {uint32_t v;std::memcpy(&v,mats+kMaterialCount,4);return v;}
};
void Decisions() {
    struct Case {uint32_t id,need;Bag bag;bool swap;const char* what;};
    const Case cases[]={
        {kStone1,1,{0,0,1},true,"white, only an ancient stone"},
        {kStone2,1,{0,0,1},true,"blue, only an ancient stone"},
        {kStone2,1,{3,0,1},true,"blue: stone 1 does not pay a stone 2 step"},
        {kStone1,1,{0,3,1},true,"white: stone 2 does not pay a stone 1 step"},
        {kStone1,1,{1,0,5},false,"ordinary stone 1 is spent first"},
        {kStone2,1,{0,1,5},false,"ordinary stone 2 is spent first"},
        {kStone2,1,{0,0,0},false,"nothing to pay with stays on the ordinary stone"},
        {kStone2,2,{0,1,1},true,"short of a multi-stone step: one ancient stone"},
        {kStone2,1,{0,-1,1},true,"negative count reads as none"},
        {kAncient,1,{9,9,2},false,"purple to gold untouched"},
        {kAncient,1,{9,9,0},false,"purple to gold without ancient untouched"},
        {10101u,1,{0,0,1},false,"weapon-category id is not goods 10101"},
        {kGoods|10168u,1,{0,0,1},false,"other goods untouched"},
        {0xffffffffu,1,{0,0,1},false,"empty id untouched"}};
    for(const auto& c:cases){
        FakeCost f(c.id,c.need);FakeCost before=f;Swap done{};
        Check(SwapMaterial(f.cost,c.bag,done)==c.swap,c.what);
        if(c.swap){
            Check(f.Id()==kAncient&&f.Need()==1,"asks for one ancient stone");
            Check(done.from==c.id&&done.ancient==c.bag.ancient,"reports what it replaced");
            std::memcpy(before.mats+kMaterialId,f.mats+kMaterialId,8);
        }
        Check(!std::memcmp(f.mats,before.mats,sizeof f.mats),"nothing else in the material changes");
        Check(!std::memcmp(f.cost+8,before.cost+8,kMaterialsBegin-8),"currency and runes unchanged");
    }
    Swap done{};
    FakeCost none(kStone2,1,0);Check(!SwapMaterial(none.cost,Bag{0,0,1},done),"no material");
    FakeCost two(kStone2,1,2);Check(!SwapMaterial(two.cost,Bag{0,0,1},done)&&two.Id()==kStone2,"two materials untouched");
}
// Two ancient stones: blue -> purple -> gold, each step asks for one.
void BlueToGold() {
    Bag bag{0,0,2};
    const uint32_t steps[]={kStone2,kAncient};
    for(const uint32_t step:steps){
        FakeCost f(step,1);Swap done{};(void)SwapMaterial(f.cost,bag,done);
        Check(f.Id()==kAncient&&f.Need()==1&&bag.ancient>=1,"step can be paid");
        --bag.ancient;
    }
    Check(bag.ancient==0,"two stones spent");
}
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
    uint32_t U32(uintptr_t rva) const {uint32_t v{};const uint8_t* p=At(rva);Check(p!=nullptr,"rva in file");std::memcpy(&v,p,4);return v;}
};
void RealExe(const char* path) {
    Exe exe(path);
    Check(exe.nt->FileHeader.TimeDateStamp==kTimestamp&&exe.nt->OptionalHeader.SizeOfImage==kImageSize,"supported exe");
    Check(SitesMatch([&](uintptr_t rva){return exe.At(rva);}),"all sites match the game");
    for(const uintptr_t site:{kCostRva,kCountRva,kFilterRva,kDrawRva}){
        std::vector<uint8_t> moved;
        Check(!SitesMatch([&](uintptr_t rva)->const uint8_t*{
            if(rva!=site)return exe.At(rva);
            moved.assign(exe.At(rva),exe.At(rva)+64);moved[2]^=1;return moved.data();}),"a changed site is refused");
    }
    // the list filter calls the hooked builder, and is its only direct caller
    const uintptr_t call=kFilterRva+sizeof(kFilterBytes)-5;
    Check(call==0x9842ba&&call+5+static_cast<int32_t>(exe.U32(call+1))==kCostRva,"list filter calls the cost builder");
    int callers=0;
    for(unsigned i=0;i<exe.count;++i){
        const auto& s=exe.sections[i];if(!(s.Characteristics&IMAGE_SCN_MEM_EXECUTE))continue;
        const uint8_t* p=exe.file.data()+s.PointerToRawData;
        for(uint32_t k=0;k+5<=s.SizeOfRawData;++k)if(p[k]==0xe8||p[k]==0xe9){
            int32_t rel;std::memcpy(&rel,p+k+1,4);
            if(static_cast<int64_t>(s.VirtualAddress)+k+5+rel==static_cast<int64_t>(kCostRva))++callers;
        }
    }
    Check(callers==1,"one direct caller");
    // material vtable 0x2C3C218 holds the draw method 0x8EF6E0, which reads the id written here
    uint64_t draw=0;bool found=false;
    for(int i=0;i<4;++i){std::memcpy(&draw,exe.At(0x2c3c218+i*8),8);if(draw==0x140000000ull+0x8ef6e0)found=true;}
    Check(found,"material draw method in its vtable");
}
}
int main(int argc,char** argv) {
    Check(argc==2,"usage: AncientStoneTests nightreign.exe");
    Decisions();BlueToGold();RealExe(argv[1]);
    std::printf("ANCIENTSTONE_SELF_TEST_PASS checks=%d\n",checks);return 0;
}
#endif
