#include "abyss_model.h"
#include "run_model_verify.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace abyss;

static void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static void Example(const char* name, const Layers& layers, int points, int level,
                    double reward, uint64_t victory, double murk) {
    Check(DifficultyPoints(layers) == points, "example difficulty points");
    Check(DifficultyLevel(layers) == level, "example level");
    Check(std::abs(RewardMultiplier(layers) - reward) < .0051, "example reward");
    Check(WinPoints(layers) == victory, "example victory points");
    Check(std::abs(MurkMultiplier(layers) - murk) < .0051, "example murk");
    std::cout << name << ' ' << points << ' ' << level << ' ' << RewardMultiplier(layers)
              << ' ' << WinPoints(layers) << ' ' << MurkMultiplier(layers) << '\n';
}

int main() {
    try {
        static_assert(kOptionCount == 19 && kFieldOptionCount == 18);
        Check(VerifyRunModel() > 0, "run contract");
        static_assert(kRewardCurve == 1.0 && kRewardFloor == .25);
#if defined(ABYSS_RED_REWARD_TESTS)
        Check(kRedRewardTests && kRedMutationTestFactor == 20.0, "explicit test red factor");
#else
        Check(!kRedRewardTests && kRedMutationTestFactor == 1.0, "test red factor in production");
#endif
        Check(kProtocolPayloadBits == 109 && kProtocolReservedBits == 157, "protocol layout");
        Check(ClampLayer(6, 5) == 3 && ClampLayer(8, 50) == 10 &&
              ClampLayer(8, -50) == -10 && ClampLayer(0, 1000) == 100,
              "old saved layer clamp");
        for (size_t i = 0; i < kOptionCount; ++i) {
            Check(kOptions[i].category == (i < 8 || i == 18 ? Category::Enemy : Category::Player), "category order");
            Check((kOptions[i].boostCap > 0) == (i >= 8 && i < 17), "boost order");
            for (int n = MinLayer(i); n <= MaxLayer(i); ++n) {
                Layers one{}; one[i] = int8_t(n);
                Layers decoded{}; bool mode = false;
                const auto packet = EncodeLayers(true, one);
                Check(DecodeLayers(packet, mode, decoded) && mode && decoded == one, "layer wire roundtrip");
            }
        }
        Check(MurkMultiplierFromReward(1.0)==1.0,"neutral murk changed");
        Check(MurkMultiplierFromReward(4.0)==2.5,"positive murk conversion");
        Check(MurkMultiplierFromReward(.25)==.75,"below-neutral murk penalty changed");
        Check(std::abs(MurkMultiplierFromReward(1.000002)-1.000001)<1e-12,"above-neutral boundary");
        Check(std::abs(MurkMultiplierFromReward(.999997)-.999999)<1e-12,"below-neutral boundary");
        Layers l{};
        Example("zero", l, 0, 0, 1, 100, 1.000000000000);
        for (int i = 0; i < 6; ++i) l[i] = 3;
        Example("six-by-three", l, 24, 1, 1.646674603175, 165, 1.323337301588);
        l = {}; l[2] = l[3] = 10;
        Example("later-ten", l, 30, 2, 1.447248677248, 145, 1.223624338624);
        l = {}; l[2] = 50;
        Example("later-fifty", l, 100, 4, 2.291005291005, 229, 1.645502645502);
        l = {}; for (int i = 0; i < 4; ++i) l[i] = 20;
        l[4] = l[5] = 3; l[6] = l[7] = 1;
        l[8] = l[9] = l[10] = 2; l[12] = 3; l[17] = 1;
        Example("medium", l, 171, 6, 6.127830687831, 613, 3.563915343915);
        l = {}; for (int i = 0; i < 4; ++i) l[i] = 30;
        for (int i = 4; i < 18; ++i) l[i] = int8_t(MaxLayer(i));
        Example("heavy", l, 429, 11, 14.506746031746, 1451, 7.753373015873);
        l = {}; for (int i = 0; i < 18; ++i) l[i] = int8_t(MaxLayer(i));
        Example("all-weak", l, 849, 19, 25.973730158730, 2597, 13.486865079365);
        l = {}; l[8] = l[9] = l[10] = -2;
        Example("three-boosts", l, 0, 0, 0.610000000000, 61, 0.870000000000);
        l = {}; for (int i = 0; i < 18; ++i) l[i] = int8_t(MinLayer(i));
        Example("all-boost", l, 0, 0, .25, 25, 0.750000000000);
        l = {}; for (int i = 0; i < 4; ++i) l[i] = 20;
        l[4] = l[5] = 3; l[6] = l[7] = 1;
        l[8] = l[9] = l[10] = -5; l[12] = 3; l[17] = 1;
        Example("medium-mixed", l, 125, 5, 4.552830687831, 455, 2.776415343916);
        l = {}; l[0] = l[2] = 30;
        Example("lv5-health", l, 120, 5, 2.646031746032, 265, 1.823015873016);
        Check(std::abs(EffectFactor(Effect::Health,false,l)-1.9)<1e-10 &&
              std::abs(EffectFactor(Effect::Health,true,l)-2.5)<1e-10, "LV5 HP is linear");
        l = {}; for(int i=0;i<4;++i) l[i]=100;
        Example("all-four-100", l, 600, 14, 15.333730158730, 1533, 8.166865079365);
        Check(EffectFactor(Effect::Health,false,l)==5.5 && EffectFactor(Effect::Health,true,l)==8.5 &&
              EffectFactor(Effect::Attack,false,l)==4 && EffectFactor(Effect::Attack,true,l)==5.5,
              "100 layers include 50 doubled steps");
        l = {}; l[0]=30; l[2]=30; l[15]=-10; 
        Example("lv5-rune-boost", l, 80, 4, 1.446031746032, 145, 1.223015873016);
        l = {}; l[0]=30; l[2]=30; l[10]=-10; 
        Example("lv5-damage-boost", l, 100, 4, 1.896031746032, 190, 1.448015873016);
        l = {}; l[0]=30; l[2]=30; l[15]=-10; l[10]=-10; 
        Example("lv5-both-boost", l, 60, 3, 0.696031746032, 70, 0.898677248677);
        l = {}; l[0]=30; l[2]=30; l[15]=10; 
        Example("lv5-rune-weaken", l, 160, 5, 4.246031746032, 425, 2.623015873016);
        l = {}; l[0]=30; l[2]=30; l[10]=10; 
        Example("lv5-damage-weaken", l, 140, 5, 3.246031746032, 325, 2.123015873016);
        for(size_t i=0;i<4;++i) {
            const double step=kOptions[i].perLayer;
            Check(std::abs(OptionFactor(i,50)-(1+50*step))<1e-10,"50th layer changed unexpectedly");
            Check(std::abs(OptionFactor(i,51)-(1+52*step))<1e-10,"51st layer does not use a double step");
            Check(std::abs(RewardStep(i,50)-2*RewardStep(i,49))<1e-10,"reward does not follow doubled stat increment");
        }
        l = {};
        for (int n = 0; n <= 3; ++n) {
            l[6] = int8_t(n);
            Check(ScaleRun(l).mutation == 1.0 + n, "red enemy count not +100% per layer");
            Check(ScaleRun(l).mutation * kRedMutationTestFactor == (1.0 + n) * kRedMutationTestFactor,
                  "explicit red test factor changed per-layer rate");
        }
        for (size_t i = 0; i < kOptionCount; ++i)
            Check(int(kOptions[i].cap) + kOptions[i].boostCap <= StoredCapacity(i), "stored cap overflow");
        std::cout << "VALUES_PASS options=19 examples=17 red_layers=4\n";
    } catch (const std::exception& e) {
        std::cerr << "VALUES_FAIL " << e.what() << '\n'; return 1;
    }
}
