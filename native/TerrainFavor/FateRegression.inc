#pragma once
// 命运武器 through the actual hooks, with controlled native endpoints. Not an in-game test.
namespace terrain {
namespace fate_regression {
using namespace clone_regression;
constexpr U32 E=0xffffffffu;
unsigned opens{},quotas{},titles{},texts{},replaces{};U32 textId{},textCategory{};bool reinforceable{true};U32 aliasHandle{};
bool RedNow(){return (Read<U8>(Address(env->instance.data())+0x36)&3u)!=0;}
void __fastcall NativeOpen(void* state){++opens;Put(Address(state),UP(0x34000u+opens));Put(Address(state)+8,UP(90u+opens));
 Put(Address(env->menuTask.data())+0x100,UP(0x34000u+opens));Put(Address(env->menuTask.data())+0x180,UP(90u+opens));}
bool __fastcall Grade(U8* out,const U32* id){if(*id%100u>3u)return false;*out=static_cast<U8>(*id%100u);return true;} // family 41750000: white + level
U8 __fastcall Display(const void* item){const U32 id=Read<U32>(Address(item)+0x54);return (Read<U8>(Address(item)+0xce)&3u)?9u:static_cast<U8>(id%100u);}
bool __fastcall Eligible(const void* item){return Display(item)<3u;}
UP __fastcall Generate(const void* input,void* out){NativeCopy(out,input);const U8 d=Display(input);
 if(d<3u){const U32 id=Read<U32>(Address(input)+0x54)+3u-d;Put(Address(out)+0x54,id);Put(Address(out)+0xb0,id);}return Address(out);}
bool Reinforceable(U32){return reinforceable;}
void __fastcall Quota(void*,const U32*,bool,const void*,bool,bool){++quotas;}
UP __fastcall Title(void* out,U32){++titles;return Address(out);}
UP __fastcall Text(void* out,U32 category,U32 id,const wchar_t*){++texts;textCategory=category;textId=id;return Address(out);}
UP __fastcall Wrap(NativeWrapper* w,const U32* handle){w->handle=*handle;w->object=*handle==env->handle||(aliasHandle&&*handle==aliasHandle)?Address(env->instance.data()):0;return Address(w);}
void __fastcall Replace(void* container,U32 slot,U32 weapon){++replaces;U32 handle{};if(!HandleFromContainer(Address(container)+0x1c8,slot,handle))return;
 NativeWrapper w{};Wrap(&w,&handle);ChangeHook(&w,&weapon);}
void Wire(U32 weapon,bool red,const std::array<U32,3>& normal,const std::array<U32,3>& deep){
 Reset(false);openingSource={};ForgetFateMenu();fateForged={};opens=quotas=titles=texts=replaces=0;reinforceable=true;aliasHandle=0;
 originalOpen=&NativeOpen;originalBaseGrade=&Grade;originalDisplayGrade=&Display;originalEligibility=&Eligible;originalGenerate=&Generate;originalReinforceable=&Reinforceable;
 originalQuota=&Quota;originalTitle=&Title;nativeText=&Text;nativeWrap=&Wrap;nativeReplace=&Replace;
 env->oldWeapon=env->newWeapon=weapon;env->preimage[0x1e]=red?0xa6u:0xa4u;
 memcpy(env->preimage.data()+NormalSlots,normal.data(),12);memcpy(env->preimage.data()+DeepSlots,deep.data(),12);
 memcpy(env->instance.data()+0x18,env->preimage.data(),env->preimage.size());Put(Address(env->instance.data())+0xc,weapon);
 Put(Address(env->initial.data())+0x54,weapon);Put(Address(env->initial.data())+0xb0,weapon);env->initial[0xce]=env->preimage[0x1e];env->upgraded=env->initial;Equip(0,env->handle);
}
std::array<U32,3> Normal(){std::array<U32,3> v{};memcpy(v.data(),env->instance.data()+0x20,12);return v;}
std::array<U32,3> Deep(){std::array<U32,3> v{};memcpy(v.data(),env->instance.data()+0x48,12);return v;}
U32 WeaponNow(){return Read<U32>(Address(env->instance.data())+0xc);}
bool At(U32 id,U32 quality){return !EmptySlot(id)&&!IsCurse(id)&&TierFor(id,quality)==id;}
bool Distinct(const std::array<U32,3>& v){Effect s[3]{};const Effect* e[3]{Semantics(v[0],s[0]),Semantics(v[1],s[1]),Semantics(v[2],s[2])};
 return !Conflicts(*e[0],*e[1])&&!Conflicts(*e[1],*e[2])&&!Conflicts(*e[0],*e[2]);}
bool FlagKept(){const U32 flag=QuotaFlag;const unsigned before=quotas;QuotaHook(nullptr,&flag,true,nullptr,true,false);return quotas==before;}
// Card menu -> list -> preview -> clone chain -> commit after the menu is gone.
int Forge1(U32 quality,bool red,U32& serial){
 std::array<UP,4> state{};serial=FateOpen(state.data());if(!serial||opens!=1||!state[0])return 1;
 if(!EligibilityHook(env->initial.data()))return 2;
 U8 text[16]{};TitleHook(text,236003u);if(titles||texts!=1||textCategory!=51u||textId!=fate_forge::Card)return 3;
 if(!FlagKept())return 4;
 GenerateHook(env->initial.data(),env->upgraded.data());
 if(env->upgraded!=env->initial)return 5; // same ID, same red marker: the preview is the weapon itself
 fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::NotFound)return 6;
 MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());if(env->upgraded!=env->initial)return 7;
 CommitHook(env->items[2].data(),env->upgraded.data());
 if(env->changes!=1||WeaponNow()!=env->oldWeapon||RedNow()!=red)return 8;
 for(const U32 id:Normal())if(EmptySlot(id)||IsCurse(id))return 9;
 for(const U32 id:Deep())if(id!=E)return 10;
 if(!Distinct(Normal()))return 11;
 for(std::size_t n=0;n<env->preimage.size();++n)if(!(n>=8&&n<20)&&!(n>=DeepSlots&&n<DeepSlots+12)&&env->instance[0x18+n]!=env->preimage[n])return 12;
 if(env->removes!=1||env->applies!=1||env->removeAfterRebuild||env->applyBeforeRebuild)return 13;
 if(!FlagKept())return 14; // completion after the view closed
 if(FateForged(v)!=fate_forge::Ok||v.handle!=env->handle||v.weapon!=env->oldWeapon||v.grade!=quality||v.red!=(red?1u:0u)||memcmp(v.affix,Normal().data(),12))return 15;
 return 0;
}
int Run(){
 unsigned cases=0;
 // (17 gold rows are reached from two purple ones, so only the rungs below gold lead back to the same root.)
 // Every pool row has a rung for each quality, the rungs climb to its gold tier, and red-only triggers stay out below gold.
 for(std::size_t i=1;i<RedOnly.size();++i)if(RedOnly[i-1]>=RedOnly[i])return 1;
 for(const auto& g:terrain_catalog::Golds){const U32 id=static_cast<U32>(g.effect.id);U32 last=TierFor(id,0);
  for(U32 q=1;q<4;++q){const U32 now=TierFor(id,q);if(now!=last&&now!=TierUp(last,1))return 2;if((q<3u&&TierFor(now,0)!=TierFor(id,0))||AtLeastTier(now,0)!=now||AtLeastTier(last,q)!=now)return 3;last=now;}
  if(last!=GoldTier(id))return 4;}
 if(TierFor(8100102u,0)!=8100100u||TierFor(8100102u,1)!=8100101u||TierFor(8100102u,2)!=8100102u||TierFor(8100102u,3)!=8391000u)return 5;
 ++cases;
 for(const auto& weapon:terrain_catalog::Weapons)for(U32 q=0;q<4;++q){Raw raw{};memset(raw.data(),0xff,raw.size());
  const Upgrade u=PlanUpgrade(weapon,weapon.id+q,raw.data(),q,q<3u);if(!u.filled||!Distinct(u.effects))return 6;
  for(const U32 id:u.effects)if(!At(id,q)||(q<3u&&IsRedOnly(id)))return 7;}
 ++cases;
 // White, blue, purple, gold: forged at the own quality, then one quality per promotion with the affixes, then nothing.
 for(U32 q=0;q<4;++q)for(unsigned round=0;round<8;++round){
  Wire(41750000u+q,false,{E,E,E},{E,E,E});U32 serial{};if(const int n=Forge1(q,false,serial))return 20+n;
  for(const U32 id:Normal())if(!At(id,q))return 36;
  fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::Ok)return 37;
  for(U32 to=q+1;to<4;++to){const auto was=Normal();const unsigned changed=env->changes;env->removes=env->applies=0;env->changes=0;
   if(FatePromote(v)!=fate_forge::Ok||v.weapon!=41750000u+to||v.grade!=to||WeaponNow()!=41750000u+to||env->changes!=1)return 38;
   for(U32 i=0;i<3;++i)if(Normal()[i]!=AtLeastTier(TierUp(was[i],1),to)||v.affix[i]!=Normal()[i])return 39;
   if(env->removes!=1||env->applies!=1||env->removeAfterRebuild||env->applyBeforeRebuild||!changed)return 40;}
  for(const U32 id:Normal())if(GoldTier(id)!=id)return 41;
  const auto done=Normal();if(FatePromote(v)!=fate_forge::AlreadyGold||Normal()!=done||replaces!=3-q)return 42;
  ++cases;}
 // Red: purple affixes and still red; one promotion turns it gold, clears the marker and lifts every affix to gold.
 for(U32 level=0;level<4;++level)for(unsigned round=0;round<8;++round){
  Wire(41750000u+level,true,{8100101u,E,E},{8760050u,8200102u,E});U32 serial{};if(const int n=Forge1(level,true,serial))return 50+n;
  const auto forged=Normal();const U32 q=level==3u?3u:2u;
  if(forged[0]!=TierFor(8100101u,q)||forged[1]!=TierFor(8200102u,q)||!At(forged[2],q))return 66;
  fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::Ok||!v.red)return 67;
  if(FatePromote(v)!=fate_forge::Ok||v.red||v.grade!=3u||WeaponNow()!=41750003u||RedNow())return 68;
  for(U32 i=0;i<3;++i)if(Normal()[i]!=GoldTier(forged[i]))return 69;
  if(FatePromote(v)!=fate_forge::AlreadyGold)return 70;
  ++cases;}
 {// Own affixes stay in place and never drop: a purple one on a white weapon stays purple.
  Wire(41750000u,false,{8100102u,8880000u,E},{E,E,E});U32 serial{};if(const int n=Forge1(0,false,serial))return 80+n;
  if(Normal()[0]!=8100102u||Normal()[1]!=8880000u||!At(Normal()[2],0))return 96;
  // Three affixes already there: they stay (no reroll below gold).
  Wire(41750001u,false,{8100101u,8200101u,8880000u},{E,E,E});if(const int n=Forge1(1,false,serial))return 100+n;
  if(Normal()!=std::array<U32,3>{8100101u,8200101u,8880000u})return 116;
  // A gold weapon full of gold affixes rerolls like the volcano.
  bool moved=false;for(unsigned round=0;round<8;++round){Wire(41750003u,false,{8391000u,8391012u,8391068u},{E,E,E});if(const int n=Forge1(3,false,serial))return 120+n;moved|=Normal()!=std::array<U32,3>{8391000u,8391012u,8391068u};}
  if(!moved)return 136;++cases;}
 {// Dropped and picked up again: another handle, the same weapon and affixes.
  Wire(41750001u,false,{E,E,E},{E,E,E});U32 serial{};if(const int n=Forge1(1,false,serial))return 140+n;
  fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::Ok)return 156;
  aliasHandle=env->handle+9u;Put(Address(env->inventory.data())+env->slot*20u,U32(0));if(FateInspect(v,true)!=fate_forge::NotFound||FatePromote(v)!=fate_forge::NotFound)return 157;
  Put(Address(env->inventory.data())+17u*20u,aliasHandle);if(FateInspect(v,false)!=fate_forge::NotFound||FateInspect(v,true)!=fate_forge::Ok||v.handle!=aliasHandle||v.slot!=17u)return 158;
  Put(Address(env->instance.data())+0x20,U32(8100102u));fate_forge::View other=v;other.handle=1u;if(FateInspect(other,true)!=fate_forge::NotFound)return 159;++cases;}
 {// No further level for this weapon: nothing is written.
  Wire(41750001u,false,{E,E,E},{E,E,E});U32 serial{};if(const int n=Forge1(1,false,serial))return 160+n;
  fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::Ok)return 176;reinforceable=false;const auto was=Normal();
  if(FatePromote(v)!=fate_forge::NotReinforceable||Normal()!=was||replaces)return 177;++cases;}
 {// The volcano right after the card's menu is the volcano again: own title, own once-per-run flag, own rules.
  Wire(41750001u,false,{E,E,E},{E,E,E});U32 serial{};if(const int n=Forge1(1,false,serial))return 180+n;
  ForgetFateMenu();source={0x12000u,57u,Address(env->player.data()),Address(env->data.data()),99u};
  Put(Address(env->menuTask.data())+0x100,UP(0x12000u));Put(Address(env->menuTask.data())+0x180,UP(57u));
  U8 text[16]{};TitleHook(text,236003u);if(titles!=1||FlagKept())return 196;
  GenerateHook(env->initial.data(),env->upgraded.data());if(Read<U32>(Address(env->upgraded.data())+0x54)!=41750003u)return 197;
  // Neither menu: native everywhere.
  source={};TitleHook(text,236003u);if(titles!=2||FlagKept())return 198;
  const U32 otherFlag=9195u;Wire(41750001u,false,{E,E,E},{E,E,E});std::array<UP,4> state{};if(!FateOpen(state.data()))return 199;
  QuotaHook(nullptr,&otherFlag,true,nullptr,true,false);if(quotas!=1)return 199;
  // A weapon the catalog does not know is not offered in the card's menu.
  Put(Address(env->initial.data())+0x54,U32(999999901u));if(!Eligible(env->initial.data())||EligibilityHook(env->initial.data()))return 200;++cases;}
 {// the odds (a greatsword, free slots only), and the same at every quality.
  const auto* sword=Weapon(3000000u);if(!sword)return 210;Raw raw{};memset(raw.data(),0xff,raw.size());
  constexpr U32 N=300000;U32 any=0,three[4]{};
  for(U32 i=0;i<N;++i){const Upgrade u=PlanUpgrade(*sword,0x51ed2701ull*i+7u,raw.data(),i&3u,(i&3u)<3u);if(!u.filled||!Distinct(u.effects))return 211;
   const Trigger a=TriggerOf(u.effects[0]),b=TriggerOf(u.effects[1]),c=TriggerOf(u.effects[2]);
   any+=a!=Trigger::None||b!=Trigger::None||c!=Trigger::None;if(a!=Trigger::None&&a==b&&b==c)++three[static_cast<U32>(a)];}
  const auto pct=[&](U32 n){return 100.0*n/N;};
  printf("TERRAIN_LEAN|any=%.2f|charge3=%.3f|walk3=%.3f|kill3=%.3f\n",pct(any),pct(three[1]),pct(three[2]),pct(three[3]));
  if(pct(any)<38.0||pct(any)>41.5||pct(three[1])<.12||pct(three[1])>.21||pct(three[2])<.53||pct(three[2])>.72||pct(three[3])<.06||pct(three[3])>.15)return 212;
  // One walk trigger there already: the second and third roll follow it about every second time.
  Raw walk=raw;const U32 w=8460100u;memcpy(walk.data()+NormalSlots,&w,4);U32 full=0;
  for(U32 i=0;i<40000u;++i){const Upgrade u=PlanUpgrade(*sword,0x9e3701ull*i+3u,walk.data(),2u,true);if(u.effects[0]!=w)return 213;full+=TriggerOf(u.effects[1])==Trigger::Walk&&TriggerOf(u.effects[2])==Trigger::Walk;}
  if(full<8800u||full>11800u)return 214;++cases;}
 {// The switch: off by default and only for the menu it was set in; on, a white weapon's full three affixes roll again at white.
  const std::array<U32,3> own{8100100u,8200100u,8880000u};U32 serial{};forge_switch_abi::View v{};
  Wire(41750000u,false,own,{E,E,E});if(SwitchPoll(v))return 220;
  {std::array<UP,4> state{};serial=FateOpen(state.data());if(!serial||!SwitchPoll(v)||v.serial!=serial||v.on||!v.fate)return 221;
   if(SwitchSet(serial+1u,true)||!SwitchSet(serial,true)||!SwitchPoll(v)||!v.on||!SwitchSet(serial,false)||!SwitchPoll(v)||v.on)return 222;
   if(!SwitchSet(serial,true))return 223;serial=FateOpen(state.data());if(!SwitchPoll(v)||v.serial!=serial||v.on)return 224;}
  U32 moved=0;for(unsigned round=0;round<16;++round){Wire(41750000u,false,own,{E,E,E});std::array<UP,4> state{};serial=FateOpen(state.data());
   if(!SwitchSet(serial,true))return 225;GenerateHook(env->initial.data(),env->upgraded.data());MakeChain();GenerateHook(env->items[2].data(),env->upgraded.data());CommitHook(env->items[2].data(),env->upgraded.data());
   if(env->changes!=1||WeaponNow()!=41750000u||!Distinct(Normal()))return 226;for(const U32 id:Normal())if(!At(id,0))return 227;
   for(U32 i=0;i<3;++i)moved+=Normal()[i]!=own[i];}
  if(moved<40u)return 228;++cases;}
 {// One affix again: never the same one, its neighbours untouched, the weapon ID, red marker and every other byte too.
  for(U32 q=0;q<4;++q)for(U32 red=0;red<2;++red)for(U32 slot=0;slot<3;++slot)for(unsigned round=0;round<12;++round){
   Wire(41750000u+q,red!=0,{E,E,E},{E,E,E});U32 serial{};if(const int n=Forge1(q,red!=0,serial))return 230+n;
   fate_forge::View v{};v.serial=serial;if(FateForged(v)!=fate_forge::Ok)return 246;
   const auto was=Normal();const auto whole=env->instance;env->changes=env->removes=env->applies=0;replaces=0;
   if(FateReroll(v,slot)!=fate_forge::Ok||replaces!=1||env->changes!=1||env->removes!=1||env->applies!=1)return 247;
   const auto now=Normal();for(U32 i=0;i<3;++i)if((now[i]!=was[i])!=(i==slot)||v.affix[i]!=now[i])return 248;
   if(!Distinct(now)||!At(now[slot],AffixQuality(q,red!=0))||WeaponNow()!=41750000u+q||RedNow()!=(red!=0)||v.grade!=q)return 249;
   for(std::size_t n=0;n<env->preimage.size();++n)if(!(n>=8&&n<20)&&env->instance[0x18+n]!=whole[0x18+n])return 250;
   fate_forge::View again{};again.serial=serial;if(FateForged(again)!=fate_forge::Ok||memcmp(again.affix,was.data(),12))return 251; // the forging's record stays the forging's
  }
  fate_forge::View v{};if(FateReroll(v,3u)!=fate_forge::Unavailable)return 252;++cases;}
 printf("TERRAIN_FATE_PASS|cases=%u|same_quality_forge=4|red_keeps_marker=1|promotions=1|quota_title_scoped=1|handle_recovery=1|NOT_GAMEPLAY\n",cases);
 return 0;
}
}
int FateRegressionFixtures(){
 using namespace clone_regression;
 const UP savedImage=image;auto* memory=VirtualAlloc(nullptr,0x3c16000u,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
 if(!memory)return 400;
 image=reinterpret_cast<UP>(memory);auto* owner=new Environment;env=owner;
 const int result=fate_regression::Run();if(result)printf("TERRAIN_FATE_FAIL|case=%d\n",result);
 active.store(false);selected=nullptr;creating=nullptr;source={};openingSource={};bindings={};env=nullptr;delete owner;
 VirtualFree(memory,0,MEM_RELEASE);image=savedImage;return result?400+result:0;
}
}
