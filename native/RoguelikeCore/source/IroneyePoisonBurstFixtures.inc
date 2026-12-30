#ifdef NATIVE_SELFTEST
namespace ironeye_poison {
inline unsigned nativeCalls{},pointCalls{},settlementCalls{};
inline int seenDamage{},seenNotify{};
inline bool nativeSettlesIdentity{},nativeUsesInnateRoute{},fixtureThrows{},nativeChangesUnscaledField{};
inline std::array<bool,3> seenArgs{};
inline int __fastcall PointFixture(UP) {++pointCalls;return 250;}
inline void __fastcall SettlementFixture(UP module,UP,UP hit,bool a4,bool a5,bool a6) {
 ++settlementCalls;seenArgs={a4,a5,a6};seenDamage=Read<int>(hit+0x280);
 const UP health=Read<UP>(Read<UP>(Read<UP>(module+8)+0x1B8));
 const int after=Read<int>(health+0x140)-seenDamage;memcpy(reinterpret_cast<void*>(health+0x140),&after,sizeof(after));
 if(nativeChangesUnscaledField){const int value=Read<int>(hit+0x284)+7;memcpy(reinterpret_cast<void*>(hit+0x284),&value,sizeof(value));}
 if(fixtureThrows)RaiseException(0xE1230043,0,0,nullptr);
}
inline void __fastcall MarkFixture(UP,UP,UP packet) {
 ++nativeCalls;
 if(nativeSettlesIdentity||nativeUsesInnateRoute){const U32 attack=nativeUsesInnateRoute&&!Has(fixturePlayer,InnateEffect)?600000110u:MarkingAttack,domain=1;memcpy(reinterpret_cast<void*>(packet+0x40),&attack,4);memcpy(reinterpret_cast<void*>(packet+0x44),&domain,4);}
}
inline void __fastcall DamageFixture(UP module,UP attacker,UP packet) {
 ++nativeCalls;
 ironeye_triple::Settlement(module,attacker,packet,true,false,true);
 seenNotify=Read<int>(packet+0x280);
}
inline void __fastcall NestedFixture(UP module,UP attacker,UP packet) {resolve_observer::Direct(module,attacker,packet);}
inline bool InvokeFault(UP module,UP player,UP packet) {
 __try{resolve_observer::Owned(module,player,packet);return false;}
 __except(GetExceptionCode()==0xE1230043?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
}
inline int Fixtures() {
 unsigned checks=0,failures=0;
 const auto check=[&](bool ok,const char* name){++checks;if(!ok){++failures;printf("IRONEYE_POISON_FIXTURE_FAIL|%s\n",name);}};
 const auto savedBase=imageBase,savedObserverBase=resolve_observer::base;
 const auto savedOwned=resolve_observer::originalOwned,savedDirect=resolve_observer::originalDirect;
 const auto savedPoint=originalPoint;const auto savedSettlement=ironeye_triple::original;
 const bool savedActive=resolve_observer::active.load();
 auto* image=static_cast<U8*>(VirtualAlloc(nullptr,0x3C20000,MEM_RESERVE,PAGE_READWRITE));if(!image)return 198;
 struct RestoreState {U8* image;UP globalBase,observerBase;resolve_observer::Apply owned,direct;PointFn point;ironeye_triple::Native settlement;bool active;
  ~RestoreState(){fixtureMode=false;pending={};emissions={};inspectedPlayer=inspectedData=inspectedHandle=0;inspectedMap=0;removedPermission={};restorationOwner={};restorationMap=0;restorationAt=0;innateOwner={};innateMap=0;innateAt=0;ironeye_triple::fixtureMode=false;ironeye_triple::targets={};ironeye_triple::current=nullptr;
   imageBase=globalBase;resolve_observer::base=observerBase;resolve_observer::originalOwned=owned;resolve_observer::originalDirect=direct;resolve_observer::active.store(active);
   originalPoint=point;ironeye_triple::original=settlement;VirtualFree(image,0,MEM_RELEASE);}
 } restore{image,savedBase,savedObserverBase,savedOwned,savedDirect,savedPoint,savedSettlement,savedActive};
 if(!VirtualAlloc(image+0x3C07000,0x9000,MEM_COMMIT,PAGE_READWRITE))return 199;
 void* mapPage=VirtualAlloc(image+0x1FE000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!mapPage)return 200;
 const U8 mapCode[]={0xC7,0x01,0x44,0x33,0x22,0x11,0xC3};memcpy(image+0x1FE1D0,mapCode,sizeof(mapCode));
 DWORD old{};if(!VirtualProtect(mapPage,0x1000,PAGE_EXECUTE_READ,&old))return 201;FlushInstructionCache(GetCurrentProcess(),mapPage,0x1000);
 // HasAbility calls the game's HasSpecialEffect. Without code there the call faults, and at some load addresses CFG ends the process instead (0xC0000409).
 void* effectPage=VirtualAlloc(image+0x509000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!effectPage)return 202;
 const U8 noEffect[]={0x33,0xC0,0xC3};memcpy(image+0x509150,noEffect,sizeof(noEffect));
 if(!VirtualProtect(effectPage,0x1000,PAGE_EXECUTE_READ,&old))return 203;FlushInstructionCache(GetCurrentProcess(),effectPage,0x1000);
 imageBase=reinterpret_cast<UP>(image);resolve_observer::base=imageBase;
 std::array<U8,0x17500> world{};std::array<U8,0x20> manager{},registry{},victimRegistry{},module{};
 std::array<U8,0x600> owner{},victim{};std::array<U8,0x708> data{};std::array<U8,0x200> health{},victimHealth{};std::array<U8,0x400> packet{};
 std::array<U32,86*2> savedEffects{};
 std::array<U8,0x20> effectManager{};std::array<U8,0x80> effectNode{};
 const auto addr=[](auto& a){return reinterpret_cast<UP>(a.data());};
 const auto put=[](UP a,auto value){memcpy(reinterpret_cast<void*>(a),&value,sizeof(value));};
 put(imageBase+0x3C0F0A8,addr(world));put(addr(world)+0x174E8,addr(owner));put(imageBase+0x3C078D0,addr(manager));put(addr(manager)+8,addr(data));
 put(addr(owner),imageBase+0x2C307F8);put(addr(owner)+8,UP{9});put(addr(owner)+0x1B8,addr(registry));put(addr(registry),addr(health));
 put(addr(health)+0x140,100);put(addr(health)+0x144,200);
 put(addr(victim),imageBase+0x2C18120);put(addr(victim)+8,UP{77});put(addr(victim)+0x1B8,addr(victimRegistry));put(addr(victimRegistry),addr(victimHealth));
 put(addr(victimHealth),imageBase+0x2C10B88);put(addr(victimHealth)+8,addr(victim));put(addr(victimHealth)+0x144,100000);put(addr(module)+8,addr(victim));
 put(addr(victim)+0x190,addr(effectManager));put(addr(effectManager)+0x10,addr(victim));put(addr(effectManager)+8,addr(effectNode));put(addr(effectNode)+8,BurstEffect);
 fixturePlayer=addr(owner);fixtureVictim=addr(victim);fixtureMode=true;originalPoint=&PointFixture;
 resolve_observer::originalOwned=&MarkFixture;resolve_observer::originalDirect=&MarkFixture;resolve_observer::active.store(true);
 ironeye_triple::fixtureMode=true;ironeye_triple::fixtureNow=1000;ironeye_triple::original=&SettlementFixture;
 const auto reset=[&](){pending={};emissions={};fixtureEmissions=fixtureGrants=nativeCalls=pointCalls=settlementCalls=0;fixtureInnateGrants=0;fixtureInnateApplyFails=false;fixtureRelic=true;fixtureAlias=false;fixtureInnate=true;nativeSettlesIdentity=false;nativeUsesInnateRoute=false;fixtureThrows=false;nativeChangesUnscaledField=false;
  inspectedPlayer=inspectedData=inspectedHandle=0;inspectedMap=0;removedPermission={};restorationOwner={};restorationMap=0;restorationAt=0;innateOwner={};innateMap=0;innateAt=0;put(addr(data)+0x700,UP{0});savedEffects.fill(~U32{0});
  ironeye_triple::targets={};ironeye_triple::current=nullptr;ironeye_triple::fixtureNow=1000;fixtureEmittedPlayer=0;data[0xC7]=3;
  put(addr(victimHealth)+0x140,90000);put(addr(packet)+0x40,MarkingAttack);put(addr(packet)+0x44,U32{1});put(addr(victim)+8,UP{77});
  put(addr(effectManager)+8,addr(effectNode));put(addr(effectNode)+8,BurstEffect);put(addr(effectNode)+0x68,U32{1});
  resolve_observer::originalOwned=&MarkFixture;resolve_observer::originalDirect=&MarkFixture;};
 const auto pulse=[&](){const auto result=PointHook(addr(effectNode));Tick(addr(owner));return result;};
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));
 check(nativeCalls==1&&fixtureEmissions==0,"ordinary_mark_does_not_emit_even_with_installed_burst");
 check(pulse()==250&&pointCalls==1&&fixtureEmissions==1&&fixtureEmittedPlayer==addr(owner),"actual_native_hp_pulse_forwards_damage_and_queues_owner_bolts");
 pulse();check(fixtureEmissions==1,"same_native_entry_only_emits_once");
 reset();pulse();check(fixtureEmissions==0,"unowned_native_burst_unchanged_without_bolts");
 reset();nativeSettlesIdentity=true;put(addr(packet)+0x40,U32{600000110});resolve_observer::Direct(addr(module),addr(owner),addr(packet));pulse();
 check(fixtureEmissions==1,"post_native_finalized_mark_identity");
 reset();fixtureRelic=false;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==0,"no_relic");
 check(Has(addr(owner),InnateEffect)&&!Authorized(addr(owner)),"innate_native_poison_never_authorizes_pursuit");
 reset();fixtureRelic=false;fixtureAlias=true;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==1,"equipped_attach_alias_authorizes_native_burst");
 reset();fixtureAlias=true;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==1,"acquired_and_equipped_authorizations_do_not_duplicate_bolts");
 // Real pickup authorization is independent of the innate native poison root.
 reset();fixtureRelic=false;
 Acquired(addr(owner),addr(data),InnateEffect,0x40000000u|AbilityGoods,1,false);
 check(fixtureRelic&&fixtureGrants==1&&fixtureEmissions==0,"real_native_goods_pickup_grants_only_saved_permission");
 Acquired(addr(owner),addr(data),InnateEffect,0x40000000u|AbilityGoods,1,false);
 check(fixtureGrants==1,"repeated_pickup_does_not_duplicate_permission");
 for(unsigned kind=0;kind<6;++kind){
  reset();fixtureRelic=false;
  Acquired(kind==0?addr(victim):addr(owner),kind==1?UP{1}:addr(data),kind==2?RelicEffect:InnateEffect,
           kind==3?(0x40000000u|9100023u):(0x40000000u|AbilityGoods),kind==4?0:1,kind==5);
  check(!fixtureRelic&&fixtureGrants==0,"foreign_changed_or_non_pickup_cannot_grant_permission");
 }
 reset();fixtureRelic=false;bool savedPresent=true;
 check(!ReadLegacySaved(addr(data),savedPresent)&&!savedPresent,"missing_native_saved_buffer_not_acquisition");
 put(addr(data)+0x700,addr(savedEffects));
 check(ReadLegacySaved(addr(data),savedPresent)&&!savedPresent,"innate_actor_root_not_in_saved_abilities");
 savedEffects[0]=InnateEffect;
 check(ReadLegacySaved(addr(data),savedPresent)&&!savedPresent,"other_saved_categories_not_ability_permission");
 savedEffects[(LegacySavedFirst+LegacySavedCount-1)*2]=InnateEffect;
 check(ReadLegacySaved(addr(data),savedPresent)&&savedPresent,"actual_last_native_category10_slot_recognized");
 MigrateLegacy(addr(owner),addr(data),ReadRewardMap());
 check(fixtureRelic&&fixtureGrants==1,"legacy_saved_ability_migrates_through_native_application");
 fixtureRelic=false;MigrateLegacy(addr(owner),addr(data),ReadRewardMap());
 check(!fixtureRelic&&fixtureGrants==1,"same_actor_migration_does_not_regrant_removed_permission");
 reset();fixtureRelic=false;fixtureInnate=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[LegacySavedFirst*2]=InnateEffect;
 MigrateLegacy(addr(owner),addr(data),ReadRewardMap());
 check(fixtureRelic&&fixtureGrants==1&&!fixtureInnate,"real_saved_ability_migrates_before_innate_actor_root_appears");
 // Reproduce actor-effect loss with the CURRENT saved permission. This uses
 // the actual Tick, native marking observer and native HP-pulse consumer.
 reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));
 savedEffects[LegacySavedFirst*2]=RelicEffect;const auto savedBeforeRestore=savedEffects;
 Tick(addr(owner));
 check(fixtureRelic&&fixtureGrants==1,"saved_pursuit_permission_recovers_after_actor_effect_reset");
 check(savedEffects==savedBeforeRestore,"permission_recovery_does_not_write_serialized_entries");
 resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();
 check(fixtureEmissions==1,"post_reset_mark_and_native_poison_burst_still_emit_owner_bolts");
 Tick(addr(owner));check(fixtureGrants==1,"present_permission_is_not_reapplied_every_tick");
 reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[(LegacySavedFirst+LegacySavedCount-1)*2]=RelicEffect;
 Tick(addr(owner));check(fixtureRelic&&fixtureGrants==1,"current_permission_last_category10_slot_restores");
 for(const unsigned index:{LegacySavedFirst-1,LegacySavedFirst+LegacySavedCount}){
  reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[index*2]=RelicEffect;
  Tick(addr(owner));check(!fixtureRelic&&fixtureGrants==0,"current_permission_outside_category10_does_not_restore");
 }
 reset();fixtureRelic=false;Tick(addr(owner));check(!fixtureRelic&&fixtureGrants==0&&Has(addr(owner),InnateEffect),"innate_poison_without_a_saved_permission_stays_unowned");
 reset();put(addr(data)+0x700,addr(savedEffects));savedEffects[LegacySavedFirst*2]=RelicEffect;
 ExplicitlyRemoved(addr(owner));fixtureRelic=false;Tick(addr(owner));
 check(!fixtureRelic&&fixtureGrants==0,"explicit_F6_removal_not_undone_by_a_stale_saved_entry");
 Acquired(addr(owner),addr(data),InnateEffect,0x40000000u|AbilityGoods,1,false);
 check(fixtureRelic&&fixtureGrants==1&&!ExplicitRemoval(addr(owner),addr(data)),"actual_new_pickup_releases_explicit_removal_suppression");
 reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[LegacySavedFirst*2]=RelicEffect;data[0xC7]=4;
 Tick(addr(owner));check(!fixtureRelic&&fixtureGrants==0,"saved_pursuit_permission_not_restored_for_other_heroes");
 reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[LegacySavedFirst*2]=RelicEffect;
 Tick(addr(victim));check(!fixtureRelic&&fixtureGrants==0,"saved_pursuit_permission_not_restored_to_foreign_actor");
 reset();fixtureRelic=false;put(addr(data)+0x700,addr(savedEffects));savedEffects[LegacySavedFirst*2]=RelicEffect;put(addr(health)+0x140,0);
 Tick(addr(owner));check(!fixtureRelic&&fixtureGrants==0,"saved_pursuit_permission_not_restored_while_dead");put(addr(health)+0x140,100);
 // Entry root and pursuit permission have separate owners. No HKS callback or
 // ultimate is required for the stable native update to install the root.
 reset();fixtureRelic=false;fixtureAlias=true;fixtureInnate=false;Tick(addr(owner));
 check(fixtureInnate&&fixtureInnateGrants==1,"entry_native_poison_root_exists_before_first_ultimate");
 check(!fixtureRelic&&fixtureGrants==0&&Authorized(addr(owner)),"entry_equipment_permission_stays_separate");
 nativeUsesInnateRoute=true;put(addr(packet)+0x40,U32{600000110});
 resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();
 check(Read<U32>(addr(packet)+0x40)==MarkingAttack&&fixtureEmissions==1,"initial_native_mark_and_hp_pulse_emit_equipped_bolts_before_ultimate");
 Tick(addr(owner));check(fixtureInnateGrants==1,"present_innate_root_not_reapplied_each_tick");
 for(unsigned cycle=0;cycle<2;++cycle){
  fixtureInnate=false;RestoreInnateRoot(addr(owner),addr(data),ReadRewardMap(),innateAt+250);
  check(fixtureInnate&&fixtureInnateGrants==cycle+2,"repeated_ultimate_actor_root_loss_recovers_on_native_update");
  resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();
  check(fixtureEmissions==cycle+2&&!fixtureRelic&&fixtureAlias,"post_ultimate_native_poison_burst_keeps_equipped_bolts");
 }
 reset();fixtureRelic=false;fixtureInnate=false;put(addr(data)+0x700,addr(savedEffects));const auto savedBeforeInnate=savedEffects;
 Tick(addr(owner));check(fixtureInnate&&fixtureInnateGrants==1&&!Authorized(addr(owner))&&fixtureGrants==0,"entry_innate_root_does_not_grant_pursuit_permission");
 check(savedEffects==savedBeforeInnate,"innate_root_recovery_preserves_serialized_ability_entries");
 nativeUsesInnateRoute=true;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();
 check(fixtureEmissions==0,"innate_poison_burst_without_permission_never_emits_bolts");
 reset();fixtureInnate=false;fixtureInnateApplyFails=true;Tick(addr(owner));const auto failedAt=innateAt;
 check(!fixtureInnate&&fixtureInnateGrants==1,"failed_innate_application_leaves_missing_root_visible");
 RestoreInnateRoot(addr(owner),addr(data),ReadRewardMap(),failedAt+249);
 check(fixtureInnateGrants==1,"failed_innate_application_retry_is_bounded");
 fixtureInnateApplyFails=false;RestoreInnateRoot(addr(owner),addr(data),ReadRewardMap(),failedAt+250);
 check(fixtureInnate&&fixtureInnateGrants==2,"failed_innate_application_can_recover_after_interval");
 reset();fixtureInnate=false;data[0xC7]=4;Tick(addr(owner));
 check(!fixtureInnate&&fixtureInnateGrants==0,"innate_root_not_granted_to_other_heroes");
 reset();fixtureInnate=false;Tick(addr(victim));
 check(!fixtureInnate&&fixtureInnateGrants==0,"innate_root_not_granted_to_foreign_actor");
 reset();fixtureInnate=false;put(addr(owner)+8,UP{0});Tick(addr(owner));
 check(!fixtureInnate&&fixtureInnateGrants==0,"innate_root_requires_live_actor_handle");put(addr(owner)+8,UP{9});
 reset();fixtureInnate=false;put(addr(health)+0x140,0);Tick(addr(owner));
 check(!fixtureInnate&&fixtureInnateGrants==0,"dead_actor_does_not_receive_innate_root");put(addr(health)+0x140,100);
 Tick(addr(owner));check(fixtureInnate&&fixtureInnateGrants==1,"revived_actor_recovers_innate_root_without_ultimate");
 reset();fixtureInnate=false;Tick(addr(owner));fixtureInnate=false;put(addr(owner)+8,UP{10});
 RestoreInnateRoot(addr(owner),addr(data),ReadRewardMap(),innateAt+1);
 check(fixtureInnate&&fixtureInnateGrants==2,"new_actor_handle_does_not_inherit_innate_retry_delay");put(addr(owner)+8,UP{9});
 reset();resolve_observer::Owned(addr(module),addr(victim),addr(packet));pulse();check(fixtureEmissions==0,"foreign_attacker");
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));resolve_observer::Owned(addr(module),addr(victim),addr(packet));pulse();check(fixtureEmissions==0,"foreign_mark_cannot_reuse_previous_local_entry_claim");
 reset();data[0xC7]=4;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==0,"other_hero");
 reset();put(addr(packet)+0x40,U32{600000110});resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==0,"plain_mark_identity");
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));fixtureRelic=false;pulse();check(fixtureEmissions==0,"relic_removed_before_emit");
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));put(addr(victim)+8,UP{78});pulse();check(fixtureEmissions==0,"victim_handle_reuse");
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));put(addr(effectNode)+8,U32{7034602});pulse();check(fixtureEmissions==0,"poison_dot_is_not_burst");
 reset();resolve_observer::Owned(addr(module),addr(owner),addr(packet));for(auto& p:pending)if(p.node)p.at=GetTickCount64()-2000;pulse();check(fixtureEmissions==0,"stale_mark_cannot_claim_native_burst");
 reset();resolve_observer::originalOwned=&NestedFixture;resolve_observer::Owned(addr(module),addr(owner),addr(packet));pulse();check(fixtureEmissions==1,"nested_native_observers_one_emitter");
 // Each projectile has independent primary/pressure/impact packets. Their
 // stage counters align first/second/third arrow without counting three stages
 // of the first arrow as three different arrows.
 reset();resolve_observer::originalOwned=&DamageFixture;resolve_observer::originalDirect=&DamageFixture;
 const std::array<int,7> originalPacket={1000,37,53,800,600,400,200};
 const auto damage=[&](U32 attack){put(addr(packet)+0x40,attack);memcpy(packet.data()+0x280,originalPacket.data(),sizeof(originalPacket));
  const auto before=packet;resolve_observer::Owned(addr(module),addr(owner),addr(packet));
  check(packet==before&&ironeye_triple::current==nullptr,"packet_restored_after_full_native_notification");return seenDamage;};
 for(unsigned stage=0;stage<3;++stage){check(damage(700000130+stage)==1000,"first_arrow_all_native_stages_full");check(damage(700000130+stage)==700,"second_arrow_all_native_stages_seventy");check(damage(700000130+stage)==490,"third_arrow_all_native_stages_fortynine");}
 check(seenArgs==std::array<bool,3>{true,false,true}&&seenNotify==490,"native_six_argument_abi_and_notification_keep_reduced_amount");
 put(addr(victim)+8,UP{78});check(damage(700000130)==1000,"different_target_identity_starts_full");
 ironeye_triple::fixtureNow+=2100;check(damage(700000130)==1000,"next_cast_resets_same_target");
 check(damage(700000140)==1000,"native_single_poison_ultimate_unchanged");
 data[0xC7]=4;check(damage(700000130)==1000,"other_hero_damage_unchanged");data[0xC7]=3;
 resolve_observer::originalOwned=&NestedFixture;check(damage(700000130)==700,"nested_owned_direct_dispatch_scales_one_time");
 fixtureThrows=true;put(addr(packet)+0x40,U32{700000130});memcpy(packet.data()+0x280,originalPacket.data(),sizeof(originalPacket));const auto beforeFault=packet;
 check(InvokeFault(addr(module),addr(owner),addr(packet))&&packet==beforeFault&&ironeye_triple::current==nullptr,"native_fault_propagates_and_restores_packet_and_tls");
 fixtureThrows=false;
 nativeChangesUnscaledField=true;resolve_observer::originalOwned=&DamageFixture;put(addr(packet)+0x40,U32{700000130});memcpy(packet.data()+0x280,originalPacket.data(),sizeof(originalPacket));
 resolve_observer::Owned(addr(module),addr(owner),addr(packet));
 check(Read<int>(addr(packet)+0x284)==originalPacket[1]+7&&Read<int>(addr(packet)+0x280)==originalPacket[0],"native_changes_outside_scaled_fields_are_preserved");nativeChangesUnscaledField=false;
 #include "DrawSwordFixtures.inc"
 #include "CritVitalFixtures.inc"
 // ABI bytes bind production preparation to this exact image. Tampering must
 // decline preparation before publishing any native patch.
 if(!VirtualAlloc(image+0x430000,0x10000,MEM_COMMIT,PAGE_READWRITE)||!VirtualAlloc(image+0x500000,0x20000,MEM_COMMIT,PAGE_READWRITE)||!VirtualAlloc(image+0x20B000,0x1000,MEM_COMMIT,PAGE_READWRITE)||!VirtualAlloc(image+0x2BE6000,0x1000,MEM_COMMIT,PAGE_READWRITE))return 202;
 const U8 savedPointer[]={0x48,0x83,0xB9,0,7,0,0,0},savedFilter[]={0x48,0x0F,0xBE,0x90,0x41,1,0,0,0x80,0xFA,0xFF,0x74,0x52},savedCategory[]={31,0,0,0,50,0,0,0};
 memcpy(image+0x20B595,savedPointer,sizeof savedPointer);memcpy(image+0x20B608,savedFilter,sizeof savedFilter);memcpy(image+0x2BE6E10,savedCategory,sizeof savedCategory);
 const U8 callBytes[]={0x48,0x8B,0xCE,0xE8,0x5D,0x44,0,0,0x66,0x0F,0x6E,0xF8};memcpy(image+0x50BCCB,callBytes,sizeof(callBytes));
 const U8 settleBytes[]={0x48,0x89,0x5C,0x24,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56};memcpy(image+0x43BE60,settleBytes,sizeof(settleBytes));
 std::array<U8,0x10000> relay{};std::vector<Patch> patches;
 check(Prepare(relay.data(),imageBase+0x600000,patches)&&patches.size()==1&&patches[0].after[0]==0xE8,"production_native_burst_callsite_patch");
 check(ironeye_triple::Prepare(relay.data(),imageBase+0x600000,patches)&&patches.size()==2,"production_settlement_instruction_complete_trampoline");
 check(originalPoint!=&SkillProcPoint,"no_skill_proc_patch_keeps_the_native_function");
 {std::vector<Patch> both{JumpPatch(imageBase+0x50BCCE,callBytes+3,5,imageBase+0x607B00)};both[0].after[0]=0xE8;const auto first=both[0].after;
  check(Prepare(relay.data(),imageBase+0x600000,both)&&both.size()==1&&both[0].after!=first&&originalPoint==&SkillProcPoint,"shared_hp_callsite_is_one_patch_and_chains_skill_proc");
  originalPoint=Fn<PointFn>(0x510130);}
 image[0x50BCCB]^=1;check(!Prepare(relay.data(),imageBase+0x600000,patches)&&patches.size()==2,"tampered_burst_callsite_rejected");
 image[0x43BE60]^=1;check(!ironeye_triple::Prepare(relay.data(),imageBase+0x600000,patches)&&patches.size()==2,"tampered_settlement_entry_rejected");
 image[0x50BCCB]^=1;image[0x2BE6E10]^=1;check(!Prepare(relay.data(),imageBase+0x600000,patches)&&patches.size()==2,"tampered_native_saved_ability_category_rejected");
 if(!failures)printf("IRONEYE_POISON_SELFTEST_PASS|checks=%u|native_hp_pulse_owner_bolts|sequential_100_70_49|original_packet_and_exceptions_preserved\n",checks);
 return failures?203:0;
}
}
#endif
