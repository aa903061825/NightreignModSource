#include "core.hpp"

namespace revenantfix::internal {

// Teammate pages (CS::MultiPlayerStatusDialog / MultiPlayerEquipViewParts,
// PlayerStatusViewItem) ask CSMenuManImp (DAT_143c149d8) for a per-player
// CS::PlayerStatusCalculator by player number (PGD+8). FUN_1407b55c0 returns
// entry[n-1] while n-1 < count (+0x38), otherwise the single default
// calculator at +0x10. The constructor FUN_1407b3d10 builds three entries, so
// under Seamless six-player numbers 4..6 all share the default.
// MenuMan's update FUN_1407b5c50 clears every calculator's loaded flags
// (+0x140) once per frame, and FUN_140830300 reloads a calculator only when
// the requested flags are missing. So within a frame the first of players
// 4..6 to load the default wins and the others show its equipment.
// Numbers 4..6 get a calculator of their own here; 1..3 stay native.

namespace {

constexpr uintptr_t kMenuStatusCalcGetRva = 0x7b55c0;       // FUN_1407b55c0(menuMan, playerNo)
constexpr uintptr_t kMenuLocalStatusCalcGetRva = 0x7b5560;  // FUN_1407b5560(menuMan), local player
constexpr uintptr_t kMenuManUpdateRva = 0x7b5c50;           // FUN_1407b5c50, per-frame flag reset
constexpr uintptr_t kPlayerStatusCalculatorCtorRva = 0x82f210;  // FUN_14082f210, as MenuMan builds its own
constexpr size_t kPlayerStatusCalculatorSize = 0x148;       // MenuMan allocates 0x148 per calculator
constexpr size_t kMenuManDefaultCalcOffset = 0x10;
constexpr size_t kMenuManCalcCountOffset = 0x38;
constexpr size_t kCalcLoadedFlagsOffset = 0x140;
constexpr size_t kWorldChrManLocalPlayerOffset = 0x174e8;
constexpr size_t kPlayerInsGameDataOffset = 0x5a0;
constexpr size_t kPlayerGameDataPlayerNoOffset = 0x8;
constexpr int32_t kMaxPartyPlayers = 6;

// Slots 167..175 (g_hooks grew from 167 to 176 for these).
constexpr size_t kUpdateHookSlot = 167;
constexpr size_t kFirstCallHookSlot = 168;

using CalcCtorFn = void*(__fastcall*)(void*);
using MenuStatusCalcGetFn = void*(__fastcall*)(void*, int32_t);
using MenuLocalStatusCalcGetFn = void*(__fastcall*)(void*);
using MenuManUpdateFn = void(__fastcall*)(void*, void*);

void* volatile g_menu_status_calcs[kMaxPartyPlayers]{};
volatile LONG g_menu_status_calc_failed[kMaxPartyPlayers]{};
CalcCtorFn g_menu_status_calc_ctor_override = nullptr;
MenuManUpdateFn g_menu_man_update = nullptr;

bool ConstructCalc(CalcCtorFn ctor, void* memory) {
  __try {
    return ctor(memory) == memory;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

void* CreateCalc() {
  const CalcCtorFn ctor = g_menu_status_calc_ctor_override != nullptr
      ? g_menu_status_calc_ctor_override
      : (g_game_base != 0
            ? reinterpret_cast<CalcCtorFn>(g_game_base + kPlayerStatusCalculatorCtorRva)
            : nullptr);
  if (ctor == nullptr) return nullptr;
  // Process heap, never freed: the game may hold a pointer for the rest of
  // the frame, and MenuMan's own calculators live as long as the process.
  void* memory = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, kPlayerStatusCalculatorSize);
  if (memory == nullptr) return nullptr;
  if (!ConstructCalc(ctor, memory)) {
    HeapFree(GetProcessHeap(), 0, memory);
    return nullptr;
  }
  return memory;
}

bool WriteCalcFlags(void* calc, uint32_t value) {
  __try {
    *reinterpret_cast<volatile uint32_t*>(static_cast<uint8_t*>(calc) + kCalcLoadedFlagsOffset) = value;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

void* __fastcall HookMenuStatusCalcGet(void* menu_man, int32_t player_no) {
  if (void* extra = MenuStatusCalcForExtendedPlayer(menu_man, player_no)) return extra;
  return reinterpret_cast<MenuStatusCalcGetFn>(g_game_base + kMenuStatusCalcGetRva)(
      menu_man, player_no);
}

void* __fastcall HookMenuLocalStatusCalcGet(void* menu_man) {
  void* const native = reinterpret_cast<MenuLocalStatusCalcGetFn>(
      g_game_base + kMenuLocalStatusCalcGetRva)(menu_man);
  if (menu_man == nullptr ||
      reinterpret_cast<uint64_t>(native) !=
          ReadU64(static_cast<const uint8_t*>(menu_man) + kMenuManDefaultCalcOffset)) {
    return native;
  }
  // Native fell back to the default: same reading as FUN_1407b5560
  // (WorldChrMan local player -> PlayerIns+0x5a0 -> PGD+8).
  const auto* world = static_cast<const uint8_t*>(ReadGameGlobalPtr(kWorldChrManPtrRva));
  if (world == nullptr) return native;
  const auto* chr = reinterpret_cast<const uint8_t*>(ReadU64(world + kWorldChrManLocalPlayerOffset));
  if (chr == nullptr) return native;
  const auto* pgd = reinterpret_cast<const uint8_t*>(ReadU64(chr + kPlayerInsGameDataOffset));
  if (pgd == nullptr) return native;
  void* extra = MenuStatusCalcForExtendedPlayer(
      menu_man, ReadI32(pgd + kPlayerGameDataPlayerNoOffset, 0));
  return extra != nullptr ? extra : native;
}

void __fastcall HookMenuManUpdate(void* menu_man, void* frame) {
  // Native clears its own calculators at the top of this update, before the
  // menus run; ours are cleared at the same point.
  ResetExtendedMenuStatusCalcFlags();
  g_menu_man_update(menu_man, frame);
}

bool InstallMenuStatusCalcCall(size_t slot, uintptr_t call, uintptr_t callee, void* detour) {
  auto& hook = g_hooks[slot];
  uint8_t expected[5]{};
  uint8_t actual[5]{};
  uint8_t replacement[5]{};
  if (hook.target != nullptr || hook.trampoline != nullptr || hook.patch_size != 0 ||
      !BuildRelativeCall(g_game_base + call, g_game_base + callee, expected) ||
      !ReadCodeBytes(reinterpret_cast<void*>(g_game_base + call), actual, sizeof(actual)) ||
      std::memcmp(expected, actual, sizeof(actual)) != 0) {
    LogWarn("MENU_STATUS_CALC call_preflight_failed slot=%llu callRva=%llx calleeRva=%llx",
        static_cast<unsigned long long>(slot), static_cast<unsigned long long>(call),
        static_cast<unsigned long long>(callee));
    return false;
  }
  auto* relay = static_cast<uint8_t*>(AllocateRelayNear(g_game_base + call, 14));
  if (relay == nullptr) return false;
  WriteAbsoluteJump(relay, detour);
  DWORD old = 0;
  CodePatch patch{};
  if (!VirtualProtect(relay, 14, PAGE_EXECUTE_READ, &old) ||
      !FlushInstructionCache(GetCurrentProcess(), relay, 14) ||
      !BuildRelativeCall(g_game_base + call, reinterpret_cast<uintptr_t>(relay), replacement) ||
      !InstallCodePatch(patch, call, expected, replacement, sizeof(expected),
          "MENU_STATUS_CALC per-player calculator call")) {
    VirtualFree(relay, 0, MEM_RELEASE);
    return false;
  }
  // Same rollback owner as the other call relays: restore the CALL, free the relay.
  hook.target = patch.target;
  hook.detour = detour;
  hook.trampoline = relay;
  hook.patch_size = sizeof(expected);
  std::memcpy(hook.original, patch.original, sizeof(expected));
  return true;
}

}  // namespace

void* MenuStatusCalcForExtendedPlayer(void* menu_man, int32_t player_no) {
  if (menu_man == nullptr || player_no < 1 || player_no > kMaxPartyPlayers) return nullptr;
  uint32_t raw_count = 0;
  if (!TryReadU32(static_cast<const uint8_t*>(menu_man) + kMenuManCalcCountOffset, &raw_count)) {
    return nullptr;
  }
  const auto count = static_cast<int32_t>(raw_count);
  if (count < 0 || count > kMaxPartyPlayers || player_no <= count) return nullptr;
  const int32_t index = player_no - 1;
  if (void* calc = g_menu_status_calcs[index]) return calc;
  if (g_menu_status_calc_failed[index] != 0) return nullptr;
  void* calc = CreateCalc();
  if (calc == nullptr) {
    InterlockedExchange(&g_menu_status_calc_failed[index], 1);
    LogWarn("MENU_STATUS_CALC create_failed player=%d nativeCount=%d fallback=native_default",
        player_no, count);
    return nullptr;
  }
  g_menu_status_calcs[index] = calc;
  Log("MENU_STATUS_CALC created player=%d calc=%p nativeCount=%d", player_no, calc, count);
  return calc;
}

void ResetExtendedMenuStatusCalcFlags() {
  for (void* calc : g_menu_status_calcs) {
    if (calc != nullptr) WriteCalcFlags(calc, 0);
  }
}

void SetMenuStatusCalcCtorForTesting(void*(__fastcall* ctor)(void*)) {
  g_menu_status_calc_ctor_override = ctor;
}

void ResetMenuStatusCalcForTesting() {
  for (int32_t i = 0; i < kMaxPartyPlayers; ++i) {
    g_menu_status_calcs[i] = nullptr;
    g_menu_status_calc_failed[i] = 0;
  }
}

bool InstallMenuStatusCalcHooks() {
  if (g_game_base == 0) return false;
  // Without the per-frame reset an own calculator would never reload after
  // its first use, so the getters are only redirected once the reset is in.
  constexpr uint8_t update_prologue[] = {
      0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54,
      0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec};
  uint8_t actual[sizeof(update_prologue)]{};
  if (!ReadCodeBytes(reinterpret_cast<void*>(g_game_base + kMenuManUpdateRva), actual,
          sizeof(actual)) ||
      std::memcmp(actual, update_prologue, sizeof(actual)) != 0 ||
      !InstallInlineHook(g_hooks[kUpdateHookSlot], g_game_base + kMenuManUpdateRva,
          reinterpret_cast<void*>(HookMenuManUpdate), sizeof(update_prologue),
          reinterpret_cast<void**>(&g_menu_man_update),
          "FUN_1407b5c50/MenuMan update per-player calculator reset")) {
    LogWarn("MENU_STATUS_CALC install outcome=unavailable reason=update_hook");
    return false;
  }
  struct Site {
    uintptr_t call;
    uintptr_t callee;
    void* detour;
  };
  const Site sites[] = {
      {0x824fe7, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0x826f47, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0x8fd783, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0x8fdc64, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0xa89987, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0xa94587, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0xa9add4, kMenuStatusCalcGetRva, reinterpret_cast<void*>(HookMenuStatusCalcGet)},
      {0xa8d2fd, kMenuLocalStatusCalcGetRva, reinterpret_cast<void*>(HookMenuLocalStatusCalcGet)},
  };
  int installed = 0;
  for (size_t i = 0; i < _countof(sites); ++i) {
    if (InstallMenuStatusCalcCall(kFirstCallHookSlot + i, sites[i].call, sites[i].callee,
            sites[i].detour)) {
      ++installed;
    }
  }
  Log("MENU_STATUS_CALC install outcome=%s calls=%d/%llu update=1",
      installed == static_cast<int>(_countof(sites)) ? "ready" : "partial", installed,
      static_cast<unsigned long long>(_countof(sites)));
  return installed > 0;
}

}  // namespace revenantfix::internal
