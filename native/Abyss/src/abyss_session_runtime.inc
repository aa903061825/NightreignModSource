// session lease: called from render-side run polling, native revocation is immediate.
#include "abyss_session_fence.h"
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
static abyss_session_fence::RemoteFence gRemoteFence;
static std::atomic<std::uint32_t> gRemoteSessionToken{0};
static std::uint16_t gSessionSequence=1;
static ULONGLONG gSessionPulseAt=0,gSessionOwnerMissingAt=0,gSessionNetworkAt=0;
//  set while the owner is missing and nothing was applied; one table re-check when it returns.
static bool gOwnerMissingRecheck=false;
// The local player is unreadable for a whole native load. With a run under way that is the
// field or day-3 arena load: 15 s on a fast PC, 20–30 s on slow disks (one host lost
// 6 of 6 深渊 departures at the old 15 s and played plain 深夜 5). Params are restored the
// moment the owner vanishes; only the session teardown waits this long.
static constexpr ULONGLONG kOwnerMissingHubMs=15000,kOwnerMissingRunMs=120000;
static std::uintptr_t gSessionHostData=0;
static bool gSessionWasOutside=false;
#include "abyss_coop_runtime.inc"
// liveListState: the party mode (+0x19C8) of the expedition list this 确定 came from, -1 if unreadable.
// The tracked nativeState is only refreshed by a departure request, and bridgeRoom/gCoopClientLobby
// outlive the room they name. (two 2.7.0): a party run's 3, or a room already
//left, rejected every later solo 确定 with 「还没准备好」 until the game restarted. A list in solo
// mode (0) departs alone, so no room has to agree; the other modes keep the lobby requirement.
static bool BeginHostSessionFromUi(int liveListState){
    gBeginReject=0;
    const auto coop=abyss_coop::runtime.Read();SetCoopAuthority(coop);
    if(liveListState>=0&&liveListState<=3)abyss_departure::runtime.nativeState=liveListState;
    const int nativeState=abyss_departure::runtime.nativeState.load();
    const bool roomHint=coop.bridgeRoom||gCoopClientLobby||nativeState>=2;
    const bool soloList=liveListState==0;
    if(coop.party.GetRole()==abyss_coop::Role::Client||(!coop.party.Valid()&&roomHint&&!soloList)){
        Log("ABYSS_COOP_COMMIT_REJECT|role=%s|lobby=%llu|native_state=%d|live_list_state=%d|bridge_room=%llu|client_lobby=%llu|lobby_authority_required=1",
            abyss_coop::RoleName(coop.party.GetRole()),coop.party.lobby,nativeState,liveListState,coop.bridgeRoom,gCoopClientLobby);
        gBeginReject=coop.party.GetRole()==abyss_coop::Role::Client?1:2;return false;
    }
    if(!coop.party.Valid()&&roomHint)
        Log("ABYSS_COOP_STALE_ROOM_IGNORED|live_list_state=%d|native_state=%d|bridge_room=%llu|client_lobby=%llu|solo_departure=1",liveListState,nativeState,coop.bridgeRoom,gCoopClientLobby);
    gFlags.ClearNetwork(true);
    if(!gFlags.Update()||!gFlags.LocalHost()){gBeginReject=3;return false;}
    const auto identity=gFlags.Identity();std::uint32_t token=0;
    if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&token),sizeof(token),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0||!token){
        LARGE_INTEGER clock{};QueryPerformanceCounter(&clock);token=std::uint32_t(clock.QuadPart)^GetCurrentProcessId()^std::uint32_t(gCommitSerial+1);if(!token)token=1;
    }
    (void)gFlags.Permit(0,false,false);gSessionAllowed=false;gSessionRevoked=false;
    gHostSessionToken=token;gSessionHostData=identity.data;gSessionSequence=1;
    gSessionPulseAt=gSessionOwnerMissingAt=gSessionNetworkAt=0;gSessionWasOutside=false;
    gRemoteFence.Reset();gRemoteSessionToken=0;gFlags.SetSession(token,gSessionSequence);
    Log("ABYSS_SESSION_ARM|token=%u|slot=%u|volatile=1|ordinary_modes_default_off=1",token,identity.role);
    return true;
}
static void RevokeSessionNative(){
    if(abyss_coop::runtime.Read().party.GetRole()==abyss_coop::Role::Client)abyss_coop::runtime.Block(gRemoteSessionToken.load());
    abyss_coop::runtime.Disarm();gFlags.ClearNetwork(!gClient);
    abyss_departure::runtime.Cancel();
    // This runs before the original ordinary accepted callback. Restore the
    // shared PARAM transaction before it can draw ordinary expedition values.
    gHostSessionToken=0;gSessionAllowed=false;gSessionRevoked=true;gOrdinarySeparated=true;
    (void)gFlags.Permit(0,false,false);(void)gFlags.SetDiscovery(false);
    gPatcher.Restore();
    abyss_opening::runtime.RevokeSession();
    abyss_opening::runtime.Observe(true,false,0,true,true,false,true);
    if(gRewardContextApi)gRewardContextApi(std::uint32_t(abyss_reward_abi::ContextAction::Suspend),gSeedRunToken,0);
    Log("ABYSS_SESSION_REVOKE_NATIVE|ordinary_departure=1|native_setter_hook_added=0|parameters_restored=1");
}
static void ClearVolatileSession(){
    abyss_coop::runtime.Disarm();gFlags.ClearNetwork(!gClient);gCoopClientArmedToken=0;
    gHostSessionToken=0;gSessionAllowed=false;gSessionNetworkAt=0;
    gFlags.SetSession(0,0);(void)gFlags.Permit(0,false,false);
    gRemoteFence.Revoke();gRemoteSessionToken=0;gSessionWasOutside=false;gSessionHostData=0;
    abyss_opening::runtime.RevokeSession();
    abyss_opening::runtime.Observe(true,false,0,true,true,false,true);
    if(gRewardContextApi)gRewardContextApi(std::uint32_t(abyss_reward_abi::ContextAction::Suspend),gSeedRunToken,0);
}
static bool NativeSessionPermission(){
    const auto token=gHostSessionToken.load(std::memory_order_acquire);
    if(!token||!gSessionAllowed.load(std::memory_order_acquire)||!gFlags.LocalHost())return false;
    const auto intent=ReadEncounterCommit();
    if(!intent.valid||intent.token!=token)return false;
    std::uint32_t published=0;std::uint16_t sequence=0;bool mode=false;abyss::Layers layers{};
    const bool verified=gFlags.ReadSession(true,published,sequence)&&published==token&&gFlags.ReadNetwork(mode,layers)&&mode&&layers==intent.layers;
    // Runs again on the native thread before accepted(), not just on render polls.
    return verified&&abyss_opening::runtime.BindSession(token,TierOf(layers));
}
static bool RetainNativeSession(std::uintptr_t target){
    abyss_departure::Targets selected{};
    if(!target||!abyss_departure::ReadTargets(target,selected))return false;
    const auto coop=abyss_coop::runtime.Read();
    // Freshness of the host's lobby metadata flickers on real Steam; a known host token is enough
    // when this client armed for it or the host already sent it departing. A host who switched
    // back to 深夜 publishes no token, so the ready check stays ordinary.
    // A member's list opened after the owner departed holds more than [100]; 100 in it is enough.
    if(coop.party.GetRole()==abyss_coop::Role::Client)
        return abyss_departure::HasDeepNight(selected)&&coop.packet.token&&(coop.packet.token==gCoopClientArmedToken.load()||coop.packet.stage>=abyss_coop::Stage::Departing);
    if(gFlags.LocalHost())return abyss_departure::OnlyDeepNight(selected)&&abyss_departure::runtime.OwnsFlow()&&target==abyss_departure::runtime.dialog.load()&&NativeSessionPermission();
    // A client's original ready/accepted callback must not revoke the host's
    // fresh lease. Ordinary DeepNight has no lease and still fails closed.
    bool mode=false;abyss::Layers layers{};std::uint32_t token=0;std::uint16_t seq=0;
    return abyss_departure::HasDeepNight(selected)&&gFlags.Identity().role>1&&gSessionAllowed.load()&&gRemoteSessionToken.load()&&
        gFlags.ReadNetwork(mode,layers)&&mode&&gFlags.ReadSession(true,token,seq)&&token==gRemoteSessionToken.load();
}
static void TraceNativeFlow(const char* stage,std::uintptr_t target,bool keep){
    abyss_departure::Targets targets{};const bool valid=target&&abyss_departure::ReadTargets(target,targets);
    int state=-1;if(valid&&abyss_departure::HasDeepNight(targets)&&
        (!abyss_departure::Get(target+0x19C8,state)||state<0||state>3))state=-1;
    char ids[96]="-";if(valid&&targets.count){int n=0;ids[0]=0;
        for(int i=0;i<targets.count&&i<8&&n<int(sizeof ids)-12;++i)n+=snprintf(ids+n,sizeof ids-n,i?",%d":"%d",targets.ids[i]);}
    const auto id=gFlags.Identity();const auto coop=abyss_coop::runtime.Read();
    const auto role=coop.party.Valid()?abyss_coop::RoleName(coop.party.GetRole()):id.role==1?"solo_or_unknown":id.role>1?"client_slot_only":"unavailable";
    Log("ABYSS_NATIVE_FLOW|stage=%s|role=%s|slot=%u|pid=%lu|native_mode=%d|target=%d|target_count=%d|keep_session=%u|token=%u|confirm_calls=%u|accepted_callbacks=%u|native_ready_not_faked=1|ids=%s",stage,role,id.role,GetCurrentProcessId(),state,valid&&targets.count?targets.ids[0]:-1,valid?targets.count:-1,unsigned(keep),gHostSessionToken.load()?gHostSessionToken.load():gRemoteSessionToken.load(),abyss_departure::runtime.confirmCalls.load(),abyss_departure::runtime.acceptedCalls.load(),ids);
}
static void PollSessionPermission(const abyss::ExpeditionObservation& observation,ULONGLONG now){
    abyss_coop::runtime.ObserveGame(gRun.confirmed&&observation.known&&!observation.hub&&!gAwaitRestore);
    abyss_coop::runtime.ObserveExpedition(observation.known&&!observation.hub&&!observation.won&&!observation.lost&&
        (observation.day1||observation.day2||observation.day3));
    {   // The nightlord this game holds for the run it plays; the room owner publishes it (LordKey).
        abyss_native_lord::Pair lord{};const bool read=abyss_native_lord::Read(lord);
        const std::uint32_t token=gRun.active&&gRun.confirmed?(gHostSessionToken.load()?gHostSessionToken.load():gRemoteSessionToken.load()):0;
        abyss_coop::runtime.SetLocalLord(read&&abyss_native_lord::Valid(lord)?token:0,lord.lord,lord.everdark);
        // A run counts for repeat protection once it reaches its nightlord (day 3), like ChanceSetter's bossReached.
        static abyss_lord_repeat::Note lordNote{};abyss_lord_repeat::History recent=0;
        if(abyss_lord_repeat::Observe(lordNote,observation.known,observation.hub,observation.day3,read&&abyss_native_lord::Valid(lord),lord.lord,recent))
            SaveLordHistory(recent,lord.lord,lord.everdark);
    }
    const auto coop=abyss_coop::runtime.Read();SetCoopAuthority(coop);
    if(RetireFailedDeparture(coop,observation,now))return;
    if(PollCoopClient(coop,observation,now))return;
    gClient=!gFlags.LocalHost();
    if(gHostSessionToken.load())abyss_coop::runtime.Publish(gHostSessionToken.load(),gRun.active?gRun.layers:gCommitLayers,
        gRun.confirmed?abyss_coop::Stage::Playing:abyss_departure::runtime.OwnsFlow()?abyss_coop::Stage::Departing:abyss_coop::Stage::Armed);
    const auto identity=gFlags.Identity();
    const abyss_session_fence::Owner owner{identity.manager,identity.data,identity.player,identity.role};
    const auto token=gHostSessionToken.load(std::memory_order_acquire);
    bool mode=false;abyss::Layers network{};std::uint32_t remoteToken=0;std::uint16_t remoteSequence=0;
    const bool readable=gFlags.ReadNetwork(mode,network)&&gFlags.ReadSession(true,remoteToken,remoteSequence);
    static std::uint32_t traceRole=~0u,traceToken=0;static int traceMode=-1;static ULONGLONG traceAt=0;
    const int traceBits=(readable?1:0)|(mode?2:0);
    if(traceRole!=owner.role||traceToken!=remoteToken||traceMode!=traceBits||((token||remoteToken)&&now-traceAt>=5000)){
        traceRole=owner.role;traceToken=remoteToken;traceMode=traceBits;traceAt=now;
        Log("ABYSS_PEER_STATE|role=%s|slot=%u|pid=%lu|native_mode=%d|readable=%u|Nmode=%u|host_token=%u|remote_token=%u|sequence=%u|hub=%u|day=%u|Lv=%d",owner.role==1?"host":owner.role>1?"client":"unavailable",owner.role,GetCurrentProcessId(),abyss_departure::runtime.nativeState.load(),unsigned(readable),unsigned(mode),token,remoteToken,unsigned(remoteSequence),unsigned(observation.hub),unsigned(observation.day1||observation.day2||observation.day3),readable?abyss::DifficultyLevel(network):0);
    }
    // A previous run's latched result is not this run's terminal observation.
    // Keep the reward/result ordering: settle first, then revoke the lease.
    const bool ended=gAwaitRestore;
    const bool clientRetired=gRun.active&&gRun.client&&
        (ended||(gRun.sawOutside&&observation.known&&observation.hub)||!gRemoteFence.SameOwner(owner));
    if(!token&&gRemoteFence.Token()&&!gRemoteFence.SameOwner(owner))abyss_opening::runtime.RevokeSession();
    if(clientRetired){
        abyss_opening::runtime.RevokeSession();
        RunSettle(false);gRun={};gRunActive=false;gCommitted=false;
        gPatcher.Restore();gAppliedLater=false;gRewardPacketStable=0;
        gRemoteFence.Revoke();gNetworkPacketSeen=false;gNetworkStable=0;
    }
    const auto previousRemoteToken=gRemoteFence.Token();
    bool allowed=false;
    if(token){
        const bool foreign=owner.role>1||(owner.data&&gSessionHostData&&owner.data!=gSessionHostData);
        const bool returned=gSessionWasOutside&&observation.known&&observation.hub;
        if(foreign||returned||ended||(!gCommitted&&!gRun.active)){
            if(gRun.active)RunSettle(false);
            RestoreAbyss(foreign?"session owner changed":"session ended or returned to hub",owner.role==1);
            gRun={};gRunActive=false;return;
        }
        if(!owner.Valid()){
            (void)gFlags.Permit(0,false,false);gSessionAllowed=false;
            //  with nothing applied, Restore is only the table re-check, whose VirtualQuery
            // walks the heap arena (70-370 ms). Every poll of a host's departure load paid it: game ~4 Hz for
            // 50-75 s and members dropped out of B. Re-check once when the owner is back instead.
            if(gPatcher.Applied())gPatcher.Restore();else gOwnerMissingRecheck=true;
            gAppliedLater=false;gArmingAttempted=false;
            if(!gSessionOwnerMissingAt)gSessionOwnerMissingAt=now;
            if(now-gSessionOwnerMissingAt>(gRun.active?kOwnerMissingRunMs:kOwnerMissingHubMs)){
                if(gRun.active)RunSettle(false);RestoreAbyss("local session owner unavailable",false);gRun={};gRunActive=false;
            }
            return;
        }
        gSessionOwnerMissingAt=0;
        if(gOwnerMissingRecheck){gOwnerMissingRecheck=false;if(!gPatcher.Applied())gPatcher.Restore();}
        if(observation.known&&!observation.hub&&(observation.day1||observation.day2||observation.day3))gSessionWasOutside=true;
        if(now>=gSessionPulseAt){
            gSessionPulseAt=now+500;if(++gSessionSequence==0)++gSessionSequence;
            gFlags.SetSession(token,gSessionSequence);
            const auto& layers=gRun.active?gRun.layers:gCommitLayers;
            if(!gFlags.SetLocal(true,layers)){(void)gFlags.Permit(0,false,false);gSessionAllowed=false;return;}
        }
        const bool matching=readable&&mode&&remoteToken==token&&network==(gRun.active?gRun.layers:gCommitLayers);
        // L permission exists before the first EMEVD publication. N permission
        // only exists after an exact coherent publication of this fresh token.
        allowed=gFlags.Permit(token,true,matching)&&matching;
        if(allowed)gSessionNetworkAt=now;
    }else if(owner.role>1){
        allowed=gRemoteFence.Observe(owner,readable,mode,remoteToken,remoteSequence,
            observation.known&&observation.hub,ended,now);
        allowed=allowed&&gFlags.Permit(remoteToken,false,true);
        if(!allowed)(void)gFlags.Permit(0,false,false);
    }else{
        gRemoteFence.Reset();(void)gFlags.Permit(0,false,false);
    }
    if(!token&&previousRemoteToken&&!gRemoteFence.Token()&&observation.known&&observation.hub)abyss_opening::runtime.RevokeSession();
    if(allowed)abyss_opening::runtime.BindSession(token?token:remoteToken,TierOf(network));
    gRemoteSessionToken.store(!token&&allowed?remoteToken:0,std::memory_order_release);
    const bool previous=gSessionAllowed.exchange(allowed);
    if(previous!=allowed)Log("ABYSS_SESSION_GATE|allowed=%u|role=%u|token=%u|fresh_sequence=%u|core_lease_ms=1800",unsigned(allowed),owner.role,token?token:remoteToken,unsigned(remoteSequence));
    // A rejoiner's world-generation tables stay until its room poll re-arms the run (bounded).
    if(!allowed&&gPatcher.Applied()&&(!token||gRun.active)&&!WorldGenerationHold(now)){
        // The lease lapsed, the fight may not have: rows stay under living enemies (RunRowsStay, abyss_coop_v6.h).
        if(!RunInPlay(observation)){gPatcher.Restore();gAppliedLater=false;}
        gRewardPacketStable=0;
        (void)gFlags.SetDiscovery(false);
        if(gRewardContextApi)gRewardContextApi(std::uint32_t(abyss_reward_abi::ContextAction::Suspend),gSeedRunToken,0);
    }
}
