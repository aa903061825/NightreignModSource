#include "core.hpp"
#include "menu_equipment_rows.hpp"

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


// A9782D embeds MultiPlayerEquipViewParts at +18C0. Read the same first
// visible item as the native list renderer (A9648E/A9649A), this time from
// the scrolling hero list. No retained dialog pointer or player-number math.
equip_rows::Window EquipmentWindow(uint8_t* view, int partyCount) {
  if (!view || partyCount <= 3 || partyCount > kMaxPartyPlayers) return {};
  __try {
    auto* heroes = view - 0x18c0 + 0xde8;
    const int count = *reinterpret_cast<int*>(heroes + 0xd0);
    const int selected = *reinterpret_cast<int*>(heroes + 0xd4);
    const int cells = *reinterpret_cast<int*>(view + 0x1478);
    if (*reinterpret_cast<uintptr_t*>(view) != g_game_base + 0x2c6a858 ||
        *reinterpret_cast<int*>(view + 0x10) != partyCount ||
        count != partyCount || cells != 30 || selected < 0 || selected >= count) return {};
    int xy[2]{};
    using Coord = int*(__fastcall*)(void*, int*, int);
    using Index = int(__fastcall*)(void*, const int*);
    const auto pos = reinterpret_cast<Coord>(g_game_base + 0x781b00)(heroes, xy, 0);
    const int top = reinterpret_cast<Index>(g_game_base + 0x781b60)(heroes, pos);
    return equip_rows::Resolve(partyCount, count, cells, selected, top);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return {};
  }
}

bool __fastcall SetEquipmentCursor(uint8_t* list, int cell, bool notify) {
  // A9A28C: absolute member index * 10, even though the list ends at 29.
  auto* view = list - 0x20;
  const auto window = EquipmentWindow(view, *reinterpret_cast<int*>(view + 0x10));
  using Set = bool(__fastcall*)(void*, int, bool);
  return reinterpret_cast<Set>(g_game_base + 0x77fa80)(list, window.ToCell(cell), notify);
}

void* __fastcall EquipmentMember(uint8_t* party, void* result, int row, uint8_t* view) {
  // Only the A944D1 call. Both the cell and its tooltip must use the same
  // party handle, including mouse selection of a different visible row.
  const auto window = EquipmentWindow(view, *reinterpret_cast<int*>(party + 0x14));
  using Get = void*(__fastcall*)(void*, void*, int);
  return reinterpret_cast<Get>(g_game_base + 0xaed2a0)(party, result, window.ToMember(row));
}

bool EquipmentAbi() {
  // R10 holds 'this' throughout the divide and the leaf accessor 6AF500.
  // Reject a changed accessor (or other mod's detour) instead of trusting R10.
  // ReadCodeBytes takes 16 bytes at most and the origin block has 18: read in
  // steps, or the check says no on every machine.
  auto match = [](uintptr_t rva, const uint8_t* bytes, size_t n) {
    for (size_t at = 0; at < n; at += 16) {
      uint8_t data[16]{};
      const size_t part = n - at < sizeof(data) ? n - at : sizeof(data);
      if (!ReadCodeBytes(reinterpret_cast<void*>(g_game_base + rva + at), data, part) ||
          std::memcmp(bytes + at, data, part) != 0) {
        LogWarn("MENU_EQUIP_ROWS code_changed rva=%llx", static_cast<unsigned long long>(rva + at));
        return false;
      }
    }
    return true;
  };
  constexpr uint8_t view[] = {0x4c,0x8b,0xd1,0x44,0x8b,0x81,0x78,0x14,0,0};
  constexpr uint8_t lookup[] = {0xe8,0x3a,0xb0,0xc1,0xff,0x44,0x8b,0xc3,0x48,0x8d,0x54,0x24,0x30,0x48,0x8b,0xc8};
  constexpr uint8_t party[] = {0x48,0x8b,0x05,0x51,0x3d,0x56,0x03,0x48,0x8b,0x80,0xc8,0x0d,0,0,0xc3};
  constexpr uint8_t origin[] = {0x48,0x8d,0x8e,0xc0,0x18,0,0,0x4c,0x8b,0xc3,0x48,0x8b,0xd0,0xe8,0x01,0xc5,0xff,0xff};
  constexpr uint8_t rows[] = {0x83,0xf8,0x03};
  constexpr uint8_t cursor[] = {0x8d,0x14,0x80,0x03,0xd2};
  constexpr uint8_t coord[] = {0x83,0xb9,0xdc,0,0,0,1,0x4c,0x8b,0xca,0x75,0x0e};
  constexpr uint8_t index[] = {0x4c,0x8b,0xc9,0x4c,0x8b,0xd2,0x48,0x81,0xc1,0xd8,0,0,0,0xba};
  return match(0xa9445a,view,sizeof view) && match(0xa944c1,lookup,sizeof lookup) &&
      match(0x6af500,party,sizeof party) && match(0xa9782d,origin,sizeof origin) &&
      match(0xa9636c,rows,sizeof rows) && match(0xa9a28c,cursor,sizeof cursor) &&
      match(0x781b00,coord,sizeof coord) && match(0x781b60,index,sizeof index);
}

}  // namespace

// Keep the two coordinate conversions paired. Both call sites are
// restored by the existing reverse-order g_hooks teardown.
bool InstallEquipmentRows() {
  if (!EquipmentAbi() ||
      !InstallCallSiteRelay(191, 0xa944d1, 0xaed2a0, reinterpret_cast<void*>(EquipmentMember), "MENU_EQUIP_ROWS", true)) {
    LogWarn("MENU_EQUIP_ROWS install outcome=unavailable reason=preflight_or_lookup");
    return false;
  }
  if (!InstallCallSiteRelay(192, 0xa9a291, 0x77fa80, reinterpret_cast<void*>(SetEquipmentCursor), "MENU_EQUIP_ROWS")) {
    RemoveInlineHook(g_hooks[191]);
    LogWarn("MENU_EQUIP_ROWS install outcome=unavailable reason=cursor");
    return false;
  }
  Log("MENU_EQUIP_ROWS install outcome=ready");
  return true;
}

bool InstallCallSiteRelay(size_t slot, uintptr_t call, uintptr_t callee, void* detour,
    const char* tag, bool passView) {
  auto& hook = g_hooks[slot];
  uint8_t expected[5]{};
  uint8_t actual[5]{};
  uint8_t replacement[5]{};
  if (slot >= _countof(g_hooks) || hook.target != nullptr || hook.trampoline != nullptr || hook.patch_size != 0 ||
      !BuildRelativeCall(g_game_base + call, g_game_base + callee, expected) ||
      !ReadCodeBytes(reinterpret_cast<void*>(g_game_base + call), actual, sizeof(actual)) ||
      std::memcmp(expected, actual, sizeof(actual)) != 0) {
    LogWarn("%s call_preflight_failed slot=%llu callRva=%llx calleeRva=%llx", tag,
        static_cast<unsigned long long>(slot), static_cast<unsigned long long>(call),
        static_cast<unsigned long long>(callee));
    return false;
  }
  const size_t relayBytes = passView ? 17 : 14;
  auto* relay = static_cast<uint8_t*>(AllocateRelayNear(g_game_base + call, relayBytes));
  if (relay == nullptr) return false;
  // Only A944D1: pass MultiPlayerEquipViewParts in the fourth argument.
  if (passView) { relay[0] = 0x4d; relay[1] = 0x8b; relay[2] = 0xca; } // mov r9,r10
  WriteAbsoluteJump(relay + (passView ? 3 : 0), detour);
  DWORD old = 0;
  CodePatch patch{};
  if (!VirtualProtect(relay, relayBytes, PAGE_EXECUTE_READ, &old) ||
      !FlushInstructionCache(GetCurrentProcess(), relay, relayBytes) ||
      !BuildRelativeCall(g_game_base + call, reinterpret_cast<uintptr_t>(relay), replacement) ||
      !InstallCodePatch(patch, call, expected, replacement, sizeof(expected),
          tag)) {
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
    if (InstallCallSiteRelay(kFirstCallHookSlot + i, sites[i].call, sites[i].callee,
            sites[i].detour, "MENU_STATUS_CALC")) {
      ++installed;
    }
  }
  Log("MENU_STATUS_CALC install outcome=%s calls=%d/%llu update=1",
      installed == static_cast<int>(_countof(sites)) ? "ready" : "partial", installed,
      static_cast<unsigned long long>(_countof(sites)));
  if (installed == static_cast<int>(_countof(sites))) InstallEquipmentRows();
  else LogWarn("MENU_EQUIP_ROWS install outcome=unavailable reason=status_calls");
  return installed > 0;
}

}  // namespace revenantfix::internal
