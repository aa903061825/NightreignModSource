// Optional shared-Core capability. Ordinary packages retain native flag/admission
// behavior until the Abyss DLL opens the explicit reserved-bank ABI.
#pragma once
#include <atomic>
namespace abyss_feature {
inline std::atomic<bool> attached{false};
inline bool Enabled()noexcept{return attached.load(std::memory_order_acquire);}
inline void Attach()noexcept{attached.store(true,std::memory_order_release);}
}
