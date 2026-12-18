// Execute the production consumer against owned memory and a simulated native
// Apply endpoint. This proves payment/lease/refund logic, not engine gameplay.
namespace hoarah_fixture {
 alignas(16) std::array<U8,0x200> modules{},health{};
 alignas(16) std::array<U8,0x40> skill{};
 unsigned grants{};
 UP __fastcall Apply(void* who,int effect,bool) {
  if(who!=fixture::player.data()||effect!=8979032)std::abort();
  ++grants;return static_cast<UP>(effect);
 }
 unsigned receipts{};
 bool __fastcall Remove(void* effects,int effect) {
  if(effects!=fixture::player.data()||effect!=8979033)std::abort();
  const auto it=std::find(fixture::ownedTierEffects.begin(),fixture::ownedTierEffects.end(),8979033u);
  if(it==fixture::ownedTierEffects.end())return false;
  fixture::ownedTierEffects.erase(it);++receipts;return true;
 }
 void Setup(UP p,int hp=1000,float elapsed=0.F,float total=10.F,U8 charges=0,U8 capacity=1){
  resolve_hoarah::state={};grants=0;receipts=0;modules={};health={};skill={};
  *reinterpret_cast<UP*>(p+0x1B8)=reinterpret_cast<UP>(modules.data());
  *reinterpret_cast<UP*>(modules.data())=reinterpret_cast<UP>(health.data());
  *reinterpret_cast<UP*>(modules.data()+0x148)=reinterpret_cast<UP>(skill.data());
  *reinterpret_cast<UP*>(skill.data())=imageBase+0x2C142C0;
  *reinterpret_cast<U8*>(skill.data()+0x20)=charges;*reinterpret_cast<U8*>(skill.data()+0x21)=capacity;
  *reinterpret_cast<float*>(skill.data()+0x24)=elapsed;*reinterpret_cast<float*>(skill.data()+0x28)=total;
  *reinterpret_cast<int*>(health.data()+0x140)=hp;*reinterpret_cast<int*>(health.data()+0x144)=1000;
 }
 int Hp(){return Read<int>(reinterpret_cast<UP>(health.data())+0x140);}
 U8 Charges(){return Read<U8>(reinterpret_cast<UP>(skill.data())+0x20);}
 float Elapsed(){return Read<float>(reinterpret_cast<UP>(skill.data())+0x24);}
}
template<class Require> void ResolveHoarahSkillFixtures(Require& require,UP p) {
 using namespace fixture;using namespace hoarah_fixture;
 const UP oldModules=Read<UP>(p+0x1B8);unsigned scenarios=0;
 endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&Apply));endpoint(resolve_hoarah::ReceiptRemoveRva,reinterpret_cast<UP>(&Remove));
 for(U32 slot=1;slot<=6;++slot){
  reset(slot);Setup(p);ownedTierEffects={8979030u,8979031u};
  resolve_hoarah::Tick(p,10000);
  require(grants==1&&Hp()==700&&Charges()==1&&Elapsed()==0.F,"hoarah_cooldown_request_pays300_and_grants_one_native_charge");
  resolve_hoarah::Tick(p,10001);require(grants==1&&Hp()==700,"hoarah_held_request_never_pays_twice");
  *reinterpret_cast<U8*>(skill.data()+0x20)=0;resolve_hoarah::Tick(p,10002);
  require(Hp()==700&&resolve_hoarah::state.escrow==0,"hoarah_native_charge_consumption_commits_payment");
  resolve_hoarah::Tick(p,10400);require(Hp()==700&&grants==1,"hoarah_consumed_skill_never_refunded_or_held_regranted");
  ownedTierEffects={8979030u};resolve_hoarah::Tick(p,10401);
  ownedTierEffects.push_back(8979031u);resolve_hoarah::Tick(p,10402);
  require(Hp()==400&&grants==2,"hoarah_new_button_request_can_pay_again");
  // the HKS window (Granted) runs out with no action and no charge taken: refund after the grace
  Setup(p);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,20000);
  ownedTierEffects={8979030u,8979032u};resolve_hoarah::Tick(p,20100);resolve_hoarah::Tick(p,20349);
  require(Hp()==700&&Charges()==1,"hoarah_lease_retained_while_window_open");
  ownedTierEffects={8979030u};resolve_hoarah::Tick(p,20350);resolve_hoarah::Tick(p,20449);
  require(Hp()==700&&Charges()==1,"hoarah_lease_retained_during_grace");
  resolve_hoarah::Tick(p,20450);
  require(Hp()==1000&&Charges()==0&&std::fabs(Elapsed()-.45F)<.0001F,"hoarah_closed_window_refunds_hp_and_preserves_elapsed_cooldown");
  resolve_hoarah::Tick(p,20451);require(Hp()==1000&&grants==1,"hoarah_cancellation_no_repeat_charge_or_payment");
  Setup(p,1000,9.9F);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,30000);
  ownedTierEffects={8979030u,8979032u};resolve_hoarah::Tick(p,30100);ownedTierEffects={8979030u};resolve_hoarah::Tick(p,30350);resolve_hoarah::Tick(p,30450);
  require(Hp()==1000&&Charges()==1&&Elapsed()==0.F,"hoarah_cancellation_keeps_naturally_recharged_skill");
  // Guardian whirlwind a901:510000: the action starts at once, its TAE 1001 comes at 1.167 s, long after the window
  Setup(p);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,70000);
  ownedTierEffects={8979030u,8979032u};resolve_hoarah::Tick(p,70016);
  ownedTierEffects={8979030u,8979032u,8979033u};resolve_hoarah::Tick(p,70033);
  require(Hp()==700&&Charges()==1&&resolve_hoarah::state.escrow==0&&receipts==1&&std::find(ownedTierEffects.begin(),ownedTierEffects.end(),8979033u)==ownedTierEffects.end(),"hoarah_started_action_commits_before_its_charge_event");
  resolve_hoarah::Tick(p,70400);ownedTierEffects={8979030u};resolve_hoarah::Tick(p,71000);
  require(Hp()==700&&Charges()==1,"hoarah_started_action_never_refunded_when_window_closes");
  *reinterpret_cast<U8*>(skill.data()+0x20)=0;resolve_hoarah::Tick(p,71167);resolve_hoarah::Tick(p,73000);
  require(Hp()==700&&Charges()==0&&grants==1,"hoarah_late_native_charge_event_keeps_payment");
  // Granted never seen (apply lost): the fallback still returns the HP
  Setup(p);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,80000);
  ownedTierEffects={8979030u};resolve_hoarah::Tick(p,82999);require(Hp()==700&&Charges()==1,"hoarah_unseen_window_waits_for_fallback");
  resolve_hoarah::Tick(p,83000);require(Hp()==1000&&Charges()==0,"hoarah_unseen_window_fallback_refunds");
  Setup(p);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,90000);
  ownedTierEffects={8979030u,8979032u,8979033u};resolve_hoarah::Tick(p,90016);
  *reinterpret_cast<U8*>(skill.data()+0x20)=0;resolve_hoarah::Tick(p,90150);
  ownedTierEffects.push_back(8979031u);resolve_hoarah::Tick(p,90300);
  require(Hp()==400&&Charges()==1&&grants==2&&std::find(ownedTierEffects.begin(),ownedTierEffects.end(),8979033u)==ownedTierEffects.end(),"hoarah_consumed_receipt_lets_quick_second_press_lease");
  ownedTierEffects={8979030u,8979032u,8979033u};resolve_hoarah::Tick(p,90316);
  ownedTierEffects={8979030u};resolve_hoarah::Tick(p,91000);
  require(Hp()==400&&Charges()==1&&receipts==2&&resolve_hoarah::state.escrow==0,"hoarah_second_receipt_commits_second_payment");scenarios+=7;
 }
 for(unsigned mode=0;mode<8;++mode){
  reset(1);Setup(p);ownedTierEffects={8979030u,8979031u};
  if(mode==0)ownedTierEffects={8979031u};
  if(mode==1)ownedTierEffects={8979030u};
  if(mode==2)Setup(p,499);
  if(mode==3)Setup(p,0);
  if(mode==4)Setup(p,1000,0.F,10.F,1);
  if(mode==5)*reinterpret_cast<UP*>(skill.data())=0;
  if(mode==6)*reinterpret_cast<float*>(skill.data()+0x28)=std::nanf("");
  const int before=Hp();resolve_hoarah::Tick(mode==7?reinterpret_cast<UP>(remote.data()):p,40000);
  require(grants==0&&Hp()==before,"hoarah_unowned_unrequested_unaffordable_dead_ready_invalid_remote_rejected");++scenarios;
 }
 reset(1);Setup(p,500);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,50000);
 require(Hp()==200&&grants==1,"hoarah_exact20percent_floor_allowed");
 ownedTierEffects.clear();resolve_hoarah::Tick(p,50001);require(Hp()==500&&Charges()==0,"hoarah_ownership_lost_refunds_unused_same_actor_lease");
 require(remoteWrites==0,"hoarah_no_remote_effect_write");
 unsigned submittedCases=0;
 for(U32 slot=1;slot<=6;++slot){
  reset(slot);Setup(p);ownedTierEffects={8979030u,8979031u,1262500u};
  resolve_hoarah::Tick(p,60000);
  ownedTierEffects={8979030u,8979033u,1262500u};resolve_hoarah::Tick(p,60400);
  require(Hp()==700&&Charges()==1&&resolve_hoarah::state.escrow==0,"hoarah_malenia_submission_at_refund_deadline_commits_without_consuming_native_charge");
  resolve_hoarah::Tick(p,61000);
  require(Hp()==700&&grants==1,"hoarah_submitted_delayed_action_never_refunds_full_hp_or_regrants");
  *reinterpret_cast<U8*>(skill.data()+0x20)=0;resolve_hoarah::Tick(p,61100);
  require(Hp()==700&&Charges()==0,"hoarah_late_native_consumption_does_not_change_committed_payment");
  Setup(p,1000,0.F,10.F,1);ownedTierEffects={8979030u,8979033u,1262500u};resolve_hoarah::Tick(p,62000);
  require(Hp()==1000&&Charges()==1&&grants==0,"hoarah_natural_skill_receipt_does_not_pay_or_consume_extra_charge");
  submittedCases+=4;
 }
 for(unsigned mode=0;mode<3;++mode){
  reset(1);Setup(p);ownedTierEffects={8979030u,8979031u};resolve_hoarah::Tick(p,63000);
  ownedTierEffects={8979030u,8979033u};
  if(mode==1)ownedTierEffects.push_back(9778500u);   // every hero's started action counts, not only Malenia's
  if(mode==2)ownedTierEffects={8979033u,1262500u};
  resolve_hoarah::Tick(p,63016);
  if(mode<2)require(Hp()==700&&Charges()==1&&resolve_hoarah::state.escrow==0,"hoarah_any_hero_started_action_commits_payment");
  else require(Hp()==1000&&Charges()==0,"hoarah_unowned_receipt_cannot_commit_payment");
  ++submittedCases;
 }
 reset(1);Setup(p);ownedTierEffects={8979030u,8979031u,8979033u,1262500u};resolve_hoarah::Tick(p,64000);
 require(Hp()==1000&&Charges()==0&&grants==0&&std::find(ownedTierEffects.begin(),ownedTierEffects.end(),8979033u)==ownedTierEffects.end(),"hoarah_stale_submission_receipt_cannot_start_new_paid_lease");
 resolve_hoarah::Tick(p,64016);require(Hp()==700&&Charges()==1&&grants==1&&resolve_hoarah::state.escrow==300,"hoarah_stale_receipt_consumed_then_request_leases");
 ++submittedCases;
 printf("HOARAH_MALENIA_SUBMISSION_PASS|checks=%u|late_consumption_no_refund|native_charge_owner_preserved|NOT_GAMEPLAY\n",submittedCases);
 *reinterpret_cast<UP*>(p+0x1B8)=oldModules;resolve_hoarah::state={};reset(1);
 endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&fixture::applyEffect));
 printf("HOARAH_SKILL_LEASE_PASS|scenarios=%u|slots1_to6|payment_consumption_cancel_refund|NOT_GAMEPLAY\n",scenarios+1);
}
