#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include "WM6Catalog.h"
// One record per owner-side switch. HKS notifies the bridge at arm/commit,
// route selection, observed entry and exit. Bullet callbacks may be concurrent.
namespace wm6 {
struct Item {int id=-1, slot=-1, cat=-1, sp=-1;};
struct Run {
 std::uintptr_t actor=0;
 ULONGLONG begin=0,fire=0,enter=0;
 Item before{},after{};
 int from=-1,to=-1,branch=-1,tier=0,observed=0,firstRate=0,lastRate=0;
 int firstMove=0,firstPrivate=0,lastMove=0,wm=0,carian=0,wmCount=0,carianCount=0,refresh=0;
};
inline Run active{};
inline SRWLOCK lock=SRWLOCK_INIT;
constexpr const char* kinds[]={"backstep","backstep","counter","counter","full","full","quick","quick","paired"};
constexpr const char* nodes[]={"AttackRightBackstep_CMSG","AttackBothBackstep_CMSG","AttackRightHeavyCounter_CMSG","AttackBothHeavyCounter_CMSG","AttackRightHeavy1Start_CMSG","AttackBothHeavy1Start_CMSG","AttackRightHeavy1Start_CMSG","AttackBothHeavy1Start_CMSG","AttackBothLight1_CMSG"};
constexpr const char* grips[]={"1H","right-both","left-both"};
constexpr const char* reasons[]={"node-exit","dead","next-switch","effect-expired-or-removed","excluded","low-fp","superseded-before-commit","canceled-before-commit","left-hand-grip","gate-not-observed"};
constexpr int rates[]={0,130,200,220,240,260,280,300,340,360};
inline const char* grip(int h) noexcept {return h>=0&&h<3?grips[h]:"unknown";}
inline void Hit(const void* actor,int nativeId,int privateId) noexcept {
 AcquireSRWLockExclusive(&lock);
 if(active.fire&&active.actor==reinterpret_cast<std::uintptr_t>(actor)){
  if(!active.firstMove){active.firstMove=nativeId;active.firstPrivate=privateId;}
  active.lastMove=nativeId;
 }
 ReleaseSRWLockExclusive(&lock);
}
inline void Wave(const void* actor,int id,bool carian) noexcept {
 AcquireSRWLockExclusive(&lock);
 if(active.fire&&active.actor==reinterpret_cast<std::uintptr_t>(actor)){
  if(carian){active.carian=id;++active.carianCount;}else{active.wm=id;++active.wmCount;}
 }
 ReleaseSRWLockExclusive(&lock);
}
inline void Format(char (&line)[1152],const Run& r,ULONGLONG now,int reason) noexcept {
 const bool valid=r.branch>=0&&r.branch<=8;
 const bool released=(r.observed&4)!=0;
 const char* node=!valid?"-":released?(r.branch==6?"AttackRightHeavy1End_CMSG":"AttackBothHeavy1End_CMSG"):nodes[r.branch];
 const char* suffix=(r.observed&2)?Alias(r.after.sp,r.branch,released):"";
 const char* source=(r.observed&2)?"exact":(r.observed&1)?"node":(r.observed&8)?"callback":"unseen";
 const bool clear=r.fire&&(reason==0||reason==1||reason==2);
 sprintf_s(line,"WEAPON_MASTER_SWITCH|arm_ms=%llu|fire_ms=%llu|from=%d|from_slot=%d|from_cat=%d|from_grip=%s|to=%d|to_slot=%d|cat=%d|sp=%d|grip=%s|branch=%s|selected=%s|node=%s%s|witness=%s|enter_ms=%llu|tier=%d|speed_x100=%d|first_x100=%d|last_x100=%d|move=%d->%d|last_move=%d|wave=%d|waves=%d|carian=%d|carian_waves=%d|refresh=%d|effect=8972161|clear=%s|end_ms=%llu|after_fire_ms=%llu|reason=%s",
 r.begin,r.fire,r.before.id,r.before.slot,r.before.cat,grip(r.from),r.after.id,r.after.slot,r.after.cat,r.after.sp,grip(r.to),
 valid?kinds[r.branch]:"none",valid?nodes[r.branch]:"-",node,suffix,source,r.enter,r.tier?9796600+r.tier:0,rates[r.tier],r.firstRate,r.lastRate,
 r.firstMove,r.firstPrivate,r.lastMove,r.wm,r.wmCount,r.carian,r.carianCount,r.refresh,clear?"requested":r.fire?"observed-gone":"not-armed",now,r.fire?now-r.fire:0,reasons[reason]);
}
inline int Note(std::uintptr_t actor,int query,Item item,ULONGLONG now,char (&line)[1152]) noexcept {
 int value=0;
 AcquireSRWLockExclusive(&lock);
 auto& r=active;
 if(query>=9920&&query<=9922){
  if(r.actor)Format(line,r,now,r.fire?2:6);
  r=Run{};r.actor=actor;r.begin=now;r.before=item;r.from=query-9920;
 }else if(query>=9923&&query<=9925){
  if(r.actor!=actor){r=Run{};r.actor=actor;r.begin=now;}
  r.after=item;r.fire=now;r.to=query-9923;value=item.cat;
 }else if(r.actor==actor){
  if(query==9926)value=r.after.sp;
  else if(query==9927)value=r.after.id/100;
  else if(query==9928)++r.refresh;
  else if(query>=9930&&query<=9938)r.branch=query-9930;
  else if(query>=9941&&query<=9949)r.tier=query-9940;
  else if(query>=9950&&query<=9955){
   if(!r.enter)r.enter=now;
   constexpr int evidence[]={1,2,8,5,6,12};
   r.observed|=evidence[query-9950];
  }else if(query>=9960&&query<=9969){
   Format(line,r,now,query-9960);r=Run{};
  }else if(query>=9971&&query<=9979){
   r.lastRate=rates[query-9970];if(!r.firstRate)r.firstRate=r.lastRate;
  }
 }
 ReleaseSRWLockExclusive(&lock);
 return value;
}
}
