// Generated from local NR XML; actual raw PARAM and SoulsFormats values verified. Do not hand-edit.
#pragma once
#include <array>
#include <cstddef>
namespace abyss {
enum ParamIndex { kSpEffect = 0, kChaosCorrect = 1, kParamCount = 2 };
inline constexpr const char* kParamType[] = {"SP_EFFECT_PARAM_ST", "CHAOS_MATCHING_CORRECT_PARAM_ST"};
inline constexpr size_t kParamRowSize[] = {1024, 20};
struct FloatField { const char* name; size_t offset; };
inline constexpr FloatField kHealthField = {"maxHpRate", 16};
inline constexpr FloatField kAttackFields[] = {{"physicsAttackPowerRate", 72}, {"magicAttackPowerRate", 76}, {"fireAttackPowerRate", 80}, {"thunderAttackPowerRate", 84}, {"darkAttackPowerRate", 480}};
inline constexpr FloatField kToughnessField = {"toughnessDamageCutRate", 436};
inline constexpr FloatField kSaReceiveField = {"saReceiveDamageRate", 604};
inline constexpr FloatField kResistanceFields[] = {{"registPoizonChangeRate", 264}, {"registDiseaseChangeRate", 268}, {"registBloodChangeRate", 272}, {"registCurseChangeRate", 276}, {"registFreezeChangeRate", 692}, {"registSleepChangeRate", 832}, {"registMadnessChangeRate", 836}};
inline constexpr size_t kCorrectFieldOffsets[] = {0, 4, 8, 12, 16};
} // namespace abyss
