#pragma once
// The ItemTable row access OnceMenu.h, SchoolOdds.h and StyleLean.h share.
// nothing reads the day of the run any more: every purple pool uses the regulation's weight, and 弹幕大师 has no stages.
namespace quest_odds {
inline constexpr U32 BowMinHits = 10u;
inline constexpr UP FlagManRva = 0x3C115A8, GroupRva = 0xE78D60, RowRva = 0xE79A60;
inline constexpr U8 GroupBytes[] = {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x41,0x56,0x41,0x57};
inline constexpr U8 RowBytes[] = {0x48,0x83,0xec,0x18,0x45,0x33,0xc0,0x3b,0x51,0x14,0x73,0x7b,0x4c,0x8b,0x09,0x4c};
inline constexpr U32 CategoryAt = 0x4, ItemAt = 0x8, WeightAt = 0xC, FlagAt = 0x10, GoodsCategory = 1;

// Retained for StatsMsg compatibility only. The draw never reads player stats or bow share.
constexpr U8 Share(U32 all, U32 arrows) noexcept {return all < BowMinHits ? 0 : U8((arrows >= all ? all : arrows) * 100u / all);}
// the local player's (QuestSystem.h counts every settled hit of this run, and the arrow ones)
inline U8 OwnBow() noexcept {return Share(quest::runHits.load(std::memory_order_relaxed), quest::runArrowHits.load(std::memory_order_relaxed));}
static_assert(Share(9, 9) == 0 && Share(10, 5) == 50 && Share(40, 10) == 25);

struct Group {UP param; U32 start, end; int id; U32 count;};
static_assert(sizeof(Group) == 0x18);
inline std::atomic<int> abi{-1};
inline bool Abi() noexcept {
    int a = abi.load(std::memory_order_relaxed);
    if (a < 0) {
        __try {a = memcmp(reinterpret_cast<const void*>(imageBase + GroupRva), GroupBytes, sizeof GroupBytes) == 0 &&
                   memcmp(reinterpret_cast<const void*>(imageBase + RowRva), RowBytes, sizeof RowBytes) == 0 ? 1 : 0;}
        __except (EXCEPTION_EXECUTE_HANDLER) {a = 0;}
        abi.store(a); Log("QUEST_CARD_ODDS_ABI|ok=%d", a);
    }
    return a == 1;
}
inline bool MakeGroup(Group& g, U32 pool) noexcept {
    g = Group{};
    __try {Fn<Group*(__fastcall*)(Group*, int)>(GroupRva)(&g, static_cast<int>(pool)); return g.param != 0;}
    __except (EXCEPTION_EXECUTE_HANDLER) {return false;}
}
inline UP RowAt(Group& g, U32 i) noexcept {
    __try {return Fn<UP(__fastcall*)(Group*, U32)>(RowRva)(&g, i);}
    __except (EXCEPTION_EXECUTE_HANDLER) {return 0;}
}
// No VirtualQuery per row : the rows come from the game's row getter (the live ItemTable, ordinary heap), reads and writes are
// under SEH. VirtualQuery sizes the whole multi-GiB param heap on each call (5-26 ms); the school
// caches' 10262 rows froze the game thread 51 s to minutes that way.
inline void Put(UP row, std::uint16_t weight) noexcept {
    __try {*reinterpret_cast<volatile std::uint16_t*>(row + WeightAt) = weight;} __except (EXCEPTION_EXECUTE_HANDLER) {}
}
} // namespace quest_odds
