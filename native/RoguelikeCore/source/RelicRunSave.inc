// 局内状态跨重启／重连. Included inside namespace relic_sys after RelicSystem's run / st.
// Each machine has a run id: solo or the room owner makes one when its run goes live, a member takes the owner's (peers
// 装备 carries it; after 20 s without an answer the member can play under a temporary id). While a run is live in a room, Core keeps
// what the run has built up next to the relic file (EldenNR-RelicRun.bin, every 5 s when it moved): settlement progress,
// the day's 濒死复苏, the 核心遗物 engine (少年得志 start, highest level, 猎首 stacks, 苦行 exchanges, orbs not given yet),
// 据点 layers / seen / counted (塔 layers), 定时补给 (clock, grants), 如履薄冰 (bank, nights, deaths), 一掷千金 (spins, the day's
// free spin), 流浪商人 (weapons sold). A game that comes back into the run (restart, or a reconnect that lost it)
// gets it back once it learns the run id and the file has the same id and hero (3 h at most). Gone at the settlement.
// + the board's own quests (quest::Keep). Left unsettled at the roundtable (title -> roundtable -> the
// room's run again), questOnly keeps the board and the two item tasks. Do not restore settlement, rolls or orbs.
namespace runsave {
inline constexpr U32 Magic = 0x31535252u, Version = 7;   // "RRS1" (2: + 商店; 3: 升级补给 top-up pass, 塔 layers; 4: 定时补给 clock; 5: 据点 units from the game's events; 6: 64 orbs, 如履薄冰, 一掷千金; 7: 任务)
inline constexpr std::int64_t MaxAgeS = 3 * 3600;
inline constexpr ULONGLONG SaveMs = 5000, WaitMs = 20000;
#pragma pack(push, 1)
// v69: optional after the raider byte. A real observation of RG+98, never a sum of balances.
// key + stamp identify a resumed native summary when a solo/owner has to mint another peer run id.
// v72: reached = past the goal, 调律 31 is over for the run. paid: v69-v71 one-time award, only kept for the layout.
struct AscMark { U32 reached, key; std::uint64_t stamp; U8 paid; };
inline constexpr U32 AscGoal = 100000;
// Spent, not remaining: raising the limit does not reset a resumed expedition. `used` past the limit counts the
// rolls 一掷千金 paid for with runes (their price goes by it), so the file needs no new field.
struct RerollMark { U32 used, key; std::uint64_t stamp; };
struct File {
    U32 magic, version, size, run; U8 hero, engine, started, charge; std::int64_t savedAt;
    int maxDay; U32 nlStart; int mode, level, reviveDay;
    int highest, stacks; U32 stackMs, exchanges, queued; eng::OrbReq queue[eng::kQueue];
    int layers[4]; std::uint16_t done[outpost::kN], ok[outpost::kN];
    U8 flaskDone, flaskCapMax; std::uint16_t merchantRunes10; U32 itemMs; U32 itemN, itemId[48], itemCount[48], grants, topup, towers;   // flask*: 圣杯瓶次数＋1 (were spare / pad, 0 before); merchantRunes10: 流浪商人, the runes sales brought in / 10 (was pad)
    shop::Keepsake shop;
    U32 thinN, thinNights, thinFails, thinLost, thinPaid; U8 thinDied[4]; eng::OrbReq thinBank[eng::kQueue];
    U32 wheelSpins; int wheelFreeDay;
    U8 questOnly, spare[3]; quest::Keep quest;   // v7: spare[0] item tasks, [1..2] 苦行 purchases (LE, zero in older files)
    U8 raider;   // optional trailer  v7 readers consume just the unchanged prefix
    AscMark asc;
    // v71 optional, following the intact v7 prefix, raider and v69 trailers.
    U32 youngStrong, youngOutpost, thinClaimed;
    U8 firstNightHeld;
    RerollMark reroll;   // 潜在能力刷新: optional after the complete v71 tail (zero if absent)
};
#pragma pack(pop)
inline constexpr U32 RaiderBaseBytes = static_cast<U32>(offsetof(File, raider));   // = the v7 size, what f.size says
inline constexpr U32 RaiderBytes = RaiderBaseBytes + 1;
inline constexpr U32 AscBytes = static_cast<U32>(offsetof(File, youngStrong));
inline constexpr U32 TuneBytes = static_cast<U32>(offsetof(File, reroll));
static_assert(offsetof(File, asc) == RaiderBytes && AscBytes == RaiderBytes + 17 && TuneBytes == AscBytes + 13 && sizeof(File) == TuneBytes + 16);
struct State { bool paidSaved{}; bool guestSeen{}, provisional{}, madeAlone{}; bool live{}, decided{}, have{}, restored{}; ULONGLONG liveAt{}, saveAt{}; U32 sig{}, saves{}; File cand{}; U8 hero{0xFF}; AscMark asc{}; bool ascDirty{}, ascWait{}; U32 tuningSig{}; RerollMark reroll{}; bool rerollReady{}, rerollDirty{}; };
inline State rs{};
// Even before migration, another peer can cache this loadout and use it once we
// become the owner. Zero already means "still waiting for the owner".
inline bool Ended() noexcept { return run.settled; }
inline U32 PublishedRun() noexcept { return rs.provisional || rs.madeAlone ? 0u : peers::s.run; }
inline U32 RerollLimit() noexcept { return 3u; } // add future local bonuses here
inline constexpr U32 Waiting = ~0u;
inline std::atomic<U32> rerollLeft{Waiting};
// 圆桌／训练场 (debug-panel orbs) roll from their own count. Not saved; full again on each walk into the
// training ground and on the way home from a run. Never touches the expedition's count or file.
inline std::atomic<U32> hubUsed{0};
inline U32 HubLeft() noexcept { const U32 l = RerollLimit(), u = hubUsed.load(); return u < l ? l - u : 0; }
inline U32 Over(U32 used) noexcept { const U32 l = RerollLimit(); return used > l ? used - l : 0; }
inline std::atomic<U32> rerollPaid{0};   // published with rerollLeft, read when that is 0
inline U32 PaidRolls() noexcept { return ::quest::atHub.load() ? Over(hubUsed.load()) : rerollPaid.load(); }
// Menu input may race the update callback. Serialize the shared .tmp, snapshots and transitions.
// Only the published count is needed on the guide rendering path.
inline SRWLOCK saveLock = SRWLOCK_INIT;
struct SaveLock {
    SaveLock() noexcept { AcquireSRWLockExclusive(&saveLock); }
    ~SaveLock() { ReleaseSRWLockExclusive(&saveLock); }
};
inline U32 Remaining() noexcept {
    const U32 limit = RerollLimit();
    return rs.reroll.used < limit ? limit - rs.reroll.used : 0;
}
inline void ShowRerolls() noexcept { rerollPaid = Over(rs.reroll.used); rerollLeft = Remaining(); }
inline std::int64_t Unix() noexcept { FILETIME f{}; GetSystemTimeAsFileTime(&f); ULARGE_INTEGER u{}; u.LowPart = f.dwLowDateTime; u.HighPart = f.dwHighDateTime; return static_cast<std::int64_t>(u.QuadPart / 10000000ULL) - 11644473600LL; }
inline bool Path(wchar_t (&out)[1100]) noexcept {
    if (!store.path[0]) return false;
    wchar_t dir[1024]{}; wcscpy_s(dir, store.path); wchar_t* q = wcsrchr(dir, L'\\'); if (!q) return false; *q = 0;
    swprintf_s(out, L"%s\\EldenNR-RelicRun.bin", dir); return true;
}
// v6 = the same bytes without the v7 tail (questOnly, spare, quest): a run saved by a Core before v7 still comes back, with no quests kept
inline constexpr U32 SizeV6 = static_cast<U32>(offsetof(File, questOnly));
static_assert(SizeV6 + 4 + sizeof(quest::Keep) == RaiderBaseBytes);
// A temporary guest id must not overwrite the last confirmed run. The main file and v7 layout are unchanged.
inline bool SavePath(wchar_t (&out)[1100], bool temporary) noexcept {
    return Path(out) && (!temporary || wcscat_s(out, L".pending") == 0);
}
inline bool Read(File& f, bool temporary = false) noexcept {
    wchar_t p[1100]{}; if (!SavePath(p, temporary)) return false;
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    f = File{};
    DWORD got = 0; const BOOL ok = ReadFile(h, &f, sizeof f, &got, nullptr); CloseHandle(h);
    if (!ok || f.magic != Magic) return false;
    if (f.version == Version && f.size == RaiderBaseBytes && f.raider <= 50) {
        if (got == RaiderBaseBytes || got == RaiderBytes) return true;   // zero-initialized tail
        const bool asc = f.asc.reached >= AscGoal && f.asc.reached != ~0u && f.asc.paid <= 1;
        if (got == AscBytes) return asc;
        const bool tail = f.firstNightHeld <= 1 && (asc || (!f.asc.reached && !f.asc.paid));
        if (got == TuneBytes) return tail;
        return got == sizeof f && tail && f.reroll.used;
    }
    if (got == SizeV6 && f.version == 6 && f.size == SizeV6) {   // v6 file -> v7 with nothing on the board
        f.version = Version; f.size = RaiderBaseBytes; f.questOnly = 0; f.quest = quest::Keep{}; f.raider = 0;
        Log("RELIC_RUN_READ_V6|run=%08x", f.run);
        return true;
    }
    return false;
}
inline bool Write(const File& input) noexcept {
    // Until the first party snapshot a solo fallback ID is not authoritative.
    // A matching native summary can advance its own counters in the old file,
    // never replace the verified ID, board, or outstanding reward queue.
    const bool waiting = rs.madeAlone && rs.have;
    const auto matches = [](const auto& a,const auto& b) {
        return a.stamp && a.stamp == b.stamp && a.key == b.key;
    };
    const bool same = waiting && input.hero == rs.cand.hero &&
        (matches(input.reroll,rs.cand.reroll) || matches(input.asc,rs.cand.asc));
    File merged{};
    if (same) {
        merged = rs.cand;
        if (input.reroll.used > merged.reroll.used) merged.reroll = input.reroll;
        if (input.asc.reached && !merged.asc.reached) merged.asc = input.asc;
        if (input.questOnly) merged.questOnly = 1;
    }
    const File& f = same ? merged : input;
    wchar_t p[1100]{}, t[1110]{}; if (!SavePath(p, (rs.provisional && rs.have) || (waiting && !same))) return false; swprintf_s(t, L"%s.tmp", p);
    HANDLE h = CreateFileW(t, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    const bool extended = f.youngStrong || f.youngOutpost || f.thinClaimed || f.firstNightHeld;
    const DWORD bytes = f.reroll.used ? static_cast<DWORD>(sizeof f) : extended ? TuneBytes : f.asc.reached ? AscBytes : RaiderBaseBytes + (f.raider ? 1u : 0u);
    DWORD put = 0; const BOOL ok = WriteFile(h, &f, bytes, &put, nullptr); CloseHandle(h);
    if (!ok || put != bytes || !MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    rs.paidSaved = !f.questOnly && f.engine == eng::Ascetic && f.queued;
    return true;
}
// Start only takes a file saved within MaxAgeS. Until  Fill never stamped savedAt (0), so no crash/rejoin
// snapshot was ever taken back, and since r4 (End -> Fill) neither was the title round trip (FB-7f4d7ba0, FB-ebc7ff1a).
inline bool Fresh(const File& f) noexcept { const std::int64_t t = Unix(); return f.savedAt > 0 && t >= f.savedAt && t - f.savedAt <= MaxAgeS; }
inline void Fill(File& f, ULONGLONG now) noexcept {
    f = File{}; f.magic = Magic; f.version = Version; f.size = RaiderBaseBytes; f.run = peers::s.run; f.savedAt = Unix(); f.raider = run.raider; f.asc = rs.asc; f.reroll = rs.reroll;
    const int hero = Hero(); f.hero = static_cast<U8>(hero < 0 ? 0xFF : hero);
    f.engine = static_cast<U8>(eng::run.e < 0 ? 0xFF : eng::run.e); f.started = eng::run.started ? 1 : 0; f.charge = st.charge ? 1 : 0;
    f.maxDay = run.maxDay; f.nlStart = run.nlStart; f.mode = run.mode; f.level = run.level; f.reviveDay = st.day;
    f.highest = eng::run.highest; f.stacks = eng::run.stacks; f.stackMs = eng::run.stackUntil > now ? static_cast<U32>(eng::run.stackUntil - now) : 0;
    if (eng::run.e == eng::Ascetic) {
        AcquireSRWLockExclusive(&eng::ascLock);
        eng::AscDrainLocked();
        const U32 k = eng::ascPurchases.load();
        f.spare[1] = static_cast<U8>(k); f.spare[2] = static_cast<U8>(k >> 8);
        ReleaseSRWLockExclusive(&eng::ascLock);
    }
    f.exchanges = eng::exchanges.load(); f.queued = eng::queued; memcpy(f.queue, eng::queue, sizeof f.queue);
    memcpy(f.layers, outpost::run.n, sizeof f.layers); memcpy(f.done, outpost::run.done, sizeof f.done); memcpy(f.ok, outpost::run.ok, sizeof f.ok);
    f.itemMs = items::run.ms; f.itemN = items::run.n;
    memcpy(f.itemId, items::run.id, sizeof f.itemId); memcpy(f.itemCount, items::run.count, sizeof f.itemCount);
    f.grants = items::run.grants; f.topup = items::run.next; f.towers = outpost::run.towers;
    f.shop = shop::Note();
    f.flaskDone = items::flask.done ? 1 : 0; f.flaskCapMax = items::flask.capMax;
    f.merchantRunes10 = static_cast<std::uint16_t>(std::min<U32>(items::merchantRunes.load() / 10, 0xFFFF));
    f.youngStrong = eng::run.youngStrong; f.youngOutpost = eng::run.youngOutpost;
    f.firstNightHeld = eng::run.e == eng::Young && eng::run.nightHeld == 1 ? 1 : 0;
    f.thinClaimed = eng::thin.claimed;
    f.thinN = eng::thin.n; f.thinNights = eng::thin.nights; f.thinFails = eng::thin.fails; f.thinLost = eng::thin.lost; f.thinPaid = eng::thin.paid;
    memcpy(f.thinDied, eng::thin.died, sizeof f.thinDied); memcpy(f.thinBank, eng::thin.bank, sizeof f.thinBank);
    AcquireSRWLockShared(&::lottery::lock); f.wheelSpins = ::lottery::state.runSpins; f.wheelFreeDay = ::lottery::state.freeDay; ReleaseSRWLockShared(&::lottery::lock);
    f.quest = quest::kept;
    f.spare[0] = 1; // with item tasks on partial snapshots, including an EMPTY starting loadout
}
inline void QuestBack(const File& f) noexcept {
    const quest::Keep& k = f.quest;
    Log("RELIC_RUN_QUEST_BACK|run=%08x|quest_only=%u|held=%x|counts=%u,%u,%u,%u,%u|done=%u,%u,%u,%u,%u|jiahao=%u/%u", f.run, unsigned(f.questOnly), k.held,
        k.count[0], k.count[1], k.count[2], k.count[3], k.count[4], k.done[0], k.done[1], k.done[2], k.done[3], k.done[4], k.jiahaoCount, k.jiahaoDone);
    quest::RestoreDecided(&k);
}
inline void ItemBack(const File& f) noexcept {
    if (f.questOnly && !f.spare[0]) return;
    auto& v = items::run;
    v.ms = (std::max)(v.ms, f.itemMs);
    if (f.itemN <= std::size(v.id)) {
        v.n = f.itemN;
        memcpy(v.id, f.itemId, sizeof f.itemId); memcpy(v.count, f.itemCount, sizeof f.itemCount);
        v.grants = f.grants; v.next = f.topup;
    }
    const U32 was = f.merchantRunes10 * 10u;
    U32 had = items::merchantRunes.load();
    while (had < was && !items::merchantRunes.compare_exchange_weak(had, was)) {}
    Log("RELIC_RUN_ITEM_BACK|run=%08x|partial=%u|runes=%u|ms=%u|grants=%u|next=%u|items=%u",
        f.run,unsigned(f.questOnly),items::merchantRunes.load(),v.ms,v.grants,v.next,v.n);
}
inline void Restore(const File& f, ULONGLONG now) noexcept {
    QuestBack(f);
    ItemBack(f);
    rs.reroll = f.reroll;
    rs.asc = f.asc;   // also on the title -> hub -> same room path, before the partial restore returns
    // Even a partial same-room return keeps permanent bonuses and the first-down flag.
    // Do not replay the settlement, bank or payout queue on the partial path.
    const bool sameEngine = eng::run.e == (f.engine == 0xFF ? -1 : static_cast<int>(f.engine));
    if (sameEngine && eng::run.e == eng::Young) {
        eng::run.youngStrong = std::max(eng::run.youngStrong, f.youngStrong);
        eng::run.youngOutpost = std::max(eng::run.youngOutpost, f.youngOutpost);
        if (f.firstNightHeld && !eng::run.nightHeld) { eng::run.nightHeld = 1; eng::run.nightHeldAt = now; eng::run.nightHeldKills = 1; }
        if (f.questOnly) for (U32 u = 0; u < outpost::kN; ++u) outpost::run.ok[u] |= f.ok[u];
    }
    if (sameEngine && eng::run.e == eng::Thin) {
        eng::thin.claimed = std::max(eng::thin.claimed, f.thinClaimed);
        for (int d = 0; d < 4; ++d) eng::thin.died[d] = std::max(eng::thin.died[d], f.thinDied[d]);
    }
    if (f.questOnly && sameEngine && (eng::run.e == eng::Peak || eng::run.e == eng::Young || eng::run.e == eng::Thin)) {
        eng::run.started = eng::run.started || f.started;
        eng::run.highest = std::max(eng::run.highest, f.highest);
    }
    if (f.questOnly && !(sameEngine && eng::run.e == eng::Gamble)) return;
    if (!f.questOnly) {
    if (f.raider <= 50) run.raider = std::max(run.raider, f.raider);
    run.maxDay = std::max(run.maxDay, f.maxDay); run.nlStart = f.nlStart; run.mode = f.mode; run.level = f.level;
    if (f.reviveDay > 0) { st.day = f.reviveDay; st.charge = f.charge != 0; }
    if (sameEngine) {
        eng::run.started = eng::run.started || f.started; eng::run.highest = std::max(eng::run.highest, f.highest);
        eng::run.stacks = f.stacks; eng::run.stackUntil = f.stackMs ? now + f.stackMs : 0;
        if (eng::run.e == eng::Ascetic) {
            AcquireSRWLockExclusive(&eng::ascLock);
            rs.paidSaved = f.queued != 0;
            eng::ascPurchases = f.spare[1] | (static_cast<U32>(f.spare[2]) << 8);
        }
        eng::exchanges = f.exchanges;
        eng::queued = std::min<U32>(f.queued, eng::kQueue); memcpy(eng::queue, f.queue, sizeof eng::queue);
        if (eng::run.e == eng::Ascetic) ReleaseSRWLockExclusive(&eng::ascLock);
        if (eng::run.e == eng::Thin) {
            eng::thin.n = std::min<U32>(f.thinN, eng::kQueue); memcpy(eng::thin.bank, f.thinBank, sizeof eng::thin.bank);
            eng::thin.nights = std::max(eng::thin.nights, f.thinNights); eng::thin.fails = f.thinFails; eng::thin.lost = f.thinLost; eng::thin.paid = f.thinPaid;
        }
    }
    }
    {   // 一掷千金's 攻击力 counts every spin of the run; the day's free spin stays used (any engine: the wheel itself)
        AcquireSRWLockExclusive(&::lottery::lock);
        if (!::lottery::state.rolled) {
            ::lottery::state.runSpins = std::max(::lottery::state.runSpins, f.wheelSpins);
            if (f.wheelFreeDay >= 0) ::lottery::state.freeDay = f.wheelFreeDay;
            ::lottery::runSpins.store(::lottery::state.runSpins);
        }
        ReleaseSRWLockExclusive(&::lottery::lock);
    }
    if (f.questOnly) return;
    for (int i = 0; i < 4; ++i) outpost::run.n[i] = std::max(outpost::run.n[i], f.layers[i]);
    outpost::run.towers = std::max(outpost::run.towers, f.towers);
    for (U32 u = 0; u < outpost::kN; ++u) { outpost::run.done[u] = static_cast<std::uint16_t>(outpost::run.done[u] | f.done[u]); outpost::run.ok[u] = static_cast<std::uint16_t>(outpost::run.ok[u] | f.ok[u]); }
    shop::Restore(f.shop);
    if (f.flaskDone) { items::flask.done = true; items::flask.restored = true; items::flask.capMax = std::max(items::flask.capMax, f.flaskCapMax); }
    Log("RELIC_RUN_RESTORED|run=%08x|age_s=%lld|engine_same=%u|started=%u|highest=%d|exchanges=%u|orbs=%u|layers=%d,%d,%d,%d|day=%d|max_day=%d|thin=%u/%u/%u|spins=%u|merchant_runes=%u",
        f.run, Unix() - f.savedAt, unsigned(sameEngine), unsigned(f.started), f.highest, f.exchanges, f.queued, f.layers[0], f.layers[1], f.layers[2], f.layers[3], f.reviveDay, f.maxDay,
        f.thinN, f.thinNights, f.thinFails, f.wheelSpins, f.merchantRunes10 * 10u);
}
// the run went live (after eng / 据点 / 道具 Start)
inline void Start(ULONGLONG now) noexcept {
    SaveLock guard;
    rerollLeft = Waiting;
    rs = State{}; rs.live = true; rs.liveAt = now; peers::s.run = 0;
    quest::waitingForOwner = false;
    quest::boardReady = false; quest::guestPaid = {};
    File f{};
    if (Read(f) && f.run && f.hero == static_cast<U8>(Hero()) && Fresh(f)) {
        rs.have = true; rs.cand = f; eng::hold = !f.questOnly || (f.engine == eng::Young && eng::run.e == eng::Young); quest::RestoreOpen();
        Log("RELIC_RUN_CANDIDATE|run=%08x|age_s=%lld|max_day=%d|quest_only=%u", f.run, Unix() - f.savedAt, f.maxDay, unsigned(f.questOnly));
    }
}
inline bool CanRestore(const State& state,U32 id) noexcept { return id && state.have && state.cand.run==id; }
// The result view reads the local player (slot zero) at RG + 0x68 + 0x30. Native
// 2098C0 -> 212580 only adds while PG+710 and RG+8E0 are set. Don't substitute PG+6C/70/110.
inline UP AscResult(UP data) noexcept {
    const UP g = ::Read<UP>(imageBase + GdmRva);
    if (!data || !g || ::Read<UP>(g + 8) != data) return 0;
    const UP rg = ::Read<UP>(g + 0x40);
    if (!rg || ::Read<UP>(rg) != imageBase + ::quest::kResultGameVt ||
        ::Read<UP>(rg + 8) != imageBase + ::quest::kSummaryDataVt || !::Read<U8>(rg + 0x8E0)) return 0;
    return rg;
}
// 调律 31 (v72) 累计获取100000卢恩前，增加获得的卢恩: eng::Tick puts the bonus on the engine row, AscTick marks the crossing.
// While a kept file is still to be matched (run id or native summary not known yet), its mark already counts.
inline bool AscSpent() noexcept { return rs.asc.reached || (rs.have && rs.cand.asc.reached && (!rs.decided || rs.ascWait)); }
inline void AscTick(UP data) noexcept {
    if (!rs.live || !rs.decided || !peers::s.run || run.settled || ::quest::atHub.load() ||
        !eng::run.live || eng::run.e != eng::Ascetic || !eng::cur.has[eng::AscEarlyRunes]) return;
    const UP rg = AscResult(data);
    const U32 earned = rg ? ::Read<U32>(rg + 0x98, ~0u) : ~0u;
    if (earned == ~0u) {
        if (!rs.ascWait) Log("RELIC_ASC_RUNES_WAIT|run=%08x|result_unavailable", peers::s.run);
        rs.ascWait = true;
        return;
    }
    rs.ascWait = false;
    const U32 key = ::Read<U32>(rg + 0x14);
    const auto stamp = ::Read<std::uint64_t>(rg + 0x18);
    // A solo or a restarted owner can mint a new peer run number. The identical native
    // summary still owns this mark. Never restore other engine state from that evidence.
    if (!rs.asc.reached && rs.have && stamp && rs.cand.asc.stamp == stamp && rs.cand.asc.key == key) {
        rs.asc = rs.cand.asc;
        rs.ascDirty = true;
    }
    if (!rs.asc.reached) {
        if (earned < AscGoal) return;
        rs.asc = {earned, key, stamp, 0};
        rs.ascDirty = true;
        Log("RELIC_ASC_EARLY_RUNES_END|run=%08x|earned=%u|goal=%u", peers::s.run, earned, AscGoal);
    } else if (stamp && (rs.asc.stamp != stamp || rs.asc.key != key)) {
        // Same live room run, new summary after the hub: carry the mark through another restart.
        rs.asc.stamp = stamp; rs.asc.key = key; rs.ascDirty = true;
    }
}
// An owner/solo restart can mint another peer id. Only the same active native
// summary may bridge that gap, never hero/time alone. Do not import other fields.
inline bool RerollTick(UP pg) noexcept {
    if (!rs.decided || run.settled || ::quest::atHub.load()) { rerollLeft = Waiting; return false; }
    const UP rg = AscResult(pg);
    const auto stamp = rg ? ::Read<std::uint64_t>(rg + 0x18) : 0;
    const U32 key = rg ? ::Read<U32>(rg + 0x14) : 0;
    if (!rs.rerollReady && rs.have && !rs.restored && rs.cand.reroll.used > rs.reroll.used && rs.cand.reroll.stamp) {
        if (!stamp) return true;  // preserve the existing save until RG is readable
        if (stamp == rs.cand.reroll.stamp && key == rs.cand.reroll.key) {
            rs.reroll = rs.cand.reroll;
            rs.rerollDirty = true;
        }
    }
    if (stamp && rs.reroll.used && (rs.reroll.stamp != stamp || rs.reroll.key != key)) {
        rs.reroll.key = key; rs.reroll.stamp = stamp; rs.rerollDirty = true;
    }
    if (!rs.rerollReady && rs.reroll.used)
        Log("ABILITY_REROLL_RESTORE|run=%08X|spent=%u|left=%u", peers::s.run, rs.reroll.used, Remaining());
    rs.rerollReady = true;
    ShowRerolls();
    return false;
}
// The caller still has the old view and can undo its record edits if persistence fails.
// expected 0: a roll paid with runes, `paid` of them before it.
inline bool SpendReroll(U32 expected, U32 paid) noexcept {
    SaveLock guard;
    if (::quest::atHub.load()) {
        if (expected != HubLeft() || (!expected && paid != Over(hubUsed.load()))) return false;
        hubUsed.fetch_add(1); return true;
    }
    if (!rs.live || !rs.decided || !rs.rerollReady || expected != Remaining() || (!expected && paid != Over(rs.reroll.used)) ||
        !peers::s.run || run.settled || ::quest::atHub.load() ||
        (rs.ascWait && rs.have && !rs.restored && rs.cand.asc.reached && !rs.asc.reached)) return false;
    File f{};
    Fill(f, GetTickCount64());
    if (f.hero == 0xFF) return false;
    if (rs.restored && quest::backDue) f.quest = rs.cand.quest;
    if (const UP rg = AscResult(PlayerData())) {
        if (const auto stamp = ::Read<std::uint64_t>(rg + 0x18)) {
            f.reroll.stamp = stamp;
            f.reroll.key = ::Read<U32>(rg + 0x14);
        }
    }
    ++f.reroll.used;
    if (!Write(f)) return false;
    rs.reroll = f.reroll; rs.rerollDirty = false; rs.hero = f.hero; ++rs.saves;
    ShowRerolls();
    return true;
}
// A crash while playing under a temporary id: only reuse the two marks already tied to the
// native summary. Never replay a provisional reward queue or attribute its quests to another run.
inline void PendingMarks() noexcept {
    File tmp{};
    if (!Read(tmp, true) || !Fresh(tmp) || tmp.hero != Hero()) return;
    const UP rg = AscResult(PlayerData());
    const auto stamp = rg ? ::Read<std::uint64_t>(rg + 0x18) : 0;
    const U32 key = rg ? ::Read<U32>(rg + 0x14) : 0;
    if (!stamp) return;
    if (!rs.asc.reached && tmp.asc.reached && tmp.asc.stamp == stamp && tmp.asc.key == key) {
        rs.asc = tmp.asc; rs.ascDirty = true;
    }
    if (tmp.reroll.used > rs.reroll.used && tmp.reroll.stamp == stamp && tmp.reroll.key == key) {
        rs.reroll = tmp.reroll; rs.rerollDirty = true;
    }
}
// Only the current owner may confirm a run. Once play has resumed, merging progress must
// not replay the starter awards, shop inventory, or an old queue of drops.
inline void LateOwner(U32 id, ULONGLONG now) noexcept {
    const bool same = CanRestore(rs,id) && Hero() == rs.cand.hero && Fresh(rs.cand);
    rs.provisional = false;
    quest::waitingForOwner = false;
    quest::guestPaid = {};
    peers::s.run = id;
    rs.sig = 0;
    if (same) {
        rs.restored = true;
        QuestBack(rs.cand);
        rs.saveAt = now;   // let the board fold before the next periodic write
        items::MerchantRaise(rs.cand.merchantRunes10 * 10u);
        if (!rs.cand.questOnly || rs.cand.spare[0]) {   // 定时补给's counts and clock, as ItemBack's rule
            U32 goods[48], kept[48]; memcpy(goods, rs.cand.itemId, sizeof goods); memcpy(kept, rs.cand.itemCount, sizeof kept);
            items::SupplyBack(goods, kept, rs.cand.itemN, rs.cand.itemMs, rs.cand.grants);
        }
        if (!rs.asc.reached && rs.cand.asc.reached) { rs.asc = rs.cand.asc; rs.ascDirty = true; }
        if (rs.cand.reroll.used > rs.reroll.used) { rs.reroll = rs.cand.reroll; rs.rerollDirty = true; }
    }
    Log("RELIC_RUN_LATE_OWNER|run=%08x|file=%08x|progress=%u", id, rs.cand.run, unsigned(same));
}
inline void Tick(ULONGLONG now) noexcept {
    SaveLock guard;
    if (!rs.live) return;
    const auto& p = sinner_invasion::coop::party;
    const bool room = p.count >= 2 && p.lobby && p.self;
    if (room && p.owner != p.self) rs.guestSeen = true;
    // The first party snapshot can arrive after the solo fallback. Until then
    // keep solo saves working, but never advertise that id during peers::Tick.
    if (rs.madeAlone && room && p.owner) {
        rs.madeAlone = false;
        quest::waitingForOwner = false;
        if (p.owner != p.self) {
            rs.provisional = true;
            quest::waitingForOwner = rs.have;
            if (rs.have) quest::HoldPaid(rs.cand.quest, now);
        }
    }
    // Becoming the owner does not authenticate our own temporary number.
    if (rs.provisional && room && p.owner && p.owner != p.self && !run.settled) {
        const U32 id = peers::OwnerRun(p.owner);
        if (id && Hero() >= 0) LateOwner(id, now);
    }
    if (!peers::s.run) {
        // While a rejoining client's party is still loading it looks solo. Do not mint a
        // different id and overwrite the candidate before the owner's first loadout.
        if (rs.have && (!room || !p.owner) && now-rs.liveAt<WaitMs) return;
        const bool owner = !room || p.self == p.owner;
        U32 r = room && !owner ? peers::OwnerRun(p.owner) : 0;
        const char* from = r ? "owner" : owner ? "made" : "made_owner_silent";
        if (!r && (owner || now - rs.liveAt >= WaitMs)) {
            rs.provisional = rs.guestSeen;
            rs.madeAlone = !room && !rs.provisional;
            // New stacks earned before the party appears are not included in the old file.
            quest::waitingForOwner = (rs.provisional || rs.madeAlone) && rs.have;
            r = (static_cast<U32>(rng(1 << 30)) << 1) | 1u;
            if (rs.provisional && r == rs.cand.run) r ^= 2u;
        }
        if (r) { peers::s.run = r; Log("RELIC_RUN_ID|run=%08x|from=%s|room=%u", r, from, unsigned(room)); }
    }
    if (!rs.decided && peers::s.run) {
        if (CanRestore(rs,peers::s.run) && Hero() < 0) return;   // the PGD is between loads
        rs.decided = true; eng::hold = false;
        if (CanRestore(rs,peers::s.run) && Hero() == rs.cand.hero) { Restore(rs.cand, now); rs.restored=true; rs.saveAt = now; rs.hero=rs.cand.hero; }   // the next keep after the board has folded it in
        else { quest::RestoreDecided(nullptr); if (rs.have) Log("RELIC_RUN_NOT_RESTORED|file=%08x|run=%08x", rs.cand.run, peers::s.run); }
        if (rs.provisional && rs.have) quest::HoldPaid(rs.cand.quest, now);
        if (rs.have) PendingMarks();
    }
    if (eng::run.e == eng::Ascetic && eng::cur.has[eng::AscEarlyRunes]) AscTick(PlayerData());
    const bool waitReroll = RerollTick(PlayerData());
    // Persist the crossing immediately, even during a temporary room disconnect.
    const bool waitSummary = rs.ascWait && rs.have && !rs.restored && rs.cand.asc.reached && !rs.asc.reached;
    const bool urgent = rs.ascDirty || rs.rerollDirty;
    if (rs.decided && !waitSummary && !waitReroll && (urgent || (room && now - rs.saveAt >= SaveMs))) {
        rs.saveAt = now;
        File f{}; Fill(f, now);
        if (urgent && rs.restored && quest::backDue) f.quest = rs.cand.quest;
        File g = f; g.savedAt = 0; const U32 sig = peers::Hash(&g, sizeof g);
        if (f.hero!=0xFF && (urgent || sig != rs.sig) && Write(f)) { rs.rerollDirty = rs.ascDirty = false; rs.sig = sig; rs.hero = f.hero; if (rs.saves++ < 3) Log("RELIC_RUN_SAVED|run=%08x|n=%u", f.run, rs.saves); }
        else if (rs.ascDirty) Log("RELIC_ASC_RUNES_SAVE_RETRY|run=%08x", f.run);
    }
}
// Only a confirmed peer run can restore the full queue. Persist the first
// failed attempt, then retire a saved order immediately on any insertion.
// A normal first-try success with no saved queue needs no extra disk I/O.
inline void PaidChanged(ULONGLONG now, bool inserted) noexcept {
    SaveLock guard;
    if (!rs.live || !rs.decided || !PublishedRun() || run.settled || ::quest::atHub.load() ||
        eng::run.e != eng::Ascetic || (inserted && !rs.paidSaved) ||
        (rs.ascWait && rs.have && !rs.restored && rs.cand.asc.reached && !rs.asc.reached) ||
        (!rs.rerollReady && rs.have && !rs.restored && rs.cand.reroll.used > rs.reroll.used)) return;
    File f{}; Fill(f, now);
    if (rs.restored && quest::backDue) f.quest = rs.cand.quest;
    if (f.hero == 0xFF || !Write(f)) {
        rs.saveAt = 0; rs.sig = 0;
        Log("RELIC_PAID_SAVE_RETRY|run=%08x", f.run);
        return;
    }
    rs.hero = f.hero; ++rs.saves; rs.saveAt = now;
    f.savedAt = 0; rs.sig = peers::Hash(&f, sizeof f);
}
// Newly credited layers must survive a disconnect before the next 5 s snapshot.
inline void KeepTuning(ULONGLONG now) noexcept {
    SaveLock guard;
    if (!rs.live || !rs.decided || !peers::s.run || run.settled) return;
    if (eng::run.e != eng::Young && eng::run.e != eng::Thin && eng::run.e != eng::Gamble && eng::run.e != eng::Peak) return;
    const auto& p = sinner_invasion::coop::party;
    if (!(p.count >= 2 && p.lobby && p.self)) return;
    const U32 values[] = {eng::run.youngStrong, eng::run.youngOutpost, static_cast<U32>(eng::run.nightHeld),
        eng::thin.claimed, eng::thin.n, eng::thin.died[1], eng::thin.died[2], eng::thin.died[3],
        eng::run.e == eng::Gamble ? ::lottery::runSpins.load() : 0u, static_cast<U32>(eng::run.highest), eng::queued};
    const U32 sig = peers::Hash(values, sizeof values);
    if (rs.tuningSig == sig) return;
    File f{}; Fill(f, now);
    if (rs.restored && quest::backDue) f.quest = rs.cand.quest;
    if (f.hero != 0xFF && Write(f)) {
        rs.tuningSig = sig; rs.hero = f.hero; ++rs.saves; rs.saveAt = now;
        f.savedAt = 0; rs.sig = peers::Hash(&f, sizeof f);
    } else Log("RELIC_TUNING_SAVE_RETRY|run=%08x", peers::s.run);
}
// back at the hub: the run is over (settled)
inline void End() noexcept {
    SaveLock guard;
    rerollLeft = Waiting; hubUsed = 0;
    if (rs.live) {
        // left before the settlement (back to the title) with quests on the board: only they wait for the same run
        bool kept = !run.settled && rs.have && !rs.decided;
        const bool same = rs.have && rs.cand.run == peers::s.run;
        if (!run.settled && (rs.saves || same || rs.asc.reached || rs.reroll.used) && peers::s.run &&
            (rs.reroll.used || rs.asc.reached || rs.tuningSig || quest::Kept(quest::kept) || items::merchantRunes.load() || items::run.ms || items::run.grants || same)) {
            File f{}; Fill(f,GetTickCount64()); if (rs.hero != 0xFF) f.hero = rs.hero; f.questOnly = 1;
            if (same && quest::backDue) f.quest=rs.cand.quest;
            kept = Write(f);
            Log("RELIC_RUN_QUEST_KEPT|run=%08x|written=%u", f.run, unsigned(kept));
        }
        if (!kept && run.settled) {
            wchar_t p[1100]{};
            if (Path(p)) DeleteFileW(p);
            if (SavePath(p, true)) DeleteFileW(p);
        }
    }
    quest::boardReady = false; quest::guestPaid = {}; quest::backDue = false;
    rs = State{}; peers::s.run = 0; eng::hold = false; quest::restoreOpen = false; quest::waitingForOwner = false;
}
} // namespace runsave
