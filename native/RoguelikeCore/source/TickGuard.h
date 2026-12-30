#pragma once
// . One bad read anywhere in the tick used to switch the whole Core off until the game was restarted: no sinners, no orbs, boss
// health back to one player's, no result (six of fourteen beta9 packages, FB-1bcc05b6 and others: an echo's owner had just left).
// Now the module that faulted rests for a while and everything else goes on. The whole Core still goes off when that is not safe:
// inside a native grant (it could be given twice), or when the faulted module took a lock with it.
namespace tick_guard {
struct Step { const char* name; std::uint64_t until{}, first{}; U32 n{}, all{}; };
struct Seen { U32 code{}, kind{}; UP at{}, target{}; UP from[6]{}; U32 fromN{}; bool grant{}; };
inline constexpr std::uint64_t Rest[]={250,1000,5000,5000,60000};
inline constexpr U32 StepLimit=20; // one module in a session
inline Step* running{}; inline Step whole{"tick"}; inline Seen seen{};
inline bool check{}; inline std::uint64_t stuckAt{}; inline const char* waitingOn{};
struct Range { UP base{},code{},end{}; };
inline Range CodeOf(UP base) noexcept {
 if(!base||Read<std::uint16_t>(base)!=0x5A4D)return {};
 const UP pe=base+Read<U32>(base+0x3C);if(Read<U32>(pe)!=0x4550)return {};
 const UP code=base+Read<U32>(pe+0x2C);return {base,code,code+Read<U32>(pe+0x1C)};
}
inline const Range& Self() noexcept {
 static Range r{};if(!r.base){HMODULE m{};if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&seen),&m))r=CodeOf(reinterpret_cast<UP>(m));}
 return r;
}
inline const Range& Game() noexcept {static Range r{};if(r.base!=imageBase||!r.base)r=CodeOf(imageBase);return r;}
inline bool In(const Range& r,UP a) noexcept {return r.base&&a>=r.code&&a<r.end;}
inline int Put(char* b,std::size_t n,UP a) noexcept {
 if(In(Self(),a))return sprintf_s(b,n,"core+%llX",static_cast<unsigned long long>(a-Self().base));
 if(In(Game(),a))return sprintf_s(b,n,"game+%llX",static_cast<unsigned long long>(a-Game().base));
 return sprintf_s(b,n,"%llX",static_cast<unsigned long long>(a));
}
inline int Filter(const EXCEPTION_POINTERS* p,bool grant) noexcept {
 seen={};seen.grant=grant;const auto* r=p->ExceptionRecord;seen.code=r->ExceptionCode;seen.at=reinterpret_cast<UP>(r->ExceptionAddress);
 if((seen.code==EXCEPTION_ACCESS_VIOLATION||seen.code==EXCEPTION_IN_PAGE_ERROR)&&r->NumberParameters>=2){seen.kind=static_cast<U32>(r->ExceptionInformation[0]);seen.target=r->ExceptionInformation[1];}
 for(U32 i=0;i<256&&seen.fromN<6;++i){const UP v=Read<UP>(p->ContextRecord->Rsp+i*8);if(In(Self(),v)||In(Game(),v))seen.from[seen.fromN++]=v;}
 return EXCEPTION_EXECUTE_HANDLER;
}
// true: the whole Core has to go off.
inline bool Faulted(std::uint64_t t) noexcept {
 Step& s=running?*running:whole;running=nullptr;
 if(!s.n||t-s.first>60000){s.first=t;s.n=0;}
 ++s.n;++s.all;const bool off=seen.grant; // an unlabelled read rests, never disables on count
 const bool last=&s!=&whole&&s.all>=StepLimit;s.until=last?~std::uint64_t{}:t+Rest[(s.n<5?s.n:5)-1];check=true;
 char at[40],from[200]{};(void)Put(at,sizeof at,seen.at);int k=0;
 for(U32 i=0;i<seen.fromN&&k<150;++i){if(i)from[k++]=',';const int w=Put(from+k,sizeof from-k,seen.from[i]);if(w<0)break;k+=w;}
 Log("BRIDGE_EXCEPTION|step=%s|code=%08X|at=%s|kind=%u|target=%llX|from=%s|n=%u|all=%u|grant=%u|rest_ms=%lld",s.name,seen.code,at,seen.kind,static_cast<unsigned long long>(seen.target),from,s.n,s.all,unsigned(seen.grant),
  off||last?-1ll:static_cast<long long>(s.until-t));
 return off;
}
const char* Held() noexcept;   // TickGuardLocks.inc: a lock nobody lets go of, null when all are free
}
#define TICK_STEP(step,...) do{if(now>=(step).until){tick_guard::running=&(step);__VA_ARGS__;tick_guard::running=nullptr;}}while(0)
#define TICK(name,...) do{static tick_guard::Step step_{name};TICK_STEP(step_,__VA_ARGS__);}while(0)
