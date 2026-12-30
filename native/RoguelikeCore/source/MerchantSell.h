#pragma once
// 商人处出售 (
// equipped weapons:; gold asks first as before).
// Since the list's 出售武器 row opens it (RelicShop.inc SellRow; esd; the
// talk menu 购买／出售／离开 is gone): the merchant's script raises kSellFlag and opens the reinforce menu (c1_24(0), the smithing
// table's call), clearing the flag once it closes. This makes that menu a sale menu.
// Static RE, exe 0x69E0DC2A (re/):
//   CS::ReinforceWeaponDialog, vtable 0x142C56210 (-> ReinforceWeaponDialogBase -> EquipDialogBase -> the menu dialog base
//   0x14078A890: job runner +0x10, component stack +0x50). The slots taken (each keeps the original for other menus):
//    1  deleting dtor 0x140984220 (dlg, flags): forgets the sale menu and clears kSellFlag (a talk cut short never runs its
//       clear, the menu is closed by force; the next smithing table must not sell). Not when the script closed it (below).
//    25 0x140984270 (dlg, item, row, index): loads a row into a menu item (base 0x14097D250), then reinforceable? (0x1408B8C10)
//       -> its cost, else greyed ([item+4] |= 2). Sale: the base load; a row that cannot be sold is left out (false); the
//       row's MenuTradeCost (item+0x18: +8 kind 0 = runes, +0xC amount, +0x10 material vector, +0x30 layout 0) = runes x the price.
//    39 0x140984370 (Arxan-wrapped; dlg, row): can this row be picked (slot 28 = !39 greys a row). [row+4] is the inventory
//       index, not a handle: the native body (and every sibling dialog's, e.g. 0x1409843B0) loads the item as the base load
//       does, 0x140825BF0(&holder) then 0x140825730(&holder, item, [row+4]). Sale: that item, sellable.
//       Treating [row+4] as a handle greys out every row.
//    20 Keep the selected item's native panel. Displaying the price in its cost block
//       also displays the 强化前→强化后 arrow. The call at kPanel reports that the weapon
//       cannot be reinforced, hiding the cost block and arrow. Slot 40 shows
//       the price of a gold weapon in the confirmation prompt.
//    40 0x1409845C0 (dlg): confirm. Native: selected row (0x14097DAC0), busy (vt+0xD8), fists (0x1406A50C0) refuse with the
//       buzz; the selected weapon's item is dlg+0x22F8 (index +0x50, packed +0x54, handle +0x58). Sale: the same checks, then
//       the sale job on the job runner; 金 after the relic sale's yes/no 0x140817D30 (CL_Dialogues_dlc01 kConfirmMsg: the name and
//       the price).
//   Call sites: the panel 0x1409848DB (slot 20 asks reinforceable? of dlg+0x22F8 to show 强化前／强化后 and the cost): no, in a
//   sale menu, so it shows the weapon alone. The text builder 0x1407B1A00 -> MsgRepository 0x140E5B070(repo, category, id, 0)
//   at 0x1407B1AF4: CL_MenuText (200) 101011 强化武器 reads 136034 卖出 while a sale menu is up (the title, if it comes this way).
// Sellable: a weapon (packed >> 28 == 0) of this player, inventory state (0x1401F3CE0) 0 free or 1 equipped (2 = may not be
// thrown away, 3 = busy), not fists, not ammunition (wepType 81 / 83 / 85 / 86). An equipped one is unequipped first like the
// native discard job 0x140807A60 does (slot 0x1401F1A40(egd, index), weapon slots 0..5 -> 0x1407EDDF0(slot, 0)), then removed
// (0x1407E9170(item, 1), as the relic sale). Runes, HUD, sound, effect and the price (rarity and +N; +50 / +100 / +175 / +225 / +275 % with 任务：流浪商人)
// are the ground sale's, for everyone once anybody in the room has the line (WeaponSell.h; since  paid through the native credit, so they count as runes earned); the runes of every sale count for the quest. dlg+0x2642 = 1 rebuilds the list (as the native
// reinforce and discard do).
namespace merchant_sell {
inline constexpr int kSellFlag = 91960;                    // EventFlag (reserved for this task): raised by the merchant talk
inline constexpr U32 kConfirmMsg = 98988602;               // CL_Dialogues_dlc01: 将以<?sellLobbyCurrency?>卢恩，卖出<?itemName?>。您确定吗？
                                                           // (98988600 is weapon-sell's reservation in zhocn / engus, never written)
inline constexpr int kTitleText = 101011, kSaleTitle = 136034, kMenuText = 200;   // CL_MenuText 强化武器 -> 卖出
inline constexpr UP VtRva = 0x2C56210;
inline constexpr int kSlotDtor = 1, kSlotItem = 25, kSlotPick = 39, kSlotConfirm = 40;
inline constexpr UP DtorRva = 0x984220, ItemRva = 0x984270, PickRva = 0x984370, ConfirmRva = 0x9845C0,
                    BaseFilterRva = 0x97D250, SelectedRva = 0x97DAC0, LockedRva = 0x6A50C0, ReinforceableRva = 0x8B8C10,
                    InvStateRva = 0x1F3CE0, BuildItemRva = 0x8B9A70, DestroyItemsRva = 0x1FA350, RemoveRva = 0x7E9170,
                    SlotOfRva = 0x1F1A40, UnequipRva = 0x7EDDF0, DlgTextRva = 0x7AB100, ItemNameRva = 0x8BAA10,
                    SubNameRva = 0x7AE380, SubCurrencyRva = 0x7ADFD0, YesNoRva = 0x817D30, FnJobRva = 0x210890,
                    CopyRefRva = 0x80B770, ThenRva = 0x80B7B0, RunRva = 0x80D270, StrDtorRva = 0x2150B70, MsgGetRva = 0xE5B070;
inline constexpr UP HolderRva = 0x825BF0, ItemAtRva = 0x825730;   // the item at an inventory index (slots 25 / 39)
inline constexpr UP StrVtblRva = 0x2BDA010, ErrSoundRva = 0x2C38410, DlgOptsRva = 0x2C39024;
inline constexpr UP ItemOff = 0x22F8, RefreshOff = 0x2642, BusySlotOff = 0xD8;
inline constexpr UP Relay = 0xFD80, Stride = 0x10, End = 0xFDA0;   // near page after WeaponSell (..0xFD80), checked zero
struct Site { UP rva; U8 b[5]; };
inline constexpr Site kPanel{0x9848DB, {0xE8, 0x30, 0x43, 0xF3, 0xFF}}, kTitle{0x7B1AF4, {0xE8, 0x77, 0x95, 0x6A, 0x00}};
struct Guard { UP rva; U8 b[16]; std::size_t n; };
inline constexpr Guard kGuards[] = {
    {BaseFilterRva, {0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x78, 0x01, 0x00, 0x00}, 16},
    {SelectedRva, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x81, 0xC1, 0xF8, 0x18, 0x00, 0x00}, 16},
    {LockedRva, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0xDA, 0x85, 0xC9, 0x74, 0x49, 0x83, 0xE9, 0x01, 0x74}, 16},
    {ReinforceableRva, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x50, 0x8B, 0x41, 0x54, 0x48, 0x8B, 0xD9, 0x83, 0xF8, 0xFF, 0x0F}, 16},
    {InvStateRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x8B}, 16},
    {BuildItemRva, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x55, 0x53, 0x57, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x50, 0x48}, 16},
    {DestroyItemsRva, {0x48, 0x3B, 0xCA, 0x74, 0x7A, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56}, 16},
    {RemoveRva, {0xE9, 0xBB, 0x19, 0x00, 0x00}, 5},
    {SlotOfRva, {0x85, 0xD2, 0x78, 0x39, 0x33, 0xC0, 0x4C, 0x8D, 0x41, 0x08, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00}, 16},
    {UnequipRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48}, 16},
    {DlgTextRva, {0x48, 0x89, 0x4C, 0x24, 0x08, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9, 0xC7, 0x44, 0x24}, 16},
    {ItemNameRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x54, 0x24, 0x10, 0x57, 0x48, 0x81, 0xEC, 0x10, 0x01}, 16},
    {SubNameRva, {0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA, 0xC7, 0x44, 0x24}, 16},
    {SubCurrencyRva, {0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA, 0xC7, 0x44, 0x24}, 16},
    {YesNoRva, {0xE9, 0x43, 0xF2, 0x5C, 0x00}, 5},
    {FnJobRva, {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x55, 0x57, 0x41, 0x54, 0x41, 0x56}, 16},
    {CopyRefRva, {0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA, 0xC7, 0x44, 0x24}, 16},
    {ThenRva, {0x4C, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56}, 16},
    {RunRva, {0xE9, 0xF0, 0xA2, 0xC4, 0xFF}, 5},
    {StrDtorRva, {0x48, 0x8D, 0x05, 0xC1, 0x93, 0xA8, 0x00, 0x48, 0x89, 0x01, 0xC3}, 11},
    {DtorRva, {0xE9, 0xEB, 0x3D, 0x3E, 0x05}, 5},
    {ItemRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x48}, 16},
    {PickRva, {0xE9, 0x23, 0xA3, 0xA3, 0x04}, 5},
    {ConfirmRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24}, 16},
    {MsgGetRva, {0xE9, 0xD0, 0x38, 0x07, 0x01}, 5},
    {0x98460A, {0x44, 0x8B, 0x86, 0x4C, 0x23, 0x00, 0x00}, 7},   // confirm: mov r8d,[rsi+234Ch] (the selected packed id)
    {0x984644, {0x4C, 0x8D, 0xB6, 0xF8, 0x22, 0x00, 0x00}, 7},   // confirm: lea r14,[rsi+22F8h] (the selected weapon's item)
    {0x9848D4, {0x48, 0x8D, 0x8E, 0xF8, 0x22, 0x00, 0x00}, 7},   // panel: lea rcx,[rsi+22F8h], then the call kPanel
    {HolderRva, {0x48, 0x8B, 0x05, 0xB1, 0x94, 0x3E, 0x03, 0x48, 0x85, 0xC0, 0x74, 0x0E, 0x48, 0x8B, 0x80, 0xE8}, 16},
    {ItemAtRva, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x57, 0x48, 0x8B, 0xEC}, 16},
    {0x97D295, {0xE8, 0x56, 0x89, 0xEA, 0xFF, 0x44, 0x8B, 0x47, 0x04, 0x48, 0x8D, 0x54, 0x24, 0x50}, 14},   // base load: holder, [row+4], item
};

std::atomic<bool> on{};
std::atomic<UP> saleDlg{};
std::atomic<U32> lines{}, sold{}, titles{}, textN{};
//   (since the list row): the old menu's dtor can
// run after the script has closed it and raised the flag again for the next 出售 (s13 clears 91960 when the menu closes,
// s12 raises it >= 0.2 s later and opens c1_24(0)); its clear then took the new menu's flag before the new menu's first
// row load, and the new menu stayed a plain reinforce menu under the 卖出 title. scriptClosed = the tick saw the flag off
// while this sale menu was still ours: the script closed it, the flag is no longer the dtor's to clear.
std::atomic<bool> scriptClosed{};
std::atomic<std::uint64_t> closedAt{};
//  (diagnostic ca75be99): the game can drop the sale menu by itself 0.7 s after it opened
// (the script still in s12, flag on) and build the reinforce menu again 2.3 s later. The dtor took that for a talk cut short and
// cleared the flag at once, so the menu that stayed up was the plain reinforce menu (every weapon 已装备). Now a dtor not by the
// script only marks the clear; it happens kCutShortMs later unless a new sale menu took the flag over (or the script cleared it).
inline constexpr std::uint64_t kCutShortMs = 6000;
std::atomic<std::uint64_t> clearAt{};
std::atomic<U32> nativeLogs{};
inline U32 textSeen[48]{};   // the menu texts asked while a sale menu is up (logged once each)

using DtorFn = UP(__fastcall*)(UP, U32);
using ItemFn = bool(__fastcall*)(UP, UP, UP, int);
using PickFn = bool(__fastcall*)(UP, UP);
using ConfirmFn = void(__fastcall*)(UP);
using CanFn = bool(__fastcall*)(UP);
using MsgFn = UP(__fastcall*)(UP, int, int, int);

inline bool FlagOn() noexcept { return relic_sys::shop::FlagOn(kSellFlag); }
// the sale menu: the reinforce menu that is up while kSellFlag is on (taken on its first call, given up in its dtor). A new
// one takes over from an old one still waiting for its dtor (出售 picked again right after closing); the old dtor then
// leaves the flag alone.
inline bool Sale(UP dlg) noexcept {
    UP cur = saleDlg.load();
    if (cur == dlg) return true;
    if (!on.load(std::memory_order_relaxed) || !FlagOn()) return false;
    if (saleDlg.compare_exchange_strong(cur, dlg)) {
        scriptClosed.store(false);
        if (const std::uint64_t was = clearAt.exchange(0); was && lines.fetch_add(1, std::memory_order_relaxed) < 400)
            Log("MERCHANT_SELL_REOPENED|dlg=%llx|ms_after_close=%llu", static_cast<unsigned long long>(dlg),
                static_cast<unsigned long long>(GetTickCount64() + kCutShortMs - was));
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
            Log("MERCHANT_SELL_OPEN|dlg=%llx|was=%llx|merchant_runes=%u|quest=%d|mate=%d", static_cast<unsigned long long>(dlg), static_cast<unsigned long long>(cur),
                relic_sys::items::merchantRunes.load(), relic_sys::items::merchantQuest.load() ? 1 : 0, relic_sys::items::merchantMate.load() ? 1 : 0);
    }
    return saleDlg.load() == dlg;
}

// ---- MSVC std::function as the game uses it (WeaponSell): 0x38 bytes of storage, impl pointer at +0x38; ours live in place
struct alignas(8) NativeFn { U8 storage[0x38]; void* impl; };
struct Impl { const void* const* vt; UP dlg; U32 handle; int price; };
static_assert(sizeof(Impl) <= sizeof(NativeFn::storage));
inline void* __fastcall ImplCopy(const Impl* self, void* where) noexcept { auto* d = static_cast<Impl*>(where); *d = *self; return d; }
inline void* __fastcall ImplMove(Impl* self, void* where) noexcept { auto* d = static_cast<Impl*>(where); *d = *self; return d; }
inline const void* __fastcall ImplType(const Impl* self) noexcept { return self; }
inline void __fastcall ImplDelete(Impl* self, bool dealloc) noexcept { (void)self; (void)dealloc; }
inline const void* __fastcall ImplGet(const Impl* self) noexcept { return &self->dlg; }
inline void InitFn(NativeFn& f, const void* const* vt, UP dlg, U32 handle = 0, int price = 0) noexcept {
    memset(&f, 0, sizeof f);
    auto* i = reinterpret_cast<Impl*>(f.storage); i->vt = vt; i->dlg = dlg; i->handle = handle; i->price = price; f.impl = i;
}
inline void ResetFn(NativeFn& f) noexcept {
    if (!f.impl) return;
    auto vt = *static_cast<void* const* const*>(f.impl);
    reinterpret_cast<void(__fastcall*)(void*, bool)>(vt[4])(f.impl, f.impl != static_cast<void*>(f.storage));
    f.impl = nullptr;
}
// native text: +0 int, +8 string (vtable, +0x10 buffer, +0x28 inline buffer, +0x30 allocator)
struct alignas(16) Text { U8 b[0x80]; };
inline void DropText(Text& t) noexcept {
    *reinterpret_cast<UP*>(t.b + 8) = imageBase + StrVtblRva;
    const UP buf = *reinterpret_cast<UP*>(t.b + 0x10);
    if (buf != reinterpret_cast<UP>(t.b + 0x28)) {
        const UP alloc = *reinterpret_cast<UP*>(t.b + 0x30);
        if (alloc) reinterpret_cast<void(__fastcall*)(UP, UP)>(*reinterpret_cast<UP*>(*reinterpret_cast<UP*>(alloc) + 0x68))(alloc, buf);
    }
    Fn<void(__fastcall*)(void*)>(StrDtorRva)(t.b + 8);
}
inline void Release(UP& p) noexcept {   // DLReferenceCountObject: count at +8, the last release calls vtable[0]
    if (!p) return;
    if (_InterlockedExchangeAdd(reinterpret_cast<volatile long*>(p + 8), -1) == 1) reinterpret_cast<void(__fastcall*)(UP)>(*reinterpret_cast<UP*>(p))(p);
    p = 0;
}
struct SoundReq { int id, a, b, pad; UP p; };
inline void Buzz() noexcept {   // the native refusal (as the reinforce confirm's)
    SoundReq s{0x258, 2, 1, 0, imageBase + ErrSoundRva};
    __try { Fn<void(__fastcall*)(SoundReq*)>(weapon_sell::SoundRva)(&s); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

// ---- the weapon behind a menu item
struct alignas(8) MenuItem { U8 b[0x108]; };
struct Info { int index = -1, state = -1, rarity = -1, type = -1, level = 0; U32 packed = 0; };
inline UP WeaponRow(U32 packed) noexcept {   // EquipParamWeapon (the lookup drops the +N digits)
    alignas(8) U8 w[0x40]{};
    *reinterpret_cast<int*>(w) = -1; *reinterpret_cast<int*>(w + 0x10) = -1; *reinterpret_cast<int*>(w + 0x18) = -1;
    Fn<void(__fastcall*)(void*, int)>(weapon_sell::WeaponWrapRva)(w + 0x18, -1);
    Fn<void(__fastcall*)(void*, int)>(weapon_sell::WeaponRowRva)(w, static_cast<int>(packed & 0x0FFFFFFFu));
    return *reinterpret_cast<UP*>(w + 8);
}
inline bool Ammo(int type) noexcept { return type == 81 || type == 83 || type == 85 || type == 86; }
// from a loaded menu item (index +0x50, packed +0x54)
inline bool Load(UP item, Info& o) noexcept {
    const UP data = LocalData(); if (!data || !item) return false;
    o.index = Read<int>(item + 0x50); o.packed = Read<U32>(item + 0x54);
    if (o.index < 0 || (o.packed >> 28) != 0 || (o.packed & 0x0FFFFFFFu) == 0x0FFFFFFFu) return false;
    o.state = Fn<int(__fastcall*)(UP, int)>(InvStateRva)(data + 0x1D8, o.index);
    const UP row = WeaponRow(o.packed); if (!row) return false;
    o.rarity = Read<U8>(row + 0x240); o.type = Read<std::uint16_t>(row + 0x1A6); o.level = weapon_sell::Level(o.packed);
    return true;
}
inline bool Sellable(const Info& i) noexcept {
    if (i.rarity < 0 || Ammo(i.type) || !(i.state == 0 || i.state == 1)) return false;
    __try { return !Fn<bool(__fastcall*)(int, int)>(LockedRva)(0, static_cast<int>(i.packed & 0x0FFFFFFFu)); }   // fists
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool SellableItem(UP item, Info& i) noexcept {
    __try { return Load(item, i) && Sellable(i); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline int PriceOf(const Info& i) noexcept { return weapon_sell::Price(i.rarity, i.level); }
// builds the item for a handle (built: the caller drops it)
inline bool Look(U32 h, MenuItem& it, Info& i, bool& built) noexcept {
    if (!h) return false;
    U32 hh = h;
    Fn<void*(__fastcall*)(void*, U32*)>(BuildItemRva)(it.b, &hh); built = true;
    return *reinterpret_cast<U32*>(it.b + 0x58) == h && Load(reinterpret_cast<UP>(it.b), i);
}
inline void Drop(MenuItem& it, bool built) noexcept { if (built) Fn<void(__fastcall*)(void*, void*)>(DestroyItemsRva)(it.b, it.b + sizeof it.b); }
// the item at an inventory index, as the list loads it (slot 39's own body)
inline bool InspectIndex(int index, Info& i) noexcept {
    if (index < 0) return false;
    MenuItem it{}; bool ok = false, built = false;
    __try {
        UP holder = 0;
        Fn<UP*(__fastcall*)(UP*)>(HolderRva)(&holder);
        Fn<void*(__fastcall*)(UP*, void*, int)>(ItemAtRva)(&holder, it.b, index); built = true;
        ok = Load(reinterpret_cast<UP>(it.b), i) && i.index == index && Sellable(i);
        Drop(it, built);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return ok;
}

// ---- the sale (a job on the menu's runner; gold after the yes)
inline void SellNow(UP dlg, U32 h, int price) noexcept {
    MenuItem it{}; Info i; int removed = -1, before = 0, after = 0, slot = -1, was = -1; bool ok = false, built = false;
    weapon_sell::Cut cut;
    const UP data = LocalData();
    __try {
        if (data && Look(h, it, i, built) && Sellable(i) && PriceOf(i) >= price) {
            price = PriceOf(i);   // a teammate's sale may have raised it since the question
            was = i.state;
            if (i.state == 1) {   // equipped: off first, as the native discard job
                slot = Fn<int(__fastcall*)(UP, int)>(SlotOfRva)(data + 0x1D8, i.index);
                if (slot >= 0 && slot <= 5) {
                    Fn<void(__fastcall*)(int, bool)>(UnequipRva)(slot, false);
                    Drop(it, built); built = false; it = MenuItem{};
                    if (!Look(h, it, i, built)) i.state = -1;
                }
            }
            if (i.state == 0) {
                before = Read<int>(data + 0x6C);
                removed = Fn<int(__fastcall*)(void*, int)>(RemoveRva)(it.b, 1);
                if (removed == 1) { cut = weapon_sell::Split(i.packed, price); weapon_sell::Credit(data, cut.mine, before, after); ok = true; }   // counted as runes earned; split as on the ground
            }
        }
        Drop(it, built);
        *reinterpret_cast<U8*>(dlg + RefreshOff) = 1;   // the list is built again
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("MERCHANT_SELL_FAULT|h=%08x", h); return; }
    bool hud = false, fx = false;
    if (ok) {
        hud = weapon_sell::RuneHud(after - before); fx = weapon_sell::SellEffect(); weapon_sell::SellSound();
        relic_sys::items::MerchantEarned(price); sold.fetch_add(1, std::memory_order_relaxed);
    } else Buzz();
    if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
        Log("MERCHANT_SELL|%s|h=%08x|id=%u|rarity=%d|level=%d|state=%d|slot=%d|price=%d|mates=%u+%u|mine=%d|share=%d|extra=%d|removed=%d|runes=%d->%d|hud=%u|fx=%u|merchant_runes=%u",
            ok ? "sold" : "kept", h, i.packed, i.rarity, i.level, was, slot, price, cut.n[0], cut.n[1], cut.mine, cut.share, cut.extra, removed, before, after, unsigned(hud), unsigned(fx),
            relic_sys::items::merchantRunes.load());
}
inline void __fastcall SellCall(Impl* self) noexcept { if (self) SellNow(self->dlg, self->handle, self->price); }
inline void __fastcall QuietCall(Impl* self) noexcept { (void)self; }
inline const void* const kSellVt[6] = {reinterpret_cast<const void*>(&ImplCopy), reinterpret_cast<const void*>(&ImplMove),
    reinterpret_cast<const void*>(&SellCall), reinterpret_cast<const void*>(&ImplType), reinterpret_cast<const void*>(&ImplDelete),
    reinterpret_cast<const void*>(&ImplGet)};
inline const void* const kQuietVt[6] = {reinterpret_cast<const void*>(&ImplCopy), reinterpret_cast<const void*>(&ImplMove),
    reinterpret_cast<const void*>(&QuietCall), reinterpret_cast<const void*>(&ImplType), reinterpret_cast<const void*>(&ImplDelete),
    reinterpret_cast<const void*>(&ImplGet)};
// sell job = FnJob(sell) on the runner; ask (金: the item it names): yes/no .then(sell job), as the relic sale
inline bool Queue(UP dlg, U32 h, int price, MenuItem* ask) noexcept {
    NativeFn sell, quiet; InitFn(sell, kSellVt, dlg, h, price); InitFn(quiet, kQuietVt, dlg);
    Text t0{}, t1{}, t2{}, nm{};
    UP job = 0, jobCopy = 0, box = 0, seq = 0, seqCopy = 0; bool texts = false, ok = false;
    __try {
        const std::uint64_t token = 2;   // {2, 0} (0x14080D210(&t, 2, 0) in the native confirm)
        Fn<void*(__fastcall*)(UP*, NativeFn*, std::uint64_t)>(FnJobRva)(&job, &sell, token);
        if (job) {
            Fn<void*(__fastcall*)(UP*, UP*)>(CopyRefRva)(&job, &jobCopy);
            if (!ask) {
                Fn<void(__fastcall*)(UP, UP*)>(RunRva)(dlg + 0x10, &jobCopy);   // takes jobCopy
                ok = true;
            } else {
                void* a = Fn<void*(__fastcall*)(void*, int)>(DlgTextRva)(t0.b, static_cast<int>(kConfirmMsg));
                void* n = Fn<void*(__fastcall*)(void*, void*)>(ItemNameRva)(ask->b, nm.b);
                void* b = Fn<void*(__fastcall*)(void*, void*, void*)>(SubNameRva)(a, t1.b, n);
                void* c = Fn<void*(__fastcall*)(void*, void*, int)>(SubCurrencyRva)(b, t2.b, weapon_sell::CutOf(price).mine);   // what the seller gets
                texts = true;
                struct { int a, b, c, pad; UP p; } opts{0x64, 2, 1, 0, imageBase + DlgOptsRva};   // as the relic sale
                Fn<void*(__fastcall*)(UP*, UP, void*, void*, NativeFn*)>(YesNoRva)(&box, dlg + 0x50, c, &opts, &quiet);
                if (box) {
                    Fn<void*(__fastcall*)(UP*, UP*, UP*)>(ThenRva)(&box, &seq, &jobCopy);   // takes jobCopy
                    if (seq) {
                        Fn<void*(__fastcall*)(UP*, UP*)>(CopyRefRva)(&seq, &seqCopy);
                        Fn<void(__fastcall*)(UP, UP*)>(RunRva)(dlg + 0x10, &seqCopy);   // takes seqCopy
                        ok = true;
                    }
                }
            }
        }
        Release(jobCopy); Release(seqCopy); Release(seq); Release(box); Release(job);
        if (texts) { DropText(t2); DropText(t1); DropText(nm); DropText(t0); }
        ResetFn(quiet); ResetFn(sell);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("MERCHANT_SELL_QUEUE_FAULT|h=%08x|ask=%u", h, unsigned(ask != nullptr)); return false; }
    return ok;
}

// ---- vtable slots
UP __fastcall DtorHook(UP dlg, U32 flags) {
    UP self = dlg;
    if (saleDlg.compare_exchange_strong(self, 0)) {
        const bool byScript = scriptClosed.exchange(false), flag = FlagOn();
        const std::uint64_t now = GetTickCount64();
        if (!byScript) clearAt.store(now + kCutShortMs);   // a talk cut short: the next smithing table must not sell (Watch)
        closedAt.store(now);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
            Log("MERCHANT_SELL_CLOSE|dlg=%llx|sold=%u|by_script=%d|flag=%d|%s", static_cast<unsigned long long>(dlg), sold.load(), byScript ? 1 : 0,
                flag ? 1 : 0, byScript ? "flag_left" : "flag_clear_later");
    }
    return Fn<DtorFn>(DtorRva)(dlg, flags);
}
// every game tick (LocalRewardForge.cpp TickImpl)
void Watch(std::uint64_t now) noexcept {
    // the flag already off while a clear is pending = the merchant script (s13) or a
    // smithing table (its talk now clears 91960 before c1_24) cleared it; drop the pending clear so it cannot hit the next sale menu.
    if (clearAt.load(std::memory_order_relaxed) && !saleDlg.load(std::memory_order_relaxed) && relic_sys::shop::FlagMan() && !FlagOn()) {
        clearAt.store(0);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("MERCHANT_SELL_CUT_SHORT|flag=0|cleared_by_talk");
    }
    if (const std::uint64_t at = clearAt.load(std::memory_order_relaxed); at && now >= at && !saleDlg.load(std::memory_order_relaxed)) {
        clearAt.store(0);
        const bool flag = FlagOn();
        if (flag) relic_sys::shop::WriteFlag(kSellFlag, 1, 0);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("MERCHANT_SELL_CUT_SHORT|flag=%d|%s", flag ? 1 : 0, flag ? "flag_cleared" : "already_off");
    }
    if (!saleDlg.load(std::memory_order_relaxed) || scriptClosed.load(std::memory_order_relaxed)) return;
    if (relic_sys::shop::FlagMan() && !FlagOn()) {   // no flag manager (a load screen) is not the script
        scriptClosed.store(true);
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400) Log("MERCHANT_SELL_SCRIPT_CLOSED|dlg=%llx", static_cast<unsigned long long>(saleDlg.load()));
    }
}
bool __fastcall ItemHook(UP dlg, UP item, UP row, int index) {
    if (!Sale(dlg)) {
        const std::uint64_t at = closedAt.load(std::memory_order_relaxed), now = GetTickCount64();
        static std::atomic<UP> lastNative{};
        if (at && now - at < 5000 && on.load(std::memory_order_relaxed) && lastNative.exchange(dlg) != dlg && nativeLogs.fetch_add(1, std::memory_order_relaxed) < 20)
            Log("MERCHANT_SELL_NATIVE|dlg=%llx|ms_after_close=%llu|flag=%d|held=%llx", static_cast<unsigned long long>(dlg),
                static_cast<unsigned long long>(now - at), FlagOn() ? 1 : 0, static_cast<unsigned long long>(saleDlg.load()));
        return Fn<ItemFn>(ItemRva)(dlg, item, row, index);
    }
    if (!Fn<ItemFn>(BaseFilterRva)(dlg, item, row, index)) return false;
    Info i;
    if (!SellableItem(item, i)) return false;   // fists, arrows, locked ones: not in the list
    return true;
}
bool __fastcall PickHook(UP dlg, UP row) {
    if (!Sale(dlg)) return Fn<PickFn>(PickRva)(dlg, row);
    int index = -1;
    __try { index = row ? Read<int>(row + 4) : -1; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    Info i; return InspectIndex(index, i);
}
void __fastcall ConfirmHook(UP dlg) {
    if (!Sale(dlg)) { Fn<ConfirmFn>(ConfirmRva)(dlg); return; }
    U32 h = 0; Info i; MenuItem it{}; bool built = false, look = false, queued = false; const char* why = "none";
    __try {
        const UP row = Fn<UP(__fastcall*)(UP)>(SelectedRva)(dlg);
        if (!row || !Read<U32>(row)) why = "no_row";
        else if (reinterpret_cast<bool(__fastcall*)(UP, UP)>(Read<UP>(Read<UP>(dlg) + BusySlotOff))(dlg, row)) why = "busy";
        else {
            h = Read<U32>(dlg + ItemOff + 0x58);
            look = Look(h, it, i, built);
            if (!look) why = "look";
            else if (!Sellable(i)) why = "not_sellable";
            else {
                const int price = PriceOf(i);
                const bool gold = i.rarity >= weapon_sell::kGold;
                if (gold && lines.fetch_add(1, std::memory_order_relaxed) < 400)
                    Log("MERCHANT_SELL_ASK|h=%08x|id=%u|rarity=%d|level=%d|price=%d", h, i.packed, i.rarity, i.level, price);   // before the yes/no
                queued = Queue(dlg, h, price, gold ? &it : nullptr);
                if (!queued) why = "queue";
            }
        }
        Drop(it, built);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("MERCHANT_SELL_CONFIRM_FAULT|h=%08x", h); return; }
    if (!queued) {
        Buzz();
        if (lines.fetch_add(1, std::memory_order_relaxed) < 400)
            Log("MERCHANT_SELL_REFUSED|why=%s|h=%08x|id=%u|state=%d|rarity=%d|type=%d", why, h, i.packed, i.state, i.rarity, i.type);
    }
}
// ---- call sites
bool __fastcall PanelHook(UP item) {   // the panel's reinforceable? of dlg+0x22F8: a sale menu shows the weapon alone
    if (Sale(item - ItemOff)) return false;
    return Fn<CanFn>(ReinforceableRva)(item);
}
UP __fastcall TitleHook(UP repo, int category, int id, int extra) {
    if (saleDlg.load(std::memory_order_relaxed)) {   // which texts the sale menu shows (to rename one later if it reads wrong)
        const U32 key = static_cast<U32>(category) << 24 ^ static_cast<U32>(id);
        bool seen = false; const U32 n = std::min<U32>(textN.load(std::memory_order_relaxed), 48);
        for (U32 k = 0; k < n && !seen; ++k) seen = textSeen[k] == key;
        if (!seen) { const U32 k = textN.fetch_add(1); if (k < 48) { textSeen[k] = key; Log("MERCHANT_SELL_TEXT|cat=%d|id=%d", category, id); } }
    }
    if (id == kTitleText && category == kMenuText && on.load(std::memory_order_relaxed) && (saleDlg.load() || FlagOn())) {
        if (titles.fetch_add(1, std::memory_order_relaxed) < 20) Log("MERCHANT_SELL_TITLE|%d->%d", id, kSaleTitle);
        id = kSaleTitle;
    }
    return Fn<MsgFn>(MsgGetRva)(repo, category, id, extra);
}

inline Patch Slot(int slot, UP hook) noexcept {
    Patch p; p.address = imageBase + VtRva + static_cast<UP>(slot) * 8;
    const UP old = Read<UP>(p.address);
    p.before.assign(reinterpret_cast<const U8*>(&old), reinterpret_cast<const U8*>(&old) + 8);
    p.after.assign(reinterpret_cast<const U8*>(&hook), reinterpret_cast<const U8*>(&hook) + 8);
    return p;
}
bool Prepare(U8* memory, UP start, std::vector<Patch>& patches) {
    bool clean = true; for (UP i = Relay; i < End; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("MERCHANT_SELL_DISABLED|near_page_taken"); return false; }
    if (!weapon_sell::on.load()) { Log("MERCHANT_SELL_DISABLED|weapon_sell_off"); return false; }
    const Site* sites[] = {&kPanel, &kTitle};
    for (const Site* s : sites) if (!ExactGuard(s->rva, s->b, sizeof s->b)) { Log("MERCHANT_SELL_DISABLED|site=%llx", static_cast<unsigned long long>(s->rva)); return false; }
    for (const Guard& g : kGuards) if (!ExactGuard(g.rva, g.b, g.n)) { Log("MERCHANT_SELL_DISABLED|guard=%llx", static_cast<unsigned long long>(g.rva)); return false; }
    const struct { int slot; UP was, hook; } slots[] = {{kSlotDtor, DtorRva, reinterpret_cast<UP>(&DtorHook)},
        {kSlotItem, ItemRva, reinterpret_cast<UP>(&ItemHook)},
        {kSlotPick, PickRva, reinterpret_cast<UP>(&PickHook)}, {kSlotConfirm, ConfirmRva, reinterpret_cast<UP>(&ConfirmHook)}};
    std::vector<Patch> mine;
    for (const auto& s : slots) {
        if (Read<UP>(imageBase + VtRva + static_cast<UP>(s.slot) * 8) != imageBase + s.was) { Log("MERCHANT_SELL_DISABLED|slot=%d", s.slot); return false; }
        mine.push_back(Slot(s.slot, s.hook));
    }
    const UP hooks[] = {reinterpret_cast<UP>(&PanelHook), reinterpret_cast<UP>(&TitleHook)};
    for (std::size_t i = 0; i < std::size(sites); ++i) {
        Code relay; relay.absolute(hooks[i]);
        const UP at = Relay + Stride * i;
        if (relay.b.size() > Stride || at + Stride > End) return false;
        memcpy(memory + at, relay.b.data(), relay.b.size());
        auto patch = JumpPatch(imageBase + sites[i]->rva, sites[i]->b, 5, start + at); if (!patch.address) return false;
        patch.after[0] = 0xE8; mine.push_back(patch);
    }
    patches.insert(patches.end(), mine.begin(), mine.end());
    on = true;
    Log("MERCHANT_SELL_PREPARED|flag=%d|confirm=%u|title=%d->%d|slots=%d,%d,%d,%d|ask=gold", kSellFlag, kConfirmMsg, kTitleText, kSaleTitle,
        kSlotDtor, kSlotItem, kSlotPick, kSlotConfirm);
    return true;
}
}   // namespace merchant_sell
