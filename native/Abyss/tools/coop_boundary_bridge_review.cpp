// Independent deterministic review of production transport boundaries.
// No game, Steam service, or network is started. Each case asserts its setup.
#include <Windows.h>
#include <iostream>
#include <map>
#include <cstdint>
#include <stdexcept>
static bool bridgeAvailable=true;
static HMODULE ReviewModule(LPCWSTR n){return n&&wcscmp(n,L"nrsc.dll")==0?reinterpret_cast<HMODULE>(static_cast<std::uintptr_t>(1)):nullptr;}
static ULONGLONG clockNow=100000;
static ULONGLONG ReviewClock(){return clockNow;}
#define GetTickCount64 ReviewClock
#define GetModuleHandleW ReviewModule
#include "abyss_coop_v6.h"
#undef GetTickCount64
#undef GetModuleHandleW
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
static bool Transport(abyss_reconnect::Snapshot& s){if(!bridgeAvailable)return false;s.self=selfId;s.owner=ownerId;s.master=masterId;s.savedMaster=savedMasterId;s.expedition=expeditionId;s.nativeLive=nativeLive;return true;}
static Api Endpoint(){Api a;a.matchmaking=a.user=&members;a.self=Self;a.owner=Owner;a.count=Count;a.member=Member;a.data=Data;a.setData=SetData;a.memberData=MemberData;a.setMemberData=SetMemberData;a.transport=Transport;return a;}
static Packet Initial(){Packet p;p.lobby=p.master=100;p.expedition=200;p.owner=p.origin=10;p.run=4400;p.token=123;p.sequence=1;p.stage=Stage::Playing;p.roster=members;p.rosterCount=3;p.layers[0]=25;return p;}
static void Tick(Runtime& r){r.Pump(clockNow);}
static Packet Client(Runtime& r){r.AttachForTest(Endpoint());auto p=Initial();wire=Encode(p);Tick(r);clockNow+=1000;p.sequence++;wire=Encode(p);Tick(r);Require(r.Read().fresh,"Client positive setup was not fresh");r.ObserveGame(true);return p;}
static Packet Host(Runtime& r){selfId=ownerId=10;nativeLive=false;r.AttachForTest(Endpoint());Tick(r);abyss::Layers a{};a[0]=25;r.Publish(123,a,Stage::Armed);clockNow+=1000;Tick(r);Require(r.Read().fresh,"Host arming positive setup failed");nativeLive=true;r.Publish(123,a,Stage::Playing);clockNow+=1000;Tick(r);Require(r.Read().fresh&&r.Read().packet.expedition==200,"Host playing positive setup failed");r.ObserveGame(true);return r.Read().packet;}
static unsigned findings=0;
static void Finding(const char* name,bool b){std::cout<<name<<"="<<b<<"\n";findings+=b;}
int main(){try{Reset();Runtime r;auto p=Client(r);const auto before=r.Read();bridgeAvailable=false;clockNow+=200;Tick(r);auto after=r.Read();
  Require(after.retained&&!after.fresh&&after.uncertain&&!after.nativeLive&&!after.allAck&&!after.terminal,"torn snapshot did not preserve bounded, grant-disabled state");
  clockNow+=UnknownGraceMs+1;Tick(r);after=r.Read();Require(after.suspended&&!after.terminal&&!after.retained&&after.packet.token==p.token,"long unknown retired token");
  bridgeAvailable=true;p.sequence++;wire=Encode(p);clockNow+=200;Tick(r);after=r.Read();Require((after.fresh||after.retained)&&!after.uncertain&&after.nativeLive&&after.packet.token==p.token,"same run failed to recover after long bridge loss");
  std::cout<<"single_torn_bridge_snapshot_dropped_live_run=0 long_gap_suspended_without_block=1 same_run_recovered=1 production_nrsc_presence_simulated=1 gameplay_executed=0\n";return 0;
 }catch(const std::exception& e){std::cerr<<"INVALID_REVIEW_SETUP: "<<e.what()<<"\n";return 2;}}
