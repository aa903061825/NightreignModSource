#include "ModuleHost.h"
#include "HookOwnership.h"
#include "AsyncFiles.h"
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>
namespace gameplay_host {
namespace {
wchar_t logPath[32768]{};
SRWLOCK logLock=SRWLOCK_INIT;
constexpr const char* names[]={"ailment","demon","mindbridge","recall","entity","weapon","effects","homing","charactericons","behavior","parry","arrowoffset","dodge","weaponpopup","castguard","teamrole","accumdecay","aspectguard","ancientstone","instantdodge","jamaisvu","scholarlink","downedthrow","hudbar","heroenchant"};
static_assert(std::size(names)==gameplay_hooks::ModuleCount);
struct ThreadContext {unsigned owner;LPTHREAD_START_ROUTINE routine;LPVOID argument;};
// fault: straight to disk, the process may not last another 200 ms.
void Write(const char* line,bool fault=false) noexcept {
    if(!logPath[0])return;
    if(!fault&&async_files::Append(async_files::Host,line))return;
    AcquireSRWLockExclusive(&logLock);
    HANDLE file=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE){DWORD written{};WriteFile(file,line,static_cast<DWORD>(std::strlen(line)),&written,nullptr);CloseHandle(file);}
    ReleaseSRWLockExclusive(&logLock);
}
DWORD WINAPI RunModuleThread(void* pointer) noexcept {
    const auto context=*static_cast<ThreadContext*>(pointer);
    HeapFree(GetProcessHeap(),0,pointer);
    Log(context.owner,"THREAD_STARTED");
    DWORD result{};
    __try {result=context.routine(context.argument);}
    __except(EXCEPTION_EXECUTE_HANDLER){
        result=GetExceptionCode();
        Log(context.owner,"THREAD_EXCEPTION_ISOLATED",result);
        // Only this module's MinHook registrations may be rolled back.
        (void)gameplay_hooks::Uninitialize(context.owner);
        return result;
    }
    Log(context.owner,"THREAD_EXIT",result);
    return result;
}
}
const char* Name(unsigned owner) noexcept {return owner<gameplay_hooks::ModuleCount?names[owner]:"host";}
void Initialize(HMODULE module) noexcept {
    async_files::SetModule(module);
    const DWORD n=GetModuleFileNameW(module,logPath,static_cast<DWORD>(std::size(logPath)));
    if(!n||n>=std::size(logPath)){logPath[0]=0;return;}
    wchar_t* slash=wcsrchr(logPath,L'\\');
    if(!slash||wcscpy_s(slash+1,std::size(logPath)-static_cast<size_t>(slash+1-logPath),L"NightreignGameplayFixes.log")){logPath[0]=0;return;}
}
void Log(unsigned owner,const char* event,unsigned long code) noexcept {
    char line[2048]{};
    sprintf_s(line,"%llu|pid=%lu|module=%s|%s|code=%lu\r\n",GetTickCount64(),GetCurrentProcessId(),Name(owner),event?event:"",code);
    Write(line,event&&std::strstr(event,"EXCEPTION"));
}
void DebugTrace(unsigned owner,const char* message) noexcept {
    ::OutputDebugStringA(message);
    char line[2048]{};
    sprintf_s(line,"%llu|pid=%lu|module=%s|TRACE|%s",GetTickCount64(),GetCurrentProcessId(),Name(owner),message?message:"");
    Write(line);
}
HANDLE CreateModuleThread(unsigned owner,LPSECURITY_ATTRIBUTES attributes,SIZE_T stackSize,
    LPTHREAD_START_ROUTINE routine,LPVOID argument,DWORD flags,LPDWORD threadId) noexcept {
    if(!routine){SetLastError(ERROR_INVALID_PARAMETER);Log(owner,"THREAD_CREATE_FAILED",ERROR_INVALID_PARAMETER);return nullptr;}
    auto* context=static_cast<ThreadContext*>(HeapAlloc(GetProcessHeap(),0,sizeof(ThreadContext)));
    if(!context){SetLastError(ERROR_NOT_ENOUGH_MEMORY);Log(owner,"THREAD_CREATE_FAILED",ERROR_NOT_ENOUGH_MEMORY);return nullptr;}
    *context={owner,routine,argument};
    HANDLE thread=::CreateThread(attributes,stackSize,RunModuleThread,context,flags,threadId);
    if(!thread){const DWORD error=GetLastError();HeapFree(GetProcessHeap(),0,context);Log(owner,"THREAD_CREATE_FAILED",error);SetLastError(error);}
    return thread;
}
}
