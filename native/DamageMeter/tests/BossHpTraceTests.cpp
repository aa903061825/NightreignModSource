// Boss 血条血量记录（DmBossHpTrace.h）：什么时候写 BOSS_HP、写成什么样
#include "DmBossHpTrace.h"
#include <cstdio>
#include <string>
#include <vector>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::bosshp;

struct Rig {
    Tracker t;
    std::vector<std::string> lines;
    void At(unsigned slot,const Sample& s) { t.Observe(slot,s,[&](const char* text) { lines.emplace_back(text); }); }
    bool Has(std::size_t i,const char* text) const { return i < lines.size() && lines[i].find(text) != std::string::npos; }
};
// 那种精英：基础血量 10000，本机身上深渊头目补正 1.718 和一条按人数加血 1.9
static Sample Elite(std::uint64_t now) {
    Sample s;
    s.now = now; s.handle = 0xFFFFFFFF00A1B2C3ull; s.lane = 904410100;
    s.maximum = 32642; s.hp = 16321; s.bar = 32642;
    s.effects[0] = {877405,1.718f}; s.effects[1] = {7900123,1.9f};
    s.count = s.total = 2; s.product = 1.718f * 1.9f; s.effectsValid = true;
    return s;
}

static void NewBarWritesEverything() {
    Rig r; r.At(0,Elite(1000));
    CHECK(r.lines.size() == 1);
    CHECK(r.Has(0,"BOSS_HP slot=0 reason=new lane=904410100 handle=ffffffff00a1b2c3 hp=16321 max=32642 bar=32642 ratio=0.500 prod=3.2642 base~=10000 n=2 eff=877405:1.7180,7900123:1.9000"));
}
static void SettleOnceThenQuiet() {
    Rig r;
    for (std::uint64_t now = 1000; now <= 30000; now += 250) { auto s = Elite(now); s.hp = 16321 + static_cast<std::uint32_t>(now / 250); r.At(0,s); }
    CHECK(r.lines.size() == 2);
    CHECK(r.Has(1,"reason=settle"));
    CHECK(r.Has(1,"hp=16345"));   // 6000 ms 那拍：hp 变化本身不触发，只有 settle 带出来
}
static void MaxChangeWaitsForGap() {
    Rig r;
    r.At(0,Elite(1000));
    r.At(0,Elite(6000));                    // settle
    auto s = Elite(7000); s.maximum = 40000; s.effects[1].rate = 2.2f; s.product = 1.718f * 2.2f;
    r.At(0,s);                              // 离上一行才 1 秒：先攒着
    CHECK(r.lines.size() == 2);
    s.now = 7900; r.At(0,s);
    CHECK(r.lines.size() == 2);
    s.now = 8000; r.At(0,s);
    CHECK(r.lines.size() == 3);
    CHECK(r.Has(2,"reason=max"));
    CHECK(r.Has(2,"max=40000"));
    CHECK(r.Has(2,"7900123:2.2000"));
    s.now = 20000; r.At(0,s);
    CHECK(r.lines.size() == 3);
}
static void EffectChanges() {
    Rig r;
    r.At(0,Elite(1000)); r.At(0,Elite(6000));
    auto s = Elite(9000); s.effects[2] = {12541133,1.15f}; s.count = s.total = 3;
    r.At(0,s);
    CHECK(r.lines.size() == 3 && r.Has(2,"reason=eff") && r.Has(2,"12541133:1.1500"));
    s.now = 12000; r.At(0,s);
    CHECK(r.lines.size() == 3);
}
static void NewHandleAndSlotsIndependent() {
    Rig r;
    r.At(0,Elite(1000));
    auto other = Elite(1000); other.handle = 0xFFFFFFFF00D4E5F6ull;
    r.At(1,other);
    r.At(2,other);
    CHECK(r.lines.size() == 3 && r.Has(1,"slot=1 reason=new") && r.Has(2,"slot=2 reason=new"));
    auto next = Elite(2000); next.handle = 0xFFFFFFFF00AAAAAAull;
    r.At(0,next);                            // 同一格换了个敌人：立刻记，不等间隔
    CHECK(r.lines.size() == 4 && r.Has(3,"slot=0 reason=new") && r.Has(3,"handle=ffffffff00aaaaaa"));
    CHECK(r.t.Knows(0,0xFFFFFFFF00AAAAAAull) && !r.t.Knows(0,0xFFFFFFFF00A1B2C3ull) && !r.t.Knows(3,1));
}
static void IgnoresEmptyAndBadSlots() {
    Rig r;
    auto s = Elite(1000); s.handle = 0; r.At(0,s);
    s = Elite(1000); s.maximum = 0; r.At(0,s);
    r.At(3,Elite(1000));
    CHECK(r.lines.empty());
}
static void ProcessLimit() {
    Rig r;
    for (unsigned i = 0; i < 700; ++i) { auto s = Elite(1000 + i); s.handle = 0x1000 + i; r.At(i % 3,s); }
    CHECK(r.lines.size() == Tracker::kLinesPerProcess);
    CHECK(r.lines.back().rfind("BOSS_HP_LIMIT",0) == 0);
}
static void FormatEdges() {
    char line[480];
    auto s = Elite(0);
    for (std::size_t i = 0; i < kEffects; ++i) s.effects[i] = {static_cast<std::int32_t>(100 + i),1.5f};
    s.count = kEffects; s.total = kEffects + 3;
    Format(line,sizeof line,0,"new",s);
    CHECK(std::string(line).find("n=15 eff=100:1.5000,") != std::string::npos);
    CHECK(std::string(line).find("111:1.5000,+3") != std::string::npos);
    s.effectsValid = false;
    Format(line,sizeof line,0,"new",s);
    CHECK(std::string(line).find("eff=?") != std::string::npos);
    CHECK(std::string(line).find("base~=0 ") != std::string::npos);
    s.effectsValid = true; s.count = s.total = 0;
    Format(line,sizeof line,0,"new",s);
    CHECK(std::string(line).find("eff=-") != std::string::npos);
    // 缓冲区太小：截断但不越界、以 0 结尾
    char small[40]; std::memset(small,'#',sizeof small);
    s = Elite(0);
    const int n = Format(small,sizeof small,0,"new",s);
    CHECK(n == static_cast<int>(sizeof small) - 1);
    CHECK(small[sizeof small - 1] == 0);
    CHECK(Format(nullptr,0,0,"new",s) == 0);
    // 最长的一行（12 个大 ID 效果）也放得进日志的 512 字节
    s = Elite(0);
    for (std::size_t i = 0; i < kEffects; ++i) s.effects[i] = {-2000000000,123456.789f};
    s.count = kEffects; s.total = 999; s.hp = s.maximum = 99999999; s.product = 0.001f; s.bar = -99999999; s.lane = 4000000000u; s.handle = ~0ull;
    const int longest = Format(line,sizeof line,2,"settle",s);
    CHECK(longest > 0 && longest < 470);
}

static void ScaleObservation() {
    Rig normal;
    for (unsigned i=0;i<240;++i) normal.At(0,Elite(1000+250*i));
    CHECK(normal.lines.size()==2);
    CHECK(SessionSize(0x10000,0x105a0)==6 && SessionSize(20,21)==-1 && SessionSize(50,40)==-1);
    Rig multi;
    auto six=Elite(1000); six.members=6; six.SeeRate(2147418851,6.0f);
    for (unsigned i=0;i<240;++i) { six.now=1000+250*i; multi.At(0,six); }
    CHECK(multi.lines.size()==2);
    auto missing=Elite(62000); missing.members=6; multi.At(0,missing);
    CHECK(multi.Has(2,"BOSS_SCALE") && multi.Has(2,"members=6 rows=0 row=0 tier=-1"));
    Rig party; six.now=1000; party.At(0,six);
    for(unsigned i=0;i<500;++i) { six.now+=250; six.members=5+int(i%2); party.At(0,six); }
    CHECK(party.lines.size()==14 && party.t.Lines()==2);
    Rig hidden;
    auto wrong=Elite(2000); wrong.members=6;
    for(int i=0;i<15;++i) wrong.SeeRate(i,1.2f);
    wrong.SeeRate(2147418848,3.0f);
    hidden.At(0,wrong);
    CHECK(hidden.Has(1,"members=6 rows=1 row=2147418848 tier=3 rate=3.0000"));
    Rig churn;
    for(unsigned i=0;i<80;++i) { wrong.handle++; churn.At(0,wrong); }
    CHECK(churn.lines.size()==92);
    Rig capped;
    auto hit=Elite(1000); hit.maximum=hit.hp=524287; hit.bar=1846228;
    capped.At(0,hit);
    CHECK(capped.Has(1,"BOSS_SCALE") && capped.Has(1,"aboveCap=1"));
}

int main() {
    ScaleObservation();
    NewBarWritesEverything();
    SettleOnceThenQuiet();
    MaxChangeWaitsForGap();
    EffectChanges();
    NewHandleAndSlotsIndependent();
    IgnoresEmptyAndBadSlots();
    ProcessLimit();
    FormatEdges();
    std::printf("RESULT BossHpTraceTests passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
