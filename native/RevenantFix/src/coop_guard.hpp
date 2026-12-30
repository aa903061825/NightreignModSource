#pragma once
#include <cstddef>
#include <cstdint>
namespace revenantfix::internal {
void StartCoopGuard();
void SetCoopGuardRoom(bool enabled);
bool CoopGuardEnabled() noexcept;
bool IsCoopGuardPacket(uint16_t type) noexcept;
// Game thread, once per main update (reconnect_fix.cpp, after TickLanPartyMainThread).
void TickCoopGuardMainThread();
// Steam control packets 30-32, 34-35; the caller already checked the Steam sender.
bool HandleCoopGuardPacket(uint64_t sender, uint16_t type, const void* payload, size_t size);
// A join this machine asked for (LAN / hall). true = refused (the notice card shows why).
bool CoopGuardRefusesJoin(uint64_t master, const char* path);
// 回到上一局 at startup: true = do not rejoin (this game found a modifier, or was voted out of that room).
bool CoopGuardBlocksReturn(uint64_t master, uint64_t expedition, const char* path);
// lan_party.cpp: takes back nrsc's queued 333 join intent (any source). true = one was queued.
bool WithdrawQueuedUserJoinIntent(const char* reason) noexcept;
}  // namespace revenantfix::internal
