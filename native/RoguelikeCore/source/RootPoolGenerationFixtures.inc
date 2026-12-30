// Exercise the real recipient wrappers, flag hook and local acquisition in the inert native host.
namespace root_pool_fixture {
 UP local{},remote{},seen{};U32 flag{};unsigned calls{},foreignReads{},hostReads{};
 std::vector<U32> remoteEffects;
 bool __fastcall HasEffect(void* state,int effect){
  const auto address=reinterpret_cast<UP>(state);
  if(address==local)return std::find(fixture::ownedTierEffects.begin(),fixture::ownedTierEffects.end(),static_cast<U32>(effect))!=fixture::ownedTierEffects.end();
  ++foreignReads;
  return address==remote&&std::find(remoteEffects.begin(),remoteEffects.end(),static_cast<U32>(effect))!=remoteEffects.end();
 }
 U32 __fastcall HostFlag(void*,U32){++hostReads;return 0;}
 UP __fastcall Generate(void* context,int mode,bool allow,void* option,int index){
  if(!context||mode!=3||!allow||option||index!=7)std::abort();
  ++calls;seen=reward_eligibility::recipient;return RewardEligibilityFlagHook(nullptr,flag);
 }
 U32 Flag(U32 item){if(item==echo_release::Card)return echo_release::Flag;if(item==quest_master::Card)return quest_master::Flag;for(unsigned n=0;n<reward_eligibility::rules.size();++n)if(reward_eligibility::rules[n].item==item)return reward_eligibility::firstFlag+n;std::abort();}
}
#include "QuestMasterFixtures.inc"
template<class Require>void RootPoolGenerationFixtures(Require& require,UP d,UP p){
    {
        namespace group=relic_sys::eng;
        const int empty[]={-1,-1,-1}, gaol[]={-1,6430000,6430010}, prince[]={-1,6210000,-1};
        for (int npc : {35600110,35700110,79300010,79300110})
            require(group::StrongKindForNpc(npc,empty)==3,"hunt_duo_group_runes");
        require(group::StrongKindForNpc(49801030,gaol)==1 && group::StrongKindForNpc(45102010,gaol)==1 &&
                group::StrongKindForNpc(79301010,prince)==2 && group::StrongKindForNpc(79301110,prince)==2 &&
                group::StrongKindForNpc(35600172,empty)==0,"hunt_duo_no_family_match");
        const auto rows=[](int flag, int night){
            int n=0;for(const auto& g:relic_sys::eng::kGroupBoss)
                if(g.flag==flag && (night<0 || g.night==night)) ++n;
            return n;
        };
        require(rows(46800820,0)==1 && rows(52030800,1)==1,"hunt_duo_two_clears");
        require(!rows(46800800,-1) && !rows(52130800,-1),"hunt_duo_no_double_reward");
        printf("HUNT_DUO_PASS|4 group members|2 unique clear flags|native gaol and prince unchanged\n");
    }
 using namespace fixture;using namespace root_pool_fixture;
 local=p;root_pool_fixture::remote=reinterpret_cast<UP>(fixture::remote.data());
 const UP peer=root_pool_fixture::remote;const auto back=Read<UP>(p+0x10);
 const auto peerCtl=Read<UP>(peer+0x190),peerBack=Read<UP>(peer+0x10);
 *reinterpret_cast<UP*>(p+0x10)=p;*reinterpret_cast<UP*>(peer+0x190)=peer;*reinterpret_cast<UP*>(peer+0x10)=peer;
 auto oldReader=reward_eligibility::originalFlag;reward_eligibility::originalFlag=&HostFlag;
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&root_pool_fixture::HasEffect));
 endpoint(0x56ABB0,reinterpret_cast<UP>(&Generate));
 endpoint(personal_tier::lookupRva,reinterpret_cast<UP>(&tier_fixture::lookup));
 unsigned localCases=0,peerCases=0,acquisitionCases=0;
 for(U32 slot=1;slot<=6;++slot)for(unsigned f=0;f<personal_tier::families.size();++f){
  const auto& family=personal_tier::families[f];const unsigned length=personal_tier::lengths[f];
  for(unsigned progress=0;progress<=length;++progress)for(unsigned peerFull=0;peerFull<2;++peerFull){
   reset(slot);if(progress)ownedTierEffects.push_back(family[progress-1]);remoteEffects.clear();if(peerFull)remoteEffects.push_back(family[length-1]);
   flag=Flag(family[0]);foreignReads=hostReads=calls=0;
   reward_eligibility::recipient=peer;reward_eligibility::generationLot=71;
   U32 context=4200100;const auto answer=LocalRewardGenerate(&context,3,true,nullptr,7);
   require(answer==(progress<length?1u:0u)&&seen==p&&calls==1,"root_allowed_after_first_acquisition_until_local_cap");
   require(foreignReads==0&&hostReads==0,"local_pool_never_reads_peer_state_or_host_level_flags");
   require(reward_eligibility::recipient==peer&&reward_eligibility::generationLot==71,"local_pool_scope_restored");++localCases;
   // Early per-recipient factories must use their explicit recipient instead.
   calls=0;const auto peerAnswer=RecipientRewardGenerate(&context,3,true,nullptr,7,peer);
   require(peerAnswer==(peerFull?0u:1u)&&seen==peer&&calls==1,"early_pool_uses_explicit_recipient_not_host");++peerCases;
   if(progress<length){
    std::array<U8,0x50> selected{};std::array<UP,2> row{};
    *reinterpret_cast<U32*>(selected.data())=selection_abi::goodsCategoryBits|family[0];
    *reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
    PersonalTierLookupHook(row.data(),static_cast<int>(family[0]),selected.data());
    require(tier_fixture::lastLookup==static_cast<int>(family[progress]),"base_pool_token_acquires_exactly_one_personal_step");
    require(Read<U32>(reinterpret_cast<UP>(selected.data()))==(selection_abi::goodsCategoryBits|family[progress]),"native_selection_and_effect_identity_align");++acquisitionCases;
   }
   require(LocalData()==d&&LocalPlayer()==p&&remoteWrites==0,"no_peer_mutation_or_extra_reward");
  }
 }
 unsigned durationCases=0;
 for(U32 slot=1;slot<=6;++slot)for(unsigned owns=0;owns<2;++owns){
  reset(slot);if(owns)ownedTierEffects.push_back(8330500u);flag=Flag(8330500u);foreignReads=hostReads=0;
  remoteEffects={8330500u};reward_eligibility::recipient=peer;reward_eligibility::generationLot=71;
  U32 context=4200200;const auto answer=LocalRewardGenerate(&context,3,true,nullptr,7);
  require(answer==(owns?0u:1u)&&seen==p&&foreignReads==0&&hostReads==0,"duration_singleton_local_only_preserved");++durationCases;
 }
 reset(1);ownedTierEffects.push_back(8979000u);reward_eligibility::recipient=p;
 require(RewardEligibilityFlagHook(nullptr,19539904u)==1u,"radahn_owner_may_receive_improved_dodging");
 //  武器大师: held -> not offered; not held -> offered; unknown recipient -> offered; never a host flag read
 reset(1);ownedTierEffects.push_back(reward_eligibility::weaponMasterCard);reward_eligibility::recipient=p;hostReads=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::weaponMasterFlag)==0u&&hostReads==0,"weapon_master_held_not_offered");
 reset(1);reward_eligibility::recipient=p;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::weaponMasterFlag)==1u&&hostReads==0,"weapon_master_offered_until_held");
 reward_eligibility::recipient=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::weaponMasterFlag)==1u&&hostReads==0,"weapon_master_unknown_recipient_offered");
 //  黑刀的盟誓: held -> not offered; not held -> offered; unknown recipient -> offered; never a host flag read
 reset(1);ownedTierEffects.push_back(reward_eligibility::blackKnifeOathCard);reward_eligibility::recipient=p;hostReads=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::blackKnifeOathFlag)==0u&&hostReads==0,"black_knife_oath_held_not_offered");
 reset(1);reward_eligibility::recipient=p;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::blackKnifeOathFlag)==1u&&hostReads==0,"black_knife_oath_offered_until_held");
 reward_eligibility::recipient=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::blackKnifeOathFlag)==1u&&hostReads==0,"black_knife_oath_unknown_recipient_offered");
 //  等级降低时，提升攻击力: held -> not offered; not held -> offered; unknown recipient -> offered; never a host flag read
 reset(1);ownedTierEffects.push_back(reward_eligibility::levelDownCard);reward_eligibility::recipient=p;hostReads=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::levelDownFlag)==0u&&hostReads==0,"level_down_held_not_offered");
 reset(1);reward_eligibility::recipient=p;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::levelDownFlag)==1u&&hostReads==0,"level_down_offered_until_held");
 reward_eligibility::recipient=0;
 require(RewardEligibilityFlagHook(nullptr,reward_eligibility::levelDownFlag)==1u&&hostReads==0,"level_down_unknown_recipient_offered");
 //  嘉豪之路: a quest card: held -> not offered; not held -> offered (7499 is no longer read here, QuestCardOdds.h weights it)
 reset(1);ownedTierEffects.push_back(quest_jiahao::Card);reward_eligibility::recipient=p;hostReads=0;
 require(RewardEligibilityFlagHook(nullptr,quest_jiahao::CardFlag)==0u,"jiahao_held_not_offered");
 reset(1);reward_eligibility::recipient=p;hostReads=0;
 require(RewardEligibilityFlagHook(nullptr,quest_jiahao::CardFlag)==1u&&hostReads==0,"jiahao_offered_no_cutoff_read");
 {   // 弹幕大师: offered until +4, with any number waiting unopened
  auto& pend=reward_eligibility::pending_rewards::state;const auto saved=pend;auto hook=[](){return RewardEligibilityFlagHook(nullptr,quest_master::Flag);};
  const auto& T=quest_master::Tiers;
  reset(1);reward_eligibility::recipient=p;hostReads=0;pend=reward_eligibility::pending_rewards::State{};
  require(hook()==1u&&hostReads==0&&!reward_eligibility::QuestMasterAgain(p),"quest_master_fresh_offered");
  pend.active=true;pend.goods[0]=quest_master::Card;pend.count=1;
  require(hook()==1u,"quest_master_waiting_still_offered");
  for(const U32 id:quest_master::Lines)ownedTierEffects.push_back(id);
  require(hook()==1u&&!reward_eligibility::QuestMasterAgain(p),"quest_master_old_lines_do_not_count");
  for(U32 n=0;n<3;++n){ownedTierEffects.push_back(T[n]);require(hook()==1u&&reward_eligibility::QuestMasterAgain(p),"quest_master_below_plus_four_offered");}
  ownedTierEffects.push_back(T[3]);
  require(hook()==0u,"quest_master_full_not_offered");
  pend=reward_eligibility::pending_rewards::State{};require(hook()==0u,"quest_master_full_not_offered_again");
  reward_eligibility::recipient=0;require(hook()==1u&&hostReads==0,"quest_master_unknown_recipient_offered");
  pend=saved;reset(1);reward_eligibility::recipient=p;
 }
 {   //  潜在能力十张: unique cards, 调香师 reads the cutoff, 指巫女 / 协力 need a room, 仿身 two entries it can give again
  using namespace ab10_policy;auto hook=[](U32 f){return RewardEligibilityFlagHook(nullptr,f);};
  reset(1);reward_eligibility::recipient=p;hostReads=0;relic_sys::ab10::room=false;
  require(hook(MoonFlag)==1u&&hook(DeathmatchFlag)==1u&&hook(MimicFlag)==0u&&hook(MaidenFlag)==0u&&hook(CoopFlag)==0u&&hook(RowFlagFirst)==0u&&hostReads==0,"ab10_fresh_recipient");
  require(hook(PerfumerFlag)==1u&&hostReads==0,"ab10_perfumer_no_cutoff_read");
  relic_sys::ab10::room=true;ownedTierEffects.push_back(Moon);ownedTierEffects.push_back(8000000u);
  require(hook(MoonFlag)==0u&&hook(MaidenFlag)==1u&&hook(CoopFlag)==1u&&hook(MimicFlag)==0u&&hook(RowFlagFirst)==1u&&hook(RowFlagFirst+1u)==0u,"ab10_held_unique_and_one_entry");
  ownedTierEffects.push_back(Ailment);require(hook(MimicFlag)==1u&&hook(RowFlagFirst+32u)==1u,"ab10_mimic_two_entries");
  reset(1);reward_eligibility::recipient=p;ownedTierEffects.push_back(8972000u);require(hook(RowFlagFirst+41u)==1u,"ab10_tier_again");
  ownedTierEffects.push_back(8972002u);require(hook(RowFlagFirst+41u)==0u,"ab10_tier_capped");
  reset(1);reward_eligibility::recipient=p;ownedTierEffects.push_back(9402000u+100u*1u+5u);require(hook(RowFlagFirst+37u)==1u,"ab10_repeat_again");
  ownedTierEffects.push_back(9402000u+100u*1u+98u);require(hook(RowFlagFirst+37u)==0u,"ab10_repeat_capped");
  reset(1);reward_eligibility::recipient=p;require(hook(RowFlagFirst+47u)==0u,"ab10_cast_speed_not_held");
  ownedTierEffects.push_back(CastSpeed);require(hook(RowFlagFirst+47u)==1u,"ab10_cast_speed_again");
  reward_eligibility::recipient=0;require(hook(MimicFlag)==0u&&hook(MoonFlag)==1u&&hook(RowFlagFirst)==0u,"ab10_unknown_recipient");
  relic_sys::ab10::room=false;reset(1);
 }
 quest_master_fixture::Run(require,d,p);
 reward_eligibility::originalFlag=oldReader;reward_eligibility::recipient=0;reward_eligibility::generationLot=0;
 *reinterpret_cast<UP*>(p+0x10)=back;*reinterpret_cast<UP*>(peer+0x190)=peerCtl;*reinterpret_cast<UP*>(peer+0x10)=peerBack;
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&fixture::hasEffect));reset(1);
 printf("ROOT_POOL_GENERATION_PASS|local=%u|explicit_recipient=%u|root_acquisitions=%u|duration=%u|slots_1_to_6|no_menu_hook|NOT_GAMEPLAY\n",localCases,peerCases,acquisitionCases,durationCases);
}
