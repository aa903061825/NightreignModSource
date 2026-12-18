#include "reward_fix.hpp"

namespace revenantfix::internal {

// Original src/dllmain.cpp:6206
int32_t GetNetModeState(void* net_mode_manager) {
  return net_mode_manager != nullptr
      ? ReadI32(static_cast<const uint8_t*>(net_mode_manager) + 0x0c, -1)
      : -1;
}


// Original src/dllmain.cpp:6212
bool IsRewardAcquireAuthority(int32_t net_mode_state) {
  // FUN_140575810 uses mode 6 as the client request path. Any other valid mode
  // is the side that validates map reward state and broadcasts the result.
  return net_mode_state != 6 && net_mode_state != -1;
}


// Original src/dllmain.cpp:6220
void* SafeFindRewardById(void* map_item_man, uint32_t reward_id) {
  if (g_reward_find_by_id == nullptr || map_item_man == nullptr) {
    return nullptr;
  }
  __try {
    return g_reward_find_by_id(map_item_man, reward_id);
  } __except (LogSehException("RewardFindById original", GetExceptionInformation())) {
    LogWarn(
        "RewardFindById exception mapItemMan=%p rewardId=%u",
        map_item_man,
        reward_id);
    return nullptr;
  }
}


// Original src/dllmain.cpp:6235
uint8_t SafeRewardEntryAvailable(void* gaitem_list) {
  if (g_reward_entry_available == nullptr || gaitem_list == nullptr) {
    return 0;
  }
  __try {
    return g_reward_entry_available(gaitem_list);
  } __except (LogSehException("RewardEntryAvailable original", GetExceptionInformation())) {
    LogWarn("RewardEntryAvailable exception gaitemList=%p", gaitem_list);
    return 0;
  }
}


// Original src/dllmain.cpp:6247
uint32_t RewardNetworkHandleFlag(void* reward) {
  if (reward == nullptr) {
    return 0;
  }
  return (ReadU32(static_cast<const uint8_t*>(reward) + 0x78, 0) >> 4) & 0xffffff01u;
}


// Original src/dllmain.cpp:6254
uint32_t FormatRewardDiscardQueue(void* map_item_man, char* out, size_t out_count) {
  if (out_count != 0) {
    out[0] = '\0';
  }
  if (map_item_man == nullptr) {
    if (out_count != 0) {
      std::snprintf(out, out_count, "mapItemMan=null");
    }
    return 0;
  }

  const uint64_t begin = ReadU64(static_cast<const uint8_t*>(map_item_man) + 0x4a8, 0);
  const uint64_t end = ReadU64(static_cast<const uint8_t*>(map_item_man) + 0x4b0, 0);
  const uint64_t cap = ReadU64(static_cast<const uint8_t*>(map_item_man) + 0x4b8, 0);
  const uint8_t disabled = ReadU8(static_cast<const uint8_t*>(map_item_man) + 0x4c0, 0);
  uint32_t count = 0;
  if (begin != 0 && end >= begin && ((end - begin) % 8) == 0) {
    const uint64_t raw_count = (end - begin) / 8;
    count = raw_count > 0xffffffffull ? 0xffffffffu : static_cast<uint32_t>(raw_count);
  }

  char ids[160]{};
  size_t used = 0;
  const uint32_t limit = count < 6 ? count : 6;
  for (uint32_t i = 0; i < limit && used + 16 < sizeof(ids); ++i) {
    const uint32_t id = ReadU32(reinterpret_cast<const void*>(begin + static_cast<uint64_t>(i) * 8), 0);
    const int written = std::snprintf(ids + used, sizeof(ids) - used, "%s%u", i == 0 ? "" : ",", id);
    if (written <= 0) {
      break;
    }
    used += static_cast<size_t>(written);
  }

  if (out_count != 0) {
    std::snprintf(
        out,
        out_count,
        "begin=%p end=%p cap=%p count=%u disabled4c0=%u ids=[%s]",
        reinterpret_cast<void*>(begin),
        reinterpret_cast<void*>(end),
        reinterpret_cast<void*>(cap),
        count,
        disabled,
        ids);
  }
  return count;
}


// Original src/dllmain.cpp:6302
void LogRewardDiscardRequestState(
    const char* phase,
    void* map_item_man,
    uint32_t reward_id,
    void* net_mode_manager,
    int32_t net_mode_state) {
  void* reward = SafeFindRewardById(map_item_man, reward_id);
  void* gaitem_list = reward != nullptr ? static_cast<uint8_t*>(reward) + 0x20 : nullptr;
  const uint16_t flags_ca = reward != nullptr ? ReadU16(static_cast<const uint8_t*>(reward) + 0xca, 0) : 0;
  const uint32_t flags_78 = reward != nullptr ? ReadU32(static_cast<const uint8_t*>(reward) + 0x78, 0) : 0;
  const uint64_t entry_available = SafeRewardEntryAvailable(gaitem_list);
  const uint8_t entry_count = gaitem_list != nullptr ? ReadU8(gaitem_list, 0) : 0xff;
  const uint32_t first_raw0 = gaitem_list != nullptr && entry_count != 0
      ? ReadU32(static_cast<const uint8_t*>(gaitem_list) + 8, 0)
      : 0;
  const uint32_t first_raw4 = gaitem_list != nullptr && entry_count != 0
      ? ReadU32(static_cast<const uint8_t*>(gaitem_list) + 0xc, 0)
      : 0;
  const uint32_t first_count_or_lot = gaitem_list != nullptr && entry_count != 0
      ? ReadU32(static_cast<const uint8_t*>(gaitem_list) + 0x50, 0)
      : 0;
  char queue[256]{};
  FormatRewardDiscardQueue(map_item_man, queue, sizeof(queue));

  Log(
      "RewardDiscardRequest %s mapItemMan=%p rewardId=%u reward=%p netMgr=%p netState=%d "
      "flagsCA=%04x localDiscardFlagOk=%d handle78=%08x netHandle=%u entryAvailable=%llu "
      "entryCount=%u firstRaw=[%08x,%08x] firstCountOrLot=%u localPending=%d queue={%s}",
      phase != nullptr ? phase : "unknown",
      map_item_man,
      reward_id,
      reward,
      net_mode_manager,
      net_mode_state,
      flags_ca,
      (flags_ca & 0x0180) != 0 ? 1 : 0,
      flags_78,
      RewardNetworkHandleFlag(reward),
      static_cast<unsigned long long>(entry_available),
      entry_count,
      first_raw0,
      first_raw4,
      first_count_or_lot,
      HasRecentLocalRewardDiscardRequest(reward_id) ? 1 : 0,
      queue);
}


namespace {
SRWLOCK g_reward_acquired_lock = SRWLOCK_INIT;
struct NativeRewardAcquired {void* manager{}; uint32_t id{}; ULONGLONG tick{};};
NativeRewardAcquired g_reward_acquired[kRewardAcquiredIdSlots]{};
size_t g_reward_acquired_cursor{};
}

void RememberNativeRewardAcquired(void* map_item_man, uint32_t map_gaitem_id, ULONGLONG now) {
  AcquireSRWLockExclusive(&g_reward_acquired_lock);
  size_t index = kRewardAcquiredIdSlots;
  for (size_t i = 0; i < kRewardAcquiredIdSlots; ++i)
    if (g_reward_acquired[i].tick && g_reward_acquired[i].id == map_gaitem_id &&
        g_reward_acquired[i].manager == map_item_man) {index = i; break;}
  if (index == kRewardAcquiredIdSlots) index = g_reward_acquired_cursor++ % kRewardAcquiredIdSlots;
  g_reward_acquired[index] = {map_item_man, map_gaitem_id, now};
  ReleaseSRWLockExclusive(&g_reward_acquired_lock);
}

bool WasRewardAcquiredNatively(void* map_item_man, uint32_t map_gaitem_id, ULONGLONG now) {
  bool found = false;
  AcquireSRWLockShared(&g_reward_acquired_lock);
  for (const auto& entry : g_reward_acquired)
    if (entry.tick && entry.id == map_gaitem_id && entry.manager == map_item_man &&
        now >= entry.tick && now - entry.tick <= kRewardAcquiredIdTtlMs) {found = true; break;}
  ReleaseSRWLockShared(&g_reward_acquired_lock);
  return found;
}

const char* EvaluateRewardAcquireForce(
    uint8_t original_result, bool authority, bool acquired_natively_before) {
  if (original_result != 0) return "original_success";
  if (!authority) return "not_authority";
  // The original already removed this id and broadcast the removal; acking a
  // second request would hand the same pickup to another player.
  if (acquired_natively_before) return "already_acquired";
  return nullptr;
}


// Original src/dllmain.cpp:6349
uint8_t __fastcall HookMapGaitemMarkAcquired(
    void* map_item_man,
    uint32_t map_gaitem_id,
    uint8_t acquired) {
  const uintptr_t caller_rva = RvaOf(_ReturnAddress());
  uint8_t result = g_map_gaitem_mark_acquired(map_item_man, map_gaitem_id, acquired);
  if (!g_config.fix_reward_acquire) {
    return result;
  }

  const uint8_t original_result = result;
  void* net_mode_manager = GetNetModeManager();
  const int32_t net_mode_state = GetNetModeState(net_mode_manager);
  const bool authority = IsRewardAcquireAuthority(net_mode_state);
  const ULONGLONG now = GetTickCount64();
  if (original_result != 0) {
    if (authority) RememberNativeRewardAcquired(map_item_man, map_gaitem_id, now);
    return result;
  }

  const bool acquired_before = authority &&
      WasRewardAcquiredNatively(map_item_man, map_gaitem_id, now);
  const char* const keep_reason =
      EvaluateRewardAcquireForce(original_result, authority, acquired_before);
  if (keep_reason == nullptr) {
    result = 1;
    LogWarn(
        "RewardAcquireFix forced_success mapItemMan=%p mapGaitemId=%u acquired=%u "
        "originalResult=%u result=%u netMgr=%p netState=%d callerRva=%llx creatorBits=%u",
        map_item_man,
        map_gaitem_id,
        acquired,
        original_result,
        result,
        net_mode_manager,
        net_mode_state,
        static_cast<unsigned long long>(caller_rva),
        (map_gaitem_id >> 27) & 3u);
  } else if (authority) {
    LogWarn(
        "RewardAcquireFix kept_failure reason=%s mapItemMan=%p mapGaitemId=%u acquired=%u "
        "netState=%d callerRva=%llx",
        keep_reason,
        map_item_man,
        map_gaitem_id,
        acquired,
        net_mode_state,
        static_cast<unsigned long long>(caller_rva));
  }

  return result;
}


// Original src/dllmain.cpp:6666
namespace {
SRWLOCK g_bound_discard_request_lock=SRWLOCK_INIT;
struct BoundDiscardRequest {uint32_t id=0xffffffff;ULONGLONG tick{};void* manager{};void* node{};uint64_t source{};};
BoundDiscardRequest g_bound_discard_requests[kLocalRewardDiscardRequestSlots]{};
size_t g_bound_discard_cursor{};
}
void RememberLocalRewardDiscardRequest(void* manager,uint32_t reward_id) {
  void* node=SafeFindRewardById(manager,reward_id);
  if(!node)return;
  const BoundDiscardRequest next{reward_id,GetTickCount64(),manager,node,
      ReadU64(static_cast<const uint8_t*>(node)+0x80,0)};
  AcquireSRWLockExclusive(&g_bound_discard_request_lock);
  size_t index=kLocalRewardDiscardRequestSlots;
  for(size_t i=0;i<kLocalRewardDiscardRequestSlots;++i)
    if(g_bound_discard_requests[i].id==reward_id&&g_bound_discard_requests[i].manager==manager){index=i;break;}
  if(index==kLocalRewardDiscardRequestSlots)index=g_bound_discard_cursor++%kLocalRewardDiscardRequestSlots;
  g_bound_discard_requests[index]=next;
  ReleaseSRWLockExclusive(&g_bound_discard_request_lock);
}
bool HasRecentLocalRewardDiscardRequest(uint32_t reward_id) {
  const auto now=GetTickCount64();bool found=false;
  AcquireSRWLockShared(&g_bound_discard_request_lock);
  for(const auto& q:g_bound_discard_requests)
    if(q.id==reward_id&&q.tick&&now>=q.tick&&now-q.tick<=kLocalRewardDiscardRequestTtlMs){found=true;break;}
  ReleaseSRWLockShared(&g_bound_discard_request_lock);return found;
}
bool OwnsBoundLocalDiscardRequest(void* manager,void* node,uint32_t reward_id) {
  if(!manager||!node||SafeFindRewardById(manager,reward_id)!=node)return false;
  const auto now=GetTickCount64();const auto source=ReadU64(static_cast<const uint8_t*>(node)+0x80,0);bool found=false;
  AcquireSRWLockShared(&g_bound_discard_request_lock);
  for(const auto& q:g_bound_discard_requests)
    if(q.id==reward_id&&q.manager==manager&&q.node==node&&q.source==source&&q.tick&&now>=q.tick&&now-q.tick<=kLocalRewardDiscardRequestTtlMs){found=true;break;}
  ReleaseSRWLockShared(&g_bound_discard_request_lock);return found;
}
void ForgetLocalRewardDiscardRequest(uint32_t reward_id) {
  AcquireSRWLockExclusive(&g_bound_discard_request_lock);
  for(auto& q:g_bound_discard_requests)if(q.id==reward_id)q={};
  ReleaseSRWLockExclusive(&g_bound_discard_request_lock);
}


// Original src/dllmain.cpp:6699
bool SpawnDiscardedRewardAsMapNode(void* map_item_man, void* reward, uint32_t reward_id) {
  // Native 0x57cf30 converts the existing reward and preserves its 0x0040
  // world-visible bit. Creating another synchronized node here can duplicate it
  // remotely; clearing the original locally cannot retract that remote copy.
  // Keep the false result so the caller neither replaces nor hides the node.
  // The installed-binary adapter applies this same leaf result in isolation.
  (void)map_item_man;
  (void)reward;
  (void)reward_id;
  return false;
}


// Original src/dllmain.cpp:6774
void DisableOriginalDiscardRewardNode(void* reward, uint32_t reward_id, const char* phase) {
  if (reward == nullptr) {
    return;
  }

  // Direct reward UI discard is replaced with a normal map reward. Keep the
  // original reward node available for the original cleanup function to process,
  // but remove its own visible/pickable state before and after that cleanup so
  // the client does not keep a residual reward and the host cannot pick a second
  // copy from a remote player's discard.
  constexpr uint16_t kDisableOriginalRewardMask = 0x01c0;
  const auto* reward_bytes = static_cast<const uint8_t*>(reward);
  auto* mutable_reward_bytes = static_cast<uint8_t*>(reward);
  const uint16_t before = ReadU16(reward_bytes + 0xca, 0);
  const uint16_t after = static_cast<uint16_t>(before & ~kDisableOriginalRewardMask);
  if (after == before) {
    return;
  }

  if (WriteU16(mutable_reward_bytes + 0xca, after)) {
    Log(
        "RewardDiscardFix disabled original node phase=%s reward=%p rewardId=%u flagsCA=%04x->%04x",
        phase != nullptr ? phase : "unknown",
        reward,
        reward_id,
        before,
        after);
  } else {
    LogWarn(
        "RewardDiscardFix disable original node failed phase=%s reward=%p rewardId=%u flagsCA=%04x",
        phase != nullptr ? phase : "unknown",
        reward,
        reward_id,
        before);
  }
}


// Original src/dllmain.cpp:6811
void TryClientRewardDiscardFallback(
    void* map_item_man,uint32_t reward_id,uint32_t local_apply_count_before,int32_t net_mode_state) {
  if(net_mode_state==6&&g_reward_local_discard_apply_count==local_apply_count_before&&HasRecentLocalRewardDiscardRequest(reward_id))
    Log("RewardDiscardFix awaiting_native_authority mapItemMan=%p rewardId=%u request_return_is_not_ack=1 replacement_not_spawned=1",map_item_man,reward_id);
  // 0x2c/0x0b delivery is asynchronous. Only the subsequent native local-apply
  // callback may consume/replace this request; do not invent client authority.
}


// Original src/dllmain.cpp:6881
void __fastcall HookRewardDiscardRequest(void* map_item_man, uint32_t reward_id) {
  if (!g_config.fix_reward_discard) {
    g_reward_discard_request(map_item_man, reward_id);
    return;
  }

  void* net_mode_manager = GetNetModeManager();
  const int32_t net_mode_state = GetNetModeState(net_mode_manager);
  LogRewardDiscardRequestState("enter", map_item_man, reward_id, net_mode_manager, net_mode_state);

  RememberLocalRewardDiscardRequest(map_item_man,reward_id);
  const uint32_t local_apply_count_before = g_reward_local_discard_apply_count;
  ++g_reward_discard_request_depth;
  __try {
    g_reward_discard_request(map_item_man, reward_id);
  } __finally {
    --g_reward_discard_request_depth;
  }

  TryClientRewardDiscardFallback(
      map_item_man,
      reward_id,
      local_apply_count_before,
      net_mode_state);
  LogRewardDiscardRequestState("exit", map_item_man, reward_id, net_mode_manager, net_mode_state);
}


// Original src/dllmain.cpp:6908
void __fastcall HookRewardLocalDiscardApply(void* map_item_man, void* reward) {
  if (!g_config.fix_reward_discard) {
    g_reward_local_discard_apply(map_item_man, reward);
    return;
  }

  const uint32_t reward_id = reward != nullptr
      ? ReadU32(static_cast<const uint8_t*>(reward) + 0x78, 0xffffffff)
      : 0xffffffff;
  ++g_reward_local_discard_apply_count;
  const uint16_t flags_before = reward != nullptr ? ReadU16(static_cast<const uint8_t*>(reward) + 0xca, 0) : 0;
  const uint8_t entry_count = reward != nullptr ? ReadU8(static_cast<const uint8_t*>(reward) + 0x20, 0) : 0;
  const uint8_t* first_entry = reward != nullptr && entry_count != 0
      ? static_cast<const uint8_t*>(reward) + 0x28
      : nullptr;
  const uint32_t first_raw0 = first_entry != nullptr ? ReadU32(first_entry, 0) : 0;
  const uint32_t first_raw4 = first_entry != nullptr ? ReadU32(first_entry + 4, 0) : 0;
  const uint32_t first_count_or_lot = first_entry != nullptr ? ReadU32(first_entry + 0x48, 0) : 0;
  const bool had_local_discard_request = OwnsBoundLocalDiscardRequest(map_item_man,reward,reward_id);
  const bool original_reward_eligible = (flags_before & 0x0180) != 0;

  Log(
      "RewardLocalDiscardApply enter mapItemMan=%p reward=%p rewardId=%u hadRecentRequest=%d entryCount=%u flagsCA=%04x firstRaw=[%08x,%08x] firstCountOrLot=%u depth=%u",
      map_item_man,
      reward,
      reward_id,
      had_local_discard_request ? 1 : 0,
      entry_count,
      flags_before,
      first_raw0,
      first_raw4,
      first_count_or_lot,
      g_reward_discard_request_depth);

  const uint64_t source_before=reward?ReadU64(static_cast<const uint8_t*>(reward)+0x80,0):0;
  const bool spawned_replacement = had_local_discard_request &&
      SpawnDiscardedRewardAsMapNode(map_item_man, reward, reward_id);

  if (spawned_replacement) {
    DisableOriginalDiscardRewardNode(reward, reward_id, "before_original");
  }

  g_reward_local_discard_apply(map_item_man, reward);

  // Native cleanup can release or replace a node. Never write through the old
  // address unless a fresh lookup still resolves the exact source and handle.
  void* live_after=SafeFindRewardById(map_item_man,reward_id);
  const bool same_node=live_after==reward&&reward&&
      ReadU64(static_cast<const uint8_t*>(live_after)+0x80,0)==source_before;
  if (spawned_replacement&&same_node) {
    DisableOriginalDiscardRewardNode(live_after, reward_id, "after_original");
  }

  if (had_local_discard_request || spawned_replacement) {
    ForgetLocalRewardDiscardRequest(reward_id);
  }

  const uint16_t flags_after = same_node ? ReadU16(static_cast<const uint8_t*>(live_after) + 0xca, 0) : 0;
  Log(
      "RewardLocalDiscardApply exit mapItemMan=%p reward=%p rewardId=%u spawned=%d eligible=%d flagsCA=%04x->%04x pendingAfter=%d",
      map_item_man,
      reward,
      reward_id,
      spawned_replacement ? 1 : 0,
      original_reward_eligible ? 1 : 0,
      flags_before,
      flags_after,
      HasRecentLocalRewardDiscardRequest(reward_id) ? 1 : 0);
}


}  // namespace revenantfix::internal
