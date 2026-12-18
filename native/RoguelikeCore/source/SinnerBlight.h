#pragma once
#include <cmath>
//罪人骤死抗性: every loaded sinner
// (NpcParam 600030000..600039999: field vanilla sinners and 仇家上门 alike) gets a deathblight threshold of
// clamp(max HP / 10, 200, 999) (floor 350 -> 126:, divisor
//5 -> 10:  after 深渊 20 sinners came out at ~1900..6500 HP, more in co-op,;
// floor 126 -> 200). The ladder only raises, so a target under the
// sinner's own base (~136..171, can be higher) leaves the base. A deathblight proc kills a sinner outright
// (c0000.hks STATUS_EFFECT_DEATH), and ERR death pots put 75..286 per throw on a threshold of ~140, so one pot used to kill.
// - c0000 EnemyIns carry a PlayerGameData at +0x5B8; their threshold is its resist (+0x10E deathblight, player formula) times the
//   product of every active row's registCurseChangeRate (0x1406CD7D0 -> 0x140507E50). NpcParam resist is not read. No 999 cap
//   anywhere (immunity is only an active disableCurse row).
// - The thresholds are cached: resist module [[actor+0x1B8]+0x20] keeps the remaining
//   resistance at +0x10[type] and the maximum at +0x2C[type]; buildup only meets the cache. An enemy's cache is computed when the
//   character is built (0x14042DDE0), before any row put on here, and again only after a proc of that type (0x14042E450) or by the
//   refresh-all 0x14042E010 (chr refresh / reset paths; EnemyIns vt+0x3F0 is a stub). A deathblight proc kills the sinner, so the
//   ladder (and 罪人打过疫苗's rows, put on by SinnerInvasion / SinnerCoop) never reached the first proc. Each scan now calls
//   0x14042E010 on every sinner: per type it recomputes vt+0x5B8 x correction + offset and, only when that moved, shifts the
//   remaining resistance by the same amount (buildup kept), so an unchanged sinner is left as it was.
// - Here: step e = round(10 * log2(target / base)), 0..59, puts on coarse 1261400 + e / 10 (x 2^1..2^5) and fine
//   1261410 + e % 10 (x 2^0.1..2^0.9) and takes the other ladder rows off: 7 % steps (regulation, reserved). Each machine
//   does its own copies (rows isDisableNetSync 1, as the sinner buff rows). Other rows multiply on top: 罪人打过疫苗
//   1261210..12 give deathblight x2 since, so with it the threshold is 400..1998.
//   Max HP is battle+0x144, so 深造 / day one / 深渊 strength all count.
// - Scans the world's character groups every ScanMs on the game thread (the F6 unit list walk, DebugUnitControl Collect).
// 骤死兜底: the kill is c0000.hks
// NRSinnerCurseKill (49710 on the frame GetDamageSpecialAttribute(STATUS_EFFECT_DEATH) holds), called only from
// ExecPassiveAction / ThrowCommonFunction / EventCommonFunction. Two routes never reach it (static RE):
// - A proc that comes over the network: packet 0x10 (0x140522381 -> 0x14042DB80) counts the proc (+0x64[type]) and
//   recomputes the maximum but, unlike the local route 0x14042CD70, sets no bit in +0xB8, so the owner's HKS never sees
//   STATUS_EFFECT_DEATH: a teammate's deathblight proc on the owner's sinner left it standing with the bar spent.
// - Air / knocked-down states (FallStart*, FallLoop*, FallStartFaceUp/Down after a throw) update through
//   FallCommonFunction, which calls ExecDamage only: a proc there plays a hit and is gone.
// Here: the proc count +0x64[3] (both routes raise it, capped by ResistCorrectParam) rising on a sinner that still has
// HP CurseKillGraceMs later puts 49710 on it (twice at most), on the machine that owns it (solo / room owner; a
// teammate's copy is left to the owner). Kept as the HKS keeps it: 560, Retaliate / Immortal March 704000 / 705000 /
// 705010 at the proc or after. Logs SINNER_CURSE_PROC / _KILL / _KEPT.
namespace sinner_blight {
namespace N=sinner_native;
inline constexpr U32 NpcFirst=600030000u,NpcLast=600039999u;
inline constexpr U32 CoarseRow=1261400u,FineRow=1261410u,CoarseTop=5u,FineTop=9u;
inline constexpr U32 HpDivisor=10u,MinThreshold=200u,MaxThreshold=999u,MaxStep=CoarseTop*10u+FineTop;
inline constexpr UP PgdOffset=0x5b8,CurseResistOffset=0x10e;
// Resist module [[actor+0x1B8]+0x20] (owner at +8), cached maxima int32 at +0x2C[type] (7 types), deathblight = type 3.
inline constexpr UP ResistModuleVtable=0x2c113c8,ResistModuleSlot=0x20,MaxOffset=0x2c,CurseMaxOffset=MaxOffset+3*4;
inline constexpr U32 Types=7,VaccineRow=1261209u;   // + tier 1..3 (SinnerInvasion.h VaccineRow), only named in the check line
// 0x14042E010 (module): the whole loop head up to the first compare, so a moved build refuses instead of calling elsewhere.
inline constexpr UP RefreshRva=0x42e010;
inline constexpr U8 RefreshBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x20,0x45,0x33,0xf6,0x48,
 0x8d,0x59,0x2c,0x41,0x8b,0xfe,0x48,0x8b,0xe9,0x90,0x8b,0x33,0x48,0x8b,0xcd,0xe8,0xe6,0xe0,0xff,0xff,0x8b,0xd7,0x48,0x8b,0xc8,0x4c,0x8b,0x00,
 0x41,0xff,0x90,0xb8,0x05,0x00,0x00,0x66,0x0f,0x6e,0xc0,0x0f,0x5b,0xc0,0xf3,0x0f,0x59,0x43,0x70,0xf3,0x0f,0x58,0x43,0x54,0xf3,0x0f,0x2c,0xd0,
 0x89,0x13,0x3b,0xf2};
inline constexpr ULONGLONG ScanMs=250;
inline constexpr U32 Tracked=32,LogCap=300;
// 骤死兜底: resist module +0x64[type] = procs so far (int32), deathblight = type 3.
inline constexpr UP ProcCountOffset=0x64,CurseProcOffset=ProcCountOffset+3*4;
inline constexpr U32 CurseKillRow=49710u,CurseKillTries=2u,CurseLogCap=200u;
inline constexpr U32 CurseKeepRows[]={560u,704000u,705000u,705010u};
inline constexpr ULONGLONG CurseKillGraceMs=1000;
struct CurseState {int procs{-1};ULONGLONG at{};U32 kills{};bool kept{};};
enum class Curse:U8 {None,Proc,Kill,Kept,Copy};
// Pure (fixtures): one scan of a live sinner (HP > 0) whose proc count reads procs (-1 unreadable).
inline Curse CurseStep(CurseState& s,int procs,bool keptNow,bool owner,ULONGLONG now) noexcept {
 if(procs<0)return Curse::None;
 if(s.procs<0||procs<s.procs){s.procs=procs;return Curse::None;}   // first sight (or a reset): earlier procs are not judged
 if(procs>s.procs){s.procs=procs;s.at=now;s.kills=0;s.kept=keptNow;return Curse::Proc;}
 if(!s.at||now-s.at<CurseKillGraceMs)return Curse::None;
 if(!owner){s.at=0;return Curse::Copy;}
 if(s.kept||keptNow){s.at=0;return Curse::Kept;}
 ++s.kills;s.at=s.kills<CurseKillTries?now:0;
 return Curse::Kill;
}
inline constexpr bool IsSinner(U32 npc) noexcept {return npc>=NpcFirst&&npc<=NpcLast;}
inline constexpr U32 Target(U32 maxHp) noexcept {const U32 t=maxHp/HpDivisor;return t<MinThreshold?MinThreshold:t>MaxThreshold?MaxThreshold:t;}
inline U32 Step(U32 base,U32 target) noexcept {
 if(!base||target<=base)return 0;
 const double e=std::floor(10.0*std::log2(static_cast<double>(target)/static_cast<double>(base))+0.5);
 return e<=0.0?0u:e>=static_cast<double>(MaxStep)?MaxStep:static_cast<U32>(e);
}
inline constexpr U32 Coarse(U32 step) noexcept {return step/10u?CoarseRow+step/10u:0u;}
inline constexpr U32 Fine(U32 step) noexcept {return step%10u?FineRow+step%10u:0u;}
// The rows' registCurseChangeRate (float32 in the regulation: 2^c, float(2^(f/10))).
inline float Rate(U32 step) noexcept {return static_cast<float>(1u<<(step/10u))*static_cast<float>(std::exp2(static_cast<double>(step%10u)/10.0));}
inline U32 Expected(U32 base,U32 step) noexcept {return static_cast<U32>(static_cast<float>(base)*Rate(step));}

struct Entry {UP actor{};std::uint64_t handle{};U32 npc{},step{0xffffffffu},check{};CurseState curse{};};
struct State {ULONGLONG next{};std::array<Entry,Tracked> entries{};U32 logs{},curseLogs{};bool disabled{};int refresh{-1};};   // refresh: -1 unchecked, 0 refused, 1 ok
inline State state{};

inline bool Code(UP function) noexcept {return function>=imageBase+0x1000&&function<imageBase+0x2690000;}
inline int GroupCount(UP group,UP fn) noexcept {__try{return reinterpret_cast<int(__fastcall*)(void*)>(fn)(reinterpret_cast<void*>(group));}__except(EXCEPTION_EXECUTE_HANDLER){return -1;}}
inline UP GroupActor(UP group,UP fn,int index) noexcept {__try{return reinterpret_cast<UP(__fastcall*)(void*,int)>(fn)(reinterpret_cast<void*>(group),index);}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}}
inline UP Module(UP actor) noexcept {
 const UP module=Read<UP>(Read<UP>(actor+0x1b8)+ResistModuleSlot);
 return module&&Read<UP>(module)==imageBase+ResistModuleVtable&&Read<UP>(module+8)==actor?module:0;
}
inline int Threshold(UP actor) noexcept {const UP module=Module(actor);return module?Read<int>(module+CurseMaxOffset,-1):-1;}
inline void Maxima(UP module,std::array<int,Types>& out) noexcept {for(U32 t=0;t<Types;++t)out[t]=Read<int>(module+MaxOffset+t*4,-1);}
inline bool RefreshReady() noexcept {
 if(state.refresh<0){
  state.refresh=N::Same(RefreshRva,RefreshBytes,sizeof RefreshBytes)?1:0;
  if(!state.refresh)Log("SINNER_RESIST_REFRESH_OFF|rva=%llx|why=bytes",static_cast<unsigned long long>(RefreshRva));
 }
 return state.refresh==1;
}
inline bool CallRefresh(UP module) noexcept {__try{reinterpret_cast<void(__fastcall*)(void*)>(imageBase+RefreshRva)(reinterpret_cast<void*>(module));return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
// Brings the cached maxima in line with the rows on now (see the header); logs only when one moved.
inline void Refresh(UP actor,U32 npc,std::uint64_t handle) noexcept {
 if(!RefreshReady())return;
 const UP module=Module(actor);if(!module)return;
 std::array<int,Types> before{},after{};Maxima(module,before);
 if(!CallRefresh(module)){state.refresh=0;Log("SINNER_RESIST_REFRESH_OFF|npc=%u|why=exception",npc);return;}
 Maxima(module,after);if(before==after||state.logs>=LogCap)return;++state.logs;
 Log("SINNER_RESIST_REFRESH|npc=%u|handle=%llx|from=%d,%d,%d,%d,%d,%d,%d|to=%d,%d,%d,%d,%d,%d,%d",npc,static_cast<unsigned long long>(handle),
     before[0],before[1],before[2],before[3],before[4],before[5],before[6],after[0],after[1],after[2],after[3],after[4],after[5],after[6]);
}
inline U32 VaccineTier(UP actor) noexcept {for(U32 t=1;t<=3;++t)if(N::HasEffect(actor,VaccineRow+t))return t;return 0;}
// Puts on exactly the wanted ladder rows; returns how many it put on / took off.
inline void Ladder(UP actor,U32 step,U32& put,U32& taken) noexcept {
 const U32 coarse=Coarse(step),fine=Fine(step);
 const auto one=[&](U32 id,bool want){const bool has=N::HasEffect(actor,id);if(want&&!has){N::ApplyHere(actor,id);++put;}else if(!want&&has&&N::RemoveEffect(actor,id))++taken;};
 for(U32 c=1;c<=CoarseTop;++c)one(CoarseRow+c,CoarseRow+c==coarse);
 for(U32 f=1;f<=FineTop;++f)one(FineRow+f,FineRow+f==fine);
}
inline Entry* Track(UP actor,std::uint64_t handle,U32 npc,std::array<bool,Tracked>& seen) noexcept {
 Entry* free=nullptr;
 for(U32 i=0;i<Tracked;++i){auto& e=state.entries[i];if(e.actor==actor&&e.handle==handle&&e.npc==npc){seen[i]=true;return &e;}if(!free&&!e.actor&&!seen[i]){free=&e;seen[i]=true;}}
 if(free)*free=Entry{actor,handle,npc};
 return free;
}
inline bool CurseKept(UP actor) noexcept {for(const U32 id:CurseKeepRows)if(N::HasEffect(actor,id))return true;return false;}
inline void CurseWatch(Entry& e,UP actor,U32 npc,std::uint64_t handle,U32 hp,U32 maxHp,bool owner,ULONGLONG now) noexcept {
 const UP module=Module(actor);const int procs=module?Read<int>(module+CurseProcOffset,-1):-1;
 const Curse what=CurseStep(e.curse,procs,CurseKept(actor),owner,now);
 if(what==Curse::None)return;
 if(what==Curse::Kill)N::ApplyHere(actor,CurseKillRow);
 if(state.curseLogs>=CurseLogCap)return;++state.curseLogs;
 static constexpr const char* Names[]={"","SINNER_CURSE_PROC","SINNER_CURSE_KILL","SINNER_CURSE_KEPT","SINNER_CURSE_COPY"};
 Log("%s|npc=%u|handle=%llx|hp=%u/%u|procs=%d|owner=%u|try=%u",Names[static_cast<U8>(what)],npc,static_cast<unsigned long long>(handle),hp,maxHp,procs,unsigned(owner),e.curse.kills);
}
inline void Visit(UP world,UP actor,std::array<bool,Tracked>& seen,bool owner,ULONGLONG now) noexcept {
 if(!actor||Read<UP>(actor)!=imageBase+N::EnemyVtable)return;
 const U32 npc=Read<U32>(actor+0x70);if(!IsSinner(npc))return;
 const UP pgd=Read<UP>(actor+PgdOffset);if(!pgd)return;
 const std::uint64_t handle=Read<std::uint64_t>(actor+8,~std::uint64_t{});if(N::Resolve(world,handle)!=actor)return;
 const UP modules=Read<UP>(actor+0x1b8),battle=Read<UP>(modules);
 if(!modules||!battle||Read<UP>(battle)!=imageBase+N::BattleVtable||Read<UP>(battle+8)!=actor)return;
 const U32 hp=Read<U32>(battle+0x140),maxHp=Read<U32>(battle+0x144);if(!hp||!maxHp||hp>maxHp||maxHp>100000000u)return;
 const U32 base=Read<std::uint16_t>(pgd+CurseResistOffset);if(!base)return;
 Entry* e=Track(actor,handle,npc,seen);
 const U32 target=Target(maxHp),step=Step(base,target);U32 put=0,taken=0;
 const int cached=Threshold(actor);
 Ladder(actor,step,put,taken);
 Refresh(actor,npc,handle);
 if(!e)return;
 CurseWatch(*e,actor,npc,handle,hp,maxHp,owner,now);
 if(e->check&&!--e->check&&state.logs<LogCap){++state.logs;
  Log("SINNER_BLIGHT_CHECK|npc=%u|handle=%llx|threshold=%d|expected=%u|target=%u|vaccine=%u",npc,static_cast<unsigned long long>(handle),Threshold(actor),Expected(base,step),target,VaccineTier(actor));}
 if(e->step!=step||put||taken){
  if(state.logs<LogCap){++state.logs;
   Log("SINNER_BLIGHT|npc=%u|handle=%llx|hp=%u/%u|base=%u|target=%u|step=%u|was=%d|rows=%u,%u|put=%u|taken=%u|threshold_before=%d",npc,static_cast<unsigned long long>(handle),hp,maxHp,base,target,step,
       e->step==0xffffffffu?-1:static_cast<int>(e->step),Coarse(step),Fine(step),put,taken,cached);}
  e->step=step;e->check=2;   // read the refreshed threshold back two scans later (vaccine rows may come in between)
 }
}
inline void Scan(UP world,bool owner,ULONGLONG now) noexcept {
 std::array<bool,Tracked> seen{};
 const int groups=Read<int>(world+0x16438,-1);
 if(groups>=0&&groups<=64)for(int g=0;g<groups;++g){
  const UP group=Read<UP>(world+0x16440+g*0x18),table=Read<UP>(group);
  const UP countFunction=Read<UP>(table),atFunction=Read<UP>(table+0x10);if(!group||!Code(countFunction)||!Code(atFunction))continue;
  const int count=GroupCount(group,countFunction);if(count<0||count>8192)continue;
  for(int i=0;i<count;++i)Visit(world,GroupActor(group,atFunction,i),seen,owner,now);
 }
 for(U32 i=0;i<Tracked;++i)if(!seen[i])state.entries[i]={};
}
// owner: this machine owns the sinners it sees (solo / room owner), not a teammate (SinnerInvasion.h coop::Client).
inline void Tick(bool available,bool owner) noexcept {
 if(state.disabled||!available)return;
 const ULONGLONG now=GetTickCount64();if(now<state.next)return;state.next=now+ScanMs;
 const UP world=N::World();if(!world)return;
 __try{Scan(world,owner,now);}
 __except(EXCEPTION_EXECUTE_HANDLER){state.disabled=true;Log("SINNER_BLIGHT_DISABLED|exception=%08X",GetExceptionCode());}
}
#ifdef NATIVE_SELFTEST
inline int Fixtures() noexcept {
 int failures=0,checks=0;auto require=[&](bool ok,const char* name){++checks;if(!ok){printf("SINNER_BLIGHT_FIXTURE_FAIL|%s\n",name);++failures;}};
 require(IsSinner(600030000u)&&IsSinner(600031014u)&&IsSinner(600039999u)&&!IsSinner(600029999u)&&!IsSinner(600040000u),"sinner_npc_range");
 require(Target(0)==200&&Target(613)==200&&Target(1879)==200&&Target(2000)==200&&Target(2010)==201&&Target(3500)==350&&Target(6476)==647&&Target(9990)==999&&Target(10000)==999&&Target(100000)==999,"hp_over_10_clamped_200_999");
 require(Step(140,140)==0&&Step(140,200)==5&&Step(250,200)==0&&Step(400,350)==0&&Step(0,350)==0&&Step(10,3000)==MaxStep,"step_edges");
 require(Coarse(0)==0&&Fine(0)==0&&Coarse(9)==0&&Fine(9)==1261419u&&Coarse(10)==1261401u&&Fine(10)==0&&Coarse(59)==1261405u&&Fine(59)==1261419u,"rows_in_reserved_1261400_1261419");
 bool rows=true;for(U32 s=0;s<=MaxStep;++s){const U32 c=Coarse(s),f=Fine(s);rows&=(c==0||(c>=1261401u&&c<=1261405u))&&(f==0||(f>=1261411u&&f<=1261419u));}
 require(rows,"every_step_maps_into_the_ladder");
 require(Rate(10)==2.0F&&Rate(50)==32.0F&&std::fabs(Rate(5)-1.4142135F)<1e-6F&&std::fabs(Rate(59)-59.71386F)<1e-3F,"rates_match_regulation");
 // Every sinner base the player formula can give (~60..400) and every max HP: within half a step (2^0.05 = 3.5 %) of the target.
 double worst=0;bool covered=true;
 for(U32 base=60;base<=400;++base)for(U32 hp=600;hp<=20000;hp+=37){
  const U32 target=Target(hp),step=Step(base,target);if(target<=base)continue;
  const double got=static_cast<double>(base)*static_cast<double>(Rate(step)),err=std::fabs(got/target-1.0);
  if(static_cast<double>(target)/base<=std::exp2(MaxStep/10.0))worst=std::max(worst,err);else covered=false;}
 require(covered&&worst<0.0355,"within_half_step_of_target");
 // 0x14042E010 guard: 82 bytes from the entry; lea rbx,[rcx+0x2C] (the maxima), call [r8+0x5B8] (threshold vfunc), *[rbx+0x70] +[rbx+0x54].
 require(sizeof RefreshBytes==0x52&&RefreshBytes[22]==0x8d&&RefreshBytes[24]==MaxOffset&&RefreshBytes[52]==0x90&&RefreshBytes[53]==0xb8&&RefreshBytes[54]==0x05
         &&RefreshBytes[68]==0x70&&RefreshBytes[73]==0x54&&CurseMaxOffset==0x38&&VaccineRow+1==1261210u&&VaccineRow+3==1261212u,"refresh_guard_and_rows_11_27");
 require(Expected(140,Step(140,350))>=338&&Expected(140,Step(140,350))<=362&&Expected(150,Step(150,999))>=964&&Expected(150,Step(150,999))<=1034,"examples_350_999");
 // 骤死兜底: first sight judges nothing; a rise waits CurseKillGraceMs, kills twice at most; kept rows / a copy never.
 {CurseState s{};bool ok=CurseStep(s,-1,false,true,0)==Curse::None&&s.procs==-1;
  ok&=CurseStep(s,1,false,true,100)==Curse::None&&s.procs==1;                    // a sinner first seen after a proc
  ok&=CurseStep(s,1,false,true,5000)==Curse::None;
  ok&=CurseStep(s,2,false,true,6000)==Curse::Proc&&s.at==6000;
  ok&=CurseStep(s,2,false,true,6999)==Curse::None;
  ok&=CurseStep(s,2,false,true,7000)==Curse::Kill&&s.kills==1&&s.at==7000;
  ok&=CurseStep(s,2,false,true,7500)==Curse::None;
  ok&=CurseStep(s,2,false,true,8000)==Curse::Kill&&s.kills==2&&s.at==0;
  ok&=CurseStep(s,2,false,true,20000)==Curse::None;
  require(ok,"curse_kill_rise_grace_two_tries");}
 {CurseState s{};CurseStep(s,0,false,true,0);bool ok=CurseStep(s,1,true,true,100)==Curse::Proc&&s.kept;
  ok&=CurseStep(s,1,false,true,1100)==Curse::Kept&&s.at==0&&s.kills==0;          // 704000 at the proc: spared, as the HKS does
  ok&=CurseStep(s,2,false,true,2000)==Curse::Proc&&!s.kept;
  ok&=CurseStep(s,2,true,true,3000)==Curse::Kept;                                // Retaliate came on within the grace
  ok&=CurseStep(s,3,false,false,4000)==Curse::Proc&&CurseStep(s,3,false,false,5000)==Curse::Copy&&s.kills==0;   // teammate copy
  ok&=CurseStep(s,1,false,true,6000)==Curse::None&&s.procs==1;                   // count went down: new character, rebase
  require(ok,"curse_kill_kept_copy_rebase");}
 require(CurseProcOffset==0x70&&CurseKillRow==49710u&&CurseKillGraceMs>=ScanMs*2,"curse_offsets_rows");
 if(!failures)printf("SINNER_BLIGHT_SELFTEST_PASS|checks=%d|worst=%.4f\n",checks,worst);
 return failures;
}
#endif
}
