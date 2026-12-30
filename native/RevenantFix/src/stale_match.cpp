#include "stale_match.hpp"
#include "core.hpp"
#include "reconnect_maintenance.hpp"
#include <MinHook.h>
#include <atomic>

namespace revenantfix::internal {
namespace stale_match {
namespace {
using P = uintptr_t;
constexpr unsigned bad = UINT32_MAX;
constexpr P request = 0x3c21f48;
std::atomic<bool> installed{};
P Q(P p, P n=0) { return p ? ReadU64(reinterpret_cast<void*>(p+n),0) : 0; }
unsigned D(P p,P n) { return p ? ReadU32(reinterpret_cast<void*>(p+n),bad) : bad; }
unsigned B(P p,P n) { return p ? ReadU8(reinterpret_cast<void*>(p+n),255) : 255; }
P Global(P rva) { return Q(g_game_base,rva); }
P Session() { return Global(kNetModeManagerPtrRva); }
P Team() { return Global(kNativeBTeamSessionStatePtrRva); }
P Ctrl() { return Q(Q(Global(kPartySessionGlobalPtrRva),0x68)); }
bool Valid(unsigned id) { return id && id!=bad; }
bool StepInRun(unsigned step) { return step>=12 && step<=23; }
unsigned Step(P c) { return Q(Q(c),0x50)==g_game_base+0xb4ed30 ? D(c,0x40) : bad; }
struct Preserve { DWORD error=GetLastError(); ~Preserve(){SetLastError(error);} };

// Matching, native S updates and the post-update pump run on the game thread.
// No borrowed job, row, packet or UI pointer survives a callback. The sole
// cross-thread input is the Steam member event, copied under a separate lock.
struct Round {
  P ss{}, team{}, req{}, controller{}, manager{};
  uint64_t a{}, b{}, self{}, initiator{}, generation{}, failedAt{}, nextRead{}, absentAt{};
  unsigned aid{}, mid{}, op{}, hash{}, serial{};
  bool host{}, failed{}, requested{}, removed{}, deferredReady{}, deferredStart{};
  uint8_t startArg{};
  const char* last{};
};
thread_local Round round{};
thread_local bool hasGamePump{};
struct Input { uint64_t sender{}, target{}; P manager{}; unsigned hash{}, mid{}, token{}; };
thread_local Input* reading{};
struct Notice { uint64_t b{}, owner{}; unsigned serial{}, flags{}; };
SRWLOCK noticeLock=SRWLOCK_INIT;
Notice notice{};
std::atomic<unsigned> epoch{}, seq{};
struct Attempt { unsigned serial{}; bool first{}; unsigned detail{},traffic{},skips{}; };
thread_local Attempt attempt{};

void StartLog() { attempt={++epoch}; }
void Edge(const char* event, const char* reason, P site=0, bool fail=false, uint64_t target=0,
          unsigned before=bad, unsigned before19=255) {
  if (!g_config.enable_logging) return;
  Preserve keep;
  if (!attempt.serial) StartLog();
  bool first=fail && !attempt.first;
  if (first) attempt.first=true;
  if (!first && attempt.detail>=48) return;
  ++attempt.detail;
  const P ss=Session(),t=Team(),c=Ctrl(),r=Global(request);
  const auto nr=SnapshotNrscSteamControlState();
  // Keep failure and cleanup logs independent from the normal Info burst
  // counter for state changes, especially when several attempts end quickly.
#define MATCH_FIELDS "tickMs=%llu seq=%u attempt=%u round=%u edge=%s reason=%s firstFailure=%u site=%llx self=%016llx A=%016llx aid=%u role=%u B=%016llx target=%016llx initiator=%016llx hash94=%08x mid=%u sid=%u before=%u before19=%u state=%u pending1d=%u create=%u join=%u leave=%u step=%u next=%u cause89=%u cancel64=%u ack65=%u"
  const bool action=!std::strcmp(event,"leave") || !std::strcmp(event,"hold") ||
      !std::strcmp(event,"resume") || !std::strcmp(event,"requested");
  Log(fail ? "RF_MATCH class=failure " MATCH_FIELDS :
      action ? "RF_MATCH class=cleanup " MATCH_FIELDS : "RF_MATCH " MATCH_FIELDS,
    GetTickCount64(),++seq,attempt.serial,round.serial,event,reason,unsigned(first),site,
    nr.local_steam_id,nr.current_master_lobby_id,D(t,0),B(t,0x70),round.b,target,round.initiator,
    round.hash,round.mid,D(ss,8),before,before19,D(ss,12),B(ss,0x1d),D(ss,0x24),D(ss,0x28),
    D(ss,0x2c),Step(c),D(c,0x44),B(Q(c,0xa8),0x89),B(r,0x64),B(r,0x65));
#undef MATCH_FIELDS
}
void Skip(const char* why) {
  if (round.last==why || attempt.skips>=12) return;
  round.last=why;
  ++attempt.skips;
  Edge("skip",why);
}
void Retire(const char* reason) {
  if (!round.serial) return;
  Edge("retire",reason);
  AcquireSRWLockExclusive(&noticeLock);
  if (notice.serial==round.serial) notice={};
  ReleaseSRWLockExclusive(&noticeLock);
  round={};
}
void Fail(const char* why,P caller) {
  Edge("fail",why,caller,true);
  if (round.serial && !round.failed) {
    round.failed=true;
    round.failedAt=GetTickCount64();
    round.nextRead=0;
  }
}
bool TeamRow(P row) {
  const P t=Team(), begin=Q(t,0x30),end=Q(t,0x38);
  return begin && end>begin && end-begin<=64*kNetPeerRecordSize &&
      (end-begin)%kNetPeerRecordSize==0 && row>=begin && row<end && (row-begin)%kNetPeerRecordSize==0;
}
void Packet(const char* way,P row,unsigned msg,const void* data,unsigned len,P caller) {
  if (!g_config.enable_logging || attempt.traffic>=96) return;
  if (!attempt.serial) StartLog();
  ++attempt.traffic;
  const auto nr=SnapshotNrscSteamControlState();
  Log("RF_MATCH_NET tickMs=%llu seq=%u attempt=%u round=%u dir=%s msg=%02x self=%016llx peer=%016llx A=%016llx B=%016llx sid=%u state=%u len=%u hash=%08x ready=%u E3=%u E5=%u caller=%llx",
      GetTickCount64(),++seq,attempt.serial,round.serial,way,msg,nr.local_steam_id,Q(row,0x10),
      nr.current_master_lobby_id,round.b,D(Session(),8),D(Session(),12),len,BhrcFnv1a32(data,len),
      msg==0x96 && len==1 ? B(P(data),0) : 255,B(row,0xe3),B(row,0xe5),caller);
}

bool Hub(P c) {
  const auto step=Step(c);
  if (step>25 || StepInRun(step) || StepInRun(D(c,0x44))) return false;
  const auto loader=Global(0x3c17eb0);
  uint64_t load{};
  if (!loader || !TryReadU64(reinterpret_cast<void*>(loader+0x10),&load) ||
      (load && (B(load,0x178)&1))) return false;
  return D(Global(kMapFamilyObjectPtrRva),0x2c)==0x0a000000 &&
      (ReadBhrcLocalCharacterMap()>>16)==kBhrcRoundtableMapBlock;
}
bool SameParty(const Round& x) {
  if (Session()!=x.ss || Team()!=x.team || Global(request)!=x.req || Ctrl()!=x.controller ||
      !Valid(x.aid) || D(x.team,0)!=x.aid || B(x.team,0x70)!=(x.host?3u:7u)) return false;
  const auto nr=SnapshotNrscSteamControlState();
  if (!x.a || !x.self || !x.initiator || nr.current_master_lobby_id!=x.a || nr.generation!=x.generation ||
      nr.local_steam_id!=x.self || nr.owner_steam_id!=x.initiator) return false;
  const auto live=ReadBhrcNrscOwnershipSnapshot();
  return live.state && live.master_lobby==x.a && live.local_steam_id==x.self &&
      live.owner_steam_id==x.initiator && (x.self==x.initiator)==x.host;
}
bool Protected(const Round& x) {
  using E=BhrcExpeditionProbeStage;
  using Df=BhrcDeferredReconnectStage;
  using H=BhrcOldMemberHandoffStage;
  using F=BhrcStartupHostPreflightStage;
  BhrcOldMemberHandoffState h{};
  BhrcExpeditionProbeAttempt p{};
  if (BhrcOldMemberMatchingFirewallActive(&h,&p) ||
      ShouldHoldAuthorizedExpeditionBLeave(x.b,ReadBhrcNrscOwnershipSnapshot(),nullptr,nullptr)) return true;
  if (h.stage!=H::Idle && h.stage!=H::Failed &&
      (!h.expedition_lobby_id || h.expedition_lobby_id==x.b)) return true;
  if (p.restoring_player_metadata || (p.stage!=E::Idle && p.stage!=E::OrdinaryLobby &&
      p.stage!=E::Completed && p.stage!=E::TimedOut && p.stage!=E::Rejected &&
      (!p.expedition_lobby_id || p.expedition_lobby_id==x.b))) return true;
  const auto d=SnapshotBhrcDeferredReconnectIntent();
  if (d.stage!=Df::Idle && d.stage!=Df::Failed && d.stage!=Df::AuthorityProbeTransferred) return true;
  const auto f=SnapshotBhrcStartupHostPreflight();
  if ((!f.master_lobby_id || f.master_lobby_id==x.a) &&
      (!f.persisted_expedition_lobby_id || f.persisted_expedition_lobby_id==x.b) &&
      (f.stage==F::Pending || f.stage==F::RunningConfirmed || f.stage==F::Promoted ||
       f.stage==F::AuthorizedLatched)) return true;
  bool protect=false;
  AcquireSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  const auto a=g_bhrc_native_expedition_authority;
  ReleaseSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  if (a.valid && x.b && a.lobby_id==x.b && a.manager_id==x.mid) return true;
  AcquireSRWLockShared(&g_bhrc_migrated_master_leave_lease_lock);
  const auto lease=g_bhrc_migrated_master_leave_lease;
  ReleaseSRWLockShared(&g_bhrc_migrated_master_leave_lease_lock);
  if (lease.valid && x.b && lease.expedition_lobby_id==x.b && lease.manager_id==x.mid) return true;
  AcquireSRWLockShared(&g_bhrc_returning_member_retention_lock);
  for (const auto& v:g_bhrc_returning_member_retentions)
    if (v.active && x.b && v.expedition_lobby_id==x.b && v.manager_id==x.mid) protect=true;
  ReleaseSRWLockShared(&g_bhrc_returning_member_retention_lock);
  return protect;
}
P Find(P ss,unsigned mid) {
  if (!Valid(mid)) return 0;
  const auto lookup=ReadBhrcNativeManagerRegistry(reinterpret_cast<void*>(ss),mid);
  const auto m=P(lookup.manager);
  return !lookup.read_fault && m && Q(m)==g_game_base+kNativeSteamLobbyManagerVtableRva &&
      D(m,0x698)==mid ? m : 0;
}
void Arm(bool host,const Input& in) {
  Round x{};
  const auto nr=SnapshotNrscSteamControlState();
  x.ss=Session(); x.team=Team(); x.req=Global(request); x.controller=Ctrl();
  x.aid=D(x.team,0); x.host=host; x.self=nr.local_steam_id; x.a=nr.current_master_lobby_id;
  x.generation=nr.generation;
  x.initiator=host ? x.self : in.sender; x.b=in.target; x.hash=in.hash;
  x.manager=in.manager; x.mid=in.mid; x.op=D(x.ss,host ? 0x24 : 0x28);
  const char* why=!hasGamePump ? "no_main_update" :
      !x.req || !x.ss || !SameParty(x) ? "unbound_team" :
      !Hub(x.controller) ? "not_hub_or_transition" :
      !Valid(x.op) || D(x.ss,12)!=(host ? 1u : 4u) ? "unbound_operation" :
      !host && (!x.b || x.b==x.a || (in.token && in.token!=x.op)) ? "invite_mismatch" : nullptr;
  if (why) {
    Edge("skip",why,0,false,in.target);
    return;
  }
  if (round.serial) Retire("superseded");
  if (!attempt.serial) StartLog();
  x.serial=attempt.serial;
  round=x;
  AcquireSRWLockExclusive(&noticeLock);
  notice={x.b,x.initiator,x.serial,0};
  ReleaseSRWLockExclusive(&noticeLock);
  Edge("arm",host?"create":"invite94");
}

// S+8 is only published at DF2C3D on a successful join. Before that,
// compare S+28 with this submission, never with a cached previous-session B.
enum class Move { Retire, Done, Wait, Native, Leave };
struct Decision { Move action; const char* reason; };
struct Facts {
  unsigned state{}, sid{}, token{}, leave{}, deferred{}, pending{}, managerState{};
  P manager{};
  uint64_t lobby{};
  bool same{}, hub{}, protectedFlow{}, departed{}, present{};
};
Decision Decide(const Round& x,const Facts& f) {
  if (!f.same) return {Move::Retire,"team_changed"};
  if (!f.hub) return {Move::Retire,"selection_load_or_run"};
  if (f.protectedFlow) return {Move::Retire,"reconnect_or_migration"};
  if (f.sid && x.mid && f.sid!=x.mid) return {Move::Retire,"new_mid"};
  if ((f.manager && x.manager && f.manager!=x.manager) ||
      (f.lobby && x.b && f.lobby!=x.b)) return {Move::Retire,"new_B"};
  if (f.state==0 || f.state==2 || f.state==5)
    return !f.sid && !f.leave && !f.token ? Decision{Move::Done,"cleared"} :
        Decision{Move::Wait,"clearing"};
  const bool async=f.state==1 || f.state==4;
  if (async && (x.host!=(f.state==1) || !Valid(x.op) || f.token!=x.op))
    return {Move::Retire,"new_operation"};
  if (!async && f.state!=3 && f.state!=6 && f.state!=7)
    return {Move::Retire,"invalid_state"};
  if (!x.failed) return {Move::Wait,"no_failure"};
  if (x.requested || f.state==7 || f.leave || f.deferred || f.pending)
    return {Move::Native,"native_pending"};
  if (x.host || x.self==x.initiator) return {Move::Wait,"own_B"};
  if (!x.b || x.b==x.a || !x.initiator || !x.self || !Valid(x.mid) || !x.manager ||
      !f.manager || f.lobby!=x.b || (!async && f.sid!=x.mid))
    return {Move::Wait,"await_binding"};
  if (!f.departed) return {Move::Wait,"initiator_present_or_unknown"};
  if (!async && f.managerState!=2) return {Move::Wait,"manager_transition"};
  return {Move::Leave,async?"defer_native":"failed_B"};
}
// B's member list, read strictly: a hole, a duplicate or a count that changes
// while reading makes it unreadable. A list caught mid-change must never read
// as "the initiator is gone": that leaves a room that is still in use.
bool Roster(void* mm,uint64_t lobby,uint64_t self,uint64_t initiator,bool* me,bool* owner) {
  *me=*owner=false;
  const P vt=Q(P(mm));
  const auto count=reinterpret_cast<SteamMatchmakingGetNumLobbyMembersFn>(Q(vt,0x88));
  const auto member=reinterpret_cast<SteamMatchmakingGetLobbyMemberByIndexFn>(Q(vt,0x90));
  if (!lobby || !count || !member) return false;
  uint64_t seen[16]{};
  __try {
    const int n=count(mm,lobby);
    if (n<=0 || n>int(_countof(seen))) return false;
    for (int i=0;i<n;++i) {
      member(mm,&seen[i],lobby,i);
      if (!seen[i]) return false;
      for (int k=0;k<i;++k) if (seen[k]==seen[i]) return false;
      if (seen[i]==self) *me=true;
      if (seen[i]==initiator) *owner=true;
    }
    return count(mm,lobby)==n;
  } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Without a Left for the initiator, one list is not enough: the absence has to
// hold over two reads this far apart.
constexpr uint64_t absenceMs=400;
bool Departed(Round& x,bool& present) {
  AcquireSRWLockShared(&noticeLock);
  const auto n=notice;
  ReleaseSRWLockShared(&noticeLock);
  const bool left=n.serial==x.serial && n.b==x.b && n.owner==x.initiator && (n.flags&0x1e);
  // An empty join roster and a transient GetLobbyOwner change prove nothing.
  // Steam membership is read only after failure, outside any provider callback.
  bool me=false,owner=false;
  auto mm=SnapshotNrscSteamControlState().steam_matchmaking;
  if (!mm) mm=ResolveSteamMatchmakingForProbe("stale_match");
  if (Roster(mm,x.b,x.self,x.initiator,&me,&owner)) {
    present=me && owner && !left && !x.removed;
    if (!me || owner) { x.absentAt=0; return false; }
    const auto now=GetTickCount64();
    if (!x.absentAt) x.absentAt=now;
    return left || x.removed || now-x.absentAt>=absenceMs;
  }
  x.absentAt=0;
  return left && (x.removed || D(x.ss,12)==4);
}
Facts Observe(Round& x,bool pump) {
  Facts f{};
  f.same=SameParty(x);
  if (!f.same) return f;
  f.hub=Hub(x.controller);
  if (!f.hub) return f;
  f.state=D(x.ss,12); f.sid=D(x.ss,8); f.leave=D(x.ss,0x2c);
  f.deferred=B(x.ss,0x1d); f.token=D(x.ss,x.host?0x24:0x28);
  const auto mid=f.sid?f.sid:x.mid;
  f.manager=Find(x.ss,mid);
  if (f.manager) {
    f.lobby=Q(f.manager,0x870);
    f.pending=B(f.manager,0x838);
    f.managerState=D(f.manager,0x69c);
    // Bind once, only to the operation that just completed or to its
    // matching payload. An already bound manager cannot change generation.
    if (!x.mid && f.sid && (x.host || f.lobby==x.b) && (!x.manager || x.manager==f.manager)) {
      x.mid=f.sid; x.manager=f.manager;
    }
    if (x.host && !x.b && x.mid==f.sid && f.lobby!=x.a) x.b=f.lobby;
  }
  if (x.failed || x.deferredReady || x.deferredStart) f.protectedFlow=Protected(x);
  if (pump && x.failed && !x.host && x.b && x.b==f.lobby && x.manager==f.manager &&
      x.mid==mid && !f.protectedFlow && !x.requested && !f.deferred && !f.pending &&
      !f.leave && f.state!=7) f.departed=Departed(x,f.present);
  return f;
}

using ReadyFn=void(__fastcall*)(P,uint8_t);
using SubmitFn=void(__fastcall*)(P,uint8_t);
using LeaveFn=void(__fastcall*)(P,uint8_t);
using AllReadyFn=uint8_t(__fastcall*)(P);
using ResultFn=P(__fastcall*)(P,unsigned,unsigned);
using ReadJobFn=P(__fastcall*)(P,P);
using JoinFn=uint8_t(__fastcall*)(P,uint8_t,P,uint8_t,P);
using CreateFn=uint8_t(__fastcall*)(P,uint8_t);
using SendFn=void(__fastcall*)(P,P,uint8_t,P,unsigned);
using AbortFn=void(__fastcall*)(P);
ReadyFn originalReady{};
SubmitFn originalSubmit{};
ResultFn originalResult{};
ReadJobFn originalReadJob{};
JoinFn originalJoin{};
CreateFn originalCreate{};
SendFn originalSend{};
AbortFn originalAbort{};
LeaveFn leave{};
AllReadyFn allReady{};

// An unresolved hold falls back to the native path: DF0F70 rejects, and the
// failure callback leaves the current B itself. Never worse than no fix.
constexpr uint64_t holdLimitMs=4000, nativeHoldLimitMs=25000;
bool Expired(Move action) {
  return GetTickCount64()-round.failedAt>=(action==Move::Native ? nativeHoldLimitMs : holdLimitMs);
}
// Hold only a real new request. No fabricated readiness and no copied
// descriptor or job. A later unready cancels the deferred input.
bool Hold() {
  if (!round.serial || !round.failed) return false;
  const auto f=Observe(round,false);
  const auto decision=Decide(round,f);
  if (decision.action==Move::Retire) { Retire(decision.reason); return false; }
  if (decision.action==Move::Done) return round.deferredReady || round.deferredStart;
  if (Expired(decision.action)) { Skip("hold_expired"); return false; }
  if (decision.action==Move::Native) return true;
  return !round.host && (f.state==4 || f.state==3 || f.state==6) && round.b &&
      (f.lobby==round.b || (f.state==4 && f.token==round.op));
}
void Complete(bool cleared=true,const char* why=nullptr) {
  const auto x=round;
  Retire(why?why:cleared?"cleared":"initiator_still_member");
  if ((!x.deferredReady && !x.deferredStart) || !SameParty(x) || !Hub(x.controller) ||
      Protected(x) || (cleared && D(x.ss,8)) || D(x.ss,0x2c)) return;
  if (x.deferredReady) {
    Edge("resume","ready");
    originalReady(x.req,1);
  }
  // Ready can itself synchronously start a new task. Never submit twice.
  if (x.deferredStart && !Q(x.req) && !round.serial && SameParty(x) && Hub(x.controller) &&
      (!cleared || !D(x.ss,8)) && (x.startArg || allReady(x.req))) {
    StartLog();
    Edge("resume","submit");
    originalSubmit(x.req,x.startArg);
  }
}
void Pump() {
  if (!round.serial) return;
  const auto now=GetTickCount64();
  if (now<round.nextRead) return;
  // Quick while a retry may be waiting, then slow: each read asks Steam on the
  // game thread, and a failed round can stay open for as long as B does.
  round.nextRead=now+(!round.failed ? 200 : now-round.failedAt<5000 ? 80 : 500);
  const auto f=Observe(round,true);
  const auto d=Decide(round,f);
  switch (d.action) {
    case Move::Retire: Retire(d.reason); return;
    case Move::Done: Complete(); return;
    case Move::Wait:
      if (round.failed) Skip(d.reason);
      // A cancellation with both players positively still in B is not a
      // departed host. Allow time for delayed Left. Unknown never qualifies.
      if ((round.deferredReady || round.deferredStart) &&
          ((f.present && now-round.failedAt>=2000) || Expired(Move::Wait)))
        Complete(false,f.present?"initiator_still_member":"hold_expired");
      return;
    case Move::Native:
      Skip(d.reason);
      // B is still being left (S+1D, S+2C, +838 or state 7): drop the input.
      if ((round.deferredReady || round.deferredStart) && Expired(Move::Native))
        Retire("native_hold_expired");
      return;
    case Move::Leave: break;
  }
  // Re-read S and its registry after the membership query, which can cross a
  // provider boundary. No RF lock, callback or provider iterator spans leave.
  auto latest=Observe(round,false);
  latest.departed=f.departed;
  if (Decide(round,latest).action!=Move::Leave || latest.state!=f.state) {
    Skip("recheck"); return;
  }
  round.requested=true;
  Edge("leave",d.reason,0xdf1180);
  leave(round.ss,0);
  Edge("requested","native",0xdf1180);
}

void __fastcall Ready(P r,uint8_t value) {
  if (installed.load() && r==Global(request)) {
    Preserve keep;
    const auto site=RvaOf(_ReturnAddress());
    if (!value) {
      round.deferredReady=round.deferredStart=false;
      if (site==0xdfb71f) Fail("member_callback",site);
      else if (site==0xdfb9cf) Fail("host_callback",site);
      else if (site==0xb5d0ee) Fail("unregister",site);
    } else if (value==1 && Hold()) {
      if (!round.deferredReady) Edge("hold","ready",site);
      round.deferredReady=true;
      return;
    } else round.deferredReady=false;
  }
  originalReady(r,value);
}
void __fastcall Submit(P r,uint8_t arg) {
  if (installed.load() && r==Global(request) && !Q(r)) {
    Preserve keep;
    const auto site=RvaOf(_ReturnAddress());
    if (Hold()) {
      if (!round.deferredStart) Edge("hold","submit",site);
      round.deferredStart=true; round.startArg=arg;
      return;
    }
    round.deferredStart=false;
    StartLog();
    Edge("submit","native",site);
  }
  originalSubmit(r,arg);
}
void __fastcall Abort(P c) {
  if (installed.load() && round.serial && c==round.controller && c==Ctrl()) {
    Preserve keep;
    const auto site=RvaOf(_ReturnAddress());
    const auto cause=B(Q(c,0xa8),0x89);
    if (StepInRun(Step(c)) || StepInRun(D(c,0x44))) Retire("selection_load_or_run");
    else if (Step(c)<=11 && (Step(c) || site==0xb4ffb1) && cause && cause!=255)
      Fail(site==0xb4ffb1 && cause==9 ? "member_lost_9" : "quick_abort",site);
  }
  originalAbort(c);
}
const char* Branch(P ret) {
  switch (ret) {
    case 0xdfa605: return "cancel64";
    case 0xdfa63a: return "not_all_ready";
    case 0xdfa66d: return "timeout";
    case 0xdfa698: return "no_child";
    case 0xdf8c25: return "parse_or_join";
    case 0xdf8cfa: return "join_state";
    case 0xdf8e54: return "second_invite";
    case 0xdf8f89: return "create_state";
    case 0xdfb8cc: return "host_handoff";
    case 0xdfbb43: return "member_handoff";
    case 0xdfbc54: return "first_invite";
    default: return nullptr;
  }
}
P __fastcall Result(P out,unsigned status,unsigned reason) {
  if (status==3 && installed.load()) {
    const auto site=RvaOf(_ReturnAddress());
    if (const auto why=Branch(site)) Fail(why,site);
  }
  return originalResult(out,status,reason);
}
P __fastcall ReadJob(P job,P out) {
  if (!installed.load()) return originalReadJob(job,out);
  if (Hold()) {
    Skip("wait_before_94");
    return originalResult(out,1,0); // DF8C28, native wait without consuming a packet.
  }
  Input in{};
  auto previous=reading;
  reading=&in;
  const auto result=originalReadJob(job,out);
  reading=previous;
  return result;
}
uint8_t __fastcall Join(P ss,uint8_t mode,P vector,uint8_t flag,P options) {
  if (!installed.load() || ss!=Session()) return originalJoin(ss,mode,vector,flag,options);
  const bool party=reading && RvaOf(_ReturnAddress())==0xdfd895;
  const auto state=D(ss,12),busy=B(ss,0x19);
  const P data=Q(vector);
  const auto b=data && Q(vector,8)==data+8 ? Q(data) : 0;
  if (party) reading->target=b;
  const auto ok=originalJoin(ss,mode,vector,flag,options);
  Preserve keep;
  if (!party) {
    if (!ok) Edge("reject","non_party",0xdf0f70,false,b,state,busy);
    return ok;
  }
  if (ok && b && reading->sender && (!reading->token || reading->target==b)) Arm(false,*reading);
  else if (ok) Edge("skip","unverified_94",0xdf0f70,false,b);
  const bool conflict=state==1 || state==3 || state==4 || state==6;
  Edge(ok?"join":"reject",ok?"accepted":conflict?"state_mask":busy?"busy19":"provider",
       0xdf0f70,!ok,b,state,busy);
  return ok;
}
uint8_t __fastcall Create(P team,uint8_t mode) {
  const bool party=installed.load() && RvaOf(_ReturnAddress())==0xdf8f0f && team==Team();
  const auto result=originalCreate(team,mode);
  if (party) {
    Preserve keep;
    if (result && D(Session(),12)==1) Arm(true,{});
    Edge("create","native",0xdfd050);
  }
  return result;
}
void __fastcall Send(P t,P row,uint8_t msg,P data,unsigned len) {
  if ((msg==0x94 || msg==0x96) && installed.load() && data && len && len<=1024 &&
      t==Team() && TeamRow(row) && !B(row,0xe1)) {
    Preserve keep;
    if (msg==0x94 && round.host) round.hash=BhrcFnv1a32(reinterpret_cast<void*>(data),len);
    Packet("tx",row,msg,reinterpret_cast<void*>(data),len,RvaOf(_ReturnAddress()));
  }
  originalSend(t,row,msg,data,len);
}

struct Site { P rva; const char* bytes; size_t length; void* fn; void** trampoline; };
#define MATCH_SITE(rva,name,b) {rva,b,sizeof(b)-1,reinterpret_cast<void*>(&name),reinterpret_cast<void**>(&original##name)},
#define MATCH_CHECK(rva,b) {rva,b,sizeof(b)-1,nullptr,nullptr},
const Site sites[] = {
#include "stale_match_sites.inc"
};
#undef MATCH_CHECK
#undef MATCH_SITE
P Mismatch() {
  for (const auto& s:sites) {
    uint8_t actual[32]{};
    if (s.length>sizeof(actual) || !ReadBhrcHookEntryBytes(g_game_base+s.rva,actual,s.length) ||
        std::memcmp(actual,s.bytes,s.length)) return s.rva;
  }
  return 0;
}
bool Batch(P& site,int& status) {
  site=Mismatch();
  if (site) return false;
  status=MH_Initialize();
  if (status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED) return false;
  void* created[_countof(sites)]{};
  unsigned n=0;
  for (const auto& s:sites) {
    if (!s.fn) continue;
    site=s.rva;
    auto addr=reinterpret_cast<void*>(g_game_base+site);
    status=MH_CreateHook(addr,s.fn,s.trampoline);
    if (status!=MH_OK) break;
    created[n++]=addr;
    status=MH_QueueEnableHook(addr);
    if (status!=MH_OK) break;
    site=0;
  }
  if (!site && !(site=Mismatch())) {
    leave=reinterpret_cast<LeaveFn>(g_game_base+0xdf1180);
    allReady=reinterpret_cast<AllReadyFn>(g_game_base+0xdf9420);
    status=MH_ApplyQueued();
    if (status==MH_OK) { installed.store(true); return true; }
  }
  while (n) MH_RemoveHook(created[--n]);
  return false;
}
} // namespace

void Install() {
  if (installed.load()) return;
  P site{};
  int status=-1;
  const bool paired=g_native_event_pair_read && g_hooks[115].trampoline &&
      g_hooks[115].target==reinterpret_cast<void*>(g_game_base+kNativeEventPairReadRva);
  const bool ok=paired && Batch(site,status);
  Log("RF_MATCH edge=install result=%s rva=%llx mh=%d active=%u",
      ok?"ready":!paired?"missing_pair_read":status==-1?"signature_mismatch":"batch_failed",
      site,status,unsigned(ok));
}
void Controller(void* controller) {
  if (!round.serial || round.controller!=P(controller)) return;
  Preserve keep;
  const auto step=Step(P(controller));
  if (StepInRun(step) || StepInRun(D(P(controller),0x44))) Retire("selection_load_or_run");
  else if (step==25 && !round.failed && B(Q(P(controller),0xa8),0x89)>0 &&
           B(Q(P(controller),0xa8),0x89)<255) Fail("quick_unregister",0xb5cb30);
}
void AfterUpdate() {
  hasGamePump=true;
  if (!round.serial || !installed.load()) return;
  Preserve keep;
  Pump();
}
void Submitted(P caller,uint64_t lobby,int token,void* manager) {
  if (!reading || caller!=0x258506e || !token || !lobby) return;
  reading->target=lobby;
  reading->token=unsigned(token);
  if (manager && Q(P(manager))==g_game_base+kNativeSteamLobbyManagerVtableRva &&
      Valid(D(P(manager),0x698))) {
    reading->manager=P(manager);
    reading->mid=D(P(manager),0x698);
  }
}
void Receive(void* record,uint8_t msg,const void* data,int len,P site) {
  if (!installed.load() || !data || len<=0 || len>1024 ||
      !((msg==0x94 && site==0xdfe0fd) || (msg==0x96 && site==0xdfe064))) return;
  Preserve keep;
  const P row=P(record);
  if (!TeamRow(row)) return;
  Packet("rx",row,msg,data,len,site);
  if (msg==0x94 && reading) {
    reading->sender=Q(row,0x10);
    reading->hash=BhrcFnv1a32(data,len);
  }
}
void Fanout(void* team,const void* vec) {
  if (!installed.load() || P(team)!=Team() || !g_config.enable_logging) return;
  Preserve keep;
  const P begin=Q(P(vec)),end=Q(P(vec),8);
  if (!begin || end<=begin || end-begin>1024) return;
  if (round.host && !round.b) Observe(round,false);
  const P a=Q(P(team),0x30),e=Q(P(team),0x38);
  if (!TeamRow(a)) return;
  for (auto row=a;row<e;row+=kNetPeerRecordSize)
    if (!B(row,0xe1) && B(row,0xe3))
      Packet("skip_E3",row,0x94,reinterpret_cast<void*>(begin),unsigned(end-begin),0);
}
void MemberEvent(uint64_t lobby,uint64_t peer,uint32_t flags) {
  if (!installed.load() || !lobby || !peer || flags==bad) return;
  AcquireSRWLockExclusive(&noticeLock);
  if (notice.b==lobby && notice.owner==peer) notice.flags=flags;
  ReleaseSRWLockExclusive(&noticeLock);
}
void Removed(unsigned mid,uint64_t peer) {
  if (!round.serial || !Valid(mid) || mid!=D(round.ss,8) || (round.mid && mid!=round.mid) ||
      peer!=round.initiator) return;
  round.removed=true;
  Edge("removed","initiator",0xdf2a20);
}
bool Trace(P ss,P& manager,unsigned mid,uint64_t& lobby,uint64_t& self) {
  if (!round.serial || round.ss!=ss || !Valid(mid) || (round.mid && mid!=round.mid) ||
      (D(ss,8)!=mid && !(round.mid==mid && D(ss,0x28)==round.op && D(ss,12)==4))) return false;
  const P m=manager ? manager : round.manager;
  if (!m || (round.manager && m!=round.manager) || Q(m)!=g_game_base+kNativeSteamLobbyManagerVtableRva ||
      D(m,0x698)!=mid || !Q(m,0x870) || Q(m,0x870)==round.a ||
      (round.b && round.b!=Q(m,0x870))) return false;
  manager=m; lobby=Q(m,0x870); self=round.self;
  return true;
}
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
#include "../tests/stale_match_checks.inc"
#endif
} // namespace stale_match
} // namespace revenantfix::internal
