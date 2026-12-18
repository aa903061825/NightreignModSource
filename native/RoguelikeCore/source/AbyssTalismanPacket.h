#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include "abyss_talisman.h"

// Fix only the single accessory DTO produced by this explicit local request.
// The native factory retains the drop's position, ownership and pickup data.
namespace abyss_talisman_reward {
inline constexpr U32 TemplateLot = 24191000u;
inline constexpr U32 Packed = abyss::kAccessoryCategoryBits | abyss::kOpeningTalisman;
inline constexpr U32 Rarity = 1u;
inline constexpr std::array<std::uint8_t, 15> CopyBytes = {
    0x0f, 0x10, 0x02, 0x4c, 0x8b, 0xc1, 0x41, 0xb9,
    0x80, 0x01, 0x00, 0x00, 0x0f, 0x11, 0x01
};
struct Scope {
    DWORD thread{};
    UP player{}, data{};
    U32 role{}, seen{}, replaced{}, rejected{};
};
Scope scope{};

bool Abi() noexcept {
    __try {
        return std::memcmp(reinterpret_cast<const void*>(imageBase + 0x570410),
                           CopyBytes.data(), CopyBytes.size()) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool OwnerMatches(const Scope& owner, DWORD thread, LONG recipientThread,
                  U32 lot, UP currentPlayer, UP currentData, U32 role, UP manager,
                  UP expectedManager) noexcept {
    return owner.thread && owner.thread == thread
        && recipientThread == static_cast<LONG>(owner.thread)
        && lot == TemplateLot && owner.player && owner.player == currentPlayer
        && owner.data && owner.data == currentData && owner.role >= 1 && owner.role <= 6
        && owner.role == role && manager && manager == expectedManager;
}

int RewritePayload(UP packet, Scope& owner) noexcept {
    ++owner.seen;
    if (owner.replaced) { ++owner.rejected; return -1; }
    __try {
        const U32 original = Read<U32>(packet + 8);
        const U32 item = original & 0x0fffffffu;
        // One item, one quantity, and the native base accessory category only.
        // A different generated shape is evidence to inspect, not permission
        // to reinterpret or clear its payload.
        if (!packet || Read<std::uint8_t>(packet) != 1
            || Read<std::uint16_t>(packet + 0x50) != 1
            || (original & 0xf0000000u) != abyss::kAccessoryCategoryBits
            || !item || item == 0x0fffffffu) {
            ++owner.rejected; return -1;
        }
        const auto flags = Read<std::uint16_t>(packet + 0xaa);
        *reinterpret_cast<U32*>(packet + 8) = Packed;
        *reinterpret_cast<std::uint16_t*>(packet + 0xaa) =
            static_cast<std::uint16_t>((flags & ~0x0fu) | Rarity);
        ++owner.replaced;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { ++owner.rejected; return -1; }
}

int Rewrite(UP manager, UP packet) noexcept {
    // Other threads' scoped services and all unscoped drops keep their payload.
    if (!scope.thread || scope.thread != GetCurrentThreadId()) return 1;
    if (recipientScope.player != scope.player || recipientScope.recipient != scope.role
        || !OwnerMatches(scope, GetCurrentThreadId(), recipientScope.thread,
                      recipientScope.lot, LocalPlayer(), LocalData(),
                      LocalSlot(LocalData()), manager,
                      Read<UP>(imageBase + 0x3c10b68)) || !Abi()) {
        ++scope.rejected;
        Log("ABYSS_TALISMAN_PACKET_REJECT|stage=scope_or_abi|lot=%u|slot=%u|no_automatic_replay",
            recipientScope.lot, scope.role);
        return -1;
    }
    const U32 original = packet ? Read<U32>(packet + 8) : 0;
    const U32 originalQuantity = packet ? Read<std::uint16_t>(packet + 0x50) : 0;
    const int result = RewritePayload(packet, scope);
    Log("ABYSS_TALISMAN_PACKET|result=%d|slot=%u|lot=%u|original_packed=%08X|original_qty=%u|fixed_packed=%08X|rarity=%u|seen=%u|replaced=%u|rejected=%u|native_pickup_retained=1",
        result, scope.role, TemplateLot, original, originalQuantity, Packed,
        Rarity, scope.seen, scope.replaced, scope.rejected);
    return result;
}

bool Complete(bool factoryComplete, U32 created, const Scope& owner) noexcept {
    return factoryComplete && created == 1 && owner.seen == 1
        && owner.replaced == 1 && !owner.rejected;
}

#ifdef NATIVE_SELFTEST
int Fixtures() {
    unsigned checks = 0;
    for (U32 donor : {1000u, 1040u, 1041u, 6070u, 7790u, 8220u}) {
        for (U32 originalFlags : {0u, 0xffffu, 0x4040u, 0x072au}) {
            std::array<std::uint8_t, 0xc0> packet{};
            for (unsigned i = 0; i < packet.size(); ++i)
                packet[i] = static_cast<std::uint8_t>(i * 19u + 7u);
            const UP p = reinterpret_cast<UP>(packet.data());
            packet[0] = 1;
            const U32 originalItem = abyss::kAccessoryCategoryBits | donor;
            const std::uint16_t quantity = 1, flags = static_cast<std::uint16_t>(originalFlags);
            std::memcpy(packet.data() + 8, &originalItem, 4);
            std::memcpy(packet.data() + 0x50, &quantity, 2);
            std::memcpy(packet.data() + 0xaa, &flags, 2);
            auto expected = packet;
            const auto expectedFlags = static_cast<std::uint16_t>((flags & ~0x0fu) | Rarity);
            std::memcpy(expected.data() + 8, &Packed, 4);
            std::memcpy(expected.data() + 0xaa, &expectedFlags, 2);
            Scope owner{};
            if (RewritePayload(p, owner) != 1 || packet != expected
                || owner.seen != 1 || owner.replaced != 1 || owner.rejected) return 1;
            ++checks;
            const auto once = packet;
            if (RewritePayload(p, owner) != -1 || packet != once
                || owner.seen != 2 || owner.replaced != 1 || owner.rejected != 1) return 2;
            ++checks;
        }
    }
    for (unsigned invalid = 0; invalid < 7; ++invalid) {
        std::array<std::uint8_t, 0xc0> packet{};
        packet.fill(0xa5); packet[0] = 1;
        U32 item = Packed; std::uint16_t quantity = 1;
        if (invalid == 0) item = 0x40002738u;
        if (invalid == 1) item = 0x00002738u;
        if (invalid == 2) item = 0x20000000u;
        if (invalid == 3) item = 0x2fffffffu;
        if (invalid == 4) quantity = 0;
        if (invalid == 5) quantity = 2;
        if (invalid == 6) packet[0] = 2;
        std::memcpy(packet.data() + 8, &item, 4);
        std::memcpy(packet.data() + 0x50, &quantity, 2);
        const auto before = packet; Scope owner{};
        if (RewritePayload(reinterpret_cast<UP>(packet.data()), owner) != -1
            || packet != before || owner.seen != 1 || owner.replaced || owner.rejected != 1) return 3;
        ++checks;
    }
    for (U32 localSlot = 1; localSlot <= 6; ++localSlot) {
        Scope owner{17, 0x1110, 0x2220, localSlot};
        if (!OwnerMatches(owner, 17, 17, TemplateLot, owner.player, owner.data, localSlot, 0x3330, 0x3330)) return 4;
        if (OwnerMatches(owner, 18, 17, TemplateLot, owner.player, owner.data, localSlot, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 18, TemplateLot, owner.player, owner.data, localSlot, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 17, TemplateLot + 1, owner.player, owner.data, localSlot, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 17, TemplateLot, owner.player + 8, owner.data, localSlot, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 17, TemplateLot, owner.player, owner.data + 8, localSlot, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 17, TemplateLot, owner.player, owner.data, localSlot % 6 + 1, 0x3330, 0x3330)
            || OwnerMatches(owner, 17, 17, TemplateLot, owner.player, owner.data, localSlot, 0x3330, 0x4440)) return 5;
        checks += 8;
    }
    Scope receipt{}; receipt.seen = receipt.replaced = 1;
    if (!Complete(true, 1, receipt) || Complete(false, 1, receipt)
        || Complete(true, 0, receipt) || Complete(true, 2, receipt)) return 6;
    receipt.rejected = 1;
    if (Complete(true, 1, receipt)) return 7;
    receipt.rejected = 0; receipt.seen = 2;
    if (Complete(true, 1, receipt)) return 8;
    checks += 6;
    if (Rewrite(1, 1) != 1) return 9;
    ++checks;
    std::printf("ABYSS_TALISMAN_PACKET_PASS|checks=%u|fixed_native_accessory1040|one_record|one_quantity|six_local_slots|only_identity_and_rarity_changed|ordinary_packets_untouched|NOT_GAMEPLAY\n", checks);
    return 0;
}
#endif
}
