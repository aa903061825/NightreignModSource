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
// 一个球至少一张没负面: five cards with a downside, two without (one of them once-only), 荷莱·露 for hero 2 only
constexpr U32 CleanA=8640000,CleanB=8972160,CleanFlag=19530081;
Row drawbackRows[]={{0,1,8974002},{0,1,8974003},{0,1,8974006},{0,1,8974012},{0,1,8976210},{0,1,CleanA,100,1,1},{0,1,CleanB,100,1,1,CleanFlag},{0,1,8979030,100,1,2}};
bool mixedCase{};
Row gold[]={{0,1,Marika,100,1,0,19530064},{0,1,8000001},{0,1,8000000,100,1,2},
 {0,1,8010000,0},{0,1,8010100,100,1,0,~0u},{0,1,Dodge,100,1,0,19539904},
 {0,1,8020000,100,1,0,0,~0u,1,77},{0,1,8100000},{0,1,700},{0,1,repeat_choice::bloodRoot}};
Row purple[]={{0,1,Tier,100,1,0,19530050},{0,1,8120000},{0,1,8000001}};
U32 __fastcall Flag(void*,U32 f){return f==19009455u||f==77u||f==19009871u;}
quest_odds::Group* __fastcall Table(quest_odds::Group* g,int pool){
 *g={};g->id=pool;g->param=reinterpret_cast<UP>(gold);
 g->count=U32(std::size(gold))-(bloodCase?0u:1u);
 if(mixedCase){g->param=reinterpret_cast<UP>(drawbackRows);g->count=U32(std::size(drawbackRows));}
 else if(pool==Purple){g->param=reinterpret_cast<UP>(purple);g->count=U32(std::size(purple));}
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
void (*probe)() noexcept{};
UP __fastcall Generate(void* context,int,bool,void*,int){
 if(probe){probe();return 1u;}
 quest_odds::Group g{};Table(&g,Gold);
 const U32 first=route::Select(&g,1,~0u,nullptr);
 if(*static_cast<U32*>(context)==6200000){
  route::Select(&g,1,~0u,reinterpret_cast<void*>(1));
  Table(&g,Purple);route::Select(&g,1,~0u,nullptr);
 }
 return first==0?1u:0u;
}
template<class T>void Put(UP n,T value){*reinterpret_cast<T*>(n)=value;}
#include "AbilityRerollFixtures.inc"
// FB-641571bd: real OpDraw, real file sharing violations, simulated native wallet.
namespace draw_save_test {
int __fastcall Credit(UP pg,int delta) {
 const int next=Read<int>(pg+0xD0)+delta;
 Put(pg+0xD0,next);
 return delta;
}
template<class Require> void Check(Require& require) {
 namespace rs=relic_sys;
 const auto oldRng=rs::rng;
 const auto stats=rs::sealStats;
 const auto ver=rs::fileVersion,lost=rs::customLost;
 const auto cursor=rs::auditCursor;
 const bool due=rs::sealLogDue,hub=quest::atHub.exchange(true),ok=rs::creditOk.exchange(true);
 auto prev=std::move(rs::store);
 auto book=std::move(rs::seal::ledger);
 const UP gdm=imageBase+rs::GdmRva,original=Read<UP>(gdm);
 alignas(16) U8 game[32]{},profile[256]{};
 const UP gm=reinterpret_cast<UP>(game),pg=reinterpret_cast<UP>(profile);
 Put(gdm,gm);Put(gm+8,pg);Put(pg+0xD0,50000);
 fixture::endpoint(rs::CreditRva,reinterpret_cast<UP>(&Credit));
 wchar_t dir[MAX_PATH]{},path[MAX_PATH]{},tmp[MAX_PATH+8]{},bak[MAX_PATH+8]{},lp[700]{};
 const DWORD len=GetTempPathW(MAX_PATH,dir);
 require(len&&len<MAX_PATH&&GetTempFileNameW(dir,L"d76",0,path),"draw_temp");
 swprintf_s(tmp,L"%s.tmp",path);swprintf_s(bak,L"%s.bak",path);
 auto& s=rs::store;
 s=rs::Store{};s.loaded=s.recastSeen=true;s.unlocked=5;rs::rng.s=1234567;
 wcscpy_s(s.path,path);
 relic_api::Req q{};q.size=sizeof q;q.op=relic_api::OpDraw;q.a=1;q.b=-1;
 require(rs::RequestImpl(&q)==relic_api::Ok&&s.drawN==1&&rs::Murk()==49100,"draw_initial");
 const auto prior=s;
 q.a=10;q.b=2;
 auto denied=[&](const wchar_t* name,DWORD creation,const char* step) {
  HANDLE lock=CreateFileW(name,GENERIC_READ,FILE_SHARE_READ,nullptr,creation,FILE_ATTRIBUTE_NORMAL,nullptr);
  require(lock!=INVALID_HANDLE_VALUE,"draw_lock");
  const int status=rs::RequestImpl(&q);
  CloseHandle(lock);
  const bool intact=rs::Murk()==49100&&status!=relic_api::Ok&&s.relics.size()==1&&s.seal==prior.seal&&
   s.nextUid==prior.nextUid&&s.nextGot==prior.nextGot&&s.seq==prior.seq&&s.dirty==prior.dirty&&
   s.drawN==1&&s.drawSeq==prior.drawSeq&&!memcmp(s.draw,prior.draw,sizeof s.draw)&&s.misses==prior.misses&&
   s.hist.size()==1&&s.hist.front().uid==prior.hist.front().uid;
  printf("RELIC_DRAW_SAVE_%s|step=%s|status=%d|balance=%d|inventory=%zu|history=%zu\n",
    intact?"PASS":"FAIL",step,status,rs::Murk(),s.relics.size(),s.hist.size());
  return intact;
 };
 const bool deniedReplace=denied(path,OPEN_EXISTING,"replace");
 s=rs::Store{};wcscpy_s(s.path,path);rs::Load();
 printf("RELIC_DRAW_RELOAD|balance=%d|inventory=%zu|history=%zu\n",rs::Murk(),s.relics.size(),s.hist.size());
 const bool loaded=s.loaded&&s.relics.size()==1&&s.relics.front().uid==prior.relics.front().uid;
 s=prior;
 const bool deniedOpen=denied(tmp,OPEN_ALWAYS,"open");
 const bool retry=rs::RequestImpl(&q)==relic_api::Ok&&s.drawN==10&&s.relics.size()==11&&rs::Murk()==35600;
 s=rs::Store{};wcscpy_s(s.path,path);rs::Load();
 const bool saved=s.loaded&&s.relics.size()==11&&s.hist.size()==11&&s.seal.size()==11;
 const bool pass=deniedReplace&&loaded&&deniedOpen&&retry&&saved;
 printf("RELIC_DRAW_TRANSACTION_%s|kept=%d|retry=%d|saved=%d\n",pass?"PASS":"FAIL",loaded,retry,saved);
 if(rs::seal::LedgerPath(lp,path,false))DeleteFileW(lp);
 DeleteFileW(tmp);DeleteFileW(bak);DeleteFileW(path);
 rs::store=std::move(prev);rs::seal::ledger=std::move(book);rs::rng=oldRng;
 rs::sealStats=stats;rs::fileVersion=ver;rs::customLost=lost;rs::auditCursor=cursor;rs::sealLogDue=due;
 quest::atHub=hub;rs::creditOk=ok;Put(gdm,original);
 if(!pass){fflush(stdout);ExitProcess(218);}
}
}

#include "StyleLeanFixtures.inc"
template<class Require>void Run(Require& require,UP d,UP p){
 using namespace fixture;
 namespace re=reward_eligibility;
 const auto oldPlayer=player;const auto oldManager=itemManager;const auto oldData=data;const auto oldRecords=menu_fixture::records;
 const UP oldSix=sixPlayerNrscBase,oldFlags=Read<UP>(imageBase+quest_odds::FlagManRva);
 const auto saved=re::pending_rewards::state;const auto reader=re::originalFlag;const auto oldRecipient=re::recipient;
 const auto oldLot=re::generationLot;const int oldAbi=quest_odds::abi.exchange(1);
 const auto previous=route::generated;const auto oldDirect=route::grant;
 reset(1);itemManager={};sixPlayerNrscBase=0;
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
  {const U32 lot=re::generationLot;for(U32 k=0;k<3;++k){re::generationLot=ab10_policy::MimicLot+k;for(U32 once:{flag,19530087u,19531500u})require(!RewardEligibilityFlagHook(nullptr,once),"mimic_once_only");
    ownedTierEffects={8000000u,8974000u};require(RewardEligibilityFlagHook(nullptr,ab10_policy::RowFlagFirst)&&!RewardEligibilityFlagHook(nullptr,ab10_policy::RowFlagFirst+1u)&&RewardEligibilityFlagHook(nullptr,19531015u),"mimic_held_only");ownedTierEffects.clear();}
   re::generationLot=ab10_policy::MimicLot+3u;require(RewardEligibilityFlagHook(nullptr,flag),"mimic_other_lot");re::generationLot=lot;}
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"hp_skill_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"hp_skill_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  printf("HP_SKILL_ONCE_PASS|flag=19530086|item=8972260|enemy|object|skip_current|other_player|hero|released|held|second\n");
 }
 {
  constexpr U32 card=8972270u,flag=19530087u;
  Row hpRow{0,1,card,100,1,0,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"hawk_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hawk_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,1,nullptr),"hawk_current_group_excluded");
  Put(d+0xC7,U8(4));
  require(route::Allowed(row,4,nullptr),"hawk_menu_unrestricted");
  Put(d+0xC7,U8(1));
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"hawk_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hawk_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"hawk_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"hawk_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"hawk_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  printf("HAWK_ONCE_PASS|flag=19530087|item=8972270|enemy|object|skip_current|other_player|hero|released|held|second\n");
 }
 {
  constexpr U32 card=8975300u,flag=19531500u;
  Row hpRow{0,1,card,100,1,0,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"morgott_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"morgott_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,1,nullptr),"morgott_current_group_excluded");
  Put(d+0xC7,U8(4));
  require(route::Allowed(row,4,nullptr),"morgott_menu_unrestricted");
  Put(d+0xC7,U8(1));
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"morgott_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"morgott_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"morgott_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"morgott_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"morgott_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  printf("MORGOTT_ONCE_PASS|flag=19531500|item=8975300|enemy|object|skip_current|other_player|hero|released|held|second\n");
 }
 for(U32 j:{0u}){
  const U32 card=8974102u+j,flag=19531102u+j;
  const U8 hero=re::heroAClass[j],wrong=hero==4?1:4;
  Put(d+0xC7,hero);
  Row hpRow{0,1,card,100,1,hero,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"hero_a_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hero_a_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,hero,nullptr),"hero_a_current_group_excluded");
  Put(d+0xC7,wrong);
  require(!route::Allowed(row,wrong,nullptr),"hero_a_menu_hero_gate");
  Put(d+0xC7,hero);
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"hero_a_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"hero_a_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"hero_a_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,hero,nullptr),"hero_a_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"hero_a_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  Put(d+0xC7,U8(1));
  printf("HERO_A_ONCE_PASS|%u|%u|%u\n",card,flag,unsigned(hero));
 }
 const auto roomWas=sinner_invasion::coop::party;sinner_invasion::coop::party={};sinner_invasion::coop::party.count=2;   // 大狗嚼嚼嚼 (7) is offered to nobody, in a party neither
 for(U32 ix:{0u,2u,6u}){
  const U32 card=8975100u+ix,flag=19531300u+ix;
  const U8 hero=re::heroPlayerClass[ix],other=hero==4?3:4;
  Put(d+0xC7,hero);
  Row hpRow{0,1,card,100,1,hero,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"player_hero_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"player_hero_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,hero,nullptr),"player_hero_current_group_excluded");
  Put(d+0xC7,other);
  require(!route::Allowed(row,other,nullptr),"player_hero_menu_hero_gate");
  Put(d+0xC7,hero);
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"player_hero_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"player_hero_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"player_hero_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,hero,nullptr),"player_hero_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"player_hero_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  printf("PLAYER_HERO_ONCE_PASS|flag=%u|item=%u|hero=%u|enemy|object|skip_current|foreign|held|late\n",flag,card,hero);
  Put(d+0xC7,U8(1));
 }
 {const U8 hero=re::heroPlayerClass[7];Put(d+0xC7,hero);Row chew{0,1,8975107,100,1,hero,19531307};
  require(!route::Allowed(reinterpret_cast<UP>(&chew),hero,nullptr),"beast_chew_card_never_offered");Put(d+0xC7,U8(1));}
 sinner_invasion::coop::party=roomWas;
 {
  constexpr U32 card=8975700u,flag=19531800u;
  namespace ds=draw_sword;
  static_assert(re::FindRule(flag)->item==card&&re::FindRule(flag)->ownedEffect==card&&re::FindRule(flag)->originalFlag==0);
  require(!async_log::Observation("DRAW_SWORD_ROLL|")&&!async_log::Observation("DRAW_SWORD_HIT|"),"draw_log_visible");
  for(U32 share:{39u,40u,41u})for(U32 count:{29u,30u}){
   ds::Transition(true);ds::Transition(false);
   U32 run=0;ds::Snapshot(&run);
   for(U32 i=0;i<count;++i)ds::Record({run,share,true});
   ds::Record({run,(100-share)*count,false});
   require(RewardEligibilityFlagHook(nullptr,flag)==U32(count>=30&&share>=40),"draw_threshold");
  }
  const UP previousPlayer=re::recipient;
  re::recipient=0;require(!RewardEligibilityFlagHook(nullptr,flag),"draw_unknown");
  re::recipient=previousPlayer;
  Row hpRow{0,1,card,100,1,0,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"draw_sword_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"draw_sword_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,1,nullptr),"draw_sword_current_group_excluded");
  Put(d+0xC7,U8(4));
  require(route::Allowed(row,4,nullptr),"draw_sword_menu_hero_gate");
  Put(d+0xC7,U8(1));
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"draw_sword_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"draw_sword_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"draw_sword_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"draw_sword_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"draw_sword_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  U32 oldRun=0;ds::Snapshot(&oldRun);
  ds::Transition(true);ds::Record({oldRun,1000,true});ds::Transition(false);
  require(!ds::Snapshot().total&&!ds::Snapshot().hits&&!RewardEligibilityFlagHook(nullptr,flag),"draw_new_run");
  printf("DRAW_SWORD_ONCE_PASS|flag=19531800|item=8975700|enemy|object|skip_current|other_player|hero|released|held|second\n");
 }
 for(U32 j=1;j<15;++j){if(j==13)continue;
  const U32 card=8974000u+j,flag=19531000u+j;
  require(re::FindRule(flag)&&re::FindRule(flag)->item==card,"general_find");
  Row hpRow{0,1,card,100,1,0,flag};
  const UP row=reinterpret_cast<UP>(&hpRow);
  require(route::Unique(flag)==card&&route::IsUnique(card)&&!route::Cap(card),"general_once_classification");
  group(18,0xABC0,1,6200000);
  Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"general_enemy_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(card)&&route::Allowed(row,1,nullptr),"general_current_group_excluded");
  Put(d+0xC7,U8(4));
  require(route::Allowed(row,4,nullptr),"general_menu_hero_gate");
  Put(d+0xC7,U8(1));
  group(18,0xABC0,2,6200000);Put(n[2]+0x28,route::Bits|card);
  re::pending_rewards::Collect(p);
  require(!re::pending_rewards::Holds(card)&&RewardEligibilityFlagHook(nullptr,flag),"general_enemy_foreign");
  group(19,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|card);
  Put(n[2]+0xC8,U8(3));Put(n[2]+0xB4,0x5Au);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(card)&&!RewardEligibilityFlagHook(nullptr,flag),"general_object_pending");
  Put(manager+0x48,UP(0));re::pending_rewards::Collect(p);
  require(RewardEligibilityFlagHook(nullptr,flag),"general_resolved_release");
  ownedTierEffects={card};
  require(!route::Allowed(row,1,nullptr),"general_menu_held");
  const auto prevSecond=route::seconds.load();
  const auto prevCalls=passiveCalls;
  require(!PassiveChoiceHook(player.data(),card,false,reinterpret_cast<void*>(n[2]+0x28))&&
          route::seconds.load()==prevSecond+1&&passiveCalls==prevCalls,"general_late_second_logged_and_stopped");
  ownedTierEffects.clear();
  constexpr U32 gargoyle=re::jumpFlag+re::gargoyleCard-re::jumpCard;static_assert(re::FindRule(gargoyle)->item==re::gargoyleCard);require(route::Drawback(re::gargoyleCard)&&!route::Drawback(re::jumpCard),"gargoyle_downside");
  for(const U32 other:{8974002u,8410000u}){ownedTierEffects={other};require(!RewardEligibilityFlagHook(nullptr,gargoyle),"dodge_card_closes_gargoyle");}
  ownedTierEffects={8974003u};require(RewardEligibilityFlagHook(nullptr,gargoyle)==1u,"gargoyle_else_open");
  ownedTierEffects.clear();
 }
 require(re::FindRule(19531000u)->item==8974000&&re::FindRule(19531015u)->item==8974000,"general_blue_flags");
 require(RewardEligibilityFlagHook(nullptr,19531000u)&&!RewardEligibilityFlagHook(nullptr,19531015u),"blue_not_yet_mimic");
 ownedTierEffects={8974000u};
 require(RewardEligibilityFlagHook(nullptr,19531000u)&&RewardEligibilityFlagHook(nullptr,19531015u)&&!route::IsUnique(8974000u),"blue_repeat");
 ownedTierEffects.clear();
 namespace gate=re::card_ready;
 const U32 savedMask=gate::mask.exchange(0);
 require(!RewardEligibilityFlagHook(nullptr,19531000u)&&!RewardEligibilityFlagHook(nullptr,19531002u)&&
         !RewardEligibilityFlagHook(nullptr,19531004u)&&!RewardEligibilityFlagHook(nullptr,19531102u),"gate_off");
 gate::mask.store(gate::Mana);
 require(RewardEligibilityFlagHook(nullptr,19531004u)&&!RewardEligibilityFlagHook(nullptr,19531002u),"separate_groups");
 gate::mask.store(savedMask);
 {
  constexpr U32 alexander=19531003u,saint=19531014u;
  static_assert(re::FindRule(alexander)->item==8974003u&&re::FindRule(saint)->item==8974014u);
  const auto offers=[&](std::vector<U32> owned,bool valid=true){
   const auto has=[&](U32 id){return std::find(owned.begin(),owned.end(),id)!=owned.end();};
   const auto native=[](U32){return true;};
   return U32(re::Evaluate(alexander,valid,has,native))|U32(re::Evaluate(saint,valid,has,native))<<1;
  };
  require(offers({})==3u&&offers({8974003u})==0u&&offers({8974014u})==0u&&offers({8974012u})==3u&&offers({8974003u},false)==3u,"alexander_or_saint");
  ownedTierEffects={8974003u};
  require(!RewardEligibilityFlagHook(nullptr,saint),"alexander_closes_saint");
  ownedTierEffects={8974014u};
  require(!RewardEligibilityFlagHook(nullptr,alexander),"saint_closes_alexander");
  ownedTierEffects.clear();
  require(RewardEligibilityFlagHook(nullptr,alexander)&&RewardEligibilityFlagHook(nullptr,saint),"both_open_again");
 }
 {
  namespace tf=tarnished_fate;
  constexpr U32 basicsFlag=19530063u,wolfFlag=19531006u;
  static_assert(re::FindRule(tf::Flag)->item==tf::Card&&re::FindRule(basicsFlag)->item==tf::Basics&&re::FindRule(wolfFlag)->item==tf::Wolf);
  const auto offers=[&](std::vector<U32> owned){
   const auto has=[&](U32 id){return std::find(owned.begin(),owned.end(),id)!=owned.end();};
   const auto native=[](U32){return true;};
   return U32(re::Evaluate(tf::Flag,true,has,native))|U32(re::Evaluate(basicsFlag,true,has,native))<<1|U32(re::Evaluate(wolfFlag,true,has,native))<<2;
  };
  require(offers({})==6u,"tarnished_never_offered");
  require(offers({tf::Basics})==4u,"basics_leaves_wolf");
  require(offers({tf::Wolf})==2u,"wolf_leaves_basics");
  require(offers({tf::Basics,tf::Wolf})==0u&&offers({tf::Basics,tf::Wolf,tf::Card})==0u,"both_owned_no_fate");
  require(!re::Evaluate(tf::Flag,false,[](U32){return false;},[](U32){return true;}),"tarnished_unknown_recipient");
  require(route::Unique(tf::Flag)==tf::Card&&route::IsUnique(tf::Card)&&!route::Cap(tf::Card),"tarnished_once");
  Row fateRow{0,1,tf::Card,100,1,0,tf::Flag};
  const UP row=reinterpret_cast<UP>(&fateRow);
  group(18,0xABC0,1,6200000);Put(n[2]+0x28,route::Bits|tf::Card);
  re::pending_rewards::Collect(p);
  require(re::pending_rewards::Holds(tf::Card)&&!RewardEligibilityFlagHook(nullptr,tf::Flag),"tarnished_pending");
  re::pending_rewards::Collect(p,n,3);
  require(!re::pending_rewards::Holds(tf::Card)&&!RewardEligibilityFlagHook(nullptr,tf::Flag),"tarnished_flag_closed");
  const auto late=[&](U32 card){const auto calls=passiveCalls;PassiveChoiceHook(player.data(),int(card),false,reinterpret_cast<void*>(n[2]+0x28));return passiveCalls==calls;};
  ownedTierEffects={tf::Card};
  require(!route::Allowed(row,1,nullptr)&&late(tf::Card),"tarnished_late_second");
  ownedTierEffects={tf::Card,tf::Basics};
  require(late(tf::Basics),"basics_not_doubled_under_fate");
  ownedTierEffects.clear();
  // the card comes after the second pick, once
  std::vector<U32> given;int answer=1;
  const auto give=[&](U32 id) noexcept {given.push_back(id);if(answer==1)ownedTierEffects.push_back(id);return answer;};
  const auto run=[&](std::uint64_t from,std::uint64_t to,bool alive=true){for(auto t=from;t<=to;t+=100)tf::Step(p,t,alive,give);};
  const auto pick=[&](U32 id){alignas(8) U8 record[0x50]{};*reinterpret_cast<U32*>(record)=route::Bits|id;*reinterpret_cast<std::uint16_t*>(record+0x48)=1;
   PassiveChoiceHook(player.data(),int(id),false,record);ownedTierEffects.push_back(id);};
  const auto again=[&](std::vector<U32> owned){ownedTierEffects=std::move(owned);given.clear();tf::state={};tf::taken=false;answer=1;};
  using Ids=std::vector<U32>;
  const auto both=[&]{again({});pick(tf::Basics);pick(tf::Wolf);};
  again({});run(1000,9000);require(given.empty(),"fate_none_gives_none");
  again({});pick(tf::Basics);run(1000,9000);require(given.empty(),"fate_basics_alone");
  pick(tf::Wolf);run(9100,9800);require(given.empty(),"fate_after_the_second_notice");
  run(9900,30000);require(given==Ids{tf::Card}&&tf::state.done,"fate_pair_gives_once");
  again({});pick(tf::Wolf);run(1000,9000);require(given.empty(),"fate_wolf_alone");
  pick(tf::Basics);run(9100,30000);require(given==Ids{tf::Card},"fate_other_order");
  both();run(1000,5000,false);require(given.empty(),"fate_waits_while_dead");run(5100,9000);require(given==Ids{tf::Card},"fate_after_death");
  again({tf::Basics,tf::Wolf});run(1000,3900);require(given.empty(),"fate_unpicked_waits");
  ownedTierEffects.push_back(tf::Card);run(4000,9000);require(given.empty()&&tf::state.done,"fate_rejoin_gives_none");
  again({tf::Basics,tf::Wolf});run(1000,9000);require(given==Ids{tf::Card},"fate_f6_pair");
  ownedTierEffects={tf::Basics,tf::Wolf};run(9100,20000);require(given.size()==1u,"fate_never_replayed");
  both();answer=-1;run(1000,20000);require(given==Ids{tf::Card},"fate_fault_not_replayed");
  both();answer=0;{const auto calls=passiveCalls;run(1000,20000);require(given.size()==5u&&passiveCalls==calls+1,"fate_retry_then_direct");}
  both();answer=-2;{const auto calls=passiveCalls;run(1000,20000);require(given.size()==1u&&passiveCalls==calls+1,"fate_no_route_direct");}
  both();ownedTierEffects={tf::Wolf};run(1000,20000);require(given.empty(),"fate_pair_broken_gives_none");
  {
   auto& eng=relic_sys::eng::run;auto& picks=relic_sys::eng::orbPicks;const bool live=eng.live;const U32 before=picks.exchange(0);eng.live=true;
   both();const U32 orb=picks.load();answer=-2;run(1000,20000);
   require(orb==2u&&picks.load()==2u&&given.size()==1u&&!tf::giving,"fate_is_no_orb");
   eng.live=live;picks=before;
  }
  again({});printf("TARNISHED_FATE_GIVE_PASS|no_orb|either_order|alone_none|dead|rejoin|f6|fault|retry|direct|broken\n");
  printf("TARNISHED_FATE_ONCE_PASS|flag=%u|item=%u|never_offered|one|both|pending|late\n",tf::Flag,tf::Card);
 }
 printf("GENERAL_ONCE_PASS|held|pending|object|hero|late|mimic|14\n");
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
 //  能工巧匠: once only, the same three states, and taking it is never stored as a game flag
 require(route::Unique(re::craftsmanFlag)==re::craftsmanCard&&route::IsUnique(re::craftsmanCard),"craftsman_unique");
 require(RewardEligibilityFlagHook(nullptr,re::craftsmanFlag),"craftsman_offered_unheld");
 Put(n[2]+0x28,route::Bits|re::craftsmanCard);Put(manager+0x58,n[2]);re::pending_rewards::Collect(p);
 require(!RewardEligibilityFlagHook(nullptr,re::craftsmanFlag),"craftsman_once_pending");
 Put(manager+0x58,UP(0));re::pending_rewards::Collect(p);require(RewardEligibilityFlagHook(nullptr,re::craftsmanFlag),"craftsman_pending_released");
 ownedTierEffects={re::craftsmanCard};require(!RewardEligibilityFlagHook(nullptr,re::craftsmanFlag),"craftsman_once_held");
 ownedTierEffects.clear();printf("CRAFTSMAN_ONCE_PASS|unheld|pending|released|held\n");
 require(route::Unique(re::goughFlag)==re::goughCard&&route::IsUnique(re::goughCard)&&route::Drawback(re::goughCard)&&!route::Drawback(re::goughCard+1),"gough_unique");
 require(RewardEligibilityFlagHook(nullptr,re::goughFlag),"gough_offered_unheld");
 Put(n[2]+0x28,route::Bits|re::goughCard);Put(manager+0x58,n[2]);re::pending_rewards::Collect(p);
 require(!RewardEligibilityFlagHook(nullptr,re::goughFlag),"gough_once_pending");
 Put(manager+0x58,UP(0));re::pending_rewards::Collect(p);require(RewardEligibilityFlagHook(nullptr,re::goughFlag),"gough_pending_released");
 ownedTierEffects={re::goughCard};require(!RewardEligibilityFlagHook(nullptr,re::goughFlag),"gough_once_held");
 ownedTierEffects.clear();printf("GOUGH_ONCE_PASS|unheld|pending|released|held\n");
 //  【追踪者】技艺后的追击视为蓄力攻击: once only, 追踪者 only, and only with one of the two attacks
 require(route::Unique(re::clawFlag)==re::clawCard&&route::IsUnique(re::clawCard)&&!route::IsUnique(re::clawCard+1)&&!route::Drawback(re::clawCard),"claw_unique");
 require(!RewardEligibilityFlagHook(nullptr,re::clawFlag),"claw_needs_an_attack");
 for(const U32 attack:{7020000u,1267001u}){
  ownedTierEffects={attack};
  for(U8 h=0;h<=11;++h){Put(d+0xC7,h);require(RewardEligibilityFlagHook(nullptr,re::clawFlag)==U32(h==1),"claw_wylder_only");}
  Put(d+0xC7,U8(1));
  Put(n[2]+0x28,route::Bits|re::clawCard);Put(manager+0x58,n[2]);re::pending_rewards::Collect(p);
  require(!RewardEligibilityFlagHook(nullptr,re::clawFlag),"claw_once_pending");
  Put(manager+0x58,UP(0));re::pending_rewards::Collect(p);require(RewardEligibilityFlagHook(nullptr,re::clawFlag)==1u,"claw_pending_released");
  ownedTierEffects={attack,re::clawCard};require(!RewardEligibilityFlagHook(nullptr,re::clawFlag),"claw_once_held");
 }
 ownedTierEffects.clear();printf("CLAW_CHARGE_ONCE_PASS|needs|hero|pending|released|held\n");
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
  // opened by this player = its own, even without the owner-1 record to measure against. Held cards go, the rest stays.
  before=menu_fixture::records;ownedTierEffects.clear();route::BeforeMenu(manager,n[1]);
  require(before==menu_fixture::records,"opened_fold_nothing_held_not_written");
  ownedTierEffects={Marika,Dodge};route::BeforeMenu(manager,n[1]);
  require(route::Goods(n[0])==8100000&&route::Goods(n[1])==8000001&&route::Goods(n[2])==Tier,"opened_fold_held_card_replaced");
  re::pending_rewards::Collect(p);require(!re::pending_rewards::Holds(8100000),"opened_fold_still_not_pending_proof");
  {alignas(16) U8 pend[0x100]{};const UP q=reinterpret_cast<UP>(pend);ownedTierEffects={Dodge};
   group(18,0x9000+100*role,object_choice_split::Fold(role),~0u);
   Put(q+0x28,route::Bits|Marika);Put(q+0x78,2u);Put(q+0x80,src+100*role);Put(n[0],q);route::BeforeMenu(manager,n[1]);
   require(route::Goods(n[0])==8100000&&route::Goods(q)==Marika,"opened_fold_pending_elsewhere_replaced");}
  ownedTierEffects={Marika,Dodge};
  group(18,0x9000+100*role,object_choice_split::Fold(role)%3+1,~0u);before=menu_fixture::records;route::BeforeMenu(manager,n[1]);
  require(before==menu_fixture::records,"other_owner_not_written");
  group(19,0x9000+100*role,object_choice_split::Fold(role),~0u);for(auto ptr:n)Put(ptr+0xC8,U8(4));
  before=menu_fixture::records;route::BeforeMenu(manager,n[1]);require(before==menu_fixture::records,"unresolved_object_not_written");
  group(18,0x9000+100*role,object_choice_split::Fold(role),~0u);
  alignas(16) U8 anchor[0x100]{};const UP a=reinterpret_cast<UP>(anchor);
  Put(a+0x78,18u);Put(a+0x7C,0x48000010u-3*(role-1));Put(a+0xCA,std::uint16_t(0x40C0));Put(a+0x80,UP(0x9064));Put(a+0xD8,~0u);Put(n[0],a);
  re::pending_rewards::Collect(p);require(re::pending_rewards::Holds(Marika),"fold_exact_anchor");
  if(role==4){
   Put(n[0]+0x80,UP(0x9000+200));re::pending_rewards::Collect(p);
   require(!re::pending_rewards::Holds(Marika),"fold_other_recipient_ignored");
  }
  Put(n[0],UP(0));
 }
 {
  reset(1);sixPlayerNrscBase=0;mixedCase=true;ownedTierEffects.clear();Put(d+0xC7,U8(1));
  require(route::Drawback(8974002)&&route::Drawback(9778630)&&!route::Drawback(8979030)&&!route::Drawback(CleanA)&&!route::Drawback(0),"drawback_list");
  auto offer=[&](U32 a,U32 b,U32 c,U32 serial){
   group(18,0xABC0,1,6200000);const U32 ids[]={a,b,c};
   for(U32 k=0;k<3;++k){Put(n[k]+0x28,route::Bits|ids[k]);Put(n[k]+0x7C,serial+k);}
  };
  auto clean=[&]{U32 c=0;for(auto a:n)c+=!route::Drawback(route::Goods(a));return c;};
  U32 where[3]{},which[2]{};
  for(U32 k=0;k<600;++k){
   offer(8974002,8974003,8976210,0x48000010u+3*k);before=menu_fixture::records;collect(18);
   U32 changed=0;
   for(U32 j=0;j<3;++j)if(memcmp(before[j].data(),menu_fixture::records[j].data(),sizeof before[j])){
    ++changed;++where[j];const U32 to=route::Goods(n[j]);require(to==CleanA||to==CleanB,"drawback_replaced_by_clean");++which[to==CleanB];
   }
   require(changed==1&&clean()==1,"drawback_only_one_changed");
   before=menu_fixture::records;collect(18);require(before==menu_fixture::records,"drawback_open_idempotent");
  }
  require(where[0]>120&&where[1]>120&&where[2]>120&&which[0]>180&&which[1]>180,"drawback_slot_and_card_spread");
  offer(8974002,CleanA,8976210,0x48000010u);before=menu_fixture::records;collect(18);
  require(before==menu_fixture::records,"drawback_two_of_three_untouched");
  offer(8974002,8979030,8976210,0x48000010u);Put(d+0xC7,U8(2));before=menu_fixture::records;collect(18);
  require(before==menu_fixture::records,"drawback_hoarah_counts_clean");Put(d+0xC7,U8(1));
  // A held card without a downside is replaced first; the result still keeps one clean card.
  for(U32 k=0;k<200;++k){
   ownedTierEffects={CleanB};offer(8974002,CleanB,8974003,0x48000010u+3*k);collect(18);
   require(route::Goods(n[1])!=CleanB&&clean()>=1,"drawback_after_held_replacement");
  }
  // Nothing without a downside left for this hero: the orb stays as drawn.
  Put(d+0xC7,U8(4));offer(8974002,8974003,8976210,0x48000010u);before=menu_fixture::records;collect(18);
  require(before==menu_fixture::records,"drawback_no_candidate_untouched");Put(d+0xC7,U8(1));ownedTierEffects.clear();
  // 刷新: the same rule on the re-rolled three.
  U32 rolled=0,fixedUp=0;
  re::pending_rewards::Collect(p,n,3);
  for(U32 salt=1;salt<=600;++salt){
   offer(CleanA,8974002,8974003,0x48000010u);
   route::Group g{};require(route::ReadGroup(manager,n[0],g),"drawback_roll_group");
   route::Slot s[3]{};route::Plan plan{};
   for(U32 i=0;i<3;++i)route::Options(g,i,nullptr,1,s[i],true,salt*0x9E3779B9u);
   route::Match(s,3,0,{},plan);
   auto good=[&]{U32 c=0;for(U32 i=0;i<3;++i)c+=!route::Drawback(plan.items[i]?plan.items[i]:s[i].old);return c;};
   const U32 was=good();const auto prior=plan;route::KeepOneClean(g,nullptr,1,s,plan,true,salt*0x9E3779B9u);
   require(good()>=1&&(was==0||!memcmp(&prior,&plan,sizeof plan)),"drawback_reroll_keeps_one");
   require(plan.items[0]!=plan.items[1]&&plan.items[1]!=plan.items[2]&&plan.items[0]!=plan.items[2],"drawback_reroll_distinct");
   ++rolled;fixedUp+=was==0;
  }
  require(fixedUp>0&&fixedUp<rolled,"drawback_reroll_both_cases");
  mixedCase=false;
  printf("ORB_ONE_CLEAN_PASS|cards=19|slots=%u/%u/%u|clean=%u/%u|reroll=%u|fixed=%u\n",where[0],where[1],where[2],which[0],which[1],rolled,fixedUp);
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
 reroll_test::Check(require,group,n,d,p,src);
 draw_save_test::Check(require);
 style_test::Check(require,group,n,d,p,src);
 re::originalFlag=reader;re::recipient=oldRecipient;re::generationLot=oldLot;re::pending_rewards::state=saved;
 route::generated=previous;route::grant=oldDirect;
 quest_odds::abi=oldAbi;Put(imageBase+quest_odds::FlagManRva,oldFlags);
 sixPlayerNrscBase=oldSix;player=oldPlayer;itemManager=oldManager;data=oldData;menu_fixture::records=oldRecords;
 endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));reset(1);
 printf("ONCE_REWARD_PASS|old_enemy_miss|transmutation|selector_origin|dodge|held_and_cap|distinct_three|private_enemy_object|slots_1_to_6|second|NOT_GAMEPLAY\n");
}
} // namespace once_fixture
