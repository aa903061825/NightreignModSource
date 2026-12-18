//训练场「更多」.
// The game's 训练用品 menu (CS::TrainingAreaEquipTopDialog, talk c1_159; nightreign.exe 69e0dc2a) builds its rows from a static
// table of 4 entries at 0x3C16D30, 0x88 bytes each: u32 text id (CL_MenuText 144001 武器, 144002 战技／魔法／祷告, 144003 消耗道具,
// 144600 指南书), plain data up to +0x48, then the row's std::function (functor at +0x48, impl pointer at +0x80 = +0x48).
// The table is a function-local static: the first build of the menu fills it (guard 0x3C16F50, 0xAB9EFD..0xABA0CD), then jumps
// to 0xAB999D; the loop: 0xAB99AB `lea rsi, [table]` .. 0xAB9E0D `inc edi; add rsi, 0x88; cmp edi, 4; jb`. Each row captures
// {entry, index}; picking it runs 0xAB9660(capture, result, ctx), which calls the entry's function into `result`.
// Here: the lea becomes a jump to a stub that asks Rows() for the table. On the first build (the game's table is filled by then)
//Rows checks it, copies it into a page next to the image with a fifth row 「更多」 (CL_MenuText_dlc01 98988604, otherwise
// 指南书's row) and turns the count to 5; a table that doesn't match keeps the game's 4 rows. Picking 更多 raises `picked` and runs
// as 指南书 (its capture: the fourth row, index 3), so the game still gets a valid result; Abyss raises 7440, the talk script
// closes the game's menu (c1_9) and the training page opens.
// The table is still empty on arrival at the Roundtable. Copying it before the first build
// causes REJECT|table and leaves the menu at four rows.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include "MinHook.h"
#include "abyss_code_patch.h"

namespace training_more {
using UP = std::uintptr_t;
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using LogFn = void (*)(const char*, ...);
inline constexpr U32 kTimestamp = 0x69e0dc2a, kImageSize = 0x7c5d600;
inline constexpr UP kTableRva = 0x3C16D30, kLeaRva = 0xAB99AB, kCountRva = 0xAB9E16, kPickRva = 0xAB9660;
inline constexpr UP kGuardLeaRva = 0xAB9EFD, kFillRva = 0xAB9F16;
inline constexpr std::size_t kStride = 0x88, kFn = 0x48, kImpl = 0x80, kRows = 4, kStubAt = 0x300;
inline constexpr U32 kTexts[kRows] = {144001, 144002, 144003, 144600};
inline constexpr UP kFnVtables[kRows] = {0x2C6E0B8, 0x2C6E0F0, 0x2C6E128, 0x2C6E160};
inline constexpr U32 kMoreText = 98988604;
inline constexpr U8 kLea[7] = {0x48, 0x8D, 0x35, 0x7E, 0xD3, 0x15, 0x03};                       // lea rsi, [rip+0x315D37E] = 0x3C16D30
inline constexpr U8 kCount[3] = {0x83, 0xFF, 0x04};                                            // cmp edi, 4
inline constexpr U8 kPickHead[5] = {0xE9, 0x50, 0x23, 0xF9, 0xFF};                             // jmp 0xA4B9B5
inline constexpr U8 kGuardLea[7] = {0x48, 0x8D, 0x0D, 0x4C, 0xD0, 0x15, 0x03};                  // lea rcx, [0x3C16F50] (the guard)
inline constexpr U8 kFill[10] = {0xC7, 0x05, 0x10, 0xCE, 0x15, 0x03, 0x81, 0x32, 0x02, 0x00};   // mov dword [0x3C16D30], 144001

struct Capture { UP entry; std::int32_t index; };
using Pick = void*(__fastcall*)(Capture*, void*, void*, void*);
inline Pick original = nullptr;
inline UP image = 0;
inline U8* page = nullptr;
inline UP rows = 0;          // our copy with 5 rows, once the first build made it
inline std::atomic<int> state{0};   // 0 before the first build, 1 five rows, 2 the game's 4 rows
inline std::atomic<bool> picked{false};
inline std::atomic<unsigned> picks{0};
inline LogFn logger = nullptr;
inline bool tried = false, installed = false;

// 更多 no longer runs 指南书's row. `result` is the row's job, an intrusive
// pointer (refcount at +8; 0x80B770 moves it and skips null, 0x214EAF0 / 0x214EB90 add / release): 更多 hands back an
// empty one, so the game starts no submenu; the talk script closes the menu on 7440 and the training page opens.
inline void* __fastcall OnPick(Capture* c, void* result, void* ctx, void* a4) {
    if (rows && c && c->entry == rows + kRows * kStride && result) {
        picked.store(true, std::memory_order_release);
        *static_cast<void**>(result) = nullptr;
        if (logger && picks.fetch_add(1) < 32) logger("ABYSS_TRAINING_MORE_PICK|index=%d|job=none", c->index);
        return result;
    }
    return original(c, result, ctx, a4);
}

inline bool Reject(const char* why) {
    if (logger) logger("ABYSS_TRAINING_MORE_REJECT|%s|native_menu_unchanged", why);
    return false;
}
inline bool Same(UP at, const U8* bytes, std::size_t n) noexcept { return std::memcmp(reinterpret_cast<const void*>(at), bytes, n) == 0; }
// The image's identity and the code sites (the loop's lea and count, the pick, the table's fill); `why` names the first mismatch.
inline bool Check(UP base, const char*& why) noexcept {
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<UP>(dos->e_lfanew));
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->FileHeader.TimeDateStamp != kTimestamp || nt->OptionalHeader.SizeOfImage != kImageSize) {
            why = "game_version"; return false;
        }
        if (!Same(base + kLeaRva, kLea, sizeof kLea)) { why = "code_lea"; return false; }
        if (!Same(base + kCountRva, kCount, sizeof kCount)) { why = "code_count"; return false; }
        if (!Same(base + kPickRva, kPickHead, sizeof kPickHead)) { why = "code_pick"; return false; }
        if (!Same(base + kGuardLeaRva, kGuardLea, sizeof kGuardLea) || !Same(base + kFillRva, kFill, sizeof kFill)) { why = "code_fill"; return false; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { why = "unreadable"; return false; }
}
// The table as the game filled it.
inline bool TableOk(UP base, U32& first) noexcept {
    __try {
        const UP t = base + kTableRva;
        first = *reinterpret_cast<const U32*>(t);
        for (std::size_t i = 0; i < kRows; ++i) {
            const UP e = t + i * kStride;
            if (*reinterpret_cast<const U32*>(e) != kTexts[i] || *reinterpret_cast<const UP*>(e + kFn) != base + kFnVtables[i] ||
                *reinterpret_cast<const UP*>(e + kImpl) != e + kFn) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Fill(UP base, U8* to) noexcept {
    __try {
        std::memcpy(to, reinterpret_cast<const void*>(base + kTableRva), kRows * kStride);
        std::memcpy(to + kRows * kStride, reinterpret_cast<const void*>(base + kTableRva + (kRows - 1) * kStride), kStride);
        std::memcpy(to + kRows * kStride, &kMoreText, sizeof kMoreText);
        for (std::size_t i = 0; i <= kRows; ++i) {
            const UP fn = reinterpret_cast<UP>(to + i * kStride + kFn);
            std::memcpy(to + i * kStride + kImpl, &fn, sizeof fn);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Called by the stub in place of `lea rsi, [table]`, on the game's thread, every time the menu is built.
inline UP Rows() noexcept {
    const UP table = image + kTableRva;
    const int s = state.load(std::memory_order_acquire);
    if (s == 1) return rows;
    if (s == 2) return table;
    U32 first = 0;
    if (!TableOk(image, first)) {
        state.store(2, std::memory_order_release);
        if (logger) logger("ABYSS_TRAINING_MORE_REJECT|table|first=%u|native_menu_unchanged", first);
        return table;
    }
    if (!Fill(image, page)) { state.store(2, std::memory_order_release); Reject("copy"); return table; }
    static constexpr U8 count[3] = {0x83, 0xFF, 0x05};   // cmp edi, 5
    const code_patch::Write w{kCountRva, kCount, count, sizeof count};
    if (!code_patch::Apply(image, &w, 1)) { state.store(2, std::memory_order_release); Reject("write_count"); return table; }
    rows = reinterpret_cast<UP>(page);
    state.store(1, std::memory_order_release);
    if (logger) logger("ABYSS_TRAINING_MORE_ROWS|rows=%p|text=%u|loop=5", reinterpret_cast<void*>(rows), kMoreText);
    return rows;
}
// rsi = Rows() with flags, the volatile registers and xmm0..5 kept, then on to the instruction after the lea.
inline std::size_t BuildStub(U8* at, std::size_t cap, UP handler, UP back) {
    code_patch::Asm a(at, cap);
    a.B({0x9C, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});   // pushfq; push rax rcx rdx r8 r9 r10 r11
    a.B({0x55, 0x48, 0x89, 0xE5, 0x48, 0x83, 0xE4, 0xF0});                         // push rbp; mov rbp,rsp; and rsp,-16
    a.B({0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00});                               // sub rsp,0x80
    a.SaveXmm();
    a.CallAbs(handler);
    a.B({0x48, 0x89, 0xC6});                                                       // mov rsi,rax
    a.LoadXmm();
    a.B({0x48, 0x89, 0xEC, 0x5D});                                                 // mov rsp,rbp; pop rbp
    a.B({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x9D}); // pop r11 r10 r9 r8 rdx rcx rax; popfq
    a.JmpAbs(back);
    return a.ok ? a.n : 0;
}

inline bool Install(UP base, LogFn log) {
    if (tried) return installed;
    tried = true; logger = log;
    const char* why = "";
    if (!base || !Check(base, why)) return Reject(why);
    auto* p = static_cast<U8*>(code_patch::AllocNear(base, kImageSize));
    if (!p) return Reject("no_page");
    const UP stub = reinterpret_cast<UP>(p + kStubAt);
    const std::size_t used = BuildStub(p + kStubAt, 0x1000 - kStubAt, reinterpret_cast<UP>(&Rows), base + kLeaRva + sizeof kLea);
    std::int32_t disp = 0;
    if (!used || !code_patch::Rel32(base + kLeaRva + 5, stub, disp)) { VirtualFree(p, 0, MEM_RELEASE); return Reject("far_page"); }
    FlushInstructionCache(GetCurrentProcess(), p, 0x1000);
    image = base; page = p;
    U8 jump[7] = {0xE9, 0, 0, 0, 0, 0x90, 0x90};   // jmp stub; nop; nop
    std::memcpy(jump + 1, &disp, sizeof disp);
    void* target = reinterpret_cast<void*>(base + kPickRva);
    if (MH_CreateHook(target, reinterpret_cast<void*>(&OnPick), reinterpret_cast<void**>(&original)) != MH_OK) return Reject("hook");
    if (MH_EnableHook(target) != MH_OK) { MH_RemoveHook(target); return Reject("hook"); }
    const code_patch::Write w{kLeaRva, kLea, jump, sizeof jump};
    if (!code_patch::Apply(base, &w, 1)) { MH_DisableHook(target); MH_RemoveHook(target); return Reject("write"); }
    installed = true;
    if (log) log("ABYSS_TRAINING_MORE_INSTALL|page=%p|stub=%zu|pick=00AB9660|rows=on_first_build", reinterpret_cast<void*>(p), used);
    return true;
}
}  // namespace training_more
