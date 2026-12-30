#include "pair_relink.hpp"
#include "transport_diag.hpp"
#include "reconnect_maintenance.hpp"
#include <atomic>
#include <initializer_list>

namespace revenantfix::internal {
bool ReadBhrcSteamLobbyMembership(void*,uint64_t,uint64_t,uint64_t,bool*,bool*);
uint64_t ReadBhrcSteamLobbyOwnerForDiagnostics(uint64_t);
bool IsBhrcLanEslRun();
}

namespace revenantfix::internal::pair_relink {
namespace {
using U = uint64_t;
using A = BhrcNativeExpeditionAuthorityState;
using Byte = const uint8_t*;
using Id = BhrcPlayerIdentitySnapshot;
constexpr U never = UINT64_MAX;
constexpr U quiet = 2000, handshake = 90000, rebuild = 45000, verify = 4000;
constexpr U retry[] = {quiet, 14000, 39000, 72000};
constexpr unsigned tag = 0x52460001; // private queue entry, low byte Entered
constexpr unsigned complete = kBhrcIdentityEvidenceNativeLiveRecord |
    kBhrcIdentityEvidencePlayerGameData | kBhrcIdentityEvidenceRecordD4MatchesPgd |
    kBhrcIdentityEvidenceWorldChr;
enum Op : unsigned { Offer=1, Echo, Row, Bound };
struct Packet {
  RevenantFixSteamControlPacket h{};
  U b{}, owner{}, nonce{}, echo{};
  int mine{}, yours{};
};
static_assert(sizeof(Packet)==80);
enum class Kind { Drop, Sent27, Wire, Refused, Cancel };
struct Event {
  Kind kind{};
  U peer{}, tick{}, generation{}, reason{}, old_handle{};
  int mine{}, yours{};
  Packet packet{};
};
struct Edge {
  A a{};
  U peer{}, lost{}, handle{}, nonce{}, remote{}, deadline{}, due{never};
  int mine{}, yours{}, seq{-1};
  unsigned sends{}, echoes{};
  bool added{}, local_row{}, remote_row{}, need27{}, requested{}, bound{}, confirmed{}, peer_ok{};
};
bool Steam(U id) { return (id >> 32)==0x01100001 && unsigned(id)!=0; }
bool Eligible(const A& a, U peer) {
  return a.valid && a.commit_seq && a.manager_id && a.native_manager &&
    a.lobby_id && a.master_lobby_id && a.lobby_id!=a.master_lobby_id &&
    Steam(a.owner_steam_id) && Steam(peer) && Steam(a.local_steam_id) &&
    a.local_steam_id!=peer && a.local_steam_id!=a.owner_steam_id && peer!=a.owner_steam_id;
}
bool Same(const A& x,const A& y) {
  return x.valid && y.valid && x.commit_seq==y.commit_seq && x.manager_id==y.manager_id &&
    x.native_manager==y.native_manager && x.owner_steam_id==y.owner_steam_id &&
    x.local_steam_id==y.local_steam_id && x.lobby_id==y.lobby_id && x.master_lobby_id==y.master_lobby_id;
}
bool Loss(U reason) {
  switch (reason) {
    case 0x8000110300000004ull: // Steam timeout
    case 0x8000110300000003ull: // transient offline, both must prove membership again
    case 0x8101000100000000ull:
    case 0x8000200500000000ull:
    case 0x8000200700000000ull:
    case 0x8000200900000000ull: return true;
    default: return false;
  }
}
bool Number(int d) { return d>0 && d<=0x270d; }
U Q(const void* p, int off=0) { return p ? ReadU64(Byte(p)+off,0) : 0; }
unsigned D(const void* p, int off) { return p ? ReadU32(Byte(p)+off,UINT32_MAX) : UINT32_MAX; }
unsigned B(const void* p, int off) { return p ? ReadU8(Byte(p)+off,255) : 255; }
Byte Ptr(const void* p, int off) { return reinterpret_cast<Byte>(Q(p,off)); }
bool InRun(void* s,const A& a) {
  return s && s==ReadGameGlobalPtr(kNetModeManagerPtrRva) && D(s,8)==a.manager_id &&
    D(s,12)==6 && D(s,16)==7;
}
bool Live(Byte row) { return row && Q(row) && Q(row,8) && !B(row,0xe4) && !B(row,0xe5); }
bool LiveSelf(Byte row) { return IsBhrcLocalSessionRecordLive(row) && !B(row,0xe4); }
bool Unique(void* s, U id, int d4, bool absent) {
  SessionRecordBounds bounds{};
  if (!GetSessionRecordBounds(s,&bounds) || bounds.count<2 || bounds.count>6 ||
      (absent && bounds.count==6)) return false;
  int hits=0;
  for (auto r=bounds.begin;r<bounds.end;r+=kNetPeerRecordSize) {
    if (Q(r,16)==id) ++hits;
    else if (int(D(r,0xd4))==d4) return false;
  }
  return hits==(absent ? 0 : 1);
}
U Nonce() {
  LARGE_INTEGER n{};
  QueryPerformanceCounter(&n);
  return (U(n.QuadPart) ^ (U(GetCurrentProcessId())<<32)) | 1;
}

// RF's original main-thread one-second gate dispatches messages and finite
// deadlines. No transport scan on idle, no new frame hook, thread or receive loop.
std::atomic<bool> installed{};
std::atomic<U> wake{never};
Edge edges[6]{}; // main thread only
struct Ticket { A a{}; U id{}, until{}; int d4{}; unsigned token{}; bool cut{}; };
SRWLOCK inbox_lock=SRWLOCK_INIT;
Event inbox[32]{};
unsigned count{};
Ticket pending[6]{};
unsigned serial{};
void Wake(U t) {
  auto old=wake.load();
  while (old>t && !wake.compare_exchange_weak(old,t)) {}
}
void Post(const Event& e) {
  AcquireSRWLockExclusive(&inbox_lock);
  const bool full=count>=(e.kind==Kind::Wire ? 20u : 32u);
  if (!full) inbox[count++]=e;
  ReleaseSRWLockExclusive(&inbox_lock);
  if (!full) Wake(0);
  else LogWarnThrottled("pair_inbox","BHRC pair_relink step=reject why=inbox_full peer=%016llx",e.peer);
}
bool Valid(const Packet& p,U actual,U local) {
  const auto& h=p.h;
  return h.magic==kRevenantFixSteamControlPacketMagic && h.version==kRevenantFixSteamControlPacketVersion &&
    h.type==packet_type && h.sender_steam_id==actual && h.target_steam_id==local &&
    Steam(actual) && actual!=local && actual!=p.owner && local!=p.owner &&
    p.nonce && Number(p.mine) && Number(p.yours) && p.mine!=p.yours &&
    h.flags>=Offer && h.flags<=Bound && (h.flags==Offer ? !p.echo : p.echo!=0) &&
    (h.reserved==0 || (h.flags==Row && h.reserved==1));
}
bool Matches(const Edge& e,const Packet& p) {
  return Valid(p,e.peer,e.a.local_steam_id) && p.h.lobby_id==e.a.master_lobby_id &&
    p.b==e.a.lobby_id && p.owner==e.a.owner_steam_id && p.mine==e.yours && p.yours==e.mine &&
    (p.h.flags==Offer || p.echo==e.nonce) && (!e.remote || p.nonce==e.remote);
}
Packet Message(const Edge& e,Op op,U echo,bool missing=false) {
  Packet p{};
  p.h.type=packet_type;
  p.h.sender_steam_id=e.a.local_steam_id;
  p.h.target_steam_id=e.peer;
  p.h.lobby_id=e.a.master_lobby_id;
  p.h.flags=op; p.h.reserved=missing;
  p.b=e.a.lobby_id; p.owner=e.a.owner_steam_id;
  p.nonce=e.nonce; p.echo=echo; p.mine=e.mine; p.yours=e.yours;
  return p;
}
bool Send(const Edge& e, Op op,U echo,bool missing=false) {
  const Packet p=Message(e,op,echo,missing);
  const bool lan=IsBhrcLanEslRun();
  bool ok=false;
  if (lan) {
    // No SNM liveness assumptions on gbe. Reuse the reliable RF P2P channel.
    if (g_bhrc_startup_p2p && g_bhrc_startup_p2p_send) {
      __try {
        ok=g_bhrc_startup_p2p_send(g_bhrc_startup_p2p,e.peer,&p,sizeof p,2,kRevenantFixStartupP2pChannel);
      } __except(EXCEPTION_EXECUTE_HANDLER) { ok=false; }
    }
  } else {
    ok=TrySendRevenantFixSteamPacketRaw(e.peer,&p,sizeof p,packet_type,"pair_relink",false,nullptr);
  }
  Log("BHRC pair_relink step=send peer=%016llx B=%016llx nonce=%llx op=%u echo=%llx lane=%s ok=%d",
      e.peer,e.a.lobby_id,e.nonce,unsigned(op),echo,lan?"p2p78":"snm77",int(ok));
  return ok;
}

using RemoveFn=void(__fastcall*)(void*,const U*,U);
using NumberFn=void(__fastcall*)(void*,const U*,int);
using RequestFn=void(__fastcall*)(void*,const U*);
Event CaptureLoss(void* s,const U* key,U reason) {
  const U id=Q(key);
  Event msg{Kind::Drop,id,GetTickCount64(),0,reason};
  if (installed && id) {
    const auto a=SnapshotNativeExpeditionAuthority();
    const auto row=FindSessionRecordByKey(s,id);
    const auto self=FindSessionRecordByKey(s,a.local_steam_id);
    msg.mine=int(D(self,0xd4)); msg.yours=int(D(row,0xd4));
    Log("BHRC pair_relink step=loss self=%016llx peer=%016llx owner=%016llx B=%016llx mid=%u gen=%llu reason=%016llx role=%u phase=%u d4=%d/%d",
        a.local_steam_id,id,a.owner_steam_id,a.lobby_id,a.manager_id,a.commit_seq,reason,D(s,12),D(s,16),msg.mine,msg.yours);
    if (a.valid && (id==a.owner_steam_id || a.local_steam_id==a.owner_steam_id)) {
      Log("BHRC pair_relink step=host_only peer=%016llx reason=%016llx",id,reason);
      return msg;
    }
    // Keep the exact short-circuit order. Only log the first failing
    // condition, without re-reading a record about to be removed.
    const char* why=!Eligible(a,id) ? "authority" : !InRun(s,a) ? "session" :
        !Loss(reason) ? "reason" : !Live(row) ? "peer_record" : !LiveSelf(self) ? "local_record" :
        !Number(msg.mine) || !Number(msg.yours) || msg.mine==msg.yours ? "numbers" :
        B(row,0xe1) ? "peer_is_self" : D(row,0xd0)>=kExpandedRemotePlayerGameDataSlots ? "slot" :
        !Unique(s,id,msg.yours,false) ? "duplicate" : nullptr;
    if (!why) {
      msg.generation=a.commit_seq;
      // The row still owns this D4. Don't call the full RF identity builder
      // in the middle of DF2A20. Take just the old handle for the slot guard.
      auto world=ReadGameGlobalPtr(kWorldChrManPtrRva);
      if (world && g_world_chr_lookup_by_game_data_id) {
        __try { msg.old_handle=Q(g_world_chr_lookup_by_game_data_id(world,unsigned(msg.yours)),8); }
        __except(EXCEPTION_EXECUTE_HANDLER) { msg.kind=Kind::Cancel; }
      }
    } else {
      msg.kind=Kind::Cancel;
      Log("BHRC pair_relink step=ignore peer=%016llx why=reason_or_session failed=%s",id,why);
    }
  }
  return msg;
}
void __fastcall Removed(void* s,const U* key,U reason) {
  const auto msg=CaptureLoss(s,key,reason);
  reinterpret_cast<RemoveFn>(g_game_base+0xdf6680)(s,key,reason);
  if (msg.generation || msg.kind==Kind::Cancel) Post(msg);
}
void __fastcall SentNumber(void* channel,const U* key,int d4) {
  const U id=Q(key);
  reinterpret_cast<NumberFn>(g_game_base+0xde1820)(channel,key,d4);
  if (installed && id) {
    const auto a=SnapshotNativeExpeditionAuthority();
    if (Eligible(a,id)) Post({Kind::Sent27,id,GetTickCount64(),a.commit_seq,0,0,d4});
  }
}

// Only while N's native registry lock is held. P is never retained.
bool Manager(const A& a,void* m) {
  return m && m==a.native_manager && Q(m)==g_game_base+kNativeSteamLobbyManagerVtableRva &&
    D(m,0x698)==a.manager_id && D(m,0x69c)==2 && !B(m,0x838) &&
    Q(m,0x870)==a.lobby_id && Q(m,0x8a0)==a.owner_steam_id &&
    Q(Ptr(m,0x58),0xcb0)==a.local_steam_id;
}
bool Ready(Byte p,bool owner) {
  return p && D(p,0x68)==2 && D(p,0x144)==2 && Q(p,0x130) &&
    B(p,0x150)==unsigned(owner) && !B(p,0x153);
}
const char* Peers(const A& a,U id,bool present,Byte& target) {
  auto m=a.native_manager;
  const auto start=Q(m,0x7c8),end=Q(m,0x7d0);
  if (!start || end<=start || end-start>64*8 || (end-start)%8) return "peer_table";
  Byte owner=nullptr;
  target=nullptr;
  for (auto at=start;at<end;at+=8) {
    const auto p=Ptr(reinterpret_cast<Byte>(at),0);
    if (!p || Ptr(p,0x60)!=m || !Q(p,0x80)) return "bad_peer";
    if (Q(p,0x80)==a.owner_steam_id) {
      if (owner) return "owner_duplicate";
      owner=p;
    } else if (Q(p,0x80)==id) {
      if (target) return "duplicate";
      target=p;
    }
  }
  if (!Ready(owner,true)) return "host_link";
  if (present) return Ready(target,false) ? nullptr : "peer_not_ready";
  if (target) return "old_peer";
  const auto free_begin=Q(m,0x808),free_end=Q(m,0x810);
  if (!free_begin || free_end<=free_begin || free_end-free_begin>64*8 ||
      (free_end-free_begin)%8 || !Q(reinterpret_cast<Byte>(free_end-8))) return "no_free_slot";
  return nullptr;
}
struct alignas(16) Entry { unsigned kind,pad; U peer,b; unsigned flags,token; };
static_assert(sizeof(Entry)==32);
const char* EnqueueLocked(const Ticket& t,void* s,Byte n) {
  const auto r=ReadBhrcNativeManagerRegistry(s,t.a.manager_id);
  auto m=r.manager;
  if (r.read_fault || r.nr_manager!=n || Ptr(r.provider,8)!=n || !Manager(t.a,m) ||
      Ptr(m,0x58)!=n || !Q(m,0x878) || !Q(m,0x880) || !InRun(s,t.a)) return "manager_changed";
  Byte p{};
  if (auto why=Peers(t.a,t.id,t.cut,p)) return why;
  const Entry entry{1,0,t.id,t.a.lobby_id,tag,t.token};
  const auto queued=g_native_lobby_member_event_queue(static_cast<uint8_t*>(m)+0x878,&entry);
  return uint8_t(queued) ? nullptr : "queue_full";
}
// Main-thread registry access must never spin. A busy registry is retried on a later
// Dispatch after checking the same authority, peer, D4 and empty native slot again.
const char* Enqueue(const Ticket& t) {
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  auto n=Ptr(s,0x60);
  if (!n || Ptr(n,8)!=n || Q(n,0x10)!=g_game_base+0x3170860) return "registry_lock_layout";
  auto cs=reinterpret_cast<CRITICAL_SECTION*>(const_cast<uint8_t*>(n)+0x18);
  const char* why="registry_busy";
  __try {
    if (TryEnterCriticalSection(cs)) {
      __try { why=EnqueueLocked(t,s,n); }
      __finally { LeaveCriticalSection(cs); }
    }
  } __except(EXCEPTION_EXECUTE_HANDLER) { why="enqueue_fault"; }
  return why;
}
void Forget(U id) {
  AcquireSRWLockExclusive(&inbox_lock);
  for (auto& t:pending) if (t.id==id) t={};
  ReleaseSRWLockExclusive(&inbox_lock);
}
bool Queue(const Edge& e,bool cut,U now,bool* busy=nullptr) {
  Ticket t{e.a,e.peer,now+5000,e.yours,++serial,cut};
  if (!t.token) t.token=++serial;
  bool stored=false;
  AcquireSRWLockExclusive(&inbox_lock);
  for (auto& slot:pending) {
    if (!slot.id || slot.until<now) { slot=t; stored=true; break; }
  }
  ReleaseSRWLockExclusive(&inbox_lock);
  const char* why=stored ? Enqueue(t) : "tickets_full";
  if (why && stored) Forget(t.id);
  if (busy) *busy=why && !std::strcmp(why,"registry_busy");
  Log("BHRC pair_relink step=queue peer=%016llx B=%016llx token=%u cut=%d result=%s",
      e.peer,e.a.lobby_id,t.token,int(cut),why?why:"submitted");
  return !why;
}
const char* Apply(const Ticket& t,void* manager,const U* key,const U* owner,uint8_t role) {
  const auto& a=t.a;
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  if (!Eligible(a,t.id) || role || Q(key)!=t.id || Q(owner)!=a.owner_steam_id ||
      !Manager(a,manager) || !InRun(s,a) || !Unique(s,t.id,t.d4,!t.cut)) return "context_changed";
  // The game owns N here. Never wait for an RF lock or make network calls.
  if (!TryAcquireSRWLockShared(&g_bhrc_native_expedition_authority_lock)) return "authority_busy";
  const bool same=Same(a,g_bhrc_native_expedition_authority);
  ReleaseSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  if (!same) return "new_generation";
  Byte p{};
  if (auto why=Peers(a,t.id,t.cut,p)) return why;
  int seq{};
  if (transport_diag::Link(a,t.id,seq)!=int(t.cut)) return "transport_conflict";
#ifdef ELDENNR_GUARD_SELFTEST
  if (t.cut) {
    auto service=Ptr(Ptr(manager,0x840),0x10);
    auto impl=Ptr(service,8);
    if (!impl || !Q(Ptr(impl,0),0x28) || Ptr(p,0x58)!=Ptr(manager,0x58) ||
        B(p,0x141) || !Live(FindSessionRecordByKey(s,t.id))) return "cut_guard";
    // 2597D4B: &P.handle, NOT the pointed-to object. One peer only.
    using Cut=void(__fastcall*)(Byte,Byte,U,uint8_t);
    reinterpret_cast<Cut>(g_game_base+0x22d7440)(service,p+0x130,0x8000200700000000ull,1);
    return nullptr;
  }
#endif
  if (t.cut) return "disabled";
  g_native_peer_event_type1(manager,key,owner,0);
  // 259106B returns success on duplicate. Require the actual new P.
  const auto begin=Q(manager,0x7c8),end=Q(manager,0x7d0);
  if (!begin || end<=begin || end-begin>64*8 || (end-begin)%8) return "post_table";
  auto added=Ptr(reinterpret_cast<Byte>(end-8),0);
  return added && Ptr(added,0x60)==manager && Q(added,0x80)==t.id &&
      !B(added,0x150) && !B(added,0x151) ? nullptr : "not_inserted";
}
} // namespace

bool Consume(void* manager,const U* key,const U* owner,uint8_t role) {
  // 2592627 copies the entry to RSP+68. At 25927B2 key=RSP+A8,
  // owner=RSP+30. The real Steam flags never carry the private marker.
  if (!installed || reinterpret_cast<U>(key)-reinterpret_cast<U>(owner)!=0x78 ||
      D(key,-0x28)!=tag) return false;
  const auto token=D(key,-0x24);
  Ticket t{};
  AcquireSRWLockExclusive(&inbox_lock);
  for (auto& slot:pending) {
    if (slot.token==token && slot.id==Q(key) && slot.a.lobby_id==Q(key,-0x30)) {
      t=slot; slot={}; break;
    }
  }
  ReleaseSRWLockExclusive(&inbox_lock);
  const auto now=GetTickCount64();
  const char* why="stale_ticket";
  if (t.id && now<=t.until) {
    __try { why=Apply(t,manager,key,owner,role); }
    __except(EXCEPTION_EXECUTE_HANDLER) { why="native_fault"; }
  }
  Log("BHRC pair_relink step=%s peer=%016llx B=%016llx token=%u owner=%016llx result=%s",
      t.cut?"test_cut":"add",Q(key),Q(key,-0x30),token,Q(owner),why?why:(t.cut?"called":"inserted"));
  if (why && t.id && !t.cut) Post({Kind::Refused,t.id,now,t.a.commit_seq});
  return true; // expired private entries must never become real Entered callbacks
}

void Receive(U sender,const void* data,U size,bool legacy) {
  if (!installed || !data || size!=sizeof(Packet)) return;
  Event ev{Kind::Wire,sender,GetTickCount64()};
  std::memcpy(&ev.packet,data,sizeof(Packet));
  const auto a=SnapshotNativeExpeditionAuthority();
  if (!Eligible(a,sender) || !Valid(ev.packet,sender,a.local_steam_id) ||
      ev.packet.b!=a.lobby_id || ev.packet.owner!=a.owner_steam_id ||
      ev.packet.h.lobby_id!=a.master_lobby_id || !IsNrscPeerActive(sender) || legacy!=IsBhrcLanEslRun()) return;
  ev.generation=a.commit_seq;
  Post(ev);
}

namespace {

// Validate original authority and live B membership again on the game thread.
// The identities and display slots are observations only, never restored by RF.
const char* Current(const Edge& e) {
  const auto& a=e.a;
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  if (!Eligible(a,e.peer) || !InRun(s,a) || !Same(a,SnapshotNativeExpeditionAuthority()))
    return "session_changed";
  const auto n=SnapshotNrscSteamControlState();
  if (n.local_steam_id!=a.local_steam_id || n.owner_steam_id!=a.owner_steam_id ||
      GetCurrentNrscMasterLobbyId()!=a.master_lobby_id ||
      n.expedition_lobby_id!=a.lobby_id || !IsNrscPeerActive(e.peer) ||
      !IsNrscPeerActive(a.owner_steam_id)) return "nrsc_changed";
  const auto probe=SnapshotBhrcExpeditionProbe();
  // a return confirmed on the title screen leaves restoring_player_metadata set until the session ends.
  // Once the admission is Completed it no longer means "still coming back"; it blocked every later repair.
  if (IsBhrcExpeditionProbePendingStage(probe.stage) ||
      (probe.restoring_player_metadata && probe.stage!=BhrcExpeditionProbeStage::Completed) ||
      probe.stage==BhrcExpeditionProbeStage::AuthorizedReturning) return "other_reconnect";
  AcquireSRWLockShared(&g_bhrc_host_blip_lock);
  const bool moving=g_bhrc_host_blip.handover_held || g_bhrc_host_blip.guest_episode;
  ReleaseSRWLockShared(&g_bhrc_host_blip_lock);
  if (moving) return "owner_unstable";
  auto mm=ResolveSteamMatchmakingForProbe("pair_relink");
  bool local=false,peer=false;
  if (!mm || ReadBhrcSteamLobbyOwnerForDiagnostics(a.lobby_id)!=a.owner_steam_id ||
      ReadBhrcSteamLobbyOwnerForDiagnostics(a.master_lobby_id)!=a.owner_steam_id ||
      !ReadBhrcSteamLobbyMembership(mm,a.lobby_id,a.local_steam_id,e.peer,&local,&peer) ||
      !local || !peer) return "not_in_B_or_migration";
  if (!Manager(a,a.native_manager)) return "B_retiring";
  for (U key:{a.local_steam_id,a.owner_steam_id}) {
    auto r=FindSessionRecordByKey(s,key);
    if (!(key==a.local_steam_id ? LiveSelf(r) : Live(r)) || !Number(int(D(r,0xd4))) ||
        (key==a.local_steam_id && int(D(r,0xd4))!=e.mine)) return "self_or_host_row";
    const auto id=BuildBhrcPlayerIdentitySnapshot(key,a.lobby_id,r,int(D(r,0xd0)),-1,unsigned(a.commit_seq));
    if ((id.evidence_mask&complete)!=complete) return "self_or_host_unbound";
  }
  return nullptr;
}
bool PartyFree(U handle) {
  auto party=GetGlobalPartyMemberInfo();
  if (!party) return false;
  for (int i=0;i<kObservedPartyMemberSlots;++i) {
    uint8_t data[kPartyMemberSlotStride]{};
    if (!ReadPartyMemberSlot(party,i,data)) return false;
    if (handle && Q(data)==handle) return false;
  }
  return true;
}
bool EmptyWorld(int number) {
  auto world=ReadGameGlobalPtr(kWorldChrManPtrRva);
  if (!world || !g_world_chr_lookup_by_game_data_id) return false;
  __try { return !g_world_chr_lookup_by_game_data_id(world,unsigned(number)); }
  __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
const char* ClearForAdd(const Edge& e) {
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  int seq{};
  if (!Unique(s,e.peer,e.yours,true)) return "record_or_number_occupied";
  if (!EmptyWorld(e.yours) || !PartyFree(e.handle)) return "old_world_or_party";
  if (transport_diag::Link(e.a,e.peer,seq)!=0) return "old_or_unknown_transport";
  return nullptr;
}
struct Status {
  int d0{-1},d4{-1},pgd{-1},seq{-1},slot{-1};
  unsigned ready{255},waiting{255},sent{255};
  U handle{};
  bool row{},world{};
};
Status Observe(const Edge& e) {
  Status x;
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  auto r=FindSessionRecordByKey(s,e.peer);
  if (!r) return x;
  x.d0=int(D(r,0xd0)); x.d4=int(D(r,0xd4)); x.waiting=B(r,0xe2); x.sent=B(r,0xe6);
  if (!Live(r) || B(r,0xe1) || unsigned(x.d0)>=kExpandedRemotePlayerGameDataSlots ||
      (x.d4!=-1 && x.d4!=e.yours) || !Unique(s,e.peer,e.yours,false)) return x;
  SessionRecordBounds bounds{};
  if (!GetSessionRecordBounds(s,&bounds)) return x;
  for (auto other=bounds.begin;other<bounds.end;other+=kNetPeerRecordSize)
    if (other!=r && int(D(other,0xd0))==x.d0) return x;
  auto pgd=GetRemotePlayerGameDataEntry(x.d0);
  x.pgd=int(D(pgd,8)); x.ready=ReadBhrcPlayerStatusByte(x.d0);
  x.row=pgd && transport_diag::Link(e.a,e.peer,x.seq)==1;
  if (!x.row || x.waiting || x.d4!=e.yours || x.pgd!=e.yours ||
      (x.ready!=0x1f && x.ready!=0x1e)) return x;
  auto id=BuildBhrcPlayerIdentitySnapshot(e.peer,e.a.lobby_id,r,x.d0,-1,unsigned(e.a.commit_seq));
  x.slot=id.party_member_slot; x.handle=id.party_member_handle;
  if ((id.evidence_mask&complete)!=complete || !x.handle || x.handle==never) return x;
  auto world=ReadGameGlobalPtr(kWorldChrManPtrRva);
  if (world && g_world_chr_lookup_by_game_data_id) {
    __try {
      auto chr=g_world_chr_lookup_by_game_data_id(world,unsigned(e.yours));
      x.world=chr && Q(chr,8)==x.handle && Ptr(chr,0x5a0)==pgd &&
          Q(Ptr(chr,0x770),0x10)==e.peer;
    } __except(EXCEPTION_EXECUTE_HANDLER) { x.world=false; }
  }
  return x;
}
void Detail(const Edge& e,const Status& x,const char* step) {
  Log("BHRC pair_relink step=%s peer=%016llx B=%016llx nonce=%llx row=%u d0=%d d4=%d pgd=%d ready=%02x e2=%u e6=%u chr=%016llx world=%u partySlot=%d seq=%d",
      step,e.peer,e.a.lobby_id,e.nonce,unsigned(x.row),x.d0,x.d4,x.pgd,x.ready,x.waiting,x.sent,
      x.handle,unsigned(x.world),x.slot,x.seq);
}
bool Request(const Edge& e,const Status& x) {
  auto s=ReadGameGlobalPtr(kNetModeManagerPtrRva);
  auto channel=const_cast<uint8_t*>(Ptr(s,0x178));
  if (!InRun(s,e.a) || !channel || !x.row) return false;
  U peer=e.peer;
  const bool need=x.waiting==1 && x.ready!=0x1f && x.ready!=0x1e;
  __try {
    if (e.need27) reinterpret_cast<NumberFn>(g_game_base+0xde1820)(channel,&peer,e.mine);
    if (need) reinterpret_cast<RequestFn>(g_game_base+0xddeb50)(channel,&peer);
  } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
  Log("BHRC pair_relink step=data peer=%016llx nonce=%llx resend27=%d request0A=%d",
      e.peer,e.nonce,int(e.need27),int(need));
  return true;
}
bool Linked(const Status& x) { return x.row && x.world && x.seq>=0 && x.seq<65535; }
bool Advanced(const Edge& e,const Status& x) {
  if (!Linked(x) || x.handle!=e.handle || e.seq<0 || e.seq>=65535) return false;
  const auto forward=(x.seq+65535-e.seq)%65535;
  return forward>0 && forward<=32767;
}
void Bind(Edge& e,const Status& x,U now) {
  if (!Linked(x)) return;
  e.bound=true; e.handle=x.handle; e.seq=x.seq; e.due=now+verify;
  Detail(e,x,"bound");
}
void Finish(Edge& e,const char* why) {
  if (why) LogWarn("BHRC pair_relink step=stop peer=%016llx B=%016llx nonce=%llx why=%s add=%d row=%d remoteRow=%d localOK=%d peerOK=%d",
      e.peer,e.a.lobby_id,e.nonce,why,int(e.added),int(e.local_row),int(e.remote_row),int(e.confirmed),int(e.peer_ok));
  else Log("BHRC pair_relink step=both_bound peer=%016llx B=%016llx nonce=%llx remote=%llx d4=%d/%d chr=%016llx",
      e.peer,e.a.lobby_id,e.nonce,e.remote,e.mine,e.yours,e.handle);
  Forget(e.peer);
  e={};
}
struct Runtime {
  const char* CurrentRun(const Edge& e) { return Current(e); }
  const char* Empty(const Edge& e) { return ClearForAdd(e); }
  bool Submit(const Edge& e,U now,bool& busy) { return Queue(e,false,now,&busy); }
  bool Transmit(const Edge& e,Op op,U echo,bool missing=false) { return Send(e,op,echo,missing); }
  Status Read(const Edge& e) { return Observe(e); }
  bool Data(const Edge& e,const Status& x) { return Request(e,x); }
};

// Only the genuine type-2 notification may open an edge. Neither a packet,
// a diagnostic mask change nor a timeout is allowed to close a live peer.
bool Begin(Edge& e,const A& a,const Event& loss,U nonce) {
  if (!Eligible(a,loss.peer) || loss.kind!=Kind::Drop || !Loss(loss.reason) ||
      loss.generation!=a.commit_seq || !Number(loss.mine) || !Number(loss.yours) ||
      loss.mine==loss.yours || !nonce) return false;
  e={}; e.a=a; e.peer=loss.peer; e.lost=loss.tick; e.nonce=nonce;
  e.handle=loss.old_handle; e.mine=loss.mine; e.yours=loss.yours;
  e.due=e.lost+quiet; e.deadline=e.lost+handshake;
  return true;
}
template<class IO>
void Process(Edge& e,U now,const Event* event,IO& io) {
  if (!e.peer) return;
  if (now>=e.deadline) {
    if (e.added && !io.CurrentRun(e)) Detail(e,io.Read(e),"timeout_snapshot");
    return Finish(e,!e.added?(e.remote?"registry_busy":"no_echo"):!e.local_row?"no_native_27":!e.remote_row?"no_peer_row":
        !e.bound?"no_world":!e.confirmed?"no_progress":"no_peer_proof");
  }
  if (event && (event->peer!=e.peer || event->generation!=e.a.commit_seq || event->tick<e.lost)) return;
  if (event && event->kind==Kind::Refused) return Finish(e,"manager_rejected");
  const Packet* p=event && event->kind==Kind::Wire ? &event->packet : nullptr;
  if (p && (!Matches(e,*p) || now<e.lost+quiet || (now>event->tick && now-event->tick>5000))) return;
  if (p && p->h.flags>=Row && !e.added && !e.remote) return;
  if (event && event->kind==Kind::Sent27 && (!e.added || e.local_row)) return;
  if (auto why=io.CurrentRun(e)) return Finish(e,why);
  if (p) Log("BHRC pair_relink step=recv peer=%016llx nonce=%llx op=%u remote=%llx echo=%llx",
             e.peer,e.nonce,p->h.flags,p->nonce,p->echo);
  // remote != 0 before add means mutual Echo was already verified, but N was busy.
  // Do not lose the peer's single Row/Bound while its side is ahead of ours.
  if (!e.added && e.remote && event) {
    if (p && p->h.flags==Row && !e.remote_row) { e.remote_row=true; e.need27=p->h.reserved!=0; }
    if (p && p->h.flags==Bound) e.peer_ok=true;
    return;
  }
  if (!e.added && !e.remote) {
    if (const char* why=io.Empty(e)) {
      // The native E4 removal may still be draining when the first offer is due.
      // Use the next existing handshake deadline, never remove anything ourselves.
      if (e.sends+1>=_countof(retry)) return Finish(e,why);
      if (!event) e.due=e.lost+retry[++e.sends];
      Log("BHRC pair_relink step=defer peer=%016llx why=%s",e.peer,why);
      return;
    }
    if (!event) {
      io.Transmit(e,Offer,0);
      ++e.sends;
      e.due=e.sends<_countof(retry) ? e.lost+retry[e.sends] : e.deadline;
      return;
    }
    if (!p) return;
    if (p->h.flags==Offer) {
      if (e.echoes++<8) io.Transmit(e,Echo,p->nonce);
      return;
    }
    // One endpoint may have lost the link 25s earlier. Its initial Offer can
    // predate the other endpoint's loss. Return the echo in either direction.
    if (p->h.flags!=Echo) return;
    e.remote=p->nonce;
    if (!io.Transmit(e,Echo,e.remote)) return Finish(e,"echo_failed");
    e.deadline=now+5000; // limit contention retries to the ticket lifetime
  } else if (!e.added) {
    if (auto why=io.Empty(e)) return Finish(e,why);
  }
  if (!e.added) {
    bool busy=false;
    if (!io.Submit(e,now,busy)) {
      if (!busy) return Finish(e,"queue_failed");
      e.due=now+1000; // the existing 1 s main-thread gate, never a wait here
      return;
    }
    e.added=true; e.deadline=e.due=now+rebuild;
    return;
  }
  if (event && event->kind==Kind::Sent27) {
    const auto x=io.Read(e);
    Detail(e,x,"native_27");
    if (!x.row || event->mine!=e.mine) return Finish(e,"new_row_conflict");
    e.local_row=true;
    if (!io.Transmit(e,Row,e.remote,x.d4==-1)) return Finish(e,"row_send_failed");
  } else if (p) {
    if (p->h.flags==Offer && e.echoes++<8) io.Transmit(e,Echo,e.remote);
    if (p->h.flags==Row && !e.remote_row) {
      e.remote_row=true; e.need27=p->h.reserved!=0;
    }
    if (p->h.flags==Bound) e.peer_ok=true;
  } else if (!event && e.bound && !e.confirmed) {
    const auto x=io.Read(e);
    Detail(e,x,"verify");
    if (!Advanced(e,x)) return Finish(e,"world_changed_or_no_rx");
    e.confirmed=true; e.due=e.deadline;
    if (!io.Transmit(e,Bound,e.remote)) return Finish(e,"proof_send_failed");
  }
  if (e.local_row && e.remote_row && !e.requested) {
    const auto x=io.Read(e);
    Detail(e,x,"both_rows");
    e.requested=true;
    if (!x.row || !io.Data(e,x)) return Finish(e,"data_request_failed");
    Bind(e,x,now);
  }
  if (e.confirmed && e.peer_ok) Finish(e,nullptr);
}

Edge* Find(U id) {
  for (auto& e:edges) if (e.peer==id) return &e;
  return nullptr;
}
#ifdef ELDENNR_GUARD_SELFTEST
U test_target{},test_due{never};
bool test_any{}; // Ctrl+Shift+F11: the first bound teammate who is neither self nor host
Edge test_edge{};
void TestArm() {
  wchar_t value[32]{};
  if (GetEnvironmentVariableW(L"ELDENNR_RF_PAIR_CUT_ONCE",value,_countof(value))!=16) return;
  for (int i=0;i<16;++i) if (!iswxdigit(value[i])) return;
  U id=_wcstoui64(value,nullptr,16);
  if (Steam(id)) test_target=id;
}
// Sampled on the existing 1 s main-thread gate, so the keys must be held about a second.
void TestHotkey() {
  static bool was=false;
  const bool down=(GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_SHIFT)&0x8000) &&
      (GetAsyncKeyState(VK_F11)&0x8000);
  DWORD pid=0;
  GetWindowThreadProcessId(GetForegroundWindow(),&pid);
  const bool fire=down && !was && pid==GetCurrentProcessId();
  was=down;
  if (!fire || test_due!=never || test_any) return;
  test_any=true;
  Log("BHRC pair_relink step=test_hotkey");
}
void ScheduleTest(U now,const A& a,const Id* rows,unsigned n) {
  if ((!test_target && !test_any) || !InRun(ReadGameGlobalPtr(kNetModeManagerPtrRva),a)) return;
  for (unsigned i=0;i<n;++i) {
    const auto& id=rows[i];
    const U pick=test_target ? test_target : id.record_key;
    if (id.record_key==pick && Eligible(a,pick) && (id.evidence_mask&complete)==complete &&
        Number(id.record_d4_id)) {
      const U delay=test_target ? 45000 : 0;
      test_edge.a=a; test_edge.peer=pick; test_edge.yours=id.record_d4_id;
      test_target=0; test_any=false; test_due=now+delay;
      Wake(test_due);
      Log("BHRC pair_relink step=test_armed peer=%016llx B=%016llx delayMs=%llu",test_edge.peer,a.lobby_id,delay);
      return;
    }
  }
}
void CutOnce(U now) {
  if (now<test_due) { Wake(test_due); return; }
  test_due=never;
  const char* why=Current(test_edge);
  if (!why && (Find(test_edge.peer) || !Linked(Observe(test_edge)))) why="not_bound";
  if (!why && !Queue(test_edge,true,now)) why="cut_queue";
  if (why) LogWarn("BHRC pair_relink step=test_skip peer=%016llx why=%s",test_edge.peer,why);
}
#endif

template<size_t N> bool Bytes(U at,const char (&expected)[N]) {
  uint8_t b[N-1]{};
  return ReadBhrcHookEntryBytes(g_game_base+at,b,N-1) && !std::memcmp(b,expected,N-1);
}
bool Sites() {
  return g_config.enable_nrsc_steam_control && g_hooks[73].trampoline && g_hooks[75].trampoline &&
      g_native_peer_event_type1 && g_native_lobby_member_event_queue &&
      Bytes(0xdf2f6e,"\x4c\x8b\x45\xe8\x48\x8d\x54\x24\x38\x48\x8b\xce\xe8\x01\x37\0\0") &&
      Bytes(0xdf3013,"\x48\x8d\x54\x24\x38\x48\x8b\x8e\x78\x01\0\0\xe8\xfc\xe7\xfe\xff") &&
      Bytes(0xdf6680,"\x48\x89\x5c\x24\x18\x55\x56\x57\x48\x81\xec\x30\x01\0\0") &&
      Bytes(0xde1820,"\x48\x83\xec\x48\x44\x89\x44\x24\x60") &&
      Bytes(0xddeb50,"\x48\x83\xec\x48\xc6\x44\x24\x58\0\x48\x8d\x44\x24\x60") &&
      Bytes(0x2592570,"\x48\x8d\x6c\x24\x80\x48\x81\xec\x80\x01\0\0") &&
      Bytes(0x2592627,"\x41\x0f\x10\x04\xca\x0f\x11\x44\x24\x68\x41\x0f\x10\x4c\xca\x10\x0f\x11\x4c\x24\x78") &&
      Bytes(0x25927a3,"\x45\x33\xc9\x4c\x8d\x44\x24\x30\x48\x8d\x55\xa8\x48\x8b\xce\xe8\x69\xe5\xff\xff");
}
} // namespace

void Install(bool correct_image) {
  if (installed) return;
  if (!correct_image || !Sites()) {
    LogWarn("BHRC pair_relink step=install result=disabled image=%d queue=%p add=%p",
        int(correct_image),g_hooks[73].trampoline,g_hooks[75].trampoline);
    return;
  }
  if (!InstallBhrcCallRelay(179,0xdf2f7a,0xdf6680,reinterpret_cast<void*>(Removed),"RF/pair_loss") ||
      !InstallBhrcCallRelay(180,0xdf301f,0xde1820,reinterpret_cast<void*>(SentNumber),"RF/pair_27")) {
    if (g_hooks[179].detour==reinterpret_cast<void*>(Removed)) RemoveInlineHook(g_hooks[179]);
    LogWarn("BHRC pair_relink step=install result=relay_failed");
    return;
  }
#ifdef ELDENNR_GUARD_SELFTEST
  if (Bytes(0x22d7440,"\x48\x8b\x49\x08\x48\x8b\x01\x48\xff\x60\x28")) TestArm();
#endif
  installed=true;
  Log("BHRC pair_relink step=install result=ready protocol=33");
}

void Dispatch(U now) {
#ifdef ELDENNR_GUARD_SELFTEST
  if (installed) TestHotkey();
#endif
  if (wake.load()>now) return;
  wake.exchange(never);
  Event batch[_countof(inbox)]{};
  AcquireSRWLockExclusive(&inbox_lock);
  const auto n=count;
  std::memcpy(batch,inbox,n*sizeof(Event));
  count=0;
  ReleaseSRWLockExclusive(&inbox_lock);
  Runtime io;
  for (unsigned i=0;i<n;++i) {
    const auto& msg=batch[i];
    if (!msg.peer) continue;
    auto* e=Find(msg.peer);
    if (msg.kind==Kind::Drop) {
      // Never recycle a failed attempt into an automatic teardown/rebuild loop.
      if (e) { Finish(*e,"lost_again"); continue; }
      e=Find(0);
      if (!e || !Begin(*e,SnapshotNativeExpeditionAuthority(),msg,Nonce()))
        LogWarn("BHRC pair_relink step=stop peer=%016llx why=stale_loss",msg.peer);
      else Log("BHRC pair_relink step=armed peer=%016llx B=%016llx nonce=%llx oldChr=%016llx",
               e->peer,e->a.lobby_id,e->nonce,e->handle);
    } else if (e && msg.kind==Kind::Cancel) Finish(*e,"cancelled");
    else if (e) Process(*e,now,&msg,io);
  }
  for (auto& e:edges) {
    if (!e.peer) continue;
    if (now>=e.due || now>=e.deadline) Process(e,now,nullptr,io);
    Wake(e.due<e.deadline ? e.due : (e.peer ? e.deadline : never));
  }
#ifdef ELDENNR_GUARD_SELFTEST
  CutOnce(now);
#endif
}
void OnBindings(U now,const A& a,const Id* rows,unsigned n) {
  if (!installed) return;
#ifdef ELDENNR_GUARD_SELFTEST
  ScheduleTest(now,a,rows,n);
#endif
  if (wake.load()==never) return;
  for (auto& e:edges) {
    if (!e.peer || !e.requested || e.bound || !Same(e.a,a)) continue;
    for (unsigned i=0;i<n;++i) {
      const auto& id=rows[i];
      if (id.record_key!=e.peer || (id.evidence_mask&complete)!=complete) continue;
      auto x=Observe(e);
      Bind(e,x,now);
      if (e.bound) Wake(e.due);
      else Detail(e,x,"binding_pending");
      break;
    }
  }
}

#ifdef ELDENNR_RF_MAINTENANCE_TESTING
#include "../tests/pair_relink_checks.inc"
#endif
} // namespace revenantfix::internal::pair_relink
