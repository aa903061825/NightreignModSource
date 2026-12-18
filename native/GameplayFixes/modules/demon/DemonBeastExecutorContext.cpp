#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <iterator>
#include "MinHook.h"
#include "Decision.h"

namespace {
using U32 = std::uint32_t;
using UP = std::uintptr_t;
using IsExecutorFn = bool(__fastcall*)(void*);

constexpr U32 kExpectedTimeDateStamp = 0x69E0DC2A;
constexpr U32 kExpectedSizeOfImage = 0x07C5D600;
constexpr UP kWorldSlotRva = 0x03C0F0A8ULL;
constexpr UP kWorldPrimaryControlledOffset = 0x174E8ULL;
constexpr UP kWorldOverrideControlledOffset = 0x174F0ULL;
constexpr UP kPlayerVtableRva = 0x02C307F8ULL;
constexpr UP kPlayerIsExecutorVtableSlotRva = 0x02C30940ULL;
constexpr UP kPlayerIsExecutorFunctionRva = 0x0066D800ULL;
constexpr int kRelicEffect = 8680000;
constexpr int kBeastPreludeEffect = 707125;
constexpr int kBeastActiveEffect = 707115;
constexpr unsigned char kExpectedIsExecutorFunctionBytes[] = {
    0x48,0x83,0xEC,0x28,
    0x48,0x8B,0x01,
    0xFF,0x90,0x78,0x01,0x00,0x00,
    0x3C,0x08,
    0x0F,0x94,0xC0,
    0x48,0x83,0xC4,0x28,
    0xC3
};

UP gBase = 0;
IsExecutorFn gOriginalIsExecutor = nullptr;
std::atomic<bool> gBorrowObserved{false};

bool LikelyPointer(const UP value) noexcept {
    return value >= 0x10000ULL && value <= 0x00007FFFFFFFFFFFULL && (value & 0x7ULL) == 0;
}

template<class T>
bool Read(const UP address, T* value) noexcept {
    if (value == nullptr || address < 0x10000ULL || address > 0x00007FFFFFFFFFFFULL) {
        return false;
    }
    __try {
        *value = *reinterpret_cast<const T*>(address);
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void Trace(const char* message) noexcept {
    if (message == nullptr) {
        return;
    }
    char line[768]{};
    sprintf_s(line, "ERNTRACE|NRDBCTX|%s", message);
    OutputDebugStringA(line);
}

UP World() noexcept {
    UP world = 0;
    if (gBase == 0 || !Read(gBase + kWorldSlotRva, &world) || !LikelyPointer(world)) {
        return 0;
    }
    return world;
}

UP PrimaryActor() noexcept {
    const UP world = World();
    UP actor = 0;
    if (world == 0 || !Read(world + kWorldPrimaryControlledOffset, &actor) || !LikelyPointer(actor)) {
        return 0;
    }
    return actor;
}

UP ActiveActor() noexcept {
    const UP world = World();
    if (world == 0) {
        return 0;
    }
    UP primary = 0;
    UP overrideActor = 0;
    (void)Read(world + kWorldPrimaryControlledOffset, &primary);
    (void)Read(world + kWorldOverrideControlledOffset, &overrideActor);
    if (LikelyPointer(overrideActor)) {
        return overrideActor;
    }
    return LikelyPointer(primary) ? primary : 0;
}

bool IsPlayerActor(const UP actor) noexcept {
    if (!LikelyPointer(actor)) {
        return false;
    }
    UP vtable = 0;
    return Read(actor, &vtable) && vtable == gBase + kPlayerVtableRva;
}

struct BeastEffectState final {
    bool relic = false;
    bool prelude = false;
    bool active = false;
};

BeastEffectState ReadBeastEffects(const UP actor) noexcept {
    BeastEffectState state{};
    if (!IsPlayerActor(actor)) {
        return state;
    }
    UP effects = 0;
    UP node = 0;
    if (!Read(actor + 0x190, &effects) || !LikelyPointer(effects) || !Read(effects + 8, &node)) {
        return state;
    }
    for (unsigned index = 0; node != 0 && index < 4096; ++index) {
        if (!LikelyPointer(node)) {
            return state;
        }
        int id = -1;
        U32 flags = ~0U;
        UP next = 0;
        if (!Read(node + 8, &id) || !Read(node + 0x68, &flags) || !Read(node + 0x38, &next)) {
            return state;
        }
        if ((flags & 0x800C0003U) == 0) {
            if (id == kRelicEffect) {
                state.relic = true;
            } else if (id == kBeastPreludeEffect) {
                state.prelude = true;
            } else if (id == kBeastActiveEffect) {
                state.active = true;
            }
            if (state.relic && (state.prelude || state.active)) {
                return state;
            }
        }
        if (next == node) {
            return state;
        }
        node = next;
    }
    return state;
}

void MergeState(BeastEffectState& target, const BeastEffectState& source) noexcept {
    target.relic = target.relic || source.relic;
    target.prelude = target.prelude || source.prelude;
    target.active = target.active || source.active;
}

bool __fastcall HookIsExecutor(void* pointer) noexcept {
    const bool original = gOriginalIsExecutor != nullptr ? gOriginalIsExecutor(pointer) : false;
    if (pointer == nullptr || original) {
        return original;
    }

    const UP actor = reinterpret_cast<UP>(pointer);
    const UP primary = PrimaryActor();
    const UP active = ActiveActor();
    const bool localActor = actor == primary || actor == active;
    if (!localActor) {
        return original;
    }

    BeastEffectState gate = ReadBeastEffects(actor);
    if (active != 0 && active != actor) {
        MergeState(gate, ReadBeastEffects(active));
    }
    if (primary != 0 && primary != actor && primary != active) {
        MergeState(gate, ReadBeastEffects(primary));
    }

    if (!DemonBeastShouldBorrowExecutorContext(original, true, gate.relic, gate.prelude, gate.active)) {
        return original;
    }

    bool expected = false;
    if (gBorrowObserved.compare_exchange_strong(expected, true, std::memory_order_relaxed)) {
        char detail[256]{};
        sprintf_s(
            detail,
            "BORROW_ACTIVE|actor=0x%016llX|relic=%u|prelude=%u|active=%u|real_hero_unchanged=1\r\n",
            static_cast<unsigned long long>(actor),
            gate.relic ? 1U : 0U,
            gate.prelude ? 1U : 0U,
            gate.active ? 1U : 0U);
        Trace(detail);
    }
    return true;
}

bool ValidateImage() noexcept {
    if (gBase == 0) {
        return false;
    }
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(gBase);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
            return false;
        }
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(gBase + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE ||
            nt->FileHeader.TimeDateStamp != kExpectedTimeDateStamp ||
            nt->OptionalHeader.SizeOfImage != kExpectedSizeOfImage) {
            return false;
        }
        if (memcmp(
                reinterpret_cast<const void*>(gBase + kPlayerIsExecutorFunctionRva),
                kExpectedIsExecutorFunctionBytes,
                sizeof(kExpectedIsExecutorFunctionBytes)) != 0) {
            return false;
        }
        UP slot = 0;
        if (!Read(gBase + kPlayerIsExecutorVtableSlotRva, &slot) ||
            slot != gBase + kPlayerIsExecutorFunctionRva) {
            return false;
        }
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

DWORD WINAPI Install(void*) noexcept {
    gBase = reinterpret_cast<UP>(GetModuleHandleW(nullptr));
    if (!ValidateImage()) {
        Trace("ABI_MISMATCH|hook_disabled\r\n");
        return 1;
    }
    if (MH_Initialize() != MH_OK) {
        Trace("MINHOOK_INIT_FAILED|hook_disabled\r\n");
        return 2;
    }
    const MH_STATUS create = MH_CreateHook(
        reinterpret_cast<void*>(gBase + kPlayerIsExecutorFunctionRva),
        reinterpret_cast<void*>(&HookIsExecutor),
        reinterpret_cast<void**>(&gOriginalIsExecutor));
    if (create != MH_OK) {
        MH_Uninitialize();
        Trace("CREATE_HOOK_FAILED|hook_disabled\r\n");
        return 3;
    }
    if (MH_EnableHook(reinterpret_cast<void*>(gBase + kPlayerIsExecutorFunctionRva)) != MH_OK) {
        (void)MH_RemoveHook(reinterpret_cast<void*>(gBase + kPlayerIsExecutorFunctionRva));
        MH_Uninitialize();
        Trace("ENABLE_HOOK_FAILED|hook_disabled\r\n");
        return 4;
    }
    Trace("READY|game=1.3.3.0|hook=isExecutor|rva=0x0066D800|vslot=0x148|gate=local_relic8680000_and_707125_or_707115|hero_id_write=0|persistent_write=0|hook_count=1\r\n");
    return 0;
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(instance);
        HANDLE thread = CreateThread(nullptr, 0, Install, nullptr, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        }
    }
    return TRUE;
}
