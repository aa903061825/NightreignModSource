#pragma once
#include "core.hpp"

namespace revenantfix::internal {

// Shared with the metadata hooks. Only the E8 instruction is replaced.
bool InstallBhrcCallRelay(size_t slot, uintptr_t call, uintptr_t callee,
                          void* detour, const char* name);

namespace transport_diag {

enum class Event { Send6, Receive6, Window5, Remove, Authorized };
void LogPeer(Event event, uint64_t peer, LogLevel level, const char* format, ...);

struct Hex {
  char text[17] = "-1";
  Hex(uint64_t value, bool known) {
    if (known) std::snprintf(text, sizeof(text), "%016llx", value);
  }
};

void Install();
// -1 = unreadable or ambiguous, 0 = absent, 1 = exactly one connection in state 6.
int Link(const BhrcNativeExpeditionAuthorityState& a, uint64_t peer, int& sequence);
uint64_t RemovalSteamId(uintptr_t caller, const void* return_slot);
struct AdmissionFields { char text[288]{}; };
AdmissionFields Admission(const BhrcNativeExpeditionAuthorityState& authority, uint64_t steam_id);

#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void TestEvent(Event event, const void* connection);
#endif

}  // namespace transport_diag
}  // namespace revenantfix::internal
