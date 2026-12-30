// Self-test for modules/aspectguard: runs the game's own bytes (0xfca1e0..0xfca204)
// at the same offset inside a fake image with a 0x0 rect and checks the results.
#include "../modules/aspectguard/AspectGuard.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace gameplay_host {
void Log(unsigned, const char* event, unsigned long code) noexcept { std::printf("LOG %s code=%lu\n", event ? event : "", code); }
}

namespace {
int failures = 0;
void Check(bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); if(!ok) ++failures; }

struct Result { int wide; int high; double ratio; };
using Stub = void (*)(Result*);

// Last-resort catcher: records divide faults the guard let through and skips them.
volatile LONG caught = 0;
volatile DWORD64 caughtRip = 0;
LONG CALLBACK Catcher(EXCEPTION_POINTERS* info) {
    if(info->ExceptionRecord->ExceptionCode != EXCEPTION_INT_DIVIDE_BY_ZERO) return EXCEPTION_CONTINUE_SEARCH;
    InterlockedIncrement(&caught);
    caughtRip = info->ContextRecord->Rip;
    info->ContextRecord->Rip += 2;            // every test idiv is F7 F9
    info->ContextRecord->Rax = 0; info->ContextRecord->Rdx = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

BYTE* MakeImage() {
    auto* base = static_cast<BYTE*>(VirtualAlloc(nullptr, 0xfcb000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if(!base) { std::printf("FAIL VirtualAlloc %lu\n", GetLastError()); std::exit(2); }
    const BYTE prologue[] = {
        0x53, 0x57, 0x41,0x54, 0x41,0x57,        // push rbx, rdi, r12, r15
        0x48,0x83,0xec,0x28,                     // sub rsp,28h
        0x0f,0x29,0x34,0x24,                     // movaps [rsp],xmm6
        0x49,0x89,0xc8,                          // mov r8,rcx (result*)
        0x31,0xdb, 0x31,0xff, 0x31,0xc9          // ebx = edi = ecx = 0: rect 0x0, gcd path skipped
    };
    const BYTE epilogue[] = {
        0x45,0x89,0x38,                          // mov [r8],r15d
        0x45,0x89,0x60,0x04,                     // mov [r8+4],r12d
        0xf2,0x41,0x0f,0x11,0x70,0x08,           // movsd [r8+8],xmm6
        0x0f,0x28,0x34,0x24,                     // movaps xmm6,[rsp]
        0x48,0x83,0xc4,0x28,                     // add rsp,28h
        0x41,0x5f, 0x41,0x5c, 0x5f, 0x5b, 0xc3   // pop r15, r12, rdi, rbx; ret
    };
    const DWORD start = aspect_guard::kContextAt - 0x20;
    std::memset(base + start, 0x90, 0x20);
    std::memcpy(base + start, prologue, sizeof(prologue));
    std::memcpy(base + aspect_guard::kContextAt, aspect_guard::kContext, sizeof(aspect_guard::kContext));
    std::memcpy(base + aspect_guard::kContextAt + sizeof(aspect_guard::kContext), epilogue, sizeof(epilogue));
    // Unrelated divide by zero elsewhere: xor ecx,ecx; xor eax,eax; cdq; idiv ecx; ret
    const BYTE other[] = {0x31,0xc9, 0x31,0xc0, 0x99, 0xf7,0xf9, 0xc3};
    std::memcpy(base + 0x1000, other, sizeof(other));
    FlushInstructionCache(GetCurrentProcess(), base, 0xfcb000);
    return base;
}
}

int main() {
    LoadLibraryW(L"user32.dll");                 // the game has it; GF resolves GetSystemMetrics at Arm
    BYTE* base = MakeImage();
    auto stub = reinterpret_cast<Stub>(base + aspect_guard::kContextAt - 0x20);
    auto other = reinterpret_cast<void (*)()>(base + 0x1000);
    PVOID catcher = AddVectoredExceptionHandler(0, Catcher);
    Check(catcher != nullptr, "catcher installed");

    // 1. Unguarded: the game bytes fault at +fca1f7 (and +fca1ff).
    Result r{};
    stub(&r);
    Check(caught == 2, "unguarded 0x0 rect faults twice");
    Check(caughtRip == reinterpret_cast<DWORD64>(base) + aspect_guard::kSecond, "unguarded last fault at +fca1ff");

    // 2. Signature mismatch refuses.
    base[aspect_guard::kFirst] ^= 0xff;
    Check(!aspect_guard::Arm(base) && aspect_guard::gHandler == nullptr, "changed bytes refused");
    base[aspect_guard::kFirst] ^= 0xff;
    FlushInstructionCache(GetCurrentProcess(), base + aspect_guard::kFirst, 1);

    // 3. Image check refuses a non-game module.
    Check(!aspect_guard::Install(reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr))), "non-game image refused");

    // 4. Guarded: no fault reaches the catcher, ratio = primary screen.
    Check(aspect_guard::Arm(base), "armed");
    caught = 0;
    r = {};
    stub(&r);
    const auto want = aspect_guard::ScreenRatio();
    std::printf("INFO screen ratio %ld:%ld (%.6f), got %d:%d (%.6f)\n", want.wide, want.high, want.value, r.wide, r.high, r.ratio);
    Check(caught == 0, "guarded run has no fault left");
    Check(r.wide == want.wide && r.high == want.high, "r15d/r12d = reduced screen ratio");
    Check(std::fabs(r.ratio - want.value) < 1e-9, "xmm6 = width/height (not NaN)");
    Check(aspect_guard::gHits == 1, "one guard hit (second idiv divides by 1)");

    // 5. Same code, other address: not ours.
    caught = 0;
    other();
    Check(caught == 1 && caughtRip == reinterpret_cast<DWORD64>(base) + 0x1005, "other divide faults pass through");

    aspect_guard::gMetrics = nullptr;
    const auto fallback = aspect_guard::ScreenRatio();
    Check(fallback.wide == 16 && fallback.high == 9, "fallback 16:9");

    aspect_guard::Disarm();
    caught = 0;
    stub(&r);
    Check(caught == 2, "disarmed faults again");
    RemoveVectoredExceptionHandler(catcher);
    std::printf("ASPECT_GUARD_TESTS %s failures=%d\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
