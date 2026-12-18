#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Shared by the production Core bridge and its offline fixture. Synchronization
// belongs to the bridge, so the queue itself never acquires a game/graphics lock.
namespace abyss_core_queue {
struct World {
    std::uintptr_t player{}, data{};
    std::uint32_t slot{}, map{0xffffffffu};
    std::uint32_t confirmedRun{};
    bool operator==(const World&) const = default;
    bool Valid() const noexcept {
        return player && data && slot >= 1 && slot <= 6 &&
               (map != 0xffffffffu || confirmedRun != 0) && map != 0 && map != 0x0a000000u;
    }
};
struct Request {
    World owner{};
    std::uint32_t lot{}, reason{};
    std::uint64_t submitted{};
    std::uint32_t seedEpoch{};
};
template<std::size_t Capacity = 128> class Queue {
    static_assert(Capacity > 0);
    std::array<Request, Capacity> entries_{};
    std::size_t head_{}, size_{};
public:
    static constexpr std::uint64_t LifetimeMs = 60000;
    std::size_t Size() const noexcept { return size_; }
    bool ContainsSeed(std::uint32_t epoch) const noexcept {
        if (!epoch) return false;
        for (std::size_t i = 0; i < size_; ++i)
            if (entries_[(head_ + i) % Capacity].seedEpoch == epoch) return true;
        return false;
    }
    bool Push(const Request& request) noexcept {
        if (!request.owner.Valid() || size_ == Capacity) return false;
        entries_[(head_ + size_) % Capacity] = request;
        ++size_; return true;
    }
    bool Take(const World& current, std::uint64_t now, Request& out, unsigned& discarded) noexcept {
        discarded = 0;
        if (!current.Valid()) { discarded = static_cast<unsigned>(size_); Clear(); return false; }
        while (size_) {
            const auto request = entries_[head_];
            head_ = (head_ + 1) % Capacity; --size_;
            if (request.owner != current || now < request.submitted || now - request.submitted > LifetimeMs) {
                ++discarded; continue;
            }
            out = request; return true;
        }
        return false;
    }
    void Clear() noexcept { head_ = size_ = 0; }
};
} // namespace abyss_core_queue
