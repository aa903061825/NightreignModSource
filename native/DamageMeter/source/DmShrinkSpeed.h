// 缩圈速度 ×1/60 … ×60。纯逻辑，单元测试直接用。

// 圈和夜晚都跟着场地时钟走。时钟在单例 [base+0x3C13158] 里，0x698430 每帧推进：毫秒 += 帧时长 × [+0x118] × 1000，
// 过了 0 点它自己钳在 23:59:59。+0x11C 是开图时从参数读来的基准速度，+0x118 是现在的速度（开图时和基准一样）。
// 联机时房主每 15 秒发一次时间：队员差得不多就把差值摊进自己的 +0x118，差 120 秒以上直接对时并把 +0x118 改回 +0x11C。
// 所以每台都按同一个倍率改 +0x11C，倍率变的时候 +0x118 也改一次，之后的微调留给游戏。
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace dm::speed {
using U64 = std::uint64_t;
// 档位：正数 = 几倍，负数 = 几分之一，0 = 原速（联机包里也是这个数）
inline constexpr int kSteps[] = {-60, -30, -10, -5, -3, -2, 0, 2, 3, 5, 10, 30, 60};
inline constexpr int kStepCount = int(sizeof kSteps / sizeof kSteps[0]);
inline constexpr int kNone = -1000;   // 没有要改的
inline constexpr bool Valid(int v) { for (const int s : kSteps) if (s == v) return true; return false; }
inline constexpr int Index(int v) { for (int i = 0; i < kStepCount; ++i) if (kSteps[i] == v) return i; return kStepCount / 2; }
inline constexpr float Factor(int v) { return v > 0 ? float(v) : v < 0 ? 1.0f / float(-v) : 1.0f; }
// 往上／往下走一档；到头就停，不绕回去（×60 再按一下不该变成 ×1/60）
inline constexpr int Step(int v, int delta) {
    for (int i = 0; i < kStepCount; ++i) if (kSteps[i] == v) {
        const int n = i + (delta > 0 ? 1 : -1);
        return kSteps[n < 0 ? 0 : n >= kStepCount ? kStepCount - 1 : n];
    }
    return 0;
}

inline constexpr U64 kClockRva = 0x3C13158, kRate = 0x118, kBaseRate = 0x11C;
// 这几处字节对得上才动：取单例、推进时乘 +0x118、队员对时后拿 +0x11C 当速度
inline constexpr U64 kLoadRva = 0x603077, kAdvanceRva = 0x69852B, kResyncRva = 0x698B49;
inline constexpr unsigned char kLoadBytes[]{0x48,0x8B,0x05,0xDA,0x00,0x61,0x03};
inline constexpr unsigned char kAdvanceBytes[]{0xF3,0x0F,0x59,0x8B,0x18,0x01,0x00,0x00};
inline constexpr unsigned char kResyncBytes[]{0x8B,0x85,0x1C,0x01,0x00,0x00};

// Each machine controls its own clock. Hold only +118, never the game's stop bits.
// A zero we did not write is not ours to release. Preserve the base through a
// temporary missing pointer and let native peer drift corrections stand.
class Keeper {
    U64 clock_ = 0;
    float base_ = 0, wrote_ = 0;
    bool owed_ = false, held_ = false;
public:
    enum Result { None, Wrote, Odd };
    float Base() const { return base_; }
    float Target() const { return wrote_; }
    bool Held() const { return held_; }
    bool Pending() const { return owed_; }
    bool Changed() const { return held_ || owed_ || base_ != wrote_; }
    template<class Read, class Write> Result Tick(int value, U64 clock, Read&& read, Write&& write, bool hold = false) {
        if (!clock) return None;
        if (clock != clock_) { *this = Keeper{}; clock_ = clock; }
        float base = 0, rate = 0;
        if (!Valid(value) || !read(clock+kBaseRate,base) || !read(clock+kRate,rate) ||
            !std::isfinite(rate) || !std::isfinite(base)) return Odd;
        if (!base_ || base != wrote_) {
            if (base < 1.0f || base > 1000.0f) return Odd;
            base_ = wrote_ = base;
            // The engine may have reinitialised both fields at this address.
            if (rate == base) owed_ = false;
        }
        const float target = base_ * Factor(value);
        bool changed = false;
        if (base != target) {
            if (!write(clock+kBaseRate,target)) {
                // Failure to change speed must not trap our own pause.
                if (!hold && held_ && rate == 0 && write(clock+kRate,base)) held_ = false;
                return Odd;
            }
            wrote_ = target; owed_ = changed = true;
            if (!read(clock+kBaseRate,base) || base != target) return Odd;
        }
        if (hold) {
            if (rate != 0) {
                if (!write(clock+kRate,0)) return Odd;
                held_ = changed = true;
                if (!read(clock+kRate,rate) || rate != 0) return Odd;
            }
            return changed ? Wrote : None;
        }
        if (held_ || (owed_ && rate != 0)) {
            // Retry a partial write even if the base is already correct.
            if (rate != target) {
                if (!write(clock+kRate,target)) return Odd;
                changed = true;
                if (!read(clock+kRate,rate) || rate != target) return Odd;
            }
            held_ = owed_ = false;
        }
        return changed ? Wrote : None;
    }
};

// 界面上的档位什么时候跟上请求。白天要等时钟真的写成；夜晚首领、夜王战和圆桌里没有时钟可写，直接跟。
// 2.8.2 beta10 只在白天跟：×60 十几秒就天黑，这时按回原速，刻度和提示一直停在 ×60 。
inline bool ShowsRequest(bool active, bool clock, Keeper::Result done, const Keeper& k) {
    return !active || (clock && done != Keeper::Odd && (!k.Pending() || k.Held()));
}

// A write alone is not confirmation. On release require two forward samples,
// so a single 15 s network correction cannot acknowledge a stopped clock.
class ClockProof {
    U64 clock_ = 0;
    unsigned day_ = 0, last_ = 0, advances_ = 0;
    int role_ = -1;
    bool paused_ = false, want_ = false;
    U64 firstAdvance_ = 0;
public:
    bool Paused() const { return paused_; }
    bool Pending() const { return want_ != paused_; }
    void Gap() { clock_ = 0; advances_ = 0; }
    bool Observe(bool want, U64 clock, unsigned day, int role, unsigned ms, float rate, bool ticking, U64 now = 0) {
        if (want_ != want) { want_ = want; Gap(); }
        if (!clock || !day || role < 0 || !ticking || ms < 7*3600000u || ms >= 86399000u ||
            !std::isfinite(rate) || (want ? rate != 0 : rate <= 0)) { Gap(); return false; }
        if (clock_ != clock || day_ != day || role_ != role || ms < last_ || ms-last_ > 600000u) {
            clock_ = clock; day_ = day; role_ = role; last_ = ms; advances_ = 0; return false;
        }
        const bool moved = ms > last_;
        last_ = ms;
        if (!Pending()) return false;
        if (want && moved) return false;
        if (!want) {
            if (!moved) return false;
            if (!advances_ || now - firstAdvance_ > 1000) {
                advances_ = 1; firstAdvance_ = now; return false;
            }
        }
        paused_ = want;
        return true;
    }
};

// F7「对局」页那条刻度：拖动、连按时只改本机显示，松手（按键停 0.4 秒）才发给全队，队友不会跟着经过中间那些档
class Dial {
    int edit_ = kNone, send_ = kNone;
    bool drag_ = false, held_ = false;   // held_：改了还没发
    float at_ = 0;
public:
    static constexpr float kSettle = 0.4f, kWait = 1.5f;   // 按住方向键第一次重复是 0.32 秒，要比它长
    int Value(int actual) const { return edit_ != kNone ? edit_ : actual; }
    bool Dragging() const { return drag_; }
    bool Busy() const { return drag_ || held_ || send_ != kNone; }
    // 改到这一档（还没发）；没变返回 false
    bool Set(int v, int actual, float now) {
        if (!Valid(v) || v == Value(actual)) return false;
        edit_ = v; held_ = true; at_ = now; return true;
    }
    bool Press(int v, int actual, float now) { drag_ = true; return Set(v,actual,now); }
    // 松手、关设置、回车：马上发
    void Finish(float now) { drag_ = false; if (held_) { held_ = false; send_ = edit_; at_ = now; } }
    void Cancel() { drag_ = held_ = false; edit_ = send_ = kNone; }
    // 每帧一次。发出去后先显示本机要的那一档，等全队的值跟上（或者 1.5 秒没跟上）再放开
    void Tick(int actual, float now) {
        if (held_ && !drag_ && now - at_ >= kSettle) Finish(now);
        if (edit_ != kNone && !Busy() && (actual == edit_ || now - at_ > kWait)) edit_ = kNone;
    }
    int Take() { const int v = send_; send_ = kNone; return v; }
};
}
