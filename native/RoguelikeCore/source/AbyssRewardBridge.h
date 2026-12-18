#pragma once
#include "AbyssRewardQueue.h"
#include "AbyssRewardPolicy.generated.h"
#include "abyss_reward_api.h"

namespace abyss_core_bridge {
inline SRWLOCK lock = SRWLOCK_INIT;
inline abyss_core_queue::Queue<> queue;
}
#include "AbyssRunContext.h"
#include "AbyssOpeningReceipt.h"
#include "AbyssSeedBridge.h"
#include "AbyssTalismanBridge.h"
// Defined after the talisman pouch route (AbyssSeedScarab.h); runs on the Core update thread only.
U32 AbyssSeedTalismanBonus(UP player, UP data, U32 role) noexcept;

extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssRunContextV1(U32 action, U32 epoch, U32 tier) noexcept {
    using namespace abyss_reward_abi;
    using namespace abyss_core_bridge;
    if (!epoch || tier > 64 || (action != U32(ContextAction::ConfirmActive) && action != U32(ContextAction::Suspend) && action != U32(ContextAction::ConfirmRedTestActive)) ||
        (action == U32(ContextAction::ConfirmRedTestActive) && !abyss_core_policy::RedRewardTests))
        return U32(Result::Invalid);
    if (action == U32(ContextAction::Suspend)) {
        AcquireSRWLockExclusive(&lock);
        if (seed.epoch == epoch) {
            runContext.epoch = epoch; runContext.active = false; runContext.required = true;
            queue.Clear(); if(!seed.busy)seed.usePending = false;
        }
        ReleaseSRWLockExclusive(&lock); return U32(Result::Queued);
    }
    if (!installed.load() || !ready.load() || faulted.load()) return U32(Result::NotReady);
    const UP data = LocalData(), player = LocalPlayer(); const U32 role = LocalSlot(data), map = ReadRewardMap();
    if (!data || !player || role < 1 || role > 6 || readyData.load() != data || map == 0 || map == 0x0a000000u)
        return U32(Result::NotReady);
    AcquireSRWLockExclusive(&lock);
    if (seed.epoch != epoch || seed.endPending || seed.ended) {
        ReleaseSRWLockExclusive(&lock); return U32(Result::NotReady);
    }
    const bool changed = !runContext.active || runContext.epoch != epoch || runContext.owner.data != data ||
        runContext.owner.player != player || runContext.owner.slot != role || runContext.tier != tier ||
        runContext.redTest != (action == U32(ContextAction::ConfirmRedTestActive));
    const bool redTest = action == U32(ContextAction::ConfirmRedTestActive);
    runContext = {{player,data,role,map,epoch},epoch,tier,GetTickCount64(),true,true,redTest};
    ReleaseSRWLockExclusive(&lock);
    if (changed) Log("ABYSS_RUN_CONTEXT|run=%u|tier=%u|slot=%u|map=%08x|red_test=%u|confirmed_N_heartbeat|inventory_unchanged", epoch,tier,role,map,unsigned(redTest));
    return U32(Result::Queued);
}
U32 AbyssRedRewardChoiceMarkerGoods() noexcept {return abyss_core_policy::RedMarkerGoods;}
bool AbyssRedRewardChoiceContext(U32& epoch,U32& map) noexcept {
    epoch=0;map=0xffffffffu;
    using namespace abyss_core_bridge;
    if constexpr (!abyss_core_policy::RedChoice || !abyss_core_policy::RedMarkerGoods) return false;
    if (!installed.load() || !ready.load() || faulted.load()) return false;
    const UP data = LocalData(), player = LocalPlayer(); const U32 role = LocalSlot(data);
    const U32 nativeMap=ReadRewardMap();
    if(!data || !player || readyData.load() != data || nativeMap==0 || nativeMap==0x0a000000u)return false;
    AcquireSRWLockShared(&lock);
    const bool active = runContext.tier >= abyss_core_policy::RedMinimumTier &&
        seed.epoch==runContext.epoch && !seed.ended && !seed.endPending &&
        ContextMatches(runContext,data,player,role,GetTickCount64());
    if(active){epoch=runContext.epoch;map=nativeMap;}
    ReleaseSRWLockShared(&lock); return active;
}
bool AbyssQueueRedRewardChoice(U32 epoch,UP source,U32 markerGoods,U32 identity) noexcept {
    using namespace abyss_core_bridge;
    if constexpr (!abyss_core_policy::RedChoice || !abyss_core_policy::RedMarkerGoods)return false;
    if(!epoch || !source || U32(source)==0xffffffffu ||
       markerGoods!=abyss_core_policy::RedMarkerGoods || !installed.load() || !ready.load() || faulted.load())return false;
    const UP data=LocalData(),player=LocalPlayer();const U32 role=LocalSlot(data);
    const auto world=CurrentWorld(data,player,role);
    if(!world.Valid() || world.confirmedRun!=epoch || readyData.load()!=data)return false;
    const auto now=GetTickCount64();
    AcquireSRWLockExclusive(&lock);
    const bool current=runContext.epoch==epoch && runContext.tier>=abyss_core_policy::RedMinimumTier &&
        seed.epoch==epoch && !seed.ended && !seed.endPending && ContextMatches(runContext,data,player,role,now);
    // Reason 6 is internal-only. The public export cannot enqueue this route.
    const bool admitted=current && queue.Push({world,abyss_core_policy::RedChoice,6u,now,0u});
    ReleaseSRWLockExclusive(&lock);
    Log("ABYSS_RED_CHOICE_QUEUED|run=%u|source=%llx|identity=%08x|marker_goods=%u|lot=%u|slot=%u|queued=%u|local_owner_revalidated|factory_on_update_only",
        epoch,static_cast<unsigned long long>(source),identity,markerGoods,abyss_core_policy::RedChoice,role,unsigned(admitted));
    return admitted;
}

// The export only admits a local request. The native factory remains exclusively
// on Core's already-installed update callback, exactly like the tested F6 path.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssRewardV1(U32 lot, U32 reason) noexcept {
    using abyss_reward_abi::Result;
    if (!abyss_core_policy::PairAllowed(lot, reason)) return static_cast<U32>(Result::Invalid);
    if (!installed.load(std::memory_order_acquire) || !ready.load(std::memory_order_acquire) || faulted.load())
        return static_cast<U32>(Result::NotReady);
    const UP data = LocalData(), player = LocalPlayer();
    const auto world = abyss_core_bridge::CurrentWorld(data, player, LocalSlot(data));
    if (!world.Valid() || data != readyData.load(std::memory_order_acquire) || !ready.load())
        return static_cast<U32>(Result::NotReady);
    AcquireSRWLockExclusive(&abyss_core_bridge::lock);
    const bool seedUse = reason == static_cast<U32>(abyss_reward_abi::Reason::GoldenSeedUse);
    auto& seed = abyss_core_bridge::seed;
    if (seedUse && (!seed.prepared || !seed.granted || seed.ended || seed.endPending || seed.failed || seed.usePending ||
                    seed.busy || Count(data, abyss::kGoldenSeedGoods) < 1)) {
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock); return static_cast<U32>(Result::NotReady);
    }
    const abyss_core_queue::Request request{world, lot, reason, GetTickCount64(), seedUse ? seed.epoch : 0u};
    const bool admitted = abyss_core_bridge::queue.Push(request);
    if (admitted && seedUse) seed.usePending = true;
    ReleaseSRWLockExclusive(&abyss_core_bridge::lock);
    if (admitted) Log("ABYSS_REWARD_QUEUED|lot=%u|reason=%u|slot=%u|map=%08x|factory_not_called_on_caller", lot, reason, world.slot, world.map);
    return static_cast<U32>(admitted ? Result::Queued : Result::QueueFull);
}

#ifdef NATIVE_SELFTEST
inline std::atomic<unsigned> fixtureSeedNotifications{};
#endif
static void AbyssSeedUseNotification() noexcept {
#ifdef NATIVE_SELFTEST
    ++fixtureSeedNotifications;
#endif
    const U32 result = EldenNR_AbyssRewardV1(abyss_core_policy::Purple,
        static_cast<U32>(abyss_reward_abi::Reason::GoldenSeedUse));
    Log("ABYSS_SEED_USE_REQUEST|goods=%u|result=%u|actual_native_use=1|automatic_deduction_exempt|factory_not_called_on_use_thread",
        abyss::kGoldenSeedGoods, result);
}

// Lv3+: the spent seed also gives a 护符皮带 straight to the player and drops a three-choice
// talisman orb. Never replayed.
static void AbyssSeedBonus(U32 epoch, UP data, UP player, U32 role) noexcept {
    AcquireSRWLockShared(&abyss_core_bridge::lock);
    const auto& context = abyss_core_bridge::runContext;
    const bool eligible = context.epoch == epoch && context.tier >= abyss_core_policy::SeedScarabTier &&
        abyss_core_bridge::ContextMatches(context, data, player, role, GetTickCount64());
    const U32 tier = context.tier;
    ReleaseSRWLockShared(&abyss_core_bridge::lock);
    if (!eligible) return;
    const U32 result = AbyssSeedTalismanBonus(player, data, role);
    Log("ABYSS_SEED_TALISMAN|run=%u|tier=%u|slot=%u|belt=%u|talisman_orb=%u|no_replay",
        epoch, tier, role, result & 1u, (result >> 1) & 1u);
}

static void TickAbyssRewards(UP data, UP player, U32 role) {
    TickAbyssSeed(data, player, role);
    TickAbyssTalisman(data, player, role);
    AcquireSRWLockShared(&abyss_core_bridge::lock);
    const bool pending = abyss_core_bridge::queue.Size() != 0;
    ReleaseSRWLockShared(&abyss_core_bridge::lock);
    if (!pending) return;
    const auto world = abyss_core_bridge::CurrentWorld(data, player, role);
    // Keep the native stone/menu transaction authoritative; do not overlap it.
    if (world.Valid() && (stone.stage != StoneStage::Idle || stoneRequests.load())) return;
    abyss_core_queue::Request request{}; unsigned discarded = 0;
    AcquireSRWLockExclusive(&abyss_core_bridge::lock);
    const bool has = abyss_core_bridge::queue.Take(world, GetTickCount64(), request, discarded);
    const bool seedUse = has && request.seedEpoch != 0;
    if (!seedUse && !abyss_core_bridge::queue.ContainsSeed(abyss_core_bridge::seed.epoch))
        abyss_core_bridge::seed.usePending = false;
    const bool seedReady = !seedUse || (request.seedEpoch == abyss_core_bridge::seed.epoch &&
        !abyss_core_bridge::seed.ended && !abyss_core_bridge::seed.endPending &&
        !abyss_core_bridge::seed.failed && !abyss_core_bridge::seed.busy);
    if (seedUse && seedReady) abyss_core_bridge::seed.busy = true;
    ReleaseSRWLockExclusive(&abyss_core_bridge::lock);
    if (discarded) Log("ABYSS_REWARD_CANCELLED|count=%u|owner_map_changed_or_expired|not_reassigned", discarded);
    if (!has) return;
    if (!seedReady || (seedUse && Count(data, abyss::kGoldenSeedGoods) < 1)) {
        AcquireSRWLockExclusive(&abyss_core_bridge::lock);
        if(abyss_core_bridge::seed.epoch==request.seedEpoch){abyss_core_bridge::seed.usePending = false;abyss_core_bridge::seed.busy = false;}
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock);
        Log("ABYSS_SEED_USE_CANCELLED|run=%u|inventory_missing_or_run_changed|no_debit", request.seedEpoch);return;
    }
    U32 created = 0;
    // This is the same factory, scoped insertion/grouping and visual registration
    // used by the F6 personal reward route. Never automatically replay.
    const bool nativeComplete = NativeChoiceReward(player, request.lot, role, created);
    const U32 expected = abyss_core_policy::ChoiceCount(request.lot);
    const bool complete = nativeComplete && (!expected || created == expected);
    Log("ABYSS_REWARD_EXECUTED|lot=%u|reason=%u|slot=%u|created=%u|complete=%u|update_thread=%lu|no_automatic_replay", request.lot, request.reason, role, created, complete ? 1u : 0u, GetCurrentThreadId());
    if (seedUse) {
        const int before = Count(data, abyss::kGoldenSeedGoods);
        const bool debit = complete && created > 0 && before > 0 && NativeAbyssSeedQuantity(data, -1);
        const int after = Count(data, abyss::kGoldenSeedGoods);
        const bool verified = debit && after == before - 1;
        AcquireSRWLockExclusive(&abyss_core_bridge::lock);
        if (abyss_core_bridge::seed.epoch == request.seedEpoch) {
            abyss_core_bridge::seed.usePending = false; abyss_core_bridge::seed.busy = false;
            // A partial native result or uncertain debit cannot create another
            // automatic/user replay from this run's same inventory token.
            if (created && (!complete || !verified)) abyss_core_bridge::seed.failed = true;
        }
        ReleaseSRWLockExclusive(&abyss_core_bridge::lock);
        Log("ABYSS_SEED_USE_RESULT|run=%u|goods=%u|slot=%u|created=%u|complete=%u|before=%d|after=%d|debit_verified=%u|failed_factory_retains_seed|no_automatic_replay",
            request.seedEpoch, abyss::kGoldenSeedGoods, role, created, complete ? 1u : 0u, before, after, verified ? 1u : 0u);
        if (complete && verified) AbyssSeedBonus(request.seedEpoch, data, player, role);
    }
}
