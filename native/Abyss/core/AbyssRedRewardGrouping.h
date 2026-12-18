#pragma once
#include <array>
#include <atomic>
#include <cstdint>

// The bridge defines this after its confirmed run context and lock exist.
// No caller obtains a new reward or a private-factory permission here.
bool AbyssRedRewardContextActive() noexcept;

namespace abyss_red_group {
struct Record {
    std::uint32_t header{}, identity{}, rawLot{};
    std::uintptr_t source{}, next{}, previous{};
    std::uint16_t flags{};
};

constexpr bool RedBaseLot(std::uint32_t rawLot) noexcept {
    const auto lot = rawLot % 100000000u;
    return lot == 20000000u || lot == 20000010u;
}

// Native packet +58/+5c/+60/+aa/+b8 are copied into record +78/+7c/+80/+ca/+d8.
// Every primary-factory result retains its initial base lot, including extras.
// Separating both original records avoids selecting one and discarding the other.
constexpr bool ShouldSeparate(bool active, std::uintptr_t manager,
                              std::uintptr_t expectedManager, const Record& record) noexcept {
    return active && manager && manager == expectedManager &&
        RedBaseLot(record.rawLot) && (record.header & 15u) == 2u &&
        (record.header & 16u) != 0u && record.source &&
        std::uint32_t(record.source) != 0xffffffffu &&
        (record.flags & 0x4000u) != 0u &&
        ((record.flags >> 7) & 3u) != 0u && !record.next && !record.previous;
}
} // namespace abyss_red_group

// Invoke only from the ordinary branch of the existing 5807D4 grouping hook.
// The private F6 branch continues through its original transaction grouping.
bool TrySeparateAbyssRedRewardGroup(UP manager, UP added) noexcept {
    if (!added) return false;
    const abyss_red_group::Record record{
        Read<U32>(added + 0x78), Read<U32>(added + 0x7c), Read<U32>(added + 0xd8),
        Read<UP>(added + 0x80), Read<UP>(added + 0x10), Read<UP>(added + 0x18),
        Read<std::uint16_t>(added + 0xca)};
    const UP expected = Read<UP>(imageBase + 0x3c10b68);
    if (!abyss_red_group::ShouldSeparate(true, manager, expected, record) ||
        !AbyssRedRewardContextActive()) return false;
    static std::atomic<unsigned> reports{};
    if (reports.fetch_add(1, std::memory_order_relaxed) < 96)
        Log("ABYSS_RED_REWARD_SEPARATE|lot=%u|raw_lot=%u|identity=%08x|source=%llx|owner=%u|flags=%04x|native_network_unchanged|native_record_unchanged|no_factory_or_replay|gameplay_pending",
            record.rawLot % 100000000u, record.rawLot, record.identity,
            static_cast<unsigned long long>(record.source), unsigned((record.flags >> 7) & 3u),
            unsigned(record.flags));
    return true;
}

template<class Require> unsigned AbyssRedRewardGroupingFixtures(Require& require) {
    using namespace abyss_red_group;
    unsigned checks = 0;
    auto check = [&](bool ok, const char* name) { ++checks; require(ok, name); };
    constexpr UP manager = 0x123400u, source = 0x1020304050ull;
    std::array<UP,6> handles{};
    for (U32 slot = 1; slot <= 6; ++slot) {
        const U32 rem = slot % 3u;
        const U32 owner = slot <= 3u ? slot : (rem ? rem : 1u) + 1u;
        handles[slot - 1] = source + UP(slot) * 100u;
        for (U32 lot : {20000000u, 20000010u, 120000000u, 120000010u}) {
            const Record original{18u, 0x40000000u | slot, lot, handles[slot - 1], 0, 0,
                std::uint16_t(0x4040u | (owner << 7) | (owner << 9))};
            const Record extra{18u, 0x40000100u | slot, lot, handles[slot - 1], 0, 0, original.flags};
            const auto beforeOriginal = original, beforeExtra = extra;
            check(ShouldSeparate(true, manager, manager, original), "red_base_record_uses_existing_owner_and_network");
            check(ShouldSeparate(true, manager, manager, extra), "red_extra_same_initial_lot_is_separate_record");
            check(original.header == beforeOriginal.header && original.identity == beforeOriginal.identity &&
                original.source == beforeOriginal.source && original.flags == beforeOriginal.flags &&
                extra.header == beforeExtra.header && extra.identity == beforeExtra.identity &&
                extra.source == beforeExtra.source && extra.flags == beforeExtra.flags &&
                !original.next && !original.previous && !extra.next && !extra.previous,
                "predicate_does_not_reassign_record_or_create_reward");
            check(!ShouldSeparate(false, manager, manager, original), "inactive_or_expired_context_preserves_native_group");
            check(!ShouldSeparate(true, manager + 1, manager, original), "foreign_manager_preserves_native_group");
        }
    }
    for (unsigned a = 0; a < handles.size(); ++a)
        for (unsigned b = a + 1; b < handles.size(); ++b)
            check(handles[a] != handles[b], "six_nrsc_recipient_source_handles_are_distinct");
    const Record red{18u, 7u, 20000000u, source, 0, 0, 0x40c0u};
    for (U32 lot : {20000001u, 20000011u, 21400000u, 21400010u, 6110012u, 6999580u, 6999700u, 0u, 0xffffffffu}) {
        auto other = red; other.rawLot = lot;
        check(!ShouldSeparate(true, manager, manager, other), "other_lots_and_private_direct_extra_keep_native_path");
    }
    for (U32 header : {0u, 1u, 2u, 3u, 4u, 17u, 19u, 20u}) {
        auto other = red; other.header = header;
        check(!ShouldSeparate(true, manager, manager, other), "only_native_networked_type2_is_separated");
    }
    auto normalWithoutVisibility = red; normalWithoutVisibility.flags &= std::uint16_t(0xffbfu);
    check(ShouldSeparate(true, manager, manager, normalWithoutVisibility),
        "ordinary_native_record_does_not_require_private_factory_visibility_bit");
    for (std::uint16_t flags : {std::uint16_t(0), std::uint16_t(0x4040), std::uint16_t(0x4000), std::uint16_t(0x0080), std::uint16_t(0x00c0)}) {
        auto other = red; other.flags = flags;
        check(!ShouldSeparate(true, manager, manager, other), "unowned_or_ungrouped_record_unchanged");
    }
    for (UP badSource : {UP(0), UP(0xffffffffu), UP(0xffffffffffffffffull)}) {
        auto other = red; other.source = badSource;
        check(!ShouldSeparate(true, manager, manager, other), "invalid_source_is_not_reassigned");
    }
    auto linked = red; linked.next = 0x5000u;
    check(!ShouldSeparate(true, manager, manager, linked), "already_linked_next_is_not_unlinked");
    linked = red; linked.previous = 0x5000u;
    check(!ShouldSeparate(true, manager, manager, linked), "already_linked_previous_is_not_unlinked");
    check(!ShouldSeparate(true, 0, 0, red), "missing_manager_is_not_authorized");
    printf("ABYSS_RED_REWARD_GROUPING_PASS|checks=%u|base_and_extra_independent|six_existing_source_handles|no_network_owner_or_record_writes|not_multiplayer_gameplay\n", checks);
    return checks;
}
