#pragma once
namespace reward_eligibility::once {
struct Group {
 Local me{};
 UP nodes[3]{};
 U32 count{},lot{};
 bool network{},object{},opened{};   // opened: ours because we are opening it (Opens)
};
//  a client's own orb from an enemy the HOST killed cannot be proven by Mine:
// the room is sized for six, two recipients fold onto one owner number and the owner-1 record it is measured against
// never reaches this machine. The whole group was skipped then (ONCE_SKIP unproven_owner, 28 of 48 player logs), so a once-only
// card already held stayed on offer. An orb this machine may open is this player's (572D10 asks 572C10, which nrsc
// answers per recipient), and only the local record is rewritten. 刷新 works on the orb the player has open, so it asks the
// same way . For unopened orbs (pending cards) Mine still decides.
inline bool Opens(const Local& me,UP n) noexcept {
 return (Read<U32>(n+0x78)&31u)==18u&&(Read<std::uint16_t>(n+0xCA)&0x4040)==0x4040&&Owner(n)==object_choice_split::Fold(me.slot);
}
inline bool Ours(const Group& g,UP n) noexcept {return Mine(g.me,n)||(g.opened&&Opens(g.me,n));}
inline bool ReadGroup(UP manager,UP selected,Group& g,bool opening=false) noexcept {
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
  if(!Mine(g.me,n)&&opening&&g.network&&!g.object&&Opens(g.me,n))g.opened=true;
  else if(!Mine(g.me,n)){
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
//  the cards on offer in one orb never all carry a downside.
// 荷莱·露的赐福 8979030 is not in it  . A new card with a downside goes in here, sorted.
inline constexpr U32 Drawbacks[]={
 8700002,8710002,                                          // 腐败眷属的命运, 鲜血贵族的命运
 8972191,                                                  // 月之公主的命运
 8974002,8974003,8974004,8974005,8974006,8974012,8974014,8974036,  // 觉悟: 米莉森, 亚历山大, 蕾娜菈, 维克, 白狼战鬼, 结晶人, 休里耶, 石像鬼
 8974130,                                                  // 盲眼戈夫的觉悟
 8975700,8976020,8976070,8976200,8976210,          // 亮出你的剑, 回归基本功, 玛丽卡就是拉达冈+10, 玻璃大炮, 夏波利利之祸
 8979000,8979010,8979020,                                  // 觉悟: 拉塔恩, 玛莲妮亚, 蒙格
 9778630};                                                 // 芦苇的命运
static_assert(std::size(Drawbacks)==21&&std::is_sorted(std::begin(Drawbacks),std::end(Drawbacks)));
inline bool Drawback(U32 id) noexcept {if(const auto* p=pack_v1::Item(id))return (p->v.flags&ENR_NEGATIVE)!=0;return std::binary_search(std::begin(Drawbacks),std::end(Drawbacks),id);}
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
  &&(!pack_v1::Generation()||AllowedItem(row))
  &&(!exclude||exclude==~0u||!RewardEligibilityFlagHook(flags,exclude));
}
inline bool Contains(Table& table,U32 id,U32 cls,void* flags,bool check) noexcept {
 for(U32 j=0;j<table.rows.count;++j){
  const UP row=quest_odds::RowAt(table.rows,j);
  if(Card(row)&&Read<U32>(row+8)==id&&(!check||Allowed(row,cls,flags)))return true;
 }
 return false;
}
inline U32 Weight(U32,UP row) noexcept {
 return style::Weighted(Read<U32>(row+8),Read<std::uint16_t>(row+12),row);   // the recipient is the local player here
}
struct Slot {
 U32 old{},pool{},choices[3]{},n{},poolMask{};
 const char* reason{};
};
struct DeckFilter {
 ability_deck::List list;
 U32 offer[3]{};
 bool Allows(U32 item) const noexcept {
  return list.CanOffer(item)&&std::find(std::begin(offer),std::end(offer),item)==std::end(offer);
 }
};
inline void Options(const Group& g,U32 index,void* flags,U32 cls,Slot& slot,bool reroll=false,U32 salt=0,bool clean=false,const DeckFilter* deck=nullptr) noexcept {
 const UP n=g.nodes[index];const U32 id=slot.old=Goods(n);
 if(id<8000000||Read<U8>(n+0x20)!=1||Read<std::uint16_t>(n+0x70)!=1)return;
 U32 originalMask=0;slot.pool=Known(n,g.me.player,g.me.slot,&originalMask);
 // With a missing private tag, 仿身 has its own exact lot. Other untagged ability cards
 // use only the intersection of their possible pools, as for received network records.
 if(deck&&!slot.pool&&!g.network&&ab10_policy::MimicDraw(g.lot))slot.pool=4200650;
 Table tables[std::size(Pools)]{};U32 count=0;
 if(reroll&&slot.pool&&!Standard(slot.pool))return;
 if(slot.pool){
  if(!Load(tables[0],slot.pool)||!Contains(tables[0],id,cls,flags,false)){Miss("table_changed",g.lot,id,slot.pool);return;}
  count=1;
 }else{
  // Native 574320 does not send packet+B8 (lot) or the table. Even where
  // several tables offer this card, a replacement in their intersection is safe.
  if(!g.network&&!deck){Miss("no_origin",g.lot,id,0);return;}
  // A later reroll must not add unrelated pools just because the replacement is more common.
  for(U32 k=0;k<std::size(Pools);++k){
   if(originalMask&&!(originalMask&(1u<<k)))continue;
   const U32 pool=Pools[k];
   if(!Load(tables[count],pool)){Miss("table_unavailable",g.lot,id,pool);return;}
   if(Contains(tables[count],id,cls,flags,false)){
    slot.poolMask|=1u<<k;
    ++count;
   }
  }
  if(!count){Miss("unknown_goods",g.lot,id,0);return;}
  if(count==1)slot.pool=tables[0].id;
 }
 bool duplicate=false;
 for(U32 j=0;j<index;++j)if(Goods(g.nodes[j])==id)duplicate=true;
 if(!deck&&!reroll&&!duplicate&&!clean)for(U32 t=0;t<count;++t)if(Contains(tables[t],id,cls,flags,true))return;
 const U32 cap=Cap(id);
 slot.reason=deck?"deck":clean?"all_drawback":reroll?"reroll":duplicate?"same_group":IsUnique(id)&&Has(g.me.player,id)?"held":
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
  if(used||(deck&&!deck->Allows(candidate))||(clean&&Drawback(candidate))||!Allowed(row,cls,flags))continue;
  for(U32 t=1;t<count&&!used;++t)used=!Contains(tables[t],candidate,cls,flags,true);
  if(used)continue;
  const U32 w=Weight(first.id,row);
  eligible[size++]={candidate,w};total+=w;
 }
 // Weighted without replacement. Three distinct candidates per slot suffice
 // for a three-way matching. Do not advance the game's RNG or redraw a lot.
 U32 seed=Read<U32>(n+0x7C)^Read<U32>(n+0x78)^id^(index*0x9E3779B9u)^salt;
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
// After the plan is made: every card that would be on offer has a downside -> one of them, picked per orb, becomes a card without
// one from the same pool at the usual weights. A weapon in the orb (Goods 0) already counts as clean.
inline void KeepOneClean(const Group& g,void* flags,U32 cls,Slot* slots,Plan& plan,bool reroll=false,U32 salt=0) noexcept {
 if(g.count<2)return;
 for(U32 i=0;i<g.count;++i)if(!Drawback(plan.items[i]?plan.items[i]:Goods(g.nodes[i])))return;
 const U32 first=(((Read<U32>(g.nodes[0]+0x7C)^salt)*0x9E3779B9u)>>16)%g.count;   // serials step by the group size
 for(U32 k=0;k<g.count;++k){
  const U32 i=(first+k)%g.count;Slot s{};
  Options(g,i,flags,cls,s,reroll,salt,true);
  if(!s.n)continue;
  if(!plan.items[i])++plan.score;
  slots[i]=s;plan.items[i]=s.choices[0];return;
 }
 Miss("no_clean_candidate",g.lot,Goods(g.nodes[0]),slots[0].pool);
}
#include "DeckDraw.inc"
inline void Refresh(const Group& g,void* flags) noexcept {
 Slot slots[3]{};Plan best{};
 const U32 cls=Read<U8>(LocalData()+0xC7);
 for(U32 i=0;i<g.count;++i)Options(g,i,flags,cls,slots[i]);
 Match(slots,g.count,0,{},best);
 KeepOneClean(g,flags,cls,slots,best);
 ApplyDeck(g,flags,cls,slots,best);
 for(U32 i=0;i<g.count;++i){
  const Slot& slot=slots[i];if(!slot.reason)continue;
  const UP n=g.nodes[i];const U32 replacement=best.items[i];
  if(!replacement){Miss("no_distinct_candidate",g.lot,slot.old,slot.pool);continue;}
  if(g.me.player!=LocalPlayer()||LocalSlot(LocalData())!=g.me.slot||!Ours(g,n)
     ||InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(n+0x28),LONG(Bits|replacement),LONG(Bits|slot.old))!=LONG(Bits|slot.old)){
   Miss("changed_record",g.lot,slot.old,slot.pool);return;
  }
  if(slot.pool||slot.poolMask){
   auto tag=Identity(n,g.me.player,g.me.slot);tag.pool=slot.pool;tag.poolMask=slot.poolMask;Remember(tag);
  }
  ++swaps;
  Log("ONCE_SWAP|path=open|source=%s|lot=%u|pool=%u|item=%u|to=%u|why=%s|slot=%u|record=%08X",
      g.object?"object":g.opened?"enemy_opened":g.network?"enemy":"private",g.lot,slot.pool,slot.old,replacement,slot.reason,g.me.slot,Read<U32>(n+0x78));
 }
}
inline void BeforeMenu(UP manager,UP selected) noexcept {
 Group group{};
 if(!ReadGroup(manager,selected,group,true)||!originalFlag||!quest_odds::Abi())return;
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
