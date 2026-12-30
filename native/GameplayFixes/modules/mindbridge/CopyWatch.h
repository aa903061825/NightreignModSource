#pragma once
// What each player copy on this machine holds, watched in memory only . A teammate's Executor whose drawn
// blade flickers makes his idle animation change category every frame, nests blend upon blend and crashes the game
// (deactivateNode +0x15a5c38). A light dump shows the blends, not what flickered. HKS asks env 1112 once a frame per
// copy; that is the clock here. Nothing is written until one copy changes kBurst times within a second, which no
// player can do by hand; then one line carries the last changes with their times.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
namespace copy_watch {
constexpr int kBlade=707060;
constexpr unsigned kSlots=16,kRing=16,kBurst=10,kLines=40;
constexpr ULONGLONG kWindowMs=1000,kQuietMs=5000,kSeenMs=10000;
struct Look {int grip=-1,left=0,right=0;bool blade=false;bool operator==(const Look&)const=default;};
struct Change {ULONGLONG at=0;Look look{};};
struct Copy {
 std::atomic<std::uintptr_t> actor{0};ULONGLONG seen=0,bladeSeen=0,written=0;unsigned count=0,skip=0;Look last{};Change ring[kRing]{};
};
inline Copy copies[kSlots]{};inline std::atomic<unsigned> lines{0};
// Direct reads; the caller holds the exception guard.
template<class T> inline T At(std::uintptr_t p) noexcept(false) {return *reinterpret_cast<const T*>(p);}
inline bool HasBlade(std::uintptr_t actor){
 const auto list=At<std::uintptr_t>(actor+0x190);if(!list)return false;
 auto node=At<std::uintptr_t>(list+8);
 for(unsigned n=0;node&&n<1024;++n,node=At<std::uintptr_t>(node+0x38))if(At<int>(node+8)==kBlade&&!(At<unsigned>(node+0x68)&0x80000000u))return true;
 return false;
}
inline Copy* Find(std::uintptr_t actor,ULONGLONG now) noexcept {
 Copy* oldest=&copies[0];
 for(auto& c:copies){if(c.actor.load(std::memory_order_acquire)==actor)return &c;if(c.seen<oldest->seen)oldest=&c;}
 auto was=oldest->actor.load(std::memory_order_relaxed);
 if(was&&now-oldest->seen<kWindowMs)return nullptr; // more live copies than slots
 if(!oldest->actor.compare_exchange_strong(was,actor,std::memory_order_acq_rel))return nullptr;
 oldest->seen=now;oldest->bladeSeen=oldest->written=0;oldest->count=oldest->skip=0;oldest->last={};
 for(auto& r:oldest->ring)r={};return oldest;
}
// true: line holds a burst to be logged.
inline bool Note(Copy& c,const Look& look,ULONGLONG now,char* line,std::size_t size) noexcept {
 c.seen=now;if(look==c.last)return false;
 c.last=look;c.ring[c.count++%kRing]={now,look};
 if(c.count<=kBurst||now-c.ring[(c.count-1-kBurst)%kRing].at>kWindowMs||(c.written&&now-c.written<kQuietMs)||lines.load(std::memory_order_relaxed)>=kLines)return false;
 c.written=now;lines.fetch_add(1,std::memory_order_relaxed);
 int n=sprintf_s(line,size,"COPY_FLICKER|actor=%llx|changes=%u|newest_first=ms:blade,grip,right,left",static_cast<unsigned long long>(c.actor.load()),c.count);
 const unsigned shown=c.count<kRing?c.count:kRing;
 for(unsigned i=0;i<shown&&n>0&&static_cast<std::size_t>(n)+64<size;++i){const auto& r=c.ring[(c.count-1-i)%kRing];
  n+=sprintf_s(line+n,size-static_cast<std::size_t>(n),"|%llu:%d,%d,%d,%d",now-r.at,r.look.blade?1:0,r.look.grip,r.look.right,r.look.left);}
 return true;
}
// Once a frame per copy. The effect list is walked every frame only for a copy that had the blade out lately; any other
// copy is looked at twice a second, so heroes who never draw one cost a few reads.
inline bool Watch(std::uintptr_t actor,ULONGLONG now,char* line,std::size_t size) noexcept {
 __try{
  if(actor<0x10000)return false;
  const auto eq=At<std::uintptr_t>(actor+0x670);if(!eq)return false;
  Copy* c=Find(actor,now);if(!c)return false;
  Look look;look.grip=At<int>(eq);
  const int l=At<int>(eq+4),r=At<int>(eq+8);
  if(l>=0&&l<3)look.left=At<int>(eq+0x9c+8u*static_cast<unsigned>(l));
  if(r>=0&&r<3)look.right=At<int>(eq+0xa0+8u*static_cast<unsigned>(r));
  if((c->bladeSeen&&now-c->bladeSeen<kSeenMs)||c->skip++%30==0){look.blade=HasBlade(actor);if(look.blade)c->bladeSeen=now;}
  return Note(*c,look,now,line,size);
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
} // namespace copy_watch
