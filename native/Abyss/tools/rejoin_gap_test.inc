// Steam room metadata and the local RF bridge are independent. Use the real
// session poll (including Block/settlement) and world hook on six private PARAMs.
static void TestRejoinGap(const std::filesystem::path& raw,bool victory){
    using namespace abyss_coop;
    // Match the guarded getter fixture in coop_resume_test.cpp, without loading the game.
    namespace nl=abyss_native_lord;
    std::array<uint8_t,256> session{};
    Block image(nl::getEverdarkRva+16);
    rejoinLordImage=reinterpret_cast<HMODULE>(image.p);
    image.Put(256,session.data());
    auto getter=[&](int rva,const uint8_t* tail){
        memcpy(image.p+rva,nl::getterHead,3);image.Put(rva+3,256-rva-7);memcpy(image.p+rva+7,tail,8);
    };
    getter(nl::getLordRva,nl::getLordTail);getter(nl::getEverdarkRva,nl::getEverdarkTail);
    ResetDeparture();
    gLog=stdout;
    gBanner.settled=false;  // RankResult defaults to a settled result even before the first run.
    std::array<std::unique_ptr<Block>,abyss::kManagedParamCount> tables{};
    std::array<std::span<uint8_t>,abyss::kManagedParamCount> inputs{};
    for(size_t i=0;i<inputs.size();++i){
        const auto bytes=Load(raw/(std::string(abyss::kManagedParamNames[i])+".param"));
        tables[i]=std::make_unique<Block>(bytes.size());
        memcpy(tables[i]->p,bytes.data(),bytes.size());inputs[i]=tables[i]->Span();
    }
    Check(gPatcher.AttachAllForTest(inputs),"private PARAM fixture");
    NativeFlagsFixture flags;flags.snapshot.role=2;flags.Outside();flags.Attach();
    abyss_opening::runtime.enabled=true;
    static abyss_reconnect::Snapshot rf{};
    rf.self=2;rf.owner=1;rf.master=rf.savedMaster=100;rf.expedition=200;rf.nativeLive=1;
    Packet run{};run.lobby=run.expedition=200;run.master=100;run.owner=run.origin=1;
    run.roster={1,2,3,4,5,6};run.rosterCount=6;run.sequence=619;run.stage=Stage::Playing;
    run.run=13220110287461186321ull;run.token=658818314;
    run.curse.on=true;run.curse.tiers[abyss_curse::Red]=3;
    run.layers=abyss_curse::DerivedLayers(run.curse.tiers);
    static std::string wire,lord;lord=EncodeLord({run.token,5,0});
    Api api{};api.matchmaking=api.user=&run;
    api.self=[](void*)->Id{return rf.self;};api.owner=[](void*,Id)->Id{return rf.owner;};
    api.count=[](void*,Id){return 6;};api.member=[](void*,Id,int i)->Id{return i+1;};
    api.data=[](void*,Id,const char* k){return !strcmp(k,SettingsKey)?wire.c_str():!strcmp(k,LordKey)?lord.c_str():"";};
    api.setData=[](void*,Id,const char*,const char*){return false;};
    api.memberData=[](void*,Id,Id,const char*){return "";};api.setMemberData=[](void*,Id,const char*,const char*){};
    api.transport=[](abyss_reconnect::Snapshot& t){t=rf;return true;};
    auto& client=abyss_coop::runtime;
    Check(client.ResetForTest(),"offline room");client.AttachForTest(api);
    auto pump=[&](unsigned ms){
        testNow+=ms;run.lobby=rf.nativeLive?200:100;++run.sequence;
        wire=Encode(run);Check(!wire.empty(),"encode six-member run");client.Pump(testNow);
    };
    auto quota=[](unsigned expected){
        std::array<uint16_t,5> q{};return gPatcher.MutationQuota(1000,q,50)&&
          std::all_of(q.begin(),q.end(),[=](uint16_t v){return v==expected;});
    };
    abyss::ExpeditionObservation day{};day.known=day.day1=true;
    const auto hub=NativeHubObservation();
    pump(1000);pump(1000);
    Check(client.Read().fresh&&client.Read().nativeLive,"live B before drop");
    gRemoteSessionToken=run.token;gRuntimeLayers=run.layers;SetRuntimeCurse(run.curse);gClient=true;
    RunBegin();gRun.Observe(day);PollSessionPermission(day,testNow);pump(200);
    Check(gRun.confirmed&&gCoopClientSawDay&&!gBanner.settled&&gPatcher.Applied()&&quota(104),"original red quota");
    rf.nativeLive=0;rf.expedition=0;pump(1000);PollSessionPermission({},testNow);
    rf.master=0;pump(8000);pump(9000);
    auto gap=client.Read();
    Check(gap.rejoinSerial==1&&!gap.fresh&&!gap.retained&&!ClientAllowed(gap,run.token,true),"expired room grace");
    Check(HoldForRejoin(gap,run.token,0,true,0,0,testNow),"hub while A absent");
    rf.master=100;++rf.generation;pump(1000);pump(3000);flags.Hub();
    const auto at=testNow;
    PollSessionPermission(hub,testNow);
    Check(gCoopRejoinHeld&&gRun.active&&!gBanner.settled&&!client.Read().terminal,"loading hub settled or blocked");
    Check(!gSessionAllowed&&!gPatcher.Applied()&&quota(26),"suspension granted play");
    const auto stale=client.Read();
    Check(stale.rejoinRetry&&!stale.retained&&!stale.fresh,"advancing A was not seen during gap");
    Check(!HoldForRejoin(stale,run.token,0,true,0,at,at+RejoinRetryHoldMs),"retry hold not bounded");
    auto bad=stale;bad.buildMismatch=true;
    Check(!HoldForRejoin(bad,run.token,0,true,0,at,testNow),"build mismatch held");
    bad=stale;bad.terminal=true;Check(!HoldForRejoin(bad,run.token,0,true,0,at,testNow),"Off held");
    bad=stale;bad.party.lobby=300;Check(!HoldForRejoin(bad,run.token,0,true,0,at,testNow),"foreign lobby held");
    for(unsigned ms:{31000u,34000u,60000u,73000u,37000u,4000u}){
        if(testNow-at==198000)rf.master=0;  // room full
        if(testNow-at==235000)rf.master=100;
        pump(ms);PollSessionPermission(hub,testNow);
        Check(gRun.active&&gCoopRejoinHeld&&!client.Read().terminal&&gCoopRejoinHeldAt==at,"retries reset or lost hold");
    }
    rf.nativeLive=1;rf.expedition=200;pump(1800);
    Packet candidate{};WorldLord source{};bool live=false;
    Check(client.WorldGenerationCandidate(candidate,live,&source)&&SameConfig(run,candidate)&&
          WorldGenerationProof(candidate,live,rf)==WorldProof::NativeB,"same B not proven before poll");
    Check(source.owner==rf.owner&&source.value.token==run.token&&source.value.lord==5,"owner nightlord lost");
    Check(!gPatcher.Applied(),"world fixture needs unapplied parameters");
    session[nl::lordOffset]=0xff;
    PrepareWorldGeneration(0x3C2A2400);
    Check(session[nl::lordOffset]==5&&!session[nl::everdarkOffset],"world did not follow owner lord");
    Check(gWorldGenerationToken==run.token&&gPatcher.Applied()&&quota(104),"world generation did not apply 104 x 5");
    PollSessionPermission(hub,testNow);
    Check(gCoopRejoinHeld&&gPatcher.Applied(),"late load hub discarded world");
    if(victory){
        // B is back, but the game still reports the loading hub. Stall the room pump only.
        const auto back=client.Read();
        Check(back.nativeLive&&(back.fresh||back.retained)&&!back.rejoinGap&&back.rejoinSerial==1,"late load poll precondition");
        testNow+=3001;
        const auto quiet=client.Read();
        Check(!quiet.fresh&&!quiet.retained&&!quiet.nativeLive&&!ClientAllowed(quiet,run.token,true),"stale snapshot authorized play");
        PollSessionPermission(hub,testNow);
        Check(gRun.active&&gCoopRejoinHeld&&gCoopRejoinHeldAt==at&&!gBanner.settled&&!client.Read().terminal,
              "stale room poll settled the same B as abandoned during loading");
        Check(!gSessionAllowed&&!HoldForRejoin(quiet,run.token,0,true,0,at,at+RejoinRetryHoldMs),"stale hold granted play or extended deadline");
        Check(!HoldForRejoin(quiet,run.token+1,0,true,0,at,testNow)&&!HoldForRejoin(quiet,run.token,0,true,1,at,testNow),
              "stale hold accepted changed token or a consumed exit");
        auto off=quiet;off.terminal=true;
        Check(!HoldForRejoin(off,run.token,0,true,0,at,testNow),"stale hold overrode terminal");
        std::cout<<"STALE_HOLD_PASS gap_ms=3001 session=0 abandoned=0 deadline_unchanged=1\n";
    }
    flags.Outside();pump(1000);PollSessionPermission(day,testNow);
    Check(gSessionAllowed&&gPatcher.Applied()&&quota(104)&&gRemoteSessionToken==run.token,"same day did not re-arm original run");
    Check(gRun.active&&!gCoopRejoinHeld&&!gCoopRejoinHeldAt&&gCoopRejoinResumedSerial==1,"day did not consume exit");
    // A real return drops B but keeps A. Without a result, wait just the
    // exit-count grace before treating it as a voluntary exit.
    day.won=victory;gRun.Observe(day);flags.Hub();rf.nativeLive=0;rf.expedition=0;pump(1000);
    PollSessionPermission(hub,testNow);
    if(!victory){
        Check(gCoopExitCountWaitAt&&gRun.active,"hub race did not await exit count");
        pump(unsigned(ExitCountGraceMs));PollSessionPermission(hub,testNow);
    }
    Check(!gRun.active&&!gCoopRejoinHeld&&gBanner.settled&&gBanner.victory==victory&&
          gBanner.abandoned==!victory,"actual hub return did not settle correctly");
    pump(250);Check(client.Read().terminal&&!client.WorldGenerationCandidate(candidate,live),"ended run not blocked");
    std::cout<<"REJOIN_GAP_PASS checks="<<checks<<" token="<<run.token
             <<" hub_ms=240800 proof=native_b action=applied quota=104x5 lord=5 victory="<<victory<<"\n";
}
