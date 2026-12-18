// Production acquisition callback, with declared inventory/PARAM endpoints.
namespace usable_overflow_fixture {
 alignas(16) std::array<U8,0x100> goods{};
 bool full{};int room{},gain{};unsigned writes{},calls{};
 UP __fastcall Lookup(void* out,int){auto p=static_cast<U8*>(out);*reinterpret_cast<UP*>(p+8)=reinterpret_cast<UP>(goods.data());return reinterpret_cast<UP>(out);}
 int __fastcall FreeSlot(void*){return full?-1:32;}
 int __fastcall StackRoom(void*,const U32*,int* allowed,int){*allowed=room;return room>0?0:-1;}
 bool __fastcall Acquire(void*,const void* selected,bool,bool*,int* received,bool* acquired){
  ++calls;const U32 id=Read<U32>(reinterpret_cast<UP>(selected))&0x0FFFFFFFu;
  if(goods[0x3E]==11){*received=1;*acquired=true;return true;}
  fixture::quantity(id)+=gain;if(gain>0)++writes;
  *received=fixture::quantity(id);*acquired=true;return true;
 }
}
template<class Require>void UsableItemOverflowTransactions(Require& require){
 using namespace fixture;using namespace usable_overflow_fixture;
 endpoint(0x1F29C0,reinterpret_cast<UP>(&list));
 endpoint(0xE8D840,reinterpret_cast<UP>(&Lookup));endpoint(0x1F2540,reinterpret_cast<UP>(&FreeSlot));
 endpoint(0x1F5470,reinterpret_cast<UP>(&StackRoom));endpoint(0x57A0F0,reinterpret_cast<UP>(&Acquire));
 for(U32 slot=1;slot<=6;++slot){
  for(int held:{0,1}){
   reset(slot);counts[0]=held;goods={};goods[0x48]=0x40;full=true;room=0;gain=1;writes=calls=0;
   std::array<U8,0x50> selected{};*reinterpret_cast<U32*>(selected.data())=PackedStone;*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
   bool equip=false,taken=false;int received=0;
   const bool acceptedItem=TalismanPouchAcquireHook(itemManager.data(),selected.data(),false,&equip,&received,&taken);
   require(!acceptedItem&&received==0&&!taken&&writes==0&&calls==0&&counts[0]==held,"full_usable_bar_new_stone_is_not_hidden_in_inventory_and_native_remainder_is_one");
  }
  for(bool barFull:{false,true})for(int previous:{0,1})for(int added:{0,1}){
   reset(slot);counts[0]=previous;goods={};goods[0x48]=0x40;full=barFull;room=barFull?1:0;gain=added;writes=calls=0;
   std::array<U8,0x50> selected{};*reinterpret_cast<U32*>(selected.data())=PackedStone;*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=3;
   bool equip=false,taken=false;int received=0;
   const bool acceptedItem=TalismanPouchAcquireHook(itemManager.data(),selected.data(),false,&equip,&received,&taken);
   require(calls==1&&counts[0]==previous+added&&received==added&&acceptedItem==(added>0),"available_or_partial_existing_stack_receives_actual_gain_and_keeps_native_remainder");
   require(3-received+added==3,"partial_stack_conserves_award_no_duplicate_or_loss");
  }
  // Since 2.6.5 Goods 10102 is goodsType 14, isEquip 0. 57A41D still gives it a bar slot.
  for(int held:{0,1}){
   reset(slot);counts[0]=held;goods={};goods[0x3E]=14;full=true;room=0;gain=1;writes=calls=0;
   std::array<U8,0x50> selected{};*reinterpret_cast<U32*>(selected.data())=PackedStone;*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
   bool equip=false,taken=false;int received=0;
   const bool acceptedItem=TalismanPouchAcquireHook(itemManager.data(),selected.data(),false,&equip,&received,&taken);
   require(!acceptedItem&&received==0&&!taken&&writes==0&&calls==0&&counts[0]==held,"full_bar_material_stone_goes_to_native_ground_remainder");
  }
  for(int previous:{0,1}){
   reset(slot);counts[0]=previous;goods={};goods[0x3E]=14;full=false;room=0;gain=1;writes=calls=0;
   std::array<U8,0x50> selected{};*reinterpret_cast<U32*>(selected.data())=PackedStone;*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
   bool equip=false,taken=false;int received=0;
   const bool acceptedItem=TalismanPouchAcquireHook(itemManager.data(),selected.data(),false,&equip,&received,&taken);
   require(acceptedItem&&calls==1&&received==1&&counts[0]==previous+1,"free_bar_material_stone_keeps_native_receipt");
  }
  {
   reset(slot);goods={};goods[0x3E]=14;full=true;room=0;gain=1;writes=calls=0;
   std::array<U8,0x50> ordinary{};*reinterpret_cast<U32*>(ordinary.data())=PackedStone-2;*reinterpret_cast<std::uint16_t*>(ordinary.data()+0x48)=1;
   bool equip=false,taken=false;int received=0;
   require(TalismanPouchAcquireHook(itemManager.data(),ordinary.data(),false,&equip,&received,&taken)&&calls==1,"ordinary_smithing_stone_keeps_native_route");
  }
  for(U32 questStone:{PackedStone-2,PackedStone-1}){   //  锻造之路 giving 【1】/【2】 to a full bar
   reset(slot);goods={};goods[0x3E]=14;full=true;room=0;gain=1;writes=calls=0;
   std::array<U8,0x50> given{};*reinterpret_cast<U32*>(given.data())=questStone;*reinterpret_cast<std::uint16_t*>(given.data()+0x48)=1;
   bool equip=false,taken=false;int received=0;
   quest::barStone=questStone;
   const bool acceptedItem=TalismanPouchAcquireHook(itemManager.data(),given.data(),false,&equip,&received,&taken);
   quest::barStone=0;
   require(!acceptedItem&&received==0&&!taken&&calls==0,"quest_stone_to_full_bar_goes_to_native_ground_remainder");
  }
  reset(slot);goods={};goods[0x3E]=11;goods[0x48]=0x40;full=true;room=0;gain=0;calls=writes=0;
  std::array<U8,0x50> passive{};*reinterpret_cast<U32*>(passive.data())=0x40000000u|Forge;*reinterpret_cast<std::uint16_t*>(passive.data()+0x48)=1;
  bool equip=false,taken=false;int received=0;
  require(TalismanPouchAcquireHook(itemManager.data(),passive.data(),false,&equip,&received,&taken)&&received==1&&taken&&calls==1,"passive_ability_is_not_limited_by_full_usable_bar");
 }
 goods={};reset(1);
 puts("USABLE_ITEM_OVERFLOW_RUNTIME_PASS|slots=1..6|production_acquisition|native_remainder|NOT_GAMEPLAY");
}
