#pragma once
#ifdef NATIVE_SELFTEST
namespace core_services_fixtures {
unsigned ticks{};
void __cdecl Tick(const eldennr_services::Frame* frame){
 if(!frame||frame->size!=sizeof(*frame))std::abort();++ticks;
 eldennr_services::ChoiceRequest request{};eldennr_services::ChoiceReceipt receipt{};
 if(core_services::CreateChoice(&request,&receipt))std::abort();
}
void __cdecl OtherTick(const eldennr_services::Frame*){}
void __cdecl FaultTick(const eldennr_services::Frame*){RaiseException(0xE0261013u,0,0,nullptr);}
DWORD WINAPI OtherThread(LPVOID){return core_services::ActiveLot(6999700u)?1u:0u;}
int RewriteFault(UP,UP){RaiseException(0xE0261014u,0,0,nullptr);return 1;}
}
int CoreServicesFixtures(){
 using namespace eldennr_services;using namespace core_services_fixtures;
 unsigned checks=0;auto require=[&](bool ok,const char* name){++checks;if(!ok){printf("CORE_SERVICES_FIXTURE_FAIL|%s\n",name);std::abort();}};
 const auto* api=EldenNR_CoreServicesV1(sizeof(Api),Revision);
 require(api&&api->capabilities==Capabilities&&api->effectApplyTarget==reinterpret_cast<UP>(&NativeAppliedEffectHook),"versioned_table_and_exact_gameplay_owner");
 require(api->abilityRemoved&&api->abilityRemoved(0,7500200u)==0,"removal_notice_rejects_non_local_player");
 require(!EldenNR_CoreServicesV1(sizeof(Api)-1,Revision)&&!EldenNR_CoreServicesV1(sizeof(Api),Revision+1),"abi_size_and_revision_fail_closed");
 Frame state{};require(api->snapshot(&state)&&!(state.flags&(Installed|Ready))&&!state.image,"uninstalled_core_snapshot_has_no_live_context");
 state.revision=0;require(!api->snapshot(&state)&&!api->snapshot(reinterpret_cast<Frame*>(1)),"invalid_snapshot_buffer_rejected");
 ChoiceRequest request{};ChoiceReceipt receipt{};
 require(!api->createChoice(&request,&receipt),"unbound_caller_cannot_create_reward");
 require(!api->bind(reinterpret_cast<Consumer*>(1)),"invalid_consumer_buffer_rejected");
 Consumer first{sizeof(Consumer),Revision,&Tick},other{sizeof(Consumer),Revision,&OtherTick};
 require(api->bind(&first)&&api->bind(&first)&&!api->bind(&other),"single_exact_pinned_callback_owner");
 const bool priorFault=faulted.load();core_services::Dispatch();require(ticks==1&&faulted.load()==priorFault,"existing_update_dispatch_only");
 require(!api->unbind(&OtherTick)&&api->unbind(&Tick),"only_registered_owner_can_unbind");
 core_services::Dispatch();require(ticks==1,"unbound_dispatch_has_no_callback_work");
 Consumer fault{sizeof(Consumer),Revision,&FaultTick};require(api->bind(&fault)!=0,"fault_fixture_registered");
 core_services::Dispatch();require(!core_services::consumer.load()&&faulted.load()==priorFault,"consumer_exception_never_faults_gameplay_core");
 request.lot=6999700u;request.packetLot=6999700u;core_services::activeRequest=&request;
 require(IsScopedRewardLot(request.lot)&&!IsLocalRewardLot(request.lot)&&!core_services::ActiveLot(request.lot+1),"external_capability_is_not_production_permission");
 HANDLE thread=CreateThread(nullptr,0,&OtherThread,nullptr,0,nullptr);require(thread!=nullptr,"tls_fixture_thread_created");
 const DWORD waited=WaitForSingleObject(thread,5000);DWORD exitCode{};const bool queried=GetExitCodeThread(thread,&exitCode)!=0;CloseHandle(thread);
 require(waited==WAIT_OBJECT_0&&queried&&exitCode==0,"external_capability_cannot_leak_across_threads");
 request.rewrite=&RewriteFault;require(core_services::Rewrite(1,1)==-1&&faulted.load()==priorFault,"packet_transform_exception_is_request_local");
 core_services::activeRequest=nullptr;
 require(!IsScopedRewardLot(request.lot),"capability_removed_after_scope");
 require(api->snapshot(&state)==0,"invalid_revision_still_rejected_after_fault");
 printf("CORE_SERVICES_BOUNDARY_PASS|checks=%u|absent_consumer_inert|abi_mismatch|tls_authorization|owner_unbind|isolated_callback_fault|no_game_process|NOT_GAMEPLAY\n",checks);return 0;
}
#endif
