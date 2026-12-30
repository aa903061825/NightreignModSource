// 全队暂停的同步逻辑（DmPause.h）：包的编解码、谁的改动算数、什么时候发
#include <windows.h>
#include "DmPause.h"
#include "DmLoadout.h"
#include "DmNrscKey.h"
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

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
static void External() {   // 别的 DLL 要的暂停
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
// 缩圈速度：DMX1 包、同步、档位、改时钟速度、联机对时
static void SpeedWire() {
    for (const int v : dm::speed::kSteps) {
        Packet p; p.paused = v != 0; p.value = v; p.sender = A; p.nonce = 7; p.epoch = 4; p.author = B; p.heldMs = 12;
        std::uint8_t b[Bytes]; Encode(p,b,Speed); Packet q;
        CHECK(KindOf(b,Bytes) == Speed && Decode(b,Bytes,q,Speed) && q.value == v && q.paused == (v != 0) && q.epoch == 4 && q.author == B);
        CHECK(!Decode(b,Bytes,q) && !Decode(b,Bytes,q,Shrink));   // 旧版不认 DMX1，当坏包扔掉，不影响两种暂停
        b[8] ^= 1; CHECK(!Decode(b,Bytes,q,Speed)); b[8] ^= 1;     // 「不是原速」和档位对不上
        b[10] = 7; b[11] = 0; b[8] = 1; CHECK(!Decode(b,Bytes,q,Speed));   // 没有的档位
    }
    // 收包时先判天赋树（按包头和长度范围）：三种包都不能被它认走，开着、关着都试
    for (int kind = 0; kind < Kinds; ++kind) for (const bool on : {true, false}) {
        Packet t; t.paused = on; t.value = on && kind == Speed ? 10 : 0; t.sender = A; t.nonce = 7; t.epoch = 4; t.author = B;
        std::uint8_t w[Bytes]; Encode(t,w,kind);
        CHECK(!dm::tree_wire::Is(w,Bytes) && KindOf(w,Bytes) == kind && !IsRule(w,Bytes));
    }
    Packet p; p.paused = true; p.sender = A; p.nonce = 7; p.epoch = 4; p.author = B; p.value = 5;
    std::uint8_t b[Bytes]; Encode(p,b,Shrink); Packet q;
    CHECK(b[10] == 0 && b[11] == 0 && Decode(b,Bytes,q,Shrink) && q.value == 0);   // 两种暂停的包和以前逐字节一样
    b[10] = 1; CHECK(!Decode(b,Bytes,q,Shrink));
}
static void SpeedSync() {
    Sync a, b; Packet p;
    CHECK(a.Set(true,A,1000,Pressed,2) && a.Current().value == 2 && !a.Set(true,A,1001,Pressed,2));
    CHECK(b.Receive(a.Make(A,7,1000),1000) && b.Current().value == 2 && b.Current().paused);
    CHECK(b.Set(true,B,2000,Pressed,-10) && a.Receive(b.Make(B,8,2000),2000) && a.Current().value == -10);   // 不是原速 → 另一档也算变了
    CHECK(!b.Receive(a.Make(A,7,2100),2100));
    CHECK(a.Set(false,A,3000) && a.Current().value == 0 && b.Receive(a.Make(A,7,3000),3000) && !b.Current().paused && b.Current().value == 0);
    CHECK(a.Set(true,A,4000,Pressed,60) && a.Leave(5000) && a.Current().value == 0 && !a.Current().paused);   // 回圆桌本机恢复原速
}
// 几台机器一起跑：每拍 100 毫秒，包晚 100–300 毫秒到、按比例丢；进出队、进出出征、掉线重连
struct Node { Sync s; std::uint64_t id = 0; bool party = true, field = true, table = false; std::uint64_t gone = 0; };
struct Party {
    std::vector<Node> n; std::vector<std::pair<std::uint64_t,std::pair<std::size_t,Packet>>> mail; std::uint64_t t = 100000; unsigned seed = 1; int loss = 0;
    unsigned Rand() { seed = seed * 1103515245u + 12345u; return seed >> 16; }
    explicit Party(std::vector<int> epochs) { for (std::size_t i = 0; i < epochs.size(); ++i) { Node x; x.id = A + i; x.field = false; x.table = true; for (int e = 0; e < epochs[i]; ++e) x.s.Set(e % 2 == 0,x.id,1000 + e,Pressed,e % 2 ? 0 : 5); if (x.s.Current().paused) x.s.Leave(5000); n.push_back(x); } }
    std::size_t Peers(std::size_t i) const { std::size_t c = 0; if (n[i].party) for (std::size_t j = 0; j < n.size(); ++j) c += j != i && n[j].party; return c; }
    bool Has(std::size_t i,std::uint64_t id) const { if (n[i].id == id) return true; if (n[i].party) for (const auto& x : n) if (x.id == id && x.party) return true; return false; }
    void Run(double seconds) {
        for (const std::uint64_t end = t + std::uint64_t(seconds * 1000); t < end; t += 100) {
            for (std::size_t m = 0; m < mail.size();) {
                if (mail[m].first > t) { ++m; continue; }
                const auto to = mail[m].second.first; const Packet p = mail[m].second.second; mail.erase(mail.begin() + std::ptrdiff_t(m));
                if (n[to].party && Has(to,p.sender)) n[to].s.Receive(p,t);
            }
            for (std::size_t i = 0; i < n.size(); ++i) {
                Node& x = n[i]; const auto& c = x.s.Current();
                x.s.Field(x.field,t);
                if (x.table) x.s.Leave(t);
                if (c.paused && c.author != x.id && !Has(i,c.author)) { if (!x.gone) x.gone = t; else if (t - x.gone >= AuthorGoneMs) { x.s.Gone(x.id,t,Peers(i) == 0); x.gone = 0; } } else x.gone = 0;
                if (x.s.Due(t) && x.party) for (std::size_t j = 0; j < n.size(); ++j) if (j != i && n[j].party && int(Rand() % 100) >= loss) mail.push_back({t + 100 + Rand() % 3 * 100,{j,x.s.Make(x.id,7,t)}});
            }
        }
    }
    void Start() { for (auto& x : n) { x.field = true; x.table = false; } }
    void Table(std::size_t i) { n[i].field = false; n[i].table = true; }
    void Drop(std::size_t i) { n[i].party = n[i].field = false; }                    // 掉线：回标题
    void Back(std::size_t i) { n[i].party = n[i].field = true; n[i].table = false; }  // 重连：直接回到这一局
    bool Set(std::size_t i,int v) { return n[i].s.Set(v != 0,n[i].id,t,Pressed,v); }
    bool All(int v) const { for (const auto& x : n) if (x.party && x.field && x.s.Current().value != v) return false; return true; }
};
static void SpeedParty() {
    for (const int loss : {0,30}) for (unsigned seed = 1; seed <= 20; ++seed) {
        const auto make = [&](std::vector<int> e) { Party p(e); p.loss = loss; p.seed = seed * 7919; p.Start(); return p; };
        // 开局：上几局留下的序号不一样，什么时候按都要全队一样
        for (const double at : {0.3,1.0,5.0,9.0,11.0,14.0}) { auto p = make({1,9,30}); p.Run(at); CHECK(p.Set(0,10)); p.Run(loss ? 12 : 3); CHECK(p.All(10)); CHECK(p.Set(2,-5)); p.Run(loss ? 12 : 3); CHECK(p.All(-5)); }
        // 有人加载慢，晚 15 秒进来
        { auto p = make({1,2,40}); p.n[2].field = false; p.Run(4); p.Set(0,3); p.Run(11); p.n[2].field = true; p.Run(8); CHECK(p.All(3)); }
        // 队员掉线重连（经过标题，或者先回了一趟圆桌）：回来还是全队的速度，全队也不被他拉回原速
        for (const bool table : {false,true}) for (const double away : {1.0,5.0,60.0}) {
            auto p = make({4,4,4}); p.Run(20); p.Set(0,10); p.Run(5); p.Drop(2); if (table) p.Table(2); p.Run(away); CHECK(p.All(10)); p.Back(2);
            p.Run(8); CHECK(p.All(10)); p.Run(20); CHECK(p.All(10));
            CHECK(p.Set(2,0)); p.Run(loss ? 12 : 3); CHECK(p.All(0));                 // 回来后照样能调
        }
        // 调的人掉线：3 秒后全队原速，他回来也是原速
        { auto p = make({4,4,4}); p.Run(20); p.Set(2,10); p.Run(5); p.Drop(2); p.Run(8); CHECK(p.All(0)); p.Back(2); p.Run(12); CHECK(p.All(0)); }
        // 中途加入、手里有更大的旧序号
        { auto p = make({3,3,50}); p.Drop(2); p.Table(2); p.Run(20); p.Set(1,-10); p.Run(5); p.Back(2); p.Run(8); CHECK(p.All(-10)); p.Run(20); CHECK(p.All(-10)); }
        // 两人队：队员掉线再回来；调的人掉线再回来（两边总是一样）
        { auto p = make({2,7}); p.Run(20); p.Set(0,5); p.Run(5); p.Drop(1); p.Run(30); CHECK(p.All(5)); p.Back(1); p.Run(8); CHECK(p.All(5)); }
        { auto p = make({2,7}); p.Run(20); p.Set(1,5); p.Run(5); p.Drop(1); p.Run(10); CHECK(p.All(0)); p.Back(1); p.Run(15); CHECK(p.n[0].s.Current().value == p.n[1].s.Current().value); }
        // 同时按：最后一样
        { auto p = make({5,5,5}); p.Run(15); p.Set(0,2); p.Set(1,-2); p.Set(2,60); p.Run(loss ? 12 : 3); CHECK(p.All(p.n[0].s.Current().value) && !p.All(0)); }
        // 一局打完陆续回圆桌，下一局从原速开始
        { auto p = make({1,1,1}); p.Run(15); p.Set(0,30); p.Run(5); p.Table(1); p.Run(6); CHECK(p.n[0].s.Current().value == 30); p.Table(0); p.Run(3); p.Table(2); p.Run(20);
          for (const auto& x : p.n) CHECK(x.s.Current().value == 0);
          p.Start(); p.Run(30); CHECK(p.All(0)); p.Set(1,2); p.Run(loss ? 12 : 3); CHECK(p.All(2)); }
        // 自己玩：随时能调，没有队友也不会被改回去
        { auto p = make({3}); p.Run(1); p.Set(0,60); p.Run(60); CHECK(p.All(60)); }
    }
}
static void SpeedSteps() {
    using namespace dm::speed;
    int v = 0; for (int i = 0; i < 20; ++i) v = Step(v,1);
    CHECK(v == 60 && Step(v,1) == 60);
    for (int i = 0; i < 40; ++i) v = Step(v,-1);
    CHECK(v == -60 && Step(v,-1) == -60 && Step(0,1) == 2 && Step(0,-1) == -2 && Step(-2,1) == 0);
    CHECK(Factor(0) == 1 && Factor(60) == 60 && std::fabs(Factor(-60) * 60 - 1) < 1e-6f && !Valid(7) && !Valid(kNone));
}
// 刻度条：拖动和连按只在松手／停下后发一次
static void SpeedDial() {
    using namespace dm::speed;
    CHECK(Index(-60) == 0 && Index(0) == 6 && Index(60) == 12);
    Dial d; int actual = 0; float t = 10;
    CHECK(!d.Busy() && d.Value(actual) == 0 && d.Take() == kNone);
    // 拖过去：一路换档都不发，松手发最后那一档
    CHECK(d.Press(2,actual,t) && d.Dragging());
    for (const int v : {3,5,10,30,60,30}) { t += 0.6f; CHECK(d.Set(v,actual,t)); d.Tick(actual,t); CHECK(d.Take() == kNone && d.Value(actual) == v); }
    d.Finish(t); CHECK(d.Busy() && d.Take() == 30 && !d.Busy() && d.Take() == kNone);
    d.Tick(actual,t + 0.1f); CHECK(d.Value(actual) == 30);              // 全队的值还没跟上：先显示要的那一档
    actual = 30; d.Tick(actual,t + 0.2f); actual = -2; CHECK(d.Value(actual) == -2);   // 跟上后放开，之后队友改的照常显示
    // 按住方向键：第一次重复隔 0.32 秒，之后 0.075 秒；停 0.4 秒才发
    t = 50; actual = 0; int v = 0, sent = 0; float next = t;
    for (int i = 0; i < 6; ++i) { d.Tick(actual,next); if (d.Take() != kNone) ++sent; v = Step(d.Value(actual),1); CHECK(d.Set(v,actual,next)); next += i ? 0.075f : 0.32f; }
    CHECK(sent == 0 && v == 60);
    CHECK(!d.Set(Step(60,1),actual,next));                              // 到头再按不算改
    d.Tick(actual,next + 0.2f); CHECK(d.Take() == kNone); d.Tick(actual,next + 0.5f); CHECK(d.Take() == 60);
    // 点当前这一档：什么都不发
    actual = 60; d.Tick(actual,next + 0.6f); CHECK(!d.Press(60,actual,90)); d.Finish(90); CHECK(d.Take() == kNone && !d.Busy());
    // 发了又马上改回来：第二次照样发，不会因为全队的值还是旧的就漏掉
    actual = 0; CHECK(d.Press(10,actual,100)); d.Finish(100); CHECK(d.Take() == 10 && d.Set(0,actual,100.1f)); d.Finish(100.1f); CHECK(d.Take() == 0);
    // 没被接受：1.5 秒后回到实际的值；拖到一半不能用了：作废
    d.Tick(actual,102); CHECK(d.Press(5,actual,110)); d.Finish(110); CHECK(d.Take() == 5); d.Tick(actual,111); CHECK(d.Value(actual) == 5); d.Tick(actual,111.6f); CHECK(d.Value(actual) == 0);
    CHECK(d.Press(5,actual,120)); d.Cancel(); CHECK(!d.Dragging() && !d.Busy() && d.Value(actual) == 0 && d.Take() == kNone);
    CHECK(!d.Set(7,actual,130));
}
struct FakeClock { float rate = 72.9f, base = 72.9f; int writes = 0; bool broken = false; };
static dm::speed::Keeper::Result Drive(dm::speed::Keeper& k, FakeClock& c, int value, dm::speed::U64 at = 0x10000) {
    return k.Tick(value,at,[&](dm::speed::U64 a,float& o) { if (c.broken) return false; o = a - at == dm::speed::kRate ? c.rate : c.base; return true; },
        [&](dm::speed::U64 a,float x) { ++c.writes; (a - at == dm::speed::kRate ? c.rate : c.base) = x; return true; });
}
static void SpeedKeeper() {
    using K = dm::speed::Keeper;
    K k; FakeClock c;
    CHECK(Drive(k,c,0) == K::None && c.writes == 0);                               // 原速：一个字节都不写
    CHECK(Drive(k,c,60) == K::Wrote && std::fabs(c.base - 4374) < 0.01f && c.rate == c.base);
    CHECK(Drive(k,c,60) == K::None && c.writes == 2);
    c.rate += 3; CHECK(Drive(k,c,60) == K::None && std::fabs(c.rate - 4377) < 0.01f);   // 游戏给队员的微调不碰
    CHECK(Drive(k,c,-60) == K::Wrote && std::fabs(c.base - 1.215f) < 1e-4f);            // 总是从游戏自己的速度算，不累乘
    CHECK(Drive(k,c,0) == K::Wrote && c.base == 72.9f && c.rate == 72.9f);
    CHECK(Drive(k,c,3) == K::Wrote); c = FakeClock{96,96};                          // 同一地址重新开图，参数也不同
    CHECK(Drive(k,c,3) == K::Wrote && c.base == 288 && k.Base() == 96);
    FakeClock other; CHECK(Drive(k,other,2,0x20000) == K::Wrote && std::fabs(other.base - 145.8f) < 0.01f);
    FakeClock stopped; stopped.rate = 0; K s;
    CHECK(Drive(s,stopped,2) == K::Wrote && stopped.rate == 0);                    // 停着的钟不替别人放开
    FakeClock odd; odd.base = std::nanf(""); K o; CHECK(Drive(o,odd,60) == K::Odd && odd.writes == 0);
    odd.base = 0; CHECK(Drive(o,odd,60) == K::Odd && odd.writes == 0);
    FakeClock bad; bad.broken = true; CHECK(Drive(o,bad,60) == K::Odd && bad.writes == 0);
    // 时钟停着时改速度：走起来以后补写一次，放开的人写回旧速度也不怕；之后队员的微调照旧不碰
    FakeClock held; K h; CHECK(Drive(h,held,10) == K::Wrote); held.rate = 0;
    CHECK(Drive(h,held,2) == K::Wrote && held.rate == 0 && Drive(h,held,2) == K::None && held.rate == 0);
    held.rate = 729; CHECK(Drive(h,held,2) == K::Wrote && std::fabs(held.rate - 145.8f) < 0.01f);
    held.rate += 3; CHECK(Drive(h,held,2) == K::None && std::fabs(held.rate - 148.8f) < 0.01f);
    held.rate = 0; CHECK(Drive(h,held,2) == K::None); held.rate = 145.8f; const int before = held.writes;
    CHECK(Drive(h,held,2) == K::None && held.writes == before);                    // 停着时没改过速度：不写
    CHECK(k.Tick(60,0,[](dm::speed::U64,float&) { return false; },[](dm::speed::U64,float) { return false; }) == K::None);   // 没开图
}
// 照 0x698430 / 0x6987B0 的反汇编：每帧推进、房主每 15 秒发时间、队员摊差值或直接对时。返回队员和房主差得最多几秒（现实时间）
struct Side { FakeClock c; double ms = 7 * 3600 * 1000.0; float send = 0; dm::speed::Keeper k; };
static void Advance(Side& s, float dt) {
    const int add = int(dt * s.c.rate * 1000);
    if (add > 0) s.ms = std::min(s.ms + add, 86399000.0);
}
static double Coop(int value, float hostDt, float guestDt, double seconds) {
    Side host, guest; double worst = 0, hostAt = 0, guestAt = 0; std::vector<std::pair<double,int>> mail;
    while (hostAt < seconds) {
        if (hostAt <= guestAt) {
            hostAt += hostDt; if (hostAt > 20) Drive(host.k,host.c,value);
            Advance(host,hostDt); host.send += hostDt;
            if (host.send >= 15) { host.send -= 15; mail.push_back({hostAt + 0.1,int(host.ms / 1000)}); }
        } else {
            guestAt += guestDt; if (guestAt > 20.3) Drive(guest.k,guest.c,value);   // 晚 0.3 秒才收到换档
            Advance(guest,guestDt);
            if (!mail.empty() && guestAt >= mail[0].first) {
                const int d = mail[0].second - int(guest.ms / 1000); mail.erase(mail.begin());
                if (std::abs(d) >= 120) { guest.ms += d * 1000.0; guest.c.rate = guest.c.base; } else guest.c.rate += float(d) / 15.0f;
            }
        }
        if (hostAt > 40 && host.ms < 86399000.0) worst = std::max(worst,std::fabs(host.ms - guest.ms) / 1000.0 / (72.9 * dm::speed::Factor(value)));
    }
    return worst;
}
static void SpeedCoop() {
    for (const int v : dm::speed::kSteps) {
        const double worst = Coop(v,1 / 60.0f,1 / 45.0f,600);
        std::printf("INFO coop value=%d worst_gap_real_s=%.2f worst_gap_clock_s=%.0f\n",v,worst,worst * 72.9 * dm::speed::Factor(v));
        CHECK(worst * 72.9 * dm::speed::Factor(v) < (v > 0 ? 1.5 * 72.9 * v : 130));   // 快档差不到 1.5 秒现实时间；慢档差不到 130 秒场地时间（原速下 1.8 秒）
    }
}
// 真游戏里要核对的几处字节（只读文件）
static void SpeedGameBytes() {
    wchar_t path[32768]{};
    const DWORD pathLength = GetEnvironmentVariableW(L"NR_EXE", path, 32768);
    if (pathLength == 0) { std::printf("INFO no game exe\n"); return; }
    FILE* f = nullptr;
    CHECK(pathLength < 32768 && _wfopen_s(&f, path, L"rb") == 0 && f);
    if (!f) return;
    IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{}; IMAGE_SECTION_HEADER sec[32]{};
    CHECK(fread(&dos,sizeof dos,1,f) == 1); fseek(f,dos.e_lfanew,SEEK_SET); CHECK(fread(&nt,sizeof nt,1,f) == 1 && nt.FileHeader.NumberOfSections <= 32);
    CHECK(fread(sec,sizeof sec[0],nt.FileHeader.NumberOfSections,f) == nt.FileHeader.NumberOfSections);
    const auto same = [&](std::uint64_t rva,const unsigned char* want,std::size_t n) {
        for (int i = 0; i < nt.FileHeader.NumberOfSections; ++i) if (rva >= sec[i].VirtualAddress && rva + n <= std::uint64_t(sec[i].VirtualAddress) + sec[i].SizeOfRawData) {
            unsigned char got[16]{}; fseek(f,long(sec[i].PointerToRawData + (rva - sec[i].VirtualAddress)),SEEK_SET);
            return fread(got,1,n,f) == n && std::memcmp(got,want,n) == 0;
        }
        return false;
    };
    using namespace dm::speed;
    CHECK(same(kLoadRva,kLoadBytes,sizeof kLoadBytes) && kLoadRva + 7 + 0x36100DA == kClockRva);
    CHECK(same(kAdvanceRva,kAdvanceBytes,sizeof kAdvanceBytes)); CHECK(same(kResyncRva,kResyncBytes,sizeof kResyncBytes));
    fclose(f);
}
// 缩圈的房间规则：包的编解码、和别的包不混、谁的设置算数、联机出征锁定、不允许时房主替大家恢复
static void RoomRules() {
    RulePacket p; p.allow = true; p.sender = A; p.nonce = 5;
    std::uint8_t b[Bytes]; EncodeRule(p,b);
    RulePacket q; CHECK(IsRule(b,Bytes) && DecodeRule(b,Bytes,q) && q.allow && q.sender == A && q.nonce == 5);
    CHECK(KindOf(b,Bytes) == -1 && !dm::tree_wire::Is(b,Bytes));                 // 不会被当成暂停包、天赋树
    p.allow = false; EncodeRule(p,b); CHECK(DecodeRule(b,Bytes,q) && !q.allow);
    const std::pair<int,int> cases[] = {{8,2},{9,1},{63,1},{4,2}};
    for (const auto& [at,v] : cases) {      // 0/1 以外、保留位、版本
        std::uint8_t bad[Bytes]; std::memcpy(bad,b,Bytes); bad[at] = std::uint8_t(v); CHECK(!DecodeRule(bad,Bytes,q));
    }
    CHECK(!DecodeRule(b,Bytes - 1,q) && !IsRule(nullptr,Bytes));
    RulePacket zero = p; zero.nonce = 0; EncodeRule(zero,b); CHECK(!DecodeRule(b,Bytes,q));
    for (const int kind : {int(Shrink),int(Speed)}) {
        Packet sp; sp.sender = A; sp.nonce = 1; sp.epoch = 1; sp.author = A; sp.reason = Ruled; Packet pp;
        Encode(sp,b,kind); CHECK(!IsRule(b,Bytes) && Decode(b,Bytes,pp,kind) && pp.reason == Ruled);
    }
    CHECK(std::strcmp(ReasonName(Ruled),"ruled") == 0);
    // 单人／房主用自己的；队员用房主的，没收到时先用自己的；说不准时用自己的
    Rule r = RoomRule(1,true,0);   CHECK(r.allow && !r.ruled && r.role == 1);
    r = RoomRule(1,false,1);       CHECK(!r.allow && !r.ruled);
    r = RoomRule(0,true,0);        CHECK(!r.allow && r.ruled);
    r = RoomRule(0,false,1);       CHECK(r.allow && r.ruled);
    r = RoomRule(0,true,-1);       CHECK(r.allow && !r.ruled);
    r = RoomRule(-1,false,1);      CHECK(!r.allow && !r.ruled);
    {
        RuleTracker t;
        r = t.Update(1,false,-1,true,true,false);  CHECK(!r.allow && !r.locked && !r.ruled);  // 圆桌：不锁
        r = t.Update(1,true,-1,true,true,false);   CHECK(r.allow && !r.locked);               // 圆桌可改
        r = t.Update(1,true,-1,false,false,true);  CHECK(r.allow && !r.locked);               // 单人出征：不锁
        r = t.Update(1,false,-1,false,false,true); CHECK(!r.allow && !r.locked);              // 单人出征可改
        r = t.Update(1,false,-1,true,false,true);  CHECK(!r.allow && r.locked && !r.ruled);   // 联机出征：锁定为关
        r = t.Update(1,true,-1,true,false,true);   CHECK(!r.allow && r.locked);               // 途中改自己的不生效
        r = t.Update(1,true,-1,false,false,false); CHECK(!r.allow && r.locked);               // 队友掉线、加载仍锁
        r = t.Update(1,true,-1,false,true,false);  CHECK(r.allow && !r.locked);               // 回圆桌解锁
    }
    {
        RuleTracker t;
        r = t.Update(0,true,0,true,true,false);   CHECK(!r.allow && r.ruled && !r.locked);    // 圆桌看房主
        r = t.Update(0,true,0,true,false,true);   CHECK(!r.allow && r.ruled && r.locked);     // 联机出征锁定为关
        r = t.Update(0,true,1,true,false,true);   CHECK(!r.allow && r.ruled && r.locked);     // 途中不再变
        r = t.Update(1,true,-1,false,false,true); CHECK(!r.allow && r.ruled && r.locked);     // 接管房主后仍是本局的
        r = t.Update(1,true,-1,false,true,false); CHECK(r.allow && !r.ruled && !r.locked);    // 回圆桌解锁
    }
    {
        RuleTracker t;
        r = t.Update(0,true,-1,true,false,true); CHECK(r.allow && !r.ruled && r.locked);      // 重连未收首包：先隐藏
        r = t.Update(0,true,0,true,false,true);  CHECK(!r.allow && r.ruled && r.locked);      // 收到首包后锁定
        r = t.Update(0,true,-1,true,false,true); CHECK(!r.allow && r.ruled && r.locked);      // 之后丢包仍锁定
    }
    // 房主关着，队员（还没收到规则）停了缩圈、调了 10 倍：房主各恢复一次，队员跟着恢复；房主自己不再重复发
    for (const int kind : {int(Shrink),int(Speed)}) {
        Sync host, guest; const int v = kind == Speed ? 10 : 0;
        CHECK(guest.Set(true,B,1000,Pressed,v) && host.Receive(guest.Make(B,2,1000),1000) && host.Current().paused);
        CHECK(host.Set(false,A,1100,Ruled) && !host.Set(false,A,1200,Ruled));
        CHECK(guest.Receive(host.Make(A,1,1100),1150) && !guest.Current().paused && guest.Current().value == 0 && guest.Current().reason == Ruled);
    }
}
static void ShrinkFailures() {
    using namespace dm::shrink;
    for (int edge = 0; edge != 3; ++edge) {
        Driver d; std::atomic<int> tap{Idle};
        d.Tick(tap,true,true,true,false,true,T0);
        const auto s = d.Tick(tap,true,edge!=0,edge!=1,false,edge!=2,T0+10);
        CHECK(s.cancelled && !d.Waiting() && F4Answer(tap)==0 && tap==Idle);
    }
    using K = dm::speed::Keeper;
    for (bool deferred : {false,true}) {
        K k; FakeClock c;
        if (deferred) { c.rate = 0; Drive(k,c,2); c.rate = 72.9f; }
        const auto fail = k.Tick(2,0x10000,
            [&](U64 a,float& f){ f = a==0x10118 ? c.rate : c.base; return true; },
            [&](U64 a,float f){ if (a==0x10118) return false; c.base=f; return true; });
        CHECK(fail==K::Odd && c.rate!=c.base);
        CHECK(Drive(k,c,2)==K::Wrote && c.rate==c.base && c.base==145.8f);
    }
    K k; FakeClock c;
    Drive(k,c,2); Drive(k,c,2,0); Drive(k,c,2);
    CHECK(c.rate==145.8f && c.base==145.8f);
}

static void RingTransitions() {
    using K = dm::speed::Keeper;
    // All 13 settings, even if the F4 poll counter never changes. No blind toggle.
    for (const int value : dm::speed::kSteps) {
        FakeClock c; K k;
        auto tick = [&](bool hold,int v,U64 at=0x10000) {
            return k.Tick(v,at,[&](U64 a,float& f) { f=a-at==0x118?c.rate:c.base; return !c.broken; },
                [&](U64 a,float f) { (a-at==0x118?c.rate:c.base)=f; ++c.writes; return true; },hold);
        };
        CHECK(tick(true,0)==K::Wrote && k.Held() && !c.rate);
        const int writes = c.writes;
        for (int i=0;i<200;++i) tick(true,0);
        CHECK(c.writes==writes && !c.rate);
        tick(true,value);
        const float target=72.9f*dm::speed::Factor(value);
        CHECK(!c.rate && c.base==target && k.Held());
        c.broken=true; CHECK(tick(false,value)==K::Odd && k.Held());
        c.broken=false; CHECK(tick(false,value)==K::Wrote && c.rate==target && !k.Held() && !k.Pending());
        c.rate+=1; CHECK(tick(false,value)==K::None && c.rate==target+1);
        // Reassert hold after native sync; release to normal on return to table.
        tick(true,value); c.rate=target; tick(true,value);
        CHECK(c.rate==0 && k.Held());
        CHECK(tick(false,0)==K::Wrote && c.rate==72.9f && c.base==c.rate && !k.Changed());
        c.rate=0; tick(true,value); tick(false,value);
        CHECK(c.rate==0 && !k.Held()); // never release somebody else's zero
        c=FakeClock{96,96}; tick(true,value,0x20000);
        CHECK(!c.rate && k.Held() && k.Base()==96);
        c=FakeClock{80,80}; tick(true,value,0x20000); tick(false,value,0x20000);
        CHECK(c.rate==80*dm::speed::Factor(value) && c.base==c.rate);
    }
    {
        K k; FakeClock c;
        auto tick=[&](bool pause,bool fail) {
            return k.Tick(3,0x10000,[&](U64 a,float& f){ f=a==0x10118?c.rate:c.base; return true; },
                [&](U64 a,float f){ if(fail && a==0x10118) return false; (a==0x10118?c.rate:c.base)=f; return true; },pause);
        };
        CHECK(tick(true,true)==K::Odd && !k.Held());
        CHECK(tick(true,false)==K::Wrote && k.Held());
        CHECK(tick(false,true)==K::Odd && k.Held() && c.rate==0);
        CHECK(tick(false,false)==K::Wrote && !k.Held() && c.rate==c.base);
    }
    for (int kind : {int(Shrink),int(Speed)}) {
        const int v=kind==Shrink?0:-60;
        Sync a,b;
        a.RingField(true,false); b.RingField(true,false);
        CHECK(a.Set(true,A,T0,Pressed,v));
        auto heartbeat=a.Make(A,5,T0+50);
        CHECK(b.Receive(heartbeat,T0+50));
        b.RingField(false,false); // loading
        CHECK(!b.Due(T0+10000) && b.Current().paused);
        b.RingField(true,false); CHECK(b.Current().paused && b.Current().epoch==1);
        b.RingField(false,true); // leave, then same-epoch rejoin
        CHECK(!b.Current().paused && !b.Due(T0+15000) && !b.Receive(heartbeat,T0+16000));
        b.RingField(true,false); CHECK(b.Receive(heartbeat,T0+17000));
        b.RingAuthorGone(B,T0+18000,true,false);
        CHECK(!b.Current().epoch && b.Receive(heartbeat,T0+19000));
        b.RingAuthorGone(B,T0+20000,true,true);
        CHECK(!b.Current().paused && b.Current().reason==AuthorLeft && a.Receive(b.Make(B,6,T0+20100),T0+20100));
        CHECK(!a.Current().paused && !a.Receive(heartbeat,T0+21000));
        b.RingField(true,true); // different known expedition without seeing table
        CHECK(!b.Current().epoch && !b.Due(T0+22000));
    }
    {
        RuleTracker t;
        CHECK(!t.Update(0,true,-1,true,false,true).CanChange());
        CHECK(t.Update(0,false,1,true,false,true).CanChange());
        CHECK(!t.Update(-1,false,-1,false,false,false).CanChange());
        CHECK(t.Update(1,false,-1,true,false,true).CanChange()); // promoted
        CHECK(!t.Update(1,false,-1,false,true,false).CanChange());
    }
    // A paused host and guest switch roles without any F4 poll. Same request, no toggle.
    for (bool migrate : {false,true}) {
        Sync a,b; a.RingField(true,false); b.RingField(true,false);
        K keep[2]; FakeClock c[2]; dm::speed::ClockProof gate[2];
        CHECK(a.Set(true,A,T0) && b.Receive(a.Make(A,1,T0),T0));
        for (int step=0;step<7;++step) {
            if(step==3) CHECK(b.Set(false,B,T0+60) && a.Receive(b.Make(B,2,T0+60),T0+60));
            for (int i=0;i<2;++i) {
                auto& item=c[i]; const bool hold=(i?b:a).Current().paused;
                const int role=(migrate && step>=2)?i:1-i;
                const auto done=keep[i].Tick(-60,0x10000,[&](U64 at,float& f){f=at==0x10118?item.rate:item.base;return true;},
                    [&](U64 at,float f){(at==0x10118?item.rate:item.base)=f;return true;},hold);
                CHECK(done!=K::Odd);
                gate[i].Observe(hold,1,1,role,25200000u+unsigned(step<3?0:step-3)*24u,item.rate,true,T0+step*20);
                if(step==2 || step==4) CHECK(gate[i].Paused());
                if(step==6) CHECK(!gate[i].Paused() && !gate[i].Pending() && item.rate==item.base);
            }
        }
    }
    dm::speed::ClockProof proof;
    const unsigned start = 7*3600000;
    CHECK(!proof.Observe(true,1,1,1,start,0,true) && proof.Pending());
    CHECK(proof.Observe(true,1,1,1,start,0,true) && proof.Paused());
    CHECK(!proof.Observe(false,1,1,1,start,72.9f,true));
    CHECK(!proof.Observe(false,1,1,1,start,72.9f,true) && proof.Paused());
    CHECK(!proof.Observe(false,1,1,1,start+50,72.9f,true)); // one correction
    CHECK(!proof.Observe(false,1,1,1,start+75,72.9f,true,T0+15000)); // another sync, still stalled
    CHECK(!proof.Observe(false,1,1,0,start+100,72.9f,true)); // role changed
    CHECK(!proof.Observe(false,1,1,0,start+200,72.9f,false)); // world pause
    CHECK(!proof.Observe(false,1,1,0,86399000,72.9f,true)); // end clamp
    CHECK(!proof.Observe(false,1,0,0,86399000,72.9f,true)); // boss
    CHECK(!proof.Observe(false,0,0,-1,0,0,false)); // loading
    CHECK(!proof.Observe(false,1,2,1,start,1.215f,true));
    CHECK(!proof.Observe(false,1,2,1,start+24,1.215f,true));
    CHECK(!proof.Observe(false,2,2,1,start+50,1.215f,true) && proof.Pending());
    CHECK(!proof.Observe(false,2,2,1,start+74,1.215f,true));
    CHECK(proof.Observe(false,2,2,1,start+98,1.215f,true) && !proof.Pending() && !proof.Paused());
}

// Same six players. The last packet from the preceding expedition arrives
// after the local reset. Use the real encoder, decoder and relay path.
static void LateHeartbeat() {
    for(int kind : {int(Shrink),int(Speed)}) {
        Sync peer[6];
        for(auto& x : peer) x.RingField(true,true,111);
        CHECK(peer[5].Set(true,A+5,T0,Pressed,kind==Speed?-60:0));
        std::uint8_t old[Bytes],echo[Bytes];
        Encode(peer[5].Make(A+5,9,T0+5),old,kind);
        Packet msg{};
        CHECK(Decode(old,Bytes,msg,kind));
        CHECK(peer[1].Receive(msg,T0+10));
        for(auto& x : peer) x.RingField(true,true,222);
        peer[0].Receive(msg,T0+20);
        if(peer[0].Due(T0+21)) {
            Encode(peer[0].Make(A,7,T0+21),echo,kind);
            CHECK(Decode(echo,Bytes,msg,kind));
            for(int j=1;j<6;++j) peer[j].Receive(msg,T0+30);
        }
        int stale=0;
        for(auto& x : peer) if(x.Current().paused) ++stale;
        std::printf("EXPEDITION_RELAY kind=%d stale=%d/6\n",kind,stale);
        CHECK(stale==0);
        CHECK(peer[1].Set(true,B,T0+40,Pressed,kind==Speed?-60:0));
        Encode(peer[1].Make(B,8,T0+41),echo,kind);
        CHECK(Decode(echo,Bytes,msg,kind));
        CHECK(peer[0].Receive(msg,T0+42));
        peer[0].RingField(false,true,0);
        peer[0].RingField(true,false,222);
        CHECK(peer[0].Receive(msg,T0+50)); // same expedition on rejoin
        peer[0].RingField(false,false,222);
        peer[0].RingField(true,false,222);
        CHECK(peer[0].Current().paused);
    }
}

// A zero-id heartbeat can reach a peer before its first good lobby snapshot.
static void UnscopedHeartbeat() {
    for (int kind : {int(Shrink),int(Speed)}) {
        Sync old, peers[6];
        old.RingField(true,false,0);
        CHECK(old.Set(true,A+5,T0,Pressed,kind==Speed?-60:0));
        std::uint8_t bytes[Bytes];
        Packet msg{};
        Encode(old.Make(A+5,9,T0+5),bytes,kind);
        CHECK(Decode(bytes,Bytes,msg,kind));
        for (auto& x : peers) x.RingField(false,true,0);
        peers[0].RingField(true,false,0);
        peers[0].Receive(msg,T0+10);
        for (auto& x : peers) x.RingField(true,false,222);
        if (peers[0].Due(T0+2000)) {
            Encode(peers[0].Make(A,7,T0+2000),bytes,kind);
            CHECK(Decode(bytes,Bytes,msg,kind));
            for (int i=1;i<6;++i) peers[i].Receive(msg,T0+2010);
        }
        int stale=0;
        for (auto& x : peers) if (x.Current().paused) ++stale;
        std::printf("UNSCOPED_RELAY kind=%d stale=%d/6\n",kind,stale);
        CHECK(stale==0);
        // A local press before the id arrives is current. Keep it on acquisition.
        old.RingField(true,false,222);
        CHECK(old.Current().paused && old.Make(A+5,9,T0+2020).expedition==222);
        CHECK(peers[0].Receive(old.Make(A+5,9,T0+2020),T0+2021));
    }
}

// The previous author is absent, but another teammate is present. Automatic
// resume must not launder the unscoped epoch into a later expedition.
static void UnscopedResume() {
    for(int kind:{int(Shrink),int(Speed)}) for(bool ruled:{false,true}) {
        Sync old, p[6];
        const int value=kind==Speed?-60:0;
        old.RingField(true,false,0);
        CHECK(old.Set(true,C+10,T0,Pressed,value));
        p[0].RingField(true,false,0);
        CHECK(p[0].Receive(old.Make(B,7,T0+1),T0+1));
        if(ruled) CHECK(p[0].Set(false,A,T0+2,Ruled));
        else p[0].RingAuthorGone(A,T0+AuthorGoneMs+2,false,false);
        CHECK(!p[0].Current().paused);
        for(auto& x:p) x.RingField(true,false,222);
        CHECK(p[1].Set(true,B,T0+4000,Pressed,value));
        auto wire=[&](int from,U64 at) {
            if(!p[from].Due(at)) return;
            std::uint8_t bytes[Bytes]; Packet msg{};
            Encode(p[from].Make(A+from,7,at),bytes,kind);
            CHECK(Decode(bytes,Bytes,msg,kind));
            for(int j=0;j<6;++j) if(j!=from)p[j].Receive(msg,at+1);
        };
        wire(1,T0+4001); wire(0,T0+4003);
        for(int i=0;i<6;++i)wire(i,T0+10000+2*i);
        int held=0;
        for(auto& x:p)held+=x.Current().paused && x.Current().value==value;
        std::printf("AUTO_RESUME kind=%d ruled=%d held=%d/6\n",kind,int(ruled),held);
        CHECK(held==6);
        p[0].RingField(false,true);
        p[0].RingField(true,false,222);
        wire(1,T0+16000);
        CHECK(p[0].Current().paused);
        CHECK(p[1].Set(false,B,T0+17000));
        wire(1,T0+17001);
        for(auto& x:p)CHECK(!x.Current().paused);
    }
}

// 整局走一遍 白天 1 → 夜晚首领 → 白天 2 → 夜晚首领 → 夜王，
// 每拍和 DmRuntime.cpp 工作线程同样的顺序：收界面的请求 → Sync → Keeper 写时钟 → 界面的值 → 刻度条。
struct SpeedRun {
    Sync sync; dm::speed::Keeper keep; FakeClock clock; dm::speed::Dial dial;
    int shown = 0, day = 1; U64 now = T0;
    SpeedRun() { sync.RingField(true,false,111); }
    void Step() {
        using namespace dm::speed;
        now += 20;
        dial.Tick(shown,float(now - T0) / 1000);
        if (const int v = dial.Take(); v != kNone) sync.Set(v != 0,A,now,Pressed,v);
        const int value = sync.Current().value;
        const bool active = day != 0, at = active || keep.Changed();
        const auto done = at ? Drive(keep,clock,active ? value : 0) : Keeper::None;
        if (ShowsRequest(active,at,done,keep)) shown = value;
    }
    void Run(double seconds) { for (int i = 0; i < int(seconds * 50); ++i) Step(); }
    void Pick(int v) { const float t = float(now - T0) / 1000; dial.Press(v,shown,t); dial.Finish(t); }
    int Ui() const { return dial.Value(shown); }
};
static void SpeedWholeRun() {
    using namespace dm::speed;
    const int days[] = {1,0,2,0,0};   // 0 = 夜晚首领、夜王战：没有白天旗标
    for (const int fast : kSteps) if (fast) for (int back = 0; back < 5; ++back) {
        SpeedRun r; r.Run(1); r.Pick(fast); r.Run(3);
        CHECK(r.Ui() == fast && r.clock.base == 72.9f * Factor(fast));
        for (int part = 0; part < 5; ++part) {
            r.day = days[part]; r.Run(5);
            if (part < back) { CHECK(r.Ui() == fast && r.clock.base == (r.day ? 72.9f * Factor(fast) : 72.9f)); continue; }
            if (part == back) { r.Pick(0); r.Run(3); }
            CHECK(r.Ui() == 0 && r.shown == 0 && r.clock.base == 72.9f && r.clock.rate == 72.9f);
        }
    }
    // 夜晚里调快：先显示，天亮后生效
    SpeedRun r; r.day = 0; r.Run(1); r.Pick(10); r.Run(3); CHECK(r.Ui() == 10 && r.clock.base == 72.9f);
    r.day = 2; r.Run(1); CHECK(r.Ui() == 10 && r.clock.base == 729.0f && r.clock.rate == r.clock.base);
    // 白天写不进时钟：不能显示成已经改了
    SpeedRun f; f.Run(1); f.clock.broken = true; f.Pick(10); f.Run(3); CHECK(f.shown == 0 && f.Ui() == 0);
    f.clock.broken = false; f.Run(1); CHECK(f.shown == 10);
}

int main() {
    UnscopedResume();
    UnscopedHeartbeat();
    LateHeartbeat();
    ShrinkFailures(); RingTransitions();
    Wire(); Order(); Cadence(); LeaveAndReturn(); ShrinkWire(); ShrinkDriver(); ShrinkHook(); External(); SpeedWire(); SpeedSync(); SpeedParty(); SpeedSteps(); SpeedDial(); SpeedKeeper(); SpeedCoop(); SpeedGameBytes(); RoomRules(); SpeedWholeRun();
    std::printf("RESULT %s pass=%d fail=%d\n",failed ? "FAIL" : "PASS",passed,failed);
    return failed ? 1 : 0;
}
