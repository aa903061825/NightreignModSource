namespace private_fixture {
 unsigned inserted{},dispatched{};bool allocationSucceeds=true;std::array<U8,0xC0> saved{};
 UP __fastcall insert(void*,void* packet){++inserted;memcpy(saved.data(),packet,saved.size());return allocationSucceeds?UP(0x1234):0;}
 void __fastcall dispatch(void*,void*){++dispatched;}
}
template<class Require>void PrivateRewardTransactionFixtures(Require& require,UP d,UP p){
 using namespace fixture;
 endpoint(private_reward_abi::localInsertRva,reinterpret_cast<UP>(&private_fixture::insert));
 endpoint(private_reward_abi::dispatchRva,reinterpret_cast<UP>(&private_fixture::dispatch));
 eldennr_services::ChoiceRequest capability{};const auto priorCapability=core_services::activeRequest;
 for(U32 role=1;role<=6;++role)for(U32 lot:{6999580u,6999630u,6999700u,6999710u,89762200u,89762210u}){
  reset(role);capability.lot=lot;capability.packetLot=lot%100000000u;capability.expectedCount=3;core_services::activeRequest=IsLocalRewardLot(lot)?nullptr:&capability;std::array<U8,0xC0> packet{};const UP q=reinterpret_cast<UP>(packet.data());
  *reinterpret_cast<U32*>(packet.data()+0x58)=0x12u;*reinterpret_cast<U32*>(packet.data()+0xB8)=lot;
  *reinterpret_cast<std::uint16_t*>(packet.data()+0xAA)=0x47C5u;
  recipientScope.thread=static_cast<LONG>(GetCurrentThreadId());recipientScope.player=p;recipientScope.lot=lot;recipientScope.recipient=role;
  privateInsert={};private_fixture::inserted=private_fixture::dispatched=0;private_fixture::allocationSucceeds=true;
  const auto before=packet;PrivateRewardInsertHook(itemManager.data(),packet.data());
  require(privateInsert.created==1&&privateInsert.rejected==0&&private_fixture::inserted==1&&!private_fixture::dispatched,"native_local_record_ack_without_broadcast");
  require((Read<U32>(q+0x58)&0x10u)==0&&(Read<std::uint16_t>(q+0xAA)&0x780u)==0&&(Read<U8>(q+0xAA)&0x40)!=0,"private_record_network_off_visible_without_two_bit_owner_alias");
  for(unsigned i=0;i<packet.size();++i)if(i!=0x58&&i!=0xAA&&i!=0xAB)require(packet[i]==before[i],"payload_and_choices_preserved");
  require(!privateInsert.thread&&!privateInsert.packet&&!privateInsert.manager,"insertion_scope_cleared");
  private_fixture::allocationSucceeds=false;PrivateRewardInsertHook(itemManager.data(),packet.data());
  require(privateInsert.created==1&&privateInsert.rejected==1&&!private_fixture::dispatched,"native_failure_not_claimed_as_award_or_broadcast");
  *reinterpret_cast<U32*>(packet.data()+0x58)=0x11u;PrivateRewardInsertHook(itemManager.data(),packet.data());
  require(private_fixture::inserted==2&&privateInsert.rejected==2,"wrong_record_type_fails_closed");
  *reinterpret_cast<U32*>(packet.data()+0xB8)=12345;PrivateRewardInsertHook(itemManager.data(),packet.data());require(private_fixture::dispatched==0,"unexpected_packet_never_broadcasts_from_private_scope");InterlockedExchange(&recipientScope.thread,0);const auto ordinary=packet;PrivateRewardInsertHook(itemManager.data(),packet.data());
  require(private_fixture::dispatched==1&&packet==ordinary,"ordinary_rewards_unchanged");
  require(LocalData()==d&&LocalPlayer()==p,"no_remote_owner_mutation");
 }
 core_services::activeRequest=priorCapability;
 InterlockedExchange(&recipientScope.thread,0);privateInsert={};
 puts("PRIVATE_REWARD_TRANSACTION_PASS|slots=1..6|service_and_test_night_lots|native_record_ack|no_network_dispatch|ordinary_rewards_unchanged|simulated_endpoints_not_gameplay");
}
