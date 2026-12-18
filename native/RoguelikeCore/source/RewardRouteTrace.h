#pragma once
// Bounded diagnostic records at existing reward callbacks only. No new detours,
// game-state changes, inventory operations, retries or network operations.
// A raw key is logged as raw: not every generator context starts with a lot ID.
namespace reward_route_trace {
inline std::atomic<unsigned> towerRecords{}, otherRecords{};
inline bool TowerKey(U32 raw) noexcept {
 const U32 key=raw%100000000u;return key>=6000000u&&key<6060000u;
}
inline void Record(const char* stage,U32 raw,UP subject,UP related,UP value) noexcept {
 const bool tower=TowerKey(raw);
 auto& counter=tower?towerRecords:otherRecords;
 const unsigned limit=tower?1024u:256u;
 const unsigned n=counter.fetch_add(1,std::memory_order_relaxed);
 if(n>=limit){if(n==limit)Log("REWARD_ROUTE_TRACE_LIMIT|tower_key=%d|limit=%u",tower?1:0,limit);return;}
 Log("REWARD_ROUTE_TRACE_V1|stage=%s|thread=%lu|raw_key=%u|normalized_key=%u|subject=%p|related=%p|value=%llu|observation_only=1",stage,GetCurrentThreadId(),raw,raw%100000000u,reinterpret_cast<void*>(subject),reinterpret_cast<void*>(related),static_cast<unsigned long long>(value));
}
}
