// Included after the run/flag globals. All changes are outside the UI/PollInput.
#include "abyss_run_rewards.h"
#include "abyss_player_level.h"
#include "abyss_red_spawn_probe.h"
#include "abyss_native_opening.h"
static_assert(FlagReader::kDiscoveryGate==abyss::kDiscoveryLocalFlag);
static abyss::RunRewards gLocalRewards;
static abyss_reward_abi::Call gRewardApi=nullptr;
static abyss_reward_abi::SeedCall gSeedApi=nullptr;
static abyss_reward_abi::ContextCall gRewardContextApi=nullptr;
static abyss_reward_abi::HealthCall gRewardHealthApi=nullptr;
static std::uint32_t gRewardHealth=0,gRewardHealthPrevious=~std::uint32_t{0};
static std::uint64_t gRewardGateState=~std::uint64_t{0};
static std::uint32_t gSeedRunToken=0,gSeedStatus=0;
static bool gSeedPrepareRequested=false,gSeedOpeningRequested=false,gSeedEndRequested=false;
static abyss_player_level::Snapshot gLocalLevel{};
static bool gLevelAbiChecked=false,gLevelAbiReady=false;
static abyss_red_spawn::Snapshot gNativeRedSpawn{};
static unsigned gNativeRedModePrevious=~0u;
static bool gRewardPacketSeen=false,gRewardModePrevious=false;
static abyss::Layers gRewardLayersPrevious{};
static int gRewardPacketStable=0,gRewardTier=-1;
static ULONGLONG gRewardApiRetryAt=0;

static void ResetLocalRewards(){
    gLocalRewards.Reset();gLocalLevel={};gRewardPacketSeen=false;
    gRewardPacketStable=0;gRewardTier=-1;
    if(++gSeedRunToken==0)++gSeedRunToken;
    gSeedStatus=0;gSeedPrepareRequested=gSeedOpeningRequested=gSeedEndRequested=false;
    gRewardGateState=~std::uint64_t{0};
    (void)gFlags.SetDiscovery(false);
}
static void ResolveRewardApi(){
    if((gRewardApi&&gSeedApi&&gRewardContextApi&&gRewardHealthApi)||GetTickCount64()<gRewardApiRetryAt)return;
    gRewardApiRetryAt=GetTickCount64()+1000;
    const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
    if(core){
        const bool rewardMissing=!gRewardApi,seedMissing=!gSeedApi;
        gRewardApi=reinterpret_cast<abyss_reward_abi::Call>(GetProcAddress(core,abyss_reward_abi::ExportName));
        gSeedApi=reinterpret_cast<abyss_reward_abi::SeedCall>(GetProcAddress(core,abyss_reward_abi::SeedExportName));
        gRewardContextApi=reinterpret_cast<abyss_reward_abi::ContextCall>(GetProcAddress(core,abyss_reward_abi::ContextExportName));
        gRewardHealthApi=reinterpret_cast<abyss_reward_abi::HealthCall>(GetProcAddress(core,abyss_reward_abi::HealthExportName));
        if(rewardMissing&&gRewardApi)Log("ABYSS_REWARD_API_READY|Core production export resolved; native factory remains on Core update thread");
        if(seedMissing&&gSeedApi)Log("ABYSS_SEED_API_READY|Core lifecycle export resolved; inventory and receipts remain on Core update thread");
    }
}
static void UpdateLocalSeedLifecycle(){
    using namespace abyss_reward_abi;
    // A previous process may have exited with a seed still in the save. Start
    // with cleanup even before a new Abyss run or published N packet exists.
    if(!gSeedRunToken)++gSeedRunToken;
    ResolveRewardApi();if(!gSeedApi)return;
    gRewardHealth=gRewardHealthApi?gRewardHealthApi():0;
    if(gRewardHealth!=gRewardHealthPrevious){gRewardHealthPrevious=gRewardHealth;Log("ABYSS_CORE_HEALTH|status=%u|installed=%u|ready=%u|install_rejected=%u|faulted=%u|read_only",gRewardHealth,
        unsigned((gRewardHealth&Installed)!=0),unsigned((gRewardHealth&Ready)!=0),unsigned((gRewardHealth&InstallRejected)!=0),unsigned((gRewardHealth&Faulted)!=0));}
    static ULONGLONG nextCoreOwnerReport=0;
    if((gRewardHealth&InstallRejected)&&GetTickCount64()>=nextCoreOwnerReport){
        nextCoreOwnerReport=GetTickCount64()+10000;abyss_deepnight::ReportCoreSetterOwner(Log);
    }
    gSeedStatus=gSeedApi(static_cast<std::uint32_t>(SeedAction::Query),gSeedRunToken);
    if(!gSeedPrepareRequested){
        const auto result=gSeedApi(static_cast<std::uint32_t>(SeedAction::PrepareRun),gSeedRunToken);
        gSeedPrepareRequested=result==static_cast<std::uint32_t>(Result::Queued);
        if(gSeedPrepareRequested)Log("ABYSS_LOCAL_SEED_PREPARE|run=%u|lifecycle_requested_not_completed|inventory_cleanup_native_only",gSeedRunToken);
    }
    if(!gRun.active&&gSeedPrepareRequested&&!gSeedEndRequested){
        const auto result=gSeedApi(static_cast<std::uint32_t>(SeedAction::EndRun),gSeedRunToken);
        gSeedEndRequested=result==static_cast<std::uint32_t>(Result::Queued);
        if(gSeedEndRequested)Log("ABYSS_LOCAL_SEED_END|run=%u|lifecycle_requested_not_completed|inventory_cleanup_native_only",gSeedRunToken);
    }
}
static int ReadLocalRewardLevel(){
    const auto image=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if(!gLevelAbiChecked){gLevelAbiChecked=true;gLevelAbiReady=abyss_player_level::GuardGame(image);Log("ABYSS_LEVEL_ABI|ready=%u|local_data_plus_0x68|read_only",gLevelAbiReady?1u:0u);}
    gLocalLevel=gLevelAbiReady?abyss_player_level::Inspect(image):abyss_player_level::Snapshot{};
    gNativeRedSpawn=abyss_red_spawn::Inspect(image);
    const unsigned nativeMode=gNativeRedSpawn.valid?unsigned(gNativeRedSpawn.mode):0x100u;
    if(nativeMode!=gNativeRedModePrevious){gNativeRedModePrevious=nativeMode;Log("ABYSS_RED_NATIVE_MODE|known=%u|native_mode=%u|mutation_consumer_gate=%u|read_only|depth_not_inferred_from_N_tier",unsigned(gNativeRedSpawn.valid),nativeMode,unsigned(gNativeRedSpawn.valid&&nativeMode==2));}
    return gLocalLevel.valid?gLocalLevel.level:-1;
}
// Both host and clients use the stable synchronized N packet, never the host's
// UI/L packet, for every reward tier. Unknown or stale beacons fail closed.
// Native network-synced flags: that night's boss has fallen and the fire appears (common event 1100).
static constexpr int kNightBossDefeatedFlags[]={7502,7507};
static void UpdateLocalRewards(const abyss::ExpeditionObservation& observation,int localLevel){
    UpdateLocalSeedLifecycle();
    bool mode=false;abyss::Layers network{};
    if(!gSessionAllowed.load()||!gFlags.Ready()||!gFlags.ReadNetwork(mode,network)){
        if(gRewardGateState!=~std::uint64_t{0}-1){gRewardGateState=~std::uint64_t{0}-1;Log("ABYSS_REWARD_GATE|run=%u|active=0|N_unavailable",gSeedRunToken);}
        gRewardPacketStable=0;gRewardPacketSeen=false;gRewardTier=-1;(void)gFlags.SetDiscovery(false);
        if(gRewardContextApi)gRewardContextApi(std::uint32_t(abyss_reward_abi::ContextAction::Suspend),gSeedRunToken,0);
        return;
    }
    if(gRewardPacketSeen&&mode==gRewardModePrevious&&network==gRewardLayersPrevious)gRewardPacketStable=std::min(3,gRewardPacketStable+1);
    else{gRewardPacketStable=1;gRewardModePrevious=mode;gRewardLayersPrevious=network;gRewardPacketSeen=true;}
    const bool active=mode&&gRewardPacketStable>=2&&observation.known&&!observation.hub&&gRun.active&&gRun.confirmed&&gPatcher.Applied()&&!observation.won&&!observation.lost;
    gRewardTier=mode&&gRewardPacketStable>=2?TierOf(network):-1;
    (void)gFlags.SetDiscovery(false);
    const std::uint64_t gate=static_cast<std::uint64_t>(gRewardTier+1)<<16|
        std::uint64_t(mode)|(std::uint64_t(gRewardPacketStable)<<1)|(std::uint64_t(observation.known)<<3)|
        (std::uint64_t(observation.hub)<<4)|(std::uint64_t(gRun.active)<<5)|(std::uint64_t(gRun.confirmed)<<6)|
        (std::uint64_t(gPatcher.Applied())<<7)|(std::uint64_t(observation.won)<<8)|(std::uint64_t(observation.lost)<<9);
    if(gRewardGateState!=gate){gRewardGateState=gate;Log("ABYSS_REWARD_GATE|run=%u|tier=%d|active=%u|mode=%u|stable=%d|known=%u|hub=%u|run_active=%u|confirmed=%u|params=%u|won=%u|lost=%u|N_source=1",
        gSeedRunToken,gRewardTier,unsigned(active),unsigned(mode),gRewardPacketStable,unsigned(observation.known),unsigned(observation.hub),unsigned(gRun.active),unsigned(gRun.confirmed),unsigned(gPatcher.Applied()),unsigned(observation.won),unsigned(observation.lost));}
    if(gRewardContextApi)gRewardContextApi(std::uint32_t(active?(abyss::kRedRewardTests?abyss_reward_abi::ContextAction::ConfirmRedTestActive:abyss_reward_abi::ContextAction::ConfirmActive):abyss_reward_abi::ContextAction::Suspend),gSeedRunToken,std::uint32_t(std::max(0,gRewardTier)));
    if(!active)return;
    ResolveRewardApi();
    if(gRewardTier>=abyss::kSeedTier&&gSeedApi&&!gSeedOpeningRequested&&
       (gSeedStatus&abyss_reward_abi::Prepared)&&!(gSeedStatus&abyss_reward_abi::SeedFailed)){
        const auto result=gSeedApi(static_cast<std::uint32_t>(abyss_reward_abi::SeedAction::GrantOpening),gSeedRunToken);
        gSeedOpeningRequested=result==static_cast<std::uint32_t>(abyss_reward_abi::Result::Queued);
        if(gSeedOpeningRequested)Log("ABYSS_LOCAL_SEED_OPENING|run=%u|tier=%d|N_source=1|grant_requested_not_inventory_receipt",gSeedRunToken,gRewardTier);
    }
    const auto before=gLocalRewards.Queued();
    const bool firstNight=observation.day2||gFlags.Get(kNightBossDefeatedFlags[0])==1;
    const bool secondNight=observation.day3||gFlags.Get(kNightBossDefeatedFlags[1])==1;
    gLocalRewards.Observe(gRewardTier,firstNight,secondNight,localLevel,
        abyss::RunRewards::Lots{abyss::kAbyssPurpleLot,abyss::kAbyssPurpleLot,abyss::kAbyssLevelLot},
        [](std::uint32_t lot,std::uint32_t reason){return gRewardApi?gRewardApi(lot,reason):static_cast<std::uint32_t>(abyss_reward_abi::Result::NotReady);});
    if(gLocalRewards.Queued()!=before)Log("ABYSS_LOCAL_REWARDS|tier=%d|level=%d|admitted=%llu|total=%llu|N_source=1|not_a_pickup_receipt",gRewardTier,localLevel,
        static_cast<unsigned long long>(gLocalRewards.Queued()-before),static_cast<unsigned long long>(gLocalRewards.Queued()));
}
static void PollPhase2Debug(){
#if defined(ABYSS_TEST_PROBES)
    static bool previous=false;const bool pressed=(GetAsyncKeyState('P')&0x8000)!=0;
    if(pressed&&!previous&&gTestDebug&&gDebugVisible&&gHwnd&&GetForegroundWindow()==gHwnd){
        const bool requested=!gPatcher.MurkProbeRequested();gPatcher.RequestMurkProbe(requested);
        Log("ABYSS_MURK_PROBE_REQUEST|next_departure=%u|active_this_run=%u",requested?1u:0u,gPatcher.MurkProbeActive()?1u:0u);
    }
    previous=pressed;
#endif
}
static std::string Phase2RuntimeDebugText(){
    std::string text="\n";
    text+=gRewardApi?"奖励接口：Core 原生个人球":"奖励接口缺失";
    text+="\n奖励模块：";
    if(!gRewardHealthApi)text+="状态接口缺失";
    else if(gRewardHealth&abyss_reward_abi::InstallRejected)text+="安装失败，见 Core 日志";
    else if(gRewardHealth&abyss_reward_abi::Faulted)text+="运行失败，见 Core 日志";
    else if(gRewardHealth&abyss_reward_abi::Ready)text+="已就绪";
    else if(gRewardHealth&abyss_reward_abi::Installed)text+="已安装，等待本机背包";
    else text+="启动中";
    text+=" / N档="+std::to_string(gRewardTier)+" / 本机等级="+(gLocalLevel.valid?std::to_string(gLocalLevel.level):std::string("未知"));
    text+="\n奖励已入队="+std::to_string(gLocalRewards.Queued())+" / 待入队升级="+std::to_string(gLocalRewards.PendingLevels())+"（入队不代表领取）";
    text+="\n黄金种子：";
    if(!gSeedApi)text+="接口缺失";
    else if(gSeedStatus&abyss_reward_abi::SeedFailed)text+="发放或消耗失败，见 Core 日志";
    else if(gSeedStatus&abyss_reward_abi::Ended)text+="本局结束，原生清理";
    else if(gSeedStatus&abyss_reward_abi::OpeningGranted)text+="原生开局背包已回读";
    else if(gSeedStatus&abyss_reward_abi::Prepared)text+="等待原生开局";
    else text+="等待本机背包就绪";
#if defined(ABYSS_RED_REWARD_TESTS)
    text+="\n红皮测试：生成倍率 ×20（受候选数上限限制）；难度 Lv1 起必掉个人球";
    text+="\n原生红皮模式="+(gNativeRedSpawn.valid?std::to_string(gNativeRedSpawn.mode):std::string("未知"))+"（生成条件为 2；深度未推测）";
#endif
#if defined(ABYSS_TEST_PROBES)
    text+="\n暗痕探针：";
    if(gPatcher.MurkProbeActive())text+="开（本局已生效）";
    else if(gPatcher.MurkProbeRequested())text+="开（下次出击生效）";
    else text+="关";
    text+=" / F8 面板按 P 切换；当前远征不改写";
#endif
    if(gRun.active){const auto panel=abyss::ScaleRun(gRuntimeLayers);char buffer[512]{};
        snprintf(buffer,sizeof buffer,"\n玩家 HP x%.2f / 攻击 x%.2f / 承伤 x%.2f / 精力消耗 x%.2f\n圣杯 x%.2f / 其他治疗 x%.2f / 绝招回复 x%.2f / 卢恩 x%.2f / 异常抗性 %+d",
            panel.health,panel.attack,panel.damageTaken,panel.stamina,panel.flask,panel.heal,panel.ultimate,panel.rune,panel.statusResist);text+=buffer;
    }
    return text;
}
