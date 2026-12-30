#pragma once
// 遗物大改: Core <-> Abyss. Core owns the relics (one file per save lane), Abyss draws them.
// Abyss polls the header every frame the page is open (cheap); when seq changes it polls again with room for the relics
// (Rec[count]) and the 抽取 record after them (Rec[histN], newest first).
// Requests run synchronously in Core and return a status (0 ok, < 0 refused).
#include <cstdint>
namespace relic_api {
inline constexpr const char* PollName = "EldenNR_RelicPollV1";
inline constexpr const char* RequestName = "EldenNR_RelicRequestV1";
inline constexpr int kHeroes = 10, kVessels = 5, kSlots = 7, kCoreSlot = 6;
enum Flag : std::uint8_t { FlagFav = 1, FlagNew = 2, FlagBad = 4, FlagMade = 8 };   // Bad: fails Legal() (非常规); Made: without Core's mark (自制)
//why a 非常规 one fails Legal, in Rec.pad (0 from a Core before this). A Core-made one failing it
// was legal when it was made: the rules changed since (旧版本), whatever the reason.
enum Why : std::uint8_t { WhyOk = 0, WhyData = 1, WhyCustom = 2, WhyMissing = 3, WhySlot = 4, WhyGrade = 5, WhySame = 6, WhyAttack = 7, WhyColour = 8, WhyTune = 9 };
struct Rec {
    std::uint32_t uid, got;
    std::uint8_t core, colour, grade, flags;   // core: 1 = 核心遗物 (grade = its 调律 count)
    std::int16_t line[3];                      // 特色 + two numbers (catalog index, -1 none, <= -2 自制 line -2 - i); 核心遗物: -1
    std::uint8_t var[3], engine;
    std::int16_t tune[3], step[3];             // 核心遗物: 调律 index (-1 none) and its value step
    std::uint16_t pad;                         // Why (非常规 ones)
};
static_assert(sizeof(Rec) == 36);
struct Head {
    std::uint32_t size, version, seq, count;
    std::int32_t murk;                         // 暗痕 held (-1: unreadable)
    std::uint8_t unlocked, misses, hero, inRun;
    std::uint8_t active[kHeroes];              // active vessel per hero
    std::uint8_t loaded, legal;                // legal: bits 0-1 this player's switches (0 非常规遗物失效, 1 自制遗物失效), bits 2-3 the room's,
                                               // LegalFollow / LegalHold (older Cores leave them 0)
    std::uint32_t equip[kHeroes][kVessels][kSlots];   // uids (0 empty)
    std::uint32_t drawSeq, drawN, draw[10];    // the last 抽取
    std::uint32_t settleSeq, settleN, settle[32];     // the last settlement's relics
    std::int32_t price;                        // P (one 抽取)
    std::uint32_t histN;                       // 抽取记录 copies after the relics
    std::int32_t oldMurk;                      // 旧遗物 sold once on this save: the 暗痕 it gave
    std::uint32_t oldSold, oldNotice;          // how many; 1 = its notice not shown yet
    std::int32_t sigils;                       // 为王之证 held (-1: unreadable)
    std::uint8_t shopOn, shopFree, shopPaid, shopPad;   // 刷新商品 (in a run): usable; free ones left today; the paid one left
    std::uint32_t shopSeq;                     // moves with each refresh
    std::uint8_t guard, guardRoom, guardFlags, guardPad;   //  防误卖: this player's byte, the room's, LegalFollow / LegalHold bits
};
enum Op : std::uint32_t {
    OpEquip = 1,     // a hero, b vessel, c socket, uid[0] (0 = take off); a relic in another socket of that vessel moves there
    OpVessel = 2,    // a hero, b vessel
    OpFav = 3,       // a on/off, uid[0..n)
    OpSeen = 4,      // uid[0..n)
    OpSell = 5,      // uid[0..n) (the list keeps its order)
    OpUpgrade = 6,   // uid[0], a target grade
    OpDraw = 7,      // a count (1 / 10), b colour (-1 any); c unused (pools by colour only); uid[0..n) 排除 (BanKey)
    OpRunInfo = 8,   // a mode (0 普通 1 深夜 2 深渊), b level
    OpCleared = 9,   // a 深渊 level cleared (unlocks 品阶)
    OpSettleSeen = 10,
    OpOldSeen = 11,  // the 旧遗物 notice was shown
    OpSigil = 12,    // a 为王之证 -> a x kSigilMurk 暗痕 (1 换 500)
    OpLegal = 13,    // a: this player's switches (bit 0 非常规遗物失效, bit 1 自制遗物失效; the room's = the owner's since)
    OpShop = 14,     // 刷新商品 in a run: free ones first, then one a run for kShopPaid runes (NoRunes: not enough)
    OpResult = 15,   // the native result screen is up (a won run settles now, not at the hub)
    OpTree = 16,     // 天赋树: a hero (-1 none), uid[0..n) the AttachEffect ids its picked nodes hang (as 自制 game lines; bit 31 = a bare SpEffect id; not saved)
    OpStart = 17,    // 天赋树 closed with other 出击 picks: in the roundtable Core runs the game's relic refresh 0x670070 on its next tick
    OpRecast = 18,   // 重铸: uid[0], a the line (0 特色, 1 / 2 the numbers), b its new variant; free, once per line (Rec.pad >> kRecastShift)
    OpGuard = 19,    //  流浪商人「防误卖」: a = this player's guard byte (kGuard*); the room's = the owner's, fixed 出击 .. hub
    OpDeck = 20,     // 潜在能力卡池: a hero (-1 none), uid[0..n) the 潜在能力 (goods) taken out of that hero's orbs; not saved, Abyss sends it again (like OpTree)
};
// (→ 所有武器大类任选, 每件免费改一次):
// a relic Core held before the 〈武器大类〉 regroup, whose line was 刀剑 / 拳爪 / 软鞭 then, may change that line to any variant once.
// Poll puts the lines that still may in Rec.pad's high byte (bit per line); Why stays in the low byte (older Abyss reads only it).
inline constexpr int kRecastShift = 8;
struct Req {
    std::uint32_t size, op;
    std::int32_t a, b, c, d;
    std::uint32_t n;
    std::uint32_t uid[100];
};
enum Status : std::int32_t { Ok = 0, Bad = -1, NoMurk = -2, NotAllowed = -3, NotLoaded = -4, Full = -5, NoSigil = -6, NoRunes = -7 };
inline constexpr int kSigilMurk = 500, kShopPaid = 10000;
// Head.legal: the room's switches are the owner's (this player is a member), and they are fixed for the run (出击 .. hub)
inline constexpr std::uint8_t LegalFollow = 0x10, LegalHold = 0x20;
//  流浪商人「防误卖」(房主设置, ;  the default is 15 s): 0 = off; else kGuardOn, bits 0-1 the lowest
// rarity that waits (0 白 1 蓝 2 紫 3 金, the rarity a +N reaches), bits 2-5 the seconds (3 / 5 / 10 / 15 in the UI).
inline constexpr std::uint8_t kGuardOn = 0x80, kGuardDefault = kGuardOn | 1 | 15 << 2;
inline constexpr int GuardRarity(std::uint8_t g) { return g & 3; }
inline constexpr int GuardSeconds(std::uint8_t g) { return (g >> 2) & 15; }
using Poll = std::uint32_t(__cdecl*)(void* out, std::uint32_t cap);   // returns the bytes a full poll needs
using Request = std::int32_t(__cdecl*)(const Req*);
//局内「查看」: the teammates' equipped relics (each sends its own over Core's P2P channel 19825); Core checks them
inline constexpr const char* PeersName = "EldenNR_RelicPeersV1";
struct Peer {
    std::uint64_t steam;
    std::uint32_t seq;                         // moves when this teammate's relics change
    std::uint8_t hero, has, bad, legal;        // hero 0..9 (0xFF unknown); has / bad: bit per socket (bad = fails the check, 非常规); legal: its switches
    Rec rec[kSlots];
    std::uint32_t reserved;
};
static_assert(sizeof(Peer) == 272);
using Peers = std::uint32_t(__cdecl*)(Peer* out, std::uint32_t cap);  // how many written (at most 5)
//局内「查看」: each player's 等级 and 能力值, you first (steam 0). base = what
// the level gives (PlayerGameData +0x34..), total = + what its effects add (SpEffect add*Status), as its status page shows.
// Teammates send theirs over channel 19825; one whose Core does not is not on the list.
inline constexpr const char* StatsName = "EldenNR_RelicStatsV1";
struct Stats {
    std::uint64_t steam;
    std::uint8_t level, hero, pad[2];
    std::uint16_t base[8], total[8];   // 生命力 集中力 耐力 力气 灵巧 智力 信仰 感应
    std::uint32_t reserved;
};
static_assert(sizeof(Stats) == 48);
using StatsFn = std::uint32_t(__cdecl*)(Stats* out, std::uint32_t cap);   // how many written (you + at most 5)
//each player's 天赋树 for 查看 / 选角. Abyss hands Core its own
// (a blob only Abyss reads, kTreeBlob at most); Core sends it to the room at once on change and every few seconds, and hands
// back the teammates' (an older Core: no list, an older teammate: not on it).
inline constexpr const char* TreeShareName = "EldenNR_TreeShareV1";
inline constexpr const char* TreePeersName = "EldenNR_TreePeersV1";
inline constexpr std::uint32_t kTreeBlob = 1024;
struct TreePeer {
    std::uint64_t steam;
    std::uint32_t seq, size;                   // seq moves when this teammate's tree changes; size = bytes in blob
    std::uint8_t blob[kTreeBlob];
};
static_assert(sizeof(TreePeer) == 16 + kTreeBlob);
using TreeShare = void(__cdecl*)(const void* blob, std::uint32_t size);           // 0 size: none (no hero yet)
using TreePeersFn = std::uint32_t(__cdecl*)(TreePeer* out, std::uint32_t cap);   // how many written (at most 5)
inline int DrawPrice(int p, bool colour, bool dir) { return p * (2 + int(colour) + 2 * int(dir)) / 2; }
//  排除: OpDraw's
// uid[0..n) = the entries left out, catalog line | variant << 16 (a 〈…〉 line's variants one by one). At most kBanMax; each
// pool a 抽取 picks from (the 特色 of one colour, the numbers) loses at most kBanPct % of its entries, so it never runs dry.
// Each one adds kBanMurk to every 抽取; a 定向 colour pays only for its own 特色 and the numbers.
//kBanMax 10 -> 15, kBanPct unchanged.
inline constexpr int kBanMax = 15, kBanPct = 30, kBanMurk = 50;
inline int BanCap(int entries) { return entries * kBanPct / 100; }
inline std::uint32_t BanKey(int line, int var) { return std::uint32_t(line) | std::uint32_t(var) << 16; }
inline int UpgradeCost(int p, int from, int to) { return to > from ? 3 * p * (to - from) : 0; }
inline int SellPrice(int p) { return p / 3; }   //900 / 10 = 90 -> 900 / 3 = 300
} // namespace relic_api
