#pragma once
#include "Contracts.h"
#include <cstddef>

namespace icons {
// The native gauge consumes its complete 0x60-byte state synchronously. Only
// the image-reference category and ID are overridden in a temporary copy.
struct GaugeState {
    uint8_t preserved[0x58];
    uint8_t category;
    uint8_t padding[3];
    int32_t iconId;
};
static_assert(sizeof(GaugeState) == 0x60);
static_assert(offsetof(GaugeState, category) == 0x58);
static_assert(offsetof(GaugeState, iconId) == 0x5c);

enum class Slot { Skill, Ultimate };
struct Snapshot {
    uintptr_t player = 0;
    uintptr_t effects = 0;
    bool valid = false;
    bool beast = false;
    bool malenia = false;
    bool native = false;
};
struct Selection {
    uint8_t category;
    int32_t iconId;
    int mode;
};
class Policy {
    uintptr_t player_ = 0;
    uintptr_t effects_ = 0;
    int mode_ = -1;
public:
    Selection Select(Slot slot, const GaugeState& input, const Snapshot& snapshot) noexcept {
        Selection result{input.category, input.iconId, -1};
        if (!snapshot.valid || !snapshot.player || !snapshot.effects) {
            player_ = effects_ = 0;
            mode_ = -1;
            return result;
        }
        if (player_ != snapshot.player || effects_ != snapshot.effects) {
            player_ = snapshot.player;
            effects_ = snapshot.effects;
            mode_ = -1;
        }
        const bool executor = input.category == MenuIcon &&
            (slot == Slot::Skill ? input.iconId == ExecutorSkill :
                (input.iconId == CrucibleBeast || input.iconId == ScarletAeonia));
        if (executor) {
            // Match HKS: one exclusive marker wins; a temporary missing or
            // ambiguous pair retains the last confirmed selection for this actor.
            if (snapshot.malenia != snapshot.native) mode_ = snapshot.malenia ? 1 : 0;
            result.mode = mode_;
            if (mode_ >= 0) {
                result.category = slot == Slot::Skill && mode_ == 1 ? ItemIcon : MenuIcon;
                result.iconId = slot == Slot::Skill ?
                    (mode_ == 1 ? Waterfowl : ExecutorSkill) :
                    (mode_ == 1 ? ScarletAeonia : CrucibleBeast);
            }
        } else {
            // The same actor allocation can survive a lobby character change.
            mode_ = -1;
        }
        if (slot == Slot::Ultimate && snapshot.beast) {
            result.category = MenuIcon;
            result.iconId = CrucibleBeast;
        }
        return result;
    }
};
}
