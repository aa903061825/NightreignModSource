#define LIFECYCLE_TESTS
#include "Lifecycle.cpp"
#include <cassert>
#include <array>
static int calls=0;static bool nested=false;static int expectedId=0;static bool statusGateResult=true;static bool applyResult=true;
static unsigned fateCalls=0;static void* fateActor=nullptr;static int fateEffect=0;
static std::uint32_t __cdecl MockFate(std::uintptr_t base,void* actor,std::uint32_t effect){assert(base==imageBase);++fateCalls;fateActor=actor;fateEffect=static_cast<int>(effect);return 1;}
static unsigned stockCalls=0;static void* stockActor=nullptr;static unsigned stockEffect=0;
static std::uint32_t __cdecl MockStock(std::uintptr_t base,void* actor,std::uint32_t effect){assert(base==imageBase);assert(context.actor==ActorKind::Unknown&&context.incoming==0);++stockCalls;stockActor=actor;stockEffect=effect;return 1;}
static void* expectedActor=nullptr;
static std::array<unsigned char,128> player{};
static bool MockApply(void* actor,int id,void* src,void* a4,void* aux,bool b6,bool b7,bool b8,bool b9,bool b10,int i11){
 assert(actor==expectedActor && id==expectedId);
 assert(src==(void*)0x1234 && a4==(void*)0x5678 && aux==(void*)0x9abc);
 assert(b6 && !b7 && b8 && !b9 && b10 && i11==-12345);
 assert(context.incoming==id);++calls;
 if(nested){nested=false;auto savedActor=expectedActor;int savedId=expectedId;
  expectedActor=player.data();expectedId=kMappings[0].source;
  HookApply(expectedActor,expectedId,src,a4,aux,b6,b7,b8,b9,b10,i11);
  assert(context.actor==ActorKind::Enemy && context.incoming==savedId);
  expectedActor=savedActor;expectedId=savedId;}
 return applyResult;
}
static bool MockAux(void* a,void* b,void* c){assert(a==(void*)1 && b && c==(void*)3);++calls;return true;}
static bool MockStatusGate(void*,int){++calls;return statusGateResult;}
template<class T>static void Put(void* p,size_t off,T v){memcpy(static_cast<unsigned char*>(p)+off,&v,sizeof(v));}
#include "SettlementTests.inc"
#include "WylderEnchantTests.inc"
#include "CoopSyncTests.inc"
#include "BreakWindowTests.inc"
static bool TestRelicBubble(){
 std::array<unsigned char,512> owner{};
 std::array<unsigned char,64> manager{};
 std::array<unsigned char,128> node{};
 BindManager(owner,manager);
 Put(manager.data(),8,static_cast<void*>(node.data()));
 auto oldApply=originalApply;
 auto oldPacket=originalPacketAdd;
 originalApply=[](void*,int,void*,void*,void*,bool,bool,bool,bool,bool,int){return true;};
 originalPacketAdd=[](void*,int,unsigned,float)->std::uintptr_t{return 1;};
 unsigned tested=0,failed=0;
 for(auto vt:{kPlayerVtableRva,kEnemyVtableRva}){
  Put(owner.data(),0,imageBase+vt);
  for(int layer:{0,89795416,89795417,89795418,503500,708690})
  for(unsigned flags:{0u,1u,0x80000000u})
  for(int id:{503500,708690,503501,708691,708695,14405,89795416}){
   Put(node.data(),8,layer);
   Put(node.data(),0x68,flags);
   const bool blocked=vt==kPlayerVtableRva && layer>=89795416 && layer<=89795418 &&
                      !(flags&0x80000000u) && (id==503500 || id==708690);
   const bool local=HookApply(owner.data(),id,nullptr,nullptr,nullptr,false,false,false,false,false,0);
   const bool peer=HookPacketAdd(owner.data(),id,42,1.f)!=0;
   tested+=2;
   failed+=(local==blocked)+(peer==blocked);
  }
 }
 originalApply=oldApply;
 originalPacketAdd=oldPacket;
 printf("RELIC_BUBBLE tested=%u failed=%u\n",tested,failed);
 return !failed;
}
int main(){
 imageBase=0x140000000;
 if(!TestRelicBubble())return 31;
 imageBase=0x140000000;thisModule=GetModuleHandleW(nullptr);
 std::array<unsigned char,128> enemy{},unknown{},invader{};
 Put(player.data(),0,imageBase+kPlayerVtableRva);Put(enemy.data(),0,imageBase+kEnemyVtableRva);
 Put(invader.data(),0,imageBase+kPlayerVtableRva);Put(invader.data(),0x74,static_cast<unsigned char>(6));
 assert(Actor(invader.data())==ActorKind::Enemy);
 assert(Actor(nullptr)==ActorKind::Unknown&&Actor(reinterpret_cast<void*>(1))==ActorKind::Unknown);
 // Check the original team's full byte domain: only hostile NPC team 6 changes
 // the PlayerIns ailment route; there is no write to the actor or its vtable.
 for(unsigned team=0;team<256;++team){Put(player.data(),0x74,static_cast<unsigned char>(team));assert(Actor(player.data())==(team==6?ActorKind::Enemy:ActorKind::Player));assert(Read<uintptr_t>(player.data())==imageBase+kPlayerVtableRva);}
 Put(player.data(),0x74,static_cast<unsigned char>(1));
 assert(Actor(player.data())==ActorKind::Player && Actor(enemy.data())==ActorKind::Enemy && Actor(unknown.data())==ActorKind::Unknown);
 originalApply=MockApply;originalAux=MockAux;originalStatusGate=MockStatusGate;
 TestWylderEnchant();
 for(auto m:kMappings){assert(EnemyCopy(m.source)==m.enemy);assert(EnemyCopy(m.enemy)==m.enemy);}
 for(void* actor:{static_cast<void*>(player.data()),static_cast<void*>(enemy.data()),static_cast<void*>(unknown.data()),static_cast<void*>(invader.data())}){
  for(auto m:{kMappings[0],kMappings[std::size(kMappings)-1]}){
   expectedActor=actor;expectedId=Actor(actor)==ActorKind::Enemy?m.enemy:m.source;
   assert(HookApply(actor,m.source,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));
   assert(context.actor==ActorKind::Unknown && context.incoming==0);
  }
 }
 for(auto m:kMappings){expectedActor=invader.data();expectedId=m.enemy;assert(HookApply(expectedActor,m.source,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(context.actor==ActorKind::Unknown&&context.incoming==0);}
 expectedActor=enemy.data();expectedId=kMappings[0].enemy;nested=true;
 HookApply(expectedActor,kMappings[0].source,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345);
 assert(context.actor==ActorKind::Unknown);
#ifndef AILMENT_RETAIN_ORIGINAL_GATES
 for(size_t i=0;i<std::size(kMappings);i++)assert(kMappings[i].enemy==kMappings[0].enemy+static_cast<int>(i));
 assert(IncomingState(EnemyCopy(106013))==2 && IncomingState(EnemyCopy(3311))==5 && IncomingState(106013)==0);
 std::array<unsigned char,32> statusManager{};std::array<unsigned char,128> statusNode{};
 Put(statusManager.data(),8,static_cast<void*>(statusNode.data()));Put(statusNode.data(),0x38,static_cast<void*>(nullptr));
 statusGateResult=true;context={ActorKind::Enemy,EnemyCopy(106013)};Put(statusNode.data(),8,9909431);Put(statusNode.data(),0x68,uint32_t(0));
 assert(!HookStatusGate(statusManager.data(),0));assert(HookStatusGate(statusManager.data(),1));
 context={ActorKind::Player,EnemyCopy(106013)};assert(HookStatusGate(statusManager.data(),0));
 context={ActorKind::Enemy,EnemyCopy(3311)};Put(statusNode.data(),8,9909441);assert(!HookStatusGate(statusManager.data(),1));assert(HookStatusGate(statusManager.data(),0));
 Put(statusNode.data(),0x68,uint32_t(1));assert(HookStatusGate(statusManager.data(),1));
 Put(statusManager.data(),8,static_cast<void*>(nullptr));assert(HookStatusGate(statusManager.data(),1));
 statusGateResult=false;assert(!HookStatusGate(statusManager.data(),1));statusGateResult=true;context={};
#endif
 // Execute the actual, call-free NR state-conflict routine in this test
 // process. This reproduces why category 10 plus state 2/5 alone cannot stack.
 auto code=VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(code);
 memcpy(code,fate_enemy_interop::OriginalTeamGetterBytes,sizeof(fate_enemy_interop::OriginalTeamGetterBytes));DWORD teamOld;assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&teamOld));FlushInstructionCache(GetCurrentProcess(),code,sizeof(fate_enemy_interop::OriginalTeamGetterBytes));
 using TeamGetter=unsigned char*(*)(void*,unsigned char*);auto teamGetter=reinterpret_cast<TeamGetter>(code);
 for(unsigned team=0;team<256;++team){unsigned char got=255;Put(player.data(),0x74,static_cast<unsigned char>(team));assert(teamGetter(player.data(),&got)==&got&&got==team);assert(Actor(player.data())==(got==6?ActorKind::Enemy:ActorKind::Player));}
 Put(player.data(),0x74,static_cast<unsigned char>(1));VirtualFree(code,0,MEM_RELEASE);
 code=VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(code);
 memcpy(code,kNativeConflict,sizeof(kNativeConflict));DWORD old;assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old));FlushInstructionCache(GetCurrentProcess(),code,sizeof(kNativeConflict));
 originalConflict=reinterpret_cast<ConflictFn>(code);
 std::array<unsigned char,1024> param{};std::array<unsigned char,136> node{};Put(node.data(),0,param.data());
 for(int id:{9909431,9909441}){
  const uint16_t state=id==9909431?2:5;Put(node.data(),8,id);Put(param.data(),0x156,state);Put(param.data(),0x13e,uint16_t(10));
  assert(originalConflict(node.data(),state));
  context={ActorKind::Player,id};assert(HookConflict(node.data(),state));
  context={ActorKind::Unknown,id};assert(HookConflict(node.data(),state));
  context={ActorKind::Enemy,id};assert(!HookConflict(node.data(),state));
  assert(!HookConflict(node.data(),state==2?5:2));
  std::array<unsigned char,16> wrapper{};Put(wrapper.data(),0,param.data());Put(wrapper.data(),8,id);
  int before=calls;assert(!HookAux((void*)1,wrapper.data(),(void*)3));assert(calls==before);
  context={ActorKind::Player,id};assert(HookAux((void*)1,wrapper.data(),(void*)3));assert(calls==before);
  context={ActorKind::Enemy,42};assert(HookAux((void*)1,wrapper.data(),(void*)3));assert(calls==before+1);
  Put(node.data(),8,8810301);context={ActorKind::Enemy,42};assert(HookConflict(node.data(),state));
 }
 VirtualFree(code,0,MEM_RELEASE);
 code=VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(code);
 memcpy(code,kNativeAuxGate,sizeof(kNativeAuxGate));assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old));FlushInstructionCache(GetCurrentProcess(),code,sizeof(kNativeAuxGate));
 using Gate=bool(*)(void*,int,int);auto gate=reinterpret_cast<Gate>(code);
 std::array<unsigned char,192> resistance{};
 for(int kind:{0,1}){
  Put(resistance.data(),0x10+kind*4,100);Put(resistance.data(),0x2c+kind*4,100);
  assert(gate(resistance.data(),kind,0));assert(Read<int>(resistance.data(),0x10+kind*4)==100);
  assert(gate(resistance.data(),kind,30));assert(Read<int>(resistance.data(),0x10+kind*4)==70);
 }
 // Only the native non-proc branches above are executed; threshold branches
 // call live game objects and are deliberately outside this isolated test.
 VirtualFree(code,0,MEM_RELEASE);
#ifdef AILMENT_LAYER_SETTLEMENT
 TestSettlement();
 TestSettlement(true);
#endif
 // Exercise the actual producer, including native failure, actor routing and
 // original eleven arguments. An absent optional Core never rejects the DOT.
 context={};originalApply=MockApply;fateTestSink=&MockFate;
 auto apply=[&](void* actor,int id,bool success){expectedActor=actor;expectedId=id;applyResult=success;return HookApply(actor,id,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345);};
 unsigned notificationChecks=0;
 for(int id:{9909431,9909441}){
  unsigned invaderBefore=fateCalls;assert(apply(invader.data(),id,true));assert(fateCalls==invaderBefore+1&&fateActor==invader.data()&&fateEffect==id);++notificationChecks;
  invaderBefore=fateCalls;assert(!apply(invader.data(),id,false));assert(fateCalls==invaderBefore);++notificationChecks;
  unsigned before=fateCalls;assert(apply(enemy.data(),id,true));assert(fateCalls==before+1&&fateActor==enemy.data()&&fateEffect==id);++notificationChecks;
  before=fateCalls;assert(!apply(enemy.data(),id,false));assert(fateCalls==before);++notificationChecks;
  for(void* actor:{static_cast<void*>(player.data()),static_cast<void*>(unknown.data())}){before=fateCalls;assert(apply(actor,id,true));assert(fateCalls==before);++notificationChecks;}
  before=fateCalls;fateTestSink=nullptr;assert(apply(enemy.data(),id,true));assert(fateCalls==before);fateTestSink=&MockFate;++notificationChecks;
  before=fateCalls;nested=true;assert(apply(enemy.data(),id,true));assert(fateCalls==before+1&&context.actor==ActorKind::Unknown&&context.incoming==0);++notificationChecks;
 }
 const unsigned enemyBefore=fateCalls;assert(apply(enemy.data(),kMappings[0].enemy,true));assert(fateCalls==enemyBefore);++notificationChecks;
 fateTestSink=nullptr;applyResult=true;
 vicinityTestSink=&MockStock;unsigned stockChecks=0;
 for(int id:{506,1121}){
  auto before=stockCalls;assert(apply(player.data(),id,true));assert(stockCalls==before+1&&stockActor==player.data()&&stockEffect==unsigned(id));++stockChecks;
  before=stockCalls;assert(!apply(player.data(),id,false));assert(stockCalls==before);++stockChecks;
  for(void* actor:{static_cast<void*>(enemy.data()),static_cast<void*>(unknown.data()),static_cast<void*>(invader.data())}){before=stockCalls;assert(apply(actor,id,true));assert(stockCalls==before);++stockChecks;}
  before=stockCalls;vicinityTestSink=nullptr;assert(apply(player.data(),id,true));assert(stockCalls==before);vicinityTestSink=&MockStock;++stockChecks;
 }
 for(int id:{501,8920301,9909431,9909441}){auto before=stockCalls;assert(apply(player.data(),id,true));assert(stockCalls==before);++stockChecks;}
 vicinityTestSink=nullptr;applyResult=true;
 TestCoopRoute();
 TestRemoteAdmission();
 TestBreakWindow();
 puts("HOSTILE_PLAYER_AILMENT_PASS|all878_dose_routes|all256_teams|poison_rot_success_and_failure|per_layer_settlement|players_allies_unknown_preserved|NOT_GAMEPLAY");
 printf("AILMENT_VICINITY_RECEIPT_PRODUCER_PASS|checks=%u|native_success_player_only|poison_rot_separate|original11_args_preserved|optional_receiver_absent|NOT_GAMEPLAY\n",stockChecks);
 printf("FATE_ENEMY_ADMISSION_PRODUCER_PASS|checks=%u|native_success_required|both_DOTs|player_unknown_failed_dose_excluded|optional_Core_absent_preserved|all11_arguments_and_nested_context_preserved|NOT_GAMEPLAY\n",notificationChecks);
 printf("PASS: %zu routes; players/unknown unchanged; all 11 ABI arguments preserved; nested TLS restored; actual NR conflict and zero-buildup routines replayed.\n",std::size(kMappings));
}
