#pragma once
#include <cmath>
// A private bullet slot binds the native Retaliate victim position at birth.
// Damage, poise and the original FIA area hit remain on the native bullet route.
namespace raider_rock {
constexpr U32 Effect=9489800,Attack=9489800,Count=64;
struct alignas(16) Position {float x{},y{},z{},w{};};
struct Actor {UP actor{},handle{},health{};int hp{};};
struct Slot {UP owner{},data{},target{},handle{};U32 map{};std::uint64_t born{},until{};bool fired{};};
struct Frame {UP packet{},module{},owner{};Actor victim{};U32 attack{},map{};std::uint64_t at{};};
std::array<Slot,Count> slots{};SRWLOCK lock=SRWLOCK_INIT;
thread_local std::array<Frame,16> frames{};
struct UltHit {UP packet{},module{},target{},handle{},health{};U32 attack{};int before{};};
thread_local std::array<UltHit,16> ultHits{};
std::atomic<unsigned> gateReports{},ultBirthReports{},ultHitReports{},waveReports{};
std::atomic<bool> enabled{};std::atomic<unsigned> reports{},hitReports{};
using CookieFn=void(__fastcall*)(UP);CookieFn originalCookie{};
using ActorFn=UP(__fastcall*)(UP);ActorFn originalActor{};
inline bool Retaliate(U32 a,U32 domain) noexcept{return domain==1&&(a==600000200||a==600000210||a==600000240||a==600000250);}
inline int Index(U32 a,U32 domain) noexcept{return domain==1&&a>=Attack&&a<Attack+Count*2?int((a-Attack)/2):-1;}
bool Valid(Position p) noexcept{return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::fabs(p.x)<1.e6f&&std::fabs(p.y)<1.e6f&&std::fabs(p.z)<1.e6f;}
Actor Victim(UP module) noexcept {
 Actor v;v.actor=Read<UP>(module+8);if(!v.actor||Read<UP>(v.actor)!=imageBase+0x2C18120)return {};
 v.handle=Read<UP>(v.actor+8);const UP registry=Read<UP>(v.actor+0x1B8);v.health=Read<UP>(registry);
 if(!v.handle||!v.health||Read<UP>(v.health)!=imageBase+0x2C10B88||Read<UP>(v.health+8)!=v.actor)return {};
 v.hp=Read<int>(v.health+0x140,-1);return v;
}
bool TargetStillExists(const Slot& s) noexcept{return s.target&&Read<UP>(s.target)==imageBase+0x2C18120&&Read<UP>(s.target+8)==s.handle;}
// PlayerGameData native enum is one-based: Duchess=4, Raider=5, Scholar=9.
inline bool NativeRaiderHero(U8 hero) noexcept{return hero==5;}
bool Raider(UP p) noexcept{return p&&p==LocalPlayer()&&LocalData()&&NativeRaiderHero(Read<U8>(LocalData()+0xC7));}
bool Alive(UP p) noexcept {const UP r=Read<UP>(p+0x1B8),h=Read<UP>(r);return p&&h&&Read<int>(h+0x140)<=Read<int>(h+0x144)&&Read<int>(h+0x140)>0;}
inline bool Accept(const Slot& s,UP owner,UP data,UP target,UP handle,U32 map,std::uint64_t now,bool eligible) noexcept {
 return eligible&&s.fired&&s.owner==owner&&s.data==data&&s.target==target&&s.handle==handle&&s.map==map&&now>=s.born&&now<s.until;
}
bool Has(UP actor,int effect) noexcept {
 __try{return Fn<bool(__fastcall*)(void*,int)>(0x3D2100)(reinterpret_cast<void*>(actor),effect);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
Actor AnyVictim(UP module) noexcept {
 Actor v;v.actor=Read<UP>(module+8);const UP vt=Read<UP>(v.actor);
 if(!v.actor||(vt!=imageBase+0x2C18120&&vt!=imageBase+0x2C307F8))return {};
 v.handle=Read<UP>(v.actor+8);v.health=Read<UP>(Read<UP>(v.actor+0x1B8));
 if(!v.handle||!v.health||Read<UP>(v.health)!=imageBase+0x2C10B88||Read<UP>(v.health+8)!=v.actor)return {};
 v.hp=Read<int>(v.health+0x140,-1);return v;
}
void ObserveUltEnter(UP module,UP owner,UP packet,U32 attack,U32 domain) noexcept {
 if(domain!=1||(attack!=9489781&&attack!=9489702)||owner!=LocalPlayer()||!Raider(owner))return;
 const auto v=AnyVictim(module);if(!v.actor)return;
 for(auto& f:ultHits)if(!f.packet){f={packet,module,v.actor,v.handle,v.health,attack,v.hp};break;}
}
void ObserveUltLeave(UP module,UP packet) noexcept {
 for(auto& f:ultHits)if(f.packet==packet&&f.module==module){const auto x=f;f={};
  if(Read<UP>(x.target+8)!=x.handle)return;
  const int after=Read<int>(x.health+0x140,-1);
  if(ultHitReports.fetch_add(1)<80)Log("RAIDER_ULT_SETTLED|attack=%u|target=%p|self=%d|hp_before=%d|hp_after=%d|heal_effect=%d|conditional_self_effect=%d|observation_only",x.attack,reinterpret_cast<void*>(x.target),x.target==LocalPlayer()?1:0,x.before,after,Has(x.target,9489702)?1:0,Has(x.target,9489703)?1:0);
  return;
 }
}
UP __fastcall Before(UP module,UP owner,UP packet) noexcept {
 const UP actor=originalActor(module);
 const U32 attack=Read<U32>(packet+0x40),domain=Read<U32>(packet+0x44,~0u);
 ObserveUltEnter(module,owner,packet,attack,domain);
 if(Retaliate(attack,domain)&&gateReports.fetch_add(1)<32)Log("RAIDER_ROCK_GATE|attack=%u|domain=%u|native_hero=%u|local_owner=%d|alive=%d|enabled=%d",attack,domain,unsigned(Read<U8>(LocalData()+0xC7,255)),owner==LocalPlayer()?1:0,Alive(owner)?1:0,enabled.load()?1:0);
 if(!enabled.load()||!Retaliate(attack,domain)||!Raider(owner)||!Alive(owner))return actor;
 const Actor v=Victim(module);if(hitReports.fetch_add(1)<40)Log("RAIDER_ROCK_MATCH|attack=%u|domain=%u|owner=%p|victim=%p|hp=%d",attack,domain,reinterpret_cast<void*>(owner),reinterpret_cast<void*>(v.actor),v.hp);if(!v.actor||v.actor==owner||v.hp<=0)return actor;
 const auto now=GetTickCount64();Frame* f=nullptr;
 for(auto& x:frames)if(!x.packet||now-x.at>1000){f=&x;break;}
 if(f)*f=Frame{packet,module,owner,v,attack,ReadRewardMap(),now};
 return actor;
}
void Leave(UP module,UP owner,UP packet) noexcept {
 ObserveUltLeave(module,packet);
 Frame f;bool found=false;for(auto& x:frames)if(x.packet==packet&&x.module==module&&x.owner==owner){f=x;x={};found=true;break;}
 if(!found||!enabled.load()||!Raider(owner)||!Alive(owner)||f.map!=ReadRewardMap()||Read<UP>(f.victim.actor+8)!=f.victim.handle)return;
 const auto now=GetTickCount64();const int after=Read<int>(f.victim.health+0x140,-1);if(now<f.at||now-f.at>250||after<0||after>=f.victim.hp)return;
 AcquireSRWLockExclusive(&lock);
 // Duplicate settlement notifications for one native hit do not multiply rocks.
 for(const auto& s:slots)if(s.owner==owner&&s.target==f.victim.actor&&s.handle==f.victim.handle&&now>=s.born&&now-s.born<80){ReleaseSRWLockExclusive(&lock);return;}
 for(auto& s:slots)if(s.until<=now){s=Slot{owner,LocalData(),f.victim.actor,f.victim.handle,f.map,now,now+3000,false};ReleaseSRWLockExclusive(&lock);if(hitReports.load()<80)Log("RAIDER_ROCK_HIT|attack=%u|domain=1|hp_before=%d|hp_after=%d|queued=1",f.attack,f.victim.hp,after);return;}
 ReleaseSRWLockExclusive(&lock);Log("RAIDER_ROCK_QUEUE_FULL|64_live_receivers|no_unbound_fallback");
}
void __fastcall ExitCookie(UP cookie,UP module,UP packet,UP owner) noexcept {Leave(module,owner,packet);originalCookie(cookie);}
bool PositionOf(UP actor,Position& p) noexcept {
 __try {Fn<void*(__fastcall*)(void*,Position*)>(0x3D0E60)(reinterpret_cast<void*>(actor),&p);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return Valid(p);
}
UP BulletParam(UP b) noexcept {
 const int index=Read<int>(b+0x90,-1);const UP states=Read<UP>(b+0x88);if(!states||index<0||index>4)return 0;
 const int phase=Read<int>(states+UP(index)*4);const UP offset=phase==1?0x598:phase==2?0x5C8:phase==3?0x5F8:0;
 return offset?Read<UP>(b+offset):0;
}

#include "RaiderV10Observations.h"

// Real totem roots and actual half-second pulses are observed before native FX.
// No region-only timer can invent a pulse, and no HP/FP memory is written.
struct TopPoint {float x,z;};
constexpr std::array<TopPoint,15> TopHull={{{-2.477353600f,0.660881900f},{-2.369351000f,-0.831736400f},{-2.200302600f,-1.027918100f},{-0.507549900f,-1.943764800f},{0.000000119f,-2.194695000f},{2.225052800f,-1.611628800f},{2.324129600f,-1.534835100f},{2.369351400f,-0.831736400f},{2.399947200f,-0.085809946f},{2.428394300f,0.662843350f},{2.346353000f,1.467566100f},{2.318538700f,1.650364000f},{0.000000119f,2.194690700f},{-2.295196000f,1.831464900f},{-2.369578400f,1.703246500f}}};
constexpr float TopHeight=5.041268f,TopTolerance=0.45f;
constexpr int TopMarker=9489961,PulseMarker=9489962;
struct Totem {UP body{},vtable{},data{};U32 map{},reservedHead{};Position origin{},rotation{};std::uint64_t born{},until{},pulseUntil{},serial{},consumed{},reservedTail{},recoveryAt{};};
std::array<Totem,16> totems{};SRWLOCK totemLock=SRWLOCK_INIT;
UP totemLocalActor{},totemData{};U32 totemMap{};std::uint64_t nextTopSample{};
std::atomic<unsigned> totemReports{},topReports{},displayReports{};std::atomic<bool> freshImpactDisplay{};
bool TopFootprint(float x,float z) noexcept {
 for(std::size_t i=0;i<TopHull.size();++i){const auto a=TopHull[i],b=TopHull[(i+1)%TopHull.size()];
  if((b.x-a.x)*(z-a.z)-(b.z-a.z)*(x-a.x)<-0.04f)return false;
 }return true;
}
bool OnTop(const Totem& t,Position feet) noexcept {
 if(!Valid(feet)||!Valid(t.origin)||std::fabs(feet.y-t.origin.y-TopHeight)>TopTolerance)return false;
 const float dx=feet.x-t.origin.x,dz=feet.z-t.origin.z;
 const auto q=t.rotation;const float norm=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
 if(!std::isfinite(norm)||norm<0.8f||norm>1.2f)return false;
 const float sine=2.f*(q.w*q.y+q.x*q.z),cosine=1.f-2.f*(q.y*q.y+q.z*q.z);
 return TopFootprint(cosine*dx-sine*dz,sine*dx+cosine*dz);
}
bool TotemAlive(const Totem& t,std::uint64_t now,U32 map,UP data) noexcept {
 if(!t.body||t.map!=map||t.data!=data||now<t.born||now>=t.until||Read<UP>(t.body)!=t.vtable)return false;
 return Read<U32>(BulletParam(t.body),~0u)==9489780;
}
void ObserveTotem(UP body,int fx) noexcept {
 const U32 attack=Read<U32>(BulletParam(body),~0u);
 if(attack!=9489780&&!(attack==9489781&&fx==9489950))return;
 const auto now=GetTickCount64();Position p{},q{};
 memcpy(&p,reinterpret_cast<const void*>(body+0x10),sizeof(p));memcpy(&q,reinterpret_cast<const void*>(body+0x20),sizeof(q));
 if(!Valid(p))return;const UP data=LocalData();const U32 map=ReadRewardMap();if(!data||!LocalPlayer())return;
 AcquireSRWLockExclusive(&totemLock);
 if(attack==9489780){
  float life=Read<float>(BulletParam(body)+0x10);if(!std::isfinite(life)||life<1.f||life>31.f){ReleaseSRWLockExclusive(&totemLock);return;}
  Totem* selected=nullptr;for(auto& t:totems)if(t.body==body&&t.data==data&&t.map==map){selected=&t;break;}
  if(!selected)for(auto& t:totems)if(!TotemAlive(t,now,map,data)){selected=&t;break;}
  if(selected)*selected={body,Read<UP>(body),data,map,0,p,q,now,now+static_cast<std::uint64_t>(life*1000.f),0,0,0,0};
  if(totemReports.fetch_add(1)<40)Log("RAIDER_REAL_TOTEM_ROOT|position=%.3f,%.3f,%.3f|native_life=%.3f|top_model_height=5.041268|slot=%d|separate_recovery_period_ms=1000",double(p.x),double(p.y),double(p.z),double(life),selected?1:0);
 }else{
  Totem* selected=nullptr;float nearest=0.25f;
  for(auto& t:totems)if(TotemAlive(t,now,map,data)){const float dx=p.x-t.origin.x,dy=p.y-t.origin.y,dz=p.z-t.origin.z,dist=dx*dx+dy*dy+dz*dz;if(dist<nearest){nearest=dist;selected=&t;}}
  std::uint64_t interval=0,serial=0,age=0;
  if(selected){interval=selected->reservedTail?now-selected->reservedTail:0;selected->reservedTail=now;selected->pulseUntil=now+200;serial=++selected->serial;age=now-selected->born;}
  if(totemReports.fetch_add(1)<2048)Log("RAIDER_REAL_TOTEM_PULSE|root_match=%d|root=%p|serial=%llu|interval_ms=%llu|age_ms=%llu|configured_period_ms=2000|position=%.3f,%.3f,%.3f|native_enemy_damage_driver_only",selected?1:0,reinterpret_cast<void*>(selected?selected->body:0),static_cast<unsigned long long>(serial),static_cast<unsigned long long>(interval),static_cast<unsigned long long>(age),double(p.x),double(p.y),double(p.z));
 }
 ReleaseSRWLockExclusive(&totemLock);
}
bool ApplyTopMarker(UP player,int id) noexcept {
 __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),id,false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Real-root lifetime slots, NOT damage-bullet notifications. A missed slot is
// never banked, and stepping off/back on cannot regenerate a consumed slot.
bool RecoveryDue(std::uint64_t born,std::uint64_t until,std::uint64_t now,std::uint64_t& seen,bool onTop) noexcept {
 if(now<born||now>=until)return false;
 const auto slot=(now-born)/1000+1;if(slot<=seen)return false;seen=slot;
 return onTop&&(now-born)%1000<=200;
}
void TopTick(UP player) noexcept {
 if(!installed.load())return;const auto now=GetTickCount64();const UP data=LocalData();const U32 map=ReadRewardMap();
 if(player!=totemLocalActor||data!=totemData||map!=totemMap||!Alive(player)){
  AcquireSRWLockExclusive(&totemLock);totems={};ReleaseSRWLockExclusive(&totemLock);
  totemLocalActor=player;totemData=data;totemMap=map;nextTopSample=0;return;
 }
 if(now<nextTopSample)return;nextTopSample=now+25;Position feet{};if(!PositionOf(player,feet))return;
 bool inside=false,pulse=false;
 AcquireSRWLockExclusive(&totemLock);
 for(auto& t:totems){if(!TotemAlive(t,now,map,data)){t={};continue;}
  const bool onTop=OnTop(t,feet);inside=inside||onTop;const auto previousSlot=t.consumed;
  const bool due=RecoveryDue(t.born,t.until,now,t.consumed,onTop);
  if(t.consumed!=previousSlot&&topReports.load()<1024)
   Log("RAIDER_TOP_GATE|root=%p|slot=%llu|inside=%d|feet=%.3f,%.3f,%.3f|expected_top_y=%.3f|recovery_due=%d|damage_notifications_do_not_heal",reinterpret_cast<void*>(t.body),static_cast<unsigned long long>(t.consumed),onTop?1:0,double(feet.x),double(feet.y),double(feet.z),double(t.origin.y+TopHeight),due?1:0);
  if(due){
   const auto interval=t.recoveryAt?now-t.recoveryAt:0;t.recoveryAt=now;pulse=true;
   if(topReports.fetch_add(1)<1024)Log("RAIDER_RECOVERY_TICK|root=%p|slot=%llu|age_ms=%llu|interval_ms=%llu|recovery_period_ms=1000|damage_period_ms=2000|hp_percent=5|fp_percent=7.5|real_root_required=1",reinterpret_cast<void*>(t.body),static_cast<unsigned long long>(t.consumed),static_cast<unsigned long long>(now-t.born),static_cast<unsigned long long>(interval));
  }
 }
 ReleaseSRWLockExclusive(&totemLock);
 if(inside)(void)ApplyTopMarker(player,TopMarker);
 if(pulse){(void)ApplyTopMarker(player,PulseMarker);Log("RAIDER_TOP_PULSE_DELIVERED|real_root_recovery_slot=1|grounded_check_owned_by_HKS_env|benefit9489702|visual9489703|independent_from_damage=1");}
}
#ifdef NATIVE_SELFTEST
int RecoveryScheduleFixtures(){
 for(std::uint64_t duration:{20000ull,30000ull}){
  std::uint64_t seen=0;unsigned applied=0;
  for(std::uint64_t tick=100;tick<100+duration;tick+=16){if(RecoveryDue(100,100+duration,tick,seen,true))++applied;}
  if(applied!=duration/1000||RecoveryDue(100,100+duration,100+duration,seen,true))return 190;
 }
 std::uint64_t seen=0;
 if(RecoveryDue(100,20100,100,seen,false)||RecoveryDue(100,20100,150,seen,true))return 191;
 if(!RecoveryDue(100,20100,1100,seen,true)||RecoveryDue(100,20100,1116,seen,true))return 192;
 // A long update stall neither catches up old slots nor creates free healing.
 if(RecoveryDue(100,20100,4600,seen,true)||!RecoveryDue(100,20100,5100,seen,true))return 193;
 if(RecoveryDue(100,20100,90,seen,true)||RecoveryDue(100,20100,21100,seen,true))return 194;
 puts("RAIDER_RECOVERY_1S_SELFTEST_PASS|20_and_30_real_root_slots|damage_driver_independent|no_reentry_farming|missed_slots_not_banked|expiry_and_clock_rejected|not_gameplay");return 0;
}
#endif
void AfterFlight(UP body,int fx) noexcept {
 const U32 attack=Read<U32>(BulletParam(body),~0u);
 if((attack==9489932||attack==9489935)&&displayReports.fetch_add(1)<96)
  Log("RAIDER_STOMP_NATIVE_DISPLAY_RESULT|attack=%u|fx=%d|skip_byte=%u|native_handle=%p|display_attempt_complete|private_models93000_93001_93002|observation_not_visual_acceptance",attack,fx,unsigned(Read<U8>(body+0x20C)),reinterpret_cast<void*>(Read<UP>(body+0x68)));
}

bool Birth(UP body,int fx) noexcept {
 ObserveTotem(body,fx);

 const UP waveParam=BulletParam(body);const U32 waveAttack=Read<U32>(waveParam,~0u);
 // Scholar successful-use logging is owned by the native item route callback.
 // 34ADD8..34ADE5 proves that +20C selects an inherited FX handle instead
 // of creating the requested FX. Our final impacts need their own fresh
 // rock FX after a silent carrier/probe; public and parent bullets are untouched.
 if(freshImpactDisplay.load()&&((waveAttack==9489932&&fx==9489954)||(waveAttack==9489935&&fx==9489953))){
  const U8 inherited=Read<U8>(body+0x20C);*reinterpret_cast<U8*>(body+0x20C)=0;
  if(displayReports.load()<96)Log("RAIDER_STOMP_FRESH_DISPLAY|attack=%u|fx=%d|inherited_before=%u|requested_fresh_native_handle=1|private_ground_impact_only",waveAttack,fx,unsigned(inherited));
 }

 if((waveAttack>=9489930&&waveAttack<=9489932)||(waveAttack>=9489933&&waveAttack<=9489935)){
  ObserveLocalRock(body,waveAttack);
  if(waveReports.fetch_add(1)<4096){
   Position p{};memcpy(&p,reinterpret_cast<const void*>(body+0x10),3*sizeof(float));
   Log("RAIDER_STOMP_BULLET_BIRTH|attack=%u|fx=%d|position=%.3f,%.3f,%.3f|phase=%s|native_damage_only|observation_only",waveAttack,fx,double(p.x),double(p.y),double(p.z),(waveAttack==9489932||waveAttack==9489935)?"ground_impact":"carrier_or_projection");
  }
  return true;
 }

 if(fx==9489950||fx==9489951){
  const UP param=BulletParam(body);const U32 attack=Read<U32>(param,~0u);
  if((attack==9489781||attack==9489702)&&ultBirthReports.fetch_add(1)<80){
   const UP owner=LocalPlayer();Position p{};memcpy(&p,reinterpret_cast<const void*>(body+0x10),3*sizeof(float));
   const auto v=AnyVictim(Read<UP>(Read<UP>(owner+0x1B8))+0); // Health module has the same native owner pointer.
   Log("RAIDER_ULT_BIRTH|attack=%u|fx=%d|position=%.3f,%.3f,%.3f|local_hp=%d|max_hp=%d|heal_effect=%d|conditional_self_effect=%d|pulse_observation_only",attack,fx,double(p.x),double(p.y),double(p.z),v.hp,Read<int>(v.health+0x144,-1),Has(owner,9489702)?1:0,Has(owner,9489703)?1:0);
  }
  return true;
 }
 if(fx!=530213&&fx!=450082)return true;const UP param=BulletParam(body);if(!param)return true;
 const int i=Index(Read<U32>(param),1);if(i<0)return true;
 Slot s;AcquireSRWLockShared(&lock);s=slots[i];ReleaseSRWLockShared(&lock);Position p;
 if(!Accept(s,LocalPlayer(),LocalData(),s.target,s.handle,ReadRewardMap(),GetTickCount64(),enabled.load()&&Raider(LocalPlayer())&&Alive(LocalPlayer()))||!TargetStillExists(s)||!PositionOf(s.target,p)){
  *reinterpret_cast<float*>(body+0x2D4)=0;return false;
 }
 memcpy(reinterpret_cast<void*>(body+0x10),&p,3*sizeof(float));
 if(reports.fetch_add(1)<40)Log("RAIDER_ROCK_BIRTH|slot=%d|target=%p|position=%.3f,%.3f,%.3f|native_damage80_160|original_area_damage",i,reinterpret_cast<void*>(s.target),double(p.x),double(p.y),double(p.z));
 return true;
}

// The private TAE supplies one contact marker. It never observes enemy hits.
// Classify with the original enhancement effect BEFORE the normal HKS consumes it.
struct ContactState {UP owner{},data{};U32 map{};bool latched{};};
ContactState contact{};std::atomic<unsigned> contactReports{};
std::atomic<bool> contactEnabled{true};
constexpr int ContactMarker=9489932,HalfEmitter=9489931,FullEmitter=9489930;
int ConsumeContact(ContactState& state,UP owner,UP data,U32 map,bool eligible,bool marker,bool enhanced) noexcept {
 if(!eligible){state={};return 0;}
 if(state.owner!=owner||state.data!=data||state.map!=map){state={owner,data,map,marker};return 0;}
 if(!marker){state.latched=false;return 0;}
 if(state.latched)return 0;
 state.latched=true;return enhanced?FullEmitter:HalfEmitter;
}
void ContactTick(UP player) noexcept {
 if(!installed.load()||!contactEnabled.load())return;
 const bool eligible=Raider(player)&&Alive(player);
 const bool marker=eligible&&Has(player,ContactMarker);
 const bool enhanced=marker&&Has(player,704011);
 const int emitter=ConsumeContact(contact,player,LocalData(),ReadRewardMap(),eligible,marker,enhanced);
 if(!emitter)return;
 __try{
  Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),emitter,false);
  if(contactReports.fetch_add(1)<64)Log("RAIDER_STOMP_CONTACT|marker=%d|enhanced=%d|emitter=%d|native_one_shot|original704011_at_contact|no_hit_listener|no_HP_writes",ContactMarker,enhanced?1:0,emitter);
 }__except(EXCEPTION_EXECUTE_HANDLER){contactEnabled=false;Log("RAIDER_STOMP_EMIT_EXCEPTION|only_contact_emitter_disabled|other_core_preserved");}
}
void Tick(UP player) noexcept {
 V10ObserveTick(player);
 TopTick(player);
 ContactTick(player);
 if(!enabled.load()||!installed.load())return;const auto now=GetTickCount64();const UP data=LocalData();const U32 map=ReadRewardMap();
 std::array<bool,Count> fire{};
 AcquireSRWLockExclusive(&lock);
 for(unsigned i=0;i<Count;++i){auto& s=slots[i];
  if(s.owner!=player||s.data!=data||s.map!=map||now>=s.until||!Raider(player)||!Alive(player)||!TargetStillExists(s)){s={};continue;}
  if(s.until&&!s.fired){s.fired=true;s.until=now+3000;fire[i]=true;}
 }
 ReleaseSRWLockExclusive(&lock);
 for(unsigned i=0;i<Count;++i)if(fire[i]){
  __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),int(Effect+i),false);}
  __except(EXCEPTION_EXECUTE_HANDLER){enabled=false;Log("RAIDER_ROCK_APPLY_EXCEPTION|no_unbound_fallback");}
 }
}
Code EntryRelay(UP function){Code c;c.bytes({0x4C,0x89,0xEA,0x49,0x89,0xF8});c.absolute(function);return c;}
Code ExitRelay(UP function){Code c;c.bytes({0x48,0x89,0xF2,0x49,0x89,0xF8,0x4D,0x89,0xE9});c.absolute(function);return c;}
// A private TAE foot-contact event triggers the stomp independently of hit follow-ups.
// No extra enemy-hit entry/exit hooks or target slots are active in this mode.
bool Prepare(U8*,UP,std::vector<Patch>&){
 {constexpr std::array<U8,13> inheritedBranch={0x44,0x38,0x89,0x0C,0x02,0,0,0x0F,0x85,0xFB,0x02,0,0};bool guarded=false;
  __try{guarded=imageBase&&ExactGuard(0x34ADD8,inheritedBranch.data(),inheritedBranch.size());}__except(EXCEPTION_EXECUTE_HANDLER){}
  freshImpactDisplay=guarded;Log("RAIDER_STOMP_FRESH_DISPLAY_GUARD|ready=%d|exact_native_inherited_handle_branch|only_two_private_final_impacts",guarded?1:0);}

 enabled=false;slots={};frames={};ultHits={};originalActor=nullptr;originalCookie=nullptr;
 Log("RAIDER_STOMP_MODE_READY|private_TAE_foot_contact|legacy_enemy_hit_hooks_disabled|legacy_slots_cleared|no_HP_writes");
 return true;
}

#ifdef NATIVE_SELFTEST
UP gotModule{},gotOwner{},gotPacket{},gotCookie{};
UP __fastcall FakeBefore(UP m,UP o,UP p){gotModule=m;gotOwner=o;gotPacket=p;return 123;}
void __fastcall FakeExit(UP c,UP m,UP p,UP o){gotCookie=c;gotModule=m;gotOwner=o;gotPacket=p;}
UP __fastcall ModuleActor(UP module){return Read<UP>(module+8);}
int ProductionReceiverFixture(){
 const UP savedBase=imageBase;const auto savedActor=originalActor;const bool savedEnabled=enabled.load();
 auto image=static_cast<U8*>(VirtualAlloc(nullptr,0x3C20000,MEM_RESERVE,PAGE_READWRITE));if(!image)return 127;
 struct Restore {U8* image;UP base;ActorFn actor;bool active;~Restore(){imageBase=base;originalActor=actor;enabled=active;frames={};slots={};VirtualFree(image,0,MEM_RELEASE);}} restore{image,savedBase,savedActor,savedEnabled};
 if(!VirtualAlloc(image+0x3C07000,0x9000,MEM_COMMIT,PAGE_READWRITE))return 128;
 // A real executable map accessor avoids testing through an unmapped CFG target.
 auto mapPage=VirtualAlloc(image+0x1FE000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!mapPage)return 138;
 const U8 mapCode[]={0xC7,0x01,0x44,0x33,0x22,0x11,0xC3};memcpy(image+0x1FE1D0,mapCode,sizeof(mapCode));
 DWORD mapOld{};if(!VirtualProtect(mapPage,0x1000,PAGE_EXECUTE_READ,&mapOld))return 139;FlushInstructionCache(GetCurrentProcess(),mapPage,0x1000);
 imageBase=reinterpret_cast<UP>(image);originalActor=&ModuleActor;enabled=true;frames={};slots={};
 std::array<U8,0x17500> world{};std::array<U8,0x20> manager{},registry{},module{},chrModel{};std::array<U8,0x80> victimRegistry{};std::array<U8,0x90> transform{};
 std::array<U8,0x600> owner{},victim{};std::array<U8,0x200> pgd{},health{},victimHealth{};std::array<U8,0x300> packet{};
 const auto addr=[](auto& x){return reinterpret_cast<UP>(x.data());};
 const auto put=[](UP a,auto value){memcpy(reinterpret_cast<void*>(a),&value,sizeof(value));};
 put(imageBase+0x3C0F0A8,addr(world));put(addr(world)+0x174E8,addr(owner));
 put(imageBase+0x3C078D0,addr(manager));put(addr(manager)+8,addr(pgd));
 put(addr(owner)+0x1B8,addr(registry));put(addr(registry),addr(health));put(addr(health)+0x140,100);put(addr(health)+0x144,200);
 put(addr(victim),imageBase+0x2C18120);put(addr(victim)+8,UP{77});put(addr(victim)+0x1B8,addr(victimRegistry));put(addr(victimRegistry),addr(victimHealth));
 put(addr(victimHealth),imageBase+0x2C10B88);put(addr(victimHealth)+8,addr(victim));put(addr(victimHealth)+0x140,1000);put(addr(victimHealth)+0x144,2000);put(addr(module)+8,addr(victim));
 put(addr(packet)+0x40,U32{600000200});put(addr(packet)+0x44,U32{1});pgd[0xC7]=4;
 if(Raider(addr(owner)))return 129;Before(addr(module),addr(owner),addr(packet));
 if(std::any_of(frames.begin(),frames.end(),[](const auto& f){return f.packet!=0;}))return 130;
 pgd[0xC7]=5;if(!Raider(addr(owner)))return 131;
 for(U32 attack:{600000200u,600000210u,600000240u,600000250u}){
  frames={};slots={};put(addr(victimHealth)+0x140,1000);put(addr(packet)+0x40,attack);
  if(Before(addr(module),addr(owner),addr(packet))!=addr(victim))return 132;
  if(frames[0].victim.actor!=addr(victim)||frames[0].victim.hp!=1000||frames[0].attack!=attack)return 133;
  put(addr(victimHealth)+0x140,900);Leave(addr(module),addr(owner),addr(packet));
  if(slots[0].owner!=addr(owner)||slots[0].target!=addr(victim)||slots[0].data!=addr(pgd)||slots[0].fired)return 134;
  // A repeated notification cannot spawn a second slot for the same hit.
  Leave(addr(module),addr(owner),addr(packet));if(slots[1].until)return 135;
 }
 frames={};slots={};put(addr(victimHealth)+0x140,1000);Before(addr(module),addr(owner),addr(packet));Leave(addr(module),addr(owner),addr(packet));if(slots[0].until)return 136;
 frames={};slots={};Before(addr(module),addr(owner),addr(packet));put(addr(victimHealth)+0x140,900);put(addr(victim)+8,UP{78});Leave(addr(module),addr(owner),addr(packet));if(slots[0].until)return 137;

 // Replay the same three exact executable getter blocks, including the aligned movaps store.
 {auto page=VirtualAlloc(image+0x3d0000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!page)return 140;const U8 code[]={0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0x49,0x60,0x48,0x8B,0xDA,0xE8,0xDE,0xAE,0xFC,0xFF,0x48,0x8B,0xC3,0x48,0x83,0xC4,0x20,0x5B,0xC3};memcpy(image+0x3d0e60,code,sizeof(code));DWORD old{};if(!VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&old))return 141;FlushInstructionCache(GetCurrentProcess(),page,0x1000);}
 {auto page=VirtualAlloc(image+0x39b000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!page)return 140;const U8 code[]={0x40,0x53,0x48,0x83,0xEC,0x20,0x48,0x8B,0x41,0x10,0x48,0x8B,0xDA,0x48,0x8B,0x88,0xB8,0x01,0x00,0x00,0x48,0x8B,0x49,0x68,0xE8,0x03,0xA7,0x0C,0x00,0x48,0x8B,0xC3,0x48,0x83,0xC4,0x20,0x5B,0xC3};memcpy(image+0x39bd50,code,sizeof(code));DWORD old{};if(!VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&old))return 141;FlushInstructionCache(GetCurrentProcess(),page,0x1000);}
 {auto page=VirtualAlloc(image+0x466000,0x1000,MEM_COMMIT,PAGE_READWRITE);if(!page)return 140;const U8 code[]={0x0F,0x10,0x41,0x70,0x48,0x8B,0xC2,0x0F,0x29,0x02,0xC3};memcpy(image+0x466470,code,sizeof(code));DWORD old{};if(!VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&old))return 141;FlushInstructionCache(GetCurrentProcess(),page,0x1000);}

 put(addr(victim)+8,UP{77});put(addr(victim)+0x60,addr(chrModel));put(addr(chrModel)+0x10,addr(victim));put(addr(victimRegistry)+0x68,addr(transform));
 const Position targetPosition{12.25F,-1.5F,3.75F,1.F};memcpy(transform.data()+0x70,&targetPosition,sizeof(targetPosition));
 slots={};const auto now=GetTickCount64();slots[0]={addr(owner),addr(pgd),addr(victim),77,ReadRewardMap(),now,now+3000,true};
 std::array<U8,0x620> bullet{};int phase=1;U32 attack=Attack;put(addr(bullet)+0x88,reinterpret_cast<UP>(&phase));put(addr(bullet)+0x90,0);put(addr(bullet)+0x598,reinterpret_cast<UP>(&attack));
 if(!Birth(addr(bullet),530213))return 142;
 Position placed{};memcpy(&placed,bullet.data()+0x10,3*sizeof(float));if(placed.x!=targetPosition.x||placed.y!=targetPosition.y||placed.z!=targetPosition.z)return 143;
 slots[0].until=now;if(Birth(addr(bullet),450082)||Read<float>(addr(bullet)+0x2D4)!=0)return 144;

 return 0;
}
int Fixtures(){
 {Totem t{};t.origin={10.f,20.f,30.f,1.f};t.rotation={0,0,0,1};
  if(!OnTop(t,{10.f,25.041268f,30.f,1.f}))return 162;
  if(OnTop(t,{10.f,20.f,30.f,1.f})||OnTop(t,{15.f,25.041268f,30.f,1.f})||OnTop(t,{10.f,26.5f,30.f,1.f})||OnTop(t,{10.f,22.f,30.f,1.f}))return 163;
  t.rotation={0.f,0.70710678f,0.f,0.70710678f};if(!OnTop(t,{10.f,25.041268f,30.f,1.f}))return 164;
  t.rotation={0,0,0,0};if(OnTop(t,{10.f,25.041268f,30.f,1.f}))return 165;
  puts("RAIDER_TOP_RECOVERY_SELFTEST_PASS|native_model_top_hull_height|side_below_above_rejected|rotation_validated|actual_root_pulse_required|HKS_owns_grounded_and_leave_cleanup|not_gameplay");}

 {ContactState state{};
  if(ConsumeContact(state,1,2,3,true,false,false))return 152;
  if(ConsumeContact(state,1,2,3,true,true,false)!=HalfEmitter)return 153;
  if(ConsumeContact(state,1,2,3,true,true,true))return 154;
  if(ConsumeContact(state,1,2,3,true,false,true))return 155;
  if(ConsumeContact(state,1,2,3,true,true,true)!=FullEmitter)return 156;
  if(ConsumeContact(state,1,2,4,true,true,true))return 157;
  if(ConsumeContact(state,1,2,4,false,true,true)||state.owner)return 158;
  if(ConsumeContact(state,4,5,6,true,true,true))return 159;
  if(ConsumeContact(state,4,5,6,true,false,true))return 160;
  if(ConsumeContact(state,4,5,6,true,true,true)!=FullEmitter)return 161;
  puts("RAIDER_STOMP_CONTACT_SELFTEST_PASS|normal_half|enhanced_full|held_marker_dedup|release_rearm|map_owner_death_reset|no_enemy_hit_hooks");}

 {std::vector<Patch> noHitHooks;enabled=true;slots[0].until=GetTickCount64()+3000;
  if(!Prepare(nullptr,0,noHitHooks)||enabled.load()||!noHitHooks.empty()||slots[0].until)return 151;
  puts("RAIDER_STOMP_MODE_SELFTEST_PASS|no_enemy_hit_hooks|no_live_rock_slots|private_TAE_consumer_only|observational_ground_impacts");}

 if(const int receiver=ProductionReceiverFixture())return receiver;
 Slot s{1,2,3,4,5,100,3100,true};
 if(!Accept(s,1,2,3,4,5,101,true)||Accept(s,1,2,6,4,5,101,true)||Accept(s,1,2,3,9,5,101,true)||Accept(s,1,2,3,4,6,101,true)||Accept(s,7,2,3,4,5,101,true)||Accept(s,1,2,3,4,5,3100,true)||Accept(s,1,2,3,4,5,101,false))return 120;
 if(!Retaliate(600000200,1)||!Retaliate(600000210,1)||!Retaliate(600000240,1)||!Retaliate(600000250,1)||Retaliate(600000200,0)||Retaliate(600000220,1)||Retaliate(Attack,1)||Index(Attack+127,1)!=63||Index(Attack+128,1)>=0)return 121;
 auto mem=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!mem)return 122;const UP base=reinterpret_cast<UP>(mem);
 auto entry=EntryRelay(reinterpret_cast<UP>(&FakeBefore));memcpy(mem+0x100,entry.b.data(),entry.b.size());
 // Calls with R13=attacker and RDI=hit packet, exactly as the native routine.
 Code ew;ew.bytes({0x57,0x41,0x55,0x48,0x83,0xEC,0x28,0x49,0x89,0xD5,0x4C,0x89,0xC7,0x48,0xB8});ew.u64(base+0x100);ew.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x28,0x41,0x5D,0x5F,0xC3});memcpy(mem,ew.b.data(),ew.b.size());
 auto exit=ExitRelay(reinterpret_cast<UP>(&FakeExit));memcpy(mem+0x700,exit.b.data(),exit.b.size());
 Code xw;xw.bytes({0x56,0x57,0x41,0x55,0x48,0x83,0xEC,0x20,0x48,0x89,0xD6,0x4C,0x89,0xC7,0x4D,0x89,0xCD,0x48,0xB8});xw.u64(base+0x700);xw.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x20,0x41,0x5D,0x5F,0x5E,0xC3});memcpy(mem+0x600,xw.b.data(),xw.b.size());
 DWORD old{};if(!VirtualProtect(mem,0x1000,PAGE_EXECUTE_READ,&old))return 123;FlushInstructionCache(GetCurrentProcess(),mem,0x1000);
 using EntryTest=UP(__fastcall*)(UP,UP,UP);auto call=reinterpret_cast<EntryTest>(mem);
 if(call(11,22,33)!=123||gotModule!=11||gotOwner!=22||gotPacket!=33)return 124;
 using ExitTest=void(__fastcall*)(UP,UP,UP,UP);reinterpret_cast<ExitTest>(mem+0x600)(77,88,99,111);
 if(gotCookie!=77||gotModule!=88||gotPacket!=99||gotOwner!=111)return 126;
 VirtualFree(mem,0,MEM_RELEASE);
 puts("RAIDER_HIT_ROCK_SELFTEST_PASS|native_hero5_not_duchess4|production_Before_Leave_Birth_native_shaped_receiver_four_routes_damage_required_handle_reuse|exact_native_position_machine_getter_aligned_output|actual_player_domain1_normal_charged_relic|actual_entry_and_exit_machine_relays|position_handle_map_owner_expiry_isolation|private_attack_no_recursion|native_area_damage_unchanged|not_gameplay");return 0;
}
#endif
}
void TickRaiderHitRock(UP player) noexcept {raider_rock::Tick(player);}
