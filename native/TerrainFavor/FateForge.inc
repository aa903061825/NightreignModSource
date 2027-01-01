#pragma once
// 品质）……使用这个武器每战斗3分钟，品质直接升级……如果是红色的也会升级为金」). The card opens the volcano's own menu under a fate
// token (FateHooks.inc). Forging keeps the weapon ID: non-curse affixes stay, free slots roll, all at the weapon's quality,
// at most three. A red weapon counts as purple and stays red until its promotion turns it gold.

struct FateRecord {U32 handle{},weapon{},grade{},red{};std::array<U32,3> affix{};U64 serial{};};
FateRecord fateForged{};SRWLOCK fateLock=SRWLOCK_INIT;
std::atomic<bool> fateCommitted{}; // this menu's weapon is committed; its completion callback must not spend the volcano
std::atomic<U64> fateOpenedAt{};
void ForgetFateMenu() noexcept {fateCommitted=false;fateOpenedAt=0;}
U32 AffixQuality(U32 grade,bool red) noexcept {return red?(std::max)(grade,2u):grade;}
void ArmFate(Selection& plan,void* oldItem,void* newItem) noexcept;
Raw FateResult(Selection& s,const Raw& before) noexcept {
 s.red=(before[0x1e]&3u)!=0;
 if(s.single){ // one normal slot rolls again, everything else stays
  const std::size_t n=s.single-1u;const U32 quality=AffixQuality(s.grade,s.red);std::array<Effect,3> scratch{};Kept3 kept{};
  for(std::size_t i=0;i<3;++i){memcpy(&s.effects[i],before.data()+NormalSlots+4*i,4);memcpy(&s.deep[i],before.data()+DeepSlots+4*i,4);
   if(i!=n&&!EmptySlot(s.effects[i])&&!IsCurse(s.effects[i]))kept[i]=Semantics(s.effects[i],scratch[i]);}
  const bool had=!EmptySlot(s.effects[n])&&!IsCurse(s.effects[n]);const Effect* old=had?Semantics(s.effects[n],scratch[n]):nullptr;
  std::array<U32,3> picked{};s.filled=Choose(*s.base,s.seed,picked,kept,quality<3u&&!s.red,1u<<n,old);
  if(s.filled){s.effects[n]=TierFor(picked[n],quality);s.rolled=1u<<n;}
  return Retrait(before,s.effects,s.deep);
 }
 if(!s.promote){
  const U32 quality=AffixQuality(s.grade,s.red);
  const Upgrade u=PlanUpgrade(*s.base,s.seed,before.data(),quality,quality<3u&&!s.red,s.all);
  s.effects=u.effects;s.deep=NoDeep;s.upgraded=u.upgraded;s.moved=u.moved;s.rolled=u.rolled;s.curses=u.curses;s.reroll=u.reroll;s.filled=u.filled;
  return Retrait(before,s.effects,s.deep); // the red marker stays: the quality does not change
 }
 std::array<U32,3> normal{},deep{};
 for(std::size_t i=0;i<3;++i){memcpy(&normal[i],before.data()+NormalSlots+4*i,4);memcpy(&deep[i],before.data()+DeepSlots+4*i,4);}
 const U32 quality=s.red?3u:s.grade+1u;
 const auto up=[&](U32 id){return EmptySlot(id)?id:s.red?(IsCurse(id)?0xffffffffu:GoldTier(id)):IsCurse(id)?id:AtLeastTier(TierUp(id,1),quality);};
 for(std::size_t i=0;i<3;++i){s.effects[i]=up(normal[i]);s.deep[i]=s.red?0xffffffffu:up(deep[i]);if(s.effects[i]!=normal[i])s.upgraded|=1u<<i;}
 return s.red?VolcanoResult(before,s.effects,s.deep):Retrait(before,s.effects,s.deep);
}
void RecordFate(const Selection& s) noexcept {
 const FateRecord r{s.handle,s.newWeapon,s.promote?(s.red?3u:s.grade+1u):s.grade,!s.promote&&s.red?1u:0u,s.effects,s.serial};
 AcquireSRWLockExclusive(&fateLock);fateForged=r;ReleaseSRWLockExclusive(&fateLock);
 if(!s.promote)fateCommitted=true;
}
