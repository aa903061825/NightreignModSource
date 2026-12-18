#include "RevenantCompatibility.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
static unsigned checks{};
static void Check(bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"RF_COMPATIBILITY_FAIL %s error=%lu\n",name,GetLastError());std::exit(1);}}
int wmain(int argc,wchar_t** argv){
    Check(argc==6,"public, source, new reconnect and two mutated fixture paths supplied");
    Check(!revenant_compat::IdentifySupportedBuild(nullptr),"null rejected");
    Check(!revenant_compat::IdentifySupportedBuild(reinterpret_cast<HMODULE>(0x12345)),"unmapped input rejected without fault");
    Check(!revenant_compat::IdentifySupportedBuild(GetModuleHandleW(nullptr)),"non-RF PE rejected");
    // Map the genuine modules, but NEVER execute their DllMain or resolve imports.
    HMODULE publicDll=LoadLibraryExW(argv[1],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    HMODULE sourceDll=LoadLibraryExW(argv[2],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    HMODULE newDll=LoadLibraryExW(argv[3],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    HMODULE mutatedDll=LoadLibraryExW(argv[4],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    HMODULE mutatedNewDll=LoadLibraryExW(argv[5],nullptr,DONT_RESOLVE_DLL_REFERENCES);
    Check(publicDll&&sourceDll&&newDll&&mutatedDll&&mutatedNewDll,"all five real-PE fixtures mapped");
    Check(publicDll!=sourceDll&&sourceDll!=mutatedDll&&publicDll!=mutatedDll,"separate module mappings include relocated images");
    const char* first=revenant_compat::IdentifySupportedBuild(publicDll);
    const char* second=revenant_compat::IdentifySupportedBuild(sourceDll);
    Check(first&&std::strcmp(first,"public-c9906d76")==0,"public patched RF accepted");
    Check(second&&std::strcmp(second,"source-9e268ae9")==0,"source RF accepted under relocation");
    const char* third=revenant_compat::IdentifySupportedBuild(newDll);
    Check(third&&std::strcmp(third,"new-reconnect-3d1e3219")==0,"exact current new reconnect RF accepted under relocation");
    Check(!revenant_compat::IdentifySupportedBuild(mutatedDll),"one altered text byte rejected with identical PE header");
    Check(!revenant_compat::IdentifySupportedBuild(mutatedNewDll),"altered new reconnect text rejected with identical PE header");
    Check(FreeLibrary(mutatedNewDll)&&FreeLibrary(mutatedDll)&&FreeLibrary(newDll)&&FreeLibrary(sourceDll)&&FreeLibrary(publicDll),"fixture mappings released");
    std::printf("RF_COMPATIBILITY_PASS checks=%u real_fixtures=3 mutated_text_rejected=2 dllmain_executed=0\n",checks);
}
