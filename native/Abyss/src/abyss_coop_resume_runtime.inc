static std::atomic<std::uint32_t> gCoopClientArmedToken{0},gCoopOpeningRetiredToken{0};
static std::uint64_t gCoopClientLobby=0,gCoopClientOwner=0;
static bool gCoopClientSawDay=false;
// The last proposal this member's own game stood in the hub with. A proposal that reaches a
// member still in the previous expedition (result screen, loading back) is followed from the
// hub, never from that world.: the owner re-picked 永夜 while a member loaded back;
// the old day flags counted as the new run's day, the hub-load carry spent its opening seed,
// and reaching the hub then dropped the new run as "returned" — the member left on 深夜5 with
// a golden seed and no level-up orbs.
static std::atomic<std::uint32_t> gCoopClientHubToken{0};
static bool CoopProposalReachable(const abyss_coop::State& s){
 return s.packet.stage==abyss_coop::Stage::Playing||gRunActive.load()||gCoopClientHubToken.load()==s.packet.token;
}
// Reconnect hold (abyss_coop::HoldForRejoin): the exit serial whose day was seen again,
// when the current hold began, and whether this poll holds (gates the hub settle too).
static std::uint32_t gCoopRejoinResumedSerial=0;static ULONGLONG gCoopRejoinHeldAt=0;static bool gCoopRejoinHeld=false;
// First hub sighting still waiting for the room pump to count the exit (abyss_coop::AwaitExitCount).
static ULONGLONG gCoopExitCountWaitAt=0;
static std::uint16_t gCoopLeaseSequence=1;
static void SetCoopAuthority(const abyss_coop::State& s){
 const bool imported=s.party.GetRole()==abyss_coop::Role::Client||s.packet.stage==abyss_coop::Stage::Playing;
 gFlags.SetLobbyAuthority(imported?2:s.party.Valid()?1:0);
}
// In someone else's room (Steam lobby member in the hub, native slot 2–6 out in the run).
// Only the owner picks the expedition; a member's own list hover is never a choice.
static bool PartyMemberNative(){
 return abyss_coop::runtime.Read().party.GetRole()==abyss_coop::Role::Client||gFlags.Identity().role>1;
}
// A member armed for the owner's live proposal keeps it until the owner retires it (Off, a new
// token, the hub after the run). Its own menus or a flickering room read do not.
static bool MemberHoldsProposal(){
 const auto s=abyss_coop::runtime.Read();const auto armed=gCoopClientArmedToken.load();
 return s.party.GetRole()==abyss_coop::Role::Client&&armed&&s.packet.token==armed&&
  s.packet.stage!=abyss_coop::Stage::Off&&!s.terminal&&!s.buildMismatch;
}
static bool ImportCoopClient(const abyss_coop::State& s){
 if(!s.party.Valid()||(!s.fresh&&!s.retained)||!s.packet.token)return false;
 SetCoopAuthority(s);if(!gFlags.Update())return false;if(++gCoopLeaseSequence==0)++gCoopLeaseSequence;
 return gFlags.ImportNetwork(s.party.lobby,s.party.owner,s.party.self,s.packet.token,gCoopLeaseSequence,s.packet.layers)&&gFlags.Permit(s.packet.token,false,true);
}
static void RefreshClientOpeningAuthorization(){
 const auto s=abyss_coop::runtime.Read();if(!s.party.Valid()||(!s.fresh&&!s.retained)||!s.packet.token||s.uncertain||s.suspended||s.terminal)return;
 if(s.party.GetRole()!=abyss_coop::Role::Client&&s.packet.stage!=abyss_coop::Stage::Playing)return;
 if(!CoopProposalReachable(s))return;
 if(ImportCoopClient(s))abyss_opening::runtime.BindSession(s.packet.token,abyss_curse::Tier(s.packet.layers,s.packet.curse));
}
// Real Steam lobby metadata lags, flickers and is replaced by the expedition
// lobby at departure. Peer receipts are awaited briefly, never required.
constexpr ULONGLONG kPeerGraceMs=4000;
static bool PeerGraceOver(){const auto at=gHostCommitAt.load();return at&&GetTickCount64()-at>=kPeerGraceMs;}
static bool CoopPeersReady(){
 const auto s=abyss_coop::runtime.Read();if(s.party.GetRole()==abyss_coop::Role::Client)return false;
 if(s.terminal||s.buildMismatch)return false;
 if(!s.party.Valid()){
  if(!gFlags.LocalHost()||!NativeSessionPermission())return false;
  // No Seamless, no room to wait for: a native party here never receives 永夜.
  if(!gSeamlessLoaded())return abyss_departure::runtime.nativeState.load()<2;
  return PeerGraceOver()||(!s.bridgeRoom&&!gCoopClientLobby&&abyss_departure::runtime.nativeState.load()<2);
 }
 if(s.party.count>1&&!s.uncertain&&!s.suspended&&s.fresh&&s.allAck&&s.packet.token==gHostSessionToken.load()&&s.packet.layers==gCommitLayers)return true;
 if(PeerGraceOver())return true;
 if(s.uncertain||s.suspended||s.party.count>1)return false;
 return s.allAck||(!s.packet.token&&s.party.count==1);
}
static bool NativeOpeningPending(){
 const auto s=abyss_coop::runtime.Read();
 return gHostSessionToken.load()||(s.packet.token&&s.packet.stage!=abyss_coop::Stage::Off&&!s.terminal);
}
static bool NativeOpeningReady(){
 if(!gPatcher.Applied()||!gSessionAllowed.load())return false;
 const auto s=abyss_coop::runtime.Read();
 if(s.buildMismatch||s.terminal)return false;
 const bool host=s.party.GetRole()!=abyss_coop::Role::Client;
 if(!(host&&PeerGraceOver())&&((s.party.Valid()&&(s.uncertain||s.suspended))||(!s.party.Valid()&&s.bridgeRoom)))return false;
 if(!host){
  bool mode=false;abyss::Layers layers{};std::uint32_t token=0;std::uint16_t sequence=0;
  return s.fresh&&s.packet.stage>=abyss_coop::Stage::Departing&&
   s.packet.token==gCoopClientArmedToken.load()&&s.packet.token==gRemoteSessionToken.load()&&s.packet.layers==gRuntimeLayers&&
   gFlags.ReadNetwork(mode,layers)&&mode&&layers==s.packet.layers&&
   gFlags.ReadSession(true,token,sequence)&&token==s.packet.token&&
   abyss_opening::runtime.BindSession(token,TierOf(layers));
 }
 if(s.party.Valid()&&s.party.count>1&&s.packet.stage<abyss_coop::Stage::Departing&&!PeerGraceOver())return false;
 return gArmingAttempted&&NativeSessionPermission()&&CoopPeersReady();
}
 static void NativeOpeningStarted(){
 const auto s=abyss_coop::runtime.Read();
   const auto token=s.party.GetRole()==abyss_coop::Role::Client?s.packet.token:gHostSessionToken.load();
   const auto now=GetTickCount64();
   const auto serial=abyss_departure::runtime.serial.load();
   if(abyss_presentation::runtime.NativeAccepted(token,serial,now))
    Log("ABYSS_NATIVE_PRESENTATION_ACCEPTED|token=%u|serial=%llu|native_accepted=1|settings_commit=0",token,static_cast<unsigned long long>(serial));
 abyss_coop::runtime.ObserveNativeStart(token);
 Log("ABYSS_COOP_NATIVE_START|role=%s|lobby=%llu|master=%llu|expedition=%llu|run=%llu|token=%u|applied_before_accept=1",abyss_coop::RoleName(s.party.GetRole()),s.party.lobby,s.packet.master,s.packet.expedition,s.packet.run,token);
}
// A member coming back into a running 永夜 expedition: RevenantFix's live native B is this run's
// B. Its world is generated during a load that still shows the hub flag (abyss_world_generation.h),
// so the run's PARAM tables stay in place while that load reads as "returned" or not yet armed.
static bool CoopResumeLive(const abyss_coop::State& s){
 if(!s.nativeLive||(!s.fresh&&!s.retained)||s.packet.stage!=abyss_coop::Stage::Playing||s.terminal||s.buildMismatch)return false;
 abyss_reconnect::Snapshot t{};
 return abyss_coop::runtime.TransportNow(t)&&abyss_coop::WorldGenerationProof(s.packet,false,t)==abyss_coop::WorldProof::NativeB;
}
// The PARAM tables back to vanilla, if they hold this session's rows. Restore() walks every table
// (VirtualQuery + directory compare); per poll on a member in a room without the owner's proposal
// that was the guest 4 Hz hitch. With nothing
// applied there is nothing to put back, and Apply revalidates the tables before it writes.
// Every real removal and every hold of a live run gets a line (first 60): the edge line in
// SuspendCoopClient stays silent from the second time on in one run.
static unsigned gRowsLogs=0;static ULONGLONG gRowsHeldAt=0;
static void LogRows(const char* op,const abyss_coop::State& s,ULONGLONG now,unsigned long long ms){
 if(gRowsLogs>=60)return;++gRowsLogs;
 Log("ABYSS_RUN_ROWS|op=%s|run_token=%u|token=%u|stage=%u|fresh=%u|retained=%u|native_live=%u|aged=%u|age_ms=%llu|terminal=%u|build_mismatch=%u|members=%d|ms=%llu",
  op,gRunKey.token,s.packet.token,unsigned(s.packet.stage),unsigned(s.fresh),unsigned(s.retained),unsigned(s.nativeLive),unsigned(s.agedNativeRun),
  now>=s.capturedAt?now-s.capturedAt:0ull,unsigned(s.terminal),unsigned(s.buildMismatch),s.party.count,ms);
}
static void RestoreSuspendedTables(){
 gAppliedLater=false;
 if(!gPatcher.Applied()){abyss_slow::NoteSuspend(false,0);return;}
 const double at=abyss_slow::NowMs();gPatcher.Restore();abyss_slow::NoteSuspend(true,abyss_slow::NowMs()-at);
}
// Suspend this member's 永夜 session (permission, N view). The PARAM tables go back to vanilla
// unless the world being loaded is this run's: resumeLive, or the world-generation hook put them
// in place moments ago (WorldGenerationHold).: a per-poll restore here gave the rejoiner
// vanilla red-skin counts.
// holdRunRows preserves existing rows only. It never re-arms or permits a suspended session.
static void SuspendCoopClient(const abyss_coop::State& s,bool resumeLive,ULONGLONG now,bool holdRunRows=false){
 gSessionAllowed=false;gFlags.ClearNetwork();gFlags.Permit(0,false,false);
 const bool keep=resumeLive||WorldGenerationHold(now)||holdRunRows;
 static int logged=-1;static std::uint32_t loggedToken=0;
 if(keep&&resumeLive&&gPatcher.Located()&&!gPatcher.Applied()){
  const bool later=gWorldGenerationLater.load();
  if(gPatcher.Apply(s.packet.layers,later))gAppliedLater=later;
 }
 if(logged!=int(keep)||loggedToken!=s.packet.token){logged=int(keep);loggedToken=s.packet.token;
  Log("ABYSS_COOP_CLIENT_TABLES|edge=%s|run=%llu|token=%u|resume_live=%u|world_generation_hold=%u|params=%u|session_suspended=1|rows_applied=%u|hold_run_rows=%u",
   keep?"kept":"restored",s.packet.run,s.packet.token,unsigned(resumeLive),unsigned(keep&&!resumeLive&&!holdRunRows),unsigned(keep&&gPatcher.Applied()),unsigned(gPatcher.Applied()),unsigned(holdRunRows));}
 if(holdRunRows){if(!gRowsHeldAt){gRowsHeldAt=now?now:1;LogRows("held",s,now,0);}}
 else gRowsHeldAt=0;
 if(keep)return;
 if(gPatcher.Applied())LogRows("off",s,now,0);
 RestoreSuspendedTables();
}
//  (four players on EasyTier relays): the game gave up a co-op departure
// after HeroSelect. Native B went away (RF MessageBoxParamDialog 506060, the matched players never
// connected) and everyone stood at the round table again. The run this game had started natively
// stayed retained like a B blink mid-run, so the owner followed its own dead proposal as a member
// until the game restarted, even in another room.
// Nothing was played yet (no day, unconfirmed). Back in the hub with RevenantFix's B gone, the
// expedition list coming up again (only the round table shows it) or 60 s end that departure.
// A run in play (Playing, a day seen) keeps the reconnect hold; without RF's live view (unbridged)
// every started run reads as retained until day 1, so nothing is decided then.
constexpr ULONGLONG kFailedDepartureMs=60000;
static ULONGLONG gDepartureLostAt=0;static std::uint32_t gDepartureLostToken=0,gDepartureLostList=0;
static bool DepartureLostAtHub(const abyss_coop::State& s,const abyss::ExpeditionObservation& o){
 if(!s.retained||s.fresh||s.nativeLive||s.terminal||s.buildMismatch||!s.packet.token||
    s.packet.stage==abyss_coop::Stage::Off||s.packet.stage>=abyss_coop::Stage::Playing||
    !abyss_coop::runtime.NativeStarted(s.packet.token))return false;
 if(!o.known||!o.hub||o.day1||o.day2||o.day3||gRun.confirmed||gCoopClientSawDay)return false;
 abyss_reconnect::Snapshot t{};
 return abyss_coop::runtime.TransportNow(t)&&!t.nativeLive&&t.self&&t.self==s.party.self;
}
static bool FailedDepartureWatched(){return gDepartureLostAt!=0;}
static bool RetireFailedDeparture(const abyss_coop::State& s,const abyss::ExpeditionObservation& o,ULONGLONG now){
 if(!DepartureLostAtHub(s,o)){
  if(gDepartureLostAt)Log("ABYSS_DEPARTURE_LOST|edge=cleared|token=%u|waited_ms=%llu|fresh=%u|retained=%u|native_live=%u|stage=%u|hub=%u|day=%u",
   gDepartureLostToken,now-gDepartureLostAt,unsigned(s.fresh),unsigned(s.retained),unsigned(s.nativeLive),unsigned(s.packet.stage),unsigned(o.known&&o.hub),unsigned(o.day1||o.day2||o.day3));
  gDepartureLostAt=0;gDepartureLostToken=0;return false;
 }
 const bool owner=s.party.self&&s.party.self==s.party.owner;const auto list=gSortieShownSerial.load();
 if(!gDepartureLostAt||gDepartureLostToken!=s.packet.token){
  gDepartureLostAt=now?now:1;gDepartureLostToken=s.packet.token;gDepartureLostList=list;
  Log("ABYSS_DEPARTURE_LOST|edge=watch|role=%s|token=%u|run=%llu|master=%llu|expedition=%llu|stage=%u|native_b=0|hub=1|day=0|limit_ms=%llu",
   owner?"owner":"member",s.packet.token,s.packet.run,s.packet.master,s.packet.expedition,unsigned(s.packet.stage),kFailedDepartureMs);
  return false;
 }
 const bool listed=list!=gDepartureLostList;const ULONGLONG waited=now-gDepartureLostAt;
 if(!listed&&waited<kFailedDepartureMs)return false;
 const auto token=s.packet.token;
 Log("ABYSS_DEPARTURE_FAILED|role=%s|token=%u|run=%llu|master=%llu|expedition=%llu|stage=%u|trigger=%s|waited_ms=%llu|run_active=%u|points_not_awarded=1",
  owner?"owner":"member",token,s.packet.run,s.packet.master,s.packet.expedition,unsigned(s.packet.stage),listed?"expedition_list":"timeout",waited,unsigned(gRun.active));
 // The owner's Disarm (RestoreAbyss) publishes Off to the room, so its members let go as well.
 abyss_coop::runtime.Block(token);
 if(gRun.active)RunSettle(false);
 RestoreAbyss("co-op departure failed before the run",owner);
 gRun={};gRunActive=false;gLastRunAbyss=false;gAwaitRestore=false;
 gRemoteSessionToken=0;gHostSessionToken=0;gCoopClientArmedToken=0;gCoopClientSawDay=false;gCoopClientLobby=gCoopClientOwner=0;
 gCoopRejoinResumedSerial=0;gCoopRejoinHeldAt=0;gCoopRejoinHeld=false;gCoopExitCountWaitAt=0;
 gDepartureLostAt=0;gDepartureLostToken=0;gDepartureFailedUi=true;
 gClient=!gFlags.LocalHost();
 return true;
}
static bool PollCoopClient(const abyss_coop::State& s,const abyss::ExpeditionObservation& o,ULONGLONG now){
 const bool follower=s.party.GetRole()==abyss_coop::Role::Client||s.packet.stage==abyss_coop::Stage::Playing||s.retained;
 gCoopRejoinHeld=false;
 // A member who left that room before its run began and now owns another room is nobody's
 // client.: the stale lobby kept the new owner on this path, so its own 出击 ran as a
 // member's (gClient) and the waiting screen never closed. A successor carries the same run.
 if(!follower&&gCoopClientLobby&&!gRun.active&&s.party.Valid()&&s.party.self==s.party.owner&&s.party.lobby!=gCoopClientLobby&&
    (!s.packet.token||s.packet.token!=gRemoteSessionToken.load())){
  Log("ABYSS_COOP_CLIENT_STALE_CLEARED|old_lobby=%llu|old_owner=%llu|new_lobby=%llu|self=%llu|token=%u|committed=%u",
   gCoopClientLobby,gCoopClientOwner,s.party.lobby,s.party.self,gRemoteSessionToken.load(),unsigned(gCommitted));
  if(const auto stale=gRemoteSessionToken.load())abyss_coop::runtime.Block(stale);
  if(!gCommitted)RestoreAbyss("left a co-op room as member and owns another",false);
  gRemoteSessionToken=0;gCoopClientArmedToken=0;gCoopClientSawDay=false;gCoopClientLobby=gCoopClientOwner=0;
  return false;
 }
 if(!follower&&!gCoopClientLobby)return false;
 if(o.known&&o.hub&&s.packet.token)gCoopClientHubToken=s.packet.token;
 const auto previous=gRemoteSessionToken.load()?gRemoteSessionToken.load():gHostSessionToken.load();
 const bool day=o.known&&!o.hub&&(o.day1||o.day2||o.day3);
 abyss_lord_follow::FollowOwnerLord(abyss_coop::runtime,Log,s,o);
 const bool returned=gCoopClientSawDay&&o.known&&o.hub;
 const bool allowed=abyss_coop::ClientAllowed(s,previous,gRun.confirmed);
 const bool changed=previous&&s.packet.token&&previous!=s.packet.token;
 // Only results observed by the active session count. A suspended load can
 // still show another session's flag bank.
 const bool ended=gRun.win||gRun.defeat;
 const bool mayRejoin=returned&&!gAwaitRestore&&!changed&&!ended;
 if(mayRejoin&&abyss_coop::HoldForRejoin(s,gRunKey.token,gHostSessionToken.load(),
   gRun.active&&gRun.confirmed,gCoopRejoinResumedSerial,gCoopRejoinHeldAt,now)){
  if(!gCoopRejoinHeldAt){gCoopRejoinHeldAt=now?now:1;
   Log("ABYSS_COOP_REJOIN_HOLD|edge=held|run=%llu|token=%u|exit=%u|owner=%llu|self=%llu|lobby=%llu|fresh=%u|retained=%u|native_live=%u|gap=%u|retry=%u|window_ms=%llu|settle_deferred=1|session_suspended=1",
    s.packet.run,s.packet.token,s.rejoinSerial,s.party.owner,s.party.self,s.party.lobby,unsigned(s.fresh),unsigned(s.retained),unsigned(s.nativeLive),unsigned(s.rejoinGap),unsigned(s.rejoinRetry),abyss_coop::RejoinLimit(s));}
  gCoopRejoinHeld=true;gCoopExitCountWaitAt=0;
  SuspendCoopClient(s,CoopResumeLive(s),now);return true;
 }
 if(!returned)gCoopExitCountWaitAt=0;
 else if(mayRejoin&&!gCoopRejoinHeldAt&&abyss_coop::AwaitExitCount(s,gRunKey.token,gHostSessionToken.load(),
   gRun.active&&gRun.confirmed,gCoopRejoinResumedSerial,gCoopExitCountWaitAt,now)){
  if(!gCoopExitCountWaitAt){gCoopExitCountWaitAt=now?now:1;
   Log("ABYSS_COOP_REJOIN_HOLD|edge=await_exit_count|run=%llu|token=%u|exit=%u|owner=%llu|self=%llu|lobby=%llu|fresh=%u|retained=%u|window_ms=%llu|settle_deferred=1|params_suspended=1",
    s.packet.run,s.packet.token,s.rejoinSerial,s.party.owner,s.party.self,s.party.lobby,unsigned(s.fresh),unsigned(s.retained),abyss_coop::ExitCountGraceMs);}
  gCoopRejoinHeld=true;
  SuspendCoopClient(s,CoopResumeLive(s),now);return true;
 }else if(gCoopExitCountWaitAt){
  Log("ABYSS_COOP_REJOIN_HOLD|edge=no_exit_counted|run=%llu|token=%u|exit=%u|waited_ms=%llu|stage=%u|terminal=%u|next=settle",
   s.packet.run,s.packet.token,s.rejoinSerial,now-gCoopExitCountWaitAt,unsigned(s.packet.stage),unsigned(s.terminal));
  gCoopExitCountWaitAt=0;
 }
 if(returned&&(gCoopRejoinHeldAt||s.rejoinSerial||s.rejoinGap)){
  const auto held=gCoopRejoinHeldAt?now-gCoopRejoinHeldAt:0;
  const char* why=ended||gAwaitRestore?"result":s.terminal||s.packet.stage==abyss_coop::Stage::Off?"terminal":
   changed||s.packet.token!=gRunKey.token?"changed_run":s.buildMismatch?"build_mismatch":
   !s.rejoinSerial||s.rejoinSerial==gCoopRejoinResumedSerial?"no_new_exit":
   !s.fresh&&!s.retained&&!s.rejoinGap?"no_matching_gap":held>=abyss_coop::RejoinLimit(s)?"timeout":"ineligible";
  Log("ABYSS_COOP_REJOIN_HOLD|edge=released|run=%llu|token=%u|exit=%u|held_ms=%llu|stage=%u|terminal=%u|owner=%llu|self=%llu|retry=%u|reason=%s|next=settle",
   s.packet.run,s.packet.token,s.rejoinSerial,held,unsigned(s.packet.stage),unsigned(s.terminal),s.party.owner,s.party.self,unsigned(s.rejoinRetry),why);
  gCoopRejoinHeldAt=0;
 }
 if(!returned&&!gAwaitRestore&&!changed&&!s.terminal&&!allowed){
  // Suspend permissions without settling, blocking, or destroying the run.
  // The rows are another matter: RunRowsStay (abyss_coop_v6.h).
  abyss_reconnect::Snapshot live{};const bool playing=RunInPlay(o)&&gPatcher.Applied();
  const bool bridged=playing&&abyss_coop::runtime.TransportNow(live);
  const bool hold=abyss_coop::RunRowsStay(gRunKey,s,previous,playing,bridged,live);
  SuspendCoopClient(s,false,now,hold);return true;
 }
 if(returned||gAwaitRestore||changed||s.terminal){
  if(previous)abyss_coop::runtime.Block(previous);
  if(gRun.active&&(returned||gAwaitRestore||changed||s.packet.stage==abyss_coop::Stage::Off))RunSettle(false);
  if(gRun.active&&s.packet.stage!=abyss_coop::Stage::Off&&!changed&&!returned&&!gAwaitRestore){
   // Unconfirmed loading has a fresh-pulse gate. It cannot authorize ordinary play.
   gSessionAllowed=false;gFlags.ClearNetwork();gFlags.Permit(0,false,false);RestoreSuspendedTables();return true;
  }
  RestoreAbyss(returned?"co-op expedition returned to hub":changed?"co-op new run":"co-op explicit off or unverified session",false);
  gRun={};gRunActive=false;gRemoteSessionToken=0;gHostSessionToken=0;gCoopClientArmedToken=0;gCoopClientSawDay=false;gCoopClientLobby=gCoopClientOwner=0;
  gCoopRejoinResumedSerial=0;gCoopRejoinHeldAt=0;gRowsHeldAt=0;return true;
 }
 if(gRowsHeldAt){LogRows("resumed",s,now,now-gRowsHeldAt);gRowsHeldAt=0;}
 if(!CoopProposalReachable(s)){
  // Neither armed nor acknowledged: the owner's native ready check waits for the hub.
  static std::uint32_t logged=0;
  if(logged!=s.packet.token){logged=s.packet.token;
   Log("ABYSS_COOP_CLIENT_AWAIT_HUB|token=%u|stage=%u|known=%u|hub=%u|day=%u|hub_token=%u|arm_deferred=1|opening_deferred=1",
    s.packet.token,unsigned(s.packet.stage),unsigned(o.known),unsigned(o.hub),unsigned(day),gCoopClientHubToken.load());}
  abyss_coop::runtime.Acknowledge(s.packet,false);
  SuspendCoopClient(s,false,now);return true;
 }
 gClient=true;gCoopClientLobby=s.party.lobby;gCoopClientOwner=s.party.owner;gRuntimeLayers=s.packet.layers;gArmedLayers=gRuntimeLayers;SetRuntimeCurse(s.packet.curse);
 const bool imported=ImportCoopClient(s);
 // Playing effects are independent of a previous failed/consumed item receipt.
 const bool opening=imported&&abyss_opening::runtime.enabled.load()&&
  (gRun.confirmed||s.packet.stage==abyss_coop::Stage::Playing||abyss_opening::runtime.BindSession(s.packet.token,abyss_curse::Tier(gRuntimeLayers,s.packet.curse)));
 gSessionAllowed=opening;if(opening)gRemoteSessionToken=s.packet.token;
 if(!gPatcher.Located()){if(gLocateKick)SetEvent(gLocateKick);}
 const bool later=gRun.active&&gRun.confirmed&&(o.known?(o.day2||o.day3):gAppliedLater);bool parameters=gPatcher.Applied();
 // Back in this run's live expedition before the flag bank imports: the tables do not wait for it.
 const bool resumeLive=!opening&&CoopResumeLive(s);
 if(gPatcher.Located()&&(opening?(!parameters||gAppliedLater!=later):(resumeLive&&!parameters))){parameters=gPatcher.Apply(gRuntimeLayers,later);if(parameters)gAppliedLater=later;
  // The co-op counterpart of the solo "period applied" line (that one never runs here).
  static std::uint32_t loggedToken=0;static int loggedPeriod=-1,loggedOk=-1;
  if(loggedToken!=s.packet.token||loggedPeriod!=int(later)||loggedOk!=int(parameters)){loggedToken=s.packet.token;loggedPeriod=int(later);loggedOk=int(parameters);
   Log("ABYSS_COOP_CLIENT_PERIOD|period=%s|token=%u|params=%u|opening=%u|resume_live=%u|day1=%u|day2=%u|day3=%u|known=%u",later?"day2+":"day1",s.packet.token,unsigned(parameters),unsigned(opening),unsigned(resumeLive),unsigned(o.day1),unsigned(o.day2),unsigned(o.day3),unsigned(o.known));}}
 const bool armed=opening&&parameters;abyss_coop::runtime.Acknowledge(s.packet,armed);
 if(armed)gWorldGenerationToken=0;
 if(gCoopClientArmedToken.exchange(armed?s.packet.token:0)!=(armed?s.packet.token:0)||s.resumed||s.successor)
  Log("ABYSS_COOP_CLIENT_ARM|steam=%llu|slot=%u|master=%llu|expedition=%llu|owner=%llu|run=%llu|token=%u|Lv=%d|import=%u|parameters=%u|ack=%u|resume=%u|successor=%u|heartbeat_retained=%u",s.party.self,gFlags.Identity().role,s.packet.master,s.packet.expedition,s.party.owner,s.packet.run,s.packet.token,abyss::DifficultyLevel(gRuntimeLayers),unsigned(imported),unsigned(parameters),unsigned(armed),unsigned(s.resumed),unsigned(s.successor),unsigned(s.retained));
 if(armed&&s.packet.stage>=abyss_coop::Stage::Departing&&abyss_coop::runtime.NativeStarted(s.packet.token)&&!gRun.active&&!gAwaitRestore)RunBegin();
 // Only this run's own day makes the next hub its return.
 if(day&&(gRun.active||s.packet.stage==abyss_coop::Stage::Playing))gCoopClientSawDay=true;
 if(day&&s.rejoinSerial&&s.rejoinSerial!=gCoopRejoinResumedSerial){
  gCoopRejoinResumedSerial=s.rejoinSerial;
  if(gCoopRejoinHeldAt)Log("ABYSS_COOP_REJOIN_HOLD|edge=resumed|run=%llu|token=%u|exit=%u|held_ms=%llu|parameters=%u|ack=%u",
   s.packet.run,s.packet.token,s.rejoinSerial,now-gCoopRejoinHeldAt,unsigned(parameters),unsigned(armed));
  gCoopRejoinHeldAt=0;
 }
 abyss_coop::runtime.ObserveGame(gRun.confirmed&&day);
 return true;
}
