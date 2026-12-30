// 大量消耗绝招量表时，技艺恢复 1 次。
//绝招量表一次减少 50% 以上时，本机技艺 +1 次（多次充能的技艺不回满，只恢复一次充能）。放出绝招算，「回归基本功」
// 量表满了被清空也算。
// RelicSystem.h 在 RelicLevels.inc 之后 include 本文件；Tick() 出击生效后、圆桌 Hub() 里都每帧调 skillcharge::Frame(chr)
// （圆桌训练场也能试），换角色那行清 skillcharge::was。

// 判定：Core 自己看技艺模块里的绝招量表（S+0x14 当前、S+0x18 上限，f32）。记最高值 hi（量表涨或持平就刷新；8 秒没刷新就从
// 当前值重新记），当前值比 hi 低了上限的 50% 以上 = 一次大量消耗，给 1 次，hi 从当前值重新记（同一次消耗只给一次）。
// 量表平时只涨不掉：放绝招（晚扣量表的绝招也在 8 秒内）和回归基本功清空（c0000.hks ROGUE_GOLD_BACK_TO_BASICS_DRAIN，
// 量表 ≥99 时挂）才会一下掉一大截。血量 ≤0 的帧不记（倒地时量表的变化不当消耗）。用两次就回两次，满了不回、不存。
// HKS 哨兵 89798160（RelicUltFired 放出绝招时挂 1 秒）只记日志 RELIC_SKILL_HKS。若两路都发放并在 3 秒内去重，
// 晚扣量表的绝招两路可能隔开 3 秒以上，会给两次；回归基本功不放绝招，那一路本来就没有。
// 日志：RELIC_SKILL_MARK（标记挂上／掉了）、RELIC_SKILL_CHARGE（量表从多少掉到多少、给没给、加之前的次数／上限）、
// RELIC_SKILL_CHARGE_AFTER（1 秒后再读，看有没有被改回去）。
//游戏本体（nightreign.exe 9545e873）：
//   CSChrSkillModule S = [[chr+0x1B8]+0x148]，S+0x08 = 所属 chr；+0x20 当前次数（s8），+0x21 上限（s8），+0x24 已累计冷却（f32）。
//   TAE 1020 走 0x14048bd40：次数 = 上限、累计冷却清零。自然回充（0x14048c054）是次数 +1，只有加满时才清累计冷却，
//   没满时下一格的进度保留——这里照自然回充的写法。只在本机算（0x14048be60 开头判本机）；队友那边的图标同步没查到。
namespace skillcharge {
inline constexpr U32 kMark = 89798152u;            // the line's marker (Core puts it on)
inline constexpr float kDrop = 0.50f;              //「大量」: the gauge falls by half of its max or more
inline constexpr std::uint64_t kHold = 8000;       // a peak stays the reference for 8 s
inline bool was = false;                           // HKS sentinel seen last frame (log only; RelicSystem.h clears it on player change)
struct Watch { UP chr{}; bool mark{}, logged{}, hiOk{}; float hi{}; std::uint64_t hiAt{}, checkAt{}; int want{-1}; };
inline Watch w{};
inline UP Module(UP chr) noexcept {   // chr's CSChrSkillModule, 0 if missing or not chr's own
    __try {
        const UP mods = *reinterpret_cast<UP*>(chr + 0x1B8); if (!mods) return 0;
        const UP s = *reinterpret_cast<UP*>(mods + 0x148); if (!s) return 0;
        return *reinterpret_cast<UP*>(s + 0x08) == chr ? s : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline bool ReadState(UP s, int& charges, int& cap, float& gauge, float& gmax) noexcept {
    __try {
        charges = *reinterpret_cast<std::int8_t*>(s + 0x20); cap = *reinterpret_cast<std::int8_t*>(s + 0x21);
        gauge = *reinterpret_cast<float*>(s + 0x14); gmax = *reinterpret_cast<float*>(s + 0x18);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool GiveOne(UP s, int& charges, int& cap) noexcept {
    __try {
        auto& cur = *reinterpret_cast<std::int8_t*>(s + 0x20);
        charges = cur; cap = *reinterpret_cast<std::int8_t*>(s + 0x21);
        if (charges < 0 || cap <= 0 || charges >= cap) return false;   // 满了就不加
        cur = static_cast<std::int8_t>(charges + 1);
        if (charges + 1 == cap) *reinterpret_cast<float*>(s + 0x24) = 0.f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Give(UP chr, float from, float to, float gmax, std::uint64_t now) noexcept {
    const UP s = Module(chr);
    int charges = -1, cap = -1; const bool ok = s && GiveOne(s, charges, cap);
    Log("RELIC_SKILL_CHARGE|src=gauge|from=%d|to=%d|ok=%d|module=%d|charges=%d|cap=%d",
        int(from * 100.f / gmax + 0.5f), int(to * 100.f / gmax + 0.5f), ok ? 1 : 0, s ? 1 : 0, charges, cap);
    if (ok) { w.checkAt = now + 1000; w.want = charges + 1; }
}
// fall of the gauge (70 %) does it. HKS takes 9702806 off while the shell reads 0 HP during the hand-over, so having seen it within 2 s counts.
inline constexpr U32 kRemind = 9702806u, kBeast[] = {707100u, 707110u, 707115u, 707125u};
inline constexpr std::uint64_t kSeen = 2000;
struct Remind {
    float hi{}; std::uint64_t hiAt{}, seenAt{}; bool hiOk{};
    bool Step(bool on, bool live, float g, float gmax, std::uint64_t now) noexcept {   // true: the gauge has just been spent
        if (on) seenAt = now;
        if (!seenAt || now - seenAt > kSeen || !live || !(gmax > 0.f)) { hiOk = false; return false; }
        if (hiOk && hi - g >= gmax * kDrop && now - hiAt <= kHold) { hi = g; hiAt = now; return true; }
        if (!hiOk || g >= hi || now - hiAt > kHold) { hi = g; hiAt = now; hiOk = true; }
        return false;
    }
};
inline Remind remind{};
inline bool Refill(UP s, int& charges, int& cap) noexcept {   // as TAE 1020 (0x14048bd40): all uses back, the cooldown cleared
    __try {
        charges = *reinterpret_cast<std::int8_t*>(s + 0x20); cap = *reinterpret_cast<std::int8_t*>(s + 0x21);
        if (charges < 0 || cap <= 0 || charges >= cap) return false;
        *reinterpret_cast<std::int8_t*>(s + 0x20) = static_cast<std::int8_t>(cap); *reinterpret_cast<float*>(s + 0x24) = 0.f;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void RemindFrame(UP chr, bool on, bool beast, std::uint64_t now) noexcept {
    int charges = -1, cap = -1; float g = 0.f, gmax = 0.f;
    const UP s = on || remind.seenAt ? Module(chr) : 0;
    const bool live = s && ReadState(s, charges, cap, g, gmax) && (beast || Hp(chr) > 0);
    if (!remind.Step(on, live, g, gmax, now)) return;
    const bool ok = Refill(s, charges, cap);
    Log("REMIND_SKILL_RESET|ok=%d|charges=%d|cap=%d|beast=%d", ok ? 1 : 0, charges, cap, beast ? 1 : 0);
}
#include "BackToBasicsGauge.inc"   //  回归基本功: gains past a full gauge
inline void Frame(UP chr) noexcept {   // 每帧（出击中世界已生效后、圆桌里，都和 TrigFrame 同一处）
    const std::uint64_t now = GetTickCount64();
    if (chr != w.chr) { w = Watch{}; w.chr = chr; remind = Remind{}; }
    b2b::Frame(chr, now);
    U32 ids[7] = {kMark, relic_cat::kSkillChargeSentinel, kRemind, kBeast[0], kBeast[1], kBeast[2], kBeast[3]}; U8 on[7]{};
    if (!Present(chr, ids, 7, on, nullptr)) return;
    RemindFrame(chr, on[2] != 0, on[3] || on[4] || on[5] || on[6], now);
    if ((on[0] != 0) != w.mark || !w.logged) {
        w.mark = on[0] != 0; w.logged = true; w.hiOk = false;
        Log("RELIC_SKILL_MARK|on=%d|module=%d", w.mark ? 1 : 0, Module(chr) ? 1 : 0);
    }
    const bool sentinel = on[1] != 0;
    if (sentinel && !was) Log("RELIC_SKILL_HKS|ult=1");
    was = sentinel;
    if (w.mark) {
        int charges = -1, cap = -1; float g = 0.f, gmax = 0.f;
        const UP s = Module(chr);
        if (!s || !ReadState(s, charges, cap, g, gmax) || !(gmax > 0.f) || Hp(chr) <= 0) w.hiOk = false;
        else if (w.hiOk && g < w.hi && w.hi - g >= gmax * kDrop && now - w.hiAt <= kHold) {
            Give(chr, w.hi, g, gmax, now); w.hi = g; w.hiAt = now;
        } else if (!w.hiOk || g >= w.hi || now - w.hiAt > kHold) { w.hi = g; w.hiAt = now; w.hiOk = true; }
    }
    if (w.checkAt && now >= w.checkAt) {
        w.checkAt = 0;
        int charges = -1, cap = -1; float gauge = 0.f, gmax = 0.f;
        const UP s = Module(chr);
        if (!s || !ReadState(s, charges, cap, gauge, gmax)) charges = cap = -1;
        Log("RELIC_SKILL_CHARGE_AFTER|charges=%d|cap=%d|want=%d", charges, cap, w.want);
    }
}
}  // namespace skillcharge
