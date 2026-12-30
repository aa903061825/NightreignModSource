#pragma once
// 局内卖武器 (→;
//金色). Looking at a weapon orb on the ground, the native 「使用」 line of the
// pickup prompt reads 卖出 (金色: 确认卖出 after the first press, 3 s); its key (keyboard 直接使用道具, H by default) sells.
// Static RE, exe 0x69E0DC2A:
//  HUD 0x1407C67E0 builds the prompt lines; the 「使用」 line (ActionButtonText 2500 via 0x1407AA280) shows when
//   0x140572B90(orbs, id) says the orb is a usable good. The action-button candidate list (0x140B8E3F0) sets candidate
//   bit 0x40 from the same predicate (two calls); with it the use key (0x140F716C0) sets action manager +0xAB, and the
//   orb trigger 0x1405CA0B0 then calls the orb pick 0x140575490(orbs, id, 0x31). The pick takes a mode: the host /
//   offline grants at once (0x14057CA60), a client keeps {id, mode} in orbs+0x468 until the host's reply and grants with
//   it (0x14057E9E9). In the grant a mode >= 0 goes to 0x14057A470, so a pick with kSellMode lands in GrantHook on
//   every machine layout, after the native removal of the orb for everyone.
// Hooks (call sites, near page relays): HUD predicate + its text, the two candidate predicates, the use pick, the
// mode grant. A weapon orb = one entry (+0x20 == 1), item category 0 (+0x28), no choice bits 0x180 at +0xCA.
// (the rune count did not move): a bare write to
// PlayerGameData+0x6C leaves the HUD rune counter alone. The native rune recovery from an orb (0x1405CDA50) writes
// +0x6C the same way and then queues the gain for the HUD: 0x140B2D7B0([0x143C17248]+0x10, amount, 1, 0); we do the
// same. The relic sale sound went through menu slot 2, which is silent in the field; in-field FE sounds (遠見台発見,
// 解析カメラ) use slot 4.
//Effect: SpEffect 1268110 = clone of 7036501 (rune relic payout, vfx 8031900 -> sfx
// 334480) with soul 0, put on the seller after the sale; net-synced, so teammates see it too.
// the ground sale only works while the relic line 任务：流浪商人 is
// on (relic_sys::items::merchantQuest); everyone sells at the merchants instead (MerchantSell.h). The runes every sale brings in
// count for the quest (merchantRunes) and the price takes +50 / +100 / +175 / +225 / +275 % at 40000 / 70000 / 110000 / 160000 / 220000 (relic_sys::items::MerchantPrice).
// every weapon
// asked for the second press (gold only again since, below), and the price counts the smithing level +N = item id % 100 (the row
// lookup drops it; ReinforceParamWeapon: 白 +3, 蓝 +2, 紫 +1, 金 +0, each level the attack of the next rarity): the price of
// the rarity it reaches (白+1 = 蓝, 白+2 = 紫, 白+3 / 蓝+2 / 紫+1 = 金).
// The sale price is one fifth of the shop price. For +N items, take the midpoint between their base
// rarity's price and the price at the upgraded rarity (白+1 1400, 白+2 4600, 白+3 10200, 蓝+1 5200, 蓝+2 10800,
// 紫+1 14000); the quest has five stages (RelicItems.inc).
//  only 金 asks for the second press again (by its own rarity,
// not the +N price), as before v6; the others sell on the first press.
//  (;
// survey merchant-split-2612, 8153 answers: 50.6 % for the even split). With teammates and the room's 防误卖 on, 卖出 on a weapon of its
// rarity or above only starts the sale: the weapon stays on the ground, marked by an effect, for the room's seconds, and then sells (SaleTick).
// Anybody picking it up calls the sale off, and so does a teammate's pin; a teammate's 放行 sells it at once. This holds for the seller's
// own drops too, so picking up a weapon and dropping it again gains nothing; the  /  lock (no sale and no pickup in the first
// seconds after a drop) is gone. Alone, with 防误卖 off, or below its rarity: sold on the press, as before.
// The runes of every sale on the ground are split evenly between the players of the room (GrantHook, message 26); the quest counts the
// whole sale.
// players everybody has an even share and each 流浪商人 kCarrierPct more of that share, made on top (Split). A sale at a merchant
// (MerchantSell.h) is split the same way, by anyone, once somebody in the room carries the line; if nobody does the seller has it all.
//  the quest's progress is the room's, so a teammate without the line sells at a
// merchant for the carrier's price. Every sale made with teammates goes out in message 26, with a share of 0 when it is not split (older
// Cores skip those); each machine counts it once. The message also carries the sender's progress in thousands (every goal is a
// whole number of them), for whoever came back late or missed a sale: taken only when still ahead of ours after kAheadMs.
// Insert 0x14057D186 stamps local and received orbs. Pins use the player number and the full orb id (+78), not the pending request id
namespace beast_ride { bool PromptLine(int id) noexcept; const wchar_t* PromptText(int id) noexcept; }   // BeastRide.inc: the prompt 坐到背上
namespace weapon_sell {
inline constexpr U32 kSellText = 120120, kConfirmText = 98988601;
inline constexpr U32 kHeldText = 98988611, kAllowText = 98988613, kSellingText = 98988614;   // CL_MenuText_dlc01 已锁定 / 放行 / 即将卖出
inline constexpr U32 kSaleFx = 98988620;                              // FXR on a waiting weapon: a gold light pillar (vanilla 803190, recoloured and denser; fx/pillar.mjs)
inline constexpr U8 kSaleType = 26, kSaleFormat = 0xB1;
inline constexpr int kMaxTotal = 200000;                              // a teammate's sale above this is no sale (金 at +275 % = 73500)
inline constexpr U8 kPeerType = 13, kGuardFormat = 0xA1;
inline constexpr ULONGLONG kPeerEveryMs = 2000, kPeerStaleMs = 10000;
inline constexpr ULONGLONG kAheadMs = kPeerStaleMs + 2000;            // no payment of a sale is repeated that long
inline constexpr int kCarrierPct = 20;                                // a carrier's extra, of an even share
inline constexpr UP InsertRva = 0x5803C0;
inline constexpr UP PinManRva = 0x3C17BE0, PlayerNoRva = 0xB83220;
inline constexpr UP InsRelay = 0xFDA0, InsEnd = 0xFDB0;              // near page after merchant-sell (..0xFDA0), checked zero
inline constexpr UP LineRelay = 0xFDB0, LineEnd = 0xFDC0;            // near page after InsRelay (..0xFDB0), checked zero
inline constexpr UP OrbManRva = 0x3C10B68;
inline constexpr int kPrice[4] = {800, 2000, 8400, 19600};         // 白 蓝 紫 金 = shop 4000 / 10000 / 42000 / 98000 / 5 (/ 4 before)
inline constexpr int kGold = 3, kSellMode = 0x5E110001;             // pick mode no native caller uses (native: -1, 0x31, slots)
inline constexpr std::uint64_t kArmMs = 3000;
inline constexpr UP Relay = 0xFD20, Stride = 0x10, End = 0xFD80;    // near page after ObjectChoiceSplit (..0xFD20), checked zero

struct Site { UP rva; U8 b[5]; };
inline constexpr Site kHudUse{0x7C7709, {0xE8, 0x82, 0xB4, 0xDA, 0xFF}}, kHudText{0x7C7723, {0xE8, 0x58, 0x2B, 0xFE, 0xFF}},
                      kCand1{0xB8E559, {0xE8, 0x32, 0x46, 0x9E, 0xFF}}, kCand2{0xB8E6E5, {0xE8, 0xA6, 0x44, 0x9E, 0xFF}},
                      kUsePick{0x5CA18F, {0xE8, 0xFC, 0xB2, 0xFA, 0xFF}}, kGrant{0x57CB18, {0xE8, 0x53, 0xD9, 0xFF, 0xFF}};
inline constexpr UP UsableRva = 0x572B90, FindRva = 0x582680, PickRva = 0x575490, GrantModeRva = 0x57A470, GrantAddRva = 0x57A0F0,
                    AbTextRva = 0x7AA280, KgTextRva = 0x7AC4E0, MenuTextRva = 0x7AC800, WeaponRowRva = 0xEA7FC0,
                    WeaponWrapRva = 0xEA9A60, SoundRva = 0x870290, SellSoundRva = 0x2C4A6A8,
                    RuneHudRva = 0x3C17248, RuneNotifyRva = 0xB2D7B0;   // HUD rune gain queue (global, +0x10) and its push
inline constexpr int kSoundSlot = 4, kRuneGainType = 1;               // in-field FE sound slot; HUD gain type of the orb rune recovery
inline constexpr U32 kSellEffect = 1268110;                            // SpEffect: the rune relic payout effect only (regulation, this task)
struct Guard { UP rva; U8 b[16]; std::size_t n; };
inline constexpr Guard kGuards[] = {
    {UsableRva, {0x48, 0x83, 0xEC, 0x38, 0xE8, 0xE7, 0xFA, 0x00, 0x00, 0x48, 0x85, 0xC0, 0x74, 0x65, 0x80, 0x78}, 16},
    {FindRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x48, 0x8B, 0xEC, 0x48}, 16},
    {PickRva, {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x55}, 16},
    {GrantModeRva, {0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}, 16},
    {GrantAddRva, {0x4C, 0x89, 0x4C, 0x24, 0x20, 0x44, 0x88, 0x44, 0x24, 0x18, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x55}, 16},
    {AbTextRva, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B, 0xD9, 0xC7, 0x44, 0x24}, 16},
    {KgTextRva, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9, 0xC7, 0x44, 0x24}, 16},
    {MenuTextRva, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9, 0xC7, 0x44, 0x24}, 16},
    {WeaponRowRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48}, 16},
    {WeaponWrapRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}, 16},
    {SoundRva, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x11, 0x48, 0x8B, 0xD9, 0x85, 0xD2, 0x78, 0x79, 0x8B}, 16},
    {RuneNotifyRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50}, 16},
    {0x5CDAF9, {0x48, 0x8B, 0x0D, 0x48, 0x97, 0x64, 0x03}, 7},   // rune recovery: mov rcx,[RuneHudRva]
    {0x5CDB39, {0x48, 0x8B, 0x49, 0x10, 0x45, 0x8D, 0x41, 0x01, 0xE8, 0x6A, 0xFC, 0x55, 0x00}, 13},   // +0x10, type 1, call RuneNotify
};
// Record insert and the native pin list. Never call the new ABI on a guard miss.
inline constexpr Site kInsert{0x57D186, {0xE8, 0x35, 0x32, 0x00, 0x00}};
inline constexpr Guard kOwnGuards[] = {
    {InsertRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x20, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83}, 16},
    {0x5826E0, {0x48, 0x8D, 0x4F, 0x78, 0x48, 0x8D, 0x55, 0x30}, 8},                                  // Find: the id at node+0x78
    {0x7C7521, {0x48, 0x8B, 0x0D, 0xB8, 0x06, 0x45, 0x03}, 7},   // HUD: mov rcx,[CSPinMan]
    {PlayerNoRva, {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x7D, 0xBE, 0x08, 0x03}, 11},
    {0xB9FE25, {0x48, 0x8B, 0x43, 0x10, 0x44, 0x38, 0x38, 0x75, 0x33, 0x8B, 0x40, 0x1C}, 12},   // record, type, orb id
    {0xB9FC40, {0x4C, 0x8B, 0x73, 0x10, 0xE8, 0xD7, 0x35, 0xFE, 0xFF, 0x66, 0x41, 0x3B, 0x46, 0x02}, 14},   // local vs pin+2
};

// The prompt's first line (队友骑大狗), and the orb manager the waiting sales use.
inline constexpr Site kHudMain{0x7C6AF5, {0xE8, 0x86, 0x37, 0xFE, 0xFF}};
inline constexpr Guard kLineGuard{0x7C6AED, {0x41, 0x8B, 0xD7, 0x48, 0x8D, 0x4C, 0x24, 0x40}, 8};   // edx = text, rcx = out
inline constexpr Guard kOrbManGuard{0x5CA0EA, {0x48, 0x8B, 0x0D, 0x77, 0x6A, 0x64, 0x03}, 7};      // the orb trigger: mov rcx,[OrbManRva]
static_assert(OrbManRva == 0x5CA0EA + 7 + 0x03646A77);

//a sale pays through the game's own rune credit, as kill runes do.
// 0x1402098C0(PlayerGameData, delta) clamps and writes +0x6C; a gain also goes to +0x70 / +0x110 and, while +0x710 is set, to
// the run result's runes earned (0x140212580([GameDataMan]+0x40, gain): +0x98), which the result screen and the 战绩 read.
// Optional: a guard miss keeps the bare write (sales not counted there).
inline constexpr UP CreditRva = 0x2098C0;
inline constexpr Guard kCreditGuards[] = {
    {CreditRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x79, 0x6C, 0x48, 0x8B, 0xD9}, 16},
    {0x2098EC, {0x44, 0x89, 0x41, 0x6C, 0x41, 0x8B, 0xC0, 0x41, 0x8B, 0xC8, 0x2B, 0xCF, 0x85, 0xC9, 0x7E, 0x62}, 16},   // write +0x6C; gain = new - old
    {0x209931, {0x80, 0xBB, 0x10, 0x07, 0x00, 0x00, 0x00}, 7},                                                        // cmp byte [rbx+0x710],0
    {0x209940, {0x48, 0x8B, 0x05, 0x89, 0xDF, 0x9F, 0x03, 0x48, 0x8B, 0x48, 0x40}, 11},                                // [GameDataMan]+0x40
};
std::atomic<bool> on{}, creditOn{}, saleOn{}, lineOn{};   // saleOn: the wait; lineOn: HudMainHook is in (BeastRide.inc asks)
std::atomic<U32> lines{}, seen{}, sold{};
std::atomic<U32> armedId{0xFFFFFFFFu};
std::atomic<std::uint64_t> armedAt{};
inline bool hudSell = false, hudArmed = false;   // HUD thread: set by HudUse, read by HudText right after it
inline U32 seenId = 0xFFFFFFFFu;

using UsableFn = bool(__fastcall*)(UP, U32);
using TextFn = void*(__fastcall*)(void*, int);
using PickFn = void(__fastcall*)(UP, U32, int);
using GrantModeFn = bool(__fastcall*)(UP, UP, int, U8, U8*, int*);
using GrantAddFn = bool(__fastcall*)(UP, UP, U8, U8*, int*, U8*);

struct SoundReq { int id, a, slot, pad; UP p; };
inline void SellSound() noexcept {   // the native relic sale sound, on the in-field FE slot
    SoundReq s{0x7882, -1, kSoundSlot, 0, imageBase + SellSoundRva};
    __try { Fn<void(__fastcall*)(SoundReq*)>(SoundRva)(&s); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool RuneHud(int gained) noexcept {   // as the native orb rune recovery: queue the gain for the HUD rune counter
    if (gained <= 0) return false;
    __try {
        const UP g = Read<UP>(imageBase + RuneHudRva);
        const UP hud = g ? Read<UP>(g + 0x10) : 0;
        if (!hud) return false;
        Fn<void(__fastcall*)(UP, int, int, int)>(RuneNotifyRva)(hud, gained, kRuneGainType, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Credit(UP data, int price, int& before, int& after) noexcept {   // both sales: the balance before / after
    if (!data || price <= 0) return;
    __try {
        auto* r = reinterpret_cast<volatile int*>(data + 0x6C);
        before = after = *r;
        if (creditOn.load(std::memory_order_relaxed)) Fn<int(__fastcall*)(UP, int)>(CreditRva)(data, price);
        else *r = static_cast<int>(std::min<long long>(static_cast<long long>(before) + price, 999999999));
        after = *r;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool SellEffect() noexcept {   // on the local seller (the grant runs on the machine that sold)
    const UP player = LocalPlayer();
    if (!player) return false;
    __try { Fn<UP(__fastcall*)(void*, int, bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player), static_cast<int>(kSellEffect), false); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline int Rarity(U32 item) noexcept {   // EquipParamWeapon rarity (the lookup drops the +N digits)
    alignas(8) U8 w[0x40]{};
    *reinterpret_cast<int*>(w) = -1; *reinterpret_cast<int*>(w + 0x10) = -1; *reinterpret_cast<int*>(w + 0x18) = -1;
    Fn<void(__fastcall*)(void*, int)>(WeaponWrapRva)(w + 0x18, -1);
    Fn<void(__fastcall*)(void*, int)>(WeaponRowRva)(w, static_cast<int>(item & 0x0FFFFFFFu));
    const UP row = *reinterpret_cast<UP*>(w + 8);
    return row ? Read<U8>(row + 0x240) : -1;
}
inline int Level(U32 item) noexcept { return static_cast<int>((item & 0x0FFFFFFFu) % 100u); }   // +N (smithing)
inline int Reached(int rarity, int level) noexcept { return rarity < 0 ? rarity : std::min<int>(3, rarity + std::max<int>(0, level)); }
inline int BasePrice(int rarity, int level) noexcept {   // halfway to the price of the rarity a +N reaches (金 at most)
    const int r = rarity < 0 ? 0 : rarity > 3 ? 3 : rarity, t = std::min<int>(3, r + std::max<int>(0, level));
    return kPrice[r] + (kPrice[t] - kPrice[r]) / 2;
}
inline int Price(int rarity, int level) noexcept { return relic_sys::items::MerchantPrice(BasePrice(rarity, level)); }
inline bool Ground() noexcept {
    return on.load(std::memory_order_relaxed) && relic_sys::items::merchantQuest.load(std::memory_order_relaxed);
}

// a plain weapon orb: one entry, weapon category, no choice bits (the HUD skips its 图钉／使用 lines for those)
// net = the request id (+0x7C, diagnostics only), owner = the dropper's local id (+0xD0, type 1; diagnostics only)
struct Orb { bool ok = false; U32 item = 0; int rarity = -1; std::uint16_t flags = 0; U32 net = 0, owner = 0; };
inline Orb Look(UP orbs, U32 id) noexcept {
    Orb o;
    __try {
        const UP rec = Fn<UP(__fastcall*)(UP, U32)>(FindRva)(orbs, id);
        if (!rec || !id || Read<U32>(rec + 0x78) != id || Read<U8>(rec + 0x20) != 1) return o;
        o.item = Read<U32>(rec + 0x28); o.flags = Read<std::uint16_t>(rec + 0xCA);
        o.net = Read<U32>(rec + 0x7C); o.owner = Read<U32>(rec + 0xD0);
        if ((o.item >> 28) != 0 || (o.flags & 0x180)) return o;
        o.rarity = Rarity(o.item);
        o.ok = o.rarity >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { o.ok = false; }
    return o;
}
inline bool Armed(U32 id) noexcept {
    return armedId.load(std::memory_order_relaxed) == id && GetTickCount64() - armedAt.load(std::memory_order_relaxed) <= kArmMs;
}

// An allowance belongs to one insertion: reusing an id always stamps a new generation. Only shared, numbered orbs travel.
struct Key { U32 id, item; };
inline bool SharedOrb(U32 id) noexcept { return (id & 0x10) && (id >> 5); }
struct Made { Key key{}; ULONGLONG at{}, allowedAt{}; bool allowed{}, ours{}; };
inline SRWLOCK madeLock = SRWLOCK_INIT;   // made, sales, sellers
inline std::array<Made, 1024> made{};
inline U32 madeNext{};
inline bool dirty{};
inline std::atomic<U32> madeN{};
inline std::atomic<bool> stampOn{};
inline Made* FindMade(U32 id) noexcept {   // caller holds madeLock
    for (auto& m : made) if (m.key.id == id) return &m;
    return nullptr;
}
// The sales this machine has pressed and that still wait. picked = the native pick is under way (a client waits for the host).
struct Sale { Key key{}; ULONGLONG at{}, due{}, picked{}; };
inline constexpr U32 kMaxSales = 32;
inline std::array<Sale, kMaxSales> sales{};
inline U32 saleN{};
inline bool saleDirty{};
inline void Stamp(U32 id, U32 item) noexcept {
    if (!id) return;
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&madeLock);
    if (Made* old = FindMade(id)) *old = {};
    for (U32 i = 0; i < saleN;) if (sales[i].key.id == id) { sales[i] = sales[--saleN]; saleDirty = true; } else ++i;   // another weapon under that id
    if (armedId.load() == id) armedId = 0xFFFFFFFFu;
    made[madeNext] = Made{{id, item}, now};
    madeNext = (madeNext + 1) % U32(made.size());
    ReleaseSRWLockExclusive(&madeLock);
    if (madeN.fetch_add(1, std::memory_order_relaxed) < 30) Log("WEAPON_SELL_MADE|id=%08x|item=%08x", id, item);
}
inline bool Allow(Key k, bool local, ULONGLONG now) noexcept {
    bool changed = false;
    AcquireSRWLockExclusive(&madeLock);
    Made* m = FindMade(k.id);
    if (m && m->key.item == k.item && !m->allowed) {
        m->allowed = true; m->ours = local; m->allowedAt = now; changed = true;
        if (local) dirty = true;
    }
    ReleaseSRWLockExclusive(&madeLock);
    return changed;
}

// Read the live list on every decision, including the second gold press. Remote pins remain until
// the native delete, even at time zero. A reply, a map pin or a matching self pin never hides a second owner.
enum class Pin : U8 { Clear, Other, Unknown };
inline Pin PinOf(U32 id) noexcept {
    if (!stampOn.load(std::memory_order_relaxed)) return Pin::Unknown;
    __try {
        const UP mgr = Read<UP>(imageBase + PinManRva);
        if (!mgr) return Pin::Unknown;
        const UP head = Read<UP>(mgr + 0x10);
        const auto count = Read<std::uint64_t>(mgr + 0x18, ~0ull);
        if (!head || count > 1024) return Pin::Unknown;
        UP node = Read<UP>(head);
        int me = 0;
        for (std::uint64_t i = 0; i < count; ++i) {
            if (!node || node == head) return Pin::Unknown;
            const UP pin = Read<UP>(node + 0x10);
            if (!pin) return Pin::Unknown;
            const U32 key = *reinterpret_cast<const volatile U32*>(pin);
            if (U8(key) == 1 && *reinterpret_cast<const volatile U32*>(pin + 0x1C) == id) {
                if (!me) me = Fn<std::int16_t(__fastcall*)()>(PlayerNoRva)();
                if (me <= 0) return Pin::Unknown;
                if (std::int16_t(key >> 16) != me) return Pin::Other;
            }
            node = Read<UP>(node);
        }
        return node == head ? Pin::Clear : Pin::Unknown;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return Pin::Unknown; }
}

// Published by the game thread for the HUD and candidate hooks. Keep v8's fallback on a brief party read gap.
inline std::atomic<bool> partyActive{};
inline std::atomic<ULONGLONG> heardAt{};
inline bool Recent(ULONGLONG at, ULONGLONG now) noexcept { return at && now <= at + kPeerStaleMs; }
inline bool Together(ULONGLONG now) noexcept { return partyActive.load() || Recent(heardAt.load(), now); }
inline bool Protect(ULONGLONG now) noexcept { return (relic_sys::guardRoom.load() & relic_api::kGuardOn) && Together(now); }
// The teammates' waiting sales (message 26). Hearing one also means that Core takes its share of a sale.
struct Seller { std::uint64_t steam{}; ULONGLONG at{}; U32 seq{}; U32 n{}; Key keys[kMaxSales]{}; U32 runes{}; };   // runes: its progress
inline Seller sellers[6]{};
inline std::array<std::uint64_t, 6> carriers{};   // the teammates with the line (message 13), under madeLock
inline std::atomic<U32> mateSales{};   // their total: nothing to look up while it is 0

// None; Sell; Held = 已锁定, a teammate's pin; Selling = our own sale waits; Allow = 放行, a teammate's sale waits.
enum class Act : U8 { None, Sell, Held, Selling, Allow };
struct View { Act act = Act::None; Orb o; Pin pin = Pin::Clear; bool wait{}; };   // wait: a sale pressed now waits the room's time
inline View Decide(UP orbs, U32 id) noexcept {
    View v;
    if (!on.load(std::memory_order_relaxed)) return v;
    const bool seller = relic_sys::items::merchantQuest.load(std::memory_order_relaxed);
    const ULONGLONG now = GetTickCount64();
    const bool protect = Protect(now), mates = protect && mateSales.load(std::memory_order_relaxed);
    if (!seller && !mates) return v;
    v.o = Look(orbs, id);
    if (!v.o.ok) return v;
    bool mine = false, theirs = false, allowed = false;
    AcquireSRWLockShared(&madeLock);
    for (U32 i = 0; i < saleN; ++i) mine |= sales[i].key.id == id && sales[i].key.item == v.o.item;
    if (mates && SharedOrb(id)) for (const Seller& s : sellers) if (Recent(s.at, now)) for (U32 i = 0; i < s.n; ++i) theirs |= s.keys[i].id == id && s.keys[i].item == v.o.item;
    if (const Made* m = FindMade(id)) allowed = m->allowed && m->key.item == v.o.item;
    ReleaseSRWLockShared(&madeLock);
    if (seller && mine) { v.act = Act::Selling; return v; }
    if (theirs) { v.act = allowed ? Act::None : Act::Allow; return v; }
    if (!seller) return v;
    if (protect) {
        v.pin = PinOf(id);
        v.wait = !allowed && Reached(v.o.rarity, Level(v.o.item)) >= relic_api::GuardRarity(relic_sys::guardRoom.load());
    }
    v.act = v.pin != Pin::Clear ? Act::Held : Act::Sell;
    return v;
}

//---- HUD: the 「使用」 line (predicate, then its text)
inline Act hudAct = Act::None;   // HUD thread: set by HudUse, read by HudText right after it
bool __fastcall HudUseHook(UP orbs, U32 id) {
    hudAct = Act::None; hudSell = false;
    if (Fn<UsableFn>(UsableRva)(orbs, id)) return true;
    const View v = Decide(orbs, id);
    static Pin lastPin = Pin::Clear;
    static Act lastAct = Act::None;
    if (v.act == Act::Held && (id != seenId || v.pin != lastPin || v.act != lastAct)) Log("WEAPON_SELL_LOCK|id=%08x|pin=%u", id, unsigned(v.pin));
    lastPin = v.pin; lastAct = v.act;
    if (id != seenId && v.o.item) {
        seenId = id;
        if (seen.fetch_add(1, std::memory_order_relaxed) < 60)
            Log("WEAPON_SELL_SEEN|id=%08x|ok=%u|item=%08x|rarity=%d|flags=%04x|net=%08x|owner=%08x|room=%u|mates=%u|act=%u|wait=%u",
                id, unsigned(v.o.ok), v.o.item, v.o.rarity, unsigned(v.o.flags), v.o.net, v.o.owner, unsigned(relic_sys::guardRoom.load()),
                unsigned(Together(GetTickCount64())), unsigned(v.act), unsigned(v.wait));
    }
    if (v.act == Act::None) return false;
    hudAct = v.act; hudSell = v.act == Act::Sell;
    hudArmed = hudSell && v.o.rarity >= kGold && Armed(id);
    return true;
}
void* __fastcall HudTextHook(void* out, int id) {
    switch (hudAct) {
    case Act::Sell: return hudArmed ? Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kConfirmText)) : Fn<TextFn>(KgTextRva)(out, static_cast<int>(kSellText));
    case Act::Allow: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kAllowText));
    case Act::Selling: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kSellingText));
    case Act::Held: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kHeldText));
    default: return Fn<TextFn>(AbTextRva)(out, id);
    }
}
// ---- the prompt's first line: only 队友骑大狗 changes it (a weapon on the ground can always be picked up)
void* __fastcall HudMainHook(void* out, int id) {
    if (!::beast_ride::PromptLine(id)) return Fn<TextFn>(AbTextRva)(out, id);
    void* text = Fn<TextFn>(MenuTextRva)(out, id); const wchar_t*& line = *static_cast<const wchar_t**>(out);   // CL_MenuText_dlc01 坐到背上; a game language without the row gets the English one
    if (!line || !*line) line = ::beast_ride::PromptText(id);
    return text;
}
// ---- the candidate list: lets the use key act on a weapon orb (卖出 / 放行; on 已锁定 and 即将卖出 it does nothing, rather than
// fall through to the quick item the same key uses)
bool __fastcall CandUseHook(UP orbs, U32 id) {
    if (Fn<UsableFn>(UsableRva)(orbs, id)) return true;
    return Decide(orbs, id).act != Act::None;
}
// ---- the use key on an orb: 放行, or 卖出 (gold: the first press arms): start the wait, or pick it with kSellMode at once
inline bool BeginSale(U32 id, U32 item, ULONGLONG now) noexcept {
    const ULONGLONG ms = 1000ull * relic_api::GuardSeconds(relic_sys::guardRoom.load());
    AcquireSRWLockExclusive(&madeLock);
    const bool ok = saleN < kMaxSales;
    if (ok) { sales[saleN++] = Sale{{id, item}, now, now + ms}; saleDirty = true; }
    ReleaseSRWLockExclusive(&madeLock);
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_WAIT|id=%08x|item=%08x|ms=%llu|ok=%u", id, item, ms, unsigned(ok));
    return ok;
}
void __fastcall UsePickHook(UP orbs, U32 id, int mode) {
    if (!on.load(std::memory_order_relaxed) || Fn<UsableFn>(UsableRva)(orbs, id)) { Fn<PickFn>(PickRva)(orbs, id, mode); return; }
    const View v = Decide(orbs, id);
    const Orb& o = v.o;
    switch (v.act) {
    case Act::None:   // a teammate's sale may have ended between candidate and use. Do not turn 放行 into a pickup.
        if (!o.ok && !Look(orbs, id).ok) Fn<PickFn>(PickRva)(orbs, id, mode);
        return;
    case Act::Held: Log("WEAPON_SELL_PIN_BLOCK|id=%08x|item=%08x|unknown=%u", id, o.item, unsigned(v.pin == Pin::Unknown)); return;
    case Act::Selling: return;
    case Act::Allow: if (Allow({id, o.item}, true, GetTickCount64())) Log("WEAPON_SELL_ALLOW|id=%08x|item=%08x", id, o.item); return;
    case Act::Sell: break;
    }
    if (o.rarity >= kGold && !Armed(id)) {
        armedId.store(id, std::memory_order_relaxed); armedAt.store(GetTickCount64(), std::memory_order_relaxed);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_ARM|id=%08x|item=%08x", id, o.item);
        return;
    }
    armedId.store(0xFFFFFFFFu, std::memory_order_relaxed);
    if (v.wait && saleOn.load(std::memory_order_relaxed)) { (void)BeginSale(id, o.item, GetTickCount64()); return; }
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_PICK|id=%08x|item=%08x|rarity=%d", id, o.item, o.rarity);
    Fn<PickFn>(PickRva)(orbs, id, kSellMode);
}

// ---- 均分: a sale is split evenly between the players in the room whose Core can take a share (message 26); a carrier's share is
// kCarrierPct larger. The rest of the division stays with the seller. A share is a rune gain like any other: the game's credit, then
// the HUD counter. Carriers and the others are two payments, each with its own serial: a Core of  takes either.
struct Paid { U32 serial, item; int total, share; std::uint64_t to[5]; };
inline constexpr U32 kMaxPaid = 16;                 // in one message
struct PaidOut { Paid p{}; ULONGLONG at{}; U32 sent{}; };
inline std::array<PaidOut, 4 * kMaxPaid> paid{};   // ours, repeated for kPeerStaleMs: a late or lost packet still pays, once (paidSeen). Two each for a full list of sales
inline U32 paidNext{}, paidSerial{};
struct PaidKey { std::uint64_t from{}; U32 serial{}; };
inline std::array<PaidKey, 256> paidSeen{};        // never cleared: a repeat must not pay twice
inline U32 paidSeenNext{};
struct Owed { int share{}, total{}; };
inline std::array<Owed, 32> owed{};                // shares that arrived while the player data was away (loading)
inline U32 owedN{};
inline bool Pay(int share, int total) noexcept {   // false: no player data now
    const UP data = LocalData();
    if (!data) return false;
    int before = 0, after = 0;
    Credit(data, share, before, after);
    const bool hud = RuneHud(after - before);
    Log("WEAPON_SELL_SHARE|total=%d|share=%d|runes=%d->%d|hud=%u|merchant_runes=%u", total, share, before, after, unsigned(hud), relic_sys::items::merchantRunes.load());
    return true;
}
inline void PayOwed() noexcept {
    while (owedN && Pay(owed[owedN - 1].share, owed[owedN - 1].total)) --owedN;
}
struct Cut { int mine{}, share{}, extra{}; U32 n[2]{}; std::uint64_t to[2][5]{}; };   // [0] the teammates without the line, [1] with it
inline Cut CutOf(int price) noexcept {   // how a sale would be split now
    Cut c; c.mine = price;
    const ULONGLONG now = GetTickCount64();
    if (!Together(now)) return c;
    AcquireSRWLockShared(&madeLock);
    for (const Seller& s : sellers) if (s.steam && c.n[0] + c.n[1] < 5 && Recent(s.at, now) && sinner_invasion::coop::Member(s.steam)) {
        const U32 k = std::find(carriers.begin(), carriers.end(), s.steam) != carriers.end();
        c.to[k][c.n[k]++] = s.steam;
    }
    ReleaseSRWLockShared(&madeLock);
    const int mates = int(c.n[0] + c.n[1]);
    const bool self = relic_sys::items::merchantQuest.load(std::memory_order_relaxed);
    if (!mates || (!self && !c.n[1]) || price <= mates) return c;   // alone, or nobody has the line
    c.share = price / (mates + 1); c.extra = c.share * kCarrierPct / 100;
    c.mine = price - c.share * mates + (self ? c.extra : 0);
    return c;
}
inline Cut Split(U32 item, int price) noexcept {   // a sale just made here: queues the teammates' shares; the caller credits mine
    const Cut c = CutOf(price);
    if (!(c.n[0] + c.n[1])) return c;
    if (!paidSerial) paidSerial = U32(GetTickCount64()) | 1u;   // a restarted game does not repeat its last serials
    AcquireSRWLockExclusive(&madeLock);
    for (U32 k = 0; k < 2; ++k) if (c.n[k]) {
        Paid p{paidSerial++, item, price, c.share + (k ? c.extra : 0), {}};   // share 0: only counted
        std::copy(std::begin(c.to[k]), std::end(c.to[k]), p.to);
        paid[paidNext] = {p, GetTickCount64()}; paidNext = (paidNext + 1) % U32(paid.size());
    }
    saleDirty = true;
    ReleaseSRWLockExclusive(&madeLock);
    return c;
}
// ---- the grant (host / offline at once, client on the host's reply): runes instead of the weapon
bool __fastcall GrantHook(UP orbs, UP entry, int mode, U8 flag, U8* out31, int* taken) {
    if (mode != kSellMode) return Fn<GrantModeFn>(GrantModeRva)(orbs, entry, mode, flag, out31, taken);
    U32 item = 0; int rarity = -1, count = 0;
    __try { item = Read<U32>(entry); count = Read<std::uint16_t>(entry + 0x48); if ((item >> 28) == 0) rarity = Rarity(item); }
    __except (EXCEPTION_EXECUTE_HANDLER) { rarity = -1; }
    if (rarity < 0) {   // not a weapon after all: the native pickup
        U8 unused = 0;
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_FALLBACK|item=%08x", item);
        return Fn<GrantAddFn>(GrantAddRva)(orbs, entry, flag, out31, taken, &unused);
    }
    const int level = Level(item), price = Price(rarity, level);
    const Cut cut = Split(item, price);
    int before = 0, after = 0;
    const UP data = LocalData();
    Credit(data, cut.mine, before, after);
    if (taken) *taken = count;   // all of it: nothing goes back on the ground
    if (out31) *out31 = 0;
    const bool hud = RuneHud(after - before), fx = SellEffect();
    SellSound(); sold.fetch_add(1, std::memory_order_relaxed); if (data) relic_sys::items::MerchantEarned(price);
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
        Log("WEAPON_SELL|sold|item=%08x|rarity=%d|level=%d|price=%d|mates=%u+%u|mine=%d|share=%d|extra=%d|runes=%d->%d|data=%u|hud=%u|fx=%u|merchant_runes=%u", item, rarity, level, price,
            cut.n[0], cut.n[1], cut.mine, cut.share, cut.extra, before, after, unsigned(data != 0), unsigned(hud), unsigned(fx), relic_sys::items::merchantRunes.load());
    return false;   // no 「获得」 popup
}
// ---- the record insert in the record maker (every orb made here or arriving from the network): stamp it
UP __fastcall InsertHook(UP orbs, UP desc) {
    const UP node = Fn<UP(__fastcall*)(UP, UP)>(InsertRva)(orbs, desc);
    if (node) {
        U32 id = 0, item = 0;
        __try { id = Read<U32>(node + 0x78); item = Read<U32>(node + 0x28); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        Stamp(id, item);
    }
    return node;
}

// ---- the waiting sales (game thread, RelicPeers Tick, every 100 ms): the weapon gone = somebody picked it up, a teammate's pin = keep it;
// at the time, or on 放行, the native pick with kSellMode. It has no distance check, so the seller may walk away.
inline constexpr ULONGLONG kPickMs = 5000;   // a client's pick the host never answers
inline constexpr U32 kPicksPerTick = 4;      // the shares of a tick fit in one message
inline void SaleTick(ULONGLONG now) noexcept {
    std::array<Sale, kMaxSales> list; U32 n = 0;
    AcquireSRWLockShared(&madeLock);
    n = saleN; list = sales;
    ReleaseSRWLockShared(&madeLock);
    if (!n) return;
    const UP orbs = Read<UP>(imageBase + OrbManRva);
    if (!orbs) return;
    const bool protect = Protect(now), seller = Ground(), ingame = LocalPlayer() && LocalData();
    U32 picks = 0;
    for (U32 i = 0; i < n; ++i) {
        const Sale& s = list[i];
        const Orb o = Look(orbs, s.key.id);
        const char* end = nullptr;
        bool pick = false;
        if (!o.ok || o.item != s.key.item) end = s.picked ? "sold" : "taken";
        else if (s.picked) end = now - s.picked >= kPickMs ? "refused" : nullptr;
        else if (!seller) end = "quest";
        else {
            const Pin pin = protect ? PinOf(s.key.id) : Pin::Clear;
            bool allowed = false;
            AcquireSRWLockShared(&madeLock);
            if (const Made* m = FindMade(s.key.id)) allowed = m->allowed && m->key.item == s.key.item;
            ReleaseSRWLockShared(&madeLock);
            if (pin == Pin::Other) end = "pin";
            else pick = pin == Pin::Clear && ingame && picks < kPicksPerTick && (now >= s.due || allowed || !protect);
        }
        if (!end && !pick) continue;
        AcquireSRWLockExclusive(&madeLock);
        for (U32 k = 0; k < saleN; ++k) if (sales[k].key.id == s.key.id) {
            if (pick) sales[k].picked = now; else { sales[k] = sales[--saleN]; saleDirty = true; }
            break;
        }
        ReleaseSRWLockExclusive(&madeLock);
        Log("WEAPON_SELL_%s|id=%08x|item=%08x|waited=%llu|why=%s", pick ? "DUE" : "END", s.key.id, s.key.item, now - s.at, pick ? (now >= s.due ? "time" : "allowed") : end);
        if (pick) { ++picks; Fn<PickFn>(PickRva)(orbs, s.key.id, kSellMode); }
    }
}

// ---- a waiting weapon carries a second effect on every machine, kSaleFx, hooked to the orb's transform object node+0xF0 the way the
// light maker 0x14057B540 hooks the native light; the native light stays as it is ( after two see-through versions: 「特效看不太清，
// 感觉和原本的没什么区别，要不直接单纯的叠加一个明显的特效吧」). The handle and one reference to the object (+8) are ours until GlowEnd.
inline constexpr UP SfxMgrSlotRva = 0x3C2A098, SfxCtxSlotRva = 0x39B5E90;
inline constexpr UP SfxMakeRva = 0xEDCE20, SfxHookRva = 0xED6000, SfxLiveRva = 0xED6740, SfxEndRva = 0xED6760;
inline constexpr Guard kGlowGuards[] = {
    {0xED6CF0, {0x33, 0xC0, 0x83, 0x79, 0x10, 0x03, 0x0F, 0x95, 0xC0, 0xC3}, 10},                     // live: state +0x10 != 3
    {SfxMakeRva, {0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x49, 0x8B, 0xC0, 0x48, 0x8B, 0xDA}, 16},
    {SfxHookRva, {0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x74, 0x0A, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0, 0x98, 0x00}, 16},
    {SfxLiveRva, {0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x0F, 0x85}, 8},
    {SfxEndRva, {0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x74}, 16},
    {0x57B60F, {0x48, 0x8B, 0x0D, 0x82, 0xEA, 0x6A, 0x03}, 7},                                        // light maker: mov rcx,[SfxMgrSlotRva]
    {0x57B649, {0x4C, 0x8B, 0x0D, 0x40, 0xA8, 0x43, 0x03, 0x49, 0x83, 0xC1, 0x30}, 11},               // mov r9,[SfxCtxSlotRva]; add r9,0x30
    {0x57B876, {0x4C, 0x8B, 0xB3, 0xF0, 0x00, 0x00, 0x00}, 7},                                        // the object node+0xF0
};
inline std::atomic<bool> glowOn{};
struct Glow { U32 id{}, fx{}; UP node{}, obj{}, light{}; };
inline std::array<Glow, 64> glows{};   // game thread
inline U32 glowN{}, glowLines{};
inline U32 SaleFx() noexcept { return kSaleFx; }
inline UP NodeOf(UP orbs, U32 id) noexcept {
    __try { const UP n = Fn<UP(__fastcall*)(UP, U32)>(FindRva)(orbs, id); return n && Read<U32>(n + 0x78) == id ? n : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// 0x140EDCE20 hands out a handle for any number, and one whose FXR is not in the loaded banks also reads as live: it draws nothing
// ( v1: FXRs outside the bank's member band 0..99999, which the game skips). So look in the list of loaded FXRs itself: [CSSfx+0x60]+0x28 +0x60 +0x20 = its head; next +0, id +0x10, [+0x18] -> the 'FXR' data, id +0xC.
inline bool FxLoaded(UP mgr, U32 fx) noexcept {
    __try {
        const UP scene = Read<UP>(mgr + 0x60), graphics = scene ? Read<UP>(scene + 0x28) : 0, box = graphics ? Read<UP>(graphics + 0x60) : 0;
        const UP head = box ? Read<UP>(box + 0x20) : 0;
        if (!head) return false;
        UP node = Read<UP>(head);
        for (U32 i = 0; i < 40000 && node && node != head; ++i, node = Read<UP>(node)) {
            if (Read<U32>(node + 0x10) != fx) continue;
            const UP wrap = Read<UP>(node + 0x18), data = wrap ? Read<UP>(wrap) : 0;
            return data && Read<U32>(data) == 0x00525846u && Read<U32>(data + 0xC) == fx;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
inline ULONGLONG glowMissAt{};   // the effect was not loaded: look again after kGlowMissMs
inline constexpr ULONGLONG kGlowMissMs = 2000;
inline void GlowEnd(Glow& g) noexcept {   // the effect off, then our reference to the object
    __try {
        if (g.light) Fn<void(__fastcall*)(UP*)>(SfxEndRva)(&g.light);
        if (g.obj && _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(g.obj + 8), -1) == 1)
            reinterpret_cast<void(__fastcall*)(UP)>(Read<UP>(Read<UP>(g.obj)))(g.obj);   // the last one: vtable[0], as 0x140580B20
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g.light = 0; g.obj = 0;
}
inline bool GlowLive(Glow& g) noexcept {
    __try { return g.light && Fn<U8(__fastcall*)(UP*)>(SfxLiveRva)(&g.light) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline UP GlowObj(UP node) noexcept { __try { return Read<UP>(node + 0xF0); } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
inline bool GlowMake(Glow& g, ULONGLONG now) noexcept {   // id, node and obj are set
    if (glowMissAt && now - glowMissAt < kGlowMissMs) return false;
    __try {
        const UP mgr = Read<UP>(imageBase + SfxMgrSlotRva), ctx = Read<UP>(imageBase + SfxCtxSlotRva);
        if (!mgr || !ctx) return false;
        U32 fx = SaleFx(); UP light = 0;
        if (!FxLoaded(mgr, fx)) {
            if (!glowMissAt) Log("WEAPON_SELL_GLOW_MISSING|fx=%u", fx);
            glowMissAt = now; return false;
        }
        glowMissAt = 0; g.fx = fx;
        Fn<UP*(__fastcall*)(UP, UP*, U32*, UP)>(SfxMakeRva)(mgr, &light, &fx, ctx + 0x30);
        if (!light) return false;
        if (!Fn<U8(__fastcall*)(UP*)>(SfxLiveRva)(&light)) { Fn<void(__fastcall*)(UP*)>(SfxEndRva)(&light); return false; }
        _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(g.obj + 8), 1);
        g.light = light;
        Fn<void(__fastcall*)(UP*, UP)>(SfxHookRva)(&g.light, g.obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void GlowTick(ULONGLONG now) noexcept {
    if (!glowOn.load(std::memory_order_relaxed)) return;
    std::array<Key, 64> want; U32 n = 0;
    auto add = [&](Key k) { for (U32 i = 0; i < n; ++i) if (want[i].id == k.id) return; if (n < want.size()) want[n++] = k; };
    AcquireSRWLockShared(&madeLock);
    for (U32 i = 0; i < saleN; ++i) add(sales[i].key);
    if (mateSales.load(std::memory_order_relaxed)) for (const Seller& s : sellers) if (Recent(s.at, now)) for (U32 i = 0; i < s.n; ++i) if (SharedOrb(s.keys[i].id)) add(s.keys[i]);
    ReleaseSRWLockShared(&madeLock);
    if (!n && !glowN) return;
    const UP orbs = Read<UP>(imageBase + OrbManRva);
    const U32 fx = SaleFx();
    auto say = [](U32 id, U32 sfx, int lit) { if (glowLines < 200) { ++glowLines; Log("WEAPON_SELL_GLOW|id=%08x|fx=%u|on=%d", id, sfx, lit); } };
    U32 kept = 0;
    for (U32 i = 0; i < glowN; ++i) {   // sold, picked up, called off, made anew, played out: ours goes
        Glow g = glows[i];
        bool wanted = false;
        const Orb o = orbs ? Look(orbs, g.id) : Orb{};
        if (o.ok && NodeOf(orbs, g.id) == g.node && GlowObj(g.node) == g.obj && g.fx == fx && GlowLive(g)) for (U32 k = 0; k < n; ++k) wanted |= want[k].id == g.id && want[k].item == o.item;
        if (wanted) { glows[kept++] = g; continue; }
        GlowEnd(g); say(g.id, g.fx, 0);
    }
    glowN = kept;
    for (U32 k = 0; orbs && k < n && glowN < glows.size(); ++k) {
        bool has = false; for (U32 i = 0; i < glowN; ++i) has |= glows[i].id == want[k].id;
        if (has) continue;
        const Orb o = Look(orbs, want[k].id);
        Glow g{want[k].id};
        g.node = o.ok && o.item == want[k].item ? NodeOf(orbs, g.id) : 0;
        g.obj = g.node ? GlowObj(g.node) : 0;
        if (!g.obj || !GlowMake(g, now)) continue;
        glows[glowN++] = g; say(g.id, g.fx, 1);
    }
}

// RelicPeers 13: the quest line, the owner's guard setting and 放行. Keep the old 32 + 8*n framing; old pad[0..1] was zero, so even
// "off" is an explicit answer from a new owner. Reliable send on change + short repeats cover a release arriving before the native
// orb. Only the game thread accesses mates and sender state.
inline constexpr U32 kBatch = 32;
#pragma pack(push, 1)
struct GuardMsg { relic_sys::peers::Head h; U8 merchant, n, format, guard; Key keys[kBatch]; };
// 26 : the sender's waiting sales (every machine shows them see-through and offers 放行) and its last paid shares. Everyone sends
// it, with or without the quest line: hearing it is how a seller knows whom to split with. Older Cores drop it and get no share.
// progress : the sender's quest runes / 1000, 0 outside a run and from the Cores before it (a pad they neither set nor read). what is left over
// (0..999) in h.pad, 0 from older Cores: without it somebody who came back was up to 999 short and sold the next weapon a step lower than the others.
struct SaleMsg { relic_sys::peers::Head h; U8 format, n, paidN, progress; Key keys[kMaxSales]; Paid paid[kMaxPaid]; };   // sent as 32 + 8 n + 56 paidN
#pragma pack(pop)
inline constexpr U32 kHeader = offsetof(GuardMsg, keys), kSaleHeader = offsetof(SaleMsg, keys);
static_assert(sizeof(Key) == 8 && kHeader == 32 && sizeof(GuardMsg) == 32 + 8 * kBatch);
constexpr void PackProgress(SaleMsg& m, U32 runes) noexcept {
    if (runes > 255999u) runes = 255999u;
    m.progress = U8(runes / 1000u); m.h.pad[0] = U8(runes % 1000u); m.h.pad[1] = U8(runes % 1000u >> 8);
}
constexpr U32 Progress(const SaleMsg& m) noexcept { const U32 rest = U32(m.h.pad[0]) | U32(m.h.pad[1]) << 8; return m.progress * 1000u + (rest < 1000u ? rest : 0u); }
constexpr bool ProgressKept(U32 runes) noexcept { SaleMsg m{}; PackProgress(m, runes); return Progress(m) == runes; }
static_assert(ProgressKept(0) && ProgressKept(999) && ProgressKept(1000) && ProgressKept(39200) && ProgressKept(219999) && ProgressKept(255999) && !ProgressKept(256000));
static_assert(sizeof(Paid) == 56 && kSaleHeader == 32 && sizeof(SaleMsg) == 32 + 8 * kMaxSales + 56 * kMaxPaid);
using Party = sinner_invasion::coop::PartyV1;
struct Mate { std::uint64_t steam{}; ULONGLONG at{}; U32 seq{}; bool merchant{}, answers{}; U8 guard{}; };
inline Mate mates[6]{};
inline std::uint64_t lobby{};
inline ULONGLONG sentAt{}, saleSentAt{};
inline U32 sendSeq{}, saleSeq{};
inline U8 guardSent{};
inline bool merchantSent{}, wasHub{};
// The room's progress. A sale reaches everybody by its payment; a teammate's number can hold one whose payment is still on its way here,
// and taking it at once would count that sale twice. After kAheadMs none is still coming.
struct Ahead { U32 runes{}; ULONGLONG at{}; };
inline Ahead ahead{};   // game thread
inline bool Running() noexcept { return relic_sys::items::run.live && !quest::atHub.load(); }
inline void Follow(U32 best, ULONGLONG now) noexcept {   // best: the furthest teammate
    const U32 own = relic_sys::items::merchantRunes.load();
    if (!Running() || best < ahead.runes || own >= ahead.runes) ahead = {};
    if (!Running() || best <= own) return;
    if (!ahead.runes) ahead = {best, now};
    else if (now - ahead.at >= kAheadMs) { relic_sys::items::MerchantRaise(ahead.runes); ahead = {}; }
}
inline void PeerRoom(const Party& p) noexcept {
    const ULONGLONG now = GetTickCount64();
    const bool hub = quest::atHub.load();
    const bool change = p.lobby && lobby != p.lobby;
    const bool solo = p.count == 1;
    if (change || solo) {
        for (auto& m : mates) m = {};
        heardAt = 0; sentAt = saleSentAt = 0;
        AcquireSRWLockExclusive(&madeLock);
        for (auto& s : sellers) s = {};
        mateSales = 0; paid.fill({}); carriers.fill(0);
        ReleaseSRWLockExclusive(&madeLock);
        ahead = {};
    }
    if ((change && lobby) || (hub && !wasHub)) {
        AcquireSRWLockExclusive(&madeLock);
        made.fill({}); madeNext = 0; dirty = false;
        saleN = 0; paid.fill({}); saleDirty = false;
        for (auto& s : sellers) s.runes = 0;   // the last run's
        ReleaseSRWLockExclusive(&madeLock);
        owedN = 0;
        armedId = 0xFFFFFFFFu;
        sentAt = saleSentAt = 0;
    }
    if (p.lobby) lobby = p.lobby;
    wasHub = hub;
    partyActive = p.count > 1;
    if (!Recent(heardAt.load(), now)) relic_sys::items::merchantMate = false;
    PayOwed(); SaleTick(now); GlowTick(now);
}
inline void SaleSend(const Party& p, ULONGLONG now) noexcept {
    SaleMsg m{};
    AcquireSRWLockExclusive(&madeLock);
    const bool due = saleDirty || !saleSentAt || now - saleSentAt >= kPeerEveryMs;
    if (due) {
        for (U32 i = 0; i < saleN; ++i) if (SharedOrb(sales[i].key.id)) m.keys[m.n++] = sales[i].key;
        std::array<U32, paid.size()> order{}; U32 live = 0;   // more than one message holds: the least sent first, the rest on the next tick
        for (U32 i = 0; i < paid.size(); ++i) if (paid[i].at && now - paid[i].at < kPeerStaleMs) order[live++] = i;
        std::sort(order.begin(), order.begin() + live, [](U32 a, U32 b) { return paid[a].sent != paid[b].sent ? paid[a].sent < paid[b].sent : a < b; });
        for (U32 i = 0; i < live && i < kMaxPaid; ++i) { m.paid[m.paidN++] = paid[order[i]].p; ++paid[order[i]].sent; }
        saleDirty = live > kMaxPaid && !paid[order[kMaxPaid]].sent;
    }
    ReleaseSRWLockExclusive(&madeLock);
    if (!due) return;
    saleSentAt = now;
    m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(kSaleType), p, ++saleSeq);
    m.format = kSaleFormat;
    PackProgress(m, Running() ? relic_sys::items::merchantRunes.load() : 0u);
    U8 wire[sizeof m];
    memcpy(wire, &m, kSaleHeader + m.n * sizeof(Key));
    memcpy(wire + kSaleHeader + m.n * sizeof(Key), m.paid, m.paidN * sizeof(Paid));
    relic_sys::peers::SendAll(p, wire, kSaleHeader + U32(m.n * sizeof(Key)) + U32(m.paidN * sizeof(Paid)));
}
void PeerTick(const Party& p, ULONGLONG now) noexcept {
    bool follow = false; U8 owner = 0;
    ULONGLONG heard = 0;
    std::array<std::uint64_t, 6> with{}; U32 withN = 0;
    for (auto& m : mates) {
        if (!m.steam) continue;
        if (!sinner_invasion::coop::Member(m.steam) || !Recent(m.at, now)) { m = {}; continue; }
        heard = std::max(heard, m.at);
        if (m.merchant) with[withN++] = m.steam;
        if (p.owner != p.self && m.steam == p.owner && m.answers) { follow = true; owner = m.guard; }
    }
    heardAt = heard;
    U32 waiting = 0, best = 0; bool mate = false;
    AcquireSRWLockExclusive(&madeLock);
    for (auto& s : sellers) {
        if (s.steam && (!sinner_invasion::coop::Member(s.steam) || !Recent(s.at, now))) s = {};
        waiting += s.n; best = std::max(best, s.runes);
        mate |= s.steam && std::find(with.begin(), with.end(), s.steam) != with.end();   // one we also split with
    }
    mateSales = waiting; carriers = with;
    ReleaseSRWLockExclusive(&madeLock);
    relic_sys::items::merchantMate = mate; Follow(best, now);
    relic_sys::ResolveGuard(follow, owner, p.owner != p.self);
    SaleSend(p, now);
    const bool merchant = Ground();
    // A new host in a held run advertises the original room setting, never its new preference.
    const U8 guard = relic_sys::legalHold.load() ? relic_sys::guardRoom.load() : relic_sys::guardLocal.load();
    GuardMsg m{};
    AcquireSRWLockExclusive(&madeLock);
    const bool due = dirty || !sentAt || merchant != merchantSent || guard != guardSent || now - sentAt >= kPeerEveryMs;
    if (due) {
        for (const Made& a : made) if (m.n < kBatch && a.ours && a.allowed && SharedOrb(a.key.id) && now - a.allowedAt < 15000) m.keys[m.n++] = a.key;
        dirty = false;
    }
    ReleaseSRWLockExclusive(&madeLock);
    if (!due) return;
    merchantSent = merchant; guardSent = guard; sentAt = now;
    m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(kPeerType), p, ++sendSeq);
    m.merchant = merchant ? 1 : 0; m.format = kGuardFormat; m.guard = guard;
    relic_sys::peers::SendAll(p, &m, kHeader + U32(m.n) * U32(sizeof(Key)));
}
template <class T, std::size_t N> inline T* PeerSlot(T (&list)[N], std::uint64_t from) noexcept {   // the sender's, else the oldest
    T* slot = &list[0];
    for (auto& x : list) { if (x.steam == from) return &x; if (x.at < slot->at) slot = &x; }
    return slot;
}
inline bool SaleTake(std::uint64_t from, const U8* buf, int n) noexcept {
    if (n < int(kSaleHeader) || n > int(sizeof(SaleMsg))) return false;
    SaleMsg m{}; memcpy(&m, buf, kSaleHeader);
    if (m.format != kSaleFormat || m.n > kMaxSales || m.paidN > kMaxPaid || n != int(kSaleHeader + m.n * sizeof(Key) + m.paidN * sizeof(Paid))) return false;
    memcpy(m.keys, buf + kSaleHeader, m.n * sizeof(Key));
    memcpy(m.paid, buf + kSaleHeader + m.n * sizeof(Key), m.paidN * sizeof(Paid));
    const ULONGLONG now = GetTickCount64();
    bool fresh = false, changed = false;
    AcquireSRWLockExclusive(&madeLock);
    Seller* s = PeerSlot(sellers, from);
    fresh = s->steam != from || !Recent(s->at, now) || std::int32_t(m.h.seq - s->seq) > 0;
    if (fresh) {
        changed = s->steam != from || s->n != m.n;
        *s = Seller{from, now, m.h.seq, m.n}; memcpy(s->keys, m.keys, sizeof s->keys); s->runes = Progress(m);
        U32 waiting = 0; for (const auto& x : sellers) waiting += x.n;
        mateSales = waiting;
    }
    ReleaseSRWLockExclusive(&madeLock);
    if (changed) Log("WEAPON_SELL_PEER_SALES|from=%llx|n=%u", from, unsigned(m.n));
    const std::uint64_t me = sinner_invasion::coop::party.self;
    for (U32 i = 0; i < m.paidN; ++i) {   // both Steam APIs carry each message and it repeats: one payment per serial
        const Paid& x = m.paid[i];
        bool ours = false; for (const auto to : x.to) ours |= to && to == me;
        if (!ours || !x.serial || x.share < 0 || x.total <= 0 || x.share > x.total || x.total > kMaxTotal) continue;
        bool done = false; for (const auto& k : paidSeen) done |= k.from == from && k.serial == x.serial;
        if (done) continue;
        paidSeen[paidSeenNext] = {from, x.serial}; paidSeenNext = (paidSeenNext + 1) % U32(paidSeen.size());
        if (Running()) relic_sys::items::MerchantEarned(x.total);   // the whole sale, whoever has the line
        if (!x.share) Log("WEAPON_SELL_COUNT|from=%llx|total=%d|merchant_runes=%u", from, x.total, relic_sys::items::merchantRunes.load());
        else if (owedN < owed.size()) owed[owedN++] = {x.share, x.total};
    }
    PayOwed();
    return true;
}
bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept {
    if (!buf || !from || n < int(kHeader)) return false;
    relic_sys::peers::Head h{}; memcpy(&h, buf, sizeof h);
    if (h.type == kSaleType) return SaleTake(from, buf, n);
    if (h.type != kPeerType || n > int(sizeof(GuardMsg))) return false;
    GuardMsg m{}; memcpy(&m, buf, std::size_t(n));
    if (m.merchant > 1 || m.n > kBatch || n != int(kHeader + m.n * sizeof(Key))) return false;
    const bool answers = m.format == kGuardFormat;
    if (answers && !relic_sys::ValidGuard(m.guard)) return false;
    const ULONGLONG now = GetTickCount64();
    Mate* slot = PeerSlot(mates, from);
    if (slot->steam == from && Recent(slot->at, now) && std::int32_t(m.h.seq - slot->seq) <= 0) return true;
    const bool changed = slot->steam != from || slot->merchant != bool(m.merchant) || slot->answers != answers || slot->guard != m.guard;
    *slot = Mate{from, now, m.h.seq, bool(m.merchant), answers, m.guard};
    if (changed) Log("WEAPON_SELL_PEER|from=%llx|merchant=%u|answers=%u|guard=%u", from, unsigned(m.merchant), unsigned(answers), unsigned(m.guard));
    if (answers) for (U32 i = 0; i < m.n; ++i) {
        const Key k = m.keys[i];
        if (SharedOrb(k.id) && Allow(k, false, now)) Log("WEAPON_SELL_ALLOW_PEER|from=%llx|id=%08x|item=%08x", from, k.id, k.item);
    }
    return true;
}

bool Prepare(U8* memory, UP start, std::vector<Patch>& patches) {
    bool clean = true; for (UP i = Relay; i < End; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("WEAPON_SELL_DISABLED|near_page_taken"); return false; }
    const Site* sites[] = {&kHudUse, &kHudText, &kCand1, &kCand2, &kUsePick, &kGrant};
    for (const Site* s : sites) if (!ExactGuard(s->rva, s->b, sizeof s->b)) { Log("WEAPON_SELL_DISABLED|site=%llx", static_cast<unsigned long long>(s->rva)); return false; }
    for (const Guard& g : kGuards) if (!ExactGuard(g.rva, g.b, g.n)) { Log("WEAPON_SELL_DISABLED|guard=%llx", static_cast<unsigned long long>(g.rva)); return false; }
    const UP hooks[] = {reinterpret_cast<UP>(&HudUseHook), reinterpret_cast<UP>(&HudTextHook), reinterpret_cast<UP>(&CandUseHook),
                        reinterpret_cast<UP>(&CandUseHook), reinterpret_cast<UP>(&UsePickHook), reinterpret_cast<UP>(&GrantHook)};
    std::vector<Patch> mine;
    for (std::size_t i = 0; i < std::size(sites); ++i) {
        Code relay; relay.absolute(hooks[i]);
        const UP at = Relay + Stride * i;
        if (relay.b.size() > Stride || at + Stride > End) return false;
        memcpy(memory + at, relay.b.data(), relay.b.size());
        auto patch = JumpPatch(imageBase + sites[i]->rva, sites[i]->b, 5, start + at); if (!patch.address) return false;
        patch.after[0] = 0xE8; mine.push_back(patch);
    }
    // If the layout is unknown there are no pins and no 放行 to read; a sale still waits.
    bool own = true; for (UP i = InsRelay; i < InsEnd; ++i) own &= memory[i] == 0;
    if (!own) Log("WEAPON_SELL_GUARD_UNAVAILABLE|near_page_taken");
    if (own && !ExactGuard(kInsert.rva, kInsert.b, sizeof kInsert.b)) { own = false; Log("WEAPON_SELL_GUARD_UNAVAILABLE|site=%llx", static_cast<unsigned long long>(kInsert.rva)); }
    for (const Guard& g : kOwnGuards) if (own && !ExactGuard(g.rva, g.b, g.n)) { own = false; Log("WEAPON_SELL_GUARD_UNAVAILABLE|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    if (own) {
        Code relay; relay.absolute(reinterpret_cast<UP>(&InsertHook));
        auto patch = relay.b.size() <= InsEnd - InsRelay ? JumpPatch(imageBase + kInsert.rva, kInsert.b, 5, start + InsRelay) : Patch{};
        if (patch.address) { memcpy(memory + InsRelay, relay.b.data(), relay.b.size()); patch.after[0] = 0xE8; mine.push_back(patch); }
        else { own = false; Log("WEAPON_SELL_GUARD_UNAVAILABLE|patch"); }
    }
    bool line = ExactGuard(kHudMain.rva, kHudMain.b, sizeof kHudMain.b) && ExactGuard(kLineGuard.rva, kLineGuard.b, kLineGuard.n);
    for (UP i = LineRelay; i < LineEnd; ++i) line &= memory[i] == 0;
    if (line) {
        Code relay; relay.absolute(reinterpret_cast<UP>(&HudMainHook));
        auto patch = relay.b.size() <= LineEnd - LineRelay ? JumpPatch(imageBase + kHudMain.rva, kHudMain.b, 5, start + LineRelay) : Patch{};
        line = patch.address != 0;
        if (line) { memcpy(memory + LineRelay, relay.b.data(), relay.b.size()); patch.after[0] = 0xE8; mine.push_back(patch); }
    }
    if (!line) Log("WEAPON_SELL_LINE_UNAVAILABLE");
    const bool sale = ExactGuard(kOrbManGuard.rva, kOrbManGuard.b, kOrbManGuard.n);
    bool glow = sale;
    for (const Guard& g : kGlowGuards) if (glow && !ExactGuard(g.rva, g.b, g.n)) { glow = false; Log("WEAPON_SELL_GLOW_UNAVAILABLE|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    bool paidOk = true;
    for (const Guard& g : kCreditGuards) if (paidOk && !ExactGuard(g.rva, g.b, g.n)) { paidOk = false; Log("WEAPON_SELL_CREDIT_BARE|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    patches.insert(patches.end(), mine.begin(), mine.end());
    on = true; stampOn = own; creditOn = paidOk; lineOn = line; saleOn = sale; glowOn = glow;
    Log("WEAPON_SELL_PREPARED|ground_with_quest|mode=%x|text=%u,%u|price=%d,%d,%d,%d|level=half|ask=gold|feedback=hud%d,slot%d,fx%u|guard_abi=%u|line=%u|sale=%u|glow=%u,%u|held=%u|selling=%u|allow=%u|credit=%s",
        kSellMode, kSellText, kConfirmText, kPrice[0], kPrice[1], kPrice[2], kPrice[3], kRuneGainType, kSoundSlot, kSellEffect,
        unsigned(own), unsigned(line), unsigned(sale), unsigned(glow), kSaleFx, kHeldText, kSellingText, kAllowText, paidOk ? "native" : "bare");
    return true;
}
}   // namespace weapon_sell
