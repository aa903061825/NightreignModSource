// 局内状态跨重启／重连. Included inside namespace relic_sys after RelicSystem's run / st.
// Each machine has a run id: solo or the room owner makes one when its run goes live, a member takes the owner's (peers
// 装备 carries it; a member whose owner says nothing for 20 s makes its own). While a run is live in a room, Core keeps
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
};
#pragma pack(pop)
struct State { bool live{}, decided{}, have{}; ULONGLONG liveAt{}, saveAt{}; U32 sig{}, saves{}; File cand{}; U8 hero{0xFF}; };
inline State rs{};
inline std::int64_t Unix() noexcept { FILETIME f{}; GetSystemTimeAsFileTime(&f); ULARGE_INTEGER u{}; u.LowPart = f.dwLowDateTime; u.HighPart = f.dwHighDateTime; return static_cast<std::int64_t>(u.QuadPart / 10000000ULL) - 11644473600LL; }
inline bool Path(wchar_t (&out)[1100]) noexcept {
    if (!store.path[0]) return false;
    wchar_t dir[1024]{}; wcscpy_s(dir, store.path); wchar_t* q = wcsrchr(dir, L'\\'); if (!q) return false; *q = 0;
    swprintf_s(out, L"%s\\EldenNR-RelicRun.bin", dir); return true;
}
// v6 = the same bytes without the v7 tail (questOnly, spare, quest): a run saved by a Core before v7 still comes back, with no quests kept
inline constexpr U32 SizeV6 = static_cast<U32>(offsetof(File, questOnly));
static_assert(SizeV6 + 4 + sizeof(quest::Keep) == sizeof(File));
inline bool Read(File& f) noexcept {
    wchar_t p[1100]{}; if (!Path(p)) return false;
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    f = File{};
    DWORD got = 0; const BOOL ok = ReadFile(h, &f, sizeof f, &got, nullptr); CloseHandle(h);
    if (!ok || f.magic != Magic) return false;
    if (got == sizeof f && f.version == Version && f.size == sizeof f) return true;
    if (got == SizeV6 && f.version == 6 && f.size == SizeV6) {   // v6 file -> v7 with nothing on the board
        f.version = Version; f.size = sizeof f; f.questOnly = 0; f.quest = quest::Keep{};
        Log("RELIC_RUN_READ_V6|run=%08x", f.run);
        return true;
    }
    return false;
}
inline bool Write(const File& f) noexcept {
    wchar_t p[1100]{}, t[1110]{}; if (!Path(p)) return false; swprintf_s(t, L"%s.tmp", p);
    HANDLE h = CreateFileW(t, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0; const BOOL ok = WriteFile(h, &f, sizeof f, &put, nullptr); CloseHandle(h);
    return ok && put == sizeof f && MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
inline void Fill(File& f, ULONGLONG now) noexcept {
    f = File{}; f.magic = Magic; f.version = Version; f.size = sizeof f; f.run = peers::s.run;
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
    if (f.questOnly) return;
    run.maxDay = std::max(run.maxDay, f.maxDay); run.nlStart = f.nlStart; run.mode = f.mode; run.level = f.level;
    if (f.reviveDay > 0) { st.day = f.reviveDay; st.charge = f.charge != 0; }
    const bool sameEngine = eng::run.e == (f.engine == 0xFF ? -1 : static_cast<int>(f.engine));
    if (sameEngine) {
        eng::run.started = eng::run.started || f.started; eng::run.highest = std::max(eng::run.highest, f.highest);
        eng::run.stacks = f.stacks; eng::run.stackUntil = f.stackMs ? now + f.stackMs : 0;
        if (eng::run.e == eng::Ascetic) {
            AcquireSRWLockExclusive(&eng::ascLock);
            eng::ascPurchases = f.spare[1] | (static_cast<U32>(f.spare[2]) << 8);
        }
        eng::exchanges = f.exchanges;
        eng::queued = std::min<U32>(f.queued, eng::kQueue); memcpy(eng::queue, f.queue, sizeof eng::queue);
        if (eng::run.e == eng::Ascetic) ReleaseSRWLockExclusive(&eng::ascLock);
        if (eng::run.e == eng::Thin) {
            eng::thin.n = std::min<U32>(f.thinN, eng::kQueue); memcpy(eng::thin.bank, f.thinBank, sizeof eng::thin.bank);
            eng::thin.nights = std::max(eng::thin.nights, f.thinNights); eng::thin.fails = f.thinFails; eng::thin.lost = f.thinLost; eng::thin.paid = f.thinPaid;
            for (int d = 0; d < 4; ++d) eng::thin.died[d] = std::max(eng::thin.died[d], f.thinDied[d]);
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
    rs = State{}; rs.live = true; rs.liveAt = now; peers::s.run = 0;
    File f{};
    if (Read(f) && f.run && f.hero == static_cast<U8>(Hero()) && Unix() - f.savedAt <= MaxAgeS && Unix() >= f.savedAt) {
        rs.have = true; rs.cand = f; eng::hold = !f.questOnly; quest::RestoreOpen();
        Log("RELIC_RUN_CANDIDATE|run=%08x|age_s=%lld|max_day=%d|quest_only=%u", f.run, Unix() - f.savedAt, f.maxDay, unsigned(f.questOnly));
    }
}
inline void Tick(ULONGLONG now) noexcept {
    if (!rs.live) return;
    const auto& p = sinner_invasion::coop::party;
    const bool room = p.count >= 2 && p.lobby && p.self;
    if (!peers::s.run) {
        // While a rejoining client's party is still loading it looks solo. Do not mint a
        // different id and overwrite the candidate before the owner's first loadout.
        if (rs.have && (!room || !p.owner) && now-rs.liveAt<WaitMs) return;
        const bool owner = !room || p.self == p.owner;
        U32 r = room && !owner ? peers::OwnerRun(p.owner) : 0;
        const char* from = r ? "owner" : owner ? "made" : "made_owner_silent";
        if (!r && (owner || now - rs.liveAt >= WaitMs)) r = (static_cast<U32>(rng(1 << 30)) << 1) | 1u;
        if (r) { peers::s.run = r; Log("RELIC_RUN_ID|run=%08x|from=%s|room=%u", r, from, unsigned(room)); }
    }
    if (!rs.decided && peers::s.run) {
        rs.decided = true; eng::hold = false;
        if (rs.have && rs.cand.run == peers::s.run) { Restore(rs.cand, now); rs.saveAt = now; rs.hero=rs.cand.hero; }   // the next keep after the board has folded it in
        else { quest::RestoreDecided(nullptr); if (rs.have) Log("RELIC_RUN_NOT_RESTORED|file=%08x|run=%08x", rs.cand.run, peers::s.run); }
    }
    if (rs.decided && room && now - rs.saveAt >= SaveMs) {
        rs.saveAt = now;
        File f{}; Fill(f, now);
        File g = f; g.savedAt = 0; const U32 sig = peers::Hash(&g, sizeof g);
        if (f.hero!=0xFF && sig != rs.sig && Write(f)) { rs.sig = sig; rs.hero = f.hero; if (rs.saves++ < 3) Log("RELIC_RUN_SAVED|run=%08x|n=%u", f.run, rs.saves); }
    }
}
// back at the hub: the run is over (settled)
inline void End() noexcept {
    if (rs.live) {
        // left before the settlement (back to the title) with quests on the board: only they wait for the same run
        bool kept = !run.settled && rs.have && !rs.decided;
        const bool same = rs.have && rs.cand.run == peers::s.run;
        if (!run.settled && (rs.saves || same) && peers::s.run &&
            (quest::Kept(quest::kept) || items::merchantRunes.load() || items::run.ms || items::run.grants || same)) {
            File f{}; Fill(f,GetTickCount64()); f.hero = rs.hero; f.questOnly = 1;
            if (same && quest::backDue) f.quest=rs.cand.quest;
            kept = Write(f);
            Log("RELIC_RUN_QUEST_KEPT|run=%08x|written=%u", f.run, unsigned(kept));
        }
        if (!kept && run.settled) { wchar_t p[1100]{}; if (Path(p)) DeleteFileW(p); }
    }
    rs = State{}; peers::s.run = 0; eng::hold = false; quest::restoreOpen = false;
}
} // namespace runsave
