#pragma once
// These permanent abilities already use the game's category-10 saved entries.
// A temporary actor-effect reset must not revoke their acquisition.
// No reward replay, save-file write or network packet. Run-only tiers are handled below.
//all three Fates are roots. Kindred 8700002 vanished after a
// cliff death while Dynast 8710002, already listed, stayed; Reeds 9778630 is the same kind.
namespace ability_roots {
inline constexpr std::array<U32,5> roots={8330700u,8640100u,8710002u,8700002u,9778630u};
// The local writer (670FC6 -> 20B580) used to lose
// node+7C bit 4. beta14 equipment overlaps: 9 from accessories, 35 from
// custom weapon tables 100/1000000. Include the nameless records. A player
// may have a picked AND a worn node. Only inspect the individual node.
// Terminate the writer's scan with zero; zero is never an ability.
inline constexpr U32 sharedWithGear[]={
 7010500,7010700,7010900,7011000,7011200,7011600,7012000,7020000,
 7030000,7031200,7031300,7032400,7032700,7032800,7032900,7033200,
 7034100,7034600,7034700,7036200,7036300,7036400,7036500,7036800,
 7036900,7037000,7037300,7090300,7270100,7280000,7290000,7310000,
 8000000,8000001,8020000,8100000,8200000,8370000,8410100,8450100,
 8660300,9200000,9200002,9200003,0
};
inline bool Shared(U32 id) noexcept {
 for(U32 v:sharedWithGear)if(id==v)return v!=0;
 return false;
}
inline bool Worn(UP n,U32 id) noexcept {
 return Shared(id)&&(*reinterpret_cast<const U8*>(n+0x7C)&0x10);
}
inline constexpr unsigned savedFirst=31,savedCount=50;
struct Owner {UP player{},data{},handle{};};
struct State {Owner owner{};U32 removed{};std::uint64_t inspectedAt{};};
inline State recovery{};
// Slots 0..4 are the actual repeat tiers, NOT the public weapon roots.
// A charge tier already contains the total. Never sum it with the rows of earlier tiers.
inline constexpr U32 single[] = {8974500,8974501,8974502,8974503,8972447,8972448,8972449,8972454,9402631,9402632,9402633,8976210,8972180,8450100,8600300,8972241,8972242,8700002,8972245,9402501,9402502,9402503,9402504,8972260,8972270,8974001,8974002,8974003,8974004,8974005,8974006,8974007,8974008,8974009,8974010,8974011,8974012,8974014,8974029,8974030,8974031,8974032,8974033,8974034,8974035,8974036,8974037,8974038,8974039,8974102,8974130,8974240,8975100,8975102,8975106,8975107,8975700,8975300,8974300,8974400,8972170,8972160,8972193,
 8976070,8979000}; // Marika Is Radagon and Radahn’s Resolve, one permanent pick each
// Keep the base in bloodSlot and each distinct upgrade in its own recovery slot.
inline constexpr unsigned chargeSlot=5, bloodSlot=6, fixedStart=7, slots=fixedStart+unsigned(std::size(single));
// A removal belongs to one runtime slot, even when parallel card tables exceed 32 slots.
inline SRWLOCK recoveryLock=SRWLOCK_INIT;
struct Choices { U32 id[slots]{}, blood{}; bool blocked[slots]{}; };
inline Choices choices{};
inline bool inRun{};inline std::atomic<U32> session{};
inline constexpr unsigned Slot(U32 id) noexcept {
 if(id>=repeat_choice::tierBase&&id<repeat_choice::tierBase+5*repeat_choice::stride){
  const U32 k=id-repeat_choice::tierBase;
  if(k%repeat_choice::stride<repeat_choice::maximum)return k/repeat_choice::stride;
 }
 if((id>=8972040&&id<=8972042)||(id>=8972143&&id<=8972154))return chargeSlot;
 if(id==8972240)return bloodSlot;
 for(unsigned i=0;i<std::size(single);++i)if(id==single[i])return fixedStart+i;
 return slots;
}
inline void Remember(Choices& x,U32 id,unsigned count=1) noexcept {
 const unsigned k=Slot(id);if(k>=slots||x.blocked[k])return;
 x.id[k]=(std::max)(x.id[k],id);
 if(k==bloodSlot)x.blood=(std::min)(5u,x.blood+count);
}
inline bool Selected(UP player,U32 id) noexcept {
 const unsigned k=Slot(id);if(k>=slots||!player||player!=LocalPlayer())return false;
 AcquireSRWLockShared(&recoveryLock);
 const bool owned=inRun&&choices.id[k]==id;
 ReleaseSRWLockShared(&recoveryLock);return owned;
}
inline void Expedition(bool running) noexcept {
 if(inRun==running)return; // update thread only writes this
 AcquireSRWLockExclusive(&recoveryLock);choices={};inRun=running;++session;ReleaseSRWLockExclusive(&recoveryLock);
}
// Put back from the kept list (AbilityKeep.h): the run knows about it again, as after the pick.
inline void Own(U32 id,unsigned count) noexcept {
 const auto k=Slot(id);if(k>=slots)return;
 AcquireSRWLockExclusive(&recoveryLock);
 if(inRun&&!choices.blocked[k]){
  Remember(choices,id,0);
  if(k==bloodSlot)choices.blood=(std::max)(choices.blood,(std::min)(count,5u));
 }
 ReleaseSRWLockExclusive(&recoveryLock);
}
inline std::atomic<unsigned> reports{};
inline int Index(U32 id) noexcept {
 for(unsigned i=0;i<roots.size();++i)if(roots[i]==id)return static_cast<int>(i);
 return -1;
}
inline bool Same(Owner a,Owner b) noexcept {return a.player==b.player&&a.data==b.data&&a.handle==b.handle;}
inline Owner LocalOwner(UP player) noexcept {
 const UP data=LocalData(),manager=Read<UP>(player+0x190),handle=Read<UP>(player+8);
 if(!player||player!=LocalPlayer()||!data||!handle||Read<UP>(player+0x5A0)!=data||!manager||Read<UP>(manager+0x10)!=player)return {};
 return {player,data,handle};
}
inline bool Removed(Owner owner,U32 id) noexcept {
 const int index=Index(id);if(index<0)return false;
 AcquireSRWLockShared(&recoveryLock);
 const bool removed=Same(recovery.owner,owner)&&(recovery.removed&(1u<<index))!=0;
 ReleaseSRWLockShared(&recoveryLock);return removed;
}
inline bool ReadSaved(Owner owner,std::array<U32,savedCount*2>& entries) noexcept {
 if(!owner.player||!Same(owner,LocalOwner(owner.player)))return false;
 const UP saved=Read<UP>(owner.data+0x700);if(!saved)return false;
 __try {
  std::array<U32,savedCount*2> after{};
  memcpy(entries.data(),reinterpret_cast<const void*>(saved+savedFirst*8),sizeof entries);
  memcpy(after.data(),reinterpret_cast<const void*>(saved+savedFirst*8),sizeof after);
  return entries==after&&Read<UP>(owner.data+0x700)==saved&&Same(owner,LocalOwner(owner.player));
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool Contains(const std::array<U32,savedCount*2>& entries,U32 id) noexcept {
 for(unsigned i=0;i<savedCount;++i)if(entries[i*2]==id)return true;
 return false;
}
inline bool SavedOwns(UP player,U32 id) noexcept {
 if(Index(id)<0)return false;
 const auto owner=LocalOwner(player);if(!owner.player||Removed(owner,id))return false;
 std::array<U32,savedCount*2> entries{};
 return ReadSaved(owner,entries)&&Contains(entries,id);
}
// Preserve living entries that the native priority system currently suppresses.
// Only an absent or retired record can be restored from an actual saved entry.
inline bool Present(Owner owner,U32 id,bool& present) noexcept {
 present=false;const UP manager=Read<UP>(owner.player+0x190),head=Read<UP>(manager+8);
 if(!manager||Read<UP>(manager+0x10)!=owner.player)return false;
 UP checkpoint=head;unsigned used=0,period=1,span=0;
 for(UP node=head;node;){
  if(node<0x10000||node>0x00007fffffffff80ULL||used==4096)return false;
  // Brent cycle check on the same links. No extra loads from the actor.
  if(used && node==checkpoint)return false;
  if(span==period){checkpoint=node;period*=2;span=0;}
  ++span;++used;
  __try {
   if(*reinterpret_cast<const U32*>(node+8)==id&&(*reinterpret_cast<const U32*>(node+0x68)&0x80000003u)==0)present=true;
   node=*reinterpret_cast<const UP*>(node+0x38);
  }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 }
 return manager==Read<UP>(owner.player+0x190)&&head==Read<UP>(manager+8)&&Same(owner,LocalOwner(owner.player));
}
inline std::atomic<U32> farewellRemovals{},senseRemovals{};
inline void ExplicitlyRemoved(UP player,U32 id) noexcept {
 const int index=Index(id);const auto owner=LocalOwner(player);if(!owner.player)return;
 if(id==8974007)++farewellRemovals;
 if(id==8974102)++senseRemovals;
 const unsigned k=Slot(id);
 if(k<slots){
  AcquireSRWLockExclusive(&recoveryLock);
  if(inRun&&(!choices.id[k]||choices.id[k]==id)){
   choices.blocked[k]=true;choices.id[k]=0;if(k==bloodSlot)choices.blood=0;
  }
  ReleaseSRWLockExclusive(&recoveryLock);
 }
 if(index<0)return;
 AcquireSRWLockExclusive(&recoveryLock);
 if(!Same(recovery.owner,owner))recovery={owner,0,0};
 recovery.removed|=1u<<index;
 ReleaseSRWLockExclusive(&recoveryLock);
}
inline bool RemovalResult(UP player,U32 id,bool removed) noexcept {
 if(removed)ExplicitlyRemoved(player,id);
 return removed;
}
inline void Acquired(UP player,U32 id,U32 item,unsigned quantity,bool nested) noexcept {
 const int index=Index(id);const auto owner=LocalOwner(player);
 if(!owner.player||nested||item!=(selection_abi::goodsCategoryBits|id)||!quantity)return;
 const unsigned k=Slot(id);
 if(k<slots){
  AcquireSRWLockExclusive(&recoveryLock);
  if(inRun){choices.blocked[k]=false;Remember(choices,id);}
  ReleaseSRWLockExclusive(&recoveryLock);
 }
 if(index<0)return;
 AcquireSRWLockExclusive(&recoveryLock);
 if(!Same(recovery.owner,owner))recovery={owner,0,0};
 recovery.removed&=~(1u<<index);
 ReleaseSRWLockExclusive(&recoveryLock);
}
// Like the existing saved-root pass, include suppressed entries but skip retired nodes.
// Read once per poll. No actor pointers are retained across a death or map change.
inline void RestoreChoices(Owner owner,const std::array<U32,savedCount*2>& entries) noexcept {
 if(!inRun)return;
 Choices saved{},want{};
 for(unsigned i=0;i<savedCount;++i)Remember(saved,entries[i*2]);
 AcquireSRWLockExclusive(&recoveryLock);
 for(unsigned k=0;k<slots;++k)if(!choices.blocked[k]&&saved.id[k]){
  choices.id[k]=(std::max)(choices.id[k],saved.id[k]);
  if(k==bloodSlot)choices.blood=(std::max)(choices.blood,saved.blood);
 }
 want=choices;
 ReleaseSRWLockExclusive(&recoveryLock);
 bool any=false;for(auto id:want.id)any|=id!=0;if(!any)return;
 const UP m=Read<UP>(owner.player+0x190),head=Read<UP>(m+8);
 if(!m||Read<UP>(m+0x10)!=owner.player)return;
 U32 have[slots]{},steps=0;
 __try {
  for(UP n=head;n;n=*reinterpret_cast<const UP*>(n+0x38)){
   if(++steps>4096||n<0x10000||n>0x00007fffffffff80ULL)return;
   if(*reinterpret_cast<const U32*>(n+0x68)&0x80000003u)continue;
   const U32 id=*reinterpret_cast<const U32*>(n+8);const unsigned k=Slot(id);
   if(k<slots&&id>=want.id[k]&&!Worn(n,id))++have[k];
  }
 }__except(EXCEPTION_EXECUTE_HANDLER){return;}
 if(head!=Read<UP>(m+8)||m!=Read<UP>(owner.player+0x190))return;
 for(unsigned k=0;k<slots;++k){
  const U32 id=want.id[k],need=k==bloodSlot?want.blood:1u;
  if(!id||have[k]>=need)continue;
  if(!Same(owner,LocalOwner(owner.player))||!Selected(owner.player,id))return;
  // At most one per kind per poll; the next poll observes the actual result.
  __try {Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(owner.player),static_cast<int>(id),false);}
  __except(EXCEPTION_EXECUTE_HANDLER){return;}
  static unsigned lines{};if(lines++<80)Log("ABILITY_RUN_RESTORE|id=%u|had=%u|need=%u|saved=%u",id,have[k],need,saved.id[k]);
 }
}
inline void Tick(UP player,std::uint64_t now) noexcept {
 const auto owner=LocalOwner(player);
 if(!owner.player||!ready.load(std::memory_order_acquire)||readyData.load()!=owner.data||!installed.load()||faulted.load())return;
 const UP health=Read<UP>(Read<UP>(player+0x1B8));
 const int hp=Read<int>(health+0x140,-1),maximum=Read<int>(health+0x144,-1);
 if(!health||Read<UP>(health+8)!=player||hp<=0||maximum<=0||hp>maximum)return;
 U32 removed{};
 AcquireSRWLockExclusive(&recoveryLock);
 if(!Same(recovery.owner,owner))recovery={owner,0,0};
 const bool due=!recovery.inspectedAt||now<recovery.inspectedAt||now-recovery.inspectedAt>=250;
 if(due)recovery.inspectedAt=now;
 removed=recovery.removed;
 ReleaseSRWLockExclusive(&recoveryLock);
 if(!due)return;
 std::array<U32,savedCount*2> entries{};if(!ReadSaved(owner,entries))return;
 RestoreChoices(owner,entries);
 for(unsigned i=0;i<roots.size();++i){
  const U32 id=roots[i];if((removed&(1u<<i))||!Contains(entries,id)||Selected(player,id))continue;
  bool present{};if(!Present(owner,id,present))return;if(present)continue;
  // Re-read the actual saved permission and identity immediately before apply.
  if(!SavedOwns(player,id)||!Same(owner,LocalOwner(player)))return;
  __try {Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(id),false);}
  __except(EXCEPTION_EXECUTE_HANDLER){Log("ABILITY_ROOT_RESTORE_EXCEPTION|effect=%u|no_reward_replay",id);return;}
  if(reports.fetch_add(1)<64)Log("ABILITY_ROOT_RESTORED|effect=%u|native_saved_category10=1|no_new_acquisition_or_reward=1",id);
 }
}
}
