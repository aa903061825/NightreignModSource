// Co-op routing: the ID resolved before the broadcast and the
// admission of received effects. Included by Tests.cpp after its helpers.
static int substituteCalls=0;static bool substituteResult=false;static int substituteOut=0;
static bool MockSubstitute(void*,int id,int* out){
 ++substituteCalls;*out=id;   // native 0x5077A0 stores the request first
 if(substituteResult)*out=substituteOut;
 return substituteResult;
}
template<size_t N>static void BindManager(std::array<unsigned char,N>& actor,std::array<unsigned char,64>& manager){
 Put(actor.data(),coop_sync::kActorManagerOffset,static_cast<void*>(manager.data()));
 Put(manager.data(),coop_sync::kManagerOwnerOffset,static_cast<void*>(actor.data()));
}
static void TestCoopRoute(){
 std::array<unsigned char,512> enemyActor{},playerActor{},unknownActor{},invaderActor{};
 std::array<unsigned char,64> enemyManager{},playerManager{},unknownManager{},invaderManager{},orphanManager{},emptyManager{};
 Put(enemyActor.data(),0,imageBase+kEnemyVtableRva);
 Put(playerActor.data(),0,imageBase+kPlayerVtableRva);Put(playerActor.data(),0x74,static_cast<unsigned char>(1));
 Put(invaderActor.data(),0,imageBase+kPlayerVtableRva);Put(invaderActor.data(),0x74,static_cast<unsigned char>(6));
 BindManager(enemyActor,enemyManager);BindManager(playerActor,playerManager);BindManager(unknownActor,unknownManager);BindManager(invaderActor,invaderManager);
 // A manager whose owner does not point back is never trusted.
 Put(orphanManager.data(),coop_sync::kManagerOwnerOffset,static_cast<void*>(enemyActor.data()));
 originalSubstitute=MockSubstitute;substituteResult=false;
 const Context outer={ActorKind::Player,77};context=outer;
 unsigned checks=0;int out=0;
 for(auto m:kMappings){
  out=-7;assert(HookSubstitute(enemyManager.data(),m.source,&out)&&out==m.enemy);++checks;
  out=-7;assert(HookSubstitute(invaderManager.data(),m.source,&out)&&out==m.enemy);++checks;
  out=-7;assert(!HookSubstitute(playerManager.data(),m.source,&out)&&out==m.source);++checks;
  out=-7;assert(!HookSubstitute(unknownManager.data(),m.source,&out)&&out==m.source);++checks;
  out=-7;assert(!HookSubstitute(orphanManager.data(),m.source,&out)&&out==m.source);++checks;
  out=-7;assert(!HookSubstitute(emptyManager.data(),m.source,&out)&&out==m.source);++checks;
  out=-7;assert(!HookSubstitute(nullptr,m.source,&out)&&out==m.source);++checks;
  // An already routed copy stays the copy.
  out=-7;assert(!HookSubstitute(enemyManager.data(),m.enemy,&out)&&out==m.enemy);++checks;
 }
 for(int id:{9909430,9909431,9909440,9909441,1621,1623,97761001,99016006,9915946,9915947,9915948,0,-1}){
  out=-7;assert(!HookSubstitute(enemyManager.data(),id,&out)&&out==id);++checks;
 }
 // Native category substitution keeps priority; its result is routed.
 substituteResult=true;
 substituteOut=kMappings[1].source;out=-7;assert(HookSubstitute(enemyManager.data(),12345,&out)&&out==kMappings[1].enemy);++checks;
 substituteOut=-1;out=-7;assert(HookSubstitute(enemyManager.data(),kMappings[1].source,&out)&&out==-1);++checks;
 substituteOut=4242;out=-7;assert(HookSubstitute(enemyManager.data(),kMappings[1].source,&out)&&out==4242);++checks;
 substituteOut=kMappings[1].source;out=-7;assert(HookSubstitute(playerManager.data(),12345,&out)&&out==kMappings[1].source);++checks;
 substituteResult=false;
 assert(substituteCalls==static_cast<int>(checks));
 assert(context.actor==outer.actor&&context.incoming==outer.incoming);context={};
 printf("COOP_ROUTE_BEFORE_BROADCAST_PASS|checks=%u|all%zu_enemy_and_invader_copies|player_unknown_orphan_null_unchanged|copies_DOTs_settlement_unchanged|native_level_substitution_first|NOT_GAMEPLAY\n",checks,std::size(kMappings));
}

struct RemoteCall{void* actor;int id;unsigned sequence;float rate;ActorKind actor_kind;int incoming;int conflict;};
static RemoteCall remoteCalls[16];static size_t remoteCallCount=0;
static unsigned char* remoteAdmit=nullptr;static unsigned char* remoteConflictNode=nullptr;static bool remoteNestedApply=false;
static std::uintptr_t MockPacketAdd(void* actor,int id,unsigned sequence,float rate){
 assert(remoteCallCount<std::size(remoteCalls));
 const int conflict=remoteConflictNode?(HookConflict(remoteConflictNode,id==9909441?5:2)?1:0):-1;
 remoteCalls[remoteCallCount++]={actor,id,sequence,rate,context.actor,context.incoming,conflict};
 if(remoteNestedApply){
  // A nested local apply restores the remote admission context.
  const Context remote=context;remoteNestedApply=false;
  expectedActor=player.data();expectedId=kMappings[0].source;applyResult=true;
  assert(HookApply(expectedActor,expectedId,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));
  assert(context.actor==remote.actor&&context.incoming==remote.incoming);
 }
 if(remoteAdmit){
  // Admission links the new node at the head of the actor's native list.
  void* list=Read<void*>(actor,coop_sync::kActorManagerOffset);
  Put(remoteAdmit,8,id);Put(remoteAdmit,0x38,Read<void*>(list,8));Put(list,8,static_cast<void*>(remoteAdmit));remoteAdmit=nullptr;
 }
 return 0x5a5a;
}
static void TestRemoteAdmission(){
 std::array<unsigned char,512> enemyActor{},playerActor{};
 std::array<unsigned char,48> enemyList{},playerList{};
 std::array<std::array<unsigned char,144>,6> nodes{};std::array<std::array<unsigned char,144>,4> admitted{};
 std::array<unsigned char,1024> poisonParam{};
 Put(enemyActor.data(),0,imageBase+kEnemyVtableRva);Put(enemyActor.data(),0x190,enemyList.data());
 Put(playerActor.data(),0,imageBase+kPlayerVtableRva);Put(playerActor.data(),0x74,static_cast<unsigned char>(1));Put(playerActor.data(),0x190,playerList.data());
 // Three live poison layers, one rot layer, one retired poison layer.
 const int ids[]={9909431,9909441,9909431,9909431,9909431,0};
 for(size_t i=0;i<nodes.size();++i){Put(nodes[i].data(),8,ids[i]);Put(nodes[i].data(),0x38,i+1<nodes.size()?static_cast<void*>(nodes[i+1].data()):nullptr);}
 Put(nodes[4].data(),0x68,0x80000000u);
 Put(nodes[0].data(),0,poisonParam.data());Put(poisonParam.data(),0x156,uint16_t(2));Put(poisonParam.data(),0x13e,uint16_t(10));
 Put(enemyList.data(),8,static_cast<void*>(nodes[0].data()));
 // Replay the actual call-free native state-conflict routine.
 auto code=VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(code);
 memcpy(code,kNativeConflict,sizeof(kNativeConflict));DWORD old;assert(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&old));FlushInstructionCache(GetCurrentProcess(),code,sizeof(kNativeConflict));
 originalConflict=reinterpret_cast<ConflictFn>(code);originalPacketAdd=MockPacketAdd;originalApply=MockApply;
 unsigned checks=0;const Context outer={ActorKind::Player,55};
 auto remote=[&](void* actor,int id,unsigned sequence=77,float rate=1.5F){remoteCallCount=0;context=outer;const auto r=HookPacketAdd(actor,id,sequence,rate);assert(context.actor==outer.actor&&context.incoming==outer.incoming);context={};return r;};
 // Before: a received layer meets the native conflict (no actor context).
 context={};assert(HookConflict(nodes[0].data(),2));++checks;
 remoteConflictNode=nodes[0].data();
 assert(remote(enemyActor.data(),9909431)==0x5a5a&&remoteCallCount==1);
 assert(remoteCalls[0].actor==enemyActor.data()&&remoteCalls[0].id==9909431&&remoteCalls[0].sequence==77&&remoteCalls[0].rate==1.5F);
 assert(remoteCalls[0].actor_kind==ActorKind::Enemy&&remoteCalls[0].incoming==9909431&&remoteCalls[0].conflict==0);++checks;
 // Players keep the native conflict on the remote path, as on the local path.
 assert(remote(playerActor.data(),9909431)==0x5a5a&&remoteCallCount==1&&remoteCalls[0].actor_kind==ActorKind::Player&&remoteCalls[0].conflict==1);++checks;
 // Copies and native rows pass through once with the enemy context.
 for(auto m:{kMappings[0],kMappings[std::size(kMappings)-1]}){
  assert(remote(enemyActor.data(),m.enemy)==0x5a5a&&remoteCallCount==1&&remoteCalls[0].id==m.enemy&&remoteCalls[0].actor_kind==ActorKind::Enemy&&remoteCalls[0].incoming==m.enemy&&remoteCalls[0].conflict==0);++checks;
  assert(remote(enemyActor.data(),m.source)==0x5a5a&&remoteCallCount==1&&remoteCalls[0].id==m.source);++checks;
 }
 remoteConflictNode=nullptr;
 // Settlement: one native burst per live layer on this machine.
 for(const auto& rule:kSettlements){
  const size_t expected=rule.dot==9909431?3:1;
  assert(remote(enemyActor.data(),rule.input,91,0.25F)==0x5a5a&&remoteCallCount==expected);
  for(size_t i=0;i<remoteCallCount;++i)assert(remoteCalls[i].id==rule.output&&remoteCalls[i].sequence==91&&remoteCalls[i].rate==0.25F&&remoteCalls[i].incoming==rule.output);
  ++checks;
  // Players never receive enemy payout rows.
  assert(remote(playerActor.data(),rule.input)==0x5a5a&&remoteCallCount==1&&remoteCalls[0].id==rule.input);++checks;
 }
 // A pending payout (same DOT type, any consumer) blocks a second spend.
 Put(nodes[5].data(),8,kSettlements[0].output);
 for(const auto& rule:kSettlements){
  const bool sameDot=rule.dot==kSettlements[0].dot;
  const auto r=remote(enemyActor.data(),rule.input);
  if(sameDot)assert(r==0&&remoteCallCount==0);else assert(r==0x5a5a&&remoteCallCount==1&&remoteCalls[0].id==rule.output);
  ++checks;
 }
 Put(nodes[5].data(),8,0);
 // No layers: the single native benefit, unchanged.
 Put(enemyList.data(),8,static_cast<void*>(nullptr));
 assert(remote(enemyActor.data(),kSettlements[0].input)==0x5a5a&&remoteCallCount==1&&remoteCalls[0].id==kSettlements[0].input);++checks;
 Put(enemyList.data(),8,static_cast<void*>(nodes[0].data()));
 // Fate notification only for a received private DOT that was admitted here.
 fateTestSink=&MockFate;
 for(int id:{9909431,9909441}){
  unsigned before=fateCalls;remoteAdmit=admitted[0].data();Put(admitted[0].data(),0x68,0u);
  remote(enemyActor.data(),id);assert(fateCalls==before+1&&fateActor==enemyActor.data()&&fateEffect==id);++checks;
  Put(enemyList.data(),8,static_cast<void*>(nodes[0].data()));
  before=fateCalls;remote(enemyActor.data(),id);assert(fateCalls==before);++checks;              // refused or replaced
  before=fateCalls;remoteAdmit=admitted[1].data();Put(admitted[1].data(),0x68,0x80000000u);
  remote(enemyActor.data(),id);assert(fateCalls==before);++checks;                                // retired on arrival
  Put(enemyList.data(),8,static_cast<void*>(nodes[0].data()));
  before=fateCalls;remoteAdmit=admitted[2].data();Put(admitted[2].data(),0x68,0u);
  remote(playerActor.data(),id);assert(fateCalls==before);++checks;                               // players excluded
  Put(playerList.data(),8,static_cast<void*>(nullptr));
 }
 {unsigned before=fateCalls;remoteAdmit=admitted[3].data();Put(admitted[3].data(),0x68,0u);
  remote(enemyActor.data(),kMappings[0].enemy);assert(fateCalls==before);++checks;                 // a copy is not a DOT
  Put(enemyList.data(),8,static_cast<void*>(nodes[0].data()));}
 fateTestSink=nullptr;
 // Nested local apply inside a remote admission restores both contexts.
 remoteNestedApply=true;assert(remote(enemyActor.data(),9909431)==0x5a5a&&remoteCallCount==1&&!remoteNestedApply);++checks;
 VirtualFree(code,0,MEM_RELEASE);originalConflict=nullptr;
 printf("COOP_REMOTE_ADMISSION_PASS|checks=%u|enemy_context_lets_layers_coexist|player_native_conflict|per_layer_settlement_%zu_rules|pending_cross_consumer|fate_on_admitted_DOT_only|nested_context_restored|NOT_GAMEPLAY\n",checks,std::size(kSettlements));
}
