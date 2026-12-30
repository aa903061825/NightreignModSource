#pragma once
#include <cmath>
#include "FateEnemyApplyInterop.h"
#include "SkillProcPlayerSourceAbi.generated.h"
// The enemy remains the geometric anchor. Only private skill proc attack
// modifiers use the exact caster recorded on the admitted native effect node.
namespace skill_proc {
struct alignas(16) Descriptor {std::array<U8,0x120> bytes{};};
struct Lookup {int id{-1},reserved{},domain{},padding{};UP row{};};
static_assert(sizeof(Lookup)==24);
using EmitFn=UP(__fastcall*)(void*,int,int,void*,int,int,U8,U8,U8);
using PrimaryFn=void(__fastcall*)(void*,void*,int,int);
using SecondaryFn=void(__fastcall*)(void*,void*);
using ResolveFn=UP(__fastcall*)(std::uint64_t);
using CtorFn=void*(__fastcall*)(void*);
using LookupFn=void*(__fastcall*)(Lookup*,int,int);
using MaskFn=void*(__fastcall*)(Lookup*,void*);
using FixedFn=int(__fastcall*)(void*);
struct Apis {EmitFn emit{};PrimaryFn primary{};SecondaryFn secondary{};ResolveFn resolve{};CtorFn ctor{};LookupFn lookup{};MaskFn mask{};FixedFn fixed{};};
Apis api{};
struct Scope {UP victim{},player{};int variant{-1};};
thread_local Scope scope{};
std::atomic<bool> enabled{};std::atomic<unsigned> reports{};
template<class T>void Put(void* out,std::size_t offset,T value) noexcept {memcpy(static_cast<U8*>(out)+offset,&value,sizeof(value));}
int GlintVariant(UP node) noexcept {
 const int id=Read<int>(node+8,-1);const UP param=Read<UP>(node);
 if(id<8972870||id>8972873||!param||Read<std::uint16_t>(param+0x156)!=275||Read<int>(param+0x98)!=897270000+id-8972870)return -1;
 return id-8972870;
}
UP Player(std::uint64_t handle) noexcept {
 if(!handle||static_cast<U32>(handle)==UINT32_MAX||!api.resolve)return 0;
 __try {
  const UP actor=api.resolve(handle);
  if(!actor||Read<std::uint64_t>(actor+8)!=handle||fate_enemy_interop::Classify(imageBase,reinterpret_cast<void*>(actor))!=fate_enemy_interop::ActorClass::Player)return 0;
  const UP manager=Read<UP>(actor+0x190);
  return manager&&Read<UP>(manager+0x10)==actor?actor:0;
 }__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
// Construct the native category filter from the existing private Atk row.
// Strength is already baked into those rows and has category250, whereas this
// template has only category122. Native category gating therefore applies once.
bool Shadow(Descriptor& out,const void* input,int variant,UP player) noexcept {
 if(variant<0||variant>3||!api.ctor||!api.lookup||!api.mask)return false;
 __try {
  if(input)memcpy(out.bytes.data(),input,0x118);else api.ctor(out.bytes.data());
  Lookup lookup{};api.lookup(&lookup,1,89727000+variant);if(!lookup.row)return false;
  alignas(16) std::array<U8,32> mask{};const auto result=api.mask(&lookup,mask.data());if(!result)return false;
  memcpy(out.bytes.data()+0x14,result,mask.size());
  Put(out.bytes.data(),8,89727000+variant);Put(out.bytes.data(),0xC,1);
  if(!input){Put(out.bytes.data(),0,player);out.bytes[0x10]=0;} // Current four private Behavior.category rows are 0.
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool Scoped(void* manager,const void* descriptor) noexcept {
 return enabled.load(std::memory_order_relaxed)&&installed.load(std::memory_order_acquire)&&scope.variant>=0&&
  scope.victim&&Read<UP>(reinterpret_cast<UP>(manager)+0x10)==scope.victim&&Read<int>(reinterpret_cast<UP>(descriptor)+8,-1)==0;
}
void* PlayerManager(std::array<UP,3>& empty) noexcept {
 const UP manager=scope.player?Read<UP>(scope.player+0x190):0;
 return manager&&Read<UP>(manager+0x10)==scope.player?reinterpret_cast<void*>(manager):empty.data();
}
UP __fastcall Emit(void* actorPart,int behavior,int hand,void* descriptor,int a5,int a6,U8 a7,U8 a8,U8 a9,UP node) {
 const Scope previous=scope;scope={};
 const int variant=enabled.load()&&installed.load()?GlintVariant(node):-1;
 if(variant>=0&&behavior==897270000+variant){scope.victim=reinterpret_cast<UP>(actorPart)-0x100;scope.player=Player(Read<std::uint64_t>(node+0x70));scope.variant=variant;}
 __try {return api.emit(actorPart,behavior,hand,descriptor,a5,a6,a7,a8,a9);}
 __finally {scope=previous;}
}
//0x502830 (this call) builds its SpEffect filter key from the
// attack's own flag +0x10D (0x50F2A0 -> key +0x24), and 0x511010 lets a throwAttackParamChange row (暴击加成: 7040200,
// 320900, 阿希米 89762403 ...) through only when that flag is set. Melee 致命一击 set it; a bullet never does, so the
// AtkParam throwFlag 2 that gave the 黑月 wave / beam rows only reached hit data (Core's crit counting), not damage.
// For exactly those rows the flag is set while their attack is computed and put back right after; nothing else reads it
// here (0x511010 only requires it of throw rows, never rejects a plain row because of it).
//interval／hit children never reach this call; 0x350FB0
// copies the parent bullet's finished attack block (0x33CA20 from bullet+0xA0), so a child keeps the rates its root got.
// The 2nd-heavy waves (87800002 → 87800003, 99646000 → 99646011) and the 王者十字 arms (89762410／89762415 → … → 雷爆
// 89762401) are roots with no-damage rows, so those roots now carry private rows 89762404 (copy of 1) / 89762405
// (copy of 12003008, which the original 阿史米 skill still uses) and are computed as crits here.
//   the afterimage
// fires copies of 87800000 / 89762402 / 89762403 / 87800001 under rows of its own, the last four here. CritVital.inc deals no HP share for any of these.
// 8974317 = 87800000 again, from slashes 2 and 3 of 追踪者 连翻重斩 (no stance damage).
inline constexpr int CritBulletAtks[]={8974317,89762402,89762403,99646000,99646001,87800000,87800001,89762404,89762405,209836312,209836433,209836434,209836538};
constexpr bool CritBulletAtk(int id) noexcept {for(int a:CritBulletAtks)if(a==id)return true;return false;}
std::atomic<unsigned> critReports{};
void CritPrimary(void* manager,void* descriptor,int a3,int a4,int atk) {
 U8* const flag=static_cast<U8*>(descriptor)+0x10D;
 *flag=1;
 __try {api.primary(manager,descriptor,a3,a4);}
 __finally {*flag=0;}
 if(critReports.fetch_add(1)<8)Log("SKILL_PROC_CRIT_BULLET|atk=%d|throw_param_change=1",atk);
}
void __fastcall Primary(void* manager,void* descriptor,int a3,int a4) {
 if(!Scoped(manager,descriptor)){
  const int atk=descriptor?Read<int>(reinterpret_cast<UP>(descriptor)+8,-1):-1;
  if(CritBulletAtk(atk)&&Read<U8>(reinterpret_cast<UP>(descriptor)+0x10D,1)==0){CritPrimary(manager,descriptor,a3,a4,atk);return;}
  api.primary(manager,descriptor,a3,a4);return;}
 Descriptor shadow{};std::array<UP,3> empty{};
 if(!Shadow(shadow,descriptor,scope.variant,scope.player)){
  // Never fall back to an enemy's modifiers when caster provenance is absent.
  api.ctor(shadow.bytes.data());memcpy(static_cast<U8*>(descriptor)+0x48,shadow.bytes.data()+0x48,0x9C);return;
 }
 api.primary(PlayerManager(empty),shadow.bytes.data(),a3,a4);
 memcpy(static_cast<U8*>(descriptor)+0x48,shadow.bytes.data()+0x48,0x9C);
 if(reports.fetch_add(1)<8)Log("SKILL_PROC_PLAYER_SOURCE|glint=%d|player=%d|enemy_modifiers=0|native_count_and_anchor_preserved=1",scope.variant,scope.player?1:0);
}
void __fastcall Secondary(void* manager,void* descriptor) {
 if(!Scoped(manager,descriptor)){api.secondary(manager,descriptor);return;}
 Descriptor shadow{};std::array<UP,3> empty{};
 if(!Shadow(shadow,descriptor,scope.variant,scope.player))return;
 api.secondary(PlayerManager(empty),shadow.bytes.data());
 memcpy(static_cast<U8*>(descriptor)+0x48,shadow.bytes.data()+0x48,0x9C);
}
int LightningVariant(UP node) noexcept {
 const int id=Read<int>(node+8,-1);const UP row=Read<UP>(node);
 if(id<8972874||id>8972877||!row||Read<std::uint16_t>(row+0x156)!=0||Read<float>(row+0x9C)!=0.F||Read<int>(row+0xA0)<=0||Read<int>(row+0xA0)>9999)return -1;
 return id-8972874;
}
int CorrectLightning(int base,const Descriptor& d) noexcept {
 const UP p=reinterpret_cast<UP>(d.bytes.data());
 const double value=(static_cast<double>(base)*Read<float>(p+0x88)+Read<float>(p+0x64))*Read<float>(p+0xAC);
 if(!std::isfinite(value)||value<0||value>INT32_MAX)return base;
 return static_cast<int>(value);
}
int __fastcall FixedHp(void* effect) {
 const int base=api.fixed(effect);if(!enabled.load()||!installed.load()||base<=0)return base;
 const UP node=reinterpret_cast<UP>(effect);const int variant=LightningVariant(node);if(variant<0)return base;
 const UP player=Player(Read<std::uint64_t>(node+0x70));if(!player)return base;
 Descriptor d{};if(!Shadow(d,nullptr,variant,player))return base;
 const UP manager=Read<UP>(player+0x190);api.primary(reinterpret_cast<void*>(manager),d.bytes.data(),-1,-1);api.secondary(reinterpret_cast<void*>(manager),d.bytes.data());
 const int result=CorrectLightning(base,d);
 if(reports.fetch_add(1)<8)Log("SKILL_PROC_PLAYER_SOURCE|lightning=%d|before=%d|after=%d|enemy_modifiers=0",variant,base,result);
 return result;
}
Code EmissionRelay() {Code c;c.bytes({0x48,0x89,0x5C,0x24,0x50});c.absolute(reinterpret_cast<UP>(&Emit));return c;}
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
#define PROC_GUARD(n) if(!ExactGuard(skill_proc_abi::n##Rva,skill_proc_abi::n##Bytes.data(),skill_proc_abi::n##Bytes.size())){Log("SKILL_PROC_SOURCE_DISABLED|guard=" #n "|no_partial_patch");return false;}
 PROC_GUARD(emit) PROC_GUARD(primary) PROC_GUARD(secondary) PROC_GUARD(hp) PROC_GUARD(emitOwner) PROC_GUARD(primaryOwner)
 PROC_GUARD(resolve) PROC_GUARD(ctor) PROC_GUARD(lookup) PROC_GUARD(mask) PROC_GUARD(compute) PROC_GUARD(chance) PROC_GUARD(fixed)
#undef PROC_GUARD
 api={Fn<EmitFn>(0x397570),Fn<PrimaryFn>(skill_proc_abi::computeRva),Fn<SecondaryFn>(skill_proc_abi::chanceRva),Fn<ResolveFn>(skill_proc_abi::resolveRva),Fn<CtorFn>(skill_proc_abi::ctorRva),Fn<LookupFn>(skill_proc_abi::lookupRva),Fn<MaskFn>(skill_proc_abi::maskRva),Fn<FixedFn>(skill_proc_abi::fixedRva)};
 std::vector<Patch> selected;
 auto add=[&](UP rva,const auto& bytes,UP offset,Code relay){
  memcpy(memory+offset,relay.b.data(),relay.b.size());auto p=JumpPatch(imageBase+rva,bytes.data(),bytes.size(),start+offset);if(!p.address)return false;p.after[0]=0xE8;selected.push_back(p);return true;
 };
 Code primary;primary.absolute(reinterpret_cast<UP>(&Primary));Code secondary;secondary.absolute(reinterpret_cast<UP>(&Secondary));Code hp;hp.absolute(reinterpret_cast<UP>(&FixedHp));
 if(!add(skill_proc_abi::emitRva,skill_proc_abi::emitBytes,0x7800,EmissionRelay())||!add(skill_proc_abi::primaryRva,skill_proc_abi::primaryBytes,0x7900,primary)||!add(skill_proc_abi::secondaryRva,skill_proc_abi::secondaryBytes,0x7A00,secondary)||!add(skill_proc_abi::hpRva,skill_proc_abi::hpBytes,0x7B00,hp))return false;
 patches.insert(patches.end(),selected.begin(),selected.end());enabled=true;
 Log("SKILL_PROC_SOURCE_READY|crit_bullets=8|four_private_glint_and_four_lightning_variants|native_caster_handle|player_modifiers|glint_requires_direct_state275_rows");return true;
}
}
