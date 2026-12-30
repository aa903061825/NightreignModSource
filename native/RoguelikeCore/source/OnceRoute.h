#pragma once
// Included in reward_eligibility. A lot can roll different tables on each row.
// Keep the actual table selected for each goods ID, never infer it from rarity.
namespace once {
constexpr U32 Enemy=0x576B3E, Object=0x581CF1, Menu=0x572610, Direct=0x57339D, Award=0x5818A5;
constexpr U32 Bits=selection_abi::goodsCategoryBits;
constexpr U32 Pools[]={4200100,4200200,4200220,4200300,4200600,4200680,16511000,16511001,16511002};
constexpr bool Standard(U32 pool) noexcept {
 for(U32 p:Pools)if(pool==p)return true;
 return false;
}
constexpr bool Choice(U32 pool) noexcept {return Standard(pool)||pool==4200650||pool==4200670;}
inline U32 Goods(UP node) noexcept {
 const U32 packed=Read<U32>(node+0x28);
 return (packed>>28)==(Bits>>28)?packed&0x0FFFFFFFu:0u;
}
inline U32 Lot(UP n) noexcept {const U32 id=Read<U32>(n+0xD8,~0u);return id==~0u?0:id%100000000u;}
inline U32 Owner(UP n) noexcept {return object_choice_split::Owner(n);}
inline const char* Path(U32 site) noexcept {
 if(site==Menu)return "open";
 if(site==Enemy)return recipientScope.thread==static_cast<LONG>(GetCurrentThreadId())?"private":"enemy";
 if(site==Object)return "object";
 if(site==Direct)return "direct";
 if(site==Award)return "award";
 if(site==0x572DE2)return "probe";
 return "local";
}
struct Pick {U32 item{},pool{};};
struct Batch {UP player{}; U32 lot{},slot{},count{}; Pick picks[3]{};};
struct Draw {U32 site{},pool{}; Batch batch{}; char rejected[800]{};unsigned used{};};
inline void Flush(Draw& d) noexcept;
inline thread_local Draw* draw{};
inline thread_local Batch generated{};
#include "RerollEquipmentOrigin.h"
struct DirectGrant {UP record{}; U32 site{},lot{};};
inline thread_local DirectGrant grant{};
inline std::atomic<unsigned> blocks{},swaps{},seconds{},misses{};
inline void Miss(const char* why,U32 lot,U32 item,U32 pool) noexcept {
 if(misses.fetch_add(1,std::memory_order_relaxed)<512)
  Log("ONCE_SKIP|path=open|lot=%u|pool=%u|item=%u|why=%s",lot,pool,item,why);
}
// Bind only the node just inserted by this very dispatch. A received packet has
// no table ID. Never inherit a tag on reuse of a list address.
struct Tag {UP node{},source{},player{}; U32 handle{},serial{},lot{},item{},pool{},slot{},poolMask{};};
inline SRWLOCK tagsLock=SRWLOCK_INIT;
inline Tag tags[2048]{};
inline unsigned cursor{};
inline Tag Identity(UP n,UP player,U32 slot) noexcept {
 // 580720 fills the object handle *after* its grouping call; serial is already stable.
 const U32 handle=Read<U32>(n+0x78);
 return {n,Read<UP>(n+0x80),player,(handle&15u)==3u?handle&31u:handle,Read<U32>(n+0x7C),Lot(n),Goods(n),0,slot};
}
inline void Remember(Tag t) noexcept {
 AcquireSRWLockExclusive(&tagsLock);tags[cursor++%std::size(tags)]=t;ReleaseSRWLockExclusive(&tagsLock);
}
inline U32 Known(UP n,UP player,U32 slot,U32* mask=nullptr) noexcept {
 const auto key=Identity(n,player,slot);U32 pool=0;
 AcquireSRWLockShared(&tagsLock);
 for(unsigned i=0;i<std::size(tags);++i){
  const auto& t=tags[(cursor-1-i)%std::size(tags)];
  if(t.node==n&&t.source==key.source&&t.player==player&&t.slot==slot&&t.handle==key.handle&&
     t.serial==key.serial&&t.lot==key.lot&&t.item==key.item){pool=t.pool;if(mask)*mask=t.poolMask;break;}
 }
 ReleaseSRWLockShared(&tagsLock);return pool;
}
inline void Attach(UP n) noexcept {
 const auto& b=generated;
 if(!b.count||!b.slot||b.player!=LocalPlayer()||b.slot!=LocalSlot(LocalData())||Lot(n)!=b.lot)return;
 equipment::Bind(n+0x20,n);
 auto tag=Identity(n,b.player,b.slot);
 for(unsigned i=0;i<b.count;++i)if(tag.item==b.picks[i].item){tag.pool=b.picks[i].pool;Remember(tag);return;}
}
inline void Bind(UP manager,UP before,UP packet) noexcept {
 const auto& b=generated;
 if(!b.count||!b.slot||b.player!=LocalPlayer()||b.slot!=LocalSlot(LocalData()))return;
 const UP n=Read<UP>(manager+0x58);
 if(n==before)equipment::Bind(packet,0); // 575A47 sent a request, no local node until the reply
 if(!n||n==before||Read<UP>(n)!=before||Lot(n)!=b.lot||Read<U32>(n+0x7C)!=Read<U32>(packet+0x5C)
    ||Read<UP>(n+0x80)!=Read<UP>(packet+0x60)||Read<U32>(n+0x28)!=Read<U32>(packet+8))return;
 Attach(n);
}
// +80 is the SOURCE. Only Core's private packets are sourced from the player.
// For ordinary drops the selector is in +CA. NRSC folds 2/4/6 and 3/5, so
// require an exact local generation or a matching owner-1 reference in that case.
struct Local {UP player,source,head;U32 slot;};
inline bool Mine(const Local& me,UP n) noexcept {
 const U32 header=Read<U32>(n+0x78);
 const bool object=(header&15u)==3u;
 if(!object&&(header&15u)!=2u)return false;
 const UP src=Read<UP>(n+0x80);
 if(!(header&16u))return !object&&(src==me.source||(sixPlayerNrscBase&&src==me.source+UP(me.slot)*100));
 const auto flags=Read<std::uint16_t>(n+0xCA);
 if((flags&0x4040)!=0x4040||Owner(n)!=object_choice_split::Fold(me.slot))return false;
 if(object){
  const U32 variant=object_choice_split::Variant(n);
  if(variant==3)return object_choice_split::Recipient3(n)==me.slot;
  if(variant!=4)return false;
 }
 const U32 peers=sixPlayerNrscBase?Read<U32>(sixPlayerNrscBase+0x183018):0;
 if(!sixPlayerNrscBase||peers<=3||me.slot==1)return me.slot<=3;
 if(object){
  const UP key=Read<UP>(n+0x88);
  UP a=me.head;
  for(unsigned i=0;a&&i<4096;++i,a=Read<UP>(a)){
   if(Owner(a)==1&&object_choice_split::Variant(a)==4&&Read<UP>(a+0x80)==src&&U32(src)!=~0u&&
      U32(key)!=~0u&&key==Read<UP>(a+0x88)+100u*(me.slot-1))return true;
  }
  return false;
 }
 if(Known(n,me.player,me.slot))return true;
 if(!src||U32(src)==~0u)return false;
 const U32 serial=Read<U32>(n+0x7C);
 U32 resolved=0;
 UP a=me.head;
 for(unsigned i=0;a&&i<4096;++i,a=Read<UP>(a)){
  if(Owner(a)!=1||(Read<U32>(a+0x78)&31u)!=18||(Read<std::uint16_t>(a+0xCA)&0x4000)==0)continue;
  const UP ref=Read<UP>(a+0x80);
  const U32 first=Read<U32>(a+0x7C);
  if(!ref||U32(ref)==~0u||src<=ref||(src-ref)%100||src-ref>500||Lot(a)!=Lot(n)
     ||(serial>>24)!=(first>>24)||serial<=first||serial-first>17)continue;
  const U32 r=1+U32((src-ref)/100);
  if(object_choice_split::Fold(r)!=Owner(n)||r>peers||serial-first>3*r-1)continue;
  if(resolved&&resolved!=r)return false;
  resolved=r;
 }
 return resolved==me.slot;
}
inline constexpr U32 SelectRva=0xE79680;
struct Site {U32 rva;std::array<U8,5> bytes;};
inline constexpr Site sites[]={{0x568C60,{0xE8,0x1B,0x0A,0x91,0}},{0x569C50,{0xE8,0x2B,0xFA,0x90,0}},{0x56AF64,{0xE8,0x17,0xE7,0x90,0}}};
// Blood Star has no inclusion flag. Its first five picks are useful, but
// RepeatAbilityChoice::BloodNext saturates at 9402504 after that.
inline bool BloodFull(UP actor) noexcept {
 return ValidRecipient(actor)&&(Has(actor,repeat_choice::BloodId(repeat_choice::bloodMax))||
         recluse_latent::BloodLevel(actor)>=repeat_choice::bloodMax);
}
inline U32 DeckDirect(quest_odds::Group& rows,U32 cls,U32 index) noexcept;
using SelectFn=U32(__fastcall*)(quest_odds::Group*,U32,U32,void*);
// Some imported ItemTable rows (e.g. 8973161) have no inclusion flag. The
// selector has already excluded its pick. Reuse the same exclusion vector;
// no shared table writes, and an unchanging native selection fails closed.
inline bool AllowedItem(UP row) noexcept {
 if(!row||Read<U32>(row+4)!=1)return true;
 const auto* p=pack_v1::byItem.Get<&ENR_Affix::item>(Read<U32>(row+8));
 return !p||PackEligible(*p);
}
inline U32 CheckPick(quest_odds::Group* g,U32 cls,U32 discovery,void* taken,U32 index) {
 const auto pick=Fn<SelectFn>(SelectRva);
 for(U32 n=0;index<g->count;++n){
  if(AllowedItem(quest_odds::RowAt(*g,index)))break;
  if(!taken||n+1>=g->count||n>=31)return ~0u;
  U32 next=pick(g,cls,discovery,taken);
  if(next==index)return ~0u;
  index=next;
 }
 return index;
}
U32 __fastcall Select(quest_odds::Group* g,U32 cls,U32 discovery,void* taken) {
 auto* d=draw;
 if(!d){
  const auto index=Fn<SelectFn>(SelectRva)(g,cls,discovery,taken);
  return pack_v1::Generation()?CheckPick(g,cls,discovery,taken,index):index;
 }
 const U32 prev=d->pool,pool=U32(g->id);d->pool=pool;
 U32 index{};
 __try {
  const auto selectRow=Fn<SelectFn>(SelectRva);
  index=selectRow(g,cls,discovery,taken);
  if(index<g->count&&(pool==4200600||pool==4299040||pool==16511002)){
   const UP row=quest_odds::RowAt(*g,index);
   if(row&&Read<U32>(row+4)==1&&Read<U32>(row+8)==repeat_choice::bloodRoot&&BloodFull(recipient)){
    // The native selector already appended this ID to its exclusion vector
    // (E799C0..E79A04). Keep that entry and draw ONE alternative on exactly
    // the same table with the same class, discovery and previous choices.
    const U32 alt=selectRow(g,cls,discovery,taken);
    const UP replacement=alt<g->count?quest_odds::RowAt(*g,alt):0;
    const U32 to=replacement?Read<U32>(replacement+8):0;
    index=to==repeat_choice::bloodRoot?~0u:alt;
    ++blocks;
    Log("ONCE_BLOCK|path=%s|site=%X|lot=%u|pool=%u|slot=%u|local=%d|items=8972240/cap|to=%u",
        Path(d->site),d->site,generationLot,pool,d->batch.slot,recipient==LocalPlayer()?1:0,index==~0u?0:to);
   }
  }
  if(pack_v1::Generation())index=CheckPick(g,cls,discovery,taken,index);
  if(index<g->count&&generationLot>=6999590u&&generationLot<=6999610u)
   index=DeckDirect(*g,cls,index);
 }
 __finally {Flush(*d);d->pool=prev;}
 auto& b=d->batch;
 if((d->site==Enemy||d->site==Object)&&Choice(pool)&&b.count<3&&index<g->count){
  const UP row=quest_odds::RowAt(*g,index);
  if(row&&Read<U32>(row+4)==1)b.picks[b.count++]={Read<U32>(row+8),pool};
 }
 return index;
}
bool Install(U8* memory,UP start,std::vector<Patch>& patches) {
 constexpr UP offset=0x2480;
 Code relay;relay.absolute(reinterpret_cast<UP>(&Select));
 for(const auto& site:sites)
  if(!ExactGuard(site.rva,site.bytes.data(),site.bytes.size())){Log("ONCE_SELECTOR_REJECT|site=%X",site.rva);return false;}
 for(const auto& site:sites){
  auto p=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+offset);if(!p.address)return false;
  p.after[0]=0xE8;patches.push_back(p);
 }
 memcpy(memory+offset,relay.b.data(),relay.b.size());return true;
}
} // namespace once
