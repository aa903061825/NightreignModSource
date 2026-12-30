#pragma once
// Runs at the actual local Goods acquisition lookup, before both the Goods row
// and its effect row are resolved. An offered tier is not proof of local progress.
#include "EchoReleasePolicy.h"
namespace personal_tier {
inline constexpr U32 lookupCallRva=0x57A181, lookupRva=0xE8D840;
inline constexpr std::array<U8,5> callBytes={0xE8,0xBA,0x36,0x91,0};
inline constexpr std::array<U8,15> lookupBytes={0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
inline constexpr std::array<std::array<U32,15>,8> families={{{8972000,8972001,8972002},{8972010,8972011,8972012},{8972020,8972021,8972022},{8972030,8972031,8972032},{8972040,8972041,8972042,8972143,8972144,8972145,8972146,8972147,8972148,8972149,8972150,8972151,8972152,8972153,8972154},{8972033,8972034,8972035},
 {8972454,9402631,9402632,9402633},     // 弹幕大师 (quest_master::Tiers)
 {8974500,8974501,8974502,8974503}}};   // 残影释放 (echo_release::Tiers)
inline constexpr std::array<unsigned,8> lengths={3,3,3,3,15,3,4,4};
static_assert(families[7][0]==echo_release::Tiers[0]&&families[7][3]==echo_release::Tiers[3]&&lengths[7]==echo_release::Tiers.size());
constexpr bool MasterFamily() noexcept {
 if(lengths[6]!=quest_master::Tiers.size())return false;
 for(unsigned n=0;n<lengths[6];++n)if(families[6][n]!=quest_master::Tiers[n])return false;
 return true;
}
static_assert(MasterFamily());
int Family(U32 id) noexcept {for(unsigned f=0;f<families.size();++f)for(unsigned n=0;n<lengths[f];++n)if(id==families[f][n])return static_cast<int>(f);return -1;}
template<class Has>U32 Next(U32 offered,Has has,unsigned& previous) noexcept {
 const int family=Family(offered);previous=0;if(family<0)return offered;
 const auto f=static_cast<unsigned>(family);for(unsigned n=0;n<lengths[f];++n)if(has(families[f][n]))previous=n+1;
 return families[f][std::min(previous,lengths[f]-1)];
}

// The pool contains one base token per family, not per-progress item IDs.
// Unknown recipients retain that neutral token; real local acquisition still
// resolves the next personal step. Known recipients are filtered only at cap.
// No generator/host advancement flags are consulted.
template<class Has> bool Eligible(U32 offered,bool valid,Has has) noexcept {
 const int family=Family(offered);if(family<0)return false;
 const auto f=static_cast<unsigned>(family);
 if(offered!=families[f][0])return false;
 return !valid||!has(families[f][lengths[f]-1]);
}
}
UP __fastcall PersonalTierLookupHook(void* row,int id,void* selected) {
 U32 chosen=static_cast<U32>(id);const UP record=reinterpret_cast<UP>(selected),player=LocalPlayer(),data=LocalData();
 if((personal_tier::Family(chosen)>=0||repeat_choice::Family(chosen)>=0||chosen==TalismanScarab)&&installed.load()&&data&&player&&LocalSlot(data)
  &&Read<U32>(record)==(selection_abi::goodsCategoryBits|chosen)&&Read<std::uint16_t>(record+0x48)>0){
  unsigned before{};const auto normalized=chosen==TalismanScarab
   //护符皮带 「最多获得两次」: held once -> the second pick is acquired as 8976221 (its own goods row and marker)
   ?((before=HasAbility(player,TalismanScarab)?1u:0u)&&!HasAbility(player,TalismanScarabSecond)?TalismanScarabSecond:chosen)
   :personal_tier::Family(chosen)>=0
   ?personal_tier::Next(chosen,[&](U32 effect){return HasAbility(player,effect)||ability_roots::Selected(player,effect);},before)
   :repeat_choice::Next(chosen,[&](U32 effect){return HasAbility(player,effect)||ability_roots::Selected(player,effect);},before);
  // This record is the same writable selected-item record consumed by the native
  // branch. Changing it BEFORE lookup keeps Goods, effect and notification IDs aligned.
  if(normalized!=chosen)*reinterpret_cast<U32*>(record)=selection_abi::goodsCategoryBits|normalized;
  Log("PERSONAL_TIER_CHOICE|slot=%u|offered=%u|owned_tier=%u|acquired=%u|local_progress_only",LocalSlot(data),chosen,before,normalized);
  chosen=normalized;
 }
 return Fn<UP(__fastcall*)(void*,int)>(personal_tier::lookupRva)(row,static_cast<int>(chosen));
}
