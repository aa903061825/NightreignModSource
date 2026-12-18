#pragma once
#include <atomic>
#include "AbyssTalismanPacket.h"

bool NativeChoiceReward(UP requestedPlayer, U32 lot, U32 role, U32& created);

namespace abyss_talisman_reward {
std::atomic_flag inFlight = ATOMIC_FLAG_INIT;
}

// This creates one local native drop. Pickup and equipment remain the original
// game path; a successful factory call is never reported as inventory receipt.
[[maybe_unused]] static bool NativeAbyssOpeningTalismanReward(UP requestedPlayer, U32 role, U32& created) noexcept {
    using namespace abyss_talisman_reward;
    created = 0;
    const UP localData = LocalData();
    if (!installed.load() || !ready.load() || faulted.load() || !requestedPlayer || !localData
        || requestedPlayer != LocalPlayer() || readyData.load() != localData
        || role < 1 || role > 6 || role != LocalSlot(localData)
        || recipientScope.thread || scope.thread || !Abi()) {
        Log("ABYSS_TALISMAN_FACTORY_REJECT|stage=owner_or_abi|slot=%u|lot=%u|no_automatic_replay", role, TemplateLot);
        return false;
    }
    if (inFlight.test_and_set(std::memory_order_acquire)) return false;
    scope = {GetCurrentThreadId(), requestedPlayer, localData, role};
    bool factoryComplete = false;
    __try {
        factoryComplete = NativeChoiceReward(requestedPlayer, TemplateLot, role, created);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("ABYSS_TALISMAN_FACTORY_EXCEPTION|slot=%u|lot=%u|created=%u|no_automatic_replay", role, TemplateLot, created);
    }
    const Scope receipt = scope;
    scope = {};
    inFlight.clear(std::memory_order_release);
    const bool complete = Complete(factoryComplete, created, receipt);
    Log("ABYSS_TALISMAN_NATIVE_DROP|slot=%u|lot=%u|accessory=%u|factory_complete=%d|created=%u|seen=%u|fixed=%u|rejected=%u|spawned=%d|awaiting_native_pickup=1|inventory_receipt=0|no_automatic_replay",
        role, TemplateLot, abyss::kOpeningTalisman, factoryComplete ? 1 : 0,
        created, receipt.seen, receipt.replaced, receipt.rejected, complete ? 1 : 0);
    return complete;
}
