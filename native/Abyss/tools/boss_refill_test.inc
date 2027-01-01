// (player reports): a boss fought down to a sliver went back to a full bar. Living enemies
// read the HP multiplier from the PARAM row itself, so rows taken off and put back mid-fight are the refill.
// One run in its day, rows applied; then the room, RevenantFix or the lease goes quiet in every way it can.
// The rows must not change by a byte while the fight goes on, and must still go on every positive end.
struct BossRefillRoom {
    abyss_reconnect::Snapshot rf{};bool bridge=true,room=true,send=true;abyss_coop::Packet run{};std::string wire;
    static inline BossRefillRoom* at=nullptr;
    void Connect(bool owner,bool curse,std::uint32_t token){
        using namespace abyss_coop;at=this;
        rf.self=owner?1:2;rf.owner=1;rf.master=rf.savedMaster=100;rf.expedition=200;rf.nativeLive=1;
        run.lobby=run.expedition=200;run.master=100;run.owner=run.origin=1;run.roster={1,2,3,4,5};run.rosterCount=5;
        run.sequence=600;run.stage=Stage::Playing;run.run=0x51510000ull+token;run.token=token;
        if(curse){run.curse.on=true;run.curse.tiers[abyss_curse::Red]=3;run.layers=abyss_curse::DerivedLayers(run.curse.tiers);}
        else for(std::size_t i=0;i<abyss::kOptionCount;++i)run.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        Api api{};api.matchmaking=api.user=this;
        api.self=[](void*)->Id{return at->rf.self;};
        api.owner=[](void*,Id)->Id{return at->room?at->rf.owner:0;};
        api.count=[](void*,Id){return at->room?5:0;};api.member=[](void*,Id,int i)->Id{return i+1;};
        api.data=[](void*,Id,const char* k){return !strcmp(k,SettingsKey)?at->wire.c_str():"";};
        api.setData=[](void*,Id,const char* k,const char* v){if(at->rf.self==1&&!strcmp(k,SettingsKey))at->wire=v;return true;};
        api.memberData=[](void*,Id,Id,const char*){return "";};api.setMemberData=[](void*,Id,const char*,const char*){};
        api.transport=[](abyss_reconnect::Snapshot& t){t=at->rf;return at->bridge;};
        Check(runtime.ResetForTest(),"boss refill: offline room");runtime.AttachForTest(api);
    }
    void Pump(unsigned ms){
        testNow+=ms;if(rf.self!=1||wire.empty()){run.lobby=rf.nativeLive?200:100;if(send){++run.sequence;wire=abyss_coop::Encode(run);}}
        abyss_coop::runtime.Pump(testNow);
    }
};
static void TestBossRefill(const std::filesystem::path& raw,int part){
    using namespace abyss_coop;gLog=stdout;
    std::array<std::unique_ptr<Block>,abyss::kManagedParamCount> tables{};std::array<std::span<uint8_t>,abyss::kManagedParamCount> inputs{};
    for(size_t i=0;i<inputs.size();++i){
        const auto bytes=Load(raw/(std::string(abyss::kManagedParamNames[i])+".param"));
        tables[i]=std::make_unique<Block>(bytes.size());memcpy(tables[i]->p,bytes.data(),bytes.size());inputs[i]=tables[i]->Span();
    }
    Check(gPatcher.AttachAllForTest(inputs),"boss refill: private PARAM fixture");
    auto image=[&]{std::string all;for(auto& t:tables)all.append(reinterpret_cast<const char*>(t->p),t->size);return all;};
    auto same=[&](const std::string& all){std::size_t at=0;for(auto& t:tables){if(memcmp(all.data()+at,t->p,t->size))return false;at+=t->size;}return true;};
    const auto vanilla=image();
    abyss::ExpeditionObservation day{};day.known=day.day3=true;
    enum End{Stays,Goes};
    struct Case{const char* name;End end;std::function<void(BossRefillRoom&,abyss::ExpeditionObservation&)> change;bool pump=true;};
    const Case cases[]{
        {"room worker stalls",Stays,[](auto&,auto&){},false},
        {"native B unproven",Stays,[](auto& r,auto&){r.rf.nativeLive=0;r.rf.expedition=0;}},
        {"RevenantFix silent",Stays,[](auto& r,auto&){r.bridge=false;}},
        {"room gone",Stays,[](auto& r,auto&){r.room=false;}},
        {"room and B gone",Stays,[](auto& r,auto&){r.room=false;r.rf.nativeLive=0;r.rf.expedition=0;r.rf.master=0;}},
        {"room text empty",Stays,[](auto& r,auto&){r.send=false;r.wire.clear();}},
        {"heartbeat stops",Stays,[](auto& r,auto&){r.send=false;}},
        {"nightlord down",Goes,[](auto& r,auto& o){o.won=true;r.bridge=false;}},
        {"party down",Goes,[](auto& r,auto& o){o.lost=true;r.bridge=false;}},
        {"round table",Goes,[](auto& r,auto& o){o={};o.known=o.hub=true;r.rf.nativeLive=0;r.rf.expedition=0;}},
        {"another expedition",Goes,[](auto& r,auto&){r.rf.expedition=300;}},
        {"another player",Goes,[](auto& r,auto&){r.rf.self=3;}},
        {"owner off",Goes,[](auto& r,auto&){r.run.stage=Stage::Off;}},
        {"next run",Goes,[](auto& r,auto&){r.run.token+=1000;r.run.run+=1000;r.run.expedition=r.rf.expedition=300;}},
    };
    unsigned stays=0,goes=0,failed=0;std::uint32_t token=0x5A5A9000u;
    const int owner=part/2%2,curse=part%2;const bool whole=part>=4;token+=unsigned(part)*100;
    if(part==8){
        for(int curse=0;curse<2;++curse)for(int end=0;end<3;++end){   // 0 the publication stalls for 5 s, 1 won, 2 back at the round table
            ResetDeparture();gBanner.settled=false;gPatcher.Restore();gAppliedLater=false;gCoopClientLobby=gCoopClientOwner=0;gWorldGenerationToken=0;
            Check(runtime.ResetForTest(),"boss refill: no room");
            NativeFlagsFixture flags;flags.Outside();flags.Set(abyss::kDay1Flag,false);flags.Set(abyss::kDay3Flag,true);flags.Attach();
            abyss_opening::runtime.enabled=true;
            abyss::Layers layers{};abyss_curse::Spec spec{};
            if(curse){spec.on=true;spec.tiers[abyss_curse::Red]=3;layers=abyss_curse::DerivedLayers(spec.tiers);}
            else for(std::size_t i=0;i<abyss::kOptionCount;++i)layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
            gRuntimeLayers=gCommitLayers=layers;SetRuntimeCurse(spec);gHostSessionToken=0x5A5AA000u+unsigned(curse*10+end);gCommitted=true;gSessionHostData=flags.snapshot.data;
            RunBegin();gRun.Observe(day);gRun.Observe(day);
            unsigned swaps=0;bool suspended=false;std::string last;
            auto poll=[&](bool publish){testNow+=250;if(publish)flags.Publish();else flags.Set(abyss::kVersionFlag,false);RunPoll(true);
                if(!last.empty()&&!same(last)){++swaps;last=image();}if(!gSessionAllowed)suspended=true;};
            for(int i=0;i<6;++i)poll(true);
            if(!(gRun.active&&gRun.confirmed&&gSessionAllowed&&gPatcher.Applied())){
                printf("BOSS_REFILL_SETUP|solo|curse=%d|active=%u|confirmed=%u|allowed=%u|applied=%u\n",curse,unsigned(gRun.active),unsigned(gRun.confirmed),unsigned(gSessionAllowed.load()),unsigned(gPatcher.Applied()));
                throw std::runtime_error("boss refill: the solo fight did not come up");
            }
            last=image();const auto fight=last;suspended=false;bool ok;
            if(!end){for(int i=0;i<20;++i)poll(false);const bool gap=suspended;for(int i=0;i<8;++i)poll(true);ok=gap&&!swaps&&same(fight)&&gSessionAllowed;if(ok)++stays;}
            else{if(end==1)flags.Set(abyss::kWonFlag,true);for(int i=0;i<4;++i)poll(true);flags.Hub();for(int i=0;i<30;++i)poll(true);ok=same(vanilla)&&swaps==1;if(ok)++goes;}
            if(!ok)++failed;
            printf("BOSS_REFILL|%s|solo / %s / %s|swaps=%u|suspended=%u|allowed_after=%u\n",ok?"ok":"FAIL",curse?"shenyuan":"yongye",end?end==1?"won, then hub":"hub":"publication stalls",swaps,unsigned(suspended),unsigned(gSessionAllowed.load()));
        }
    }else
    for(const auto& c:cases){
        // The owner writes the room text itself: these two only exist for a member.
        if(owner&&(!strcmp(c.name,"owner off")||!strcmp(c.name,"next run")))continue;
        ResetDeparture();gBanner.settled=false;gPatcher.Restore();gAppliedLater=false;gCoopClientLobby=gCoopClientOwner=0;gCoopClientSawDay=false;
        gCoopClientArmedToken=0;gCoopRejoinHeldAt=0;gCoopRejoinResumedSerial=0;gCoopExitCountWaitAt=0;gWorldGenerationToken=0;
        NativeFlagsFixture flags;flags.snapshot.role=owner?1:2;flags.Outside();flags.Set(abyss::kDay1Flag,false);flags.Set(abyss::kDay3Flag,true);flags.runView=owner!=0;flags.Attach();
        abyss_opening::runtime.enabled=true;
        BossRefillRoom r;r.Connect(owner!=0,curse!=0,++token);r.Pump(1000);r.Pump(1000);
        gRemoteSessionToken=r.run.token;gRuntimeLayers=r.run.layers;SetRuntimeCurse(r.run.curse);gClient=true;
        RunBegin();auto o=day;gRun.Observe(o);gRun.Observe(o);
        auto step=[&]{
            if(!whole){gRun.Observe(o);PollSessionPermission(o,testNow);return;}
            flags.Set(abyss::kHubFlag,o.hub);flags.Set(abyss::kDay3Flag,o.day3);flags.Set(abyss::kWonFlag,o.won);flags.Set(abyss::kLostFlag,o.lost);RunPoll(true);
        };
        for(int i=0;i<5;++i){r.Pump(200);step();}
        const auto fight=image();const auto s=runtime.Read();
        const std::string who=std::string(whole?"whole poll / ":"")+(owner?"owner":"member")+(curse?" / shenyuan / ":" / yongye / ")+c.name;
        if(!(gRun.active&&gRun.confirmed&&gSessionAllowed&&gPatcher.Applied()&&fight!=vanilla)){
            printf("BOSS_REFILL_SETUP|%s|active=%u|confirmed=%u|allowed=%u|applied=%u|fresh=%u|native=%u|stage=%u|token=%u\n",who.c_str(),unsigned(gRun.active),unsigned(gRun.confirmed),
                unsigned(gSessionAllowed.load()),unsigned(gPatcher.Applied()),unsigned(s.fresh),unsigned(s.nativeLive),unsigned(s.packet.stage),s.packet.token);
            throw std::runtime_error("boss refill: the fight fixture did not come up");
        }
        c.change(r,o);
        // 40 s of the gap at the game's poll rate, then everything answers again.
        unsigned swaps=0;auto last=fight;bool suspended=false;
        auto poll=[&](bool pump){if(pump)r.Pump(200);else testNow+=200;step();
            if(!same(last)){++swaps;last=image();}if(!gSessionAllowed)suspended=true;};
        for(int i=0;i<200;++i)poll(c.pump);
        const bool off=last==vanilla;
        bool ok;
        if(c.end==Stays){
            r.bridge=r.room=r.send=true;r.rf.nativeLive=1;r.rf.expedition=200;r.rf.master=100;for(int i=0;i<40;++i)poll(true);
            ok=!swaps&&last==fight&&gRun.active&&gPatcher.Applied();if(ok)++stays;
        }else{ok=off&&swaps==1;if(ok)++goes;}
        if(!ok)++failed;
        printf("BOSS_REFILL|%s|%s|want=%s|swaps=%u|off=%u|suspended=%u|allowed_after=%u\n",ok?"ok":"FAIL",who.c_str(),c.end==Stays?"stays":"goes",swaps,unsigned(off),unsigned(suspended),unsigned(gSessionAllowed.load()));
    }
    ResetDeparture();gPatcher.Restore();
    printf("BOSS_REFILL_RESULT|%s|stays=%u|goes=%u|failed=%u\n",failed?"FAIL":"PASS",stays,goes,failed);
    if(failed)throw std::runtime_error("boss refill: rows moved under a living boss, or outlived the run");
}
