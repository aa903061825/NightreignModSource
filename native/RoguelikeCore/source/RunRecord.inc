// 记录: what this expedition gave the local player and what it took, for Abyss's 记录 list
// (EldenNR_RunRecordPollV1). Inventory hooks remain event driven. Power sources:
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
// Installed powers: existing native grant observer and one bounded local snapshot per second.
// Abyss copies a View when its token changes.
namespace run_record {
// KindPower in both View and type 11: category 4 = EquipParamGoods, 0xE = PermanentBuffParam
// (record-only, no inventory object). Its FMG key comes from SpEffectParam, NOT the row id.
inline constexpr U32 kFavorCategory = 0xEu, kFavor = kFavorCategory << 28, kGoods = 4u << 28;
inline constexpr U32 kRows = 384, kNames = 256, kNameBytes = 96, kSlots = 512;
enum Kind : U8 { KindPower = 0, KindGear = 1, KindItem = 2 };
//  where a power came from. FromNone = gear, items, or an older
// Core's list. The 天赋树 and the relics hang some of the cards' own effects, so the effect alone does not tell.
enum From : U8 { FromNone = 0, FromPick = 1, FromCard = 2, FromTree = 3, FromRelic = 4, FromOther = 5 };
struct Row { U32 item; std::uint16_t count, sec; U8 kind, tier, lost, day; std::uint16_t name, from; };   // tier 0..3, 0xFF none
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
#ifdef NATIVE_SELFTEST
inline bool (*fixtureGoods)(U32,U8&) noexcept=nullptr;
inline bool (*fixtureName)(U32,int,U32,char (&)[kNameBytes]) noexcept=nullptr;
#endif
inline bool Describe(U32 packed, U8& kind, U8& tier, bool& ammo) noexcept {
    kind = KindItem; tier = 0xFF; ammo = false;
#ifdef NATIVE_SELFTEST
    if (fixtureName) { if ((packed>>28)==0) kind=KindGear; return true; }
#endif
    const U32 cat = packed >> 28, id = packed & 0x0FFFFFFFu;
    __try {
        if (cat == 0) {   // EquipParamWeapon (the lookup drops the +N digits): rarity +0x240, wepType +0x1A6
            const UP row = merchant_sell::WeaponRow(packed);
            if (!row) return false;
            ammo = merchant_sell::Ammo(Read<std::uint16_t>(row + 0x1A6));
            if (!ammo) { kind = KindGear; tier = std::min<U8>(Read<U8>(row + 0x240), 3); }
            return true;
        }
        if (cat == 4) {   // EquipParamGoods: goodsType +0x3E (11 = 潜在能力), rarity +0x78 (1 蓝 2 紫 3 金, as the weapons')
            struct { int id{-1}; U32 occurrence{}; UP fields{}; } r;
            Fn<UP(__fastcall*)(void*, int)>(personal_tier::lookupRva)(&r, static_cast<int>(id));
            if (!r.fields) return false;
            if (Read<U8>(r.fields + 0x3E) == 11) { kind = KindPower; tier = std::min<U8>(Read<U8>(r.fields + 0x78), 3); }
            return true;
        }
        return cat == 1 || cat == 2;   // protectors, accessories: plain
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline U32 FavorText(U32 id) noexcept;
// The game's name as UTF-8 (weapons: the +N after it); false = none
inline bool Name(U32 packed, char (&out)[kNameBytes], U32 permanent=0) noexcept {
    out[0] = 0;
    const U32 cat = packed >> 28, id = packed & 0x0FFFFFFFu;
    const int fmg = permanent ? 51 : cat == 0 ? 11 : cat == 1 ? 12 : cat == 2 ? 13 : cat == 4 ? 10 : cat == kFavorCategory ? 51 : -1;
    const U32 msg = permanent ? permanent : cat==kFavorCategory ? FavorText(id) : id;
    if (cat==kFavorCategory && !msg) return false;
#ifdef NATIVE_SELFTEST
    if (fixtureName) return fixtureName(packed,fmg,msg,out);
#endif
    if (fmg < 0) return false;
    const wchar_t* w = nullptr;
    __try {
        const UP repo = Read<UP>(imageBase + kRepoRva);
        if (!repo) return false;
        using MsgFn = UP(__fastcall*)(UP, int, int, int);
        const int tries[2] = {static_cast<int>(cat == 0 ? id - id % 100 : msg), static_cast<int>(cat == 0 ? id - id % 10000 : msg)};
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
// Called under lock. Never let a full equipment cache block a power.
inline U32 pressure{};
inline void Pressure(const char* why, U32 item) noexcept {
    ++pressure;
    if (pressure <= 8 || !(pressure & (pressure - 1)))
        Log("RUN_RECORD_LIMIT|%s|item=%08x|events=%u", why, item, pressure);
}
inline void Erase(U32 at) noexcept {
    --v.rows;
    memmove(v.row + at, v.row + at + 1, sizeof(Row) * (v.rows - at));
}
inline std::uint16_t Intern(const char* text, U32 item, bool power) noexcept {
    for (U32 i = 0; i < v.names; ++i)
        if (!strcmp(v.name[i],text)) return static_cast<std::uint16_t>(i);
    U32 at = v.names;
    if (at == kNames) {
        if (!power) { Pressure("inventory_names", item); return 0xFFFF; }
        bool pinned[kNames]{};
        for (U32 i=0; i<v.rows; ++i) if (v.row[i].kind == KindPower) pinned[v.row[i].name]=true;
        for (at=0; at<kNames && pinned[at]; ++at) {}
        if (at == kNames) { Pressure("power_names", item); return 0xFFFF; }
        // Retire all references before reusing this index, including cached lost/back entries.
        U32 out=0;
        for (U32 i=0; i<v.rows; ++i) if (v.row[i].name != at) v.row[out++]=v.row[i];
        v.rows=out;
        for (U32 i=0; i<kSlots; ++i) if (slotKey[i] && slotName[i]==at) slotName[i]=0xFFFF;
        Pressure("reclaim_name", item);
    } else ++v.names;
    strcpy_s(v.name[at], text);
    return static_cast<std::uint16_t>(at);
}
inline void Combine(Row& r, U32 count) noexcept {
    r.count=static_cast<std::uint16_t>(std::min<U32>(0xFFFF, r.count + count));
}
inline bool Append(Row r,U32* openingAt=nullptr) noexcept {
    Row* last = v.rows ? &v.row[v.rows - 1] : nullptr;
    if (!openingAt && last && last->item==r.item && last->lost==r.lost && last->kind==r.kind && last->day==r.day && last->from==r.from &&
        r.sec>=last->sec && r.sec-last->sec<=1) {
        Combine(*last,r.count); ++v.version; return true;
    }
    if (v.rows == kRows) {
        U32 i=0;
        while (i<v.rows && v.row[i].kind==KindPower) ++i;
        if (i==v.rows) {
            if (r.kind!=KindPower) { Pressure("inventory_rows",r.item); return false; }
            // Only powers remain. Fold a repeat into its first occurrence, preserving every distinct id.
            for (U32 j=0; j<v.rows; ++j) if (v.row[j].item==r.item) {
                Combine(v.row[j],r.count); ++v.version; return true;
            }
            for (U32 j=1; j<v.rows && i==v.rows; ++j) for (U32 k=0; k<j; ++k)
                if (v.row[k].item==v.row[j].item) { Combine(v.row[k],v.row[j].count); i=j; break; }
            if (i==v.rows) { Pressure("power_rows",r.item); return false; }
        }
        Pressure("reclaim_row",v.row[i].item); Erase(i);
    }
    if (openingAt) {
        const U32 pos=std::min(*openingAt,v.rows);
        memmove(v.row+pos+1,v.row+pos,sizeof(Row)*(v.rows-pos));
        v.row[pos]=r; *openingAt=pos+1; ++v.rows;
    } else v.row[v.rows++]=r;
    ++v.version; return true;
}
inline Row MakeRow(U32 packed, int count, U8 kind, U8 tier, bool lost, std::uint16_t name) noexcept {
    return {packed, static_cast<std::uint16_t>(std::min(count,0xFFFF)),
            static_cast<std::uint16_t>(std::min<U32>(clock.load(std::memory_order_relaxed),0xFFFF)),
            kind,tier,U8(lost),static_cast<U8>(std::clamp(day.load(std::memory_order_relaxed),0,2)),name,0};
}
// Inventory only. Resolve the first sight of an item outside the lock and re-probe before using any name index.
inline void Add(U32 packed, int count, bool lost) noexcept {
    if (count<=0 || !Recording() || packed==0xFFFFFFFFu || !Abi()) return;
    const U32 key=packed+1, h0=(packed*2654435761u)%kSlots;
    auto probe=[&]() noexcept {
        for (U32 k=0;k<kSlots;++k) {
            const U32 s=(h0+k)%kSlots;
            if (!slotKey[s] || slotKey[s]==key) return s;
        }
        return kSlots;
    };
    AcquireSRWLockExclusive(&lock);
    U32 slot=probe();
    if (slot<kSlots && !slotKey[slot]) {
        const U32 serial=v.serial;
        ReleaseSRWLockExclusive(&lock);
        char text[kNameBytes]{};
        U8 kind=KindItem, tier=0xFF;
        bool ammo=false;
        const bool known=Describe(packed,kind,tier,ammo) && !ammo && kind!=KindPower && Name(packed,text);
        AcquireSRWLockExclusive(&lock);
        if (!Recording() || v.serial!=serial) { ReleaseSRWLockExclusive(&lock); return; }
        slot=probe();
        if (slot<kSlots && !slotKey[slot]) {
            slotKey[slot]=key; slotKind[slot]=kind; slotTier[slot]=tier;
            slotName[slot]=known ? Intern(text,packed,false) : 0xFFFF;
        }
    }
    if (slot==kSlots || slotName[slot]==0xFFFF || (lost && slotKind[slot]!=KindGear)) {
        if (slot==kSlots) Pressure("inventory_cache",packed);
        ReleaseSRWLockExclusive(&lock); return;
    }
    const Row r=MakeRow(packed,count,slotKind[slot],slotTier[slot],lost,slotName[slot]);
    const U32 cat=packed>>28;
    if (!lost && (r.kind==KindGear || cat==1 || cat==2)) {
        for (U32 i=v.rows; i-- > 0;) {
            Row& prev=v.row[i];
            if (prev.item!=packed || !prev.lost) continue;
            if (prev.count>count) prev.count=static_cast<std::uint16_t>(prev.count-count);
            else Erase(i);
            ++v.version;
            ReleaseSRWLockExclusive(&lock);
            if (lines.fetch_add(1)<600) Log("RUN_RECORD|back|inventory|item=%08x|n=%d|sec=%u",packed,count,unsigned(r.sec));
            return;
        }
        if (slotGot[slot]) { ReleaseSRWLockExclusive(&lock); return; }
        slotGot[slot]=1;
    }
    const bool wrote=Append(r);
    ReleaseSRWLockExclusive(&lock);
    if (wrote && lines.fetch_add(1)<600)
        Log("RUN_RECORD|%s|inventory|item=%08x|n=%d|kind=%u|tier=%u|sec=%u|day=%u|name=%u",
            lost?"lost":"got",packed,count,unsigned(r.kind),unsigned(r.tier),unsigned(r.sec),unsigned(r.day),unsigned(r.name));
}
bool Recording() noexcept { return live.load(std::memory_order_acquire); }
void Got(U32 packed, int count) noexcept { Add(packed, count, false); }
void Lost(U32 packed, int count) noexcept { if ((packed >> 28) == 0) Add(packed, count, true); }
#include "RunRecordPowers.inc"
// RelicSystem.h: a new expedition (the last list goes), the run live with its clock and day, back at the roundtable
void Expedition() noexcept {
    AcquireSRWLockExclusive(&lock);
    const U32 serial = v.serial + 1, version = v.version + 1;
    memset(&v, 0, sizeof v); v.serial = serial; v.version = version;
    ResetPowers(); pressure=0;
    memset(slotKey, 0, sizeof slotKey); memset(slotGot, 0, sizeof slotGot);
    ReleaseSRWLockExclusive(&lock);
    live.store(false); clock.store(0); day.store(0); lines.store(0);
    if (MessageAbi()) param::Ensure(GetTickCount64());
    Log("RUN_RECORD_EXPEDITION|serial=%u", serial);
}
void Clock(U32 sec, int dayNow) noexcept {
    clock.store(sec, std::memory_order_relaxed);
    day.store(std::clamp(dayNow - 1, 0, 2), std::memory_order_relaxed);
    Start();
    if (EffectsAbi()) Scan(LocalPlayer(),GetTickCount64());
    ResolveOpening(RunOrigin(relic_sys::runsave::rs));
}
void Hub() noexcept { collecting.store(false); if (live.exchange(false)) Log("RUN_RECORD_HUB|serial=%u|rows=%u|names=%u", v.serial, v.rows, v.names); }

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
struct PeerEnt { U32 item; std::uint16_t count, sec; U8 kind, tier, flags; };   // flags: bit 0 lost, bits 1-2 day, 3-5 From (older Cores: 0 out, ignored in)
struct PeerMsg { P::Head h; U32 serial; std::uint16_t n, pad; PeerEnt e[kRows]; };   // sent as 36 + 11 n bytes
#pragma pack(pop)
inline constexpr U32 kPeerHead = U32(sizeof(PeerMsg) - sizeof(PeerEnt) * kRows);
static_assert(sizeof(PeerEnt) == 11 && kPeerHead == 36 && sizeof(PeerMsg) == P::kRecordMax && sizeof(PeerMsg) <= P::kRecvMax);
struct PeerMate { std::uint64_t steam; ULONGLONG at; U32 seq; View v; bool retryFavor; };
inline SRWLOCK peerLock = SRWLOCK_INIT;     // pm / pmN: the game thread writes, Abyss reads
inline PeerMate pm[5]{};
inline U32 pmN{}, pmVersion{};
inline U32 pKey[kPeerSlots]{};              // the name cache (game thread): item + 1, 0 = empty
inline std::uint16_t pName[kPeerSlots]{};   // into pText; 0xFFFF = none
inline char pText[kPeerTexts][kNameBytes]{};
inline U32 pKeys{}, pDrops{};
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
        char t[kNameBytes]{};
        ++pKeys; pKey[s] = key; pName[s] = 0xFFFF;
        if (pTexts < kPeerTexts && Text(packed, t)) { memcpy(pText[pTexts], t, kNameBytes); pName[s] = static_cast<std::uint16_t>(pTexts++); }
        if (pName[s]==0xFFFF && ((packed>>28)==kFavorCategory || (packed>>28)==4)) { pKey[s]=0; --pKeys; }
        return pName[s] == 0xFFFF ? -1 : pName[s];
    }
    return -1;
}
inline std::uint16_t PeerFrom(U8 flags) noexcept { const U8 f = (flags >> 3) & 7; return f <= FromOther ? f : FromNone; }
bool PeerTake(std::uint64_t from, const unsigned char* buf, int n) noexcept {
    static PeerMsg m; static View w; static std::uint16_t map[kPeerTexts];
    if (n < int(kPeerHead) || n > int(sizeof(PeerMsg))) return false;
    memcpy(&m, buf, std::size_t(n));
    if (m.n > kRows || n != int(kPeerHead + m.n * U32(sizeof(PeerEnt)))) return false;
    const ULONGLONG now = GetTickCount64();
    U32 i = 0; while (i < pmN && pm[i].steam != from) ++i;
    if (i < pmN && static_cast<std::int32_t>(m.h.seq - pm[i].seq) <= 0) {
        if (m.h.seq != pm[i].seq) return true;
        pm[i].at = now;
        if (!pm[i].retryFavor) return true; // retry if a peer arrived before our tables / messages
    }
    if ((i == pmN && pmN >= 5) || !MessageAbi()) return true;
    if (!favorCount.load()) param::Ensure(now);
    // the view, outside the lock (the game's text lookups); a full cache starts over first, so this list's names all fit
    if (pTexts + kRows > kPeerTexts || pKeys + kRows > kPeerSlots) { memset(pKey, 0, sizeof pKey); pKeys = pTexts = 0; }
    memset(map, 0xFF, sizeof map);
    w.rows = w.names = 0;
    int text[kRows];
    bool retryFavor=false;
    for (U32 k=0; k<m.n; ++k) {
        text[k]=PeerName(m.e[k].item);
        if (text[k]<0 && m.e[k].kind==KindPower) retryFavor=true;
    }
    // Allocate names for powers first, then copy rows in their original (chronological) order.
    for (int pass=0; pass<2; ++pass) for (U32 k=0; k<m.n; ++k) {
        const PeerEnt& e=m.e[k]; const int t=text[k];
        if (t<0 || map[t]!=0xFFFF || (pass==0)!=(e.kind==KindPower && !(e.flags&1))) continue;
        U32 j=0;
        while (j<w.names && strcmp(w.name[j],pText[t])) ++j;
        if (j==kNames) {
            if (++pDrops<=8 || !(pDrops&(pDrops-1))) Log("RUN_RECORD_PEER_LIMIT|item=%08x|drops=%u",e.item,pDrops);
            continue;
        }
        if (j==w.names) memcpy(w.name[w.names++],pText[t],kNameBytes);
        map[t]=static_cast<std::uint16_t>(j);
    }
    for (U32 k = 0; k < m.n; ++k) {
        const PeerEnt& e = m.e[k];
        const int t=text[k]; if (t<0 || map[t]==0xFFFF) continue;
        w.row[w.rows++] = Row{e.item, e.count, e.sec, e.kind <= KindItem ? e.kind : U8(KindItem), e.tier, U8(e.flags & 1), U8(std::min((e.flags >> 1) & 3, 2)), map[t], PeerFrom(e.flags)};
    }
    AcquireSRWLockExclusive(&peerLock);
    if (i == pmN) { pm[i].steam = from; ++pmN; }
    PeerMate& x = pm[i];
    x.at = now; x.seq = m.h.seq; x.retryFavor=retryFavor;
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
    for (U32 k = 0; k < v.rows; ++k) { const Row& r = v.row[k]; m.e[k] = PeerEnt{r.item, r.count, r.sec, r.kind, r.tier, U8((r.lost ? 1 : 0) | (std::min<U8>(r.day, 2) << 1) | ((r.from & 7) << 3))}; }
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
