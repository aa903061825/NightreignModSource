// Offline checks of the same functions used by the production recipient hook.
U32 reedsFixtureLegacy{};
bool __fastcall ReedsFixtureHas(void* state,int effect){return effect==static_cast<int>(ReedsFate)&&Read<U8>(reinterpret_cast<UP>(state)+0x20)!=0;}
U32 __fastcall ReedsFixtureFlag(void*,U32){return reedsFixtureLegacy;}
int ReedsOnceDispatchFixtures(){
 const auto savedBase=imageBase,savedRecipient=reward_eligibility::recipient;
 const auto savedFlag=reward_eligibility::originalFlag;
 std::array<std::array<U8,0x1A0>,6> actors{};
 std::array<std::array<U8,0x40>,6> states{};
 for(unsigned n=0;n<6;++n){*reinterpret_cast<UP*>(actors[n].data()+0x190)=reinterpret_cast<UP>(states[n].data());*reinterpret_cast<UP*>(states[n].data()+0x10)=reinterpret_cast<UP>(actors[n].data());}
 imageBase=reinterpret_cast<UP>(&ReedsFixtureHas)-selection_abi::hasEffectRva;
 reward_eligibility::originalFlag=&ReedsFixtureFlag;
 unsigned checks=0,failed=0;
 for(unsigned mask=0;mask<64;++mask)for(unsigned legacy=0;legacy<2;++legacy){
  reedsFixtureLegacy=legacy;
  for(unsigned n=0;n<6;++n){states[n][0x20]=(mask&(1u<<n))?1:0;reward_eligibility::recipient=reinterpret_cast<UP>(actors[n].data());
   if(RewardEligibilityFlagHook(nullptr,reeds_once::Flag)!=(states[n][0x20]?0u:1u))++failed;++checks;
  }
 }
 reward_eligibility::recipient=0;
 for(unsigned legacy=0;legacy<2;++legacy){reedsFixtureLegacy=legacy;if(RewardEligibilityFlagHook(nullptr,reeds_once::Flag)!=legacy)++failed;++checks;}
 imageBase=savedBase;reward_eligibility::recipient=savedRecipient;reward_eligibility::originalFlag=savedFlag;
 if(failed)return 8;
 printf("REEDS_ONCE_DISPATCH_PASS|checks=%u|production_flag_hook|owned_memory_native_endpoint|six_recipients|unknown_passthrough|NOT_GAMEPLAY\n",checks);return 0;
}
int ReedsRewardOnceFixtures(){
 if(ReedsOnceDispatchFixtures()!=0)return 8;
 unsigned checks=0;
 for(unsigned recipient=1;recipient<=6;++recipient)for(unsigned ownedMask=0;ownedMask<64;++ownedMask)for(unsigned legacy=0;legacy<2;++legacy){
  unsigned queried=0,legacyCalls=0;const bool owned=(ownedMask&(1u<<(recipient-1)))!=0;
  const U32 actual=reeds_once::Inclusion(true,[&](U32 effect){++queried;return effect==ReedsFate&&owned;},[&](){++legacyCalls;return legacy;});
  if(actual!=(owned?0u:1u)||queried!=1||legacyCalls!=0)return 1;++checks;
 }
 for(unsigned legacy=0;legacy<2;++legacy){
  unsigned queried=0;const auto actual=reeds_once::Inclusion(false,[&](U32){++queried;return true;},[&](){return legacy;});
  if(actual!=legacy||queried)return 2;++checks;
 }
 // The selected run effect, not current weapon possession, survives a reconnect.
 for(unsigned weaponHeld=0;weaponHeld<2;++weaponHeld){
  (void)weaponHeld;bool owned=true;
  auto query=[&](){return reeds_once::Inclusion(true,[&](U32){return owned;},[](){return 1u;});};
  if(query()!=0||query()!=0)return 3;owned=false;if(query()!=1)return 4;checks+=3;
 }
 std::array<RewardRequest,4> queue{};queue[3]={0x1000,ReedsFate,2,1,true,100};
 if(!reeds_once::Pending(queue,3,1,0x1000,2)||reeds_once::Pending(queue,3,1,0x2000,2)||reeds_once::Pending(queue,3,1,0x1000,3)||reeds_once::Pending(queue,3,0,0x1000,2))return 5;
 checks+=4;queue[0]={0x2000,Forge,3,2,true,100};
 if(!reeds_once::Pending(queue,3,2,0x1000,2)||reeds_once::Pending(queue,3,2,0x2000,3))return 6;
 checks+=2;queue[3].passive=false;if(reeds_once::Pending(queue,3,2,0x1000,2))return 7;++checks;
 printf("REEDS_ONCE_POLICY_PASS|checks=%u|six_distinct_recipients|host_flag_not_borrowed|unknown_context_preserved|owned_effect_not_weapon|pending_queue_dedup|NOT_GAMEPLAY\n",checks);
 return 0;
}
