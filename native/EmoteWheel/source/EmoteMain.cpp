#include "EmoteApi.h"
#include "EmoteLibrary.h"
#include "EmoteMods.h"
#include "EmoteLog.h"
#include "EmoteWords.h"
#include "EmoteSilence.h"
#include <string>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <iterator>
#include <cstring>
namespace ew {
bool InitializeGesture() noexcept;
void MaintainGestureHook() noexcept;
namespace { logging::Logger logger; wchar_t logPath[32768]{}; }
void Trace(const char* stage,const char* format,...) noexcept {
    va_list args; va_start(args,format);
    logger.TraceV(stage,format,args); va_end(args);
}
DWORD WINAPI Worker(void* argument) {
    const HMODULE module=static_cast<HMODULE>(argument);
    GetModuleFileNameW(module,logPath,static_cast<DWORD>(std::size(logPath)));
    if(auto slash=wcsrchr(logPath,L'\\'))wcscpy_s(slash+1,std::size(logPath)-static_cast<std::size_t>(slash+1-logPath),L"EmoteSync.log");
    (void)logger.Start(logPath);
    Trace("START","build=emote-gamepad-v12b|pid=%lu|private_channel_only=1|protocol=%u|stickers=gif",GetCurrentProcessId(),static_cast<unsigned>(protocol::WireVersion));
    std::wstring root(logPath);root.resize(root.find_last_of(L"\\/"));
    library::Start(root);
    mods::Start(root);
    InitializeGesture();StartOverlay(module);
    // 屏蔽词: build the list now (~0.1 s), not on the first chat line.
    {const ULONGLONG at=GetTickCount64();const unsigned n=words::List().count;Trace("WORDS","count=%u|ms=%llu",n,GetTickCount64()-at);}
    const std::wstring silenced=root+L"\\muted.txt";ULONGLONG silenceAt=0;
    for(;;){if(GetTickCount64()>=silenceAt){silence::Read(silenced.c_str());silenceAt=GetTickCount64()+1000;}
        MaintainGestureHook();mods::Tick(GetTickCount64());NetworkTick();OverlayTick();logger.Drain(GetTickCount64());Sleep(20);}
}
}
extern "C" __declspec(dllexport) unsigned __cdecl EmoteWheelProtocolVersion(){return ew::protocol::WireVersion;}
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,void*){
    if(reason==DLL_PROCESS_ATTACH){DisableThreadLibraryCalls(module);ew::HoldImeOpen();HMODULE pinned=nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&DllMain),&pinned);
        HANDLE thread=CreateThread(nullptr,0,ew::Worker,module,0,nullptr);if(!thread)return FALSE;CloseHandle(thread);
    }return TRUE;
}
