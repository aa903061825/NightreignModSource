// Production local-update consumer with owned memory. No game process or
// game animation/parameter behavior is simulated as acceptance.
namespace mohg_fixture {
 alignas(16) std::array<U8,0x200> modules{},health{};
 void Setup(UP p,int hp=1000,int fp=0,int maxFp=100){
  resolve_mohg::state={};modules={};health={};
  *reinterpret_cast<UP*>(p+0x1B8)=reinterpret_cast<UP>(modules.data());
  *reinterpret_cast<UP*>(modules.data())=reinterpret_cast<UP>(health.data());
  *reinterpret_cast<int*>(health.data()+0x140)=hp;*reinterpret_cast<int*>(health.data()+0x144)=1000;
  *reinterpret_cast<int*>(health.data()+0x150)=fp;*reinterpret_cast<int*>(health.data()+0x154)=maxFp;
 }
 int Hp(){return Read<int>(reinterpret_cast<UP>(health.data())+0x140);}
 int Fp(){return Read<int>(reinterpret_cast<UP>(health.data())+0x150);}
}
template<class Require> void ResolveMohgBloodTradeFixtures(Require& require,UP p) {
 using namespace fixture;using namespace mohg_fixture;
 const UP oldModules=Read<UP>(p+0x1B8);unsigned scenarios=0;
 for(U32 slot=1;slot<=6;++slot){
  reset(slot);Setup(p);ownedTierEffects={8979020u};resolve_mohg::Tick(p,10000);
  resolve_mohg::Tick(p,10499);require(Hp()==1000&&Fp()==0,"mohg_before500ms_no_payment");
  resolve_mohg::Tick(p,10500);require(Hp()==994&&Fp()==2,"mohg_half_second_pays6_for2FP");
  resolve_mohg::Tick(p,10500);require(Hp()==994&&Fp()==2,"mohg_same_tick_no_double_payment");
  resolve_mohg::Tick(p,11000);require(Hp()==985&&Fp()==5,"mohg_one_second_total15HP_for5FP");
  ownedTierEffects.clear();resolve_mohg::Tick(p,11500);require(Hp()==985&&Fp()==5,"mohg_removed_ability_stops_trade");
  ownedTierEffects={8979020u};resolve_mohg::Tick(p,12000);require(Hp()==979&&Fp()==7,"mohg_reacquire_resets_half_tick_allowance");
  Setup(p,1000,99);resolve_mohg::Tick(p,20000);resolve_mohg::Tick(p,20500);
  require(Hp()==997&&Fp()==100,"mohg_missing_oneFP_pays_only3HP");resolve_mohg::Tick(p,21000);
  require(Hp()==997&&Fp()==100,"mohg_fullFP_never_pays");
  Setup(p,204);resolve_mohg::Tick(p,30000);resolve_mohg::Tick(p,30500);
  require(Hp()==201&&Fp()==1,"mohg_near20percent_floor_only_affordable_wholeFP");resolve_mohg::Tick(p,31000);
  require(Hp()==201&&Fp()==1,"mohg_never_crosses20percent_floor");scenarios+=3;
 }
 for(unsigned mode=0;mode<7;++mode){
  reset(1);Setup(p);ownedTierEffects={8979020u};
  if(mode==0)ownedTierEffects.clear();
  if(mode==1)Setup(p,0);
  if(mode==2)Setup(p,200);
  if(mode==3)Setup(p,1000,100);
  if(mode==4)Setup(p,1000,-1);
  if(mode==5)Setup(p,1000,0,0);
  const int hp=Hp(),fp=Fp();const UP actor=mode==6?reinterpret_cast<UP>(remote.data()):p;
  resolve_mohg::Tick(actor,40000);resolve_mohg::Tick(actor,40500);
  require(Hp()==hp&&Fp()==fp,"mohg_unowned_dead_floor_full_invalid_remote_never_pay");++scenarios;
 }
 reset(1);Setup(p);ownedTierEffects={8979020u};resolve_mohg::Tick(p,50000);resolve_mohg::Tick(p,49000);
 require(Hp()==1000&&Fp()==0,"mohg_backward_time_does_not_pay");
 resolve_mohg::Tick(p,60000);require(Hp()==994&&Fp()==2,"mohg_lag_does_not_burst_catchup_payments");
 const auto before=health;*reinterpret_cast<UP*>(modules.data())=0;resolve_mohg::Tick(p,60500);
 require(health==before,"mohg_missing_local_module_does_not_write");
 require(remoteWrites==0,"mohg_no_remote_effect_writes");
 *reinterpret_cast<UP*>(p+0x1B8)=oldModules;resolve_mohg::state={};reset(1);
 printf("MOHG_BLOOD_TRADE_PASS|scenarios=%u|slots1_to6|FP_cap_HP_floor_no_unowned_or_remote_payment|NOT_GAMEPLAY\n",scenarios+1);
}
