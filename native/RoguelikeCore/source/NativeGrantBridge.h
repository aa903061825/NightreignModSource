#pragma once
// This hook observes an actual native application, not polling for an owned
// service effect. Transmutation roots are unsaved and scoped to native awards.
namespace grant_bridge {
inline constexpr std::array<U8,19> applyBytes={0x48,0x8B,0xC4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xEC,0xE0,0,0,0};
inline constexpr std::array<U8,19> mapBytes={0x48,0x8B,0x05,0xF9,0x96,0xA0,0x03,0x8B,0x90,0x64,0x01,0,0,0x48,0x8B,0xC1,0x89,0x11,0xC3};
using ApplyFn=UP(__fastcall*)(void*,int,bool);
ApplyFn original{};
thread_local unsigned depth{};
}
bool EnqueueAppliedService(UP player,U32 effect) noexcept {
 const UP data=LocalData();const U32 role=LocalSlot(data);
 if(!ready.load(std::memory_order_acquire)||faulted.load()||player!=LocalPlayer()||!data||!role||readyData.load()!=data)return false;
 AcquireSRWLockExclusive(&queueLock);
 if(queueSize==requests.size()){ReleaseSRWLockExclusive(&queueLock);Log("TRANSMUTATION_QUEUE_FULL|effect=%u|no_replay",effect);return false;}
 auto& q=requests[(queueHead+queueSize)%requests.size()];q={data,effect,role,++sequence,true,GetTickCount64()};++queueSize;
 Log("TRANSMUTATION_SERVICE_COMMITTED|tx=%llu|effect=%u|slot=%u|actual_native_apply=1|inventory_required=0",q.sequence,effect,role);
 ReleaseSRWLockExclusive(&queueLock);return true;
}
U32 __cdecl BeginNativeAppliedEffect(void* receiver,U32 effect,U8 option) {
 (void)option;
 const bool top=grant_bridge::depth++==0;const UP player=reinterpret_cast<UP>(receiver);
 bool capture=false;
 if(top&&(effect==Forge||effect==Energy||effect==TalismanScarab)){
  const bool localReady=ready.load(std::memory_order_acquire)&&!faulted.load()&&player==LocalPlayer()&&readyData.load()==LocalData();
  const bool transient=localReady&&!passiveChoiceActive&&(HasAbility(player,8972050)||HasAbility(player,8972060)||HasAbility(player,8972090));
  capture=CaptureTransmutedService(effect,top,passiveChoiceActive,localReady,transient)
    &&(effect!=TalismanScarab||!HasAbility(player,TalismanScarab));
 }
 // the old 执行者 variant statue requests (9778502/9778503 -> token bit 4) are gone with the statue menu.
 return (capture?3u:2u) | (pack_v1::active.load()?pack_v1::BeginEffect(grant_bridge::depth,player,effect,option):0u);
}
void __cdecl EndNativeAppliedEffect(void* receiver,U32 effect,U8 option,U32 token,U8 completed) {
 (void)option;
 if(token>>8)pack_v1::EndEffect(token,reinterpret_cast<UP>(receiver),effect,option,completed);
 if((token&2u)&&grant_bridge::depth)--grant_bridge::depth;
 if(completed)run_record::Applied(reinterpret_cast<UP>(receiver),effect);
 if(completed&&(token&1u)&&HasAbility(reinterpret_cast<UP>(receiver),effect))
  EnqueueAppliedService(reinterpret_cast<UP>(receiver),effect);
}
UP __fastcall NativeAppliedEffectHook(void* receiver,int effect,bool option) {
 const U32 token=BeginNativeAppliedEffect(receiver,static_cast<U32>(effect),option?1u:0u);
 UP result{};bool completed=false;
 __try{result=grant_bridge::original(receiver,effect,option);completed=true;}
 __finally{EndNativeAppliedEffect(receiver,static_cast<U32>(effect),option?1u:0u,token,completed?1u:0u);}
 return result;
}
// The pinned RevenantFix installer relocates a terminal E9, but not a leading
// E9 followed by padding. Keep the exact 19-byte footprint: fourteen NOPs,
// then the relative branch. Its copied trampoline now becomes an absolute
// tail transfer to this Core relay instead of retaining an invalid rel32.
// This only changes the branch encoding, not effect/reward handling.
Patch NativeGrantEntryPatch(UP entry,UP relay) {
 constexpr std::size_t size=grant_bridge::applyBytes.size(), offset=size-5;
 auto tail=JumpPatch(entry+offset,grant_bridge::applyBytes.data()+offset,5,relay);
 if(!tail.address)return {};
 Patch patch;patch.address=entry;
 patch.before.assign(grant_bridge::applyBytes.begin(),grant_bridge::applyBytes.end());
 patch.after.assign(offset,0x90);
 patch.after.insert(patch.after.end(),tail.after.begin(),tail.after.end());
 return patch;
}
bool AddNativeGrantBridgePatch(U8* memory,UP start,std::vector<Patch>& patches) {
 // Both maintained installers hold the process-specific EffectApply lock.
 // RF-first uses its verified local observer API; Core-first retains the exact
 // terminal-E9 trampoline that RF already knows how to chain.
 if(!ExactGuard(0x1FE1D0,grant_bridge::mapBytes.data(),grant_bridge::mapBytes.size()))return false;
 const HMODULE rf=GetModuleHandleW(L"RevenantFix.dll");
 const auto rfReady=rf?reinterpret_cast<eldennr_effect_interop::ReadyFn>(GetProcAddress(rf,"EldenNR_RevenantEffectHookReadyV1")):nullptr;
 const auto rfRegister=rf?reinterpret_cast<eldennr_effect_interop::RegisterFn>(GetProcAddress(rf,"EldenNR_RegisterCoreEffectObserverV1")):nullptr;
 if(rfReady&&rfReady()==1){
  const eldennr_effect_interop::Observer observer{sizeof(eldennr_effect_interop::Observer),eldennr_effect_interop::Version,imageBase,&BeginNativeAppliedEffect,&EndNativeAppliedEffect};
  const U32 attached=rfRegister?rfRegister(&observer):0;
  Log(attached?"NATIVE_GRANT_BRIDGE_READY|RevenantFix_observer_v1|no_second_entry_patch|actual_native_application_only":"NATIVE_GRANT_BRIDGE_SKIPPED|RevenantFix_observer_rejected|no_entry_overwrite");
  return attached!=0;
 }

 if(!ExactGuard(selection_abi::effectApplyRva,grant_bridge::applyBytes.data(),grant_bridge::applyBytes.size())
   ||!ExactGuard(0x1FE1D0,grant_bridge::mapBytes.data(),grant_bridge::mapBytes.size())){
  Log("NATIVE_GRANT_BRIDGE_SKIPPED|ABI_changed|existing_core_preserved|transmutation_unavailable");return false;
 }
 // The exact 19-byte prefix is instruction-complete and RIP-independent.
 Code trampoline;trampoline.b.assign(grant_bridge::applyBytes.begin(),grant_bridge::applyBytes.end());trampoline.absolute(imageBase+selection_abi::effectApplyRva+19);
 memcpy(memory+0x1E00,trampoline.b.data(),trampoline.b.size());grant_bridge::original=reinterpret_cast<grant_bridge::ApplyFn>(start+0x1E00);
 Code relay;relay.absolute(reinterpret_cast<UP>(&NativeAppliedEffectHook));memcpy(memory+0x1F00,relay.b.data(),relay.b.size());
 auto patch=NativeGrantEntryPatch(imageBase+selection_abi::effectApplyRva,start+0x1F00);if(!patch.address)return false;
 patches.push_back(patch);Log("NATIVE_GRANT_BRIDGE_READY|terminal_rel32_compatible_v35|transient_service_only|native_gameplay_ingress|no_effect_polling");return true;
}
#ifdef NATIVE_SELFTEST
int NativeGrantBridgeFixtures(){
 unsigned checks=0;
 if(!IsChoiceService(ReedsFate)||ChoiceServiceRewardLot(ReedsFate)!=ReedsFateRewardLot
   ||!IsLocalRewardLot(ReedsFateRewardLot)||PrivateRewardCount(ReedsFateRewardLot)!=3
   ||CaptureTransmutedService(ReedsFate,true,false,true,true))return 3;
 ++checks;
 if(!IsChoiceService(Craftsman)||ChoiceServiceRewardLot(Craftsman)!=CraftsmanRewardLot||ChoiceServiceRewardLot(Energy)!=6999630u
   ||ChoiceServiceRewardLot(Forge)!=6999580u||!IsLocalRewardLot(CraftsmanRewardLot)||PrivateRewardCount(CraftsmanRewardLot)!=3
   ||CaptureTransmutedService(Craftsman,true,false,true,true))return 4;   //  能工巧匠
 ++checks;
 if(!IsChoiceService(ab10_policy::Mimic)||ChoiceServiceRewardLot(ab10_policy::Mimic)!=ab10_policy::MimicLot
   ||!IsLocalRewardLot(ab10_policy::MimicLot)||CaptureTransmutedService(ab10_policy::Mimic,true,false,true,true)
   ||IsChoiceService(ab10_policy::Moon)||IsLocalRewardLot(ab10_policy::MimicLot+3u))return 5;   //  质变：仿身
 ++checks;
 if(IsChoiceService(quest_master::Card)||IsLocalRewardLot(6999670u)||CaptureTransmutedService(quest_master::Card,true,false,true,true)
   ||ChoiceServiceRewardLot(ab10_policy::Mimic)!=ab10_policy::MimicLot)return 7;   // 弹幕大师 is a plain card
 ++checks;
 for(const U32 lot:quest_jiahao::Lots)if(!IsAbyssRewardLot(lot)||IsLocalRewardLot(lot)||!IsScopedRewardLot(lot))return 6;   //  嘉豪之路
 if(!IsAbyssRewardLot(quest_jiahao::StarterBucklerLot)||IsLocalRewardLot(quest_jiahao::StarterBucklerLot)||!IsScopedRewardLot(quest_jiahao::StarterBucklerLot)||IsAbyssRewardLot(quest_jiahao::StarterBucklerLot+1u))return 6;
 if(IsAbyssRewardLot(quest_jiahao::Lots[0]+1u))return 6;
 ++checks;
 for(U32 effect:{Forge,Energy,123u,8972050u})for(unsigned bits=0;bits<16;++bits){
  const bool top=(bits&1)!=0,direct=(bits&2)!=0,readyLocal=(bits&4)!=0,transient=(bits&8)!=0;
  const bool expected=(effect==Forge||effect==Energy)&&top&&!direct&&readyLocal&&transient;
  if(CaptureTransmutedService(effect,top,direct,readyLocal,transient)!=expected)return 1;++checks;
 }
 for(U32 lot:{6999580u,6999630u,6999700u,6999710u,6200000u,6210000u,0u}){
  const bool expected=lot==6999580u||lot==6999630u;
  if(IsLocalRewardLot(lot)!=expected)return 2;++checks;
 }
 printf("NATIVE_GRANT_SCOPE_PASS|checks=%u|direct_pickup_no_double|saved_restore_excluded|original_boss_lots_unscoped|NOT_GAMEPLAY\n",checks);return 0;
}
#endif
