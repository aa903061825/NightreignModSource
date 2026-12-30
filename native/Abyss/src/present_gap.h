#pragma once
#include <atomic>
#include <cstdint>

namespace present_gap {
using Tick = std::uint64_t;
static_assert(std::atomic<Tick>::is_always_lock_free);
struct Trace {
    // Producers never call the logger. Sample only ordinary (non-test) game-chain presents.
    std::atomic<Tick> first{0}, lastOk{0}, resizeBegin{0}, resizeDone{0};
    std::atomic<unsigned> stage{0}, lastHr{0}, resize{0}, resizeHr{0}, failure{0};
    void Begin(Tick now) noexcept {
        if (!first.load(std::memory_order_relaxed)) first.store(now,std::memory_order_relaxed);
        stage.store(1,std::memory_order_relaxed);
    }
    void Forward() noexcept { stage.store(2,std::memory_order_relaxed); }
    void End(Tick now,unsigned hr) noexcept {
        lastHr.store(hr,std::memory_order_relaxed);
        if (!hr) lastOk.store(now,std::memory_order_relaxed);
        stage.store(0,std::memory_order_release);
    }
    void Resizing(Tick now,unsigned api) noexcept {
        resize.store(api,std::memory_order_relaxed);
        resizeBegin.store(now,std::memory_order_release);
    }
    void Resized(Tick now,unsigned hr) noexcept {
        resizeHr.store(hr,std::memory_order_relaxed);
        resizeDone.store(now,std::memory_order_release);
        if (hr & 0x80000000u) failure.store(hr,std::memory_order_release);
    }
    // Single consumer, the existing 500 ms watchdog. An occluded/minimized window can
    // also stop producing S_OK. A gap is evidence, not a verdict on the GPU.
    bool reported=false;
    unsigned lines=0;
    template<class Sink> void Poll(Tick now,Sink log) noexcept {
        if (lines>=12) return;
        const auto ok=lastOk.load(std::memory_order_acquire);
        const auto start=ok?ok:first.load();
        const auto begin=resizeBegin.load(), done=resizeDone.load();
        const auto age=start && now>=start?now-start:0;
        const bool stuck=age>=4000 || (begin>done && now>=begin && now-begin>=4000);
        const unsigned failed=failure.exchange(0);
        if (!stuck && !failed) { reported=false; return; }
        if (reported) return;
        reported=true;
        ++lines;
        log("ABYSS_PRESENT_GAP|tick=%llu|lastOk=%llu|age=%llu|stage=%u|lastHr=%08X|resize=%u|begin=%llu|done=%llu|resizeHr=%08X|hr=%08X",
            now,ok,age,stage.load(),lastHr.load(),resize.load(),begin,done,resizeHr.load(),failed);
    }
};
}
