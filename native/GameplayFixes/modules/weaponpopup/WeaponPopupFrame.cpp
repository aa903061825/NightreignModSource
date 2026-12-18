// Weapon detail popup: the 5 ERR melee catalysts (HKS NRMeleeCatalystIsCatalystKind = EquipParamWeapon
// spAtkcategory 168/169/174/179/187) open the catalyst frame of 01_121_itemsummary_weapon, whose list has the second spell row
// (Item_3_0/Item_3_1). Only the frame changes: the layout block, every property value, sorting and filters keep the menu
// item's own class. The regulation adds Item_0_0_A=3200 / Item_0_0_B=0 / Item_3_0=3311 / Item_3_1=3301 to the melee blocks
// 501xx/511xx/521xx; ordinary melee weapons stay on the melee frame, which has none of those paths, so they are skipped.
// Static RE of nightreign.exe 9545e873 (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600), evidence in

//  - Menu item class: classifier 0x1408B8440 stores it at item+0x60; getter 0x1408BA310 = {*out=item[0x60]; return out}.
//    Weapons: weaponCategory 8 -> 0xC/0xD/0xE (enableMagic) or 0xF/0x10/0x11 (enableMiracle); melee -> 6/7/8 (same order).
//  - Popup view: 0x14099FDF6 CALL 0x8BA310(item=r15,&local) -> 0x8BE3F0 class entry -> [+0x18] = frame of "_/Status".
//    The layout block is picked separately at 0x14099FF77 (second getter call), untouched here.
// p1 redirected only 0x99FDF6: in game the equipment hover popup never reached it (melee_asked=0). p2 redirects
// every "getter -> 0x8BE3F0 class entry" pair (5 sites: 0x7DF9DB / 0x85A573 popup creation with the entry's first 16
// bytes, 0x8C3D05 item -> entry helper, 0x99FDF6 view ctor frame, 0x9B91FC view entry check) to a near stub that jumps to
// PopupClass: same contract as the getter, and for the 5 weapons with a melee class 6..8 it returns the matching catalyst
// class (+6 with enableMagic, else +9). The other ~55 getter reads (layout pick 0x99FF77, sorting, filters) stay native.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <intrin.h>

namespace {
uintptr_t gameBase=0;
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
// each site: CALL 0x8BA310 (rcx = menu item, rdx = out); MOV RCX,RAX; CALL 0x8BE3F0 - checked at install
constexpr uintptr_t kSites[]={0x7df9db,0x85a573,0x8c3d05,0x99fdf6,0x9b91fc};
constexpr size_t kSiteCount=sizeof(kSites)/sizeof(kSites[0]);
constexpr uintptr_t kGetterRva=0x8ba310,kEntryRva=0x8be3f0;
size_t SiteOf(uintptr_t ret) noexcept;
constexpr uint8_t kGetterBytes[]={0x8b,0x41,0x60,0x89,0x02,0x48,0x8b,0xc2,0xc3};
constexpr uintptr_t kItemClass=0x60,kItemId=0x54;
// EquipParamWeapon row lookup (same native pair as GF homing WeaponMaster.h / Core WeaponSell.h: wrap init 0xEA9A60,
// find 0xEA7FC0, row at wrap+8; drops +N digits).
constexpr uintptr_t kRowRva=0xea7fc0;constexpr uint8_t kRowBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48};
constexpr uintptr_t kWrapRva=0xea9a60;constexpr uint8_t kWrapBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57};
// EquipParamWeapon (NR paramdef): spAtkcategory u16 +0xEE (values past 255 exist: 942/947/955 share the low byte of
// 174/179/187), enableMagic +0x105 bit7
constexpr uintptr_t kWepKind=0xee,kWepMagicByte=0x105;
constexpr uint8_t kWepMagicBit=0x80;
constexpr uint16_t kKinds[]={168,169,174,179,187};

using WrapFn=void(__fastcall*)(void*,int);
using RowFn=void(__fastcall*)(void*,int);
WrapFn wrapInit=nullptr;RowFn findRow=nullptr;
volatile LONG calls[kSiteCount]{},asked[kSiteCount]{},switched[kSiteCount]{},faults=0,lastWeapon=-1,lastClass=-1;

bool IsCatalystKind(uint16_t kind) noexcept {
    for(const uint16_t k:kKinds)if(k==kind)return true;
    return false;
}
// Pure decision: melee class 6..8 of a catalyst-kind weapon -> catalyst class; anything else unchanged.
int PopupClassFor(int cls,bool kind,bool magic) noexcept {
    if(!kind||cls<6||cls>8)return cls;
    return cls+(magic?6:9);
}

#ifndef WEAPONPOPUP_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
const uint8_t* WeaponRow(int id) {   // not noexcept: a fault must reach the caller's __except
    alignas(8) uint8_t w[0x40]{};
    *reinterpret_cast<int*>(w)=-1;*reinterpret_cast<int*>(w+0x10)=-1;*reinterpret_cast<int*>(w+0x18)=-1;
    wrapInit(w+0x18,-1);findRow(w,id);
    return *reinterpret_cast<const uint8_t**>(w+8);
}
int Decide(const uint8_t* item,size_t site) noexcept {
    const int cls=*reinterpret_cast<const int*>(item+kItemClass);
    InterlockedIncrement(&calls[site]);
    if(cls<6||cls>8)return cls;
    InterlockedIncrement(&asked[site]);
    __try{
        const uint32_t id=*reinterpret_cast<const uint32_t*>(item+kItemId);
        if(id&0xf0000000u)return cls;                 // not a weapon
        const uint8_t* row=WeaponRow(static_cast<int>(id));
        if(!row)return cls;
        const int out=PopupClassFor(cls,IsCatalystKind(*reinterpret_cast<const uint16_t*>(row+kWepKind)),(row[kWepMagicByte]&kWepMagicBit)!=0);
        if(out!=cls){InterlockedIncrement(&switched[site]);InterlockedExchange(&lastWeapon,static_cast<LONG>(id));InterlockedExchange(&lastClass,out);}
        return out;
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);return cls;}
}
// Called in place of 0x8BA310 at the 5 sites: rcx = menu item, rdx = out. The return address tells the site.
int* __fastcall PopupClass(const uint8_t* item,int* out) noexcept {
    const size_t site=SiteOf(reinterpret_cast<uintptr_t>(_ReturnAddress()));
    *out=site<kSiteCount?Decide(item,site):*reinterpret_cast<const int*>(item+kItemClass);
    return out;
}
DWORD WINAPI Control(void*) {
    LONG last=-1;
    for(;;){
        Sleep(5000);
        LONG sum=faults;
        for(size_t i=0;i<kSiteCount;++i)sum+=calls[i]+asked[i]+switched[i];
        if(sum==last)continue;
        last=sum;
        // per site: calls/melee/switched
        char line[320]{};
        int n=sprintf_s(line,"POPUP");
        for(size_t i=0;i<kSiteCount;++i)
            n+=sprintf_s(line+n,sizeof(line)-n,"|%X=%ld/%ld/%ld",static_cast<unsigned>(kSites[i]),static_cast<long>(calls[i]),
                         static_cast<long>(asked[i]),static_cast<long>(switched[i]));
        sprintf_s(line+n,sizeof(line)-n,"|faults=%ld|last_weapon=%ld|last_class=%ld",static_cast<long>(faults),
                  static_cast<long>(lastWeapon),static_cast<long>(lastClass));
        ModuleLog(line);
    }
}
template<size_t N> bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<const void*>(gameBase+rva),bytes,N)==0;
}
#endif
int64_t CallTarget(const uint8_t* p) noexcept {   // p = E8 rel32
    int32_t rel{};memcpy(&rel,p+1,4);
    return static_cast<int64_t>(reinterpret_cast<uintptr_t>(p))+5+rel;
}
// CALL getter; MOV RCX,RAX; CALL class entry
bool SiteOk(uintptr_t rva) noexcept {
    const uint8_t* p=reinterpret_cast<const uint8_t*>(gameBase+rva);
    return p[0]==0xe8&&CallTarget(p)==static_cast<int64_t>(gameBase+kGetterRva)&&p[5]==0x48&&p[6]==0x8b&&p[7]==0xc8&&
           p[8]==0xe8&&CallTarget(p+8)==static_cast<int64_t>(gameBase+kEntryRva);
}
size_t SiteOf(uintptr_t ret) noexcept {
    for(size_t i=0;i<kSiteCount;++i)if(ret==gameBase+kSites[i]+5)return i;
    return kSiteCount;
}
#ifndef WEAPONPOPUP_SELF_TEST
// Executable page within rel32 reach of the call site (scan free regions below, then above, the image).
uint8_t* NearPage(uintptr_t target) noexcept {
    SYSTEM_INFO si{};GetSystemInfo(&si);
    const uintptr_t gran=si.dwAllocationGranularity,span=0x70000000;
    const uintptr_t lo=target>span?target-span:gran,hi=target+span;
    for(int dir=0;dir<2;++dir){
        uintptr_t a=dir==0?(target&~(gran-1))-gran:((target+gran)&~(gran-1));
        while(dir==0?a>lo:a<hi){
            MEMORY_BASIC_INFORMATION mbi{};
            if(!VirtualQuery(reinterpret_cast<void*>(a),&mbi,sizeof(mbi)))break;
            if(mbi.State==MEM_FREE){
                // nearest end of the free region: its top when searching down, its bottom when searching up
                const uintptr_t base=reinterpret_cast<uintptr_t>(mbi.BaseAddress),end=base+mbi.RegionSize;
                const uintptr_t start=dir==0?((end-si.dwPageSize)&~(gran-1)):((base+gran-1)&~(gran-1));
                if(start>=base&&start+si.dwPageSize<=end){
                    if(void* p=VirtualAlloc(reinterpret_cast<void*>(start),si.dwPageSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE))
                        return static_cast<uint8_t*>(p);
                }
            }
            a=dir==0?(reinterpret_cast<uintptr_t>(mbi.AllocationBase?mbi.AllocationBase:mbi.BaseAddress)&~(gran-1))-gran
                    :((reinterpret_cast<uintptr_t>(mbi.BaseAddress)+mbi.RegionSize+gran-1)&~(gran-1));
        }
    }
    return nullptr;
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kGetterRva,kGetterBytes)||!Match(kRowRva,kRowBytes)||!Match(kWrapRva,kWrapBytes)){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    for(const uintptr_t s:kSites)if(!SiteOk(s)){ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;}
    wrapInit=reinterpret_cast<WrapFn>(gameBase+kWrapRva);findRow=reinterpret_cast<RowFn>(gameBase+kRowRva);
    uint8_t* stub=NearPage(gameBase+kSites[0]);
    if(!stub){ModuleLog("NEAR_PAGE_FAILED");return 2;}
    // MOV RAX,imm64; JMP RAX
    const uintptr_t target=reinterpret_cast<uintptr_t>(&PopupClass);
    stub[0]=0x48;stub[1]=0xb8;memcpy(stub+2,&target,8);stub[10]=0xff;stub[11]=0xe0;
    DWORD old{};
    if(!VirtualProtect(stub,0x1000,PAGE_EXECUTE_READ,&old)){ModuleLog("STUB_PROTECT_FAILED",GetLastError());return 3;}
    FlushInstructionCache(GetCurrentProcess(),stub,12);
    int32_t rels[kSiteCount]{};
    for(size_t i=0;i<kSiteCount;++i){   // all in reach before touching any site
        const int64_t rel=static_cast<int64_t>(reinterpret_cast<uintptr_t>(stub))-static_cast<int64_t>(gameBase+kSites[i]+5);
        if(rel<INT32_MIN||rel>INT32_MAX){ModuleLog("STUB_OUT_OF_REACH");return 4;}
        rels[i]=static_cast<int32_t>(rel);
    }
    for(size_t i=0;i<kSiteCount;++i){
        uint8_t* call=reinterpret_cast<uint8_t*>(gameBase+kSites[i]);
        if(!VirtualProtect(call,5,PAGE_EXECUTE_READWRITE,&old)){ModuleLog("SITE_PROTECT_FAILED",GetLastError());return 5;}
        memcpy(call+1,&rels[i],4);
        VirtualProtect(call,5,old,&old);
        FlushInstructionCache(GetCurrentProcess(),call,5);
    }
    char line[192]{};
    sprintf_s(line,"READY_WEAPON_POPUP_FRAME|sites=7DF9DB,85A573,8C3D05,99FDF6,9B91FC|getter=8BA310|kinds=168,169,174,179,187|stub=%p|v=2",
              static_cast<void*>(stub));
    ModuleLog(line);
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
#endif
}

#ifndef WEAPONPOPUP_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);ExitProcess(1);}}
void Run() {
    for(const uint16_t k:kKinds)Check(IsCatalystKind(k),"listed kind");
    Check(!IsCatalystKind(0)&&!IsCatalystKind(167)&&!IsCatalystKind(170)&&!IsCatalystKind(188),"other kinds");
    for(const uint16_t k:kKinds)Check(!IsCatalystKind(static_cast<uint16_t>(k+0x100))&&!IsCatalystKind(static_cast<uint16_t>(k+0x300)),
                                      "same low byte, other kind");
    Check(!IsCatalystKind(942)&&!IsCatalystKind(947)&&!IsCatalystKind(955),"ERR daggers / Storm King's Sword");
    {   // the row read: little-endian u16 at +0xEE
        alignas(8) uint8_t row[0x110]{};
        row[kWepKind]=0xb3;row[kWepKind+1]=0x03;   // 947
        Check(!IsCatalystKind(*reinterpret_cast<const uint16_t*>(row+kWepKind)),"947 row stays melee");
        row[kWepKind+1]=0;                           // 179
        Check(IsCatalystKind(*reinterpret_cast<const uint16_t*>(row+kWepKind)),"179 row is a catalyst kind");
    }
    Check(PopupClassFor(6,true,true)==0xc&&PopupClassFor(7,true,true)==0xd&&PopupClassFor(8,true,true)==0xe,"sorcery catalyst classes");
    Check(PopupClassFor(6,true,false)==0xf&&PopupClassFor(7,true,false)==0x10&&PopupClassFor(8,true,false)==0x11,"incantation catalyst classes");
    Check(PopupClassFor(6,false,true)==6&&PopupClassFor(8,false,false)==8,"ordinary melee unchanged");
    Check(PopupClassFor(5,true,true)==5&&PopupClassFor(9,true,true)==9&&PopupClassFor(0xc,true,true)==0xc&&PopupClassFor(-1,true,true)==-1,
          "non-melee classes unchanged");
    // the 5 sites as bytes from nightreign.exe 9545e873 (rva, 13 bytes); SiteOk accepts them and rejects a moved call
    struct Img {uintptr_t rva;uint8_t b[13];};
    static Img img[]={
        {0x7df9db,{0xe8,0x30,0xa9,0x0d,0x00,0x48,0x8b,0xc8,0xe8,0x08,0xea,0x0d,0x00}},
        {0x85a573,{0xe8,0x98,0xfd,0x05,0x00,0x48,0x8b,0xc8,0xe8,0x70,0x3e,0x06,0x00}},
        {0x8c3d05,{0xe8,0x06,0x66,0xff,0xff,0x48,0x8b,0xc8,0xe8,0xde,0xa6,0xff,0xff}},
        {0x99fdf6,{0xe8,0x15,0xa5,0xf1,0xff,0x48,0x8b,0xc8,0xe8,0xed,0xe5,0xf1,0xff}},
        {0x9b91fc,{0xe8,0x0f,0x11,0xf0,0xff,0x48,0x8b,0xc8,0xe8,0xe7,0x51,0xf0,0xff}}};
    Check(sizeof(img)/sizeof(img[0])==kSiteCount,"one image per site");
    for(size_t i=0;i<kSiteCount;++i){
        Check(img[i].rva==kSites[i],"site order");
        gameBase=reinterpret_cast<uintptr_t>(img[i].b)-img[i].rva;
        Check(SiteOk(img[i].rva),"site = call getter; mov rcx,rax; call entry");
        Check(SiteOf(gameBase+kSites[i]+5)==i,"return address -> site");
        img[i].b[1]^=1;Check(!SiteOk(img[i].rva),"moved call rejected");img[i].b[1]^=1;
        img[i].b[7]^=1;Check(!SiteOk(img[i].rva),"other glue rejected");img[i].b[7]^=1;
    }
    gameBase=0x140000000;
    Check(SiteOf(gameBase+0x99fdf6)==kSiteCount&&SiteOf(0)==kSiteCount,"unknown return address");
    Check(kGetterBytes[2]==kItemClass,"getter reads item+0x60");
}
}
int main() {Run();std::printf("WEAPONPOPUP_SELF_TEST_PASS checks=%d\n",checks);return 0;}
#endif
