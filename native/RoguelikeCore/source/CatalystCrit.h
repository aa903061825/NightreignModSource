#pragma once
// 法杖、圣印记的处决 (MirrorReturn.h, a041_0317xx / 0318xx) counts as a sorcery / an incantation for damage boosts.
// The base damage lives in AtkParam_Pc 33005xx / 33505xx (magic) and 34005xx / 34505xx (holy) with isAddBaseAtk, which the game
// multiplies by the catalyst's own spell power. 3350 / 3450 are the catalysts' heroBehaviorVariationID: the Recluse hits with those. 强化致命一击 (throwAttackParamChange) already reaches it: it is a throw attack.
// 强化魔法 / 强化祷告 (magParamChange / miracleParamChange) are for hits of kind 3 / 4 only, and this hit is of kind 1 or 2
// (a weapon). So at the end of the native effect walk (0x503390, the relay of AllKnowingOath.h) the rows the game refused for
// the weapon but would take for a spell are multiplied in. A row the game already took is never counted twice.
// Boosts of one school or one faith need the tags of a real spell and stay out. 全知学派 / 全能信仰 are written as six rows, one
// per school, all held together: one of them counts.
namespace catalyst_crit {
namespace AK = all_knowing;
inline constexpr U32 kAllSorceries = 1263228u, kAllIncantations = 1263223u;
// 3 = the staff's critical, 4 = the seal's, 0 = any other attack. The rows belong to variations 3300 / 3400 and the Recluse's 3350 / 3450, catalysts only.
constexpr int SideOf(int atk) noexcept {
    const int judge = atk % 1000, base = atk - judge;
    const int side = base == 3300000 || base == 3350000 ? 3 : base == 3400000 || base == 3450000 ? 4 : 0;
    switch (judge) {
    case 500: case 510: case 530: case 550: case 560: case 561: return side;
    default: return 0;
    }
}
struct Sum { AK::Rates rates; unsigned rows[2]{}; bool whole{}; };
inline Sum Collect(UP frame, UP mgr, float correction, AK::Filter accepts, AK::Special special) noexcept {
    Sum s;
    alignas(16) U8 key[0x40]{};
    memcpy(key, reinterpret_cast<const void*>(frame + 0x108), 0x3C);   // 0x50F2A0
    const U8 own = key[0];
    const UP owner = Read<UP>(mgr + 0x10);
    const int weapon = Read<int>(frame - 0x8C), slot = Read<int>(frame + 0xC0);
    unsigned walked = 0;
    for (UP node = Read<UP>(mgr + 8); node; node = Read<UP>(node + 0x38)) {   // the same skips as the native walk
        if (++walked > 4096) return s;
        const UP row = Read<UP>(node);
        if (!row) continue;
        const int state = Read<std::uint16_t>(row + 0x156);
        if (state == 197 || state == 315 || state == 316 || state == 2121 || state == 2110) continue;
        if ((Read<U32>(node + 0x68) & 0x800C0003u) && !(weapon >= 0 && (Read<U8>(row + 0x353) & 1))) continue;
        key[0] = own;
        if (accepts(node, key, owner, weapon, slot)) continue;   // in the native product already
        const U32 id = Read<U32>(node + 8);
        for (int side = 3; side <= 4; ++side) {
            key[0] = static_cast<U8>(side);
            if (id != (side == 3 ? kAllSorceries : kAllIncantations) && !accepts(node, key, owner, weapon, slot)) continue;
            if (((state >= 123 && state <= 126) || state == 186) && !special(node, Read<int>(frame + 0xC4))) continue;
            s.rates.Add(side, row, (Read<U8>(row + 0x259) & 2) ? correction : 1.f);
            ++s.rows[side - 3];
        }
    }
    s.whole = true;
    return s;
}
// 百智的盟誓 gives a spell the better of both sides, element by element; the critical follows it.
inline float Factor(const Sum& s, int side, int element, bool held) noexcept {
    const float mine = s.rates.side[side - 3][element], other = s.rates.side[4 - side][element];
    const float v = held && other > mine ? other : mine;
    return std::isfinite(v) && v > 0.f ? v : 1.f;
}
inline void Apply(UP frame, UP mgr, float correction, int side, bool held, AK::Filter accepts, AK::Special special, Sum& s) noexcept {
    s = Collect(frame, mgr, correction, accepts, special);
    if (!s.whole) return;
    for (int i = 0; i < 5; ++i) {
        auto& product = *reinterpret_cast<float*>(frame + AK::Product[i]);
        const float v = product * Factor(s, side, i, held);
        if (std::isfinite(v)) product = v;
    }
}
inline std::atomic<unsigned> logged{};
inline void __fastcall AfterRates(UP frame, float correction) noexcept {
    AK::AfterRates(frame, correction);   // kinds 3 and 4; this one is neither
    const U8 kind = Read<U8>(frame + 0x108);
    if (kind == 3 || kind == 4) return;
    const int atk = Read<int>(frame + 0x108 + 0x34), side = SideOf(atk);
    if (!side) return;
    const UP mgr = Read<UP>(frame - 0x10);
    if (!mgr) return;
    __try {
        const bool held = AK::Held(mgr);
        Sum s;
        Apply(frame, mgr, correction, side, held, Fn<AK::Filter>(AK::FilterRva), Fn<AK::Special>(AK::SpecialRva), s);
        if (logged.fetch_add(1) < 24)
            Log("CATALYST_CRIT_RATES|atk=%d|kind=%u|throw=%u|sorcery=%u|incantation=%u|oath=%u|x=%.4f", atk, unsigned(kind),
                unsigned(Read<U8>(frame + 0x108 + 0x24)), s.rows[0], s.rows[1], unsigned(held), double(Factor(s, side, side == 3 ? 1 : 4, held)));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}

#ifdef NATIVE_SELFTEST
// Stand-in for 0x511010: weapon rows (+160 bit 6 here) for kinds 1/2, magic bit for 3, miracle bit for 4, tagged rows (+13A) never.
inline bool __fastcall TestAccept(UP node, const U8* key, UP, int, int) {
    const UP row = Read<UP>(node);
    if (Read<U8>(row + 0x13A)) return false;
    if (key[0] == 3) return (Read<U8>(row + 0x160) & 0x80) != 0;
    if (key[0] == 4) return (Read<U8>(row + 0x161) & 1) != 0;
    return (Read<U8>(row + 0x160) & 0x40) != 0;
}
inline bool __fastcall TestSpecial(UP, int) { return false; }
inline int SelfTest() noexcept {
    static_assert(SideOf(3300500) == 3 && SideOf(3300561) == 3 && SideOf(3400510) == 4 && SideOf(3400550) == 4);
    static_assert(SideOf(3350510) == 3 && SideOf(3350550) == 3 && SideOf(3450510) == 4 && SideOf(3450561) == 4 && !SideOf(3350520) && !SideOf(3351510));
    static_assert(!SideOf(3300520) && !SideOf(3300540) && !SideOf(3301510) && !SideOf(100510) && !SideOf(0) && !SideOf(-1) && !SideOf(3400562));
    alignas(16) static U8 node[10][0x80], row[10][0x380], mgr[0x20], stack[0x300];
    auto put = [](U8* p, auto v) { memcpy(p, &v, sizeof v); };
    auto at = [](U8* p) { return reinterpret_cast<UP>(p); };
    memset(node, 0, sizeof node); memset(row, 0, sizeof row); memset(mgr, 0, sizeof mgr); memset(stack, 0, sizeof stack);
    put(mgr + 8, at(node[0]));
    auto set = [&](int i, U32 id, int kinds, float f) {   // kinds: 1 weapon, 2 sorcery, 4 incantation
        put(node[i], at(row[i])); put(node[i] + 8, id); if (i < 9) put(node[i] + 0x38, at(node[i + 1]));
        row[i][0x160] = static_cast<U8>((kinds & 1 ? 0x40 : 0) | (kinds & 2 ? 0x80 : 0)); row[i][0x161] = kinds & 4 ? 1 : 0;
        for (int o : AK::RateField) put(row[i] + o, f);
    };
    set(0, 1, 7, 1.5f);                 // every attack: the game has it already
    set(1, 2, 2, 1.1f);                 // 强化魔法
    set(2, 3, 4, 1.3f);                 // 强化祷告
    set(3, 4, 2, 2.f); row[3][0x13A] = 47;   // one school
    set(4, 1263227, 2, 1.12f); row[4][0x13A] = 41;
    set(5, kAllSorceries, 2, 1.12f); row[5][0x13A] = 47;
    set(6, kAllIncantations, 4, 1.12f); row[6][0x13A] = 48;
    set(7, 5, 2, 3.f); put(node[7] + 0x68, 0x40000u);   // not active
    set(8, 6, 2, 3.f); put(row[8] + 0x156, std::uint16_t(123));   // a state that asks 0x511380
    set(9, 7, 6, 1.2f); row[9][0x259] = 2;   // sorceries and incantations, scaled per attack
    U8* f = stack + 0x100; put(f - 0x8C, -1);
    auto run = [&](int side, bool held, int element) {
        f[0x108] = 1;
        for (int o : AK::Product) put(f + o, 1.5f);
        Sum s; Apply(at(f), at(mgr), .5f, side, held, &TestAccept, &TestSpecial, s);
        return s.whole ? Read<float>(at(f) + AK::Product[element]) : 0.f;
    };
    auto same = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    const float staff = 1.5f * 1.1f * 1.12f * 1.1f, seal = 1.5f * 1.3f * 1.12f * 1.1f;
    if (!same(run(3, false, 1), staff) || !same(run(4, false, 4), seal)) return 1;
    if (!same(run(3, true, 1), seal) || !same(run(4, true, 4), seal)) return 2;   // 百智的盟誓: the better side
    put(row[1] + 0x3C, 0.f);            // a zero field is no change
    if (!same(run(3, false, 1), 1.5f * 1.12f * 1.1f) || !same(run(3, false, 0), staff)) return 3;
    put(node[9] + 0x38, at(node[0]));   // a broken list changes nothing
    if (run(3, false, 1) != 0.f || Read<float>(at(f) + AK::Product[1]) != 1.5f) return 4;
    puts("CATALYST_CRIT_SELFTEST_PASS|sides|not_twice|school_out|whole_school_once|oath|correction|loop");
    return 0;
}
#endif
}
inline void __fastcall all_knowing::RatesDone(UP frame, float correction) noexcept { catalyst_crit::AfterRates(frame, correction); helen_exec::Rates(frame); }
