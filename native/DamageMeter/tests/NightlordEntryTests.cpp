// 夜王入场记录（DmNightlordEntry.h）的判断逻辑：什么时候开始、记哪些行、卡住时记现场、什么时候收尾
#include "DmNightlordEntry.h"
#include <cstdio>
#include <string>
#include <vector>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::nlentry;

struct Run {
    Tracker t;
    std::vector<std::string> lines;
    Sample s;
    Run() { s.flagsValid = true; s.has9 = true; s.mapValid = true; s.mapRaw = 0x3C2B2400; s.mapFamily = 0xFFFFFFFF; s.hudAge = 10; s.day = 0x3FF | (1u << 20); }
    void Tick(unsigned long long now) {
        s.now = now;
        auto sink = [&](const char* text) { lines.emplace_back(text); };
        t.Tick(s,sink);
        if (t.StuckDue(now)) t.Stuck(now,"76561198000000001:live=1:link=3:ping=40:loss=0 party=3 rx=10/0",sink);
    }
    // 从 from 到 to 每 50ms 一拍
    void Until(unsigned long long from,unsigned long long to) { for (auto n = from; n <= to; n += 50) Tick(n); }
    int Count(const char* prefix) const { int c = 0; for (const auto& l : lines) if (l.rfind(prefix,0) == 0) ++c; return c; }
    bool Has(const char* text) const { for (const auto& l : lines) if (l.find(text) != std::string::npos) return true; return false; }
};

static void DayOneAndTwoStayQuiet() {
    Run r;
    r.Until(0,60000);                      // 野外，7500–7509＋7520 开着（7520 第一夜就开）
    r.s.day |= 1u << 15; r.Until(60050,61000);
    CHECK(r.lines.empty());
    CHECK(r.t.phase == Tracker::Phase::Idle);
}

static void HostStuckLikeNovember7() {
    Run r;
    r.Until(0,1000);
    r.s.mapRaw = 0x0C000000; r.s.day |= 1u << 21;           // 到门口
    r.Tick(1050);
    CHECK(r.Count("NL_BEGIN") == 1 && r.Has("reason=gate_map"));
    r.s.day |= 1u << 22; r.Tick(120000);                    // 门可推
    CHECK(r.Has("NL_FLAG flag=7522 value=1"));
    r.s.day |= (1u << 10) | (1u << 23); r.s.extra |= kExtra7550 | kExtra9052;
    r.s.hudAge = 5000; r.Tick(133000);                      // 过场开始，同一拍到推门
    CHECK(r.Has("NL_FLAG flag=7510 value=1") && r.Has("NL_FLAG flag=7523 value=1") && r.Has("NL_FLAG flag=7550 value=1") && r.Has("NL_FLAG flag=9052 value=1"));
    CHECK(r.Has("NL_HUD on=0"));
    r.Until(133050,187000);                                 // 过场 54 秒：没到 90 秒不算卡
    CHECK(r.Count("NL_STUCK") == 0);
    r.s.mapRaw = 0x13000000; r.Tick(187050);
    r.s.mapValid = false; r.s.mapRaw = 0xFFFFFFFF; r.Tick(188000);
    r.s.mapValid = true; r.s.mapRaw = 0x0C000000; r.Tick(189000);
    r.s.mapRaw = 0x13000000; r.Tick(199000);
    CHECK(r.Count("NL_MAP") == 4);
    r.Until(199050,223000);                                 // 7510 后 90 秒
    CHECK(r.Count("NL_STUCK n=") == 1);
    CHECK(r.Has("since_7510_ms=90000") && r.Has("peers=76561198000000001:live=1"));
    r.Until(223050,253000);
    CHECK(r.Count("NL_STUCK n=") == 3);                     // 每 15 秒一行
    r.Until(253050,1201100);
    CHECK(r.Count("NL_STUCK n=") == 40 && r.Count("NL_STUCK_CAP") == 1);
    CHECK(r.Has("NL_END reason=window_timeout"));
    const auto before = r.lines.size();
    r.Until(1201150,1300000);
    CHECK(r.lines.size() == before);                        // 收尾后这局不再写
    r.s.mapRaw = 0x0A000000; r.s.roundtable = true; r.Tick(1300050);   // 回圆桌：下局重新开始
    CHECK(r.t.phase == Tracker::Phase::Idle);
}

static void NormalWalkInSettles() {
    Run r;
    r.s.mapRaw = 0x0C000000; r.s.day |= 1u << 21; r.Tick(0);
    r.s.day |= 1u << 10; r.s.extra |= kExtra7550; r.s.hudAge = 2000; r.Tick(30000);
    r.s.mapValid = false; r.s.mapRaw = 0xFFFFFFFF; r.Tick(85000);
    r.s.mapValid = true; r.s.mapRaw = 0x13000000; r.Tick(95000);
    r.s.hudAge = 10; r.Until(95050,156000);
    CHECK(r.Has("NL_HUD on=1") && r.Count("NL_STUCK") == 0);
    CHECK(r.Has("NL_END reason=settled"));
    CHECK(r.lines.size() < 12);
    r.s.mapRaw = 0x0A000000; r.s.roundtable = true; r.Tick(400000);
    r.s.roundtable = false; r.s.mapRaw = 0x0C000000; r.Tick(900000);
    CHECK(r.Count("NL_BEGIN") == 2);                        // 回圆桌后下一局又记
}

static void FlagsAndHudGlitches() {
    Run r;
    r.s.mapRaw = 0x0C000000; r.Tick(0);
    r.s.flagsValid = false; r.s.day = 0; r.s.extra = 0; r.Tick(50);   // 一时读不到旗标：不当成全变 0
    r.s.flagsValid = true; r.s.day = 0x3FF | (1u << 20); r.Tick(100);
    CHECK(r.Count("NL_FLAG ") == 0);
    r.s.hudAge = 600; r.Tick(150);                          // 300–1000ms 之间不翻
    r.s.hudAge = 1200; r.Tick(200);
    r.s.hudAge = 20; r.Tick(250);
    CHECK(r.Count("NL_HUD") == 2);
    Run late;                                              // 读到旗标前就到门口
    late.s.flagsValid = false; late.s.mapRaw = 0x0C000000; late.Tick(0);
    late.s.flagsValid = true; late.Tick(50);
    CHECK(late.Count("NL_FLAGS_READABLE") == 1 && late.Count("NL_FLAG ") == 0);
}

int main() {
    DayOneAndTwoStayQuiet();
    HostStuckLikeNovember7();
    NormalWalkInSettles();
    FlagsAndHudGlitches();
    std::printf("RESULT passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
