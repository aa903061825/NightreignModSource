// Inert native host. Only row access, generation and effects are simulated.
// PrivateGroupCollectHook continues into the relocated native enumerator.
namespace once_fixture {
namespace route=reward_eligibility::once;
constexpr U32 Marika=8976070,Dodge=8410000,Tier=8972000,Gold=4200600,Purple=4200200;
struct Row {
 U32 pad{},category{1},item{};std::uint16_t weight{100};U8 quantity{1},cls{};
 U32 flag{},key{~0u},dedupe{1},exclude{},discovery{~0u};
};
static_assert(offsetof(Row,flag)==0x10&&offsetof(Row,discovery)==0x20);
bool bloodCase{};unsigned bloodCalls{};
Row gold[]={{0,1,Marika,100,1,0,19530064},{0,1,8000001},{0,1,8000000,100,1,2},
 {0,1,8010000,0},{0,1,8010100,100,1,0,~0u},{0,1,Dodge,100,1,0,19539904},
 {0,1,8020000,100,1,0,0,~0u,1,77},{0,1,8100000},{0,1,700},{0,1,repeat_choice::bloodRoot}};
Row purple[]={{0,1,Tier,100,1,0,19530050},{0,1,8120000},{0,1,8000001}};
U32 __fastcall Flag(void*,U32 f){return f==19009455u||f==77u||f==19009871u;}
quest_odds::Group* __fastcall Table(quest_odds::Group* g,int pool){
 *g={};g->id=pool;g->param=reinterpret_cast<UP>(gold);
 g->count=U32(std::size(gold))-(bloodCase?0u:1u);
 if(pool==Purple){g->param=reinterpret_cast<UP>(purple);g->count=U32(std::size(purple));}
 return g;
}
UP __fastcall At(quest_odds::Group* g,U32 i){return i<g->count?g->param+i*sizeof(Row):0;}
U32 __fastcall Choose(quest_odds::Group* g,U32,U32,void* requested){
 if(bloodCase){
  ++bloodCalls;
  auto& taken=*static_cast<bool*>(requested);
  if(taken)return 7u;
  taken=true;return 9u;
 }
 const U32 i=U32(reinterpret_cast<UP>(requested));const auto f=Read<U32>(At(g,i)+16);
 return !f||RewardEligibilityFlagHook(nullptr,f)?i:~0u;
}
UP __fastcall Generate(void* context,int,bool,void*,int){
 quest_odds::Group g{};Table(&g,Gold);
 const U32 first=route::Select(&g,1,~0u,nullptr);
 if(*static_cast<U32*>(context)==6200000){
  route::Select(&g,1,~0u,reinterpret_cast<void*>(1));
  Table(&g,Purple);route::Select(&g,1,~0u,nullptr);
 }
 return first==0?1u:0u;
}
template<class T>void Put(UP n,T value){*reinterpret_cast<T*>(n)=value;}
template<class Require>void Run(Require& require,UP d,UP p){
 using namespace fixture;
 namespace re=reward_eligibility;
 const auto oldPlayer=player;const auto oldManager=itemManager;const auto oldData=data;const auto oldRecords=menu_fixture::records;
 const UP oldSix=sixPlayerNrscBase,oldFlags=Read<UP>(imageBase+quest_odds::FlagManRva);
 const auto saved=re::pending_rewards::state;const auto reader=re::originalFlag;const auto oldRecipient=re::recipient;
 const auto oldLot=re::generationLot;const auto oldCache=quest_odds::cache;const int oldAbi=quest_odds::abi.exchange(1);
 const auto previous=route::generated;const auto oldDirect=route::grant;
 quest_odds::cache={};reset(1);itemManager={};sixPlayerNrscBase=0;
 const UP manager=reinterpret_cast<UP>(itemManager.data()),src=0x12345678;
 Put(p+8,src);Put(p+0x190,p);Put(p+0x10,p);Put(p+0x5A0,d);Put(d+0xC7,U8(1));
 Put(imageBase+quest_odds::FlagManRva,d);re::originalFlag=&Flag;re::recipient=p;
 endpoint(quest_odds::GroupRva,reinterpret_cast<UP>(&Table));endpoint(quest_odds::RowRva,reinterpret_cast<UP>(&At));
 endpoint(route::SelectRva,reinterpret_cast<UP>(&Choose));endpoint(0x56ABB0,reinterpret_cast<UP>(&Generate));
 endpoint(private_menu_abi::lookupRva,reinterpret_cast<UP>(&menu_fixture::lookup));
 endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&fixture::hasEffect));
 U32 ctx[10]={6200000};UP n[3]{};
 for(U32 k=0;k<3;++k)n[k]=reinterpret_cast<UP>(menu_fixture::records[k].data());
 auto group=[&](U32 header,UP source,U32 selector,U32 lot){
  menu_fixture::records={};Put(manager+0x58,UP(0));Put(manager+0x48,UP(0));
  const UP list=manager+((header&15u)==3u?0x48:0x58);
  const U32 ids[]={Marika,8000001,Tier};
  for(U32 k=0;k<3;++k){
   const UP a=n[k];Put(a,k?n[k-1]:UP(0));Put(a+0x10,k<2?n[k+1]:UP(0));Put(a+0x18,k?n[k-1]:UP(0));
   Put(a+0x20,U8(1));Put(a+0x28,route::Bits|ids[k]);Put(a+0x70,std::uint16_t(1));
   Put(a+0x78,((k+1)<<8)|header);Put(a+0x7C,0x48000010u+k);Put(a+0x80,source);
   Put(a+0xCA,std::uint16_t(0x4040|(selector<<7)));Put(a+0xD8,lot);
   Put(list,a);
  }
 };
 auto collect=[&](U32 header){
  menu_fixture::clearList();
  require(PrivateGroupCollectHook(itemManager.data(),0x200|header,menu_fixture::choices.data()),"once_native_enumerator");
  require(menu_fixture::choices[2]-menu_fixture::choices[1]==12&&menu_fixture::storage[0]==(0x100|header)&&
   menu_fixture::storage[1]==(0x200|header)&&menu_fixture::storage[2]==(0x300|header),"once_three_original_handles");
 };
 // 8972260 must use the same pending scope as the menu. A second scan
 // inside its flag handler would incorrectly reject the current group.
 {
  constexpr U32 card=8972260u,flag=19530086u;
  Row hpRow{0,1,card,100,1,0,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"hp_skill_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hp_skill_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,1,nullptr),"hp_skill_current_group_excluded");
  Put(d+0xC7,U8(4));
  require(!route::Allowed(row,4,nullptr),"hp_skill_menu_hero_gate");
  Put(d+0xC7,U8(1));
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"hp_skill_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hp_skill_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"hp_skill_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"hp_skill_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"hp_skill_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  printf("HP_SKILL_ONCE_PASS|flag=19530086|item=8972260|enemy|object|skip_current|other_player|hero|released|held|second\n");
 }
 // Old predicate fails BOTH tests on a native enemy drop, even in solo.
 group(18,0xABC0,1,6200000);
 require((Read<U32>(n[0]+0x78)&31)!=2&&Read<UP>(n[0]+0x80)!=src,"reproduce_old_enemy_pending_miss");
 re::pending_rewards::Collect(p);
 require(re::pending_rewards::Holds(Marika)&&!RewardEligibilityFlagHook(nullptr,19530064),"enemy_pending_marika");
 ctx[0]=6999600;
 const unsigned blocked=route::blocks.load();
 require(!ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Direct,1)&&route::blocks.load()>blocked,"direct_transmutation_blocked");
 require(FactoryGenerate<route::Enemy>(ctx,0,true,nullptr,-1,0,2)==1,"no_local_borrow_unknown_slot");
 Put(d+8,0u);
 require(!FactoryGenerate<route::Enemy>(ctx,0,true,nullptr,-1,0,1),"solo_zero_pgd_missing_player_lookup");
 Put(d+8,1u);Put(manager+0x58,UP(0));
 ctx[0]=6200000;
 require(FactoryGenerate<route::Enemy>(ctx,0,true,nullptr,-1,p,1)&&route::generated.count==3,"actual_selector_capture");
 for(U32 k=0;k<3;++k){
  const UP prior=Read<UP>(manager+0x58);Put(manager+0x58,n[k]);route::Bind(manager,prior,n[k]+0x20);
 }
 require(route::Known(n[0],p,1)==Gold&&route::Known(n[2],p,1)==Purple,"same_lot_per_option_origin");
 auto before=menu_fixture::records;
 collect(18);require(before==menu_fixture::records,"pending_self_excluded");
 ownedTierEffects={Marika,8972002,Dodge};
 require(!RewardEligibilityFlagHook(nullptr,19539904),"dodge_owned");
 re::generationLot=789;const auto pendingBefore=re::pending_rewards::state;
 collect(18);
 require(route::Goods(n[0])==8100000&&route::Goods(n[1])==8000001&&route::Goods(n[2])==8120000,"stale_held_and_tier_cap_same_pool");
 require(re::recipient==p&&re::generationLot==789&&!memcmp(&pendingBefore,&re::pending_rewards::state,sizeof pendingBefore),"menu_restores_scope");
 for(U32 k=0;k<3;++k)memcpy(before[k].data()+0x28,menu_fixture::records[k].data()+0x28,4);
 require(before==menu_fixture::records,"only_goods_words_changed");
 collect(18);require(before==menu_fixture::records,"open_idempotent");
 require(!re::pending_rewards::Holds(8100000),"no_tag_based_reservation");
 group(18,0xABC0,1,6200000);
 ownedTierEffects={Dodge};
 alignas(16) U8 other[0x100]{};const UP otherNode=reinterpret_cast<UP>(other);
 Put(otherNode+0x28,route::Bits|Marika);Put(otherNode+0x78,2u);Put(otherNode+0x80,src);Put(n[0],otherNode);
 collect(18);require(route::Goods(n[0])==8100000&&route::Goods(otherNode)==Marika,"other_pending_group_reserved");
 ownedTierEffects={Marika,Dodge};
 group(18,0xABC0,2,6200000);before=menu_fixture::records;collect(18);
 require(before==menu_fixture::records,"foreign_enemy_no_mutation");
 group(18,0xABC0,1,6200000);Put(n[1]+0x18,UP(0));before=menu_fixture::records;
 route::BeforeMenu(manager,n[0]);require(before==menu_fixture::records,"broken_backlink_no_mutation");
 group(18,0xABC0,1,6200000);Put(manager+0x58,UP(0));before=menu_fixture::records;
 route::BeforeMenu(manager,n[0]);require(before==menu_fixture::records,"detached_no_mutation");
 const auto second=route::seconds.load();
 Put(manager+0x58,n[2]);PassiveChoiceHook(player.data(),Marika,false,reinterpret_cast<void*>(n[0]+0x28));
 PassiveChoiceHook(player.data(),Tier,false,reinterpret_cast<void*>(n[2]+0x28));
 require(route::seconds.load()==second+1,"second_pick_only_unique");
 ownedTierEffects.clear();Put(n[0]+0x28,route::Bits|Dodge);Put(n[1]+0x28,route::Bits|8979030u);Put(n[2]+0x28,route::Bits|reeds_once::Effect);
 re::pending_rewards::Collect(p);
 require(!RewardEligibilityFlagHook(nullptr,19539904)&&!RewardEligibilityFlagHook(nullptr,19539903)&&
         !RewardEligibilityFlagHook(nullptr,reeds_once::Flag),"pending_dodge_resolve_reeds");
 Put(manager+0x58,UP(0));re::pending_rewards::Collect(p);
 require(RewardEligibilityFlagHook(nullptr,19539904)&&RewardEligibilityFlagHook(nullptr,19539903),"resolved_releases_pending");
 // The transaction stub reports Forge/Energy as held while effectApplied is set.
 effectApplied=false;require(RewardEligibilityFlagHook(nullptr,re::energyFlag)&&route::IsUnique(re::energyCard),"energy_offered_unheld");
 Put(n[2]+0x28,route::Bits|re::energyCard);Put(manager+0x58,n[2]);re::pending_rewards::Collect(p);
 require(!RewardEligibilityFlagHook(nullptr,re::energyFlag),"energy_once_pending");
 Put(manager+0x58,UP(0));re::pending_rewards::Collect(p);require(RewardEligibilityFlagHook(nullptr,re::energyFlag),"energy_pending_released");
 effectApplied=true;require(!RewardEligibilityFlagHook(nullptr,re::energyFlag),"energy_once_held");
 ownedTierEffects.clear();
 sixPlayerNrscBase=imageBase;Put(imageBase+0x183018,6u);
 for(U32 role=1;role<=6;++role){
  reset(role);group(2,src+100*role,0,6999710);re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(Marika),"nrsc_private_owner");
  for(U32 k=0;k<3;++k){auto tag=route::Identity(n[k],p,role);tag.pool=k==2?Purple:Gold;route::Remember(tag);}
  RegisterLocalRewardChain(n[0],3,true);
  ownedTierEffects={Marika,Dodge};collect(2);
  require(route::Goods(n[0])==8100000&&route::Goods(n[2])==Tier,"private_repair_keeps_uncapped");
  group(2,src+100*((role%6)+1),0,6999710);re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(Marika),"nrsc_private_foreign");
  group(19,0x8000,object_choice_split::Fold(role),~0u);
  for(auto ptr:n){Put(ptr+0xC8,U8(3));Put(ptr+0xB4,role+0x59);}
  re::pending_rewards::Collect(p);require(re::pending_rewards::Holds(Marika),"object_owner_from_variant3");
  collect(19);require(route::Goods(n[0])==8100000,"object_intersection_repair");
  group(18,0x9000+100*role,object_choice_split::Fold(role),~0u);re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(Marika)==(role==1),"fold_alone_is_not_owner");
  if(role==1)continue;
  before=menu_fixture::records;route::BeforeMenu(manager,n[1]);
  require(before==menu_fixture::records,"unresolved_fold_not_written");
  alignas(16) U8 anchor[0x100]{};const UP a=reinterpret_cast<UP>(anchor);
  Put(a+0x78,18u);Put(a+0x7C,0x48000010u-3*(role-1));Put(a+0xCA,std::uint16_t(0x40C0));Put(a+0x80,UP(0x9064));Put(a+0xD8,~0u);Put(n[0],a);
  re::pending_rewards::Collect(p);require(re::pending_rewards::Holds(Marika),"fold_exact_anchor");
  if(role==4){
   Put(n[0]+0x80,UP(0x9000+200));re::pending_rewards::Collect(p);
   require(!re::pending_rewards::Holds(Marika),"fold_other_recipient_ignored");
  }
  Put(n[0],UP(0));
 }
 // Shared exclusion vector, one extra same-table call only at cap, no virtual flag.
 reset(1);sixPlayerNrscBase=0;bloodCase=true;bloodCalls=0;
 quest_odds::Group goldTable{};Table(&goldTable,Gold);
 route::Draw frame{};frame.site=route::Enemy;auto* parent=route::draw;route::draw=&frame;
 bool used=false;ownedTierEffects={9402503};
 require(route::Select(&goldTable,1,~0u,&used)==9&&bloodCalls==1,"blood_four_can_take_fifth");
 used=false;ownedTierEffects={9402504};
 require(route::Select(&goldTable,1,~0u,&used)==7&&bloodCalls==3,"blood_full_one_same_pool_redraw");
 route::draw=parent;
 group(18,0xABC0,1,6200000);Put(n[0]+0x28,route::Bits|repeat_choice::bloodRoot);
 auto bloodTag=route::Identity(n[0],p,1);bloodTag.pool=Gold;route::Remember(bloodTag);
 ownedTierEffects={9402503};collect(18);
 require(route::Goods(n[0])==repeat_choice::bloodRoot,"blood_unopened_four_not_capped");
 ownedTierEffects={9402504,Marika,Dodge};collect(18);
 require(route::Goods(n[0])==8100000,"blood_unopened_five_capped");
 bloodCase=false;
 route::Slot test[3]{};test[0].n=2;test[0].choices[0]=7;test[0].choices[1]=8;test[1].n=1;test[1].choices[0]=7;
 route::Plan best{};route::Match(test,3,0,{},best);
 require(best.score==2&&best.items[0]==8&&best.items[1]==7,"menu_distinct_matching_tight_pool");
 require(!async_log::Observation("ONCE_BLOCK|")&&!async_log::Observation("ONCE_SWAP|")&&!async_log::Observation("ONCE_SECOND|"),"once_events_not_observations");
 re::originalFlag=reader;re::recipient=oldRecipient;re::generationLot=oldLot;re::pending_rewards::state=saved;
 route::generated=previous;route::grant=oldDirect;
 quest_odds::cache=oldCache;quest_odds::abi=oldAbi;Put(imageBase+quest_odds::FlagManRva,oldFlags);
 sixPlayerNrscBase=oldSix;player=oldPlayer;itemManager=oldManager;data=oldData;menu_fixture::records=oldRecords;
 endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));reset(1);
 printf("ONCE_REWARD_PASS|old_enemy_miss|transmutation|selector_origin|dodge|held_and_cap|distinct_three|private_enemy_object|slots_1_to_6|second|NOT_GAMEPLAY\n");
}
} // namespace once_fixture
