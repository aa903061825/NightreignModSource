// Offline Steam/RF endpoints, production transport, real durable OS transactions.
#include <Windows.h>
#include <iostream>
#include <map>
#include <memory>
#include <vector>
#include <stdexcept>
#include <cstdarg>
static ULONGLONG testNow=10000;
static ULONGLONG Clock(){return testNow;}
#define GetTickCount64 Clock
#include "abyss_coop.h"
// Only the two guarded session getters see this offline image.
static HMODULE lordImage{};
#define GetModuleHandleW(name) lordImage
#include "abyss_native_lord.h"
#undef GetModuleHandleW
#include "abyss_lord_follow.h"
#define ABYSS_LORD_GUARD_NO_HOOK
#include "abyss_lord_guard.h"
#undef GetTickCount64
using namespace abyss_coop;
static int checks=0;static void Check(bool b,const char* m){++checks;if(!b)throw std::runtime_error(m);}
struct Bus {Id master=100,expedition=200,owner=1;bool live=false,expJoined=false;std::vector<Id> members;std::map<Id,std::string> data,late,lord;std::map<std::pair<Id,Id>,std::string> ack,arena;std::vector<Id> lordWrites;};
// left: this end is out of A (title); loading: back in A, its B not live yet; gen: its A generation.
// seat46: never gets RevenantFix's native B proof (seats 4–6 of a six-player Seamless party).
// inDay: this end's game is in an expedition day (Runtime::ObserveExpedition).
struct End {Bus* b;Id self;bool left=false,loading=false;std::uint64_t gen=0;bool seat46=false,inDay=false;};static End* active;
static Api Endpoint(End& e){
 Api a;a.matchmaking=a.user=&e;
 a.self=[](void* p)->Id{return static_cast<End*>(p)->self;};
 a.owner=[](void* p,Id room)->Id{auto& e=*static_cast<End*>(p);return room==e.b->master||(room==e.b->expedition&&e.b->expJoined)?e.b->owner:0;};
 a.count=[](void* p,Id room){auto& e=*static_cast<End*>(p);return room==e.b->master||(room==e.b->expedition&&e.b->expJoined)?int(e.b->members.size()):0;};
 a.member=[](void* p,Id,int i)->Id{return static_cast<End*>(p)->b->members.at(i);};
 a.data=[](void* p,Id room,const char* key)->const char*{auto& b=*static_cast<End*>(p)->b;return !std::strcmp(key,SettingsKey)?b.data[room].c_str():!std::strcmp(key,LateKey)?b.late[room].c_str():!std::strcmp(key,LordKey)?b.lord[room].c_str():"";};
 a.setData=[](void* p,Id room,const char* key,const char* s){auto& e=*static_cast<End*>(p);if(e.self!=e.b->owner)return false;if(!std::strcmp(key,SettingsKey))e.b->data[room]=s;else if(!std::strcmp(key,LateKey))e.b->late[room]=s;
  else if(!std::strcmp(key,LordKey)){e.b->lord[room]=s;e.b->lordWrites.push_back(room);}return true;};
 a.memberData=[](void* p,Id room,Id member,const char* key)->const char*{auto& b=*static_cast<End*>(p)->b;return (!std::strcmp(key,ArenaKey)?b.arena:b.ack)[{room,member}].c_str();};
 a.setMemberData=[](void* p,Id room,const char* key,const char* s){auto& e=*static_cast<End*>(p);(!std::strcmp(key,ArenaKey)?e.b->arena:e.b->ack)[{room,e.self}]=s;};
 a.transport=[](abyss_reconnect::Snapshot& t){t.savedMaster=active->b->master;t.master=active->left?0:active->b->master;t.expedition=active->b->expedition;t.self=active->self;t.owner=active->b->owner;
  t.nativeLive=active->b->live&&!active->left&&!active->loading&&!active->seat46;t.generation=active->gen;return true;};return a;
}
// Older headers (red samples) have no ObserveExpedition.
template<class R>static void Day(R& r,bool day){if constexpr(requires{r.ObserveExpedition(day);})r.ObserveExpedition(day);}
static void Tick(Runtime& r,End& e){active=&e;Day(r,e.inDay);r.Pump(testNow);}
static void Matrix(int count){
 Bus b;for(int i=count;i>=1;--i)b.members.push_back(i);std::array<End,6> e{};std::array<std::unique_ptr<Runtime>,6> r;
 for(int i=0;i<count;++i){e[i]={&b,Id(i+1)};r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(Endpoint(e[i]));r[i]->SeeLobby(999);Tick(*r[i],e[i]);}
 abyss::Layers layers{};layers[0]=5;layers[8]=1;r[0]->Publish(123+count,layers,Stage::Armed);
 for(int pulse=0;pulse<2;++pulse){testNow+=1000;for(int i=0;i<count;++i)Tick(*r[i],e[i]);}
 for(int i=1;i<count;++i){Check(r[i]->Read().fresh,"guest settings not fresh");if(i<count-1){r[i]->Acknowledge(r[i]->Read().packet,true);Tick(*r[i],e[i]);}}
 Tick(*r[0],e[0]);Check(!r[0]->Read().allAck,"missing receipt skipped");testNow+=21000;Tick(*r[0],e[0]);Check(!r[0]->Read().allAck,"timeout skipped final receipt");
 for(int i=1;i<count;++i){Tick(*r[i],e[i]);r[i]->Acknowledge(r[i]->Read().packet,true);Tick(*r[i],e[i]);}Tick(*r[0],e[0]);Check(r[0]->Read().allAck,"exact frozen roster did not ACK");
 auto original=r[0]->Read().packet;b.live=b.expJoined=true;r[0]->Publish(original.token,layers,Stage::Playing);
 for(int pulse=0;pulse<3;++pulse){testNow+=1000;for(int i=0;i<count;++i){Tick(*r[i],e[i]);r[i]->ObserveGame(true);}}
 original=r[0]->Read().packet;Check(original.master==100&&original.expedition==200&&original.run,"A/B pair not published");
 for(int i=1;i<count;++i){Check(r[i]->Read().fresh,"playing guest lost token");Check(r[i]->Read().party.lobby==200,"run did not select expedition B");}
 testNow+=FreshMs+1000;for(int i=1;i<count;++i){Tick(*r[i],e[i]);Check(r[i]->Read().retained,"expired pulse revoked live run");}
 auto late=std::make_unique<Runtime>();late->AttachForTest(Endpoint(e[count-1]));Tick(*late,e[count-1]);Check(!late->Read().fresh,"frozen pulse authorized restart");
 testNow+=1000;Tick(*r[0],e[0]);Tick(*late,e[count-1]);Check(late->Read().fresh&&SameConfig(late->Read().packet,original),"rejoin lost original config");
 b.owner=2;b.members.erase(std::find(b.members.begin(),b.members.end(),1));testNow+=1000;Tick(*r[1],e[1]);Check(r[1]->Read().fresh&&SameConfig(r[1]->Read().packet,original),"successor discarded original config");
 for(int i=2;i<count;++i){Tick(*r[i],e[i]);Check(r[i]->Read().retained||r[i]->Read().fresh,"owner migration interrupted guest");}
 b.members.push_back(1);std::reverse(b.members.begin(),b.members.end());auto returned=std::make_unique<Runtime>();returned->AttachForTest(Endpoint(e[0]));Tick(*returned,e[0]);testNow+=1000;Tick(*r[1],e[1]);Tick(*returned,e[0]);Check(returned->Read().fresh&&returned->Read().packet.run==original.run,"original host restarted into other run");
 b.live=false;auto ordinary=std::make_unique<Runtime>();ordinary->AttachForTest(Endpoint(e[0]));for(int p=0;p<3;++p){testNow+=1000;Tick(*ordinary,e[0]);}Check(!ordinary->Read().fresh,"ordinary room inherited saved playing run");
 b.master=300;b.expedition=400;b.live=true;b.data[400]=Encode(original);auto wrong=std::make_unique<Runtime>();wrong->AttachForTest(Endpoint(e[0]));for(int p=0;p<3;++p){testNow+=1000;Tick(*wrong,e[0]);}Check(!wrong->Read().fresh,"foreign lobby token accepted");
 b.master=100;b.expedition=200;Packet forged=original;forged.owner=2;forged.lobby=200;forged.layers[1]=1;forged.sequence+=100;b.data[200]=Encode(forged);Tick(*returned,e[0]);Check(!returned->Read().fresh&&!returned->Read().retained,"same token accepted forged config");
}
// A member quits to the title mid-run and reconnects: its exit from A is counted, the
// hub seen while loading is held, the next live day consumes it; the run's own end is not held.
static void Rejoin(){
 testNow+=RejoinHoldMs;Bus b;b.members={2,1};End host{&b,1},guest{&b,2};Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 Tick(h,host);Tick(g,guest);abyss::Layers layers{};layers[0]=5;layers[8]=1;h.Publish(4242,layers,Stage::Armed);
 for(int p=0;p<2;++p){testNow+=1000;Tick(h,host);Tick(g,guest);}
 g.Acknowledge(g.Read().packet,true);Tick(g,guest);Tick(h,host);
 b.live=b.expJoined=true;h.Publish(4242,layers,Stage::Playing);h.ObserveNativeStart(4242);g.ObserveNativeStart(4242);
 for(int p=0;p<5;++p){testNow+=1000;Tick(h,host);Tick(g,guest);h.ObserveGame(true);g.ObserveGame(true);}
 const auto run=g.Read();Check(run.fresh&&run.packet.stage==Stage::Playing&&run.packet.token==4242,"rejoin fixture not playing");
 Check(run.rejoinSerial==0,"live run counted an exit");
 Check(!HoldForRejoin(run,4242,0,true,0,0,testNow),"live run held");
 // Quit to the title: out of A, no live B.
 guest.left=true;testNow+=1000;Tick(h,host);Tick(g,guest);auto out=g.Read();
 Check(out.rejoinSerial==1&&out.retained&&out.packet.token==4242,"exit from A not counted");
 Check(HoldForRejoin(out,4242,0,true,0,0,testNow),"title exit not held");
 Check(!HoldForRejoin(out,4242,0,false,0,0,testNow),"unconfirmed run held");
 Check(!HoldForRejoin(out,4243,0,true,0,0,testNow),"other run held");
 Check(!HoldForRejoin(out,4242,777,true,0,0,testNow),"new local session held");
 Check(!HoldForRejoin(out,4242,0,true,1,0,testNow),"consumed exit held");
 Check(HoldForRejoin(out,4242,0,true,0,testNow-RejoinHoldMs+1,testNow),"hold ended early");
 Check(!HoldForRejoin(out,4242,0,true,0,testNow-RejoinHoldMs,testNow),"hold outlived its window");
 // Back in A (new generation), B still loading: the hub here is the reconnect.
 guest.left=false;guest.loading=true;guest.gen=1;testNow+=1000;Tick(h,host);Tick(g,guest);auto load=g.Read();
 Check(load.rejoinSerial==1&&(load.fresh||load.retained)&&load.party.owner==1&&
  (load.party.lobby==b.master||load.party.lobby==b.expedition),"reconnect load lost the run");
 Check(HoldForRejoin(load,4242,0,true,0,testNow-1000,testNow),"reconnect load not held");
 // gbe owner failover: the room's owner may come back as a member, so its exit is held too;
 // a solo owner's run has nobody to carry it on.
 auto own=load;own.party.owner=own.party.self;Check(HoldForRejoin(own,4242,0,true,0,0,testNow),"room owner's exit not held");
 auto solo=own;solo.packet.rosterCount=1;Check(!HoldForRejoin(solo,4242,0,true,0,0,testNow),"solo owner held");
 auto off=load;off.packet.stage=Stage::Off;Check(!HoldForRejoin(off,4242,0,true,0,0,testNow),"owner Off held");
 auto ended=load;ended.terminal=true;Check(!HoldForRejoin(ended,4242,0,true,0,0,testNow),"terminal run held");
 // B live again: same exit, resumed run.
 guest.loading=false;testNow+=1000;Tick(h,host);Tick(g,guest);auto back=g.Read();
 Check(back.fresh&&back.rejoinSerial==1&&back.packet.token==4242,"resumed run not fresh");
 Check(!HoldForRejoin(back,4242,0,true,1,0,testNow),"resumed exit held again");
 // A missed gap still shows as a new A generation.
 guest.gen=2;testNow+=1000;Tick(h,host);Tick(g,guest);Check(g.Read().rejoinSerial==2,"generation-only exit missed");
 // The run's own end keeps A: no new exit.
 b.live=false;for(int p=0;p<2;++p){testNow+=1000;Tick(h,host);Tick(g,guest);}
 Check(g.Read().rejoinSerial==2,"expedition end counted as an exit");
 Check(!HoldForRejoin(g.Read(),4242,0,true,2,0,testNow),"expedition end held");
 // Revocation clears the count.
 g.Block(4242);testNow+=1000;Tick(g,guest);Check(g.Read().rejoinSerial==0&&g.Read().terminal,"blocked run kept its exit");
}
// the room's owner quits mid-run, gbe failover makes the member the successor, the
// old owner restarts and rejoins. Its exit is held like a member's (and waits for the exit count
// when the hub flag beats the pump); its own persisted tombstone of this run (an older build
// settled it at the hub) yields once its game is back in the run's native B. Another config does not.
static void OwnerRejoin(const std::filesystem::path& root){
 testNow+=UnknownGraceMs+RejoinHoldMs;runStore.Configure(root);
 Bus b;b.members={2,1};End host{&b,1},guest{&b,2};Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 Tick(h,host);Tick(g,guest);abyss::Layers layers{};layers[0]=5;layers[8]=1;h.Publish(4343,layers,Stage::Armed);
 for(int p=0;p<2;++p){testNow+=1000;Tick(h,host);Tick(g,guest);}
 g.Acknowledge(g.Read().packet,true);Tick(g,guest);Tick(h,host);
 b.live=b.expJoined=true;h.Publish(4343,layers,Stage::Playing);h.ObserveNativeStart(4343);g.ObserveNativeStart(4343);
 for(int p=0;p<5;++p){testNow+=1000;Tick(h,host);Tick(g,guest);h.ObserveGame(true);g.ObserveGame(true);}
 const auto original=h.Read().packet;
 Check(original.stage==Stage::Playing&&original.rosterCount==2&&original.run&&h.Read().party.self==h.Read().party.owner&&g.Read().fresh,"owner fixture not playing");
 // Out of B first, still in A: no exit counted yet; a hub sighting now waits for the pump.
 host.loading=true;testNow+=1000;Tick(h,host);auto leaving=h.Read();
 Check(leaving.rejoinSerial==0&&leaving.retained&&!leaving.nativeLive&&leaving.party.self==leaving.party.owner,"owner leaving B lost the run");
 Check(!HoldForRejoin(leaving,4343,4343,true,0,0,testNow),"uncounted exit held");
 Check(AwaitExitCount(leaving,4343,4343,true,0,0,testNow),"hub sighting before the exit count settled at once");
 Check(AwaitExitCount(leaving,4343,4343,true,0,testNow-ExitCountGraceMs+1,testNow),"exit-count wait ended early");
 Check(!AwaitExitCount(leaving,4343,4343,true,0,testNow-ExitCountGraceMs,testNow),"exit-count wait outlived its window");
 Check(!AwaitExitCount(leaving,4343,4343,false,0,0,testNow),"unconfirmed run waited");
 Check(!AwaitExitCount(leaving,4344,4343,true,0,0,testNow),"other run waited");
 Check(!AwaitExitCount(leaving,4343,777,true,0,0,testNow),"new local session waited");
 auto inB=leaving;inB.nativeLive=true;Check(!AwaitExitCount(inB,4343,4343,true,0,0,testNow),"player still in B waited");
 auto ended=leaving;ended.terminal=true;Check(!AwaitExitCount(ended,4343,4343,true,0,0,testNow),"terminal run waited");
 auto solo=leaving;solo.packet.rosterCount=1;Check(!AwaitExitCount(solo,4343,4343,true,0,0,testNow),"solo owner waited");
 // Out of A (quit to the title): the owner's exit is held like a member's.
 host.loading=false;host.left=true;testNow+=1000;Tick(h,host);auto out=h.Read();
 Check(out.rejoinSerial==1&&out.retained&&out.party.self==out.party.owner,"owner exit from A not counted");
 Check(HoldForRejoin(out,4343,4343,true,0,0,testNow),"owner title exit not held");
 Check(!AwaitExitCount(out,4343,4343,true,0,0,testNow),"counted exit still waiting");
 Check(AwaitExitCount(out,4343,4343,true,1,0,testNow),"second exit after a resume did not wait for its count");
 solo=out;solo.packet.rosterCount=1;Check(!HoldForRejoin(solo,4343,4343,true,0,0,testNow),"solo owner held");
 // An older build settled at that hub: its Block left a tombstone of this run (no room left to revoke in).
 h.Block(4343);testNow+=1000;Tick(h,host);Packet saved;
 Check(h.Read().terminal&&runStore.LoadConfig(1,100,saved)&&saved.stage==Stage::Off&&saved.run==original.run&&!saved.token,"owner settle left no tombstone");
 // gbe failover: the member succeeds with the original config.
 b.owner=2;b.members={2};for(int p=0;p<3;++p){testNow+=1000;Tick(g,guest);}
 Check(g.Read().fresh&&SameConfig(g.Read().packet,original)&&g.Read().party.owner==2,"successor dropped the run");
 // The old owner restarts: back in A, its B still loading -> nothing adopted yet.
 b.members={2,1};End back{&b,1};back.loading=true;back.gen=1;Runtime r;r.AttachForTest(Endpoint(back));
 for(int p=0;p<3;++p){testNow+=1000;Tick(g,guest);Tick(r,back);}
 Check(!r.Read().fresh&&!r.Read().retained,"restarted owner adopted the run outside B");
 // B live again: the tombstone of this very run yields to native B proof.
 back.loading=false;for(int p=0;p<7;++p){testNow+=1000;Tick(g,guest);Tick(r,back);}
 const auto rejoined=r.Read();
 Check(rejoined.fresh&&rejoined.packet.token==4343&&SameConfig(rejoined.packet,original)&&rejoined.party.owner==2&&rejoined.nativeLive&&ClientAllowed(rejoined,0,false),"restarted owner did not re-arm its run");
 Check(runStore.LoadConfig(1,100,saved)&&saved.stage==Stage::Playing&&SameConfig(saved,original),"re-armed run did not replace the tombstone");
 // The tombstone still refuses another config in that same B.
 auto off=original;off.stage=Stage::Off;off.token=0;Check(runStore.SaveConfig(off,1),"tombstone rewrite failed");
 Packet forged=g.Read().packet;forged.layers[1]=1;forged.owner=2;forged.lobby=200;forged.sequence+=100;
 Runtime f;f.AttachForTest(Endpoint(back));
 for(int p=0;p<4;++p){++forged.sequence;b.data[200]=Encode(forged);testNow+=1000;Tick(f,back);}
 Check(!f.Read().fresh&&!f.Read().retained,"tombstone yielded to a forged config");
 // Nor does a different run in that same B.
 Packet other=forged;other.layers=original.layers;other.run=original.run+1;
 Runtime o;o.AttachForTest(Endpoint(back));
 for(int p=0;p<4;++p){++other.sequence;b.data[200]=Encode(other);testNow+=1000;Tick(o,back);}
 Check(!o.Read().fresh&&!o.Read().retained,"tombstone yielded to another run");
}
// Also builds against the d8136c6b headers (red sample): absent pieces fall back to its rule.
template<class S>static bool Followed(const S& s){if constexpr(requires{s.followed;})return s.followed;else return false;}
template<class S>static bool Allowed(const S& s,std::uint32_t previous,bool confirmed){
 if constexpr(requires{ClientAllowed(s,previous,confirmed);})return ClientAllowed(s,previous,confirmed);
 else return (s.fresh||s.retained)&&s.packet.token&&s.packet.stage!=Stage::Off&&
  (s.packet.stage!=Stage::Playing||s.nativeLive||(previous==s.packet.token&&confirmed&&s.retained));
}
// Six-player Seamless: seats 1–3 get native B, seats 4..count never do. Every member armed
// the proposal in A and must keep the same 永夜 run through Departing -> Playing.
static void Party46(int count,bool seat4Arms){
 testNow+=UnknownGraceMs+RejoinHoldMs;Bus b;for(int i=count;i>=1;--i)b.members.push_back(Id(i));
 std::array<End,6> e{};std::array<std::unique_ptr<Runtime>,6> r;const std::uint32_t token=5000+count*10+(seat4Arms?1:0);
 for(int i=0;i<count;++i){e[i]={&b,Id(i+1)};e[i].seat46=i>=3;r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(Endpoint(e[i]));Tick(*r[i],e[i]);}
 auto pulse=[&](int from,bool game){testNow+=1000;for(int i=from;i<count;++i){Tick(*r[i],e[i]);if(game)r[i]->ObserveGame(true);}};
 auto arms=[&](int i){return i!=3||seat4Arms;};
 abyss::Layers layers{};layers[0]=5;layers[8]=1;r[0]->Publish(token,layers,Stage::Armed);
 for(int p=0;p<3;++p)pulse(0,false);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.fresh&&s.packet.token==token&&s.packet.stage==Stage::Armed&&s.party.lobby==100,"member missed the proposal in A");if(arms(i))r[i]->Acknowledge(s.packet,true);}
 pulse(0,false);
 b.live=b.expJoined=true;r[0]->Publish(token,layers,Stage::Departing);
 for(int p=0;p<4;++p)pulse(0,false);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.fresh&&s.packet.token==token&&s.packet.stage==Stage::Departing,"member lost the departing run");
  Check(s.party.lobby==(i<3?200:100),"departure picked the wrong room");if(arms(i))r[i]->Acknowledge(s.packet,true);}
 r[0]->Publish(token,layers,Stage::Playing);
 for(int p=0;p<4;++p)pulse(0,true);
 const auto host=r[0]->Read().packet;Check(host.stage==Stage::Playing&&host.master==100&&host.expedition==200&&host.run&&host.rosterCount==unsigned(count),"owner did not publish the A/B run");
 for(int i=1;i<count;++i){auto s=r[i]->Read();
  if(!arms(i)){Check(!s.fresh&&!s.retained&&!Followed(s)&&!Allowed(s,token,true),"unarmed seat in the hub followed the run");continue;}
  Check(s.fresh&&s.packet.token==token&&s.packet.stage==Stage::Playing&&SameConfig(s.packet,host)&&Allowed(s,token,true),"member lost 永夜 when the run began");
  if(i<3)Check(s.nativeLive&&s.party.lobby==200,"native seat changed route");
  else Check(!s.nativeLive&&s.party.lobby==100&&Followed(s),"seat 4-6 not following");
  r[i]->Acknowledge(s.packet,true);}
 // Everyone's game reaches the day. A seat 4 that never armed in the hub now adopts the run
 // (its import/parameters were late); it imports the token for the first time (previous 0).
 for(int i=0;i<count;++i)e[i].inDay=true;
 for(int p=0;p<3;++p)pulse(0,true);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.fresh&&SameConfig(s.packet,host)&&Allowed(s,token,true),"member lost 永夜 in the day");
  if(i>=3)Check(Followed(s)&&Allowed(s,0,true),"seat 4-6 in the day did not adopt the run");}
 if(!seat4Arms)return;
 // A seat 4 that restarts mid-run has no hub arming: back in the hub it stays out; once its
 // game is in the expedition day again it adopts the same run.
 End restarted=e[3];restarted.inDay=false;auto late=std::make_unique<Runtime>();late->AttachForTest(Endpoint(restarted));
 for(int p=0;p<3;++p){pulse(0,true);Tick(*late,restarted);}Check(!late->Read().fresh&&!late->Read().retained,"restarted seat 4 in the hub adopted a Playing run");
 restarted.inDay=true;for(int p=0;p<5;++p){pulse(0,true);Tick(*late,restarted);} // the owner publishes every 3 s
 Check(late->Read().fresh&&Followed(late->Read())&&SameConfig(late->Read().packet,host)&&Allowed(late->Read(),0,true),"restarted seat 4 back in the day lost the run");
 // The owner's heartbeat stops: everyone holds within UnknownGraceMs; past it seats 2–3 hold, and
 // seats 4–6 hold while their game is in the expedition, suspending only once it is not.
 for(int p=0;p<9;++p)pulse(1,true);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.retained&&s.packet.token==token&&Allowed(s,token,true),"short owner gap dropped 永夜");}
 for(int p=0;p<13;++p)pulse(1,true);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.retained&&Allowed(s,token,true),i<3?"native seat dropped a confirmed run":"seat 4-6 in the expedition dropped 永夜 on a long owner gap");}
 for(int i=3;i<count;++i)e[i].inDay=false;
 pulse(1,true);
 for(int i=3;i<count;++i){auto s=r[i]->Read();Check(!s.fresh&&!s.retained&&!Allowed(s,token,true),"seat 4-6 out of the expedition held a silent run");}
 for(int i=3;i<count;++i)e[i].inDay=true;
 for(int p=0;p<4;++p)pulse(0,true);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check(s.fresh&&s.packet.token==token&&Allowed(s,token,true)&&(i<3||Followed(s)),"heartbeat return did not restore the run");}
 // The owner leaves; seat 2 (native) succeeds with the original config and seats 4–6 follow it.
 b.owner=2;b.members.erase(std::find(b.members.begin(),b.members.end(),Id(1)));
 for(int p=0;p<5;++p)pulse(1,true);
 for(int i=1;i<count;++i){auto s=r[i]->Read();Check((s.fresh||s.retained)&&s.party.owner==2&&SameConfig(s.packet,host)&&Allowed(s,token,true),"migration lost the run");
  if(i>=3)Check(s.fresh&&Followed(s),"seat 4-6 did not follow the successor");}
 // An explicit Off for this run retires it everywhere.
 r[1]->Disarm();pulse(1,true);
 for(int i=2;i<count;++i){auto s=r[i]->Read();Check(s.terminal&&!s.fresh&&!s.retained&&!Followed(s)&&!Allowed(s,token,true),"owner Off left a seat armed");}
 for(int p=0;p<3;++p)pulse(1,true);
 for(int i=2;i<count;++i){auto s=r[i]->Read();Check(!s.fresh&&!s.retained&&!Followed(s)&&!Allowed(s,token,true),"retired run came back");}
}
template<class S>static int Missing(const S& s){if constexpr(requires{s.rosterMissing;})return s.rosterMissing;else return -1;}
// A player who enters the room after the owner's confirm (the native wait can last minutes;
//  a swap there ran plain 深夜), or whom the game puts into the running expedition lobby,
// joins the run as late: the owner publishes them beside the frozen proposal, they arm like everyone
// else, and members who armed before keep the same config and receipts.
static void LateJoinReconfirm();
static void LateJoin(bool seat46){
 testNow+=UnknownGraceMs+RejoinHoldMs;Bus b;b.members={3,2,1};std::array<End,5> e{};std::array<std::unique_ptr<Runtime>,5> r;
 for(int i=0;i<5;++i){e[i]={&b,Id(i+1)};e[i].seat46=i>=3&&(i!=3||seat46);r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(Endpoint(e[i]));}
 auto pulse=[&](int n,bool game=false){testNow+=1000;for(int i=0;i<n;++i){Tick(*r[i],e[i]);if(game)r[i]->ObserveGame(true);}};
 pulse(3);abyss::Layers layers{};layers[0]=5;layers[8]=1;const std::uint32_t token=7001;r[0]->Publish(token,layers,Stage::Armed);
 for(int p=0;p<3;++p)pulse(3);
 Check(Missing(r[0]->Read())==0&&r[0]->Read().packet.rosterCount==3&&r[0]->Read().packet.lateCount==0,"roster missed a member present at the confirm");
 for(int i=1;i<3;++i){auto s=r[i]->Read();Check(s.fresh&&s.packet.token==token,"member missed the proposal");r[i]->Acknowledge(s.packet,true);}
 pulse(3);pulse(3);Check(r[0]->Read().allAck,"frozen roster did not ACK");
 const auto before=r[0]->Read().packet;
 b.members={4,3,2,1};for(int p=0;p<5;++p)pulse(4); // its first sighting waits for the next 3 s heartbeat
 const auto host=r[0]->Read();
 Check(Missing(host)==0&&host.packet.rosterCount==3&&host.packet.lateCount==1&&host.packet.late[0]==4,"owner did not add the member who joined after the confirm");
 Check(SameConfig(host.packet,before)&&Ack(host.packet)==Ack(before),"late member changed the armed proposal");
 Check(!host.allAck,"late member counted before its receipt");
 for(int i=1;i<3;++i){auto s=r[i]->Read();Check(s.fresh&&!s.terminal&&SameConfig(s.packet,before)&&s.packet.Member(4),"armed member lost the proposal when a late member joined");}
 {auto s=r[3]->Read();Check(s.fresh&&s.packet.token==token&&s.packet.Member(4)&&!s.packet.InRoster(4)&&Allowed(s,0,false),"late member did not get the proposal");r[3]->Acknowledge(s.packet,true);}
 pulse(4);pulse(4);Check(r[0]->Read().allAck,"late member's receipt not counted");
 b.live=b.expJoined=true;r[0]->Publish(token,layers,Stage::Departing);
 for(int p=0;p<4;++p)pulse(4);
 for(int i=1;i<4;++i){auto s=r[i]->Read();Check(s.fresh&&s.packet.token==token&&s.packet.stage==Stage::Departing&&s.packet.Member(4),"member lost the departing run");r[i]->Acknowledge(s.packet,true);}
 r[0]->Publish(token,layers,Stage::Playing);
 for(int p=0;p<4;++p)pulse(4,true);
 const auto playing=r[0]->Read().packet;Check(playing.stage==Stage::Playing&&playing.lateCount==1&&playing.Member(4),"owner dropped the late member when the run began");
 for(int i=1;i<4;++i){auto s=r[i]->Read();Check(s.fresh&&SameConfig(s.packet,playing)&&Allowed(s,token,true),"member lost 永夜 when the run began");
  if(i==3&&seat46)Check(Followed(s),"late seat 4 not following");r[i]->Acknowledge(s.packet,true);}
 for(int i=0;i<4;++i)e[i].inDay=true;
 for(int p=0;p<3;++p)pulse(4,true);
 for(int i=1;i<4;++i){auto s=r[i]->Read();Check(s.fresh&&SameConfig(s.packet,playing)&&Allowed(s,token,true),"member lost 永夜 in the day");}
 // Someone the game puts into the running expedition lobby plays this world too: late, and 永夜.
 b.members={5,4,3,2,1};e[4].inDay=true;for(int p=0;p<5;++p)pulse(5,true);
 {const auto h=r[0]->Read();Check(Missing(h)==0&&h.packet.lateCount==2&&h.packet.Member(5)&&SameConfig(h.packet,playing)&&Ack(h.packet)==Ack(playing),"owner did not add the member who joined the running expedition");}
 {auto s=r[4]->Read();Check(s.fresh&&s.packet.token==token&&SameConfig(s.packet,playing)&&s.packet.Member(5)&&Followed(s)&&Allowed(s,0,true),"member who joined the running expedition did not take the run");}
 for(int i=1;i<4;++i){auto s=r[i]->Read();Check(s.fresh&&SameConfig(s.packet,playing)&&Allowed(s,token,true),"member lost 永夜 when another joined the running expedition");}
 b.members={4,3,2,1};
 End restarted=e[3];auto again=std::make_unique<Runtime>();again->AttachForTest(Endpoint(restarted));
 for(int p=0;p<5;++p){pulse(4,true);Tick(*again,restarted);}
 Check(again->Read().fresh&&(!seat46||Followed(again->Read()))&&SameConfig(again->Read().packet,playing)&&Allowed(again->Read(),0,true),"restarted late member lost the run");
 if(seat46)LateJoinReconfirm();
}
// Before the run begins the owner may still confirm again: the new roster has everyone, no late list.
static void LateJoinReconfirm(){
 testNow+=UnknownGraceMs+RejoinHoldMs;Bus b;b.members={3,2,1};std::array<End,4> e{};std::array<std::unique_ptr<Runtime>,4> r;
 for(int i=0;i<4;++i){e[i]={&b,Id(i+1)};e[i].seat46=i>=3;r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(Endpoint(e[i]));}
 auto pulse=[&](int n){testNow+=1000;for(int i=0;i<n;++i)Tick(*r[i],e[i]);};
 pulse(3);abyss::Layers layers{};layers[0]=5;layers[8]=1;r[0]->Publish(7101,layers,Stage::Armed);
 for(int p=0;p<3;++p)pulse(3);
 b.members={4,3,2,1};for(int p=0;p<5;++p)pulse(4);
 Check(r[0]->Read().packet.lateCount==1&&r[3]->Read().fresh,"late member missing before the new confirm");
 r[0]->Disarm();pulse(4);r[0]->Publish(7102,layers,Stage::Armed);for(int p=0;p<5;++p)pulse(4);
 const auto s=r[3]->Read();
 Check(Missing(r[0]->Read())==0&&r[0]->Read().packet.rosterCount==4&&r[0]->Read().packet.lateCount==0&&s.fresh&&s.packet.token==7102&&s.packet.InRoster(4),"new confirm left the late member out");
}
// The late list's own key: only this exact proposal's list attaches; anything else leaves none.
static void LateWire(){
 Packet p;p.lobby=p.master=100;p.owner=p.origin=1;p.sequence=1;p.stage=Stage::Armed;p.token=7001;p.run=99;p.roster={1,2,3};p.rosterCount=3;
 Check(!Encode(p).empty(),"late wire fixture does not encode");
 Check(EncodeLate(p).empty(),"empty late list encoded");
 Check(p.AddLate(4)&&!p.AddLate(4)&&!p.AddLate(2)&&!p.AddLate(0)&&p.AddLate(5)&&p.lateCount==2,"late list accepted a duplicate or a roster member");
 const auto wire=EncodeLate(p);Check(wire=="L1:7001:99:4,5","late list wire changed");
 Packet q=p;q.late={};q.lateCount=0;Check(AttachLate(wire,q)&&q.lateCount==2&&q.Member(4)&&q.Member(5)&&!q.InRoster(4),"late list did not round-trip");
 auto other=q;other.token=7002;Check(!AttachLate(wire,other)&&other.lateCount==0&&!other.Member(4),"another token's late list attached");
 other=q;other.run=98;Check(!AttachLate(wire,other)&&other.lateCount==0,"another run's late list attached");
 for(const char* bad:{"","L1:7001:99:","L1:7001:99:4,","L1:7001:99:,4","L2:7001:99:4","L1:7001:99:4,4","L1:7001:99:2","L1:7001:99:0","L1:7001:99:4:5","L1:7001:99:4,5,6,7,8,9,10"}){
  auto x=q;Check(!AttachLate(bad,x)&&x.lateCount==0,"malformed late list attached");}
 auto six=p;six.late={};six.lateCount=0;Check(AttachLate("L1:7001:99:4,5,6,7,8,9",six)&&six.lateCount==6,"six late members refused");
 auto bare=p;bare.late={};bare.lateCount=0;
 Check(SameConfig(p,q)&&SameConfig(p,bare)&&Encode(p)==Encode(bare)&&Ack(p)==Ack(bare),"late list leaked into the proposal identity");
}
//  third LAN test: a rejoiner generates the expedition world (and draws its red-skin
// enemies) on its own game before its room poll re-arms the run. The world-generation hook asks
// two things at that moment: which Playing run this player would be loading, and whether
// RevenantFix's A/B proves the world is that run's.
static std::vector<std::string> lordLog;
static void LordLog(const char* fmt,...){
 char line[512]{};va_list args;va_start(args,fmt);vsnprintf(line,sizeof line,fmt,args);va_end(args);
 lordLog.emplace_back(line);
}
static void RejoinLord(){
 using namespace abyss_native_lord;
 // Production Slot/Read/Write on a private session, with two matching getter signatures.
 std::array<unsigned char,256> session{};std::vector<unsigned char> image(getEverdarkRva+16);
 lordImage=reinterpret_cast<HMODULE>(image.data());
 const auto data=reinterpret_cast<std::uintptr_t>(session.data());std::memcpy(image.data()+256,&data,sizeof data);
 const auto getter=[&](int rva,const unsigned char* tail){
  const int disp=256-rva-7;auto p=image.data()+rva;
  std::memcpy(p,getterHead,3);std::memcpy(p+3,&disp,4);std::memcpy(p+7,tail,8);
 };
 getter(getLordRva,getLordTail);getter(getEverdarkRva,getEverdarkTail);
 const auto reset=[&](){session.fill(0xCC);session[0xDF]=0xFF;session[0xE0]=0;};
 const auto checkSession=[&](bool written){
  auto expect=session;expect.fill(0xCC);expect[0xDF]=written?2:0xFF;expect[0xE0]=written?1:0;
  Check(session==expect,"wrong session bytes at map read");
 };
 reset();Bus b;b.members={1,2};End host{&b,1},guest{&b,2};guest.loading=true;
 Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 const auto load=[&](Runtime& r,End& e,unsigned map,WorldProof expected,const char* edge){
  active=&e;Packet p;WorldLord lord;bool live=false;abyss_reconnect::Snapshot t{};
  const bool bridged=r.WorldGenerationCandidate(p,live,&lord)&&r.TransportNow(t);
  if(e.loading)t.expedition=0; // RF has not committed B on restart
  const auto proof=bridged?WorldGenerationProof(p,live,t):WorldProof::None;
  Check(proof==expected,"unexpected world proof");
  lordLog.clear();abyss_lord_follow::AtWorld(map,p,proof,t,lord,LordLog);
  Check(lordLog.size()==1,"expected one follow decision per world");
  Check(lordLog[0].starts_with(std::string("ABYSS_NIGHTLORD_FOLLOW|edge=")+edge+"|source=world_generation|"),lordLog[0].c_str());
 };
 constexpr unsigned m19=0x13000000,m16=0x10000000,token=1807196001;
 // Ordinary 深夜: even a leftover valid LordKey must not authorize a write.
 b.lord[100]="N1:1233063545:1:0";Tick(h,host);Tick(g,guest);
 load(g,guest,m19,WorldProof::None,"no_proven_run");checkSession(false);
 abyss::Layers layers{};layers[0]=5;h.Publish(token,layers,Stage::Armed);Tick(h,host);
 b.live=b.expJoined=true;h.Publish(token,layers,Stage::Playing);h.ObserveNativeStart(token);
 h.SetLocalLord(token,2,1);Tick(h,host);Tick(g,guest);
 Check(b.lordWrites==std::vector<Id>{200}&&b.lord[200]=="N1:1807196001:2:1","B did not receive the first value");
 load(g,guest,m19,WorldProof::None,"no_proven_run");checkSession(false);
 testNow+=1000;Tick(h,host);Tick(g,guest);
 load(g,guest,m19,WorldProof::MasterRoom,"token_mismatch");checkSession(false);
 testNow+=3999;Tick(h,host);Check(b.lordWrites.size()==1,"extra lord write before 5 s");
 ++testNow;Tick(h,host);Tick(g,guest);
 Check(b.lordWrites==std::vector<Id>{200,100}&&b.lord[100]==b.lord[200],"A did not get B's refresh");
 Check(!g.Read().fresh&&!g.Read().retained&&g.Read().party.lobby==100,"restart already armed or in B");
 // Day 3 restart: the map sees the owner's Everdark lord while the room poll still sees only A.
 load(g,guest,m19,WorldProof::MasterRoom,"written");checkSession(true);
 load(g,guest,m19,WorldProof::MasterRoom,"matched");checkSession(true);
 reset();load(h,host,m19,WorldProof::NativeB,"local_owner");checkSession(false);
 b.owner=2;load(g,guest,m19,WorldProof::MasterRoom,"owner_mismatch");checkSession(false);b.owner=1;
 testNow+=200;Tick(h,host);Check(b.lordWrites.size()==2,"mirror triggered an immediate B rewrite");
 testNow+=4800;Tick(h,host);Check(b.lordWrites==std::vector<Id>{200,100,200},"5 s cadence or B refresh changed");
 testNow+=1001; // 6001 ms since the last advancing A heartbeat in the guest snapshot
 load(g,guest,m19,WorldProof::MasterRoom,"stale_master");checkSession(false);
 guest.loading=false;Tick(g,guest);
 load(g,guest,m16,WorldProof::NativeB,"written");checkSession(true);
 testNow+=3000;Tick(h,host);Tick(g,guest);
 const auto s=g.Read();Check(s.fresh&&s.packet.token==token,"field fixture did not arm");
 for(int day=1;day<=3;++day){
  reset();abyss::ExpeditionObservation o{};o.known=true;o.day1=day==1;o.day2=day==2;o.day3=day==3;
  abyss_lord_follow::FollowOwnerLord(g,LordLog,s,o);checkSession(day!=3);
 }
 g.Block(token);load(g,guest,m16,WorldProof::None,"no_proven_run");checkSession(false);
}
#include "wrong_lord_guard_test.inc"
static void WorldProofCases(){
 Packet p;p.lobby=p.master=100;p.owner=p.origin=1;p.token=88;p.run=4242001;p.stage=Stage::Playing;p.expedition=200;p.roster={1,2};p.rosterCount=2;
 abyss_reconnect::Snapshot t{};t.self=2;t.savedMaster=100;t.master=100;t.expedition=200;t.nativeLive=1;
 Check(WorldGenerationProof(p,false,t)==WorldProof::NativeB,"native B of this run not proof");
 auto x=t;x.expedition=201;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"another expedition B proved the run");
 x=t;x.master=300;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"B under another A proved the run");
 x=t;x.nativeLive=0;Check(WorldGenerationProof(p,true,x)==WorldProof::MasterRoom,"owner's live room A not proof while B loads");
 Check(WorldGenerationProof(p,false,x)==WorldProof::None,"room A without a live heartbeat proved the run");
 x.expedition=0;Check(WorldGenerationProof(p,true,x)==WorldProof::MasterRoom,"room A before RevenantFix knows B not proof");
 x.expedition=201;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"room A with another B proved the run");
 x=t;x.nativeLive=0;x.master=0;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"title (out of A) proved the run");
 x=t;x.savedMaster=300;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"another saved A proved the run");
 x=t;x.self=9;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"player outside the roster proved the run");
 x=t;x.self=0;Check(WorldGenerationProof(p,true,x)==WorldProof::None,"unknown self proved the run");
 auto q=p;q.stage=Stage::Departing;Check(WorldGenerationProof(q,true,t)==WorldProof::None,"departing proposal used at world generation");
 q=p;q.stage=Stage::Off;Check(WorldGenerationProof(q,true,t)==WorldProof::None,"Off run used at world generation");
 q=p;q.expedition=0;Check(WorldGenerationProof(q,true,t)==WorldProof::None,"run without B used at world generation");
 q=p;q.token=0;Check(WorldGenerationProof(q,true,t)==WorldProof::None,"tokenless run used at world generation");
}
static bool Candidate(Runtime& r,End& e,Packet& p,bool& live,WorldProof& proof){
 active=&e;p={};live=false;proof=WorldProof::None;
 if(!r.WorldGenerationCandidate(p,live))return false;
 abyss_reconnect::Snapshot t{};if(r.TransportNow(t))proof=WorldGenerationProof(p,live,t);return true;
}
static void WorldGeneration(){
 WorldProofCases();
 testNow+=UnknownGraceMs+RejoinHoldMs;Bus b;b.members={2,1};End host{&b,1},guest{&b,2};Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 Packet p;bool live=false;WorldProof proof{};
 Tick(h,host);Tick(g,guest);Check(!Candidate(g,guest,p,live,proof),"empty room gave a world candidate");
 abyss::Layers layers{};layers[0]=5;layers[6]=2;layers[8]=1;h.Publish(4545,layers,Stage::Armed);
 for(int i=0;i<2;++i){testNow+=1000;Tick(h,host);Tick(g,guest);}
 // An ordinary departure belongs to the hub arming path; the hook never acts on a proposal.
 Check(!Candidate(g,guest,p,live,proof),"armed proposal became a world candidate");
 g.Acknowledge(g.Read().packet,true);Tick(g,guest);Tick(h,host);
 b.live=b.expJoined=true;h.Publish(4545,layers,Stage::Departing);for(int i=0;i<2;++i){testNow+=1000;Tick(h,host);Tick(g,guest);}
 Check(!Candidate(g,guest,p,live,proof),"departing proposal became a world candidate");
 h.Publish(4545,layers,Stage::Playing);h.ObserveNativeStart(4545);g.ObserveNativeStart(4545);
 for(int i=0;i<5;++i){testNow+=1000;Tick(h,host);Tick(g,guest);h.ObserveGame(true);g.ObserveGame(true);}
 const auto run=h.Read().packet;Check(run.stage==Stage::Playing&&run.expedition==200&&run.layers==layers,"world fixture not playing");
 Check(Candidate(g,guest,p,live,proof)&&SameConfig(p,run)&&p.layers[6]==2&&proof==WorldProof::NativeB,"live run not proven by native B");
 // Same process: quit to the title (out of A), then back into A while B loads.
 guest.left=true;testNow+=1000;Tick(h,host);Tick(g,guest);
 Check(Candidate(g,guest,p,live,proof)&&SameConfig(p,run)&&proof==WorldProof::None,"title gave world proof");
 guest.left=false;guest.loading=true;guest.gen=1;for(int i=0;i<4;++i){testNow+=1000;Tick(h,host);Tick(g,guest);}
 Check(Candidate(g,guest,p,live,proof)&&SameConfig(p,run)&&live&&proof==WorldProof::MasterRoom,"reconnect load in A not proven before B");
 guest.loading=false;testNow+=1000;Tick(h,host);Tick(g,guest);
 Check(Candidate(g,guest,p,live,proof)&&SameConfig(p,run)&&proof==WorldProof::NativeB,"reconnect after B commit not proven");
 // Restart: a new process back in A, B not committed yet (the world is generated ~6 s before B).
 End again{&b,2};again.loading=true;again.gen=2;Runtime r;r.AttachForTest(Endpoint(again));
 Tick(r,again);Check(!Candidate(r,again,p,live,proof)||proof==WorldProof::None,"first room read proved a heartbeat");
 for(int i=0;i<4;++i){testNow+=1000;Tick(h,host);Tick(r,again);}
 Check(!r.Read().fresh&&!r.Read().retained,"restart fixture adopted the run outside B");
 Check(Candidate(r,again,p,live,proof)&&SameConfig(p,run)&&live&&proof==WorldProof::MasterRoom,"restarted rejoiner not proven in A before B");
 again.loading=false;for(int i=0;i<2;++i){testNow+=1000;Tick(h,host);Tick(r,again);}
 Check(Candidate(r,again,p,live,proof)&&SameConfig(p,run)&&proof==WorldProof::NativeB,"restarted rejoiner not proven by B");
 // The owner's heartbeat stops (owner gone, no B for this player): the room's last Playing text is no proof.
 End stale{&b,2};stale.loading=true;stale.gen=3;Runtime s;s.AttachForTest(Endpoint(stale));
 for(int i=0;i<3;++i){testNow+=1000;Tick(h,host);Tick(s,stale);}
 for(int i=0;i<8;++i){testNow+=1000;Tick(s,stale);}
 Check(!Candidate(s,stale,p,live,proof)||proof==WorldProof::None,"stopped heartbeat proved a world");
 // A blocked run is never a candidate.
 g.Block(4545);testNow+=1000;Tick(g,guest);Check(!Candidate(g,guest,p,live,proof),"blocked run stayed a world candidate");
 // The owner's explicit Off retires it for the restarted player too.
 h.Disarm();for(int i=0;i<2;++i){testNow+=1000;Tick(h,host);Tick(r,again);}
 Check(!Candidate(r,again,p,live,proof)||proof==WorldProof::None,"retired run proven at world generation");
 // A later ordinary expedition (another A/B, no 永夜 text): nothing.
 b.master=300;b.expedition=400;Runtime o;End ordinary{&b,2};o.AttachForTest(Endpoint(ordinary));
 for(int i=0;i<3;++i){testNow+=1000;Tick(h,host);Tick(o,ordinary);}
 Check(!Candidate(o,ordinary,p,live,proof)||proof==WorldProof::None,"ordinary expedition proven as the run");
 // A player outside the run's roster (joined A after the confirm) is never proven.
 b.master=100;b.expedition=200;b.members={3,2,1};b.data[100]=Encode(run);
 End outsider{&b,3};outsider.loading=true;Runtime x;x.AttachForTest(Endpoint(outsider));
 Packet beat=run;for(int i=0;i<3;++i){++beat.sequence;b.data[100]=Encode(beat);testNow+=1000;Tick(x,outsider);}
 Check(!Candidate(x,outsider,p,live,proof)||proof==WorldProof::None,"player outside the roster proven");
}
static Packet DurablePacket(){Packet p;p.lobby=p.master=100;p.owner=p.origin=1;p.token=17;p.run=987654321;p.sequence=4;p.stage=Stage::Playing;p.expedition=200;p.roster={1,2,3,4,5,6};p.rosterCount=6;return p;}
static DWORD Child(const std::wstring& exe,const std::filesystem::path& root,Id self){
 std::wstring cmd=L"\""+exe+L"\" claim \""+root.wstring()+L"\" "+std::to_wstring(self);STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
 Check(CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)!=FALSE,"claim child start failed");Check(WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0,"claim child timeout");DWORD code{};GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);return code;
}
int wmain(int argc,wchar_t** argv){try{
 // The Matrix/durable run below already stopped at check 5 before this task (60147aec source).
 if(argc==2&&wcscmp(argv[1],L"rejoin")==0){Rejoin();std::cout<<"{\"status\":\"PASS\",\"scenario\":\"reconnect_hub_hold\",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==3&&wcscmp(argv[1],L"owner_rejoin")==0){OwnerRejoin(argv[2]);std::cout<<"{\"status\":\"PASS\",\"scenario\":\"owner_quit_rejoin_tombstone\",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==2&&wcscmp(argv[1],L"world")==0){WorldGeneration();std::cout<<"{\"status\":\"PASS\",\"scenario\":\"rejoin_world_generation\",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==2&&wcscmp(argv[1],L"lord")==0){RejoinLord();std::cout<<"{\"status\":\"PASS\",\"scenario\":\"rejoin_nightlord\",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==2&&wcscmp(argv[1],L"wronglord")==0){WrongLord();std::cout<<"{\"status\":\"PASS\",\"scenario\":\"wrong_nightlord_guard\",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==2&&wcscmp(argv[1],L"party46")==0){for(int n=4;n<=6;++n)Party46(n,true);Party46(4,false);LateJoin(true);LateJoin(false);LateWire();std::cout<<"{\"status\":\"PASS\",\"scenario\":\"party_4_to_6_follow\",\"partySizes\":[4,5,6],\"checks\":"<<checks<<",\"gameLaunched\":false}\n";return 0;}
 if(argc==4&&wcscmp(argv[1],L"claim")==0){RunStore s;s.Configure(argv[2]);return s.Claim(DurablePacket(),_wcstoui64(argv[3],nullptr,10),2)?0:1;}
 Check(argc==2,"supply task filesystem output");for(int n=2;n<=6;++n)Matrix(n);auto root=std::filesystem::path(argv[1])/(L"process-"+std::to_wstring(GetCurrentProcessId()));RunStore store;store.Configure(root);auto p=DurablePacket();wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);
 for(Id self=1;self<=6;++self){Check(Child(exe,root,self)==0,"never-received member refused");Check(Child(exe,root,self)==1,"process restart duplicated claim");Check(store.Claimed(p,self,2),"claim missing after process exit");}
 Check(store.SaveConfig(p,1),"config durable write failed");RunStore restart;restart.Configure(root);Packet restored;Check(restart.LoadConfig(1,100,restored)&&SameConfig(p,restored),"original config did not survive restart");Check(store.Settle(p,1,10,20),"settlement write failed");Check(!restart.Settle(p,1,10,30),"settlement repeated");std::uint64_t before{},after{};Check(restart.Settled(p,1,before,after)&&after==20,"original settlement lost");p.run++;Check(restart.Claim(p,1,2),"new run claim refused");
 std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"partySizes\":[2,3,4,5,6],\"actualChildProcesses\":12,\"durableRestartDedup\":true,\"masterExpeditionPair\":true,\"allOriginalRosterReceipts\":true,\"ambiguousClaimSuppressed\":true,\"actualSteamNetwork\":false,\"gameLaunched\":false}\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAILED "<<checks<<": "<<e.what()<<'\n';return 2;}}
