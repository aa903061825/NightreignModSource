#pragma once
#ifdef NATIVE_SELFTEST
namespace resolve_observer_tests {
namespace observer=resolve_observer;
namespace policy=resolve_observer_policy;
using Address=std::uintptr_t;
inline unsigned checks{},failures{};
inline void Check(bool ok,const char* name){++checks;if(!ok){++failures;std::printf("RESOLVE_OBSERVER_TEST_FAIL|%s\n",name);}}
inline policy::Evidence Baseline() noexcept {
    policy::Evidence e{};e.before={0x200000,0x222,0x300000,60,100,true,true};e.after=e.before;e.after.hp=50;
    e.ownerBefore={0x100000,0x111,0x100000,0x111,true};e.ownerAfter=e.ownerBefore;
    e.attacker=e.ownerBefore.player;e.hitData=0x400000;e.attack=100;e.domain=0;
    e.hitReadable=true;e.returnedNormally=true;return e;
}
inline unsigned gameCalls{},providerCalls{};
inline Address seenModule{},seenAttacker{},seenHit{};
inline void __fastcall GameBody(Address m,Address a,Address h){++gameCalls;seenModule=m;seenAttacker=a;seenHit=h;}
inline void __fastcall ProviderBody(Address m,Address a,Address h){++providerCalls;GameBody(m,a,h);}
inline observer::Apply entryRoute=&GameBody;
inline void __fastcall GameEntry(Address m,Address a,Address h){entryRoute(m,a,h);}
inline void __fastcall Raises(Address,Address,Address){RaiseException(0xE0123456,0,0,nullptr);}
inline bool ExceptionPropagates() {
    __try {observer::Owned(0,0,0);return false;}
    __except(GetExceptionCode()==0xE0123456?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
}
inline int Run() {
    checks=failures=0;
    {
        auto v=Baseline();v.domain=1;
        for(unsigned id:{700000001u,700000006u,700000016u}){
            v.attack=id;
            Check(observer::SenseInvaderHit(true,true,v),"sinner_all_stake_blasts");
            Check(!observer::SenseInvaderHit(false,true,v)&&!observer::SenseInvaderHit(true,false,v),"sinner_filters");
        }
        v.domain=0;Check(!observer::SenseInvaderHit(true,true,v),"sinner_domain");
        v.domain=1;v.hitReadable=false;Check(!observer::SenseInvaderHit(true,true,v),"sinner_unreadable");
        v.hitReadable=true;v.attack=1262767;Check(!observer::SenseInvaderHit(true,true,v),"sinner_no_auto_stake");
        v.attack=1267050;Check(!observer::SenseInvaderHit(true,true,v),"sinner_no_wolf");
        if(!failures)puts("WY_18B_PASS|charged|tap|air|not_auto|not_wolf|valid_owner");
    }
    auto e=Baseline();Check(policy::Decide(e).eligible,"local_player_direct_hit");
    e=Baseline();e.after.hp=e.before.hp;Check(policy::Decide(e).eligible,"zero_damage_hit_including_full_guard");
    e=Baseline();e.domain=1;Check(policy::Decide(e).eligible,"second_direct_hit_domain");
    e=Baseline();e.after.hp=0;Check(policy::Decide(e).eligible,"lethal_direct_hit");
    e=Baseline();e.ownerBefore.body=0x500000;e.ownerBefore.bodyHandle=0x555;e.ownerAfter=e.ownerBefore;e.attacker=e.ownerBefore.body;
    auto d=policy::Decide(e);Check(d.eligible&&d.player==e.ownerBefore.player&&d.flags==2,"controlled_body_credits_local_player");
    e=Baseline();e.attacker=0x600000;Check(!policy::Decide(e).eligible,"teammate_rejected");
    e=Baseline();e.sourceFlags=4;Check(!policy::Decide(e).eligible,"summon_flag_rejected");
    e=Baseline();e.attacker=0x700000;Check(!policy::Decide(e).eligible,"unresolved_summon_actor_rejected");
    e=Baseline();e.sourceFlags=1;Check(!policy::Decide(e).eligible,"periodic_source_rejected");
    e=Baseline();e.before.enemy=e.after.enemy=false;Check(!policy::Decide(e).eligible,"player_victim_rejected");
    e=Baseline();e.ownerBefore.body=e.before.actor;e.ownerBefore.bodyHandle=e.before.handle;e.ownerAfter=e.ownerBefore;
    Check(!policy::Decide(e).eligible,"local_controlled_body_victim_rejected");
    e=Baseline();e.ownerAfter.body=e.after.actor;e.ownerAfter.bodyHandle=e.after.handle;
    Check(!policy::Decide(e).eligible,"body_swap_to_victim_rejected");
    e=Baseline();e.after.actor+=0x100;Check(!policy::Decide(e).eligible,"victim_actor_replaced");
    e=Baseline();++e.after.handle;Check(!policy::Decide(e).eligible,"victim_handle_changed");
    e=Baseline();e.after.data+=0x100;Check(!policy::Decide(e).eligible,"health_module_replaced");
    e=Baseline();++e.after.maximum;Check(!policy::Decide(e).eligible,"maximum_hp_changed");
    e=Baseline();e.after.hp=e.before.hp+1;Check(!policy::Decide(e).eligible,"hp_increase_rejected");
    e=Baseline();e.before.hp=e.after.hp=0;Check(!policy::Decide(e).eligible,"already_dead_victim_rejected");
    e=Baseline();e.before.hp=101;Check(!policy::Decide(e).eligible,"hp_above_maximum_rejected");
    e=Baseline();e.before.maximum=e.after.maximum=100000000;Check(!policy::Decide(e).eligible,"unbounded_maximum_rejected");
    e=Baseline();e.before.valid=false;Check(!policy::Decide(e).eligible,"failed_before_read_rejected");
    e=Baseline();e.after.valid=false;Check(!policy::Decide(e).eligible,"failed_after_read_rejected");
    e=Baseline();e.hitData=0;Check(!policy::Decide(e).eligible,"null_hit_data_rejected");
    e=Baseline();e.hitReadable=false;Check(!policy::Decide(e).eligible,"unreadable_hit_identity_rejected");
    e=Baseline();e.attack=0;Check(!policy::Decide(e).eligible,"zero_attack_id_rejected");
    e=Baseline();e.domain=2;Check(!policy::Decide(e).eligible,"non_direct_domain_rejected");
    e=Baseline();e.returnedNormally=false;Check(!policy::Decide(e).eligible,"native_exception_rejected");
    e=Baseline();e.ownerBefore.valid=false;Check(!policy::Decide(e).eligible,"missing_local_owner_rejected");
    e=Baseline();e.ownerAfter.player+=0x100;Check(!policy::Decide(e).eligible,"local_player_replaced");
    e=Baseline();++e.ownerAfter.playerHandle;Check(!policy::Decide(e).eligible,"local_player_handle_changed");
    e=Baseline();e.ownerBefore.body=0x500000;e.ownerBefore.bodyHandle=0x555;e.ownerAfter=e.ownerBefore;e.attacker=e.ownerBefore.body;++e.ownerAfter.bodyHandle;
    Check(!policy::Decide(e).eligible,"controlled_body_handle_changed");
    Check(policy::ForwardLegacy(false)&&!policy::ForwardLegacy(true),"legacy_owner_switch_policy");

    // Exercise the actual public export, not just the pure policy helper.
    observer::captureTestNotifications=true;observer::testNotifications=0;
    const bool wasActive=observer::active.exchange(true);const bool wasNotice=observer::legacyNotice.exchange(false);
    EldenNR_ResolveDirectHitV1(0x100000,100,0,0,123);
    EldenNR_ResolveDirectHitV1(0x100000,100,0,0,124);
    Check(observer::testNotifications==0&&observer::legacyNotice.load(),"actual_export_noop_after_observer_active");
    observer::active.store(false);EldenNR_ResolveDirectHitV1(0x100000,100,0,0,125);
    Check(observer::testNotifications==1,"actual_export_retained_when_observer_inactive");

    // The wrappers always call the game address, whether its entry is already
    // hooked by a provider or is hooked later. Neither wrapper consumes queues.
    const auto savedOwned=observer::originalOwned,savedDirect=observer::originalDirect;
    observer::originalOwned=&GameEntry;observer::originalDirect=&GameEntry;
    entryRoute=&GameBody;gameCalls=providerCalls=0;observer::Owned(10,20,30);
    Check(gameCalls==1&&providerCalls==0&&seenModule==10&&seenAttacker==20&&seenHit==30,"observer_without_provider_forwards_once");
    entryRoute=&ProviderBody;gameCalls=providerCalls=0;observer::Owned(11,21,31);
    Check(gameCalls==1&&providerCalls==1&&seenModule==11&&seenAttacker==21&&seenHit==31,"observer_then_provider_entry_chain");
    gameCalls=providerCalls=0;observer::Direct(12,22,32);
    Check(gameCalls==1&&providerCalls==1&&seenModule==12&&seenAttacker==22&&seenHit==32,"provider_then_observer_entry_chain");
    observer::originalOwned=&Raises;observer::active.store(true);const auto notificationsBefore=observer::testNotifications;
    Check(ExceptionPropagates()&&observer::testNotifications==notificationsBefore,"native_seh_propagates_without_notification");
    observer::active.store(false);observer::originalOwned=savedOwned;observer::originalDirect=savedDirect;

    // Real VirtualProtect/CAS helpers reject a foreign owner and restore the
    // page protection. Atomic tail replacement leaves adjacent bytes untouched.
    auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    Check(page!=nullptr,"patch_fixture_allocation");
    if(page){
        const Address slot=reinterpret_cast<Address>(page),tailAddress=slot+128;
        *reinterpret_cast<Address*>(page)=0x12345000;
        std::memcpy(page+128,resolve_observer_abi::TailBytes.data(),8);
        DWORD old{};const bool readonly=VirtualProtect(page,4096,PAGE_READONLY,&old)!=FALSE;Check(readonly,"fixture_read_only_page");
        auto result=observer::ComparePointer(slot,0x12345000,0x23456000);MEMORY_BASIC_INFORMATION memory{};
        VirtualQuery(page,&memory,sizeof memory);
        Check(result.changed&&result.protectionRestored&&*reinterpret_cast<Address*>(page)==0x23456000&&memory.Protect==PAGE_READONLY,"slot_cas_and_protection_restoration");
        result=observer::ComparePointer(slot,0x12345000,0x34567000);
        Check(!result.changed&&result.protectionRestored&&*reinterpret_cast<Address*>(page)==0x23456000,"slot_foreign_owner_not_overwritten");
        result=observer::ComparePointer(slot,0x23456000,0x12345000);
        Check(result.changed&&result.protectionRestored&&*reinterpret_cast<Address*>(page)==0x12345000,"slot_owner_scoped_rollback");
        auto replacement=resolve_observer_abi::TailBytes;replacement[1]^=0x12;
        result=observer::CompareTail(tailAddress,resolve_observer_abi::TailBytes,replacement);
        Check(result.changed&&result.protectionRestored&&!std::memcmp(page+128,replacement.data(),8)&&
              !std::memcmp(page+133,resolve_observer_abi::TailBytes.data()+5,3),"tail_cas_keeps_next_three_bytes");
        result=observer::CompareTail(tailAddress,resolve_observer_abi::TailBytes,resolve_observer_abi::TailBytes);
        Check(!result.changed&&result.protectionRestored&&!std::memcmp(page+128,replacement.data(),8),"tail_foreign_bytes_not_overwritten");
        result=observer::CompareTail(tailAddress,replacement,resolve_observer_abi::TailBytes);
        Check(result.changed&&result.protectionRestored&&!std::memcmp(page+128,resolve_observer_abi::TailBytes.data(),8),"tail_exact_owner_rollback");
        VirtualFree(page,0,MEM_RELEASE);
    }
    observer::active.store(wasActive);observer::legacyNotice.store(wasNotice);observer::captureTestNotifications=false;
    if(failures){std::printf("RESOLVE_HIT_OBSERVER_SELFTEST_FAIL|checks=%u|failed=%u\n",checks,failures);return 95;}
    std::printf("RESOLVE_HIT_OBSERVER_SELFTEST_PASS|checks=%u|local_and_controlled|zero_damage|invalid_snapshots|legacy_noop|both_load_orders|cas_rollback|native_seh\n",checks);return 0;
}
}
#endif
