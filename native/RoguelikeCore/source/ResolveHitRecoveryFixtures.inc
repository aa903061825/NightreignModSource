// Production observer and update consumer, with owned-memory native endpoints.
// PARAM heal percentage and provider ABI are verified separately; this is not gameplay.
namespace resolve_fixture {
 alignas(16) std::array<U8,0x200> modules{},health{};
 unsigned heals{};
 UP __fastcall Apply(void* who,int effect,bool) {
  if(who!=fixture::player.data()||effect!=8979011)std::abort();
  ++heals;return static_cast<UP>(effect);
 }
 void Clear() {resolve_hit::pending={};resolve_hit::healedPlayer=0;resolve_hit::healedData=0;resolve_hit::healedAt=0;resolve_hit::hadHeal=false;resolve_hit::gate.clear();heals=0;}
}
template<class Require,class Tick> void ResolveHitRecoveryFixtures(Require& require,UP d,UP p,Tick tick) {
 using namespace fixture;using namespace resolve_fixture;
 const auto oldModules=Read<UP>(p+0x1B8);
 *reinterpret_cast<UP*>(player.data()+0x1B8)=reinterpret_cast<UP>(modules.data());
 *reinterpret_cast<UP*>(modules.data())=reinterpret_cast<UP>(health.data());
 *reinterpret_cast<int*>(health.data()+0x140)=500;*reinterpret_cast<int*>(health.data()+0x144)=1000;
 endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&Apply));
 unsigned scenarios=0;
 for(U32 slot=1;slot<=6;++slot)for(U32 domain=0;domain<2;++domain) {
  reset(slot);Clear();ownedTierEffects={8979010u};
  resolve_hit::Observe(p,10000,domain,0,10000);tick(p,10000);
  require(heals==1,"malenia_owned_direct_hit_reaches_native_heal");
  tick(p,10001);require(heals==1,"malenia_hit_consumed_once");
  resolve_hit::Observe(p,10000,domain,0,10699);tick(p,10699);
  require(heals==1,"malenia_before700ms_no_duplicate_heal");
  resolve_hit::Observe(p,10000,domain,0,10700);tick(p,10700);
  require(heals==2,"malenia_at700ms_can_heal");
  resolve_hit::Observe(p,10000,domain,0,10701);tick(p,10701);
  require(heals==2,"malenia_after_heal_interval_restarts");
  resolve_hit::Observe(p,10000,domain,0,11400);tick(p,11400);
  require(heals==3,"malenia_repeated700ms_hits_can_heal");++scenarios;
 }
 reset(1);ownedTierEffects={8979010u};
 for(unsigned mode=0;mode<8;++mode) {
  Clear();ownedTierEffects={8979010u};
  if(mode==0)ownedTierEffects.clear();
  resolve_hit::Observe(mode==1?reinterpret_cast<UP>(remote.data()):p,mode==2?89722021u:10000u,mode==3?2u:0u,mode==4?1u:mode==5?4u:0u,12000);
  if(mode==6)ownedTierEffects.clear();
  tick(p,mode==7?12251u:12000u);
  require(heals==0,"malenia_unowned_remote_passive_periodic_invalid_or_stale_hit_rejected");++scenarios;
 }
 Clear();ownedTierEffects={8979010u};
 *reinterpret_cast<int*>(health.data()+0x140)=0;
 resolve_hit::Observe(p,10000,0,0,13000);tick(p,13000);
 require(heals==0,"malenia_dead_player_not_healed");
 require(LocalData()==d&&LocalPlayer()==p&&remoteWrites==0,"malenia_no_remote_effect_write");
 *reinterpret_cast<UP*>(player.data()+0x1B8)=oldModules;
 endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&fixture::applyEffect));Clear();reset(1);
 printf("MALENIA_HIT_RECOVERY_PASS|scenarios=%u|native_heal8979011|slots1_to6|NOT_GAMEPLAY\n",scenarios+1);
}
