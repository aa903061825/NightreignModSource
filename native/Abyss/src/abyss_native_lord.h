// The expedition's nightlord as the game keeps it (nightreign.exe 9545e873).
// Matchmaking writes it once: 0xB54C15 / 0xB581AE / 0xB5C54B copy the matching session's target
// (vtable +0x188 / +0x190) into session data [0x143C078D0] +0xDF (lord 0..9, 0xFF = none, reset at
// 0x201325) and +0xE0 (Everdark). 0x678557 reads both through the getters below when an m19 / m16
// map loads: lord 0..6 or 8 picks variation lord (+10 when Everdark), anything else variation 0.
// a host who crashed and came back through the previous-session path never ran that copy,
// kept 0xFF and fought Gladius (variation 0) while the team fought Libra.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace abyss_native_lord {
inline constexpr std::uint32_t getLordRva=0x1FEA90,getEverdarkRva=0x1FEBB0;
inline constexpr std::uint32_t lordOffset=0xDF,everdarkOffset=0xE0;
// mov rax,[rip+X]; movzx eax,byte [rax+0xDF|0xE0]; ret — X must be the same slot in both.
inline constexpr unsigned char getterHead[3]={0x48,0x8B,0x05};
inline constexpr unsigned char getLordTail[8]={0x0F,0xB6,0x80,0xDF,0x00,0x00,0x00,0xC3};
inline constexpr unsigned char getEverdarkTail[8]={0x0F,0xB6,0x80,0xE0,0x00,0x00,0x00,0xC3};
struct Pair {std::uint8_t lord=0xFF,everdark=0;};
// What the map loader can turn into a variation (0..9; 7/9 are the m18 lords).
inline bool Valid(const Pair& p){return p.lord<=9&&p.everdark<=1;}
inline bool operator==(const Pair& a,const Pair& b){return a.lord==b.lord&&a.everdark==b.everdark;}

// The session-data slot, or 0 when the getters are not the expected bytes.
inline std::uintptr_t Slot(){
 static std::uintptr_t slot=[]()->std::uintptr_t{
  const auto image=reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));if(!image)return 0;
  const auto* a=reinterpret_cast<const unsigned char*>(image+getLordRva);
  const auto* b=reinterpret_cast<const unsigned char*>(image+getEverdarkRva);
  __try{
   if(std::memcmp(a,getterHead,3)||std::memcmp(a+7,getLordTail,8)||std::memcmp(b,getterHead,3)||std::memcmp(b+7,getEverdarkTail,8))return 0;
   std::int32_t da=0,db=0;std::memcpy(&da,a+3,4);std::memcpy(&db,b+3,4);
   const std::uintptr_t sa=image+getLordRva+7+std::intptr_t(da),sb=image+getEverdarkRva+7+std::intptr_t(db);
   return sa==sb?sa:0;
  }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
 }();
 return slot;
}
inline bool Read(Pair& out){
 const auto slot=Slot();if(!slot)return false;
 __try{
  const auto data=*reinterpret_cast<const std::uintptr_t*>(slot);if(!data)return false;
  out.lord=*reinterpret_cast<const std::uint8_t*>(data+lordOffset);
  out.everdark=*reinterpret_cast<const std::uint8_t*>(data+everdarkOffset);
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool Write(const Pair& p){
 if(!Valid(p))return false;const auto slot=Slot();if(!slot)return false;
 __try{
  const auto data=*reinterpret_cast<const std::uintptr_t*>(slot);if(!data)return false;
  *reinterpret_cast<volatile std::uint8_t*>(data+lordOffset)=p.lord;
  *reinterpret_cast<volatile std::uint8_t*>(data+everdarkOffset)=p.everdark;
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
