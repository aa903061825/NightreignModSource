#pragma once
#include <windows.h>
#include "entity_guard.hpp"
namespace entity_guard {
constexpr std::size_t kPage = 4096;
constexpr std::size_t kBlockSize = 8192;
inline std::uint8_t* AllocateNear(std::uintptr_t site) {
    SYSTEM_INFO info{};GetSystemInfo(&info);
    const std::uintptr_t step=info.dwAllocationGranularity;
    const std::uintptr_t aligned=site & ~(step-1);
    for(std::uintptr_t delta=step;delta<0x70000000;delta+=step) {
        for(int direction=-1;direction<=1;direction+=2) {
            if(direction<0 && aligned<delta+step)continue;
            const auto candidate=direction<0?aligned-delta:aligned+delta;
            MEMORY_BASIC_INFORMATION region{};
            if(!VirtualQuery(reinterpret_cast<void*>(candidate),&region,sizeof(region)) || region.State!=MEM_FREE || region.RegionSize<kBlockSize)continue;
            auto* result=static_cast<std::uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(candidate),kBlockSize,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
            if(result)return result;
        }
    }
    return nullptr;
}
inline bool ProtectCode(std::uint8_t* memory) {
    DWORD old{};return VirtualProtect(memory,kPage,PAGE_EXECUTE_READ,&old) && FlushInstructionCache(GetCurrentProcess(),memory,kPage);
}
}
