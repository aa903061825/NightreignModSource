// Included inside the existing fixture's namespace. Uses the real production
// persistence and retry functions; only Steam/native liveness is simulated.
bool FakeInviteLeaveAndReturn(const BhrcNativeExpeditionAuthorityState&,
                             const BhrcNativeExpeditionAuthorityState& current) {
  ++invite_calls;
  PublishNrscLobbySnapshot(0, 0, current.local_steam_id);
  PublishNrscLobbySnapshot(current.master_lobby_id, current.owner_steam_id,
                          current.local_steam_id);
  return true;
}
void TestReconnectPersistenceSafety(const std::filesystem::path& dir) {
  const auto path = (dir / L"RevenantFixReconnect.ini").wstring();
  PublishNrscLobbySnapshot(100, 7, 7);
  PublishNrscExpedition(100, 500);
  PersistNrscSteamControlState("safety_live");
  Check(LoadPersistedExpeditionLobbyId() == 500, "active expedition persists");
  RetireNrscExpedition(100, 500);
  PersistNrscSteamControlState("safety_retired");
  Check(LoadPersistedExpeditionLobbyId() == 500,
        "local manager teardown retains the existing reconnect disk fallback");
  PublishNrscExpedition(100, 500);
  PersistNrscSteamControlState("safety_old_account");
  PublishNrscLobbySnapshot(100, 0, 8);
  PersistNrscSteamControlState("safety_account_changed");
  Check(LoadPersistedExpeditionLobbyId() == 0 &&
        ReadIniU64(path.c_str(), L"Transport", L"ownerSteamId", 999) == 0,
        "same-room account switch clears previous account tuple");
}
void TestReconnectRetrySafety() {
  auto current = Authority();
  auto previous = current; previous.owner_steam_id = 9;
  ResetRetry(current);
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  PublishNrscLobbySnapshot(0, 0, current.local_steam_id);
  PublishNrscLobbySnapshot(100, 7, 7);
  fake_now += 1000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1 &&
        SnapshotBhrcInviteRetryDiagnostics().cancelled,
        "leave/rejoin same room invalidates old retry generation");
  Check(!g_bhrc_migrated_master_leave_lease.valid,
        "stale same-room retry cannot create a leave lease");

  ResetRetry(current);
  ConfigureBhrcInviteRetryTestHooks(FakeInviteLeaveAndReturn, FakeLive, FakeClock);
  Check(!ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current),
        "same-room reentrant completion rejected after transport generation change");
  Check(!g_bhrc_migrated_master_leave_lease.valid &&
        SnapshotBhrcInviteRetryDiagnostics().cancelled,
        "reentrant leave/return does not lease the replacement session");
  ConfigureBhrcInviteRetryTestHooks(nullptr, nullptr, nullptr);
}
void TestReconnectSafety(const std::filesystem::path& dir) {
  TestReconnectPersistenceSafety(dir);
  TestReconnectRetrySafety();
}
