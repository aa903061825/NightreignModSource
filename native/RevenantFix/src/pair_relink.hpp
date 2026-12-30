#pragma once
#include "core.hpp"
namespace revenantfix::internal::pair_relink {
inline constexpr uint16_t packet_type = 33;
void Install(bool correct_image);
void Receive(uint64_t sender, const void* data, uint64_t size, bool legacy);
void Dispatch(uint64_t now);
bool Consume(void* manager, const uint64_t* peer, const uint64_t* owner, uint8_t role);
void OnBindings(uint64_t now, const BhrcNativeExpeditionAuthorityState& a,
                const BhrcPlayerIdentitySnapshot* identities, unsigned count);
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
void Test(bool negative);
#endif
}
