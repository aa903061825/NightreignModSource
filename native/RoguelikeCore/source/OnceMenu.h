#pragma once
namespace reward_eligibility::once {
struct Group {
 Local me{};
 UP nodes[3]{};
 U32 count{},lot{};
 bool network{},object{};
};
inline bool ReadGroup(UP manager,UP selected,Group& g) noexcept {
 if(!selected||!manager||manager!=Read<UP>(imageBase+pending_rewards::itemManager))return false;
 const UP player=LocalPlayer(),data=LocalData();
 g.object=object_choice_split::Object(selected);
 g.me={player,Read<UP>(player+8),Read<UP>(manager+(g.object?0x48:0x58)),LocalSlot(data)};
 if(!data||!g.me.slot||!g.me.source||!ValidRecipient(player))return false;
 g.lot=Lot(selected);g.network=(Read<U32>(selected+0x78)&16u)!=0;
 if(!g.network&&!IsPrivateSelectableGroup(manager,selected))return false;
 UP n=selected;
 for(unsigned k=0;k<2&&Read<UP>(n+0x18);++k)n=Read<UP>(n+0x18);
 UP prev=0;bool found=false;
 for(;n&&g.count<3;n=Read<UP>(n+0x10)){
  if(Read<UP>(n+0x18)!=prev||Lot(n)!=g.lot||Read<UP>(n+0x80)!=Read<UP>(selected+0x80)
     ||(Read<U32>(n+0x78)&31u)!=(g.object?19u:g.network?18u:2u))return false;
  if(!Mine(g.me,n)){
   if(g.network&&Owner(n)==object_choice_split::Fold(g.me.slot)&&Goods(n)>=8000000u)
    Miss("unproven_owner",g.lot,Goods(n),0);
   return false;
  }
  found|=n==selected;prev=n;g.nodes[g.count++]=n;
 }
 if(n||!found)return false;
 // A lookup by ID and a valid back-link are not permission to touch detached records.
 U32 mask=0;n=g.me.head;
 for(unsigned k=0;n&&k<4096;++k,n=Read<UP>(n)){
  for(U32 j=0;j<g.count;++j)if(g.nodes[j]==n)mask|=1u<<j;
  if(mask==(1u<<g.count)-1)return true;
 }
 return false;
}
struct Table {quest_odds::Group rows{};U32 id{};};
inline bool Load(Table& t,U32 pool) noexcept {
 t.id=pool;
 return quest_odds::MakeGroup(t.rows,pool)&&t.rows.id==int(pool)&&t.rows.count&&t.rows.count<=512;
}
inline bool Card(UP row) noexcept {
 // All audited PermanentBuff goods are single units. Exclude e.g. stone 10102 and 700.
 return row&&Read<U32>(row+4)==1&&Read<U32>(row+8)>=8000000u&&Read<U32>(row+8)<10000000u
  &&Read<U8>(row+0xE)==1&&Read<std::uint16_t>(row+0xC)>0&&Read<U32>(row+0x10,~0u)!=~0u;
}
inline bool Allowed(UP row,U32 cls,void* flags) noexcept {
 // E79756..E7984B. No current ability row has a weapon-discovery constraint.
 const U32 c=Read<U8>(row+0xF),need=Read<U32>(row+0x10),exclude=Read<U32>(row+0x1C);
 return (!c||c==cls)&&Read<U32>(row+0x20)==~0u
  &&(Read<U32>(row+8)!=repeat_choice::bloodRoot||!BloodFull(recipient))
  &&(!need||RewardEligibilityFlagHook(flags,need))
  &&(!exclude||exclude==~0u||!RewardEligibilityFlagHook(flags,exclude));
}
inline bool Contains(Table& table,U32 id,U32 cls,void* flags,bool check) noexcept {
 for(U32 j=0;j<table.rows.count;++j){
  const UP row=quest_odds::RowAt(table.rows,j);
  if(Card(row)&&Read<U32>(row+8)==id&&(!check||Allowed(row,cls,flags)))return true;
 }
 return false;
}
inline U32 Weight(U32 pool,UP row) noexcept {
 for(auto kind:quest_odds::Kinds)if(Read<U32>(row+8)==kind.goods&&Read<U32>(row+16)==kind.flag)
  for(U32 p:quest_odds::Pools)if(p==pool)return quest_odds::Current(&PhaseFlag).Weight();
 return Read<std::uint16_t>(row+12);
}
struct Slot {
 U32 old{},pool{},choices[3]{},n{};
 const char* reason{};
};
inline void Options(const Group& g,U32 index,void* flags,U32 cls,Slot& slot) noexcept {
 const UP n=g.nodes[index];const U32 id=slot.old=Goods(n);
 if(id<8000000||Read<U8>(n+0x20)!=1||Read<std::uint16_t>(n+0x70)!=1)return;
 slot.pool=Known(n,g.me.player,g.me.slot);
 Table tables[std::size(Pools)]{};U32 count=0;
 if(slot.pool){
  if(!Load(tables[0],slot.pool)||!Contains(tables[0],id,cls,flags,false)){Miss("table_changed",g.lot,id,slot.pool);return;}
  count=1;
 }else{
  // Native 574320 does not send packet+B8 (lot) or the table. Even where
  // several tables offer this card, a replacement in their intersection is safe.
  if(!g.network){Miss("no_origin",g.lot,id,0);return;}
  for(U32 pool:Pools){
   if(!Load(tables[count],pool)){Miss("table_unavailable",g.lot,id,pool);return;}
   if(Contains(tables[count],id,cls,flags,false))++count;
  }
  if(!count){Miss("unknown_goods",g.lot,id,0);return;}
  if(count==1)slot.pool=tables[0].id;
 }
 bool duplicate=false;
 for(U32 j=0;j<index;++j)if(Goods(g.nodes[j])==id)duplicate=true;
 if(!duplicate)for(U32 t=0;t<count;++t)if(Contains(tables[t],id,cls,flags,true))return;
 const U32 cap=Cap(id);
 slot.reason=duplicate?"same_group":IsUnique(id)&&Has(g.me.player,id)?"held":
    ((cap&&Has(g.me.player,cap))||(id==repeat_choice::bloodRoot&&BloodFull(g.me.player)))?"cap":pending_rewards::Holds(id)?"pending":"ineligible";
 struct Candidate {U32 item,weight;};
 Candidate eligible[512];U32 size=0,total=0;
 auto& first=tables[0];
 for(U32 j=0;j<first.rows.count;++j){
  const UP row=quest_odds::RowAt(first.rows,j);
  if(!Card(row))continue;
  const U32 candidate=Read<U32>(row+8);
  bool used=false;
  for(U32 k=0;k<g.count;++k)if(Goods(g.nodes[k])==candidate)used=true;
  if(used||!Allowed(row,cls,flags))continue;
  for(U32 t=1;t<count&&!used;++t)used=!Contains(tables[t],candidate,cls,flags,true);
  if(used)continue;
  const U32 w=Weight(first.id,row);
  eligible[size++]={candidate,w};total+=w;
 }
 // Weighted without replacement. Three distinct candidates per slot suffice
 // for a three-way matching. Do not advance the game's RNG or redraw a lot.
 U32 seed=Read<U32>(n+0x7C)^Read<U32>(n+0x78)^id^(index*0x9E3779B9u);
 while(total&&slot.n<3){
  seed=seed*1664525u+1013904223u;
  U32 roll=U32((std::uint64_t(seed)*total)>>32);
  for(U32 i=0;i<size;++i){
   if(roll>=eligible[i].weight){roll-=eligible[i].weight;continue;}
   const U32 chosen=slot.choices[slot.n++]=eligible[i].item;
   for(U32 k=0;k<size;++k)if(eligible[k].item==chosen){total-=eligible[k].weight;eligible[k].weight=0;}
   break;
  }
 }
}
struct Plan {U32 items[3]{},score{};};
inline void Match(const Slot* slots,U32 count,U32 index,Plan current,Plan& best) noexcept {
 if(index==count){if(current.score>best.score)best=current;return;}
 const Slot& s=slots[index];
 for(U32 i=0;i<s.n;++i){
  const U32 candidate=s.choices[i];
  if(std::find(current.items,current.items+index,candidate)!=current.items+index)continue;
  Plan next=current;next.items[index]=candidate;++next.score;Match(slots,count,index+1,next,best);
 }
 Match(slots,count,index+1,current,best);
}
inline void Refresh(const Group& g,void* flags) noexcept {
 Slot slots[3]{};Plan best{};
 const U32 cls=Read<U8>(LocalData()+0xC7);
 for(U32 i=0;i<g.count;++i)Options(g,i,flags,cls,slots[i]);
 Match(slots,g.count,0,{},best);
 for(U32 i=0;i<g.count;++i){
  const Slot& slot=slots[i];if(!slot.reason)continue;
  const UP n=g.nodes[i];const U32 replacement=best.items[i];
  if(!replacement){Miss("no_distinct_candidate",g.lot,slot.old,slot.pool);continue;}
  if(g.me.player!=LocalPlayer()||LocalSlot(LocalData())!=g.me.slot||!Mine(g.me,n)
     ||InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(n+0x28),LONG(Bits|replacement),LONG(Bits|slot.old))!=LONG(Bits|slot.old)){
   Miss("changed_record",g.lot,slot.old,slot.pool);return;
  }
  if(slot.pool){auto tag=Identity(n,g.me.player,g.me.slot);tag.pool=slot.pool;Remember(tag);}
  ++swaps;
  Log("ONCE_SWAP|path=open|source=%s|lot=%u|pool=%u|item=%u|to=%u|why=%s|slot=%u|record=%08X",
      g.object?"object":g.network?"enemy":"private",g.lot,slot.pool,slot.old,replacement,slot.reason,g.me.slot,Read<U32>(n+0x78));
 }
}
inline void BeforeMenu(UP manager,UP selected) noexcept {
 Group group{};
 if(!ReadGroup(manager,selected,group)||!originalFlag||!quest_odds::Abi())return;
 const UP flags=Read<UP>(imageBase+quest_odds::FlagManRva);if(!flags)return;
 const UP previous=recipient;const U32 oldLot=generationLot;
 const auto oldPending=pending_rewards::state;auto* parent=draw;Draw menu{};menu.site=Menu;
 __try {
  recipient=group.me.player;generationLot=group.lot;draw=&menu;
  pending_rewards::Collect(recipient,group.nodes,group.count);
  if(pending_rewards::state.active)Refresh(group,reinterpret_cast<void*>(flags));
 } __finally {recipient=previous;generationLot=oldLot;draw=parent;pending_rewards::state=oldPending;}
}
} // namespace reward_eligibility::once
