#pragma once
// 女爵「重演」的伤害归属。
// 重演 = 敌人身上的 CSChrJamaisVuModule（模块表 +0x158）。女爵的重演子弹（30903005/30903006）给敌人挂上
// stateInfo 601 的效果（7010701 倍率 0.4、7290001 倍率 0.6）时，0x44A340 记下倍率、把敌人交给重演管理器；
// 之后敌人每帧更新（0x449860）按时间线把最近受到的伤害 × 倍率逐段重放，每段用 0x430F50 直接改血量，
// 不经过 0x437010／0x4314D0／0x431B30，所以以前统计不到。
// 重放本身不带“是谁放的”：只能在挂效果那一刻从敌人效果链表里 601 节点的施放者（节点 +0x70）认，
// 记在这张表里，重放时按敌人查。后挂的覆盖先挂的（两个女爵先后重演同一个敌人，算后一个）。
// 联机时只有敌人的主人那台真的扣血（0x430F50 先问 0x519EF0），别的电脑算出同样的数但不扣，
// 所以本机放的重演在本机没掉血时，按这一段的重放量（不超过当前血量）记。
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace dm::restage {
using U64 = std::uint64_t;
enum class Caster : std::uint8_t { Unknown, Local, Foreign };
// 一次重演能回放的时间有限（重放的是最近几秒受到的伤害，按同样的时间线放完）；30 秒足够放完，也不会拖到下一次
inline constexpr U64 kHoldMs = 30000;
struct Arm {
    U64 actor = 0, handle = 0, at = 0;
    Caster caster = Caster::Unknown;
    bool summon = false;
};
// 挂效果那一刻链表里所有 601 节点的施放者：有本机的就算本机（同一帧两个女爵同时重演同一个敌人才会有多个）
struct CasterTally {
    unsigned local = 0, foreign = 0, unknown = 0;
    bool summon = true;
    void Add(Caster c, bool fromSummon) noexcept {
        if (c == Caster::Local) { ++local; summon = summon && fromSummon; }
        else if (c == Caster::Foreign) ++foreign;
        else ++unknown;
    }
    unsigned Nodes() const noexcept { return local + foreign + unknown; }
    Caster Result() const noexcept { return local ? Caster::Local : foreign ? Caster::Foreign : Caster::Unknown; }
    bool Summon() const noexcept { return local && summon; }
};
template<std::size_t N>
class ArmTable {
    std::array<Arm, N> arms_{};
public:
    void Note(const Arm& arm) noexcept {
        if (!arm.actor || !arm.handle) return;
        Arm* slot = nullptr;
        for (auto& a : arms_) if (a.actor == arm.actor && a.handle == arm.handle) { slot = &a; break; }
        if (!slot) for (auto& a : arms_) if (!a.actor) { slot = &a; break; }
        if (!slot) {   // 满了：挤掉最早的
            slot = &arms_[0];
            for (auto& a : arms_) if (a.at < slot->at) slot = &a;
        }
        *slot = arm;
    }
    Arm Find(U64 actor, U64 handle, U64 now) const noexcept {
        for (const auto& a : arms_)
            if (a.actor && a.actor == actor && a.handle == handle && now >= a.at && now - a.at <= kHoldMs) return a;
        return {};
    }
};
// 这一段记多少：本机掉了血就记掉的；本机没掉血、在线、是本机放的重演，按重放量记（不超过当前血量）
struct Credit { std::uint32_t amount = 0; bool estimated = false; };
inline Credit CreditOf(U64 rawLoss, std::int32_t replayed, std::uint32_t hpBefore, bool online, bool local) noexcept {
    if (rawLoss) return {static_cast<std::uint32_t>(std::min<U64>(rawLoss, UINT32_MAX)), false};
    if (!online || !local || replayed <= 0 || !hpBefore) return {};
    return {std::min(static_cast<std::uint32_t>(replayed), hpBefore), true};
}
}
