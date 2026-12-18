#pragma once
#include "abyss_reward_api.h"

namespace abyss_core_health {
inline std::atomic<bool> started{}, finished{};
constexpr U32 Status(bool began, bool ended, bool active, bool usable, bool failed) noexcept {
    using namespace abyss_reward_abi;
    return (began && !ended ? U32(Installing) : 0u) | (active ? U32(Installed) : 0u) |
        (active && usable && !failed ? U32(Ready) : 0u) |
        (ended && !active ? U32(InstallRejected) : 0u) | (failed ? U32(Faulted) : 0u);
}
struct InstallScope {
    InstallScope() noexcept { finished.store(false); started.store(true); }
    ~InstallScope() { finished.store(true, std::memory_order_release); }
};
inline unsigned Fixtures() {
    using namespace abyss_reward_abi;
    const bool ok = Status(false,false,false,false,false)==0 &&
        Status(true,false,false,false,false)==Installing &&
        Status(true,true,false,false,false)==InstallRejected &&
        Status(true,true,true,false,false)==Installed &&
        Status(true,true,true,true,false)==(Installed|Ready) &&
        Status(true,true,true,true,true)==(Installed|Faulted) &&
        Status(true,true,false,true,false)==InstallRejected;
    printf("ABYSS_CORE_HEALTH_%s|checks=7|failed_install_is_distinct_from_resolved_export\n",ok?"PASS":"FAIL");
    return ok?0u:1u;
}
}
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssRewardHealthV1() noexcept {
    return abyss_core_health::Status(abyss_core_health::started.load(std::memory_order_acquire),
        abyss_core_health::finished.load(std::memory_order_acquire),
        installed.load(std::memory_order_acquire),ready.load(std::memory_order_acquire),faulted.load());
}
