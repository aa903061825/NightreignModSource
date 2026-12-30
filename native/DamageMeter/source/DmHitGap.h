#pragma once
#include <atomic>
#include <cstdint>

namespace dm::hitgap {
// This observes local HP only. Remote authority, invulnerability, or delayed
// replication can also produce this signature. Do not change damage accounting.
struct Trace {
    std::uint64_t target=0, first=0, last=0;
    unsigned count=0;
    bool reported=false;
    template<class Sink> void Observe(std::uint64_t now,std::uint64_t victim,unsigned attack,unsigned weapon,
        unsigned expected,unsigned before,unsigned after,std::atomic<unsigned>& budget,Sink log) noexcept {
        if (!victim || !expected || !attack || !after || before!=after) { *this={}; return; }
        if (victim!=target || now<last || now-last>3000) {
            target=victim; first=now; count=0; reported=false;
        }
        last=now;
        if (reported || ++count<3 || now-first<1000) return;
        reported=true;
        auto left=budget.load(std::memory_order_relaxed);
        if (!left || !budget.compare_exchange_strong(left,left-1,std::memory_order_relaxed)) return;
        log("HIT_HP_GAP handle=%llx attack=%u weapon=%u expected=%u before=%u after=%u count=%u ms=%llu",
            victim,attack,weapon,expected,before,after,count,now-first);
    }
};
}
