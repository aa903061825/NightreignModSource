#pragma once
#include <atomic>
#include <cstdint>
namespace dm::fatal {
struct Trace {
    std::atomic<unsigned> left{6};
    template<class ReadAttack,class Sink>
    void Observe(unsigned before,unsigned after,unsigned maximum,unsigned amount,unsigned body,ReadAttack read,Sink log) noexcept {
        // Only a clean, single incoming interval. No deduction about an invulnerability window.
        if (after || !maximum || before>maximum || before!=amount ||
            std::uint64_t(before)*10 < std::uint64_t(maximum)*9) return;
        auto n=left.load(std::memory_order_relaxed);
        if (!n || !left.compare_exchange_strong(n,n-1,std::memory_order_relaxed)) return;
        unsigned attack=0;
        const bool valid=read(attack);
        log("FATAL_HP attack=%u valid=%u body=%u before=%u after=%u max=%u amount=%u",
            valid?attack:0u,unsigned(valid),body,before,after,maximum,amount);
    }
};
}
