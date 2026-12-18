// Offline checks for the startup member-status path and RF log history.
// Drives the production functions with owned state only; no Steam, no game.
#include "../src/core.hpp"
using namespace revenantfix::internal;
namespace {
unsigned checks{};
void Require(bool ok, const char* text) {
  ++checks;
  if (!ok) {
    std::fprintf(stderr, "SUCCESSOR_STATUS_FAIL check=%u %s\n", checks, text);
    std::abort();
  }
}
constexpr uint64_t kSelf = 0x0110000100000a11ull;
constexpr uint64_t kHost = 0x0110000100000a13ull;
constexpr uint64_t kStay = 0x0110000100000a14ull;
constexpr uint64_t kOther = 0x0110000100000a12ull;
constexpr uint64_t kNew = 0x0110000100000042ull;
constexpr uint64_t kA = 0x0186000000000b01ull;
constexpr uint64_t kB = 0x0186000000000b02ull;
constexpr uint32_t kNonce = 0x16637d16u;

void ArmPending(DWORD age_ms, DWORD window_ms, bool host_only) {
  BhrcStartupHostPreflightAttempt a{};
  a.stage = BhrcStartupHostPreflightStage::Pending;
  a.request_nonce = kNonce;
  a.armed_ms = GetTickCount() - age_ms;
  a.master_lobby_id = kA;
  a.persisted_expedition_lobby_id = kB;
  a.host_steam_id = kHost;
  a.record_key = kSelf;
  a.response_window_ms = window_ms;
  if (!host_only) {
    a.host_candidates[0] = kHost;
    a.host_candidates[1] = kStay;
    a.host_candidates[2] = kOther;
    a.host_candidate_count = 3;
  }
  g_bhrc_startup_host_preflight = a;
}

RevenantFixStartupMemberStatusPacket MemberStatusFixture(uint64_t sender, uint32_t flags,
                                             uint64_t steam_owner) {
  RevenantFixStartupMemberStatusPacket p{};
  p.header.type = kRevenantFixSteamControlPacketTypeStartupMemberStatus;
  p.header.sender_steam_id = sender;
  p.header.target_steam_id = kSelf;
  p.header.lobby_id = kA;
  p.request_nonce = kNonce;
  p.host_phase = static_cast<uint16_t>(BhrcExpeditionHostPhase::EndingUnavailable);
  p.requested_master_lobby_id = kA;
  p.requested_expedition_lobby_id = kB;
  p.current_master_lobby_id = kA;
  p.control_owner_steam_id = kHost;
  p.steam_lobby_owner_steam_id = steam_owner;
  p.authority_owner_steam_id = kHost;
  p.authority_expedition_lobby_id = kB;
  p.authority_commit_seq = 7;
  p.status_flags = flags;
  return p;
}

bool HasCandidate(uint64_t id) {
  const auto& a = g_bhrc_startup_host_preflight;
  for (uint32_t i = 0; i < a.host_candidate_count; ++i) {
    if (a.host_candidates[i] == id) return true;
  }
  return false;
}

bool FileExists(const wchar_t* path) {
  return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}
}  // namespace

int main() {
  // Requester: a live member extends the window and stays non-terminal.
  ArmPending(5000, 0, false);
  Require(BhrcStartupHostResponseWindowMs(g_bhrc_startup_host_preflight) ==
              kBhrcStartupHostResponseTimeoutMs, "default window");
  Require(HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kStay)),
          "alive status accepted");
  Require(g_bhrc_startup_host_preflight.stage ==
              BhrcStartupHostPreflightStage::Pending, "status is not terminal");
  Require(g_bhrc_startup_host_preflight.response_window_ms >= 19000 &&
              g_bhrc_startup_host_preflight.response_window_ms <= 21000,
          "window extended to elapsed + 15s");
  Require(g_bhrc_startup_host_preflight.host_candidate_count == 3,
          "known owners not duplicated");
  Require(g_bhrc_startup_host_preflight.member_status_count == 1,
          "status counted");

  // Unknown Steam owner named by the member becomes a candidate.
  Require(HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kNew)),
          "status with new owner accepted");
  Require(HasCandidate(kNew) &&
              g_bhrc_startup_host_preflight.host_candidate_count == 4,
          "owner hint appended");

  // A member without the live B does not extend the window.
  ArmPending(5000, 0, false);
  Require(HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusAuthorityValid, 0)),
          "dead status accepted");
  Require(g_bhrc_startup_host_preflight.response_window_ms == 0,
          "dead member keeps default window");

  // Mismatched B in the member's authority does not extend either.
  ArmPending(5000, 0, false);
  auto other_b = MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kStay);
  other_b.authority_expedition_lobby_id = kB + 1;
  Require(HandleBhrcStartupMemberStatus(kStay, other_b), "other B accepted");
  Require(g_bhrc_startup_host_preflight.response_window_ms == 0,
          "other B keeps default window");

  // Tuple guards.
  ArmPending(5000, 0, false);
  auto bad_nonce = MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kNew);
  bad_nonce.request_nonce ^= 1;
  Require(!HandleBhrcStartupMemberStatus(kStay, bad_nonce), "bad nonce rejected");
  Require(!HandleBhrcStartupMemberStatus(
              kNew, MemberStatusFixture(kNew, kBhrcMemberStatusExpeditionAlive, kNew)),
          "non-candidate rejected");
  auto spoofed = MemberStatusFixture(kOther, kBhrcMemberStatusExpeditionAlive, kNew);
  Require(!HandleBhrcStartupMemberStatus(kStay, spoofed), "header sender mismatch rejected");
  Require(!HasCandidate(kNew) &&
              g_bhrc_startup_host_preflight.response_window_ms == 0 &&
              g_bhrc_startup_host_preflight.member_status_count == 0,
          "rejected statuses change nothing");

  // Expired default window: late statuses cannot revive the attempt.
  ArmPending(16000, 0, false);
  Require(!HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kStay)),
          "expired attempt rejected");

  // Window is capped.
  ArmPending(40000, kBhrcStartupHostMemberAliveWindowMs, false);
  Require(HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kStay)),
          "status inside capped window accepted");
  Require(g_bhrc_startup_host_preflight.response_window_ms ==
              kBhrcStartupHostMemberAliveWindowMs, "window capped");
  ArmPending(46000, kBhrcStartupHostMemberAliveWindowMs, false);
  Require(!HandleBhrcStartupMemberStatus(
              kStay, MemberStatusFixture(kStay, kBhrcMemberStatusExpeditionAlive, kStay)),
          "beyond cap rejected");

  // Host-only attempt keeps the host when it grows a list.
  ArmPending(1000, 0, true);
  Require(HandleBhrcStartupMemberStatus(
              kHost, MemberStatusFixture(kHost, kBhrcMemberStatusExpeditionAlive, kStay)),
          "host-only status accepted");
  Require(g_bhrc_startup_host_preflight.host_candidate_count == 2 &&
              g_bhrc_startup_host_preflight.host_candidates[0] == kHost &&
              g_bhrc_startup_host_preflight.host_candidates[1] == kStay,
          "host-only list keeps host first");

  // Native wait honours the extended window.
  {
    BhrcStartupHostPreflightAttempt a{};
    a.stage = BhrcStartupHostPreflightStage::Pending;
    a.request_nonce = kNonce;
    const DWORD now = GetTickCount();
    a.armed_ms = now - 20000;
    a.native_wait_started_ms = now - 20000;
    Require(!IsBhrcStartupNativeWaitActive(a, now), "default wait ends at 15s");
    a.response_window_ms = 30000;
    Require(IsBhrcStartupNativeWaitActive(a, now), "extended wait still active");
  }

  // Responder: a reachable non-host reports state instead of staying silent.
  g_nrsc_steam_control_state.local_steam_id = kStay;
  g_nrsc_steam_control_state.owner_steam_id = kHost;
  g_nrsc_steam_control_state.current_master_lobby_id = kA;
  RevenantFixStartupHostPreflightRequestPacket request{};
  request.header.type = kRevenantFixSteamControlPacketTypeStartupHostPreflightRequest;
  request.header.sender_steam_id = kSelf;
  request.header.target_steam_id = kStay;
  request.header.lobby_id = kA;
  request.request_nonce = kNonce;
  request.master_lobby_id = kA;
  request.persisted_expedition_lobby_id = kB;
  request.record_key = kSelf;
  {
    const auto s = BuildBhrcStartupMemberStatus(kSelf, request);
    Require(s.header.type == kRevenantFixSteamControlPacketTypeStartupMemberStatus &&
                s.header.sender_steam_id == kStay &&
                s.header.target_steam_id == kSelf &&
                s.request_nonce == kNonce &&
                s.requested_master_lobby_id == kA &&
                s.requested_expedition_lobby_id == kB,
            "status echoes request tuple");
    Require(s.status_flags == kBhrcMemberStatusCurrentAMatchesRequest,
            "no authority: only current A flag");
    Require(s.control_owner_steam_id == kHost, "control owner reported");
  }
  g_bhrc_native_expedition_authority.valid = true;
  g_bhrc_native_expedition_authority.commit_seq = 7;
  g_bhrc_native_expedition_authority.master_lobby_id = kA;
  g_bhrc_native_expedition_authority.lobby_id = kB;
  g_bhrc_native_expedition_authority.owner_steam_id = kHost;
  g_bhrc_native_expedition_authority.local_steam_id = kStay;
  {
    const auto s = BuildBhrcStartupMemberStatus(kSelf, request);
    Require(s.status_flags ==
                (kBhrcMemberStatusAuthorityValid |
                 kBhrcMemberStatusAuthorityLocalMatch |
                 kBhrcMemberStatusAuthorityMatchesRequest |
                 kBhrcMemberStatusCurrentAMatchesRequest),
            "authority bits without native B");
    Require((s.status_flags & kBhrcMemberStatusExpeditionAlive) !=
                kBhrcMemberStatusExpeditionAlive,
            "no native manager: not alive");
    Require(s.authority_owner_steam_id == kHost &&
                s.authority_expedition_lobby_id == kB &&
                s.authority_commit_seq == 7,
            "authority reported");
  }
  Require(HandleBhrcStartupHostPreflightRequest(kSelf, request),
          "non-host request handled");
  g_nrsc_steam_control_state.owner_steam_id = kStay;
  Require(HandleBhrcStartupHostPreflightRequest(kSelf, request),
          "host request handled");

  // Log history: each open shifts the previous run down, five are kept.
  wchar_t dir[MAX_PATH]{};
  GetModuleFileNameW(nullptr, dir, MAX_PATH);
  *(std::wcsrchr(dir, L'\\') + 1) = L'\0';
  wchar_t path[MAX_PATH]{};
  for (int i = 0; i <= 6; ++i) {
    if (i == 0) swprintf_s(path, L"%sRevenantFix.log", dir);
    else swprintf_s(path, L"%sRevenantFix.%d.log", dir, i);
    DeleteFileW(path);
  }
  for (int run = 1; run <= 7; ++run) {
    g_config.enable_logging = true;
  OpenLog();
    Require(g_log != INVALID_HANDLE_VALUE, "log opened");
    char line[32]{};
    const int n = std::snprintf(line, sizeof(line), "run%d", run);
    DWORD written = 0;
    WriteFile(g_log, line, static_cast<DWORD>(n), &written, nullptr);
    CloseHandle(g_log);
    g_log = INVALID_HANDLE_VALUE;
  }
  for (int i = 1; i <= 5; ++i) {
    swprintf_s(path, L"%sRevenantFix.%d.log", dir, i);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    Require(f != INVALID_HANDLE_VALUE, "history file exists");
    char buf[16]{};
    DWORD read = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &read, nullptr);
    CloseHandle(f);
    char want[16]{};
    std::snprintf(want, sizeof(want), "run%d", 7 - i);
    Require(std::strcmp(buf, want) == 0, "history order");
  }
  swprintf_s(path, L"%sRevenantFix.6.log", dir);
  Require(!FileExists(path), "only five previous runs kept");

  std::printf("SUCCESSOR_STATUS_SELFTEST_PASS checks=%u NOT_GAMEPLAY\n", checks);
  return 0;
}
