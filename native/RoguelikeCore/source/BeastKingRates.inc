// 王狼合体: a head's fire, breathed or spat, counts as a sorcery and an incantation too. Included by BeastKing.inc inside namespace beast_ride::king.
// beast) and the game's own filter reads them. 魔法 and 祷告 are not tags: it takes magParamChange / miracleParamChange rows only for a hit of kind 3 / 4, and ours is of neither.
// So at the end of its walk over the player's effects (0x503390, the relay of AllKnowingOath.h) the rows it refused but would take for a spell are multiplied in, each once,
// also one that is for sorceries and incantations alike. A boost of one school or one faith asks for the tag of a real spell and stays out; 全知学派 and 全能信仰 are six rows
// each, all held together, and one of them counts (as CatalystCrit.h does for the criticals of staves and seals).
// The burst of the ball keeps what its ball was given: a child bullet copies the finished attack of its parent (0x350FB0).
namespace spell {
namespace AK = ::all_knowing;
inline constexpr U32 kEverySchool = 1263228u, kEveryFaith = 1263223u;
constexpr bool Fiery(U32 attack) noexcept { return attack == kBlow + FireMid || attack == kBlow + FireSide || attack == kBlow + Ball; }
struct Sum { float by[5]{1, 1, 1, 1, 1}; unsigned rows{}; bool whole{}; };
inline Sum Collect(UP frame, UP mgr, float correction, AK::Filter accepts, AK::Special special) noexcept {
    Sum s; alignas(16) U8 key[0x40]{}; memcpy(key, reinterpret_cast<const void*>(frame + 0x108), 0x3C); const U8 own = key[0];   // 0x50F2A0
    const UP owner = Read<UP>(mgr + 0x10); const int weapon = Read<int>(frame - 0x8C), slot = Read<int>(frame + 0xC0); unsigned walked = 0;
    for (UP node = Read<UP>(mgr + 8); node; node = Read<UP>(node + 0x38)) {                // the same skips as the game's walk
        if (++walked > 4096) return s; const UP row = Read<UP>(node); if (!row) continue; const int state = Read<std::uint16_t>(row + 0x156);
        if (state == 197 || state == 315 || state == 316 || state == 2121 || state == 2110) continue;
        if ((Read<U32>(node + 0x68) & 0x800C0003u) && !(weapon >= 0 && (Read<U8>(row + 0x353) & 1))) continue;
        key[0] = own; if (accepts(node, key, owner, weapon, slot)) continue;               // counted by the game already
        const U32 id = Read<U32>(node + 8); bool ours = id == kEverySchool || id == kEveryFaith;
        for (U8 kind = 3; kind <= 4 && !ours; ++kind) { key[0] = kind; ours = accepts(node, key, owner, weapon, slot); }
        if (!ours || (((state >= 123 && state <= 126) || state == 186) && !special(node, Read<int>(frame + 0xC4)))) continue;
        const float scale = (Read<U8>(row + 0x259) & 2) ? correction : 1.f; ++s.rows;
        for (int i = 0; i < 5; ++i) if (const float v = Read<float>(row + AK::RateField[i], 1.f); v != 0.f && v != 1.f) s.by[i] *= (v - 1.f) * scale + 1.f;   // zero: no change
    }
    s.whole = true; return s;
}
inline void Apply(UP frame, const Sum& s) noexcept {
    if (!s.whole || !s.rows) return;
    for (int i = 0; i < 5; ++i) { auto& product = *reinterpret_cast<float*>(frame + AK::Product[i]); const float v = product * s.by[i]; if (s.by[i] > 0.f && std::isfinite(v)) product = v; }
}
inline void Done(UP frame, float correction) noexcept {
    const U32 attack = Read<U32>(frame + 0x108 + 0x34); if (!Fiery(attack)) return;
    __try {
        const UP mgr = Read<UP>(frame - 0x10); if (!mgr) return; const Sum s = Collect(frame, mgr, correction, Fn<AK::Filter>(AK::FilterRva), Fn<AK::Special>(AK::SpecialRva));
        const float game = Read<float>(frame + AK::Product[2], 0.f); Apply(frame, s); static std::atomic<U32> said{};
        if (said.fetch_add(1) < 40) Log("BEAST_KING_RATES|kind=%u|as=%u|whole=%u|spells=%u|fire=%.4f|of_the_game=%.4f", attack - kBlow, unsigned(Read<U8>(frame + 0x108)), unsigned(s.whole), s.rows, double(s.by[2]), double(game));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}
#ifdef NATIVE_SELFTEST
// Stand-in for 0x511010: +0x158 as the game's (0 any, 3 spells only), the two switches, and a tag in +0x13A that only 105 answers.
inline bool __fastcall TestAccept(UP node, const U8* key, UP, int, int) {
    const UP row = Read<UP>(node); const U8 tag = Read<U8>(row + 0x13A); if (tag && tag != 105) return false;
    if (key[0] == 3) return (Read<U8>(row + 0x160) & 0x80) != 0; if (key[0] == 4) return (Read<U8>(row + 0x161) & 1) != 0; return Read<U8>(row + 0x158) == 0;
}
inline bool __fastcall TestSpecial(UP, int) { return false; }
inline int Fixtures() noexcept {
    static_assert(Fiery(1264183u) && Fiery(1264184u) && Fiery(1264186u) && !Fiery(1264180u) && !Fiery(1264182u) && !Fiery(1264185u) && !Fiery(1264187u) && !Fiery(~0u));
    alignas(16) static U8 node[11][0x80], row[11][0x380], mgr[0x20], stack[0x300]; const auto put = [](U8* p, auto v) { memcpy(p, &v, sizeof v); }; const auto at = [](U8* p) { return reinterpret_cast<UP>(p); };
    memset(node, 0, sizeof node); memset(row, 0, sizeof row); memset(mgr, 0, sizeof mgr); memset(stack, 0, sizeof stack); put(mgr + 8, at(node[0]));
    const auto set = [&](int i, U32 id, U8 wep, bool mag, bool mir, U8 tag, float f) {
        put(node[i], at(row[i])); put(node[i] + 8, id); if (i < 10) put(node[i] + 0x38, at(node[i + 1])); row[i][0x158] = wep; row[i][0x160] = mag ? 0x80 : 0; row[i][0x161] = mir ? 1 : 0; row[i][0x13A] = tag; for (int o : AK::RateField) put(row[i] + o, f);
    };
    set(0, 1, 0, true, true, 0, 1.5f);            // every attack: the game has it
    set(1, 2, 0, true, true, 105, 1.07f);         // the ranged card, by its tag: the game has it
    set(2, 3, 3, true, false, 0, 1.1f);           // 强化魔法
    set(3, 4, 3, false, true, 0, 1.3f);           // 强化祷告
    set(4, 5, 3, true, true, 0, 1.15f);           // both in one row: once
    set(5, 1263201, 0, true, false, 2, 1.15f);    // one school
    set(6, 1263227, 0, true, false, 12, 1.12f); set(7, kEverySchool, 0, true, false, 47, 1.12f); set(8, kEveryFaith, 0, false, true, 24, 1.12f);
    set(9, 6, 3, true, false, 0, 3.f); put(node[9] + 0x68, U32(0x40000));                 // not active
    set(10, 7, 3, true, true, 0, 1.2f); row[10][0x259] = 2;                               // scaled per attack
    U8* f = stack + 0x100; put(f - 0x8C, int(-1)); const auto run = [&](int i) { f[0x108] = 0; for (int o : AK::Product) put(f + o, 2.f); const Sum s = Collect(at(f), at(mgr), .5f, &TestAccept, &TestSpecial); Apply(at(f), s); return Read<float>(at(f) + AK::Product[i]); };
    const auto near_ = [](float a, float b) { return std::fabs(a - b) < 1e-3f; }; const float all = 2.f * 1.1f * 1.3f * 1.15f * 1.12f * 1.12f * 1.1f;
    for (int i = 0; i < 5; ++i) if (!near_(run(i), all)) return 66;
    put(row[2] + 0x40, 0.f); if (!near_(run(2), all / 1.1f) || !near_(run(0), all)) return 67;   // a zero field is no change
    put(node[10] + 0x38, at(node[0])); if (run(2) != 2.f) return 68;                             // a broken list changes nothing
    return 0;
}
#endif
}   // namespace spell
