// Real production readers, recovery, flag hook and installed generation calls
// run in owned host memory. This never opens or runs the game.
namespace ability_roots_fixture {
inline std::array<U8,0x80> manager{},remoteManager{};
inline std::array<std::array<U8,0x80>,ability_roots::roots.size()> nodes{};
inline std::array<U8,0x180> health{};
inline std::array<UP,2> registry{};
inline std::array<U32,162> saved{};
inline unsigned applies{};
inline UP owner{};
inline void ClearLive(){manager.fill(0);*reinterpret_cast<UP*>(manager.data()+0x10)=owner;nodes={};}
inline void PutLive(U32 id,U32 flags=4){
 const int index=ability_roots::Index(id);if(index<0)std::abort();
 auto& n=nodes[static_cast<unsigned>(index)];const UP address=reinterpret_cast<UP>(n.data());
 const bool linked=*reinterpret_cast<U32*>(n.data()+8)==id;
 if(!linked){*reinterpret_cast<UP*>(n.data()+0x38)=Read<UP>(reinterpret_cast<UP>(manager.data())+8);*reinterpret_cast<UP*>(manager.data()+8)=address;}
 *reinterpret_cast<U32*>(n.data()+8)=id;*reinterpret_cast<U32*>(n.data()+0x68)=flags;
}
// Local-only test endpoint: append one active entry for the real training request path.
inline UP __fastcall TrainingApply(void* who,int effect,bool){
 const U32 id=static_cast<U32>(effect),rank=repeat_choice::BloodRank(id);
 if(id==8972260u && reinterpret_cast<UP>(who)==owner){
  auto& n=nodes[0];*reinterpret_cast<U32*>(n.data()+8)=id;
  *reinterpret_cast<U32*>(n.data()+0x68)=4;
  *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(n.data());++applies;return id;
 }
 if(reinterpret_cast<UP>(who)!=owner||!rank||rank>nodes.size())std::abort();
 auto& n=nodes[rank-1u];
 *reinterpret_cast<U32*>(n.data()+8)=id;
 *reinterpret_cast<U32*>(n.data()+0x68)=4u;
 *reinterpret_cast<UP*>(n.data()+0x38)=Read<UP>(reinterpret_cast<UP>(manager.data())+8);
 *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(n.data());
 ++applies;return id;
}
inline UP __fastcall Apply(void* who,int effect,bool){
 if(reinterpret_cast<UP>(who)!=owner)std::abort();++applies;PutLive(static_cast<U32>(effect));return static_cast<UP>(effect);
}
}
template<class Require>void AbilityRootRecoveryFixtures(Require& require,UP d,UP p){
 using namespace ability_roots_fixture;
 const auto savedRecovery=ability_roots::recovery;const auto oldFlag=reward_eligibility::originalFlag;
 const auto priorRecipient=reward_eligibility::recipient;const U32 priorLot=reward_eligibility::generationLot;
 const auto beforePlayer=fixture::player,beforeData=fixture::data,beforeRemote=fixture::remote;
 owner=p;
 *reinterpret_cast<UP*>(p+8)=0xFFFFFFFF10C00000ULL;
 *reinterpret_cast<UP*>(p+0x190)=reinterpret_cast<UP>(manager.data());
 *reinterpret_cast<UP*>(p+0x5A0)=d;
 *reinterpret_cast<UP*>(p+0x1B8)=reinterpret_cast<UP>(registry.data());
 registry[0]=reinterpret_cast<UP>(health.data());
 *reinterpret_cast<UP*>(health.data()+8)=p;
 *reinterpret_cast<int*>(health.data()+0x140)=1000;*reinterpret_cast<int*>(health.data()+0x144)=1000;
 *reinterpret_cast<UP*>(d+0x700)=reinterpret_cast<UP>(saved.data());
 const UP peer=reinterpret_cast<UP>(fixture::remote.data());
 *reinterpret_cast<UP*>(peer+0x190)=reinterpret_cast<UP>(remoteManager.data());
 *reinterpret_cast<UP*>(remoteManager.data()+0x10)=peer;
 // Execute the exact native ID-only reader, rather than a fixture ownership map.
 DWORD readerProtection{};
 require(VirtualProtect(reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.size(),PAGE_EXECUTE_READWRITE,&readerProtection)!=FALSE,"owned_native_reader_page_executable");
 memcpy(reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size());
 FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.size());
 {
  using namespace training_ground;
  const auto priorTraining=st;const bool dirty=listChanged;
  const auto priorView=published;
  st={};ClearLive();applies=0;
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::TrainingApply));
  {
   namespace hs = relic_sys::hp_skill;
   namespace re = reward_eligibility;
   constexpr U32 id=8972260u;
   static_assert(re::FindRule(19530086u)->item==id && re::FindRule(19530086u)->ownedEffect==id &&
                 re::FindRule(19530086u)->originalFlag==0 && re::rules.size()==74);
   const auto savedPending=re::pending_rewards::state;
   const auto savedWho=re::recipient;
   const auto savedHero=Read<U8>(d+0xC7);
   const bool loadedBefore=keep::loaded;
   const auto savedHealth=health;
   hs::Row shared{};
   *reinterpret_cast<U32*>(shared.bytes+hs::Text)=id;
   for(auto at:hs::Rates)*reinterpret_cast<float*>(shared.bytes+at)=1.f;
   shared.bytes[999]=0x72;
   const UP src=reinterpret_cast<UP>(&shared);
   re::recipient=p;
   re::pending_rewards::state={};
   for(U8 h=0;h<=11;++h){
    *reinterpret_cast<U8*>(d+0xC7)=h;
    const bool expected=h==1||h==2||h==3||h==5||h==7||h==8||h==9;
    require(RewardEligibilityFlagHook(nullptr,re::hpSkillFlag)==U32(expected),"hp_skill_recipient_class");
   }
   *reinterpret_cast<U8*>(d+0xC7)=1;
   re::pending_rewards::state.active=true;re::pending_rewards::state.count=1;
   re::pending_rewards::state.goods[0]=id;
   require(!RewardEligibilityFlagHook(nullptr,re::hpSkillFlag),"hp_skill_pending");
   re::pending_rewards::state={};
   st.player=p;st.data=d;st.map=lottery::kHubMap;keep::loaded=true;
   const UP node=reinterpret_cast<UP>(nodes[0].data());
   *reinterpret_cast<UP*>(node)=src;
   require(GiveHubSkill(p,d)==1 && GiveHubSkill(p,d)==1 && applies==1 && st.effectN==1 && st.hubSkill,"hp_skill_hub_add_once");
   require(Read<float>(Read<UP>(node)+56)==1.25f,"hp_skill_immediate_hub");
   require(!RewardEligibilityFlagHook(nullptr,re::hpSkillFlag),"hp_skill_owned");
   require(PassiveChoiceHook(reinterpret_cast<void*>(p),int(id),false,nullptr)==0 && applies==1,"hp_skill_reject_delayed_pick");
   alignas(16) U8 buddy[0x600]{},otherHp[0x180]{},otherNode[0x80]{},otherMgr[0x80]{};
   const UP b=reinterpret_cast<UP>(buddy),bn=reinterpret_cast<UP>(otherNode),bm=reinterpret_cast<UP>(otherMgr);
   UP otherBattle=reinterpret_cast<UP>(otherHp);
   *reinterpret_cast<UP*>(b+0x190)=bm;*reinterpret_cast<UP*>(bm+0x10)=b;
   *reinterpret_cast<UP*>(bm+8)=bn;*reinterpret_cast<UP*>(bn)=src;
   *reinterpret_cast<UP*>(b+0x1B8)=reinterpret_cast<UP>(&otherBattle);
   *reinterpret_cast<UP*>(otherBattle+8)=b;*reinterpret_cast<int*>(otherBattle+0x144)=2200;
   *reinterpret_cast<U32*>(bn+8)=8972033u;
   hs::Frame(b);require(Read<UP>(bn)==src,"hp_skill_non_holder");
   *reinterpret_cast<U32*>(bn+8)=id;
   hs::Frame(b);require(Read<float>(Read<UP>(bn)+56)==1.55f,"hp_skill_peer_own_hp");
   const int hp[]={0,199,200,1000,2200,7833,20000,20200,1000000,1000,999,0};
   const int pct[]={0,0,5,25,55,195,500,505,25000,25,20,0};
   for(size_t j=0;j<std::size(hp);++j){
    *reinterpret_cast<int*>(health.data()+0x144)=hp[j];
    *reinterpret_cast<int*>(health.data()+0x140)=1;
    hs::Frame(p);
    const UP row=Read<UP>(node);
    require(row && Read<U8>(row+999)==0x72 && Read<U32>(row+hs::Text)==id,"hp_skill_keep_row");
    for(const auto at:hs::Rates){
     require(Read<float>(row+at)==float(100+pct[j])/100.f,"hp_skill_rate");
     require(Read<float>(src+at)==1.f && Read<float>(Read<UP>(bn)+at)==1.55f,"hp_skill_personal_only");
    }
    printf("HP_SKILL|hp=%d|pct=%d|x=%.2f|peer=1.55\n",hp[j],pct[j],double(Read<float>(row+56)));
   }
   // A fresh node with the same HP must get a snapshot, and a non-card must not.
   *reinterpret_cast<int*>(health.data()+0x144)=1000;
   *reinterpret_cast<UP*>(node)=src;hs::Frame(p);require(Read<float>(Read<UP>(node)+56)==1.25f,"hp_skill_restored_node");
   *reinterpret_cast<UP*>(node)=src;*reinterpret_cast<U32*>(node+8)=8972033u;
   hs::Frame(p);require(Read<UP>(node)==src,"hp_skill_removed");
   require(Has(C::kAbilities,id),"hp_skill_training_whitelist");
   ability_roots::Expedition(true);
   ability_roots::Acquired(p,id,0x40000000u|id,1,false);
   require(ability_roots::Selected(p,id)&&!ability_roots::Selected(peer,id),"hp_skill_local_acquired");
   ability_roots::Expedition(false);
   require(!ability_roots::Selected(p,id),"hp_skill_new_run");
   re::pending_rewards::state=savedPending;re::recipient=savedWho;
   *reinterpret_cast<U8*>(d+0xC7)=savedHero;
   keep::loaded=loadedBefore;health=savedHealth;
   st={};ClearLive();applies=0;
   printf("HP_SKILL_PASS|19530086->8972260|held|pending|classes=1235789|hub|two_holders|nonholder|regrant|run_reset\n");
  }

  Request add{};add.kind=KAbilityAdd;add.id=8972240u;
  for(U32 n=1;n<=6;++n){
   const auto level=(std::min)(5u,n);
   require(Run(d,p,add,1000u*n)==ROk,"training_blood_add");
   Publish(p,1000u*n);
   require(applies==level&&st.effectN==level&&recluse_latent::BloodLevel(p)==level&&recluse_latent::BloodLevel(peer)==0,"training_blood_personal_tier");
   require(published.heldN==1&&published.held[0][0]==8972240u&&published.held[0][1]==level,"training_blood_public_count");
   require(CountOn(p,repeat_choice::BloodId(level))==1&&CountOn(p,8972240u)==1,"training_blood_identity");
  }
  ClearLive();st=priorTraining;listChanged=dirty;published=priorView;
  printf("TRAINING_BLOOD_PASS|root_requests=6|unique=5|max=5|peer=0|held_and_active_agree\n");
 }
 fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::Apply));
 reward_eligibility::originalFlag=&root_pool_fixture::HostFlag;
 unsigned cases=0;std::uint64_t at=1000;
 for(U32 slot=1;slot<=6;++slot)for(unsigned index=0;index<ability_roots::roots.size();++index){
  // Reeds has no FindRule row; its inclusion is the Reeds-once flag on the same recipient.
  const U32 id=ability_roots::roots[index],flag=id==reeds_once::Effect?reeds_once::Flag:root_pool_fixture::Flag(id);
  for(unsigned state=0;state<6;++state){
   fixture::reset(slot);ability_roots::recovery={};saved.fill(0xFFFFFFFFu);ClearLive();applies=0;
   // 0 unowned; 1 saved, actor record lost; 2 live; 3 retired; 4 temporarily
   // suppressed; 5 actually applied but not yet serialized by the native save.
   if(state>=1&&state<=4){saved[62]=id;saved[63]=0x3F800000u;}
   if(state>=2)PutLive(id,state==3?2u:state==4?0x40004u:4u);
   reward_eligibility::recipient=p;
   const bool oldHas=HasAbility(p,id);
   const auto allowed=RewardEligibilityFlagHook(nullptr,flag);
   if(allowed!=(state==0?1u:0u))printf("ABILITY_ROOT_CASE_FAIL|slot=%u|id=%u|state=%u|allowed=%llu|oldHas=%d|saved=%d|owner=%p|data=%p|actor_data=%p|saved_pointer=%p\n",slot,id,state,static_cast<unsigned long long>(allowed),oldHas?1:0,ability_roots::SavedOwns(p,id)?1:0,reinterpret_cast<void*>(ability_roots::LocalOwner(p).player),reinterpret_cast<void*>(LocalData()),reinterpret_cast<void*>(Read<UP>(p+0x5A0)),reinterpret_cast<void*>(Read<UP>(d+0x700)));
   require(allowed==(state==0?1u:0u),"acquired_root_excluded_even_while_actor_effect_is_missing");
   if(state==1)require(!oldHas&&ability_roots::SavedOwns(p,id),"reported_loss_branch_reproduced_old_live_only_check_would_allow_duplicate");
   const auto savedBefore=saved;ability_roots::Tick(p,at+=1000);
   require(applies==((state==1||state==3)?1u:0u),"only_saved_absent_or_retired_root_restored");
   require(saved==savedBefore&&queueSize==0,"recovery_is_not_acquisition_and_creates_no_reward_or_saved_entry");
   ability_roots::Tick(p,at+16);require(applies==((state==1||state==3)?1u:0u),"no_per_frame_reapplication");
   ability_roots::Tick(p,at+300);require(applies==((state==1||state==3)?1u:0u),"restored_live_root_not_reapplied");
   require(!ability_roots::SavedOwns(peer,id),"remote_recipient_never_uses_local_saved_roots");
   ++cases;
  }
  saved.fill(0xFFFFFFFFu);saved[62]=id;saved[63]=0x3F800000u;ClearLive();ability_roots::recovery={};applies=0;
  ability_roots::ExplicitlyRemoved(p,id);ability_roots::Tick(p,at+=1000);
  require(!applies&&!ability_roots::SavedOwns(p,id),"explicit_removal_respected_despite_stale_native_saved_entry");
  ability_roots::Acquired(p,id,0x40000000u|id,1,true);
  require(!ability_roots::SavedOwns(p,id),"nested_application_cannot_undo_intentional_removal");
  ability_roots::Acquired(p,id,0x40000000u|id,1,false);ability_roots::Tick(p,at+=1000);
  require(applies==1&&ability_roots::SavedOwns(p,id),"real_reselection_reenables_recovery");
  ClearLive();applies=0;ready=false;ability_roots::Tick(p,at+=1000);ready=true;
  require(!applies,"loading_not_ready_never_restores_old_actor");
  *reinterpret_cast<int*>(health.data()+0x140)=0;ability_roots::Tick(p,at+=1000);
  require(!applies,"dead_actor_not_rearmed");*reinterpret_cast<int*>(health.data()+0x140)=1000;
  const UP savedPointer=Read<UP>(d+0x700);*reinterpret_cast<UP*>(d+0x700)=0;
  require(!ability_roots::SavedOwns(p,id),"missing_saved_table_is_not_ownership");
  *reinterpret_cast<UP*>(d+0x700)=savedPointer;++cases;
 }
 {
  using namespace ability_roots;
  Choices t{};
  for(U32 id:{9402207u,9402202u,8972143u,8972042u,8972449u,8976210u,8972180u,8972240u,8972240u,8610100u})Remember(t,id);
  require(t.id[2]==9402207&&t.id[chargeSlot]==8972143&&t.blood==2,"fall_restore_highest_tiers_and_blood_copies");
  require(t.id[Slot(8972449)]==8972449&&Slot(8610100)==slots&&Slot(9402299)==slots,"card_no_weapon_or_invalid_tier");
  Expedition(true);
  Acquired(p,8976210u,0x40000000u|8976210u,1,false);
  require(Selected(p,8976210u)&&!Selected(peer,8976210u),"owned_woe_across_reset_local_only");
  ExplicitlyRemoved(p,8976210u);require(!Selected(p,8976210u),"run_woe_explicit_clear");
  Acquired(p,8972180u,0x40000000u|8972180u,1,false);
  require(Selected(p,8972180u),"oath_once_when_live_list_lost");
  for(U32 level=1;level<=5;++level){
   const U32 card=repeat_choice::BloodId(level);
   Acquired(p,card,0x40000000u|card,1,false);
   require(Selected(p,card)&&!Selected(peer,card)&&Selected(p,8972240u),"blood_root_and_tier_local_recovery");
  }
  Expedition(false);require(!Selected(p,9402504u),"blood_new_run_reset");require(!Selected(p,8972180u),"new_run_free_to_offer_again");
 }
 // Reproduce each omitted native E8 call with no recipient, then execute its
 // actual installed LocalRewardGenerate relay with the same saved ownership.
 auto* memory=reinterpret_cast<U8*>(imageBase);
 auto seed=[&](UP rva,const auto& bytes){memcpy(memory+rva,bytes.data(),bytes.size());};
 for(const auto& site:reward_eligibility::once::sites)seed(site.rva,site.bytes);
 seed(fate_native_abi::flagRva,fate_native_abi::flagBytes);
 seed(fate_native_abi::generationCallRva,fate_native_abi::generationCallBytes);
 seed(reward_eligibility::secondaryGenerationRva,reward_eligibility::secondaryGenerationBytes);
 seed(reward_eligibility::setterRva,reward_eligibility::setterBytes);
 seed(local_eligibility_abi::probeRva,local_eligibility_abi::probeBytes);
 seed(local_eligibility_abi::materializeRva,local_eligibility_abi::materializeBytes);
 seed(local_eligibility_abi::probeOwnerRva,local_eligibility_abi::probeOwnerBytes);
 seed(local_eligibility_abi::materializeOwnerRva,local_eligibility_abi::materializeOwnerBytes);
 constexpr U8 prefix[]={0x48,0x83,0xEC,0x38,0x8B,0x44,0x24,0x60,0x89,0x44,0x24,0x20,0x90,0x90,0x90,0x90};
 constexpr U8 suffix[]={0x48,0x83,0xC4,0x38,0xC3};
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  seed(site.callRva,site.call);memcpy(memory+site.ownerRva,site.owner.data(),site.ownerLength);
  memcpy(memory+site.callRva-sizeof prefix,prefix,sizeof prefix);memcpy(memory+site.callRva+5,suffix,sizeof suffix);
  DWORD previous{};require(VirtualProtect(memory+site.callRva-sizeof prefix,sizeof prefix+5+sizeof suffix,PAGE_EXECUTE_READWRITE,&previous)!=FALSE,"owned_machine_call_page_executable");
 }
 fixture::endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));
 saved.fill(0xFFFFFFFFu);saved[62]=8640100u;saved[63]=0x3F800000u;ClearLive();ability_roots::recovery={};
 root_pool_fixture::flag=root_pool_fixture::Flag(8640100u);reward_eligibility::recipient=0;reward_eligibility::generationLot=71;
 U32 context=4200200u;
 FlushInstructionCache(GetCurrentProcess(),memory,0x700000);
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  const auto invoke=reinterpret_cast<reward_eligibility::GenerateFn>(imageBase+site.callRva-sizeof prefix);
  require(invoke(&context,3,true,nullptr,7)==1u&&root_pool_fixture::seen==0,"original_unscoped_machine_call_reproduces_owned_duplicate");++cases;
 }
 std::vector<Patch> patches;require(AddRewardEligibilityPatches(memory+0x6E0000,imageBase+0x6E0000,patches),"production_additional_local_scope_prepared");
 DWORD relayProtection{};require(VirtualProtect(memory+0x6E0000,0x10000,PAGE_EXECUTE_READWRITE,&relayProtection)!=FALSE,"owned_relay_pages_executable");
 for(const auto& patch:patches)memcpy(reinterpret_cast<void*>(patch.address),patch.after.data(),patch.after.size());
 FlushInstructionCache(GetCurrentProcess(),memory,0x700000);
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  const auto invoke=reinterpret_cast<reward_eligibility::GenerateFn>(imageBase+site.callRva-sizeof prefix);
  require(invoke(&context,3,true,nullptr,7)==0u&&root_pool_fixture::seen==p,"installed_machine_call_filters_actual_local_saved_root");
  require(reward_eligibility::recipient==0&&reward_eligibility::generationLot==71,"local_machine_call_restores_previous_thread_scope");++cases;
 }
 fixture::player=beforePlayer;fixture::data=beforeData;fixture::remote=beforeRemote;
 ability_roots::recovery=savedRecovery;reward_eligibility::originalFlag=oldFlag;
 reward_eligibility::recipient=priorRecipient;reward_eligibility::generationLot=priorLot;
 fixture::endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&fixture::hasEffect));
 fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&fixture::applyEffect));
 fixture::reset(1);
 printf("ABILITY_ROOT_RECOVERY_PASS|cases=%u|slots_1_to_6|actual_native_reader|saved_actor_loss|no_reward_replay|intentional_removal|all_three_native_local_sites|NOT_GAMEPLAY\n",cases);
}
int RunAbilityRootRecoveryTargetedTest(){
 const auto previousBase=imageBase;const auto previousLimit=localSlotLimit.load();
 auto* memory=static_cast<U8*>(VirtualAlloc(nullptr,0x4000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
 if(!memory)return 1;
 imageBase=reinterpret_cast<UP>(memory);localSlotLimit=6;
 const UP d=reinterpret_cast<UP>(fixture::data.data()),p=reinterpret_cast<UP>(fixture::player.data());
 *reinterpret_cast<UP*>(memory+0x3C078D0)=reinterpret_cast<UP>(fixture::gameData.data());
 *reinterpret_cast<UP*>(fixture::gameData.data()+8)=d;
 *reinterpret_cast<UP*>(memory+0x3C0F0A8)=reinterpret_cast<UP>(fixture::world.data());
 *reinterpret_cast<UP*>(fixture::world.data()+0x174E8)=p;
 auto require=[](bool ok,const char* label){if(!ok){printf("ABILITY_ROOT_TARGETED_FAIL|%s\n",label);std::abort();}};
 AbilityRootRecoveryFixtures(require,d,p);
 ready=false;installed=false;imageBase=previousBase;localSlotLimit=previousLimit;VirtualFree(memory,0,MEM_RELEASE);
 return 0;
}
