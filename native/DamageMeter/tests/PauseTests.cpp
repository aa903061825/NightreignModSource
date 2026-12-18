// 全队暂停的同步逻辑（DmPause.h）：包的编解码、谁的改动算数、什么时候发
#include <windows.h>
#include "DmPause.h"
#include "DmNrscKey.h"
#include <cstdio>
#include <cstring>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::pause;
static_assert(Bytes != 48 && Bytes < 288, "回声 48 字节，结算信息 288 起");
constexpr U64 A = 76561198000000001ULL, B = 76561198000000002ULL, C = 76561198000000003ULL, T0 = 1000000;

static void Wire() {
    InvasionClock timer;
    CHECK(timer.Sample(T0,false,false)==0);
    CHECK(timer.Sample(T0+55,false,true)==1);
    CHECK(timer.Sample(T0+600055,true,true)==1200001);
    CHECK(timer.Sample(T0+600155,true,false)==1200201);
    CHECK(timer.Sample(T0+600255,false,false)==1200400);
    CHECK(timer.Sample(T0+666666,false,false)==1200400);
    Packet p; p.paused = true; p.reason = AuthorLeft; p.heldMs = 4321; p.sender = A; p.nonce = 77; p.epoch = 9; p.author = B;
    std::uint8_t b[Bytes]; Encode(p,b);
    Packet q; CHECK(Decode(b,Bytes,q));
    CHECK(q.paused && q.reason == AuthorLeft && q.heldMs == 4321 && q.sender == A && q.nonce == 77 && q.epoch == 9 && q.author == B);
    CHECK(!Decode(b,Bytes - 1,q) && !Decode(nullptr,Bytes,q));
    std::uint8_t bad[Bytes];
    std::memcpy(bad,b,Bytes); bad[0] ^= 1; CHECK(!Decode(bad,Bytes,q));          // magic
    std::memcpy(bad,b,Bytes); bad[4] = 2; CHECK(!Decode(bad,Bytes,q));           // version
    std::memcpy(bad,b,Bytes); bad[8] = 2; CHECK(!Decode(bad,Bytes,q));           // paused 0/1 only
    std::memcpy(bad,b,Bytes); bad[9] = 7; CHECK(!Decode(bad,Bytes,q));           // reason
    std::memcpy(bad,b,Bytes); bad[10] = 1; CHECK(!Decode(bad,Bytes,q));          // reserved
    std::memcpy(bad,b,Bytes); bad[63] = 1; CHECK(!Decode(bad,Bytes,q));          // tail reserved
    Packet zero = p; zero.epoch = 0; Encode(zero,b); CHECK(!Decode(b,Bytes,q));
    zero = p; zero.author = 0; Encode(zero,b); CHECK(!Decode(b,Bytes,q));
}
static void Order() {
    Sync a, b;
    CHECK(!a.Current().paused && a.Current().epoch == 0);
    CHECK(!a.Due(T0));                                       // 从没改过不用发
    CHECK(a.Set(true,A,T0) && a.Current().epoch == 1 && a.Current().author == A);
    CHECK(!a.Set(true,A,T0));                                // 已经停着
    CHECK(a.Due(T0));
    Packet p = a.Make(A,11,T0 + 1500);
    CHECK(p.paused && p.epoch == 1 && p.author == A && p.heldMs == 1500);
    CHECK(b.Receive(p,T0 + 1600) && b.Current().paused && b.Current().since == T0 + 100);
    CHECK(!b.Receive(p,T0 + 1700));                          // 重复的不算
    // 两个人同时按继续：epoch 一样，作者 ID 大的算数，两边落在同一个结果上
    CHECK(a.Set(false,A,T0 + 2000) && b.Set(false,B,T0 + 2000));
    const Packet fromA = a.Make(A,11,T0 + 2000), fromB = b.Make(B,12,T0 + 2000);
    CHECK(!a.Receive(fromB,T0 + 2050));                      // 采纳了（作者变 B），暂停状态没变
    CHECK(a.Current().author == B && a.Current().epoch == 2 && !a.Current().paused);
    CHECK(!b.Receive(fromA,T0 + 2050) && b.Current().author == B);
    // 一个按暂停、一个按继续同时发生：作者 ID 大的那个结果
    Sync c, d;
    CHECK(c.Set(true,A,T0) && d.Receive(c.Make(A,1,T0),T0));
    CHECK(c.Set(false,A,T0 + 10));                          // A 继续（epoch 2）
    CHECK(d.Set(false,C,T0 + 10));                          // C 也继续（epoch 2）
    CHECK(!c.Receive(d.Make(C,3,T0 + 10),T0 + 20) && c.Current().author == C);
    CHECK(c.Set(true,A,T0 + 30) && c.Current().epoch == 3); // 之后再按：epoch 接着涨
    CHECK(d.Receive(c.Make(A,1,T0 + 30),T0 + 40) && d.Current().paused && d.Current().author == A);
    // 旧版 epoch 的包永远不覆盖新的
    Packet old = fromA; old.paused = true;
    CHECK(!d.Receive(old,T0 + 50) && d.Current().epoch == 3);
}
static void Cadence() {
    Sync s;
    CHECK(s.Set(true,A,T0));
    int sent = 0;
    for (U64 t = T0; t < T0 + 3000; t += 20) sent += s.Due(t) ? 1 : 0;
    CHECK(sent == 6);                                        // 改完 3 秒内每 500ms
    sent = 0;
    for (U64 t = T0 + 3000; t < T0 + 8000; t += 20) sent += s.Due(t) ? 1 : 0;
    CHECK(sent == 10);                                       // 停着时每 500ms
    CHECK(s.Set(false,A,T0 + 8000));
    sent = 0;
    for (U64 t = T0 + 8000; t < T0 + 11000; t += 20) sent += s.Due(t) ? 1 : 0;
    CHECK(sent == 6);
    sent = 0;
    for (U64 t = T0 + 11000; t < T0 + 21000; t += 20) sent += s.Due(t) ? 1 : 0;
    CHECK(sent == 5);                                        // 平时每 2 秒
}
static void LeaveAndReturn() {
    Sync s, peer;
    CHECK(peer.Set(true,B,T0) && s.Receive(peer.Make(B,5,T0),T0));
    CHECK(s.Leave(T0 + 100) && !s.Current().paused && s.Current().epoch == 1);
    CHECK(!s.Leave(T0 + 200));
    CHECK(!s.Receive(peer.Make(B,5,T0 + 500),T0 + 500) && !s.Current().paused);   // 同一次暂停的重发不再停
    CHECK(peer.Set(false,B,T0 + 600) && peer.Set(true,B,T0 + 700));
    CHECK(s.Receive(peer.Make(B,5,T0 + 700),T0 + 700) && s.Current().paused);       // 新的一次暂停照停
    Sync solo;
    CHECK(solo.Set(true,0,T0) && solo.Current().author == 1);                        // 读不到本机 ID 也能停
    Packet huge = solo.Make(0,1,T0 + 0x1FFFFFFFFull);
    CHECK(huge.heldMs == 0xFFFFFFFFu);
}
// 暂停缩圈：DMR1 包和 DMQ1 互不串；房主替无缝联机按 F4 的状态机（DmShrink.h）；导入槽换成包装后 F4 按一下、其它键照常（DmNrscKey.h）
static void ShrinkWire() {
    Packet p; p.paused = true; p.sender = A; p.nonce = 5; p.epoch = 3; p.author = B;
    std::uint8_t w[Bytes], s[Bytes]; Encode(p,w); Encode(p,s,Shrink);
    CHECK(KindOf(w,Bytes) == World && KindOf(s,Bytes) == Shrink && KindOf(w,Bytes - 1) == -1);
    Packet q;
    CHECK(Decode(s,Bytes,q,Shrink) && q.paused && q.epoch == 3 && q.author == B);
    CHECK(!Decode(s,Bytes,q) && !Decode(w,Bytes,q,Shrink));     // 旧版只认 DMQ1：DMR1 当坏包扔掉
    std::uint8_t bad[Bytes]; std::memcpy(bad,s,Bytes); bad[0] ^= 1; CHECK(KindOf(bad,Bytes) == -1);
}
static void ShrinkDriver() {
    using namespace dm::shrink;
    std::atomic<int> tap{Idle};
    Driver d;
    // 不是房主、不在出征、钩子没装：都不按
    CHECK(!d.Tick(tap,true,false,true,false,true,T0).armed && tap == Idle);
    CHECK(!d.Tick(tap,true,true,false,false,true,T0).armed && tap == Idle);
    CHECK(!d.Tick(tap,true,true,true,false,false,T0).armed && tap == Idle);
    // 房主、出征中：按一下；nrsc 读到按下、再读到松开，下一拍才算切换
    CHECK(d.Tick(tap,true,true,true,false,true,T0).armed && tap == Armed && d.Waiting());
    CHECK(!d.Tick(tap,true,true,true,false,true,T0 + 10).armed);       // 等着时不再按
    CHECK(F4Answer(tap) == PressedAnswer && tap == Down);
    CHECK(F4Answer(tap) == 0 && tap == Delivered);
    CHECK(F4Answer(tap) == 0 && tap == Delivered);                      // 读多少次都只算一次
    auto st = d.Tick(tap,true,true,true,false,true,T0 + 20);
    CHECK(st.toggled && !st.armed && d.Applied() && tap == Idle && !d.Waiting());
    CHECK(!d.Tick(tap,true,true,true,false,true,T0 + 30).armed);       // 已经停着
    // 继续：再按一下
    CHECK(d.Tick(tap,false,true,true,false,true,T0 + 40).armed);
    F4Answer(tap); F4Answer(tap);
    CHECK(d.Tick(tap,false,true,true,false,true,T0 + 50).toggled && !d.Applied());
    // 按下去还没被读到就又不想停了：撤掉，不切换
    CHECK(d.Tick(tap,true,true,true,false,true,T0 + 60).armed);
    st = d.Tick(tap,false,true,true,false,true,T0 + 70);
    CHECK(st.cancelled && tap == Idle && !d.Applied() && !d.Waiting());
    CHECK(F4Answer(tap) == 0);
    // 已经读到「按下」就撤不掉：等它送到，下一拍再按回来
    CHECK(d.Tick(tap,true,true,true,false,true,T0 + 80).armed);
    CHECK(F4Answer(tap) == PressedAnswer);
    st = d.Tick(tap,false,true,true,false,true,T0 + 90);
    CHECK(!st.cancelled && d.Waiting());
    F4Answer(tap);
    st = d.Tick(tap,false,true,true,false,true,T0 + 100);
    CHECK(st.toggled && d.Applied() && st.armed && tap == Armed);      // 送到（停了），马上按回来
    F4Answer(tap); F4Answer(tap);
    CHECK(d.Tick(tap,false,true,true,false,true,T0 + 110).toggled && !d.Applied());
    // nrsc 一直不读：5 秒报一次慢
    Driver slow; std::atomic<int> t2{Idle};
    CHECK(slow.Tick(t2,true,true,true,false,true,T0).armed);
    CHECK(!slow.Tick(t2,true,true,true,false,true,T0 + SlowTapMs - 1).slow);
    CHECK(slow.Tick(t2,true,true,true,false,true,T0 + SlowTapMs).slow);
    CHECK(!slow.Tick(t2,true,true,true,false,true,T0 + SlowTapMs + 10).slow);
    // 回圆桌：没读到的撤掉；停着的留着（无缝那边跨局还停着），下一局进场地再按一次放开
    st = slow.Tick(t2,true,true,false,true,true,T0 + SlowTapMs + 20);
    CHECK(st.cancelled && t2 == Idle && !slow.Applied());
    Driver r; std::atomic<int> t3{Idle};
    r.Tick(t3,true,true,true,false,true,T0); F4Answer(t3); F4Answer(t3);
    CHECK(r.Tick(t3,true,true,true,false,true,T0 + 1).toggled && r.Applied());
    st = r.Tick(t3,false,true,false,true,true,T0 + 2);
    CHECK(st.carried && r.Applied() && !st.armed && t3 == Idle);
    CHECK(!r.Tick(t3,false,true,false,true,true,T0 + 3).carried);   // 圆桌上只报一次
    st = r.Tick(t3,false,false,true,false,true,T0 + 4);              // 下一局不是房主：不按，照样留着
    CHECK(!st.armed && r.Applied());
    CHECK(r.Tick(t3,false,true,true,false,true,T0 + 5).armed);       // 是房主：进场地按一次
    F4Answer(t3); F4Answer(t3);
    CHECK(r.Tick(t3,false,true,true,false,true,T0 + 6).toggled && !r.Applied());
    CHECK(!r.Tick(t3,false,true,false,true,true,T0 + 7).carried);   // 放开后回圆桌：没什么可带
    // 没停着回圆桌、下一局：什么都不按
    Driver n; std::atomic<int> t5{Idle};
    CHECK(!n.Tick(t5,false,true,false,true,true,T0).carried && !n.Tick(t5,false,true,true,false,true,T0 + 1).armed);
    // 加载中（不在出征也不在圆桌）：不按，也不清
    Driver l; std::atomic<int> t4{Idle};
    l.Tick(t4,true,true,true,false,true,T0); F4Answer(t4); F4Answer(t4); l.Tick(t4,true,true,true,false,true,T0 + 1);
    st = l.Tick(t4,false,true,false,false,true,T0 + 2);
    CHECK(!st.armed && !st.carried && l.Applied());
    CHECK(l.Tick(t4,false,true,true,false,true,T0 + 3).armed);         // 回到出征再按回来
}
static void ShrinkHook() {
    using namespace dm;
    // 测试程序自己也导入 USER32!GetAsyncKeyState：换掉它的槽，经导入表调用就到包装里
    volatile SHORT warm = GetAsyncKeyState(VK_F13); (void)warm;
    void** at = nrsckey::FindCell(GetModuleHandleW(nullptr));
    CHECK(at != nullptr);
    if (!at) return;
    void* const real = *at;
    CHECK(nrsckey::TryInstall() == nrsckey::Install::NoModule);         // 测试进程里没有 nrsc.dll
    CHECK(nrsckey::TryInstallIn(GetModuleHandleW(nullptr)) == nrsckey::Install::Done);
    CHECK(*at == reinterpret_cast<void*>(&nrsckey::KeyState) && nrsckey::previous.load() == real);
    CHECK(GetAsyncKeyState(VK_F4) == 0);                                // 平时 F4 一律「没按」
    nrsckey::tap = shrink::Armed;
    CHECK(GetAsyncKeyState(VK_F4) == shrink::PressedAnswer && GetAsyncKeyState(VK_F4) == 0 && nrsckey::tap == shrink::Delivered);
    CHECK(nrsckey::f4Polls.load() == 3);
    (void)GetAsyncKeyState(VK_F13);                                     // 别的键走原来的函数
    CHECK(nrsckey::f4Polls.load() == 3);
    nrsckey::Uninstall();                                               // 没有 nrsc.dll：不动
    CHECK(*at == reinterpret_cast<void*>(&nrsckey::KeyState));
    nrsckey::Swap(at,real,nullptr);
    CHECK(*at == real);
    nrsckey::tap = shrink::Idle;
}
static void External() {   // 别的 DLL 要的暂停（深渊「本局诅咒」）
    CHECK(ExternalToggle(1,false,false,true));                           // 没人停：停下
    CHECK(!ExternalToggle(1,false,false,false));                         // 停不了（没有 GF 暂停、在圆桌）
    CHECK(!ExternalToggle(1,true,false,true) && !ExternalToggle(1,true,true,true));   // 已经停着：不动（不会变成继续）
    CHECK(ExternalToggle(0,true,true,true) && ExternalToggle(0,true,true,false));     // 放开本机按的（在哪都能放）
    CHECK(!ExternalToggle(0,true,false,true));                           // 别人按的不动
    CHECK(!ExternalToggle(0,false,true,true) && !ExternalToggle(-1,true,true,true) && !ExternalToggle(2,false,false,true));
    CHECK(PublicState(false,true,true) == -1 && PublicState(true,false,false) == 0);
    CHECK(PublicState(true,true,true) == 1 && PublicState(true,true,false) == 2);
    // 和 F7 一起：本机经别的 DLL 停下，队友按继续后再停，放开不会动队友那次
    Sync s, peer;
    CHECK(ExternalToggle(1,s.Current().paused,true,true) && s.Set(true,A,T0));
    CHECK(peer.Receive(s.Make(A,1,T0),T0) && peer.Set(false,B,T0 + 10) && peer.Set(true,B,T0 + 20));
    (void)s.Receive(peer.Make(B,2,T0 + 20),T0 + 20);                    // 还是「停着」，只是换成队友按的
    CHECK(s.Current().paused && s.Current().author == B);
    const bool mine = s.Current().author == A;
    CHECK(!mine && !ExternalToggle(0,s.Current().paused,mine,true));
}
int main() {
    Wire(); Order(); Cadence(); LeaveAndReturn(); ShrinkWire(); ShrinkDriver(); ShrinkHook(); External();
    std::printf("RESULT %s pass=%d fail=%d\n",failed ? "FAIL" : "PASS",passed,failed);
    return failed ? 1 : 0;
}
