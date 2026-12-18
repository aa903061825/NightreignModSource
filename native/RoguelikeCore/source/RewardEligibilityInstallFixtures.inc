// Execute production preparation and installed machine-code entries in an inert host.
int RewardEligibilityInstallFixtures(){
 const UP previous=imageBase;const auto oldFlag=reward_eligibility::originalFlag;
 const auto oldSetter=reward_eligibility::originalSetter;
 auto image=static_cast<U8*>(VirtualAlloc(nullptr,0x700000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
 if(!image)return 1;imageBase=reinterpret_cast<UP>(image);
 auto seed=[&](UP rva,const auto& bytes){memcpy(image+rva,bytes.data(),bytes.size());};
 auto reset=[&](){
  for(const auto& site:reward_eligibility::once::sites)seed(site.rva,site.bytes);
  seed(fate_native_abi::flagRva,fate_native_abi::flagBytes);
  seed(fate_native_abi::generationCallRva,fate_native_abi::generationCallBytes);
  seed(reward_eligibility::secondaryGenerationRva,reward_eligibility::secondaryGenerationBytes);
  seed(reward_eligibility::setterRva,reward_eligibility::setterBytes);
  seed(local_eligibility_abi::probeRva,local_eligibility_abi::probeBytes);
  seed(local_eligibility_abi::materializeRva,local_eligibility_abi::materializeBytes);
  seed(local_eligibility_abi::probeOwnerRva,local_eligibility_abi::probeOwnerBytes);
  seed(local_eligibility_abi::materializeOwnerRva,local_eligibility_abi::materializeOwnerBytes);
  for(const auto& site:local_eligibility_abi::additionalLocalSites){seed(site.callRva,site.call);memcpy(image+site.ownerRva,site.owner.data(),site.ownerLength);}
 };
 unsigned checks=0;int result=0;
 auto require=[&](bool ok,const char* name){++checks;if(!ok&&!result){printf("ELIGIBILITY_INSTALL_FAIL|%s\n",name);result=2;}};
 for(unsigned kind=0;kind<4;++kind){
  reset();std::vector<Patch> patches;
  // Independent earlier provider returns zero flags and reports the setter's ID.
  const U8 flagReturn[]={0x31,0xC0,0xC3},setterReturn[]={0x8B,0x02,0xC3};
  memcpy(image+0x6D0000,flagReturn,sizeof flagReturn);memcpy(image+0x6D0100,setterReturn,sizeof setterReturn);
  if(kind){
   for(auto entry:{std::pair<UP,UP>{fate_native_abi::flagRva,0x6D0000},std::pair<UP,UP>{reward_eligibility::setterRva,0x6D0100}}){
    if(kind==3){Code jump;jump.absolute(imageBase+entry.second);memcpy(image+entry.first,jump.b.data(),jump.b.size());}
    else{const auto length=kind==2?(entry.first==fate_native_abi::flagRva?fate_native_abi::flagBytes.size():reward_eligibility::setterBytes.size()):5;
     std::vector<U8> bytes(length,0x90);auto jump=TerminalEntryPatch(imageBase+entry.first,bytes.data(),length,imageBase+entry.second);memcpy(image+entry.first,jump.after.data(),length);}
   }
  }
  const auto saved=std::vector<U8>(image+fate_native_abi::flagRva,image+fate_native_abi::flagRva+16);
  const bool prepared=AddRewardEligibilityPatches(image+0x6E0000,imageBase+0x6E0000,patches);
  require(prepared,kind?"existing_entry_detour_preserved":"pristine_entry_prepared");
  for(const auto& site:local_eligibility_abi::additionalLocalSites){bool found=false;for(const auto& patch:patches)if(patch.address==imageBase+site.callRva&&patch.after.size()==5&&patch.after[0]==0xE8)found=true;require(found,"all_three_actual_local_generation_calls_scoped");}
  require(!memcmp(saved.data(),image+fate_native_abi::flagRva,16),"prepare_does_not_modify_game");
  if(prepared&&kind){
   for(const auto& patch:patches)memcpy(reinterpret_cast<void*>(patch.address),patch.after.data(),patch.after.size());
   FlushInstructionCache(GetCurrentProcess(),image,0x700000);
   const auto read=reinterpret_cast<reward_eligibility::FlagFn>(image+fate_native_abi::flagRva);
   require(read(nullptr,19530000u)==1u,"virtual_inclusion_is_not_stored_zero");
   require(read(nullptr,42u)==0u,"ordinary_flags_preserve_previous_provider");
   U32 id=19530000u;auto write=reinterpret_cast<reward_eligibility::SetterFn>(image+reward_eligibility::setterRva);
   require(write(nullptr,&id,true,nullptr,false,false)==0u,"virtual_write_maps_to_original_zero");
   id=42;require(write(nullptr,&id,true,nullptr,false,false)==42u,"ordinary_setter_preserved");
  }
 }
 // A real preceding provider resumes inside the native entry after its five
 // displaced bytes. Returning outright (the fixtures above) misses recursion
 // when a later provider overwrites that continuation with its own relay.
 reset();
 {
  const UP entry=imageBase+reward_eligibility::setterRva;
  const UP prior=imageBase+0x6D0100,priorTrampoline=imageBase+0x6D0200;
  auto* calls=reinterpret_cast<U32*>(image+0x6D0300);*calls=0;
  const U8 nativeReturn[]={0x8B,0x02,0xC3};
  memcpy(reinterpret_cast<void*>(entry+5),nativeReturn,sizeof nativeReturn);
  Code displaced;displaced.b.assign(reward_eligibility::setterBytes.begin(),reward_eligibility::setterBytes.begin()+5);displaced.absolute(entry+5);
  memcpy(reinterpret_cast<void*>(priorTrampoline),displaced.b.data(),displaced.b.size());
  Code provider;provider.bytes({0x48,0xB8});provider.u64(reinterpret_cast<UP>(calls));
  // Stop a bad recursive chain on its second visit, rather than overflowing the test host.
  provider.bytes({0xFF,0x00,0x83,0x38,0x01,0x76,0x06,0xB8,0xAD,0xDE,0x00,0x00,0xC3});provider.absolute(priorTrampoline);
  memcpy(reinterpret_cast<void*>(prior),provider.b.data(),provider.b.size());
  auto previousPatch=JumpPatch(entry,reward_eligibility::setterBytes.data(),5,prior);
  memcpy(reinterpret_cast<void*>(entry),previousPatch.after.data(),5);
  std::vector<Patch> chained;
  require(AddRewardEligibilityPatches(image+0x6E0000,imageBase+0x6E0000,chained),"short_provider_with_native_continuation_prepared");
  for(const auto& patch:chained)memcpy(reinterpret_cast<void*>(patch.address),patch.after.data(),patch.after.size());
  FlushInstructionCache(GetCurrentProcess(),image,0x700000);
  auto write=reinterpret_cast<reward_eligibility::SetterFn>(entry);U32 id=42;
  require(write(nullptr,&id,true,nullptr,false,false)==42u&&*calls==1u,"preceding_provider_native_continuation_runs_once");
  *calls=0;id=19530000u;
  require(write(nullptr,&id,true,nullptr,false,false)==0u&&*calls==1u,"virtual_flag_translation_retains_native_continuation");
 }
 reset();image[fate_native_abi::flagRva]=0xCC;std::vector<Patch> rejected;
 require(!AddRewardEligibilityPatches(image+0x6E0000,imageBase+0x6E0000,rejected)&&rejected.empty(),"unknown_entry_rejected_without_partial_patch");

 for(const auto& site:local_eligibility_abi::additionalLocalSites){reset();image[site.ownerRva]^=1;std::vector<Patch> refused;require(!AddRewardEligibilityPatches(image+0x6E0000,imageBase+0x6E0000,refused)&&refused.empty(),"changed_local_owner_rejected_before_patch");}
 imageBase=previous;reward_eligibility::originalFlag=oldFlag;reward_eligibility::originalSetter=oldSetter;VirtualFree(image,0,MEM_RELEASE);
 if(!result)printf("ELIGIBILITY_INSTALL_PASS|checks=%u|pristine_and_three_detour_forms|actual_machine_entries|no_game_process\n",checks);
 return result;
}
