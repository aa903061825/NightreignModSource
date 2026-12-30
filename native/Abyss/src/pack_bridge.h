#pragma once
#include <windows.h>
#include <atomic>
#include "PackHost.h"
namespace pack_bridge {
inline const EnrHost* Host() noexcept {
    static std::atomic<const EnrHost*> cached{};
    if(const auto* h=cached.load(std::memory_order_acquire))return h;
    // Core may load after the overlay. Never load a second copy or bind a forwarded export.
    HMODULE m=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    if(!m)return nullptr;
    auto open=reinterpret_cast<ENR_Open>(GetProcAddress(m,ENR_ENTRY));
    HMODULE owner{};
    if(!open||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(open),&owner)||owner!=m)return nullptr;
    const auto* api=open(ENR_THROUGH(hostReserved),ENR_REVISION);
    if(!api||api->revision!=1||api->size<ENR_THROUGH(hostReserved))return nullptr;
    const auto* h=static_cast<const EnrHost*>(api->hostReserved);
    if(!h||h->size<sizeof *h||h->revision!=1||!h->generation||!h->cards||!h->quests||!h->fonts||!h->hp)return nullptr;
    cached.store(h,std::memory_order_release);
    return h;
}
inline const EnrHost* Active() noexcept {
    const auto* h=Host();return h&&h->generation()?h:nullptr;
}
inline float Enemy(const EnrHost* h,int group,bool later,bool abyss,int total,int push,int strength,float rate) noexcept {
    const ENR_Enemy e{sizeof e,uint32_t(group),uint32_t(later),uint32_t(total),uint32_t(push),uint32_t(strength),rate,uint32_t(abyss)};
    return h->hp(&e);
}
} // namespace pack_bridge
