// 方案 web editor: just enough of <windows.h> for tree_record.h / relic_record.h to build to WebAssembly. Only
// their pure parts are called there (Build / PutRelic / PutSum / PutTune); the Win32 calls below are never reached.
#pragma once
#include <cstdint>
using HMODULE = void*;
using FARPROC = void*;
using ULONGLONG = unsigned long long;
struct SRWLOCK { void* p; };
#define SRWLOCK_INIT {nullptr}
#define __declspec(x)
#define __cdecl
// the two cache refreshers (never called here) wrap their work in try / catch; the wasm libc++ has no exceptions
#define try if (true)
#define catch(...) else
inline HMODULE GetModuleHandleW(const wchar_t*) { return nullptr; }
inline FARPROC GetProcAddress(HMODULE, const char*) { return nullptr; }
inline void AcquireSRWLockExclusive(SRWLOCK*) {}
inline void ReleaseSRWLockExclusive(SRWLOCK*) {}
inline void AcquireSRWLockShared(SRWLOCK*) {}
inline void ReleaseSRWLockShared(SRWLOCK*) {}
inline ULONGLONG GetTickCount64() { return 0; }
// MSVC's array sprintf_s, as the model headers use it
#include <cstdio>
#include <cstddef>
template <std::size_t N, class... A> inline int sprintf_s(char (&b)[N], const char* f, A... a) { return std::snprintf(b, N, f, a...); }
