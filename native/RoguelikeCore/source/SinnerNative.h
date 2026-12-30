#pragma once
#include <cmath>
#include <cstddef>
// Natives for the 罪人 invasion. Ported from the F6 unit / enemy-creator
// controllers that the invasion used while it lived in the test runtime; only what the invasion calls, renamed so the
// Core carries no F6 code. Every game function is byte-guarded once (Abi) before the invasion arms.
namespace sinner_native {
// Plain storage; every native call writes into an alignas(16) local.
struct Position {float x{},y{},z{},w{1};};
inline bool Finite(const Position& p) noexcept {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::fabs(p.x)<100000&&std::fabs(p.y)<100000&&std::fabs(p.z)<100000;}
struct Identity {
 UP world{},actor{},vtable{},modules{},battle{},controller{},behavior{},profile{},ai{},agent{};
 std::uint64_t handle{};
 U32 model{},npc{};
};
struct Reading {Identity identity{};Position point{};U32 hp{},maximumHp{},currentAction{};bool valid{},local{},aiKnown{},aiEnabled{};};
inline constexpr UP EnemyVtable=0x2c18120,PlayerVtable=0x2c307f8;
inline constexpr UP BattleVtable=0x2c10b88,BehaviorVtable=0x2c0fef0,ClipVtable=0x2e26d50;
inline constexpr UP WorldRva=0x3c0f0a8,WorldMapRva=0x3c123f8,ResolverRva=0x518f30;
inline constexpr UP ModelRva=0x3ced70,PositionRva=0x3d0e60,RotationRva=0x3ceb20;
inline constexpr UP HpRva=0x426b00,ActionIndexRva=0x402890,ActionIdRva=0x402530,ActionStartRva=0x3ffa80,ActionStopRva=0x3ffd00;
inline constexpr UP AiObjectRva=0x27aec0,AiEnableRva=0x3cdcd0;
inline constexpr UP AnimationVariableRva=0xd46540,AnimationNodeRva=0xd46510,AnimationBaseRva=0xd50db0;
inline constexpr UP AnimationClipBaseRva=0xd4fa80,AnimationClipRva=0xd4f7a0,AnimationNamesRva=0x398bf28;
inline constexpr UP WarpContextRva=0x3c3c60,WarpSubmitRva=0x3c1e30;
inline constexpr UP CreatorRva=0x5180b0,RemoveEffectRva=0x504e80,DeleteRva=0x51b2b0;
struct Guard {UP rva;std::array<U8,24> bytes;};
// Same bytes the F6 controllers guard on this exe build (NR 9545e873).
inline constexpr Guard Guards[]={
 {0x27aec0,{0x48,0x83,0xec,0x28,0x48,0x85,0xc9,0x74,0x1a,0x48,0x8b,0x01,0xff,0x90,0xf8,0x01,0x00,0x00,0x48,0x85,0xc0,0x74,0x0c,0x48}},
 {0x3cdcd0,{0x48,0x8b,0x41,0x60,0xc0,0xe2,0x05,0x80,0xa0,0xf0,0x00,0x00,0x00,0xdf,0x08,0x90,0xf0,0x00,0x00,0x00,0xc3,0x48,0x8b,0xda}},
 {0x518f30,{0x48,0x89,0x5c,0x24,0x18,0x56,0x48,0x83,0xec,0x20,0x83,0x3a,0xff,0x48,0x8b,0xda,0x48,0x8b,0xf1,0x0f,0x84,0xce,0x00,0x00}},
 {0x3ced70,{0x8b,0x81,0xb0,0x01,0x00,0x00,0x89,0x02,0x48,0x8b,0xc2,0xc3,0x90,0x48,0x8d,0x64,0x8b,0x81,0xb0,0x01,0x00,0x00,0x89,0x02}},
 {0x3d0e60,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0xde,0xae,0xfc,0xff,0x48,0x8b,0xc3,0x48,0x83,0xc4}},
 {0x3ceb20,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0x8e,0xd0,0xfc,0xff,0x48,0x8b,0xc3,0x48,0x83,0xc4}},
 {0x426b00,{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x18,0x48,0x89,0x74,0x24,0x20,0x89,0x54,0x24,0x10,0x57,0x48,0x83,0xec,0x30}},
 {0x402890,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xda,0xe8,0x82,0x98,0x02,0x00,0x48,0x8b,0xc8,0xe8,0xfa,0xce,0xfc,0xff,0x48,0x85}},
 {0x402530,{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x41,0x8b,0xf8,0xc7,0x02,0xff,0xff,0xff,0xff,0x48,0x8b,0xda,0xe8,0xd5}},
 {0x3ffa80,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0xc6,0x41,0x7c,0x00,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x38,0x8b}},
 {0x3ffd00,{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x33,0xff,0x90,0x83,0x7b,0x14,0x01,0x7c,0x14,0x48,0x8b}},
 {0xd46540,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xda,0x49,0x8b,0xd0,0x48,0x8b,0xcb,0xe8,0x1c,0x9a,0x00,0x00,0x48,0x8b,0xc3,0x48}},
 {0xd46510,{0x40,0x53,0x48,0x83,0xec,0x20,0x41,0x8b,0xc0,0x48,0x8b,0xda,0x4c,0x8b,0xc1,0x8b,0xd0,0x48,0x8b,0xcb,0xe8,0xb7,0xa5,0x00}},
 {0xd50db0,{0xe9,0xbc,0xdc,0x6d,0x05,0x4c,0x89,0x73,0x08,0x48,0x83,0xe7,0x80,0x49,0x03,0xfe,0x48,0x89,0x7b,0x10,0x48,0xc1,0xe6,0x07}},
 {0xd4fa80,{0xe9,0xa8,0x4c,0x3a,0x06,0x48,0x8b,0x8e,0x18,0x02,0x00,0x00,0x4c,0x8d,0x45,0xd0,0x4c,0x8b,0x75,0x48,0x48,0x8d,0x55,0x40}},
 {0xd4f7a0,{0xe9,0xa7,0x5e,0x08,0x05,0x48,0x89,0x4c,0x24,0x08,0x53,0x48,0x83,0xec,0x20,0x48,0x8d,0x59,0x08,0x48,0x89,0x5c,0x24,0x38}},
 {0x3c3c60,{0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x50,0x48,0x8d,0x05,0x47,0x76,0x84,0x02,0x0f,0x29,0x7c,0x24,0x40,0x48,0x89}},
 {0x3c1e30,{0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x0f,0x29,0x7c,0x24,0x70,0x44,0x0f,0x29,0x44,0x24,0x60}},
 {0x51b2b0,{0x48,0x85,0xd2,0x0f,0x84,0x28,0x02,0x00,0x00,0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20}},   // Delete
};
// Creator: the descriptor reproduces the real CSDebugChrCreator constructor and its embedded 32-wchar name buffer.
inline constexpr std::size_t InitBytes=0xe0;
inline constexpr U8 CreatorEntry[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x50,0x48,0x8b,0xf9};
inline constexpr U8 PlayerBranch[]={0x40,0x38,0xb3,0xcc,0x00,0x00,0x00};
inline constexpr U8 PlayerProfile[]={0x8b,0x93,0xd0,0x00,0x00,0x00};
inline constexpr U8 ProfileCreate[]={0xe8,0x90,0x98,0xe1,0xff};
inline constexpr U8 ProfileLoad[]={0xe8,0x2f,0xd9,0xe1,0xff};
inline constexpr U8 PlayerCreate[]={0xe8,0xc7,0x19,0x28,0x00};
inline constexpr U8 RemoveEffectBytes[]={0x48,0x83,0xec,0x28,0x8b,0xc2,0x48,0x8b,0x51,0x08,0x48,0x85,0xd2,0x74,0x0f,0x90,0x39,0x42,0x08,0x74,0x10,0x48,0x8b,0x52,0x38,0x48,0x85,0xd2,0x75,0xf2,0x32,0xc0,0x48,0x83,0xc4,0x28,0xc3,0x41,0xb0,0x01,0xe8,0x03,0x67,0x00,0x00,0xb0,0x01,0x48,0x83,0xc4,0x28,0xc3};
// Block of a character (Detach below): the getters, and the three callers that read the block object (each tests it).
inline constexpr UP BlockGetterRva=0x426e20,BlockIdGetterRva=0x426ef0;
inline constexpr U8 BlockGetter[]={0x48,0x8b,0x41,0x78,0xc3};                                       // mov rax,[rcx+78] ; ret
inline constexpr U8 BlockIdGetter[]={0x8b,0x81,0x80,0x00,0x00,0x00,0x89,0x02,0x48,0x8b,0xc2,0xc3};   // mov eax,[rcx+80] ; ...
inline constexpr U8 BlockFrameUse[]={0xe8,0x16,0x58,0x04,0x00,0x48,0x85,0xc0,0x74,0x38};             // 0x3e1605: call ; test ; je
inline constexpr U8 BlockMatchUse[]={0xe8,0xcd,0x2d,0xf5,0xff,0x48,0x85,0xc0,0x74,0x08};             // 0x4d404e
inline constexpr U8 BlockPacketUse[]={0xe8,0xb7,0x2c,0xf3,0xff,0x48,0x85,0xc0,0x0f,0x84};            // 0x4f4164
// Placement point (Placement below): the sync's transform writer, the teammate side that adds it back, the re-centre.
inline constexpr UP PlacementSendRva=0xde5d14,PlacementTakeRva=0x3af91d,PlacementShiftRva=0x3d7afa;
inline constexpr U8 PlacementSend[]={0xf3,0x0f,0x5c,0x87,0x88,0,0,0,0xf3,0x0f,0x5c,0x97,0x80,0,0,0,0xf3,0x0f,0x5c,0x8f,0x84,0,0,0};   // subss [chr+88/80/84]
inline constexpr U8 PlacementTake[]={0xf3,0x0f,0x58,0xb0,0x80,0,0,0};                               // addss xmm6,[chr+80]
inline constexpr U8 PlacementShift[]={0xf3,0x0f,0x10,0x81,0x80,0,0,0};                              // movss xmm0,[chr+80]
// The add the game uses for an effect a teammate sent (0x3C8A40 = 0x3C80A0 with r9b 1): put on here, never sent, no owner
// check. Since build5 the sinners pass 0x3d3390 (SinnerShare NetNpc), so the plain add 0x3C7FD0 asks who owns the character
// before it puts on a synced row (877801 is one), and a teammate's copy belongs to the room owner. Since NetNpc
// answers only the hit path, so that add would work again; kept, as nothing here should travel.
inline constexpr UP ReceivedApplyRva=0x3c8a40;
inline constexpr U8 ReceivedApplyEntry[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x10,0x57,0x48,0x81,0xec,0xe0,0x00,0x00,0x00};
inline constexpr U8 ReceivedApplyFlag[]={0x41,0xb1,0x01};   // +0x68: mov r9b,1
inline bool Same(UP rva,const U8* bytes,std::size_t size) noexcept {return !memcmp(reinterpret_cast<const void*>(imageBase+rva),bytes,size);}
// 0 = every guard matches, else the first rva that does not.
inline UP Abi() noexcept {
 __try {
  for(const auto& g:Guards)if(!Same(g.rva,g.bytes.data(),g.bytes.size()))return g.rva;
  if(!Same(CreatorRva,CreatorEntry,sizeof CreatorEntry))return CreatorRva;
  if(!Same(0x3e4ce7,PlayerBranch,sizeof PlayerBranch))return 0x3e4ce7;
  if(!Same(0x3e4d19,PlayerProfile,sizeof PlayerProfile))return 0x3e4d19;
  if(!Same(0x3e4cfb,ProfileCreate,sizeof ProfileCreate))return 0x3e4cfb;
  if(!Same(0x3e4d3c,ProfileLoad,sizeof ProfileLoad))return 0x3e4d3c;
  if(!Same(0x3e4e24,PlayerCreate,sizeof PlayerCreate))return 0x3e4e24;
  if(!Same(RemoveEffectRva,RemoveEffectBytes,sizeof RemoveEffectBytes))return RemoveEffectRva;
  if(!Same(ReceivedApplyRva,ReceivedApplyEntry,sizeof ReceivedApplyEntry)||!Same(ReceivedApplyRva+0x68,ReceivedApplyFlag,sizeof ReceivedApplyFlag))return ReceivedApplyRva;
  if(!Same(BlockGetterRva,BlockGetter,sizeof BlockGetter))return BlockGetterRva;
  if(!Same(BlockIdGetterRva,BlockIdGetter,sizeof BlockIdGetter))return BlockIdGetterRva;
  if(!Same(0x3e1605,BlockFrameUse,sizeof BlockFrameUse))return 0x3e1605;
  if(!Same(0x4d404e,BlockMatchUse,sizeof BlockMatchUse))return 0x4d404e;
  if(!Same(0x4f4164,BlockPacketUse,sizeof BlockPacketUse))return 0x4f4164;
  if(!Same(PlacementSendRva,PlacementSend,sizeof PlacementSend))return PlacementSendRva;
  if(!Same(PlacementTakeRva,PlacementTake,sizeof PlacementTake))return PlacementTakeRva;
  if(!Same(PlacementShiftRva,PlacementShift,sizeof PlacementShift))return PlacementShiftRva;
  return 0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return 1;}
}
template<class T>void Put(U8* b,std::size_t offset,T value) noexcept {memcpy(b+offset,&value,sizeof(value));}
// An EnemyIns-free player-type invader: cc=1 with a CharaInit profile (SmallbaseInvationNpcParam sets and the new designs).

// ctor 0x427fb0 reads its part tables at +0x708+cat*16 (0xe3d910 / 0xe3d6c0). On a PlayerIns that is +0x710 near-death,
// +0x714 gauge, +0x730 level: downed or dead, it reads as a table and 0xe3d6ec faults on 0x4000001 (阿梓房: a
// teammate down, every copy after it faulted and the shared slots went off). Null = the creator's own path: name number
// from 9000 (0x4ac7b0), no block object (+0x78 stays 0, what Detach makes anyway), not marked map-placed (chr+0x1f6).
inline void Fill(U8* init,U32 npc,U32 think,U32 profile,U32 map,Position p,float yaw) noexcept {
 memset(init,0,InitBytes);p.w=1.0F;Put(init,0,p);
 Put(init,0x10,Position{0.0F,yaw,0.0F,0.0F});   // native Euler rotation
 Put(init,0x20,Position{1,1,1,1});Put(init,0x30,Position{1,1,1,1});   // both native scale vectors
 Put(init,0x40,npc);Put(init,0x44,think);Put(init,0x48,0xFFFFFFFFu);Put(init,0x4c,0xFFFFFFFFu);
 auto name=reinterpret_cast<wchar_t*>(init+0x50);swprintf_s(name,32,L"c%04u",0u);
 // Native reserve(31): bit 1 = embedded buffer in use, data = self+0x50, length 5, capacity 31, fixed storage.
 init[0x91]=2;Put(init,0x98,reinterpret_cast<UP>(name));Put<std::uint64_t>(init,0xa8,5);Put<std::uint64_t>(init,0xb0,31);init[0xb8]=1;
 Put(init,0xc8,map);Put<U32>(init,0xd4,6);   // +0xc0 stays 0 (see above)
 init[0xcc]=1;Put(init,0xd0,profile);
}
// The block a character made here belongs to = the world map's current one; ReadRewardMap only without a world map.
// 0x1fe1d0 is 0xffffffff all through a normal expedition, but on a teammate back in after a crash it held one m60 tile
// from the drop to the nightlord's arena (咕咕咕咕咕: 3c2d2520 while they walked 3c2a2620 .. 3c2b2420 and m19), and
// every copy made with it was switched off (TRACK ai=0/1: not drawn, not hit). The overlay fix (MakeMap) keeps it as m60.
inline U32 Map() noexcept {
 const UP worldMap=Read<UP>(imageBase+WorldMapRva);
 return worldMap?Read<U32>(worldMap+0x2c):ReadRewardMap();
}
inline UP World() noexcept {return Read<UP>(imageBase+WorldRva);}
inline bool SetBit(UP address,U8 bit,bool enabled) noexcept {
 __try {auto* value=reinterpret_cast<U8*>(address);*value=static_cast<U8>((*value&~bit)|(enabled?bit:0));return (*value&bit)==(enabled?bit:0);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool SetValue(UP address,U32 value) noexcept {
 __try {*reinterpret_cast<U32*>(address)=value;return Read<U32>(address,~value)==value;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline UP Resolve(UP world,std::uint64_t handle) noexcept {
 if(!world||world!=World()||static_cast<U32>(handle)==0xffffffffu)return 0;
 return Fn<UP(__fastcall*)(const void*,const std::uint64_t*)>(ResolverRva)(reinterpret_cast<const void*>(world),&handle);
}
inline Position CurrentPoint(UP actor) noexcept {alignas(16) Position p{};p.x=NAN;Fn<void*(__fastcall*)(void*,Position*)>(PositionRva)(reinterpret_cast<void*>(actor),&p);return p;}
inline float Yaw(UP actor) noexcept {alignas(16) Position rotation{};Fn<void*(__fastcall*)(void*,Position*)>(RotationRva)(reinterpret_cast<void*>(actor),&rotation);return rotation.y;}
// The behavior helper selects W_AnimeTest1/2; read the real hkbClipGenerator animation index.
inline UP ActionClip(const Identity& t) noexcept {
 if(!t.behavior||Read<UP>(t.behavior+8)!=t.actor)return 0;
 const UP helper=t.behavior+0x1800,havok=Read<UP>(t.behavior+0x10);
 if(Read<UP>(helper+8)!=t.actor||!havok||Read<U32>(helper+0x14)!=2)return 0;
 const U32 bank=Read<U32>(helper+0x144,0xffffffffu);if(bank>1)return 0;
 const UP name=Read<UP>(imageBase+AnimationNamesRva+bank*8);if(!name)return 0;
 U32 variable=0xffffffffu;Fn<void*(__fastcall*)(void*,U32*,const wchar_t*)>(AnimationVariableRva)(reinterpret_cast<void*>(havok),&variable,reinterpret_cast<const wchar_t*>(name));
 if(variable==0xffffffffu)return 0;
 alignas(16) U8 node[0x20]{};Fn<void*(__fastcall*)(void*,void*,U32)>(AnimationNodeRva)(reinterpret_cast<void*>(havok),node,variable);
 UP base{},clipBase{},clip{};
 Fn<void*(__fastcall*)(const void*,UP*)>(AnimationBaseRva)(node,&base);if(!base)return 0;
 Fn<void*(__fastcall*)(const UP*,UP*)>(AnimationClipBaseRva)(&base,&clipBase);if(!clipBase)return 0;
 Fn<void*(__fastcall*)(UP*,void*,const UP*)>(AnimationClipRva)(&clip,reinterpret_cast<void*>(havok),&clipBase);
 return clip&&Read<UP>(clip)==imageBase+ClipVtable?clip:0;
}
inline bool ActionObserved(const Identity& t,U32 id) noexcept {
 const UP clip=ActionClip(t);if(!clip)return false;
 const U32 index=Read<std::uint16_t>(clip+0xc6,0xffff);if(index==0xffff)return false;
 U32 logicalId=0xffffffffu;
 Fn<void*(__fastcall*)(void*,U32*,int)>(ActionIdRva)(reinterpret_cast<void*>(t.behavior),&logicalId,static_cast<int>(index));
 return logicalId==id;
}
inline bool ReadAi(Identity& t,bool& enabled) noexcept {
 t.ai=Fn<UP(__fastcall*)(void*)>(AiObjectRva)(reinterpret_cast<void*>(t.actor));
 t.agent=t.ai?Read<UP>(t.ai+0xc950):0;
 enabled=(Read<U8>(t.controller+0xf0)&0x20)!=0;return t.ai&&t.agent;
}
inline bool Ai(const Identity& t,bool enabled) noexcept {
 if(!t.ai||!t.agent||Read<UP>(t.ai+0xc950)!=t.agent)return false;
 Fn<void(__fastcall*)(void*,bool)>(AiEnableRva)(reinterpret_cast<void*>(t.actor),enabled);
 return ((Read<U8>(t.controller+0xf0)&0x20)!=0)==enabled;
}
inline Reading InspectActor(UP world,UP actor) noexcept {
 Reading r{};if(!actor||!world||world!=World())return r;
 auto& t=r.identity;t.world=world;t.actor=actor;t.vtable=Read<UP>(actor);
 if(t.vtable!=imageBase+EnemyVtable&&t.vtable!=imageBase+PlayerVtable)return r;
 t.handle=Read<std::uint64_t>(actor+8,~std::uint64_t{});if(Resolve(world,t.handle)!=actor)return r;
 t.modules=Read<UP>(actor+0x1b8);t.battle=Read<UP>(t.modules);t.controller=Read<UP>(actor+0x60);t.behavior=Read<UP>(t.modules+0x28);
 if(!t.modules||!t.battle||!t.controller||Read<UP>(t.battle)!=imageBase+BattleVtable||Read<UP>(t.battle+8)!=actor||Read<UP>(t.controller+0x10)!=actor)return r;
 if(t.behavior&&(Read<UP>(t.behavior)!=imageBase+BehaviorVtable||Read<UP>(t.behavior+8)!=actor))return r;
 r.local=actor==LocalPlayer();
 if(t.vtable==imageBase+PlayerVtable){t.profile=Read<UP>(actor+0x5a0);if(!t.profile||(r.local?t.profile!=LocalData():t.profile==LocalData()))return r;}
 t.model=0xffffffffu;Fn<void*(__fastcall*)(void*,U32*)>(ModelRva)(reinterpret_cast<void*>(actor),&t.model);if(t.model==0xffffffffu||t.model>99999)return r;
 t.npc=Read<U32>(actor+0x68);r.hp=Read<U32>(t.battle+0x140);r.maximumHp=Read<U32>(t.battle+0x144);
 r.point=CurrentPoint(actor);if(!Finite(r.point)||!r.maximumHp||r.maximumHp>100000000||r.hp>r.maximumHp)return r;
 r.aiKnown=ReadAi(t,r.aiEnabled);
 if(t.behavior){const UP helper=t.behavior+0x1800;const U32 requested=Read<U32>(helper+0x24);if(ActionObserved(t,requested))r.currentAction=requested;}
 r.valid=true;return r;
}
inline Reading ReadActor(UP world,UP actor) noexcept {__try{return InspectActor(world,actor);}__except(EXCEPTION_EXECUTE_HANDLER){return {};}}
inline bool Hp(const Identity& t,U32 amount) noexcept {Fn<void(__fastcall*)(void*,int,bool)>(HpRva)(reinterpret_cast<void*>(t.battle),static_cast<int>(amount),false);return Read<U32>(t.battle+0x140,~amount)==amount;}
inline bool Action(const Identity& t,U32 id) noexcept {
 if(!t.behavior||Read<UP>(t.behavior+8)!=t.actor||(Read<U8>(t.actor+0x551)&1))return false;
 const UP helper=t.behavior+0x1800;if(Read<UP>(helper+8)!=t.actor||Read<U32>(helper+0x14)!=0)return false;
 const int index=Fn<int(__fastcall*)(void*,const U32*)>(ActionIndexRva)(reinterpret_cast<void*>(t.behavior),&id);if(index<0||index>32767)return false;
 const U32 prior=Read<U32>(helper+0x24);const U8 loop=Read<U8>(helper+0x34);
 if(!SetValue(helper+0x24,id)||!SetBit(helper+0x34,0xff,false))return false;
 const bool accepted=Fn<bool(__fastcall*)(void*)>(ActionStartRva)(reinterpret_cast<void*>(helper));
 if(!accepted){(void)SetValue(helper+0x24,prior);__try{*reinterpret_cast<U8*>(helper+0x34)=loop;}__except(EXCEPTION_EXECUTE_HANDLER){}return false;}
 if(ActionObserved(t,id))return true;
 Fn<void(__fastcall*)(void*)>(ActionStopRva)(reinterpret_cast<void*>(helper));
 (void)SetValue(helper+0x24,prior);__try{*reinterpret_cast<U8*>(helper+0x34)=loop;}__except(EXCEPTION_EXECUTE_HANDLER){}
 return false;
}
inline int ActionIndex(UP behavior,U32 id) noexcept {return Fn<int(__fastcall*)(void*,const U32*)>(ActionIndexRva)(reinterpret_cast<void*>(behavior),&id);}
// The marker warp (context 0x3c3c60, submit 0x3c1e30; mode 1/1 places on the request frame). The first float is how long
// the controller holds the character: 0.001 s ([[native-warp-lock-duration]]).
// `hold`: for a character we place on every frame. The controller update (0x3c2100) that places it also keeps +0x68 set
// for the rest of that frame, so a caller that waits for it gets in on every second frame only, and on the others gravity,
// the clip's root motion and the native turn move the character (the storm hawk's constant twitch). With hold the
// new request replaces the placed one; a request that has not been placed yet (+0x6a) is simply updated.
inline bool WarpTo(const Identity& t,const Position& at,const Position& rotation,bool hold=false) noexcept {
 const UP control=Read<UP>(t.controller+0xd0);if(!control||(!hold&&Read<U8>(control+0x68))||(Read<U8>(t.actor+0x551)&1))return false;
 alignas(16) Position r=rotation,target{at.x,at.y,at.z,1.0F};
 alignas(16) U8 context[0x40]{};
 Fn<void*(__fastcall*)(void*,const Position*,const Position*,U32,U32,float,float)>(WarpContextRva)(context,&target,&r,1,1,0.001F,1.0F);
 Fn<void(__fastcall*)(void*,const void*)>(WarpSubmitRva)(reinterpret_cast<void*>(control),context);
 return Read<U8>(control+0x6a)!=0;
}
inline UP Create(UP world,const U8* init) noexcept {return Fn<UP(__fastcall*)(void*,const void*)>(CreatorRva)(reinterpret_cast<void*>(world),init);}
// The NpcParam row a character was made from: ChrIns+0x68, written once by the base ctor (0x3c61c5) from the create
// request (+0x40). +0x70 is the character type, 5 for everything the creator makes, never the row.
inline constexpr UP NpcRowOffset=0x68;
inline U32 NpcRow(UP chr) noexcept {return Read<U32>(chr+NpcRowOffset);}
// The character's data module (slot 0 of [chr+0x1b8], BattleVtable; HP at +0x140): +0x60 the MSB part it was made for
// (create request +0xc0, null since: Fill), +0x78 the object of the block it was made in (looked up only with a
// part: null for ours), +0x80 that block's id (0x3cXXZZLL on the field, the request's map). Its ctor (0x427fb0, store at
// 0x428136) sets them once; nothing moves them. ChrIns+0x78/+0x7c is the EntityId, not the block (the
// Block(chr+0x80) read the word after the EntityId, so every tile it logged was a fallback).
inline UP DataModule(UP chr) noexcept {
 const UP modules=chr?Read<UP>(chr+0x1b8):0,d=modules?Read<UP>(modules):0;
 return d&&Read<UP>(d)==imageBase+BattleVtable&&Read<UP>(d+8)==chr?d:0;
}
inline U32 Block(UP chr) noexcept {const UP d=DataModule(chr);return d?Read<U32>(d+0x80,0xffffffffu):0xffffffffu;}
inline UP BlockObject(UP chr) noexcept {const UP d=DataModule(chr);return d?Read<UP>(d+0x78):0;}
// A creator character is in no block's character set, so the block it holds can unload under it and the per-frame
// character job (0x3e1570) can read a freed object at +0x3e167a, including on a teammate’s copy.
//Detached, it holds none. The game already has that state: the ctor leaves +0x78 null when the block lookup
// fails, and every reader goes through 0x426e20 and tests it (0x3e1605 identity frame, 0x4d404e, 0x4f4164 = the
// block-addressed per-character packet 0x45, then simply not sent for it), all byte-guarded in Abi. It also makes the
// room owner's sinner and a teammate's copy alike: before, each held the block its own player stood in.
// A second block reference is the AI's CSTeamAi at +0xdb18. It may be set after Create or on reactivation.
// The TeamAiDtor.h hook clears matching back-pointers just before the team frees its member list (0x308480).
// Detach only handles the data module. A placed Blaidd may first reach here after the block has unloaded.
inline bool Detach(UP chr,UP& was) noexcept {
 was=0;const UP d=DataModule(chr);if(!d)return false;
 __try{auto* slot=reinterpret_cast<volatile UP*>(d+0x78);was=*slot;*slot=0;return *slot==0;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Placement point: chr+0x80 is where the character was placed (0x3d7130 at creation sets +0x80 = +0x90 = the
// spot, +0xa0 its rotation; warps leave it), moved along with every re-centre of this game's origin like the position
// (0x3d7af0). The game's character sync sends position minus it (0xde5cd0, from ComManipulator each frame) and the other
// PC's NetAIManipulator adds its own copy's back (0x3af8d0): a copy stands where the original does only when the two
// placement points are the same spot. All three byte-guarded in Abi.
inline Position Placement(UP chr) noexcept {
 Position p{NAN,NAN,NAN,1.0F};
 __try{p.x=Read<float>(chr+0x80,NAN);p.y=Read<float>(chr+0x84,NAN);p.z=Read<float>(chr+0x88,NAN);}__except(EXCEPTION_EXECUTE_HANDLER){p.x=NAN;}
 return p;
}
inline bool Place(UP chr,const Position& at) noexcept {
 if(!chr||!Finite(at))return false;
 __try{auto* f=reinterpret_cast<volatile float*>(chr+0x80);f[0]=at.x;f[1]=at.y;f[2]=at.z;return f[0]==at.x&&f[1]==at.y&&f[2]==at.z;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The AI's home ( 布莱泽 follow): ChrIns+0x90 position, +0xa0 rotation, apart from the placement point above. The AI
// interface's initial position getter 0x290f30 reads it; the native setter 0x3d7190 (Lua ResetInitialPosition) writes the two,
// +0x1fa bit 0 (changed) and +0xc0 = [+0x40], then tells the room when +0x1f6 bit 2 is set. MoveHome is the same writes
// without the packet: only the machine that runs the AI needs it. The floating origin's 0x3d7af0 moves it with +0x80.
inline constexpr UP HomeGetRva=0x290f30,HomeSetRva=0x3d71bd;
inline constexpr U8 HomeGet[]={0x48,0x8b,0x49,0x08,0x48,0x8b,0xc2,0x0f,0x28,0x81,0x90,0,0,0};   // rcx=[rcx+8] ; movaps xmm0,[rcx+90]
inline constexpr U8 HomeSet[]={0x0f,0x11,0x81,0x90,0,0,0,0x41,0x0f,0x28,0x00,0x0f,0x11,0x81,0xa0,0,0,0,0x80,0x89,0xfa,0x01,0,0,0x01,
 0x8b,0x41,0x40,0x89,0x81,0xc0,0,0,0};   // [rcx+90]=pos ; [rcx+a0]=rot ; [rcx+1fa]|=1 ; [rcx+c0]=[rcx+40]
inline bool HomeAbi() noexcept {
 __try{return Same(HomeGetRva,HomeGet,sizeof HomeGet)&&Same(HomeSetRva,HomeSet,sizeof HomeSet);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline Position Home(UP chr) noexcept {
 Position p{NAN,NAN,NAN,1.0F};
 __try{p.x=Read<float>(chr+0x90,NAN);p.y=Read<float>(chr+0x94,NAN);p.z=Read<float>(chr+0x98,NAN);}__except(EXCEPTION_EXECUTE_HANDLER){p.x=NAN;}
 return p;
}
inline bool MoveHome(UP chr,const Position& at,float yaw) noexcept {
 if(!chr||!Finite(at)||!std::isfinite(yaw))return false;
 __try{
  auto* f=reinterpret_cast<volatile float*>(chr+0x90);
  f[0]=at.x;f[1]=at.y;f[2]=at.z;f[3]=1.0F;f[4]=0.0F;f[5]=yaw;f[6]=0.0F;f[7]=0.0F;
  *reinterpret_cast<volatile U8*>(chr+0x1fa)|=1;
  *reinterpret_cast<volatile U32*>(chr+0xc0)=*reinterpret_cast<const volatile U32*>(chr+0x40);
  return f[0]==at.x&&f[1]==at.y&&f[2]==at.z;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Native delete (WorldChrMan, chr), as the game removes a red phantom's ReplayGhostIns: off the debug list and its
// character set, +0x1f3 |= 0x20, freed later by the deferred delete queue. Only a character that still resolves by its
// handle, never the local player. True when it is on its way out.
inline bool Delete(UP world,UP chr,std::uint64_t handle,bool* owned=nullptr) noexcept {
 if(owned)*owned=false;
 if(!world||!chr||chr==LocalPlayer())return false;
 __try {
  if(Resolve(world,handle)!=chr||Read<UP>(chr)!=imageBase+PlayerVtable)return false;
  if(owned)*owned=true; // the clone owner must retain this handle if the queue rejects it
  if(Read<U8>(chr+0x1f3)&0x20)return true;
  Fn<void(__fastcall*)(void*,void*)>(DeleteRva)(reinterpret_cast<void*>(world),reinterpret_cast<void*>(chr));
  return (Read<U8>(chr+0x1f3)&0x20)!=0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Teammates' characters in this world. The local player is slot 0 of the player character group (handles
// 0xffffffff_1GGIIIII, group = the world's map count: 0x431d10/0x4ac1d6 build it with index 0); a teammate takes the first
// free slot from 1 (0x4ac240). The group's get-by-index tests the index against its count (0x4ac680, the same template
// as the debug group), so asking past the end resolves to null. Each hit is checked like any actor (vtable, handle round
// trip, modules, a PlayerGameData that is not ours).
inline constexpr U32 PlayerScan=12;
inline U32 Teammates(UP world,UP* out,U32 cap) noexcept {
 const UP me=LocalPlayer();const std::uint64_t h=me?Read<std::uint64_t>(me+8,~std::uint64_t{}):~std::uint64_t{};
 if((h>>32)!=0xffffffffull||((h>>28)&0xf)!=1)return 0;
 U32 n=0;
 for(U32 i=0;i<PlayerScan&&n<cap;++i){
  const std::uint64_t handle=(h&~std::uint64_t{0xfffff})|i;if(handle==h)continue;
  UP chr=0;__try{chr=Resolve(world,handle);}__except(EXCEPTION_EXECUTE_HANDLER){chr=0;}
  if(!chr||chr==me)continue;
  const auto r=ReadActor(world,chr);
  if(!r.valid||r.local||r.identity.vtable!=imageBase+PlayerVtable)continue;
  bool seen=false;for(U32 k=0;k<n;++k)seen|=out[k]==chr;if(!seen)out[n++]=chr;
 }
 return n;
}
// Steam id of a player character: its PlayerGameData (+0x5a0, read at 0x66c6f6) in the session table (0xdf0630; records
// +0x78..+0x80, 0xf0 each, id at +0x10). The damage meter's route (CombatTelemetry PeerNetworkIdentity.h).
inline constexpr UP SessionSlotRva=0x3c21ec8,SessionLookupRva=0xdf0630,PlayerDataUseRva=0x66c6f6;
inline constexpr U8 SessionLookupBytes[]={0x40,0x55,0x56,0x41,0x56,0x48,0x83,0xec,0x20,0x45,0x33,0xf6,0x48,0x8b,0xea,0x48,0x8b,0xf1,0x44,0x38};
inline constexpr U8 PlayerDataUse[]={0x48,0x8b,0x81,0xa0,0x05,0x00,0x00};   // mov rax,[rcx+5a0]
inline bool RosterAbi() noexcept {
 __try{return Same(SessionLookupRva,SessionLookupBytes,sizeof SessionLookupBytes)&&Same(PlayerDataUseRva,PlayerDataUse,sizeof PlayerDataUse);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline std::uint64_t SteamOf(UP chr) noexcept {
 __try {
  const UP pgd=Read<UP>(chr+0x5a0),manager=Read<UP>(imageBase+SessionSlotRva);if(!pgd||!manager)return 0;
  const UP first=Read<UP>(manager+0x78),last=Read<UP>(manager+0x80);
  if(!first||last<=first||(last-first)%0xf0||last-first>32*0xf0)return 0;
  const UP record=Fn<UP(__fastcall*)(UP,UP)>(SessionLookupRva)(manager,pgd);
  if(record<first||record>=last||(record-first)%0xf0)return 0;
  return Read<std::uint64_t>(record+0x10);
 }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
inline bool RemoveEffect(UP chr,U32 effect) noexcept {
 __try {const UP effects=Read<UP>(chr+0x190);return effects&&Fn<bool(__fastcall*)(void*,int)>(RemoveEffectRva)(reinterpret_cast<void*>(effects),static_cast<int>(effect));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool HasEffect(UP chr,U32 effect) noexcept {
 __try {const UP effects=Read<UP>(chr+0x190);return effects&&Fn<bool(__fastcall*)(void*,int)>(selection_abi::hasEffectRva)(reinterpret_cast<void*>(effects),static_cast<int>(effect));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline void ApplyEffect(UP chr,U32 effect) noexcept {Fn<void(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(chr),static_cast<int>(effect),false);}
inline void ApplyHere(UP chr,U32 effect) noexcept {Fn<void(__fastcall*)(void*,int,U32)>(ReceivedApplyRva)(reinterpret_cast<void*>(chr),static_cast<int>(effect),0x10);}
// A hit's add 苦修 brand / 污浊混成 buildup on enemies): 0x3C80A0 with the attacker as source, as the hit path
// does (0x14043c767: r8 = attacker, r9b 0). ApplyEffect's 0x3C7FD0 passes the target as its own source, so in a session
// (state 7: expeditions, solo ones too; not the training ground) a synced row on a map-placed / net NPC must pass owner
// check 0x3d3fe0 and is dropped whenever another machine controls the enemy (seen solo on night bosses too). With source
// == the local player ([WorldChrMan 0x3C0F0A8 +0x174E8], vfunc +0x10 = 1) 0x3c82bb skips that check, puts the row on and
// sends it to the room like a hit's. Stack args copy 0x3C7FD0: 1.0 x4 (0x14050ee20) and its 0x44-byte block
// (rip consts 0x32f3a50 / 0x32f37b0, zero, 0x32f3a40, word 0). exe 9545e873.
inline constexpr UP SourcedApplyRva=0x3c80a0,SourcedShortcutRva=0x3c82bb;
inline constexpr U8 SourcedApplyEntry[]={0x48,0x89,0x5c,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,0x60,0xff,0xff,0xff};
inline constexpr U8 SourcedShortcut[]={0x4c,0x39,0xb0,0xe8,0x74,0x01,0x00};   // cmp [rax+174e8],r14
struct SourcedApplyBlock {float a[4],b[4],c[4],d[4];std::uint32_t tail;};
static_assert(offsetof(SourcedApplyBlock,tail)==0x40,"0x3C80A0 copies 0x44 bytes");
// true = sourced add called; false = guard mismatch or source is not the local player, so the plain add ran instead.
inline bool ApplyFrom(UP chr,U32 effect,UP source) noexcept {
 using SourcedAddFn=UP(__fastcall*)(void*,int,void*,bool,float*,SourcedApplyBlock*,U8,U8,U8,U8,U8,U8,U32);
 bool ok=false;
 __try {ok=chr&&source&&source==LocalPlayer()&&Same(SourcedApplyRva,SourcedApplyEntry,sizeof SourcedApplyEntry)&&
            Same(SourcedShortcutRva,SourcedShortcut,sizeof SourcedShortcut);}
 __except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
 if(!ok){ApplyEffect(chr,effect);return false;}
 alignas(16) float scale[4]={1.f,1.f,1.f,1.f};
 alignas(16) SourcedApplyBlock block{{1.f,1.f,1.f,1.f},{1.f,1.f,1.f,0.f},{0.f,0.f,0.f,0.f},{0.f,0.f,1.f,1.f},0u};
 Fn<SourcedAddFn>(SourcedApplyRva)(reinterpret_cast<void*>(chr),static_cast<int>(effect),reinterpret_cast<void*>(source),false,scale,&block,0,0,0,0,0,0,0x10u);
 return true;
}
}
