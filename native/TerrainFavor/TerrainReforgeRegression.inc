#pragma once
// Actual hook functions with controlled native endpoints. Not an in-game test.
namespace terrain {
namespace reforge_regression {
using namespace clone_regression;
U8 display{},base{};bool targetExists{true},reinforceable{true};unsigned eligibilityCalls{},generateCalls{},gradeCalls{},cases{};
bool __fastcall NativeEligibility(const void*) {++eligibilityCalls;return display<3u;}
bool CanReinforce(U32){return reinforceable;}
U8 __fastcall NativeDisplay(const void*) {return display;}
bool __fastcall NativeGrade(U8* out,const U32* id) {
 ++gradeCalls;
 if(*id==env->oldWeapon){*out=base;return true;}
 if(targetExists&&*id==env->newWeapon){*out=3u;return true;}
 return false;
}
UP __fastcall NativeGenerate(const void* input,void* out) {
 ++generateCalls;NativeCopy(out,input);
 // Mirror native 8BCC73: an already-gold or red display returns a valid old copy.
 if(display<3u){Put(Address(out)+0x54,env->newWeapon);Put(Address(out)+0xb0,env->newWeapon);}
 return Address(out);
}
void Setup(U8 shown,U8 underlying,U32 weapon,bool tagged=true) {
 Reset(tagged);openingSource={};display=shown;base=underlying;targetExists=true;reinforceable=true;
 eligibilityCalls=generateCalls=gradeCalls=0;
 originalEligibility=&NativeEligibility;originalDisplayGrade=&NativeDisplay;originalBaseGrade=&NativeGrade;originalGenerate=&NativeGenerate;originalReinforceable=&CanReinforce;
 env->oldWeapon=weapon;env->newWeapon=weapon+3u-underlying;
 Put(Address(env->initial.data())+0x54,weapon);Put(Address(env->initial.data())+0xb0,weapon);
 env->initial[0xce]=shown==9u?0xa5u:0xa4u;
 env->preimage[0x1e]=env->initial[0xce];
 memcpy(env->instance.data()+0x18,env->preimage.data(),env->preimage.size());Put(Address(env->instance.data())+0xc,weapon);
 env->upgraded=env->initial;
}
bool ResultMatches() {
 if(Read<U32>(Address(env->upgraded.data())+0x54)!=env->newWeapon)return false;
 if(Read<U32>(Address(env->upgraded.data())+0xb0)!=env->newWeapon)return false;
 if((env->upgraded[0xce]&3u)!=0u||(env->upgraded[0xce]&0xfcu)!=(env->initial[0xce]&0xfcu))return false;
 // No skill, magic, slot, dynamic handle or unrelated UiItem field is changed.
 for(std::size_t n=0;n<env->initial.size();++n){
  if((n>=0x54&&n<0x58)||(n>=0xb0&&n<0xb4)||n==0xce)continue;
  if(env->initial[n]!=env->upgraded[n])return false;
 }
 return true;
}
int OneTarget(U8 shown,U8 underlying,U32 weapon) {
 Setup(shown,underlying,weapon);const auto initial=env->initial;
 if(!EligibilityHook(env->initial.data())||eligibilityCalls!=1)return 1;
 GenerateHook(env->initial.data(),env->upgraded.data());
 if(generateCalls!=1||!ResultMatches()||env->initial!=initial||!Unchanged()||env->changes)return 2;
 MakeChain(); // actual clone propagation; source menu now closed.
 GenerateHook(env->items[2].data(),env->upgraded.data());
 if(generateCalls!=2||!ResultMatches())return 3;
 CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->changes!=1||env->rewrittenAtRefresh!=1||!PositiveAndPreserved())return 4;
 if(Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon)return 5;
 ++cases;return 0;
}
int Reforged(U8 shown,U8 underlying,U32 weapon,int equipSlot,bool wrongCtrl=false,bool moved=false) {
 Setup(shown,underlying,weapon);const U32 other=env->handle+7u;Equip(1,other);
 if(equipSlot>=0){Equip(static_cast<U32>(equipSlot),env->handle);if(moved)env->equipped[equipSlot]=other+1u;}
 if(wrongCtrl)Put(Address(env->ctrl.data()),image+0x1234u);
 if(!EligibilityHook(env->initial.data()))return 1;
 MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->changes!=1||env->rewrittenAtRefresh!=1||!PositiveAndPreserved()||Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon)return 2;
 if(env->removeAfterRebuild||env->applyBeforeRebuild)return 3; // old list removed before, new list applied after the rebuild
 if(env->ctrlCache[1]!=other)return 4;                         // other hand slots untouched
 const bool hit=equipSlot>=0&&!wrongCtrl;
 if(env->removes!=(hit?1u:0u)||env->applies!=(hit&&!moved?1u:0u))return 5;
 if(hit&&env->ctrlCache[equipSlot]!=(moved?0u:env->handle))return 6;
 ++cases;return 0;
}
// give the weapon its own affixes (normal + Deep of Night) before the forge.
void Slots(const std::array<U32,3>& normal,const std::array<U32,3>& deep){
 memcpy(env->preimage.data()+NormalSlots,normal.data(),12);memcpy(env->preimage.data()+DeepSlots,deep.data(),12);
 memcpy(env->instance.data()+0x18,env->preimage.data(),env->preimage.size());
}
std::array<U32,3> Normal(){std::array<U32,3> v{};memcpy(v.data(),env->instance.data()+0x20,12);return v;}
std::array<U32,3> Deep(){std::array<U32,3> v{};memcpy(v.data(),env->instance.data()+0x48,12);return v;}
// Full native chain (eligibility -> clone chain -> generate -> commit -> change) with the weapon in right hand 1.
int UpgradeChain(U8 shown,U8 underlying,U32 weapon,const std::array<U32,3>& normal,const std::array<U32,3>& deep){
 Setup(shown,underlying,weapon);Slots(normal,deep);Equip(0,env->handle);
 if(!EligibilityHook(env->initial.data()))return 1;
 MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->changes!=1||env->rewrittenAtRefresh!=1||Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon||(env->instance[0x36]&3u))return 2;
 for(std::size_t n=0;n<env->preimage.size();++n)if(!(n>=8&&n<20)&&!(n>=DeepSlots&&n<DeepSlots+12)&&n!=0x1e&&env->instance[0x18+n]!=env->preimage[n])return 3;
 if(env->removes!=1||env->applies!=1||env->removeAfterRebuild||env->applyBeforeRebuild||env->ctrlCache[0]!=env->handle)return 4;
 return 0;
}
int Run() {
 cases=0;
 // Already-upgraded gold and intrinsically legendary gold both reforge in place.
 if(const int n=OneTarget(3,3,41750003u))return 10+n;
 if(const int n=OneTarget(3,3,1010000u))return 20+n;
 // Red is display 9, never a level in the ID arithmetic. All four underlying qualities.
 for(U8 level=0;level<4;++level)if(const int n=OneTarget(9,level,41750000u+level))return 30+10*level+n;
 // Portable stone and unannotated forge ability keep their unmodified native results.
 for(unsigned origin=0;origin<2;++origin){
  Setup(origin?9u:3u,origin?2u:3u,origin?41750002u:41750003u,false);
  if(EligibilityHook(env->initial.data())||eligibilityCalls!=1||gradeCalls)return 80;
  MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());
  if(env->upgraded!=env->initial)return 81;
  CommitHook(env->items[2].data(),env->upgraded.data());if(!Unchanged()||env->rewrittenAtRefresh)return 82;
  ++cases;
 }
 // Ordinary targets still use native generation and the existing forge affix commit.
 Setup(2,2,41750002u);if(!EligibilityHook(env->initial.data())||gradeCalls)return 83;
 MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());
 CommitHook(env->items[2].data(),env->upgraded.data());if(!PositiveAndPreserved()||env->rewrittenAtRefresh!=1)return 84;++cases;
 // A replacement menu does not inherit gold/red eligibility.
 Setup(3,3,41750003u);Put(Address(env->menuTask.data())+0x180,UP(58u));
 if(EligibilityHook(env->initial.data())||gradeCalls)return 85;++cases;
 // Same-thread annotated opening covers initial list construction; scope ends immediately.
 Setup(3,3,41750003u,false);openingSource={0,0,Address(env->player.data()),Address(env->data.data()),1u};
 if(!EligibilityHook(env->initial.data()))return 86;
 openingSource={};if(EligibilityHook(env->initial.data()))return 87;++cases;
 // A callback can outlive its menu, but cannot survive an inventory-handle substitution.
 Setup(9,2,41750002u);MakeChain();Put(Address(env->inventory.data())+env->slot*20u,env->handle+1u);
 GenerateHook(env->items[2].data(),env->upgraded.data());if(env->upgraded!=env->initial)return 88;++cases;
 // Foreign/replaced local owner is rejected even with the original pointer and slot.
 Setup(9,2,41750002u);MakeChain();Put(Address(env->world.data())+0x174e8,Address(env->otherPlayer.data()));
 GenerateHook(env->items[2].data(),env->upgraded.data());if(env->upgraded!=env->initial)return 89;++cases;
 // A missing destination row is not an invitation to invent a weapon ID.
 Setup(9,2,41750002u);targetExists=false;
 if(EligibilityHook(env->initial.data()))return 90;++cases;
 Setup(9,2,41750002u);reinforceable=false;
 if(EligibilityHook(env->initial.data()))return 97;++cases;
 Setup(3,3,1010000u);reinforceable=false;
 if(!EligibilityHook(env->initial.data()))return 98;++cases;
 // No non-weapon or unknown grade is admitted.
 Setup(9,2,41750002u);Put(Address(env->initial.data())+0x54,U32(0x40002776u));
 if(EligibilityHook(env->initial.data())||gradeCalls)return 91;++cases;
 Setup(9,4,41750004u);if(EligibilityHook(env->initial.data()))return 92;++cases;
 // Charge effects must really be selectable, not just exist in a generated catalogue.
 const auto* melee=Weapon(1000000u);if(!melee)return 93;
 const std::array<U32,8> triggers={8880000u,8880200u,8880300u,8881000u,8881200u,8881500u,8882100u,8882500u};
 std::array<bool,8> seen{};
 for(U64 seed=0;seed<10000;++seed){std::array<U32,3> selectedEffects{};if(!Choose(*melee,seed,selectedEffects))return 94;
  for(const auto id:selectedEffects){
   for(std::size_t k=0;k<triggers.size();++k)if(id==triggers[k])seen[k]=true;
   if(id==8883100u||id==8883200u||id==8883300u||id==8883400u||id==8884200u||id==8884300u)return 95;
  }
 }
 for(bool hit:seen)if(!hit)return 96;++cases;
 // : weapons ported after (Freyja's greatsword, pata, staves) are in the regenerated catalog.
 if(const int n=OneTarget(3,3,8510001u))return 100+n;
 if(const int n=OneTarget(9,2,8510000u))return 110+n;
 if(const int n=OneTarget(9,1,21510000u))return 120+n;
 if(!Weapon(33310000u)||!Weapon(41510000u)||!Weapon(88020000u))return 130;
 // Poison skin glove: the identity affix stays in slot 2, the other two become gold positives.
 for(const U32 identity:{12550010u,12550020u}){
  const U32 glove=identity==12550010u?21520001u:21530001u;
  Setup(3,3,glove);Put(Address(env->preimage.data())+12,identity);Put(Address(env->instance.data())+0x18+12,identity);
  if(!EligibilityHook(env->initial.data()))return 131;
  GenerateHook(env->initial.data(),env->upgraded.data());MakeChain();
  GenerateHook(env->items[2].data(),env->upgraded.data());CommitHook(env->items[2].data(),env->upgraded.data());
  const U32 a=Read<U32>(Address(env->instance.data())+0x20),b=Read<U32>(Address(env->instance.data())+0x24),c=Read<U32>(Address(env->instance.data())+0x28);
  if(env->changes!=1||env->rewrittenAtRefresh!=1||b!=identity||a==c)return 132;
  for(const U32 id:{a,c}){bool gold=false;for(const auto& g:terrain_catalog::Golds)if(GoldTier(static_cast<U32>(g.effect.id))==id&&!Conflicts(g.effect,*KeptAffix(identity)))gold=true;if(!gold)return 133;}
  for(std::size_t n=DeepSlots;n<DeepSlots+12;++n)if(env->instance[0x18+n]!=0xffu)return 134;
  if((env->instance[0x36]&3u)||Read<U32>(Address(env->instance.data())+0xc)!=env->newWeapon)return 135;
  ++cases;
 }
 // No kept affix: the roll is the same as before the kept-slot change (same seed, same three picks).
 {const auto* glove=Weapon(21520000u);if(!glove)return 136;
  for(U64 seed=0;seed<64;++seed){std::array<U32,3> plain{},none{};if(!Choose(*glove,seed,plain)||!Choose(*glove,seed,none,Kept3{})||plain!=none)return 137;
   std::array<U32,3> kept{};if(!Choose(*glove,seed,kept,Kept3{nullptr,KeptAffix(12550010u),nullptr})||kept[1]!=12550010u||kept[0]==kept[2])return 138;}
  ++cases;}
 // : the reforged weapon's passives are re-applied (old removed before the native rebuild, new applied after).
 if(const int n=Reforged(3,3,15040000u,0))return 140+n;          // gold same ID, right hand 1
 if(const int n=Reforged(9,2,41750002u,3))return 150+n;          // red -> gold, left hand 2
 if(const int n=Reforged(3,3,41750003u,-1))return 160+n;         // not in a hand slot: nothing to refresh
 if(const int n=Reforged(3,3,41750003u,2,true))return 170+n;     // not the native controller type: untouched
 if(const int n=Reforged(3,3,41750003u,4,false,true))return 180+n; // slot changed meanwhile: native update applies it
 // a red blue-quality weapon keeps its blue affix and trigger (now gold), loses the curse, and its deep positive
 // moves into the free normal slot at gold; the Deep of Night slots end empty.
 {constexpr U32 E=0xffffffffu;
  auto pool=[](U32 id){for(const auto& g:terrain_catalog::Golds)if(GoldTier(static_cast<U32>(g.effect.id))==id)return true;return false;};
  for(unsigned round=0;round<16;++round){
   if(const int n=UpgradeChain(9,1,41750001u,{8100101u,E,8880000u},{8760050u,8850000u,E}))return 200+n;
   if(Normal()!=std::array<U32,3>{8391000u,8391157u,GoldTier(8880000u)}||Deep()!=std::array<U32,3>{E,E,E})return 205;
  }
  ++cases;
  // Gold weapon whose three affixes are below gold: all three climb, nothing rerolls (same result every time).
  for(unsigned round=0;round<8;++round){
   if(const int n=UpgradeChain(3,3,15040000u,{8100102u,8200101u,8520001u},{E,E,E}))return 210+n;
   if(Normal()!=std::array<U32,3>{8391000u,8391012u,8391068u}||Deep()!=std::array<U32,3>{E,E,E})return 215;
  }
  ++cases;
  // Already all gold (reforged before): all three reroll from the gold pool, as previously.
  bool changed=false;
  for(unsigned round=0;round<8;++round){
   if(const int n=UpgradeChain(3,3,15040000u,{8391000u,8391012u,8391068u},{E,E,E}))return 220+n;
   const auto v=Normal();
   if(v[0]==v[1]||v[1]==v[2]||v[0]==v[2]||!pool(v[0])||!pool(v[1])||!pool(v[2]))return 225;
   changed|=v!=std::array<U32,3>{8391000u,8391012u,8391068u};
  }
  if(!changed)return 226;
  ++cases;
 }
 // Unannotated forge with no write: the controller is not touched.
 Setup(3,3,41750003u,false);Equip(0,env->handle);MakeChain();CommitHook(env->items[2].data(),env->upgraded.data());
 if(!Unchanged()||env->removes||env->applies||env->ctrlCache[0]!=env->handle)return 190;++cases;
 // Merchant anvil tier bump refreshes too; no laddered affix means no write and no refresh.
 for(const bool laddered:{true,false}){
  Reset(false);env->newWeapon=env->oldWeapon+1u;Put(Address(env->upgraded.data())+0x54,env->newWeapon);Equip(5,env->handle);
  if(laddered){const U32 ids[3]={8100101u,8760000u,8320410u};memcpy(env->instance.data()+0x20,ids,12);memcpy(env->preimage.data()+8,ids,12);}
  Anvil();
  if(env->upgrades!=1||env->removeAfterRebuild||env->applyBeforeRebuild||env->ctrlCache[5]!=env->handle)return 191;
  if(laddered?(env->removes!=1||env->applies!=1||Read<U32>(Address(env->instance.data())+0x20)!=8100102u):(env->removes||env->applies))return 192;
  ++cases;
 }
 printf("TERRAIN_REFORGE_REGRESSION_PASS|cases=%u|volcano_upgrade_existing=3|max_three=1|all_gold_reroll=1|weapon_passive_refresh=8|new_weapons=1|kept_identity_affix=2|gold_same_id=1|intrinsic_gold=1|red_underlying_grades=4|native_clone_chain=1|three_positive_before_refresh=1|portable_sources_unchanged=1|charged_trigger_rolls=8|wrong_weapon_trigger_excluded=1|NOT_GAMEPLAY\n",cases);
 return 0;
}
}
int ReforgeRegressionFixtures(){
 using namespace clone_regression;
 const UP savedImage=image;auto* memory=VirtualAlloc(nullptr,0x3c16000u,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
 if(!memory)return 150;
 image=reinterpret_cast<UP>(memory);auto* owner=new Environment;env=owner;
 const int result=reforge_regression::Run();if(result)printf("TERRAIN_REFORGE_REGRESSION_FAIL|case=%d\n",result);
 active.store(false);selected=nullptr;creating=nullptr;source={};openingSource={};bindings={};env=nullptr;delete owner;
 VirtualFree(memory,0,MEM_RELEASE);image=savedImage;return result?150+result:0;
}
}
