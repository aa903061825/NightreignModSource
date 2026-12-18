#include "../src/lan_party_protocol.hpp"
#include "../src/lan_join_readiness.hpp"
#include <cstdio>
#include <cstdlib>
using namespace eldennr::lan;
int main() {
    unsigned checks=0;
    const auto check=[&](bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"FAIL %s\n",name);std::exit(1);}};
    ReadinessInput in{123,0,true,true,true,false};
    check(ReadinessFlags(in)==0,"first_join_needs_no_previous_lobby_scan");
    in.observedSelf=123;check(ReadinessFlags(in)==0,"existing_lobby_identity_retained");
    in.observedSelf=456;check(ReadinessFlags(in)&IdentityMismatch,"foreign_cached_account_blocked");
    in.observedSelf=0;in.liveSelf=0;check(ReadinessFlags(in)&UserUnavailable,"no_real_login_blocked");
    in.liveSelf=123;in.characterLoaded=false;check(ReadinessFlags(in)&CharacterLoading,"title_and_loading_blocked");
    in.characterLoaded=true;in.hooksReady=false;check(ReadinessFlags(in)&HooksUnavailable,"missing_native_route_blocked");
    in.hooksReady=true;in.backendMatches=false;check(ReadinessFlags(in)&ModeMismatch,"backend_path_guard_retained");
    in.backendMatches=true;in.recoveryPending=true;check(ReadinessFlags(in)&RecoveryBusy,"automatic_recovery_not_interrupted");
    Status s{};s.master=s.targetMaster=123;s.owner=s.targetOwner=456;s.self=789;s.phase=2;
    check(ConfirmedHall(s,true,true,true),"real_hall_party_needs_no_expedition");
    check(!ConfirmedHall(s,false,true,true),"transport_and_nrsc_peer_alone_not_success");
    check(!ConfirmedHall(s,true,false,true),"stale_shadow_peer_not_success");
    check(!ConfirmedHall(s,true,true,false),"previous_party_not_reused_for_new_request");
    s.targetExpedition=1;check(!ConfirmedHall(s,true,true,true),"expedition_request_cannot_be_hall_success");
    s.targetExpedition=0;s.expedition=1;check(!ConfirmedHall(s,true,true,true),"old_expedition_cannot_be_hall_success");
    s.expedition=0;s.phase=3;check(!ConfirmedHall(s,true,true,true),"loading_not_hall_success");
    s.phase=2;++s.owner;check(!ConfirmedHall(s,true,true,true),"new_owner_not_old_request_success");
    --s.owner;++s.master;check(!ConfirmedHall(s,true,true,true),"new_room_not_old_request_success");
    std::printf("LAN_JOIN_READINESS_PASS checks=%u gameplay=NOT_RUN\n",checks);
}
