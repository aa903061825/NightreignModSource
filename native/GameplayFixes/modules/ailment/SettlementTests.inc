#ifdef AILMENT_LAYER_SETTLEMENT
static bool FailApply(void*,int,void*,void*,void*,bool,bool,bool,bool,bool,int){++calls;return false;}
static void TestSettlement(bool hostilePlayer=false){
 std::array<unsigned char,512> actor{};std::array<unsigned char,48> list{};
 std::array<std::array<unsigned char,144>,8> nodes{};
 Put(actor.data(),0,imageBase+kEnemyVtableRva);Put(actor.data(),0x190,list.data());Put(list.data(),8,nodes[0].data());
 if(hostilePlayer){Put(actor.data(),0,imageBase+kPlayerVtableRva);Put(actor.data(),0x74,static_cast<unsigned char>(6));}
 const int ids[]={9909431,9909431,9909441,9909431,9909441,9909431,8810301,0};
 for(size_t i=0;i<nodes.size();++i){Put(nodes[i].data(),8,ids[i]);Put(nodes[i].data(),0x38,i+1<nodes.size()?nodes[i+1].data():nullptr);}
 Put(nodes[5].data(),0x68,0x80000000u); // expired poison is not spendable
 originalApply=MockApply;expectedActor=actor.data();expectedId=kSettlements[0].output;
 size_t layers=0;bool pending=false;assert(SnapshotLayers(actor.data(),kSettlements[0],layers,pending));assert(layers==3&&!pending);
 int before=calls;context={ActorKind::Unknown,0};
 assert(HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before+3);assert(context.actor==ActorKind::Unknown);
 expectedId=kSettlements[1].output;before=calls;
 assert(HookApply(actor.data(),kSettlements[1].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before+2);
 // Already admitted payout prevents spending the same still-visible layers twice.
 Put(nodes[7].data(),8,kSettlements[0].output);before=calls;
 assert(!HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before);
 Put(nodes[7].data(),8,0);

 // Additional consumers sharing poison must receive per-layer payout and
 // cannot spend poison already pending through another consumer.
 for(size_t ruleIndex=2;ruleIndex<std::size(kSettlements);++ruleIndex){
  const auto& rule=kSettlements[ruleIndex];expectedId=rule.output;before=calls;
  assert(HookApply(actor.data(),rule.input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));
  assert(calls==before+3);
  Put(nodes[7].data(),8,kSettlements[0].output);before=calls;
  assert(!HookApply(actor.data(),rule.input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before);
  Put(nodes[7].data(),8,rule.output);before=calls;
  assert(!HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before);
  Put(nodes[7].data(),8,0);
 }
 puts("PASS: added poison consumer payouts and cross-consumer duplicate prevention.");

 // Player and unknown owners never receive enemy-only payout rows.
 for(auto vt:{imageBase+kPlayerVtableRva,uintptr_t(0)}){
  Put(actor.data(),0x74,static_cast<unsigned char>(1));
  Put(actor.data(),0,vt);expectedId=kSettlements[0].input;before=calls;
  assert(HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before+1);
 }
 Put(actor.data(),0,imageBase+kEnemyVtableRva);
 // No fixed/modded layers: retain the existing single native benefit.
 Put(list.data(),8,(void*)nullptr);expectedId=kSettlements[0].input;before=calls;
 assert(HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before+1);
 Put(list.data(),8,nodes[0].data());
 // Admission failure does not synthesize a cure, direct HP write or further payout.
 originalApply=FailApply;before=calls;
 assert(!HookApply(actor.data(),kSettlements[0].input,(void*)0x1234,(void*)0x5678,(void*)0x9abc,true,false,true,false,true,-12345));assert(calls==before+1);assert(context.actor==ActorKind::Unknown);
 originalApply=MockApply;
 puts("PASS: per-layer settlement 3 poison / 2 rot, retired layers, pending reentry, players, unknown actors, unstacked native fallback, failed admission and TLS restoration. Engine damage timing and multiplayer await gameplay.");
}
#endif
