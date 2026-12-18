#pragma once
#include <cstdint>

namespace eldennr::lan {
enum ReadinessFlag : std::uint32_t {
    UserUnavailable=1, CharacterLoading=2, HooksUnavailable=4,
    IdentityMismatch=8, ModeMismatch=16, RecoveryBusy=32
};
struct ReadinessInput {
    std::uint64_t liveSelf=0, observedSelf=0;
    bool characterLoaded=false, hooksReady=false, backendMatches=false, recoveryPending=false;
};
inline std::uint32_t ReadinessFlags(const ReadinessInput& in) noexcept {
    return (!in.liveSelf ? UserUnavailable : 0u) |
        (!in.characterLoaded ? CharacterLoading : 0u) |
        (!in.hooksReady ? HooksUnavailable : 0u) |
        (in.observedSelf && in.liveSelf && in.observedSelf!=in.liveSelf ? IdentityMismatch : 0u) |
        (!in.backendMatches ? ModeMismatch : 0u) |
        (in.recoveryPending ? RecoveryBusy : 0u);
}
// A hall has no expedition B. Success still requires the game's live member
// record, world character and party slot, plus a new real NRSC lobby scan.
inline bool ConfirmedHall(const Status& s, bool nativePartyMember,
    bool nativePeerActive, bool freshScan) noexcept {
    return s.targetMaster && s.master==s.targetMaster && s.owner==s.targetOwner &&
        !s.targetExpedition && !s.expedition && s.phase==2 && nativePartyMember &&
        nativePeerActive && freshScan;
}
}
