#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include "guard_memory.hpp"
extern "C" long long RunGuardHarness(void*,void*);
extern "C" void HarnessPresent();
extern "C" void HarnessMissing();
namespace {
int checks=0;
void Require(bool ok,const char* name){++checks;if(!ok){std::printf("FAIL %s\n",name);ExitProcess(1);}std::printf("PASS %s\n",name);}
bool OriginalRaisesNull(void* code) {
    __try {RunGuardHarness(code,nullptr);}
    __except(GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
    return false;
}
// Offline check against the supported executable on disk: image identity, the
// three byte contexts of every site, and the consumer's own unwind codes.
bool ExecutableSitesMatch(const char* path) {
    using namespace entity_guard;
    HMODULE mapped=LoadLibraryExA(path,nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if(!mapped)return false;
    const auto* image=reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(mapped)&~static_cast<std::uintptr_t>(3));
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    bool ok=nt->FileHeader.TimeDateStamp==kImageTimestamp && nt->OptionalHeader.SizeOfImage==kImageSize;
    const auto& directory=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    const auto* functions=reinterpret_cast<const RUNTIME_FUNCTION*>(image+directory.VirtualAddress);
    const auto count=directory.Size/sizeof(RUNTIME_FUNCTION);
    for(const auto& site:kSites){
        ok=ok && !std::memcmp(image+site.siteRva,kOriginal,sizeof(kOriginal)) && !std::memcmp(image+site.lookupRva,site.lookupContext,sizeof(site.lookupContext)) && !std::memcmp(image+site.continueRva,kContinuation,sizeof(kContinuation));
        const RUNTIME_FUNCTION* owner=nullptr;
        for(std::size_t i=0;i<count;++i)if(functions[i].BeginAddress<=site.siteRva && site.siteRva<functions[i].EndAddress){owner=&functions[i];break;}
        std::uint8_t expected[8]{};
        ok=ok && owner && BuildUnwind(site.frameAlloc,expected);
        if(!ok)break;
        const auto* info=image+owner->UnwindData;
        // Consumer unwind codes are [alloc frameAlloc][push rbx]; offsets differ
        // because the thunk has no prolog, so only the operations are compared.
        ok=info[2]==2 && info[5]==expected[5] && info[7]==expected[7];
        std::printf("SITE 0x%x packet=0x%02x consumer=0x%lx unwind=%02x%02x%02x%02x %s\n",site.siteRva,site.packet,owner->BeginAddress,info[4],info[5],info[6],info[7],ok?"match":"MISMATCH");
    }
    FreeLibrary(mapped);
    return ok;
}
}
int main(int argc,char** argv) {
    using namespace entity_guard;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    Require(argc>=2 && std::strcmp(argv[1],"0x0")==0,"saved_crash_lookup_result_is_null");
    if(argc>=3)Require(ExecutableSitesMatch(argv[2]),"every_site_matches_supported_executable");
    Require(kSiteCount==2 && kSites[0].siteRva==0x41c8bc && kSites[1].siteRva==0x4473bc,"site_table");
    auto* memory=AllocateNear(reinterpret_cast<std::uintptr_t>(&HarnessPresent));
    Require(memory!=nullptr,"nearby_memory");
    const auto address=reinterpret_cast<std::uintptr_t>(memory);
    auto* counts=reinterpret_cast<Counters*>(memory+kPage);
    Code code{};
    Require(BuildCode(address,reinterpret_cast<std::uintptr_t>(&HarnessMissing),reinterpret_cast<std::uintptr_t>(&HarnessPresent),reinterpret_cast<std::uintptr_t>(counts),code),"same_codegen_as_runtime");
    std::memcpy(memory,code.bytes,code.size);
    auto* original=memory+0x100;
    std::memcpy(original,kOriginal,sizeof(kOriginal));
    original[sizeof(kOriginal)]=0xe9;std::int32_t displacement{};
    Require(Relative32(address+0x100+sizeof(kOriginal)+5,reinterpret_cast<std::uintptr_t>(&HarnessPresent),displacement),"original_continuation_range");
    std::memcpy(original+sizeof(kOriginal)+1,&displacement,4);
    const std::uint8_t testUnwind[]={1,0,2,0,0,0x32,0,0x30};
    std::uint8_t runtimeUnwind[kSiteCount][8]{};
    for(std::size_t i=0;i<kSiteCount;++i)Require(BuildUnwind(kSites[i].frameAlloc,runtimeUnwind[i]),"site_unwind_codes");
    const std::uint8_t legacyUnwind[]={1,0,2,0,0,0x92,0,0x30};
    Require(!std::memcmp(runtimeUnwind[0],legacyUnwind,8),"first_site_unwind_unchanged_from_1_0_0");
    std::uint8_t probe[8]{};Require(!BuildUnwind(0x88,probe) && !BuildUnwind(0x4c,probe),"unencodable_frame_refused");
    std::memcpy(memory+0x200,testUnwind,8);
    for(std::size_t i=0;i<kSiteCount;++i)std::memcpy(memory+0x220+i*0x10,runtimeUnwind[i],8);
    RUNTIME_FUNCTION functions[2]={{0,static_cast<DWORD>(code.size),0x200},{0x100,0x10e,0x200}};
    Require(ProtectCode(memory),"code_rx_data_rw");
    Require(RtlAddFunctionTable(functions,2,address)!=0,"fixture_unwind_registration");
    Require(OriginalRaisesNull(original),"unmodified_instructions_reproduce_access_violation");
    Require(RunGuardHarness(memory,nullptr)==0,"captured_null_goes_to_next_packet_without_exception");
    std::uint64_t entities[6]={0x11110001,0x22220002,0x33330003,0x44440004,0x55550005,0x66660006};
    for(int i=0;i<6;++i)Require(RunGuardHarness(memory,&entities[i])==1,"valid_entity_original_register_contract");
    Require(RunGuardHarness(memory,nullptr)==0 && RunGuardHarness(memory,&entities[3])==1,"missing_then_fourth_player_processed");
    Require(RunGuardHarness(memory,&entities[3])==1 && RunGuardHarness(memory,nullptr)==0 && RunGuardHarness(memory,&entities[3])==1,"entity_teardown_then_recreated");
    const auto missingBefore=counts->missing,presentBefore=counts->present;
    bool stress=true;
    for(int i=0;i<100000;++i){stress=stress && RunGuardHarness(memory,(i%7==0)?nullptr:&entities[i%6])==((i%7==0)?0:1);}
    Require(stress,"100000_mixed_missing_and_live_references");
    Require(counts->missing-missingBefore==14286 && counts->present-presentBefore==85714,"exact_drop_and_pass_counters");
    std::uint8_t patch[sizeof(kOriginal)]{};
    Require(BuildPatch(address+0x800,address,patch),"patch_plan_relative_jump");
    std::int32_t patchDelta{};std::memcpy(&patchDelta,patch+1,4);
    Require(address+0x800+5+patchDelta==address && patch[0]==0xe9 && patch[8]==0x90,"patch_target_and_padding");
    Require(!BuildPatch(address,address+0x80000005ULL,patch),"out_of_range_patch_refused");
    Code refused{};Require(!BuildCode(address,address+0x80000100ULL,address,address+4096,refused),"out_of_range_consumer_branch_refused");
    Require(std::memcmp(code.bytes+code.presentOffset+8,kOriginal,sizeof(kOriginal))==0,"valid_path_replays_all_original_instructions");
    for(std::size_t i=0;i<kSiteCount;++i){
        const std::size_t slot=kSites[i].frameAlloc/8;
        alignas(16) std::uint64_t stack[32]{};
        stack[slot]=0x1234567812345678ULL;stack[slot+1]=reinterpret_cast<DWORD64>(&HarnessPresent);
        CONTEXT context{};context.ContextFlags=CONTEXT_FULL;context.Rsp=reinterpret_cast<DWORD64>(stack);context.Rip=address+code.presentOffset;context.Rbx=0x99;
        RUNTIME_FUNCTION runtimeFunction{0,static_cast<DWORD>(code.size),static_cast<DWORD>(0x220+i*0x10)};PVOID handler{};DWORD64 establisher{};
        RtlVirtualUnwind(UNW_FLAG_NHANDLER,address,context.Rip,&runtimeFunction,&context,&handler,&establisher,nullptr);
        Require(context.Rbx==stack[slot] && context.Rip==stack[slot+1] && context.Rsp==reinterpret_cast<DWORD64>(stack)+kSites[i].frameAlloc+16,"runtime_thunk_inherits_consumer_frame_correctly");
    }
    MEMORY_BASIC_INFORMATION text{},data{};VirtualQuery(memory,&text,sizeof(text));VirtualQuery(counts,&data,sizeof(data));
    Require(text.Protect==PAGE_EXECUTE_READ && data.Protect==PAGE_READWRITE,"no_permanent_writable_executable_allocation");
    Require(RtlDeleteFunctionTable(functions)!=0,"fixture_unwind_cleanup");
    VirtualFree(memory,0,MEM_RELEASE);
    std::printf("SUMMARY checks=%d passed=%d failed=0 gameplay_validated=false\n",checks,checks);return 0;
}
