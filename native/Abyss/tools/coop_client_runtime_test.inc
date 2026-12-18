// Includes the real render/session/native-ready code. Only Steam and game/Core boundaries
// are inert fixture endpoints; real PARAM input bytes are private and checked on rollback.
struct CoopGuestBus {
    std::uint64_t lobby=101,owner=111,self=222;abyss_coop::Packet packet{};std::string text,ack;
    bool rosterReady=true;
    static inline CoopGuestBus* active=nullptr;
    CoopGuestBus(){active=this;packet.lobby=lobby;packet.owner=owner;packet.stage=abyss_coop::Stage::Armed;packet.sequence=1;packet.token=777;}
    void Connect(bool publish=true){
        auto& r=abyss_coop::runtime;Check(r.ResetForTest(),"co-op runtime fixture reset");abyss_coop::Api a;a.matchmaking=a.user=this;
        a.self=[](void* p)->std::uint64_t{return static_cast<CoopGuestBus*>(p)->self;};
        a.owner=[](void* p,std::uint64_t)->std::uint64_t{return static_cast<CoopGuestBus*>(p)->owner;};
        a.count=[](void* p,std::uint64_t)->int{return static_cast<CoopGuestBus*>(p)->rosterReady?2:0;};
        a.member=[](void* p,std::uint64_t,int i)->std::uint64_t{auto& b=*static_cast<CoopGuestBus*>(p);return i?b.self:b.owner;};
        a.data=[](void* p,std::uint64_t,const char*)->const char*{return static_cast<CoopGuestBus*>(p)->text.c_str();};
        a.setData=[](void*,std::uint64_t,const char*,const char*)->bool{return false;};
        a.memberData=[](void* p,std::uint64_t,std::uint64_t,const char*)->const char*{return static_cast<CoopGuestBus*>(p)->ack.c_str();};
        a.setMemberData=[](void* p,std::uint64_t,const char*,const char* value){static_cast<CoopGuestBus*>(p)->ack=value;};
        a.transport=[](abyss_reconnect::Snapshot& t)->bool{auto& b=*active;t={};t.master=t.savedMaster=b.lobby;t.self=b.self;t.owner=b.owner;return true;};
        r.AttachForTest(a);r.SeeLobby(lobby);if(publish){Publish(false);Publish(true);}else r.Pump(testNow);
    }
    void Publish(bool advance=true){if(advance){++packet.sequence;testNow+=1000;}text=abyss_coop::Encode(packet);abyss_coop::runtime.Pump(testNow);}
    void Poll(const abyss::ExpeditionObservation& o=NativeHubObservation()){
        PollSessionPermission(o,testNow);abyss_coop::runtime.Pump(testNow);
    }
};
static void TestMemberReadyHeld(){
    // The owner readied first; the member's room read then went stale while it got to its own
    // ready. Its list reopening, ready and accepted (cursor drifted onto 深夜, ID 100 too) keep the
    // owner's 永夜 and fresh room data brings it back. Only another expedition in the request
    // vector leaves it.
    // a member who opens the list only after the owner departed finds [100,x] in it, the
    // cursor on an ordinary row (variant 2); its 准备 keeps the owner's run. Two other IDs still leave (3).
    for(int variant=0;variant<4;++variant){
        ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;CoopGuestBus bus;
        bus.packet.token=0x5A5A0001u+variant;for(std::size_t i=0;i<abyss::kOptionCount;++i)bus.packet.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        bus.Connect();flags.snapshot.role=1;flags.Hub();flags.Attach();abyss_opening::runtime.enabled=true;bus.Poll();
        bus.packet.stage=abyss_coop::Stage::Departing;bus.Publish();bus.Poll();
        Check(gCoopClientArmedToken==bus.packet.token&&gSessionAllowed&&gPatcher.Applied(),"member did not arm for the owner who readied first");
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        menu.targets.Put<int>(0,100);menu.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(menu.targets.p+4));menu.dialog.Put<int>(0x10C4,8);
        if(variant>=2){
            menu.dialog.Put<int>(0x10C4,0);menu.targets.Put<int>(0,variant==2?100:3);menu.targets.Put<int>(4,variant==2?3:7);
            menu.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(menu.targets.p+8));
        }
        testNow+=8000;bus.Poll();
        Check(!abyss_coop::runtime.Read().fresh&&!gSessionAllowed&&MemberHoldsProposal(),"stale member fixture did not suspend while holding the proposal");
        auto hidden=menu.State();hidden.visible=false;UpdateArming(hidden);UpdateArming(menu.State());
        const auto dialog=reinterpret_cast<std::uintptr_t>(menu.dialog.p);
        std::array<std::uintptr_t,2> confirm{fakeImage+abyss_departure_contract::confirmVtableRva,dialog},accepted{fakeImage+abyss_departure_contract::acceptedVtableRva,dialog};
        if(variant==1||variant==3){
            if(variant==1)menu.targets.Put<int>(0,3);
            abyss_departure::HookConfirm(confirm.data());
            Check(gSessionRevoked&&!gSessionAllowed&&!gPatcher.Applied(),variant==1?"member following the owner to another expedition kept 永夜":
                  "member with two other expeditions in its request kept 永夜");
        }else{
            abyss_departure::HookConfirm(confirm.data());abyss_departure::HookAccepted(accepted.data());
            Check(!gSessionRevoked.load()&&!abyss_coop::runtime.Read().terminal&&gCoopClientArmedToken==bus.packet.token,
                  "member ready or list reopening during a stale room read dropped the owner's 永夜");
            bus.Publish();bus.Poll();
            Check(gSessionAllowed&&gPatcher.Applied()&&gRemoteSessionToken==bus.packet.token&&gRun.active&&gRun.client&&gRuntimeLayers==bus.packet.layers,
                  "fresh room data did not bring the member into the owner's 永夜");
        }
        native.openingPending=nullptr;native.openingReady=nullptr;native.openingStarted=nullptr;
        ResetDeparture();gPatcher.Restore();
    }
}
static void TestCoopClientRuntime(const std::filesystem::path& raw){
    const auto spBytes=Load(raw/L"SpEffectParam.param"),correctBytes=Load(raw/L"ChaosMatchingCorrectParam.param");Block sp(spBytes.size()),correct(correctBytes.size());
    memcpy(sp.p,spBytes.data(),spBytes.size());memcpy(correct.p,correctBytes.data(),correctBytes.size());Check(gPatcher.AttachForTest(sp.Span(),correct.Span()),"co-op private PARAM attach");
    // Literal ordering: slot 1 is the Steam guest, a native callback has
    // no readable target before the owner's proposal, then the menu vanishes.
    {
        ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;CoopGuestBus bus;
        bus.lobby=109775240000000001ull;bus.owner=76561198000000002ull;bus.self=76561198000000001ull;
        bus.packet.lobby=bus.lobby;bus.packet.owner=bus.owner;bus.packet.master=bus.lobby;
        bus.packet.origin=bus.owner;bus.packet.run=8000000000000000001ull;bus.packet.token=1000000001u;
        bus.packet.roster={bus.self,bus.owner};bus.packet.rosterCount=2;
        for(std::size_t i=0;i<abyss::kOptionCount;++i)bus.packet.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        // Slot 1 in a multiplayer list. Zero denotes a solo list that deliberately ignores stale room hints.
        menu.dialog.Put<int>(0x19C8,2);
        bus.rosterReady=false;bus.Connect(false);flags.snapshot.role=1;flags.Hub();flags.Attach();
        abyss_opening::runtime.enabled=true;
        Check(!abyss_coop::runtime.Read().party.Valid()&&abyss_coop::runtime.Read().bridgeRoom==bus.lobby&&
              !CommitFromUi(bus.packet.layers)&&gBeginReject==2,"unknown bridged guest was authorized as local slot1 host");
        bus.rosterReady=true;abyss_coop::runtime.Pump(testNow);
        auto missing=std::array<std::uintptr_t,2>{fakeImage+abyss_departure_contract::confirmVtableRva,0};
        abyss_departure::HookConfirm(missing.data());
        Check(!gSessionRevoked.load()&&abyss_coop::runtime.Read().party.self==bus.self&&
              abyss_coop::runtime.Read().party.owner==bus.owner,"unreadable preproposal callback revoked slot1 Steam guest");
        auto custom=std::array<std::uintptr_t,2>{fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<std::uintptr_t>(menu.dialog.p)};
        const auto before=menu.acceptedCalls;abyss_departure::HookConfirm(custom.data());
        Check(menu.acceptedCalls==before&&!gSessionRevoked,"custom row leaked into ordinary selector before proposal");
        bus.Publish(false);bus.Publish(true);bus.Poll();
        Check(gClient&&gRemoteSessionToken==bus.packet.token&&gCoopClientArmedToken==bus.packet.token&&gPatcher.Applied(),"late literal owner proposal did not arm slot1 guest");
        bus.packet.stage=abyss_coop::Stage::Departing;bus.Publish();bus.Poll();
        menu.targets.Put<int>(0,100);menu.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(menu.targets.p+4));
        auto& native=abyss_departure::runtime;native.openingPending=NativeOpeningPending;
        native.openingReady=NativeOpeningReady;native.openingStarted=NativeOpeningStarted;
        auto accepted=std::array<std::uintptr_t,2>{fakeImage+abyss_departure_contract::acceptedVtableRva,reinterpret_cast<std::uintptr_t>(menu.dialog.p)};
        abyss_departure::HookAccepted(accepted.data());bus.Poll();
        Check(native.startedTarget==reinterpret_cast<std::uintptr_t>(menu.dialog.p)&&gRun.active&&gRun.client&&
              gRuntimeLayers==bus.packet.layers,"late proposal did not bind immutable guest run at real accepted observer");
        bus.text.clear();abyss_coop::runtime.Pump(testNow+1000);bus.Poll();
        abyss_departure::HookConfirm(missing.data());
        Check(gRun.active&&gRemoteSessionToken==bus.packet.token&&!gSessionRevoked&&gRuntimeLayers==bus.packet.layers,
              "invitation metadata gap or retired callback revoked accepted custom guest run");
        native.openingPending=nullptr;native.openingReady=nullptr;native.openingStarted=nullptr;
        ResetDeparture();gPatcher.Restore();
    }
    for(int round=0;round<3;++round){
        ResetDeparture();NativeFlagsFixture flags;NativeMenuFixture menu;CoopGuestBus bus;
        bus.packet.token=800+round;for(std::size_t i=0;i<abyss::kOptionCount;++i)bus.packet.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        bus.Connect();Check(abyss_coop::runtime.Read().fresh,"guest transport not fresh");
        flags.snapshot.role=1;flags.Hub();flags.Attach();
        // No passing ACK while Core import or native opening is unavailable.
        abyss_opening::runtime.enabled=false;bus.Poll();Check(bus.ack.empty()&&!gCoopClientArmedToken.load(),"failed native opening installation ACKed");
        abyss_opening::runtime.enabled=true;flags.failImport=true;bus.Poll();Check(bus.ack.empty()&&!gCoopClientArmedToken.load(),"old Core without import API ACKed");
        flags.failImport=false;bus.Poll();
        Check(gClient&&!gFlags.LocalHost()&&gSessionAllowed.load()&&gRemoteSessionToken.load()==bus.packet.token,"guest with native hub slot1 did not get remote authorization");
        Check(abyss_coop::AckMatches(bus.ack,bus.packet)&&gPatcher.Applied()&&gCoopClientArmedToken==bus.packet.token,"guest ready ACK missing after real PARAM/opening preparation");
        bool mode=false;abyss::Layers readback{};Check(gFlags.ReadNetwork(mode,readback)&&mode&&readback==bus.packet.layers,"guest runtime did not retain all18 signed options");
        Check(!CommitFromUi(bus.packet.layers)&&!gHostSessionToken.load(),"guest could manufacture a host departure");
        // The client's native ready button retains the lobby owner's session even in slot1.
        menu.targets.Put<int>(0,100);menu.settings.Put<uintptr_t>(0x60,reinterpret_cast<uintptr_t>(menu.targets.p+4));
        const std::array<std::uintptr_t,2> closure{fakeImage+abyss_departure_contract::confirmVtableRva,reinterpret_cast<uintptr_t>(menu.dialog.p)};
        abyss_departure::HookConfirm(const_cast<std::uintptr_t*>(closure.data()));
        Check(!gSessionRevoked.load()&&gSessionAllowed.load()&&gRemoteSessionToken==bus.packet.token,"guest native ready revoked the owner token");
        bus.packet.stage=abyss_coop::Stage::Departing;bus.Publish();gCore.ready=true;bus.Poll();
        Check(!gRun.active&&!gCore.ui.DepartActive(),"guest proposal alone started the run before native acceptance");
        abyss_coop::runtime.ObserveNativeStart(bus.packet.token);bus.Poll();
        Check(gRun.active&&gRun.client&&!gRun.confirmed&&!gCore.ui.DepartActive(),"native accepted guest run did not arm without showing the pre-ready veil");
        gCore.ready=false;
        // Local-hub publisher overwrites physical N while the client loads to actor slot2.
        for(int i=0;i<abyss_flag_abi::PacketBits;++i)flags.Set(abyss::NetworkFlag(i),false);flags.Set(7970,false);
        flags.snapshot.role=2;flags.snapshot.player+=0x100;flags.Attach();RefreshClientOpeningAuthorization();
        Check(gFlags.ReadNetwork(mode,readback)&&mode&&readback==bus.packet.layers&&flags.lease.role==2,"guest loading actor-slot transition dropped effective N or native opening authorization");
        abyss::ExpeditionObservation day;day.known=day.day1=true;
        bus.Publish();bus.Poll(day);gRun.Observe(day);gRun.Observe(day);bus.Poll(day);
        Check(gRun.active&&gRun.client&&gCoopClientSawDay,"client playable state was not observed");
        abyss::ExpeditionObservation day2;day2.known=day2.day2=true;bus.Poll(day2);
        Check(gAppliedLater&&gSessionAllowed&&gPatcher.Applied(),"later-day setup not applied");
        const std::vector<unsigned char> laterSp(sp.p,sp.p+sp.size),laterCorrect(correct.p,correct.p+correct.size);
        abyss::ExpeditionObservation unknown;bus.Poll(unknown);
        Check(gAppliedLater&&gSessionAllowed&&gPatcher.Applied(),"unknown loading downgraded later-day permissions");
        Check(!memcmp(sp.p,laterSp.data(),sp.size)&&!memcmp(correct.p,laterCorrect.data(),correct.size),"unknown loading rewrote later-day PARAM values");
        // Retired opening receipts cannot lock out an authenticated Playing view.
        abyss_opening::runtime.Observe(true,true,2,true,false,true,true);
        abyss_opening::runtime.Observe(true,true,2,true,false,true,true);
        Check(!abyss_opening::runtime.BindSession(bus.packet.token,2),"retired receipt setup did not reject BindSession");
        auto live=abyss_coop::runtime.Read();live.packet.stage=abyss_coop::Stage::Playing;live.nativeLive=true;gRun.confirmed=false;
        Check(PollCoopClient(live,day2,testNow)&&gSessionAllowed&&gPatcher.Applied(),"Playing effects depended on retired opening receipt");gRun.confirmed=true;
        // Explicit owner Off revokes buffs and disallows a future ordinary run.
        bus.packet.stage=abyss_coop::Stage::Off;bus.Publish();bus.Poll(day);
        Check(!gSessionAllowed.load()&&!gPatcher.Applied()&&bus.ack.empty()&&!gCoopClientArmedToken.load(),"owner Off left guest buffs or ACK active");
        Check(!memcmp(sp.p,spBytes.data(),sp.size)&&!memcmp(correct.p,correctBytes.data(),correct.size),"client cancellation failed byte-exact PARAM restoration");
        Check(!gFlags.ReadNetwork(mode,readback),"ordinary guest inherited saved N bank");
    }
    TestMemberReadyHeld();
    // the owner re-picked 永夜 while this member still loaded back from the last run.
    // It follows from its own hub: no arm, ACK or opening authorization from the old world's day
    // flags or the hub load, and reaching the hub arms the run instead of dropping it as returned.
    {
        ResetDeparture();NativeFlagsFixture flags;CoopGuestBus bus;
        bus.packet.token=0x5A5A0101u;for(std::size_t i=0;i<abyss::kOptionCount;++i)bus.packet.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        bus.Connect();flags.snapshot.role=1;flags.Hub();flags.Set(abyss::kHubFlag,false);flags.Set(abyss::kDay3Flag,true);flags.Attach();
        abyss_opening::runtime.enabled=true;
        abyss::ExpeditionObservation old;old.known=old.day3=true;
        bus.Poll(old);bus.packet.stage=abyss_coop::Stage::Departing;bus.Publish();bus.Poll(old);
        Check(bus.ack.empty()&&!gCoopClientArmedToken.load()&&!gSessionAllowed.load()&&!gPatcher.Applied()&&!gCoopClientSawDay,
              "member still in the last expedition armed the owner's next proposal");
        flags.Set(abyss::kDay3Flag,false);abyss::ExpeditionObservation loading;loading.known=true;
        bus.Poll(loading);RefreshClientOpeningAuthorization();
        bool mode=false;abyss::Layers readback{};
        Check(!gFlags.ReadNetwork(mode,readback)&&!gSessionAllowed.load(),"hub-load carry authorized the opening of a proposal not yet reached");
        flags.Hub();bus.Publish();bus.Poll();
        Check(gCoopClientArmedToken==bus.packet.token&&gRemoteSessionToken==bus.packet.token&&gSessionAllowed&&gPatcher.Applied()&&
              abyss_coop::AckMatches(bus.ack,bus.packet)&&!abyss_coop::runtime.Read().terminal,"member reaching the hub dropped the owner's next proposal");
        ResetDeparture();gPatcher.Restore();
    }
    abyss_opening::runtime.enabled=false;ResetDeparture();gPatcher.Restore();
}
