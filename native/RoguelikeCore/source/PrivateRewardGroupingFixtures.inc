// Compare the production private links with the extracted, position-independent
// native grouping function. No game process is loaded or executed.
template<class Require> void PrivateRewardGroupingFixtures(Require& require,UP d,UP p) {
 using namespace fixture;
 auto native=reinterpret_cast<NativeGroupFn>(imageBase+private_group_abi::functionRva);
 void* code=reinterpret_cast<void*>(imageBase+private_group_abi::functionRva);
 DWORD protection{};VirtualProtect(code,private_group_abi::functionBytes.size(),PAGE_EXECUTE_READWRITE,&protection);
 memcpy(code,private_group_abi::functionBytes.data(),private_group_abi::functionBytes.size());
 FlushInstructionCache(GetCurrentProcess(),code,private_group_abi::functionBytes.size());
 unsigned cases=0;
 eldennr_services::ChoiceRequest capability{};const auto priorCapability=core_services::activeRequest;
 for(U32 role=1;role<=6;++role)for(U32 lot:{6999580u,6999630u,6999700u,6999710u}) {
  reset(role);capability.lot=lot;capability.packetLot=lot%100000000u;capability.expectedCount=3;core_services::activeRequest=IsLocalRewardLot(lot)?nullptr:&capability;privateGroup={};privateInsert={};
  std::array<std::array<U8,0x100>,3> reference{};
  std::array<std::array<U8,0x100>,6> actual{};
  std::array<U8,0xC0> packet{};
  const UP manager=reinterpret_cast<UP>(itemManager.data());
  const UP origin=0x123456789ABCull;
  *reinterpret_cast<UP*>(packet.data()+0x60)=origin;
  recipientScope.thread=static_cast<LONG>(GetCurrentThreadId());recipientScope.player=p;recipientScope.recipient=role;recipientScope.lot=lot;
  privateInsert.thread=recipientScope.thread;privateInsert.packet=reinterpret_cast<UP>(packet.data());privateInsert.manager=manager;
  for(unsigned i=0;i<3;++i) {
   auto ref=reference[i].data();*reinterpret_cast<U32*>(ref+0x78)=2;*reinterpret_cast<UP*>(ref+0x80)=origin;
   *reinterpret_cast<std::uint16_t*>(ref+0xCA)=0x40C0; // Ordinary grouped, owner 1.
   if(i)*reinterpret_cast<UP*>(ref)=reinterpret_cast<UP>(reference[i-1].data());
   native(itemManager.data(),ref,ref);
  }
  for(unsigned tx=0;tx<2;++tx) {
   privateGroup={};
   for(unsigned i=0;i<3;++i) {
    auto node=actual[tx*3+i].data();*reinterpret_cast<U32*>(node+0x78)=2;*reinterpret_cast<UP*>(node+0x80)=origin;
    *reinterpret_cast<U32*>(node+0xD8)=lot;*reinterpret_cast<std::uint16_t*>(node+0xCA)=0x4040;
    if(tx*3+i)*reinterpret_cast<UP*>(node)=reinterpret_cast<UP>(actual[tx*3+i-1].data());
    PrivateRewardGroupHook(itemManager.data(),node,node);
   }
   require(CompletePrivateRewardGroup(),"exact_three_choices_one_native_link_chain");
   for(unsigned i=0;i<3;++i) {
    auto ref=reference[i].data(),node=actual[tx*3+i].data();
    const UP rn=Read<UP>(reinterpret_cast<UP>(ref)+0x10),rp=Read<UP>(reinterpret_cast<UP>(ref)+0x18);
    const UP an=Read<UP>(reinterpret_cast<UP>(node)+0x10),ap=Read<UP>(reinterpret_cast<UP>(node)+0x18);
    require(bool(rn)==bool(an)&&bool(rp)==bool(ap),"same_link_topology_as_actual_native_function");
    require(an==(i<2?reinterpret_cast<UP>(actual[tx*3+i+1].data()):0),"next_choice_stays_in_same_transaction");
    require(ap==(i?reinterpret_cast<UP>(actual[tx*3+i-1].data()):0),"previous_choice_stays_in_same_transaction");
   }
   ++cases;
  }
  require(!Read<UP>(reinterpret_cast<UP>(actual[2].data())+0x10)&&!Read<UP>(reinterpret_cast<UP>(actual[3].data())+0x18),"repeated_rewards_same_owner_are_two_independent_orbs");
  const auto prior=actual;privateInsert.thread=0;std::array<U8,0x100> ordinary{};
  PrivateRewardGroupHook(itemManager.data(),nullptr,ordinary.data());
  require(actual==prior,"ordinary_unscoped_reward_does_not_change_private_groups");
  require(LocalData()==d&&LocalPlayer()==p,"no_local_or_remote_player_state_rewrite");
 }
 privateGroup={};privateInsert={};InterlockedExchange(&recipientScope.thread,0);
 printf("PRIVATE_CHOICE_GROUP_FIXTURES_PASS|cases=%u|slots=1..6|four_private_lots|native_link_oracle|three_choices_one_group|repeat_reward_groups_isolated|not_gameplay\n",cases);
 core_services::activeRequest=priorCapability;
}
