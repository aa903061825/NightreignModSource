#include "core.hpp"

namespace revenantfix::internal {

// colours themselves are menu files: MENU_MenuIcon_416<hero><n> portraits and
// frames 4..6 of the colour sprites, which FUN_140786520 / FUN_140787110 reach
// uncapped. Only what the menu files cannot do is here:
//  - Map pins and hero-select marks already use frame 4 as the neutral look
//    (FUN_1407859d0 / FUN_140786710 and FUN_1408d07a0 write 4 themselves), so
//    player 4 is drawn on frame 7 there.
//  - A hero-select cell hides RemoSelectState_0 and _1 before marking the
//    teammates; _2.._4 are ours and must be hidden at the same point.
//  - The matching list (FeMatchingStatusViewParts) owns three row objects.
//    Rows 3..5 are ours, bound to Item_3_0..Item_5_0 and refreshed with the
//    native one-row function. The native teammate vector stays at two:
//    FUN_1408df060 reports a changed member count to the session manager, so
//    growing it would reach matchmaking.

namespace {

constexpr uintptr_t kPlayerFrameRva = 0x787110;        // FUN_140787110(out, playerNo)
constexpr uintptr_t kElementFindRva = 0x792fa0;        // FUN_140792fa0(parent, out, format, ...)
constexpr uintptr_t kElementExistsRva = 0x777440;
constexpr uintptr_t kElementSetVisibleRva = 0x777770;
constexpr uintptr_t kElementVtableRva = 0x2be4990;
constexpr uintptr_t kElementValueDtorRva = 0xecaae0;   // on element+0x28
constexpr uintptr_t kPartsCtorRva = 0x994c50;          // FeMatchingStatusViewParts(this, root)
constexpr uintptr_t kPartsDtorRva = 0x994f00;
constexpr uintptr_t kPartsUpdateRva = 0x995140;        // (this, dt, data)
constexpr uintptr_t kRowCtorRva = 0x994ed0;
constexpr uintptr_t kRowDtorRva = 0x994fe0;
constexpr uintptr_t kRowBindRva = 0x7bb1c0;            // (row, element, shown)
constexpr uintptr_t kRowUpdateRva = 0x995370;          // (row, dt, record, compact)
constexpr uintptr_t kHudMatchingUpdateRva = 0x7cb320;  // copies MatchingViewModel into the HUD data
constexpr uintptr_t kSessionMemberRva = 0xdfd6d0;      // (session, index), local player skipped
constexpr uintptr_t kSessionPlayerDataRva = 0xdfd710;  // (session, &userId)
constexpr uintptr_t kHeroIconRva = 0x786400;           // (out, hero)
constexpr uintptr_t kNameSettingRva = 0x1fe720;
constexpr uintptr_t kNameIsCharacterRva = 0x207900;
constexpr uintptr_t kCharacterNameRva = 0x20be10;
constexpr uintptr_t kAccountNameRva = 0x7ad910;        // (out string, playerData, member)
constexpr uintptr_t kStringVtableRva = 0x2bda010;
constexpr uintptr_t kStringDtorRva = 0x2150b70;

constexpr size_t kPartsFadeOffset = 0x70;
constexpr size_t kRowIconOffset = 0x68;
constexpr size_t kHudListShownOffset = 0x46f8;
constexpr size_t kMemberHostOffset = 0xe0;
constexpr size_t kMemberJoinedOffset = 0xe4;
constexpr size_t kMemberUserIdOffset = 0x10;
constexpr size_t kPlayerDataReadyOffset = 0x880;
constexpr size_t kPlayerDataHeroOffset = 0xc7;

constexpr int kNativeRows = 3;
constexpr int kNativeSelectMarks = 2;
constexpr int kSelectMarks = 5;

// Slots 181..190 (g_hooks grew from 181 to 191 for these).
constexpr size_t kSixUiFirstSlot = 181;

struct alignas(16) UiElement { uint8_t bytes[0x60]; };
struct alignas(16) UiRow { uint8_t bytes[0x120]; };

UiRow g_six_rows[kSixUiExtraRows]{};
void* g_six_rows_owner = nullptr;
int g_six_rows_built = 0;
bool g_six_rows_failed = false;
SRWLOCK g_six_members_lock = SRWLOCK_INIT;
SixUiMember g_six_members[kSixUiExtraRows]{};

template <typename Fn>
Fn SixUiNative(uintptr_t rva) { return reinterpret_cast<Fn>(g_game_base + rva); }

using ElementFindFn = void*(__fastcall*)(void*, void*, const char*, uint64_t);
using ElementBoolFn = bool(__fastcall*)(void*);
using ElementSetFn = void(__fastcall*)(void*, uint8_t);
using ObjectFn = void*(__fastcall*)(void*);
using PartsCtorFn = void*(__fastcall*)(void*, void*);
using PartsUpdateFn = void(__fastcall*)(void*, float, const uint8_t*);
using RowBindFn = void(__fastcall*)(void*, void*, uint8_t);
using RowUpdateFn = void(__fastcall*)(void*, float, const void*, uint8_t);
using HudUpdateFn = void(__fastcall*)(void*, float);
using PlayerFrameFn = void*(__fastcall*)(void*, int32_t);

void ReleaseElement(void* element) {
  *static_cast<uintptr_t*>(element) = g_game_base + kElementVtableRva;
  SixUiNative<ObjectFn>(kElementValueDtorRva)(static_cast<uint8_t*>(element) + 0x28);
}

void* FindElement(void* parent, UiElement& out, const char* format, int index) {
  return SixUiNative<ElementFindFn>(kElementFindRva)(
      parent, &out, format, static_cast<uint64_t>(static_cast<uint32_t>(index)));
}

int BuildRows(void* parts) {
  int built = 0;
  __try {
    for (; built < kSixUiExtraRows; ++built) {
      UiElement item;
      FindElement(static_cast<uint8_t*>(parts) + kPartsFadeOffset, item, "Fade/Item_%d_0",
          kNativeRows + built);
      if (!SixUiNative<ElementBoolFn>(kElementExistsRva)(&item)) {
        ReleaseElement(&item);
        break;  // the menu file has no such row
      }
      void* const row = &g_six_rows[built];
      std::memset(row, 0, sizeof(UiRow));
      SixUiNative<ObjectFn>(kRowCtorRva)(row);
      SixUiNative<RowBindFn>(kRowBindRva)(row, &item, 0);
      UiElement icon;
      FindElement(&item, icon, "HeroIcon", 0);
      void* const row_icon = static_cast<uint8_t*>(row) + kRowIconOffset;
      using BindFn = void(__fastcall*)(void*, void*);
      (*static_cast<BindFn**>(row_icon))[1](row_icon, &icon);
      ReleaseElement(&icon);
      ReleaseElement(&item);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    LogWarn("SIX_UI matching_rows build_exception built=%d", built);
  }
  return built;
}

void DestroyRows() {
  __try {
    while (g_six_rows_built > 0) {
      --g_six_rows_built;
      SixUiNative<ObjectFn>(kRowDtorRva)(&g_six_rows[g_six_rows_built]);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    LogWarn("SIX_UI matching_rows destroy_exception left=%d", g_six_rows_built);
  }
  g_six_rows_built = 0;
  g_six_rows_owner = nullptr;
}

void CopyName(wchar_t (&out)[kSixUiNameChars], const wchar_t* text) {
  size_t n = 0;
  if (text != nullptr) {
    for (; n + 1 < kSixUiNameChars && text[n] != 0; ++n) out[n] = text[n];
  }
  out[n] = 0;
}

// Same choice as FUN_1408df060: character name or account name by the option.
void ReadMemberName(void* player_data, void* member, wchar_t (&out)[kSixUiNameChars]) {
  void* const setting = SixUiNative<void*(__fastcall*)()>(kNameSettingRva)();
  if (SixUiNative<ElementBoolFn>(kNameIsCharacterRva)(setting)) {
    CopyName(out, static_cast<const wchar_t*>(SixUiNative<ObjectFn>(kCharacterNameRva)(player_data)));
    return;
  }
  alignas(16) uint8_t text[0x40]{};
  SixUiNative<void*(__fastcall*)(void*, void*, void*)>(kAccountNameRva)(text, player_data, member);
  void* const buffer = *reinterpret_cast<void**>(text + 0x10);
  const wchar_t* shown = *reinterpret_cast<const wchar_t**>(text);
  CopyName(out, shown != nullptr ? shown : static_cast<const wchar_t*>(buffer));
  *reinterpret_cast<uintptr_t*>(text + 0x8) = g_game_base + kStringVtableRva;
  if (buffer != text + 0x28) {
    void* const heap = *reinterpret_cast<void**>(text + 0x30);
    using FreeFn = void(__fastcall*)(void*, void*);
    (*static_cast<FreeFn**>(heap))[0x68 / sizeof(void*)](heap, buffer);
  }
  SixUiNative<ObjectFn>(kStringDtorRva)(text + 0x8);
}

void ReadMembers(void* session, SixUiMember (&out)[kSixUiExtraRows]) {
  __try {
    for (int i = 0; i < kSixUiExtraRows; ++i) {
      auto* const member = static_cast<uint8_t*>(
          SixUiNative<void*(__fastcall*)(void*, int32_t)>(kSessionMemberRva)(
              session, kNativeRows - 1 + i));
      if (member == nullptr || member[kMemberJoinedOffset] == 0) continue;
      uint64_t user = *reinterpret_cast<const uint64_t*>(member + kMemberUserIdOffset);
      auto* const player = static_cast<uint8_t*>(
          SixUiNative<void*(__fastcall*)(void*, uint64_t*)>(kSessionPlayerDataRva)(session, &user));
      if (player == nullptr) continue;
      ReadMemberName(player, member, out[i].name);
      out[i].host = member[kMemberHostOffset];
      out[i].ready = player[kPlayerDataReadyOffset];
      out[i].hero = player[kPlayerDataHeroOffset];
      out[i].shown = true;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    for (auto& entry : out) entry.shown = false;
    static volatile LONG logged = 0;
    if (InterlockedExchange(&logged, 1) == 0) LogWarn("SIX_UI matching_rows member_exception");
  }
}

void HideSelectMarks(void* cell) {
  __try {
    for (int i = kNativeSelectMarks; i < kSelectMarks; ++i) {
      UiElement mark;
      FindElement(cell, mark, "RemoSelectState_%d", i);
      SixUiNative<ElementSetFn>(kElementSetVisibleRva)(&mark, 0);
      ReleaseElement(&mark);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    static volatile LONG logged = 0;
    if (InterlockedExchange(&logged, 1) == 0) LogWarn("SIX_UI select_marks hide_exception");
  }
}

void UpdateRows(float dt, uint8_t compact) {
  SixUiMember members[kSixUiExtraRows];
  AcquireSRWLockShared(&g_six_members_lock);
  std::memcpy(members, g_six_members, sizeof(members));
  ReleaseSRWLockShared(&g_six_members_lock);
  __try {
    for (int i = 0; i < g_six_rows_built; ++i) {
      SixUiRowRecord record{};
      record.shown = members[i].shown ? 1 : 0;
      record.name = members[i].name;
      record.name_text = members[i].name;
      record.host = members[i].host;
      record.ready = members[i].ready;
      SixUiNative<void*(__fastcall*)(void*, uint8_t)>(kHeroIconRva)(record.icon, members[i].hero);
      SixUiNative<RowUpdateFn>(kRowUpdateRva)(&g_six_rows[i], dt, &record, compact);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    // Stop driving them for this HUD; they are still freed with it.
    LogWarn("SIX_UI matching_rows update_exception");
    g_six_rows_failed = true;
  }
}

}  // namespace

int32_t SixUiPlayerFrame(int32_t player_no) { return player_no == 4 ? 7 : player_no; }

void* __fastcall HookSixUiPlayerFrame(void* out, int32_t player_no) {
  return SixUiNative<PlayerFrameFn>(kPlayerFrameRva)(out, SixUiPlayerFrame(player_no));
}

void* __fastcall HookSixUiSelectCell(void* cell, void* out, const char* format, uint64_t index) {
  HideSelectMarks(cell);
  return SixUiNative<ElementFindFn>(kElementFindRva)(cell, out, format, index);
}

void* __fastcall HookSixUiPartsCtor(void* parts, void* root) {
  void* const result = SixUiNative<PartsCtorFn>(kPartsCtorRva)(parts, root);
  if (g_six_rows_owner != nullptr) {
    LogWarn("SIX_UI matching_rows owner_busy parts=%p owner=%p", parts, g_six_rows_owner);
    return result;
  }
  g_six_rows_failed = false;
  g_six_rows_built = BuildRows(parts);
  if (g_six_rows_built > 0) g_six_rows_owner = parts;
  Log("SIX_UI matching_rows built=%d", g_six_rows_built);
  return result;
}

void* __fastcall HookSixUiPartsDtor(void* parts) {
  if (parts != nullptr && parts == g_six_rows_owner) DestroyRows();
  return SixUiNative<ObjectFn>(kPartsDtorRva)(parts);
}

void __fastcall HookSixUiPartsUpdate(void* parts, float dt, const uint8_t* data) {
  SixUiNative<PartsUpdateFn>(kPartsUpdateRva)(parts, dt, data);
  if (parts != nullptr && parts == g_six_rows_owner && !g_six_rows_failed && data[0] != 0) UpdateRows(dt, data[9]);
}

void __fastcall HookSixUiHudMatchingUpdate(void* hud, float dt) {
  SixUiNative<HudUpdateFn>(kHudMatchingUpdateRva)(hud, dt);
  SixUiMember members[kSixUiExtraRows]{};
  void* const session = ReadGameGlobalPtr(kNativeBTeamSessionStatePtrRva);
  if (session != nullptr && ReadU8(static_cast<const uint8_t*>(hud) + kHudListShownOffset) != 0) {
    ReadMembers(session, members);
  }
  AcquireSRWLockExclusive(&g_six_members_lock);
  std::memcpy(g_six_members, members, sizeof(members));
  ReleaseSRWLockExclusive(&g_six_members_lock);
}

bool InstallSixPlayerUiHooks() {
  if (g_game_base == 0) return false;
  size_t slot = kSixUiFirstSlot;
  const auto install = [&slot](uintptr_t call, uintptr_t callee, void* detour) {
    return InstallCallSiteRelay(slot++, call, callee, detour, "SIX_UI");
  };
  int frames = 0;
  constexpr uintptr_t kFrameCalls[] = {0x785a2b, 0x78676b, 0x8d0c1b, 0x8d0c9a, 0x8d0d26};
  for (const uintptr_t call : kFrameCalls) {
    frames += install(call, kPlayerFrameRva, reinterpret_cast<void*>(HookSixUiPlayerFrame)) ? 1 : 0;
  }
  const bool marks = install(0x8d0899, kElementFindRva, reinterpret_cast<void*>(HookSixUiSelectCell));
  // The constructor goes last: rows are only built once they can be fed and freed.
  const bool rows =
      install(0x99d558, kPartsDtorRva, reinterpret_cast<void*>(HookSixUiPartsDtor)) &&
      install(0x7c922c, kHudMatchingUpdateRva, reinterpret_cast<void*>(HookSixUiHudMatchingUpdate)) &&
      install(0x99dda9, kPartsUpdateRva, reinterpret_cast<void*>(HookSixUiPartsUpdate)) &&
      install(0x99cb0c, kPartsCtorRva, reinterpret_cast<void*>(HookSixUiPartsCtor));
  const bool ready = frames == 5 && marks && rows;
  Log("SIX_UI install outcome=%s frames=%d/5 selectMarks=%d matchingRows=%d",
      ready ? "ready" : "partial", frames, marks ? 1 : 0, rows ? 1 : 0);
  return ready;
}

}  // namespace revenantfix::internal
