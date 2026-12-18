#include "session_guards.hpp"
#include <cstring>
#include <cwchar>

namespace nr_session_guards {
namespace {
constexpr std::uint8_t kSortieCheck[] = {
  0xe8,0x3a,0x3b,0xee,0xff, 0x83,0xf8,0x03, 0x0f,0x85,0xfa,0x00,0x00,0x00};
constexpr std::uint8_t kSortieSoloDuo[] = {
  0xff,0xc8, 0x83,0xf8,0x01, 0x0f,0x87,0xe3,0x03,0x00,0x00};
constexpr std::uint8_t kJneRel32 = 0x85;
constexpr std::uint8_t kJbRel32 = 0x82;
// 0x12ff60..0x12ffb5: vtable store, [this+0xa0] free, [this+0x80]-0x10 free.
// RIP-relative and rel32 only, so the loaded bytes equal the file bytes.
constexpr std::uint8_t kParamResCapDtor[] = {
  0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x8b,0xfa,0x48,0x8b,0xd9,
  0x48,0x8d,0x05,0x9a,0xc9,0x1b,0x03,0x48,0x89,0x01,0x48,0x8b,0x89,0xa0,0x00,
  0x00,0x00,0x48,0x85,0xc9,0x74,0x10,0xe8,0x06,0xe8,0x01,0x02,0x48,0xc7,0x83,
  0xa0,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x48,0x8b,0x8b,0x80,0x00,0x00,0x00,
  0x48,0x85,0xc9,0x74,0x14,0x48,0x83,0xc1,0xf0,0xe8,0xe6,0xe7,0x01,0x02,0x48,
  0xc7,0x83,0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
// NT heap: a VirtualAlloc-backed large block starts on a (randomized) page and
// returns page + 0x40 (HEAP_VIRTUAL_ALLOC_ENTRY, ReserveSize at +0x28).
constexpr std::uintptr_t kLargeBlockUserOffset = 0x40;
constexpr std::uintptr_t kMaxAlignedPadding = 0x1000;

using DeletingDtor = void* (__fastcall*)(void* self, unsigned flags);
DeletingDtor g_param_dtor_original = nullptr;
volatile LONG g_detached = 0;
volatile LONG g_sortie_installed = 0;
volatile LONG g_param_installed = 0;
ParamDetachObserver g_observer = nullptr;
const char* g_sortie_status = "not_installed";
const char* g_param_status = "not_installed";

bool IsExactGame(std::uintptr_t game_base, const char** status) {
  if (!game_base || game_base != reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))) {
    *status = "refused_process"; return false;
  }
  wchar_t path[MAX_PATH]{};
  if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) {*status = "refused_process"; return false;}
  const auto* leaf = wcsrchr(path, L'\\'); leaf = leaf ? leaf + 1 : path;
  if (_wcsicmp(leaf, L"nightreign.exe") != 0) {*status = "refused_process"; return false;}
  __try {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game_base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(game_base + dos->e_lfanew);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->FileHeader.TimeDateStamp != 0x69e0dc2a ||
        nt->OptionalHeader.SizeOfImage != 0x7c5d600) {
      *status = "refused_image"; return false;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {*status = "refused_unreadable_image"; return false;}
  return true;
}

void* __fastcall ParamResCapDeletingDtorDetour(void* self, unsigned flags) {
  DetachForeignParamData(self);
  return g_param_dtor_original(self, flags);
}

bool ReplaceVtableSlot(void** slot, void* expected, void* replacement) {
  DWORD old_protection = 0;
  if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old_protection)) return false;
  // Aligned pointer-sized exchange: a concurrent virtual call sees old or new.
  const bool swapped = InterlockedCompareExchangePointer(slot, replacement, expected) == expected;
  DWORD ignored = 0;
  VirtualProtect(slot, sizeof(void*), old_protection, &ignored);
  return swapped;
}
}

bool PatchSortieBranch(std::uint8_t* check, const std::uint8_t* solo_duo) {
  __try {
    if (std::memcmp(solo_duo, kSortieSoloDuo, sizeof(kSortieSoloDuo)) != 0) return false;
    if (std::memcmp(check, kSortieCheck, kSortieBranchOpcode) != 0 ||
        std::memcmp(check + kSortieBranchOpcode + 1, kSortieCheck + kSortieBranchOpcode + 1,
            sizeof(kSortieCheck) - kSortieBranchOpcode - 1) != 0) return false;
    if (check[kSortieBranchOpcode] == kJbRel32) return true;
    if (check[kSortieBranchOpcode] != kJneRel32) return false;
  } __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
  // jne -> jb, same rel32 target: counts 0-2 keep their original path and
  // counts >= 3 build the trio list instead of leaving the array empty.
  // One opcode byte, so concurrent execution sees either complete form.
  std::uint8_t* opcode = check + kSortieBranchOpcode;
  DWORD old_protection = 0;
  if (!VirtualProtect(opcode, 1, PAGE_EXECUTE_READWRITE, &old_protection)) return false;
  *reinterpret_cast<volatile std::uint8_t*>(opcode) = kJbRel32;
  DWORD ignored = 0;
  VirtualProtect(opcode, 1, old_protection, &ignored);
  FlushInstructionCache(GetCurrentProcess(), opcode, 1);
  return *opcode == kJbRel32;
}

bool IsForeignHeapLargeBlock(const void* data) {
  const auto address = reinterpret_cast<std::uintptr_t>(data);
  if (!address || (address & 0xf) != 0) return false;
  MEMORY_BASIC_INFORMATION info{};
  if ((address & 0xfff) != kLargeBlockUserOffset) return false;
  if (VirtualQuery(data, &info, sizeof(info)) != sizeof(info) ||
      info.State != MEM_COMMIT || info.Type != MEM_PRIVATE) return false;
  // What the game's _aligned_free would hand to free(): only intervene when
  // that is not a plausible owning block (the observed 0xb01000 ReserveSize).
  std::uint64_t original = 0;
  __try {
    original = *reinterpret_cast<const std::uint64_t*>(((address - 0x10) & ~std::uintptr_t{7}) - 8);
  } __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
  const std::uintptr_t aligned_block = address - 0x10;
  return original > aligned_block || aligned_block - original > kMaxAlignedPadding;
}

bool DetachForeignParamData(void* rescap) {
  if (!rescap) return false;
  void* volatile* field = reinterpret_cast<void* volatile*>(
      static_cast<std::uint8_t*>(rescap) + kParamDataOffset);
  void* data = nullptr;
  __try {data = *field;} __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
  if (!IsForeignHeapLargeBlock(data)) return false;
  const std::uint64_t would_free = *reinterpret_cast<const std::uint64_t*>(
      reinterpret_cast<std::uintptr_t>(data) - 0x18);
  // The buffer stays owned by the module that installed it; the game skips
  // its null data free. Only reached when the regulation is torn down.
  __try {*field = nullptr;} __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
  InterlockedIncrement(&g_detached);
  if (auto observer = g_observer) observer(rescap, data, would_free);
  return true;
}

bool InstallSortieOptionGuard(std::uintptr_t game_base) {
  if (InterlockedCompareExchange(&g_sortie_installed, 0, 0) != 0) return true;
  if (!IsExactGame(game_base, &g_sortie_status)) return false;
  if (!PatchSortieBranch(reinterpret_cast<std::uint8_t*>(game_base + kSortieCheckRva),
          reinterpret_cast<const std::uint8_t*>(game_base + kSortieSoloDuoRva))) {
    g_sortie_status = "refused_code_mismatch_or_conflict"; return false;
  }
  g_sortie_status = "enabled_sortie_trio_list_for_4plus_v1";
  InterlockedExchange(&g_sortie_installed, 1);
  return true;
}

bool InstallParamTeardownGuard(std::uintptr_t game_base) {
  if (InterlockedCompareExchange(&g_param_installed, 0, 0) != 0) return true;
  if (!IsExactGame(game_base, &g_param_status)) return false;
  void* const dtor = reinterpret_cast<void*>(game_base + kParamResCapDtorRva);
  void** const slot = reinterpret_cast<void**>(game_base + kParamResCapVtableSlotRva);
  __try {
    if (std::memcmp(dtor, kParamResCapDtor, sizeof(kParamResCapDtor)) != 0 || *slot != dtor) {
      g_param_status = "refused_code_mismatch_or_conflict"; return false;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {g_param_status = "refused_unreadable_image"; return false;}
  g_param_dtor_original = reinterpret_cast<DeletingDtor>(dtor);
  if (!ReplaceVtableSlot(slot, dtor, reinterpret_cast<void*>(&ParamResCapDeletingDtorDetour))) {
    g_param_status = "refused_vtable_write"; return false;
  }
  // Process-lifetime ownership; never restored while the game can call it.
  g_param_status = "enabled_foreign_param_buffer_teardown_v1";
  InterlockedExchange(&g_param_installed, 1);
  return true;
}

const char* SortieStatus() {return g_sortie_status;}
const char* ParamTeardownStatus() {return g_param_status;}
long DetachedParamBuffers() {return InterlockedCompareExchange(&g_detached, 0, 0);}
void SetParamDetachObserver(ParamDetachObserver observer) {g_observer = observer;}

#ifdef ELDENNR_SESSION_GUARD_TESTING
bool PatchParamVtableFixture(void** slot, void* expected_original) {
  g_param_dtor_original = reinterpret_cast<DeletingDtor>(expected_original);
  return ReplaceVtableSlot(slot, expected_original,
      reinterpret_cast<void*>(&ParamResCapDeletingDtorDetour));
}
#endif
}

extern "C" __declspec(dllexport) unsigned RevenantFixSessionGuardsContractV1() {
  return (std::strcmp(nr_session_guards::SortieStatus(), "enabled_sortie_trio_list_for_4plus_v1") == 0 ? 1u : 0u) |
      (std::strcmp(nr_session_guards::ParamTeardownStatus(), "enabled_foreign_param_buffer_teardown_v1") == 0 ? 2u : 0u);
}
