#pragma once
#include <cstdint>

namespace revenantfix::internal {
// These helpers publish complete transport observations. Never hold their
// lock while calling Steam, a game function, another RF lock, or file I/O.
NrscSteamControlRuntimeState SnapshotNrscSteamControlState();
void PublishNrscLobbySnapshot(uint64_t master, uint64_t owner, uint64_t local,
    uint64_t observed = 0, void* scan = nullptr, void* matchmaking = nullptr);
void PublishNrscMatchmaking(void* matchmaking);
void PublishNrscMemberContext(void* context);
bool CommitNrscSteamOwner(uint64_t master, uint64_t generation,
    uint64_t revision, uint64_t owner, NrscSteamControlRuntimeState* before);
void PublishNrscExpedition(uint64_t master, uint64_t expedition);
void RetireNrscExpedition(uint64_t master, uint64_t expedition);

bool InitializeRevenantDirectory();
void LogWarnThrottled(const char* category, const char* format, ...);

// Opening the lobby is a separate, bounded, idempotent operation after the
// authority commit. Failed attempts remain pending even when owner == owner.
bool TryReopenBhrcMasterLobbyInvitationsOnce(
    const BhrcNativeExpeditionAuthorityState& previous,
    const BhrcNativeExpeditionAuthorityState& committed);
bool AdvanceBhrcInviteReopenRetry();
struct BhrcInviteRetryDiagnostics {
  uint64_t serial = 0;
  uint32_t attempts = 0;
  bool pending = false;
  bool completed = false;
  bool cancelled = false;
  bool exhausted = false;
  uint64_t next_attempt_ms = 0;
};
BhrcInviteRetryDiagnostics SnapshotBhrcInviteRetryDiagnostics();

#ifdef ELDENNR_RF_MAINTENANCE_TESTING
using BhrcInviteAttemptTestFn = bool(*)(
    const BhrcNativeExpeditionAuthorityState&,
    const BhrcNativeExpeditionAuthorityState&);
void ConfigureBhrcInviteRetryTestHooks(BhrcInviteAttemptTestFn attempt,
    bool (*live)(), uint64_t (*clock)());
#endif
}  // namespace revenantfix::internal
