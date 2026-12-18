// Merchant effects (商店). Included inside namespace relic_sys after RelicOutpost.inc.
// The run's shelves are the game's own rows: each merchant family shows the set rows whose release flag is 90000 + a (common
// 1315 turns one set on per run). Core moves rows in and out of view, fills them and owns the sold counters it hands out:
//  真随机货物 (always): each row of the shown set gets the goods of a random row of the same category (goods /
//    weapon / talisman) from the family's other sets, no two the same; a row without a sold counter only takes goods sold
//    without limit. Prices and stock come with the goods. Again after each 刷新商品, the same again after a restart (seeded).
//  多出售 (NF-shop-more 1..6): once the run is live, n goods / n weapon rows of the family's other sets come into view
//    (release -> 90000 + a), each with its own 8-bit sold counter (91400 + 10 k, zeroed here), picked with weight
//    sqrt(price), so the dearer (rarer) goods come up more. The 普通 merchant also gets a talisman at V / VI: a 稀有 talisman
//    row's goods copied into one of its own spare rows.
//  轮盘券 (33,333 runes, 3 a shelf): each shelf of the
//    普通 / 稀有 / 大空洞 merchants draws once (seeded by run, refresh and family) against kCouponChance[多出售 grade].
//  刷新商品 (a row in every merchant's list, sorted as the 命运轮盘 ticket row 2708): 0 runes while NF-shop-free-refresh has free ones left
//    today (1/1/2/2/3/3), then 10,000 runes once a run, then gone. Bought -> Core takes the goods off and raises kShopFlagAsk;
//    the merchant's script (gen/build_shop_esd.py) raises kShopFlagClosed when the list closes and waits; Core refreshes
//    (another set b takes the shown set's place, b's counters zeroed, rolled and 多出售 again) and clears both; the script
//    opens the list again. No closed list within 60 s (a merchant without the script, talk broken off): refreshed anyway.
//  轮盘券 used: its marker SpEffect (kShopCouponMark) -> one free 命运轮盘 spin (LotteryTicket.h lottery::Coupon).
//  出售武器 (
//a row in every merchant's list (regulation: 0 runes, no stock limit, shown; the
//    goods' maxNum 1 = one a purchase). Bought -> SellRow takes the goods off and raises kSellAsk; the merchant's script closes
//    the list, clears it, opens the sale menu (MerchantSell.h) and the list again once that closes. The talk menu
//    购买／出售／离开 is gone. A flag nobody took within kSellAskMs (talk broken off) is cleared. Needs only the flag writer.
// 命运轮盘 row (一掷千金): every merchant's list holds a hidden ticket row
//    (relic_cat::kShopWheelRow, a clone of the final merchant's 2708); shown while the run's 核心遗物 is 一掷千金.
// 武器真随机: every weapon row of a shelf (set rows and 多出售) sells
//    its own slot carrier (RelicShopWeapons.generated.h, gen/build_shop_weapons.py). Core copies the row's carrier into it and
//    draws, seeded by run / refresh / row: 质变 (kAffinityChance %, uniformly among the weapon's), the skill from that
//    质变's pool, each affix slot and spell slot from the weapon's native pool, as single-result tables, so opening the list
//    again shows the same weapon. The game's CustomWeapon lookup (0x140E747F0) finds the rows.
// 传说武器 (one roll per batch, not per row): each batch of the 普通 / 稀有村落 / 大空洞 merchants rolls once, like the 轮盘券, with
//    kGoldChance[多出售 grade] %; on a hit one of the shown set's limited weapon rows sells the goods of a gold row of the 传说
//    merchant (wpn::kGoldFamily; price with the goods). Every other weapon row takes one of its own family's other rows as before
// (their rows hold no gold: gen/build_shop_weapons.py spreads every droppable weapon over them by colour). The
//    grade is the one the run has when the shelf is made; a grade arriving later makes the shelf again.
// 油脂栏位 (营地商店 = 稀有村落／大空洞):
//    hidden rows of the regulation (relic_cat::kShopGreaseRow: 2 a merchant, 4 for 稀有村落／大空洞, none for 传说; 2,400 runes,
//    no limit, as the 伤龙油脂 row) each show a different grease every batch (Grease, seeded like the rest).
//  壶: the 普通 / 稀有村落 / 大空洞 merchants' fixed 火焰壶 row
//    (a pot row outside the sets, Row::loose) is hidden while the run is live and joins the goods draw with as many tickets as
//    an average pot of the family's sets (Row::tickets); a batch
//    whose goods sell no pot then sells one in a goods row of the shown set (EnsurePot): a pot of the family's other sets or the
//    火焰壶, each kind alike, in a consumables row (group x010) with its own counter first. The 出击末尾 merchant keeps its own.
// Rows come from the game's own lookup (0x140E9C370, ShopLineupParam = type 0). Every row written is journaled and put back
// at the hub; value_Magnification (+0x24, Abyss's 通货膨胀) is never written.
namespace shop {
inline constexpr UP LookupRva = 0xE9C370, FlagWriteRva = 0x5E7B10, ParamMgrRva = 0x3C28880;
inline constexpr U8 LookupBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18,
                                     0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xF8};
inline constexpr U8 FlagWriteBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18,
                                        0x57, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xD9, 0x41, 0x8B, 0xF8};
// EquipParamCustomWeapon lookup (out: +0 id, +8 row or 0); the js offset ties it to this build
inline constexpr UP CwLookupRva = 0xE747F0;
inline constexpr U8 CwLookupBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83,
                                       0xEC, 0x30, 0x8B, 0xFA, 0x48, 0x8B, 0xF1, 0x33, 0xDB, 0x85, 0xD2, 0x0F, 0x88, 0x2F, 0x01, 0x00, 0x00};
#include "RelicShopWeapons.generated.h"   // namespace wpn
#include "RelicShopAeCompat.generated.h"  // wpn::kAeCompat
inline constexpr U32 kCwSize = 0x30;   // EquipParamCustomWeapon row
inline const wpn::Recipe* FindRecipe(int carrier) noexcept {
    size_t lo = 0, hi = std::size(wpn::kRecipes);
    while (lo < hi) { const size_t m = (lo + hi) / 2; if (wpn::kRecipes[m].carrier < carrier) lo = m + 1; else hi = m; }
    return lo < std::size(wpn::kRecipes) && wpn::kRecipes[lo].carrier == carrier ? &wpn::kRecipes[lo] : nullptr;
}
inline constexpr U32 kAeOff[6] = {0x0C, 0x10, 0x14, 0x24, 0x28, 0x2C}, kMgOff[2] = {0x1C, 0x20};
inline constexpr int kNever = 19008811, kSetFlag = 90000, kSets = 100, kPaid = 10000, kCounterBase = 91400, kMaxEach = 6;
inline constexpr std::uint64_t kAskFallbackMs = 60000;
inline constexpr std::uint32_t kSellGoods = 7500303u;   // 出售武器 (EquipParamGoods, ids)
inline constexpr int kSellAsk = 91961;                 // EventFlag: Core -> the merchants' scripts (esd/sell_esd.py)
inline constexpr std::uint64_t kSellAskMs = 10000;
inline constexpr U8 kFreeByGrade[7] = {0, 1, 1, 2, 2, 3, 3};
inline constexpr U8 kTalismanByGrade[7] = {0, 0, 0, 0, 0, 1, 1};
inline constexpr U8 kCouponChance[7] = {5, 10, 15, 20, 25, 30, 35};   // %, by NF-shop-more grade (0 = not worn);
inline constexpr U8 kGoldChance[7] = {1, 2, 3, 4, 5, 6, 7};           // %, once per merchant batch, by NF-shop-more grade;
enum Cat : U8 { Goods, Weapon, Talisman, Other };
struct Fam { int lo, hi; U8 kind; const char* name; };
// kind: 0 普通 1 稀有村落 2 大空洞 3 传说（金武器） 4 出击末尾; 普通／深夜 share a kind (the game shares their counters too)
inline constexpr Fam kFam[8] = {{20000, 24999, 0, "normal"}, {25000, 29999, 0, "deep"}, {30000, 34999, 1, "rare"},
                                {35000, 39999, 1, "deeprare"}, {40000, 44999, 2, "hollow"}, {45000, 49999, 2, "deephollow"},
                                {4000, 4999, 3, "legend"}, {2000, 2999, 4, "final"}};
inline constexpr int kSlotBase[5] = {0, 13, 25, 37, 43};   // 13 + 12 + 12 + 6 + 6 counters: 91400..91887
inline int Counter(U8 kind, Cat c, int k) noexcept {
    const int b = kSlotBase[kind];
    if (kind == 3) return c == Weapon ? kCounterBase + 10 * (b + k) : 0;
    if (kind == 4) return c == Goods ? kCounterBase + 10 * (b + k) : 0;
    const int o = c == Goods ? 0 : c == Weapon ? 6 : (c == Talisman && kind == 0) ? 12 : -1;
    return o < 0 ? 0 : kCounterBase + 10 * (b + o + k);
}
inline Cat CatOf(U8 type) noexcept { return type == 3 ? Goods : (type == 0 || type == 6) ? Weapon : type == 2 ? Talisman : Other; }
//throwing pots (small, ERR, 大壶 2000300..2000690) — what counts as 「一种壶」
inline constexpr int kPotGoods[] = {300, 301, 302, 320, 321, 330, 340, 350, 351, 360, 370, 380, 600, 620, 640, 650, 660, 661, 670,
                                    2000300, 2000310, 2000320, 2000330, 2000340, 2000350, 2000360, 2000370, 2000380, 2000600, 2000620,
                                    2000640, 2000650, 2000660, 2000670, 2000680, 2000690, 2000700, 2000710, 2000740, 2001700};
inline bool IsPot(int equip) noexcept { for (const int g : kPotGoods) if (equip == g) return true; return false; }
inline bool IsGrease(int equip) noexcept { for (const std::uint32_t g : relic_cat::kShopGreaseGoods) if (equip == static_cast<int>(g)) return true; return false; }
struct Row { UP p; int id, equip, value, stock, release; short sell; U8 type; signed char set; bool gold; short group{}; bool pot{}, loose{}; std::uint16_t tickets{1}; };
inline std::vector<Row> fam[8];
inline bool scanned{}, scanOk{};
inline UP entryRow[8]{}, couponRow[8]{};   // 刷新商品 / 轮盘券 rows (relic_cat::kShopEntryRow / kShopCouponRow)
inline UP wheelRow[8]{};                    // 命运轮盘 rows (relic_cat::kShopWheelRow)
inline UP greaseRow[8][4]{};                // 油脂栏位 (relic_cat::kShopGreaseRow)
struct Saved { UP p; U8 b[64]; };
inline std::vector<Saved> journal;
struct Extra { UP p; int counter; };
enum Entry : U8 { EntryHidden, EntryFree, EntryPaid };
struct Run {
    bool live{}, ready{}, off{};
    int a{-1}, cur{-1}; U32 seed{}, n{};
    U8 more{0xFF}, paidUsed{}, freeUsed{}; int freeDay{-1};
    U32 schoolMask{0xFFFFFFFFu};   //  魔法学派／祷告信仰 local player mask (rerolls shelf if it arrives/changes)
    std::uint64_t since{}, nextTry{};
    Extra extra[64]{}; U32 extraN{};
    UP rolled[256]{}; U32 rolledN{};
    U8 entry{0xFF}; bool asked{}, markOn{}; std::uint16_t couponMask{0xFFFF}; std::uint64_t askAt{};
    U8 wheel{0xFF};   // the 命运轮盘 rows shown (1) / hidden (0) / not yet set
    U8 couponHalf{0xFF};   // the 轮盘券 rows at half price (一掷千金) / own price / not yet set
    struct Forged { UP row; int orig; } forged[192]{}; U32 forgedN{};
    bool pending{}; U32 pSeed{}, pN{}; int pCur{-1}; U8 pPaid{}, pFreeUsed{}; int pFreeDay{-1};
    bool sellAsked{}; std::uint64_t sellAt{};   //  出售武器: kSellAsk raised at sellAt, not yet taken by the script
};
inline Run run{};
inline std::atomic<bool> abi{}, cwAbi{};
inline std::atomic<U8> on{}, freeLeft{}, paidLeft{};  // the hub API (relic page); on stays 0: 刷新商品 is in the merchant's list now
inline std::atomic<U32> seq{};

struct Look { U8 type, pad[3]; int id; UP row; };
inline UP RowPtr(int id) noexcept {
    Look o{};
    __try { Fn<void(__fastcall*)(Look*, char, int)>(LookupRva)(&o, 0, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return o.row;
}
inline bool Peek(UP p, U8* b, U32 n = 64) noexcept { __try { memcpy(b, reinterpret_cast<const void*>(p), n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
struct CwLook { int id, pad; UP row; U8 rest[16]; };
inline UP CwRow(int id) noexcept {
    if (!cwAbi.load() || id < 0) return 0;
    CwLook o{};
    __try { Fn<void(__fastcall*)(CwLook*, int)>(CwLookupRva)(&o, id); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return o.row;
}
inline bool Poke(UP p, U32 off, const void* v, U32 n) noexcept { __try { memcpy(reinterpret_cast<void*>(p + off), v, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
inline UP FlagMan() noexcept { return Read<UP>(imageBase + outpost::FlagManRva); }
// the game's flag writer: `width` bits from `flag` (8 = a sold counter)
inline bool WriteFlag(int flag, U32 width, U32 value) noexcept {
    if (flag <= 0) return true;
    const UP man = FlagMan(); if (!man) return false;
    struct Ctx { U8 one, pad[7]; const void* tag; } ctx{1, {}, "relic_shop"};
    U32 f = static_cast<U32>(flag);
    __try { Fn<void(__fastcall*)(UP, U32*, U32, U32, void*)>(FlagWriteRva)(man, &f, width, value, &ctx); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool ZeroCounter(int flag) noexcept { return WriteFlag(flag, 8, 0); }
inline bool FlagOn(int flag) noexcept {
    const UP man = FlagMan(); if (!man || !outpost::abi.load()) return false;
    __try { return outpost::On(man, flag); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline int ActiveSet(int& count) noexcept {
    count = 0; const UP man = FlagMan(); if (!man || !outpost::abi.load()) return -1;
    int a = -1;
    __try { for (int i = 0; i < kSets; ++i) if (outpost::On(man, kSetFlag + i)) { if (a < 0) a = i; ++count; } } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    return a;
}
inline void Scan() noexcept {
    scanned = true; scanOk = false;
    if (!abi.load() || !Read<UP>(imageBase + ParamMgrRva)) { Log("RELIC_SHOP_SCAN|skipped|abi=%u", unsigned(abi.load())); return; }
    U32 total = 0;
    for (int f = 0; f < 8; ++f) {
        fam[f].clear(); U32 sets = 0;
        for (int id = kFam[f].lo; id <= kFam[f].hi; ++id) {
            const UP p = RowPtr(id); if (!p) continue;
            U8 b[64]; if (!Peek(p, b)) continue;
            Row r{}; r.p = p; r.id = id;
            memcpy(&r.equip, b + 0x04, 4); memcpy(&r.value, b + 0x08, 4); memcpy(&r.stock, b + 0x10, 4); memcpy(&r.release, b + 0x14, 4);
            memcpy(&r.sell, b + 0x18, 2);
            r.type = b[0x1B]; r.set = static_cast<signed char>(r.release >= kSetFlag && r.release < kSetFlag + kSets ? r.release - kSetFlag : -1);
            if (r.type == 6) if (const wpn::Recipe* rc = FindRecipe(r.equip)) r.gold = wpn::kWeapons[rc->weapon].gold;
            memcpy(&r.group, b + 0x3C, 2);
            r.pot = r.type == 3 && IsPot(r.equip);
            r.loose = r.pot && r.set < 0 && r.release != kNever && kFam[f].kind <= 2;   // the fixed 火焰壶 row
            if (r.set >= 0) ++sets;
            fam[f].push_back(r);
        }
        total += static_cast<U32>(fam[f].size());
        entryRow[f] = relic_cat::kShopEntryRow[f] ? RowPtr(relic_cat::kShopEntryRow[f]) : 0;
        couponRow[f] = relic_cat::kShopCouponRow[f] ? RowPtr(relic_cat::kShopCouponRow[f]) : 0;
        wheelRow[f] = relic_cat::kShopWheelRow[f] ? RowPtr(relic_cat::kShopWheelRow[f]) : 0;
        for (int k = 0; k < 4; ++k) greaseRow[f][k] = relic_cat::kShopGreaseRow[f][k] ? RowPtr(relic_cat::kShopGreaseRow[f][k]) : 0;
        // the 火焰壶 row draws as often as an average pot of the family's sets (one row = one ticket there)
        U32 potRows = 0, kinds = 0, loose = 0; int seen[64]{};
        for (const Row& r : fam[f]) {
            loose += r.loose;
            if (!r.pot || r.set < 0) continue;
            ++potRows; bool k = false; for (U32 i = 0; i < kinds && !k; ++i) k = seen[i] == r.equip;
            if (!k && kinds < 64) seen[kinds++] = r.equip;
        }
        const std::uint16_t tickets = static_cast<std::uint16_t>(kinds ? (potRows + kinds / 2) / kinds : 1);
        for (Row& r : fam[f]) if (r.loose) r.tickets = tickets ? tickets : 1;
        Log("RELIC_SHOP_SCAN|family=%s|rows=%zu|set_rows=%u|entry=%u|coupon=%u|loose_pots=%u|pot_tickets=%u", kFam[f].name, fam[f].size(), sets, unsigned(entryRow[f] != 0), unsigned(couponRow[f] != 0), loose, unsigned(tickets));
    }
    // the lookup's type 0 must be ShopLineupParam: 20000 = the 普通 merchant's 腌龟颈肉 (Goods 1100, 1000 runes)
    const Row* probe = nullptr; for (const Row& r : fam[0]) if (r.id == 20000) probe = &r;
    scanOk = probe && probe->equip == 1100 && probe->value == 1000 && probe->type == 3 && total > 1000;
    // our rows must be the regulation's (goods, hidden): a package without them just has no 刷新商品 / 轮盘券
    for (int f = 0; f < 8; ++f) {
        U8 b[64]; int equip = 0, release = 0;
        if (entryRow[f] && (!Peek(entryRow[f], b) || (memcpy(&equip, b + 4, 4), memcpy(&release, b + 0x14, 4), equip != int(relic_cat::kShopRefreshGoods) || release != kNever))) entryRow[f] = 0;
        if (couponRow[f] && (!Peek(couponRow[f], b) || (memcpy(&equip, b + 4, 4), memcpy(&release, b + 0x14, 4), equip != int(relic_cat::kShopCouponGoods) || release != kNever))) couponRow[f] = 0;
        if (wheelRow[f] && (!Peek(wheelRow[f], b) || (memcpy(&equip, b + 4, 4), memcpy(&release, b + 0x14, 4), equip != int(::lottery_policy::TicketGoods) || release != kNever))) wheelRow[f] = 0;
        for (UP& p : greaseRow[f])
            if (p && (!Peek(p, b) || (memcpy(&equip, b + 4, 4), memcpy(&release, b + 0x14, 4), b[0x1B] != 3 || !IsGrease(equip) || release != kNever))) p = 0;
    }
    U32 greases = 0; for (const auto& F : greaseRow) for (const UP p : F) greases += p != 0;
    U32 wheels = 0; for (const UP p : wheelRow) wheels += p != 0;
    Log("RELIC_SHOP_SCAN|ok=%u|rows=%u|entry0=%u|coupon0=%u|grease=%u|wheel=%u", unsigned(scanOk), total, unsigned(entryRow[0] != 0), unsigned(couponRow[0] != 0), greases, wheels);
}
inline Saved* Kept(UP p) noexcept { for (auto& s : journal) if (s.p == p) return &s; return nullptr; }
inline void Keep(UP p) noexcept { if (Kept(p)) return; Saved s{}; s.p = p; if (Peek(p, s.b)) journal.push_back(s); }
inline void PutBackRow(const Saved& s) noexcept { Poke(s.p, 0x04, s.b + 0x04, 0x20); Poke(s.p, 0x28, s.b + 0x28, 0x10); }
// what a row sells (equip, price, material; stock .. value_Add; icon / names), not its counter or release flag
inline void CopyGoods(UP to, const U8* src) noexcept { Poke(to, 0x04, src + 0x04, 0x0C); Poke(to, 0x18, src + 0x18, 0x0C); Poke(to, 0x28, src + 0x28, 0x10); }
inline void SetRelease(UP p, int v) noexcept { Keep(p); Poke(p, 0x14, &v, 4); }
inline void UndoExtras() noexcept {
    for (U32 i = 0; i < run.extraN; ++i) if (const Saved* s = Kept(run.extra[i].p)) PutBackRow(*s);
    run.extraN = 0;
}
inline void UndoRolls() noexcept {
    for (U32 i = 0; i < run.rolledN; ++i) if (const Saved* s = Kept(run.rolled[i])) CopyGoods(s->p, s->b);
    run.rolledN = 0;
}
// the set rows of 'from' leave the shelf, those of 'to' take their place (both as release flags only)
inline U32 Swap(int from, int to) noexcept {
    U32 shown = 0;
    for (auto& F : fam) for (const Row& r : F) {
        if (r.set == from) SetRelease(r.p, from == run.a ? kNever : kSetFlag + from);
        else if (r.set == to) { SetRelease(r.p, kSetFlag + run.a); ++shown; }
    }
    return shown;
}
inline U32 ZeroSet(int set) noexcept {
    int done[256]{}; U32 n = 0;
    for (auto& F : fam) for (const Row& r : F) {
        if (r.set != set || r.stock <= 0) continue;
        bool seen = false; for (U32 i = 0; i < n && !seen; ++i) seen = done[i] == r.stock;
        if (seen || n >= 256) continue;
        done[n++] = r.stock; ZeroCounter(r.stock);
    }
    return n;
}
// our own counters: one 刷新商品 a list, 3 轮盘券 a shelf
inline void ZeroOwn() noexcept {
    ZeroCounter(relic_cat::kShopEntryCounter);
    for (const int c : relic_cat::kShopCouponCounter) ZeroCounter(c);
}
inline bool Shown(int f, const Row& r) noexcept { (void)f; return r.set < 0 ? r.release != kNever && !r.loose : r.set == run.cur; }
inline int LiveEquip(const Row& r) noexcept { return Read<int>(r.p + 0x04, r.equip); }
// once per merchant batch (轮盘券, 传说武器): the same batch and grade always draw the same; a higher grade keeps a hit
inline bool BatchDrawn(int f, std::uint64_t salt, U8 chance) noexcept {
    std::uint64_t x = ((static_cast<std::uint64_t>(run.seed) << 32) | run.n) ^ (salt * static_cast<std::uint64_t>(f + 1));
    x += 0x9E3779B97F4A7C15ull; x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull; x = (x ^ (x >> 27)) * 0x94D049BB133111EBull; x ^= x >> 31;
    return static_cast<U32>(x % 100u) < chance;
}
// a row of another set: weight sqrt(price) (多出售) or flat (真随机); 'unlimited' = only goods sold without a limit;
// gold: -1 any, 0 not 传说, 1 传说 only; 'loose' (真随机 goods): the hidden 火焰壶 row draws too (Row::tickets)
inline const Row* Pick(Rng& g, const std::vector<Row>& rows, Cat c, const std::vector<int>& taken, const std::vector<UP>& used,
                       bool weighted = true, bool unlimited = false, int gold = -1, bool loose = false) noexcept {
    double sum = 0; std::vector<std::pair<const Row*, double>> cand;
    for (const Row& r : rows) {
        if (r.set < 0 ? !(loose && r.loose) : (r.set == run.cur || r.set == run.a)) continue;
        if (CatOf(r.type) != c || r.equip <= 0) continue;
        if (unlimited && (r.stock > 0 && r.sell >= 0)) continue;
        if (gold >= 0 && r.gold != (gold == 1)) continue;
        if (std::find(taken.begin(), taken.end(), r.equip) != taken.end() || std::find(used.begin(), used.end(), r.p) != used.end()) continue;
        double w = (weighted ? std::sqrt(static_cast<double>(r.value > 0 ? r.value : 1)) : 1.0) * (r.loose ? r.tickets : 1);
        if (c == Weapon && run.schoolMask && run.schoolMask != 0xFFFFFFFFu && r.type == 6) {
            if (const wpn::Recipe* rc = FindRecipe(r.equip))
                if (school_odds::WeaponMatches(static_cast<U32>(wpn::kWeapons[rc->weapon].id), run.schoolMask))
                    w *= school_odds::kShopWeaponMult;
        }
        cand.push_back({&r, w}); sum += w;
    }
    if (cand.empty()) return nullptr;
    double x = (static_cast<double>(g.Next() % 1000000u) / 1000000.0) * sum;
    for (auto& [r, w] : cand) { if (x < w) return r; x -= w; }
    return cand.back().first;
}
// 真随机货物: the shown set's rows take random goods of their category from the family's other sets
inline void UndoForge() noexcept {
    for (U32 i = 0; i < run.forgedN; ++i) Poke(run.forged[i].row, 0x04, &run.forged[i].orig, 4);
    run.forgedN = 0;
}
inline void Forge() noexcept;
// 油脂栏位: each of the family's grease rows shows a different grease this batch, none the family already sells on its
// own (稀有村落／大空洞: 伤龙油脂); its own stream, so the goods and weapon draws stay as they were
inline void Grease() noexcept {
    const int release = kSetFlag + run.a;
    for (int f = 0; f < 8; ++f) {
        int pool[std::size(relic_cat::kShopGreaseGoods)]; int n = 0;
        for (const std::uint32_t gd : relic_cat::kShopGreaseGoods) {
            bool sold = false;
            for (const Row& r : fam[f]) sold = sold || (r.set < 0 && r.release != kNever && r.type == 3 && r.equip == static_cast<int>(gd));
            if (!sold) pool[n++] = static_cast<int>(gd);
        }
        Rng g; g.s = ((static_cast<std::uint64_t>(run.seed) << 32) | (run.n + 0x6E00u)) * 0x9E3779B97F4A7C15ull + 0x11u + static_cast<U32>(f);
        g.Next();
        int got[4]{}, k = 0;
        for (const UP p : greaseRow[f]) {
            if (!p || n <= 0) continue;
            const int i = g(n), equip = pool[i]; pool[i] = pool[--n];
            Keep(p); Poke(p, 0x04, &equip, 4); Poke(p, 0x14, &release, 4); got[k++] = equip;
        }
        if (k) Log("RELIC_SHOP_GREASE|family=%s|n=%u|goods=%d,%d,%d,%d", kFam[f].name, run.n, got[0], got[1], got[2], got[3]);
    }
}
//  壶: no pot among this batch's goods -> one goods row of the shown set sells one (a kind of the family's other sets
// or its 火焰壶, each kind alike; a consumables row with a counter first). Returns 1 = there was one, 2 = put in, 0 = none to put.
inline int EnsurePot(Rng& g, int f) noexcept {
    for (const Row& r : fam[f]) if (r.set == run.cur && CatOf(r.type) == Goods && IsPot(LiveEquip(r))) return 1;
    const Row* kind[64]; int nk = 0;
    for (const Row& r : fam[f]) {
        if (!r.pot || !(r.loose || (r.set >= 0 && r.set != run.cur && r.set != run.a))) continue;
        bool seen = false; for (int i = 0; i < nk && !seen; ++i) seen = kind[i]->equip == r.equip;
        if (!seen && nk < 64) kind[nk++] = &r;
    }
    const Row* at[32]; int na = 0;
    for (int pass = 0; pass < 3 && !na; ++pass)
        for (const Row& r : fam[f]) {
            if (r.set != run.cur || CatOf(r.type) != Goods || (pass < 2 && r.stock <= 0) || (pass == 0 && r.group % 100 != 10)) continue;
            if (na < 32) at[na++] = &r;
        }
    U8 b[64];
    const Row* src = nk ? kind[g(nk)] : nullptr; const Row* dst = na ? at[g(na)] : nullptr;
    if (!src || !dst || !Peek(src->p, b)) { Log("RELIC_SHOP_POT|family=%s|n=%u|kinds=%d|rows=%d|none", kFam[f].name, run.n, nk, na); return 0; }
    bool rolled = false; for (U32 i = 0; i < run.rolledN && !rolled; ++i) rolled = run.rolled[i] == dst->p;
    if (!rolled) { if (run.rolledN >= std::size(run.rolled)) return 0; run.rolled[run.rolledN++] = dst->p; }
    const int was = LiveEquip(*dst);
    Keep(dst->p); CopyGoods(dst->p, b);
    Log("RELIC_SHOP_POT|family=%s|n=%u|kinds=%d|rows=%d|row=%d|was=%d|equip=%d|price=%d", kFam[f].name, run.n, nk, na, dst->id, was, src->equip, src->value);
    return 2;
}
inline void Roll() noexcept {
    UndoForge(); UndoRolls();
    Rng g; g.s = ((static_cast<std::uint64_t>(run.seed) << 32) | (run.n + 0x7200u)) * 0x9E3779B97F4A7C15ull + 3;
    const U8 grade = run.more == 0xFF ? 0 : run.more > 6 ? 6 : run.more;
    for (int f = 0; f < 8; ++f) {
        std::vector<int> taken; std::vector<UP> used; U32 rows = 0, rolled = 0, gold = 0;
        for (const Row& r : fam[f]) if (r.set < 0 && r.release != kNever && !r.loose) taken.push_back(r.equip);
        for (const Row& r : fam[f]) if (r.loose) SetRelease(r.p, kNever);   // the 火焰壶 row is only a ticket now
        // 传说: this batch's one roll; on a hit, which of the set's limited weapon rows sells it
        int goldAt = -1, wi = 0;
        if (kFam[f].kind <= 2 && BatchDrawn(f, 0x601Dull, kGoldChance[grade])) {
            int n = 0;
            for (const Row& r : fam[f]) if (r.set == run.cur && CatOf(r.type) == Weapon && r.stock > 0) ++n;
            if (n) goldAt = static_cast<int>(g.Next() % static_cast<U32>(n));
        }
        for (const Row& r : fam[f]) {
            if (r.set != run.cur) continue;
            ++rows;
            const Cat c = CatOf(r.type);
            const Row* src = nullptr;
            if (c == Weapon && r.stock > 0 && wi++ == goldAt)
                if ((src = Pick(g, fam[wpn::kGoldFamily], Weapon, taken, used, false, false, 1))) ++gold;
            if (!src && c != Other) src = Pick(g, fam[f], c, taken, used, false, r.stock <= 0, -1, c == Goods);
            U8 b[64];
            if (!src || run.rolledN >= std::size(run.rolled) || !Peek(src->p, b)) { taken.push_back(r.equip); continue; }
            Keep(r.p); CopyGoods(r.p, b);
            run.rolled[run.rolledN++] = r.p; taken.push_back(src->equip); used.push_back(src->p); ++rolled;
        }
        const int pot = rows && kFam[f].kind <= 2 ? EnsurePot(g, f) : -1;
        if (rows) Log("RELIC_SHOP_ROLL|family=%s|set=%d|rows=%u|rolled=%u|gold=%u|grade=%u|pot=%d", kFam[f].name, run.cur, rows, rolled, gold, unsigned(grade), pot);
    }
    Grease();
    Forge();
}
inline void PickExtras(U8 grade) noexcept {
    UndoForge(); UndoExtras();
    const int n = grade > 6 ? kMaxEach : grade;   // 多出售消耗品／武器 1..6
    if (n <= 0) { Forge(); return; }
    Rng g; g.s = ((static_cast<std::uint64_t>(run.seed) << 32) | (run.n + 0x5100u)) * 0x9E3779B97F4A7C15ull + 1;
    const int release = kSetFlag + run.a;
    for (int f = 0; f < 8; ++f) {
        std::vector<int> taken; std::vector<UP> used;
        for (const Row& r : fam[f]) if (Shown(f, r)) taken.push_back(LiveEquip(r));   // rolled rows: what they sell now
        const U8 kind = kFam[f].kind;
        for (Cat c : {Goods, Weapon}) for (int k = 0; k < n; ++k) {
            const int counter = Counter(kind, c, k); if (!counter) break;
            const Row* r = Pick(g, fam[f], c, taken, used); if (!r) break;
            Keep(r->p); Poke(r->p, 0x10, &counter, 4); Poke(r->p, 0x14, &release, 4); ZeroCounter(counter);
            taken.push_back(r->equip); used.push_back(r->p);
            if (run.extraN < 64) run.extra[run.extraN++] = {r->p, counter};
            Log("RELIC_SHOP_EXTRA|family=%s|cat=%d|row=%d|equip=%d|price=%d|counter=%d", kFam[f].name, int(c), r->id, r->equip, r->value, counter);
        }
        // 普通 merchant: a talisman at V / VI (the goods of a 稀有 talisman row in one of its own spare goods rows)
        if (kind == 0 && kTalismanByGrade[grade > 6 ? 6 : grade]) {
            const int counter = Counter(0, Talisman, 0);
            const Row* t = Pick(g, fam[f == 0 ? 2 : 3], Talisman, taken, used);
            const Row* host = Pick(g, fam[f], Goods, taken, used);
            U8 src[64];
            if (t && host && Peek(t->p, src)) {
                Keep(host->p); CopyGoods(host->p, src);
                Poke(host->p, 0x10, &counter, 4); Poke(host->p, 0x14, &release, 4); ZeroCounter(counter);
                taken.push_back(t->equip); used.push_back(host->p);
                if (run.extraN < 64) run.extra[run.extraN++] = {host->p, counter};
                Log("RELIC_SHOP_EXTRA|family=%s|cat=talisman|row=%d|from=%d|equip=%d|price=%d|counter=%d", kFam[f].name, host->id, t->id, t->equip, t->value, counter);
            }
        }
    }
    Forge();
}
inline bool IsExtra(UP p) noexcept { for (U32 i = 0; i < run.extraN; ++i) if (run.extra[i].p == p) return true; return false; }
// a single-result table from a pool, by weight
inline int Draw(Rng& g, short pool) noexcept {
    if (pool < 0 || static_cast<size_t>(pool) >= std::size(wpn::kPools)) return -1;
    const wpn::Pool& p = wpn::kPools[pool];
    if (!p.count || p.total <= 0) return -1;
    int x = static_cast<int>(g.Next() % static_cast<U32>(p.total));
    for (U32 i = 0; i < p.count; ++i) { const wpn::Entry& e = wpn::kEntries[p.first + i]; if (x < e.weight) return e.table; x -= e.weight; }
    return wpn::kEntries[p.first + p.count - 1].table;
}
// the game keeps one affix per AttachEffectParam compatibilityId, so two
// slots of one group (1..3 / 4..6) drawing the same kind showed as one: a cursed blue weapon (curse + 2 positives) came out as
// curse + 1 positive in about 1 shelf in 6. A slot now draws only among the entries that clash with none drawn before it.
inline int AeCompat(int table) noexcept {
    size_t lo = 0, hi = std::size(wpn::kAeCompat);
    while (lo < hi) { const size_t m = (lo + hi) / 2; if (wpn::kAeCompat[m].table < table) lo = m + 1; else hi = m; }
    return lo < std::size(wpn::kAeCompat) && wpn::kAeCompat[lo].table == table ? wpn::kAeCompat[lo].compat : -1;
}
inline bool AeClash(int a, int b) noexcept {
    if (a <= 0 || b <= 0) return false;
    if (a == b) return true;
    const int c = AeCompat(a);
    return c != -1 && c == AeCompat(b);
}
inline bool AeClashAny(int t, const int* got, int n) noexcept { for (int q = 0; q < n; ++q) if (AeClash(t, got[q])) return true; return false; }
// Draw, leaving out the entries that clash with got[0..n); every entry clashing: plain Draw (as before
inline int DrawAe(Rng& g, short pool, const int* got, int n) noexcept {
    if (pool < 0 || static_cast<size_t>(pool) >= std::size(wpn::kPools)) return -1;
    const wpn::Pool& p = wpn::kPools[pool];
    if (!p.count || p.total <= 0) return -1;
    std::uint64_t total = 0;
    for (U32 i = 0; i < p.count; ++i) { const wpn::Entry& e = wpn::kEntries[p.first + i]; if (e.weight > 0 && !AeClashAny(e.table, got, n)) total += static_cast<U32>(e.weight); }
    if (!total) return Draw(g, pool);
    std::uint64_t x = g.Next() % total;
    for (U32 i = 0; i < p.count; ++i) {
        const wpn::Entry& e = wpn::kEntries[p.first + i];
        if (e.weight <= 0 || AeClashAny(e.table, got, n)) continue;
        if (x < static_cast<U32>(e.weight)) return e.table;
        x -= static_cast<U32>(e.weight);
    }
    return -1;
}
// the affix slots of a slot carrier row c (kCwSize bytes): no affix twice, no two of one compatibilityId, within 1..3 / 4..6
inline void DrawAffixes(Rng& g, const wpn::Recipe& rc, U8* c) noexcept {
    int got[6]{};
    for (int k = 0; k < 6; ++k) {
        if (rc.ae[k] < 0) { memcpy(&got[k], c + kAeOff[k], 4); continue; }   // kept: later slots avoid it too
        const int from = k < 3 ? 0 : 3;
        const int t = DrawAe(g, rc.ae[k], got + from, k - from);
        if (t > 0) { memcpy(c + kAeOff[k], &t, 4); got[k] = t; }
    }
}
//  魔法学派／祷告信仰: weighted spell draw for Forge (unchanged Draw when schoolMask == 0)
inline int DrawMagic(Rng& g, short pool, U32 schoolMask) noexcept {
    if (!schoolMask || schoolMask == 0xFFFFFFFFu) return Draw(g, pool);
    if (pool < 0 || static_cast<size_t>(pool) >= std::size(wpn::kPools)) return -1;
    const wpn::Pool& p = wpn::kPools[pool];
    if (!p.count || p.total <= 0) return -1;
    std::uint64_t total = 0;
    for (U32 i = 0; i < p.count; ++i) {
        const wpn::Entry& e = wpn::kEntries[p.first + i];
        const U32 mult = school_odds::ShopMagicTableMatches(e.table, schoolMask) ? school_odds::kShopMagicMult : 1u;
        total += static_cast<std::uint64_t>(e.weight) * mult;
    }
    if (!total) return -1;
    std::uint64_t x = g.Next() % total;
    for (U32 i = 0; i < p.count; ++i) {
        const wpn::Entry& e = wpn::kEntries[p.first + i];
        const U32 mult = school_odds::ShopMagicTableMatches(e.table, schoolMask) ? school_odds::kShopMagicMult : 1u;
        const std::uint64_t w = static_cast<std::uint64_t>(e.weight) * mult;
        if (x < w) return e.table;
        x -= w;
    }
    return wpn::kEntries[p.first + p.count - 1].table;
}
// 武器真随机: the shelf's weapon rows (set rows, 多出售) each get a slot carrier: the row's carrier copied, then 质变 / skill /
// affixes / spells drawn (each row its own stream, so 多出售 coming or going leaves the other rows as they were)
inline void Forge() noexcept {
    UndoForge();
    if (!cwAbi.load()) return;
    U32 made = 0, aff = 0, skipped = 0;
    for (int f = 0; f < 8; ++f) {
        U32 j = 0;
        for (const Row& r : fam[f]) {
            if (j >= wpn::kSlotCount[f]) break;
            if (r.set != run.cur && !IsExtra(r.p)) continue;
            U8 b[64]; if (!Peek(r.p, b) || b[0x1B] != 6) continue;
            int orig; memcpy(&orig, b + 4, 4);
            const wpn::Recipe* rc = FindRecipe(orig);
            const int slot = wpn::kSlotBase + static_cast<int>(wpn::kSlotStart[f] + j);
            const UP src = rc ? CwRow(orig) : 0, dst = rc ? CwRow(slot) : 0;
            U8 c[kCwSize];
            if (!src || !dst || !Peek(src, c, kCwSize)) { ++skipped; continue; }
            Rng g; g.s = ((static_cast<std::uint64_t>(run.seed) << 32) | (run.n * 0x10000u + static_cast<U32>(r.id))) * 0x9E3779B97F4A7C15ull + 0x4600;
            g.Next();
            const wpn::Weapon& w = wpn::kWeapons[rc->weapon];
            int n = 0;
            if (w.aff && static_cast<U32>(g(100)) < wpn::kAffinityChance) {
                int bits[32], k = 0;
                for (int i = 1; i < 32; ++i) if (w.aff >> i & 1u) bits[k++] = i;
                n = bits[g(k)];
            }
            const int target = w.id + 100 * n; memcpy(c + 4, &target, 4);
            if (n < 22 && w.sa[n] >= 0) { const int t = Draw(g, w.sa[n]); if (t > 0) memcpy(c + 8, &t, 4); }
            DrawAffixes(g, *rc, c);
            for (int k = 0; k < 2; ++k) if (rc->mg[k] >= 0) { const int t = DrawMagic(g, rc->mg[k], run.schoolMask); if (t > 0) memcpy(c + kMgOff[k], &t, 4); }
            if (!Poke(dst, 0, c, kCwSize)) { ++skipped; continue; }
            Keep(r.p); Poke(r.p, 0x04, &slot, 4);
            if (run.forgedN < std::size(run.forged)) run.forged[run.forgedN++] = {r.p, orig};
            ++j; ++made; aff += n != 0;
        }
    }
    Log("RELIC_SHOP_FORGE|n=%u|weapons=%u|affinity=%u|skipped=%u", run.n, made, aff, skipped);
}
inline int NextSet(int step) noexcept {
    Rng g; g.s = ((static_cast<std::uint64_t>(run.seed) << 32) | static_cast<U32>(step)) * 0xD1B54A32D192ED03ull + 7;
    for (int t = 0; t < 64; ++t) { const int b = static_cast<int>(g.Next() % kSets); if (b != run.cur && b != run.a) return b; }
    return (run.cur + 1 + (run.cur + 1 == run.a)) % kSets;
}
inline int FreeLeft(U8 freeGrade) noexcept { const int free = kFreeByGrade[freeGrade > 6 ? 6 : freeGrade] - run.freeUsed; return free > 0 ? free : 0; }
inline void Publish(U8 freeGrade) noexcept { freeLeft = static_cast<U8>(FreeLeft(freeGrade)); paidLeft = run.paidUsed ? 0 : 1; on = 0; }
// 轮盘券 on this shelf of family f: one fixed draw per (run, refresh, family), so a higher grade only adds shelves
inline bool CouponDrawn(int f, U8 grade) noexcept { return BatchDrawn(f, 0xC0FFEEull, kCouponChance[grade > 6 ? 6 : grade]); }
// our rows: 刷新商品 (free / 10,000 / gone) and 轮盘券 (CouponDrawn). Not while a bought 刷新商品 waits for its list to
// close: the open list keeps what it showed.
inline void SyncRows(U8 freeGrade) noexcept {
    if (!run.ready || run.asked) return;
    const U8 entry = FreeLeft(freeGrade) ? EntryFree : !run.paidUsed ? EntryPaid : EntryHidden;
    if (entry != run.entry) {
        const int release = entry == EntryHidden ? kNever : kSetFlag + run.a, value = entry == EntryPaid ? kPaid : 0;
        for (const UP p : entryRow) if (p) { SetRelease(p, release); Poke(p, 0x08, &value, 4); }
        Log("RELIC_SHOP_ENTRY|%s|free_left=%d|paid_used=%u", entry == EntryFree ? "free" : entry == EntryPaid ? "paid" : "gone", FreeLeft(freeGrade), unsigned(run.paidUsed));
        run.entry = entry;
    }
    const U8 grade = run.more == 0xFF ? 0 : run.more;
    std::uint16_t mask = 0;
    for (int f = 0; f < 8; ++f) if (couponRow[f] && CouponDrawn(f, grade)) mask |= static_cast<std::uint16_t>(1u << f);
    if (mask != run.couponMask) {
        for (int f = 0; f < 8; ++f) if (couponRow[f]) SetRelease(couponRow[f], (mask >> f & 1) ? kSetFlag + run.a : kNever);
        Log("RELIC_SHOP_COUPON_ROWS|n=%u|grade=%u|chance=%u|mask=0x%02X", run.n, unsigned(grade), unsigned(kCouponChance[grade > 6 ? 6 : grade]), unsigned(mask));
        run.couponMask = mask;
    }
    const U8 wheel = eng::on.load(std::memory_order_acquire) && eng::cur.e == eng::Gamble ? 1 : 0;
    if (wheel != run.wheel) {
        U32 n = 0; for (const UP p : wheelRow) if (p) { SetRelease(p, wheel ? kSetFlag + run.a : kNever); ++n; }
        Log("RELIC_SHOP_WHEEL_ROWS|shown=%u|rows=%u", unsigned(wheel), n);
        run.wheel = wheel;
    }
    // 一掷千金 also sells the 轮盘券 at half its row price (「商店售卖的轮盘券半价」), rounded up; the shop 调律
    // (ShopPriceHook) still comes off that. The journal holds the row's own price and Off puts it back.
    if (wheel != run.couponHalf) {
        U32 n = 0; int price = 0;
        for (const UP p : couponRow) {
            if (!p) continue;
            Keep(p); const Saved* s = Kept(p); if (!s) continue;
            memcpy(&price, s->b + 0x08, 4);
            if (wheel) price = (price + 1) / 2;
            Poke(p, 0x08, &price, 4); ++n;
        }
        Log("RELIC_SHOP_COUPON_PRICE|half=%u|rows=%u|price=%d", unsigned(wheel), n, price);
        run.couponHalf = wheel;
    }
}
// the relic page's old 刷新商品 button: gone (the hub API keeps the op, it answers 'nothing left')
inline int32_t Ask(UP) noexcept { return -3; }
inline void Prepare() noexcept {
    abi = ExactGuard(LookupRva, LookupBytes, sizeof LookupBytes) && ExactGuard(FlagWriteRva, FlagWriteBytes, sizeof FlagWriteBytes);
    cwAbi = ExactGuard(CwLookupRva, CwLookupBytes, sizeof CwLookupBytes);
    Log("RELIC_SHOP_PREPARE|abi=%u|flag_read=%u|custom_weapon=%u", unsigned(abi.load()), unsigned(outpost::abi.load()), unsigned(cwAbi.load()));
}
inline void Off() noexcept {
    const size_t rows = journal.size();
    for (const Saved& s : journal) PutBackRow(s);
    journal.clear();
    if (run.asked) { WriteFlag(relic_cat::kShopFlagAsk, 1, 0); WriteFlag(relic_cat::kShopFlagClosed, 1, 0); }
    if (run.sellAsked) WriteFlag(kSellAsk, 1, 0);
    if (run.live) Log("RELIC_SHOP_END|refreshes=%u|paid=%u|rows_put_back=%zu", run.n, unsigned(run.paidUsed), rows);
    run = Run{}; on = 0; freeLeft = 0; paidLeft = 0;
}
inline void Start(std::uint64_t now) noexcept {
    Off();
    run.live = true; run.since = now; run.nextTry = 0;
    if (abi.load()) WriteFlag(kSellAsk, 1, 0);   // 出售武器: never a flag left from a run that ended without the hub
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&run.seed), sizeof run.seed, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 || !run.seed) run.seed = static_cast<U32>(now * 2654435761u) | 1u;
}
inline void Refresh(bool zero) noexcept {
    UndoForge(); UndoExtras(); UndoRolls();
    const int b = NextSet(static_cast<int>(run.n) + 1);
    const U32 shown = Swap(run.cur, b);
    const int from = run.cur; run.cur = b; ++run.n;
    const U32 counters = zero ? ZeroSet(b) : 0;
    if (zero) ZeroOwn();
    Roll();
    PickExtras(run.more == 0xFF ? 0 : run.more);
    seq.fetch_add(1);
    Log("RELIC_SHOP_REFRESH|n=%u|from=%d|to=%d|rows_shown=%u|counters_zeroed=%u|rolled=%u|extras=%u|free_used=%u|paid=%u", run.n, from, b, shown, counters, run.rolledN, run.extraN, unsigned(run.freeUsed), unsigned(run.paidUsed));
}
// 刷新商品 bought: the goods come off at once; the refresh waits for the list to close (the merchant's script says so)
inline void Bought(UP data, U8 freeGrade, std::uint64_t now) noexcept {
    const int have = data ? ::Count(data, relic_cat::kShopRefreshGoods) : -1;
    if (have > 0) {
        int taken = 0; for (int i = 0; i < have && i < 8; ++i) taken += ::ChangeOne(data, relic_cat::kShopRefreshGoods) ? 1 : 0;
        if (!run.asked && run.ready && (run.entry == EntryFree || run.entry == EntryPaid)) {
            if (run.entry == EntryFree) ++run.freeUsed; else run.paidUsed = 1;   // the list already took the price
            run.asked = true; run.askAt = now;
            const bool flag = WriteFlag(relic_cat::kShopFlagAsk, 1, 1);
            Log("RELIC_SHOP_REFRESH_BOUGHT|%s|taken=%d|flag=%u|free_used=%u", run.entry == EntryFree ? "free" : "paid", taken, unsigned(flag), unsigned(run.freeUsed));
        } else Log("RELIC_SHOP_REFRESH_GOODS_DROPPED|have=%d|asked=%u|entry=%u", have, unsigned(run.asked), unsigned(run.entry));
    }
    if (!run.asked) return;
    const bool closed = FlagOn(relic_cat::kShopFlagClosed);
    if (!closed && now - run.askAt < kAskFallbackMs) return;
    Refresh(true);
    run.asked = false; SyncRows(freeGrade);
    WriteFlag(relic_cat::kShopFlagClosed, 1, 0); WriteFlag(relic_cat::kShopFlagAsk, 1, 0);   // the script opens the list again
    Log("RELIC_SHOP_REFRESH_DONE|by=%s|after_ms=%llu", closed ? "list_closed" : "timeout", static_cast<unsigned long long>(now - run.askAt));
}
// 出售武器 bought: the goods come off at once and kSellAsk goes up for the merchant's script (it clears the flag as it opens the
// sale menu). Several at once (a held one from an old Core) still ask once.
inline void SellRow(UP data, std::uint64_t now) noexcept {
    const int have = data ? ::Count(data, kSellGoods) : -1;
    if (have > 0) {
        int taken = 0; for (int i = 0; i < have && i < 8; ++i) taken += ::ChangeOne(data, kSellGoods) ? 1 : 0;
        const bool flag = abi.load() && WriteFlag(kSellAsk, 1, 1);
        run.sellAsked = flag; run.sellAt = now;
        Log("RELIC_SHOP_SELL_BOUGHT|have=%d|taken=%d|flag=%u", have, taken, unsigned(flag));
        return;
    }
    if (!run.sellAsked) return;
    if (!FlagOn(kSellAsk)) { run.sellAsked = false; Log("RELIC_SHOP_SELL_OPENED|after_ms=%llu", static_cast<unsigned long long>(now - run.sellAt)); return; }
    if (now - run.sellAt < kSellAskMs) return;
    WriteFlag(kSellAsk, 1, 0); run.sellAsked = false;
    Log("RELIC_SHOP_SELL_EXPIRED|after_ms=%llu", static_cast<unsigned long long>(now - run.sellAt));
}
inline void Tick(UP chr, UP data, U8 moreGrade, U8 freeGrade, U32 schoolMask, int day, std::uint64_t now) noexcept {
    if (!run.live) return;
    // 轮盘券: works whatever the shelves do
    if (chr) { const bool m = Has(chr, relic_cat::kShopCouponMark); if (m && !run.markOn) { ::lottery::Coupon(); Log("RELIC_SHOP_COUPON_USED"); } run.markOn = m; }
    SellRow(data, now);   // 出售武器: works whatever the shelves do
    if (run.off) return;
    if (!run.ready) {
        if (now < run.nextTry) return; run.nextTry = now + 1000;
        if (!abi.load()) { run.off = true; Log("RELIC_SHOP_OFF|abi"); return; }
        int count = 0; const int a = ActiveSet(count);
        if (a < 0) { if (now - run.since > 60000) { run.off = true; Log("RELIC_SHOP_OFF|no_active_set"); } return; }
        if (!scanned) Scan();
        if (!scanOk) { run.off = true; Log("RELIC_SHOP_OFF|scan"); return; }
        run.a = run.cur = a; run.ready = true;
        Log("RELIC_SHOP_START|set=%d|sets_on=%d|more=%u|free_grade=%u", a, count, unsigned(moreGrade), unsigned(freeGrade));
        const bool back = run.pending;
        if (run.pending) {   // came back into the run: the same shelf again (counters as the game kept them)
            run.pending = false; run.seed = run.pSeed; run.paidUsed = run.pPaid; run.freeUsed = run.pFreeUsed; run.freeDay = run.pFreeDay;
            if (run.pCur >= 0 && run.pCur != run.a && run.pCur < kSets) { Swap(run.a, run.pCur); run.cur = run.pCur; }
            run.n = run.pN;
            Log("RELIC_SHOP_RESTORED|n=%u|set=%d", run.n, run.cur);
        }
        if (!back) ZeroOwn();
        WriteFlag(relic_cat::kShopFlagAsk, 1, 0); WriteFlag(relic_cat::kShopFlagClosed, 1, 0);
        run.more = moreGrade;   // the shelf's 传说 chance reads it
        run.schoolMask = schoolMask;
        Roll(); PickExtras(moreGrade);
        Log("RELIC_SHOP_MORE|grade=%u|school_mask=0x%06x|extras=%u", unsigned(moreGrade), schoolMask, run.extraN);
    }
    // a grade or school pick that comes later (or changes) makes the shelf again
    if (moreGrade != run.more || schoolMask != run.schoolMask) { run.more = moreGrade; run.schoolMask = schoolMask; UndoForge(); UndoExtras(); Roll(); PickExtras(moreGrade); Log("RELIC_SHOP_MORE|grade=%u|school_mask=0x%06x|extras=%u|rerolled=1", unsigned(moreGrade), schoolMask, run.extraN); }
    if (day > 0 && day != run.freeDay) { run.freeDay = day; run.freeUsed = 0; }
    Bought(data, freeGrade, now);
    SyncRows(freeGrade);
    Publish(freeGrade);
}
// runsave: what a restarted game needs to show the same shelf
struct Keepsake { U32 seed, n; int cur; U8 paid, freeUsed; int freeDay; };
inline Keepsake Note() noexcept { return {run.seed, run.n, run.cur, run.paidUsed, run.freeUsed, run.freeDay}; }
inline void Restore(const Keepsake& k) noexcept {
    if (!run.live) return;
    if (run.ready) {
        run.seed = k.seed; run.paidUsed = k.paid; run.freeUsed = k.freeUsed; run.freeDay = k.freeDay;
        UndoForge(); UndoExtras(); UndoRolls();
        if (k.cur >= 0 && k.cur < kSets && k.cur != run.cur) { Swap(run.cur, k.cur); run.cur = k.cur; }
        run.n = k.n; Roll(); PickExtras(run.more == 0xFF ? 0 : run.more);
        Log("RELIC_SHOP_RESTORED|n=%u|set=%d|late=1", run.n, run.cur);
        return;
    }
    run.pending = true; run.pSeed = k.seed; run.pN = k.n; run.pCur = k.cur; run.pPaid = k.paid; run.pFreeUsed = k.freeUsed; run.pFreeDay = k.freeDay;
}
//  self-test (LocalRewardForge.cpp main): the compatibilityId table and DrawAffixes
inline int AeFixtures() noexcept {
    auto fail = [](const char* m, int v) { printf("SHOP_AE_FIXTURE_FAIL|%s|%d\n", m, v); return 1; };
    for (size_t i = 1; i < std::size(wpn::kAeCompat); ++i)
        if (wpn::kAeCompat[i - 1].table >= wpn::kAeCompat[i].table) return fail("sorted", wpn::kAeCompat[i].table);
    if (AeCompat(930710001) != 401000 || AeCompat(1) != -1 || !AeClash(930710000, 930710001) || AeClash(930710001, -1) ||
        AeClash(0, 0) || !AeClash(7, 7)) return fail("lookup", 0);
    auto blank = [](U8* c) { memset(c, 0, kCwSize); const int none = -1; for (const U32 o : kAeOff) memcpy(c + o, &none, 4); };
    auto at = [](const U8* c, int k) { int t; memcpy(&t, c + kAeOff[k], 4); return t; };
    // 人偶兵弯刀's deep carrier (curse + 2 positives in 4..6, the user's screenshot): the positives shared a compatibilityId on
    // about 1 shelf in 6 with the old draw (8 tries against exact repeats only); none now
    const wpn::Recipe* rc = FindRecipe(930600379);
    if (!rc || rc->ae[4] < 0 || rc->ae[5] < 0) return fail("recipe", 930600379);
    int oldClash = 0;
    for (U32 s = 1; s <= 10000; ++s) {
        Rng g; g.s = s * 0x9E3779B97F4A7C15ull + 1; g.Next();
        int got[6]{};
        for (int k = 3; k < 6; ++k) {
            int t = -1;
            for (int tries = 0; tries < 8; ++tries) {
                t = Draw(g, rc->ae[k]); bool dup = false;
                for (int q = 3; q < k; ++q) dup = dup || got[q] == t;
                if (!dup) break;
            }
            got[k] = t;
        }
        oldClash += AeClash(got[4], got[5]) || AeClash(got[3], got[4]) || AeClash(got[3], got[5]);
    }
    if (oldClash < 1000 || oldClash > 2500) return fail("old_clash_rate", oldClash);   // 16 % expected
    for (U32 s = 1; s <= 10000; ++s) {
        Rng g; g.s = s * 0x9E3779B97F4A7C15ull + 1; g.Next();
        U8 c[kCwSize]; blank(c); DrawAffixes(g, *rc, c);
        if (at(c, 3) <= 0 || at(c, 4) <= 0 || at(c, 5) <= 0) return fail("scimitar_empty", static_cast<int>(s));
        if (AeClash(at(c, 4), at(c, 5)) || AeClash(at(c, 3), at(c, 4)) || AeClash(at(c, 3), at(c, 5))) return fail("scimitar_clash", static_cast<int>(s));
    }
    // every recipe: a clash only where the pool holds nothing else
    for (const wpn::Recipe& r : wpn::kRecipes) {
        for (U32 s = 1; s <= 4; ++s) {
            Rng g; g.s = (static_cast<std::uint64_t>(r.carrier) << 8 | s) * 0x9E3779B97F4A7C15ull + 1; g.Next();
            U8 c[kCwSize]; blank(c); DrawAffixes(g, r, c);
            for (int k = 0; k < 6; ++k) {
                if (r.ae[k] < 0) continue;
                const int from = k < 3 ? 0 : 3, t = at(c, k);
                int prev[3]{}; for (int q = from; q < k; ++q) prev[q - from] = at(c, q);
                if (t <= 0) return fail("empty", r.carrier);
                if (!AeClashAny(t, prev, k - from)) continue;
                const wpn::Pool& p = wpn::kPools[r.ae[k]];
                for (U32 i = 0; i < p.count; ++i) {
                    const wpn::Entry& e = wpn::kEntries[p.first + i];
                    if (e.weight > 0 && !AeClashAny(e.table, prev, k - from)) return fail("avoidable_clash", r.carrier);
                }
            }
        }
    }
    printf("SHOP_AE_FIXTURE_PASS|compat=%u|old_clash=%d/10000\n", static_cast<unsigned>(std::size(wpn::kAeCompat)), oldClash);
    return 0;
}
} // namespace shop
