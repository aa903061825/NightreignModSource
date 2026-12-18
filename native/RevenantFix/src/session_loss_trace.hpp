#pragma once
#include <cstdint>

namespace revenantfix::internal::session_loss {
void Install();
void Controller(void* controller);
void AfterLossCheck(void* controller, const void* caller);
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void TestTrace();
#endif
}
