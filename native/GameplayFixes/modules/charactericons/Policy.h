#pragma once
#include "Contracts.h"
#include <cstddef>

namespace icons {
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
    bool maleniaSkill = false;
    bool maleniaUltimate = false;
    bool counterReady = false;
    bool crimsonForm = false;
    bool glassForm = false;
    bool recluseReady = false;
};
struct Selection { uint8_t category; int32_t iconId; int mode; bool enhanced; };
class Policy {
    uintptr_t player_ = 0;
    uintptr_t effects_ = 0;
    int mode_ = -1;
    bool haveUltimate_ = false;
    uint8_t ultimateCategory_ = 0;
    int32_t ultimateId_ = 0;
public:
    Selection Select(Slot slot, const GaugeState& input, const Snapshot& snapshot) noexcept {
        Selection result{input.category, input.iconId, -1, false};
        if (!snapshot.valid || !snapshot.player || !snapshot.effects) {
            player_ = effects_ = 0;
            mode_ = -1;
            haveUltimate_ = false;
            return result;
        }
        if (player_ != snapshot.player || effects_ != snapshot.effects) {
            player_ = snapshot.player;
            effects_ = snapshot.effects;
            mode_ = -1;
            haveUltimate_ = false;
        }
        // : Abyss points HeroParam 8 at her own art when her 技艺 / 绝招 is picked (the hero menu shows it too).
        const bool executor = input.category == MenuIcon &&
            (slot == Slot::Skill ? (input.iconId == ExecutorSkill || input.iconId == MaleniaSkill) :
                (input.iconId == CrucibleBeast || input.iconId == ScarletAeonia || input.iconId == MaleniaUltimate));
        if (executor) {
            // 1 = her skill, 2 = her ultimate; no marker = the native one (Core keeps the markers on).
            mode_ = (snapshot.maleniaSkill ? 1 : 0) | (snapshot.maleniaUltimate ? 2 : 0);
        } else if (slot == Slot::Skill) {
            // The same actor can be reused when changing character in the lobby.
            mode_ = -1;
            haveUltimate_ = false;
        }
        result.mode = mode_;
        // Her skill / ultimate get her own images; the native ones show the original
        // ultimate (HeroParam 8 was pointed at 41850, Wylder's passive disc).
        const int hers = slot == Slot::Skill ? 1 : 2;
        if (executor && mode_ > 0 && (mode_ & hers)) result.iconId = slot == Slot::Skill ? MaleniaSkill : MaleniaUltimate;
        else if (slot == Slot::Skill && input.category == MenuIcon && input.iconId == UndertakerSkill) {
            // NightCurse Undertaker form; the markers are exclusive, crimson wins a transient overlap.
            if (snapshot.crimsonForm) result.iconId = CrimsonSkill;
            else if (snapshot.glassForm) result.iconId = GlassSkill;
        }
        else if (executor && slot == Slot::Ultimate) result.iconId = CrucibleBeast;
        if (slot == Slot::Ultimate) {
            // The displayed ultimate image (after the mapping above). Preserve the
            // namespace even for dynamic art.
            ultimateCategory_ = result.category;
            ultimateId_ = result.iconId;
            haveUltimate_ = true;
        } else if (executor && mode_ > 0 && (mode_ & 1) && snapshot.counterReady) {
            // Native "Enhanced" loop, the Undertaker's purple glow (GaugeState byte 8). The empowered skill plays
            // her ultimate: show the displayed one, or hers when the ultimate slot is the native beast.
            result.enhanced = true;
            if (!(mode_ & 2)) {
                result.category = MenuIcon;
                result.iconId = MaleniaUltimate;
            } else if (haveUltimate_) {
                result.category = ultimateCategory_;
                result.iconId = ultimateId_;
            }
        }
        if (slot == Slot::Skill && snapshot.recluseReady) result.enhanced = true;
        // Ready is sampled on every call, never latched with mode_. Removing it
        // immediately returns the normal skill image on the next update.
        return result;
    }
};
}
