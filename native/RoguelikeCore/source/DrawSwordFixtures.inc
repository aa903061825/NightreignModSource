{
  namespace ds=draw_sword;
  namespace sh=ironeye_triple::sword_hit;
  reset();
  // Drive both live observer entry points into the actual settlement detour.
  resolve_observer::originalOwned=&NestedFixture;
  resolve_observer::originalDirect=&DamageFixture;
  std::array<U8,0x280> npcRow{};
  sh::testRow=addr(npcRow);sh::testCard=true;
  const auto shape=[&](float radius,float height){
   put(sh::testRow+0x14,height);put(sh::testRow+0x18,radius);put(sh::testRow+0x133,U8{6});
  };
  sh::testSource={};
  const auto strike=[&](U32 atk,UP from,U32 domain){
   put(addr(victimHealth)+0x140,90000);put(addr(packet)+0x40,atk);put(addr(packet)+0x44,domain);
   memcpy(packet.data()+0x280,originalPacket.data(),sizeof(originalPacket));
   const auto saved=packet;
   resolve_observer::Owned(addr(module),from,addr(packet));
   check(packet==saved&&seenDamage==seenNotify&&ironeye_triple::current==nullptr,"sword_restore_and_notification");
   return seenDamage;
  };
  ds::Transition(true);
  for(float r:{0.40f,3.80f}){
   shape(r,r<1?1.90f:7.60f);
   for(float gap:{0.f,1.9f,2.5f,4.5f,4.7f,4.9f,5.f,5.1f,20.f}){
    sh::testTarget={r+gap,0,0,0};
    for(U32 atk:{1010000u,300405945u,40000u,42000u,60000u,5000811u,89727000u,600000110u,700000450u,2000000u}){
     check(strike(atk,addr(owner),1)==(gap<=5.f?1200:500),"sword_distance_matrix");
    }
   }
   sh::testTarget={r+4,10,0,0};
   check(strike(40000,addr(owner),1)==500,"sword_elevation");
  }
  check(!ds::Snapshot().total,"sword_no_practice_stats");
  check(sh::Ranged(40000)&&sh::Ranged(42000)&&sh::Ranged(60000)&&sh::Ranged(5000811)&&sh::Ranged(99880004)&&
    !sh::Ranged(89727000)&&!sh::Ranged(600000110)&&!sh::Ranged(700000130)&&!sh::Ranged(80000),"sword_origin");
  shape(.4f,1.9f);sh::testTarget={2,0,0,0};
  ds::Transition(false);
  check(strike(0,addr(owner),1)==1000&&strike(40000,addr(owner),0)==1000&&strike(40000,addr(owner),2)==1000,"sword_non_attack");
  check(strike(40000,addr(victim),1)==1000&&strike(40000,0,1)==1000,"sword_summon");
  put(sh::testRow+0x133,U8{47});check(strike(40000,addr(owner),1)==1000,"sword_friendly_spirit");
  put(sh::testRow+0x133,U8{6});
  put(addr(victim),imageBase+0x2C307F8);check(strike(40000,addr(owner),1)==1000,"sword_teammate");
  put(addr(victim),imageBase+0x2C18120);
  check(!ds::Snapshot().total,"sword_no_external_credit");
  // Host and client each observe the entire volley on their own local replica.
  for(unsigned people=1;people<=6;people++)for(unsigned machine=0;machine<people;machine++){
   ds::Transition(true);ds::Transition(false);
   for(unsigned j=0;j<people;j++){
    const bool mine=machine==j;
    sh::testTarget={j%2?10.f:1.f,0,0,0};
    const int expected=mine?(j%2?500:1200):1000;
    check(strike(40000,mine?addr(owner):addr(data)+8*j,1)==expected,"sword_one_authority");
   }
   const auto got=ds::Snapshot();
   check(got.hits==1&&got.total==got.ranged&&got.ranged==(machine%2?500u:1200u),"sword_one_credit");
  }
  ds::Transition(true);ds::Transition(false);sh::testTarget={2,0,0,0};
  sh::testCard=false;
  for(int i=0;i<30;++i)check(strike(60000,addr(owner),1)==1000,"sword_unheld");
  for(int i=0;i<45;++i)check(strike(89727000,addr(owner),1)==1000,"sword_extra");
  const auto finalStats=ds::Snapshot();
  check(finalStats.hits==30&&finalStats.ranged==30000&&finalStats.total==75000&&finalStats.Qualified(),"sword_exact_40");
  sh::testCard=true;
  ironeye_triple::targets={};
  check(strike(700000130,addr(owner),1)==1200&&strike(700000130,addr(owner),1)==840,"sword_composes");
  fixtureThrows=true;put(addr(packet)+0x40,U32{40000});const auto priorPacket=packet;
  const auto priorStats=ds::Snapshot();
  check(InvokeFault(addr(module),addr(owner),addr(packet))&&packet==priorPacket&&ds::Snapshot().total==priorStats.total,"sword_fault");
  fixtureThrows=false;sh::testRow=0;sh::testCard=false;ds::Transition(true);ds::Transition(false);
  printf("DRAW_SWORD_SETTLEMENT|surface=2x9|attacks=10|height|practice|1-6|restore|nested|exact40|fault\n");
 }
