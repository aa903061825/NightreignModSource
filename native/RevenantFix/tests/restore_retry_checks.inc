// Exercise the production probe, chunk, ticket, replay and final admission predicate.
// Private storage stands in for the game's registered B, world and local record.
static void TestRestoreRetry() {
  using Trigger = BhrcExpeditionProbeTrigger;
  using Stage = BhrcExpeditionProbeStage;
  constexpr uint64_t self = 9, host = 7, master = 100, expedition = 500;
  PublishNrscLobbySnapshot(master, host, self);
  static uint8_t globals[0x30000];
  g_game_base = reinterpret_cast<uintptr_t>(globals) - kPlayerGameDataManagerGlobalPtrRva;
  auto& p = g_bhrc_expedition_probe;
  auto& ticket = g_bhrc_full_pgd_restore_ticket;
  auto arm = [&](Trigger trigger, bool observer = false, uint64_t b = 500) {
    Check(ArmBhrcExpeditionProbe(trigger, master, b, host, self, 231, 0x84edd19e,
          "offline", true, 0, observer, false, false), "arm returning probe");
  };
  auto authorize = [&]() {
    p.stage = Stage::AuthorizedReturning;
    p.host_phase = BhrcExpeditionHostPhase::RunningExpedition;
    p.membership = BhrcExpeditionMembership::ReturningSameB;
    p.authority_commit_seq = 18;
    p.manager_id = 5;
    ArmBhrcFullPgdRestoreGate(p);
  };
  auto packet = std::make_unique<RevenantFixFullPgdChunkPacket>();
  auto& body = *packet;
  body.header.target_steam_id = body.owner_steam_id = self;
  body.header.lobby_id = body.master_lobby_id = master;
  body.expedition_lobby_id = expedition;
  body.authority_commit_seq = 18;
  body.client_generation = 231;
  body.codec_version = 308;
  body.snapshot_revision = 580;
  body.purpose = static_cast<uint16_t>(BhrcFullPgdTransferPurpose::RestoreDelivery);
  body.chunk_count = 1;
  body.chunk_size = body.total_size = 126000;
  body.payload[0] = 17;
  body.chunk_hash32 = body.total_hash32 = BhrcFnv1a32(body.payload, body.total_size);
  auto receive = [&](uint32_t nonce) {
    body.request_nonce = nonce;
    HandleRevenantFixFullPgdChunk(host, body);
  };
  auto expire = [&]() {
    Check(p.full_pgd_restore_started_tick_ms != 0, "verified handoff opened a window");
    p.full_pgd_restore_started_tick_ms = GetTickCount64() - 87156;
    ExpireBhrcFullPgdRestoreWindowMainThread();
    Check(p.full_pgd_restore_expired, "window retired");
  };
  static uint8_t manager[0x900], op[0x60], root[0x20], holder[8];
  auto put = [](uint8_t* base, size_t offset, auto v) { std::memcpy(base + offset, &v, sizeof(v)); };
  put(manager, 0x18, &holder[0]); put(manager, 0x20, 1ull); put(holder, 0, &root[0]);
  put(root, 0x10, &op[0]); put(op, 0x40, &expedition); put(op, 0x48, 8u);
  put(manager, 0x870, expedition);
  auto submit = [&](uint32_t id) {
    put(manager, 0, g_game_base + kNativeSteamLobbyManagerVtableRva);
    put(manager, 0x698, id); put(manager, 0x69c, 4u);
    auto m = ReadBhrcNativeJoinOwnershipSnapshot(manager);
    m.operation_token = 42;
    ObserveNativeExpeditionSubmitEvidence(kNativeOperationExplicitPayloadCallerReturnRva,
        expedition, 8, 42, manager, m);
  };
  g_native_join_lobby_leave = [](void*) {};
  arm(Trigger::StartupPreviousSession); authorize();
  MarkBhrcExpeditionProbeHandedOff("offline");
  const auto first = p.request_nonce;
  submit(6); receive(first);
  Check(ticket.valid && !ticket.failed, "initial pinned body present");
  HookNativeJoinLobbyLeave(manager);
  Check(p.full_pgd_restore_join_failed, "failed native leave observed");
  expire();
  receive(first);
  Check(ticket.cancel_pending && ticket.failed && p.full_pgd_restore_expired,
        "late body cannot restart expired attempt");
  submit(7); receive(first);
  Check(ticket.valid && !ticket.failed && !ticket.cancel_pending &&
        g_bhrc_full_pgd_restore_payload[0] == 17, "same nonce new native attempt accepts identical retry");
  HookNativeJoinLobbyLeave(manager);
  expire();
  arm(Trigger::FriendJoin, true);  // A full, observer timed out, second LobbyEnter
  p.stage = Stage::TimedOut;
  arm(Trigger::FriendJoin, true);
  arm(Trigger::FriendJoin); authorize();
  const auto active = p.request_nonce;
  receive(first);
  Check(ticket.request_nonce != active, "old nonce rejected");
  receive(active);
  Check(ticket.request_nonce == active && !ticket.failed && !p.full_pgd_restore_started_tick_ms,
        "new pinned body before handoff does not start clock");
  Check(CommitBhrcActivePreviousSessionOwnerHandoff(active), "new native handoff");
  const auto start = p.full_pgd_restore_started_tick_ms;
  submit(10); receive(active);
  Check(start && start == p.full_pgd_restore_started_tick_ms && !p.full_pgd_restore_expired,
        "retry owns one live deadline");
  auto authority = Authority(18);
  authority.local_steam_id = self; authority.manager_id = 10; authority.native_manager = manager;
  g_bhrc_native_expedition_authority = authority;
  ReconcileBhrcFullPgdAuthorityGeneration({}, authority);
  Check(ticket.local_manager_id == 10 && ticket.native_manager == manager, "pinned to successful B");
  static uint8_t session[0x100], network[0xb00], registry[8], record[kNetPeerRecordSize];
  static uint8_t data[0x200], descriptor[0x60], pgd[0x800], world[0x17500], player[0x200], controller[0x20], saved[96 * 8];
  put(globals, 0, &data[0]);
  put(globals, kWorldChrManPtrRva - kPlayerGameDataManagerGlobalPtrRva, &world[0]);
  put(globals, kNetModeManagerPtrRva - kPlayerGameDataManagerGlobalPtrRva, &session[0]);
  put(session, 8, 10u); put(session, 0x60, &network[0]); put(session, 0x78, &record[0]);
  put(session, 0x80, record + sizeof(record)); put(record, 0x10, self);
  put(record, 0xc0, 1ull); put(record, 0xc8, 1ull); record[0xe1] = 1;
  Check(IsBhrcLocalSessionRecordLive(record) && !IsBhrcLocalSessionRecordLive(nullptr), "own row lives without a transport");
  record[0xe1] = 0; Check(!IsBhrcLocalSessionRecordLive(record), "a teammate's row is not the own one"); record[0xe1] = 1;
  record[0xe5] = 1; Check(!IsBhrcLocalSessionRecordLive(record), "own row on its way out"); record[0xe5] = 0;
  put(record, 0xc8, 0ull); Check(!IsBhrcLocalSessionRecordLive(record), "own row without a provider"); put(record, 0xc8, 1ull);
  put(record, 0xd4, 5); put(pgd, 8, 5);  // the number of this session; the saved body has 2
  put(network, 0x938, &registry[0]); put(network, 0x940, 1u); put(network, 0x944, 1u);
  put(registry, 0, &manager[0]); put(manager, 0, g_game_base + kNativeSteamLobbyManagerVtableRva);
  put(manager, 0x69c, 2u); put(data, 8, &pgd[0]); put(data, 0x150, &descriptor[0]); data[0x158] = 1;
  put(descriptor, 0x40, &expedition); put(descriptor, 0x48, &expedition + 1); put(descriptor, 0x50, &expedition + 1);
  put(world, 0x174e8, &player[0]); put(player, 0x190, &controller[0]); put(controller, 0x10, &player[0]);
  std::memset(saved, 0xff, sizeof(saved)); put(pgd, 0x700, &saved[0]);
  auto& phase = g_bhrc_expedition_world_phase;
  phase.authority_commit_seq = phase.last_local_base_authority_seq = 18;
  phase.last_local_base_world_chr_man = world; phase.local_base_registration_seq = 1;
  phase.last_local_base_registration_tick_ms = GetTickCount64() - 2000;
  static int calls = 0;
  g_player_game_data_codec_version = []() { return 308u; };
  g_native_read_stream_init = [](void* stream, const void* src, uint64_t) { std::memcpy(stream, src, 1); };
  g_native_read_stream_destroy = [](void*) {};
  g_player_game_data_full_deserialize = [](void* target, void* reader, uint32_t) -> uint8_t {
    ++calls;
    const int old_number = 2;
    std::memcpy(static_cast<uint8_t*>(target) + 8, &old_number, 4);
    return target == pgd && *static_cast<uint8_t*>(reader) == 17;
  };
  static int refresh_number = 0;
  g_player_game_data_post_load_refresh = g_player_game_data_post_load_rebuild = [](void* target) {
    std::memcpy(&refresh_number, static_cast<uint8_t*>(target) + 8, 4);
  };
  TryApplyBhrcFullPgdRestoreMainThread(false);
  Check(ticket.ready_player_game_data == pgd, "native local record and target matched");
  ticket.ready_since_tick_ms -= 2000;
  TryApplyBhrcFullPgdRestoreMainThread(false);
  Check(refresh_number == 5 && ReadI32(pgd + 8) == 5, "seed keeps this session's player number");
  Check(ticket.applied && !IsBhrcFullPgdFinalRestoreAppliedForProbe(p), "seed alone cannot pass final gate");
  refresh_number = 0;
  TryApplyBhrcFullPgdRestoreMainThread(true);
  Check(calls == 2 && p.full_pgd_restore_finished && IsBhrcFullPgdFinalRestoreAppliedForProbe(p),
        "final_pgd_validation passed on same native world");
  Check(refresh_number == 5 && ReadI32(pgd + 8) == 5, "final pass keeps this session's player number");
  ++phase.local_base_registration_seq;
  Check(!IsBhrcFullPgdFinalRestoreAppliedForProbe(p), "another registration fails final gate");
  receive(active); arm(Trigger::FriendJoin);
  Check(p.full_pgd_restore_finished && p.full_pgd_restore_started_tick_ms == start && calls == 2,
        "completed generation stays closed on rearm");

  // Independent live B without a body: neither a nonce nor unknown B nor a late packet rolls time.
  p.full_pgd_restore_finished = false; ticket = {}; g_bhrc_full_pgd_restore_gate = {};
  authorize(); expire();
  const auto closed = p.full_pgd_restore_started_tick_ms;
  arm(Trigger::FriendJoin, false, 0); arm(Trigger::FriendJoin); authorize();
  Check(CommitBhrcActivePreviousSessionOwnerHandoff(p.request_nonce), "repeat same live owner");
  receive(p.request_nonce);
  Check(!ticket.valid && p.full_pgd_restore_expired && p.full_pgd_restore_started_tick_ms == closed,
        "same native attempt rejects late data after requery");
}
