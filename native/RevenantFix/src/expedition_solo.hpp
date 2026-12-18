#pragma once
#include <cstdint>

namespace revenantfix::internal::expedition_solo {
void FinishInstall(bool verified, const char* result, uintptr_t bad, int status);
void AfterUpdate();
void Flow(uintptr_t flow);
void ExplicitLeave(uintptr_t manager);
void Left(uint64_t lobby, void* manager, uint32_t id);
void Retired(void* manager, uint64_t seq);
void TornDown(void* manager);
uint64_t BeginClear(uintptr_t session, uintptr_t caller);
void EndClear(uint64_t token);
void Cancel(const char* reason);
void Pause(const char* reason);
void TitleRequest();
void Traffic(const char* reason);
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void Test(bool logOnly);
#endif
}
