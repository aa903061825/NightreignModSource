#pragma once
#include <cstdint>

namespace revenantfix::internal {
struct BhrcWorldReadiness {
  bool registered = false;
  bool stable = false;
  bool promoted = false;
  uint64_t tick = 0;
};

// A mode-1 returning owner can register its local base before authority commit.
// Commit explicitly promotes that exact registration; both readiness consumers
// must recognize it under the same authority and live world object.
template <class State>
BhrcWorldReadiness EvaluateBhrcWorldReadiness(
    const State& state, uint64_t authority, const void* world,
    uint64_t now, uint64_t stable_ms) {
  BhrcWorldReadiness out{};
  if (authority == 0 || world == nullptr ||
      state.authority_commit_seq != authority) return out;
  const bool ordinary = state.registration_seq > state.commit_registration_seq &&
      state.last_registered_world_chr_man == world;
  const bool promoted = state.local_base_registration_seq >
      state.commit_local_base_registration_seq &&
      state.last_local_base_world_chr_man == world &&
      state.last_local_base_authority_seq == authority;
  out.registered = ordinary || promoted;
  out.promoted = !ordinary && promoted;
  out.tick = ordinary ? state.last_registration_tick_ms
      : (promoted ? state.last_local_base_registration_tick_ms : 0);
  out.stable = out.registered && out.tick != 0 && now >= out.tick &&
      now - out.tick >= stable_ms;
  return out;
}
}  // namespace revenantfix::internal
