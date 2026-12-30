#pragma once
#include <cstdint>

// 记录: what this expedition gave the local player and what it took (Core RunRecord.inc). Polled only while
// the panel is up; Core copies only when its list moved since `known` (the token it returned last).
namespace abyss_record_abi {
inline constexpr const char* PollName = "EldenNR_RunRecordPollV1";
inline constexpr std::uint32_t kRows = 384, kNames = 256, kNameBytes = 96;
enum Kind : std::uint8_t { KindPower = 0, KindGear = 1, KindItem = 2 };
// KindPower: category 4 = EquipParamGoods, 0xE = record-only PermanentBuffParam id (map favor).
// The latter is never passed to inventory APIs. Type 11 carries the same packed id, without text.
inline constexpr std::uint32_t kFavorCategory = 0xEu;
// where a power came from (0 = gear, items, or a Core that does not say). 天赋树 and relic nodes hang some cards' own effects.
enum From : std::uint16_t { FromNone = 0, FromPick = 1, FromCard = 2, FromTree = 3, FromRelic = 4, FromOther = 5 };
// Layout shared with Core run_record::Row / View (size checked by Core).
struct Row {
    std::uint32_t item;            // packed item id (category << 28 | id)
    std::uint16_t count, sec;      // how many; the run's clock (s)
    std::uint8_t kind, tier, lost, day;   // Kind; rarity 0..3 (0xFF none); 1 = taken; 0..2
    std::uint16_t name, from;      // index into View::name (0xFFFF none); From
};
static_assert(sizeof(Row) == 16);
struct View {
    std::uint32_t size = sizeof(View);
    std::uint32_t version = 0;     // bumps with every change
    std::uint32_t serial = 0;      // bumps with every new expedition
    std::uint32_t rows = 0, names = 0;
    Row row[kRows];                // oldest first
    char name[kNames][kNameBytes]; // UTF-8
};
static_assert(sizeof(View) == 20 + kRows * 16 + kNames * kNameBytes);
// returns the list's token (never 0; out filled when it differs from `known`); 0 = size mismatch
using Poll = std::uint32_t(__cdecl*)(View* out, std::uint32_t known);
// v2: a teammate's list (Core hears it on its relic channel); as Poll, 1 = none from that teammate
inline constexpr const char* PeerPollName = "EldenNR_RunRecordPeerPollV1";
using PeerPoll = std::uint32_t(__cdecl*)(std::uint64_t steam, View* out, std::uint32_t known);
inline constexpr const char* LotteryDirectName = "EldenNR_LotteryDirectV1";   // 一掷千金 worn: 1
using LotteryDirect = std::uint32_t(__cdecl*)();
} // namespace abyss_record_abi
