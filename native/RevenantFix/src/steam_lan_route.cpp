#include "core.hpp"
#include "steam_lan_route.hpp"
#include "peer_session/PeerSessionRuntime.hpp"
#include <atomic>

namespace revenantfix::internal {
namespace {
using namespace revenantfix::steam_lan;

struct SteamLanApi {
  void* utils = nullptr;
  void* messages = nullptr;
  void* networking = nullptr;
  SetInt set = nullptr;
  GetValue get = nullptr;
  int (*session)(void*, const peer_session::Identity*, ConnectionInfo*, RealTimeStatus*) = nullptr;
  bool (*legacy)(void*, uint64_t, LegacyState*) = nullptr;
  void* rooms = nullptr;
  uint64_t (*owner)(void*, uint64_t) = nullptr;
  bool (*set_type)(void*, uint64_t, int) = nullptr;
};

bool ReadSteamLanSwitch() noexcept {
  wchar_t on[4]{}, mode[16]{};
  return GetEnvironmentVariableW(L"ELDENNR_STEAM_LAN", on, _countof(on)) == 1 && on[0] == L'1' &&
      GetEnvironmentVariableW(L"ELDENNR_LAN_MODE", mode, _countof(mode)) == 5 && _wcsicmp(mode, L"steam") == 0;
}

// Null until the game itself has started Steam (GetHSteamUser is 0 before SteamAPI_Init).
bool BindSteamLan(SteamLanApi& api) {
  HMODULE dll = GetModuleHandleW(L"steam_api64.dll");
  if (!dll) return false;
  const auto at = [dll](const char* name) { return GetProcAddress(dll, name); };
  const auto user = reinterpret_cast<SteamApiGetHSteamUserFn>(at("SteamAPI_GetHSteamUser"));
  if (!user || !user()) return false;
  const auto open = [&](std::initializer_list<const char*> names) -> void* {
    for (const char* name : names)
      if (const auto get = reinterpret_cast<void* (*)()>(at(name)))
        if (void* object = get()) return object;
    return nullptr;
  };
  api.utils = open({"SteamAPI_SteamNetworkingUtils_SteamAPI_v004", "SteamAPI_SteamNetworkingUtils_v004", "SteamAPI_SteamNetworkingUtils_SteamAPI_v003", "SteamAPI_SteamNetworkingUtils_v003"});
  api.messages = open({"SteamAPI_SteamNetworkingMessages_SteamAPI_v002", "SteamAPI_SteamNetworkingMessages_v002"});
  api.networking = open({"SteamAPI_SteamNetworking_v006"});
  api.set = reinterpret_cast<SetInt>(at("SteamAPI_ISteamNetworkingUtils_SetGlobalConfigValueInt32"));
  api.get = reinterpret_cast<GetValue>(at("SteamAPI_ISteamNetworkingUtils_GetConfigValue"));
  api.session = reinterpret_cast<decltype(api.session)>(at("SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo"));
  api.legacy = reinterpret_cast<decltype(api.legacy)>(at("SteamAPI_ISteamNetworking_GetP2PSessionState"));
  api.rooms = open({"SteamAPI_SteamMatchmaking_v009"});
  api.owner = reinterpret_cast<decltype(api.owner)>(at("SteamAPI_ISteamMatchmaking_GetLobbyOwner"));
  api.set_type = reinterpret_cast<decltype(api.set_type)>(at("SteamAPI_ISteamMatchmaking_SetLobbyType"));
  return SteamLanActive() ? api.utils && api.set && api.get : api.rooms && api.owner && api.set_type;
}

struct SteamLanState {
  SteamLanApi api{};
  bool bound = false, waiting_noted = false, failed_noted = false;
  uint64_t started = 0, next_config = 0, next_peers = 0, next_room = 0, heartbeat = 0;
  Door door{};
  unsigned rewrites = 0;
  Setting ice{kIceEnable, kIcePrivate}, sdr{kSdrPenalty, kSdrPenaltyMs};
  uint64_t ids[peer_session::kPeerSlots]{};
  Peer peers[peer_session::kPeerSlots]{};
};
SteamLanState steam_lan_state;
std::atomic<uint64_t> steam_room_until{0};

bool SteamRoomLeased() noexcept { return LeaseHeld(steam_room_until.load(), GetTickCount64()); }

void ApplySteamLan(SteamLanState& s, bool first) {
  for (Setting* one : {&s.ice, &s.sdr}) {
    if (!Apply(s.api.utils, s.api.set, s.api.get, *one) && !first) continue;
    if (!first && (++s.rewrites > 20)) continue;   // something else keeps writing it: 20 lines say so
    if (one->ok) Log("STEAM_LAN setting id=%d value=%d before=%d known=%d edge=%s", one->id, one->wanted,
                     one->written ? one->before : one->wanted, one->known ? 1 : 0, first ? "first" : "rewritten");
    else if (!s.failed_noted || first)
      LogWarn("STEAM_LAN setting_failed id=%d value=%d before=%d known=%d written=%d", one->id, one->wanted,
              one->before, one->known ? 1 : 0, one->written ? 1 : 0);
    s.failed_noted |= !one->ok;
  }
}

void LogSteamLanPeers(SteamLanState& s, uint64_t now) {
  const bool beat = now >= s.heartbeat;
  if (beat) s.heartbeat = now + 30000;
  uint64_t ids[peer_session::kPeerSlots]{};
  const uint32_t count = peer_session::KnownPeers(ids, peer_session::kPeerSlots);
  for (uint32_t i = 0; i < count; ++i) {
    Peer p;
    int state = 0;
    ConnectionInfo info{};
    RealTimeStatus live{};
    if (s.api.messages && s.api.session) {
      peer_session::Identity id{};
      id.steam_id = ids[i];
      state = s.api.session(s.api.messages, &id, &info, &live);
    }
    ReadSnm(state, info, live, p);
    LegacyState old{};
    ReadLegacy(s.api.networking && s.api.legacy && s.api.legacy(s.api.networking, ids[i], &old), old, p);
    const bool fresh = s.ids[i] != ids[i];
    const bool idle = !p.snm_state && p.legacy == Route::None;
    if (!fresh && p == s.peers[i] && (!beat || idle)) continue;
    s.ids[i] = ids[i];
    s.peers[i] = p;
    Log("STEAM_LAN peer=%016llx messages=%s state=%d addr=%s relay=%s ping=%d legacy=%s legacyAddr=%s edge=%s",
        static_cast<unsigned long long>(ids[i]), Name(p.snm), p.snm_state, p.snm_address.value, p.relay.value, p.ping,
        Name(p.legacy), p.legacy_address.value, beat ? "beat" : "change");
  }
}

void OpenOwnRoom(SteamLanState& s, uint64_t now) {
  if (!s.api.rooms || !s.api.owner || !s.api.set_type) return;
  const auto room = ReadBhrcNrscOwnershipSnapshot();
  const uint64_t owner = room.master_lobby ? s.api.owner(s.api.rooms, room.master_lobby) : 0;
  if (!DoorDue(s.door, room.master_lobby, owner, room.local_steam_id, now)) return;
  const bool ok = s.api.set_type(s.api.rooms, room.master_lobby, kLobbyPublic);
  DoorDone(s.door, room.master_lobby, ok, now);
  if (ok || s.door.failures <= 5)
    Log("STEAM_LAN room=%016llx open=%d failures=%u", static_cast<unsigned long long>(room.master_lobby), ok ? 1 : 0,
        s.door.failures);
}

void TickSteamLanBody(SteamLanState& s, uint64_t now) {
  if (!s.started) s.started = now;
  if (!s.bound) {
    if (now < s.next_config) return;
    s.next_config = now + 250;
    if (!BindSteamLan(s.api)) {
      if (!s.waiting_noted && now - s.started > 60000) {
        s.waiting_noted = true;
        LogWarn("STEAM_LAN no_interface utils=%p set=%p get=%p rooms=%p", s.api.utils,
                reinterpret_cast<void*>(s.api.set), reinterpret_cast<void*>(s.api.get), s.api.rooms);
      }
      return;
    }
    s.bound = true;
    if (SteamLanActive()) ApplySteamLan(s, true);
    s.next_config = now + 5000;
    return;
  }
  if (SteamLanActive() && now >= s.next_config) { s.next_config = now + 5000; ApplySteamLan(s, false); }
  if (now >= s.next_room) { s.next_room = now + 500; OpenOwnRoom(s, now); }
  if (now >= s.next_peers) { s.next_peers = now + 2000; LogSteamLanPeers(s, now); }
}
}  // namespace

bool SteamLanActive() noexcept {
  static const bool on = ReadSteamLanSwitch();
  return on;
}

bool SteamRoomActive() noexcept { return SteamLanActive() || SteamRoomLeased(); }

// Pipe thread. The control thread opens the room on its next pass; a room already open to anyone stays so after "off",
// what it was before is Seamless's and not known here.
void SetSteamRoomOpen(bool open) noexcept {
  steam_room_until.store(LeaseUntil(open, GetTickCount64()));
}

void TickSteamLan() {
  static bool broken = false, noted = false;
  if (const bool open = SteamRoomLeased(); open != noted) {
    noted = open;
    if (open && !g_config.enable_logging) {   // test: joins and routes show only in this log
      g_config.enable_logging = true;
      OpenLog();
    }
    Log("STEAM_ROOM open_to_all=%d", open ? 1 : 0);
  }
  if (broken || !SteamRoomActive()) return;
  __try {
    TickSteamLanBody(steam_lan_state, GetTickCount64());
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    broken = true;
    LogWarn("STEAM_LAN stopped reason=exception code=%08lx", GetExceptionCode());
  }
}
}  // namespace revenantfix::internal
