#include "expedition_solo.hpp"
#include "session_loss_trace.hpp"
#include "pair_relink.hpp"
#include "stale_match.hpp"
#include "core.hpp"
#include <MinHook.h>
#include <wincrypt.h>
#include <atomic>
#include <utility>

namespace revenantfix::internal::session_loss {
namespace {
using Addr = uintptr_t;
constexpr uint32_t unknown = UINT32_MAX;
constexpr uint64_t no64 = UINT64_MAX;
constexpr uint64_t duration = 90000;
constexpr Addr image_size = 0x7c5d600;

// Preserve last-error around diagnostics only. Neither a lock nor an exception
// handler spans a game call. All game data is read via RF's SEH accessors.
struct SaveError {
  DWORD value = GetLastError();
  ~SaveError() { SetLastError(value); }
};
Addr Ptr(Addr p, size_t off = 0) {
  return p ? ReadU64(reinterpret_cast<const void*>(p + off), 0) : 0;
}
uint64_t Q(Addr p, size_t off = 0) {
  return p ? ReadU64(reinterpret_cast<const void*>(p + off), no64) : no64;
}
uint32_t D(Addr p, size_t off) {
  return p ? ReadU32(reinterpret_cast<const void*>(p + off), unknown) : unknown;
}
unsigned Byte(Addr p, size_t off) {
  return p ? ReadU8(reinterpret_cast<const void*>(p + off), 255) : 255;
}
Addr Global(Addr rva) { return Ptr(g_game_base, rva); }
Addr Code(Addr va) { return va - g_game_base < image_size ? va - g_game_base : 0; }
Addr Getter(Addr p) { return Code(Ptr(Ptr(p), 0x50)); }
uint32_t Step(Addr p, Addr getter) {
  return Getter(p) == getter ? D(p, 0x40) : unknown;
}

struct Scope {
  Addr session{}, manager{};
  uint64_t lobby{}, self{};
  uint32_t id{}, epoch{};
  explicit operator bool() const { return epoch != 0; }
};
std::atomic<bool> ready{false};
std::atomic<uint64_t> until{0};
SRWLOCK scope_lock = SRWLOCK_INIT;
Scope current{};
uint32_t epoch_counter{};
bool first_sent{};
std::atomic<unsigned> ordinal{0};

enum class Kind { Exit, Run, Owner, Post, Pop, Migrate, Clear, Quick, Flow, Online, Title, World };
constexpr unsigned limits[] = {32, 24, 48, 48, 64, 32, 24, 48, 48, 32, 16, 64};
std::atomic<unsigned> used[sizeof(limits) / sizeof(*limits)]{};
bool Admit(Kind kind) {
  const auto i = static_cast<unsigned>(kind);
  auto n = used[i].load(std::memory_order_relaxed);
  while (n < limits[i]) {
    if (used[i].compare_exchange_weak(n, n + 1, std::memory_order_relaxed)) return true;
  }
  return false;
}

// A distinct RF format per class also keeps the standard Info burst limiter
// from spending the exit budget on e.g. controller state changes.
#define LOSS_LOG(k, a, fmt, ...) do { \
  if (Admit(Kind::k)) Log("SESSION_LOSS_TRACE tickMs=%llu seq=%u win=%u B=%016llx mid=%u self=%016llx edge=" #k " " fmt, \
      GetTickCount64(), ordinal.fetch_add(1) + 1, (a).epoch, (a).lobby, (a).id, (a).self, __VA_ARGS__); \
} while (false)

bool Active() {
  const auto end = until.load(std::memory_order_acquire);
  if (!end) return false;
  if (GetTickCount64() <= end) return true;
  uint64_t old = end;
  until.compare_exchange_strong(old, 0);
  return false;
}

Scope Window() {
  if (!Active()) return {};
  AcquireSRWLockShared(&scope_lock);
  const auto a = current;
  ReleaseSRWLockShared(&scope_lock);
  // Zero is expected *after* DF62EC. Never inspect a retired manager here.
  const auto ss = Global(kNetModeManagerPtrRva);
  const auto id = D(ss,8);
  if (a.session != ss || (id && id != a.id)) {
    AcquireSRWLockExclusive(&scope_lock);
    if (current.epoch == a.epoch) until.store(0);
    ReleaseSRWLockExclusive(&scope_lock);
    return {};
  }
  return a;
}

Scope Trigger(Addr manager, uint32_t id) {
  if (!g_config.enable_logging || !ready.load() || !id || id == unknown) return {};
  const Addr ss = Global(kNetModeManagerPtrRva);
  if (!ss) return {};
  // A matching operation owns a real B before authority exists (and before
  // the join token becomes S+8). This evidence is read-only, for tracing.
  uint64_t lobby{}, self{};
  Addr bound = manager;
  if (stale_match::Trace(ss,bound,id,lobby,self)) {
    const auto now = GetTickCount64();
    AcquireSRWLockExclusive(&scope_lock);
    if (current.manager != bound || current.session != ss || current.id != id ||
        current.lobby != lobby || current.self != self || now > until.load()) {
      current = {ss,bound,lobby,self,id,++epoch_counter};
      first_sent = false;
    }
    const auto w = current;
    until.store(now+duration);
    ReleaseSRWLockExclusive(&scope_lock);
    return w;
  }
  if (D(ss, 8) != id) return {};
  // Never take a blocking authority lock inside the game's provider lock.
  if (!TryAcquireSRWLockShared(&g_bhrc_native_expedition_authority_lock)) {
    const auto w = Window();
    return w && w.session == ss && w.id == id && (!manager || w.manager == manager) ? w : Scope{};
  }
  const auto b = g_bhrc_native_expedition_authority;
  ReleaseSRWLockShared(&g_bhrc_native_expedition_authority_lock);
  const Addr m = reinterpret_cast<Addr>(b.native_manager);
  if (!b.valid || !b.local_steam_id || !b.master_lobby_id || !b.lobby_id ||
      b.master_lobby_id == b.lobby_id || !m || (manager && manager != m) || b.manager_id != id ||
      Ptr(m) != g_game_base + kNativeSteamLobbyManagerVtableRva || D(m,0x698) != id ||
      Q(m,0x870) != b.lobby_id) {
    // The native leave callback zeroes +870 before type 4 reaches DF2A20.
    if (!manager) {
      const auto w = Window();
      if (w && w.id == id && w.session == ss &&
          (!b.valid || (w.manager == m && w.lobby == b.lobby_id))) return w;
    }
    return {};
  }
  const auto now = GetTickCount64();
  const auto data = Global(kPlayerGameDataManagerGlobalPtrRva);
  const bool multi = Byte(data,0xd8) == 2 && Byte(data,0xdc) == 2;
  const auto start = Ptr(ss, 0x78), end = Ptr(ss, 0x80);
  const bool roster = start && end > start && end - start >= 2 * kNetPeerRecordSize &&
      end - start <= 64 * kNetPeerRecordSize && (end - start) % kNetPeerRecordSize == 0;
  AcquireSRWLockExclusive(&scope_lock);
  const bool same = current.manager == m && current.session == ss && current.id == id &&
      current.lobby == b.lobby_id && current.self == b.local_steam_id && now <= until.load();
  if (!same && !roster && !multi) {
    ReleaseSRWLockExclusive(&scope_lock);
    return {};
  }
  if (!same) {
    current = {ss, m, b.lobby_id, b.local_steam_id, id, ++epoch_counter};
    first_sent = false;
  }
  const auto w = current;
  until.store(now + duration);
  ReleaseSRWLockExclusive(&scope_lock);
  return w;
}

// Mirror 5E7260 -> 60CE40 for just the local 7598 bit. Do not call a game
// accessor from a network callback. A missing group is unknown, not an OFF.
constexpr Addr flag_manager = 0x3c115a8;
unsigned Read7598() {
  constexpr unsigned id = 7598;
  const auto manager = Global(flag_manager);
  const auto width = D(manager,0x1c);
  const auto head = Ptr(manager,0x38);
  if (!head || !width || width == unknown) return unknown;
  const auto group = id / width, bit = id % width;
  auto node = Ptr(head,8);
  for (unsigned depth = 0; depth < 32 && node && node != head; ++depth) {
    if (Byte(node,0x19) != 0) break;
    const auto key = D(node,0x20);
    if (key == unknown) break;
    if (key != group) {
      node = Ptr(node,key < group ? 0x10 : 0);
      continue;
    }
    const auto kind = D(node,0x28);
    Addr page{};
    if (kind == 1) {
      const auto pool = Ptr(manager,0x28);
      const auto stride = D(manager,0x20), index = D(node,0x30);
      if (!pool || index == unknown || !stride || stride == unknown || (bit >> 3) >= stride ||
          index > UINT32_MAX / stride) break;
      page = pool + index * stride;
    } else if (kind == 2) {
      page = Ptr(node,0x30);
    }
    uint8_t byte{};
    if (!page || !TryReadU8(reinterpret_cast<const void*>(page + (bit >> 3)), &byte) ||
        Global(flag_manager) != manager || Ptr(manager,0x38) != head ||
        D(node,0x20) != group || D(node,0x28) != kind) break;
    return (byte >> (7 - (bit & 7))) & 1;
  }
  return unknown;
}

struct World {
  uint32_t sid, role, allow, b41, b42, d8, dc, step, connected, own, flag7598;
  uint64_t owner;
  bool operator==(const World&) const = default;
};
World State(const Scope& a) {
  const auto gm = Global(kGameManPtrRva), data = Global(kPlayerGameDataManagerGlobalPtrRva);
  const auto facade = Ptr(Global(kPartySessionGlobalPtrRva), 0x68);
  const auto ctrl = Ptr(facade);
  World w{D(a.session,8),D(a.session,12),Byte(a.session,0x1e),Byte(gm,0xb41),
          Byte(gm,0xb42),Byte(data,0xd8),Byte(data,0xdc),Step(ctrl,0xb4ed30),
          unknown,unknown,Read7598(),Q(a.session,0xa0)};
  // B67000 = QuickMatch IN_GAME (17h) or B4F600's ten cases (0Dh..16h).
  if (w.step != unknown) w.connected = w.step >= 0xd && w.step <= 0x17;
  if (w.b42 == 1 || (w.role == 3 && w.connected == 1) || (w.d8 == 2 && w.dc == 1))
    w.own = 1;
  else if (!w.b42 && w.role != unknown && (w.role != 3 || w.connected != unknown) &&
           w.d8 != 255 && w.dc != 255) w.own = 0;
  return w;
}

template<class T> struct Changes {
  uint32_t epoch{};
  T last{};
  bool Changed(const Scope& a, const T& sample) {
    if (epoch == a.epoch && sample == last) return false;
    epoch = a.epoch;
    last = sample;
    return true;
  }
};
void ObserveWorld(const Scope& a, const char* at, const World& w) {
  static thread_local Changes<World> history;
  if (history.Changed(a,w)) {
    LOSS_LOG(World, a, "at=%s sid=%u role=%u allow=%u a0=%016llx b41=%u b42=%u d8=%u dc=%u step=%u connected=%u ownEstimate=%u flag7598=%u",
             at,w.sid,w.role,w.allow,w.owner,w.b41,w.b42,w.d8,w.dc,w.step,w.connected,w.own,w.flag7598);
  }
}

// Original pointers are populated by MH_CreateHook before a single batch enable.
#define LOSS_ORIGINAL(name, ret, ...) \
  using name##Fn = ret(__fastcall*)(__VA_ARGS__); \
  name##Fn original##name = nullptr
LOSS_ORIGINAL(Request, uint32_t, Addr, uint64_t, uint32_t);
LOSS_ORIGINAL(Error, void, Addr, uint64_t);
LOSS_ORIGINAL(RunLeave, void, Addr);
LOSS_ORIGINAL(Update, void, Addr, uint64_t);
LOSS_ORIGINAL(SelectOwner, void, Addr, Addr);
LOSS_ORIGINAL(Queue, void, Addr, Addr);
LOSS_ORIGINAL(Pop, Addr, Addr, Addr, uint32_t);
LOSS_ORIGINAL(Migrate, void, Addr, Addr);
LOSS_ORIGINAL(Clear, void, Addr, uint8_t);
LOSS_ORIGINAL(Mode, uint32_t, Addr);
LOSS_ORIGINAL(Flow, void, Addr, Addr);
LOSS_ORIGINAL(Online, void, Addr, Addr);
LOSS_ORIGINAL(Title, void, Addr, Addr);
#undef LOSS_ORIGINAL

struct UpdateTime { Addr manager; uint64_t now; };
thread_local UpdateTime updating{};
// The poll overwrites its stack copy of now with the Steam result. Capture RDX
// at the update boundary instead of reading stale +48 or calling the game clock.
void __fastcall Update(Addr m, uint64_t now) {
  const auto prior = updating;
  updating = {m,now};
  originalUpdate(m,now);
  updating = prior;
}
uint64_t Now(Addr m) { return updating.manager == m ? updating.now : no64; }

Addr Task(Addr m, bool tail) {
  if (!Ptr(m,0x20)) return 0;
  const auto head = Ptr(m,0x18);
  const auto node = Ptr(head,tail ? 8 : 0);
  return node && node != head ? Ptr(node,0x10) : 0;
}
struct Start {
  Scope a{};
  Addr caller{}, via{}, origin{}, last{};
  unsigned state{}, pending{};
  World world{};
};
Start BeginExit(Addr m, Addr caller, Addr stack) {
  SaveError save;
  Start s{};
  s.a = Trigger(m,D(m,0x698));
  if (!s.a) return s;
  s.caller = Code(caller);
  // Only the two verified x64 frames. 2585140: push + 30h locals + CALL;
  // DF1180: push + 20h locals + CALL. These are return RVAs.
  if (s.caller == 0x25851a7 && stack) {
    s.via = Code(Ptr(stack,0x40));
    if (s.via == 0xdf128d) s.origin = Code(Ptr(stack,0x70));
  }
  s.last = Task(m,true);
  s.state = D(m,0x69c);
  s.pending = Byte(m,0x838);
  s.world = State(s.a);
  return s;
}
void EndExit(const Start& s, const char* path, uint64_t reason, uint32_t token) {
  SaveError save;
  const auto& a = s.a;
  const auto m = a.manager;
  const auto tail = Task(m,true);
  const auto task = tail != s.last && Ptr(tail,8) == g_game_base + 0x258fba0 ? tail : 0;
  const auto job_reason = Q(task,0x28);
  const auto handle = Q(task,0x30);
  const bool queued = task && job_reason == reason;
  AcquireSRWLockExclusive(&scope_lock);
  const bool first = queued && a.epoch == current.epoch && !first_sent;
  if (first) first_sent = true;
  ReleaseSRWLockExclusive(&scope_lock);
  LOSS_LOG(Exit,a,"path=%s callerRva=%llx via=%llx origin=%llx reason=%016llx state=%u>%u pending838=%u>%u queued=%u first=%u task=%llx job28=%016llx job30=%016llx token=%u now=%llu stamp828=%llu limit49c=%u flags60=%x block4a4=%u owner=%016llx",
           path,s.caller,s.via,s.origin,reason,s.state,D(m,0x69c),s.pending,Byte(m,0x838),
           unsigned(queued),unsigned(first),task,job_reason,handle,token,Now(m),Q(m,0x828),D(m,0x49c),
           D(m,0x60),Byte(m,0x4a4),Q(m,0x8a0));
  ObserveWorld(a,"exitIn",s.world);
}
uint32_t __fastcall Request(Addr m, uint64_t reason, uint32_t timeout) {
  expedition_solo::ExplicitLeave(m);
  const auto s = BeginExit(m,reinterpret_cast<Addr>(_ReturnAddress()),
                           reinterpret_cast<Addr>(_AddressOfReturnAddress()));
  const auto result = originalRequest(m,reason,timeout);
  if (s.a) EndExit(s,"explicit",reason,result);
  return result;
}
void __fastcall Error(Addr m, uint64_t reason) {
  const auto s = BeginExit(m,reinterpret_cast<Addr>(_ReturnAddress()),0);
  originalError(m,reason);
  if (s.a) EndExit(s,"internal",reason,unknown);
}
void __fastcall RunLeave(Addr m) {
  {
    SaveError save;
    const auto a = Trigger(m,D(m,0x698));
    if (a) {
      const auto job = Task(m,false);
      LOSS_LOG(Run,a,"task=%llx job28=%016llx job30=%016llx pending838=%u state=%u",
               job,Q(job,0x28),Q(job,0x30),Byte(m,0x838),D(m,0x69c));
      ObserveWorld(a,"job",State(a));
    }
  }
  originalRunLeave(m);
}

struct Peer {
  unsigned hit{}, state{unknown}, flag{255};
};
struct Peers {
  Peer cached{}, candidate{};
  uint64_t marked{};
  unsigned markedState{unknown}, count{unknown};
};
Peers Lookup(Addr m, uint64_t cached, uint64_t candidate) {
  Peers p{};
  const auto begin = Q(m,0x7c8), end = Q(m,0x7d0);
  if (begin == no64 || end == no64 || end < begin || (!begin && end) ||
      end - begin > 64 * 8 || (end - begin) % 8) return p;
  for (auto i = begin; i < end; i += 8) {
    const auto r = Ptr(i);
    const auto key = Q(r,0x80);
    if (!key || key == no64) return {};
    const Peer row{1,D(r,0x68),Byte(r,0x150)};
    if (key == cached) p.cached = row;
    if (key == candidate) p.candidate = row;
    if (row.flag == 1) {
      p.marked = key;
      p.markedState = row.state;
    }
  }
  if (Q(m,0x7c8) != begin || Q(m,0x7d0) != end) return {};
  p.count = unsigned((end - begin)/8);
  return p;
}
struct Event {
  uint32_t type;
  uint64_t reason,id;
};
Event EventAt(Addr e) { return {D(e,0),Q(e,8),Q(e,0x10)}; }
bool Posted(Addr tail, Addr prior, const Event& ev) {
  if (!tail || tail == prior) return false;
  const auto out = EventAt(tail);
  return out.type == ev.type && out.id == ev.id && out.reason == ev.reason;
}

void SelectAt(Addr m, Addr id, Addr caller) {
  Scope a{};
  uint64_t owner{}, cached{}, stamp{}, tail{}, member{};
  uint32_t flags = unknown;
  Peers p{};
  {
    SaveError save;
    owner = Q(id);
    cached = Q(m,0x8a0);
    // Only at 2592799: id=&[rsp+30h], member=[rsp+70h], flags=[rbp-80h]
    // with rbp=rsp+100h. A departing member can still be the cached owner.
    if (caller == 0x259279e && updating.manager == m) {
      member = Q(id,0x40);
      flags = D(id,0x50);
    }
    const bool departure = flags != unknown && !(flags & 1u) && (flags & 0x1eu);
    if (owner != no64 && (owner != cached || caller == 0x2592a8b || departure)) {
      a = Trigger(m,D(m,0x698));
      if (a) {
        stamp = Q(m,0x828);
        tail = Ptr(m,0x7b8);
        p = Lookup(m,cached,owner);
      }
    }
  }
  originalSelectOwner(m,id);
  if (!a) return;
  SaveError save;
  const auto next = Lookup(m,cached,owner);
  const bool sent = Posted(Ptr(m,0x7b8),tail,{3,0,owner});
  LOSS_LOG(Owner,a,"callerRva=%llx member=%016llx flags=%x input=%016llx cache=%016llx>%016llx now=%llu stamp828=%llu>%llu limit49c=%u block4a4=%u flags60=%x pending838=%u peers=%u>%u marked=%016llx/%u>%016llx/%u old=%u/%u/%u>%u/%u/%u candidate=%u/%u/%u>%u/%u/%u posted3=%u",
      caller,member,flags,owner,cached,Q(m,0x8a0),Now(m),stamp,Q(m,0x828),D(m,0x49c),Byte(m,0x4a4),D(m,0x60),Byte(m,0x838),
      p.count,next.count,p.marked,p.markedState,next.marked,next.markedState,
      p.cached.hit,p.cached.state,p.cached.flag,next.cached.hit,next.cached.state,next.cached.flag,
      p.candidate.hit,p.candidate.state,p.candidate.flag,next.candidate.hit,next.candidate.state,next.candidate.flag,
      unsigned(sent));
  ObserveWorld(a,"select",State(a));
}
void __fastcall SelectOwner(Addr m, Addr id) {
  SelectAt(m,id,Code(reinterpret_cast<Addr>(_ReturnAddress())));
}
void __fastcall Queue(Addr m, Addr event) {
  Event e{};
  Addr old{};
  {
    SaveError save;
    e = EventAt(event);
    if (e.type == 2 || e.type == 3) old = Ptr(m,0x7b8);
  }
  originalQueue(m,event);
  if (e.type != 2 && e.type != 3) return;
  SaveError save;
  const auto a = Trigger(m,D(m,0x698));
  if (!a) return;
  const auto tail = Ptr(m,0x7b8);
  LOSS_LOG(Post,a,"callerRva=%llx type=%u id=%016llx reason=%016llx linked=%u now=%llu",
      Code(reinterpret_cast<Addr>(_ReturnAddress())),e.type,e.id,e.reason,
      unsigned(Posted(tail,old,e)),Now(m));
  ObserveWorld(a,"post",State(a));
}

thread_local uint32_t batch{};
void OnPop(Addr caller, Addr result, uint32_t id) {
  if (caller != 0xdf2eda && caller != 0xdf3049) return;
  SaveError save;
  if (caller == 0xdf2eda) ++batch;
  const auto type = D(result,0);
  if (type < 2 || type > 4) return;
  if (type == 2) stale_match::Removed(id,Q(result,0x10));
  const auto a = Trigger(0,id);
  if (!a) return;
  const auto e = EventAt(result);
  LOSS_LOG(Pop,a,"callerRva=%llx batch=%u type=%u id=%016llx reason=%016llx",
           caller,batch,e.type,e.id,e.reason);
  ObserveWorld(a,"pop",State(a));
}
Addr __fastcall Pop(Addr provider, Addr out, uint32_t id) {
  const auto result = originalPop(provider,out,id);
  if (ready.load()) OnPop(Code(reinterpret_cast<Addr>(_ReturnAddress())),result,id);
  return result;
}

struct Rows {
  unsigned n{unknown}, match0{255}, match1{255}, self0{255}, self1{255};
};
Rows Records(const Scope& a, uint64_t key) {
  const auto begin = Q(a.session,0x78), end = Q(a.session,0x80);
  if (begin == no64 || end == no64 || end < begin || (!begin && end) ||
      end - begin > 64 * kNetPeerRecordSize || (end - begin) % kNetPeerRecordSize) return {};
  Rows r{};
  for (auto p = begin; p != end; p += kNetPeerRecordSize) {
    const auto id = Q(p,0x10);
    if (id == key) { r.match0 = Byte(p,0xe0); r.match1 = Byte(p,0xe1); }
    if (id == a.self) { r.self0 = Byte(p,0xe0); r.self1 = Byte(p,0xe1); }
  }
  if (begin != Q(a.session,0x78) || end != Q(a.session,0x80)) return {};
  r.n = unsigned((end - begin)/kNetPeerRecordSize);
  return r;
}
void MigrateAt(Addr ss, Addr id, Addr caller) {
  Scope a{};
  World before{};
  Rows prev{};
  uint64_t key{};
  if (caller == 0xdf2f56) {
    SaveError save;
    if (ss == Global(kNetModeManagerPtrRva)) a = Trigger(0,D(ss,8));
    if (a) {
      key = Q(id);
      before = State(a);
      prev = Records(a,key);
    }
  }
  originalMigrate(ss,id);
  if (!a) return;
  SaveError save;
  const auto w = State(a);
  const auto r = Records(a,key);
  ObserveWorld(a,"migrateIn",before);
  LOSS_LOG(Migrate,a,"batch=%u id=%016llx role=%u>%u allow=%u>%u a0=%016llx>%016llx n=%u>%u match=%u/%u>%u/%u local=%u/%u>%u/%u",
      batch,key,before.role,w.role,before.allow,w.allow,before.owner,w.owner,prev.n,r.n,
      prev.match0,prev.match1,r.match0,r.match1,prev.self0,prev.self1,r.self0,r.self1);
  ObserveWorld(a,"migrateOut",w);
}
void __fastcall Migrate(Addr ss, Addr id) {
  MigrateAt(ss,id,Code(reinterpret_cast<Addr>(_ReturnAddress())));
}
void __fastcall Clear(Addr ss, uint8_t arg) {
  Scope a{};
  World before{};
  uint64_t reason{};
  {
    SaveError save;
    a = Window();
    if (a && ss == a.session && D(ss,8) == a.id) {
      before = State(a);
      reason = Q(ss,0x6b8);
    } else a = {};
  }
  const auto token = expedition_solo::BeginClear(ss,Code(reinterpret_cast<Addr>(_ReturnAddress())));
  originalClear(ss,arg);
  expedition_solo::EndClear(token);
  if (!a) return;
  SaveError save;
  const auto w = State(a);
  ObserveWorld(a,"clearIn",before);
  LOSS_LOG(Clear,a,"callerRva=%llx reason6b8=%016llx sid=%u>%u role=%u>%u",
           Code(reinterpret_cast<Addr>(_ReturnAddress())),reason,before.sid,w.sid,before.role,w.role);
  ObserveWorld(a,"clearOut",w);
}

unsigned LossFlag() { return Byte(Global(kPartySessionGlobalPtrRva),0x13); }
struct CheckPoint {
  Addr context;
  unsigned mode, flag;
};
thread_local CheckPoint check{};
uint32_t __fastcall Mode(Addr ctx) {
  const auto value = originalMode(ctx);
  if (Code(reinterpret_cast<Addr>(_ReturnAddress())) == 0xb5ddc8 && Active()) {
    SaveError save;
    check = {ctx,value,LossFlag()};
  }
  return value;
}
struct Quick {
  uint32_t step,mode,before,after,sid;
  Addr getter;
  bool operator==(const Quick&) const = default;
};
void QuickSample(const Scope& a, Addr controller) {
  static thread_local Changes<Quick> history;
  const auto context = Ptr(controller,0xa8);
  const auto ok = context && context == check.context;
  const Quick q{Step(controller,0xb4ed30),ok ? check.mode : unknown,
                ok ? check.flag : 255,LossFlag(),D(a.session,8),Getter(context)};
  if (history.Changed(a,q))
    LOSS_LOG(Quick,a,"step=%u ctxGetter=%llx mode50=%u sid=%u flag13=%u>%u",
             q.step,q.getter,q.mode,q.sid,q.before,q.after);
}

// No periodic roster walks. One world sample per 250 ms per tick thread,
// plus the event boundaries. A sparse pulse distinguishes a stalled step
// from a missing trace. The B5DA90 hook also samples if NetworkFlow goes quiet.
void Pulse(const Scope& a, const char* source) {
  static thread_local uint64_t due{};
  static thread_local uint32_t last{};
  const auto now = GetTickCount64();
  if (a.epoch == last && now < due) return;
  due = now + 250;
  last = a.epoch;
  ObserveWorld(a,source,State(a));
}
struct FlowState {
  unsigned step,next,d0,flag,b41;
  bool operator==(const FlowState&) const = default;
};
void __fastcall Flow(Addr flow, Addr delta) {
  originalFlow(flow,delta);
  expedition_solo::Flow(flow);
  if (!Active()) return;
  SaveError save;
  const auto a = Window();
  if (!a) return;
  static thread_local Changes<FlowState> history;
  static thread_local uint64_t next_report{};
  const FlowState f{Step(flow,0xde6ff0),D(flow,0x44),Byte(flow,0xd0),LossFlag(),
                    Byte(Global(kGameManPtrRva),0xb41)};
  const auto now = GetTickCount64();
  if (history.Changed(a,f) || now >= next_report) {
    next_report = now + 15000;
    LOSS_LOG(Flow,a,"step=%u next=%u d0=%u flag13=%u b41=%u",f.step,f.next,f.d0,f.flag,f.b41);
  }
  Pulse(a,"flow");
}
struct ReadPoint {
  unsigned b41,flag,after,next,d0;
  uint64_t flags;
  bool operator==(const ReadPoint&) const = default;
};
void __fastcall Online(Addr flow, Addr delta) {
  unsigned b41{},flag{};
  uint64_t flags{};
  const bool watch = Active();
  if (watch) {
    SaveError save;
    b41 = Byte(Global(kGameManPtrRva),0xb41);
    flags = Q(Global(kPartySessionGlobalPtrRva),0xd);
    flag = unsigned((flags >> 48) & 255);
  }
  originalOnline(flow,delta);
  if (!watch) return;
  SaveError save;
  const auto a = Window();
  if (!a) return;
  static thread_local Changes<ReadPoint> history;
  const ReadPoint p{b41,flag,LossFlag(),D(flow,0x44),Byte(flow,0xd0),flags};
  if (history.Changed(a,p)) {
    // Raw prerequisites of DECAC0. No extra virtual calls or service queries.
    LOSS_LOG(Online,a,"b41=%u flag13=%u>%u next=%u d0=%u raw114=%u flags0d=%016llx service=%u/%u/%u",
             b41,flag,p.after,p.next,p.d0,D(flow,0x114),flags,
             D(Global(0x3c21e50),0x70),D(Global(0x3c21638),0x28),D(a.session,0x58));
  }
}

struct BusyState {
  unsigned b41, title, offline, next;
};
BusyState Busy(Addr dialog) {
  return {Byte(Global(kGameManPtrRva),0xb41),Step(dialog,0x5f6eb0),
          Step(dialog + 0xf0,0x5f6ea0),D(dialog,0x44)};
}
const char* Gate(const BusyState& b) {
  if (!b.b41) return "b41_off";
  if (b.b41 != 1 || b.title == unknown) return "unknown";
  if (b.title) return "title_busy";
  if (b.offline == unknown) return "unknown";
  return b.offline ? "offline_busy" : "open";
}
void __fastcall Title(Addr dialog, Addr text) {
  Scope a{};
  BusyState before{};
  {
    SaveError save;
    a = Window();
    if (a) before = Busy(dialog);
  }
  expedition_solo::TitleRequest();
  originalTitle(dialog,text);
  if (!a) return;
  SaveError save;
  const auto after = Busy(dialog);
  LOSS_LOG(Title,a,"callerRva=%llx b41=%u titleStep=%u>%u offlineStep=%u>%u next=%u>%u gateEstimate=%s",
           Code(reinterpret_cast<Addr>(_ReturnAddress())),before.b41,before.title,after.title,
           before.offline,after.offline,before.next,after.next,Gate(before));
}

struct Site {
  Addr rva;
  const char* bytes;
  size_t size;
  void* observer;
  void** original;
};
#define LOSS_SITE(rva,name,bytes) {rva,bytes,sizeof(bytes)-1,reinterpret_cast<void*>(&name),reinterpret_cast<void**>(&original##name)},
#define LOSS_CHECK(rva,bytes) {rva,bytes,sizeof(bytes)-1,nullptr,nullptr},
const Site sites[] = {
#include "session_loss_sites.inc"
};
#undef LOSS_SITE
#undef LOSS_CHECK
constexpr size_t site_count = sizeof(sites)/sizeof(*sites);

// Core's RewardEligibilityFlagHook owns the getter. This is a read-only
// layout check for the 7598 mirror, never an observer site. Accept only
// Core's exact seven-byte detour with intact continuation and saved prefix.
// No call through the detour, no relocation and no patch at this address.
bool CoreFlagGetter(const Site& s, const uint8_t* live) {
  if (s.observer || s.rva!=0x60ce40 || s.size!=32 ||
      live[0]!=0x90 || live[1]!=0x90 || live[2]!=0xe9 ||
      std::memcmp(live+7,s.bytes+7,s.size-7)) return false;
  int32_t rel{};
  std::memcpy(&rel,live+3,sizeof rel);
  const Addr resume=g_game_base+s.rva+7, relay=resume+rel;
  constexpr uint8_t indirect[]={0xff,0x25,0,0,0,0};
  uint8_t jump[14]{}, saved[21]{};
  if (relay<0x100 || !ReadBhrcHookEntryBytes(relay,jump,sizeof jump) ||
      !ReadBhrcHookEntryBytes(relay-0x100,saved,sizeof saved) ||
      std::memcmp(jump,indirect,sizeof indirect) ||
      std::memcmp(saved,s.bytes,7) ||
      std::memcmp(saved+7,indirect,sizeof indirect) ||
      std::memcmp(saved+13,&resume,sizeof resume)) return false;
  Addr callback{};
  std::memcpy(&callback,jump+6,sizeof callback);
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
  const auto core=GetModuleHandleW(nullptr); // fixture::Prepare in the test executable
#else
  const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");
#endif
  MEMORY_BASIC_INFORMATION mbi{};
  if (!core || !VirtualQuery(reinterpret_cast<void*>(callback),&mbi,sizeof mbi) ||
      mbi.AllocationBase!=core || mbi.State!=MEM_COMMIT || mbi.Type!=MEM_IMAGE ||
      (mbi.Protect&PAGE_GUARD)) return false;
  const DWORD prot=mbi.Protect&0xff;
  return prot==PAGE_EXECUTE_READ || prot==PAGE_EXECUTE || prot==PAGE_EXECUTE_WRITECOPY ||
         prot==PAGE_EXECUTE_READWRITE;
}

Addr Mismatch() {
  for (const auto& s : sites) {
    uint8_t bytes[32]{};
    const bool read=ReadBhrcHookEntryBytes(g_game_base+s.rva,bytes,s.size);
    if (read && !std::memcmp(bytes,s.bytes,s.size)) continue;
    const bool core=read && CoreFlagGetter(s,bytes);
    Log("SESSION_LOSS_GUARD rva=%llx read=%u observer=%u prefix=%02x%02x%02x coreGetter=%u",
        s.rva,unsigned(read),unsigned(!!s.observer),unsigned(bytes[0]),unsigned(bytes[1]),
        unsigned(bytes[2]),unsigned(core));
    if (!core) return s.rva;
  }
  return 0;
}
bool CorrectImage() {
  constexpr uint8_t expected[] = {
    0x95,0x45,0xe8,0x73,0x29,0x19,0xbb,0x6a,0x63,0x90,0x4c,0xb7,0x32,0x23,0x64,0x1b,
    0x3c,0x4f,0x9a,0x67,0x86,0x9b,0xe5,0x72,0x26,0x12,0xac,0xca,0x41,0x3e,0x8b,0x3a};
  wchar_t path[32768]{};
  const DWORD n = GetModuleFileNameW(nullptr,path,32768);
  if (!n || n >= 32768 || g_game_base != reinterpret_cast<Addr>(GetModuleHandleW(nullptr))) return false;
  const auto leaf = wcsrchr(path,L'\\');
  const auto nt = g_game_base + D(g_game_base,0x3c);
  if (!leaf || _wcsicmp(leaf+1,L"nightreign.exe") || D(nt,0) != IMAGE_NT_SIGNATURE ||
      D(nt,8) != 0x69e0dc2a || D(nt,24+56) != image_size) return false;
  const auto file = CreateFileW(path,GENERIC_READ,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  HCRYPTPROV provider{};
  HCRYPTHASH hash{};
  bool ok = CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT | CRYPT_SILENT) &&
            CryptCreateHash(provider,CALG_SHA_256,0,0,&hash);
  BYTE chunk[65536], digest[32];
  DWORD length = sizeof(digest), read{};
  while (ok) {
    ok = ReadFile(file,chunk,sizeof(chunk),&read,nullptr) != FALSE;
    if (!ok || !read) break;
    ok = CryptHashData(hash,chunk,read,0) != FALSE;
  }
  ok = ok && CryptGetHashParam(hash,HP_HASHVAL,digest,&length,0) &&
       length == sizeof(expected) && !std::memcmp(digest,expected,length);
  if (hash) CryptDestroyHash(hash);
  if (provider) CryptReleaseContext(provider,0);
  CloseHandle(file);
  return ok;
}

// The two existing RF controller hooks preflight their own original prologues.
// Require their installed slots as well as our unmodified call-site contexts.
bool ExistingControllerHooks() {
  return g_hooks[104].target == reinterpret_cast<void*>(g_game_base+0xb5da90) &&
      g_hooks[104].trampoline && g_hooks[106].target == reinterpret_cast<void*>(g_game_base+0xb4f6a0) &&
      g_hooks[106].trampoline;
}
bool InstallBatch(Addr& bad, int& status) {
  bad = Mismatch();
  if (bad) return false;
  status = MH_Initialize();
  if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) return false;
  void* created[site_count]{};
  size_t count = 0;
  for (const auto& site : sites) {
    if (!site.observer) continue;
    if (!g_config.enable_logging && site.rva != 0xdf61e0 && site.rva != 0x258dbd0 &&
        site.rva != 0xde8c00 && site.rva != 0x614540) continue;
    bad = site.rva;
    void* target = reinterpret_cast<void*>(g_game_base + bad);
    status = MH_CreateHook(target,site.observer,site.original);
    if (status != MH_OK) break;
    created[count++] = target;
    status = MH_QueueEnableHook(target);
    if (status != MH_OK) break;
    bad = 0;
  }
  if (!bad) {
    bad = Mismatch();
    if (!bad) {
      status = MH_ApplyQueued();
      if (status == MH_OK) {
        ready.store(true);
        return true;
      }
    }
  }
  // Only this group's entries. Never uninitialize the shared UI guard.
  while (count) MH_RemoveHook(created[--count]);
  return false;
}

} // namespace

void Install() {
  if (ready.load()) return;
  SaveError save;
  Addr bad = 0;
  int status = -1;
  const char* result = "refused_image";
  const bool correct_image = CorrectImage();
  pair_relink::Install(correct_image); // Independent of optional diagnostic sites.
  if (correct_image) InstallRejoinNumberHook();
  if (correct_image) {
    stale_match::Install();
    if (!ExistingControllerHooks()) result = "missing_controller_hooks";
    else if (InstallBatch(bad,status)) result = "ready";
    else result = status == -1 ? "signature_mismatch" : "batch_failed";
  }
  expedition_solo::FinishInstall(ready.load(),result,bad,status);
  Log("SESSION_LOSS_TRACE tickMs=%llu edge=install result=%s rva=%llx mh=%d active=%u",
      GetTickCount64(),result,bad,status,unsigned(ready.load()));
}

void Controller(void* controller) {
  if (!Active()) return;
  check = {};
  SaveError save;
  const auto a = Window();
  if (a && controller) Pulse(a,"controller");
}
void AfterLossCheck(void* controller, const void* caller) {
  if (!Active() || Code(reinterpret_cast<Addr>(caller)) != 0xb5de80) return;
  SaveError save;
  const auto a = Window();
  if (a) QuickSample(a,reinterpret_cast<Addr>(controller));
  check = {};
}
#ifdef ELDENNR_RF_MAINTENANCE_TESTING
#include "../tests/session_loss_checks.inc"
#endif
} // namespace revenantfix::internal::session_loss

