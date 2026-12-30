#pragma once
#include <atomic>
#include <cstdint>

namespace abyss_loading {
enum class Kind : std::uint8_t { Other, Sortie, Roundtable, Nightlord };
struct Info {
    bool active = false;
    Kind kind = Kind::Other;
    std::uint16_t id = 0;       // Same screen even if the destination becomes known later.
    std::uint32_t elapsedMs = 0;
};
namespace detail { inline std::atomic<Info> snapshot{}; }
static_assert(std::atomic<Info>::is_always_lock_free);

// Read once inside OverlayCore::BuildFrame. No I/O, no game pointers. Preview defaults to inactive.
inline Info Query() noexcept { return detail::snapshot.load(std::memory_order_relaxed); }
}
