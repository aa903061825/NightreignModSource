// 特异地形 draw (the 出征设置 page's 特异地形 tab, terrain_model.h): which terrain an expedition gets, decided in
// the game's own map chooser 0x6B2AA0 (single caller 0x6AEE23; host and solo only, [exe+3C21EC8]+0xC 0 or 3).
// The chooser takes the nightlord target's MapPatternSet rows with weight > 0 in its column (2 = chaosMatchWeight:
// 深夜, 永夜 and 深渊; other columns the s32 at +0), then, with more than one candidate, its forced list (arg 11, terrain
// bytes 1..5, the first that has a candidate wins) or else its mask list (arg 12: terrain k 1..5 stays only if every
// byte has bit k; 0 always stays), then draws by weight. Here, in its place:
//   column 2, native forced list empty, settings loaded: one terrain drawn from the page's shares (terrain::Shares on
//     this target's live weights; the native mask still rules out what it rules out), then forced {t} with mask {0}
//     behind it (a terrain without a candidate falls back to the usual map), or for the usual map forced {} mask {0};
//   anything else: the native call untouched.
// 贝瑞特's sets carry weight 0 (the game never draws them by itself): for a forced 6 its set's weight in the column is
// 1 for the duration of the call and put back right after. The forced loop's 1..5 check takes 6 (0x6B3866 04 → 05).
// Its patterns are 5200+, which the chooser skips without the DLC byte, so 6 needs it; and belurat::ready.
// The draw is a pure function of the expedition seed (arg 13), the target and the settings.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MinHook.h"
#include "abyss_belurat.h"
#include "abyss_code_patch.h"
#include "abyss_map_pattern.h"
#include "terrain_model.h"

namespace terrain_draw {
using UP = std::uintptr_t;
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using LogFn = void (*)(const char*, ...);

inline constexpr UP kChooser = 0x6B2AA0, kRowLookup = 0xE7FEE0, kNet = 0x3C21EC8;
inline constexpr U8 kRandomColumn = 2;
inline constexpr U8 kChooserHead[16] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xAC};
inline constexpr U8 kSite13[2] = {0x3C, 0x04}, kSite13New[2] = {0x3C, 0x05};

inline UP image = 0;
inline LogFn logger = nullptr;
inline std::atomic<bool> installed{false};
inline std::atomic<unsigned> logged{0};

// The page's settings for the hook: 0 = not loaded yet.
inline std::atomic<U32> packed{0};
inline U32 Pack(const terrain::Settings& s) { return 0x10000u | s.on | (U32(s.tier) << 8); }
inline bool Unpack(U32 v, terrain::Settings& s) {
    if (!(v & 0x10000u)) return false;
    s.on = U8(v & terrain::kAllOn);
    s.tier = U8(std::min<U32>((v >> 8) & 0xFF, terrain::Always));
    return true;
}

template <class T> T Native(UP rva) noexcept { return reinterpret_cast<T>(image + rva); }

struct Vec { void* alloc; U8* begin; U8* end; U8* cap; };
using ChooseFn = bool(__fastcall*)(UP, UP, UP, UP, int*, U8*, UP, UP, UP, UP, Vec*, Vec*, UP, UP);
inline ChooseFn original = nullptr;

// ---- pure parts (tools/belurat_test.cpp) ----
inline int EffectiveLord(int lord, bool dlc) { return (lord == 8 || lord == 9) && !dlc ? 0 : lord; }
inline int BeluratSet(int lord) { return lord < 8 ? lord * 10 + 6 : 1000 + lord * 10 + 6; }
inline double Unit(U32 seed, int lord) {
    std::uint64_t z = ((std::uint64_t(seed) << 8) | U8(lord)) + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) * (1.0 / 9007199254740992.0);
}
inline int Pick(const double p[terrain::kSlots], double u) {
    double acc = 0;
    int last = 0;
    for (int t = 0; t < terrain::kSlots; ++t) {
        if (p[t] <= 0) continue;
        last = t;
        acc += p[t];
        if (u < acc) return t;
    }
    return last;
}
// The card bits the native mask leaves (bit k of every byte keeps terrain k; 贝瑞特 isn't in it).
inline U8 MaskAllows(const U8* begin, const U8* end) {
    U8 bits = terrain::kAllOn;
    for (const U8* b = begin; b && b < end && b - begin < 64; ++b)
        for (int t = 1; t <= 5; ++t) if (!(*b & (1u << t))) bits &= U8(~terrain::Bit(t));
    return bits;
}

// ---- game reads ----
struct RowRef { std::int32_t id; std::int32_t pad; U8* row; };
inline U8* SetRow(int id) noexcept {
    RowRef r{-1, 0, nullptr};
    __try { Native<void(__fastcall*)(RowRef*, int)>(kRowLookup)(&r, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    return r.row;
}
inline int RowWeight(const U8* row, U8 col) noexcept {
    __try { return col == kRandomColumn ? int(*reinterpret_cast<const std::uint16_t*>(row + 0xE)) : *reinterpret_cast<const std::int32_t*>(row); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// One target's 深夜 weights by terrain, live and unmodded (the 1000s rows only with the DLC).
inline bool LiveDraw(int lord, bool dlc, terrain::Draw& d) {
    d = {};
    if (!image) return false;
    bool any = false;
    for (int t = 0; t < 6; ++t)
        for (int base : {0, 1000}) {
            if (base && !dlc) continue;
            const int id = base + lord * 10 + t;
            if (const U8* row = SetRow(id)) {
                const int w = RowWeight(row, kRandomColumn);
                if (w > 0) { d.own[t] += w; any = true; }
            }
            d.van[t] += map_pattern::VanillaWeight(id);
        }
    d.FillBelurat();
    return any;
}
// The page's numbers: the base target with the DLC.
inline bool PageDraw(terrain::Draw& d) { return installed.load() && LiveDraw(0, true, d); }

inline bool HostOrSolo() noexcept {
    __try {
        const UP net = *reinterpret_cast<const UP*>(image + kNet);
        if (!net) return false;
        const int s = *reinterpret_cast<const int*>(net + 0xC);
        return s == 0 || s == 3;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Empty(const Vec* v) noexcept {
    __try { return v->begin == v->end; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Peek(const Vec* v, char* out, std::size_t size) noexcept {
    out[0] = 0;
    __try {
        std::size_t at = 0;
        for (const U8* b = v->begin; b && b < v->end && b - v->begin < 8 && at + 4 < size; ++b) at += std::size_t(_snprintf_s(out + at, size - at, _TRUNCATE, at ? ",%02x" : "%02x", *b));
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}

// 贝瑞特's set, drawable for the call.
struct Lift { U8* row = nullptr; U8 col = 0; std::int32_t s32 = 0; std::uint16_t u16 = 0; bool raised = false; };
inline Lift Raise(U8* row, U8 col) noexcept {
    Lift l;
    l.row = row;
    l.col = col;
    __try {
        if (col == kRandomColumn) {
            auto* w = reinterpret_cast<std::uint16_t*>(row + 0xE);
            l.u16 = *w;
            if (!l.u16) { *w = 1; l.raised = true; }
        } else {
            auto* w = reinterpret_cast<std::int32_t*>(row);
            l.s32 = *w;
            if (l.s32 <= 0) { *w = 1; l.raised = true; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { l.raised = false; }
    return l;
}
inline void Lower(const Lift& l) noexcept {
    if (!l.raised) return;
    __try {
        if (l.col == kRandomColumn) *reinterpret_cast<std::uint16_t*>(l.row + 0xE) = l.u16;
        else *reinterpret_cast<std::int32_t*>(l.row) = l.s32;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool CallLifted(const Lift& lift, UP a1, UP a2, UP a3, UP a4, int* pattern, U8* terrainOut, UP col, UP lord, UP a9, UP a10,
                       Vec* forced, Vec* mask, UP seed, UP dlc) {
    __try { return original(a1, a2, a3, a4, pattern, terrainOut, col, lord, a9, a10, forced, mask, seed, dlc); }
    __finally { Lower(lift); }
}

inline bool __fastcall Choose(UP a1, UP a2, UP a3, UP a4, int* pattern, U8* terrainOut, UP colArg, UP lordArg, UP a9, UP a10,
                              Vec* forced, Vec* mask, UP seedArg, UP dlcArg) {
    const U8 col = U8(colArg), lord = U8(lordArg);
    const bool dlc = U8(dlcArg) != 0;
    const U32 seed = U32(seedArg);
    if (!forced || !mask || !HostOrSolo()) return original(a1, a2, a3, a4, pattern, terrainOut, colArg, lordArg, a9, a10, forced, mask, seedArg, dlcArg);
    const int eff = EffectiveLord(lord, dlc);
    U8* beluratRow = belurat::ready.load() && dlc && lord < 10 ? SetRow(BeluratSet(eff)) : nullptr;
    int t = -1;
    const char* why = "native";
    double p[terrain::kSlots]{};
    terrain::Settings s;
    if (col == kRandomColumn && Empty(forced) && Unpack(packed.load(std::memory_order_acquire), s)) {
        terrain::Draw d;
        if (LiveDraw(eff, dlc, d)) {
            U8 on = U8(s.on & MaskAllows(mask->begin, mask->end));
            if (!beluratRow) on &= U8(~terrain::Bit(6));
            terrain::Shares(d, on, s.tier, p);
            t = Pick(p, Unit(seed, lord));
            why = "page";
        } else why = "no_rows";
    }
    char nativeForced[40], nativeMask[40];
    const bool note = logger && logged.fetch_add(1) < 64;
    if (note) { Peek(forced, nativeForced, sizeof nativeForced); Peek(mask, nativeMask, sizeof nativeMask); }
    if (t < 0) {
        const bool r = original(a1, a2, a3, a4, pattern, terrainOut, colArg, lordArg, a9, a10, forced, mask, seedArg, dlcArg);
        if (note) logger("ABYSS_TERRAIN_DRAW|why=%s|col=%u|lord=%u|dlc=%u|seed=%08x|forced=%s|mask=%s|ok=%u|pattern=%d|terrain=%u", why, col, lord,
                         unsigned(dlc), seed, nativeForced, nativeMask, unsigned(r), pattern ? *pattern : -2, terrainOut ? unsigned(*terrainOut) : 255u);
        return r;
    }
    U8 forcedByte = U8(t), maskByte = 0;
    Vec f{forced->alloc, &forcedByte, &forcedByte + (t ? 1 : 0), &forcedByte + 1};
    Vec m{mask->alloc, &maskByte, &maskByte + 1, &maskByte + 1};
    const Lift lift = t == 6 ? Raise(beluratRow, col) : Lift{};
    const bool r = CallLifted(lift, a1, a2, a3, a4, pattern, terrainOut, colArg, lordArg, a9, a10, &f, &m, seedArg, dlcArg);
    if (note)
        logger("ABYSS_TERRAIN_DRAW|why=%s|col=%u|lord=%u|dlc=%u|seed=%08x|forced=%s|mask=%s|tier=%u|on=%02x|p=%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f|t=%d|lifted=%u|ok=%u|pattern=%d|terrain=%u",
               why, col, lord, unsigned(dlc), seed, nativeForced, nativeMask, unsigned(s.tier), unsigned(s.on), p[0] * 1000, p[1] * 1000, p[2] * 1000,
               p[3] * 1000, p[4] * 1000, p[5] * 1000, p[6] * 1000, t, unsigned(lift.raised), unsigned(r), pattern ? *pattern : -2,
               terrainOut ? unsigned(*terrainOut) : 255u);
    return r;
}

inline bool Install(UP base, LogFn log) {
    logger = log;
    auto fail = [&](const char* why) { if (log) log("ABYSS_TERRAIN_DRAW_INSTALL|ready=0|reason=%s|native_draw", why); return false; };
    if (installed.load()) return true;
    if (!belurat::ImageMatches(base)) return fail("game_exe");
    if (!belurat::Same(base, kChooser, kChooserHead, sizeof kChooserHead)) return fail("chooser_bytes");
    const code_patch::Write site13{0x6B3865, kSite13, kSite13New, sizeof kSite13};
    if (!code_patch::Matches(base, site13)) return fail("forced_check_bytes");
    image = base;
    void* target = reinterpret_cast<void*>(base + kChooser);
    if (MH_CreateHook(target, reinterpret_cast<void*>(&Choose), reinterpret_cast<void**>(&original)) != MH_OK) return fail("minhook_create");
    if (!code_patch::Apply(base, &site13, 1)) { MH_RemoveHook(target); return fail("code_write"); }
    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        const code_patch::Write back{0x6B3865, kSite13New, kSite13, sizeof kSite13};
        (void)code_patch::Apply(base, &back, 1);
        return fail("minhook_enable");
    }
    installed.store(true);
    terrain::Settings s;
    const bool loaded = Unpack(packed.load(), s);
    if (log) log("ABYSS_TERRAIN_DRAW_INSTALL|ready=1|chooser=6B2AA0|forced_check=6B3866:04->05|belurat=%u|settings=%s|on=%02x|tier=%u",
                 unsigned(belurat::ready.load()), loaded ? "loaded" : "pending", unsigned(s.on), unsigned(s.tier));
    return true;
}
}  // namespace terrain_draw
