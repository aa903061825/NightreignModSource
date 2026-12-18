#pragma once
// Malenia relic phantom: its two private hit bullets build the shooter's weapon effects.
//
// Native hit construction (0xE70350) appends the attacker's weapon effect list (hit slots 5..22, +0x84)
// only when the attack record's source is a character. A bullet record's source is the bullet itself
// (CSBulletIns, record+0 set by 0x34A890), so bullet hits never carry weapon ailments; bow arts get theirs
// from their own Bullet/ammo rows. For Bullet 9791655/9791656 only, resolve the shooter and append the same
// list the native character branch would, using the weapon slot of the shooter's latest melee hit (the
// relic's own ult or counter body hit just before the phantom). The phantom AtkParam still scales it.
// No PARAM is mutated; every other hit returns straight after the original.
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <atomic>

namespace phantom_effects {
inline constexpr uintptr_t kHitBuildRva=0xE70350;     // hit, ids[23], record, ...
inline constexpr uintptr_t kResolveRva=0x63F840;      // handle -> instance
inline constexpr uintptr_t kWeaponHandleRva=0x66CDA0; // PlayerIns vfunc +0x258 (chr, out, slot)
inline constexpr uintptr_t kListOpenRva=0x6A1D70, kListCountRva=0x6A2090, kListAtRva=0x6A2060, kListCloseRva=0x6A1D90;
inline constexpr uintptr_t kPlayerVtableRva=0x2C307F8, kBulletVtableRva=0x2C07680;
inline constexpr unsigned char kHitBuildBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56};
inline constexpr unsigned char kResolveBytes[]={0x48,0x89,0x4c,0x24,0x08,0x48,0x83,0xec,0x28,0x48,0x8b,0xd1,0x48,0xc1,0xea,0x1c};
inline constexpr unsigned char kWeaponHandleBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x41,0x8d,0x40,0x06,0xc7,0x02,0x00,0x00,0x00,0x00};
inline constexpr unsigned char kListOpenBytes[]={0x48,0x89,0x4c,0x24,0x08,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x45,0x33,0xc0};
inline constexpr unsigned char kListCountBytes[]={0xe9,0x30,0xd8,0x67,0x06};
inline constexpr unsigned char kListAtBytes[]={0x4c,0x8b,0x41,0x08,0x4d,0x85,0xc0,0x74,0x17,0x41,0x0f,0xb6,0x80,0xf1,0x00,0x00};
inline constexpr unsigned char kListCloseBytes[]={0x48,0x89,0x4c,0x24,0x08,0x48,0x83,0xec,0x28,0x48,0x83,0xc4,0x28,0xe9,0x2e,0xf0};
inline constexpr int kPhantomBullets[]={9791655,9791656};
inline constexpr unsigned kWeaponSlots=18; // ids[5..22]

using HitBuildFn=void(*)(void*,int*,void**,char,int,unsigned char*,int);
using ResolveFn=void*(*)(std::uint64_t);
using WeaponHandleFn=std::uint32_t*(*)(void*,std::uint32_t*,int);
using ListOpenFn=void*(*)(void*,std::uint32_t*);
using ListCountFn=std::uint8_t(*)(void*);
using ListAtFn=int(*)(void*,unsigned);
using ListCloseFn=void(*)(void*);

inline HitBuildFn original=nullptr;
inline uintptr_t base=0;
inline void (*trace)(const char*)=nullptr;
inline std::atomic<unsigned> traceSamples{0};

struct Recent {void* chr; int slot; ULONGLONG tick;};
inline Recent recent[8]{};
inline SRWLOCK recentLock=SRWLOCK_INIT;

inline void Remember(void* chr,int slot) {
 const ULONGLONG now=GetTickCount64();
 AcquireSRWLockExclusive(&recentLock);
 Recent* pick=&recent[0];
 for(auto& r:recent){if(r.chr==chr){pick=&r;break;}if(r.tick<pick->tick)pick=&r;}
 *pick={chr,slot,now};
 ReleaseSRWLockExclusive(&recentLock);
}
inline bool Recall(void* chr,int& slot) {
 const ULONGLONG now=GetTickCount64();bool found=false;
 AcquireSRWLockShared(&recentLock);
 for(const auto& r:recent)if(r.chr==chr&&now-r.tick<10000){slot=r.slot;found=true;break;}
 ReleaseSRWLockShared(&recentLock);
 return found;
}
inline void OnHitBuilt(void* hit,void** record) {
 void* source=record?record[0]:nullptr;
 if(!source)return;
 const uintptr_t vtable=*static_cast<uintptr_t*>(source);
 if(vtable==base+kPlayerVtableRva){Remember(source,*reinterpret_cast<int*>(reinterpret_cast<char*>(record)+0xE4));return;}
 if(vtable!=base+kBulletVtableRva)return;
 const int bullet=*reinterpret_cast<int*>(reinterpret_cast<char*>(record)+0x3C);
 if(bullet!=kPhantomBullets[0]&&bullet!=kPhantomBullets[1])return;
 void* shooter=reinterpret_cast<ResolveFn>(base+kResolveRva)(*reinterpret_cast<std::uint64_t*>(static_cast<char*>(source)+0xB0));
 if(!shooter||*static_cast<uintptr_t*>(shooter)!=base+kPlayerVtableRva)return;
 const int own=*reinterpret_cast<int*>(reinterpret_cast<char*>(record)+0xE4);
 int slot=-1;const char* from="right";
 if(Recall(shooter,slot))from="melee";
 else if(own>=-6&&own<=15){slot=own;from="bullet";}
 std::uint32_t handle=0;
 reinterpret_cast<WeaponHandleFn>(base+kWeaponHandleRva)(shooter,&handle,slot);
 unsigned count=0,written=0;
 if(handle) {
  alignas(16) unsigned char list[32]{};
  reinterpret_cast<ListOpenFn>(base+kListOpenRva)(list,&handle);
  count=reinterpret_cast<ListCountFn>(base+kListCountRva)(list);
  int* out=reinterpret_cast<int*>(static_cast<char*>(hit)+0x84);
  for(unsigned i=0;i<count&&written<kWeaponSlots;++i)out[written++]=reinterpret_cast<ListAtFn>(base+kListAtRva)(list,i);
  reinterpret_cast<ListCloseFn>(base+kListCloseRva)(list);
 }
 if(trace&&traceSamples.fetch_add(1)<32) {
  char line[200];
  sprintf_s(line,"PHANTOM_WEAPON_EFFECTS bullet=%d slot=%d from=%s bulletSlot=%d weapon=%08x effects=%u written=%u\r\n",bullet,slot,from,own,handle,count,written);
  trace(line);
 }
}
inline void Hook(void* hit,int* ids,void** record,char a4,int a5,unsigned char* a6,int a7) {
 original(hit,ids,record,a4,a5,a6,a7);
 __try {OnHitBuilt(hit,record);}
 __except(EXCEPTION_EXECUTE_HANDLER) {}
}
// All signatures must match before the hook is created; a mismatch only drops this fix.
inline bool AbiMatches() {
 struct Check {uintptr_t rva;const unsigned char* bytes;size_t n;};
 const Check checks[]={{kHitBuildRva,kHitBuildBytes,sizeof(kHitBuildBytes)},{kResolveRva,kResolveBytes,sizeof(kResolveBytes)},
  {kWeaponHandleRva,kWeaponHandleBytes,sizeof(kWeaponHandleBytes)},{kListOpenRva,kListOpenBytes,sizeof(kListOpenBytes)},
  {kListCountRva,kListCountBytes,sizeof(kListCountBytes)},{kListAtRva,kListAtBytes,sizeof(kListAtBytes)},
  {kListCloseRva,kListCloseBytes,sizeof(kListCloseBytes)}};
 __try {
  for(const auto& c:checks)if(memcmp(reinterpret_cast<void*>(base+c.rva),c.bytes,c.n))return false;
  const auto* player=reinterpret_cast<const uintptr_t*>(base+kPlayerVtableRva);
  const auto* bulletVt=reinterpret_cast<const uintptr_t*>(base+kBulletVtableRva);
  return player[0x258/8]==base+kWeaponHandleRva && player[0x10/8]==base+0x3D1C00 && bulletVt[0x10/8]==base+0x34D260;
 } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
}
