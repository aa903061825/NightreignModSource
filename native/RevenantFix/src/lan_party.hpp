#pragma once
namespace revenantfix::internal {
void StartLanParty();
void StopLanParty();
void TickLanPartyMainThread();
void ObserveLanPartyLobbyScan();
bool IsLanPartyEslBackend();
}
