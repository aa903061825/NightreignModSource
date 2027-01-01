// Terrain favor and volcanic reforging.
// No process injection, networking, save access, global PARAM editing, or debug reward APIs.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <TlHelp32.h>
#include <bcrypt.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <limits>
#include "TerrainCatalog.generated.h"
#include "TerrainAbi.generated.h"
#include "AffixTiers.generated.h"
#include "AffixCurses.generated.h"
#include "fate_forge_api.h"
#include "forge_switch_abi.h"
namespace terrain {
using U8=unsigned char;using U32=std::uint32_t;using U64=std::uint64_t;using UP=std::uintptr_t;
using Raw=std::array<U8,0x48>;
using Effect=terrain_catalog::Effect;
HMODULE selfModule{};UP image{};
std::atomic<bool> active{};
SRWLOCK logLock=SRWLOCK_INIT,sourceLock=SRWLOCK_INIT;
struct Token {UP view{},cookie{},player{},data{};U64 serial{};bool fate{};}; // fate: opened by the 命运武器 card (FateForge.inc)
Token source{};thread_local Token openingSource{};std::atomic<U64> sequence{};
// bump: ordinary reinforcement raises each laddered affix by `steps` tiers instead of rerolling.
// Payload at instance+0x18: +8 three normal AttachEffect slots, +0x1e curse bits, +0x30 three Deep of Night
// slots (EquipParamCustomWeapon attachEffectTableId_4..6; a red weapon's curse lives there). Native 6A2950/6C12F0.
inline constexpr std::size_t NormalSlots=8,DeepSlots=0x30;
struct Selection {UP player{},data{};U64 serial{},seed{};const terrain_catalog::Weapon* base{};U32 handle{},oldWeapon{},newWeapon{},steps{};std::array<U32,3> effects{},deep{};
 U32 upgraded{},moved{},rolled{},curses{};bool reroll{},filled{true},armed{},written{},bump{};
 bool all{};U32 single{}; // all: 重随 switched on; single: reroll only normal slot single-1
 bool fate{},promote{},red{};U32 grade{};}; // grade = native 0..3 before the change (red weapons included), red = curse marker
thread_local Selection* selected{};
using OpenFn=void(__fastcall*)(void*);
using CommitFn=void(__fastcall*)(void*,void*);
using ChangeFn=void(__fastcall*)(void*,const U32*);
OpenFn originalOpen{};CommitFn originalCommit{};ChangeFn originalChange{};
using RequestFn=UP(__fastcall*)(void*,const void*);
using CopyFn=UP(__fastcall*)(void*,const void*);
RequestFn originalRequest{};CopyFn originalCopy{};
using CleanupFn=UP(__fastcall*)(void*);CleanupFn originalCleanup{};
std::atomic<U64> requestSequence{};
void Log(const char* format,...) noexcept {
 char text[1200]{};va_list args;va_start(args,format);vsnprintf_s(text,sizeof text,_TRUNCATE,format,args);va_end(args);
#ifdef TERRAIN_SELFTEST
 (void)text;
#else
 wchar_t path[32768]{};const DWORD n=GetModuleFileNameW(selfModule,path,32768);
 if(n<4||n>=32760)return;wcscpy_s(path+n-4,32768-(n-4),L".log");
 AcquireSRWLockExclusive(&logLock);FILE* f=nullptr;
 if(!_wfopen_s(&f,path,L"ab")&&f){fprintf(f,"%llu|%s\n",GetTickCount64(),text);fclose(f);}ReleaseSRWLockExclusive(&logLock);
#endif
}
template<class T>T Read(UP address,T fallback={}) noexcept {
 __try{return address?*reinterpret_cast<const T*>(address):fallback;}__except(EXCEPTION_EXECUTE_HANDLER){return fallback;}
}
bool CopyRead(void* out,UP address,std::size_t size) noexcept {
 __try {if(!address)return false;memcpy(out,reinterpret_cast<const void*>(address),size);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
UP LocalPlayer() noexcept{return Read<UP>(Read<UP>(image+0x3c0f0a8)+0x174e8);}
UP LocalData() noexcept{return Read<UP>(Read<UP>(image+0x3c078d0)+8);}
Token LiveToken() noexcept {
 const UP task=Read<UP>(Read<UP>(image+0x3c149d8)+0xa0);
 return {Read<UP>(task+0x100),Read<UP>(task+0x180),LocalPlayer(),LocalData(),0};
}
bool SameToken(const Token& a,const Token& b) noexcept {
 return a.view&&a.cookie&&a.player&&a.data&&a.view==b.view&&a.cookie==b.cookie&&a.player==b.player&&a.data==b.data;
}
bool IsSourceTag(int count,int type,U32 integer,float real) noexcept {
 if(count!=2)return false; // command ID plus the single task-local annotation
 return (type==2&&integer==terrain_catalog::SourceTag)||(type==1&&real==static_cast<float>(terrain_catalog::SourceTag));
}
bool AnnotatedForge(UP reader) noexcept {
 // Native ESD argument interface: +18 count (including command), +20 argument(index).
 // FE34AC..FE34CE ignores all arguments after the command ID. Unmodified 1:170 calls
 // have count=1 and are NEVER opted in, including the portable forge ability.
 __try {
  if(!reader)return false;const UP v=Read<UP>(reader);if(!v)return false;
  using CountFn=int(__fastcall*)(void*);using ArgFn=UP(__fastcall*)(void*,int);
  const auto countFn=reinterpret_cast<CountFn>(Read<UP>(v+0x18));const auto argFn=reinterpret_cast<ArgFn>(Read<UP>(v+0x20));
  if(!countFn||!argFn)return false;const int n=countFn(reinterpret_cast<void*>(reader));if(n!=2)return false;
  const UP arg=argFn(reinterpret_cast<void*>(reader),1);if(!arg)return false;
  const int type=Read<int>(arg+8,-1);return IsSourceTag(n,type,Read<U32>(arg),Read<float>(arg));
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void ForgetFateMenu() noexcept;
void __fastcall OpenHook(void* state,void* esdReader) {
 const bool tagged=active.load(std::memory_order_acquire)&&AnnotatedForge(reinterpret_cast<UP>(esdReader));
 // Do not hold locks across game calls. Forward the native open exactly once.
 AcquireSRWLockExclusive(&sourceLock);source={};ReleaseSRWLockExclusive(&sourceLock);
 ForgetFateMenu(); // a map forge never inherits the card's menu
 struct OpeningScope {Token previous;explicit OpeningScope(bool allow):previous(openingSource){openingSource=allow?Token{0,0,LocalPlayer(),LocalData(),1}:Token{};}~OpeningScope(){openingSource=previous;}};
 {OpeningScope opening(tagged);originalOpen(state);}
 Token candidate{};
 if(tagged){candidate={Read<UP>(reinterpret_cast<UP>(state)),Read<UP>(reinterpret_cast<UP>(state)+8),LocalPlayer(),LocalData(),++sequence};}
 AcquireSRWLockExclusive(&sourceLock);source=candidate;ReleaseSRWLockExclusive(&sourceLock);
 if(tagged)Log("FORGE_SOURCE|serial=%llu|t701006000=1|view=%p|cookie=%p|owner=%p|no_quota_write",candidate.serial,reinterpret_cast<void*>(candidate.view),reinterpret_cast<void*>(candidate.cookie),reinterpret_cast<void*>(candidate.player));
}
const terrain_catalog::Weapon* Weapon(U32 id) noexcept {
 if((id&0xf0000000u)!=0)return nullptr;
 const U32 canonical=id-id%100u; // native reinforcement is not a separate base PARAM row
 const auto& entries=terrain_catalog::Weapons;std::size_t lo=0,hi=entries.size();
 while(lo<hi){const auto m=lo+(hi-lo)/2;if(entries[m].id<canonical)lo=m+1;else hi=m;}
 return lo<entries.size()&&entries[lo].id==canonical?&entries[lo]:nullptr;
}
// Triggers of one class. With one on the weapon the
// next roll comes from its class with this chance (percent), else from the whole pool.
enum class Trigger:U8 {None,Charge,Walk,Kill};
inline constexpr std::array<U32,4> Lean={0u,10u,50u,10u};
Trigger TriggerOf(U32 id) noexcept {
 switch(id){
 case 8610300u:case 8610400u:case 8610500u:case 8610600u:
 case 8880000u:case 8880200u:case 8880300u:case 8881000u:case 8881200u:case 8881500u:case 8882100u:case 8882500u:case 8883000u:return Trigger::Charge;
 case 8460100u:case 8460300u:case 8460500u:return Trigger::Walk;
 case 8630200u:case 8630300u:case 8630400u:case 8630500u:case 8630600u:case 8630700u:case 8630800u:return Trigger::Kill;
 default:return Trigger::None;}
}
// Every kill trigger carries this kill counter beside its own; sharing it does not make two of them the same affix.
inline constexpr std::int32_t KillCounter=7998004;
bool Conflicts(const Effect& a,const Effect& b) noexcept {
 if(a.id<0||b.id<0)return false;
 if(a.id==b.id||(a.family>=0&&b.family>=0&&a.family==b.family)||(a.text>=0&&b.text>=0&&a.text==b.text)
    ||(a.exclusive>=0&&a.exclusive==b.exclusive))return true;
 for(const auto x:a.roots)if(x>=0&&x!=KillCounter)for(const auto y:b.roots)if(y>=0&&x==y)return true;
 return false;
}
U64 Next(U64& seed) noexcept {seed+=0x9e3779b97f4a7c15ull;U64 x=seed;x=(x^(x>>30))*0xbf58476d1ce4e5b9ull;x=(x^(x>>27))*0x94d049bb133111ebull;return x^(x>>31);}
// Identity affixes (poison/madness skin gloves) stay in their normal slot; the other slots reroll around them.
const Effect* KeptAffix(U32 id) noexcept {for(const auto& e:terrain_catalog::Kept)if(static_cast<U32>(e.id)==id)return &e;return nullptr;}
using Kept3=std::array<const Effect*,3>;
// Untiered triggers that only the red (cursed) weapon tables roll: 命运武器 leaves them out of ordinary weapons below gold.
// The charge ones (8880000..8883000) roll at every quality.
inline constexpr std::array<U32,7> RedOnly={8883100u,8883200u,8883400u,8884200u,8884300u,8885100u,8885200u};
bool IsRedOnly(U32 id) noexcept {return std::binary_search(RedOnly.begin(),RedOnly.end(),id);}
// mask: the slots to roll; avoid: an affix that may not come back (one affix rolled again).
bool Choose(const terrain_catalog::Weapon& weapon,U64 seed,std::array<U32,3>& result,const Kept3& kept={},bool ordinaryOnly=false,U32 mask=7u,const Effect* avoid=nullptr) noexcept {
 const Effect& intrinsic=weapon.intrinsic;
 std::array<const Effect*,3> chosen{};
 for(std::size_t n=0;n<3;++n){
  if(kept[n]){chosen[n]=kept[n];result[n]=static_cast<U32>(kept[n]->id);continue;}
  if(!(mask&(1u<<n)))continue;
  U64 total=0;std::array<bool,terrain_catalog::Golds.size()> eligible{};
  for(std::size_t i=0;i<eligible.size();++i){const auto& g=terrain_catalog::Golds[i];bool ok=(g.weaponMask&weapon.weaponMask)!=0&&!Conflicts(g.effect,intrinsic)&&!(avoid&&Conflicts(g.effect,*avoid))&&!(ordinaryOnly&&IsRedOnly(static_cast<U32>(g.effect.id)));
   for(std::size_t k=0;k<3&&ok;++k){if(k==n)continue;const Effect* other=k<n?chosen[k]:kept[k];if(other)ok=!Conflicts(g.effect,*other);}
   eligible[i]=ok;if(ok)total+=g.weight;}
  if(!total)return false;
  // The class most of the weapon's triggers belong to (a tie: the first slot's).
  std::array<U32,4> held{};Trigger lead=Trigger::None;
  for(std::size_t k=0;k<3;++k){const Effect* other=k<n?chosen[k]:k>n?kept[k]:nullptr;if(!other)continue;const Trigger c=TriggerOf(static_cast<U32>(other->id));
   if(c!=Trigger::None&&++held[static_cast<U32>(c)]>held[static_cast<U32>(lead)])lead=c;}
  if(lead!=Trigger::None&&Next(seed)%100u<Lean[static_cast<U32>(lead)]){
   U64 same=0;for(std::size_t i=0;i<eligible.size();++i)if(eligible[i]&&TriggerOf(static_cast<U32>(terrain_catalog::Golds[i].effect.id))==lead)same+=terrain_catalog::Golds[i].weight;
   if(same){total=same;for(std::size_t i=0;i<eligible.size();++i)eligible[i]=eligible[i]&&TriggerOf(static_cast<U32>(terrain_catalog::Golds[i].effect.id))==lead;}
  }
  U64 ticket=Next(seed)%total;
  for(std::size_t i=0;i<eligible.size();++i)if(eligible[i]){const auto& g=terrain_catalog::Golds[i];if(ticket<g.weight){chosen[n]=&g.effect;result[n]=static_cast<U32>(g.effect.id);break;}ticket-=g.weight;}
  if(!chosen[n])return false;
 }
 return true;
}
U32 TierLookup(const auto& table,U32 id) noexcept {
 std::size_t lo=0,hi=table.size();
 while(lo<hi){const auto m=lo+(hi-lo)/2;if(table[m].from<id)lo=m+1;else hi=m;}
 return lo<table.size()&&table[lo].from==id?table[lo].to:id;
}
// Affixes outside the generated ladders (curses, triggers, intrinsic-style rows) map to themselves.
U32 TierUp(U32 id,U32 steps) noexcept {for(U32 n=0;n<steps;++n){const U32 up=TierLookup(affix_tiers::Next,id);if(up==id)break;id=up;}return id;}
U32 GoldTier(U32 id) noexcept {return TierLookup(affix_tiers::Gold,id);}
// The rung of an affix's own ladder that belongs to weapon quality 0..3 (four rungs: one each; three: blue, purple, gold).
U32 LadderRoot(U32 id) noexcept {
 for(U32 n=0;n<4;++n){U32 below=id;for(const auto& p:affix_tiers::Next)if(p.to==id&&p.from!=id){below=p.from;break;}if(below==id)break;id=below;}
 return id;
}
U32 TierFor(U32 id,U32 quality) noexcept {
 if(quality>=3u)return GoldTier(id);
 const U32 root=LadderRoot(id);U32 rungs=1;for(U32 x=root,up=TierUp(x,1);up!=x&&rungs<5u;x=up,up=TierUp(x,1))++rungs;
 return rungs==1u?id:TierUp(root,quality+rungs>4u?quality+rungs-4u:0u);
}
// Never lowers: an affix already above the quality's rung stays.
U32 AtLeastTier(U32 id,U32 quality) noexcept {
 const U32 want=TierFor(id,quality);
 for(U32 x=want,n=0;n<4u;++n){if(x==id)return id;const U32 up=TierUp(x,1);if(up==x)break;x=up;}
 return want;
}
bool BumpSlots(const U8* traits,U32 steps,std::array<U32,3>& out) noexcept {
 bool changed=false;
 for(std::size_t i=0;i<3;++i){U32 id{};memcpy(&id,traits+4*i,4);out[i]=TierUp(id,steps);changed|=out[i]!=id;}
 return changed;
}
// Normal and Deep of Night ladders both climb; curses map to themselves.
bool BumpTraits(const U8* raw,U32 steps,std::array<U32,3>& normal,std::array<U32,3>& deep) noexcept {
 const bool a=BumpSlots(raw+NormalSlots,steps,normal),b=BumpSlots(raw+DeepSlots,steps,deep);return a||b;
}
// Same base weapon, reinforcement raised by 1..3: the number of affix tiers to climb.
U32 ReinforceSteps(U32 oldWeapon,U32 newWeapon) noexcept {
 // Not gated on the reforge catalog: weapons ported after it was generated must climb too.
 if((oldWeapon&0xf0000000u)!=0||newWeapon<=oldWeapon||newWeapon-oldWeapon>3u)return 0;
 return newWeapon-newWeapon%100u==oldWeapon-oldWeapon%100u?newWeapon-oldWeapon:0;
}
bool HandleFromContainer(UP container,U32 slot,U32& handle) noexcept {
 // Mirror the exact 1F6A00 slot lookup. 1F5A20 returns an item ID, NOT the
 // dynamic instance handle; mixing the two would silently reject every forge.
 handle=0xffffffffu;const U32 count=Read<U32>(container+8),first=Read<U32>(container+0x1c);
 if(!container||!count||count>2000000u||slot>=count)return false;
 const UP entries=Read<UP>(container+(slot<first?0x40:0x30));
 if(!entries)return false;const U32 index=slot<first?slot:slot-first;
 handle=Read<U32>(entries+static_cast<UP>(index)*20u,0xffffffffu);
 return handle!=0&&handle!=0xffffffffu;
}
bool SelectedHandle(UP data,U32 slot,U32& handle) noexcept {return HandleFromContainer(data+0x1d8+0x1c8,slot,handle);}

Raw Retrait(const Raw& before,const std::array<U32,3>& effects,const std::array<U32,3>& deep) noexcept {
 Raw after=before;
 for(std::size_t i=0;i<3;++i){memcpy(after.data()+NormalSlots+4*i,&effects[i],4);memcpy(after.data()+DeepSlots+4*i,&deep[i],4);}
 return after;
}
inline constexpr std::array<U32,3> NoDeep={0xffffffffu,0xffffffffu,0xffffffffu}; // native constructor 6C0C10 default
// Volcano result: the given normal and Deep of Night IDs, the red curse marker cleared, every other byte kept.
Raw VolcanoResult(const Raw& before,const std::array<U32,3>& effects,const std::array<U32,3>& deep) noexcept {
 Raw after=Retrait(before,effects,deep);after[0x1e]=static_cast<U8>(after[0x1e]&~3u);return after;
}
Raw Alter(const Raw& before,const std::array<U32,3>& effects) noexcept {return VolcanoResult(before,effects,NoDeep);}
// Reroll a weapon with three gold slots.
// Every non-curse affix stays and goes to its gold tier (affixes on no ladder stay as they are): normal
// slots keep their place, Deep of Night positives move into free normal slots in order, three at most. Deep of Night
// slots and curses (isDebuff rows on no ladder, AffixCurses.generated.h) are cleared with the red marker; free slots roll
// gold positives that clash with nothing kept. Three normal affixes already at the top tier (reforged before) reroll all
// three exactly as previously. Skin-glove identity affixes always stay in their slot.
bool EmptySlot(U32 id) noexcept {return id==0xffffffffu||id==0;}
bool IsCurse(U32 id) noexcept {return std::binary_search(affix_curses::Ids.begin(),affix_curses::Ids.end(),id);}
bool TopTier(U32 id) noexcept {return !EmptySlot(id)&&!IsCurse(id)&&GoldTier(id)==id;}
// Conflict semantics of an affix the weapon already has: its gold-pool row (every tier maps to the same gold row) or the bare ID.
const Effect* Semantics(U32 id,Effect& scratch) noexcept {
 if(const Effect* k=KeptAffix(id))return k;
 const U32 gold=GoldTier(id);
 for(const auto& g:terrain_catalog::Golds)if(GoldTier(static_cast<U32>(g.effect.id))==gold)return &g.effect;
 scratch={static_cast<std::int32_t>(id),-1,-1,-1,{-1,-1,-1,-1}};return &scratch;
}
// upgraded: normal slots kept in place; moved: normal slots now holding a former Deep of Night positive; rolled: new picks.
struct Upgrade {std::array<U32,3> effects{};U32 upgraded{},moved{},rolled{},curses{};bool reroll{},filled{};};
// quality 3 = the volcano (everything gold). 命运武器 keeps the weapon's quality: kept and new affixes take that quality's
// tier, and only a gold weapon full of gold affixes rerolls.
// all: the menu's 重随 switch, everything but an identity affix rolls again.
Upgrade PlanUpgrade(const terrain_catalog::Weapon& weapon,U64 seed,const U8* raw,U32 quality=3u,bool ordinaryOnly=false,bool all=false) noexcept {
 Upgrade u{};std::array<Effect,6> scratch{};Kept3 kept{};std::array<U32,3> normal{},deep{},own{};
 for(std::size_t i=0;i<3;++i){memcpy(&normal[i],raw+NormalSlots+4*i,4);memcpy(&deep[i],raw+DeepSlots+4*i,4);}
 for(const U32 id:normal)if(IsCurse(id))++u.curses;
 for(const U32 id:deep)if(IsCurse(id))++u.curses;
 for(std::size_t i=0;i<3;++i){kept[i]=KeptAffix(normal[i]);own[i]=normal[i];} // identity affixes first: a clashing affix yields to them
 u.reroll=all||(quality>=3u&&TopTier(normal[0])&&TopTier(normal[1])&&TopTier(normal[2]));
 if(!u.reroll){
  // A clash (two tiers of one affix would become two equal gold rows) drops the later one.
  auto admit=[&](U32 id,std::size_t slot,Effect& s){const Effect* e=Semantics(id,s);
   for(std::size_t k=0;k<3;++k)if(kept[k]&&Conflicts(*e,*kept[k]))return false;kept[slot]=e;own[slot]=id;return true;};
  for(std::size_t i=0;i<3;++i)if(!kept[i]&&!EmptySlot(normal[i])&&!IsCurse(normal[i])&&admit(normal[i],i,scratch[i]))u.upgraded|=1u<<i;
  for(std::size_t d=0;d<3;++d){
   if(EmptySlot(deep[d])||IsCurse(deep[d]))continue;
   for(std::size_t i=0;i<3;++i)if(!kept[i]){if(admit(deep[d],i,scratch[3+d]))u.moved|=1u<<i;break;}
  }
 }
 std::array<U32,3> picked{};u.filled=Choose(weapon,seed,picked,kept,ordinaryOnly);
 for(std::size_t i=0;i<3;++i){
  // `kept` is the gold-pool row; below gold the weapon's own affix (own) decides the tier.
  if(kept[i])u.effects[i]=quality>=3u?GoldTier(static_cast<U32>(kept[i]->id)):AtLeastTier(own[i],quality);
  else if(u.filled){u.effects[i]=TierFor(picked[i],quality);u.rolled|=1u<<i;}
  else u.effects[i]=NoDeep[i]; // nothing fits: leave the slot empty rather than refuse the upgrade
 }
 return u;
}
bool WriteSelected(UP instance,const Raw& before,const Raw& after) noexcept {
 __try {
  if(memcmp(reinterpret_cast<const void*>(instance+0x18),before.data(),before.size())!=0)return false;
  // Normal and Deep of Night AttachEffect slots and two curse-marker bits only. The separate
  // EquipParamWeapon intrinsic, reinforced ID, magic/skill and identity are untouched.
  memcpy(reinterpret_cast<void*>(instance+0x18+NormalSlots),after.data()+NormalSlots,12);
  memcpy(reinterpret_cast<void*>(instance+0x18+DeepSlots),after.data()+DeepSlots,12);
  *reinterpret_cast<U8*>(instance+0x36)=after[0x1e];
  if(memcmp(reinterpret_cast<const void*>(instance+0x18),after.data(),after.size())==0)return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){}
 __try {memcpy(reinterpret_cast<void*>(instance+0x18+NormalSlots),before.data()+NormalSlots,12);memcpy(reinterpret_cast<void*>(instance+0x18+DeepSlots),before.data()+DeepSlots,12);
  *reinterpret_cast<U8*>(instance+0x36)=before[0x1e];}__except(EXCEPTION_EXECUTE_HANDLER){}
 return false;
}
#include "FateForge.inc"
// 重随: the opening it was switched on for (Token::serial); any other menu is off.
std::atomic<U64> switchedOn{};
bool SwitchOn(U64 serial) noexcept {return serial&&switchedOn.load(std::memory_order_acquire)==serial;}
// Anvil plans are armed before the native next-level item exists; the refresh supplies it.
bool AcceptNew(Selection& s,U32 newWeapon) noexcept {
 if(!s.bump||s.newWeapon)return newWeapon==s.newWeapon;
 const U32 steps=ReinforceSteps(s.oldWeapon,newWeapon);if(!steps)return false;
 s.newWeapon=newWeapon;s.steps=steps;return true;
}
// Weapon passives (AttachEffect SpEffects incl. Deep of Night/curse) are applied by WepSpEffectEquipCtrl at
// PlayerIns+0x630 (vtable 2C1B7C8, ctor 512090). It caches each hand slot's instance handle at +0x18 (count +0x20)
// and its update (5124B0) re-applies only when that handle changes; its remove (512E90) reads the instance's derived
// SpEffect list at +0x60, which 6A1480 rebuilds through vtable+0x28. Reforge and tier bumps keep the handle, so the old
// affixes stayed applied and the new ones were never added . Detach through the controller's own remove while
// the old list is still there, and re-attach through its own apply after the native rebuild.
inline constexpr UP WepCtrlOffset=0x630,WepCtrlVtable=0x2c1b7c8;
inline constexpr U32 WepCtrlSlots=6; // 2C1B7A8: hand slots 0,2,4 / 1,3,5
using CtrlRemoveFn=void(__fastcall*)(void*,U32,bool);   // vtable+0x38 = 512E90(slot, keepEffects)
using CtrlApplyFn=void(__fastcall*)(void*,U32,U32,bool); // vtable+0x30 = 512660(slot, handle, flag)
using CtrlCurrentFn=U32(__fastcall*)(void*,U32);        // vtable+0x58 = 512920(slot): handle equipped now
struct Passives {UP ctrl{};U32 detached{},reattached{};bool found{};};
UP WeaponPassiveCtrl(UP player) noexcept {
 const UP ctrl=Read<UP>(player+WepCtrlOffset);
 return ctrl&&Read<UP>(ctrl)==image+WepCtrlVtable?ctrl:0;
}
U32 DetachPassives(UP ctrl,U32 handle) noexcept {
 U32 mask=0;if(!ctrl||!handle)return 0;
 __try {
  const UP vt=Read<UP>(ctrl),cache=Read<UP>(ctrl+0x18);const U32 count=Read<U32>(ctrl+0x20);
  const auto remove=reinterpret_cast<CtrlRemoveFn>(Read<UP>(vt+0x38));
  if(!cache||!remove||count>WepCtrlSlots)return 0;
  for(U32 i=0;i<count;++i)if(Read<U32>(cache+4u*i)==handle){remove(reinterpret_cast<void*>(ctrl),i,false);mask|=1u<<i;}
 }__except(EXCEPTION_EXECUTE_HANDLER){}
 return mask;
}
U32 ReattachPassives(UP ctrl,U32 mask,U32 handle) noexcept {
 U32 done=0;if(!ctrl||!mask)return 0;
 __try {
  const UP vt=Read<UP>(ctrl),cache=Read<UP>(ctrl+0x18);
  const auto apply=reinterpret_cast<CtrlApplyFn>(Read<UP>(vt+0x30));const auto current=reinterpret_cast<CtrlCurrentFn>(Read<UP>(vt+0x58));
  if(vt!=image+WepCtrlVtable||!cache||!apply||!current)return 0;
  for(U32 i=0;i<WepCtrlSlots;++i){
   if(!(mask&(1u<<i))||Read<U32>(cache+4u*i,0xffffffffu)!=0)continue; // already re-attached by someone else
   if(current(reinterpret_cast<void*>(ctrl),i)!=handle)continue;        // moved: the native update applies what is there now
   apply(reinterpret_cast<void*>(ctrl),i,handle,false);done|=1u<<i;
  }
 }__except(EXCEPTION_EXECUTE_HANDLER){}
 return done;
}
void __fastcall ChangeHook(void* wrapper,const U32* packedNew) {
 Selection* const s=selected;UP instance{};bool wrote=false;Raw before{},after{};
 if(active.load(std::memory_order_acquire)&&s&&s->armed&&!s->written&&s->player==LocalPlayer()&&s->data==LocalData()
    &&Read<U32>(reinterpret_cast<UP>(wrapper),0xffffffffu)==s->handle&&packedNew&&AcceptNew(*s,Read<U32>(reinterpret_cast<UP>(packedNew),0xffffffffu))){
  instance=Read<UP>(reinterpret_cast<UP>(wrapper)+8);
  if(instance&&Read<U32>(instance+0xc,0xffffffffu)==s->oldWeapon&&CopyRead(before.data(),instance+0x18,before.size())){
   if(s->fate){
    after=FateResult(*s,before);wrote=WriteSelected(instance,before,after);s->written=wrote;
   }
   else if(!s->bump){
    if(s->base){
     const Upgrade u=PlanUpgrade(*s->base,s->seed,before.data(),3u,false,s->all);
     s->effects=u.effects;s->deep=NoDeep;s->upgraded=u.upgraded;s->moved=u.moved;s->rolled=u.rolled;s->curses=u.curses;s->reroll=u.reroll;s->filled=u.filled;
     after=VolcanoResult(before,s->effects,s->deep);wrote=WriteSelected(instance,before,after);s->written=wrote;
    }
    else {s->written=true;Log("FORGE_REJECT|serial=%llu|reason=no_catalog_base|old=%u|new=%u|native_unchanged",s->serial,s->oldWeapon,s->newWeapon);}
   }
   else if(BumpTraits(before.data(),s->steps,s->effects,s->deep)){
    // Curse bits and every other byte stay; only laddered affix IDs climb.
    after=Retrait(before,s->effects,s->deep);wrote=WriteSelected(instance,before,after);s->written=wrote;
   }
   else {s->written=true;Log("TIER_BUMP_NONE|old=%u|new=%u|handle=%u|traits=%u,%u,%u|no_laddered_affix",s->oldWeapon,s->newWeapon,s->handle,s->effects[0],s->effects[1],s->effects[2]);}
  }
 }
 // Native rebuild (+vtable 10/+28), inventory dirty notification and multiplayer
 // serialization all run AFTER the selected instance has its final three traits.
 // The derived SpEffect list is rebuilt only inside originalChange: detach the old passives before it.
 Passives passives{};
 if(wrote){passives.ctrl=WeaponPassiveCtrl(s->player);passives.found=passives.ctrl!=0;passives.detached=DetachPassives(passives.ctrl,s->handle);}
 originalChange(wrapper,packedNew);
 if(wrote){
  passives.reattached=ReattachPassives(passives.ctrl,passives.detached,s->handle);
  const bool verified=Read<U32>(instance+0xc,0xffffffffu)==s->newWeapon
   &&Read<U32>(instance+0x20)==s->effects[0]&&Read<U32>(instance+0x24)==s->effects[1]&&Read<U32>(instance+0x28)==s->effects[2]
   &&Read<U32>(instance+0x48)==s->deep[0]&&Read<U32>(instance+0x4c)==s->deep[1]&&Read<U32>(instance+0x50)==s->deep[2]
   &&(Read<U8>(instance+0x36)&3u)==(after[0x1e]&3u); // cleared by the volcano; a tier bump and 命运武器 keep it (until red turns gold)
  if(s->fate||!s->bump)Log("FORGE_RULE|serial=%llu|switch=%u|single=%u",s->serial,static_cast<U32>(s->all),s->single);
  Log("%s|serial=%llu|old=%u|new=%u|handle=%u|traits=%u,%u,%u|deep=%d,%d,%d|reroll_all=%u|upgraded=%x|deep_moved=%x|rolled=%x|curses_removed=%u|fill_ok=%u|verified=%u|passive_ctrl=%u|passive_slots=%x|passive_reattached=%x|native_rebuild_after_write=1|inherent_untouched=1",s->fate?(s->single?"FATE_REROLL":s->promote?"FATE_PROMOTE":"FATE_FORGE"):s->bump?"TIER_BUMP":"FORGE_INSTANCE",s->serial,s->oldWeapon,s->newWeapon,s->handle,s->effects[0],s->effects[1],s->effects[2],static_cast<int>(s->deep[0]),static_cast<int>(s->deep[1]),static_cast<int>(s->deep[2]),static_cast<U32>(s->reroll),s->upgraded,s->moved,s->rolled,s->curses,static_cast<U32>(s->filled),static_cast<U32>(verified),static_cast<U32>(passives.found),passives.detached,passives.reattached);
  if(!verified)active.store(false,std::memory_order_release); // never repeatedly repair a failed ABI
  else if(s->fate&&!s->single)RecordFate(*s);
 }
}
// Native 8019C0 constructs one callback of size 110; its captured UiItem is
// at callback+8 (copy at 801A40, invocation at 806F20). Authenticate while the
// menu is open, then retain that exact pointer through asynchronous completion.
// Reused/canceled callback storage is invalidated at EVERY captured-item copy,
// including unannotated portable stone/ability creation. No live-menu fallback.
struct Creation {Token origin{};U32 slot{},weapon{},handle{};bool authorized{};U64 request{};};
struct Bound {UP captured{};Token origin{};U32 slot{},weapon{},handle{};U64 request{};};
thread_local Creation* creating{};
struct CreationScope {Creation* previous;explicit CreationScope(Creation* frame):previous(creating){creating=frame;}~CreationScope(){creating=previous;}};
struct Bindings {
 std::array<Bound,32> slots{};std::size_t cursor{};
 void Replace(UP captured,const Bound* replacement) noexcept {
  for(auto& b:slots)if(b.captured==captured)b={};
  if(!replacement||!captured)return;
  for(auto& b:slots)if(!b.captured){b=*replacement;return;}
  slots[cursor]=*replacement;cursor=(cursor+1)%slots.size();
 }
 Bound Peek(UP captured) const noexcept {
  for(const auto& b:slots)if(captured&&b.captured==captured)return b;return {};
 }
 Bound Take(UP captured) noexcept {
  const Bound out=Peek(captured);if(!out.captured)return {};
  // All copies belong to ONE native request, not independent reroll rights.
  for(auto& b:slots)if(b.origin.serial==out.origin.serial&&b.request==out.request&&b.handle==out.handle)b={};
  return out;
 }
};
Bindings bindings{};SRWLOCK bindingLock=SRWLOCK_INIT;
bool BoundOwner(const Bound& b,UP player,UP data,U32 slot,U32 weapon,U32 handle) noexcept {
 return b.captured&&b.origin.serial&&b.origin.player==player&&b.origin.data==data
  &&b.slot==slot&&b.weapon==weapon&&b.handle==handle;
}
UP __fastcall RequestHook(void* out,const void* input) {
 Creation frame{};frame.request=++requestSequence;
 if(active.load(std::memory_order_acquire)&&!creating){
  const Token live=LiveToken();AcquireSRWLockShared(&sourceLock);
  if(SameToken(source,live))frame.origin=source;ReleaseSRWLockShared(&sourceLock);
  frame.slot=Read<U32>(reinterpret_cast<UP>(input)+0x50,0xffffffffu);
  frame.weapon=Read<U32>(reinterpret_cast<UP>(input)+0x54,0xffffffffu);
  frame.authorized=frame.origin.serial&&Weapon(frame.weapon)&&SelectedHandle(frame.origin.data,frame.slot,frame.handle);
 }
 CreationScope scope(&frame);return originalRequest(out,input);
}
UP __fastcall CopyHook(void* destination,const void* input) {
 const UP result=originalCopy(destination,input);const UP captured=reinterpret_cast<UP>(destination);
 Bound record{};const Creation* frame=creating;
 if(active.load(std::memory_order_acquire)&&frame&&frame->authorized&&frame->origin.player==LocalPlayer()&&frame->origin.data==LocalData()
  &&Read<U32>(captured+0x50,0xffffffffu)==frame->slot&&Read<U32>(captured+0x54,0xffffffffu)==frame->weapon){
  record={captured,frame->origin,frame->slot,frame->weapon,frame->handle,frame->request};
 }
 AcquireSRWLockExclusive(&bindingLock);bindings.Replace(captured,record.captured?&record:nullptr);ReleaseSRWLockExclusive(&bindingLock);
 if(record.captured)Log("FORGE_BOUND|serial=%llu|captured=%p|slot=%u|handle=%u|old=%u|async_exact_pointer=1",record.origin.serial,destination,record.slot,record.handle,record.weapon);
 return result;
}
// 210890 copies the erased callback through vtable[0] at least twice.
// That clone is 804C90; its UiItem copy is 804CCB, NOT initial 801A40.
// The actual 806F53 commit therefore receives the final clone's address.
UP __fastcall CloneHook(void* destination,const void* input) {
 const UP result=originalCopy(destination,input);
 const UP from=reinterpret_cast<UP>(input),to=reinterpret_cast<UP>(destination);
 Bound inherited{};
 AcquireSRWLockExclusive(&bindingLock);
 const Bound parent=bindings.Peek(from);
 if(active.load(std::memory_order_acquire)&&from!=to&&parent.captured
  &&parent.origin.player==LocalPlayer()&&parent.origin.data==LocalData()
  &&Read<U32>(from+0x50,0xffffffffu)==parent.slot&&Read<U32>(from+0x54,0xffffffffu)==parent.weapon
  &&Read<U32>(to+0x50,0xffffffffu)==parent.slot&&Read<U32>(to+0x54,0xffffffffu)==parent.weapon){
  inherited=parent;inherited.captured=to;
 }
 bindings.Replace(to,inherited.captured?&inherited:nullptr);
 ReleaseSRWLockExclusive(&bindingLock);
 if(inherited.captured)Log("FORGE_CLONE|serial=%llu|request=%llu|from=%p|to=%p|slot=%u|handle=%u|exact_copy_chain=1",inherited.origin.serial,inherited.request,input,destination,inherited.slot,inherited.handle);
 return result;
}
UP __fastcall CleanupHook(void* member) {
 // 805C09 receives callback+8+78 in the exact same type's destructor.
 // Release only this copy. Surviving clones retain their authenticated lease.
 const UP address=reinterpret_cast<UP>(member);
 AcquireSRWLockExclusive(&bindingLock);bindings.Replace(address>=0x78?address-0x78:0,nullptr);ReleaseSRWLockExclusive(&bindingLock);
 return originalCleanup(member);
}
struct Scope {Selection* previous;explicit Scope(Selection* frame):previous(selected){selected=frame;}~Scope(){selected=previous;}};
bool ArmBump(Selection& plan,void* oldItem,void* newItem) noexcept {
 plan={};plan.bump=true;plan.player=LocalPlayer();plan.data=LocalData();
 plan.oldWeapon=Read<U32>(reinterpret_cast<UP>(oldItem)+0x54,0xffffffffu);
 plan.newWeapon=Read<U32>(reinterpret_cast<UP>(newItem)+0x54,0xffffffffu);
 plan.steps=ReinforceSteps(plan.oldWeapon,plan.newWeapon);
 const U32 slot=Read<U32>(reinterpret_cast<UP>(oldItem)+0x50,0xffffffffu);
 plan.armed=plan.steps&&plan.player&&plan.data&&SelectedHandle(plan.data,slot,plan.handle);
 if(plan.steps&&!plan.armed)Log("TIER_BUMP_REJECT|reason=player_or_selected_handle|old=%u|new=%u|slot=%u|native_unchanged",plan.oldWeapon,plan.newWeapon,slot);
 return plan.armed;
}
void __fastcall CommitHook(void* oldItem,void* newItem) {
 Selection plan{};Bound owned{};
 AcquireSRWLockExclusive(&bindingLock);owned=bindings.Take(reinterpret_cast<UP>(oldItem));ReleaseSRWLockExclusive(&bindingLock);
 if(active.load(std::memory_order_acquire)&&!selected&&owned.captured){
  plan.player=owned.origin.player;plan.data=owned.origin.data;plan.serial=owned.origin.serial;
  plan.oldWeapon=Read<U32>(reinterpret_cast<UP>(oldItem)+0x54,0xffffffffu);
  plan.newWeapon=Read<U32>(reinterpret_cast<UP>(newItem)+0x54,0xffffffffu);
  const U32 slot=Read<U32>(reinterpret_cast<UP>(oldItem)+0x50,0xffffffffu);
  const auto* oldBase=Weapon(plan.oldWeapon);const auto* newBase=Weapon(plan.newWeapon);
  U64 seed{};const bool random=BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&seed),sizeof seed,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
  plan.armed=oldBase&&newBase&&SelectedHandle(plan.data,slot,plan.handle)
   &&BoundOwner(owned,LocalPlayer(),LocalData(),slot,plan.oldWeapon,plan.handle)
   &&random&&Choose(*newBase,seed,plan.effects);
  plan.seed=seed;plan.base=newBase;plan.all=SwitchOn(plan.serial);
  if(owned.origin.fate)ArmFate(plan,oldItem,newItem);
  if(!plan.fate)for(auto& id:plan.effects)id=GoldTier(id); // catalog holds purple-top rows; gold reforge uses the gold tier
  if(!plan.armed)Log("FORGE_REJECT|serial=%llu|reason=bound_selection_owner_or_catalog|old=%u|new=%u|native_unchanged",plan.serial,plan.oldWeapon,plan.newWeapon);
 }
 // Unannotated legendary forge (portable ability etc.): ordinary upgrade, affixes climb with it.
 else if(active.load(std::memory_order_acquire)&&!selected)ArmBump(plan,oldItem,newItem);
 {Scope scope(plan.armed?&plan:nullptr);originalCommit(oldItem,newItem);}
 if(plan.armed&&!plan.written)Log("%s|serial=%llu|reason=selected_instance_not_reached|native_unchanged",plan.bump?"TIER_BUMP_REJECT":"FORGE_REJECT",plan.serial);
}
// Merchant anvil: vtable 2C3D700 -> 807C70 (8BCD80 next-level item -> 8093B0 commit). Reinforce +1, affixes +1 tier.
// rewrote the 807CA3 commit call instead. MMV RestoredLegendaryStones checks those exact bytes before
// installing its own 8093B0/8B7FC0 hooks and installs nothing on a mismatch (Ancient Dragon
// Smithing Stone upgrades stopped). The vtable slot lies outside every byte MMV checks.
inline constexpr UP AnvilSlot=0x2c3d700,AnvilInvoke=0x807c70;
using AnvilFn=UP(__fastcall*)(void*,void*,void*,void*);AnvilFn originalAnvil{};
bool ArmAnvil(Selection& plan,UP item) noexcept {
 plan={};plan.bump=true;plan.player=LocalPlayer();plan.data=LocalData();
 plan.oldWeapon=Read<U32>(item+0x54,0xffffffffu);
 const U32 slot=Read<U32>(item+0x50,0xffffffffu);
 if((plan.oldWeapon&0xf0000000u)!=0)return false;
 plan.armed=plan.player&&plan.data&&SelectedHandle(plan.data,slot,plan.handle);
 if(!plan.armed)Log("TIER_BUMP_REJECT|reason=player_or_selected_handle|old=%u|slot=%u|native_unchanged",plan.oldWeapon,slot);
 return plan.armed;
}
UP __fastcall AnvilInvokeHook(void* callback,void* a2,void* a3,void* a4) {
 Selection plan{};
 if(active.load(std::memory_order_acquire)&&!selected)ArmAnvil(plan,reinterpret_cast<UP>(callback)+8);
 UP result{};{Scope scope(plan.armed?&plan:nullptr);result=originalAnvil(callback,a2,a3,a4);}
 if(plan.armed&&!plan.written&&plan.newWeapon)Log("TIER_BUMP_REJECT|reason=selected_instance_not_reached|old=%u|new=%u|native_unchanged",plan.oldWeapon,plan.newWeapon);
 return result;
}
#include "TerrainReforgeTargets.inc"
#include "FateHooks.inc"
// Transactional, exact-call-site installation. Allocation/logging occurs outside
// the suspension window. Other Core/Panel DLLs and their 0x98264B hook remain intact.
inline constexpr std::size_t HookCount=terrain_abi::Calls.size();
struct Patch {UP address{};std::array<U8,5> before{},after{};DWORD protection{};};
bool Exact(UP p,const void* bytes,std::size_t n) noexcept {U8 data[32]{};return n<=sizeof data&&CopyRead(data,p,n)&&memcmp(data,bytes,n)==0;}
bool GuardImage() noexcept {
 const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);if(Read<WORD>(image)!=IMAGE_DOS_SIGNATURE)return false;
 const auto pe=image+static_cast<UP>(dos->e_lfanew);const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(pe);
 if(Read<DWORD>(pe)!=IMAGE_NT_SIGNATURE||nt->FileHeader.TimeDateStamp!=terrain_abi::Timestamp||nt->OptionalHeader.SizeOfImage!=terrain_abi::ImageSize)return false;
 for(std::size_t n=0;n<HookCount;++n)if(!Exact(image+terrain_abi::Calls[n],terrain_abi::Before[n].data(),5))return false;
 for(const auto& g:terrain_abi::Guards)if(!Exact(image+g.rva,g.bytes.data(),g.size))return false;
 const U8 slots[]={0x44,0x8b,0xf6,0x4c,0x8d,0x7f,0x20,0x41,0xbc,0x03,0,0,0};
 return Exact(image+0x6a307e,slots,sizeof slots);
}
void AbsoluteRelay(U8* p,UP destination,bool passReader) noexcept {
 if(passReader){const U8 movRdxRbx[]={0x48,0x89,0xda};memcpy(p,movRdxRbx,3);p+=3;}
 const U8 jump[]={0xff,0x25,0,0,0,0};memcpy(p,jump,6);memcpy(p+6,&destination,8);
}
struct Thread {HANDLE handle{};DWORD id{};bool suspended{};};
struct Threads {
 std::array<Thread,2048> all{};std::size_t count{};
 void Resume() noexcept {for(std::size_t i=count;i>0;--i){auto& t=all[i-1];if(t.suspended){ResumeThread(t.handle);t.suspended=false;}}}
 void Close() noexcept {Resume();for(std::size_t i=0;i<count;++i)if(all[i].handle)CloseHandle(all[i].handle);count=0;}
 ~Threads(){Close();}
 bool Collect() noexcept {
  const HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);if(snap==INVALID_HANDLE_VALUE)return false;
  THREADENTRY32 e{};e.dwSize=sizeof e;bool ok=Thread32First(snap,&e)!=FALSE;
  if(ok)do {if(e.th32OwnerProcessID==GetCurrentProcessId()&&e.th32ThreadID!=GetCurrentThreadId()){
   if(count==all.size()){ok=false;break;}
   HANDLE h=OpenThread(THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,e.th32ThreadID);
   if(!h){if(GetLastError()==ERROR_INVALID_PARAMETER)continue;ok=false;break;}
   if(GetProcessIdOfThread(h)!=GetCurrentProcessId()){CloseHandle(h);continue;}
   if(WaitForSingleObject(h,0)==WAIT_OBJECT_0){CloseHandle(h);continue;}all[count++]={h,e.th32ThreadID,false};
  }}while(Thread32Next(snap,&e));
  const DWORD error=GetLastError();CloseHandle(snap);return ok&&error==ERROR_NO_MORE_FILES;
 }
 bool Freeze(const std::array<Patch,HookCount>& patches) noexcept {
  for(std::size_t i=0;i<count;++i){auto& t=all[i];if(SuspendThread(t.handle)==static_cast<DWORD>(-1)){if(WaitForSingleObject(t.handle,0)==WAIT_OBJECT_0)continue;return false;}t.suspended=true;
   CONTEXT c{};c.ContextFlags=CONTEXT_CONTROL;if(!GetThreadContext(t.handle,&c))return false;
   for(const auto& p:patches)if(c.Rip>=p.address&&c.Rip<p.address+5)return false;
  }
  // Newly created threads would invalidate the lease. Abort without writes.
  const HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);if(snap==INVALID_HANDLE_VALUE)return false;
  THREADENTRY32 e{};e.dwSize=sizeof e;bool ok=Thread32First(snap,&e)!=FALSE;
  if(ok)do {if(e.th32OwnerProcessID==GetCurrentProcessId()&&e.th32ThreadID!=GetCurrentThreadId()){
   bool known=false;for(std::size_t i=0;i<count;++i)if(all[i].id==e.th32ThreadID&&all[i].suspended)known=true;
   if(!known){ok=false;break;}
  }}while(Thread32Next(snap,&e));const DWORD error=GetLastError();CloseHandle(snap);return ok&&error==ERROR_NO_MORE_FILES;
 }
};
bool anvilInstalled{};
void PatchAnvilSlot() noexcept {
 auto* slot=reinterpret_cast<UP*>(image+AnvilSlot);DWORD old{},ignored{};
 if(Read<UP>(image+AnvilSlot)!=image+AnvilInvoke||!VirtualProtect(slot,sizeof(UP),PAGE_READWRITE,&old))return;
 *slot=reinterpret_cast<UP>(&AnvilInvokeHook);anvilInstalled=true;VirtualProtect(slot,sizeof(UP),old,&ignored);
}
bool CommitPatches(std::array<Patch,HookCount>& patches,bool& restored) noexcept {
 for(const auto& p:patches)if(!Exact(p.address,p.before.data(),5))return false;
 std::size_t count=0;for(auto& p:patches){if(!VirtualProtect(reinterpret_cast<void*>(p.address),5,PAGE_EXECUTE_READWRITE,&p.protection))break;++count;}
 bool wrote=false;if(count==patches.size()){
  for(const auto& p:patches)memcpy(reinterpret_cast<void*>(p.address),p.after.data(),5);
  FlushInstructionCache(GetCurrentProcess(),nullptr,0);wrote=true;
  PatchAnvilSlot();
 }
 restored=true;for(std::size_t i=count;i>0;--i){DWORD old{};const auto& p=patches[i-1];if(!VirtualProtect(reinterpret_cast<void*>(p.address),5,p.protection,&old))restored=false;}
 return wrote;
}
DWORD WINAPI Install(void*) {
 image=reinterpret_cast<UP>(GetModuleHandleW(nullptr));if(!GuardImage()){Log("INSTALL_REJECT|ABI|no_patch");return 0;}
 HMODULE pinned{};if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&Install),&pinned)){Log("INSTALL_REJECT|module_pin");return 0;}
 U8* memory=nullptr;const UP start=(image+terrain_abi::ImageSize+0xffffu)&~UP(0xffffu);
 for(UP d=0;d<0x60000000u;d+=0x10000u){memory=static_cast<U8*>(VirtualAlloc(reinterpret_cast<void*>(start+d),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(memory)break;}
 if(!memory){Log("INSTALL_REJECT|relay_allocation");return 0;}
 const std::array<UP,HookCount> handlers={reinterpret_cast<UP>(&OpenHook),reinterpret_cast<UP>(&CommitHook),reinterpret_cast<UP>(&ChangeHook),reinterpret_cast<UP>(&RequestHook),reinterpret_cast<UP>(&CopyHook),reinterpret_cast<UP>(&CloneHook),reinterpret_cast<UP>(&CleanupHook),reinterpret_cast<UP>(&EligibilityHook),reinterpret_cast<UP>(&EligibilityHook),reinterpret_cast<UP>(&EligibilityHook),reinterpret_cast<UP>(&EligibilityHook),reinterpret_cast<UP>(&GenerateHook),reinterpret_cast<UP>(&GenerateHook),reinterpret_cast<UP>(&QuotaHook),reinterpret_cast<UP>(&TitleHook)};std::array<Patch,HookCount> patches{};
 for(std::size_t i=0;i<HookCount;++i){const UP relay=reinterpret_cast<UP>(memory+i*32);AbsoluteRelay(memory+i*32,handlers[i],i==0);
  auto& p=patches[i];p.address=image+terrain_abi::Calls[i];p.before=terrain_abi::Before[i];p.after[0]=0xe8;
  const auto delta=static_cast<std::int64_t>(relay)-static_cast<std::int64_t>(p.address+5);
  if(delta<INT32_MIN||delta>INT32_MAX){Log("INSTALL_REJECT|relay_range");VirtualFree(memory,0,MEM_RELEASE);return 0;}
  const auto rel=static_cast<std::int32_t>(delta);memcpy(p.after.data()+1,&rel,4);
 }
 originalOpen=reinterpret_cast<OpenFn>(image+terrain_abi::Destinations[0]);originalCommit=reinterpret_cast<CommitFn>(image+terrain_abi::Destinations[1]);originalChange=reinterpret_cast<ChangeFn>(image+terrain_abi::Destinations[2]);originalRequest=reinterpret_cast<RequestFn>(image+terrain_abi::Destinations[3]);originalCopy=reinterpret_cast<CopyFn>(image+terrain_abi::Destinations[4]);originalCleanup=reinterpret_cast<CleanupFn>(image+terrain_abi::Destinations[6]);
 originalEligibility=reinterpret_cast<EligibilityFn>(image+0x8b8ae0);
 originalDisplayGrade=reinterpret_cast<DisplayGradeFn>(image+0x8bb780);
 originalBaseGrade=reinterpret_cast<BaseGradeFn>(image+0x6a4c00);
 originalGenerate=reinterpret_cast<GenerateFn>(image+0x8bcb80);
 originalAnvil=reinterpret_cast<AnvilFn>(image+AnvilInvoke);
 originalReinforceable=&NativeReinforceable;
 originalQuota=reinterpret_cast<QuotaFn>(image+terrain_abi::Destinations[13]);originalTitle=reinterpret_cast<TitleFn>(image+terrain_abi::Destinations[14]);
 nativeReplace=reinterpret_cast<ReplaceFn>(image+0x1f3500);nativeWrap=reinterpret_cast<WrapFn>(image+0x6a0d50);nativeText=reinterpret_cast<TextFn>(image+0x7b1a00);
 DWORD protection{};if(!VirtualProtect(memory,0x10000,PAGE_EXECUTE_READ,&protection)){VirtualFree(memory,0,MEM_RELEASE);return 0;}FlushInstructionCache(GetCurrentProcess(),memory,HookCount*32);
 bool installed=false,restored=true;
 for(unsigned attempt=0;attempt<20&&!installed;++attempt){Threads threads;
  if(threads.Collect()&&threads.Freeze(patches)){installed=CommitPatches(patches,restored);if(installed)active.store(restored,std::memory_order_release);}
  threads.Close();if(!installed&&attempt<19)Sleep(100);
 }
 if(!installed){VirtualFree(memory,0,MEM_RELEASE);Log("INSTALL_REJECT|thread_or_patch_transaction|no_retry_after_startup");return 0;}
 const bool passiveAbi=Read<UP>(image+WepCtrlVtable+0x30)==image+0x512660&&Read<UP>(image+WepCtrlVtable+0x38)==image+0x512e90&&Read<UP>(image+WepCtrlVtable+0x58)==image+0x512920;
 Log("ACTIVE|TerrainFavor-v17|fate_weapon=1|reroll_switch=1|reroll_one=1|class_lean=1|volcano_upgrade_existing=1|max_affixes=3|all_gold_rerolls=1|curse_ids=%zu|weapon_passive_refresh=1|passive_ctrl_native_vtable=%u|deep_slots=1|weapons=%zu|kept_affixes=%zu|guarded_calls=%zu|affix_tier_ladder=%zu|anvil_tier_bump=%u|anvil_vtable_slot=1|mmv_807ca3_untouched=1|gold_red_targets=1|native_positive_triggers=1|clone_lifecycle_bound=1|script_tag=%u|gold_effects=%zu|quota_hook_unchanged=1|current_core_panel_unchanged=1|protections_restored=%u|GAMEPLAY_PENDING",affix_curses::Ids.size(),static_cast<U32>(passiveAbi),terrain_catalog::Weapons.size(),terrain_catalog::Kept.size(),HookCount,affix_tiers::Next.size(),static_cast<U32>(anvilInstalled),terrain_catalog::SourceTag,terrain_catalog::Golds.size(),static_cast<U32>(restored));return 0;
}
#ifdef TERRAIN_SELFTEST
int Fixtures() {
 unsigned long long checks=0;
 auto need=[&](bool ok,const char* why){++checks;if(!ok){printf("TERRAIN_SELFTEST_FAIL|%s|check=%llu\n",why,checks);return false;}return true;};
 if(!need(!IsSourceTag(1,2,terrain_catalog::SourceTag,0),"unmodified_forge_ability_excluded"))return 1;
 if(!need(IsSourceTag(2,2,terrain_catalog::SourceTag,0),"native_map_annotation"))return 2;
 if(!need(!IsSourceTag(2,2,0,0)&&!IsSourceTag(3,2,terrain_catalog::SourceTag,0),"wrong_marker_shape"))return 3;
 Token token{1,2,3,4,7};if(!need(SameToken(token,token),"exact_owner_cookie"))return 4;
 for(unsigned i=0;i<4;++i){auto other=token;switch(i){case 0:other.view=9;break;case 1:other.cookie=9;break;case 2:other.player=9;break;default:other.data=9;break;}
  if(!need(!SameToken(token,other),"canceled_reused_remote_owner_rejected"))return 5;
 }
 Selection outer{},inner{};selected=&outer;{Scope one(&inner);if(!need(selected==&inner,"nested_scope"))return 6;}if(!need(selected==&outer,"scope_restored"))return 7;selected=nullptr;
 std::array<U8,0x60> container{};std::array<U8,40> lower{};std::array<U8,20> upper{};
 const U32 count=3,first=2,h0=0x30000101u,h1=0x30000102u,h2=0x30000103u;
 const UP lowPointer=reinterpret_cast<UP>(lower.data()),highPointer=reinterpret_cast<UP>(upper.data());
 memcpy(container.data()+8,&count,4);memcpy(container.data()+0x1c,&first,4);
 memcpy(container.data()+0x40,&lowPointer,8);memcpy(container.data()+0x30,&highPointer,8);
 memcpy(lower.data(),&h0,4);memcpy(lower.data()+20,&h1,4);memcpy(upper.data(),&h2,4);
 U32 handle{};const UP cptr=reinterpret_cast<UP>(container.data());
 if(!need(HandleFromContainer(cptr,0,handle)&&handle==h0,"native_first_segment_handle"))return 16;
 if(!need(HandleFromContainer(cptr,1,handle)&&handle==h1,"native_second_slot_handle"))return 17;
 if(!need(HandleFromContainer(cptr,2,handle)&&handle==h2,"native_overflow_segment_handle"))return 18;
 if(!need(!HandleFromContainer(cptr,3,handle),"slot_range_rejected"))return 19;
 Bindings leases{};Bound lease{0x1111u,token,2u,1010000u,0x30000101u};
 leases.Replace(lease.captured,&lease);
 if(!need(!leases.Take(0x2222u).captured,"other_callback_cannot_consume_lease"))return 23;
 const Bound taken=leases.Take(lease.captured);
 if(!need(taken.captured==lease.captured&&taken.origin.serial==token.serial,"async_completion_retains_exact_request"))return 24;
 if(!need(!leases.Take(lease.captured).captured,"callback_lease_consumed_once"))return 25;
 leases.Replace(lease.captured,&lease);leases.Replace(lease.captured,nullptr);
 if(!need(!leases.Take(lease.captured).captured,"unannotated_callback_reuse_invalidates_canceled_source"))return 26;
 if(!need(BoundOwner(taken,token.player,token.data,2,1010000u,0x30000101u),"async_owner_handle_match_no_live_menu_needed"))return 27;
 if(!need(!BoundOwner(taken,token.player,token.data,2,1010000u,0x30000102u),"replacement_inventory_instance_rejected"))return 28;
 if(!need(!BoundOwner(taken,99,token.data,2,1010000u,0x30000101u),"remote_or_changed_player_rejected"))return 29;
 Creation outerCreation{},innerCreation{};creating=&outerCreation;
 {CreationScope innerScope(&innerCreation);if(!need(creating==&innerCreation,"nested_unauthorized_creation_isolated"))return 30;}
 if(!need(creating==&outerCreation,"creation_scope_restored"))return 31;creating=nullptr;
 Raw before{};for(std::size_t i=0;i<before.size();++i)before[i]=static_cast<U8>((i*19u+7u)&255u);
 for(const auto& weapon:terrain_catalog::Weapons){
  if(!need(Weapon(weapon.id)==&weapon,"canonical_weapon_lookup"))return 8;
  for(U64 seed=0;seed<8;++seed){std::array<U32,3> out{};if(!need(Choose(weapon,seed+weapon.id,out),"three_nonduplicate_gold_traits"))return 9;
   if(!need(out[0]!=out[1]&&out[1]!=out[2]&&out[0]!=out[2],"distinct_ids"))return 10;
   std::array<const terrain_catalog::Gold*,3> picked{};
   for(std::size_t n=0;n<3;++n){for(const auto& g:terrain_catalog::Golds)if(static_cast<U32>(g.effect.id)==out[n])picked[n]=&g;
    if(!need(picked[n]&&(picked[n]->weaponMask&weapon.weaponMask)!=0&&!Conflicts(picked[n]->effect,weapon.intrinsic),"intrinsic_semantics_not_duplicated"))return 11;
   }
   for(std::size_t n=0;n<3;++n)for(std::size_t k=0;k<n;++k)if(!need(!Conflicts(picked[n]->effect,picked[k]->effect),"semantic_exclusivity"))return 12;
   const Raw after=Alter(before,out);for(std::size_t k=0;k<before.size();++k)if(!(k>=8&&k<20)&&!(k>=DeepSlots&&k<DeepSlots+12)&&k!=0x1e)if(!need(after[k]==before[k],"unrelated_payload_bytes_preserved"))return 13;
   for(std::size_t k=DeepSlots;k<DeepSlots+12;++k)if(!need(after[k]==0xffu,"deep_pair_and_curse_removed"))return 13;
   if(!need((after[0x1e]&3u)==0&&(after[0x1e]&0xfcu)==(before[0x1e]&0xfcu),"only_curse_bits_cleared"))return 14;
  }
 }
 std::array<U8,0x100> instance{};memcpy(instance.data()+0x18,before.data(),before.size());
 std::array<U32,3> actualTraits={8100102u,8100202u,8100302u};const Raw altered=Alter(before,actualTraits);
 if(!need(WriteSelected(reinterpret_cast<UP>(instance.data()),before,altered),"actual_transaction_write"))return 20;
 if(!need(memcmp(instance.data()+0x18,altered.data(),altered.size())==0,"actual_transaction_readback"))return 21;
 if(!need(!WriteSelected(reinterpret_cast<UP>(instance.data()),before,altered),"stale_instance_preimage_rejected"))return 22;
 if(!need(!Weapon(0x40000001u),"non_weapon_not_mutated"))return 15;
 // Affix tier ladders: blue P2 +1 = purple P3, +2 = gold; curses/triggers never move.
 if(!need(TierUp(8100101u,1)==8100102u&&TierUp(8100101u,2)==GoldTier(8100101u)&&TierUp(8100101u,3)==GoldTier(8100101u),"ladder_climb_and_cap"))return 32;
 if(!need(GoldTier(8100102u)!=8100102u&&GoldTier(GoldTier(8100102u))==GoldTier(8100102u),"gold_tier_is_top"))return 33;
 if(!need(TierUp(620000001u,2)==620000001u&&TierUp(8880000u,1)==8880000u,"non_ladder_untouched"))return 34;
 if(!need(ReinforceSteps(41750100u,41750101u)==1&&ReinforceSteps(41750100u,41750102u)==2&&!ReinforceSteps(41750100u,41750200u)&&!ReinforceSteps(41750101u,41750101u)&&!ReinforceSteps(0x40000001u,0x40000002u),"reinforce_steps"))return 35;
 {Raw cursed=before;cursed[0x1e]=static_cast<U8>(cursed[0x1e]|3u);const U32 ids[3]={8100101u,8760000u,8320410u};memcpy(cursed.data()+8,ids,12);
  const U32 deepIds[3]={8100101u,8760000u,0xffffffffu};memcpy(cursed.data()+DeepSlots,deepIds,12);
  std::array<U32,3> out{},deep{};if(!need(BumpTraits(cursed.data(),1,out,deep)&&out[0]==8100102u&&out[1]==8760000u&&out[2]==8320420u,"bump_traits"))return 36;
  if(!need(deep[0]==8100102u&&deep[1]==8760000u&&deep[2]==0xffffffffu,"bump_deep_traits_curse_kept"))return 36;
  const Raw bumped=Retrait(cursed,out,deep);for(std::size_t k=0;k<bumped.size();++k)if(!(k>=8&&k<20)&&!(k>=DeepSlots&&k<DeepSlots+12))if(!need(bumped[k]==cursed[k],"bump_keeps_curse_and_payload"))return 37;
 }
 for(std::size_t i=1;i<affix_tiers::Next.size();++i)if(!need(affix_tiers::Next[i-1].from<affix_tiers::Next[i].from,"next_sorted"))return 38;
 for(std::size_t i=1;i<affix_tiers::Gold.size();++i)if(!need(affix_tiers::Gold[i-1].from<affix_tiers::Gold[i].from,"gold_sorted"))return 39;
 // volcano: non-curse affixes stay and turn gold (deep positives move into free normal slots), at most three,
 // free slots roll, curses and Deep of Night slots are cleared; three top-tier affixes reroll everything.
 {
  const auto* melee=Weapon(1000000u);const auto* glove=Weapon(21520000u);
  if(!need(melee&&glove,"upgrade_fixture_weapons"))return 40;
  for(std::size_t i=1;i<affix_curses::Ids.size();++i)if(!need(affix_curses::Ids[i-1]<affix_curses::Ids[i],"curses_sorted"))return 41;
  if(!need(IsCurse(8760050u)&&IsCurse(8831250u)&&IsCurse(8770050u)&&!IsCurse(8520001u)&&!IsCurse(8391068u)&&!IsCurse(8100101u)&&!IsCurse(8880000u),"curse_set"))return 42;
  for(const auto& g:terrain_catalog::Golds)if(!need(!IsCurse(static_cast<U32>(g.effect.id))&&!IsCurse(GoldTier(static_cast<U32>(g.effect.id))),"gold_pool_has_no_curse"))return 43;
  if(!need(TopTier(8391000u)&&TopTier(8880000u)&&TopTier(12550010u)&&!TopTier(8100102u)&&!TopTier(8760050u)&&!TopTier(0xffffffffu),"top_tier"))return 43;
  constexpr U32 E=0xffffffffu;
  auto raw=[&](std::array<U32,3> normal,std::array<U32,3> deep){Raw r=before;r[0x1e]=static_cast<U8>(r[0x1e]|3u);memcpy(r.data()+NormalSlots,normal.data(),12);memcpy(r.data()+DeepSlots,deep.data(),12);return r;};
  // A rolled slot is a gold pool row that clashes with nothing else left on the weapon.
  auto clean=[&](const Upgrade& u,std::size_t i){
   const terrain_catalog::Gold* g=nullptr;for(const auto& c:terrain_catalog::Golds)if(GoldTier(static_cast<U32>(c.effect.id))==u.effects[i])g=&c;
   if(!g)return false;
   for(std::size_t k=0;k<3;++k){if(k==i||EmptySlot(u.effects[k]))continue;Effect s{};if(Conflicts(g->effect,*Semantics(u.effects[k],s)))return false;}
   return true;};
  for(U64 seed=0;seed<64;++seed){
   std::array<U32,3> plain{};if(!need(Choose(*melee,seed,plain),"plain_roll"))return 51;for(auto& id:plain)id=GoldTier(id);
   // Blue affix + trigger + free slot; red deep pair (curse + deep positive): the deep positive takes the free slot.
   const Raw mixed=raw({8100101u,E,8880000u},{8760050u,8850000u,E});const Upgrade a=PlanUpgrade(*melee,seed,mixed.data());
   if(!need(a.effects==std::array<U32,3>{8391000u,8391157u,GoldTier(8880000u)}&&a.upgraded==5u&&a.moved==2u&&!a.rolled&&a.curses==1u&&!a.reroll,"upgrade_and_deep_moved"))return 44;
   const Raw after=VolcanoResult(mixed,a.effects,NoDeep);
   for(std::size_t k=0;k<after.size();++k)if(!(k>=8&&k<20)&&!(k>=DeepSlots&&k<DeepSlots+12)&&k!=0x1e)if(!need(after[k]==mixed[k],"upgrade_payload_preserved"))return 46;
   for(std::size_t k=DeepSlots;k<DeepSlots+12;++k)if(!need(after[k]==0xffu,"deep_slots_cleared"))return 46;
   if(!need((after[0x1e]&3u)==0&&(after[0x1e]&0xfcu)==(mixed[0x1e]&0xfcu),"upgrade_red_marker_cleared"))return 46;
   // Three affixes below gold: all climb, nothing rolls, every seed gives the same weapon.
   const Raw full=raw({8100102u,8200101u,8520001u},NoDeep);const Upgrade b=PlanUpgrade(*melee,seed,full.data());
   if(!need(b.effects==std::array<U32,3>{8391000u,8391012u,8391068u}&&b.upgraded==7u&&!b.rolled&&!b.curses&&!b.reroll,"three_existing_upgraded_no_roll"))return 47;
   // Three already at the top tier (a weapon reforged before, triggers count): reroll all three exactly as previously.
   for(const Raw& top:{raw({8391000u,8391012u,8391068u},NoDeep),raw({8391000u,8880000u,8391012u},{8760050u,8850000u,E})}){
    const Upgrade c=PlanUpgrade(*melee,seed,top.data());
    if(!need(c.reroll&&c.effects==plain&&c.rolled==7u&&!c.upgraded&&!c.moved,"all_gold_rerolls_as_before"))return 48;
   }
   // Two gold + one blue is not "all gold": the blue one climbs, the two stay.
   const Raw nearly=raw({8391000u,8100201u,8391068u},NoDeep);const Upgrade n=PlanUpgrade(*melee,seed,nearly.data());
   if(!need(!n.reroll&&n.effects==std::array<U32,3>{8391000u,8391002u,8391068u},"not_all_gold_upgrades"))return 48;
   // Two tiers of one affix: the first climbs, the duplicate's slot rolls.
   const Raw dup=raw({8100101u,8100102u,E},NoDeep);const Upgrade d=PlanUpgrade(*melee,seed,dup.data());
   if(!need(d.effects[0]==8391000u&&d.upgraded==1u&&d.rolled==6u&&d.effects[1]!=8391000u&&clean(d,1)&&clean(d,2),"duplicate_family_rerolled"))return 49;
   // A curse in a normal slot is removed and refilled; the positive beside it climbs.
   const Raw cursedNormal=raw({8770050u,8100201u,E},NoDeep);const Upgrade e=PlanUpgrade(*melee,seed,cursedNormal.data());
   if(!need(e.effects[1]==8391002u&&e.upgraded==2u&&e.rolled==5u&&e.curses==1u&&clean(e,0)&&clean(e,2),"normal_curse_replaced"))return 50;
   // More than three positives: normal ones first, then deep ones in order; the rest are dropped.
   const Raw many=raw({8100101u,8200101u,E},{8760050u,8850000u,8850100u});const Upgrade m=PlanUpgrade(*melee,seed,many.data());
   if(!need(m.effects==std::array<U32,3>{8391000u,8391012u,8391157u}&&m.upgraded==3u&&m.moved==4u&&!m.rolled,"at_most_three"))return 54;
   // A deep positive that clashes with a kept one is dropped; the next deep positive takes the slot, the last one rolls.
   const Raw clash=raw({8100101u,E,E},{E,8100102u,8850000u});const Upgrade k=PlanUpgrade(*melee,seed,clash.data());
   if(!need(k.effects[0]==8391000u&&k.effects[1]==8391157u&&k.moved==2u&&k.rolled==4u&&clean(k,2),"deep_clash_dropped"))return 55;
   // Nothing positive (empty or all curses): exactly the original roll for the same seed.
   for(const Raw& none:{raw(NoDeep,NoDeep),raw({8760050u,8770050u,8762050u},{8760050u,8831250u,E})}){
    const Upgrade f=PlanUpgrade(*melee,seed,none.data());
    if(!need(f.effects==plain&&f.rolled==7u&&!f.upgraded&&!f.moved,"no_affix_rolls_as_before"))return 52;
   }
   // Skin glove identity stays in its slot, both when upgrading and when an all-gold glove rerolls.
   const Raw skin=raw({E,12550010u,E},NoDeep);const Upgrade g=PlanUpgrade(*glove,seed,skin.data());
   if(!need(g.effects[1]==12550010u&&!g.upgraded&&g.rolled==5u&&clean(g,0)&&clean(g,2),"identity_affix_kept"))return 53;
   std::array<U32,3> around{};if(!need(Choose(*glove,seed,around,Kept3{nullptr,KeptAffix(12550010u),nullptr}),"glove_roll"))return 53;for(auto& id:around)id=GoldTier(id);
   const Raw goldSkin=raw({8391000u,12550010u,8391012u},NoDeep);const Upgrade h=PlanUpgrade(*glove,seed,goldSkin.data());
   if(!need(h.reroll&&h.effects==around&&h.effects[1]==12550010u&&h.rolled==5u,"gold_glove_rerolls_around_identity"))return 53;
  }
 }
 printf("TERRAIN_SELFTEST_PASS|checks=%llu|weapons=%zu|positive_highest_or_trigger=%zu|origin_token_owner_reentrancy_payload_and_semantic_tests|NOT_GAMEPLAY\n",checks,terrain_catalog::Weapons.size(),terrain_catalog::Golds.size());return 0;
}
#endif
}
#ifdef TERRAIN_SELFTEST
#include "TerrainCloneRegression.inc"
#include "TerrainReforgeRegression.inc"
#include "FateRegression.inc"
int main(){const int core=terrain::Fixtures();if(core)return core;const int clones=terrain::CloneRegressionFixtures();if(clones)return clones;const int forge=terrain::ReforgeRegressionFixtures();return forge?forge:terrain::FateRegressionFixtures();}
#else
#include "FateExports.inc"
BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID){if(reason==DLL_PROCESS_ATTACH){terrain::selfModule=module;DisableThreadLibraryCalls(module);HANDLE t=CreateThread(nullptr,0,terrain::Install,nullptr,0,nullptr);if(t)CloseHandle(t);}return TRUE;}
#endif
