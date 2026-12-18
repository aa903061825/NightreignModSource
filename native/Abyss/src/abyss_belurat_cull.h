// 塔之镇 town culling by camera position.
// m60 tiles ignore MSB DrawGroups, but the game reads PartsDrawParam drawDist live every frame (drawtest). So the
// town's pieces are split offline into batches, each batch with its own cloned PartsDrawParam row (MSB Unk08), and
// here each batch row's drawDist is set to almost 0 while the camera is in a place from which none of the batch can be
// seen, and put back otherwise. A hidden batch also loses its shadow (shadowDrawDist) only where the data says its
// shadow falls nowhere visible ("shade" bits, all 0 = shadows untouched, as in formats v1/v2).
// Data in belurat_cull.bin beside this DLL includes cells, batch rows, per-cell shown and shade
// bits, a 2 m voxel table (global position -> cell, near the walkable town), then coarser voxel levels (32/64 m: the
// air above the town and the fields around it), the town's respawn points (flag -> global MSB position).
// Global position: x/z re-centre on the local player (floating origin). The respawn point manager ([exe+3C17C88],
// CSRespawnPointManImp, map of points at +8) holds the town's 7 grace respawn points (m60_10_09_62, flags
// 1027509760..66); the game's own getter 0xBA1C10 gives a point's position in the current frame, so point minus its
// MSB position (global = large-tile local + (10624, 0, 9600)) is the offset. Looking up town enemies' chr+0x80 by
// EntityId gives no reliable anchor. These respawn points are the ones the Belurat respawn
// hook already reads (abyss_belurat.h PickGracePoint). Two points of different flags are read every frame and must
// agree; the point list is rescanned every 2 s.
// Camera: [[exe+3C0B0E8]] +0x10 4x4, row 3 = position (same read as the Pose physics LOD).
// A batch is hidden only when the camera's cell for the last kAgree frames all hide it; showing is immediate.
// Anything missing or odd -> every batch row keeps its own value (the town as before).
#pragma once
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace belurat::cull {
using UP = std::uintptr_t;
using U8 = std::uint8_t;
using U16 = std::uint16_t;
using U32 = std::uint32_t;
using LogFn = void (*)(const char*, ...);

inline constexpr char kType[] = "PARTS_DRAW_PARAM_ST";
// PARTS_DRAW_PARAM_ST: +0x34 drawDist, +0x38 drawFadeRange, +0x3C shadowDrawDist, +0x40 shadowFadeRange
inline constexpr std::size_t kRowSize = 144, kDrawDist = 0x34, kShadowDist = 0x3C;
inline constexpr float kHidden[2] = {0.01f, 0.0f};
// diagnostic A/B (test builds only; 0 = off): cycle every abMs through cull (data) -> cull with every hidden batch's
// shadow off too (upper bound of what shadow culling could save; shadows may visibly go) -> no cull
inline ULONGLONG abMs = 0;
inline bool shadeAll = false;
inline ULONGLONG abStart = 0; inline int abPhase = -1;
inline long long tOffset = 0, tScan = 0, tApply = 0;   // max per summary window, QPC ticks
inline constexpr UP kCamera = 0x3C0B0E8;
// respawn points (static RE on exe 0x69E0DC2A): 0x5C3993 / 0xC3F31F load the manager from 0x3C17C88 and call
// 0xBA2B80 -> _FindRespawnPoint 0xBA5100; point position 0xBA1C10(point, out16) (16-byte aligned store), flag
// 0xBA1C30(point, &flag)
inline constexpr UP kRespawnMan = 0x3C17C88, kManLoad = 0x5C3993, kPointPos = 0xBA1C10, kPointFlag = 0xBA1C30;
inline constexpr U8 kManLoadBytes[7] = {0x48, 0x8B, 0x0D, 0xEE, 0x42, 0x65, 0x03};   // mov rcx,[rip+36542EE]
inline constexpr U8 kPointPosHead[12] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xDA, 0xE8, 0x92, 0xFB};
inline constexpr U8 kPointFlagHead[16] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF9};
inline constexpr ULONGLONG kScanMs = 2000, kRetryMs = 500, kSummaryMs = 10000;
inline constexpr int kAgree = 3;
// the log only had positions rounded to 1 m (all town points agreed within that); the calibrated line logs the real fit
inline constexpr float kYTol = 1.0f, kAgreeTol = 0.5f;
inline float fitDy = 0, fitAB = 0;

struct RowEntry { U32 id, pad; std::uint64_t data, name; };
// v2: pad[0..2] = 0; v3: pad[0] = coarse levels
struct Header { char magic[8]; U32 cells, batches, voxels, anchors; float vox, g0[3]; U32 showBytes, pad[3]; };
struct Anchor { U32 flag; float g[3]; };
struct Level { float size, g0[3]; std::vector<U32> key; std::vector<U16> cell; };
using PointPosFn = void*(__fastcall*)(UP, float*);
using PointFlagFn = void*(__fastcall*)(UP, U32*);

inline LogFn say = nullptr;
inline UP image = 0;
// data (loaded once)
inline Header hdr{};
inline int version = 0;
inline std::vector<std::int32_t> batchRow;
inline std::vector<U8> show;
inline std::vector<U8> shade;              // empty on v2 data
inline std::vector<U32> voxKey;
inline std::vector<U16> voxCell;
inline std::vector<Level> levels;
inline std::vector<Anchor> anchors;
inline int dataState = 0;   // 0 not tried, 1 ok, 2 missing/bad
// game functions (Bind; the offline test sets its own)
inline int bound = 0;       // 0 not tried, 1 ok, 2 bytes differ
inline UP manSlot = 0;
inline PointPosFn pointPos = nullptr;
inline PointFlagFn pointFlag = nullptr;
// table (worker)
inline std::atomic<int> state{0};   // 0 idle, 1 locating, 2 ready, 3 failed
inline std::atomic<bool> busy{false};
inline U8* table = nullptr;
inline std::size_t typeOffset = 0;
inline std::vector<U8*> rowAt;          // per batch
inline std::vector<std::uint64_t> saved; // per batch: drawDist + drawFadeRange
inline std::vector<std::uint64_t> savedShadow; // per batch: shadowDrawDist + shadowFadeRange
// runtime
inline std::vector<U8> hidden;          // per batch: 0 shown, 1 hidden, 2 hidden with its shadow
inline UP ptA = 0, ptB = 0;             // two town respawn points of different flags (0 = none)
inline const Anchor* anA = nullptr;
inline const Anchor* anB = nullptr;
inline float offset[2]{};               // current frame - global (x, z)
inline ULONGLONG scanAt = 0, summaryAt = 0;
inline int hist[kAgree] = {-2, -2, -2};
inline bool calibratedLogged = false;
inline float lastG[3]{};
inline int lastLevel = -1;              // -1 fine voxels / none, else coarse level index
inline int calLogs = 0, curCell = -2, pointsSeen = 0, townSeen = 0, yMiss = 0, agreeBest = 0, cellChanges = 0, writesTotal = 0,
           frames = 0, framesCulled = 0, framesCoarse = 0, frameFails = 0, scans = 0, scanFails = 0;

template <class T> bool Rd(UP a, T& out) noexcept {
    __try { out = *reinterpret_cast<const T*>(a); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Ptr(UP p) { return p >= 0x10000 && p < 0x800000000000ull && !(p & 7); }
inline bool SameBytes(UP at, const U8* b, std::size_t n) noexcept {
    __try { return !std::memcmp(reinterpret_cast<const void*>(at), b, n); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- data file ----
inline std::uint64_t Fnv(const U8* p, std::size_t n) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}
inline bool ParseData(const std::vector<U8>& b) {
    if (b.size() < sizeof(Header) + 8) return false;
    std::uint64_t tail;
    std::memcpy(&tail, b.data() + b.size() - 8, 8);
    if (Fnv(b.data(), b.size() - 8) != tail) return false;
    std::memcpy(&hdr, b.data(), sizeof hdr);
    version = !std::memcmp(hdr.magic, "BLRCULL3", 8) ? 3 : !std::memcmp(hdr.magic, "BLRCULL2", 8) ? 2 : 0;
    const U32 nLevels = version == 3 ? hdr.pad[0] : 0;
    if (!version || !hdr.cells || hdr.cells > 16384 || !hdr.batches || hdr.batches > 8192 || hdr.showBytes != (hdr.batches + 7) / 8 ||
        !(hdr.vox > 0.5f && hdr.vox < 16.f) || hdr.anchors < 2 || hdr.anchors > 64 || nLevels > 8 || hdr.pad[1] || hdr.pad[2] ||
        (version == 2 && hdr.pad[0])) return false;
    std::size_t at = sizeof hdr;
    auto take = [&](void* dst, std::size_t n) { if (at + n > b.size() - 8) return false; std::memcpy(dst, b.data() + at, n); at += n; return true; };
    auto align4 = [&]() { at = (at + 3) & ~std::size_t(3); };
    batchRow.resize(hdr.batches); show.resize(std::size_t(hdr.cells) * hdr.showBytes);
    shade.assign(version == 3 ? show.size() : 0, 0);
    voxKey.resize(hdr.voxels); voxCell.resize(hdr.voxels); anchors.resize(hdr.anchors);
    if (!take(batchRow.data(), batchRow.size() * 4) || !take(show.data(), show.size()) || (version == 3 && !take(shade.data(), shade.size())) ||
        !take(voxKey.data(), voxKey.size() * 4) || !take(voxCell.data(), voxCell.size() * 2)) return false;
    align4();
    levels.assign(nLevels, Level{});
    for (Level& l : levels) {
        U32 n = 0;
        if (!take(&l.size, 4) || !take(l.g0, 12) || !take(&n, 4) || !(l.size >= 1.f && l.size <= 1024.f) || n > (1u << 22)) return false;
        l.key.resize(n); l.cell.resize(n);
        if (!take(l.key.data(), n * 4ull) || !take(l.cell.data(), n * 2ull)) return false;
        align4();
        for (U16 c : l.cell) if (c >= hdr.cells) return false;
        for (std::size_t i = 1; i < n; ++i) if (l.key[i] <= l.key[i - 1]) return false;
    }
    if (!take(anchors.data(), anchors.size() * sizeof(Anchor)) || at != b.size() - 8) return false;
    for (U16 c : voxCell) if (c >= hdr.cells) return false;
    for (std::size_t i = 1; i < voxKey.size(); ++i) if (voxKey[i] <= voxKey[i - 1]) return false;
    for (std::size_t i = 1; i < anchors.size(); ++i) if (anchors[i].flag <= anchors[i - 1].flag) return false;
    return true;
}
inline bool LoadData() {
    HMODULE self = nullptr;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&LoadData), &self) || !GetModuleFileNameW(self, path, MAX_PATH)) return false;
    wchar_t* slash = std::wcsrchr(path, L'\\');
    if (!slash) return false;
    wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"belurat_cull.bin");
    FILE* f = nullptr;
    if (_wfopen_s(&f, path, L"rb") || !f) return false;
    std::vector<U8> b;
    U8 buf[65536];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
    std::fclose(f);
    return ParseData(b);
}
inline bool Bind() noexcept {
    if (!SameBytes(image + kManLoad, kManLoadBytes, sizeof kManLoadBytes) || !SameBytes(image + kPointPos, kPointPosHead, sizeof kPointPosHead) ||
        !SameBytes(image + kPointFlag, kPointFlagHead, sizeof kPointFlagHead)) return false;
    manSlot = image + kRespawnMan;
    pointPos = reinterpret_cast<PointPosFn>(image + kPointPos);
    pointFlag = reinterpret_cast<PointFlagFn>(image + kPointFlag);
    return true;
}

// ---- table (worker, once per run) ----
inline bool Readable(DWORD p) {
    return (p & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
           !(p & (PAGE_GUARD | PAGE_NOACCESS));
}
inline bool Parse(U8* p, std::size_t avail, std::size_t& type, int& count) noexcept {
    __try {
        if (avail < 0x58) return false;
        const U16 n = *reinterpret_cast<U16*>(p + 0xA);
        const std::uint64_t t = *reinterpret_cast<std::uint64_t*>(p + 0x10);
        const U32 names = *reinterpret_cast<U32*>(p);
        const std::size_t dir = 0x40 + std::size_t(n) * sizeof(RowEntry);
        if (!n || dir > avail || t < dir || t > avail || sizeof kType > avail - std::size_t(t) || names < dir || names > avail ||
            std::memcmp(p + t, kType, sizeof kType)) return false;
        const auto* r = reinterpret_cast<const RowEntry*>(p + 0x40);
        const std::size_t de = names < t ? names : std::size_t(t);
        const std::uint64_t f = r[0].data;
        if (f < dir || f >= de) return false;
        for (int i = 0; i < n; ++i)
            if (r[i].data != f + std::uint64_t(i) * kRowSize || kRowSize > de - std::size_t(r[i].data) || (i && int(r[i].id) <= int(r[i - 1].id))) return false;
        type = std::size_t(t); count = n;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline U8* Scan(U8* b, U8* e, std::size_t& type, int& count) noexcept {
    __try {
        for (U8* p = b; p + 0x58 <= e; p += 16) {
            const U16 n = *reinterpret_cast<U16*>(p + 0xA);
            if (!n) continue;
            const std::size_t remaining = std::size_t(e - p), dir = 0x40 + std::size_t(n) * sizeof(RowEntry);
            const std::uint64_t f = *reinterpret_cast<std::uint64_t*>(p + 0x48);
            if (dir > remaining || f < dir || f > remaining || f - dir > 4096) continue;
            if (Parse(p, remaining, type, count)) return p;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}
inline bool StillThere() noexcept {
    __try { return table && !std::memcmp(table + typeOffset, kType, sizeof kType); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline DWORD WINAPI Worker(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const ULONGLONG t0 = GetTickCount64();
    struct Region { U8* b; U8* e; };
    std::vector<Region> regions;
    MEMORY_BASIC_INFORMATION mbi{};
    for (U8* a = nullptr; VirtualQuery(a, &mbi, sizeof mbi);) {
        U8* e = static_cast<U8*>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && Readable(mbi.Protect) && !(mbi.Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE)))
            regions.push_back({static_cast<U8*>(mbi.BaseAddress), e});
        if (e <= a) break;
        a = e;
    }
    std::size_t type = 0; int count = 0; U8* found = nullptr;
    for (auto it = regions.rbegin(); it != regions.rend() && !found; ++it) found = Scan(it->b, it->e, type, count);
    int missing = 0;
    std::vector<U8*> at(hdr.batches, nullptr);
    std::vector<std::uint64_t> keep(hdr.batches, 0), keepShadow(hdr.batches, 0);
    if (found) {
        const auto* dir = reinterpret_cast<const RowEntry*>(found + 0x40);
        for (U32 b = 0; b < hdr.batches; ++b) {
            int lo = 0, hi = count - 1, idx = -1;
            while (lo <= hi) { const int m = (lo + hi) / 2; const int id = int(dir[m].id); if (id == batchRow[b]) { idx = m; break; } if (id < batchRow[b]) lo = m + 1; else hi = m - 1; }
            if (idx < 0) { ++missing; continue; }
            at[b] = found + dir[idx].data;
            std::memcpy(&keep[b], at[b] + kDrawDist, 8);
            std::memcpy(&keepShadow[b], at[b] + kShadowDist, 8);
        }
    }
    const bool writable = found && VirtualQuery(found, &mbi, sizeof mbi) && (mbi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE));
    if (say) say("ABYSS_BELURAT_CULL|locate=%d|table=%p|rows=%d|batches=%u|missing_rows=%d|writable=%d|ms=%llu", found ? 1 : 0, found, count,
                 hdr.batches, missing, writable ? 1 : 0, GetTickCount64() - t0);
    if (!found || missing || !writable) { state = 3; busy = false; return 0; }
    table = found; typeOffset = type; rowAt = std::move(at); saved = std::move(keep); savedShadow = std::move(keepShadow);
    hidden.assign(hdr.batches, 0);
    state = 2; busy = false;
    return 0;
}

// ---- positions ----
inline bool Camera(float out[3]) noexcept {
    UP cam = 0, c1 = 0;
    if (!Rd(image + kCamera, cam) || !Ptr(cam) || !Rd(cam, c1) || !Ptr(c1)) return false;
    float m[16];
    __try { std::memcpy(m, reinterpret_cast<const void*>(c1 + 0x10), sizeof m); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    const float len = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    for (int i = 12; i < 15; ++i) if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e5f) return false;
    if (!(len > .5f && len < 2.f)) return false;
    out[0] = m[12]; out[1] = m[13]; out[2] = m[14];
    return true;
}
inline const Anchor* FindAnchor(U32 flag) {
    auto it = std::lower_bound(anchors.begin(), anchors.end(), flag, [](const Anchor& a, U32 e) { return a.flag < e; });
    return it != anchors.end() && it->flag == flag ? &*it : nullptr;
}
inline bool PointFlag(UP point, U32& flag) noexcept {
    U32 f = 0;
    __try { pointFlag(point, &f); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    flag = f;
    return true;
}
inline bool PointPos(UP point, float out[3]) noexcept {
    alignas(16) float p[8]{};
    __try { pointPos(point, p); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]) || std::fabs(p[0]) > 1e5f || std::fabs(p[2]) > 1e5f) return false;
    out[0] = p[0]; out[1] = p[1]; out[2] = p[2];
    return true;
}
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
// every town point votes for an offset; the largest group within kAgreeTol wins if it holds 2 different flags
inline bool ScanPoints() noexcept {
    struct Seen { UP point; const Anchor* a; float off[2]; };
    Seen s[24];
    int k = 0, total = 0, ym = 0;
    UP man = 0, head = 0, n = 0;
    ++scans;
    if (!Rd(manSlot, man) || !Ptr(man) || !Rd(man + 8, head) || !Ptr(head) || !Rd(head, n)) { pointsSeen = townSeen = 0; return false; }
    for (; n && n != head && total < 1024; ++total, n = NextNode(n)) {
        UP point = 0; U32 f = 0; float p[3];
        if (!Rd(n + 0x28, point) || !Ptr(point) || !PointFlag(point, f)) continue;
        const Anchor* a = FindAnchor(f);
        if (!a || !PointPos(point, p)) continue;
        if (std::fabs(p[1] - a->g[1]) > kYTol) { ++ym; continue; }
        if (k < 24) s[k++] = {point, a, {p[0] - a->g[0], p[2] - a->g[2]}};
    }
    pointsSeen = total; townSeen = k; yMiss = ym;
    int best = -1, bestVotes = 0;
    for (int i = 0; i < k; ++i) {
        int v = 0;
        for (int j = 0; j < k; ++j) if (std::fabs(s[i].off[0] - s[j].off[0]) < kAgreeTol && std::fabs(s[i].off[1] - s[j].off[1]) < kAgreeTol) ++v;
        if (v > bestVotes) { bestVotes = v; best = i; }
    }
    agreeBest = bestVotes;
    if (best < 0) return false;
    int other = -1;
    for (int j = 0; j < k && other < 0; ++j)
        if (s[j].a != s[best].a && std::fabs(s[best].off[0] - s[j].off[0]) < kAgreeTol && std::fabs(s[best].off[1] - s[j].off[1]) < kAgreeTol) other = j;
    if (other < 0) return false;
    ptA = s[best].point; anA = s[best].a; ptB = s[other].point; anB = s[other].a;
    return true;
}
// this frame's offset from the two cached points; false = no offset this frame
inline bool FrameOffset() noexcept {
    if (!ptA || !ptB) return false;
    float a[3], b[3];
    if (!PointPos(ptA, a) || !PointPos(ptB, b) || std::fabs(a[1] - anA->g[1]) > kYTol || std::fabs(b[1] - anB->g[1]) > kYTol) return false;
    const float ax = a[0] - anA->g[0], az = a[2] - anA->g[2], bx = b[0] - anB->g[0], bz = b[2] - anB->g[2];
    if (std::fabs(ax - bx) > kAgreeTol || std::fabs(az - bz) > kAgreeTol) return false;
    offset[0] = ax; offset[1] = az;
    fitDy = (std::max)(std::fabs(a[1] - anA->g[1]), std::fabs(b[1] - anB->g[1]));
    fitAB = (std::max)(std::fabs(ax - bx), std::fabs(az - bz));
    return true;
}
inline bool Key(const float g[3], const float g0[3], float v, U32& key) {
    const int ix = int(std::floor((g[0] - g0[0]) / v)), iy = int(std::floor((g[1] - g0[1]) / v)), iz = int(std::floor((g[2] - g0[2]) / v));
    if (ix < 0 || iy < 0 || iz < 0 || ix >= 1024 || iy >= 1024 || iz >= 1024) return false;
    key = (U32(ix) << 20) | (U32(iz) << 10) | U32(iy);
    return true;
}
// fine 2 m voxels first, then the coarse levels in file order (smallest first); level = -1 for fine / none
inline int CellAt(const float g[3], int* level = nullptr) {
    if (level) *level = -1;
    U32 key;
    if (Key(g, hdr.g0, hdr.vox, key)) {
        auto it = std::lower_bound(voxKey.begin(), voxKey.end(), key);
        if (it != voxKey.end() && *it == key) return int(voxCell[std::size_t(it - voxKey.begin())]);
    }
    for (std::size_t li = 0; li < levels.size(); ++li) {
        const Level& l = levels[li];
        if (!Key(g, l.g0, l.size, key)) continue;
        auto it = std::lower_bound(l.key.begin(), l.key.end(), key);
        if (it != l.key.end() && *it == key) { if (level) *level = int(li); return int(l.cell[std::size_t(it - l.key.begin())]); }
    }
    return -1;
}

// ---- rows ----
inline bool Bit(const std::vector<U8>& v, int cell, U32 b) { return (v[std::size_t(cell) * hdr.showBytes + (b >> 3)] >> (b & 7)) & 1; }
inline bool HiddenIn(int cell, U32 b) { return cell >= 0 && !Bit(show, cell, b); }
inline bool ShadeIn(int cell, U32 b) { return cell >= 0 && (shadeAll || (!shade.empty() && Bit(shade, cell, b))); }
// hidden = hidden in every cell of cells[0..n) (n = 0 or any cell -1 -> everything shown); its shadow too when every
// one of those cells says so
inline int Apply(const int* cells, int n) noexcept {
    int writes = 0;
    __try {
        for (U32 b = 0; b < hdr.batches; ++b) {
            bool hide = n > 0, dark = n > 0;
            for (int i = 0; i < n && hide; ++i) { hide = HiddenIn(cells[i], b); dark = dark && ShadeIn(cells[i], b); }
            const U8 want = hide ? (dark ? 2 : 1) : 0;
            const U8 was = hidden[b];
            if (want == was) continue;
            if ((want != 0) != (was != 0))
                std::memcpy(rowAt[b] + kDrawDist, want ? static_cast<const void*>(kHidden) : &saved[b], 8);
            if ((want == 2) != (was == 2))
                std::memcpy(rowAt[b] + kShadowDist, want == 2 ? static_cast<const void*>(kHidden) : &savedShadow[b], 8);
            hidden[b] = want; ++writes;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return writes;
}
inline void Reset(const char* why) {
    if (state.load() == 2 && StillThere()) {
        const int w = Apply(nullptr, 0);
        if (say) say("ABYSS_BELURAT_CULL|restore=%s|writes=%d|cell_changes=%d|culled_frames=%d/%d", why, w, cellChanges, framesCulled, frames);
    }
    if (state.load() >= 2) { state = 0; table = nullptr; rowAt.clear(); saved.clear(); savedShadow.clear(); hidden.clear(); }
    ptA = ptB = 0; anA = anB = nullptr; scanAt = summaryAt = 0; curCell = -2; lastLevel = -1; for (int& h : hist) h = -2;
    calibratedLogged = false; cellChanges = writesTotal = frames = framesCulled = framesCoarse = frameFails = scans = scanFails = 0;
    abStart = 0; abPhase = -1; shadeAll = false; tOffset = tScan = tApply = 0;
}

// present thread, every frame while Belurat is ready
inline void Tick(bool live) noexcept {
    if (!dataState) {
        dataState = LoadData() ? 1 : 2;
        std::size_t coarse = 0, shadeBits = 0;
        for (const Level& l : levels) coarse += l.key.size();
        for (U8 x : shade) for (U8 y = x; y; y &= U8(y - 1)) ++shadeBits;
        if (say) say("ABYSS_BELURAT_CULL|data=%d|version=%d|cells=%u|batches=%u|voxels=%u|levels=%zu|coarse_voxels=%zu|shade_bits=%zu|points=%u",
                     dataState == 1 ? 1 : 0, version, hdr.cells, hdr.batches, hdr.voxels, levels.size(), coarse, shadeBits, hdr.anchors);
    }
    if (dataState != 1) return;
    if (!bound) {
        bound = Bind() ? 1 : 2;
        if (say) say("ABYSS_BELURAT_CULL|bind=%d", bound == 1 ? 1 : 0);
    }
    if (bound != 1) return;
    const int s = state.load(std::memory_order_acquire);
    if (!live) { if (s != 0 && s != 1) Reset("not_live"); return; }
    if (s == 0) {
        if (busy.exchange(true)) return;
        state = 1;
        if (HANDLE h = CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr)) CloseHandle(h); else { busy = false; state = 3; }
        return;
    }
    if (s != 2) return;
    if (!StillThere()) { if (say) say("ABYSS_BELURAT_CULL|table_gone=1"); state = 0; table = nullptr; rowAt.clear(); saved.clear(); savedShadow.clear(); hidden.clear(); return; }
    const ULONGLONG now = GetTickCount64();
    LARGE_INTEGER q0, q1; QueryPerformanceCounter(&q0);
    bool ok = FrameOffset();
    QueryPerformanceCounter(&q1); tOffset = (std::max)(tOffset, q1.QuadPart - q0.QuadPart);
    if (!scanAt || now - scanAt >= (ok ? kScanMs : kRetryMs)) {
        scanAt = now;
        QueryPerformanceCounter(&q0);
        const bool scanned = ScanPoints();
        QueryPerformanceCounter(&q1); tScan = (std::max)(tScan, q1.QuadPart - q0.QuadPart);
        if (scanned) ok = FrameOffset();
        else {
            ++scanFails; ok = false; ptA = ptB = 0;
            if (say && calLogs < 20) {
                ++calLogs;
                UP man = 0; Rd(manSlot, man);
                say("ABYSS_BELURAT_CULL|cal_fail=1|man=%p|points=%d|town=%d|y_miss=%d|agree=%d", reinterpret_cast<void*>(man), pointsSeen, townSeen, yMiss, agreeBest);
            }
        }
    }
    int cell = -1, level = -1;
    float cam[3];
    if (!ok) ++frameFails;
    else if (Camera(cam)) {
        const float g[3] = {cam[0] - offset[0], cam[1], cam[2] - offset[1]};
        std::memcpy(lastG, g, sizeof g);
        cell = CellAt(g, &level);
        if (!calibratedLogged && say) {
            calibratedLogged = true;
            say("ABYSS_BELURAT_CULL|calibrated=1|points=%d|town=%d|agree=%d|fit=%.3f,%.3f|offset=%.2f,%.2f|cam=%.1f,%.1f,%.1f|global=%.1f,%.1f,%.1f|cell=%d|level=%d",
                pointsSeen, townSeen, agreeBest, fitDy, fitAB, offset[0], offset[1], cam[0], cam[1], cam[2], g[0], g[1], g[2], cell, level);
        }
    }
    if (abMs) {
        if (!abStart) abStart = now;
        const int ph = int((now - abStart) / abMs % 3);
        if (ph != abPhase) {
            const int w = Apply(nullptr, 0);   // show all, then rebuild with this phase's rule
            abPhase = ph; shadeAll = ph == 1; for (int& h : hist) h = -2;
            if (say) say("ABYSS_BELURAT_CULL|ab=%d|mode=%s|restore_writes=%d|cell=%d|level=%d|g=%.0f,%.0f,%.0f", ph, ph == 0 ? "cull" : ph == 1 ? "cull_noshadow" : "off",
                         w, cell, level, lastG[0], lastG[1], lastG[2]);
        }
        if (abPhase == 2) cell = -1;
    }
    ++frames;
    if (cell >= 0) { ++framesCulled; if (level >= 0) ++framesCoarse; }
    lastLevel = cell >= 0 ? level : -1;
    bool settled = true;
    for (int i = 0; i < kAgree; ++i) settled = settled && hist[i] == cell;
    if (!settled) {
        const bool same = cell == hist[0];
        for (int i = kAgree - 1; i > 0; --i) hist[i] = hist[i - 1];
        hist[0] = cell;
        QueryPerformanceCounter(&q0);
        writesTotal += Apply(hist, kAgree);
        QueryPerformanceCounter(&q1); tApply = (std::max)(tApply, q1.QuadPart - q0.QuadPart);
        if (!same) ++cellChanges;
    }
    curCell = cell;
    if (!summaryAt) summaryAt = now;
    if (now - summaryAt >= kSummaryMs) {
        int hid = 0, dark = 0; for (U8 h : hidden) { hid += h != 0; dark += h == 2; }
        LARGE_INTEGER qf; QueryPerformanceFrequency(&qf); const double us = 1e6 / double(qf.QuadPart);
        if (say) say("ABYSS_BELURAT_CULL|cell=%d|level=%d|hidden_batches=%d/%u|shadow_off=%d|culled_frames=%d/%d|coarse_frames=%d|cell_changes=%d|writes=%d|frame_fails=%d|scans=%d/%d|town=%d|g=%.0f,%.0f,%.0f|offset=%.2f,%.2f|ab=%d|max_us=%.0f,%.0f,%.0f",
                     curCell, lastLevel, hid, hdr.batches, dark, framesCulled, frames, framesCoarse, cellChanges, writesTotal, frameFails, scans - scanFails, scans, townSeen,
                     lastG[0], lastG[1], lastG[2], offset[0], offset[1], abPhase, tOffset * us, tScan * us, tApply * us);
        summaryAt = now; frames = framesCulled = framesCoarse = cellChanges = writesTotal = frameFails = 0; tOffset = tScan = tApply = 0;
    }
}
}  // namespace belurat::cull
