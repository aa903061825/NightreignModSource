#pragma once
#ifdef NATIVE_SELFTEST
namespace optional_install_fixture {
struct Api {
 unsigned protectCalls{},writes{},publishes{},failAt{};bool zeroAddress{};
 bool Protect(UP address,std::size_t,DWORD,DWORD& previous,DWORD& error) noexcept {
  zeroAddress|=address==0;++protectCalls;previous=PAGE_EXECUTE_READ;
  if(protectCalls==failAt){error=ERROR_ACCESS_DENIED;return false;}return true;
 }
 void Write(UP address,const U8* bytes,std::size_t size) noexcept {++writes;memcpy(reinterpret_cast<void*>(address),bytes,size);}
 void Publish(UP,UP) noexcept {++publishes;}
};
}
int OptionalInstallFixtures(){
 using namespace abyss_core_install;unsigned checks=0;
 auto check=[&](bool ok,const char* label){++checks;if(!ok){printf("OPTIONAL_INSTALL_FIXTURE_FAIL|%s\n",label);std::abort();}};
 std::array<U8,16> first{},second{};std::vector<Patch> plan{{reinterpret_cast<UP>(first.data()),{1,2,3,4,5},{6,7,8,9,10}},{reinterpret_cast<UP>(second.data()),{11,12,13,14,15},{16,17,18,19,20}}};
 auto reset=[&](){memcpy(first.data(),plan[0].before.data(),plan[0].before.size());memcpy(second.data(),plan[1].before.data(),plan[1].before.size());};
 std::vector<DWORD> protections(plan.size());Failure failure{};
 reset();optional_install_fixture::Api success{};auto result=Commit(plan,0,0,0,protections,failure,success);
 check(result.committed&&result.protectionRestored&&success.writes==2&&!success.publishes&&!success.zeroAddress,"optional_owner_commits_without_vtable_access");
 check(memcmp(first.data(),plan[0].after.data(),plan[0].after.size())==0&&memcmp(second.data(),plan[1].after.data(),plan[1].after.size())==0,"only_prepared_owned_bytes_written");
 for(unsigned site=1;site<=2;++site){reset();optional_install_fixture::Api denied{};denied.failAt=site;
  result=Commit(plan,0,0,0,protections,failure,denied);
  check(!result.committed&&!result.bytesWritten&&!denied.writes&&!denied.publishes&&result.protectionRestored&&result.allBeforeStillMatch&&result.retryable,"protection_failure_writes_nothing_and_can_retry_same_plan");
  check(memcmp(first.data(),plan[0].before.data(),plan[0].before.size())==0&&memcmp(second.data(),plan[1].before.data(),plan[1].before.size())==0,"no_partial_success_before_all_pages_ready");
  optional_install_fixture::Api retry{};result=Commit(plan,0,0,0,protections,failure,retry);
  check(result.committed&&retry.writes==2&&!retry.publishes&&!retry.zeroAddress,"prepared_plan_reused_without_prepare_side_effects");
 }
 reset();optional_install_fixture::Api restore{};restore.failAt=3;result=Commit(plan,0,0,0,protections,failure,restore);
 check(result.committed&&result.bytesWritten&&!result.protectionRestored&&!result.retryable,"post_commit_restore_failure_never_replays_written_hooks");
 reset();first[0]^=1;optional_install_fixture::Api changed{};result=Commit(plan,0,0,0,protections,failure,changed);
 check(!result.committed&&!changed.protectCalls&&!changed.writes&&!changed.publishes,"changed_exact_prefix_rejected_before_protection");
 reset();optional_install_fixture::Api shape{};result=Commit(plan,0,0,1,protections,failure,shape);
 check(!result.committed&&!shape.protectCalls&&failure.kind==FailureKind::PatchShape,"vtable_target_without_vtable_slot_rejected");
 reset();auto shortPlan=plan;shortPlan[0].before.resize(4);shortPlan[0].after.resize(4);
 optional_install_fixture::Api shortPrefix{};result=Commit(shortPlan,0,0,0,protections,failure,shortPrefix);
 check(!result.committed&&!shortPrefix.protectCalls&&!shortPrefix.writes&&failure.kind==FailureKind::PatchShape,
  "shorter_than_native_jump_prefix_rejected_without_weakening_guard");
 printf("OPTIONAL_INSTALL_TRANSACTION_PASS|checks=%u|no_vtable|no_partial_bytes|all_pages_first|same_plan_retry|post_commit_no_replay|OWNED_MEMORY_NOT_GAMEPLAY\n",checks);return 0;
}
#endif
