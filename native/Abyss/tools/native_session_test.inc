// Same process, same menu, exact six-table byte rollback, bank relocation and stale N.
static unsigned armingRetryRounds=0,sessionFenceCases=0;
static void TestArmingRetry(const std::filesystem::path& raw){
    std::array<std::vector<uint8_t>,abyss::kManagedParamCount> buffers;
    std::array<std::span<uint8_t>,abyss::kManagedParamCount> spans;
    for(int i=0;i<abyss::kManagedParamCount;++i){buffers[i]=Load(raw/(std::string(abyss::kManagedParamNames[i])+".param"));spans[i]=buffers[i];}
    const auto before=buffers;Check(gPatcher.AttachAllForTest(spans),"native retry six-table fixture rejected");
    ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;auto layers=TierLayers(3);layers[8]=-10;layers[9]=-10;
    const auto accept=[&]{
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;
        native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        std::uintptr_t closure[2]={fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<std::uintptr_t>(menu.dialog.p)};
        abyss_departure::HookAccepted(closure);UpdateDepartureHandoff(menu.State());
        Check(gRun.active,"native accepted callback did not begin host run");
    };
    uint32_t previousToken=0;
    for(int round=0;round<12;++round){
        // Keep N from the prior run and a latched prior victory in the hub.
        flags.Hub();flags.Set(abyss::kWonFlag,true);flags.Attach();
        menu.acceptedCalls=menu.directAcceptedCalls=0;menu.dialog.Put<int>(0x10C4,9);AbyssUiFixtureAccess::Hide(gCore.ui);
        QueueNative(flags,menu,layers);const auto token=gHostSessionToken.load();
        Check(token&&token!=previousToken,"retry reused a prior session token");previousToken=token;
        UpdateArming(menu.State());PollSessionPermission(NativeHubObservation(),testNow);
        Check(gCommitted&&gHostSessionToken==token,"latched prior result revoked a new host commit");
        Check(!NativeSessionPermission(),"previous-run N authorized new departure before publication");
        flags.Publish();PollSessionPermission(NativeHubObservation(),testNow);
 AbyssUiFixtureAccess::Hide(gCore.ui);DepartureTransactionStep(menu.State());SubmitNative(menu);accept();
        SortieState gone{};UpdateArming(gone);
        flags.Outside();testNow+=501;RunPoll(true);
        Check(gRun.active&&gRun.confirmed&&gSessionAllowed,"fresh native run was not confirmed outside hub");
        if(round==1){
            flags.snapshot.bank=reinterpret_cast<uintptr_t>(flags.relocated.p);memset(flags.relocated.p,0,4096);flags.Outside();flags.Attach();
            testNow+=501;RunPoll(true);bool mode=false;abyss::Layers back{};
            Check(gFlags.ReadLocal(mode,back)&&mode&&back==layers,"relocated native bank did not receive fresh L packet");
            Check(!gSessionAllowed,"unpublished relocated bank retained gameplay permission");
            // The run is still being fought: its rows stay (RunRowsStay, abyss_coop_v6.h), only the permission goes.
            Check(gPatcher.Applied(),"relocated native bank swapped the rows under a live run");
            flags.Publish();testNow+=501;RunPoll(true);
            Check(gSessionAllowed&&gPatcher.Applied(),"relocated native bank did not resume after exact N publication");
        }
        flags.Hub();flags.Attach();testNow+=501;RunPoll(true);
        Check(!gRun.active&&!gCommitted&&!gSessionAllowed&&!gPatcher.Applied()&&!gArmingAttempted&&buffers==before,"abandon/hub left session or six-table parameters armed");
        ++armingRetryRounds;++departureCases;
    }
    // A terminal observation must be recorded before settlement; no reward regression.
    menu.acceptedCalls=menu.directAcceptedCalls=0;menu.dialog.Put<int>(0x10C4,9);QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);accept();
    flags.Outside();testNow+=501;RunPoll(true);flags.Set(abyss::kDay3Flag,true);flags.Set(abyss::kWonFlag,true);testNow+=501;RunPoll(true);
    Check(gRun.confirmed&&gRun.win&&gRun.active,"victory observation was erased by permission polling");
    const auto points=gPoints[0];RunSettle(false);Check(gPoints[0]==abyss::AddPoints(points,abyss::WinPoints(layers)),"v11 lost existing victory points");
    RunSettle(false);Check(gPoints[0]==abyss::AddPoints(points,abyss::WinPoints(layers)),"v11 settled twice");testNow+=501;RunPoll(true);
    Check(!gSessionAllowed&&!gPatcher.Applied()&&buffers==before,"settled host session retained gameplay parameters");++sessionFenceCases;
    // Persisted N is not enough to activate a joining client. Only a new pulse is.
    ResetDeparture();flags.snapshot.role=2;flags.Outside();flags.Remote(layers,0x12345678,40);flags.Attach();RunPoll(true);
    Check(!gSessionAllowed&&!gPatcher.Applied(),"saved N activated a new client without live pulse");
    flags.Remote(layers,0x12345678,41);testNow+=501;RunPoll(true);
    flags.Remote(layers,0x12345678,42);testNow+=501;RunPoll(true);
    Check(gSessionAllowed&&gRun.active&&gRun.confirmed&&gPatcher.Applied(),"fresh host sequence did not activate client");
    // Previously the final unconditional confirmed-run Apply undid this revocation.
    flags.Remote(layers,0x12345678,42,false);testNow+=501;RunPoll(true);
    Check(!gSessionAllowed&&!gRemoteSessionToken.load(),"denied client kept its permission in the same production poll");
    Check(gPatcher.Applied()&&gRun.active,"a lapsed lease swapped the rows under a live run"); // RunRowsStay
    flags.snapshot.data+=0x100;flags.Remote(layers,0x12345678,43);flags.Attach();testNow+=501;RunPoll(true);
    Check(!gSessionAllowed&&!gPatcher.Applied()&&!gRun.active&&buffers==before,"joining another room reused the old client run");++sessionFenceCases;
    // Fresh process fencing over the same persisted publication, sequence wrap and timeout.
    using namespace abyss_session_fence;Owner owner{1,2,3,2},foreign{1,22,3,2};RemoteFence fence;
    Check(!fence.Observe(owner,true,true,99,65535,true,false,1000),"first persisted packet authorized client");
    Check(fence.Observe(owner,true,true,99,1,false,false,1500),"sequence wrap failed");
    Check(!fence.Observe(owner,true,true,99,1,false,false,4501),"silent host lease survived timeout");
    Check(!fence.Observe(owner,true,true,99,1,false,false,5001),"unchanged stale sequence renewed authority");
    Check(fence.Observe(owner,true,true,99,2,false,false,5500),"fresh pulse could not recover transient silence");
    Check(!fence.Observe(foreign,true,true,99,3,false,false,6000),"room identity change retained authority");
    Check(fence.Observe(foreign,true,true,99,4,false,false,6500),"new room live pulse rejected");
    Check(!fence.Observe(foreign,true,true,99,5,true,false,7000),"return to hub retained client run");
    Check(!fence.Observe(foreign,true,true,99,6,false,false,7500),"retired token resurrected outside hub");
    Check(!fence.Observe(foreign,true,true,100,1,false,false,8000)&&fence.Observe(foreign,true,true,100,2,false,false,8500),"fresh departure token did not rearm client");
    RemoteFence restart;Check(!restart.Observe(foreign,true,true,100,2,false,false,9000)&&!restart.Observe(foreign,true,true,100,2,false,false,9500),"restart trusted persisted mode/token");
    sessionFenceCases+=11;ResetDeparture();gPatcher.Restore();
}
