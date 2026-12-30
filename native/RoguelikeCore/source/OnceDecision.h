#pragma once
// Included in reward_eligibility after the virtual inclusion policy.
namespace once {
inline U32 Unique(U32 flag) noexcept {
 if(const auto* p=pack_v1::Flag(flag))return (p->v.flags&ENR_REPEAT)?0:p->v.item;
 if(const auto* r=FindRule(flag))return r->ownedEffect==r->item&&personal_tier::Family(r->item)<0?r->item:0;
 if(flag==19539904u)return 8410000;
 if(flag==energyFlag)return energyCard;
 if(ResolveFlag(flag))return resolveEffects[flag-resolveFirstFlag];
 if(flag==maleniaResolveFlag)return 8979030;
 if(flag==reeds_once::Flag)return reeds_once::Effect;
 if(flag==weaponMasterFlag)return weaponMasterCard;
 if(flag==blackKnifeOathFlag)return blackKnifeOathCard;
 if(flag==levelDownFlag)return levelDownCard;
 if(quest_policy::CardFlag(flag))return quest_policy::CardEffect[flag-quest_policy::CardFlagFirst];
 if(flag==quest_jiahao::CardFlag)return quest_jiahao::Card;
 if(ab10_policy::CardFlag(flag)&&flag!=ab10_policy::MimicFlag)return ab10_policy::CardOf[flag-ab10_policy::MimicFlag];
 return recluse_latent::CardForFlag(flag);
}
inline bool IsUnique(U32 id) noexcept {
 if(const auto* p=pack_v1::Item(id))return !(p->v.flags&ENR_REPEAT);
 if(id==morgottRule.item)return true;
 if(id==8974102u)return true;
 if(id-8975100u<8u)return heroPlayerRules[id-8975100u].item==id;
 if(!id)return false;
 if((id>=8974001u&&id<=8974012u)||id==8974014u||(id-8974029u<11u))return true;
 if(id==draw_sword::Card||id==fate_weapon::Card||id==tarnished_fate::Card||id==craftsmanCard||id==goughCard||id==clawCard)return true;
 for(auto& r:rules)if(r.item==id&&r.ownedEffect==id&&personal_tier::Family(id)<0)return true;
 for(U32 f=19530075;f<=19530095;++f)if(Unique(f)==id)return true;
 for(U32 f=19530170;f<=19530174;++f)if(Unique(f)==id)return true;
 for(U32 f=19539900;f<=19539904;++f)if(Unique(f)==id)return true;
 return id==reeds_once::Effect||id==energyCard;
}
inline U32 Cap(U32 item) noexcept {
 const int family=personal_tier::Family(item);
 if(family>=0)return personal_tier::families[family][personal_tier::lengths[family]-1];
 for(const auto& r:rules)if(r.item==item&&r.ownedEffect!=item)return r.ownedEffect;
 return 0;
}
// Log real rejected rows separately from the legacy observation counters.
// The menu reports the rejected original once per slot, not every alternative it evaluates.
inline void Flush(Draw& d) noexcept {
 if(!d.used)return;
 Log("ONCE_BLOCK|path=%s|site=%X|lot=%u|pool=%u|slot=%u|local=%d|items=%s",
     Path(d.site),d.site,generationLot,d.pool,d.batch.slot,recipient==LocalPlayer()?1:0,d.rejected);
 d.used=0;
}
inline void Block(U32 flag) noexcept {
 if(!draw||!draw->pool||draw->site==Menu||!ValidRecipient(recipient))return;
 U32 item=Unique(flag),cap=0;
 if(!item){
  if(const auto* r=FindRule(flag))item=r->item;
  else if(flag==maleniaSkillUseFlag)item=8972040;
  else if(ab10_policy::RowFlag(flag))item=ab10_policy::kMimic[flag-ab10_policy::RowFlagFirst].goods;
  else if(flag==quest_master::Flag)item=quest_master::Card;
  if(!item)return;
  cap=Cap(item);
  if(item==TalismanScarab&&TransmutationLot(generationLot))cap=0;
 }
 const auto* external=pack_v1::Item(item);
 const bool owned=external?PackHeld(recipient,*external):Has(recipient,cap?cap:item);
 const bool waiting=!owned&&!cap&&pending_rewards::Holds(item);
 if(!owned&&!waiting)return;
 ++blocks;
 // A long run can exhaust the 8 MiB sink. Batch one selector's decisions,
 // retaining every rejected item and reason, independently of reports.
 if(draw->used+32>=sizeof(draw->rejected))Flush(*draw);
 const int len=sprintf_s(draw->rejected+draw->used,sizeof(draw->rejected)-draw->used,"%s%u/%s",
     draw->used?",":"",item,waiting?"pending":cap?"cap":"held");
 if(len>0)draw->used+=unsigned(len);
}
inline void Second(UP player,U32 effect,U32 packed,unsigned qty,UP record) noexcept {
 if(!qty||packed!=(Bits|effect)||!IsUnique(effect)||!player||player!=LocalPlayer()||!Has(player,effect))return;
 const UP manager=Read<UP>(imageBase+pending_rewards::itemManager);
 U32 lot=0,pool=0;const char* path="passive";
 for(UP list:{UP(0x58),UP(0x48)}){
 UP n=Read<UP>(manager+list);
 for(unsigned i=0;n&&i<4096;++i,n=Read<UP>(n)){
  if(record!=n+0x28)continue;
  lot=Lot(n);pool=Known(n,player,LocalSlot(LocalData()));
  path=list==0x48?"object":(Read<U32>(n+0x78)&16u)?"enemy":"private";break;
 }
 if(n)break;
 }
 if(!lot&&grant.record==record){lot=grant.lot;path=Path(grant.site);}
 ++seconds;
 Log("ONCE_SECOND|path=%s|lot=%u|pool=%u|item=%u|held_before=1|slot=%u",path,lot,pool,effect,LocalSlot(LocalData()));
}
} // namespace once
