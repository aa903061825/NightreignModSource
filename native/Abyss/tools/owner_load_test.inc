// a host's native load into the field keeps the local player unreadable for 20–30 s on
// slow disks. The run must survive that; only a session still waiting in the hub keeps 15 s.
static unsigned ownerLoadCases=0;
static void TestOwnerLoad(){
    const uint32_t token=0x5A5A1234;abyss::Layers layers{};layers[0]=5;
    Check(abyss::ValidLayers(layers),"owner-load fixture layers invalid");
    const auto loading=abyss::ExpeditionObservation{};
    abyss::ExpeditionObservation outside{};outside.known=true;outside.day1=true;
    const auto arm=[&](bool run){
        ResetDeparture();gHostSessionToken=token;gCommitted=true;gCommitLayers=layers;
        gRun=abyss::ExpeditionSession{};gRunActive=false;
        if(run){gRun.active=gRun.confirmed=gRunActive=true;gRun.layers=layers;}
    };
    {   // Field load: 20 s and 100 s without a player keep the run; the player coming back resets the clock.
        NativeFlagsFixture flags;arm(true);flags.Outside();
        flags.snapshot.player=0;flags.Attach();
        PollSessionPermission(loading,testNow);testNow+=20000;PollSessionPermission(loading,testNow);
        Check(gRun.active&&gHostSessionToken==token&&!gSessionAllowed,"20 s field load ended the host run");
        testNow+=80000;PollSessionPermission(loading,testNow);
        Check(gRun.active&&gHostSessionToken==token,"100 s field load ended the host run");
        flags.snapshot.player=0x30300;flags.Attach();testNow+=500;PollSessionPermission(outside,testNow);
        Check(gRun.active&&gHostSessionToken==token&&gSessionOwnerMissingAt==0,"returning player did not resume the host run");
        flags.snapshot.player=0;flags.Attach();
        PollSessionPermission(loading,testNow);testNow+=100000;PollSessionPermission(loading,testNow);
        Check(gRun.active&&gHostSessionToken==token,"second load reused the first load's clock");
        testNow+=20001;PollSessionPermission(loading,testNow);
        Check(!gRun.active&&!gHostSessionToken&&!gCommitted,"player gone past the run limit kept the host session");
        ++ownerLoadCases;
    }
    {   // Armed in the hub, no run yet: the old 15 s still ends it.
        NativeFlagsFixture flags;arm(false);
        flags.snapshot.player=0;flags.Attach();
        PollSessionPermission(loading,testNow);testNow+=14000;PollSessionPermission(loading,testNow);
        Check(gHostSessionToken==token,"hub session ended before 15 s");
        testNow+=1001;PollSessionPermission(loading,testNow);
        Check(!gHostSessionToken&&!gCommitted,"hub session without a player outlived 15 s");
        ++ownerLoadCases;
    }
    ResetDeparture();gRun=abyss::ExpeditionSession{};gRunActive=false;
}
