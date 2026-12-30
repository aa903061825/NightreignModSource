#pragma once
// 通用出击节点「魔法学派」(7) 与「祷告信仰」(7).
// - SpEffectParam 1263200..1263206 (sorcery schools) + 1263214 (Glintstone/Primeval child tags [14,15,47])
//   and 1263207..1263213 (incantation faiths). All rows have isDisableNetSync = 0 so host & teammates see them.
// - Per-recipient in-run drop weights (RecipientRewardGenerate, wrapping 0x56ABB0):
//     1. ItemTableParam catalyst rows (category 6 CustomWeapon) matching the actual recipient's school(s) scale x4.
//     2. MagicTableParam spell rows in multi-row pools referenced by catalysts scale x4 for the recipient's school(s).
//     Weights restore immediately in __finally; recipients without a school touch zero rows.
// - Local merchant shop weights (RelicShop.inc):
//     1. Pick() scales matching catalyst weapon rows x8.0 (mixed ~350-weapon shop pool).
//     2. Forge() scales matching 93072xxxx single-spell table weights x4.
#include "SchoolOdds.generated.h"
namespace school_odds {
using namespace school_odds_data;

inline constexpr U32 kItemMult = 4u;
inline constexpr U32 kMagicMult = 4u;
inline constexpr U32 kShopMagicMult = 4u;
inline constexpr double kShopWeaponMult = 8.0;

inline constexpr UP ItemGroupRva = 0xE78D60, ItemRowRva = 0xE79A60;
inline constexpr U32 ItemCategoryAt = 0x4, ItemIdAt = 0x8, ItemWeightAt = 0xC, CustomWeaponCategory = 6u;

inline constexpr UP MagicGroupRva = 0xE7AE50, MagicRowRva = 0xE7B1F0;
inline constexpr U32 MagicIdAt = 0x4, MagicWeightAt = 0x8;
inline constexpr U8 MagicGroupBytes[] = {0xe9,0x7f,0x35,0x4a,0x06,0x48,0x8b,0x45,0x20,0x8b,0x40,0x60,0x85,0xc0,0x41,0x54,0x49,0xbc,0x7a,0x23};
inline constexpr U8 MagicRowBytes[] = {0x48,0x83,0xec,0x18,0x45,0x33,0xc0,0x3b,0x51,0x14,0x73,0x7b,0x4c,0x8b,0x09,0x4c};

// Power-only choices use six disjoint tag groups each. Only the original
// fourteen primaries participate in EffectBit / RecipientMask / table caches.
inline constexpr U32 kAllSorcery = 1263222u, kAllFaith = 1263223u;
inline constexpr U32 kAllChildren = 5u;
constexpr U32 AllChildFirst(U32 id) noexcept {
    return id == kAllSorcery ? 1263224u : id == kAllFaith ? 1263229u : 0u;
}
constexpr bool IsSchoolEffect(U32 id) noexcept {
    return (id >= kFirstEffect && id <= kLastEffect) ||
           (id >= kAllSorcery && id < AllChildFirst(kAllFaith) + kAllChildren);
}
static_assert(!IsSchoolEffect(1263221u) && IsSchoolEffect(1263233u) && !IsSchoolEffect(1263234u));
constexpr bool IsPrimaryEffect(U32 id) noexcept { return id >= kFirstEffect && id < kFirstEffect + kSchoolCount; }
constexpr U32 ChildEffect(U32 id) noexcept { return id == kGlintstonePrimary ? kGlintstoneChild : 0u; }
constexpr U32 EffectBit(U32 id) noexcept { return IsPrimaryEffect(id) ? (1u << (id - kFirstEffect)) : 0u; }

constexpr std::uint16_t ScaleWeight(std::uint16_t orig, U32 mult) noexcept {
    if (!orig) return 0u;
    const U32 v = U32(orig) * mult;
    return static_cast<std::uint16_t>(v > 0xFFFFu ? 0xFFFFu : v);
}

template <std::size_t N>
constexpr U32 LookupMask(const Pair (&arr)[N], U32 id) noexcept {
    std::size_t lo = 0, hi = N;
    while (lo < hi) {
        const std::size_t m = lo + (hi - lo) / 2;
        if (arr[m].id < id) lo = m + 1;
        else hi = m;
    }
    return (lo < N && arr[lo].id == id) ? arr[lo].mask : 0u;
}

constexpr U32 WeaponMask(U32 weaponId) noexcept { return LookupMask(kCatalystWeapons, weaponId); }
constexpr bool WeaponMatches(U32 weaponId, U32 schoolMask) noexcept { return schoolMask && (WeaponMask(weaponId) & schoolMask) != 0u; }
constexpr U32 CarrierMask(U32 carrierId) noexcept { return LookupMask(kCatalystCarriers, carrierId); }
constexpr U32 SpellMask(U32 magicId) noexcept { return LookupMask(kSchoolSpells, magicId); }
constexpr U32 ShopMagicTableMask(int tableId) noexcept { return tableId > 0 ? LookupMask(kShopMagicTables, static_cast<U32>(tableId)) : 0u; }
constexpr bool ShopMagicTableMatches(int tableId, U32 schoolMask) noexcept { return schoolMask && (ShopMagicTableMask(tableId) & schoolMask) != 0u; }

static_assert(IsSchoolEffect(1263200u) && IsSchoolEffect(1263213u) && IsSchoolEffect(1263214u) && !IsSchoolEffect(1263199u) && !IsSchoolEffect(1263215u));
static_assert(ChildEffect(1263200u) == 1263214u && ChildEffect(1263201u) == 0u && ChildEffect(1263210u) == 0u);
static_assert(ScaleWeight(0u, 4u) == 0u && ScaleWeight(100u, 4u) == 400u && ScaleWeight(30000u, 4u) == 65535u);
static_assert(WeaponMatches(33280000u, EffectBit(1263204u)), "丧失杖 belongs to 黑夜与指头");
static_assert(WeaponMatches(16100000u, EffectBit(1263213u)), "腐败侍者杖 belongs to 鲜血与腐败");
static_assert(SpellMask(7530u) == EffectBit(1263210u), "7530 黑剑 belongs to 黑焰与癫火");
static_assert(SpellMask(5100u) == EffectBit(1263204u) && SpellMask(7220u) == EffectBit(1263213u), "泡泡 -> 黑夜与指头, 毒雾 -> 鲜血与腐败");
static_assert(SpellMask(4200u) == EffectBit(1263200u) && SpellMask(4080u) == EffectBit(1263200u), "彗星亚兹勒 & 海摩炮弹 belong to 辉石与起源");
static_assert(SpellMask(8000u) == 0u && SpellMask(8023u) == 0u, "Recluse cocktails are never boosted");

struct Group { UP param; U32 start, end; int id; U32 count; };
static_assert(sizeof(Group) == 0x18);

struct ItemRow { UP row; U32 carrier, mask; std::uint16_t orig; };
struct MagicRow { UP row; U32 magic, mask; std::uint16_t orig; };
struct ItemCache { UP param{}; bool tried{}; std::vector<ItemRow> rows; };
struct MagicCache { UP param{}; bool tried{}; std::vector<MagicRow> bySchool[kSchoolCount]; };

inline ItemCache itemCache{};
inline MagicCache magicCache{};
inline std::atomic<int> itemAbi{-1}, magicAbi{-1};
inline std::atomic<unsigned> logs{}, failLogs{};
inline std::atomic<U32> lastSig{};
thread_local U32 depth{};

struct Saved { UP row; std::uint16_t weight; U8 off; };
inline constexpr U32 kUndoCap = 8192u;
thread_local Saved undoBuf[kUndoCap]{};
thread_local U32 undoTop{};
// Must stay trivially destructible: RecipientRewardGenerate uses SEH __try/__finally (MSVC C2712).
struct Frame { U32 base{}, n{}, appliedMask{}; };
static_assert(std::is_trivially_destructible_v<Frame>);

inline bool ItemAbi() noexcept {
    int a = itemAbi.load(std::memory_order_relaxed);
    if (a < 0) {
        __try {
            a = memcmp(reinterpret_cast<const void*>(imageBase + ItemGroupRva), quest_odds::GroupBytes, sizeof quest_odds::GroupBytes) == 0 &&
                memcmp(reinterpret_cast<const void*>(imageBase + ItemRowRva), quest_odds::RowBytes, sizeof quest_odds::RowBytes) == 0 ? 1 : 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) { a = 0; }
        itemAbi.store(a);
        Log("SCHOOL_ODDS_ITEM_ABI|ok=%d", a);
    }
    return a == 1;
}

inline bool MagicAbi() noexcept {
    int a = magicAbi.load(std::memory_order_relaxed);
    if (a < 0) {
        __try {
            a = memcmp(reinterpret_cast<const void*>(imageBase + MagicGroupRva), MagicGroupBytes, sizeof MagicGroupBytes) == 0 &&
                memcmp(reinterpret_cast<const void*>(imageBase + MagicRowRva), MagicRowBytes, sizeof MagicRowBytes) == 0 ? 1 : 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) { a = 0; }
        magicAbi.store(a);
        Log("SCHOOL_ODDS_MAGIC_ABI|ok=%d", a);
    }
    return a == 1;
}

inline bool MakeGroup(UP fnRva, Group& g, U32 pool) noexcept {
    g = Group{};
    __try { Fn<Group*(__fastcall*)(Group*, int)>(fnRva)(&g, static_cast<int>(pool)); return g.param != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

inline UP RowAt(UP fnRva, Group& g, U32 i) noexcept {
    __try { return Fn<UP(__fastcall*)(Group*, U32)>(fnRva)(&g, i); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// Rows are cached without a writability probe, like the quest-card rows (QuestCardOdds.h): reads and writes are under SEH.

inline bool ItemMatches(UP row, U32 carrier) noexcept {
    return Read<U32>(row + ItemCategoryAt, ~0u) == CustomWeaponCategory && Read<U32>(row + ItemIdAt, ~0u) == carrier;
}

inline bool MagicMatches(UP row, U32 magicId) noexcept {
    return Read<U32>(row + MagicIdAt, ~0u) == magicId;
}

inline bool EnsureItemRows() noexcept {
    Group g{};
    if (!MakeGroup(ItemGroupRva, g, kItemPools[0])) return false;
    if (!itemCache.rows.empty() && itemCache.param == g.param) return true;
    if (itemCache.tried && itemCache.param == g.param) return false;
    ItemCache c{}; c.param = g.param; c.tried = true;
    U32 pools = 0;
    const ULONGLONG t0 = GetTickCount64();
    for (U32 pool : kItemPools) {
        Group h{};
        if (!MakeGroup(ItemGroupRva, h, pool) || h.param != c.param || !h.count || h.count > 1024) continue;
        ++pools;
        for (U32 i = 0; i < h.count; ++i) {
            const UP row = RowAt(ItemRowRva, h, i);
            if (!row || Read<U32>(row + ItemCategoryAt, ~0u) != CustomWeaponCategory) continue;
            const U32 carrier = Read<U32>(row + ItemIdAt, 0u);
            const U32 mask = CarrierMask(carrier);
            if (!mask) continue;
            const std::uint16_t w = Read<std::uint16_t>(row + ItemWeightAt, 0u);
            if (w > 0) c.rows.push_back(ItemRow{row, carrier, mask, w});
        }
    }
    itemCache = std::move(c);
    Log("SCHOOL_ODDS_ITEM_ROWS|param=%p|pools=%u|rows=%zu|ms=%llu", reinterpret_cast<void*>(itemCache.param), pools, itemCache.rows.size(),
        static_cast<unsigned long long>(GetTickCount64() - t0));
    return !itemCache.rows.empty();
}

inline bool EnsureMagicRows() noexcept {
    Group g{};
    if (!MakeGroup(MagicGroupRva, g, kMagicPools[0])) return false;
    bool hasAny = false;
    for (const auto& v : magicCache.bySchool) if (!v.empty()) { hasAny = true; break; }
    if (hasAny && magicCache.param == g.param) return true;
    if (magicCache.tried && magicCache.param == g.param) return false;
    MagicCache c{}; c.param = g.param; c.tried = true;
    U32 pools = 0, total = 0;
    const ULONGLONG t0 = GetTickCount64();
    for (U32 pool : kMagicPools) {
        Group h{};
        if (!MakeGroup(MagicGroupRva, h, pool) || h.param != c.param || !h.count || h.count > 1024) continue;
        ++pools;
        for (U32 i = 0; i < h.count; ++i) {
            const UP row = RowAt(MagicRowRva, h, i);
            if (!row) continue;
            const U32 mid = Read<U32>(row + MagicIdAt, 0u);
            const U32 mask = SpellMask(mid);
            if (!mask) continue;
            const std::uint16_t w = Read<std::uint16_t>(row + MagicWeightAt, 0u);
            if (w == 0) continue;
            for (U32 k = 0; k < kSchoolCount; ++k)
                if (mask & (1u << k)) c.bySchool[k].push_back(MagicRow{row, mid, mask, w});
            ++total;
        }
    }
    magicCache = std::move(c);
    Log("SCHOOL_ODDS_MAGIC_ROWS|param=%p|pools=%u|rows=%u|ms=%llu", reinterpret_cast<void*>(magicCache.param), pools, total,
        static_cast<unsigned long long>(GetTickCount64() - t0));
    return total != 0;
}

inline bool WriteWeight(UP row, U8 off, std::uint16_t value, std::uint16_t& prev) noexcept {
    __try {
        auto* p = reinterpret_cast<volatile std::uint16_t*>(row + off);
        prev = *p;
        *p = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (failLogs.fetch_add(1, std::memory_order_relaxed) < 20)
            Log("SCHOOL_ODDS_WRITE_FAIL|row=%p|off=%u", reinterpret_cast<void*>(row), unsigned(off));
        return false;
    }
}

inline void PutWeight(UP row, U8 off, std::uint16_t value) noexcept {
    __try { *reinterpret_cast<volatile std::uint16_t*>(row + off) = value; } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// Pure row-buffer apply helper (also directly exercised by NATIVE_SELFTEST with synthetic memory buffers)
inline void ApplyCached(U32 mask, ItemCache& ic, MagicCache& mc, Frame& f, U32& itemWritten, U32& magicWritten) noexcept {
    f.base = undoTop; f.n = 0;
    itemWritten = 0; magicWritten = 0;
    if (!mask) return;
    for (const ItemRow& r : ic.rows) {
        if (!(r.mask & mask)) continue;
        if (!ItemMatches(r.row, r.carrier)) { ic = ItemCache{}; break; }
        if (undoTop >= kUndoCap) break;
        std::uint16_t prev = 0;
        if (WriteWeight(r.row, static_cast<U8>(ItemWeightAt), ScaleWeight(r.orig, kItemMult), prev)) {
            undoBuf[undoTop++] = Saved{r.row, prev, static_cast<U8>(ItemWeightAt)};
            ++f.n; ++itemWritten;
        }
    }
    bool magicInvalid = false;
    for (U32 k = 0; k < kSchoolCount && !magicInvalid; ++k) {
        if (!(mask & (1u << k))) continue;
        const U32 earlier = mask & ((1u << k) - 1u);
        for (const MagicRow& r : mc.bySchool[k]) {
            if (r.mask & earlier) continue;
            if (!MagicMatches(r.row, r.magic)) { magicInvalid = true; break; }
            if (undoTop >= kUndoCap) break;
            std::uint16_t prev = 0;
            if (WriteWeight(r.row, static_cast<U8>(MagicWeightAt), ScaleWeight(r.orig, kMagicMult), prev)) {
                undoBuf[undoTop++] = Saved{r.row, prev, static_cast<U8>(MagicWeightAt)};
                ++f.n; ++magicWritten;
            }
        }
    }
    if (magicInvalid) mc = MagicCache{};
}

inline void RestoreFrame(Frame& f, bool outermost, const ItemCache& ic, const MagicCache& mc) noexcept {
    while (f.n) {
        --f.n;
        const U32 idx = f.base + f.n;
        if (idx < kUndoCap) PutWeight(undoBuf[idx].row, undoBuf[idx].off, undoBuf[idx].weight);
    }
    if (undoTop > f.base) undoTop = f.base;
    if (!outermost) return;
    for (const ItemRow& r : ic.rows)
        if (ItemMatches(r.row, r.carrier)) PutWeight(r.row, static_cast<U8>(ItemWeightAt), r.orig);
    for (U32 k = 0; k < kSchoolCount; ++k)
        for (const MagicRow& r : mc.bySchool[k])
            if (MagicMatches(r.row, r.magic)) PutWeight(r.row, static_cast<U8>(MagicWeightAt), r.orig);
}

template <class HasEffectFn>
inline U32 RecipientMask(bool validActor, HasEffectFn has) noexcept {
    if (!validActor) return 0u;
    U32 mask = 0u;
    for (U32 k = 0; k < kSchoolCount; ++k)
        if (has(kFirstEffect + k)) mask |= (1u << k);
    return mask;
}

template <class HasEffectFn>
inline void Apply(UP actor, bool validActor, HasEffectFn has, U32 lot, Frame& f) noexcept {
    f = Frame{undoTop, 0u};
    ++depth;
    const U32 mask = RecipientMask(validActor, has);
    if (!mask) return;
    const bool hasItem = ItemAbi() && EnsureItemRows();
    const bool hasMagic = MagicAbi() && EnsureMagicRows();
    if (!hasItem && !hasMagic) return;
    U32 iw = 0, mw = 0;
    ItemCache emptyItem{}; MagicCache emptyMagic{};
    ApplyCached(mask, hasItem ? itemCache : emptyItem, hasMagic ? magicCache : emptyMagic, f, iw, mw);
    if (iw || mw) f.appliedMask = mask;
    const U32 sig = mask ^ (iw << 22) ^ (mw << 26);
    if (lastSig.exchange(sig, std::memory_order_relaxed) != sig || logs.fetch_add(1, std::memory_order_relaxed) < 40)
        Log("SCHOOL_ODDS|lot=%u|recipient=%p|mask=0x%06x|item_rows=%u|magic_rows=%u",
            lot, reinterpret_cast<void*>(actor), mask, iw, mw);
}

inline void Restore(Frame& f) noexcept {
    const bool outermost = depth > 0 && --depth == 0;
    if (!f.n && !outermost) return;
    RestoreFrame(f, outermost, itemCache, magicCache);
}
}  // namespace school_odds
