#pragma once
// 命运武器: the card's states, clock and board numbers against a simulated TerrainFavor. Not an in-game test.
namespace fate_weapon {
namespace fixture {
inline fate_forge::View forged{}, live{};
inline bool menuBusy{}, menuUp{}, committed{}, present{true}, inHand{true}, atGrace{}, openFails{};
inline U32 opened{}, closed{}, promotes{}, promoteResult{fate_forge::Ok}, finds{};
inline std::uint32_t __cdecl Open(void* s) { ++opened; if (openFails) return 0; static_cast<MenuState*>(s)->handle[0] = 0x77; committed = false; return 40 + opened; }
inline std::uint32_t __cdecl Result(fate_forge::View* v) { if (!committed || v->serial != 40 + opened) return fate_forge::NotFound; const auto s = v->serial; *v = forged; v->serial = s; return fate_forge::Ok; }
inline std::uint32_t __cdecl Inspect(fate_forge::View* v, std::uint32_t find) { finds += find; if (!present) return fate_forge::NotFound; *v = live; return fate_forge::Ok; }
inline std::uint32_t __cdecl Promote(fate_forge::View* v) {
    ++promotes; if (promoteResult != fate_forge::Ok) return promoteResult;
    const U32 up = live.red ? 3 - live.grade : 1; live.weapon += up; live.grade += up; live.red = 0; *v = live; return fate_forge::Ok;
}
inline bool IsBusy() noexcept { return menuBusy; }
inline bool IsUp(MenuState& m) noexcept { return menuUp && m.handle[0] != 0; }
inline void DoClose(MenuState&) noexcept { ++closed; menuUp = false; }
inline bool Never() noexcept { return false; }
inline bool AtGrace() noexcept { return atGrace; }
inline bool InHand(UP, U32 h) noexcept { return inHand && h == live.handle; }
inline bool HasSummary(UP, std::uint64_t& stamp, U32& key) noexcept { stamp = 5; key = 6; return true; }
}   // namespace fixture
inline int Fixtures() noexcept {
    using namespace fixture;
    unsigned checks = 0; const char* failed = nullptr;
    const auto need = [&](bool ok, const char* what) { ++checks; if (!ok) { if (!failed) failed = what; printf("FATE_WEAPON_CHECK|%s|phase=%u|opened=%u|promotes=%u|count=%u|goals=%u|state=%u|paid=%u|done=%u|shown=%u\n", what, U32(run.phase), opened, promotes, quest::relicIn[Slot].count, quest::relicIn[Slot].goal[0], quest::relicIn[Slot].lost, quest::relicIn[Slot].paid, quest::relicIn[Slot].done, quest::relicHeld >> Slot & 1); } return ok; };
    const Ops saved = ops; const Run savedRun = run; const auto savedIn = quest::relicIn[Slot]; const U32 savedHeld = quest::relicHeld;
    ops = Ops{&Open, &Result, &Inspect, &Promote, &IsBusy, &IsUp, &DoClose, &Never, &AtGrace, &InHand, &HasSummary, false};
    std::uint64_t now = 1000000;
    const auto start = [&](U32 grade, U32 red) {
        run = Run{}; lastFight = 0; menuBusy = menuUp = committed = atGrace = openFails = false; present = inHand = true;
        opened = closed = promotes = finds = 0; promoteResult = fate_forge::Ok;
        forged = {}; forged.handle = 0x80000101u; forged.weapon = 41750000u + grade; forged.grade = grade; forged.red = red; forged.affix[0] = 8100100u;
        live = forged;
    };
    const auto step = [&](std::uint64_t ms, bool fight = false, bool hub = false, bool practice = false) {
        for (std::uint64_t t = 0; t < ms; t += 50) { now += 50; if (fight) Fight(now); Step(1, 2, now, hub, practice, true); }
    };
    const auto shown = [&] { return (quest::relicHeld >> Slot & 1) != 0; };
    const auto board = [&]() -> const quest::RelicIn& { return quest::relicIn[Slot]; };
    const auto stages = [&] { U32 n = 0; while (n < quest::kTiers && board().goal[n]) ++n; return n; };
    const auto choose = [&] { step(800); menuUp = true; step(200); committed = true; step(50); };

    // pure clock
    need(BattleMs(true, 1000, 1050, 1000) == 50 && !BattleMs(false, 1000, 1050, 1000) && !BattleMs(true, 0, 1050, 1000), "clock_needs_weapon_and_fight");
    need(BattleMs(true, 1000, 6000, 5950) == 50 && !BattleMs(true, 1000, 6001, 5950) && BattleMs(true, 9000, 9000, 1000) == 250, "clock_window_and_long_frame");
    // The menu waits for the reward menu, opens once, and a choice closes it.
    start(0, 0); menuBusy = true; step(3000); need(!opened && !shown(), "waits_for_other_menu");
    menuBusy = false; step(400); need(!opened, "quiet_first"); step(400); need(opened == 1 && run.phase == Phase::Opening, "opens");
    menuUp = true; step(5000); need(run.phase == Phase::Open && opened == 1 && !shown(), "stays_open");
    committed = true; step(50); need(run.phase == Phase::Tracking && shown() && stages() == 3 && board().goal[0] == 180 && board().goal[2] == 540 && !board().done && board().paid == 0, "white_three_stages");
    step(1700); need(closed == 1 && !run.closing, "menu_closed_after_choice");
    // Only fighting with it in hand counts, five seconds after the last hit it stops.
    need(!board().count && board().lost == ShowResting, "no_clock_without_fight");
    step(10000, true); need(board().count == 10 && board().lost == ShowFighting, "ten_seconds_fought");
    step(5000); const U32 five = board().count; step(5000); need(five == 15 && board().count == 15, "five_second_tail");
    inHand = false; step(300); step(10000, true); need(board().count == 15 && board().lost == ShowAway, "other_weapon_in_hand"); inHand = true;
    present = false; step(300, true); step(5000, true); need(board().count <= 15 && board().lost == ShowLost && finds, "weapon_dropped"); present = true; step(1500, true);
    // Three minutes: blue, purple, gold, then the quest is complete.
    step(170000, true); need(promotes == 1 && live.grade == 1 && board().done == 1 && stages() == 3 && board().paid == 1, "white_to_blue");
    // The merchant raised it to purple meanwhile: one stage left, the fought time stays.
    step(60000, true); const U32 kept = board().count; ++live.weapon; ++live.grade; step(300, true);
    need(stages() == 2 && board().count >= kept && board().paid == 2, "merchant_shortens");
    step(130000, true); need(promotes == 2 && live.grade == 3 && board().done == 2 && stages() == 2 && run.phase == Phase::Finished && board().paid == 3, "purple_to_gold_complete");
    step(400000, true); need(promotes == 2 && opened == 1, "complete_stays");
    step(100, false, true, false); need(run.phase == Phase::Idle && !shown(), "roundtable_resets");
    // Red: one stage, straight to gold.
    start(1, 1); choose(); need(stages() == 1 && board().paid == 4, "red_one_stage"); step(181000, true);
    need(promotes == 1 && live.weapon == 41750003u && !live.red && run.phase == Phase::Finished && board().done == 1, "red_to_gold");
    // Gold: no quest.
    start(3, 0); choose(); need(run.phase == Phase::Finished && !shown(), "gold_no_quest");
    start(3, 0); step(800); menuUp = true; step(200); menuUp = false; step(4000); need(shown(), "gold_cancel_waits"); atGrace = true; step(50); atGrace = false; choose(); need(run.phase == Phase::Finished && !shown(), "gold_after_cancel_off_board");
    // Closed without a choice: on the board, and the next grace opens it again after its own menu.
    start(2, 0); step(800); menuUp = true; step(500); menuUp = false; step(2000); need(run.phase == Phase::Closed, "late_commit_window");
    step(1500); need(run.phase == Phase::Grace && shown() && stages() == 1 && board().lost == ShowUnforged && !board().count, "not_chosen");
    step(20000, true); need(opened == 1 && !board().count, "waits_for_grace");
    atGrace = true; menuBusy = true; step(50); atGrace = false; step(3000); need(opened == 1, "level_up_menu_first"); menuBusy = false; step(800); need(opened == 2, "opens_after_grace");
    menuUp = true; step(200); committed = true; step(50); need(run.phase == Phase::Tracking && stages() == 1 && board().paid == 2, "chosen_second_time");
    // A grace flag nobody takes down is one touch.
    start(2, 0); atGrace = true; step(800); menuUp = true; step(500); menuUp = false; step(60000); need(opened == 1 && run.phase == Phase::Grace, "flag_left_up");
    atGrace = false; step(50); atGrace = true; step(1000); atGrace = false; need(opened == 2, "next_touch_opens");
    // Touched within the 3 s a late forging is waited for: opens as soon as they are over, once; a forging that did come drops it.
    start(2, 0); step(800); menuUp = true; step(500); menuUp = false; step(1000); need(run.phase == Phase::Closed, "still_waiting");
    atGrace = true; step(50); atGrace = false; step(1000); need(opened == 1, "not_before_the_wait_is_over"); step(3000); need(opened == 2, "early_touch_kept");
    menuUp = true; step(500); menuUp = false; step(20000); need(opened == 2 && run.phase == Phase::Grace, "early_touch_used_once");
    start(2, 0); step(800); menuUp = true; step(500); menuUp = false; step(500); atGrace = true; step(50); atGrace = false; committed = true; step(5000);
    need(run.phase == Phase::Tracking && opened == 1 && !run.again, "late_forging_drops_the_touch");
    // A commit that lands after the view closed still counts.
    start(1, 0); step(800); menuUp = true; step(200); menuUp = false; step(300); committed = true; step(50); need(run.phase == Phase::Tracking && stages() == 2, "late_commit_accepted");
    // The menu cannot open: five tries, then wait for a grace.
    start(1, 0); openFails = true; step(12000); need(opened == 5 && run.phase == Phase::Grace, "open_failures_bounded");
    // The native change refuses: retried, bounded, never repeated on success.
    start(2, 0); choose(); promoteResult = fate_forge::Rejected; step(181000, true); step(30000, true); need(promotes == 10 && run.phase == Phase::Finished, "promotion_retry_bounded");
    start(2, 0); choose(); promoteResult = fate_forge::NotReinforceable; step(181000, true); need(promotes == 1 && run.phase == Phase::Finished, "not_reinforceable_ends");
    // Training ground: works there, resets when the card or the place goes; the expedition starts afresh.
    start(0, 0); step(800, false, true, true); menuUp = true; step(200, false, true, true); committed = true; step(5000, true, true, true);
    need(run.phase == Phase::Tracking && run.practice && run.ms > 4000, "training"); step(50, false, true, false); need(run.phase == Phase::Idle, "training_card_removed");
    // Rejoin file: this expedition only.
    File f{Magic, 1, sizeof(File), 77, 6, U32(Phase::Tracking), 1, 5000, 5, 1000, forged};
    need(SameRun(f, 1, 5, 6, 1010) && SameRun(f, 77, 0, 0, 1010) && !SameRun(f, 77, 9, 6, 1010) && !SameRun(f, 1, 0, 0, 1010), "file_run_identity");
    need(!SameRun(f, 77, 5, 6, 999) && !SameRun(f, 77, 5, 6, 1000 + relic_sys::runsave::MaxAgeS + 1), "file_age");
    f.phase = U32(Phase::Open); need(!SameRun(f, 77, 5, 6, 1010), "file_phase"); f = File{}; need(!SameRun(f, 0, 0, 0, 1010), "file_empty");
    ops = saved; run = savedRun; quest::relicIn[Slot] = savedIn; quest::relicHeld = savedHeld; lastFight = 0;
    if (failed) { printf("FATE_WEAPON_FAIL|%s\n", failed); return 1; }
    printf("FATE_WEAPON_PASS|checks=%u|menu_clock_promotions_grace_training_file|NOT_GAMEPLAY\n", checks);
    return 0;
}
}   // namespace fate_weapon
