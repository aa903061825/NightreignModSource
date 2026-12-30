// Offline production-function regression checks. No game/Steam DLL is loaded.
#include "../src/core.hpp"
#include "../src/menu_equipment_rows.hpp"
#include "../src/transport_diag.hpp"
#include "../src/pair_relink.hpp"
#include "../src/session_loss_trace.hpp"
#include "../src/stale_match.hpp"
#include "../src/expedition_solo.hpp"
#include "../src/log.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>
#include <atomic>
#include <string>
#include <vector>
#include <memory>

namespace revenantfix::internal { void ExpireBhrcFullPgdRestoreWindowMainThread(); }
using namespace revenantfix::internal;
namespace {
unsigned rf_checks = 0;
void Check(bool ok, const char* label) {
  ++rf_checks;
  if (!ok) { std::fprintf(stderr, "RF_MAINTENANCE_FAIL check=%u %s\n", rf_checks, label); std::abort(); }
}
std::string Text(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void CloseTestLog() {
  DrainLogQueue();
  EnterCriticalSection(&g_log_lock);
  if (g_log != INVALID_HANDLE_VALUE) { FlushFileBuffers(g_log); CloseHandle(g_log); g_log = INVALID_HANDLE_VALUE; }
  LeaveCriticalSection(&g_log_lock);
}
uint64_t fake_now = 100000;
unsigned invite_calls = 0;
unsigned failures_before_success = 2;
bool native_live = true;
bool change_room_inside_callback = false;
uint64_t FakeClock() { return fake_now; }
bool FakeLive() { return native_live; }
bool FakeInvite(const BhrcNativeExpeditionAuthorityState&, const BhrcNativeExpeditionAuthorityState&) {
  ++invite_calls;
  if (change_room_inside_callback) PublishNrscLobbySnapshot(900, 42, 7);
  return invite_calls > failures_before_success;
}
uint64_t fake_b_owner = 0;
unsigned joinable_calls = 0;
uint64_t joinable_lobby = 0;
bool joinable_value = false;
void __fastcall FakeGetLobbyOwner(void*, uint64_t* owner, uint64_t) { *owner = fake_b_owner; }
bool __fastcall FakeSetLobbyJoinable(void*, uint64_t lobby, bool joinable) {
  ++joinable_calls; joinable_lobby = lobby; joinable_value = joinable; return true;
}
BhrcNativeExpeditionAuthorityState Authority(uint64_t generation = 7) {
  BhrcNativeExpeditionAuthorityState a{};
  a.valid = true; a.commit_seq = generation; a.master_lobby_id = 100; a.lobby_id = 500;
  a.owner_steam_id = 7; a.local_steam_id = 7;
  a.native_manager = reinterpret_cast<void*>(0x12340000); a.manager_id = 8;
  return a;
}
void ResetRetry(const BhrcNativeExpeditionAuthorityState& authority) {
  fake_now = 100000; invite_calls = 0; failures_before_success = 2;
  native_live = true; change_room_inside_callback = false;
  g_bhrc_native_expedition_authority = authority;
  g_bhrc_migrated_master_leave_lease = {};
  PublishNrscLobbySnapshot(authority.master_lobby_id, authority.owner_steam_id, authority.local_steam_id);
  ConfigureBhrcInviteRetryTestHooks(FakeInvite, FakeLive, FakeClock);
}
bool StoreTestBody(uint64_t owner, uint64_t b, uint64_t seq, uint64_t revision, uint8_t fill) {
  static uint8_t body[kBhrcFullPgdMinPayloadSize];
  std::memset(body, fill, sizeof(body));
  return StoreBhrcFullPgdHotSnapshot(owner, 100, b, seq, 308, revision, body, sizeof(body),
      BhrcFnv1a32(body, sizeof(body)), false, "test", nullptr);
}
uint64_t BodyRevision(uint64_t owner, uint64_t b, uint64_t seq) {
  for (const auto& s : g_bhrc_full_pgd_hot_snapshots)
    if (s.valid && s.owner_steam_id == owner && s.master_lobby_id == 100 && s.expedition_lobby_id == b && s.authority_commit_seq == seq) return s.snapshot_revision;
  return 0;
}
// LAN two-PC : old host 9 relayed bodies under its generation 6, the
// guest (local 7) counted its own generation 5 and became host.
void TestMigrationBodyRebind() {
  for (auto& s : g_bhrc_full_pgd_hot_snapshots) std::memset(&s, 0, sizeof(s));
  Check(StoreTestBody(9, 500, 6, 25, 0x11), "old host body stored");
  Check(StoreTestBody(7, 500, 6, 3, 0x22), "local body stored");
  Check(StoreTestBody(9, 777, 6, 4, 0x33), "other expedition body stored");
  BhrcNativeExpeditionAuthorityState previous = Authority(5); previous.owner_steam_id = 9;
  const BhrcNativeExpeditionAuthorityState migrated = Authority(5);
  BhrcNativeExpeditionAuthorityState other = Authority(6); other.lobby_id = 777;
  BhrcNativeExpeditionAuthorityState guest = Authority(5); guest.owner_steam_id = 8;
  Check(!HasExactBhrcFullPgdHotSnapshot(9, migrated), "old host body unreachable before rebind");
  Check(RebindBhrcFullPgdHotSnapshotsForMigration(previous, guest) == 0, "non-owner never rebinds");
  Check(RebindBhrcFullPgdHotSnapshotsForMigration(previous, migrated) == 2, "same-expedition bodies rebound");
  Check(HasExactBhrcFullPgdHotSnapshot(9, migrated) && BodyRevision(9, 500, 5) == 25, "returning old host body found, revision kept");
  Check(HasExactBhrcFullPgdHotSnapshot(7, migrated) && BodyRevision(7, 500, 5) == 3, "local body follows new authority");
  Check(HasExactBhrcFullPgdHotSnapshot(9, other), "other expedition untouched");
  Check(RebindBhrcFullPgdHotSnapshotsForMigration(previous, migrated) == 0, "second rebind is a no-op");
  Check(!StoreTestBody(9, 500, 5, 24, 0x44), "rollback below restored floor still rejected");
  Check(StoreTestBody(9, 500, 5, 26, 0x55) && BodyRevision(9, 500, 5) == 26, "returning client's next revision accepted");
  Check(StoreTestBody(7, 500, 5, 0, 0x66) && BodyRevision(7, 500, 5) == 4, "local periodic capture continues revision");
  StoreTestBody(9, 500, 6, 30, 0x77);
  Check(BodyRevision(9, 500, 6) == 30 && BodyRevision(9, 500, 5) == 0, "store keeps one generation per owner");
  Check(RebindBhrcFullPgdHotSnapshotsForMigration(previous, migrated) == 1 && BodyRevision(9, 500, 5) == 30, "late stale-generation body rebound");
  for (auto& s : g_bhrc_full_pgd_hot_snapshots) std::memset(&s, 0, sizeof(s));
}
void TestRetry() {
  auto current = Authority();
  auto previous = current; previous.owner_steam_id = 9;
  ResetRetry(current);
  Check(!ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current), "initial open fails");
  auto s = SnapshotBhrcInviteRetryDiagnostics();
  Check(s.pending && s.attempts == 1 && invite_calls == 1, "failure kept pending after owner commit");
  Check(!g_bhrc_migrated_master_leave_lease.valid, "failed open creates no lease");
  auto serial = s.serial;
  Check(!ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current), "duplicate event stays pending");
  Check(SnapshotBhrcInviteRetryDiagnostics().serial == serial && invite_calls == 1, "duplicate cannot reset deadline or retry immediately");
  fake_now = 100999;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1, "backoff not due");
  fake_now = 101000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 2, "second open retries despite unchanged owner");
  fake_now = 103000;
  Check(AdvanceBhrcInviteReopenRetry() && invite_calls == 3, "third open succeeds");
  s = SnapshotBhrcInviteRetryDiagnostics();
  Check(s.completed && !s.pending && s.attempts == 3, "successful retry terminal");
  Check(g_bhrc_migrated_master_leave_lease.valid && g_bhrc_migrated_master_leave_lease.owner_steam_id == 7, "successful retry arms exact lease");
  fake_now += 10000;
  Check(AdvanceBhrcInviteReopenRetry() && invite_calls == 3, "completed retry does not reopen repeatedly");

  ResetRetry(current);
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  PublishNrscLobbySnapshot(200, 7, 7);
  fake_now += 1000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1, "new room cancels before network call");
  Check(SnapshotBhrcInviteRetryDiagnostics().cancelled, "new room cancellation recorded");

  ResetRetry(current);
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  ++g_bhrc_native_expedition_authority.commit_seq;
  fake_now += 1000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1 && SnapshotBhrcInviteRetryDiagnostics().cancelled, "new authority generation cancels old retry");

  ResetRetry(current);
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  native_live = false; fake_now += 1000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1, "dead native B never reopened");

  ResetRetry(current);
  failures_before_success = 0; change_room_inside_callback = true;
  Check(!ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current), "reentrant room change rejects completion");
  Check(!g_bhrc_migrated_master_leave_lease.valid && SnapshotBhrcInviteRetryDiagnostics().cancelled, "stale callback cannot lease a new room");

  ResetRetry(current); failures_before_success = 100;
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  for (auto time : {101000ull, 103000ull, 107000ull, 115000ull, 123000ull}) {
    fake_now = time; AdvanceBhrcInviteReopenRetry();
  }
  s = SnapshotBhrcInviteRetryDiagnostics();
  Check(invite_calls == 6 && !s.pending && s.exhausted, "six-attempt bound");
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  Check(invite_calls == 6 && SnapshotBhrcInviteRetryDiagnostics().serial == s.serial, "same authority cannot revive exhausted retry");

  ResetRetry(current);
  ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current);
  fake_now = 130000;
  Check(!AdvanceBhrcInviteReopenRetry() && invite_calls == 1 && SnapshotBhrcInviteRetryDiagnostics().exhausted, "deadline ends stalled retries");

  ResetRetry(current); previous.owner_steam_id = current.owner_steam_id;
  Check(!ReopenBhrcMasterLobbyInvitationsAfterHostMigration(previous, current) && invite_calls == 0, "not a host transition does not arm");
  ConfigureBhrcInviteRetryTestHooks(nullptr, nullptr, nullptr);
}
void TestTransport(const std::filesystem::path& dir) {
  g_nrsc_steam_control_state = {};
  PublishNrscLobbySnapshot(100, 7, 7);
  PublishNrscExpedition(100, 500);
  Check(IsLocalNrscHost(), "known current host");
  PersistNrscSteamControlState("fixture_old_room");
  auto old = SnapshotNrscSteamControlState();
  PublishNrscLobbySnapshot(200, 0, 7);
  auto s = SnapshotNrscSteamControlState();
  Check(s.current_master_lobby_id == 200 && s.owner_steam_id == 0 && !IsLocalNrscHost(), "new room with unknown owner cannot inherit host");
  Check(s.last_master_lobby_id == 200 && !s.last_owner_steam_id && !s.expedition_lobby_id, "new room clears incompatible historical tuple");
  Check(s.generation != old.generation, "room change advances generation");
  PersistNrscSteamControlState("fixture_new_room");
  const auto path = (dir / L"RevenantFixReconnect.ini").wstring();
  Check(ReadIniU64(path.c_str(), L"Transport", L"masterLobbyId", 0) == 200, "persist new master");
  Check(ReadIniU64(path.c_str(), L"Transport", L"expeditionLobbyId", 999) == 0 &&
      ReadIniU64(path.c_str(), L"Transport", L"ownerSteamId", 999) == 0, "disk cannot mix new A with old B or owner");
  NrscSteamControlRuntimeState before{};
  Check(!CommitNrscSteamOwner(100, old.generation, old.revision, 7, &before), "late external query rejected after room change");
  auto query = SnapshotNrscSteamControlState();
  PublishNrscLobbySnapshot(200, 8, 7);
  Check(!CommitNrscSteamOwner(200, query.generation, query.revision, 7, &before), "late external query rejected after observation changed");
  query = SnapshotNrscSteamControlState();
  Check(CommitNrscSteamOwner(200, query.generation, query.revision, 8, &before), "current external owner result committed");
  PublishNrscExpedition(200, 600);
  PublishNrscLobbySnapshot(0, 0, 7);
  s = SnapshotNrscSteamControlState();
  Check(!IsLocalNrscHost() && !s.owner_steam_id && !s.current_master_lobby_id, "disconnect invalidates live ownership");
  Check(s.last_master_lobby_id == 200 && s.expedition_lobby_id == 600 && s.last_owner_steam_id == 8, "disconnect retains paired reconnect identity");
  PersistNrscSteamControlState("fixture_disconnect_logs_off");
  Check(ReadIniU64(path.c_str(), L"Transport", L"expeditionLobbyId", 0) == 600, "reconnect persistence independent of logging");

  PublishNrscLobbySnapshot(100, 11, 99);
  std::atomic<bool> done{false};
  std::atomic<bool> coherent{true};
  std::thread writer([&] {
    for (int i = 0; i < 25000; ++i) {
      PublishNrscLobbySnapshot(100, 11, 99);
      PublishNrscLobbySnapshot(200, 22, 99);
    }
    done = true;
  });
  std::thread reader([&] {
    while (!done.load()) {
      const auto sample = SnapshotNrscSteamControlState();
      if ((sample.current_master_lobby_id == 100 && sample.owner_steam_id != 11) ||
          (sample.current_master_lobby_id == 200 && sample.owner_steam_id != 22) ||
          sample.local_steam_id != 99) coherent = false;
    }
  });
  writer.join(); reader.join();
  Check(coherent, "concurrent snapshots never publish a mixed A/owner tuple");
}
void TestLogging(const std::filesystem::path& dir) {
  const auto config = (dir / L"RevenantFix.ini").wstring();
  const auto log = dir / L"RevenantFix.log";
  Check(!g_config.enable_logging, "compiled logging default is off");
  LoadConfig();
  Check(g_config.enable_logging && std::filesystem::exists(config), "missing config gets enabled default");
  Check(GetPrivateProfileIntW(L"Logging", L"defaultOnRevision", 0, config.c_str()) == 1, "default-on revision recorded");
  // A player who turns it off afterwards stays off: the migration runs once.
  WritePrivateProfileStringW(L"Logging", L"enabled", L"0", config.c_str());
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, config.c_str());
  LoadConfig();
  Check(!g_config.enable_logging, "explicit off after the default-on migration sticks");
  OpenLog(); Log("must_not_be_recorded"); LogWarn("disabled_warning"); LogError("disabled_error");
  Check(!std::filesystem::exists(log), "default off creates no log at any severity");
  { std::ofstream f(log); f << "previous run retained"; }
  OpenLog(); LogRaw("must_not_rotate_or_write", true);
  Check(Text(log) == "previous run retained" && !std::filesystem::exists(dir / L"RevenantFix.1.log"), "off preserves previous evidence without rotating");
  WritePrivateProfileStringW(L"Unrelated", L"keepMe", L"untouched", config.c_str());
  WritePrivateProfileStringW(L"Logging", L"enabled", L"1", config.c_str());
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, config.c_str());
  LoadConfig();
  Check(g_config.enable_logging, "same build enabled by INI");
  OpenLog();
  Check(Text(dir / L"RevenantFix.1.log") == "previous run retained", "enabled session retains prior log");
  Log("BHRC record_cache_slot noisy_poll");
  Log("record_cache_slot noisy_poll_legacy");
  Log("BHRC full_pgd_native_codec noisy_trace");
  Log("BHRC startup_host_preflight edge=member_status useful_result");
  Log("BHRC startup_host_preflight edge=host_response rejoin_step_now_visible");
  SteamLobbyEnterLite refused{};
  refused.lobby_steam_id = 0x0186000012345678ull; refused.enter_response = 3;
  HandleBhrcSteamLobbyEnter(refused);
  SteamLobbyEnterLite joined{};
  joined.lobby_steam_id = 0x0186000012345679ull; joined.enter_response = 1;
  HandleBhrcSteamLobbyEnter(joined);
  {
    void* table[40]{};
    table[0x110 / 8] = reinterpret_cast<void*>(&FakeSetLobbyJoinable);
    table[0x118 / 8] = reinterpret_cast<void*>(&FakeGetLobbyOwner);
    void* object = table;
    const uint64_t vtable = reinterpret_cast<uint64_t>(table);
    PublishNrscLobbySnapshot(100, 42, 42);
    fake_b_owner = 43; joinable_calls = 0;
    Check(!OpenBhrcExpeditionLobbyForReturningMember(&object, vtable, 500, 77, 0x1234) && joinable_calls == 0,
          "only B's owner opens B");
    fake_b_owner = 42;
    Check(OpenBhrcExpeditionLobbyForReturningMember(&object, vtable, 500, 77, 0x1235) &&
          joinable_calls == 1 && joinable_lobby == 500 && joinable_value,
          "B's owner opens B before the invite");
  }
  LogWarn("useful_warning");
  for (int i = 0; i < 12; ++i) LogWarnThrottled("fixture_repeated", "repeat_warning %d", i);
  for (int i = 0; i < 100; ++i) Log("BHRC fixture_flood line=%d", i);
  {
    // A main-update fault that recurs every frame is logged once per signature.
    EXCEPTION_RECORD record{};
    CONTEXT context{};
    EXCEPTION_POINTERS info{&record, &context};
    record.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
    record.ExceptionAddress = reinterpret_cast<void*>(0x7ff600bec473ull);
    record.NumberParameters = 2;
    record.ExceptionInformation[0] = 1;
    record.ExceptionInformation[1] = 0xffffffff000ffff0ull;
    g_native_main_game_update_fault_log = {};
    Check(NativeMainGameUpdateSehFilter(&info) == EXCEPTION_EXECUTE_HANDLER &&
          g_native_main_game_update_fault_log.suppressed == 0,
          "first main-update fault logged in full");
    for (int i = 0; i < 3; ++i) NativeMainGameUpdateSehFilter(&info);
    Check(g_native_main_game_update_fault_log.suppressed == 3 &&
          g_native_main_game_update_fault_log.total == 4,
          "same main-update fault within 30 s only counted");
    record.ExceptionInformation[1] = 0x10ull;
    NativeMainGameUpdateSehFilter(&info);
    Check(g_native_main_game_update_fault_log.suppressed == 0 &&
          g_native_main_game_update_fault_log.total == 1,
          "new fault signature closes the old run and logs in full");
    NativeMainGameUpdateSehFilter(&info);
    FlushNativeMainGameUpdateFaultRepeats(true);
    Check(g_native_main_game_update_fault_log.total == 0,
          "clean update closes the fault run");
  }
  LogError("flush_fixture");
  DrainLogQueue();
  auto text = Text(log);
  Check(text.find("noisy_poll") == std::string::npos && text.find("noisy_trace") == std::string::npos, "detailed-off prefix normalization filters both spellings");
  Check(text.find("useful_result") != std::string::npos && text.find("useful_warning") != std::string::npos, "actionable reconnect results remain visible");
  Check(text.find("rejoin_step_now_visible") != std::string::npos, "rejoin steps are no longer hidden when detailed logs are off");
  Check(text.find("steam_lobby_enter lobby=0186000012345678 role=other response=3 result=not_allowed") != std::string::npos,
        "refused lobby join logged with Steam's reason");
  Check(text.find("steam_lobby_enter lobby=0186000012345679 role=other response=1 result=success") != std::string::npos,
        "successful lobby join logged");
  Check(text.find("edge=steam_B_joinable outcome=not_B_owner") != std::string::npos &&
        text.find("edge=steam_B_joinable outcome=opened") != std::string::npos,
        "B open outcome logged");
  const auto first = text.find("repeat_warning");
  Check(first != std::string::npos && text.find("repeat_warning", first + 1) == std::string::npos, "repeated warnings rate limited");
  Check(text.find("fixture_flood line=29") != std::string::npos && text.find("fixture_flood line=30") == std::string::npos, "one format string limited to 30 Info lines per window");
  Check(text.find("flush_fixture") != std::string::npos, "queued lines reach the file after a drain");
  {
    size_t full = 0;
    for (size_t at = text.find("FUN_140c3a900 original exception code="); at != std::string::npos;
         at = text.find("FUN_140c3a900 original exception code=", at + 1)) ++full;
    Check(full == 2, "one full fault log per signature");
    Check(text.find("log_repeat category=FUN_140c3a900_original_exception address=00007FF600BEC473 target=FFFFFFFF000FFFF0 suppressed=3 total=4") != std::string::npos &&
          text.find("target=0000000000000010 suppressed=1 total=2") != std::string::npos,
          "suppressed main-update faults summarised with counts");
  }
  std::string big(9 * 1024 * 1024, 'x');
  LogRaw(big.c_str(), true);
  Check(std::filesystem::file_size(log) <= 8 * 1024 * 1024, "active log size bounded");
  Check(std::filesystem::file_size(dir / L"RevenantFix.1.log") == 8 * 1024 * 1024, "size boundary rotates instead of truncating evidence");
  CloseTestLog();
  const auto size = std::filesystem::file_size(log);
  WritePrivateProfileStringW(L"Logging", L"enabled", L"0", config.c_str());
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, config.c_str());
  LoadConfig(); OpenLog(); Log("disabled_again");
  Check(!g_config.enable_logging && std::filesystem::file_size(log) == size, "disabled next launch does not append");
  wchar_t keep[32]{};
  GetPrivateProfileStringW(L"Unrelated", L"keepMe", L"", keep, 32, config.c_str());
  Check(std::wcscmp(keep, L"untouched") == 0, "existing unrelated INI values retained");
  WritePrivateProfileStringW(L"Logging", L"enabled", L"2", config.c_str());
  LoadConfig(); Check(!g_config.enable_logging, "only explicit enabled=1 enables file logging");
  // An install that still carries the old default (enabled=0, no revision)
  // is flipped on once.
  WritePrivateProfileStringW(L"Logging", L"enabled", L"0", config.c_str());
  WritePrivateProfileStringW(L"Logging", L"defaultOnRevision", nullptr, config.c_str());
  WritePrivateProfileStringW(nullptr, nullptr, nullptr, config.c_str());
  LoadConfig();
  Check(g_config.enable_logging, "old default-off INI is migrated to on once");
  GetPrivateProfileStringW(L"Unrelated", L"keepMe", L"", keep, 32, config.c_str());
  Check(std::wcscmp(keep, L"untouched") == 0, "migration keeps unrelated INI values");
  g_config.enable_logging = false;
}
#include "transport_diag_checks.inc"
#include "reconnect_safety_checks.inc"
#include "full_pgd_delta_checks.inc"
#include "full_pgd_traffic_checks.inc"
#include "menu_status_calc_checks.inc"
#include "six_player_ui_checks.inc"
#include "peer_lost_lobby_checks.inc"
#include "restore_retry_checks.inc"

void TestSoloRotation(const std::filesystem::path& dir) {
  const auto current=dir/L"ExpeditionSolo.log", old=dir/L"ExpeditionSolo.1.log";
  constexpr size_t limit=512*1024;
  // The fixture EXE is deliberately unsupported. Repeated install calls
  // must still leave exactly one build/version record on the refusal path.
  session_loss::Install();
  session_loss::Install();
  DrainLogQueue();
  const auto start=Text(current);
  Check(start.find("RF_SOLO edge=install result=refused_image")!=std::string::npos &&
        start.find(" rfBuild=public exeVersion=")!=std::string::npos &&
        std::count(start.begin(),start.end(),'\n')==1,"one refused installation");
  LogSolo("RF_SOLO edge=wait fill=0");
  DrainLogQueue();
  const auto width=std::filesystem::file_size(current)-start.size();
  Check(width>32 && width<256,"timestamped probe");
  for (unsigned round=1;round<=2;++round) {
    const auto size=std::filesystem::file_size(current);
    Check(size+width+2<limit,"room to seed boundary");
    {
      std::ofstream seed(current,std::ios::binary|std::ios::app);
      seed<<std::string(limit-size-width-2,char('0'+round))<<"\r\n";
      Check(bool(seed),"seed old content");
    }
    LogSolo("RF_SOLO edge=wait fill=%u",round);
    DrainLogQueue();
    const auto full=Text(current);
    Check(full.size()==limit && full.ends_with("fill="+std::to_string(round)+"\r\n"),
          "exactly 512 KiB fits");
    LogSolo("RF_SOLO edge=wait rotated=%u",round);
    DrainLogQueue();
    const auto next=Text(current);
    Check(Text(old)==full && next.size()<limit && std::count(next.begin(),next.end(),'\n')==1 &&
        next.ends_with("rotated="+std::to_string(round)+"\r\n"),"whole line rotated, old replaced");
  }
  std::thread producers[4];
  for (unsigned i=0;i<4;++i) producers[i]=std::thread([i] {
    for (unsigned n=0;n<64;++n) LogSolo("RF_SOLO edge=wait producer=%u n=%u",i,n);
  });
  for (auto& producer:producers) producer.join();
  DrainLogQueue();
  const auto combined=Text(current);
  Check(std::count(combined.begin(),combined.end(),'\n')==257,"all concurrent lines");
  for (unsigned i=0;i<4;++i) for (unsigned n=0;n<64;++n)
    Check(combined.find("RF_SOLO edge=wait producer="+std::to_string(i)+" n="+
        std::to_string(n)+"\r\n")!=std::string::npos,"complete concurrent record");
  Check(!std::filesystem::exists(dir/L"RevenantFix.log") &&
        std::distance(std::filesystem::directory_iterator(dir),std::filesystem::directory_iterator{})==2,
        "only current and one previous file");
  std::printf("RF_SOLO_ROTATION_PASS limit=%zu rotations=2 concurrentLines=256 install=1\n",limit);
}
}  // namespace

#include "coop_guard_checks.inc"
#include "title_return_records_checks.inc"
#include "rejoin_number_checks.inc"

int wmain(int argc, wchar_t** argv) {
  if (argc == 4 && !std::wcscmp(argv[2], L"--rejoin-number")) {
    TestRejoinNumber(argv[3]);
    return 0;
  }
  if (argc == 3 && (!std::wcscmp(argv[2], L"--pair-relink") ||
                    !std::wcscmp(argv[2], L"--pair-old"))) {
    pair_relink::Test(!std::wcscmp(argv[2], L"--pair-old"));
    return 0;
  }
  const bool guard_only = argc == 4 && std::wcscmp(argv[2], L"--coop-guard") == 0;
  const bool transport_only = argc == 3 && std::wcscmp(argv[2], L"--transport-diag") == 0;
  const bool loss_only = argc == 3 && std::wcscmp(argv[2], L"--session-loss") == 0;
  const bool match_only = argc == 3 && std::wcscmp(argv[2], L"--stale-match") == 0;
  const bool restore_only = argc == 3 && std::wcscmp(argv[2], L"--restore-retry") == 0;
  const bool title_only = argc == 3 && std::wcscmp(argv[2], L"--title-return") == 0;
  const bool rotation = argc == 3 && std::wcscmp(argv[2], L"--solo-rotation") == 0;
  const bool solo_off = argc == 3 && std::wcscmp(argv[2], L"--solo-logging-off") == 0;
  const bool test_off = argc == 3 && std::wcscmp(argv[2], L"--solo-test-logging-off") == 0;
  const bool solo_log = solo_off || (argc == 3 && std::wcscmp(argv[2], L"--expedition-solo-log") == 0);
  const bool solo_only = solo_log || rotation || test_off || (argc == 3 && std::wcscmp(argv[2], L"--expedition-solo") == 0);
  Check(argc == 2 || guard_only || transport_only || loss_only || match_only || restore_only || title_only || solo_only, "owned test work directory required");
  const auto dir = std::filesystem::path(argv[1]) / (L"native-fixture-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
  Check(std::filesystem::create_directories(dir), "create unique owned fixture");
  const auto prefix = dir.wstring() + L"\\";
  Check(wcscpy_s(g_dll_dir, prefix.c_str()) == 0, "fixture directory bound");
  InitializeCriticalSection(&g_log_lock); g_log_lock_initialized = true;
  g_config.enable_logging = false;
  if (match_only) {
    const auto path=dir/L"match.log";
    g_log=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    Check(g_log!=INVALID_HANDLE_VALUE,"open match log");
    g_config.enable_logging=true;
    stale_match::Test();
    CloseTestLog();
    const auto text=Text(path);
    for (const auto token:{"dir=rx msg=94","dir=tx msg=96","dir=rx msg=96",
          "dir=tx msg=94","edge=arm reason=invite94","firstFailure=1","edge=leave reason=failed_B",
          "edge=hold reason=ready","edge=resume reason=ready","reason=native_pending"})
      Check(text.find(token)!=std::string::npos,token);
    DeleteCriticalSection(&g_log_lock);
    return 0;
  }
  if (guard_only) {
    TestCoopGuard(dir, argv[3]);
    DeleteCriticalSection(&g_log_lock);
    return 0;
  }
  if (solo_only) g_module=GetModuleHandleW(nullptr);
  if (rotation) {
    TestSoloRotation(dir);
    DeleteCriticalSection(&g_log_lock);
    return 0;
  }
  if (solo_only) {
    const auto path = dir / L"RevenantFix.log";
    g_config.enable_logging = !solo_off && !test_off;
    if (g_config.enable_logging) {
      g_log = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
      Check(g_log != INVALID_HANDLE_VALUE, "open solo mirror");
    }
    g_config.show_detailed_logs = false;
    expedition_solo::Test(solo_log);
    CloseTestLog();
    const auto text = Text(dir/L"ExpeditionSolo.log");
    Check(!text.empty() && text.ends_with("\r\n"),"standalone log complete");
    if (g_config.enable_logging) Check(Text(path)==text,"identical RF mirror");
    else Check(!std::filesystem::exists(path),"RF general log stays off");
    for (size_t pos=0;pos<text.size();) {
      const auto end=text.find("\r\n",pos);
      Check(end!=std::string::npos && end-pos>40 && text[pos+4]=='-' && text[pos+7]=='-' &&
            text[pos+10]==' ' && text[pos+13]==':' && text[pos+16]==':' && text[pos+19]=='.' &&
            text.find(" [INFO ] [tid=",pos)==pos+23 && text.find("] RF_SOLO edge=",pos)<end,
            "local time + RF prefix per line");
      pos=end+2;
    }
    Check(text.find("RF_SOLO edge=install")==text.rfind("RF_SOLO edge=install"),"one install");
    for (const char* field:{" rfBuild=public exeVersion="," pid=",
         "edge=wait reason=", "edge=soft phase=start", "edge=soft phase=remaining", "edge=soft phase=bypass"})
      Check(text.find(field)!=std::string::npos,field);
    std::printf("RF_SOLO_FILE_PASS general=%d standaloneBytes=%zu install=1\n",int(g_config.enable_logging),text.size());
    const std::string state=solo_log ? "edge=state mode=log phase=" : "edge=state mode=test phase=";
    const std::string on=solo_log ? "would_on" : "on", off=solo_log ? "would_off" : "off";
    auto expectLine=[&](const std::string& token,const std::string& fields) {
      const auto at=text.find(token);
      Check(at!=std::string::npos && text.find(fields,at)<text.find('\n',at),token.c_str());
    };
    expectLine("RF_SOLO edge=install result=ready",solo_log ?
        "mode=log source=default switch=ELDENNR_RF_SOLO_LOCAL_TEST eventHooks=0" :
        "mode=test source=env switch=ELDENNR_RF_SOLO_LOCAL_TEST eventHooks=4");
    const std::string start="RF_SOLO edge="+on+(solo_log ? " mode=log " : " ");
    const std::string stop="RF_SOLO edge="+off+(solo_log ? " mode=log " : " ");
    expectLine(start+"reason=stable tickMs=123200 ","stableMs=3000 ");
    expectLine(stop+"reason=globals tickMs=243300 ","mid=9 ");
    expectLine(start+"reason=soft_timeout tickMs=383200 ","stableMs=63000 ");
    expectLine(stop+"reason=title tickMs=383235 ","mid=9 ");
    expectLine(state+on+" tickMs=123200 ","nativeOwn=0 map=1e001501 loading=0 title=0 flag7502=1 flag7503=0 flag7505=0 flag7507=0 flag7508=0 flag7520=0 flag7598=0");
    expectLine(state+"periodic tickMs=183200 ","flag7502=0 flag7503=1 flag7505=1 flag7507=0 flag7508=1 flag7520=1 flag7598=1");
    expectLine(state+"periodic tickMs=243200 ","flag7502=0 flag7503=1 flag7505=0 flag7507=1 flag7508=0 flag7520=0 flag7598=0");
    expectLine(state+off+" tickMs=243300 ","nativeOwn=1 map=1e001501 loading=1 title=0");
    expectLine(state+on+" tickMs=383200 ","flag7502=1 flag7503=1 flag7505=0 flag7507=0 flag7508=0 flag7520=0 flag7598=1");
    expectLine(state+off+" tickMs=383235 ","nativeOwn=1 map=12000000 loading=0 title=1 flag7502=1 flag7503=1 flag7505=0 flag7507=0 flag7508=0 flag7520=1 flag7598=1");
    if (solo_log) {
      Check(text.find("RF_SOLO edge=on ")==std::string::npos &&
          text.find("RF_SOLO edge=off ")==std::string::npos,"no intervention logs");
      DeleteCriticalSection(&g_log_lock);
      return 0;
    }
    for (const char* token : {"RF_SOLO edge=install result=ready", "edge=on reason=stable",
         "edge=off reason=new_session", "edge=wait reason=pending_cleanup", "rows=1", "players=1",
         "edge=soft phase=start", "edge=soft phase=remaining", "edge=soft phase=bypass",
         "remainingMs=0 secondary=quick=22", "flag13=1", "rfPeers=1", "edge=on reason=soft_timeout"})
      Check(text.find(token) != std::string::npos,token);
    DeleteCriticalSection(&g_log_lock);
    return 0;
  }
  if (loss_only) {
    const auto path = dir / L"loss.log";
    g_log = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(g_log != INVALID_HANDLE_VALUE, "open loss log");
    g_config.enable_logging = true;
    g_config.show_detailed_logs = false;
    session_loss::TestTrace();
    CloseTestLog();
    const auto text = Text(path);
    for (const char* token : {"SESSION_LOSS_TRACE tickMs=", "edge=Exit path=internal", "first=1",
         "edge=Owner", "posted3=1", "edge=Pop", "type=4", "role=6>3", "edge=World", "ownEstimate=1",
         "ownEstimate=0 flag7598=0", "ownEstimate=0 flag7598=1",
         "edge=Clear", "edge=Quick", "edge=Flow", "edge=Online", "flag13=0>1", "gateEstimate=title_busy"})
      Check(text.find(token) != std::string::npos, token);
    DeleteCriticalSection(&g_log_lock);
    std::printf("RF_SESSION_LOSS_PASS logChecks=%u\n", rf_checks);
    return 0;
  }
  if (restore_only) {
    const auto path=dir/L"admission.log";
    g_log=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    Check(g_log!=INVALID_HANDLE_VALUE,"open admission log");
    g_config.enable_logging=true;
    auto& probe=g_bhrc_expedition_probe;
    probe.trigger=BhrcExpeditionProbeTrigger::StartupPreviousSession;
    probe.stage=BhrcExpeditionProbeStage::HandedOff;
    probe.membership=BhrcExpeditionMembership::ReturningSameB;
    probe.host_phase=BhrcExpeditionHostPhase::RunningExpedition;
    probe.request_nonce=42; probe.client_generation=7; probe.host_steam_id=18;
    probe.master_lobby_id=12; probe.expedition_lobby_id=16; probe.manager_id=1;
    probe.authority_commit_seq=1; probe.record_key=14; probe.identity_hash32=123;
    probe.native_owner_ready=false;
    for (int i=0;i<20;++i) Check(!TryPublishBhrcAuthorizedReturningAuthorityCandidate(),"no owner no commit");
    probe.client_generation=8;
    Check(!TryPublishBhrcAuthorizedReturningAuthorityCandidate(),"new attempt still needs owner");
    Check(!g_bhrc_native_expedition_authority_candidate.valid,"logging never publishes B");
    probe={};
    CloseTestLog();
    const auto trace=Text(path);
    const auto first=trace.find("BHRC_RETURN_GATE");
    if (first==std::string::npos || trace.find("generation=7")==std::string::npos ||
        trace.find("generation=8")==std::string::npos || trace.find("ownerReady=0")==std::string::npos ||
        trace.find("BHRC_RETURN_GATE")==trace.rfind("BHRC_RETURN_GATE") ||
        trace.find("BHRC_RETURN_GATE",first+1)!=trace.rfind("BHRC_RETURN_GATE")) {
      std::fprintf(stderr,"RF_MAINTENANCE_FAIL expected one blocked return gate per generation\n");
      return 1;
    }
    TestRestoreRetry();
    DeleteCriticalSection(&g_log_lock);
    std::printf("RF_RESTORE_RETRY_PASS checks=%u\n", rf_checks);
    return 0;
  }
  if (title_only) {
    title_return::Test(dir);
    DeleteCriticalSection(&g_log_lock);
    std::printf("RF_TITLE_RETURN_PASS checks=%u\n", rf_checks);
    return 0;
  }
  if (transport_only) {
    TestTransportDiagnostics(dir);
    DeleteCriticalSection(&g_log_lock);
    std::printf("RF_TRANSPORT_DIAG_PASS checks=%u\n", rf_checks);
    return 0;
  }
  TestTransport(dir);
  TestReconnectSafety(dir);
  TestRetry();
  TestMigrationBodyRebind();
  TestFullPgdDeltaCodec();
  TestFullPgdDeltaProtocol();
  TestFullPgdLzCodec();
  TestFullPgdTrafficProtocol();
  TestMenuStatusCalc();
  TestSixPlayerUi();
  TestPeerLostLobbyScope();
  TestLogging(dir);
  CloseTestLog();
  DeleteCriticalSection(&g_log_lock); g_log_lock_initialized = false;
  std::printf("RF_MAINTENANCE_SELFTEST_PASS checks=%u\n", rf_checks);
  return 0;
}
