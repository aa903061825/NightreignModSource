// Real two-process transport fixture using copies of 's existing local Steam runtime.
// No game, NRSC entrypoint, save, registry write, keyboard or screen is used.
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cstdarg>
#include "abyss_coop.h"
using namespace abyss_coop;
static void Log(const char* f,...){char b[2048]{};va_list a;va_start(a,f);vsnprintf(b,sizeof(b),f,a);va_end(a);std::cout<<b<<std::endl;}
template<class F>F Find(HMODULE m,const char* n){auto f=reinterpret_cast<F>(GetProcAddress(m,n));if(!f)throw std::runtime_error(n);return f;}
int wmain(int argc,wchar_t** argv){
 if(argc!=4){std::cerr<<"usage: host|client work-root isolated-runtime\n";return 2;}
 const bool host=std::wstring(argv[1])==L"host";const std::filesystem::path work=argv[2],folder=argv[3];
 try{
  SetEnvironmentVariableW(L"ELDENNR_LOCALCOOP_RUNTIME",folder.c_str());
  SetEnvironmentVariableW(L"ELDENNR_LOCALCOOP_STEAMID",host?L"76561201860265729":L"76561201860265730");
  SetEnvironmentVariableW(L"ELDENNR_LOCALCOOP_GRAPHICS",L"");
  auto steam=LoadLibraryW((folder/L"steam_api64.dll").c_str());if(!steam)throw std::runtime_error("steam_api load");
  auto redirect=LoadLibraryW((folder/L"EldenNRLocalCoopSteamRedirect.dll").c_str());if(!redirect)throw std::runtime_error("isolated existing redirect load");
  // The existing redirect installs once in DllMain; do not apply its IAT hooks twice.
  SetEnvironmentVariableW(L"SteamAppId",L"480");SetEnvironmentVariableW(L"SteamGameId",L"480");
  auto init=Find<bool(*)()>(steam,"SteamAPI_Init");auto callbacks=Find<void(*)()>(steam,"SteamAPI_RunCallbacks");
  auto shutdown=Find<void(*)()>(steam,"SteamAPI_Shutdown");if(!init())throw std::runtime_error("isolated Steam init failed");
  Api a;a.matchmaking=Find<void*(*)()>(steam,"SteamAPI_SteamMatchmaking_v009")();a.user=Find<void*(*)()>(steam,"SteamAPI_SteamUser_v021")();
  a.self=Find<decltype(a.self)>(steam,"SteamAPI_ISteamUser_GetSteamID");a.owner=Find<decltype(a.owner)>(steam,"SteamAPI_ISteamMatchmaking_GetLobbyOwner");
  a.count=Find<decltype(a.count)>(steam,"SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");a.member=Find<decltype(a.member)>(steam,"SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
  a.data=Find<decltype(a.data)>(steam,"SteamAPI_ISteamMatchmaking_GetLobbyData");a.setData=Find<decltype(a.setData)>(steam,"SteamAPI_ISteamMatchmaking_SetLobbyData");
  a.memberData=Find<decltype(a.memberData)>(steam,"SteamAPI_ISteamMatchmaking_GetLobbyMemberData");a.setMemberData=Find<decltype(a.setMemberData)>(steam,"SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
  a.registerCallback=Find<decltype(a.registerCallback)>(steam,"SteamAPI_RegisterCallback");
  auto create=Find<Id(*)(void*,int,int)>(steam,"SteamAPI_ISteamMatchmaking_CreateLobby");auto join=Find<Id(*)(void*,Id)>(steam,"SteamAPI_ISteamMatchmaking_JoinLobby");auto leave=Find<void(*)(void*,Id)>(steam,"SteamAPI_ISteamMatchmaking_LeaveLobby");
  if(!a.Ready())throw std::runtime_error("public flat API incomplete");
  // Use the same callback objects and pump as the production worker.
  Runtime r;r.AttachForTest(a);if(host)create(a.matchmaking,0,2);
  bool joined=false,lobbySaved=false;int round=0,phase=0,received=0,cancelled=0;Id seen=0,lastCancelled=0;ULONGLONG at=GetTickCount64(),begin=at;
  abyss::Layers layers{};for(std::size_t i=0;i<layers.size();++i)layers[i]=std::int8_t(i<6?5:abyss::MinLayer(i));
  for(;;){
   const auto now=GetTickCount64();if(now-begin>75000)throw std::runtime_error("actual Steam transport timed out");
   callbacks();r.Pump(now);const auto s=r.Read();
   if(host){
    if(s.party.Valid()&&!lobbySaved){std::ofstream(work/L"lobby-id.txt")<<s.party.lobby;lobbySaved=true;Log("LOBBY_CREATED|lobby=%llu|self=%llu",s.party.lobby,s.party.self);}
    if(s.party.count==2&&phase==0&&round<3){r.Publish(0x65432000u+round,layers,Stage::Armed);phase=1;at=now;}
    if(phase==1&&s.allAck&&s.packet.token==0x65432000u+round){r.Publish(s.packet.token,layers,Stage::Departing);phase=2;at=now;Log("REAL_PEER_ACK|round=%d|token=%u|members=%d",round+1,s.packet.token,s.party.count);}
    if(phase==2&&now-at>2500){r.Disarm();phase=3;at=now;}
    if(phase==3&&now-at>2500){++round;phase=0;if(round==3)break;}
   }else{
    if(!joined){std::ifstream in(work/L"lobby-id.txt");Id lobby=0;if(in>>lobby){join(a.matchmaking,lobby);joined=true;}}
    if(s.fresh){
     if(s.party.GetRole()!=Role::Client||s.packet.layers!=layers)throw std::runtime_error("real metadata lost role or one of18 layers");
     r.Acknowledge(s.packet,true);
     if(s.packet.stage==Stage::Departing&&seen!=s.packet.token){seen=s.packet.token;++received;Log("REAL_CLIENT_PACKET|round=%d|token=%u|owner=%llu|self=%llu|layers=18",received,s.packet.token,s.party.owner,s.party.self);}
    }else if(s.packet.stage==Stage::Off&&seen&&lastCancelled!=seen){lastCancelled=seen;++cancelled;Log("REAL_CLIENT_OFF|round=%d",cancelled);}
    if(received==3&&cancelled==3)break;
   }
   Sleep(50);
  }
  auto s=r.Read();leave(a.matchmaking,s.party.lobby);shutdown();
  std::ofstream out(work/(host?L"host-result.json":L"client-result.json"));
  out<<"{\"status\":\"PASS\",\"rounds\":3,\"role\":\""<<(host?"host":"client")<<"\",\"actualSteamCallbacks\":true,\"actualLocalCoopLibraries\":true,\"actualTwoProcessNetwork\":true,\"all18Layers\":true,\"explicitCancellation\":true,\"gameLaunched\":false,\"nativeInventoryExecuted\":false}\n";
  std::cout<<"REAL_LOCAL_COOP_TRANSPORT_PASS"<<std::endl;return 0;
 }catch(const std::exception& e){std::cerr<<"STEAM_FIXTURE_FAILED: "<<e.what()<<std::endl;return 1;}
}
