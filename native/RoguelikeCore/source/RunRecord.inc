// 记录: what this expedition gave the local player and what it took, for Abyss's 记录 list
// (EldenNR_RunRecordPollV1). Fed by hooks Core already has, so nothing runs until the inventory changes:
//  · AddHook / ChangeHook (inventory add 0x1F0160 / change 0x1F06B0, the local player's, outermost call only): a new entry or
//    more of one = got; a weapon going down = lost (sold, dropped, swapped at the feet). Goods going down are used up (a pot
//    thrown, a ticket spent) and arrows are spent: neither is kept;
//  · PassiveChoiceHook (the passive branch 0x57A222 of acquisition 0x57A0F0): a 潜在能力, which never enters the inventory
//    (orbs, 命运轮盘, quests, 如履薄冰 all come this way).
// Only while the run is live (RelicSystem.h: the day flag, then 3 s, the starting kit already in) and the local player is
// settled (LocalRewardForge's LOCAL_READY:, the game rebuilds the inventory while it loads the roundtable and that is no
// gain); the list stays until the next expedition starts, so the last one can be read at the roundtable.
// Names: MsgRepository (global 0x3C246A8, as 0x7B0F48 loads it) GetMsg 0xE5B070 (goods 10, weapons 11, protectors 12,
// accessories 13: Smithbox Item_MsgBndID_NR), looked up once per item and kept as UTF-8. A thing without a name is not kept.
// Cost: per inventory change a few reads, a short lock and (first sight of an item) one text lookup; Abyss copies the view
// only while its list is open and only when `version` moved.
namespace run_record {
inline constexpr U32 kRows = 384, kNames = 256, kNameBytes = 96, kSlots = 512;
enum Kind : U8 { KindPower = 0, KindGear = 1, KindItem = 2 };
struct Row { U32 item; std::uint16_t count, sec; U8 kind, tier, lost, day; std::uint16_t name, pad; };   // tier 0..3, 0xFF none
static_assert(sizeof(Row) == 16);
// Layout shared with Abyss abyss_record_api.h (size checked). Rows oldest first; name = index into `name`.
struct View { U32 size, version, serial, rows, names; Row row[kRows]; char name[kNames][kNameBytes]; };
static_assert(sizeof(View) == 20 + kRows * 16 + kNames * kNameBytes);
inline constexpr UP kRepoRva = 0x3C246A8, kRepoLoadRva = 0x7B0F48, kMsgGetRva = 0xE5B070, kItemAtRva = 0x1F5A20;
inline constexpr std::array<U8, 7> kRepoLoadBytes = {0x48, 0x8B, 0x0D, 0x59, 0x37, 0x47, 0x03};   // mov rcx,[rip+3473759h] = 0x3C246A8
inline constexpr std::array<U8, 5> kMsgGetBytes = {0xE9, 0xD0, 0x38, 0x07, 0x01};
inline constexpr std::array<U8, 17> kItemAtBytes = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xD1, 0x48, 0x8D, 0x4C, 0x24, 0x20};
// EquipParamWeapon's row lookup and its wrapper (merchant_sell::WeaponRow), as WeaponSell.h guards them
inline constexpr std::array<U8, 16> kWeaponRowBytes = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48};
inline constexpr std::array<U8, 16> kWeaponWrapBytes = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};

inline SRWLOCK lock = SRWLOCK_INIT;
inline View v{};
inline U32 slotKey[kSlots]{};               // item + 1, 0 = empty
inline std::uint16_t slotName[kSlots]{};    // its name; 0xFFFF = none (never kept)
inline U8 slotKind[kSlots]{}, slotTier[kSlots]{};
inline U8 slotGot[kSlots]{};                // equipment already has its 获得 row this expedition
inline std::atomic<bool> live{};
inline std::atomic<U32> clock{};            // s of the run (RelicItems.inc's clock: stops while the game is paused)
inline std::atomic<int> day{};              // 0 第一天 1 第二天 2 最终日
inline std::atomic<int> abi{-1};
inline std::atomic<U32> lines{};

inline bool Abi() noexcept {
    int a = abi.load(std::memory_order_relaxed);
    if (a < 0) {
        a = ExactGuard(kRepoLoadRva, kRepoLoadBytes.data(), kRepoLoadBytes.size()) && ExactGuard(kMsgGetRva, kMsgGetBytes.data(), kMsgGetBytes.size()) &&
            ExactGuard(kItemAtRva, kItemAtBytes.data(), kItemAtBytes.size()) &&
            ExactGuard(weapon_sell::WeaponRowRva, kWeaponRowBytes.data(), kWeaponRowBytes.size()) &&
            ExactGuard(weapon_sell::WeaponWrapRva, kWeaponWrapBytes.data(), kWeaponWrapBytes.size()) &&
            ExactGuard(personal_tier::lookupRva, personal_tier::lookupBytes.data(), personal_tier::lookupBytes.size()) ? 1 : 0;
        abi.store(a);
        Log("RUN_RECORD_ABI|ok=%d", a);
    }
    return a == 1;
}
U32 ItemAt(UP inventory, int index) noexcept {
    if (!inventory || index < 0 || !Abi()) return 0xFFFFFFFFu;
    U32 packed = 0xFFFFFFFFu;
    __try { Fn<void*(__fastcall*)(void*, U32*, int)>(kItemAtRva)(reinterpret_cast<void*>(inventory + 0x1C8), &packed, index); }
    __except (EXCEPTION_EXECUTE_HANDLER) { packed = 0xFFFFFFFFu; }
    return packed;
}
// what kind of thing, its colour; false = not kept (no row, a kind not shown)
inline bool Describe(U32 packed, U8& kind, U8& tier, bool& ammo) noexcept {
    kind = KindItem; tier = 0xFF; ammo = false;
    const U32 cat = packed >> 28, id = packed & 0x0FFFFFFFu;
    __try {
        if (cat == 0) {   // EquipParamWeapon (the lookup drops the +N digits): rarity +0x240, wepType +0x1A6
            const UP row = merchant_sell::WeaponRow(packed);
            if (!row) return false;
            ammo = merchant_sell::Ammo(Read<std::uint16_t>(row + 0x1A6));
            if (!ammo) { kind = KindGear; tier = std::min<U8>(Read<U8>(row + 0x240), 3); }
            return true;
        }
        if (cat == 4) {   // EquipParamGoods: goodsType +0x3E (11 = 潜在能力), rarity +0x79 (1 蓝 2 紫 3 金, as the weapons')
            struct { int id{-1}; U32 occurrence{}; UP fields{}; } r;
            Fn<UP(__fastcall*)(void*, int)>(personal_tier::lookupRva)(&r, static_cast<int>(id));
            if (!r.fields) return false;
            if (Read<U8>(r.fields + 0x3E) == 11) { kind = KindPower; tier = std::min<U8>(Read<U8>(r.fields + 0x79), 3); }
            return true;
        }
        return cat == 1 || cat == 2;   // protectors, accessories: plain
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The game's name as UTF-8 (weapons: the +N after it); false = none
inline bool Name(U32 packed, char (&out)[kNameBytes]) noexcept {
    out[0] = 0;
    const U32 cat = packed >> 28, id = packed & 0x0FFFFFFFu;
    const int fmg = cat == 0 ? 11 : cat == 1 ? 12 : cat == 2 ? 13 : cat == 4 ? 10 : -1;
    if (fmg < 0) return false;
    const wchar_t* w = nullptr;
    __try {
        const UP repo = Read<UP>(imageBase + kRepoRva);
        if (!repo) return false;
        using MsgFn = UP(__fastcall*)(UP, int, int, int);
        const int tries[2] = {static_cast<int>(cat == 0 ? id - id % 100 : id), static_cast<int>(cat == 0 ? id - id % 10000 : id)};
        for (int k = 0; k < 2 && !(w && *w); ++k) w = reinterpret_cast<const wchar_t*>(Fn<MsgFn>(kMsgGetRva)(repo, fmg, tries[k], 0));
        if (!w || !*w || !wcscmp(w, L"%null%")) return false;
        // UTF-8, cut at a whole character; room left for " +NN"
        size_t o = 0;
        for (const wchar_t* p = w; *p; ++p) {
            char b[8]; const int n = WideCharToMultiByte(CP_UTF8, 0, p, (*p >= 0xD800 && *p < 0xDC00 && p[1]) ? 2 : 1, b, sizeof b, nullptr, nullptr);
            if (n <= 0 || o + size_t(n) + 6 >= kNameBytes) break;
            memcpy(out + o, b, size_t(n)); o += size_t(n);
            if (*p >= 0xD800 && *p < 0xDC00 && p[1]) ++p;
        }
        out[o] = 0;
        if (cat == 0 && id % 100) sprintf_s(out + o, kNameBytes - o, " +%u", id % 100);
        return o > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
// one thing got / lost / a 潜在能力: merged into the last row when it is the same thing in the same second
inline void Add(U32 packed, int count, bool lost, bool power, const char* why) noexcept {
    if (count <= 0 || !live.load(std::memory_order_acquire) || packed == 0xFFFFFFFFu || !Abi()) return;
    const U32 key = packed + 1, h0 = (packed * 2654435761u) % kSlots;
    U32 slot = kSlots;
    U8 kind = 0, tier = 0xFF; std::uint16_t name = 0xFFFF;
    {   // seen before: its kind and name
        AcquireSRWLockShared(&lock);
        for (U32 k = 0; k < kSlots; ++k) {
            const U32 s = (h0 + k) % kSlots;
            if (slotKey[s] == key) { slot = s; kind = slotKind[s]; tier = slotTier[s]; name = slotName[s]; break; }
            if (!slotKey[s]) break;
        }
        ReleaseSRWLockShared(&lock);
    }
    char text[kNameBytes];
    bool ammo = false, fresh = slot == kSlots;
    if (fresh) {   // first sight this run: what it is and its name (outside the lock: the game's own lookups)
        const bool known = Describe(packed, kind, tier, ammo) && !ammo && Name(packed, text);
        if (power && known) kind = KindPower;
        AcquireSRWLockExclusive(&lock);
        for (U32 k = 0; k < kSlots; ++k) {
            const U32 s = (h0 + k) % kSlots;
            if (slotKey[s] == key) { slot = s; kind = slotKind[s]; tier = slotTier[s]; name = slotName[s]; fresh = false; break; }
            if (!slotKey[s]) {
                slot = s; slotKey[s] = key; slotKind[s] = kind; slotTier[s] = tier;
                if (known && v.names < kNames) { memcpy(v.name[v.names], text, kNameBytes); name = static_cast<std::uint16_t>(v.names++); }
                slotName[s] = name;
                break;
            }
        }
        ReleaseSRWLockExclusive(&lock);
    }
    if (name == 0xFFFF || (lost && kind != KindGear)) return;   // nameless, ammo, spent goods
    const U32 sec = std::min<U32>(clock.load(std::memory_order_relaxed), 0xFFFF);
    const U8 d = static_cast<U8>(std::clamp(day.load(std::memory_order_relaxed), 0, 2));
    // equipment (weapons, armour, talismans) is 获得 once per
    // expedition; one that comes back after a 失去 takes that row away instead. 潜在能力 and goods add up as before.
    const U32 cat = packed >> 28;
    const bool once = !power && (kind == KindGear || cat == 1 || cat == 2);
    AcquireSRWLockExclusive(&lock);
    if (once && !lost) {
        for (U32 i = v.rows; i-- > 0;) {
            Row& r = v.row[i];
            if (r.item != packed || !r.lost) continue;
            if (r.count > count) r.count = static_cast<std::uint16_t>(r.count - count);
            else { memmove(v.row + i, v.row + i + 1, sizeof(Row) * (v.rows - i - 1)); --v.rows; }
            ++v.version;
            ReleaseSRWLockExclusive(&lock);
            if (lines.fetch_add(1, std::memory_order_relaxed) < 600) Log("RUN_RECORD|back|%s|item=%08x|n=%d|sec=%u", why, packed, count, sec);
            return;
        }
        if (slot < kSlots) {
            if (slotGot[slot]) { ReleaseSRWLockExclusive(&lock); return; }
            slotGot[slot] = 1;
        }
    }
    Row* last = v.rows ? &v.row[v.rows - 1] : nullptr;
    if (last && last->item == packed && last->lost == U8(lost) && last->kind == kind && last->day == d && sec - last->sec <= 1)
        last->count = static_cast<std::uint16_t>(std::min<U32>(0xFFFF, last->count + U32(count)));
    else {
        if (v.rows == kRows) { memmove(v.row, v.row + 32, sizeof(Row) * (kRows - 32)); v.rows -= 32; }   // the oldest go
        v.row[v.rows++] = Row{packed, static_cast<std::uint16_t>(std::min(count, 0xFFFF)), static_cast<std::uint16_t>(sec), kind, tier, U8(lost), d, name, 0};
    }
    ++v.version;
    ReleaseSRWLockExclusive(&lock);
    if (lines.fetch_add(1, std::memory_order_relaxed) < 600)
        Log("RUN_RECORD|%s|%s|item=%08x|n=%d|kind=%u|tier=%u|sec=%u|day=%u|name=%u", lost ? "lost" : "got", why, packed, count, kind, tier, sec, d, name);
}
bool Recording() noexcept { return live.load(std::memory_order_acquire); }
void Got(U32 packed, int count) noexcept { Add(packed, count, false, false, "inventory"); }
void Lost(U32 packed, int count) noexcept { if ((packed >> 28) == 0) Add(packed, count, true, false, "inventory"); }
void Power(U32 packed, int count) noexcept { Add(packed, count, false, true, "power"); }
// RelicSystem.h: a new expedition (the last list goes), the run live with its clock and day, back at the roundtable
void Expedition() noexcept {
    AcquireSRWLockExclusive(&lock);
    const U32 serial = v.serial + 1, version = v.version + 1;
    memset(&v, 0, sizeof v); v.serial = serial; v.version = version;
    memset(slotKey, 0, sizeof slotKey); memset(slotGot, 0, sizeof slotGot);
    ReleaseSRWLockExclusive(&lock);
    live.store(false); clock.store(0); day.store(0); lines.store(0);
    Log("RUN_RECORD_EXPEDITION|serial=%u", serial);
}
void Clock(U32 sec, int dayNow) noexcept {
    clock.store(sec, std::memory_order_relaxed);
    day.store(std::clamp(dayNow - 1, 0, 2), std::memory_order_relaxed);
    if (!live.exchange(true, std::memory_order_acq_rel)) Log("RUN_RECORD_LIVE|serial=%u|sec=%u|day=%d", v.serial, sec, dayNow);
}
void Hub() noexcept { if (live.exchange(false)) Log("RUN_RECORD_HUB|serial=%u|rows=%u|names=%u", v.serial, v.rows, v.names); }

// ---- 队友的记录: for 遗物 查看's 记录 page. Each
// machine sends its rows on RelicPeers.inc's channel as type 11 (no names: the receiver's game has the same text, looked up
// once per item into a cache): at once on a new room, on change at most once a second, every 10 s otherwise (a teammate who
// came in later). One view per teammate, gone when they leave the room, fall silent or the room goes. All on the game thread
// (RelicPeers' tick) but the export (Abyss's render thread, under peerLock). Older Cores drop type 11 (unknown type).
namespace P = relic_sys::peers;
inline constexpr U8 kPeerType = 11;
inline constexpr ULONGLONG kPeerGapMs = 1000, kPeerEveryMs = 10000, kPeerStaleMs = 35000;
inline constexpr U32 kPeerSlots = 2048, kPeerTexts = 1024;
#pragma pack(push, 1)
struct PeerEnt { U32 item; std::uint16_t count, sec; U8 kind, tier, flags; };   // flags: bit 0 lost, bits 1-2 day
struct PeerMsg { P::Head h; U32 serial; std::uint16_t n, pad; PeerEnt e[kRows]; };   // sent as 36 + 11 n bytes
#pragma pack(pop)
inline constexpr U32 kPeerHead = U32(sizeof(PeerMsg) - sizeof(PeerEnt) * kRows);
static_assert(sizeof(PeerEnt) == 11 && kPeerHead == 36 && sizeof(PeerMsg) == P::kRecordMax && sizeof(PeerMsg) <= P::kRecvMax);
struct PeerMate { std::uint64_t steam; ULONGLONG at; U32 seq; View v; };
inline SRWLOCK peerLock = SRWLOCK_INIT;     // pm / pmN: the game thread writes, Abyss reads
inline PeerMate pm[5]{};
inline U32 pmN{}, pmVersion{};
inline U32 pKey[kPeerSlots]{};              // the name cache (game thread): item + 1, 0 = empty
inline std::uint16_t pName[kPeerSlots]{};   // into pText; 0xFFFF = none
inline char pText[kPeerTexts][kNameBytes]{};
inline U32 pTexts{}, pSeq{}, pSentVer{}, pLines{};
inline ULONGLONG pSentAt{};
inline std::uint64_t pRoom{};

// an item's name in this game: index into pText, -1 none
inline int PeerName(U32 packed) noexcept {
    const U32 key = packed + 1, h0 = (packed * 2654435761u) % kPeerSlots;
    for (U32 k = 0; k < kPeerSlots; ++k) {
        const U32 s = (h0 + k) % kPeerSlots;
        if (pKey[s] == key) return pName[s] == 0xFFFF ? -1 : pName[s];
        if (pKey[s]) continue;
        char t[kNameBytes];
        pKey[s] = key; pName[s] = 0xFFFF;
        if (pTexts < kPeerTexts && Name(packed, t)) { memcpy(pText[pTexts], t, kNameBytes); pName[s] = static_cast<std::uint16_t>(pTexts++); }
        return pName[s] == 0xFFFF ? -1 : pName[s];
    }
    return -1;
}
bool PeerTake(std::uint64_t from, const unsigned char* buf, int n) noexcept {
    static PeerMsg m; static View w; static std::uint16_t map[kPeerTexts];
    if (n < int(kPeerHead) || n > int(sizeof(PeerMsg))) return false;
    memcpy(&m, buf, std::size_t(n));
    if (m.n > kRows || n != int(kPeerHead + m.n * U32(sizeof(PeerEnt)))) return false;
    const ULONGLONG now = GetTickCount64();
    U32 i = 0; while (i < pmN && pm[i].steam != from) ++i;
    if (i < pmN && static_cast<std::int32_t>(m.h.seq - pm[i].seq) <= 0) { if (m.h.seq == pm[i].seq) pm[i].at = now; return true; }   // the same list again; both Steam APIs: an older one late
    if ((i == pmN && pmN >= 5) || !Abi()) return true;
    // the view, outside the lock (the game's text lookups); a full cache starts over first, so this list's names all fit
    if (pTexts + kRows > kPeerTexts) { memset(pKey, 0, sizeof pKey); pTexts = 0; }
    memset(map, 0xFF, sizeof map);
    w.rows = w.names = 0;
    for (U32 k = 0; k < m.n; ++k) {
        const PeerEnt& e = m.e[k];
        const int t = PeerName(e.item);
        if (t < 0) continue;
        if (map[t] == 0xFFFF) { if (w.names >= kNames) continue; memcpy(w.name[w.names], pText[t], kNameBytes); map[t] = static_cast<std::uint16_t>(w.names++); }
        w.row[w.rows++] = Row{e.item, e.count, e.sec, e.kind <= KindItem ? e.kind : U8(KindItem), e.tier, U8(e.flags & 1), U8(std::min((e.flags >> 1) & 3, 2)), map[t], 0};
    }
    AcquireSRWLockExclusive(&peerLock);
    if (i == pmN) { pm[i].steam = from; ++pmN; }
    PeerMate& x = pm[i];
    x.at = now; x.seq = m.h.seq;
    x.v.size = sizeof(View); x.v.version = ++pmVersion; x.v.serial = m.serial; x.v.rows = w.rows; x.v.names = w.names;
    memcpy(x.v.row, w.row, sizeof(Row) * w.rows); memcpy(x.v.name, w.name, std::size_t(kNameBytes) * w.names);
    ReleaseSRWLockExclusive(&peerLock);
    if (pLines++ < 300) Log("RUN_RECORD_PEER|from=%llx|seq=%u|serial=%u|sent=%u|rows=%u|names=%u|cache=%u", static_cast<unsigned long long>(from), m.h.seq, m.serial, unsigned(m.n), w.rows, w.names, pTexts);
    return true;
}
void PeerClear() noexcept {   // the room went (or another one): the next one hears ours at once
    pRoom = 0;
    if (!pmN) return;
    AcquireSRWLockExclusive(&peerLock); pmN = 0; ReleaseSRWLockExclusive(&peerLock);
    Log("RUN_RECORD_PEER_CLEAR");
}
void PeerTick(ULONGLONG now) noexcept {
    const auto& p = sinner_invasion::coop::party;
    for (U32 i = 0; i < pmN;) {   // left the room or silent
        if (sinner_invasion::coop::Member(pm[i].steam) && now - pm[i].at <= kPeerStaleMs) { ++i; continue; }
        Log("RUN_RECORD_PEER_GONE|from=%llx|left=%u", static_cast<unsigned long long>(pm[i].steam), unsigned(!sinner_invasion::coop::Member(pm[i].steam)));
        AcquireSRWLockExclusive(&peerLock); if (i != pmN - 1) pm[i] = pm[pmN - 1]; --pmN; ReleaseSRWLockExclusive(&peerLock);
    }
    std::uint64_t room = p.lobby;
    for (U32 k = 0; k < p.count && k < 6; ++k) room = room * 1000003u ^ p.members[k];
    AcquireSRWLockShared(&lock); const U32 ver = v.version; ReleaseSRWLockShared(&lock);
    if (!(room != pRoom || (ver != pSentVer && now - pSentAt >= kPeerGapMs) || now - pSentAt >= kPeerEveryMs)) return;
    static PeerMsg m;
    AcquireSRWLockShared(&lock);
    const U32 sent = v.version;
    m.serial = v.serial; m.n = static_cast<std::uint16_t>(v.rows); m.pad = 0;
    for (U32 k = 0; k < v.rows; ++k) { const Row& r = v.row[k]; m.e[k] = PeerEnt{r.item, r.count, r.sec, r.kind, r.tier, U8((r.lost ? 1 : 0) | (std::min<U8>(r.day, 2) << 1))}; }
    ReleaseSRWLockShared(&lock);
    if (sent != pSentVer || !pSeq) { pSentVer = sent; pSeq = pSeq ? pSeq + 1 : static_cast<U32>(now) | 1u; if (pLines++ < 300) Log("RUN_RECORD_PEER_SEND|seq=%u|serial=%u|rows=%u|bytes=%u", pSeq, m.serial, unsigned(m.n), kPeerHead + m.n * U32(sizeof(PeerEnt))); }
    m.h = P::Make(static_cast<P::Type>(kPeerType), p, pSeq);
    P::SendAll(p, &m, kPeerHead + m.n * U32(sizeof(PeerEnt)));
    pSentAt = now; pRoom = room;
}
}  // namespace run_record

// Abyss: the list when it changed since token `known` (header, the rows and names in use); returns the token it now holds
// (never 0, so 0 asks for a first copy; 0 back = no such view: a wrong size).
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_RunRecordPollV1(run_record::View* out, U32 known) noexcept {
    using namespace run_record;
    if (!out || out->size != sizeof(View)) return 0;
    AcquireSRWLockShared(&lock);
    const U32 ver = v.version | 0x80000000u;
    if (ver != known) {
        out->version = v.version; out->serial = v.serial; out->rows = v.rows; out->names = v.names;
        memcpy(out->row, v.row, sizeof(Row) * v.rows);
        memcpy(out->name, v.name, size_t(kNameBytes) * v.names);
    }
    ReleaseSRWLockShared(&lock);
    return ver;
}
// a teammate's list (steam id), as above; 1 back = none from that teammate (not in the room, an older Core, not heard yet)
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_RunRecordPeerPollV1(std::uint64_t steam, run_record::View* out, U32 known) noexcept {
    using namespace run_record;
    if (!out || out->size != sizeof(View)) return 0;
    U32 ver = 1;
    AcquireSRWLockShared(&peerLock);
    U32 i = 0; while (i < pmN && pm[i].steam != steam) ++i;
    if (i < pmN) {
        const View& x = pm[i].v;
        ver = x.version | 0x80000000u;
        if (ver != known) {
            out->version = x.version; out->serial = x.serial; out->rows = x.rows; out->names = x.names;
            memcpy(out->row, x.row, sizeof(Row) * x.rows);
            memcpy(out->name, x.name, size_t(kNameBytes) * x.names);
        }
    }
    ReleaseSRWLockShared(&peerLock);
    return ver;
}
