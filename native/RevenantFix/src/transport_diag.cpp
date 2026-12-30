#include "transport_diag.hpp"
#include "reconnect_maintenance.hpp"

namespace revenantfix::internal::transport_diag {
namespace {

constexpr uintptr_t kSend = 0x27c62e0;
constexpr uintptr_t kClose = 0x27c51f0;
constexpr uintptr_t kAdvance = 0x27c64a0;
constexpr uintptr_t kConnectionVtable = 0x32d5ed8;
constexpr uintptr_t kRemovalReturn = 0xdf51e6;

// 25998f0 passes peer+80 (SteamID) to 27b28c0 / 27b2a10. The two Steam
// providers construct their fixed pools at 27b5370 / 27b61f0. 27b9960 /
// 27bb7a0 store the key. 6d578d4 / 27bb450 supply the record as both
// callback contexts copied to connection+50/+58 by 27c3a40.
struct Layout {
  uintptr_t provider_vt, pool, stride, record_vt, steam, connection, timeout_callback;
};
constexpr Layout layouts[] = {
    {0x32d4d80, 0xd0,  0x118, 0x32d5050, 0x110, 0xf8,  0x27b8f30},
    {0x32d4e30, 0x188, 0x130, 0x32d5250, 0x128, 0x100, 0x27ba7d0},
};

volatile LONG disabled[5]{};
thread_local uint32_t receive6_depth = 0;
bool removal_verified = false;

bool Enabled(Event event) {
  return g_config.enable_logging &&
      !InterlockedCompareExchange(&disabled[static_cast<unsigned>(event)], 0, 0);
}

void Disable(Event event, DWORD code) {
  if (!InterlockedExchange(&disabled[static_cast<unsigned>(event)], 1)) {
    LogWarn("BHRC native_transport diagnostic_disabled event=%u exception=%08lx",
            static_cast<unsigned>(event), code);
  }
}

// Only called within the diagnostic SEH boundary. Re-read ownership after
// sampling because the admission thread does not own the native pool lock.
template<typename T = uintptr_t>
T Field(uintptr_t object, size_t offset = 0) {
  return *reinterpret_cast<const volatile T*>(object + offset);
}

bool SteamUser(uint64_t id) {
  return (id >> 32) == 0x01100001 && static_cast<uint32_t>(id) != 0;
}

struct Sample {
  uintptr_t connection = 0;
  uint64_t steam = 0, close = 0;
  int state = -1, base = -1, expected = -1, received = -1;
  int64_t age = -1, rx_age = -1, seq_age = -1;
};

int64_t Elapsed(uint64_t now, uint64_t then) {
  return then && now >= then && now - then <= INT64_MAX ? static_cast<int64_t>(now - then) : -1;
}

int64_t SinceArmed(uint64_t now, uint64_t deadline, uint32_t interval) {
  return interval && deadline > interval ? Elapsed(now, deadline - interval) : -1;
}

void Capture(uintptr_t conn, bool window, Sample& s) {
  if (!conn || Field(conn) != g_game_base + kConnectionVtable) return;
  const auto record = Field(conn, 0x50);
  s.state = Field<int>(conn, 0x78);
  s.close = Field(conn, 0x200);
  s.connection = conn;
  // 27c5c90 compares the last contiguous sequence, not the next one.
  // 27c5685 and 27c64a0 use modulo 65535, including at wraparound.
  const auto base = Field<uint32_t>(conn, 0x120);
  if (base <= 0xffff) {
    s.base = static_cast<int>(base);
    s.expected = static_cast<int>((base + 1) % 0xffff);
  }
  if (window) {
    const auto received = Field<uint32_t>(conn, 0x130);  // 27c5d1c, already byte-swapped
    if (received <= 0xffff) s.received = static_cast<int>(received);
  }

  const Layout* matched = nullptr;
  if (record && Field(conn, 0x58) == record) {
    for (const auto& layout : layouts) {
      if (Field(record) != g_game_base + layout.record_vt) continue;
      const auto key = Field(record, layout.steam);
      if (SteamUser(key) && Field(record, layout.connection) == conn) s.steam = key;
      matched = &layout;
      break;
    }
  }
  const auto clock = Field(conn, 8);
  const auto now = clock ? Field(clock, 0xa30) : 0;
  s.seq_age = Elapsed(now, Field(conn, 0x128));
  if (matched) {
    // 27c3b30 arms the handshake timer at start, 27c4e40 unlinks it
    // without clearing its deadline. Timeout rearming (27c37b5/381c)
    // cannot occur with the verified return-zero callback 2596cd0.
    if (clock && Field(conn, 0x30) == g_game_base + matched->timeout_callback &&
        Field(record, 0x30) == g_game_base + 0x2596cd0) {
      s.age = SinceArmed(now, Field(conn, 0x160), Field<uint32_t>(clock, 0x28));
      // 27c5361 refreshes this *before* dispatch. A disabled or unlinked
      // receive timer can retain a prior occupant's deadline.
      if (Field(conn, 0x1c8) && Field(conn, 0x1d0)) {
        s.rx_age = SinceArmed(now, Field(conn, 0x1b0), Field<uint32_t>(clock, 0x24));
      }
    }
  }
  if (Field(conn, 0x50) != record || Field<int>(conn, 0x78) != s.state) s = {};
}

// Search the B provider itself, not just the current lobby roster: an
// orphaned connection can outlive its party slot. Never pick between twins.
int FindExisting(const BhrcNativeExpeditionAuthorityState& a, uint64_t peer, Sample& sample) {
  const auto manager = reinterpret_cast<uintptr_t>(a.native_manager);
  if (!a.valid || !manager || !a.lobby_id || !SteamUser(peer) ||
      Field(manager) != g_game_base + kNativeSteamLobbyManagerVtableRva ||
      Field<uint32_t>(manager, 0x698) != a.manager_id ||
      Field(manager, 0x870) != a.lobby_id) return -1;
  const auto provider = Field(manager, 0x6b0);
  if (!provider) return -1;
  for (const auto& layout : layouts) {
    if (Field(provider) != g_game_base + layout.provider_vt) continue;
    const auto count = Field<uint32_t>(provider, 0x78);
    const auto pool = Field(provider, layout.pool);
    if (!count || count > 64 || !pool) return -1;
    int matches = 0;
    Sample candidate;
    for (uint32_t i = 0; i < count; ++i) {
      const auto record = pool + i * layout.stride;
      if (Field(record) != g_game_base + layout.record_vt ||
          Field(record, 0x18) != provider) return -1;
      if (Field(record, layout.steam) != peer) continue;
      const auto conn = Field(record, layout.connection);
      if (!conn) continue;
      Sample current;
      Capture(conn, false, current);
      if (!current.connection || current.steam != peer || Field(conn, 0x50) != record ||
          Field(record, layout.connection) != conn || Field(record, layout.steam) != peer ||
          current.state < 0 || current.state > 11) return -1;
      if (current.state == 0) continue;  // 27c5244 already closed
      candidate = current;
      ++matches;
    }
    if (Field(manager, 0x6b0) != provider || Field(manager, 0x870) != a.lobby_id ||
        Field(provider, layout.pool) != pool || Field<uint32_t>(provider, 0x78) != count) return -1;
    if (matches == 1) sample = candidate;
    return matches;
  }
  return -1;
}

void Format(char* text, size_t capacity, const Sample& s) {
  std::snprintf(text, capacity,
      "conn=%s state=%d seqBase=%d expectedSeq=%d receivedSeq=%d close200=%s ageMs=%lld lastRxMs=%lld seqAgeMs=%lld",
      Hex(s.connection, s.connection != 0).text, s.state, s.base, s.expected, s.received,
      Hex(s.close, s.connection != 0).text, s.age, s.rx_age, s.seq_age);
}

// Preserve fields sampled before a read fault, then stop this observer.
// State 7 joins at 27c5d10 during simultaneous close without taking the
// error branch. Never attribute 80002009 unless state 4 or 6 was observed.
bool ReadEvent(Event event, uintptr_t conn, Sample& s) {
  bool classified = event != Event::Window5;
  __try {
    if (!classified) {
      const auto state = Field<int>(conn, 0x78);
      classified = state == 4 || state == 6;
    }
    if (classified) Capture(conn, event == Event::Window5, s);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    Disable(event, GetExceptionCode());
  }
  return classified;
}

void Observe(Event event, const void* connection, const void* return_slot = nullptr) {
  if (!Enabled(event)) return;
  const DWORD saved_error = GetLastError();
  __try {
    const auto conn = reinterpret_cast<uintptr_t>(connection);
    Sample s;
    if (!ReadEvent(event, conn, s)) __leave;
    const auto local = SnapshotNrscSteamControlState().local_steam_id;
    const auto reason = event == Event::Window5 ? 0x8000200900000000ull :
        event == Event::Receive6 ? 0x8000200500000000ull : s.close;
    // 27c51f0 saves RDI and reserves 30h. Distinguish a reply sent by
    // 27c5db3 from a locally initiated close, even with a sticky +200.
    // With RF/recv6 installed, 27c51f0 returns into Receive6 rather than
    // 27c5db8, so the reply is also recognised by Receive6's forwarding depth.
    int reply = -1;
    if (event == Event::Send6 && return_slot) {
      reply = receive6_depth > 0 ||
          Field(reinterpret_cast<uintptr_t>(return_slot), 0x40) == g_game_base + 0x27c5db8;
    }
    char fields[256]{};
    Format(fields, sizeof(fields), s);
    LogPeer(event, s.steam ? s.steam : conn, LogLevel::Info,
        "BHRC native_transport edge=%s localSteamId=%s steamId=%s reason=%s replyToRx6=%d %s",
        event == Event::Send6 ? "send6" : event == Event::Receive6 ? "recv6" : "window5",
        Hex(local, SteamUser(local)).text, Hex(s.steam, s.steam != 0).text,
        Hex(reason, event != Event::Send6 || s.connection != 0).text, reply, fields);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    Disable(event, GetExceptionCode());
  }
  SetLastError(saved_error);
}

// Each original CALL is forwarded once, outside the observer's SEH scope.
void __fastcall Send6(void* conn, void* packet, uint32_t size, uint8_t retry, uint8_t flags) {
  Observe(Event::Send6, conn, _AddressOfReturnAddress());
  reinterpret_cast<decltype(&Send6)>(g_game_base + kSend)(conn, packet, size, retry, flags);
}
void __fastcall Receive6(void* conn) {
  Observe(Event::Receive6, conn);
  ++receive6_depth;
  reinterpret_cast<decltype(&Receive6)>(g_game_base + kClose)(conn);
  --receive6_depth;
}
void __fastcall Window5(void* conn) {
  Observe(Event::Window5, conn);
  reinterpret_cast<decltype(&Window5)>(g_game_base + kAdvance)(conn);
}

template<size_t N>
bool Matches(uintptr_t rva, const uint8_t (&expected)[N]) {
  uint8_t actual[N]{};
  return ReadBhrcHookEntryBytes(g_game_base + rva, actual, N) &&
      std::memcmp(actual, expected, N) == 0;
}

template<size_t N>
void InstallSite(size_t slot, uintptr_t call, uintptr_t callee, void* hook, const char* name,
                 const uint8_t (&context)[N], bool prefix_ok = true) {
  // The exact context ends with this E8. The installer rechecks the CALL
  // immediately before writing it, and RF owns the relay through g_hooks.
  if (!prefix_ok || !Matches(call + 5 - N, context)) {
    LogWarn("BHRC native_transport skipped hook=%s callRva=%llx reason=byte_mismatch", name, call);
    return;
  }
  if (!InstallBhrcCallRelay(slot, call, callee, hook, name)) {
    LogWarn("BHRC native_transport skipped hook=%s callRva=%llx reason=install_failed", name, call);
  }
}

}  // namespace

int Link(const BhrcNativeExpeditionAuthorityState& a, uint64_t peer, int& sequence) {
  sequence = -1;
  __try {
    Sample sample;
    const int n = FindExisting(a, peer, sample);
    if (!n) return 0;
    if (n != 1 || sample.state != 6 || sample.close || sample.base < 0) return -1;
    sequence = sample.base;
    return 1;
  } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

void Install() {
  if (!g_config.enable_logging || !g_game_base) return;
  constexpr uint8_t close_frame[] = {0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x30};
  constexpr uint8_t send[] = {
      0x66,0xc7,0x44,0x24,0x45,0x06,0x00,0x45,0x33,0xc9,0x88,0x44,0x24,0x20,
      0x48,0x8b,0xcb,0xc6,0x44,0x24,0x40,0x01,0xe8,0x9f,0x10,0x00,0x00};
  constexpr uint8_t receive[] = {
      0x48,0xb8,0x00,0x00,0x00,0x00,0x05,0x20,0x00,0x80,0x48,0x89,0x83,
      0x00,0x02,0x00,0x00,0x48,0x8b,0xcb,0xe8,0x38,0xf4,0xff,0xff};
  constexpr uint8_t bad_reason[] = {
      0x48,0x83,0xbb,0x00,0x02,0x00,0x00,0x00,0x75,0x16,0x48,0xb8,0x00,0x00,0x00,0x00,
      0x09,0x20,0x00,0x80,0x48,0x89,0x83,0x00,0x02,0x00,0x00,0x44,0x0f,0xb7,0x46,0x01};
  constexpr uint8_t window[] = {
      0x66,0x41,0xc1,0xc8,0x08,0x48,0x8b,0xcb,0x41,0x0f,0xb7,0xc0,0x89,
      0x83,0x30,0x01,0x00,0x00,0xe8,0x79,0x07,0x00,0x00};
  InstallSite(176, 0x27c523c, kSend, reinterpret_cast<void*>(Send6), "RF/send6", send,
              Matches(kClose, close_frame));
  InstallSite(177, 0x27c5db3, kClose, reinterpret_cast<void*>(Receive6), "RF/recv6", receive);
  InstallSite(178, 0x27c5d22, kAdvance, reinterpret_cast<void*>(Window5), "RF/window5", window,
              Matches(0x27c5cf0, bad_reason));

  constexpr uint8_t save[] = {0x48,0x8b,0x42,0x10,0x48,0x89,0x44,0x24,0x28};
  constexpr uint8_t lookup[] = {0x48,0x8b,0x44,0x24,0x28,0x48,0x89,0x44,0x24,0x20};
  constexpr uint8_t remove[] = {0x4c,0x8b,0x83,0xd8,0,0,0,0x48,0x8b,0x56,0x08,
                                0x48,0x8b,0xc8,0xe8,0x1a,0x8b,0xcf,0xff};
  removal_verified = Matches(0xdf5048, save) && Matches(0xdf5174, lookup) &&
                     Matches(0xdf51d3, remove);
  if (!removal_verified) LogWarn("BHRC native_transport skipped hook=remove_identity callRva=df51e1 reason=byte_mismatch");
}

uint64_t RemovalSteamId(uintptr_t caller, const void* return_slot) {
  if (caller != kRemovalReturn || !removal_verified || !Enabled(Event::Remove)) return 0;
  // df5048 saves record+10 at caller RSP+28. df5174 copies that key to
  // RSP+20 for 519750, which returns the ChrIns whose +8 is the argument
  // at df51da. The pushed return address adds eight to both offsets.
  const auto slot = reinterpret_cast<uintptr_t>(return_slot);
  __try {
    const auto key = Field(slot, 0x30);
    return SteamUser(key) && key == Field(slot, 0x28) ? key : 0;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    Disable(Event::Remove, GetExceptionCode());
    return 0;
  }
}

AdmissionFields Admission(const BhrcNativeExpeditionAuthorityState& a, uint64_t peer) {
  AdmissionFields result;
  if (!g_config.enable_logging) return result;
  Sample s;
  int count = -1;
  if (Enabled(Event::Authorized)) {
    __try {
      count = FindExisting(a, peer, s);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      Disable(Event::Authorized, GetExceptionCode());
    }
  }
  char fields[256]{};
  Format(fields, sizeof(fields), s);
  std::snprintf(result.text, sizeof(result.text), " oldConn=%d matches=%d %s",
                count < 0 ? -1 : count > 0, count, fields);
  return result;
}

#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void TestEvent(Event event, const void* connection) { Observe(event, connection); }
#endif

}  // namespace revenantfix::internal::transport_diag
