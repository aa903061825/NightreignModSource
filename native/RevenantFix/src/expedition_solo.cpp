#include "expedition_solo.hpp"
#include "core.hpp"
#include "log.hpp"
#include "reconnect_maintenance.hpp"
#include <MinHook.h>
#include <winver.h>
#include <atomic>
#include <cstdio>

namespace revenantfix::internal::expedition_solo {
namespace {
using U = uint64_t;
using P = uintptr_t;
constexpr U settleMs = 3000, maxGap = 500, waitInterval = 10000;
constexpr uint32_t unknown = ~0u;
struct PreserveError {
  DWORD saved = GetLastError();
  ~PreserveError() { SetLastError(saved); }
};

constexpr U secondaryLimitMs = 60000;
constexpr U progressIntervalMs = 60000;
constexpr wchar_t testVariable[] = L"ELDENNR_RF_SOLO_LOCAL_TEST";
constexpr wchar_t testValue[] = L"ALLOW_EVENT_OVERRIDE";

// Read once at installation. A missing, truncated or mistyped value is inert.
bool LocalTest() {
  wchar_t value[_countof(testValue)]{};
  return GetEnvironmentVariableW(testVariable,value,_countof(value))==_countof(testValue)-1 &&
      !std::wcscmp(value,testValue);
}

struct Identity {
  P session{}, world{}, actor{}, data{}, pgd{}, game{}, mapObject{}, recordBase{}, recordLimit{};
  U handle{};
  bool operator==(const Identity&) const = default;
};
struct Sample {
  Identity key{};
  U owner{}, master{}, aGeneration{}, b{}, self{}, auth{}, attempt{}, deferredSeq{};
  uint32_t sid{}, role{}, phase{}, pending{}, hold{}, create{}, join{}, leave{}, rows{unknown},
      players{unknown}, number{}, map{}, days{}, d8{}, dc{}, dd{}, b42{}, quick{unknown},
      flow{unknown}, next{unknown}, flag13{}, loading{}, managers{unknown}, peers{unknown},
      shadow{}, members{unknown}, probe{}, handoff{}, reconnect{}, preflight{}, restore{};
  bool guestRows{}, terminal{}, newSession{};
  uint32_t quickNext{unknown};
  U authoritySerial{};
  // Only built on the sampling thread. Keep all failing values, not just
  // the first one: the last wait and the eventual bypass can differ.
  char secondary[1024]{};
  size_t used{};
  template<class... Args> void Note(const char* fmt, Args... args) {
    if (used+2>=sizeof(secondary)) return;
    if (used) secondary[used++]=',';
    const int n=std::snprintf(secondary+used,sizeof(secondary)-used,fmt,args...);
    if (n>0) used+=size_t(n);
  }
};
struct Proof {
  Identity key{};
  P manager{}; // Equality token only. Never dereference this address.
  U epoch{}, seq{}, a{}, b{}, self{}, attempt{}, deferredSeq{}, authoritySerial{}, aGeneration{};
  uint32_t id{};
  bool left{}, retired{}, tornDown{}, cleared{};
  U since{}, last{}, nextLog{}, cleanSince{}, softStart{}, guestAttempt{};
  bool remainingLogged{}, bypassed{};
  bool eligible{};
  U nextProgress{};
  uint32_t samples{};
  Sample recent{};
};
SRWLOCK lock = SRWLOCK_INIT;
Proof proof{};
U revision{};
// Publish the immutable installation mode via installed. Only test mode may
// publish active to the event handlers. Eligibility belongs to the sampler.
bool testMode{};
std::atomic<bool> installed{}, pinned{}, active{};
std::atomic<P> flowObject{};
std::atomic<U> flowAt{};
std::atomic<U> rejectedSeq{};
std::atomic<U> lastTraffic{};
std::atomic<U> lastTitleRequest{};
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
U testClock{}, sampleReads{}, progressReads{}, proofCopies{};
#endif
U Now() {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  if (testClock) return testClock;
#endif
  return GetTickCount64();
}
Proof Copy() {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  ++proofCopies;
#endif
  AcquireSRWLockShared(&lock);
  const Proof p = proof;
  ReleaseSRWLockShared(&lock);
  return p;
}
void Progress(const char* phase, const char* reason, const Proof& p, U now);
void Report(const char* edge, const char* reason, const Proof& p, const Sample& s, U now) {
  // Wait is throttled by the sampler. Keep transition and state lines intact.
  char details[2304]{};
  std::snprintf(details,sizeof(details),"reason=%s tickMs=%llu oldA=%llx B=%016llx mid=%u seq=%llu self=%016llx world=%llx actor=%llx map=%08x days=%x d8=%u dc=%u dd=%u b42=%u sid=%u role=%u a0=%llx phase=%u pending=%u hold=%u jobs=%u/%u/%u rows=%u players=%u pgdNo=%u left=%u retire=%u teardown=%u clear=%u managers=%u A=%llx peers=%u shadow=%u members=%u rfB=%llx auth=%llu probe=%u handoff=%u reconnect=%u preflight=%u restore=%u quick=%u flow=%u next=%u flag13=%u loading=%u samples=%u stableMs=%llu secondary=%s",
      reason, now, p.a,p.b,p.id,p.seq,p.self,s.key.world,s.key.actor,s.map,s.days,s.d8,s.dc,s.dd,
      s.b42,s.sid,s.role,s.owner,s.phase,s.pending,s.hold,s.create,s.join,s.leave,s.rows,s.players,
      s.number,unsigned(p.left),unsigned(p.retired),unsigned(p.tornDown),unsigned(p.cleared),
      s.managers,s.master,s.peers,s.shadow,s.members,s.b,s.auth,s.probe,s.handoff,s.reconnect,
      s.preflight,s.restore,s.quick,s.flow,s.next,s.flag13,s.loading,p.samples,
      p.since && now >= p.since ? now-p.since : 0, s.used ? s.secondary : "none");
  if (!std::strcmp(edge,"on")) {
    if (testMode) LogSolo("RF_SOLO edge=on %s",details);
    else LogSolo("RF_SOLO edge=would_on mode=log %s",details);
    Progress(testMode ? "on" : "would_on",reason,p,now);
  } else if (!std::strcmp(edge,"off")) {
    if (testMode) LogSolo("RF_SOLO edge=off %s",details);
    else LogSolo("RF_SOLO edge=would_off mode=log %s",details);
    Progress(testMode ? "off" : "would_off",reason,p,now);
  } else LogSolo("RF_SOLO edge=wait %s",details);
}

void ResetStreak(Proof& p) {
  p.since=p.last=p.cleanSince=p.softStart=0;
  p.samples=0;
  p.remainingLogged=p.bypassed=false;
}

// No external calls while holding lock. Edges invalidate in-flight samples too.
void Stop(const char* reason, bool forget, U epoch = 0, const Sample* observation = nullptr) {
  if (!installed.load()) return;
  PreserveError save;
  AcquireSRWLockExclusive(&lock);
  if (epoch && proof.epoch != epoch) { ReleaseSRWLockExclusive(&lock); return; }
  const bool was = proof.eligible;
  proof.eligible=false;
  proof.nextProgress=0;
  active.store(false,std::memory_order_release);
  const auto old = proof;
  ++revision;
  if (forget) {
    if (proof.seq) rejectedSeq.store(proof.seq);
    proof = {};
    pinned.store(false,std::memory_order_release);
  } else if (proof.epoch) {
    ResetStreak(proof);
    proof.epoch = revision;
  }
  ReleaseSRWLockExclusive(&lock);
  if (was) Report("off",reason,old,observation ? *observation : old.recent,Now());
}

bool Pointer(P p) { return p >= 0x10000 && p < 0x00007ffffff00000ULL && !(p & 7); }
// Volatile loads under the caller's SEH guard. Never coerce an unreadable value
// to a zero count or use VirtualQuery on the game heap.
template<class T> T At(P p, size_t off = 0) {
  return *reinterpret_cast<const volatile T*>(p + off);
}
P Ptr(P p, size_t off = 0) { return At<P>(p,off); }
uint32_t Word(P p, size_t off) { return At<uint32_t>(p,off); }
unsigned Byte(P p, size_t off) { return At<uint8_t>(p,off); }
P Global(P rva) { return Ptr(g_game_base,rva); }
bool GlobalIs(P rva, P p) { return Pointer(p) && Global(rva) == p; }
bool Step(P obj, P getter, uint32_t& current, uint32_t& next) {
  if (!Pointer(obj) || !Pointer(Ptr(obj)) || Ptr(Ptr(obj),0x50) != g_game_base + getter) return false;
  current = Word(obj,0x40);
  next = Word(obj,0x44);
  return next == unknown || next == current;
}

// Group 7, same big-endian bit order and node kinds as SESSION_LOSS_TRACE.
template<class Read> bool Group7(Read read) {
  const P f = Global(0x3c115a8);
  if (!Pointer(f) || Word(f,0x1c) != 1000) return false;
  const P root = Ptr(f,0x38);
  if (!Pointer(root)) return false;
  P node = Ptr(root,8);
  for (unsigned i=0; i<32 && node != root; ++i) {
    if (!Pointer(node) || Byte(node,0x19)) return false;
    const auto group = Word(node,0x20);
    if (group != 7) { node = Ptr(node,group < 7 ? 16 : 0); continue; }
    const auto kind = Word(node,0x28);
    P page{};
    if (kind == 1) {
      const P pool = Ptr(f,0x28);
      const auto stride = Word(f,0x20), index = Word(node,0x30);
      if (!Pointer(pool) || stride < 125 || stride > 65536 || index > 0xfffff) return false;
      page = pool + U(index)*stride;
    } else if (kind == 2) page = Ptr(node,0x30);
    if (page < 0x10000 || page >= 0x00007ffffffff000ULL) return false;
    const auto bit = [page](unsigned id) { return (Byte(page,id/8) >> (7-id%8)) & 1u; };
    read(bit);
    return Global(0x3c115a8)==f && Ptr(f,0x38)==root && Word(node,0x20)==7 && Word(node,0x28)==kind;
  }
  return false;
}

bool Days(uint32_t& days) {
  return Group7([&](auto bit) {
    days = bit(500) | (bit(505)<<1) | (bit(510)<<2) | (bit(512)<<3) | (bit(516)<<4);
  });
}

struct Flags {
  int f7502{-1}, f7503{-1}, f7505{-1}, f7507{-1}, f7508{-1}, f7520{-1}, f7598{-1};
};
Flags ProgressFlags() {
  Flags f;
  __try {
    if (Group7([&](auto bit) {
      f={int(bit(502)),int(bit(503)),int(bit(505)),int(bit(507)),
         int(bit(508)),int(bit(520)),int(bit(598))};
    })) return f;
  } __except(EXCEPTION_EXECUTE_HANDLER) {}
  return {};
}

// Recompute the unmodified event predicate from live fields, also on exit
// paths where Native stopped early or Stop was called between two frames.
// No event dispatch or game function call. Unknown is distinct from false.
int NativeOwn() {
  __try {
    const auto game=Global(kGameManPtrRva), data=Global(kPlayerGameDataManagerGlobalPtrRva);
    const auto ss=Global(kNetModeManagerPtrRva);
    const auto b42=Pointer(game) ? Byte(game,0xb42) : unknown;
    if (b42==1) return 1;
    const auto dc=Pointer(data) ? Byte(data,0xdc) : unknown;
    const auto d8=Pointer(data) ? Byte(data,0xd8) : unknown;
    if (dc==1 && d8==2) return 1;
    const auto role=Pointer(ss) ? Word(ss,12) : unknown;
    if (role==3) {
      const auto party=Global(kPartySessionGlobalPtrRva);
      const auto facade=Pointer(party) ? Ptr(party,0x68) : 0;
      uint32_t step=unknown, next=unknown;
      // B67000 uses the current step, even when a different next step is queued.
      if (Pointer(facade)) Step(Ptr(facade),0xb4ed30,step,next);
      if (step==unknown) return -1;
      if (step>=0xd && step<=0x17) return 1;
    }
    return b42==0 && role!=unknown && dc<=2 && d8<=2 ? 0 : -1;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
int Loading() {
  __try {
    const auto loader=Global(0x3c17eb0);
    if (!Pointer(loader)) return -1;
    const auto load=Ptr(loader,0x10);
    if (!load) return 0;
    return Pointer(load) ? int(Byte(load,0x178)&1) : -1;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void Progress(const char* phase, const char* reason, const Proof& p, U now) {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  ++progressReads;
#endif
  const auto f=ProgressFlags();
  const P map=reinterpret_cast<P>(ReadGameGlobalPtr(kMapFamilyObjectPtrRva));
  const auto raw=Pointer(map) ? ReadU32(reinterpret_cast<void*>(map+0x2c),unknown) : unknown;
  LogSolo("RF_SOLO edge=state mode=%s phase=%s tickMs=%llu B=%016llx mid=%u seq=%llu nativeOwn=%d map=%08x loading=%d title=%u flag7502=%d flag7503=%d flag7505=%d flag7507=%d flag7508=%d flag7520=%d flag7598=%d",
      testMode ? "test" : "log",phase,now,p.b,p.id,p.seq,NativeOwn(),raw,Loading(),
      unsigned(!std::strcmp(reason,"title")),f.f7502,f.f7503,f.f7505,f.f7507,f.f7508,f.f7520,f.f7598);
}

bool Roster(Sample& s) {
  const auto& k = s.key;
  const P set = k.world+0x9a40, slots = Ptr(set,0x18);
  const auto generation = Word(set,8), index = Word(set,12), capacity = Word(set,16);
  if (!Pointer(slots) || !capacity || capacity > 16 || (index!=unknown && index>=capacity)) return false;
  P actors[16]{};
  unsigned count{}, local{};
  for (unsigned i=0; i<capacity; ++i) {
    const P actor = actors[i] = Ptr(slots,i*16);
    if (!actor) continue;
    if (!Pointer(actor) || Ptr(actor)!=g_game_base+0x2c307f8 || !Ptr(actor,8) ||
        Word(actor,8)==unknown) return false;
    ++count;
    local += actor==k.actor;
  }
  for (unsigned i=0; i<capacity; ++i) if (actors[i]!=Ptr(slots,i*16)) return false;
  if (local!=1 || generation!=Word(set,8) || index!=Word(set,12) || capacity!=Word(set,16) ||
      slots!=Ptr(set,0x18)) return false;
  s.players = count;
  return true;
}

bool Records(Sample& s) {
  auto& k = s.key;
  const auto ss=k.session;
  const P first=k.recordBase=Ptr(ss,0x78), end=Ptr(ss,0x80), limit=k.recordLimit=Ptr(ss,0x88);
  if (!Pointer(first) || !Pointer(end) || !Pointer(limit) || end<first || end>limit ||
      limit==first || limit-first>64*kNetPeerRecordSize || (end-first)%kNetPeerRecordSize ||
      (limit-first)%kNetPeerRecordSize) return false;
  // The retained allocation must still be readable even for an empty range.
  (void)Byte(first,0);
  (void)Byte(limit-1,0);
  s.rows = uint32_t((end-first)/kNetPeerRecordSize);
  if (s.role==6 && s.rows>=2) {
    unsigned local{}, owner{};
    for (P r=first; r<end; r+=kNetPeerRecordSize) {
      const auto id=Ptr(r,0x10);
      if (id==s.self && Byte(r,0xe1)==1 && Byte(r,0xe0)==0) ++local;
      if (id==s.owner && Byte(r,0xe0)==1 && Byte(r,0xe1)==0) ++owner;
    }
    s.guestRows = local==1 && owner==1;
  }
  return first==Ptr(ss,0x78) && end==Ptr(ss,0x80) && limit==Ptr(ss,0x88);
}

// A raw area is not a run identifier. Streamed POIs, the gate and the
// Nightlord arenas share the expedition. Null/sentinel maps mean "wait".
bool Field(uint32_t raw) {
  const auto area=raw>>24;
  return area && area!=0xff && area!=10;
}

bool GuestAuthority(const Sample& s, const BhrcNativeExpeditionAuthorityState& a) {
  return a.valid && a.commit_seq && a.commit_seq!=rejectedSeq.load() &&
      a.native_manager && a.local_steam_id && a.local_steam_id==s.self &&
      a.master_lobby_id && a.lobby_id && a.master_lobby_id!=a.lobby_id &&
      s.sid && s.sid==a.manager_id && s.dc==2;
}

const char* Native(Sample& s, const BhrcNativeExpeditionAuthorityState* guest) {
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  ++sampleReads;
#endif
  auto& k=s.key;
  k.session=Global(kNetModeManagerPtrRva);
  k.world=Global(kWorldChrManPtrRva);
  k.data=Global(kPlayerGameDataManagerGlobalPtrRva);
  k.game=Global(kGameManPtrRva);
  k.mapObject=Global(kMapFamilyObjectPtrRva);
  // End-of-run evidence takes priority, including frames with no actor.
  if (Pointer(k.mapObject)) s.map=Word(k.mapObject,0x2c);
  if ((s.map>>24)==10) { s.terminal=true; return "roundtable"; }
  const bool flags=Days(s.days);
  if (flags && (s.days&24)) { s.terminal=true; return "run_ended"; }
  const auto ss=k.session;
  if (!Pointer(ss)) return "session_read";
  s.sid=Word(ss,8); s.role=Word(ss,12); s.phase=Word(ss,16); s.owner=Ptr(ss,0xa0);
  s.pending=Byte(ss,0x1a); s.hold=Byte(ss,0x1c);
  s.create=Word(ss,0x24); s.join=Word(ss,0x28); s.leave=Word(ss,0x2c);
  if (!Pointer(k.world) || !Pointer(k.data) || !Pointer(k.game) ||
      !Pointer(k.mapObject)) return "globals";
  s.d8=Byte(k.data,0xd8); s.dc=Byte(k.data,0xdc); s.dd=Byte(k.data,0xdd);
  s.b42=Byte(k.game,0xb42);
  if (s.d8!=2) return "mode";
  if (!flags) return "flags_unreadable";
  if (!(s.days&7)) return "between_phases";
  if (!Field(s.map)) return "map";
  s.loading=uint32_t(Loading());
  if (s.loading==unknown) return "loader";
  if (s.loading) return "loading";
  // S+0C must be zero for activation, so the native owner arm is then
  // impossible. B42 or current Singleplayer already satisfies OwnWorld.
  if (s.b42>1 || s.dc>2) return "mode_read";
  if (!s.role && (s.b42 || s.dc==1)) return "native_own";
  if (guest && !GuestAuthority(s,*guest)) return "guest_authority";
  k.actor=Ptr(k.world,0x174e8); k.pgd=Ptr(k.data,8);
  const auto controlled=Ptr(k.world,0x174f0);
  if (!Pointer(k.actor) || !Pointer(k.pgd) || (controlled && controlled!=k.actor) ||
      Ptr(k.actor,0x5a0)!=k.pgd) return "local_player";
  k.handle=Ptr(k.actor,8);
  s.number=Word(k.pgd,8);
  if (!Records(s)) return "record_bounds";
  if (!Roster(s)) return "roster_unresolved";
  if (!GlobalIs(kNetModeManagerPtrRva,ss) || !GlobalIs(kWorldChrManPtrRva,k.world) ||
      !GlobalIs(kGameManPtrRva,k.game) || !GlobalIs(kPlayerGameDataManagerGlobalPtrRva,k.data) ||
      !GlobalIs(kMapFamilyObjectPtrRva,k.mapObject) || Ptr(k.world,0x174e8)!=k.actor ||
      Ptr(k.world,0x174f0)!=controlled || Ptr(k.actor,8)!=k.handle || Ptr(k.data,8)!=k.pgd ||
      s.sid!=Word(ss,8) || s.role!=Word(ss,12) || s.owner!=Ptr(ss,0xa0)) return "changed_during_read";
  return nullptr;
}

// Walk the live provider, never the manager saved at departure. A separate
// master manager may survive, but no unknown B, pending manager or old ID.
const char* Registry(Sample& s, const Proof& p, bool guest) {
  const auto ss=s.key.session;
  const P net=Ptr(ss,0x60);
  if (!Pointer(net)) return "provider";
  const auto selector=Byte(net,0x25b);
  if (selector>1) return "provider";
  const P provider=net+(selector ? 0xa68 : 0x920);
  const P array=Ptr(provider,0x18);
  const auto cap=Word(provider,0x20), n=Word(provider,0x24);
  if (!Pointer(Ptr(provider)) || n>cap || cap>64 || (cap && !Pointer(array)) ||
      (!cap && array)) return "registry_bounds";
  s.managers=n;
  unsigned found{}, masters{};
  for (unsigned i=0; i<n; ++i) {
    const P m=Ptr(array,i*8);
    if (!Pointer(m) || Ptr(m)!=g_game_base+kNativeSteamLobbyManagerVtableRva) return "manager_read";
    const auto id=Word(m,0x698), state=Word(m,0x69c);
    const auto room=Ptr(m,0x870);
    if (!id || id==unknown) return "manager_read";
    if (!guest && state==2 && room && room!=p.a && (id!=p.id || room!=p.b || m!=p.manager))
      s.newSession=true;
    if (!room || state!=2) return "manager_busy";
    if (guest && m==p.manager && id==p.id && room==p.b) ++found;
    else if (m!=p.manager && id!=p.id && room==p.a && !masters) ++masters;
    else return "other_manager";
    if (Ptr(array,i*8)!=m || Word(m,0x698)!=id || Ptr(m,0x870)!=room) return "manager_changed";
  }
  if (found!=unsigned(guest) || Ptr(ss,0x60)!=net || Byte(net,0x25b)!=selector ||
      Ptr(provider,0x18)!=array || Word(provider,0x20)!=cap || Word(provider,0x24)!=n)
    return "registry_changed";
  return nullptr;
}

// Capture one RF state at a time. Never hold an RF lock during a native
// read, Steam call or log write. Only positive, live work is a hard veto.
template<class T> T Snapshot(SRWLOCK& l, const T& state) {
  AcquireSRWLockShared(&l);
  const T copy=state;
  ReleaseSRWLockShared(&l);
  return copy;
}
U Serial(volatile LONG64& v) { return U(InterlockedCompareExchange64(&v,0,0)); }
bool Recent(U now,U stamp,U duration) { return stamp && now>=stamp && now-stamp<duration; }
bool Recent32(U now,DWORD stamp,DWORD duration) {
  return stamp && DWORD(now)-stamp<duration;
}

const char* Reconnect(Sample& s, const Proof& p, U now) {
  s.attempt=Serial(g_bhrc_quick_match_attempt_counter);
  s.deferredSeq=Serial(g_bhrc_deferred_reconnect_serial);
  s.authoritySerial=Serial(g_bhrc_native_expedition_authority_counter);
  AcquireSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  const auto auth=g_bhrc_native_expedition_authority;
  const auto candidate=g_bhrc_native_expedition_authority_candidate;
  const auto evidence=g_bhrc_native_expedition_owner_evidence;
  ReleaseSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  s.auth=auth.commit_seq;
  if (auth.valid) {
    if (auth.commit_seq && auth.commit_seq!=p.seq) s.newSession=true;
    return "rf_authority";
  }
  if (auth.native_manager || auth.lobby_id || auth.commit_seq)
    s.Note("inactiveAuthority=%llu/%llx",auth.commit_seq,auth.lobby_id);
  if (s.b && s.b!=p.b) { s.newSession=true; return "new_B"; }
  if (s.b) s.Note("retiredB=%llx",s.b);
  if (candidate.valid) {
    if (candidate.manager_id && candidate.lobby_id &&
        Recent(now,candidate.observed_tick_ms,kBhrcNativeAuthorityCandidateTimeoutMs))
      return "rf_candidate";
    s.Note("candidate=%u/%llx",candidate.manager_id,candidate.lobby_id);
  }
  if (evidence.submit_valid || evidence.join_valid || evidence.d1_valid) {
    if (evidence.manager_id && evidence.lobby_id &&
        Recent(now,evidence.observed_tick_ms,kBhrcNativeAuthorityCandidateTimeoutMs))
      return "rf_join";
    s.Note("joinEvidence=%u/%u/%u",unsigned(evidence.submit_valid),unsigned(evidence.join_valid),
        unsigned(evidence.d1_valid));
  }

  const auto d=Snapshot(g_bhrc_deferred_reconnect_lock,g_bhrc_deferred_reconnect);
  s.reconnect=unsigned(d.stage);
  using D=BhrcDeferredReconnectStage;
  if (d.stage!=D::Idle && d.stage!=D::Failed && d.stage!=D::AuthorityProbeTransferred) {
    DWORD at=d.armed_ms, lifetime=kBhrcMasterJoinTimeoutMs;
    if (d.stage==D::CleanupExited) at=d.cleanup_exited_ms;
    if (d.stage==D::MasterJoinRequested) at=d.master_join_requested_ms;
    if (d.stage==D::AwaitingNativeB) {
      at=d.native_b_wait_started_ms;
      lifetime=kBhrcNativeBOwnerWaitTimeoutMs;
    }
    if (d.serial && Recent32(now,at,lifetime)) return "rf_reconnect";
    s.Note("reconnect=%u/%llu",s.reconnect,d.serial);
  }
  const auto q=Snapshot(g_bhrc_expedition_probe_lock,g_bhrc_expedition_probe);
  s.probe=unsigned(q.stage);
  using E=BhrcExpeditionProbeStage;
  if (q.restoring_player_metadata || (q.stage!=E::Idle && q.stage!=E::OrdinaryLobby &&
      q.stage!=E::Completed && q.stage!=E::Rejected && q.stage!=E::TimedOut)) {
    const bool returning=q.stage==E::HandedOff || q.stage==E::AuthorizedReturning;
    const bool inWindow=Recent32(now,q.armed_ms,returning ?
        DWORD(kBhrcFriendNativeAdmissionLifetimeMs) : kBhrcExpeditionProbeTimeoutMs);
    const bool restoring=!q.full_pgd_restore_finished && !q.full_pgd_restore_expired &&
        !q.full_pgd_restore_join_failed &&
        Recent(now,q.full_pgd_restore_started_tick_ms,kBhrcFullPgdRestoreWindowMs);
    if (q.request_nonce && !q.authority_observer_only && !q.native_attempt_transport_lost &&
        (inWindow || restoring)) return "rf_probe";
    s.Note("probe=%u/%u/metadata%u",s.probe,q.request_nonce,unsigned(q.restoring_player_metadata));
  }
  const auto h=Snapshot(g_bhrc_old_member_handoff_lock,g_bhrc_old_member_handoff);
  s.handoff=unsigned(h.stage);
  using H=BhrcOldMemberHandoffStage;
  if (h.stage!=H::Idle && h.stage!=H::Failed) {
    const bool submitted=h.stage==H::NativeOwnerSubmitted;
    if (h.stage!=H::FailClosedPending && (h.active_nonce || h.observer_nonce) &&
        Recent(now,submitted ? h.stage_tick_ms : h.held_tick_ms,
               submitted ? kBhrcFriendNativeAdmissionLifetimeMs : kBhrcNativeBOwnerWaitTimeoutMs))
      return "rf_handoff";
    s.Note("handoff=%u/%u",s.handoff,h.active_nonce);
  }
  const auto startup=Snapshot(g_bhrc_startup_host_preflight_lock,g_bhrc_startup_host_preflight);
  using F=BhrcStartupHostPreflightStage;
  s.preflight=unsigned(startup.stage);
  if (startup.stage!=F::Idle && startup.stage!=F::NotRunning && startup.stage!=F::TimedOut) {
    if (startup.request_nonce && Recent32(now,startup.native_wait_started_ms,
        kBhrcStartupHostMemberAliveWindowMs)) return "rf_preflight";
    s.Note("preflight=%u",s.preflight);
  }

  AcquireSRWLockShared(&g_bhrc_full_pgd_restore_lock);
  const auto gate=g_bhrc_full_pgd_restore_gate;
  const auto ticket=g_bhrc_full_pgd_restore_ticket;
  ReleaseSRWLockShared(&g_bhrc_full_pgd_restore_lock);
  s.restore=unsigned(gate.stage);
  if (ticket.valid && ticket.applying) return "rf_applying";
  if (ticket.applying) s.Note("inactiveTicketApplying=1");
  if ((gate.valid && gate.stage!=BhrcFullPgdRestoreGateStage::Completed) ||
      ticket.cancel_pending || (ticket.valid && !ticket.final_applied && !ticket.failed)) {
    if (ticket.valid && !ticket.failed && !ticket.final_applied && ticket.request_nonce &&
        Recent(now,ticket.received_tick_ms,kBhrcFullPgdRestoreWindowMs)) return "rf_restore";
    s.Note("restore=%u/ticket%u/cancel%u",s.restore,unsigned(ticket.valid),unsigned(ticket.cancel_pending));
  }
  bool admission=false;
  unsigned held{};
  AcquireSRWLockShared(&g_bhrc_host_admission_lock);
  for (const auto& a:g_bhrc_host_admission_attempts) if (a.valid) {
    ++held;
    if (a.request_nonce && a.steam_id && a.expires_tick_ms>now && a.admitted_tick_ms<=now)
      admission=true;
  }
  ReleaseSRWLockShared(&g_bhrc_host_admission_lock);
  if (admission) return "rf_admission";
  if (held) s.Note("admissions=%u",held);

  const auto match=Snapshot(g_bhrc_quick_match_attempt_lock,g_bhrc_quick_match_attempt);
  if (match.active) {
    if (match.serial && match.serial!=p.guestAttempt &&
        Recent(now,match.started_tick_ms,kBhrcNativeBOwnerWaitTimeoutMs)) return "rf_matching";
    s.Note("quickAttempt=%llu",match.serial);
  }
  // A counter change is an edge, never a permanent busy flag.
  if (s.attempt!=p.attempt || s.deferredSeq!=p.deferredSeq || s.authoritySerial!=p.authoritySerial)
    return "new_attempt";
  return nullptr;
}

void Hints(Sample& s) {
  const auto departure=Snapshot(g_bhrc_host_departure_hold_lock,g_bhrc_host_departure_hold);
  const auto blip=Snapshot(g_bhrc_host_blip_lock,g_bhrc_host_blip);
  if (departure.active || blip.episode || blip.guest_episode || blip.handover_held)
    s.Note("departure=%u/blip%u/guest%u/held%u",unsigned(departure.active),unsigned(blip.episode),
        unsigned(blip.guest_episode),unsigned(blip.handover_held));
  const auto fence=Snapshot(g_bhrc_old_member_matching_fence_lock,g_bhrc_old_member_matching_fence);
  if (fence.valid && fence.kind!=BhrcOldMemberMatchingFenceKind::None)
    s.Note("fence=%u",unsigned(fence.kind));
  const auto pending=Snapshot(g_bhrc_pending_friend_lobby_lock,g_bhrc_pending_friend_lobby);
  const auto finalizer=Snapshot(g_bhrc_quick_match_finalizer_gate_lock,g_bhrc_quick_match_finalizer_gate);
  if (pending.valid || finalizer.held)
    s.Note("pendingFriend=%u/finalizer=%u",unsigned(pending.valid),unsigned(finalizer.held));
  AcquireSRWLockShared(&g_active_nrsc_peer_lock);
  for (auto id:g_active_nrsc_peer_steam_ids) if (id) ++s.shadow;
  ReleaseSRWLockShared(&g_active_nrsc_peer_lock);
  if (s.shadow) s.Note("rfPeers=%u",s.shadow);
}

void Steps(Sample& s,U now) {
  __try {
    const P party=Global(kPartySessionGlobalPtrRva);
    const P facade=Pointer(party) ? Ptr(party,0x68) : 0;
    s.flag13=Pointer(party) ? Byte(party,0x13) : unknown;
    if (!Pointer(facade) || !Step(Ptr(facade),0xb4ed30,s.quick,s.quickNext) ||
        (s.quick!=0x17 && s.quick!=0))
      s.Note("quick=%u/%u",s.quick,s.quickNext);
    if (s.flag13) s.Note("flag13=%u",s.flag13);
  } __except(EXCEPTION_EXECUTE_HANDLER) { s.Note("quick=read_error"); }
  __try {
    const auto stamp=flowAt.load();
    if (!stamp || now<stamp || now-stamp>maxGap ||
        !Step(flowObject.load(),0xde6ff0,s.flow,s.next) || (s.flow!=1 && s.flow!=3))
      s.Note("flow=%u/%u",s.flow,s.next);
  } __except(EXCEPTION_EXECUTE_HANDLER) { s.Note("flow=read_error"); }
  const auto traffic=lastTraffic.load();
  if (traffic && (now<traffic || now-traffic<250)) s.Note("trafficTick=%llu",traffic);
  if (Recent(now,lastTitleRequest.load(),maxGap)) s.Note("titleRequest=1");
}

const char* Peers(Sample& s, const Proof& p, const NrscSteamControlRuntimeState& t) {
  if (!g_nrsc_module) return "module";
  const P ctx=reinterpret_cast<P>(t.member_context ? t.member_context : t.scan_context);
  if (!Pointer(ctx)) return "nrsc_context";
  const P base=ctx-(t.member_context ? 0x88 : 0x78);
  const P state=Ptr(base), v=Ptr(base,8);
  if (!Pointer(state) || Ptr(state,8)!=p.self || Ptr(state,0x120)!=s.master || !Pointer(v))
    return "nrsc_state";
  const auto first=Ptr(v), end=Ptr(v,8);
  if (!Pointer(first) || !Pointer(end) || end<first || end-first>16*8) return "peer_bounds";
  s.peers=0;
  for (auto i=first; i<end; i+=8) {
    const P peer=Ptr(i);
    if (!peer) continue;
    if (!Pointer(peer)) return "peer_read";
    if (Byte(peer,0x128)&1) ++s.peers;
    if (Ptr(i)!=peer) return "peer_changed";
  }
  if (Ptr(base)!=state || Ptr(base,8)!=v || Ptr(state,8)!=p.self || Ptr(state,0x120)!=s.master ||
      Ptr(v)!=first || Ptr(v,8)!=end) return "nrsc_changed";
  return nullptr;
}

void Transport(Sample& s, const Proof& p, const NrscSteamControlRuntimeState& t) {
  const auto bridge=InterlockedCompareExchange(&g_nrsc_bridge_install_state,0,0);
  const auto hooks=InterlockedCompareExchange(&g_bhrc_functional_reconnect_hooks_ready,0,0);
  if (bridge!=2 || hooks!=1) s.Note("bridge=%ld/hooks=%ld",bridge,hooks);
  if (t.local_steam_id!=p.self || (s.master && s.master!=p.a) || t.last_master_lobby_id!=p.a)
    s.Note("nrsc=%llx/lastA=%llx/local=%llx",s.master,t.last_master_lobby_id,t.local_steam_id);
  __try {
    if (auto why=Peers(s,p,t)) s.Note("nrscPeers=%s",why);
    else if (s.peers) s.Note("nrscPeers=%u",s.peers);
  } __except(EXCEPTION_EXECUTE_HANDLER) { s.Note("nrscPeers=read_error"); }
  if (!s.master) return;
  __try {
    const P mm=reinterpret_cast<P>(t.steam_matchmaking);
    if (!Pointer(mm) || !Pointer(Ptr(mm))) { s.Note("steam=no_api"); return; }
    const P table=Ptr(mm);
    const auto count=reinterpret_cast<SteamMatchmakingGetNumLobbyMembersFn>(Ptr(table,0x88));
    const auto member=reinterpret_cast<SteamMatchmakingGetLobbyMemberByIndexFn>(Ptr(table,0x90));
    if (!count || !member) { s.Note("steam=no_api"); return; }
    s.members=uint32_t(count(t.steam_matchmaking,s.master));
    if (s.members!=1) { s.Note("steamMembers=%u",s.members); return; }
    U id{};
    member(t.steam_matchmaking,&id,s.master,0);
    const int again=count(t.steam_matchmaking,s.master);
    if (id!=p.self || again!=1) s.Note("steamSelf=%llx/recount=%d",id,again);
  } __except(EXCEPTION_EXECUTE_HANDLER) { s.Note("steam=read_error"); }
}

void SetTransport(Sample& s, const NrscSteamControlRuntimeState& t) {
  s.master=t.current_master_lobby_id;
  s.aGeneration=t.generation;
  s.self=t.local_steam_id;
  s.b=t.expedition_lobby_id;
}
const char* ReadNative(Sample& s, const BhrcNativeExpeditionAuthorityState* guest=nullptr) {
  __try { return Native(s,guest); }
  __except(EXCEPTION_EXECUTE_HANDLER) { return "native_read"; }
}
const char* ReadRegistry(Sample& s, const Proof& p, bool guest) {
  __try { return Registry(s,p,guest); }
  __except(EXCEPTION_EXECUTE_HANDLER) { return "registry_read"; }
}
const char* Alone(Sample& s, const Proof& p) {
  if (!p.left || !p.retired || !p.tornDown || !p.cleared) return "cleanup_incomplete";
  if (s.sid || s.role || s.owner || s.phase || s.pending || s.hold) return "pending_cleanup";
  if (s.create || s.join || s.leave) return "task";
  if (s.rows) return "records";
  if (s.players!=1 || s.number!=1) return "world_party";
  return ReadRegistry(s,p,false);
}

const char* Guest(Sample& s, Proof& p, const BhrcNativeExpeditionAuthorityState& a) {
  // Use the committed B and the native guest/owner rows, independently
  // of the current A snapshot, Quick/Flow and advisory RF state.
  if (!GuestAuthority(s,a)) return "guest_authority";
  s.master=a.master_lobby_id; s.b=a.lobby_id;
  if (s.role!=6 || !s.owner || s.owner==s.self || !s.guestRows || s.players<2 ||
      s.number<1 || s.number>6) return "guest_roster";
  if (s.pending || s.hold || s.create || s.join || s.leave) return "guest_busy";
  p.key=s.key; p.manager=reinterpret_cast<P>(a.native_manager); p.id=a.manager_id;
  p.seq=a.commit_seq; p.self=s.self; p.a=s.master; p.b=s.b;
  p.guestAttempt=p.attempt=Serial(g_bhrc_quick_match_attempt_counter);
  p.deferredSeq=Serial(g_bhrc_deferred_reconnect_serial);
  p.authoritySerial=Serial(g_bhrc_native_expedition_authority_counter);
  if (auto why=ReadRegistry(s,p,true)) return why;
  p.recent=s;
  return SnapshotNativeExpeditionAuthority().commit_seq==p.seq ? nullptr : "guest_changed";
}

void Timer(const char* phase, const Proof& p, const Sample& s, U now) {
  const auto elapsed=now-p.softStart;
  LogSolo("RF_SOLO edge=soft phase=%s tickMs=%llu B=%016llx mid=%u seq=%llu startMs=%llu elapsedMs=%llu remainingMs=%llu secondary=%s",
      phase,now,p.b,p.id,p.seq,p.softStart,elapsed,elapsed>=secondaryLimitMs ? 0 : secondaryLimitMs-elapsed,
      s.used ? s.secondary : "settling");
}

// A single grace period per uninterrupted hard streak. Neither A traffic,
// changing reasons nor brief clean intervals can move the deadline.
void Publish(const Proof& p, const Sample& s, U now, const char* hard) {
  const char* timer=nullptr;
  bool wait=false;
  AcquireSRWLockExclusive(&lock);
  if (!proof.epoch || proof.epoch!=p.epoch) { ReleaseSRWLockExclusive(&lock); return; }
  auto& a=proof;
  const bool was=a.eligible;
  if (!hard && a.last && (now<a.last || now-a.last>maxGap)) hard="sample_gap";
  if (!hard && a.last && (!(a.key==s.key) ||
      (s.map!=a.recent.map && (!(s.map&0xffffff) || !(a.recent.map&0xffffff)))))
    hard="world_changed";
  if (hard) {
    if (s.authoritySerial || s.attempt || s.deferredSeq) {
      a.attempt=s.attempt;
      a.deferredSeq=s.deferredSeq;
      a.authoritySerial=s.authoritySerial;
    }
    ResetStreak(a);
  } else {
    if (!a.since) { a.since=now; a.key=s.key; }
    if (now!=a.last) ++a.samples;
    a.last=now;
    if (s.used) a.cleanSince=0;
    else if (!a.cleanSince) a.cleanSince=now;
  }
  const bool stable=!hard && now-a.since>=settleMs && a.samples>=8;
  const bool clean=a.cleanSince && now-a.cleanSince>=settleMs;
  if (stable && !clean && !a.bypassed) {
    if (!a.softStart) {
      a.softStart=now;
      timer="start";
    } else if (now-a.softStart>=secondaryLimitMs) {
      a.bypassed=true;
      timer="bypass";
    } else if (!a.remainingLogged && now-a.softStart>=secondaryLimitMs/2) {
      a.remainingLogged=true;
      timer="remaining";
    }
  }
  const bool enable=stable && (clean || a.bypassed);
  a.eligible=enable;
  if (testMode) active.store(enable,std::memory_order_release);
  const bool periodic=enable && was && now>=a.nextProgress;
  if (!enable) a.nextProgress=0;
  else if (!was) a.nextProgress=now+progressIntervalMs;
  else if (periodic) a.nextProgress+=progressIntervalMs;
  if (!enable && !was && now>=a.nextLog) {
    wait=true;
    a.nextLog=now+waitInterval;
  }
  a.recent=s;
  const auto saved=a;
  ReleaseSRWLockExclusive(&lock);
  if (timer) Timer(timer,saved,s,now);
  const char* why=hard ? hard : (s.used ? "secondary" : "stabilizing");
  if (was && !enable) Report("off",why,p,s,now);
  if (!was && enable) Report("on",saved.bypassed ? "soft_timeout" : "stable",saved,s,now);
  if (periodic) Progress("periodic","",saved,now);
  if (wait) Report("wait",why,saved,s,now);
}

using CheckFn=void(__fastcall*)(P);
using BranchFn=bool(__fastcall*)(P,uint8_t);
CheckFn ownCheck{}, multiCheck{};
BranchFn ownBranch{}, multiBranch{};
bool Answer(bool own, uint8_t state) {
  return own ? state==0 : state==0 || state==4;
}
bool Eval(P obj, bool own) {
  __try {
    const auto state=At<uint8_t>(obj,0x28);
    if (state>(own ? 1 : 4)) return false;
    auto& flags=*reinterpret_cast<uint8_t*>(obj+0x18);
    flags=uint8_t((flags&0xfe)|unsigned(Answer(own,state)));
    return true;
  } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void __fastcall Own(P obj) {
  if (!active.load() || !Eval(obj,true)) ownCheck(obj);
}
void __fastcall Multi(P obj) {
  if (!active.load() || !Eval(obj,false)) multiCheck(obj);
}
bool __fastcall OwnNow(P ctx, uint8_t value) {
  if (active.load() && value<=1) return Answer(true,value);
  return ownBranch(ctx,value);
}
bool __fastcall MultiNow(P ctx, uint8_t value) {
  if (active.load() && value<=4) return Answer(false,value);
  return multiBranch(ctx,value);
}

struct Site { P rva; const char* bytes; size_t length; void* hook; void** original; };
#define EC_SITE(r, b, detour, target) {r,b,sizeof(b)-1,reinterpret_cast<void*>(&detour),reinterpret_cast<void**>(&target)}
#define EC_CHECK(r, b) {r,b,sizeof(b)-1,nullptr,nullptr}
const Site sites[] = {
  EC_SITE(0x5a4860,"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89\x74\x24\x18\x57",Own,ownCheck),
  EC_SITE(0x5a4650,"\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x68\x10\x48\x89\x70\x18\x57\x41\x54",OwnNow,ownBranch),
  EC_SITE(0x5a5d00,"\x40\x53\x48\x83\xec\x20\x0f\xb6\x51\x28\x45\x32\xc0\x48\x8b\xd9",Multi,multiCheck),
  EC_SITE(0x5a5ac0,"\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x68\x10\x48\x89\x70\x18\x57\x41\x56",MultiNow,multiBranch),
  EC_CHECK(0xdf2f27,"\xe8\xb4\x32\x00\x00"),
  EC_CHECK(0x591fa4,"\xe8\xa7\x26\x01\x00"),
  EC_CHECK(0x591fec,"\xe8\x5f\x26\x01\x00"),
  EC_CHECK(0x59202d,"\xe8\x1e\x26\x01\x00"),
  EC_CHECK(0x59207a,"\xe8\x41\x3a\x01\x00"),
  EC_CHECK(0x5920b1,"\xe8\x0a\x3a\x01\x00"),
  EC_CHECK(0x5920f2,"\xe8\xc9\x39\x01\x00")
};
#undef EC_SITE
#undef EC_CHECK
P Mismatch(bool includeEvents=true) {
  for (const auto& site:sites) {
    if (!includeEvents && site.rva!=0xdf2f27) continue;
    uint8_t actual[32]{};
    if (!ReadBhrcHookEntryBytes(g_game_base+site.rva,actual,site.length) ||
        std::memcmp(actual,site.bytes,site.length)) return site.rva;
  }
  if (!includeEvents) return 0;
  if (ReadU64(reinterpret_cast<void*>(g_game_base+0x2c24608),0)!=g_game_base+0x5a4860) return 0x2c24608;
  if (ReadU64(reinterpret_cast<void*>(g_game_base+0x2c24788),0)!=g_game_base+0x5a5d00) return 0x2c24788;
  return 0;
}
bool Batch(P& bad, int& status) {
  bad=Mismatch();
  if (bad) return false;
  void* created[4]{};
  unsigned n{};
  for (const auto& site:sites) {
    if (!site.hook) continue;
    bad=site.rva;
    auto target=reinterpret_cast<void*>(g_game_base+bad);
    status=MH_CreateHook(target,site.hook,site.original);
    if (status!=MH_OK) break;
    created[n++]=target;
    status=MH_QueueEnableHook(target);
    if (status!=MH_OK) break;
    bad=0;
  }
  if (!bad && n==4 && !(bad=Mismatch())) {
    status=MH_ApplyQueued();
    if (status==MH_OK) return true;
  }
  while (n) MH_RemoveHook(created[--n]);
  return false;
}

// Run only on RF's startup worker. Report the actual host even on refusal.
void ExeVersion(char (&version)[48]) {
  wchar_t path[32768]{};
  const auto n=GetModuleFileNameW(nullptr,path,_countof(path));
  if (!n || n>=_countof(path)) return;
  DWORD ignored{};
  const DWORD size=GetFileVersionInfoSizeW(path,&ignored);
  if (!size) return;
  void* info=HeapAlloc(GetProcessHeap(),0,size);
  if (!info) return;
  void* root{};
  UINT length{};
  if (GetFileVersionInfoW(path,0,size,info) && VerQueryValueW(info,L"\\",&root,&length) &&
      root && length>=sizeof(VS_FIXEDFILEINFO)) {
    const auto& v=*static_cast<const VS_FIXEDFILEINFO*>(root);
    if (v.dwSignature==VS_FFI_SIGNATURE)
      std::snprintf(version,sizeof(version),"%u.%u.%u.%u",
          unsigned(HIWORD(v.dwFileVersionMS)),unsigned(LOWORD(v.dwFileVersionMS)),
          unsigned(HIWORD(v.dwFileVersionLS)),unsigned(LOWORD(v.dwFileVersionLS)));
  }
  HeapFree(GetProcessHeap(),0,info);
}

bool InstallMode(bool verified, bool requested, P& bad, int& status) {
  if (!verified) return false;
  status=-1;
  if (requested) return Batch(bad,status);
  bad=Mismatch(false);
  return !bad;
}
} // namespace

// The shared observers and game digest gate both modes. In log mode the
// type-4 dispatch is the only extra site needed. Never enter the hook batch.
void FinishInstall(bool verified, const char* result, P bad, int status) {
  static std::atomic_flag attempted{};
  if (attempted.test_and_set()) return;
  PreserveError save;
  char version[48]="unknown";
  ExeVersion(version);
  const bool requested=LocalTest();
  const bool ok=InstallMode(verified,requested,bad,status);
  if (verified) result=ok ? "ready" : "refused";
  testMode=requested;
  LogSolo("RF_SOLO edge=install result=%s mode=%s source=%s switch=ELDENNR_RF_SOLO_LOCAL_TEST eventHooks=%u rva=%llx mh=%d rfBuild=public exeVersion=%s pid=%lu",
      result,requested ? "test" : "log",requested ? "env" : "default",ok && requested ? 4u : 0u,
      bad,status,version,GetCurrentProcessId());
  installed.store(ok,std::memory_order_release);
}
void Cancel(const char* reason) { Stop(reason,true); }
void Pause(const char* reason) {
  if (!installed.load()) return;
  const auto p=Copy();
  if (p.cleared) Stop(reason,false,p.epoch);
}
void Traffic(const char*) {
  if (installed.load()) lastTraffic.store(Now());
}
void TitleRequest() {
  if (installed.load()) lastTitleRequest.store(Now());
}
void Flow(P flow) {
  if (!installed.load()) return;
  flowObject.store(flow);
  flowAt.store(Now());
}
void ExplicitLeave(P m) {
  if (!installed.load()) return;
  const auto p=Copy();
  if (p.epoch && m==p.manager) Stop("explicit_exit",true,p.epoch);
}
void Left(U lobby, void* manager, uint32_t id) {
  if (!installed.load()) return;
  AcquireSRWLockExclusive(&lock);
  if (proof.epoch && proof.b==lobby && proof.manager==reinterpret_cast<P>(manager) && proof.id==id)
    proof.left=true;
  ReleaseSRWLockExclusive(&lock);
}
void Retired(void* manager, U seq) {
  if (!installed.load()) return;
  AcquireSRWLockExclusive(&lock);
  if (proof.epoch && proof.seq==seq && proof.manager==reinterpret_cast<P>(manager)) proof.retired=true;
  ReleaseSRWLockExclusive(&lock);
}
void TornDown(void* manager) {
  if (!installed.load()) return;
  AcquireSRWLockExclusive(&lock);
  if (proof.retired && proof.manager==reinterpret_cast<P>(manager)) proof.tornDown=true;
  ReleaseSRWLockExclusive(&lock);
}
U BeginClear(P ss, P caller) {
  if (!installed.load()) return 0;
  const auto p=Copy();
  if (!p.epoch || p.key.session!=ss) {
    if (caller==0xdf2f2c && ReadU32(reinterpret_cast<void*>(ss+12),0)==6)
      LogSolo("RF_SOLO edge=wait reason=no_guest_proof tickMs=%llu sid=%u role=6",Now(),
          ReadU32(reinterpret_cast<void*>(ss+8),unknown));
    return 0;
  }
  if (p.cleared && ReadU32(reinterpret_cast<void*>(ss+8),unknown)==0) {
    Pause("repeat_clear");
    return 0;
  }
  // DF2F27 is the type-4 dispatch. DF2E9F is a requested leave, not a loss.
  if (!p.cleared && caller==0xdf2f2c && ReadU32(reinterpret_cast<void*>(ss+8),0)==p.id &&
      ReadU32(reinterpret_cast<void*>(ss+12),0)==6 &&
      ReadU32(reinterpret_cast<void*>(ss+0x2c),unknown)==0) return p.epoch;
  Stop("other_clear",true,p.epoch);
  return 0;
}
void EndClear(U token) {
  if (!token) return;
  AcquireSRWLockExclusive(&lock);
  if (proof.epoch==token) proof.cleared=true;
  ReleaseSRWLockExclusive(&lock);
}

// Once pinned, an unchanged live guest only needs the expiry signals. Keep
// the roundtable and victory/defeat checks even if the actor is unloading.
static bool LiveGuest() {
  AcquireSRWLockShared(&lock);
  const bool connected=proof.epoch && !proof.left && !proof.cleared;
  const auto id=proof.id;
  const auto serial=proof.authoritySerial;
  ReleaseSRWLockShared(&lock);
  if (!connected || Serial(g_bhrc_native_expedition_authority_counter)!=serial) return false;
  __try {
    const auto ss=Global(kNetModeManagerPtrRva);
    if (!Pointer(ss) || Word(ss,12)!=6 || Word(ss,8)!=id) return false;
    const auto map=Global(kMapFamilyObjectPtrRva);
    if (Pointer(map) && (Word(map,0x2c)>>24)==10) return false;
    uint32_t days{};
    return !Days(days) || !(days&24);
  } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Keep the large sampling frame out of the normal solo/host update.
static __declspec(noinline) void SampleUpdate() {
  const U now=Now();
  const auto p=Copy();
  Sample s{};
  if (!p.epoch) {
    const auto auth=SnapshotNativeExpeditionAuthority();
    s.self=auth.local_steam_id;
    Proof fresh{};
    const char* missing=ReadNative(s,&auth);
    if (!missing) missing=Guest(s,fresh,auth);
    if (missing) {
      // Once per reason per minute while an actual guest is in the field.
      static thread_local const char* lastReason{};
      static thread_local U due{};
      if (s.role==6 && s.sid && s.d8==2 && Field(s.map) &&
          (now>=due || (lastReason!=missing && now+50000>=due))) {
        lastReason=missing;
        due=now+60000;
        fresh.id=s.sid; fresh.b=s.b; fresh.a=s.master; fresh.self=s.self;
        Report("wait",missing,fresh,s,now);
      }
      return;
    }
    AcquireSRWLockExclusive(&lock);
    if (!proof.epoch && rejectedSeq.load()!=fresh.seq) {
      fresh.epoch=++revision;
      proof=fresh;
      pinned.store(true,std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&lock);
    return;
  }
  s.self=p.self;
  const char* hard=ReadNative(s);
  if (s.terminal) { Stop(hard,true,p.epoch,&s); return; }
  if ((s.sid && s.sid!=p.id) || (p.cleared && (s.sid || s.role)) ||
      (!p.cleared && s.role && s.role!=6)) {
    Stop("new_session",true,p.epoch,&s);
    return;
  }
  if (!p.cleared && !p.left && s.sid==p.id) {
    // A new valid guest commit after successful migration must prove itself.
    if (Serial(g_bhrc_native_expedition_authority_counter)!=p.authoritySerial) {
      const auto a=SnapshotNativeExpeditionAuthority();
      if (a.valid && a.commit_seq!=p.seq) Stop("new_authority",true,p.epoch,&s);
    }
    return;
  }
  if (p.cleared && hard) {
    // A new commit during loading or native OwnWorld still ends this run.
    const auto a=SnapshotNativeExpeditionAuthority();
    const auto t=SnapshotNrscSteamControlState();
    if ((a.valid && a.commit_seq && a.commit_seq!=p.seq) ||
        (t.expedition_lobby_id && t.expedition_lobby_id!=p.b)) {
      s.auth=a.commit_seq;
      SetTransport(s,t);
      Stop("new_session",true,p.epoch,&s);
      return;
    }
  }
  if (!hard) hard=Alone(s,p);
  if (!hard) {
    const auto t=SnapshotNrscSteamControlState();
    SetTransport(s,t);
    Steps(s,now);
    Transport(s,p,t);
    // External callbacks may have run during the Steam read. Sample hard
    // native facts again before publishing, then read the latest RF state.
    Sample check{};
    check.self=p.self;
    hard=ReadNative(check);
    if (!hard) hard=Alone(check,p);
    if (hard || !(s.key==check.key)) {
      if (!hard) hard="world_changed";
      s=check;
    } else {
      const auto latest=SnapshotNrscSteamControlState();
      if (latest.generation!=t.generation || latest.revision!=t.revision)
        s.Note("transportRevision=%llu/%llu",t.revision,latest.revision);
      SetTransport(s,latest);
      if (s.self && s.self!=p.self) {
        Stop("account_changed",true,p.epoch,&s);
        return;
      }
      hard=Reconnect(s,p,now);
      if (!hard) Hints(s);
    }
  }
  if (s.terminal || s.newSession) {
    Stop(hard ? hard : "new_session",true,p.epoch,&s);
    return;
  }
  Publish(p,s,now,hard);
}

void AfterUpdate() {
  if (!installed.load(std::memory_order_acquire)) return;
  PreserveError save;
  if (!pinned.load(std::memory_order_acquire)) {
    const P ss=reinterpret_cast<P>(ReadGameGlobalPtr(kNetModeManagerPtrRva));
    if (!Pointer(ss) || ReadU32(reinterpret_cast<void*>(ss+12),0)!=6) return;
  } else if (LiveGuest()) return;
  SampleUpdate();
}

#ifdef ELDENNR_RF_MAINTENANCE_TESTING
#include "../tests/expedition_solo_checks.inc"
#endif
} // namespace revenantfix::internal::expedition_solo
