#include "WylderEnchantCases.generated.h"
static unsigned wylderChecks = 0;
static void TestWylderEnchant() {
    std::array<unsigned char, 512> owner{};
    std::array<unsigned char, 32> manager{};
    std::array<unsigned char, 136> record{};
    std::array<unsigned char, 1024> effect{};
    Put(owner.data(), 0, imageBase + kPlayerVtableRva);
    Put(owner.data(), 8, std::uint64_t(1));
    Put(owner.data(), 0x190, manager.data());
    Put(manager.data(), 8, record.data());
    Put(record.data(), 0, effect.data());
    expectedActor = owner.data();
    auto apply = [&](int incoming, bool allowed) {
        expectedId = incoming;
        const int previous = calls;
        const bool result = HookApply(owner.data(), incoming, (void*)0x1234,
            (void*)0x5678, (void*)0x9abc, true, false, true, false, true, -12345);
        assert(result == allowed && calls == previous + (allowed ? 1 : 0));
        assert(context.actor == ActorKind::Unknown && context.incoming == 0);
        ++wylderChecks;
    };
    for (const auto& row : kWylderEnchantCases) {
        Put(record.data(), 8, row.id);
        Put(effect.data(), 0x13e, row.category);
        Put(effect.data(), 0x140, row.priority);
        for (int incoming : {7020002, 7020004, 1267008, 1267009, 7170102, 7170107, 3148, 3158, 3183, 3198, 3318, 12003019, 12003020})
            apply(incoming, row.id == incoming || row.category != WylderEnchant::Category(incoming) || WylderEnchant::Replaces(incoming, row.id));
    }
    for (int incoming : {7020002, 7020004, 1267008, 1267009, 7170102, 7170107, 3148, 3158, 3183, 3198, 3318, 12003019, 12003020}) {
        Put(record.data(), 8, WylderEnchant::Category(incoming) == 162 ? 989146001 : 99981009);
        Put(effect.data(), 0x13e, WylderEnchant::Category(incoming));
        for (std::uint32_t flags : {1U, 2U, 0x80000000U, 0x80000003U}) {
            Put(record.data(), 0x68, flags); apply(incoming, true);
        }
        for (std::uint32_t flags : {0U, 0x40000U, 0x80000U, 0xc0000U}) {
            Put(record.data(), 0x68, flags); apply(incoming, false);
        }
        Put(record.data(), 0x68, 0U);
        Put(manager.data(), 8, static_cast<void*>(nullptr)); apply(incoming, true);
        Put(manager.data(), 8, record.data());
        Put(record.data(), 8, incoming); apply(incoming, true); // Own refresh.
        Put(record.data(), 8, 12536062);
        Put(record.data(), 0x38, record.data()); apply(incoming, false);
        Put(record.data(), 0x38, static_cast<void*>(nullptr));
        Put(record.data(), 0, static_cast<void*>(nullptr)); apply(incoming, false);
        Put(record.data(), 0, effect.data());
        Put(owner.data(), 0x190, static_cast<void*>(nullptr)); apply(incoming, false);
        Put(owner.data(), 0x190, manager.data());
        Put(owner.data(), 8, std::uint64_t(0)); apply(incoming, false);
        Put(owner.data(), 8, std::uint64_t(1));
    }
    // The guard only owns the Wylder fire and relic rot requests, not normal enchant changes
    // (nor the rot triggers 7170104/7170109 or the left rot on the right hand's category).
    Put(record.data(), 8, 12536062);
    Put(effect.data(), 0x13e, std::uint16_t(162));
    for (int id : {7020000, 7020001, 7020003, 7170100, 7170101, 7170104, 7170107, 7170109, 12536062, 989146001}) apply(id, true);
    // : 斑斓 yields to enchants HKS cannot name (ids past 2^24), refreshes itself
    for (int big : {99016023, 99206004, 97040015, 18710003}) {
        Put(record.data(), 8, big);
        for (int incoming : {3148, 3158, 3183, 3198, 3318}) apply(incoming, false);
    }
    Put(record.data(), 8, 3198); apply(3198, true); apply(3318, false);
    //  磨砺大剑 fire yields to the same hand's Dragonbolt grease (Ironeye video), refreshes itself, ignores the other hand
    for (int grease : {16440007, 16440009, 16440011}) {
        Put(record.data(), 8, grease); Put(effect.data(), 0x13e, std::uint16_t(162));
        apply(12003019, false); apply(12003020, true);
        Put(effect.data(), 0x13e, std::uint16_t(163));
        apply(12003019, true); apply(12003020, false);
    }
    Put(effect.data(), 0x13e, std::uint16_t(162));
    Put(record.data(), 8, 12003019); apply(12003019, true); apply(7020002, false);
    Put(record.data(), 8, 7020002); apply(12003019, false);
    //  the purple fire takes the orange one's place, never the other way round, and keeps off a grease
    apply(1267008, true); apply(1267009, true); Put(record.data(), 8, 1267008); apply(1267008, true); apply(7020002, false);
    Put(record.data(), 8, 16440007); apply(1267008, false);
    Put(effect.data(), 0x13e, std::uint16_t(163)); apply(1267009, false);
    Put(record.data(), 8, 7020004); apply(1267009, true); apply(1267008, true); Put(record.data(), 8, 1267009); apply(7020004, false);
    Put(effect.data(), 0x13e, std::uint16_t(162));
    Put(effect.data(), 0x13e, std::uint16_t(163)); Put(record.data(), 8, 12003020); apply(12003020, true); apply(12003019, true);
    Put(effect.data(), 0x13e, std::uint16_t(163)); apply(3198, true);
    Put(effect.data(), 0x13e, std::uint16_t(162)); Put(record.data(), 8, 12536062);
    Put(owner.data(), 0, imageBase + kEnemyVtableRva); apply(7020002, true); apply(7170102, true); apply(3198, true);
    Put(owner.data(), 0, std::uintptr_t(0)); apply(7020002, true);
    Put(owner.data(), 0, imageBase + kPlayerVtableRva);
    // The reader is injected only for failure/identity tests; production uses
    // the exact same bounded Inspect function and safe native memory reader.
    for (unsigned failAt = 1; failAt <= 11; ++failAt) {
        unsigned reads = 0;
        auto fail = [&](std::uintptr_t at, void* out, std::size_t n) {
            if (++reads == failAt) return false;
            return ReadWylderEnchant(at, out, n);
        };
        assert(WylderEnchant::Inspect(reinterpret_cast<std::uintptr_t>(owner.data()), 7020002, fail)
            == WylderEnchant::Decision::Unavailable);
        ++wylderChecks;
    }
    auto changed = [&](std::uintptr_t at, void* out, std::size_t n) {
        const bool ok = ReadWylderEnchant(at, out, n);
        if (at == reinterpret_cast<std::uintptr_t>(owner.data()) + 8 && n == 8) {
            const auto h = *static_cast<std::uint64_t*>(out);
            Put(owner.data(), 8, h + 1);
        }
        return ok;
    };
    assert(WylderEnchant::Inspect(reinterpret_cast<std::uintptr_t>(owner.data()), 7020002, changed)
        == WylderEnchant::Decision::Unavailable);
    ++wylderChecks;
    assert(WylderEnchant::Inspect(1, 7020002, ReadWylderEnchant) == WylderEnchant::Decision::Unavailable);
    ++wylderChecks;
    printf("WYLDER_ENCHANT_PRESERVE_PASS checks=%u real_param_rows=%zu\n", wylderChecks, std::size(kWylderEnchantCases));
}
