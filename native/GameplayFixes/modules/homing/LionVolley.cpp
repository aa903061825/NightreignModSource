// Lion Greatbow skill (狮子大弓): each volley of the gravity nebula splits its homing arrows.
// Main arrows (Bullet 12008004) all chase the main target: the inherited lock-on target, otherwise the
// nearest lockable enemy (kept for a few seconds). Side arrows (12008003) chase other nearby enemies;
// with none around they aim at a ground point beside the main target. Native auto-homing picks one
// target per cast and the whole bullet chain inherits it, so this cannot be done with params.
// The hook rewrites the first target of the creation request before the native creation runs.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include "MinHook.h"
#include "../WM6Trace.h"

namespace {
// nightreign.exe 1.3.3.0 (SHA-256 9545e873...). Static evidence:
//  (Ghidra decompile of the functions below).
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
// BulletIns* Create(BulletMan*,Request*,int* error): every bullet (behavior, child, network) is created here.
constexpr uintptr_t kCreateRva=0x35da70;
constexpr uint8_t kCreateBytes[]={0x48,0x89,0x5c,0x24,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x40,0x4d,0x8b,0xf0,0x48};
// void* Resolve(uint64 handle)
constexpr uintptr_t kResolveRva=0x63f840;
constexpr uint8_t kResolveBytes[]={0x48,0x89,0x4c,0x24,0x08,0x48,0x83,0xec,0x28,0x48,0x8b,0xd1,0x48,0xc1,0xea,0x1c,0x83,0xe2,0x0f,0x0f,0x84,0x4d,0x01,0x00};
// void ChrTarget(Target*,uint64 handle,bool) -> kind 2
constexpr uintptr_t kChrTargetRva=0x349790;
constexpr uint8_t kChrTargetBytes[]={0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x48,0x89,0x50,0x10,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0xd0,0x00,0x00};
// Target* PointTarget(Target*,const float4* position) -> kind 4 (map-block relative)
constexpr uintptr_t kPointTargetRva=0x3499a0;
constexpr uint8_t kPointTargetBytes[]={0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x57,0x48,0x83,0xec,0x30,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x33,0xc0,0x89};
// Target* Assign(Target*,const Target*) / void Release(Target*)
constexpr uintptr_t kAssignRva=0x3482e0;
constexpr uint8_t kAssignBytes[]={0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x0f,0xb6,0x02,0x48,0x8b,0xd9,0x88,0x01,0x48,0x8b,0xfa,0x48,0x8b,0x42};
constexpr uintptr_t kReleaseRva=0x3482b0;
constexpr uint8_t kReleaseBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x49,0x10,0x48,0x85,0xc9,0x74,0x11,0x48,0x83,0xc1,0x78,0xe8,0xc5};
// void Resize(TargetVector*,size_t)
constexpr uintptr_t kResizeRva=0x341040;
constexpr uint8_t kResizeBytes[]={0x48,0x89,0x6c,0x24,0x20,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0x71,0x10,0x4c,0x8b,0xd2,0x4c,0x8b,0x49,0x08,0x4c,0x8b,0xc6};
// float4* ChrPosition(ChrIns*,float4* out)
constexpr uintptr_t kChrPositionRva=0x3d0e60;
constexpr uint8_t kChrPositionBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0xde,0xae,0xfc,0xff,0x48,0x8b,0xc3,0x48,0x83,0xc4};
constexpr uintptr_t kEnemyVtableRva=0x2c18120;

// Request (0x220): +0x04 bullet param id, +0x10 owner handle, +0x140 target vector (begin +0x148, end +0x150).
constexpr uintptr_t kReqBulletId=0x04, kReqOwner=0x10, kReqTargets=0x140, kReqTargetBegin=0x148, kReqTargetEnd=0x150;
// Target (0x50): +0x00 kind (2 character), +0x08 handle.
constexpr uint8_t kTargetChr=2;
constexpr uintptr_t kTargetKind=0x00, kTargetHandle=0x08;
constexpr size_t kTargetSize=0x50;
// ChrIns+0x1B8 modules; +0x100 target search (the auto-homing candidates, 0x1403F4F10):
// candidate pointers at +0x48..+0x50; candidate +0x00 float4 aim point, +0x80 handle.
constexpr uintptr_t kChrModules=0x1b8, kModTargetSearch=0x100, kSearchBegin=0x48, kSearchEnd=0x50, kCandHandle=0x80;
constexpr uintptr_t kChrHandle=0x08;

constexpr int kMainArrow=12008004, kSideArrow=12008003;
constexpr float kRange=30.f;            // same as the arrows' nolockTargetDist
constexpr float kSideRange=15.f;        // other enemies within this distance of the main target
constexpr ULONGLONG kStickyMs=4500;     // nebula lifetime; the main target stays while it is a candidate
constexpr unsigned kMaxCandidates=64;

using CreateFn=void*(__fastcall*)(void*,uint8_t*,int*);
using ResolveFn=void*(__fastcall*)(uint64_t);
using ChrTargetFn=void(__fastcall*)(uint8_t*,uint64_t,char);
using PointTargetFn=uint8_t*(__fastcall*)(uint8_t*,const float*);
using AssignFn=uint8_t*(__fastcall*)(uint8_t*,const uint8_t*);
using ReleaseFn=void(__fastcall*)(uint8_t*);
using ResizeFn=void(__fastcall*)(uint8_t*,size_t);
using PositionFn=float*(__fastcall*)(void*,float*);

uintptr_t gameBase=0;
CreateFn originalCreate=nullptr;
ResolveFn resolve=nullptr;
ChrTargetFn chrTarget=nullptr;
PointTargetFn pointTarget=nullptr;
AssignFn assign=nullptr;
ReleaseFn release=nullptr;
ResizeFn resize=nullptr;
PositionFn chrPosition=nullptr;

struct Candidate {uint64_t handle;float pos[4];};
struct OwnerState {uint64_t owner;uint64_t main;ULONGLONG mainAt;unsigned side;uint32_t seed;};
OwnerState owners[8]{};
SRWLOCK stateLock=SRWLOCK_INIT;
volatile LONG stats[4]{};            // main retargeted, side to other enemy, side to ground point, untouched
volatile LONG traces=0;

void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
void Trace(const char* line) noexcept {if(InterlockedIncrement(&traces)<=48)ModuleLog(line);}

template<class T> T Read(const void* base,uintptr_t offset) noexcept {T v;memcpy(&v,static_cast<const uint8_t*>(base)+offset,sizeof v);return v;}
bool Usable(uint64_t handle) noexcept {return handle&&static_cast<uint32_t>(handle)!=0xffffffffu;}
float Distance(const float* a,const float* b) noexcept {
    const float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];return std::sqrt(x*x+y*y+z*z);
}
bool IsEnemy(void* chr) noexcept {return chr&&Read<uintptr_t>(chr,0)==gameBase+kEnemyVtableRva;}

unsigned Collect(void* owner,Candidate* out) noexcept {
    auto* modules=Read<uint8_t*>(owner,kChrModules);if(!modules)return 0;
    auto* search=Read<uint8_t*>(modules,kModTargetSearch);if(!search)return 0;
    auto** it=Read<uint8_t**>(search,kSearchBegin);auto** end=Read<uint8_t**>(search,kSearchEnd);
    if(!it||end<it||end-it>512)return 0;
    unsigned n=0;
    for(;it!=end&&n<kMaxCandidates;++it){
        const uint8_t* c=*it;if(!c)continue;
        const uint64_t handle=Read<uint64_t>(c,kCandHandle);if(!Usable(handle))continue;
        void* chr=resolve(handle);if(!IsEnemy(chr))continue;
        Candidate& item=out[n++];item.handle=handle;memcpy(item.pos,c,sizeof item.pos);
    }
    return n;
}
OwnerState& StateFor(uint64_t owner,ULONGLONG now) noexcept {
    OwnerState* oldest=&owners[0];
    for(auto& s:owners){if(s.owner==owner)return s;if(s.mainAt<oldest->mainAt)oldest=&s;}
    *oldest={owner,0,0,0,static_cast<uint32_t>(now)|1u};return *oldest;
}
uint32_t Next(uint32_t& x) noexcept {x^=x<<13;x^=x>>17;x^=x<<5;return x;}

bool SetChr(uint8_t* request,uint64_t handle) noexcept {
    alignas(16) uint8_t temp[kTargetSize]{};
    chrTarget(temp,handle,0);
    if(temp[kTargetKind]!=kTargetChr){release(temp);return false;}
    if(Read<uint8_t*>(request,kReqTargetBegin)==Read<uint8_t*>(request,kReqTargetEnd))resize(request+kReqTargets,1);
    assign(Read<uint8_t*>(request,kReqTargetBegin),temp);release(temp);return true;
}
bool SetPoint(uint8_t* request,const float* pos) noexcept {
    alignas(16) uint8_t temp[kTargetSize]{};alignas(16) float p[4]={pos[0],pos[1],pos[2],pos[3]};
    pointTarget(temp,p);
    if(temp[kTargetKind]==0){release(temp);return false;}
    if(Read<uint8_t*>(request,kReqTargetBegin)==Read<uint8_t*>(request,kReqTargetEnd))resize(request+kReqTargets,1);
    assign(Read<uint8_t*>(request,kReqTargetBegin),temp);release(temp);return true;
}

void Retarget(uint8_t* request,int id) noexcept {
    const uint64_t ownerHandle=Read<uint64_t>(request,kReqOwner);
    void* owner=Usable(ownerHandle)?resolve(ownerHandle):nullptr;
    if(!owner){InterlockedIncrement(&stats[3]);return;}
    alignas(16) float self[4]{};chrPosition(owner,self);
    Candidate list[kMaxCandidates];unsigned count=0;
    for(unsigned i=0,n=Collect(owner,list);i<n;++i)if(Distance(list[i].pos,self)<=kRange)list[count++]=list[i];
    // Inherited lock-on target, if the request already carries a character.
    uint64_t inherited=0;
    const uint8_t* first=Read<uint8_t*>(request,kReqTargetBegin);
    if(first&&first!=Read<uint8_t*>(request,kReqTargetEnd)&&first[kTargetKind]==kTargetChr)inherited=Read<uint64_t>(first,kTargetHandle);
    const ULONGLONG now=GetTickCount64();
    AcquireSRWLockExclusive(&stateLock);
    OwnerState& state=StateFor(ownerHandle,now);
    uint64_t main=0;const Candidate* mainCand=nullptr;
    if(Usable(inherited)&&inherited!=ownerHandle)main=inherited;
    else {
        if(state.main&&now-state.mainAt<kStickyMs)for(unsigned i=0;i<count;++i)if(list[i].handle==state.main)main=state.main;
        if(!main){float best=1e9f;for(unsigned i=0;i<count;++i){const float d=Distance(list[i].pos,self);if(d<best){best=d;main=list[i].handle;}}}
    }
    if(main){if(main!=state.main)state.main=main;state.mainAt=now;}
    for(unsigned i=0;i<count;++i)if(list[i].handle==main)mainCand=&list[i];
    const unsigned side=id==kSideArrow?state.side++:0;
    uint32_t roll=Next(state.seed);
    ReleaseSRWLockExclusive(&stateLock);
    if(!main){InterlockedIncrement(&stats[3]);return;}
    char line[256]{};
    if(id==kMainArrow){
        if(main!=inherited&&SetChr(request,main))InterlockedIncrement(&stats[0]);
        sprintf_s(line,"MAIN|inherited=%llx|main=%llx|candidates=%u",static_cast<unsigned long long>(inherited),static_cast<unsigned long long>(main),count);
        Trace(line);return;
    }
    // Side arrow: others sorted by distance to the main target; alternate between the two nearest.
    alignas(16) float center[4]{};
    void* mainChr=resolve(main);
    if(mainChr)chrPosition(mainChr,center);else if(mainCand)memcpy(center,mainCand->pos,sizeof center);else{InterlockedIncrement(&stats[3]);return;}
    const Candidate* nearest[2]{};float nearD[2]={1e9f,1e9f};
    for(unsigned i=0;i<count;++i){
        if(list[i].handle==main)continue;
        const float d=Distance(list[i].pos,center);if(d>kSideRange)continue;
        if(d<nearD[0]){nearest[1]=nearest[0];nearD[1]=nearD[0];nearest[0]=&list[i];nearD[0]=d;}
        else if(d<nearD[1]){nearest[1]=&list[i];nearD[1]=d;}
    }
    const unsigned others=nearest[1]?2u:(nearest[0]?1u:0u);
    if(others&&(others==2||side%2==0)){
        const Candidate* pick=nearest[side%others];
        if(SetChr(request,pick->handle))InterlockedIncrement(&stats[1]);
        sprintf_s(line,"SIDE_OTHER|main=%llx|other=%llx|others=%u",static_cast<unsigned long long>(main),static_cast<unsigned long long>(pick->handle),others);
    }else{
        // A ground point 2-4 m beside the main target.
        const float angle=static_cast<float>(roll%6283)/1000.f,radius=2.f+static_cast<float>((roll>>13)%2000)/1000.f;
        alignas(16) float point[4]={center[0]+radius*std::cos(angle),center[1],center[2]+radius*std::sin(angle),center[3]};
        if(SetPoint(request,point))InterlockedIncrement(&stats[2]);
        sprintf_s(line,"SIDE_GROUND|main=%llx|at=%.1f,%.1f,%.1f|r=%.1f",static_cast<unsigned long long>(main),point[0],point[1],point[2],radius);
    }
    Trace(line);
}

#include "WolfOrbs.h"
#include "Craftsman.h"   // 能工巧匠
#include "WeaponMaster.h"   // 武器大师
namespace recluse_latent_gf { void OnSpawn(const uint8_t* emitter, float* m, int index) noexcept; }
#include "MultiShot.h"
#include "RecluseLatentGf.h"
#include "RecluseOverload.h"
#include "AllyForce.h"
// 也是站在石碑上的」): the Raider stele's enhancement roots (Travel Upwards 9489703 normal / 9489706 relic, whose children are the
// team heal 9489704/7 and the AoE damage 9489705/8) are skipped when the stele belongs to an invading sinner. The debug runtime
// registers each sinner's handle through SetSinnerSteleOwner; players' steles are untouched. A null return is what a failed
// creation returns; every caller checks it.
constexpr int kSteleEnhanceNormal=9489703, kSteleEnhanceRelic=9489706;
constexpr unsigned kSinnerSlots=16;
volatile LONG64 sinnerOwners[kSinnerSlots]{};
volatile LONG sinnerSkipped=0, steleSeen=0;
volatile LONG hookReady=0;
bool SinnerOwner(uint64_t owner) noexcept {
    if(!Usable(owner))return false;
    for(auto& slot:sinnerOwners)if(static_cast<uint64_t>(slot)==owner)return true;
    return false;
}
bool SkipSinnerStele(const uint8_t* request,int id) noexcept {
    if(id!=kSteleEnhanceNormal&&id!=kSteleEnhanceRelic)return false;
    const uint64_t owner=Read<uint64_t>(request,kReqOwner);const bool sinner=SinnerOwner(owner);
    if(InterlockedIncrement(&steleSeen)<=24){
        char line[128]{};sprintf_s(line,"SINNER_STELE_ENHANCE|bullet=%d|owner=%llx|sinner=%u",id,static_cast<unsigned long long>(owner),unsigned(sinner));ModuleLog(line);
    }
    if(sinner)InterlockedIncrement(&sinnerSkipped);
    return sinner;
}

// Sinners' Radahn's Rain:
// the homing arrows of a registered sinner become the weaker copies (Bullet 1261200 = 12008004, 1261201 = 12008003; homing 300
// instead of 900, speed 7..20 instead of 10..30). After Retarget, so the split targeting is unchanged. Players' arrows untouched.
constexpr int kSinnerMainArrow=1261200, kSinnerSideArrow=1261201;
volatile LONG sinnerLionSwapped=0, lionSeen=0;
void SinnerLion(uint8_t* request,int id) noexcept {
    const uint64_t owner=Read<uint64_t>(request,kReqOwner);const bool sinner=SinnerOwner(owner);
    if(sinner){*reinterpret_cast<int*>(request+kReqBulletId)=id==kMainArrow?kSinnerMainArrow:kSinnerSideArrow;InterlockedIncrement(&sinnerLionSwapped);}
    if(InterlockedIncrement(&lionSeen)<=16){
        char line[128]{};sprintf_s(line,"SINNER_LION_ARROW|bullet=%d|owner=%llx|sinner=%u",id,static_cast<unsigned long long>(owner),unsigned(sinner));ModuleLog(line);
    }
}

// Sinners' Raider ultimate:
// a registered sinner's Totem Stela burst becomes the 0-damage copies (Bullet 1261210-12 = 30904001-03, relic 1261213-15 =
// 30904201-03, all on AtkParam_Pc 1261210 = 700000200 with every damage correction 0). The last copy still makes the native
// Active 30904004 / 30904204 and the copies keep the root 9489703 / 9489706 (skipped above). Players' ultimates untouched.
constexpr int kStelaBurst=30904001, kStelaBurstRelic=30904201, kSinnerStelaBurst=1261210, kSinnerStelaBurstRelic=1261213;
volatile LONG sinnerUltSwapped=0, ultSeen=0;
void SinnerUltBurst(uint8_t* request,int id) noexcept {
    const uint64_t owner=Read<uint64_t>(request,kReqOwner);const bool sinner=SinnerOwner(owner);
    if(sinner){*reinterpret_cast<int*>(request+kReqBulletId)=id==kStelaBurst?kSinnerStelaBurst:kSinnerStelaBurstRelic;InterlockedIncrement(&sinnerUltSwapped);}
    if(InterlockedIncrement(&ultSeen)<=24){
        char line[128]{};sprintf_s(line,"SINNER_ULT_BURST|bullet=%d|owner=%llx|sinner=%u",id,static_cast<unsigned long long>(owner),unsigned(sinner));ModuleLog(line);
    }
}

// a sinner's cast (root 12008000) opens a count; each wave is one 12008002
// created by the lift emitter 12008001 (~0.5 s apart, about 6 per cast). After 2 waves the sinner's further waves are not created.
constexpr int kRainRoot=12008000, kRainWave=12008002, kSinnerRainWaves=2;
volatile LONG sinnerRainWaves[kSinnerSlots]{};
volatile LONG sinnerRainCut=0, rainSeen=0;
volatile LONG64 sinnerRainLast[kSinnerSlots]{};   // tick of the last wave: a gap over 2 s also starts a new cast (root not seen)
int SinnerSlot(uint64_t owner) noexcept {
    if(!Usable(owner))return -1;
    for(unsigned i=0;i<kSinnerSlots;++i)if(static_cast<uint64_t>(sinnerOwners[i])==owner)return static_cast<int>(i);
    return -1;
}
bool SinnerRainCut(const uint8_t* request,int id) noexcept {
    const int slot=SinnerSlot(Read<uint64_t>(request,kReqOwner));if(slot<0)return false;
    if(id==kRainRoot){InterlockedExchange(&sinnerRainWaves[slot],0);return false;}
    const LONG64 now=static_cast<LONG64>(GetTickCount64());
    if(now-InterlockedExchange64(&sinnerRainLast[slot],now)>2000)InterlockedExchange(&sinnerRainWaves[slot],0);
    const LONG n=InterlockedIncrement(&sinnerRainWaves[slot]);const bool cut=n>kSinnerRainWaves;
    if(cut)InterlockedIncrement(&sinnerRainCut);
    if(InterlockedIncrement(&rainSeen)<=24){char line[96]{};sprintf_s(line,"SINNER_RAIN_WAVE|slot=%d|wave=%ld|cut=%u",slot,n,unsigned(cut));ModuleLog(line);}
    return cut;
}

void* __fastcall HookCreate(void* manager,uint8_t* request,int* error) {
    multishot::Plan pellet{};
    recluse_latent_gf::Partners partners{};
    __try {
        int id=request?Read<int>(request,kReqBulletId):-1;
        craftsman::BeforeCreate(request);   // 能工巧匠: an item row's request gets the item's own weapon
        if(recluse_latent_gf::OnCreate(request,id,partners))return nullptr;   // Recluse latent abilities: 7A enlarge, Carian wave/enchant, Overload partners
        if(id==weaponmaster::kWave||id==weaponmaster::kGround){if(weaponmaster::OnCreate(request,id))return nullptr;}
        else if(id==kMainArrow||id==kSideArrow){Retarget(request,id);SinnerLion(request,id);}
        else if(wolf_orbs::Rise(id))wolf_orbs::OnRise(request);
        else if(wolf_orbs::Home(id))wolf_orbs::OnHome(request);
        else {
            if((id==kRainRoot||id==kRainWave)&&SinnerRainCut(request,id))return nullptr;
            if(id==kStelaBurst||id==kStelaBurstRelic)SinnerUltBurst(request,id);
            if(SkipSinnerStele(request,id))return nullptr;
            if(multishot::ready)pellet=multishot::PlanFor(request,id);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){
        pellet=multishot::Plan{};
        partners=recluse_latent_gf::Partners{};
        static volatile LONG reported=0;if(InterlockedExchange(&reported,1)==0)ModuleLog("RETARGET_EXCEPTION_SKIPPED",GetExceptionCode());
    }
    void* made=originalCreate(manager,request,error);
    // A dedicated one-shot slot on the ten cast actions. No ordinary root or clone enters this branch.
    if(made&&request&&recluse_overload::ready){
        __try {
            const int probeId=Read<int>(request,kReqBulletId);
            if(recluse_overload::Probe(probeId))recluse_overload::Dispatch(probeId,request);
        } __except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&recluse_latent_gf::overloadFailed);}
    }
    if(pellet.family>=0&&made)multishot::CreatePellets(manager,request,pellet,made);   // the shot first; pellets only beside a real shot
    if(made&&(partners.count||partners.guard)){__try{recluse_latent_gf::AfterCreate(manager,request,made,partners);}__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&recluse_latent_gf::overloadFailed);}}   // 元素超载: partner cocktail beside the cast
    if(made){__try{craftsman::AfterCreate(manager,request,made);}__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&craftsman::faults);}}   // 能工巧匠: the item of a bolt
    return made;
}

// 武器大师: BehaviorParam_PC id of a TAE judge (0x140668B30, 5 args); the move hits get their private rows.
using BehaviorFn=int(__fastcall*)(void*,uint64_t,uint64_t,uint64_t,uint64_t);
BehaviorFn originalBehavior=nullptr;
int __fastcall HookBehavior(void* chr,uint64_t judge,uint64_t hand,uint64_t flags,uint64_t offset) {
    if(judge>=9720 && judge<=9749){
        const int token=static_cast<int>(judge);
        const int route=weaponmaster::LinkedJudge(chr,token);
        if(route) return weaponmaster::LinkedRow(route,originalBehavior(chr,static_cast<uint64_t>(route),hand,flags,offset));
        return 900000000+token-9000;
    }
    const int id=originalBehavior(chr,judge,hand,flags,offset);
    return weaponmaster::OnBehavior(chr,weaponmaster::InternalMove(chr,static_cast<int>(judge),id));
}
template<size_t N> bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<void*>(gameBase+rva),bytes,N)==0;
}
// Same process-wide mutex the overlay DLLs take, so concurrent MinHook installs never race.
struct HookInstallLock {
    HANDLE held=nullptr;
    HookInstallLock() noexcept {
        wchar_t name[64]{};swprintf_s(name,L"Local\\EldenNR-HookInstall-%lu",GetCurrentProcessId());
        static HANDLE shared=CreateMutexW(nullptr,FALSE,name);
        const DWORD wait=shared?WaitForSingleObject(shared,3000):WAIT_FAILED;
        if(wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED)held=shared;
    }
    ~HookInstallLock(){if(held)ReleaseMutex(held);}
    HookInstallLock(const HookInstallLock&)=delete;HookInstallLock& operator=(const HookInstallLock&)=delete;
};
DWORD WINAPI Stats(void*) {
    LONG last=-1;
    for(;;){
        Sleep(10000);
        wolf_orbs::Report();
        LONG multi=multishot::failed+multishot::sideShifted+multishot::sideSkipped+multishot::aimed+multishot::aimMissed+
                   multishot::netDetached+multishot::fpRefunds+multishot::heldCapped+multishot::noCopy+multishot::halfSkipped+multishot::heldStopped+multishot::heldLive;
        for(const auto& f:multishot::pellets)for(const auto& n:f)multi+=n;
        const LONG total=stats[0]+stats[1]+stats[2]+stats[3]+multi+sinnerSkipped+sinnerLionSwapped+sinnerRainCut+sinnerUltSwapped+
            craftsman::copies+craftsman::switched+craftsman::noItem+craftsman::held+craftsman::unmade+craftsman::faults+craftsman::armed+craftsman::chrShot+
            craftsman::level2+craftsman::level3+craftsman::kept+craftsman::indexOdd+
            weaponmaster::made[0]+weaponmaster::made[1]+weaponmaster::made[2]+weaponmaster::dropped+weaponmaster::rolled+weaponmaster::unrolled+
            weaponmaster::movesSwapped+
            recluse_latent_gf::enlargedCount+recluse_latent_gf::carianWaves+recluse_latent_gf::carianPlain+recluse_latent_gf::carianRolled+recluse_latent_gf::carianElemReports+recluse_latent_gf::overloadRings+recluse_latent_gf::overloadPartners+recluse_latent_gf::overloadFailed+recluse_latent_gf::overloadGuards+recluse_latent_gf::glintPlaced+recluse_latent_gf::waveConverted+recluse_latent_gf::waveLevelled+recluse_latent_gf::waveLifted+recluse_latent_gf::overloadRodProbes+recluse_latent_gf::overloadRodTimers;
        if(total==last)continue;last=total;
        char line[800]{};
        const auto& a=multishot::pellets[0];const auto& s=multishot::pellets[1];const auto& m=multishot::pellets[2];
        sprintf_s(line,"STATS|main=%ld|side_other=%ld|side_ground=%ld|untouched=%ld|pellets=%ld,%ld,%ld,%ld|skill_pellets=%ld,%ld,%ld,%ld|spell_pellets=%ld,%ld,%ld,%ld|remote=%ld|echo=%ld|pellet_failed=%ld|held=%ld,%ld,%ld,%ld,%ld,%ld|held_cap=%ld|net_detached=%ld|fp_refund=%ld,%ld|no_copy=%ld|half_skip=%ld|side=%ld,%ld|aimed=%ld,%ld|sinner_stele_skipped=%ld|sinner_lion_swapped=%ld|sinner_rain_cut=%ld|sinner_ult_swapped=%ld",
            stats[0],stats[1],stats[2],stats[3],a[0],a[1],a[2],a[3],s[0],s[1],s[2],s[3],m[0],m[1],m[2],m[3],
            multishot::remotePellets,multishot::remoteEcho,multishot::failed,
            multishot::heldTracked,multishot::heldStopped,multishot::heldLive,multishot::heldReclaimed,multishot::heldSkipped,multishot::heldLost,
            multishot::heldCapped,multishot::netDetached,multishot::fpRefunds,multishot::fpRefunded,multishot::noCopy,multishot::halfSkipped,
            multishot::sideShifted,multishot::sideSkipped,multishot::aimed,multishot::aimMissed,sinnerSkipped,sinnerLionSwapped,sinnerRainCut,sinnerUltSwapped);
        ModuleLog(line);
        {   // v15: what the afterimage's shots got beside them
            const auto& e=multishot::pellets[3];static LONG said=0;const LONG sum=e[0]+e[1]+e[2]+e[3];
            if(sum!=said){said=sum;char echo[96]{};sprintf_s(echo,"AFTERIMAGE_PELLETS|%ld,%ld,%ld,%ld",e[0],e[1],e[2],e[3]);ModuleLog(echo);}
        }
        if(weaponmaster::ready){
            char wm[160]{};
            sprintf_s(wm,"WEAPON_MASTER_STATS|slash=%ld|thrust=%ld|strike=%ld|dropped=%ld|foreign=%ld|rolled=%ld|unrolled=%ld|moves=%ld",
                      weaponmaster::made[0],weaponmaster::made[1],weaponmaster::made[2],weaponmaster::dropped,weaponmaster::foreign,
                      weaponmaster::rolled,weaponmaster::unrolled,weaponmaster::movesSwapped);
            ModuleLog(wm);
        }
        if(craftsman::ready||craftsman::faults){
            char cm[480]{};
            sprintf_s(cm,"CRAFTSMAN_STATS|copies=%ld|sent=%ld|sent_chr=%ld|local=%ld|armed=%ld|taken=%ld|switched=%ld|no_item=%ld|not_attack=%ld|empty=%ld|held=%ld|foreign=%ld|unmade=%ld|faults=%ld|lv2=%ld|lv3=%ld|practice=%ld|game_take=%ld|kept=%ld|index_odd=%ld",
                      craftsman::copies,craftsman::shot,craftsman::chrShot,craftsman::local,craftsman::armed,craftsman::taken,craftsman::switched,craftsman::noItem,
                      craftsman::notAttack,craftsman::empty,craftsman::held,craftsman::foreign,craftsman::unmade,craftsman::faults,
                      craftsman::level2,craftsman::level3,craftsman::practiced,craftsman::gameTake,craftsman::kept,craftsman::indexOdd);
            ModuleLog(cm);
        }
        if(recluse_latent_gf::enlargedCount||recluse_latent_gf::carianWaves||recluse_latent_gf::carianElemReports||recluse_latent_gf::overloadRings||recluse_latent_gf::overloadPartners||recluse_latent_gf::overloadFailed||recluse_latent_gf::glintPlaced){
            char rl[400]{};
            sprintf_s(rl,"RECLUSE_LATENT_STATS|7a_enlarged=%ld|carian_waves=%ld|carian_plain=%ld|carian_rolled=%ld|carian_unrolled=%ld|carian_elem=%ld|overload_rings=%ld|overload_partners=%ld|overload_failed=%ld|overload_guards=%ld|glint_placed=%ld|wave_ar=%ld|wave_levelled=%ld|wave_lifted=%ld|rod_probes=%ld|rod_timers=%ld",
                      recluse_latent_gf::enlargedCount,recluse_latent_gf::carianWaves,recluse_latent_gf::carianPlain,recluse_latent_gf::carianRolled,recluse_latent_gf::carianUnrolled,
                      recluse_latent_gf::carianElemReports,recluse_latent_gf::overloadRings,recluse_latent_gf::overloadPartners,recluse_latent_gf::overloadFailed,
                      recluse_latent_gf::overloadGuards,recluse_latent_gf::glintPlaced,recluse_latent_gf::waveConverted,recluse_latent_gf::waveLevelled,recluse_latent_gf::waveLifted,
                      recluse_latent_gf::overloadRodProbes,recluse_latent_gf::overloadRodTimers);
            ModuleLog(rl);
        }
    }
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kCreateRva,kCreateBytes)||!Match(kResolveRva,kResolveBytes)||!Match(kChrTargetRva,kChrTargetBytes)||
       !Match(kPointTargetRva,kPointTargetBytes)||!Match(kAssignRva,kAssignBytes)||!Match(kReleaseRva,kReleaseBytes)||
       !Match(kResizeRva,kResizeBytes)||!Match(kChrPositionRva,kChrPositionBytes)){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    resolve=reinterpret_cast<ResolveFn>(gameBase+kResolveRva);
    chrTarget=reinterpret_cast<ChrTargetFn>(gameBase+kChrTargetRva);
    pointTarget=reinterpret_cast<PointTargetFn>(gameBase+kPointTargetRva);
    assign=reinterpret_cast<AssignFn>(gameBase+kAssignRva);
    release=reinterpret_cast<ReleaseFn>(gameBase+kReleaseRva);
    resize=reinterpret_cast<ResizeFn>(gameBase+kResizeRva);
    chrPosition=reinterpret_cast<PositionFn>(gameBase+kChrPositionRva);
    craftsman::ready=craftsman::Guard();   // a mismatch: no items, bolts as they are
    weaponmaster::ready=weaponmaster::Guard();   // a mismatch leaves 9790001 / 9790002 as they are (physical slash, inert ground wave)
    recluse_overload::ready=weaponmaster::ready&&recluse_overload::Check();
    ModuleLog(recluse_overload::ready?"COCKTAIL_OVERLOAD_READY":"COCKTAIL_OVERLOAD_OFF|abi_guard_failed");
    wolf_orbs::Guard();   // a mismatch: only the game's own lock-on candidates
    multishot::ready=multishot::Guard();   // a mismatch only turns the extra arrows off; the volley hook stays
    if(multishot::ready)multishot::GuardFixes();   // copies' network id, FP refund
    void* create=reinterpret_cast<void*>(gameBase+kCreateRva);
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(MH_CreateHook(create,reinterpret_cast<void*>(HookCreate),reinterpret_cast<void**>(&originalCreate))!=MH_OK){
            ModuleLog("HOOK_CREATE_FAILED");return 3;
        }
        if(MH_EnableHook(create)!=MH_OK){MH_RemoveHook(create);ModuleLog("HOOK_ENABLE_FAILED");return 4;}
        // Held skills (MultiShot): stop copies with their original. Optional: without it held requests get no copies.
        void* update=reinterpret_cast<void*>(gameBase+multishot::kUpdateRva);
        if(multishot::ready&&Match(multishot::kUpdateRva,multishot::kUpdateBytes)&&
           MH_CreateHook(update,reinterpret_cast<void*>(multishot::HookUpdate),reinterpret_cast<void**>(&multishot::originalUpdate))==MH_OK){
            if(MH_EnableHook(update)==MH_OK)multishot::heldReady=true;else MH_RemoveHook(update);
        }
        // Parallel slashes (MultiShot): copies move sideways at spawn. Optional: without it they get no copies.
        void* spawn=reinterpret_cast<void*>(gameBase+multishot::kSpawnRva);
        if(multishot::ready&&Match(multishot::kSpawnRva,multishot::kSpawnBytes)&&
           MH_CreateHook(spawn,reinterpret_cast<void*>(multishot::HookSpawn),reinterpret_cast<void**>(&multishot::originalSpawn))==MH_OK){
            if(MH_EnableHook(spawn)==MH_OK)multishot::sideReady=true;else MH_RemoveHook(spawn);
        }
        // 武器大师: move rows. Optional: without it the moves keep the native rows (guard-counter tags, native MV).
        void* behavior=reinterpret_cast<void*>(gameBase+weaponmaster::kBehaviorRva);
        if(weaponmaster::ready&&weaponmaster::BehaviorGuard()&&
           MH_CreateHook(behavior,reinterpret_cast<void*>(HookBehavior),reinterpret_cast<void**>(&originalBehavior))==MH_OK){
            if(MH_EnableHook(behavior)==MH_OK)weaponmaster::movesReady=true;else MH_RemoveHook(behavior);
        }
        // 能工巧匠: items fired through the shot wrapper reach the teammates. Optional: without it, items beside the bolt locally.
        void* shoot=reinterpret_cast<void*>(gameBase+craftsman::kShootRva);
        if(craftsman::ready&&craftsman::ShootGuard()&&
           MH_CreateHook(shoot,reinterpret_cast<void*>(craftsman::HookShoot),reinterpret_cast<void**>(&craftsman::originalShoot))==MH_OK){
            if(MH_EnableHook(shoot)==MH_OK)craftsman::shootReady=true;else MH_RemoveHook(shoot);
        }
        // 能工巧匠: character TAE bullets use 0x14035A460.
        void* chrShoot=reinterpret_cast<void*>(gameBase+craftsman::kChrShootRva);
        if(craftsman::ready&&craftsman::ChrShootGuard()&&
           MH_CreateHook(chrShoot,reinterpret_cast<void*>(craftsman::HookChrShoot),reinterpret_cast<void**>(&craftsman::originalChrShoot))==MH_OK){
            if(MH_EnableHook(chrShoot)==MH_OK)craftsman::chrShootReady=true;else MH_RemoveHook(chrShoot);
        }
        // 卡利亚: wave attack power -> 50% + 30 in the wave's element. Optional: without it the waves deal the weapon's types.
        void* ar=reinterpret_cast<void*>(gameBase+recluse_latent_gf::kArRva);
        if(Match(recluse_latent_gf::kArRva,recluse_latent_gf::kArBytes)&&
           MH_CreateHook(ar,reinterpret_cast<void*>(recluse_latent_gf::HookAr),reinterpret_cast<void**>(&recluse_latent_gf::originalAr))==MH_OK){
            if(MH_EnableHook(ar)==MH_OK)recluse_latent_gf::arReady=true;else MH_RemoveHook(ar);
        }
        // 守护者的风: players' force fields skip players' bullets. Optional: without it the native team check alone decides.
        void* force=reinterpret_cast<void*>(gameBase+ally_force::kCheckRva);
        if(ally_force::Guard(gameBase)&&
           MH_CreateHook(force,reinterpret_cast<void*>(ally_force::HookCheck),reinterpret_cast<void**>(&ally_force::originalCheck))==MH_OK){
            if(MH_EnableHook(force)==MH_OK)ally_force::ready=true;else MH_RemoveHook(force);
        }
    }
    ModuleLog(recluse_latent_gf::arReady?"READY_RECLUSE_LATENT_WAVE_AR|hook=0x6c3200|rate=0.5|flat=30":"RECLUSE_LATENT_WAVE_AR_OFF|abi_guard_failed");
    ModuleLog(ally_force::ready?"READY_ALLY_FORCE|hook=0x52ce40|player_fields_skip_player_bullets=1":"ALLY_FORCE_OFF|abi_guard_failed");
    InterlockedExchange(&hookReady,1);
    ModuleLog(weaponmaster::ready?(multishot::sideReady?"READY_WEAPON_MASTER|swap=1|roll=1":"READY_WEAPON_MASTER|swap=1|roll=0")
                                 :"WEAPON_MASTER_OFF|abi_guard_failed");
    {char wmm[96]{};sprintf_s(wmm,weaponmaster::movesReady?"READY_WEAPON_MASTER_MOVES|rows=%d|hook=0x668b30":"WEAPON_MASTER_MOVES_OFF|rows=%d",
                              weaponmaster::kMoveRowCount);ModuleLog(wmm);}
    {
        char cm[240]{};
        sprintf_s(cm,craftsman::ready?"READY_CRAFTSMAN|card=%d|bolts=%d|goods=%d|rows=%d|shoot_hook=%d|chr_shoot_hook=%d|scholar_level=%d|hero_test=%s|game_take=%d":"CRAFTSMAN_OFF|abi_guard_failed|card=%d|bolts=%d|goods=%d|rows=%d|shoot_hook=%d|chr_shoot_hook=%d|scholar_level=%d|hero_test=%s|game_take=%d",
                  craftsman::kCard,static_cast<int>(sizeof craftsman::kBolts/sizeof craftsman::kBolts[0]),
                  static_cast<int>(sizeof craftsman::kGoods/sizeof craftsman::kGoods[0]),static_cast<int>(sizeof craftsman::kRows/sizeof craftsman::kRows[0]),
                  craftsman::shootReady?1:0,craftsman::chrShootReady?1:0,craftsman::levelReady?1:0,craftsman::heroTestPatched?"core":"native",craftsman::takeReady?1:0);
        ModuleLog(cm);
    }
    ModuleLog(wolf_orbs::ready?"READY_WOLF_ORBS|rise=1267056,1267058|home=1267057,1267059|echo=209831239,209831240|behind=1":"READY_WOLF_ORBS|rise=1267056,1267058|home=1267057,1267059|echo=209831239,209831240|behind=0");
    ModuleLog("READY_LION_VOLLEY|main=12008004|side=12008003|range=30|sinner_stele_skip=9489703,9489706|sinner_ult_swap=30904001>1261210,30904201>1261213");
    if(multishot::ready){
        for(const auto& f:multishot::kFamilies){
            char line[160]{};sprintf_s(line,"READY_MULTISHOT|family=%s|sources=%d|line=%d|cards=%d,%d..%d|pellets=%d..|row_slots=%d|fan=%d",f.name,f.count,f.line,multishot::kMaster[0],multishot::kMaster[1],
                multishot::kMaster[multishot::kTiers-1],f.cloneBase,f.rowSlots,f.fan?1:0);ModuleLog(line);
        }
        for(const auto& f:multishot::kFamilies){
            if(!f.kinds)continue;
            int kinds[3]{};for(int i=0;i<f.count;++i)if(f.kinds[i]<3)++kinds[f.kinds[i]];
            char line[160]{};sprintf_s(line,"READY_MULTISHOT_KINDS|family=%s|spread=%d|home=%d|parallel=%d|side_hook=%d",f.name,kinds[0],kinds[1],kinds[2],
                multishot::sideReady?1:0);
            ModuleLog(line);
        }
        ModuleLog(multishot::heldReady?"READY_MULTISHOT_HELD|update_hook=0x343280":"MULTISHOT_HELD_OFF|held_requests_get_no_copies");
        char fix[160]{};
        sprintf_s(fix,"READY_MULTISHOT_FIX|net_id=%d|fp_refund=%d|held_cap_ms=%llu|no_copy=%d",multishot::netReady?1:0,multishot::fpReady?1:0,
                  multishot::kHeldMaxMs,static_cast<int>(sizeof multishot::kNoCopy/sizeof multishot::kNoCopy[0]));
        ModuleLog(fix);
    }else ModuleLog("MULTISHOT_OFF|abi_guard_failed");
    HANDLE thread=CreateThread(nullptr,0,Stats,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
}

// Debug runtime: register (on=1) or drop (on=0) an invading sinner's character handle. Returns 1 when registered and the
// create hook is live, 0 when registered but the hook is not installed (wrong game image), -1 bad handle, -2 table full.
extern "C" __declspec(dllexport) int SetSinnerSteleOwner(unsigned long long handle,int on) {
    if(!Usable(handle))return -1;
    const LONG64 h=static_cast<LONG64>(handle);
    if(!on){for(auto& slot:sinnerOwners)InterlockedCompareExchange64(&slot,0,h);return 1;}
    for(auto& slot:sinnerOwners)if(slot==h)return hookReady?1:0;
    for(auto& slot:sinnerOwners)if(InterlockedCompareExchange64(&slot,h,0)==0)return hookReady?1:0;
    return -2;
}

// The effects module sees every effect a projectile makes; a homing orb of 狼之猛袭 only makes one where it hits something.
void WolfOrbEnded(const void* bullet) noexcept {
    __try {wolf_orbs::OnEnd(static_cast<const uint8_t*>(bullet));} __except(EXCEPTION_EXECUTE_HANDLER){}
}

BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
