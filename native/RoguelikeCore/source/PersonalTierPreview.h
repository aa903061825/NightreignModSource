#pragma once
#include "PersonalTierPreviewAbi.generated.h"
// Intercept only the packed-ID COPY used by the local ground-reward view builder.
// Source record, ground handle, quantity, ownership and network state stay intact.
namespace personal_tier_preview {
bool CurrentStackRange(const void* value,std::size_t length) noexcept {
 const auto* tib=reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
 const UP p=reinterpret_cast<UP>(value),lo=reinterpret_cast<UP>(tib->StackLimit),hi=reinterpret_cast<UP>(tib->StackBase);
 return p>=lo&&p<hi&&length<=hi-p;
}
bool Guards() noexcept {
 using namespace personal_preview_abi;
 return ExactGuard(copyRva,copyBytes.data(),copyBytes.size())
  &&ExactGuard(contextRva,contextBytes.data(),contextBytes.size())
  &&ExactGuard(recordCopyCallRva,recordCopyCallBytes.data(),recordCopyCallBytes.size())
  &&ExactGuard(consumerCallRva,consumerCallBytes.data(),consumerCallBytes.size());
}
std::atomic<unsigned> reports{};
}
U32* __fastcall PersonalTierPreviewCopyHook(const void* item,U32* output) {
 auto* result=Fn<U32*(__fastcall*)(const void*,U32*)>(personal_preview_abi::copyRva)(item,output);
 // Both arguments originate in the native view builder's stack, not a shared
 // reward object. Refuse normalization when another caller/layout violates it.
 if(result!=output||item==output||!personal_tier_preview::CurrentStackRange(item,sizeof(U32))
  ||!personal_tier_preview::CurrentStackRange(output,sizeof(U32)))return result;
 const U32 packed=*output,offered=packed&0x0FFFFFFFu;
 if((packed&0xF0000000u)!=selection_abi::goodsCategoryBits||personal_tier::Family(offered)<0)return result;
 const UP player=LocalPlayer(),data=LocalData();
 if(!installed.load()||!player||!data||!LocalSlot(data))return result;
 unsigned previous=0;const U32 normalized=personal_tier::Next(offered,[&](U32 effect){return HasAbility(player,effect);},previous);
 *output=selection_abi::goodsCategoryBits|normalized;
 if(normalized!=offered&&personal_tier_preview::reports.fetch_add(1,std::memory_order_relaxed)<64)
  Log("PERSONAL_TIER_PREVIEW|slot=%u|offered=%u|owned_tier=%u|displayed=%u|local_copy_only=1|ground_write=0",LocalSlot(data),offered,previous,normalized);
 return result;
}
bool AddPersonalTierPreviewPatch(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!personal_tier_preview::Guards()){Log("PERSONAL_TIER_PREVIEW_REJECT|native_local_view_ABI_changed");return false;}
 Code relay;relay.absolute(reinterpret_cast<UP>(&PersonalTierPreviewCopyHook));
 memcpy(memory+0x6900,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+personal_preview_abi::callRva,personal_preview_abi::callBytes.data(),5,start+0x6900);
 if(!patch.address)return false;patch.after[0]=0xE8;patches.push_back(patch);
 Log("PERSONAL_TIER_PREVIEW_PREPARED|local_menu_copy|same_personal_next_as_acquisition|no_shared_FMG_or_ground_mutation");return true;
}
