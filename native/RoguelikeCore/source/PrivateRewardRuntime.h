#pragma once
#include "RewardRouteTrace.h"
// Gameplay services and explicitly registered callers share one synchronous,
// owner-scoped insertion route. Ordinary game drops remain untouched.
namespace private_reward_abi {
inline constexpr U32 insertCallRva=0x576E6F, dispatchRva=0x5759E0, localInsertRva=0x57D0A0;
inline constexpr U32 clientGateRva=0x57D117, clientContinueRva=0x57D120, localContinueRva=0x57D17B, rejectedRva=0x57D357;
inline constexpr std::array<U8,5> insertCallBytes={0xE8,0x6C,0xEB,0xFF,0xFF};
inline constexpr std::array<U8,9> clientGateBytes={0x83,0xF8,0x04,0x0F,0x85,0x37,0x02,0x00,0x00};
inline constexpr std::array<U8,12> localInsertBytes={0x40,0x56,0x57,0x41,0x56,0x48,0x81,0xEC,0x80,0,0,0};
inline constexpr std::array<U8,8> networkGetterBytes={0x8B,0x01,0xC1,0xE8,0x04,0x24,0x01,0xC3};
}
struct alignas(16) PrivateInsertScope { volatile LONG thread{};U32 reserved{};UP packet{},manager{};U32 created{},rejected{}; };
PrivateInsertScope privateInsert{};
static_assert(offsetof(PrivateInsertScope,packet)==8&&offsetof(PrivateInsertScope,manager)==16);
#include "PrivateRewardGrouping.h"
#include "AbyssTalismanPacket.h"
void __fastcall PrivateRewardInsertHook(void* manager,void* packet) {
 const UP m=reinterpret_cast<UP>(manager),p=reinterpret_cast<UP>(packet);
 const bool scoped=recipientScope.thread==static_cast<LONG>(GetCurrentThreadId())&&IsScopedRewardLot(recipientScope.lot);
 const UP oldHead=Read<UP>(m+0x58);
 if(!scoped){const U32 traceKey=Read<U32>(p+0xB8);const U32 traceHeader=Read<U32>(p+0x58);reward_route_trace::Record("dispatch_begin",traceKey,p,m,traceHeader);Fn<void(__fastcall*)(void*,void*)>(private_reward_abi::dispatchRva)(manager,packet);reward_eligibility::once::Bind(m,oldHead,p);reward_route_trace::Record("dispatch_return",traceKey,p,m,traceHeader);return;}
 if(!p||Read<U32>(p+0xB8)%100000000u!=ScopedRewardPacketLot(recipientScope.lot)||m!=Read<UP>(imageBase+0x3C10B68)||recipientScope.player!=LocalPlayer()
   ||recipientScope.recipient!=LocalSlot(LocalData())||(Read<U32>(p+0x58)&15)!=2){
  ++privateInsert.rejected;Log("PRIVATE_REWARD_PACKET_REJECT|no_broadcast|lot=%u|packet_lot=%u",recipientScope.lot,p?Read<U32>(p+0xB8)%100000000u:0u);return;
 }
 const int talismanRewrite=abyss_talisman_reward::Rewrite(m,p);
 if(talismanRewrite<=0){if(talismanRewrite<0)++privateInsert.rejected;return;}
 const int rewrite=core_services::Rewrite(m,p);
 if(rewrite<=0){if(rewrite<0)++privateInsert.rejected;return;}
 // Native 6A1BA0 reads header bit4 as network-enabled. Both owner fields are
 // vanilla two-bit selectors; an unowned, NON-NETWORKED local record needs none.
 auto header=reinterpret_cast<U32*>(p+0x58);*header&=~0x10u;
 auto flags=reinterpret_cast<std::uint16_t*>(p+0xAA);*flags=static_cast<std::uint16_t>((*flags&~0x0780u)|0x40u);
 privateInsert.packet=p;privateInsert.manager=m;
 InterlockedExchange(&privateInsert.thread,static_cast<LONG>(GetCurrentThreadId()));
 UP created{};
 __try {created=Fn<UP(__fastcall*)(void*,void*)>(private_reward_abi::localInsertRva)(manager,packet);}
 __finally {InterlockedExchange(&privateInsert.thread,0);privateInsert.packet=0;privateInsert.manager=0;}
 if(created){reward_eligibility::once::Bind(m,oldHead,p);++privateInsert.created;}else ++privateInsert.rejected;
 Log("PRIVATE_REWARD_INSERT|slot=%u|lot=%u|record_created=%d|network=0|native_choice_record=1",recipientScope.recipient,recipientScope.lot,created?1:0);
}
