#pragma once
// 罪人联机. The room owner rolls and makes the sinners as before, but in shared slots (SinnerShare.h),
// and tells the room what is on the stage over the Core's own Steam P2P (channel 19824; 19823 = Abyss): every 100 ms
// while a sinner is alive (every 500 ms reliably), else every 500 ms. A teammate makes its copy of each live sinner in
// the same slot once it is within 100 m and deletes it past 200 m or once the game has switched it off (Asleep), shows the
// popup and the banner, and asks the owner to push that sinner's current state (View).
// Asleep: past ~110-140 m from its player the game switches a character off (no AI object: PROXY_TRACK ai=0/x,
// the owner also cannot warp distant sinners). A copy that was off while its sinner
// played the entrance (63020: clear for 1 s, then a fade-in over 1-3 s) stayed clear once it came back: teammates who were
// far off when a sinner appeared could not see it until it re-entered and played 63020 again. Copies are now
// made only where the game keeps them on (NearDistance under the ~110 m seen) and dropped once switched off.
// Overlay block (SinnerInvasion.h FieldTile): a copy made while this player stood on a fort / ruin floor was off at
// any distance; copies take the m60 tile now, and one still off within OffNearDistance is dropped and made again.
// Position, actions and HP come from the game's own character sync (SinnerShare.h registers the group). Its transform is
// the position minus the character's placement point (SinnerNative.h Placement); the teammate's game adds its copy's
// own placement point back. Two factors affect the position of the copy:
// - Each game re-centres its world when its player moves about 30 m from the origin.
//   The same point therefore has different x/z coordinates on each PC.
// - Spawning a copy at the current position (+0.5 m) instead of the placement point adds the
//   distance already walked a second time. On lower ground this can leave a copy in mid-air.
// Warping the copy every 100 ms would fight native sync.
// The owner sends each sinner's placement point and its player's position. A teammate sees the owner's
// character too; the difference is the offset between the two frames (Frame). The copy's placement point is set to the
// sinner's in our frame, and from then on the game moves it. The point is rewritten when the frame estimate moves it by
// over 0.5 m, never right after either game re-centres (the game moves it along itself then). A copy is warped only if
// it stays 3 m off for 2 s, i.e. if the game's sync turns out not to move it (SINNER_COOP_RESCUE; not expected).
// Each copy is detached from its block (SinnerInvasion.h). A copy unreadable for 5 s or 200 m away is
// deleted. Once per second we remove untracked characters in used shared slots (SINNER_COOP_ORPHAN). The
// owner's leash reads the teammates' characters in its own world.
// Room and roles: Abyss export EldenNR_ShenyuanSinnerPartyV1; the 罪人 tiers carry bit 0x200 in a team (0x100 = solo).
namespace relic_sys::blaidd::sync {
 bool Receive(std::uint64_t from,const U8* data,U32 size,ULONGLONG now) noexcept;
}
namespace sinner_invasion::coop {
namespace S=sinner_share;
using Id=std::uint64_t;
inline constexpr int Channel=19824;
inline constexpr U32 Magic=0x31434e53u;   // "SNC1"
inline constexpr U8 Version=4,KindState=1,KindView=2,EntryDead=1,EntryNoPoint=2,EntryDayOne=4;   // DayOne: older builds ignore it
inline constexpr U32 MaxEntries=8;
inline constexpr ULONGLONG StateEveryMs=500,StateLiveMs=100,ReliableEveryMs=500,StateLostMs=10000,PartyEveryMs=1000,AcceptEveryMs=1000,ViewAgainMs=1500,RepublishMs=1500,ProxyTrackMs=3000;
inline constexpr ULONGLONG UnreadableMs=5000,SweepEveryMs=1000,MakeBackoffMs=5000;
inline constexpr ULONGLONG RosterScanMs=1000,RosterReadMs=100,MateFreshMs=1000,FrameStaleMs=3000,OwnerFindMs=1000;
inline constexpr float NearDistance=100.0F,NearRise=60.0F,FarDistance=200.0F,FarRise=80.0F;
inline constexpr ULONGLONG AsleepDropMs=1000;   // switched off this long past NearDistance = dropped
inline constexpr float LeadMs=60.0F,LeadCapMs=250.0F,MaxSpeed=20.0F;
// A copy's placement point is rewritten past this; our own player jumping this far within 250 ms is a re-centre here.
inline constexpr float RehomeGap=0.5F,LocalShiftJump=15.0F;
inline constexpr ULONGLONG LocalShiftGapMs=250;
// Should the game's sync not move a copy after all (not seen on two PCs yet): 3 m off for 2 s = warp it, once a second.
inline constexpr float RescueGap=3.0F;
inline constexpr ULONGLONG RescueAfterMs=2000,RescueEveryMs=1000;
// Frame: a sample this far off the estimate is a re-centre (or noise); FrameJumpConfirm agreeing ones in a row take it.
// The game's sync shows the owner a little late, so samples only refine the estimate while the owner is slow.
inline constexpr float FrameJump=8.0F,FrameJumpAgree=4.0F,FrameStill=1.5F,FrameSlow=4.0F,FrameRiseMin=3.0F;
inline constexpr U32 FrameJumpConfirm=3;
#pragma pack(push,1)
struct Head {U32 magic;U8 version,kind;std::uint16_t bytes;Id lobby;U32 world,alias,group;};
struct Entry {U32 number,hp,ults;std::uint16_t pick;U8 slot,flags;float x,y,z,yaw,vx,vy,vz,hx,hy,hz;};   // h = placement point
struct StateMsg {Head h;U32 invasions,popups,seq;float ox,oy,oz;U8 count,pad[3];Entry e[MaxEntries];};   // o = the owner's player
struct ViewMsg {Head h;U32 number;U8 slot,pad[3];};
#pragma pack(pop)
static_assert(sizeof(Head)==28&&sizeof(Entry)==56&&sizeof(ViewMsg)==36&&offsetof(StateMsg,e)==56);
inline constexpr U32 StateBytes(U32 count) noexcept {return static_cast<U32>(offsetof(StateMsg,e)+count*sizeof(Entry));}
// Pure checks (fixtures): a datagram is a whole message of a known kind for this room.
inline bool ValidState(const void* data,U32 size,Id lobby) noexcept {
 if(size<StateBytes(0)||size>sizeof(StateMsg))return false;
 StateMsg m{};memcpy(&m,data,size);
 return m.h.magic==Magic&&m.h.version==Version&&m.h.kind==KindState&&m.h.bytes==size&&m.h.lobby==lobby&&m.count<=MaxEntries&&size==StateBytes(m.count)&&S::AliasShape(m.h.alias);
}
inline bool ValidView(const void* data,U32 size,Id lobby) noexcept {
 if(size!=sizeof(ViewMsg))return false;
 ViewMsg m{};memcpy(&m,data,size);
 return m.h.magic==Magic&&m.h.version==Version&&m.h.kind==KindView&&m.h.bytes==size&&m.h.lobby==lobby&&m.slot<S::Slots;
}
// Unreliable datagrams can come late or twice (both Steam APIs carry each one): only a newer report counts.
inline bool Newer(U32 seq,U32 last) noexcept {return static_cast<std::int32_t>(seq-last)>0;}
// Where the owner's sinner is now: the reported spot, led by its velocity for the report's age plus the trip over.
inline Position Lead(const Entry& e,ULONGLONG age) noexcept {
 const float t=std::fmin(static_cast<float>(age)+LeadMs,LeadCapMs)/1000.0F;
 return {e.x+e.vx*t,e.y+e.vy*t,e.z+e.vz*t,1.0F};
}
// Teammate: the owner's frame in ours. A sample = where the owner's character is here minus where the owner says it is.
struct Frame {float dx{},dy{},dz{},jx{},jz{};U32 samples{},jumps{},resets{};bool known{};};
// Pure (fixtures). speed = the owner's, from its own reports. True when the estimate was set or moved to a new frame.
inline bool Measure(Frame& f,float sx,float sy,float sz,float speed) noexcept {
 if(!f.known){f.dx=sx;f.dy=sy;f.dz=sz;f.known=true;f.samples=1;f.jumps=0;return true;}
 const float ox=sx-f.dx,oz=sz-f.dz;
 if(ox*ox+oz*oz>FrameJump*FrameJump){
  const float ax=sx-f.jx,az=sz-f.jz;
  if(f.jumps&&ax*ax+az*az<=FrameJumpAgree*FrameJumpAgree)++f.jumps;else{f.jumps=1;f.jx=sx;f.jz=sz;}
  if(f.jumps<FrameJumpConfirm)return false;
  f.dx=sx;f.dy=sy;f.dz=sz;f.jumps=0;++f.resets;++f.samples;return true;
 }
 f.jumps=0;++f.samples;
 const float a=speed<FrameStill?0.3F:speed<FrameSlow?0.1F:0.03F;
 f.dx+=a*ox;f.dz+=a*oz;f.dy+=a*(sy-f.dy);return false;
}
// y only once it is clearly not lag (the re-centre left y alone).
inline Position Into(const Frame& f,const Position& p) noexcept {return {p.x+f.dx,p.y+(std::fabs(f.dy)>FrameRiseMin?f.dy:0.0F),p.z+f.dz,1.0F};}
// A copy's placement point needs rewriting (both points finite, over RehomeGap apart).
inline bool Off(const Position& want,const Position& have) noexcept {
 if(!N::Finite(want)||!N::Finite(have))return false;
 const float dx=want.x-have.x,dy=want.y-have.y,dz=want.z-have.z;return dx*dx+dy*dy+dz*dz>RehomeGap*RehomeGap;
}
// Owner: velocity between two samples of the same sinner; none over a warp, a gap under 40 ms or over 1 s.
inline void Velocity(const Position& was,ULONGLONG wasAt,const Position& at,ULONGLONG now,float out[3]) noexcept {
 out[0]=out[1]=out[2]=0.0F;
 if(!wasAt||now<=wasAt||!N::Finite(was)||!N::Finite(at))return;
 const ULONGLONG dt=now-wasAt;if(dt<40||dt>1000)return;
 const float dx=at.x-was.x,dy=at.y-was.y,dz=at.z-was.z,d=std::sqrt(dx*dx+dy*dy+dz*dz);
 if(d>TrailJump)return;
 const float s=1000.0F/static_cast<float>(dt),speed=d*s,k=speed>MaxSpeed?MaxSpeed/speed:1.0F;
 out[0]=dx*s*k;out[1]=dy*s*k;out[2]=dz*s*k;
}
// ---- the room, from Abyss
struct PartyV1 {U32 size,role;Id lobby,owner,self;Id members[6];U32 count,pad;};   // role: 1 solo, 2 host, 3 client
static_assert(sizeof(PartyV1)==88);
using PartyFn=int(__cdecl*)(void*,U32);
inline PartyFn partyFn{};inline ULONGLONG partyLookup{},partyAt{};inline PartyV1 party{};
inline void ReadParty(ULONGLONG now) noexcept {
 if(now-partyAt<PartyEveryMs&&partyAt)return;partyAt=now;
 if(!partyFn&&now>=partyLookup){partyLookup=now+5000;if(const HMODULE m=GetModuleHandleW(L"EldenNR-Abyss.dll"))partyFn=reinterpret_cast<PartyFn>(GetProcAddress(m,"EldenNR_ShenyuanSinnerPartyV1"));}
 PartyV1 p{};int ok=0;
 if(partyFn){__try{ok=partyFn(&p,sizeof p);}__except(EXCEPTION_EXECUTE_HANDLER){partyFn=nullptr;partyLookup=now+60000;ok=0;}}
 if(!ok||p.size!=sizeof p||p.count<1||p.count>6||!p.lobby||!p.owner||!p.self)p={};
 party=p;
}
inline bool Host() noexcept {return party.role==2&&party.count>1&&party.self==party.owner;}
inline bool Client() noexcept {return party.role==3&&party.self!=party.owner;}
inline bool Member(Id who) noexcept {for(U32 i=0;i<party.count&&i<6;++i)if(party.members[i]==who)return true;return false;}
// ---- the game's steam_api64: messages API first, the legacy P2P API as well (same ABI as Abyss abyss_coop_p2p.h)
struct Steam {
 struct Identity {std::int32_t type=16,size=8;Id steam=0;std::array<U8,120> unused{};};
 struct Prefix {void* data;std::int32_t bytes;U32 connection;Identity peer;};
 void* messages{};int(__cdecl* send)(void*,const Identity*,const void*,U32,int,int){};int(__cdecl* receive)(void*,int,void**,int){};
 bool(__cdecl* accept)(void*,const Identity*){};void(__cdecl* release)(void*){};
 void* legacy{};bool(__cdecl* legacySend)(void*,Id,const void*,U32,int,int){};bool(__cdecl* available)(void*,U32*,int){};
 bool(__cdecl* read)(void*,void*,U32,U32*,Id*,int){};bool(__cdecl* legacyAccept)(void*,Id){};
 ULONGLONG retryAt{};bool logged{};
 bool Modern() const noexcept {return messages&&send&&receive&&accept&&release;}
 bool Legacy() const noexcept {return legacy&&legacySend&&available&&read&&legacyAccept;}
 bool Ready() const noexcept {return Modern()||Legacy();}
 template<class F>static F Get(HMODULE m,const char* n) noexcept {return reinterpret_cast<F>(GetProcAddress(m,n));}
 bool Bind(ULONGLONG now) noexcept {
  if(Ready())return true;if(now<retryAt)return false;retryAt=now+5000;
  const HMODULE m=GetModuleHandleW(L"steam_api64.dll");if(!m)return false;
  __try{
   if(auto g=Get<void*(__cdecl*)()>(m,"SteamAPI_SteamNetworkingMessages_SteamAPI_v002"))messages=g();
   send=Get<decltype(send)>(m,"SteamAPI_ISteamNetworkingMessages_SendMessageToUser");receive=Get<decltype(receive)>(m,"SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel");
   accept=Get<decltype(accept)>(m,"SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser");release=Get<decltype(release)>(m,"SteamAPI_SteamNetworkingMessage_t_Release");
   if(auto g=Get<void*(__cdecl*)()>(m,"SteamAPI_SteamNetworking_v006"))legacy=g();
   legacySend=Get<decltype(legacySend)>(m,"SteamAPI_ISteamNetworking_SendP2PPacket");available=Get<decltype(available)>(m,"SteamAPI_ISteamNetworking_IsP2PPacketAvailable");
   read=Get<decltype(read)>(m,"SteamAPI_ISteamNetworking_ReadP2PPacket");legacyAccept=Get<decltype(legacyAccept)>(m,"SteamAPI_ISteamNetworking_AcceptP2PSessionWithUser");
  }__except(EXCEPTION_EXECUTE_HANDLER){messages=legacy=nullptr;}
  if(Ready()&&!logged){logged=true;Log("SINNER_COOP_P2P|channel=%d|messages=%u|legacy=%u",Channel,unsigned(Modern()),unsigned(Legacy()));}
  return Ready();
 }
 bool Send(Id peer,const void* data,U32 size,bool reliable=true) noexcept {
  bool ok=false;
  __try{
   if(Modern()){Identity id;id.steam=peer;ok=send(messages,&id,data,size,reliable?8:1,Channel)==1;}   // 8 = reliable, 1 = unreliable without Nagle
   if(Legacy())ok=legacySend(legacy,peer,data,size,reliable?2:0,Channel)||ok;                         // 2 = reliable, 0 = unreliable
  }__except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
  return ok;
 }
 void Accept(Id peer) noexcept {
  __try{if(Modern()){Identity id;id.steam=peer;(void)accept(messages,&id);}if(Legacy())(void)legacyAccept(legacy,peer);}__except(EXCEPTION_EXECUTE_HANDLER){}
 }
 // bytes; 0 none; -1 a broken or oversized datagram (dropped)
 int Receive(Id& from,void* buffer,U32 capacity) noexcept {
  if(Modern()){
   void* message=nullptr;int n=0;
   __try{n=receive(messages,Channel,&message,1);}__except(EXCEPTION_EXECUTE_HANDLER){n=-1;}
   if(n==1&&message){
    int bytes=-1;
    __try{const auto& p=*static_cast<const Prefix*>(message);
     if(p.data&&p.bytes>0&&U32(p.bytes)<=capacity&&p.peer.type==16&&p.peer.size==8){memcpy(buffer,p.data,std::size_t(p.bytes));from=p.peer.steam;bytes=p.bytes;}
     release(message);}__except(EXCEPTION_EXECUTE_HANDLER){bytes=-1;}
    return bytes;
   }
  }
  if(Legacy()){
   __try{
    U32 size=0;if(!available(legacy,&size,Channel))return 0;
    U32 got=0;Id sender=0;static U8 sink[4096];
    if(size>capacity){(void)read(legacy,sink,sizeof sink,&got,&sender,Channel);return -1;}
    if(!read(legacy,buffer,capacity,&got,&sender,Channel)||got!=size)return -1;
    from=sender;return int(got);
   }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
  }
  return 0;
 }
};
// ---- state
struct Proxy {
 UP actor{};std::uint64_t handle{};U32 number{},slot{S::NoSlot},ults{},views{};ULONGLONG made{},viewAt{},deadAt{},ultAt{},tracked{},unreadable{};
 ULONGLONG keptAt{};   // last frame this copy was still in a thrown animation after the owner's death
 bool buffed{},stele{},cleaned{true},dead{},held{};
 U32 rehomes{},rescues{};ULONGLONG offSince{},rescueAt{},asleep{},aiOffSince{};
 U32 unframed{},gapCount{};float gapSum{},gapMax{};   // since the last PROXY_TRACK
};
struct Sample {U32 number{};Position at{};ULONGLONG atMs{};float v[3]{};};
// The teammates' characters in this world: rescanned every second, read every 100 ms (both roles).
struct Seen {UP actor{};std::uint64_t handle{};Id steam{};Position at{};U32 hp{};};
struct Roster {UP world{};ULONGLONG scanAt{},readAt{};std::array<Seen,6> mates{};U32 count{},scans{},loggedCount{0xffffffffu};Id logged[6]{};bool abi{},abiChecked{};};
// Teammate: the owner's character here, its last report, the offset.
struct OwnerView {UP actor{};std::uint64_t handle{};ULONGLONG findAt{},sampleAt{},reportAt{};U32 seq{},missing{};Position report{};float speed{};Frame f{};const char* logged{};};
struct Runtime {
 Steam steam{};ULONGLONG acceptAt{},statsAt{},sweepAt{};U32 received{},malformed{},foreign{},sent{},failed{},stale{},orphans{};std::uint64_t orphanLogged[2]{};
 // owner
 U32 nonce{},seq{};UP nonceWorld{};ULONGLONG sentAt{},reliableAt{};bool offLogged{};
 struct Push {U32 slot{S::NoSlot},number{};ULONGLONG at{};};std::array<Push,MaxEntries> pushes{};
 std::array<Sample,MaxInvaders> samples{};
 // teammate
 StateMsg last{};ULONGLONG lastAt{},makeAt{};U32 seenNonce{},seenPopups{};bool popupsKnown{},groupLogged{},aliasLogged{};UP clientWorld{};
 Position localSeen{};ULONGLONG localSeenAt{},localShiftAt{};U32 localShifts{};   // our own re-centres
 std::array<Proxy,MaxEntries> proxies{};std::array<U32,16> bannered{},credited{};U32 banneredNext{},creditNext{};ULONGLONG lastBanner{};Id creditOwner{};U32 creditWorld{};
 OwnerView owner{};
 struct AiOff {U32 number{},count{};};std::array<AiOff,8> aiOff{};U32 aiOffNext{};   // copies made again for being off, per sinner
};
inline Runtime net{};
// May this sinner's copy be dropped and made again for being switched off next to us? At most OffRemakeCap times.
inline bool OffRemake(U32 number) noexcept {
 auto& n=net;for(auto& q:n.aiOff)if(q.count&&q.number==number){if(q.count>=OffRemakeCap)return false;++q.count;return true;}
 n.aiOff[n.aiOffNext++%n.aiOff.size()]={number,1};return true;
}
inline Roster roster{};
inline bool Resolves(UP world,UP actor,std::uint64_t handle) noexcept {__try{return N::Resolve(world,handle)==actor;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
inline bool MatePoint(UP world,UP actor,std::uint64_t handle,Position& point) noexcept {
 if(!actor||!Resolves(world,actor,handle)||Read<std::uint64_t>(actor+8,~handle)!=handle)return false;
 __try {point=N::CurrentPoint(actor);return N::Finite(point);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline void Refresh(UP world,ULONGLONG now) noexcept {
 auto& o=roster;
 if(!o.abiChecked){o.abiChecked=true;o.abi=N::RosterAbi();Log("SINNER_COOP_ROSTER_ABI|ok=%u",unsigned(o.abi));}
 if(!o.abi)return;
 if(o.world!=world){const bool abi=o.abi;o={};o.abi=abi;o.abiChecked=true;o.world=world;}
 if(now-o.scanAt>=RosterScanMs){
  o.scanAt=now;++o.scans;UP found[6]{};const U32 n=N::Teammates(world,found,6);
  std::array<Seen,6> next{};U32 c=0;
  for(U32 i=0;i<n;++i){
   Seen s{};s.actor=found[i];s.handle=Read<std::uint64_t>(found[i]+8);
   for(U32 k=0;k<o.count;++k)if(o.mates[k].actor==s.actor&&o.mates[k].handle==s.handle){s.steam=o.mates[k].steam;s.at=o.mates[k].at;s.hp=o.mates[k].hp;}
   if(!s.steam)s.steam=N::SteamOf(s.actor);
   next[c++]=s;
  }
  o.mates=next;o.count=c;
  bool same=o.loggedCount==c;for(U32 i=0;i<6;++i)same&=o.logged[i]==(i<c?o.mates[i].steam:0);
  if(!same){
   o.loggedCount=c;for(U32 i=0;i<6;++i)o.logged[i]=i<c?o.mates[i].steam:0;
   Log("SINNER_COOP_ROSTER|players=%u|steam=%llu,%llu,%llu,%llu,%llu|owner=%llu|scan=%u",c,static_cast<unsigned long long>(o.logged[0]),static_cast<unsigned long long>(o.logged[1]),
    static_cast<unsigned long long>(o.logged[2]),static_cast<unsigned long long>(o.logged[3]),static_cast<unsigned long long>(o.logged[4]),static_cast<unsigned long long>(party.owner),o.scans);
  }
 }
 if(now-o.readAt>=RosterReadMs){
  o.readAt=now;
  for(U32 i=0;i<o.count;++i){
   auto& s=o.mates[i];if(!s.actor)continue;
   if(!MatePoint(world,s.actor,s.handle,s.at)){s={};continue;}
   s.hp=Hp(s.actor);
  }
 }
}
inline bool HostReady() noexcept {return S::Ready()&&Host()&&net.steam.Ready();}
inline void Broadcast(const void* data,U32 size,bool reliable) noexcept {
 for(U32 i=0;i<party.count&&i<6;++i){const Id m=party.members[i];if(!m||m==party.self)continue;if(net.steam.Send(m,data,size,reliable))++net.sent;else ++net.failed;}
}
inline Head MakeHead(U8 kind,U32 bytes) noexcept {
 Head h{};h.magic=Magic;h.version=Version;h.kind=kind;h.bytes=static_cast<std::uint16_t>(bytes);h.lobby=party.lobby;
 h.world=net.nonce;h.alias=S::rt.alias;h.group=S::rt.group;return h;
}
// A teammate's message is about the owner's world: the head of the owner's last state.
inline Head ReplyHead(U8 kind,U32 bytes) noexcept {
 Head h=MakeHead(kind,bytes);h.world=net.last.h.world;h.alias=net.last.h.alias;h.group=net.last.h.group;return h;
}
// ---- owner
// The shared twin of N::Create for the room owner: the world's alias and adapter on first use, then the next unused slot.
inline bool AttachOwner(UP world) noexcept {
 S::Follow(world);
 if(net.nonceWorld!=world){net.nonceWorld=world;net.nonce=Random()|1u;net.pushes={};net.samples={};}
 if(!S::rt.attached||!S::rt.host){   // attached as a teammate: the room came to us mid-run, keep the room's alias
  const U32 alias=S::rt.attached?S::rt.alias:S::NewAlias(net.nonce);
  if(!alias||!S::Attach(alias,true)){if(!net.offLogged&&!S::rt.attached){net.offLogged=true;Log("SINNER_COOP_HOST_OFF|why=attach|alias=%08x",alias);}return 0;}
 }
 if(S::rt.faulted){if(!net.offLogged){net.offLogged=true;Log("SINNER_COOP_HOST_OFF|why=construct_fault|made=%u",S::rt.made);}return 0;}
 return true;
}
inline UP HostCreate(UP world,const U8* init,U32 number,U32& slot) noexcept {
 slot=S::NoSlot;if(!AttachOwner(world))return 0;
 const U32 s=S::NextSlot();
 if(s==S::NoSlot){if(!net.offLogged){net.offLogged=true;Log("SINNER_COOP_HOST_OFF|why=slots_used_up|made=%u",S::rt.made);}return 0;}
 const UP chr=S::Construct(init,s,number);if(chr)slot=s;return chr;
}
// Owner: the nearest living teammate character in this world (read within the last second), for the leash (Tend).
inline bool NearestMate(const Position& from,ULONGLONG now,float& dist,float& dy) noexcept {
 if(!Host()||!roster.readAt||now-roster.readAt>MateFreshMs)return false;
 bool found=false;
 for(U32 i=0;i<roster.count;++i){
  const auto& m=roster.mates[i];float d{},h{};
  if(!m.actor||!m.hp||!Apart(from,m.at,d,h))continue;
  if(!found||d<dist){dist=d;dy=h;found=true;}
 }
 return found;
}
inline void HostView(const ViewMsg& m,Id from,ULONGLONG now) noexcept {
 if(m.h.world!=net.nonce||m.h.alias!=S::rt.alias)return;
 for(const auto& v:state.slots)if(v.actor&&!v.dead&&v.slot==m.slot&&v.number==m.number){
  const bool ok=S::Publish(m.slot);
  for(auto& p:net.pushes)if(p.slot==S::NoSlot||p.slot==m.slot){p={m.slot,m.number,now+RepublishMs};break;}
  Log("SINNER_COOP_VIEW|n=%u|slot=%u|from=%llu|published=%u",m.number,unsigned(m.slot),static_cast<unsigned long long>(from),unsigned(ok));
  return;
 }
}
inline bool LiveShared() noexcept {for(const auto& v:state.slots)if(v.actor&&!v.dead&&v.slot!=S::NoSlot)return true;return false;}
inline void HostSend(ULONGLONG now) noexcept {
 for(auto& p:net.pushes)if(p.slot!=S::NoSlot&&now>=p.at){
  for(const auto& v:state.slots)if(v.actor&&!v.dead&&v.slot==p.slot&&v.number==p.number)(void)S::Publish(p.slot);
  p={};
 }
 if(!S::rt.attached||now-net.sentAt<(LiveShared()?StateLiveMs:StateEveryMs))return;
 net.sentAt=now;
 const bool reliable=now-net.reliableAt>=ReliableEveryMs;if(reliable)net.reliableAt=now;
 StateMsg m{};m.invasions=state.invasions;m.popups=state.popups;m.seq=++net.seq;
 {const UP me=LocalPlayer();const Position o=me?N::CurrentPoint(me):Position{NAN,NAN,NAN,1.0F};m.ox=o.x;m.oy=o.y;m.oz=o.z;}   // NaN: teammates skip the frame sample
 for(U32 i=0;i<state.slots.size();++i){
  const auto& v=state.slots[i];auto& q=net.samples[i];
  if(!v.actor||v.slot==S::NoSlot){q={};continue;}
  if(m.count>=MaxEntries)continue;
  auto& e=m.e[m.count++];e.number=v.number;e.pick=static_cast<std::uint16_t>(v.pick);e.slot=static_cast<U8>(v.slot);e.flags=static_cast<U8>((v.dead?EntryDead:0)|(v.early?EntryDayOne:0));e.ults=v.ults+v.aiUlts;
  const auto r=v.dead?N::Reading{}:N::ReadActor(state.world,v.actor);
  if(r.valid){
   if(q.number==v.number)Velocity(q.at,q.atMs,r.point,now,q.v);else{q.v[0]=q.v[1]=q.v[2]=0.0F;}
   q.number=v.number;q.at=r.point;q.atMs=now;
  }else{q={};q.number=v.number;if(!v.dead)e.flags|=EntryNoPoint;}
  const Position p=r.valid?r.point:v.asked;e.x=p.x;e.y=p.y;e.z=p.z;e.yaw=r.valid?N::Yaw(v.actor):0.0F;e.hp=r.valid?r.hp:0;
  e.vx=q.v[0];e.vy=q.v[1];e.vz=q.v[2];
  const Position h=r.valid?N::Placement(v.actor):Position{NAN,NAN,NAN,1.0F};
  if(N::Finite(h)){e.hx=h.x;e.hy=h.y;e.hz=h.z;}else if(!v.dead)e.flags|=EntryNoPoint;
 }
 const U32 bytes=StateBytes(m.count);m.h=MakeHead(KindState,bytes);Broadcast(&m,bytes,reliable);
}
// ---- teammate
inline void Unstele(Proxy& p) noexcept {if(p.stele&&steleFn){__try{(void)steleFn(p.handle,0);}__except(EXCEPTION_EXECUTE_HANDLER){}}p.stele=false;}
inline void Drop(Proxy& p,UP world,const char* why) noexcept {
 if(!p.actor){p={};return;}
 Unstele(p);(void)UltIframesOff(p.actor,false);
 const bool deleted=N::Delete(world,p.actor,p.handle);
 Log("SINNER_COOP_PROXY_END|n=%u|slot=%u|why=%s|deleted=%u|rehomes=%u|rescues=%u",p.number,p.slot,why,unsigned(deleted),p.rehomes,p.rescues);
 p={};
}
inline void DropAll(UP world,const char* why) noexcept {for(auto& p:net.proxies)if(p.actor)Drop(p,world,why);}
// The owner's numbering restarts after a restart. Never carry a receipt into the next
// world or match. The UI's banner throttle must not decide whether a death counts.
inline void ResetDeaths(Id owner,U32 world) noexcept {
 net.creditOwner=owner;net.creditWorld=world;net.credited={};net.bannered={};
 net.creditNext=net.banneredNext=0;net.lastBanner=0;
}
inline bool Credit(U32 number) noexcept {
 for(U32 id:net.credited)if(id==number)return false;
 net.credited[net.creditNext++%net.credited.size()]=number;return true;
}
inline bool Bannered(U32 number) noexcept {for(const U32 n:net.bannered)if(n==number)return true;return false;}
inline void SendView(const Proxy& p) noexcept {
 ViewMsg m{};m.h=ReplyHead(KindView,sizeof m);m.number=p.number;m.slot=static_cast<U8>(p.slot);
 if(net.steam.Send(party.owner,&m,sizeof m))++net.sent;else ++net.failed;
}
// The owner's frame in ours, from each new state: its character here (found by Steam id among the teammates) minus the
// spot it reports for its own player. Logged when the state changes (found, lost, first value, re-centre).
inline void FrameNote(const char* what,ULONGLONG now) noexcept {
 auto& o=net.owner;if(o.logged==what)return;o.logged=what;
 Log("SINNER_COOP_FRAME|state=%s|dx=%.1f|dy=%.1f|dz=%.1f|samples=%u|resets=%u|players=%u|owner=%llu|actor=%p|age_ms=%llu",what,static_cast<double>(o.f.dx),static_cast<double>(o.f.dy),
  static_cast<double>(o.f.dz),o.f.samples,o.f.resets,roster.count,static_cast<unsigned long long>(party.owner),reinterpret_cast<void*>(o.actor),o.sampleAt?now-o.sampleAt:0ull);
}
inline void OwnerFrame(UP world,ULONGLONG now) noexcept {
 auto& o=net.owner;const auto& m=net.last;
 if(o.actor&&!Resolves(world,o.actor,o.handle)){o.actor=0;FrameNote("owner_character_gone",now);}
 if(!o.actor&&now>=o.findAt){
  o.findAt=now+OwnerFindMs;
  for(U32 i=0;i<roster.count;++i)if(roster.mates[i].actor&&roster.mates[i].steam==party.owner){o.actor=roster.mates[i].actor;o.handle=roster.mates[i].handle;break;}
  // two in the room and one other character: that is the owner, whatever its session record says
  if(!o.actor&&party.count==2&&roster.count==1&&roster.mates[0].actor){o.actor=roster.mates[0].actor;o.handle=roster.mates[0].handle;FrameNote("owner_by_elimination",now);}
  if(o.actor&&!Resolves(world,o.actor,o.handle)){o.actor=0;o.findAt=now+RosterReadMs;}
  if(!o.actor){++o.missing;FrameNote(roster.abi?"owner_character_not_found":"roster_natives_differ",now);}
 }
 if(!o.actor||m.seq==o.seq)return;
 Position seen{};
 if(!MatePoint(world,o.actor,o.handle,seen)){o.actor=0;o.findAt=now+RosterReadMs;return;}
 o.seq=m.seq;
 const Position report{m.ox,m.oy,m.oz,1.0F};if(!N::Finite(report))return;
 if(o.reportAt&&now>o.reportAt){
  const float dx=report.x-o.report.x,dy=report.y-o.report.y,dz=report.z-o.report.z,t=static_cast<float>(now-o.reportAt)/1000.0F;
  if(t>0.02F&&t<1.0F)o.speed=std::sqrt(dx*dx+dy*dy+dz*dz)/t;
 }
 o.report=report;o.reportAt=now;
 const bool moved=Measure(o.f,seen.x-report.x,seen.y-report.y,seen.z-report.z,o.speed);o.sampleAt=now;
 if(moved&&(o.f.resets<=40||o.f.resets%20==0)){o.logged=nullptr;FrameNote(o.f.resets?"re_centred":"first",now);}
}
inline bool FrameReady(ULONGLONG now) noexcept {const auto& o=net.owner;return o.actor&&o.f.known&&!o.f.jumps&&o.sampleAt&&now-o.sampleAt<=FrameStaleMs;}
// Our own re-centres: the game moves every placement point along at once, the frame estimate only from its next sample.
inline void LocalShift(const Position& here,ULONGLONG now) noexcept {
 auto& n=net;if(!N::Finite(here))return;
 if(n.localSeenAt&&now-n.localSeenAt<=LocalShiftGapMs){
  const float jx=here.x-n.localSeen.x,jz=here.z-n.localSeen.z;
  if(jx*jx+jz*jz>LocalShiftJump*LocalShiftJump){n.localShiftAt=now;++n.localShifts;}
 }
 n.localSeen=here;n.localSeenAt=now;
}
// The frame can be used for placement points: known, no re-centre pending on either side.
inline bool Settled(ULONGLONG now) noexcept {return FrameReady(now)&&(!net.localShiftAt||net.owner.sampleAt>net.localShiftAt);}
inline bool AttachCopy(UP world,U32 alias) noexcept {
 S::Follow(world);
 if(!S::rt.attached||S::rt.alias!=alias||S::rt.host){   // a new room owner: re-key once our group is empty
  int local=-2;
  __try{local=S::originalGroupRoute?S::originalGroupRoute(world,&alias):-2;}__except(EXCEPTION_EXECUTE_HANDLER){local=-2;}
  if(local!=-1){if(!net.aliasLogged){net.aliasLogged=true;Log("SINNER_COOP_ALIAS_TAKEN|alias=%08x|route=%d",alias,local);}return false;}
  if(!S::Attach(alias,false))return false;
 }
 return true;
}
inline void MakeProxy(const Entry& e,UP world,UP player,U32 map,const Position& here,ULONGLONG now) noexcept {
 if(!StageArea(map)||!Hp(player)||e.pick>=PickCount()||(e.flags&EntryNoPoint)||now<net.makeAt||!Settled(now))return;
 const Position at=Into(net.owner.f,Position{e.x,e.y+SpawnLift,e.z,1.0F});float dist{},dy{};
 if(!Apart(at,here,dist,dy)||dist>NearDistance||std::fabs(dy)>NearRise)return;
 Proxy* slot=nullptr;for(auto& p:net.proxies)if(!p.actor){slot=&p;break;}if(!slot)return;
 if(!AttachCopy(world,net.last.h.alias))return;
 if(S::Used(e.slot)&&Read<UP>(S::rt.table+e.slot*16))return;   // still on its way out from a drop: next tick
 const Who w=Lookup(e.pick);
 alignas(16) U8 init[N::InitBytes];N::Fill(init,w.npc,w.think+ChaseThinkOffset,w.profile,MakeMap(map,state.fieldTile),at,e.yaw);
 const UP chr=S::Construct(init,e.slot,e.number);
 if(!chr)return;
 UP held{};
 if(!N::Detach(chr,held)){
  const bool deleted=N::Delete(world,chr,Read<std::uint64_t>(chr+8));net.makeAt=now+MakeBackoffMs;
  Log("SINNER_COOP_PROXY_REJECT|n=%u|slot=%u|why=detach|chr=%p|deleted=%u",e.number,unsigned(e.slot),reinterpret_cast<void*>(chr),unsigned(deleted));return;
 }
 // the sinner's placement point, in our frame: the game's sync then puts the copy where the sinner is
 const Position home=Into(net.owner.f,Position{e.hx,e.hy,e.hz,1.0F}),made=N::Placement(chr);const bool placed=N::Place(chr,home);
 const bool red=Buff(chr,RedPhantomRow);
 *slot={};slot->actor=chr;slot->handle=Read<std::uint64_t>(chr+8);slot->number=e.number;slot->slot=e.slot;slot->made=now;slot->tracked=now;slot->ults=e.ults;slot->held=held!=0;
 SendView(*slot);slot->viewAt=now+ViewAgainMs;slot->views=1;
 Log("SINNER_COOP_PROXY|n=%u|slot=%u|pick=%u|chr=%p|dist=%.1f|host_hp=%u|block=%08x|detached=%u|placed=%u|red=%u|home=%.1f,%.1f,%.1f|was=%.1f,%.1f,%.1f",e.number,unsigned(e.slot),unsigned(e.pick),
  reinterpret_cast<void*>(chr),static_cast<double>(dist),e.hp,N::Block(chr),unsigned(slot->held),unsigned(placed),unsigned(red),static_cast<double>(home.x),static_cast<double>(home.y),static_cast<double>(home.z),
  static_cast<double>(made.x),static_cast<double>(made.y),static_cast<double>(made.z));
}
// The game moves the copy; we only keep its placement point on the sinner's (in our frame) and measure how close it is.
inline void Rehome(Proxy& p,const Entry& e,const N::Reading& r,ULONGLONG now) noexcept {
 if(!r.hp||(e.flags&(EntryDead|EntryNoPoint))){p.offSince=0;return;}
 if(!Settled(now)){++p.unframed;p.offSince=0;return;}
 const auto& f=net.owner.f;const Position target=Into(f,Lead(e,now-net.lastAt));float gap{},gdy{};
 if(!Apart(r.point,target,gap,gdy)){p.offSince=0;return;}
 ++p.gapCount;p.gapSum+=gap;if(gap>p.gapMax)p.gapMax=gap;
 const Position want=Into(f,Position{e.hx,e.hy,e.hz,1.0F});
 if(Off(want,N::Placement(p.actor))&&N::Place(p.actor,want))++p.rehomes;
 if(gap<=RescueGap){p.offSince=0;return;}
 if(!p.offSince)p.offSince=now;
 if(now-p.offSince<RescueAfterMs||now-p.rescueAt<RescueEveryMs)return;
 p.rescueAt=now;const bool moved=N::WarpTo(r.identity,target,Position{0.0F,e.yaw,0.0F,0.0F});++p.rescues;
 if(p.rescues<=3||p.rescues%50==0)Log("SINNER_COOP_RESCUE|n=%u|count=%u|gap=%.1f|gap_dy=%.1f|warped=%u|rehomes=%u",p.number,p.rescues,static_cast<double>(gap),static_cast<double>(gdy),unsigned(moved),p.rehomes);
}
inline void TendProxy(Proxy& p,const Entry& e,UP world,const Position& here,ULONGLONG now) noexcept {
 if(!Resolves(world,p.actor,p.handle)){Log("SINNER_COOP_PROXY_END|n=%u|slot=%u|why=gone",p.number,p.slot);Unstele(p);(void)UltIframesOff(p.actor,false);p={};return;}
 const auto r=N::ReadActor(world,p.actor);
 if(!r.valid||r.identity.handle!=p.handle){if(!p.unreadable)p.unreadable=now;if(now-p.unreadable>=UnreadableMs)Drop(p,world,"unreadable");return;}
 p.unreadable=0;
 if(e.flags&EntryDead){if(!p.deadAt)p.deadAt=now;
  // a copy still in the throw of a critical keeps its corpse (the game's death, runes and orb come at the throw's end).
  if(now-p.deadAt<ThrownHoldMaxMs&&ThrownAnim(AnimNewest(p.actor))){if(!p.keptAt)Log("SINNER_COOP_THROWN_HOLD|n=%u|anim=%d",p.number,AnimNewest(p.actor));p.keptAt=now;}
  if(now-(p.keptAt>p.deadAt?p.keptAt:p.deadAt)>=CorpseMs)Drop(p,world,"vanquished");return;}
 float dist{},dy{};const bool k=Apart(r.point,here,dist,dy);
 if(k&&(dist>FarDistance||std::fabs(dy)>FarRise)){Drop(p,world,"far");return;}
 // switched off by the game (Asleep, top): made again in range, so it never misses an entrance fade-in
 if(!r.aiKnown&&k&&dist>NearDistance){if(!p.asleep)p.asleep=now;if(now-p.asleep>=AsleepDropMs){Drop(p,world,"asleep");return;}}else p.asleep=0;
 // switched off next to us (an overlay block, now MakeMap; this is for a case not seen yet): made again
 if(!r.aiKnown&&k&&dist<=OffNearDistance&&now-p.made>=OffNearMs){if(!p.aiOffSince)p.aiOffSince=now;if(now-p.aiOffSince>=OffNearMs&&OffRemake(p.number)){Drop(p,world,"switched_off");return;}}
 else p.aiOffSince=0;
 if(!p.buffed&&now-p.made>=HealDelayMs){
  p.buffed=true;const U32 c=state.curse,training=c>>2&3,hardened=c>>4&3,berserk=c>>6&3,armored=c>>10&3,vaccine=c>>14&3;
  const bool t=training&&Buff(p.actor,TrainingRow+training),h=hardened&&Buff(p.actor,HardenedRow+hardened);
  const bool b=berserk&&Buff(p.actor,BerserkRow+berserk),a=armored&&Buff(p.actor,ArmoredRow+armored),x=vaccine&&Buff(p.actor,VaccineRow+vaccine);
  U32 native=0;const bool q=Correct(p.actor,native);   // not on top of the game's own 7780 row
  const bool red=ChrHas(p.actor,RedPhantomRow)||Buff(p.actor,RedPhantomRow);
  const bool early=(e.flags&EntryDayOne)!=0,d=early&&Buff(p.actor,DayOneRow);
  Log("SINNER_COOP_PROXY_BUFF|n=%u|correction=%u|training=%u/%u|hardened=%u/%u|berserk=%u/%u|armored=%u/%u|vaccine=%u/%u|day_one=%u/%u|red=%u|hp=%u/%u|native=%u",p.number,unsigned(q),training,unsigned(t),hardened,unsigned(h),berserk,unsigned(b),armored,unsigned(a),
   vaccine,unsigned(x),unsigned(early),unsigned(d),unsigned(red),r.hp,r.maximumHp,native);
#if ELDENNR_COOP_TEST_BUILD
  {const bool w=Buff(p.actor,TestWeakRow);Log("SINNER_TEST_WEAK|n=%u|row=%u|ok=%u|proxy=1",p.number,TestWeakRow,unsigned(w));}
#endif
 }
 if(!p.stele){const auto fn=SteleFilter();if(fn){int result=-9;__try{result=fn(p.handle,1);}__except(EXCEPTION_EXECUTE_HANDLER){result=-8;}p.stele=result>=0;}}
 (void)UltIframesOff(p.actor,true);
 if(e.ults>p.ults){p.ults=e.ults;const bool h=Buff(p.actor,HarmlessUlt);p.ultAt=now;p.cleaned=false;Log("SINNER_COOP_PROXY_ULT|n=%u|count=%u|harmless=%u",p.number,e.ults,unsigned(h));}
 if(p.ultAt){
  if(now-p.ultAt<UltGoldMs)for(const U32 id:UltGold)if(ChrHas(p.actor,id))(void)Unbuff(p.actor,id);
  if(!p.cleaned&&now-p.ultAt>=UltCleanMs){p.cleaned=true;for(const U32 id:UltLeftovers)if(ChrHas(p.actor,id))(void)Unbuff(p.actor,id);}
 }
 if(p.views<2&&p.viewAt&&now>=p.viewAt){SendView(p);++p.views;p.viewAt=0;}
 Rehome(p,e,r,now);
 if(now-p.tracked>=ProxyTrackMs){
  p.tracked=now;float gap{},gdy{},raw{},rawDy{},off{},offDy{};const Position reported{e.x,e.y,e.z,1.0F};const auto& f=net.owner.f;
  const bool g=Apart(r.point,Into(f,reported),gap,gdy);(void)Apart(r.point,reported,raw,rawDy);
  (void)Apart(N::Placement(p.actor),Into(f,Position{e.hx,e.hy,e.hz,1.0F}),off,offDy);
  Log("SINNER_COOP_PROXY_TRACK|n=%u|slot=%u|hp=%u/%u|host_hp=%u|gap=%.1f|gap_dy=%.1f|gap_avg=%.2f|gap_max=%.1f|raw_gap=%.1f|home_off=%.1f|frame=%.1f,%.1f,%.1f|frame_ok=%u|rehomes=%u|rescues=%u|unframed=%u|age_ms=%llu|speed=%.1f|dist=%.1f|known=%u/%u|ai=%u/%u|action=%u|held=%p",
   p.number,p.slot,r.hp,r.maximumHp,e.hp,static_cast<double>(gap),static_cast<double>(gdy),static_cast<double>(p.gapCount?p.gapSum/static_cast<float>(p.gapCount):0.0F),static_cast<double>(p.gapMax),
   static_cast<double>(raw),static_cast<double>(off),static_cast<double>(f.dx),static_cast<double>(f.dy),static_cast<double>(f.dz),unsigned(Settled(now)),
   p.rehomes,p.rescues,p.unframed,now-net.lastAt,static_cast<double>(std::sqrt(e.vx*e.vx+e.vz*e.vz)),static_cast<double>(dist),unsigned(g),unsigned(k),unsigned(r.aiKnown),unsigned(r.aiEnabled),
   r.currentAction,reinterpret_cast<void*>(N::BlockObject(p.actor)));
  p.gapCount=0;p.gapSum=0.0F;p.gapMax=0.0F;p.unframed=0;
 }
}
// Once a second: a sinner (shared alias) in a used shared slot that neither the stage (owner) nor a copy (teammate) tracks is
// deleted. This PC's own characters are never touched (it deleted the clone of an 隐士 from a slot a 风暴鹰 had used).
inline void Sweep(UP world,ULONGLONG now) noexcept {
 if(!S::rt.attached||S::rt.world!=world||now-net.sweepAt<SweepEveryMs)return;
 net.sweepAt=now;
 const auto v=S::Inspect(world);if(!v.valid||v.table!=S::rt.table)return;
 const bool host=Host();
 for(U32 i=0;i<S::Slots;++i){
  if(!S::Used(i))continue;
  const UP chr=Read<UP>(v.table+i*16);if(!chr||(Read<U8>(chr+0x1f3)&0x20)||!S::AliasShape(Read<U32>(chr+0x78)))continue;
  bool tracked=false;
  if(host){for(const auto& q:state.slots)if(q.actor==chr)tracked=true;}
  else for(const auto& q:net.proxies)if(q.actor==chr)tracked=true;
  if(tracked||Read<UP>(chr)==imageBase+N::EnemyVtable)continue;   // Blaidd owns its EnemyIns, including the fade hold
  const bool deleted=N::Delete(world,chr,Read<std::uint64_t>(chr+8));++net.orphans;
  const std::uint64_t bit=std::uint64_t{1}<<(i&63);auto& logged=net.orphanLogged[i>>6];
  if(!(logged&bit)){logged|=bit;Log("SINNER_COOP_ORPHAN|slot=%u|chr=%p|deleted=%u|role=%s",i,reinterpret_cast<void*>(chr),unsigned(deleted),host?"host":"client");}
 }
}
inline void ClientStep(UP world,UP player,U32 map,const Position& here,ULONGLONG now) noexcept {
 auto& n=net;
 if(n.clientWorld!=world){n.clientWorld=world;n.proxies={};n.popupsKnown=false;n.orphanLogged[0]=n.orphanLogged[1]=0;n.owner={};n.localSeenAt=n.localShiftAt=0;S::Follow(world);}   // the old world took its characters along
 LocalShift(here,now);
 if(!n.lastAt)return;
 if(now-n.lastAt>StateLostMs){DropAll(world,"owner_silent");return;}
 const auto& m=n.last;
 if(m.h.world!=n.seenNonce){DropAll(world,"owner_world_changed");n.seenNonce=m.h.world;n.popupsKnown=false;n.owner={};}
 const auto view=S::Inspect(world);
 if(!view.valid||view.group!=m.h.group){if(!n.groupLogged){n.groupLogged=true;Log("SINNER_COOP_GROUP_MISMATCH|host=%u|local=%u|valid=%u",m.h.group,view.group,unsigned(view.valid));}return;}
 if(n.creditOwner!=party.owner||n.creditWorld!=m.h.world)ResetDeaths(party.owner,m.h.world);
 OwnerFrame(world,now);
 if(!n.popupsKnown){n.popupsKnown=true;n.seenPopups=m.popups;}
 else if(m.popups!=n.seenPopups){n.seenPopups=m.popups;const bool marked=Mark(player,PopupMarker);Watch(PopupMarker,now);Log("SINNER_COOP_POPUP|invasion=%u|applied=%u",m.invasions,unsigned(marked));}
 // copies whose sinner the owner no longer lists (or lists in another slot)
 for(auto& p:n.proxies){
  if(!p.actor)continue;bool listed=false;
  for(U32 i=0;i<m.count;++i)if(m.e[i].number==p.number&&m.e[i].slot==p.slot)listed=true;
  if(!listed)Drop(p,world,"owner_dropped");
 }
 for(U32 i=0;i<m.count;++i){
  const auto& e=m.e[i];
  if((e.flags&EntryDead)&&Credit(e.number)){
   relicKills.fetch_add(1);Log("SINNER_COOP_CREDIT|world=%u|n=%u",m.h.world,e.number);
  }
  if((e.flags&EntryDead)&&!Bannered(e.number)&&now-n.lastBanner>=BannerGapMs){
   n.bannered[n.banneredNext++%n.bannered.size()]=e.number;n.lastBanner=now;
   const bool marked=Mark(player,VanquishedMarker);Watch(VanquishedMarker,now);Log("SINNER_COOP_BANNER|n=%u|applied=%u",e.number,unsigned(marked));
  }
  Proxy* p=nullptr;for(auto& q:n.proxies)if(q.actor&&q.number==e.number)p=&q;
  if(p)TendProxy(*p,e,world,here,now);
  else if(!(e.flags&EntryDead))MakeProxy(e,world,player,map,here,now);
 }
}
inline void Poll(ULONGLONG now,bool sinners) noexcept {
 for(int budget=0;budget<32;++budget){
  alignas(8) U8 buffer[sizeof(StateMsg)+64];Id from=0;
  const int got=net.steam.Receive(from,buffer,sizeof buffer);
  if(got==0)break;
  if(got<0||!from||from==party.self){++net.malformed;continue;}
  if(!Member(from)){++net.foreign;continue;}
  const U32 size=static_cast<U32>(got);
  // One reader for 19824. BLD1 is independent of the Abyss feud tier and never enters the sinner stage.
  if(::relic_sys::blaidd::sync::Receive(from,buffer,size,now)){++net.received;continue;}
  if(!sinners)continue;
  if(Client()&&from==party.owner&&ValidState(buffer,size,party.lobby)){
   StateMsg m{};memcpy(&m,buffer,size);++net.received;
   if(net.lastAt&&m.h.world==net.last.h.world&&!Newer(m.seq,net.last.seq)){++net.stale;continue;}
   net.last=m;net.lastAt=now;continue;
  }
  if(Host()&&ValidView(buffer,size,party.lobby)){ViewMsg v{};memcpy(&v,buffer,size);++net.received;HostView(v,from,now);continue;}
  ++net.malformed;
 }
}
// Every Step on a world with the local player. curse = the Abyss export; feud = its 仇家上门 tier in a team.
inline void Tick(UP world,UP player,U32 map,const Position& here,ULONGLONG now,U32 curse) noexcept {
 ReadParty(now);
 const bool team=(curse&0x200u)&&(curse&3u);
 if(!S::Ready()||(!Host()&&!Client())){if(net.clientWorld==world)DropAll(world,"off");return;}
 if(!net.steam.Bind(now))return;
 if(now-net.acceptAt>=AcceptEveryMs){net.acceptAt=now;for(U32 i=0;i<party.count&&i<6;++i)if(party.members[i]&&party.members[i]!=party.self)net.steam.Accept(party.members[i]);}
 Poll(now,team);
 if(!team){if(net.clientWorld==world)DropAll(world,"off");return;}
 Refresh(world,now);
 if(Host()){
  // the room came to us mid-run: the old owner's copies go now, so our group empties and can be re-keyed
  if(net.clientWorld){if(net.clientWorld==world)DropAll(world,"became_owner");net.clientWorld=0;}
  HostSend(now);
 }else ClientStep(world,player,map,here,now);
 Sweep(world,now);
 if(now-net.statsAt>=60000){net.statsAt=now;
  U32 proxies=0,rehomes=0,rescues=0;for(const auto& p:net.proxies)if(p.actor){++proxies;rehomes+=p.rehomes;rescues+=p.rescues;}
  U32 mates=0;for(U32 i=0;i<roster.count;++i)if(roster.mates[i].actor&&roster.mates[i].hp)++mates;
  const auto& f=net.owner.f;
  Log("SINNER_COOP_STATS|role=%s|members=%u|sent=%u|failed=%u|received=%u|stale=%u|malformed=%u|foreign=%u|proxies=%u|rehomes=%u|rescues=%u|mates=%u|roster_abi=%u|frame=%.1f,%.1f,%.1f|frame_ok=%u|frame_resets=%u|local_shifts=%u|orphans=%u|made=%u|attached=%u|hooks_intact=%u",
   Host()?"host":"client",party.count,net.sent,net.failed,net.received,net.stale,net.malformed,net.foreign,proxies,rehomes,rescues,mates,unsigned(roster.abi),
   static_cast<double>(f.dx),static_cast<double>(f.dy),static_cast<double>(f.dz),unsigned(Settled(now)),f.resets,net.localShifts,net.orphans,S::rt.made,unsigned(S::rt.attached),unsigned(S::StillHooked()));}
}
}
