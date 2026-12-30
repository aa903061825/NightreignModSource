#pragma once
#include <cstdint>
namespace revenantfix::internal {
void StartLanParty();
void StopLanParty();
void TickLanPartyMainThread();
void ObserveLanPartyLobbyScan();
void ObserveLanPartyLobbyEnter(std::uint64_t lobby,unsigned response);
void ObserveLanPartyMember(std::uint64_t lobby,std::uint64_t member,unsigned event);
bool IsLanPartyEslBackend();
}
