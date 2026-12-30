// Teammate menu status calculators:
// player numbers 4..6 get their own CS::PlayerStatusCalculator instead of
// sharing CSMenuManImp's default. Fake MenuMan memory, fake constructor.
// Included inside the anonymous namespace of reconnect_maintenance_tests.cpp.

int menu_calc_ctor_calls = 0;
bool menu_calc_ctor_fails = false;

void* __fastcall FakeMenuCalcCtor(void* self) {
  ++menu_calc_ctor_calls;
  if (menu_calc_ctor_fails) return nullptr;
  *static_cast<uint64_t*>(self) = 0x5354415443414c43ull;  // "CLACTATS" marker
  return self;
}

uint32_t MenuCalcFlags(void* calc) {
  return *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(calc) + 0x140);
}

void TestMenuStatusCalc() {
  for (int count = 4; count <= 6; ++count) {
    for (int top = 0; top <= count - 3; ++top) {
      for (int member = top; member < top + 3; ++member) {
        const auto win = equip_rows::Resolve(count, count, 30, member, top);
        const int cell = win.ToCell(member * 10);
        Check(cell == (member-top)*10 && win.ToMember(cell/10) == member, "equipment focus roundtrip");
        for (int row = 0; row < 3; ++row)
          Check(win.ToMember(row) == top + row, "equipment hover follows visible party row");
      }
    }
  }
  Check(!equip_rows::Resolve(6, 6, 60, 5, 3).count && !equip_rows::Resolve(5, 6, 30, 4, 2).count &&
        !equip_rows::Resolve(3, 3, 30, 2, 0).count && !equip_rows::Resolve(6, 6, 30, 4, 0).count,
        "equipment rejects changed layout, transitions and non-scrolled party");
  alignas(16) static uint8_t menu_man[0x8d0]{};
  alignas(16) static uint8_t native_default[0x148]{};
  alignas(16) static uint8_t native_calc[3][0x148]{};
  *reinterpret_cast<void**>(menu_man + 0x10) = native_default;
  for (int i = 0; i < 3; ++i) *reinterpret_cast<void**>(menu_man + 0x18 + i * 8) = native_calc[i];
  *reinterpret_cast<uint64_t*>(menu_man + 0x38) = 3;  // native constructor builds three

  ResetMenuStatusCalcForTesting();
  SetMenuStatusCalcCtorForTesting(FakeMenuCalcCtor);
  menu_calc_ctor_calls = 0;
  menu_calc_ctor_fails = false;

  Check(MenuStatusCalcForExtendedPlayer(menu_man, 1) == nullptr &&
            MenuStatusCalcForExtendedPlayer(menu_man, 2) == nullptr &&
            MenuStatusCalcForExtendedPlayer(menu_man, 3) == nullptr,
        "menu calc: players 1..3 stay native");
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 0) == nullptr &&
            MenuStatusCalcForExtendedPlayer(menu_man, -1) == nullptr &&
            MenuStatusCalcForExtendedPlayer(menu_man, 7) == nullptr &&
            MenuStatusCalcForExtendedPlayer(nullptr, 4) == nullptr,
        "menu calc: numbers outside 4..6 and null MenuMan stay native");
  Check(menu_calc_ctor_calls == 0, "menu calc: nothing built for native numbers");

  void* const p4 = MenuStatusCalcForExtendedPlayer(menu_man, 4);
  void* const p5 = MenuStatusCalcForExtendedPlayer(menu_man, 5);
  void* const p6 = MenuStatusCalcForExtendedPlayer(menu_man, 6);
  Check(p4 != nullptr && p5 != nullptr && p6 != nullptr, "menu calc: players 4..6 get a calculator");
  Check(p4 != p5 && p5 != p6 && p4 != p6, "menu calc: each of 4..6 has its own calculator");
  Check(p4 != native_default && p5 != native_default && p6 != native_default,
        "menu calc: none of 4..6 is the shared native default");
  Check(*static_cast<uint64_t*>(p4) == 0x5354415443414c43ull, "menu calc: built by the calculator constructor");
  Check(menu_calc_ctor_calls == 3, "menu calc: one construction per player");
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 4) == p4 &&
            MenuStatusCalcForExtendedPlayer(menu_man, 6) == p6 && menu_calc_ctor_calls == 3,
        "menu calc: later frames reuse the same calculator");

  // FUN_140830300 sets loaded flags; MenuMan's per-frame update must clear ours.
  *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(p4) + 0x140) = 0xc11;
  *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(p6) + 0x140) = 0xfff;
  *reinterpret_cast<uint32_t*>(native_default + 0x140) = 0x800;
  ResetExtendedMenuStatusCalcFlags();
  Check(MenuCalcFlags(p4) == 0 && MenuCalcFlags(p5) == 0 && MenuCalcFlags(p6) == 0,
        "menu calc: per-frame reset clears own calculators' loaded flags");
  Check(MenuCalcFlags(native_default) == 0x800, "menu calc: native calculators left to native reset");

  // A MenuMan that already has the entry (count 6) keeps it native.
  *reinterpret_cast<uint64_t*>(menu_man + 0x38) = 6;
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 5) == nullptr, "menu calc: native entry wins when present");
  *reinterpret_cast<uint64_t*>(menu_man + 0x38) = 100;
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 5) == nullptr, "menu calc: implausible count stays native");
  *reinterpret_cast<uint64_t*>(menu_man + 0x38) = 3;

  // Construction failure falls back to native once and is not retried every frame.
  ResetMenuStatusCalcForTesting();
  menu_calc_ctor_calls = 0;
  menu_calc_ctor_fails = true;
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 4) == nullptr, "menu calc: failed construction falls back");
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 4) == nullptr && menu_calc_ctor_calls == 1,
        "menu calc: failed construction not retried");
  menu_calc_ctor_fails = false;
  Check(MenuStatusCalcForExtendedPlayer(menu_man, 5) != nullptr && menu_calc_ctor_calls == 2,
        "menu calc: one failure does not block other players");

  ResetMenuStatusCalcForTesting();
  SetMenuStatusCalcCtorForTesting(nullptr);
}
