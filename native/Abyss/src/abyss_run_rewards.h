#pragma once
#include <algorithm>
#include <cstdint>
#include "abyss_reward_api.h"
#include "abyss_tuning.h"

namespace abyss {
// A run-scoped scheduler, separate from rank-point persistence. Admission is
// latched exactly once; factory failure never causes an automatic reward replay.
class RunRewards {
public:
    struct Lots { std::uint32_t purple, dayEnd, level; };
    void Reset() noexcept { *this = RunRewards{}; }
    unsigned Queued() const noexcept { return queued_; }
    int ObservedLevel() const noexcept { return highestLevel_; }
    int PendingLevels() const noexcept { return highestLevel_ < 0 ? 0 : highestLevel_ - creditedLevel_; }
    bool Rejected() const noexcept { return rejected_; }
    abyss_reward_abi::Result LastResult() const noexcept { return lastResult_; }

    // firstNight/secondNight: that night's boss has fallen (the fire appears), or the next day
    // already began. Each grants one day-end orb, once.
    template<class Submit>
    void Observe(int tier, bool firstNight, bool secondNight, int level, const Lots& lots, Submit&& submit) {
        using abyss_reward_abi::Reason;
        using abyss_reward_abi::Result;
        tier = std::clamp(tier, 0, 5);
        // Unknown/transient/reset readings cannot manufacture new level events.
        if (level >= 1 && level <= 999) {
            if (highestLevel_ < 0) highestLevel_ = creditedLevel_ = level;
            else highestLevel_ = std::max(highestLevel_, level);
        }
        if (tier < kLevelUpOrbTier && highestLevel_ >= 0) creditedLevel_ = highestLevel_;
        if (rejected_) return;
        auto admit = [&](std::uint32_t lot, Reason reason) {
            lastResult_ = static_cast<Result>(submit(lot, static_cast<std::uint32_t>(reason)));
            if (lastResult_ == Result::Invalid) rejected_ = true;
            if (lastResult_ != Result::Queued) return false;
            ++queued_; return true;
        };
        // The opening seed is an inventory item, scheduled separately with an
        // actual grant/cleanup receipt. Never enqueue a ball at spawn time.
        if (tier >= kDayEndOrbTier && firstNight && !secondDay_) {
            if (!admit(lots.dayEnd, Reason::SecondDay)) return;
            secondDay_ = true;
        }
        if (tier >= kDayEndOrbTier && secondNight && !thirdDay_) {
            if (!admit(lots.dayEnd, Reason::ThirdDay)) return;
            thirdDay_ = true;
        }
        // Catch up a multi-level increase without blocking Present or flooding
        // the Core queue. A rejected admission leaves the remaining count intact.
        for (unsigned budget = 0; tier >= kLevelUpOrbTier && creditedLevel_ >= 0 && creditedLevel_ < highestLevel_ && budget < 8; ++budget) {
            if (!admit(lots.level, Reason::LevelUp)) return;
            ++creditedLevel_;
        }
    }
private:
    bool secondDay_{}, thirdDay_{}, rejected_{};
    int highestLevel_ = -1, creditedLevel_ = -1;
    unsigned queued_{};
    abyss_reward_abi::Result lastResult_ = abyss_reward_abi::Result::NotReady;
};
} // namespace abyss
