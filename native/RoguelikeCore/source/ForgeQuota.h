#pragma once
// Only the legendary-menu completion call is intercepted; the shared flag setter is unchanged.
// Source: pinned local game, completion 0x982560; t701006000 tests event flag 9194.
namespace forge_quota_abi {
inline constexpr U32 flag=9194, callRva=0x98264B, setterRva=0x5E79F0, flagLiteralRva=0x9825E7;
inline constexpr std::array<U8,5> callBytes={0xE8,0xA0,0x53,0xC6,0xFF};
inline constexpr std::array<U8,8> flagLiteralBytes={0xC7,0x44,0x24,0x60,0xEA,0x23,0,0};
}
UP ActiveMenuInstance() noexcept {
 return Read<UP>(Read<UP>(Read<UP>(imageBase+0x3C149D8)+0xA0)+0x100);
}
#include "../common/NativeMenuQuery.h"
bool OwnsStoneMenuToken() noexcept {
 // Exact predicate of native 867550: view pointer plus nonzero request cookie.
 const UP task=Read<UP>(Read<UP>(imageBase+0x3C149D8)+0xA0);
 return task&&stone.menu.handle[0]&&Read<UP>(task+0x100)==stone.menu.handle[0]
   &&(!stone.menu.handle[1]||Read<UP>(task+0x180)==stone.menu.handle[1]);
}
bool OwnsPortableLegendaryMenu() noexcept {
 if(!installed.load()||faulted.load()||stoneFaulted.load()
    ||(stone.stage!=StoneStage::Opening&&stone.stage!=StoneStage::Open)||stone.ownerThread!=GetCurrentThreadId()
    ||stone.owner!=LocalData()||stone.ownerPlayer!=LocalPlayer()||stone.role!=LocalSlot(stone.owner))return false;
 __try{return NativeMenuOpen(&stone.menu)&&OwnsStoneMenuToken();}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The caller ignores the native setter's return register. Forward all six arguments unchanged.
void __fastcall ForgeQuotaFlagHook(void* manager,const U32* id,bool enabled,const void* detail,bool a,bool b) {
 if(Read<U32>(reinterpret_cast<UP>(id))==forge_quota_abi::flag&&enabled&&OwnsPortableLegendaryMenu()) {
  stone.completionSeen=true; // Durable witness of this exact successful native completion, even if the polling flag resets.
  Log("PORTABLE_STONE_QUOTA_PRESERVED|tx=%llu|slot=%u|flag=9194|volcano_quota_not_consumed",stone.serial,stone.role);
  return;
 }
 Fn<void(__fastcall*)(void*,const U32*,bool,const void*,bool,bool)>(forge_quota_abi::setterRva)(manager,id,enabled,detail,a,b);
}
