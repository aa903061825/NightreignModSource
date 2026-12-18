#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

// Cache-line separation below intentionally adds tail padding.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4324)
#endif
namespace dm {
// Fixed-storage MPSC queue. Producers never allocate or wait for a lock.
// A full queue or sustained contention drops a sample rather than stalling a game thread.
template<class T, std::size_t Capacity>
class BoundedQueue {
    static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0);
    static_assert(std::is_trivially_copyable_v<T>);
    struct Slot { std::atomic<std::size_t> sequence{0}; T value{}; };
    std::array<Slot, Capacity> slots_{};
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::size_t read_ = 0; // exactly one consumer
public:
    BoundedQueue() noexcept { for (std::size_t i = 0; i < Capacity; ++i) slots_[i].sequence.store(i, std::memory_order_relaxed); }
    bool Push(const T& value) noexcept {
        auto position = write_.load(std::memory_order_relaxed);
        for (unsigned attempt = 0; attempt < 16; ++attempt) {
            Slot& slot = slots_[position & (Capacity - 1)];
            const auto sequence = slot.sequence.load(std::memory_order_acquire);
            const auto difference = static_cast<std::intptr_t>(sequence - position);
            if (difference < 0) return false;
            if (difference == 0 && write_.compare_exchange_weak(position, position + 1, std::memory_order_relaxed)) {
                slot.value = value;
                slot.sequence.store(position + 1, std::memory_order_release);
                return true;
            }
            if (difference > 0) position = write_.load(std::memory_order_relaxed);
        }
        return false;
    }
    bool Pop(T& value) noexcept {
        Slot& slot = slots_[read_ & (Capacity - 1)];
        if (slot.sequence.load(std::memory_order_acquire) != read_ + 1) return false;
        value = slot.value;
        slot.sequence.store(read_ + Capacity, std::memory_order_release);
        ++read_;
        return true;
    }
};

// Same-fiber nesting is allowed; overlapping fibers/threads invalidate the whole
// HP interval. StackBase is unique for a live Windows thread/fiber and 16-aligned.
// Token and participant count are published in one CAS, avoiding an owner-publish race.
class IntervalGuard {
    static constexpr std::uint64_t CountMask = (1ULL << 19) - 1;
    static constexpr std::uint64_t Conflict = 1ULL << 19;
    std::atomic<std::uint64_t> state_{0};
    std::atomic<std::uint32_t> entries_{0};   // 成功 Enter 的累计次数：周期结算不登记，靠它前后对比看有没有别的命中插进来
public:
    bool Enter(std::uintptr_t stackBase) noexcept {
        const auto token = (static_cast<std::uint64_t>(stackBase) >> 4) << 20;
        if (!stackBase || (stackBase & 15) != 0 || (static_cast<std::uint64_t>(stackBase) >> 48) != 0) return false;
        auto before = state_.load(std::memory_order_relaxed);
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            const auto count = before & CountMask;
            if (count == CountMask) return false;
            const auto after = count == 0 ? token | 1 : (before + 1) | ((before & ~(CountMask | Conflict)) != token ? Conflict : 0);
            if (state_.compare_exchange_weak(before, after, std::memory_order_acq_rel)) { entries_.fetch_add(1, std::memory_order_acq_rel); return true; }
        }
        return false; // caller permanently fails collection closed if this exceptional limit is reached
    }
    std::uint32_t Entries() const noexcept { return entries_.load(std::memory_order_acquire); }
    // 有别的线程的命中正占着这一格：给它记上交叠（它离开时就知道自己量到的掉血里混了别的）。
    // 占着的只有本线程外层的命中（同一个 stackBase）不算；别的线程也进来过的话 Conflict 早已记上
    bool MarkIfBusy(std::uintptr_t stackBase) noexcept {
        const auto token = (static_cast<std::uint64_t>(stackBase) >> 4) << 20;
        auto before = state_.load(std::memory_order_acquire);
        while ((before & CountMask) != 0) {
            if ((before & ~(CountMask | Conflict)) == token) return (before & Conflict) != 0;
            if (state_.compare_exchange_weak(before, before | Conflict, std::memory_order_acq_rel)) return true;
        }
        return false;
    }
    bool Leave() noexcept {
        const auto before = state_.fetch_sub(1, std::memory_order_acq_rel);
        return (before & Conflict) == 0 && (before & CountMask) != 0;
    }
};
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif
