#include "DmNightlordRead.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::nllord;
using Phase = dm::nlentry::Tracker::Phase;
constexpr unsigned kGate = 1u<<10, kFight = 1u<<11;
static Body Lord(std::size_t i = 4,U64 chr = 0x123456789abcULL) {
    Body b;
    b.index = i; b.stored = kIds[i]; b.chr = chr; b.slot = chr+8;
    b.npcOk = b.hpOk = b.storedOk = b.relOk = true;
    b.npc = 12345678; b.hp = b.maximum = 42000; b.pick = 1;
    b.enabled = b.backread = b.own = 1; b.group = 12; b.rel = {1,2,-3}; b.distance = 50;
    return b;
}

template<class Trace> struct Harness {
    dm::nlentry::Tracker entry;
    dm::nlentry::Sample s;
    Trace t;
    std::vector<Body> actors;
    std::vector<std::string> log;
    unsigned reads = 0, calls = 0, peak = 0, candidateCalls = 0, attempts = 0;
    bool reject = false;
    bool partial = false;
    U64 ns = 0;

    Harness() { s.flagsValid = true; s.mapValid = true; s.mapRaw = 0x0c000000; }
    template<class Read> void TickWith(U64 at,Read read) {
        s.now = at;
        const auto before = entry.phase;
        entry.Tick(s,[](const char*) {});
        unsigned tickCalls = 0;
        t.Tick(before,entry.phase,at,s,[&](Frame& f) { ++reads; read(f); },[&](const Body& b,U64& count) {
            ++attempts;
            if (reject) return -2; // 模拟安全检查提前返回，没有实际调用
            ++tickCalls; ++calls; ++count;
            if (b.index >= 18) ++candidateCalls;
            return b.own;
        },[&] { return ns += 17000; },[&](const char* text) { log.emplace_back(text); });
        peak = std::max(peak,tickCalls);
    }
    void Tick(U64 at) {
        TickWith(at,[&](Frame& f) {
            f.partial = partial;
            for (const auto& b : actors) f.Add(b);
        });
    }
    void End(U64 at) { s.roundtable = true; Tick(at); s.roundtable = false; }
    unsigned Count(const char* pattern) const {
        unsigned n = 0;
        for (const auto& l : log) if (l.find(pattern) != std::string::npos) ++n;
        return n;
    }
    std::size_t Bytes() const {
        std::size_t bytes = 0;
        for (const auto& line : log) bytes += line.size()+26;
        return bytes;
    }
};
using Run = Harness<Tracker>;
static void WindowAndEdges() {
    Run r;
    r.s.mapRaw = 0x3c000000; r.s.day = 1u<<20;
    for (unsigned ms = 0; ms < 5000; ms += 50) r.Tick(ms);
    CHECK(!r.reads && r.log.empty());
    r.s.mapRaw = 0x0c000000; r.Tick(5000);
    CHECK(r.t.Active() && r.reads == 1);
    r.s.day |= kGate; r.Tick(5350);
    r.s.day |= kFight; r.Tick(5550);
    r.Tick(5999); CHECK(r.reads == 1);
    for (unsigned ms = 6000; ms < 40000; ms += 50) r.Tick(ms);
    CHECK(r.Count("NL_LORD_SNAP flag=7510 lag_ms=650 bodies=0") == 1);
    CHECK(r.Count("NL_LORD_SNAP flag=7511 lag_ms=450 bodies=0") == 1);
    CHECK(!r.t.Active() && r.reads == 16 && r.log.size() == 3);
    CHECK(r.Count("end=7511+15s window_ms=15550 probes=16 last_ms=15000 min_gap_ms=1000 cpu_us=272 max_us=17 lines=3 dropped=0 partial=0") == 1);
    r.End(40000);
    CHECK(r.log.size() == 3);
    r.Tick(42000); r.End(42500); // 开窗时已全置
    CHECK(r.reads == 17 && r.Count("NL_LORD_SNAP ") == 4 && r.Count("end=NL_END") == 1);
    r.s.day = 0; r.Tick(50000);
    r.s.day = kGate; r.Tick(50100); r.End(50150);
    CHECK(r.Count("flag=7510 lag_ms=-100 bodies=0") == 1 && r.reads == 18);
    r.s.day = 0; r.Tick(52000); r.Tick(52000 + dm::nlentry::kWindowMs);
    CHECK(!r.t.Active() && r.reads == 19 && r.Count("end=NL_END") == 3);
    r.End(1300000);
    r.actors = {Lord()}; r.Tick(1301000);
    r.actors.clear(); r.partial = true; r.Tick(1302000);
    r.s.day = kGate; r.Tick(1302050); r.End(1302100);
    CHECK(r.Count("flag=7510 lag_ms=-50 bodies=0 idle=0 picked=0 ready=0 partial=1") == 1);
    r.partial = false; r.s.day = 0; r.Tick(1400000);
    r.s.day = kFight; r.Tick(1400000 + dm::nlentry::kWindowMs);
    CHECK(r.Count("flag=7511 lag_ms=-1200000 bodies=0") == 1 && !r.t.Active());
}
static void DownAndChanges() {
    Run r;
    r.actors = {Lord()};
    auto& b = r.actors[0];
    r.Tick(0);
    CHECK(r.log.front() == "NL_LORD why=new id=19000800 chr=123456789abc pick=1 n=1 npc=12345678 hp=42000/42000 en=1 br=1 own=1 grp=12 rel=1.0,2.0,-3.0 dist=50.0");
    b.distance += 10; b.rel.x = 3; r.Tick(1000);
    CHECK(r.log.size() == 1);
    b.hp = 0; b.maximum = 0; r.Tick(2000);
    b.hp = 1; r.Tick(3000);
    b.maximum = 10; b.hp = 20; r.Tick(4000);
    CHECK(r.Count(" hp=0/0 ") && r.Count(" hp=1/0 ") && r.Count(" hp=20/10 ") && !r.Count("DOWN_EARLY"));
    b.hp = 0; b.hpOk = false; r.Tick(5000);
    b.hpOk = true; r.s.flagsValid = false; r.Tick(6000);
    CHECK(r.Count(" hp=? ") == 1 && !r.Count("DOWN_EARLY"));
    r.s.flagsValid = true; r.Tick(7000); r.Tick(8000);
    CHECK(r.Count("NL_LORD_DOWN_EARLY why=pre7510 id=19000800 chr=123456789abc pick=1 n=1 npc=12345678 hp=0/10 en=1 br=1 own=1 grp=12 rel=3.0,2.0,-3.0 dist=60.0 alive=1") == 1);
    b.hp = 1; r.Tick(9000); b.hp = 0; r.Tick(10000);
    b.enabled = 0; r.Tick(11000); b.backread = 0; r.Tick(12000);
    b.own = 0; r.Tick(13000); b.group = 3; r.Tick(14000);
    CHECK(r.Count("DOWN_EARLY") == 1 && r.Count("why=state") == 11);
    r.actors.clear(); r.partial = true; r.Tick(15000);
    CHECK(!r.Count("why=gone"));
    r.partial = false; r.Tick(16000); r.Tick(17000);
    CHECK(r.Count("why=gone id=19000800") == 1);
    r.End(17250); CHECK(r.Count("partial=1") == 1);
    r.actors = {Lord()}; r.actors.front().hp = 0; r.Tick(20000);
    CHECK(r.Count("DOWN_EARLY") == 2 && r.Count(" alive=0") == 1); // 新窗口重新允许，活过的记录也已清
    r.s.day = kGate; r.Tick(20200); r.s.day = 0;
    r.actors.push_back(Lord(5,0x98765)); r.actors.back().hp = 0; r.Tick(21000);
    r.s.day = kGate; r.Tick(22000);
    CHECK(r.Count("DOWN_EARLY") == 2 && r.Count("flag=7510") == 1 && r.Count("why=7510") == 2);
}
static void DuplicatesAndIdle() {
    Run r;
    auto a = Lord(18,0x10000), b = Lord(18,0x20000);
    a.enabled = b.enabled = 0; a.pick = 0; a.hp = 0;
    r.actors = {a,b}; r.Tick(1);
    CHECK(r.log.size() == 2 && r.Count(" n=2 ") == 2 && !r.Count("DOWN_EARLY"));
    r.actors[0].pick = -1; r.Tick(1001);
    CHECK(!r.Count("DOWN_EARLY"));
    r.actors[0].pick = 1; r.actors[1].pick = 0; r.Tick(2001);
    CHECK(!r.Count("DOWN_EARLY")); // 同 ID 的另一只活着，不能给本体 10000 算 alive
    r.actors[0].enabled = 1; r.Tick(3001);
    CHECK(r.Count("DOWN_EARLY") == 1 && r.Count(" chr=10000 pick=1 n=2 ") == 3 && r.Count(" alive=0") == 1);
    r.actors.erase(r.actors.begin()); r.Tick(4001);
    CHECK(r.Count("why=gone id=19018000 chr=10000") == 1 && r.Count("chr=20000 pick=0 n=1") == 1);

    Run idle;
    for (std::size_t i = 18; i < kIds.size(); ++i) {
        auto x = Lord(i,0x100000+i*16); x.enabled = 0; idle.actors.push_back(x);
    }
    idle.Tick(0); idle.Tick(1000);
    CHECK(idle.log.size() == 1 && idle.Count("NL_LORD_IDLE idle=144 picked=144 ready=144 full=144 zero=0 other=0") == 1 && !idle.attempts);
    idle.actors[0].hp = 100; idle.actors[1].enabled = 1;
    idle.actors[2].hp = 0; idle.actors[3].maximum = 0;
    idle.Tick(2000); idle.Tick(3000);
    CHECK(idle.Count("why=state") == 4 && idle.Count("DOWN_EARLY") == 1 && idle.Count("idle=140") == 1);
    CHECK(idle.Count(" alive=1") == 1);
    idle.actors[0].hp = 42000; idle.actors[1].enabled = 0; idle.Tick(4000);
    CHECK(idle.Count("why=state") == 6 && idle.Count("idle=142") == 1);
    idle.s.day = kGate|kFight; idle.Tick(5000);
    CHECK(idle.Count("bodies=144 idle=142") == 2 && idle.Count("why=7510") == 2 && idle.Count("why=7511") == 2);
}
static void Caps() {
    Run r;
    for (unsigned i = 0; i < Frame::kCapacity; ++i) {
        auto b = Lord(i%kIds.size(),0x10000+i*16);
        if (i >= kIds.size()) b.pick = 0;
        r.actors.push_back(b);
    }
    r.Tick(0);
    for (auto& b : r.actors) b.hp = 0;
    r.Tick(1000); r.Tick(2000);
    r.s.day = kGate|kFight; r.Tick(3000); r.End(3050);
    CHECK(r.Count("DOWN_EARLY") == kIds.size() && r.Count("why=7510") == Frame::kCapacity && r.Count("why=7511") == Frame::kCapacity);
    CHECK(r.log.size() == Tracker::kMaxLines && r.Count("lines=997 dropped=192") == 1);
    CHECK(r.peak == Tracker::kControlLimit && r.calls == 4*Tracker::kControlLimit && r.attempts == r.calls);
    CHECK(r.Count(" controls=32 max_controls=8") == 1); // 同拍两份快照共享 8 次预算
    Frame f;
    for (const auto& b : r.actors) f.Add(b);
    f.Add(Lord()); CHECK(f.partial && f.count == Frame::kCapacity);
}
static void Typical() {
    Run r;
    r.actors.push_back(Lord());
    for (std::size_t i = 18; i < kIds.size(); ++i) {
        auto x = Lord(i,0x100000+i*16); x.enabled = 0; r.actors.push_back(x);
    }
    for (unsigned ms = 0; ms <= 120000; ms += 50) {
        if (ms == 95000) r.s.day = kGate;
        if (ms == 105000) r.s.day |= kFight;
        if (ms > 105000 && ms%1000 == 0) r.actors[0].hp -= 100;
        r.Tick(ms);
    }
    std::size_t bytes = 0;
    for (const auto& line : r.log) {
        bytes += line.size()+26; // 10-digit tick, space, hh:mm:ss.mmm, space, CRLF
        if (line.find("why=state") == std::string::npos) std::printf("EXAMPLE %s\n",line.c_str());
    }
    std::printf("INFO typical probes=%u lines=%zu bytes=%zu\n",r.reads,r.log.size(),bytes);
    CHECK(r.reads == 120 && r.log.size() == 21 && bytes < 6144);
}

// Construct bytes independently of the reader: registered descriptors, group array,
// tree nodes -> 16-byte slots, ChrIns, state, module registry, HP and transform.
template<std::size_t N> struct alignas(16) Block {
    unsigned char bytes[N]{};
    U64 Addr(std::size_t off = 0) const { return reinterpret_cast<U64>(bytes+off); }
    template<class T> void Put(std::size_t off,T value) { std::memcpy(bytes+off,&value,sizeof value); }
};
constexpr U64 base = 0x140000000ULL;
struct Actor : Block<0x500> {
    void Init(unsigned id,int hp,int maximum) {
        Put(0,base+0x2C18120); Put(0x214,id); Put(0x70,43210000u);
        Put(0x18,Addr(0x220)); Put(0x22a,0x81); Put(0x1f6,0x60); Put(0x7c,11u<<11);
        Put(0x1b8,Addr(0x240)); Put(0x240,Addr(0x300)); Put(0x440,hp); Put(0x444,maximum);
        Put(0x2a8,Addr(0x450));
        Put(0x80,dm::bossbody::Vec{200,5,-3}); Put(0x4c0,dm::bossbody::Vec{201,9,7});
    }
};
struct Set : Block<0x60> {
    Block<48> head;
    std::vector<Block<48>> nodes;
    std::vector<Block<16>> slots;
    explicit Set(unsigned n) : nodes(n),slots(n) {
        Put(0x30,head.Addr()); head.Put(0x19,1); head.Put(8,head.Addr());
        Put(0x10,n); Put(0x18,slots.front().Addr());
    }
    U64 Tree(unsigned start,unsigned end) {
        if (start == end) return head.Addr();
        const unsigned i = start + (end-start)/2;
        nodes[i].Put(0,Tree(start,i)); nodes[i].Put(0x10,Tree(i+1,end));
        nodes[i].Put(0x20,kIds[i]); nodes[i].Put(0x28,slots[i].Addr());
        return nodes[i].Addr();
    }
};
static void MemoryLayout() {
    Block<0x17500> world;
    Set a(3), b(1);
    Actor x,y,z,me;
    x.Init(kIds[0],0,100); y.Init(kIds[0],250,0); z.Init(kIds[0],106,50);
    me.Init(10000,1,1); me.Put(0x4c0,dm::bossbody::Vec{204,9,11});
    world.Put(0x16438,2); world.Put(0x16440,a.Addr()); world.Put(0x16458,b.Addr());
    world.Put(0x170b8,b.Addr()); world.Put(0x170c0,a.Addr()); // 与注册顺序相反
    a.slots[0].Put(0,x.Addr()); a.slots[1].Put(0,y.Addr()); b.slots[0].Put(0,z.Addr());
    a.head.Put(8,a.Tree(0,1)); b.head.Put(8,b.Tree(0,1));
    a.nodes[0].Put(0x28,a.slots[1].Addr());  // 在先注册的集合内，树选槽 1，槽 0 也是同号
    Frame f;
    const auto read = [&] {
        f.Clear();
        Reader(f,base).Run(world.Addr(),me.Addr());
    };
    read();
    CHECK(!f.partial && f.count == 3 && f.copies[0] == 3);
    const auto& winner = f.bodies[0];
    CHECK(winner.pick == 1 && winner.chr == y.Addr() && winner.hpOk && winner.hp == 250 && !winner.maximum);
    CHECK(winner.enabled == 1 && winner.backread == 1 && winner.own == -1 && winner.group == 11 && winner.npc == 43210000u);
    CHECK(winner.slot == a.slots[1].Addr()); // 读完没有问控制权，留下准确的槽供延迟复核
    CHECK(winner.relOk && winner.rel.x == 1 && winner.rel.y == 4 && winner.rel.z == 10 && winner.distance == 5);
    CHECK(f.bodies[1].pick == 0 && f.bodies[1].chr == x.Addr() && !f.bodies[1].Down());
    CHECK(f.bodies[2].pick == 0 && f.bodies[2].hp == 106 && f.bodies[2].maximum == 50);
    a.nodes[0].Put(0x28,a.slots[2].Addr()); read(); // 空槽继续查后面的集合
    CHECK(f.bodies[0].chr == z.Addr() && f.bodies[0].pick == 1);
    z.Put(0x214,99u); z.Put(0x440,0); z.Put(0x1f6,0x20); z.Put(0x22a,0x80); read();
    CHECK(f.bodies[0].stored == 99 && f.bodies[0].Down() && f.bodies[0].enabled == 0 && f.bodies[0].backread == 0);
    z.Put(0x214,kIds[0]); a.Put(0x30,0ULL); read(); // 前一集合损坏，不擅自判下一个胜出
    CHECK(f.partial && f.count == 3 && f.bodies[2].pick == -1 && !f.bodies[2].Down());
    world.Put(0x16438,0); read();
    CHECK(!f.partial && f.count == 3 && !f.bodies[0].pick);
    world.Put(0x16438,134); read(); CHECK(f.partial && !f.count);
}
static void ReadCost() {
    Block<0x17500> world;
    std::vector<Actor> actors(4096);
    Set set(4096);
    world.Put(0x16438,1); world.Put(0x16440,set.Addr()); world.Put(0x170b8,set.Addr());
    for (unsigned i = 0; i < actors.size(); ++i) {
        actors[i].Init(i < kIds.size() ? kIds[i] : 1000000u+i,100,100);
        set.slots[i].Put(0,actors[i].Addr());
    }
    set.head.Put(8,set.Tree(0,unsigned(kIds.size())));
    Frame f;
    const auto read = [&] { f.Clear(); Reader(f,base).Run(world.Addr(),actors.back().Addr()); };
    read();
    CHECK(f.count == kIds.size() && !f.partial);
    for (unsigned i = 0; i < kIds.size(); ++i)
        CHECK(f.bodies[i].pick == 1 && f.bodies[i].index == i && f.bodies[i].stored == kIds[i] && f.bodies[i].chr == actors[i].Addr());
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    for (unsigned i = 0; i < 500; ++i) read();
    const auto us = std::chrono::duration<double,std::micro>(Clock::now()-start).count();
    CHECK(f.count == kIds.size() && !f.partial);
    std::printf("INFO synthetic read: 4096 slots, 162 nodes, 162 bodies, no control, 500 probes mean=%.2f us\n",us/500);
}
static void Preload() {
    Block<0x17500> world;
    std::vector<Actor> actors(kIds.size());
    Set set{unsigned(kIds.size())};
    world.Put(0x16438,1); world.Put(0x16440,set.Addr()); world.Put(0x170b8,set.Addr());
    for (unsigned i = 0; i < actors.size(); ++i) {
        if (i != 4 && i < 18) continue;
        actors[i].Init(kIds[i],i == 4 ? 100 : 0,100);
        if (i >= 18) actors[i].Put(0x22a,0);
        set.slots[i].Put(0,actors[i].Addr());
    }
    set.head.Put(8,set.Tree(0,unsigned(kIds.size())));
    Run r;
    for (unsigned ms = 0; ms <= 120000; ms += 50) {
        if (ms == 95000) r.s.day = kGate;
        if (ms == 105000) r.s.day |= kFight;
        r.TickWith(ms,[&](Frame& f) { Reader(f,base).Run(world.Addr(),0); });
    }
    CHECK(r.reads == 120 && r.log.size() == 7 && r.Bytes() <= 6144);
    CHECK(r.Count("bodies=145 idle=144") == 2 && r.Count("full=0 zero=144 other=0") == 3);
    CHECK(!r.Count("DOWN_EARLY") && !r.Count("id=19018") && !r.candidateCalls);
    CHECK(r.peak == 1 && r.attempts == 120 && r.Count(" controls=120 max_controls=1") == 1);
    std::printf("INFO preload real IDs: probes=%u lines=%zu bytes=%zu down=%u controls=%u peak=%u candidate_controls=%u\n",
        r.reads,r.log.size(),r.Bytes(),r.Count("DOWN_EARLY"),r.calls,r.peak,r.candidateCalls);
}

// 实际名单只有 144 个连战候选。只给本测试的纯逻辑实例补 20 个互异键，避免误测成重号。
inline constexpr auto stressIds = [] {
    std::array<std::uint32_t,kIds.size()+20> ids{};
    std::copy(kIds.begin(),kIds.end(),ids.begin());
    for (unsigned j = 0; j < 20; ++j) ids[kIds.size()+j] = 19018975+j;
    return ids;
}();
static void Pessimistic() {
    Harness<TrackerFor<stressIds>> r;
    r.actors.push_back(Lord());
    for (std::size_t i = 18; i < stressIds.size(); ++i) {
        auto b = Lord(18,0x500000+i*16);
        b.index = i; b.stored = stressIds[i]; b.enabled = 0; b.hp = 0;
        if (i >= kIds.size()) { b.maximum = 0; b.hp = int(i%2); } // 含 0/0 和 1/0
        r.actors.push_back(b);
    }
    for (unsigned ms = 0; ms <= 120000; ms += 50) {
        if (ms == 95000) r.s.day = kGate;
        if (ms == 105000) r.s.day |= kFight;
        r.Tick(ms);
    }
    CHECK(r.reads == 120 && r.log.size() == 7 && r.Bytes() <= 6144);
    CHECK(r.Count("flag=7510 lag_ms=0 bodies=165 idle=164") == 1 && r.Count("flag=7511 lag_ms=0 bodies=165 idle=164") == 1);
    CHECK(r.Count("full=0 zero=144 other=20") == 3 && !r.Count("DOWN_EARLY") && !r.Count("id=19018"));
    CHECK(!r.candidateCalls && r.peak <= Tracker::kControlLimit && r.calls == 120 && r.attempts == r.calls);
    CHECK(r.Count(" controls=120 max_controls=1") == 1);
    for (const auto& line : r.log) std::printf("PRELOAD %s\n",line.c_str());
    std::printf("INFO preload 144+20: probes=%u lines=%zu bytes=%zu down=%u controls=%u peak=%u candidate_controls=%u\n",
        r.reads,r.log.size(),r.Bytes(),r.Count("DOWN_EARLY"),r.calls,r.peak,r.candidateCalls);
}
static void LifeAndBaseline() {
    Run r;
    auto a = Lord(18,0x11000);
    a.enabled = 0; a.hp = 333;
    r.actors = {a}; r.Tick(0);
    CHECK(r.Count("full=0 zero=0 other=1") && r.attempts == 0);
    r.actors[0].hp = 0; r.Tick(1000); r.Tick(2000);
    CHECK(r.Count("NL_LORD_DOWN_EARLY why=pre7510 id=19018000 chr=11000") == 1 && r.Count(" alive=1") == 1);
    CHECK(r.Count("why=state") == 1 && r.Count(" hp=0/42000") == 2);
    std::printf("EXAMPLE %s\n",r.log[1].c_str());
    r.End(2100);
    r.Tick(4000); r.Tick(5000); // 新窗口，同一个地址，初始值现在为零
    CHECK(r.Count("DOWN_EARLY") == 1 && r.Count("full=0 zero=1 other=0") == 1);
    r.actors[0].hp = 50; r.Tick(6000);
    r.actors.clear(); r.Tick(7000);
    auto replacement = a; replacement.chr = 0x22000; replacement.hp = 0;
    r.actors = {replacement}; r.Tick(8000); r.Tick(9000);
    CHECK(r.Count("why=new id=19018000 chr=22000") == 1 && r.Count("DOWN_EARLY") == 1);
    a.hp = 0; r.actors = {a}; r.Tick(10000);
    CHECK(r.Count("DOWN_EARLY") == 2 && r.Count(" alive=1") == 2);
    r.End(10100);
    r.actors = {a}; r.Tick(12000);
    r.actors[0].pick = 0; r.Tick(13000);
    r.actors[0].pick = 1; r.actors[0].stored = 1; r.Tick(14000);
    CHECK(r.Count("stored=1") == 1 && r.Count("pick=0 n=1") == 1);
    r.actors[0] = a; r.actors[0].maximum = 0; r.Tick(15000);
    CHECK(r.Count(" hp=0/0") == 1 && r.Count("DOWN_EARLY") == 2);
}
static void ControlPriority() {
    Run r;
    for (unsigned i = 0; i < 18; ++i) r.actors.push_back(Lord(i,0x20000+16*i));
    r.actors.push_back(Lord(18,0x70000));
    auto& x = r.actors.back(); x.enabled = 0;
    r.Tick(0);
    x.hp = 0; r.Tick(1000);
    CHECK(r.peak == Tracker::kControlLimit && r.candidateCalls == 1);
    CHECK(r.Count("hp=0/42000 en=0 br=1 own=1") == 2 && r.Count(" alive=1") == 1);
    r.Tick(2000); r.End(2100);
    CHECK(r.Count("why=state") == 1); // 预算满导致的未知归属不应冒充状态改变
    Run guarded;
    guarded.actors = {Lord()}; guarded.reject = true; guarded.Tick(0);
    guarded.s.day = kGate; guarded.Tick(500); guarded.End(550);
    CHECK(guarded.attempts == 1 && guarded.calls == 0 && guarded.Count(" own=-2") == 2);
    CHECK(guarded.Count(" controls=0 max_controls=0") == 1);
}
int main() {
    Preload(); Pessimistic(); LifeAndBaseline(); ControlPriority();
    WindowAndEdges(); DownAndChanges(); DuplicatesAndIdle(); Caps(); Typical();
    MemoryLayout(); ReadCost();
    std::printf("RESULT passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
