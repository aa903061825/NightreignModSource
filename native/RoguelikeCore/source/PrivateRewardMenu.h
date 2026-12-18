#pragma once
#include "PrivateRewardMenuAbi.generated.h"
// Type-2 local rewards are not networked. Selector zero remains intentional for
// six-player visibility, but native menu queries mistake it for a single pickup.
using GroupQueryFn=bool(__fastcall*)(void*,U32);
using GroupCollectFn=bool(__fastcall*)(void*,U32,void*);
GroupQueryFn originalGroupQuery{};
GroupCollectFn originalGroupCollect{},privateGroupCollect{};
struct LocalRewardChainTag {UP root{},source{};U32 identity{},packetLot{},count{};bool selection{};};
std::array<LocalRewardChainTag,128> localRewardChains{};unsigned localRewardChainCursor{};SRWLOCK localRewardChainLock=SRWLOCK_INIT;
void RegisterLocalRewardChain(UP root,U32 count,bool selection) noexcept {
 if(!root||!count||count>32)return;
 const LocalRewardChainTag tag{root,Read<UP>(root+0x80),Read<U32>(root+0x78),Read<U32>(root+0xD8)%100000000u,count,count>1||selection};
 AcquireSRWLockExclusive(&localRewardChainLock);localRewardChains[localRewardChainCursor++%localRewardChains.size()]=tag;ReleaseSRWLockExclusive(&localRewardChainLock);
 Log("LOCAL_REWARD_CHAIN_REGISTERED|root=%p|lot=%u|count=%u",reinterpret_cast<void*>(root),tag.packetLot,count);
}
U32 RegisteredLocalRewardCount(UP root,U32 packetLot) noexcept {
 const LocalRewardChainTag now{root,Read<UP>(root+0x80),Read<U32>(root+0x78),packetLot,0};U32 count=0;AcquireSRWLockShared(&localRewardChainLock);
 for(const auto& tag:localRewardChains)if(tag.root==now.root&&tag.source==now.source&&tag.identity==now.identity&&tag.packetLot==now.packetLot){count=tag.count;break;}
 ReleaseSRWLockShared(&localRewardChainLock);return count;
}
bool RegisteredLocalSelection(UP root) noexcept {
 bool result=false;AcquireSRWLockShared(&localRewardChainLock);
 for(const auto& tag:localRewardChains)if(tag.root==root&&tag.source==Read<UP>(root+0x80)&&tag.identity==Read<U32>(root+0x78)&&tag.packetLot==Read<U32>(root+0xD8)%100000000u&&tag.selection){result=true;break;}
 ReleaseSRWLockShared(&localRewardChainLock);return result;
}
bool ValidatePrivateRewardChain(UP manager,UP selected,U32& count,U32& packetLot) noexcept {
 count=packetLot=0;
 const UP player=LocalPlayer(),data=LocalData();const U32 slot=LocalSlot(data);
 if(!selected||!player||!data||!slot||manager!=Read<UP>(imageBase+0x3C10B68))return false;
 UP root=selected;
 for(U32 i=0;i<32;++i){const UP previous=Read<UP>(root+0x18);if(!previous)break;root=previous;if(i==31)return false;}
 packetLot=Read<U32>(root+0xD8)%100000000u;
 if(!IsLocalRewardLot(packetLot)&&!IsAbyssRewardLot(packetLot)&&!RegisteredLocalRewardCount(root,packetLot))return false;
 const UP source=Read<UP>(root+0x80),localSource=Read<UP>(player+8);
 if(!localSource||(source!=localSource&&(!sixPlayerNrscBase||source!=localSource+UP(slot)*100)))return false;
 bool contains=false;UP node=root,previous=0;
 for(;node&&count<32;++count){
  if(Read<UP>(node+0x18)!=previous||(Read<U32>(node+0x78)&31u)!=2u
    ||(Read<std::uint16_t>(node+0xCA)&0x47C0u)!=0x4040u
    ||Read<U32>(node+0xD8)%100000000u!=packetLot||Read<UP>(node+0x80)!=source)return false;
  contains=contains||node==selected;previous=node;node=Read<UP>(node+0x10);
 }
 if(node||!contains||!count)return false;
 const U32 registered=RegisteredLocalRewardCount(root,packetLot);
 const U32 expected=registered?registered:(IsLocalRewardLot(packetLot)?PrivateRewardCount(packetLot):0u);
 return expected!=0&&count==expected;
}
bool IsPrivateRewardChain(UP manager,UP selected) noexcept {U32 count=0,lot=0;return ValidatePrivateRewardChain(manager,selected,count,lot);}
bool IsPrivateSelectableGroup(UP manager,UP selected) noexcept {
 U32 count=0,lot=0;if(!ValidatePrivateRewardChain(manager,selected,count,lot))return false;
 UP root=selected;for(U32 i=0;i<32&&Read<UP>(root+0x18);++i)root=Read<UP>(root+0x18);
 return RegisteredLocalSelection(root)||count>1;
}
bool __fastcall PrivateGroupQueryHook(void* manager,U32 id) {
 const UP selected=Fn<UP(__fastcall*)(void*,U32)>(private_menu_abi::lookupRva)(manager,id);
 if(abyss_red_choice::IsMarkerIdentityRecord(selected))return false;
 if(originalGroupQuery(manager,id))return true;
 return IsPrivateSelectableGroup(reinterpret_cast<UP>(manager),selected);
}
bool __fastcall PrivateGroupCollectHook(void* manager,U32 id,void* collection) {
 const UP selected=Fn<UP(__fastcall*)(void*,U32)>(private_menu_abi::lookupRva)(manager,id);
 if(abyss_red_choice::IsMarkerIdentityRecord(selected))return false;
 // 9C70BD enumerates IDs here before 9C712A copies each item for the menu.
 reward_eligibility::once::BeforeMenu(reinterpret_cast<UP>(manager),selected);
 if(!IsPrivateSelectableGroup(reinterpret_cast<UP>(manager),selected))return originalGroupCollect(manager,id,collection);
 const UP v=reinterpret_cast<UP>(collection); const UP beginBefore=Read<UP>(v+8),endBefore=Read<UP>(v+0x10); const UP before=endBefore>=beginBefore?(endBefore-beginBefore)/sizeof(U32):0;
 const bool result=privateGroupCollect(manager,id,collection);
 const UP beginAfter=Read<UP>(v+8),endAfter=Read<UP>(v+0x10); const UP after=endAfter>=beginAfter?(endAfter-beginAfter)/sizeof(U32):0;
 Log("PRIVATE_CHOICE_MENU|native_enumeration=%d|appended=%llu|slot=%u|network_dispatch=0|not_screen_acceptance",result?1:0,static_cast<unsigned long long>(after>=before?after-before:0),LocalSlot(LocalData()));
 return result;
}
bool PreparePrivateMenuCopies(U8* memory,UP base) noexcept {
 memcpy(memory+0x1500,private_menu_abi::queryBytes.data(),private_menu_abi::queryBytes.size());
 memcpy(memory+0x1600,private_menu_abi::collectBytes.data(),private_menu_abi::collectBytes.size());
 memcpy(memory+0x1800,private_menu_abi::collectBytes.data(),private_menu_abi::collectBytes.size());
 for(UP offset:{UP(0x1500),UP(0x1600),UP(0x1800)}){
  const bool query=offset==0x1500;
  for(const auto& rel:private_menu_abi::relocations){
   if(rel.query!=query)continue;
   const auto distance=static_cast<std::int64_t>(imageBase+rel.target)-static_cast<std::int64_t>(base+offset+rel.offset+5);
   if(distance<INT32_MIN||distance>INT32_MAX)return false;
   const auto value=static_cast<std::int32_t>(distance);memcpy(memory+offset+rel.offset+1,&value,4);
  }
 }
 memory[0x1800+private_menu_abi::ownerBranchOffset]=0x90;
 memory[0x1800+private_menu_abi::ownerBranchOffset+1]=0x90;
 originalGroupQuery=reinterpret_cast<GroupQueryFn>(base+0x1500);
 originalGroupCollect=reinterpret_cast<GroupCollectFn>(base+0x1600);
 privateGroupCollect=reinterpret_cast<GroupCollectFn>(base+0x1800);
 return true;
}
bool PrivateMenuGuards() noexcept {
 return ExactGuard(private_menu_abi::queryRva,private_menu_abi::queryBytes.data(),private_menu_abi::queryBytes.size())
  &&ExactGuard(private_menu_abi::collectRva,private_menu_abi::collectBytes.data(),private_menu_abi::collectBytes.size())
  &&ExactGuard(private_menu_abi::lookupRva,private_menu_abi::lookupBytes.data(),private_menu_abi::lookupBytes.size());
}
