namespace menu_fixture {
 alignas(16) std::array<std::array<U8,0x100>,3> records{};
 alignas(16) std::array<U32,12> storage{};
 std::array<UP,4> choices{};unsigned growth{};
 UP __fastcall lookup(void*,U32 id){for(auto& r:records)if(Read<U32>(reinterpret_cast<UP>(r.data())+0x78)==id)return reinterpret_cast<UP>(r.data());return 0;}
 UP __fastcall grow(void* collection,void*,const U32* value){auto v=static_cast<UP*>(collection);++growth;const auto n=(v[2]-v[1])/4;v[1]=reinterpret_cast<UP>(storage.data());v[2]=v[1]+n*4;v[3]=v[1]+storage.size()*4;*reinterpret_cast<U32*>(v[2])=*value;v[2]+=4;return v[2]-4;}
 void clearList(bool capacity=true){storage={};const UP base=reinterpret_cast<UP>(storage.data());choices={0,base,base,base+(capacity?storage.size()*4:0)};growth=0;}
}
template<class Require>void PrivateRewardMenuFixtures(Require& require,UP data,UP player){
 using namespace fixture;using namespace menu_fixture;
 auto* memory=reinterpret_cast<U8*>(imageBase+0x4000000);DWORD protection{};
 require(VirtualProtect(memory,0x2000,PAGE_EXECUTE_READWRITE,&protection)!=0,"menu_native_oracle_executable_memory");
 require(PreparePrivateMenuCopies(memory,reinterpret_cast<UP>(memory)),"native_menu_calls_relocated");
 FlushInstructionCache(GetCurrentProcess(),memory,0x2000);
 endpoint(private_menu_abi::lookupRva,reinterpret_cast<UP>(&lookup));endpoint(0x56D840,reinterpret_cast<UP>(&grow));
 const UP oldSource=Read<UP>(player+8),oldNrsc=sixPlayerNrscBase;unsigned cases=0;
 *reinterpret_cast<UP*>(player+8)=0xFFFFFFFF10C00000ULL;sixPlayerNrscBase=1;
 for(U32 slot=1;slot<=6;++slot)for(U32 lot:{6999580u,6999630u,6999700u,6999710u,89762210u})for(bool reserve:{false,true}){
  reset(slot);records={};
  for(unsigned i=0;i<3;++i){const UP n=reinterpret_cast<UP>(records[i].data());
   *reinterpret_cast<UP*>(n+0x10)=i<2?reinterpret_cast<UP>(records[i+1].data()):0;
   *reinterpret_cast<UP*>(n+0x18)=i?reinterpret_cast<UP>(records[i-1].data()):0;
   *reinterpret_cast<U32*>(n+0x78)=((i+1)<<8)|2u;
   *reinterpret_cast<UP*>(n+0x80)=Read<UP>(player+8)+UP(slot)*100;
   *reinterpret_cast<std::uint16_t*>(n+0xCA)=0x4040u;
   *reinterpret_cast<U32*>(n+0xD8)=lot;
  }
  if(!IsLocalRewardLot(lot)){
   localRewardChains={};
   require(!PrivateGroupQueryHook(itemManager.data(),0x102),"external_group_without_exact_registration_is_not_a_choice");
   RegisterLocalRewardChain(reinterpret_cast<UP>(records[0].data()),3,true);
  }
  const auto original=records;
  for(unsigned chosen=0;chosen<3;++chosen){
   const U32 id=Read<U32>(reinterpret_cast<UP>(records[chosen].data())+0x78);clearList(reserve);
   require(!originalGroupQuery(itemManager.data(),id),"v4_owner_zero_fails_actual_native_choice_query");
   require(!originalGroupCollect(itemManager.data(),id,choices.data())&&choices[2]==choices[1],"v4_owner_zero_fails_actual_native_candidate_enumeration");
   require(PrivateGroupQueryHook(itemManager.data(),id),"complete_private_group_opens_native_choice_path");
   require(PrivateGroupCollectHook(itemManager.data(),id,choices.data()),"production_hook_runs_native_collection");
   require((choices[2]-choices[1])/4==3&&storage[0]==0x102&&storage[1]==0x202&&storage[2]==0x302,"all_three_candidate_handles_in_original_order");
   require(records==original,"menu_enumeration_never_rewrites_reward_owner_or_choices");
   require(growth==(reserve?0u:1u),"native_vector_capacity_and_growth_branches");
   ++cases;
  }
  const UP n=reinterpret_cast<UP>(records[0].data());
  *reinterpret_cast<U32*>(n+0xD8)=12345;clearList();require(!PrivateGroupQueryHook(itemManager.data(),0x102)&&!PrivateGroupCollectHook(itemManager.data(),0x102,choices.data()),"ordinary_unowned_nonprivate_pickups_unchanged");
  records=original;*reinterpret_cast<UP*>(n+0x80)=0xDEADBEEF;require(!PrivateGroupQueryHook(itemManager.data(),0x102),"foreign_owner_cannot_open_private_menu");
  records=original;*reinterpret_cast<UP*>(reinterpret_cast<UP>(records[1].data())+0x10)=0;require(!PrivateGroupQueryHook(itemManager.data(),0x102),"partial_or_consumed_groups_not_reopened");
  records=original;*reinterpret_cast<std::uint16_t*>(n+0xCA)|=0x80u;clearList();require(PrivateGroupQueryHook(itemManager.data(),0x102)&&PrivateGroupCollectHook(itemManager.data(),0x102,choices.data()),"ordinary_native_owned_group_passthrough");
  require((choices[2]-choices[1])/4==3,"ordinary_native_group_still_enumerates_three");
  require(!PrivateGroupQueryHook(itemManager.data(),0x999999),"missing_record_does_not_create_menu");
  require(LocalData()==data&&LocalPlayer()==player,"menu_has_no_player_state_writes");
 }
 for(U32 slot=1;slot<=6;++slot){
  reset(slot);records={};const UP root=reinterpret_cast<UP>(records[0].data());
  *reinterpret_cast<U32*>(root+0x78)=0x102;*reinterpret_cast<UP*>(root+0x80)=Read<UP>(player+8)+UP(slot)*100;
  *reinterpret_cast<std::uint16_t*>(root+0xCA)=0x4040;*reinterpret_cast<U32*>(root+0xD8)=89762200;
  *reinterpret_cast<U32*>(root+0x28)=0x40000000u|8972080u;
  RegisterLocalRewardChain(root,1,true);
  const auto before=records;clearList();require(!originalGroupQuery(itemManager.data(),0x102),"single_ability_original_owner_zero_query_reproduced");
  require(PrivateGroupQueryHook(itemManager.data(),0x102),"registered_single_ability_opens_native_selection");
  require(PrivateGroupCollectHook(itemManager.data(),0x102,choices.data())&&(choices[2]-choices[1])/4==1&&storage[0]==0x102,"actual_native_enumerator_returns_only_selected_ability");
  require(records==before,"single_ability_menu_preserves_record_and_ownership");
  *reinterpret_cast<U32*>(root+0x78)=0x202;RegisterLocalRewardChain(root,1,false);clearList();
  require(!PrivateGroupQueryHook(itemManager.data(),0x202),"ordinary_single_pouch_does_not_open_choice_menu");
 }
 printf("LOCAL_CHOICE_STYLE_V1_PASS|single_ability_native_choice_menu|ordinary_single_pickup_preserved|slots=1..6|NOT_GAMEPLAY\n");
 *reinterpret_cast<UP*>(player+8)=oldSource;sixPlayerNrscBase=oldNrsc;
 printf("PRIVATE_CHOICE_MENU_FIXTURES_PASS|cases=%u|actual_native_query_and_enumerator|old_failure_reproduced|three_handles_preserved|slots=1..6|no_owner_mutation|not_live_gameplay\n",cases);
}
