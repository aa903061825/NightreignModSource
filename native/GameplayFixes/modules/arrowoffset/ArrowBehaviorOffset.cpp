// Extends SpEffectParam.arrowBehaviorOffset (+0x39a) beyond vanilla's hardcoded 10..31 switch tables
// so ported greases (offsets 36..49) route bows to their own BehaviorParam_PC rows (5036..5049 / 5086..5099)
// and custom nocked-arrow FXRs on the bowstring.
//
// Static RE of nightreign.exe (TimeDateStamp 0x69e0dc2a, SizeOfImage 0x7c5d600):
//   1. Primary bow BehaviorParam_PC offset switch: RVA 0x668d48..0x668dad (101 bytes).
//      Vanilla adds r15b to ebx only for {10..13, 20..24, 27..31}; bitmask 0x003E7C0F shifted from 10.
//      We replace the 101-byte switch in place with a 30-byte bitmask check covering vanilla + 36..49
//      (0x000000FFFC3E7C0F) plus short jmp + NOP pad. Clobbers only eax, rcx, rdx, flags (all dead/scratch).
//   2. Secondary BehaviorParam_PC offset switch: RVA 0x821e8b..0x821ed7 (76 bytes).
//      Vanilla adds r14b to ebx only for {10..13, 20..24}; bitmask 0x00007C0F shifted from 10.
//      Replaced in place with a 30-byte bitmask check covering vanilla + 36..49 (0x000000FFFC007C0F).
//   3. Nocked-arrow FXR lookup on bowstring: RVA 0xee30b0 (int32_t* (int32_t* out, uint8_t offset, uint8_t wepType)).
//      Hooked via MinHook: for bow weapon types (0x2c, 0x33) and our 9 grease offsets {36..39, 41..45}, returns the
//      grease's private NR-format nocked-arrow FXR (16450150..16450230); offset 40 and all other inputs fall through.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#ifndef ARROWOFFSET_SELF_TEST
#include "MinHook.h"
#endif

namespace {
constexpr uint32_t kTimestamp = 0x69e0dc2a;
constexpr uint32_t kImageSize = 0x7c5d600;

constexpr uintptr_t kPrimarySwitchRva = 0x668d48;
constexpr uint8_t kPrimaryOrig[101] = {
    0x41,0x0f,0xb6,0xc7,0x83,0xc0,0xf6,0x83,0xf8,0x15,0x77,0x59,0x48,0x8d,0x15,0xa5,
    0x72,0x99,0xff,0x48,0x98,0x8b,0x8c,0x82,0xa0,0x8e,0x66,0x00,0x48,0x03,0xca,0xff,
    0xe1,0x83,0xc3,0x0a,0xeb,0x3f,0x83,0xc3,0x0b,0xeb,0x3a,0x83,0xc3,0x0c,0xeb,0x35,
    0x83,0xc3,0x0d,0xeb,0x30,0x83,0xc3,0x14,0xeb,0x2b,0x83,0xc3,0x15,0xeb,0x26,0x83,
    0xc3,0x16,0xeb,0x21,0x83,0xc3,0x17,0xeb,0x1c,0x83,0xc3,0x18,0xeb,0x17,0x83,0xc3,
    0x1b,0xeb,0x12,0x83,0xc3,0x1c,0xeb,0x0d,0x83,0xc3,0x1d,0xeb,0x08,0x83,0xc3,0x1e,
    0xeb,0x03,0x83,0xc3,0x1f
};

constexpr uintptr_t kSecondarySwitchRva = 0x821e8b;
constexpr uint8_t kSecondaryOrig[76] = {
    0x41,0x0f,0xb6,0xc6,0x83,0xc0,0xf6,0x83,0xf8,0x10,0x77,0x40,0x48,0x8d,0x15,0x62,
    0xe1,0x7d,0xff,0x48,0x98,0x8b,0x8c,0x82,0xb0,0x1f,0x82,0x00,0x48,0x03,0xca,0xff,
    0xe1,0x83,0xc3,0x0a,0xeb,0x26,0x83,0xc3,0x0b,0xeb,0x21,0x83,0xc3,0x0c,0xeb,0x1c,
    0x83,0xc3,0x0d,0xeb,0x17,0x83,0xc3,0x14,0xeb,0x12,0x83,0xc3,0x15,0xeb,0x0d,0x83,
    0xc3,0x16,0xeb,0x08,0x83,0xc3,0x17,0xeb,0x03,0x83,0xc3,0x18
};

constexpr uintptr_t kNockedArrowRva = 0xee30b0;
constexpr uint8_t kNockedArrowOrig[37] = {
    0x4c,0x8b,0xc9,0x41,0x0f,0xb6,0xc8,0x83,0xe9,0x2c,0x74,0x3c,0x83,0xe9,0x01,0x74,
    0x2e,0x83,0xe9,0x01,0x74,0x20,0x83,0xe9,0x05,0x74,0x2d,0x83,0xf9,0x01,0x74,0x0b,
    0xe9,0x5d,0x4e,0xad,0xff
};

// 30-byte core:
//   movzx eax, r15b/r14b          (4 bytes: 41 0f b6 c7 / c6)
//   lea   ecx, [rax - 10]         (3 bytes: 8d 48 f6)
//   cmp   ecx, 39                 (3 bytes: 83 f9 27)  ; offsets 10..49
//   ja    +18                     (2 bytes: 77 12)     ; -> byte 30
//   mov   rdx, imm64              (10 bytes: 48 ba <mask>)
//   bt    rdx, rcx                (4 bytes: 48 0f a3 ca)
//   jnc   +2                      (2 bytes: 73 02)     ; -> byte 30
//   add   ebx, eax                (2 bytes: 01 c3)
// followed by short jmp to end of original switch block + 0x90 NOP pad.
template <size_t N>
void BuildPatch(uint8_t (&out)[N], uint8_t srcModRm, uint64_t mask) noexcept {
    static_assert(N >= 32 && N <= 128);
    uint8_t core[30] = {
        0x41, 0x0f, 0xb6, srcModRm,
        0x8d, 0x48, 0xf6,
        0x83, 0xf9, 0x27,
        0x77, 0x12,
        0x48, 0xba, 0, 0, 0, 0, 0, 0, 0, 0,
        0x48, 0x0f, 0xa3, 0xca,
        0x73, 0x02,
        0x01, 0xc3
    };
    std::memcpy(core + 14, &mask, sizeof(mask));
    std::memcpy(out, core, sizeof(core));
    out[30] = 0xeb;
    out[31] = static_cast<uint8_t>(N - 32);
    if constexpr (N > 32) {
        std::memset(out + 32, 0x90, N - 32);
    }
}

constexpr uint64_t kPrimaryMask   = 0x000000FFFC3E7C0Full; // vanilla {10..13,20..24,27..31} | custom {36..49}
constexpr uint64_t kSecondaryMask = 0x000000FFFC007C0Full; // vanilla {10..13,20..24} | custom {36..49}

int32_t LookupCustomNockedSfx(uint8_t offset) noexcept {
    switch (offset) {
        case 36: return 16450150; // 2001400 Messmerfire Grease
        case 37: return 16450160; // 2001410 Dragonbolt Grease
        case 38: return 16450170; // 2001420 Royal Magic Grease
        case 39: return 16450180; // 2001430 Golden Grease
        case 41: return 16450200; // 2001480 Dragon Communion Grease
        case 42: return 16450210; // 2001600 Festive Grease
        case 43: return 16450220; // 1380    Blighted Grease
        case 44: return 16450230; // 1390    Frenzyflame Grease
        case 45: return 16450190; // 2001450 Eternal Sleep Grease (offset 40 is reserved)
        default: return -1;
    }
}

using NockedArrowFn = int32_t*(__fastcall*)(int32_t* outId, uint8_t offset, uint8_t wepType);
NockedArrowFn originalNockedArrow = nullptr;
volatile LONG nockedHits = 0;

int32_t* __fastcall HookNockedArrow(int32_t* outId, uint8_t offset, uint8_t wepType) noexcept {
    if (outId && (wepType == 0x2c || wepType == 0x33)) {
        const int32_t customSfx = LookupCustomNockedSfx(offset);
        if (customSfx > 0) {
            *outId = customSfx;
            InterlockedIncrement(&nockedHits);
            return outId;
        }
    }
    return originalNockedArrow(outId, offset, wepType);
}

#ifndef ARROWOFFSET_SELF_TEST
uintptr_t gameBase = 0;

void ModuleLog(const char* event, unsigned long code = 0) noexcept {
    gameplay_host::Log(FIX_MODULE_ID, event, code);
}

struct HookInstallLock {
    HANDLE held = nullptr;
    HookInstallLock() noexcept {
        wchar_t name[64]{};
        swprintf_s(name, L"Local\\EldenNR-HookInstall-%lu", GetCurrentProcessId());
        static HANDLE shared = CreateMutexW(nullptr, FALSE, name);
        const DWORD wait = shared ? WaitForSingleObject(shared, 3000) : WAIT_FAILED;
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) held = shared;
    }
    ~HookInstallLock() { if (held) ReleaseMutex(held); }
    HookInstallLock(const HookInstallLock&) = delete;
    HookInstallLock& operator=(const HookInstallLock&) = delete;
};

template <size_t N>
bool Match(uintptr_t rva, const uint8_t (&bytes)[N]) noexcept {
    return std::memcmp(reinterpret_cast<const void*>(gameBase + rva), bytes, N) == 0;
}

template <size_t N>
bool PatchCode(uintptr_t rva, const uint8_t (&expected)[N], const uint8_t (&replacement)[N]) noexcept {
    void* dst = reinterpret_cast<void*>(gameBase + rva);
    DWORD oldProt = 0;
    if (!VirtualProtect(dst, N, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    bool ok = false;
    if (std::memcmp(dst, expected, N) == 0) {
        std::memcpy(dst, replacement, N);
        FlushInstructionCache(GetCurrentProcess(), dst, N);
        ok = true;
    }
    DWORD ignored = 0;
    VirtualProtect(dst, N, oldProt, &ignored);
    return ok;
}

DWORD WINAPI Install(void*) {
    gameBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase + dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.TimeDateStamp != kTimestamp || nt->OptionalHeader.SizeOfImage != kImageSize ||
        !Match(kPrimarySwitchRva, kPrimaryOrig) || !Match(kSecondarySwitchRva, kSecondaryOrig) ||
        !Match(kNockedArrowRva, kNockedArrowOrig)) {
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");
        return 1;
    }

    uint8_t primaryPatch[sizeof(kPrimaryOrig)]{};
    uint8_t secondaryPatch[sizeof(kSecondaryOrig)]{};
    BuildPatch(primaryPatch, 0xc7, kPrimaryMask);
    BuildPatch(secondaryPatch, 0xc6, kSecondaryMask);

    void* nockedTarget = reinterpret_cast<void*>(gameBase + kNockedArrowRva);
    {
        HookInstallLock lock;
        if (MH_Initialize() != MH_OK) { ModuleLog("HOOK_INIT_FAILED"); return 2; }
        if (MH_CreateHook(nockedTarget, reinterpret_cast<void*>(HookNockedArrow),
                          reinterpret_cast<void**>(&originalNockedArrow)) != MH_OK) {
            ModuleLog("HOOK_CREATE_FAILED");
            return 3;
        }
        if (!PatchCode(kPrimarySwitchRva, kPrimaryOrig, primaryPatch)) {
            MH_RemoveHook(nockedTarget);
            ModuleLog("PRIMARY_PATCH_FAILED");
            return 4;
        }
        if (!PatchCode(kSecondarySwitchRva, kSecondaryOrig, secondaryPatch)) {
            // Roll back primary patch on failure
            PatchCode(kPrimarySwitchRva, primaryPatch, kPrimaryOrig);
            MH_RemoveHook(nockedTarget);
            ModuleLog("SECONDARY_PATCH_FAILED");
            return 5;
        }
        if (MH_EnableHook(nockedTarget) != MH_OK) {
            PatchCode(kSecondarySwitchRva, secondaryPatch, kSecondaryOrig);
            PatchCode(kPrimarySwitchRva, primaryPatch, kPrimaryOrig);
            MH_RemoveHook(nockedTarget);
            ModuleLog("HOOK_ENABLE_FAILED");
            return 6;
        }
    }
    ModuleLog("READY_ARROW_OFFSET|primary=668D48|secondary=821E8B|nocked=EE30B0|custom=36..49|nocked_off=36..39,41..45");
    return 0;
}
#endif
} // namespace

#ifndef ARROWOFFSET_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        HANDLE thread = CreateThread(nullptr, 0, Install, nullptr, 0, nullptr);
        if (thread) CloseHandle(thread);
    }
    return TRUE;
}
#else
// Self-test: execute the assembled x86-64 patch bytes directly for all 256 byte inputs (0..255)
// and verify HookNockedArrow across all offsets and weapon types.
namespace {
int checks = 0;
void Check(bool ok, const char* msg) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL %d: %s\n", checks, msg); ExitProcess(1); }
}

uint32_t ExpectedPrimary(uint32_t base, uint8_t off) {
    if ((off >= 10 && off <= 13) || (off >= 20 && off <= 24) || (off >= 27 && off <= 31) ||
        (off >= 36 && off <= 49)) {
        return base + off;
    }
    return base;
}
uint32_t ExpectedSecondary(uint32_t base, uint8_t off) {
    if ((off >= 10 && off <= 13) || (off >= 20 && off <= 24) || (off >= 36 && off <= 49)) {
        return base + off;
    }
    return base;
}

using HarnessFn = uint32_t(__fastcall*)(uint32_t base, uint8_t off);

template <size_t N>
HarnessFn MakeHarness(const uint8_t (&patch)[N], bool useR15) {
    // Harness signature: uint32_t (ecx = base, dl = off) -> eax = updated ebx
    //   push rbx; push r14; push r15
    //   mov ebx, ecx
    //   movzx r15d/r14d, dl
    //   <patch bytes: N bytes>
    //   mov eax, ebx
    //   pop r15; pop r14; pop rbx; ret
    uint8_t* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Check(mem != nullptr, "VirtualAlloc");
    size_t p = 0;
    mem[p++] = 0x53;                   // push rbx
    mem[p++] = 0x41; mem[p++] = 0x56;  // push r14
    mem[p++] = 0x41; mem[p++] = 0x57;  // push r15
    mem[p++] = 0x89; mem[p++] = 0xcb;  // mov ebx, ecx
    if (useR15) {
        mem[p++] = 0x44; mem[p++] = 0x0f; mem[p++] = 0xb6; mem[p++] = 0xfa; // movzx r15d, dl
    } else {
        mem[p++] = 0x44; mem[p++] = 0x0f; mem[p++] = 0xb6; mem[p++] = 0xf2; // movzx r14d, dl
    }
    std::memcpy(mem + p, patch, N);
    p += N;
    mem[p++] = 0x89; mem[p++] = 0xd8;  // mov eax, ebx
    mem[p++] = 0x41; mem[p++] = 0x5f;  // pop r15
    mem[p++] = 0x41; mem[p++] = 0x5e;  // pop r14
    mem[p++] = 0x5b;                   // pop rbx
    mem[p++] = 0xc3;                   // ret
    DWORD old = 0;
    Check(VirtualProtect(mem, 4096, PAGE_EXECUTE_READ, &old) != 0, "VirtualProtect RX");
    FlushInstructionCache(GetCurrentProcess(), mem, p);
    return reinterpret_cast<HarnessFn>(mem);
}

int32_t* __fastcall FakeOriginalNocked(int32_t* outId, uint8_t offset, uint8_t wepType) noexcept {
    *outId = (wepType == 0x33 || wepType == 0x2c) ? (5000000 + offset) : -1;
    return outId;
}
} // namespace

int main() {
    uint8_t p1[sizeof(kPrimaryOrig)]{};
    uint8_t p2[sizeof(kSecondaryOrig)]{};
    BuildPatch(p1, 0xc7, kPrimaryMask);
    BuildPatch(p2, 0xc6, kSecondaryMask);
    auto fn1 = MakeHarness(p1, true);
    auto fn2 = MakeHarness(p2, false);
    for (int off = 0; off <= 255; ++off) {
        const auto u = static_cast<uint8_t>(off);
        Check(fn1(5000, u) == ExpectedPrimary(5000, u), "primary switch 5000");
        Check(fn1(5050, u) == ExpectedPrimary(5050, u), "primary switch 5050");
        Check(fn2(5000, u) == ExpectedSecondary(5000, u), "secondary switch 5000");
        Check(fn2(5050, u) == ExpectedSecondary(5050, u), "secondary switch 5050");
    }
    originalNockedArrow = FakeOriginalNocked;
    for (int off = 0; off <= 255; ++off) {
        const auto u = static_cast<uint8_t>(off);
        for (uint8_t wt : {uint8_t(0x2c), uint8_t(0x33), uint8_t(0x37), uint8_t(0x01)}) {
            int32_t out = 0;
            int32_t* ret = HookNockedArrow(&out, u, wt);
            Check(ret == &out, "nocked returns out ptr");
            const int32_t customSfx = LookupCustomNockedSfx(u);
            if ((wt == 0x2c || wt == 0x33) && customSfx > 0) {
                Check(out == customSfx, "custom nocked sfx");
            } else {
                const int32_t exp = (wt == 0x2c || wt == 0x33) ? (5000000 + off) : -1;
                Check(out == exp, "fallback nocked sfx");
            }
        }
    }
    std::printf("ARROW_OFFSET_PASS checks=%d primary_256=1 secondary_256=1 nocked_hits=%ld\n",
                checks, static_cast<long>(nockedHits));
    return 0;
}
#endif
