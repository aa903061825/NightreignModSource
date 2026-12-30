// 结算 what Abyss (EldenNR-Abyss.dll) reads from WardrobePanel.dll and NightreignDamageMeter.dll.
// Plain C layout, looked up with GetModuleHandleW + GetProcAddress; a missing export = that part is skipped.
// Both producers fill only what they know; the caller zeroes the struct and sets `size` first.
#pragma once
#include <cstdint>

namespace settle_abi {

// ---- WardrobePanel.dll: the settle camera shot (Ctrl+8 or flag 7513)
// phase: 0 idle (no shot, or the last one ended), 1 waiting out DelayMs, 2 black + turn + the shot, 3 the closing slide back.
// elapsedMs counts from the end of the delay (the black's start); -1 in phase 0/1.
// endReason: valid in phase 0 once a session has run: 0 complete, 1 moved, 2 cancelled otherwise (wardrobe opened, death, ...).
struct ShotV1 {
    uint32_t size;
    uint32_t session;      // +1 per begin; 0 = none yet this process
    int32_t phase;
    int32_t elapsedMs;
    int32_t durationMs;    // DurationMs as used for this session (black and the closing slide included)
    int32_t source;        // 1 Ctrl+8, 2 flag 7513
    int32_t gestureId;
    int32_t endReason;
};
using ShotFn = bool(__cdecl*)(ShotV1*);   // false: not ready / size mismatch
inline constexpr const char* kShotName = "WardrobePanelSettleShotV1";

// ---- NightreignDamageMeter.dll: this run's per-player numbers, at the moment of the call
// hero: 0 追踪者 1 守护者 2 铁之眼 3 女爵 4 无赖 5 复仇者 6 隐士 7 执行者 8 学者 9 送葬者, -1 unknown.
// Unknown numbers are -1 (poise, aggroMs, rescues, downs); damage / taken / kills / procs are 0 when nothing was counted.
struct MateV1 {
    char name[64];         // UTF-8, NUL-terminated
    int32_t hero;
    uint8_t local;         // this machine's player
    uint8_t left;          // left / disconnected during the run
    uint8_t pad[2];
    double damage, taken, poise, aggroMs;
    int32_t kills, procs, rescues, downs;
    char titles[3][48];    // UTF-8 honors if the meter has them for this run, "" = none
    uint64_t steamId;      // matches LineupMateV1.steamId; 0 unknown
};
struct RunV1 {
    uint32_t size;
    uint32_t count;        // mates used, <= 4; 0 = no run data
    uint32_t seq;          // changes when a new run starts
    uint32_t pad;
    MateV1 mates[4];       // local player first
};
using RunFn = bool(__cdecl*)(RunV1*);
inline constexpr const char* kRunName = "DamageMeterSettleRunV1";

// the meter's own result table: op 0 query, 1 show, 2 hide, 3 toggle; returns 1 when it is shown afterwards, 0 hidden, -1 unavailable
using TableFn = int(__cdecl*)(int op);
inline constexpr const char* kTableName = "DamageMeterTableV1";

// on = 1: Abyss shows the settle pages, so the table no longer pops up by itself at the result; 0 restores that
using OwnerFn = void(__cdecl*)(int on);
inline constexpr const char* kOwnerName = "DamageMeterSettleOwnerV1";

// the group shot. NightreignDamageMeter.dll decides who stands where.
// At 7513 the host's meter picks the MVP (the launcher's weights; Abyss relic_settle.inc RateRun
// is the same) and sends the lineup to the room; everyone uses the host's. A machine that hears nothing in time makes its
// own (state 2). Solo: count 1, the local player at slot 0, state 2.
// slot: 0 the middle (the MVP, or with no MVP the best), 1 its left, 2 its right, 3 behind; -1 not in the shot (left / dead).
struct LineupMateV1 {
    uint64_t steamId;      // 0 unknown
    uint64_t chrHandle;    // the character's FieldIns handle as the game keeps it, 0 unknown
    int32_t slot;
    uint8_t local;
    uint8_t mvp;           // 1 only when there is an MVP (two hit something, two stayed, the first strictly ahead)
    uint8_t pad[2];
};
struct LineupV1 {
    uint32_t size;
    uint32_t serial;       // +1 per lineup this process (a new 7513, or the host's test trigger); 0 = none yet
    int32_t state;         // 0 none, 1 the host's, 2 made here (solo, or the host's did not come)
    int32_t trigger;       // 1 the host's Ctrl+8 test, 2 flag 7513
    uint32_t ageMs;        // since this lineup was made / received here
    uint32_t count;        // <= 4
    LineupMateV1 mates[4];
};
using LineupFn = bool(__cdecl*)(LineupV1*);
inline constexpr const char* kLineupName = "DamageMeterSettleLineupV1";

// the host's Ctrl+8 in a room: a test lineup for everyone (trigger 1), so the group shot can be tried without a Nightlord.
// Returns the new serial, 0 when not the host / not in a room / the meter is not ready.
using TestFn = uint32_t(__cdecl*)();
inline constexpr const char* kTestName = "DamageMeterSettleTestV1";

// EldenNR-Abyss.dll, the player's 遗物 设置 结算: 0 完整 (the shot and every page), 1 只看遗物, 2 关.
// Anything but 0: no settle shot on this machine (7513 or Ctrl+8; a group shot goes on without this player moving).
// A missing export = 0.
using SettleModeFn = int(__cdecl*)();
inline constexpr const char* kSettleModeName = "EldenNR_SettleModeV1";
inline constexpr const wchar_t* kAbyssModule = L"EldenNR-Abyss.dll";

// NightreignDamageMeter.dll, kudos for the current run (including the result page).
// Send once per teammate. True = accepted locally and queued for broadcast, no acknowledgement required.
// False for a duplicate, self, a non-member, or no active expedition/result. No Steam calls on the UI thread.
using SendKudosFn = bool(__cdecl*)(uint64_t to);
inline constexpr const char* kSendKudosName = "DamageMeterSendKudosV1";

struct KudoV1 { uint64_t from, to; }; // Steam IDs, one entry per directed pair
struct KudosV1 {
    uint32_t size;
    uint32_t count;        // pairs used, in local acceptance order, including our own
    uint32_t seq;          // same as RunV1.seq. Reset on a new run, restored when resuming.
    uint32_t pad;
    KudoV1 pairs[16 * 15]; // full DM roster, independent of the four visible cards
};
// Read the whole list every frame. Match seq to the displayed run. Null or wrong size = false, no write.
using KudosFn = bool(__cdecl*)(KudosV1*);
inline constexpr const char* kKudosName = "DamageMeterSettleKudosV1";

// ---- r6
// NightreignDamageMeter.dll. Abyss says once per run who 战绩 crowned (0 = nobody), seq = RunV1.seq; it goes into the run's
// record (players[].mvp) and the launcher shows that one instead of rating the final numbers again.
// False: not the run the meter has published.
using ShownFn = bool(__cdecl*)(uint32_t seq, uint64_t mvp);
inline constexpr const char* kShownName = "DamageMeterSettleShownV1";

}  // namespace settle_abi
