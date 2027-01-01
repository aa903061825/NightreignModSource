#pragma once
// 命运武器: the card's forge menu, the fighting clock and the promotions. Included after TrainingGround.h; Tick runs on the
// update thread before relic_sys::Tick, which consumes the grace flag read here.
#include "fate_reroll_abi.h"
namespace fate_weapon {
namespace offer {
bool NativeName(U32 affix, char (&out)[fate_reroll_abi::NameBytes]) noexcept;
bool NativeWeapon(U32 weapon, U32& icon, char (&out)[fate_reroll_abi::NameBytes]) noexcept;
}
enum class Phase : U32 { Idle, Wanted, Opening, Open, Closed, Grace, Tracking, Finished };
enum : U32 { ShowFighting = 0, ShowUnforged = 1, ShowAway = 2, ShowLost = 3, ShowResting = 4 };   // View::lost for Abyss
inline constexpr std::uint64_t QuietMs = 600, RetryMs = 2000, AckMs = 10000, LateMs = 3000, CloseMs = 1500, PollMs = 250, FindMs = 1000,
                               SummaryMs = 15000, SaveMs = 10000;
struct Run {
    Phase phase{Phase::Idle}; bool practice{}, shown{}, closing{}, lost{}, held{}, grace{}, again{};
    U32 serial{}, opens{}, tries{}, done{}, ms{};
    fate_forge::View weapon{}; MenuState menu{};
    std::uint64_t seenAt{}, quietAt{}, at{}, last{}, polledAt{}, foundAt{}, nextTry{}, savedAt{}; U32 savedMs{}, rerolls{};   // rerolls: stages paid whose affix is still to be picked (FateReroll.h)
};
inline Run run{};
inline bool HeldNow(UP player, U32 handle) noexcept {
    const UP equip = Read<UP>(player + recluse_latent::kEquipOffset);
    if (!equip || !handle || handle == ~0u) return false;
    const U32 left = Read<U32>(equip + recluse_latent::kEquipLeftSlot, ~0u), right = Read<U32>(equip + recluse_latent::kEquipRightSlot, ~0u);
    return (left < 3u && Read<U32>(equip + 0x1C + 4u * (2u * left)) == handle) || (right < 3u && Read<U32>(equip + 0x1C + 4u * (2u * right + 1u)) == handle);
}
inline bool MenuUp(MenuState& m) noexcept {
    const UP task = Read<UP>(Read<UP>(imageBase + 0x3C149D8) + 0xA0);
    if (!task || !m.handle[0] || Read<UP>(task + 0x100) != m.handle[0] || (m.handle[1] && Read<UP>(task + 0x180) != m.handle[1])) return false;
    __try { return NativeMenuOpen(&m); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void MenuClose(MenuState& m) noexcept {
    if (!MenuUp(m)) return;   // the native close is global: only while our own view is up
    __try { Fn<void(__fastcall*)(void*)>(abi::menuCloseRva)(&m); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool Busy() noexcept { return AnyNativeMenuOpen() || stone.stage != StoneStage::Idle || stoneRequests.load() != 0; }
inline bool Success() noexcept { __try { return NativeSuccess(); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
inline bool GraceTouched() noexcept { return relic_sys::shop::FlagOn(relic_cat::kGraceFlag); }
inline bool Summary(UP data, std::uint64_t& stamp, U32& key) noexcept {
    const UP rg = relic_sys::runsave::AscResult(data); if (!rg) return false;
    stamp = Read<std::uint64_t>(rg + 0x18); key = Read<U32>(rg + 0x14); return stamp != 0;
}
// What the card touches outside this file, replaced by the self-test.
struct Ops {
    fate_forge::OpenFn open{}; fate_forge::ResultFn result{}; fate_forge::InspectFn inspect{}; fate_forge::PromoteFn promote{};
    bool (*busy)() noexcept = &Busy; bool (*up)(MenuState&) noexcept = &MenuUp; void (*close)(MenuState&) noexcept = &MenuClose;
    bool (*success)() noexcept = &Success; bool (*grace)() noexcept = &GraceTouched; bool (*held)(UP, U32) noexcept = &HeldNow;
    bool (*summary)(UP, std::uint64_t&, U32&) noexcept = &Summary;
    bool files{true};
    fate_forge::RerollFn reroll{}; bool (*name)(U32, char (&)[fate_reroll_abi::NameBytes]) noexcept = &offer::NativeName;
    bool (*weapon)(U32, U32&, char (&)[fate_reroll_abi::NameBytes]) noexcept = &offer::NativeWeapon;
};
inline Ops ops{};
inline bool Linked() noexcept {
    if (ops.open) return true;
    const HMODULE m = GetModuleHandleW(L"NightreignTerrainFavor.dll"); if (!m) return false;
    Ops o = ops;
    o.result = reinterpret_cast<fate_forge::ResultFn>(GetProcAddress(m, "EldenNR_FateForgeResultV1"));
    o.inspect = reinterpret_cast<fate_forge::InspectFn>(GetProcAddress(m, "EldenNR_FateInspectV1"));
    o.promote = reinterpret_cast<fate_forge::PromoteFn>(GetProcAddress(m, "EldenNR_FatePromoteV1"));
    o.open = o.result && o.inspect && o.promote ? reinterpret_cast<fate_forge::OpenFn>(GetProcAddress(m, "EldenNR_FateForgeOpenV1")) : nullptr;
    o.reroll = reinterpret_cast<fate_forge::RerollFn>(GetProcAddress(m, "EldenNR_FateRerollV1"));
    if (o.open) ops = o;
    return ops.open != nullptr;
}

// ---- kept across a restart or a rejoin (next to the save, like the training ground's list). The native result summary's stamp
// and key name the expedition; without them (not readable) the room's run id does. Never carried into another run.
#pragma pack(push, 1)
struct File { U32 magic, version, size, room, key, phase, done, ms; std::uint64_t stamp; std::int64_t savedAt; fate_forge::View weapon; U32 rerolls, pad; };   // v2: + rerolls
#pragma pack(pop)
inline constexpr U32 Magic = 0x31574645u, FileVersion = 2u, FileV1 = sizeof(File) - 8u;   // "EFW1"
inline bool Upgrade(File& f, U32 got) noexcept {   // a v1 file (an update between two sessions of one expedition)
    if (got == sizeof f) return f.version == FileVersion;
    if (got != FileV1 || f.version != 1 || f.size != FileV1) return false;
    f.version = FileVersion; f.size = sizeof f; f.rerolls = f.pad = 0; return true;
}
inline bool Path(wchar_t (&out)[1024]) noexcept {
    if (!relic_sys::LanePath(out)) return false;
    wchar_t* p = wcsstr(out, L"EldenNR-Relics-"); if (!p) return false;
    wchar_t tail[256]{}; if (wcscpy_s(tail, p + 15)) return false;
    if (wchar_t* dot = wcsrchr(tail, L'.')) *dot = 0;
    return swprintf_s(p, size_t(1024 - (p - out)), L"EldenNR-FateWeapon-%s.bin", tail) > 0;
}
inline bool SameRun(const File& f, U32 room, std::uint64_t stamp, U32 key, std::int64_t unixNow) noexcept {
    if (f.magic != Magic || f.version != FileVersion || f.size != sizeof(File) || f.weapon.size != sizeof f.weapon) return false;
    if (f.savedAt <= 0 || unixNow < f.savedAt || unixNow - f.savedAt > relic_sys::runsave::MaxAgeS) return false;
    if (f.phase != U32(Phase::Grace) && f.phase != U32(Phase::Tracking) && f.phase != U32(Phase::Finished)) return false;
    if (f.stamp && stamp) return f.stamp == stamp && f.key == key;
    return f.room && f.room == room;
}
inline void Save(UP data, std::uint64_t now) noexcept {
    run.savedAt = now; run.savedMs = run.ms;
    if (run.practice || !ops.files) return;
    File f{Magic, FileVersion, sizeof(File), relic_sys::peers::s.run, 0, U32(run.phase), run.done, run.ms, 0, relic_sys::runsave::Unix(), run.weapon, run.rerolls, 0};
    ops.summary(data, f.stamp, f.key);
    wchar_t p[1024]{}, t[1032]{}; if (!Path(p) || swprintf_s(t, L"%s.tmp", p) < 0) return;
    const HANDLE h = CreateFileW(t, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    DWORD put = 0; const BOOL ok = WriteFile(h, &f, sizeof f, &put, nullptr); CloseHandle(h);
    if (!ok || put != sizeof f || !MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING)) Log("FATE_WEAPON_SAVE_FAILED|error=%lu", GetLastError());
}
inline bool Restore(UP data) noexcept {
    if (run.practice || !ops.files) return false;
    wchar_t p[1024]{}; if (!Path(p)) return false;
    const HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
    File f{}; DWORD got = 0; const BOOL ok = ReadFile(h, &f, sizeof f, &got, nullptr); CloseHandle(h);
    std::uint64_t stamp = 0; U32 key = 0; ops.summary(data, stamp, key);
    if (!ok || !Upgrade(f, got) || !SameRun(f, relic_sys::peers::s.run, stamp, key, relic_sys::runsave::Unix())) return false;
    run.phase = static_cast<Phase>(f.phase); run.done = std::min(f.done, 3u); run.ms = std::min(f.ms, StageMs); run.weapon = f.weapon; run.lost = true; run.rerolls = std::min(f.rerolls, 3u);
    run.shown = run.phase != Phase::Finished || run.done;
    Log("FATE_WEAPON_RESTORED|phase=%u|done=%u|ms=%u|weapon=%u|rerolls=%u", f.phase, run.done, run.ms, run.weapon.weapon, run.rerolls);
    return true;
}

// ---- the board: one goal per promotion, in fighting seconds
inline void Show() noexcept {
    std::array<U32, 4> goals{};
    const bool unforged = run.phase == Phase::Grace || (run.shown && run.phase >= Phase::Wanted && run.phase <= Phase::Closed);
    U32 n = 1, seconds = 0;
    if (!unforged) {
        const U32 left = run.phase == Phase::Finished ? 0 : Remaining(run.weapon);
        n = std::clamp(run.done + left, 1u, 3u);
        seconds = left ? run.done * StageSeconds + std::min(run.ms / 1000u, StageSeconds - 1u) : n * StageSeconds;
    }
    for (U32 k = 0; k < n; ++k) goals[k] = (k + 1) * StageSeconds;
    const U32 show = unforged ? ShowUnforged : run.lost ? ShowLost : !run.held ? ShowAway : run.at && run.last >= run.at && run.last - run.at <= FightMs ? ShowFighting : ShowResting;
    // fails = weapon, lost = what the clock waits for, paid = its quality now (4 = red), risk = rerolls waiting for a grace
    quest::Relic(Slot, run.shown, seconds, seconds, goals.data(), n, unforged ? 0u : run.weapon.weapon, show, unforged ? 0u : Tier(run.weapon), unforged ? 0u : run.rerolls);
}
}   // namespace fate_weapon
#include "FateReroll.h"
namespace fate_weapon {
inline void Reset(const char* why) noexcept {
    if (run.phase != Phase::Idle) Log("FATE_WEAPON_RESET|%s|phase=%u|done=%u|ms=%u", why, U32(run.phase), run.done, run.ms);
    if (run.phase == Phase::Opening || run.phase == Phase::Open || run.closing) ops.close(run.menu);
    offer::Forget(); run = Run{}; lastFight = 0;
    quest::Relic(Slot, false, 0, 0, nullptr, 0);
}
inline void Finish(UP data, std::uint64_t now, const char* why) noexcept {
    run.phase = Phase::Finished;
    Log("FATE_WEAPON_DONE|%s|weapon=%u|grade=%u|done=%u", why, run.weapon.weapon, Tier(run.weapon), run.done);
    Save(data, now);
}
inline void Forged(UP data, const fate_forge::View& v, std::uint64_t now) noexcept {
    run.weapon = v; run.done = run.ms = run.tries = run.rerolls = 0; run.lost = false; run.closing = true; run.quietAt = now; run.polledAt = 0;
    run.phase = Phase::Tracking; lastFight = 0;
    Log("FATE_WEAPON_FORGED|serial=%u|weapon=%u|grade=%u|affixes=%u,%u,%u|practice=%u", run.serial, v.weapon, Tier(v), v.affix[0], v.affix[1], v.affix[2], unsigned(run.practice));
    if (Remaining(v)) { run.shown = true; Save(data, now); }
    else { run.shown = false; Finish(data, now, "gold_forged"); }   // no quest: also takes a cancelled menu's entry off the board
}
inline void Menu(UP data, std::uint64_t now) noexcept {
    fate_forge::View v{}; v.serial = run.serial;
    if (ops.result(&v) == fate_forge::Ok) { Forged(data, v, now); return; }   // also after the view closed: the commit is asynchronous
    const bool up = ops.up(run.menu);
    if (run.phase == Phase::Opening) {
        if (up) run.phase = Phase::Open;
        else if (now - run.at >= AckMs) { run.phase = Phase::Closed; run.at = now; }
    } else if (run.phase == Phase::Open) {
        if (!up) { run.phase = Phase::Closed; run.at = now; }
    } else if (now - run.at >= LateMs) {
        run.phase = Phase::Grace; run.shown = true; run.menu = {};
        Log("FATE_WEAPON_NOT_CHOSEN|serial=%u|opens=%u|again_at_grace=1", run.serial, run.opens);
        Save(data, now);
    }
}
inline void Track(UP data, UP player, std::uint64_t now, std::uint64_t before) noexcept {
    if (now - run.polledAt >= PollMs) {
        run.polledAt = now;
        const bool find = run.lost && now - run.foundAt >= FindMs; if (find) run.foundAt = now;
        fate_forge::View v = run.weapon;
        const U32 seen = ops.inspect(&v, find ? 1u : 0u);
        if (seen == fate_forge::Ok) {
            if (run.lost || v.weapon != run.weapon.weapon) Log("FATE_WEAPON_NOW|weapon=%u|grade=%u|back=%u", v.weapon, Tier(v), unsigned(run.lost));
            v.serial = run.weapon.serial; run.weapon = v; run.lost = false;
        } else if (seen == fate_forge::NotFound && !run.lost) { run.lost = true; run.foundAt = now; Log("FATE_WEAPON_LOST|weapon=%u", run.weapon.weapon); }
        run.held = !run.lost && ops.held(player, run.weapon.handle);
        if (!Remaining(run.weapon)) { Finish(data, now, "gold_reached_elsewhere"); return; }   // the merchant or the volcano
    }
    run.at = lastFight.load(std::memory_order_relaxed);
    run.ms = std::min(run.ms + BattleMs(run.held, run.at, now, before), StageMs);
    if (run.ms >= StageMs && !run.lost && now >= run.nextTry) {
        fate_forge::View v = run.weapon;
        const U32 from = Tier(v), r = ops.promote(&v);
        Log("FATE_WEAPON_UP|result=%u|weapon=%u->%u|grade=%u->%u|stage=%u", r, run.weapon.weapon, v.weapon, from, Tier(v), run.done + 1u);
        if (r == fate_forge::Ok) {
            v.serial = run.weapon.serial; run.weapon = v; ++run.done; run.ms = run.tries = 0; run.polledAt = now; if (ops.reroll) { ++run.rerolls; offer::s.tries = 0; }
            if (!Remaining(v)) Finish(data, now, "gold"); else Save(data, now);
        } else if (r == fate_forge::NotReinforceable || ++run.tries >= 10) Finish(data, now, "no_higher_quality");
        else run.nextTry = now + RetryMs;
        return;
    }
    if (run.ms != run.savedMs && now - run.savedAt >= SaveMs) Save(data, now);
}
inline void Step(UP data, UP player, std::uint64_t now, bool hub, bool practice, bool card) noexcept {
    if ((hub && !practice) || practice != run.practice) { if (run.phase != Phase::Idle || run.shown) Reset(hub ? "roundtable" : "training_boundary"); run.practice = practice; if (hub && !practice) return; }
    const std::uint64_t before = run.last; run.last = now;
    const bool grace = ops.grace(), touched = grace && !run.grace; run.grace = grace;   // a flag that stays up is one touch
    if (run.closing) {
        if (!ops.up(run.menu)) { run.closing = false; run.menu = {}; }
        else if (ops.success() || now - run.quietAt >= CloseMs) ops.close(run.menu);
    }
    switch (run.phase) {
    case Phase::Idle: {
        if (!card) { run.seenAt = 0; return; }
        if (!run.seenAt) run.seenAt = now;
        std::uint64_t stamp = 0; U32 key = 0;
        if (!practice && !ops.summary(data, stamp, key) && now - run.seenAt < SummaryMs) return;   // is this a rejoin? the summary says
        if (Restore(data)) break;
        if (!Linked()) { Log("FATE_WEAPON_UNAVAILABLE|terrain_exports=0"); run.phase = Phase::Finished; return; }
        run.phase = Phase::Wanted; run.quietAt = 0;
        break;
    }
    case Phase::Wanted:
        if (ops.busy()) { run.quietAt = 0; break; }   // the reward menu the card came from, a grace's level-up menu
        if (!run.quietAt) run.quietAt = now;
        if (now - run.quietAt < QuietMs || now < run.nextTry) break;
        run.menu = {}; run.serial = Linked() ? ops.open(&run.menu) : 0; ++run.opens;
        Log("FATE_WEAPON_OPEN|serial=%u|try=%u|practice=%u", run.serial, run.opens, unsigned(practice));
        if (run.serial) { run.phase = Phase::Opening; run.at = now; }
        else if (++run.tries >= 5) { run.tries = 0; run.phase = Phase::Grace; run.shown = true; }
        else run.nextTry = now + RetryMs;
        break;
    case Phase::Opening: case Phase::Open: case Phase::Closed:
        Menu(data, now);
        if (run.phase == Phase::Closed || run.phase == Phase::Grace) run.again |= touched;   // a grace touched while a late forging is still waited for
        else run.again = false;
        break;
    case Phase::Grace: if (touched || run.again) { run.again = false; run.phase = Phase::Wanted; run.quietAt = 0; run.tries = 0; Log("FATE_WEAPON_GRACE|open_again=1"); } break;
    case Phase::Tracking: if (Linked()) Track(data, player, now, before); break;
    case Phase::Finished:   // rerolls still open: the volcano or a drop may have changed the weapon meanwhile
        if (run.rerolls && Linked() && now - run.polledAt >= FindMs) {
            run.polledAt = now; fate_forge::View v = run.weapon;
            if (ops.inspect(&v, run.lost ? 1u : 0u) != fate_forge::Ok) run.lost = true;
            else { v.serial = run.weapon.serial; const bool changed = v.weapon != run.weapon.weapon || memcmp(v.affix, run.weapon.affix, sizeof v.affix) != 0; run.weapon = v; run.lost = false; if (changed) Save(data, now); }
        }
        break;
    }
    offer::Tick(data, now, touched);
    Show();
}
inline void Tick(UP data, UP player, std::uint64_t now) noexcept {
    const bool hub = quest::atHub.load(), practice = hub && training_ground::PracticeCard(player, Card);
    Step(data, player, now, hub, practice, practice || (!hub && HasAbility(player, Card)));
}
}   // namespace fate_weapon
