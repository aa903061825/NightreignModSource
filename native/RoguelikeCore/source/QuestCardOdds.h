#pragma once
// one day weight each for 任务大师 and 调香师之路. The orb pool 4200200 always uses regulation.
// Only these six pools are temporarily changed during generation. Ownership is handled by the inclusion flags.
namespace quest_odds {
inline constexpr std::array<U32, 6> Pools = {4200000u, 4200300u, 4200302u, 4200680u, 4299050u, 16511001u};
static_assert(std::find(Pools.begin(), Pools.end(), 4200200u) == Pools.end());
struct Row {U32 goods, flag;};
inline constexpr std::array<Row, 2> Kinds = {{{quest_master::Card, quest_master::Flag}, {8972193u, 19530093u}}};
inline constexpr U32 ShrunkFlag = 7499u, DayTwoFlag = 7505u, DayThreeFlag = 7510u;
inline constexpr U32 DayOne = 300u, DayTwo = 200u, Late = 100u, BowMinHits = 10u;
inline constexpr UP FlagManRva = 0x3C115A8, GroupRva = 0xE78D60, RowRva = 0xE79A60;
inline constexpr U8 GroupBytes[] = {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x57,0x41,0x56,0x41,0x57};
inline constexpr U8 RowBytes[] = {0x48,0x83,0xec,0x18,0x45,0x33,0xc0,0x3b,0x51,0x14,0x73,0x7b,0x4c,0x8b,0x09,0x4c};
inline constexpr U32 CategoryAt = 0x4, ItemAt = 0x8, WeightAt = 0xC, FlagAt = 0x10, GoodsCategory = 1;

constexpr U32 Base(bool dayTwo, bool shrunk, bool dayThree) noexcept {return shrunk || dayThree ? Late : dayTwo ? DayTwo : DayOne;}
using FlagRead = U32 (*)(U32) noexcept;
struct Phase {
    bool dayTwo, shrunk, dayThree;
    constexpr U32 Day() const noexcept {return dayThree ? 3u : (dayTwo || shrunk) ? 2u : 1u;}
    constexpr U32 Weight() const noexcept {return Base(dayTwo, shrunk, dayThree);}
    constexpr U32 Stages() const noexcept {return Weight() == Late ? 2u : Weight() == DayTwo ? 1u : 0u;}
};
inline Phase Current(FlagRead flag) noexcept {return {flag(DayTwoFlag) != 0, flag(ShrunkFlag) != 0, flag(DayThreeFlag) != 0};}
static_assert(Phase{}.Weight() == 300 && Phase{}.Stages() == 0);
static_assert(Phase{true,false,false}.Weight() == 200 && Phase{true,false,false}.Stages() == 1);
static_assert(Phase{true,true,false}.Weight() == 100 && Phase{true,true,false}.Stages() == 2);
static_assert(Phase{false,false,true}.Weight() == 100 && Phase{false,false,true}.Stages() == 2);

// Retained for StatsMsg compatibility only. The draw never reads player stats or bow share.
constexpr U8 Share(U32 all, U32 arrows) noexcept {return all < BowMinHits ? 0 : U8((arrows >= all ? all : arrows) * 100u / all);}
// the local player's (QuestSystem.h counts every settled hit of this run, and the arrow ones)
inline U8 OwnBow() noexcept {return Share(quest::runHits.load(std::memory_order_relaxed), quest::runArrowHits.load(std::memory_order_relaxed));}
static_assert(Share(9, 9) == 0 && Share(10, 5) == 50 && Share(40, 10) == 25);

struct Group {UP param; U32 start, end; int id; U32 count;};
static_assert(sizeof(Group) == 0x18);
struct Cache {UP param{}; U32 n{}; UP row[40]{}; std::uint16_t orig[40]{}; U8 card[40]{}; bool tried{};};   // orig = the regulation's weight
inline Cache cache{};   // game thread (reward generation)
struct Saved {UP row; std::uint16_t weight;};
struct Frame {Saved saved[40]; U32 n;};
inline std::atomic<int> abi{-1};
inline std::atomic<unsigned> logs{}, failLogs{};
inline std::atomic<U32> lastSig{};
thread_local U32 depth{};   // generations in progress on this thread (Apply / Restore pairs)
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
// No VirtualQuery per row: the rows come from the game's row getter (the live ItemTable, ordinary heap), Matches reads them
// under SEH and every write below is under SEH. VirtualQuery sizes the whole multi-GiB param heap on each call (5-26 ms); the school
// caches' 10262 rows froze the game thread 51 s to minutes that way.
inline bool Matches(UP row, const Row& c) noexcept {
    return Read<U32>(row + CategoryAt, ~0u) == GoodsCategory && Read<U32>(row + ItemAt, ~0u) == c.goods && Read<U32>(row + FlagAt, ~0u) == c.flag;
}
// The quest rows of the six pools; rebuilt when the ItemTable param moved (or never found)
inline bool Rows() noexcept {
    Group g{};
    if (!MakeGroup(g, Pools[0])) return false;
    if (cache.n && cache.param == g.param) return true;
    if (cache.tried && cache.param == g.param) return false;   // same table, nothing usable in it
    Cache c{}; c.param = g.param; c.tried = true;
    U32 pools = 0;
    for (U32 pool : Pools) {
        Group h{};
        if (!MakeGroup(h, pool) || h.param != c.param || !h.count || h.count > 512) continue;
        ++pools;
        for (U32 i = 0; i < h.count; ++i) {
            const UP row = RowAt(h, i); if (!row) continue;
            for (U8 k = 0; k < Kinds.size(); ++k) {
                if (!Matches(row, Kinds[k])) continue;
                if (c.n < std::size(c.row)) {c.row[c.n] = row; c.orig[c.n] = Read<std::uint16_t>(row + WeightAt); c.card[c.n] = k; ++c.n;}
                break;
            }
        }
    }
    cache = c;
    Log("QUEST_CARD_ODDS_ROWS|param=%p|pools=%u|rows=%u", reinterpret_cast<void*>(c.param), pools, c.n);
    return c.n != 0;
}
// Writes the day weight into both quest rows. Restore puts back what was there (a nested generation hands its
// caller's weights back) and, when the outermost generation on this thread ends, the regulation's own (cache.orig; the
// cache is built from a table nobody has written yet: a moved table means a fresh one).
inline void Apply(UP actor, FlagRead flag, U32 lot, Frame& f) noexcept {
    f.n = 0; ++depth;
    if (!Abi() || !Rows()) return;
    const Phase phase = Current(flag);
    const U32 base = phase.Weight();
    U32 written = 0;
    for (U32 i = 0; i < cache.n; ++i) {
        const UP row = cache.row[i]; const U8 k = cache.card[i];
        if (!Matches(row, Kinds[k])) {cache = Cache{}; break;}   // the table changed under us: find the rows again next time
        __try {
            const std::uint16_t was = *reinterpret_cast<volatile std::uint16_t*>(row + WeightAt);
            f.saved[f.n++] = Saved{row, was};
            *reinterpret_cast<volatile std::uint16_t*>(row + WeightAt) = static_cast<std::uint16_t>(base);
            ++written;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (failLogs.fetch_add(1, std::memory_order_relaxed) < 20) Log("QUEST_CARD_ODDS_WRITE_FAIL|row=%p", reinterpret_cast<void*>(row));
        }
    }
    const U32 sig = (phase.Day() << 16) | (U32(phase.shrunk) << 12) | base;
    if (lastSig.exchange(sig, std::memory_order_relaxed) != sig || logs.fetch_add(1, std::memory_order_relaxed) < 40)
        Log("QUEST_CARD_ODDS|lot=%u|recipient=%p|day=%u|shrunk=%u|base=%u|master=%u|perfumer=%u|rows=%u",
            lot, reinterpret_cast<void*>(actor), phase.Day(), unsigned(phase.shrunk), base, base, base, written);
}
inline void Put(UP row, std::uint16_t weight) noexcept {
    __try {*reinterpret_cast<volatile std::uint16_t*>(row + WeightAt) = weight;} __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Restore(Frame& f) noexcept {
    while (f.n) {const Saved& s = f.saved[--f.n]; Put(s.row, s.weight);}
    if (depth && --depth) return;
    for (U32 i = 0; i < cache.n; ++i) if (Matches(cache.row[i], Kinds[cache.card[i]])) Put(cache.row[i], cache.orig[i]);
}
} // namespace quest_odds
