#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
namespace gameplay_host {
void Initialize(HMODULE module) noexcept;
const char* Name(unsigned owner) noexcept;
void Log(unsigned owner,const char* event,unsigned long code=0) noexcept;
void DebugTrace(unsigned owner,const char* message) noexcept;
HANDLE CreateModuleThread(unsigned owner,LPSECURITY_ATTRIBUTES attributes,SIZE_T stackSize,
    LPTHREAD_START_ROUTINE routine,LPVOID argument,DWORD flags,LPDWORD threadId) noexcept;
}
