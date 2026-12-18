#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <atomic>
#include <intrin.h>
#include "Policy.h"
#include "Surface.h"
#include "Flight.h"
#include "AllyFlight.h"
#include "Momentum.h"
#include "NearCall.h"
#include "DebugAlly.h"
#include "Aim.h"
#include "TargetState.h"
#include "GameContract.generated.h"
#include "DebugContract.generated.h"
#include "../common/havok-capacity/Capacity.h"
#include "../common/minhook/include/MinHook.h"
#include "../common/CombatTelemetry/PeerNetworkIdentity.h"

namespace {
using namespace WylderGrapple;
using U=std::uintptr_t;
using Feed=void(__fastcall*)(void*,void*,const Motion*,unsigned char);
using Position=V*(__fastcall*)(void*,V*);
using Goal=bool(__fastcall*)(void*,V*);
using Scan=void(__fastcall*)(void*,unsigned char);
using Ray=bool(__fastcall*)(void*,void*,unsigned,const V*,const V*);
using ResolveBody=void*(__fastcall*)(const unsigned*);
using Integrate=void(__fastcall*)(void*,void*,void*,const V*,void*,void*,void*);
using Ground=void(__fastcall*)(void*,const V*,float);
using Output=void(__fastcall*)(void*,void*);
using Backend=int(__fastcall*)(int,void*,void*);
using TeamInfo=unsigned char*(__fastcall*)(void*,unsigned char*);
using Relation=unsigned char(__fastcall*)(const unsigned char*,const unsigned char*,int);
using WireAttach=void(__fastcall*)(void*,const std::uint64_t*,int,void*);
using ResolveActor=void*(__fastcall*)(void*,const std::uint64_t*);
using NetworkApply=void(__fastcall*)(void*,void*);
using AimHelper=void(__fastcall*)(void*,AimQuery*,const unsigned char*,unsigned char,std::uint64_t,const V*);
static unsigned char* image{};
static Feed originalFeed{};static Scan originalScan{};static Ray originalRay{};
static Integrate originalIntegrate{};static Ground originalGround{};static Output originalOutput{};
static TeamInfo originalTeam{};static Relation originalRelation{};static ClassifyTarget originalClassify{};static WireAttach originalWire{};
static NetworkApply originalNetworkApply{};
static AimHelper originalAimHelper{};
static GrappleNearCall teamCall;
static wchar_t logPath[32768],exePath[32768];
static thread_local State state;
static thread_local ScanContacts* collecting{};
static thread_local bool gateReported{};
static thread_local std::uint64_t observedFlight{};
static thread_local U observedOwner{};
static thread_local U scanCandidate{};
static thread_local unsigned char scanTeam{};
static thread_local bool traceAim{};
static thread_local unsigned aimHitCount{},aimCharacterCount{};
static SRWLOCK surfaceLock=SRWLOCK_INIT,routeLock=SRWLOCK_INIT;
static SRWLOCK flightLock=SRWLOCK_INIT;
static Flight flight;
static AllyFlight allyFlight;
static AllyFlight debugFlight;
static RescueBinding debugBinding;
static U debugLatchHook{};static std::uint64_t debugLatchHandle{};
using RescuePoll=unsigned(__cdecl*)(const RescueSnapshot*);
static RescuePoll originalRescuePoll{};
static U rescuePublisherReturn{};
static SRWLOCK rescueLock=SRWLOCK_INIT;
static RescueSnapshot rescueSnapshot;
static std::atomic<bool> debugReady{};
static Momentum momentum;
static V lastWallVelocity{};
static std::uint64_t lastWallGeneration{};
static unsigned wallHealth{};
static meter_peer::NativeReader peerReader;
static meter_peer::SteamIdentity steamIdentity;
static SRWLOCK peerLock=SRWLOCK_INIT;
static std::uint64_t nextFlight{};
static std::atomic<Backend> originalEnv{};
static std::atomic<bool> bridgeReady{};
static SurfaceCache surfaces;
struct Route {
    U physics{},owner{},hook{},proxy{};
    std::uint64_t handle{},tick{},serial{},flightGeneration{};
    V anchor{},normal{},goal{};PullFrame frame{};
    float elapsed{},rise{},snapBefore{},snapAfter{};
    V native{},submitted{},velocityAfter{},before{},after{};
    unsigned solverCalls{},snapCalls{},released{},padding{},kind{};
    unsigned reserved[3]{};
};
// Two native capsules per controlled actor: local player and the exact F6 NPC.
static Route routes[4];
static std::uint64_t nextSerial{};
static std::atomic<float> reportedElapsed{-1};
void Log(const char* message) noexcept {
    if(!logPath[0]) return;
    HANDLE f=CreateFileW(logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(f==INVALID_HANDLE_VALUE) return;
    if(GetFileSize(f,nullptr)<1024*1024) {DWORD n{};WriteFile(f,message,static_cast<DWORD>(std::strlen(message)),&n,nullptr);}
    CloseHandle(f);
}
bool Copy(U address,void* destination,std::size_t size) noexcept {
    if(address<0x10000||address>0x00007fffffffffffULL||!destination) return false;
    __try {std::memcpy(destination,reinterpret_cast<void*>(address),size);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
template<class T> bool Read(U address,T& out) noexcept {return Copy(address,&out,sizeof out);}
template<class T> bool Write(U address,const T& value) noexcept {
    if(address<0x10000||address>0x00007fffffffffffULL) return false;
    __try {std::memcpy(reinterpret_cast<void*>(address),&value,sizeof value);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
U Local() noexcept {
    U world{},primary{},over{},vt{};
    if(!Read(reinterpret_cast<U>(image)+0x3c0f0a8,world)||!world) return 0;
    (void)Read(world+0x174e8,primary);(void)Read(world+0x174f0,over);
    const U actor=over?over:primary;
    return Read(actor,vt)&&vt==reinterpret_cast<U>(image)+0x2c307f8?actor:0;
}
U Resolve(const std::uint64_t* decoded) noexcept {
    U world{};if(!Read(reinterpret_cast<U>(image)+0x3c0f0a8,world)||!world||!decoded)return 0;
    __try{return reinterpret_cast<U>(reinterpret_cast<ResolveActor>(image+0x518f30)(reinterpret_cast<void*>(world),decoded));}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
U ResolveEncoded(const std::uint64_t* encoded) noexcept {
    std::uint64_t decoded=~std::uint64_t{};
    __try{reinterpret_cast<DecodeTarget>(image+0xaec6d0)(encoded,&decoded);return Resolve(&decoded);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
}
bool PlayerLife(U actor,bool downedAllowed) noexcept {
    U vt{},modules{},battle{},battleVt{},owner{};unsigned hp{},maximum{};unsigned char nearDeath{};
    if(!Read(actor,vt)||vt!=reinterpret_cast<U>(image)+0x2c307f8||!Read(actor+0x1b8,modules)
       ||!Read(modules,battle)||!Read(battle,battleVt)||battleVt!=reinterpret_cast<U>(image)+0x2c10b88
       ||!Read(battle+8,owner)||owner!=actor||!Read(battle+0x140,hp)||!Read(battle+0x144,maximum)
       ||!maximum||hp>maximum||!Read(actor+0x710,nearDeath))return false;
    return (nearDeath==0&&hp>0)||(downedAllowed&&nearDeath==1);
}
unsigned Health(U actor) noexcept {U modules{},battle{};unsigned hp{};return Read(actor+0x1b8,modules)&&Read(modules,battle)&&Read(battle+0x140,hp)?hp:0;}
bool DownedRecipient(U actor) noexcept {
    unsigned char nearDeath{};
    return PlayerLife(actor,true)&&Read(actor+0x710,nearDeath)&&nearDeath==1&&Health(actor)==0;
}
unsigned DebugMap() noexcept {
    unsigned map=0xffffffffu;
    __try{reinterpret_cast<void(__fastcall*)(unsigned*)>(image+0x1fe1d0)(&map);}
    __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    if(!map||map==0xffffffffu){U worldMap{};(void)Read(reinterpret_cast<U>(image)+0x3c123f8,worldMap);(void)Read(worldMap+0x2c,map);}
    return map;
}
bool DebugTarget(U actor,RescueBinding* binding=nullptr) noexcept {
    if(!debugReady||!actor||actor==Local())return false;
    RescueSnapshot s{};AcquireSRWLockShared(&rescueLock);s=rescueSnapshot;ReleaseSRWLockShared(&rescueLock);
    if(!RescueReady(s,GetTickCount64()))return false;
    U world{},primary{},dataMan{},data{},profile{},vt{};unsigned npc{};std::uint64_t handle{};
    if(!Read(reinterpret_cast<U>(image)+0x3c0f0a8,world)||!Read(world+0x174e8,primary)||primary!=Local()||s.player!=primary
       ||!Read(reinterpret_cast<U>(image)+0x3c078d0,dataMan)||!Read(dataMan+8,data)||!data||s.data!=data||s.map!=DebugMap()
       ||Resolve(&s.targetHandle)!=actor||!Read(actor,vt)||vt!=reinterpret_cast<U>(image)+0x2c307f8
       ||!Read(actor+8,handle)||(handle&0xffffffffffULL)!=(s.targetHandle&0xffffffffffULL)
       ||!Read(actor+0x68,npc)||npc!=521040010u||!Read(actor+0x5a0,profile)||!profile||profile==data
       ||!DownedRecipient(actor))return false;
    float gauge{};unsigned char level{};
    if(!Read(actor+0x714,gauge)||!std::isfinite(gauge)||gauge<=0||!Read(actor+0x730,level)||level!=s.level)return false;
    __try{if(!reinterpret_cast<bool(__fastcall*)(void*)>(image+0x3d3fe0)(reinterpret_cast<void*>(actor)))return false;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    if(binding)*binding={world,s.targetHandle,s.serial};
    return true;
}
void ObserveRescue(const RescueSnapshot* input,U caller) noexcept {
    if(!debugReady||!rescuePublisherReturn||caller!=rescuePublisherReturn)return;
    RescueSnapshot s{};(void)Copy(reinterpret_cast<U>(input),&s,sizeof s);
    bool changed=false;AcquireSRWLockExclusive(&rescueLock);
    changed=s.serial!=rescueSnapshot.serial||s.state!=rescueSnapshot.state||s.targetHandle!=rescueSnapshot.targetHandle;
    rescueSnapshot=s;ReleaseSRWLockExclusive(&rescueLock);
    if(changed){char line[256]{};_snprintf_s(line,_TRUNCATE,"F6_RESCUE_OBSERVED serial=%u state=%u handle=%llx witness=%x failure=%u exception=%u\r\n",
        s.serial,s.state,static_cast<unsigned long long>(s.targetHandle),s.reserved,s.failure,s.exception);Log(line);}
}
unsigned __cdecl RescuePollHook(const RescueSnapshot* input) {
    ObserveRescue(input,reinterpret_cast<U>(_ReturnAddress()));
    return originalRescuePoll(input);
}
bool PartyFriend(U one,U two) noexcept {
    const U local=Local();if(!one||!two||one==two||(!originalTeam)||(!originalRelation)||(one!=local&&two!=local))return false;
    const U remote=one==local?two:one;U vt{},localData{},remoteData{};std::uint64_t handle{};
    if(!Read(remote,vt)||vt!=reinterpret_cast<U>(image)+0x2c307f8||!Read(remote+8,handle)
       ||!Read(local+0x5a0,localData)||!Read(remote+0x5a0,remoteData)||!localData||!remoteData||localData==remoteData)return false;
    unsigned char first{},second{};bool friendly=false;
    __try {
        originalTeam(reinterpret_cast<void*>(one),&first);originalTeam(reinterpret_cast<void*>(two),&second);
        const auto affiliation=[](U actor,unsigned char& team) noexcept {
            // Native near-death actions override the effective team to 77.
            // Recover only this authenticated player's base affiliation; an
            // arbitrary tutorial NPC or hostile player is still not a party peer.
            if(team==77&&(!DownedRecipient(actor)||!Read(actor+0x74,team)))return false;
            return team<81&&team!=6&&team!=15&&team!=77;
        };
        friendly=affiliation(one,first)&&affiliation(two,second)
            &&!originalRelation(&first,&second,0)&&!originalRelation(&second,&first,0);
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    if(!friendly)return false;
    AcquireSRWLockExclusive(&peerLock);
    if(!steamIdentity.Self())steamIdentity.Bind(GetModuleHandleW(L"steam_api64.dll"));
    const auto self=steamIdentity.Self(),id=peerReader.ResolveCached(remote,handle);
    ReleaseSRWLockExclusive(&peerLock);
    return self&&id&&id!=self;
}
bool PullTarget(U one,U two) noexcept {return (DownedRecipient(two)&&PartyFriend(one,two))||(one==Local()&&DebugTarget(two));}
AimChoice ChooseFriend(const AimQuery& query) noexcept {
    AimChoice choice{};const U local=Local();
    if(!local||!PlayerLife(local,false))return choice;
    const auto consider=[&](U actor){
        if(!actor||actor==local||!PlayerLife(actor,true)||!PullTarget(local,actor))return;
        V point{};
        __try{reinterpret_cast<Position>(image+0x3d0e80)(reinterpret_cast<void*>(actor),&point);}
        __except(EXCEPTION_EXECUTE_HANDLER){return;}
        (void)choice.Consider(actor,point,query);
    };
    RescueSnapshot rescue{};AcquireSRWLockShared(&rescueLock);rescue=rescueSnapshot;ReleaseSRWLockShared(&rescueLock);
    if(debugReady&&RescueReady(rescue,GetTickCount64())){
        const U actor=Resolve(&rescue.targetHandle);const bool ready=DebugTarget(actor);unsigned npc{},kind{};
        (void)Read(actor+0x68,npc);(void)Read(actor+0x70,kind);
        static thread_local std::uint64_t reportTick{};static thread_local unsigned reportState{};static thread_local bool reportReady{};
        const auto now=GetTickCount64();
        if(reportState!=rescue.state||reportReady!=ready||now-reportTick>=1000){
            char line[256]{};_snprintf_s(line,_TRUNCATE,"F6_TARGET_GATE state=%u actor=%llx ready=%u npc_field68=%u kind_field70=%u raw=%llx\r\n",
                rescue.state,static_cast<unsigned long long>(actor),ready?1u:0u,npc,kind,static_cast<unsigned long long>(rescue.targetHandle));Log(line);
            reportState=rescue.state;reportReady=ready;reportTick=now;
        }
        if(ready)consider(actor);
    }
    // The same native PlayerIns collection consumed by 5197e0. Keep virtual
    // access so the installed co-op provider can retain its expanded roster.
    U world{},vtable{},countFn{},atFn{};
    if(Read(reinterpret_cast<U>(image)+0x3c0f0a8,world)&&Read(world+0x9a40,vtable)&&Read(vtable,countFn)&&Read(vtable+0x10,atFn)&&countFn&&atFn){
        int count{};
        __try{count=reinterpret_cast<int(__fastcall*)(void*)>(countFn)(reinterpret_cast<void*>(world+0x9a40));}
        __except(EXCEPTION_EXECUTE_HANDLER){count=-1;}
        if(count>=0&&count<=32)for(int i=0;i<count;++i){
            U actor{};
            __try{actor=reinterpret_cast<U(__fastcall*)(void*,int)>(atFn)(reinterpret_cast<void*>(world+0x9a40),i);}
            __except(EXCEPTION_EXECUTE_HANDLER){break;}
            consider(actor);
        }
    }
    return choice;
}
void __fastcall AimHelperHook(void* opaque,AimQuery* query,const unsigned char* sourceTeam,unsigned char useAimIdentity,std::uint64_t rawAimHandle,const V* aimPoint) {
    AimQuery before{};
    if(!collecting||!Copy(reinterpret_cast<U>(query),&before,sizeof before)){
        originalAimHelper(opaque,query,sourceTeam,useAimIdentity,rawAimHandle,aimPoint);return;
    }
    const U explicitActor=useAimIdentity?Resolve(&rawAimHandle):0;
    if(explicitActor&&!PullTarget(Local(),explicitActor)){
        originalAimHelper(opaque,query,sourceTeam,useAimIdentity,rawAimHandle,aimPoint);return;
    }
    const auto choice=ChooseFriend(before);
    if(choice.actor){
        AimQuery redirected=before;redirected.delta=choice.delta;redirected.valid=0;redirected.target=~std::uint64_t{};
        ScanContacts scratch{};auto* previous=collecting;const U previousCandidate=scanCandidate;const auto previousTeam=scanTeam;
        collecting=&scratch;const bool previousTrace=traceAim;traceAim=true;aimHitCount=aimCharacterCount=0;
        originalAimHelper(opaque,&redirected,sourceTeam,useAimIdentity,rawAimHandle,aimPoint);
        collecting=previous;scanCandidate=previousCandidate;scanTeam=previousTeam;traceAim=previousTrace;
        const U hit=redirected.valid?Resolve(&redirected.target):0;
        const bool selected=hit==choice.actor&&PullTarget(Local(),hit);
        static thread_local U lastChoice{};static thread_local bool lastSelected{};static thread_local std::uint64_t reported{};
        const auto now=GetTickCount64();
        if(lastChoice!=choice.actor||lastSelected!=selected||now-reported>=1000){
            char line[352]{};_snprintf_s(line,_TRUNCATE,"ALLY_AIM actor=%llx range=%.3f cosine=%.5f collector_hits=%u character_hits=%u native_hit=%llx raw_hit=%llx selected=%u original_ray_fallback=%u\r\n",
                static_cast<unsigned long long>(choice.actor),choice.distance,1.0f-choice.score,aimHitCount,aimCharacterCount,static_cast<unsigned long long>(hit),
                static_cast<unsigned long long>(redirected.target),selected?1u:0u,selected?0u:1u);Log(line);
            lastChoice=choice.actor;lastSelected=selected;reported=now;
        }
        if(selected){
            // Preserve the original start/delta for the scanner's later terrain
            // fallback. All adopted result bytes came from the native helper.
            (void)Copy(reinterpret_cast<U>(&redirected)+0x20,reinterpret_cast<unsigned char*>(query)+0x20,0x60);return;
        }
    }
    originalAimHelper(opaque,query,sourceTeam,useAimIdentity,rawAimHandle,aimPoint);
}
unsigned char* __fastcall TeamHook(void* actor,unsigned char* output) {
    auto* result=originalTeam(actor,output);
    if(collecting&&result){scanCandidate=reinterpret_cast<U>(actor);scanTeam=*result;}
    return result;
}
unsigned char __fastcall RelationHook(const unsigned char* one,const unsigned char* two,int mode) {
    const auto result=originalRelation(one,two,mode);
    if(result||!collecting||reinterpret_cast<U>(_ReturnAddress())!=reinterpret_cast<U>(image)+0x445447
       ||!two||*two!=scanTeam||!PlayerLife(scanCandidate,true)||!PullTarget(Local(),scanCandidate))return result;
    return 1;
}
unsigned __fastcall ClassifyHook(void* module,const std::uint64_t* handle) {
    const unsigned result=originalClassify(module,handle);U owner{};
    if(!Read(reinterpret_cast<U>(module)+8,owner)||owner!=Local()||!handle||((*handle>>28)&15)!=1)return result;
    return PullTarget(owner,Resolve(handle))?21u:result;
}
bool FindSurface(U hook,std::uint64_t handle,V point,V& normal) noexcept {
    AcquireSRWLockShared(&surfaceLock);
    const bool found=surfaces.Find(hook,handle,point,GetTickCount64(),normal);
    ReleaseSRWLockShared(&surfaceLock);return found;
}
bool BodyHandle(unsigned body,std::uint64_t& handle) noexcept {
    __try {
        const U proxy=reinterpret_cast<U>(reinterpret_cast<ResolveBody>(image+0xdb1590)(&body));
        U user{};
        if(!Read(proxy+0x10,user)||!Read(user+8,handle)) return false;
        const unsigned kind=static_cast<unsigned>(handle)>>28;
        return kind==0||kind==6||kind==8;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
void __fastcall ScanHook(void* module,unsigned char debugDraw) {
    const U hook=reinterpret_cast<U>(module);U owner{},vt{};
    if(!Read(hook+8,owner)||owner!=Local()||!Read(hook,vt)||vt!=reinterpret_cast<U>(image)+0x2c123e8) {
        originalScan(module,debugDraw);return;
    }
    ScanContacts contacts;auto* previous=collecting;const U previousCandidate=scanCandidate;const auto previousTeam=scanTeam;collecting=&contacts;scanCandidate=0;
    originalScan(module,debugDraw);collecting=previous;scanCandidate=previousCandidate;scanTeam=previousTeam;
    if(debugReady){
        RescueSnapshot rescue{};AcquireSRWLockShared(&rescueLock);rescue=rescueSnapshot;ReleaseSRWLockShared(&rescueLock);
        unsigned char previewValid{},latched{};std::uint64_t encoded{};
        if(RescueReady(rescue,GetTickCount64())&&Read(hook+0x21,previewValid)&&Read(hook+0x28,encoded)){
            static thread_local std::uint64_t lastEncoded{},lastReport{};const auto now=GetTickCount64();
            if(lastEncoded!=encoded||now-lastReport>=1000){
                (void)Read(hook+0x71,latched);const U actor=previewValid?ResolveEncoded(&encoded):0;
                char line[288]{};_snprintf_s(line,_TRUNCATE,"F6_PREVIEW valid=%u encoded=%llx resolved=%llx expected_raw=%llx same_target=%u native_latched=%u\r\n",
                    previewValid,static_cast<unsigned long long>(encoded),static_cast<unsigned long long>(actor),static_cast<unsigned long long>(rescue.targetHandle),
                    actor&&actor==Resolve(&rescue.targetHandle)?1u:0u,latched);Log(line);lastEncoded=encoded;lastReport=now;
            }
        }
    }
    unsigned char valid{};std::uint64_t handle{};V point{},normal{};
    if(!Read(hook+0x21,valid)||!valid||!Read(hook+0x28,handle)||!Read(hook+0x50,point)
       ||!contacts.Selected(handle,point,normal)) return;
    AcquireSRWLockExclusive(&surfaceLock);
    V old{};const auto now=GetTickCount64();
    const bool changed=!surfaces.Find(hook,handle,point,now,old)||Length(Minus(old,normal))>0.02f;
    surfaces.Store(hook,{point,normal,handle},now);
    ReleaseSRWLockExclusive(&surfaceLock);
    if(changed) {
        char line[256]{};
        _snprintf_s(line,_TRUNCATE,"ORIGINAL_CONTACT handle=%llx point=%.3f,%.3f,%.3f normal=%.3f,%.3f,%.3f wall=%u\r\n",
            static_cast<unsigned long long>(handle),point.x,point.y,point.z,normal.x,normal.y,normal.z,WallNormal(normal)?1u:0u);
        Log(line);
    }
}
bool __fastcall RayHook(void* query,void* collector,unsigned filter,const V* from,const V* delta) {
    const bool result=originalRay(query,collector,filter,from,delta);
    if(!collecting) return result;
    int count{};U data{};
    if(!Read(reinterpret_cast<U>(collector)+0xc,count)||count<0||count>64
       ||!Read(reinterpret_cast<U>(collector)+0x30,data)) {collecting->overflow=true;return result;}
    if(traceAim)aimHitCount=static_cast<unsigned>(count);
    for(int i=0;i<count;++i) {
        const U hit=data+static_cast<U>(i)*0x70;Contact contact{};unsigned body{};
        if(Read(hit,contact.point)&&Read(hit+0x10,contact.normal)&&Read(hit+0x48,body)){
            if(traceAim){
                __try{unsigned short kind{};const U proxy=reinterpret_cast<U>(reinterpret_cast<ResolveBody>(image+0xdb1590)(&body));
                    if(Read(proxy+8,kind)&&kind==2)++aimCharacterCount;}
                __except(EXCEPTION_EXECUTE_HANDLER){}
            }
            if(BodyHandle(body,contact.handle))collecting->Add(contact);
        }
    }
    return result;
}
void LogFlightEnd(const char* reason,const Flight& ended) noexcept {
    char line[256]{};
    _snprintf_s(line,_TRUNCATE,"WALL_FLIGHT_END reason=%s generation=%llu t=%.3f remaining=%.3f pos=%.3f,%.3f,%.3f\r\n",
        reason,static_cast<unsigned long long>(ended.generation),ended.plan.elapsed,ended.lastDistance,
        ended.target.position.x,ended.target.position.y,ended.target.position.z);
    Log(line);
}
void EndFlight(U actor,std::uint64_t token,const char* reason) noexcept {
    Flight ended{};bool changed=false;
    AcquireSRWLockExclusive(&flightLock);
    changed=flight.Cancel(actor,token);if(changed) ended=flight;
    if(momentum.owner==actor&&momentum.generation==token)momentum.active=false;
    ReleaseSRWLockExclusive(&flightLock);
    if(changed) LogFlightEnd(reason,ended);
}
void ReleaseFlight(U actor,std::uint64_t token) noexcept {
    const auto now=GetTickCount64();const auto hp=Health(actor);Flight ended{};bool changed=false,carry=false;
    AcquireSRWLockExclusive(&flightLock);
    const bool eligible=flight.Fresh(actor,now)&&flight.generation==token&&flight.plan.elapsed>0
        &&flight.blockedTime<.30f&&lastWallGeneration==token&&hp&&hp==wallHealth;
    changed=flight.Cancel(actor,token);
    if(changed){
        ended=flight;
        if(eligible){momentum.Arm(actor,token,lastWallVelocity,now,hp);carry=momentum.active;}
    }
    ReleaseSRWLockExclusive(&flightLock);
    if(changed){LogFlightEnd("HKS_NATIVE_DETACH",ended);Log(carry?"WALL_DETACH_FORWARD_CARRY native_gravity=1\r\n":"WALL_DETACH_NO_CARRY health_collision_or_missing_solve=1\r\n");}
}
bool CurrentHook(U actor,U& hook) noexcept {
    U modules{},vt{};
    return Read(actor+0x1b8,modules)&&Read(modules+0x138,hook)&&Read(hook,vt)&&vt==reinterpret_cast<U>(image)+0x2c123e8;
}
void ArmDebugFromLocalLatch() noexcept {
    const U source=Local();U sourceHook{};unsigned char latched{},valid{};std::uint64_t recipient{},sourceHandle{};
    if(!source||!CurrentHook(source,sourceHook)||!Read(sourceHook+0x70,valid)||!Read(sourceHook+0x71,latched)||!valid||!latched){
        AcquireSRWLockExclusive(&flightLock);debugLatchHook=0;debugLatchHandle=0;ReleaseSRWLockExclusive(&flightLock);return;
    }
    if(!PlayerLife(source,false)||!Read(source+8,sourceHandle)||!Read(sourceHook+0x78,recipient))return;
    const U owner=ResolveEncoded(&recipient);RescueBinding binding{};
    if(!DebugTarget(owner,&binding))return;
    V position{},sourcePosition{};
    __try{
        reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(owner),&position);
        reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(source),&sourcePosition);
    }__except(EXCEPTION_EXECUTE_HANDLER){return;}
    bool armed=false;std::uint64_t generation{};
    AcquireSRWLockExclusive(&flightLock);
    if(debugLatchHook!=sourceHook||debugLatchHandle!=recipient){
        debugLatchHook=sourceHook;debugLatchHandle=recipient;
        generation=nextFlight+1;
        armed=debugFlight.Arm(owner,source,sourceHook,sourceHandle,position,sourcePosition,GetTickCount64(),generation);
        if(armed){nextFlight=generation;debugBinding=binding;}
    }
    ReleaseSRWLockExclusive(&flightLock);
    if(armed){char line[256]{};_snprintf_s(line,_TRUNCATE,"F6_ALLY_PULL generation=%llu serial=%u recipient=%llx source=%llx range=%.3f local_authority=1\r\n",
        static_cast<unsigned long long>(generation),binding.serial,static_cast<unsigned long long>(owner),static_cast<unsigned long long>(source),Length(Minus(position,sourcePosition)));Log(line);}
}
void ArmFromSource(U source) noexcept {
    const U owner=Local();U sourceHook{};std::uint64_t encoded{};
    if(!PartyFriend(owner,source)||!DownedRecipient(owner)||!PlayerLife(source,false)||!CurrentHook(source,sourceHook)||!Read(source+8,encoded))return;
    std::uint64_t recipient{};unsigned char latched{};
    if(!Read(sourceHook+0x71,latched)||!latched||!Read(sourceHook+0x78,recipient)||ResolveEncoded(&recipient)!=owner)return;
    V position{},sourcePosition{};
    __try {
        reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(owner),&position);
        reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(source),&sourcePosition);
    } __except(EXCEPTION_EXECUTE_HANDLER){return;}
    bool armed=false;std::uint64_t generation{};
    AcquireSRWLockExclusive(&flightLock);
    if(!(allyFlight.source==source&&(allyFlight.active||GetTickCount64()-allyFlight.started<600))) {
        generation=nextFlight+1;armed=allyFlight.Arm(owner,source,sourceHook,encoded,position,sourcePosition,GetTickCount64(),generation);
        if(armed){nextFlight=generation;flight.active=false;flight.finished=true;momentum.active=false;}
    }
    ReleaseSRWLockExclusive(&flightLock);
    if(armed){char line[320]{};_snprintf_s(line,_TRUNCATE,"ALLY_PULL generation=%llu native_hook_received=1 source=%llx local=%llx downed_only=1 range=%.3f\r\n",
        static_cast<unsigned long long>(generation),static_cast<unsigned long long>(source),static_cast<unsigned long long>(owner),Length(Minus(position,sourcePosition)));Log(line);}
}
void __fastcall WireHook(void* module,const std::uint64_t* sourceHandle,int bone,void* transform) {
    originalWire(module,sourceHandle,bone,transform);U owner{};
    if(Read(reinterpret_cast<U>(module)+8,owner)&&owner==Local()&&sourceHandle)ArmFromSource(ResolveEncoded(sourceHandle));
    else if(sourceHandle&&ResolveEncoded(sourceHandle)==Local()&&DebugTarget(owner))ArmDebugFromLocalLatch();
}
void __fastcall NetworkApplyHook(void* module,void* packet) {
    originalNetworkApply(module,packet);U source{};
    if(Read(reinterpret_cast<U>(module)+8,source)&&source!=Local())ArmFromSource(source);
}
bool SampleAlly(U actor,V position,float dt,PullFrame& frame,U& sourceHook,std::uint64_t& token,V& goal) noexcept {
    AllyFlight snapshot{};AcquireSRWLockShared(&flightLock);snapshot=allyFlight;ReleaseSRWLockShared(&flightLock);
    if(!snapshot.active||snapshot.owner!=actor)return false;
    U current{};std::uint64_t currentHandle{};
    const bool valid=PartyFriend(actor,snapshot.source)&&DownedRecipient(actor)&&PlayerLife(snapshot.source,false)
        &&CurrentHook(snapshot.source,current)&&current==snapshot.hook&&Read(snapshot.source+8,currentHandle)&&currentHandle==snapshot.sourceHandle;
    V sourcePosition{};
    if(valid){__try{reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(snapshot.source),&sourcePosition);}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}}
    bool active=false;AcquireSRWLockExclusive(&flightLock);
    if(allyFlight.generation==snapshot.generation&&allyFlight.active){
        if(valid)active=allyFlight.Step(position,sourcePosition,dt,GetTickCount64(),frame);
        else allyFlight.active=false;
        if(active){sourceHook=allyFlight.hook;token=allyFlight.generation;goal=allyFlight.goal;}
    }
    ReleaseSRWLockExclusive(&flightLock);return active;
}
bool SampleDebug(U actor,V position,float dt,PullFrame& frame,U& sourceHook,std::uint64_t& token,V& goal) noexcept {
    AllyFlight snapshot{};RescueBinding expected{};
    AcquireSRWLockShared(&flightLock);snapshot=debugFlight;expected=debugBinding;ReleaseSRWLockShared(&flightLock);
    if(!snapshot.active||snapshot.owner!=actor)return false;
    RescueBinding currentBinding{};U hook{};std::uint64_t handle{};
    const bool valid=DebugTarget(actor,&currentBinding)&&currentBinding.Same(expected)&&snapshot.source==Local()&&PlayerLife(snapshot.source,false)
        &&CurrentHook(snapshot.source,hook)&&hook==snapshot.hook&&Read(snapshot.source+8,handle)&&handle==snapshot.sourceHandle;
    V sourcePosition{};
    if(valid){__try{reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(snapshot.source),&sourcePosition);}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}}
    bool active=false;AcquireSRWLockExclusive(&flightLock);
    if(debugFlight.generation==snapshot.generation&&debugFlight.active){
        if(valid)active=debugFlight.Step(position,sourcePosition,dt,GetTickCount64(),frame);else debugFlight.active=false;
        if(active){sourceHook=debugFlight.hook;token=debugFlight.generation;goal=debugFlight.goal;}
    }
    ReleaseSRWLockExclusive(&flightLock);
    if(!valid)Log("F6_ALLY_PULL_END reason=TARGET_OR_SCOPE_INVALID\r\n");
    return active;
}
bool TargetForHks(U actor,Input& in,U& hook) noexcept {
    __try {
        const U base=reinterpret_cast<U>(image);
        if(!actor||actor!=Local()||!CurrentHook(actor,hook)) return false;
        in.owner=actor;in.local=in.pulling=true;
        reinterpret_cast<Position>(base+0x3d0e60)(reinterpret_cast<void*>(actor),&in.position);
        in.targetValid=reinterpret_cast<Goal>(base+0x4470a0)(reinterpret_cast<void*>(hook),&in.anchor);
        if(!in.targetValid) return false;
        in.hitType=LatchedHit(reinterpret_cast<DecodeTarget>(base+0xaec6d0),
            reinterpret_cast<ClassifyTarget>(base+0x448400),reinterpret_cast<void*>(hook));
        if((in.hitType!=1&&in.hitType!=11)||!Read(hook+0x78,in.handle)) return false;
        in.surfaceValid=FindSurface(hook,in.handle,in.anchor,in.normal);
        return in.surfaceValid&&WallNormal(in.normal);
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
std::uint64_t Heartbeat(U actor) noexcept {
    if(!bridgeReady||actor!=Local()) return 0;
    const auto now=GetTickCount64();Input target{};U hook{};bool retained=false;
    AcquireSRWLockShared(&flightLock);
    if(flight.target.owner==actor&&now>=flight.heartbeat&&now-flight.heartbeat<=150) {
        target=flight.target;hook=flight.hook;retained=true;
    }
    ReleaseSRWLockShared(&flightLock);
    U current{};
    if(retained) {if(!CurrentHook(actor,current)||current!=hook)return 0;}
    else if(!TargetForHks(actor,target,hook)) return 0;
    AcquireSRWLockExclusive(&flightLock);
    const auto previousGeneration=flight.generation;
    const bool active=flight.Pulse(target,hook,now,nextFlight+1);
    if(active){nextFlight=flight.generation;momentum.active=false;if(flight.generation!=previousGeneration)wallHealth=Health(actor);}
    const auto token=active?flight.generation:0;
    ReleaseSRWLockExclusive(&flightLock);return token;
}
bool LiveFlight(U actor,std::uint64_t token=0) noexcept {
    bool active=false;AcquireSRWLockShared(&flightLock);
    active=bridgeReady&&flight.Fresh(actor,GetTickCount64())&&(!token||token==flight.generation);
    ReleaseSRWLockShared(&flightLock);return active;
}
int __fastcall EnvDispatch(int query,void* lua,void* actor) noexcept {
    const U owner=reinterpret_cast<U>(actor);
    if(query==9904) {
        observedOwner=owner;observedFlight=Heartbeat(owner);return observedFlight?1:0;
    }
    if(query==9905) {
        if(owner==observedOwner&&owner==Local()) {
            bool detach=false;const auto backend=originalEnv.load();
            // Both HKS callers pass an explicit effect argument. Reuse the
            // original argument reader: 700530 only for native detachment,
            // zero for passive/action cancellation. Query 411 has no arguments;
            // query 1116 reads the same effect argument as native GetSpEffectID.
            if(backend&&lua){__try{detach=backend(411,lua,actor)==1&&backend(1116,lua,actor)==1;}
                __except(EXCEPTION_EXECUTE_HANDLER){detach=false;}}
            if(detach)ReleaseFlight(owner,observedFlight);
            else EndFlight(owner,observedFlight,"HKS_CANCEL_OR_DAMAGE");
        }
        return 0;
    }
    if(query==9906) return owner==Local()&&LiveFlight(owner)?1:0;
    const auto backend=originalEnv.load();return backend?backend(query,lua,actor):0;
}
bool Sample(void* physics,void* time,Input& in,U& hook,std::uint64_t& handle,std::uint64_t& token,PullFrame& frame,bool& first,const char*& reason) noexcept {
    U current{};
    if(!Read(reinterpret_cast<U>(physics)+8,in.owner)||!in.owner) return false;
    in.local=in.owner==Local();
    if(!in.local)return false;
    if(!CurrentHook(in.owner,current)||!Read(reinterpret_cast<U>(time)+8,in.dt)) {reason="INVALID_MODULE_OR_TIME";return false;}
    __try {reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(in.owner),&in.position);}
    __except(EXCEPTION_EXECUTE_HANDLER) {reason="POSITION_UNAVAILABLE";return false;}
    const auto position=in.position;const float dt=in.dt;Flight ended{};bool wasActive=false,active=false;
    AcquireSRWLockExclusive(&flightLock);
    wasActive=flight.active;
    if(bridgeReady&&flight.hook==current) {
        first=!flight.plan.announced;
        active=flight.Step(in.owner,position,dt,GetTickCount64(),frame);
        if(active) {
            flight.plan.announced=true;state=flight.plan;in=flight.target;in.position=position;in.dt=dt;
            hook=flight.hook;handle=in.handle;token=flight.generation;
        }
    } else if(flight.active) {flight.active=false;flight.finished=true;}
    if(wasActive&&!active) ended=flight;
    ReleaseSRWLockExclusive(&flightLock);
    if(wasActive&&!active)LogFlightEnd("HEARTBEAT_TIMEOUT_OR_CONTROL_LIMIT",ended);
    if(!active)reason="NO_ACTIVE_WALL_HEARTBEAT";
    return active;
}
bool StillPulling(const Route& route) noexcept {
    const auto now=GetTickCount64();
    if(!route.proxy||now<route.tick||now-route.tick>150) return false;
    if(route.kind==4){
        RescueBinding binding{};if(!DebugTarget(route.owner,&binding))return false;
        bool active=false;AcquireSRWLockShared(&flightLock);
        active=debugFlight.active&&debugFlight.owner==route.owner&&debugFlight.source==Local()&&debugFlight.generation==route.flightGeneration&&binding.Same(debugBinding);
        ReleaseSRWLockShared(&flightLock);return active;
    }
    if(route.owner!=Local())return false;
    if(route.kind==2){if(!DownedRecipient(route.owner))return false;bool active=false;AcquireSRWLockShared(&flightLock);active=allyFlight.active&&allyFlight.owner==route.owner&&allyFlight.generation==route.flightGeneration;ReleaseSRWLockShared(&flightLock);return active;}
    if(route.kind==3){bool active=false;AcquireSRWLockShared(&flightLock);active=momentum.Fresh(route.owner,now)&&momentum.generation==route.flightGeneration;ReleaseSRWLockShared(&flightLock);return active;}
    U hook{};
    return CurrentHook(route.owner,hook)&&hook==route.hook&&WallNormal(route.normal)&&LiveFlight(route.owner,route.flightGeneration);
}
bool GetRoute(U physics,U proxy,Route& out) noexcept {
    bool found=false;AcquireSRWLockShared(&routeLock);
    for(const auto& route:routes) if(route.proxy&&((physics&&physics==route.physics)||(proxy&&proxy==route.proxy))) {out=route;found=true;break;}
    ReleaseSRWLockShared(&routeLock);return found&&StillPulling(out);
}
void ClearRoutes(U physics) noexcept {
    AcquireSRWLockExclusive(&routeLock);
    for(auto& route:routes) if(route.physics==physics) route={};
    ReleaseSRWLockExclusive(&routeLock);
}
void __fastcall FeedHook(void* physics,void* time,const Motion* motion,unsigned char mode) {
    Input input{};PullFrame frame{};U hook{};std::uint64_t handle{},token{};bool first=false;
    const char* reason="UNRELATED_ACTOR";
    bool active=Sample(physics,time,input,hook,handle,token,frame,first,reason);V allyGoal{};bool ally=false,coasting=false,debug=false;
    if(input.local)ArmDebugFromLocalLatch();
    else if(input.owner){
        bool owned=false;AcquireSRWLockShared(&flightLock);owned=debugFlight.active&&debugFlight.owner==input.owner;ReleaseSRWLockShared(&flightLock);
        if(owned&&Read(reinterpret_cast<U>(time)+8,input.dt)){
            __try{reinterpret_cast<Position>(image+0x3d0e60)(reinterpret_cast<void*>(input.owner),&input.position);}
            __except(EXCEPTION_EXECUTE_HANDLER){input.dt=0;}
            debug=SampleDebug(input.owner,input.position,input.dt,frame,hook,token,allyGoal);active=debug;
        }
    }
    if(!active&&input.local){ally=SampleAlly(input.owner,input.position,input.dt,frame,hook,token,allyGoal);active=ally;}
    if(!active&&input.local){
        AcquireSRWLockExclusive(&flightLock);
        momentum.CheckHealth(Health(input.owner));
        coasting=momentum.Step(input.owner,input.dt,GetTickCount64(),frame);
        if(coasting){token=momentum.generation;active=true;}
        ReleaseSRWLockExclusive(&flightLock);
    }
    originalFeed(physics,time,motion,mode);
    if(!active) {
        if(input.local||input.owner) {
            ClearRoutes(reinterpret_cast<U>(physics));
            if(input.local)state={};
        }
        return;
    }
    if(first&&!ally&&!coasting&&!debug) {
        state.announced=true;gateReported=false;reportedElapsed=-1;
        char line[384]{};
        _snprintf_s(line,_TRUNCATE,"WALL_PULL generation=%llu actor=%llx normal=%.3f,%.3f,%.3f from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f max_speed=20.000 eased=1\r\n",
            static_cast<unsigned long long>(token),static_cast<unsigned long long>(input.owner),input.normal.x,input.normal.y,input.normal.z,
            input.position.x,input.position.y,input.position.z,state.goal.x,state.goal.y,state.goal.z);
        Log(line);
    }
    Route pending[2]{};
    for(unsigned i=0;i<2;++i) {
        U controller{},proxy{};
        if(!Read(reinterpret_cast<U>(physics)+0x98+i*8,controller)||!Read(controller+0x88,proxy)||!proxy) continue;
        pending[i].physics=reinterpret_cast<U>(physics);pending[i].proxy=proxy;
        pending[i].owner=input.owner;pending[i].hook=hook;pending[i].handle=handle;
        pending[i].flightGeneration=token;pending[i].goal=ally||debug?allyGoal:state.goal;pending[i].kind=debug?4u:(ally?2u:(coasting?3u:1u));
        pending[i].padding=!ally&&!coasting&&!debug&&state.cresting?1u:0u;
        pending[i].anchor=input.anchor;pending[i].normal=input.normal;pending[i].frame=frame;
        pending[i].elapsed=state.elapsed;pending[i].tick=GetTickCount64();
    }
    AcquireSRWLockExclusive(&routeLock);
    const unsigned lane=debug?2u:0u;
    for(unsigned i=0;i<2;++i) {pending[i].serial=++nextSerial;routes[lane+i]=pending[i];}
    ReleaseSRWLockExclusive(&routeLock);
}
void __fastcall IntegrateHook(void* proxy,void* time,void* support,const V* gravity,void* cast,void* start,void* context) {
    Route route{};V native{},submitted{},before{};const U p=reinterpret_cast<U>(proxy);
    const bool active=GetRoute(0,p,route)&&Read(p+0xb0,native)&&Read(p+0x80,before)
        &&(route.kind==3?CarryMomentum(route.frame,native,submitted):RedirectVelocity(route.frame,native,submitted,route.kind==1))&&Write(p+0xb0,submitted);
    // Real consuming step, after support checks and the queued velocity copy.
    // Preserve shape casts, contact solver, listeners, and world integration.
    originalIntegrate(proxy,time,support,gravity,cast,start,context);
    if(!active) return;
    V after{},velocity{};(void)Read(p+0x80,after);(void)Read(p+0xb0,velocity);
    float margin{};
    if(Read(route.physics+0x110,margin)&&std::isfinite(margin)&&margin>=0) {
        V feet=after;feet.y-=margin;
        if((route.kind==2||route.kind==4)&&Length(Minus(feet,route.goal))<=.25f) {
            velocity={0,0,0,velocity.w};(void)Write(p+0xb0,velocity);
        }
    }
    AcquireSRWLockExclusive(&routeLock);
    for(auto& current:routes) if(current.proxy==p&&current.serial==route.serial) {
        current.native=native;current.submitted=submitted;current.before=before;current.after=after;
        current.velocityAfter=velocity;current.rise=after.y-before.y;++current.solverCalls;
    }
    ReleaseSRWLockExclusive(&routeLock);
}
void __fastcall GroundHook(void* physics,const V* candidate,float margin) {
    originalGround(physics,candidate,margin);
    Route route{};const U p=reinterpret_cast<U>(physics);float offset{};
    if(!GetRoute(p,0,route)||route.kind==3||!route.solverCalls||!Read(p+0x11c,offset)) return;
    const float before=offset;
    const bool movingCrest=route.padding&&Length(Minus(route.after,route.before))>0.00001f;
    bool release=ReleaseDownwardAdhesion(true,route.submitted.y,route.rise,margin,offset,movingCrest);
    if(release&&!Write(p+0x11c,offset)) {release=false;offset=before;}
    if(release) {
        const unsigned char airborne=0;(void)Write(p+0x92,airborne);(void)Write(p+0x1e5,airborne);
    }
    AcquireSRWLockExclusive(&routeLock);
    for(auto& current:routes) if(current.physics==p&&current.serial==route.serial) {
        current.snapBefore=before;current.snapAfter=offset;++current.snapCalls;if(release)++current.released;
    }
    ReleaseSRWLockExclusive(&routeLock);
}
void __fastcall OutputHook(void* physics,void* time) {
    originalOutput(physics,time);
    Route route{};const U p=reinterpret_cast<U>(physics);
    if(!GetRoute(p,0,route)) return;
    V position{};unsigned char grounded{};float gravityScale{};
    (void)Read(p+0x70,position);(void)Read(p+0x92,grounded);(void)Read(p+0x1e0,gravityScale);
    // 46d850 can seed the next native gravity step from physics+130 instead
    // of the collision proxy. 46f8b0 stores that unprojected world velocity
    // before our late solver correction. Keep its Y history in step with the
    // actual collision solve so a wall ascent cannot bank terminal fall speed.
    // Native gravity, horizontal input/history and all unrelated routes remain native.
    if((route.kind==1||route.kind==3)&&route.solverCalls&&Finite(route.velocityAfter))
        (void)Write(p+0x134,route.velocityAfter.y);
    bool ended=false;Flight completed{};
    AcquireSRWLockExclusive(&flightLock);
    if(route.kind==3&&momentum.generation==route.flightGeneration&&momentum.active){
        momentum.Observe(grounded!=0,route.submitted,route.velocityAfter);
    }else if(route.kind==4&&debugFlight.generation==route.flightGeneration&&debugFlight.active){
        ended=debugFlight.Observe(position,route.frame.dt);
        if(ended){char line[224]{};_snprintf_s(line,_TRUNCATE,"F6_ALLY_PULL_END reason=%s t=%.3f remaining=%.3f\r\n",debugFlight.blockedTime>=.35f?"COLLISION_BLOCKED":"ARRIVED",debugFlight.elapsed,debugFlight.lastDistance);Log(line);}
    }else if(route.kind==2&&allyFlight.generation==route.flightGeneration&&allyFlight.active){
        ended=allyFlight.Observe(position,route.frame.dt);
        if(ended){char line[224]{};_snprintf_s(line,_TRUNCATE,"ALLY_PULL_END reason=%s t=%.3f remaining=%.3f\r\n",allyFlight.blockedTime>=.35f?"COLLISION_BLOCKED":"ARRIVED",allyFlight.elapsed,allyFlight.lastDistance);Log(line);}
    }else if(route.kind==1&&flight.generation==route.flightGeneration&&flight.active) {
        if(route.solverCalls&&!route.frame.arrived){lastWallVelocity=route.velocityAfter;lastWallGeneration=route.flightGeneration;}
        ended=flight.Observe(position,route.frame.dt);flight.target.position=position;
        if(ended){
            completed=flight;
            if(completed.blockedTime<.30f&&lastWallGeneration==route.flightGeneration){
                momentum.Arm(route.owner,route.flightGeneration,lastWallVelocity,GetTickCount64(),Health(route.owner));
                if(momentum.active){char line[192]{};_snprintf_s(line,_TRUNCATE,"WALL_MOMENTUM_BEGIN velocity_xz=%.3f,%.3f native_vertical_and_gravity=1 duration=0.850\r\n",momentum.velocity.x,momentum.velocity.z);Log(line);}
            }
        }
    }
    ReleaseSRWLockExclusive(&flightLock);
    if(route.kind==4){
        static thread_local std::uint64_t generation{};static thread_local float elapsed=-1;
        float current{};AcquireSRWLockShared(&flightLock);current=debugFlight.elapsed;ReleaseSRWLockShared(&flightLock);
        if(generation!=route.flightGeneration||current-elapsed>=.15f||ended){
            char line[320]{};_snprintf_s(line,_TRUNCATE,"F6_ALLY_PHYSICS generation=%llu t=%.3f pos=%.3f,%.3f,%.3f solver_calls=%u requested=%.3f,%.3f,%.3f solved_rise=%.5f grounded=%u\r\n",
                static_cast<unsigned long long>(route.flightGeneration),current,position.x,position.y,position.z,route.solverCalls,
                route.submitted.x,route.submitted.y,route.submitted.z,route.rise,grounded);Log(line);generation=route.flightGeneration;elapsed=current;
        }
    }
    if(route.kind==1&&(ended||route.elapsed-reportedElapsed>=.10f)) {
      reportedElapsed=route.elapsed;char line[896]{};
      U modules{},request{};std::uint64_t flags{};
      if(Read(route.owner+0x1b8,modules)&&Read(modules+8,request))(void)Read(request+0x58,flags);
      _snprintf_s(line,_TRUNCATE,"PHYSICS_RESULT t=%.3f remaining=%.3f crest_phase=%u native_pull=%u pos=%.3f,%.3f,%.3f solver_calls=%u incoming=%.3f,%.3f,%.3f requested=%.3f,%.3f,%.3f solved_velocity=%.3f,%.3f,%.3f capsule_y=%.5f->%.5f rise=%.5f ground_calls=%u snap=%.5f->%.5f released=%u grounded=%u gravity_scale=%.3f\r\n",
        route.elapsed,Length(Minus(route.goal,position)),route.padding,(flags&(1ULL<<53))?1u:0u,
        position.x,position.y,position.z,route.solverCalls,route.native.x,route.native.y,route.native.z,
        route.submitted.x,route.submitted.y,route.submitted.z,route.velocityAfter.x,route.velocityAfter.y,route.velocityAfter.z,
        route.before.y,route.after.y,route.rise,route.snapCalls,route.snapBefore,route.snapAfter,route.released,static_cast<unsigned>(grounded),gravityScale);
      Log(line);
    }
    if(ended&&route.kind==1)LogFlightEnd(completed.blockedTime>=.30f?"COLLISION_BLOCKED":"ARRIVED",completed);
}
// The env slot holds whatever dispatch GameplayFixes' MindBridge installed.
// Qualify it by ownership (inside an executable section of that DLL), not by
// file hash, so rebuilding GameplayFixes never silently disables the grapple.
bool QualifiedBridge(HMODULE module,U callback) noexcept {
    if(!module||!callback)return false;
    __try {
        const auto base=reinterpret_cast<U>(module);
        const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<=0||dos->e_lfanew>0x100000)return false;
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
        if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64)return false;
        const auto* section=IMAGE_FIRST_SECTION(nt);
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i,++section)
            if((section->Characteristics&IMAGE_SCN_MEM_EXECUTE)&&callback>=base+section->VirtualAddress
               &&callback<base+section->VirtualAddress+section->Misc.VirtualSize)return true;
        return false;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
bool QualifiedDebugModule(HMODULE module,const char* expected,unsigned stamp,unsigned size,unsigned rva,const unsigned char* bytes,std::size_t length) noexcept {
    wchar_t path[32768]{};char sha[65]{};
    if(!module||!GetModuleFileNameW(module,path,32768)||!HavokCapacity::FileSha256(path,sha)||std::strcmp(sha,expected))return false;
    __try{
        const auto* data=reinterpret_cast<const unsigned char*>(module);const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(data);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<=0||dos->e_lfanew>0x100000)return false;
        const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(data+dos->e_lfanew);
        return nt->Signature==IMAGE_NT_SIGNATURE&&nt->FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64&&nt->FileHeader.TimeDateStamp==stamp
            &&nt->OptionalHeader.SizeOfImage==size&&!std::memcmp(data+rva,bytes,length);
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool QualifiedDebugPair(HMODULE core,HMODULE panel) noexcept {
    using namespace GrappleDebug;
    return QualifiedDebugModule(core,CoreSha256,CoreTimestamp,CoreImageSize,CorePublishRva,CorePublishBytes,sizeof CorePublishBytes)
        &&QualifiedDebugModule(panel,PanelSha256,PanelTimestamp,PanelImageSize,PanelPollRva,PanelPollBytes,sizeof PanelPollBytes)
        &&reinterpret_cast<U>(GetProcAddress(core,"EldenNR_DebugRescueNpcAbiRevision"))==reinterpret_cast<U>(core)+CoreAbiRva
        &&!std::memcmp(reinterpret_cast<const unsigned char*>(core)+CoreAbiRva,CoreAbiBytes,sizeof CoreAbiBytes)
        &&reinterpret_cast<U>(GetProcAddress(panel,"EldenNR_DebugRescuePoll"))==reinterpret_cast<U>(panel)+PanelPollRva;
}
void TryDebugObserver() noexcept {
    static bool attempted=false;if(attempted)return;
    HMODULE core=GetModuleHandleW(L"NightreignRoguelikeCore.dll"),panel=GetModuleHandleW(L"NightreignDebugPanel.dll");
    if(!core||!panel)return;
    attempted=true;
    if(!QualifiedDebugPair(core,panel)){Log("F6_ALLY_OBSERVER_UNAVAILABLE reason=PAIRED_CORE_PANEL_IDENTITY\r\n");return;}
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(core),&pinned)
       ||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(panel),&pinned))return;
    void* entry=reinterpret_cast<unsigned char*>(panel)+GrappleDebug::PanelPollRva;
    if(MH_CreateHook(entry,reinterpret_cast<void*>(&RescuePollHook),reinterpret_cast<void**>(&originalRescuePoll))!=MH_OK){Log("F6_ALLY_OBSERVER_UNAVAILABLE reason=POLL_HOOK_CREATE\r\n");return;}
    rescuePublisherReturn=reinterpret_cast<U>(core)+GrappleDebug::CorePublishReturnRva;
    debugReady=true;
    if(MH_EnableHook(entry)!=MH_OK){debugReady=false;rescuePublisherReturn=0;(void)MH_RemoveHook(entry);Log("F6_ALLY_OBSERVER_UNAVAILABLE reason=POLL_HOOK_ENABLE\r\n");return;}
    Log("F6_ALLY_OBSERVER_READY exact_core_publisher=1 exact_target_only=1 standing_and_downed=1\r\n");
}
bool ChainManager(U manager,Backend qualified) noexcept {
    if(!manager||!qualified)return false;
    __try {
        originalEnv.store(qualified);
        const auto before=InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(manager+0x10),
            reinterpret_cast<void*>(&EnvDispatch),reinterpret_cast<void*>(qualified));
        return before==reinterpret_cast<void*>(qualified);
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
DWORD WINAPI WatchBridge(void*) {
    bool pinned=false,announced=false;
    for(;;) {
        TryDebugObserver();
        U manager{},callback{},current{};
        (void)Read(reinterpret_cast<U>(image)+0x3c1d3d8,manager);(void)Read(manager+0x10,callback);
        if(callback==reinterpret_cast<U>(&EnvDispatch)) {bridgeReady=true;Sleep(100);continue;}
        bridgeReady=false;
        const HMODULE provider=GetModuleHandleW(L"NightreignGameplayFixes.dll");
        if(!provider){Sleep(250);continue;}
        if(QualifiedBridge(provider,callback)) {
            if(!pinned) {
                HMODULE held{};
                pinned=GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(callback),&held)!=FALSE;
            }
            const auto backend=reinterpret_cast<Backend>(callback);
            if(pinned&&Read(reinterpret_cast<U>(image)+0x3c1d3d8,current)&&current==manager&&ChainManager(manager,backend)) {
                bridgeReady=true;
                if(!announced) {announced=true;Log("INSTALLED_WALL_GRAPPLE_V10 qualified_existing_env_chain=1 provider_by_ownership=1 queries=9904,9905,9906 native_detach_carry=1 native_detach_queries=411,1116 ally_native_receive=1 friendly_aim_cone=12 teammate_downed_only=1 downed_team77_base_affiliation=1 solved_vertical_history=1 f6_npc_field=68 shared_team_entry_preserved=1 both_clients_required=1 game_accepted=false\r\n");}
            }
        }
        Sleep(25);
    }
}
bool Signatures() noexcept {
    __try {
        const auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(image);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0||dos->e_lfanew>0x100000) return false;
        const auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
        if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64
           ||nt->FileHeader.TimeDateStamp!=GrappleGame::Timestamp||nt->OptionalHeader.SizeOfImage!=GrappleGame::ImageSize) return false;
        for(const auto& pin:GrappleGame::Pins) if(std::memcmp(image+pin.rva,pin.bytes,pin.length)!=0) return false;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
DWORD WINAPI Install(void*) {
    char sha[65]{};
    if(!HavokCapacity::FileSha256(exePath,sha)||std::strcmp(sha,GrappleGame::Sha256)!=0) {Log("REFUSED_HASH\r\n");return 0;}
    if(!Signatures()) {Log("REFUSED_NATIVE_CONTRACT\r\n");return 0;}
    if(!peerReader.Initialize(reinterpret_cast<U>(image))){Log("REFUSED_PEER_IDENTITY_ABI\r\n");return 0;}
    if(MH_Initialize()!=MH_OK) {Log("REFUSED_HOOK_INIT\r\n");return 0;}
    originalTeam=reinterpret_cast<TeamInfo>(image+0x3d1b30);
    struct Entry {U rva;void* hook;void** original;};
    const Entry entries[]={
        {0x4456f0,reinterpret_cast<void*>(&ScanHook),reinterpret_cast<void**>(&originalScan)},
        {0x4452e0,reinterpret_cast<void*>(&AimHelperHook),reinterpret_cast<void**>(&originalAimHelper)},
        {0xdaece0,reinterpret_cast<void*>(&RayHook),reinterpret_cast<void**>(&originalRay)},
        {0x468b80,reinterpret_cast<void*>(&FeedHook),reinterpret_cast<void**>(&originalFeed)},
        {0x1a36690,reinterpret_cast<void*>(&IntegrateHook),reinterpret_cast<void**>(&originalIntegrate)},
        {0x471360,reinterpret_cast<void*>(&GroundHook),reinterpret_cast<void**>(&originalGround)},
        {0x469b20,reinterpret_cast<void*>(&OutputHook),reinterpret_cast<void**>(&originalOutput)},
        {0x52ce00,reinterpret_cast<void*>(&RelationHook),reinterpret_cast<void**>(&originalRelation)},
        {0x448400,reinterpret_cast<void*>(&ClassifyHook),reinterpret_cast<void**>(&originalClassify)},
        {0x4474b0,reinterpret_cast<void*>(&WireHook),reinterpret_cast<void**>(&originalWire)},
        {0x448000,reinterpret_cast<void*>(&NetworkApplyHook),reinterpret_cast<void**>(&originalNetworkApply)}};
    bool okay=true;
    for(const auto& entry:entries) if(MH_CreateHook(image+entry.rva,entry.hook,entry.original)!=MH_OK) {okay=false;break;}
    if(okay) for(const auto& entry:entries) if(MH_QueueEnableHook(image+entry.rva)!=MH_OK) {okay=false;break;}
    if(okay)okay=teamCall.Install(image+0x445428,GrappleGame::TeamScanCallBytes,reinterpret_cast<void*>(&TeamHook));
    if(!okay||MH_ApplyQueued()!=MH_OK) {
        if(teamCall.installed)(void)teamCall.Restore();
        for(const auto& entry:entries) {MH_DisableHook(image+entry.rva);MH_RemoveHook(image+entry.rva);}
        Log("REFUSED_HOOK_TRANSACTION\r\n");return 0;
    }
    Log("WALL_GRAPPLE_V9_PHYSICS_HOOKS_READY_WAITING_QUALIFIED_ENV\r\n");
    const HANDLE watcher=CreateThread(nullptr,0,WatchBridge,nullptr,0,nullptr);
    if(watcher)CloseHandle(watcher);else Log("REFUSED_ENV_WATCHER_THREAD\r\n");
    return 0;
}
}
extern "C" __declspec(dllexport) unsigned EldenNR_WylderGrappleContractV9() {return 9;}
extern "C" __declspec(dllexport) unsigned EldenNR_WylderGrappleContractV10() {return 10;}
extern "C" BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason!=DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(module);
    const DWORD n=GetModuleFileNameW(module,logPath,32768);
    if(!n||n>=32768) logPath[0]=0;
    else if(auto* slash=wcsrchr(logPath,L'\\')) wcscpy_s(slash+1,32768-(slash+1-logPath),L"NightreignWylderGrapple.log");
    const DWORD e=GetModuleFileNameW(nullptr,exePath,32768);
    const auto* leaf=e&&e<32768?wcsrchr(exePath,L'\\'):nullptr;
    if(!leaf||_wcsicmp(leaf+1,L"nightreign.exe")) {Log("REFUSED_NOT_NIGHTREIGN\r\n");return TRUE;}
    image=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    HMODULE pinned{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCWSTR>(&DllMain),&pinned)) return TRUE;
    HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);
    if(thread) CloseHandle(thread);else Log("INSTALL_THREAD_FAILED\r\n");return TRUE;
}
