// Levels 16..30 and stats above 99 (属性上限, 等级16～30,
// exe 9545e873). Included inside namespace relic_sys. The data half is in regulation
// (gen/build_reg.py: shared cap 30, Lv26 / Lv30 HeroStatus anchors, ReinforceParamWeapon n15..25, S290015..290029).
//   属性 255 : the eight clamps of 0x14020DA60 (each `clamp(v, 0, 99)`) go through one stub with 0..255; its "changed" result stays
//   转职 32 位: 0x140501CE0 (adds the stateInfo 2123 templates byte by byte, a sum past 127 turned negative and then 0) is
//             replaced by the same walk summed in 32 bits, 0..255; its two readers (0x140209E20 set level, 0x14020C5DD load)
//             take the bytes unsigned (movsx -> movzx), so a template stat may be 128..255
//   曲线尾段  : the 5-point evaluator 0x1406D2670 stops at the last x (99); for the stat graphs (CalcCorrectGraph 0 3 4 5 6 7 10 16
//             武器／异常补正, 100 HP, 101 FP, 104 精力) an input past it goes on along the last sloped segment, up to 255.
//             Up to the last x it is the native value. Other graphs and other callers are untouched (rows found by pointer).
//   等级     : Core keeps each hero at its own cap (the price hook asks 999,999,999 past it; a level past it anyway is set
//             back); past 15 the 执行者 HKS level marker 235 stays on (its pack is frozen at Lv15: 221..235 only).
namespace levels {
inline constexpr int kCap = 255;
static_assert(kCap == all_knowing::Cap);
inline constexpr UP ClampRva = 0x20DB31, ClampBack = 0x20DC52, TmplRva = 0x501CE0, SetRva = 0x209E34, LoadRva = 0x20C5DD,
                    EvalRva = 0x6D2670, GraphRva = 0xE87B10, HeroTmplRva = 0x6C8A60;
inline constexpr size_t kClampCopy = 13, kTmplCopy = 8, kEvalCopy = 9;
inline constexpr size_t kMovsx[] = {0x05, 0x21, 0x29, 0x31, 0x39, 0x41, 0x49, 0x51};   // 8 x `0F BE 44 24 xx`, same layout in both readers
inline constexpr U8 ClampBytes[] = {0x33, 0xC9, 0x41, 0x8B, 0x55, 0x00, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x79, 0x04, 0x8B, 0xF9, 0xEB, 0x0D, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x49, 0x0F, 0x4E, 0xC5, 0x8B, 0x38, 0x41, 0x89, 0x7D, 0x00, 0x8B, 0x16, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x79, 0x04, 0x8B, 0xD9, 0xEB, 0x0D, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x48, 0x0F, 0x4E, 0xC6, 0x8B, 0x18, 0x89, 0x1E, 0x41, 0x8B, 0x16, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x79, 0x05, 0x44, 0x8B, 0xD9, 0xEB, 0x0E, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x49, 0x0F, 0x4E, 0xC6, 0x44, 0x8B, 0x18, 0x45, 0x89, 0x1E, 0x41, 0x8B, 0x17, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x79, 0x05, 0x44, 0x8B, 0xD1, 0xEB, 0x0E, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x49, 0x0F, 0x4E, 0xC7, 0x44, 0x8B, 0x10, 0x45, 0x89, 0x17, 0x41, 0x8B, 0x14, 0x24, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x85, 0xD2, 0x79, 0x05, 0x44, 0x8B, 0xC9, 0xEB, 0x0E, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x49, 0x0F, 0x4E, 0xC4, 0x44, 0x8B, 0x08, 0x48, 0x8B, 0x75, 0x50, 0x45, 0x89, 0x0C, 0x24, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x8B, 0x16, 0x85, 0xD2, 0x79, 0x05, 0x44, 0x8B, 0xC1, 0xEB, 0x0E, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x48, 0x0F, 0x4E, 0xC6, 0x44, 0x8B, 0x00, 0x44, 0x89, 0x06, 0x48, 0x8B, 0x75, 0x58, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x8B, 0x16, 0x85, 0xD2, 0x79, 0x04, 0x8B, 0xD1, 0xEB, 0x0D, 0x83, 0xFA, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x48, 0x0F, 0x4E, 0xC6, 0x8B, 0x10, 0x4C, 0x8B, 0x75, 0x60, 0x89, 0x16, 0xC7, 0x45, 0x48, 0x63, 0x00, 0x00, 0x00, 0x41, 0x8B, 0x36, 0x85, 0xF6, 0x78, 0x0D, 0x83, 0xFE, 0x63, 0x48, 0x8D, 0x45, 0x48, 0x49, 0x0F, 0x4E, 0xC6, 0x8B, 0x08, 0x41, 0x89, 0x0E, 0x39, 0x7D, 0xD8};   // 0x14020DB31..0x14020DC55
inline constexpr U8 TmplBytes[] = {0x40, 0x53, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x48, 0x8B, 0x05, 0x79, 0x42, 0x5E, 0x03, 0x48, 0x33, 0xC4, 0x48, 0x89, 0x44, 0x24, 0x40, 0x48, 0x8B, 0x79, 0x08, 0x33, 0xC0, 0x48, 0x89, 0x44, 0x24, 0x30, 0x0F, 0x57, 0xC0, 0x89, 0x44, 0x24, 0x38, 0x41, 0x8B, 0xF0, 0x48, 0x8B, 0xDA, 0x0F, 0x11, 0x44, 0x24, 0x20, 0x48, 0x85, 0xFF, 0x0F, 0x84, 0x95, 0x00, 0x00, 0x00, 0x48, 0x89, 0xAC, 0x24, 0x88, 0x00, 0x00, 0x00, 0xBD, 0x4B, 0x08, 0x00, 0x00, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00, 0xF7, 0x47, 0x68, 0x03, 0x00, 0x0C, 0x80, 0x75, 0x68, 0x48, 0x8B, 0x07, 0x48, 0x85, 0xC0, 0x74, 0x60, 0x66, 0x39, 0xA8, 0x56, 0x01, 0x00, 0x00, 0x75, 0x57, 0x44, 0x8B, 0x80, 0xE8, 0x03, 0x00, 0x00, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0x8B, 0xD6, 0xE8, 0x03, 0x6D, 0x1C, 0x00, 0x84, 0xC0, 0x74, 0x40, 0x0F, 0xB6, 0x44, 0x24, 0x26, 0x00, 0x43, 0x06, 0x0F, 0xB6, 0x44, 0x24, 0x27, 0x00, 0x43, 0x07, 0x0F, 0xB6, 0x44, 0x24, 0x28, 0x00, 0x43, 0x08, 0x0F, 0xB6, 0x44, 0x24, 0x29, 0x00, 0x43, 0x09, 0x0F, 0xB6, 0x44, 0x24, 0x2A, 0x00, 0x43, 0x0A, 0x0F, 0xB6, 0x44, 0x24, 0x2B, 0x00, 0x43, 0x0B, 0x0F, 0xB6, 0x44, 0x24, 0x2C, 0x00, 0x43, 0x0C, 0x0F, 0xB6, 0x44, 0x24, 0x2D, 0x00, 0x43, 0x0D, 0x48, 0x8B, 0x7F, 0x38, 0x48, 0x85, 0xFF, 0x75, 0x86, 0x48, 0x8B, 0xAC, 0x24, 0x88, 0x00, 0x00, 0x00, 0x0F, 0xB6, 0x43, 0x06, 0x33, 0xC9, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x06, 0x0F, 0xB6, 0x43, 0x07, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x07, 0x0F, 0xB6, 0x43, 0x08, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x08, 0x0F, 0xB6, 0x43, 0x09, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x09, 0x0F, 0xB6, 0x43, 0x0A, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x0A, 0x0F, 0xB6, 0x43, 0x0B, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x0B, 0x0F, 0xB6, 0x43, 0x0C, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x0C, 0x0F, 0xB6, 0x43, 0x0D, 0x84, 0xC0, 0x0F, 0x48, 0xC1, 0x88, 0x43, 0x0D, 0x48, 0x8B, 0x4C, 0x24, 0x40, 0x48, 0x33, 0xCC, 0xE8, 0x7F, 0xEB, 0x18, 0x02, 0x48, 0x83, 0xC4, 0x50, 0x5F, 0x5E, 0x5B, 0xC3};   // 0x140501CE0..0x140501E29
inline constexpr U8 SetBytes[] = {0xE8, 0x87, 0xFD, 0xFF, 0xFF, 0x0F, 0xBE, 0x44, 0x24, 0x26, 0x48, 0x8D, 0x54, 0x24, 0x20, 0xF3, 0x0F, 0x10, 0x44, 0x24, 0x30, 0x48, 0x8B, 0xCB, 0xF3, 0x0F, 0x10, 0x4C, 0x24, 0x34, 0x89, 0x43, 0x34, 0x0F, 0xBE, 0x44, 0x24, 0x27, 0x89, 0x43, 0x38, 0x0F, 0xBE, 0x44, 0x24, 0x28, 0x89, 0x43, 0x3C, 0x0F, 0xBE, 0x44, 0x24, 0x29, 0x89, 0x43, 0x40, 0x0F, 0xBE, 0x44, 0x24, 0x2A, 0x89, 0x43, 0x44, 0x0F, 0xBE, 0x44, 0x24, 0x2B, 0x89, 0x43, 0x48, 0x0F, 0xBE, 0x44, 0x24, 0x2C, 0x89, 0x43, 0x4C, 0x0F, 0xBE, 0x44, 0x24, 0x2D};   // 0x140209E34..0x140209E8A
inline constexpr U8 LoadBytes[] = {0xE8, 0xDE, 0xD5, 0xFF, 0xFF, 0x0F, 0xBE, 0x44, 0x24, 0x26, 0x48, 0x8D, 0x54, 0x24, 0x20, 0xF3, 0x0F, 0x10, 0x44, 0x24, 0x30, 0x48, 0x8B, 0xCB, 0xF3, 0x0F, 0x10, 0x4C, 0x24, 0x34, 0x89, 0x43, 0x34, 0x0F, 0xBE, 0x44, 0x24, 0x27, 0x89, 0x43, 0x38, 0x0F, 0xBE, 0x44, 0x24, 0x28, 0x89, 0x43, 0x3C, 0x0F, 0xBE, 0x44, 0x24, 0x29, 0x89, 0x43, 0x40, 0x0F, 0xBE, 0x44, 0x24, 0x2A, 0x89, 0x43, 0x44, 0x0F, 0xBE, 0x44, 0x24, 0x2B, 0x89, 0x43, 0x48, 0x0F, 0xBE, 0x44, 0x24, 0x2C, 0x89, 0x43, 0x4C, 0x0F, 0xBE, 0x44, 0x24, 0x2D};   // 0x14020C5DD..0x14020C633
inline constexpr U8 EvalBytes[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x0F, 0x28, 0xD0, 0x0F, 0x57, 0xDB, 0xF3, 0x0F, 0x5D, 0x52, 0x10, 0x4D, 0x8B, 0xD1, 0x49, 0x8B, 0xF8, 0x0F, 0x2F, 0xD3, 0x0F, 0x86, 0xC0, 0x01, 0x00, 0x00};   // 0x1406D2670..0x1406D2690
inline constexpr U8 GraphBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x8B, 0xFA, 0x48, 0x8B, 0xF1, 0x33, 0xDB, 0x85, 0xD2};   // 0x140E87B10..0x140E87B2D
inline constexpr U8 HeroTmplBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00, 0x41, 0x8B, 0xF8, 0x8B, 0xF2, 0x48, 0x8B, 0xE9};   // 0x1406C8A60..0x1406C8A7F

// Core near page after the item hooks (..0xF9D0)
inline constexpr UP StatStub = 0xF9D0, TmplRelay = 0xFAE0, EvalTramp = 0xFAF0, EvalRelay = 0xFB10, NearEnd = 0xFB20;
inline constexpr int kTail[] = {0, 3, 4, 5, 6, 7, 10, 16, 100, 101, 104};
inline constexpr U32 kMarker = 235;   // [Malenia ] PlayersSoulLevel marker 15

using EvalFn = float(__fastcall*)(float, const float*, const float*, const float*);
using TmplFn = bool(__fastcall*)(void*, int, int);
inline EvalFn origEval{};
inline std::atomic<bool> clampOn{}, tmplOn{}, tailOn{}, tailReady{};
inline std::atomic<const float*> tailRow[std::size(kTail)]{};
inline std::atomic<U32> tailHits{}, tmplWide{};
inline constexpr UP CommonRva = 0xE81650;
inline constexpr U8 CommonBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xF9, 0x33, 0xDB, 0x48};
inline std::atomic<bool> capAbi{};   // PlayerCommonParam getter guarded (NativeCap below)
struct GraphRef { int id = -1, pad = 0; UP row = 0; };
inline void ResolveTail() noexcept {
    bool all = true;
    for (size_t i = 0; i < std::size(kTail); ++i) {
        if (tailRow[i].load(std::memory_order_relaxed)) continue;
        GraphRef h{};
        __try { Fn<void(__fastcall*)(GraphRef*, int)>(GraphRva)(&h, kTail[i]); } __except (EXCEPTION_EXECUTE_HANDLER) { h.row = 0; }
        if (h.row) tailRow[i].store(reinterpret_cast<const float*>(h.row)); else all = false;
    }
    if (all) tailReady.store(true);
}
inline float __fastcall EvalHook(float x, const float* xs, const float* ys, const float* adj) noexcept {
    const float r = origEval(x, xs, ys, adj);
    if (!(x > xs[4])) return r;
    if (!tailReady.load(std::memory_order_relaxed)) ResolveTail();
    bool mine = false;
    for (const auto& p : tailRow) if (p.load(std::memory_order_relaxed) == xs) { mine = true; break; }
    if (!mine) return r;
    for (int k = 3; k >= 0; --k)
        if (xs[k + 1] > xs[k]) {
            const float slope = (ys[k + 1] - ys[k]) / (xs[k + 1] - xs[k]);
            if (tailHits.fetch_add(1, std::memory_order_relaxed) < 8) Log("RELIC_LEVELS_TAIL|x=%.0f|last=%.0f|y=%.1f|slope=%.4f", x, xs[4], r, slope);
            return r + slope * (std::min(x, static_cast<float>(kCap)) - xs[4]);
        }
    return r;
}
//  能力倾向 after death: see Class below. TmplMod records which 2123 rows the last sum for the
// local player's owner used: (rows << 32) | hash of their ids; ~0 = none seen for this owner yet.
inline std::atomic<UP> classOwner{};
inline std::atomic<std::uint64_t> classSummed{~0ull};
inline U32 ClassMix(U32 id) noexcept { return id * 2654435761u + 0x9E3779B9u; }
inline std::uint64_t ClassPack(U32 n, U32 h) noexcept { return static_cast<std::uint64_t>(n) << 32 | h; }
// 0x140501CE0(effects owner, template out, level): what the native does, in 32 bits
inline void __fastcall TmplMod(UP owner, U8* out, int level) noexcept {
    int v[8];
    for (int i = 0; i < 8; ++i) v[i] = out[6 + i];   // the hero's own anchors (0..127)
    U32 n = 0, h = 0; bool whole = true;
    __try {
        for (UP e = Read<UP>(owner + 8); e; e = Read<UP>(e + 0x38)) {
            if (Read<U32>(e + 0x68) & 0x800C0003u) continue;
            const UP row = Read<UP>(e);
            if (!row || Read<std::uint16_t>(row + 0x156) != 0x84B) continue;
            ++n; h += ClassMix(Read<U32>(e + 8));
            alignas(16) U8 t[32]{};
            if (!Fn<TmplFn>(HeroTmplRva)(t, level, Read<int>(row + 0x3E8))) continue;
            for (int i = 0; i < 8; ++i) v[i] += static_cast<std::int8_t>(t[6 + i]);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { whole = false; }
    if (whole && owner && owner == classOwner.load(std::memory_order_relaxed)) classSummed.store(ClassPack(n, h), std::memory_order_relaxed);
    bool wide = false;
    for (int i = 0; i < 8; ++i) { const int c = std::clamp(v[i], 0, kCap); wide |= c > 127; out[6 + i] = static_cast<U8>(c); }
    if (wide && tmplWide.fetch_add(1, std::memory_order_relaxed) < 8)
        Log("RELIC_LEVELS_TEMPLATE|level=%d|stats=%d,%d,%d,%d,%d,%d,%d,%d", level, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
}
inline bool Relay(U8* memory, UP at, UP target) noexcept { Code c; c.absolute(target); if (c.b.size() > 0x10) return false; memcpy(memory + at, c.b.data(), c.b.size()); return true; }
inline void Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    bool clean = true; for (UP i = StatStub; i < NearEnd; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("RELIC_LEVELS_PREPARE|near_page_used"); return; }
    // the eight clamps: clamp in place to 0..kCap, then the registers the tail compares (edi ebx edx ecx)
    if (ExactGuard(ClampRva, ClampBytes, sizeof ClampBytes)) {
        Code s;
        for (U8 d = 0; d < 32; d += 4) {
            s.bytes({0x41, 0x8B, 0x45, d, 0x85, 0xC0, 0x79, 0x02, 0x31, 0xC0, 0x3D}); s.u32(kCap);   // mov eax,[r13+d] / <0 -> 0 / cmp
            s.bytes({0x7E, 0x05, 0xB8}); s.u32(kCap);                                                // > cap -> cap
            s.bytes({0x41, 0x89, 0x45, d});                                                           // mov [r13+d],eax
        }
        // Before reloading the registers compared at ClampBack. 32 bytes of loads + 14 for the jump.
        auto p = JumpPatch(imageBase + ClampRva, ClampBytes, kClampCopy, start + StatStub);
        if (p.address && s.b.size() + 46 <= TmplRelay - StatStub)
            all_knowing::Prepare(memory, start, patches, s, TmplRelay - StatStub - s.b.size() - 46);
        s.bytes({0x41, 0x8B, 0x7D, 0x00, 0x41, 0x8B, 0x5D, 0x04, 0x45, 0x8B, 0x5D, 0x08, 0x45, 0x8B, 0x55, 0x0C,
                 0x45, 0x8B, 0x4D, 0x10, 0x45, 0x8B, 0x45, 0x14, 0x41, 0x8B, 0x55, 0x18, 0x41, 0x8B, 0x4D, 0x1C});
        s.absolute(imageBase + ClampBack);
        if (s.b.size() <= TmplRelay - StatStub) {
            memcpy(memory + StatStub, s.b.data(), s.b.size());
            if (p.address) { patches.push_back(p); clampOn = true; }
        }
    }
    // the template sum + its two readers, all or none
    if (ExactGuard(TmplRva, TmplBytes, sizeof TmplBytes) && ExactGuard(SetRva, SetBytes, sizeof SetBytes) &&
        ExactGuard(LoadRva, LoadBytes, sizeof LoadBytes) && ExactGuard(HeroTmplRva, HeroTmplBytes, sizeof HeroTmplBytes) &&
        Relay(memory, TmplRelay, reinterpret_cast<UP>(&TmplMod))) {
        auto p = JumpPatch(imageBase + TmplRva, TmplBytes, kTmplCopy, start + TmplRelay);
        bool ok = p.address != 0;
        std::vector<Patch> mz;
        for (const UP base : {SetRva, LoadRva})
            for (const size_t o : kMovsx) {
                const U8* at = (base == SetRva ? SetBytes : LoadBytes) + o;
                ok &= at[0] == 0x0F && at[1] == 0xBE && at[2] == 0x44 && at[3] == 0x24;
                Patch z; z.address = imageBase + base + o; z.before.assign(at, at + 5); z.after = z.before; z.after[1] = 0xB6; mz.push_back(z);
            }
        if (ok) { patches.push_back(p); patches.insert(patches.end(), mz.begin(), mz.end()); tmplOn = true; }
    }
    // the curve tail
    if (ExactGuard(EvalRva, EvalBytes, sizeof EvalBytes) && ExactGuard(GraphRva, GraphBytes, sizeof GraphBytes)) {
        Code t; t.b.assign(EvalBytes, EvalBytes + kEvalCopy); t.absolute(imageBase + EvalRva + kEvalCopy);
        if (t.b.size() <= EvalRelay - EvalTramp && Relay(memory, EvalRelay, reinterpret_cast<UP>(&EvalHook))) {
            memcpy(memory + EvalTramp, t.b.data(), t.b.size()); origEval = reinterpret_cast<EvalFn>(start + EvalTramp);
            auto p = JumpPatch(imageBase + EvalRva, EvalBytes, kEvalCopy, start + EvalRelay);
            if (p.address) { patches.push_back(p); tailOn = true; }
        }
    }
    capAbi = ExactGuard(CommonRva, CommonBytes, sizeof CommonBytes);
    Log("RELIC_LEVELS_PREPARE|clamp=%u|template=%u|tail=%u|cap=%d|native_cap=%u", unsigned(clampOn.load()), unsigned(tmplOn.load()), unsigned(tailOn.load()), kCap, unsigned(capAbi.load()));
}
// the native cap (PlayerCommonParam row 0 +0x6E, one row for the process; its 7 readers all go through 0x140E81650): set to the
// local hero's cap for the run so the level-up menu says MAX there; back to the regulation value (30) in the hub. The readers
// that change a level skip remote characters (0x140670F80 asks vtable +0x128 first), teammates level on their own machines.
inline int capOrig = -1, capSet = -1;
inline void NativeCap(int want) noexcept {   // want < 0: the regulation value
    if (!capAbi.load(std::memory_order_relaxed)) return;
    if (want < 0) { if (capOrig < 0) return; want = capOrig; }
    if (want == capSet) return;
    UP out[4]{};
    __try {
        Fn<UP*(__fastcall*)(UP*)>(CommonRva)(out);
        if (!out[0]) return;
        auto* p = reinterpret_cast<volatile std::uint16_t*>(out[0] + 0x6E);
        if (capOrig < 0) capOrig = *p;
        *p = static_cast<std::uint16_t>(want);
    } __except (EXCEPTION_EXECUTE_HANDLER) { capAbi = false; Log("RELIC_LEVELS_NATIVE_CAP|exception|off"); return; }
    Log("RELIC_LEVELS_NATIVE_CAP|%d->%d|regulation=%d", capSet, want, capOrig);
    capSet = want;
}
// a run: the hero's own cap, the 执行者 marker past 15
struct Run { bool live{}, marker{}; int capped{}; std::uint64_t classLast{~0ull}, classTried{~0ull}, classTriedAt{~0ull}; };
inline Run run{};
//  (能力倾向): the game sums the active 2123 rows (能力倾向／转职) when it sets a level
// (0x140209BC0 -> 0x140501CE0: a level up, the death level-down 0x1406012F0, a load) and when the effect manager's update finds
// a different COUNT of them than last time (0x14050AFCC: manager+0x22, then 0x140209E20 + 0x14020DCD0). Death / revive / a new
// day strip them and Core puts them back (Abyss StartKeep -> w.ids). If the death level-down sums while they are stripped and
// Core puts them back before the manager counts again, the count matches the old one and nothing sums them back in. The
// game's own add refreshes stats for stateInfo 619 only (0x1403DB674: 0x140209E20 at the level it has, then 0x14020E170,
// 0x14020DCD0; 0x20DCD0 keeps the current HP/FP/stamina). Here the same three run when the local player's active 2123 rows
// differ from what the last sum for it used and have held for one poll (a row Core just put back is still pending, and while
// it is missing Core puts it back in the same tick). Alive only; the level stays, nothing is sent. RELIC_CLASS_SET logs each
// change of the live set, so a log shows whether the rows came back at all.
inline std::atomic<U32> classRestats{}, classSets{};
inline bool ClassScan(UP mgr, U32& n, U32& h) noexcept {   // the walk and test TmplMod sums
    n = h = 0;
    __try {
        unsigned guard = 0;
        for (UP e = Read<UP>(mgr + 8); e && guard < 4096; e = Read<UP>(e + 0x38), ++guard) {
            if (Read<U32>(e + 0x68) & 0x800C0003u) continue;
            const UP row = Read<UP>(e);
            if (!row || Read<std::uint16_t>(row + 0x156) != 0x84B) continue;
            ++n; h += ClassMix(Read<U32>(e + 8));
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Class(UP chr, UP data) noexcept {
    if (!tmplOn.load(std::memory_order_relaxed) || !eng::levelAbi.load(std::memory_order_relaxed)) return;
    const UP mgr = Read<UP>(chr + 0x190, 0); if (!mgr || Read<UP>(mgr + 0x10, 0) != chr) return;
    if (classOwner.exchange(mgr) != mgr) classSummed.store(~0ull);
    U32 n = 0, h = 0; if (!ClassScan(mgr, n, h)) return;
    const std::uint64_t cur = ClassPack(n, h), last = run.classLast; run.classLast = cur;
    const std::uint64_t summed = classSummed.load(std::memory_order_relaxed);
    if (cur != last) {
        if (classSets.fetch_add(1, std::memory_order_relaxed) < 64)
            Log("RELIC_CLASS_SET|rows=%u|was=%d|summed_rows=%d|alive=%u", n, last == ~0ull ? -1 : static_cast<int>(last >> 32),
                summed == ~0ull ? -1 : static_cast<int>(summed >> 32), unsigned(Live(chr)));
        return;
    }
    if (summed == cur || (summed == ~0ull && n == 0)) return;
    if (cur == run.classTried && summed == run.classTriedAt) return;   // tried for this pair already: wait for a change
    if (!Live(chr)) return;
    const int level = Read<int>(data + eng::kLevelOff, 0); if (level < 1 || level > 99) return;
    run.classTried = cur; run.classTriedAt = summed;
    __try {
        Fn<void(__fastcall*)(UP, int)>(eng::SetLevelRva)(data, level);
        Fn<void(__fastcall*)(UP)>(eng::RefreshARva)(data);
        Fn<void(__fastcall*)(UP)>(eng::RefreshBRva)(data);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_CLASS_RESTAT|exception|level=%d", level); return; }
    if (classRestats.fetch_add(1, std::memory_order_relaxed) < 64)
        Log("RELIC_CLASS_RESTAT|level=%d|rows=%u|summed_rows=%d|now=%u", level, n, summed == ~0ull ? -1 : static_cast<int>(summed >> 32),
            unsigned(classSummed.load(std::memory_order_relaxed) == cur));
}
inline void Start() noexcept { run = Run{}; run.live = true; }
inline void Off(UP chr) noexcept {
    NativeCap(-1);
    if (run.marker && chr) Remove(chr, kMarker, "levels_hub", true);
    if (run.live && run.capped) Log("RELIC_LEVELS_END|capped=%d", run.capped);
    run = Run{};
}
inline void Tick(UP chr, UP data) noexcept {
    if (!run.live || !data || !chr) return;
    Class(chr, data);
    const int level = Read<int>(data + eng::kLevelOff, 0);
    const int e = eng::run.e;
    NativeCap(e == eng::Ascetic ? -1 : e >= 0 ? eng::Cap(e) : 15);
    if (e != eng::Ascetic) {   // 苦行 goes past 7 on purpose (an exchange); the engine sets it back
        const int cap = e >= 0 ? eng::Cap(e) : 15;
        if (level > cap && eng::levelAbi.load() && eng::SetLevel(data, cap)) {
            ++run.capped; Log("RELIC_LEVELS_CAP|level=%d->%d|engine=%d", level, cap, e);
            if (eng::run.highest > cap) eng::run.highest = cap;
            return;
        }
    }
    if (level > 15) {
        U8 have = 0; const U32 id = kMarker;
        (void)Present(chr, &id, 1, &have, nullptr);
        if (!have) { Apply(chr, kMarker, run.marker ? "levels_marker_again" : "levels_marker", run.marker); run.marker = true; }
    }
}
} // namespace levels
