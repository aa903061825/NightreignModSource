#pragma once
// 百智的盟誓. Both adjustments live in the derived values. Neither writes a source stat,
// effect, descriptor key, PARAM row, or a value used by the next recomputation.
namespace beast_ride { void HitRates(std::uintptr_t frame, float correction) noexcept; }   // 王狼合体 : a head's fire takes the boosts of spells, BeastKingRates.inc
namespace all_knowing {
inline constexpr U32 Card = recluse_latent::kCardAllKnowing;
inline constexpr int Cap = 255;
inline constexpr UP SumRva = 0x502300, OwnerRva = 0x5197E0, FilterRva = 0x511010, SpecialRva = 0x511380;
inline constexpr UP RateRva = 0x503390;
inline constexpr U8 RateBytes[]{0xF3,0x0F,0x10,0x4D,0x04};
inline bool enabled{}; // set once before Core publishes its patch transaction

inline bool Held(UP mgr) noexcept {
    if (!mgr) return false;
    const UP actor = Read<UP>(mgr + 0x10);
    if (!actor || Read<UP>(actor + 0x190) != mgr) return false;
    if (actor == LocalPlayer()) return HasAbility(actor, Card);   // includes a joining player's own casts
    if (Read<UP>(actor) != imageBase + 0x2C307F8 || !Read<UP>(actor + 0x5A0)) return false;
    // HasAbility deliberately refuses other players. Use the same native lookup on the caster copy.
    __try { return Fn<bool(__fastcall*)(UP, int)>(selection_abi::hasEffectRva)(mgr, int(Card)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

struct Pair { int intelligence, faith; };
constexpr Pair Equalize(Pair v, bool held) noexcept {
    if (!held) return v;
    const int best = std::max(v.intelligence, v.faith);
    return {best, best};
}
constexpr Pair FromSources(Pair base, Pair add, bool held) noexcept {
    return Equalize({std::clamp(base.intelligence + add.intelligence, 0, Cap),
                     std::clamp(base.faith + add.faith, 0, Cap)}, held);
}
inline Pair Current(UP pg) noexcept { return {Read<int>(pg + 0x1CC), Read<int>(pg + 0x1D0)}; }
inline void Store(UP pg, Pair v) noexcept {
    const Pair prev = Current(pg);
    if (prev.intelligence != v.intelligence) *reinterpret_cast<int*>(pg + 0x1CC) = v.intelligence;
    if (prev.faith != v.faith) *reinterpret_cast<int*>(pg + 0x1D0) = v.faith;
}
// Called by RelicLevels after all eight clamps in 0x20DA60, before the native change test.
// On this path +1CC/+1D0 have JUST been overwritten by input[5:7] + PGD[48:4C].
inline void __fastcall AfterClamp(UP pg) noexcept {
    __try {
        UP actor = 0;
        if (pg == LocalData()) actor = LocalPlayer();
        else {
            const UP world = Read<UP>(imageBase + 0x3C0F0A8);
            const int slot = Read<int>(pg + 8, -1);
            if (!world || slot < 0 || slot > 6) return;
            actor = Fn<UP(__fastcall*)(UP,int)>(OwnerRva)(world, slot); // same as 0x20DCD0
        }
        if (!actor || Read<UP>(actor + 0x5A0) != pg) return;
        const UP mgr = Read<UP>(actor + 0x190);
        if (mgr && Read<UP>(mgr + 0x10) == actor && Held(mgr)) Store(pg, Equalize(Current(pg), true));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}
// Recompute from actual base + active nodes for readers outside 0x20DA60. In particular,
// card acquisition/removal does not necessarily change the native 2123 count.
using SumFn = void(__fastcall*)(UP, int*);
inline Pair Fresh(UP pg, UP mgr, bool held, SumFn sum) noexcept {
    alignas(16) int add[8]{};
    sum(mgr, add);
    return FromSources({Read<int>(pg + 0x48), Read<int>(pg + 0x4C)}, {add[5], add[6]}, held);
}
template<class T> inline void ForReader(UP actor, UP pg, T& intel, T& faith) noexcept {
    if (!enabled || !actor || !pg || Read<UP>(actor + 0x5A0) != pg) return;
    const UP mgr = Read<UP>(actor + 0x190);
    if (!Held(mgr)) return;
    __try {
        const Pair v = Fresh(pg, mgr, true, Fn<SumFn>(SumRva));
        intel = static_cast<T>(v.intelligence); faith = static_cast<T>(v.faith);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}
struct Watch {
    UP applied{};
    void Update(UP pg, UP mgr, bool held, SumFn sum) noexcept {
        if (held || applied == pg) Store(pg, Fresh(pg, mgr, held, sum));
        applied = held ? pg : 0;
    }
    bool Poll(UP actor) noexcept {
        if (!enabled || !actor) return false;
        const UP pg = Read<UP>(actor + 0x5A0), mgr = Read<UP>(actor + 0x190);
        if (!pg || !mgr || Read<UP>(mgr + 0x10) != actor) return false;
        const bool held = Held(mgr);
        __try { Update(pg, mgr, held, Fn<SumFn>(SumRva)); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        return held;
    }
};

inline constexpr int RateField[]{0x38, 0x3C, 0x40, 0x44, 0x1DC}; // physical, magic, fire, lightning, holy
// First of the two native products for each element, relative to RBP in 0x502830.
// +0x8C/+0xB4/+0xBC/-0x1C/-0x14 hold the second group. Both groups are multiplied at the end.
inline constexpr int Product[]{0x88, 0xB0, 0xB8, -0x20, -0x18};
struct Rates {
    float side[2][5]{{1,1,1,1,1}, {1,1,1,1,1}};
    void Add(int kind, UP row, float scale) noexcept {
        for (int i = 0; i < 5; ++i) {
            const float value = Read<float>(row + RateField[i], 1.f);
            if (value == 0.f || value == 1.f) continue; // native getter skips a zero field
            side[kind - 3][i] *= (value - 1.f) * scale + 1.f;
        }
    }
    void Apply(UP frame, int kind) const noexcept {
        for (int i = 0; i < 5; ++i) {
            const float mine = side[kind - 3][i], other = side[4 - kind][i];
            if (!(other > mine && mine > 0.f) || !std::isfinite(other)) continue;
            auto& product = *reinterpret_cast<float*>(frame + Product[i]);
            const float v = static_cast<float>(double(product) * other / mine);
            if (std::isfinite(v)) product = v;
        }
    }
};
using Filter = bool(__fastcall*)(UP, const U8*, UP, int, int);
using Special = bool(__fastcall*)(UP, int);
inline int ExclusiveKind(UP row) noexcept {
    const bool mag = (Read<U8>(row + 0x160) & 0x80) != 0;
    const bool mir = (Read<U8>(row + 0x161) & 1) != 0;
    if (mag == mir || Read<U8>(row + 0x13A) || Read<U8>(row + 0x13B) || Read<U8>(row + 0x328)) return 0;
    return mag ? 3 : 4;
}
// Replay only the *selection* of untagged single-side rows, in the game's list order.
// Each row is tested under its own kind, including restrictions beyond the two switches.
// Shared, tagged and other multipliers already in the native products are left there once.
inline void Compare(UP frame, UP mgr, float correction, Filter accepts, Special special) noexcept {
    alignas(16) U8 key[0x40]{};
    memcpy(key, reinterpret_cast<const void*>(frame + 0x108), 0x3C); // 0x50F2A0
    const int kind = key[0];
    if (kind != 3 && kind != 4) return;
    const UP owner = Read<UP>(mgr + 0x10);
    const int weapon = Read<int>(frame - 0x8C), slot = Read<int>(frame + 0xC0);
    Rates rates;
    unsigned walked = 0;
    for (UP node = Read<UP>(mgr + 8); node; node = Read<UP>(node + 0x38)) {
        if (++walked > 4096) return;
        const UP row = Read<UP>(node);
        if (!row) continue;
        const int side = ExclusiveKind(row);
        if (!side) continue;
        const int state = Read<std::uint16_t>(row + 0x156);
        if (state == 197 || state == 315 || state == 316 || state == 2121 || state == 2110) continue;
        if ((Read<U32>(node + 0x68) & 0x800C0003u) && !(weapon >= 0 && (Read<U8>(row + 0x353) & 1))) continue;
        key[0] = static_cast<U8>(side);
        if (!accepts(node, key, owner, weapon, slot)) continue;
        if (((state >= 123 && state <= 126) || state == 186) && !special(node, Read<int>(frame + 0xC4))) continue;
        rates.Add(side, row, (Read<U8>(row + 0x259) & 2) ? correction : 1.f);
    }
    rates.Apply(frame, kind);
}
inline void __fastcall AfterRates(UP frame, float correction) noexcept {
    const U8 kind = Read<U8>(frame + 0x108);
    if (kind != 3 && kind != 4) { ::beast_ride::HitRates(frame, correction); return; }
    const UP mgr = Read<UP>(frame - 0x10);
    if (!Held(mgr)) return;
    __try { Compare(frame, mgr, correction, Fn<Filter>(FilterRva), Fn<Special>(SpecialRva)); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return; }
}

// 0x503390: end of the effect walk, before either product is loaded. RSP is 16-byte
// aligned with outgoing home space, volatile registers dead. RBP = RSP + 0x100.
// XMM13 still holds the row correction for +259 bit 1. Replay the displaced load.
inline Code RateRelay(UP target, UP back) {
    Code c;
    c.bytes({0x48,0x8B,0xCD,0x41,0x0F,0x28,0xCD,0x48,0xB8}); // rcx=rbp, xmm1=xmm13
    c.u64(target); c.bytes({0xFF,0xD0});
    c.b.insert(c.b.end(), std::begin(RateBytes), std::end(RateBytes));
    c.absolute(back);
    return c;
}
inline void AppendStats(Code& c, UP target) {
    c.bytes({0x48,0x8B,0xCB,0x48,0xB8}); c.u64(target); c.bytes({0xFF,0xD0}); // rcx=rbx=PGD
}
inline bool Guards() noexcept {
    auto check = [](UP at, std::initializer_list<U8> bytes) { return ExactGuard(at, bytes.begin(), bytes.size()); };
    return check(0x20DA74,{0x4C,0x8D,0xA9,0xB8,1,0,0,0x48,0x8B,0xD9}) &&
        check(SumRva,{0x48,0x8B,0xC4,0x41,0x56,0x48,0x83,0xEC,0x20}) &&
        check(OwnerRva,{0x48,0x89,0x5C,0x24,0x18,0x55,0x57,0x41,0x56}) &&
        check(0x50283F,{0x48,0x8D,0xA8,0xA8,0xFD,0xFF,0xFF,0x48,0x81,0xEC,0x18,3,0,0}) &&
        check(0x502A4B,{0x44,0x89,0x8D,0xC0,0,0,0,0x44,0x89,0x44,0x24,0x74}) &&
        check(0x502A5E,{0x48,0x89,0x4D,0xF0}) && check(0x502BA0,{0x48,0x8D,0x8D,8,1,0,0}) &&
        check(0x502BD6,{0xF3,0x44,0x0F,0x10,0x6C,0x24,0x60}) &&
        check(0x502C6B,{0xE8,0xA0,0xE3,0,0}) && check(0x502DC2,{0xE8,0xB9,0xE5,0,0}) &&
        check(FilterRva,{0x48,0x89,0x5C,0x24,0x18,0x48,0x89,0x74,0x24,0x20}) &&
        check(SpecialRva,{0x48,0x8B,1,0x45,0x32,0xC0}) &&
        check(0x50338A,{0x0F,0x85,0x58,0xF8,0xFF,0xFF}) && ExactGuard(RateRva, RateBytes, sizeof RateBytes) &&
        check(0x50359E,{0xF3,0x0F,0x59,0x85,0x88,0,0,0}) &&
        check(0x503642,{0xF3,0x0F,0x59,0x85,0xB0,0,0,0}) &&
        check(0x503658,{0xF3,0x0F,0x59,0x85,0xB8,0,0,0}) &&
        check(0x50366E,{0xF3,0x0F,0x59,0x45,0xE0}) && check(0x503681,{0xF3,0x0F,0x59,0x45,0xE8});
}
inline void __fastcall RatesDone(UP frame, float correction) noexcept;   // CatalystCrit.h: AfterRates, then the criticals of staves and seals
// Place both hooks in the existing transaction or leave the original level stub untouched.
inline void Prepare(U8* memory, UP start, std::vector<Patch>& patches, Code& stats, size_t room) {
    constexpr UP at = 0xFF70, end = 0xFFA0; // after eng::LevelDoneEnd
    if (!Guards() || !std::all_of(memory + at, memory + end, [](U8 v) { return !v; })) {
        Log("ALL_KNOWING_DISABLED|guard_or_relay"); return;
    }
    Code r = RateRelay(reinterpret_cast<UP>(&RatesDone), imageBase + RateRva + sizeof RateBytes);
    Code extra; AppendStats(extra, reinterpret_cast<UP>(&AfterClamp));
    auto p = JumpPatch(imageBase + RateRva, RateBytes, sizeof RateBytes, start + at);
    if (!p.address || r.b.size() > end - at || extra.b.size() > room) { Log("ALL_KNOWING_DISABLED|space"); return; }
    memcpy(memory + at, r.b.data(), r.b.size());
    stats.b.insert(stats.b.end(), extra.b.begin(), extra.b.end());
    patches.push_back(p);
    enabled = true;
    Log("ALL_KNOWING_READY|stat=20DB31|rate=503390");
}
} // namespace all_knowing
