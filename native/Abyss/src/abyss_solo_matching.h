#pragma once
// Seamless co-op: the expedition matchmaking mode starts as 单人 when the game is entered (
//Alone on 多人
// the departure waits for teammates; players took that for 卡在圆桌.
//
// Native facts (exe 9545e873):
//  - The saved mode is byte +0x104F of the save block [[1403C078D0]+0xA8] (getter 1FE4D0):
//    0 = 多人, 1 = 双人, 2 = 单人 (quick match B67CE8 turns it into 3 / 2 / 1 players).
//  - The expedition menu copies the saved block into its request when it is built (9F1D9A) and
//    writes it back when the player changes it (9F9925). The list departs with that request.
//  - The party settings reread the block every frame; with a party (+0xA8) a saved 单人 becomes
//   多人 and is saved (8E0045). That is the, so 单人 is safe to write while a
//    room may still be forming, and a teammate takes the owner's mode anyway.
// Once per process, at the first Roundtable world generation (game thread; the save is loaded and
// no expedition menu exists yet). Only with Seamless: without it 多人 is real public matchmaking.
#include "abyss_native_entry.h"
#include <array>
#include <cstdint>
#include <cstring>

namespace abyss_solo_matching {
using Address = std::uintptr_t;
inline constexpr std::uint32_t RootRva = 0x3C078D0, BlockOffset = 0xA8, ModeOffset = 0x104F;
inline constexpr std::uint8_t Solo = 2, LastMode = 2;
struct Signature { std::uint32_t rva; std::uint8_t size; std::array<unsigned char, 20> bytes; };
// Exact bytes of the SHA-pinned exe; only the getter's own RIP operand (= RootRva) is relative.
inline constexpr Signature Signatures[] = {
    // getter: mov rax,[rip→3C078D0]; mov rax,[rax+0A8h]; ret
    {0x1FE4D0, 15, {0x48,0x8b,0x05,0xf9,0x93,0xa0,0x03,0x48,0x8b,0x80,0xa8,0x00,0x00,0x00,0xc3}},
    // menu build: lea rdx,[rax+1030h]; mov rcx,[r14+3E08h] (saved block → request)
    {0x9F1D9A, 14, {0x48,0x8d,0x90,0x30,0x10,0x00,0x00,0x49,0x8b,0x8e,0x08,0x3e,0x00,0x00}},
    // menu save: movzx edx,byte [r8+49h]; mov [rax+104Fh],dl
    {0x9F9925, 11, {0x41,0x0f,0xb6,0x50,0x49,0x88,0x90,0x4f,0x10,0x00,0x00}},
    // party: cmp byte [rsi+0A8h],0; je; cmp byte [rsi+61h],2; jne; mov byte [rsi+61h],0
    {0x8E0045, 19, {0x80,0xbe,0xa8,0x00,0x00,0x00,0x00,0x74,0x57,0x80,0x7e,0x61,0x02,0x75,0x51,0xc6,0x46,0x61,0x00}},
    // quick match: movzx ecx,byte [rdx+49h]; cmp cl,2
    {0xB67CE8, 7, {0x0f,0xb6,0x4a,0x49,0x80,0xf9,0x02}},
};

inline bool Guard(Address base) {
    // Runtime::Install checked the menu before replacing its getter (0x8DD300).
    // Enabled publishes that result for this image only. Keep checking all five
    // matchmaking sites at the time we touch the saved option.
    const auto& entry = abyss_entry::runtime;
    if (!base) return false;
    const bool verifiedByEntry = entry.Enabled() && entry.image == base;
    if (!verifiedByEntry && !abyss_menu::GuardGame(base)) return false;
    for (const auto& sig : Signatures) {
        std::array<unsigned char, 20> actual{};
        if (!sig.size || sig.size > actual.size() ||
            !abyss_menu::ReadProcess(nullptr, base + sig.rva, actual.data(), sig.size) ||
            std::memcmp(actual.data(), sig.bytes.data(), sig.size)) return false;
    }
    return true;
}

enum class Result { Unsupported, Unreadable, Already, Set, WriteFailed };
inline const char* Name(Result r) {
    switch (r) {
    case Result::Unsupported: return "unsupported";
    case Result::Unreadable: return "unreadable";
    case Result::Already: return "already_solo";
    case Result::Set: return "set_solo";
    default: return "write_failed";
    }
}
// was: the saved mode before (-1 unreadable).
inline Result Apply(Address base, int& was) {
    was = -1;
    if (!Guard(base)) return Result::Unsupported;
    Address root = 0, block = 0; std::uint8_t mode = 0xFF;
    if (!abyss_menu::ReadProcess(nullptr, base + RootRva, &root, sizeof root) || !root ||
        !abyss_menu::ReadProcess(nullptr, root + BlockOffset, &block, sizeof block) || !block ||
        !abyss_menu::ReadProcess(nullptr, block + ModeOffset, &mode, sizeof mode)) return Result::Unreadable;
    was = mode;
    if (mode == Solo) return Result::Already;
    if (mode > LastMode) return Result::Unreadable;
    SIZE_T done = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(block + ModeOffset), &Solo, 1, &done) && done == 1
        ? Result::Set : Result::WriteFailed;
}
}
