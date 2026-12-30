// NATIVE_SELFTEST only. 如履薄冰's banked orbs and 一掷千金's wheel prizes: a 潜在能力 is a three-choice orb .
namespace relic_pay_test {
using namespace relic_sys;
#define PAY_CHECK(x) do { if (!(x)) { printf("RELIC_PAY_FAIL|line=%d|%s\n", __LINE__, #x); return 1; } } while (false)
inline int Check() {
    const auto priorRng = rng; const auto priorThin = eng::thin; const U32 priorQueued = eng::queued;
    rng.s = 0xDEA12u;
    U32 orbs = 0, gear = 0;
    for (int round = 0; round < 100; ++round) {
        eng::queued = 0; eng::thin = eng::ThinRun{};
        for (int i = 0; i < 40; ++i) eng::Bank(0, 2, 1, 'L', 1);
        PAY_CHECK(eng::thin.n == 40 && eng::queued == 0);
        eng::PayNight(1, "test");
        PAY_CHECK(eng::thin.n == 0 && eng::queued == 40 && eng::thin.claimed == 40);
        for (U32 i = 0; i < eng::queued; ++i) {
            const eng::OrbReq& r = eng::queue[i]; const U32 lot = eng::PayLot(r);
            if (r.why == eng::kThinGear) { ++gear; PAY_CHECK(lot == RelicThinGearLots[2]); }   // the best colour
            else { ++orbs; PAY_CHECK(r.why == eng::kThinOrb && lot == kOrbLot + (0 * 9 + 2 * 3 + 1) * 10u); }   // its own three
            PAY_CHECK(IsAbyssRewardLot(lot) && PrivateRewardCount(lot) == 3);
        }
    }
    PAY_CHECK(orbs + gear == 4000 && gear > 850 && gear < 1150);
    eng::queued = 0; eng::thin = eng::ThinRun{};
    eng::Bank(1, 1, 1, 'b', 3);   // the final day: straight out
    PAY_CHECK(eng::thin.n == 0 && eng::queued == 1);
    for (U8 c = 0; c < 3; ++c) {  // a run saved before 'p' (given at once then) is the orb of its colour
        const eng::OrbReq r{{c, c, c}, 'p', 0};
        PAY_CHECK(eng::PayLot(r) == kOrbLot + c * 130u && RelicOrbLot(eng::PayLot(r)));
    }
    for (U32 prize = 4; prize <= 6; ++prize) {   // the wheel's own orb, three choices
        PAY_CHECK(eng::WheelPrize(0, 0, prize) == -1);
        PAY_CHECK(IsAbyssRewardLot(lottery_policy::Lot(prize)) && PrivateRewardCount(lottery_policy::Lot(prize)) == 3);
    }
    PAY_CHECK(eng::WheelPrize(0, 0, lottery_policy::PrizeCount) == -1);
    // A local insertion that produced zero records must not eat a paid exchange.
    // With no game loaded PayOrb gets no player, a deterministic zero-created path.
    const auto priorNext = eng::nextOrb;
    const eng::OrbReq savedHead = eng::queue[0], savedSecond = eng::queue[1];
    PAY_CHECK(!LocalPlayer());
    for (char why : {'A', 'N', 'L'}) {
        eng::queued = 0; eng::nextOrb = 0;
        eng::Queue(2, 2, 2, why);
        for (unsigned i = 0; i < 5; ++i) eng::PayOrb(0, 1000 + i * 1200);
        PAY_CHECK(eng::queued == (why == 'L' ? 0u : 1u));
        if (why == 'L') continue;
        const auto later = eng::nextOrb;
        PAY_CHECK(later > 5800 + 1200 && eng::queue[0].why == why);
        eng::PayOrb(0, later - 1);
        PAY_CHECK(eng::nextOrb == later && eng::queued == 1);
        eng::Queue(0, 1, 2, 'A');
        eng::PayOrb(0, later);
        PAY_CHECK(eng::queued == 2 && eng::queue[0].c[0] == 0 && eng::queue[1].why == why && eng::queue[1].c[0] == 2);
    }
    eng::queue[0] = savedHead; eng::queue[1] = savedSecond; eng::nextOrb = priorNext;
    printf("ASC_PAID_ORB_PASS|normal_and_guaranteed|zero_created|backoff|rotate|free_unchanged\n");
    rng = priorRng; eng::thin = priorThin; eng::queued = priorQueued;
    printf("RELIC_PAY_PASS|orbs=%u|gear=%u|final_day|old_save|wheel_orb\n", orbs, gear);
    return 0;
}
#undef PAY_CHECK
} // namespace relic_pay_test
