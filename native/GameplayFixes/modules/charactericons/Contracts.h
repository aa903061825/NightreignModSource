#pragma once
#include <array>
#include <cstdint>

namespace icons {
inline constexpr char ExeSha256[] = "9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a";
inline constexpr uintptr_t SkillCall = 0x9a45c7;
inline constexpr uintptr_t UltimateCall = 0x9a45dd;
inline constexpr uintptr_t GaugeUpdate = 0x99a020;
inline constexpr uintptr_t WorldManager = 0x3c0f0a8;
inline constexpr std::array<uint8_t, 5> SkillBytes{0xe8, 0x54, 0x5a, 0xff, 0xff};
inline constexpr std::array<uint8_t, 5> UltimateBytes{0xe8, 0x3e, 0x5a, 0xff, 0xff};
inline constexpr std::array<uint8_t, 32> GaugePrefix{
    0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x81,
    0xec,0x80,0x00,0x00,0x00,0x0f,0x29,0x70,0xc8,0x49,0x8b,0xf0,0x0f,0x28,0xf1,0x48};
inline constexpr int BeastEffect = 8680000;
inline constexpr int ReadyEffect = 9791605;
// GaugeState flag bytes read by 0x99a020: 5 Charge, 6 ChargeFinishAnim,
// 7 ResonanceCharge, 8 Enhanced (element names at 0x142c574b8..e8).
inline constexpr size_t EnhancedFlag = 8;
// The talent tree's 执行者 picks, one per slot: 技艺「强化防御」 and 绝招「水鸟回旋」 are hers.
inline constexpr int MaleniaSkillEffect = 1262500;
inline constexpr int MaleniaUltimateEffect = 1262501;
inline constexpr uint8_t ItemIcon = 0;
inline constexpr uint8_t MenuIcon = 3;
inline constexpr int ExecutorSkill = 41157;
inline constexpr int CrucibleBeast = 41207;
inline constexpr int Waterfowl = 8528;
inline constexpr int ScarletAeonia = 41850;
// Private atlas SB_MenuIcon_Malenia_20261025 in 01_common_h/l (Malenia form only).
inline constexpr int MaleniaSkill = 47916;
inline constexpr int MaleniaUltimate = 47917;
// NightCurse (夜咒) Undertaker 转职 forms: local-only node markers granted by the talent tree; the skill slot shows
// the form's trance art (01_common_h/l). Only one module may patch 0x9A45C7.
inline constexpr int UndertakerSkill = 41159;
inline constexpr int GlassFormEffect = 1260005;
inline constexpr int CrimsonFormEffect = 1260006;
inline constexpr int GlassSkill = 41161;
inline constexpr int CrimsonSkill = 41160;
// Recluse tree 魔女幻步 (1262923) ready: local-only marker held by c0000.hks (EldenNRRecluseTreeTick) while the node
// is on and its 12 s cooldown is over; the skill slot shows the native Enhanced loop (byte 8), image unchanged.
inline constexpr int RecluseReadyEffect = 1263690;
//  Wylder tree 狼袭 (1267000) ready: local-only, put on by c0000.hks after an ultimate, off when the skill is used. Same loop.
inline constexpr int WylderWolfReadyEffect = 1267002;
}
