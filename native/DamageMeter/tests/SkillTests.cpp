// 技艺伤害：破标算挂标记的人（DmMarks.h）、技艺伤害单独跳字（PopupCache::SkillDamage、Ledger）
#include "DmCore.h"
#include "DmLedger.h"
#include "DmMarks.h"
#include <cstdio>

using namespace dm;
static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)

static void MarksPlacer() {
    using namespace dm::marks;
    Table<4> t;
    t.Note(0x1000,0xA,3,Placer::Local,false,false,30,1000);
    CHECK(t.Find(0x1000,0xA,3,1000).placer == Placer::Local);
    CHECK(t.Find(0x1000,0xA,3,1000 + 30000 + kSlackMs).placer == Placer::Local);
    CHECK(t.Find(0x1000,0xA,3,1001 + 30000 + kSlackMs).placer == Placer::None);   // 过期
    CHECK(t.Find(0x1000,0xA,4,2000).placer == Placer::None);                      // 别的部位
    CHECK(t.Find(0x1000,0xB,3,2000).placer == Placer::None);                      // 地址复用给了别的角色
    CHECK(t.Find(0x2000,0xA,3,2000).placer == Placer::None);
    // 标记还在时别人再挂：只延长，仍算本机
    t.Note(0x1000,0xA,3,Placer::Foreign,false,true,30,20000);
    auto m = t.Find(0x1000,0xA,3,20000 + 30000);
    CHECK(m.placer == Placer::Local);
    // 标记已经没了（破了或到时间）再挂：算新挂的人
    t.Note(0x1000,0xA,3,Placer::Foreign,false,false,30,21000);
    CHECK(t.Find(0x1000,0xA,3,21000).placer == Placer::Foreign);
    // 本机没记录、但敌人身上已经挂着（别人挂的，本机没看到请求）：本机延长也不算本机的
    t.Note(0x3000,0xC,1,Placer::Local,false,true,30,1000);
    CHECK(t.Find(0x3000,0xC,1,1000).placer == Placer::Foreign);
    // 记录过期后标记还在（极少）：同上算别人
    t.Note(0x1000,0xA,5,Placer::Local,false,false,10,1000);
    t.Note(0x1000,0xA,5,Placer::Local,false,true,30,1000 + 10000 + kSlackMs + 1);
    CHECK(t.Find(0x1000,0xA,5,1000 + 10000 + kSlackMs + 2).placer == Placer::Foreign);
    // 破了就删
    t.Erase(0x1000,0xA,3);
    CHECK(t.Find(0x1000,0xA,3,21001).placer == Placer::None);
    // 秒数读不到（-1）按 30 秒；召唤物标记
    Table<2> u;
    u.Note(0x10,0x1,0,Placer::Local,true,false,-1,0);
    CHECK(u.Find(0x10,0x1,0,30000).summon && u.Find(0x10,0x1,0,30000 + kSlackMs + 1).placer == Placer::None);
    CHECK(HoldMs(0) == 30000 + kSlackMs && HoldMs(5) == 5000 + kSlackMs && HoldMs(601) == 30000 + kSlackMs);
    // 满了先占过期的、再挤掉最早到期的
    u.Note(0x20,0x2,0,Placer::Local,false,false,60,0);
    u.Note(0x30,0x3,0,Placer::Local,false,false,60,0);
    CHECK(u.Find(0x10,0x1,0,1).placer == Placer::None && u.Find(0x20,0x2,0,1).placer == Placer::Local && u.Find(0x30,0x3,0,1).placer == Placer::Local);
    u.Note(0,0x4,0,Placer::Local,false,false,30,0);   // 空角色不记
    u.Note(0x40,0x4,0,Placer::None,false,false,30,0);  // 认不出的不记
    CHECK(u.Find(0x40,0x4,0,1).placer == Placer::None);
}
static void SkillPopups() {
    PopupCache c;
    // 重演的重放：同一个敌人的多段并成一条，不和普通伤害合并
    c.Damage(7,300,false,false,1000,500);
    c.SkillDamage(7,SkillRestage,120,false,false,1010);
    c.SkillDamage(7,SkillRestage,80,false,false,1150);
    c.Damage(7,200,false,false,1200,500);
    CHECK(c.Entries().size() == 2);
    // 按值取（之后再加条目时 vector 会搬家，不留指针）
    auto find = [&c](U64 target,int skill) { for (const auto& e : c.Entries()) if (e.target == target && e.skill == skill) return e; return PopupEntry{}; };
    const auto restage = find(7,SkillRestage), plain = find(7,SkillNone);
    CHECK(restage.amount == 200 && restage.hits == 2 && restage.ailment < 0);
    CHECK(plain.amount == 500);
    // 破标是另一条；别的敌人也是另一条
    c.SkillDamage(7,SkillMark,2350,false,false,1300);
    c.SkillDamage(8,SkillRestage,50,false,false,1300);
    CHECK(c.Entries().size() == 4);
    // 停了一会儿（还没消失）又来一段：并进原来那条，数值从屏幕上的旧值滚过去
    c.SkillDamage(7,SkillRestage,40,false,false,1150 + PopupCache::kSkillMerge);
    const auto again = find(7,SkillRestage);
    CHECK(c.Entries().size() == 4 && again.amount == 240 && again.hits == 3 && again.gapMs == PopupCache::kSkillMerge && again.fromAmount == 200);
    // 打死的那一段：标记击杀，之后照样并
    c.SkillDamage(8,SkillRestage,60,true,false,1400);
    bool killed = false; for (const auto& e : c.Entries()) killed = killed || (e.target == 8 && e.skill == SkillRestage && e.kill && e.amount == 110);
    CHECK(killed);
    // 0、越界的不记
    c.SkillDamage(9,SkillRestage,0,false,false,1500); c.SkillDamage(9,SkillNone,10,false,false,1500); c.SkillDamage(9,kSkills,10,false,false,1500);
    CHECK(c.Entries().size() == 4);
    // 寿命按技艺算，不按普通伤害的保留时间
    PopupCache d; d.SkillDamage(1,SkillMark,10,false,false,0);
    CHECK(PopupCache::Life(d.Entries()[0]) == PopupCache::kSkillLife);
    d.Expire(PopupCache::kSkillLife,5000); CHECK(d.Entries().size() == 1);
    d.Expire(PopupCache::kSkillLife + 1,5000); CHECK(d.Entries().empty());
}
static void LedgerSkill() {
    ui::Settings on;
    Ledger l;
    game::Event restage; restage.kind = game::EventKind::Owned; restage.target = 21; restage.amount = 150; restage.skill = SkillRestage;
    restage.types[0] = 150;
    l.Apply(restage,on,1000); l.Apply(restage,on,1100);
    CHECK(l.total[Damage] == 300 && l.total[Hits] == 0 && l.total[Phys] == 300);   // 算进伤害，不算命中次数
    game::Event mark; mark.kind = game::EventKind::Owned; mark.target = 21; mark.amount = 2000; mark.skill = SkillMark; mark.secondary = false;
    l.Apply(mark,on,1150);
    game::Event hit; hit.kind = game::EventKind::Owned; hit.target = 21; hit.amount = 90; hit.direct = true;
    l.Apply(hit,on,1160);
    CHECK(l.total[Damage] == 2390 && l.total[Hits] == 1);
    unsigned restages = 0, marks = 0, plains = 0;
    for (const auto& e : l.popups.Entries()) {
        if (e.skill == SkillRestage) { ++restages; CHECK(e.amount == 300); }
        else if (e.skill == SkillMark) { ++marks; CHECK(e.amount == 2000); }
        else { ++plains; CHECK(e.amount == 90); }
    }
    CHECK(restages == 1 && marks == 1 && plains == 1);
    // 跳字关掉：照样记数，不跳字
    ui::Settings off; off.popups = 0;
    Ledger q; q.Apply(mark,off,1000);
    CHECK(q.total[Damage] == 2000 && q.popups.Entries().empty());
    // 技艺伤害不当异常爆发的伤害候选（就算带 secondary）
    Ledger r; game::Event odd = mark; odd.secondary = true;
    r.popups.Status(21,0,1.0f,true,1000);
    r.Apply(odd,on,1010); r.Tick(1100,on);
    CHECK(r.procLinks == 0);
    for (const auto& e : r.popups.Entries()) if (e.proc) CHECK(e.amount == 0);
}
// 致命一击附带的最大生命值伤害：总量、次数、属性照旧只记一下，跳字拆成两个数
static void CritSharePopup() {
    CHECK(CritShareOf(1500,1000,500) == 500 && CritShareOf(1000,1000,500) == 0 && CritShareOf(1200,1000,500) == 200);   // 扣满；原本的伤害就打死了；附带的只扣到一部分
    CHECK(CritShareOf(1700,1000,500) == 500 && CritShareOf(800,1000,500) == 0 && CritShareOf(1500,0,0) == 0);
    ui::Settings on;
    game::Event hit; hit.kind = game::EventKind::Owned; hit.target = 31; hit.amount = 1500; hit.critShare = 500; hit.direct = true; hit.types[0] = 1000;
    Ledger l; l.Apply(hit,on,1000);
    CHECK(l.total[Damage] == 1500 && l.total[Hits] == 1 && l.total[Phys] == 1000);
    unsigned plain = 0, crit = 0;
    for (const auto& e : l.popups.Entries()) if (e.skill == SkillCrit) { ++crit; CHECK(e.amount == 500 && !e.kill); } else { ++plain; CHECK(e.amount == 1000 && !e.skill && !e.kill); }
    CHECK(plain == 1 && crit == 1);
    // 打死：「击杀」只写一次，写在致命那条上
    Ledger k; hit.kill = true; k.Apply(hit,on,1000);
    CHECK(k.total[Kills] == 1 && k.popups.Entries().size() == 2);
    for (const auto& e : k.popups.Entries()) CHECK(e.kill == (e.skill == SkillCrit));
    // 没有附带的照旧一个数；跳字关掉不跳
    Ledger n; hit.critShare = 0; n.Apply(hit,on,1000);
    CHECK(n.popups.Entries().size() == 1 && n.popups.Entries()[0].amount == 1500 && n.popups.Entries()[0].kill);
    ui::Settings off; off.popups = 0; hit.critShare = 500;
    Ledger q; q.Apply(hit,off,1000);
    CHECK(q.total[Damage] == 1500 && q.popups.Entries().empty());
}
#include "DmStatusGap.h"
#include <cstring>
static void StatusGapTest() {
    dm::statusgap::Trace trace;
    dm::game::Event e{};
    e.target=18; e.amount=10; e.direct=true; e.kind=dm::game::EventKind::Owned; e.attack=34; e.weapon=56;
    unsigned lines=0;
    auto log=[&](const char* fmt,auto... args) {
        char text[256]{};
        std::snprintf(text,sizeof text,fmt,args...);
        CHECK(std::strstr(text,"STATUS_GAP handle=12 attack=34 weapon=56 priorMask=1 count=3"));
        ++lines;
    };
    auto hit=[&](unsigned buildup,unsigned procs) {
        e.at+=500; e.status[0].valid=(buildup||procs); e.status[0].buildup=buildup; e.status[0].procs=procs;
        trace.Observe(e,log);
    };
    for(unsigned n=0;n<500;++n) hit(40,0);
    hit(0,1); hit(0,0); hit(0,0); hit(0,0);
    hit(30,0); hit(0,0); hit(0,0); ++e.attack; hit(0,0); --e.attack;
    CHECK(!lines);
    hit(40,0); hit(0,0); hit(0,0); hit(0,0);
    for(unsigned n=0;n<100;++n) hit(0,0);
    CHECK(lines==1);
}
int main() {
    StatusGapTest();
    MarksPlacer();
    SkillPopups();
    LedgerSkill();
    CritSharePopup();
    std::printf("RESULT SkillTests passed=%d failed=%d\n",passed,failed);
    return failed ? 1 : 0;
}
