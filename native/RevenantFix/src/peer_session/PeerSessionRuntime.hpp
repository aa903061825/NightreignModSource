#pragma once
#include <windows.h>
#include "PeerSessionPolicy.hpp"
namespace peer_session {
using LogSink = void (*)(const char*);
bool Install(void* interface_ptr, bool fixture = false);
void SetEnabled(bool value);
void SetLogSink(LogSink sink);
int HookSend(void*, const Identity*, const void*, uint32_t, int, int);
void Tick(void* interface_ptr, bool bridge_ready, LogSink sink);
// Legacy ISteamNetworking flat API (CSteamID passed as uint64).
struct LegacyApi {
    void* net = nullptr;
    bool (*send)(void*, uint64_t, const void*, uint32_t, int, int) = nullptr;
    bool (*available)(void*, uint32_t*, int) = nullptr;
    bool (*read)(void*, void*, uint32_t, uint32_t*, uint64_t*, int) = nullptr;
};
// One-way SNM lane repair (LaneRepair.hpp). Call about every 100 ms on the
// thread that calls Tick, after the hook is installed.
void FastTick(uint64_t local_steam_id, const LegacyApi* legacy);
// Teammates this process has sent to through the hooked interface (LaneSlot order, stable).
constexpr uint32_t kPeerSlots = 16;
uint32_t KnownPeers(uint64_t* out, uint32_t capacity);
#ifdef PEER_SESSION_FIXTURE
void TickForTesting(void*, bool, LogSink, bool duplicate = false);
void SetLaneRepairForTesting(bool repair);
uint32_t HeldCountForTesting(uint64_t peer);
#endif
}
