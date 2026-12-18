// Small machine-code helpers for hooks that MinHook can't express (Belurat port): a page of our own code within
// rel32 of the game image, a tiny emitter for the stubs that live there, and guarded writes over the game's code.
// The stubs are plain byte sequences; tools/belurat_test.cpp builds every one into a buffer so they can be read back
// with a disassembler before they ever run.
#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>

namespace code_patch {
using UP = std::uintptr_t;
using U8 = std::uint8_t;

// One private executable page just past the image, so a `call rel32` / `jmp rel32` from the game reaches it.
inline void* AllocNear(UP base, UP imageSize, std::size_t size = 0x1000) noexcept {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const UP granularity = info.dwAllocationGranularity;
    const UP first = (base + imageSize + granularity - 1) & ~(granularity - 1);
    for (UP distance = 0; distance < 0x70000000; distance += granularity) {
        const UP address = first + distance;
        if (address < first || address + size > base + 0x7ffff000) break;
        if (void* page = VirtualAlloc(reinterpret_cast<void*>(address), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
            return page;
    }
    return nullptr;
}

inline bool Rel32(UP from, UP to, std::int32_t& out) noexcept {
    const auto d = static_cast<std::int64_t>(to) - static_cast<std::int64_t>(from);
    if (d < std::numeric_limits<std::int32_t>::min() || d > std::numeric_limits<std::int32_t>::max()) return false;
    out = static_cast<std::int32_t>(d);
    return true;
}

// Emits into a fixed buffer; `ok` turns false on overflow.
struct Asm {
    U8* at;
    std::size_t cap, n = 0;
    bool ok = true;
    Asm(void* p, std::size_t size) : at(static_cast<U8*>(p)), cap(size) {}
    UP Here() const { return reinterpret_cast<UP>(at + n); }
    void Put(U8 x) { if (n < cap) at[n++] = x; else ok = false; }
    void B(std::initializer_list<U8> bytes) { for (U8 x : bytes) Put(x); }
    void Raw(const U8* p, std::size_t k) { for (std::size_t i = 0; i < k; ++i) Put(p[i]); }
    void Q(std::uint64_t v) { for (int i = 0; i < 8; ++i) Put(U8(v >> (8 * i))); }
    void CallAbs(UP a) { B({0xFF, 0x15, 0x02, 0x00, 0x00, 0x00, 0xEB, 0x08}); Q(a); }   // call [rip+2]; jmp over the literal
    void JmpAbs(UP a) { B({0xFF, 0x25, 0x00, 0x00, 0x00, 0x00}); Q(a); }                // jmp [rip+0]
    // movdqu [rsp+0x20+16*i], xmm_i (i = 0..5), and back
    void SaveXmm() { for (U8 i = 0; i < 6; ++i) B({0xF3, 0x0F, 0x7F, U8(0x44 + 8 * i), 0x24, U8(0x20 + 0x10 * i)}); }
    void LoadXmm() { for (U8 i = 0; i < 6; ++i) B({0xF3, 0x0F, 0x6F, U8(0x44 + 8 * i), 0x24, U8(0x20 + 0x10 * i)}); }
    void Align(std::size_t a) { while (n % a) Put(0xCC); }
};

// A mid-function hook that replaces a 32-bit register value: runs the displaced instructions, then
// reg = handler(reg) with flags, the volatile registers and xmm0..5 kept, then jumps back.
// movFromReg = `mov ecx, <reg>`, movToReg = `mov <reg>, eax` (2 bytes each).
inline void EmitRegisterHook(Asm& a, const U8* displaced, std::size_t displacedSize, const U8 movFromReg[2], const U8 movToReg[2],
                             UP handler, UP back) {
    a.Raw(displaced, displacedSize);
    a.B({0x9C, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});   // pushfq; push rax rcx rdx r8 r9 r10 r11
    a.B({0x55, 0x48, 0x89, 0xE5, 0x48, 0x83, 0xE4, 0xF0});                         // push rbp; mov rbp,rsp; and rsp,-16
    a.B({0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00});                               // sub rsp,0x80
    a.SaveXmm();
    a.Raw(movFromReg, 2);
    a.CallAbs(handler);
    a.Raw(movToReg, 2);
    a.LoadXmm();
    a.B({0x48, 0x89, 0xEC, 0x5D});                                                 // mov rsp,rbp; pop rbp
    a.B({0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x9D}); // pop r11 r10 r9 r8 rdx rcx rax; popfq
    a.JmpAbs(back);
}

// In place of a `call target`: handler(rdx) sees the call first (rcx/rdx/r8/r9 and xmm0..5 kept), then the call goes on.
inline void EmitObserveCall(Asm& a, UP handler, UP target) {
    a.B({0x51, 0x52, 0x41, 0x50, 0x41, 0x51});                // push rcx rdx r8 r9
    a.B({0x48, 0x81, 0xEC, 0x88, 0x00, 0x00, 0x00});          // sub rsp,0x88 (16-aligned again: entry was 8 off)
    a.SaveXmm();
    a.B({0x48, 0x89, 0xD1});                                  // mov rcx,rdx
    a.CallAbs(handler);
    a.LoadXmm();
    a.B({0x48, 0x81, 0xC4, 0x88, 0x00, 0x00, 0x00});          // add rsp,0x88
    a.B({0x41, 0x59, 0x41, 0x58, 0x5A, 0x59});                // pop r9 r8 rdx rcx
    a.JmpAbs(target);
}

// Writes over the game's code: every site is checked first, then all are written; a site whose bytes changed under
// us is put back. Returns false (nothing left written) on any mismatch.
struct Write { UP rva; const U8* expect; const U8* bytes; std::size_t size; };
inline bool Matches(UP base, const Write& w) noexcept {
    __try { return std::memcmp(reinterpret_cast<const void*>(base + w.rva), w.expect, w.size) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Apply(UP base, const Write* writes, std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) if (!Matches(base, writes[i])) return false;
    std::size_t done = 0;
    for (; done < count; ++done) {
        void* at = reinterpret_cast<void*>(base + writes[done].rva);
        DWORD old{};
        if (!VirtualProtect(at, writes[done].size, PAGE_EXECUTE_READWRITE, &old)) break;
        std::memcpy(at, writes[done].bytes, writes[done].size);
        DWORD unused{};
        VirtualProtect(at, writes[done].size, old, &unused);
    }
    if (done != count) {
        for (std::size_t i = 0; i < done; ++i) {
            void* at = reinterpret_cast<void*>(base + writes[i].rva);
            DWORD old{};
            if (VirtualProtect(at, writes[i].size, PAGE_EXECUTE_READWRITE, &old)) {
                std::memcpy(at, writes[i].expect, writes[i].size);
                DWORD unused{};
                VirtualProtect(at, writes[i].size, old, &unused);
            }
        }
    }
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    return done == count;
}
}  // namespace code_patch
