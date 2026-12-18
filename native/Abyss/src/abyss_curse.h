// 深渊 (internal: NightCurse) run settings: a 永夜 run whose layers come from the curse tiers,
// plus the tiers themselves for what 永夜's layers cannot express (enemy strength by 深渊 level,
// the per-class curses and the player curse rows). Rewards follow the curse total alone.
#pragma once
#include "abyss_tuning.h"
#include "shenyuan_model.h"
#include <array>
#include <cstdint>
#include <string>

namespace abyss_curse {
using shenyuan::Tiers;
// Option indices in shenyuan::kOptions (append-only, saved Tiers keep this order).
enum Opt : int {
    Thunder = 0, Chain = 1, Erosion = 2, Red = 3,
    Bleed = 4, Poison = 5, Rot = 6, Frost = 7, Sleep = 8, Madness = 9, Death = 10,
    Trash = 11, Boss = 12, Lord = 13, Steady = 14,
    FlaskSleep = 15, FlaskWeak = 16, DrinkDamage = 17,
    Revive = 18, LowHp = 19, Paper = 20, Breath = 21, Overdraw = 22, Rusty = 23, Ultimate = 24, Charm = 25,
    Aroma = 26, Graze = 27, Runes = 28, Inflation = 29, Frail = 30, Ailing = 31,
    Weak = 32, Watered = 33, FlaskPoison = 34, Strain = 35, Unlucky = 36, LastLegs = 37, Sickly = 38, RollOpen = 39,
    Slump = 40, HardRevive = 41, Desperate = 42, Rally = 43, Soaked = 44, Dusk = 45, Winded = 46, NoCure = 47,
    Feud = 48, Training = 49, Hardened = 50,   // 罪人: 仇家上门, 罪人深造, 罪人强韧
    Berserk = 51, Armored = 52, Company = 53,    // 罪人: 罪人狂暴, 罪人坚甲, 罪人结伴
    RotSick = 54,                                // 病上加病 (带病上阵's rot half); Death and Lord are retired (0 tiers)
    Immune = 55,                                 // 百毒不侵
    Vaccine = 56,                                // 罪人打过疫苗
    FeudNight = 57,                              // 连夜追杀 (仇家上门's old 重)
};                                              // LowHp and Watered retired too (merged into LastLegs, NoCure)
static_assert(shenyuan::kMerged[0].from == Watered && shenyuan::kMerged[0].into == NoCure && shenyuan::kMerged[1].from == LowHp &&
              shenyuan::kMerged[1].into == LastLegs, "Watered and LowHp merge targets");
static_assert(shenyuan::kOptionCount == 58, "58 options still pack into 15 bytes (co-op proposal version 7)");
static_assert(shenyuan::kSplit[0].from == Feud && shenyuan::kSplit[0].into == FeudNight && shenyuan::kOptions[FeudNight].req == Feud,
              "FeudNight requires Feud");

struct Spec {
    bool on = false;
    Tiers tiers{};
    bool brave = false;   // 勇敢举动: tiers drawn at random, hidden until departure; 永夜 Lv2 rewards and 积分 ×1.35
    int bans = 0;         // 勇敢举动's bans that took something out of the draw (up to 6 since): 5 off the ×1.35 each
    // 逐级解锁: this player's shenyuan::RewardTop; past it a run earns no more (-1 = no cap). Each player's own
    // (RuntimeCurse stamps it), so it is not in ==, the packet or the receipt hash.
    int rewardTop = -1;
    // 手动强度: enemy strength levels past 深渊 20, 100 points each; counts only while the curses reach 深渊 20, never
    // in 勇敢举动. In ==, the packet (byte 218) and the receipt hash.
    int push = 0;
    int Push() const { return on && !brave ? shenyuan::PushOf(tiers, push) : 0; }
    bool operator==(const Spec& o) const { return on == o.on && (!on || (tiers == o.tiers && brave == o.brave && bans == o.bans && Push() == o.Push())); }
    int Total() const { return on ? shenyuan::Total(tiers) + shenyuan::kPushPoints * Push() : 0; }
    int RewardTotal() const { return rewardTop >= 0 ? std::min(Total(), rewardTop) : Total(); }   // the total the rewards follow
    int Points() const { return brave ? shenyuan::BravePoints(RewardTotal(), bans) : RewardTotal(); }   // what a clear earns
    int Level() const { return shenyuan::Level(Total()); }
    int Strength() const { return on ? shenyuan::RunStrength(tiers, Push()) : 0; }   // the level's own (to 20) + 手动强度
    int Eased() const { return on ? shenyuan::RunEased(tiers, Push()) : 0; }          // its levels past 深渊 50
    int Tier(int option) const { return on ? tiers[option] : 0; }
};

// Two bits per option, four options a byte.
inline constexpr int kPackedBytes = (2 * shenyuan::kOptionCount + 7) / 8;
using Packed = std::array<std::uint8_t, kPackedBytes>;
inline Packed Pack(const Tiers& t) {
    Packed b{};
    for (int i = 0; i < shenyuan::kOptionCount; ++i) b[i / 4] |= std::uint8_t((t[i] & 3) << (2 * (i % 4)));
    return b;
}
inline std::string PackHex(const Tiers& t) {
    static constexpr char d[] = "0123456789abcdef";
    std::string s;
    for (auto x : Pack(t)) { s += d[x >> 4]; s += d[x & 15]; }
    return s;
}
// false when a value is out of range or a prerequisite is off (a packet is never repaired).
inline bool Unpack(const std::uint8_t* b, Tiers& out) {
    Tiers t{};
    for (int i = 0; i < shenyuan::kOptionCount; ++i) {
        const int x = b[i / 4] >> (2 * (i % 4)) & 3;
        if (x > shenyuan::kOptions[i].tiers) return false;
        t[i] = std::uint8_t(x);
    }
    Tiers settled = t;
    shenyuan::DropLocked(settled);
    if (settled != t) return false;
    out = t;
    return true;
}

// The 永夜 layer whose player row carries the curse rows (其它恢复 boost 1, SpEffect 12540133).
inline constexpr std::size_t kCarrierOption = 14;
inline constexpr int kCarrierValue = -1;
inline constexpr int kCarrierSpEffect = 12540133;
// 永夜 switches the curses reuse, at the values the table names.
inline abyss::Layers DerivedLayers(const Tiers& t) {
    abyss::Layers l{};
    l[6] = std::int8_t(t[Red]);              // 红皮敌人数量 1..3
    l[7] = std::int8_t(t[Thunder] ? 1 : 0);  // 天雷
    l[17] = std::int8_t(t[Erosion] ? 1 : 0); // 侵蚀
    l[18] = std::int8_t(t[Chain] ? 1 : 0);   // 夜王连战
    l[15] = std::int8_t(2 * t[Runes]);       // 卢恩获取 -10 / -20 / -30%
    l[13] = std::int8_t(t[Ultimate] ? 3 : 0);// 绝招积累 -15%
    l[kCarrierOption] = std::int8_t(kCarrierValue);
    return l;
}
inline bool Matches(const abyss::Layers& layers, const Spec& s) { return s.on && layers == DerivedLayers(s.tiers); }

// ---- rewards. A 深渊 run has no 永夜 reward tier (no seeds, no orbs); a clear earns the total as
// points and the murk multiplier grows with it (深渊 7 ×2). The 永夜 reward multiplier r maps to
// murk 1 + (r - 1) / 2, so r = 1 + total / 350 gives murk 1 + total / 700 (shenyuan::MurkMult).
// 勇敢举动: 永夜's Lv2 reward tier (the opening
// golden seed, and Lv1's red-enemy orb drops with it) and 积分 ×1.2 (×1.35 since, shenyuan::kBravePercent).
inline constexpr int kBraveTier = abyss::kSeedTier;
inline int Tier(const abyss::Layers& layers, const Spec& s) { return s.on ? (s.brave ? kBraveTier : 0) : abyss::DifficultyLevel(layers); }
inline std::uint64_t WinPoints(const abyss::Layers& layers, const Spec& s) {
    return s.on ? std::uint64_t(s.Points()) : abyss::WinPoints(layers);
}
inline double RewardMultiplier(const abyss::Layers& layers, const Spec& s) {
    return s.on ? 1.0 + s.RewardTotal() / 350.0 : abyss::RewardMultiplier(layers);
}
inline int Score(const abyss::Layers& layers, const Spec& s) { return s.on ? s.Points() : abyss::DifficultyPoints(layers); }
}  // namespace abyss_curse
