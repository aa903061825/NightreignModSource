// 核心逻辑测试：联机帧、队友纪元、战斗边界、多机一致（模拟延迟与丢包）、中途加入。
#include "DmCore.h"
#include "DmRecords.h"
#include "DmLoadout.h"
#include "DmNetLink.h"
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <string>

using namespace dm;
static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

constexpr U64 A = 0x0110000100000001ULL, B = 0x0110000100000002ULL, C = 0x0110000100000003ULL;

static void TestWire() {
    wire::Frame f; f.sender = A; f.nonce = 77; f.sequence = 5; f.flags = wire::FlagFight; f.hero = 3; f.fightAgeMs = 1234;
    std::snprintf(f.name, sizeof f.name, "%s", "长名字测试玩家ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    for (int i = 0; i < kWireStats; ++i) { f.total[i] = 1000 + i; f.selfBaseline[i] = 10 + i; }   // 团队项不进 DMS1（见 TestTeam）
    ClearReserved(f.total); ClearReserved(f.selfBaseline);
    const auto b = wire::Encode(f);
    wire::Frame g; CHECK(wire::Decode(b.data(), b.size(), g));
    CHECK(g.sender == A && g.nonce == 77 && g.sequence == 5 && g.hero == 3 && g.fightAgeMs == 1234 && g.total == f.total && g.selfBaseline == f.selfBaseline);
    CHECK(std::strlen(g.name) < wire::NameBytes);
    CHECK(!wire::Decode(b.data(), b.size() - 1, g));
    auto bad = b; bad[0] ^= 1; CHECK(!wire::Decode(bad.data(), bad.size(), g));
    // 基线比累计大：拒收
    wire::Frame h = f; h.selfBaseline[Damage] = h.total[Damage] + 1; const auto hb = wire::Encode(h); CHECK(!wire::Decode(hb.data(), hb.size(), g));
    // 不在战斗却带基线：拒收（Encode 会清零，手工改字节）
    wire::Frame k = f; k.flags = 0; auto kb = wire::Encode(k); CHECK(wire::Decode(kb.data(), kb.size(), g));
    kb[kb.size() - 1] = 1; CHECK(!wire::Decode(kb.data(), kb.size(), g));
    wire::Frame n = f; n.sender = 12345; const auto nb = wire::Encode(n); CHECK(!wire::Decode(nb.data(), nb.size(), g));
    wire::Frame hneg = f; hneg.hero = -1; const auto hnb = wire::Encode(hneg); CHECK(wire::Decode(hnb.data(), hnb.size(), g) && g.hero == -1);
    wire::Frame lf = f; lf.lane = 905100; const auto lb = wire::Encode(lf); CHECK(lb.size() == wire::Bytes && wire::Decode(lb.data(), lb.size(), g) && g.lane == 905100);
    {   // 版本 2（旧 DLL 发的）：没有所在场
        std::vector<std::uint8_t> v2(lb.begin(), lb.begin() + wire::BytesV2); v2[4] = 2; v2[6] = static_cast<std::uint8_t>(wire::BytesV2 & 255); v2[7] = static_cast<std::uint8_t>(wire::BytesV2 >> 8);
        CHECK(wire::Decode(v2.data(), v2.size(), g) && g.lane == kLaneFollow && g.total == f.total);
        v2[4] = 3; CHECK(!wire::Decode(v2.data(), v2.size(), g));
    }
    { auto follow = lb; follow[wire::BytesV2] = follow[wire::BytesV2 + 1] = follow[wire::BytesV2 + 2] = follow[wire::BytesV2 + 3] = 0xFF; CHECK(!wire::Decode(follow.data(), follow.size(), g)); }
    { auto reserved = lb; reserved[wire::BytesV2 + 4] = 1; CHECK(!wire::Decode(reserved.data(), reserved.size(), g)); }   // 保留字节必须是 0
}

static wire::Frame MakeFrame(U64 id, U64 nonce, U64 seq, U64 damage) {
    wire::Frame f; f.sender = id; f.nonce = nonce; f.sequence = seq; f.total[Damage] = damage; return f;
}
static void TestPeers() {
    PeerTable t;
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 1, 100), false, 0) == Accept::NotMember);
    CHECK(t.Receive(A, C, MakeFrame(B, 1, 1, 100), true, 0) == Accept::Malformed);
    CHECK(t.Receive(A, A, MakeFrame(A, 1, 1, 100), true, 0) == Accept::SelfFrame);
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 1, 100), true, 0) == Accept::Ok);
    CHECK(t.Find(B)->Effective()[Damage] == 100);
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 1, 150), true, 0) == Accept::Duplicate);
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 3, 300), true, 0) == Accept::Ok);
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 2, 200), true, 0) == Accept::Duplicate);   // 乱序旧包
    CHECK(t.Find(B)->Effective()[Damage] == 300);
    // 曾经的队员离队后仍可收（打完这场的数据）
    CHECK(t.Receive(A, B, MakeFrame(B, 1, 4, 350), false, 0) == Accept::Ok);
    // 对方重启：新纪元，累计不倒退
    CHECK(t.Receive(A, B, MakeFrame(B, 9, 1, 20), true, 0) == Accept::Ok);
    CHECK(t.Find(B)->Effective()[Damage] == 370);
    CHECK(t.epochs == 1);
    // 同纪元数值变小：保持旧值
    CHECK(t.Receive(A, B, MakeFrame(B, 9, 2, 5), true, 0) == Accept::Ok);
    CHECK(t.Find(B)->Effective()[Damage] == 370);
}

static Sample S(U64 id, U64 damage, bool local = false, U64 taken = 0) {
    Sample s; s.id = id; s.local = local; s.inParty = true; s.total[Damage] = damage; s.total[Taken] = taken;
    std::snprintf(s.name, sizeof s.name, "%llu", static_cast<unsigned long long>(id & 0xF)); return s;
}
static void TestSolo() {
    FightTracker t; FightRecord r; EndReason why;
    t.Update(0, {S(A, 500, true)}, false, 0);        // 开机已有累计：不算战斗
    CHECK(!t.Active());
    t.Update(100, {S(A, 500, true)}, false, 0);
    CHECK(!t.Active());
    t.Update(200, {S(A, 700, true)}, false, 0);
    CHECK(t.Active());
    FightRecord live; t.Live(live, 1200); CHECK(live.rows.size() == 1 && live.rows[0].delta[Damage] == 200);
    t.Update(5000, {S(A, 900, true)}, false, 0);
    t.Update(14999, {S(A, 900, true)}, false, 0);
    CHECK(t.Active());
    t.Update(15000, {S(A, 900, true)}, false, 0);
    CHECK(!t.Active());
    CHECK(t.TakeFinished(r, why) && why == EndReason::Idle);
    CHECK(r.rows.size() == 1 && r.rows[0].delta[Damage] == 400 && r.startMs == 200 && r.endMs == 5000);
    t.Live(live, 15100); CHECK(live.rows.empty());              // 打完清零
    // 下一场从零开始
    t.Update(20000, {S(A, 950, true)}, false, 0);
    t.Live(live, 20000); CHECK(live.rows[0].delta[Damage] == 50);
    // 手动清本场：丢弃，不结算
    t.Discard(); CHECK(!t.Active());
    t.Update(20100, {S(A, 950, true)}, false, 0); CHECK(!t.Active());
    t.Update(40000, {S(A, 950, true)}, false, 0); CHECK(!t.TakeFinished(r, why));
    // 只挨打不出手：有动静但不结算
    t.Update(41000, {S(A, 950, true, 30)}, false, 0); CHECK(t.Active());
    t.Update(52000, {S(A, 950, true, 30)}, false, 0); CHECK(!t.Active() && !t.TakeFinished(r, why));
}
static void TestBoss() {
    FightTracker t; FightRecord r; EndReason why;
    t.Update(0, {S(A, 0, true)}, false, 0);
    t.Update(1000, {S(A, 0, true)}, true, 5000);                 // Boss 血条出现就开场
    CHECK(t.Active() && t.BossSeen());
    t.Update(2000, {S(A, 300, true)}, true, 5000);
    t.Update(40000, {S(A, 300, true)}, true, 5000);              // 血条还在：不因没动静结束
    CHECK(t.Active());
    t.Update(41000, {S(A, 5000, true)}, false, 0);               // 打死，血条消失
    t.Update(42000, {S(A, 5000, true)}, false, 0);
    CHECK(t.Active());
    t.Update(43600, {S(A, 5000, true)}, false, 0);
    CHECK(!t.Active());
    CHECK(t.TakeFinished(r, why) && why == EndReason::Boss && r.boss && r.bossMaxHp == 5000 && r.rows[0].delta[Damage] == 5000);
    CHECK(r.bossName[0] == 0);                                   // 没读到名字：结算页退回“第 N 场 Boss 战”
    // 换场景立即结算
    t.Update(50000, {S(A, 5100, true)}, false, 0);
    t.WorldChanged();
    CHECK(t.TakeFinished(r, why) && why == EndReason::World && r.rows[0].delta[Damage] == 100);
    // Boss 名字：本场见过的血条名字按先后连起来，重复的不加，下一场重新记
    t.NoteBossName("不开场不记");
    t.Update(60000, {S(A, 5100, true)}, true, 8000); CHECK(t.Active());
    t.NoteBossName("黑夜之王"); t.NoteBossName(""); t.NoteBossName(nullptr); t.NoteBossName("黑夜之王");
    t.NoteBossName("夜之王"); t.NoteBossName("夜之王");
    t.Update(61000, {S(A, 6100, true)}, true, 8000);
    FightRecord live; t.Live(live, 61000); CHECK(std::strcmp(live.bossName, "黑夜之王、夜之王") == 0);
    t.NoteBossName("一个很长很长很长很长很长的名字");          // 放不下就不加
    t.Update(62000, {S(A, 9000, true)}, false, 0); t.Update(65000, {S(A, 9000, true)}, false, 0);
    CHECK(t.TakeFinished(r, why) && std::strcmp(r.bossName, "黑夜之王、夜之王") == 0);
    t.Update(70000, {S(A, 9100, true)}, true, 8000); t.NoteBossName("夜之王");
    t.Live(live, 70000); CHECK(std::strcmp(live.bossName, "夜之王") == 0);
    t.Discard(); t.Update(80000, {S(A, 9200, true)}, true, 8000); t.Live(live, 80000); CHECK(live.bossName[0] == 0);
}

// n 台电脑（3～6 人联机）：每人只知道自己的实时累计，按“定下来的那份”（≥250ms 一份）连同所在场发给别人，
// 经 PeerTable 收（可靠、按序，偶尔晚到、几帧一起到）。本机记账用的也是自己定下来的那份。
// 剧本：0-20s 全员清小怪；40-70s 前面的人打 Boss（各台电脑血条出现、消失的时刻略有不同），最后一人在别处清小怪；90-95s 小怪。
static void TestConsistency(unsigned seed, U64 latency, double late, int n = 3) {
    std::mt19937 rng(seed);
    const U64 ids[6] = {A, B, C, 0x0110000100000004ULL, 0x0110000100000005ULL, 0x0110000100000006ULL};
    constexpr std::uint32_t K = 905100;
    struct Machine {
        FightTracker tracker; PeerTable peers; std::vector<FightRecord> done;
        Counters published{}; std::uint32_t lane = 0; U64 publishedAt = 0, seq = 0;
        std::array<U64, 6> arrival{};   // 每个发送方最后一帧到这台的时刻（按序到）
    };
    std::vector<Machine> m(6);
    U64 truth[6] = {1000, 2000, 3000, 4000, 5000, 6000};           // 开机前已有累计
    struct Msg { U64 arrive; int to; wire::Frame frame; };
    std::vector<Msg> flight;
    auto acting = [](U64 t) { return (t >= 1000 && t < 20000) || (t >= 40000 && t < 70000) || (t >= 90000 && t < 95000); };
    for (U64 t = 0; t <= 140000; t += 50) {
        for (int p = 0; p < n; ++p) {
            if (acting(t) && rng() % 7 == 0) truth[p] += 1 + rng() % 400;
            const bool boss = p < n - 1 && t >= 40000 + U64(p) * 200 && t < 69800 + U64(p) * 300;
            const std::uint32_t lane = boss ? K : 0;
            auto& me = m[p];
            const Counters now = [&] { Counters c; c[Damage] = truth[p]; return c; }();
            if ((now != me.published || lane != me.lane) && (!me.publishedAt || t - me.publishedAt >= 250)) {
                me.published = now; me.lane = lane; me.publishedAt = t; ++me.seq;
                wire::Frame f; f.sender = ids[p]; f.nonce = 1; f.sequence = me.seq; f.total = now; f.lane = lane;
                for (int q = 0; q < n; ++q) if (q != p) {
                    U64 at = t + latency + rng() % 120;
                    // 重发晚到（可靠传输，不丢）；第一帧（开机累计）照常到，免得开打前还没见过对方
                    if (me.seq > 1 && std::uniform_real_distribution<double>(0, 1)(rng) < late) at += 300 + rng() % 900;
                    at = std::max(at, m[q].arrival[p]); m[q].arrival[p] = at;
                    flight.push_back({at, q, f});
                }
            }
        }
        std::stable_sort(flight.begin(), flight.end(), [](const Msg& a, const Msg& b) { return a.arrive < b.arrive; });
        while (!flight.empty() && flight.front().arrive <= t) {
            const auto& x = flight.front();
            CHECK(m[x.to].peers.Receive(ids[x.to], x.frame.sender, x.frame, true, t) == Accept::Ok);
            flight.erase(flight.begin());
        }
        for (int i = 0; i < n; ++i) {
            std::vector<Sample> samples;
            Sample mine = S(ids[i], 0, true); mine.total = m[i].published; samples.push_back(mine);
            for (int j = 0; j < n; ++j) if (j != i) {
                Sample s = S(ids[j], 0); s.hasTotals = false;
                if (auto* peer = m[i].peers.Find(ids[j])) { s.hasTotals = true; s.total = peer->Effective(); s.lane = peer->lane; PeerSamples(*peer, s, samples); }
                else samples.push_back(s);
            }
            m[i].tracker.Update(t, samples, m[i].lane, 9000);
            FightRecord r; EndReason why; while (m[i].tracker.TakeFinished(r, why)) m[i].done.push_back(r);
        }
    }
    // 小怪、Boss、Boss 期间别处的小怪（含打完 Boss 后那点零头）、最后的小怪
    CHECK(m[0].done.size() == 4);
    for (int i = 1; i < n; ++i) {
        CHECK(m[i].done.size() == m[0].done.size());
        if (m[i].done.size() != m[0].done.size()) continue;
        for (std::size_t f = 0; f < m[0].done.size(); ++f) {
            const auto& x = m[0].done[f]; const auto& y = m[i].done[f];
            CHECK(x.rows.size() == y.rows.size() && x.boss == y.boss && x.lane == y.lane);
            for (const auto& row : x.rows) {
                bool found = false;
                for (const auto& other : y.rows) if (other.id == row.id) { found = true; CHECK(other.delta[Damage] == row.delta[Damage]); if (other.delta[Damage] != row.delta[Damage]) std::printf("DIFF seed=%u n=%d machine=%d fight=%zu lane=%u row=%llu m0=%llu mi=%llu\n", seed, n, i, f, x.lane, row.id & 15, row.delta[Damage], other.delta[Damage]); }
                CHECK(found);
            }
        }
    }
    if (m[0].done.size() == 4) {
        const auto& boss = m[0].done[1];
        CHECK(!m[0].done[0].boss && boss.boss && boss.lane == K && !m[0].done[2].boss && !m[0].done[3].boss);
        CHECK(boss.rows.size() == std::size_t(n - 1));                       // 在别处清小怪的那人不在 Boss 战里
        for (const auto& row : boss.rows) CHECK(row.id != ids[n - 1]);
        bool other = false; for (const auto& row : m[0].done[2].rows) other = other || (row.id == ids[n - 1] && row.delta[Damage] > 0);
        CHECK(other);
    }
}

// 分场：A 打 Boss 甲、B 同时在别处打 Boss 乙、C 清小怪，各自成一场；打死 Boss 那一下算 Boss 的；
// 亮血条那一下算 Boss 的；Boss 场在没人亮血条 2.5 秒后结算，不等别处的小怪打完。
static void TestLanes() {
    constexpr std::uint32_t X = 100, Y = 200;
    FightTracker t; FightRecord r; EndReason why;
    auto at = [](U64 id, U64 damage, std::uint32_t lane, bool local = false) { Sample s = S(id, damage, local); s.lane = lane; return s; };
    t.Update(0, {at(A, 0, 0, true), at(B, 0, 0), at(C, 0, 0)}, 0, 0);
    t.Update(1000, {at(A, 300, 0, true), at(B, 0, Y), at(C, 50, 0)}, X, 7000);   // A 亮甲：这一下算甲的；B 亮乙
    CHECK(t.Active() && t.FocusActive() && t.BossSeen());
    FightRecord live; t.Live(live, 1000);
    CHECK(live.boss && live.lane == X && live.rows.size() == 1 && live.rows[0].id == A && live.rows[0].delta[Damage] == 300 && live.bossMaxHp == 7000);
    CHECK(t.ActiveBossLanes().size() == 2 && t.UnnamedBossLanes().size() == 2);
    t.NoteBossName(X, "甲"); t.NoteBossName(Y, "乙"); t.NoteBossName(0, "不记");
    CHECK(t.UnnamedBossLanes().empty());
    t.Update(2000, {at(A, 900, X, true), at(B, 400, Y), at(C, 450, 0)}, X, 7000);
    t.Update(3000, {at(A, 1500, 0, true), at(B, 400, Y), at(C, 900, 0)}, 0, 0);   // 甲死、血条没了：这一下仍算甲的
    t.Update(5600, {at(A, 1500, 0, true), at(B, 400, Y), at(C, 1500, 0)}, 0, 0);   // C 还在清小怪，甲照样结算
    CHECK(t.TakeFinished(r, why) && why == EndReason::Boss && r.boss && r.lane == X && std::strcmp(r.bossName, "甲") == 0);
    CHECK(r.rows.size() == 1 && r.rows[0].id == A && r.rows[0].delta[Damage] == 1500 && r.HasLocal());
    t.Update(6000, {at(A, 1500, 0, true), at(B, 3400, 0), at(C, 1500, 0)}, 0, 0);  // 乙死
    t.Update(9000, {at(A, 1500, 0, true), at(B, 3400, 0), at(C, 1500, 0)}, 0, 0);
    CHECK(t.TakeFinished(r, why) && r.lane == Y && std::strcmp(r.bossName, "乙") == 0 && r.rows.size() == 1 && r.rows[0].id == B && r.rows[0].delta[Damage] == 3400 && !r.HasLocal());
    t.Update(20000, {at(A, 1500, 0, true), at(B, 3400, 0), at(C, 1500, 0)}, 0, 0);
    CHECK(t.TakeFinished(r, why) && !r.boss && why == EndReason::Idle);               // 小怪场：只有 C 出过手，A、B 在场列 0
    U64 c = 0; for (const auto& row : r.rows) if (row.id == C) c = row.delta[Damage];
    CHECK(c == 1500 && r.TotalDamage() == 1500 && r.rows.size() == 3);
    CHECK(!t.TakeFinished(r, why) && !t.Active());
    // 几场的总和 = 各人总伤害（不重不漏）
    // 旧版队友（不报场）跟本机算：本机在 Boss 场时他的伤害也进 Boss 场
    FightTracker old;
    old.Update(0, {S(A, 0, true), S(B, 0)}, 0, 0);
    old.Update(1000, {S(A, 100, true), S(B, 200)}, X, 5000);
    old.Live(live, 1000); CHECK(live.boss && live.TotalDamage() == 300 && live.rows.size() == 2);
    // 中途才看见、对方报告自己在 Boss 场：按他报告的基线和场记
    FightTracker late;
    late.Update(0, {S(A, 0, true)}, 0, 0);
    Sample b = at(B, 5000, Y); b.hintFight = true; b.hintBaseline[Damage] = 4200; b.hintAgeMs = 3000;
    late.Update(10000, {S(A, 0, true), b}, 0, 0);
    late.Live(live, 10000); CHECK(live.lane == Y && live.startMs == 7000 && live.TotalDamage() == 800 && live.rows.size() == 1);
    CHECK(late.UnnamedBossLanes().size() == 1 && late.UnnamedBossLanes()[0] == Y);
    Counters base; U64 age = 0;
    CHECK(late.Hint(B, 10500, base, age) && base[Damage] == 4200 && age == 3500 && !late.Hint(A, 10500, base, age));
    // 换场记号：几帧一起到也按帧切（甲的那帧 → 回到 0 的那帧）
    PeerTable peers; wire::Frame f; f.sender = B; f.nonce = 5;
    f.sequence = 1; f.total[Damage] = 0; f.lane = 0; CHECK(peers.Receive(A, B, f, true, 0) == Accept::Ok);
    FightTracker merged; std::vector<Sample> out;
    auto feed = [&](U64 now) { out.clear(); out.push_back(at(A, 0, 0, true)); Sample s = S(B, 0); s.total = peers.Find(B)->Effective(); s.lane = peers.Find(B)->lane; PeerSamples(*peers.Find(B), s, out); merged.Update(now, out, 0, 0); };
    feed(0);
    f.sequence = 2; f.total[Damage] = 700; f.lane = X; CHECK(peers.Receive(A, B, f, true, 100) == Accept::Ok);
    f.sequence = 3; f.total[Damage] = 900; f.lane = 0; CHECK(peers.Receive(A, B, f, true, 120) == Accept::Ok);
    f.sequence = 4; f.total[Damage] = 1000; f.lane = 0; CHECK(peers.Receive(A, B, f, true, 140) == Accept::Ok);
    CHECK(peers.Find(B)->trailCount == 3);
    feed(150); CHECK(peers.Find(B)->trailCount == 0);
    merged.Update(4000, {at(A, 0, 0, true), at(B, 1000, 0)}, 0, 0);
    merged.Update(20000, {at(A, 0, 0, true), at(B, 1000, 0)}, 0, 0);
    U64 boss = 0, mob = 0;
    while (merged.TakeFinished(r, why)) (r.boss ? boss : mob) += r.TotalDamage();
    CHECK(boss == 900 && mob == 100);
}

// 中途加入：B 在战斗中途才被 A 看见，用 B 自己报告的本场基线。
static void TestLateJoin() {
    FightTracker t; FightRecord r; EndReason why;
    t.Update(0, {S(A, 100, true)}, false, 0);
    t.Update(1000, {S(A, 200, true)}, false, 0);
    Sample b = S(B, 5000); b.hintFight = true; b.hintBaseline[Damage] = 4000;
    t.Update(2000, {S(A, 300, true), b}, false, 0);
    FightRecord live; t.Live(live, 2000);
    CHECK(live.rows.size() == 2 && live.rows[0].id == B && live.rows[0].delta[Damage] == 1000);
    // 没报告基线的：从看见时算起
    Sample c = S(C, 7000);
    t.Update(3000, {S(A, 300, true), b, c}, false, 0);
    t.Live(live, 3000); bool cZero = false; for (auto& row : live.rows) if (row.id == C) cZero = row.delta[Damage] == 0; CHECK(cZero);
    // B 离队（不在名单）但这场还在：仍列出
    Sample bLeft = b; bLeft.inParty = false;
    t.Update(4000, {S(A, 300, true), bLeft}, false, 0);
    t.Live(live, 4000); bool bListed = false; for (auto& row : live.rows) if (row.id == B) bListed = true; CHECK(bListed);
    t.Update(20000, {S(A, 300, true), bLeft}, false, 0);
    CHECK(t.TakeFinished(r, why));
    // 下一场：离队且没出手的 B 不列，C 在队里列出
    t.Update(30000, {S(A, 400, true), bLeft, c}, false, 0);
    t.Live(live, 30000); bool bAgain = false, cRow = false; for (auto& row : live.rows) { if (row.id == B) bAgain = true; if (row.id == C) cRow = true; } CHECK(!bAgain && cRow);
}
static void TestUnattributed() {
    FightTracker t; FightRecord r; EndReason why;
    Sample a = S(A, 0, true), b = S(B, 0);
    t.Update(0, {a, b}, false, 0);
    a.total[Damage] = 100; a.total[Unattr] = 40; b.total[Damage] = 50; b.total[Unattr] = 70;
    t.Update(1000, {a, b}, false, 0);
    t.Update(20000, {a, b}, false, 0);
    CHECK(t.TakeFinished(r, why));
    CHECK(r.unattributed == 40);     // 只取 ID 最小的一人，不相加
}
static void TestFormat() {
    char s[32];
    FormatNumber(0, s, sizeof s); CHECK(std::string(s) == "0");
    FormatNumber(999, s, sizeof s); CHECK(std::string(s) == "999");
    FormatNumber(1234567, s, sizeof s); CHECK(std::string(s) == "1,234,567");
    FormatNumber(12345678, s, sizeof s); CHECK(std::string(s) == "12.35M");
    FormatDuration(151000, s, sizeof s); CHECK(std::string(s) == "2:31");
    CHECK(PerSecond(1000, 500) == 1000 && PerSecond(1000, 4000) == 250);
}

static FightRecord MkFight(std::uint32_t serial, U64 start, U64 dur, bool boss, U64 dmgA, U64 dmgB) {
    FightRecord f; f.serial = serial; f.startMs = start; f.endMs = start + dur; f.boss = boss; f.unattributed = 5;
    if (boss) std::snprintf(f.bossName, sizeof f.bossName, "%s", "黑夜王");
    Row a; a.id = A; a.local = true; a.inParty = true; a.hero = 2; std::snprintf(a.name, sizeof a.name, "%s", "队长"); a.delta[Damage] = dmgA; a.delta[Taken] = 10;
    Row b; b.id = B; b.inParty = true; b.hero = 5; std::snprintf(b.name, sizeof b.name, "%s", "Raven"); b.delta[Damage] = dmgB;
    f.rows = {a, b};
    return f;
}
static void TestRun() {
    RunTracker t; RunRecord r;
    t.Begin(1000, 1760000000); t.End(5000, RunOutcome::Left);
    CHECK(!t.TakeFinished(r));                         // 没打过的局不记
    t.Begin(10000, 1760000100);
    t.AddFight(MkFight(1, 20000, 30000, false, 100, 300), 0);
    t.AddFight(MkFight(2, 90000, 60000, true, 900, 100), 0);
    CHECK(t.InRun() && t.Current().fights.size() == 2);
    t.End(200000, RunOutcome::Victory);
    CHECK(t.TakeFinished(r));
    CHECK(r.outcome == RunOutcome::Victory && r.DurationMs() == 190000 && r.BossCount() == 1);
    const FightRecord sum = r.Summary();
    CHECK(sum.rows.size() == 2 && sum.rows[0].id == A && sum.rows[0].delta[Damage] == 1000 && sum.rows[1].delta[Damage] == 400);
    CHECK(sum.rows[0].delta[Taken] == 20 && sum.rows[1].delta[Poise] == 0 && sum.unattributed == 10 && sum.DurationMs() == 90000 && sum.boss);
    // 没收到开始就打起来：自动开一局；再收到开始时，上一局收掉
    RunTracker u; u.AddFight(MkFight(1, 5000, 1000, false, 1, 1), 0);
    CHECK(u.InRun());
    u.Begin(9000, 0); CHECK(u.TakeFinished(r) && r.fights.size() == 1 && r.outcome == RunOutcome::Unknown && u.InRun());
}
// 断线续记：同一次出征接上（本次启动里的、游戏重开读回来的），局号、开始时间、文件名用上次的
static void TestResume() {
    RunTracker t; RunRecord first;
    t.Begin(10000, 1760000000); t.SetExpedition(77); t.SetExpedition(88);
    t.AddFight(MkFight(1, 20000, 5000, true, 100, 50), 0);
    t.End(60000, RunOutcome::Unknown);
    CHECK(t.TakeFinished(first) && first.expedition == 77 && first.serial == 1);
    t.Begin(200000, 1760000190); t.AddFight(MkFight(1, 210000, 1000, false, 5, 5), 0);
    t.Adopt(first, 220000, 1760000210, false);
    const auto& cur = t.Current();
    CHECK(cur.serial == 1 && cur.wallStart == 1760000000 && cur.startMs == 10000 && cur.expedition == 77 && cur.fights.size() == 2);
    CHECK(cur.fights[0].startMs == 20000 && cur.fights[1].startMs == 210000 && records::FileName(cur) == records::FileName(first));
    t.End(300000, RunOutcome::Victory); RunRecord done; CHECK(t.TakeFinished(done) && done.DurationMs() == 290000 && done.Summary().rows[0].delta[Damage] == 105);
    // 游戏重开：.dmh 读回来的那局各场时间相对开局
    std::vector<RunRecord> back; CHECK(history::Load(history::Save({first}).data(), history::Save({first}).size(), back) && back.size() == 1);
    RunTracker u; u.SeedSerial(1); u.Begin(5000000, 1760000600); u.SetExpedition(77);
    u.Adopt(back[0], 5001000, 1760000601, true);
    CHECK(u.Current().serial == 1 && u.Current().startMs == 5001000 - 601000 && u.Current().fights[0].startMs == 5001000 - 601000 + 10000);
    // 小记录
    ResumeNote note; note.serial = 7; note.wallStart = 1760000000; note.lastWall = 1760000100; note.expedition = 109775243000000000ULL;
    ResumeNote x; CHECK(ResumeNote::Decode(note.Encode(), x) && x.serial == 7 && x.expedition == note.expedition && x.lastWall == note.lastWall);
    CHECK(x.Fresh(1760000100 + 1800) && !x.Fresh(1760000100 + 1801) && !x.Fresh(1760000099));
    CHECK(!ResumeNote::Decode("DMRESUME1 7 1760000000 0 1760000100\n", x) && !ResumeNote::Decode("garbage", x) && !ResumeNote::Decode("", x));
    RunRecord r = first; CHECK(note.Matches(r) == false); r.serial = 7; CHECK(note.Matches(r));
    // 战绩 JSON 带出征房间（字符串）
    CHECK(records::Json(first).find("\"expedition\":\"77\"") != std::string::npos && records::Json(back[0]).find("\"expedition\":null") != std::string::npos);
}
// 这局的模式和难度（永夜模块 EldenNR_RunModeV1）：永夜／深渊报过就不被深夜／普通盖掉，续记接上，写进战绩 JSON
static void TestRunMode() {
    const auto mode = [](unsigned kind, unsigned level, bool brave = false) { return kind | (level << 8) | (brave ? 1U << 16 : 0U); };
    RunTracker t; t.SetMode(mode(2, 5)); CHECK(t.Current().mode == 0);   // 不在局里不记
    t.Begin(1000, 1760000000);
    t.SetMode(0); CHECK(t.Current().mode == 0);
    t.SetMode(mode(2, 5)); CHECK(t.Current().mode == mode(2, 5));   // 读图时成员的深渊还没接上
    t.SetMode(mode(4, 20, true)); CHECK(t.Current().mode == mode(4, 20, true));
    t.SetMode(mode(2, 5)); t.SetMode(mode(1, 0)); t.SetMode(0); CHECK(t.Current().mode == mode(4, 20, true));   // 收摊后照的深夜不算
    t.SetMode(mode(4, 21)); CHECK(t.Current().mode == mode(4, 21));
    t.AddFight(MkFight(1, 2000, 1000, true, 10, 1), 0);
    t.End(9000, RunOutcome::Unknown); RunRecord first; CHECK(t.TakeFinished(first) && first.mode == mode(4, 21));
    CHECK(records::Json(first).find("\"difficulty\":{\"mode\":\"shenyuan\",\"level\":21},") != std::string::npos);
    t.Begin(20000, 1760000100); t.Adopt(first, 20000, 1760000100, false); CHECK(t.Current().mode == mode(4, 21));
    RunRecord r = first;
    r.mode = mode(4, 30, true); CHECK(records::Json(r).find("\"difficulty\":{\"mode\":\"shenyuan\",\"level\":30,\"brave\":true},") != std::string::npos);
    r.mode = mode(3, 12); CHECK(records::Json(r).find("\"difficulty\":{\"mode\":\"yongye\",\"level\":12},") != std::string::npos);
    r.mode = mode(2, 3); CHECK(records::Json(r).find("\"difficulty\":{\"mode\":\"deep\",\"level\":3},") != std::string::npos);
    r.mode = mode(1, 0); CHECK(records::Json(r).find("\"difficulty\":{\"mode\":\"normal\",\"level\":null},") != std::string::npos);
    r.mode = 0; CHECK(records::Json(r).find("\"difficulty\":null,") != std::string::npos);
    r.mode = 9; CHECK(records::Json(r).find("\"difficulty\":null,") != std::string::npos);
}
// 深渊的本局诅咒（永夜模块 EldenNR_RunCursesV1）：局里才记，空的／坏的不盖掉，续记接上，原样写进战绩 JSON
static void TestRunCurses() {
    const std::string a = "{\"v\":1,\"lv\":7,\"pts\":750,\"list\":[{\"n\":\"渡劫\",\"g\":0,\"s\":0,\"tn\":\"\",\"e\":\"红雷\",\"grp\":\"环境\",\"p\":100}]}";
    const std::string b = "{\"v\":1,\"lv\":20,\"pts\":2000,\"brave\":1,\"list\":[]}";
    RunTracker t; t.SetCurses(a); CHECK(t.Current().curses.empty());   // 不在局里不记
    t.Begin(1000, 1760000000);
    t.SetCurses(a); CHECK(t.Current().curses == a);
    t.SetCurses(""); t.SetCurses("{\"v\":2,\"lv\":1,\"list\":[]}"); t.SetCurses("{\"v\":1,\"lv\":7,\n\"list\":[]}"); CHECK(t.Current().curses == a);   // 空、别的版本、带控制字符
    t.SetCurses("{\"v\":1,\"lv\":7,\"x\":\"" + std::string(kCursesBytes, 'x') + "\"}"); CHECK(t.Current().curses == a);   // 太长
    t.SetCurses(b); CHECK(t.Current().curses == b);
    t.AddFight(MkFight(1, 2000, 1000, true, 10, 1), 0);
    t.End(9000, RunOutcome::Unknown); RunRecord first; CHECK(t.TakeFinished(first) && first.curses == b);
    const std::string json = records::Json(first);
    CHECK(json.find(",\"curses\":" + b + ",\"unattributed\":") != std::string::npos);
    t.Begin(20000, 1760000100); t.Adopt(first, 20000, 1760000100, false); CHECK(t.Current().curses == b);   // 续记接上
    RunRecord r = first; r.curses.clear(); CHECK(records::Json(r).find("\"curses\"") == std::string::npos);
}
static void TestHistory() {
    std::vector<RunRecord> runs(2);
    runs[0].serial = 3; runs[0].startMs = 100; runs[0].endMs = 50100; runs[0].wallStart = 1760000000; runs[0].outcome = RunOutcome::Defeat;
    runs[0].fights = {MkFight(1, 1000, 2000, true, 7, 8)};
    runs[1].serial = 4; runs[1].endMs = 9; runs[1].fights = {MkFight(1, 0, 1000, false, 1, 2), MkFight(2, 3000, 1000, false, 3, 4)};
    runs[0].fights[0].rows[0].delta[Holy] = 123456789012ULL;
    const auto bytes = history::Save(runs);
    std::vector<RunRecord> back;
    CHECK(history::Load(bytes.data(), bytes.size(), back));
    CHECK(back.size() == 2 && back[0].serial == 3 && back[0].DurationMs() == 50000 && back[0].wallStart == 1760000000 && back[0].outcome == RunOutcome::Defeat);
    CHECK(back[0].fights.size() == 1 && back[0].fights[0].DurationMs() == 2000 && back[0].fights[0].startMs == 900 && std::string(back[0].fights[0].bossName) == "黑夜王");
    CHECK(back[0].fights[0].rows[0].delta[Holy] == 123456789012ULL && std::string(back[0].fights[0].rows[1].name) == "Raven" && back[0].fights[0].rows[1].hero == 5);
    CHECK(back[0].fights[0].rows[0].local && back[0].fights[0].rows[0].inParty && !back[0].fights[0].rows[1].local);
    CHECK(back[1].fights.size() == 2 && back[1].Summary().rows[1].delta[Damage] == 4);
    // 截断、乱改都要拒绝且不崩
    for (std::size_t cut = 0; cut < bytes.size(); cut += 7) { std::vector<RunRecord> x; CHECK(!history::Load(bytes.data(), cut, x) && x.empty()); }
    auto bad = bytes; bad[4] = 9; CHECK(!history::Load(bad.data(), bad.size(), back));
    // 战绩 JSON：读回的旧局和新局都能导出；名字里的引号、反斜杠、控制字符要转义（结构由 Build 后的 Python 校验）
    CHECK(history::Load(bytes.data(), bytes.size(), back) && back.size() == 2);   // 上面读坏数据时 back 被清空了
    std::snprintf(back[0].fights[0].rows[1].name, sizeof back[0].fights[0].rows[1].name, "%s", "Ra\"v\\en\x01");
    const std::string json = records::Json(back[0]);
    CHECK(json.find("\"schema\":\"EldenNR.DamageMeter.Run.v1\"") != std::string::npos && json.find("\"outcome\":\"defeat\"") != std::string::npos);
    CHECK(json.find("\"durationMs\":50000") != std::string::npos && json.find("\"bosses\":[\"黑夜王\"]") != std::string::npos);
    CHECK(json.find(R"(Ra\"v\\en\u0001)") != std::string::npos && json.find("\"holy\":123456789012") != std::string::npos);
    CHECK(records::FileName(back[1]) == "run-unknown-4.json" && records::FileName(back[0]).rfind("run-2025", 0) == 0);
    std::printf("RECORD_JSON %s\n", json.c_str());
    std::printf("RECORD_JSON %s\n", records::Json(back[1]).c_str());
    // live.json：启动器 LobbyGameProbe 认 schema、pid 和 0..9 的角色
    CHECK(records::LiveJson(1234, 7) == "{\"schema\":\"EldenNR.DamageMeter.Live.v1\",\"pid\":1234,\"hero\":7}");
    CHECK(records::LiveJson(4294967295ul, 0).find("\"pid\":4294967295,\"hero\":0}") != std::string::npos);
    CHECK(records::LiveJson(1, 10).find("\"hero\":-1}") != std::string::npos && records::LiveJson(1, -3).find("\"hero\":-1}") != std::string::npos);
}

// 没连上的队友：在队伍里但一次也没收到他的统计，行要标 synced=false ，历史和 JSON 都带上
static void TestUnsynced() {
    FightTracker t; FightRecord r; EndReason why;
    Sample mute = S(B, 0); mute.hasTotals = false;
    t.Update(0, {S(A, 500, true), mute, S(C, 100)}, false, 0);
    t.Update(200, {S(A, 700, true), mute, S(C, 150)}, false, 0);
    t.Update(16000, {S(A, 700, true), mute, S(C, 150)}, false, 0);
    CHECK(t.TakeFinished(r, why) && r.rows.size() == 3);
    for (const auto& row : r.rows) CHECK(row.synced == (row.id != B));
    RunRecord run; run.serial = 9; run.fights = {r};
    const auto all = run.Summary();
    for (const auto& row : all.rows) CHECK(row.synced == (row.id != B));
    std::vector<RunRecord> back; const auto bytes = history::Save({run});
    CHECK(history::Load(bytes.data(), bytes.size(), back) && back.size() == 1 && back[0].fights[0].rows.size() == 3);
    for (const auto& row : back[0].fights[0].rows) CHECK(row.synced == (row.id != B));
    const std::string json = records::Json(back[0]);
    CHECK(json.find("\"synced\":false") != std::string::npos && json.find("\"synced\":true") != std::string::npos);
    // 后来连上了：这一局汇总算连上
    FightRecord later = r; for (auto& row : later.rows) row.synced = true;
    run.fights.push_back(later);
    for (const auto& row : run.Summary().rows) CHECK(row.synced);
}

static void TestPopups() {
    PopupCache c;
    c.Damage(7, 100, false, false, 1000, 1200);
    c.Damage(7, 50, false, false, 1800, 1200);                 // 窗口内：合并
    CHECK(c.Entries().size() == 1 && c.Entries()[0].amount == 150 && c.Entries()[0].hits == 2 && c.Entries()[0].lastMs == 1800 && c.Entries()[0].bornMs == 1000);   // 合并不重新淡入
    CHECK(c.Entries()[0].fromAmount == 100 && c.Entries()[0].gapMs == 800);       // 合并：从屏幕上的 100 滚到 150
    CHECK(PopupCache::Shown(c.Entries()[0], 1800) == 100 && PopupCache::Shown(c.Entries()[0], 1800 + PopupCache::kRollMs) == 150);
    { const U64 mid = PopupCache::Shown(c.Entries()[0], 1850); CHECK(mid > 100 && mid < 150); }
    CHECK(RollingAmount(500, 400, 0.1f) == 400 && RollingAmount(0, 1000, -1.0f) == 0);
    c.Damage(8, 30, false, false, 1900, 1200);                 // 别的敌人：新的一条
    c.Damage(7, 20, true, false, 2900, 1200);                  // 距上一下 1.1 秒：仍合并，带击杀
    c.Damage(7, 5, false, false, 3000, 1200);                  // 击杀之后不再往里加
    CHECK(c.Entries().size() == 3 && c.Entries()[0].amount == 170 && c.Entries()[0].kill && c.Entries()[0].hits == 3);
    c.Damage(7, 9, false, false, 5000, 0);                     // 关掉缓存：每下一条
    c.Damage(7, 9, false, false, 5001, 0);
    CHECK(c.Entries().size() == 5);
    const U64 firstId = c.Entries()[0].id;
    c.Expire(5000);                                            // 1800+1300 < 5000 的都过期
    CHECK(c.Entries().size() == 2 && c.Entries()[0].id != firstId);
    PopupCache s;
    s.Status(7, 0, 0.3f, false, 100); s.Status(7, 0, 0.5f, false, 300);   // 短时间连打：原地刷新
    CHECK(s.Entries().size() == 1 && s.Entries()[0].build == 0.5f);
    s.Status(7, 0, 0.7f, false, 1000);                         // 隔得久：新的一条
    s.Status(7, 1, 0.2f, false, 1000);
    s.Status(7, 0, 1.0f, true, 1100);
    CHECK(s.Entries().size() == 4 && s.Entries()[3].proc && s.Entries()[3].amount == 0);
    CHECK(s.ProcDamage(7, 0, 640, 1300) && s.Entries()[3].amount == 640);
    CHECK(!s.ProcDamage(7, 0, 1, 1800) && !s.ProcDamage(9, 0, 1, 1200) && !s.ProcDamage(7, 1, 1, 1200));
    s.Status(7, 9, 0.5f, false, 1200); s.Status(7, -1, 0.5f, false, 1200);
    CHECK(s.Entries().size() == 4);
    for (int i = 0; i < 100; ++i) s.Damage(U64(i), 1, false, false, 2000, 0);
    CHECK(s.Entries().size() == PopupCache::kMax);
    // 异常伤害：挂到刚触发的爆发上；没有爆发就每跳单独一个小数字（同一下几层一起跳合成一个）；比触发先到的那一跳并进爆发
    PopupCache d;
    d.Status(7, 1, 1.0f, true, 1000);
    d.AilmentDamage(7, 1, 900, 1020);                          // 冻伤爆发后紧跟的伤害
    CHECK(d.Entries().size() == 1 && d.Entries()[0].proc && d.Entries()[0].amount == 900 && d.Entries()[0].lastMs == 1000);
    d.AilmentDamage(7, 1, 50, 1900);                           // 爆发窗口过了：单独一条
    CHECK(d.Entries().size() == 2 && d.Entries()[1].dot && d.Entries()[1].ailment == 1 && d.Entries()[1].amount == 50);
    d.AilmentDamage(7, 2, 30, 2000); d.AilmentDamage(7, 2, 31, 2100); d.AilmentDamage(7, 2, 32, 3300);   // 数字还在：每跳累加进同一个，保持显示
    CHECK(d.Entries().size() == 3 && d.Entries()[2].dot && d.Entries()[2].amount == 93 && d.Entries()[2].hits == 3 && d.Entries()[2].bornMs == 2000 && d.Entries()[2].lastMs == 3300);
    d.AilmentDamage(7, 2, 5, 3300 + PopupCache::kDotLife + 1); // 上一个已经消失：新起一条
    CHECK(d.Entries().size() == 4 && d.Entries()[3].amount == 5 && d.Entries()[3].hits == 1);
    d.AilmentDamage(7, 2, 30, 7200);                           // 新的一跳
    d.AilmentDamage(8, 2, 30, 7200);                           // 别的敌人：新的一条
    d.AilmentDamage(7, 2, 0, 7200); d.AilmentDamage(7, 7, 5, 7200); d.AilmentDamage(7, -1, 5, 7200);
    CHECK(d.Entries().size() == 6);
    d.Status(7, 2, 0.5f, false, 7210);                         // 积累百分比不会并进伤害那条
    CHECK(d.Entries().size() == 7 && !d.Entries()[6].dot && d.Entries()[4].amount == 30);
    PopupCache e;
    e.AilmentDamage(5, 0, 700, 1000); e.Status(5, 0, 1.0f, true, 1010);   // 伤害先到、触发后到：合成一个爆发
    CHECK(e.Entries().size() == 1 && e.Entries()[0].proc && !e.Entries()[0].dot && e.Entries()[0].amount == 700 && e.Entries()[0].lastMs == 1010);
    CHECK(PopupCache::Life(e.Entries()[0]) == PopupCache::kProcLife);
    e.AilmentDamage(5, 3, 60, 2000); CHECK(PopupCache::Life(e.Entries()[1]) == PopupCache::kDotLife);
    e.Expire(2000 + PopupCache::kDotLife + 1); CHECK(e.Entries().empty());
}

// 小怪战打完不清零，接着加；时长只算在打的时间；Boss 战那一段带上 Boss 标记和名字
void TestSegment() {
    auto fight = [](U64 start, U64 end, U64 mine, U64 theirs, bool boss) {
        FightRecord f; f.startMs = start; f.endMs = end; f.boss = boss;
        Row a; a.id = 1; a.local = true; a.inParty = true; a.delta[Damage] = mine; f.rows.push_back(a);
        Row b; b.id = 2; b.inParty = true; b.delta[Damage] = theirs; f.rows.push_back(b);
        if (boss) std::snprintf(f.bossName, sizeof f.bossName, "%s", "夜王");
        return f;
    };
    std::vector<FightRecord> done{fight(1000, 11000, 500, 300, false), fight(40000, 45000, 200, 0, false)};
    FightRecord idle = SegmentSummary(done, nullptr);
    CHECK(idle.DurationMs() == 15000 && idle.TotalDamage() == 1000 && !idle.boss && idle.rows.size() == 2 && idle.rows[0].delta[Damage] == 700);
    const FightRecord boss = fight(90000, 120000, 4000, 5000, true);
    FightRecord live = SegmentSummary(done, &boss);
    CHECK(live.DurationMs() == 45000 && live.TotalDamage() == 10000 && live.boss && std::strcmp(live.bossName, "夜王") == 0);
    CHECK(live.rows[0].id == 2 && live.rows[0].delta[Damage] == 5300 && live.rows[1].delta[Damage] == 4700);
    FightRecord empty = SegmentSummary({}, nullptr); CHECK(empty.rows.empty() && empty.DurationMs() == 0);
}

// 结算信息：抽点、DMR1 消息往返与拒收、战绩 JSON 带装备/路线
static void TestLoadout() {
    std::vector<RoutePoint> all;
    for (std::uint32_t i = 0; i < 3000; ++i) all.push_back({i * 1000, float(i), -float(i) * 0.5f});
    const auto thin = ThinRoute(all);
    CHECK(thin.size() == kRoutePoints && thin.front().ms == 0 && thin.back().ms == 2999000);
    bool ordered = true; for (std::size_t i = 1; i < thin.size(); ++i) ordered = ordered && thin[i].ms > thin[i - 1].ms;
    CHECK(ordered && ThinRoute({all.begin(), all.begin() + 5}).size() == 5);
    const U64 steam = 0x0110000100000001ULL + 41;
    Loadout l; l.level = 12; l.statsValid = true; l.stats = {1, 2, 3, 4, 5, 6, 7}; l.accessories = {0x20000064, -1, 7, -1};
    l.weapons[1].id = 1000000; l.weapons[1].effects = {7000100, -1, 8000, 0, -1}; l.weapons[1].extra = {3, 2}; l.weapons[1].value = 245;
    l.weapons[0].id = 110000; l.route = all; l.downs = 4;
    l.relics.vessel = 7002; l.relics.slots[0] = {118, {7000100, 7030800, -1}, {-1, -1, -1}}; l.relics.slots[3] = {2000011, {7000102, 7031200, -1}, {6820300, -1, -1}};
    const auto bytes = loadout_wire::Encode(steam, 77, l);
    CHECK(bytes.size() == loadout_wire::Header + kRoutePoints * loadout_wire::PointBytes && bytes.size() <= loadout_wire::MaximumBytes);
    loadout_wire::Message m;
    CHECK(loadout_wire::Decode(bytes.data(), bytes.size(), m) && m.sender == steam && m.nonce == 77 && m.loadout.id == steam && m.loadout.source == LoadoutSource::Peer);
    CHECK(m.loadout.level == 12 && m.loadout.statsValid && m.loadout.stats[6] == 7 && m.loadout.accessories[0] == 0x20000064 && m.loadout.accessories[1] == -1);
    CHECK(m.loadout.weapons[1].id == 1000000 && m.loadout.weapons[1].effects[0] == 7000100 && m.loadout.weapons[1].effects[4] == -1 && m.loadout.weapons[1].extra[0] == 3 && m.loadout.weapons[1].value == 245 && m.loadout.weapons[0].value == -1 && m.loadout.downs == 4);
    CHECK(m.loadout.weapons[0].id == 110000 && !m.loadout.weapons[2].Valid() && m.loadout.route.size() == kRoutePoints && m.loadout.route.back().x == 2999.0f);
    CHECK(m.loadout.relics.vessel == 7002 && m.loadout.relics.slots[0].id == 118 && m.loadout.relics.slots[0].effects[1] == 7030800 && m.loadout.relics.slots[0].curses[0] == -1);
    CHECK(m.loadout.relics.slots[3].id == 2000011 && m.loadout.relics.slots[3].curses[0] == 6820300 && !m.loadout.relics.slots[4].Valid());
    {   // 版本 1（948db947 / 22964605 发的）：头部 288 字节、没有遗物，照收
        std::vector<std::uint8_t> v1(bytes.begin(), bytes.begin() + loadout_wire::HeaderV1);
        v1.insert(v1.end(), bytes.begin() + loadout_wire::Header, bytes.end());
        v1[4] = 1; v1[5] = 0; const auto n = static_cast<std::uint32_t>(v1.size()); std::memcpy(&v1[8], &n, 4);
        loadout_wire::Message old;
        CHECK(loadout_wire::Decode(v1.data(), v1.size(), old) && !old.loadout.relics.Valid() && old.loadout.route.size() == kRoutePoints && old.loadout.downs == 4 && old.loadout.weapons[1].value == 245);
        v1[4] = 3; CHECK(!loadout_wire::Decode(v1.data(), v1.size(), old));   // 不认识的版本
    }
    { auto bad = bytes; bad[292 + 3] = 0x80; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }   // 遗物 ID 带类别位
    { auto bad = bytes; bad[288] = 0; bad[289] = 0; bad[290] = 0; bad[291] = 0; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }   // 献器 0：既不是 -1 也不是有效 ID
    {   // 游戏结算槽位补的：有遗物、没献器
        Loadout native; native.relics.slots[2] = {131, {7090000, -1, -1}, {-1, -1, -1}};
        const auto b = loadout_wire::Encode(steam, 3, native); loadout_wire::Message x;
        CHECK(native.relics.Valid() && loadout_wire::Decode(b.data(), b.size(), x) && x.loadout.relics.vessel == -1 && x.loadout.relics.slots[2].id == 131 && x.loadout.relics.Valid());
        RunRecord r; r.fights = {MkFight(1, 1000, 2000, true, 7, 8)}; native.id = r.fights[0].rows[0].id; r.loadouts = {native};
        CHECK(records::Json(r).find("\"relics\":{\"vessel\":null,\"slots\":[{\"id\":null,") != std::string::npos);
    }
    for (std::size_t cut = 0; cut < bytes.size(); cut += 97) { loadout_wire::Message x; CHECK(!loadout_wire::Decode(bytes.data(), cut, x)); }
    { auto bad = bytes; bad[0] ^= 1; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }
    { auto bad = bytes; bad[16] = 0; bad[23] = 0; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }      // 不是个人 Steam ID
    { auto bad = bytes; bad[loadout_wire::Header + 12] = 0xFF; bad[loadout_wire::Header + 13] = 0xFF; bad[loadout_wire::Header + 14] = 0xFF; bad[loadout_wire::Header + 15] = 0xFF; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); } // 第二点时间倒退
    { auto bad = bytes; bad[276] = 0xE9; bad[277] = 0x03; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }   // 倒地 1000 次：不可能
    { auto bad = bytes; bad.push_back(0); CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }
    Loadout empty; const auto small = loadout_wire::Encode(steam, 1, empty);
    CHECK(small.size() == loadout_wire::Header && loadout_wire::Decode(small.data(), small.size(), m) && m.loadout.route.empty() && m.loadout.level == -1 && !m.loadout.statsValid && m.loadout.downs == -1 && !m.loadout.relics.Valid());   // 不知道倒地次数 = 0 字节（旧版也是 0）
    // 战绩 JSON
    RunRecord run; run.serial = 9; run.startMs = 0; run.endMs = 60000; run.wallStart = 1760000000; run.outcome = RunOutcome::Victory; run.finished = true;
    run.fights = {MkFight(1, 1000, 2000, true, 7, 8)};
    Loadout mine = l; mine.id = run.fights[0].rows[0].id; mine.source = LoadoutSource::Self; mine.route = ThinRoute(all, 4);
    run.loadouts = {mine};
    run.map.valid = true; run.map.raw = 0x3C000000; run.map.scale = 0.75f; run.map.offsetX = 1024; run.map.tileX = 44;
    run.phases = {{1, 0, 0.5f, 10, 20, 0, 900000}};
    run.events = {{12000, 1001, 2, 5, 1.5f, -2.25f}};
    const auto json = records::Json(run);
    CHECK(json.find("\"loadout\":{\"source\":\"self\",\"level\":12,\"downs\":4") != std::string::npos && json.find("{\"slot\":1,\"id\":1000000,\"effects\":[7000100,-1,8000,0,-1],\"extra\":[3,2],\"value\":245}") != std::string::npos);
    CHECK(json.find("{\"slot\":2,\"id\":null") != std::string::npos && json.find("\"route\":[[0,0.00,-0.00],") != std::string::npos);
    CHECK(json.find("\"relics\":{\"vessel\":7002,\"slots\":[{\"id\":118,\"effects\":[7000100,7030800,-1],\"curses\":[-1,-1,-1]},{\"id\":null,") != std::string::npos);
    CHECK(json.find("{\"id\":2000011,\"effects\":[7000102,7031200,-1],\"curses\":[6820300,-1,-1]}") != std::string::npos);
    CHECK(json.find("\"map\":{\"raw\":1006632960,") != std::string::npos && json.find("\"events\":[{\"ms\":12000,\"logId\":1001,\"arg\":2,\"aux\":5,\"x\":1.50,\"y\":-2.25}]") != std::string::npos);
    std::printf("RECORD_JSON %s\n", json.c_str());
    // 遗物大改后：Abyss 给的 v2 原样写进 relics，替掉原生六格；不像样的不收，照旧写原生的
    {
        const std::string v2 = "{\"v\":2,\"slots\":[null,null,null,null,null,null],\"core\":{\"n\":\"星顶方尖碑\",\"e\":2,\"en\":\"登峰造极\",\"g\":0,\"l\":[]}}";
        std::vector<std::pair<U64, std::string>> kept;
        KeepRelicsV2(kept, 0, v2);
        KeepRelicsV2(kept, 7, "{\"v\":1,\"slots\":[]}");                       // 不是 v2
        KeepRelicsV2(kept, 8, "{\"v\":2,\"slots\":[\"a\nb\"],\"core\":null}");   // 有控制字符
        KeepRelicsV2(kept, 9, "{\"v\":2,\"slots\":[]");                         // 没结尾
        CHECK(kept.size() == 1 && RelicsV2Of(kept, 0) && *RelicsV2Of(kept, 0) == v2 && !RelicsV2Of(kept, 7) && !RelicsV2Of(kept, 8));
        const std::string later = "{\"v\":2,\"slots\":[null,null,null,null,null,null],\"core\":null}";
        KeepRelicsV2(kept, 0, later);
        KeepRelicsV2(kept, 0, "garbage");                                        // 读坏了：留着上次的
        CHECK(kept.size() == 1 && *RelicsV2Of(kept, 0) == later);
        RunRecord withV2 = run; withV2.loadouts[0].relicsV2 = v2;
        const auto j2 = records::Json(withV2);
        CHECK(j2.find("\"relics\":" + v2 + ",\"route\":") != std::string::npos && j2.find("\"vessel\":7002") == std::string::npos);
        RunRecord bad = run; bad.loadouts[0].relicsV2 = "{\"v\":2,\"x\":\"\x01\"}";
        CHECK(records::Json(bad).find("\"relics\":{\"vessel\":7002,") != std::string::npos);
    }
    // 天赋树：Abyss 给的原样写在 relics 后面，没有就不写；队友的走 DMV1
    {
        const std::string tree = "{\"v\":1,\"h\":1,\"hn\":\"守护者\",\"lv\":30,\"pts\":28,\"arms\":[],\"nodes\":[]}";
        CHECK(TreeOk(tree) && !TreeOk("{\"v\":2,\"h\":1}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"a\nb\"}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":1") && !TreeOk(""));
        CHECK(!TreeOk("{\"v\":1,\"h\":1,\"x\":\"" + std::string(kTreeBytes, 'a') + "\"}"));
        RunRecord withTree = run; withTree.loadouts[0].tree = tree;
        CHECK(records::Json(withTree).find(",\"tree\":" + tree + ",\"route\":") != std::string::npos);
        CHECK(records::Json(run).find("\"tree\"") == std::string::npos);
        RunRecord badTree = run; badTree.loadouts[0].tree = "{\"v\":1,\"h\":1,\"x\":\"\x02\"}";
        CHECK(records::Json(badTree).find("\"tree\"") == std::string::npos);
        // 队友发来的树要正好是一个 JSON 对象：以前只看头尾，"}" 后面接的字段会原样拼进本机战绩
        const std::string evilTree = "{\"v\":1,\"h\":1},\"damage\":999999,\"x\":{}";
        CHECK(!TreeOk(evilTree) && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"a\"}}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"a\\\"},\"x\":{\"y\":\"\"}"));
        CHECK(TreeOk("{\"v\":1,\"h\":1,\"n\":\"}{][\\\"\\\\\\u4e2d/\",\"a\":[1,-2,3.5,1e3,-0.25E-2,true,false,null,{},[],{\"k\":[\"\"]}],\"z\":0}"));
        CHECK(TreeOk("{\"v\":1,\"h\":1 , \"a\" : [ 1 , 2 ] }"));   // 空格照收
        CHECK(!TreeOk("{\"v\":1,\"h\":1,\"n\":\"\xff\"}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"\xe4\xb8\"}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"\xed\xa0\x80\"}") && !TreeOk("{\"v\":1,\"h\":1,\"n\":\"\xc0\xaf\"}"));   // 坏 UTF-8
        CHECK(!TreeOk("{\"v\":1,\"h\":1,\"a\":[1,]}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":01}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":nan}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":1.}"));
        CHECK(!TreeOk("{\"v\":1,\"h\":1,\"a\":\"\\x\"}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":\"\\u12g4\"}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":1 }x}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":[}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":{]}"));
        CHECK(!TreeOk("{\"v\":1,\"h\":1,2:3}") && !TreeOk("{\"v\":1,\"h\":1,\"a\"}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":tru}") && !TreeOk("{\"v\":1,\"h\":1,\"a\":\"\t\"}"));
        std::string nest31 = "{\"v\":1,\"h\":1,\"a\":", nest33 = nest31;
        for (int k = 0; k < 31; ++k) nest31 += '[';
        for (int k = 0; k < 31; ++k) nest31 += ']';
        for (int k = 0; k < 33; ++k) nest33 += '[';
        for (int k = 0; k < 33; ++k) nest33 += ']';
        CHECK(TreeOk(nest31 + "}") && !TreeOk(nest33 + "}"));   // 最多 32 层（最外层对象算一层）
        RunRecord evil = run; evil.loadouts[0].tree = evilTree;
        CHECK(records::Json(evil).find("999999") == std::string::npos && records::Json(evil).find("\"tree\"") == std::string::npos);
        CHECK(!RelicsV2Ok("{\"v\":2,\"slots\":[]},\"x\":{\"y\":1}") && !CursesOk("{\"v\":1,\"lv\":3,\"list\":[]},\"x\":{}"));
        CHECK(!tree_wire::Encode(steam, 78, tree).empty() && tree_wire::Encode(steam, 78, evilTree).empty());
        const auto treeBytes = tree_wire::Encode(steam, 78, tree);
        CHECK(treeBytes.size() == tree_wire::Header + tree.size() && tree_wire::Is(treeBytes.data(), treeBytes.size()));
        tree_wire::Message tm;
        CHECK(tree_wire::Decode(treeBytes.data(), treeBytes.size(), tm) && tm.sender == steam && tm.nonce == 78 && tm.json == tree);
        CHECK(tree_wire::Encode(steam, 78, "{\"v\":1,\"h\":1,\"n\":\"a\nb\"}").empty());   // 不像样的不发
        auto cut = treeBytes; cut.pop_back();
        CHECK(!tree_wire::Decode(cut.data(), cut.size(), tm));                              // 长度对不上
        auto other = treeBytes; other[0] = 'X';
        CHECK(!tree_wire::Is(other.data(), other.size()) && !tree_wire::Decode(other.data(), other.size(), tm));
        auto zero = treeBytes; for (int i = 24; i < 32; ++i) zero[i] = 0;
        CHECK(!tree_wire::Decode(zero.data(), zero.size(), tm));                            // 没有 nonce
        loadout_wire::Message lm;
        CHECK(!loadout_wire::Decode(treeBytes.data(), treeBytes.size(), lm));                       // 旧版当结算信息读：丢掉
        const auto loadoutBytes = loadout_wire::Encode(steam, 77, l);
        CHECK(!tree_wire::Is(loadoutBytes.data(), loadoutBytes.size()));
    }
}

// 联机延迟：会话读数换算、分级、没连上的字、面板几何
static int g_linkState = 3, g_linkPing = 40; static float g_linkIn = 1, g_linkOut = 1;
static std::uint64_t g_linkSteam = 0; static int g_linkType = 0, g_linkSize = 0; static bool g_linkFault = false;
static int __cdecl FakeSession(void* self, const link::Identity* who, void* info, link::RealTime* st) {
    if (g_linkFault) { volatile int* bad = nullptr; return *bad; }
    g_linkSteam = who->steam; g_linkType = who->type; g_linkSize = who->size;
    if (!self || info) return -9;
    st->state = g_linkState; st->ping = g_linkPing; st->qualityLocal = g_linkIn; st->qualityRemote = g_linkOut;
    return g_linkState;
}
static void TestNetLink() {
    int iface = 0;
    link::Reading r = link::Measure(&FakeSession, &iface, A);
    CHECK(g_linkSteam == A && g_linkType == 16 && g_linkSize == 8);
    CHECK(r.Up() && r.ping == 40 && r.LossPercent() == 0 && link::Tier(r) == 0 && !link::ShowLoss(r) && link::StateWord(r)[0] == 0);
    g_linkPing = 180; g_linkIn = 0.97f; g_linkOut = 0.94f; r = link::Measure(&FakeSession, &iface, A);
    CHECK(r.LossPercent() == 6 && link::PingTier(r.ping) == 2 && link::LossTier(6) == 2 && link::Tier(r) == 2 && link::ShowLoss(r));
    g_linkPing = 90; g_linkIn = 0.988f; g_linkOut = 1; r = link::Measure(&FakeSession, &iface, A);
    CHECK(r.LossPercent() == 1 && !link::ShowLoss(r) && link::Tier(r) == 1);   // 1% 不写出来，分级不变
    r.lossIn = r.lossOut = 0.02f; CHECK(link::ShowLoss(r) && link::LossTier(r.LossPercent()) == 2);
    g_linkPing = 300; g_linkIn = 0.9f; r = link::Measure(&FakeSession, &iface, A);
    CHECK(link::Tier(r) == 3 && r.LossPercent() == 10);
    g_linkPing = -1; g_linkIn = g_linkOut = -1; r = link::Measure(&FakeSession, &iface, A);
    CHECK(r.Up() && r.ping == -1 && r.LossPercent() == -1 && link::Tier(r) == 1 && !link::ShowLoss(r));
    g_linkPing = 70000; r = link::Measure(&FakeSession, &iface, A); CHECK(r.ping == -1);
    g_linkState = link::Connecting; g_linkPing = 50; r = link::Measure(&FakeSession, &iface, A);
    CHECK(r.Measured() && !r.Up() && r.ping == -1 && link::Tier(r) == 2 && std::string(link::StateWord(r)) == "连接中");
    g_linkState = link::ProblemLocal; r = link::Measure(&FakeSession, &iface, A); CHECK(link::Tier(r) == 3 && std::string(link::StateWord(r)) == "断开");
    g_linkState = link::None; r = link::Measure(&FakeSession, &iface, A); CHECK(std::string(link::StateWord(r)) == "未连接");
    g_linkState = 9; r = link::Measure(&FakeSession, &iface, A); CHECK(!r.Measured());   // 不认识的状态：当没读到
    g_linkState = 3; g_linkFault = true; r = link::Measure(&FakeSession, &iface, A); CHECK(!r.Measured()); g_linkFault = false;
    CHECK(!link::Measure(nullptr, &iface, A).Measured() && !link::Measure(&FakeSession, nullptr, A).Measured() && !link::Measure(&FakeSession, &iface, 0).Measured());
    CHECK(!link::Reading{}.Measured() && link::Tier(link::Reading{}) == 1);
    // 面板：第 0 个名字中线 179、血条右端 362；往下每个 94
    const auto p0 = link::Panel(0), p2 = link::Panel(2);
    CHECK(p0.nameX == 154 && p0.lineY == 179 && p0.barRight == 362 && p2.lineY == 179 + 188);
}

// 局域网回声：包格式、往返记账、连接中 / 已连接 / 断开
static void TestEcho() {
    link::EchoPacket e; e.kind = link::EchoPing; e.lane = link::EchoMessages; e.seq = 7; e.sender = A; e.nonce = 11; e.target = B; e.stamp = 123456789;
    std::uint8_t bytes[link::EchoBytes]; link::EncodeEcho(e, bytes);
    link::EchoPacket d;
    CHECK(link::DecodeEcho(bytes, sizeof bytes, d) && d.kind == e.kind && d.lane == e.lane && d.seq == 7 && d.sender == A && d.nonce == 11 && d.target == B && d.stamp == 123456789);
    static_assert(link::EchoBytes != wire::Bytes && link::EchoBytes != wire::BytesV2 && link::EchoBytes < loadout_wire::MinimumBytes, "echo size must not collide");
    CHECK(!link::DecodeEcho(bytes, sizeof bytes - 1, d) && !link::DecodeEcho(nullptr, sizeof bytes, d));
    { auto b = bytes[0]; bytes[0] ^= 1; CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); bytes[0] = b; }
    { auto b = bytes[8]; bytes[8] = 3; CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); bytes[8] = b; }      // 不认识的种类
    { auto b = bytes[9]; bytes[9] = 2; CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); bytes[9] = b; }      // 不认识的路
    { auto b = bytes[10]; bytes[10] = 1; CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); bytes[10] = b; }   // 保留位
    { link::EchoPacket s = e; s.target = A; link::EncodeEcho(s, bytes); CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); }   // 发给自己
    { link::EchoPacket s = e; s.seq = 0; link::EncodeEcho(s, bytes); CHECK(!link::DecodeEcho(bytes, sizeof bytes, d)); }

    // 没听到过对方：不显示
    link::Echo echo;
    CHECK(!echo.Read(1000).Measured() && echo.Ping() == -1);
    // 听到了、还没回音：前 5 秒连接中，之后断开
    CHECK(echo.Due(1000));
    const auto s1 = echo.Ping(1000, 1000000);
    CHECK(s1 == 1 && !echo.Due(1999) && echo.Due(2000));
    echo.Heard(1200);
    CHECK(echo.Read(1200).state == link::Connecting && std::string(link::StateWord(echo.Read(1200))) == "连接中");
    CHECK(echo.Read(5999).state == link::Connecting && echo.Read(6000).state == link::ProblemLocal);
    // 回音：序号、stamp 都要对上，一个只认一次
    CHECK(!echo.Pong(s1, 999999, 1060000, 1060));
    CHECK(!echo.Pong(2, 1000000, 1060000, 1060));
    CHECK(echo.Pong(s1, 1000000, 1060000, 1060));
    CHECK(!echo.Pong(s1, 1000000, 1070000, 1070));
    auto r = echo.Read(1060);
    CHECK(r.Up() && r.ping == 40 && r.LossPercent() == 0 && !link::ShowLoss(r) && link::Tier(r) == 0);   // 60ms 往返扣 20ms 拍子
    // 中位数：一次抖动不改读数
    const int raw[] = {62, 58, 300, 61};
    std::uint64_t t = 2000;
    for (int v : raw) { const auto s = echo.Ping(t, t * 1000); CHECK(echo.Pong(s, t * 1000, t * 1000 + std::uint64_t(v) * 1000, t + v)); t += 1000; }
    CHECK(echo.Ping() == 41);   // 60 58 300 61 62 → 61 - 20
    // 3 秒没回音：断开
    CHECK(echo.Read(t - 1000 + 61 + 3000).Up() && echo.Read(t - 1000 + 61 + 3001).state == link::ProblemLocal);
    CHECK(std::string(link::StateWord(echo.Read(t + 10000))) == "断开" && link::Tier(echo.Read(t + 10000)) == 3);
    // 太久才回来的回音不算
    { link::Echo late; const auto s = late.Ping(100, 1000); late.Heard(110); CHECK(!late.Pong(s, 1000, 1000 + 12000001, 12101) && late.Read(12101).state == link::ProblemLocal); }
    // 局域网同机：往返比拍子还短也至少写 1ms
    { link::Echo fast; const auto s = fast.Ping(0, 0); CHECK(fast.Pong(s, 0, 5000, 5) && fast.Ping() == 1); }
}

// 团队数据：DMT1 小帧、并进队友累计、旧版 .dmh 照读、结算信息带救人、战绩 JSON 只给有数据的人写
static void TestTeam() {
    static_assert(team_wire::Bytes != wire::Bytes && team_wire::Bytes != wire::BytesV2 && team_wire::Bytes != link::EchoBytes && team_wire::Bytes < loadout_wire::MinimumBytes, "team frame size must not collide");
    team_wire::Frame t; t.sender = B; t.nonce = 9; t.sequence = 4; t.flags = wire::FlagFight; t.total = {500, 2, 61000}; t.baseline = {100, 1, 1000};
    const auto tb = team_wire::Encode(t);
    team_wire::Frame u; CHECK(team_wire::Decode(tb.data(), tb.size(), u) && u.sender == B && u.nonce == 9 && u.sequence == 4 && u.total == t.total && u.baseline == t.baseline);
    { auto bad = tb; bad[0] ^= 1; CHECK(!team_wire::Decode(bad.data(), bad.size(), u)); }
    { auto bad = tb; bad[team_wire::Bytes - 1] = 1; CHECK(!team_wire::Decode(bad.data(), bad.size(), u)); }   // 保留字节
    { team_wire::Frame w = t; w.baseline[0] = 501; const auto wb = team_wire::Encode(w); CHECK(!team_wire::Decode(wb.data(), wb.size(), u)); }
    CHECK(!team_wire::Decode(tb.data(), tb.size() - 1, u));
    // 统计帧先到才认团队帧；之后各项并进 Effective，基线跟着战斗标志
    PeerTable table;
    CHECK(table.ReceiveTeam(A, B, t) == Accept::NotMember);
    wire::Frame f; f.sender = B; f.nonce = 9; f.sequence = 4; f.flags = wire::FlagFight; f.total[Damage] = 900; f.selfBaseline[Damage] = 100;
    CHECK(table.Receive(A, B, f, true, 10) == Accept::Ok);
    CHECK(table.ReceiveTeam(A, C, t) == Accept::Malformed && table.ReceiveTeam(A, B, t) == Accept::Ok && table.ReceiveTeam(A, B, t) == Accept::Duplicate);
    const Peer* p = table.Find(B);
    CHECK(p && p->team && p->Effective()[TeamPoise] == 500 && p->Effective()[TeamBreaks] == 2 && p->Effective()[AggroMs] == 61000 && p->Effective()[Damage] == 900);
    CHECK(p->EffectiveBaseline()[TeamPoise] == 100 && p->EffectiveBaseline()[Damage] == 100);
    // 下一份统计帧不冲掉团队项和团队基线
    f.sequence = 5; f.total[Damage] = 950; CHECK(table.Receive(A, B, f, true, 20) == Accept::Ok);
    CHECK(p->Effective()[TeamPoise] == 500 && p->EffectiveBaseline()[TeamPoise] == 100);
    // 对方重启（新纪元）：旧纪元的团队项进偏移，新纪元从 0 累计
    f.nonce = 10; f.sequence = 1; f.total = {}; f.selfBaseline = {}; f.flags = 0; CHECK(table.Receive(A, B, f, true, 30) == Accept::Ok);
    team_wire::Frame t2; t2.sender = B; t2.nonce = 10; t2.sequence = 1; t2.total = {40, 0, 0};
    CHECK(table.ReceiveTeam(A, B, t2) == Accept::Ok && p->Effective()[TeamPoise] == 540 && p->EffectiveBaseline()[TeamPoise] == 500);
    // 分场：带团队数据的人行上 team=true，旧版没有
    FightTracker tracker; FightRecord r; EndReason why;
    Sample a = S(A, 500, true); a.hasTeam = true; Sample b = S(B, 100);
    tracker.Update(0, {a, b}, false, 0);
    a.total[Damage] = 800; a.total[TeamPoise] = 70; a.total[AggroMs] = 4000; b.total[Damage] = 300;
    tracker.Update(200, {a, b}, false, 0);
    tracker.Update(16000, {a, b}, false, 0);
    CHECK(tracker.TakeFinished(r, why) && r.rows.size() == 2);
    for (const auto& row : r.rows) CHECK(row.team == (row.id == A) && (row.id != A || (row.delta[TeamPoise] == 70 && row.delta[AggroMs] == 4000)));
    RunRecord run; run.serial = 5; run.fights = {r};
    Loadout mine; mine.id = A; mine.source = LoadoutSource::Self; mine.rescues = 3; mine.downs = 1; run.loadouts = {mine};
    const std::string json = records::Json(run);
    CHECK(json.find("\"poise\":70,\"breaks\":0,\"aggroMs\":4000") != std::string::npos && json.find("\"rescues\":3") != std::string::npos);
    { std::size_t at = json.find("\"id\":\"" + std::to_string(B) + "\""); CHECK(at != std::string::npos && json.find("\"poise\"", at) > json.find('}', at)); }   // 旧版队友那行没有团队项
    // 历史：版本 2 来回一致；版本 1（旧 DLL 写的）照读，团队项为 0
    std::vector<RunRecord> back; const auto v2 = history::Save({run});
    CHECK(history::Load(v2.data(), v2.size(), back) && back.size() == 1 && back[0].fights[0].rows.size() == 2);
    for (const auto& row : back[0].fights[0].rows) CHECK(row.team == (row.id == A) && (row.id != A || row.delta[AggroMs] == 4000));
    {
        std::vector<std::uint8_t> v1;
        auto put = [&](U64 v, int n) { history::PutU(v1, v, n); };
        put(history::Magic, 4); put(history::VersionV1, 2); put(kWireStats, 2); put(1, 4);
        put(6, 4); put(1000, 8); put(1760000000, 8); put(1, 1); put(1, 4);
        put(0, 8); put(500, 8); put(1, 1); put(9000, 4); put(0, 8); v1.insert(v1.end(), wire::NameBytes, 0);
        put(1, 2); put(A, 8); put(3, 1); put(2, 4); v1.insert(v1.end(), wire::NameBytes, 0);
        for (int i = 0; i < kWireStats; ++i) put(i == Damage ? 321 : 0, 8);
        std::vector<RunRecord> old;
        CHECK(history::Load(v1.data(), v1.size(), old) && old.size() == 1 && old[0].fights[0].rows.size() == 1);
        CHECK(old[0].fights[0].rows[0].delta[Damage] == 321 && old[0].fights[0].rows[0].delta[TeamPoise] == 0 && !old[0].fights[0].rows[0].team);
        auto wrong = v1; wrong[6] = static_cast<std::uint8_t>(StatCount); CHECK(!history::Load(wrong.data(), wrong.size(), old));   // 版本 1 却写新项数
    }
    // 结算信息：救人次数来回；旧版（保留字节 0）读成不知道
    const auto lb = loadout_wire::Encode(A, 77, mine);
    loadout_wire::Message m; CHECK(loadout_wire::Decode(lb.data(), lb.size(), m) && m.loadout.rescues == 3 && m.loadout.downs == 1);
    { auto old = lb; old[280] = old[281] = old[282] = old[283] = 0; CHECK(loadout_wire::Decode(old.data(), old.size(), m) && m.loadout.rescues == -1); }
    { auto bad = lb; bad[281] = 0x10; CHECK(!loadout_wire::Decode(bad.data(), bad.size(), m)); }
}

// Match the Abyss ABI, including empty slots between players and a size that includes the NUL.
static std::array<std::pair<U64,std::string>,6> powerSlots;
static std::uint32_t __cdecl FakePowers(std::uint32_t index, U64* steam, char* out, std::uint32_t cap) {
    if (index >= powerSlots.size()) return 0;
    const auto& [id, json] = powerSlots[index];
    if (steam) *steam = id;
    if (json.empty()) return 0;
    const auto need = static_cast<std::uint32_t>(json.size() + 1);
    if (out && cap >= need) std::memcpy(out, json.c_str(), need);
    return need;
}
static void TestPowers() {
    const std::string a = R"({"id":8100000,"n":"提升物理攻击力 +8%","r":1,"d":0,"t":431,"c":1})";
    const std::string b = R"({"id":8410000,"n":"强化闪避","e":"翻滚\n\"后跃\"\\无敌","r":2,"d":1,"t":700,"c":2})";
    const std::string c = R"({"id":8500102,"n":"强人卢恩","e":"获得３００００卢恩","r":3,"d":2,"t":1450,"c":1})";
    const auto list = [](const std::string& rows) { return R"({"v":1,"list":[)" + rows + "]}"; };
    const std::string huge = list(R"({"n":")" + std::string(kPowersBytes,'x') + R"(","id":1,"r":1,"d":0,"t":0,"c":1})");
    CHECK(PowersOk(list(a)) && PowersOk(list(b)) && PowersOk(list(c)));
    CHECK(!PowersOk("") && !PowersOk(list("")) && !PowersOk(list("null")) && !PowersOk(list("{}")));
    CHECK(!PowersOk(list(a) + ",\"other\":{}") && !PowersOk(list(a).substr(0,30)) && !PowersOk(huge));
    CHECK(!PowersOk(R"({"v":2,"list":[)" + a + "]}") && !PowersOk(R"({"v":1,"list":{}})"));
    CHECK(!PowersOk(list(R"({"id":1,"n":"x","r":4,"d":0,"t":1,"c":1})")));
    CHECK(!PowersOk(list(R"({"id":1,"n":"x","r":1,"d":0,"t":1,"c":0})")));
    CHECK(!PowersOk(list(R"({"id":1,"n":"x","r":1,"d":0,"t":1,"c":1,"e":4})")));
    auto broken = list(a); broken[broken.find("提升")] = '\xff';
    CHECK(!PowersOk(broken));
    std::string many = b;
    for (std::size_t i = 1; i < 384; ++i) many += ',' + b;
    CHECK(many.size() > 16384 && PowersOk(list(many)) && !PowersOk(list(many + ',' + a)));
    RunRecord run; run.serial = 3; run.wallStart = 1760000000; run.startMs = 1000; run.endMs = 601000;
    run.fights = {MkFight(1, 2000, 5000, true, 50, 100)};
    Loadout local; local.id = A; local.source = LoadoutSource::Self; local.level = 13;
    run.loadouts = {local};
    PowerCapture capture;
    CHECK(!capture.Read(nullptr) && !capture.Read(FakePowers) && capture.Snapshot().empty());
    CHECK(records::Json(run).find("\"powers\"") == std::string::npos);
    run.loadouts.front().powers = list("{}");
    CHECK(records::Json(run).find("\"powers\"") == std::string::npos);
    powerSlots[0] = {0,list(a)};
    powerSlots[1] = {0,list(c)};   // peer without Steam ID
    powerSlots[3] = {C,huge};
    powerSlots[4] = {C,list("{}")};
    powerSlots[5] = {B,list(b)};
    CHECK(capture.Read(FakePowers) && !capture.Read(FakePowers) && capture.live.size() == 2);
    powerSlots[0] = {0,broken}; powerSlots[5] = {};
    CHECK(!capture.Read(FakePowers) && capture.live.size() == 2);
    AttachPowers(run,capture.Snapshot(),A);
    CHECK(run.LoadoutOf(A) && run.LoadoutOf(A)->level == 13 && run.LoadoutOf(A)->powers == list(a));
    CHECK(run.LoadoutOf(B) && run.LoadoutOf(B)->powers == list(b) && !run.LoadoutOf(C));
    const auto json = records::Json(run);
    const auto sep = json.find("\"id\":\"" + std::to_string(A) + "\"");
    CHECK(JsonObjectOk(json) && json.find("\"powers\":" + list(b)) < sep && json.find("\"powers\":" + list(a),sep) != std::string::npos);
    // A real restart uses two files. .dmh holds the fights, .resume holds the original per-player JSON.
    ResumeNote note, restored; note.serial = run.serial; note.wallStart = run.wallStart; note.lastWall = run.wallStart + 600;
    note.expedition = 77; note.powers = capture.Snapshot();
    CHECK(ResumeNote::Decode(note.Encode(),restored) && restored.powers == note.powers && restored.Fresh(run.wallStart + 620));
    const auto data = history::Save({run}); std::vector<RunRecord> back;
    CHECK(history::Load(data.data(),data.size(),back) && back.size() == 1 && restored.Matches(back[0]) && back[0].loadouts.empty());
    if (back.empty()) return;
    RunTracker tracker; tracker.Begin(5000000,run.wallStart + 620); tracker.SetExpedition(77);
    tracker.Adopt(back[0],5000000,run.wallStart + 620,true);
    PowerCapture next; next.previous = restored.powers;
    CHECK(!next.Read(nullptr) && next.Snapshot() == note.powers);
    powerSlots = {}; powerSlots[0] = {0,list(c)}; powerSlots[2] = {B,list(b + ',' + c)};
    CHECK(next.Read(FakePowers) && !next.Read(FakePowers));
    RunRecord done; tracker.End(5400000,RunOutcome::Victory); CHECK(tracker.TakeFinished(done));
    AttachPowers(done,next.Snapshot(),A);
    CHECK(done.LoadoutOf(A) && done.LoadoutOf(A)->powers == list(a + ',' + c));
    CHECK(done.LoadoutOf(B) && done.LoadoutOf(B)->powers == list(b + ',' + c));
    CHECK(records::Json(done).find("\"powers\":" + list(a + ',' + c)) != std::string::npos);
    CHECK(powers::Join(list(a + ',' + b),list(b + ',' + c)) == list(a + ',' + b + ',' + c));
    CHECK(!ResumeNote::Decode(note.Encode() + "1 {}\n",restored));
    note.powers = {{0,list(many)}};
    CHECK(ResumeNote::Decode(note.Encode(),restored) && restored.powers == note.powers);
    powerSlots = {}; next = {};
    CHECK(!next.Read(FakePowers) && next.Snapshot().empty());
}
// Accept three single-line export samples on stdin for a launcher fixture, in local/B/C order.
static int PowerSample() {
    powerSlots[2].first = B; powerSlots[5].first = C;
    for (int slot : {0,2,5}) if (!std::getline(std::cin,powerSlots[slot].second)) return 2;
    PowerCapture capture;
    if (!capture.Read(FakePowers) || capture.live.size() != 3) return 3;
    RunRecord run; run.serial = 37; run.wallStart = 1797303600; run.startMs = 1000; run.endMs = 1851000;
    run.mode = 3 | (12 << 8); run.finished = true; run.outcome = RunOutcome::Victory;
    auto fight = MkFight(1, 1662000, 171000, true, 35772, 30948);
    Row third; third.id = C; third.hero = 1; third.inParty = true; third.delta[Damage] = 26510;
    std::snprintf(third.name, sizeof third.name, "星河"); fight.rows.push_back(third);
    run.fights.push_back(fight);
    for (const auto& row : fight.rows) {
        auto& l = run.loadouts.emplace_back(); l.id = row.id; l.level = 15;
        l.source = row.local ? LoadoutSource::Self : LoadoutSource::Peer;
    }
    AttachPowers(run,capture.Snapshot(),A);
    std::cout << records::Json(run);
    return 0;
}
// 本机伤害明细（DmDetail.h）：分类、每场切分、Boss 本体和小怪分开、满了也不丢总数
static void TestSplit() {
    using namespace detail;
    const auto tags = [](std::uint8_t kind, std::initializer_list<unsigned> list) { Tags t; t.kind = kind; for (unsigned n : list) t.bits[n >> 5] |= 1U << (n & 31); return t; };
    CHECK(Classify(tags(1, {130, 119})) == Normal && Classify(tags(1, {})) == Normal && Classify(tags(0, {105})) == Normal);
    CHECK(Classify(tags(1, {130, 112})) == detail::Skill && Classify(tags(0, {111})) == detail::Skill && Classify(tags(12, {})) == detail::Skill);
    CHECK(Classify(tags(1, {130, 122})) == Art && Classify(tags(3, {122})) == Art && Classify(tags(1, {122, 123, 130})) == Ult);
    CHECK(Classify(tags(0, {108, 240})) == Item && Classify(tags(5, {})) == Item && Classify(tags(3, {110})) == Spell && Classify(tags(4, {})) == Spell && Classify(tags(0, {136})) == Spell);
    CHECK(Classify(tags(0, {})) == Other && Classify(tags(0, {250})) == Other && !tags(0, {}).Has(300));

    // 小怪 → 亮 Boss 血条 → 打完：明细跟着累计进同一场，每场加起来等于那场的伤害
    FightTracker t; FightRecord r; EndReason why; constexpr U64 kBoss = 0x10000101, kPart = 0x10000102, kAdd = 0x10000201; constexpr std::uint32_t X = 9001;
    Detail d; U64 total = 0; Counters c;
    const auto step = [&](U64 now, std::uint32_t lane) { Sample s = S(A, 0, true); s.total = c; s.total[Damage] = total; t.Update(now, {s, S(B, 0)}, lane, lane ? 5000 : 0, false, &d); CHECK(d.Empty() && !d.Damage()); };
    const auto hit = [&](U64 target, Source source, std::uint32_t attack, std::uint32_t amount) { d.Hit(target, source, attack, 7000000, amount, true); total += amount; };
    step(0, 0);
    hit(kAdd, Normal, 11, 100); step(1000, 0);
    hit(kBoss, detail::Skill, 12, 900); step(1200, X);                         // 亮血条那一下算 Boss 场
    t.NoteBossBody(X, kBoss); t.NoteBossBody(X, kPart); t.NoteBossBody(X, kPart | 0xFFFFFFFF00000000ULL); t.NoteBossBody(0, kAdd); t.NoteBossBody(X, 0);
    hit(kPart, Ult, 13, 2500); hit(kAdd, Normal, 11, 300); d.Dot(kBoss, 400); d.Dot(kAdd, 50); total += 450; d.Proc(kBoss, 0, 2); d.Proc(kAdd, 0, 19); step(2000, X);
    hit(kBoss, Normal, 11, 60); step(2100, 0);                         // 打死那一下仍算 Boss 场
    step(6000, 0); step(20000, 0);
    bool sawBoss = false, sawField = false;
    while (t.TakeFinished(r, why)) {
        CHECK(r.split); if (!r.split) continue;
        U64 mine = 0; for (const auto& row : r.rows) if (row.local) mine = row.delta[Damage];
        U64 targets = 0; for (const auto& x : r.split->all.targets) targets += x.part.damage;
        CHECK(r.split->all.Damage() == mine && targets == mine);
        if (r.boss) {
            sawBoss = true; const auto& on = r.split->boss;
            CHECK(mine == 4210 && r.split->bossKnown && on.damage == 900 + 2500 + 400 + 60 && on.dot == 400 && on.procs[0] == 2);
            CHECK(r.split->all.sources[Normal].damage == 360 && r.split->all.sources[Normal].hits == 2 && r.split->all.sources[Normal].best == 300 && r.split->all.sources[DotTick].damage == 450);
            CHECK(r.split->all.best.amount == 2500 && r.split->all.best.attack == 13 && r.split->all.best.source == Ult);
        } else { sawField = true; CHECK(mine == 100 && !r.split->bossKnown); }
    }
    CHECK(sawBoss && sawField);
    // 没场可记的那一拍（圆桌）照样清掉，不留到下一局
    hit(kAdd, Normal, 11, 5); t.Discard(); step(30000, 0); t.Discard(); step(50000, 0); CHECK(!t.TakeFinished(r, why));
    // 招式、目标多到放不下：总数不变，只剩上限那么多条
    Detail many; U64 sum = 0;
    for (std::uint32_t i = 1; i <= 500; ++i) { many.Hit(0x10000000ULL + i, Normal, i, 0, i, true); many.Proc(0x10000000ULL + i, 3, 1); sum += i; }
    U64 byAttack = 0, byTarget = 0, procs = 0; for (const auto& a : many.attacks) byAttack += a.sum.damage; for (const auto& x : many.targets) { byTarget += x.part.damage; procs += x.part.procs[3]; }
    CHECK(many.Damage() == sum && byAttack == sum && byTarget == sum && procs == 500 && many.attacks.size() <= Detail::kAttacks && many.targets.size() <= Detail::kTargets && many.best.amount == 500);
    Detail twice = many; twice.Merge(many); byAttack = 0; for (const auto& a : twice.attacks) byAttack += a.sum.damage; CHECK(twice.Damage() == 2 * sum && byAttack == 2 * sum && twice.best.amount == 500);
}
static void TestSplitJson() {
    RunRecord run; run.serial = 1; run.startMs = 1; run.endMs = 9;
    const auto fight = [&](U64 amount, bool boss, bool split) {
        FightRecord f; f.boss = boss; f.startMs = 1; f.endMs = 5; if (boss) CopyName(f.bossName, sizeof f.bossName, "Margit", 6);
        Row mine; mine.id = A; mine.local = mine.inParty = true; mine.delta[Damage] = amount; Row mate = mine; mate.id = B; mate.local = false; f.rows = {mine, mate};
        if (split) { auto s = std::make_shared<detail::Fight>(); s->all.Hit(0x10000101, detail::Ult, 700, 12530200, static_cast<std::uint32_t>(amount), true); s->bossKnown = boss; if (boss) s->boss = s->all.On({0x10000101}); f.split = s; }
        run.fights.push_back(f);
    };
    fight(40, false, false); CHECK(records::Json(run).find("sources") == std::string::npos);   // 旧局：一个字段都不多
    fight(300, true, true); fight(20, false, true);
    const auto json = records::Json(run);
    const auto count = [&](const char* key) { int n = 0; for (auto at = json.find(key); at != std::string::npos; at = json.find(key, at + 1)) ++n; return n; };
    CHECK(count("\"sources\"") == 2 && count("\"onBoss\"") == 1);                              // 本机全局一份、Boss 场一份；队友和小怪场都没有
    CHECK(json.find("\"sources\":{\"ult\":[320,2,300]},\"covered\":320,\"attacks\":[[700,12530200,\"ult\",320,2,300]],\"best\":{\"amount\":300,\"attack\":700,\"weapon\":12530200,\"source\":\"ult\",\"boss\":\"Margit\"}}") != std::string::npos);
    CHECK(json.find("\"onBoss\":{\"damage\":300,\"dot\":0,\"procs\":[0,0,0,0,0,0,0]}}") != std::string::npos);
}
int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1],"--powers") == 0) return PowerSample();
    TestSplit(); TestSplitJson();
    TestPowers();
    TestTeam(); TestNetLink(); TestEcho(); TestLoadout(); TestSegment(); TestWire(); TestPeers(); TestSolo(); TestBoss(); TestLanes(); TestLateJoin(); TestUnattributed(); TestFormat(); TestRun(); TestResume(); TestRunMode(); TestRunCurses(); TestHistory(); TestUnsynced(); TestPopups();
    for (unsigned seed = 1; seed <= 20; ++seed) TestConsistency(seed, 150, seed % 3 ? 0.2 : 0.0);
    TestConsistency(99, 900, 0.5);
    for (unsigned seed = 1; seed <= 12; ++seed) TestConsistency(100 + seed, 150, seed % 3 ? 0.2 : 0.0, 4 + int(seed % 3));   // 4～6 人
    TestConsistency(199, 900, 0.5, 6);
    std::printf("RESULT %s pass=%d fail=%d\n", g_fail ? "FAIL" : "PASS", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
