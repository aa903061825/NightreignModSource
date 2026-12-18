// “塔之镇”贝瑞特 (Nexus 979 Belurat Tower Settlement, ported with the author's permission): the game-side half of
// the author's FatePrelude.BeluratRoute.dll and FatePrelude.GraceRespawn11.dll, rewritten here from their disassembly
// of the original modules. Belurat is terrain 6:
// its 50 patterns (renumbered 5200–5249, MapPatternSet 6…76 / 1086 / 1096, flag 7606) put the _60 variant of the eight
// tiles m60_42/43_36–39 on the map. Picking it is abyss_terrain_draw.h; this file makes the game build and show it.
//
// “Belurat now”, as the author reads it: GameMan ([exe+3C13258]) +B46 terrain == 6, or +B46 == 5 (its patterns carry
// 7605 too) with +B44 set and the pattern +B4C one of Belurat's. Some sites want +B44 == 1, the live map point +B44 != 0
// even at 6; each keeps the author's form.
//   0x6B0916  byte  the tile-variant flag (7600 + tens digit) takes 1..6, not 1..5
//   0x6AB7A0  entry tile variant: the eight tiles (and three small tiles) resolve to their _60/_61/_62 copies; a
//                   7605 tile with no variant gets _5x
//   0xCA31A0  entry weather 60000000 / 40 / 50 reads as 60000060 at slot 0x2E
//   0x628AB2  call  small bases registered on a Belurat grid are remembered (host / solo only) …
//   0x641F70  entry … and taken out of it again before the grid is destroyed
//   0x76367B  call  town events m60_4{2,3}_3{6,7}_{0,5,6}0 load as their _60 copies
//   0x911081  call  live map points: the _60 tiles count only on Belurat; elsewhere on Belurat the 隐城 points show
//   0xA5BBA1  call  the same on the result map
//   0x625980  call  map draw params: 50 → 60, anything but 0 / 60 → 40 on the 60 tiles
//   0xEC2CDA  mid   the map atlas picked for terrain 0..5 is 6's
//   0xEC3E47  mid   the same when the map reloads; 6 elsewhere falls back to the terrain shown
//   0x5C1787 / 0x5C18A0 / 0x5C18E7  call  (GraceRespawn) touching one of Belurat's seven graces lights its flag
//                   1027509760 + i and clears the other six (the author's EMEVD respawns there)
//   0x1D27F4C call  (SceneAllocator10, installed at start on its own) scene child containers take [exe+46984C0]
// 0x3E0DF7 call (ChestTalismanVisual18, optional) the local player's SpEffect update also keeps talisman
//                   9900's lion head look on / off
// The exe must be 0x69E0DC2A / 0x7C5D600 and every site hold its original bytes, or nothing is written and Belurat
// is left out of the draw (`ready` stays false).
#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <intrin.h>
#include "MinHook.h"
#include "abyss_code_patch.h"
#include "abyss_belurat_cull.h"   // town cull by camera position (PartsDrawParam batch rows)

namespace belurat {
using UP = std::uintptr_t;
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using LogFn = void (*)(const char*, ...);

inline constexpr U32 kTimestamp = 0x69E0DC2A, kImageSize = 0x7C5D600;
inline constexpr UP kGameMan = 0x3C13258, kNet = 0x3C21EC8, kFlagMan = 0x3C115A8;
inline constexpr U32 kPatternFirst = 5200, kPatternLast = 5249;
inline constexpr U8 kTerrain = 6;
inline constexpr U32 kGraceFlag = 1027509760;
// the last grace the player came within 3 m of (m60_42_37 events 12005990/91 keep exactly one of 12005980-86 on;
// group 12005 is the author's Fate flags, which have storage, unlike 1027509)
inline constexpr U32 kGraceTouch = 12005980;

inline UP image = 0;
inline std::atomic<bool> ready{false};
inline LogFn logger = nullptr;
inline void* page = nullptr;

template <class T> T Native(UP rva) noexcept { return reinterpret_cast<T>(image + rva); }

struct Game { bool ok = false; U8 b44 = 0, b46 = 0; U32 pattern = 0; };
inline Game ReadGame() noexcept {
    Game g;
    __try {
        const UP gm = *reinterpret_cast<const UP*>(image + kGameMan);
        if (!gm) return g;
        g.b44 = *reinterpret_cast<const U8*>(gm + 0xB44);
        g.b46 = *reinterpret_cast<const U8*>(gm + 0xB46);
        g.pattern = *reinterpret_cast<const U32*>(gm + 0xB4C);
        g.ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g.ok = false; }
    return g;
}
inline bool OurPattern(U32 p) { return p >= kPatternFirst && p <= kPatternLast; }
inline bool Loose(const Game& g) { return g.ok && (g.b46 == 6 || (g.b46 == 5 && g.b44 != 0 && OurPattern(g.pattern))); }
inline bool Strict(const Game& g) { return g.ok && (g.b46 == 6 || (g.b46 == 5 && g.b44 == 1 && OurPattern(g.pattern))); }
inline bool Live(const Game& g) { return g.ok && g.b44 != 0 && (g.b46 == 6 || (g.b46 == 5 && OurPattern(g.pattern))); }
// The result screen passes the terrain it shows.
inline bool Result(U8 terrain, const Game& g) {
    if (terrain == 6) return true;
    if (terrain != 5 || !g.ok) return false;
    return g.b46 == 6 || (g.b46 == 5 && g.b44 != 0 && OurPattern(g.pattern));
}
// Host or solo ([exe+3C21EC8]+0xC 0 or 3); a client never draws or registers.
inline bool HostOrSolo() noexcept {
    __try {
        const UP net = *reinterpret_cast<const UP*>(image + kNet);
        if (!net) return false;
        const int s = *reinterpret_cast<const int*>(net + 0xC);
        return s == 0 || s == 3;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- tables (the author's) ----
// tile & 0x3CFFFF0F of a _0x / _5x / _6x tile → its Belurat copy
inline U32 VariantOf(U32 key) {
    switch (key) {
    case 0x3C2A2400: return 0x3C2A2460; case 0x3C2A2500: return 0x3C2A2560;
    case 0x3C2A2600: return 0x3C2A2660; case 0x3C2A2700: return 0x3C2A2760;
    case 0x3C2B2400: return 0x3C2B2460; case 0x3C2B2500: return 0x3C2B2560;
    case 0x3C2B2600: return 0x3C2B2660; case 0x3C2B2700: return 0x3C2B2760;
    case 0x3C151201: return 0x3C151261; case 0x3C151301: return 0x3C151361;
    case 0x3C0A0902: return 0x3C0A0962;
    default: return 0;
    }
}
// one of the eight big tiles' _60 copies
inline bool BigTile60(U32 tile) {
    if ((tile & 0xFF0000FF) != 0x3C000060) return false;
    const U32 x = (tile >> 16) & 0xFF, y = (tile >> 8) & 0xFF;
    return (x == 0x2A || x == 0x2B) && y >= 0x24 && y <= 0x27;
}
inline bool TownName(const wchar_t* n) {
    if (std::wcslen(n) != 12 || std::wcsncmp(n, L"m60_4", 5) != 0) return false;
    return (n[5] == L'2' || n[5] == L'3') && n[6] == L'_' && n[7] == L'3' && (n[8] == L'6' || n[8] == L'7') && n[9] == L'_' &&
           (n[10] == L'0' || n[10] == L'5' || n[10] == L'6') && n[11] == L'0';
}
inline int GraceIndex(U32 entity) {
    static constexpr U32 kGraces[7][2] = {
        {0x3D2F4800, 0x3D2F4BE8}, {0x3D3E8A41, 0x3D3E8E29}, {0x3D3E8A42, 0x3D3E8E2A}, {0x3D3E8A43, 0x3D3E8E2B},
        {0x3DC7DE84, 0x3DC7E26C}, {0x3D2F4805, 0x3D2F4BED}, {0x3D3E8A46, 0x3D3E8E2E}};
    for (int i = 0; i < 7; ++i) if (entity == kGraces[i][0] || entity == kGraces[i][1]) return i;
    return -1;
}

// ---- hooks ----
using ResolveFn = U32*(__fastcall*)(U32*, const U32*, UP);
using WeatherFn = UP(__fastcall*)(UP, const std::int32_t*, UP);
using DestroyFn = void(__fastcall*)(UP);
inline ResolveFn originalResolve = nullptr;
inline WeatherFn originalWeather = nullptr;
inline DestroyFn originalDestroy = nullptr;
inline std::atomic<unsigned> logged{0};
inline bool Note() { return logger && logged.fetch_add(1) < 48; }

inline U32* __fastcall ResolveVariant(U32* out, const U32* tile, UP flag) {
    if (out && tile && Loose(ReadGame())) {
        U32 t = 0;
        __try { t = *tile; } __except (EXCEPTION_EXECUTE_HANDLER) { t = 0; }
        if ((t & 0xFF000000) == 0x3C000000 && (t & 0xFFFF00) != 0) {
            const U32 v = (t >> 4) & 0xF;
            if (v == 0 || v == 5 || v == 6)
                if (const U32 m = VariantOf(t & 0x3CFFFF0F)) { *out = m; return out; }
            if ((t & 0xF0) == 0 && (t & 0xF) < 3 && Native<int(__fastcall*)(const U32*, int)>(0x6B4CB0)(tile, 5) == 7605) {
                *out = t | 0x50;
                return out;
            }
        }
    }
    return originalResolve(out, tile, flag);
}

inline UP __fastcall Weather(UP self, const std::int32_t* id, UP slot) {
    if (id && U32(slot) == 0x2E && Loose(ReadGame())) {
        U32 d = ~0u;
        __try { d = U32(*id) - 60000000u; } __except (EXCEPTION_EXECUTE_HANDLER) { d = ~0u; }
        if (d == 0 || d == 40 || d == 50) {
            const std::int32_t belurat = 60000060;
            return originalWeather(self, &belurat, slot);
        }
    }
    return originalWeather(self, id, slot);
}

// Grids that took Belurat's small bases (the author keeps 16).
inline SRWLOCK gridLock = SRWLOCK_INIT;
inline UP grids[16]{};
inline bool GridVtable(UP grid) noexcept {
    __try { return *reinterpret_cast<const UP*>(grid) == image + 0x2C2F9F0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline std::uint64_t GridCount(UP grid) noexcept {
    __try { return *reinterpret_cast<const std::uint64_t*>(grid + 0xD8); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline bool Remember(UP grid) {
    AcquireSRWLockExclusive(&gridLock);
    bool ok = false;
    for (UP g : grids) if (g == grid) ok = true;
    for (UP& g : grids) if (!ok && !g) { g = grid; ok = true; }
    ReleaseSRWLockExclusive(&gridLock);
    return ok;
}
inline bool Forget(UP grid) {
    AcquireSRWLockExclusive(&gridLock);
    bool had = false;
    for (UP& g : grids) if (g == grid) { g = 0; had = true; }
    ReleaseSRWLockExclusive(&gridLock);
    return had;
}
using SmallBaseFn = void(__fastcall*)(UP, UP, UP, UP, UP, UP, UP, UP, UP, UP, UP, UP, UP, UP);
inline void __fastcall SmallBase(UP grid, UP a2, UP a3, UP a4, UP a5, UP a6, UP a7, UP a8, UP a9, UP a10, UP a11, UP a12, UP a13, UP a14) {
    const bool track = grid && GridVtable(grid) && Loose(ReadGame()) && HostOrSolo();
    const std::uint64_t before = track ? GridCount(grid) : 0;
    Native<SmallBaseFn>(0x6427B0)(grid, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    if (!track) return;
    const std::uint64_t after = GridCount(grid);
    if (after <= before) return;
    const bool kept = Remember(grid);
    if (Note()) logger("ABYSS_BELURAT_SMALLBASE|grid=%p|entity=%u|count=%llu->%llu|kept=%u", reinterpret_cast<void*>(grid), U32(a12),
                       static_cast<unsigned long long>(before), static_cast<unsigned long long>(after), unsigned(kept));
}
// Takes every entry out of a remembered grid (0x645DB0 per key, while the count still falls).
inline void Drain(UP grid, std::uint64_t& from, std::uint64_t& left) noexcept {
    from = left = 0;
    __try {
        if (*reinterpret_cast<const UP*>(grid) != image + 0x2C2F9F0) return;
        std::uint64_t count = *reinterpret_cast<const std::uint64_t*>(grid + 0xD8);
        from = left = count;
        if (!count || !*reinterpret_cast<const UP*>(image + 0x3C21EC8) || !*reinterpret_cast<const UP*>(image + 0x3C23598) ||
            !*reinterpret_cast<const UP*>(image + 0x3C04A28)) return;
        const UP head = *reinterpret_cast<const UP*>(grid + 0xD0);
        for (unsigned guard = 0; head && count && guard < 65536; ++guard) {
            const UP first = *reinterpret_cast<const UP*>(head);
            if (!first || first == head || *reinterpret_cast<const U8*>(first + 0x19)) break;
            std::int32_t key = *reinterpret_cast<const std::int32_t*>(first + 0x20);
            Native<void(__fastcall*)(UP, std::int32_t*)>(0x645DB0)(grid, &key);
            const std::uint64_t now = *reinterpret_cast<const std::uint64_t*>(grid + 0xD8);
            left = now;
            if (now >= count) break;
            count = now;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void __fastcall DestroyGrid(UP grid) {
    if (grid && Forget(grid)) {
        std::uint64_t from = 0, left = 0;
        Drain(grid, from, left);
        if (Note()) logger("ABYSS_BELURAT_GRID_DRAIN|grid=%p|count=%llu->%llu", reinterpret_cast<void*>(grid),
                           static_cast<unsigned long long>(from), static_cast<unsigned long long>(left));
    }
    originalDestroy(grid);
}

using TownFn = UP(__fastcall*)(UP, UP, UP, const wchar_t*);
inline UP __fastcall Town(UP a1, UP a2, UP a3, const wchar_t* name) {
    bool town = false;
    __try { town = name && TownName(name); } __except (EXCEPTION_EXECUTE_HANDLER) { town = false; }
    if (town && Loose(ReadGame())) {
        wchar_t copy[13];
        std::memcpy(copy, name, sizeof copy);
        copy[10] = L'6';
        return Native<TownFn>(0x169500)(a1, a2, a3, copy);
    }
    return Native<TownFn>(0x169500)(a1, a2, a3, name);
}

using PointFn = bool(__fastcall*)(UP, const U32*);
inline bool Point(bool belurat, UP terrain, const U32* tile) {
    if (!tile) return false;
    U32 t = 0;
    __try { t = *tile; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if ((t & 0xFF0000FF) == 0x3C000060) return belurat && BigTile60(t);
    return Native<PointFn>(0x6AF290)(belurat ? 5 : U8(terrain), tile);
}
inline bool __fastcall LivePoint(UP terrain, const U32* tile) { return Point(Live(ReadGame()), terrain, tile); }
inline bool __fastcall ResultPoint(UP terrain, const U32* tile) { return Point(Result(U8(terrain), ReadGame()), terrain, tile); }

// -1: the native call; otherwise the new value for the caller's EBX (and AL = 0).
inline std::int64_t __fastcall DrawParam(UP r14, U32 ebx) {
    bool tile60 = false;
    __try { tile60 = *reinterpret_cast<const U8*>(*reinterpret_cast<const UP*>(r14 + 8) + 0xB) == 0x3C; }
    __except (EXCEPTION_EXECUTE_HANDLER) { tile60 = false; }
    if (!tile60 || !Strict(ReadGame())) return -1;
    if (ebx == 0 || ebx == 60) return ebx;
    return ebx == 50 ? 60 : 40;
}
inline U32 __fastcall AtlasPick(U32 terrain) { return terrain <= 5 && Strict(ReadGame()) ? 6u : terrain; }
inline U32 __fastcall AtlasReload(U32 terrain) {
    const Game g = ReadGame();
    if (Strict(g)) return terrain <= 5 ? 6u : terrain;
    if (terrain == 6) return g.ok && g.b46 <= 5 ? g.b46 : 0u;
    return terrain;
}

//---- respawn diagnostics ----
// A missing grace diagnostic can mean the 48-line budget was exhausted by
// small-base messages. Separate diagnostics show what the game's respawn
// chooser saw, which entities the three grace sites pass, and the seven grace flags while Belurat is live. Read only.
template <class T> bool Rd(UP a, T& out) noexcept {
    __try { out = *reinterpret_cast<const T*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// event-flag group (flag / 1000) in the flag manager [exe+3C115A8]; same tree walk as abyss_flag_abi::FindBank
inline UP FlagGroup(U32 key) noexcept {
    UP manager = 0, sentinel = 0, node = 0, candidate = 0;
    U32 divisor = 0, stride = 0;
    if (!Rd(image + kFlagMan, manager) || !manager || !Rd(manager + 0x1C, divisor) || divisor != 1000 || !Rd(manager + 0x20, stride) ||
        stride < 125 || stride > 65536 || !Rd(manager + 0x38, sentinel) || !sentinel || !Rd(sentinel + 8, node))
        return 0;
    candidate = sentinel;
    bool ended = false;
    for (int depth = 0; depth < 64; ++depth) {
        U8 nil = 1;
        U32 k = 0;
        UP next = 0;
        if (!node || !Rd(node + 0x19, nil)) return 0;
        if (nil) { ended = true; break; }
        if (!Rd(node + 0x20, k)) return 0;
        if (k >= key) { candidate = node; if (!Rd(node, next)) return 0; }
        else if (!Rd(node + 0x10, next)) return 0;
        if (next == node) return 0;
        node = next;
    }
    U32 k = 0, kind = 0;
    if (!ended || candidate == sentinel || !Rd(candidate + 0x20, k) || k != key || !Rd(candidate + 0x28, kind)) return 0;
    UP bank = 0;
    if (kind == 2) { if (!Rd(candidate + 0x30, bank)) return 0; }
    else if (kind == 1) {
        U32 index = 0;
        UP arena = 0;
        if (!Rd(candidate + 0x30, index) || !Rd(manager + 0x28, arena) || !arena) return 0;
        bank = arena + UP(std::uint64_t(index) * stride);
    } else return 0;
    return bank;
}
// -1 = no storage for the flag's group (setting it does nothing), else the bit
inline int FlagBit(U32 flag) noexcept {
    const UP bank = FlagGroup(flag / 1000);
    U8 byte = 0;
    if (!bank || !Rd(bank + (flag % 1000) / 8, byte)) return -1;
    return (byte >> (7 - (flag % 1000) % 8)) & 1;
}
inline constexpr UP kFindRespawnRva = 0xBA5100;
inline constexpr U8 kFindRespawnHead[13] = {0x40, 0x56, 0x41, 0x54, 0x41, 0x57, 0x48, 0x81, 0xEC, 0xC0, 0x00, 0x00, 0x00};
inline std::atomic<int> respawnLogs{0}, flagLogs{0}, graceLogs{0};
inline std::atomic<U32> graceSeen[48]{};
using FindRespawnFn = UP(__fastcall*)(UP, UP, UP, UP);
inline FindRespawnFn originalFindRespawn = nullptr;
using PointVecFn = void*(__fastcall*)(UP, float*);
using PointFlagFn = void*(__fastcall*)(UP, U32*);
using PlayerPosFn = float*(__fastcall*)(UP, float*);
using AreaFn = bool(__fastcall*)(UP, const float*, float);
using GetFlagFn = bool(__fastcall*)(UP, U32);
// in-order successor in an MSVC std::map node (+0 left, +8 parent, +0x10 right, +0x19 isnil); 0 on a bad read
inline UP NextNode(UP n) noexcept {
    UP r = 0, l = 0, p = 0, pr = 0;
    U8 nil = 1;
    if (!Rd(n + 0x10, r) || !Rd(r + 0x19, nil)) return 0;
    if (!nil) {
        n = r;
        for (int i = 0; i < 64 && Rd(n, l) && Rd(l + 0x19, nil) && !nil; ++i) n = l;
        return n;
    }
    for (int i = 0; i < 64; ++i) {
        if (!Rd(n + 8, p) || !Rd(p + 0x19, nil)) return 0;
        if (nil || !Rd(p + 0x10, pr) || n != pr) return p;
        n = p;
    }
    return 0;
}
// the chooser (CSRespawnPointManImp::_FindRespawnPoint): points in the map at +8 (value +0x28 = point); a point whose
// flag (0xBA1C30) is set and on beats every plain one, nearest first, if it passes the play-area check 0x68B750
inline void LogRespawn(UP self, UP chosen) {
    UP wcm = 0, player = 0, man = 0, area = 0, head = 0, n = 0;
    float thr = 0;
    alignas(16) float me[8]{}, at[8]{};
    U32 flag = 0;
    Rd(image + 0x3C0F0A8, wcm);
    if (wcm) Rd(wcm + 0x174E8, player);
    Rd(image + kFlagMan, man);
    Rd(image + 0x3C13158, area);
    Rd(image + 0x3C17C90, thr);
    if (player) { const float* p = Native<PlayerPosFn>(0x3D0E60)(player, me); if (p && p != me) std::memcpy(me, p, 12); }
    if (chosen) { Native<PointVecFn>(0xBA1C10)(chosen, at); Native<PointFlagFn>(0xBA1C30)(chosen, &flag); }
    int first = 0;
    if (Rd(self + 0x298, head) && head && Rd(head, n))
        for (; n && n != head && first < 256; ++first) n = NextNode(n);
    logger("ABYSS_BELURAT_RESPAWN|player=%.1f,%.1f,%.1f|chosen=%p|at=%.1f,%.1f,%.1f|flag=%u|first_pass=%d|area_thr=%.1f",
           me[0], me[1], me[2], reinterpret_cast<void*>(chosen), at[0], at[1], at[2], flag, first, thr);
    // every registered point: flag:on:in-area:distance@position
    if (!Rd(self + 8, head) || !head || !Rd(head, n)) return;
    char line[900];
    int len = 0, count = 0;
    for (; n && n != head && count < 256; ++count, n = NextNode(n)) {
        UP point = 0;
        if (!Rd(n + 0x28, point) || !point) continue;
        alignas(16) float p[8]{};
        U32 f = 0;
        Native<PointVecFn>(0xBA1C10)(point, p);
        Native<PointFlagFn>(0xBA1C30)(point, &f);
        const int on = f && man ? int(Native<GetFlagFn>(0x60CE40)(man, f)) : -1;
        const int in = area ? int(Native<AreaFn>(0x68B750)(area, p, thr)) : -1;
        const float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2];
        len += std::snprintf(line + len, sizeof line - len, " %u:%d:%d:%.0f@%.0f,%.0f,%.0f", f, on, in,
                             std::sqrt(dx * dx + dy * dy + dz * dz), p[0], p[1], p[2]);
        if (len > 760) { logger("ABYSS_BELURAT_RESPAWN_POINTS|%s", line); len = 0; }
    }
    if (len) logger("ABYSS_BELURAT_RESPAWN_POINTS|%s", line);
    logger("ABYSS_BELURAT_RESPAWN_END|points=%d", count);
}
// dying in Belurat brings the player back at the last town grace touched this run (the author's GRACE11 intent),
// even when the native chooser passed over the town points (their flags 1027509760.. read off: no storage for the
// group, and a point whose flag is off is never chosen natively). Only when a Belurat point is the nearest respawn
// point of all (so the stair foot and the fields keep theirs); grace = the one the EMEVD touch flags hold, else
// the last one the grace sites passed, else the first (the author's default 1027509760).
// when that grace fails the play-area check (storm), the nearest town grace that passes it, never grace 3 (the
// lion arena) unless it is the one touched. The chooser only takes the manager (rcx) and returns the point, so
// returning another registered point is all it takes.
inline std::atomic<int> lastGrace{-1};
inline int TouchedGrace() noexcept {
    for (U32 i = 0; i < 7; ++i) if (FlagBit(kGraceTouch + i) == 1) return int(i);
    return -1;
}
inline UP PickGracePoint(UP self, UP chosen) {
    UP wcm = 0, player = 0, area = 0, head = 0, n = 0;
    float thr = 0;
    alignas(16) float me[8]{};
    Rd(image + 0x3C0F0A8, wcm);
    if (wcm) Rd(wcm + 0x174E8, player);
    if (!player || !Rd(self + 8, head) || !head || !Rd(head, n)) return chosen;
    const float* pp = Native<PlayerPosFn>(0x3D0E60)(player, me);
    if (pp && pp != me) std::memcpy(me, pp, 12);
    Rd(image + 0x3C13158, area);
    Rd(image + 0x3C17C90, thr);
    int index = TouchedGrace();
    const char* source = "touch";
    if (index < 0) { index = lastGrace.load(); source = "site"; }
    if (index < 0) {
        source = "flag";
        for (U32 i = 0; i < 7 && index < 0; ++i) if (FlagBit(kGraceFlag + i) == 1) index = int(i);
    }
    // The outer field has fewer respawns than the town. Proximity alone used
    // to give a player at Loretta an untouched town grace. The town begins
    // at the top landing of the entrance stairs (world Y, origin invariant).
    if (index < 0) {
        constexpr float kTownLandingY = 124.65f;
        if (me[1] < kTownLandingY) return chosen;
        index = 0;
        source = "default";
    }
    float town = 3e38f, other = 3e38f, best = 3e38f, nearest = 3e38f;
    UP pick = 0, alt = 0;
    int altIndex = -1;
    for (int count = 0; n && n != head && count < 256; ++count, n = NextNode(n)) {
        UP point = 0;
        if (!Rd(n + 0x28, point) || !point) continue;
        alignas(16) float p[8]{};
        U32 f = 0;
        Native<PointVecFn>(0xBA1C10)(point, p);
        Native<PointFlagFn>(0xBA1C30)(point, &f);
        const float dx = p[0] - me[0], dy = p[1] - me[1], dz = p[2] - me[2], d = dx * dx + dy * dy + dz * dz;
        if (f < kGraceFlag || f >= kGraceFlag + 7) { other = d < other ? d : other; continue; }
        town = d < town ? d : town;
        const int g = int(f - kGraceFlag);
        const bool in = !area || Native<AreaFn>(0x68B750)(area, p, thr);
        if (!in) continue;
        if (g == index && d < best) { best = d; pick = point; }
        if ((g != 3 || index == 3) && d < nearest) { nearest = d; alt = point; altIndex = g; }
    }
    if (!pick && alt) { pick = alt; best = nearest; index = altIndex; source = "nearest_in_area"; }
    if (!pick || town >= other || pick == chosen) return chosen;
    logger("ABYSS_BELURAT_RESPAWN_PICK|grace=%d|source=%s|native=%p|town=%p|dist=%.0f", index, source,
           reinterpret_cast<void*>(chosen), reinterpret_cast<void*>(pick), std::sqrt(best));
    return pick;
}
inline UP __fastcall FindRespawn(UP self, UP a2, UP a3, UP a4) {
    UP chosen = originalFindRespawn(self, a2, a3, a4);
    if (!Live(ReadGame())) return chosen;
    if (logger && respawnLogs.fetch_add(1) < 8) {
        __try { LogRespawn(self, chosen); } __except (EXCEPTION_EXECUTE_HANDLER) { logger("ABYSS_BELURAT_RESPAWN|fault=1"); }
    }
    __try { chosen = PickGracePoint(self, chosen); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return chosen;
}
inline void LogInvaders(std::uint64_t& last, int& logs) noexcept;
inline void LogMutation(std::uint64_t& last, std::uint64_t& seen, int& logs) noexcept;
inline DWORD WINAPI WatchGraceFlags(void*) {
    int last = -100, away = 0, invaderLogs = 0, mutationLogs = 0;
    std::uint64_t invaders = ~0ull, mutationLast = 0, mutationSeen = ~0ull;
    for (;;) {
        Sleep(1000);
        // the last grace belongs to this run: forget it after 10 s without Belurat (not on a load-screen blip)
        if (!Live(ReadGame())) { last = -100; invaders = ~0ull; if (++away >= 10) lastGrace.store(-1); continue; }
        away = 0;
        if (!logger) continue;
        LogInvaders(invaders, invaderLogs);
        LogMutation(mutationLast, mutationSeen, mutationLogs);
        int state = 0;
        char bits[8]{}, touch[8]{};
        for (U32 i = 0; i < 7; ++i) {
            const int b = FlagBit(kGraceFlag + i), t = FlagBit(kGraceTouch + i);
            bits[i] = b < 0 ? 'x' : char('0' + b);
            touch[i] = t < 0 ? 'x' : char('0' + t);
            state = (state * 3 + (b + 1)) * 3 + (t + 1);
        }
        if (state != last && flagLogs.fetch_add(1) < 40) {
            logger("ABYSS_BELURAT_GRACE_FLAGS|bits=%s|touch=%s|group_1027509=%d|group_12005=%d", bits, touch, FlagGroup(1027509) ? 1 : 0,
                   FlagGroup(12005) ? 1 : 0);
        }
        last = state;
    }
}

using SetFlagFn = void(__fastcall*)(UP, const U32*, bool, U32, UP, UP);
inline void __fastcall Grace(const U32* entity) {
    int index = -1;
    U32 seen = 0;
    __try { seen = entity ? *entity : 0; index = entity ? GraceIndex(seen) : -1; } __except (EXCEPTION_EXECUTE_HANDLER) { index = -1; }
    //every distinct entity the three sites pass (diagnostic)
    if (logger && seen) {
        for (auto& slot : graceSeen) {
            U32 cur = slot.load();
            if (cur == seen) break;
            if (cur == 0 && slot.compare_exchange_strong(cur, seen)) { logger("ABYSS_BELURAT_GRACE_SITE|entity=%u|index=%d", seen, index); break; }
            if (cur == seen) break;
        }
    }
    if (index < 0) return;
    lastGrace.store(index);
    __try {
        const UP man = *reinterpret_cast<const UP*>(image + kFlagMan);
        if (!man) return;
        for (U32 i = 0; i < 7; ++i) {
            const U32 flag = kGraceFlag + i;
            Native<SetFlagFn>(0x5E79F0)(man, &flag, int(i) == index, 0, 0, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (logger && graceLogs.fetch_add(1) < 24) logger("ABYSS_BELURAT_GRACE|index=%d|flag=%u", index, kGraceFlag + U32(index));
}

//---- frame rate ----
// ABYSS_SLOW times only the DLL's share of a frame. Present-to-present
// intervals while Belurat is live, one ABYSS_BELURAT_FPS line per 10 s: average fps, 1% low, worst frame. Called
// from the overlay's present hook (dll_main.cpp OnPresent), present thread only.
// 5 s windows, with the player's position at the window's end and at its slowest frame, and one
// ABYSS_BELURAT_HITCH line (with position) per frame over 50 ms, so the dips can be put on the town map.
namespace fps {
inline constexpr int kCap = 2048;
inline float gap[kCap];
inline int count = 0, lines = 0, hitches = 0;
inline LONGLONG last = 0, windowAt = 0;
inline double perMs = 0;
inline float worst = 0, worstAt[3]{};
}  // namespace fps
// the native getter 0x3D0E60 is only reads: chr +0x60 -> +0x10 -> +0x1B8 -> +0x68 (physics), position at +0x70
inline bool PlayerPos(float out[3]) noexcept {
    UP wcm = 0, p = 0;
    if (!Rd(image + 0x3C0F0A8, wcm) || !wcm || !Rd(wcm + 0x174E8, p) || !p) return false;
    for (UP off : {UP(0x60), UP(0x10), UP(0x1B8), UP(0x68)})
        if (!Rd(p + off, p) || !p) return false;
    return Rd(p + 0x70, out[0]) && Rd(p + 0x74, out[1]) && Rd(p + 0x78, out[2]);
}
inline void OnPresent() noexcept {
    using namespace fps;
    if (!ready.load(std::memory_order_relaxed) || !logger) return;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (perMs == 0) { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); perMs = double(f.QuadPart) / 1000.0; }
    if (!cull::image) { cull::say = logger; cull::image = image; }
    const bool live = Live(ReadGame());
    cull::Tick(live);
    if (!live) { last = windowAt = 0; count = 0; worst = 0; return; }
    if (last && count < kCap) {
        const float ms = float(double(now.QuadPart - last) / perMs);
        gap[count++] = ms;
        if (ms > worst) { worst = ms; if (!PlayerPos(worstAt)) worstAt[0] = worstAt[1] = worstAt[2] = 0; }
        float at[3]{};
        if (ms > 50.0f && hitches < 400 && PlayerPos(at)) {
            logger("ABYSS_BELURAT_HITCH|ms=%.1f|pos=%.1f,%.1f,%.1f", ms, at[0], at[1], at[2]);
            ++hitches;
        }
    }
    last = now.QuadPart;
    if (!windowAt) { windowAt = now.QuadPart; return; }
    const double span = double(now.QuadPart - windowAt) / perMs;
    if (span < 5000.0) return;
    if (count > 0 && lines < 4000) {
        double sum = 0;
        for (int i = 0; i < count; ++i) sum += gap[i];
        const int k = count - 1 - count / 100;
        std::nth_element(gap, gap + k, gap + count);
        float at[3]{};
        PlayerPos(at);
        logger("ABYSS_BELURAT_FPS|window_s=%.1f|frames=%d|fps=%.1f|low1_fps=%.1f|worst_ms=%.1f|pos=%.1f,%.1f,%.1f|worst_pos=%.1f,%.1f,%.1f",
               span / 1000.0, count, sum > 0 ? count * 1000.0 / sum : 0.0, gap[k] > 0 ? 1000.0 / gap[k] : 0.0, worst,
               at[0], at[1], at[2], worstAt[0], worstAt[1], worstAt[2]);
        ++lines;
    }
    windowAt = now.QuadPart;
    count = 0;
    worst = 0;
}

//---- talisman 9900 「神兽头部」 (9900100 previously): the lion head look ----
// The author's ChestTalismanVisual18 (it refuses our regulation) put SpEffect 8999113 on the wearer (SpEffectVfx 8999113
// shows the head as protector 3140000 through ChrAsm +0x11C) and took it off with the native remove 0x504E80, which a
// teammate's copy never gets. Here the call at 0x3E0DF7 (the per-character SpEffect update 0x50ACD0, rcx = manager) is
// relayed; after the update, for the local player's manager only ([player+0x190]), at most every 100 ms:
//   want = the talisman's passive 89991001 is on, no wardrobe skin is worn (no 92xxxxxx armor in the raw ChrAsm +0xDC
//          or the loaded rows, resources +(s+1)*0x38+0x28: the wardrobe keeps a native head override, so a skin's hd
//          coat would turn into the lion head) and no other head / set override (ChrAsm +0x11C, +0x120)
//   want for 1 s and 8999113 missing -> add 8999113 through 0x3C7FD0 (the add that reaches teammates)
//   no want and 8999113 on -> add 8999114 (spCategory 180 like 8999113; 0x511450 lets it replace 8999113, here and on
//   every teammate's copy; it expires after 0.45 s)
namespace lion {
inline constexpr std::int32_t kPassive = 89991001, kLook = 8999113, kEnd = 8999114, kHelm = 3140000;
inline constexpr UP kCallSite = 0x3E0DF7, kUpdate = 0x50ACD0, kAdd = 0x3C7FD0, kWorld = 0x3C0F0A8;
inline constexpr U8 kCall[5] = {0xE8, 0xD4, 0x9E, 0x12, 0x00};   // call 0x50ACD0
inline std::atomic<bool> hooked{false};
inline ULONGLONG nextAt = 0, wantSince = 0, endAt = 0;   // touched only on the local player's update
inline int logs = 0;
inline int lastState = -1;
}  // namespace lion
inline bool OurArmor(std::int32_t id) { return id >= 92000000 && id <= 92999999; }
inline void LionTick(UP mgr) noexcept {
    using namespace lion;
    UP world = 0, player = 0, mine = 0;
    if (!Rd(image + kWorld, world) || !world || !Rd(world + 0x174E8, player) || !player || !Rd(player + 0x190, mine) || mine != mgr) return;
    const ULONGLONG now = GetTickCount64();
    if (now < nextAt) return;
    nextAt = now + 100;
    bool passive = false, look = false, end = false;
    UP node = 0;
    if (!Rd(mgr + 8, node)) return;
    for (int i = 0; node && i < 1024; ++i) {
        std::int32_t id = 0;
        if (!Rd(node + 8, id)) return;
        passive |= id == kPassive;
        look |= id == kLook;
        end |= id == kEnd;
        if (!Rd(node + 0x38, node)) return;
    }
    UP chrAsm = 0, res = 0;
    std::int32_t head = -1, set = -1;
    if (!Rd(player + 0x670, chrAsm) || !chrAsm || !Rd(player + 0x678, res) || !res || !Rd(chrAsm + 0x11C, head) || !Rd(chrAsm + 0x120, set)) return;
    bool skin = false;
    for (int s = 0; s < 4; ++s) {
        std::int32_t raw = 0, loaded = 0;
        if (!Rd(chrAsm + 0xDC + 4 * UP(s), raw) || !Rd(res + UP(s + 1) * 0x38 + 0x28, loaded)) return;
        skin |= OurArmor(raw) || OurArmor(loaded);
    }
    const bool otherHead = (head >= 0 && head != kHelm) || set >= 0;
    const bool want = passive && !skin && !otherHead;
    if (!want) wantSince = 0;
    else if (!wantSince) wantSince = now;
    const char* op = nullptr;
    using AddFn = void(__fastcall*)(UP, std::int32_t, bool);
    if (want && !look && now - wantSince >= 1000) {
        Native<AddFn>(kAdd)(player, kLook, false);
        op = "add";
    } else if (!want && look && now >= endAt) {
        Native<AddFn>(kAdd)(player, kEnd, false);
        endAt = now + 1000;   // one end row a second until 8999113 is gone (a dead character may refuse it)
        op = "end";
    }
    const int state = (passive ? 1 : 0) | (skin ? 2 : 0) | (otherHead ? 4 : 0) | (look ? 8 : 0);
    if (logger && (op || state != lastState) && logs < 60) {
        ++logs;
        logger("ABYSS_BELURAT_LION|op=%s|passive=%d|skin=%d|head=%d|set=%d|look=%d|end_row=%d", op ? op : "-", passive ? 1 : 0, skin ? 1 : 0,
               head, set, look ? 1 : 0, end ? 1 : 0);
    }
    lastState = state;
}
inline U8 __fastcall SpUpdate(UP mgr, float dt, U8 flag) {
    using UpdateFn = U8(__fastcall*)(UP, float, U8);
    const U8 r = Native<UpdateFn>(lion::kUpdate)(mgr, dt, flag);
    __try { LionTick(mgr); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return r;
}

// The game turns a ChaosMatchingMutationEnemyTableParam row's
// modifierMapId1 (+0x14) into the tile layer the row mutates (0xE72430: 11..15 -> 1..5, anything else 0). The roll
// (call at 0x6B80E2) builds the target map from it (layer*10: m60_xx_yy_L0) and the per-enemy match (0x4D402D) compares it with
// the enemy's own layer. Belurat's 105 rows carry 16 (eligible only when the pattern's modifier set has 16, i.e. on
// Belurat: every 5200-5249 pattern has modifier 16 / flag 7606 next to 15 / 7605), so they aimed at _00, which a
// Belurat run never loads. Here 16 -> 6 (_60); 11..15 as before. 0xE72920 (rows tied to the run's own layer) still
// says no for 16, so those rows skip the [ctx+0x1B] layer check. Optional: Belurat works without it.
namespace mutation {
inline constexpr UP kRowLayer = 0xE72430, kRollReturn = 0x6B80E7, kMatchReturn = 0x4D4032;
inline constexpr U8 kRowLayerHead[22] = {0x48, 0x8B, 0x01, 0x32, 0xD2, 0x48, 0x85, 0xC0, 0x74, 0x38, 0x83,
                                         0x78, 0x0C, 0x00, 0x76, 0x32, 0x8B, 0x48, 0x14, 0x83, 0xF9, 0x0B};
inline std::atomic<bool> hooked{false};
inline std::atomic<U32> roll16{0}, match16{0}, other16{0};
inline void* original = nullptr;
}  // namespace mutation
// pure part (tools/belurat_test.cpp): row -> layer digit
inline U8 RowLayerOf(U32 mapKey, std::int32_t modifier1) {
    if (mapKey == 0) return 0;
    return modifier1 >= 11 && modifier1 <= 16 ? U8(modifier1 - 10) : 0;
}
inline U8 __fastcall RowLayer(const UP* ref) {
    U32 key = 0;
    std::int32_t m = 0;
    __try {
        const UP row = ref ? *ref : 0;
        if (!row) return 0;
        key = *reinterpret_cast<const U32*>(row + 0x0C);
        m = *reinterpret_cast<const std::int32_t*>(row + 0x14);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    const U8 layer = RowLayerOf(key, m);
    if (layer == 6) {
        const UP from = reinterpret_cast<UP>(_ReturnAddress()) - image;
        (from == mutation::kRollReturn ? mutation::roll16 : from == mutation::kMatchReturn ? mutation::match16 : mutation::other16).fetch_add(1);
    }
    return layer;
}
inline bool Same(UP base, UP rva, const U8* bytes, std::size_t n) noexcept;
inline bool InstallMutationLayer(UP base, LogFn log) {
    using namespace mutation;
    auto fail = [&](const char* why) { if (log) log("ABYSS_BELURAT_MUTATION_HOOK|ready=0|reason=%s|native_untouched=1", why); return false; };
    if (hooked.load()) return true;
    if (!Same(base, kRowLayer, kRowLayerHead, sizeof kRowLayerHead)) return fail("entry_bytes");
    if (MH_CreateHook(reinterpret_cast<void*>(base + kRowLayer), reinterpret_cast<void*>(&RowLayer), &original) != MH_OK) return fail("minhook_create");
    if (MH_EnableHook(reinterpret_cast<void*>(base + kRowLayer)) != MH_OK) {
        MH_RemoveHook(reinterpret_cast<void*>(base + kRowLayer));
        return fail("minhook_enable");
    }
    hooked.store(true);
    if (log) log("ABYSS_BELURAT_MUTATION_HOOK|ready=1|entry=E72430|modifier16=layer6");
    return true;
}

// the town's two 罪人 invaders (m60_42_37_60 events 1027505600/610, c0100 entities 1027503620/630) did not
//show up in an 永夜 run although the player stood in the courtyard (region 1027504910) for 25 s. Read-only
// lines: identity picked (12005379, hero 12005340-349 / 350-359), invader shown (12005378, set after its banner),
// dead (1042380620/630), the native 深夜 invaders' picks (70000-70172: they claim hero create-data slots 1-6, the
// town's events use slots 1-2) and the live characters with NpcParam 600030000-600030999 (both town invaders and
// field sinners use these rows): count and NpcParam ids.
inline int SinnerChrs(U32* npcs, int cap) noexcept {
    UP world = 0, map = 0;
    U32 maps = 0;
    if (!Rd(image + 0x3C0F0A8, world) || !world || !Rd(world + 0x9910, map) || !map || !Rd(map + 0x120, maps) || maps > 0x80) return -1;
    int found = 0;
    for (U32 g = 0; g <= maps + 3 && g <= 0x84; ++g) {
        UP set = 0, slots = 0;
        U32 count = 0;
        if (!Rd(world + 0x170B8 + UP(g) * 8, set) || !set || !Rd(set + 0x10, count) || !Rd(set + 0x18, slots) || !slots || count > 0x2000) continue;
        for (U32 i = 0; i < count; ++i) {
            UP chr = 0;
            U32 npc = 0;
            if (!Rd(slots + UP(i) * 16, chr) || !chr || !Rd(chr + 0x70, npc)) continue;
            if (npc < 600030000u || npc > 600030999u) continue;
            if (found < cap) npcs[found] = npc;
            ++found;
        }
    }
    return found;
}
inline void LogInvaders(std::uint64_t& last, int& logs) noexcept {
    const int picked = FlagBit(12005379), shown = FlagBit(12005378), deadA = FlagBit(1042380620), deadB = FlagBit(1042380630);
    int heroA = -1, heroB = -1, native = 0;
    for (U32 i = 0; i < 10; ++i) {
        if (heroA < 0 && FlagBit(12005340 + i) == 1) heroA = int(i);
        if (heroB < 0 && FlagBit(12005350 + i) == 1) heroB = int(i);
    }
    for (U32 f = 70000; f <= 70172; ++f) native += FlagBit(f) == 1 ? 1 : 0;
    U32 npcs[6]{};
    const int chrs = SinnerChrs(npcs, 6);
    const std::uint64_t state = (std::uint64_t(picked + 1)) | (std::uint64_t(shown + 1) << 2) | (std::uint64_t(deadA + 1) << 4) |
                                (std::uint64_t(deadB + 1) << 6) | (std::uint64_t(heroA + 1) << 8) | (std::uint64_t(heroB + 1) << 12) |
                                (std::uint64_t(native) << 16) | (std::uint64_t(chrs + 1) << 24) | (std::uint64_t(npcs[0] % 1000) << 32) |
                                (std::uint64_t(npcs[1] % 1000) << 42);
    const U32 r16 = mutation::roll16.load(), m16 = mutation::match16.load();
    if (state == last || logs >= 80) return;
    last = state;
    ++logs;
    logger("ABYSS_BELURAT_INVADERS|picked=%d|hero=%d,%d|shown=%d|dead=%d,%d|native_picks=%d|chrs=%d|npc=%u,%u,%u,%u|mut16=%u,%u", picked, heroA, heroB,
           shown, deadA, deadB, native, chrs, npcs[0], npcs[1], npcs[2], npcs[3], r16, m16);
}

// how many 16 rows the roll / per-enemy match turned into layer 6, once the counts hold still for a second
inline void LogMutation(std::uint64_t& last, std::uint64_t& seen, int& logs) noexcept {
    const U32 r = mutation::roll16.load(), m = mutation::match16.load(), o = mutation::other16.load();
    const std::uint64_t now = (std::uint64_t(r & 0x1FFFFF) << 42) | (std::uint64_t(m & 0x1FFFFF) << 21) | std::uint64_t(o & 0x1FFFFF);
    const bool stable = now == seen;
    seen = now;
    if (!stable || now == last || logs >= 20) return;
    last = now;
    ++logs;
    logger("ABYSS_BELURAT_MUTATION|roll16=%u|match16=%u|other16=%u", r, m, o);
}


// ---- install ----
inline constexpr U8 kSite14[3] = {0x83, 0xF8, 0x04}, kSite14New[3] = {0x83, 0xF8, 0x05};
inline constexpr U8 kResolveHead[8] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C};
inline constexpr U8 kWeatherHead[8] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74};
inline constexpr U8 kDestroyHead[8] = {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x55, 0x56};
inline constexpr U8 kDrawParamCall[5] = {0xE8, 0x7B, 0x98, 0x08, 0x00};
inline constexpr U8 kAtlas[6] = {0x0F, 0xB6, 0xFA, 0x48, 0x8B, 0xD9};
inline constexpr U8 kAtlasReload[7] = {0x0F, 0xB7, 0x99, 0xC8, 0x0D, 0x00, 0x00};
inline constexpr U8 kSmallBaseCall[5] = {0xE8, 0xF9, 0x9C, 0x01, 0x00};
inline constexpr U8 kTownCall[5] = {0xE8, 0x80, 0x5E, 0xA0, 0xFF};
inline constexpr U8 kLivePointCall[5] = {0xE8, 0x0A, 0xE2, 0xD9, 0xFF};
inline constexpr U8 kResultPointCall[5] = {0xE8, 0xEA, 0x36, 0xC5, 0xFF};
inline constexpr U8 kGraceCall[3][5] = {{0xE8, 0x94, 0xBB, 0xFF, 0xFF}, {0xE8, 0x6B, 0xBA, 0xFF, 0xFF}, {0xE8, 0x64, 0xBA, 0xFF, 0xFF}};
inline constexpr UP kGraceSite[3] = {0x5C1787, 0x5C18A0, 0x5C18E7}, kGraceTarget[3] = {0x5BD320, 0x5BD310, 0x5BD350};

// Stubs in the page (also built by tools/belurat_test.cpp for a disassembly check).
struct Stubs { UP smallBase, town, livePoint, resultPoint, drawParam, atlas, atlasReload, grace[3]; std::size_t used; bool ok; };
inline Stubs BuildStubs(void* at, std::size_t size, UP base, UP smallBase, UP town, UP livePoint, UP resultPoint, UP drawParam,
                        UP atlas, UP atlasReload, UP grace) {
    code_patch::Asm a(at, size);
    Stubs s{};
    auto relay = [&](UP fn) { a.Align(16); const UP here = a.Here(); a.JmpAbs(fn); return here; };
    s.smallBase = relay(smallBase);
    s.town = relay(town);
    s.livePoint = relay(livePoint);
    s.resultPoint = relay(resultPoint);
    a.Align(16);
    s.drawParam = a.Here();
    a.B({0x48, 0x83, 0xEC, 0x28, 0x4C, 0x89, 0xF1, 0x89, 0xDA});   // sub rsp,28h; mov rcx,r14; mov edx,ebx
    a.CallAbs(drawParam);
    a.B({0x48, 0x83, 0xC4, 0x28, 0x48, 0x85, 0xC0, 0x78, 0x05});   // add rsp,28h; test rax,rax; js native
    a.B({0x89, 0xC3, 0x31, 0xC0, 0xC3});                           // mov ebx,eax; xor eax,eax; ret
    a.JmpAbs(base + 0x6AF200);
    static constexpr U8 fromEdi[2] = {0x89, 0xF9}, toEdi[2] = {0x89, 0xC7}, fromEbx[2] = {0x89, 0xD9}, toEbx[2] = {0x89, 0xC3};
    a.Align(16);
    s.atlas = a.Here();
    code_patch::EmitRegisterHook(a, kAtlas, sizeof kAtlas, fromEdi, toEdi, atlas, base + 0xEC2CE0);
    a.Align(16);
    s.atlasReload = a.Here();
    code_patch::EmitRegisterHook(a, kAtlasReload, sizeof kAtlasReload, fromEbx, toEbx, atlasReload, base + 0xEC3E4E);
    for (int i = 0; i < 3; ++i) {
        a.Align(16);
        s.grace[i] = a.Here();
        code_patch::EmitObserveCall(a, grace, base + kGraceTarget[i]);
    }
    s.used = a.n;
    s.ok = a.ok;
    return s;
}

inline bool ImageMatches(UP base) noexcept {
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        return pe->FileHeader.TimeDateStamp == kTimestamp && pe->OptionalHeader.SizeOfImage == kImageSize;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Same(UP base, UP rva, const U8* bytes, std::size_t n) noexcept {
    __try { return std::memcmp(reinterpret_cast<const void*>(base + rva), bytes, n) == 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The lion head relay (above). Optional: Belurat works without it. Same relay-page form as InstallSceneHeap.
inline bool InstallLion(UP base, LogFn log) {
    using namespace lion;
    auto fail = [&](const char* why) { if (log) log("ABYSS_BELURAT_LION_HOOK|ready=0|reason=%s|native_untouched=1", why); return false; };
    if (hooked.load()) return true;
    if (!Same(base, kCallSite, kCall, sizeof kCall)) return fail("callsite_bytes");
    void* stub = code_patch::AllocNear(base, kImageSize);
    if (!stub) return fail("relay_page");
    code_patch::Asm a(stub, 0x1000);
    a.JmpAbs(UP(&SpUpdate));
    DWORD oldPage{};
    if (!a.ok || !VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &oldPage)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("stub"); }
    std::int32_t rel{};
    if (!code_patch::Rel32(base + kCallSite + 5, reinterpret_cast<UP>(stub), rel)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("relay_range"); }
    U8 bytes[5] = {0xE8};
    std::memcpy(bytes + 1, &rel, 4);
    const code_patch::Write w{kCallSite, kCall, bytes, sizeof bytes};
    if (!code_patch::Apply(base, &w, 1)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("code_write"); }
    hooked.store(true);
    if (log) log("ABYSS_BELURAT_LION_HOOK|ready=1|call=3E0DF7|update=50ACD0|stub=%p|look=%d|end=%d|passive=%d", stub, kLook, kEnd, kPassive);
    return true;
}

inline bool Install(UP base, LogFn log) {
    logger = log;
    auto fail = [&](const char* why) { if (log) log("ABYSS_BELURAT_INSTALL|ready=0|reason=%s|native_untouched=1", why); return false; };
    if (ready.load()) return true;
    if (!ImageMatches(base)) return fail("game_exe");
    if (!Same(base, 0x6AB7A0, kResolveHead, 8) || !Same(base, 0xCA31A0, kWeatherHead, 8) || !Same(base, 0x641F70, kDestroyHead, 8))
        return fail("entry_bytes");
    image = base;
    page = code_patch::AllocNear(base, kImageSize);
    if (!page) return fail("relay_page");
    const Stubs s = BuildStubs(page, 0x1000, base, UP(&SmallBase), UP(&Town), UP(&LivePoint), UP(&ResultPoint), UP(&DrawParam),
                               UP(&AtlasPick), UP(&AtlasReload), UP(&Grace));
    DWORD oldPage{};
    if (!s.ok || !VirtualProtect(page, 0x1000, PAGE_EXECUTE_READ, &oldPage)) { VirtualFree(page, 0, MEM_RELEASE); page = nullptr; return fail("stubs"); }
    // rel32 call / jmp bytes for every redirected site
    struct Site { UP rva; const U8* expect; std::size_t size; UP to; U8 op; U8 bytes[8]; };
    Site sites[] = {
        {0x625980, kDrawParamCall, 5, s.drawParam, 0xE8, {}},   {0xEC2CDA, kAtlas, 6, s.atlas, 0xE9, {}},
        {0xEC3E47, kAtlasReload, 7, s.atlasReload, 0xE9, {}},   {0x628AB2, kSmallBaseCall, 5, s.smallBase, 0xE8, {}},
        {0x76367B, kTownCall, 5, s.town, 0xE8, {}},             {0x911081, kLivePointCall, 5, s.livePoint, 0xE8, {}},
        {0xA5BBA1, kResultPointCall, 5, s.resultPoint, 0xE8, {}},
        {kGraceSite[0], kGraceCall[0], 5, s.grace[0], 0xE8, {}}, {kGraceSite[1], kGraceCall[1], 5, s.grace[1], 0xE8, {}},
        {kGraceSite[2], kGraceCall[2], 5, s.grace[2], 0xE8, {}}};
    constexpr std::size_t kSites = sizeof sites / sizeof sites[0];
    code_patch::Write writes[kSites + 1]{};
    for (std::size_t i = 0; i < kSites; ++i) {
        std::int32_t rel{};
        if (!code_patch::Rel32(base + sites[i].rva + 5, sites[i].to, rel)) { VirtualFree(page, 0, MEM_RELEASE); page = nullptr; return fail("relay_range"); }
        std::memset(sites[i].bytes, 0x90, sizeof sites[i].bytes);
        sites[i].bytes[0] = sites[i].op;
        std::memcpy(sites[i].bytes + 1, &rel, 4);
        writes[i] = {sites[i].rva, sites[i].expect, sites[i].bytes, sites[i].size};
    }
    writes[kSites] = {0x6B0914, kSite14, kSite14New, sizeof kSite14};
    for (const auto& w : writes) if (!code_patch::Matches(base, w)) { VirtualFree(page, 0, MEM_RELEASE); page = nullptr; return fail("callsite_bytes"); }
    struct Entry { UP rva; void* detour; void** original; };
    const Entry entries[] = {{0x6AB7A0, reinterpret_cast<void*>(&ResolveVariant), reinterpret_cast<void**>(&originalResolve)},
                             {0xCA31A0, reinterpret_cast<void*>(&Weather), reinterpret_cast<void**>(&originalWeather)},
                             {0x641F70, reinterpret_cast<void*>(&DestroyGrid), reinterpret_cast<void**>(&originalDestroy)}};
    std::size_t created = 0;
    for (; created < 3; ++created)
        if (MH_CreateHook(reinterpret_cast<void*>(base + entries[created].rva), entries[created].detour, entries[created].original) != MH_OK) break;
    auto undoHooks = [&](std::size_t n) { while (n) { --n; MH_DisableHook(reinterpret_cast<void*>(base + entries[n].rva)); MH_RemoveHook(reinterpret_cast<void*>(base + entries[n].rva)); } };
    if (created != 3) { undoHooks(created); VirtualFree(page, 0, MEM_RELEASE); page = nullptr; return fail("minhook_create"); }
    if (!code_patch::Apply(base, writes, kSites + 1)) { undoHooks(3); VirtualFree(page, 0, MEM_RELEASE); page = nullptr; return fail("code_write"); }
    std::size_t enabled = 0;
    for (; enabled < 3; ++enabled) if (MH_EnableHook(reinterpret_cast<void*>(base + entries[enabled].rva)) != MH_OK) break;
    if (enabled != 3) {
        undoHooks(3);
        code_patch::Write back[kSites + 1];
        for (std::size_t i = 0; i <= kSites; ++i) back[i] = {writes[i].rva, writes[i].bytes, writes[i].expect, writes[i].size};
        (void)code_patch::Apply(base, back, kSites + 1);   // the stubs stay mapped: a thread may still be inside one
        return fail("minhook_enable");
    }
    ready.store(true);
    if (log) log("ABYSS_BELURAT_INSTALL|ready=1|page=%p|stub_bytes=%zu|entries=6AB7A0,CA31A0,641F70|calls=625980,628AB2,76367B,911081,A5BBA1,5C1787,5C18A0,5C18E7|mid=EC2CDA,EC3E47|byte=6B0916|patterns=%u-%u",
                 page, s.used, kPatternFirst, kPatternLast);
    //respawn diagnostics: optional, Belurat works without them
    bool respawnHook = Same(base, kFindRespawnRva, kFindRespawnHead, sizeof kFindRespawnHead) &&
                       MH_CreateHook(reinterpret_cast<void*>(base + kFindRespawnRva), reinterpret_cast<void*>(&FindRespawn),
                                     reinterpret_cast<void**>(&originalFindRespawn)) == MH_OK;
    if (respawnHook && MH_EnableHook(reinterpret_cast<void*>(base + kFindRespawnRva)) != MH_OK) {
        MH_RemoveHook(reinterpret_cast<void*>(base + kFindRespawnRva));
        respawnHook = false;
    }
    const HANDLE watcher = CreateThread(nullptr, 0, &WatchGraceFlags, nullptr, 0, nullptr);
    if (watcher) CloseHandle(watcher);
    if (log) log("ABYSS_BELURAT_DIAG|respawn_hook=%d|flag_watch=%d", respawnHook ? 1 : 0, watcher ? 1 : 0);
    (void)InstallLion(base, log);   //talisman 9900's lion head
    (void)InstallMutationLayer(base, log);   // Belurat's red rows aim at _60
    return true;
}

// The author's third DLL, FatePrelude.SceneAllocator10. 0x1D27EB0 (slot 13 of the scene node class, vtable
// 0x310CCD8) makes a child node whose 16-byte-entry container (0x1D27A50) grows on the caller's heap. Belurat's map
// pieces fill that heap, growth (0x1D28950) returns null and triggers DL_PANIC at <NULL>(275).
// As in the original mod, the call at 0x1D27F4C hands the container
// [exe+46984C0] instead (the failover allocator the shader bundle copy also uses) once that is set. Done at start,
// before the scene is built, and on its own: it needs neither Belurat being drawn nor the other sites.
inline constexpr UP kSceneCallSite = 0x1D27F4C, kSceneCallTarget = 0x1D27A50, kFailoverHeap = 0x46984C0;
inline constexpr U8 kSceneCall[5] = {0xE8, 0xFF, 0xFA, 0xFF, 0xFF};
inline std::atomic<bool> sceneHeap{false};
inline std::size_t BuildSceneHeapStub(void* at, std::size_t size, UP base) {
    code_patch::Asm a(at, size);
    a.B({0x48, 0xB8});                                         // mov rax, &[exe+46984C0]
    a.Q(base + kFailoverHeap);
    a.B({0x48, 0x8B, 0x00, 0x48, 0x85, 0xC0, 0x48, 0x0F, 0x45, 0xD0});   // mov rax,[rax]; test rax,rax; cmovne rdx,rax
    a.JmpAbs(base + kSceneCallTarget);
    return a.ok ? a.n : 0;
}
inline bool InstallSceneHeap(UP base, LogFn log) {
    auto fail = [&](const char* why) { if (log) log("ABYSS_SCENE_HEAP|ready=0|reason=%s|native_untouched=1", why); return false; };
    if (sceneHeap.load()) return true;
    if (!ImageMatches(base)) return fail("game_exe");
    if (!Same(base, kSceneCallSite, kSceneCall, sizeof kSceneCall)) return fail("callsite_bytes");
    void* stub = code_patch::AllocNear(base, kImageSize);
    if (!stub) return fail("relay_page");
    const std::size_t used = BuildSceneHeapStub(stub, 0x1000, base);
    DWORD oldPage{};
    if (!used || !VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &oldPage)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("stub"); }
    std::int32_t rel{};
    if (!code_patch::Rel32(base + kSceneCallSite + 5, reinterpret_cast<UP>(stub), rel)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("relay_range"); }
    U8 bytes[5] = {0xE8};
    std::memcpy(bytes + 1, &rel, 4);
    const code_patch::Write w{kSceneCallSite, kSceneCall, bytes, sizeof bytes};
    if (!code_patch::Apply(base, &w, 1)) { VirtualFree(stub, 0, MEM_RELEASE); return fail("code_write"); }
    sceneHeap.store(true);
    if (log) log("ABYSS_SCENE_HEAP|ready=1|call=1D27F4C|heap=[46984C0]|stub=%p|bytes=%zu", stub, used);
    return true;
}
}  // namespace belurat
