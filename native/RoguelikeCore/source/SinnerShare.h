#pragma once
#include <intrin.h>
// 罪人联机, native side.
// Every PC makes the same sinner in the same slot of the debug character group (world+0x9b48, 76 slots) with the same
// EntityId {alias, (group<<11)|slot}, so the game's own character sync (04 transform, 46 action/state, 70 HP) pairs the
// copies; the alias authority hooks below make the room owner the owner of those characters.
// Ported from the F6 debug runtime's shared spawn (DebugSharedSpawn*), which was only ever checked statically and never
// ran on two PCs. Here the id is looked for by scanning the new actor and logged (id_at), the slot table is the check.
// (thought its actor+0x78/+0x7c check was wrong;: ChrIns+0x78/+0x7c is the EntityId, the block is in the
// data module, SinnerNative.h DataModule.)
// Optional: a guard miss leaves 罪人 solo-only, as before.
#if __has_include("CoopTestBuild.h")
#include "CoopTestBuild.h"
#endif
#ifndef ELDENNR_COOP_TEST_BUILD
#define ELDENNR_COOP_TEST_BUILD 0
#endif
#ifndef ELDENNR_COOP_FAULT_TEST
#define ELDENNR_COOP_FAULT_TEST 0
#endif
namespace sinner_share {
using U64=std::uint64_t;
inline constexpr U32 Slots=76,NoSlot=0xffu;
inline constexpr UP WorldRva=0x3c0f0a8,SessionRva=0x3c21ec8;
inline constexpr UP GroupOffset=0x9b48,GroupVtable=0x2c15d70,ManagerOffset=0x17530,DescriptionOffset=0x9910;
inline constexpr UP SelectionRva=0x4ab9f3,SelectionFallbackRva=0x4ab9f9,SelectionFailedRva=0x4aba17,SelectedRva=0x4aba26;
inline constexpr UP IdCallRva=0x3e4bed,IdRva=0x4e7910;
inline constexpr UP MapOwnerRva=0xdf0af0,GroupRouteRva=0x519380,ControllerOwnerRva=0x4ea780;
inline constexpr UP RegisterRva=0x4eaa70,HpMarkRva=0x4eb5d0,ActionMarkRva=0x4e9e10,TransformMarkRva=0x4eade0;
inline constexpr U8 SelectionBytes[]={0x33,0xff,0x48,0x63,0x43,0x10};
inline constexpr U8 IdCallBytes[]={0xe8,0x1e,0x2d,0x10,0};
inline constexpr U8 SelectedContext[]={0x48,0x8d,0x4c,0x24,0x58,0xe8,0x50,0x90,0xf3,0xff,0x90,0x89,0x6c,0x24,0x20,0x44,0x8b,0xcf,0x4c,0x8b,0xc6,0x48,0x8b,0xd3,0x48,0x8b,0xc8,0xe8,0x8a,0x90,0xf3,0xff};
inline constexpr U8 MapOwnerBytes[]={0x48,0x83,0xec,0x28,0x48,0x8d,0x44,0x24,0x30};
inline constexpr U8 GroupRouteBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20};
inline constexpr U8 ControllerOwnerBytes[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20};
// 0x3d3390 "a network NPC": the handle sits in the native synced-NPC group (mapCount + 2). An attacker's damage path only sends
// its hit to the owner (packet 0x0f, 0x437a02 → 0x437bf6) for those or for map-placed ones (chr+0x1f6 bit 2); the owner
// applies it (0x51f1df → 0x519140, which finds ours through world+0x170b8[mapCount + 3]). Ours sit in the debug group, so a
// teammate's hits stayed on its copy (copy at 0 HP, the owner's sinner untouched) until this counts them too.
// Only for that one caller. Counted everywhere, a teammate's copy also went remote in the per-frame update
// 0x3d8ac0 (0x3d8c7f: a net NPC this PC does not own is driven by native sync, its AI object gone) and could not be seen
// (PROXY_TRACK ai=0/1). The other callers (0x3c81cd, 0x3cc31c, 0x3d6bfd, 0x42e61b,
// 0x42e77c, 0x42f2b4, 0x44246f, 0x442e4b) get the game's own answer again.
inline constexpr UP NetNpcRva=0x3d3390,NetNpcHitCallRva=0x437a02;
inline constexpr U8 NetNpcHitCall[]={0xe8,0x89,0xb9,0xf9,0xff,0x84,0xc0,0x0f,0x84};   // call 0x3d3390 ; test al,al ; je
inline constexpr U8 NetNpcBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x41,0x08};   // push rbx ; sub rsp,20 ; mov rax,[rcx+8]
inline constexpr UP NetNpcOffset=0xEC00,NetNpcLimit=0x100;   // near page: 0xE6xx..0xEFxx unused apart from 0xE800 / 0xEA00 (audit)
inline constexpr U8 RegisterBytes[]={0x85,0xd2,0x0f,0x88,0x1a,0x02,0,0,0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x30};
inline constexpr U8 SnapshotMarkBytes[]={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xf9,0x48,0x8b,0xf2};
inline constexpr U8 TransformMarkBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0xfa};
// Core near page 0xF200..0xF7FF (after the ult relay at 0xF000; checked all zero before writing).
inline constexpr UP GateOffset=0xF200,IdRelayOffset=0xF400,MapOwnerOffset=0xF500,GroupRouteOffset=0xF600,ControllerOffset=0xF700,PageEnd=0xF800;
inline constexpr UP OriginalAt=0x40;   // each authority relay: jmp to the callback at +0, the moved prologue + jmp back at +0x40
struct EntityId {U32 low{},high{};};
inline U32 High(U32 group,U32 slot) noexcept {return (((group&0x7fu)<<11)|(slot&0x7ffu))&0x3ffffu;}   // 0x4e7910
inline bool AliasShape(U32 alias) noexcept {return (alias&0xff000000u)==0x7e000000u;}
// The debug group of the live world: its slot table, its manager and the native group number (mapCount + 3).
struct View {UP world{},table{},manager{};U32 group{},occupied{};U64 freeLow{},freeHigh{};bool valid{};};
inline View Inspect(UP world) noexcept {
 View v;v.world=world;
 if(!world||Read<UP>(imageBase+WorldRva)!=world)return v;
 const UP group=world+GroupOffset,description=Read<UP>(world+DescriptionOffset);
 if(Read<UP>(group)!=imageBase+GroupVtable||Read<U32>(group+0x10)!=Slots||!description)return v;
 const U32 maps=Read<U32>(description+0x120,0xffffffffu);if(maps>124)return v;
 v.table=Read<UP>(group+0x18);v.manager=Read<UP>(world+ManagerOffset);if(!v.table)return v;
 v.group=maps+3;
 for(U32 i=0;i<Slots;++i){if(Read<UP>(v.table+i*16)){++v.occupied;continue;}if(i<64)v.freeLow|=U64{1}<<i;else v.freeHigh|=U64{1}<<(i-64);}
 v.valid=true;return v;
}
inline bool Free(const View& v,U32 slot) noexcept {return v.valid&&slot<Slots&&(slot<64?(v.freeLow>>slot)&1:(v.freeHigh>>(slot-64))&1);}
// Characters in the group that carry a shared alias: the sinners and co-op 灵体布莱泽 of a room. Everything else in it is this
// PC's own (solo 灵体布莱泽, 风暴鹰, the player clones of 隐士／执行者, training enemies): id low -1, never matched by Scope or by the native route 0x519380.
inline U32 Shared(const View& v) noexcept {
 U32 n=0;if(v.valid)for(U32 i=0;i<Slots;++i){const UP chr=Read<UP>(v.table+i*16);if(chr&&AliasShape(Read<U32>(chr+0x78)))++n;}return n;
}
// This PC's own characters take the low slots, sinners the high ones. The native sync addresses a character by group and slot
// alone, so an own character here and a sinner's copy on a teammate's PC in the same slot would share one sync record.
inline constexpr U32 LocalSlots=40;
// ---- slot selection + identity during our own construction (game thread)
struct Construction {UP world{},descriptor{},table{};U32 slot{},alias{},group{};bool active{},idBound{},solo{};};   // solo: a sinner of no team (SoloCreate)
inline thread_local Construction construction{};
inline std::atomic<bool> hooked{};
// slot+1 = take this slot; a shared construction whose slot is gone or alias is off is refused (-1), a solo one goes the
// native way (0).
inline U32 Answer(const Construction& c,const View& v) noexcept {
 const bool fits=v.table==c.table&&v.group==c.group&&Free(v,c.slot);
 if(c.solo)return fits?c.slot+1:0u;
 return fits&&AliasShape(c.alias)?c.slot+1:0xffffffffu;
}
inline U32 Select(UP group,UP descriptor) noexcept {
 const auto& c=construction;
 if(!hooked.load(std::memory_order_acquire)||!c.active||descriptor!=c.descriptor||group!=c.world+GroupOffset)return 0;   // 0 = native choice
 return Answer(c,Inspect(c.world));
}
using IdFn=void*(__fastcall*)(void*,const U32*,U32,U32);
inline void* __fastcall Identity(void* output,const U32* low,U32 group,U32 slot) noexcept {
 auto& c=construction;
 if(hooked.load(std::memory_order_acquire)&&c.active&&!c.idBound&&group==c.group&&slot==c.slot&&Read<U32>(reinterpret_cast<UP>(low))==0xffffffffu){
  const auto v=Inspect(c.world);
  if(v.table==c.table&&v.group==group&&Free(v,slot)&&AliasShape(c.alias)){c.idBound=true;return Fn<IdFn>(IdRva)(output,&c.alias,group,slot);}
 }
 return Fn<IdFn>(IdRva)(output,low,group,slot);
}
// The F6 selection gate (DebugSharedSpawnSlotsPatch.h), unchanged: Select(rbx = group, rsi = descriptor); 0 runs the
// moved bytes and goes on natively, -1 takes the native failure exit, slot+1 enters the "slot chosen" path at 0x4aba26.
inline Code SelectionGate(UP fallback,UP selected,UP failed) {
 Code c;c.bytes({0x9c,0x50,0x51,0x52,0x41,0x50,0x41,0x51,0x41,0x52,0x41,0x53,0x48,0x81,0xec,0x80,0,0,0});
 for(U8 i=0;i<6;++i)c.bytes({0xf3,0x0f,0x7f,static_cast<U8>(0x44+(i<<3)),0x24,static_cast<U8>(0x20+i*16)});
 c.bytes({0x48,0x8b,0xcb,0x48,0x8b,0xd6,0x48,0xb8});c.u64(reinterpret_cast<UP>(&Select));
 c.bytes({0xff,0xd0,0x48,0x89,0x84,0x24,0xb0,0,0,0});
 for(U8 i=0;i<6;++i)c.bytes({0xf3,0x0f,0x6f,static_cast<U8>(0x44+(i<<3)),0x24,static_cast<U8>(0x20+i*16)});
 c.bytes({0x48,0x81,0xc4,0x80,0,0,0,0x41,0x5b,0x41,0x5a,0x41,0x59,0x41,0x58,0x5a,0x59,0x58,0x9d,0x85,0xc0});
 const auto normal=c.jcc(0x84);c.bytes({0x83,0xf8,0xff});const auto failure=c.jcc(0x84);
 c.bytes({0xff,0xc8,0x8b,0xf8,0x48,0xc1,0xe0,0x04,0x48,0x8b,0x5b,0x18,0x48,0x03,0xd8});c.absolute(selected);
 c.label(normal,c.b.size());c.b.insert(c.b.end(),std::begin(SelectionBytes),std::end(SelectionBytes));c.absolute(fallback);
 c.label(failure,c.b.size());c.absolute(failed);return c;
}
// ---- alias authority: low32 = alias, next 7 bits = group, bit 40 = this PC owns (the room owner)
inline std::atomic<U64> identity{},reservedLow{},reservedHigh{};
inline std::atomic<UP> liveWorld{},liveManager{};
using MapOwnerFn=U8(__fastcall*)(UP,const U32*);
using GroupRouteFn=int(__fastcall*)(UP,const U32*);
using ControllerOwnerFn=U8(__fastcall*)(UP,const EntityId*);
inline MapOwnerFn originalMapOwner{};inline GroupRouteFn originalGroupRoute{};inline ControllerOwnerFn originalControllerOwner{};
inline U32 KeyGroup(U64 key) noexcept {return static_cast<U32>(key>>32)&0x7fu;}
inline bool Owned(U64 key) noexcept {return (key>>40)&1;}
inline bool Reserved(U32 slot) noexcept {return slot<64?(reservedLow.load(std::memory_order_acquire)>>slot)&1:slot<Slots?(reservedHigh.load(std::memory_order_acquire)>>(slot-64))&1:false;}
inline void Reserve(U32 slot) noexcept {if(slot<64)reservedLow.fetch_or(U64{1}<<slot);else if(slot<Slots)reservedHigh.fetch_or(U64{1}<<(slot-64));}
inline bool Scope(U32 low,U64& key,UP& world) noexcept {
 key=identity.load(std::memory_order_acquire);
 if(!low||low!=static_cast<U32>(key)||!AliasShape(low)||!hooked.load(std::memory_order_relaxed))return false;
 world=liveWorld.load(std::memory_order_acquire);
 return world&&Read<UP>(imageBase+WorldRva)==world;
}
inline U8 __fastcall MapOwner(UP session,const U32* low) noexcept {
 U64 key{};UP world{};
 if(Scope(Read<U32>(reinterpret_cast<UP>(low)),key,world)&&session==Read<UP>(imageBase+SessionRva))return Owned(key)?1u:0u;
 return originalMapOwner?originalMapOwner(session,low):0;
}
inline int __fastcall GroupRoute(UP world,const U32* low) noexcept {
 U64 key{};UP scoped{};
 if(Scope(Read<U32>(reinterpret_cast<UP>(low)),key,scoped)&&world==scoped)return static_cast<int>(KeyGroup(key));
 return originalGroupRoute?originalGroupRoute(world,low):-1;
}
inline U8 __fastcall ControllerOwner(UP manager,const EntityId* id) noexcept {
 const EntityId e=Read<EntityId>(reinterpret_cast<UP>(id));U64 key{};UP world{};
 if(Scope(e.low,key,world)&&manager==liveManager.load(std::memory_order_acquire)){
  if(((e.high>>11)&0x7fu)!=KeyGroup(key)||!Reserved(e.high&0x7ffu))return 0;
  return Owned(key)?1u:0u;
 }
 return originalControllerOwner?originalControllerOwner(manager,id):0;
}
using NetNpcFn=U8(__fastcall*)(UP);
inline NetNpcFn originalNetNpc{};
inline U8 __fastcall NetNpc(UP chr) noexcept {
 if(chr&&reinterpret_cast<UP>(_ReturnAddress())==imageBase+NetNpcHitCallRva+5){   // reached by jumps, so this is the native caller
  const EntityId e=Read<EntityId>(chr+0x78);U64 key{};UP world{};   // ChrIns+0x78/+0x7c = EntityId (SINNER_SHARE_MADE id_at=120)
  if(Scope(e.low,key,world)&&((e.high>>11)&0x7fu)==KeyGroup(key)&&Reserved(e.high&0x7ffu))return 1;
 }
 return originalNetNpc?originalNetNpc(chr):0;
}
inline void Unbind() noexcept {identity.store(0,std::memory_order_release);liveWorld.store(0);liveManager.store(0);reservedLow.store(0);reservedHigh.store(0);}
// ---- per-world state (game thread)
struct Runtime {UP world{},table{},manager{};U32 group{},alias{};bool host{},attached{},refused{},faulted{};U64 usedLow{},usedHigh{},blankLow{},blankHigh{};U32 made{};
 U32 lastUse[Slots]{},clock{};U32 rebinds{},busyAlias{};bool busyHost{};};   // lastUse: clock of the slot's last character in this world (0 = never); used*: sinners only
 // blank*: used by a creation that came back with nothing: nobody ever saw a character there.
inline Runtime rt{};
inline bool Used(U32 slot) noexcept {return slot<64?(rt.usedLow>>slot)&1:slot<Slots?(rt.usedHigh>>(slot-64))&1:true;}
inline void Touch(U32 slot) noexcept {if(slot<Slots)rt.lastUse[slot]=++rt.clock;}
inline bool Blank(U32 slot) noexcept {return slot<64?(rt.blankLow>>slot)&1:slot<Slots?(rt.blankHigh>>(slot-64))&1:false;}
inline void SetBlank(U32 slot,bool on) noexcept {if(slot>=Slots)return;U64& bits=slot<64?rt.blankLow:rt.blankHigh;const U64 bit=U64{1}<<(slot&63);bits=on?bits|bit:bits&~bit;}
inline void Mark(U32 slot) noexcept {if(slot>=Slots)return;if(slot<64)rt.usedLow|=U64{1}<<slot;else rt.usedHigh|=U64{1}<<(slot-64);SetBlank(slot,false);Touch(slot);}
inline void Use(U32 slot) noexcept {Mark(slot);Reserve(slot);}
// The free slot whose last sinner is the oldest: never used first, the highest index on a tie (the native creator fills
// from the low end).
inline U32 OldestFree(const View& v,const U32* lastUse,U32 limit=Slots) noexcept {
 U32 best=NoSlot,at=0xffffffffu;
 for(U32 i=limit;i-->0;)if(Free(v,i)&&lastUse[i]<at){best=i;at=lastUse[i];}
 return best;
}
// A new world (or the first one): forget everything; the old world's characters went with it.
inline void Follow(UP world) noexcept {
 if(world==rt.world)return;
 if(rt.world)Log("SINNER_SHARE_WORLD|old=%p|new=%p|made=%u|alias=%08x|attached=%u",reinterpret_cast<void*>(rt.world),reinterpret_cast<void*>(world),rt.made,rt.alias,unsigned(rt.attached));
 Unbind();rt={};rt.world=world;
}
inline bool Ready() noexcept {return hooked.load(std::memory_order_acquire);}
// A fresh alias for this world: 0x7exxxxxx that no map entity of this world answers to.
inline U32 NewAlias(U32 seed) noexcept {
 if(!Ready()||!rt.world)return 0;
 for(U32 i=0;i<16;++i){
  U32 x=seed*2654435761u+i*40503u+0x9e3779b9u;x^=x>>15;x*=0x2c1b3c6du;x^=x>>12;
  const U32 alias=0x7e000000u|(x&0xffffffu);
  __try{if(originalGroupRoute&&originalGroupRoute(rt.world,&alias)==-1)return alias;}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 }
 return 0;
}
// The highest slot that is empty now and was never used in this world (the native creator fills from the low end). None
// left: the blank one tried longest ago (if the game runs out of character slots,
// failed attempts must not consume all slots permanently).
inline U32 PickSlot(const View& v) noexcept {
 if(!v.valid)return NoSlot;
 for(U32 i=Slots;i-->0;)if(Free(v,i)&&!Used(i))return i;
 U32 best=NoSlot,at=0xffffffffu;for(U32 i=Slots;i-->0;)if(Free(v,i)&&Blank(i)&&rt.lastUse[i]<at){best=i;at=rt.lastUse[i];}
 return best;
}
inline U32 NextSlot() noexcept {return PickSlot(Inspect(rt.world));}
inline bool Adapter(const View& v) noexcept {
 const UP a=Read<UP>(v.manager+0x10+v.group*8);
 return a&&Read<UP>(a+8)==v.world+GroupOffset&&Read<U32>(a+0x10)==Slots&&Read<UP>(a+0x18)&&Read<UP>(a+0x20)&&Read<UP>(a+0x28)&&Read<UP>(a+0x30)&&Read<UP>(a+0x38)&&Read<UP>(a+0x40);
}
// The room owner changed in this world (the host dropped and a teammate became the room owner). Its group
// was attached as a copy holder (host=0), so the sinners it then made were not its own to the game: no AI, nothing driving
// them, they stood still on both PCs. The group stays registered; only our identity (alias + owned bit) is re-keyed, and
// only while no sinner is in the group, so no character ever changes owner under the native update.
enum class Bind:U8 {Same,Rebind,Busy};
inline Bind BindChange(U32 alias,bool host,U32 haveAlias,bool haveHost,U32 sinners) noexcept {
 if(alias==haveAlias&&host==haveHost)return Bind::Same;
 return sinners?Bind::Busy:Bind::Rebind;
}
inline bool Rebind(U32 alias,bool host) noexcept {
 const auto v=Inspect(rt.world);
 const bool same=v.valid&&v.table==rt.table&&v.group==rt.group&&v.manager==rt.manager;
 const U32 sinners=Shared(v);const Bind b=same?BindChange(alias,host,rt.alias,rt.host,sinners):Bind::Busy;
 if(b==Bind::Same)return true;
 if(b==Bind::Busy){
  if(rt.busyAlias!=alias||rt.busyHost!=host){rt.busyAlias=alias;rt.busyHost=host;
   Log("SINNER_SHARE_REBIND|ok=0|why=%s|sinners=%u|occupied=%u|alias=%08x->%08x|host=%u->%u",same?"sinners_left":"group_changed",sinners,v.occupied,rt.alias,alias,unsigned(rt.host),unsigned(host));}
  return false;
 }
 const U32 was=rt.alias;const bool wasHost=rt.host;
 rt.alias=alias;rt.host=host;rt.busyAlias=0;++rt.rebinds;
 identity.store(static_cast<U64>(alias)|(static_cast<U64>(rt.group)<<32)|(host?(U64{1}<<40):0),std::memory_order_release);
 Log("SINNER_SHARE_REBIND|ok=1|alias=%08x->%08x|host=%u->%u|group=%u|made=%u|rebinds=%u",was,alias,unsigned(wasHost),unsigned(host),rt.group,rt.made,rt.rebinds);
 return true;
}
// Registers the debug group with the character sync once per world. This PC's own characters may already be in it : the
// registration (0x4eaa70 -> 0x4e4080 -> 0x4e6230) only makes blank per-slot records and never looks at who is there, so it is the
// same as making them after it, which always happened. Until then the two parked clones of an 执行者 with 影切 refused it for the
// whole run: no sinner on the owner's PC (2.8.2 beta7, 17 reports), invisible sinners on a teammate's.
inline bool Attach(U32 alias,bool host) noexcept {
 if(!Ready()||!AliasShape(alias))return false;
 if(rt.attached)return (rt.alias==alias&&rt.host==host)||Rebind(alias,host);
 if(rt.refused)return false;
 const auto v=Inspect(rt.world);
 auto refuse=[&](const char* why){rt.refused=true;Log("SINNER_SHARE_ATTACH|ok=0|why=%s|group=%u|occupied=%u|alias=%08x|host=%u",why,v.group,v.occupied,alias,unsigned(host));return false;};
 if(!v.valid||!v.manager)return refuse("no_debug_group");
 if(Read<U32>(v.manager+8)<=v.group)return refuse("manager_too_small");
 if(Read<UP>(v.manager+0x10+v.group*8))return refuse("adapter_already_there");
 if(const U32 sinners=Shared(v)){   // not ours yet, so another tool's: try again later
  if(rt.busyAlias!=alias){rt.busyAlias=alias;Log("SINNER_SHARE_ATTACH|ok=0|why=sinners_there|group=%u|sinners=%u|occupied=%u|alias=%08x|host=%u",v.group,sinners,v.occupied,alias,unsigned(host));}
  return false;
 }
 rt.table=v.table;rt.manager=v.manager;rt.group=v.group;rt.alias=alias;rt.host=host;
 liveWorld.store(rt.world);liveManager.store(v.manager);
 identity.store(static_cast<U64>(alias)|(static_cast<U64>(v.group)<<32)|(host?(U64{1}<<40):0),std::memory_order_release);
 bool fault=false;
 __try{Fn<void(__fastcall*)(UP,int,UP)>(RegisterRva)(v.manager,static_cast<int>(v.group),rt.world+GroupOffset);}__except(EXCEPTION_EXECUTE_HANDLER){fault=true;}
 if(fault||!Adapter(v)){Unbind();return refuse(fault?"register_fault":"adapter_missing");}
 rt.attached=true;
 rt.busyAlias=0;Log("SINNER_SHARE_ATTACH|ok=1|group=%u|alias=%08x|host=%u|manager=%p|locals=%u",v.group,alias,unsigned(host),reinterpret_cast<void*>(v.manager),v.occupied);
 return true;
}
// Where the EntityId landed in the actor (diagnostic only; -1 = not within 0x800 bytes).
inline int IdOffset(UP actor,U32 alias,U32 high) noexcept {
 for(int off=0;off+8<=0x800;off+=4)if(Read<U32>(actor+off)==alias&&Read<U32>(actor+off+4)==high)return off;
 return -1;
}
// ---- Cleanup after an exception during character construction
// The ChrIns ctor (0x3c6130) writes itself into its slot entry (0x3c67c1) well before it builds +0x30 (0x3c698b), the
// object the world update reads at 0x4a76b9 (0x51cb66 → 0x3d8ac0 for every slot of every group; empty slots skipped).
// An exception in between used to be swallowed in Construct with the half-made character still in the slot, and the
// next frame crashed. Now it leaves the slot the way the native removal (0x4addb0) ends: the entry reset 0x397bf0
// (flags &= 0xf8, pointer and word cleared), byte-guarded in Prepare. It stays allocated, as running its destructor on
// half-made state is not safe; the world makes no more shared characters; what threw is logged.
inline constexpr UP EntryResetRva=0x397bf0;
inline constexpr U8 EntryResetBytes[]={0x80,0x61,0x0a,0xf8,0x48,0xc7,0x01,0,0,0,0,0x66,0xc7,0x41,0x08,0,0,0xc3};
// What threw: the record, and up to 8 game return addresses on the faulting stack, nearest first (candidates, not frames).
struct Fault {U32 code{},access{};UP at{},target{};std::array<UP,8> calls{};U32 count{};};
inline UP ImageSpan() noexcept {const U32 pe=Read<U32>(imageBase+0x3c);return pe?Read<U32>(imageBase+pe+0x50):0;}   // SizeOfImage
inline int Catch(const EXCEPTION_POINTERS* p,Fault& f) noexcept {
 f={};if(!p)return EXCEPTION_EXECUTE_HANDLER;
 if(const auto* r=p->ExceptionRecord){
  f.code=r->ExceptionCode;f.at=reinterpret_cast<UP>(r->ExceptionAddress);
  if(f.code==EXCEPTION_ACCESS_VIOLATION&&r->NumberParameters>=2){f.access=static_cast<U32>(r->ExceptionInformation[0]);f.target=r->ExceptionInformation[1];}
 }
 const UP span=ImageSpan();
 if(p->ContextRecord&&span)for(UP i=0;i<512&&f.count<f.calls.size();++i){
  const UP value=Read<UP>(p->ContextRecord->Rsp+i*8);
  if(value>imageBase&&value-imageBase<span)f.calls[f.count++]=value-imageBase;
 }
 return EXCEPTION_EXECUTE_HANDLER;
}
inline void Where(UP address,char* out,std::size_t size) noexcept {
 const UP span=ImageSpan();
 if(span&&address>=imageBase&&address-imageBase<span){sprintf_s(out,size,"nightreign+%llx",static_cast<unsigned long long>(address-imageBase));return;}
 HMODULE module{};wchar_t path[MAX_PATH]{};
 if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(address),&module)&&
    GetModuleFileNameW(module,path,MAX_PATH)){
  const wchar_t* name=wcsrchr(path,L'\\');
  sprintf_s(out,size,"%ls+%llx",name?name+1:path,static_cast<unsigned long long>(address-reinterpret_cast<UP>(module)));return;
 }
 sprintf_s(out,size,"%p",reinterpret_cast<void*>(address));
}
// Clears `slot` of the table as 0x397bf0 does; returns the character that was in it once the slot reads empty, else 0.
inline UP Evict(UP table,U32 slot) noexcept {
 if(!table||slot>=Slots)return 0;
 const UP entry=table+slot*16,left=Read<UP>(entry);if(!left)return 0;
 __try{
  auto* flags=reinterpret_cast<volatile U8*>(entry+0xa);*flags=static_cast<U8>(*flags&0xf8u);
  *reinterpret_cast<volatile UP*>(entry)=0;*reinterpret_cast<volatile std::uint16_t*>(entry+8)=0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 return Read<UP>(entry)?0:left;
}
inline void Abandon(U32 slot,U32 number,UP left,const Fault& f) noexcept {
 rt.faulted=true;
 const UP evicted=Evict(rt.table,slot);
 char at[128]{},calls[128]{};Where(f.at,at,sizeof at);
 std::size_t used=0;
 for(U32 i=0;i<f.count&&used+12<sizeof calls;++i){
  const int n=sprintf_s(calls+used,sizeof calls-used,i?",%llx":"%llx",static_cast<unsigned long long>(f.calls[i]));if(n<=0)break;used+=static_cast<std::size_t>(n);
 }
 Log("SINNER_SHARE_FAULT|n=%u|slot=%u|code=%08x|at=%s|access=%u|target=%p|calls=%s|left=%p|evicted=%u|shared_off=1",number,slot,f.code,at,f.access,
  reinterpret_cast<void*>(f.target),calls,reinterpret_cast<void*>(left),unsigned(evicted!=0&&evicted==left));
}
#if ELDENNR_COOP_TEST_BUILD
// ---- 联机 only (CoopTestBuild.h): the construct fault, forced once, to watch the eviction path in game.
// The 2nd shared character this process makes throws inside the native ctor: at 0x3c68c3 (after the slot write 0x3c67c1,
// before +0x30 at 0x3c698b) the relay leaves rax = 0 on the armed thread, so 0x3c68cd `mov rcx,[rax+0x50]` reads 0x50 in
// game code. Every other ctor (other threads, other times) runs the moved instruction and goes on.
namespace fault_test {
inline constexpr UP SiteRva=0x3c68c3,BackRva=0x3c68ca,RelayOffset=0xEA00,RelayLimit=0x80;   // near page 0xEA00: unused (audit)
inline constexpr U8 SiteBytes[]={0x48,0x8b,0x87,0xb8,0x01,0,0,0x8b,0x56,0x54,0x48,0x8b,0x48,0x50};   // mov rax,[rdi+1b8] ; mov edx,[rsi+54] ; mov rcx,[rax+50]
inline constexpr U32 FaultAt=2;
inline volatile U32 armedThread{};
inline std::atomic<bool> ready{};
inline bool fired{};
inline U32 seen{};
inline Code Relay(UP armed,UP back) {
 Code c;c.bytes({0x48,0xb8});c.u64(armed);c.bytes({0x8b,0x00,0x85,0xc0});   // mov rax,&armed ; mov eax,[rax] ; test eax,eax
 const auto off=c.jcc(0x84);                                               // jz normal
 c.bytes({0x65,0x3b,0x04,0x25,0x48,0,0,0});                                // cmp eax,gs:[48] (TEB thread id)
 const auto other=c.jcc(0x85);                                             // jne normal
 c.bytes({0x31,0xc0});c.absolute(back);                                    // xor eax,eax ; back: [rax+50] throws in the ctor
 const auto normal=c.b.size();c.label(off,normal);c.label(other,normal);
 c.bytes({0x48,0x8b,0x87,0xb8,0x01,0,0});c.absolute(back);                 // the moved instruction ; back
 return c;
}
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 if(!ExactGuard(SiteRva,SiteBytes,sizeof SiteBytes)){Log("SINNER_FAULT_TEST|off|native_guard");return false;}
 for(UP i=0;i<RelayLimit;++i)if(memory[RelayOffset+i]){Log("SINNER_FAULT_TEST|off|relay_busy");return false;}
 const Code c=Relay(reinterpret_cast<UP>(&armedThread),imageBase+BackRva);if(c.b.size()>RelayLimit)return false;
 const auto p=JumpPatch(imageBase+SiteRva,SiteBytes,7,start+RelayOffset);if(!p.address)return false;
 memcpy(memory+RelayOffset,c.b.data(),c.b.size());patches.push_back(p);
 Log("SINNER_FAULT_TEST|prepared|site=%llx|share_n=%u",static_cast<unsigned long long>(SiteRva),FaultAt);return true;
}
inline void Commit(bool enabled) noexcept {ready.store(enabled);Log("SINNER_FAULT_TEST|installed=%u",unsigned(enabled));}
// Before a shared construction (game thread): arms the 2nd one of this process, once.
inline bool Arm(U32 number,U32 slot) noexcept {
 if(!ready.load()||fired||++seen!=FaultAt)return false;
 fired=true;armedThread=GetCurrentThreadId();Log("SINNER_FAULT_TEST|armed|n=%u|slot=%u",number,slot);return true;
}
inline void Disarm(bool armed,bool fault) noexcept {armedThread=0;if(armed)Log("SINNER_FAULT_TEST|done|fault=%u",unsigned(fault));}
#ifdef NATIVE_SELFTEST
inline int Fixtures() {
 const Code c=Relay(0x1000,0x2000);
 const U8 tid[]={0x65,0x3b,0x04,0x25,0x48,0,0,0};
 if(c.b.size()>RelayLimit||c.b[0]!=0x48||c.b[1]!=0xb8||std::search(c.b.begin(),c.b.end(),std::begin(tid),std::end(tid))==c.b.end()){printf("SINNER_FAULT_TEST_FIXTURE_FAIL|shape\n");return 1;}
 // both branches land on the moved instruction, which is the site's first 7 bytes
 const auto at=[&](std::size_t fix){std::int32_t d;memcpy(&d,c.b.data()+fix,4);return fix+4+static_cast<std::size_t>(d);};
 const std::size_t normal=at(16),other=at(30);
 if(normal!=other||normal+7+14!=c.b.size()||memcmp(c.b.data()+normal,SiteBytes,7)!=0){printf("SINNER_FAULT_TEST_FIXTURE_FAIL|branches\n");return 2;}
 printf("SINNER_FAULT_TEST_FIXTURES_PASS\n");return 0;
}
#endif
}
#endif
// Makes one character in `slot` with this world's alias. 0 when anything is off; a character that came out anywhere
// else is deleted again at once (it would sync under no shared id).
using EnemyDelete=bool(*)(UP,UP,U64) noexcept;
inline UP Construct(const U8* init,U32 slot,U32 number,EnemyDelete enemyDelete=nullptr) noexcept {
 const auto v=Inspect(rt.world);
 if(!rt.attached||rt.faulted||!v.valid||v.table!=rt.table||v.group!=rt.group||!Free(v,slot))return 0;
 construction={rt.world,reinterpret_cast<UP>(init),rt.table,slot,rt.alias,rt.group,true,false};
 UP actor{};bool fault=false;Fault thrown{};
#if ELDENNR_COOP_TEST_BUILD
 const bool forced=fault_test::Arm(number,slot);
#endif
 __try{actor=sinner_native::Create(rt.world,init);}__except(Catch(GetExceptionInformation(),thrown)){fault=true;}
#if ELDENNR_COOP_TEST_BUILD
 fault_test::Disarm(forced,fault);
#endif
 const bool bound=construction.idBound;construction={};
 const bool fresh=!Used(slot)||Blank(slot);
 Use(slot);
 const UP inSlot=Read<UP>(rt.table+slot*16);
 const int at=actor?IdOffset(actor,rt.alias,High(rt.group,slot)):-1;
 Log("SINNER_SHARE_MADE|n=%u|slot=%u|chr=%p|in_slot=%u|id_bound=%u|id_at=%d|fault=%u|host=%u",number,slot,reinterpret_cast<void*>(actor),unsigned(actor&&inSlot==actor),unsigned(bound),at,unsigned(fault),unsigned(rt.host));
 if(fault){Abandon(slot,number,inSlot,thrown);return 0;}
 if(!actor){   // nothing made and nothing left behind: the owner may take this slot again (never one that held a character)
  if(fresh&&rt.host&&!enemyDelete&&!inSlot)SetBlank(slot,true);
  return 0;
 }
 if(!bound||inSlot!=actor||(enemyDelete&&(Read<U32>(actor+0x78)!=rt.alias||Read<U32>(actor+0x7c)!=High(rt.group,slot)))){
  const auto handle=Read<U64>(actor+8);
  if(!enemyDelete||!enemyDelete(rt.world,actor,handle))(void)sinner_native::Delete(rt.world,actor,handle);
  return 0;
 }
 ++rt.made;return actor;
}
// Solo sinners. The native creator fills the debug group from the low end, so after a corpse was deleted the next
// sinner got its slot back and with it the same handle (chr+8 = 0xffffffff_11000000|slot; logs had n=3 = n=1, n=4 = n=2).
// A dead enemy's orb choices carry its handle (record +0x80, set in 0x5769d0) and 0x57a840 joins a new choice onto the
// newest record with the same handle and owner: a later sinner's choices went into an earlier sinner's orb (only
// the first sinners dropped an orb, two orbs merged). So a solo sinner takes the oldest free slot as well; no alias, so
// Identity leaves the native id alone. Without the hooks, or with no free slot, the native pick as before.
// Not a sinner : a low slot, and it stays free for sinners. Each 风暴鹰 used to spend one of the 76 for good, and after
// that the owner's PC made no more sinners (SINNER_COOP_HOST_OFF why=slots_used_up).
inline UP SoloCreate(UP world,const U8* init,U32 number,bool sinner=false) noexcept {
 View v{};U32 asked=NoSlot;
 if(Ready()&&world){Follow(world);v=Inspect(rt.world);if(v.valid){if(!sinner)asked=OldestFree(v,rt.lastUse,LocalSlots);if(asked==NoSlot)asked=OldestFree(v,rt.lastUse);}}
 if(asked!=NoSlot)construction={rt.world,reinterpret_cast<UP>(init),v.table,asked,0,v.group,true,false,true};
 UP actor{};
 __try{actor=sinner_native::Create(world,init);}__finally{construction={};}
 U32 slot=NoSlot;
 if(actor&&v.valid)for(U32 i=0;i<Slots;++i)if(Read<UP>(v.table+i*16)==actor){slot=i;if(sinner)Mark(i);else Touch(i);break;}
 Log("SINNER_SOLO_SLOT|n=%u|asked=%u|slot=%u|chr=%p|handle=%llx|sinner=%u",number,asked,slot,reinterpret_cast<void*>(actor),
  static_cast<unsigned long long>(actor?Read<std::uint64_t>(actor+8):0),unsigned(sinner));
 return actor;
}
// Owner: push this character's current transform, action and HP to everyone (late view: a teammate just made its copy).
inline bool Publish(U32 slot) noexcept {
 if(!rt.attached||!rt.host||slot>=Slots)return false;
 const EntityId id{rt.alias,High(rt.group,slot)};
 __try{
  Fn<void(__fastcall*)(UP,const EntityId*)>(HpMarkRva)(rt.manager,&id);
  Fn<void(__fastcall*)(UP,const EntityId*)>(ActionMarkRva)(rt.manager,&id);
  Fn<void(__fastcall*)(UP,const EntityId*)>(TransformMarkRva)(rt.manager,&id);
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return true;
}
// Is this native write path still ours? (Another DLL hooking the same entry after us would show here.)
inline bool StillHooked() noexcept {return Read<U8>(imageBase+SelectionRva)==0xE9&&Read<U8>(imageBase+MapOwnerRva)==0xE9&&Read<U8>(imageBase+GroupRouteRva)==0xE9&&Read<U8>(imageBase+ControllerOwnerRva)==0xE9&&Read<U8>(imageBase+NetNpcRva)==0xE9;}
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 struct G {UP rva;const U8* b;std::size_t n;};
 const G guards[]={{SelectionRva,SelectionBytes,sizeof SelectionBytes},{IdCallRva,IdCallBytes,sizeof IdCallBytes},{SelectedRva,SelectedContext,sizeof SelectedContext},
  {MapOwnerRva,MapOwnerBytes,sizeof MapOwnerBytes},{GroupRouteRva,GroupRouteBytes,sizeof GroupRouteBytes},{ControllerOwnerRva,ControllerOwnerBytes,sizeof ControllerOwnerBytes},
  {RegisterRva,RegisterBytes,sizeof RegisterBytes},{HpMarkRva,SnapshotMarkBytes,sizeof SnapshotMarkBytes},{ActionMarkRva,SnapshotMarkBytes,sizeof SnapshotMarkBytes},
  {TransformMarkRva,TransformMarkBytes,sizeof TransformMarkBytes},{EntryResetRva,EntryResetBytes,sizeof EntryResetBytes},{NetNpcRva,NetNpcBytes,sizeof NetNpcBytes},
  {NetNpcHitCallRva,NetNpcHitCall,sizeof NetNpcHitCall}};
 for(const auto& g:guards)if(!ExactGuard(g.rva,g.b,g.n)){Log("SINNER_SHARE_DISABLED|native_guard=%llx",static_cast<unsigned long long>(g.rva));return false;}
 for(UP o=GateOffset;o<PageEnd;++o)if(memory[o]){Log("SINNER_SHARE_DISABLED|near_page_in_use=%llx",static_cast<unsigned long long>(o));return false;}
 for(UP o=NetNpcOffset;o<NetNpcOffset+NetNpcLimit;++o)if(memory[o]){Log("SINNER_SHARE_DISABLED|near_page_in_use=%llx",static_cast<unsigned long long>(o));return false;}
 const Code gate=SelectionGate(imageBase+SelectionFallbackRva,imageBase+SelectedRva,imageBase+SelectionFailedRva);
 if(gate.b.size()>IdRelayOffset-GateOffset)return false;
 Code relay;relay.absolute(reinterpret_cast<UP>(&Identity));
 auto selection=JumpPatch(imageBase+SelectionRva,SelectionBytes,sizeof SelectionBytes,start+GateOffset);
 auto id=JumpPatch(imageBase+IdCallRva,IdCallBytes,sizeof IdCallBytes,start+IdRelayOffset);
 if(!selection.address||!id.address)return false;
 id.after[0]=0xE8;   // stays a call: into the relay, which jumps to Identity
 std::vector<Patch> staged{selection,id};
 memcpy(memory+GateOffset,gate.b.data(),gate.b.size());memcpy(memory+IdRelayOffset,relay.b.data(),relay.b.size());
 auto add=[&](UP rva,const U8* before,std::size_t size,UP offset,UP callback){
  Code jump;jump.absolute(callback);Code original;original.b.assign(before,before+size);original.absolute(imageBase+rva+size);
  auto p=JumpPatch(imageBase+rva,before,size,start+offset);if(!p.address)return false;
  memcpy(memory+offset,jump.b.data(),jump.b.size());memcpy(memory+offset+OriginalAt,original.b.data(),original.b.size());staged.push_back(p);return true;
 };
 if(!add(MapOwnerRva,MapOwnerBytes,sizeof MapOwnerBytes,MapOwnerOffset,reinterpret_cast<UP>(&MapOwner))
  ||!add(GroupRouteRva,GroupRouteBytes,sizeof GroupRouteBytes,GroupRouteOffset,reinterpret_cast<UP>(&GroupRoute))
  ||!add(ControllerOwnerRva,ControllerOwnerBytes,sizeof ControllerOwnerBytes,ControllerOffset,reinterpret_cast<UP>(&ControllerOwner))
  ||!add(NetNpcRva,NetNpcBytes,sizeof NetNpcBytes,NetNpcOffset,reinterpret_cast<UP>(&NetNpc)))return false;
 originalMapOwner=reinterpret_cast<MapOwnerFn>(start+MapOwnerOffset+OriginalAt);
 originalGroupRoute=reinterpret_cast<GroupRouteFn>(start+GroupRouteOffset+OriginalAt);
 originalControllerOwner=reinterpret_cast<ControllerOwnerFn>(start+ControllerOffset+OriginalAt);
 originalNetNpc=reinterpret_cast<NetNpcFn>(start+NetNpcOffset+OriginalAt);
 patches.insert(patches.end(),staged.begin(),staged.end());return true;
}
inline void Commit(bool enabled) noexcept {
 hooked.store(enabled,std::memory_order_release);if(!enabled){Unbind();construction={};}
 Log("SINNER_SHARE_STATUS|installed=%u|near=%llx..%llx",unsigned(enabled),static_cast<unsigned long long>(GateOffset),static_cast<unsigned long long>(PageEnd));
}
}
