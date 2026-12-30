#pragma once
// LAN over real Steam. The launcher sets ELDENNR_STEAM_LAN=1 when a room is open and the game runs on real Steam:
// Steam may then only offer private addresses for a direct link, so the room's EasyTier card (or the home LAN) is the
// one direct route there is, and Valve's relays stay as the fallback. The settings and the choice of route are Steam's
// own (ISteamNetworkingUtils config values); nothing here touches packets.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace revenantfix::steam_lan {

// steamnetworkingtypes.h
constexpr int kIceEnable = 104, kSdrPenalty = 106;
constexpr int kIcePrivate = 2;        // link-local or RFC1918 host addresses only, nothing public
constexpr int kSdrPenaltyMs = 1000;   // a working direct link always scores better than a relay
constexpr int kScopeGlobal = 1, kTypeInt32 = 1;
constexpr int kInfoRelayed = 16;
constexpr int kLobbyPublic = 2;       // ELobbyType: anyone who has the room's ID can read and join it

#pragma pack(push, 1)
struct IpAddr { uint8_t ip[16]; uint16_t port; };
#pragma pack(pop)
static_assert(sizeof(IpAddr) == 18);

#pragma pack(push, 8)
struct ConnectionInfo {   // SteamNetConnectionInfo_t
  uint8_t identity[136];
  int64_t user_data;
  uint32_t listen_socket;
  IpAddr remote;
  uint16_t pad;
  uint32_t pop_remote, pop_relay;
  int32_t state, end_reason;
  char end_debug[128], description[128];
  int32_t flags;
  uint32_t reserved[63];
};
struct RealTimeStatus {   // SteamNetConnectionRealTimeStatus_t; the tail is never read
  int32_t state, ping;
  float quality_local, quality_remote, out_packets, out_bytes, in_packets, in_bytes;
  uint8_t rest[224];
};
struct LegacyState {      // P2PSessionState_t
  uint8_t active, connecting, error, relay;
  int32_t bytes_queued, packets_queued;
  uint32_t ip;            // host order
  uint16_t port;
};
#pragma pack(pop)
static_assert(sizeof(ConnectionInfo) == 696 && offsetof(ConnectionInfo, remote) == 148 &&
              offsetof(ConnectionInfo, pop_relay) == 172 && offsetof(ConnectionInfo, state) == 176 &&
              offsetof(ConnectionInfo, flags) == 440);
static_assert(sizeof(LegacyState) == 20 && offsetof(LegacyState, ip) == 12);

enum class Route { None, Private, Public, Relay };
inline const char* Name(Route r) {
  return r == Route::Private ? "private" : r == Route::Public ? "public" : r == Route::Relay ? "relay" : "none";
}

inline bool PrivateV4(uint32_t ip) {
  return (ip >> 24) == 10 || (ip >> 20) == 0xac1 || (ip >> 16) == 0xc0a8 || (ip >> 16) == 0xa9fe;
}
inline bool Mapped(const IpAddr& a) {
  static constexpr uint8_t prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
  return std::memcmp(a.ip, prefix, 12) == 0;
}
inline uint32_t V4(const IpAddr& a) {
  return uint32_t(a.ip[12]) << 24 | uint32_t(a.ip[13]) << 16 | uint32_t(a.ip[14]) << 8 | a.ip[15];
}

// A teammate's public address never goes into the log, only that the link uses one.
struct Text { char value[32]{}; };
inline Text Address(uint32_t ip, uint16_t port) {
  Text t;
  if (!ip) std::snprintf(t.value, sizeof t.value, "-");
  else if (!PrivateV4(ip)) std::snprintf(t.value, sizeof t.value, "public");
  else std::snprintf(t.value, sizeof t.value, "%u.%u.%u.%u:%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255, port);
  return t;
}
inline Text Pop(uint32_t id) {   // GetSteamNetworkingLocationPOPStringFromID
  Text t;
  if (!id) { t.value[0] = '-'; return t; }
  const char c[4] = {char(id >> 16), char(id >> 8), char(id), char(id >> 24)};
  int n = 0;
  for (char ch : c) if (ch >= '0' && ch <= 'z') t.value[n++] = ch;
  return t;
}

struct Peer {
  Route snm = Route::None, legacy = Route::None;
  int snm_state = 0, ping = -1;
  Text snm_address{}, relay{}, legacy_address{};
  bool operator==(const Peer& o) const {   // what is worth a new log line; the ping alone is not
    return snm == o.snm && legacy == o.legacy && snm_state == o.snm_state &&
        !std::strcmp(snm_address.value, o.snm_address.value) && !std::strcmp(relay.value, o.relay.value) &&
        !std::strcmp(legacy_address.value, o.legacy_address.value);
  }
};

// state: ESteamNetworkingConnectionState as GetSessionConnectionInfo returned it, 3 = connected.
inline void ReadSnm(int state, const ConnectionInfo& info, const RealTimeStatus& live, Peer& p) {
  p.snm_state = state;
  p.snm_address = Address(0, 0);
  p.relay = Pop(info.pop_relay);
  if (state != 3) return;
  p.ping = live.ping;
  static constexpr uint8_t zero[16]{};
  const bool relayed = (info.flags & kInfoRelayed) || info.pop_relay;
  if (relayed) p.snm = Route::Relay;
  else if (std::memcmp(info.remote.ip, zero, 16) == 0) p.snm = Route::None;   // connected, route not chosen yet
  else if (Mapped(info.remote)) {
    p.snm = PrivateV4(V4(info.remote)) ? Route::Private : Route::Public;
    p.snm_address = Address(V4(info.remote), info.remote.port);
  } else {
    p.snm = (info.remote.ip[0] & 0xfe) == 0xfc || (info.remote.ip[0] == 0xfe && (info.remote.ip[1] & 0xc0) == 0x80)
        ? Route::Private : Route::Public;
    std::snprintf(p.snm_address.value, sizeof p.snm_address.value, "ipv6");
  }
}
inline void ReadLegacy(bool known, const LegacyState& s, Peer& p) {
  p.legacy_address = Address(known && s.active && !s.relay ? s.ip : 0, s.port);
  if (!known || !s.active) return;
  p.legacy = s.relay ? Route::Relay : !s.ip ? Route::None : PrivateV4(s.ip) ? Route::Private : Route::Public;
}

using SetInt = bool (*)(void* utils, int value, int32_t data);
using GetValue = int (*)(void* utils, int value, int scope, intptr_t object, int* type, void* data, size_t* bytes);

struct Setting {
  int id, wanted;
  int before = 0;          // what was in effect before the last write
  bool known = false, written = false, ok = false;
};
inline bool ReadSetting(void* utils, GetValue get, int id, int* out) {
  int type = 0; int32_t value = 0; size_t bytes = sizeof value;
  if (get(utils, id, kScopeGlobal, 0, &type, &value, &bytes) < 1 || type != kTypeInt32) return false;
  *out = value;
  return true;
}
// Writes only when the value in effect is another one, then reads it back. True = it was written this time.
inline bool Apply(void* utils, SetInt set, GetValue get, Setting& s) {
  int now = 0;
  s.known = ReadSetting(utils, get, s.id, &now);
  s.written = false;
  if (s.known && now == s.wanted) { s.ok = true; return false; }
  s.before = now;
  s.written = set(utils, s.id, s.wanted);
  s.ok = s.written && ReadSetting(utils, get, s.id, &now) && now == s.wanted;
  return true;
}

// Seamless's team room, opened by its owner so that teammates need not be Steam friends. The expedition room is left
// alone: the game makes it public or invisible (nightreign.exe 0x259199b), and both let anyone with the ID in. It must
// not become a second regular room either, a player can be in only one.
struct Door { uint64_t opened = 0, next = 0; unsigned failures = 0; };
inline bool DoorDue(Door& d, uint64_t room, uint64_t owner, uint64_t self, uint64_t now) {
  if (!room || !self || owner != self) { d.opened = 0; return false; }   // a new owner opens it again
  return room != d.opened && now >= d.next;
}
inline void DoorDone(Door& d, uint64_t room, bool ok, uint64_t now) {
  if (ok) { d.opened = room; d.failures = 0; d.next = 0; }
  else { ++d.failures; d.next = now + 5000; }
}

// The launcher says again every few seconds that my Steam room takes anyone. Unsaid for this long (launcher closed or gone,
// "off" lost), the next room is an ordinary one.
constexpr uint64_t kRoomLeaseMs = 20000;
inline uint64_t LeaseUntil(bool open, uint64_t now) { return open ? now + kRoomLeaseMs : 0; }
inline bool LeaseHeld(uint64_t until, uint64_t now) { return now < until; }

}  // namespace revenantfix::steam_lan

namespace revenantfix::internal {
bool SteamLanActive() noexcept;
// A Steam room whose people need not be Steam friends: the launcher turns it on for the room it is in, also while the game
// runs, and keeps saying so (kRoomLeaseMs). Only the team room is opened; Steam picks its routes as always.
bool SteamRoomActive() noexcept;             // either kind
void SetSteamRoomOpen(bool open) noexcept;
void TickSteamLan();       // control thread, about every 100 ms
}  // namespace revenantfix::internal
