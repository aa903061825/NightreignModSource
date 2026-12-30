#pragma once
#include "ResolveHitObserverPolicy.h"
#include "UndertakerSpellBleed.h"
#include "UndertakerBurstScale.h"
#include "RecluseChaseFp.h"

// Scale the native, fully calculated settlement packet. The observer scopes
// retain it through native notifications and restore bytes on every exit path.
//  指巫女 / 协力 (AbilityBatch10.inc): a teammate's hit on a downed, around the settlement
namespace relic_sys{namespace ab10{bool RescueBefore(UP module,UP attacker,UP hit,float& saved) noexcept;void RescueAfter(UP hit,float saved) noexcept;}}
namespace relic_sys{namespace eng{inline int StrongKind(void* dead) noexcept;}}   // RelicEngine.inc, for CritVital.inc
namespace sinner_native{inline bool ApplyFrom(UP chr,U32 effect,UP source) noexcept;}   // SinnerNative.h, for CritVital.inc
namespace relic_sys{inline bool Present(UP chr,const U32* ids,U32 n,U8* out,bool* nearDeath,bool activeOnly) noexcept;}   // RelicSystem.h, for CopyStep
namespace ironeye_triple {
using Victim=resolve_observer_policy::Victim;
constexpr std::uint64_t ShotWindow=2000;
struct PacketPatch {UP hit{};std::array<int,7> before{};bool active{};};
struct Frame {const void* stackBase{};Frame* parent{};UP module{},attacker{},hit{};PacketPatch patch{};bool swordHandled{},echoHandled{};};
struct Target {UP player{},data{},actor{},handle{},health{};U32 map{};std::uint64_t first{};std::array<unsigned,3> hits{};};
inline std::array<Target,128> targets{};
inline SRWLOCK targetLock=SRWLOCK_INIT;
inline thread_local Frame* current{};
inline std::atomic<unsigned> reports{};
using Native=void(__fastcall*)(UP,UP,UP,bool,bool,bool);
inline Native original{};
#ifdef NATIVE_SELFTEST
inline bool fixtureMode{};inline std::uint64_t fixtureNow{};
#endif
inline std::uint64_t Now() noexcept {
#ifdef NATIVE_SELFTEST
 if(fixtureMode)return fixtureNow;
#endif
 return GetTickCount64();
}
inline Frame* Valid(Frame* frame) noexcept {
 if(!frame)return nullptr;
 const auto* tib=reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
 const UP a=reinterpret_cast<UP>(frame),lo=reinterpret_cast<UP>(tib->StackLimit),hi=reinterpret_cast<UP>(tib->StackBase);
 if(hi<sizeof(Frame)||a<lo||a>hi-sizeof(Frame)||a%alignof(Frame))return nullptr;
 return frame->stackBase==tib->StackBase?frame:nullptr;
}
inline void Enter(Frame& frame,UP module,UP attacker,UP hit) noexcept {
 frame.stackBase=reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase;
 frame.parent=Valid(current);frame.module=module;frame.attacker=attacker;frame.hit=hit;current=&frame;
}
inline void Restore(const PacketPatch& patch) noexcept {
 if(!patch.active)return;
 __try{for(const unsigned index:{0u,3u,4u,5u,6u})*reinterpret_cast<int*>(patch.hit+0x280+4*index)=patch.before[index];}
 __except(EXCEPTION_EXECUTE_HANDLER){}
}
inline void Exit(Frame& frame) noexcept {Restore(frame.patch);current=Valid(frame.parent);}
inline Frame* OwnerFrame(UP module,UP attacker,UP hit) noexcept {
 Frame* selected=nullptr;
 for(auto* p=Valid(current);p;p=Valid(p->parent))if(p->module==module&&p->attacker==attacker&&p->hit==hit)selected=p;
 return selected;
}
inline Victim ReadVictim(UP module) noexcept {
 Victim v{};v.actor=Read<UP>(module+8);
 if(!v.actor||Read<UP>(v.actor)!=imageBase+0x2C18120)return {};
 v.handle=Read<UP>(v.actor+8);v.data=Read<UP>(Read<UP>(v.actor+0x1B8));
 if(!v.handle||!v.data||Read<UP>(v.data)!=imageBase+0x2C10B88||Read<UP>(v.data+8)!=v.actor)return {};
 v.hp=Read<U32>(v.data+0x140,~0u);v.maximum=Read<U32>(v.data+0x144);
 v.valid=v.enemy=v.hp>0&&v.hp<=v.maximum&&v.maximum<100000000;return v;
}
inline unsigned NextPercent(UP player,UP data,U32 map,const Victim& v,unsigned stage,std::uint64_t now) noexcept {
 AcquireSRWLockExclusive(&targetLock);Target* slot=nullptr;Target* oldest=&targets[0];
 for(auto& t:targets){
  if(t.player==player&&t.data==data&&t.map==map&&t.actor==v.actor&&t.handle==v.handle&&t.health==v.data){slot=&t;break;}
  if(!slot&&!t.actor)slot=&t;
  if(t.first<oldest->first)oldest=&t;
 }
 if(!slot)slot=oldest;
 if(slot->player!=player||slot->data!=data||slot->map!=map||slot->actor!=v.actor||slot->handle!=v.handle||slot->health!=v.data||now<slot->first||now-slot->first>ShotWindow)*slot={player,data,v.actor,v.handle,v.data,map,now,{}};
 const unsigned ordinal=(std::min)(slot->hits[stage]++,2u);
 ReleaseSRWLockExclusive(&targetLock);
 constexpr unsigned rates[]={100,70,49};return rates[ordinal];
}
inline bool Scale(UP module,UP attacker,UP hit) noexcept {
 auto* frame=OwnerFrame(module,attacker,hit);if(!frame||frame->patch.active)return false;
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 if(domain!=1||attack<700000130||attack>700000132)return false;
 const UP player=LocalPlayer(),data=LocalData();
 if(!player||attacker!=player||!data||Read<U8>(data+0xC7,255)!=3||!ironeye_poison::Has(player,7034600)||!ironeye_poison::Has(player,70961))return false;
 const auto victim=ReadVictim(module);if(!victim.valid)return false;
 std::array<int,7> values{};
 __try{memcpy(values.data(),reinterpret_cast<const void*>(hit+0x280),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 if(values[0]<=0||values[0]>100000000)return false;
 constexpr unsigned fields[]={0,3,4,5,6};
 for(const auto index:fields)if(values[index]<0||values[index]>100000000)return false;
 const unsigned rate=NextPercent(player,data,ReadRewardMap(),victim,attack-700000130,Now());
 // First arrow also owns the packet, preventing nested dispatch from recounting.
 frame->patch={hit,values,true};
 for(const auto index:fields)values[index]=static_cast<int>(static_cast<std::int64_t>(values[index])*rate/100);
 __try{memcpy(reinterpret_cast<void*>(hit+0x280),values.data(),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){frame->patch={};return false;}
 if(reports.fetch_add(1)<96)Log("IRONEYE_TRIPLE_SEQUENTIAL_DAMAGE|attack=%u|target=%p|percent=%u|native_hp_packet=%d|poison_payload_untouched=1",attack,reinterpret_cast<void*>(victim.actor),rate,values[0]);
 return true;
}
// NightCurse 震地: the local Undertaker's ground crack hits get the native stat correction (UndertakerBurstScale.h; every
// SpEffect-fired extra summon: hero trees by stats, item / ability / oath summons by level); same
// packet fields and restore-on-exit frame as the Iron Eye scaling above (the two attack id sets never meet)
inline std::atomic<unsigned> burstReports{};
inline bool ScaleBurst(UP module,UP attacker,UP hit) noexcept {
 auto* frame=OwnerFrame(module,attacker,hit);if(!frame||frame->patch.active)return false;
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 const UP player=LocalPlayer(),data=LocalData();
 if(!player||attacker!=player||!data)return false;
 const auto scale=ut_burst::Find(domain,attack,data,player);if(!scale.permille)return false;
 const int fp=recluse_chase::HitFp(attack,Now());   // 隐士 元素追击: +2 % per focus point of the spell that released it
 const unsigned permille=recluse_chase::Apply(scale.permille,fp);
 if(!ReadVictim(module).valid)return false;
 std::array<int,7> values{};
 __try{memcpy(values.data(),reinterpret_cast<const void*>(hit+0x280),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 if(values[0]<=0||values[0]>100000000)return false;
 constexpr unsigned fields[]={0,3,4,5,6};
 for(const auto index:fields)if(values[index]<0||values[index]>100000000)return false;
 frame->patch={hit,values,true};
 const int before=values[0];
 for(const auto index:fields)values[index]=static_cast<int>(static_cast<std::int64_t>(values[index])*permille/1000);
 __try{memcpy(reinterpret_cast<void*>(hit+0x280),values.data(),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){frame->patch={};return false;}
 if(burstReports.fetch_add(1)<400)Log("UT_BURST_STAT_SCALE|kind=%s|attack=%u|stat_a=%d|stat_b=%d|fp=%d|permille=%u|hp_before=%d|hp_after=%d",
  scale.name,attack,scale.s0,scale.s1,fp,permille,before,values[0]);
 return true;
}
//a copy row of 射手大师 / 升级！大饼超进化！ / 多重咏唱 fired by the local player deals
// its share of its source (by the step, 25 / 25 / 37.5 / 50 %; the rows deal 25 or 30 %, quest::CopyScale; same packet fields and
// restore-on-exit frame as above; the copy rows meet neither id set above)
// 弹幕大师's step for the copies of one family, as GF MultiShot ActiveSlot counts it: the highest step held, one more for the family's own old card, 4 at most
inline U32 CopyStep(UP player,U32 line) noexcept {
 const U32 ids[]={quest_master::Tiers[0],quest_master::Tiers[1],quest_master::Tiers[2],quest_master::Tiers[3],line};U8 has[5]{};
 if(!relic_sys::Present(player,ids,5,has,nullptr,true))return 0;
 U32 n=4;while(n&&!has[n-1])--n;
 return n+has[4]<4?n+has[4]:4;
}
//  王狼合体: a head's bite and fire are settled at the head's share and the beast's growth (BeastKing.inc Scale)
}
namespace beast_ride { bool HitScale(unsigned attack, unsigned& num, unsigned& den) noexcept; void HitSeen(std::uintptr_t module, std::uintptr_t hit) noexcept; }
namespace ironeye_triple {
inline std::atomic<unsigned> copyReports{};
inline bool ScaleCopy(UP module,UP attacker,UP hit) noexcept {
 auto* frame=OwnerFrame(module,attacker,hit);if(!frame||frame->patch.active)return false;
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 if(domain!=1)return false;
 const bool shot=::echo_release::OwnShot(attack),extra=::echo_release::ExtraShot(attack);
 U32 num=0,den=1;const bool king=::beast_ride::HitScale(attack,num,den);
 const U32 line=king?0:extra?quest_master::Lines[1]:quest::CopyLine(attack);if(!king&&!shot&&!line)return false;
 const UP player=LocalPlayer();if(!player||attacker!=player||!ReadVictim(module).valid)return false;
 const U32 step=line?CopyStep(player,line):0;
 if(king);else if(shot){if(!::echo_release::ShotScale(attack,num,den))return false;if(extra){num*=quest_boost::Permille(step);den*=1000u;}}
 else if(!quest::CopyScale(attack,step,num,den))return false;
 std::array<int,7> values{};
 __try{memcpy(values.data(),reinterpret_cast<const void*>(hit+0x280),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 if(values[0]<=0||values[0]>100000000)return false;
 constexpr unsigned fields[]={0,3,4,5,6};
 for(const auto index:fields)if(values[index]<0||values[index]>100000000)return false;
 frame->patch={hit,values,true};
 const int before=values[0];
 for(const auto index:fields)values[index]=static_cast<int>(static_cast<std::int64_t>(values[index])*num/den);
 __try{memcpy(reinterpret_cast<void*>(hit+0x280),values.data(),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){frame->patch={};return false;}
 if(copyReports.fetch_add(1)<48)Log("QUEST_COPY_HIT|attack=%u|step=%u|scale=%u/%u|hp_before=%d|hp_after=%d",attack,step,num,den,before,values[0]);
 return true;
}
// The local Undertaker's 绝招 hits as settled (飞行 700000450 /
// 冲击 700000460), so the spear's share can be read off the same log as UT_BURST_STAT_SCALE (log only, 64 lines)
inline std::atomic<unsigned> ultLines{};
inline void UltHitLog(UP module,UP attacker,UP hit) noexcept {
 if(!hit||!attacker||attacker!=LocalPlayer())return;
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 if(domain!=1||(attack!=700000450&&attack!=700000460))return;
 const int hp=Read<int>(hit+0x280,-1);
 if(ultLines.fetch_add(1)<64)Log("UT_ULT_HIT|attack=%u|victim=%p|hp=%d",attack,reinterpret_cast<void*>(Read<UP>(module+8)),hp);
}
// 大狗嚼嚼嚼 蓄力发射: what its blow was worth as settled (log only, 64 lines)
inline std::atomic<unsigned> launchLines{};
inline void LaunchHitLog(UP module,UP hit) noexcept {
 if(!hit||Read<U32>(hit+0x40)!=8975108u)return;
 if(launchLines.fetch_add(1)<64)Log("BEAST_LAUNCH_HIT|domain=%u|victim=%p|hp=%d",Read<U32>(hit+0x44,~0u),reinterpret_cast<void*>(Read<UP>(module+8)),Read<int>(hit+0x280,-1));
}
//  Recluse latent abilities: 7A (8972244, +30% Magic Cocktail) and Quest: Path of the Witch (8972245, +0.1%/stack up to +50% on Sorceries/Incantations/Cocktails).
inline std::atomic<unsigned> recluseLatentReports{};
inline bool ScaleRecluseLatent(UP module,UP attacker,UP hit) noexcept {
 auto* frame=OwnerFrame(module,attacker,hit);if(!frame)return false;
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 U32 num=1000u,den=1000u;
 if(!recluse_latent::DamageScale(attacker,attack,domain,num,den)||!den||num==den)return false;
 if(!ReadVictim(module).valid)return false;
 std::array<int,7> values{};
 __try{memcpy(values.data(),reinterpret_cast<const void*>(hit+0x280),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 if(values[0]<=0||values[0]>100000000)return false;
 constexpr unsigned fields[]={0,3,4,5,6};
 for(const auto index:fields)if(values[index]<0||values[index]>100000000)return false;
 const bool hadPatch=frame->patch.active;
 if(!hadPatch)frame->patch={hit,values,true};
 const int before=values[0];
 for(const auto index:fields){
  if(values[index]>0)values[index]=static_cast<int>((static_cast<std::int64_t>(values[index])*num+den/2)/den);
 }
 __try{memcpy(reinterpret_cast<void*>(hit+0x280),values.data(),sizeof(values));}
 __except(EXCEPTION_EXECUTE_HANDLER){if(!hadPatch)frame->patch={};return false;}
 if(recluseLatentReports.fetch_add(1)<64)Log("RECLUSE_LATENT_DAMAGE_SCALE|attack=%u|scale=%u/%u|hp_before=%d|hp_after=%d",attack,num,den,before,values[0]);
 return true;
}
#include "BlindEcho.inc"
#include "DrawSwordHit.inc"
#include "CritVital.inc"   //  致命一击 max HP share
inline void __fastcall Settlement(UP module,UP attacker,UP hit,bool a4,bool a5,bool a6) {
 if(::echo_release::IsStrike(attacker,hit)){   // 残影释放: worth what the repeated hit was worth, no bonus on top, nobody counts it
  PacketPatch own{};(void)Rewrite(hit,::echo_release::StrikeAmount(module),own);
  __try{
  if(pack_v1::active.load())pack_v1::HitCall(original,module,attacker,hit,a4,a5,a6);
  else original(module,attacker,hit,a4,a5,a6);
 }__finally{Restore(own);}
  return;
 }
 UltHitLog(module,attacker,hit);LaunchHitLog(module,hit);
 if(!Scale(module,attacker,hit)&&!ScaleBurst(module,attacker,hit))(void)ScaleCopy(module,attacker,hit);
 ::beast_ride::HitSeen(module,hit);
 (void)ScaleRecluseLatent(module,attacker,hit);
 ut_spell_bleed::Probe(module,attacker,hit);   // NightCurse: diagnostics only. SpEffect handles spell bleed.
 float rescue=0.f;const bool rescued=relic_sys::ab10::RescueBefore(module,attacker,hit,rescue);
 PacketPatch loose{};Echo(module,attacker,hit,loose);   // 重影斩, before the sword card so its share counts there too
 auto sword=sword_hit::PrepareHit(module,attacker,hit);
 if(const int total=crit_vital::Add(module,attacker,hit,loose);total&&sword.amount)sword.amount=(std::min)(ReadVictim(module).hp,U32(total));   // last: no other bonus touches it
 if(auto* f=OwnerFrame(module,attacker,hit);!f||!f->echoHandled){if(f)f->echoHandled=true;::echo_release::Record(module,attacker,hit);}   // with every bonus above
 __try{
  if(pack_v1::active.load())pack_v1::HitCall(original,module,attacker,hit,a4,a5,a6);
  else original(module,attacker,hit,a4,a5,a6);
 }__finally{Restore(loose);}
 draw_sword::Record(sword);
 if(rescued)relic_sys::ab10::RescueAfter(hit,rescue);
}
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 constexpr U32 rva=0x43BE60;
 constexpr std::array<U8,14> bytes={0x48,0x89,0x5C,0x24,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56};
 if(!ExactGuard(rva,bytes.data(),bytes.size())){Log("IRONEYE_TRIPLE_DAMAGE_DISABLED|native_settlement_guard");return false;}
 Code trampoline;trampoline.b.assign(bytes.begin(),bytes.end());trampoline.absolute(imageBase+rva+bytes.size());
 memcpy(memory+0xDD00,trampoline.b.data(),trampoline.b.size());original=reinterpret_cast<Native>(start+0xDD00);
 Code relay;relay.absolute(reinterpret_cast<UP>(&Settlement));memcpy(memory+0xDE00,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+rva,bytes.data(),bytes.size(),start+0xDE00);
 if(!patch.address)return false;patches.push_back(patch);
 Log("IRONEYE_TRIPLE_DAMAGE_PREPARED|native_settlement=43BE60|same_target_stage_counters=1|100_70_49");return true;
}
}
