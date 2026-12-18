#pragma once

// The exact current-image ABI was measured at flight34AD90 and the child
// launch predicate353DF0. This observer preserves the existing Fate source
// bridge and the native return byte; it never dispatches a projectile.
namespace bullet_trace {
using UP=std::uintptr_t;
using FlightFn=void(__fastcall*)(void*,int);
using GateFn=std::uint8_t(__fastcall*)(void*,int,std::uint8_t);
inline FlightFn originalFlight{};
inline GateFn originalGate{};
inline volatile LONG flightCount{},gateCount{};
inline constexpr unsigned char FlightBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x57,0x48,0x81,0xec,0x40,0x01,0x00,0x00};
inline constexpr unsigned char GateBytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x18,0x56,0x57,0x41,0x56,0x48,0x81};
struct Sample {int state{},attack{},fx{},hitFx{},next{},row{-1},interval{},hitBullet{};unsigned launch{};float x{},y{},z{};};
inline bool Pointer(UP value) noexcept {return value>=0x10000&&value<=0x7fffffffffffULL;}
inline bool Read(void* receiver,Sample& value) noexcept {
 __try {
  const auto body=reinterpret_cast<const unsigned char*>(receiver);
  if(!Pointer(reinterpret_cast<UP>(body)))return false;
  const auto stack=*reinterpret_cast<const int* const*>(body+0x88);
  const auto index=*reinterpret_cast<const int*>(body+0x90);
  if(!Pointer(reinterpret_cast<UP>(stack))||index<0||index>=5)return false;
  const auto state=stack[index];if(state<1||state>3)return false;
  const unsigned offset=state==1?0x598U:state==2?0x5c8U:0x5f8U;
  const auto param=*reinterpret_cast<const unsigned char* const*>(body+offset);
  if(!Pointer(reinterpret_cast<UP>(param)))return false;
  value.state=state;value.attack=*reinterpret_cast<const int*>(param);
  value.fx=*reinterpret_cast<const int*>(param+4);value.hitFx=*reinterpret_cast<const int*>(param+8);
  value.next=*reinterpret_cast<const int*>(body+0x600);value.launch=param[0x99];
  value.interval=*reinterpret_cast<const int*>(param+0xac);value.hitBullet=*reinterpret_cast<const int*>(param+0x68);
  for(std::size_t n=0;n<trace_config::BulletRows.size();++n)if(std::memcmp(param,trace_config::BulletRows[n].data(),trace_config::BulletRowBytes)==0){value.row=trace_config::BulletRowIds[n];break;}
  value.x=*reinterpret_cast<const float*>(body+0x10);value.y=*reinterpret_cast<const float*>(body+0x14);value.z=*reinterpret_cast<const float*>(body+0x18);
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool Selected(const Sample& value) noexcept {if(value.row>=0)return true;for(const auto id:trace_config::BulletAttacks)if(id==static_cast<std::uint32_t>(value.attack))return true;return false;}
inline void __fastcall Flight(void* body,int fx){
 Sample sample{};const bool selected=Read(body,sample)&&Selected(sample);
 originalFlight(body,fx);
 if(selected&&InterlockedIncrement(&flightCount)<=512){char line[480]{};
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|BULLET_FLIGHT|tick=%llu|body=%p|state=%d|attack=%d|paramRow=%d|intervalBullet=%d|hitBullet=%d|fx=%d|argumentFx=%d|hitFx=%d|nextBullet=%d|launch=%u|position=%.6f,%.6f,%.6f\n",static_cast<unsigned long long>(GetTickCount64()),body,sample.state,sample.attack,sample.row,sample.interval,sample.hitBullet,sample.fx,fx,sample.hitFx,sample.next,sample.launch,static_cast<double>(sample.x),static_cast<double>(sample.y),static_cast<double>(sample.z));OutputDebugStringA(line);
 }
}
inline std::uint8_t __fastcall Gate(void* body,int material,std::uint8_t enemyFlag){
 Sample sample{};const bool selected=Read(body,sample)&&Selected(sample);
 const auto result=originalGate(body,material,enemyFlag);
 if(selected&&InterlockedIncrement(&gateCount)<=512){char line[480]{};
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|BULLET_CHILD_GATE|tick=%llu|body=%p|state=%d|attack=%d|paramRow=%d|intervalBullet=%d|hitBullet=%d|nextBullet=%d|launch=%u|material=%d|enemyFlag=%u|nativeRejected=%u|position=%.6f,%.6f,%.6f\n",static_cast<unsigned long long>(GetTickCount64()),body,sample.state,sample.attack,sample.row,sample.interval,sample.hitBullet,sample.next,sample.launch,material,enemyFlag,result,static_cast<double>(sample.x),static_cast<double>(sample.y),static_cast<double>(sample.z));OutputDebugStringA(line);
 }
 return result;
}
inline bool Exact(const void* address,const unsigned char* expected,std::size_t length) noexcept {
 __try{return address&&std::memcmp(address,expected,length)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool ExistingFlightBridge(unsigned char* entry) noexcept {
 __try {
  for(unsigned i=0;i<10;++i)if(entry[i]!=0x90)return false;
  if(entry[10]!=0xe9)return false;
  const auto relay=entry+15+*reinterpret_cast<const std::int32_t*>(entry+11);
  if(!Pointer(reinterpret_cast<UP>(relay)))return false;
  constexpr unsigned char jump[]={0xff,0x25,0,0,0,0};
  if(!Exact(relay,jump,6)||!Pointer(*reinterpret_cast<const UP*>(relay+6)))return false;
  // Both maintained source bridges place the preserved prologue at relay-100h.
  // Refuse an unrelated entry even if it has the same leading jump shape.
  const auto preserved=relay-0x100;
  return Exact(preserved,FlightBytes,sizeof(FlightBytes))&&Exact(preserved+15,jump,6)&&*reinterpret_cast<const UP*>(preserved+21)==reinterpret_cast<UP>(entry+15);
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool InstallFlight(void* entry) noexcept {
 const auto created=MH_CreateHook(entry,reinterpret_cast<void*>(&Flight),reinterpret_cast<void**>(&originalFlight));
 return created==MH_OK&&MH_EnableHook(entry)==MH_OK;
}
inline bool InstallGate(void* entry) noexcept {
 const auto created=MH_CreateHook(entry,reinterpret_cast<void*>(&Gate),reinterpret_cast<void**>(&originalGate));
 return created==MH_OK&&MH_EnableHook(entry)==MH_OK;
}
inline void Start(UP base) noexcept {
 auto* flight=reinterpret_cast<unsigned char*>(base+0x34ad90);
 // Wait for the established producer rather than occupying its uninitialized
 // native entry and preventing the original bridge from installing.
 bool bridge=false,native=false;for(unsigned n=0;n<300;++n){bridge=ExistingFlightBridge(flight);native=trace_config::BulletNativeEntry&&Exact(flight,FlightBytes,sizeof(FlightBytes));if(bridge||native)break;Sleep(100);}
 auto* gate=reinterpret_cast<unsigned char*>(base+0x353df0);
 if((!bridge&&!native)||!Exact(gate,GateBytes,sizeof(GateBytes))){OutputDebugStringA("ERNTRACE|SPELLTRACE|BULLET_SKIP|reason=existing_bridge_or_gate_preimage\n");return;}
 eldennr_effect_interop::InstallLock lock;if(!lock)return;
 if((!ExistingFlightBridge(flight)&&!(trace_config::BulletNativeEntry&&Exact(flight,FlightBytes,sizeof(FlightBytes))))||!Exact(gate,GateBytes,sizeof(GateBytes))){OutputDebugStringA("ERNTRACE|SPELLTRACE|BULLET_SKIP|reason=entry_changed\n");return;}
 const bool first=InstallFlight(flight),second=InstallGate(gate);
 char line[200]{};std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|BULLET_READY|flight=%u|childGate=%u|entry=%s|existing_bridge_preserved=%u|original_args_and_results_preserved=1\n",first?1U:0U,second?1U:0U,bridge?"maintained_bridge":"native",bridge?1U:0U);OutputDebugStringA(line);
}
#ifdef TRACE_TEST
inline unsigned nativeFlightCalls{},nativeGateCalls{};
inline void* lastBody{};inline int lastFx{},lastMaterial{};inline std::uint8_t lastEnemy{};
inline void __fastcall FixtureFlight(void* body,int fx){lastBody=body;lastFx=fx;++nativeFlightCalls;}
inline std::uint8_t __fastcall FixtureGate(void* body,int material,std::uint8_t enemy){lastBody=body;lastMaterial=material;lastEnemy=enemy;++nativeGateCalls;return static_cast<std::uint8_t>((static_cast<unsigned>(material)+enemy)%251U);}
inline void Absolute(unsigned char* at,UP target){constexpr unsigned char jump[]={0xff,0x25,0,0,0,0};std::memcpy(at,jump,6);std::memcpy(at+6,&target,8);}
inline unsigned FillFixtureParam(unsigned char* param,unsigned n){
 std::memset(param,0,1024);unsigned id=31;std::memcpy(param,&id,4);param[0x99]=4;
 if constexpr(trace_config::BulletRows.size()>0){if(n%2){constexpr auto count=trace_config::BulletRows.size()?trace_config::BulletRows.size():1;std::memcpy(param,trace_config::BulletRows[(n/2)%count].data(),trace_config::BulletRowBytes);std::memcpy(&id,param,4);}}
 else if constexpr(trace_config::BulletAttacks.size()>0){if(n%2){constexpr auto count=trace_config::BulletAttacks.size()?trace_config::BulletAttacks.size():1;id=trace_config::BulletAttacks[n%count];std::memcpy(param,&id,4);}}
 return id;
}
inline bool Test(){
 if(!trace_config::BulletLifecycle){Sample sample{};return !Read(nullptr,sample);}
 auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!page)return false;
 auto* entry=page+0x100;auto* relay=page+0x600;auto* gate=page+0x200;
 std::memset(entry,0x90,10);entry[10]=0xe9;const auto distance=static_cast<std::int32_t>(relay-(entry+15));std::memcpy(entry+11,&distance,4);
 Absolute(relay,reinterpret_cast<UP>(&FixtureFlight));std::memcpy(relay-0x100,FlightBytes,15);Absolute(relay-0x100+15,reinterpret_cast<UP>(entry+15));
 Absolute(gate,reinterpret_cast<UP>(&FixtureGate));FlushInstructionCache(GetCurrentProcess(),page,4096);
 bool pass=ExistingFlightBridge(entry);const auto saved=relay[-0x100];relay[-0x100]=0;pass=pass&&!ExistingFlightBridge(entry);relay[-0x100]=saved;
 pass=pass&&InstallFlight(entry)&&InstallGate(gate);
 unsigned char body[0x608]{},param[1024]{};int states[5]={1,2,3,4,4};
 const auto stack=reinterpret_cast<UP>(states),p=reinterpret_cast<UP>(param);std::memcpy(body+0x88,&stack,8);
 for(unsigned offset:{0x598U,0x5c8U,0x5f8U})std::memcpy(body+offset,&p,8);
 const int next=99210300;std::memcpy(body+0x600,&next,4);param[0x99]=4;
 const auto flight=reinterpret_cast<FlightFn>(entry);const auto child=reinterpret_cast<GateFn>(gate);unsigned selected=0;
 for(unsigned n=0;n<80&&pass;++n){
  const auto id=FillFixtureParam(param,n);
  const auto index=static_cast<int>(n%3);std::memcpy(body+0x90,&index,4);
  Sample value{};pass=Read(body,value)&&value.state==index+1&&value.attack==static_cast<int>(id)&&value.next==next&&value.launch==param[0x99]&&Selected(value)==(n%2!=0);
  const int fx=450271+static_cast<int>(n),material=static_cast<int>(n)-1;const auto flag=static_cast<std::uint8_t>(n%3);
  const auto beforeFlight=nativeFlightCalls,beforeGate=nativeGateCalls;flight(body,fx);
  pass=pass&&nativeFlightCalls==beforeFlight+1&&lastBody==body&&lastFx==fx;
  const auto expected=static_cast<std::uint8_t>((static_cast<unsigned>(material)+flag)%251U);
  pass=pass&&child(body,material,flag)==expected&&nativeGateCalls==beforeGate+1&&lastBody==body&&lastMaterial==material&&lastEnemy==flag;
  if(Selected(value))++selected;
 }
 Sample invalid{};const int bad=5;std::memcpy(body+0x90,&bad,4);pass=pass&&!Read(body,invalid)&&!Read(nullptr,invalid);
 pass=pass&&flightCount==static_cast<LONG>(selected)&&gateCount==static_cast<LONG>(selected);
 MH_DisableHook(entry);MH_DisableHook(gate);MH_RemoveHook(entry);MH_RemoveHook(gate);pass=pass&&ExistingFlightBridge(entry);
 VirtualFree(page,0,MEM_RELEASE);
 if(pass)std::printf("PASS bullet_flight_calls=80 child_gate_calls=80 selected=%u states=3 unknown_bridge_rejected=1 original_args_and_return_byte_preserved=1 bridge_restored=1\n",selected);
 return pass;
}

inline bool TestNative(){
 if constexpr(!trace_config::BulletLifecycle||!trace_config::BulletNativeEntry)return true;
 auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!page)return false;
 auto* entry=page+0x100;auto* gate=page+0x300;
 std::memcpy(entry,FlightBytes,sizeof(FlightBytes));
 const unsigned char epilogue[]={0x48,0x81,0xc4,0x40,0x01,0x00,0x00,0x5f,0x48,0x8b,0x5c,0x24,0x10};
 std::memcpy(entry+sizeof(FlightBytes),epilogue,sizeof(epilogue));
 Absolute(entry+sizeof(FlightBytes)+sizeof(epilogue),reinterpret_cast<UP>(&FixtureFlight));
 Absolute(gate,reinterpret_cast<UP>(&FixtureGate));FlushInstructionCache(GetCurrentProcess(),page,4096);
 bool pass=Exact(entry,FlightBytes,sizeof(FlightBytes))&&!ExistingFlightBridge(entry);
 const auto first=entry[0];entry[0]=0;pass=pass&&!Exact(entry,FlightBytes,sizeof(FlightBytes));entry[0]=first;
 pass=pass&&InstallFlight(entry)&&InstallGate(gate);
 unsigned char body[0x608]{},param[1024]{};int states[5]={1,2,3,4,4};
 const auto stack=reinterpret_cast<UP>(states),p=reinterpret_cast<UP>(param);std::memcpy(body+0x88,&stack,8);
 for(unsigned offset:{0x598U,0x5c8U,0x5f8U})std::memcpy(body+offset,&p,8);
 const int next=89951103;std::memcpy(body+0x600,&next,4);
 const auto flight=reinterpret_cast<FlightFn>(entry);const auto child=reinterpret_cast<GateFn>(gate);
 const auto f0=flightCount,g0=gateCount;unsigned selected=0;
 for(unsigned n=0;n<40&&pass;++n){
  const auto id=FillFixtureParam(param,n);const int index=static_cast<int>(n%3);std::memcpy(body+0x90,&index,4);
  const float xyz[]={static_cast<float>(n),3.5f,-2.0f};std::memcpy(body+0x10,xyz,sizeof(xyz));
  Sample value{};pass=Read(body,value)&&value.state==index+1&&value.attack==static_cast<int>(id)&&value.next==next&&value.launch==param[0x99]&&Selected(value)==(n%2!=0)&&value.x==xyz[0]&&value.y==xyz[1]&&value.z==xyz[2];
  const int fx=647222+static_cast<int>(n),material=static_cast<int>(n)-1;const auto flag=static_cast<std::uint8_t>(n%3);
  const auto beforeFlight=nativeFlightCalls,beforeGate=nativeGateCalls;flight(body,fx);
  pass=pass&&nativeFlightCalls==beforeFlight+1&&lastBody==body&&lastFx==fx;
  const auto expected=static_cast<std::uint8_t>((static_cast<unsigned>(material)+flag)%251U);
  pass=pass&&child(body,material,flag)==expected&&nativeGateCalls==beforeGate+1&&lastBody==body&&lastMaterial==material&&lastEnemy==flag;
  if(Selected(value))++selected;
 }
 pass=pass&&flightCount-f0==static_cast<LONG>(selected)&&gateCount-g0==static_cast<LONG>(selected);
 MH_DisableHook(entry);MH_DisableHook(gate);MH_RemoveHook(entry);MH_RemoveHook(gate);
 pass=pass&&Exact(entry,FlightBytes,sizeof(FlightBytes));VirtualFree(page,0,MEM_RELEASE);
 if(pass)std::printf("PASS native_entry_calls=40 child_gate_calls=40 selected=%u exact_native_prologue=1 stale_preimage_rejected=1 exact_row_filter=1 position_preserved=1 original_args_and_return_byte_preserved=1 native_entry_restored=1\n",selected);
 return pass;
}

#endif
}
