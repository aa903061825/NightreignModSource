#pragma once
#include "abyss_talisman.h"

namespace abyss_core_bridge {
struct TalismanState {
    U32 epoch{}, status{};
    abyss_core_queue::World owner{};
    ULONGLONG submitted{};
    int inventoryBefore{};
    bool busy{};
};
inline TalismanState talisman;
}

// Abyss requests this only after its stable N tier and confirmed expedition
// gates pass. Core binds the local inventory identity; the map getter is logged
// as diagnostic evidence, without introducing another expedition detector.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssTalismanV1(U32 action, U32 epoch) noexcept {
    using namespace abyss_reward_abi;
    using namespace abyss_core_bridge;
    if (!epoch || (action != static_cast<U32>(TalismanAction::GrantOpening) && action != static_cast<U32>(TalismanAction::Query)))
        return static_cast<U32>(Result::Invalid);
    if (action == static_cast<U32>(TalismanAction::Query)) {
        AcquireSRWLockShared(&lock);
        const U32 status = talisman.epoch == epoch ? talisman.status : 0;
        ReleaseSRWLockShared(&lock); return status;
    }
    if (!installed.load() || !ready.load() || faulted.load()) return static_cast<U32>(Result::NotReady);
    const UP data = LocalData(), player = LocalPlayer(); const U32 role = LocalSlot(data);
    if (!data || !player || role < 1 || role > 6 || readyData.load() != data) return static_cast<U32>(Result::NotReady);
    const auto owner = CurrentWorld(data,player,role);
    if(!owner.Valid())return static_cast<U32>(Result::NotReady);
    const U32 map = owner.map;
    AcquireSRWLockExclusive(&lock);
    if (seed.epoch != epoch || seed.ended || seed.endPending || seed.busy || talisman.busy) {
        ReleaseSRWLockExclusive(&lock); return static_cast<U32>(Result::NotReady);
    }
    if (talisman.epoch == epoch && talisman.status) {
        ReleaseSRWLockExclusive(&lock); return static_cast<U32>(Result::Queued);
    }
    talisman = {}; talisman.epoch = epoch; talisman.status = TalismanPending;
    talisman.owner = owner; talisman.submitted = GetTickCount64();
    ReleaseSRWLockExclusive(&lock);
    Log("ABYSS_TALISMAN_QUEUED|run=%u|accessory=%u|slot=%u|map=%08x|inventory_not_changed_on_caller", epoch, abyss::kOpeningTalisman, role, map);
    return static_cast<U32>(Result::Queued);
}

static void TickAbyssTalisman(UP data, UP player, U32 role) {
    using namespace abyss_core_bridge;
    using namespace abyss_reward_abi;
    AcquireSRWLockShared(&lock); const auto pending = talisman; const auto lifecycle = seed; ReleaseSRWLockShared(&lock);
    if (!pending.epoch || pending.status != TalismanPending || pending.busy) return;
    const auto now = GetTickCount64();
    const bool cancelled = lifecycle.epoch != pending.epoch || lifecycle.endPending || lifecycle.ended ||
        data != pending.owner.data || player != pending.owner.player || role != pending.owner.slot ||
        now < pending.submitted || (pending.status == TalismanPending && now - pending.submitted > 60000);
    if (cancelled) {
        AcquireSRWLockExclusive(&lock);
        if (talisman.epoch == pending.epoch && !talisman.busy) talisman.status = TalismanCancelled;
        ReleaseSRWLockExclusive(&lock);
        Log("ABYSS_TALISMAN_CANCELLED|run=%u|old_run_owner_or_expired|inventory_unchanged", pending.epoch); return;
    }
    if (!data || !player || data != LocalData() || player != LocalPlayer() || role != LocalSlot(data) ||
        !ready.load() || readyData.load() != data || faulted.load() ||
        stone.stage != StoneStage::Idle || stoneRequests.load() || lifecycle.busy ||
        !CurrentWorld(data,player,role).Valid()) return;
    const int before = CountAbyssTalisman(data);
    if (before < 0) return;
    AcquireSRWLockExclusive(&lock);
    if (talisman.epoch != pending.epoch || talisman.status != TalismanPending || talisman.busy ||
        seed.epoch != pending.epoch || seed.busy || seed.endPending || seed.ended) {
        ReleaseSRWLockExclusive(&lock); return;
    }
    talisman.busy = true; seed.busy = true; ReleaseSRWLockExclusive(&lock);
    abyss_opening_abi::Receipt receipt{};
    const bool native=ReadNativeOpening(data,player,receipt);
    if(!native){
        AcquireSRWLockExclusive(&lock);
        if(talisman.epoch==pending.epoch)talisman.busy=false;
        if(seed.epoch==pending.epoch)seed.busy=false;
        ReleaseSRWLockExclusive(&lock);return;
    }
    const bool alreadyOwned=before>0;
    const int after=CountAbyssTalisman(data);
    const bool complete=receipt.tier>=1&&(receipt.flags&abyss_opening_abi::TalismanDelivered)&&
        receipt.talismanIndex>=0&&receipt.talismanCount>0&&after>0;
    AcquireSRWLockExclusive(&lock);
    if (talisman.epoch == pending.epoch) { talisman.busy = false; talisman.inventoryBefore=before; talisman.status = complete ? TalismanGranted : TalismanFailed; }
    if (seed.epoch == pending.epoch) seed.busy = false;
    ReleaseSRWLockExclusive(&lock);
    Log("ABYSS_TALISMAN_NATIVE_ADOPTED|run=%u|accessory=%u|packed=%08x|slot=%u|map=%08x|before=%d|after=%d|already_owned=%u|complete=%u|update_thread=%lu|native_opening_receipt|ground_drop=0|quantity_add=0|no_automatic_replay",
        pending.epoch, abyss::kOpeningTalisman, abyss::kAccessoryCategoryBits | abyss::kOpeningTalisman, role,
        ReadRewardMap(), before, after, alreadyOwned?1u:0u, complete?1u:0u, GetCurrentThreadId());
}
