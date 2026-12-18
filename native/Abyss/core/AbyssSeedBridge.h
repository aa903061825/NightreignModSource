#pragma once
#include "abyss_golden_seed.h"

namespace abyss_core_bridge {
struct SeedState {
    U32 epoch{};
    bool preparePending{}, prepared{}, grantPending{}, granted{}, endPending{}, ended{}, failed{}, usePending{}, busy{};
};
inline SeedState seed;
inline U32 SeedStatus(U32 epoch) noexcept {
    if (!epoch || epoch != seed.epoch) return 0;
    return (seed.prepared ? abyss_reward_abi::Prepared : 0u) |
           (seed.granted ? abyss_reward_abi::OpeningGranted : 0u) |
           (seed.failed ? abyss_reward_abi::SeedFailed : 0u) |
           (seed.ended ? abyss_reward_abi::Ended : 0u);
}
}

// Caller threads only request lifecycle operations. Opening construction and cleanup belong to the native carry callback.
// Core only adopts that readback; manual success-only debit stays on update.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssSeedV1(U32 action, U32 epoch) noexcept {
    using namespace abyss_reward_abi;
    if (!epoch || action < static_cast<U32>(SeedAction::PrepareRun) || action > static_cast<U32>(SeedAction::Query))
        return static_cast<U32>(Result::Invalid);
    AcquireSRWLockExclusive(&abyss_core_bridge::lock);
    if (action == static_cast<U32>(SeedAction::Query)) {
        const U32 status = abyss_core_bridge::SeedStatus(epoch);
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return status;
    }
    if (!installed.load(std::memory_order_acquire) || !ready.load(std::memory_order_acquire) || faulted.load()) {
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::NotReady);
    }
    auto& state = abyss_core_bridge::seed;
    if (state.busy) {
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::NotReady);
    }
    if (action == static_cast<U32>(SeedAction::PrepareRun)) {
        if (state.epoch != epoch) {
            const auto cancelled = abyss_core_bridge::queue.Size();
            abyss_core_bridge::queue.Clear();
            abyss_core_bridge::runContext = {};
            state = {}; state.epoch = epoch; state.preparePending = true;
            Log("ABYSS_SEED_PREPARE_QUEUED|run=%u|old_rewards_cancelled=%zu|native_opening_receipt_only|inventory_not_changed_on_caller", epoch, cancelled);
        }
    } else if (state.epoch != epoch || state.ended) {
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::NotReady);
    } else if (action == static_cast<U32>(SeedAction::GrantOpening)) {
        if (!state.prepared || state.endPending || state.failed) {
            ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::NotReady);
        }
        if (!state.granted) state.grantPending = true;
    } else if (action == static_cast<U32>(SeedAction::EndRun)) {
        state.preparePending = false; state.grantPending = false; state.endPending = true;
        state.usePending = false; abyss_core_bridge::queue.Clear();
        abyss_core_bridge::runContext.active = false;
    }
    ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::Queued);
}

static void TickAbyssSeed(UP data, UP player, U32 role) {
    using namespace abyss_core_bridge;
    AcquireSRWLockShared(&lock); const auto pending = seed; ReleaseSRWLockShared(&lock);
    if (!pending.epoch || (pending.failed && !pending.endPending) || pending.ended ||
        (!pending.preparePending && !pending.grantPending && !pending.endPending)) return;
    if (!data || !player || data != LocalData() || player != LocalPlayer() || role != LocalSlot(data) ||
        !ready.load(std::memory_order_acquire) || readyData.load() != data ||
        stone.stage != StoneStage::Idle || stoneRequests.load()) return;
    abyss_opening_abi::Receipt receipt{};
    const bool native=ReadNativeOpening(data,player,receipt);
    // A missing receipt cannot be repaired by adding quantity later. Retain the
    // request for diagnostics; the opening callback never replays this ticket.
    if(pending.grantPending&&(!native||receipt.tier<2))return;
    const int count=Count(data,abyss::kGoldenSeedGoods);
    if(count<0)return;
    const bool complete=!pending.grantPending||
        ((receipt.flags&abyss_opening_abi::SeedDelivered)&&receipt.seedIndex>=0&&receipt.seedCount==1&&count==1);
    AcquireSRWLockExclusive(&lock);
    if(seed.epoch!=pending.epoch||seed.busy||seed.preparePending!=pending.preparePending||
       seed.grantPending!=pending.grantPending||seed.endPending!=pending.endPending){ReleaseSRWLockExclusive(&lock);return;}
    if(pending.preparePending){seed.preparePending=false;seed.prepared=true;}
    if(pending.grantPending){seed.grantPending=false;seed.granted=complete;seed.failed=!complete;}
    if(pending.endPending){seed.endPending=false;seed.ended=true;seed.usePending=false;}
    ReleaseSRWLockExclusive(&lock);
    Log("%s|run=%u|native_serial=%llu|goods=%u|slot=%u|count=%d|complete=%u|no_inventory_mutation|opening_carry_receipt_not_quantity",
        pending.grantPending?"ABYSS_SEED_NATIVE_ADOPTED":pending.endPending?"ABYSS_SEED_NATIVE_LIFECYCLE_ENDED":"ABYSS_SEED_NATIVE_LIFECYCLE_PREPARED",
        pending.epoch,static_cast<unsigned long long>(receipt.serial),abyss::kGoldenSeedGoods,role,count,unsigned(complete));
}
