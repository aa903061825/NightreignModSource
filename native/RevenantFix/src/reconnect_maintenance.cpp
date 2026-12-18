#include "core.hpp"

// Read by the launcher from the PE export table. The launcher never loads the
// DLL to discover support; invoking DllMain outside the game is unsafe.
extern "C" __declspec(dllexport) unsigned RevenantFixLoggingContractV1() {
  return 1;
}

namespace revenantfix::internal {
namespace {
SRWLOCK rf_transport_lock = SRWLOCK_INIT;
SRWLOCK rf_invite_retry_lock = SRWLOCK_INIT;
struct RfInviteRetry {
  BhrcNativeExpeditionAuthorityState previous{};
  BhrcNativeExpeditionAuthorityState committed{};
  BhrcInviteRetryDiagnostics status{};
  uint64_t started_ms = 0;
  uint64_t transport_generation = 0;
  bool in_flight = false;
};
RfInviteRetry rf_invite_retry{};
uint64_t rf_invite_serial = 0;
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
BhrcInviteAttemptTestFn rf_test_invite_attempt = nullptr;
bool (*rf_test_invite_live)() = nullptr;
uint64_t (*rf_test_invite_clock)() = nullptr;
#endif
uint64_t RfRetryClock() {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  if (rf_test_invite_clock) return rf_test_invite_clock();
#endif
  return GetTickCount64();
}
bool RfSameAuthority(const BhrcNativeExpeditionAuthorityState& a,
                     const BhrcNativeExpeditionAuthorityState& b) {
  return a.valid && b.valid && a.commit_seq == b.commit_seq &&
      a.master_lobby_id == b.master_lobby_id && a.lobby_id == b.lobby_id &&
      a.owner_steam_id == b.owner_steam_id && a.local_steam_id == b.local_steam_id &&
      a.native_manager == b.native_manager && a.manager_id == b.manager_id;
}
bool RfInviteAuthorityLive(const BhrcNativeExpeditionAuthorityState& expected,
                           uint64_t transport_generation) {
  const auto authority = SnapshotNativeExpeditionAuthority();
  const auto transport = SnapshotNrscSteamControlState();
  if (transport.generation != transport_generation ||
      !RfSameAuthority(authority, expected) ||
      expected.local_steam_id == 0 || expected.local_steam_id != expected.owner_steam_id ||
      transport.current_master_lobby_id != expected.master_lobby_id ||
      transport.local_steam_id != expected.local_steam_id ||
      transport.owner_steam_id != expected.owner_steam_id) return false;
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  if (rf_test_invite_live) return rf_test_invite_live();
#endif
  void* session = ReadGameGlobalPtr(kNetModeManagerPtrRva);
  const uint32_t manager_id = session ? ReadU32(static_cast<uint8_t*>(session) + 0x08, 0) : 0;
  const auto lookup = ReadBhrcNativeManagerRegistry(session, manager_id);
  const auto descriptor = ReadCommittedNativeExpeditionDescriptor();
  return session && !lookup.read_fault && manager_id == expected.manager_id &&
      lookup.manager && lookup.manager == expected.native_manager &&
      ReadU32(static_cast<uint8_t*>(lookup.manager) + 0x698, 0) == expected.manager_id &&
      ReadU32(static_cast<uint8_t*>(lookup.manager) + 0x69c, 0xffffffffu) == 2 &&
      ReadU64(static_cast<uint8_t*>(lookup.manager) + 0x870, 0) == expected.lobby_id &&
      RvaOf(reinterpret_cast<const void*>(ReadU64(lookup.manager, 0))) == kNativeSteamLobbyManagerVtableRva &&
      descriptor.valid && descriptor.lobby_id == expected.lobby_id;
}
}  // namespace

NrscSteamControlRuntimeState SnapshotNrscSteamControlState() {
  AcquireSRWLockShared(&rf_transport_lock);
  const auto snapshot = g_nrsc_steam_control_state;
  ReleaseSRWLockShared(&rf_transport_lock);
  return snapshot;
}

void PublishNrscLobbySnapshot(uint64_t master, uint64_t owner, uint64_t local,
    uint64_t observed, void* scan, void* matchmaking) {
  AcquireSRWLockExclusive(&rf_transport_lock);
  auto& s = g_nrsc_steam_control_state;
  const bool account_changed = local && s.local_steam_id && local != s.local_steam_id;
  if (account_changed) {
    s.last_master_lobby_id = 0;
    s.last_owner_steam_id = 0;
    s.expedition_lobby_id = 0;
    s.last_observed_lobby_id = 0;
  }
  if (s.current_master_lobby_id != master || account_changed) ++s.generation;
  // Zero current A denotes a disconnect; retain the *paired* last A/B for
  // reconnect. A different nonzero A must not inherit the old B or owner.
  if (master && master != s.last_master_lobby_id) {
    s.last_master_lobby_id = master;
    s.last_owner_steam_id = 0;
    s.expedition_lobby_id = 0;
    s.last_observed_lobby_id = 0;
  }
  s.current_master_lobby_id = master;
  s.owner_steam_id = master ? owner : 0;
  if (master && owner && !s.last_owner_steam_id) s.last_owner_steam_id = owner;
  if (local) s.local_steam_id = local;
  if (observed) s.last_observed_lobby_id = observed;
  if (scan) s.scan_context = scan;
  if (matchmaking) s.steam_matchmaking = matchmaking;
  s.last_seen_ms = GetTickCount();
  ++s.revision;
  ReleaseSRWLockExclusive(&rf_transport_lock);
}
void PublishNrscMatchmaking(void* matchmaking) {
  if (!matchmaking) return;
  AcquireSRWLockExclusive(&rf_transport_lock);
  g_nrsc_steam_control_state.steam_matchmaking = matchmaking;
  ReleaseSRWLockExclusive(&rf_transport_lock);
}
void PublishNrscMemberContext(void* context) {
  AcquireSRWLockExclusive(&rf_transport_lock);
  g_nrsc_steam_control_state.member_context = context;
  ReleaseSRWLockExclusive(&rf_transport_lock);
}
bool CommitNrscSteamOwner(uint64_t master, uint64_t generation,
    uint64_t revision, uint64_t owner, NrscSteamControlRuntimeState* before) {
  if (!owner || !master || !before) return false;
  AcquireSRWLockExclusive(&rf_transport_lock);
  auto& s = g_nrsc_steam_control_state;
  const bool current = s.current_master_lobby_id == master &&
      s.generation == generation && s.revision == revision;
  if (current) {
    *before = s;
    s.owner_steam_id = owner;
    s.last_owner_steam_id = owner;
    ++s.revision;
  }
  ReleaseSRWLockExclusive(&rf_transport_lock);
  return current;
}
void PublishNrscExpedition(uint64_t master, uint64_t expedition) {
  AcquireSRWLockExclusive(&rf_transport_lock);
  auto& s = g_nrsc_steam_control_state;
  if (master && (s.current_master_lobby_id == master ||
      (!s.current_master_lobby_id && s.last_master_lobby_id == master))) {
    s.expedition_lobby_id = expedition;
    ++s.revision;
  }
  ReleaseSRWLockExclusive(&rf_transport_lock);
}
void RetireNrscExpedition(uint64_t master, uint64_t expedition) {
  AcquireSRWLockExclusive(&rf_transport_lock);
  auto& s = g_nrsc_steam_control_state;
  if (s.last_master_lobby_id == master && s.expedition_lobby_id == expedition) {
    s.expedition_lobby_id = 0;
    ++s.revision;
  }
  ReleaseSRWLockExclusive(&rf_transport_lock);
}

BhrcInviteRetryDiagnostics SnapshotBhrcInviteRetryDiagnostics() {
  AcquireSRWLockShared(&rf_invite_retry_lock);
  const auto result = rf_invite_retry.status;
  ReleaseSRWLockShared(&rf_invite_retry_lock);
  return result;
}
bool ReopenBhrcMasterLobbyInvitationsAfterHostMigration(
    const BhrcNativeExpeditionAuthorityState& previous,
    const BhrcNativeExpeditionAuthorityState& committed) {
  const bool became_host = previous.valid && committed.valid &&
      previous.master_lobby_id == committed.master_lobby_id &&
      previous.lobby_id == committed.lobby_id && previous.local_steam_id == committed.local_steam_id &&
      previous.owner_steam_id != committed.owner_steam_id &&
      previous.local_steam_id != previous.owner_steam_id &&
      committed.local_steam_id && committed.local_steam_id == committed.owner_steam_id;
  if (!became_host) return false;
  const auto transport = SnapshotNrscSteamControlState();
  const auto now = RfRetryClock();
  AcquireSRWLockExclusive(&rf_invite_retry_lock);
  // Repeated authority observations must not reset attempts or extend the
  // deadline. Keep a terminal ticket until a genuinely new authority arrives.
  if (!RfSameAuthority(rf_invite_retry.committed, committed)) {
    rf_invite_retry = {};
    rf_invite_retry.previous = previous;
    rf_invite_retry.committed = committed;
    rf_invite_retry.started_ms = now;
    rf_invite_retry.transport_generation = transport.generation;
    rf_invite_retry.status.serial = ++rf_invite_serial;
    rf_invite_retry.status.pending = true;
    rf_invite_retry.status.next_attempt_ms = now;
  }
  ReleaseSRWLockExclusive(&rf_invite_retry_lock);
  return AdvanceBhrcInviteReopenRetry();
}

bool AdvanceBhrcInviteReopenRetry() {
  const auto now = RfRetryClock();
  RfInviteRetry ticket{};
  AcquireSRWLockExclusive(&rf_invite_retry_lock);
  if (!rf_invite_retry.status.pending || rf_invite_retry.in_flight ||
      now < rf_invite_retry.status.next_attempt_ms) {
    const bool done = rf_invite_retry.status.completed;
    ReleaseSRWLockExclusive(&rf_invite_retry_lock);
    return done;
  }
  const bool expired = now < rf_invite_retry.started_ms ||
      now - rf_invite_retry.started_ms >= 30000 || rf_invite_retry.status.attempts >= 6;
  if (expired) {
    rf_invite_retry.status.pending = false;
    rf_invite_retry.status.exhausted = true;
    ReleaseSRWLockExclusive(&rf_invite_retry_lock);
    LogWarn("BHRC invite_reopen_retry outcome=exhausted reason=deadline_or_attempt_limit");
    return false;
  }
  rf_invite_retry.in_flight = true;
  ticket = rf_invite_retry;
  ReleaseSRWLockExclusive(&rf_invite_retry_lock);

  const bool live = g_config.enable_nrsc_steam_control && RfInviteAuthorityLive(ticket.committed, ticket.transport_generation);
  bool reopened = false;
  if (live) {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
    if (rf_test_invite_attempt) reopened = rf_test_invite_attempt(ticket.previous, ticket.committed);
    else
#endif
    reopened = TryReopenBhrcMasterLobbyInvitationsOnce(ticket.previous, ticket.committed);
  }
  // Steam can re-enter callbacks. Reject an old completion after a room,
  // authority, owner, or native-B lifetime change rather than leasing it.
  const bool still_live = live && RfInviteAuthorityLive(ticket.committed, ticket.transport_generation);
  bool arm_lease = false;
  AcquireSRWLockExclusive(&rf_invite_retry_lock);
  if (rf_invite_retry.status.serial == ticket.status.serial) {
    auto& current = rf_invite_retry;
    current.in_flight = false;
    if (live) ++current.status.attempts;
    if (!still_live) {
      current.status.pending = false;
      current.status.cancelled = true;
    } else if (reopened) {
      current.status.pending = false;
      current.status.completed = true;
      arm_lease = true;
    } else if (current.status.attempts >= 6) {
      current.status.pending = false;
      current.status.exhausted = true;
    } else {
      const uint64_t delay = 1000ull << (current.status.attempts - 1);
      current.status.next_attempt_ms = now + (delay < 8000 ? delay : 8000);
    }
    ticket = current;
  }
  ReleaseSRWLockExclusive(&rf_invite_retry_lock);
  if (arm_lease) ArmBhrcMigratedMasterLeaveLease(ticket.previous, ticket.committed);
  Log("BHRC invite_reopen_retry outcome=%s serial=%llu attempts=%u pending=%d nextMs=%llu nativeStateMutation=0",
      arm_lease ? "opened" : (!still_live ? "cancelled" : (ticket.status.exhausted ? "exhausted" : "retry_pending")),
      static_cast<unsigned long long>(ticket.status.serial), ticket.status.attempts,
      ticket.status.pending ? 1 : 0,
      static_cast<unsigned long long>(ticket.status.next_attempt_ms));
  return arm_lease;
}
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void ConfigureBhrcInviteRetryTestHooks(BhrcInviteAttemptTestFn attempt,
    bool (*live)(), uint64_t (*clock)()) {
  rf_test_invite_attempt = attempt;
  rf_test_invite_live = live;
  rf_test_invite_clock = clock;
  AcquireSRWLockExclusive(&rf_invite_retry_lock);
  rf_invite_retry = {};
  ReleaseSRWLockExclusive(&rf_invite_retry_lock);
}
#endif
}  // namespace revenantfix::internal
