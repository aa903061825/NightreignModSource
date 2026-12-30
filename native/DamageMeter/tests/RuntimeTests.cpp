#include "DmCore.h"
#include "DmBounded.h"
#include "DmLedger.h"
#include "DmNative.h"
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <thread>
#include <vector>
#include <cstdio>

using namespace dm;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool okay,const char* text,int line) { ++checks; if (!okay) { ++failures; std::printf("FAIL %d %s\n",line,text); } }
#define CHECK(x) Check(!!(x),#x,__LINE__)
constexpr U64 Self=76561197960266001ULL, PeerId=Self+1;
void NamesAndWire() {
    char out[8]{};
    CopyName(out,sizeof(out),"中文测试",12); CHECK(std::strcmp(out,"中文")==0);
    CopyName(out,sizeof(out),"A\x01" "B\xFF" "C",6); CHECK(std::strcmp(out,"ABC")==0);
    CopyName(out,sizeof(out),"\xED\xA0\x80" "Z",4); CHECK(std::strcmp(out,"Z")==0);
    wire::Frame frame; frame.sender=PeerId; frame.nonce=11; frame.sequence=1; frame.total[Damage]=100;
    frame.total[Poise]=200; frame.total[Breaks]=3;
    const auto bytes=wire::Encode(frame); wire::Frame decoded;
    CHECK(wire::Decode(bytes.data(),bytes.size(),decoded)); CHECK(decoded.total[Poise]==0 && decoded.total[Breaks]==0);
    for (std::size_t length=0;length<bytes.size();++length) CHECK(!wire::Decode(bytes.data(),length,decoded));
    auto corrupt=bytes; corrupt[0]^=1; CHECK(!wire::Decode(corrupt.data(),corrupt.size(),decoded));
    CHECK(!wire::Decode(nullptr,wire::Bytes,decoded));
    PeerTable peers;
    frame.total[Poise]=0; frame.total[Breaks]=0;
    CHECK(peers.Receive(Self,PeerId,frame,true,1000)==Accept::Ok);
    CHECK(peers.Receive(Self,PeerId,frame,true,1001)==Accept::Duplicate);
    frame.nonce=22; frame.sequence=1; frame.total[Damage]=30;
    CHECK(peers.Receive(Self,PeerId,frame,true,1002)==Accept::Ok);
    CHECK(peers.Find(PeerId)->Effective()[Damage]==130);
    frame.nonce=11; frame.sequence=900; frame.total[Damage]=20000;
    CHECK(peers.Receive(Self,PeerId,frame,true,1003)==Accept::Duplicate);
    CHECK(peers.Find(PeerId)->Effective()[Damage]==130);
    CHECK(peers.Receive(Self,PeerId+1,frame,true,1004)!=Accept::Ok);
    CHECK(SaturatingAdd(UINT64_MAX-1,10)==UINT64_MAX);
}
void BaselinesAndDiscard() {
    FightTracker tracker; Sample self; self.id=Self; self.local=true; self.total[Damage]=1000;
    Sample peer; peer.id=PeerId; peer.hasTotals=false;
    std::vector<Sample> rows{self,peer};
    tracker.Update(10000,rows,false,0); CHECK(!tracker.Active());
    rows[0].total[Damage]+=100; tracker.Update(10020,rows,false,0); CHECK(tracker.Active());
    rows[1].hasTotals=true; rows[1].total[Damage]=5000; rows[1].hintFight=true; rows[1].hintBaseline[Damage]=4000;
    tracker.Update(10040,rows,false,0);
    FightRecord live; tracker.Live(live,10040);
    CHECK(live.TotalDamage()==1100);
    tracker.Update(25000,rows,false,0); FightRecord finished; EndReason why;
    tracker.Discard(); CHECK(!tracker.TakeFinished(finished,why));
    rows[0].total[Damage]+=50; tracker.Update(25020,rows,false,0); tracker.Live(live,25020);
    CHECK(live.TotalDamage()==50);
    tracker.Discard(); CHECK(!tracker.Active());
    FightTracker late;
    rows[0].total={}; rows[1].hintAgeMs=3000;
    late.Update(10000,rows,false,0); CHECK(late.Active()); CHECK(late.StartMs()==7000);
    late.Live(live,10000); CHECK(live.TotalDamage()==1000);
}
void PoiseAndMemory() {
    ui::LockedPoise poise{true,0,240}; CHECK(poise.Valid());
    poise.remaining=-1; CHECK(!poise.Valid()); poise.remaining=241; CHECK(!poise.Valid());
    poise.remaining=std::numeric_limits<float>::quiet_NaN(); CHECK(!poise.Valid());
    poise.remaining=0; poise.maximum=std::numeric_limits<float>::infinity(); CHECK(!poise.Valid());
    poise.maximum=0; CHECK(!poise.Valid()); poise={false,5,10}; CHECK(!poise.Valid());
    // 韧性条位置：原生 BossList 每条间隔 90（不是旧版猜的 44），0 在最下面；16:9 以外等比居中
    const auto b0=ui::BossBarAnchor(ImVec2(1920,1080),0), b1=ui::BossBarAnchor(ImVec2(1920,1080),1), b2=ui::BossBarAnchor(ImVec2(1920,1080),2);
    CHECK(b0.valid && b0.boss && b0.x==461 && b0.w==1000 && b0.y==867); CHECK(b1.y==777 && b2.y==687);
    CHECK(!ui::BossBarAnchor(ImVec2(1920,1080),3).valid && !ui::BossBarAnchor(ImVec2(1920,1080),-1).valid);
    auto approx=[](float a,float b) { return std::fabs(a-b)<0.01f; };
    const auto wide=ui::BossBarAnchor(ImVec2(3440,1440),1); CHECK(approx(wide.scale,1440.0f/1080.0f) && approx(wide.x,440+461*wide.scale) && approx(wide.y,777*wide.scale));
    const auto k4=ui::BossBarAnchor(ImVec2(3840,2160),0); CHECK(approx(k4.x,922) && approx(k4.w,2000) && approx(k4.y,1734));
    const auto tag=ui::EnemyTagAnchor(ImVec2(1920,1080),951,300); CHECK(tag.valid && !tag.boss && tag.x==857 && tag.w==206 && tag.y==308);
    CHECK(!ui::EnemyTagAnchor(ImVec2(1920,1080),-4000,300).valid && !ui::EnemyTagAnchor(ImVec2(1920,1080),951,-500).valid);
    CHECK(!ui::EnemyTagAnchor(ImVec2(1920,1080),std::numeric_limits<float>::quiet_NaN(),300).valid);
    alignas(16) std::array<unsigned char,0x800> actor{};
    alignas(16) std::array<unsigned char,0x200> registry{}, data{};
    constexpr U64 base=0x140000000ULL;
    auto put=[](unsigned char* address,const auto& value) { std::memcpy(address,&value,sizeof(value)); };
    const U64 actorAddress=reinterpret_cast<U64>(actor.data()), registryAddress=reinterpret_cast<U64>(registry.data()), dataAddress=reinterpret_cast<U64>(data.data());
    const U64 enemyVt=base+0x02C18120, dataVt=base+0x02C10B88, handle=0x10000123ULL;
    put(actor.data(),enemyVt); put(actor.data()+8,handle); put(actor.data()+0x1B8,registryAddress);
    put(registry.data(),dataAddress); put(data.data(),dataVt); put(data.data()+8,actorAddress);
    const std::uint32_t hp=45, maximum=100; put(data.data()+0x140,hp); put(data.data()+0x144,maximum);
    auto victim=native::ActorHp(base,actorAddress); CHECK(victim.valid && victim.enemy && victim.hp==45 && victim.maximum==100);
    put(actor.data(),base+0x02C307F8ULL);
    put(actor.data()+0x70,600030130u);
    for (auto row : {0u,600029999u,600040000u,0xffffffffu}) {
        put(actor.data()+0x68,row);
        CHECK(!native::ModuleHp(base,dataAddress).enemy);
    }
    for (auto row : {600030000u,600030130u,600039999u}) {
        put(actor.data()+0x68,row);
        const auto sinner=native::ModuleHp(base,dataAddress);
        CHECK(sinner.valid && sinner.enemy && sinner.handle==handle);
        CHECK(!native::ActorHp(base,actorAddress).enemy); // not a boss or a lock-on poise bar
    }
    put(actor.data(),enemyVt);
    put(data.data()+8,registryAddress); CHECK(!native::ActorHp(base,actorAddress).valid);
    put(data.data()+8,actorAddress); const std::uint32_t zero=0; put(data.data()+0x144,zero); CHECK(!native::ActorHp(base,actorAddress).valid);
    {   // 破韧破免窗口：效果链表里找 9797000／9797002–9797016
        alignas(8) std::array<unsigned char,0x200> chr{}; alignas(8) std::array<unsigned char,0x20> manager{};
        alignas(8) std::array<std::array<unsigned char,0x70>,3> node{}; alignas(8) std::array<std::array<unsigned char,0x20>,3> row{};
        const auto at=[](auto& a){ return reinterpret_cast<U64>(a.data()); };
        const auto effect=[&](std::size_t i,std::int32_t id,float seconds,float whole,std::uint32_t flags){
            put(node[i].data(),at(row[i])); put(node[i].data()+8,id); put(node[i].data()+0x4C,seconds); put(node[i].data()+0x68,flags); put(row[i].data()+8,whole); };
        const U64 self=at(chr), none=0, mgr=at(manager); float left=9, total=9;
        put(chr.data()+0x190,mgr); put(manager.data()+0x10,self);
        CHECK(native::BreakWindow(self,left,total)==0 && left==0 && total==0);                       // 身上什么都没有
        put(manager.data()+8,at(node[0])); put(node[0].data()+0x38,at(node[1])); put(node[1].data()+0x38,at(node[2])); put(node[2].data()+0x38,none);
        effect(0,90000,-1.0f,-1.0f,0); effect(1,9797000,6.5f,10.0f,0); effect(2,9797001,9.0f,10.0f,0);  // 免疫行、窗口、备用号
        CHECK(native::BreakWindow(self,left,total)==1 && left==6.5f && total==10.0f);
        effect(2,9797016,80.0f,85.0f,0); CHECK(native::BreakWindow(self,left,total)==1 && left==80.0f && total==85.0f);   // 复破换行：取剩得多的
        effect(2,9797016,80.0f,85.0f,0x80000000u); CHECK(native::BreakWindow(self,left,total)==1 && left==6.5f);           // 正在移除的不算
        effect(1,9797000,0.0f,10.0f,0); CHECK(native::BreakWindow(self,left,total)==0);                                   // 到时间了
        effect(1,9797000,std::numeric_limits<float>::quiet_NaN(),10.0f,0); CHECK(native::BreakWindow(self,left,total)==0);
        effect(1,9797000,6.5f,-1.0f,0); CHECK(native::BreakWindow(self,left,total)==0);                                   // 没有时长的行不画
        effect(1,9797000,12.0f,10.0f,0); CHECK(native::BreakWindow(self,left,total)==1 && left==10.0f);
        put(node[2].data()+0x38,at(node[0])); CHECK(native::BreakWindow(self,left,total)==-1);                            // 链表成环
        put(node[2].data()+0x38,none); put(manager.data()+0x10,mgr); CHECK(native::BreakWindow(self,left,total)==-1);     // 管理器不是它的
        CHECK(!ui::IsBreakEffect(9796999) && !ui::IsBreakEffect(9797001) && !ui::IsBreakEffect(9797017) && ui::IsBreakEffect(9797002));
    }
    U64 bad=1; CHECK(!native::Read(1,bad)); CHECK(!native::ValidateGame(base));
    CHECK(native::SameHandle(0xFFFFFFFF10000123ULL,0x10000123ULL));
    CHECK(!native::SameHandle(0x10000123ULL,0x10000124ULL));
}
// 法术、弹体的异常积累只有轮询看得到；叠层中毒、腐败的伤害施加者对不上玩家，按“谁触发的”认领
void PolledAilments() {
    using game::PolledResistChange; using game::ResistSide;
    auto rc=PolledResistChange(ResistSide{900,1000,0,false},ResistSide{700,1000,0,false}); CHECK(rc.buildup==200 && rc.procs==0);
    rc=PolledResistChange(ResistSide{900,1000,0,false},ResistSide{960,1000,0,false}); CHECK(rc.buildup==0 && rc.procs==0);      // 自然衰减
    rc=PolledResistChange(ResistSide{990,1000,0,false},ResistSide{1000,1000,0,false}); CHECK(rc.buildup==0 && rc.procs==0);     // 衰减回满不是触发
    rc=PolledResistChange(ResistSide{150,1000,1,false},ResistSide{1300,1300,2,false}); CHECK(rc.procs==1 && rc.buildup==150);
    rc=PolledResistChange(ResistSide{120,2000,5,false},ResistSide{2000,2000,5,false}); CHECK(rc.procs==1 && rc.buildup==120);   // 次数到 5：剩余值一下涨回去
    rc=PolledResistChange(ResistSide{800,1000,2,false},ResistSide{1000,1000,2,true}); CHECK(rc.procs==1);                     // 标志位新置
    rc=PolledResistChange(ResistSide{300,1000,2,false},ResistSide{999999,999999,2,false}); CHECK(rc.procs==0 && rc.buildup==0); // 阈值被改、剩余值重置：不是触发
    rc=PolledResistChange(ResistSide{999999,999999,0,false},ResistSide{1000,1000,0,false}); CHECK(rc.procs==0 && rc.buildup==0);
    CHECK(game::AilmentOfEffect(9909431,2)==2 && game::AilmentOfEffect(9909441,0)==3 && game::AilmentOfEffect(9915946,0)==2 &&
          game::AilmentOfEffect(9915947,0)==3 && game::AilmentOfEffect(9909412,0)==6 && game::AilmentOfEffect(1,6)==0 && game::AilmentOfEffect(1,0)==kAilments);
    ui::Settings on;
    auto observe=[](int ailment,U64 target,std::uint32_t buildup,std::uint32_t procs) { game::ResistObservation o; o.ailment=ailment; o.target=target; o.buildup=buildup; o.procs=procs; o.fraction=0.4f; return o; };
    // 法术命中：伤害走钩子，积累只有轮询看到 → 算本机
    Ledger spell; game::Event hit; hit.kind=game::EventKind::Owned; hit.target=21; hit.direct=true; hit.amount=300;
    spell.Apply(hit,on,1000); spell.Observe(observe(2,21,180,0),1020); spell.Tick(1060,on); CHECK(spell.total[BuildPoison]==0);
    spell.Tick(1100,on); CHECK(spell.total[BuildPoison]==180 && spell.polledClaims==1);
    bool percent=false; for (const auto& p:spell.popups.Entries()) percent=percent || (p.ailment==2 && !p.dot && !p.proc);
    CHECK(percent);
    // 积累先被轮询看到、命中事件后到，也认
    spell.Observe(observe(3,21,90,0),2000); spell.Apply(hit,on,2020); spell.Tick(2100,on); CHECK(spell.total[BuildRot]==90);
    // 近战：钩子已经报过，轮询再看到同一次变化不重复算（两种先后都试）
    Ledger melee; game::Event cut=hit; cut.status[0]={250,0,0.25f,true};
    melee.Apply(cut,on,1000); melee.Observe(observe(0,21,248,0),1010); melee.Tick(1200,on); CHECK(melee.total[BuildBleed]==250 && melee.polledClaims==0);
    melee.Observe(observe(0,21,250,0),2000); melee.Apply(cut,on,2010); melee.Tick(2200,on); CHECK(melee.total[BuildBleed]==500 && melee.polledClaims==0);
    // 没打中这个敌人：轮询看到的积累是别人的，不认；触发记成别人的
    Ledger other; other.Observe(observe(2,33,400,1),1000); other.Tick(1500,on); CHECK(other.total[BuildPoison]==0 && other.total[ProcPoison]==0 && other.polledDropped==1);
    game::Event tick; tick.kind=game::EventKind::Unattributed; tick.target=33; tick.dot=true; tick.amount=60; tick.ailmentDamage[2]=60;
    other.Apply(tick,on,2000); other.Tick(2500,on); CHECK(other.total[Unattr]==60 && other.total[Damage]==0 && other.dotUnclaimed==1);
    // 本机触发的中毒：之后的每跳（施加者对不上）算本机，跳异常颜色的小数字
    Ledger poison; poison.Apply(hit,on,1000); poison.Observe(observe(2,21,500,1),1010); poison.Tick(1100,on);
    CHECK(poison.total[ProcPoison]==1);
    poison.Apply(tick,on,2000); CHECK(poison.total[Damage]==300 && poison.total[Unattr]==0);     // tick.target 是 33，不是这个敌人
    tick.target=21; poison.Apply(tick,on,3000); CHECK(poison.total[Damage]==360 && poison.total[Dot]==60 && poison.dotClaims==1);
    bool small=false; for (const auto& p:poison.popups.Entries()) small=small || (p.dot && p.ailment==2 && p.amount==60);
    CHECK(small);
    const U64 late=1100+Ledger::kHoldMs[2]+1;   // 触发在 1100 认领
    poison.Apply(tick,on,late); poison.Tick(late+Ledger::kDeferMs,on); CHECK(poison.total[Unattr]>=60 && poison.dotClaims==1);   // 过了叠层持续时间就不再认
    // 伤害先到、触发还在等认领：等一会儿再定
    Ledger bleed; game::Event burst; burst.kind=game::EventKind::Unattributed; burst.target=21; burst.dot=true; burst.amount=900; burst.ailmentDamage[0]=900;
    bleed.Apply(hit,on,1000); bleed.Observe(observe(0,21,300,1),1005); bleed.Apply(burst,on,1006);
    CHECK(bleed.total[Damage]==300 && bleed.total[Unattr]==0);
    bleed.Tick(1090,on); CHECK(bleed.total[Damage]==1200 && bleed.total[ProcBleed]==1);
    bool linked=false; for (const auto& p:bleed.popups.Entries()) linked=linked || (p.proc && p.ailment==0 && p.amount==900);
    CHECK(linked);
    // 队友的积累／触发经网络同步过来（Synced），本机同时也在打这个敌人：两种先后都不算本机，触发记成别人的
    { Ledger mate; game::Event sync; sync.kind=game::EventKind::Synced; sync.target=21; sync.status[0]={299,0,0,true};
      game::Event proc=sync; proc.status[0]={1,1,0,true};
      mate.Apply(hit,on,1000); mate.Apply(sync,on,1005); mate.Apply(proc,on,1006); mate.Observe(observe(0,21,300,1),1010); mate.Tick(1200,on);
      CHECK(mate.total[BuildBleed]==0 && mate.total[ProcBleed]==0 && mate.polledClaims==0 && mate.syncedChanges==2);
      mate.Observe(observe(0,21,300,1),2000); mate.Apply(hit,on,2005); mate.Apply(sync,on,2020); mate.Apply(proc,on,2021); mate.Tick(2200,on);
      CHECK(mate.total[BuildBleed]==0 && mate.total[ProcBleed]==0 && mate.polledClaims==0);
      burst.target=21; mate.Apply(burst,on,2300); mate.Tick(2300+Ledger::kDeferMs,on); CHECK(mate.total[Unattr]==900 && mate.dotClaims==0);
      // 同一拍里本机法术的积累和队友同步来的混在一起：只认本机那份
      game::Event part; part.kind=game::EventKind::Synced; part.target=21; part.status[2]={40,0,0,true};
      mate.Apply(hit,on,3000); mate.Apply(part,on,3005); mate.Observe(observe(2,21,100,0),3010); mate.Tick(3200,on);
      CHECK(mate.total[BuildPoison]==60 && mate.polledClaims==1); }
    // 混合的一跳：异常部分认领，其余照旧未归属
    Ledger mix; mix.Apply(hit,on,1000); mix.Observe(observe(3,21,10,1),1001); mix.Tick(1100,on);
    game::Event both; both.kind=game::EventKind::Unattributed; both.target=21; both.dot=true; both.amount=100; both.ailmentDamage[3]=70;
    mix.Apply(both,on,1200); CHECK(mix.total[Damage]==370 && mix.total[Unattr]==30);
}
void PopupAndLedger() {
    {   // 明细和累计同进同出：直接命中、召唤物、技艺、持续伤害、认领来的异常伤害
        Ledger l; ui::Settings on; game::Event e; e.kind=game::EventKind::Owned; e.target=77; e.direct=true; e.amount=100; e.source=dm::detail::Skill; e.attack=5; e.weapon=6;
        l.Apply(e,on,1000); auto s=e; s.summon=true; s.amount=30; l.Apply(s,on,1001); auto a=e; a.direct=false; a.skill=SkillRestage; a.amount=20; l.Apply(a,on,1002);
        auto t=e; t.direct=false; t.dot=true; t.amount=7; l.Apply(t,on,1003); game::Event p; p.kind=game::EventKind::Owned; p.target=77; p.status[0]={9,1,1,true}; l.Apply(p,on,1004);
        game::Event u; u.kind=game::EventKind::Unattributed; u.target=77; u.dot=true; u.amount=50; u.ailmentDamage[0]=40; l.Apply(u,on,1005);
        const auto& d=l.split; CHECK(d.Damage()==l.total[Damage] && l.total[Damage]==197 && l.total[Unattr]==10);
        CHECK(d.sources[dm::detail::Skill].damage==100 && d.sources[dm::detail::SummonHit].damage==30 && d.sources[dm::detail::Art].damage==20 && d.sources[dm::detail::DotTick].damage==47 && l.total[Dot]==47);
        U64 hits=0; for (const auto& x : d.sources) hits+=x.hits; CHECK(hits==l.total[Hits] && d.targets.size()==1 && d.targets[0].part.procs[0]==1 && d.best.attack==5 && d.best.weapon==6);
    }
    PopupCache popups; popups.Damage(9,100,false,false,1000,2000); popups.Expire(2600,2000);
    CHECK(popups.Entries().size()==1); popups.Damage(9,200,false,false,2600,2000);
    CHECK(popups.Entries().size()==1 && popups.Entries()[0].amount==300 && popups.Entries()[0].hits==2);
    popups.Expire(4701,2000); CHECK(popups.Entries().empty());
    Ledger ledger; ui::Settings settings;
    game::Event direct; direct.kind=game::EventKind::Owned; direct.target=9; direct.direct=true; direct.amount=100; direct.types[0]=100;
    ledger.Apply(direct,settings,1000);
    game::Event secondary=direct; secondary.amount=500; secondary.secondary=true; secondary.types={};
    ledger.Apply(secondary,settings,1000);
    game::Event proc; proc.kind=game::EventKind::Owned; proc.target=9; proc.status[0]={24,1,1,true};
    ledger.Apply(proc,settings,1001); ledger.Tick(1051,settings);
    CHECK(ledger.total[Damage]==600 && ledger.total[ProcBleed]==1 && ledger.procLinks==1);
    CHECK(ledger.total[Poise]==0 && ledger.total[Breaks]==0);
    game::Event incoming; incoming.kind=game::EventKind::Incoming; incoming.amount=12;
    ledger.Apply(incoming,settings,1100); CHECK(ledger.total[Taken]==12 && ledger.total[Damage]==600);
    Ledger ambiguous; ambiguous.Apply(secondary,settings,1000); ambiguous.Apply(secondary,settings,1000); ambiguous.Apply(proc,settings,1001);
    ambiguous.Tick(1051,settings); ambiguous.Tick(1100,settings); CHECK(ambiguous.procLinks==0 && ambiguous.procAmbiguous>0);
    settings.popups=settings.statusPopups=0; ledger.Apply(direct,settings,1200); CHECK(ledger.total[Damage]==700);
    ledger.ClearDisplay(); CHECK(ledger.popups.Entries().empty() && ledger.total[Damage]==700);
    // 地图：原始地图号优先（最高字节 = 区域，0x0A = 圆桌），读不到再看 GameDataMan 的地图族，两个都读不到 = 未知（照常记战斗）
    using game::Place;
    CHECK(game::ClassifyMap(UINT32_MAX,UINT32_MAX)==Place::Unknown && game::ClassifyMap(0,0)==Place::Unknown);
    CHECK(game::ClassifyMap(0x0A000000u,UINT32_MAX)==Place::Roundtable && game::ClassifyMap(0x3C000000u,0)==Place::Field);
    CHECK(game::ClassifyMap(0x0A000000u,0x3C2A2400u)==Place::Field && game::ClassifyMap(UINT32_MAX,0x0A000000u)==Place::Roundtable);
    CHECK(game::ClassifyMap(0x3C000000u,0x0A000100u)==Place::Roundtable);
    // 持续伤害按 SpEffect 的异常种类拆开：异常那部分跳异常颜色，剩下的进普通数字；统计总数不变
    CHECK(game::AilmentOfState(6)==0 && game::AilmentOfState(260)==1 && game::AilmentOfState(2)==2 && game::AilmentOfState(5)==3 &&
          game::AilmentOfState(436)==4 && game::AilmentOfState(437)==5 && game::AilmentOfState(116)==6 && game::AilmentOfState(0)==kAilments && game::AilmentOfState(631)==kAilments);
    std::array<float,kAilments+1> w{}; std::array<std::uint32_t,kAilments> part{};
    w[1]=650; game::SplitAilments(w,1234,part); CHECK(part[1]==1234 && part[0]==0);
    w={}; w[2]=30; w[kAilments]=90; game::SplitAilments(w,120,part); CHECK(part[2]==30);
    w={}; w[2]=1; w[3]=1; w[kAilments]=1; game::SplitAilments(w,100,part); CHECK(part[2]+part[3]<=100 && part[2]==33 && part[3]==33);
    w={}; w[kAilments]=5; game::SplitAilments(w,100,part); CHECK(part==decltype(part){});
    w={}; game::SplitAilments(w,100,part); CHECK(part==decltype(part){});
    // 一跳持续伤害按施放者分：本机那份给本机，认不出的那份算没分到人，队友那份不记；几项加起来不超过实测掉血
    {
        using game::DotShares; using game::SplitDot;
        DotShares s; s.complete=true; s.local[kAilments]=40; s.localN=1;
        auto d=SplitDot(s,100); CHECK(d.local==100 && d.unknown==0);                                   // 只有本机
        s.foreign=40; s.foreignN=1; d=SplitDot(s,100); CHECK(d.local==50 && d.unknown==0);             // 本机 + 队友的灼烧
        s.unknown[3]=20; s.unknownN=1; d=SplitDot(s,100); CHECK(d.local==40 && d.unknown==20);         // 再加一份认不出的腐败
        DotShares lu; lu.complete=true; lu.local[kAilments]=30; lu.localN=1; lu.unknown[kAilments]=10; lu.unknownN=1;
        d=SplitDot(lu,101); CHECK(d.local==76 && d.unknown==25 && d.local+d.unknown==101);             // 没有队友时一点不丢
        DotShares fu; fu.complete=true; fu.foreign=10; fu.foreignN=1; fu.unknown[2]=10; fu.unknownN=1;
        d=SplitDot(fu,100); CHECK(d.local==0 && d.unknown==50);
        DotShares f; f.complete=true; f.foreign=10; f.foreignN=1; d=SplitDot(f,100); CHECK(d.local==0 && d.unknown==0);
        DotShares half; half.local[kAilments]=10; half.localN=1; d=SplitDot(half,100); CHECK(d.local==0 && d.unknown==100);   // 链表没走完：整跳说不清
        DotShares zero; zero.complete=true; zero.localN=1; zero.foreignN=1; d=SplitDot(zero,100); CHECK(d.local==50 && d.unknown==0);   // 预计都是 0：按个数
        d=SplitDot(s,0); CHECK(d.local==0 && d.unknown==0);
        DotShares big; big.complete=true; big.local[0]=1e30f; big.localN=1; big.foreign=1; big.foreignN=1; d=SplitDot(big,7); CHECK(d.local==7 && d.unknown==0);
        DotShares nan; nan.complete=true; nan.local[0]=std::nanf(""); nan.localN=1; nan.foreign=5; nan.foreignN=1; d=SplitDot(nan,100); CHECK(d.local==0 && d.unknown==0);
    }
    // 异常触发：游戏积满时阈值按触发次数重算（变大）、次数最多记到 5、剩余值重置为新阈值（实机：出血只有积累、次数一直 0）
    using game::ResistChange; using game::ResistSide;
    auto rc=ResistChange(ResistSide{300,1000,0,false},ResistSide{120,1000,0,false}); CHECK(rc.buildup==180 && rc.procs==0);
    rc=ResistChange(ResistSide{100,1000,0,false},ResistSide{1300,1300,1,true}); CHECK(rc.procs==1 && rc.buildup==100);       // 阈值变大的触发
    rc=ResistChange(ResistSide{100,1000,0,false},ResistSide{1000,1000,1,false}); CHECK(rc.procs==1 && rc.buildup==100);      // 阈值不变的触发
    rc=ResistChange(ResistSide{80,2000,5,false},ResistSide{2000,2000,5,true}); CHECK(rc.procs==1 && rc.buildup==80);         // 次数已到 5
    rc=ResistChange(ResistSide{2000,2000,5,false},ResistSide{2000,2000,5,true}); CHECK(rc.procs==1 && rc.buildup==2000);     // 满条一下打满，只剩标志位
    rc=ResistChange(ResistSide{2000,2000,5,true},ResistSide{2000,2000,5,true}); CHECK(rc.procs==0 && rc.buildup==0);         // 没打到异常
    rc=ResistChange(ResistSide{500,1000,1,false},ResistSide{500,1000,1,false}); CHECK(rc.procs==0 && rc.buildup==0);
    rc=ResistChange(ResistSide{300,1000,1,false},ResistSide{1500,1500,3,true}); CHECK(rc.procs==2 && rc.buildup==1300);     // 一下里触发两次
    rc=ResistChange(ResistSide{300,1000,0,false},ResistSide{200,1200,0,false}); CHECK(rc.procs==0 && rc.buildup==0);        // 阈值被别的效果改了，不猜
    rc=ResistChange(ResistSide{300,1000,2,false},ResistSide{999999,999999,2,false}); CHECK(rc.procs==0 && rc.buildup==0);    // 阈值被改、剩余值重置：不是触发
    rc=ResistChange(ResistSide{1000,1000,0,false},ResistSide{1200,1200,0,false}); CHECK(rc.procs==0 && rc.buildup==0);
    rc=ResistChange(ResistSide{300,1000,4,false},ResistSide{300,1000,2,false}); CHECK(rc.procs==0 && rc.buildup==0);        // 次数倒退 = 换了模块
    rc=ResistChange(ResistSide{300,0,0,false},ResistSide{0,0,0,false}); CHECK(rc.procs==0 && rc.buildup==0);
    w={}; w[0]=std::nanf(""); w[1]=10; game::SplitAilments(w,100,part); CHECK(part[0]+part[1]<=100);
    ui::Settings on; Ledger dots;
    game::Event frost; frost.kind=game::EventKind::Owned; frost.target=4; frost.dot=true; frost.amount=1500; frost.ailmentDamage[1]=1500;
    game::Event frostProc; frostProc.kind=game::EventKind::Owned; frostProc.target=4; frostProc.amount=200; frostProc.direct=true; frostProc.status[1]={300,1,1,true};
    dots.Apply(frostProc,on,1000); dots.Apply(frost,on,1016);
    CHECK(dots.total[Damage]==1700 && dots.total[Dot]==1500 && dots.total[ProcFrost]==1);
    bool white=false, burst=false; for (const auto& p:dots.popups.Entries()) { if (p.ailment<0) white=p.amount==200; if (p.proc && p.ailment==1) burst=p.amount==1500; }
    CHECK(white && burst && dots.popups.Entries().size()==2);
    game::Event mixed; mixed.kind=game::EventKind::Owned; mixed.target=4; mixed.dot=true; mixed.amount=100; mixed.ailmentDamage[2]=40;
    dots.Apply(mixed,on,3000);
    unsigned poison=0, plain=0; for (const auto& p:dots.popups.Entries()) { if (p.dot && p.ailment==2 && p.amount==40) ++poison; if (p.ailment<0 && p.amount==60) ++plain; }
    CHECK(poison==1 && plain==1 && dots.total[Damage]==1800);
    game::Event over=mixed; over.amount=10; over.ailmentDamage[2]=40; Ledger clamp; clamp.Apply(over,on,1000);
    CHECK(clamp.total[Damage]==10 && clamp.popups.Entries().size()==1 && clamp.popups.Entries()[0].amount==10);
    // 伤害数字、异常数字分开关。只关伤害数字：持续伤害照跳、普通伤害不跳；只关异常数字反过来；两个都关全不跳，照样记数
    on.popups=0; Ledger quiet; quiet.Apply(frost,on,1000); CHECK(quiet.popups.Entries().size()==1 && quiet.popups.Entries()[0].dot && quiet.total[Damage]==1500);
    { Ledger l; l.Apply(mixed,on,1000); unsigned d=0, p=0; for (const auto& e:l.popups.Entries()) { if (e.dot && e.ailment==2 && e.amount==40) ++d; if (e.ailment<0) ++p; } CHECK(d==1 && p==0 && l.total[Damage]==100); }
    on.popups=1; on.statusPopups=0;
    { Ledger l; l.Apply(mixed,on,1000); unsigned d=0, p=0; for (const auto& e:l.popups.Entries()) { if (e.ailment>=0) ++d; if (e.ailment<0 && e.amount==60) ++p; } CHECK(d==0 && p==1 && l.total[Damage]==100); }
    on.popups=0; Ledger silent; silent.Apply(frost,on,1000); silent.Apply(mixed,on,1100); CHECK(silent.popups.Entries().empty() && silent.total[Damage]==1600);
    PolledAilments();
}
struct Item { U64 id=0, guard=0; };
void QueueAndIntervals() {
    BoundedQueue<Item,4> small;
    for (U64 i=0;i<4;++i) CHECK(small.Push({i,i^0xABCDEFULL}));
    CHECK(!small.Push({5,6}));
    for (U64 i=0;i<4;++i) { Item out; CHECK(small.Pop(out)); CHECK(out.id==i && out.guard==(i^0xABCDEFULL)); }
    Item empty; CHECK(!small.Pop(empty));
    BoundedQueue<Item,1024> queue;
    constexpr unsigned producers=4, perProducer=20000;
    std::atomic<unsigned> remaining{producers}; std::atomic<U64> accepted{0};
    std::vector<std::thread> threads;
    for (unsigned p=0;p<producers;++p) threads.emplace_back([&,p] {
        for (unsigned n=0;n<perProducer;++n) {
            const U64 id=U64(p)*perProducer+n;
            if (queue.Push({id,id^0xABCD12345678ULL})) ++accepted;
            if (n%127==0) std::this_thread::yield();
        }
        --remaining;
    });
    std::vector<unsigned char> seen(producers*perProducer,0); U64 consumed=0; bool valid=true;
    for (;;) {
        Item item;
        if (queue.Pop(item)) {
            if (item.id>=seen.size() || item.guard!=(item.id^0xABCD12345678ULL)) valid=false;
            else if (seen[static_cast<std::size_t>(item.id)]++) valid=false;
            ++consumed;
        } else if (remaining.load()==0) break;
        else std::this_thread::yield();
    }
    for (auto& thread:threads) thread.join();
    CHECK(valid); CHECK(consumed==accepted.load()); CHECK(consumed>0);
    IntervalGuard interval;
    CHECK(interval.Enter(0x100000)); CHECK(interval.Enter(0x100000)); CHECK(interval.Leave()); CHECK(interval.Leave());
    CHECK(interval.Enter(0x100000)); CHECK(interval.Enter(0x200000)); CHECK(!interval.Leave()); CHECK(!interval.Leave());
    CHECK(interval.Enter(0x300000)); CHECK(interval.Leave()); CHECK(!interval.Enter(3));
    // 周期结算不登记：先记下进入次数，结束时看有没有别的命中进出过、此刻有没有人占着
    IntervalGuard deferred;
    const auto mark = deferred.Entries();
    CHECK(!deferred.MarkIfBusy(0x300000));                           // 没人占着：不记交叠
    CHECK(deferred.Enter(0x100000));                                 // 别的线程的命中进来了
    CHECK(deferred.Entries() == mark + 1);
    CHECK(!deferred.MarkIfBusy(0x100000));                           // 占着的是本线程外层：不算交叠
    CHECK(deferred.MarkIfBusy(0x300000));                            // 周期结算（另一线程）真的扣了血：给占着的命中记上交叠
    CHECK(!deferred.Leave());                                        // 那次命中离开时知道自己不干净
    CHECK(deferred.Enter(0x200000)); CHECK(deferred.Leave());        // 之后的命中不受影响
    CHECK(deferred.Entries() == mark + 2);
    std::printf("QUEUE_STRESS attempted=%u accepted=%llu consumed=%llu duplicate_or_torn=0\n",producers*perProducer,accepted.load(),consumed);
}
}
#include "../source/DmHitGap.h"
static void HitGapTest() {
    dm::hitgap::Trace trace;
    std::atomic<unsigned> budget{2};
    unsigned lines=0;
    auto sink=[&](const char* fmt,auto... values) {
        char row[300]{};
        std::snprintf(row,sizeof row,fmt,values...);
        CHECK(std::strstr(row,"HIT_HP_GAP handle=12 attack=34 weapon=56 expected=100 before=200 after=200"));
        ++lines;
    };
    auto hit=[&](unsigned time,unsigned hp){trace.Observe(time,0x12,34,56,100,200,hp,budget,sink);};
    for (unsigned i=0;i<500;++i) hit(i*250,100);
    CHECK(lines==0);
    hit(130000,200); hit(130500,200); hit(131000,200);
    CHECK(lines==1);
    for(unsigned i=0;i<200;++i) hit(131001+i*10,200);
    CHECK(lines==1);
    hit(140000,200); hit(140100,100); hit(140500,200); hit(141000,200);
    CHECK(lines==1);
    hit(141500,200); hit(146000,200); hit(146500,200); hit(147000,200);
    CHECK(lines==2 && budget==0);
}
int main() {
    HitGapTest();
    NamesAndWire(); BaselinesAndDiscard(); PoiseAndMemory(); PopupAndLedger(); QueueAndIntervals();
    std::printf("RESULT RuntimeTests pass=%u fail=%u\n",checks-failures,failures);
    return failures?1:0;
}
