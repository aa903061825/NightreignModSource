// Included by OnceFixtures.inc. The same synthetic player, record chains and row access as the other menu tests.
namespace deck_test {
namespace re=reward_eligibility;
inline int Send(int hero,std::initializer_list<U32> ids) {
 relic_api::Req q{};q.size=sizeof q;q.op=relic_api::OpDeck;q.a=hero;
 for(U32 id:ids)q.uid[q.n++]=id;
 return relic_sys::RequestImpl(&q);
}
template<class Require,class Make> void Check(Require& require,Make& group,UP (&nodes)[3],UP pg,UP actor,UP src){
 using namespace fixture;
 constexpr U32 a=8974002,b=8974003,c=8974006;
 const UP mgr=reinterpret_cast<UP>(itemManager.data());
 const auto oldDeck=ability_deck::active;const U8 oldCls=Read<U8>(pg+0xC7);
 const auto oldState=re::pending_rewards::state;const UP was=re::recipient;
 const auto oldLot=re::generationLot;const auto parent=route::draw;
 const auto hub=quest::atHub.exchange(false);
 const auto oldChains=localRewardChains;const auto oldCursor=localRewardChainCursor;
 reset(1);sixPlayerNrscBase=0;Put(pg+0xC7,U8(1));Put(actor+8,src);
 const auto current=[&]{return ability_deck::For(actor,Read<U8>(pg+0xC7));};
 require(current().hero==-1,"deck_no_message");
 require(Send(0,{a,a,8000001u,8000000u,~0u,7u})==0&&current().Removed(a)&&!current().Removed(8000001)&&!current().Removed(8000000)&&!current().Removed(~0u),"deck_accept_known");
 for(U32 stat:ability_deck::DeckStat)require(!current().CanOffer(stat)&&!current().Removed(stat),"deck_stat_protected");
 const auto keep=current();
 require(Send(0,{a})==0&&current().bits==keep.bits,"deck_resend");
 relic_api::Req q{};q.size=sizeof q;q.op=relic_api::OpDeck;q.a=0;q.n=101;
 require(relic_sys::RequestImpl(&q)==relic_api::Bad&&Send(-2,{a})==relic_api::Bad&&Send(10,{a})==relic_api::Bad&&current().bits==keep.bits,"deck_bad_preserves");
 q.n=100;q.uid[99]=b;require(relic_sys::RequestImpl(&q)==0&&current().Removed(b)&&!current().Removed(a),"deck_full_replace_100");
 require(Send(9,{a})==0&&current().hero==-1,"deck_other_hero");
 Put(pg+0xC7,U8(10));require(current().Removed(a)&&ability_deck::For(actor+1,10).hero==-1,"deck_local_hero_only");
 require(Send(-1,{a})==0&&current().hero==-1&&Send(9,{b})==0&&Send(9,{})==0&&current().hero==-1,"deck_clear");
 Put(pg+0xC7,U8(1));
 require(Send(0,{a})==0&&Send(0,{0u,8000001u,8000000u})==0&&current().hero==-1,"deck_only_unknown");
 printf("ABILITY_DECK_API_PASS|hero|bad|replace|100|resend|clear|invalid_goods|remote\n");
 endpoint(quest_odds::GroupRva,reinterpret_cast<UP>(&Table));endpoint(quest_odds::RowRva,reinterpret_cast<UP>(&At));
 endpoint(route::SelectRva,reinterpret_cast<UP>(&Choose));endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&fixture::hasEffect));
 mixedCase=true;
 const auto offer=[&](U32 kind,U32 owner,U32 first,U32 second,U32 third,bool tagged){
  group(kind,kind==2?src:UP(0xCDE0),owner,6200000);
  if(kind==2)RegisterLocalRewardChain(nodes[0],3,true);
  const U32 items[]={first,second,third};
  static U32 serial=0x57000000;
  for(U32 i=0;i<3;++i){
   const UP n=nodes[i];Put(n+0x28,route::Bits|items[i]);Put(n+0x7C,++serial);
   if(kind==19){Put(n+0xC8,U8(3));Put(n+0xB4,owner+0x59);}
   if(tagged){auto tag=route::Identity(n,actor,1);tag.pool=Purple;route::Remember(tag);}
  }
  route::BeforeMenu(mgr,nodes[1]);
 };
 const auto item=[&](U32 i){return route::Goods(nodes[i]);};
 for(U32 kind:{2u,18u,19u})for(bool tag:{true,false}){
  Send(0,{CleanA});offer(kind,kind==2?0:1,a,b,CleanA,tag);
  require(item(0)==a&&item(1)==b&&item(2)==CleanB,"deck_clean_private_enemy_object");
  Send(0,{CleanB});route::BeforeMenu(mgr,nodes[1]);
  require(item(0)==a&&item(1)==b&&item(2)==CleanA,"deck_midrun_next_open");
  Send(0,{a,b,c});offer(kind,kind==2?0:1,a,b,c,tag);
  require(item(0)&&item(1)&&item(2)&&item(0)!=item(1)&&item(0)!=item(2)&&item(1)!=item(2),"deck_three_distinct");
  bool good=false;for(U32 i=0;i<3;++i){require(!current().Removed(item(i)),"deck_all_removed_slots");good|=!route::Drawback(item(i));}
  require(good,"deck_one_clean");
 }
 offer(18,2,a,b,CleanA,true);require(item(0)==a&&item(1)==b&&item(2)==CleanA,"deck_foreign_untouched");
 Send(0,{a,b,c,8974012,8976210,CleanA,CleanB});offer(18,1,a,b,CleanA,true);
 require(item(0)==a&&item(1)==b&&item(2)==CleanA,"deck_empty_keeps_three");
 re::recipient=actor;route::Draw frame{};frame.site=route::Direct;route::draw=&frame;
 re::pending_rewards::Collect(actor,nodes,3);
 for(U32 lot:{6999590u,6999600u,6999610u}){
  re::generationLot=lot;
  quest_odds::Group pool{};Table(&pool,4299030+int((lot-6999590)));
  const auto pick=[&]{return route::Select(&pool,1,~0u,nullptr);};
  require(pick()==0,"deck_direct_exhausted_keeps_original");
  Send(0,{a,b,c,8974012,8976210,CleanA});
  require(pick()==6,"deck_direct_unflagged");
  ownedTierEffects={CleanB};require(pick()==0,"deck_direct_held_fallback");ownedTierEffects.clear();
  re::pending_rewards::state.goods[0]=CleanB;re::pending_rewards::state.count=1;
  require(pick()==0,"deck_direct_pending_fallback");re::pending_rewards::state.count=0;
  re::recipient=reinterpret_cast<UP>(remote.data());require(pick()==0,"deck_direct_not_remote");re::recipient=actor;
  re::generationLot=6200000;require(pick()==0,"deck_not_generation_filter");
  Send(0,{a,b,c,8974012,8976210,CleanA,CleanB});
 }
 mixedCase=false;Send(-1,{});ability_deck::active=oldDeck;
 route::draw=parent;re::generationLot=oldLot;re::recipient=was;re::pending_rewards::state=oldState;
 localRewardChains=oldChains;localRewardChainCursor=oldCursor;Put(pg+0xC7,oldCls);quest::atHub=hub;reset(1);
 printf("ABILITY_DECK_ROUTES_PASS|private|enemy|object|intersection|midrun|held|pending|foreign|exhausted|direct=3\n");
}
} // namespace deck_test
