#pragma once
// Native world generation entry (world setup 6B06F0, the caller of the red-skin quota consumer
// 6B7A00 at 6B0A6F). Every PC generates the expedition world on its own game and draws its red-skin
// enemies from its own ChaosMatchingMutationCategoryParam at that moment. A player who reconnects
// into a running 永夜 expedition generates that world before its room poll re-arms the run
// (third LAN test: the rejoiner's parameters arrived about 4 s after its world was
// generated, so it rolled vanilla red-skin counts while the owner saw 永夜's). This hook gives the
// runtime one synchronous call right before the native setup reads the encounter tables.
// It never changes arguments, results or control flow; the original always runs.
#include "abyss_native_menu.h"
#include "MinHook.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace abyss_world_generation {
using Address = std::uintptr_t;
using LogFn = void (*)(const char*, ...);
// map: the world's packed map id (0x0A000000 = Roundtable Hold); 0 when unreadable.
using Prepare = void (*)(std::uint32_t map);

inline constexpr std::uint32_t SetupRva = 0x6B06F0;
inline constexpr std::uint32_t RoundtableMap = 0x0A000000;
struct Signature { std::uint32_t rva; std::uint8_t size; std::array<unsigned char, 16> bytes; };
// Exact bytes of the SHA-pinned exe (9545e873…); no relative operand inside the copied prologue.
inline constexpr Signature Signatures[] = {
    // mov [rsp+10h],rbx; mov [rsp+18h],rsi; mov [rsp+20h],rdi; push rbp
    {SetupRva, 16, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x55}},
    // cmp dword [r12],0A000000h — rdx (kept in r12) points at the map id
    {0x6B0764, 8, {0x41,0x81,0x3c,0x24,0x00,0x00,0x00,0x0a}},
    // call 6B7A00 — the red-skin quota consumer is reached from this setup
    {0x6B0A6F, 5, {0xe8,0x8c,0x6f,0x00,0x00}},
    // consumer: call 1FE740 (native mode getter); cmp al,2
    {0x6B7A43, 7, {0xe8,0xf8,0x6c,0xb4,0xff,0x3c,0x02}},
};

// Returns its first argument (an out record the setup fills); the detour passes rax through.
using Original = Address(__fastcall*)(Address, Address, Address, Address);
inline std::atomic<Original> original{nullptr};
inline std::atomic<Prepare> prepare{nullptr};
inline std::atomic<bool> installed{false};
inline std::atomic<std::uint32_t> faults{0};

inline std::uint32_t ReadMap(Address at) noexcept {
    std::uint32_t map = 0;
    return at && abyss_menu::ReadProcess(nullptr, at, &map, sizeof map) ? map : 0;
}
// No C++ objects here: a fault in the runtime's check must not unwind through the game's frame.
inline bool SafePrepare(Prepare call, std::uint32_t map) noexcept {
    __try { call(map); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline Address __fastcall Detour(Address rcx, Address rdx, Address r8, Address r9) {
    if (const auto call = prepare.load(std::memory_order_acquire)) {
        if (!SafePrepare(call, ReadMap(rdx))) {
            // One fault retires the check for this process; the game keeps its own path.
            prepare.store(nullptr, std::memory_order_release);
            faults.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return original.load(std::memory_order_acquire)(rcx, rdx, r8, r9);
}

inline bool Guard(Address base) {
    if (!base || !abyss_menu::GuardGame(base)) return false;
    for (const auto& sig : Signatures) {
        std::array<unsigned char, 16> actual{};
        if (!sig.size || sig.size > actual.size() ||
            !abyss_menu::ReadProcess(nullptr, base + sig.rva, actual.data(), sig.size) ||
            std::memcmp(actual.data(), sig.bytes.data(), sig.size)) return false;
    }
    return true;
}

inline bool Install(Address base, Prepare call, LogFn log) {
    if (installed.load(std::memory_order_acquire)) return true;
    if (!Guard(base)) {
        if (log) log("ABYSS_WORLD_GENERATION_INSTALL|ready=0|reason=game_or_signature_mismatch|setup_rva=%08X|native_path_untouched=1", SetupRva);
        return false;
    }
    prepare.store(call, std::memory_order_release);
    void* target = reinterpret_cast<void*>(base + SetupRva);
    void* trampoline = nullptr;
    const MH_STATUS create = MH_CreateHook(target, reinterpret_cast<void*>(&Detour), &trampoline);
    if (create != MH_OK || !trampoline) {
        if (log) log("ABYSS_WORLD_GENERATION_INSTALL|ready=0|reason=hook_create|status=%d", int(create));
        return false;
    }
    original.store(reinterpret_cast<Original>(trampoline), std::memory_order_release);
    const MH_STATUS enable = MH_EnableHook(target);
    if (enable != MH_OK) {
        MH_RemoveHook(target);
        if (log) log("ABYSS_WORLD_GENERATION_INSTALL|ready=0|reason=hook_enable|status=%d", int(enable));
        return false;
    }
    // Process lifetime: a game thread may still be inside the trampoline at shutdown.
    installed.store(true, std::memory_order_release);
    if (log) log("ABYSS_WORLD_GENERATION_INSTALL|ready=1|setup_rva=%08X|consumer_call=006B0A6F|mode_gate=006B7A48|observe_then_original=1", SetupRva);
    return true;
}
}
