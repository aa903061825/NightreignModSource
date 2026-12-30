#pragma once
#include "NativeChoiceVisualAbi.generated.h"
namespace native_choice_visual {
using DrawFn=bool(__fastcall*)(void*);
DrawFn original{},orb{};
struct Tag {UP root{},source{};U32 identity{},lot{};};
std::array<Tag,128> tags{};unsigned cursor{};SRWLOCK lock=SRWLOCK_INIT;
bool Tagged(UP root) noexcept {
 const Tag now{root,Read<UP>(root+0x80),Read<U32>(root+0x78),Read<U32>(root+0xd8)};
 bool found=false;AcquireSRWLockShared(&lock);
 for(const auto& t:tags)if(t.root==now.root&&t.source==now.source&&t.identity==now.identity&&t.lot==now.lot){found=true;break;}
 ReleaseSRWLockShared(&lock);
 return found&&IsPrivateSelectableGroup(Read<UP>(imageBase+0x3C10B68),root);
}
bool __fastcall Draw(void* record) {
 const UP root=reinterpret_cast<UP>(record);
 if(abyss_red_choice::IsMarkerIdentityRecord(root))return false;
 return orb&&Tagged(root)?orb(record):original(record);
}
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!ExactGuard(native_choice_visual_abi::rva,native_choice_visual_abi::bytes.data(),native_choice_visual_abi::bytes.size())){Log("LOCAL_CHOICE_VISUAL_DISABLED|native_renderer_guard");return false;}
 constexpr UP cloneOffset=0x5000,trampOffset=0x4000,relayOffset=0x4080;
 memcpy(memory+cloneOffset,native_choice_visual_abi::bytes.data(),native_choice_visual_abi::bytes.size());
 for(const auto& r:native_choice_visual_abi::relocations){
  const auto delta=static_cast<std::int64_t>(imageBase+r.target)-static_cast<std::int64_t>(start+cloneOffset+r.end);
  if(delta<INT32_MIN||delta>INT32_MAX)return false;
  const auto displacement=static_cast<std::int32_t>(delta);memcpy(memory+cloneOffset+r.offset,&displacement,4);
 }
 // Keep both original native conditional branches. The display copy tests the
 // reward-record marker instead of the three-player ownership selector; only
 // positively registered local selection records ever enter this copy.
 // Native GamePlayParam, item selectors, transforms and rarity remain intact.
 constexpr UP displayMask=0x374;
 if(Read<U32>(reinterpret_cast<UP>(memory+cloneOffset+displayMask))!=0x180u)return false;
 const U32 rewardMarker=0x4000u;memcpy(memory+cloneOffset+displayMask,&rewardMarker,4);
 Code trampoline;trampoline.b.assign(native_choice_visual_abi::bytes.begin(),native_choice_visual_abi::bytes.begin()+7);trampoline.absolute(imageBase+native_choice_visual_abi::rva+7);
 memcpy(memory+trampOffset,trampoline.b.data(),trampoline.b.size());
 Code relay;relay.absolute(reinterpret_cast<UP>(&Draw));memcpy(memory+relayOffset,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+native_choice_visual_abi::rva,native_choice_visual_abi::bytes.data(),7,start+relayOffset);if(!patch.address)return false;
 patches.push_back(patch);original=reinterpret_cast<DrawFn>(start+trampOffset);orb=reinterpret_cast<DrawFn>(start+cloneOffset);
 Log("LOCAL_CHOICE_VISUAL_PREPARED|native_selection_or_native_item_drop|native_conditional_branches|owner_bits_untouched");return true;
}
}
bool lastLocalChoiceRendered{};
bool MarkLocalRewardVisual() {
 lastLocalChoiceRendered=false;
 const UP root=privateGroup.root;
 if(!native_choice_visual::orb||!root||!IsPrivateRewardChain(privateGroup.manager,root))return false;
 const native_choice_visual::Tag tag{root,Read<UP>(root+0x80),Read<U32>(root+0x78),Read<U32>(root+0xd8)};
 const bool selection=IsPrivateSelectableGroup(privateGroup.manager,root);
 if(selection){AcquireSRWLockExclusive(&native_choice_visual::lock);native_choice_visual::tags[native_choice_visual::cursor++%native_choice_visual::tags.size()]=tag;ReleaseSRWLockExclusive(&native_choice_visual::lock);}
 const auto flags=Read<std::uint16_t>(root+0xca);
 // The group is already committed. A draw failure must not replay the factory.
 bool result=false;
 __try {result=(selection?native_choice_visual::orb:native_choice_visual::original)(reinterpret_cast<void*>(root));}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("LOCAL_NATIVE_DROP_FAULT|lot=%u|no_replay",tag.lot);return false;}
 Log("LOCAL_NATIVE_DROP|record=%u|lot=%u|selection=%u|draw=%u|owner_flags_preserved=%u|native_content_rarity=1",tag.identity,tag.lot,selection?1u:0u,result?1u:0u,Read<std::uint16_t>(root+0xca)==flags?1:0);
 lastLocalChoiceRendered=result||Read<UP>(root+0xF0)!=0;return lastLocalChoiceRendered;
}

