#pragma once
namespace abyss {
// UI, trace and native credit use this single conversion. Below-neutral penalties are unchanged.
inline constexpr double MurkMultiplierFromReward(double reward) {
    return 1.0 + (reward - 1.0) / (reward >= 1.0 ? 2.0 : 3.0);
}
}
