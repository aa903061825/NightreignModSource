// NATIVE_SELFTEST only. TickGuard.h with real access violations, and a teammate with a waiting echo who leaves (beta9).
namespace tick_guard_test {
inline std::uint64_t at{}; inline int others{}, tries{}, mode{}; inline void* gone{}; inline UP there{};
inline tick_guard::Step bad{"bad"};
inline void Crash() noexcept(false) {++tries;(void)*static_cast<volatile int*>(gone);}
inline void Tick() {
 const auto now=at;
 if(mode==4)Crash();
 TICK_STEP(bad,if(mode==1)Crash();else if(mode==2){InterlockedExchange(&recipientScope.thread,static_cast<LONG>(GetCurrentThreadId()));Crash();}
  else if(mode==3){AcquireSRWLockExclusive(&echo_release::gate);Crash();});
 ++others;
}
inline void Reset() noexcept {bad=tick_guard::Step{"bad"};tick_guard::whole=tick_guard::Step{"tick"};tick_guard::check=false;tick_guard::stuckAt=0;tick_guard::running=nullptr;faulted=false;ready=true;others=tries=0;}
inline void Run(std::uint64_t t,int m) noexcept {at=t;mode=m;Guarded(t,&Tick);}
inline UP __fastcall Resolved(const void*,const std::uint64_t*) {return there;}
inline bool Faults(echo_release::Ghost& g,UP world,std::uint64_t t) noexcept {
 __try{player_clone::Tick(echo_release::Kit(),g.slot,world,g.owner,true,0,t);return false;}__except(EXCEPTION_EXECUTE_HANDLER){return true;}
}
}
unsigned TickGuardFixtures() {
 using namespace tick_guard_test;unsigned checks=0;
 const auto need=[&](bool ok,const char* what){++checks;if(!ok){printf("TICK_GUARD_FAIL|%s\n",what);fflush(stdout);ExitProcess(91);}};
 const bool wasFaulted=faulted.load(),wasReady=ready.load();
 gone=VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);need(gone!=nullptr,"page");VirtualFree(gone,0,MEM_RELEASE);
 need(!tick_guard::Held(),"locks_free");
 // one module faults: it rests, the rest of the Core goes on, and it comes back
 Reset();Run(1000,1);need(!faulted&&ready&&tries==1&&others==0&&bad.until==1250,"first_fault");
 need(tick_guard::seen.code==EXCEPTION_ACCESS_VIOLATION&&tick_guard::seen.target==reinterpret_cast<UP>(gone)&&tick_guard::In(tick_guard::Self(),tick_guard::seen.at)&&tick_guard::seen.fromN,"fault_place");
 Run(1016,1);Run(1249,1);need(tries==1&&others==2&&!faulted,"others_go_on");
 Run(1250,1);need(tries==2&&bad.until==2250&&!faulted,"second_try");
 Run(2250,0);Run(2266,0);need(others==4&&!faulted&&ready,"back");
 // over and over: longer rests, in the end for good, never the whole Core
 Reset();std::uint64_t t=5000;for(int i=0;i<200000;++i,t+=16)Run(t,1);
 need(!faulted&&ready&&tries==int(tick_guard::StepLimit)&&bad.until==~std::uint64_t{}&&others>199000,"gives_up_on_one");
 // A native grant disables. Repeated faults outside the modules must still recover.
 Reset();Run(1000,2);need(faulted&&!ready&&recipientScope.thread==0,"grant");
 Reset();for(auto tick:{1000ull,1250ull,2250ull,7250ull,12250ull})Run(tick,4);
 Run(72249,4);need(!faulted&&tries==5&&tick_guard::whole.until==72250,"whole_backoff");
 Run(72250,4);need(!faulted&&tries==6&&tick_guard::whole.n==1,"whole_window_reset");
 Run(72500,0);need(!faulted&&ready&&others==1,"whole_recovers");
 Reset();Run(1000,4);need(!faulted&&tick_guard::whole.until==1250,"whole_rests");Run(1100,0);need(others==0,"whole_waits");Run(1250,0);need(others==1,"whole_back");
 // a lock left behind: nothing may touch it again; one that somebody else is just using is waited for
 Reset();Run(1000,3);need(!faulted&&tick_guard::Held()&&!strcmp(tick_guard::Held(),"echo_release::gate"),"lock_seen");
 Run(1300,0);Run(4299,0);need(others==0&&!faulted,"lock_waits");Run(4300,0);need(faulted&&!ready&&others==0,"lock_off");ReleaseSRWLockExclusive(&echo_release::gate);
 Reset();Run(1000,1);AcquireSRWLockShared(&quest::lock);Run(1300,0);need(others==0&&!faulted,"lock_busy");ReleaseSRWLockShared(&quest::lock);Run(1316,0);need(others==1&&!faulted,"lock_back");
 {   // a teammate with a waiting echo leaves; the game has freed him
  const UP was=imageBase;constexpr UP size=0x3C20000;imageBase=reinterpret_cast<UP>(VirtualAlloc(nullptr,size,MEM_RESERVE,PAGE_NOACCESS));need(imageBase!=0,"image");
  const auto put=[&](UP rva,const void* b,std::size_t n){auto* p=reinterpret_cast<U8*>(imageBase+rva);DWORD old{};VirtualAlloc(p,n,MEM_COMMIT,PAGE_EXECUTE_READWRITE);VirtualProtect(p,n,PAGE_EXECUTE_READWRITE,&old);memcpy(p,b,n);FlushInstructionCache(GetCurrentProcess(),p,n);};
  static std::uint64_t world[4]{};const UP w=reinterpret_cast<UP>(world);put(sinner_native::WorldRva,&w,sizeof w);
  const U8 position[]={0x48,0x8B,0x49,0x60,0x48,0x8B,0xC2,0xC3};   // 0x3d0e60 reads [actor+0x60] first; a leaf, generated code has no unwind data
  put(sinner_native::PositionRva,position,sizeof position);
  U8 jump[12]={0x48,0xB8,0,0,0,0,0,0,0,0,0xFF,0xE0};const UP to=reinterpret_cast<UP>(&Resolved);memcpy(jump+2,&to,8);put(sinner_native::ResolverRva,jump,sizeof jump);
  auto& g=echo_release::ghosts[1];const auto keep=g;const UP man=reinterpret_cast<UP>(gone);
  const auto seat=[&]{g=echo_release::Ghost{};g.owner=man;g.handle=0xffffffff11000001ull;g.steam=2;g.rank=1;};
  seat();need(Faults(g,w,90000),"beta9_crash");                                        // what every machine with his echo did
  there=man;seat();echo_release::Leave(w);need(g.owner==man,"still_here");
  echo_release::Keep(g,w,90000);need(g.owner==man,"keep_guarded");                       // freed but still listed: nothing gets out
  there=0;echo_release::Leave(w);need(!g.owner&&!g.slot.actor&&!echo_release::veils[1].chr,"left");
  there=0x5000;seat();echo_release::Leave(w);need(!g.owner,"somebody_else");
  g=keep;there=0;VirtualFree(reinterpret_cast<void*>(imageBase),0,MEM_RELEASE);imageBase=was;
 }
 Reset();faulted=wasFaulted;ready=wasReady;
 printf("TICK_GUARD_PASS|checks=%u|locks=%zu|echo_owner_left\n",checks,std::size(tick_guard::locks));
 return checks;
}
