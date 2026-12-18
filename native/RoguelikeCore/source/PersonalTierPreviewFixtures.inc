// Real native packed-ID copy and argument bridge, with inert local/peer endpoints.
namespace personal_preview_fixture {
 U32 observedItem{},observedQuantity{};unsigned reads{},foreignReads{};UP generatedRecipient{};
 bool __fastcall Has(void* state,int id){
  ++reads;if(state!=fixture::player.data()){++foreignReads;return true;} // peer owns every tier
  return std::find(fixture::ownedTierEffects.begin(),fixture::ownedTierEffects.end(),static_cast<U32>(id))!=fixture::ownedTierEffects.end();
 }
 UP __fastcall Consumer(void* output,const U32* packed,const U32* quantity,const U32*,U32){observedItem=*packed;observedQuantity=*quantity;return reinterpret_cast<UP>(output);}
 bool Load(UP address,const U8* bytes,std::size_t count){DWORD old=0;if(!VirtualProtect(reinterpret_cast<void*>(address),count,PAGE_EXECUTE_READWRITE,&old))return false;memcpy(reinterpret_cast<void*>(address),bytes,count);return FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(address),count)!=FALSE;}
 UP __fastcall Generate(void*,int,bool,void*,int){generatedRecipient=reward_eligibility::recipient;return RewardEligibilityFlagHook(nullptr,19530073u);}
}
template<class Require>void PersonalTierPreviewFixtures(Require& require,UP d,UP p){
 using namespace fixture;using namespace personal_preview_abi;
 require(personal_preview_fixture::Load(imageBase+copyRva,copyBytes.data(),copyBytes.size()),"native_preview_copy_loaded_in_inert_fixture");
 require(personal_preview_fixture::Load(imageBase+consumerRva,consumerBytes.data(),consumerBytes.size()),"native_preview_argument_bridge_loaded_in_inert_fixture");
 endpoint(0x8B7AF0,reinterpret_cast<UP>(&personal_preview_fixture::Consumer));
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&personal_preview_fixture::Has));
 unsigned cases=0;personal_preview_fixture::reads=personal_preview_fixture::foreignReads=0;
 for(U32 slot=1;slot<=6;++slot)for(unsigned f=0;f<personal_tier::families.size();++f){
  const auto& family=personal_tier::families[f];const unsigned length=personal_tier::lengths[f];
  for(unsigned previous=0;previous<=length;++previous)for(unsigned offered=0;offered<length;++offered){
   reset(slot);if(previous)ownedTierEffects.push_back(family[previous-1]);
   alignas(16) std::array<U8,80> record{};record.fill(0xA5);
   const U32 packed=selection_abi::goodsCategoryBits|family[offered];memcpy(record.data(),&packed,4);
   const auto original=record;U32 viewId=0;auto* previewResult=PersonalTierPreviewCopyHook(record.data(),&viewId);
   const U32 expected=selection_abi::goodsCategoryBits|family[std::min(previous,length-1)];
   require(previewResult==&viewId&&viewId==expected,"local_view_uses_actual_local_next_tier_even_when_peer_owns_max");
   require(record==original,"source_descriptor_and_quantity_are_byte_unchanged");
   std::array<U8,256> view{};U32 flags=0;
   Fn<UP(__fastcall*)(void*,const U32*,U32,const U32*)>(consumerRva)(view.data(),&viewId,3,&flags);
   require(personal_preview_fixture::observedItem==expected&&personal_preview_fixture::observedQuantity==3,"actual_native_view_constructor_receives_correct_item_and_original_quantity");
   alignas(16) std::array<U8,80> selected{};memcpy(selected.data(),&packed,4);*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;std::array<UP,2> row{};
   PersonalTierLookupHook(row.data(),static_cast<int>(family[offered]),selected.data());
   require(Read<U32>(reinterpret_cast<UP>(selected.data()))==viewId,"menu_and_actual_acquisition_use_same_item_id");
   require(LocalData()==d&&LocalPlayer()==p&&queueSize==0&&remoteWrites==0,"no_new_reward_grant_or_remote_state_change");++cases;
  }
 }
 reset(1);U32 packed=selection_abi::goodsCategoryBits|8972002u,out=0;
 const auto savedLocal=*reinterpret_cast<UP*>(world.data()+0x174E8);*reinterpret_cast<UP*>(world.data()+0x174E8)=0;
 PersonalTierPreviewCopyHook(&packed,&out);require(out==packed,"unknown_local_actor_passthrough_no_guessed_progress");*reinterpret_cast<UP*>(world.data()+0x174E8)=savedLocal;
 packed=8972002u;PersonalTierPreviewCopyHook(&packed,&out);require(out==packed,"weapon_category_not_treated_as_ability");
 packed=selection_abi::goodsCategoryBits|700u;PersonalTierPreviewCopyHook(&packed,&out);require(out==packed,"ordinary_goods_unmodified");
 packed=selection_abi::goodsCategoryBits|8972002u;PersonalTierPreviewCopyHook(&packed,&packed);require(packed==(selection_abi::goodsCategoryBits|8972002u),"alias_source_not_rewritten");
 static U32 nonStack=0;PersonalTierPreviewCopyHook(&packed,&nonStack);require(nonStack==packed,"non_stack_output_gets_original_copy_only");
 require(personal_preview_fixture::foreignReads==0,"peer_effect_list_never_read_by_local_preview_or_acquisition");
 // The two reused local-generation sites use the local actor, not inherited
 // early-factory TLS. Validate their actual wrapper and the real singleton flag.
 std::array<U8,32> savedGenerator{};memcpy(savedGenerator.data(),reinterpret_cast<void*>(imageBase+0x56ABB0),savedGenerator.size());
 endpoint(0x56ABB0,reinterpret_cast<UP>(&personal_preview_fixture::Generate));
 const auto savedBack=Read<UP>(p+0x10);*reinterpret_cast<UP*>(p+0x10)=p;
 unsigned durationCases=0;
 for(U32 slot=1;slot<=6;++slot)for(unsigned owns=0;owns<2;++owns){
  reset(slot);if(owns)ownedTierEffects.push_back(8330500u);
  const UP prior=reinterpret_cast<UP>(remote.data());reward_eligibility::recipient=prior;reward_eligibility::generationLot=71;
  U32 context=4200200;const auto answer=LocalRewardGenerate(&context,3,true,nullptr,7);
  require(answer==(owns?0u:1u)&&personal_preview_fixture::generatedRecipient==p,"duration_allowed_once_for_actual_local_recipient_slots_1_to_6");
  require(reward_eligibility::recipient==prior&&reward_eligibility::generationLot==71,"local_generation_restores_previous_scope");++durationCases;
 }
 *reinterpret_cast<UP*>(p+0x10)=savedBack;reward_eligibility::recipient=0;reward_eligibility::generationLot=0;
 require(personal_preview_fixture::Load(imageBase+0x56ABB0,savedGenerator.data(),savedGenerator.size()),"inert_generation_endpoint_restored");
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&hasEffect));reset(1);
 printf("PERSONAL_TIER_PREVIEW_PASS|cases=%u|native_copy_and_argument_bridge|same_as_acquisition|local_slots_1_to_6|peer_never_read|no_ground_write|duration_cases=%u|NOT_GAMEPLAY\n",cases,durationCases);
}
