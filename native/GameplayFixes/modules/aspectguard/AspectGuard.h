#pragma once
#include "ModuleHost.h"
#include "HookOwnership.h"
#include <cstdio>
#include <cstring>

namespace aspect_guard {
// nightreign.exe 9545e873, function 0xfca070 (display aspect ratio).
// It reads an output's desktop rect, divides width and height by their gcd at
// 0xfca1f7 / 0xfca1ff. An output that is not attached to the desktop reports
// 0x0 (NVIDIA Smooth Motion on hybrid laptops, cable on the other GPU, virtual
// displays) -> gcd 0 -> 0xC0000094 at boot. No game byte is changed: a vectored
// handler finishes both divisions with the primary screen's ratio instead.
inline constexpr DWORD kFirst = 0xfca1f7;   // idiv ecx (width / gcd)
inline constexpr DWORD kSecond = 0xfca1ff;  // idiv ecx (height / gcd)
inline constexpr DWORD kContextAt = 0xfca1e0;
inline constexpr BYTE kContext[] = {
    0x66,0x0f,0x6e,0xf3, 0xf3,0x0f,0xe6,0xf6,   // movd xmm6,ebx; cvtdq2pd
    0x66,0x0f,0x6e,0xc7, 0xf3,0x0f,0xe6,0xc0,   // movd xmm0,edi; cvtdq2pd
    0xf2,0x0f,0x5e,0xf0,                        // divsd xmm6,xmm0
    0x8b,0xc3,0x99,0xf7,0xf9,                   // mov eax,ebx; cdq; idiv ecx   (+fca1f7)
    0x44,0x8b,0xf8,                             // mov r15d,eax
    0x8b,0xc7,0x99,0xf7,0xf9,                   // mov eax,edi; cdq; idiv ecx   (+fca1ff)
    0x44,0x8b,0xe0                              // mov r12d,eax
};
static_assert(kContextAt + 23 == kFirst && kContextAt + 31 == kSecond && sizeof(kContext) == 0x24);

inline BYTE* gBase = nullptr;
inline PVOID gHandler = nullptr;
inline volatile LONG gHits = 0;
using MetricsFn = int (WINAPI*)(int);
inline MetricsFn gMetrics = nullptr;

inline bool Supported(const BYTE* game) noexcept {
    if(!game) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game);
    if(dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x1b8) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(game + dos->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
           nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC &&
           nt->FileHeader.TimeDateStamp == 0x69e0dc2a && nt->OptionalHeader.SizeOfImage == 0x7c5d600;
}

inline bool ReadableCode(const BYTE* address, SIZE_T length) noexcept {
    MEMORY_BASIC_INFORMATION page{};
    return VirtualQuery(address,&page,sizeof(page)) && page.State == MEM_COMMIT &&
           (page.Protect & PAGE_GUARD) == 0 &&
           (page.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
           address + length <= static_cast<const BYTE*>(page.BaseAddress) + page.RegionSize;
}

struct Ratio { LONG wide; LONG high; double value; };

inline Ratio ScreenRatio() noexcept {
    LONG w = gMetrics ? gMetrics(SM_CXSCREEN) : 0, h = gMetrics ? gMetrics(SM_CYSCREEN) : 0;
    if(w <= 0 || h <= 0 || w > 65536 || h > 65536){ w = 1920; h = 1080; }
    LONG a = w, b = h;
    while(b){ const LONG t = a % b; a = b; b = t; }
    return {w / a, h / a, static_cast<double>(w) / static_cast<double>(h)};
}

inline LONG CALLBACK Handler(EXCEPTION_POINTERS* info) noexcept {
    if(!info || !info->ExceptionRecord || !info->ContextRecord || !gBase) return EXCEPTION_CONTINUE_SEARCH;
    if(info->ExceptionRecord->ExceptionCode != EXCEPTION_INT_DIVIDE_BY_ZERO) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT& c = *info->ContextRecord;
    const DWORD64 first = reinterpret_cast<DWORD64>(gBase) + kFirst;
    const DWORD64 second = reinterpret_cast<DWORD64>(gBase) + kSecond;
    if((c.Rip != first && c.Rip != second) || static_cast<DWORD>(c.Rcx) != 0) return EXCEPTION_CONTINUE_SEARCH;
    const Ratio r = ScreenRatio();
    if(c.Rip == first){
        c.Rax = static_cast<DWORD>(r.wide);   // r15d = width / gcd
        c.Rdi = static_cast<DWORD>(r.high);   // next: mov eax,edi; idiv ecx
        c.Rcx = 1;
    }else{
        c.Rax = static_cast<DWORD>(r.high);   // r12d = height / gcd
    }
    c.Rdx = 0;
    c.Xmm6.Low = 0;
    std::memcpy(&c.Xmm6.Low, &r.value, sizeof(r.value));   // divsd 0/0 left NaN here
    c.Rip += 2;                                             // idiv ecx = F7 F9
    if(InterlockedIncrement(&gHits) <= 8){
        char line[96]{};
        sprintf_s(line, "GUARD_HIT|site=%s|ratio=%ld:%ld", c.Rcx == 1 ? "fca1f7" : "fca1ff", r.wide, r.high);
        gameplay_host::Log(gameplay_hooks::AspectGuard, line);
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Separate from Install so the self-test can arm it on a copy of the bytes.
inline bool Arm(BYTE* base) noexcept {
    constexpr auto owner = gameplay_hooks::AspectGuard;
    if(!ReadableCode(base + kContextAt, sizeof(kContext)) ||
       std::memcmp(base + kContextAt, kContext, sizeof(kContext)) != 0){
        gameplay_host::Log(owner,"REFUSED|site=fca1f7|reason=signature");
        return false;
    }
    if(HMODULE user = GetModuleHandleW(L"user32.dll"))
        gMetrics = reinterpret_cast<MetricsFn>(reinterpret_cast<void*>(GetProcAddress(user, "GetSystemMetrics")));
    gBase = base;
    gHandler = AddVectoredExceptionHandler(1, Handler);
    if(!gHandler){
        gBase = nullptr;
        gameplay_host::Log(owner,"REFUSED|site=fca1f7|reason=veh",GetLastError());
        return false;
    }
    gameplay_host::Log(owner,"INSTALLED|site=fca1f7|mode=veh");
    return true;
}

inline void Disarm() noexcept {
    if(gHandler) RemoveVectoredExceptionHandler(gHandler);
    gHandler = nullptr;
    gBase = nullptr;
}

inline bool Install(BYTE* game) noexcept {
    if(!Supported(game)){
        gameplay_host::Log(gameplay_hooks::AspectGuard,"REFUSED|site=fca1f7|reason=image");
        return false;
    }
    return Arm(game);
}

inline BOOL WINAPI Entry(HINSTANCE,DWORD reason,LPVOID) noexcept {
    if(reason == DLL_PROCESS_ATTACH) return Install(reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)));
    if(reason == DLL_PROCESS_DETACH) Disarm();
    return TRUE;
}
}
