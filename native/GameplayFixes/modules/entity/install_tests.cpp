// Runs the real installer against nightreign.exe mapped as an image (never
// started). Usage: install_tests <nightreign.exe> full|conflict
// "conflict" pre-occupies the 0x72 site to check that the 0x2b site still installs.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include "guard_memory.hpp"
extern "C" int EntityGuardInstallForTest(void* image,std::uint8_t** block);
extern "C" int QueryEntityReferenceGuard(long long* missing,long long* present);
namespace {
int checks=0;
void Require(bool ok,const char* name){++checks;if(!ok){std::printf("FAIL %s\n",name);ExitProcess(1);}std::printf("PASS %s\n",name);}
std::string ReadLog() {
    char path[MAX_PATH]{};GetModuleFileNameA(nullptr,path,MAX_PATH);
    std::strcpy(std::strrchr(path,'\\')+1,"NightreignEntityReferenceGuard.log");
    std::string text;FILE* file{};
    if(fopen_s(&file,path,"rb")==0 && file){char buffer[4096];std::size_t n;while((n=fread(buffer,1,sizeof(buffer),file))>0)text.append(buffer,n);fclose(file);}
    return text;
}
bool PatchedToThunk(const std::uint8_t* image,const entity_guard::Site& site,const std::uint8_t* thunk) {
    const auto* at=image+site.siteRva;std::int32_t rel{};std::memcpy(&rel,at+1,4);
    return at[0]==0xe9 && at+5+rel==thunk && at[5]==0x90 && at[6]==0x90 && at[7]==0x90 && at[8]==0x90;
}
}
int main(int argc,char** argv) {
    using namespace entity_guard;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    Require(argc==3 && (!std::strcmp(argv[2],"full") || !std::strcmp(argv[2],"conflict")),"arguments");
    const bool conflict=!std::strcmp(argv[2],"conflict");
    auto* image=reinterpret_cast<std::uint8_t*>(LoadLibraryExA(argv[1],nullptr,DONT_RESOLVE_DLL_REFERENCES));
    Require(image!=nullptr,"supported_executable_mapped_as_image");
    if(conflict){
        DWORD old{};Require(VirtualProtect(image+kSites[1].siteRva,1,PAGE_EXECUTE_READWRITE,&old)!=0,"occupy_protect");
        image[kSites[1].siteRva]=0xcc;VirtualProtect(image+kSites[1].siteRva,1,old,&old);
    }
    std::uint8_t* block{};
    Require(EntityGuardInstallForTest(image,&block)==1 && block!=nullptr,"installer_reports_success");
    const auto log=ReadLog();
    for(std::size_t i=0;i<kSiteCount;++i){
        const auto& site=kSites[i];
        const bool expected=!(conflict && i==1);
        auto* thunk=block+i*kCodeStride;
        char enabled[128]{};std::snprintf(enabled,sizeof(enabled),"ENABLED nullable_entity_receive_guard site=0x%x missing=0 present=0 startup_only=1 packet=0x%02x",site.siteRva,site.packet);
        char refused[128]{};std::snprintf(refused,sizeof(refused),"REFUSED signature_or_owner_conflict site=0x%x",site.siteRva);
        if(!expected){
            Require(image[site.siteRva]==0xcc && !std::memcmp(image+site.siteRva+1,kOriginal+1,sizeof(kOriginal)-1),"occupied_site_left_untouched");
            Require(log.find(refused)!=std::string::npos && log.find(enabled)==std::string::npos,"occupied_site_logged_as_refused");
            Require(RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(thunk+5),nullptr,nullptr)==nullptr,"no_unwind_entry_for_refused_site");
            continue;
        }
        Require(PatchedToThunk(image,site,thunk),"site_jumps_to_its_own_thunk");
        Code code{};
        Require(BuildCode(reinterpret_cast<std::uintptr_t>(thunk),reinterpret_cast<std::uintptr_t>(image+site.nextPacketRva),reinterpret_cast<std::uintptr_t>(image+site.continueRva),reinterpret_cast<std::uintptr_t>(reinterpret_cast<Counters*>(block+kPage)+i),code) && !std::memcmp(thunk,code.bytes,code.size),"thunk_targets_this_sites_next_packet_and_continuation");
        Require(!std::memcmp(image+site.continueRva,kContinuation,sizeof(kContinuation)) && !std::memcmp(image+site.lookupRva,site.lookupContext,sizeof(site.lookupContext)),"surrounding_game_code_unchanged");
        DWORD64 base{};const auto* function=RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(thunk+code.presentOffset),&base,nullptr);
        std::uint8_t unwind[8]{};BuildUnwind(site.frameAlloc,unwind);
        Require(function && base==reinterpret_cast<DWORD64>(block) && function->BeginAddress==i*kCodeStride && function->EndAddress==i*kCodeStride+code.size && !std::memcmp(block+function->UnwindData,unwind,8),"thunk_unwind_registered_with_consumer_frame");
        Require(log.find(enabled)!=std::string::npos,"site_logged_enabled");
    }
    MEMORY_BASIC_INFORMATION text{},data{};VirtualQuery(block,&text,sizeof(text));VirtualQuery(block+kPage,&data,sizeof(data));
    Require(text.Protect==PAGE_EXECUTE_READ && data.Protect==PAGE_READWRITE,"code_rx_counters_rw");
    long long missing=-1,present=-1;
    Require(QueryEntityReferenceGuard(&missing,&present)==1 && missing==0 && present==0,"query_export_sums_installed_sites");
    std::printf("SUMMARY mode=%s checks=%d passed=%d failed=0 game_started=false\n",argv[2],checks,checks);
    return 0;
}
