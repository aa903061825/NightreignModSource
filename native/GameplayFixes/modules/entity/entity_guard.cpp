#include <windows.h>
#include <cstdio>
#include <cwchar>
#include "guard_memory.hpp"

namespace {
using namespace entity_guard;
HMODULE g_self{};
std::uint8_t* g_block{};
bool g_installed[kSiteCount]{};
Counters* CountersFor(std::size_t index) {
    return g_block?reinterpret_cast<Counters*>(g_block+kPage)+index:nullptr;
}
void WriteLine(const char* line,int n) {
    wchar_t path[32768]{};
    const DWORD length=GetModuleFileNameW(g_self,path,32768);
    if(length==0 || length>=32768)return;
    auto* slash=wcsrchr(path,L'\\');if(!slash)return;
    const auto remaining=32768-static_cast<std::size_t>(slash+1-path);
    if(wcscpy_s(slash+1,remaining,L"NightreignEntityReferenceGuard.log")!=0)return;
    HANDLE file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    DWORD written{};WriteFile(file,line,static_cast<DWORD>(n),&written,nullptr);
    CloseHandle(file);
}
// One line per site. A whole-image refusal names every site it skipped.
void Log(const char* reason,std::size_t index) {
    SYSTEMTIME time{};GetLocalTime(&time);
    const auto& site=kSites[index];
    auto* counts=g_installed[index]?CountersFor(index):nullptr;
    const auto missing=counts?InterlockedCompareExchange64(&counts->missing,0,0):0;
    const auto present=counts?InterlockedCompareExchange64(&counts->present,0,0):0;
    char line[512]{};
    const int n=snprintf(line,sizeof(line),"%04u-%02u-%02u %02u:%02u:%02u pid=%lu version=1.1.0 %s site=0x%x missing=%lld present=%lld startup_only=1 packet=0x%02x\r\n",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond,GetCurrentProcessId(),reason,site.siteRva,missing,present,site.packet);
    if(n>0 && n<static_cast<int>(sizeof(line)))WriteLine(line,n);
}
void LogAll(const char* reason) {for(std::size_t i=0;i<kSiteCount;++i)Log(reason,i);}
bool SiteMatches(const std::uint8_t* game,const Site& site) {
    return !std::memcmp(game+site.siteRva,kOriginal,sizeof(kOriginal)) &&
           !std::memcmp(game+site.lookupRva,site.lookupContext,sizeof(site.lookupContext)) &&
           !std::memcmp(game+site.continueRva,kContinuation,sizeof(kContinuation));
}
bool PatchSite(std::uint8_t* game,const Site& site,const std::uint8_t (&patch)[sizeof(kOriginal)],std::size_t index) {
    DWORD old{};
    if(!VirtualProtect(game+site.siteRva,sizeof(patch),PAGE_EXECUTE_READWRITE,&old)){Log("REFUSED patch_protection",index);return false;}
    // Load this DLL on process startup, before multiplayer use.
    // Do not inject or hot-attach this DLL into an already running game.
    // Recheck immediately before the sole write; never overwrite another owner.
    if(std::memcmp(game+site.siteRva,kOriginal,sizeof(kOriginal))){DWORD ignored{};VirtualProtect(game+site.siteRva,sizeof(patch),old,&ignored);Log("REFUSED concurrent_owner_change",index);return false;}
    std::memcpy(game+site.siteRva,patch,sizeof(patch));
    DWORD ignored{};const BOOL protectedAgain=VirtualProtect(game+site.siteRva,sizeof(patch),old,&ignored);
    const BOOL flushed=FlushInstructionCache(GetCurrentProcess(),game+site.siteRva,sizeof(patch));
    if(!protectedAgain || !flushed){
        DWORD rollbackOld{};
        if(VirtualProtect(game+site.siteRva,sizeof(patch),PAGE_EXECUTE_READWRITE,&rollbackOld)){
            std::memcpy(game+site.siteRva,kOriginal,sizeof(kOriginal));VirtualProtect(game+site.siteRva,sizeof(patch),old,&ignored);FlushInstructionCache(GetCurrentProcess(),game+site.siteRva,sizeof(patch));
        }
        Log("REFUSED patch_finalize",index);return false;
    }
    return true;
}
bool Install(std::uint8_t* game) {
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(game);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<=0 || dos->e_lfanew>4096){LogAll("REFUSED image_header");return false;}
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(game+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64 || nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC || nt->FileHeader.TimeDateStamp!=kImageTimestamp || nt->OptionalHeader.SizeOfImage!=kImageSize){LogAll("REFUSED unsupported_image");return false;}
    // Each site is checked and patched on its own; a conflict at one site
    // leaves the other site's guard in place.
    bool usable[kSiteCount]{};std::size_t usableCount=0;
    for(std::size_t i=0;i<kSiteCount;++i){
        if(SiteMatches(game,kSites[i])){usable[i]=true;++usableCount;}
        else Log("REFUSED signature_or_owner_conflict",i);
    }
    if(!usableCount)return false;
    g_block=AllocateNear(reinterpret_cast<std::uintptr_t>(game+kSites[0].siteRva));
    if(!g_block){LogAll("REFUSED nearby_allocation");return false;}
    std::uint8_t patches[kSiteCount][sizeof(kOriginal)]{};
    RUNTIME_FUNCTION* functions=reinterpret_cast<RUNTIME_FUNCTION*>(g_block+kPage+0x100);
    DWORD functionCount=0;
    for(std::size_t i=0;i<kSiteCount;++i){
        if(!usable[i])continue;
        const auto& site=kSites[i];
        const auto codeOffset=i*kCodeStride,unwindOffset=kUnwindOffset+i*kUnwindStride;
        const auto address=reinterpret_cast<std::uintptr_t>(g_block+codeOffset);
        Code code{};std::uint8_t unwind[8]{};
        if(!BuildCode(address,reinterpret_cast<std::uintptr_t>(game+site.nextPacketRva),reinterpret_cast<std::uintptr_t>(game+site.continueRva),reinterpret_cast<std::uintptr_t>(CountersFor(i)),code) || code.size>kCodeStride ||
           !BuildPatch(reinterpret_cast<std::uintptr_t>(game+site.siteRva),address,patches[i]) || !BuildUnwind(site.frameAlloc,unwind)){usable[i]=false;Log("REFUSED branch_range",i);continue;}
        std::memcpy(g_block+codeOffset,code.bytes,code.size);
        // The branch thunk inherits the consumer's existing frame (frameAlloc
        // bytes followed by saved RBX). It does not create a frame. Describe
        // that inherited frame so asynchronous stack walks remain correct.
        std::memcpy(g_block+unwindOffset,unwind,sizeof(unwind));
        auto& function=functions[functionCount++];
        function.BeginAddress=static_cast<DWORD>(codeOffset);function.EndAddress=static_cast<DWORD>(codeOffset+code.size);function.UnwindData=static_cast<DWORD>(unwindOffset);
    }
    if(!functionCount)return false;
    if(!ProtectCode(g_block) || !RtlAddFunctionTable(functions,functionCount,reinterpret_cast<DWORD64>(g_block))){
        for(std::size_t i=0;i<kSiteCount;++i)if(usable[i])Log("REFUSED executable_or_unwind_setup",i);
        return false;
    }
    bool any=false;
    for(std::size_t i=0;i<kSiteCount;++i){
        if(!usable[i] || !PatchSite(game,kSites[i],patches[i],i))continue;
        g_installed[i]=true;any=true;Log("ENABLED nullable_entity_receive_guard",i);
    }
    return any;
}
}
extern "C" __declspec(dllexport) int QueryEntityReferenceGuard(long long* missing,long long* present) {
    long long totalMissing=0,totalPresent=0;bool any=false;
    for(std::size_t i=0;i<kSiteCount;++i){
        if(!g_installed[i])continue;
        auto* counts=CountersFor(i);any=true;
        totalMissing+=InterlockedCompareExchange64(&counts->missing,0,0);
        totalPresent+=InterlockedCompareExchange64(&counts->present,0,0);
    }
    if(!any)return 0;
    if(missing)*missing=totalMissing;
    if(present)*present=totalPresent;
    return 1;
}
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){g_self=instance;return Install(reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr)))?TRUE:FALSE;}
    if(reason==DLL_PROCESS_DETACH)for(std::size_t i=0;i<kSiteCount;++i)if(g_installed[i])Log("DETACH totals",i);
    return TRUE;
}
#ifdef ENTITY_GUARD_INSTALL_TEST
// install_tests.cpp maps the supported nightreign.exe as an image and runs the
// real installer against that mapping; the game is never started.
extern "C" int EntityGuardInstallForTest(void* image,std::uint8_t** block) {
    const bool ok=Install(static_cast<std::uint8_t*>(image));
    if(block)*block=g_block;
    return ok?1:0;
}
#endif
