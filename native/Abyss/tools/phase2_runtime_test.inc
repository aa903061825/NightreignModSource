// Included by entry_test.cpp after its private-buffer helpers. Production runtime
// code is already included there; only the Core ABI boundary is substituted.
static int levelReaderCases=0,handoffCases=0,rewardRuntimeCases=0,discoveryLayouts=0;
struct LevelFixture {
    Block manager{4096},data{4096};
    bool wrongTimestamp=false,missingManager=false;int corruptSignature=-1,levelReads=0;
    bool tearLevel=false,tearData=false;int managerReads=0;
    LevelFixture(){Reset();}
    void Reset(){
        manager.Put<uintptr_t>(8,reinterpret_cast<uintptr_t>(data.p));
        data.Put<uintptr_t>(0,fakeImage+abyss_native_contract::playerDataVtableRva);
        data.Put<int>(8,1);data.Put<int>(0x68,1);levelReads=0;managerReads=0;
        missingManager=tearLevel=tearData=false;
    }
    static bool Read(void* context,uintptr_t address,void* output,size_t size){
        auto& f=*static_cast<LevelFixture*>(context);using namespace abyss_native_contract;
        if(address==fakeImage&&size==sizeof(IMAGE_DOS_HEADER)){IMAGE_DOS_HEADER h{};h.e_magic=IMAGE_DOS_SIGNATURE;h.e_lfanew=0x80;memcpy(output,&h,size);return true;}
        if(address==fakeImage+0x80&&size==sizeof(IMAGE_NT_HEADERS64)){IMAGE_NT_HEADERS64 h{};h.Signature=IMAGE_NT_SIGNATURE;h.FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;h.OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;h.FileHeader.TimeDateStamp=gameTimestamp+(f.wrongTimestamp?1:0);h.OptionalHeader.SizeOfImage=gameImageSize;memcpy(output,&h,size);return true;}
        for(size_t i=0;i<std::size(signatures);++i){const auto& s=signatures[i];if(address==fakeImage+s.rva&&size==s.size){memcpy(output,s.bytes.data(),size);if(int(i)==f.corruptSignature)static_cast<uint8_t*>(output)[0]^=1;return true;}}
        if(address==fakeImage+managerRva&&size==sizeof(uintptr_t)){
            if(f.missingManager)return false;
            const uintptr_t p=f.tearData&&++f.managerReads>1?0:reinterpret_cast<uintptr_t>(f.manager.p);memcpy(output,&p,size);return true;
        }
        if(address==reinterpret_cast<uintptr_t>(f.data.p)+levelOffset&&++f.levelReads==2&&f.tearLevel)f.data.Put<int>(levelOffset,9);
        return abyss_menu::ReadProcess(nullptr,address,output,size);
    }
};
static void TestLevelReader(){
    LevelFixture f;Check(abyss_player_level::GuardGame(fakeImage,LevelFixture::Read,&f),"level ABI contract rejected actual fixture signatures");
    f.wrongTimestamp=true;Check(!abyss_player_level::GuardGame(fakeImage,LevelFixture::Read,&f),"changed native executable accepted");f.wrongTimestamp=false;
    for(size_t i=0;i<std::size(abyss_native_contract::signatures);++i){f.corruptSignature=int(i);Check(!abyss_player_level::GuardGame(fakeImage,LevelFixture::Read,&f),"changed level/native signature accepted");}f.corruptSignature=-1;
    const auto inspect=[&](){return abyss_player_level::Inspect(fakeImage,LevelFixture::Read,&f);};
    for(int slot=0;slot<=6;++slot)for(int level:{1,2,15,30,60,999}){
        f.Reset();f.data.Put<int>(8,slot);f.data.Put<int>(0x68,level);
        const std::vector<uint8_t> before(f.data.p,f.data.p+f.data.size);const auto s=inspect();
        Check(s.valid&&s.level==level&&s.slot==std::max(1,slot)&&s.data==reinterpret_cast<uintptr_t>(f.data.p),"local player level/slot differs");
        Check(!memcmp(before.data(),f.data.p,before.size()),"level reader modified player data");++levelReaderCases;
    }
    for(int level:{-2147483647,-1,0,1000,2147483647}){f.Reset();f.data.Put<int>(0x68,level);Check(!inspect().valid,"invalid level accepted");++levelReaderCases;}
    for(int slot:{-1,7,2147483647}){f.Reset();f.data.Put<int>(8,slot);Check(!inspect().valid,"non-local slot accepted");++levelReaderCases;}
    f.Reset();f.data.Put<uintptr_t>(0,1);Check(!inspect().valid,"wrong player-data vtable accepted");++levelReaderCases;
    f.Reset();f.manager.Put<uintptr_t>(8,0);Check(!inspect().valid,"null player-data accepted");++levelReaderCases;
    f.Reset();f.missingManager=true;Check(!inspect().valid,"unavailable global accepted");++levelReaderCases;
    f.Reset();f.tearLevel=true;Check(!inspect().valid,"torn level snapshot accepted");++levelReaderCases;
    f.Reset();f.tearData=true;Check(!inspect().valid,"replaced local manager snapshot accepted");++levelReaderCases;
    f.Reset();
    for(uint8_t mode:{uint8_t(0),uint8_t(1),uint8_t(2),uint8_t(3)}){
        f.manager.Put<uint8_t>(abyss_red_spawn::ModeOffset,mode);
        const std::vector<uint8_t> bytes(f.manager.p,f.manager.p+f.manager.size);
        const auto native=abyss_red_spawn::Inspect(fakeImage,LevelFixture::Read,&f);
        Check(native.valid&&native.mode==mode,"red native mode must read manager+DA, not player-data or N mode");
        Check(!memcmp(bytes.data(),f.manager.p,bytes.size()),"red native mode probe wrote the manager");
    }
    f.missingManager=true;Check(!abyss_red_spawn::Inspect(fakeImage,LevelFixture::Read,&f).valid,"unavailable native manager reported a red mode");
    f.Reset();DWORD old=0;Check(VirtualProtect(f.data.p,f.data.size,PAGE_READONLY,&old)!=0,"level readonly fixture setup failed");
    Check(inspect().valid,"read-only player data rejected");DWORD ignored=0;Check(VirtualProtect(f.data.p,f.data.size,old,&ignored)!=0,"level fixture protection restore failed");++levelReaderCases;
}
struct RuntimeFlags {
    Block block{4096};int shift=0;bool msb=true;
    explicit RuntimeFlags(int alignment=0,bool big=true):shift(alignment),msb(big){
        memset(block.p,0xa6,block.size);for(int f=7000;f<=7999;++f)Set(f,false);
        for(int i=0;i<abyss::kBeaconCount;++i)Set(abyss::kBeaconFirst+i,(abyss::kBeaconPattern>>(abyss::kBeaconCount-1-i))&1);
        Set(abyss::kVersionFlag,true);
    }
    int Position(int flag)const{return shift+flag-7000;}
    uint8_t Mask(int flag)const{return msb?uint8_t(0x80>>(Position(flag)%8)):uint8_t(1<<(Position(flag)%8));}
    uint8_t* Byte(int flag){return block.p+128+Position(flag)/8;}
    void Set(int flag,bool value){auto* at=Byte(flag);const auto mask=Mask(flag);*at=value?uint8_t(*at|mask):uint8_t(*at&~mask);}
    int Get(int flag){return (*Byte(flag)&Mask(flag))!=0;}
    std::span<uint8_t> Span(){return {block.p+128,size_t((shift+1007)/8)};}
    std::vector<uint8_t> Bytes(){return {block.p,block.p+block.size};}
    void Network(bool mode,const abyss::Layers& layers){Set(abyss::kVersionFlag,false);const auto packet=abyss::EncodeLayers(mode,layers);for(int b=0;b<abyss::kProtocolPayloadBits;++b)Set(abyss::NetworkFlag(b),packet[b]!=0);Set(abyss::kVersionFlag,true);}
    bool OnlyDiscoveryChanged(const std::vector<uint8_t>& before){
        for(size_t i=0;i<block.size;++i){const uint8_t allowed=i==size_t(128+Position(7002)/8)?Mask(7002):0;if(((before[i]^block.p[i])&~allowed)!=0)return false;}return true;
    }
};
static void TestDiscoveryGate(){
    for(int shift=0;shift<8;++shift)for(bool msb:{false,true}){
        RuntimeFlags b(shift,msb);FlagReader flags;Check(flags.AttachForTest(b.Span(),shift,msb),"discovery flag layout rejected");
        for(bool host:{false,true}){b.Set(abyss::kHostFlag,host);auto before=b.Bytes();
            Check(flags.SetDiscovery(true)&&b.Get(7002)==1,"local discovery gate refused host/client");
            Check(b.OnlyDiscoveryChanged(before),"discovery write corrupted protocol or neighbor bits");
            Check(flags.SetDiscovery(false)&&b.Get(7002)==0&&b.Bytes()==before,"discovery gate did not restore exact bytes");
        }
        b.Set(abyss::kVersionFlag,false);auto before=b.Bytes();Check(!flags.SetDiscovery(true)&&b.Bytes()==before,"unpublished N version enabled discovery");
        b.Set(abyss::kVersionFlag,true);DWORD old=0;Check(VirtualProtect(b.block.p,b.block.size,PAGE_READONLY,&old)!=0,"gate readonly setup failed");
        Check(!flags.SetDiscovery(true),"readonly gate allocation was written");DWORD ignored=0;Check(VirtualProtect(b.block.p,b.block.size,old,&ignored)!=0,"gate protection restore failed");++discoveryLayouts;
    }
}
static std::vector<std::pair<uint32_t,uint32_t>> runtimeRewards;
static uint32_t runtimeRewardResult=static_cast<uint32_t>(abyss_reward_abi::Result::Queued);
static uint32_t __cdecl RuntimeRewardMock(uint32_t lot,uint32_t reason){
    if(runtimeRewardResult==static_cast<uint32_t>(abyss_reward_abi::Result::Queued))runtimeRewards.emplace_back(lot,reason);
    return runtimeRewardResult;
}
static uint32_t runtimeSeedToken=0,runtimeSeedStatus=0,runtimeSeedPrepare=0,runtimeSeedGrant=0,runtimeSeedEnd=0;
static uint32_t runtimeSeedResult=1;
static bool runtimeSeedPreparePending=false,runtimeSeedGrantPending=false,runtimeSeedEndPending=false;
static int runtimeSeedInventory=0;
static uint32_t runtimeTalismanToken=0,runtimeTalismanStatus=0,runtimeTalismanGrant=0;
static bool runtimeTalismanPending=false;
static int runtimeTalismanInventory=0;
static uint32_t runtimeContextToken=0,runtimeContextTier=0,runtimeContextConfirm=0;
static bool runtimeContextActive=false;
static uint32_t __cdecl RuntimeContextMock(uint32_t action,uint32_t token,uint32_t tier){
    using namespace abyss_reward_abi;
    runtimeContextToken=token;runtimeContextTier=tier;
    runtimeContextActive=action==uint32_t(ContextAction::ConfirmActive)||action==uint32_t(ContextAction::ConfirmRedTestActive);
    if(runtimeContextActive)++runtimeContextConfirm;
    return uint32_t(Result::Queued);
}
static uint32_t __cdecl RuntimeTalismanMock(uint32_t action,uint32_t token){
    using namespace abyss_reward_abi;
    if(action==static_cast<uint32_t>(TalismanAction::Query))return runtimeTalismanToken==token?runtimeTalismanStatus:0;
    if(runtimeSeedToken!=token||runtimeSeedEndPending||(runtimeSeedStatus&Ended))return static_cast<uint32_t>(Result::NotReady);
    if(runtimeTalismanToken!=token){runtimeTalismanToken=token;runtimeTalismanStatus=0;}
    if(!runtimeTalismanStatus){++runtimeTalismanGrant;runtimeTalismanStatus=TalismanPending;runtimeTalismanPending=true;}
    return static_cast<uint32_t>(Result::Queued);
}
static uint32_t __cdecl RuntimeSeedMock(uint32_t action,uint32_t token){
    using namespace abyss_reward_abi;
    if(action==static_cast<uint32_t>(SeedAction::Query))return token==runtimeSeedToken?runtimeSeedStatus:0;
    if(runtimeSeedResult!=static_cast<uint32_t>(Result::Queued))return runtimeSeedResult;
    if(action==static_cast<uint32_t>(SeedAction::PrepareRun)){
        if(runtimeSeedToken!=token){runtimeSeedToken=token;runtimeSeedStatus=0;++runtimeSeedPrepare;runtimeSeedPreparePending=true;runtimeSeedGrantPending=runtimeSeedEndPending=false;}
    }else if(token!=runtimeSeedToken)return static_cast<uint32_t>(Result::NotReady);
    else if(action==static_cast<uint32_t>(SeedAction::GrantOpening)){
        if(!(runtimeSeedStatus&Prepared))return static_cast<uint32_t>(Result::NotReady);
        ++runtimeSeedGrant;runtimeSeedGrantPending=true;
    }else if(action==static_cast<uint32_t>(SeedAction::EndRun)){
        ++runtimeSeedEnd;runtimeSeedEndPending=true;runtimeSeedPreparePending=runtimeSeedGrantPending=false;
    }
    return static_cast<uint32_t>(Result::Queued);
}
// This substitutes only the lifecycle ABI consumer. The production Core
// inventory/update-thread boundary is covered by phase2_reward_test.cpp.
static void RuntimeSeedConsumer(){
    using namespace abyss_reward_abi;
    if(runtimeSeedPreparePending){runtimeSeedPreparePending=false;runtimeSeedInventory=0;runtimeSeedStatus=Prepared;}
    if(runtimeSeedGrantPending){runtimeSeedGrantPending=false;runtimeSeedInventory=1;runtimeSeedStatus|=OpeningGranted;}
    if(runtimeSeedEndPending){runtimeSeedEndPending=false;runtimeSeedInventory=0;runtimeSeedStatus|=Ended;}
    if(runtimeTalismanPending){runtimeTalismanPending=false;++runtimeTalismanInventory;runtimeTalismanStatus=TalismanGranted;}
}
static void ResetRuntimeRewardMocks(){
    gSessionAllowed=true; // This fixture explicitly grants the separate native-session boundary.
    runtimeRewards.clear();runtimeRewardResult=runtimeSeedResult=1;gRewardApi=RuntimeRewardMock;gSeedApi=RuntimeSeedMock;
    gRewardContextApi=RuntimeContextMock;runtimeContextToken=runtimeContextTier=runtimeContextConfirm=0;runtimeContextActive=false;
    runtimeTalismanToken=runtimeTalismanStatus=runtimeTalismanGrant=0;runtimeTalismanPending=false;runtimeTalismanInventory=0;
    runtimeSeedToken=runtimeSeedStatus=runtimeSeedPrepare=runtimeSeedGrant=runtimeSeedEnd=0;
    runtimeSeedPreparePending=runtimeSeedGrantPending=runtimeSeedEndPending=false;runtimeSeedInventory=5;
}
static abyss::Layers TierLayers(int tier){
    // Health layers are worth two points, attack layers one. Hit the exact
    // boundaries independently of the implementation's threshold array.
    constexpr int points[]={0,10,25,50,80,120};
    Check(tier>=0&&tier<6,"bad reward tier fixture");
    abyss::Layers result{};
    result[0]=std::int8_t(points[tier]/2);
    result[1]=std::int8_t(points[tier]%2);
    Check(abyss::DifficultyPoints(result)==points[tier],"incorrect weighted points");
    Check(abyss::ValidLayers(result)&&abyss::DifficultyLevel(result)==tier,"fixture tier model differs");return result;
}
static void TestRuntimeRewards(const std::filesystem::path& raw){
    std::array<std::vector<uint8_t>,abyss::kManagedParamCount> buffers;std::array<std::span<uint8_t>,abyss::kManagedParamCount> spans;
    for(int i=0;i<abyss::kManagedParamCount;++i){buffers[i]=Load(raw/(std::string(abyss::kManagedParamNames[i])+".param"));spans[i]=buffers[i];}
    const auto before=buffers;Check(gPatcher.AttachAllForTest(spans),"six production reward PARAMs rejected");
    RuntimeFlags flags;Check(gFlags.AttachForTest(flags.Span(),0,true),"runtime N beacon rejected");
    ResetDeparture();gRun={};ResetLocalRewards();ResetRuntimeRewardMocks();
    flags.Set(abyss::kVersionFlag,false);abyss::ExpeditionObservation startup{};
    UpdateLocalRewards(startup,-1);
    Check(runtimeSeedPrepare==1&&runtimeSeedEnd==1&&runtimeSeedInventory==5&&runtimeRewards.empty(),"restart cleanup depended on an active run or published N");
    RuntimeSeedConsumer();UpdateLocalRewards(startup,-1);
    Check(runtimeSeedInventory==0&&(gSeedStatus&abyss_reward_abi::Ended)&&runtimeRewards.empty(),"saved prior-run seeds survived startup cleanup");
    for(bool client:{false,true})for(int tier=0;tier<6;++tier){
        ResetDeparture();ResetLocalRewards();ResetRuntimeRewardMocks();gClient=client;
        flags.Set(abyss::kHostFlag,!client);flags.Set(abyss::kSoloFlag,false);
        const auto network=TierLayers(tier);flags.Network(true,network);
        // Deliberately disagree with the UI/L state: rewards MUST come from N.
        gRuntimeLayers=TierLayers(tier==0?5:0);Check(gRun.Begin(network,0,client),"runtime session fixture begin failed");gRun.confirmed=true;
        Check(gPatcher.Apply(network,false),"runtime production PARAM apply failed");
        abyss::ExpeditionObservation o{};o.known=true;o.day1=true;
        UpdateLocalRewards(o,1);Check(runtimeRewards.empty()&&flags.Get(7002)==0&&runtimeTalismanGrant==0,"unsettled N packet awarded a reward");
        Check(!runtimeContextActive&&runtimeContextConfirm==0,"unsettled N published an authoritative context");
        Check(runtimeSeedPrepare==1&&runtimeSeedInventory==5&&gSeedStatus==0,"prepare scheduling was credited as inventory cleanup");
        RuntimeSeedConsumer();Check(runtimeSeedInventory==0,"prior-run seeds survived preparation");
        UpdateLocalRewards(o,1);const size_t opening=tier>=2?1:0;
        Check(runtimeContextActive&&runtimeContextToken==gSeedRunToken&&runtimeContextTier==uint32_t(tier),"active context did not use confirmed stable N/run token");
        const size_t talisman=0; // the opening talisman moved to the native carry (AbyssNativeOpeningTests)
        Check(runtimeRewards.empty()&&runtimeSeedGrant==opening&&flags.Get(7002)==0&&runtimeTalismanGrant==talisman,"N tier did not drive opening talisman/seed locally, or retained old discovery");
        Check(runtimeSeedInventory==0&&!(gSeedStatus&abyss_reward_abi::OpeningGranted),"opening admission was credited as inventory receipt");
        RuntimeSeedConsumer();
        for(int i=0;i<10;++i)UpdateLocalRewards(o,1);
        Check(runtimeRewards.empty()&&runtimeSeedGrant==opening&&runtimeSeedInventory==int(opening)&&runtimeTalismanGrant==talisman&&runtimeTalismanInventory==int(talisman),"opening talisman, seed or spawn ball repeated");
        // Level-up orbs have been retired. Even at the top tested tier, a
        // multi-level jump and a reset must advance the level without queuing items.
        UpdateLocalRewards(o,5);
        Check(runtimeRewards.empty()&&gLocalRewards.ObservedLevel()==5&&gLocalRewards.PendingLevels()==0,
              "level gain manufactured a reward or left an unclaimed level");
        UpdateLocalRewards(o,-1);UpdateLocalRewards(o,1);UpdateLocalRewards(o,5);
        Check(runtimeRewards.empty()&&gLocalRewards.ObservedLevel()==5&&gLocalRewards.PendingLevels()==0,
              "unknown/decreased/repeated level duplicated reward");
        o.day1=false;o.day2=true;UpdateLocalRewards(o,5);const size_t dayBonus=tier>=4?1:0;
        Check(runtimeRewards.size()==dayBonus,"day-two reward count differs");
        if(dayBonus)Check(runtimeRewards.back()==std::pair<uint32_t,uint32_t>{21400000u,2},"day-two purple lot or reason differs");
        o.day2=false;o.day3=true;UpdateLocalRewards(o,5);
        Check(runtimeRewards.size()==2*dayBonus,"day-three reward count differs");
        if(dayBonus)Check(runtimeRewards.back()==std::pair<uint32_t,uint32_t>{21400000u,3},"day-three purple lot or reason differs");
        const auto count=runtimeRewards.size();for(int i=0;i<5;++i)UpdateLocalRewards(o,5);Check(runtimeRewards.size()==count,"day reward repeated");
        o.hub=true;UpdateLocalRewards(o,8);Check(runtimeRewards.size()==count&&flags.Get(7002)==0,"hub gained a reward or retained discovery");
        o.hub=false;o.day3=false;o.day1=true;flags.Set(abyss::kVersionFlag,false);UpdateLocalRewards(o,8);
        Check(runtimeRewards.size()==count&&flags.Get(7002)==0,"stale/unpublished protocol awarded a reward");
        flags.Set(abyss::kVersionFlag,true);runtimeSeedInventory=4;ResetLocalRewards();UpdateLocalRewards(o,8);RuntimeSeedConsumer();UpdateLocalRewards(o,8);RuntimeSeedConsumer();UpdateLocalRewards(o,8);
        Check(runtimeRewards.size()==count&&runtimeSeedGrant==2*opening&&runtimeSeedInventory==int(opening)&&gLocalRewards.PendingLevels()==0&&runtimeTalismanGrant==2*talisman&&runtimeTalismanInventory==int(2*talisman),"new run lost opening talisman/seed, retained old seeds or replayed old levels");
        gRun={};UpdateLocalRewards(o,-1);Check(runtimeSeedEnd==1,"ended run did not request local cleanup");RuntimeSeedConsumer();Check(runtimeSeedInventory==0,"ended run retained seeds");
        gPatcher.Restore();Check(buffers==before,"runtime reward tier did not restore all six PARAM byte arrays");++rewardRuntimeCases;
    }
    for(int blocked=0;blocked<7;++blocked){
        ResetDeparture();ResetLocalRewards();ResetRuntimeRewardMocks();gRun={};const auto tier1=TierLayers(1);
        flags.Network(blocked!=6,tier1);Check(gRun.Begin(tier1,0,false),"talisman gate fixture begin failed");gRun.confirmed=blocked!=5;
        if(blocked!=4)Check(gPatcher.Apply(tier1,false),"talisman gate fixture PARAM apply failed");
        abyss::ExpeditionObservation denied{};denied.known=blocked!=0;denied.hub=blocked==1;denied.won=blocked==2;denied.lost=blocked==3;
        UpdateLocalRewards(denied,1);RuntimeSeedConsumer();UpdateLocalRewards(denied,1);RuntimeSeedConsumer();UpdateLocalRewards(denied,1);
        Check(runtimeTalismanGrant==0&&runtimeTalismanInventory==0&&flags.Get(7002)==0,"unknown, hub, ended, unconfirmed, unapplied or disabled expedition received first-tier talisman");
        Check(!runtimeContextActive,"denied expedition published an active reward context");
        gPatcher.Restore();Check(buffers==before,"denied talisman case leaked PARAM writes");
    }
    ResetDeparture();ResetLocalRewards();const auto tier4=TierLayers(4);flags.Network(true,tier4);gRuntimeLayers=tier4;Check(gRun.Begin(tier4,0,false),"missing ABI fixture begin failed");gRun.confirmed=true;Check(gPatcher.Apply(tier4,false),"missing ABI fixture PARAM apply failed");
    abyss::ExpeditionObservation o{};o.known=true;o.day1=true;ResetRuntimeRewardMocks();gRewardApi=nullptr;gRewardApiRetryAt=testNow+100000;
    UpdateLocalRewards(o,1);UpdateLocalRewards(o,1);Check(gLocalRewards.Queued()==0&&runtimeRewards.empty(),"missing Core ABI credited reward");
    Check(Phase2RuntimeDebugText().find("奖励接口缺失")!=std::string::npos,"missing ABI F8 message absent");
    gRewardApi=RuntimeRewardMock;runtimeRewardResult=1;RuntimeSeedConsumer();UpdateLocalRewards(o,1);Check(runtimeRewards.empty()&&runtimeSeedGrant==1,"seed recovery manufactured an opening sphere");
    // Force backpressure on both remaining day-end payouts. A failed admission
    // must not consume either event, and retries must pay them in order only once.
    o.day1=false;o.day2=true;o.day3=true;runtimeRewardResult=3;UpdateLocalRewards(o,4);
    Check(gLocalRewards.LastResult()==abyss_reward_abi::Result::QueueFull&&gLocalRewards.Queued()==0&&runtimeRewards.empty(),
          "queue-full consumed a day-end reward");
    runtimeRewardResult=1;UpdateLocalRewards(o,4);UpdateLocalRewards(o,4);
    Check(gLocalRewards.Queued()==2&&gLocalRewards.PendingLevels()==0&&
          runtimeRewards==std::vector<std::pair<uint32_t,uint32_t>>{{21400000u,2},{21400000u,3}},
          "queue-full recovery duplicated, reordered or lost day-end rewards");
    ++rewardRuntimeCases;gPatcher.Restore();Check(buffers==before,"missing ABI test leaked PARAM writes");
    ResetLocalRewards();gRun={};gRewardApi=gSeedApi=nullptr;gRewardContextApi=nullptr;
}
static void TestHandoff(){
    SortieState gone{};gone.visible=false;
    for(int reason=0;reason<3;++reason){
        ResetDeparture();gRuntimeLayers={};gDepartureBeginFrame=gFrameNo;gDepartureHandoff.Begin(testNow);gAuto.phase=5;
        AutoStarted();Check(gAuto.phase==0&&gDepartureHandoff.Active()&&AutoDepartState()==1,"list submission prematurely ended departure veil");
        testNow+=500;UpdateDepartureHandoff(gone);Check(AutoDepartState()==1,"handoff vanished before hero/list/timeout evidence");
        if(reason==0){Check(gDepartureHandoff.Observe(testNow,false,true)==abyss::DepartureHandoff::End::CharacterSelect,"hero select did not terminate handoff");Check(!gDepartureHandoff.Active(),"hero completion veil remained");}
        if(reason==1){SortieState list{};list.visible=true;UpdateDepartureHandoff(list);Check(!gRun.active&&AutoDepartState()==3,"reopened native list did not expose retryable failure");}
        if(reason==2){testNow+=9500;UpdateDepartureHandoff(gone);Check(!gRun.active&&AutoDepartState()==3,"ten-second handoff timeout did not expose retryable failure");}
        ++handoffCases;
    }
    ResetDeparture();gDepartureHandoff.Begin(testNow);AutoAbort("offline handoff abort");Check(!gDepartureHandoff.Active()&&AutoDepartState()==3,"abort did not release handoff state");++handoffCases;gRun={};
}

static int nativeIdCases=0,autoTargetCases=0;
static void TestNativeIds(){
    using namespace abyss_menu_contract;Block b(0x10000);
    constexpr int fixtureOnlyAbyssId=2000; // not a registry allocation or shipped PARAM ID
    for(int n:{2,9,19,64})for(int deep:{0,n/2,n-1}){
        const int abyss=(deep+1)%n;SetupMenu(b,n,n-1);
        b.Put<int>(0xa000+deep*rowStride+rowTargetOffset,100);
        b.Put<int>(0xa000+abyss*rowStride+rowTargetOffset,fixtureOnlyAbyssId);
        for(int selected:{0,deep,abyss,n-1}){
            b.Put<int>(nativeSelectedOffset,selected);
            const auto before=std::vector<uint8_t>(b.p,b.p+b.size);
            const auto s=abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(b.p),abyss_menu::ReadProcess,nullptr,fixtureOnlyAbyssId);
            int id=-1;memcpy(&id,b.p+0xa000+selected*rowStride+rowTargetOffset,sizeof id);
            Check(s.confirmed()&&s.deepNightIndex==deep&&s.abyssIndex==abyss&&s.selectedId==id,"dual native ID lookup depended on last row or cursor");
            Check(!memcmp(before.data(),b.p,b.size),"native ID reader wrote menu/cursor bytes");++nativeIdCases;
        }
        b.Put<int>(0xa000+abyss*rowStride+rowTargetOffset,abyss);
        Check(abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(b.p),abyss_menu::ReadProcess,nullptr,fixtureOnlyAbyssId).status==abyss_menu::Status::MissingAbyss,"strict native mode accepted missing Abyss row");
        Check(abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(b.p)).confirmed(),"explicit legacy fallback rejected non-last row 100");++nativeIdCases;
        b.Put<int>(0xa000+abyss*rowStride+rowTargetOffset,100);
        Check(abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(b.p)).status==abyss_menu::Status::AmbiguousTarget,"duplicate ID 100 accepted");++nativeIdCases;
    }
    for(int target:{0,4,8})for(int selected:{0,4,8,9}){
        ResetDeparture();NativeMenuFixture menu(target);menu.dialog.Put<int>(nativeSelectedOffset,selected);
        const auto before=abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(menu.dialog.p),abyss_menu::ReadProcess,nullptr,3000);
        const bool queued=abyss_departure::runtime.Request(reinterpret_cast<uintptr_t>(menu.dialog.p),0x1000+target*16+selected);
        Check(queued==(selected==9),"unbound ordinary row passed request-origin guard");
        const bool prepared=queued&&abyss_departure::runtime.Prepare(reinterpret_cast<uintptr_t>(menu.dialog.p));
        Check(prepared==(selected==9),"native internal staging accepted an ordinary visible row or refused custom row");
        const auto snap=abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(menu.dialog.p),abyss_menu::ReadProcess,nullptr,3000);
        abyss_departure::Targets targets{};
        Check(snap.selected==selected&&snap.selectedId==before.selectedId&&
              abyss_departure::ReadTargets(reinterpret_cast<uintptr_t>(menu.dialog.p),targets)&&
              (!prepared||abyss_departure::OnlyDeepNight(targets))&&menu.changedCalls==0&&menu.toggleCalls==0&&sentKeys.empty(),
              "native preparation changed the visible row or used selector automation");
        ++autoTargetCases;
    }
    ResetDeparture();
}

static void TestProbeDebugContract(){
    ParamPatcher pristine;Check(!pristine.MurkProbeRequested()&&!pristine.MurkProbeActive(),"new runtime probe is not default OFF");
    gRun={};gPatcher.RequestMurkProbe(false);gPatcher.RequestMurkProbe(true);
#if defined(ABYSS_TEST_PROBES)
    Check(gPatcher.MurkProbeRequested(),"test build cannot enable its explicit probe");
    Check(Phase2RuntimeDebugText().find("开（下次出击生效）")!=std::string::npos,"test probe pending-departure status missing");
#else
    Check(!gPatcher.MurkProbeRequested()&&!gPatcher.MurkProbeActive(),"production build enabled a test-only probe");
    Check(Phase2RuntimeDebugText().find("暗痕探针")==std::string::npos,"test probe debug action leaked into production");
#endif
    gPatcher.RequestMurkProbe(false);Check(!gPatcher.MurkProbeRequested(),"test probe request did not reset");
}
