// 暂停缩圈（F7「对局」页，）：房主那台怎么替无缝联机按 F4。纯逻辑，单元测试直接用。
//
// 无缝联机（nrsc.dll）自带「房主按 F4 停住夜晚推进」，每帧用 GetAsyncKeyState(VK_F4) 查一次，按一下切换一次，
// 不告诉别人现在停没停。2.6.9 F4 被我们滤掉了（玩家按 F4 不再切换），所以现在只有这里按的才算，
// 本机记的「无缝联机现在停着没有」（applied）就能一直准。
// 回圆桌不清（实测：一局里停着回圆桌，下一局不缩圈，无缝那边的暂停跨局留着）：applied 留着，
// 下一局一进场地 want（全队暂停已清）和 applied 不同，照常按一次 F4 放开。
//
// 按一下（tap）：工作线程把它设成 Armed；nrsc 下一次查 F4 时包装函数回「按下」并改成 Down，
// 再下一次回「松开」并改成 Delivered；工作线程看到 Delivered 才算切换了一次，改回 Idle。
// nrsc 没在查（加载中等）就一直等着；等的时候想要的状态又变回去了，就撤掉（Armed 还没被读到才撤得掉）。
#pragma once
#include <atomic>
#include <cstdint>

namespace dm::shrink {
using U64 = std::uint64_t;
enum Tap : int { Idle = 0, Armed = 1, Down = 2, Delivered = 3 };
inline constexpr U64 SlowTapMs = 5000;   // 按下去这么久 nrsc 还没读到，记一条日志（只记一次）
inline constexpr short PressedAnswer = -32767;   // 0x8001：正按着，且上次查过之后按下过

class Driver {
    bool applied_ = false;   // 无缝联机现在停着没有（按本机按过几次算）
    bool waiting_ = false;   // 有一次按键在等 nrsc 读
    bool slowLogged_ = false;
    bool carried_ = false;   // 这次回圆桌已经报过「停着带到下一局」
    U64 armedAt_ = 0;
public:
    struct Step {
        bool toggled = false;    // 这一拍确认切换了一次（applied 已经变了）
        bool armed = false;      // 这一拍按下去了
        bool cancelled = false;  // 这一拍撤掉了还没被读到的那次
        bool slow = false;       // 按下去 5 秒还没被读到（只报一次）
        bool carried = false;    // 停着回到圆桌（无缝那边也还停着），下一局进场地放开（每次回圆桌报一次）
    };
    bool Applied() const { return applied_; }
    bool Waiting() const { return waiting_; }
    // 每拍调一次。want：全队想不想停缩圈；mine：本机是不是该按的人（房主或单人）；
    // inMission：在出征里（回圆桌算离开；读不到地图、加载中不算离开，也不按）；ready：钩子装好了。
    Step Tick(std::atomic<int>& tap, bool want, bool mine, bool inMission, bool atRoundtable, bool ready, U64 now) {
        Step out;
        int t = tap.load(std::memory_order_acquire);
        if (t == Delivered) {
            tap.store(Idle, std::memory_order_release);
            applied_ = !applied_; waiting_ = false; out.toggled = true; t = Idle;
        }
        if (atRoundtable) {
            // 一局结束：没读到的撤掉；applied 不清，无缝那边也不清
            if (t == Armed && tap.compare_exchange_strong(t, Idle, std::memory_order_acq_rel)) { waiting_ = false; out.cancelled = true; }
            if (applied_ && !carried_) { carried_ = true; out.carried = true; }
            return out;
        }
        carried_ = false;
        if (waiting_) {
            if (want == applied_ && t == Armed && tap.compare_exchange_strong(t, Idle, std::memory_order_acq_rel)) {
                waiting_ = false; out.cancelled = true;
            } else if (!slowLogged_ && now >= armedAt_ && now - armedAt_ >= SlowTapMs) {
                slowLogged_ = true; out.slow = true;
            }
            return out;
        }
        if (ready && mine && inMission && want != applied_ && t == Idle) {
            tap.store(Armed, std::memory_order_release);
            waiting_ = true; slowLogged_ = false; armedAt_ = now; out.armed = true;
        }
        return out;
    }
};

// nrsc 查键时的回答（包装函数里用）：F4 按 tap 的状态回，其余键不归这里管
inline short F4Answer(std::atomic<int>& tap) {
    int t = tap.load(std::memory_order_acquire);
    if (t == Armed && tap.compare_exchange_strong(t, Down, std::memory_order_acq_rel)) return PressedAnswer;
    if (t == Down) tap.compare_exchange_strong(t, Delivered, std::memory_order_acq_rel);
    return 0;
}
}
