#pragma once
#include "ModuleHost.h"
#include "HookOwnership.h"
#include <cstring>

namespace team_role_draw {
// nightreign.exe 9545e873. Only the role label call in ChrAi's draw pass.
inline constexpr DWORD kSite = 0x27009c;
inline constexpr DWORD kTarget = 0x285540;
inline constexpr BYTE kContext[] = {
    0x48,0x8d,0x8f,0x10,0xdb,0x00,0x00, 0x48,0x8b,0xd3, // rcx=&ai->team, rdx=draw
    0xe8,0x9f,0x54,0x01,0x00,                            // call +285540
    0x48,0x8b,0x8f,0x50,0xc9,0x00,0x00, 0x48,0x85,0xc9, // next draw starts at +2700a1
    0x74,0x06,0x48,0x8b,0x01,0xff,0x50,0x58
};
inline constexpr BYTE kEntry[] = {0xe9,0xf0,0x82,0x58,0x00};
// The last byte of both instructions is 00. One aligned compare/exchange
// replaces the first four bytes without touching either neighboring instruction.
inline constexpr LONG kCall = 0x01549fe8;
inline constexpr LONG kNop  = 0x00441f0f; // 0F 1F 44 00 00
static_assert(kSite % alignof(LONG) == 0 && kContext[14] == 0);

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

inline bool Matches(const BYTE* game) noexcept {
    return std::memcmp(game + kSite - 10, kContext, sizeof(kContext)) == 0 &&
           std::memcmp(game + kTarget, kEntry, sizeof(kEntry)) == 0;
}

inline bool Install(BYTE* game) noexcept {
    constexpr auto owner = gameplay_hooks::TeamRoleDraw;
    if(!Supported(game)){
        gameplay_host::Log(owner,"REFUSED|site=27009c|reason=image");
        return false;
    }
    if(!ReadableCode(game+kSite-10,sizeof(kContext)) || !ReadableCode(game+kTarget,sizeof(kEntry)) ||
       !Matches(game)){
        gameplay_host::Log(owner,"REFUSED|site=27009c|reason=signature");
        return false;
    }
    auto* site = reinterpret_cast<LONG*>(game + kSite);
    DWORD old{}, ignored{};
    if(!VirtualProtect(site,sizeof(*site),PAGE_EXECUTE_READWRITE,&old)){
        gameplay_host::Log(owner,"REFUSED|site=27009c|reason=protect",GetLastError());
        return false;
    }
    const bool changed = Matches(game) && InterlockedCompareExchange(site,kNop,kCall) == kCall;
    const bool flushed = !changed || FlushInstructionCache(GetCurrentProcess(),site,5);
    const bool restored = VirtualProtect(site,sizeof(*site),old,&ignored) != FALSE;
    if(!flushed || !restored){
        // Revert only our own word. Never report a successful install on failure.
        bool reverted = !changed;
        if(changed && VirtualProtect(site,sizeof(*site),PAGE_EXECUTE_READWRITE,&ignored)){
            reverted = InterlockedCompareExchange(site,kCall,kNop) == kNop &&
                       FlushInstructionCache(GetCurrentProcess(),site,5);
        }
        const bool protectedAgain = VirtualProtect(site,sizeof(*site),old,&ignored) != FALSE;
        gameplay_host::Log(owner, reverted && protectedAgain ?
            "REFUSED|site=27009c|reason=finalize" : "ERROR|site=27009c|reason=rollback");
        return false;
    }
    gameplay_host::Log(owner, changed ? "INSTALLED|site=27009c|skip=285540" :
                                        "REFUSED|site=27009c|reason=changed");
    return changed;
}

inline BOOL WINAPI Entry(HINSTANCE,DWORD reason,LPVOID) noexcept {
    return reason == DLL_PROCESS_ATTACH && Install(reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)));
}
}
