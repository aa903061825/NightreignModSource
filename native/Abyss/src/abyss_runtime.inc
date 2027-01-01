// Phase-1 lifecycle replacing the author's two-mode/chain bookkeeping.
// Included after the preserved author parameter locator and menu/result probes.
#include "abyss_coop_presentation.h"
static FlagReader gFlags;
static uint64_t gPoints[kModeCount]{};
static bool gWalker[kModeCount]{};
static abyss::ExpeditionSession gRun;
static abyss_coop::Packet gRunKey;
static abyss_coop::Id gRunSteam=0;
// gLastRunAbyss is owned by the retained result-page adapter in dll_main.cpp.
static bool gBannerPending=false,gAwaitRestore=false,gAppliedLater=false;
static RankResult gBanner{};
static std::uint64_t gRunEventSerial=0,gBannerEventId=0;
static ULONGLONG gRunNextPoll=0,gIdentityNextPoll=0;
static ULONGLONG gPointsReconcileAt=0;
static abyss::Layers gNetworkPrevious{},gRuntimeLayers{};
// The 深渊 curse of the run gRuntimeLayers belong to (off = 永夜). The patcher takes it with them.
static abyss_curse::Spec gRuntimeCurse{};
static void SetRuntimeCurse(const abyss_curse::Spec& curse){gRuntimeCurse=curse;gPatcher.SetCurse(curse);}
static int CurseBest();
static int gCurseBestCache=-2;   // -2: not read yet (again after the save identity changes)
// 逐级解锁: with this player's own reward cap (a teammate's unlock can be lower than the host's run)
static abyss_curse::Spec RuntimeCurse(){
    if(!abyss_curse::Matches(gRuntimeLayers,gRuntimeCurse))return {};
    abyss_curse::Spec s=gRuntimeCurse;s.rewardTop=shenyuan::RewardTop(CurseBest());return s;
}
// The 永夜 reward tier of these layers: 0 for the 深渊 run they name.
static int TierOf(const abyss::Layers& layers){return abyss_curse::Tier(layers,abyss_curse::Matches(layers,gRuntimeCurse)?gRuntimeCurse:abyss_curse::Spec{});}
static bool gNetworkModePrevious=false,gNetworkPacketSeen=false;
static int gNetworkStable=0;
static std::string gRuntimeStatus="waiting for Core native event bank (heap_scan=0)";
static nr_readonly::Target gDebugTarget{};
static bool gActorAbiReady=false;
static nr_readonly::EffectList gLocalDebugEffects{};
static bool gEffectDebugTraceSeen=false;
static int gNetworkTraceState=-1;
static uint64_t gNetworkTraceSerial=0;
static ULONGLONG gNetworkTraceAt=0;
static void RunSettle(bool resultScreen);
#include "phase2_run_runtime.inc"

static uint64_t ReadUnsignedIni(const wchar_t* section,const wchar_t* key,uint64_t fallback) {
    wchar_t text[64]{};GetPrivateProfileStringW(section,key,L"",text,64,gProgressIni.c_str());
    if(!text[0]||text[0]==L'-')return fallback;
    errno=0;wchar_t* end=nullptr;unsigned long long value=wcstoull(text,&end,10);
    return errno==ERANGE||!end||*end?fallback:uint64_t(value);
}
static void SaveRank(bool pending) {
    if(gProgressIni.empty()){Log("progress unavailable: no isolated path");return;}
    wchar_t points[64],walker[8],unfinished[8];
    swprintf_s(points,L"%llu",static_cast<unsigned long long>(gPoints[0]));
    swprintf_s(walker,L"%d",gWalker[0]?1:0);swprintf_s(unfinished,L"%d",pending?1:0);
    bool ok=WritePrivateProfileStringW(L"EldenNRAbyssProgress",L"points",points,gProgressIni.c_str())!=FALSE;
    ok=WritePrivateProfileStringW(L"EldenNRAbyssProgress",L"walker",walker,gProgressIni.c_str())&&ok;
    ok=WritePrivateProfileStringW(L"EldenNRAbyssProgress",L"unfinished",unfinished,gProgressIni.c_str())&&ok;
    if(!ok)Log("progress write failed (error %lu); no gameplay save modified",GetLastError());
}
// Nightlord repeat protection (abyss_lord_repeat.h): the last three counted lords, most recent first.
static void LoadLordHistory() {
    wchar_t text[32]{};char narrow[32]{};
    if(!gProgressIni.empty())GetPrivateProfileStringW(L"Nightlord",L"recent",L"",text,32,gProgressIni.c_str());
    for(int i=0;i<31&&text[i];++i)narrow[i]=text[i]<128?char(text[i]):'?';
    abyss_lord_repeat::history.store(abyss_lord_repeat::Parse(narrow),std::memory_order_release);
    char recent[16];abyss_lord_repeat::Format(abyss_lord_repeat::history.load(),recent,sizeof recent);
    Log("ABYSS_LORD_REPEAT_LOAD|recent=%s",recent[0]?recent:"-");
}
static void SaveLordHistory(abyss_lord_repeat::History h,unsigned lord,unsigned everdark) {
    char recent[16];abyss_lord_repeat::Format(h,recent,sizeof recent);
    wchar_t wide[16]{};for(int i=0;i<15&&recent[i];++i)wide[i]=wchar_t(recent[i]);
    const bool saved=!gProgressIni.empty()&&WritePrivateProfileStringW(L"Nightlord",L"recent",wide,gProgressIni.c_str())!=FALSE;
    Log("ABYSS_LORD_REPEAT_NOTE|lord=%u|everdark=%u|recent=%s|saved=%u",lord,everdark,recent,unsigned(saved));
}
static std::wstring CurrentSaveIdentity() {
    HMODULE seamless=GetModuleHandleW(L"nrsc.dll");
    if(!seamless)return L"default";
    wchar_t module[32768]{};DWORD n=GetModuleFileNameW(seamless,module,32768);
    if(!n||n>=32768)return L"default";
    const auto settings=std::filesystem::path(module).parent_path()/L"nrsc_settings.ini";
    wchar_t extension[256]{};GetPrivateProfileStringW(L"SAVE",L"save_file_extension",L"",extension,256,settings.c_str());
    std::wstring value=extension;
    if(value.empty()||value.size()>120)return L"default";
    for(wchar_t c:value)if(!((c>=L'a'&&c<=L'z')||(c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9')))return L"default";
    return value;
}
static bool BindProgressIdentity(bool force=false) {
    const ULONGLONG now=GetTickCount64();
    if(!force&&now<gIdentityNextPoll)return false;gIdentityNextPoll=now+1000;
    if(gRun.active||(gCore.ready&&(gCore.ui.Visible()||gCore.sy.Visible())))return false;
    wchar_t appdata[32768]{};DWORD n=GetEnvironmentVariableW(L"APPDATA",appdata,32768);
    if(!n||n>=32768){gRuntimeStatus="APPDATA unavailable; progress disabled";return false;}
    const auto folder=std::filesystem::path(appdata)/L"Nightreign"/L"EldenNR-Abyss";
    std::error_code error;std::filesystem::create_directories(folder,error);
    if(error){gRuntimeStatus="cannot create isolated progress directory";return false;}
    const auto path=(folder/(L"progress-"+CurrentSaveIdentity()+L".ini")).wstring();
    if(path==gProgressIni)return false;
    gProgressIni=path;gCurseBestCache=-2;
    abyss_coop::runStore.Configure(folder/L"run-ledger-v6");
    gPoints[0]=ReadUnsignedIni(L"EldenNRAbyssProgress",L"points",0);
    gWalker[0]=ReadUnsignedIni(L"EldenNRAbyssProgress",L"walker",0)!=0||abyss_rank::ReachesWalker(gPoints[0]);
    {const auto depth=ReadUnsignedIni(L"DeepNight",L"Level",5);gDeepDepth=depth>=1&&depth<=5?unsigned(depth):5u;}
    gLastRunAbyss=false;gBannerPending=false;
    // Interrupted/quit sessions never deduct or award points. Clearing this journal is idempotent.
    if(ReadUnsignedIni(L"EldenNRAbyssProgress",L"unfinished",0))SaveRank(false);
    if(gCore.ready){gCore.ui.SetStoragePath(gProgressIni);gCore.sy.SetStoragePath(gProgressIni);}
    LoadLordHistory();
    Log("isolated progress identity bound; points=%llu",static_cast<unsigned long long>(gPoints[0]));
    return true;
}
static void LoadRank(){BindProgressIdentity(true);}
static bool LocalAuthority(){return gFlags.LocalHost();}
// This game stands in its confirmed run's day (nightlord arenas included) and nothing has ended it.
static bool RunInPlay(const abyss::ExpeditionObservation& o){
    return o.known&&!o.hub&&(o.day1||o.day2||o.day3)&&!o.won&&!o.lost&&gRun.active&&gRun.confirmed&&!gRun.win&&!gRun.defeat;
}
static void RestoreAbyss(const char* reason,bool clearLocal=true) {
    // Restoring gameplay parameters must not revoke a legitimate native result award.
    // Positive cancellation/ordinary/new-run transitions still clear the old lease.
    const bool awaitingNativeResult = !gRun.active && gRun.confirmed && !gBanner.abandoned && gLastRunAbyss;
    if (!awaitingNativeResult) abyss_native_murk::runtime.Clear(reason);
    abyss_presentation::runtime.Revoke();
    abyss_departure::runtime.Cancel();
    ClearVolatileSession();gNetworkPacketSeen=false;gNetworkStable=0;gNetworkModePrevious=false;gNetworkPrevious={};
    gPatcher.Restore();gAppliedLater=false;gForceSecondDay=false;gAwaitRestore=false;gWorldGenerationToken=0;
    (void)gFlags.SetDiscovery(false);gRewardPacketStable=0;
    if(clearLocal&&LocalAuthority())gFlags.SetLocal(false,abyss::Layers{});
    gCommitted=false;gArmingFailed=false;gArmingAttempted=false;
    Log("restore (%s): %s",reason,gPatcher.Report().c_str());
}
static void RunBegin() {
    if(gRun.active)return;
    gForceSecondDay=false;
    if(!gRun.Begin(gRuntimeLayers,gPoints[0],gClient,RuntimeCurse()))return;
    abyss_native_murk::runtime.Clear("new provisional run");
    ++gRunEventSerial;if(!gRunEventSerial)++gRunEventSerial;
    ResetLocalRewards();
    const auto run=abyss_coop::runtime.Read();gRunKey=run.packet;gRunSteam=run.party.self;
    if(gRunKey.token)gSeedRunToken=gRunKey.token;
    gRunActive=true;gLastRunAbyss=true;gAwaitRestore=false;SaveRank(true);
    Log("ABYSS_RUN_PROVISIONAL|role=%s|slot=%u|native_mode=%d|Lv=%d|rewardFactor=%.6g|scene_not_yet_confirmed=1",gClient?"client":"host",gFlags.Identity().role,abyss_departure::runtime.nativeState.load(),abyss::DifficultyLevel(gRuntimeLayers),abyss_curse::RewardMultiplier(gRuntimeLayers,gRun.curse));
    if(gRun.curse.on)Log("ABYSS_CURSE_RUN|level=%d|total=%d|strength=%d|push=%d|role=%s",gRun.curse.Level(),gRun.curse.Total(),gRun.curse.Strength(),gRun.curse.Push(),gClient?"client":"host");
}
// 深渊's best clear, kept with this player's own 深渊 settings (teammates included).
static int CurseBest(){
    if(gCurseBestCache==-2&&!gProgressIni.empty())gCurseBestCache=int(GetPrivateProfileIntW(L"EldenNRNightCurse",L"BestTotal",-1,gProgressIni.c_str()));
    return gCurseBestCache<-1?-1:gCurseBestCache;
}
static void RecordCurseBest(const abyss::ExpeditionSettlement& r){
    if(!r.victory||!r.curse.on||gProgressIni.empty())return;
    const int cleared=r.curse.Total();
    const int best=int(GetPrivateProfileIntW(L"EldenNRNightCurse",L"BestTotal",-1,gProgressIni.c_str()));
    const int total=shenyuan::RecordedBest(best,cleared);   // 逐级解锁: at most 10 levels a clear
    if(total<=best)return;
    wchar_t v[16];swprintf_s(v,L"%d",total);
    WritePrivateProfileStringW(L"EldenNRNightCurse",L"BestTotal",v,gProgressIni.c_str());
    gCurseBestCache=total;
    if(gCore.ready&&!gCore.sy.Visible())gCore.sy.bestTotal=total;
    Log("ABYSS_CURSE_BEST|total=%d|level=%d|previous=%d|cleared=%d",total,shenyuan::Level(total),best,cleared);
}
static void RunSettle(bool resultScreen) {
    if(!gRun.active)return;
    auto result=gRun.Settle(false);
    if(!result.valid)return;
    if(gRunKey.run&&gRunSteam&&abyss_coop::runStore.Ready()){
        std::uint64_t before{},after{};
        if(abyss_coop::runStore.Settled(gRunKey,gRunSteam,before,after)){result.before=before;result.after=after;result.earned=0;}
        else if(!abyss_coop::runStore.Settle(gRunKey,gRunSteam,result.before,result.after)){
            result.after=result.before;result.earned=0;Log("ABYSS_SETTLEMENT_IO_REJECT|steam=%llu|run=%llu|token=%u|points_not_awarded=1",gRunSteam,gRunKey.run,gRunKey.token);
        }
        Log("ABYSS_SETTLEMENT_LEDGER|steam=%llu|slot=%u|run=%llu|token=%u|after=%llu|earned=%llu",gRunSteam,gFlags.Identity().role,gRunKey.run,gRunKey.token,result.after,result.earned);
    }
    gPoints[0]=result.after;const bool oldWalker=gWalker[0];gWalker[0]=gWalker[0]||abyss_rank::ReachesWalker(result.after);
    gRunActive=false;gAwaitRestore=true;SaveRank(false);
    (void)gFlags.SetDiscovery(false);gRewardPacketStable=0;
    gBanner={};gBanner.mode=kModeWalk;gBanner.layers=result.layers;gBanner.victory=result.victory;gBanner.stage=result.stage;
    gBanner.before=result.before;gBanner.after=result.after;gBanner.earned=result.earned;gBanner.score=abyss_curse::Score(result.layers,result.curse);gBanner.curse=result.curse;
    RecordCurseBest(result);
    gBanner.settled=true;gBanner.abandoned=result.abandoned;gBanner.walkerBefore=oldWalker;gBanner.walkerAfter=gWalker[0];
    gBannerEventId=gRunEventSerial;
    if(resultScreen&&gCore.ready){gCore.ui.ShowResultOnce(gBannerEventId,gBanner);gBannerPending=false;}else gBannerPending=resultScreen;
    Log("settled once: victory=%d abandoned=%d earned=%llu before=%llu after=%llu overflow=%d",result.victory,result.abandoned,static_cast<unsigned long long>(result.earned),static_cast<unsigned long long>(result.before),static_cast<unsigned long long>(result.after),result.overflow);
}
#include "abyss_session_runtime.inc"
// 连战 (postponed; option slot 7 is now 天雷): observation only. The continuation needs 7700/7720 ON before common event 0
// and the boss maps' events start (1120/90035000 check once at load) plus a map-variation-1 boss
// arena in the generated pattern. Raising 7700 later only makes event 1100 wait for 8020, a second
// boss that never spawns, so the night cannot end. Never write these flags at run time.
static void UpdateContinuation(const abyss::ExpeditionObservation& o){
    static constexpr int kWatch[]={7700,7720,7502,7507};
    static int seen[std::size(kWatch)]={-2,-2,-2,-2};
    const bool run=gRun.active&&gRun.confirmed&&o.known&&!o.hub;
    if(!run){if(!gRun.active)for(int& v:seen)v=-2;return;}
    for(size_t i=0;i<std::size(kWatch);++i){
        const int v=gFlags.Get(kWatch[i]);
        if(v==seen[i])continue;
        Log("ABYSS_CONTINUATION_FLAG|flag=%d|from=%d|to=%d|stage=%d|day1=%u|day2=%u|day3=%u",kWatch[i],seen[i],v,gRun.stage,
            unsigned(o.day1),unsigned(o.day2),unsigned(o.day3));
        seen[i]=v;
    }
}
#include "abyss_lord_guard_poll.inc"
static void RunPoll(bool force) {
    const ULONGLONG now=GetTickCount64();if(!force&&now<gRunNextPoll)return;gRunNextPoll=now+250;
    abyss_slow::PollScope pollTiming;   // ABYSS_SLOW (dll_main.cpp)
    BindProgressIdentity();ResolveRewardApi();UpdateLocalSeedLifecycle();
    const auto murkReceipt = abyss_native_murk::runtime.Poll();
    if (gCore.ready) {
        const auto state = !abyss_native_murk::runtime.Ready() ? MurkUiState::Unavailable :
            (murkReceipt.applied && murkReceipt.runGeneration && murkReceipt.runGeneration == abyss_native_murk::runtime.ConfirmedGeneration()
                ? MurkUiState::Applied : MurkUiState::Pending);
        gCore.ui.SetMurkState(state);
    }
    if(!gRun.active&&now>=gPointsReconcileAt){gPointsReconcileAt=now+5000;std::uint64_t recovered{};const auto self=abyss_coop::runtime.Read().party.self;
     if(abyss_coop::runStore.RecoverPoints(self,gPoints[0],recovered)){gPoints[0]=recovered;SaveRank(false);Log("ABYSS_SETTLEMENT_ROLL_FORWARD|steam=%llu|points=%llu|crash_between_ledger_and_progress=1",self,recovered);}}
    if(gSessionRevoked.exchange(false)){
        abyss_native_murk::runtime.Clear("ordinary native departure");
        if(gRun.active)RunSettle(false);RestoreAbyss("ordinary native departure",true);
        gRun={};gRunActive=false;gLastRunAbyss=false;gAutoStartReq=false;
    }
    pollTiming.Enter(abyss_slow::Flags);
    // Day period for a world generated before this poll re-arms (abyss_world_generation.h).
    gWorldGenerationLater=gRun.active&&gRun.confirmed&&(gRun.stage>=2||gForceSecondDay);
    if(!gFlags.Ready()){
        gSessionAllowed=false;(void)gFlags.Permit(0,false,false);
        if(gPatcher.Applied()&&!WorldGenerationHold(now)){gPatcher.Restore();gArmingAttempted=false;}
        gLocalDebugEffects={};gEffectDebugTraceSeen=false;gRuntimeStatus=gFlags.Report();return;
    }
    if(!gDebugVisible)gEffectDebugTraceSeen=false;
    abyss::ExpeditionObservation o{};
    int h=gFlags.Get(abyss::kHubFlag),d1=gFlags.Get(abyss::kDay1Flag),d2=gFlags.Get(abyss::kDay2Flag),d3=gFlags.Get(abyss::kDay3Flag),won=gFlags.Get(abyss::kWonFlag),lost=gFlags.Get(abyss::kLostFlag);
    o.known=h>=0&&d1>=0&&d2>=0&&d3>=0&&won>=0&&lost>=0;o.hub=h==1;o.day1=d1==1;o.day2=d2==1;o.day3=d3==1;o.won=won==1;o.lost=lost==1;
    gClient=!LocalAuthority();
    // Observe a terminal day before the owner/return fence can settle this run.
    if(gSessionAllowed.load(std::memory_order_acquire))gRun.Observe(o);
    pollTiming.Enter(abyss_slow::Session);
    PollSessionPermission(o,now);
    PollLordGuard(o,now);
    pollTiming.Enter(abyss_slow::Network);
    { bool openingMode=false;abyss::Layers openingLayers{};
      const bool openingReadable=gFlags.ReadNetwork(openingMode,openingLayers);
      const bool liveScene=abyss_opening::LiveOpeningObservation(o.known,o.hub,gRun.confirmed,o.day1,o.day2,o.day3);
      const bool permitted=gSessionAllowed.load();
      abyss_opening::runtime.Observe(openingReadable,openingMode&&permitted,openingReadable&&permitted?TierOf(openingLayers):0,
          liveScene,o.hub,permitted,((gRun.confirmed&&(o.won||o.lost))||gAwaitRestore)); }
    // The session lease poll owns the fresh host heartbeat and publication.
    if(gCommitted||gRun.active){
        bool networkMode=false;abyss::Layers network{};
        const bool readable=gFlags.ReadNetwork(networkMode,network);
        const auto& expected=gRun.active?gRun.layers:gCommitLayers;
        const bool matches=readable&&networkMode&&network==expected;
        const int version=gFlags.Get(abyss::kVersionFlag);
        const int state=(readable?1:0)|(networkMode?2:0)|(matches?4:0)|(version==abyss::kProtocolVersion?8:0);
        if(state!=gNetworkTraceState||gNetworkTraceSerial!=gCommitSerial||(!matches&&now-gNetworkTraceAt>=10000)){
            gNetworkTraceState=state;gNetworkTraceSerial=gCommitSerial;gNetworkTraceAt=now;
            Log("ABYSS_NETWORK_PACKET|request=%llu|version7970=%d|readable=%u|Nmode=%u|matchesL=%u|publication=EMEVD",static_cast<unsigned long long>(gCommitSerial),version,readable?1u:0u,networkMode?1u:0u,matches?1u:0u);
            if(readable)for(size_t i=8;i<abyss::kOptionCount;++i)Log("ABYSS_PLAYER_NETWORK|option=%zu|value=%d|stored=%d|matchesL=%u",i,int(network[i]),int(network[i])-abyss::MinLayer(i),network[i]==expected[i]?1u:0u);
        }
    }
    if(gClient){
        bool mode=false;abyss::Layers remote{};
        if(gSessionAllowed.load()&&gFlags.ReadNetwork(mode,remote)){
            if(gNetworkPacketSeen&&mode==gNetworkModePrevious&&remote==gNetworkPrevious)gNetworkStable=std::min(gNetworkStable+1,4);else gNetworkStable=1;
            gNetworkPacketSeen=true;gNetworkModePrevious=mode;gNetworkPrevious=remote;
            if(gNetworkStable>=2){
                gRuntimeLayers=remote;
                // An empty room read is no verdict on the running fight's curse: off and on again would
                // swap the rows under living enemies (RunRowsStay, abyss_coop_v6.h).
                {const auto proposal=abyss_coop::runtime.Read().packet;if(proposal.token||!RunInPlay(o))SetRuntimeCurse(abyss_curse::Matches(remote,proposal.curse)?proposal.curse:abyss_curse::Spec{});}
                if(mode&&o.known&&!o.hub&&(o.day1||o.day2||o.day3)){
                    if(!gRun.active&&!gAwaitRestore&&!o.won&&!o.lost){gArmedLayers=remote;RunBegin();}
                    if(gRun.active&&(gRun.layers!=remote||!(gRun.curse==RuntimeCurse()))){gRun.layers=remote;gRun.curse=RuntimeCurse();gPatcher.Restore();gAppliedLater=false;}
                    if(gRun.active&&gPatcher.Located()&&!gPatcher.Applied()){
                        const bool later=o.day2||o.day3;
                        if(gPatcher.Apply(remote,later)){gAppliedLater=later;gArmingFailed=false;}else gArmingFailed=true;
                    }
                }else if(!mode&&!gRun.active&&gPatcher.Applied())RestoreAbyss("host protocol disarmed",false);
            }
        }else{gNetworkStable=0;gNetworkPacketSeen=false;gRuntimeStatus="network packet unavailable or unstable";}
    }
    pollTiming.Enter(abyss_slow::Rest);
    if(gSessionAllowed.load(std::memory_order_acquire))gRun.Observe(o);
    if(gRun.active&&o.known&&o.hub&&gRun.sawOutside&&!gCoopRejoinHeld){RunSettle(false);RestoreAbyss("returned to hub",!gClient);}
    if(gSessionAllowed.load(std::memory_order_acquire)&&gRun.active&&gRun.confirmed){
        (void)abyss_native_murk::runtime.ArmConfirmed(gRunEventSerial, abyss_curse::RewardMultiplier(gRun.layers,gRun.curse));
        const bool later=gRun.stage>=2||gForceSecondDay;
        if(gPatcher.Located()&&(!gPatcher.Applied()||later!=gAppliedLater)){
            if(gPatcher.Apply(gRun.layers,later)){
                gAppliedLater=later;gArmingFailed=false;
                const auto actual=gPatcher.ActualWritten();
                Log("ABYSS_EFFECT_PARAM_READBACK|period=%s|row=%d|ready=%u|hp=%.6g|attack=%.6g|tough=%.6g|resist=%.6g|native_actor_consumer_unverified=1",later?"day2+":"day1",actual.sourceRow,unsigned(actual.ready),actual.health,actual.attack[0],actual.toughness,actual.resistance[0]);
                Log("period applied: %s; %s",later?"day2+":"day1",gPatcher.Report().c_str());
            }else gArmingFailed=true;
        }
    }else if(gAwaitRestore&&o.known&&o.hub)RestoreAbyss("reward complete / hub",!gClient);
    if(gSessionAllowed.load(std::memory_order_acquire))UpdateContinuation(o);
    UpdateLocalRewards(o,gRun.active&&gRun.confirmed?ReadLocalRewardLevel():-1);
    if(gDebugVisible){nr_readonly::gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));gActorAbiReady=nr_readonly::GameGuard();gDebugTarget=gActorAbiReady?nr_readonly::LockedTarget():nr_readonly::Target{};
#if defined(ABYSS_TEST_PROBES)
        gLocalDebugEffects=gTestDebug?nr_readonly::LocalAbyssEffects():nr_readonly::EffectList{};
        static nr_readonly::EffectList previous{};
        if(!gEffectDebugTraceSeen||gLocalDebugEffects.valid!=previous.valid||gLocalDebugEffects.count!=previous.count||gLocalDebugEffects.ids!=previous.ids){
            std::string ids;for(unsigned i=0;i<gLocalDebugEffects.count;++i){if(i)ids+=",";ids+=std::to_string(gLocalDebugEffects.ids[i]);}
            Log("ABYSS_PLAYER_EFFECTS|entity=10000|readable=%u|count=%u|ids=%s",gLocalDebugEffects.valid?1u:0u,gLocalDebugEffects.count,ids.c_str());previous=gLocalDebugEffects;gEffectDebugTraceSeen=true;
        }
#endif
    }
    if(o.known)gRuntimeStatus=gClient?"following host; only network reads":"host/solo; only local packet writes";
}
static std::string DebugText(const SortieState& st) {
    std::string text="EldenNR Abyss phase 1 [offline-built; gameplay unverified]\n";
    text+="F8: debug   Ctrl+F8: force day2 for this run\n";
    text+="信标="+std::string(gFlags.Ready()?"正常":"未知")+"  身份="+(gClient?"跟随房主":"房主/单人")+"  时段="+std::to_string(gRun.stage)+(gForceSecondDay?" (强制第二日+)":"")+"\n";
    text+="layers=";for(size_t i=0;i<abyss::kOptionCount;++i){if(i)text+=",";text+=std::to_string(gRuntimeLayers[i]);}
    text+="  Lv="+std::to_string(abyss::DifficultyLevel(gRuntimeLayers))+"\n";
    if(const auto c=RuntimeCurse();c.on)text+="深渊 "+std::to_string(c.Level())+"  总分 "+std::to_string(c.Total())+"  强度 "+std::to_string(c.Strength())+"  诅咒行 "+std::to_string(gPatcher.CurseRows())+"\n";
    text+="DeepNight="+std::string(abyss_deepnight::StatusText())+" lastTarget="+(st.deepNightConfirmed?"DeepNight confirmed":"UNCONFIRMED: entrance disabled")+"\n";
    text+=std::string("native row: ")+abyss_menu::StatusText(gMenuSnapshot.status)+" id="+std::to_string(gMenuSnapshot.lastTarget)+"\n";
    const auto actual=gPatcher.ActualWritten();char values[800]{};
    if(actual.ready){snprintf(values,sizeof values,"written group=%d source=%d hp=%.2f\nATK P/M/F/L/H=%.2f/%.2f/%.2f/%.2f/%.2f  toughness=%.2f\nRES poison/rot/bleed/frost/sleep/madness/death=%.2f/%.2f/%.2f/%.2f/%.2f/%.2f/%.2f\n",actual.correctionGroup,actual.sourceRow,actual.health,actual.attack[0],actual.attack[1],actual.attack[2],actual.attack[3],actual.attack[4],actual.toughness,actual.resistance[0],actual.resistance[1],actual.resistance[2],actual.resistance[3],actual.resistance[4],actual.resistance[5],actual.resistance[6]);text+=values;}else text+="written PARAM fields: unknown / not applied\n";
    snprintf(values,sizeof values,"locked actor: ABI=%s valid=%d hp=%u max=%u\n",gActorAbiReady?"guarded":"unavailable",gDebugTarget.valid,gDebugTarget.hp,gDebugTarget.maximum);text+=values;
    text += abyss_native_murk::runtime.Ready()
        ? "暗痕：原生奖励入口已连接；实际入账见 ABYSS_MURK_RECEIPT\n"
        : "暗痕：原生奖励入口不可用；原因见 ABYSS_MURK_INSTALL\n";
    text+=gRuntimeStatus;
    text+=Phase2RuntimeDebugText();
#if defined(ABYSS_TEST_PROBES)
    text+="\n本机玩家深渊效果（12540034-12540166）：";
    if(!gLocalDebugEffects.valid)text+="读取未就绪";
    else if(!gLocalDebugEffects.count)text+="无";
    else for(unsigned i=0;i<gLocalDebugEffects.count;++i){if(i)text+=", ";text+=std::to_string(gLocalDebugEffects.ids[i]);}
#endif
    return text;
}
