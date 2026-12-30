// A sparse fake game image holds jumps from the native addresses to fakes, so
// the real hook bodies run end to end without a game.
// Included inside the anonymous namespace of reconnect_maintenance_tests.cpp.

struct SixFakeElement { uintptr_t vtable; const char* format; int index; void* parent; uint8_t rest[0x40]; };
static_assert(sizeof(SixFakeElement) == 0x60);
uint8_t* six_image = nullptr;
int six_live_elements = 0;
int six_rows_in_menu = 6;
int six_row_ctor = 0, six_row_dtor = 0, six_icon_binds = 0;
std::vector<int> six_bound_rows, six_hidden_marks;
int six_last_frame = -1;
struct SixRowSeen { int calls = 0; uint8_t shown = 9, host = 9, ready = 9, self = 9, compact = 9, hero = 9; float dt = 0; std::wstring name; };
SixRowSeen six_seen[3];
uint8_t* six_first_row = nullptr;
alignas(16) uint8_t six_members[6][0xf0]{};
alignas(16) uint8_t six_players[6][0x8a0]{};
int six_member_count = 0;
bool six_character_names = true;
bool six_free_called = false;
bool six_member_faults = false;

void* __fastcall SixFrame(void* out, int32_t n) { six_last_frame = n; return out; }
void* __fastcall SixFind(void* parent, void* out, const char* format, uint64_t index) {
  auto* e = static_cast<SixFakeElement*>(out); ++six_live_elements;
  *e = {}; e->format = format; e->index = static_cast<int>(index); e->parent = parent; return out;
}
bool __fastcall SixExists(void* e) { return static_cast<SixFakeElement*>(e)->index < six_rows_in_menu; }
void __fastcall SixVisible(void* e, uint8_t shown) {
  auto* x = static_cast<SixFakeElement*>(e);
  if (!shown && std::strcmp(x->format, "RemoSelectState_%d") == 0) six_hidden_marks.push_back(x->index);
}
void* __fastcall SixValueDtor(void* p) { --six_live_elements; return p; }
void* __fastcall SixPartsCtor(void* parts, void*) { return parts; }
void* __fastcall SixPartsDtor(void* parts) { return parts; }
void __fastcall SixPartsUpdate(void*, float, const uint8_t*) {}
void __fastcall SixIconBind(void*, void* icon) {
  if (std::strcmp(static_cast<SixFakeElement*>(icon)->format, "HeroIcon") == 0) ++six_icon_binds;
}
void* six_icon_vtable[2] = {nullptr, reinterpret_cast<void*>(SixIconBind)};
void* __fastcall SixRowCtor(void* row) {
  if (six_row_ctor++ == 0) six_first_row = static_cast<uint8_t*>(row);
  *reinterpret_cast<void**>(static_cast<uint8_t*>(row) + 0x68) = six_icon_vtable; return row;
}
void* __fastcall SixRowDtor(void* row) { ++six_row_dtor; return row; }
void __fastcall SixRowBind(void*, void* e, uint8_t shown) {
  if (shown == 0) six_bound_rows.push_back(static_cast<SixFakeElement*>(e)->index);
}
void __fastcall SixRowUpdate(void* row, float dt, const void* data, uint8_t compact) {
  const auto* d = static_cast<const uint8_t*>(data);
  auto& s = six_seen[(static_cast<uint8_t*>(row) - six_first_row) / 0x120];
  ++s.calls; s.dt = dt; s.shown = d[0]; s.self = d[0x48]; s.host = d[0x49]; s.ready = d[0x4a]; s.hero = d[0x50];
  s.compact = compact; s.name = *reinterpret_cast<const wchar_t* const*>(d + 8);
}
void __fastcall SixHudUpdate(void*, float) {}
void* __fastcall SixMember(void*, int32_t index) {
  if (six_member_faults) RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 0, nullptr);
  return index < six_member_count ? six_members[index] : nullptr;
}
void* __fastcall SixPlayer(void*, uint64_t* id) { return *id >= 100 && *id < 106 ? six_players[*id - 100] : nullptr; }
void* __fastcall SixHeroIcon(void* out, uint8_t hero) { static_cast<uint8_t*>(out)[0] = hero; return out; }
void* __fastcall SixSetting() { return six_image; }
bool __fastcall SixIsCharacter(void*) { return six_character_names; }
void* __fastcall SixCharacterName(void* player) { return static_cast<uint8_t*>(player) + 0x20; }
wchar_t six_account_buffer[] = L"account";
void __fastcall SixFree(void*, void* p) { six_free_called = p == six_account_buffer; }
void* six_heap_vtable[14]{};
void* six_heap = six_heap_vtable;
void* __fastcall SixAccountName(void* out, void*, void*) {
  auto* o = static_cast<uint8_t*>(out); *reinterpret_cast<void**>(o) = nullptr;  // text lives in the string buffer
  *reinterpret_cast<void**>(o + 0x10) = six_account_buffer; *reinterpret_cast<void**>(o + 0x30) = &six_heap; return out;
}
void* __fastcall SixStringDtor(void* p) { return p; }

void SixAt(uintptr_t rva, void* target) {
  VirtualAlloc(six_image + rva, 16, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
  WriteAbsoluteJump(six_image + rva, target);
}

void TestSixPlayerUi() {
  const uintptr_t old_base = g_game_base;
  six_image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x4000000, MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  Check(six_image != nullptr, "six ui: fake image");
  g_game_base = reinterpret_cast<uintptr_t>(six_image);
  six_heap_vtable[0x68 / 8] = reinterpret_cast<void*>(SixFree);
#define SIX(rva, fn) SixAt(rva, reinterpret_cast<void*>(fn))
  SIX(0x787110, SixFrame); SIX(0x792fa0, SixFind); SIX(0x777440, SixExists); SIX(0x777770, SixVisible);
  SIX(0xecaae0, SixValueDtor); SIX(0x994c50, SixPartsCtor); SIX(0x994f00, SixPartsDtor); SIX(0x995140, SixPartsUpdate);
  SIX(0x994ed0, SixRowCtor); SIX(0x994fe0, SixRowDtor); SIX(0x7bb1c0, SixRowBind); SIX(0x995370, SixRowUpdate);
  SIX(0x7cb320, SixHudUpdate); SIX(0xdfd6d0, SixMember); SIX(0xdfd710, SixPlayer); SIX(0x786400, SixHeroIcon);
  SIX(0x1fe720, SixSetting); SIX(0x207900, SixIsCharacter); SIX(0x20be10, SixCharacterName);
  SIX(0x7ad910, SixAccountName); SIX(0x2150b70, SixStringDtor);
#undef SIX
  VirtualAlloc(six_image + 0x3c21fc8, 8, MEM_COMMIT, PAGE_READWRITE);
  *reinterpret_cast<void**>(six_image + 0x3c21fc8) = six_image;

  // Colour frames: 1..3, 5, 6 as numbered, 4 skips the neutral frame.
  const int want[] = {0, 1, 2, 3, 7, 5, 6};
  for (int n = 1; n <= 6; ++n) { HookSixUiPlayerFrame(nullptr, n); Check(six_last_frame == want[n], "six ui: marker frame"); }
  HookSixUiPlayerFrame(nullptr, 10005); Check(six_last_frame == 10005, "six ui: npc number untouched");

  // Hero select: the three added marks are hidden, the native lookup still runs.
  alignas(16) uint8_t element[0x60]{};
  HookSixUiSelectCell(six_image, element, "RemoSelectState_0", 0);
  Check(six_hidden_marks == std::vector<int>({2, 3, 4}), "six ui: extra marks hidden");
  Check(std::strcmp(reinterpret_cast<SixFakeElement*>(element)->format, "RemoSelectState_0") == 0 && six_live_elements == 1,
      "six ui: native lookup kept, temporaries released");
  six_live_elements = 0;

  // Matching list: menu without the rows builds nothing.
  alignas(16) static uint8_t parts[0x558]{};
  alignas(16) static uint8_t other[0x558]{};
  static uint8_t hud[0x4900]{};
  uint8_t data[0x210]{};
  six_rows_in_menu = 3;
  HookSixUiPartsCtor(parts, nullptr);
  Check(six_row_ctor == 0 && six_live_elements == 0, "six ui: old menu file has no extra rows");
  HookSixUiPartsDtor(parts);
  Check(six_row_dtor == 0, "six ui: nothing to free");

  six_rows_in_menu = 6;
  HookSixUiPartsCtor(parts, nullptr);
  Check(six_row_ctor == 3 && six_icon_binds == 3 && six_live_elements == 0 &&
          six_bound_rows == std::vector<int>({3, 4, 5}), "six ui: rows 3..5 built hidden");
  HookSixUiPartsCtor(other, nullptr);
  Check(six_row_ctor == 3, "six ui: one owner at a time");

  for (int i = 0; i < 6; ++i) {
    *reinterpret_cast<uint64_t*>(six_members[i] + 0x10) = 100 + i; six_members[i][0xe4] = 1;
    six_players[i][0xc7] = static_cast<uint8_t>(10 + i); six_players[i][0x880] = static_cast<uint8_t>(i & 1);
    wchar_t name[8]; std::swprintf(name, 8, L"mate%d", i); std::memcpy(six_players[i] + 0x20, name, sizeof(name));
  }
  six_members[3][0xe0] = 1;  // fifth player hosts
  hud[0x46f8] = 1; data[0] = 1; data[9] = 1;
  six_member_count = 4;  // five players in total: rows 3 and 4 filled, row 5 empty
  HookSixUiHudMatchingUpdate(hud, 0.5f); HookSixUiPartsUpdate(parts, 0.5f, data);
  Check(six_seen[0].shown == 1 && six_seen[0].name == L"mate2" && six_seen[0].hero == 12 && six_seen[0].host == 0 &&
          six_seen[0].ready == 0 && six_seen[0].self == 0 && six_seen[0].compact == 1 && six_seen[0].dt == 0.5f, "six ui: player 4 row");
  Check(six_seen[1].shown == 1 && six_seen[1].name == L"mate3" && six_seen[1].host == 1 && six_seen[1].ready == 1, "six ui: player 5 row");
  Check(six_seen[2].calls == 1 && six_seen[2].shown == 0, "six ui: empty row hidden");
  HookSixUiPartsUpdate(other, 0.5f, data); Check(six_seen[0].calls == 1, "six ui: foreign list ignored");
  data[0] = 0; HookSixUiPartsUpdate(parts, 0.5f, data); Check(six_seen[0].calls == 1, "six ui: hidden list not driven"); data[0] = 1;

  six_character_names = false; six_member_count = 5;
  HookSixUiHudMatchingUpdate(hud, 0.1f); HookSixUiPartsUpdate(parts, 0.1f, data);
  Check(six_seen[2].shown == 1 && six_seen[2].name == L"account" && six_free_called, "six ui: account name and its buffer freed");
  six_members[4][0xe4] = 0; HookSixUiHudMatchingUpdate(hud, 0.1f); HookSixUiPartsUpdate(parts, 0.1f, data);
  Check(six_seen[2].shown == 0 && six_seen[1].shown == 1, "six ui: member still joining is not listed");
  hud[0x46f8] = 0; HookSixUiHudMatchingUpdate(hud, 0.1f); HookSixUiPartsUpdate(parts, 0.1f, data);
  Check(six_seen[0].shown == 0 && six_seen[1].shown == 0, "six ui: hidden list clears the copies");
  hud[0x46f8] = 1; six_member_faults = true; HookSixUiHudMatchingUpdate(hud, 0.1f); HookSixUiPartsUpdate(parts, 0.1f, data);
  Check(six_seen[0].shown == 0, "six ui: a bad member read hides the rows"); six_member_faults = false;

  HookSixUiPartsDtor(other); Check(six_row_dtor == 0, "six ui: foreign list does not free the rows");
  HookSixUiPartsDtor(parts); Check(six_row_dtor == 3, "six ui: rows freed with their list");
  const int calls = six_seen[0].calls; HookSixUiPartsUpdate(parts, 0.1f, data);
  Check(six_seen[0].calls == calls, "six ui: nothing driven after the list is gone");
  HookSixUiPartsCtor(other, nullptr); Check(six_row_ctor == 6, "six ui: next HUD builds again"); HookSixUiPartsDtor(other);
  Check(six_live_elements == 0, "six ui: every element handle released");
  g_game_base = old_base; VirtualFree(six_image, 0, MEM_RELEASE);
}
