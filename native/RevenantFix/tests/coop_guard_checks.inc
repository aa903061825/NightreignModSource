// One fresh ReconnectMaintenanceTests process per case. No Steam or game modules.
#include "../src/coop_guard.hpp"
#include "../src/coop_guard_abi.h"
#include <ctime>
extern "C" std::uint32_t __cdecl EldenNR_CoopGuardStatusV1(eldennr::coop_guard_abi::StatusV1*);
extern "C" std::uint32_t __cdecl EldenNR_CoopGuardVoteV1(std::uint32_t);

extern "C" std::uint32_t __cdecl EldenNR_CoopGuardSwitchV1();

namespace {
void TestCoopGuard(const std::filesystem::path& dir, const std::wstring& mode) {
  namespace G = eldennr::coop_guard_abi;
  constexpr bool selftest = false;
  const wchar_t* input = nullptr;
  if (mode == L"on") input = L"1";
  else if (mode == L"off") input = L"0";
  else if (mode == L"invalid") input = L"x";
  else if (mode == L"prefix") input = selftest ? L"01" : L"10";
  else Check(mode == L"unset", "valid guard case");
  constexpr auto env = L"ELDENNR_COOP_GUARD";
  Check(SetEnvironmentVariableW(env, input) || (!input && GetLastError()==ERROR_ENVVAR_NOT_FOUND), "set startup environment");
  const bool expected = mode == L"on" || (mode != L"off" && selftest);
  Check(!CoopGuardEnabled(), "inactive before startup");
  StartCoopGuard();
  Check(SetEnvironmentVariableW(env, expected ? L"0" : L"1") != 0, "change after startup");
  StartCoopGuard();
  Check(CoopGuardEnabled() == expected && EldenNR_CoopGuardSwitchV1() == unsigned(expected), "fixed switch");
  G::StatusV1 status;
  Check(!EldenNR_CoopGuardStatusV1(nullptr), "reject null");
  status.version = 2;
  Check(!EldenNR_CoopGuardStatusV1(&status), "reject wrong version");
  status.version = 1;
  status.size--;
  Check(!EldenNR_CoopGuardStatusV1(&status), "reject wrong size");
  for (auto type : {30, 31, 32}) {
    Check(HandleCoopGuardPacket(41, type, nullptr, 0), "consume reserved packet");
    TickCoopGuardMainThread();
    status = G::StatusV1{};
    status.stage = G::Voting;
    status.locked = status.reasons = status.votes = 1;
    status.detail[0] = 'x';
    const G::StatusV1 idle{};
    Check(EldenNR_CoopGuardStatusV1(&status) == 1 && !std::memcmp(&status, &idle, sizeof idle), "idle status");
  }
  Check(!HandleCoopGuardPacket(41, 29, nullptr, 0), "other traffic unaffected");
  Check(!EldenNR_CoopGuardVoteV1(1), "no pending vote");
  Check(!CoopGuardBlocksReturn(11, 22, "fixture") && !CoopGuardRefusesJoin(11, "fixture"), "room available");
  Check(std::filesystem::is_empty(dir), "no side effects");
}
}  // namespace
