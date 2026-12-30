{
  // 致命一击 max HP share, through both live observer entries into the settlement detour (victim 100000 max HP, packet 1000)
  namespace cv=ironeye_triple::crit_vital;namespace sh=ironeye_triple::sword_hit;
  reset();resolve_observer::originalOwned=&NestedFixture;resolve_observer::originalDirect=&DamageFixture;
  std::array<U8,0x280> npcRow{};sh::testRow=addr(npcRow);sh::testCard=false;
  put(sh::testRow+0x14,1.9f);put(sh::testRow+0x18,.4f);put(sh::testRow+0x133,U8{6});
  std::array<U8,0x20> mine{},theirs{};std::array<std::array<U8,0x80>,4> nodes{};std::array<std::array<U8,0x400>,4> rows{};
  const UP oldMine=Read<UP>(addr(owner)+0x190),oldTheirs=Read<UP>(addr(victim)+0x190);
  put(addr(owner)+0x190,addr(mine));put(addr(mine)+0x10,addr(owner));put(addr(mine)+8,addr(nodes[0]));
  put(addr(victim)+0x190,addr(theirs));put(addr(theirs)+0x10,addr(victim));put(addr(theirs)+8,UP{0});
  for(int i=0;i<4;++i){put(addr(nodes[i]),addr(rows[i]));put(addr(rows[i])+0x38,1.f);put(addr(rows[i])+0x3E0,1.f);}
  put(addr(nodes[0])+0x38,addr(nodes[1]));put(addr(nodes[1])+0x38,addr(nodes[2]));
  put(addr(rows[0])+0x38,2.f);put(addr(rows[0])+0x164,U8{8});      // 致命一击 x2
  put(addr(rows[1])+0x38,3.f);                                     // an ordinary attack bonus: never counts
  put(addr(rows[2])+0x38,5.f);put(addr(rows[2])+0x164,U8{8});put(addr(nodes[2])+0x68,U32{0x40000});   // 致命一击, condition not met
  const auto strike=[&](U32 atk,U8 flag,UP from,U32 domain){
   put(addr(victimHealth)+0x140,90000);put(addr(packet)+0x40,atk);put(addr(packet)+0x44,domain);
   memcpy(packet.data()+0x280,originalPacket.data(),sizeof(originalPacket));put(addr(packet)+0x121,flag);
   const auto saved=packet;resolve_observer::Owned(addr(module),from,addr(packet));
   check(packet==saved&&seenDamage==seenNotify&&ironeye_triple::current==nullptr,"crit_restore_and_notification");
   return seenDamage;
  };
  const auto next=[&](std::uint64_t ms){ironeye_triple::fixtureNow+=ms;};
  cv::recent={};cv::testBoss=false;cv::testBursts.clear();
  check(strike(200500,2,addr(owner),1)==11000,"crit_5pct_times_bonus");             // 1000 + 100000 x 5 % x 2
  check(cv::testBursts.size()==1&&cv::testBursts[0]==std::array<UP,2>{addr(victim),addr(owner)},"crit_burst_on_target");
  next(500);check(strike(200505,2,addr(owner),1)==1000,"crit_same_throw_once");
  next(2499);check(strike(200510,2,addr(owner),1)==1000,"crit_window_from_first_hit");
  check(cv::testBursts.size()==1,"crit_burst_once_per_throw");
  next(1);check(strike(200510,2,addr(owner),1)==11000,"crit_next_throw");
  {U32 raw=7;check(!ironeye_triple::EldenNR_CritShareV1(addr(module),&raw)&&raw==7&&ironeye_triple::EldenNR_CritShareV1(addr(packet),&raw)==10000&&raw==1000&&!ironeye_triple::EldenNR_CritShareV1(addr(packet),&raw),"crit_share_told_once");}
  next(5000);check(strike(200500,2,addr(owner),1)==11000&&strike(200510,2,addr(owner),1)==1000,"crit_share_second_hit");
  {U32 raw=0;check(!ironeye_triple::EldenNR_CritShareV1(addr(packet),&raw),"crit_share_not_stale");}
  next(5000);cv::testBoss=true;check(strike(200500,2,addr(owner),1)==6000,"crit_boss_half");
  put(addr(theirs)+8,addr(nodes[3]));put(addr(rows[3])+0x3E0,.75f);
  next(5000);check(strike(200500,2,addr(owner),1)==4750,"crit_boss_three_players");
  cv::testBoss=false;next(5000);check(strike(200500,2,addr(owner),1)==8500,"crit_three_players");
  put(addr(theirs)+8,UP{0});
  for(U32 wave:{89762402u,89762403u,99646000u,99646001u,87800000u,87800001u,89762404u,89762405u,8974317u}){next(5000);const auto n=cv::testBursts.size();check(strike(wave,2,addr(owner),1)==1000&&cv::testBursts.size()==n,"crit_not_black_moon");}
  for(U32 copy:{209836312u,209836433u,209836434u,209836538u}){next(5000);const auto n=cv::testBursts.size();const int kept=strike(copy,2,addr(owner),1);check(kept==833&&cv::testBursts.size()==n,"crit_not_an_echo");}   // 25 / 30 of 1000, no share
  // the afterimage's 黑月 waves (hit rows of its own, throwFlag 2 like the source's), the ends of its range; the number beside it is a real 致命一击 again
  for(U32 wave:{209836312u,209836433u,209836434u,209836538u,::echo_release::ShotAtk,::echo_release::ShotEnd-1u,209769001u,209786001u}){next(5000);cv::testBursts.clear();
   check(strike(wave,2,addr(owner),1)<=1000&&cv::testBursts.empty(),"crit_not_echo_wave");U32 raw=7;check(!ironeye_triple::EldenNR_CritShareV1(addr(packet),&raw)&&raw==7,"crit_not_echo_wave_number");}
  next(5000);check(strike(209840000u,2,addr(owner),1)==11000,"crit_beside_copy_range");
  next(5000);check(strike(200000,0,addr(owner),1)==1000&&strike(200500,1,addr(owner),1)==1000,"crit_only");
  check(strike(200500,2,addr(owner),0)==1000&&strike(200500,2,addr(victim),1)==1000&&strike(200500,2,0,1)==1000,"crit_local_player_only");
  put(sh::testRow+0x133,U8{47});check(strike(200500,2,addr(owner),1)==1000,"crit_friendly_spirit");put(sh::testRow+0x133,U8{6});
  put(addr(victim)+8,UP{78});check(strike(200500,2,addr(owner),1)==11000,"crit_other_target");
  put(addr(victim)+8,UP{79});check(strike(200500,2,addr(owner),1)==11000,"crit_each_target_own_window");
  put(addr(victim)+8,UP{77});next(5000);
  {const UP was=Read<UP>(addr(victim));const U32 row=Read<U32>(addr(victim)+sinner_native::NpcRowOffset);put(addr(victim),imageBase+sinner_native::PlayerVtable);cv::testBoss=true;
   put(addr(victim)+sinner_native::NpcRowOffset,U32{600030130});const auto n=cv::testBursts.size();check(strike(200500,2,addr(owner),1)==11000&&cv::testBursts.size()==n+1,"crit_player_sinner");
   next(5000);put(addr(victim)+sinner_native::NpcRowOffset,U32{0});check(strike(200500,2,addr(owner),1)==1000,"crit_not_a_player");
   put(addr(victim)+sinner_native::NpcRowOffset,row);put(addr(victim),was);cv::testBoss=false;next(5000);}
  fixtureThrows=true;put(addr(packet)+0x40,U32{200500});put(addr(packet)+0x121,U8{2});const auto before=packet;
  check(InvokeFault(addr(module),addr(owner),addr(packet))&&packet==before,"crit_fault_restores");fixtureThrows=false;
  put(addr(packet)+0x121,U8{0});put(addr(owner)+0x190,oldMine);put(addr(victim)+0x190,oldTheirs);
  sh::testRow=0;cv::recent={};draw_sword::Transition(true);draw_sword::Transition(false);ironeye_triple::fixtureNow=1000;
  printf("CRIT_VITAL_PASS_POINT|bonus|once_per_throw|boss|party|black_moon|local_only|restore|fault\n");
}
