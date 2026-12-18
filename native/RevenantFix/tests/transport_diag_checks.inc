void TestTransportDiagnostics(const std::filesystem::path& dir) {
  using namespace transport_diag;
  constexpr uint64_t peer = 0x0110000100000042ull, local = 0x0110000100000011ull;
  // Reserve address space only. Populate two pages of synthetic frame / call fixtures.
  auto* image = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x27c6000, MEM_RESERVE, PAGE_NOACCESS));
  Check(image && VirtualAlloc(image + 0xdf5000, 4096, MEM_COMMIT, PAGE_READWRITE) &&
        VirtualAlloc(image + 0x27c5000, 4096, MEM_COMMIT, PAGE_READWRITE), "fixture pages");
  g_game_base = reinterpret_cast<uintptr_t>(image);
  std::memcpy(image + 0xdf5048, "\x48\x8b\x42\x10\x48\x89\x44\x24\x28", 9);
  std::memcpy(image + 0xdf5174, "\x48\x8b\x44\x24\x28\x48\x89\x44\x24\x20", 10);
  std::memcpy(image + 0xdf51d3, "\x4c\x8b\x83\xd8\0\0\0\x48\x8b\x56\x08\x48\x8b\xc8\xe8\x1a\x8b\xcf\xff", 19);
  constexpr char rx[] = "\x48\xb8\0\0\0\0\x05\x20\0\x80\x48\x89\x83\0\x02\0\0\x48\x8b\xcb\xe8\x38\xf4\xff\xff";
  std::memcpy(image + 0x27c5d9f, rx, sizeof(rx)-1);
  Install();
  Check(!g_hooks[177].target && !Admission(Authority(), peer).text[0], "disabled means no probes or reads");
  g_config.enable_logging = true;
  const auto path = dir / L"transport.log";
  g_log = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  Check(g_log != INVALID_HANDLE_VALUE, "open diagnostic fixture");
  Install();
  Check(!g_hooks[176].target && g_hooks[177].target == image + 0x27c5db3 &&
        !g_hooks[178].target, "independent context checks");
  RemoveInlineHook(g_hooks[177]);
  Check(!std::memcmp(image + 0x27c5d9f, rx, sizeof(rx)-1), "restore exact call");
  uint64_t frame[7]{};
  frame[5] = frame[6] = peer;
  Check(RemovalSteamId(0xdf51e6, frame) == peer && !RemovalSteamId(0xdf51e7, frame), "verified removal frame only");
  frame[5]++;
  Check(!RemovalSteamId(0xdf51e6, frame), "reject inconsistent key copies");

  PublishNrscLobbySnapshot(100, local, local);
  auto a = Authority();
  uint8_t manager[0x900]{}, provider[0x200]{}, clock[0xa40]{}, pool[0x260]{}, conn[0x210]{}, twin[0x210]{};
  auto put = [](uint8_t* p, size_t offset, auto value) { std::memcpy(p + offset, &value, sizeof(value)); };
  a.native_manager = manager;
  put(manager, 0, g_game_base + kNativeSteamLobbyManagerVtableRva);
  put(manager, 0x698, a.manager_id);
  put(manager, 0x870, a.lobby_id);
  put(manager, 0x6b0, provider);
  put(clock, 0xa30, 100000ull);
  put(clock, 0x28, 5000u);
  put(clock, 0x24, 20000u);
  put(conn, 0, g_game_base + 0x32d5ed8);
  put(conn, 8, clock);
  put(conn, 0x50, pool);
  put(conn, 0x58, pool);
  put(conn, 0x78, 6);
  put(conn, 0x120, 65534);
  put(conn, 0x128, 99000ull);
  put(conn, 0x130, 2);
  put(conn, 0x160, 15000ull);
  put(conn, 0x1b0, 120000ull);
  put(conn, 0x1c8, clock);
  put(conn, 0x1d0, clock);
  put(conn, 0x200, 0x8114000100000001ull);
  auto has = [&](const char* token) { return std::strstr(Admission(a, peer).text, token) != nullptr; };
  for (bool async : {false, true}) {
    const size_t stride = async ? 0x130 : 0x118, key = async ? 0x128 : 0x110, link = async ? 0x100 : 0xf8;
    put(provider, 0, g_game_base + (async ? 0x32d4e30 : 0x32d4d80));
    put(provider, async ? 0x188 : 0xd0, pool);
    put(provider, 0x78, 1);
    put(pool, 0, g_game_base + (async ? 0x32d5250 : 0x32d5050));
    put(pool, 0x18, provider);
    put(pool, 0x30, g_game_base + 0x2596cd0);
    put(pool, key, peer);
    put(pool, link, conn);
    put(conn, 0x30, g_game_base + (async ? 0x27ba7d0 : 0x27b8f30));
    Check(has("oldConn=1 matches=1") && has("seqBase=65534 expectedSeq=0 receivedSeq=-1") &&
          has("ageMs=90000 lastRxMs=0 seqAgeMs=1000"), "verified Steam pool, wrap, native timers");
    put(pool, key, peer + 1);
    Check(has("oldConn=0 matches=0 conn=-1"), "other Steam account");
    put(pool, key, peer);
    put(provider, 0x78, 2);
    std::memcpy(pool + stride, pool, stride);
    std::memcpy(twin, conn, sizeof(conn));
    put(twin, 0x50, pool + stride);
    put(twin, 0x58, pool + stride);
    put(pool + stride, link, twin);
    Check(has("oldConn=1 matches=2 conn=-1"), "duplicate connections do not select one");
    put(provider, 0x78, 1);
  }
  put(clock, 0x24, 0u);
  Check(has("lastRxMs=-1"), "disabled timer");
  put(manager, 0x870, a.lobby_id + 1);
  Check(has("oldConn=-1"), "stale B owner is unknown");
  TestEvent(Event::Window5, conn);
  put(conn, 0x78, 7);
  TestEvent(Event::Window5, conn);
  for (int i = 0; i < 35; ++i) TestEvent(Event::Send6, conn);
  TestEvent(Event::Receive6, conn);
  put(pool, 0x128, peer + 1);
  TestEvent(Event::Send6, conn);
  put(conn, 8, uintptr_t{1});  // unreadable clock, peer and reason still available
  TestEvent(Event::Receive6, conn);
  put(conn, 8, clock);
  TestEvent(Event::Receive6, conn);
  CloseTestLog();
  const auto output = Text(path);
  auto occurrences = [&](const std::string& token) {
    size_t count = 0;
    for (size_t pos = 0; (pos = output.find(token, pos)) != std::string::npos; pos += token.size()) ++count;
    return count;
  };
  Check(occurrences("edge=window5") == 1 && occurrences("reason=8000200900000000") == 1 &&
        occurrences("receivedSeq=2 close200=8114000100000001") == 1, "pre-advance and sticky reason");
  Check(occurrences("edge=send6") == 31 && occurrences("steamId=0110000100000043") == 2 &&
        occurrences("edge=recv6") == 2 && occurrences("diagnostic_disabled") == 1 &&
        occurrences("close200=8114000100000001 ageMs=-1 lastRxMs=-1 seqAgeMs=-1") == 1,
        "independent throttling and fault isolation");
  VirtualFree(image, 0, MEM_RELEASE);
  g_game_base = 0;
}
