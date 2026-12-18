//the game gave up a co-op departure after HeroSelect (native B gone,
// everyone back at the round table). The run this game had started natively stayed retained and the
// owner followed its own dead proposal as a member until a restart. Room A = 101, native B = 202,
// owner 111, member 222; RevenantFix's live view says whether B is up.
static unsigned failedDepartureCases=0;
struct FailedDepartureBus {
    std::uint64_t self=111,owner=111;bool live=false;std::map<std::uint64_t,std::string> data;
    static inline FailedDepartureBus* active=nullptr;
    void Connect(){
        active=this;auto& r=abyss_coop::runtime;Check(r.ResetForTest(),"co-op runtime fixture reset");
        abyss_coop::Api a;a.matchmaking=a.user=this;
        a.self=[](void* p)->std::uint64_t{return static_cast<FailedDepartureBus*>(p)->self;};
        a.owner=[](void* p,std::uint64_t room)->std::uint64_t{return room==101||(room==202&&active->live)?static_cast<FailedDepartureBus*>(p)->owner:0;};
        a.count=[](void*,std::uint64_t room)->int{return room==101||(room==202&&active->live)?2:0;};
        a.member=[](void*,std::uint64_t,int i)->std::uint64_t{return i?222:111;};
        a.data=[](void* p,std::uint64_t room,const char* key)->const char*{
            auto& b=*static_cast<FailedDepartureBus*>(p);if(std::strcmp(key,abyss_coop::SettingsKey))return "";
            const auto it=b.data.find(room);return it==b.data.end()?"":it->second.c_str();};
        a.setData=[](void* p,std::uint64_t room,const char* key,const char* value)->bool{
            auto& b=*static_cast<FailedDepartureBus*>(p);if(b.self!=b.owner||std::strcmp(key,abyss_coop::SettingsKey))return true;b.data[room]=value;return true;};
        a.memberData=[](void*,std::uint64_t,std::uint64_t,const char*)->const char*{return "";};
        a.setMemberData=[](void*,std::uint64_t,const char*,const char*){};
        a.transport=[](abyss_reconnect::Snapshot& t)->bool{auto& b=*active;t={};t.master=t.savedMaster=101;t.expedition=b.live?202:0;
            t.self=b.self;t.owner=b.owner;t.nativeLive=b.live?1u:0u;return true;};
        r.AttachForTest(a);r.SeeLobby(101);r.Pump(testNow);
        gFlags.SetLobbyAuthority(0);gCoopClientLobby=gCoopClientOwner=0;gCoopClientSawDay=false;gCoopClientArmedToken=0;
        gDepartureLostAt=0;gDepartureLostToken=0;gDepartureFailedUi=false;
    }
    void Pump(ULONGLONG ms=250){testNow+=ms;abyss_coop::runtime.Pump(testNow);}
    // The worker pumps every 200 ms in the game, so the room state a poll reads is never stale.
    void Poll(const abyss::ExpeditionObservation& o,ULONGLONG ms=250){testNow+=ms;abyss_coop::runtime.Pump(testNow);PollSessionPermission(o,testNow);abyss_coop::runtime.Pump(testNow);}
    abyss_coop::Packet Room(std::uint64_t room){abyss_coop::Packet p{};const auto it=data.find(room);if(it==data.end()||!abyss_coop::Decode(it->second,p))return {};return p;}
};
static abyss::ExpeditionObservation FailedDepartureDay(){abyss::ExpeditionObservation o{};o.known=o.day1=true;return o;}
// The owner's own 深渊 departure reaches HeroSelect in B, then B goes away.
static std::uint32_t OwnerDepartureInB(FailedDepartureBus& bus,NativeFlagsFixture& flags,std::uint32_t token,bool playing){
    abyss::Layers layers{};layers[0]=5;
    ResetDeparture();flags.snapshot.role=1;flags.Hub();flags.Attach();bus.Connect();
    gHostSessionToken=token;gCommitted=true;gCommitLayers=layers;
    abyss_coop::runtime.Publish(token,layers,abyss_coop::Stage::Armed);bus.Pump(1000);
    Check(abyss_coop::runtime.Read().fresh&&abyss_coop::runtime.Read().packet.token==token,"owner proposal not published in A");
    bus.live=true;abyss_coop::runtime.Publish(token,layers,abyss_coop::Stage::Departing);bus.Pump(1000);bus.Pump(1000);
    const auto inB=abyss_coop::runtime.Read();
    Check(inB.fresh&&inB.nativeLive&&inB.packet.expedition==202&&inB.party.lobby==202,"owner proposal did not follow into native B");
    abyss_coop::runtime.ObserveNativeStart(token);
    gRun=abyss::ExpeditionSession{};gRun.active=true;gRun.layers=layers;gRunActive=true;gLastRunAbyss=true;
    if(playing){
        gRun.confirmed=true;abyss_coop::runtime.ObserveGame(true);
        abyss_coop::runtime.Publish(token,layers,abyss_coop::Stage::Playing);bus.Pump(1000);
        Check(abyss_coop::runtime.Read().packet.stage==abyss_coop::Stage::Playing,"owner run did not reach Playing");
    }
    bus.live=false;bus.Pump(1000);
    const auto lost=abyss_coop::runtime.Read();
    Check(lost.retained&&!lost.fresh&&!lost.nativeLive&&lost.packet.token==token,"lost native B did not leave the run retained");
    return token;
}
static void TestFailedDeparture(){
    {   // back at the round table, the expedition list comes up again.
        FailedDepartureBus bus;NativeFlagsFixture flags;const auto token=OwnerDepartureInB(bus,flags,0x5A5A7001,false);
        const auto run=abyss_coop::runtime.Read().packet.run;
        bus.Poll(NativeHubObservation());
        Check(FailedDepartureWatched()&&gHostSessionToken==token&&gRun.active,"watch on a lost departure changed the run at once");
        bus.Poll(NativeHubObservation(),5000);
        Check(FailedDepartureWatched()&&abyss_coop::runtime.NativeStarted(token),"lost departure retired without the list or the limit");
        ++gSortieShownSerial;bus.Poll(NativeHubObservation());
        Check(!FailedDepartureWatched()&&!gClient&&!gHostSessionToken&&!gRun.active&&!gCommitted&&gDepartureFailedUi,
              "expedition list at the round table did not retire the failed departure as owner");
        const auto after=abyss_coop::runtime.Read();
        Check(after.terminal&&!after.retained&&!abyss_coop::runtime.NativeStarted(token),"failed departure stayed the room's run");
        const auto revoke=bus.Room(101);
        Check(revoke.stage==abyss_coop::Stage::Off&&revoke.run==run,"owner did not publish Off for the failed run in A");
        bus.Poll(NativeHubObservation());bus.Poll(NativeHubObservation());
        Check(!gClient,"owner turned member again after the failed departure");
        abyss::Layers layers{};layers[0]=5;const std::uint32_t next=0x5A5A7002;gHostSessionToken=next;
        abyss_coop::runtime.Publish(next,layers,abyss_coop::Stage::Armed);bus.Pump(1000);
        const auto again=abyss_coop::runtime.Read();
        Check(again.fresh&&!again.terminal&&again.packet.token==next&&bus.Room(101).token==next,"owner could not propose again after the failed departure");
        ++failedDepartureCases;
    }
    {   // Nobody opens the list: 60 s in the hub without B end it as well.
        FailedDepartureBus bus;NativeFlagsFixture flags;const auto token=OwnerDepartureInB(bus,flags,0x5A5A7003,false);
        bus.Poll(NativeHubObservation());bus.Poll(NativeHubObservation(),kFailedDepartureMs-1000);
        Check(FailedDepartureWatched()&&gHostSessionToken==token,"lost departure retired before the limit");
        bus.Poll(NativeHubObservation(),1001);
        Check(!FailedDepartureWatched()&&!gClient&&!gHostSessionToken&&!gRun.active,"lost departure outlived the limit");
        ++failedDepartureCases;
    }
    {   // A short B blink during the load: B back within the limit, the run stays.
        FailedDepartureBus bus;NativeFlagsFixture flags;const auto token=OwnerDepartureInB(bus,flags,0x5A5A7004,false);
        bus.Poll(NativeHubObservation());Check(FailedDepartureWatched(),"lost departure not watched");
        bus.live=true;bus.Pump(1000);bus.Poll(NativeHubObservation());
        Check(!FailedDepartureWatched()&&gHostSessionToken==token&&gRun.active&&abyss_coop::runtime.NativeStarted(token),"B blink ended the departure");
        ++gSortieShownSerial;bus.Poll(NativeHubObservation(),kFailedDepartureMs);
        Check(gHostSessionToken==token&&gRun.active,"list with B live ended the departure");
        ++failedDepartureCases;
    }
    {   // The field load: a day flag means the run is played, the reconnect hold decides.
        FailedDepartureBus bus;NativeFlagsFixture flags;const auto token=OwnerDepartureInB(bus,flags,0x5A5A7005,false);
        flags.Outside();flags.Attach();
        bus.Poll(FailedDepartureDay());++gSortieShownSerial;bus.Poll(FailedDepartureDay(),kFailedDepartureMs+1000);
        Check(!FailedDepartureWatched()&&abyss_coop::runtime.NativeStarted(token)&&gRun.active,"departure with a day seen was retired");
        ++failedDepartureCases;
    }
    {   // A run in play (Playing) that loses B mid-run keeps the reconnect hold, list or not.
        FailedDepartureBus bus;NativeFlagsFixture flags;const auto token=OwnerDepartureInB(bus,flags,0x5A5A7006,true);
        bus.Poll(NativeHubObservation());++gSortieShownSerial;bus.Poll(NativeHubObservation(),kFailedDepartureMs+1000);
        Check(!FailedDepartureWatched()&&abyss_coop::runtime.NativeStarted(token)&&gRun.active,"Playing run losing B was retired as a failed departure");
        ++failedDepartureCases;
    }
    ResetDeparture();gRun=abyss::ExpeditionSession{};gRunActive=false;gLastRunAbyss=false;gDepartureLostAt=0;gDepartureLostToken=0;gDepartureFailedUi=false;
}
