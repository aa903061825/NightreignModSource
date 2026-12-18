// EldenNR Abyss. The only option/rate/limit table; append-only protocol order.
#pragma once
#include "abyss_reward_scaling.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace abyss {
#if defined(ABYSS_RED_REWARD_TESTS)
inline constexpr bool kRedRewardTests = true;
inline constexpr double kRedMutationTestFactor = 20.0;
inline constexpr const char* kMutationSummary = "测试版：红皮敌人先多 20 倍，每层再多一倍";
inline constexpr const char* kRedBallSummary = "红皮敌人必定掉落潜在能力球（每人一个）";
#else
inline constexpr bool kRedRewardTests = false;
inline constexpr double kRedMutationTestFactor = 1.0;
inline constexpr const char* kMutationSummary = "红皮敌人变多，每层多一倍";
inline constexpr const char* kRedBallSummary = "红皮敌人小概率掉落潜在能力球";
#endif
enum class Period { FirstDay, LaterDays, AllDays };
// Two-way player sliders (18 options).
enum class Category { Enemy, Player };
enum class Effect {
    Health, Attack, Toughness, Resistance,
    Mutation, SkyThunder,
    PlayerAttack, PlayerHealth, PlayerDamageTaken, Stamina, Flask, Ultimate, Heal, Rune, StatusResist, Erosion,
    NightlordChain
};
// A layer value v runs from -boostCap to cap.
//   v > 0 (slider to the right): weakening; factor 1 + perLayer * v; difficulty +difficultyWeight per layer.
//   v < 0 (slider to the left):  boosting;  factor 1 + boostPerLayer * |v|; difficulty -boostDifficultyWeight per layer.
// Victory-point reward is additive across options:
//   weakening adds reward * (v / cap)^kRewardCurve;
//   boosting subtracts boostCost per layer; the total never drops below kRewardFloor.
// The native Murk credit adapter uses the same conversion as MurkMultiplier below.
struct Option {
    const char* name;
    Period period;
    Effect effect;
    double perLayer;
    double reward;              // added to the multiplier at full weakening
    int difficultyWeight;
    uint8_t cap;
    Category category;
    const char* summary;        // weakening side, shown by the UI
    uint8_t boostCap;           // 0 = one-way option
    double boostPerLayer;
    double boostCost;           // removed from the multiplier per boosting layer
    const char* boostSummary;   // boosting side, nullptr when boostCap == 0
    int boostDifficultyWeight = 1; // difficulty removed per boosting layer
};
inline constexpr double kRewardCurve = 1.0;
inline constexpr double kRewardFloor = 0.25;
inline constexpr Option kOptions[] = {
    // Keep the existing reward per unit of added enemy stats, independently of cap and difficulty points.
    {"第一日·血量", Period::FirstDay, Effect::Health, .03, 6.10 * 3.0 / 6.30 * 1.5, 2, 100, Category::Enemy, "第一日和第一夜，敌人血量前50层每层 +3%，之后每层 +6%", 0, 0, 0, nullptr},
    {"第一日·攻击", Period::FirstDay, Effect::Attack, .02, 5.49 * 2.0 / 5.04 * 1.5, 1, 100, Category::Enemy, "第一日和第一夜，敌人攻击力前50层每层 +2%，之后每层 +4%", 0, 0, 0, nullptr},
    {"第二日·血量", Period::LaterDays, Effect::Health, .05, 4.88 * 5.0 / 9.45 * 1.5, 2, 100, Category::Enemy, "从第二日起，敌人血量前50层每层 +5%，之后每层 +10%", 0, 0, 0, nullptr},
    {"第二日·攻击", Period::LaterDays, Effect::Attack, .03, 3.97 * 3.0 / 6.30 * 1.5, 1, 100, Category::Enemy, "从第二日起，敌人攻击力前50层每层 +3%，之后每层 +6%", 0, 0, 0, nullptr},
    {"坚韧", Period::AllDays, Effect::Toughness, .10, .36, 1, 5, Category::Enemy, "敌人更难被打出硬直", 0, 0, 0, nullptr},
    {"异常抗性", Period::AllDays, Effect::Resistance, .10, .24, 1, 5, Category::Enemy, "敌人更难陷入异常状态", 0, 0, 0, nullptr},
    {"红皮敌人数量", Period::AllDays, Effect::Mutation, 1.0, .77, 3, 3, Category::Enemy, kMutationSummary, 0, 0, 0, nullptr},
    {"天雷", Period::AllDays, Effect::SkyThunder, 1, .95, 10, 1, Category::Enemy, "战斗时身边不断落下红雷，敌人和自己都会被劈中", 0, 0, 0, nullptr},
    {"攻击", Period::AllDays, Effect::PlayerAttack, -.05, 1.20, 3, 10, Category::Player, "攻击力每层 -5%", 10, .05, 0.060, "攻击力每层 +5%", 2},
    {"血量上限", Period::AllDays, Effect::PlayerHealth, -.05, 1.20, 3, 10, Category::Player, "血量上限每层 -5%", 10, .05, 0.060, "血量上限每层 +5%", 2},
    {"受到伤害", Period::AllDays, Effect::PlayerDamageTaken, .05, 0.60, 2, 10, Category::Player, "受到伤害每层 +5%", 10, -.03, 0.075, "受到伤害每层 -3%", 2},
    {"精力消耗", Period::AllDays, Effect::Stamina, .05, 0.60, 2, 10, Category::Player, "精力消耗每层 +5%", 10, -.03, 0.060, "精力消耗每层 -3%", 1},
    {"圣杯瓶恢复", Period::AllDays, Effect::Flask, -.05, 0.60, 2, 10, Category::Player, "圣杯瓶恢复量每层 -5%", 10, .05, 0.040, "圣杯瓶恢复量每层 +5%", 1},
    {"绝招积累", Period::AllDays, Effect::Ultimate, -.05, 0.60, 2, 10, Category::Player, "绝招量表积累每层 -5%", 10, .05, 0.040, "绝招量表积累每层 +5%", 1},
    {"其它恢复", Period::AllDays, Effect::Heal, -.05, 0.30, 1, 10, Category::Player, "圣杯瓶以外的血量恢复每层 -5%", 10, .05, 0.020, "圣杯瓶以外的血量恢复每层 +5%", 1},
    {"卢恩获取", Period::AllDays, Effect::Rune, -.05, 1.60, 4, 10, Category::Player, "卢恩获取每层 -5%", 10, .05, 0.120, "卢恩获取每层 +5%", 4},
    {"异常抗性", Period::AllDays, Effect::StatusResist, -30, 0.75, 2, 10, Category::Player, "所有异常抗性每层 -30", 10, 30, 0.050, "所有异常抗性每层 +30", 1},
    {"侵蚀", Period::AllDays, Effect::Erosion, 1, .87, 10, 1, Category::Player, "不在战斗时血量会慢慢流失，但不会因此死亡", 0, 0, 0, nullptr},
    // Event-only switch: the boss maps' events read the host's L bit (see kSwitchBits) when the first nightlord falls.
    {"夜王连战", Period::AllDays, Effect::NightlordChain, 1, 1.20, 15, 1, Category::Enemy, "打倒夜王后，还会有另一位夜王登场", 0, 0, 0, nullptr},
};
inline constexpr size_t kOptionCount = std::size(kOptions);
using Layers = std::array<int8_t, kOptionCount>;
inline constexpr int kProtocolBitsPerOption = 6;
// The first 18 options own a six-bit field each; the token and heartbeat fill the rest of the 157 bits.
// Later options are one-way switches stored in a spare high bit of an earlier field whose values never
// reach that bit and which no event consumer reads (the phase-2 consumers read options 7..17 only).
inline constexpr size_t kFieldOptionCount = 18;
struct SwitchBit { size_t option; int bit; };
inline constexpr SwitchBit kSwitchBits[] = {
    {18, 1 + 6 * kProtocolBitsPerOption + 5},   // 夜王连战: top bit of 红皮敌人数量 (stored 0..3); L 7194, N 7855
};
// Seventh bits for the four enemy stat sliders reuse unused high bits of
// Toughness/Resistance. Player/event fields, chain, token and heartbeat do not move.
inline constexpr SwitchBit kLayerHighBits[] = {{0, 29}, {1, 30}, {2, 35}, {3, 36}};
constexpr int LayerHighBit(size_t option) {
    for (const auto& b : kLayerHighBits) if (b.option == option) return b.bit;
    return -1;
}
constexpr int StoredCapacity(size_t option) { return LayerHighBit(option) >= 0 ? 127 : 63; }
inline constexpr int kProtocolPayloadBits = 1 + int(kFieldOptionCount) * kProtocolBitsPerOption;
// Permanent reservation is 37 initial bits + 120 future bits. Appending an option
// consumes the tail; it must not move the version flag or grow both allocations.
inline constexpr int kProtocolReservedBits = 157;
inline constexpr int kProtocolSpareBits = kProtocolReservedBits - kProtocolPayloadBits;
inline constexpr int kProtocolVersion = 1;
using LayerPacket = std::array<uint8_t, kProtocolReservedBits>;
static_assert(kProtocolPayloadBits <= kProtocolReservedBits, "Reserve a new extension before exhausting the append-only tail");
constexpr bool ValidTuning() {
    for (size_t i = 0; i < kOptionCount; ++i) {
        const auto& o = kOptions[i];
        const bool phase1 = o.effect == Effect::Health || o.effect == Effect::Attack || o.effect == Effect::Toughness || o.effect == Effect::Resistance;
        if (o.cap < 1 || int(o.cap) + o.boostCap > StoredCapacity(i) || o.cap > 127 || o.difficultyWeight < 0 || !o.summary || (phase1 && o.perLayer < 0)) return false;
        if (o.reward < 0 || o.boostCost < 0 || o.boostDifficultyWeight < 0) return false;
        if (o.boostCap && (!o.boostSummary || o.category != Category::Player)) return false;
    }
    return true;
}
static_assert(ValidTuning());
constexpr bool IsSwitchBit(int bit) {
    for (const auto& s : kSwitchBits) if (s.bit == bit) return true;
    return false;
}
constexpr bool ValidSwitchBits() {
    if (kFieldOptionCount + std::size(kSwitchBits) != kOptionCount) return false;
    for (size_t k = 0; k < std::size(kSwitchBits); ++k) {
        const auto& s = kSwitchBits[k];
        if (s.option != kFieldOptionCount + k || kOptions[s.option].cap != 1 || kOptions[s.option].boostCap != 0) return false;
        if (s.bit < 1 || s.bit >= kProtocolPayloadBits) return false;
        const size_t field = size_t(s.bit - 1) / kProtocolBitsPerOption;
        const int within = (s.bit - 1) % kProtocolBitsPerOption;
        if (field >= 7 || int(kOptions[field].cap) + kOptions[field].boostCap >= (1 << within)) return false;
    }
    return true;
}
static_assert(ValidSwitchBits(), "a switch bit must sit above every value its host field can store");
constexpr bool IsBorrowedBit(int bit) {
    if (IsSwitchBit(bit)) return true;
    for (const auto& b : kLayerHighBits) if (b.bit == bit) return true;
    return false;
}
constexpr bool ValidLayerHighBits() {
    for (size_t i = 0; i < std::size(kLayerHighBits); ++i) {
        const auto& b = kLayerHighBits[i];
        if (b.option >= 4 || b.bit < 1 || b.bit >= kProtocolPayloadBits || IsSwitchBit(b.bit)) return false;
        const int field = (b.bit - 1) / kProtocolBitsPerOption;
        const int within = (b.bit - 1) % kProtocolBitsPerOption;
        if (field < 4 || field > 5 || int(kOptions[field].cap) + kOptions[field].boostCap >= (1 << within)) return false;
        for (size_t j = 0; j < i; ++j)
            if (b.bit == kLayerHighBits[j].bit || b.option == kLayerHighBits[j].option) return false;
    }
    return true;
}
static_assert(ValidLayerHighBits(), "enemy high bits overlap an existing field or switch");
inline int MinLayer(size_t i) { return -int(kOptions[i].boostCap); }
inline int MaxLayer(size_t i) { return int(kOptions[i].cap); }
// Clamp an integer before narrowing it to the protocol's int8_t layer type.
// Saved preferences and locally cached packets use this at ingestion.
inline int ClampLayer(size_t i, int value) { return std::clamp(value, MinLayer(i), MaxLayer(i)); }
inline Layers ClampLayers(const Layers& source) {
    Layers result{};
    for (size_t i = 0; i < kOptionCount; ++i) result[i] = int8_t(ClampLayer(i, source[i]));
    return result;
}
inline bool ValidLayers(const Layers& layers) {
    for (size_t i = 0; i < layers.size(); ++i) if (layers[i] < MinLayer(i) || layers[i] > MaxLayer(i)) return false;
    return true;
}
inline bool Applies(Period p, bool later) {
    return p == Period::AllDays || (later ? p == Period::LaterDays : p == Period::FirstDay);
}
// The first 50 enemy HP/attack layers use the base step; each subsequent layer counts twice.
inline constexpr int kEnemyStatStepThreshold = 50;
inline constexpr bool TieredEnemyStat(size_t i) {
    return kOptions[i].category == Category::Enemy &&
        (kOptions[i].effect == Effect::Health || kOptions[i].effect == Effect::Attack);
}
inline constexpr int StatLayerUnits(size_t i, int layers) {
    return TieredEnemyStat(i) && layers > kEnemyStatStepThreshold
        ? kEnemyStatStepThreshold + 2 * (layers - kEnemyStatStepThreshold) : layers;
}
// Factor contributed by one option at its current value (1 when 0).
inline double OptionFactor(size_t i, int v) {
    const auto& o = kOptions[i];
    return v >= 0 ? 1.0 + o.perLayer * StatLayerUnits(i, v) : 1.0 + o.boostPerLayer * -v;
}
inline double EffectFactor(Effect effect, bool later, const Layers& layers) {
    double value = 1.0;
    for (size_t i = 0; i < kOptionCount; ++i)
        if (kOptions[i].effect == effect && Applies(kOptions[i].period, later))
            value *= OptionFactor(i, layers[i]);
    return value;
}
// One option's share of the reward multiplier at value v (0 when v == 0, negative when boosting).
inline double OptionReward(size_t i, int v) {
    const auto& o = kOptions[i];
    if (v > 0) return o.reward * std::pow(double(StatLayerUnits(i, v)) / StatLayerUnits(i, o.cap), kRewardCurve);
    return v < 0 ? -o.boostCost * -v : 0.0;
}
// Change in the multiplier from moving option i one step right (v -> v + 1); 0 at the cap.
inline double RewardStep(size_t i, int v) {
    return v < MaxLayer(i) ? OptionReward(i, v + 1) - OptionReward(i, v) : 0.0;
}
// Used for victory points; murk has a separate display-only multiplier.
inline double RewardMultiplier(const Layers& layers) {
    double result = 1.0;
    for (size_t i = 0; i < kOptionCount; ++i) result += OptionReward(i, layers[i]);
    return std::max(result, kRewardFloor);
}
inline double MurkMultiplier(const Layers& layers) {
    return MurkMultiplierFromReward(RewardMultiplier(layers));
}
inline int DifficultyPoints(const Layers& layers) {
    int result = 0;
    for (size_t i = 0; i < kOptionCount; ++i)
        result += layers[i] > 0 ? layers[i] * kOptions[i].difficultyWeight : layers[i] * kOptions[i].boostDifficultyWeight;
    return std::max(result, 0);
}
inline constexpr int kDifficultyThresholds[] = {10, 25, 50, 80, 120};
// Difficulty level that unlocks each kDifficultyRewards line (Core mirrors the red/scarab gates in
// AbyssRewardPolicy.generated.h).
// 遗物大改: Lv5's level-up orb is gone (levels run to 30 now); the tier never comes up.
inline constexpr int kRedOrbTier = 1, kSeedTier = 2, kSeedScarabTier = 3, kDayEndOrbTier = 4, kLevelUpOrbTier = 99;
inline constexpr const char* kDifficultyRewards[] = {
    kRedBallSummary, "出击时，携带“黄金种子”", "“黄金种子”现在会额外给予护符皮袋与护符",
    "每天结束时，获得潜在能力球"
};
inline int DifficultyLevel(int points) {
    if (points >= 120) return 5 + (points - 120) / 50;
    int level = 0;
    for (int threshold : kDifficultyThresholds) if (points >= threshold) ++level;
    return level;
}
inline int NextDifficultyThreshold(int points) {
    for (int threshold : kDifficultyThresholds) if (points < threshold) return threshold;
    return 120 + ((points - 120) / 50 + 1) * 50;
}
inline int DifficultyLevel(const Layers& layers) { return DifficultyLevel(DifficultyPoints(layers)); }
inline uint64_t WinPoints(const Layers& layers) {
    const long double amount = std::round(100.0L * static_cast<long double>(RewardMultiplier(layers)));
    return amount >= static_cast<long double>(std::numeric_limits<uint64_t>::max())
        ? std::numeric_limits<uint64_t>::max() : static_cast<uint64_t>(amount);
}
inline uint64_t AddPoints(uint64_t before, uint64_t earned, bool* overflow = nullptr) {
    const bool over = earned > std::numeric_limits<uint64_t>::max() - before;
    if (overflow) *overflow = over;
    return over ? std::numeric_limits<uint64_t>::max() : before + earned;
}
// Stable append-only wire format: bit 0 mode, then six bits per row in table order holding v + boostCap.
// One-way options (boostCap 0) keep their phase-1 encoding; options past kFieldOptionCount are kSwitchBits.
inline LayerPacket EncodeLayers(bool mode, const Layers& layers) {
    if (!ValidLayers(layers)) throw std::invalid_argument("invalid Abyss layer count");
    LayerPacket packet{};
    packet[0] = mode ? 1 : 0;
    for (size_t i = 0; i < kFieldOptionCount; ++i) {
        const unsigned stored = unsigned(layers[i] - MinLayer(i));
        for (int bit = 0; bit < kProtocolBitsPerOption; ++bit)
            packet[1 + i * kProtocolBitsPerOption + bit] = uint8_t((stored >> bit) & 1);
    }
    for (const auto& s : kSwitchBits) packet[s.bit] = uint8_t(layers[s.option] != 0);
    for (const auto& b : kLayerHighBits) packet[b.bit] = uint8_t((unsigned(layers[b.option] - MinLayer(b.option)) >> 6) & 1);
    return packet;
}
inline bool DecodeLayers(const LayerPacket& packet, bool& mode, Layers& layers) {
    Layers decoded{};
    for (int bit = 0; bit < kProtocolPayloadBits; ++bit) if (packet[bit] > 1) return false;
    for (size_t i = 0; i < kFieldOptionCount; ++i) {
        unsigned stored = 0;
        for (int bit = 0; bit < kProtocolBitsPerOption; ++bit) {
            const int at = 1 + int(i) * kProtocolBitsPerOption + bit;
            if (!IsBorrowedBit(at)) stored |= unsigned(packet[at]) << bit;
        }
        const int high = LayerHighBit(i);
        if (high >= 0) stored |= unsigned(packet[high]) << 6;
        const int v = int(stored) + MinLayer(i);
        if (v > MaxLayer(i)) return false;
        decoded[i] = int8_t(v);
    }
    for (const auto& s : kSwitchBits) decoded[s.option] = int8_t(packet[s.bit]);
    mode = packet[0] != 0;
    layers = decoded;
    return true;
}
inline const char* PeriodLabel(Period p) {
    return p == Period::FirstDay ? "第一日和第一夜" : p == Period::LaterDays ? "第二日到最终夜" : "全程";
}
} // namespace abyss
