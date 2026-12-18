#pragma once
// 记录: what the run gave the local player and what it took (RunRecord.inc). Declared here for the inventory and
// 潜在能力 hooks above the relic system; defined after WeaponSell.h / MerchantSell.h.
namespace run_record {
void Got(U32 packed, int count) noexcept;      // the local inventory: a new entry, or more of one
void Lost(U32 packed, int count) noexcept;     // the local inventory: less of one (only weapons are kept)
void Power(U32 packed, int count) noexcept;    // a 潜在能力 picked (goodsType 11: never in the inventory)
// the local inventory's item at an entry (0x1F5A20, as 0x1F06B0 reads it); 0xFFFFFFFF none
U32 ItemAt(UP inventory, int index) noexcept;
bool Recording() noexcept;                     // the run is live: the hooks need to look at all
void Expedition() noexcept;                    // RelicSystem.h: a new expedition (the last list goes)
void Clock(U32 sec, int day) noexcept;         // RelicSystem.h, live: the run's clock (s) and day flag (1..3)
void Hub() noexcept;                           // RelicSystem.h: back at the roundtable (the list stays)
// RelicPeers.inc: the teammates' lists (type 11 in; out on its tick; gone with the room)
bool PeerTake(std::uint64_t from, const unsigned char* buf, int n) noexcept;
void PeerTick(ULONGLONG now) noexcept;
void PeerClear() noexcept;
}
