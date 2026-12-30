#include "core.hpp"
using namespace revenantfix::internal;
namespace {
unsigned checks=0;
void Check(bool pass,const char* name){++checks;if(!pass){std::fprintf(stderr,"FAIL %s\n",name);std::exit(2);}}
PersistedReconnectIdentity Identity(){
  PersistedReconnectIdentity id{};id.master_lobby_id=0x186000000001001ull;
  id.lobby_id=0x186000000001002ull;id.host_steam_id=0x110000100001001ull;
  id.record_key=0x110000100001002ull;id.record_role=kBhrcRecordRoleSelf;
  id.generation=4;id.record_hash32=0xaabbccdd;return id;
}
uint64_t* __fastcall ParentSuccess(void*,uint64_t* out){*out=2;return out;}
}
int main(){
  g_config.enable_logging=false;
  const auto id=Identity(); const uint64_t hosts[]={id.host_steam_id};bool armed=false;
  BhrcStartupHostPreflightAttempt state{};
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,1000,1,false,&armed)&&armed,"background_arm");
  const auto old_nonce=state.request_nonce;
  Check(old_nonce!=0&&state.native_wait_started_ms==0,"background_not_ui_wait");
  Check(BhrcStartupResponseHasExpired(state,16001),"background_timeout");
  state.stage=BhrcStartupHostPreflightStage::TimedOut;
  Check(!PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,17000,1,false,&armed),"background_no_retry_storm");
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,17000,1,true,&armed)&&armed,"formal_retry_after_background_timeout");
  Check(state.request_nonce!=old_nonce&&state.request_nonce!=0,"formal_rotates_nonce");
  Check(state.native_wait_started_ms==17000&&state.title_request_epoch==1,"formal_owns_budget_and_ticket");
  const auto nonce=state.request_nonce;
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,31000,1,true,&armed)&&!armed,"same_request_poll_is_idempotent");
  Check(state.request_nonce==nonce&&state.native_wait_started_ms==17000,"poll_does_not_extend_timeout");
  Check(IsBhrcStartupNativeWaitActive(state,31999),"full_formal_window");
  Check(!IsBhrcStartupNativeWaitActive(state,32000),"bounded_formal_deadline");
  state.stage=BhrcStartupHostPreflightStage::TimedOut;
  Check(!PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,33000,1,true,&armed),"same_terminal_request_stays_terminal");
  NoteBhrcStartupTitleRequestResult(1); const auto epoch=SnapshotBhrcStartupTitleRequestEpoch();
  NoteBhrcStartupTitleRequestResult(1);NoteBhrcStartupTitleRequestResult(3);
  Check(SnapshotBhrcStartupTitleRequestEpoch()==epoch,"pending_and_failure_do_not_grant_ticket");
  g_config.enable_nrsc_steam_control=true;g_native_title_parent_online_gate=&ParentSuccess;
  uint64_t result=0;Check(HookNativeTitleParentOnlineGate(nullptr,&result)==&result&&result==2,"actual_parent_gate_success");
  Check(SnapshotBhrcStartupTitleRequestEpoch()!=epoch,"actual_parent_gate_grants_ticket");
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,33000,2,true,&armed)&&armed,"second_ui_attempt_restarts");
  const auto second=state.request_nonce;Check(second!=nonce,"second_request_distinct_nonce");
  state.stage=BhrcStartupHostPreflightStage::NotRunning;
  Check(!PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,34000,2,true,&armed),"not_running_same_ticket_blocked");
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,35000,3,true,&armed)&&armed,"not_running_new_ticket_allowed");
  g_bhrc_startup_host_preflight=state;
  Check(!BeginBhrcStartupNativeWait(second,"stale_fixture"),"stale_nonce_cannot_claim_new_wait");
  Check(BeginBhrcStartupNativeWait(state.request_nonce,"current_fixture"),"current_nonce_owns_wait");
  auto other=id;other.lobby_id++;other.generation++;
  Check(!PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,36000,3,true,&armed),"same_ticket_wrong_room_rejected");
  Check(state.persisted_expedition_lobby_id==id.lobby_id,"wrong_room_does_not_mutate");
  state.stage=BhrcStartupHostPreflightStage::TimedOut;
  Check(PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,37000,4,true,&armed)&&armed,"new_request_new_room_uses_new_identity");
  Check(state.persisted_expedition_lobby_id==other.lobby_id&&state.client_generation==other.generation,"new_room_identity_exact");
  Check(state.response_expedition_lobby_id==0&&state.authority_commit_seq==0,"old_authority_cleared");
  state.stage=BhrcStartupHostPreflightStage::AuthorizedLatched;
  const auto protected_nonce=state.request_nonce;
  Check(!PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,38000,5,true,&armed),"active_authority_cannot_retarget");
  Check(state.request_nonce==protected_nonce,"active_authority_preserved");
  state.stage=BhrcStartupHostPreflightStage::HandedOff;
  const auto handed_nonce=state.request_nonce;
  Check(!PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,39000,state.title_request_epoch,true,&armed),"handed_off_same_request_not_restarted");
  Check(!PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,39000,5,false,&armed)&&state.request_nonce==handed_nonce,"handed_off_background_not_restarted");
  Check(PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,39000,5,true,&armed)&&armed,"handed_off_new_request_restarts");
  Check(state.request_nonce!=handed_nonce&&state.stage==BhrcStartupHostPreflightStage::Pending&&state.native_wait_started_ms==39000,"handed_off_restart_full_window");
  const auto formal_nonce=state.request_nonce;
  Check(PrepareBhrcStartupPreflightAttempt(state,other,hosts,1,40000,6,true,&armed)&&!armed,"formal_pending_new_ticket_not_churned");
  Check(state.request_nonce==formal_nonce&&state.title_request_epoch==6&&state.native_wait_started_ms==39000,"formal_pending_adopts_ticket_without_extension");
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,40500,7,true,&armed)&&armed&&state.persisted_expedition_lobby_id==id.lobby_id,"formal_pending_other_identity_replaced");
  const auto window_nonce=state.request_nonce;
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,40500+kBhrcStartupHostResponseTimeoutMs,8,true,&armed)&&armed&&state.request_nonce!=window_nonce,"expired_formal_pending_replaced");
  state.stage=BhrcStartupHostPreflightStage::AuthorizedLatched;
  const auto latched_nonce=state.request_nonce;const auto latched_wait=state.native_wait_started_ms;
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,60000,9,true,&armed)&&!armed,"latched_same_identity_new_ticket_kept");
  Check(state.request_nonce==latched_nonce&&state.title_request_epoch==9&&state.native_wait_started_ms==latched_wait,"latched_adopts_ticket_only");
  state={};Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,1000,1,false,&armed),"fresh_pending_setup");
  const auto background_nonce=state.request_nonce;
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,15900,6,true,&armed)&&armed,"late_ui_retires_background_attempt");
  Check(state.request_nonce!=background_nonce&&!BhrcStartupResponseHasExpired(state,17000),"late_ui_full_budget");
  state.armed_ms=1000;state.native_wait_started_ms=15900;
  Check(!BhrcStartupResponseHasExpired(state,17000),"timeout_uses_ui_not_old_background_clock");
  Check(BhrcStartupResponseHasExpired(state,30900),"ui_clock_still_bounded");
  state.armed_ms=0xfffffff0u;state.native_wait_started_ms=0xfffffff0u;
  Check(IsBhrcStartupNativeWaitActive(state,0x20u),"clock_wrap_supported");
  const auto now=GetTickCount();state.armed_ms=now-16000;state.native_wait_started_ms=now-10;
  g_bhrc_startup_host_preflight=state;g_bhrc_expedition_probe={};g_nrsc_steam_control_state={};
  AdvanceBhrcStartupHostPreflight();
  Check(SnapshotBhrcStartupHostPreflight().stage==BhrcStartupHostPreflightStage::Pending,"production_advance_keeps_fresh_ui_wait");
  state.native_wait_started_ms=now-16000;g_bhrc_startup_host_preflight=state;
  AdvanceBhrcStartupHostPreflight();
  Check(SnapshotBhrcStartupHostPreflight().stage==BhrcStartupHostPreflightStage::TimedOut,"production_advance_expires_ui_wait");
  state.stage=BhrcStartupHostPreflightStage::RunningConfirmed;state.title_request_epoch=6;state.authority_commit_seq=99;
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,41000,7,true,&armed)&&!armed,"verified_background_response_adopted");
  Check(state.authority_commit_seq==99&&state.native_wait_started_ms==41000,"verified_authority_not_fabricated_or_discarded");
  auto invalid=id;invalid.record_key=invalid.host_steam_id;
  Check(!PrepareBhrcStartupPreflightAttempt(state,invalid,hosts,1,42000,8,true,&armed),"self_host_invalid_identity_rejected");
  // When the parent gate never fires, the descriptor poll gap marks the request edge.
  g_bhrc_startup_title_last_poll_ms=0;
  const auto poll_epoch=SnapshotBhrcStartupTitleRequestEpoch();
  Check(NoteBhrcStartupTitleDescriptorPoll(50000)&&SnapshotBhrcStartupTitleRequestEpoch()!=poll_epoch,"first_descriptor_poll_is_request");
  const auto polled_epoch=SnapshotBhrcStartupTitleRequestEpoch();
  Check(!NoteBhrcStartupTitleDescriptorPoll(50016)&&!NoteBhrcStartupTitleDescriptorPoll(51900),"continuous_polling_no_edge");
  Check(SnapshotBhrcStartupTitleRequestEpoch()==polled_epoch,"continuous_polling_same_request");
  Check(NoteBhrcStartupTitleDescriptorPoll(51900+kBhrcStartupTitleRequestGapMs)&&SnapshotBhrcStartupTitleRequestEpoch()!=polled_epoch,"quiet_gap_is_new_request");
  g_bhrc_startup_title_last_poll_ms=static_cast<LONG>(0xfffffff0u);
  Check(!NoteBhrcStartupTitleDescriptorPoll(0x10u),"poll_gap_clock_wrap");
  // Startup reconnect handed off, then the player returns to title in the same process.
  state={};
  Check(PrepareBhrcStartupPreflightAttempt(state,id,hosts,1,60000,SnapshotBhrcStartupTitleRequestEpoch(),true,&armed)&&armed,"startup_formal_request");
  state.stage=BhrcStartupHostPreflightStage::HandedOff;
  auto next_id=id;next_id.generation++;next_id.record_hash32^=0x1234u;
  Check(!PrepareBhrcStartupPreflightAttempt(state,next_id,hosts,1,300000,state.title_request_epoch,true,&armed),"handed_off_without_edge_blocked");
  Check(NoteBhrcStartupTitleDescriptorPoll(300000),"return_to_title_is_request_edge");
  Check(PrepareBhrcStartupPreflightAttempt(state,next_id,hosts,1,300000,SnapshotBhrcStartupTitleRequestEpoch(),true,&armed)&&armed,"return_to_title_rearms");
  Check(state.client_generation==next_id.generation&&state.stage==BhrcStartupHostPreflightStage::Pending,"return_to_title_uses_current_identity");
  // The handed-off expedition probe must not outlive its native session.
  BhrcExpeditionProbeAttempt old{};old.trigger=BhrcExpeditionProbeTrigger::StartupPreviousSession;
  old.stage=BhrcExpeditionProbeStage::HandedOff;old.request_nonce=0x0d61ca13u;
  old.master_lobby_id=id.master_lobby_id;old.expedition_lobby_id=id.lobby_id;old.host_steam_id=id.host_steam_id;
  old.record_key=id.record_key;old.client_generation=id.generation;old.identity_hash32=id.record_hash32;
  old.authority_commit_seq=2;old.manager_id=1;old.last_action_ms=GetTickCount();
  BhrcNativeExpeditionAuthorityState live{};live.valid=true;
  live.master_lobby_id=old.master_lobby_id;live.lobby_id=old.expedition_lobby_id;live.commit_seq=2;
  g_bhrc_expedition_probe=old;g_bhrc_native_expedition_authority=live;
  Check(!RetireBhrcEndedStartupHandoffProbe("fixture")&&g_bhrc_expedition_probe.request_nonce==old.request_nonce,"live_session_handoff_kept");
  g_bhrc_native_expedition_authority={};
  const auto arm_next=[&]{return ArmBhrcExpeditionProbe(BhrcExpeditionProbeTrigger::StartupPreviousSession,
      next_id.master_lobby_id,next_id.lobby_id,next_id.host_steam_id,next_id.record_key,
      next_id.generation,next_id.record_hash32,"fixture");};
  Check(!arm_next()&&g_bhrc_expedition_probe.request_nonce==old.request_nonce,"stale_handoff_blocks_next_identity");
  auto friend_probe=old;friend_probe.trigger=BhrcExpeditionProbeTrigger::FriendJoin;g_bhrc_expedition_probe=friend_probe;
  Check(!RetireBhrcEndedStartupHandoffProbe("fixture"),"friend_join_probe_not_retired");
  auto in_flight=old;in_flight.stage=BhrcExpeditionProbeStage::AuthorizedReturning;g_bhrc_expedition_probe=in_flight;
  Check(!RetireBhrcEndedStartupHandoffProbe("fixture"),"in_flight_authorization_not_retired");
  g_bhrc_expedition_probe=old;
  Check(RetireBhrcEndedStartupHandoffProbe("fixture")&&g_bhrc_expedition_probe.request_nonce==0&&
      g_bhrc_expedition_probe.trigger==BhrcExpeditionProbeTrigger::None,"ended_handoff_retired");
  Check(arm_next()&&g_bhrc_expedition_probe.client_generation==next_id.generation&&
      g_bhrc_expedition_probe.stage==BhrcExpeditionProbeStage::Armed,"next_identity_arms_after_retire");
  // Session end retires the handed-off probe at once (production teardown path),
  // so deferred intents and every later entry point see no stale owner.
  void* const manager=reinterpret_cast<void*>(static_cast<uintptr_t>(0x1000));
  auto ended=live;ended.native_manager=manager;ended.manager_id=1;
  auto other_session=ended;other_session.commit_seq=3;
  g_bhrc_expedition_probe=old;
  Check(!RetireBhrcEndedStartupHandoffProbe("fixture",&other_session)&&g_bhrc_expedition_probe.request_nonce==old.request_nonce,"other_session_teardown_kept");
  g_bhrc_native_expedition_authority=ended;
  Check(BhrcExpeditionProbeOwnsReconnect(),"stale_handoff_owns_reconnect");
  InvalidateNativeExpeditionEvidenceForManager(manager);
  Check(!g_bhrc_native_expedition_authority.valid&&g_bhrc_expedition_probe.request_nonce==0&&
      !BhrcExpeditionProbeOwnsReconnect(),"manager_teardown_retires_handoff");
  Check(arm_next()&&g_bhrc_expedition_probe.client_generation==next_id.generation,"teardown_then_next_identity_arms");
  g_bhrc_expedition_probe=friend_probe;g_bhrc_native_expedition_authority=ended;
  InvalidateNativeExpeditionEvidenceForManager(manager);
  Check(g_bhrc_expedition_probe.request_nonce==friend_probe.request_nonce&&
      g_bhrc_expedition_probe.trigger==BhrcExpeditionProbeTrigger::FriendJoin,"manager_teardown_keeps_friend_join");
  g_bhrc_expedition_probe=in_flight;g_bhrc_native_expedition_authority=ended;
  InvalidateNativeExpeditionEvidenceForManager(manager);
  Check(g_bhrc_expedition_probe.stage==BhrcExpeditionProbeStage::AuthorizedReturning,"manager_teardown_keeps_in_flight");
  // Host leaves through the menu: the guest keeps A while its own B is live.
  g_config.enable_nrsc_steam_control=true;
  const uint64_t depA=0x186000000002001ull,depB=0x186000000002002ull;
  const uint64_t depHost=0x110000100002001ull,depGuest=0x110000100002002ull;
  void* const depManager=reinterpret_cast<void*>(static_cast<uintptr_t>(0x2000));
  void* const depAManager=reinterpret_cast<void*>(static_cast<uintptr_t>(0x3000));
  BhrcHostDepartureLeaveFacts dep{};
  dep.leave_lobby_id=depA;dep.nrsc.master_lobby=depA;dep.nrsc.owner_steam_id=depHost;dep.nrsc.local_steam_id=depGuest;
  dep.authority.valid=true;dep.authority.commit_seq=2;dep.authority.master_lobby_id=depA;dep.authority.lobby_id=depB;
  dep.authority.owner_steam_id=depHost;dep.authority.local_steam_id=depGuest;
  dep.authority.native_manager=depManager;dep.authority.manager_id=3;
  dep.live_manager_id=3;dep.live_manager_state=2;dep.live_manager_lobby=depB;
  dep.steam_members_read=true;dep.local_in_expedition_b=true;dep.host_in_master_a=true;dep.host_in_expedition_b=false;
  const auto pass=[](const BhrcHostDepartureLeaveFacts& f,const char* reason){
    const char* got=EvaluateBhrcHostDepartureMasterLeave(f);return got!=nullptr&&std::strcmp(got,reason)==0;};
  Check(EvaluateBhrcHostDepartureMasterLeave(dep)==nullptr,"host_left_B_guest_holds_A");
  auto v=dep;v.host_in_expedition_b=true;v.host_in_master_a=false;
  Check(EvaluateBhrcHostDepartureMasterLeave(v)==nullptr,"host_left_A_guest_holds_A");
  v=dep;v.scope.depth=1;v.scope.manager=depAManager;v.scope.owned_lobby=depA;
  Check(EvaluateBhrcHostDepartureMasterLeave(v)==nullptr,"native_A_manager_retire_holds_A");
  v=dep;v.host_in_expedition_b=true;Check(pass(v,"host_still_present"),"guest_own_exit_passes");
  // NRSC already got "host left" while both member lists still name it.
  v.host_peer_lost=true;Check(EvaluateBhrcHostDepartureMasterLeave(v)==nullptr,"host_event_before_lists_holds_A");
  v.scope.depth=1;v.scope.manager=depManager;v.scope.owned_lobby=depA;
  Check(pass(v,"expedition_manager_leaving"),"host_event_own_B_exit_passes");
  v=dep;v.host_in_expedition_b=true;v.host_peer_lost=true;v.authority.valid=false;
  Check(pass(v,"no_expedition_for_master"),"host_event_after_quit_passes");
  v=dep;v.nrsc.owner_steam_id=depGuest;v.authority.owner_steam_id=depGuest;
  Check(pass(v,"local_is_master_owner"),"host_own_exit_passes");
  v=dep;v.leave_lobby_id=depB;Check(pass(v,"not_tracked_master"),"expedition_B_leave_not_held");
  v=dep;v.authority.valid=false;Check(pass(v,"no_expedition_for_master"),"no_expedition_passes");
  v=dep;v.authority.master_lobby_id=0x186000000002009ull;Check(pass(v,"no_expedition_for_master"),"other_master_passes");
  v=dep;v.authority.owner_steam_id=0x110000100002009ull;Check(pass(v,"authority_identity_mismatch"),"other_host_passes");
  v=dep;v.live_manager_state=3;Check(pass(v,"expedition_not_live"),"ending_expedition_passes");
  v=dep;v.live_manager_lobby=depA;Check(pass(v,"expedition_not_live"),"manager_other_lobby_passes");
  v=dep;v.scope.depth=1;v.scope.manager=depManager;v.scope.owned_lobby=depA;
  Check(pass(v,"expedition_manager_leaving"),"own_B_teardown_passes");
  v=dep;v.scope.depth=1;v.scope.manager=depAManager;v.scope.owned_lobby=depB;
  Check(pass(v,"expedition_manager_leaving"),"foreign_scope_passes");
  v=dep;v.steam_members_read=false;Check(pass(v,"expedition_members_unknown"),"unread_members_pass");
  v=dep;v.local_in_expedition_b=false;Check(pass(v,"expedition_members_unknown"),"local_outside_B_passes");
  g_config.enable_nrsc_steam_control=false;Check(pass(dep,"steam_control_disabled"),"disabled_passes");
  g_config.enable_nrsc_steam_control=true;
  // The hold closes with its expedition or when NRSC has left A; it never leaves A itself.
  BhrcHostDepartureHoldState hold{};hold.active=true;hold.master_lobby_id=depA;hold.expedition_lobby_id=depB;
  hold.departed_owner_steam_id=depHost;hold.local_steam_id=depGuest;hold.authority_commit_seq=2;
  hold.armed_tick_ms=GetTickCount64();hold.last_refresh_ms=hold.armed_tick_ms;
  g_bhrc_host_departure_hold=hold;g_bhrc_native_expedition_authority={};
  AdvanceBhrcHostDepartureHold();Check(!g_bhrc_host_departure_hold.active,"hold_closes_when_expedition_ends");
  g_bhrc_host_departure_hold=hold;g_bhrc_native_expedition_authority=dep.authority;g_nrsc_steam_control_state={};
  AdvanceBhrcHostDepartureHold();
  Check(!g_bhrc_host_departure_hold.active&&g_bhrc_native_expedition_authority.valid,"hold_closes_when_A_transport_gone");
  g_bhrc_native_expedition_authority={};
  // Title after a quit that left only B: the leftover A is left once, through NRSC.
  {
    BhrcTitleStaleMasterFacts tf{};
    tf.watch.armed=true;tf.watch.master_lobby_id=depA;tf.watch.expedition_lobby_id=depB;
    tf.watch.local_steam_id=depGuest;tf.watch.retired_tick_ms=1000;
    tf.nrsc.state=1;tf.nrsc.master_lobby=depA;tf.nrsc.owner_steam_id=depGuest;tf.nrsc.local_steam_id=depGuest;
    tf.leave_context_cached=true;tf.now_ms=1000+kBhrcTitleStaleMasterGraceMs;
    const auto keep=[](const BhrcTitleStaleMasterFacts& f,const char* reason){
      const char* got=EvaluateBhrcTitleStaleMasterRelease(f);return got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(EvaluateBhrcTitleStaleMasterRelease(tf)==nullptr,"title_stale_owner_released");
    auto t=tf;t.nrsc.owner_steam_id=depHost;Check(EvaluateBhrcTitleStaleMasterRelease(t)==nullptr,"title_stale_member_released");
    t=tf;t.watch.armed=false;Check(keep(t,"no_expedition_teardown"),"no_teardown_keeps_A");
    t=tf;t.nrsc.master_lobby=0;Check(keep(t,"master_not_held"),"already_left_A");
    t=tf;t.nrsc.master_lobby=0x186000000002009ull;Check(keep(t,"master_not_held"),"other_A_kept");
    t=tf;t.nrsc.local_steam_id=depHost;Check(keep(t,"identity_mismatch"),"other_account_kept");
    t=tf;t.expedition_authority_valid=true;Check(keep(t,"expedition_live"),"live_expedition_keeps_A");
    t=tf;t.expedition_probe_pending=true;Check(keep(t,"reconnect_in_progress"),"reconnect_probe_keeps_A");
    t=tf;t.now_ms=1000+kBhrcTitleStaleMasterGraceMs-1;Check(keep(t,"teardown_settling"),"native_A_leave_gets_grace");
    t=tf;t.now_ms=999;Check(keep(t,"teardown_settling"),"clock_before_teardown_kept");
    t=tf;t.leave_context_cached=false;Check(keep(t,"leave_context_missing"),"no_nrsc_context_kept");
    // LAN owner quitting to desktop (process gone 0.96 s after teardown) leaves A at once.
    const auto lan=[&](ULONGLONG at){auto x=tf;x.esl_backend=true;x.now_ms=at;return x;};
    t=lan(1000+670);Check(EvaluateBhrcTitleStaleMasterRelease(t)==nullptr,"lan_owner_leaves_A_without_grace");
    Check(IsBhrcTitleStaleMasterOwnerLeave(t),"lan_owner_leave_flagged");
    t=lan(999);Check(EvaluateBhrcTitleStaleMasterRelease(t)==nullptr,"lan_owner_clock_skew_still_leaves");
    t=lan(1000+670);t.nrsc.owner_steam_id=depHost;Check(keep(t,"teardown_settling"),"lan_member_keeps_grace");
    Check(!IsBhrcTitleStaleMasterOwnerLeave(t),"lan_member_not_owner_leave");
    t=lan(1000+670);t.nrsc.local_steam_id=0;Check(keep(t,"identity_mismatch"),"lan_no_local_id_kept");
    t=lan(1000+670);t.expedition_probe_pending=true;Check(keep(t,"reconnect_in_progress"),"lan_owner_reconnect_keeps_A");
    t=lan(1000+670);t.expedition_authority_valid=true;Check(keep(t,"expedition_live"),"lan_owner_live_expedition_keeps_A");
    t=lan(1000+670);t.leave_context_cached=false;Check(keep(t,"leave_context_missing"),"lan_owner_no_context_kept");
    t=tf;t.now_ms=1000+670;Check(keep(t,"teardown_settling"),"steam_owner_keeps_grace");
    g_config.enable_nrsc_steam_control=false;Check(keep(tf,"steam_control_disabled"),"disabled_keeps_A");
    g_config.enable_nrsc_steam_control=true;
  }
  {
    // LAN: "no" on the title prompt, round table loaded, launcher join of the
    // running expedition. The authorized return must stop owning A by then.
    BhrcExpeditionProbeAttempt p{};p.trigger=BhrcExpeditionProbeTrigger::StartupPreviousSession;
    p.stage=BhrcExpeditionProbeStage::AuthorizedReturning;p.request_nonce=0x4f817d5cu;p.join_call=0x308007524c661664ull;
    p.master_lobby_id=0x186000000000b03ull;p.expedition_lobby_id=0x186000000000b04ull;p.host_steam_id=0x110000100000a12ull;
    p.record_key=0x110000100000a11ull;p.client_generation=276;p.identity_hash32=0x10101234u;p.last_action_ms=GetTickCount();
    const uint32_t hall=0x0A000000u,field=0x3C2C2400u;
    Check(IsBhrcStartupReturnAbandonedInHall(p,hall,true),"declined_prompt_in_hall_abandoned");
    Check(IsBhrcStartupReturnAbandonedInHall(p,0x0A000100u,true),"other_roundtable_area_abandoned");
    Check(!IsBhrcStartupReturnAbandonedInHall(p,hall,false),"stale_character_without_new_world_kept");
    Check(!IsBhrcStartupReturnAbandonedInHall(p,kBhrcNoCharacterMap,true),"title_screen_kept");
    Check(!IsBhrcStartupReturnAbandonedInHall(p,field,true),"expedition_map_kept");
    auto q=p;q.stage=BhrcExpeditionProbeStage::HandedOff;Check(!IsBhrcStartupReturnAbandonedInHall(q,hall,true),"confirmed_handoff_kept");
    q=p;q.join_call=0;Check(!IsBhrcStartupReturnAbandonedInHall(q,hall,true),"already_released_kept");
    q=p;q.trigger=BhrcExpeditionProbeTrigger::FriendJoin;Check(!IsBhrcStartupReturnAbandonedInHall(q,hall,true),"friend_join_kept");
    q=p;q.stage=BhrcExpeditionProbeStage::AwaitingPeer;Check(!IsBhrcStartupReturnAbandonedInHall(q,hall,true),"pending_probe_left_to_its_timeout");
    // The release itself: latch to NotRunning, join ownership and probe gone, logged once.
    const auto latched=[&]{BhrcStartupHostPreflightAttempt s{};s.stage=BhrcStartupHostPreflightStage::AuthorizedLatched;
      s.request_nonce=0x74202f85u;s.host_steam_id=p.host_steam_id;s.master_lobby_id=p.master_lobby_id;
      s.persisted_expedition_lobby_id=p.expedition_lobby_id;s.record_key=p.record_key;s.client_generation=p.client_generation;
      s.identity_hash32=p.identity_hash32;s.native_wait_started_ms=1;return s;};
    g_bhrc_startup_host_preflight=latched();g_bhrc_expedition_probe=p;
    Check(!ReleaseBhrcStartupReturnIfAbandonedInHall(field,true)&&g_bhrc_expedition_probe.join_call==p.join_call,"field_release_refused");
    Check(ReleaseBhrcStartupReturnIfAbandonedInHall(hall,true),"hall_release_done");
    Check(g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::NotRunning,"release_unlatches_title_authority");
    Check(g_bhrc_expedition_probe.request_nonce==0&&g_bhrc_expedition_probe.join_call==0,"release_retires_probe");
    Check(!ReleaseBhrcStartupReturnIfAbandonedInHall(hall,true),"release_once");
    // Not latched yet (prompt never reached): ownership still goes.
    auto promoted=latched();promoted.stage=BhrcStartupHostPreflightStage::Promoted;
    g_bhrc_startup_host_preflight=promoted;g_bhrc_expedition_probe=p;
    Check(ReleaseBhrcStartupReturnIfAbandonedInHall(hall,true)&&g_bhrc_expedition_probe.request_nonce==0,"unlatched_return_released");
    Check(g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::Promoted,"unlatched_preflight_left_for_its_window");
    // After release a return to the title starts a fresh preflight, not the old ticket.
    g_bhrc_startup_host_preflight=latched();g_bhrc_expedition_probe=p;
    Check(ReleaseBhrcStartupReturnIfAbandonedInHall(hall,true),"hall_release_again");
    auto fresh=g_bhrc_startup_host_preflight;PersistedReconnectIdentity pid{};pid.master_lobby_id=p.master_lobby_id;
    pid.lobby_id=p.expedition_lobby_id;pid.host_steam_id=p.host_steam_id;pid.record_key=p.record_key;
    pid.record_role=kBhrcRecordRoleSelf;pid.generation=p.client_generation;pid.record_hash32=p.identity_hash32;
    const uint64_t phosts[]={p.host_steam_id};bool parmed=false;
    Check(PrepareBhrcStartupPreflightAttempt(fresh,pid,phosts,1,500000,fresh.title_request_epoch+1,true,&parmed)&&parmed&&
        fresh.stage==BhrcStartupHostPreflightStage::Pending&&fresh.request_nonce!=0x74202f85u,"title_after_release_rearms");
    // Without a game the tick reads no character: it watches, never releases.
    g_bhrc_startup_host_preflight=latched();g_bhrc_expedition_probe=p;
    ReleaseBhrcStartupReturnAbandonedInHall();ReleaseBhrcStartupReturnAbandonedInHall();
    Check(g_bhrc_expedition_probe.join_call==p.join_call&&
        g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::AuthorizedLatched,"tick_without_game_keeps_return");
    g_bhrc_startup_host_preflight={};g_bhrc_expedition_probe={};
  }
  {
    // Abandoned 深渊 run, title return to the old A/B
    // armed in the hall, NrscPeerLost released its join ownership, the player joined
    // the owner's new room; the 300 s rearm joined the old A again.
    const uint64_t oldA=0x0186000000000b05ull,oldB=0x0186000000000b06ull,newA=0x0186000000000b07ull;
    const uint64_t self=0x0110000100000a15ull,retHost=0x0110000100000a16ull,newOwner=0x0110000100000a17ull;
    BhrcExpeditionProbeAttempt p{};p.trigger=BhrcExpeditionProbeTrigger::StartupPreviousSession;
    p.stage=BhrcExpeditionProbeStage::AuthorizedReturning;p.request_nonce=0x47ea8a90u;p.join_call=0;
    p.master_lobby_id=oldA;p.expedition_lobby_id=oldB;p.host_steam_id=retHost;p.record_key=self;
    p.client_generation=136;p.identity_hash32=0xb8d0893cu;p.last_action_ms=GetTickCount();
    const uint32_t hall=0x0A000000u,field=0x3C2A2400u;
    const auto sup=[&](const BhrcExpeditionProbeAttempt& x,uint32_t map,uint64_t a,uint64_t owner,uint64_t local){
      return IsBhrcStartupReturnSupersededByOtherRoom(x,map,a,owner,local);};
    Check(sup(p,hall,newA,newOwner,self),"released_return_in_other_room_superseded");
    auto q=p;q.join_call=0x2d5d6756fc7021b4ull;Check(sup(q,hall,newA,newOwner,self),"owned_return_in_other_room_superseded");
    Check(sup(p,field,newA,newOwner,self),"other_room_in_expedition_superseded");
    Check(!sup(p,kBhrcNoCharacterMap,newA,newOwner,self),"title_screen_kept");
    Check(!sup(p,hall,oldA,newOwner,self)&&!sup(p,hall,oldA,self,self),"return_A_kept");
    Check(!sup(p,hall,oldB,newOwner,self),"return_B_kept");
    Check(!sup(p,hall,0,0,self),"no_room_kept");
    Check(!sup(p,hall,newA,self,self),"own_room_kept");
    Check(!sup(p,hall,newA,0,self)&&!sup(p,hall,newA,newOwner,0),"unknown_owner_or_self_kept");
    q=p;q.trigger=BhrcExpeditionProbeTrigger::FriendJoin;Check(!sup(q,hall,newA,newOwner,self),"friend_join_kept");
    q=p;q.request_nonce=0;Check(!sup(q,hall,newA,newOwner,self),"no_nonce_kept");
    const BhrcExpeditionProbeStage openStages[]={BhrcExpeditionProbeStage::Armed,BhrcExpeditionProbeStage::JoinRequested,
        BhrcExpeditionProbeStage::AwaitingPeer,BhrcExpeditionProbeStage::RequestSent,
        BhrcExpeditionProbeStage::StartingRequery,BhrcExpeditionProbeStage::HandedOff};
    for(const auto st:openStages){q=p;q.stage=st;Check(sup(q,hall,newA,newOwner,self),"open_stage_superseded");}
    const BhrcExpeditionProbeStage closedStages[]={BhrcExpeditionProbeStage::Idle,BhrcExpeditionProbeStage::OrdinaryLobby,
        BhrcExpeditionProbeStage::Rejected,BhrcExpeditionProbeStage::TimedOut,BhrcExpeditionProbeStage::Completed};
    for(const auto st:closedStages){q=p;q.stage=st;Check(!sup(q,hall,newA,newOwner,self),"closed_stage_kept");}
    // The release: probe, join ownership and a latched title authority go, logged once.
    const auto latched=[&]{BhrcStartupHostPreflightAttempt s{};s.stage=BhrcStartupHostPreflightStage::AuthorizedLatched;
      s.request_nonce=0x45b7a0ebu;s.host_steam_id=p.host_steam_id;s.master_lobby_id=p.master_lobby_id;
      s.persisted_expedition_lobby_id=p.expedition_lobby_id;s.record_key=p.record_key;s.client_generation=p.client_generation;
      s.identity_hash32=p.identity_hash32;s.native_wait_started_ms=1;return s;};
    auto notRunning=latched();notRunning.stage=BhrcStartupHostPreflightStage::NotRunning;
    g_bhrc_startup_host_preflight=notRunning;g_bhrc_expedition_probe=p;
    Check(!ReleaseBhrcStartupReturnIfSupersededByOtherRoom(hall,oldA,self,self,"fixture")&&
        g_bhrc_expedition_probe.request_nonce==p.request_nonce,"old_A_release_refused");
    Check(ReleaseBhrcStartupReturnIfSupersededByOtherRoom(hall,newA,newOwner,self,"fixture"),"other_room_release_done");
    Check(g_bhrc_expedition_probe.request_nonce==0&&g_bhrc_expedition_probe.stage==BhrcExpeditionProbeStage::Idle,
        "release_retires_probe");
    Check(g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::NotRunning,"not_running_preflight_kept");
    Check(!ReleaseBhrcStartupReturnIfSupersededByOtherRoom(hall,newA,newOwner,self,"fixture"),"release_once");
    q=p;q.join_call=0x2d5d6756fc7021b4ull;g_bhrc_startup_host_preflight=latched();g_bhrc_expedition_probe=q;
    Check(ReleaseBhrcStartupReturnIfSupersededByOtherRoom(hall,newA,newOwner,self,"fixture"),"latched_release_done");
    Check(g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::NotRunning,"release_unlatches_title_authority");
    Check(g_bhrc_expedition_probe.request_nonce==0&&g_bhrc_expedition_probe.join_call==0,"latched_release_retires_probe");
    auto promoted=latched();promoted.stage=BhrcStartupHostPreflightStage::Promoted;
    q=p;q.stage=BhrcExpeditionProbeStage::Armed;g_bhrc_startup_host_preflight=promoted;g_bhrc_expedition_probe=q;
    Check(ReleaseBhrcStartupReturnIfSupersededByOtherRoom(field,newA,newOwner,self,"fixture")&&
        g_bhrc_expedition_probe.request_nonce==0,"armed_rejoin_retired_before_master_join");
    Check(g_bhrc_startup_host_preflight.stage==BhrcStartupHostPreflightStage::Promoted,"unlatched_preflight_left_for_its_window");
    // Tick wrapper with NRSC on the new room: no game, so no character and no release.
    const auto savedNrsc=g_nrsc_steam_control_state;
    g_nrsc_steam_control_state.current_master_lobby_id=newA;g_nrsc_steam_control_state.owner_steam_id=newOwner;
    g_nrsc_steam_control_state.local_steam_id=self;
    g_bhrc_startup_host_preflight=notRunning;g_bhrc_expedition_probe=p;
    Check(!ReleaseBhrcStartupReturnSupersededByOtherRoom("fixture")&&
        g_bhrc_expedition_probe.request_nonce==p.request_nonce,"tick_without_game_keeps_return");
    g_nrsc_steam_control_state.current_master_lobby_id=oldA;g_nrsc_steam_control_state.owner_steam_id=self;
    Check(!ReleaseBhrcStartupReturnSupersededByOtherRoom("fixture")&&
        g_bhrc_expedition_probe.request_nonce==p.request_nonce,"tick_on_return_A_keeps_return");
    g_nrsc_steam_control_state=savedNrsc;
    g_bhrc_startup_host_preflight={};g_bhrc_expedition_probe={};
  }
  {
    // NRSC layout read by ReadBhrcNrscOwnershipSnapshot: ctx+0x30 -> control,
    // control+0x80 -> state (A at +0x120, owner +0x128, local +0x08),
    // control+0x88 -> peer vector {begin,end}.
    alignas(16) static uint8_t nrsc_state[0x200]{};
    alignas(16) static uint64_t peer_vector[2]{};
    alignas(16) static uint8_t control[0x100]{};
    alignas(16) static uint8_t context[0x40]{};
    static unsigned leave_calls=0;static uint64_t last_leave=0;
    *reinterpret_cast<uint64_t*>(control+0x80)=reinterpret_cast<uint64_t>(nrsc_state);
    *reinterpret_cast<uint64_t*>(control+0x88)=reinterpret_cast<uint64_t>(peer_vector);
    *reinterpret_cast<uint64_t*>(context+0x30)=reinterpret_cast<uint64_t>(control);
    const auto set_a=[&](uint64_t a,uint64_t owner){
      *reinterpret_cast<uint64_t*>(nrsc_state+0x120)=a;*reinterpret_cast<uint64_t*>(nrsc_state+0x128)=owner;
      *reinterpret_cast<uint64_t*>(nrsc_state+0x08)=depGuest;};
    g_nrsc_leave_lobby_detour=[](void*,void*,uint64_t lobby){
      ++leave_calls;last_leave=lobby;
      if(*reinterpret_cast<uint64_t*>(nrsc_state+0x120)==lobby){
        *reinterpret_cast<uint64_t*>(nrsc_state+0x120)=0;*reinterpret_cast<uint64_t*>(nrsc_state+0x128)=0;}};
    void* const mm=reinterpret_cast<void*>(static_cast<uintptr_t>(0x4000));
    BhrcNativeExpeditionAuthorityState retired=dep.authority;retired.owner_steam_id=depGuest;
    g_bhrc_native_expedition_authority={};g_bhrc_expedition_probe={};g_bhrc_title_stale_master={};
    g_bhrc_nrsc_leave_hook_context=nullptr;g_bhrc_nrsc_leave_matchmaking=nullptr;
    set_a(depA,depGuest);
    HookNrscLeaveLobbyDetour(context,mm,depB);
    Check(leave_calls==1&&last_leave==depB&&g_bhrc_nrsc_leave_hook_context==context&&
        g_bhrc_nrsc_leave_matchmaking==mm,"B_leave_caches_nrsc_context");
    // Native order: B teardown, then the A leave; nothing is left at the title.
    ArmBhrcTitleStaleMasterWatch(retired);
    Check(g_bhrc_title_stale_master.armed&&g_bhrc_title_stale_master.master_lobby_id==depA,"B_teardown_arms_watch");
    HookNrscLeaveLobbyDetour(context,mm,depA);
    Check(leave_calls==2&&!g_bhrc_title_stale_master.armed,"native_A_leave_disarms_watch");
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&leave_calls==2,"normal_quit_no_extra_leave");
    // Held / transport-only A: only B was left.
    set_a(depA,depGuest);ArmBhrcTitleStaleMasterWatch(retired);
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&g_bhrc_title_stale_master.armed&&leave_calls==2,
        "grace_keeps_watch");
    g_bhrc_title_stale_master.retired_tick_ms-=kBhrcTitleStaleMasterGraceMs;
    g_bhrc_expedition_probe.stage=BhrcExpeditionProbeStage::AwaitingPeer;
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&g_bhrc_title_stale_master.armed,"pending_probe_keeps_watch");
    g_bhrc_expedition_probe.stage=BhrcExpeditionProbeStage::AuthorizedReturning;
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&g_bhrc_title_stale_master.armed,"admission_keeps_watch");
    g_bhrc_expedition_probe={};
    Check(ReleaseBhrcTitleStaleMasterLobby("fixture")&&leave_calls==3&&last_leave==depA,"title_leaves_stale_A");
    Check(!g_bhrc_title_stale_master.armed&&*reinterpret_cast<uint64_t*>(nrsc_state+0x120)==0,"stale_A_left_once");
    Check(SnapshotNrscSteamControlState().current_master_lobby_id==0&&!IsLocalNrscHost(),"title_no_longer_A_host");
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&leave_calls==3,"release_is_one_shot");
    // A live expedition or another A retires the watch without leaving.
    set_a(depA,depGuest);ArmBhrcTitleStaleMasterWatch(retired);
    g_bhrc_title_stale_master.retired_tick_ms-=kBhrcTitleStaleMasterGraceMs;
    g_bhrc_native_expedition_authority=dep.authority;
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&!g_bhrc_title_stale_master.armed&&leave_calls==3,
        "live_expedition_disarms");
    g_bhrc_native_expedition_authority={};
    ArmBhrcTitleStaleMasterWatch(retired);g_bhrc_title_stale_master.retired_tick_ms-=kBhrcTitleStaleMasterGraceMs;
    set_a(0x186000000002009ull,depGuest);
    Check(!ReleaseBhrcTitleStaleMasterLobby("fixture")&&!g_bhrc_title_stale_master.armed&&leave_calls==3,
        "other_A_disarms");
    ArmBhrcTitleStaleMasterWatch(retired);DisarmBhrcTitleStaleMasterWatch(0,"fixture_join");
    Check(!g_bhrc_title_stale_master.armed,"explicit_join_disarms");
    BhrcNativeExpeditionAuthorityState no_b=retired;no_b.lobby_id=0;ArmBhrcTitleStaleMasterWatch(no_b);
    // the host drops out of A in a live run and re-enters: NRSC zeroes its mode on the
    // leave and sets only 0x1 on the way back, so the run bits are put back once.
    {
      auto& mode=*reinterpret_cast<uint64_t*>(nrsc_state);
      const auto original=g_nrsc_leave_lobby_detour;
      g_nrsc_leave_lobby_detour=[](void*,void*,uint64_t lobby){
        ++leave_calls;last_leave=lobby;
        if(*reinterpret_cast<uint64_t*>(nrsc_state+0x120)==lobby){
          *reinterpret_cast<uint64_t*>(nrsc_state)=0;
          *reinterpret_cast<uint64_t*>(nrsc_state+0x120)=0;*reinterpret_cast<uint64_t*>(nrsc_state+0x128)=0;}};
      // Same state behind the scan context the tick reads (ctx-0x78).
      alignas(16) static uint8_t scan[0x100]{};
      *reinterpret_cast<uint64_t*>(scan+0x100-0x78)=reinterpret_cast<uint64_t>(nrsc_state);
      const auto enter=[&](uint64_t a){mode|=1;set_a(a,depHost);};
      auto run=dep.authority;run.owner_steam_id=depGuest;  // this PC is the host
      const auto leave=[&](uint64_t before_mode,const BhrcNativeExpeditionAuthorityState& auth){
        g_bhrc_nrsc_mode_keep={};g_bhrc_title_stale_master={};
        g_bhrc_native_expedition_authority=auth;mode=before_mode;set_a(depA,depGuest);
        const unsigned calls=leave_calls;HookNrscLeaveLobbyDetour(context,mm,depA);
        g_nrsc_steam_control_state.scan_context=scan+0x100;
        return leave_calls==calls+1&&mode==0;};
      Check(leave(0x45,run)&&g_bhrc_nrsc_mode_keep.bits==0x44,"host_blip_keeps_run_bits");
      RestoreBhrcNrscModeAfterRejoin(run);Check(mode==0&&g_bhrc_nrsc_mode_keep.bits==0x44,"mode_waits_outside_A");
      enter(depA);Check(mode==1,"native_rejoin_sets_online_only");
      RestoreBhrcNrscModeAfterRejoin(run);Check(mode==0x45&&g_bhrc_nrsc_mode_keep.bits==0,"host_mode_back_after_rejoin");
      mode=0x5;RestoreBhrcNrscModeAfterRejoin(run);Check(mode==0x5,"mode_restore_is_one_shot");
      Check(leave(0x61,run)&&g_bhrc_nrsc_mode_keep.bits==0x60,"guest_blip_keeps_run_bits");
      enter(depA);RestoreBhrcNrscModeAfterRejoin(run);Check(mode==0x61,"guest_mode_back_without_host_bit");
      Check(leave(0x45,run),"blip_then_other_room");enter(0x186000000002009ull);
      RestoreBhrcNrscModeAfterRejoin(run);Check(mode==1,"other_room_mode_untouched");
      auto next=run;next.commit_seq=run.commit_seq+1;set_a(depA,depGuest);
      RestoreBhrcNrscModeAfterRejoin(next);Check(mode==1&&g_bhrc_nrsc_mode_keep.bits==0,"next_run_drops_kept_mode");
      Check(leave(0x45,BhrcNativeExpeditionAuthorityState{})&&g_bhrc_nrsc_mode_keep.bits==0,"menu_quit_keeps_nothing");
      Check(leave(0x5,run),"hall_bits");enter(depA);RestoreBhrcNrscModeAfterRejoin(run);
      Check(mode==0x5,"only_kept_bits_added");
      g_bhrc_nrsc_mode_keep={};g_bhrc_native_expedition_authority={};mode=0;
      g_nrsc_steam_control_state.scan_context=nullptr;g_nrsc_leave_lobby_detour=original;
      g_bhrc_title_stale_master={};
      ArmBhrcTitleStaleMasterWatch(no_b);
    }
    Check(!g_bhrc_title_stale_master.armed,"no_B_no_watch");
    g_nrsc_leave_lobby_detour=nullptr;g_bhrc_nrsc_leave_hook_context=nullptr;g_bhrc_nrsc_leave_matchmaking=nullptr;
    g_nrsc_steam_control_state={};
  }
  {
    BhrcHostBlipHostFacts h{};h.steam_control=true;h.native_host=true;h.native_b_live=true;
    h.missing_since_ms=1000;h.now_ms=1000+kBhrcHostBlipSettleMs;
    const auto rejoin=[](const BhrcHostBlipHostFacts& f,BhrcHostBlipHostAction want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcHostBlipRejoin(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(rejoin(h,BhrcHostBlipHostAction::JoinMasterA,"master_missing"),"blip_host_rejoins_A_first");
    auto x=h;x.in_expedition_b=true;Check(rejoin(x,BhrcHostBlipHostAction::JoinMasterA,"master_missing"),"blip_host_A_only_missing");
    x=h;x.in_master_a=true;Check(rejoin(x,BhrcHostBlipHostAction::JoinExpeditionB,"expedition_missing"),"blip_host_rejoins_B_after_A");
    x.in_expedition_b=true;Check(rejoin(x,BhrcHostBlipHostAction::None,"rooms_present"),"blip_host_in_both_rooms_idle");
    x=h;x.now_ms=h.missing_since_ms+kBhrcHostBlipSettleMs-1;Check(rejoin(x,BhrcHostBlipHostAction::Wait,"settling"),"blip_host_settles_first");
    x=h;x.join_attempts=1;x.last_join_ms=h.now_ms-1;Check(rejoin(x,BhrcHostBlipHostAction::Wait,"join_interval"),"blip_host_join_interval");
    x.last_join_ms=h.now_ms-kBhrcHostBlipJoinIntervalMs;Check(rejoin(x,BhrcHostBlipHostAction::JoinMasterA,"master_missing"),"blip_host_join_retry");
    x=h;x.join_attempts=kBhrcHostBlipMaxJoins;Check(rejoin(x,BhrcHostBlipHostAction::GaveUp,"join_attempts_exhausted"),"blip_host_join_cap");
    x=h;x.native_b_live=false;Check(rejoin(x,BhrcHostBlipHostAction::None,"expedition_not_live"),"menu_quit_host_no_rejoin");
    x=h;x.native_host=false;Check(rejoin(x,BhrcHostBlipHostAction::None,"not_native_host"),"guest_no_host_rejoin");
    x=h;x.steam_control=false;Check(rejoin(x,BhrcHostBlipHostAction::None,"steam_control_disabled"),"blip_host_steam_control_off");

    BhrcHostBlipGuestFacts g{};g.steam_control=true;g.native_guest=true;g.native_b_live=true;
    g.host_native_live=true;g.local_is_lobby_owner=true;g.host_is_member=true;g.now_ms=50000;
    const auto give=[](const BhrcHostBlipGuestFacts& f,bool want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcHostBlipOwnerReturn(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(give(g,true,"native_host_back"),"blip_guest_returns_room");
    auto y=g;y.host_is_member=false;Check(give(y,false,"host_not_member"),"blip_guest_waits_for_member");
    y=g;y.host_native_live=false;Check(give(y,false,"host_not_native_live"),"departed_host_keeps_new_owner");
    y=g;y.local_is_lobby_owner=false;Check(give(y,false,"not_room_owner"),"blip_guest_not_owner");
    y=g;y.transfer_attempts=1;y.last_transfer_ms=g.now_ms-1;Check(give(y,false,"transfer_interval"),"blip_guest_transfer_interval");
    y=g;y.transfer_attempts=kBhrcHostBlipMaxTransfers;Check(give(y,false,"transfer_attempts_exhausted"),"blip_guest_transfer_cap");

    const auto handover=[](bool control,bool live,ULONGLONG since,ULONGLONG now,const char* reason){
      const char* got=EvaluateBhrcHostBlipHandoverHold(control,live,since,now);
      return reason==nullptr?got==nullptr:got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(handover(true,true,0,1000,nullptr),"blip_handover_held_while_host_live");
    Check(handover(true,true,1000,1000+kBhrcHostBlipMaxHoldMs,nullptr),"blip_handover_held_to_limit");
    Check(handover(true,true,1000,1001+kBhrcHostBlipMaxHoldMs,"hold_expired"),"blip_handover_hold_bounded");
    Check(handover(true,false,1000,2000,"previous_owner_gone"),"departed_host_handover_proceeds");
    Check(handover(false,true,0,1000,"steam_control_disabled"),"blip_handover_steam_control_off");

    // : the host's own rejoin of A must not run the returning-member flow.
    BhrcLiveNativeHostFacts lh{};lh.authority_valid=true;lh.authority_owner=5;lh.authority_local=5;lh.local=5;lh.native_b_live=true;
    const auto host_gate=[](const BhrcLiveNativeHostFacts& f,bool want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcLiveNativeHost(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(host_gate(lh,true,"live_native_host"),"blip_live_host_keeps_world");
    auto q=lh;q.native_b_live=false;Check(host_gate(q,false,"expedition_not_live"),"quit_host_may_return");
    q=lh;q.authority_owner=6;Check(host_gate(q,false,"not_authority_owner"),"migrated_guest_may_return");
    q=lh;q.authority_local=6;Check(host_gate(q,false,"authority_not_local"),"foreign_authority_not_host");
    q=lh;q.local=0;Check(host_gate(q,false,"local_unknown"),"unknown_local_not_host");
    q=lh;q.authority_valid=false;Check(host_gate(q,false,"no_authority"),"restarted_host_may_return");

    // : a guest's Steam dropped it from A and B mid-run; it rejoins both.
    using HA=BhrcHostBlipHostAction;
    BhrcGuestBlipFacts gb{};gb.steam_control=true;gb.real_steam=true;gb.native_guest=true;gb.native_b_live=true;
    gb.host_native_live=true;gb.steam_logged_on=true;gb.missing_since_ms=1000;gb.now_ms=1000+kBhrcHostBlipSettleMs;
    const auto guest_rejoin=[](const BhrcGuestBlipFacts& f,HA want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcGuestBlipRejoin(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(guest_rejoin(gb,HA::JoinMasterA,"master_missing"),"guest_blip_rejoins_A_first");
    auto w=gb;w.in_master_a=true;Check(guest_rejoin(w,HA::JoinExpeditionB,"expedition_missing"),"guest_blip_rejoins_B_after_A");
    w.in_expedition_b=true;Check(guest_rejoin(w,HA::None,"rooms_present"),"guest_blip_in_both_rooms_idle");
    w=gb;w.in_expedition_b=true;Check(guest_rejoin(w,HA::JoinMasterA,"master_missing"),"guest_blip_A_only_missing");
    w=gb;w.now_ms=gb.missing_since_ms+kBhrcHostBlipSettleMs-1;Check(guest_rejoin(w,HA::Wait,"settling"),"guest_blip_settles_first");
    w=gb;w.steam_logged_on=false;w.join_attempts=kBhrcGuestBlipMaxJoins-1;
    Check(guest_rejoin(w,HA::Wait,"steam_offline"),"guest_blip_waits_for_steam_logon");
    w=gb;w.join_attempts=1;w.last_join_ms=gb.now_ms-1;Check(guest_rejoin(w,HA::Wait,"join_interval"),"guest_blip_join_interval");
    w.last_join_ms=gb.now_ms-kBhrcGuestBlipJoinIntervalMs;Check(guest_rejoin(w,HA::JoinMasterA,"master_missing"),"guest_blip_join_retry");
    w=gb;w.join_attempts=kBhrcGuestBlipMaxJoins;Check(guest_rejoin(w,HA::GaveUp,"join_attempts_exhausted"),"guest_blip_join_cap");
    w=gb;w.host_native_live=false;Check(guest_rejoin(w,HA::None,"host_not_native_live"),"guest_blip_lost_host_left_to_return_flow");
    w=gb;w.native_b_live=false;Check(guest_rejoin(w,HA::None,"expedition_not_live"),"guest_blip_menu_quit_no_rejoin");
    w=gb;w.native_guest=false;Check(guest_rejoin(w,HA::None,"not_native_guest"),"guest_blip_host_uses_host_flow");
    w=gb;w.real_steam=false;Check(guest_rejoin(w,HA::None,"lan_backend"),"guest_blip_off_on_lan");
    w=gb;w.nrsc_other_room=true;Check(guest_rejoin(w,HA::None,"nrsc_in_other_room"),"guest_blip_other_room_untouched");
    w=gb;w.steam_control=false;Check(guest_rejoin(w,HA::None,"steam_control_disabled"),"guest_blip_steam_control_off");
    // NRSC kept the run's A: a refused A does not hold B back; without it, A first.
    w=gb;w.nrsc_holds_master=true;w.join_attempts=1;w.last_join_ms=gb.now_ms-kBhrcGuestBlipJoinIntervalMs;
    w.last_join_room=BhrcGuestBlipRoom::A;Check(guest_rejoin(w,HA::JoinExpeditionB,"expedition_missing_alternate"),"guest_blip_alternates_to_B");
    w.last_join_room=BhrcGuestBlipRoom::B;Check(guest_rejoin(w,HA::JoinMasterA,"master_missing"),"guest_blip_alternates_back_to_A");
    w.nrsc_holds_master=false;w.last_join_room=BhrcGuestBlipRoom::A;
    Check(guest_rejoin(w,HA::JoinMasterA,"master_missing"),"guest_blip_no_B_before_nrsc_has_A");

    // ...and that rejoin of its own A is not a returning member either.
    BhrcLiveNativeGuestFacts lg{};lg.authority_valid=true;lg.authority_owner=5;lg.authority_local=6;lg.local=6;
    lg.authority_master=0x186000000000a01ull;lg.entered_master=lg.authority_master;lg.native_b_live=true;lg.host_native_live=true;
    const auto guest_gate=[](const BhrcLiveNativeGuestFacts& f,bool want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcLiveNativeGuest(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(guest_gate(lg,true,"live_native_guest"),"guest_blip_rejoin_keeps_world");
    auto lgv=lg;lgv.entered_master=lg.authority_master+1;Check(guest_gate(lgv,false,"other_master"),"guest_other_room_join_not_blip");
    lgv=lg;lgv.native_b_live=false;Check(guest_gate(lgv,false,"expedition_not_live"),"quit_guest_may_return");
    lgv=lg;lgv.host_native_live=false;Check(guest_gate(lgv,false,"host_not_native_live"),"guest_lost_host_may_return");
    lgv=lg;lgv.authority_owner=6;Check(guest_gate(lgv,false,"not_native_guest"),"host_not_guest_gate");
    lgv=lg;lgv.authority_local=7;Check(guest_gate(lgv,false,"authority_not_local"),"foreign_authority_not_guest");
    lgv=lg;lgv.authority_valid=false;Check(guest_gate(lgv,false,"no_authority"),"restarted_guest_may_return");


    using MA=BhrcMasterOwnerAlignAction;
    BhrcMasterOwnerAlignFacts m{};m.local_is_a_owner=true;m.native_b_live=true;m.local=7;m.departed_owner=9;
    m.b_owner=8;m.b_owner_in_a=true;m.b_owner_native_live=true;m.now_ms=100000;
    const auto align=[](const BhrcMasterOwnerAlignFacts& f,MA want,const char* reason){
      const char* got=nullptr;return EvaluateBhrcMasterOwnerAlign(f,&got)==want&&got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(align(m,MA::TransferA,"b_owner_is_native_host"),"split_owner_hands_A_to_B_owner");
    auto z=m;z.b_owner=7;Check(align(z,MA::None,"aligned"),"same_successor_keeps_old_rebind");
    z=m;z.b_owner=9;Check(align(z,MA::WaitForB,"b_handover_pending"),"crash_waits_for_B_successor");
    z.wait_since_ms=m.now_ms-kBhrcOwnerAlignWaitForBMs;Check(align(z,MA::WaitForB,"b_handover_pending"),"B_wait_to_limit");
    z.wait_since_ms=m.now_ms-kBhrcOwnerAlignWaitForBMs-1;Check(align(z,MA::None,"b_handover_wait_expired"),"B_wait_bounded");
    z=m;z.departed_native_live=true;Check(align(z,MA::None,"departed_host_native_live"),"blip_keeps_own_hold");
    z=m;z.departed_owner=7;Check(align(z,MA::None,"no_departed_host"),"rebound_owner_untouched");
    z=m;z.departed_owner=0;Check(align(z,MA::None,"no_departed_host"),"no_authority_owner_untouched");
    z=m;z.local_is_a_owner=false;Check(align(z,MA::None,"not_a_owner"),"guest_never_transfers");
    z=m;z.native_b_live=false;Check(align(z,MA::None,"expedition_not_live"),"no_expedition_no_transfer");
    z=m;z.b_owner=0;Check(align(z,MA::None,"b_owner_unread"),"unread_B_keeps_old_rebind");
    z=m;z.b_owner_in_a=false;Check(align(z,MA::None,"b_owner_not_in_a"),"B_owner_outside_A_keeps_old_rebind");
    z=m;z.b_owner_native_live=false;Check(align(z,MA::None,"b_owner_not_native_live"),"dead_B_owner_not_chosen");
    z=m;z.transfer_attempts=1;z.last_transfer_ms=m.now_ms-1;Check(align(z,MA::WaitForB,"transfer_interval"),"transfer_interval_no_rebind");
    z.last_transfer_ms=m.now_ms-kBhrcOwnerAlignTransferIntervalMs;Check(align(z,MA::TransferA,"b_owner_is_native_host"),"transfer_retry");
    z=m;z.transfer_attempts=kBhrcOwnerAlignMaxTransfers;Check(align(z,MA::None,"transfer_attempts_exhausted"),"transfer_cap_falls_back");
    {
      // Production gate: nothing to do unless the authority still names the departed host.
      const auto saved_authority=g_bhrc_native_expedition_authority;const auto saved_control=g_nrsc_steam_control_state;
      g_nrsc_steam_control_state={};g_nrsc_steam_control_state.local_steam_id=7;
      BhrcNativeExpeditionAuthorityState a{};a.valid=true;a.commit_seq=3;a.master_lobby_id=0x186000000001001ull;
      a.lobby_id=0x186000000001002ull;a.owner_steam_id=7;a.local_steam_id=7;
      g_bhrc_native_expedition_authority=a;
      Check(!AlignBhrcMasterOwnerToExpeditionHost(a.master_lobby_id,7,nullptr),"align_gate_rebound_authority");
      Check(!AlignBhrcMasterOwnerToExpeditionHost(a.master_lobby_id,8,nullptr),"align_gate_not_A_owner");
      a.owner_steam_id=9;g_bhrc_native_expedition_authority=a;
      Check(!AlignBhrcMasterOwnerToExpeditionHost(a.master_lobby_id+1,7,nullptr),"align_gate_other_A");
      Check(!AlignBhrcMasterOwnerToExpeditionHost(a.master_lobby_id,7,nullptr),"align_offline_no_native_B_old_path");
      g_bhrc_native_expedition_authority=saved_authority;g_nrsc_steam_control_state=saved_control;g_bhrc_owner_align={};
    }

    const auto force=[](uint8_t original,bool authority,bool before,const char* reason){
      const char* got=EvaluateRewardAcquireForce(original,authority,before);
      return reason==nullptr?got==nullptr:got!=nullptr&&std::strcmp(got,reason)==0;};
    Check(force(0,true,false,nullptr),"reward_force_unknown_id");
    Check(force(0,true,true,"already_acquired"),"reward_no_force_taken_id");
    Check(force(1,true,false,"original_success"),"reward_original_success_kept");
    Check(force(0,false,false,"not_authority"),"reward_guest_not_forced");
    void* const man=reinterpret_cast<void*>(0x7ff000001000ull);
    void* const other_man=reinterpret_cast<void*>(0x7ff000002000ull);
    RememberNativeRewardAcquired(man,0x40000005u,1000);
    Check(WasRewardAcquiredNatively(man,0x40000005u,2000),"reward_ring_remembers");
    Check(!WasRewardAcquiredNatively(man,0x40000006u,2000),"reward_ring_other_id");
    Check(!WasRewardAcquiredNatively(other_man,0x40000005u,2000),"reward_ring_other_manager");
    Check(!WasRewardAcquiredNatively(man,0x40000005u,1001+kRewardAcquiredIdTtlMs),"reward_ring_expires");
    for(uint32_t i=0;i<kRewardAcquiredIdSlots;++i)RememberNativeRewardAcquired(other_man,0x40000100u+i,3000);
    Check(!WasRewardAcquiredNatively(man,0x40000005u,3000)&&WasRewardAcquiredNatively(other_man,0x40000100u,3000),
        "reward_ring_wraps");
  }
  std::printf("STARTUP_RETRY_PASS checks=%u production_functions=1 gameplay=NOT_TESTED\n",checks);
}
