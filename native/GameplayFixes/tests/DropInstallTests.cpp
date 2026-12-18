// Exercise the production installer against owned, non-executable game memory.
// The two RF fixtures are mapped without imports or DllMain; no RF handler,
// RequestHook, game function, worker thread, inventory or network is executed.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <vector>

namespace drop_install_fixture {
HMODULE ownedImage{},selectedRf{};
unsigned sleepCalls{},badSleepArguments{},gameQueries{},rfQueries{},unexpectedQueries{};

HMODULE WINAPI ModuleHandle(LPCWSTR name) noexcept {
    if(!name){++gameQueries;return ownedImage;}
    if(_wcsicmp(name,L"RevenantFix.dll")==0){++rfQueries;return selectedRf;}
    if(_wcsicmp(name,L"nrsc.dll")==0)return nullptr;
    ++unexpectedQueries;return nullptr;
}
void WINAPI SleepWithoutWaiting(DWORD milliseconds) noexcept {
    ++sleepCalls;if(milliseconds!=50)++badSleepArguments;
}
}

// Include Windows first so these macros replace production call sites only.
// RevenantCompatibility.cpp is linked normally and uses the real loaded images.
#define GetModuleHandleW drop_install_fixture::ModuleHandle
#define Sleep drop_install_fixture::SleepWithoutWaiting
#include "../modules/weapon/WeaponDropRepair.cpp"
#undef Sleep
#undef GetModuleHandleW

namespace drop_install_fixture {
// Include every checked span, including remote guards beyond the discard entry.
constexpr std::size_t ImageBytes=[] {
    std::size_t end=0x590000;
    for(const auto& guard:drop_abi::guards)
        end=std::max(end,guard.rva+guard.size);
    return (end+0xfff)&~std::size_t(0xfff);
}();
constexpr std::uintptr_t DiscardEntryRva=0x575810;
constexpr std::uintptr_t DestinationRva=DiscardEntryRva+6;
constexpr std::uintptr_t RfHandlerRva=0x38220;
constexpr std::size_t RfJumpBytes=24;
unsigned checks{};

void Check(bool ok,const char* name,const char* detail) {
    ++checks;if(!ok){
        std::fprintf(stderr,"DROP_INSTALL_FAIL case=%s detail=%s error=%lu\n",name,detail,GetLastError());
        std::exit(1);
    }
}
void __fastcall NeverExecute(void*,U32) {
    Check(false,"execution_boundary","test must never invoke a request or RF handler");
}
const IMAGE_NT_HEADERS64* Headers(HMODULE module) {
    const auto base=reinterpret_cast<std::uintptr_t>(module);
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    return reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
}
const IMAGE_SECTION_HEADER* TextSection(HMODULE module) {
    const auto* nt=Headers(module);
    const auto* section=reinterpret_cast<const IMAGE_SECTION_HEADER*>(
        reinterpret_cast<const unsigned char*>(&nt->OptionalHeader)+nt->FileHeader.SizeOfOptionalHeader);
    constexpr unsigned char textName[8]={'.','t','e','x','t',0,0,0};
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i)
        if(std::memcmp(section[i].Name,textName,sizeof(textName))==0)return section+i;
    return nullptr;
}
void VerifyMutation(HMODULE original,HMODULE mutated) {
    const auto* first=Headers(original);const auto* second=Headers(mutated);
    Check(first->FileHeader.TimeDateStamp==second->FileHeader.TimeDateStamp&&
          first->OptionalHeader.SizeOfImage==second->OptionalHeader.SizeOfImage,
          "fixtures","text mutation retains original PE timestamp and image size");
    const auto* a=TextSection(original);const auto* b=TextSection(mutated);
    Check(a&&b&&a->VirtualAddress==b->VirtualAddress&&a->SizeOfRawData==b->SizeOfRawData&&
          a->Misc.VirtualSize==b->Misc.VirtualSize&&a->SizeOfRawData>0,
          "fixtures","both mapped images expose the same text section");
    const auto* x=reinterpret_cast<const unsigned char*>(original)+a->VirtualAddress;
    const auto* y=reinterpret_cast<const unsigned char*>(mutated)+b->VirtualAddress;
    std::size_t differences=0;
    for(std::size_t i=0;i<a->SizeOfRawData;++i)if(x[i]!=y[i])++differences;
    Check(differences==1,"fixtures","mutated RF differs in exactly one loaded text byte");
    Check(RfHandlerRva>=a->VirtualAddress&&
          RfHandlerRva<std::uintptr_t(a->VirtualAddress)+a->SizeOfRawData,
          "fixtures","recorded RF discard handler lies inside the genuine text section");
}
std::vector<unsigned char> Snapshot() {
    const auto* begin=reinterpret_cast<const unsigned char*>(ownedImage);
    return {begin,begin+ImageBytes};
}
void Reset(HMODULE rf,std::uintptr_t target) {
    selectedRf=rf;sleepCalls=badSleepArguments=gameQueries=rfQueries=unexpectedQueries=0;
    game=0;state={};forwardRequest=&NeverExecute;
    // Suppress production file logging without replacing the logger or executing
    // a DLL entry point. GetModuleFileNameW rejects this non-module handle.
    self=reinterpret_cast<HMODULE>(std::uintptr_t(1));
    auto* image=reinterpret_cast<unsigned char*>(ownedImage);
    std::memset(image,0xcc,ImageBytes);
    for(const auto& guard:drop_abi::guards){
        Check(guard.rva<=ImageBytes&&guard.size<=ImageBytes-guard.rva,
              "fixture_setup","production ABI guard fits inside owned image");
        std::memcpy(image+guard.rva,guard.bytes,guard.size);
    }
    auto* jump=image+DiscardEntryRva;
    std::memset(jump,0x90,RfJumpBytes);
    constexpr unsigned char indirect[]={0xff,0x25,0,0,0,0};
    std::memcpy(jump,indirect,sizeof(indirect));
    std::memcpy(jump+sizeof(indirect),&target,sizeof(target));
}
void Rejected(const char* name,unsigned expectedSleeps,unsigned expectedRfQueries) {
    const auto before=Snapshot();const Request previous=forwardRequest;
    Check(Initialize(nullptr)==0,name,"production installer returned without running a worker");
    Check(std::memcmp(ownedImage,before.data(),before.size())==0,name,"entire owned image remains byte-identical");
    Check(forwardRequest==previous,name,"rejection preserves original forwarding pointer");
    Check(sleepCalls==expectedSleeps&&badSleepArguments==0,name,"all retry sleeps are counted without blocking");
    Check(gameQueries==1&&rfQueries==expectedRfQueries&&unexpectedQueries==0,
          name,"installer resolves only the fixture game and selected RF image");
}
}

int wmain(int argc,wchar_t** argv) {
    using namespace drop_install_fixture;
    Check(argc==3,"arguments","current 4835 RF and an unlisted one-byte text variant supplied");
    // These flags do not resolve imports and do not call either RF DllMain.
    const HMODULE currentRf=LoadLibraryExW(argv[1],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    const HMODULE mutatedRf=LoadLibraryExW(argv[2],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    Check(currentRf&&mutatedRf&&currentRf!=mutatedRf,"fixtures","two separate real RF images mapped without initialization");
    VerifyMutation(currentRf,mutatedRf);
    ownedImage=reinterpret_cast<HMODULE>(VirtualAlloc(nullptr,ImageBytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    Check(ownedImage!=nullptr,"fixture_setup","owned game image is writable and non-executable");

    const auto handler=reinterpret_cast<std::uintptr_t>(currentRf)+RfHandlerRva;
    Reset(currentRf,handler);
    auto expected=Snapshot();const auto replacement=reinterpret_cast<std::uintptr_t>(&RequestHook);
    std::memcpy(expected.data()+DestinationRva,&replacement,sizeof(replacement));
    Check(Initialize(nullptr)==0,"known_current_rf","production installer completes on the supported current RF");
    Check(std::memcmp(ownedImage,expected.data(),expected.size())==0,
          "known_current_rf","only the eight destination bytes at game+575816 change; jump and NOP tail stay intact");
    Check(forwardRequest==reinterpret_cast<Request>(handler),
          "known_current_rf","forwarding pointer retains the actual mapped RF discard handler");
    Check(sleepCalls==0&&gameQueries==1&&rfQueries==1&&unexpectedQueries==0,
          "known_current_rf","known RF installs immediately without any retry wait");
    // Do not call RequestHook here: its saved original is real, uninitialized RF
    // code. Ordinary forwarding is already covered by DropRuntimeTests.cpp.

    // No RF file-identity binding: an RF image with different code still
    // installs as long as its own discard hook owns the game entry.
    const auto mutatedHandler=reinterpret_cast<std::uintptr_t>(mutatedRf)+RfHandlerRva;
    Reset(mutatedRf,mutatedHandler);
    expected=Snapshot();std::memcpy(expected.data()+DestinationRva,&replacement,sizeof(replacement));
    Check(Initialize(nullptr)==0&&std::memcmp(ownedImage,expected.data(),expected.size())==0,
          "unlisted_rf","an RF build outside the identity list installs with the same eight-byte change");
    Check(forwardRequest==reinterpret_cast<Request>(mutatedHandler)&&sleepCalls==0&&rfQueries==1&&unexpectedQueries==0,
          "unlisted_rf","forwarding keeps that RF's own handler without waiting");

    Reset(nullptr,handler);
    Rejected("missing_rf",600,600);

    Reset(currentRf,reinterpret_cast<std::uintptr_t>(currentRf)+Headers(currentRf)->OptionalHeader.SizeOfImage);
    Rejected("target_outside_rf",0,1);

    Reset(currentRf,handler);
    reinterpret_cast<unsigned char*>(ownedImage)[DiscardEntryRva]=0xe9;
    Rejected("wrong_jump_opcode",600,600);

    Reset(currentRf,handler);
    reinterpret_cast<unsigned char*>(ownedImage)[DiscardEntryRva+2]=1;
    Rejected("wrong_indirect_displacement",600,600);

    Reset(currentRf,handler);
    reinterpret_cast<unsigned char*>(ownedImage)[drop_abi::guards[0].rva]^=1;
    Rejected("native_abi_mismatch",0,0);

    forwardRequest=nullptr;game=0;selectedRf=nullptr;
    Check(VirtualFree(ownedImage,0,MEM_RELEASE)!=FALSE,"cleanup","owned game image released");ownedImage=nullptr;
    Check(FreeLibrary(mutatedRf)&&FreeLibrary(currentRf),"cleanup","uninitialized RF mappings released");
    std::printf("DROP_INSTALL_PASS checks=%u real_rf_images=2 unlisted_rf_accepted=1 production_initialize=1 destination_bytes=8 mocked_sleep=1 rf_dllmain_executed=0 rf_handler_executed=0 NOT_GAMEPLAY\n",checks);
}
