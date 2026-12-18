#include "../src/reconnect_world_readiness.hpp"
#include <cstdio>
#include <cstdlib>
using namespace revenantfix::internal;
struct State {
  uint64_t authority_commit_seq{}, registration_seq{}, commit_registration_seq{};
  const void* last_registered_world_chr_man{};
  uint64_t last_registration_tick_ms{}, local_base_registration_seq{},
      commit_local_base_registration_seq{};
  const void* last_local_base_world_chr_man{};
  uint64_t last_local_base_authority_seq{}, last_local_base_registration_tick_ms{};
};
int main() {
  unsigned checks = 0;
  auto check = [&](bool ok, const char* why) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "WORLD_READINESS_FAIL %s\n", why); std::abort(); }
  };
  int world{}, other{};
  State s{5,3,3,&world,1000,1,0,&world,5,1000};
  auto eval = [&](uint64_t authority=5, const void* live=nullptr,
                  uint64_t now=10375) {
    return EvaluateBhrcWorldReadiness(s, authority, live ? live : &world, now, 1000);
  };
  auto r=eval();
  check(r.registered && r.stable && r.promoted, "incident: 3==3 with promoted local base 1>0");
  s.last_local_base_authority_seq=4;
  check(!eval().registered, "stale promoted authority");
  s.last_local_base_authority_seq=5;
  check(!eval(6).registered, "foreign current authority");
  check(!eval(0).registered, "cleared authority");
  check(!eval(5,&other).registered, "old world object");
  s.local_base_registration_seq=0;
  check(!eval().registered, "missing local base promotion");
  s.local_base_registration_seq=1;
  check(!eval(5,nullptr,1999).stable, "stable delay retained");
  check(eval(5,nullptr,2000).stable, "stable delay boundary");
  check(!eval(5,nullptr,999).stable, "clock cannot underflow");
  s.last_local_base_registration_tick_ms=0;
  check(!eval().stable, "missing registration time");
  s.registration_seq=4;
  check(eval().stable && !eval().promoted, "ordinary postcommit route retained");
  s.last_registered_world_chr_man=&other;
  s.last_local_base_registration_tick_ms=1000;
  check(eval().stable && eval().promoted, "promoted exact world replaces stale ordinary object");
  check(!EvaluateBhrcWorldReadiness(s,5,nullptr,10375,1000).registered, "null live world rejected");
  std::printf("WORLD_READINESS_SELFTEST_PASS checks=%u\n",checks);
}
