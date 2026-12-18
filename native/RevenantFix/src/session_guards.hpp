#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
namespace nr_session_guards {
// MatchingDialog sortie-count rebuild: `call 0x8deb90; cmp eax,3; jne 0x9fb159`.
// Counts 1-2 rebuild the solo/duo list, 3 the trio list; a 4-6 player team
// rebuilt nothing and the first grayout flip read element[0] of an empty
// option array (nightreign.exe+0x9FAC07).
constexpr std::uintptr_t kSortieCheckRva = 0x9fb051;
constexpr std::uintptr_t kSortieSoloDuoRva = 0x9fb159;
constexpr std::size_t kSortieBranchOpcode = 9;  // 0f [85] fa 00 00 00
// ParamResCap deleting destructor; frees ([this+0x80] - 0x10) through the
// game allocator, whose CRT fallback reads the original block at data-0x18.
constexpr std::uintptr_t kParamResCapDtorRva = 0x12ff60;
constexpr std::uintptr_t kParamResCapVtableSlotRva = 0x32ec918;
constexpr std::size_t kParamDataOffset = 0x80;

bool InstallSortieOptionGuard(std::uintptr_t game_base);
bool InstallParamTeardownGuard(std::uintptr_t game_base);
const char* SortieStatus();
const char* ParamTeardownStatus();
long DetachedParamBuffers();
using ParamDetachObserver = void (*)(const void* rescap, const void* data,
    std::uint64_t would_free);
void SetParamDetachObserver(ParamDetachObserver observer);

// Shared with the fixtures.
bool PatchSortieBranch(std::uint8_t* check_site, const std::uint8_t* solo_duo_site);
bool IsForeignHeapLargeBlock(const void* data);
bool DetachForeignParamData(void* rescap);
#ifdef ELDENNR_SESSION_GUARD_TESTING
bool PatchParamVtableFixture(void** slot, void* expected_original);
#endif
}
