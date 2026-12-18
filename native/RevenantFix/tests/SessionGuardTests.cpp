#include "session_guards.hpp"
#include <malloc.h>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace nr_session_guards;
namespace {
unsigned checks = 0;
void Check(bool pass, const char* name) {
  ++checks;
  if (!pass) {std::fprintf(stderr, "FAIL %s\n", name); std::exit(2);}
}
constexpr std::uint8_t kCheck[] = {
  0xe8,0x3a,0x3b,0xee,0xff, 0x83,0xf8,0x03, 0x0f,0x85,0xfa,0x00,0x00,0x00};
constexpr std::uint8_t kSoloDuo[] = {
  0xff,0xc8, 0x83,0xf8,0x01, 0x0f,0x87,0xe3,0x03,0x00,0x00};

struct FakeResCap {void* vtable; std::uint8_t pad[0x78]; void* data; std::uint8_t tail[0x20];};
static_assert(offsetof(FakeResCap, data) == kParamDataOffset, "ParamResCap data offset");
void* g_seen_data = reinterpret_cast<void*>(1);
unsigned g_seen_flags = 0;
void* __fastcall FakeDtor(void* self, unsigned flags) {
  g_seen_data = static_cast<FakeResCap*>(self)->data; g_seen_flags = flags; return self;
}
int g_observed = 0;
void Observer(const void*, const void*, std::uint64_t) {++g_observed;}

// The game's branch decision for a team record count, before and after.
bool BuildsList(std::uint8_t opcode, unsigned count) {
  const bool to_solo_duo = opcode == 0x85 ? count != 3 : count < 3;
  if (!to_solo_duo) return true;              // trio list
  return count - 1u <= 1u;                    // dec eax; cmp eax,1; ja skip
}
}

int main() {
  // Sortie branch: exact bytes patched once, idempotent, conflicts refused.
  auto* code = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  Check(code != nullptr, "code_alloc");
  std::memcpy(code, kCheck, sizeof(kCheck));
  std::memcpy(code + 0x108, kSoloDuo, sizeof(kSoloDuo));
  DWORD old = 0; Check(VirtualProtect(code, 4096, PAGE_EXECUTE_READ, &old) != FALSE, "code_rx");
  Check(PatchSortieBranch(code, code + 0x108), "sortie_patch_applies");
  Check(code[9] == 0x82 && std::memcmp(code, kCheck, 9) == 0 && std::memcmp(code + 10, kCheck + 10, 4) == 0,
      "sortie_only_opcode_changes");
  MEMORY_BASIC_INFORMATION info{}; VirtualQuery(code, &info, sizeof(info));
  Check(info.Protect == PAGE_EXECUTE_READ, "sortie_protection_restored");
  Check(PatchSortieBranch(code, code + 0x108), "sortie_patch_idempotent");
  for (unsigned count = 0; count <= 6; ++count) {
    if (count < 3) Check(BuildsList(0x85, count) == BuildsList(0x82, count), "sortie_counts_0_2_unchanged");
    else Check(BuildsList(0x82, count), "sortie_counts_3plus_build_list");
  }
  Check(!BuildsList(0x85, 4) && !BuildsList(0x85, 6), "sortie_original_4plus_left_empty");
  auto* other = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  std::memcpy(other, kCheck, sizeof(kCheck)); std::memcpy(other + 0x108, kSoloDuo, sizeof(kSoloDuo));
  other[0] = 0xe9;  // somebody else's jump
  Check(!PatchSortieBranch(other, other + 0x108) && other[9] == 0x85, "sortie_conflict_refused_unchanged");
  other[0] = 0xe8; other[0x10a] = 0x90;
  Check(!PatchSortieBranch(other, other + 0x108) && other[9] == 0x85, "sortie_target_mismatch_refused");

  // Foreign buffer classification.
  constexpr SIZE_T kObserved = 11476864;  // nrallinone synthetic LotResultSmallBaseAndSpot
  void* rust_like = HeapAlloc(GetProcessHeap(), 0, kObserved);
  Check(rust_like != nullptr && IsForeignHeapLargeBlock(rust_like), "process_heap_large_block_detected");
  auto* aligned = static_cast<std::uint8_t*>(_aligned_malloc(kObserved, 16));
  Check(aligned != nullptr && !IsForeignHeapLargeBlock(aligned + 0x10), "game_aligned_large_block_kept");
  auto* aligned64 = static_cast<std::uint8_t*>(_aligned_malloc(kObserved, 64));
  Check(!IsForeignHeapLargeBlock(aligned64 + 0x10), "game_aligned64_large_block_kept");
  auto* small = static_cast<std::uint8_t*>(_aligned_malloc(0x200, 16));
  Check(!IsForeignHeapLargeBlock(small + 0x10), "game_aligned_small_kept");
  void* small_heap = HeapAlloc(GetProcessHeap(), 0, 0x200);
  Check(!IsForeignHeapLargeBlock(small_heap), "small_heap_block_not_matched");
  Check(!IsForeignHeapLargeBlock(nullptr) && !IsForeignHeapLargeBlock(reinterpret_cast<void*>(0x1001)),
      "null_and_misaligned_ignored");
  auto* region = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x10000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  std::uint64_t plausible = reinterpret_cast<std::uint64_t>(region) + 0x20;
  std::memcpy(region + 0x28, &plausible, 8);
  Check(!IsForeignHeapLargeBlock(region + 0x40), "plausible_aligned_owner_kept");
  std::uint64_t reserve = 0xb01000;
  std::memcpy(region + 0x28, &reserve, 8);
  Check(IsForeignHeapLargeBlock(region + 0x40), "observed_reserve_size_detected");
  Check(!IsForeignHeapLargeBlock(&reserve), "stack_ignored");

  // Destructor path through a patched vtable slot.
  SetParamDetachObserver(&Observer);
  auto* vtable = static_cast<void**>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  vtable[0] = nullptr; vtable[1] = reinterpret_cast<void*>(&FakeDtor);
  Check(VirtualProtect(vtable, 4096, PAGE_READONLY, &old) != FALSE, "vtable_readonly");
  Check(!PatchParamVtableFixture(&vtable[1], reinterpret_cast<void*>(0x1234)), "vtable_conflict_refused");
  Check(vtable[1] == reinterpret_cast<void*>(&FakeDtor), "vtable_conflict_unchanged");
  Check(PatchParamVtableFixture(&vtable[1], reinterpret_cast<void*>(&FakeDtor)), "vtable_patched");
  VirtualQuery(vtable, &info, sizeof(info));
  Check(info.Protect == PAGE_READONLY, "vtable_protection_restored");
  using Dtor = void* (__fastcall*)(void*, unsigned);
  FakeResCap foreign{}; foreign.vtable = vtable; foreign.data = rust_like;
  Check(reinterpret_cast<Dtor>(vtable[1])(&foreign, 1) == &foreign, "detour_returns_original_result");
  Check(g_seen_data == nullptr && g_seen_flags == 1 && foreign.data == nullptr, "foreign_buffer_not_freed_by_game");
  Check(DetachedParamBuffers() == 1 && g_observed == 1, "detach_counted_and_observed");
  FakeResCap legit{}; legit.vtable = vtable; legit.data = aligned + 0x10;
  reinterpret_cast<Dtor>(vtable[1])(&legit, 1);
  Check(g_seen_data == aligned + 0x10 && legit.data == aligned + 0x10, "legit_buffer_reaches_game_free");
  FakeResCap empty{}; empty.vtable = vtable;
  reinterpret_cast<Dtor>(vtable[1])(&empty, 0);
  Check(g_seen_data == nullptr && DetachedParamBuffers() == 1, "empty_rescap_untouched");
  Check(HeapFree(GetProcessHeap(), 0, rust_like) != FALSE, "owner_can_still_free_its_buffer");
  std::printf("SESSION_GUARD_PASS checks=%u gameplay=NOT_TESTED\n", checks);
}
