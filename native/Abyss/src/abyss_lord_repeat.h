// Nightlord repeat protection (ChanceSetter's rule, last run 0%, the one before 50%, the one before that 75%).
// The host draws a random expedition's nightlord in 0xE7DDB0 (Util_CalcGetChaosMatchingRandomTargetBoss, nightreign.exe
// 9545e873; callers 0xB57726 / 0xB5C2CE when no target was picked): every NightBossMenuParam row, weight
// depth<grade>ChanceWeight (u16 at +0x30 + 2*grade), lord = id 0..9 or id-10 (Everdark rows 10..18), ids 8/9/18 only with
// the DLC byte, the early-pick flag at +0x40 wins outright. RNG = GameMan+0x50 (fair). MMV ChanceSetter has the same rule
// but never applied in our builds: it wants 19 rows and logs "unexpected table shape" (we carry rows 3000/3001).
// Here the lords of the last three runs that reached their nightlord (day 3) keep 0% / 50% / 75% of their weight, their
// Everdark rows too, for the duration of the call; the original bytes go back right after. History is per save
// identity in the 永夜 progress ini, [Nightlord] recent=a,b,c (most recent first).
//  (出征设置 page, lord_model.h): every row's weight is also scaled by the level the player set for it (关闭 0,
// 较低 ×0.5, 默认 ×1, 较高 ×2, 非常高 ×4), on top of the repeat rule. The hook is in whenever the draw's bytes match;
// the repeat rule only when [Nightlord] repeat_protection=1. Nothing left to draw: first without the repeat rule,
// then the native draw as it is.
#pragma once
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MinHook.h"
#include "lord_model.h"

namespace abyss_lord_repeat {
using LogFn=void(*)(const char*,...);
inline constexpr std::uint32_t drawRva=0xE7DDB0,repoLoadRva=0xE7DDEB,repoSlotRva=0x3C28880,paramIndex=0xE9;
inline constexpr unsigned char drawHead[18]={0x4C,0x89,0x4C,0x24,0x20,0x4C,0x89,0x44,0x24,0x18,0x88,0x54,0x24,0x10,0x89,0x4C,0x24,0x08};
inline constexpr unsigned char repoLoad[7]={0x48,0x8B,0x0D,0x8E,0xAA,0xDA,0x02};   // mov rcx,[rip+X] → repoSlotRva
inline constexpr char paramType[]="NIGHT_BOSS_MENU_PARAM_ST";
inline constexpr std::uint32_t rowSize=0x44;
inline constexpr int keep[3]={0,50,75};

// byte i = lord of the i-th most recent counted run (0..9), 0xFF = none
using History=std::uint32_t;
inline constexpr History Empty=0xFFFFFFFFu;
inline std::uint8_t At(History h,int i){return std::uint8_t(h>>(8*i));}
inline int LordOf(int id){return id>=0&&id<=9?id:id>=10&&id<=19?id-10:-1;}
// Percent of its weight a lord keeps (the strictest entry if it appears twice).
inline int Keep(History h,int lord){
 int pct=100;if(lord<0)return pct;
 for(int i=0;i<3;++i)if(At(h,i)==lord&&keep[i]<pct)pct=keep[i];
 return pct;
}
inline std::uint16_t Scaled(std::uint16_t w,int pct){
 if(!w||pct>=100)return w;if(pct<=0)return 0;
 const std::uint32_t v=std::uint32_t(w)*std::uint32_t(pct)/100u;return std::uint16_t(v?v:1u);
}
// A run of the lord already in front (a rejoin of the same run, or a teammate's room) does not shift the list.
inline History Push(History h,std::uint8_t lord){
 if(lord>9||At(h,0)==lord)return h;
 return 0xFF000000u|((h<<8)&0x00FFFF00u)|lord;
}
inline History Parse(const char* text){
 History h=Empty;int n=0;
 if(!text)return h;
 const char* p=text;
 while(*p&&n<3){
  while(*p==' '||*p==',')++p;
  if(*p<'0'||*p>'9')break;
  int v=0;while(*p>='0'&&*p<='9'){v=v*10+(*p-'0');++p;if(v>99)break;}
  if(v>9)break;
  h=(h&~(0xFFu<<(8*n)))|(std::uint32_t(v)<<(8*n));++n;
 }
 return h;
}
inline void Format(History h,char* out,size_t size){
 if(!out||!size)return;out[0]=0;size_t at=0;
 for(int i=0;i<3;++i){const auto l=At(h,i);if(l>9)break;
  const int w=_snprintf_s(out+at,size-at,_TRUNCATE,at?",%u":"%u",unsigned(l));if(w<0)break;at+=size_t(w);}
}

// The page's levels, 3 bits per entry (lord_model.h order).
using Levels=std::uint64_t;
inline Levels Pack(const lords::Settings& s){
 Levels v=0;for(int e=0;e<lords::kLords;++e)v|=Levels(std::min<int>(s.level[e],lords::VeryHigh)&7)<<(3*e);
 return v;
}
inline int LevelOf(Levels v,int e){return int((v>>(3*e))&7);}
constexpr Levels AllAt(int level){Levels v=0;for(int e=0;e<lords::kLords;++e)v|=Levels(level)<<(3*e);return v;}
inline constexpr Levels DefaultLevels=AllAt(lords::Default);

inline std::atomic<History> history{Empty};
inline std::atomic<Levels> levels{DefaultLevels};
inline std::atomic<bool> repeat{false};    // the repeat rule ([Nightlord] repeat_protection)
inline std::atomic<bool> enabled{false};
inline LogFn logger=nullptr;
using DrawFn=bool(__fastcall*)(int,bool,std::uint8_t*,std::uint8_t*);
inline DrawFn original=nullptr;
inline std::uintptr_t image=0;
inline std::atomic<unsigned> draws{0},passes{0};

// The live table the draw reads: repo slot → entry 0xE9 (count +0x80, resource +0x88) → +0x80 → +0x80.
inline std::uint8_t* NativeTable(){
 if(!image)return nullptr;
 __try{
  const auto repo=*reinterpret_cast<const std::uintptr_t*>(image+repoSlotRva);if(!repo)return nullptr;
  const auto entry=repo+std::uintptr_t(paramIndex)*0x48;
  if(!*reinterpret_cast<const std::uint32_t*>(entry+0x80))return nullptr;
  const auto res=*reinterpret_cast<const std::uintptr_t*>(entry+0x88);if(!res)return nullptr;
  const auto holder=*reinterpret_cast<const std::uintptr_t*>(res+0x80);if(!holder)return nullptr;
  return *reinterpret_cast<std::uint8_t* const*>(holder+0x80);
 }__except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
inline std::uint8_t* (*locate)()=NativeTable;   // tests hand in a private copy

// The 出征设置 page's numbers: each entry's weight at a grade in the live table (0 for a row it lacks).
inline bool ReadWeights(int grade,double w[lords::kLords]){
 for(int e=0;e<lords::kLords;++e)w[e]=0;
 std::uint8_t* p=locate?locate():nullptr;
 if(!p||grade<0||grade>5)return false;
 __try{
  const std::uint16_t count=*reinterpret_cast<const std::uint16_t*>(p+0xA);
  const std::uint64_t type=*reinterpret_cast<const std::uint64_t*>(p+0x10);
  const std::uint32_t names=*reinterpret_cast<const std::uint32_t*>(p);
  const std::uint64_t directory=0x40+std::uint64_t(count)*0x18;
  if(!count||count>256||type<directory||names<directory||std::memcmp(p+type,paramType,sizeof paramType))return false;
  const std::uint64_t end=names<type?names:type;
  bool any=false;
  for(unsigned i=0;i<count;++i){
   const auto* row=p+0x40+std::size_t(i)*0x18;
   const int e=lords::EntryOfRow(*reinterpret_cast<const std::int32_t*>(row));
   const std::uint64_t data=*reinterpret_cast<const std::uint64_t*>(row+8);
   if(e<0||data<directory||data+rowSize>end)continue;
   w[e]=*reinterpret_cast<const std::uint16_t*>(p+data+0x30+2*grade);any=true;
  }
  return any;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}

struct Saved{std::uint16_t* at;std::uint16_t value;};
struct Pass{unsigned scaled=0;std::uint32_t before=0,after=0;bool ok=false;};
// What each row id 0..19 keeps of its weight: the page's level, times the repeat rule's percent.
struct Factors{double f[20];bool any=false;};
inline Factors FactorsFor(Levels lv,History h,bool withRepeat){
 Factors r{};
 for(int id=0;id<20;++id){
  const int e=lords::EntryOfRow(id);
  const double mul=e>=0?lords::kMul[std::min(LevelOf(lv,e),int(lords::VeryHigh))]:1.0;
  const int pct=withRepeat?Keep(h,LordOf(id)):100;
  r.f[id]=mul*pct/100.0;
  if(r.f[id]!=1.0)r.any=true;
 }
 return r;
}
inline std::uint16_t ScaledBy(std::uint16_t w,double f){
 if(!w||f==1.0)return w;if(f<=0)return 0;
 const double v=std::floor(double(w)*f);
 return std::uint16_t(v<1?1:v>65535?65535:v);
}
inline Pass ScaleTable(std::uint8_t* p,int grade,const Factors& factors,Saved* saved,unsigned capacity);
// Scales the grade's weights of recent lords in place; `saved` gets every changed field.
inline Pass ScaleTable(std::uint8_t* p,int grade,History h,Saved* saved,unsigned capacity){
 return ScaleTable(p,grade,FactorsFor(DefaultLevels,h,true),saved,capacity);
}
inline Pass ScaleTable(std::uint8_t* p,int grade,const Factors& factors,Saved* saved,unsigned capacity){
 Pass r{};
 __try{
  const std::uint16_t count=*reinterpret_cast<const std::uint16_t*>(p+0xA);
  const std::uint64_t type=*reinterpret_cast<const std::uint64_t*>(p+0x10);
  const std::uint32_t names=*reinterpret_cast<const std::uint32_t*>(p);
  const std::uint64_t directory=0x40+std::uint64_t(count)*0x18;
  if(!count||count>256||type<directory||names<directory||std::memcmp(p+type,paramType,sizeof paramType))return r;
  const std::uint64_t end=names<type?names:type;
  for(unsigned i=0;i<count;++i){
   const auto* row=p+0x40+std::size_t(i)*0x18;
   const int id=*reinterpret_cast<const std::int32_t*>(row);
   const std::uint64_t data=*reinterpret_cast<const std::uint64_t*>(row+8);
   if(data<directory||data+rowSize>end)return r;
   const int lord=LordOf(id);if(lord<0)continue;
   auto* w=reinterpret_cast<std::uint16_t*>(p+data+0x30+2*grade);
   r.before+=*w;
   const auto now=ScaledBy(*w,factors.f[id]);
   if(now!=*w){if(r.scaled>=capacity)return r;saved[r.scaled++]={w,*w};*w=now;}
   r.after+=*w;
  }
  r.ok=true;return r;
 }__except(EXCEPTION_EXECUTE_HANDLER){r.ok=false;return r;}
}
inline void Restore(const Saved* saved,unsigned n){
 for(unsigned i=n;i-->0;){__try{*saved[i].at=saved[i].value;}__except(EXCEPTION_EXECUTE_HANDLER){}}
}
inline bool CallOriginal(int grade,bool dlc,std::uint8_t* lord,std::uint8_t* everdark,const Saved* saved,unsigned n){
 __try{return original(grade,dlc,lord,everdark);}
 __finally{Restore(saved,n);}
}
inline bool __fastcall Draw(int grade,bool dlc,std::uint8_t* lord,std::uint8_t* everdark){
 const History h=history.load(std::memory_order_acquire);
 const Levels lv=levels.load(std::memory_order_acquire);
 const bool withRepeat=repeat.load(std::memory_order_acquire)&&At(h,0)<=9;
 if(!enabled.load(std::memory_order_acquire)||grade<1||grade>5)return original(grade,dlc,lord,everdark);
 Factors factors=FactorsFor(lv,h,withRepeat);
 if(!factors.any)return original(grade,dlc,lord,everdark);
 std::uint8_t* table=locate?locate():nullptr;
 Saved saved[48];Pass pass{};
 if(table)pass=ScaleTable(table,grade,factors,saved,48);
 bool repeatDropped=false;
 if(pass.ok&&!pass.after&&withRepeat){   // the levels and the repeat rule together leave nothing: the levels alone
  Restore(saved,pass.scaled);
  factors=FactorsFor(lv,h,false);repeatDropped=true;
  pass=factors.any?ScaleTable(table,grade,factors,saved,48):Pass{0,pass.before,pass.before,true};
 }
 // Nothing left to draw or an unreadable table: the native draw as it is.
 if(!pass.ok||!pass.after||!pass.scaled){
  Restore(saved,pass.scaled);
  if(logger&&passes.fetch_add(1)<16)logger("ABYSS_LORD_REPEAT_PASS|table=%u|ok=%u|weight=%u->%u|scaled=%u|native_draw",unsigned(table!=nullptr),unsigned(pass.ok),pass.before,pass.after,pass.scaled);
  return original(grade,dlc,lord,everdark);
 }
 const bool picked=CallOriginal(grade,dlc,lord,everdark,saved,pass.scaled);
 if(logger&&draws.fetch_add(1)<64){
  char recent[16];Format(h,recent,sizeof recent);
  logger("ABYSS_LORD_REPEAT_DRAW|grade=%d|dlc=%u|recent=%s|repeat=%u|repeat_dropped=%u|levels=%llx|scaled=%u|weight=%u->%u|picked=%u|lord=%u|everdark=%u|weights_restored=1",
   grade,unsigned(dlc),recent,unsigned(withRepeat),unsigned(repeatDropped),static_cast<unsigned long long>(lv),pass.scaled,pass.before,pass.after,
   unsigned(picked),lord?unsigned(*lord):255u,everdark?unsigned(*everdark):0u);
 }
 return picked;
}
inline bool Install(std::uintptr_t base,LogFn log,bool repeatRule=true){
 logger=log;repeat.store(repeatRule,std::memory_order_release);
 unsigned char head[sizeof drawHead]{},load[sizeof repoLoad]{};
 __try{std::memcpy(head,reinterpret_cast<const void*>(base+drawRva),sizeof head);std::memcpy(load,reinterpret_cast<const void*>(base+repoLoadRva),sizeof load);}
 __except(EXCEPTION_EXECUTE_HANDLER){if(log)log("ABYSS_LORD_REPEAT_REJECT|unreadable|native_draw");return false;}
 if(std::memcmp(head,drawHead,sizeof head)||std::memcmp(load,repoLoad,sizeof load)){
  if(log)log("ABYSS_LORD_REPEAT_REJECT|draw=00E7DDB0|bytes_changed|native_draw");return false;
 }
 image=base;void* target=reinterpret_cast<void*>(base+drawRva);
 if(MH_CreateHook(target,reinterpret_cast<void*>(&Draw),reinterpret_cast<void**>(&original))!=MH_OK){image=0;return false;}
 if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);image=0;return false;}
 enabled.store(true,std::memory_order_release);
 char recent[16];Format(history.load(),recent,sizeof recent);
 if(log)log("ABYSS_LORD_REPEAT_INSTALL|draw=00E7DDB0|repeat=%u|keep=0,50,75|everdark_same_lord=1|levels=%llx|recent=%s",unsigned(repeatRule),
  static_cast<unsigned long long>(levels.load()),recent[0]?recent:"-");
 return true;
}

// Logic thread: the run's lord once it reached its nightlord (day 3), once per field stay.
struct Note{bool latched=false;};
inline bool Observe(Note& note,bool known,bool hub,bool day3,bool lordValid,std::uint8_t lord,History& changed){
 if(!known)return false;
 if(hub){note.latched=false;return false;}
 if(note.latched||!day3||!lordValid||lord>9)return false;
 note.latched=true;
 const History before=history.load(std::memory_order_acquire),after=Push(before,lord);
 if(after==before)return false;
 history.store(after,std::memory_order_release);changed=after;return true;
}
}
