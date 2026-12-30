// Abyss: bounded lobby-owned settings transport. Actor slots are NOT lobby authority.
#pragma once
#include "abyss_model.h"
#include "abyss_curse.h"
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
namespace abyss_coop {
using Id=std::uint64_t;
inline constexpr char SettingsKey[]="eldennr.abyss.v6",AckKey[]="eldennr.abyss.ack.v6";
// Members who entered the room after the confirm and before the run began (abyss_coop::Packet::late).
inline constexpr char LateKey[]="eldennr.abyss.late.v1";
// Plain 深夜 depth "1".."5", published by the room owner. Separate from the 永夜 packet.
inline constexpr char DepthKey[]="eldennr.deepnight.depth.v1";
// The owner's last confirmed expedition row is the native 深夜 one: "1" / "0" (遗物结算 of members).
inline constexpr char DeepRowKey[]="eldennr.deepnight.row.v1";
// The expedition's nightlord as the owner's game holds it, "N1:<token>:<lord>:<everdark>" (abyss_native_lord.h).
inline constexpr char LordKey[]="eldennr.abyss.lord.v1";
// Member data: the nightlord this member's own arena holds, "A1:<token>:<lord>:<everdark>:<standing>" (abyss_lord_guard.h).
inline constexpr char ArenaKey[]="eldennr.abyss.arena.v1";
#ifdef ABYSS_BUILD_INPUT_SHA256
inline constexpr char LocalBuildId[]=ABYSS_BUILD_INPUT_SHA256;
#else
inline constexpr char LocalBuildId[]="v11r8-runtime-repair-unbound";
#endif
inline constexpr std::uint64_t FreshMs=6000;
enum class Role:int {Unknown=0,Solo=1,Host=2,Client=3};
enum class Stage:std::uint8_t {Off=0,Armed=1,Departing=2,Playing=3};
struct Party {
 Id lobby{},owner{},self{};std::array<Id,6> members{};int count{};
 bool Valid()const noexcept {
  if(!lobby||!owner||!self||count<1||count>6)return false;
  bool mine=false,host=false;
  for(int i=0;i<count;++i){if(!members[i])return false;mine|=members[i]==self;host|=members[i]==owner;for(int j=0;j<i;++j)if(members[j]==members[i])return false;}
  return mine&&host;
 }
 Role GetRole()const noexcept {return !Valid()?Role::Unknown:self!=owner?Role::Client:count>1?Role::Host:Role::Solo;}
 bool SameRoom(const Party& o)const noexcept{return Valid()&&o.Valid()&&lobby==o.lobby&&owner==o.owner&&self==o.self;}
};
inline const char* RoleName(Role r){switch(r){case Role::Host:return "host";case Role::Client:return "client";case Role::Solo:return "solo";default:return "unknown";}}
struct Packet {Id lobby{},owner{};std::uint32_t token{},sequence{};Stage stage{};abyss::Layers layers{};abyss_curse::Spec curse{};
 Id master{},expedition{},origin{},run{};std::array<Id,6> roster{};unsigned rosterCount{};std::string build=LocalBuildId;
 // late: room members who entered after the confirm, before the run began (the native wait can last
 // minutes; a member swapped in there ran plain 深夜). Never part of SameConfig, Encode or
 // Ack: those name the immutable proposal everyone already armed, and a member that sees the same
 // token with another config blocks it. Published beside the packet under LateKey.
 std::array<Id,6> late{};unsigned lateCount{};
 bool InRoster(Id id)const {for(unsigned i=0;i<rosterCount&&i<6;++i)if(roster[i]==id)return true;return false;}
 bool Member(Id id)const {if(InRoster(id))return true;for(unsigned i=0;i<lateCount&&i<6;++i)if(late[i]==id)return true;return false;}
 bool AddLate(Id id){if(!id||Member(id)||lateCount>=6)return false;late[lateCount++]=id;return true;}
};
inline bool SameConfig(const Packet& a,const Packet& b){return a.token==b.token&&a.run==b.run&&a.master==b.master&&a.origin==b.origin&&a.layers==b.layers&&a.curse==b.curse&&a.roster==b.roster&&a.rosterCount==b.rosterCount&&a.build==b.build&&(!a.expedition||!b.expedition||a.expedition==b.expedition);}
inline std::uint64_t Hash(const std::uint8_t* p,std::size_t n){std::uint64_t h=14695981039346656037ull;for(std::size_t i=0;i<n;++i){h^=p[i];h*=1099511628211ull;}return h;}
inline std::uint64_t LayersHash(const abyss::Layers& a){return Hash(reinterpret_cast<const std::uint8_t*>(a.data()),a.size());}
// A 深渊 proposal's receipt covers its curse tiers too; a 永夜 one keeps the plain layer hash.
inline std::uint64_t ConfigHash(const abyss::Layers& a,const abyss_curse::Spec& c){
 if(!c.on)return LayersHash(a);
 std::array<std::uint8_t,abyss::kOptionCount+1+abyss_curse::kPackedBytes+1> b{};std::memcpy(b.data(),a.data(),a.size());
 b[a.size()]=std::uint8_t(c.brave?3+c.bans:1);const auto packed=abyss_curse::Pack(c.tiers);std::memcpy(b.data()+a.size()+1,packed.data(),packed.size());
 b[b.size()-1]=std::uint8_t(c.Push());   // 手动强度: hashed only when there is one, so a run without keeps its old hash
 return Hash(b.data(),b.size()-(c.Push()?0:1));
}
inline void Put(std::uint8_t* out,std::uint64_t v,int n){for(int i=0;i<n;++i)out[i]=std::uint8_t(v>>(i*8));}
inline std::uint64_t Get(const std::uint8_t* in,int n){std::uint64_t v=0;for(int i=0;i<n;++i)v|=std::uint64_t(in[i])<<(i*8);return v;}
inline std::string Hex(const std::uint8_t* p,std::size_t n){static constexpr char d[]="0123456789abcdef";std::string s(n*2,'0');for(std::size_t i=0;i<n;++i){s[2*i]=d[p[i]>>4];s[2*i+1]=d[p[i]&15];}return s;}
inline bool Unhex(std::string_view s,std::uint8_t* p,std::size_t n){if(s.size()!=n*2)return false;auto digit=[](char x)->int{return x>='0'&&x<='9'?x-'0':x>='a'&&x<='f'?x-'a'+10:-1;};for(std::size_t i=0;i<n;++i){int a=digit(s[2*i]),b=digit(s[2*i+1]);if(a<0||b<0)return false;p[i]=std::uint8_t(a*16+b);}return true;}
inline std::string Encode(const Packet& p){
 if(!p.lobby||!p.owner||!p.sequence||unsigned(p.stage)>3||!abyss::ValidLayers(p.layers)||(p.stage!=Stage::Off&&!p.token))return {};
 if(p.rosterCount>6||p.build.empty()||p.build.size()>64)return {};
 if(p.curse.on&&!abyss_curse::Matches(p.layers,p.curse))return {};
 if(p.curse.bans<0||p.curse.bans>(p.curse.brave?shenyuan::kBanMax:0))return {};
 // Version 2 (208 bytes) is a 永夜 proposal; version 7 (232) appends the 深渊 curse at 200..217: 1, the packed tiers in
 // 201..216 (57 options in 15 bytes, room for 64), 217 勇敢举动, zero to 223, and moves the hash to 224. A build mismatch is
 // refused by the build id anyway (version 6 carried 56 options in 14 bytes at 201..214, 5 51 in 13, 4 48 in 12, 3 32 in 8).
 // 218 = 手动强度 (0..30; only with the curses at 深渊 20 and not in 勇敢举动), zero before.
 static_assert(abyss::kOptionCount==19&&abyss_curse::kPackedBytes==15&&abyss_curse::kPackedBytes<=16);std::array<std::uint8_t,232> b{};
 const bool curse=p.curse.on;const std::size_t hashAt=curse?224:200;
 std::memcpy(b.data(),"ABR7",4);b[4]=curse?7:2;b[5]=unsigned(p.stage);b[6]=19;b[7]=std::uint8_t(p.rosterCount);
 Put(b.data()+8,p.lobby,8);Put(b.data()+16,p.owner,8);Put(b.data()+24,p.token,4);Put(b.data()+28,p.sequence,4);
 std::memcpy(b.data()+32,p.layers.data(),19);Put(b.data()+56,p.master,8);Put(b.data()+64,p.expedition,8);Put(b.data()+72,p.origin,8);Put(b.data()+80,p.run,8);
 for(unsigned i=0;i<6;++i)Put(b.data()+88+i*8,p.roster[i],8);
 std::memcpy(b.data()+136,p.build.data(),p.build.size());
 if(curse){b[200]=1;const auto packed=abyss_curse::Pack(p.curse.tiers);std::memcpy(b.data()+201,packed.data(),packed.size());b[217]=std::uint8_t(p.curse.brave?1+p.curse.bans:0);b[218]=std::uint8_t(p.curse.Push());}   // 217: 勇敢举动, 1 + its counted bans; 218 手动强度
 Put(b.data()+hashAt,Hash(b.data(),hashAt),8);return Hex(b.data(),hashAt+8);
}
inline bool Decode(std::string_view text,Packet& p){
 std::array<std::uint8_t,232>b{};const bool curse=text.size()==232*2;const std::size_t hashAt=curse?224:200;
 if(!Unhex(text,b.data(),hashAt+8)||std::memcmp(b.data(),"ABR7",4)||b[4]!=(curse?7:2)||b[5]>3||b[6]!=19||b[7]>6||Get(b.data()+hashAt,8)!=Hash(b.data(),hashAt))return false;
 for(int i=51;i<56;++i)if(b[i])return false;
 abyss_curse::Spec spec{};
 if(curse){
  for(int i=201+abyss_curse::kPackedBytes;i<224;++i)if(i!=217&&i!=218&&b[i])return false;
  if(b[200]!=1||!abyss_curse::Unpack(b.data()+201,spec.tiers)||b[217]>1+shenyuan::kBanMax)return false;spec.brave=b[217]>=1;spec.bans=spec.brave?b[217]-1:0;spec.on=true;
  spec.push=b[218];if(spec.Push()!=spec.push)return false;}   // a push out of range, in 勇敢举动 or below 深渊 20 is never repaired
 Packet n;n.curse=spec;n.stage=Stage(b[5]);n.lobby=Get(b.data()+8,8);n.owner=Get(b.data()+16,8);n.token=std::uint32_t(Get(b.data()+24,4));n.sequence=std::uint32_t(Get(b.data()+28,4));std::memcpy(n.layers.data(),b.data()+32,19);
 n.rosterCount=b[7];n.master=Get(b.data()+56,8);n.expedition=Get(b.data()+64,8);n.origin=Get(b.data()+72,8);n.run=Get(b.data()+80,8);
 for(unsigned i=0;i<6;++i){n.roster[i]=Get(b.data()+88+i*8,8);if(i<n.rosterCount){if(!n.roster[i]||(i&&n.roster[i]<=n.roster[i-1]))return false;}else if(n.roster[i])return false;}
 unsigned buildLength=0;while(buildLength<64&&b[136+buildLength])++buildLength;
 if(!buildLength)return false;for(unsigned i=0;i<buildLength;++i)if(b[136+i]<33||b[136+i]>126)return false;
 for(unsigned i=buildLength;i<64;++i)if(b[136+i])return false;
 n.build.assign(reinterpret_cast<const char*>(b.data()+136),buildLength);
 if(n.rosterCount&&(!n.master||!n.origin||!n.run||!n.Member(n.origin)||(n.lobby!=n.master&&n.lobby!=n.expedition)))return false;
 if(!n.lobby||!n.owner||!n.sequence||!abyss::ValidLayers(n.layers)||(n.stage!=Stage::Off&&!n.token))return false;
 if(n.curse.on&&!abyss_curse::Matches(n.layers,n.curse))return false;p=n;return true;
}
inline std::string Ack(const Packet& p){std::array<std::uint8_t,33> b{};std::memcpy(b.data(),"ACK7",4);Put(b.data()+4,p.token,4);Put(b.data()+8,ConfigHash(p.layers,p.curse),8);Put(b.data()+16,p.run,8);Put(b.data()+24,Hash(reinterpret_cast<const std::uint8_t*>(p.roster.data()),48),8);b[32]=std::uint8_t(p.stage);return Hex(b.data(),b.size())+"."+LocalBuildId;}
inline bool AckMatches(std::string_view s,const Packet& p){return p.token&&p.build==LocalBuildId&&s==Ack(p);}
// "L1:<token>:<run>:<id>,<id>..." for Packet::late; empty when there is none.
inline std::string EncodeLate(const Packet& p){
 if(!p.token||!p.run||!p.lateCount||p.lateCount>6)return {};
 std::string s="L1:"+std::to_string(p.token)+":"+std::to_string(p.run)+":";
 for(unsigned i=0;i<p.lateCount;++i){if(i)s+=",";s+=std::to_string(p.late[i]);}
 return s;
}
// Attaches the late members published for this exact proposal (token and run). Anything else,
// malformed text included, leaves the packet without them.
inline bool AttachLate(std::string_view text,Packet& p){
 p.late={};p.lateCount=0;
 if(text.size()<4||text.size()>256||text.substr(0,3)!="L1:"||!p.token||!p.run)return false;
 std::array<std::uint64_t,8> v{};unsigned n=0;std::uint64_t cur=0;bool digit=false;
 for(std::size_t i=3;i<=text.size();++i){
  const char c=i<text.size()?text[i]:',';
  if(c>='0'&&c<='9'){if(cur>(~std::uint64_t{0}-9)/10)return false;cur=cur*10+unsigned(c-'0');digit=true;continue;}
  const bool sep=(n<2&&c==':')||(n>=2&&c==',');
  if(!sep||!digit||n>=v.size())return false;
  v[n++]=cur;cur=0;digit=false;
 }
 if(n<3||v[0]!=p.token||v[1]!=p.run)return false;
 Packet q=p;
 for(unsigned i=2;i<n;++i)if(!v[i]||q.Member(v[i])||!q.AddLate(v[i]))return false;
 p.late=q.late;p.lateCount=q.lateCount;return true;
}
// Owner's nightlord for one run token; lord 0..9, everdark 0/1. Anything else reads as none.
struct Lord {std::uint32_t token{};std::uint8_t lord{0xFF},everdark{};bool Valid()const noexcept{return token&&lord<=9&&everdark<=1;}};
inline std::string EncodeLord(const Lord& l){
 if(!l.Valid())return {};
 return "N1:"+std::to_string(l.token)+":"+std::to_string(unsigned(l.lord))+":"+std::to_string(unsigned(l.everdark));
}
inline bool DecodeLord(std::string_view text,Lord& out){
 out={};if(text.size()<8||text.size()>32||text.substr(0,3)!="N1:")return false;
 std::uint64_t v[3]{};unsigned n=0;bool digit=false;
 for(std::size_t i=3;i<=text.size();++i){
  const char c=i<text.size()?text[i]:':';
  if(c>='0'&&c<='9'){if(n>=3||v[n]>0xffffffffull)return false;v[n]=v[n]*10+unsigned(c-'0');digit=true;continue;}
  if(c!=':'||!digit||n>=3)return false;
  ++n;digit=false;if(n<3)v[n]=0;
 }
 if(n!=3||!v[0]||v[0]>0xffffffffull||v[1]>9||v[2]>1)return false;
 out.token=std::uint32_t(v[0]);out.lord=std::uint8_t(v[1]);out.everdark=std::uint8_t(v[2]);return true;
}
struct Arena {Lord lord{};bool standing=false;};
inline std::string EncodeArena(const Arena& a){
 const auto lord=EncodeLord(a.lord);return lord.empty()?std::string{}:"A"+lord.substr(1)+(a.standing?":1":":0");
}
inline bool DecodeArena(std::string_view text,Arena& out){
 out={};if(text.size()<10||text[0]!='A'||text[text.size()-2]!=':'||(text.back()!='0'&&text.back()!='1'))return false;
 std::string lord(text.substr(0,text.size()-2));lord[0]='N';
 if(!DecodeLord(lord,out.lord))return false;out.standing=text.back()=='1';return true;
}
inline bool SameLord(const Lord& a,const Lord& b){return a.lord==b.lord&&a.everdark==b.everdark;}
// This member's arena holds another nightlord than the room's (true), judged against the others who can still
// fight: somebody must be in the right arena, and no fewer than in this one (a room value that is itself wrong
// must not stop the majority). `right` and `same` are the counts, `same` with this member.
inline bool WrongArena(const Lord& room,const Arena& mine,const Arena* others,int count,unsigned& right,unsigned& same){
 right=same=0;if(!room.Valid()||!mine.lord.Valid()||mine.lord.token!=room.token||SameLord(mine.lord,room))return false;
 same=mine.standing?1u:0u;
 for(int i=0;i<count;++i){const Arena& o=others[i];if(!o.standing||!o.lord.Valid()||o.lord.token!=room.token)continue;
  if(SameLord(o.lord,room))++right;else if(SameLord(o.lord,mine.lord))++same;}
 return right&&right>=same;
}
// Only metadata returned for the CURRENT lobby owner can reach this receiver.
// A frozen/saved token cannot authorize: require an advancing heartbeat first.
class Receiver {
 Party party_{};Packet packet_{};std::uint64_t advancedAt_{};std::uint32_t blocked_{};bool seen_{},advanced_{};
public:
 bool Observe(const Party& party,const Packet* p,std::uint64_t now,bool resumeProof=false){
  if(party.GetRole()!=Role::Client){Reset();return false;}
  const bool migration=party_.Valid()&&party.Valid()&&party_.lobby==party.lobby&&party_.self==party.self&&party_.owner!=party.owner;
  if(!party_.SameRoom(party)){if(migration&&resumeProof&&packet_.stage==Stage::Playing){advanced_=false;}else Reset();party_=party;}
  if(!p||p->lobby!=party.lobby||p->owner!=party.owner)return Fresh(now);
  if(p->stage==Stage::Off){
   // Steam can return a delayed tombstone after the next proposal is armed.
   // Only a tombstone for the current immutable run may retire that run.
   if(seen_&&p->run==packet_.run&&std::int32_t(p->sequence-packet_.sequence)>=0){Block();packet_.stage=Stage::Off;return false;}
   return Fresh(now);
  }
  if(!p->token||p->token==blocked_)return false;
  if(seen_&&packet_.token!=p->token&&std::int32_t(p->sequence-packet_.sequence)<=0)return Fresh(now);
  if(!seen_||packet_.token!=p->token){
   if(p->stage==Stage::Playing&&!resumeProof)return false;
   packet_=*p;seen_=true;advanced_=false;advancedAt_=now;return false;
  }
  if(!SameConfig(packet_,*p)){Block();return false;}
  const auto delta=std::int32_t(p->sequence-packet_.sequence);
  if(delta>0){packet_=*p;advancedAt_=now;advanced_=true;}
  else if(delta<0){return Fresh(now);} // delayed old datagram never changes the live data
  return Fresh(now);
 }
 bool Fresh(std::uint64_t now)const noexcept{return seen_&&advanced_&&packet_.token!=blocked_&&now>=advancedAt_&&now-advancedAt_<=FreshMs;}
 Packet Current()const{return packet_;}
 void Block(){blocked_=packet_.token;seen_=advanced_=false;}
 void Reset(){party_={};packet_={};advancedAt_=0;blocked_=0;seen_=advanced_=false;}
};
inline constexpr std::uint64_t UnknownGraceMs=15000;
// Unknown evidence suspends a run, never retires its token. terminal requires
// a positively observed owner Off, different native pair, or local cancellation.
// rejoinSerial counts this player's exits from the run's master A while the run was
// live here (quit to the title, lost connection); 0 = never left during this run.
// followed: this member armed the run in the hub and holds it in play on the owner's
// heartbeat (abyss_coop::FollowProof), with or without RevenantFix's native B proof.
// rosterMissing (owner): room members not in the proposal's roster (joined after the confirm).
struct State {Party party{};Packet packet{};bool fresh{},allAck{},apiReady{},retained{},nativeLive{},resumed{},successor{},uncertain{},suspended{},terminal{},buildMismatch{},followed{};std::string peerBuild{};int acked{},rosterMissing{};std::uint64_t capturedAt{},bridgeRoom{};std::uint32_t rejoinSerial{};
 // Local settlement evidence only. Neither flag grants play, ACK or world proof.
 bool rejoinGap{},rejoinRetry{};
 // Local only. The last good Playing observation expired in Read().
 bool agedNativeRun{};
 // Read-only observation: the last good native B poll aged out while loading.
 bool delayedNativeRejoin{};
};
}
