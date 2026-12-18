#pragma once
#include "RewardRouteTrace.h"
#include "PrivateRewardGroupingAbi.generated.h"
#include "AbyssRedRewardChoice.h"
static_assert(abyss_red_choice::MarkerGoods==abyss_core_policy::RedMarkerGoods,"reserved marker identity changed");
// Native type-2 choices use +0x10 (next choice) / +0x18 (previous choice).
// Vanilla 57A840 refuses owner selector zero. Private, non-networked records
// intentionally have owner zero, so link ONLY this synchronous transaction.
struct PrivateChoiceGroup { UP root{},tail{},manager{};U32 count{},rejected{}; };
PrivateChoiceGroup privateGroup{};
using NativeGroupFn=void(__fastcall*)(void*,void*,void*);
void __fastcall PrivateRewardGroupHook(void* manager,void* head,void* added) {
 const UP m=reinterpret_cast<UP>(manager),n=reinterpret_cast<UP>(added);
 const LONG thread=static_cast<LONG>(GetCurrentThreadId());
 if(privateInsert.thread!=thread||privateInsert.manager!=m||recipientScope.thread!=thread) {
  const U32 traceKey=Read<U32>(n+0xD8);reward_route_trace::Record("group_begin",traceKey,n,reinterpret_cast<UP>(head),Read<std::uint16_t>(n+0xCA));
  if(TryReceiveAbyssRedRewardChoice(m,n))return;
  Fn<NativeGroupFn>(private_group_abi::functionRva)(manager,head,added);
  reward_route_trace::Record("group_return",traceKey,n,Read<UP>(n+0x18),Read<UP>(n+0x10));return;
 }
 const UP packet=privateInsert.packet;
 const bool valid=packet&&n&&m==Read<UP>(imageBase+0x3C10B68)
  &&recipientScope.player==LocalPlayer()&&recipientScope.recipient==LocalSlot(LocalData())
  &&IsScopedRewardLot(recipientScope.lot)
  &&(Read<U32>(n+0x78)&31u)==2u
  &&Read<UP>(n+0x80)==Read<UP>(packet+0x60)
  &&Read<U32>(n+0xD8)%100000000u==ScopedRewardPacketLot(recipientScope.lot)
  &&(Read<std::uint16_t>(n+0xCA)&0x47C0u)==0x4040u
  &&!Read<UP>(n+0x10)&&!Read<UP>(n+0x18)
  &&privateGroup.count<32u&&(!privateGroup.count||privateGroup.manager==m)
  &&(!privateGroup.tail||!Read<UP>(privateGroup.tail+0x10));
 if(!valid){++privateGroup.rejected;Log("PRIVATE_CHOICE_GROUP_REJECT|lot=%u|count=%u|no_group_reassignment",recipientScope.lot,privateGroup.count);return;}
 if(!privateGroup.count){privateGroup.root=n;privateGroup.manager=m;}
 else {*reinterpret_cast<UP*>(privateGroup.tail+0x10)=n;*reinterpret_cast<UP*>(n+0x18)=privateGroup.tail;}
 privateGroup.tail=n;++privateGroup.count;
}
bool CompletePrivateRewardGroup(U32 expected=PrivateRewardCount(recipientScope.lot)) noexcept {
 if(!expected||expected>32||privateGroup.count!=expected||privateGroup.rejected||!privateGroup.root||!privateGroup.tail)return false;
 UP node=privateGroup.root,previous=0;
 for(U32 i=0;i<expected;++i){
  if(!node||Read<UP>(node+0x18)!=previous||(Read<U32>(node+0x78)&31u)!=2u
    ||(Read<std::uint16_t>(node+0xCA)&0x47C0u)!=0x4040u)return false;
  previous=node;node=Read<UP>(node+0x10);
 }
 return !node&&previous==privateGroup.tail;
}

