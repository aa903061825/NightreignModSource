// 训练场: Core's side (NightreignRoguelikeCore TrainingGround.h). The page asks with EldenNR_TrainingRequestV1 (1 =
// queued; Core does it on the game update) and reads EldenNR_TrainingPollV1: inside the training ground, the enemies it summoned
// that are still up, the 潜在能力 it put on (SpEffect, count) and the last request's result (serial, result).
#pragma once
#include <cstdint>
namespace training_api {
enum Kind : uint32_t { KWeapon = 1, KTalisman, KAbilityAdd, KAbilityRemove, KAbilityClear, KEnemySpawn, KEnemyClear };
enum Result : uint32_t { RNone = 0, ROk = 1, RFailed = 2, ROutside = 3, RInvalid = 4 };
struct Request { uint32_t size, kind, serial, id, affinity, affix[3], chr, npc, think, count, level, drop[8], art; };
constexpr uint32_t kHeldMax = 128;
struct View { uint32_t size, inside, onField, serial, result, heldN; uint32_t held[kHeldMax][2]; };
static_assert(sizeof(Request) == 4 * 22 && sizeof(View) == 4 * 6 + kHeldMax * 8);
using RequestFn = uint32_t(__cdecl*)(const Request*);
using PollFn = uint32_t(__cdecl*)(View*);
}  // namespace training_api
