#pragma once

// Exact decorated SDK exports in the measured NR image. This observer calls
// each original once with the complete original ABI and never posts a sound.
namespace wwise_trace {
using Id=std::uint32_t;using Object=std::uint64_t;
using Callback=void(__cdecl*)(int,void*);
using PostFn=Id(__fastcall*)(Id,Object,Id,Callback,void*,Id,void*,Id);
using PositionFn=Id(__fastcall*)(Object,const void*);
inline PostFn originalPost{};inline PositionFn originalPosition{};
inline constexpr unsigned char PostBytes[]={0xe9,0xb5,0xbd,0x40,0xfe,0x48,0x89,0x85,0x20,0x01,0x00,0x00,0xc7,0x85,0x28,0x01,0x00,0x00,0x5f,0x02,0x00,0x00,0x56,0x48,0x8d,0x35,0x09,0x04,0xf6,0x04,0xff,0x34};
inline constexpr unsigned char PositionBytes[]={0xe9,0x44,0x73,0x94,0xff,0x90,0xb8,0x02,0x00,0x00,0x00,0xc3,0xe9,0x0f,0x00,0x00,0x00,0x90,0x48,0x8b,0x0d,0x05,0x4b,0x00,0x04,0x48,0x8b,0x58,0x08,0x48,0x85,0xc9};
inline volatile LONG postRecords{},positionRecords{},cacheMisses{};
inline SRWLOCK cacheLock=SRWLOCK_INIT;
struct Position {float values[9]{};bool readable{};Id result{};ULONGLONG tick{};};
struct Entry {Object object{};bool used{},selected{};Position position{};};
inline Entry cache[128]{};inline unsigned replacement{};
inline bool Selected(Id event) noexcept {for(const auto id:trace_config::WwiseEventIds)if(id==event)return true;return false;}
inline bool Exact(const void* at,const unsigned char* bytes,std::size_t size) noexcept {
 __try{return at&&std::memcmp(at,bytes,size)==0;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline Position ReadPosition(const void* transform) noexcept {
 Position result{};
 __try {if(transform){std::memcpy(result.values,transform,sizeof(result.values));result.readable=true;}}
 __except(EXCEPTION_EXECUTE_HANDLER){result.readable=false;}
 return result;
}
inline Entry* Find(Object object,bool create) noexcept {
 for(auto& value:cache)if(value.used&&value.object==object)return &value;
 if(!create)return nullptr;
 // Retain matched objects; other positions use a bounded pre-PostEvent cache.
 for(unsigned n=0;n<128;++n){auto& value=cache[(replacement+n)%128];if(!value.used||!value.selected){replacement=(replacement+n+1)%128;value=Entry{};value.used=true;value.object=object;return &value;}}
 return nullptr;
}
inline bool Mark(Object object,Position& previous) noexcept {
 if(!TryAcquireSRWLockExclusive(&cacheLock)){InterlockedIncrement(&cacheMisses);return false;}
 auto* value=Find(object,true);if(value){value->selected=true;previous=value->position;}else InterlockedIncrement(&cacheMisses);
 ReleaseSRWLockExclusive(&cacheLock);return value!=nullptr;
}
inline bool Store(Object object,const Position& position) noexcept {
 if(!TryAcquireSRWLockExclusive(&cacheLock)){InterlockedIncrement(&cacheMisses);return false;}
 auto* value=Find(object,true);const bool selected=value&&value->selected;if(value)value->position=position;else InterlockedIncrement(&cacheMisses);
 ReleaseSRWLockExclusive(&cacheLock);return selected;
}
inline void Format(const Position& value,char* transform,std::size_t size,char* position,std::size_t positionSize) noexcept {
 if(!value.readable){std::snprintf(transform,size,"unavailable");std::snprintf(position,positionSize,"unavailable");return;}
 std::snprintf(transform,size,"%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g,%.7g",static_cast<double>(value.values[0]),static_cast<double>(value.values[1]),static_cast<double>(value.values[2]),static_cast<double>(value.values[3]),static_cast<double>(value.values[4]),static_cast<double>(value.values[5]),static_cast<double>(value.values[6]),static_cast<double>(value.values[7]),static_cast<double>(value.values[8]));
 // AkTransform front[0..8], top[0xC..0x14], position[0x18..0x20].
 std::snprintf(position,positionSize,"%.7g,%.7g,%.7g",static_cast<double>(value.values[6]),static_cast<double>(value.values[7]),static_cast<double>(value.values[8]));
}
inline Id __fastcall Post(Id event,Object object,Id flags,Callback callback,void* cookie,Id sourceCount,void* sources,Id requestedPlayingId){
 const bool selected=Selected(event);Position previous{};const bool cached=selected&&Mark(object,previous);
 const auto result=originalPost(event,object,flags,callback,cookie,sourceCount,sources,requestedPlayingId);
 if(selected&&InterlockedIncrement(&postRecords)<=static_cast<LONG>(trace_config::WwiseMaxRecords)){
  char line[900]{},transform[180]{},position[80]{};const auto tick=GetTickCount64();Format(previous,transform,sizeof(transform),position,sizeof(position));
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|WWISE_POST|pid=%lu|tid=%lu|tick=%llu|event=%u|object=0x%llx|flags=%u|callback=%p|cookie=%p|externalCount=%u|external=%p|requestedPlayingId=%u|playingId=%u|cached=%u|positionReadable=%u|positionTick=%llu|positionAgeMs=%llu|positionResult=%u|position=%s|transform=%s|cacheMisses=%ld\n",GetCurrentProcessId(),GetCurrentThreadId(),static_cast<unsigned long long>(tick),event,static_cast<unsigned long long>(object),flags,reinterpret_cast<void*>(callback),cookie,sourceCount,sources,requestedPlayingId,result,cached?1U:0U,previous.readable?1U:0U,static_cast<unsigned long long>(previous.tick),static_cast<unsigned long long>(previous.tick?tick-previous.tick:0),previous.result,position,transform,cacheMisses);OutputDebugStringA(line);
 }
 return result;
}
inline Id __fastcall SetPosition(Object object,const void* transform){
 auto value=ReadPosition(transform);const auto result=originalPosition(object,transform);value.result=result;value.tick=GetTickCount64();
 const bool selected=Store(object,value);
 if(selected&&InterlockedIncrement(&positionRecords)<=static_cast<LONG>(trace_config::WwiseMaxRecords)){
  char line[600]{},text[180]{},position[80]{};Format(value,text,sizeof(text),position,sizeof(position));std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|WWISE_POSITION|pid=%lu|tid=%lu|tick=%llu|object=0x%llx|input=%p|readable=%u|result=%u|position=%s|transform=%s|cacheMisses=%ld\n",GetCurrentProcessId(),GetCurrentThreadId(),static_cast<unsigned long long>(value.tick),static_cast<unsigned long long>(object),transform,value.readable?1U:0U,result,position,text,cacheMisses);OutputDebugStringA(line);
 }
 return result;
}
inline bool InstallExact(void* target,const unsigned char* bytes,std::size_t count,void* observer,void** original) noexcept {
 if(!Exact(target,bytes,count))return false;
 const auto created=MH_CreateHook(target,observer,original);if(created!=MH_OK)return false;
 if(MH_EnableHook(target)==MH_OK)return true;
 (void)MH_RemoveHook(target);return false;
}
inline void Start(std::uintptr_t base) noexcept {
 eldennr_effect_interop::InstallLock lock;if(!lock){OutputDebugStringA("ERNTRACE|SPELLTRACE|WWISE_SKIP|point=all|reason=installation_lock\n");return;}
 auto* post=reinterpret_cast<void*>(base+0x23c75a0);auto* position=reinterpret_cast<void*>(base+0x23cc910);
 const bool postGuard=Exact(post,PostBytes,sizeof(PostBytes));
 const bool postOk=postGuard&&InstallExact(post,PostBytes,sizeof(PostBytes),reinterpret_cast<void*>(&Post),reinterpret_cast<void**>(&originalPost));
 char line[280]{};std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|WWISE_%s|point=PostEvent_ID|reason=%s|rva=0x23c75a0|selectedEvents=%zu|recordCap=%u|original_args_and_result_preserved=1\n",postOk?"READY":"SKIP",postOk?"exact_native":postGuard?"hook_install":"native_preimage_or_external_detour",trace_config::WwiseEventIds.size(),trace_config::WwiseMaxRecords);OutputDebugStringA(line);
 if(trace_config::WwisePositions){
  const bool guard=Exact(position,PositionBytes,sizeof(PositionBytes));
  const bool ok=postOk&&guard&&InstallExact(position,PositionBytes,sizeof(PositionBytes),reinterpret_cast<void*>(&SetPosition),reinterpret_cast<void**>(&originalPosition));
  std::snprintf(line,sizeof(line),"ERNTRACE|SPELLTRACE|WWISE_%s|point=SetPosition|reason=%s|rva=0x23cc910|cacheEntries=128|unknownPositionExplicit=1\n",ok?"READY":"SKIP",ok?"exact_native":!postOk?"post_observer_unavailable":!guard?"native_preimage_or_external_detour":"hook_install");OutputDebugStringA(line);
 }
 OutputDebugStringA("ERNTRACE|SPELLTRACE|WWISE_SCOPE|loadBankReturn=not_observed|playingIdIsNotAudibility=1|cachedObjectReuseHistory=not_observed\n");
}
#ifdef TRACE_TEST
inline unsigned fixturePostCalls{},fixturePositionCalls{};inline Id seenEvent{},seenFlags{},seenCount{},seenPlaying{};inline Object seenObject{};inline Callback seenCallback{};inline void* seenCookie{};inline void* seenSources{};inline const void* seenTransform{};
inline Id __fastcall FixturePost(Id event,Object object,Id flags,Callback callback,void* cookie,Id count,void* sources,Id playing){++fixturePostCalls;seenEvent=event;seenObject=object;seenFlags=flags;seenCallback=callback;seenCookie=cookie;seenCount=count;seenSources=sources;seenPlaying=playing;return flags==7?0U:event^static_cast<Id>(object)^playing;}
inline Id __fastcall FixturePosition(Object object,const void* transform){++fixturePositionCalls;seenObject=object;seenTransform=transform;return static_cast<Id>(object)%37U;}
inline void __cdecl FixtureCallback(int,void*){}
inline void FixtureEntry(unsigned char* at,void* function){std::memset(at,0x90,64);const unsigned char jump[]={0xff,0x25,0,0,0,0};std::memcpy(at,jump,6);std::memcpy(at+6,&function,8);}
inline bool Test(){
 if constexpr(!trace_config::WwiseEvents){
  const bool pass=!Selected(0)&&postRecords==0&&positionRecords==0;
  if(pass)std::printf("PASS wwise_default_disabled=1 wwise_hooks_not_exercised=1\n");
  return pass;
 }else{
 auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!page)return false;
 auto* post=page+0x100;auto* position=page+0x200;FixtureEntry(post,reinterpret_cast<void*>(&FixturePost));FixtureEntry(position,reinterpret_cast<void*>(&FixturePosition));
 unsigned char postGuard[32]{},positionGuard[32]{};std::memcpy(postGuard,post,32);std::memcpy(positionGuard,position,32);
 bool pass=Exact(post,postGuard,32)&&Exact(position,positionGuard,32);const auto first=post[0];post[0]^=1;pass=pass&&!InstallExact(post,postGuard,32,reinterpret_cast<void*>(&Post),reinterpret_cast<void**>(&originalPost));post[0]=first;
 pass=pass&&!Exact(post,PostBytes,sizeof(PostBytes)); // Unrelated detour is not a permitted game preimage.
 FlushInstructionCache(GetCurrentProcess(),page,4096);
 pass=pass&&InstallExact(post,postGuard,32,reinterpret_cast<void*>(&Post),reinterpret_cast<void**>(&originalPost))&&InstallExact(position,positionGuard,32,reinterpret_cast<void*>(&SetPosition),reinterpret_cast<void**>(&originalPosition));
 if(!pass)std::printf("FAIL wwise_stage=guard_or_install\n");
 const auto postCall=reinterpret_cast<PostFn>(post);const auto positionCall=reinterpret_cast<PositionFn>(position);unsigned selected=0;
 float transform[9]={0,0,1,0,1,0,12.5f,92.25f,-18.0f};
 // The position arrives before the first selected Event: it must be retained.
 const Object prior=0x100000001ULL;pass=pass&&positionCall(prior,transform)==static_cast<Id>(prior)%37U&&positionRecords==0;
 Position absent{};pass=pass&&Mark(0x200000002ULL,absent)&&!absent.readable&&absent.tick==0;
 if(!pass)std::printf("FAIL wwise_stage=initial_position\n");
 Id unselectedId=1;while(Selected(unselectedId))++unselectedId;
 for(unsigned n=0;n<40&&pass;++n){
  const auto event=n%2?trace_config::WwiseEventIds[(n/2)%trace_config::WwiseEventIds.size()]:unselectedId;
  const Object object=n<2?prior:0x100000000ULL+n;const Id flags=n%8,count=n%4,playing=200+n;void* cookie=reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x1000+n));void* sources=reinterpret_cast<void*>(static_cast<std::uintptr_t>(0x2000+n));
  const auto before=fixturePostCalls;const auto expected=flags==7?0U:event^static_cast<Id>(object)^playing;
  pass=postCall(event,object,flags,&FixtureCallback,cookie,count,sources,playing)==expected&&fixturePostCalls==before+1&&seenEvent==event&&seenObject==object&&seenFlags==flags&&seenCallback==&FixtureCallback&&seenCookie==cookie&&seenCount==count&&seenSources==sources&&seenPlaying==playing;
  if(Selected(event))++selected;
  const auto posBefore=fixturePositionCalls;const auto recordsBefore=positionRecords;
  pass=pass&&positionCall(object,transform)==static_cast<Id>(object)%37U&&fixturePositionCalls==posBefore+1&&seenObject==object&&seenTransform==transform;
  pass=pass&&positionRecords-recordsBefore==(Selected(event)?1:0);
  if(!pass)std::printf("FAIL wwise_stage=ABI n=%u posts=%u positions=%u postRecords=%ld positionRecords=%ld\n",n,fixturePostCalls,fixturePositionCalls,postRecords,positionRecords);
 }
 Position previous{};pass=pass&&Mark(prior,previous)&&previous.readable&&previous.result==static_cast<Id>(prior)%37U&&std::memcmp(previous.values,transform,sizeof(transform))==0;
 pass=pass&&!ReadPosition(nullptr).readable&&postRecords==static_cast<LONG>(selected)&&positionRecords==static_cast<LONG>(selected);
 if(!pass)std::printf("FAIL wwise_stage=cache_or_counts selected=%u postRecords=%ld positionRecords=%ld\n",selected,postRecords,positionRecords);
 MH_DisableHook(post);MH_DisableHook(position);MH_RemoveHook(post);MH_RemoveHook(position);
 pass=pass&&Exact(post,postGuard,32)&&Exact(position,positionGuard,32);VirtualFree(page,0,MEM_RELEASE);
 if(pass)std::printf("PASS wwise_post_calls=40 selected=%u wwise_position_calls=41 selected_position=%ld complete_8_argument_ABI=1 zero_playingId_preserved=1 position_before_post_cached=1 unknown_position_explicit=1 foreign_detour_and_stale_guard_rejected=1 original_once_and_entry_restored=1\n",selected,positionRecords);
 return pass;
 }
}
#endif
}
