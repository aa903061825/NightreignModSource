// The nightlord this game's arena was really loaded with, and the last chance to correct it .
//  field case: a player crashed twice, came back on day 3 without a lord set (session +0xDF = 0xFF,
// abyss_native_lord.h), and 0x678557 turned "none" into Gladius. Alone with him they killed him in 42 s;
// the down event net-set 7513 and ended the first fight for three teammates whose Libra still had 88 %.

// 1. Repair: with no lord set, the room's published lord is written before the arena reads it.
// 2. Guard: when the arena still holds another lord than the room's, and a teammate who can fight is in
//    the right one, flag 7540 goes up on this PC only. The ten nightlord-down events then hold this PC's
//    kill until the team's own 7513 / 7512 arrives, and raise 7541 (first lord) / 7542 (second) for
//    everyone, so every player's damage-meter log shows that a kill was held.
// Anything unreadable or unsure leaves 7540 down: a missed guard is the old behaviour, a wrong one
// could keep a team from winning.
#pragma once
#include "abyss_coop.h"
#include "abyss_native_lord.h"
#ifndef ABYSS_LORD_GUARD_NO_HOOK
#include "abyss_native_menu.h"
#include "MinHook.h"
#endif
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace abyss_lord_guard {
using Address=std::uintptr_t;
using abyss_native_lord::Pair;
inline constexpr int kWrongFlag=7540,kHeldFirstFlag=7541,kHeldLastFlag=7542;
inline constexpr std::uint32_t LoadRva=0x6784B0; // map block load: picks an arena's variation from the session lord
inline constexpr std::uint32_t mapOffset=0x08,variationOffset=0x4F;
struct Signature {std::uint32_t rva;std::uint8_t size;std::array<unsigned char,16> bytes;};
inline constexpr Signature Signatures[]={
 // mov [rsp+8],rbx; push rdi; sub rsp,20h; mov rax,[rsp+50h]
 {LoadRva,16,{0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0x44,0x24,0x50,0x48}},
 // mov eax,[rbx+8]; mov [rbx+0C8h],ecx; cmp eax,13000000h
 {0x678517,14,{0x8b,0x43,0x08,0x89,0x8b,0xc8,0x00,0x00,0x00,0x3d,0x00,0x00,0x00,0x13}},
 // call lord getter; movzx edi,al; call Everdark getter; cmp dil,..
 {0x678557,16,{0xe8,0x34,0x65,0xb8,0xff,0x0f,0xb6,0xf8,0xe8,0x4c,0x66,0xb8,0xff,0x40,0x80,0xff}},
 // neg al; sbb al,al; and al,0Ah; add al,dil; mov [rbx+4Fh],al
 {0x67857F,12,{0xf6,0xd8,0x1a,0xc0,0x24,0x0a,0x40,0x02,0xc7,0x88,0x43,0x4f}},
};
inline bool Arena(std::uint32_t map){return map==0x13000000||map==0x10000000||map==0x100A0000||map==0x12000000;}

// What the last arena load used. No lord set loads Gladius' plain form.
struct Loaded {bool known=false,none=false;Pair lord{};};
inline std::atomic<std::uint32_t> loaded{0}; // 1<<31 known | none<<16 | everdark<<8 | lord
inline Loaded Last(){
 const auto v=loaded.load(std::memory_order_acquire);Loaded r;
 r.known=(v>>31)!=0;r.none=((v>>16)&1)!=0;r.lord={std::uint8_t(v&0xFF),std::uint8_t((v>>8)&0xFF)};return r;
}
inline void Note(bool known,const Pair& session){
 const bool none=!abyss_native_lord::Valid(session);const Pair p=none?Pair{0,0}:session;
 loaded.store(known?0x80000000u|(none?0x10000u:0u)|std::uint32_t(p.everdark)<<8|p.lord:0u,std::memory_order_release);
}

// Game thread, right before an expedition world or an arena reads the lord. Only fills in a missing one:
// a lord the game already has is AtWorld's business (abyss_lord_follow.h), which wants a proven run.
inline const char* RepairMissing(abyss_coop::Runtime& runtime,abyss_coop::Lord& room,Pair& session){
 if(!abyss_native_lord::Read(session))return "read_failed";
 if(abyss_native_lord::Valid(session))return "already_set";
 if(!runtime.RoomLord(room))return "no_room_lord";
 const Pair want{room.lord,room.everdark};
 if(!abyss_native_lord::Write(want))return "write_failed";
 session=want;return "written";
}

#ifndef ABYSS_LORD_GUARD_NO_HOOK // offline tests take the parts above only
using Before=void(*)(std::uint32_t map);
using After=void(*)(std::uint32_t map,int variation);
using Original=Address(__fastcall*)(Address,Address,Address,Address,Address,Address,Address,Address,Address,Address);
inline std::atomic<Original> original{nullptr};
inline std::atomic<Before> before{nullptr};
inline std::atomic<After> after{nullptr};
inline std::atomic<std::uint32_t> faults{0};
inline bool installed=false;
inline std::uint32_t ReadMap(Address self)noexcept{std::uint32_t v=0;return self&&abyss_menu::ReadProcess(nullptr,self+mapOffset,&v,sizeof v)?v:0;}
inline int ReadVariation(Address self)noexcept{std::uint8_t v=0;return self&&abyss_menu::ReadProcess(nullptr,self+variationOffset,&v,1)?int(v):-1;}
// No C++ objects here: a fault in our part must not unwind through the game's frame.
inline void SafeBefore(std::uint32_t map)noexcept{
 __try{if(const auto f=before.load(std::memory_order_acquire))f(map);}
 __except(EXCEPTION_EXECUTE_HANDLER){before.store(nullptr);faults.fetch_add(1);}
}
inline void SafeAfter(std::uint32_t map,int variation)noexcept{
 __try{if(const auto f=after.load(std::memory_order_acquire))f(map,variation);}
 __except(EXCEPTION_EXECUTE_HANDLER){after.store(nullptr);faults.fetch_add(1);}
}
inline Address __fastcall Detour(Address a,Address b,Address c,Address d,Address e,Address f,Address g,Address h,Address i,Address j){
 const std::uint32_t map=ReadMap(a);const bool arena=Arena(map);
 if(arena)SafeBefore(map);
 const Address r=original.load(std::memory_order_acquire)(a,b,c,d,e,f,g,h,i,j);
 if(arena)SafeAfter(map,ReadVariation(a));
 return r;
}
inline bool Guard(Address base){
 if(!base||!abyss_menu::GuardGame(base))return false;
 for(const auto& s:Signatures){std::array<unsigned char,16> actual{};
  if(!abyss_menu::ReadProcess(nullptr,base+s.rva,actual.data(),s.size)||std::memcmp(actual.data(),s.bytes.data(),s.size))return false;}
 return true;
}
inline bool Install(Address base,Before b,After a,abyss_coop::LogFn log){
 if(installed)return true;
 const char* why=nullptr;int status=0;
 if(!Guard(base))why="game_or_signature_mismatch";
 else{
  before.store(b);after.store(a);
  void* target=reinterpret_cast<void*>(base+LoadRva);void* trampoline=nullptr;
  if((status=int(MH_CreateHook(target,reinterpret_cast<void*>(&Detour),&trampoline)))!=int(MH_OK)||!trampoline)why="hook_create";
  else{
   original.store(reinterpret_cast<Original>(trampoline),std::memory_order_release);
   if((status=int(MH_EnableHook(target)))!=int(MH_OK)){MH_RemoveHook(target);why="hook_enable";}
  }
 }
 installed=!why;
 if(log)log("ABYSS_LORD_GUARD_INSTALL|ready=%u|reason=%s|status=%d|load_rva=%08X",unsigned(installed),why?why:"-",status,LoadRva);
 return installed;
}
#endif
}
