// Steam P2P copy of the 永夜 room handshake.
//  player diagnostics (six-player Seamless room, real Steam): the lobby metadata between one
// member and the owner stalled for about 110 s towards the member, and the member's receipt for the
// next proposal never reached the owner, while Steam P2P between the same two PCs carried chat and
// stickers the whole time. The member had armed both proposals; the owner saw no receipt and showed
// the "teammate not connected" hint twice.
// Lobby metadata stays the record. The owner also sends every settings packet it writes to a room to
// that room's members, and a member sends its receipt (the exact AckKey value) to the owner. A member
// uses whichever packet copy is newer; the owner counts a receipt from either path.
#pragma once
#include "abyss_coop_protocol.h"
#include <Windows.h>
#include <array>
#include <string>
#include <string_view>
namespace abyss_coop {
// Channels already taken by our DLLs: 77/78 RevenantFix, 19794 telemetry, 19815 emote wheel,
// 19816 wardrobe, 19817 damage meter / debug panels.
inline constexpr int P2pChannel=19823;
inline constexpr std::uint64_t P2pAckFreshMs=4000,P2pAckResendMs=1000,P2pAcceptMs=1000;
inline constexpr std::uint32_t P2pMaxBytes=1024;
struct P2pApi {
 void* context{};
 bool(*send)(void*,Id peer,const void* data,std::uint32_t size){};
 int(*receive)(void*,Id& from,void* buffer,std::uint32_t capacity){}; // bytes; 0 none; <0 malformed or failed
 void(*accept)(void*,Id peer){};
 bool Ready()const{return send&&receive;}
};
// "ABP1|S|<room>|<settings wire>|<late text>" and "ABP1|A|<room>|<receipt>".
inline std::string P2pSettingsMessage(Id room,const std::string& wire,const std::string& late){
 return "ABP1|S|"+std::to_string(room)+"|"+wire+"|"+late;
}
inline std::string P2pAckMessage(Id room,const std::string& ack){return "ABP1|A|"+std::to_string(room)+"|"+ack;}
struct P2pMessage {char kind{};Id room{};std::string first,second;};
inline bool P2pParse(std::string_view s,P2pMessage& out){
 if(s.size()<9||s.size()>P2pMaxBytes||s.substr(0,5)!="ABP1|"||(s[5]!='S'&&s[5]!='A')||s[6]!='|')return false;
 const auto bar=s.find('|',7);if(bar==std::string_view::npos||bar==7||bar-7>20)return false;
 Id room=0;for(std::size_t i=7;i<bar;++i){const char c=s[i];if(c<'0'||c>'9'||room>(~Id{0}-Id(c-'0'))/10)return false;room=room*10+Id(c-'0');}
 if(!room)return false;
 P2pMessage m;m.kind=s[5];m.room=room;const auto rest=s.substr(bar+1);
 if(m.kind=='A'){if(rest.size()>256)return false;m.first.assign(rest);}
 else{const auto split=rest.find('|');if(split==std::string_view::npos||!split)return false;m.first.assign(rest.substr(0,split));m.second.assign(rest.substr(split+1));
  if(m.second.find('|')!=std::string::npos)return false;}
 for(const char c:m.first)if(c<32||c>126)return false;
 for(const char c:m.second)if(c<32||c>126)return false;
 out=std::move(m);return true;
}
// Per-Runtime state; every call runs on the room pump under Runtime's mutex.
class P2pMirror {
 struct Settings {Id room{},owner{};std::string wire,late;std::uint64_t at{};};
 struct Receipt {Id member{},room{};std::string ack;std::uint64_t at{};};
 struct Opened {Id peer{};std::uint64_t at{};};
 std::array<Settings,4> settings_{};std::array<Receipt,8> receipts_{};std::array<Opened,8> opened_{};
 std::string ackSent_;Id ackRoom_{},ackOwner_{};std::uint64_t ackAt_{};bool ackEver_{};
 bool Send(const P2pApi& api,Id peer,const std::string& text){
  if(!api.Ready()||!peer||text.size()>P2pMaxBytes)return false;
  const bool ok=api.send(api.context,peer,text.data(),std::uint32_t(text.size()));if(ok)++tx;else ++failed;return ok;
 }
public:
 std::uint64_t tx{},rx{},failed{},malformed{},settingsUsed{},acksUsed{};
 void Reset(){*this=P2pMirror{};}
 // Messages API sessions from a peer we never wrote to wait for an accept; offer it to everyone in the room.
 void Accept(const P2pApi& api,const Party& party,std::uint64_t now){
  if(!api.Ready()||!api.accept||!party.Valid())return;
  for(int i=0;i<party.count;++i){const Id m=party.members[i];if(!m||m==party.self)continue;
   Opened* slot=nullptr;for(auto& o:opened_)if(o.peer==m){slot=&o;break;}
   if(!slot){Opened* oldest=&opened_[0];for(auto& o:opened_){if(!o.peer){oldest=&o;break;}if(o.at<oldest->at)oldest=&o;}slot=oldest;*slot={m,0};}
   if(slot->at&&now>=slot->at&&now-slot->at<P2pAcceptMs)continue;
   slot->at=now?now:1;api.accept(api.context,m);
  }
 }
 void Poll(const P2pApi& api,Id self,std::uint64_t now){
  if(!api.Ready())return;
  for(int budget=0;budget<64;++budget){
   char buffer[P2pMaxBytes]{};Id from=0;const int n=api.receive(api.context,from,buffer,sizeof(buffer));
   if(n==0)break;
   if(n<0||n>int(sizeof(buffer))||!from||from==self){++malformed;continue;}
   P2pMessage m;if(!P2pParse(std::string_view(buffer,std::size_t(n)),m)){++malformed;continue;}
   ++rx;
   if(m.kind=='S'){
    // Kept per sender: a copy from anyone but the room's owner never displaces the owner's own.
    Settings* slot=nullptr;for(auto& s:settings_)if(s.room==m.room&&s.owner==from){slot=&s;break;}
    if(!slot){slot=&settings_[0];for(auto& s:settings_){if(!s.room){slot=&s;break;}if(s.at<slot->at)slot=&s;}}
    *slot={m.room,from,std::move(m.first),std::move(m.second),now};
   }else{
    Receipt* slot=nullptr;for(auto& r:receipts_)if(r.member==from){slot=&r;break;}
    if(!slot){slot=&receipts_[0];for(auto& r:receipts_){if(!r.member){slot=&r;break;}if(r.at<slot->at)slot=&r;}}
    *slot={from,m.room,std::move(m.first),now};
   }
  }
 }
 // Owner: the packet just written to `room`, to everyone else in that room.
 void SendSettings(const P2pApi& api,const Party& room,Id self,const std::string& wire,const std::string& late){
  if(!api.Ready()||!room.Valid()||wire.empty())return;
  const auto text=P2pSettingsMessage(room.lobby,wire,late);
  for(int i=0;i<room.count;++i)if(room.members[i]&&room.members[i]!=self)Send(api,room.members[i],text);
 }
 // Member: the receipt just written as its AckKey value. A change goes out at once; a standing
 // receipt is repeated every second so the owner's copy stays fresh (P2pAckFreshMs).
 void SendAck(const P2pApi& api,const Party& party,const std::string& ack,std::uint64_t now){
  if(!api.Ready()||!party.Valid()||party.self==party.owner)return;
  const bool changed=!ackEver_||ack!=ackSent_||party.lobby!=ackRoom_||party.owner!=ackOwner_;
  if(!changed&&(ack.empty()||(now>=ackAt_&&now-ackAt_<P2pAckResendMs)))return;
  if(Send(api,party.owner,P2pAckMessage(party.lobby,ack))||changed){ackSent_=ack;ackRoom_=party.lobby;ackOwner_=party.owner;ackAt_=now;ackEver_=true;}
 }
 // Member: the owner's latest packet copy for this room, if it is recent.
 bool SettingsFor(const Party& party,std::uint64_t now,std::string& wire,std::string& late)const{
  if(!party.Valid())return false;
  for(const auto& s:settings_)if(s.room==party.lobby&&s.owner==party.owner&&!s.wire.empty()&&now>=s.at&&now-s.at<=FreshMs){wire=s.wire;late=s.late;return true;}
  return false;
 }
 // Owner: this member's latest receipt for this room, if it is recent ("" = none or cleared).
 std::string ReceiptFor(Id member,Id room,std::uint64_t now)const{
  for(const auto& r:receipts_)if(r.member==member&&r.room==room&&now>=r.at&&now-r.at<=P2pAckFreshMs)return r.ack;
  return {};
 }
};
// The game's own steam_api64 (messages API first, the legacy P2P API as well when present); the same
// ABI as the emote wheel's EmoteNetwork.cpp. Calls are guarded; a fault reads as "nothing sent".
struct SteamP2p {
 struct Identity {std::int32_t type=16,size=8;Id steam=0;std::array<std::uint8_t,120> unused{};};
 static_assert(sizeof(Identity)==136);
 struct MessagePrefix {void* data=nullptr;std::int32_t bytes=0;std::uint32_t connection=0;Identity peer{};};
 using Getter=void*(__cdecl*)();
 void* messages{};int(__cdecl* messageSend)(void*,const Identity*,const void*,std::uint32_t,int,int){};
 int(__cdecl* messageReceive)(void*,int,void**,int){};bool(__cdecl* messageAccept)(void*,const Identity*){};void(__cdecl* release)(void*){};
 void* legacy{};bool(__cdecl* legacySend)(void*,Id,const void*,std::uint32_t,int,int){};bool(__cdecl* available)(void*,std::uint32_t*,int){};
 bool(__cdecl* read)(void*,void*,std::uint32_t,std::uint32_t*,Id*,int){};bool(__cdecl* legacyAccept)(void*,Id){};
 bool Modern()const{return messages&&messageSend&&messageReceive&&messageAccept&&release;}
 bool Legacy()const{return legacy&&legacySend&&available&&read&&legacyAccept;}
 bool Bind(HMODULE m)noexcept{
  if(!m)return false;
  __try{
   if(auto get=reinterpret_cast<Getter>(GetProcAddress(m,"SteamAPI_SteamNetworkingMessages_SteamAPI_v002")))messages=get();
   messageSend=reinterpret_cast<decltype(messageSend)>(GetProcAddress(m,"SteamAPI_ISteamNetworkingMessages_SendMessageToUser"));
   messageReceive=reinterpret_cast<decltype(messageReceive)>(GetProcAddress(m,"SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel"));
   messageAccept=reinterpret_cast<decltype(messageAccept)>(GetProcAddress(m,"SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser"));
   release=reinterpret_cast<decltype(release)>(GetProcAddress(m,"SteamAPI_SteamNetworkingMessage_t_Release"));
   if(auto get=reinterpret_cast<Getter>(GetProcAddress(m,"SteamAPI_SteamNetworking_v006")))legacy=get();
   legacySend=reinterpret_cast<decltype(legacySend)>(GetProcAddress(m,"SteamAPI_ISteamNetworking_SendP2PPacket"));
   available=reinterpret_cast<decltype(available)>(GetProcAddress(m,"SteamAPI_ISteamNetworking_IsP2PPacketAvailable"));
   read=reinterpret_cast<decltype(read)>(GetProcAddress(m,"SteamAPI_ISteamNetworking_ReadP2PPacket"));
   legacyAccept=reinterpret_cast<decltype(legacyAccept)>(GetProcAddress(m,"SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser"));
  }__except(EXCEPTION_EXECUTE_HANDLER){messages=legacy=nullptr;}
  return Modern()||Legacy();
 }
 // Both paths when both exist: a duplicate copy is harmless (newest wins), a missing one is not.
 static bool Send(void* c,Id peer,const void* data,std::uint32_t size)noexcept{
  auto& s=*static_cast<SteamP2p*>(c);bool ok=false;
  __try{
   if(s.Modern()){Identity id;id.steam=peer;ok=s.messageSend(s.messages,&id,data,size,8,P2pChannel)==1;} // 8 = reliable
   if(s.Legacy())ok=s.legacySend(s.legacy,peer,data,size,2,P2pChannel)||ok;                               // 2 = reliable
  }__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
  return ok;
 }
 static void Accept(void* c,Id peer)noexcept{
  auto& s=*static_cast<SteamP2p*>(c);
  __try{if(s.Modern()){Identity id;id.steam=peer;(void)s.messageAccept(s.messages,&id);}if(s.Legacy())(void)s.legacyAccept(s.legacy,peer);}
  __except(EXCEPTION_EXECUTE_HANDLER){}
 }
 static int CopyMessage(void* message,Id& from,void* buffer,std::uint32_t capacity)noexcept{
  __try{
   const auto& p=*static_cast<const MessagePrefix*>(message);
   if(!p.data||p.bytes<=0||std::uint32_t(p.bytes)>capacity||p.peer.type!=16||p.peer.size!=8)return -1;
   std::memcpy(buffer,p.data,std::size_t(p.bytes));from=p.peer.steam;return p.bytes;
  }__except(EXCEPTION_EXECUTE_HANDLER){return -1;}
 }
 static int Receive(void* c,Id& from,void* buffer,std::uint32_t capacity)noexcept{
  auto& s=*static_cast<SteamP2p*>(c);
  if(s.Modern()){
   void* message=nullptr;int n=0;
   __try{n=s.messageReceive(s.messages,P2pChannel,&message,1);}__except(EXCEPTION_EXECUTE_HANDLER){n=-1;}
   if(n==1&&message){const int bytes=CopyMessage(message,from,buffer,capacity);__try{s.release(message);}__except(EXCEPTION_EXECUTE_HANDLER){}return bytes;}
   // n<0: a broken messages backend; the legacy path below still runs.
  }
  if(s.Legacy()){
   __try{
    std::uint32_t size=0;if(!s.available(s.legacy,&size,P2pChannel))return 0;
    std::uint32_t got=0;Id sender=0;
    if(size>capacity){(void)s.read(s.legacy,Sink(),SinkBytes,&got,&sender,P2pChannel);return -1;} // drop an oversized datagram
    if(!s.read(s.legacy,buffer,capacity,&got,&sender,P2pChannel)||got!=size)return -1;
    from=sender;return int(got);
   }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
  }
  return 0;
 }
 static constexpr std::uint32_t SinkBytes=65536;
 static char* Sink(){static char sink[SinkBytes];return sink;}
 P2pApi Api(){P2pApi a;a.context=this;a.send=&SteamP2p::Send;a.receive=&SteamP2p::Receive;a.accept=&SteamP2p::Accept;return a;}
};
}
