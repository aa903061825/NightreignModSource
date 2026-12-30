#pragma once
#include <cstdint>

namespace revenantfix::internal::stale_match {
void Install();
void AfterUpdate();
void Controller(void* controller);
void Receive(void* row, uint8_t message, const void* data, int bytes, uintptr_t caller);
void Fanout(void* team, const void* vec);
void Submitted(uintptr_t caller, uint64_t lobby, int token, void* manager);
void MemberEvent(uint64_t lobby, uint64_t peer, uint32_t flags);
void Removed(uint32_t id, uint64_t peer);
bool Trace(uintptr_t session, uintptr_t& manager, uint32_t id, uint64_t& lobby, uint64_t& self);
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void Test();
#endif
}
