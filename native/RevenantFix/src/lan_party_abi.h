#pragma once
#include <cstdint>
// In-game LAN invitations (EldenNR-Abyss draws them). The game process reads its own LAN bridge
// state and asks for the same join the launcher button makes: identical admission, the original
// NRSC GameLobbyJoinRequested (333) route, the same confirmation and timeout.
namespace eldennr::lan_abi {
struct StatusV1 {
    std::uint32_t version = 1, size = sizeof(StatusV1);
    std::uint32_t enabled{}, ready{}, readiness{}, backend{}, joinState{}, error{}, phase{}, nativeState{};
    std::uint64_t self{}, master{}, owner{}, expedition{}, requestId{}, targetMaster{}, targetOwner{};
};
static_assert(sizeof(StatusV1) == 96);
using StatusFn = std::uint32_t(__cdecl*)(StatusV1*);   // 1 = filled; 0 = no LAN bridge in this process
// 0 = queued; otherwise eldennr::lan::Error (NotReady, BackendMismatch, Busy, StaleIdentity, ...).
using JoinFn = std::uint32_t(__cdecl*)(std::uint64_t master, std::uint64_t owner, std::uint64_t* requestId);
inline constexpr char StatusExport[] = "EldenNR_LanPartyStatusV1", JoinExport[] = "EldenNR_LanPartyJoinV1";
}  // namespace eldennr::lan_abi
