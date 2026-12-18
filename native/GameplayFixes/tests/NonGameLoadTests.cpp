#include "ModuleHost.h"
#include <cstdio>
#include <initializer_list>
DWORD WINAPI TinyThread(void*) { return 0x51; }
int wmain(int argc,wchar_t** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    if(argc!=2){std::fprintf(stderr,"NON_GAME_LOAD_FAIL missing DLL path\n");return 1;}
    HMODULE module=LoadLibraryW(argv[1]);
    if(!module){std::fprintf(stderr,"NON_GAME_LOAD_FAIL LoadLibrary error=%lu\n",GetLastError());return 2;}
    using Query=int(*)(long long*,long long*);
    auto query=reinterpret_cast<Query>(GetProcAddress(module,"QueryEntityReferenceGuard"));
    if(!query||query(nullptr,nullptr)!=0){std::fprintf(stderr,"NON_GAME_LOAD_FAIL entity export or unsupported-image guard\n");return 3;}
    // Regression: merged DllMain formerly allocated a 64 KiB local path buffer
    // on every thread notification, overflowing small game-worker stacks.
    for (SIZE_T reserve : {SIZE_T(65536),SIZE_T(98304),SIZE_T(131072),SIZE_T(262144)}) {
        HANDLE thread=CreateThread(nullptr,reserve,TinyThread,nullptr,STACK_SIZE_PARAM_IS_A_RESERVATION,nullptr);
        if(!thread){std::fprintf(stderr,"SMALL_STACK_THREAD_FAIL create=%lu\n",GetLastError());return 5;}
        const DWORD wait=WaitForSingleObject(thread,5000);DWORD code=0;
        const BOOL queried=GetExitCodeThread(thread,&code);CloseHandle(thread);
        if(wait!=WAIT_OBJECT_0||!queried||code!=0x51){std::fprintf(stderr,"SMALL_STACK_THREAD_FAIL wait=%lu code=%lu\n",wait,code);return 6;}
    }
    std::puts("SMALL_STACK_DLL_NOTIFICATIONS_PASS|reserve_sizes=65536,98304,131072,262144|checks=4");
    Sleep(1500);
    if(!FreeLibrary(module)||!GetModuleHandleW(L"NightreignGameplayFixes.dll")){
        std::fprintf(stderr,"NON_GAME_LOAD_FAIL module not pinned\n");return 4;
    }
    std::puts("NON_GAME_LOAD_PASS LoadLibrary=1 entity_rejection_isolated=1 pinned=1; module logs must be checked separately");
    return 0;
}
