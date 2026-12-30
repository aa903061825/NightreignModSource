// Inside reward_eligibility::once. Repair the ordinary final hand, including its clean-card guarantee.
// Never exchange a stat slot. Never add a stat row when replacing a removed card.
inline void ApplyDeck(const Group& g,void* flags,U32 cls,Slot* slots,Plan& plan,bool reroll=false,U32 salt=0) noexcept {
 DeckFilter filter{ability_deck::For(g.me.player,cls)};
 if(filter.list.hero<0)return;
 U32 out=0;
 for(U32 i=0;i<g.count;++i){
  filter.offer[i]=plan.items[i]?plan.items[i]:Goods(g.nodes[i]);
  if(filter.list.Removed(filter.offer[i]))out|=1u<<i;
 }
 if(!out)return;
 // A separate salt prevents a redraw from reusing the same quantile as the discarded choice.
 const U32 fresh=salt^0xA511E9B3u;
 Slot extra[3]{};Plan fill{};
 for(U32 i=0;i<g.count;++i)if(out>>i&1u)
  Options(g,i,flags,cls,extra[i],reroll,fresh,false,&filter);
 Match(extra,g.count,0,{},fill);
 // All offers now have a downside: try a clean alternative in any removed slot.
 // It cannot collide with any of the three downside cards. If the tables have no such
 // alternative, leave a previously clean slot untouched instead of losing the guarantee.
 bool clean=false;
 for(U32 i=0;i<g.count;++i)clean|=!Drawback(fill.items[i]?fill.items[i]:filter.offer[i]);
 if(!clean&&g.count>1){
  const U32 first=(((Read<U32>(g.nodes[0]+0x7C)^fresh)*0x9E3779B9u)>>16)%g.count;
  for(U32 k=0;k<g.count;++k){
   const U32 i=(first+k)%g.count;
   if(!(out>>i&1u))continue;
   Slot other{};Options(g,i,flags,cls,other,reroll,fresh,true,&filter);
   if(other.n){extra[i]=other;fill.items[i]=other.choices[0];clean=true;break;}
  }
  if(!clean)for(U32 i=0;i<g.count;++i)if(!Drawback(filter.offer[i])){fill.items[i]=0;break;}
 }
 for(U32 i=0;i<g.count;++i)if(out>>i&1u){
  if(!fill.items[i]){
   Miss("deck_exhausted",g.lot,filter.offer[i],extra[i].pool);
   continue;   // keep the original, fully populated plan
  }
  if(!plan.items[i])++plan.score;
  slots[i]=extra[i];plan.items[i]=fill.items[i];
 }
}

// 质变 is a single native draw. Return the index in the exact selected table, before
// the game copies the row (including its flags). No flag hook can see eventFlagId==0.
// Do not write weights, change flags or ask the game's random generator to draw again.
inline U32 DeckDirect(quest_odds::Group& rows,U32 cls,U32 index) noexcept {
 if(!TransmutationLot(generationLot)||rows.count>512||index>=rows.count)return index;
 const auto list=ability_deck::For(recipient,cls);
 if(list.hero<0||!ValidRecipient(recipient))return index;
 const UP original=quest_odds::RowAt(rows,index);
 if(!Card(original)||!list.Removed(Read<U32>(original+8)))return index;
 void* flags=reinterpret_cast<void*>(Read<UP>(imageBase+quest_odds::FlagManRva));
 if(!flags||!originalFlag)return index;
 // 4299030/40/50 are not in style::Pools, so apply the automatic weights here.
 // A table already adjusted by ScopedGenerate must never get the bonus twice.
 const U32 pool=U32(rows.id);
 const bool raised=style::depth&&std::find(std::begin(style::Pools),std::end(style::Pools),pool)!=std::end(style::Pools);
 U32 weights[512]{},total=0;
 for(U32 i=0;i<rows.count;++i){
  const UP row=quest_odds::RowAt(rows,i);
  if(!Card(row)||!list.CanOffer(Read<U32>(row+8))||!Allowed(row,cls,flags)||!AllowedItem(row))continue;
  weights[i]=raised?Read<std::uint16_t>(row+12):Weight(pool,row);
  total+=weights[i];
 }
 if(!total){Miss("deck_direct_exhausted",generationLot,Read<U32>(original+8),pool);return index;}
 LARGE_INTEGER t{};QueryPerformanceCounter(&t);
 U32 seed=t.LowPart^generationLot^index;
 seed=(seed^(seed>>16))*0x7feb352du;seed=(seed^(seed>>15))*0x846ca68bu;seed^=seed>>16;
 U32 roll=U32((std::uint64_t(seed)*total)>>32);
 for(U32 i=0;i<rows.count;++i){
  if(roll<weights[i])return i;
  roll-=weights[i];
 }
 return index;
}
