// Yellow item effects (exe 9545e873). Included inside namespace
//relic_sys. 「道具」 = the 145 Goods rows with bagcraftCategory 1..9 (飞刀 壶 苔药 石块 露滴 香 油脂 食物 特殊工具; + the
//            15 ERR hefty pots and 9 ERR pots / throwables, counted per click by the 壶 nodes,
//            plus 9 ERR greases, 1380／1390 and 2001400..2001600, also 油脂 carry picks).
//   携带上限 (NF-7050100): the game's own consumable capacity (0x1406A3310, scholar / gold card already chosen) times
//            (100 + p) / 100, rounded up; the shop's purchase limit (0x1407E93F0) reads the capacity on its own: its two
//            bagcraft calls (0x1407E965A / 0x1407E969D) and its inline maxNum read (0x1407E96B2) go through the same rule
//   拾取多一个 (30..80 %): the ground pickup's call to the get-item route (0x140575785 -> 0x14057CA60): when a 道具 was
//            really received, roll once; the extra one comes through the same route on the next tick (its own notice).
// Marks: what the player drops from the bag (the
//            game's drop menus 0x1407E91A0 / 0x1407F8F40 -> 0x140574A60, three call sites) and what of ours missed the bag and
//            lay down at the feet is owed back: a pickup of that 道具 takes the owed count first and only the rest may roll
//            (per 道具 id, not per ground item: dropping one and then picking up a fresh stack of the same uses the mark up).

//            goes into a chosen slot (0x14057CA60 -> 0x14057A470, slot >= 0) and pushes the stack there out to the ground
//            through the same 0x140574A60 (call 0x14057A673, record built like 0x140578950); that drop was not marked, so
//            two 道具 swapped back and forth rolled on every pickup. It is the fourth drop site now. Without the marks
//            (any site's bytes differ) pickups do not roll at all.
//   定时补给 : the 道具 held when the run went live (counted at the stack size without 携带上限, BaseOf / Start),
//            given again in the same counts through the get-item route (one slot
//            a call, NextShare; what a full bag can't take drops at the feet) every 8 / 8 / 6 / 6 / 5 / 5 min (I..VI, the catalog value) on the run's clock, as
//            many times as the run lasts.

// Topping up to the sortie counts every N levels would restore discarded items.
//            The clock counts from the run going live (+3 s), at most 1 s per tick (a stall adds no time), not while the
//            world is paused (Paused), and is kept in
//            RunSave. The 任务 board shows it (quest::Relic k 5: count = seconds, goals = the grant times so far and the
//            next one, done = the grants).
namespace items {
inline constexpr int kGoods[] = {300, 301, 302, 320, 321, 330, 340, 345, 350, 351, 360, 370, 380, 390, 391, 600, 620, 640, 650,
    660, 661, 665, 670, 671, 820, 830, 900, 910, 920, 930, 940, 950, 960, 1100, 1190, 1200, 1210, 1290, 1380, 1390, 1400, 1410, 1420, 1430,
    1440, 1450, 1460, 1470, 1480, 1490, 1690, 1700, 1710, 1720, 1730, 1740, 1750, 1761, 1762, 1770, 1771, 1780, 1781, 1830,
    1831, 1840, 1841, 3000, 3010, 3011, 3030, 3050, 3051, 3060, 3070, 3080, 3090, 3310, 3350, 3500, 3510, 3520, 3530, 3540,
    3550, 3560, 3570, 3580, 3590, 3600, 3610, 3620, 3630, 11000, 11001, 11002, 11004, 11006, 11007, 11008, 11009, 11010, 11011,
    11013, 11014, 11015, 11016, 11018, 11019, 11020, 11025, 11026, 11027, 11028, 11029, 11030, 11031, 2000300, 2000310, 2000320,
    2000330, 2000340, 2000350, 2000360, 2000370, 2000380, 2000600, 2000620, 2000640, 2000650, 2000660, 2000670, 2000680,
    2000690, 2000700, 2000710, 2000740, 2001400, 2001410, 2001420, 2001430, 2001450, 2001480, 2001600, 2001700, 2001710, 2003001, 2003150, 2003160, 2003180, 2003190, 2003200, 2003310, 2003350};
inline bool Goods(U32 id) noexcept { return std::binary_search(std::begin(kGoods), std::end(kGoods), static_cast<int>(id)); }
inline bool Packed(U32 p) noexcept { return (p & 0xF0000000u) == 0x40000000u && Goods(p & 0x0FFFFFFFu); }
// reusable tools still count as items (e.g. 调香师). Only consumables get extra stack space.
inline bool CarryPacked(U32 p) noexcept {
    if (!Packed(p)) return false;
    const U32 id = p & 0x0FFFFFFFu;
    return id != 3000 && id != 3010 && id != 3011 && id != 3080 && id != 3090;
}
inline bool CarryRow(UP row) noexcept {
    const U8 c = Read<U8>(row + 0xA3);
    return c >= 1 && c <= 9 && (Read<U8>(row + 0x48) & 0x80) != 0;   // EquipParamGoods.isConsume
}

inline constexpr UP CapRva = 0x6A3310, BagcraftRva = 0xE8D4A0, ShopRva = 0x7E9656, ShopCallA = 0x7E965A, ShopCallB = 0x7E969D,
                    ShopInline = 0x7E96B2, ShopInlineFrom = 0x7E96A4, PickupSite = 0x57577F, PickupCall = 0x575785;
inline constexpr U8 CapBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x7C, 0x24, 0x10, 0x55, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x60};
inline constexpr size_t CapCopy = 14;   // mov [rsp+8],rbx / mov [rsp+10h],rdi / push rbp / mov rbp,rsp
inline constexpr U8 BagcraftBytes[] = {0x48, 0x8B, 0x51, 0x08, 0xB8, 0x63, 0x00, 0x00, 0x00, 0x48, 0x85, 0xD2};
inline constexpr U8 ShopABytes[] = {0x48, 0x8D, 0x4D, 0xF0, 0xE8, 0x41, 0x3E, 0x6A, 0x00, 0xEB, 0x5A};       // 0x7E9656
inline constexpr U8 ShopBBytes[] = {0x48, 0x8D, 0x4D, 0xF0, 0xE8, 0xFE, 0x3D, 0x6A, 0x00, 0xEB, 0x17};       // 0x7E9699
inline constexpr U8 ShopInlineBytes[] = {0x48, 0x8B, 0x45, 0xF8, 0x48, 0x85, 0xC0, 0xBF, 0x63, 0x00, 0x00, 0x00, 0x74, 0x0B,
                                         0x0F, 0xBF, 0x40, 0x3A, 0x66, 0x85, 0xC0, 0x7E, 0x02, 0x8B, 0xF8};   // 0x7E96A4..0x7E96BD
inline constexpr U8 PickupBytes[] = {0x48, 0x8B, 0xD7, 0x49, 0x8B, 0xCF, 0xE8, 0xD6, 0x72, 0x00, 0x00, 0x41, 0xB0, 0x01};
// the bag drops: manager load, arguments, `call 0x140574A60` (static evidence:
// re/evidence 007e91a0.asm / 007f8f40.asm)
inline constexpr UP DropRva = 0x574A60;
struct DropSite { UP at; U8 bytes[25]; size_t n; };   // at = the call; bytes = from the manager load through the call
inline constexpr DropSite kDropSites[] = {
    {0x7E925F, {0x48, 0x8B, 0x0D, 0x15, 0x79, 0x42, 0x03, 0x44, 0x0F, 0xB6, 0xCE, 0x45, 0x33, 0xC0, 0x48, 0x8D, 0x54, 0x24, 0x30, 0xE8, 0xFC, 0xB7, 0xD8, 0xFF}, 24},
    {0x7F92E5, {0x48, 0x8B, 0x0D, 0x90, 0x78, 0x41, 0x03, 0x45, 0x33, 0xC9, 0x41, 0xB0, 0x01, 0x48, 0x8D, 0x95, 0x80, 0x00, 0x00, 0x00, 0xE8, 0x76, 0xB7, 0xD7, 0xFF}, 25},
    {0x7F9607, {0x48, 0x8B, 0x0D, 0x6E, 0x75, 0x41, 0x03, 0x45, 0x33, 0xC9, 0x41, 0xB0, 0x01, 0x48, 0x8D, 0x95, 0x80, 0x00, 0x00, 0x00, 0xE8, 0x54, 0xB4, 0xD7, 0xFF}, 25},
    // the full-bar pickup's push-out (0x14057A470: xor r9d,r9d / xor r8d,r8d / lea rdx,[rbp-70h] / mov rcx,r13 / call)
    {0x57A673, {0x45, 0x33, 0xC9, 0x45, 0x33, 0xC0, 0x48, 0x8D, 0x55, 0x90, 0x49, 0x8B, 0xCD, 0xE8, 0xE8, 0xA3, 0xFF, 0xFF}, 18},
};
inline constexpr UP SwapDropRet = 0x57A678;
// Core near page after the engine hooks (..0xF940)
inline constexpr UP CapTramp = 0xF940, CapRelay = 0xF960, ScholarRelay = 0xF970, OrdinaryStub = 0xF980, PickupRelay = 0xF9C0, NearEnd = 0xF9D0;
inline constexpr UP DropRelay = 0xFB30, DropEnd = 0xFB40;   // after RelicLevels (..0xFB20)

inline std::atomic<int> carryPct{}, pickupPct{};   // capacity from the opening grant onward; pickup rolls only in a run
inline int CarryPercent(int grade) noexcept {
    static const int line = LineIndex("NF-7050100");
    return line >= 0 && grade > 0 && grade <= 6 ? kVal2[line * 6 + grade - 1] / 2 : 0;
}
inline void PublishCarry(int grade, const char* why) noexcept {
    const int pct = CarryPercent(grade);
    const int was = carryPct.exchange(pct, std::memory_order_relaxed);
    static std::atomic<unsigned> changes{};
    if (was != pct && changes.fetch_add(1) < 64)
        Log("RELIC_ITEMS_CAP|why=%s|grade=%d|pct=%d->%d", why, grade, was, pct);
}
inline std::atomic<bool> capHook{}, shopHook{}, pickupHook{}, dropHook{};
inline int ScaleBy(int base, int p) noexcept {
    if (p <= 0 || base <= 0) return base;
    const long long v = (static_cast<long long>(base) * (100 + p) + 99) / 100;
    return static_cast<int>(v > 32767 ? 32767 : v);
}
inline int Scale(int base) noexcept { return ScaleBy(base, carryPct.load(std::memory_order_relaxed)); }
//   定时补给 gives the sortie 道具 at the stack
// size they would have without 携带上限, so the two lines add up instead of multiplying (both full in 15 / 15 per grant
// before, 15 / 6 now for 3 groups of 火焰壶 at VI). The hero's own bag (scholar) stays. The sortie grant (GroupAmount,
// after StartHook said it is the local player's) notes per 道具 the stack it laid down (cap) and the one without the line
// (base); Start takes held × base / cap, rounded up (whole groups: clicks × base). 道具 not noted are given as held.
inline int BaseOf(int cap, int ordinary, int scholar, int p) noexcept {   // the stack without the line; 0 = not known
    if (cap <= 0) return 0;
    if (ordinary > 0 && ScaleBy(ordinary, p) == cap) return ordinary;   // ScaleBy is strictly increasing: one match at most
    if (scholar > 0 && ScaleBy(scholar, p) == cap) return scholar;
    return 0;
}
inline U32 RegrantCount(U32 held, int cap, int base) noexcept {
    if (!held || cap <= 0 || base <= 0 || base >= cap) return held;
    const U32 n = static_cast<U32>((static_cast<unsigned long long>(held) * static_cast<unsigned>(base) + static_cast<unsigned>(cap) - 1) / static_cast<unsigned>(cap));
    return n ? n : 1;
}
//  back in a run after a restart there was no sortie grant in this process, so no
// notes, and the bag's raised stacks became the supply unless the run file was taken back. The same rule then works from the
// raised stack the bag has now (StackNow). What is left in the bag says less than a sortie grant: up to one ordinary stack
// stays as it is, more never falls below one.
inline U32 ResumeCount(U32 held, int cap, int base) noexcept {
    if (cap <= 0 || base <= 0 || base >= cap || held <= static_cast<U32>(base)) return held;
    return std::max<U32>(RegrantCount(held, cap, base), static_cast<U32>(base));
}
struct Stack { U32 id; int cap, base; };
inline Stack stacks[48]{}; inline SRWLOCK stackLock = SRWLOCK_INIT;
inline std::atomic<bool> stackNotes{};
inline void NoteStacks(bool local) noexcept {   // StartHook, right before each 0x673AF0: a fresh table for the local player's grant
    stackNotes.store(false);
    if (!local) return;
    AcquireSRWLockExclusive(&stackLock); for (Stack& s : stacks) s = Stack{}; ReleaseSRWLockExclusive(&stackLock);
    stackNotes.store(true);
}
inline void NoteStack(U32 packed, int cap, int base) noexcept {
    if (!stackNotes.load() || base <= 0 || cap <= base) return;
    AcquireSRWLockExclusive(&stackLock);
    Stack* slot = nullptr;
    for (Stack& s : stacks) if (s.id == packed) { slot = &s; break; }
    if (!slot) for (Stack& s : stacks) if (!s.id) { slot = &s; break; }
    if (slot) *slot = Stack{packed, cap, base};
    ReleaseSRWLockExclusive(&stackLock);
}
inline bool StackOf(U32 packed, int& cap, int& base) noexcept {
    bool found = false;
    AcquireSRWLockShared(&stackLock);
    for (const Stack& s : stacks) if (s.id == packed) { cap = s.cap; base = s.base; found = true; break; }
    ReleaseSRWLockShared(&stackLock);
    return found;
}
inline bool AnyStack() noexcept {
    bool any = false;
    AcquireSRWLockShared(&stackLock); for (const Stack& s : stacks) any |= s.id != 0; ReleaseSRWLockShared(&stackLock);
    return any;
}
using CapFn = int(__fastcall*)(const U32*, bool);
inline CapFn origCap = nullptr;
inline int __fastcall CapHook(const U32* item, bool scholar) noexcept {
    const int base = origCap(item, scholar);
    if (carryPct.load(std::memory_order_relaxed) <= 0 || !item) return base;
    return CarryPacked(Read<U32>(reinterpret_cast<UP>(item))) ? Scale(base) : base;
}
inline int __fastcall ScholarCap(void* handle) noexcept {   // the shop's direct calls to the bagcraft getter
    const int base = Fn<int(__fastcall*)(void*)>(BagcraftRva)(handle);
    const UP row = Read<UP>(reinterpret_cast<UP>(handle) + 8);
    return row && CarryRow(row) ? Scale(base) : base;
}
inline int __fastcall OrdinaryCap(UP row) noexcept {   // the shop's inline maxNum (row is never null there)
    const int base = Read<std::int16_t>(row + 0x3A);
    return CarryRow(row) ? Scale(base) : base;
}
// marks: 道具 owed back without a roll (dropped from the bag, or ours that lay down at the feet). Pickups and bag drops are
// game code that may run off the update thread, so a lock.
struct Owed { U32 id, n; };
inline Owed owed[32]{}; inline SRWLOCK owedLock = SRWLOCK_INIT;
inline void Owe(U32 id, U32 n, const char* why) noexcept {
    if (!id || !n) return;
    U32 total = 0;
    AcquireSRWLockExclusive(&owedLock);
    Owed* slot = nullptr;
    for (Owed& o : owed) if (o.n && o.id == id) { slot = &o; break; }
    if (!slot) for (Owed& o : owed) if (!o.n) { slot = &o; break; }
    if (!slot) slot = &owed[0];   // 32 different 道具 lying around: the first slot goes
    if (slot->id != id) *slot = Owed{id, 0};
    slot->n = std::min<U32>(slot->n + n, 999); total = slot->n;
    ReleaseSRWLockExclusive(&owedLock);
    Log("RELIC_ITEMS_MARK|goods=%u|n=%u|owed=%u|why=%s", id & 0x0FFFFFFFu, n, total, why);
}
inline U32 Repay(U32 id, U32 got) noexcept {   // -> how many of `got` were owed
    U32 paid = 0;
    AcquireSRWLockExclusive(&owedLock);
    for (Owed& o : owed) if (o.n && o.id == id) { paid = std::min(o.n, got); o.n -= paid; break; }
    ReleaseSRWLockExclusive(&owedLock);
    return paid;
}
// ground pickups
using GiveFn = void(__fastcall*)(void*, const void*, const void*, const int*, const float*, bool, int);
inline U32 extra[16]{}; inline std::atomic<U32> extraIn{}, extraOut{};
inline void __fastcall PickupHook(void* man, const U8* packet, const void* src, const int* block, const float* pos, bool b, int i) noexcept {
    const int pct = dropHook.load(std::memory_order_relaxed) ? pickupPct.load(std::memory_order_relaxed) : 0;   // no marks, no rolls
    U32 id = 0; int before = -1;
    if (pct > 0) {
        __try { if (packet && packet[0] == 1) { const U32 p = *reinterpret_cast<const U32*>(packet + 8); if (Packed(p)) id = p; } }
        __except (EXCEPTION_EXECUTE_HANDLER) { id = 0; }
        if (id) before = Count(LocalData(), id & 0x0FFFFFFFu);
    }
    Fn<GiveFn>(quest::get_item::giveRva)(man, packet, src, block, pos, b, i);
    if (!id || before < 0) return;
    const int after = Count(LocalData(), id & 0x0FFFFFFFu);
    if (after <= before) return;
    const U32 got = static_cast<U32>(after - before), paid = Repay(id, got);
    if (paid) Log("RELIC_ITEMS_PICKUP_MARKED|goods=%u|got=%u|owed=%u", id & 0x0FFFFFFFu, got, paid);
    if (got > paid && rng(100) < pct && extraIn.load() - extraOut.load() < 16) { extra[extraIn.load() % 16] = id; extraIn.fetch_add(1); }
}
// the bag drops (three menu call sites of 0x140574A60, and the full-bar pickup's push-out): the one record's 道具 and count
// (+0x48, as the drop menu writes it), owed once it is on the ground
using DropFn = void(__fastcall*)(void*, const U8*, bool, bool);
inline void __fastcall DropHook(void* man, const U8* record, bool a, bool b) noexcept {
    const bool swapped = reinterpret_cast<UP>(_ReturnAddress()) == imageBase + SwapDropRet;   // reached by jumps: the native caller
    U32 id = 0, n = 0;
    if (pickupPct.load(std::memory_order_relaxed) > 0) {
        __try { if (record) { const U32 p = *reinterpret_cast<const U32*>(record); if (Packed(p)) { id = p; n = *reinterpret_cast<const std::uint16_t*>(record + 0x48); } } }
        __except (EXCEPTION_EXECUTE_HANDLER) { id = 0; }
    }
    Fn<DropFn>(DropRva)(man, record, a, b);
    if (id && n) Owe(id, n, swapped ? "swapped" : "dropped");
}
// n of one 道具 through the game's get-item route (as quest::get_item::Give, with a count)
inline int GiveRaw(U32 packed, U32 n) noexcept {
    using namespace quest::get_item;
    if (!Abi() || !n) return 0;
    const UP manager = Read<UP>(imageBase + kItemMan);
    if (!manager || !Read<UP>(imageBase + kNoticeMan) || !Read<UP>(imageBase + kWorldChrMan)) return 0;
    Packet packet{}; packet.header[0] = 1;
    const Source source{}; const int block = -1;
    std::array<float, 4> pos{};
    const std::uint64_t xy = Read<std::uint64_t>(imageBase + kDefaultPos); const U32 z = Read<U32>(imageBase + kDefaultPos + 8);
    memcpy(pos.data(), &xy, 8); memcpy(pos.data() + 2, &z, 4);
    __try {
        Fn<void*(__fastcall*)(void*, const U32*, std::uint16_t)>(recordRva)(packet.item.data(), &packed, static_cast<std::uint16_t>(n > 99 ? 99 : n));
        Fn<GiveFn>(giveRva)(reinterpret_cast<void*>(manager), &packet, &source, &block, pos.data(), false, -1);
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// ... and what did not go into the bag lies at the feet: marked while 拾取多得 is on
inline int Give(UP data, U32 packed, U32 n, const char* why, U32* took = nullptr) noexcept {   // took: how many the bag took (n when it can't be counted)
    const int before = Count(data, packed & 0x0FFFFFFFu);
    const int r = GiveRaw(packed, n);
    if (took) *took = n;
    if (r > 0 && before >= 0) {
        const int after = Count(data, packed & 0x0FFFFFFFu);
        const U32 in = after > before ? static_cast<U32>(after - before) : 0;
        if (after >= 0 && in < n) { if (took) *took = in; if (pickupPct.load() > 0) Owe(packed, n - in, why); }
    }
    return r;
}

// bag slot only (0x14057A0F0: the first open stack of the 道具, else one new stack) and 0x14057CBD1 lays the rest at the feet,
// so 定时补给's several groups of one 道具 in one record fell with the bag half empty. The pass now hands over what one slot
// takes per call: the room 0x1401F5470 reports for the open stack (the same query 0x14057A0F0 makes), else one full stack at
// the game's cap. Once the bag takes less than that it is full, and the rest goes in one call, to lie at the feet.
struct Pass { U32 at{~0u}, left{}; bool full{}; };   // at: the 道具 index being given
inline U32 SlotShare(const Pass& p, int room, int cap) noexcept {
    const int fits = room > 0 ? room : cap;
    return p.full || fits <= 0 ? p.left : std::min<U32>(p.left, static_cast<U32>(fits));
}
inline bool Took(Pass& p, U32 part, U32 in) noexcept {   // -> this 道具 is done
    p.left -= std::min(p.left, part); if (in < part) p.full = true;
    return !p.left;
}
inline constexpr UP OpenStackRva = 0x1F5470, FullStackRva = 0x1F5B50;
inline constexpr U8 OpenStackBytes[] = {0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20,
                                        0x41, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x41, 0xC7, 0x00, 0x00, 0x00, 0x00, 0x00};
inline constexpr U8 FullStackBytes[] = {0x83, 0x3A, 0xFF, 0x4C, 0x8B, 0xC2, 0x74, 0x3D, 0x80, 0x79, 0x78, 0x00};
inline bool SlotAbi() noexcept {
    static const bool ok = [] {
        const bool v = ExactGuard(OpenStackRva, OpenStackBytes, sizeof OpenStackBytes) && ExactGuard(FullStackRva, FullStackBytes, sizeof FullStackBytes);
        Log("RELIC_ITEMS_SLOT_ABI|ok=%d", v ? 1 : 0);
        return v;
    }();
    return ok;
}
inline U32 NextShare(UP data, U32 packed, const Pass& p) noexcept {
    if (!SlotAbi() || !data || data != LocalData()) return p.left;
    __try {
        const UP list = Fn<UP(__fastcall*)(void*)>(abi::inventoryListRva)(reinterpret_cast<void*>(data + 0x1D8));
        if (!list) return p.left;
        U32 item = packed; int room = 0;
        const int slot = Fn<int(__fastcall*)(UP, const U32*, int*, int)>(OpenStackRva)(list, &item, &room, static_cast<int>(p.left));
        return SlotShare(p, slot >= 0 ? room : 0, static_cast<int>(Fn<U32(__fastcall*)(UP, U32*)>(FullStackRva)(list, &item)));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return p.left; }
}
//  what falls lies where the player is, so a
// grant waits while the player is in the air or a cutscene plays; the clock runs on. On the ground = the byte HKS
// env(IsTruelyLanding) reads (id 248 at 0x1403F8554: ChrIns +0x1B8 -> +0x68 -> +0x1E5; not the contact-normal flag, that stays on
// through a jump). Cutscene = bit 0 of CSRemo (*0x143C17EB0) +0x10 -> +0x178, as 0x140BC7F90 -> 0x140BD5480 answers it. At most
// kHoldMaxMs in a row, so a state that never reads as landed can't swallow the supply.
inline constexpr ULONGLONG kHoldMaxMs = 120000;
inline constexpr UP GroundEnvRva = 0x3F8554, RemoAskRva = 0xBC7F90, RemoFlagRva = 0xBD5480, RemoManRva = 0x3C17EB0;
inline constexpr U8 GroundEnvBytes[] = {0x48, 0x8B, 0x06, 0x48, 0x8B, 0x88, 0xB8, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x49, 0x68, 0x40, 0x38, 0xB9, 0xE5, 0x01, 0x00, 0x00};
inline constexpr U8 RemoAskBytes[] = {0x48, 0x8B, 0x49, 0x10, 0x48, 0x85, 0xC9, 0x0F, 0x85, 0xE3, 0xD4, 0x00, 0x00, 0x32, 0xC0, 0xC3};
inline constexpr U8 RemoFlagBytes[] = {0x0F, 0xB6, 0x81, 0x78, 0x01, 0x00, 0x00, 0x24, 0x01, 0xC3};
inline const char* WaitWhy() noexcept {   // nullptr = give now
    static const int guards = [] {
        const int v = (ExactGuard(GroundEnvRva, GroundEnvBytes, sizeof GroundEnvBytes) ? 1 : 0) |
                      (ExactGuard(RemoAskRva, RemoAskBytes, sizeof RemoAskBytes) && ExactGuard(RemoFlagRva, RemoFlagBytes, sizeof RemoFlagBytes) ? 2 : 0);
        Log("RELIC_ITEMS_WAIT_ABI|ground=%d|cutscene=%d", v & 1, v >> 1);
        return v;
    }();
    if (guards & 2) {
        const UP man = Read<UP>(imageBase + RemoManRva), remo = man ? Read<UP>(man + 0x10) : 0;
        if (remo && (Read<U8>(remo + 0x178) & 1)) return "cutscene";
    }
    if (guards & 1) {
        const UP chr = LocalPlayer(), modules = chr ? Read<UP>(chr + 0x1B8) : 0, physics = modules ? Read<UP>(modules + 0x68) : 0;
        if (physics && !Read<U8>(physics + 0x1E5)) return "air";
    }
    return nullptr;
}
inline bool Hold(ULONGLONG& since, bool wait, ULONGLONG now) noexcept {   // since: when this wait began, 0 = none
    if (!wait) { since = 0; return false; }
    if (!since) since = now;
    return now - since < kHoldMaxMs;
}

//the clock stops while the world is paused. CSPauseManImp (*0x143C10A98)
// +8 is this frame's pause result: the game's own pause sets it,
// and so does GameplayFixes' lease (F7 暂停, 本局诅咒) when it replays the same block. Guards: the map-step load of the
// global (0x140C35D37, before GameplayFixes' call patch at +12) and Decide clearing +8 first (0x140566EA0).
inline constexpr UP PauseLoadRva = 0xC35D37, PauseDecideRva = 0x566EA0, PauseManRva = 0x3C10A98;
inline constexpr U8 PauseLoadBytes[] = {0x48, 0x8B, 0x0D, 0x5A, 0xAD, 0xFD, 0x02, 0x48, 0x85, 0xC9, 0x74, 0x05};
inline constexpr U8 PauseDecideBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xC6, 0x41, 0x08, 0x00};
inline bool Paused() noexcept {
    static const bool ok = [] {
        const bool v = ExactGuard(PauseLoadRva, PauseLoadBytes, sizeof PauseLoadBytes) && ExactGuard(PauseDecideRva, PauseDecideBytes, sizeof PauseDecideBytes);
        Log("RELIC_ITEMS_PAUSE_ABI|ok=%d", v ? 1 : 0);
        return v;
    }();
    if (!ok) return false;
    const UP man = Read<UP>(imageBase + PauseManRva);
    return man && Read<U8>(man + 8) != 0;
}
struct Run { bool live{}, paused{}; U32 n{}; U32 id[48]{}; U32 count[48]{}; U32 grants{}, next{~0u}, ms{}; ULONGLONG last{}, wait{}; Pass pass{}; };   // next: the grant pass; ms: the run's clock; wait: Hold
inline Run run{};
struct Flask { bool done{}, restored{}, faulted{}; U8 capMax{}; };   // 圣杯瓶次数＋1 (FlaskTick, end of this file)
inline Flask flask{};
// 任务：流浪商人 (消耗品 stay as they are,
//  ->): the line (any grade, one value) unlocks
// selling weapon orbs on the ground (WeaponSell.h). The runes every weapon this machine sells in the run brings in count, at a
// merchant (MerchantSell.h, everyone) or on the ground; with the line on, a weapon sells for +30 / +50 / +100 % once they reach
// 30000 / 50000 / 80000. Counted from any thread, kept in RunSave (merchantRunes, in tens), reset at the hub; the 任务 board
// shows it (quest::Relic k 7: count = the runes, three stages; Abyss writes the same three % on the board).
//  tune: five stages, 120000 -> +125 %, 170000 -> +150 % added.
inline constexpr U32 kMerchantStages = 5;
//every stage doubled, 170000 -> +300 %.
//  (->): higher goals, +275 % at the top: a sale then fetches 75 % of the
// shop price, what a shop asks under the 核心遗物's 25 % shop 调律 (the relic shop lines stack further; left as it is for now).
// with teammates each carrier has 20 % more than an even share of every sale (WeaponSell.h Split), solo as before.
//  the runes are the room's: every machine counts every sale, its own and the
// teammates' (WeaponSell.h SaleTake), with or without the line, and the price is up for everybody while anyone in the room has the line.
inline constexpr U32 kMerchantGoals[kMerchantStages] = {40000, 70000, 110000, 160000, 220000}, kMerchantPct[kMerchantStages] = {50, 100, 175, 225, 275};
inline std::atomic<bool> merchantQuest{}, merchantMate{};   // this player / a teammate (WeaponSell.h PeerTick) has the line
inline std::atomic<U32> merchantRunes{};
inline U32 MerchantStage() noexcept { const U32 r = merchantRunes.load(); U32 n = 0; while (n < kMerchantStages && r >= kMerchantGoals[n]) ++n; return n; }
inline int MerchantPrice(int base) noexcept {
    const U32 n = merchantQuest.load() || merchantMate.load() ? MerchantStage() : 0;
    return n ? base * static_cast<int>(100 + kMerchantPct[n - 1]) / 100 : base;
}
inline void MerchantEarned(int runes) noexcept {
    if (runes <= 0) return;
    const U32 was = merchantRunes.fetch_add(static_cast<U32>(runes)), now = was + static_cast<U32>(runes);
    for (U32 t = 0; t < kMerchantStages; ++t)
        if (was < kMerchantGoals[t] && now >= kMerchantGoals[t]) Log("RELIC_MERCHANT_STAGE|%u|runes=%u|pct=%u|quest=%d", t + 1, now, kMerchantPct[t], merchantQuest.load() ? 1 : 0);
}
inline void MerchantRaise(U32 to) noexcept {   // the room is further on (back in the run, or sales that never arrived)
    U32 was = merchantRunes.load();
    while (was < to && !merchantRunes.compare_exchange_weak(was, to)) {}
    if (was < to) Log("RELIC_MERCHANT_RAISE|runes=%u->%u", was, to);
}
inline void MerchantTick(int grade) noexcept {
    const bool on = grade > 0;
    if (merchantQuest.exchange(on) != on) Log("RELIC_MERCHANT_QUEST|on=%d|runes=%u", on ? 1 : 0, merchantRunes.load());
    const U32 runes = merchantRunes.load();
    quest::Relic(7, on, runes, runes, kMerchantGoals, kMerchantStages);
}
inline void Off() noexcept {
    carryPct = 0; pickupPct = 0;
    if (run.live) Log("RELIC_ITEMS_END|clock_s=%u|grants=%u|pass_at=%u", run.ms / 1000, run.grants, run.next);
    run = Run{}; flask = Flask{}; extraOut.store(extraIn.load());
    AcquireSRWLockExclusive(&owedLock); for (Owed& o : owed) o = Owed{}; ReleaseSRWLockExclusive(&owedLock);
    quest::Relic(5, false, 0, 0, nullptr, 0);
    if (merchantRunes.load() || merchantQuest.load()) Log("RELIC_MERCHANT_END|runes=%u|quest=%d", merchantRunes.load(), merchantQuest.load() ? 1 : 0);
    merchantQuest = false; merchantRunes = 0; quest::Relic(7, false, 0, 0, nullptr, 0);
}
inline bool StackNow(UP data, U32 packed, int& cap, int& base) noexcept;   // after GroupAmount
inline void Start(UP data) noexcept {   // the 道具 held when the run went live (the 携带上限 of the equipped lines is published)
    run = Run{}; run.live = true;
    const bool noted = AnyStack();
    char t[200] = {}; size_t o = 0;
    for (int g : kGoods) {
        const int c = Count(data, static_cast<U32>(g)); if (c <= 0 || run.n >= 48) continue;
        const U32 packed = 0x40000000u | static_cast<U32>(g);
        int cap = 0, base = 0; U32 give = static_cast<U32>(c);
        if (StackOf(packed, cap, base)) {   // at the stack size without 携带上限
            give = RegrantCount(give, cap, base);
            Log("RELIC_ITEMS_REGRANT_BASE|goods=%d|held=%d|cap=%d|base=%d|give=%u", g, c, cap, base, give);
        } else if (!noted && StackNow(data, packed, cap, base)) {   // no sortie grant in this process
            give = ResumeCount(give, cap, base);
            Log("RELIC_ITEMS_REGRANT_RESUME|goods=%d|held=%d|cap=%d|base=%d|give=%u", g, c, cap, base, give);
        }
        run.id[run.n] = packed; run.count[run.n++] = give;
        if (o < sizeof t - 16) o += static_cast<size_t>(sprintf_s(t + o, sizeof t - o, "%d*%d ", g, c));
    }
    Log("RELIC_ITEMS_START|held=%u|%s|cap_hook=%u|shop_hook=%u|pickup_hook=%u", run.n, t, unsigned(capHook.load()), unsigned(shopHook.load()), unsigned(pickupHook.load()));
}
// the owner's run id came after this client had gone on with a number of its own (runsave::LateOwner). The kept supply
// comes back by 道具, because a pass may be under way: known ones take their kept count, missing ones are added, what only the
// bag had counts 0 (a pass skips it). The clock went on from 0 since the rejoin, so both parts add up: one grant due at most.
inline void SupplyBack(const U32* id, const U32* count, U32 n, U32 ms, U32 grants) noexcept {
    if (n > std::size(run.id)) return;
    for (U32 i = 0; i < run.n; ++i) {
        U32 c = 0; for (U32 k = 0; k < n; ++k) if (id[k] == run.id[i]) c = count[k];
        run.count[i] = c;
    }
    const bool idle = run.next >= run.n;
    for (U32 k = 0; k < n; ++k) {
        bool known = false; for (U32 i = 0; i < run.n; ++i) known |= run.id[i] == id[k];
        if (!known && run.n < std::size(run.id)) { run.id[run.n] = id[k]; run.count[run.n++] = count[k]; }
    }
    if (idle) run.next = ~0u;   // the added ones wait for the next grant
    else if (run.pass.at < run.n) run.pass.left = std::min(run.pass.left, run.count[run.pass.at]);
    run.ms += ms; run.grants += grants;
    Log("RELIC_ITEMS_SUPPLY_BACK|items=%u|kept=%u|clock_s=%u|grants=%u", run.n, n, run.ms / 1000, run.grants);
}
// grades of the equipped lines (0 = none): 携带上限 / 定时补给 / 拾取
inline void Tick(UP data, int carryGrade, int regrantLine, int regrantGrade, int pickupLine, int pickupGrade, ULONGLONG now) noexcept {
    if (!run.live || !data) return;
    PublishCarry(carryGrade, "live");
    pickupPct = pickupGrade > 0 ? kVal2[pickupLine * 6 + pickupGrade - 1] / 2 : 0;
    const bool paused = Paused();
    if (paused != run.paused) { run.paused = paused; Log("RELIC_ITEMS_CLOCK|paused=%d|clock_s=%u", paused ? 1 : 0, run.ms / 1000); }
    if (run.last && now > run.last && !paused) run.ms += static_cast<U32>(std::min<ULONGLONG>(now - run.last, 1000));
    run.last = now;
    const U32 sec = run.ms / 1000;
    const int minutes = regrantGrade > 0 ? kVal2[regrantLine * 6 + regrantGrade - 1] / 2 : 0;   // 定时补给: the gap
    const U32 every = minutes > 0 ? static_cast<U32>(minutes) * 60u : 0;
    if (every && run.next >= run.n && sec >= (run.grants + 1) * every) {
        run.next = 0; ++run.grants; Log("RELIC_ITEMS_GRANT|n=%u|every_s=%u|clock_s=%u|items=%u", run.grants, every, sec, run.n);   // a grant pass
    }
    {   // 任务 board: the grants so far and the next one (the last kTiers of them); judged by the grants, not the clock, so
        // the next one never shows as reached while a pass is still giving (catching up after a reconnect)
        U32 goals[quest::kTiers]{}; U32 n = 0;
        if (every) {
            const U32 last = run.grants + 1, first = last > quest::kTiers ? last - quest::kTiers + 1 : 1;
            for (U32 i = first; i <= last; ++i) goals[n++] = i * every;
        }
        quest::Relic(5, every > 0, sec, run.grants * every, goals, n);
    }
    // one native grant a tick: the grant pass first (each 道具 in its sortie count, one bag slot a tick; not in the air or in a
    // cutscene), then the pickup extras
    bool gave = false;
    while (run.next < run.n && !run.count[run.next]) ++run.next;
    if (run.next < run.n) {
        const char* why = WaitWhy(); const ULONGLONG was = run.wait;
        const bool hold = Hold(run.wait, why != nullptr, now);
        if (hold && !was) Log("RELIC_ITEMS_GRANT_WAIT|why=%s|at=%u", why, run.next);
        if (!hold && was && run.wait != was) Log("RELIC_ITEMS_GRANT_WAIT_END|ms=%llu", now - was);
        if (!hold) {
            const U32 k = run.next; U32 in = 0;
            if (run.pass.at != k) run.pass = Pass{k, std::min<U32>(run.count[k], 99), false};   // 99: what one record holds
            const U32 part = NextShare(data, run.id[k], run.pass);
            const int r = Give(data, run.id[k], part, "grant_feet", &in);
            Log("RELIC_ITEMS_GRANT_GIVE|goods=%u|n=%u|in=%u|of=%u|ran=%d", run.id[k] & 0x0FFFFFFFu, part, in, run.count[k], r);
            if (r != 0 && (Took(run.pass, part, in) || r < 0)) { ++run.next; run.pass = Pass{}; }   // 0: a manager missing, next tick
            gave = true;
        }
    } else run.wait = 0;   // a wait that ran out must not spoil the next pass's
    if (!gave && extraOut.load() != extraIn.load()) {
        const U32 id = extra[extraOut.load() % 16]; const int r = Give(data, id, 1, "extra_feet");
        Log("RELIC_ITEMS_PICKUP_EXTRA|goods=%u|chance=%d|ran=%d", id & 0x0FFFFFFFu, pickupPct.load(), r);
        if (r != 0) extraOut.fetch_add(1);
    }
}
// 出击道具 groups. The 2102 consumer 0x673AF0 reads a row's amount at 0x673CC0
// (movzx edx, byte [rdx+265h]; eax = packed goods, r13 = the inventory list). A tree carry row asks clicks × maxNum
// (tree_ut CARRY_ROWS). Each click becomes one full stack at the cap this grant uses (0x1F5B50: scholar bagcraft, and
// 携带上限 while a run is live), so the stacks it lays down are exactly the clicks, the slots the tree reserved.
// Amounts that are not whole groups (石剑钥匙 1 of 2, 小皮袋) and non-道具 rows stay as they are.
inline constexpr UP GroupSite = 0x673CAC, GroupAt = 0x673CC0, StackCapRva = 0x1F5B50, GoodsLookupRva = 0xE8D840;
inline constexpr UP GroupStub = 0xFB40, GroupEnd = 0xFB80;   // near page after RelicLevels (..0xFB20), checked zero
inline constexpr U8 GroupBytes[] = {0x8B, 0x8A, 0x68, 0x02, 0x00, 0x00, 0x8B, 0xC1, 0x25, 0xFF, 0xFF, 0xFF, 0x0F, 0x0F, 0xBA, 0xE8,
                                    0x1E, 0x89, 0x45, 0x50, 0x0F, 0xB6, 0x92, 0x65, 0x02, 0x00, 0x00, 0x88, 0x55, 0x48};   // 0x673CAC..0x673CCA
inline constexpr size_t GroupOffset = GroupAt - GroupSite;
inline std::atomic<bool> groupHook{};
inline std::atomic<U32> groupLines{};
inline U32 GroupCount(U32 amount, int max, int cap) noexcept {   // the amount to grant; amount when it is not whole groups
    if (amount == 0 || max <= 0 || cap <= max || amount % static_cast<U32>(max)) return amount;
    const U32 n = amount / static_cast<U32>(max) * static_cast<U32>(cap);
    return n > 99 ? 99 : n;
}
inline int BagcraftCap(void* handle) noexcept {   // the scholar bag size of a Goods row handle (0 if the getter is not ours)
    static const bool ok = ExactGuard(BagcraftRva, BagcraftBytes, sizeof BagcraftBytes);
    return ok ? Fn<int(__fastcall*)(void*)>(BagcraftRva)(handle) : 0;
}
inline U32 __fastcall GroupAmount(UP list, U32 packed, U32 amount) noexcept {
    if (!list || !Packed(packed)) return amount;
    __try {
        struct { int id; U32 occurrence; UP fields; } row{-1, 0, 0};
        Fn<UP(__fastcall*)(void*, int)>(GoodsLookupRva)(&row, static_cast<int>(packed & 0x0FFFFFFFu));
        if (!row.fields) return amount;
        const int max = Read<std::int16_t>(row.fields + 0x3A);
        U32 item = packed;
        const int cap = static_cast<int>(Fn<U32(__fastcall*)(UP, U32*)>(StackCapRva)(list, &item));
        const U32 n = GroupCount(amount, max, cap);
        if (n != amount && groupLines.fetch_add(1) < 64)
            Log("RELIC_ITEMS_GROUP|goods=%u|amount=%u|max=%d|cap=%d|give=%u", packed & 0x0FFFFFFFu, amount, max, cap, n);
        if (n != amount && stackNotes.load()) {   // the stack without 携带上限, for 定时补给
            const int p = carryPct.load(std::memory_order_relaxed);
            const int base = p > 0 && CarryPacked(packed) ? BaseOf(cap, max, BagcraftCap(&row), p) : cap;
            if (base > 0 && base < cap) NoteStack(packed, cap, base);
            else if (base == 0) Log("RELIC_ITEMS_STACK_UNKNOWN|goods=%u|cap=%d|max=%d|pct=%d", packed & 0x0FFFFFFFu, cap, max, p);
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return amount; }
}
inline bool StackNow(UP data, U32 packed, int& cap, int& base) noexcept {   // the raised stack now and the one without the line
    const int p = carryPct.load(std::memory_order_relaxed);
    if (p <= 0 || !CarryPacked(packed) || !groupHook.load() || !SlotAbi() || !data || data != LocalData()) return false;
    __try {
        const UP list = Fn<UP(__fastcall*)(void*)>(abi::inventoryListRva)(reinterpret_cast<void*>(data + 0x1D8));
        struct { int id; U32 occurrence; UP fields; } row{-1, 0, 0};
        Fn<UP(__fastcall*)(void*, int)>(GoodsLookupRva)(&row, static_cast<int>(packed & 0x0FFFFFFFu));
        if (!list || !row.fields) return false;
        U32 item = packed;
        cap = static_cast<int>(Fn<U32(__fastcall*)(UP, U32*)>(StackCapRva)(list, &item));
        base = BaseOf(cap, Read<std::int16_t>(row.fields + 0x3A), BagcraftCap(&row), p);
        return base > 0 && base < cap;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Relay(U8* memory, UP at, UP target) noexcept { Code c; c.absolute(target); if (c.b.size() > 0x10) return false; memcpy(memory + at, c.b.data(), c.b.size()); return true; }
inline void Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    bool clean = true; for (UP i = CapTramp; i < NearEnd; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("RELIC_ITEMS_PREPARE|near_page_used"); return; }
    if (ExactGuard(CapRva, CapBytes, sizeof CapBytes)) {
        Code t; t.b.assign(CapBytes, CapBytes + CapCopy); t.absolute(imageBase + CapRva + CapCopy);
        if (t.b.size() <= CapRelay - CapTramp && Relay(memory, CapRelay, reinterpret_cast<UP>(&CapHook))) {
            memcpy(memory + CapTramp, t.b.data(), t.b.size()); origCap = reinterpret_cast<CapFn>(start + CapTramp);
            auto p = JumpPatch(imageBase + CapRva, CapBytes, CapCopy, start + CapRelay);
            if (p.address) { patches.push_back(p); capHook = true; }
        }
    }
    if (capHook.load() && ExactGuard(ShopRva, ShopABytes, sizeof ShopABytes) && ExactGuard(ShopRva + 0x43, ShopBBytes, sizeof ShopBBytes) &&
        ExactGuard(ShopInlineFrom, ShopInlineBytes, sizeof ShopInlineBytes) && ExactGuard(BagcraftRva, BagcraftBytes, sizeof BagcraftBytes)) {
        Code s;   // the inline maxNum read: eax = OrdinaryCap(rax), the flags of test ax,ax for the jle after it
        s.bytes({0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0xC8, 0x48, 0xB8});
        s.u64(reinterpret_cast<UP>(&OrdinaryCap));
        s.bytes({0xFF, 0xD0, 0x89, 0xC0, 0x48, 0x83, 0xC4, 0x28, 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x66, 0x85, 0xC0, 0xC3});
        if (s.b.size() <= PickupRelay - OrdinaryStub && Relay(memory, ScholarRelay, reinterpret_cast<UP>(&ScholarCap))) {
            memcpy(memory + OrdinaryStub, s.b.data(), s.b.size());
            auto a = JumpPatch(imageBase + ShopCallA, ShopABytes + 4, 5, start + ScholarRelay);
            auto b = JumpPatch(imageBase + ShopCallB, ShopBBytes + 4, 5, start + ScholarRelay);
            auto c = JumpPatch(imageBase + ShopInline, ShopInlineBytes + 14, 7, start + OrdinaryStub);
            if (a.address && b.address && c.address) {
                a.after[0] = b.after[0] = c.after[0] = 0xE8;
                patches.push_back(a); patches.push_back(b); patches.push_back(c); shopHook = true;
            }
        }
    }
    if (quest::get_item::Abi() && ExactGuard(PickupSite, PickupBytes, sizeof PickupBytes) && Relay(memory, PickupRelay, reinterpret_cast<UP>(&PickupHook))) {
        auto p = JumpPatch(imageBase + PickupCall, PickupBytes + 6, 5, start + PickupRelay);
        if (p.address) { p.after[0] = 0xE8; patches.push_back(p); pickupHook = true; }
    }
    if (pickupHook.load()) {   // the bag drops: all three call sites or none
        bool ok = true; for (UP i = DropRelay; i < DropEnd; ++i) ok &= memory[i] == 0;
        for (const DropSite& d : kDropSites) ok = ok && ExactGuard(d.at + 5 - d.n, d.bytes, d.n);
        if (ok && Relay(memory, DropRelay, reinterpret_cast<UP>(&DropHook))) {
            std::vector<Patch> p;
            for (const DropSite& d : kDropSites) { auto x = JumpPatch(imageBase + d.at, d.bytes + d.n - 5, 5, start + DropRelay); if (!x.address) { ok = false; break; } x.after[0] = 0xE8; p.push_back(x); }
            if (ok) { for (auto& x : p) patches.push_back(x); dropHook = true; }
        }
    }
    bool groupClean = true; for (UP i = GroupStub; i < GroupEnd; ++i) groupClean &= memory[i] == 0;
    if (groupClean && ExactGuard(GroupSite, GroupBytes, sizeof GroupBytes)) {
        Code g;   // the original read, then edx = GroupAmount(r13, eax, edx); rax / rcx and the volatile r8..r11 kept
        g.bytes({0x0F, 0xB6, 0x92, 0x65, 0x02, 0x00, 0x00, 0x50, 0x51, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x48, 0x83, 0xEC, 0x28,
                 0x4C, 0x89, 0xE9, 0x41, 0x89, 0xD0, 0x89, 0xC2, 0x48, 0xB8});
        g.u64(reinterpret_cast<UP>(&GroupAmount));
        g.bytes({0xFF, 0xD0, 0x0F, 0xB6, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x59, 0x58, 0xC3});
        if (g.b.size() <= GroupEnd - GroupStub) {
            memcpy(memory + GroupStub, g.b.data(), g.b.size());
            auto p = JumpPatch(imageBase + GroupAt, GroupBytes + GroupOffset, 7, start + GroupStub);
            if (p.address) { p.after[0] = 0xE8; patches.push_back(p); groupHook = true; }
        }
    }
    Log("RELIC_ITEMS_PREPARE|cap=%u|shop=%u|pickup=%u|drop_marks=%u|group=%u|goods=%u", unsigned(capHook.load()), unsigned(shopHook.load()), unsigned(pickupHook.load()),
        unsigned(dropHook.load()), unsigned(groupHook.load()), static_cast<unsigned>(std::size(kGoods)));
}
// 圣杯瓶次数＋1 (NF-flask-charge, 多件只算一次, the highest grade = any copy).
// Once a run is live and RunSave has decided (so a run this game comes back into is known first), Core runs the game's own
// AddEstusCharge task (EMEVD 2004[86] -> 0x5FDAD0, static RE, exe 9545e873:
// LocalData +0xFF cap + 1, clamped at 14, synced to the room like a 圣杯露滴) and then fills that charge (0x668570, delta 1).
// RunSave keeps "done" and the largest cap seen this run; a game that comes back into the run with a smaller cap gets the
// +1 again (once), so a reconnect neither loses nor doubles it.
inline constexpr UP FlaskCapRva = 0x5FDAD0, FlaskFillRva = 0x668570, FlaskCountRva = 0x66BD60, LocalDataRva = 0x3C078D0;
inline constexpr U8 FlaskCapBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x05, 0xF3, 0x9D, 0x60, 0x03, 0x48, 0x8B, 0x58, 0x08,
    0x48, 0x85, 0xDB, 0x74, 0x1F, 0x0F, 0xB6, 0x93, 0xFF, 0x00, 0x00, 0x00};   // [rip -> 0x143C078D0] + 8 = LocalData; movzx edx, [rbx+0FFh]
inline constexpr U8 FlaskFillBytes[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01, 0x8B, 0xEA, 0x48, 0x8B, 0xD9, 0xFF, 0x90, 0x90, 0x01, 0, 0};
inline constexpr U8 FlaskCountBytes[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01, 0x48, 0x8B, 0xDA, 0xFF, 0x90, 0x90, 0x01, 0, 0};
inline int flaskAbi = -1;   // -1 unchecked, 0 another exe, 1 ok
inline bool FlaskNative() noexcept {
    if (flaskAbi < 0) {
        flaskAbi = ExactGuard(FlaskCapRva, FlaskCapBytes, sizeof FlaskCapBytes) && ExactGuard(FlaskFillRva, FlaskFillBytes, sizeof FlaskFillBytes)
            && ExactGuard(FlaskCountRva, FlaskCountBytes, sizeof FlaskCountBytes) ? 1 : 0;
        Log("RELIC_FLASK_ABI|ok=%d", flaskAbi);
    }
    return flaskAbi == 1;
}
inline int FlaskCount(UP chr) noexcept {
    int n = -1;
    __try { if (!Fn<bool(__fastcall*)(void*, int*)>(FlaskCountRva)(reinterpret_cast<void*>(chr), &n)) n = -1; } __except (EXCEPTION_EXECUTE_HANDLER) { n = -1; }
    return n;
}
// every poll while a run is live; grade = the line's highest equipped grade (0 = none), decided = RunSave knows the run
inline void FlaskTick(UP data, UP chr, int grade, bool decided) noexcept {
    if (!run.live || !data || grade <= 0 || !decided || flask.faulted) return;
    const U8 cap = Read<U8>(data + 0xFF);
    if (flask.done && flask.restored) {   // came back into the run: the cap the game gave back vs the largest this run had
        flask.restored = false;
        if (cap >= flask.capMax) { Log("RELIC_FLASK_KEPT|cap=%u|max=%u", cap, flask.capMax); return; }
        Log("RELIC_FLASK_LOST|cap=%u|max=%u", cap, flask.capMax); flask.done = false;
    }
    if (flask.done) { if (cap > flask.capMax) flask.capMax = cap; return; }
    if (!FlaskNative()) { flask.faulted = true; return; }
    if (!chr || chr != LocalPlayer() || Read<UP>(chr + 0x5A0) != data || Read<UP>(Read<UP>(imageBase + LocalDataRva) + 8) != data) return;   // next poll
    const int before = FlaskCount(chr);
    bool filled = false;
    __try {
        Fn<void(__fastcall*)()>(FlaskCapRva)();
        filled = Fn<bool(__fastcall*)(void*, int)>(FlaskFillRva)(reinterpret_cast<void*>(chr), 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) { flask.faulted = true; Log("RELIC_FLASK_FAULT"); return; }
    const U8 after = Read<U8>(data + 0xFF);
    flask.done = true; flask.capMax = std::max(flask.capMax, after);
    Log("RELIC_FLASK_CHARGE|grade=%d|cap=%u->%u|count=%d->%d|filled=%d", grade, cap, after, before, FlaskCount(chr), filled ? 1 : 0);
}
} // namespace items
