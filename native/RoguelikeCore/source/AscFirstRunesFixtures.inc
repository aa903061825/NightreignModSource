// NATIVE_SELFTEST only. Real record, engine, result reader and disk saves. The native add-effect call is a bare ret.
namespace asc_first_test {
using namespace relic_sys;
inline UP pg{}, rg{};
template<class T> inline T& At(UP p) noexcept { return *reinterpret_cast<T*>(p); }
#define ASC_CHECK(x) do { if (!(x)) { printf("ASC_RUNES_FAIL|line=%d|%s\n", __LINE__, #x); return 1; } } while (false)
inline int Check() {
    const UP prior = imageBase;
    imageBase = reinterpret_cast<UP>(VirtualAlloc(nullptr, 0x3C20000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    ASC_CHECK(imageBase);
    {   // CFG ends the process on a call into non-executable memory, so the stand-in has to be executable
        const UP at = imageBase + selection_abi::effectApplyRva; DWORD was = 0;
        At<U8>(at) = 0xC3;
        ASC_CHECK(VirtualProtect(reinterpret_cast<void*>(at), 1, PAGE_EXECUTE_READWRITE, &was));
    }
    const UP g = imageBase + 0x10000;
    pg = g + 0x1000; rg = g + 0x3000;
    At<UP>(imageBase + GdmRva) = g; At<UP>(g + 8) = pg; At<UP>(g + 0x40) = rg;
    const auto priorRng = rng;
    rng.s = 0xDEA12u; // normally seeded by relic file load, not run by this fixture
    At<U8>(pg + 0xC7) = 1; At<U8>(pg + 0x710) = 1;
    At<UP>(rg) = imageBase + quest::kResultGameVt; At<UP>(rg + 8) = imageBase + quest::kSummaryDataVt;
    At<U8>(rg + 0x8E0) = 1; At<U32>(rg + 0x14) = 19; At<std::uint64_t>(rg + 0x18) = 123456789;
    U32& total = At<U32>(rg + 0x98);
    auto& party = sinner_invasion::coop::party;
    const auto oldParty = party;
    const bool oldHub = quest::atHub.exchange(false);
    const auto oldStore = std::move(store); store = Store{};
    wchar_t dir[MAX_PATH]{}, work[MAX_PATH + 64]{}, path[1100]{};
    GetTempPathW(MAX_PATH, dir);
    swprintf_s(work, L"%sasc-first-%lu", dir, GetCurrentProcessId());
    ASC_CHECK(CreateDirectoryW(work, nullptr));
    swprintf_s(store.path, L"%s\\test.relics", work);
    ASC_CHECK(runsave::Path(path));
    auto& rs = runsave::rs;
    relic_api::Rec r{}; r.uid = 123; r.core = 1; r.engine = 4; r.grade = 1;
    r.tune[0] = 31; r.tune[1] = r.tune[2] = -1;
    store.equip[0][0][kCoreSlot] = r.uid;
    const UP chr = g + 0x7000;
    auto soul = [&](int level) { At<int>(pg + eng::kLevelOff) = level; eng::Tick(chr, pg, 1, 1000); return eng::run.row[3]; };
    auto row = [](int percent) { return percent == 100 ? 0u : kEngSoul.base + static_cast<U32>(percent - kEngSoul.lo); };
    for (int step = 0; step <= 15; ++step) {
        r.step[0] = static_cast<int16_t>(step);
        ASC_CHECK(Legal(r));
        store.relics = {r}; eng::cur = eng::ReadCore(0); eng::run = eng::Run{};
        eng::run.e = eng::cur.e; eng::run.live = true;
        rs = {}; rs.live = rs.decided = true; peers::s.run = 12345;
        const int want = 115 + step;
        total = 0;
        for (int level = 1; level <= 7; ++level) { runsave::AscTick(pg); ASC_CHECK(soul(level) == row(want)); }
        total = 99999; runsave::AscTick(pg);
        ASC_CHECK(!rs.asc.reached && !runsave::AscSpent() && soul(7) == row(want));
        const int purse = At<int>(pg + 0x6C) = 10;
        const U32 crossing = step % 2 ? 100500u : 100000u;
        total = crossing; runsave::AscTick(pg);
        ASC_CHECK(rs.asc.reached == crossing && rs.ascDirty && runsave::AscSpent() && soul(3) == 0 && soul(7) == 0);
        ASC_CHECK(total == crossing && At<int>(pg + 0x6C) == purse);   // no one-time runes any more
        total = 99999; runsave::AscTick(pg); ASC_CHECK(soul(7) == 0);  // never comes back within the run
        printf("ASC_RUNES_STEP_PASS|step=%d|before=%d|earned=%u|after=100\n", step, want, crossing);
    }
    // with the permanent 调律 27 (+3..8 %): the two multiply, only this one ends
    r.grade = 2; r.tune[1] = 27; r.step[1] = 5; ASC_CHECK(Legal(r));
    store.relics = {r}; eng::cur = eng::ReadCore(0); rs.asc = {}; total = 0;
    ASC_CHECK(soul(7) == row(140));   // 1.08 x 1.30
    total = 100000; runsave::AscTick(pg); ASC_CHECK(soul(7) == row(108));
    r.grade = 1; r.tune[1] = -1; r.step[1] = 0; store.relics = {r}; eng::cur = eng::ReadCore(0); total = 200000;
    rs.asc = {}; eng::cur.has[31] = false; runsave::AscTick(pg);
    eng::cur.has[31] = true; eng::run.e = eng::Young; runsave::AscTick(pg); eng::run.e = eng::Ascetic;
    quest::atHub = true; runsave::AscTick(pg); quest::atHub = false;
    run.settled = true; runsave::AscTick(pg); run.settled = false;
    runsave::AscTick(pg + 8);
    At<UP>(g + 0x40) = 0; runsave::AscTick(pg); At<UP>(g + 0x40) = rg;
    At<UP>(rg) = 0; runsave::AscTick(pg); At<UP>(rg) = imageBase + quest::kResultGameVt;
    At<U8>(rg + 0x8E0) = 0; runsave::AscTick(pg); At<U8>(rg + 0x8E0) = 1;
    total = ~0u; runsave::AscTick(pg);
    ASC_CHECK(!rs.asc.reached);
    printf("ASC_RUNES_GATES_PASS|no_tune|other_engine|hub|settled|nonlocal|bad_result|inactive\n");
    party = {}; party.count = 2; party.lobby = 44; party.self = 33; party.owner = 22;
    peers::mateN = 1; peers::mates[0].steam = 22; peers::mates[0].run = 321;
    eng::ascPurchases = 0x1234; eng::exchanges = 7; run.raider = 13;
    total = 99999; runsave::Start(10000); runsave::Tick(10001);
    runsave::File f{};
    ASC_CHECK(!runsave::AscSpent() && runsave::Read(f) && !f.asc.reached && f.raider == 13 && f.run == 321);
    {   // Save before a successful retry, restart immediately and use the same owner's id.
        const auto oldNext = eng::nextOrb;
        const auto previousLimit = localSlotLimit.load();
        localSlotLimit = 6;
        At<UP>(imageBase+0x3C0F0A8) = reinterpret_cast<UP>(fixture::world.data());
        At<UP>(reinterpret_cast<UP>(fixture::world.data())+0x174E8) = reinterpret_cast<UP>(fixture::player.data());
        At<UP>(imageBase+0x3C10B68) = reinterpret_cast<UP>(fixture::itemManager.data());
        fixture::endpoint(abi::rewardFactoryRva,reinterpret_cast<UP>(&fixture::reward));
        const UP modules=g+0x9000, hpBlock=g+0x9400, phys=g+0x9800;
        At<UP>(chr+0x1B8)=modules; At<UP>(modules)=hpBlock; At<UP>(hpBlock+8)=chr;
        At<UP>(modules+0x68)=phys; At<UP>(phys+8)=chr;
        At<int>(hpBlock+0x140)=At<int>(hpBlock+0x144)=100;
        At<U8>(phys+0x92)=1;
        bool allPaid=true;
        for (U32 slot=1;slot<=6;++slot) {
            // Don't call fixture::reset here. It also marks the Core as installed.
            fixture::orbs={}; fixture::factoryCalls=0;
            At<int>(reinterpret_cast<UP>(fixture::data.data())+8)=static_cast<int>(slot);
            At<int>(pg+8)=static_cast<int>(slot);
            fixture::accepted=false;
            eng::queued=0; eng::nextOrb=0;
            eng::GoldOrb(slot & 1 ? 'A' : 'N');
            for (unsigned i=0;i<5;++i) eng::PayOrb(chr,12000+i*1200);
            ASC_CHECK(eng::queued==1 && eng::queue[0].tries==5 && fixture::factoryCalls==5);
            runsave::File snap{}; runsave::Fill(snap,18000); ASC_CHECK(runsave::Write(snap));
            fixture::accepted=true;
            eng::PayOrb(chr,22000);
            ASC_CHECK(!eng::queued && fixture::orbs[slot]==1);
            runsave::Start(23000); runsave::Tick(23001);
            ASC_CHECK(rs.restored);
            const U32 replay=eng::queued;
            eng::PayOrb(chr,24000);
            printf("PAID_REJOIN|slot=%u|reloaded=%u|grants=%d\n",slot,replay,fixture::orbs[slot]);
            allPaid &= !replay && fixture::orbs[slot]==1;
            quest::State q{}; (void)quest::Fold(q);
            for (int mode=0;mode<3;++mode) {
                eng::queued=0; eng::nextOrb=0; eng::GoldOrb(slot & 1 ? 'A' : 'N');
                eng::queue[0].tries=5;
                const auto calls=fixture::factoryCalls;
                run.settled=mode==0; At<int>(hpBlock+0x140)=mode==1 ? 0 : 100;
                At<U8>(phys+0x92)=mode==2 ? 0 : 1;
                eng::PayOrb(chr,25000);
                printf("PAID_HOLD|slot=%u|case=%d|calls=%d|pending=%u\n",slot,mode,fixture::factoryCalls-calls,eng::queued);
                allPaid &= fixture::factoryCalls==calls && eng::queued==1;
                run.settled=false; At<int>(hpBlock+0x140)=100; At<U8>(phys+0x92)=1;
                if (mode==0) eng::queued=0; // hub clears the settled run
                else { eng::PayOrb(chr,26000); allPaid &= fixture::factoryCalls==calls+1 && !eng::queued; }
            }
        }
        ASC_CHECK(allPaid);
        At<UP>(chr+0x1B8)=0;
        At<int>(reinterpret_cast<UP>(fixture::data.data())+8)=0;
        fixture::orbs={}; fixture::factoryCalls=0;
        At<int>(pg+8)=0; localSlotLimit=previousLimit; eng::nextOrb=oldNext;
        At<UP>(imageBase+0x3C0F0A8)=At<UP>(imageBase+0x3C10B68)=0;
        ASC_CHECK(runsave::Write(f));
    }
    {   // A verified hero, same lobby, six seats. No owner loadout for > 20 s; a different guest is present.
        const auto original = f;
        f.quest.held = 137u << quest::kWitchShift;
        ASC_CHECK(runsave::Write(f));
        party.count = 6; peers::mateN = 2; peers::mates[1].steam = 99; peers::mates[1].run = 777;
        peers::mates[0].run = 0;
        runsave::Start(11000); runsave::Tick(11001); runsave::Tick(31001); runsave::Tick(36501);
        runsave::File disk{};
        ASC_CHECK(runsave::Read(disk));
        printf("SIX_REJOIN_WAIT|run=%u|disk=%u|old=%u|saved_stacks=%u|decided=%u\n",
            peers::s.run, disk.run, f.run, disk.quest.held >> quest::kWitchShift, unsigned(rs.decided));
        ASC_CHECK(disk.run == f.run && disk.quest.held == f.quest.held && !rs.restored);
        ASC_CHECK(rs.decided && rs.provisional && !eng::hold && !quest::restoreOpen.load());
        ASC_CHECK(runsave::Read(disk, true) && disk.run == peers::s.run && disk.run != f.run);
        quest::witchStacks = 2; quest::witchNoted = 0;
        quest::Note(quest::State{});
        party.owner = party.self; runsave::Tick(37000);
        const U32 promoted = peers::Own(party).run;
        ASC_CHECK(rs.provisional && runsave::Read(disk) && disk.run == f.run);
        party.owner = 22; peers::mates[0].run = f.run;
        At<U8>(pg + 0xC7) = 0; runsave::Tick(37200); ASC_CHECK(rs.provisional && !rs.restored);
        At<U8>(pg + 0xC7) = 1; runsave::Tick(37500);
        ASC_CHECK(peers::Own(party).run == f.run);
        quest::State board{};
        ASC_CHECK(rs.restored && quest::Fold(board) && quest::witchStacks.load() == 139 && !quest::Fold(board));
        runsave::Tick(38200); ASC_CHECK(!quest::Fold(board) && quest::witchStacks.load() == 139);
        quest::witchStacks = 0; quest::RestoreDecided(nullptr);
        peers::mates[0].run = 0;
        runsave::Start(41000); runsave::Tick(63000);
        // A second waiting guest now sees the first guest promoted to owner.
        party.owner = 99; peers::mates[1].run = promoted;
        runsave::Tick(63500); runsave::Tick(68501);
        ASC_CHECK(runsave::Read(disk));
        printf("PROMOTED_RELAY|wire=%u|disk=%u|stacks=%u|provisional=%u\n", promoted, disk.run,
               disk.quest.held >> quest::kWitchShift, unsigned(rs.provisional));
        ASC_CHECK(!promoted && rs.provisional && disk.run == f.run && disk.quest.held == f.quest.held);
        peers::mates[1].run = 777; runsave::Tick(68502);
        ASC_CHECK(rs.decided && !rs.restored && peers::s.run == 777 && !quest::backDue && !quest::witchStacks.load());
        party.owner = 22; peers::mates[0].run = 0;
        ASC_CHECK(runsave::Write(f));
        runsave::Start(66000); runsave::Tick(66500); party.count = 1; runsave::Tick(87500);
        ASC_CHECK(rs.provisional && runsave::Read(disk) && disk.run == f.run);
        party.count = 6; At<U8>(pg + 0xC7) = 2; peers::mates[0].run = f.run; runsave::Tick(88000);
        ASC_CHECK(!rs.restored && !quest::backDue);
        At<U8>(pg + 0xC7) = 1;
        party.count = 2; party.owner = 22; peers::mateN = 1; peers::mates[1] = {};
        ASC_CHECK(runsave::Write(original));
        // The native party may appear only AFTER we stop waiting for the old save.
        party.count = 1; peers::mates[0].run = 0;
        ASC_CHECK(runsave::Write(f));
        runsave::Start(90000); runsave::Tick(90001); runsave::Tick(110001);
        ASC_CHECK(rs.decided && peers::s.run);
        // A real menu write between solo fallback and the first party snapshot.
        ASC_CHECK(runsave::SpendReroll(3,0));
        ASC_CHECK(runsave::Read(disk));
        printf("RELAY_IMMEDIATE|prior=321|disk=%u|stacks=%u\n",disk.run,disk.quest.held >> quest::kWitchShift);
        ASC_CHECK(disk.run==f.run && disk.quest.held==f.quest.held);
        ASC_CHECK(runsave::Read(disk,true) && disk.run==peers::s.run && disk.reroll.used==1);
        quest::witchNoted=0; quest::witchStacks=2;
        quest::Note(quest::State{});
        party.count = 6; // peers::Tick sends before runsave::Tick
        const U32 early = peers::Own(party).run;
        runsave::Tick(110002); runsave::Tick(115003);
        ASC_CHECK(runsave::Read(disk));
        printf("LATE_PARTY_GUEST|first=%u|wire=%u|disk=%u|stacks=%u\n", early,
               peers::Own(party).run, disk.run, disk.quest.held >> quest::kWitchShift);
        ASC_CHECK(!early && !peers::Own(party).run && disk.run==f.run && disk.quest.held==f.quest.held);
        peers::mates[0].run = f.run; runsave::Tick(115004);
        ASC_CHECK(rs.restored && peers::Own(party).run==f.run);
        quest::State folded{}; (void)quest::Fold(folded);
        printf("REVIEW65|late_party|old=137|new=2|merged=%u\n",quest::witchStacks.load());
        ASC_CHECK(quest::witchStacks.load()==139 && !quest::Fold(folded)); // review65
        quest::witchNoted=0; quest::witchStacks=0;
        // A real host starting alone must still announce its number to late joiners.
        party.count = 1; runsave::Start(120000); runsave::Tick(141000);
        party.owner = party.self; party.count = 6; runsave::Tick(141001);
        ASC_CHECK(peers::Own(party).run && peers::Own(party).run == peers::s.run);
        party.owner = 22; party.count = 2; runsave::Tick(141002);
        ASC_CHECK(peers::Own(party).run == peers::s.run);
        ASC_CHECK(runsave::Write(original));
        printf("SIX_REJOIN_PASS|late_owner|no_peer_guess|137+2_once|new_owner_different_run|self_promotion|pgd_gap|hero_change\n");
    }
    eng::ascPurchases = 0; eng::exchanges = 0;
    runsave::Start(11000); peers::mates[0].run = 0; total = 100100; runsave::Tick(11001);
    ASC_CHECK(rs.have && !rs.decided && !runsave::AscSpent());
    peers::mates[0].run = 321; runsave::Tick(11251);
    ASC_CHECK(rs.restored && eng::exchanges == 7 && eng::ascPurchases == 0x1234 && runsave::AscSpent());
    ASC_CHECK(runsave::Read(f) && f.asc.reached == 100100 && !f.asc.paid && f.raider == 13);   // written at once
    ASC_CHECK(f.spare[1] == 0x34 && f.spare[2] == 0x12 && runsave::Fresh(f));
    runsave::End(); ASC_CHECK(runsave::Read(f) && f.questOnly && f.asc.reached == 100100);
    // reconnect with a summary counting from zero again: off while the run id is unknown, and after
    total = 0; peers::mates[0].run = 0; runsave::Start(12000); runsave::Tick(12001);
    ASC_CHECK(!rs.decided && runsave::AscSpent());
    peers::mates[0].run = 321; runsave::Tick(12251);
    ASC_CHECK(rs.restored && rs.asc.reached == 100100 && runsave::AscSpent());
    At<std::uint64_t>(rg + 0x18)++; runsave::Tick(12501);
    ASC_CHECK(runsave::AscSpent() && runsave::Read(f) && f.asc.reached == 100100 && f.asc.stamp == 123456790);
    // a file of v69-v71, paid at the old one-time award, is past the goal too
    f.asc.paid = 1; ASC_CHECK(runsave::Write(f));
    runsave::Start(13000); runsave::Tick(13001);
    ASC_CHECK(rs.restored && runsave::AscSpent());
    // new peer run id, same native summary: off while the summary is unreadable, and after
    peers::mates[0].run = 521; At<UP>(g + 0x40) = 0;
    runsave::Start(15000); runsave::Tick(15001);
    ASC_CHECK(rs.decided && !rs.restored && runsave::AscSpent() && runsave::Read(f) && f.run == 321 && f.asc.reached);
    At<UP>(g + 0x40) = rg; runsave::Tick(15251);
    ASC_CHECK(!rs.restored && runsave::AscSpent() && runsave::Read(f) && f.run == 521 && f.asc.reached == 100100);
    party = {}; runsave::Start(16000); runsave::Tick(16001); ASC_CHECK(!rs.decided && runsave::AscSpent());
    runsave::Tick(37000); ASC_CHECK(rs.decided && runsave::AscSpent());
    // the next run (new summary) has the bonus again
    At<std::uint64_t>(rg + 0x18)++; total = 0; runsave::Start(38000); runsave::Tick(59000);
    ASC_CHECK(rs.decided && !rs.asc.reached && !runsave::AscSpent());
    total = 100000; runsave::Tick(59250); ASC_CHECK(rs.asc.reached == 100000 && runsave::AscSpent());
    ASC_CHECK(!async_log::Observation("RELIC_ASC_EARLY_RUNES_END|"));
    printf("ASC_RUNES_RESTART_PASS|summary_reset|wait_owner|old_paid_file|same_summary_new_id|missing_result_preserves_disk|next_run_on|log_enabled\n");
    run.settled = true; runsave::End(); run.settled = false;
    ASC_CHECK(GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES);
    ASC_CHECK(runsave::SavePath(path,true) && GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES);
    printf("ASC_RUNES_SAVE_PASS|real_disk|immediate|partial|full|raider|purchases|settled_clear\n");
    RemoveDirectoryW(work);
    rng = priorRng; quest::atHub = oldHub; quest::RestoreDecided(nullptr);
    eng::cur = {}; eng::run = {}; eng::ascPurchases = 0; eng::exchanges = 0; eng::ground = {};
    peers::mates[0] = {}; peers::mateN = 0; party = oldParty; store = oldStore; run = {};
    VirtualFree(reinterpret_cast<void*>(imageBase), 0, MEM_RELEASE); imageBase = prior;
    return 0;
}
#undef ASC_CHECK
} // namespace asc_first_test
