// Independent deterministic review of production transport boundaries.
// No game, Steam service, or network is started. Each case asserts its setup.
#include <Windows.h>
#include <iostream>
#include <map>
#include <stdexcept>
static ULONGLONG clockNow=100000;
static ULONGLONG ReviewClock(){return clockNow;}
#define GetTickCount64 ReviewClock
#include "abyss_coop_v6.h"
#undef GetTickCount64
using namespace abyss_coop;
static Id selfId=20,ownerId=10,masterId=100,savedMasterId=100,expeditionId=200;
static bool nativeLive=true;
static std::array<Id,6> members{10,20,30,0,0,0};
static std::string wire;static std::map<Id,std::string> readWires;
static void Require(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static void Reset(){selfId=20;ownerId=10;masterId=savedMasterId=100;expeditionId=200;nativeLive=true;wire.clear();readWires.clear();clockNow+=100000;}
static Id Self(void*){return selfId;}static Id Owner(void*,Id){return ownerId;}
static int Count(void*,Id room){return room==masterId||room==expeditionId?3:0;}
static Id Member(void*,Id,int i){return i>=0&&i<3?members[i]:0;}
static const char* Data(void*,Id room,const char*){Packet p;if(!Decode(wire,p))return "";p.lobby=room;readWires[room]=Encode(p);return readWires[room].c_str();}
static bool SetData(void*,Id,const char*,const char* s){wire=s;return true;}
static const char* MemberData(void*,Id,Id,const char*){return "";}
static void SetMemberData(void*,Id,const char*,const char*){}
static bool Transport(abyss_reconnect::Snapshot& s){s.self=selfId;s.owner=ownerId;s.master=masterId;s.savedMaster=savedMasterId;s.expedition=expeditionId;s.nativeLive=nativeLive;return true;}
static Api Endpoint(){Api a;a.matchmaking=a.user=&members;a.self=Self;a.owner=Owner;a.count=Count;a.member=Member;a.data=Data;a.setData=SetData;a.memberData=MemberData;a.setMemberData=SetMemberData;a.transport=Transport;return a;}
static Packet Initial(){Packet p;p.lobby=p.master=100;p.expedition=200;p.owner=p.origin=10;p.run=4400;p.token=123;p.sequence=1;p.stage=Stage::Playing;p.roster=members;p.rosterCount=3;p.layers[0]=25;return p;}
static void Tick(Runtime& r){r.Pump(clockNow);}
static Packet Client(Runtime& r){r.AttachForTest(Endpoint());auto p=Initial();wire=Encode(p);Tick(r);clockNow+=1000;p.sequence++;wire=Encode(p);Tick(r);Require(r.Read().fresh,"Client positive setup was not fresh");r.ObserveGame(true);return p;}
static Packet Host(Runtime& r){selfId=ownerId=10;nativeLive=false;r.AttachForTest(Endpoint());Tick(r);abyss::Layers a{};a[0]=25;r.Publish(123,a,Stage::Armed);clockNow+=1000;Tick(r);Require(r.Read().fresh,"Host arming positive setup failed");nativeLive=true;r.Publish(123,a,Stage::Playing);clockNow+=1000;Tick(r);Require(r.Read().fresh&&r.Read().packet.expedition==200,"Host playing positive setup failed");r.ObserveGame(true);return r.Read().packet;}
static unsigned findings=0;
static void Finding(const char* name,bool b){std::cout<<name<<"="<<b<<"\n";findings+=b;}
int main(){try{
 {Reset();Runtime r;Client(r);clockNow+=FreshMs+1;Tick(r);Require(r.Read().retained,"Live retention positive control failed");r.ObserveGame(false);Tick(r);Finding("loading_unknown_clears_live_retention",!r.Read().retained&&!r.Read().fresh);}
 {Reset();Runtime r;auto p=Client(r);ownerId=30;p.owner=30;p.token=124;p.run=4401;p.sequence++;wire=Encode(p);clockNow+=1000;Tick(r);p.sequence++;wire=Encode(p);clockNow+=1000;Tick(r);Finding("same_expedition_owner_rotated_run_accepted",r.Read().fresh&&r.Read().packet.token==124&&r.Read().packet.run==4401);}
 {Reset();Runtime r;Host(r);r.Disarm();clockNow+=1000;Tick(r);Finding("explicit_disarm_resurrected_playing",r.Read().fresh&&r.Read().packet.stage==Stage::Playing);}
 {Reset();Runtime r;auto p=Host(r);expeditionId=201;clockNow+=1000;Tick(r);Finding("host_rebound_old_run_to_new_expedition",r.Read().fresh&&r.Read().packet.run==p.run&&r.Read().packet.expedition==201);}
 {Reset();Runtime r;auto p=Client(r);savedMasterId=999;p.sequence++;wire=Encode(p);clockNow+=1000;Tick(r);Finding("fresh_packet_ignored_changed_native_saved_master",r.Read().fresh&&r.Read().packet.master==100);}
 {Reset();Runtime r;auto p=Client(r);ownerId=selfId;p.owner=ownerId;p.stage=Stage::Off;p.token=0;p.sequence+=100;wire=Encode(p);clockNow+=1000;Tick(r);Finding("successor_ignored_explicit_owner_off",r.Read().fresh&&r.Read().packet.stage==Stage::Playing);}
 std::cout<<"findings="<<findings<<" positive_setups_verified=6 gameplay_executed=0\n";return findings?1:0;
}catch(const std::exception& e){std::cerr<<"INVALID_REVIEW_SETUP: "<<e.what()<<"\n";return 2;}}
