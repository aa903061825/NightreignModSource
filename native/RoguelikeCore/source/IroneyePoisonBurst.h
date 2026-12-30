#pragma once
#include "ResolveHitObserverPolicy.h"

// Native HP pulse collector calls 510130 only after the engine's invocation,
// active-entry and pulse gates. The unchanged native function still owns damage.
namespace ironeye_poison {
using Evidence=resolve_observer_policy::Evidence;
constexpr U32 MarkingAttack=600000120,RelicEffect=99832003,RelicAlias=99832000,InnateEffect=7500200,BurstEffect=7500202,EmitterEffect=99832001;
constexpr U32 AbilityGoods=9100024,LegacySavedFirst=31,LegacySavedCount=50;
struct Context {UP player{},data{};U32 map{};bool armed{};U32 beforeAttack{},beforeDomain{};};
struct Pending {Context context{};Evidence evidence{};UP node{};std::uint64_t at{};};
inline std::array<Pending,32> pending{},emissions{};
inline SRWLOCK lock=SRWLOCK_INIT;
inline std::atomic<unsigned> reports{},ultimateReports{},markReports{},acquisitionReports{};
inline UP inspectedPlayer{},inspectedData{},inspectedHandle{};
inline U32 inspectedMap{};
struct PermissionOwner {UP player{},data{},handle{};};
inline PermissionOwner removedPermission{},restorationOwner{},innateOwner{};
inline U32 restorationMap{};
inline std::uint64_t restorationAt{};
inline std::atomic<unsigned> restorationReports{};
inline U32 innateMap{};
inline std::uint64_t innateAt{};
inline std::atomic<unsigned> innateReports{};
//  天赋树: 7500200 is the 铁之眼 tree node 淬毒匕首 (vanilla needs the relic/ability); the root is kept on only while
// the local tree has it (RelicSystem OpTree). A picked-up ability is the game's own and needs no restoring.
inline std::atomic<bool> innateWanted{};
using PointFn=int(__fastcall*)(UP);
inline PointFn originalPoint{};
#ifdef NATIVE_SELFTEST
inline bool fixtureMode{},fixtureRelic{},fixtureAlias{},fixtureInnate{true};
inline UP fixturePlayer{},fixtureVictim{},fixtureEmittedPlayer{};
inline unsigned fixtureEmissions{},fixtureGrants{};
inline unsigned fixtureInnateGrants{};
inline bool fixtureInnateApplyFails{};
#endif
inline bool Has(UP actor,U32 id) noexcept {
#ifdef NATIVE_SELFTEST
 if(fixtureMode)return actor==fixturePlayer&&(id==RelicEffect?fixtureRelic:id==RelicAlias?fixtureAlias:id==InnateEffect?fixtureInnate:true);
#endif
 __try{return Fn<bool(__fastcall*)(void*,int)>(0x3D2100)(reinterpret_cast<void*>(actor),static_cast<int>(id));}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The native poison ability remains on its original unsaved ID 7500200. The
// stable local update maintains it independently of HKS action callbacks.
// Actual Goods 9100024 pickup grants separate saved permission 99832003;
// equipment grants 99832000. The innate root is never permission evidence.
inline bool Authorized(UP actor) noexcept {return Has(actor,RelicEffect)||Has(actor,RelicAlias);}
inline bool Alive(UP actor) noexcept {
 const UP health=Read<UP>(Read<UP>(actor+0x1B8));
 const int hp=Read<int>(health+0x140,-1),maximum=Read<int>(health+0x144,-1);
 return actor&&health&&hp>0&&maximum>0&&hp<=maximum;
}
inline bool ExplicitRemoval(UP player,UP data) noexcept {
 const UP handle=Read<UP>(player+8);
 AcquireSRWLockShared(&lock);
 const bool removed=player&&data&&handle&&removedPermission.player==player&&removedPermission.data==data&&removedPermission.handle==handle;
 ReleaseSRWLockShared(&lock);return removed;
}
// The existing F6 removal command owns intentional removal. A stale serialized
// entry must not turn that command into an automatic reacquisition.
inline void ExplicitlyRemoved(UP player) noexcept {
 const UP data=LocalData(),handle=Read<UP>(player+8);
 if(!player||player!=LocalPlayer()||!data||!handle)return;
 AcquireSRWLockExclusive(&lock);removedPermission={player,data,handle};ReleaseSRWLockExclusive(&lock);
}
inline bool GrantAcquired(UP player) noexcept {
 if(Has(player,RelicEffect))return true;
#ifdef NATIVE_SELFTEST
 if(fixtureMode){++fixtureGrants;fixtureRelic=true;return true;}
#endif
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(RelicEffect),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool GrantInnate(UP player) noexcept {
#ifdef NATIVE_SELFTEST
 if(fixtureMode){++fixtureInnateGrants;if(fixtureInnateApplyFails)return false;fixtureInnate=true;return true;}
#endif
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(InnateEffect),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// The HKS passive's thirty-callback delay can leave the native marking route
// absent at entry. Maintain the already-innate root on the existing stable
// local-player update, including after actor-effect resets. This never grants
// either pursuit permission and never touches the serialized ability entries.
inline void RestoreInnateRoot(UP player,UP data,U32 map,std::uint64_t now) noexcept {
#ifdef NATIVE_SELFTEST
 if(!fixtureMode&&!innateWanted.load())return;
#else
 if(!innateWanted.load())return;
#endif
 if(!player||!data||player!=LocalPlayer()||data!=LocalData()||Read<U8>(data+0xC7,255)!=3||!Alive(player)||Has(player,InnateEffect))return;
 const UP handle=Read<UP>(player+8);if(!handle)return;
 if(innateOwner.player==player&&innateOwner.data==data&&innateOwner.handle==handle&&innateMap==map&&now>=innateAt&&now-innateAt<250)return;
 innateOwner={player,data,handle};innateMap=map;innateAt=now;
 if(player!=LocalPlayer()||data!=LocalData()||Read<UP>(player+8)!=handle||Read<U8>(data+0xC7,255)!=3||!Alive(player))return;
 const bool applied=GrantInnate(player),present=Has(player,InnateEffect);
 if(innateReports.fetch_add(1)<64)Log("IRONEYE_INNATE_POISON_RESTORED|effect=%u|native_update=1|apply_called=%d|actor_root=%d|no_pursuit_permission_granted=1",InnateEffect,applied?1:0,present?1:0);
}
inline bool IsActualAcquisition(UP player,UP data,U32 effect,U32 item,unsigned quantity,bool nested) noexcept {
 return !nested&&player&&data&&player==LocalPlayer()&&data==LocalData()&&effect==InnateEffect&&item==(0x40000000u|AbilityGoods)&&quantity>0&&Has(player,InnateEffect);
}
// Called only after the unchanged native passive pickup call returns normally.
// HKS application, loading and an existing effect never enter this callback.
inline void Acquired(UP player,UP data,U32 effect,U32 item,unsigned quantity,bool nested) noexcept {
 if(!IsActualAcquisition(player,data,effect,item,quantity,nested))return;
 AcquireSRWLockExclusive(&lock);removedPermission={};ReleaseSRWLockExclusive(&lock);
 const bool granted=GrantAcquired(player);
 if(acquisitionReports.fetch_add(1)<24)Log("IRONEYE_PURSUIT_ACQUIRED|goods=%u|native_effect=%u|saved_permission=%u|granted=%d|actual_pickup_only=1",AbilityGoods,InnateEffect,RelicEffect,granted?1:0);
}
inline bool ReadSavedEffect(UP data,U32 effect,bool& present) noexcept {
 present=false;
 __try {
  const UP saved=Read<UP>(data+0x700);if(!data||data!=LocalData()||!saved)return false;
  std::array<U32,LegacySavedCount*2> before{},after{};
  const UP entries=saved+LegacySavedFirst*8;
  memcpy(before.data(),reinterpret_cast<const void*>(entries),sizeof before);
  memcpy(after.data(),reinterpret_cast<const void*>(entries),sizeof after);
  if(before!=after||Read<UP>(data+0x700)!=saved||data!=LocalData())return false;
  for(unsigned i=0;i<LegacySavedCount;++i)if(before[i*2]==effect)present=true;
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool ReadLegacySaved(UP data,bool& present) noexcept {return ReadSavedEffect(data,InnateEffect,present);}
// Compatibility is based on the real serialized ability entry, never on the
// now-innate actor effect. Native application owns writing the new saved effect.
inline void MigrateLegacy(UP player,UP data,U32 map) noexcept {
 if(!player||!data||player!=LocalPlayer()||data!=LocalData()||!Alive(player))return;
 if(ExplicitRemoval(player,data))return;
 const UP handle=Read<UP>(player+8);if(!handle)return;
 if(inspectedPlayer==player&&inspectedData==data&&inspectedHandle==handle&&inspectedMap==map)return;
 bool present{};if(!ReadLegacySaved(data,present))return;
 const bool granted=!present||GrantAcquired(player);if(!granted)return;
 inspectedPlayer=player;inspectedData=data;inspectedHandle=handle;inspectedMap=map;
 if(acquisitionReports.fetch_add(1)<24)Log("IRONEYE_PURSUIT_SAVED_COMPAT|legacy_saved_ability=%d|saved_permission=%d|no_innate_inference=1",present?1:0,Has(player,RelicEffect)?1:0);
}
// Recover the CURRENT saved permission after an engine-side actor-effect reset.
// This is separate from one-time legacy migration and never infers ownership
// from innate poison, an equipped alias, or an earlier cached authorization.
inline void RestoreSavedPermission(UP player,UP data,U32 map,std::uint64_t now) noexcept {
 if(!player||!data||player!=LocalPlayer()||data!=LocalData()||Read<U8>(data+0xC7,255)!=3||!Alive(player)||Has(player,RelicEffect)||ExplicitRemoval(player,data))return;
 const UP handle=Read<UP>(player+8);if(!handle)return;
 if(restorationOwner.player==player&&restorationOwner.data==data&&restorationOwner.handle==handle&&restorationMap==map&&now>=restorationAt&&now-restorationAt<250)return;
 restorationOwner={player,data,handle};restorationMap=map;restorationAt=now;
 bool saved{};if(!ReadSavedEffect(data,RelicEffect,saved)||!saved)return;
 if(player!=LocalPlayer()||data!=LocalData()||Read<UP>(player+8)!=handle||ExplicitRemoval(player,data))return;
 const bool granted=GrantAcquired(player),present=Has(player,RelicEffect);
 if(restorationReports.fetch_add(1)<64)Log("IRONEYE_PURSUIT_SAVED_RESTORED|saved_permission=%u|native_category10_entry=1|grant_called=%d|actor_permission=%d|no_innate_inference=1",RelicEffect,granted?1:0,present?1:0);
}
inline bool Emit(UP player) noexcept {
#ifdef NATIVE_SELFTEST
 if(fixtureMode){++fixtureEmissions;fixtureEmittedPlayer=player;return true;}
#endif
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(EmitterEffect),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline Context Capture(UP attacker,UP hitData) noexcept {
 const UP player=LocalPlayer(),data=LocalData();
 if(!player||attacker!=player||!data||Read<U8>(data+0xC7,255)!=3)return {};
 return {player,data,ReadRewardMap(),true,Read<U32>(hitData+0x40),Read<U32>(hitData+0x44,~0u)};
}
inline bool Eligible(const Context& c,const Evidence& e,UP player,UP data,U32 map,U8 hero,bool alive,bool relic) noexcept {
 const auto decision=resolve_observer_policy::Decide(e);
 return c.armed&&c.player==player&&c.data==data&&c.map==map&&hero==3&&alive&&relic&&e.attack==MarkingAttack&&e.domain==1&&e.attacker==c.player&&decision.eligible&&decision.player==c.player&&decision.flags==0;
}
inline UP BurstNode(UP actor) noexcept {
 const UP manager=Read<UP>(actor+0x190);
 if(!manager||Read<UP>(manager+0x10)!=actor)return 0;
 UP node=Read<UP>(manager+8);
 for(unsigned i=0;node&&i<1024;++i){
  if(Read<U32>(node+8,~0u)==BurstEffect)return node;
  const UP next=Read<UP>(node+0x38);if(next==node)return 0;node=next;
 }return 0;
}
inline bool CurrentOwner(const Pending& p,UP player,UP data,U32 map) noexcept {
 return player&&p.context.player==player&&p.context.data==data&&p.context.map==map&&Read<U8>(data+0xC7,255)==3&&Alive(player)&&Authorized(player)&&Read<UP>(player+8)==p.evidence.ownerBefore.playerHandle&&Read<UP>(p.evidence.before.actor+8)==p.evidence.before.handle&&Read<UP>(Read<UP>(p.evidence.before.actor+0x1B8))==p.evidence.before.data;
}
inline void TraceUltimate(const Evidence& e) noexcept {
 if(e.domain!=1||e.attack<700000130||e.attack>700000142)return;
 const auto decision=resolve_observer_policy::Decide(e);const UP player=LocalPlayer(),data=LocalData();
 if(!decision.eligible||decision.flags!=0||decision.player!=player||!data||Read<U8>(data+0xC7,255)!=3)return;
 if(ultimateReports.fetch_add(1)<48)Log("IRONEYE_CHARGED_NATIVE_ROUTE|attack=%u|relic_root=%d|triple_state=%d|poison_branch=%d",e.attack,Has(player,7034600)?1:0,Has(player,70961)?1:0,Has(player,7034601)?1:0);
}
inline void Complete(const Context& c,const Evidence& e,std::uint64_t at) noexcept {
 TraceUltimate(e);
 if(e.domain==1&&(e.attack==600000110||e.attack==MarkingAttack)&&c.armed&&markReports.fetch_add(1)<48)
  Log("IRONEYE_MARKING_ROUTE|attack=%u|native_poison=%d|acquired_permission=%d|equipped_permission=%d",e.attack,Has(c.player,InnateEffect)?1:0,Has(c.player,RelicEffect)?1:0,Has(c.player,RelicAlias)?1:0);
 if(e.attack!=MarkingAttack||e.domain!=1)return;
 const UP player=LocalPlayer(),data=LocalData(),node=BurstNode(e.after.actor);
 const U32 map=ReadRewardMap();const U8 hero=Read<U8>(data+0xC7,255);
 const bool acquired=Has(player,RelicEffect),alias=Has(player,RelicAlias),alive=Alive(player);
 const auto decision=resolve_observer_policy::Decide(e);
 const bool eligible=node&&Eligible(c,e,player,data,map,hero,alive,acquired||alias);
 AcquireSRWLockExclusive(&lock);Pending* slot=nullptr;
 for(auto& p:pending){
  if(p.evidence.before.actor==e.after.actor){slot=&p;break;}
  if(!slot&&(!p.node||at<p.at||at-p.at>1000))slot=&p;
 }
 if(slot)*slot=eligible?Pending{c,e,node,at}:Pending{};
 ReleaseSRWLockExclusive(&lock);
 if(reports.fetch_add(1)<96)Log("IRONEYE_POISON_NATIVE_ARMED|attack=%u|node=%p|eligible=%d|acquired_relic=%d|equipped_alias=%d|innate_poison=%d|captured_local=%d|player_stable=%d|data_stable=%d|map_stable=%d|hero=%u|alive=%d|settled_local=%d|wait_actual_native_hp_pulse=1",e.attack,reinterpret_cast<void*>(node),eligible?1:0,acquired?1:0,alias?1:0,Has(player,InnateEffect)?1:0,c.armed?1:0,c.player==player?1:0,c.data==data?1:0,c.map==map?1:0,hero,alive?1:0,decision.eligible&&decision.player==player&&decision.flags==0?1:0);
}
// This callsite is entered only for an actual native HP pulse, never for a
// preview getter, hit notification, or a substitute poison/HP condition.
inline void NativePulse(UP node,std::uint64_t now) noexcept {
 if(Read<U32>(node+8,~0u)!=BurstEffect)return;
 Pending selected{};
 AcquireSRWLockExclusive(&lock);
 for(auto& p:pending)if(p.node==node){selected=p;p={};break;}
 if(selected.node&&now>=selected.at&&now-selected.at<=1000){
  for(auto& q:emissions)if(!q.node){q=selected;break;}
 }
 ReleaseSRWLockExclusive(&lock);
 if(reports.fetch_add(1)<96)Log("IRONEYE_POISON_NATIVE_HP_PULSE|effect=%u|matched_local_mark=%d|native_damage_unchanged=1",BurstEffect,selected.node?1:0);
}
// 技艺雷击 (skill_proc::FixedHp) needs this same callsite. One patch only: this hook runs it in place of the bare native
// function. Two patches at 50BCCE meant the later one silently replaced the other, and 技艺雷击 kept its flat 114.
inline int __fastcall SkillProcPoint(UP node) {return skill_proc::FixedHp(reinterpret_cast<void*>(node));}
inline int __fastcall PointHook(UP node) {
 const int result=originalPoint(node);NativePulse(node,GetTickCount64());return result;
}
inline void Tick(UP player) noexcept {
 std::array<Pending,32> work{};
 AcquireSRWLockExclusive(&lock);work=emissions;emissions={};ReleaseSRWLockExclusive(&lock);
 const UP data=LocalData();const U32 map=ReadRewardMap();const auto now=GetTickCount64();
 RestoreInnateRoot(player,data,map,now);
 MigrateLegacy(player,data,map);
 RestoreSavedPermission(player,data,map,now);
 for(const auto& p:work)if(p.node){
  const bool fresh=now>=p.at&&now-p.at<=1500,owner=CurrentOwner(p,player,data,map);
  const bool emitted=fresh&&owner&&Emit(player);
  if(reports.fetch_add(1)<96)Log("IRONEYE_POISON_BOLTS_REQUESTED|actual_native_hp_pulse=1|fresh=%d|owner_stable=%d|owner_emitter=%d|three_spread_hover_homing=1",fresh?1:0,owner?1:0,emitted?1:0);
 }
}
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 constexpr U32 call=0x50BCCE;
 constexpr std::array<U8,12> context={0x48,0x8B,0xCE,0xE8,0x5D,0x44,0,0,0x66,0x0F,0x6E,0xF8};
 if(!ExactGuard(call-3,context.data(),context.size())){Log("IRONEYE_POISON_PULSE_DISABLED|native_hp_callsite_guard");return false;}
 constexpr std::array<U8,8> savedPointer={0x48,0x83,0xB9,0,7,0,0,0};
 constexpr std::array<U8,13> savedFilter={0x48,0x0F,0xBE,0x90,0x41,1,0,0,0x80,0xFA,0xFF,0x74,0x52};
 constexpr std::array<U8,8> savedCategory={31,0,0,0,50,0,0,0};
 if(!ExactGuard(0x20B595,savedPointer.data(),savedPointer.size())||!ExactGuard(0x20B608,savedFilter.data(),savedFilter.size())||!ExactGuard(0x2BE6E10,savedCategory.data(),savedCategory.size())){Log("IRONEYE_POISON_PULSE_DISABLED|native_saved_ability_layout_guard");return false;}
 originalPoint=Fn<PointFn>(0x510130);
 Code relay;relay.absolute(reinterpret_cast<UP>(&PointHook));memcpy(memory+0xDC00,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+call,context.data()+3,5,start+0xDC00);
 if(!patch.address)return false;patch.after[0]=0xE8;
 const auto shared=std::find_if(patches.begin(),patches.end(),[&](const Patch& p){return p.address==patch.address;});
 const bool chained=shared!=patches.end();
 if(chained){originalPoint=&SkillProcPoint;*shared=patch;}else patches.push_back(patch);
 Log("IRONEYE_POISON_PULSE_PREPARED|callsite=50BCCE|native_activation_and_pulse_gate_retained=1|skill_proc_chained=%d",chained?1:0);return true;
}
}
