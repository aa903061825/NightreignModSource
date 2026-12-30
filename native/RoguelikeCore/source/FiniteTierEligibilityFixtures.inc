// Exercises the actual production Evaluate(), not a reimplementation.
template<class Require>void FiniteTierEligibilityFixtures(Require& require){
 unsigned checks=0;
 for(unsigned f=0;f<personal_tier::families.size();++f){
  const auto& family=personal_tier::families[f];const auto length=personal_tier::lengths[f];
  if(echo_release::Rank(family[0]))continue;   // its own flag: EchoReleaseFixtures
  if(quest_master::Rank(family[0]))continue;   // its own flag, no pool rule: RootPoolGenerationFixtures, QuestMasterFixtures
  for(unsigned previous=0;previous<=length;++previous)
   for(unsigned cumulative=0;cumulative<2;++cumulative)
    for(unsigned hostFlag=0;hostFlag<2;++hostFlag)
     for(unsigned known=0;known<2;++known){
      unsigned eligible=0;
      for(unsigned offered=0;offered<length;++offered){
       const U32 item=family[offered];U32 flag=0;
       for(unsigned i=0;i<reward_eligibility::rules.size();++i)
        if(reward_eligibility::rules[i].item==item){flag=reward_eligibility::firstFlag+i;break;}
       require(flag!=0,"every_finite_tier_has_a_real_pool_rule");
       unsigned hostQueries=0;
       const bool result=reward_eligibility::Evaluate(flag,known!=0,[&](U32 effect){
        if(!previous)return false;
        if(!cumulative)return effect==family[previous-1];
        for(unsigned i=0;i<previous;++i)if(effect==family[i])return true;
        return false;
       },[&](U32){++hostQueries;return hostFlag!=0;});
       const bool expected=known?(previous<length&&offered==0):offered==0;
       require(result==expected,"finite_pool_uses_recipient_progress_not_host_or_offered_tier");
       require(hostQueries==0,"finite_progress_does_not_read_other_players_global_flags");
       eligible+=result?1u:0u;++checks;
      }
      require(eligible==(!known||previous<length?1u:0u),"one_base_token_until_personal_cap");
     }
 }
 unsigned previous=999;
 require(personal_tier::Family(8972033)>=0&&personal_tier::Family(8972035)>=0,"new_character_skill_family_registered");
 require(personal_tier::Next(8972035,[](U32){return false;},previous)==8972033&&previous==0,"first_skill_pick_cannot_skip_to_plus_two");
 require(personal_tier::Next(8972002,[](U32){return false;},previous)==8972000&&previous==0,"first_marika_pick_cannot_skip_to_plus_two");
 unsigned originalCalls=0;
 require(reward_eligibility::Evaluate(123456,false,[](U32){return false;},[&](U32 id){++originalCalls;return id==123456;}),"unrelated_native_unlock_passes_through");
 require(originalCalls==1,"unrelated_native_flag_called_once");
 printf("FINITE_TIER_ELIGIBILITY_PASS|checks=%u|families=6|host_independent|single_root_until_cap|unknown_base_token|cap_excluded|NOT_GAMEPLAY\n",checks+5);
 for(unsigned owned=0;owned<2;++owned){
  unsigned reads=0;
  const bool allowed=reward_eligibility::Evaluate(19530075u,true,[&](U32 effect){require(effect==8972036u,"ultimate_awakening_exact_owned_effect");return owned!=0;},[&](U32){++reads;return false;});
  require(allowed==(owned==0),"ultimate_awakening_one_pick_per_actual_recipient");
  require(reads==0,"ultimate_awakening_no_shared_world_flag");
 }
 unsigned legacyCalls=0;
 require(reward_eligibility::Evaluate(19530074u,true,[](U32){return true;},[&](U32 flag){++legacyCalls;return flag==19530074u;}),"historical_flag_not_reassigned");
 require(legacyCalls==1,"historical_flag_original_query_preserved");
 printf("ULTIMATE_AWAKENING_ELIGIBILITY_PASS|actual_Evaluate|NOT_GAMEPLAY\n");

 for(unsigned mask=0;mask<8;++mask)for(unsigned valid=0;valid<2;++valid){
  unsigned reads=0;
  const bool allowed=reward_eligibility::AllowsMaleniaResolve(valid!=0,[&](U32 id){
   ++reads;
   return id==1262500u?(mask&1u)!=0:(mask&4u)!=0;   // 1262500 = tree skill pick; bit 2 = no marker
  });
  require(allowed==(valid&&(mask&5u)==1u),"hoarah_requires_unowned_confirmed_malenia_actual_recipient");
  require(valid||reads==0,"hoarah_unknown_recipient_never_borrows_host_state");
 }
 printf("HOARAH_MALENIA_ELIGIBILITY_PASS|16_actual_predicate_cases|unknown_denied|no_host_flag|NOT_GAMEPLAY\n");

 for(unsigned mask=0;mask<8;++mask)for(unsigned valid=0;valid<2;++valid){
  unsigned reads=0;
  const bool allowed=reward_eligibility::AllowsMaleniaSkillUse(valid!=0,[&](U32 id){
   ++reads;return id==1262500u?(mask&1u)!=0:id==8972154u?(mask&4u)!=0:false;
  });
  require(allowed==(valid&&(mask&5u)==1u),"skill_use_class8_malenia_only_before_personal_cap");
  require(valid||reads==0,"unknown_skill_use_recipient_never_borrows_local_variant");
 }
 puts("MALENIA_SKILL_USE_ELIGIBILITY_PASS|16_actual_predicate_cases|other_class_rows_preserved|NOT_GAMEPLAY");

}
