//  guest 4 Hz hitch: a member in a room without the
// owner's proposal suspends on every poll. The PARAM tables are walked (ParamPatcher::Restore) only while
// they hold this session's rows: once at the edge, never per poll; a fresh proposal still re-arms.
static void TestGuestSuspendTables(const std::filesystem::path& raw){
    const auto spBytes=Load(raw/L"SpEffectParam.param"),correctBytes=Load(raw/L"ChaosMatchingCorrectParam.param");
    Block sp(spBytes.size()),correct(correctBytes.size());
    memcpy(sp.p,spBytes.data(),spBytes.size());memcpy(correct.p,correctBytes.data(),correctBytes.size());
    Check(gPatcher.AttachForTest(sp.Span(),correct.Span()),"guest suspend: private PARAM attach");
    auto vanilla=[&]{return !memcmp(sp.p,spBytes.data(),sp.size)&&!memcmp(correct.p,correctBytes.data(),correct.size);};
    // 1. The guest: in the owner's room, the owner has proposed nothing.
    {
        ResetDeparture();NativeFlagsFixture flags;CoopGuestBus bus;
        bus.Connect(false);flags.snapshot.role=1;flags.Hub();flags.Attach();abyss_opening::runtime.enabled=true;
        abyss_slow::suspendSkips=abyss_slow::suspendRestores=0;
        const auto report=gPatcher.Report();
        for(int i=0;i<12;++i){testNow+=250;bus.Poll();}
        Check(abyss_coop::runtime.Read().party.GetRole()==abyss_coop::Role::Client&&!gSessionAllowed&&!gPatcher.Applied(),
              "guest suspend: member without a proposal was not suspended");
        Check(abyss_slow::suspendSkips==12&&abyss_slow::suspendRestores==0,"guest suspend: a poll without applied rows walked the tables");
        Check(gPatcher.Report()==report&&vanilla(),"guest suspend: tables touched with nothing applied");
    }
    // 2. Armed for the owner's proposal, then the room read goes stale: the first suspended poll puts the
    // rows back byte-exact, the next ones skip; fresh room data re-arms (Apply revalidates the tables).
    {
        ResetDeparture();NativeFlagsFixture flags;CoopGuestBus bus;
        bus.packet.token=0x5A5A0201u;for(std::size_t i=0;i<abyss::kOptionCount;++i)bus.packet.layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
        bus.Connect();flags.snapshot.role=1;flags.Hub();flags.Attach();abyss_opening::runtime.enabled=true;bus.Poll();
        Check(gCoopClientArmedToken==bus.packet.token&&gSessionAllowed&&gPatcher.Applied()&&!vanilla(),"guest suspend: member did not arm");
        abyss_slow::suspendSkips=abyss_slow::suspendRestores=0;
        testNow+=8000;bus.Poll();
        Check(!abyss_coop::runtime.Read().fresh&&!gSessionAllowed&&!gPatcher.Applied()&&vanilla(),"guest suspend: stale member kept its rows");
        Check(abyss_slow::suspendRestores==1&&abyss_slow::suspendSkips==0,"guest suspend: the edge did not restore exactly once");
        const auto report=gPatcher.Report();
        Check(report.find("param restore:")==0&&report.find(" 0 rows restored")==std::string::npos,"guest suspend: the edge restore put nothing back");
        for(int i=0;i<8;++i){testNow+=250;bus.Poll();}
        Check(abyss_slow::suspendRestores==1&&abyss_slow::suspendSkips==8&&gPatcher.Report()==report&&vanilla(),
              "guest suspend: polls after the edge walked the tables again");
        bus.Publish();bus.Poll();
        Check(gSessionAllowed&&gPatcher.Applied()&&gCoopClientArmedToken==bus.packet.token&&!vanilla(),"guest suspend: fresh room data did not re-arm");
        bus.packet.stage=abyss_coop::Stage::Off;bus.Publish();bus.Poll();
        Check(!gPatcher.Applied()&&vanilla(),"guest suspend: owner Off left rows applied");
    }
    printf("GUEST_SUSPEND_TEST_PASS|checks=%d\n",checks);
}
