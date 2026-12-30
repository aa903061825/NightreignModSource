// 女爵重演的伤害归属（DmRestage.h）：挂上时认施放者、重放时按敌人查、本机没掉血时按重放量记
#include "DmRestage.h"
#include <cstdio>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::restage;

static void TallyPrefersLocal() {
    CasterTally none;
    CHECK(none.Result() == Caster::Unknown && none.Nodes() == 0 && !none.Summon());
    CasterTally one; one.Add(Caster::Local,false);
    CHECK(one.Result() == Caster::Local && !one.Summon());
    CasterTally mixed; mixed.Add(Caster::Foreign,false); mixed.Add(Caster::Local,false);
    CHECK(mixed.Result() == Caster::Local && mixed.Nodes() == 2);
    CasterTally teammate; teammate.Add(Caster::Foreign,false); teammate.Add(Caster::Unknown,false);
    CHECK(teammate.Result() == Caster::Foreign);
    CasterTally unknown; unknown.Add(Caster::Unknown,false);
    CHECK(unknown.Result() == Caster::Unknown);
    CasterTally summon; summon.Add(Caster::Local,true);
    CHECK(summon.Summon());
    summon.Add(Caster::Local,false);
    CHECK(!summon.Summon());
}
static void TableFindsByActorAndHandle() {
    ArmTable<4> t;
    t.Note({0x1000,0xFFFFFFFF10D00001ull,5000,Caster::Local,false});
    CHECK(t.Find(0x1000,0xFFFFFFFF10D00001ull,5000).caster == Caster::Local);
    CHECK(t.Find(0x1000,0xFFFFFFFF10D00001ull,5000 + kHoldMs).caster == Caster::Local);
    CHECK(t.Find(0x1000,0xFFFFFFFF10D00001ull,5001 + kHoldMs).caster == Caster::Unknown);   // 过期
    CHECK(t.Find(0x1000,0xFFFFFFFF10D00002ull,6000).caster == Caster::Unknown);           // 地址复用给了别的角色
    CHECK(t.Find(0x2000,0xFFFFFFFF10D00001ull,6000).caster == Caster::Unknown);
    CHECK(t.Find(0x1000,0xFFFFFFFF10D00001ull,4000).caster == Caster::Unknown);           // 时间倒退不认
}
static void LaterArmReplaces() {
    ArmTable<4> t;
    t.Note({0x1000,0xA,1000,Caster::Local,false});
    t.Note({0x1000,0xA,2000,Caster::Foreign,false});
    CHECK(t.Find(0x1000,0xA,2500).caster == Caster::Foreign);
    t.Note({0x1000,0xA,3000,Caster::Unknown,false});   // 认不出是谁的新一次重演：本机那次不再算
    CHECK(t.Find(0x1000,0xA,3500).caster == Caster::Unknown);
    t.Note({0x1000,0xA,4000,Caster::Local,true});
    const auto a = t.Find(0x1000,0xA,4500);
    CHECK(a.caster == Caster::Local && a.summon);
}
static void FullTableEvictsOldest() {
    ArmTable<3> t;
    t.Note({0x1,0xA,100,Caster::Local,false});
    t.Note({0x2,0xB,200,Caster::Local,false});
    t.Note({0x3,0xC,300,Caster::Local,false});
    t.Note({0x4,0xD,400,Caster::Foreign,false});
    CHECK(t.Find(0x1,0xA,500).caster == Caster::Unknown);
    CHECK(t.Find(0x2,0xB,500).caster == Caster::Local);
    CHECK(t.Find(0x4,0xD,500).caster == Caster::Foreign);
    t.Note({0,0xE,600,Caster::Local,false});   // 空角色不记
    CHECK(t.Find(0,0xE,600).caster == Caster::Unknown);
}
static void CreditRules() {
    auto c = CreditOf(320,500,9000,true,true);          // 本机掉了血：记掉的（不管是否在线）
    CHECK(c.amount == 320 && !c.estimated);
    c = CreditOf(320,500,9000,false,false);
    CHECK(c.amount == 320 && !c.estimated);
    c = CreditOf(0,500,9000,true,true);                 // 联机、本机不是主人、本机放的：按重放量
    CHECK(c.amount == 500 && c.estimated);
    c = CreditOf(0,500,120,true,true);                  // 不超过当前血量
    CHECK(c.amount == 120 && c.estimated);
    c = CreditOf(0,500,9000,false,true);                // 单机没掉血（无敌等）：不记
    CHECK(c.amount == 0 && !c.estimated);
    c = CreditOf(0,500,9000,true,false);                // 不是本机放的：不记
    CHECK(c.amount == 0 && !c.estimated);
    c = CreditOf(0,0,9000,true,true);                   // 只有削韧没有伤害的一段
    CHECK(c.amount == 0 && !c.estimated);
    c = CreditOf(0,-5,9000,true,true);
    CHECK(c.amount == 0);
    c = CreditOf(0,500,0,true,true);                    // 已经死了
    CHECK(c.amount == 0);
}

#include "DmFatalHp.h"
#include <cstring>
static void FatalHpTest() {
    dm::fatal::Trace trace;
    unsigned reads=0,lines=0;
    auto read=[&](unsigned& a) { ++reads; a=777; return true; };
    auto log=[&](const char* fmt,auto... args) {
        char text[256]{};
        std::snprintf(text,sizeof text,fmt,args...);
        CHECK(std::strstr(text,"FATAL_HP attack=777 valid=1 body=1 before=900 after=0 max=1000 amount=900"));
        ++lines;
    };
    for(unsigned n=0;n<500;++n) trace.Observe(1000,800,1000,200,0,read,log);
    trace.Observe(899,0,1000,899,0,read,log);
    trace.Observe(1000,0,1000,100,0,read,log);
    CHECK(!reads && !lines);
    for(unsigned n=0;n<100;++n) trace.Observe(900,0,1000,900,1,read,log);
    CHECK(reads==6 && lines==6);
}
int main() {
    FatalHpTest();
    TallyPrefersLocal();
    TableFindsByActorAndHandle();
    LaterArmReplaces();
    FullTableEvictsOldest();
    CreditRules();
    std::printf("RESULT RestageTests passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
