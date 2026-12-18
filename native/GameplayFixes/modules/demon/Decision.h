#pragma once

inline bool DemonBeastShouldBorrowExecutorContext(
    const bool originalIsExecutor,
    const bool localActor,
    const bool hasRelic,
    const bool hasPrelude,
    const bool hasActiveBeast) noexcept {
    return !originalIsExecutor &&
        localActor &&
        hasRelic &&
        (hasPrelude || hasActiveBeast);
}
