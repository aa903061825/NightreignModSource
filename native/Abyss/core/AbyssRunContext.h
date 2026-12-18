#pragma once
namespace abyss_core_bridge {
struct RunContext {
    abyss_core_queue::World owner{};
    U32 epoch{}, tier{};
    ULONGLONG updated{};
    bool active{}, required{}, redTest{};
};
inline RunContext runContext;
inline constexpr ULONGLONG ContextLifetimeMs = 5000;
inline bool ContextMatches(const RunContext& context, UP data, UP player, U32 role, ULONGLONG now) noexcept {
    return context.active && context.epoch && context.owner.data == data &&
        context.owner.player == player && context.owner.slot == role &&
        now >= context.updated && now - context.updated <= ContextLifetimeMs;
}
inline abyss_core_queue::World CurrentWorld(UP data, UP player, U32 role) noexcept {
    abyss_core_queue::World world{player, data, role, ReadRewardMap()};
    AcquireSRWLockShared(&lock);
    if (ContextMatches(runContext, data, player, role, GetTickCount64())) world.confirmedRun = runContext.epoch;
    else if (runContext.required) world.map = 0xffffffffu;
    ReleaseSRWLockShared(&lock);
    return world;
}
}
