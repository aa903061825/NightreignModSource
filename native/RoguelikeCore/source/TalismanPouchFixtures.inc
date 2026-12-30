namespace pouch_fixture {
unsigned forwarded{};std::array<UP,6> args{};
bool __fastcall Acquire(void* manager,const void* item,bool option,bool* equipped,int* received,bool* acquired){
 ++forwarded;args={reinterpret_cast<UP>(manager),reinterpret_cast<UP>(item),option,reinterpret_cast<UP>(equipped),reinterpret_cast<UP>(received),reinterpret_cast<UP>(acquired)};
 *received=1;*acquired=true;return true;
}
}
template<class Require>void TalismanPouchTransactions(Require& require,UP d,UP p){
 using namespace fixture;
 const UP oldSource=Read<UP>(p+8);*reinterpret_cast<UP*>(p+8)=0xFFFFFFFF10C00000ULL;
 endpoint(0x57A0F0,reinterpret_cast<UP>(&pouch_fixture::Acquire));
 // The exact call patch lands on this relay, preserving all six arguments.
 Code relay;relay.absolute(reinterpret_cast<UP>(&TalismanPouchAcquireHook));const UP where=imageBase+0x2300000;memcpy(reinterpret_cast<void*>(where),relay.b.data(),relay.b.size());DWORD old{};VirtualProtect(reinterpret_cast<void*>(where),0x1000,PAGE_EXECUTE_READWRITE,&old);
 auto acquire=reinterpret_cast<talisman_pouch::AcquireFn>(where);
 for(U32 slot=1;slot<=6;++slot){
  for(U32 id:{talisman_pouch::packed,0x40002776u})for(int n=0;n<=2;++n)for(unsigned cached=0;cached<=2;++cached){
   reset(slot);counts[2]=n;data[0xC6]=static_cast<U8>(cached);pouch_fixture::forwarded=0;
   bool equip=true,taken=true;int received=777;const bool full=id==talisman_pouch::packed&&(n==2||cached==2);
   const bool acquiredResult=acquire(itemManager.data(),&id,true,&equip,&received,&taken);
   require(acquiredResult==!full&&received==(full?0:1)&&taken==!full&&equip,"actual_pouch_hook_leaves_full_quantity_for_native_ground_overflow");
   require(pouch_fixture::forwarded==(full?0u:1u),"no_inventory_add_or_debit_on_full_pouch");
   if(!full)require(pouch_fixture::args==std::array<UP,6>{reinterpret_cast<UP>(itemManager.data()),reinterpret_cast<UP>(&id),1,reinterpret_cast<UP>(&equip),reinterpret_cast<UP>(&received),reinterpret_cast<UP>(&taken)},"six_native_arguments_preserved_by_machine_relay");
  }
  data[0xC6]=0;reset(slot);std::array<U8,0x50> selected{};*reinterpret_cast<U32*>(selected.data())=0x40000000u|TalismanScarab;*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
  PassiveChoiceHook(player.data(),TalismanScarab,false,selected.data());require(queueSize==1,"scarab_actual_choice_commits_one_request");
  ownedTierEffects.push_back(TalismanScarab);TickReward(d,p,slot);require(factoryCalls==2&&orbs[slot]==2&&queueSize==0&&debits==0,"scarab_queue_creates_separate_pouch_and_talisman_group");
  TickReward(d,p,slot);PassiveChoiceHook(player.data(),TalismanScarab,false,selected.data());require(factoryCalls==2&&queueSize==0,"owned_scarab_not_awarded_again");
  reset(slot);ownedTierEffects.push_back(TalismanScarab);TickReward(d,p,slot);require(!factoryCalls,"saved_scarab_ownership_is_not_an_acquisition");
  // FB-eb04fde4. The pouch and the three options are two independent awards for a single choice.
  for(const U32 tier:{TalismanScarab,TalismanScarabSecond}){
   for(const U32 missing:{89762200u,89762210u}){
    reset(slot);EnqueuePassive(p,tier,0x40000000u|tier,1);ownedTierEffects.push_back(tier);
    rejectedTrainingLot=missing;TickReward(d,p,slot);
    require(orbs[slot]==1&&factoryCalls==2,"scarab_first_attempt_one_half");
    rejectedTrainingLot=0;TickReward(d,p,slot);TickReward(d,p,slot);
    require(orbs[slot]==2&&factoryCalls==3&&recipientScope.lot==missing&&!queueSize&&!debits,
            "scarab_recover_only_empty_lot");
   }
  }
  auto rejectBoth=[&](){
   reset(slot);EnqueuePassive(p,TalismanScarab,0x40000000u|TalismanScarab,1);
   ownedTierEffects.push_back(TalismanScarab);accepted=false;TickReward(d,p,slot);
  };
  rejectBoth();accepted=true;TickReward(d,p,slot);TickReward(d,p,slot);
  require(orbs[slot]==2&&factoryCalls==4&&!queueSize,"scarab_empty_pair_recovers_once");
  rejectBoth();TickReward(d,p,slot);TickReward(d,p,slot);
  require(!orbs[slot]&&factoryCalls==4&&!queueSize,"scarab_persistent_reject_bounded");
  rejectBoth();accepted=true;TickReward(d,p,slot==6?1u:slot+1);
  require(factoryCalls==2&&!queueSize,"scarab_no_reassign");
  rejectBoth();accepted=true;if(queueSize)requests[queueHead].chosenAt=GetTickCount64()-6000;
  TickReward(d,p,slot);require(factoryCalls==2&&!queueSize,"scarab_no_late_retry");
  for(U32 lot:{89762200u,89762210u}){
   reset(slot);require(NativeReward(p,lot,slot),"scarab_native_reward_acknowledges_declared_records");
   const bool choice=lot==89762210u;const U32 expected=choice?3u:1u;
   require(privateGroup.count==expected&&CompletePrivateRewardGroup(expected)&&!Read<UP>(privateGroup.root+0x18),"pouch_single_or_talisman_three_same_group");
   require(IsPrivateSelectableGroup(reinterpret_cast<UP>(itemManager.data()),privateGroup.root)==choice,"only_talisman_opens_choice_menu");
   if(choice){
    const UP second=Read<UP>(privateGroup.root+0x10),third=Read<UP>(second+0x10);
    require(second&&third&&!Read<UP>(third+0x10),"three_talisman_nodes_only");
    require(IsPrivateSelectableGroup(reinterpret_cast<UP>(itemManager.data()),second)&&IsPrivateSelectableGroup(reinterpret_cast<UP>(itemManager.data()),third),"each_talisman_option_resolves_same_menu");
   }else require(!Read<UP>(privateGroup.root+0x10),"pouch_not_an_option_in_talisman_group");
  }
 }
 *reinterpret_cast<UP*>(p+8)=oldSource;data[0xC6]=0;reset(1);puts("TALISMAN_SCARAB_RUNTIME_PASS|slots=1..6|actual_six_argument_relay|native_full_remainder|pouch_and_three_choice|once_only|save_restore_no_reward|NOT_GAMEPLAY");
}
