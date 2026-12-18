// Deterministic unit & co-op isolation self-tests for school_odds (魔法学派 / 祷告信仰).
namespace school_odds_fixtures {
inline int Run() {
    auto req = [](bool ok, const char* msg) -> bool {
        if (!ok) printf("SCHOOL_ODDS_FIXTURE_FAIL|%s\n", msg);
        return ok;
    };
    using namespace school_odds;

    // 1. Policy & generated table coverage checks
    if (!req(ChildEffect(1263200u) == 1263214u && ChildEffect(1263204u) == 0u && ChildEffect(1263210u) == 0u, "child_effect")) return 1;
    if (!req(IsSchoolEffect(1263200u) && IsSchoolEffect(1263214u) && !IsSchoolEffect(1263199u) && !IsSchoolEffect(1263215u), "band")) return 2;
    if (!req(WeaponMatches(33230000u, EffectBit(1263200u)) && WeaponMatches(2530000u, EffectBit(1263201u)) &&
             WeaponMatches(33210000u, EffectBit(1263201u)) && WeaponMatches(33210000u, EffectBit(1263202u)) &&
             WeaponMatches(16100000u, EffectBit(1263213u)) && !WeaponMatches(33230000u, EffectBit(1263204u)), "weapons")) return 3;
    if (!req(SpellMask(7530u) == EffectBit(1263210u) && SpellMask(5100u) == EffectBit(1263204u) &&
             SpellMask(7220u) == EffectBit(1263213u) && !(SpellMask(4420u) & EffectBit(1263213u)), "merged_spells")) return 4;
    if (!req(SpellMask(4200u) == EffectBit(1263200u) && SpellMask(4220u) == EffectBit(1263200u) &&
             SpellMask(4080u) == EffectBit(1263200u) && SpellMask(4120u) == EffectBit(1263200u), "glintstone_primeval_spells")) return 5;
    if (!req(SpellMask(8000u) == 0u && SpellMask(8015u) == 0u && SpellMask(8023u) == 0u, "cocktails_excluded")) return 6;
    // Check 93072xxxx single-spell table mapping (4000 Glintstone Pebble -> 辉石与起源)
    if (!req(ShopMagicTableMatches(930720000, EffectBit(1263200u)) && !ShopMagicTableMatches(930720000, EffectBit(1263204u)), "shop_magic_table")) return 7;

    // 2. Co-op per-recipient isolation & nested Apply/Restore on synthetic writable param rows
    alignas(8) U8 itemBuf[3][0x20]{};
    auto setItemRow = [&](int idx, U32 cat, U32 carrier, std::uint16_t w) {
        *reinterpret_cast<U32*>(itemBuf[idx] + ItemCategoryAt) = cat;
        *reinterpret_cast<U32*>(itemBuf[idx] + ItemIdAt) = carrier;
        *reinterpret_cast<std::uint16_t*>(itemBuf[idx] + ItemWeightAt) = w;
    };
    auto getItemW = [&](int idx) { return *reinterpret_cast<const std::uint16_t*>(itemBuf[idx] + ItemWeightAt); };

    // Pick three real carriers from generated table: one from 黑夜与指头 (bit 4), one from 王城古龙 (bit 7), one unrelated
    U32 nightCarrier = 0, dragonCarrier = 0;
    for (const auto& p : kCatalystCarriers) {
        if (!nightCarrier && (p.mask & EffectBit(1263204u))) nightCarrier = p.id;
        if (!dragonCarrier && (p.mask & EffectBit(1263207u))) dragonCarrier = p.id;
    }
    if (!req(nightCarrier != 0 && dragonCarrier != 0, "find_carriers")) return 8;
    setItemRow(0, CustomWeaponCategory, nightCarrier, 100u);
    setItemRow(1, CustomWeaponCategory, dragonCarrier, 100u);
    setItemRow(2, CustomWeaponCategory, 99999999u, 100u);

    alignas(8) U8 magicBuf[3][0x10]{};
    auto setMagicRow = [&](int idx, U32 magicId, std::uint16_t w) {
        *reinterpret_cast<U32*>(magicBuf[idx] + MagicIdAt) = magicId;
        *reinterpret_cast<std::uint16_t*>(magicBuf[idx] + MagicWeightAt) = w;
    };
    auto getMagicW = [&](int idx) { return *reinterpret_cast<const std::uint16_t*>(magicBuf[idx] + MagicWeightAt); };
    setMagicRow(0, 4620u, 100u); // 黑夜彗星 -> 黑夜与指头 (bit 4)
    setMagicRow(1, 6900u, 150u); // 雷电枪 -> 王城古龙 (bit 7)
    setMagicRow(2, 7530u, 100u); // 黑剑 -> 黑焰与癫火 (bit 10)

    ItemCache ic{}; ic.param = 1; ic.tried = true;
    ic.rows.push_back(ItemRow{reinterpret_cast<UP>(itemBuf[0]), nightCarrier, CarrierMask(nightCarrier), 100u});
    ic.rows.push_back(ItemRow{reinterpret_cast<UP>(itemBuf[1]), dragonCarrier, CarrierMask(dragonCarrier), 100u});

    MagicCache mc{}; mc.param = 1; mc.tried = true;
    mc.bySchool[4].push_back(MagicRow{reinterpret_cast<UP>(magicBuf[0]), 4620u, SpellMask(4620u), 100u});
    mc.bySchool[7].push_back(MagicRow{reinterpret_cast<UP>(magicBuf[1]), 6900u, SpellMask(6900u), 150u});
    mc.bySchool[10].push_back(MagicRow{reinterpret_cast<UP>(magicBuf[2]), 7530u, SpellMask(7530u), 100u});

    // Recipient A: 黑夜与指头 only
    Frame fA{}; U32 iw = 0, mw = 0;
    const U32 maskA = RecipientMask(true, [](U32 id) { return id == 1263204u; });
    ApplyCached(maskA, ic, mc, fA, iw, mw);
    if (!req(iw == 1 && mw == 1 && getItemW(0) == 400u && getItemW(1) == 100u && getItemW(2) == 100u &&
             getMagicW(0) == 400u && getMagicW(1) == 150u && getMagicW(2) == 100u, "recipient_A_boost")) return 9;

    // Nested Recipient B (unknown / no school): touches nothing, leaves A's weights while nested
    Frame fB{};
    const U32 maskB = RecipientMask(false, [](U32) { return true; });
    if (!req(maskB == 0u, "invalid_actor_zero_mask")) return 10;
    ApplyCached(maskB, ic, mc, fB, iw, mw);
    if (!req(iw == 0 && mw == 0 && fB.n == 0, "recipient_B_noop")) return 11;
    RestoreFrame(fB, false, ic, mc);
    if (!req(getItemW(0) == 400u && getMagicW(0) == 400u, "nested_restore_keeps_outer")) return 12;

    // Restore A -> back to original regulation weights
    RestoreFrame(fA, true, ic, mc);
    if (!req(getItemW(0) == 100u && getItemW(1) == 100u && getMagicW(0) == 100u && getMagicW(1) == 150u && getMagicW(2) == 100u, "restore_orig")) return 13;

    // Recipient C: both 黑夜与指头 + 王城古龙 (sorcery + incantation simultaneously)
    Frame fC{};
    const U32 maskC = RecipientMask(true, [](U32 id) { return id == 1263204u || id == 1263207u; });
    ApplyCached(maskC, ic, mc, fC, iw, mw);
    if (!req(iw == 2 && mw == 2 && getItemW(0) == 400u && getItemW(1) == 400u &&
             getMagicW(0) == 400u && getMagicW(1) == 600u && getMagicW(2) == 100u, "recipient_C_dual")) return 14;
    RestoreFrame(fC, true, ic, mc);
    if (!req(getItemW(0) == 100u && getItemW(1) == 100u && getMagicW(0) == 100u && getMagicW(1) == 150u, "restore_C_orig")) return 15;

    // 3. RelicSystem::Compute Glintstone child expansion & Want::schoolMask test
    const auto savedTree = relic_sys::tree;
    relic_sys::tree = relic_sys::Tree{};
    relic_sys::tree.hero = 6;
    relic_sys::tree.ae[0] = 0x80000000u | 1263200u; // 辉石与起源
    relic_sys::tree.ae[1] = 0x80000000u | 1263210u; // 黑焰与癫火
    relic_sys::tree.n = 2;
    relic_sys::Want w{};
    relic_sys::Compute(6, w);
    relic_sys::tree = savedTree;
    bool hasPrim = false, hasChild = false, hasInc = false;
    for (U32 i = 0; i < w.n; ++i) {
        hasPrim |= w.ids[i] == 1263200u;
        hasChild |= w.ids[i] == 1263214u;
        hasInc |= w.ids[i] == 1263210u;
    }
    if (!req(hasPrim && hasChild && hasInc && w.schoolMask == (EffectBit(1263200u) | EffectBit(1263210u)), "compute_child_and_mask")) return 16;

    // 4. Exercise the real Compute -> shop and recipient -> Apply paths,
    // including two power-only choices together and a different hero.
    for (U32 picks = 1; picks <= 3; ++picks) {
        relic_sys::tree = relic_sys::Tree{};
        relic_sys::tree.hero = 6;
        if (picks & 1u) relic_sys::tree.ae[relic_sys::tree.n++] = 0x80000000u | kAllSorcery;
        if (picks & 2u) relic_sys::tree.ae[relic_sys::tree.n++] = 0x80000000u | kAllFaith;
        relic_sys::Want owner{}, other{};
        relic_sys::Compute(6, owner);
        relic_sys::Compute(3, other);
        relic_sys::tree = savedTree;
        auto countId = [](const relic_sys::Want& who, U32 id) {
            U32 n = 0;
            for (U32 j = 0; j < who.n; ++j) n += who.ids[j] == id ? 1u : 0u;
            return n;
        };
        for (U32 id = 1263222u; id <= 1263233u; ++id) {
            const U32 bit = id == 1263222u || (id >= 1263224u && id <= 1263228u) ? 1u : 2u;
            if (!req(IsSchoolEffect(id) && !EffectBit(id) && !ChildEffect(id) &&
                     countId(owner, id) == ((picks & bit) ? 1u : 0u) && !countId(other, id), "all_owner_rows")) return 17;
        }
        if (!req(!owner.schoolMask, "all_zero_shop_mask")) return 18;
        for (const auto& p : kCatalystWeapons)
            if (!req(!WeaponMatches(p.id, owner.schoolMask), "all_shop_catalysts")) return 19;
        for (const auto& p : kShopMagicTables)
            if (!req(!ShopMagicTableMatches(int(p.id), owner.schoolMask), "all_shop_spells")) return 20;
        auto has = [&](U32 id) { return countId(owner, id) != 0u; };
        const U32 mask = RecipientMask(true, has);
        Frame f{};
        if (!req(!mask && !itemCache.tried && !magicCache.tried, "all_no_cache_before")) return 21;
        Apply(0, true, has, 0, f);
        if (!req(!f.n && !itemCache.tried && !magicCache.tried, "all_no_cache_after")) return 22;
        Restore(f);
        ApplyCached(mask, ic, mc, f, iw, mw);
        if (!req(!iw && !mw && !f.n && getItemW(0) == 100u && getItemW(1) == 100u &&
                 getMagicW(0) == 100u && getMagicW(1) == 150u, "all_drop_unchanged")) return 23;
        const U32 legacy = picks == 1u ? 1263207u : 1263204u;
        if (!req(RecipientMask(true, [&](U32 id) { return id == legacy || has(id); }) == EffectBit(legacy),
                 "all_keeps_other_pick")) return 24;
    }
    printf("SCHOOL_ODDS_SELFTEST_PASS|checks=24|coop_isolated|child_1263214_paired|all_owner_only|all_drop_shop_neutral|cold_cache_untouched\n");
    return 0;
}
}  // namespace school_odds_fixtures
