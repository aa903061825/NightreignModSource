#pragma once
// 永夜 Lv3 golden-seed bonus: one 护符皮带 (Goods 10040) straight into the inventory and one
// three-choice talisman orb (lot 89762210, the same orb the 护符粪金龟 pickup drops). The belt goes
// through the native quantity endpoint; its extra slot follows the picked-up belt's cumulative rule
// (TalismanPouch.h, two extra slots at most). Full slots skip the belt, the orb still drops.
// Returns bit 1 = belt added, bit 2 = talisman orb created. Core update thread only, never replayed.
U32 AbyssSeedTalismanBonus(UP player, UP data, U32 role) noexcept {
    constexpr U32 beltGoods = talisman_pouch::packed & 0x0FFFFFFFu;
    U32 result = 0;
    const int beforeHeld = Count(data, beltGoods);
    const U8 beforeSlots = Read<U8>(data + 0xC6);
    if (beforeHeld < 0 || talisman_pouch::Full(talisman_pouch::packed, beforeHeld, beforeSlots)) {
        Log("ABYSS_SEED_BELT_SKIPPED|held=%d|extra=%u|slots_full_or_unreadable", beforeHeld, beforeSlots);
    } else {
        bool called = false;
        __try {
            Fn<void(__fastcall*)(int, int, int)>(abi::itemQuantityChangeRva)(
                static_cast<int>(selection_abi::goodsCategoryBits), static_cast<int>(beltGoods), 1);
            called = true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            Log("ABYSS_SEED_BELT_EXCEPTION|no_replay");
        }
        const int afterHeld = Count(data, beltGoods);
        const U8 nativeSlots = Read<U8>(data + 0xC6);
        const U8 target = talisman_pouch::CumulativeSlots(beforeSlots, beforeHeld, afterHeld, nativeSlots);
        if (called && target > nativeSlots) {
            __try { *reinterpret_cast<U8*>(data + 0xC6) = target; }
            __except (EXCEPTION_EXECUTE_HANDLER) { Log("POUCH_COUNTER_WRITE_REJECTED"); }
        }
        if (called && afterHeld > beforeHeld) result |= 1u;
        Log("ABYSS_SEED_BELT|held_before=%d|held_after=%d|extra_before=%u|native_extra=%u|extra_after=%u",
            beforeHeld, afterHeld, beforeSlots, nativeSlots, Read<U8>(data + 0xC6));
    }
    if (NativeReward(player, 89762210u, role)) result |= 2u;
    return result;
}
