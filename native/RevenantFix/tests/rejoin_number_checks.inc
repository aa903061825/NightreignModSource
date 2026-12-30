// Runs the game's own code (0xDDDE80 and what it calls) on a made-up session.
// The exe is only mapped: no entry point, no imports, no game process.
namespace {
int32_t rejoin_message = -1;
uint64_t rejoin_sender = 0;
int32_t rejoin_slot = 0;
// Stands in for the receive call FUN_140df1de0: one message 0x27, four bytes.
int __fastcall RejoinReceive(void*, int id, int32_t* out, int size, uint8_t* identity) {
  Check(id == 0x27 && size == 4, "message 0x27 is asked for");
  *out = rejoin_message;
  std::memcpy(identity, &rejoin_sender, 8);
  std::memcpy(identity + 8, &rejoin_slot, 4);
  return 4;
}
}  // namespace

void TestRejoinNumber(const wchar_t* exe) {
  const HMODULE image = LoadLibraryExW(exe, nullptr, DONT_RESOLVE_DLL_REFERENCES);
  Check(image != nullptr, "map the game image");
  g_game_base = reinterpret_cast<uintptr_t>(image);
  // The teammate page's equipment rows go in on the real game code.
  {
    const auto byte = [](uintptr_t rva) { return *reinterpret_cast<const uint8_t*>(g_game_base + rva); };
    const int32_t native = *reinterpret_cast<const int32_t*>(g_game_base + 0xa944d2);
    Check(InstallEquipmentRows(), "equipment rows install on the game image");
    Check(byte(0xa944d1) == 0xe8 && *reinterpret_cast<const int32_t*>(g_game_base + 0xa944d2) != native,
          "equipment rows: the member lookup goes through the relay");
    RemoveInlineHook(g_hooks[192]);
    RemoveInlineHook(g_hooks[191]);
    Check(*reinterpret_cast<const int32_t*>(g_game_base + 0xa944d2) == native, "equipment rows: removal restores the call");
    DWORD old = 0;
    auto* const last = reinterpret_cast<uint8_t*>(g_game_base + 0xa9782d + 17);
    Check(VirtualProtect(last, 1, PAGE_EXECUTE_READWRITE, &old) != 0, "equipment rows: writable copy");
    *last ^= 1;
    Check(!InstallEquipmentRows() && *reinterpret_cast<const int32_t*>(g_game_base + 0xa944d2) == native,
          "equipment rows: changed code past byte 16 is refused");
    *last ^= 1;
  }
  const auto at = [](uintptr_t rva) { return reinterpret_cast<uint8_t*>(g_game_base + rva); };
  const auto put = [](void* p, size_t off, auto v) { std::memcpy(static_cast<uint8_t*>(p) + off, &v, sizeof v); };

  alignas(16) static uint8_t session[0x800]{}, table[0x80]{}, rows[4 * kNetPeerRecordSize]{};
  static uint8_t remote[2 * 0x8a0]{}, manager[0x200]{}, ready[8]{};
  const uint64_t ids[4] = {0x0110000100000001, 0x0110000100000002, 0x0110000100000003, 0x0110000100000004};
  put(session, 0x0c, 6); put(session, 0x10, 7);
  put(session, 0x78, static_cast<void*>(rows)); put(session, 0x80, static_cast<void*>(rows + sizeof rows));
  put(session, 0x168, static_cast<void*>(table));
  put(manager, 0x10, static_cast<void*>(remote)); put(manager, 0x18, static_cast<void*>(ready));
  put(at(kNetModeManagerPtrRva), 0, static_cast<void*>(session));
  put(at(0x3c078d0), 0, static_cast<void*>(manager));
  const auto row = [&](int i) { return rows + i * kNetPeerRecordSize; };
  for (int i = 0; i < 4; ++i) {
    put(row(i), 0x10, ids[i]); put(row(i), 0xd4, i + 1); put(row(i), 0xe1, uint8_t(i == 0));
  }
  // The departure fills the table from the rows.
  reinterpret_cast<void(__fastcall*)(void*)>(at(0xdf1460))(session);
  Check(ReadI32(table + 0x38) == 3, "native table keeps three of four members");

  DWORD old = 0;
  uint8_t jump[14]{};
  WriteAbsoluteJump(jump, reinterpret_cast<void*>(RejoinReceive));
  Check(VirtualProtect(at(0xdf1de0), sizeof jump, PAGE_EXECUTE_READWRITE, &old) != 0, "receive stand-in");
  std::memcpy(at(0xdf1de0), jump, sizeof jump);

  // Member i left and is back: number -1 in the row and in his player data.
  const auto arrive = [&](int i, int32_t number) {
    put(row(i), 0xd4, -1); put(remote, 0x8a0 + 8, -1);
    rejoin_message = number; rejoin_sender = ids[i]; rejoin_slot = 1;
    reinterpret_cast<void(__fastcall*)()>(at(0xddde80))();
    return ReadI32(remote + 0x8a0 + 8);
  };
  // The id his character is built with (3E592F) in player group 13.
  const auto character = [&](int32_t number) {
    uint32_t id[2]{};
    reinterpret_cast<void*(__fastcall*)(void*, int, int)>(at(0x4e7c90))(id, 13, number);
    return id[1];
  };
  int in_table = -1, left_out = -1;
  for (int i = 1; i < 4; ++i) {
    const bool kept = arrive(i, i + 1) == i + 1;
    Check(ReadI32(row(i) + 0xd4) == i + 1, "the row always gets the number");
    (kept ? in_table : left_out) = i;
    put(row(i), 0xd4, i + 1);
  }
  Check(in_table > 0 && left_out > 0, "native: one returning member keeps -1");
  Check(arrive(left_out, left_out + 1) == -1 && character(-1) == 0x3ffff, "native: character id 3ffff");
  const int32_t renumbered = arrive(in_table, 6);
  Check(renumbered == -1, "native: a changed number is refused too");
  put(row(in_table), 0xd4, in_table + 1);

  Check(InstallRejoinNumberHook(), "hook installs on the real call");
  for (int i = 1; i < 4; ++i) {
    Check(arrive(i, i + 1) == i + 1, "fixed: every returning member is numbered");
    Check(character(i + 1) == uint32_t(13 << 11 | (i + 1)), "fixed: character id is a player id");
  }
  Check(arrive(in_table, 6) == 6, "fixed: a changed number is taken");
  put(row(in_table), 0xd4, in_table + 1);
  Check(arrive(left_out, 1) == -1 && ReadI32(row(left_out) + 0xd4) == -1, "a number in use stays refused");
  Check(arrive(left_out, 0) == -1 && arrive(left_out, 0x270e) == -1, "a number out of range stays refused");
  put(row(left_out), 0xe5, uint8_t(1));
  Check(arrive(left_out, left_out + 1) == -1, "a row being removed stays refused");
  put(row(left_out), 0xe5, uint8_t(0));
  Check(!RejoinNumberMatchesRow(nullptr, 2) && !RejoinNumberMatchesRow(rows, 1), "no row, or this player: refused");

  RemoveInlineHook(g_hooks[193]);
  Check(arrive(left_out, left_out + 1) == -1, "unload restores the native call");
  g_game_base = 0;
  std::printf("REJOIN_NUMBER_PASS tableEntries=3 leftOut=%d\n", left_out);
}
