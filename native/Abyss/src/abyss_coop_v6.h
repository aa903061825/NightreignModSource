// Public Steam metadata selected by the exact live reconnect A/B pair.
#pragma once
#include "abyss_coop_protocol.h"
#include "abyss_coop_p2p.h"
#include "abyss_reconnect_abi.h"
#include "abyss_run_store.h"
#include <Windows.h>
#include <atomic>
#include <mutex>
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
namespace abyss_coop {
using LogFn=void(*)(const char*,...);
struct Api {
 void* matchmaking{};void* user{};
 Id(__cdecl* self)(void*){};Id(__cdecl* owner)(void*,Id){};
 int(__cdecl* count)(void*,Id){};Id(__cdecl* member)(void*,Id,int){};
 const char*(__cdecl* data)(void*,Id,const char*){};
 bool(__cdecl* setData)(void*,Id,const char*,const char*){};
 const char*(__cdecl* memberData)(void*,Id,Id,const char*){};
 void(__cdecl* setMemberData)(void*,Id,const char*,const char*){};
 void(__cdecl* registerCallback)(void*,int){};
 bool(*transport)(abyss_reconnect::Snapshot&){};
 P2pApi p2p{}; // optional Steam P2P copy of the handshake (abyss_coop_p2p.h)
 bool Ready()const{return matchmaking&&user&&self&&owner&&count&&member&&data&&setData&&memberData&&setMemberData;}
};
class Runtime;
class Callback {
public:
 virtual void Run(void* value);
 virtual void Run(void* value,bool failure,Id){if(!failure)Run(value);}
 virtual int GetCallbackSizeBytes(){return size_;}
 unsigned char flags{};int id{};Runtime* runtime{};int size_{};
 Callback(Runtime* r,int callback,int size):id(callback),runtime(r),size_(size){}
};
inline bool SafeCopy(char* out,const char* value,std::size_t capacity)noexcept {
 __try {if(!value){out[0]=0;return true;}for(std::size_t i=0;i<capacity;++i){out[i]=value[i];if(!out[i])return true;}out[0]=0;return false;}
 __except(EXCEPTION_EXECUTE_HANDLER){out[0]=0;return false;}
}
inline std::string ReadText(const char* value){char text[512]{};return SafeCopy(text,value,sizeof(text))?std::string(text):std::string{};}
inline bool ResumeProof(const Packet& p,const Party& party,const abyss_reconnect::Snapshot& t){
 return t.nativeLive&&p.stage==Stage::Playing&&p.run&&p.token&&p.origin&&p.Member(party.self)&&t.self==party.self&&
  p.master==t.savedMaster&&p.expedition&&p.expedition==t.expedition&&(!t.master||t.master==p.master)&&
  (party.lobby==p.master||party.lobby==p.expedition);
}
// May the PARAM rows of the run being played stay while its room can't vouch for it? Living enemies read
// the HP multiplier straight from the row, and the game scales current HP up when a maximum rises: rows
// taken off and put back mid-fight hand a nearly dead boss its full bar (three times in one
// fight). So a stale, empty or unproven room read is no
// reason to let go. While the game itself is in the run's day, only positive evidence is: another run or
// config, another player or native expedition, an ended run, a different build.
// Rows only. It grants no permission, ACK or world proof.
inline bool RunRowsStay(const Packet& run,const State& s,std::uint32_t previous,bool playing,bool bridged,const abyss_reconnect::Snapshot& t){
 if(!playing||!run.token||!run.run||previous!=run.token||s.terminal||s.buildMismatch)return false;
 if(s.packet.token&&!SameConfig(run,s.packet))return false;
 if(!bridged||!t.nativeLive)return true; // no answer names no other expedition
 const Id expedition=run.expedition?run.expedition:s.packet.expedition;
 return (!s.party.self||t.self==s.party.self)&&t.savedMaster==run.master&&(!expedition||t.expedition==expedition);
}
// The same question at the moment the native world setup runs (abyss_world_generation.h), before
// this player's room poll has re-read anything. Either RevenantFix's live native B is this run's B,
// or (restart path: the world is generated about 6 s before RevenantFix commits B) the player is
// in this run's master room A while its owner still publishes the run there; a member in A can only
// load the room's live expedition. Roster membership is required either way.
enum class WorldProof:unsigned {None,NativeB,MasterRoom};
// Captured with the world candidate in the same pump, including before the client is armed.
struct WorldLord {Id lobby{},owner{},self{};Lord value{};std::uint64_t advancedAt{};};
// The arena guard's last answer (abyss_lord_guard.h).
struct ArenaVerdict {bool wrong=false;Lord room{};unsigned right=0,same=0;std::uint64_t at=0;};
inline constexpr std::uint64_t ArenaClearMs=20000;
inline const char* WorldProofName(WorldProof p){return p==WorldProof::NativeB?"native_b":p==WorldProof::MasterRoom?"master_room":"none";}
inline WorldProof WorldGenerationProof(const Packet& p,bool liveRoom,const abyss_reconnect::Snapshot& t){
 if(!t.self||p.stage!=Stage::Playing||!p.run||!p.token||!p.origin||!p.master||!p.expedition||!p.Member(t.self)||t.savedMaster!=p.master)return WorldProof::None;
 if(t.nativeLive)return t.expedition==p.expedition&&(!t.master||t.master==p.master)?WorldProof::NativeB:WorldProof::None;
 return liveRoom&&t.master==p.master&&(!t.expedition||t.expedition==p.expedition)?WorldProof::MasterRoom:WorldProof::None;
}
// ResumeProof needs RevenantFix's native B authority (nativeLive). A member without it
// (e.g. seats 4–6 in six-player Seamless parties) can lose 永夜 at the owner's first
// Playing heartbeat and fall back to plain 深夜. A member that armed this exact proposal in the hub
// (fresh pre-departure heartbeat + its own receipt) follows the same run into play on the
// heartbeat; a run first seen while Playing (reconnect, restart) still needs ResumeProof.
// The owner may change to another original member (a successor republishes the same config).
inline bool FollowProof(const Packet& p,const Party& party,const Packet& armed){
 return armed.token&&p.stage==Stage::Playing&&SameConfig(armed,p)&&armed.Member(p.owner)&&
  armed.Member(party.owner)&&p.Member(party.self)&&(party.lobby==p.master||party.lobby==p.expedition);
}
// A roster seat without native B that did not arm in the hub (its import or parameters were not
// ready before departure, or it restarted and came back) had no way into the run: seats 1–3 are
// rescued by ResumeProof, seats 4–6 ran plain 深夜 with no opening seed and no level-up orbs.
// It adopts the owner's advancing Playing heartbeat once its own game is in that expedition's
// day; a player still in the hub (or not in the roster) never does.
inline bool LateProof(const Packet& p,const Party& party,bool inExpedition){
 return inExpedition&&party.GetRole()==Role::Client&&p.token&&p.run&&p.stage==Stage::Playing&&
  p.Member(party.self)&&p.Member(party.owner)&&(party.lobby==p.master||party.lobby==p.expedition);
}
// Whether a member keeps 永夜 parameters this poll. previous = the token it already imported;
// in play that needs native B, or the same token held by FollowProof / a confirmed retained run.
// A follower that never imported the token (late adoption) may import it while fresh.
inline bool ClientAllowed(const State& s,std::uint32_t previous,bool runConfirmed){
 return (s.fresh||s.retained)&&s.packet.token&&s.packet.stage!=Stage::Off&&
  (s.packet.stage!=Stage::Playing||s.nativeLive||(previous==s.packet.token&&(s.followed||runConfirmed&&s.retained))||
   (!previous&&s.followed&&s.fresh));
}
// A reconnect goes title -> load, and the load shows the hub flag before the day:
// read as "returned to hub" it settled and blocked the live run, and the returning
// player never re-armed. After an exit from A the first hub
// sighting is held while the run is still this party's live run; the next day
// consumes the exit. Past the window it settles as before.
// The room's owner is held too: with gbe owner failover a successor carries the run on, and
// the old owner comes back as a member (its quit settled the run as abandoned and
// left a tombstone; after the restart it never re-armed — plain 深夜 HP, golden seed refused).
inline constexpr std::uint64_t RejoinHoldMs=120000;
// three failed native B joins and a full A took 241 s. Only an
// advancing, same-run A heartbeat during the suspended exit earns this longer
// budget. It is measured from the first hub flag, never from the last packet.
inline constexpr std::uint64_t RejoinRetryHoldMs=300000;
inline std::uint64_t RejoinLimit(const State& s){return s.rejoinRetry?RejoinRetryHoldMs:RejoinHoldMs;}
inline bool HoldForRejoin(const State& s,std::uint32_t runToken,std::uint32_t localHostToken,
 bool runConfirmed,std::uint32_t resumedSerial,std::uint64_t heldSince,std::uint64_t now){
 if(!runConfirmed||!runToken||!s.rejoinSerial||s.rejoinSerial==resumedSerial||s.packet.token!=runToken)return false;
 // A stalled room worker may keep an existing wait until its original deadline.
 // Never start a hold on stale evidence, authorize play or count another exit.
 if(s.packet.stage!=Stage::Playing||s.terminal||s.buildMismatch||
    (!s.fresh&&!s.retained&&!s.rejoinGap&&!(heldSince&&s.delayedNativeRejoin)))return false;
 if(localHostToken&&localHostToken!=runToken)return false; // a new session of this player's own
 if(s.party.Valid()&&s.party.lobby!=s.packet.master&&s.party.lobby!=s.packet.expedition)return false;
 if(s.party.Valid()&&s.party.self==s.party.owner&&s.packet.rosterCount+s.packet.lateCount<2)return false; // nobody carries a solo run on
 return !heldSince||(now>=heldSince&&now-heldSince<RejoinLimit(s));
}
// The exit from A is counted by the 200 ms room pump; the hub flag of a quit can reach the
// render poll first (A left at .317, hub settle at .531). A hub sighting that would
// be held but has no new exit counted yet waits this long for the pump before settling.
inline constexpr std::uint64_t ExitCountGraceMs=1500;
inline bool AwaitExitCount(const State& s,std::uint32_t runToken,std::uint32_t localHostToken,
 bool runConfirmed,std::uint32_t resumedSerial,std::uint64_t waitingSince,std::uint64_t now){
 if(!runConfirmed||!runToken||(s.rejoinSerial&&s.rejoinSerial!=resumedSerial)||s.packet.token!=runToken)return false;
 if(s.packet.stage!=Stage::Playing||s.terminal||s.buildMismatch||(!s.fresh&&!s.retained&&!s.rejoinGap)||s.nativeLive)return false;
 if(localHostToken&&localHostToken!=runToken)return false;
 if(s.party.Valid()&&s.party.lobby!=s.packet.master&&s.party.lobby!=s.packet.expedition)return false;
 if(s.party.Valid()&&s.party.self==s.party.owner&&s.packet.rosterCount+s.packet.lateCount<2)return false; // nobody carries a solo run on
 return !waitingSince||(now>=waitingSince&&now-waitingSince<ExitCountGraceMs);
}
class Runtime {
 std::mutex mutex_;State state_{};Packet host_{};abyss_curse::Spec curse_{};std::string ackWanted_{};std::uint32_t ackToken_{}; // the run this member armed (its receipt)
 Api api_{};Receiver receiver_{};std::array<std::atomic<Id>,8> candidates_{};
 std::atomic<unsigned> nextCandidate_{};std::atomic<bool> started_{},confirmed_{};
 std::uint32_t sequence_{},publishedToken_{},roomPulses_{};Stage publishedStage_{Stage::Off};Id publishedLobby_{},ackLobby_{};std::string sentAck_{};
 std::uint64_t publishAt_{},verifiedAt_{};std::uint32_t blockedToken_{};std::atomic<std::uint32_t> blockRequest_{};
 std::atomic<std::uint32_t> nativeStartedToken_{};
 Packet followed_{}; // the owner's proposal this member armed before departure (FollowProof)
 std::uint32_t nativeProofToken_{}; // a run this member held with native B proof (ResumeProof)
 std::uint32_t presenceToken_{},leftSerial_{};std::uint64_t presenceGeneration_{};bool present_{};
 std::uint32_t excludedToken_{},missingToken_{};std::array<Id,6> missingLogged_{}; // diagnostics only
 std::atomic<bool> inExpedition_{}; // the local game is in an expedition day (LateProof, follower gaps)
 Callback entered_{this,504,24},updated_{this,505,24},changed_{this,506,32};LogFn log_{};
 std::atomic<unsigned> depthLocal_{5},depthHost_{0};Id depthOwner_{},depthLobby_{};unsigned depthSent_{};std::uint64_t depthAt_{};
 std::atomic<int> deepLocal_{0},deepHost_{-1};int deepSent_{-1};
 // Nightlord (abyss_native_lord.h): this machine's run token<<32 | everdark<<8 | lord, set by the game side;
 // the room owner's, read from LordKey. Guarded by mutex_ except lordLocal_.
 std::atomic<std::uint64_t> lordLocal_{0};Lord lordOwner_{};Id lordOwnerId_{},lordLobby_{},lordMaster_{};std::uint64_t lordSent_{},lordAt_{};
 // Arena guard: valid<<18 | standing<<17 | everdark<<8 | lord, set by the game side; the text sent, and since when the verdict is off.
 std::atomic<std::uint32_t> arenaLocal_{0};std::array<Id,3> arenaRooms_{};std::string arenaSent_{};std::uint64_t arenaOffAt_{};
 Lord roomLord_{};ArenaVerdict arena_{}; // worldMutex_
 // The run a world generated now would belong to (read on the game thread; never under mutex_).
 std::mutex worldMutex_;Packet world_{};bool worldLiveRoom_{};WorldLord worldLord_{};Packet roomSeen_{};std::uint64_t roomAdvancedAt_{};
 P2pMirror p2p_{};SteamP2p steamP2p_{};std::uint64_t p2pSettingsLogged_{},p2pStatsAt_{};std::array<std::uint64_t,6> p2pAckLogged_{};
 // A member's AckKey value: written to the room only when it changes (2.7.0 rewrote the empty value
 // every 200 ms while idle), and sent to the owner over P2P as well (abyss_coop_p2p.h).
 void SetAck(const Party& party,const std::string& value,std::uint64_t now){
  if(ackLobby_!=party.lobby||sentAck_!=value){api_.setMemberData(api_.matchmaking,party.lobby,AckKey,value.c_str());ackLobby_=party.lobby;sentAck_=value;}
  p2p_.SendAck(api_.p2p,party,value,now);
 }
 template<class F>static F Export(HMODULE m,const char* n){return reinterpret_cast<F>(GetProcAddress(m,n));}
 bool BindApi(){
  auto m=GetModuleHandleW(L"steam_api64.dll");if(!m||!GetModuleHandleW(L"nrsc.dll"))return false;
  const auto pipe=Export<int(__cdecl*)()>(m,"SteamAPI_GetHSteamPipe");if(!pipe||!pipe())return false;
  auto mm=Export<void*(__cdecl*)()>(m,"SteamAPI_SteamMatchmaking_v009");auto u=Export<void*(__cdecl*)()>(m,"SteamAPI_SteamUser_v021");if(!mm||!u)return false;
  Api a;a.matchmaking=mm();a.user=u();
  a.self=Export<decltype(a.self)>(m,"SteamAPI_ISteamUser_GetSteamID");a.owner=Export<decltype(a.owner)>(m,"SteamAPI_ISteamMatchmaking_GetLobbyOwner");
  a.count=Export<decltype(a.count)>(m,"SteamAPI_ISteamMatchmaking_GetNumLobbyMembers");a.member=Export<decltype(a.member)>(m,"SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex");
  a.data=Export<decltype(a.data)>(m,"SteamAPI_ISteamMatchmaking_GetLobbyData");a.setData=Export<decltype(a.setData)>(m,"SteamAPI_ISteamMatchmaking_SetLobbyData");
  a.memberData=Export<decltype(a.memberData)>(m,"SteamAPI_ISteamMatchmaking_GetLobbyMemberData");a.setMemberData=Export<decltype(a.setMemberData)>(m,"SteamAPI_ISteamMatchmaking_SetLobbyMemberData");
  a.registerCallback=Export<decltype(a.registerCallback)>(m,"SteamAPI_RegisterCallback");if(!a.Ready()||!a.registerCallback||!a.self(a.user))return false;
  const bool p2p=steamP2p_.Bind(m);if(p2p)a.p2p=steamP2p_.Api();
  api_=a;a.registerCallback(&entered_,504);a.registerCallback(&updated_,505);a.registerCallback(&changed_,506);
  if(log_)log_("ABYSS_COOP_API_READY|transport=public_metadata|master_expedition_bridge=V1|callbacks_abi_preserved=1");
  if(log_)log_("ABYSS_COOP_P2P_READY|ok=%u|messages=%u|legacy=%u|channel=%d",unsigned(p2p),unsigned(steamP2p_.Modern()),unsigned(steamP2p_.Legacy()),P2pChannel);
  return true;
 }
 //why: 0 read, 1 no RevenantFix.dll, 2 no export, 3 query said no, 4 ABI version/size.
 bool Transport(abyss_reconnect::Snapshot& t,int* why=nullptr){
  int code=0;bool ok=false;
  if(api_.transport){ok=api_.transport(t);code=ok?0:3;}
  else{auto m=GetModuleHandleW(L"RevenantFix.dll");auto q=m?Export<abyss_reconnect::Query>(m,abyss_reconnect::ExportName):nullptr;
   if(!m)code=1;else if(!q)code=2;else if(q(&t)!=1)code=3;else if(t.version!=1||t.size!=sizeof(t))code=4;else ok=true;}
  if(why)*why=code;return ok;
 }
 // One line whenever what the bridge names (or the room read from it) changes; a flickering bridge
 // keeps logging, but after 40 lines only once per 10 s.
 std::array<std::uint64_t,10> transportSeen_{};unsigned transportLogs_{};std::uint64_t transportLogAt_{};
 void LogTransport(bool bridged,int why,const abyss_reconnect::Snapshot& t,const Party& party,Id self,std::uint64_t now){
  const bool nrsc=GetModuleHandleW(L"nrsc.dll")!=nullptr;
  const std::array<std::uint64_t,10> key{std::uint64_t(why),std::uint64_t(nrsc),std::uint64_t(bridged&&t.self==self),t.master,t.savedMaster,t.expedition,
   std::uint64_t(t.nativeLive),party.lobby,std::uint64_t(party.count),party.owner};
  if(key==transportSeen_||(transportLogs_>=40&&now-transportLogAt_<10000))return;
  transportSeen_=key;++transportLogs_;transportLogAt_=now;
  static const char* const names[]={"ok","no_revenantfix","no_export","refused","abi"};
  if(log_)log_("ABYSS_COOP_TRANSPORT|bridge=%s|nrsc=%u|self_match=%u|master=%llu|saved=%llu|expedition=%llu|owner=%llu|live=%u|room=%llu|members=%d|room_owner=%llu|source=%s",
   names[why>=0&&why<=4?why:3],unsigned(nrsc),unsigned(bridged&&t.self==self),t.master,t.savedMaster,t.expedition,t.owner,unsigned(t.nativeLive),
   party.lobby,party.count,party.owner,bridged?"bridge":nrsc?"none":"steam_callbacks");
 }
 Party ReadParty(Id lobby){
  Party p;if(!lobby||!api_.Ready())return p;p.lobby=lobby;p.self=api_.self(api_.user);p.owner=api_.owner(api_.matchmaking,lobby);p.count=api_.count(api_.matchmaking,lobby);
  if(p.count<1||p.count>6)return {};for(int i=0;i<p.count;++i)p.members[i]=api_.member(api_.matchmaking,lobby,i);std::sort(p.members.begin(),p.members.begin()+p.count);
  if(!p.Valid()||p.owner!=api_.owner(api_.matchmaking,lobby)||p.count!=api_.count(api_.matchmaking,lobby))return {};
  std::array<Id,6> c{};for(int i=0;i<p.count;++i)c[i]=api_.member(api_.matchmaking,lobby,i);std::sort(c.begin(),c.begin()+p.count);return c==p.members?p:Party{};
 }
 // The owner republishes its depth every 5 s; members keep the last value they read
 // while the room is briefly unreadable and drop it only when the owner changes.
 void DepthStep(const Party& party,std::uint64_t now){
  if(!party.Valid())return;
  if(party.self==party.owner){
   if(depthHost_.exchange(0)&&log_)log_("DEEPNIGHT_DEPTH_HOST|cleared=1|role=%s",RoleName(party.GetRole()));
   deepHost_=-1;
   depthOwner_=party.owner;const unsigned d=depthLocal_.load();const int r=deepLocal_.load();
   if(party.lobby!=depthLobby_||d!=depthSent_||r!=deepSent_||now>=depthAt_){
    const char text[2]={char('0'+d),0},row[2]={char('0'+(r?1:0)),0};
    if(api_.setData(api_.matchmaking,party.lobby,DepthKey,text)&&api_.setData(api_.matchmaking,party.lobby,DeepRowKey,row)){
     if(log_&&(party.lobby!=depthLobby_||d!=depthSent_||r!=deepSent_))log_("DEEPNIGHT_DEPTH_PUBLISH|lobby=%llu|depth=%u|deep_row=%d|members=%d",party.lobby,d,r,party.count);
     depthLobby_=party.lobby;depthSent_=d;deepSent_=r;depthAt_=now+5000;
    }
   }
   return;
  }
  if(party.owner!=depthOwner_){depthOwner_=party.owner;depthHost_=0;deepHost_=-1;depthLobby_=0;depthSent_=0;deepSent_=-1;}
  {
   const auto row=ReadText(api_.data(api_.matchmaking,party.lobby,DeepRowKey));
   if(row.size()==1&&(row[0]=='0'||row[0]=='1')){
    const int v=row[0]-'0';
    if(deepHost_.exchange(v)!=v&&log_)log_("DEEPNIGHT_ROW_FOLLOW|lobby=%llu|owner=%llu|deep_row=%d",party.lobby,party.owner,v);
   }
  }
  const auto text=ReadText(api_.data(api_.matchmaking,party.lobby,DepthKey));
  if(text.size()==1&&text[0]>='1'&&text[0]<='5'){
   const unsigned d=unsigned(text[0]-'0');
   if(depthHost_.exchange(d)!=d&&log_)log_("DEEPNIGHT_DEPTH_FOLLOW|lobby=%llu|owner=%llu|depth=%u",party.lobby,party.owner,d);
  }
 }
 // The owner republishes its game's nightlord for the run it plays every 5 s (only a value the map
 // loader can use); members keep the last one read and drop it when the owner changes. A member
 // that came back through the previous-session path may hold none: it follows this one.
 void LordStep(const Party& party,const Packet& run,const abyss_reconnect::Snapshot& t,std::uint64_t now){
  if(!party.Valid())return;
  if(party.self==party.owner){
   lordOwner_={};lordOwnerId_=party.owner;
   const std::uint64_t v=lordLocal_.load();if(!v)return;
   const bool changed=party.lobby!=lordLobby_||v!=lordSent_;
   if(!changed&&now<lordAt_)return;
   const Lord l{std::uint32_t(v>>32),std::uint8_t(v&0xff),std::uint8_t((v>>8)&0xff)};
   const auto text=EncodeLord(l);if(text.empty())return;
   // Keep the immediate B write. Spend ONE of its existing 5 s refreshes on A per value:
   // a returning member reads A until after world generation. Routing the refresh to A
   // must not count as a party change and trigger an extra B write on the next pump.
   const bool mirror=!changed&&run.master&&run.master!=lordMaster_&&run.master!=party.lobby&&
    run.token==l.token&&run.owner==party.self&&run.expedition==party.lobby&&ResumeProof(run,party,t)&&
    api_.owner(api_.matchmaking,run.master)==party.self;
   const Id room=mirror?run.master:party.lobby;
   lordAt_=now+5000;
   if(api_.setData(api_.matchmaking,room,LordKey,text.c_str())){
    if(log_&&(changed||mirror))log_("ABYSS_NIGHTLORD_PUBLISH|lobby=%llu|token=%u|lord=%u|everdark=%u|members=%d|mirror=%u",room,l.token,unsigned(l.lord),unsigned(l.everdark),party.count,unsigned(mirror));
    if(changed)lordMaster_=0;
    if(mirror)lordMaster_=room;
    lordLobby_=party.lobby;lordSent_=v;
   }
   return;
  }
  if(party.owner!=lordOwnerId_){lordOwnerId_=party.owner;lordOwner_={};lordLobby_=lordMaster_=lordSent_=0;}
  Lord l{};if(!DecodeLord(ReadText(api_.data(api_.matchmaking,party.lobby,LordKey)),l))return;
  if(log_&&(l.token!=lordOwner_.token||l.lord!=lordOwner_.lord||l.everdark!=lordOwner_.everdark))
   log_("ABYSS_NIGHTLORD_OWNER|lobby=%llu|owner=%llu|token=%u|lord=%u|everdark=%u",party.lobby,party.owner,l.token,unsigned(l.lord),unsigned(l.everdark));
  lordOwner_=l;
 }
 // The nightlord of the run being played in this room: the owner's LordKey, only while the same room publishes that
 // very run as Playing. The owner reads its own room back too: a crashed owner may have come back with no lord.
 // A returning member whose run never re-attached reads A while the others play in B, so each line goes to both.
 // A verdict once raised needs ArenaClearMs without grounds before it falls, so a short lobby gap can't let a kill through.
 void ArenaStep(const Party& party,bool parsed,const Packet& observed,std::uint64_t now){
  const auto v=arenaLocal_.load();const bool inArena=(v>>18&1)!=0;
  Lord room{};
  if(party.Valid()&&parsed&&observed.stage==Stage::Playing&&observed.token){
   if(party.self!=party.owner)room=lordOwner_;
   else if(inArena||!lordLocal_.load())(void)DecodeLord(ReadText(api_.data(api_.matchmaking,party.lobby,LordKey)),room);
   if(room.token!=observed.token)room={};
  }
  ArenaVerdict next;next.room=room;next.at=now;
  const Arena mine{{room.token,std::uint8_t(v&0xff),std::uint8_t(v>>8&0xff)},(v>>17&1)!=0};
  // Nothing to do in the field, or while the room's run can't be read; leaving an arena takes the line back.
  if(party.Valid()&&(inArena?room.Valid():!arenaSent_.empty())){
   const auto text=inArena?EncodeArena(mine):std::string{};
   std::array<Id,3> rooms{party.lobby};
   {unsigned k=1;for(const Id r:{observed.master,observed.expedition})if(parsed&&r&&std::find(rooms.begin(),rooms.end(),r)==rooms.end()&&ReadParty(r).self==party.self)rooms[k++]=r;}
   if(arenaRooms_!=rooms||arenaSent_!=text){
    for(const Id r:rooms)if(r)api_.setMemberData(api_.matchmaking,r,ArenaKey,text.c_str());arenaRooms_=rooms;arenaSent_=text;
    if(log_)log_("ABYSS_NIGHTLORD_ARENA|lobby=%llu|also=%llu,%llu|sent=%s|room_lord=%u/%u",rooms[0],rooms[1],rooms[2],text.empty()?"-":text.c_str(),unsigned(room.lord),unsigned(room.everdark));
   }
   if(inArena&&!SameLord(mine.lord,room)){
    std::array<Arena,6> others{};int n=0;
    for(int i=0;i<party.count&&n<int(others.size());++i)if(const Id m=party.members[i];m&&m!=party.self)
     for(const Id r:rooms)if(r&&DecodeArena(ReadText(api_.memberData(api_.matchmaking,r,m,ArenaKey)),others[n])&&others[n].lord.token==room.token){++n;break;}
    next.wrong=WrongArena(room,mine,others.data(),n,next.right,next.same);
   }
  }
  std::lock_guard<std::mutex> l(worldMutex_);
  roomLord_=room;
  if(next.wrong||!inArena)arenaOffAt_=0;
  else if(arena_.wrong){
   if(!arenaOffAt_)arenaOffAt_=now;
   if(now-arenaOffAt_<ArenaClearMs){next=arena_;next.at=now;}
  }
  arena_=next;
 }
 static bool SafeTick(Runtime* r,std::uint64_t n)noexcept{__try{r->Pump(n);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
 // Pumps of 20 ms or more (each holds mutex_ throughout, so a Read() on the present thread waits as long);
 // the ABYSS_SLOW line (dll_main.cpp) takes them every 10 s. guest 4 Hz hitch.
 std::atomic<std::uint32_t> pumpSlow_{},pumpSlowMaxUs_{};
 void NotePump(const LARGE_INTEGER& a,const LARGE_INTEGER& b){
  static const std::int64_t f=[]{LARGE_INTEGER q{};QueryPerformanceFrequency(&q);return q.QuadPart>0?q.QuadPart:1;}();
  const std::int64_t us=(b.QuadPart-a.QuadPart)*1000000/f;if(us<20000)return;
  ++pumpSlow_;const auto v=std::uint32_t(us>0xffffffffll?0xffffffffll:us);auto m=pumpSlowMaxUs_.load();while(v>m&&!pumpSlowMaxUs_.compare_exchange_weak(m,v)){}
 }
 static DWORD WINAPI Worker(void* v){auto& r=*static_cast<Runtime*>(v);std::uint64_t retry=0;for(;;){auto n=GetTickCount64();if(!r.api_.Ready()&&n>=retry){retry=n+1000;r.BindApi();}
  if(r.api_.Ready()){LARGE_INTEGER a{},b{};QueryPerformanceCounter(&a);const bool ok=SafeTick(&r,n);QueryPerformanceCounter(&b);r.NotePump(a,b);
   if(!ok){std::lock_guard<std::mutex> l(r.mutex_);r.state_.fresh=false;r.state_.allAck=false;if(r.log_)r.log_("ABYSS_COOP_API_FAULT|no_native_game_call=1");}}
  Sleep(200);}}
public:
 void Start(LogFn log){if(started_.exchange(true))return;log_=log;auto h=CreateThread(nullptr,0,Worker,this,0,nullptr);if(h)CloseHandle(h);else started_=false;}
 // Local 深夜 depth to publish when this player owns the room; the owner's depth (0 = none) otherwise.
 void SetLocalDepth(unsigned d){depthLocal_=d<1?1u:d>5?5u:d;}
 unsigned HostDepth()const{return depthHost_.load();}
 // This player's last confirmed row is 深夜 (published when owning the room); the owner's (-1 = none read) otherwise.
 void SetLocalDeep(bool deep){deepLocal_=deep?1:0;}
 int HostDeep()const{return deepHost_.load();}
 // This machine's nightlord for the run it plays (token 0 = none / not playing).
 void SetLocalLord(std::uint32_t token,std::uint8_t lord,std::uint8_t everdark){lordLocal_=token&&lord<=9&&everdark<=1?(std::uint64_t(token)<<32|std::uint64_t(everdark)<<8|lord):0;}
 // The room owner's nightlord for this run token, when one was read.
 bool OwnerLord(std::uint32_t token,Lord& out){std::lock_guard<std::mutex> l(mutex_);if(!token||lordOwner_.token!=token||!lordOwner_.Valid())return false;out=lordOwner_;return true;}
 // What this machine's arena was loaded with (abyss_lord_guard.h); known = false outside an arena.
 void SetLocalArena(bool known,std::uint8_t lord,std::uint8_t everdark,bool standing){arenaLocal_=known&&lord<=9&&everdark<=1?(1u<<18|(standing?1u<<17:0u)|std::uint32_t(everdark)<<8|lord):0u;}
 ArenaVerdict ArenaNow(){std::lock_guard<std::mutex> l(worldMutex_);return arena_;}
 bool RoomLord(Lord& out){std::lock_guard<std::mutex> l(worldMutex_);out=roomLord_;return out.Valid();}
 // Slow pumps (>= 20 ms) since the last call, and the longest in microseconds.
 void TakeSlowPumps(std::uint32_t& count,std::uint32_t& maxUs){count=pumpSlow_.exchange(0);maxUs=pumpSlowMaxUs_.exchange(0);}
 void SeeLobby(Id id){if(!id)return;for(auto& c:candidates_)if(c==id)return;candidates_[nextCandidate_.fetch_add(1)%8]=id;}
 State Read(){std::lock_guard<std::mutex> l(mutex_);auto s=state_;if(s.packet.token==blockRequest_.load()&&s.packet.token){s.fresh=s.retained=s.followed=false;s.terminal=true;}auto n=GetTickCount64();if(n<s.capturedAt||n-s.capturedAt>2000){
   // Keep this fact on the returned copy only. A new pump decides on its own evidence.
   s.agedNativeRun=n>=s.capturedAt&&s.nativeLive&&(s.fresh||s.retained)&&
    !s.terminal&&!s.buildMismatch&&s.packet.stage==Stage::Playing&&s.packet.Member(s.party.self);
   s.delayedNativeRejoin=s.rejoinSerial&&s.agedNativeRun;
   s.fresh=false;s.allAck=false;s.apiReady=false;s.retained=false;s.nativeLive=false;s.followed=false;s.uncertain=s.suspended=true;
  }return s;}
 // false means unreadable/loading, not a positive hub/end observation.
 void ObserveGame(bool confirmed){if(confirmed)confirmed_=true;}
 void ObserveExpedition(bool day){inExpedition_=day;}
 void ObserveNativeStart(std::uint32_t token){if(token)nativeStartedToken_=token;}
 bool NativeStarted(std::uint32_t token)const{return token&&nativeStartedToken_==token;}
 // Game-thread reads for abyss_world_generation: the Playing run this player would be loading
 // (liveRoom: its owner publishes it in the current room right now) and RevenantFix's live A/B.
 bool WorldGenerationCandidate(Packet& out,bool& liveRoom,WorldLord* lord=nullptr){
  {std::lock_guard<std::mutex> l(worldMutex_);out=world_;liveRoom=worldLiveRoom_;if(lord)*lord=worldLord_;}
  const auto block=blockRequest_.load();return out.token&&out.token!=block;
 }
 bool TransportNow(abyss_reconnect::Snapshot& t){return Transport(t);}
 // The 深渊 curse of the next proposal (off = 永夜); set at each commit, before its first Publish.
 void SetCurse(const abyss_curse::Spec& curse){std::lock_guard<std::mutex> l(mutex_);curse_=curse;}
 void Publish(std::uint32_t token,const abyss::Layers& layers,Stage stage){
  std::lock_guard<std::mutex> l(mutex_);if(!token)return;
  if(host_.token!=token){host_={};host_.curse=curse_;host_.lobby=host_.master=state_.party.lobby;host_.owner=host_.origin=state_.party.self;host_.roster=state_.party.members;host_.rosterCount=unsigned(state_.party.count);
   if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&host_.run),8,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0||!host_.run)host_.run=std::uint64_t(token)<<32|GetCurrentProcessId();}
  else if(host_.layers!=layers)return; // A token names one immutable proposal.
  host_.token=token;host_.layers=layers;
  if(unsigned(stage)>unsigned(host_.stage))host_.stage=stage;
 }
 void Acknowledge(const Packet& p,bool armed){std::lock_guard<std::mutex> l(mutex_);ackWanted_=armed&&p.build==LocalBuildId?Ack(p):std::string{};ackToken_=ackWanted_.empty()?0:p.token;}
 // A member owns no proposal: it retires only the run it armed itself. Retiring whatever the room
 // shows can block the owner's next pick if it replaces the armed one during
 // RestoreAbyss ("co-op new run") or while a member reopens the list.
 void Disarm(){std::lock_guard<std::mutex> l(mutex_);
  if(state_.party.GetRole()!=Role::Client||state_.packet.token==ackToken_){
   if(state_.packet.token)blockRequest_=state_.packet.token;
   auto off=state_.packet;off.stage=Stage::Off;off.token=0;runStore.SaveConfig(off,state_.party.self);
  }
  nativeStartedToken_=0;host_={};ackWanted_.clear();ackToken_=0;followed_={};nativeProofToken_=0;confirmed_=false;}
 void Block(std::uint32_t token){if(token){blockRequest_=token;nativeStartedToken_=0;}}
 void AttachForTest(const Api& a){api_=a;if(a.registerCallback){a.registerCallback(&entered_,504);a.registerCallback(&updated_,505);a.registerCallback(&changed_,506);}}
 bool ResetForTest(){if(started_)return false;std::lock_guard<std::mutex> l(mutex_);state_={};host_={};ackWanted_.clear();ackToken_=0;api_={};receiver_.Reset();for(auto& c:candidates_)c=0;nextCandidate_=0;sequence_=publishedToken_=roomPulses_=0;publishedStage_=Stage::Off;publishedLobby_=ackLobby_=0;sentAck_.clear();publishAt_=verifiedAt_=0;blockedToken_=0;blockRequest_=0;nativeStartedToken_=0;followed_={};nativeProofToken_=0;presenceToken_=leftSerial_=0;presenceGeneration_=0;present_=false;excludedToken_=missingToken_=0;missingLogged_={};inExpedition_=false;confirmed_=false;depthHost_=0;depthOwner_=depthLobby_=0;depthSent_=0;depthAt_=0;lordLocal_=0;lordOwner_={};lordOwnerId_=lordLobby_=lordMaster_=lordSent_=lordAt_=0;{std::lock_guard<std::mutex> w(worldMutex_);world_={};worldLiveRoom_=false;worldLord_={};roomLord_={};arena_={};}arenaLocal_=0;arenaRooms_={};arenaSent_.clear();arenaOffAt_=0;roomSeen_={};roomAdvancedAt_=0;p2p_.Reset();p2pSettingsLogged_=p2pStatsAt_=0;p2pAckLogged_={};pumpSlow_=0;pumpSlowMaxUs_=0;transportSeen_={};transportLogs_=0;transportLogAt_=0;return true;}
 void Pump(std::uint64_t now){
  // Steam's delayed self-read and a render-thread Publish/Disarm must be
  // serialized. Never write a snapshot back over the canonical host proposal.
  std::lock_guard<std::mutex> commandLock(mutex_);
  if(!api_.Ready())return;State old=state_;Packet request=host_;std::string wanted=ackWanted_;
  abyss_reconnect::Snapshot t{};int transportWhy=0;const bool bridged=Transport(t,&transportWhy);Party party;
  if(bridged){if(t.self==api_.self(api_.user)){if(t.nativeLive)party=ReadParty(t.expedition);if(!party.Valid())party=ReadParty(t.master);}}
  else if(!GetModuleHandleW(L"nrsc.dll")){party=ReadParty(old.party.lobby);for(auto& c:candidates_){auto n=ReadParty(c);if(n.Valid()&&!party.Valid())party=n;}}
  LogTransport(bridged,transportWhy,t,party,api_.self(api_.user),now);
  State next;next.party=party;next.apiReady=true;next.capturedAt=now;next.nativeLive=t.nativeLive!=0;
  p2p_.Accept(api_.p2p,party,now);p2p_.Poll(api_.p2p,api_.self(api_.user),now);
  next.bridgeRoom=bridged?(t.master?t.master:t.savedMaster?t.savedMaster:t.expedition):old.bridgeRoom;
  auto block=blockRequest_.exchange(0);if(block){blockedToken_=block;if(receiver_.Current().token==block)receiver_.Block();}
  // A member retires its previous run with Block(previous) once the owner's next token is already
  // here. That names an older run; ending the current packet as well blocked the owner's new
  // proposal, and the member departed on plain 深夜.
  if(block&&block!=old.packet.token)block=0;
  Packet observed;bool parsed=party.Valid()&&Decode(ReadText(api_.data(api_.matchmaking,party.lobby,SettingsKey)),observed);
  if(parsed)AttachLate(ReadText(api_.data(api_.matchmaking,party.lobby,LateKey)),observed);
  // The owner's P2P copy of the same packet: the newer of the two is what this member read.
  if(party.Valid()&&party.self!=party.owner){std::string wire,late;Packet copy;
   if(p2p_.SettingsFor(party,now,wire,late)&&Decode(wire,copy)&&copy.lobby==party.lobby&&copy.owner==party.owner&&
      (!parsed||std::int32_t(copy.sequence-observed.sequence)>0)){
    AttachLate(late,copy);const std::uint64_t key=std::uint64_t(copy.token)<<8|unsigned(copy.stage);
    if(key!=p2pSettingsLogged_&&log_)log_("ABYSS_COOP_P2P_SETTINGS|room=%llu|owner=%llu|token=%u|stage=%u|sequence=%u|room_parsed=%u|room_token=%u|room_sequence=%u",
     party.lobby,party.owner,copy.token,unsigned(copy.stage),copy.sequence,unsigned(parsed),parsed?observed.token:0,parsed?observed.sequence:0);
    if(key!=p2pSettingsLogged_)++p2p_.settingsUsed;p2pSettingsLogged_=key;observed=copy;parsed=true;
   }}
  if(parsed&&observed.lobby==party.lobby&&observed.rosterCount&&!observed.Member(party.self)&&observed.stage!=Stage::Off&&
     observed.token!=excludedToken_&&party.self!=party.owner){
   // Silent before: a player who joined the room after the owner confirmed is not in that run.
   excludedToken_=observed.token;
   if(log_)log_("ABYSS_COOP_NOT_IN_ROSTER|self=%llu|owner=%llu|room=%llu|run=%llu|token=%u|stage=%u|roster=%u|members=%d|joined_after_owner_confirm_or_other_room",
    party.self,party.owner,party.lobby,observed.run,observed.token,unsigned(observed.stage),observed.rosterCount,party.count);
  }
  if(parsed&&(observed.lobby!=party.lobby||(observed.rosterCount&&!observed.Member(party.self))))parsed=false;
  Packet saved;const bool cached=party.Valid()&&runStore.LoadConfig(party.self,t.savedMaster?t.savedMaster:party.lobby,saved);
  const bool newArm=request.token&&request.token!=old.packet.token&&request.stage==Stage::Armed&&!t.nativeLive;
  const bool ownerOff=parsed&&observed.owner==party.owner&&observed.stage==Stage::Off&&old.packet.token&&
   observed.run==old.packet.run&&std::int32_t(observed.sequence-old.packet.sequence)>=0&&!newArm&&
   !(party.self==party.owner&&request.token==old.packet.token);
  const bool startedHere=old.packet.token&&nativeStartedToken_==old.packet.token;
  const bool bound=old.packet.token&&old.packet.expedition&&(old.packet.stage==Stage::Playing||startedHere);
  const bool changedPair=(bound||startedHere)&&bridged&&t.nativeLive&&
   (t.self!=old.party.self||t.savedMaster!=old.packet.master||
    (t.master&&t.master!=old.packet.master)||(old.packet.expedition&&t.expedition!=old.packet.expedition));
  const auto differs=[&](const Packet& prior,const Packet& p){return prior.run&&prior.expedition&&prior.expedition==p.expedition&&
   // One native expedition is bound to one run, even if a new owner changes
   // both token and run. A rotated owner may resume only the same config.
   prior.master==p.master&&(prior.stage==Stage::Off||!SameConfig(prior,p));};
  // The saved tombstone of this very run (this player's own settle at its exit) yields once
  // its game is back in that run's native B: the run is still being played there. Without it
  // a restarted player read the run as a fork forever (rejoin: no 永夜 parameters,
  // no seed lifecycle). The settle and seed claim ledgers still stop double rewards.
  const auto sameRunTombstone=[&](const Packet& prior,const Packet& p){auto same=prior;same.token=p.token;
   return prior.stage==Stage::Off&&p.stage==Stage::Playing&&SameConfig(same,p);};
  const auto conflicts=[&](const Packet& p){
   return differs(old.packet,p)||(cached&&differs(saved,p)&&!(sameRunTombstone(saved,p)&&ResumeProof(p,party,t)));
  };
  const bool fork=parsed&&observed.stage==Stage::Playing&&conflicts(observed);
  // A follower that never had native B for this run reads the owner's heartbeat in its room
  // instead. A seat that had it keeps the torn-bridge hold below (reconnect relies on it).
  // A roster seat in the expedition day that may still adopt the run (LateProof) reads it there too.
  const bool following=party.GetRole()==Role::Client&&old.packet.token!=nativeProofToken_&&
   (FollowProof(old.packet,party,followed_)||!t.nativeLive&&LateProof(old.packet,party,inExpedition_.load()));
  const bool missingNative=bound&&!following&&(!bridged||!t.nativeLive||!party.Valid());
  // The expedition's own end keeps everyone in A; only this player's exit drops A
  // (seen as A gone, or as a new A generation once it is back).
  if(bound&&bridged&&t.self==api_.self(api_.user)&&old.packet.master){
   if(presenceToken_!=old.packet.token){presenceToken_=old.packet.token;present_=false;leftSerial_=0;}
   const bool inMaster=t.master==old.packet.master;
   if(t.nativeLive&&inMaster){
    if(present_&&t.generation!=presenceGeneration_)++leftSerial_;
    present_=true;presenceGeneration_=t.generation;
   }else if(present_&&(!inMaster||t.generation!=presenceGeneration_)){present_=false;++leftSerial_;}
  }
  if(block||ownerOff||changedPair){
   nativeStartedToken_=0;followed_={};nativeProofToken_=0;
   next=old;next.party=party.Valid()?party:old.party;next.fresh=next.retained=next.allAck=next.nativeLive=false;
   next.terminal=true;next.uncertain=next.suspended=false;next.capturedAt=now;
   if(old.packet.token)blockedToken_=old.packet.token;
   auto off=old.packet;off.stage=Stage::Off;off.token=0;if(off.master)runStore.SaveConfig(off,old.party.self);
   // Cancellation must reach peers immediately; a local tombstone alone leaves
   // their last heartbeat fresh. Only the actual current owner may publish Off.
   if(block&&party.Valid()&&party.self==party.owner){
    sequence_=std::max(sequence_,old.packet.sequence);if(++sequence_==0)++sequence_;
    auto revoke=[&](Id room){auto target=ReadParty(room);if(!target.Valid()||target.owner!=party.self)return;
     auto p=off;p.lobby=room;p.owner=party.self;p.sequence=sequence_;auto wire=Encode(p);if(!wire.empty())api_.setData(api_.matchmaking,room,SettingsKey,wire.c_str());
     p2p_.SendSettings(api_.p2p,target,party.self,wire,{});};
    revoke(old.packet.master?old.packet.master:old.party.lobby);if(old.packet.expedition)revoke(old.packet.expedition);
   }
   receiver_.Reset();confirmed_=false;next.packet=off;
   host_={};presenceToken_=leftSerial_=0;present_=false;
  }else if(missingNative){
   // A torn bridge or temporarily missing B manager has no revocation authority.
   next=old;next.capturedAt=now;next.fresh=next.allAck=next.nativeLive=false;next.uncertain=true;next.terminal=false;
   next.retained=(nativeStartedToken_==old.packet.token&&old.packet.token!=0)||
    (confirmed_&&old.packet.token!=blockedToken_&&now>=verifiedAt_&&now-verifiedAt_<=UnknownGraceMs);
   next.suspended=!next.retained;
  }else if(fork){
   next=old;next.capturedAt=now;next.fresh=next.retained=next.allAck=false;next.suspended=true;next.uncertain=false;next.terminal=false;
  }else if(party.Valid()&&party.self==party.owner){
   const Packet* resume=ResumeProof(old.packet,party,t)?&old.packet:parsed&&ResumeProof(observed,party,t)?&observed:cached&&ResumeProof(saved,party,t)?&saved:nullptr;
   if(resume&&!conflicts(*resume)&&resume->token!=blockedToken_&&request.token!=resume->token){request=*resume;request.owner=party.owner;request.lobby=party.lobby;next.successor=true;sequence_=std::max(sequence_,request.sequence);if(log_)log_("ABYSS_COOP_SUCCESSOR|self=%llu|previous_owner=%llu|owner=%llu|master=%llu|expedition=%llu|run=%llu|token=%u|original_config_retained=1",party.self,resume->owner,party.owner,request.master,request.expedition,request.run,request.token);}
   next.packet=request;next.packet.owner=party.owner;next.packet.lobby=party.lobby;
   if(request.master!=party.lobby&&(!t.nativeLive||request.master!=t.savedMaster||party.lobby!=t.expedition)){next.packet={};next.packet.lobby=party.lobby;next.packet.owner=party.owner;}
   if(next.packet.token&&t.nativeLive&&next.packet.master==t.savedMaster&&!next.packet.expedition)next.packet.expedition=t.expedition;
   if(next.packet.stage==Stage::Playing&&(!ResumeProof(next.packet,party,t)||conflicts(next.packet)))next.packet={};
   // Whoever is in the run is in the run. The roster froze at the confirm; a member who entered
   // after it (the native wait can last minutes) joins as late and arms like everyone
   // else. Once Playing only the run's own live expedition lobby counts: whoever the game put in
   // it plays this world, and a PC on other values there shows every enemy bar wrong.
   bool lateAdded=false;
   const bool lateOpen=next.packet.stage==Stage::Armed||next.packet.stage==Stage::Departing?
      party.lobby==next.packet.master||party.lobby==next.packet.expedition:
      next.packet.stage==Stage::Playing&&t.nativeLive&&next.packet.expedition&&party.lobby==next.packet.expedition;
   if(next.packet.token&&next.packet.rosterCount&&host_.token==next.packet.token&&!next.successor&&lateOpen)
    for(int i=0;i<party.count;++i){const auto m=party.members[i];if(!host_.AddLate(m))continue;lateAdded=true;
     if(log_)log_("ABYSS_COOP_ROSTER_LATE_ADDED|steam=%llu|room=%llu|run=%llu|token=%u|stage=%u|roster=%u|late=%u|members=%d",
      m,party.lobby,next.packet.run,next.packet.token,unsigned(next.packet.stage),next.packet.rosterCount,host_.lateCount,party.count);}
   if(host_.token&&host_.token==next.packet.token){next.packet.late=host_.late;next.packet.lateCount=host_.lateCount;}
   const bool newRoomOrRun=party.lobby!=publishedLobby_||next.packet.token!=publishedToken_;
   if(now>=publishAt_||newRoomOrRun||lateAdded||next.packet.stage!=publishedStage_){const bool news=newRoomOrRun||lateAdded||next.packet.stage!=publishedStage_||roomPulses_==1;roomPulses_=newRoomOrRun?1:roomPulses_+1;publishAt_=now+(roomPulses_<3?1000:3000);publishedLobby_=party.lobby;publishedToken_=next.packet.token;publishedStage_=next.packet.stage;if(++sequence_==0)++sequence_;next.packet.sequence=sequence_;
    auto publish=[&](Id room){if(!room)return;auto target=ReadParty(room);if(!target.Valid()||target.owner!=party.self)return;auto p=next.packet;p.lobby=room;const auto wire=Encode(p);
     const bool sent=!wire.empty()&&api_.setData(api_.matchmaking,room,SettingsKey,wire.c_str());
     // Only a run with late members writes this key; a stale list names another token and never attaches.
     if(sent&&p.lateCount)api_.setData(api_.matchmaking,room,LateKey,EncodeLate(p).c_str());
     p2p_.SendSettings(api_.p2p,target,party.self,wire,p.lateCount?EncodeLate(p):std::string{});
     if(log_&&(news||!sent))log_("ABYSS_COOP_PUBLISH|room=%llu|master=%llu|expedition=%llu|run=%llu|token=%u|sequence=%u|stage=%u|set_ok=%u|self_read_run=%llu|self_read_token=%u|self_read_sequence=%u|self_read_stage=%u",room,p.master,p.expedition,p.run,p.token,p.sequence,unsigned(p.stage),unsigned(sent),parsed?observed.run:0,parsed?observed.token:0,parsed?observed.sequence:0,parsed?unsigned(observed.stage):0);
    };publish(party.lobby);if(t.nativeLive){if(next.packet.master!=party.lobby)publish(next.packet.master);if(next.packet.expedition!=party.lobby&&next.packet.expedition!=next.packet.master)publish(next.packet.expedition);}
   }else next.packet.sequence=sequence_;
   next.fresh=next.packet.token&&next.packet.stage!=Stage::Off&&next.packet.token!=blockedToken_;
   if(old.buildMismatch&&old.party.SameRoom(party)&&SameConfig(old.packet,next.packet)){next.buildMismatch=true;next.peerBuild=old.peerBuild;}
   const auto mismatch=[&](const std::string& receipt){const auto prefix=std::string("BUILD:")+std::to_string(next.packet.token)+":"+std::to_string(next.packet.run)+":";
     if(receipt.rfind(prefix,0)==0&&receipt.size()>prefix.size()&&receipt.substr(prefix.size())!=LocalBuildId){next.buildMismatch=true;next.peerBuild=receipt.substr(prefix.size());}
     else if(auto dot=receipt.find('.');dot!=std::string::npos&&dot+1<receipt.size()&&
     receipt.substr(0,dot)==Ack(next.packet).substr(0,dot)&&receipt.substr(dot+1)!=LocalBuildId){next.buildMismatch=true;next.peerBuild=receipt.substr(dot+1);}};
   next.acked=1;for(int i=0;i<party.count;++i)if(party.members[i]!=party.self){const auto member=party.members[i];
    const auto receipt=ReadText(api_.memberData(api_.matchmaking,party.lobby,member,AckKey));
    // The same receipt may arrive over P2P while the room's copy of it is late or lost.
    const auto copy=p2p_.ReceiptFor(member,party.lobby,now);
    const bool viaRoom=AckMatches(receipt,next.packet),viaP2p=!viaRoom&&AckMatches(copy,next.packet);
    if(viaRoom||viaP2p){++next.acked;
     if(viaP2p){const std::uint64_t key=(std::uint64_t(next.packet.token)<<8|unsigned(next.packet.stage))^member;
      if(log_&&p2pAckLogged_[i]!=key)log_("ABYSS_COOP_P2P_ACK|steam=%llu|room=%llu|token=%u|stage=%u|room_receipt=%s",member,party.lobby,next.packet.token,unsigned(next.packet.stage),receipt.empty()?"none":"other");
      if(p2pAckLogged_[i]!=key)++p2p_.acksUsed;p2pAckLogged_[i]=key;}}
    else{mismatch(receipt);if(!next.buildMismatch&&!copy.empty())mismatch(copy);}
   }
   if(next.acked==party.count){next.buildMismatch=false;next.peerBuild.clear();}
   if(next.packet.token&&next.packet.rosterCount&&next.packet.stage!=Stage::Off){
    if(missingToken_!=next.packet.token){missingToken_=next.packet.token;missingLogged_={};}
    for(int i=0;i<party.count;++i){const auto m=party.members[i];
     if(m&&!next.packet.Member(m))++next.rosterMissing; // the departure step asks the owner to confirm again
     if(!m||next.packet.Member(m)||std::find(missingLogged_.begin(),missingLogged_.end(),m)!=missingLogged_.end())continue;
     for(auto& slot:missingLogged_)if(!slot){slot=m;break;}
     if(log_)log_("ABYSS_COOP_ROSTER_MISSING|steam=%llu|room=%llu|run=%llu|token=%u|stage=%u|roster=%u|members=%d|joined_after_confirm_runs_plain_deep_night",
      m,party.lobby,next.packet.run,next.packet.token,unsigned(next.packet.stage),next.packet.rosterCount,party.count);
    }
   }
   bool roster=true;if(next.packet.rosterCount)for(int i=0;i<party.count;++i)if(!next.packet.Member(party.members[i]))roster=false;
   next.allAck=next.fresh&&roster&&next.acked==party.count;receiver_.Reset();
   // Only a proven successor imports the saved identity. A Steam self-read
   // and the room-specific published packet never become local commands.
   if(next.successor)host_=request;
  }else if(party.Valid()&&parsed&&observed.stage!=Stage::Off&&observed.build!=LocalBuildId){
   next.packet=observed;next.buildMismatch=true;next.peerBuild=observed.build;next.suspended=true;
   const std::string build=std::string("BUILD:")+std::to_string(observed.token)+":"+std::to_string(observed.run)+":"+LocalBuildId;
   SetAck(party,build,now);
   receiver_.Reset();
  }else if(party.Valid()){
   const bool proof=parsed&&ResumeProof(observed,party,t)&&!conflicts(observed);
   const bool follow=parsed&&FollowProof(observed,party,followed_)&&!conflicts(observed);
   const bool late=parsed&&!proof&&!follow&&!t.nativeLive&&observed.token!=blockedToken_&&
    LateProof(observed,party,inExpedition_.load())&&!conflicts(observed);
   next.fresh=receiver_.Observe(party,parsed?&observed:nullptr,now,proof||follow||late);next.packet=receiver_.Current();
   // The receiver still wants an advancing heartbeat first; only then is the run adopted.
   if(late&&next.fresh&&SameConfig(next.packet,observed)){
    followed_=next.packet;
    if(log_)log_("ABYSS_COOP_MEMBER_LATE_FOLLOW|self=%llu|owner=%llu|room=%llu|master=%llu|expedition=%llu|run=%llu|token=%u|in_expedition=1|native_live=0|not_armed_in_hub",
     party.self,party.owner,party.lobby,next.packet.master,next.packet.expedition,next.packet.run,next.packet.token);
   }
   if(next.packet.stage==Stage::Playing&&!ResumeProof(next.packet,party,t)&&!FollowProof(next.packet,party,followed_))next.fresh=false;
   // An owner whose own native B blinks publishes an empty packet to A; seats in B never see
   // it. A follower in A treats it as a gap, not as another run (a revocation carries the run).
   const bool idle=parsed&&observed.stage==Stage::Off&&!observed.token&&!observed.run&&FollowProof(old.packet,party,followed_);
   const bool same=(!parsed||(observed.stage==Stage::Playing&&SameConfig(old.packet,observed))||idle);
   // A follower's gap is bounded like a torn bridge: past UnknownGraceMs it suspends, unless
   // its own game is still in the run's expedition (the run then ends by Off, a new run or the
   // hub, like a seat that started natively). Suspending there cost seats 4–6 their orbs.
   next.retained=!next.fresh&&same&&old.packet.token!=blockedToken_&&
    ((nativeStartedToken_==old.packet.token&&old.packet.token!=0)||confirmed_&&ResumeProof(old.packet,party,t)||
     confirmed_&&FollowProof(old.packet,party,followed_)&&(inExpedition_.load()||now>=verifiedAt_&&now-verifiedAt_<=UnknownGraceMs));
   if(next.retained){next.packet=old.packet;next.packet.owner=party.owner;next.packet.lobby=party.lobby;}
   next.resumed=next.fresh&&proof&&(!old.fresh||old.party.owner!=party.owner);if(next.packet.token==blockedToken_)next.fresh=next.retained=false;
   const auto ack=(next.fresh||next.retained)&&AckMatches(wanted,next.packet)?wanted:std::string{};
   SetAck(party,ack,now);
   // Its own receipt for a fresh pre-departure proposal: this member armed that run.
   if(next.fresh&&next.packet.stage!=Stage::Off&&next.packet.stage!=Stage::Playing&&next.packet.Member(party.self)&&AckMatches(wanted,next.packet))followed_=next.packet;
  }else if(((nativeStartedToken_==old.packet.token&&old.packet.token!=0)||confirmed_&&t.nativeLive||
    confirmed_&&old.followed&&inExpedition_.load())&&
   (!bridged||t.self==old.party.self&&t.savedMaster==old.packet.master&&(!t.nativeLive||old.packet.expedition==t.expedition))&&old.packet.token!=blockedToken_){next=old;next.fresh=next.allAck=false;next.retained=true;next.nativeLive=t.nativeLive!=0;next.capturedAt=now;next.apiReady=true;}
  else receiver_.Reset();
  if(!next.fresh&&!next.retained&&!next.buildMismatch&&party.Valid()&&party.self!=party.owner){
   SetAck(party,std::string{},now);
  }
  if((next.fresh||next.retained)&&bridged&&ResumeProof(next.packet,next.party,t)){verifiedAt_=now;nativeProofToken_=next.packet.token;}
  next.followed=(next.fresh||next.retained)&&next.party.GetRole()==Role::Client&&FollowProof(next.packet,next.party,followed_);
  if(next.fresh&&next.followed)verifiedAt_=now;
  if(log_&&next.followed!=old.followed)
   log_("ABYSS_COOP_MEMBER_FOLLOW|edge=%s|self=%llu|owner=%llu|room=%llu|master=%llu|expedition=%llu|run=%llu|token=%u|stage=%u|native_live=%u|resume_proof=%u|fresh=%u|retained=%u",next.followed?"held":"released",next.party.self,next.party.owner,next.party.lobby,next.packet.master,next.packet.expedition,next.packet.run,next.packet.token,unsigned(next.packet.stage),unsigned(next.nativeLive),unsigned(ResumeProof(next.packet,next.party,t)),unsigned(next.fresh),unsigned(next.retained));
  if(log_&&party.GetRole()==Role::Client&&parsed&&(observed.run!=old.packet.run||observed.token!=old.packet.token||observed.stage!=old.packet.stage))
   log_("ABYSS_COOP_OWNER_READ|room=%llu|master=%llu|expedition=%llu|owner=%llu|self=%llu|run=%llu|token=%u|sequence=%u|stage=%u|build=%s|fresh=%u|retained=%u",party.lobby,observed.master,observed.expedition,observed.owner,party.self,observed.run,observed.token,observed.sequence,unsigned(observed.stage),observed.build.c_str(),unsigned(next.fresh),unsigned(next.retained));
  if((next.fresh||next.retained)&&(!old.fresh&&!old.retained||!SameConfig(old.packet,next.packet)||old.packet.stage!=next.packet.stage||old.packet.expedition!=next.packet.expedition||old.packet.owner!=next.packet.owner))runStore.SaveConfig(next.packet,next.party.self);
  if(log_&&(old.party.lobby!=next.party.lobby||old.party.owner!=next.party.owner||old.party.count!=next.party.count||old.fresh!=next.fresh||old.retained!=next.retained||old.packet.token!=next.packet.token||old.acked!=next.acked||old.packet.stage!=next.packet.stage)){
   log_("ABYSS_COOP_STATE|role=%s|lobby=%llu|master=%llu|expedition=%llu|owner=%llu|self=%llu|members=%d|run=%llu|token=%u|sequence=%u|stage=%u|fresh=%u|retained=%u|native_live=%u|acks=%d|all_ack=%u",RoleName(next.party.GetRole()),next.party.lobby,next.packet.master,next.packet.expedition,next.party.owner,next.party.self,next.party.count,next.packet.run,next.packet.token,next.packet.sequence,unsigned(next.packet.stage),unsigned(next.fresh),unsigned(next.retained),unsigned(next.nativeLive),next.acked,unsigned(next.allAck));
   for(unsigned i=0;i<next.packet.rosterCount;++i){const auto member=next.packet.roster[i];
    const bool present=std::find(next.party.members.begin(),next.party.members.begin()+next.party.count,member)!=next.party.members.begin()+next.party.count;
    const bool p2p=present&&member!=next.party.self&&AckMatches(p2p_.ReceiptFor(member,next.party.lobby,now),next.packet);
    const bool ack=member==next.party.self||p2p||present&&AckMatches(ReadText(api_.memberData(api_.matchmaking,next.party.lobby,member,AckKey)),next.packet);
    log_("ABYSS_COOP_ROSTER|steam=%llu|roster_index=%u|run=%llu|token=%u|present=%u|ack=%u|native_slot_in_own_client_log=1|p2p=%u",member,i+1,next.packet.run,next.packet.token,unsigned(present),unsigned(ack),unsigned(p2p));}
   for(unsigned i=0;i<next.packet.lateCount&&i<6;++i){const auto member=next.packet.late[i];
    const bool present=std::find(next.party.members.begin(),next.party.members.begin()+next.party.count,member)!=next.party.members.begin()+next.party.count;
    const bool p2p=present&&member!=next.party.self&&AckMatches(p2p_.ReceiptFor(member,next.party.lobby,now),next.packet);
    const bool ack=member==next.party.self||p2p||present&&AckMatches(ReadText(api_.memberData(api_.matchmaking,next.party.lobby,member,AckKey)),next.packet);
    log_("ABYSS_COOP_ROSTER|steam=%llu|roster_index=%u|run=%llu|token=%u|present=%u|ack=%u|late=1|native_slot_in_own_client_log=1|p2p=%u",member,next.packet.rosterCount+i+1,next.packet.run,next.packet.token,unsigned(present),unsigned(ack),unsigned(p2p));}
  }
  if(log_&&api_.p2p.Ready()&&now>=p2pStatsAt_&&(p2p_.tx||p2p_.rx||p2p_.failed||p2p_.malformed)){p2pStatsAt_=now+60000;
   log_("ABYSS_COOP_P2P_STATS|sent=%llu|received=%llu|send_failed=%llu|malformed=%llu|settings_used=%llu|receipts_used=%llu",p2p_.tx,p2p_.rx,p2p_.failed,p2p_.malformed,p2p_.settingsUsed,p2p_.acksUsed);}
  if(log_&&next.buildMismatch&&(!old.buildMismatch||old.peerBuild!=next.peerBuild))log_("ABYSS_COOP_BUILD_MISMATCH|local=%s|peer=%s|role=%s|lobby=%llu|token=%u",LocalBuildId,next.peerBuild.c_str(),RoleName(next.party.GetRole()),next.party.lobby,next.packet.token);
  next.rejoinSerial=presenceToken_&&next.packet.token==presenceToken_?leftSerial_:0;
  LordStep(party,next.packet,t,now);
  ArenaStep(party,parsed,observed,now);
  // Selection only: WorldGenerationProof against RevenantFix's A/B decides when a world is generated.
  // The same-run tombstone is no conflict here; that proof stands in for ResumeProof's native B.
  {const auto playable=[&](const Packet& p){return p.stage==Stage::Playing&&p.token&&p.token!=blockedToken_&&p.build==LocalBuildId&&
    !differs(old.packet,p)&&!(cached&&differs(saved,p)&&!sameRunTombstone(saved,p));};
   Packet world{};
   if((next.fresh||next.retained)&&next.packet.stage==Stage::Playing&&!next.terminal&&!next.buildMismatch&&next.packet.token!=blockedToken_)world=next.packet;
   else if(parsed&&playable(observed))world=observed;
   else if(cached&&playable(saved))world=saved;
   // The owner's heartbeat in this room: the same Playing config with an advancing sequence
   // (about every 3 s; restart: four advances seen in A before the world was generated).
   if(!parsed||observed.stage!=Stage::Playing){roomSeen_={};roomAdvancedAt_=0;}
   else if(!SameConfig(roomSeen_,observed)){roomSeen_=observed;roomAdvancedAt_=0;}
   else if(std::int32_t(observed.sequence-roomSeen_.sequence)>0){roomSeen_=observed;roomAdvancedAt_=now;}
   const bool liveRoom=world.token&&parsed&&observed.stage==Stage::Playing&&SameConfig(observed,world)&&
    roomAdvancedAt_&&now>=roomAdvancedAt_&&now-roomAdvancedAt_<=FreshMs;
   // A saved world may outlive the owner's Off or a conflicting room packet. Never
   // pair that world with a leftover LordKey, even if native B is still live.
   const bool conflict=next.terminal||next.buildMismatch||fork||(parsed&&
    (observed.stage!=Stage::Playing||observed.owner!=party.owner||observed.token!=world.token||observed.run!=world.run));
   // missingNative keeps old.party (often B) even after the bridge has left
   // and re-entered A. Never promote that stale packet to fresh/retained.
   next.rejoinGap=false;next.rejoinRetry=false;
   if((missingNative||(old.rejoinRetry&&!inExpedition_))&&bound&&old.packet.token==nativeProofToken_&&
      next.packet.token==old.packet.token&&
      !next.terminal&&!next.buildMismatch&&!fork&&old.packet.token!=blockedToken_){
    const bool sameBridge=!bridged||(t.self==old.party.self&&t.savedMaster==old.packet.master&&
     (!t.master||t.master==old.packet.master)&&(!t.expedition||t.expedition==old.packet.expedition));
    const bool sameRoom=!parsed||(observed.stage==Stage::Playing&&observed.owner==party.owner&&
     observed.expedition==old.packet.expedition&&SameConfig(observed,old.packet));
    next.rejoinGap=missingNative&&sameBridge&&sameRoom&&old.packet.Member(old.party.self);
    if(next.rejoinSerial&&sameBridge&&sameRoom){
     next.rejoinRetry=(old.rejoinRetry&&old.rejoinSerial==next.rejoinSerial)||
      (next.rejoinGap&&!next.retained&&liveRoom&&party.lobby==old.packet.master);
     if(next.rejoinRetry&&!old.rejoinRetry&&log_)
      log_("ABYSS_COOP_REJOIN_HOLD|edge=retry|run=%llu|token=%u|exit=%u|sequence=%u|window_ms=%llu|restart_clock=0",
       old.packet.run,old.packet.token,next.rejoinSerial,observed.sequence,RejoinRetryHoldMs);
    }
   }
   std::lock_guard<std::mutex> l(worldMutex_);world_=world;worldLiveRoom_=liveRoom;
   worldLord_=conflict?WorldLord{}:WorldLord{party.lobby,party.owner,party.self,lordOwner_,roomAdvancedAt_};}
  DepthStep(party,now);
  state_=next;
 }
};
inline Runtime runtime;
inline void Callback::Run(void* value){if(!value||!runtime)return;Id lobby{};std::memcpy(&lobby,value,8);if(id==504){std::uint32_t r{};std::memcpy(&r,static_cast<unsigned char*>(value)+16,4);if(r!=1)return;}runtime->SeeLobby(lobby);}
}
