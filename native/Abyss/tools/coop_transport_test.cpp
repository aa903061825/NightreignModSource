// Production transport protocol/runtime against independent host/guest API endpoints.
// Real Steam-library two-process checks are a separate fixture, never game acceptance.
#include <Windows.h>
#include <iostream>
#include <stdexcept>
#include <memory>
#include <map>
#include <vector>
#include <deque>
#include <cstring>
static ULONGLONG testNow=10000;
static ULONGLONG OfflineClock(){return testNow;}
#define GetTickCount64 OfflineClock
#include "abyss_coop.h"
#undef GetTickCount64
using namespace abyss_coop;
static unsigned checks=0,cycles=0;
static void Check(bool okay,const char* why){++checks;if(!okay)throw std::runtime_error(why);}
struct Bus {Id lobby=100,owner=1;std::vector<Id> members{1,2};std::string data;std::map<Id,std::string> acks;};
struct End {Bus* bus;Id self;bool frozen{},dropAck{};std::string frozenData;unsigned ackWrites{};};
static void Register(void* callback,int id){
 auto* cb=static_cast<Callback*>(callback);Check(cb->id==id,"callback base field offset differs");
 Check(cb->GetCallbackSizeBytes()==(id==506?32:24),"callback payload size differs");
 if(id==504){alignas(8)std::array<std::uint8_t,24> bytes{};Put(bytes.data(),100,8);Put(bytes.data()+16,1,4);cb->Run(bytes.data(),false,0);}
}
static Api Endpoint(End& e){
 Api a;a.matchmaking=a.user=&e;a.registerCallback=Register;
 a.self=[](void* p)->Id{return static_cast<End*>(p)->self;};
 a.owner=[](void* p,Id room)->Id{auto& e=*static_cast<End*>(p);return room==e.bus->lobby?e.bus->owner:0;};
 a.count=[](void* p,Id room)->int{auto& e=*static_cast<End*>(p);return room==e.bus->lobby?int(e.bus->members.size()):0;};
 a.member=[](void* p,Id room,int i)->Id{auto& e=*static_cast<End*>(p);return room==e.bus->lobby&&i>=0&&i<int(e.bus->members.size())?e.bus->members[i]:0;};
 a.data=[](void* p,Id room,const char* key)->const char*{auto& e=*static_cast<End*>(p);if(room==e.bus->lobby&&std::strcmp(key,SettingsKey)==0&&e.frozen)return e.frozenData.c_str();return room==e.bus->lobby&&std::strcmp(key,SettingsKey)==0?e.bus->data.c_str():"";};
 a.setData=[](void* p,Id room,const char* key,const char* value)->bool{auto& e=*static_cast<End*>(p);if(room!=e.bus->lobby||e.self!=e.bus->owner||std::strcmp(key,SettingsKey))return false;e.bus->data=value;return true;};
 a.memberData=[](void* p,Id room,Id member,const char* key)->const char*{auto& e=*static_cast<End*>(p);return room==e.bus->lobby&&!std::strcmp(key,AckKey)?e.bus->acks[member].c_str():"";};
 a.setMemberData=[](void* p,Id room,const char* key,const char* value){auto& e=*static_cast<End*>(p);++e.ackWrites;if(e.dropAck)return;if(room==e.bus->lobby&&!std::strcmp(key,AckKey))e.bus->acks[e.self]=value;};return a;
}
// In-process stand-in for Steam P2P: one inbox per player, a cut player neither sends nor receives.
struct P2pBus {std::map<Id,std::deque<std::pair<Id,std::string>>> inbox;std::map<Id,bool> cut;unsigned sent{},accepted{};};
struct P2pEnd {P2pBus* bus;Id self;};
static P2pApi P2pEndpoint(P2pEnd& e){
 P2pApi a;a.context=&e;
 a.send=[](void* c,Id peer,const void* data,std::uint32_t size)->bool{auto& e=*static_cast<P2pEnd*>(c);if(e.bus->cut[e.self]||e.bus->cut[peer])return false;
  ++e.bus->sent;e.bus->inbox[peer].push_back({e.self,std::string(static_cast<const char*>(data),size)});return true;};
 a.receive=[](void* c,Id& from,void* buffer,std::uint32_t capacity)->int{auto& e=*static_cast<P2pEnd*>(c);auto& q=e.bus->inbox[e.self];if(q.empty())return 0;
  auto m=q.front();q.pop_front();if(m.second.size()>capacity)return -1;from=m.first;std::memcpy(buffer,m.second.data(),m.second.size());return int(m.second.size());};
 a.accept=[](void* c,Id){++static_cast<P2pEnd*>(c)->bus->accepted;};return a;
}
static void Protocol(){
 Packet p;p.lobby=100;p.owner=1;p.token=123;p.sequence=1;p.stage=Stage::Armed;
 for(std::size_t option=0;option<abyss::kOptionCount;++option)for(int layer=abyss::MinLayer(option);layer<=abyss::MaxLayer(option);++layer){
  p.layers[option]=std::int8_t(layer);Packet q;auto wire=Encode(p);Check(Decode(wire,q)&&q.layers==p.layers&&q.lobby==p.lobby&&q.token==p.token,"signed layer roundtrip");p.layers[option]=0;
 }
 const auto good=Encode(p);for(std::size_t i=0;i<good.size();++i){auto bad=good;bad[i]=bad[i]=='0'?'1':'0';Packet q;Check(!Decode(bad,q),"corrupted wire accepted");}
 for(std::size_t n=0;n<good.size();++n){Packet q;Check(!Decode(good.substr(0,n),q),"truncated wire accepted");}
 Packet q;Check(!Decode(good+"0",q),"oversized packet accepted");
 auto party=Party{100,1,2,{1,2},2};Receiver receiver;
 Check(!receiver.Observe(party,&p,testNow),"frozen first heartbeat trusted");
 ++p.sequence;testNow+=1000;Check(receiver.Observe(party,&p,testNow),"fresh owner heartbeat refused");
 auto stale=p;--stale.sequence;Check(receiver.Observe(party,&stale,testNow)&&receiver.Current().sequence==p.sequence,"late packet rolled back sequence");
 p.layers[0]=1;++p.sequence;Check(!receiver.Observe(party,&p,testNow),"same token changed options");
 ++p.token;Check(!receiver.Observe(party,&p,testNow),"new token needs fresh heartbeat");++p.sequence;testNow+=1000;Check(receiver.Observe(party,&p,testNow),"new token did not recover");
 Check(!receiver.Fresh(testNow+FreshMs+1),"dead owner heartbeat remained valid");
 p.stage=Stage::Off;Check(!receiver.Observe(party,&p,testNow),"explicit owner cancellation remained valid");
 p.stage=Stage::Playing;++p.token;++p.sequence;Check(!receiver.Observe(party,&p,testNow),"late join got an opening ticket");
 party.owner=2;Check(!receiver.Observe(party,&p,testNow),"owner migration retained old owner lease");
}
static void PartyCycles(int members){
 Bus bus;bus.members.clear();for(int i=1;i<=members;++i)bus.members.push_back(i);
 std::array<End,6> end{};std::array<std::unique_ptr<Runtime>,6> r;
 for(int i=0;i<members;++i){end[i]={&bus,Id(i+1)};r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(Endpoint(end[i]));r[i]->Pump(testNow);}
 Check(r[0]->Read().party.GetRole()==(members>1?Role::Host:Role::Solo),"lobby owner role incorrect");
 for(int i=1;i<members;++i)Check(r[i]->Read().party.GetRole()==Role::Client,"guest treated as a host");
 abyss::Layers layers{};for(std::size_t i=0;i<layers.size();++i)layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
 for(int round=0;round<3;++round){
  const auto token=std::uint32_t(700+round);r[0]->Publish(token,layers,Stage::Armed);
  testNow+=1000;r[0]->Pump(testNow);for(int i=1;i<members;++i){r[i]->Pump(testNow);Check(!r[i]->Read().fresh,"first cached packet authorized guest");}
  testNow+=1000;r[0]->Pump(testNow);for(int i=1;i<members;++i){r[i]->Pump(testNow);auto state=r[i]->Read();Check(state.fresh&&state.packet.layers==layers,"all options not delivered to guest");}
  if(members>1)Check(!r[0]->Read().allAck,"host departed before guest Core/loadout ACK");
  for(int i=1;i<members;++i){auto state=r[i]->Read();r[i]->Acknowledge(state.packet,true);r[i]->Pump(testNow);}
  r[0]->Pump(testNow);Check(r[0]->Read().allAck&&r[0]->Read().acked==members,"host did not collect exact token/layer ACKs");
  r[0]->Publish(token,layers,Stage::Departing);testNow+=1000;r[0]->Pump(testNow);
  if(members>1)Check(!r[0]->Read().allAck,"Armed receipt reused for Departing gate");
  for(int i=1;i<members;++i){r[i]->Pump(testNow);auto state=r[i]->Read();Check(state.fresh&&state.packet.stage==Stage::Departing,"native handoff stage did not reach guest");}
  for(int i=1;i<members;++i){r[i]->Acknowledge(r[i]->Read().packet,true);r[i]->Pump(testNow);}
  r[0]->Pump(testNow);Check(r[0]->Read().allAck,"Departing stage receipt did not close native gate");
  r[0]->Disarm();testNow+=1000;r[0]->Pump(testNow);for(int i=1;i<members;++i){r[i]->Pump(testNow);Check(!r[i]->Read().fresh,"cancelled run leaked into ordinary mode");}
  ++cycles;
 }
 if(members>1){auto a=Endpoint(end[1]);Check(!a.setData(a.matchmaking,100,SettingsKey,"forged"),"guest wrote owner-only metadata");bus.owner=2;testNow+=1000;for(int i=0;i<members;++i)r[i]->Pump(testNow);Check(!r[0]->Read().fresh&&r[1]->Read().party.GetRole()==Role::Host,"owner migration not fenced");}
}
struct DelayedBus {
 Id owner{};bool live{},joined{},dropWrite=true;
 std::map<std::pair<Id,Id>,std::string> visible,pending,ackVisible,ackPending;
 std::map<std::pair<Id,std::string>,std::string> otherKeys; // keys other than SettingsKey (Steam keeps them apart)
 unsigned writes{};
 void Deliver(Id room,Id self){visible[{room,self}]=pending[{room,owner}];}
 void DeliverAck(Id room,Id member){ackVisible[{room,member}]=ackPending[{room,member}];}
};
struct DelayedEnd {DelayedBus* bus;Id self;};
static DelayedEnd* delayedActive{};
static Api DelayedEndpoint(DelayedEnd& e){
 Api a;a.matchmaking=a.user=&e;
 a.self=[](void* x)->Id{return static_cast<DelayedEnd*>(x)->self;};
 a.owner=[](void* x,Id room)->Id{auto& e=*static_cast<DelayedEnd*>(x);return room==100||(room==200&&e.bus->joined)?e.bus->owner:0;};
 a.count=[](void* x,Id room)->int{auto& e=*static_cast<DelayedEnd*>(x);return room==100||(room==200&&e.bus->joined)?2:0;};
 a.member=[](void*,Id,int i)->Id{return Id(i+1);};
 a.data=[](void* x,Id room,const char* key)->const char*{auto& e=*static_cast<DelayedEnd*>(x);if(std::strcmp(key,SettingsKey))return e.bus->otherKeys[{room,key}].c_str();return e.bus->visible[{room,e.self}].c_str();};
 a.setData=[](void* x,Id room,const char* key,const char* value)->bool{auto& e=*static_cast<DelayedEnd*>(x);
  if(std::strcmp(key,SettingsKey)){if(e.self!=e.bus->owner)return false;e.bus->otherKeys[{room,key}]=value;return true;}++e.bus->writes;
  if(e.self!=e.bus->owner)return false;if(e.bus->dropWrite){e.bus->dropWrite=false;return false;}e.bus->pending[{room,e.self}]=value;return true;};
 a.memberData=[](void* x,Id room,Id member,const char*)->const char*{auto& e=*static_cast<DelayedEnd*>(x);return e.bus->ackVisible[{room,member}].c_str();};
 a.setMemberData=[](void* x,Id room,const char*,const char* value){auto& e=*static_cast<DelayedEnd*>(x);e.bus->ackPending[{room,e.self}]=value;};
 a.transport=[](abyss_reconnect::Snapshot& t){auto& e=*delayedActive;t.self=e.self;t.master=t.savedMaster=100;t.expedition=200;t.nativeLive=e.bus->live;return true;};return a;
}
static void DelayedRounds(Id owner){
 DelayedBus bus;bus.owner=owner;DelayedEnd host{&bus,owner},guest{&bus,owner==1?2u:1u};Runtime h,g;
 h.AttachForTest(DelayedEndpoint(host));g.AttachForTest(DelayedEndpoint(guest));
 auto tick=[&](Runtime& r,DelayedEnd& e){delayedActive=&e;r.Pump(testNow);};
 tick(h,host);tick(g,guest);Check(h.Read().party.GetRole()==Role::Host&&g.Read().party.GetRole()==Role::Client,"owner direction not honored");
 abyss::Layers layers{};layers[0]=5;layers[8]=1;
 std::string oldProposal;
 for(int round=0;round<3;++round){
  const auto token=std::uint32_t(owner*10000+round+1);h.Publish(token,layers,Stage::Armed);
  // A delayed self-read still shows the previous Off (or nothing). The first
  // SetLobbyData is rate-limited, and later writes are delivered in batches.
  testNow+=1000;tick(h,host);Check(h.Read().packet.token==token&&h.Read().fresh,"self-read retired freshly armed host proposal");
  testNow+=1000;tick(h,host);bus.Deliver(100,guest.self);tick(g,guest);Check(!g.Read().fresh,"first delayed proposal authorized guest");
  const auto first=bus.visible[{100,guest.self}];
  if(round){bus.visible[{100,guest.self}]=bus.visible[{100,host.self}];tick(g,guest);Check(g.Read().packet.token==token,"late old Off replaced new run");bus.visible[{100,guest.self}]=first;}
  testNow+=1000;tick(h,host);bus.Deliver(100,guest.self);tick(g,guest);Check(g.Read().fresh&&g.Read().packet.token==token,"batched second proposal did not authorize guest");
  if(!oldProposal.empty()){const auto current=bus.visible[{100,guest.self}];bus.visible[{100,guest.self}]=oldProposal;tick(g,guest);
   Check(g.Read().fresh&&g.Read().packet.token==token,"late prior proposal replayed over newer token");bus.visible[{100,guest.self}]=current;}
  oldProposal=bus.visible[{100,guest.self}];
  g.Acknowledge(g.Read().packet,true);tick(g,guest);bus.DeliverAck(100,guest.self);tick(h,host);
  Check(h.Read().allAck&&h.Read().packet.run==g.Read().packet.run,"immutable applied receipt was not collected");
  bus.live=bus.joined=true;h.Publish(token,layers,Stage::Departing);
  testNow+=1000;tick(h,host);bus.Deliver(200,guest.self);tick(g,guest);Check(!g.Read().fresh,"new B room inherited A freshness");
  testNow+=1000;tick(h,host);bus.Deliver(200,guest.self);tick(g,guest);Check(g.Read().fresh&&g.Read().packet.master==100&&g.Read().packet.expedition==200,"exact A/B pair lost during handoff");
  g.Acknowledge(g.Read().packet,true);tick(g,guest);bus.DeliverAck(200,guest.self);tick(h,host);Check(h.Read().allAck,"B room did not collect applied receipt");
  g.ObserveNativeStart(token);const auto livePacket=bus.visible[{200,guest.self}];bus.visible[{200,guest.self}].clear();
  testNow+=FreshMs+UnknownGraceMs+1;tick(g,guest);
  Check(g.Read().retained&&g.Read().packet.token==token&&!g.Read().terminal,"post-accept metadata gap rolled back native run");
  bus.visible[{200,guest.self}]=livePacket;
  h.Disarm();testNow+=1000;tick(h,host);bus.Deliver(200,guest.self);tick(g,guest);Check(!g.Read().fresh&&g.Read().terminal,"explicit owner cancel did not retire B run");
  bus.visible[{100,host.self}]=bus.pending[{100,owner}];
  bus.live=bus.joined=false;testNow+=1000;tick(h,host);tick(g,guest);++cycles;
 }
 Check(bus.writes>=18,"rate-limited room transport was not exercised");
 h.Publish(std::uint32_t(owner*10000+99),layers,Stage::Armed);testNow+=1000;tick(h,host);
 Packet foreign{};Check(Decode(bus.pending[{100,owner}],foreign),"build test proposal unreadable");
 foreign.build="peer-v11r6-known";bus.visible[{100,guest.self}]=Encode(foreign);tick(g,guest);
 Check(g.Read().buildMismatch&&!g.Read().fresh&&g.Read().peerBuild==foreign.build,"known foreign build authorized guest or hid peer ID");
 bus.ackPending[{100,guest.self}]=std::string("BUILD:")+std::to_string(h.Read().packet.token)+":"+
  std::to_string(h.Read().packet.run)+":peer-v11r6-known";bus.DeliverAck(100,guest.self);tick(h,host);
 Check(h.Read().buildMismatch&&!h.Read().allAck&&h.Read().peerBuild==foreign.build,"host did not report known peer build");
}
// The owner re-picks 永夜 (a new token, no Off in between) after a member armed the first pick.
// The member retires the first run with Block(previous) once the new token is already its
// packet; that must not block the new run (the member ran plain 深夜).
static void ReplacedProposal(){
 Bus bus;End host{&bus,1},guest{&bus,2};Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 auto tick=[&]{testNow+=1000;h.Pump(testNow);g.Pump(testNow);};
 h.Pump(testNow);g.Pump(testNow);
 abyss::Layers layers{};layers[0]=5;layers[3]=2;
 h.Publish(801,layers,Stage::Armed);tick();tick();
 Check(g.Read().fresh&&g.Read().packet.token==801,"first proposal did not reach member");
 g.Acknowledge(g.Read().packet,true);h.Publish(801,layers,Stage::Departing);tick();tick();
 Check(g.Read().fresh&&g.Read().packet.stage==Stage::Departing,"first proposal did not depart");
 h.Publish(802,layers,Stage::Armed);tick();
 Check(g.Read().packet.token==802&&!g.Read().fresh,"replacement token not seen or trusted on first sight");
 g.Block(801);   // PollCoopClient: previous != current token
 g.Disarm();     // then RestoreAbyss("co-op new run") -> ClearVolatileSession
 Check(!g.Read().terminal,"stale block read as the current run's end");
 for(int i=0;i<3;++i)tick();
 auto s=g.Read();
 Check(s.fresh&&s.packet.token==802&&!s.terminal&&s.packet.layers==layers,"stale block of the previous run blocked the owner's new proposal");
 g.Acknowledge(s.packet,true);g.Pump(testNow);h.Pump(testNow);
 Check(h.Read().allAck,"member receipt for the replacement proposal not collected");
 g.Block(802);tick();
 Check(!g.Read().fresh&&g.Read().terminal,"blocking the current run no longer retires it");
 // A member that opens the list before the next pick is fresh (not armed yet) leaves it alone.
 h.Publish(803,layers,Stage::Armed);tick();
 Check(g.Read().packet.token==803&&!g.Read().fresh,"next pick not seen");
 g.Disarm();tick();tick();
 Check(g.Read().fresh&&g.Read().packet.token==803&&!g.Read().terminal,"member list reopen blocked a pick it had not armed");
 // Its own armed run is still retired by Disarm.
 g.Acknowledge(g.Read().packet,true);g.Disarm();tick();
 Check(!g.Read().fresh&&g.Read().terminal,"member Disarm kept the run it had armed");
 ++cycles;
}
// Plain 深夜 depth rides its own lobby key: the owner publishes, members follow, an owner change resets.
static void DepthSync(){
 DelayedBus bus;bus.owner=1;DelayedEnd host{&bus,1},guest{&bus,2};Runtime h,g;
 h.AttachForTest(DelayedEndpoint(host));g.AttachForTest(DelayedEndpoint(guest));
 auto tick=[&](Runtime& r,DelayedEnd& e){delayedActive=&e;r.Pump(testNow);};
 tick(g,guest);Check(g.HostDepth()==0,"guest followed a depth nobody published");
 h.SetLocalDepth(2);tick(h,host);tick(g,guest);Check(g.HostDepth()==2&&h.HostDepth()==0,"guest did not follow the owner's depth");
 h.SetLocalDepth(9);testNow+=1000;tick(h,host);tick(g,guest);Check(g.HostDepth()==5,"owner depth not clamped to 5");
 abyss::Layers layers{};layers[0]=5;h.Publish(77,layers,Stage::Armed);testNow+=1000;tick(h,host);
 {Packet wire;Check(Decode(bus.pending[{100,1}],wire)&&wire.token==77&&bus.otherKeys[{100,DepthKey}]=="5","depth key disturbed the 永夜 packet");}
 bus.owner=2;g.SetLocalDepth(3);testNow+=1000;tick(g,guest);tick(h,host);
 Check(g.HostDepth()==0&&h.HostDepth()==3,"owner change kept the old owner's depth");
}
// The expedition's nightlord rides LordKey: the owner publishes its game's value for the run token,
// members read it for that token only, malformed text and an owner change drop it (rejoin).
static void LordSync(){
 {Lord l{};Check(DecodeLord("N1:77:4:0",l)&&l.token==77&&l.lord==4&&l.everdark==0,"lord text unreadable");
  Check(EncodeLord(l)=="N1:77:4:0","lord text not round-tripped");
  for(const char* bad:{"N1:77:10:0","N1:77:4:2","N1:0:4:0","N1:77:4","N1:77:4:0:1","N2:77:4:0","N1:77:-4:0","N1::4:0","N1:77:4:0:"})
   Check(!DecodeLord(bad,l),bad);
  Check(EncodeLord(Lord{77,0xFF,0}).empty(),"unset lord published");}
 DelayedBus bus;bus.owner=1;DelayedEnd host{&bus,1},guest{&bus,2};Runtime h,g;
 h.AttachForTest(DelayedEndpoint(host));g.AttachForTest(DelayedEndpoint(guest));
 auto tick=[&](Runtime& r,DelayedEnd& e){delayedActive=&e;r.Pump(testNow);};
 Lord got{};tick(g,guest);Check(!g.OwnerLord(77,got),"guest read a lord nobody published");
 h.SetLocalLord(77,0xFF,0);tick(h,host);tick(g,guest);Check(!g.OwnerLord(77,got)&&bus.otherKeys[{100,LordKey}].empty(),"owner published an unset lord");
 h.SetLocalLord(77,4,0);testNow+=1000;tick(h,host);tick(g,guest);
 Check(g.OwnerLord(77,got)&&got.lord==4&&got.everdark==0,"guest did not read the owner's lord");
 Check(!g.OwnerLord(78,got),"owner's lord answered another run token");
 Check(!h.OwnerLord(77,got),"owner read its own lord as the owner's");
 h.SetLocalLord(77,4,1);testNow+=1000;tick(h,host);tick(g,guest);Check(g.OwnerLord(77,got)&&got.everdark==1,"Everdark change not followed");
 bus.otherKeys[{100,LordKey}]="N1:77:12:0";testNow+=1000;tick(g,guest);Check(g.OwnerLord(77,got)&&got.lord==4,"malformed lord replaced the last good one");
 bus.owner=2;g.SetLocalLord(77,0,0);testNow+=1000;tick(g,guest);tick(h,host);
 Check(h.OwnerLord(77,got)&&got.lord==0,"new owner's lord not read after the owner changed");
}
static void P2pProtocol(){
 P2pMessage m;
 Check(P2pParse(P2pSettingsMessage(100,"abc","L1:1:2:3"),m)&&m.kind=='S'&&m.room==100&&m.first=="abc"&&m.second=="L1:1:2:3","settings message roundtrip");
 Check(P2pParse(P2pSettingsMessage(100,"abc",""),m)&&m.second.empty(),"settings message without late list");
 Check(P2pParse(P2pAckMessage(18446744073709551615ull,""),m)&&m.kind=='A'&&m.room==18446744073709551615ull&&m.first.empty(),"cleared receipt / largest room id");
 for(const char* bad:{"ABP2|A|1|x","ABP1|X|1|x","ABP1|A||x","ABP1|A|0|x","ABP1|A|1a|x","ABP1|A|18446744073709551616|x","ABP1|A|1","ABP1|S|1|abc","ABP1|S|1||late","ABP1|S|1|abc|l|x","ABP1|A|1|a\x01"})
  Check(!P2pParse(bad,m),"malformed P2P message accepted");
 Check(!P2pParse("ABP1|A|1|"+std::string(P2pMaxBytes,'a'),m),"oversized P2P message accepted");
 P2pMirror idle;P2pApi none;auto party=Party{100,1,2,{1,2},2};idle.Accept(none,party,1);idle.Poll(none,2,1);idle.SendAck(none,party,"x",1);idle.SendSettings(none,party,1,"x","");
 std::string wire,late;Check(!idle.SettingsFor(party,1,wire,late)&&idle.ReceiptFor(2,100,1).empty()&&!idle.tx&&!idle.failed,"missing P2P API did something");
}
//  player case: the room data between one member and the owner stalls in both directions
// while Steam P2P between them works. Seats: 1 owner, 2 stalled, 3 healthy.
static void StalledRoom(bool p2p){
 Bus bus;bus.members={1,2,3};P2pBus net;
 std::array<End,3> end{};std::array<P2pEnd,3> pend{};std::array<std::unique_ptr<Runtime>,3> r;
 for(int i=0;i<3;++i){end[i].bus=&bus;end[i].self=Id(i+1);pend[i]={&net,Id(i+1)};auto a=Endpoint(end[i]);if(p2p)a.p2p=P2pEndpoint(pend[i]);
  r[i]=std::make_unique<Runtime>();r[i]->AttachForTest(a);r[i]->Pump(testNow);}
 auto tick=[&]{testNow+=1000;for(auto& x:r)x->Pump(testNow);};
 end[1].frozen=true;end[1].frozenData=bus.data;end[1].dropAck=true;
 if(p2p){ // a forged copy from a non-owner and junk never count
  Packet forged;forged.lobby=100;forged.owner=1;forged.token=999;forged.sequence=50000;forged.stage=Stage::Armed;forged.layers[0]=5;
  for(int i=0;i<3;++i)net.inbox[2].push_back({3,P2pSettingsMessage(100,Encode(forged),"")});
  net.inbox[2].push_back({3,"hello"});net.inbox[1].push_back({2,"ABP1|A|100|"+std::string(300,'f')});
 }
 abyss::Layers layers{};layers[0]=5;layers[8]=1;
 r[0]->Publish(901,layers,Stage::Armed);tick();tick();tick();
 Check(r[2]->Read().fresh&&r[2]->Read().packet.token==901,"healthy member missed the proposal");
 Check(r[1]->Read().packet.token!=999,"non-owner P2P copy adopted");
 if(!p2p){
  Check(!r[1]->Read().fresh,"stalled room view authorized the member");
  r[2]->Acknowledge(r[2]->Read().packet,true);tick();tick();
  Check(!r[0]->Read().allAck&&r[0]->Read().acked==2,"stalled member counted without any path");++cycles;return;
 }
 Check(r[1]->Read().fresh&&r[1]->Read().packet.token==901&&r[1]->Read().packet.layers==layers,"P2P copy did not reach the member whose room view stalled");
 Check(net.accepted>0,"P2P sessions never accepted");
 for(int i=1;i<3;++i)r[i]->Acknowledge(r[i]->Read().packet,true);
 tick();tick();
 Check(r[0]->Read().allAck&&r[0]->Read().acked==3,"owner did not count the receipt that came over P2P");
 Check(bus.acks[2].empty(),"stalled member's receipt reached the room (test setup)");
 for(int i=0;i<10;++i)tick();
 Check(r[0]->Read().allAck&&r[1]->Read().fresh,"P2P receipt or copy went stale while both sides kept pumping");
 r[0]->Publish(901,layers,Stage::Departing);tick();tick();
 Check(!r[0]->Read().allAck,"Armed receipt reused for Departing over P2P");
 Check(r[1]->Read().fresh&&r[1]->Read().packet.stage==Stage::Departing,"Departing stage did not reach the stalled member");
 for(int i=1;i<3;++i)r[i]->Acknowledge(r[i]->Read().packet,true);
 tick();tick();Check(r[0]->Read().allAck,"Departing receipt over P2P not counted");
 { // a late replay of an older copy never rolls the member back
  Packet old;Check(Decode(bus.data,old),"owner packet unreadable");old.stage=Stage::Armed;old.sequence-=5;
  net.inbox[2].push_back({1,P2pSettingsMessage(100,Encode(old),"")});r[1]->Pump(testNow);
  Check(r[1]->Read().fresh&&r[1]->Read().packet.stage==Stage::Departing,"older P2P copy rolled the member back");
 }
 net.cut[2]=true;for(int i=0;i<7;++i)tick();
 Check(!r[0]->Read().allAck&&!r[1]->Read().fresh,"P2P copies outlived the path that carried them");
 net.cut[2]=false;for(int i=0;i<4;++i)tick();
 Check(r[0]->Read().allAck&&r[1]->Read().fresh,"P2P path did not recover");
 r[0]->Disarm();tick();tick();
 Check(!r[1]->Read().fresh&&!r[2]->Read().fresh,"owner cancel did not reach the members");
 ++cycles;
}
// 2.7.0 rewrote a member's empty receipt every 200 ms while idle; it is written once per change now.
static void IdleReceiptWrites(){
 Bus bus;End host{&bus,1},guest{&bus,2};Runtime h,g;h.AttachForTest(Endpoint(host));g.AttachForTest(Endpoint(guest));
 for(int i=0;i<20;++i){testNow+=200;h.Pump(testNow);g.Pump(testNow);}
 Check(guest.ackWrites==1,"idle member rewrote its empty receipt");
 abyss::Layers layers{};layers[0]=5;h.Publish(950,layers,Stage::Armed);
 for(int i=0;i<3;++i){testNow+=1000;h.Pump(testNow);g.Pump(testNow);}
 g.Acknowledge(g.Read().packet,true);for(int i=0;i<10;++i){testNow+=200;g.Pump(testNow);h.Pump(testNow);}
 Check(h.Read().allAck&&guest.ackWrites==2,"receipt not written exactly once");
 h.Disarm();for(int i=0;i<10;++i){testNow+=200;h.Pump(testNow);g.Pump(testNow);}
 Check(!g.Read().fresh&&guest.ackWrites==3,"cleared receipt not written exactly once");
}
int main(){try{Protocol();P2pProtocol();StalledRoom(false);StalledRoom(true);IdleReceiptWrites();for(int count=1;count<=6;++count)PartyCycles(count);DelayedRounds(1);DelayedRounds(2);ReplacedProposal();DepthSync();LordSync();std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"retryCycles\":"<<cycles<<",\"delayedSelfReadAndABRounds\":6,\"bothHostDirections\":true,\"rolesFromLobbyOwner\":true,\"all18Options\":true,\"hostWaitsForGuestAck\":true,\"expiryAndMigrationFenced\":true,\"productionCallbackABI\":true,\"p2pStalledRoom\":true,\"actualSteamNetwork\":false,\"gameLaunched\":false}"<<std::endl;return 0;}catch(const std::exception& e){std::cerr<<"COOP_TEST_FAILED: "<<e.what()<<std::endl;return 1;}}
