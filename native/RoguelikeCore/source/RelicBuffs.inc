// 由 Core 维护的遗物增益。不同种类的圣杯瓶增益可共存，泡泡盾在新的一天补满。

//   泡泡盾                 NF-bubble-shield      出击时、复活后、与赐福交互后、新的一天挂上最高一层（层由原生链自己往下换）
//   自身辅助加攻击与强韧度 NF-self-prayer-attack 没有空槽可放 7037001 的魔法／移植法术：它们的增益行出现时由 Core 挂 7037001
//   圣杯瓶随机增益         NF-flask-random-buff  喝完（原生 625 监听 → 1 秒标记）后六选一；不同种共存，同种重新计时
//   圣杯瓶援护             NF-item-support       同一口为 30 米内我方回血，随机增益也会共享。
//                                               （8440200）那口不带 625，看 7010230 出现（每帧，Frame）
//   我方人物陷入濒死时     NF-ally-down-buff     本机上的队友角色血量从大于 0 变成 0 → 挂一层（每名队友一次，与赐福交互后重置）
//  潜在能力 等级降低时，提升攻击力（卡 8972230）：持有卡且等级低于本局到过的最高等级（eng::run.highest）→ 挂 8972231，回到最高等级就撤
// 行号见 RelicCatalog.generated.h（kBubble* / kSelfBuff* / kFlask* / kAllyDownRow）。

// RelicSystem.h 通过 Compute 选出各效果的最高品阶，以 NF-item-support 是否装备决定援护。
// Tick 在游戏线程定期更新增益，Frame 每帧捕捉短暂的喝瓶标记。
// 回到圆桌时调用 Off，角色变更时调用 Reset。

// 赐福交互 = 原生赐福对话脚本（m00 t000001000，esd/grace）每次按交互键都设旗 kGraceFlag，Core 读到就清（升不升级都算）。
// 赐福交互不会清掉标记。NR 赐福不走篝火恢复，EMEVD 里仅一个头目事件使用 BonfirelikeRecovery。
// 标记挂上和消失时写入 RELIC_GRACE 日志。
// 未实测：振奋香泡泡链挂在玩家身上（深渊只在头目身上见过）；
// 625 监听在玩家身上每口都触发；同一个增益没过期就重施法时，引擎是换新节点还是原地刷新（原地刷新就不会再挂一次 7037001）；
//队友倒地时本机那份角色的血量是不是 0（罪人联机 SinnerCoop.h 也拿血量 0 当）。
namespace buffs {
inline U8 bubbleGrade = 0, flaskGrade = 0, allyGrade = 0;
inline bool markOn = false, flaskMarkOn = false;
inline bool aidOn = false, slowSeen = false, slowDrink = false;   // 圣杯瓶援护; 7010230 seen last frame; a slow drink to handle
inline int level = -1;
inline std::uint64_t deadAt = 0;
inline bool bubbleDown = false;                          // 泡泡盾: HP was 0 since the last fill (refill on coming back)
inline std::uint64_t bubbleBackAt = 0; inline int bubbleRetry = 0;   // the last fresh fill: checked again for 10 s
inline int bubbleDay = -1, bubbleFillHp = 0, bubbleMinHp = 0;   // the day the bubble last saw; HP at the fill / lowest since
inline unsigned graceLogs = 0;
inline UP selfNode[std::size(relic_cat::kSelfBuffRow)]{};
inline U32 flaskGiven[6]{}, rng = 0;                   // the row each kind last put on (kind 1 = instant, none)
struct Mate { std::uint64_t key; UP actor; int hp; };
inline Mate mates[8]{}; inline U32 mateN = 0;        // the teammates seen last tick
inline std::uint64_t allyUsed[8]{}; inline U32 allyUsedN = 0;   // teammates that gave a stack since the last grace
inline constexpr std::uint64_t kAllyStackMs = 30000;   // one stack's time, on Core's clock
inline std::uint64_t allyUntil[std::size(relic_cat::kAllyDownRow)]{}; inline U32 allyRow = 0;   // stack ends; the row on
inline int rosterAbi = -1;
//  潜在能力 等级降低时，提升攻击力: the card and the attack row Core puts on
inline constexpr U32 kLevelDownCard = 8972230u, kLevelDownRow = 8972231u;
inline bool lowHeld = false, lowOn = false; inline int lowLevel = -1; inline unsigned lowLogs = 0;

inline void Reset() noexcept {
    bubbleGrade = flaskGrade = allyGrade = 0; markOn = flaskMarkOn = false; level = -1; deadAt = 0;
    aidOn = slowSeen = slowDrink = false;
    bubbleDown = false; bubbleBackAt = 0; bubbleRetry = 0; bubbleDay = -1; bubbleFillHp = bubbleMinHp = 0;
    for (UP& p : selfNode) p = 0;
    for (U32& f : flaskGiven) f = 0;
    mateN = allyUsedN = 0;
    for (std::uint64_t& u : allyUntil) u = 0;
    allyRow = 0;
    lowHeld = false; lowOn = false; lowLevel = -1;
}

// ---- 赐福 (泡泡盾 and 我方濒死 share it): the player used a grace =
// the grace talk script raised kGraceFlag (every press of the grace button, levelling or not; Core clears it), or
//   the level rose (NR levels up only at a grace), or
// the mark row went (eraseOnBonfireRecover; never saw it go at a grace, kept as a logged probe). A mark lost by dying
//   (5 s) is no grace. The mark stays on while either line is on.
inline const char* Grace(UP chr, UP data, std::uint64_t now) noexcept {
    const bool touched = shop::FlagOn(relic_cat::kGraceFlag);
    if (touched) shop::WriteFlag(relic_cat::kGraceFlag, 1, 0);
    { const int hp = Hp(chr); if (hp <= 0) { if (hp == 0) deadAt = now; return nullptr; } }   // -1 = loading, not dying
    const char* why = touched ? "grace" : nullptr;
    const int lv = data ? Read<int>(data + 0x68, -1) : -1;   // PlayerGameData level (RelicEngine.inc kLevelOff)
    if (lv > 0) { if (level > 0 && lv > level && !why) why = "level"; level = lv; }
    if (touched && graceLogs < 300) { ++graceLogs; Log("RELIC_GRACE|touch|level=%d|mark=%d", lv, Has(chr, relic_cat::kBubbleMark) ? 1 : 0); }
    if (!Has(chr, relic_cat::kBubbleMark)) {
        const bool died = deadAt && now - deadAt < 5000;
        if (markOn) {
            if (graceLogs < 300) { ++graceLogs; Log("RELIC_GRACE|mark_gone|died=%d|touched=%d|level=%d", died ? 1 : 0, touched ? 1 : 0, lv); }
            if (!died && !why) why = "mark";
        }
        Apply(chr, relic_cat::kBubbleMark, "grace_mark", true);
        markOn = Has(chr, relic_cat::kBubbleMark);
        if (graceLogs < 300) { ++graceLogs; Log("RELIC_GRACE|mark_on|ok=%d|died=%d", markOn ? 1 : 0, died ? 1 : 0); }
    }
    return why;
}
inline void GraceOff(UP chr) noexcept {
    if (markOn || Has(chr, relic_cat::kBubbleMark)) Remove(chr, relic_cat::kBubbleMark, "grace_off", true);
    if (shop::FlagOn(relic_cat::kGraceFlag)) shop::WriteFlag(relic_cat::kGraceFlag, 1, 0);   // a press with neither line on
    markOn = false; level = -1;
}

//  FB-6b42dc1e: nothing else takes the flag down. Last in the tick: 命运武器 and general_v1 have read it.
inline void SpendGrace() noexcept { if (shop::FlagOn(relic_cat::kGraceFlag)) shop::WriteFlag(relic_cat::kGraceFlag, 1, 0); }
// the effect node of each id on chr (0 = not on); the same walk as Present()
inline bool Nodes(UP chr, const U32* ids, U32 n, UP* out) noexcept {
    for (U32 i = 0; i < n; ++i) out[i] = 0;
    __try {
        const UP m = Read<UP>(chr + 0x190); if (!m || Read<UP>(m + 0x10) != chr) return false;
        unsigned guard = 0;
        for (UP node = Read<UP>(m + 8); node && guard < 4096; node = Read<UP>(node + 0x38), ++guard) {
            if (Read<U32>(node + 0x68) & 0x80000003u) continue;
            const U32 id = Read<U32>(node + 8);
            for (U32 i = 0; i < n; ++i) if (ids[i] == id) out[i] = node;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- 泡泡盾: layer k (振奋香药 503500, damage taken x0.1) goes when damaged and hands over to layer k-1 by itself. Core puts the top
// layer on when the line comes on, when the player comes back (HP 0 -> above 0: a respawn, or a teammate's revive,
//「复活后补满」), when the player used a grace (Grace) and when a new day starts (Day rises; the
// day-2 start had no fill at all, so a bubble spent on the night boss stayed spent). The game may still be clearing effects then: with
// no layer at all in the 10 s after a fill and the HP never lower than at the fill (no hit took them), it goes on again (up to 3 times).
inline void BubbleOff(UP chr) noexcept {
    for (const U32 id : relic_cat::kBubbleLayer) Remove(chr, id, "bubble_off", true);
}
inline void Bubble(UP chr, U8 g, const char* grace, std::uint64_t now) noexcept {
    const int cap = g <= 6 ? relic_cat::kBubbleCharges[g] : 0;
    if (!cap) {
        if (bubbleGrade) { BubbleOff(chr); Log("RELIC_BUBBLE|off"); }
        bubbleGrade = 0; bubbleDown = false; bubbleBackAt = 0; return;
    }
    const int hp = Hp(chr);
    if (hp == 0) { bubbleDown = true; bubbleBackAt = 0; return; }
    if (hp < 0) return;   // unreadable (loading): neither dead nor back
    const int day = Day();   // 1..3 (-1 unreadable, 0 none yet)
    const bool newDay = day > 0 && bubbleDay > 0 && day > bubbleDay;
    if (day > 0) bubbleDay = day;
    if (hp < bubbleMinHp) bubbleMinHp = hp;
    const char* why = g != bubbleGrade ? "equip" : grace ? grace : bubbleDown ? "revive" : newDay ? "day" : nullptr;
    if (!why && bubbleBackAt && now - bubbleBackAt < 10000 && bubbleRetry < 3 && bubbleMinHp >= bubbleFillHp) {
        U8 o[3]{};
        if (Present(chr, relic_cat::kBubbleLayer, 3, o, nullptr) && !o[0] && !o[1] && !o[2]) { why = "again"; ++bubbleRetry; }
    }
    bubbleGrade = g; bubbleDown = false;
    if (!why) return;
    if (strcmp(why, "again")) { bubbleBackAt = now; bubbleRetry = 0; bubbleFillHp = hp; }
    bubbleMinHp = hp;
    for (int k = 0; k < 3; ++k) if (k != cap - 1) Remove(chr, relic_cat::kBubbleLayer[k], "bubble_fill", true);
    Apply(chr, relic_cat::kBubbleLayer[cap - 1], "bubble_fill", true);
    Log("RELIC_BUBBLE|fill|why=%s|layers=%d|on=%d|mark=%d|level=%d|day=%d|hp=%d", why, cap, Has(chr, relic_cat::kBubbleLayer[cap - 1]) ? 1 : 0,
        markOn ? 1 : 0, level, day, hp);
}

// ---- 我方人物陷入濒死时: a teammate's character here going from HP > 0 to 0 on the same character (downed or dead; SinnerCoop.h
//takes HP 0 as "not standing" too) puts on one stack. Each stack lasts kAllyStackMs on
// Core's clock and only the row for the live count is on (kAllyDownRow[n - 1] holds the totals: 攻击力 1 + n×档值, 减伤 (1 - 档值)^n);
// using one row per stack would multiply the effects. The row is put on again at every new stack, so its own 30 s never ends first.
// One stack per teammate (Steam id, else the character) until the player uses a grace. Not while the player is down (its own rows
// would not take); that teammate counts again at its next fall. The row gone while standing (death) = the stacks are gone.
inline void AllyOff(UP chr) noexcept {
    for (const U32 id : relic_cat::kAllyDownRow) if (Has(chr, id)) Remove(chr, id, "ally_off", true);
    for (std::uint64_t& u : allyUntil) u = 0;
    allyRow = 0;
}
inline void AllyRow(UP chr, std::uint64_t now, const char* why, bool again) noexcept {
    U32 n = 0; for (std::uint64_t& u : allyUntil) { if (u && u <= now) u = 0; n += u ? 1u : 0u; }
    const U32 want = n ? relic_cat::kAllyDownRow[n - 1] : 0;
    if (want == allyRow && !again) return;
    if (allyRow && Has(chr, allyRow)) Remove(chr, allyRow, "ally_swap", true);
    if (want) Apply(chr, want, why, true);
    Log("RELIC_ALLY_DOWN|row|%u->%u|stacks=%u|why=%s|on=%d", allyRow, want, n, why, want && Has(chr, want) ? 1 : 0);
    allyRow = want;
}
inline void AllyDown(UP chr, U8 g, const char* grace, std::uint64_t now) noexcept {
    if (!g) {
        if (allyGrade) { AllyOff(chr); Log("RELIC_ALLY_DOWN|off"); }
        allyGrade = 0; mateN = allyUsedN = 0; return;
    }
    if (!allyGrade) Log("RELIC_ALLY_DOWN|on|grade=%u", unsigned(g));
    allyGrade = g;
    if (allyRow && Hp(chr) > 0 && !Has(chr, allyRow)) {
        Log("RELIC_ALLY_DOWN|lost|row=%u", allyRow);
        for (std::uint64_t& u : allyUntil) u = 0;
        allyRow = 0;
    }
    AllyRow(chr, now, "ally_expire", false);
    if (grace && allyUsedN) { Log("RELIC_ALLY_DOWN|reset|why=%s|used=%u", grace, allyUsedN); allyUsedN = 0; }
    const UP world = sinner_native::World(); if (!world) { mateN = 0; return; }
    if (rosterAbi < 0) { rosterAbi = sinner_native::RosterAbi() ? 1 : 0; Log("RELIC_ALLY_DOWN|roster_abi=%d", rosterAbi); }
    UP found[6]{}; const U32 n = sinner_native::Teammates(world, found, 6);
    Mate next[8]{}; U32 nn = 0;
    for (U32 i = 0; i < n && nn < 8; ++i) {
        const UP actor = found[i];
        const std::uint64_t steam = rosterAbi > 0 ? sinner_native::SteamOf(actor) : 0;
        const std::uint64_t key = steam ? steam : static_cast<std::uint64_t>(actor);
        const int hp = Hp(actor);
        int was = -1; for (U32 k = 0; k < mateN; ++k) if (mates[k].key == key && mates[k].actor == actor) was = mates[k].hp;
        next[nn++] = {key, actor, hp};
        if (!(was > 0 && hp == 0)) continue;
        bool used = false; for (U32 k = 0; k < allyUsedN; ++k) used |= allyUsed[k] == key;
        const unsigned long long who = key;
        if (used) { Log("RELIC_ALLY_DOWN|again|mate=%llx", who); continue; }
        if (Hp(chr) <= 0) { Log("RELIC_ALLY_DOWN|self_down|mate=%llx", who); continue; }
        if (allyUsedN < 8) allyUsed[allyUsedN++] = key;
        U32 slot = 0; for (U32 k = 1; k < std::size(allyUntil); ++k) if (allyUntil[k] < allyUntil[slot]) slot = k;   // a free one, else the oldest
        allyUntil[slot] = now + kAllyStackMs;
        Log("RELIC_ALLY_DOWN|mate=%llx|was=%d|used=%u", who, was, allyUsedN);
        AllyRow(chr, now, "ally_down", true);
    }
    for (U32 i = 0; i < nn; ++i) mates[i] = next[i];
    mateN = nn;
}

// ---- 使用魔法或祷告将辅助效果附加在自己身上时: with a root of the line on, a buff row that newly shows up (or comes back as a new
// node) -> the payload. Tracked while the line is off too, so equipping it with a buff already on does nothing.
inline void SelfBuff(UP chr) noexcept {
    constexpr U32 nr = static_cast<U32>(std::size(relic_cat::kSelfBuffRoot)), nb = static_cast<U32>(std::size(relic_cat::kSelfBuffRow));
    U32 ids[nr + nb]; UP node[nr + nb];
    for (U32 i = 0; i < nr; ++i) ids[i] = relic_cat::kSelfBuffRoot[i];
    for (U32 i = 0; i < nb; ++i) ids[nr + i] = relic_cat::kSelfBuffRow[i];
    if (!Nodes(chr, ids, nr + nb, node)) return;
    bool on = false; for (U32 i = 0; i < nr; ++i) on |= node[i] != 0;
    for (U32 i = 0; i < nb; ++i) {
        const UP p = node[nr + i];
        if (on && p && p != selfNode[i]) {
            Apply(chr, relic_cat::kSelfBuffPayload, "self_buff", true);
            Log("RELIC_SELF_BUFF|row=%u|payload=%d", relic_cat::kSelfBuffRow[i], Has(chr, relic_cat::kSelfBuffPayload) ? 1 : 0);
        }
        selfNode[i] = p;
    }
}

// ---- 使用圣杯瓶后，获得随机增益: the trigger re-arms itself (trigger -> rearm 0.5 s -> trigger); Core only puts it on when
// neither is there (start, after dying). The marker = a drink landed: put on one of six. (测): the six kinds are separate rows and stay side by side; the same kind again is taken off first so it
// runs a fresh 30 s (its rows are spCategory 20 / 160 / 202, which would refresh on their own; the remove makes it certain).
inline void FlaskGivenOff(UP chr) noexcept { for (U32& f : flaskGiven) { if (f) Remove(chr, f, "flask_off", true); f = 0; } }
inline void FlaskOff(UP chr) noexcept {
    Remove(chr, relic_cat::kFlaskTrigger, "flask_off", true); Remove(chr, relic_cat::kFlaskRearm, "flask_off", true);
    FlaskGivenOff(chr);
}
// (in-run 8440200, state 2015) makes c0000.hks ExecChangeFlask drink 7010230 (0.1 s) + 7010231
// instead of 501000, so state 625 never shows; 7010230 showing up is that drink. Every frame: 0.1 s is shorter than the 250 ms tick.
inline void Frame(UP chr) noexcept {
    if (!flaskGrade && !aidOn) { slowSeen = false; return; }
    const bool on = Has(chr, relic_cat::kSlowFlaskFlat);
    if (on && !slowSeen) slowDrink = true;
    slowSeen = on;
}
// A drink = the 625 marker (plain flask) or a slow drink. 圣杯瓶随机增益 rolls one of six; 圣杯瓶援护 puts on the bullet
// spawn for nearby allies (the slow drink's own heal + 全属性 +2), and the allies' copy of the buff just rolled.
inline void Flask(UP chr, U8 g, bool aid, std::uint64_t now) noexcept {
    if (g > 6) g = 0;
    if (!g && !aid) {
        if (flaskGrade || aidOn) { FlaskOff(chr); Log("RELIC_FLASK_BUFF|off"); }
        flaskGrade = 0; aidOn = false; flaskMarkOn = slowDrink = false; return;
    }
    if (flaskGrade && !g) FlaskGivenOff(chr);   // 随机增益 unequipped, 援护 stays
    if (aid != aidOn) Log("RELIC_FLASK_AID|on=%d", aid ? 1 : 0);
    flaskGrade = g; aidOn = aid;
    if (Hp(chr) <= 0) { slowDrink = false; return; }
    const U32 ids[3] = {relic_cat::kFlaskTrigger, relic_cat::kFlaskRearm, relic_cat::kFlaskMark};
    U8 o[3]{};
    if (!Present(chr, ids, 3, o, nullptr)) return;
    if (!o[0] && !o[1]) Apply(chr, relic_cat::kFlaskTrigger, "flask_arm", true);
    const bool slow = slowDrink; slowDrink = false;
    if ((o[2] && !flaskMarkOn) || slow) {
        int kind = -1;
        if (g) {
            if (!rng) rng = static_cast<U32>(now ^ chr ^ (chr >> 32)) | 1u;
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            kind = static_cast<int>(rng % 6);
            const U32 id = relic_cat::kFlaskBuff + (g - 1u) * 6u + static_cast<U32>(kind);
            const bool again = flaskGiven[kind] && Has(chr, flaskGiven[kind]);   // still on: refresh it
            if (again) Remove(chr, flaskGiven[kind], "flask_again", true);
            Apply(chr, id, "flask_buff", true);
            flaskGiven[kind] = kind == 1 ? 0 : id;   // 恢复专注 is instant
            unsigned held = 0; for (const U32 f : flaskGiven) held += f && Has(chr, f) ? 1u : 0u;
            Log("RELIC_FLASK_BUFF|grade=%u|kind=%d|id=%u|on=%d|again=%d|held=%u|slow=%d", unsigned(g), kind, id, Has(chr, id) ? 1 : 0, again ? 1 : 0, held, slow ? 1 : 0);
        }
        if (aid) {
            Apply(chr, slow ? relic_cat::kAidSpawnSlow : relic_cat::kAidSpawn, "flask_aid", true);
            if (kind >= 0) Apply(chr, relic_cat::kAidBuffSpawn + (g - 1u) * 6u + static_cast<U32>(kind), "flask_aid_buff", true);
            Log("RELIC_FLASK_AID|slow=%d|kind=%d", slow ? 1 : 0, kind);
        }
    }
    flaskMarkOn = o[2] != 0;
}

//---- 潜在能力 等级降低时，提升攻击力 (
// →): while the local player holds card 8972230 (its SpEffect) and its level (PlayerGameData +0x68) is
// below the highest level of this run (eng::run.highest: RunSave keeps it over a rejoin; Core's own level sets - 苦行 back to 7, the
// level caps - lower it too, so they are no level loss), row 8972231 (攻击力 x1.2, permanent, local) stays on; the level back at the
// highest -> off. Death strips the row; it goes on again once the player stands (HP > 0). Polled with the relic tick (250 ms, live run).
inline void LevelDownOff(UP chr) noexcept { if (lowOn || Has(chr, kLevelDownRow)) Remove(chr, kLevelDownRow, "level_down_off", true); lowOn = false; }
inline void LevelDown(UP chr, UP data, bool held) noexcept {
    if (!held) {
        if (lowHeld) { LevelDownOff(chr); if (lowLogs < 200) { ++lowLogs; Log("LEVEL_DOWN_CARD|not_held"); } }
        lowHeld = false; lowLevel = -1; return;
    }
    if (!lowHeld && lowLogs < 200) { ++lowLogs; Log("LEVEL_DOWN_CARD|held|highest=%d", eng::run.highest); }
    lowHeld = true;
    if (!eng::run.live || !data) return;
    const int lv = Read<int>(data + eng::kLevelOff, -1), top = eng::run.highest;
    if (lv < 1 || lv > 99 || top < 1) return;
    const bool want = lv < top;
    if (lv != lowLevel) {
        if (lowLogs < 200) { ++lowLogs; Log("LEVEL_DOWN_CARD|level=%d|highest=%d|was=%d|want=%d", lv, top, lowLevel, want ? 1 : 0); }
        lowLevel = lv;
    }
    if (!want) { if (lowOn) { LevelDownOff(chr); if (lowLogs < 200) { ++lowLogs; Log("LEVEL_DOWN_CARD|row_off|level=%d|highest=%d", lv, top); } } return; }
    if (Hp(chr) <= 0) return;   // dead / down / loading: the death strip takes the row; back on once standing
    if (!Has(chr, kLevelDownRow)) {
        Apply(chr, kLevelDownRow, lowOn ? "level_down_again" : "level_down", true);
        if (lowLogs < 200) { ++lowLogs; Log("LEVEL_DOWN_CARD|row_on|level=%d|highest=%d|again=%d|on=%d", lv, top, lowOn ? 1 : 0, Has(chr, kLevelDownRow) ? 1 : 0); }
    }
    lowOn = true;
}

inline void Tick(UP chr, UP data, U8 bubbleG, U8 flaskG, U8 allyG, bool aid, std::uint64_t now) noexcept {
    const char* grace = nullptr;
    if (bubbleG || allyG) grace = Grace(chr, data, now);
    else if (markOn || Has(chr,8974007u)) GraceOff(chr);
    else SpendGrace();
    Bubble(chr, bubbleG, grace, now);
    AllyDown(chr, allyG, grace, now);
    SelfBuff(chr);
    Flask(chr, flaskG, aid, now);
}
inline void Off(UP chr) noexcept {
    if (bubbleGrade) BubbleOff(chr);
    if (flaskGrade || aidOn) FlaskOff(chr);
    if (allyGrade) AllyOff(chr);
    if (lowHeld || lowOn) LevelDownOff(chr);
    if (markOn) GraceOff(chr);
    if (shop::FlagOn(relic_cat::kGraceFlag)) shop::WriteFlag(relic_cat::kGraceFlag, 1, 0);   // no stale press into the next run
    Reset();
}
}  // namespace buffs
