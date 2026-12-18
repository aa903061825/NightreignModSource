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
// Only gold items require a second press. Use their own rarity,
// not the +N price. Other items sell on the first press.

// - A ground sale waits after an orb is made: 10 s, 5 s for a teammate's drop, none for your own. Every orb record is stamped where it
//   is made: the insert call 0x14057D186 in the record maker 0x14057D0A0, which local drops and orbs from the network both pass.
//   Own / teammate's drop = an id of type 1 (low nibble: made at a player's feet by 0x140574B50; inventory drop 0x1407E91A0, overflow,
//   pick leftover); record +0xD0 = the local id of the machine that dropped it (0x140AFE130([0x144217248]), the native compares the
//   same pair for its own-drops list at 0x140580AB3; the orb packet carries it, 0x140574320 / 0x140571580).
//- 锁定: a player without the quest, in a room where a teammate carries it, sees 「锁定」 on a weapon orb's use line; the use key locks it
//  for everyone (RelicPeers type 13: the sender's list, every 2 s and at once on change). A locked orb reads 「已锁定」 for everyone and
//   cannot be sold on the ground; so does an orb inside its wait. Machines match an orb by its net id (record +0x7C, desc +0x5C,
//   serialized) and id type; records without a net id (offline) by the id.
// alone (room of one and no teammate's Core heard) a ground sale never waits.
//your own lock reads 「解锁」 and the use key
// takes it off. A locked weapon orb wears an extra light (MarkTick).
// only a teammate's drop waits, and only
// 紫 or better (the rarity its +N reaches, as the price), 3 s; enemy / chest drops, your own drops and 白／蓝 sell at once. 锁定 stays.
//锁定 the same way: only a weapon a player dropped (type 1, anyone's) of 紫
// or better offers 锁定 (others keep the native prompt); a lock lasts until 解锁. Locks on other orbs (an older Core's) count for nothing.
namespace weapon_sell {
inline constexpr U32 kSellText = 120120, kConfirmText = 98988601;   // CL_KeyGuide 卖出 (native) / CL_MenuText_dlc01 确认卖出
inline constexpr U32 kLockText = 98988610, kHeldText = 98988611;    // CL_MenuText_dlc01 锁定 / 已锁定
inline constexpr U32 kUnlockText = 98988612;                        // CL_MenuText_dlc01 解锁
inline constexpr ULONGLONG kMateMs = 3000;                          // the wait after a teammate's drop (5 s, and 10 s after any orb is made)
inline constexpr int kMateRarity = 2;                               // 紫 and up wait

// FXR 98988610 uses the gold shield bubble 4850 at twice the height, muted (sfxbnd_commoneffects members 95288 / 495288).
inline constexpr U32 kMarkFx[] = {98988610};
// the locked mark. 0x14057B540 makes an orb's light: handle node+0xE8 = 0x140EDCE20([0x143C2A098], &handle, &sfx,
// [0x1439B5E90]+0x30) (sfx = 0x14057C6C0: goods 0x20C, protectors 0x1F5, 0x20E, weapons by type 0x227..0x247), hooked to the orb's
// transform object node+0xF0 by 0x140ED6000, colour byte by 0x140ED6880 (0..15, the orb FXRs read it); 0x140580B20 takes it down with 0x140ED6760.
// MarkTick (every 100 ms) gives each locked weapon orb a second effect the same way (the goods light 0x20C; kMarkFx, the
// sfx id is the FXR id) on the same object, holding a reference to the object (+8, the native count) while it is on; unlocked, gone
// or remade -> 0x140ED6760 + release. The handle is a counted object, state +0x10 == 3 = played out (0x140ED6740 -> 0x140ED6CF0):
// a one-shot effect is made again the next tick.
// Orb lists: [0x143C10B68] (the manager the HUD and the frame walk 0x140578B80 use) +0x38/+0x58/+0x68/+0x78 = types 1/2/4/6
// (Find 0x140582680), next = node+0.
inline std::atomic<int> markPick{0};   // index into kMarkFx; -1 = no mark
inline constexpr UP OrbsSlotRva = 0x3C10B68, SfxMgrSlotRva = 0x3C2A098, SfxCtxSlotRva = 0x39B5E90;
inline constexpr UP SfxMakeRva = 0xEDCE20, SfxHookRva = 0xED6000, SfxLiveRva = 0xED6740, SfxEndRva = 0xED6760;
inline constexpr U32 kPeerType = 13, kMaxLocks = 32;
inline constexpr ULONGLONG kPeerEveryMs = 2000, kPeerStaleMs = 10000;
inline constexpr UP InsertRva = 0x5803C0, LocalIdRva = 0xAFE130, LocalIdSlotRva = 0x4217248;
inline constexpr UP InsRelay = 0xFDA0, InsEnd = 0xFDB0;              // near page after merchant-sell (..0xFDA0), checked zero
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
// optional (a miss leaves the wait and the owner test out; 锁定 still works): the record insert, the local id and its use
inline constexpr Site kInsert{0x57D186, {0xE8, 0x35, 0x32, 0x00, 0x00}};
inline constexpr Guard kOwnGuards[] = {
    {InsertRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x20, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83}, 16},
    {LocalIdRva, {0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x74, 0x07, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0x60, 0x50, 0x33}, 16},
    {0x580A74, {0x48, 0x8B, 0x0D, 0xCD, 0x67, 0x69, 0x03}, 7},                                        // mov rcx,[LocalIdSlotRva]
    {0x580AAE, {0xE8, 0x7D, 0xD6, 0x57, 0x00, 0x41, 0x3B, 0x86, 0xD0, 0x00, 0x00, 0x00}, 12},         // call LocalId; cmp eax,[node+0xD0]
    {0x5826E0, {0x48, 0x8D, 0x4F, 0x78, 0x48, 0x8D, 0x55, 0x30}, 8},                                  // Find: the id at node+0x78
    {0x5743E1, {0x41, 0x8B, 0x46, 0x5C}, 4},                                                          // serializer: the net id (desc+0x5C)
};
// optional (a miss leaves the mark out): the light calls, their two slots at the orb maker, the manager slot, the list walk
inline constexpr Guard kGlowGuards[] = {
    {0xED6CF0, {0x33, 0xC0, 0x83, 0x79, 0x10, 0x03, 0x0F, 0x95, 0xC0, 0xC3}, 10},                     // live: state +0x10 != 3
    {SfxMakeRva, {0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x49, 0x8B, 0xC0, 0x48, 0x8B, 0xDA}, 16},
    {SfxHookRva, {0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x74, 0x0A, 0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0, 0x98, 0x00}, 16},
    {SfxLiveRva, {0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x0F, 0x85}, 8},
    {SfxEndRva, {0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x74}, 16},
    {0x57B60F, {0x48, 0x8B, 0x0D, 0x82, 0xEA, 0x6A, 0x03}, 7},                                        // orb maker: mov rcx,[SfxMgrSlotRva]
    {0x57B649, {0x4C, 0x8B, 0x0D, 0x40, 0xA8, 0x43, 0x03, 0x49, 0x83, 0xC1, 0x30}, 11},               // mov r9,[SfxCtxSlotRva]; add r9,0x30
    {0x57B86D, {0x48, 0x8D, 0x4F, 0x08, 0xE8}, 5},                                                    // the object's count at +8
    {0x57B87D, {0x49, 0x8B, 0xD6, 0x48, 0x8B, 0xCE, 0xE8}, 7},                                        // hook(handle, object node+0xF0)
    {0x7C76FE, {0x48, 0x8B, 0x0D, 0x63, 0x94, 0x44, 0x03}, 7},                                        // HUD: mov rcx,[OrbsSlotRva]
    {0xC36594, {0x48, 0x8B, 0x0D, 0xCD, 0xA5, 0xFD, 0x02}, 7},                                        // frame walk: mov rcx,[OrbsSlotRva]
    {0x5826D4, {0x48, 0x8B, 0x7E, 0x38}, 4},                                                          // Find: first type-1 node
    {0x5826F1, {0x48, 0x8B, 0x3F}, 3},                                                                // Find: next = [node]
};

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
std::atomic<bool> on{}, creditOn{};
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
// net = the net id (+0x7C), owner = the dropper's local id (+0xD0, type-1 ids only)
struct Orb { bool ok = false; U32 item = 0; int rarity = -1; std::uint16_t flags = 0; U32 net = 0, owner = 0; };
inline Orb Look(UP orbs, U32 id) noexcept {
    Orb o;
    __try {
        const UP rec = Fn<UP(__fastcall*)(UP, U32)>(FindRva)(orbs, id);
        if (!rec || Read<U8>(rec + 0x20) != 1) return o;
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

// ---- when each orb was made (the insert hook), this machine's local id, the locks (ours + the teammates')
inline std::atomic<bool> stampOn{};   // the insert hook and the local id are in (kOwnGuards)
struct Made { U32 id = 0, net = 0; ULONGLONG at = 0; };
inline SRWLOCK madeLock = SRWLOCK_INIT;
inline std::array<Made, 256> made{};
inline U32 madeNext = 0;
inline std::atomic<U32> madeN{};
inline void Stamp(U32 id, U32 net) noexcept {
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockExclusive(&madeLock);
    made[madeNext] = Made{id, net, now}; madeNext = (madeNext + 1) % static_cast<U32>(made.size());
    ReleaseSRWLockExclusive(&madeLock);
    if (madeN.fetch_add(1, std::memory_order_relaxed) < 30) Log("WEAPON_SELL_MADE|id=%08x|net=%08x", id, net);
}
inline ULONGLONG MadeAt(U32 id) noexcept {   // 0 = not seen being made (older than the ring, or before the hook)
    ULONGLONG at = 0;
    AcquireSRWLockShared(&madeLock);
    for (const Made& m : made) if (m.at && m.id == id && m.at > at) at = m.at;
    ReleaseSRWLockShared(&madeLock);
    return at;
}
inline bool LocalId(U32& out) noexcept {
    if (!stampOn.load(std::memory_order_relaxed)) return false;
    __try {
        const UP slot = Read<UP>(imageBase + LocalIdSlotRva);
        if (!slot || !Read<UP>(slot)) return false;
        out = Fn<U32(__fastcall*)(UP)>(LocalIdRva)(slot);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
enum class Drop : U8 { Other, Own, Mate };
inline Drop DropOf(U32 id, const Orb& o, U32* local = nullptr) noexcept {
    if ((id & 0xF) != 1) return Drop::Other;
    U32 me = 0;
    if (!LocalId(me)) return Drop::Own;   // No owner test is available.
    if (local) *local = me;
    return o.owner == me ? Drop::Own : Drop::Mate;
}
inline ULONGLONG WaitLeft(U32 id, const Orb& o) noexcept {   // ms the ground sale still waits (a teammate's 紫+ drop only)
    if (DropOf(id, o) != Drop::Mate || Reached(o.rarity, Level(o.item)) < kMateRarity) return 0;
    const ULONGLONG at = MadeAt(id), now = GetTickCount64();
    return at && now - at < kMateMs ? kMateMs - (now - at) : 0;
}

#pragma pack(push, 1)
struct Key { U32 net, id; };   // id: the sender's record id (its low nibble = the type)
struct LockMsg { relic_sys::peers::Head h; U8 merchant, n, pad[2]; Key k[kMaxLocks]; };   // sent as 32 + 8 n
#pragma pack(pop)
static_assert(sizeof(Key) == 8 && sizeof(LockMsg) == 32 + 8 * kMaxLocks);
inline constexpr U32 kLockHead = U32(sizeof(LockMsg) - sizeof(Key) * kMaxLocks);
struct Mate { std::uint64_t steam = 0; ULONGLONG at = 0; bool merchant = false; U8 n = 0; Key k[kMaxLocks]{}; };
inline SRWLOCK lockLock = SRWLOCK_INIT;
inline Key ownLocks[kMaxLocks]{}; inline U32 ownN = 0, ownNext = 0;   // our locks, the oldest goes first
inline Mate mates[6]{};
inline bool ownDirty = false;
inline U32 lockSeq = 0; inline ULONGLONG lockSentAt = 0; inline bool merchantSent = false;
inline std::atomic<U32> peerLines{};
inline bool Same(const Key& k, U32 net, U32 id) noexcept {
    if (k.net && net) return k.net == net && (k.id & 0xF) == (id & 0xF);
    return k.id == id;
}
inline U8 LockOf(U32 net, U32 id) noexcept {   // 0 none, 1 ours, 2 a teammate's
    const ULONGLONG now = GetTickCount64();
    U8 hit = 0;
    AcquireSRWLockShared(&lockLock);
    for (U32 i = 0; i < ownN && !hit; ++i) if (Same(ownLocks[i], net, id)) hit = 1;
    for (const Mate& m : mates) {
        if (hit || !m.steam || now - m.at > kPeerStaleMs) continue;
        for (U32 i = 0; i < m.n && !hit; ++i) if (Same(m.k[i], net, id)) hit = 2;
    }
    ReleaseSRWLockShared(&lockLock);
    return hit;
}
inline bool Locked(U32 net, U32 id) noexcept { return LockOf(net, id) != 0; }
// what 锁定 may hold: a player's drop (type 1, whoever dropped it) of 紫 or better
inline bool Lockable(U32 id, int rarity, U32 item) noexcept { return (id & 0xF) == 1 && Reached(rarity, Level(item)) >= kMateRarity; }
inline bool LockableItem(U32 id, U32 item) noexcept {
    if ((id & 0xF) != 1) return false;
    __try { return Lockable(id, Rarity(item), item); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool AnyLock() noexcept {
    const ULONGLONG now = GetTickCount64();
    AcquireSRWLockShared(&lockLock);
    bool any = ownN != 0;
    for (const Mate& m : mates) any |= m.steam && m.n && now - m.at <= kPeerStaleMs;
    ReleaseSRWLockShared(&lockLock);
    return any;
}
inline bool MateMerchant() noexcept {   // a teammate on this Core carries 任务：流浪商人
    const ULONGLONG now = GetTickCount64();
    bool any = false;
    AcquireSRWLockShared(&lockLock);
    for (const Mate& m : mates) any |= m.steam && m.merchant && now - m.at <= kPeerStaleMs;
    ReleaseSRWLockShared(&lockLock);
    return any;
}
// alone, a ground sale never waits. Teammates = the room the other Core parts use
// (RelicEngine's 12 s rule) or a teammate's Core heard on type 13.
inline bool Together() noexcept {
    if (sinner_invasion::coop::party.count > 1) return true;
    const ULONGLONG now = GetTickCount64();
    bool any = false;
    AcquireSRWLockShared(&lockLock);
    for (const Mate& m : mates) any |= m.steam && now - m.at <= kPeerStaleMs;
    ReleaseSRWLockShared(&lockLock);
    return any;
}
inline void AddLock(U32 net, U32 id) noexcept {
    AcquireSRWLockExclusive(&lockLock);
    bool have = false;
    for (U32 i = 0; i < ownN && !have; ++i) have = Same(ownLocks[i], net, id);
    if (!have) {
        ownLocks[ownNext] = Key{net, id}; ownNext = (ownNext + 1) % kMaxLocks; if (ownN < kMaxLocks) ++ownN;
        ownDirty = true;
    }
    ReleaseSRWLockExclusive(&lockLock);
}
inline void RemoveLock(U32 net, U32 id) noexcept {   // 解锁: ours only; the order (oldest first) stays
    AcquireSRWLockExclusive(&lockLock);
    Key keep[kMaxLocks]{}; U32 m = 0;
    const U32 first = ownN < kMaxLocks ? 0 : ownNext;
    for (U32 i = 0; i < ownN; ++i) { const Key& k = ownLocks[(first + i) % kMaxLocks]; if (!Same(k, net, id)) keep[m++] = k; }
    if (m != ownN) {
        for (U32 i = 0; i < kMaxLocks; ++i) ownLocks[i] = i < m ? keep[i] : Key{};
        ownN = m; ownNext = m % kMaxLocks; ownDirty = true;
    }
    ReleaseSRWLockExclusive(&lockLock);
}

// what the use line offers on this orb
enum class Act : U8 { None, Sell, Held, Lock, Unlock };   // Held = 已锁定
struct View { Act act = Act::None; Orb o; };
inline View Decide(UP orbs, U32 id) noexcept {
    View v;
    if (!on.load(std::memory_order_relaxed)) return v;
    const bool seller = relic_sys::items::merchantQuest.load(std::memory_order_relaxed);
    if (!seller && !MateMerchant()) return v;   // the native prompt
    v.o = Look(orbs, id);
    if (!v.o.ok) return v;
    const bool can = Lockable(id, v.o.rarity, v.o.item);
    const U8 lock = can ? LockOf(v.o.net, id) : 0;
    if (seller) v.act = lock || (Together() && WaitLeft(id, v.o)) ? Act::Held : Act::Sell;
    else if (can) v.act = lock == 1 ? Act::Unlock : lock ? Act::Held : Act::Lock;
    return v;
}

//---- HUD: the 「使用」 line (predicate, then its text)
inline Act hudAct = Act::None;   // HUD thread: set by HudUse, read by HudText right after it
bool __fastcall HudUseHook(UP orbs, U32 id) {
    hudAct = Act::None; hudSell = false;
    if (Fn<UsableFn>(UsableRva)(orbs, id)) return true;
    const View v = Decide(orbs, id);
    if (id != seenId && v.o.item) {
        seenId = id;
        if (seen.fetch_add(1, std::memory_order_relaxed) < 60) {
            U32 local = 0; const Drop d = DropOf(id, v.o, &local);
            Log("WEAPON_SELL_SEEN|id=%08x|ok=%u|item=%08x|rarity=%d|flags=%04x|net=%08x|owner=%08x|local=%08x|drop=%u|wait=%llu|mates=%u|act=%u",
                id, unsigned(v.o.ok), v.o.item, v.o.rarity, unsigned(v.o.flags), v.o.net, v.o.owner, local, unsigned(d),
                static_cast<unsigned long long>(WaitLeft(id, v.o)), unsigned(Together()), unsigned(v.act));
        }
    }
    if (v.act == Act::None) return false;
    hudAct = v.act; hudSell = v.act == Act::Sell;
    hudArmed = hudSell && v.o.rarity >= kGold && Armed(id);
    return true;
}
void* __fastcall HudTextHook(void* out, int id) {
    switch (hudAct) {
    case Act::Sell: return hudArmed ? Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kConfirmText)) : Fn<TextFn>(KgTextRva)(out, static_cast<int>(kSellText));
    case Act::Lock: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kLockText));
    case Act::Held: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kHeldText));
    case Act::Unlock: return Fn<TextFn>(MenuTextRva)(out, static_cast<int>(kUnlockText));
    default: return Fn<TextFn>(AbTextRva)(out, id);
    }
}
// ---- the candidate list: lets the use key act on a weapon orb (卖出 / 锁定; on 已锁定 it does nothing, rather than fall through
// to the quick item the same key uses)
bool __fastcall CandUseHook(UP orbs, U32 id) {
    if (Fn<UsableFn>(UsableRva)(orbs, id)) return true;
    return Decide(orbs, id).act != Act::None;
}
// ---- the use key on an orb: 锁定, or pick it with kSellMode (gold: the first press arms)
void __fastcall UsePickHook(UP orbs, U32 id, int mode) {
    if (!on.load(std::memory_order_relaxed) || Fn<UsableFn>(UsableRva)(orbs, id)) { Fn<PickFn>(PickRva)(orbs, id, mode); return; }
    const View v = Decide(orbs, id);
    const Orb& o = v.o;
    if (v.act == Act::None) { Fn<PickFn>(PickRva)(orbs, id, mode); return; }
    if (v.act == Act::Held) {
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_HELD|id=%08x|net=%08x|item=%08x", id, o.net, o.item);
        return;
    }
    if (v.act == Act::Unlock) {
        RemoveLock(o.net, id);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_UNLOCK|id=%08x|net=%08x|item=%08x", id, o.net, o.item);
        return;
    }
    if (v.act == Act::Lock) {
        AddLock(o.net, id);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_LOCK|id=%08x|net=%08x|item=%08x", id, o.net, o.item);
        return;
    }
    if (o.rarity >= kGold && !Armed(id)) {
        armedId.store(id, std::memory_order_relaxed); armedAt.store(GetTickCount64(), std::memory_order_relaxed);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_ARM|id=%08x|item=%08x", id, o.item);
        return;
    }
    armedId.store(0xFFFFFFFFu, std::memory_order_relaxed);
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("WEAPON_SELL_PICK|id=%08x|item=%08x|rarity=%d", id, o.item, o.rarity);
    Fn<PickFn>(PickRva)(orbs, id, kSellMode);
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
    int before = 0, after = 0;
    const UP data = LocalData();
    Credit(data, price, before, after);
    if (taken) *taken = count;   // all of it: nothing goes back on the ground
    if (out31) *out31 = 0;
    const bool hud = RuneHud(after - before), fx = SellEffect();
    SellSound(); sold.fetch_add(1, std::memory_order_relaxed); relic_sys::items::MerchantEarned(after - before);
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
        Log("WEAPON_SELL|sold|item=%08x|rarity=%d|level=%d|price=%d|runes=%d->%d|data=%u|hud=%u|fx=%u|merchant_runes=%u", item, rarity, level, price, before, after,
            unsigned(data != 0), unsigned(hud), unsigned(fx), relic_sys::items::merchantRunes.load());
    return false;   //no 「获得」 popup
}
// ---- the record insert in the record maker (every orb made here or arriving from the network): stamp it
UP __fastcall InsertHook(UP orbs, UP desc) {
    const UP node = Fn<UP(__fastcall*)(UP, UP)>(InsertRva)(orbs, desc);
    if (node) {
        U32 id = 0, net = 0; bool ok = false;
        __try { id = Read<U32>(node + 0x78); net = Read<U32>(node + 0x7C); ok = true; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (ok) Stamp(id, net);
    }
    return node;
}

// ---- the locked mark (game thread: RelicPeers Tick, every 100 ms)
inline std::atomic<bool> glowOn{};   // kGlowGuards passed
struct Mark { UP node = 0; U32 id = 0; UP obj = 0; UP light = 0; int pick = -1; bool seen = false; };
inline Mark marks[64]{}; inline U32 markN = 0;
inline std::atomic<U32> glowLines{};
inline void MarkEnd(Mark& m) noexcept {   // the light off, then our reference to the object
    __try {
        if (m.light) Fn<void(__fastcall*)(UP*)>(SfxEndRva)(&m.light);
        if (m.obj && _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(m.obj + 8), -1) == 1)
            reinterpret_cast<void(__fastcall*)(UP)>(Read<UP>(Read<UP>(m.obj)))(m.obj);   // the last one: vtable[0], as 0x140580B20
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    m.light = 0; m.obj = 0;
}
inline bool MarkLive(Mark& m) noexcept {
    __try { return m.light && Fn<U8(__fastcall*)(UP*)>(SfxLiveRva)(&m.light) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool MarkMake(Mark& m, UP obj, int pick) noexcept {
    __try {
        const UP mgr = Read<UP>(imageBase + SfxMgrSlotRva), ctx = Read<UP>(imageBase + SfxCtxSlotRva);
        if (!mgr || !ctx) return false;
        U32 sfx = kMarkFx[pick]; UP light = 0;
        Fn<UP*(__fastcall*)(UP, UP*, U32*, UP)>(SfxMakeRva)(mgr, &light, &sfx, ctx + 0x30);
        if (!light) return false;
        if (!Fn<U8(__fastcall*)(UP*)>(SfxLiveRva)(&light)) { Fn<void(__fastcall*)(UP*)>(SfxEndRva)(&light); return false; }
        _InterlockedExchangeAdd(reinterpret_cast<volatile long*>(obj + 8), 1);
        m.obj = obj; m.light = light; m.pick = pick;
        Fn<void(__fastcall*)(UP*, UP)>(SfxHookRva)(&m.light, obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void MarkWalk(int g) noexcept {   // g = markPick
    UP mgr = 0;
    __try { mgr = Read<UP>(imageBase + OrbsSlotRva); } __except (EXCEPTION_EXECUTE_HANDLER) { mgr = 0; }
    if (!mgr) return;
    constexpr U32 kLists[4] = {0x38, 0x58, 0x68, 0x78};
    U32 walked = 0;
    for (const U32 off : kLists) {
        UP n = 0;
        __try { n = Read<UP>(mgr + off); } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; }
        while (n && walked++ < 2048) {
            U32 id = 0, net = 0, item = 0; UP obj = 0, next = 0; bool weapon = false;
            __try {
                next = Read<UP>(n); item = Read<U32>(n + 0x28);
                weapon = Read<U8>(n + 0x20) == 1 && (item >> 28) == 0 && !(Read<std::uint16_t>(n + 0xCA) & 0x180);
                id = Read<U32>(n + 0x78); net = Read<U32>(n + 0x7C); obj = Read<UP>(n + 0xF0);
            } __except (EXCEPTION_EXECUTE_HANDLER) { break; }
            if (weapon) {
                Mark* e = nullptr;
                for (U32 i = 0; i < markN; ++i) if (marks[i].node == n && marks[i].id == id) { e = &marks[i]; break; }
                const bool want = g >= 0 && obj && Locked(net, id) && LockableItem(id, item), fresh = !e || e->pick != g;
                if (e && e->light && (!want || e->obj != obj || e->pick != g || !MarkLive(*e))) MarkEnd(*e);   // unlocked / remade / switched / played out
                if (want) {
                    if (!e && markN < std::size(marks)) { e = &marks[markN++]; *e = Mark{n, id}; }
                    if (e) {
                        e->seen = true;
                        if (!e->light && MarkMake(*e, obj, g) && fresh && glowLines.fetch_add(1, std::memory_order_relaxed) < 60)
                            Log("WEAPON_SELL_MARK|id=%08x|net=%08x|fx=%u", id, net, kMarkFx[g]);
                    }
                }
            }
            n = next;
        }
    }
}
inline void MarkTick() noexcept {
    if (!glowOn.load(std::memory_order_relaxed)) return;
    const int g = markPick.load(std::memory_order_relaxed);
    if (!markN && (g < 0 || !AnyLock())) return;
    for (U32 i = 0; i < markN; ++i) marks[i].seen = false;
    MarkWalk(g);
    U32 k = 0;
    for (U32 i = 0; i < markN; ++i) {
        if (marks[i].seen && marks[i].light) marks[k++] = marks[i];
        else MarkEnd(marks[i]);   // picked up, gone, unlocked, or the light did not come up
    }
    markN = k;
}

void Tick(ULONGLONG now) noexcept {   // RelicPeers.inc: every 100 ms on the game thread, alone too
    (void)now;
    MarkTick();
}

// ---- RelicPeers type 13 (declared in RelicPeers.inc): our locks and the merchant bit, every 2 s and at once on change
void PeerTick(const sinner_invasion::coop::PartyV1& p, ULONGLONG now) noexcept {
    const bool merchant = on.load(std::memory_order_relaxed) && relic_sys::items::merchantQuest.load(std::memory_order_relaxed);
    LockMsg m{};
    AcquireSRWLockExclusive(&lockLock);
    const bool due = ownDirty || merchant != merchantSent || now - lockSentAt >= kPeerEveryMs;
    if (due) {
        m.n = static_cast<U8>(ownN);
        for (U32 i = 0; i < ownN; ++i) m.k[i] = ownLocks[i];
        ownDirty = false; merchantSent = merchant; lockSentAt = now;
    }
    ReleaseSRWLockExclusive(&lockLock);
    if (!due) return;
    m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(kPeerType), p, ++lockSeq);
    m.merchant = merchant ? 1 : 0;
    relic_sys::peers::SendAll(p, &m, kLockHead + U32(m.n) * U32(sizeof(Key)));
}
bool PeerTake(std::uint64_t from, const U8* buf, int n) noexcept {
    if (n < int(kLockHead) || n > int(sizeof(LockMsg))) return false;
    LockMsg m{}; memcpy(&m, buf, std::size_t(n));
    if (m.h.type != kPeerType || m.n > kMaxLocks || n != int(kLockHead + U32(m.n) * U32(sizeof(Key)))) return false;
    const ULONGLONG now = GetTickCount64();
    bool changed = false;
    AcquireSRWLockExclusive(&lockLock);
    Mate* slot = nullptr; Mate* oldest = &mates[0];
    for (Mate& x : mates) { if (x.steam == from) { slot = &x; break; } if (x.at < oldest->at) oldest = &x; }
    if (!slot) slot = oldest;
    changed = slot->steam != from || slot->merchant != (m.merchant != 0) || slot->n != m.n || memcmp(slot->k, m.k, sizeof(Key) * m.n) != 0;
    slot->steam = from; slot->at = now; slot->merchant = m.merchant != 0; slot->n = m.n;
    memcpy(slot->k, m.k, sizeof(Key) * m.n);
    ReleaseSRWLockExclusive(&lockLock);
    if (changed && peerLines.fetch_add(1, std::memory_order_relaxed) < 120)
        Log("WEAPON_SELL_PEER|from=%llx|merchant=%u|locks=%u|last=%08x/%08x", static_cast<unsigned long long>(from), unsigned(m.merchant),
            unsigned(m.n), m.n ? m.k[m.n - 1].net : 0u, m.n ? m.k[m.n - 1].id : 0u);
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
    // optional: the record insert (the wait) and the local id (own / teammate's drop)
    bool own = true; for (UP i = InsRelay; i < InsEnd; ++i) own &= memory[i] == 0;
    if (!own) Log("WEAPON_SELL_WAIT_DISABLED|near_page_taken");
    if (own && !ExactGuard(kInsert.rva, kInsert.b, sizeof kInsert.b)) { own = false; Log("WEAPON_SELL_WAIT_DISABLED|site=%llx", static_cast<unsigned long long>(kInsert.rva)); }
    for (const Guard& g : kOwnGuards) if (own && !ExactGuard(g.rva, g.b, g.n)) { own = false; Log("WEAPON_SELL_WAIT_DISABLED|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    if (own) {
        Code relay; relay.absolute(reinterpret_cast<UP>(&InsertHook));
        auto patch = relay.b.size() <= InsEnd - InsRelay ? JumpPatch(imageBase + kInsert.rva, kInsert.b, 5, start + InsRelay) : Patch{};
        if (patch.address) { memcpy(memory + InsRelay, relay.b.data(), relay.b.size()); patch.after[0] = 0xE8; mine.push_back(patch); }
        else { own = false; Log("WEAPON_SELL_WAIT_DISABLED|patch"); }
    }
    bool lit = true;
    for (const Guard& g : kGlowGuards) if (lit && !ExactGuard(g.rva, g.b, g.n)) { lit = false; Log("WEAPON_SELL_MARK_DISABLED|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    bool paid = true;
    for (const Guard& g : kCreditGuards) if (paid && !ExactGuard(g.rva, g.b, g.n)) { paid = false; Log("WEAPON_SELL_CREDIT_BARE|guard=%llx", static_cast<unsigned long long>(g.rva)); }
    patches.insert(patches.end(), mine.begin(), mine.end());
    on = true; stampOn = own; glowOn = lit; creditOn = paid;
    Log("WEAPON_SELL_PREPARED|ground_with_quest|mode=%x|text=%u,%u|price=%d,%d,%d,%d|level=half|ask=gold|feedback=hud%d,slot%d,fx%u|wait=%u,mate%llu,rarity%d|lock=%u,%u,%u,player_drop_rarity%d|mark=%u,%u|credit=%s",
        kSellMode, kSellText, kConfirmText, kPrice[0], kPrice[1], kPrice[2], kPrice[3], kRuneGainType, kSoundSlot, kSellEffect,
        unsigned(own), static_cast<unsigned long long>(kMateMs), kMateRarity, kLockText, kHeldText, kUnlockText, kMateRarity, unsigned(lit), kMarkFx[0], paid ? "native" : "bare");
    return true;
}
}   // namespace weapon_sell
