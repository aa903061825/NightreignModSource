#pragma once
#include <cstddef>
#include <cstdint>

// Read the native record and PARAM category directly. HKS float32 numbers cannot
// identify every weapon enchant, and category 162/163 replaces without priority.
namespace WylderEnchant {
using UP = std::uintptr_t;
enum class Decision { Allow, Preserve, Unavailable };
constexpr unsigned kMaxNodes = 4096;
constexpr std::uint32_t kRetired = 0x80000003U;
inline bool Pointer(UP p) noexcept {
    return p >= 0x10000 && p <= 0x00007FFFFFFFFFF8ULL && (p & 7) == 0;
}
// 7020002/7020004 = Wylder's followup fire; 7170102/7170107 = the relic rot on damage
// (put on by c0000.hks RelicRotEnchantUpdate, not by a native cycle).
// 3148/3158/3183/3198/3318 = the Malenia relic 斑斓 greases (private rows put on only by
// c0000.hks MaleniaRelicUpdateUltimateEnchant, whose list cannot hold ids past 2^24 such as 99016023).
// 12003019/12003020 = 追踪者的磨砺大剑 恩赐大剑火焰强化: c0000.hks NRGreatswordIntrinsicUpdate puts it on
// whichever hand used a skill, e.g. Ironeye's bow, and replaced its Dragonbolt grease).
// 1267008/1267009 = the purple followup fire out of 狼袭 ; stronger than 7020002/7020004, so it may replace those.
inline std::uint16_t Category(int incoming) noexcept {
    return incoming == 7020002 || incoming == 7170102 || incoming == 3148 || incoming == 3158 ||
                   incoming == 3183 || incoming == 3198 || incoming == 3318 || incoming == 12003019 ||
                   incoming == 1267008 ? 162
         : incoming == 7020004 || incoming == 7170107 || incoming == 12003020 || incoming == 1267009 ? 163 : 0;
}
inline bool Replaces(int incoming, int active) noexcept {
    return (incoming == 1267008 && active == 7020002) || (incoming == 1267009 && active == 7020004);
}
template<class Reader>
Decision Inspect(UP actor, int incoming, Reader read) noexcept {
    const auto category = Category(incoming);
    if (!category) return Decision::Allow;
    if (!Pointer(actor)) return Decision::Unavailable;
    std::uint64_t handle = 0, afterHandle = 0;
    UP manager = 0, head = 0, afterManager = 0, afterHead = 0;
    if (!read(actor + 8, &handle, sizeof(handle)) || !handle ||
        !read(actor + 0x190, &manager, sizeof(manager)) || !Pointer(manager) ||
        !read(manager + 8, &head, sizeof(head))) return Decision::Unavailable;
    Decision result = Decision::Allow;
    UP node = head;
    for (unsigned count = 0; node; ++count) {
        if (count >= kMaxNodes || !Pointer(node)) return Decision::Unavailable;
        int id = -1;
        std::uint32_t flags = 0;
        UP param = 0, next = 0;
        if (!read(node, &param, sizeof(param)) ||
            !read(node + 8, &id, sizeof(id)) ||
            !read(node + 0x68, &flags, sizeof(flags)) ||
            !read(node + 0x38, &next, sizeof(next))) return Decision::Unavailable;
        // Suppressed but live enchants are retained too: replacing one would
        // destroy a legitimate native effect rather than refresh Wylder's buff.
        if (id != incoming && !Replaces(incoming, id) && (flags & kRetired) == 0) {
            if (!Pointer(param)) return Decision::Unavailable;
            std::uint16_t activeCategory = 0;
            if (!read(param + 0x13e, &activeCategory, sizeof(activeCategory)))
                return Decision::Unavailable;
            if (activeCategory == category) result = Decision::Preserve;
        }
        if (next == node) return Decision::Unavailable;
        node = next;
    }
    if (!read(actor + 8, &afterHandle, sizeof(afterHandle)) || handle != afterHandle ||
        !read(actor + 0x190, &afterManager, sizeof(afterManager)) || manager != afterManager ||
        !read(manager + 8, &afterHead, sizeof(afterHead)) || head != afterHead)
        return Decision::Unavailable;
    return result;
}
} // namespace WylderEnchant
