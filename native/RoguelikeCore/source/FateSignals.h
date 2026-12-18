#pragma once
#include <cmath>
#include "FateNativeAbi.generated.h"
#include "FateEnemyApplyInterop.h"
// Observe only the native poison/rot/blood notification BULLET BIRTH, before
// collision testing. Do not change public bullets, damage, invincibility or DoT.
namespace fate_signals {
struct alignas(16) Position {float x{},y{},z{},w{};};
inline bool Valid(Position p) noexcept {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::fabs(p.x)<1000000&&std::fabs(p.y)<1000000&&std::fabs(p.z)<1000000;}
inline float Distance2(Position a,Position b) noexcept {const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
inline unsigned Kind(int attack,int fx,float life,float radius,int signal) noexcept {
 if(attack!=2||fx!=-1||std::fabs(life-.5F)>.0001F||std::fabs(radius-7.0F)>.0001F)return 0;
 if(signal==501||signal==8920301)return 1;
 return signal==506||signal==1121?2u:0u;
}
inline bool CanReceive(unsigned kind,bool alive,bool blood,bool rot,Position source,Position local) noexcept {
 return alive&&Valid(source)&&Valid(local)&&Distance2(source,local)<=49.0F&&((kind==1&&blood)||(kind==2&&rot));
}
struct Event {UP player{},data{},sourceBody{};U32 map{};unsigned kind{};Position position{};std::uint64_t at{};};
struct Seen {UP body{},param{};std::uint64_t at{};};
struct Recent {UP player{},data{};Position position{};unsigned kind{};std::uint64_t at{};};
struct VicinityEvent {Event source{};U32 signal{};std::uint64_t stockSequence{};};
struct StockReceipt {UP player{},data{};U32 map{};std::uint64_t at{},sequence{};};
struct Pool {Position position{};UP body{},param{};std::uint64_t born{},until{};};
struct State {
 std::array<Pool,64> pools{};
 std::array<Event,32> queue{};unsigned head{},size{};
 std::array<Seen,128> seen{};unsigned seenNext{};
 std::array<Recent,32> recent{};unsigned recentNext{};
 Event pending{};bool waiting{};unsigned pendingSlot{};
 Event recoveryReceipt{};bool recoveryWaiting{};
 std::array<VicinityEvent,32> vicinity{};unsigned vicinityHead{},vicinitySize{};
 std::array<Recent,32> vicinityRecent{};unsigned vicinityRecentNext{};
 std::array<StockReceipt,2> stock{};
};
State state{};SRWLOCK lock=SRWLOCK_INIT;
// A naturally admitted stock notification acknowledges a pending fallback.
// Our own dispatch must not acknowledge unrelated, simultaneous events.
thread_local bool injectingVicinity{};
std::atomic<bool> enabled{};std::atomic<unsigned> reports{};
inline bool TraceAllowed() noexcept {return reports.fetch_add(1,std::memory_order_relaxed)<160;}
bool Alive(UP player) noexcept {
 const UP modules=Read<UP>(player+0x1B8),health=Read<UP>(modules);const int hp=Read<int>(health+0x140,-1),maxHp=Read<int>(health+0x144,-1);
 return player&&modules&&health&&hp>0&&maxHp>0&&hp<=maxHp;
}
bool GetPosition(UP player,Position& out) noexcept {
 if(!player||!Read<UP>(player+0x60))return false;
 __try {Fn<void*(__fastcall*)(void*,Position*)>(fate_native_abi::positionRva)(reinterpret_cast<void*>(player),&out);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return Valid(out);
}
UP Param(UP body) noexcept {
 const int index=Read<int>(body+0x90,-1);const UP states=Read<UP>(body+0x88);if(!states||index<0||index>4)return 0;
 const int phase=Read<int>(states+UP(index)*4);const UP offset=phase==1?0x598:phase==2?0x5C8:phase==3?0x5F8:0;
 return offset?Read<UP>(body+offset):0;
}
// Lock must be held. Repeated native entry for one still-live notification is
// ignored, while a recycled object can signal again after its .5s lifetime.
bool FreshBody(State& s,UP body,UP param,std::uint64_t now) noexcept {
 for(const auto& x:s.seen)if(x.body==body&&x.param==param&&now>=x.at&&now-x.at<450)return false;
 s.seen[s.seenNext++%s.seen.size()]={body,param,now};return true;
}
bool Enqueue(State& s,const Event& e) noexcept {
 // Native poison+rot listeners may describe the SAME threshold crossing twice.
 // Coalesce only matching source positions in a tiny window, not ongoing DoTs.
 for(const auto& x:s.recent)if(x.player==e.player&&x.data==e.data&&x.kind==e.kind&&e.at>=x.at&&e.at-x.at<160&&Distance2(x.position,e.position)<.0625F)return false;
 if(s.size==s.queue.size())return false;
 s.recent[s.recentNext++%s.recent.size()]={e.player,e.data,e.position,e.kind,e.at};
 s.queue[(s.head+s.size)%s.queue.size()]=e;++s.size;return true;
}
bool QueueVicinity(U32 signal,Position origin,std::uint64_t now) noexcept;
bool QueueSource(UP body,UP param,unsigned kind,Position origin,std::uint64_t now,U32 commonSignal=0) noexcept {
 const UP player=LocalPlayer(),data=LocalData();
 if(!ready.load(std::memory_order_acquire)||faulted.load()||!data||readyData.load()!=data||!player)return false;
 Position local{};if(!GetPosition(player,local))return false;
 const bool accepted=CanReceive(kind,Alive(player),kind==1&&HasAbility(player,8710002),kind==2&&HasAbility(player,8700002),origin,local);
 AcquireSRWLockExclusive(&lock);const bool fresh=!body||FreshBody(state,body,param,now);
 const bool queued=fresh&&accepted&&Enqueue(state,Event{player,data,body,ReadRewardMap(),kind,origin,now});ReleaseSRWLockExclusive(&lock);
 if(fresh&&TraceAllowed())Log("FATE_SOURCE_BIRTH|kind=%u|accepted=%d|queued=%d|distance2=%.3f|self_or_near=1|receiver_hit_not_required=1",kind,accepted?1:0,queued?1:0,static_cast<double>(Distance2(origin,local)));
 const bool common=fresh&&commonSignal&&QueueVicinity(commonSignal,origin,now);
 return queued||common;
}
unsigned SignalIndex(U32 signal) noexcept {return signal==506?0u:1u;}
bool QueueVicinity(U32 signal,Position origin,std::uint64_t now) noexcept {
 if(signal!=506&&signal!=1121)return false;
 const UP player=LocalPlayer(),data=LocalData();Position local{};
 if(!ready.load(std::memory_order_acquire)||faulted.load()||!data||readyData.load()!=data||
    !player||!Alive(player)||!GetPosition(player,local)||!Valid(origin)||Distance2(origin,local)>49.0F)return false;
 const U32 map=ReadRewardMap();bool queued=false;
 AcquireSRWLockExclusive(&lock);
 bool fresh=true;
 for(const auto& x:state.vicinityRecent)if(x.player==player&&x.data==data&&x.kind==signal&&now>=x.at&&now-x.at<160&&Distance2(x.position,origin)<.0625F){fresh=false;break;}
 if(fresh&&state.vicinitySize<state.vicinity.size()){
  const auto stockSequence=state.stock[SignalIndex(signal)].sequence;
  state.vicinity[(state.vicinityHead+state.vicinitySize)%state.vicinity.size()]={Event{player,data,0,map,2,origin,now},signal,stockSequence};
  ++state.vicinitySize;state.vicinityRecent[state.vicinityRecentNext++%state.vicinityRecent.size()]={player,data,origin,signal,now};queued=true;
 }
 ReleaseSRWLockExclusive(&lock);return queued;
}
unsigned StockReceived(UP sourceBase,UP actor,U32 signal) noexcept {
 if(injectingVicinity||!enabled.load(std::memory_order_acquire)||!installed.load(std::memory_order_acquire)||
    !ready.load(std::memory_order_acquire)||faulted.load()||sourceBase!=imageBase||!sourceBase||
    !actor||actor!=LocalPlayer()||(signal!=506&&signal!=1121))return 0;
 const UP data=LocalData();if(!data||readyData.load()!=data)return 0;
 const auto now=GetTickCount64();const U32 map=ReadRewardMap();
 AcquireSRWLockExclusive(&lock);auto& receipt=state.stock[SignalIndex(signal)];
 receipt={actor,data,map,now,receipt.sequence+1};ReleaseSRWLockExclusive(&lock);return 1;
}
unsigned EnemyApplied(UP sourceBase,UP enemy,U32 effect) noexcept {
 if(!enabled.load(std::memory_order_acquire)||!installed.load(std::memory_order_acquire)||
    !sourceBase||sourceBase!=imageBase||!enemy||(effect!=9909431&&effect!=9909441)||
    fate_enemy_interop::Classify(imageBase,reinterpret_cast<void*>(enemy))!=fate_enemy_interop::ActorClass::Enemy)return 0;
 Position origin{};if(!GetPosition(enemy,origin))return 0;
 const auto now=GetTickCount64();const U32 signal=effect==9909431?506u:1121u;
 const bool common=QueueVicinity(signal,origin,now),queued=QueueSource(0,0,2,origin,now);
 if(TraceAllowed())Log("FATE_ENEMY_APPLIED|effect=%u|queued=%d|vicinity=%d|signal=%u|successful_native_DOT=1|source_position_only|no_enemy_scan",effect,queued?1:0,common?1:0,signal);
 return common||queued?1u:0u;
}
bool ClaimOrigin(UP body,int attack,UP param,std::uint64_t now) noexcept {
 if(attack<89780010||attack>89780015||Read<int>(param+0x68)!=89780001||std::fabs(Read<float>(param+0x10)-.4F)>.0001F)return false;
 const unsigned slot=static_cast<unsigned>(attack-89780010+1);const UP player=LocalPlayer(),data=LocalData();
 AcquireSRWLockExclusive(&lock);const auto e=state.pending;
 const bool match=state.waiting&&state.pendingSlot==slot&&slot==LocalSlot(data)&&e.player==player&&e.data==data&&now>=e.at&&now-e.at<1500&&e.map==ReadRewardMap();
 if(match){
  auto p=e.position;p.y+=.08F;
  // Existing native FlightFX reads this SAME vector for the SFX transform.
  // No retained remote pointers or reassignment to a different local actor.
  memcpy(reinterpret_cast<void*>(body+0x10),&p,3*sizeof(float));state.waiting=false;
 }
 ReleaseSRWLockExclusive(&lock);
 if(TraceAllowed())Log("FATE_POOL_ROOT|slot=%u|source_position_applied=%d|local_owner=%d|no_remote_reroll=1",slot,match?1:0,slot==LocalSlot(data)?1:0);
 return match;
}
void RegisterPool(State& s,UP body,UP param,Position p,std::uint64_t now) noexcept {
 if(!Valid(p))return;
 for(auto& x:s.pools){
  if(x.body==body&&x.param==param&&x.until>now)return;
  if(x.until>now&&now>=x.born&&now-x.born<250&&Distance2(x.position,p)<.04F)return;
 }
 auto* target=&s.pools[0];for(auto& x:s.pools)if(x.until<target->until)target=&x;
 *target=Pool{p,body,param,now,now+30000};
}
bool InPool(const State& s,Position p,std::uint64_t now) noexcept {
 if(!Valid(p))return false;
 for(const auto& x:s.pools)if(x.until>now&&Distance2(x.position,p)<=12.25F)return true;
 return false;
}
void BeforeFlight(UP body,int fx) noexcept {
 if(!enabled.load(std::memory_order_acquire)||!installed.load(std::memory_order_acquire)||!body)return;
 if(fx!=-1&&fx!=524133&&fx!=635580&&fx!=635581)return;
 const UP param=Param(body);if(!param)return;
 const int attack=Read<int>(param,-1);const auto now=GetTickCount64();
 if(fx==524133){(void)ClaimOrigin(body,attack,param,now);return;}
 if(fx==635580||fx==635581){
  const Position p=Read<Position>(body+0x10);
  const bool pool=attack==-1&&std::fabs(Read<float>(param+0x10)-30.0F)<.0001F;
  if(pool){AcquireSRWLockExclusive(&lock);RegisterPool(state,body,param,p,now);ReleaseSRWLockExclusive(&lock);}
  if(TraceAllowed())Log("FATE_POOL_LAYER_BIRTH|fx=%d|registered=%d|radius=3.5|x=%.3f|y=%.3f|z=%.3f|visual_display_not_asserted=1",fx,pool?1:0,static_cast<double>(p.x),static_cast<double>(p.y),static_cast<double>(p.z));return;
 }
 const int signal=Read<int>(param+fate_native_abi::signalOffset);
 const unsigned kind=Kind(attack,Read<int>(param+4),Read<float>(param+0x10),Read<float>(param+fate_native_abi::radiusOffset),signal);
 if(kind){Position origin=Read<Position>(body+0x10);if(Valid(origin))QueueSource(body,param,kind,origin,now,kind==2?static_cast<U32>(signal):0u);}
}
bool Apply(UP player,U32 id) noexcept {
 if(!player||player!=LocalPlayer())return false;
 __try {Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(player),static_cast<int>(id),false);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){enabled=false;Log("FATE_NATIVE_APPLY_EXCEPTION|fate_bridge_disabled|existing_core_preserved");return false;}
}
void TickVicinity(UP player,std::uint64_t now) noexcept {
 // Stock notification bullets live .5s. Allow that complete natural path to
 // acknowledge receipt before filling its missing local state380/2064 pulse.
 VicinityEvent pending{};StockReceipt receipt{};bool have=false;
 AcquireSRWLockExclusive(&lock);
 if(state.vicinitySize){const auto& front=state.vicinity[state.vicinityHead];
  if(now>=front.source.at&&now-front.source.at>=500){pending=front;receipt=state.stock[SignalIndex(front.signal)];
   state.vicinityHead=(state.vicinityHead+1)%state.vicinity.size();--state.vicinitySize;have=true;}
 }
 ReleaseSRWLockExclusive(&lock);if(!have)return;
 const auto& e=pending.source;const UP data=LocalData();const U32 map=ReadRewardMap();Position local{};
 if(e.player!=player||player!=LocalPlayer()||e.data!=data||readyData.load()!=data||e.map!=map||
    now-e.at>2000||!Alive(player)||!GetPosition(player,local)||Distance2(e.position,local)>49.0F)return;
 const bool natural=receipt.player==player&&receipt.data==data&&receipt.map==map&&
  (receipt.sequence!=pending.stockSequence||(e.at>=receipt.at&&e.at-receipt.at<160));
 bool applied=false;if(!natural){injectingVicinity=true;applied=Apply(player,pending.signal);injectingVicinity=false;}
 if(TraceAllowed())Log("AILMENT_VICINITY_DISPATCH|signal=%u|natural_ack=%d|fallback_call=%d|age_ms=%llu|stock_listeners_own_benefits|no_fate_duplicate",pending.signal,natural?1:0,applied?1:0,now-e.at);
}
bool ActiveEffect(UP player,U32 id) noexcept {
 if(!player||player!=LocalPlayer())return false;
 const UP controller=Read<UP>(player+0x190);if(!controller||Read<UP>(controller+0x10)!=player)return false;
 UP node=Read<UP>(controller+8);
 for(unsigned i=0;node&&i<1024;++i){
  const U32 flags=Read<U32>(node+0x68,0xFFFFFFFFu);
  if(Read<U32>(node+8,0xFFFFFFFFu)==id&&!(flags&0x800C0003u))return true;
  const UP next=Read<UP>(node+0x38);if(next==node)return false;node=next;
 }
 return false;
}
// The native installed list contains active states, not untriggered meter doses.
// Read only local effects, at most ten times/sec; no enemy scans or global counter.
bool SelfAilments(UP player,unsigned& mask) noexcept {
 const UP controller=Read<UP>(player+0x190);if(!controller||Read<UP>(controller+0x10)!=player)return false;
 UP node=Read<UP>(controller+8);unsigned result=0;
 for(unsigned i=0;node&&i<1024;++i){
  const UP param=Read<UP>(node);const auto stateId=Read<std::uint16_t>(param+0x156);
  if(stateId==2)result|=1;if(stateId==5)result|=2;
  const UP next=Read<UP>(node+0x38);if(next==node)return false;node=next;
 }
 if(node)return false;mask=result;return true;
}
}
// g8: the split took the release-line hook, which never had the test Core's raider_rock::Birth call, so no totem root was ever seen and 碑顶 (TopTick -> 9489961/9489962) never fired. Only the observation comes back; the legacy rock branch of Birth stays off.
namespace raider_rock {void ObserveTotem(UP body,int fx) noexcept;}
namespace relic_sys{namespace ab10{void FlightFx(UP body,int fx) noexcept;}}   //  月之公主的命运 (AbilityBatch10.inc)
void __fastcall FateFlightFxHook(void* receiver,int fx) {
 GlintReturnPassBirth(reinterpret_cast<UP>(receiver),fx);
 __try{raider_rock::ObserveTotem(reinterpret_cast<UP>(receiver),fx);}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("RAIDER_TOTEM_OBSERVER_EXCEPTION|observation_only");}
 __try{relic_sys::ab10::FlightFx(reinterpret_cast<UP>(receiver),fx);}
 __except(EXCEPTION_EXECUTE_HANDLER){}
 __try {fate_signals::BeforeFlight(reinterpret_cast<UP>(receiver),fx);}
 __except(EXCEPTION_EXECUTE_HANDLER){fate_signals::enabled=false;Log("FATE_SOURCE_OBSERVER_EXCEPTION|disabled_only_new_fate_bridge");}
 originalAbilityFlightFx(receiver,fx);
}
void TickFateSignals(UP player) noexcept {
 using namespace fate_signals;
 if(!enabled.load(std::memory_order_acquire)||!ready.load(std::memory_order_acquire)||faulted.load())return;
 static UP lastPlayer{},lastData{};static U32 lastMap{};static unsigned previousMask{};static bool sampled{},wasInside{};static std::uint64_t nextSelf{},nextContact{};
 const UP data=LocalData();const U32 map=ReadRewardMap();const auto now=GetTickCount64();
 if(player!=lastPlayer||data!=lastData||map!=lastMap||!Alive(player)){
  AcquireSRWLockExclusive(&lock);state={};ReleaseSRWLockExclusive(&lock);
  lastPlayer=player;lastData=data;lastMap=map;sampled=false;wasInside=false;previousMask=0;nextSelf=now;return;
 }
 // Read back the same local marker/benefit after HKS had an update to consume it.
 // A dispatch log alone never claims the refresh succeeded.
 Event receipt{};bool verify=false;
 AcquireSRWLockExclusive(&lock);
 if(state.recoveryWaiting&&now>=state.recoveryReceipt.at&&now-state.recoveryReceipt.at>=50){receipt=state.recoveryReceipt;verify=true;}
 ReleaseSRWLockExclusive(&lock);
 if(verify&&receipt.player==player&&receipt.data==data&&receipt.map==map){
  const bool marker=ActiveEffect(player,8978009),benefit=ActiveEffect(player,8700003);
  if(!marker||now-receipt.at>=1500){
   AcquireSRWLockExclusive(&lock);state.recoveryWaiting=false;ReleaseSRWLockExclusive(&lock);
   if(TraceAllowed())Log("FATE_RECOVERY_ACK|hks_consumed=%d|buff_active=%d|marker_active=%d|age_ms=%llu|readback_only",marker?0:1,benefit?1:0,marker?1:0,now-receipt.at);
  }
 }
 if(now>=nextSelf){
  nextSelf=now+100;unsigned mask{};
  if(HasAbility(player,8700002)&&SelfAilments(player,mask)){
   if(sampled&&(mask&~previousMask)&&HasAbility(player,8700002)){Position p{};if(GetPosition(player,p))QueueSource(0,0,2,p,now);}
   previousMask=mask;sampled=true;
  }else{sampled=false;previousMask=0;}
 }
 // The harmless stock contact attack also excludes its own caster. Deliver
 // only the existing neutral contact marker directly while inside a real
 // observed private pool; HKS still owns eligibility and benefit cleanup.
 if(now>=nextContact){
  nextContact=now+200;
  if(HasAbility(player,8710002)||HasAbility(player,321600)){
   Position p{};if(GetPosition(player,p)){
    AcquireSRWLockShared(&lock);const bool inside=InPool(state,p,now);ReleaseSRWLockShared(&lock);
    const bool applied=inside&&Apply(player,8978005);
    if(inside!=wasInside&&TraceAllowed())Log("FATE_POOL_CONTACT|inside=%d|apply_call=%d|marker_active=%d|benefit_active=%d|contact_gap_grace_ms=400",inside?1:0,applied?1:0,HasAbility(player,8978005)?1:0,HasAbility(player,8978006)?1:0);
    wasInside=inside;
   }
  }
 }
 TickVicinity(player,now);
 Event e{};bool have=false;
 AcquireSRWLockExclusive(&lock);
 if(state.waiting&&now-state.pending.at>=1500){state.waiting=false;if(TraceAllowed())Log("FATE_POOL_ROOT_TIMEOUT|no_replay|source_burst_not_confirmed");}
 if(state.size){
  const auto& front=state.queue[state.head];
  if(!state.waiting||front.kind!=1){e=front;state.head=(state.head+1)%state.queue.size();--state.size;have=true;}
 }
 ReleaseSRWLockExclusive(&lock);
 if(!have||e.player!=player||e.data!=data||e.map!=map||now<e.at||now-e.at>2000)return;
 if(e.kind==2&&HasAbility(player,8700002)){
  const bool pulse=Apply(player,8978001);
  const bool marker=Apply(player,8978009);
  const bool active=ActiveEffect(player,8978009);
  if(active){AcquireSRWLockExclusive(&lock);state.recoveryReceipt=e;state.recoveryReceipt.at=now;state.recoveryWaiting=true;ReleaseSRWLockExclusive(&lock);}
  if(TraceAllowed())Log("FATE_RECOVERY_DISPATCH|stamina30_once|pulse_call=%d|marker_call=%d|marker_active=%d|refresh_marker8978009|receiver_invulnerability_unchanged",pulse?1:0,marker?1:0,active?1:0);
 }else if(e.kind==1&&HasAbility(player,8710002)){
  const auto slot=LocalSlot(data);if(slot<1||slot>6)return;
  (void)Apply(player,8978010);
  AcquireSRWLockExclusive(&lock);state.pending=e;state.pending.at=now;state.pendingSlot=slot;state.waiting=true;ReleaseSRWLockExclusive(&lock);
  (void)Apply(player,8978020+slot-1);
  if(TraceAllowed())Log("FATE_POOL_DISPATCH|slot=%u|emitter=%u|source=%.3f,%.3f,%.3f|root_ack_required=1",slot,8978020+slot-1,static_cast<double>(e.position.x),static_cast<double>(e.position.y),static_cast<double>(e.position.z));
 }
}
// Match the existing compatibility principle: a terminal relative jump can
// be relocated safely by subsequent known native hook installers.
Patch TerminalEntryPatch(UP address,const U8* before,std::size_t length,UP destination) {
 if(length<5)return {};auto p=JumpPatch(address+length-5,before+length-5,5,destination);if(!p.address)return {};
 Patch out;out.address=address;out.before.assign(before,before+length);out.after.assign(length,0x90);std::copy(p.after.begin(),p.after.end(),out.after.end()-5);return out;
}
bool AddFateSourcePatch(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!ExactGuard(fate_native_abi::flightRva,fate_native_abi::flightBytes.data(),fate_native_abi::flightBytes.size())||!ExactGuard(fate_native_abi::positionRva,fate_native_abi::positionBytes.data(),fate_native_abi::positionBytes.size())){
  Log("FATE_SOURCE_BRIDGE_SKIPPED|unknown_existing_hook_or_ABI|no_overwrite");return false;
 }
 Code copy;copy.b.assign(fate_native_abi::flightBytes.begin(),fate_native_abi::flightBytes.end());copy.absolute(imageBase+fate_native_abi::flightRva+fate_native_abi::flightBytes.size());memcpy(memory+0x2000,copy.b.data(),copy.b.size());originalAbilityFlightFx=reinterpret_cast<AbilityFlightFxFn>(start+0x2000);
 Code relay;relay.absolute(reinterpret_cast<UP>(&FateFlightFxHook));memcpy(memory+0x2100,relay.b.data(),relay.b.size());
 auto patch=TerminalEntryPatch(imageBase+fate_native_abi::flightRva,fate_native_abi::flightBytes.data(),fate_native_abi::flightBytes.size(),start+0x2100);if(!patch.address)return false;
 patches.push_back(patch);fate_signals::enabled=true;Log("FATE_SOURCE_BRIDGE_READY|native_birth_before_collision|self_and_invulnerable_receivers|bounded_source_queue|legacy_origin_offsets_disabled");return true;
}
