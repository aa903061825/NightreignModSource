// Boss 本体状态记录（DmBossBodyTrace.h／DmBossBodyRead.h）：什么时候写 BOSS_BODY／BOSS_POS、写成什么样、读法和开销
#include "DmBossBodyRead.h"
#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::bossbody;
using dm::U64;

struct Rig {
    Tracker t;
    std::vector<std::string> lines;
    void At(unsigned slot,const Sample& s) { t.Observe(slot,s,[&](const char* text) { lines.emplace_back(text); }); }
    bool Has(std::size_t i,const char* text) const { return i < lines.size() && lines[i].find(text) != std::string::npos; }
    std::size_t Count(const char* text) const { std::size_t n = 0; for (const auto& l : lines) if (l.find(text) != std::string::npos) ++n; return n; }
};
static Sample Adel(std::uint64_t now) {
    Sample s;
    s.now = now; s.handle = 0xFFFFFFFF15A0001Bull; s.lane = 907510000; s.hp = 40000; s.maximum = 52000;
    s.keyLo = 0x0001234A; s.keyHi = 5u << 11; s.own = 1; s.session = 3; s.localGroup = 5; s.ai = 1; s.manipulator = 0x2C09558;
    s.posValid = s.placeValid = s.meValid = true;
    s.pos = {101.25f,-20.5f,330.f}; s.place = {100.f,-20.f,300.f}; s.me = {104.25f,-20.5f,334.f};
    s.flagsValid = true; s.f1f0[9] = 1; s.f540[0x13] = 1;
    return s;
}
static Sample Field(std::uint64_t now) { Sample s = Adel(now); s.lane = 904640100; s.handle = 0xFFFFFFFF15A00077ull; return s; }

static void NewWritesFullLine() {
    Rig r; r.At(0,Adel(1000));
    CHECK(r.lines.size() == 1);
    CHECK(r.Has(0,"BOSS_BODY slot=0 why=new lane=907510000 handle=ffffffff15a0001b key=0001234a:00002800 grp=5/5 sess=3 own=1 ai=1 man=2c09558 hp=40000/52000 "
                   "pos=101.2,-20.5,330.0 at=100.0,-20.0,300.0 rel=1.2,-0.5,30.0 me=104.2,-20.5,334.0 dist=5.0 f1f0=00000000000000000001000000000000 "
                   "f540=0000000000000000000000000000000000000001000000000000000000000000"));
}
static void UnreadableShowsQuestionMarks() {
    Sample s; s.now = 1; s.handle = 0xFFFFFFFF00000001ull; s.lane = 1;
    Rig r; r.At(1,s);
    CHECK(r.Has(0,"key=? grp=-1/-1 sess=-1 own=-1 ai=-1 man=? hp=0/0 pos=? at=? rel=? me=? dist=? f1f0=? f540=?"));
    s.manipulator = 0; s.posValid = true; s.pos = {NAN,0,0}; s.now = 2000; s.handle = 2;
    r.At(1,s);
    CHECK(r.Has(1,"man=0 ") && r.Has(1,"pos=? "));
}
static void LongestLineFits() {
    Sample s = Adel(1);
    s.handle = ~0ull; s.lane = 4294967295u; s.hp = s.maximum = 4294967295u; s.keyLo = s.keyHi = 0xFFFFFFFEu;
    s.own = -2; s.ai = -1; s.session = -2147483647; s.localGroup = -2147483647; s.manipulator = 0x7FFFFFFF;
    s.pos = s.me = {-999999.9f,-999999.9f,-999999.9f}; s.place = {999999.9f,999999.9f,999999.9f};
    char line[500]{};
    const int n = Format(line,sizeof line,2,"flags",s);
    std::printf("INFO longest BOSS_BODY = %d bytes\n",n);
    CHECK(n > 0 && n < 480);   // 日志一行 512 字节，前面还有时间戳
    CHECK(std::string(line).size() == static_cast<std::size_t>(n) && std::string(line).rfind("f540=",std::string::npos) != std::string::npos);
    CHECK(std::string(line).substr(std::string(line).size() - 4) == "0000");   // f540 没被截断
    char pos[200]{};
    const int m = FormatPos(pos,sizeof pos,2,s);
    std::printf("INFO longest BOSS_POS = %d bytes\n",m);
    CHECK(m > 0 && m < 160);
    s = Adel(1);
    std::printf("INFO typical BOSS_BODY = %d bytes, BOSS_POS = %d bytes\n",Format(line,sizeof line,0,"new",s),FormatPos(pos,sizeof pos,0,s));
}
static void NightlordCadence() {
    Rig r;
    for (std::uint64_t ms = 1000; ms <= 21000; ms += 1000) r.At(0,Adel(ms));   // 21 拍，什么都不变
    CHECK(r.Count("BOSS_BODY ") == 1);
    CHECK(r.Count("BOSS_POS ") == 10);                                      // 3,5,...,21 秒
    CHECK(r.Has(1,"BOSS_POS slot=0 lane=907510000 own=1 ai=1 hp=40000 rel=1.2,-0.5,30.0 dist=5.0"));
}
static void FieldBossCadence() {
    Rig r;
    for (std::uint64_t ms = 1000; ms <= 61000; ms += 1000) r.At(0,Field(ms));
    CHECK(r.Count("BOSS_BODY ") == 1 && r.Count("BOSS_POS ") == 6);
}
static void StateChangeIsImmediate() {
    Rig r; r.At(0,Adel(1000));
    auto s = Adel(2000); s.own = 0; r.At(0,s);
    CHECK(r.lines.size() == 2 && r.Has(1,"why=state") && r.Has(1,"own=0"));
    s = Adel(2500); s.own = 0; s.ai = 0; r.At(0,s);           // 0.5 秒内又变：等到下一拍
    CHECK(r.lines.size() == 2);
    s.now = 3000; r.At(0,s);
    CHECK(r.lines.size() == 3 && r.Has(2,"why=state") && r.Has(2,"ai=0"));
    s.now = 4000; s.keyHi ^= 1u << 11; r.At(0,s);              // 同步键换组
    CHECK(r.lines.size() == 4 && r.Has(3,"grp=4/5"));
}
static void FlagFlickerIsThrottled() {
    Rig night, field;
    for (std::uint64_t ms = 1000; ms <= 61000; ms += 1000) {
        auto a = Adel(ms); a.f540[0] = static_cast<std::uint8_t>(ms / 1000); night.At(0,a);
        auto f = Field(ms); f.f540[0] = static_cast<std::uint8_t>(ms / 1000); field.At(0,f);
    }
    CHECK(night.Count("why=flags") == 12);                    // 每 5 秒
    CHECK(field.Count("why=flags") == 2);                     // 每 30 秒
    // 标志行也算位置：夜王每 2 秒的短行里，刚写过整行的那拍不再写
    CHECK(night.Count("BOSS_POS ") < 30);
}
static void PerBarLimit() {
    Rig r;
    for (std::uint64_t i = 0; i < 400; ++i) { auto s = Adel(1000 + i*1000); s.own = static_cast<int>(i & 1); r.At(0,s); }
    CHECK(r.Count("BOSS_BODY ") == Tracker::kNightlordFull - 1);
    CHECK(r.Count("BOSS_BODY_LIMIT slot=0") == 1);
    CHECK(r.Count("BOSS_POS ") > 40);                          // 整行用完后照样每 2 秒一行位置
    auto next = Field(500000); r.At(0,next);                   // 换一条血条又能记
    CHECK(r.lines.back().find("why=new") != std::string::npos);
}
static void SlotsAreIndependent() {
    Rig r; r.At(0,Adel(1000)); r.At(1,Field(1000)); r.At(2,Adel(1000)); r.At(3,Adel(1000));
    CHECK(r.lines.size() == 3 && r.t.Knows(1,Field(0).handle) && !r.t.Knows(3,Adel(0).handle));
}

// ---- 读法：在假内存上摆出游戏的布局 ----
struct alignas(16) Block { std::uint8_t b[0x9A00]{}; template<class T> void Put(std::size_t at,T v) { std::memcpy(b + at,&v,sizeof v); } U64 Addr() const { return reinterpret_cast<U64>(b); } };
struct Fake {
    static constexpr U64 kBase = 0x140000000ull;
    Block body, registry, transform, controller, manipulator, player, playerRegistry, playerTransform, session, world, sync;
    Fake() {
        body.Put(0x60,controller.Addr()); body.Put(0x78,0x0001234Au); body.Put(0x7C,0x00006800u);
        const float place[3] = {100.f,-20.f,300.f}; std::memcpy(body.b + 0x80,place,sizeof place);
        body.Put(0x1B8,registry.Addr()); body.b[0x1F9] = 1; body.b[0x553] = 0x20; body.Put(0x5A0,manipulator.Addr());
        registry.Put(0x68,transform.Addr());
        const float pos[4] = {101.25f,-20.5f,330.f,1.f}; std::memcpy(transform.b + 0x70,pos,sizeof pos);
        controller.Put(0x10,body.Addr()); controller.b[0xF0] = 0x21;
        manipulator.Put(0,kBase + 0x2C09558);
        player.Put(0x1B8,playerRegistry.Addr()); playerRegistry.Put(0x68,playerTransform.Addr());
        const float me[4] = {104.25f,-20.5f,334.f,1.f}; std::memcpy(playerTransform.b + 0x70,me,sizeof me);
        session.Put(0xC,3); world.Put(0x9910,sync.Addr()); sync.Put(0x120,2);
    }
    Globals G() const { return Globals{kBase,world.Addr(),session.Addr()}; }
};
static int controlCalls = 0;
static int FakeControl(U64) noexcept { ++controlCalls; return 1; }

static void ReadsTheLayout() {
    static Fake f;
    controlCalls = 0;
    auto s = Read(f.G(),f.body.Addr(),f.player.Addr(),&FakeControl);
    s.now = 1; s.handle = 0xFFFFFFFF15A0001Bull; s.lane = 907510000; s.hp = 40000; s.maximum = 52000;
    char line[500]{}; Format(line,sizeof line,0,"new",s);
    CHECK(controlCalls == 1);
    CHECK(std::string(line).find("key=0001234a:00006800 grp=13/5 sess=3 own=1 ai=1 man=2c09558 hp=40000/52000 pos=101.2,-20.5,330.0 at=100.0,-20.0,300.0 rel=1.2,-0.5,30.0 me=104.2,-20.5,334.0 dist=5.0") != std::string::npos);
    CHECK(s.f1f0[9] == 1 && s.f540[0x13] == 0x20);
    f.controller.Put(0x10,U64{0x12345678});                    // 控制器不回指本体：AI 不认
    CHECK(Read(f.G(),f.body.Addr(),0,nullptr).ai == -1);
    f.controller.Put(0x10,f.body.Addr());
    f.body.Put(0x5A0,U64{0});
    const auto empty = Read(f.G(),f.body.Addr(),0,nullptr);
    CHECK(empty.manipulator == 0 && !empty.meValid && empty.own == -1);
    f.body.Put(0x5A0,f.manipulator.Addr());
}
static void UnmappedBodyIsSafe() {
    void* reserved = VirtualAlloc(nullptr,0x10000,MEM_RESERVE,PAGE_NOACCESS);   // 已释放的敌人：读就访问违例
    CHECK(reserved != nullptr);
    if (!reserved) return;
    static Fake f;
    const auto s = Read(f.G(),reinterpret_cast<U64>(reserved),f.player.Addr(),nullptr);
    CHECK(s.keyLo == kUnreadable && s.ai == -1 && s.manipulator == kUnreadable && !s.posValid && !s.placeValid && !s.flagsValid && s.meValid);
    VirtualFree(reserved,0,MEM_RELEASE);
}
// 开销：游戏里每条血条每秒一次。这里测读法（不含游戏函数 0x3d42a0）和格式化各要多久。
static void Bench() {
    static Fake f;
    LARGE_INTEGER q{}, a{}, b{}; QueryPerformanceFrequency(&q);
    constexpr int kReads = 200000;
    volatile int sink = 0;
    QueryPerformanceCounter(&a);
    for (int i = 0; i < kReads; ++i) sink = sink + Read(f.G(),f.body.Addr(),f.player.Addr(),&FakeControl).ai;
    QueryPerformanceCounter(&b);
    const double readNs = double(b.QuadPart - a.QuadPart) * 1e9 / double(q.QuadPart) / kReads;
    constexpr int kLines = 200000;
    Tracker t; std::size_t bytes = 0;
    QueryPerformanceCounter(&a);
    for (int i = 0; i < kLines; ++i) {   // 最坏情况：每拍都写整行（每拍换血条）
        Sample s = Adel(static_cast<std::uint64_t>(i) * 1000); s.handle = 0x1000ull + static_cast<std::uint64_t>(i);
        t.Observe(static_cast<unsigned>(i % 3),s,[&](const char* text) { bytes += std::strlen(text); });
    }
    QueryPerformanceCounter(&b);
    const double lineNs = double(b.QuadPart - a.QuadPart) * 1e9 / double(q.QuadPart) / kLines;
    std::printf("BENCH read_ns=%.0f full_line_ns=%.0f (per probe, worker thread)\n",readNs,lineNs);
    CHECK(readNs < 20000 && lineNs < 20000 && bytes > 0);
}

int main() {
    NewWritesFullLine(); UnreadableShowsQuestionMarks(); LongestLineFits(); NightlordCadence(); FieldBossCadence();
    StateChangeIsImmediate(); FlagFlickerIsThrottled(); PerBarLimit(); SlotsAreIndependent();
    ReadsTheLayout(); UnmappedBodyIsSafe(); Bench();
    std::printf("RESULT BossBodyTraceTests passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
