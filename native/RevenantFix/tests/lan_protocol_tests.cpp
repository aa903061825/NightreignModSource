#include "../src/lan_party_protocol.hpp"
#include <cstdio>
#include <initializer_list>
#include <cstdlib>
using namespace eldennr::lan;
int main(){
 unsigned checks=0;auto test=[&](bool v,const char* n){++checks;if(!v){std::fprintf(stderr,"FAIL %s\n",n);std::exit(1);}};
 for(unsigned op=4;op<=7;++op){
   Request rule{};rule.operation=op;test(!ValidRequest(rule),"rule_id_required");
   rule.requestId=1;test(ValidRequest(rule),"rule_valid");
   test(Admission(rule,Status{})==InvalidRequest&&OpenAdmission(rule,Status{},true)==InvalidRequest,"rule_not_open_or_join");
   for(auto field:{&Request::master,&Request::owner,&Request::expedition,&Request::expectedSelf}){
     rule.*field=7;test(!ValidRequest(rule),"rule_no_identity");rule.*field=0;
   }
   rule.backend=Steam;test(!ValidRequest(rule),"rule_no_backend");rule.backend=0;
   rule.reserved=1;test(!ValidRequest(rule),"rule_no_reserved");
 }
 Request r{};test(sizeof(r)==128,"request_size");test(sizeof(Status)==264,"status_size");test(ValidRequest(r),"status_request");
 r.reserved=1;test(!ValidRequest(r),"reserved_rejected");r.reserved=0;r.bytes=127;test(!ValidRequest(r),"short_frame_rejected");r.bytes=128;
 char a[64]{},b[64]{};test(SameToken(a,b),"token_equal");b[63]=1;test(!SameToken(a,b),"token_last_byte");
 r.operation=2;r.requestId=10;r.master=0x0186000000001001ULL;r.owner=0x0110000100000002ULL;r.expectedSelf=0x0110000100000001ULL;r.backend=Esl;
 Status s{};s.ready=1;s.self=r.expectedSelf;s.backend=s.expectedBackend=Esl;
 test(Admission(r,s)==None,"fresh_join");s.ready=0;test(Admission(r,s)==NotReady,"unready_blocked");s.ready=1;
 s.backend=Steam;test(Admission(r,s)==BackendMismatch,"backend_mismatch");s.backend=Esl;
 s.self=r.owner;test(Admission(r,s)==StaleIdentity,"wrong_local_identity");s.self=r.expectedSelf;
 s.joinState=Requested;test(Admission(r,s)==Busy,"inflight_blocked");s.joinState=Idle;s.requestId=11;
 test(Admission(r,s)==RequestExpired,"older_request_blocked");s.requestId=0;s.nativeState=2;s.expedition=0x0186000000002001ULL;s.phase=4;
 test(Admission(r,s)==AlreadyInExpedition,"live_other_world_not_torn_down");s.phase=2;test(Admission(r,s)==None,"own_waiting_hall_not_treated_as_expedition");
 s.targetMaster=r.master;s.master=r.master;s.targetOwner=r.owner;s.owner=r.owner;s.targetExpedition=s.expedition;
 test(!Confirmed(s,false,true),"transport_without_peer_not_success");test(!Confirmed(s,true,false),"missing_native_descriptor_not_success");
 s.nativeState=1;test(!Confirmed(s,true,true),"loading_not_success");s.nativeState=2;test(Confirmed(s,true,true),"native_confirmation");
 ++s.owner;test(!Confirmed(s,true,true),"host_change_not_old_request_success");--s.owner;++s.expedition;
 test(!Confirmed(s,true,true),"wrong_expedition_not_success");r.version=2;test(!ValidRequest(r),"unknown_protocol_blocked");
 s.nativeState=2;s.master=123;s.expedition=456;RememberLiveExpedition(s,true);
 test(s.rememberedMaster==123&&s.rememberedExpedition==456,"joined_after_startup_is_remembered");
 s.master=0;s.expedition=0;RememberLiveExpedition(s,false);
 test(s.rememberedMaster==123&&s.rememberedExpedition==456,"disconnect_preserves_last_real_expedition");
 s.master=789;s.expedition=999;s.nativeState=1;RememberLiveExpedition(s,true);
 test(s.rememberedMaster==123,"loading_room_cannot_replace_rejoin_identity");
 s.nativeState=2;RememberLiveExpedition(s,true);test(s.rememberedMaster==789&&s.rememberedExpedition==999,"next_live_expedition_replaces_previous");
 Status g{};g.ready=1;g.self=0x0110000100000001ULL;g.backend=g.expectedBackend=Esl;
 Request q=InGameRequest(g,0x0186000000003001ULL,0x0110000100000002ULL,638000000000000000ULL);
 test(ValidRequest(q)&&Admission(q,g)==None,"in_game_invite_admitted");
 test(q.expectedSelf==g.self&&q.backend==Esl&&q.expedition==0&&q.reserved==0,"in_game_invite_uses_own_identity");
 g.requestId=638000000000000005ULL;q=InGameRequest(g,0x0186000000003001ULL,0x0110000100000002ULL,638000000000000000ULL);
 test(q.requestId==g.requestId+1&&Admission(q,g)==None,"in_game_invite_newer_than_launcher_request");
 q=InGameRequest(g,0x0186000000003001ULL,g.self,638000000000000009ULL);test(Admission(q,g)==StaleIdentity,"in_game_invite_to_own_room_refused");
 q=InGameRequest(g,0,0x0110000100000002ULL,638000000000000009ULL);test(Admission(q,g)==InvalidRequest,"in_game_invite_without_room_refused");
 g.self=0;q=InGameRequest(g,0x0186000000003001ULL,0x0110000100000002ULL,638000000000000009ULL);test(Admission(q,g)!=None,"in_game_invite_before_login_refused");
 g.self=0x0110000100000001ULL;g.joinState=TransportConnected;q=InGameRequest(g,0x0186000000003001ULL,0x0110000100000002ULL,638000000000000009ULL);
 test(Admission(q,g)==Busy,"in_game_invite_while_joining_refused");
 Status h{};h.ready=1;h.self=0x0110000100000001ULL;h.backend=h.expectedBackend=Esl;
 Request o{};o.operation=3;o.requestId=20;o.expectedSelf=h.self;o.backend=Esl;
 test(ValidRequest(o)&&OpenAdmission(o,h,true)==None,"open_at_roundtable");test(Admission(o,h)==InvalidRequest,"open_is_not_a_join");
 o.master=1;test(!ValidRequest(o),"open_names_no_room");o.master=0;
 h.master=0x0186000000004001ULL;test(OpenAdmission(o,h,true)==RoomAlreadyOpen,"open_with_room_refused");h.master=0;
 test(OpenAdmission(o,h,false)==NotAtRoundtable,"open_away_from_roundtable_refused");
 test(RoundtableMap(0x0A000000u)&&!RoundtableMap(0x0B000000u)&&!RoundtableMap(0x3C000000u)&&!RoundtableMap(0xFFFFFFFFu),"roundtable_is_m10_00");
 h.expedition=7;test(OpenAdmission(o,h,true)==AlreadyInExpedition,"open_in_expedition_refused");h.expedition=0;
 h.joinState=Requested;test(OpenAdmission(o,h,true)==Busy,"open_while_joining_refused");h.joinState=Idle;
 h.ready=0;test(OpenAdmission(o,h,true)==NotReady,"open_before_ready_refused");h.ready=1;
 o.expectedSelf=2;test(OpenAdmission(o,h,true)==StaleIdentity,"open_for_other_self_refused");
 // the launcher's own ask, open for a minute at a time, refused every accepted invitation.
 {const std::uint64_t room=0x0186000000003001ULL,host=0x0110000100000002ULL,second=10000000ULL,t0=639339437150049477ULL;
 Status w{};w.ready=1;w.self=0x0110000100000001ULL;w.backend=w.expectedBackend=Steam;w.targetMaster=room;w.targetOwner=host;w.requestId=t0;
 test(AcceptOver(w,true,room,host,t0+second)==Accept::Admit,"accept_with_nothing_open");
 w.joinState=TimedOut;test(AcceptOver(w,true,room,host,t0+61*second)==Accept::Admit,"accept_after_timeout");
 w.joinState=Queued;test(AcceptOver(w,true,room,host,t0)==Accept::Adopt,"accept_joins_queued_ask");
 w.joinState=Requested;test(AcceptOver(w,true,room,host,t0+3*second)==Accept::Adopt,"accept_joins_fresh_ask");
 test(AcceptOver(w,true,room,host,t0-second)==Accept::Adopt,"clock_step_back_is_fresh");
 test(AcceptOver(w,true,room,host,t0+10*second)==Accept::Replace,"accept_replaces_stuck_ask");
 test(AcceptOver(w,true,room+1,host,t0+second)==Accept::Replace,"accept_for_other_room_replaces_launcher_ask");
 test(AcceptOver(w,true,room,host+1,t0+second)==Accept::Replace,"accept_for_new_owner_replaces_launcher_ask");
 test(AcceptOver(w,false,room+1,host,t0+second)==Accept::Admit,"second_accept_for_other_room_still_waits");
 w.joinState=TransportConnected;test(AcceptOver(w,true,room,host,t0+40*second)==Accept::Adopt,"host_connected_never_asked_again");
 w.joinState=Requested;Request v=InGameRequest(w,room,host,t0+30*second);
 test(Admission(v,w)==Busy,"open_ask_still_blocks_plain_admission");w.joinState=Idle;test(Admission(v,w)==None,"replacing_accept_admitted");
 w.nativeState=2;w.phase=4;w.expedition=5;test(Admission(v,w)==AlreadyInExpedition,"replacing_accept_never_leaves_expedition");}
 std::printf("LAN_NATIVE_PROTOCOL_PASS checks=%u gameplay=NOT_RUN\n",checks);return 0;
}
