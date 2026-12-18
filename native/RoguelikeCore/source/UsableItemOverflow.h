#pragma once
// Keep usable items visible: a full bar cannot accept a new inventory-only
// stack. Report the unreceived quantity to 57CA60's existing ground remainder.
namespace usable_item_overflow {
inline constexpr U32 freeSlotRva=0x1F2540,stackRoomRva=0x1F5470,listRva=0x1F29C0;
inline constexpr std::array<U8,13> freeSlotBytes={0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0xF1};
inline constexpr std::array<U8,21> stackRoomBytes={0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7C,0x24,0x20,0x41,0x56,0x48,0x83,0xEC,0x20};
struct Row {int id{-1};U32 occurrence{};UP fields{};};
static_assert(sizeof(Row)==16&&offsetof(Row,fields)==8);
bool Usable(U32 packed) noexcept {
 if((packed&0xF0000000u)!=selection_abi::goodsCategoryBits)return false;
 __try{
  Row row;Fn<UP(__fastcall*)(void*,int)>(personal_tier::lookupRva)(&row,static_cast<int>(packed&0x0FFFFFFFu));
  // PARAMDEF goodsType +0x3E; isEquip is bit6 at +0x48. Passive/key items
  // never consume this bar, and remain on their original acquisition route.
  if(!row.fields)return false;
  const U8 type=Read<U8>(row.fields+0x3E,0xFF);
  // Goods 10102 is a material since 2.6.5, but 57A41D's auto-equip ignores
  // isEquip, so a full bar hides it just the same. Stones [1]/[2] are common
  // world drops and stay native.
  if(packed==PackedStone&&type==14)return true;
  if(packed==quest::barStone&&type==14)return true;   //  any stone 锻造之路 is giving (QuestSystem.h GiveStone)
  return type==0&&(Read<U8>(row.fields+0x48)&0x40)!=0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool FullWithoutStackRoom(UP data,U32 packed,unsigned offered) noexcept {
 if(!data||!offered)return false;
 __try{
  void* inventory=reinterpret_cast<void*>(data+0x1D8);
  if(Fn<int(__fastcall*)(void*)>(freeSlotRva)(inventory)>=0)return false;
  const UP list=Fn<UP(__fastcall*)(void*)>(listRva)(inventory);if(!list)return false;
  int allowed=0;
  const int index=Fn<int(__fastcall*)(void*,const U32*,int*,int)>(stackRoomRva)(reinterpret_cast<void*>(list),&packed,&allowed,static_cast<int>(offered));
  return index<0||allowed<=0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
}
