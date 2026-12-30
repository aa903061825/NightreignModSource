#include "core.hpp"
#include "coop_guard.hpp"
#include "coop_guard_abi.h"
#include <atomic>
#include <mutex>

namespace revenantfix::internal {
namespace {
std::once_flag startup;
std::atomic<bool> enabled{false};
}

void StartCoopGuard() {
  std::call_once(startup, [] {
    wchar_t value[2]{};
    enabled = GetEnvironmentVariableW(L"ELDENNR_COOP_GUARD", value, 2) == 1 && value[0] == L'1';
  });
}

bool CoopGuardEnabled() noexcept { return enabled.load(); }
bool IsCoopGuardPacket(uint16_t type) noexcept {
  return type == kRevenantFixSteamControlPacketTypeCoopGuardReport ||
         type == kRevenantFixSteamControlPacketTypeCoopGuardVote ||
         type == kRevenantFixSteamControlPacketTypeCoopGuardHello ||
         type == kRevenantFixSteamControlPacketTypeCoopGuardRoom ||
         type == kRevenantFixSteamControlPacketTypeCoopGuardTree;
}

void SetCoopGuardRoom(bool) {}
void TickCoopGuardMainThread() {}
bool CoopGuardRefusesJoin(uint64_t, const char*) { return false; }
bool CoopGuardBlocksReturn(uint64_t, uint64_t, const char*) { return false; }
bool HandleCoopGuardPacket(uint64_t, uint16_t type, const void*, size_t) {
  return IsCoopGuardPacket(type);
}
}  // namespace revenantfix::internal

using eldennr::coop_guard_abi::StatusV1;
extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_CoopGuardStatusV1(StatusV1* out) {
  if (!out || out->version != 1 || out->size != sizeof(StatusV1)) return 0;
  *out = StatusV1{};
  return 1;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_CoopGuardSwitchV1() {
  return revenantfix::internal::CoopGuardEnabled() ? 1u : 0u;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_CoopGuardVoteV1(std::uint32_t) {
  return 0;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_CoopGuardTreeV1(
    std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t) { return 0; }

extern "C" __declspec(dllexport) std::uint32_t __cdecl EldenNR_CoopGuardSilentV1(
    std::uint64_t* subject, std::uint32_t* serial) {
  if (subject) *subject = 0;
  if (serial) *serial = 0;
  return 0;
}
