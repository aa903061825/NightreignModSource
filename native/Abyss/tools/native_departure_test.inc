// Production native adapter and commit/arming paths; only game/Core calls are mocked.
struct AbyssUiFixtureAccess {
    static void Hide(AbyssUI& ui){ui.visible_=false;ui.closing_=false;ui.departing_=false;ui.commitFailure_.clear();}
    static bool Error(const AbyssUI& ui){return !ui.commitFailure_.empty();}
    static std::string Failure(const AbyssUI& ui){return ui.commitFailure_;}
    static void WaitForNative(AbyssUI& ui,uint64_t generation){Hide(ui);ui.handoff_=true;ui.handoffGeneration_=generation;}
};
struct NativeFlagsFixture {
    Block storage{4096},relocated{4096};
    abyss_flag_abi::Snapshot snapshot{};
    abyss_flag_abi::Lease lease{};
    bool available=true,failWrite=false,failImport=false,runView=false; // runView: the owner playing its own run
    abyss_flag_abi::NetworkView imported{};bool remoteEngaged=false;
    unsigned reads=0,writes=0,leases=0;
    static inline NativeFlagsFixture* active=nullptr;
    NativeFlagsFixture(){snapshot.manager=0x10100;snapshot.data=0x20200;snapshot.player=0x30300;snapshot.role=1;snapshot.bank=reinterpret_cast<uintptr_t>(storage.p);active=this;Hub();Attach();}
    ~NativeFlagsFixture(){gFlags.AttachNativeForTest(nullptr);gFlags.Update();active=nullptr;}
    int Get(int f)const{const unsigned n=unsigned(f-7000);return (reinterpret_cast<const uint8_t*>(snapshot.bank)[n/8]>>(7-n%8))&1;}
    void Set(int f,bool on){const unsigned n=unsigned(f-7000);auto& b=reinterpret_cast<uint8_t*>(snapshot.bank)[n/8];const auto m=uint8_t(1u<<(7-n%8));b=on?uint8_t(b|m):uint8_t(b&~m);}
    uint32_t Word(bool network,int first,int count)const{uint32_t v=0;for(int i=0;i<count;++i)v|=uint32_t(Get(network?abyss_flag_abi::NetworkFlag(first+i):abyss_flag_abi::LocalFlag(first+i)))<<i;return v;}
    void Hub(){Set(abyss::kHubFlag,true);Set(abyss::kHostFlag,snapshot.role==1);Set(abyss::kDay1Flag,false);Set(abyss::kDay2Flag,false);Set(abyss::kDay3Flag,false);Set(abyss::kWonFlag,false);Set(abyss::kLostFlag,false);Set(abyss::kVersionFlag,true);}
    void Outside(){Hub();Set(abyss::kHubFlag,false);Set(abyss::kDay1Flag,true);}
    void Attach(){active=this;gFlags.AttachNativeForTest(Api);Check(gFlags.Update()==available,"native flags fixture attach mismatch");}
    void Publish(){Set(abyss::kVersionFlag,false);for(int i=0;i<abyss_flag_abi::PacketBits;++i)Set(abyss_flag_abi::NetworkFlag(i),Get(abyss_flag_abi::LocalFlag(i))!=0);Set(abyss::kVersionFlag,true);}
    void Remote(const abyss::Layers& layers,uint32_t token,uint16_t sequence,bool mode=true){
        const auto packet=abyss::EncodeLayers(mode,layers);for(int i=0;i<abyss_flag_abi::PacketBits;++i)Set(abyss_flag_abi::NetworkFlag(i),packet[i]!=0);
        for(int i=0;i<32;++i)Set(abyss_flag_abi::NetworkFlag(abyss_flag_abi::TokenFirst+i),(token>>i)&1);
        for(int i=0;i<16;++i)Set(abyss_flag_abi::NetworkFlag(abyss_flag_abi::SequenceFirst+i),(sequence>>i)&1);
        Set(abyss::kVersionFlag,true);
    }
    int Effective(int flag)const{
        if(remoteEngaged&&(flag==7970||(flag>=7813&&flag<7813+abyss_flag_abi::PacketBits))){
            const bool valid=imported.enabled==1&&imported.manager==snapshot.manager&&imported.data==snapshot.data&&imported.player==snapshot.player&&imported.role==snapshot.role;
            return valid?(flag==7970?1:imported.bits[flag-7813]):0;
        }
        return Get(flag);
    }
    static uint32_t __cdecl Api(uint32_t action,void* output,uint32_t size){
        auto* f=active;if(!f)return 0;using namespace abyss_flag_abi;
        if(action==uint32_t(Action::Lease)&&output&&size==sizeof(Lease)){
            const auto q=*static_cast<Lease*>(output);++f->leases;
            if(!q.token||(!q.local&&!q.network)){f->lease={};return 1;}
            if(!f->available||q.manager!=f->snapshot.manager||q.data!=f->snapshot.data||q.player!=f->snapshot.player||q.role!=f->snapshot.role)return 0;
            if(q.local&&(q.role!=1||f->Word(false,TokenFirst,TokenBits)!=q.token))return 0;
            uint32_t effectiveToken=0;for(int i=0;i<32;++i)effectiveToken|=uint32_t(f->Effective(NetworkFlag(TokenFirst+i)))<<i;
            if(q.network&&(!f->Effective(7970)||!f->Effective(7813)||effectiveToken!=q.token))return 0;
            f->lease=q;return 1;
        }
        if(f->runView&&action==uint32_t(Action::RunView)&&output&&size==sizeof(NetworkView)){
            const auto q=*static_cast<NetworkView*>(output);
            if(!f->available||q.owner!=q.self||q.role!=f->snapshot.role)return 0;
            f->imported=q;f->remoteEngaged=true;return 1;
        }
        if(action==uint32_t(Action::NetworkView)&&output&&size==sizeof(NetworkView)){
            const auto q=*static_cast<NetworkView*>(output);
            if(q.enabled==1&&(f->failImport||!f->available||q.owner==q.self||q.manager!=f->snapshot.manager||q.data!=f->snapshot.data||q.player!=f->snapshot.player||q.role!=f->snapshot.role))return 0;
            f->imported=q;f->remoteEngaged=q.enabled!=2;return 1;
        }
        if(!f->available)return 0;
        if(action==uint32_t(Action::Read)&&output&&size==sizeof(Snapshot)){
            ++f->reads;memcpy(f->snapshot.bytes.data(),reinterpret_cast<const void*>(f->snapshot.bank),BankBytes);
            for(int flag=7813;flag<=7970;++flag){const unsigned n=unsigned(flag-7000);const auto mask=uint8_t(1u<<(7-n%8));auto& b=f->snapshot.bytes[n/8];b=f->Effective(flag)?uint8_t(b|mask):uint8_t(b&~mask);}
            *static_cast<Snapshot*>(output)=f->snapshot;return 1;
        }
        if(action==uint32_t(Action::WriteLocal)&&output&&size==sizeof(LocalPacket)){
            const auto q=*static_cast<LocalPacket*>(output);if(f->failWrite||(q.bits[0]&&f->snapshot.role!=1))return 0;
            ++f->writes;for(int i=0;i<PacketBits;++i)f->Set(LocalFlag(i),q.bits[i]!=0);return 1;
        }
        if(action==uint32_t(Action::Discovery)&&output&&size==4){const bool on=*static_cast<uint32_t*>(output)!=0;if(on&&!f->lease.network)return 0;f->Set(7002,on);return 1;}
        return 0;
    }
};
struct NativeMenuFixture {
    Block dialog{0x10000},settings{256},targets{256};
    Block allocator{16},allocatorVtable{128};unsigned insertCalls=0;bool failInsert=false;
    bool allowed=true,brokenToggle=false,nativeException=false,acceptedShape=true;
    unsigned acceptedCalls=0,directAcceptedCalls=0,toggleCalls=0,changedCalls=0,allowedCalls=0;
    static inline NativeMenuFixture* active=nullptr;
    explicit NativeMenuFixture(int deep=8){
        SetupMenu(dialog,10,3000);dialog.Put<int>(0xa000+deep*40+16,100);
        dialog.Put<uintptr_t>(0xFC8,reinterpret_cast<uintptr_t>(settings.p));
        settings.Put<uintptr_t>(0x58,reinterpret_cast<uintptr_t>(targets.p));settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(targets.p+8));settings.Put<uintptr_t>(0x68,reinterpret_cast<uintptr_t>(targets.p+256));
        targets.Put<int>(0,2);targets.Put<int>(4,5);Bind();
    }
    ~NativeMenuFixture(){abyss_departure::runtime.Cancel();abyss_departure::runtime.installed=false;active=nullptr;}
    void Bind(){
        active=this;auto& r=abyss_departure::runtime;r.Cancel();r.image=fakeImage;r.installed=true;r.original={};allowedCalls=0;
        r.beforeNativeRoll=nullptr;r.onDispatch=nullptr;
        r.original.canDepart=Allowed;r.original.toggle=Toggle;r.original.changed=Changed;r.original.confirm=Accepted;r.original.accepted=ObservedAccepted;r.original.cancel=Cancelled;
        r.original.update=Update;r.original.insertTarget=Insert;
        {std::lock_guard<std::mutex> lock(r.originMutex);r.uiOrigin={};r.requestOrigin={};}
        r.retainSession=RetainNativeSession;r.trace=TraceNativeFlow;
        r.permission=NativeSessionPermission;r.ordinaryDeparture=RevokeSessionNative;r.partyMember=PartyMemberNative;
        gSettingsDialog=reinterpret_cast<uintptr_t>(dialog.p);gMenuSnapshot=abyss_menu::Inspect(fakeImage,gSettingsDialog,abyss_menu::ReadProcess,nullptr,3000);
    }
    SortieState State(){auto s=NativeList();s.nativeDialog=dialog.p;s.nativeCount=10;s.nativeEntry=true;memcpy(&s.nativeSel,dialog.p+0x10C4,4);s.nativeAbyssSelected=s.nativeSel==9;return s;}
    void EmptyTargets(){
        settings.Put<uintptr_t>(0x58,0);settings.Put<uintptr_t>(0x60,0);settings.Put<uintptr_t>(0x68,0);
        settings.Put<uintptr_t>(0x50,reinterpret_cast<uintptr_t>(allocator.p));
        allocator.Put<uintptr_t>(0,reinterpret_cast<uintptr_t>(allocatorVtable.p));
        allocatorVtable.Put<uintptr_t>(0x50,reinterpret_cast<uintptr_t>(&Allowed));
    }
    static uintptr_t __fastcall Insert(void* object,uintptr_t position,const int* id){
        auto& f=*active;++f.insertCalls;
        Check(object==f.settings.p+0x50&&position==0&&id&&*id==100,"native empty-vector insert ABI mismatch");
        if(f.failInsert)return 0;
        f.targets.Put<int>(0,*id);
        f.settings.Put<uintptr_t>(0x58,reinterpret_cast<uintptr_t>(f.targets.p));
        f.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(f.targets.p+4));
        f.settings.Put<uintptr_t>(0x68,reinterpret_cast<uintptr_t>(f.targets.p+256));
        return reinterpret_cast<uintptr_t>(f.targets.p);
    }
    static bool __fastcall Allowed(void*){++active->allowedCalls;return active->allowed;}
    static void __fastcall Update(void*,float,void*){}
    static void __fastcall Changed(void*,int,int){++active->changedCalls;}
    static void __fastcall Toggle(void* dialog){
        auto& f=*active;++f.toggleCalls;if(f.brokenToggle)return;
        int selected=0,id=0;memcpy(&selected,reinterpret_cast<uint8_t*>(dialog)+0x10C4,4);memcpy(&id,reinterpret_cast<uint8_t*>(dialog)+0xa000+selected*40+16,4);
        f.targets.Put<int>(0,id);f.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(f.targets.p+4));
    }
    static void __fastcall ObservedAccepted(void*){++active->directAcceptedCalls;}
    static void __fastcall Cancelled(void*){}
    static void __fastcall Accepted(void* closure){
        auto& f=*active;if(f.nativeException){RaiseException(0xE0000011,0,0,nullptr);return;}
        auto p=static_cast<const uintptr_t*>(closure);abyss_departure::Targets t{};
        f.acceptedShape=p[0]==fakeImage+abyss_departure_contract::confirmVtableRva&&p[1]==reinterpret_cast<uintptr_t>(f.dialog.p)&&abyss_departure::ReadTargets(p[1],t)&&abyss_departure::OnlyDeepNight(t);
        ++f.acceptedCalls;
    }
};
static int rollCallbackCalls=0,rollCallbackMode=0;
static bool OfflineBeforeRoll(std::uintptr_t target,std::uint64_t generation){
    ++rollCallbackCalls;
    Check(target==abyss_departure::runtime.dialog.load()&&generation==abyss_departure::runtime.serial.load(),
          "pre-roll callback received a different native transaction");
    Check(NativeMenuFixture::active->allowedCalls==0&&NativeMenuFixture::active->acceptedCalls==0,
          "native readiness or confirm preceded encounter inputs");
    if(rollCallbackMode==1)return false;
    if(rollCallbackMode==2)abyss_departure::runtime.Cancel();
    if(rollCallbackMode==3){abyss_departure::runtime.Cancel();
        Check(abyss_departure::runtime.Request(target,generation+1),"replacement generation request rejected");}
    return true;
}
static void TestBeforeRollPump(){
    for(int mode=0;mode<4;++mode){
        ResetDeparture();NativeMenuFixture menu;auto& native=abyss_departure::runtime;
        native.permission=nullptr;native.openingReady=nullptr;native.updateThread=GetCurrentThreadId();
        const auto target=reinterpret_cast<uintptr_t>(menu.dialog.p);
        Check(native.Request(target,80+mode),"pre-roll transaction queue failed");
        native.Pump(menu.dialog.p);Check(native.phase==abyss_departure::Phase::Prepared,"pre-roll target staging failed");
        Check(native.Ready(),"pre-roll request did not become ready");
        rollCallbackCalls=0;rollCallbackMode=mode;native.beforeNativeRoll=OfflineBeforeRoll;
        native.Pump(menu.dialog.p);
        Check(rollCallbackCalls==1,"pre-roll callback was not called exactly once");
        Check(menu.allowedCalls==(mode==0?1u:0u)&&menu.acceptedCalls==(mode==0?1u:0u),
              "failed or replaced pre-roll request entered native readiness/confirm");
        if(mode==1)Check(native.phase==abyss_departure::Phase::Failed&&native.error==abyss_departure::Error::EncounterInputs,
                         "encounter-input failure was not distinct and retryable");
        if(mode==2)Check(native.phase==abyss_departure::Phase::Idle,"cancelled pre-roll transaction departed");
        if(mode==3)Check(native.phase==abyss_departure::Phase::Queued&&native.serial==84,
                         "replacement generation was overwritten by old pre-roll callback");
        native.beforeNativeRoll=nullptr;
    }
    ResetDeparture();NativeMenuFixture ordinary;auto& native=abyss_departure::runtime;
    native.beforeNativeRoll=OfflineBeforeRoll;rollCallbackCalls=0;
    ordinary.dialog.Put<int>(0x10C4,3);
    uintptr_t closure[2]={fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(ordinary.dialog.p)};
    abyss_departure::HookConfirm(closure);
    Check(rollCallbackCalls==0&&ordinary.acceptedCalls==1,"ordinary confirmed row entered custom encounter replay");
    native.beforeNativeRoll=nullptr;
}
static void __fastcall OfflineModalTick(void*){}
static void TestNativeFrameMappingAndReceipt(){
    ResetDeparture();NativeMenuFixture menu;menu.Bind();
    gNativeEntryWanted=true;abyss_entry::runtime.enabled=true;
    SortieState mapped{};mapped.nativeEntry=true;
    MapNativeSortie(mapped,abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(menu.dialog.p),abyss_menu::ReadProcess,nullptr,3000),menu.dialog.p);
    Check(mapped.nativeSelectedId==3000&&mapped.nativeAbyssSelected&&mapped.visible&&
          !mapped.nativeDetailSuppressed,"production sortie mapping hid row 3000 without a detail callback");
    menu.dialog.Put<int>(0x10C4,8);SortieState ordinary{};ordinary.nativeEntry=true;
    MapNativeSortie(ordinary,abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(menu.dialog.p),abyss_menu::ReadProcess,nullptr,3000),menu.dialog.p);
    Check(ordinary.nativeSelectedId==100&&!ordinary.nativeAbyssSelected,"ordinary Deep Night row mapped to custom UI");
    menu.dialog.Put<int>(0x10C4,9);SortieState stale{};stale.nativeEntry=true;
    MapNativeSortie(stale,abyss_menu::Snapshot{},menu.dialog.p);
    Check(stale.nativeSelectedId==-1&&!stale.nativeAbyssSelected,"unreadable native selection fabricated row 3000");
    auto& native=abyss_departure::runtime;gCommitted=true;gCommitSerial=72;native.serial=72;
    native.dialog=reinterpret_cast<uintptr_t>(menu.dialog.p);native.phase=abyss_departure::Phase::Submitted;native.confirmCalls=1;
    Block vtable(0x100),modal(0x100);auto* vt=reinterpret_cast<void**>(vtable.p);
    vt[2]=reinterpret_cast<void*>(&OfflineModalTick);
    Check(probe::InstrumentOne(kSlotModalA,vt,2),"native modal fixture instrumentation failed");
    modal.Put<uintptr_t>(0,reinterpret_cast<uintptr_t>(vt));gModalVtables[0]=vt;gModalVtables[1]=nullptr;
    reinterpret_cast<void(__fastcall*)(void*)>(vt[2])(modal.p);
    gFrameNo=100;CaptureNativeDispatch(reinterpret_cast<uintptr_t>(menu.dialog.p),72);
    SortieState waiting{};Check(!NativeBackendReceipt(waiting)&&!waiting.nativeBackendOwnsControls,
          "submitted native request released controls before interactive backend evidence");
    reinterpret_cast<void(__fastcall*)(void*)>(vt[2])(modal.p);
    SortieState released{};Check(NativeBackendReceipt(released)&&released.nativeBackendGeneration==72,
          "instrumented current native modal did not release matching handoff");
    gBackendReleasedGeneration=72;SortieState repeated{};Check(!NativeBackendReceipt(repeated),
          "native control receipt was consumed twice");
    gBackendReleasedGeneration=0;gCommitSerial=73;SortieState wrong{};Check(!NativeBackendReceipt(wrong),
          "native modal from previous generation released new handoff");
    gModalVtables[0]=nullptr;gDispatchGeneration=0;gNativeEntryWanted=false;abyss_entry::runtime.enabled=false;
    native.Cancel();gCommitted=false;
}
static abyss::ExpeditionObservation NativeHubObservation(){abyss::ExpeditionObservation o{};o.known=o.hub=true;return o;}
static void QueueNative(NativeFlagsFixture& flags,NativeMenuFixture& menu,const abyss::Layers& layers){
    menu.Bind();flags.Attach();abyss_coop::runtime.Pump(testNow);
    if(!CommitFromUi(layers))Check(false,("native commit rejected with live owner: "+AbyssUiFixtureAccess::Failure(gCore.ui)).c_str());
    Check(DepartureTransactionStep(menu.State())&&abyss_departure::runtime.phase==abyss_departure::Phase::Queued,"render thread did not queue native request");
    std::thread nativeUpdate([&]{abyss_departure::HookUpdate(menu.dialog.p,0.f,nullptr);});nativeUpdate.join();
}
static void ArmNative(NativeFlagsFixture& flags,NativeMenuFixture& menu){
    Check(abyss_departure::runtime.phase==abyss_departure::Phase::Prepared,"native update did not stage internal target 100");
    auto selected=abyss_menu::Inspect(fakeImage,reinterpret_cast<uintptr_t>(menu.dialog.p),abyss_menu::ReadProcess,nullptr,3000);
    abyss_departure::Targets pending{};
    Check(selected.confirmed()&&selected.selectedId==3000&&selected.selected==selected.abyssIndex&&
          abyss_departure::ReadTargets(reinterpret_cast<uintptr_t>(menu.dialog.p),pending)&&abyss_departure::OnlyDeepNight(pending)&&
          menu.changedCalls==0&&menu.toggleCalls==0,"internal staging changed the visible custom row or used native selector automation");
    Check(menu.allowedCalls==0,"readiness was checked before target selection completed");
    UpdateArming(menu.State());Check(gArmingAttempted&&!gArmingFailed&&gPatcher.Applied(),"native prepare did not arm real PARAM transaction");
    flags.Publish();PollSessionPermission(NativeHubObservation(),testNow);
    Check(NativeSessionPermission(),"fresh publication did not grant host permission");
    AbyssUiFixtureAccess::Hide(gCore.ui);gUiVisible=false;
    DepartureTransactionStep(menu.State());
    // With a teammate the owner proposes Departing first and waits for the receipt; the room
    // worker's pump is explicit here.
    for(int round=0;round<2&&abyss_departure::runtime.phase==abyss_departure::Phase::Prepared;++round){abyss_coop::runtime.Pump(testNow);DepartureTransactionStep(menu.State());}
    Check(abyss_departure::runtime.phase==abyss_departure::Phase::Ready,"prepared request did not become ready");
}
static void SubmitNative(NativeMenuFixture& menu){
    const auto renderThread=GetCurrentThreadId();
    std::thread nativeUpdate([&]{abyss_departure::HookUpdate(menu.dialog.p,0.f,nullptr);});nativeUpdate.join();
    DepartureTransactionStep(menu.State());
    Check(abyss_departure::runtime.executionThread.load()!=renderThread,"native dispatcher ran on the render thread");
    Check(menu.acceptedCalls==1&&menu.directAcceptedCalls==0&&menu.acceptedShape&&gAutoResult==2&&!gRun.active,
          "native submission fabricated a run before acceptance or bypassed party flow");
    Check(sentKeys.empty(),"native departure generated synthetic input");
}
static void TestDeparture(const std::filesystem::path& raw){
    const auto spBytes=Load(raw/L"SpEffectParam.param"),correctBytes=Load(raw/L"ChaosMatchingCorrectParam.param");Block sp(spBytes.size()),correct(correctBytes.size());memcpy(sp.p,spBytes.data(),spBytes.size());memcpy(correct.p,correctBytes.data(),correctBytes.size());
    Check(gPatcher.AttachForTest(sp.Span(),correct.Span()),"real PARAM attach failed");abyss::Layers layers{};for(int i=0;i<6;++i)layers[i]=5;
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;
        Check(CommitFromUi(layers),"stale callback fixture could not obtain host lease");
        const auto token=gHostSessionToken.load();const bool allowed=gSessionAllowed.load(),revoked=gSessionRevoked.load();
        const auto confirms=abyss_departure::runtime.confirmCalls.load(),accepts=abyss_departure::runtime.acceptedCalls.load();
        uintptr_t stale[2]={fakeImage+abyss_departure_contract::confirmVtableRva,0};
        abyss_departure::HookConfirm(stale);abyss_departure::HookAccepted(stale);
        Check(token&&gHostSessionToken.load()==token,"unreadable native callback revoked host lease");
        Check(abyss_departure::runtime.confirmCalls==confirms&&abyss_departure::runtime.acceptedCalls==accepts,
              "unreadable native callback fabricated own dispatch counters");
        Check(gSessionAllowed.load()==allowed&&gSessionRevoked.load()==revoked,
              "unreadable native callback changed session authorization");
        AutoAbort("offline stale callback cleanup");++departureCases;
    }
    // Open settings at 3000, then let native hover move to 12
    // and the target vector was completely null. Neither invalidates the own
    // origin. All target allocation remains behind the guarded native ABI.
    for(int scenario=0;scenario<4;++scenario){
        ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;
        auto& native=abyss_departure::runtime;
        const auto target=reinterpret_cast<uintptr_t>(menu.dialog.p);
        Check(native.RememberUiOrigin(target),"genuine custom entry origin not recorded");
        menu.dialog.Put<int>(0x10C4,3);menu.EmptyTargets();
        if(scenario==1)menu.failInsert=true;
        if(scenario==2)menu.settings.Put<uintptr_t>(0x50,0);
        flags.Attach();abyss_coop::runtime.Pump(testNow);
        Check(CommitFromUi(layers),"drifted-origin commit rejected");
        Check(DepartureTransactionStep(menu.State()),"valid recorded origin rejected due to hover");
        if(scenario==3)menu.dialog.Put<uintptr_t>(0xFC8,reinterpret_cast<uintptr_t>(menu.targets.p));
        std::thread update([&]{abyss_departure::HookUpdate(menu.dialog.p,0.f,nullptr);});update.join();
        if(scenario){
            Check(native.phase==abyss_departure::Phase::Failed&&menu.allowedCalls==0&&menu.acceptedCalls==0,
                  "invalid allocator or replaced origin could depart");
            DepartureTransactionStep(menu.State());
        }else{
            abyss_departure::Targets actual{};
            Check(native.phase==abyss_departure::Phase::Prepared&&menu.insertCalls==1&&
                  abyss_departure::ReadTargets(target,actual)&&abyss_departure::OnlyDeepNight(actual),
                  "fresh empty vector not initialized through exact insert binding");
            const auto selected=abyss_menu::Inspect(fakeImage,target,abyss_menu::ReadProcess,nullptr,3000);
            Check(selected.selectedId==3&&menu.changedCalls==0&&menu.toggleCalls==0,
                  "own transaction rewrote the visible selector");
            UpdateArming(menu.State());flags.Publish();PollSessionPermission(NativeHubObservation(),testNow);
            Check(gPatcher.Applied()&&NativeSessionPermission(),"hover drift revoked own PARAM lease");
            AbyssUiFixtureAccess::Hide(gCore.ui);gUiVisible=false;DepartureTransactionStep(menu.State());
            Check(native.phase==abyss_departure::Phase::Ready,"empty-vector own request did not reach Ready");
            SubmitNative(menu);
            AutoAbort("offline empty-vector hover cleanup");
            // Rollback restores the empty logical vector, not a foreign heap.
            std::thread restore([&]{abyss_departure::HookUpdate(menu.dialog.p,0.f,nullptr);});restore.join();
            Check(abyss_departure::ReadTargets(target,actual)&&actual.count==0&&actual.begin!=0,
                  "rollback lost allocator-owned capacity or retained the target");
        }
        Check(!gPatcher.Applied()&&sentKeys.empty(),"origin failure leaked effects or synthetic input");
        ++departureCases;
    }
    for(int nativeState:{0,1,2,3})for(int deep:{0,3,8}){
        ResetDeparture();if(nativeState>=2)ResetCoopPair();NativeFlagsFixture flags;NativeMenuFixture menu(deep);menu.dialog.Put<int>(0x19C8,nativeState);QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        // Native submission may leave the old list visible for another render frame.
        UpdateDepartureHandoff(menu.State());Check(!gRun.active&&gDepartureHandoff.Active(),"initially visible native list treated as reopened");
        AutoAbort("offline native retry");Check(!gCommitted&&!gPatcher.Applied()&&sentKeys.empty(),"native abort leaked parameters/input");
        Check(!memcmp(sp.p,spBytes.data(),sp.size)&&!memcmp(correct.p,correctBytes.data(),correct.size),"native abort did not restore exact PARAM bytes");++departureCases;
    }
    for(int failure=0;failure<7;++failure){
        ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;
        if(failure==0)menu.dialog.Put<uintptr_t>(0,0);
        if(failure==1)menu.dialog.Put<int>(0xa000+8*40+16,99);
        if(failure==2)menu.dialog.Put<int>(0x10C4,0);
        if(failure<3){
            // Invalid dialogs, absent native100, and an ordinary row WITHOUT
            // a genuine own-UI origin are now rejected before the queue.
            menu.Bind();flags.Attach();abyss_coop::runtime.Pump(testNow);
            Check(CommitFromUi(layers),"negative-origin commit fixture failed");
            Check(!DepartureTransactionStep(menu.State())&&menu.allowedCalls==0&&menu.acceptedCalls==0,
                  "invalid native origin entered original preparation");
        }else QueueNative(flags,menu,layers);
        if(failure<3){} else if(failure==3){flags.failWrite=true;UpdateArming(menu.State());DepartureTransactionStep(menu.State());}
        else {ArmNative(flags,menu);if(failure==4)menu.allowed=false;if(failure==5){gSessionAllowed=false;}if(failure==6)menu.nativeException=true;abyss_departure::runtime.Pump(menu.dialog.p);DepartureTransactionStep(menu.State());}
        Check(gAutoResult==3&&!gRun.active&&!gPatcher.Applied()&&menu.acceptedCalls==0&&sentKeys.empty(),"native failure did not fail closed");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;Check(CommitFromUi(layers),"timeout fixture commit failed");DepartureTransactionStep(menu.State());testNow+=20001;DepartureTransactionStep(menu.State());
        Check(gAutoResult==3&&!gCommitted&&!gPatcher.Applied(),"queued timeout was not retryable");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;flags.snapshot.role=2;flags.Attach();Check(!CommitFromUi(layers)&&AbyssUiFixtureAccess::Error(gCore.ui),"client could commit or rejection had no error");
        flags.snapshot.role=1;flags.available=false;flags.Attach();Check(!CommitFromUi(layers)&&AbyssUiFixtureAccess::Error(gCore.ui),"unavailable owner silently rejected commit");++departureCases;
    }
    ResetDeparture();{
        // No Deep Night provider: 确定 is refused with its own reason, and a provider lost
        // after the commit aborts with that reason instead of a lost-session error.
        NativeFlagsFixture flags;NativeMenuFixture menu;fixtureDeepNight=false;
        Check(!CommitFromUi(layers)&&AbyssUiFixtureAccess::Failure(gCore.ui)==kDeepNightMissing&&!gHostSessionToken.load()&&!gAutoStartReq.load(),
              "commit without a Deep Night provider was accepted or showed another reason");
        fixtureDeepNight=true;Check(CommitFromUi(layers)&&DepartureTransactionStep(menu.State()),"Deep Night provider fixture could not queue");
        fixtureDeepNight=false;gCore.ready=true;auto lost=menu.State();lost.nighterReady=false;UpdateArming(lost);gCore.ready=false;fixtureDeepNight=true;
        Check(gAutoResult==3&&!gAuto.phase&&!gCommitted&&!gHostSessionToken.load()&&!gPatcher.Applied()&&
              AbyssUiFixtureAccess::Failure(gCore.ui)==kDeepNightMissing,"lost Deep Night provider ended as a lost-session error");++departureCases;
    }
    ResetDeparture();{
        // Without Seamless a native party never receives 永夜: 确定 refuses it with its own
        // reason, solo still departs, and a party formed later is never treated as ready.
        NativeFlagsFixture flags;NativeMenuFixture menu;fixtureSeamless=false;
        Check(abyss_coop::runtime.ResetForTest(),"no-Seamless fixture retained a Steam room");
        gSettingsDialog=reinterpret_cast<std::uintptr_t>(menu.dialog.p);menu.dialog.Put<int>(0x19C8,2);flags.Attach();
        Check(!CommitFromUi(layers)&&AbyssUiFixtureAccess::Failure(gCore.ui)==kPartyNeedsSeamless&&!gHostSessionToken.load(),
              "native party without Seamless could commit");
        menu.dialog.Put<int>(0x19C8,0);
        Check(CommitFromUi(layers)&&DepartureTransactionStep(menu.State()),"solo without Seamless could not queue");
        abyss_departure::runtime.Pump(menu.dialog.p);UpdateArming(menu.State());flags.Publish();
        PollSessionPermission(NativeHubObservation(),testNow);
        abyss_departure::runtime.nativeState=0;Check(NativeSessionPermission()&&CoopPeersReady(),"solo without Seamless was not ready");
        abyss_departure::runtime.nativeState=2;testNow+=kPeerGraceMs+1;Check(!CoopPeersReady(),"party formed without Seamless became ready after the grace");
        abyss_departure::runtime.nativeState=-1;gSettingsDialog=0;++departureCases;
    }
    ResetDeparture();{
        // Seamless's multiplayer option with nobody else in the room never gets ready: 开始
        // says why instead of a vague party change later. Solo mode in the same room still commits.
        NativeFlagsFixture flags;NativeMenuFixture menu;menu.dialog.Put<int>(0x19C8,2);flags.Attach();abyss_coop::runtime.Pump(testNow);
        Check(!CommitFromUi(layers)&&AbyssUiFixtureAccess::Failure(gCore.ui)==kPartyModeAlone&&!gHostSessionToken.load()&&!gCommitted,
              "multiplayer mode alone in the room could commit");
        Check(DepartureErrorText(abyss_departure::Error::AuthorityLost)==abyss_departure::Message(abyss_departure::Error::Timeout)&&
              DepartureErrorText(abyss_departure::Error::PeersUnready).find("队友")==std::string::npos,
              "a solo player was told the party or teammates changed");
        menu.dialog.Put<int>(0x19C8,0);
        Check(CommitFromUi(layers)&&DepartureTransactionStep(menu.State()),"solo mode alone in the room could not queue");
        AutoAbort("offline alone-in-room cleanup");++departureCases;
        ResetCoopPair();
        Check(DepartureErrorText(abyss_departure::Error::AuthorityLost)==abyss_departure::Message(abyss_departure::Error::AuthorityLost),
              "a real party lost the owner/party-change explanation");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;
        Check(abyss_coop::runtime.ResetForTest(),"absent-lobby fixture retained a Steam room");
        flags.Attach();Check(CommitFromUi(layers),"local Core host lease could not commit without a Steam lobby");
        Check(DepartureTransactionStep(menu.State()),"local-only direct transaction was not queued");
        abyss_departure::runtime.Pump(menu.dialog.p);UpdateArming(menu.State());flags.Publish();
        PollSessionPermission(NativeHubObservation(),testNow);AbyssUiFixtureAccess::Hide(gCore.ui);gUiVisible=false;
        DepartureTransactionStep(menu.State());
        Check(abyss_departure::runtime.phase==abyss_departure::Phase::Ready&&NativeSessionPermission(),
              "absent-lobby local departure bypassed or lost the Core lease");
        abyss_departure::runtime.Pump(menu.dialog.p);DepartureTransactionStep(menu.State());
        Check(menu.acceptedCalls==1&&!gRun.active,"absent-lobby local transaction did not call native dispatcher or fabricated acceptance");
        AutoAbort("offline local cleanup");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture first;
        QueueNative(flags,first,layers);ArmNative(flags,first);SubmitNative(first);
        abyss_departure::runtime.openingPending=NativeOpeningPending;abyss_departure::runtime.openingReady=NativeOpeningReady;abyss_departure::runtime.openingStarted=NativeOpeningStarted;
        uintptr_t accept[2]={fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<uintptr_t>(first.dialog.p)};
        abyss_departure::HookAccepted(accept);UpdateDepartureHandoff(first.State());
        Check(gRun.active&&!gRun.confirmed,"reentry test lacks genuinely accepted provisional run");
        const auto oldToken=gHostSessionToken.load();const auto oldPoints=gPoints[0];
        NativeMenuFixture reopened;
        auto& native=abyss_departure::runtime;
        Check(native.RememberUiOrigin(reinterpret_cast<uintptr_t>(reopened.dialog.p)),"new own entry origin not recorded");
        gCore.ui.Open();gUiVisible=true;flags.Outside();flags.Attach();
        Check(!CommitFromUi(layers)&&gRun.active&&gHostSessionToken.load()==oldToken,
              "unknown/live scene could erase the old provisional run");
        flags.Hub();flags.Attach();
        Check(CommitFromUi(layers)&&!gRun.active&&gHostSessionToken.load()!=oldToken&&gPoints[0]==oldPoints,
              "cancelled selection left stale run or manufactured points on real UI reentry");
        Check(DepartureTransactionStep(reopened.State()),"fresh reentry transaction not queued");
        std::thread prepare([&]{abyss_departure::HookUpdate(reopened.dialog.p,0.f,nullptr);});prepare.join();
        ArmNative(flags,reopened);SubmitNative(reopened);
        Check(reopened.acceptedCalls==1&&gPatcher.Applied(),"native cancelled-selection retry stalled");
        AutoAbort("offline provisional reentry cleanup");++departureCases;
    }
    // A fast/native loading path may never render a modal/HeroSelect receipt.
    // A positively confirmed own expedition must release the waiting UI before
    // retiring the accepted native dialog, without waiting for a veil event.
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;
        QueueNative(flags,menu,layers);ArmNative(flags,menu);
        abyss_departure::runtime.onDispatch=CaptureNativeDispatch;
        SubmitNative(menu);
        uintptr_t accepted[2]={fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookAccepted(accepted);UpdateDepartureHandoff(menu.State());
        Check(gRun.active&&!gRun.confirmed,"scene release fixture lacks an accepted provisional run");
        AbyssUiFixtureAccess::WaitForNative(gCore.ui,gCommitSerial);gUiVisible=false;gUiHandoff=true;
        abyss_entry::runtime.uiOwnsInput=true;
        Check(!gCore.ui.ReleaseNativeHandoff(0)&&!gCore.ui.ReleaseNativeHandoff(gCommitSerial+1)&&gCore.ui.HandoffActive(),
              "wrong-generation receipt released the pending own UI");
        gRun.Observe({});UpdateDepartureHandoff(SortieState{});
        Check(gCore.ui.HandoffActive()&&InputBlocked(),"unknown/loading frame released the own handoff");
        flags.Outside();flags.Attach();
        abyss::ExpeditionObservation outside{};outside.known=true;outside.day1=true;
        gRun.Observe(outside);
        // A confirmed run can outlive one flag-bank/lease renewal. UI cleanup
        // must neither require that renewal nor manufacture permission for it.
        gSessionAllowed=false;UpdateDepartureHandoff(SortieState{});
        Check(gRun.confirmed&&!gCore.ui.HandoffActive()&&!gUiHandoff&&
              !abyss_entry::runtime.uiOwnsInput.load()&&!InputBlocked(),
              "confirmed own scene kept waiting UI/input after native dialog retirement");
        Check(gPatcher.Applied()&&!gSessionAllowed&&gRun.active,
              "UI release changed gameplay permission, effects, or settled the live run");
        Check(!abyss_departure::runtime.OwnsFlow(),"confirmed scene retained the menu transaction");
        AutoAbort("offline skipped-native-controls cleanup");++departureCases;
    }
    // Three full native-owned prepare/cancel/retry cycles, not direct acceptance.
    for(int cycle=0;cycle<3;++cycle){
        ResetDeparture();ResetCoopPair();NativeFlagsFixture flags;NativeMenuFixture menu;
        menu.dialog.Put<int>(0x19C8,2);QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        const auto token=gHostSessionToken.load();auto hidden=menu.State();hidden.visible=false;
        testNow+=11000;UpdateDepartureHandoff(hidden);UpdateDepartureHandoff(menu.State());
        Check(abyss_departure::runtime.OwnsFlow()&&!gRun.active&&gCommitted&&gPatcher.Applied(),"native party wait/list return was mistaken for failed departure");
        Check(gAuto.phase==0&&AutoDepartState()==0,"native party wait retained custom loading/input ownership");
        abyss_departure::runtime.Pump(menu.dialog.p);Check(menu.acceptedCalls==1&&menu.directAcceptedCalls==0,"native confirm was submitted twice");
        uintptr_t confirm[2]={fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookConfirm(confirm);
        Check(gHostSessionToken.load()==token&&gSessionAllowed&&gPatcher.Applied(),"host native confirm revoked a valid Abyss lease");
        // Cancel while party confirmation is still pending; this must roll
        // back and allow another independent commit with a new token.
        gCore.ready=true;
        abyss_departure::HookCancel(confirm);UpdateDepartureHandoff(menu.State());
        gCore.ready=false;
        Check(gAutoResult==3&&!gCommitted&&!gSessionAllowed&&!gPatcher.Applied()&&AbyssUiFixtureAccess::Error(gCore.ui),"native cancel was not visible, retryable and fully rolled back");
        Check(!memcmp(sp.p,spBytes.data(),sp.size)&&!memcmp(correct.p,correctBytes.data(),correct.size),"co-op cancellation leaked exact PARAM bytes");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        menu.targets.Put<int>(0,2);menu.dialog.Put<int>(0x10C4,3);uintptr_t confirm[2]={fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookConfirm(confirm);
        Check(!gHostSessionToken.load()&&!gSessionAllowed&&!gPatcher.Applied(),"ordinary co-op target retained host Abyss effects");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;flags.snapshot.role=2;flags.Hub();flags.Attach();
        menu.targets.Put<int>(0,100);menu.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(menu.targets.p+4));
        flags.Remote(layers,0x12345678,1);flags.Attach();PollSessionPermission(NativeHubObservation(),testNow);
        testNow+=500;flags.Remote(layers,0x12345678,2);flags.Attach();PollSessionPermission(NativeHubObservation(),testNow);
        Check(gSessionAllowed&&gRemoteSessionToken==0x12345678,"fresh remote heartbeat did not authorize client");
        uintptr_t confirm[2]={fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookConfirm(confirm);
        Check(gSessionAllowed&&gRemoteSessionToken==0x12345678&&!gSessionRevoked,"client native ready revoked host Abyss session");
        uintptr_t accepted[2]={fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookAccepted(accepted);Check(gSessionAllowed&&!gSessionRevoked,"client accepted callback revoked fresh opening lease");
        menu.targets.Put<int>(0,3);menu.dialog.Put<int>(0x10C4,3);abyss_departure::HookConfirm(confirm);
        Check(!gSessionAllowed&&gSessionRevoked,"ordinary client departure retained effects");++departureCases;
    }
    ResetDeparture();{
        auto state=NativeList();state.depart=1;
        // Exercise the production trigger. DebugDepart deliberately freezes authored preview frames.
        gCore.ui.SetFullDeparturePreview(false);
        Check(gCore.ui.StartNativeDeparture(0x72508u),"production departure event rejected");
        for(int frame=0;frame<10;++frame)gCore.ui.FrameDepart(state,0.1f,nullptr,{1280,720});
        Check(gCore.ui.DepartActive(),"departure veil disappeared before one second");
        for(int frame=10;frame<25;++frame)gCore.ui.FrameDepart(state,0.1f,nullptr,{1280,720});  // 1.8 s intro + 0.6 s exit
        Check(!gCore.ui.DepartActive(),"departure veil blocked native UI beyond about two and a half seconds");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        uintptr_t closure[2]={fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        gSessionAllowed=false;abyss_departure::HookConfirm(closure);
        // The game's own confirm is never swallowed; an unverified opening just is not kept.
        Check(native.phase==abyss_departure::Phase::Submitted&&native.confirmCalls.load()==1&&menu.acceptedCalls==2&&gHostSessionToken.load(),"unverified native confirm was swallowed or counted as a kept session");
        native.openingPending=nullptr;native.openingReady=nullptr;native.openingStarted=nullptr;AutoAbort("offline gate retry");++departureCases;
    }
    ResetDeparture();{
        NativeFlagsFixture flags;NativeMenuFixture menu;QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        uintptr_t closure[2]={fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookAccepted(closure);Check(native.startedTarget==reinterpret_cast<uintptr_t>(menu.dialog.p),"native accepted receipt did not latch started target");
        UpdateDepartureHandoff(menu.State());Check(gRun.active,"accepted host callback did not begin provisional run");
        const auto acceptedToken=gHostSessionToken.load();
        abyss_departure::HookCancel(closure);
        Check(native.startedTarget==reinterpret_cast<uintptr_t>(menu.dialog.p)&&gHostSessionToken.load()==acceptedToken&&
              native.phase!=abyss_departure::Phase::Failed,"retired UI cancel revoked already accepted native run");
        gSessionAllowed=false;Check(native.Keep(reinterpret_cast<uintptr_t>(menu.dialog.p)),"metadata delay revoked already accepted native run");
        native.openingPending=nullptr;native.openingReady=nullptr;native.openingStarted=nullptr;AutoAbort("offline accepted cleanup");++departureCases;
    }
    for(int variant=0;variant<3;++variant){ResetDeparture();if(variant)ResetCoopPair();
        // Party states never call accepted(): the native party branch waits on teammates and moves
        // on to HeroSelect. State 3 is the native standby, not everyone ready.
        NativeFlagsFixture flags;NativeMenuFixture menu;menu.dialog.Put<int>(0x19C8,variant?2:0);
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        const auto dialog=reinterpret_cast<uintptr_t>(menu.dialog.p);uintptr_t closure[2]={0,dialog};
        Check(!native.acceptedAt.load()&&native.dispatchState.load()==(variant?2:0),"submission claimed a departure before the native receipt");
        if(variant){
            UpdateDepartureHandoff(menu.State());
            Check(!gRun.active&&native.OwnsFlow()&&gCommitted&&gPatcher.Applied(),"party ready check began the run early or dropped the request");
            menu.dialog.Put<int>(0x19C8,3);
            const auto token=gHostSessionToken.load();
            if(variant==1){testNow+=300;Sleep(300);std::thread standby([&]{abyss_departure::HookUpdate(menu.dialog.p,0.f,nullptr);});standby.join();}
            else{
                // While everyone else gets ready the owner's cursor may drift onto 深夜 (ID 100 too).
                int sel=0;memcpy(&sel,menu.dialog.p+0x10C4,4);menu.dialog.Put<int>(0x10C4,8);
                uintptr_t confirm[2]={fakeImage+abyss_departure_contract::confirmVtableRva,dialog};abyss_departure::HookConfirm(confirm);
                abyss_departure::HookCancel(closure);menu.dialog.Put<int>(0x10C4,sel);
            }
            Check(!native.acceptedAt.load(),"native standby (state 3) was taken as everyone ready");
            Check(native.OwnsFlow()&&native.phase!=abyss_departure::Phase::Failed&&gHostSessionToken.load()==token&&gPatcher.Applied(),"native standby or its list closing revoked the run");
            UpdateDepartureHandoff(menu.State());Check(!gRun.active&&gAutoResult!=3,"native standby began the run or showed an error");
            Check(native.PartyAccepted(dialog,"party_heroselect")&&native.acceptedNativeState.load()==2&&native.startedTarget==dialog,"HeroSelect receipt did not latch the party run");
            UpdateDepartureHandoff(menu.State());Check(gRun.active&&gCommitted,"party HeroSelect receipt did not begin the provisional run");
        }
        native.openingPending=nullptr;native.openingReady=nullptr;native.openingStarted=nullptr;AutoAbort("offline party cleanup");++departureCases;
    }
    // 永夜 and 深夜 both depart through ID 100. After our submission, the leader choosing another
    // row (row confirm, or the departure pressed on it) must leave 永夜 quietly, before the game acts.
    for(int variant=0;variant<2;++variant){ResetDeparture();ResetCoopPair();
        NativeFlagsFixture flags;NativeMenuFixture menu;menu.dialog.Put<int>(0x19C8,2);
        QueueNative(flags,menu,layers);ArmNative(flags,menu);SubmitNative(menu);
        const auto dialog=reinterpret_cast<uintptr_t>(menu.dialog.p);
        UpdateDepartureHandoff(menu.State());
        Check(abyss_departure::runtime.OwnsFlow()&&gHostSessionToken.load()&&gPatcher.Applied(),"party submission not pending before the switch");
        menu.dialog.Put<int>(0x10C4,8);  // cursor on 深夜 (ID 100); the target vector still says 100
        if(variant==0)OrdinaryRowPicked(dialog,100);
        else{uintptr_t confirm[2]={fakeImage+abyss_departure_contract::confirmVtableRva,dialog};abyss_departure::HookConfirm(confirm);}
        Check(!gHostSessionToken.load()&&!gSessionAllowed&&!gPatcher.Applied()&&!abyss_departure::runtime.OwnsFlow(),"深夜 picked after 永夜 still carried 永夜");
        gCore.ready=true;UpdateDepartureHandoff(menu.State());testNow+=11000;UpdateDepartureHandoff(menu.State());gCore.ready=false;
        Check(gAutoResult!=3&&!AbyssUiFixtureAccess::Error(gCore.ui)&&!gRun.active,"switching to 深夜 showed an error or began a 永夜 run");
        Check(!memcmp(sp.p,spBytes.data(),sp.size)&&!memcmp(correct.p,correctBytes.data(),correct.size),"switching to 深夜 leaked 永夜 PARAM bytes");
        ++departureCases;
    }
    ResetDeparture();{
        // Picking another row with no pending 永夜 submission changes nothing.
        NativeFlagsFixture flags;NativeMenuFixture menu;
        OrdinaryRowPicked(reinterpret_cast<uintptr_t>(menu.dialog.p),100);
        Check(!gSessionRevoked.load(),"an ordinary row pick without 永夜 revoked a session");++departureCases;
    }
    ResetDeparture();gPatcher.Restore();
}
