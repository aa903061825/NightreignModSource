#pragma once
// Exact current-game ABI: private TAE Type1025 mode 2 selects one actor's
// native ordinary-trance state machine. Original mode 0/1 remain unchanged.
// NightCurse tree: every cast also picks a variant from the caster's talent markers (common event 12600000
// keeps them on the local player): 玻璃恍惚 form = the private glass rows for an ordinary cast (tap or hold without a
// full gauge, no private TAE route needed) and enhanced glass rows for an enhanced cast; 猩红恍惚 form = crimson buff
// rows (ordinary / enhanced); 恍惚延绵 ranks lengthen the native durations by 2 s / 3 s per rank. The shared row
// is still never written: Get hands the hooked callers a per-thread copy.
namespace private_trance {
constexpr int Root=9489600,Buff=9489601,Successive=9489602;
constexpr int GlassForm=1260005,CrimsonForm=1260006,Extend1=1260007,Extend2=1260008;
constexpr int Rush=1260150;   // 速战: trance durations x0.65 (after 恍惚延绵)
constexpr float RushScale=0.65f;
constexpr int CrimsonBuff=1260040,CrimsonBuffEnhanced=1260041,CrimsonSuccessive=1260042;
constexpr int GlassBuffEnhanced=1260047,GlassSuccessiveEnhanced=1260048;
// 强化玻璃恍惚 has 3 layers; c0000.hks counts them (1260230..1260232, each taken
// by a hit) and puts the 0.3 s signal 1260233 on the player when the last breaks. Tick then ends the enhanced trance the
// way a damage end does for the ordinary roots: its native timer (+0x14) goes to 0, the native tick clears the combo rows.
constexpr int GlassBreak=1260233;
// ordinary 猩红 / 玻璃 casts also get their own trance root (0x1F0; 709000 / 9489600 copies whose aura is the
// recoloured FXR) and the glass form its own successive row; same categories / priorities as the donors.
constexpr int CrimsonRoot=1260100,GlassFormRoot=1260110,GlassFormSuccessive=1260111;
enum Variant:U8 {NoVariant=0,PrivateGlass=1,Crimson=2,CrimsonEnhanced=3,GlassEnhanced=4,PlainExtended=5,GlassFormOrdinary=6};
int RootOf(U8 variant) noexcept {   // the private root a variant puts at 0x1F0 (0 = native 709000)
 return variant==PrivateGlass?Root:variant==GlassFormOrdinary?GlassFormRoot:variant==Crimson?CrimsonRoot:0;
}
struct ParamView {UP row{};};
using Getter=ParamView*(__fastcall*)(ParamView*);
using Starter=void(__fastcall*)(void*,const U8*);
using Ticker=void(__fastcall*)(void*,float);
using Has=bool(__fastcall*)(void*,int);
using Clear=void(__fastcall*)(void*);using Apply=void(__fastcall*)(void*,int,bool);using Active=bool(__fastcall*)(void*);
Getter originalGet{};Starter originalStart{};Ticker originalTick{};Has originalHas{};Clear originalClear{};Apply originalApply{};
Active originalActive{};
struct Owner {UP module{},actor{};U8 variant{},extend{},enhanced{},rush{};};
std::array<Owner,64> owners{};SRWLOCK ownerLock=SRWLOCK_INIT;
thread_local std::array<U8,0x234> privateRow{};
UP Actor(UP module) noexcept {return Read<UP>(module+8);}
Owner Lookup(UP module) noexcept {
 const UP actor=Actor(module);if(!actor)return {};
 AcquireSRWLockShared(&ownerLock);Owner found{};
 for(const auto& owner:owners)if(owner.module==module&&owner.actor==actor){found=owner;break;}
 ReleaseSRWLockShared(&ownerLock);return found;
}
bool Selected(UP module) noexcept {return RootOf(Lookup(module).variant)!=0;}   // every private-root variant
void Forget(UP module) noexcept {
 AcquireSRWLockExclusive(&ownerLock);for(auto& owner:owners)if(owner.module==module)owner={};ReleaseSRWLockExclusive(&ownerLock);
}
bool Select(UP module,U8 variant=PrivateGlass,U8 extend=0,U8 enhanced=0,U8 rush=0) noexcept {
 const UP actor=Actor(module);if(!actor||!variant)return false;Forget(module);
 AcquireSRWLockExclusive(&ownerLock);bool result=false;
 for(auto& owner:owners)if(!owner.module){owner={module,actor,variant,extend,enhanced,rush};result=true;break;}
 ReleaseSRWLockExclusive(&ownerLock);return result;
}
bool ExpectedRow(UP row) noexcept {
 return row&&Read<int>(row+0x1F0)==709000&&Read<int>(row+0x214)==709010
  &&Read<int>(row+0x21C)==709050&&Read<int>(row+0x224)==709051;
}
void Put(std::size_t offset,int id) noexcept {memcpy(privateRow.data()+offset,&id,4);}
ParamView* __fastcall Get(ParamView* out,UP module) {
 auto result=originalGet(out);
 if(!result||!ExpectedRow(result->row))return result;
 const Owner owner=Lookup(module);if(!owner.variant)return result;
 const UP row=result->row;
 memcpy(privateRow.data(),reinterpret_cast<const void*>(row),privateRow.size());
 // Original clear effects retain their native categories/priorities and clear
 // the copies too (every substitute keeps its original's category/priority).
 // Thresholds, the enhanced root and the third buff stay.
 if(owner.variant==PrivateGlass){Put(0x1F0,Root);Put(0x21C,Buff);Put(0x224,Successive);}
 else if(owner.variant==GlassFormOrdinary){Put(0x1F0,GlassFormRoot);Put(0x21C,Buff);Put(0x224,GlassFormSuccessive);}
 else if(owner.variant==Crimson){Put(0x1F0,CrimsonRoot);Put(0x21C,CrimsonBuff);Put(0x224,CrimsonSuccessive);}
 else if(owner.variant==CrimsonEnhanced){Put(0x21C,CrimsonBuffEnhanced);Put(0x224,CrimsonSuccessive);}
 else if(owner.variant==GlassEnhanced){Put(0x21C,GlassBuffEnhanced);Put(0x224,GlassSuccessiveEnhanced);}
 // 恍惚延绵: tranceDuration 0x1E4 / tranceEnhanceDuration 0x1E8, only on the expected 8 s / 15 s preimage; 速战 x0.65 after it
 if((owner.extend||owner.rush)&&Read<float>(row+0x1E4)==8.0f&&Read<float>(row+0x1E8)==15.0f){
  const float k=owner.rush?RushScale:1.0f;
  const float ordinary=(8.0f+2.0f*owner.extend)*k,enhanced=(15.0f+3.0f*owner.extend)*k;
  memcpy(privateRow.data()+0x1E4,&ordinary,4);memcpy(privateRow.data()+0x1E8,&enhanced,4);
 }
 result->row=reinterpret_cast<UP>(privateRow.data());return result;
}
ParamView* __fastcall GetForActor(ParamView* out,UP actor) {
 const UP module=Read<UP>(Read<UP>(actor+0x1B8)+0x1B8);
 return Get(out,module);
}
bool Marked(UP actor,int id) noexcept {return actor&&originalHas(reinterpret_cast<void*>(actor),id);}
U8 Pick(UP actor,U8 mode) noexcept {   // mode 0 ordinary, 1 enhanced (native Type1025 values)
 if(Marked(actor,CrimsonForm))return mode==1?CrimsonEnhanced:Crimson;
 if(Marked(actor,GlassForm))return mode==1?GlassEnhanced:GlassFormOrdinary;
 return NoVariant;
}
void __fastcall Start(void* ptr,const U8* mode) {
 const UP module=reinterpret_cast<UP>(ptr);const U8 value=Read<U8>(reinterpret_cast<UP>(mode),255);
 if(Selected(module)){
  originalClear(ptr);originalApply(reinterpret_cast<void*>(Actor(module)),709001,false);
  *reinterpret_cast<float*>(module+0x10)=-1;Forget(module);
 }
 Forget(module);
 const UP actor=Actor(module);
 U8 variant=value==2?U8{PrivateGlass}:value<=1?Pick(actor,value):U8{NoVariant};
 const U8 extend=value<=2?(Marked(actor,Extend2)?U8{2}:Marked(actor,Extend1)?U8{1}:U8{0}):U8{0};
 const U8 rush=value<=2&&Marked(actor,Rush)?U8{1}:U8{0};
 if(!variant&&(extend||rush))variant=PlainExtended;
 if(!variant){originalStart(ptr,mode);return;}
 ParamView view{};auto current=originalGet(&view);
 if(!current||!ExpectedRow(current->row)||!Select(module,variant,extend,value==1?U8{1}:U8{0},rush)){
  Log("PRIVATE_TRANCE_REJECT|owner_or_param_preimage|variant=%u|mode=%u",unsigned(variant),unsigned(value));
  if(value!=2)originalStart(ptr,mode);   // mode 2 has no native effect without the private rows
  return;
 }
 const U8 native=variant==PrivateGlass?U8{0}:value;   // private glass runs the native ordinary machine
 originalStart(ptr,&native);
 Log("PRIVATE_TRANCE_START|actor=%p|module=%p|variant=%u|extend=%u|rush=%u|mode=%u",reinterpret_cast<void*>(actor),ptr,
  unsigned(variant),unsigned(extend),unsigned(rush),unsigned(value));
}
void __fastcall Tick(void* ptr,float delta) {
 const UP module=reinterpret_cast<UP>(ptr);const Owner owner=Lookup(module);const int root=RootOf(owner.variant);
 if(root&&!originalHas(reinterpret_cast<void*>(Actor(module)),root)){
  // Damage/end/manual cancellation must finish the native timer and clear its
  // combo buffs before this per-cast selection can be forgotten.
  // 联机: a root gone early (玻璃 ends on a hit by deleteCriteriaDamage, which
  // only this machine sees) never got the native end row 0x1F4 (709001: synced, the root's category / priority), so the
  // teammates' copies kept the root. Put it on as a timed-out trance does; the native tick then skips it (root gone).
  if(Read<float>(module+0x10)>=0){
   originalApply(reinterpret_cast<void*>(Actor(module)),709001,false);
   *reinterpret_cast<float*>(module+0x10)=0.0f;
   Log("PRIVATE_TRANCE_EARLY_END|actor=%p|variant=%u|root=%d",reinterpret_cast<void*>(Actor(module)),unsigned(owner.variant),root);
  }
 }
 if(owner.variant==GlassEnhanced&&Read<float>(module+0x14)>0&&originalHas(reinterpret_cast<void*>(Actor(module)),GlassBreak)){
  *reinterpret_cast<float*>(module+0x14)=0.0f;Log("PRIVATE_TRANCE_GLASS_BREAK|actor=%p",reinterpret_cast<void*>(Actor(module)));}
 originalTick(ptr,delta);
 if(owner.variant&&Read<float>(module+(owner.enhanced?0x14:0x10))<0){
  Forget(module);Log("PRIVATE_TRANCE_END|native_combo_cleanup_completed|actor=%p|variant=%u",reinterpret_cast<void*>(Actor(module)),unsigned(owner.variant));}
}
// 强化猩红／强化玻璃恍惚: the damage code's enhanced-trance predicate 0x3D3C80
// tail-jumps to 0x498C50 (the actor has the effect named by PlayerCommonParam 0x214). True there = the hit deals no HP
// damage, no status and no poise damage, and HKS rolls (auto-dodge). Previously these two variants answered false on that
// path only, so their hits landed normally; see DamageEnhancedActive. 709010 stays on the actor and the other reader
// (0x7CE0AD) is unchanged.
//觉醒穿刺 (= enter the enhanced trance without the skill action): c0000.hks puts the 2103
// route 1260190 on the local Undertaker at 绝招 start; a 绝招 hit gives it the 1 s signal 1260191. Here (game update, local
// player) the signal starts the enhanced trance through the native entry the skill's TAE Type1025 calls (Start above, mode 1),
// so the form rows, 恍惚延绵 and 速战 apply as for a held skill; no action plays and no gauge is spent. One start per signal:
// re-armed once the row is gone.
// 30 s from the last start it made; a signal inside that does nothing.
constexpr int AwakenHit=1260191;
constexpr int BreathRelic=7037400,BreathTrigger=7037401;
constexpr unsigned long long AwakenCooldownMs=30000;
inline bool awakenLatched{};
inline unsigned long long awakenAt{};
void AwakenTick(UP player) noexcept {
 if(!player||!originalStart||!originalHas)return;
 if(!originalHas(reinterpret_cast<void*>(player),AwakenHit)){awakenLatched=false;return;}
 if(awakenLatched)return;
 awakenLatched=true;
 const unsigned long long now=GetTickCount64();
 if(awakenAt&&now-awakenAt<AwakenCooldownMs){Log("UT_AWAKEN_COOLDOWN|actor=%p|left_ms=%llu",reinterpret_cast<void*>(player),AwakenCooldownMs-(now-awakenAt));return;}
 const UP holder=Read<UP>(player+0x1B8);const UP module=holder?Read<UP>(holder+0x1B8):0;
 if(!module||Actor(module)!=player){Log("UT_AWAKEN_REJECT|actor=%p|module=%p",reinterpret_cast<void*>(player),reinterpret_cast<void*>(module));return;}
 const U8 mode=1;Start(reinterpret_cast<void*>(module),&mode);awakenAt=now;
 //不竭之息: the native stamina relic 7037400 (stateInfo 2003) stacks only through the held
 // skill action a909:599010, whose TAE Type67 adds 7037401 (invocation condition 2003, 0.1 s, replace → 7037501 layers).
 // 神启 plays no action, so add the same row here when the node's 7037400 is on.
 const bool breath=originalApply&&originalHas(reinterpret_cast<void*>(player),BreathRelic);
 if(breath)originalApply(reinterpret_cast<void*>(player),BreathTrigger,false);
 Log("UT_AWAKEN_START|actor=%p|module=%p|breath=%u",reinterpret_cast<void*>(player),reinterpret_cast<void*>(module),unsigned(breath));
}
// 圣土／血池: c0000.hks puts the 2103 route 1260234 (圣土) / 1260236 (血池) on the
// local Undertaker at 绝招 start; a 绝招 hit gives it the 1 s signal 1260235 / 1260237 (plain rows, as 觉醒穿刺's
// 1260191). Using the payloads themselves as stateInfo-275 emitters produced no visual effect, while 觉醒穿刺's
// identical route fired (UT_AWAKEN_START) and 震地's emitters, applied from Core through the native apply, did
// (UT_QUAKE_THROW). Here (game update, local player) a signal applies its emitter 1260257 / 1260258 the same way, once per
// signal and not while the emitter (4 s, so one ground per 绝招) is on. The log tells the route and the emission apart.
// the emitter fires from where the Undertaker stands, so
// firing on the first hit (mostly the leap) put the ground at the first enemy. Now a signal's rising edge only arms the pair;
// the emitter goes on while a909's thorn marker 1260261 is on (window marker: the spear slams and its thorns open, 1.933 s
// on the ground cast, 1.467 s in the air, 0.1 s in the follow-up = the 绝招's last hit), once per arm. A hit inside that
// window fires at once. An arm is dropped when neither the signal nor the spear window 1260260 is on (a 绝招 cut short before
// its slam leaves nothing for the next one).
struct GroundPair {int signal;int fire;};
inline constexpr std::array<GroundPair,2> Ground{{{1260235,1260257},{1260237,1260258}}};
inline constexpr int SpearWindow=1260260,ThornWindow=1260261;
inline std::array<bool,2> groundSignal{},groundArmed{};
void GroundTick(UP player) noexcept {
 if(!player||!originalHas||!originalApply)return;
 void* actor=reinterpret_cast<void*>(player);
 const bool thorns=originalHas(actor,ThornWindow);
 const bool spear=thorns||originalHas(actor,SpearWindow);
 for(std::size_t i=0;i<Ground.size();++i){
  const GroundPair& g=Ground[i];
  const bool signal=originalHas(actor,g.signal);
  if(signal&&!groundSignal[i]&&!groundArmed[i]){groundArmed[i]=true;Log("UT_GROUND_ARM|signal=%d|thorns=%d",g.signal,thorns?1:0);}
  groundSignal[i]=signal;
  if(!groundArmed[i])continue;
  if(!signal&&!spear){groundArmed[i]=false;Log("UT_GROUND_DISARM|signal=%d",g.signal);continue;}
  if(!thorns)continue;
  groundArmed[i]=false;
  if(originalHas(actor,g.fire)){Log("UT_GROUND_SKIP|signal=%d|fire_on",g.signal);continue;}
  originalApply(actor,g.fire,false);
  Log("UT_GROUND|signal=%d|fire=%d|on=%d",g.signal,g.fire,originalHas(actor,g.fire)?1:0);
 }
}
// 强化猩红恍惚 takes the native answer like
// the plain enhanced trance (no damage, HKS auto-dodge, 鲜血庇佑 blink); 强化玻璃恍惚 takes it only while one of its glass
// layers is on (c0000.hks NCUTGlassLayerTick holds 1260230 / 31 / 32; NCUTGlassBlock spends one per blocked hit, no roll).
// Once the last layer is gone the hits land again until 1260233 ends the trance (Tick above).
inline constexpr std::array<int,3> GlassLayers{1260230,1260231,1260232};
bool __fastcall DamageEnhancedActive(void* module) {
 const UP m=reinterpret_cast<UP>(module);
 if(Lookup(m).variant==GlassEnhanced){
  if(!originalHas)return false;
  void* actor=reinterpret_cast<void*>(Actor(m));bool layer=false;
  for(int id:GlassLayers)layer=layer||originalHas(actor,id);
  if(!layer)return false;
 }
 return originalActive(module);
}
// 技艺图标: the local HUD's character-skill slot update (CALL 0x9A45C7 -> gauge update 0x99A020; state 0x60 bytes,
// image category +0x58, icon id +0x5C) shows the picked 技艺: the Undertaker's
// Menu 41159 becomes Menu 41160 (猩红恍惚) / Menu 41161 (玻璃恍惚) while the local player wears (dedicated art,
// imported into 01_common_h/l by the package; borrowed the native bleed / frost icons 40132 / 40333)
// the form marker. The caller's state is copied, never written; every other icon passes through.
struct GaugeState {U8 preserved[0x58];U8 category;U8 padding[3];int iconId;};
static_assert(sizeof(GaugeState)==0x60&&offsetof(GaugeState,category)==0x58&&offsetof(GaugeState,iconId)==0x5C);
using Gauge=void(__fastcall*)(void*,float,const GaugeState*);
Gauge originalGauge{};
constexpr U8 MenuIcon=3;constexpr int UndertakerSkillIcon=41159,CrimsonIcon=41160,GlassIcon=41161;
int LocalFormIcon() noexcept {   // 0 = keep the native icon
 const UP player=LocalPlayer();if(!player)return 0;
 if(HasAbility(player,CrimsonForm))return CrimsonIcon;
 if(HasAbility(player,GlassForm))return GlassIcon;
 return 0;
}
using FormIconProbe=int(*)() noexcept;FormIconProbe formIconProbe=&LocalFormIcon;
std::atomic<int> shownSkillIcon{-1};
void __fastcall SkillGauge(void* gauge,float seconds,const GaugeState* state) {
 const GaugeState input=Read<GaugeState>(reinterpret_cast<UP>(state));
 const bool undertaker=input.category==MenuIcon&&input.iconId==UndertakerSkillIcon;
 const int icon=undertaker?formIconProbe():0;
 const int shown=icon?icon:input.iconId;
 if(undertaker&&shownSkillIcon.exchange(shown)!=shown)Log("PRIVATE_TRANCE_SKILL_ICON|input=%d|output=%d",input.iconId,shown);
 if(!icon){originalGauge(gauge,seconds,state);return;}
 GaugeState copy=input;copy.iconId=icon;originalGauge(gauge,seconds,&copy);
}
enum class OwnerRegister:U8 {Rbx,Rsi,Rdi,ActorRdi};
Code GetterRelay(OwnerRegister reg) {
 Code code;code.bytes({0x48,0x89,static_cast<U8>(reg==OwnerRegister::Rbx?0xDA:reg==OwnerRegister::Rsi?0xF2:0xFA)});
 code.absolute(reinterpret_cast<UP>(reg==OwnerRegister::ActorRdi?&GetForActor:&Get));return code;
}
#include "UndertakerPrivateTranceAbi.generated.h"
constexpr U32 damagePredicateJump=0x3D3CAE;   // JMP 0x498C50 at the end of 0x3D3C80
constexpr std::array<U8,5> damagePredicateJumpBytes{0xE9,0x9D,0x4F,0x0C,0x00};
constexpr Entry activeEntry{0x498C50,{0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xEC,0x20,0x48}};
constexpr U32 skillGaugeCall=0x9A45C7;constexpr std::array<U8,5> skillGaugeCallBytes{0xE8,0x54,0x5A,0xFF,0xFF};
constexpr U32 gaugeUpdate=0x99A020;constexpr std::array<U8,32> gaugePrefix{
 0x48,0x8B,0xC4,0x48,0x89,0x58,0x10,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x81,
 0xEC,0x80,0x00,0x00,0x00,0x0F,0x29,0x70,0xC8,0x49,0x8B,0xF0,0x0F,0x28,0xF1,0x48};
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 for(const auto& site:sites)if(!ExactGuard(site.rva,site.bytes.data(),site.bytes.size())){Log("PRIVATE_TRANCE_REJECT|callsite_ABI|rva=%X",site.rva);return false;}
 for(const auto& entry:entries)if(!ExactGuard(entry.rva,entry.bytes.data(),entry.bytes.size())){Log("PRIVATE_TRANCE_REJECT|entry_ABI|rva=%X",entry.rva);return false;}
 originalGet=Fn<Getter>(0xE81650);originalStart=Fn<Starter>(0x498F30);originalTick=Fn<Ticker>(0x499030);originalHas=Fn<Has>(0x3D2100);
 originalClear=Fn<Clear>(0x4991E0);originalApply=Fn<Apply>(0x3C7FD0);originalActive=Fn<Active>(activeEntry.rva);
 std::size_t offset=0x9000;
 for(const auto& site:sites){
  Code relay;
  if(site.kind==1)relay.absolute(reinterpret_cast<UP>(&Start));
  else if(site.kind==2)relay.absolute(reinterpret_cast<UP>(&Tick));
  else relay=GetterRelay(site.reg);
  if(offset+relay.b.size()>0xA000)return false;
  memcpy(memory+offset,relay.b.data(),relay.b.size());auto patch=JumpPatch(imageBase+site.rva,site.bytes.data(),5,start+offset);
  if(!patch.address)return false;patch.after[0]=0xE8;patches.push_back(patch);offset+=0x20;
 }
 // optional: without them the two enhanced variants keep the native auto-dodge / the HUD keeps the native
 // icon (logged); the rest still installs
 if(ExactGuard(damagePredicateJump,damagePredicateJumpBytes.data(),5)&&ExactGuard(activeEntry.rva,activeEntry.bytes.data(),16)){
  Code relay;relay.absolute(reinterpret_cast<UP>(&DamageEnhancedActive));
  if(offset+relay.b.size()>0xA000)return false;
  memcpy(memory+offset,relay.b.data(),relay.b.size());
  auto tail=JumpPatch(imageBase+damagePredicateJump,damagePredicateJumpBytes.data(),5,start+offset);   // stays a JMP
  if(!tail.address)return false;patches.push_back(tail);offset+=0x20;
 }else Log("PRIVATE_TRANCE_SKIP|damage_predicate_ABI|rva=%X",damagePredicateJump);
 // the skill-slot CALL 0x9A45C7 is GameplayFixes' (CharacterSkillIcons, also 0x9A45DD); when both patched it the later
 // one failed, and a failed Core commit drops every Core hook. The form icon is not installed here any more.
 Log("PRIVATE_TRANCE_SKIP|skill_icon_owned_by_GameplayFixes|rva=%X",skillGaugeCall);
 return true;
}
#ifdef NATIVE_SELFTEST
std::array<U8,0x234> fixtureRow{};UP fixtureRootA{},fixtureRootB{};unsigned fixtureStarts{},fixtureEnds{};float fixtureDelta{};
ParamView* __fastcall FakeGet(ParamView* out){out->row=reinterpret_cast<UP>(fixtureRow.data());return out;}
UP fixtureMarkerActor{};std::array<int,4> fixtureMarkers{};
bool __fastcall FakeHas(void* actor,int id){
 if(id!=Root&&id!=CrimsonRoot&&id!=GlassFormRoot){if(reinterpret_cast<UP>(actor)!=fixtureMarkerActor)return false;for(int m:fixtureMarkers)if(m==id)return true;return false;}
 return reinterpret_cast<UP>(actor)==fixtureRootA||reinterpret_cast<UP>(actor)==fixtureRootB;}
void __fastcall FakeStart(void* ptr,const U8* mode){ParamView view{};Get(&view,reinterpret_cast<UP>(ptr));
 ++fixtureStarts;*reinterpret_cast<float*>(static_cast<U8*>(ptr)+(*mode?0x14:0x10))=*mode?15.0f:8.0f;
 if(RootOf(Lookup(reinterpret_cast<UP>(ptr)).variant))fixtureRootA=Actor(reinterpret_cast<UP>(ptr));}
void __fastcall FakeTick(void* ptr,float delta){fixtureDelta=delta;auto module=reinterpret_cast<UP>(ptr);
 auto timer=reinterpret_cast<float*>(module+0x10);if(*timer>=0)*timer-=delta;
 if(*timer<0&&Selected(module)){ParamView view{};Get(&view,module);if(Read<int>(view.row+0x21C)==Buff&&Read<int>(view.row+0x224)==Successive)++fixtureEnds;}}
void __fastcall FakeClear(void* ptr){ParamView view{};Get(&view,reinterpret_cast<UP>(ptr));if(Read<int>(view.row+0x21C)==Buff)++fixtureEnds;}
unsigned fixtureEndRows{};
void __fastcall FakeApply(void* actor,int id,bool){if(id==709001)++fixtureEndRows;if(id==709001&&reinterpret_cast<UP>(actor)==fixtureRootA)fixtureRootA=0;}
unsigned fixtureActiveCalls{};bool __fastcall FakeActive(void*){++fixtureActiveCalls;return true;}
int fixtureForm{};int FakeFormIcon() noexcept {return fixtureForm;}
struct GaugeSeen {void* gauge{};float seconds{};const GaugeState* state{};GaugeState copy{};unsigned calls{};} gaugeSeen{};
void __fastcall FakeGauge(void* gauge,float seconds,const GaugeState* state){
 gaugeSeen.gauge=gauge;gaugeSeen.seconds=seconds;gaugeSeen.state=state;gaugeSeen.copy=*state;++gaugeSeen.calls;}
int GaugeFixtures(){
 const auto savedGauge=originalGauge;const auto savedProbe=formIconProbe;originalGauge=&FakeGauge;formIconProbe=&FakeFormIcon;
 GaugeState state{};for(unsigned i=0;i<0x58;++i)state.preserved[i]=U8(i*7+1);state.category=MenuIcon;state.iconId=UndertakerSkillIcon;
 const GaugeState before=state;int gauge=0;
 fixtureForm=0;SkillGauge(&gauge,0.25f,&state);if(gaugeSeen.state!=&state||gaugeSeen.copy.iconId!=UndertakerSkillIcon)return 140;
 fixtureForm=CrimsonIcon;SkillGauge(&gauge,0.5f,&state);
 if(gaugeSeen.state==&state||gaugeSeen.copy.iconId!=CrimsonIcon||gaugeSeen.copy.category!=MenuIcon||gaugeSeen.seconds!=0.5f
  ||gaugeSeen.gauge!=&gauge||memcmp(gaugeSeen.copy.preserved,before.preserved,0x58))return 141;
 if(memcmp(&state,&before,sizeof state))return 142;   // the caller's state is never written
 state.iconId=41157;SkillGauge(&gauge,0.5f,&state);if(gaugeSeen.state!=&state)return 143;   // other heroes pass through
 state.iconId=UndertakerSkillIcon;state.category=0;SkillGauge(&gauge,0.5f,&state);if(gaugeSeen.state!=&state)return 144;
 auto mem=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!mem)return 145;
 Code relay;relay.absolute(reinterpret_cast<UP>(&SkillGauge));memcpy(mem,relay.b.data(),relay.b.size());
 DWORD old{};if(!VirtualProtect(mem,0x1000,PAGE_EXECUTE_READ,&old))return 146;FlushInstructionCache(GetCurrentProcess(),mem,0x1000);
 state.category=MenuIcon;fixtureForm=GlassIcon;const unsigned calls=gaugeSeen.calls;
 reinterpret_cast<Gauge>(mem)(&gauge,0.75f,&state);
 VirtualFree(mem,0,MEM_RELEASE);
 if(gaugeSeen.calls!=calls+1||gaugeSeen.copy.iconId!=GlassIcon||gaugeSeen.seconds!=0.75f||gaugeSeen.gauge!=&gauge)return 147;
 originalGauge=savedGauge;formIconProbe=savedProbe;shownSkillIcon=-1;return 0;
}
std::array<int,4> groundHave{};unsigned groundApplies{};int groundLast{};
bool __fastcall GroundHas(void*,int id){for(int x:groundHave)if(x==id)return true;return false;}
void __fastcall GroundApply(void*,int id,bool){++groundApplies;groundLast=id;for(int& x:groundHave)if(!x){x=id;break;}}
int GroundFixtures(){
 const auto savedHas=originalHas;const auto savedApply=originalApply;originalHas=&GroundHas;originalApply=&GroundApply;
 int r=0;std::array<U8,8> actor{};const UP p=reinterpret_cast<UP>(actor.data());
 constexpr int S=SpearWindow,T=ThornWindow;
 groundHave={};groundSignal={};groundArmed={};groundApplies=0;GroundTick(p);if(groundApplies)r=150;          // nothing
 if(!r){groundHave={1260235,S,0,0};GroundTick(p);if(groundApplies||!groundArmed[0])r=151;}                // leap hit: armed only
 if(!r){groundHave={1260235,S,T,0};GroundTick(p);if(groundApplies!=1||groundLast!=1260257)r=152;}            // slam: 圣土 fires
 if(!r){groundHave={1260235,S,T,1260257};GroundTick(p);if(groundApplies!=1)r=153;}                          // same window: once
 if(!r){groundHave={1260235,S,0,1260257};GroundTick(p);groundHave={1260235,S,T,1260257};GroundTick(p);
  if(groundApplies!=1||groundArmed[0])r=154;}                                                           // signal held: no re-arm
 if(!r){groundHave={};GroundTick(p);groundHave={1260235,S,0,0};GroundTick(p);groundHave={S,0,0,0};GroundTick(p);
  groundHave={};GroundTick(p);if(groundArmed[0])r=155;groundHave={S,T,0,0};GroundTick(p);if(groundApplies!=1)r=155;}   // cut short: disarmed
 if(!r){groundHave={};GroundTick(p);groundHave={1260235,S,T,0};GroundTick(p);if(groundApplies!=2)r=156;}     // hit inside the slam window
 if(!r){groundHave={};GroundTick(p);groundHave={1260235,S,0,1260257};GroundTick(p);groundHave={1260235,S,T,1260257};GroundTick(p);
  if(groundApplies!=2||groundArmed[0])r=157;}                                                           // emitter still on: skip
 if(!r){groundHave={};GroundTick(p);groundHave={1260237,S,0,0};GroundTick(p);groundHave={1260237,S,T,0};GroundTick(p);
  if(groundApplies!=3||groundLast!=1260258)r=158;}                                                       // 血池
 originalHas=savedHas;originalApply=savedApply;groundSignal={};groundArmed={};groundHave={};
 if(!r)puts("UT_GROUND_FIXTURES_PASS|arm_on_hit|fire_on_slam|disarm|emitter_on_skips|both_forms");
 return r;
}
int Fixtures(){
 const auto savedGet=originalGet;const auto savedStart=originalStart;const auto savedTick=originalTick;const auto savedHas=originalHas;
 const auto savedClear=originalClear;const auto savedApply=originalApply;const auto savedActive=originalActive;originalActive=&FakeActive;
 originalGet=&FakeGet;originalStart=&FakeStart;originalTick=&FakeTick;originalHas=&FakeHas;
 originalClear=&FakeClear;originalApply=&FakeApply;
 *reinterpret_cast<int*>(fixtureRow.data()+0x1F0)=709000;*reinterpret_cast<int*>(fixtureRow.data()+0x214)=709010;
 *reinterpret_cast<int*>(fixtureRow.data()+0x21C)=709050;*reinterpret_cast<int*>(fixtureRow.data()+0x224)=709051;
 *reinterpret_cast<float*>(fixtureRow.data()+0x1E4)=8.0f;*reinterpret_cast<float*>(fixtureRow.data()+0x1E8)=15.0f;
 const auto immutable=fixtureRow;
 std::array<U8,0x28> a{},b{};UP ma=reinterpret_cast<UP>(a.data()),mb=reinterpret_cast<UP>(b.data());
 *reinterpret_cast<UP*>(a.data()+8)=0x1111;*reinterpret_cast<UP*>(b.data()+8)=0x2222;
 *reinterpret_cast<float*>(a.data()+0x10)=-1;*reinterpret_cast<float*>(b.data()+0x10)=-1;
 const U8 privateMode=2,ordinary=0,enhanced=1;ParamView view{};
 Start(a.data(),&privateMode);Get(&view,ma);if(Read<int>(view.row+0x1F0)!=Root||Read<int>(view.row+0x214)!=709010)return 101;
 Get(&view,mb);if(Read<int>(view.row+0x1F0)!=709000||Selected(mb))return 102;
 Tick(a.data(),0.5f);if(!Selected(ma)||Read<float>(ma+0x10)!=7.5f||fixtureDelta!=0.5f)return 103;
 fixtureRootA=0;Tick(a.data(),0.016f);if(Selected(ma)||fixtureEnds!=1||fixtureEndRows!=1)return 104;   // early end puts 709001 on
 Start(a.data(),&privateMode);Tick(a.data(),8.1f);if(Selected(ma)||fixtureEnds!=2||fixtureEndRows!=1)return 105;   // timed out: the native tick's
 Start(a.data(),&privateMode);Start(a.data(),&ordinary);Get(&view,ma);if(Selected(ma)||Read<int>(view.row+0x1F0)!=709000)return 106;
 Start(a.data(),&privateMode);Start(a.data(),&enhanced);if(Selected(ma)||Read<float>(ma+0x14)!=15)return 107;
 Start(a.data(),&privateMode);*reinterpret_cast<UP*>(a.data()+8)=0x3333;Get(&view,ma);if(Selected(ma)||Read<int>(view.row+0x1F0)!=709000)return 108;
 // NightCurse variants (talent markers on the caster)
 *reinterpret_cast<UP*>(a.data()+8)=0x1111;fixtureMarkerActor=0x1111;fixtureMarkers={CrimsonForm,Extend2,0,0};
 Start(a.data(),&ordinary);Get(&view,ma);
 if(Read<int>(view.row+0x1F0)!=CrimsonRoot||Read<int>(view.row+0x21C)!=CrimsonBuff||Read<int>(view.row+0x224)!=CrimsonSuccessive
  ||Read<float>(view.row+0x1E4)!=12.0f||Read<float>(view.row+0x1E8)!=21.0f||!Selected(ma))return 120;
 Start(a.data(),&enhanced);Get(&view,ma);if(Read<int>(view.row+0x21C)!=CrimsonBuffEnhanced||Read<int>(view.row+0x214)!=709010)return 121;
 *reinterpret_cast<float*>(a.data()+0x10)=-1;*reinterpret_cast<float*>(a.data()+0x14)=5.0f;Tick(a.data(),0.0f);
 Get(&view,ma);if(Read<int>(view.row+0x21C)!=CrimsonBuffEnhanced)return 122;   // enhanced cast ends on its own timer
 *reinterpret_cast<float*>(a.data()+0x14)=-1;Tick(a.data(),0.0f);Get(&view,ma);if(Read<int>(view.row+0x21C)!=709050)return 123;
 fixtureMarkers={GlassForm,Extend1,0,0};
 Start(a.data(),&ordinary);Get(&view,ma);if(!Selected(ma)||Read<int>(view.row+0x1F0)!=GlassFormRoot||Read<int>(view.row+0x21C)!=Buff
  ||Read<int>(view.row+0x224)!=GlassFormSuccessive||Read<float>(view.row+0x1E4)!=10.0f)return 124;
 fixtureRootA=0;Tick(a.data(),0.016f);if(Selected(ma))return 136;   // private glass-form root gone = native end
 Start(a.data(),&ordinary);
 Start(a.data(),&enhanced);Get(&view,ma);
 if(Selected(ma)||Read<int>(view.row+0x1F0)!=709000||Read<int>(view.row+0x21C)!=GlassBuffEnhanced||Read<int>(view.row+0x224)!=GlassSuccessiveEnhanced)return 125;
 fixtureMarkers={};Start(a.data(),&ordinary);Get(&view,ma);if(Read<int>(view.row+0x21C)!=709050||Read<float>(view.row+0x1E4)!=8.0f)return 126;
 fixtureMarkers={Extend1,0,0,0};Start(a.data(),&enhanced);Get(&view,ma);if(Read<int>(view.row+0x21C)!=709050||Read<float>(view.row+0x1E8)!=18.0f)return 127;
 // 速战: x0.65 alone and after 恍惚延绵 2; the crimson form keeps its rows
 fixtureMarkers={Rush,0,0,0};Start(a.data(),&ordinary);Get(&view,ma);
 if(Read<int>(view.row+0x21C)!=709050||Read<float>(view.row+0x1E4)!=8.0f*RushScale||Read<float>(view.row+0x1E8)!=15.0f*RushScale)return 137;
 fixtureMarkers={CrimsonForm,Extend2,Rush,0};Start(a.data(),&ordinary);Get(&view,ma);
 if(Read<int>(view.row+0x21C)!=CrimsonBuff||Read<float>(view.row+0x1E4)!=12.0f*RushScale||Read<float>(view.row+0x1E8)!=21.0f*RushScale)return 138;
 // damage predicate: enhanced crimson = the native answer; enhanced glass only while a glass layer is on; ordinary
 // variants and other actors pass through
 Select(ma,CrimsonEnhanced);if(!DamageEnhancedActive(a.data())||fixtureActiveCalls!=1)return 128;
 fixtureMarkers={GlassForm,0,0,0};Select(ma,GlassEnhanced);if(DamageEnhancedActive(a.data())||fixtureActiveCalls!=1)return 129;
 fixtureMarkers={GlassForm,GlassLayers[1],0,0};if(!DamageEnhancedActive(a.data())||fixtureActiveCalls!=2)return 139;
 Select(ma,Crimson);if(!DamageEnhancedActive(a.data())||fixtureActiveCalls!=3)return 130;
 if(!DamageEnhancedActive(b.data())||fixtureActiveCalls!=4)return 131;
 fixtureMarkers={};fixtureMarkerActor=0;Forget(ma);
 // Execute the production register-capturing relays, not a model of them.
 auto mem=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!mem)return 109;
 Select(mb);unsigned checks=0;
 for(unsigned r=0;r<3;++r){auto reg=static_cast<OwnerRegister>(r);auto relay=GetterRelay(reg);const UP at=reinterpret_cast<UP>(mem)+r*0x100;
  memcpy(mem+r*0x100+0x60,relay.b.data(),relay.b.size());Code fixture;
  fixture.bytes({static_cast<U8>(r==0?0x53:r==1?0x56:0x57),0x48,0x83,0xEC,0x20,0x48,0x89,static_cast<U8>(r==0?0xD3:r==1?0xD6:0xD7),0x48,0xB8});
  fixture.u64(at+0x60);fixture.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x20,static_cast<U8>(r==0?0x5B:r==1?0x5E:0x5F),0xC3});memcpy(mem+r*0x100,fixture.b.data(),fixture.b.size());
 }
 DWORD protection{};if(!VirtualProtect(mem,0x1000,PAGE_EXECUTE_READ,&protection))return 110;FlushInstructionCache(GetCurrentProcess(),mem,0x1000);
 using RelayTest=ParamView*(__fastcall*)(ParamView*,UP);
 for(unsigned r=0;r<3;++r){auto call=reinterpret_cast<RelayTest>(mem+r*0x100);call(&view,mb);if(Read<int>(view.row+0x1F0)!=Root)return 111;
  call(&view,ma);if(Read<int>(view.row+0x1F0)!=709000)return 112;checks+=2;}
 {Code tail;tail.absolute(reinterpret_cast<UP>(&DamageEnhancedActive));   // the production tail relay, executed
  DWORD old{};if(!VirtualProtect(mem,0x1000,PAGE_READWRITE,&old))return 132;memcpy(mem+0x300,tail.b.data(),tail.b.size());
  if(!VirtualProtect(mem,0x1000,PAGE_EXECUTE_READ,&old))return 133;FlushInstructionCache(GetCurrentProcess(),mem,0x1000);
  using ActiveTest=bool(__fastcall*)(void*);auto call=reinterpret_cast<ActiveTest>(mem+0x300);
  Select(ma,GlassEnhanced);if(call(a.data()))return 134;Forget(ma);if(!call(a.data()))return 135;checks+=2;}
 VirtualFree(mem,0,MEM_RELEASE);Forget(ma);Forget(mb);
 if(fixtureRow!=immutable)return 113;
 originalGet=savedGet;originalStart=savedStart;originalTick=savedTick;originalHas=savedHas;
 originalClear=savedClear;originalApply=savedApply;originalActive=savedActive;
 if(const int gaugeResult=GaugeFixtures())return gaugeResult;
 if(const int groundResult=GroundFixtures())return groundResult;
 puts("PRIVATE_TRANCE_SELFTEST_PASS|actual_machine_relays=6|actor_isolation|damage_and_natural_end|mode0_mode1_passthrough|module_reuse|shared_param_unchanged|nightcurse_variants|damage_predicate_relay|skill_icon_relay|not_gameplay");return checks==8?0:114;
}
#endif
}
