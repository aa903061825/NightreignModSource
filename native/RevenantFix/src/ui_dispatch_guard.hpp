#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
namespace nr_ui_dispatch {
constexpr std::uintptr_t kSiteRva = 0x7b8e49;
constexpr std::uintptr_t kCallRva = 0xec9cbf;
constexpr std::uintptr_t kContinueRva = 0xec9cc5;
constexpr std::size_t kThunkSize = 43;
bool Install(std::uintptr_t game_base);
const char* Status();
void BuildThunk(std::uint8_t* bytes, std::uintptr_t call, std::uintptr_t continuation);
#ifdef ELDENNR_UI_GUARD_TESTING
void* InstallFixture(void* site, std::uintptr_t call, std::uintptr_t continuation);
bool UnwindFixture(void* thunk);
#endif
}
