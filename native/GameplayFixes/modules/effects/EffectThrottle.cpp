// Local-only screen effect options for effects that players produce (teammates, the local player).
// Enemy, neutral and unresolved producers always keep the native path, untouched.
//  * Hide: skips *creating* repeated effects, so late co-op fights stay readable and cheaper to render.
//    Skipping returns the empty reference the native functions already return when an effect ID is -1 or
//    allocation fails, so every caller handles it. Teammates: 0 off, 1 thin, 2 heavy, 3 all (nothing a
//    teammate produces is created, including multi-SFX and trails; matched by the character model there).
//    Self: 0..2, only own bullets and hit sparks; own character/TAE/aura effects are never hidden.
//    Own bullets of one id made in the same frame (a multi-shot cast) are hidden or kept together and count once
//    (Volley section). Player bullets born from another one (HitBulletID / intervalCreateBulletId) follow the
//    decision on the first of the cast and count nothing (Chain section). Own bullets of one id fired a few frames apart
//    from different rows (a staggered cast) follow the first of them too (Burst section).
//    深渊 天雷's warning and bolt are a hazard for everyone near, so they stay like enemy effects (Thunder()).
//  * Fade: effects are still created, then drawn fainter through the per-instance RGBA multiplier the
//    renderer reads (SetRGBA). Wrappers created for a player with a fade are tagged at the creators and
//    repainted after each native wrapper update; tags go away with the wrapper (destructor hook).
//    Costs nothing when every fade is 0 and no tagged effect is alive.
//  * Hide by source: per producer, bullets of the chosen sources (potential abilities and other added effects,
//    sorceries/incantations, weapon skills, character skills, ultimate arts, thrown items) make no effects at all,
//    nor do their hits. The Revenant's family has its own switch across all creators.
// The values come from the damage statistics settings page (SetEffectOptions / SetEffectSources exports; the older
// SetEffectThrottleLevel still works), otherwise from the [effects] ini; default everything off.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <initializer_list>
#include "EffectAbi.h"
#include "MinHook.h"

using namespace effects_abi;

namespace {
// Multi and trace creations carry no id worth throttling: full teammate hide and family use model identity.
enum Path : unsigned { PathBullet=0, PathChr=1, PathHit=2, PathMulti=3, PathTrace=4, PathCount=5 };
enum Producer : unsigned { ProducerOther=0, ProducerLocal=1, ProducerTeammate=2, ProducerCount=3 };
struct Rule {DWORD windowMs; DWORD maxPerId;};
// Indexed by Producer (ProducerOther stays 0). Hide 0 off, 1 thin, 2 heavy, 3 all (teammates only);
// fade = percent transparent.
volatile LONG hideLevel[ProducerCount]{};
volatile LONG fadePct[ProducerCount]{};
volatile LONG externalSet=0;            // the settings page has spoken; wins over the ini
constexpr LONG kMaxFadePct=90;
constexpr LONG kMateHideAll=3, kMaxMateHide=3, kMaxSelfHide=2;
struct Settings {
    // [level][path]; level 0 unused. Own character/TAE/aura effects are never hidden (self PathChr = 0);
    // multi/trace rules stay 0 (never throttled at levels 1 and 2).
    Rule mate[3][PathCount]={{},{{400,1},{400,1},{300,1}},{{1000,1},{1000,1},{800,1}}};
    Rule self[3][PathCount]={{},{{500,2},{0,0},{300,2}},{{1000,1},{0,0},{600,1}}};
    DWORD mateBudget[3]={0,10,4};       // creations per teammate per second, all paths together
};
Settings settings{};

using BulletFn=void**(__fastcall*)(void*,void**,int*,void*,float*);
using ChrFn=void**(__fastcall*)(void*,void**,void*,int*,void*);
using HitFn=void(__fastcall*)(void*,void**,void*,int,void*,void*);
using MultiFn=void**(__fastcall*)(void*,void**,void*,void*,unsigned,void*,uint8_t);
using TraceFn=void**(__fastcall*)(void*,void**,void*,void*,unsigned,void*);
using ResolveFn=void*(__fastcall*)(uint64_t);
using KindFn=int(__fastcall*)(void*);
using UpdateFn=uintptr_t(__fastcall*)(void*,void*,void*,void*);
using SetRgbaFn=void(__fastcall*)(void*,const float*);
using DtorFn=void*(__fastcall*)(void*,unsigned);
BulletFn originalBullet=nullptr;
ChrFn originalChr=nullptr;
HitFn originalHit=nullptr;
MultiFn originalMulti=nullptr;
TraceFn originalTrace=nullptr;
HitFn originalHit2=nullptr;
ResolveFn resolveEntity=nullptr;
UpdateFn originalUpdate=nullptr;
SetRgbaFn setRgba=nullptr;
DtorFn originalDtor[3]{};
uintptr_t wrapperVtable[3]{};           // single, multi, trace (rebased)
volatile LONG fadeReady=0;              // update/destructor hooks are in; tagging allowed
uintptr_t gameBase=0;
ULONGLONG (*nowMs)()=GetTickCount64;
thread_local int bulletDepth=0;

// ---------------------------------------------------------------- hide: throttle table
constexpr unsigned kSlotCount=2048, kProbe=8, kTimes=4, kBudgets=16;
// lead: frame (QPC us) of the last own bullet the rule let through; multi: this id has come as a volley.
// burstAt / burstRow / burstOk: the last own bullet of this id decided with its row; burstLead: the row of the last one the
// rule decided (Burst section).
struct Slot {uint64_t owner;int32_t id;uint32_t path;ULONGLONG times[kTimes];bool used;bool multi;ULONGLONG lead;
             ULONGLONG burstAt;const uint8_t* burstRow;const uint8_t* burstLead;bool burstOk;};
struct Budget {uint64_t owner;ULONGLONG start;DWORD count;bool used;};
Slot slots[kSlotCount]{};
Budget budgets[kBudgets]{};
SRWLOCK tableLock=SRWLOCK_INIT;
volatile LONG stats[ProducerCount][PathCount][2]{};   // [..][..][0]=allowed, [1]=skipped

ULONGLONG Newest(const Slot& slot) noexcept {
    ULONGLONG newest=0;for(const auto t:slot.times)if(t>newest)newest=t;return newest;
}
Slot& Lookup(uint64_t owner,Path path,int id) noexcept {
    uint64_t h=owner*0x9E3779B97F4A7C15ull^(static_cast<uint64_t>(static_cast<uint32_t>(id))<<7)^path;
    h^=h>>29;
    Slot* stalest=nullptr;
    for(unsigned i=0;i<kProbe;++i){
        Slot& slot=slots[(h+i)&(kSlotCount-1)];
        if(slot.used&&slot.owner==owner&&slot.id==id&&slot.path==path)return slot;
        if(!slot.used){slot={owner,id,path,{},true};return slot;}
        if(!stalest||Newest(slot)<Newest(*stalest))stalest=&slot;
    }
    *stalest={owner,id,path,{},true};
    return *stalest;
}
bool Spend(uint64_t owner,ULONGLONG now,DWORD budget) noexcept {
    Budget* entry=nullptr;Budget* empty=nullptr;Budget* oldest=nullptr;
    for(auto& b:budgets){
        if(b.used){
            if(b.owner==owner){entry=&b;break;}
            if(!oldest||b.start<oldest->start)oldest=&b;
        }else if(!empty)empty=&b;
    }
    if(!entry){entry=empty?empty:oldest;*entry={owner,now,0,true};}
    if(now-entry->start>=1000){entry->start=now;entry->count=0;}
    if(entry->count>=budget)return false;
    ++entry->count;return true;
}
// ---------------------------------------------------------------- own volleys: thinned per cast, not per bullet
// A spell or skill that fires several bullets at once (numShoot > 1 with shootInterval 0: Glintblade Phalanx 5,
// Carian Phalanx 9, Loretta's Mastery 2x4) creates their flight effects in one frame. For the local player the rest
// of such a volley follows its first bullet and the cast counts once against the own per-id rule. Each extra bullet
// also leaves one bullet and one hit-spark credit for kVolleyCreditMs, spent on ids that never came as a volley:
// what the bullets make when they land (a Phalanx blade's burst is its own bullet) comes one at a time.
// Bullets fired one after another (shootInterval > 0) look like repeated casts and keep the plain rule.
constexpr ULONGLONG kVolleyUs=4000,kVolleyCreditMs=3000;
constexpr LONG kVolleyCreditMax=32;
struct Credit {uint64_t owner;ULONGLONG until;LONG left[2];};   // [0] bullets, [1] hit sparks
Credit credit{};
volatile LONG volleyKept=0,creditKept=0;
ULONGLONG QpcUs() noexcept {
    static LARGE_INTEGER frequency{};
    if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
    LARGE_INTEGER count{};QueryPerformanceCounter(&count);
    const ULONGLONG c=static_cast<ULONGLONG>(count.QuadPart),f=static_cast<ULONGLONG>(frequency.QuadPart);
    return c/f*1000000+c%f*1000000/f;
}
ULONGLONG (*frameUs)()=QpcUs;
// Both under tableLock.
void CreditVolley(uint64_t owner,ULONGLONG now) noexcept {
    if(credit.owner!=owner||now>=credit.until)credit={owner,0,{0,0}};
    credit.until=now+kVolleyCreditMs;
    for(auto& left:credit.left)if(left<kVolleyCreditMax)++left;
}
bool SpendCredit(uint64_t owner,Path path,ULONGLONG now) noexcept {
    LONG& left=credit.left[path==PathHit?1:0];
    if(credit.owner!=owner||now>=credit.until||left<=0)return false;
    --left;return true;
}
// ---------------------------------------------------------------- own bursts: a staggered cast follows its first bullet
// F10 (结晶齐射 Magic 4530: the cast TAE a585 45010 fires its six refId slots 1/15 s apart, each its own chain
// 99285011.. -> .. -> 99285017.. whose first SFX 99291012 is shared, then 99291010 and the projectile 99291011; self thin
// (500 ms / 2) kept two crystals and hid four: "飞弹丢失"). An own bullet of an id whose last own bullet came from another
// BulletParam row within kBurstMs follows that decision and counts nothing; the next one may continue the burst. A stream
// of one row (an emitter firing every shootInterval, a held spell) never matches, so it keeps the plain rule, and the row
// that opened the burst starts a new cast (decided by the rule) even if the last cast has just ended. Teammates keep the
// plain rule (as for volleys).
constexpr ULONGLONG kBurstMs=200;
volatile LONG burstFollowed[2]{};       // kept / skipped
// ---------------------------------------------------------------- chains: a cast's later bullets follow its first
// (兽爪 Beast Claw 10682000: one cast = 7 bullets chained by HitBulletID, 0.09 s apart, all showing hit SFX
// 530172, so the per-id rule kept one to three claws; Gurranq's 10683000 the same with flight SFX 530211).
// When a player bullet's effect is decided by the rule (or as a volley), the BulletParam rows below its own row
// (HitBulletID and intervalCreateBulletId, depth first, at most kChainRows) are noted for that owner with the decision
// until the chain can have run out (sum of lives, at most kChainMaxMs, plus kChainSlackMs). An effect of a bullet whose
// own row is noted for its owner follows that decision and counts nothing, also for teammates (no budget either).
// Matching is by row pointer, so the next cast's first bullet is still decided by the rule. Needs the bullet row
// reader and the param table lookup exactly as analysed (EffectAbi.h); a mismatch or a fault leaves chains off.
void ModuleLog(const char* event,unsigned long code) noexcept;
constexpr unsigned kChainRows=32,kChainSlots=1024,kChainProbe=8;
constexpr ULONGLONG kChainMaxMs=8000,kChainSlackMs=750;
struct ChainSlot {uint64_t owner;const uint8_t* row;ULONGLONG until;bool ok;bool used;};
ChainSlot chains[kChainSlots]{};
struct ChainLast {uint64_t owner;const uint8_t* row;ULONGLONG at;bool ok;};
ChainLast chainLast{};
volatile LONG chainReady=0;             // guards matched; -1 = turned off after a fault
volatile LONG chainFollowed[2]{},chainNoted=0;   // followed kept / skipped, casts noted
volatile LONG bulletSlot=-1;            // BulletParam slot in the repository
using RowLookup=const uint8_t*(*)(int);
RowLookup chainLookup=nullptr;          // BulletParam row by id (the game's table; a fake in the self test)

// Same lookup as homing/WeaponMaster.h (the game's find, kFindRva / kFormatRva). Callers guard with __try.
const uint8_t* SlotTable(const uint8_t* repo,int i) noexcept {
    if(!repo||i<0||i>=0xfe||*reinterpret_cast<const uint32_t*>(repo+0x80+0x48*i)==0)return nullptr;
    const auto* res=*reinterpret_cast<const uint8_t* const*>(repo+0x88+0x48*i);if(!res)return nullptr;
    const auto* file=*reinterpret_cast<const uint8_t* const*>(res+0x80);return file?*reinterpret_cast<const uint8_t* const*>(file+0x80):nullptr;
}
bool TypeIs(const uint8_t* t,const char* type) noexcept {
    const bool offset=(t[0x2d]&0x80)!=0;
    const uint64_t at=offset?*reinterpret_cast<const uint64_t*>(t+0x10):0x0c;
    if(offset&&(at<0x30||at>(64ull<<20)))return false;
    return strncmp(reinterpret_cast<const char*>(t+at),type,32)==0;
}
// The id index: sorted {u32 id, s32 row} pairs, ParamCount of them.
const uint8_t* ParamIndex(const uint8_t* t) noexcept {
    return t+((static_cast<int64_t>(*reinterpret_cast<const int32_t*>(t-0x10))+15)&~int64_t(15));
}
int ParamCount(const uint8_t* t) noexcept {return *reinterpret_cast<const int32_t*>(t-0xc);}
const uint8_t* RowData(const uint8_t* t,int row) noexcept;
const uint8_t* ParamRow(const uint8_t* t,uint32_t id) noexcept {
    const auto* index=ParamIndex(t);
    int lo=0,hi=ParamCount(t)-1,row=-1;
    while(lo<=hi){
        const int mid=(lo+hi)>>1;const uint32_t key=*reinterpret_cast<const uint32_t*>(index+8*static_cast<uintptr_t>(mid));
        if(key==id){row=*reinterpret_cast<const int32_t*>(index+8*static_cast<uintptr_t>(mid)+4);break;}
        if(id<key)hi=mid-1;else lo=mid+1;
    }
    return RowData(t,row);
}
// The i-th row in id order.
const uint8_t* ParamRowAt(const uint8_t* t,int i) noexcept {
    return RowData(t,*reinterpret_cast<const int32_t*>(ParamIndex(t)+8*static_cast<uintptr_t>(i)+4));
}
const uint8_t* RowData(const uint8_t* t,int row) noexcept {
    if(row<0)return nullptr;
    const uint8_t f=t[0x2d];const bool wide=(t[0x2e]&2)!=0;const uintptr_t r=static_cast<uintptr_t>(row);
    uint64_t at=0;
    switch(f&0x7f){
        case 2:at=*reinterpret_cast<const uint32_t*>(t+r*12+0x34);break;
        case 3:at=*reinterpret_cast<const uint32_t*>(t+r*12+0x44);break;
        case 4:at=wide?*reinterpret_cast<const uint64_t*>(t+r*24+0x48):*reinterpret_cast<const uint32_t*>(t+r*12+0x44);break;
        case 5:at=(wide&&(f&0x80))?*reinterpret_cast<const uint64_t*>(t+r*24+0x48):*reinterpret_cast<const uint32_t*>(t+r*12+0x44);break;
        default:return nullptr;
    }
    return at?t+at:nullptr;
}
const uint8_t* GameBulletRow(int id) noexcept {
    const auto* repo=*reinterpret_cast<const uint8_t* const*>(gameBase+kRepoRva);
    int slot=bulletSlot;
    const uint8_t* t=slot>=0?SlotTable(repo,slot):nullptr;
    if(!t||!TypeIs(t,"BULLET_PARAM_ST")){
        t=nullptr;
        for(int i=0;i<0xfe&&!t;++i){const auto* c=SlotTable(repo,i);if(c&&TypeIs(c,"BULLET_PARAM_ST")){t=c;slot=i;}}
        if(!t)return nullptr;
        InterlockedExchange(&bulletSlot,slot);
    }
    return ParamRow(t,static_cast<uint32_t>(id));
}
// The bullet's current BulletParam row (the native hit-SFX reader's way). Callers guard with __try.
const uint8_t* StateRow(const uint8_t* b) noexcept {
    const auto* states=*reinterpret_cast<const int32_t* const*>(b+kBulletStates);
    if(!states)return nullptr;
    const int32_t state=states[*reinterpret_cast<const uint32_t*>(b+kBulletStateIndex)];
    if(state<1||state>3)return nullptr;
    return *reinterpret_cast<const uint8_t* const*>(b+kBulletRowRef[state-1]);
}
// The bullet's own row, only when the effect being made is one of that row's SFX (else it is not this bullet's row).
const uint8_t* BulletRow(void* bullet,int sfx) noexcept {
    if(chainReady<=0||!bullet||sfx<0)return nullptr;
    __try {
        const auto* row=StateRow(static_cast<const uint8_t*>(bullet));
        if(!row)return nullptr;
        const bool mine=*reinterpret_cast<const int32_t*>(row+kRowFlightSfx)==sfx||*reinterpret_cast<const int32_t*>(row+kRowHitSfx)==sfx||
                        *reinterpret_cast<const int32_t*>(row+kRowFlickSfx)==sfx;
        return mine?row:nullptr;
    } __except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
float RowLife(const uint8_t* row) noexcept {
    const float life=*reinterpret_cast<const float*>(row+kRowLife);
    return life>0.f&&life<kChainMaxMs/1000.f?life:(life==0.f?0.f:kChainMaxMs/1000.f);   // -1 = lives until removed
}
// Rows below root, depth first; span = latest end (seconds) a descendant can have. Callers guard with __try.
unsigned ChainRows(const uint8_t* root,const uint8_t* (&rows)[kChainRows],float& span) noexcept {
    struct Item {const uint8_t* row;float start;};
    Item stack[kChainRows];unsigned top=0,count=0;
    stack[top++]={root,0.f};span=0.f;
    while(top){
        const Item item=stack[--top];
        const float born=item.start+RowLife(item.row);   // a child comes at the latest when its parent ends
        for(const uintptr_t field:{kRowHitBullet,kRowIntervalBullet}){
            const int id=*reinterpret_cast<const int32_t*>(item.row+field);
            if(id<=0)continue;
            const uint8_t* child=chainLookup(id);
            if(!child||child==root)continue;
            bool seen=false;for(unsigned i=0;i<count;++i)if(rows[i]==child){seen=true;break;}
            if(seen||count>=kChainRows)continue;
            rows[count++]=child;
            const float end=born+RowLife(child);if(end>span)span=end;
            if(top<kChainRows)stack[top++]={child,born};
        }
    }
    return count;
}
// Caller holds tableLock.
ChainSlot* ChainFind(uint64_t owner,const uint8_t* row,ULONGLONG now) noexcept {
    const uint64_t h=(owner*0x9E3779B97F4A7C15ull)^(reinterpret_cast<uintptr_t>(row)>>3);
    for(unsigned i=0;i<kChainProbe;++i){
        ChainSlot& slot=chains[(h+i)&(kChainSlots-1)];
        if(slot.used&&slot.owner==owner&&slot.row==row)return now<slot.until?&slot:nullptr;
    }
    return nullptr;
}
// Caller holds tableLock. Takes the key's own slot, else a free or run-out one, else the one that runs out first.
void ChainPut(uint64_t owner,const uint8_t* row,ULONGLONG until,bool ok,ULONGLONG now) noexcept {
    const uint64_t h=(owner*0x9E3779B97F4A7C15ull)^(reinterpret_cast<uintptr_t>(row)>>3);
    ChainSlot* pick=nullptr;
    for(unsigned i=0;i<kChainProbe;++i){
        ChainSlot& slot=chains[(h+i)&(kChainSlots-1)];
        if(slot.used&&slot.owner==owner&&slot.row==row){pick=&slot;break;}
        if(!pick){pick=&slot;continue;}
        const bool slotFree=!slot.used||now>=slot.until,pickFree=!pick->used||now>=pick->until;
        if((slotFree&&!pickFree)||(!slotFree&&!pickFree&&slot.until<pick->until))pick=&slot;
    }
    *pick={owner,row,until,ok,true};
}
// A bullet's effect was decided (not followed): its descendants follow that decision.
void ChainNote(uint64_t owner,const uint8_t* row,bool ok,ULONGLONG now) noexcept {
    if(!row||chainReady<=0||!chainLookup)return;
    const uint8_t* rows[kChainRows]{};unsigned count=0;float span=0.f;
    __try {
        if(*reinterpret_cast<const int32_t*>(row+kRowHitBullet)<=0&&*reinterpret_cast<const int32_t*>(row+kRowIntervalBullet)<=0)return;
        AcquireSRWLockShared(&tableLock);
        const bool same=chainLast.owner==owner&&chainLast.row==row&&chainLast.ok==ok&&now-chainLast.at<=kVolleyUs/1000+1;
        ReleaseSRWLockShared(&tableLock);
        if(same)return;   // the rest of a volley
        count=ChainRows(row,rows,span);
    } __except(EXCEPTION_EXECUTE_HANDLER){
        if(InterlockedExchange(&chainReady,-1)>0)ModuleLog("CHAINS_OFF|fault",0);
        return;
    }
    const ULONGLONG spanMs=span>0.f?static_cast<ULONGLONG>(span*1000.f):0;
    const ULONGLONG until=now+(spanMs<kChainMaxMs?spanMs:kChainMaxMs)+kChainSlackMs;
    AcquireSRWLockExclusive(&tableLock);
    chainLast={owner,row,now,ok};
    for(unsigned i=0;i<count;++i)ChainPut(owner,rows[i],until,ok,now);
    ReleaseSRWLockExclusive(&tableLock);
    if(count)InterlockedIncrement(&chainNoted);
}

bool Decide(Producer producer,uint64_t owner,Path path,int id,const uint8_t* row) noexcept {
    if(producer==ProducerOther)return true;
    const LONG current=hideLevel[producer];
    if(current<=0)return true;
    if(producer==ProducerTeammate&&current==kMateHideAll)return false;
    if(current>2)return true;
    if(producer==ProducerLocal&&path==PathChr)return true;
    const Rule& rule=producer==ProducerTeammate?settings.mate[current][path]:settings.self[current][path];
    if(!rule.maxPerId)return true;
    const ULONGLONG now=nowMs();
    if(row){
        AcquireSRWLockShared(&tableLock);
        const ChainSlot* chain=ChainFind(owner,row,now);
        const bool follow=chain!=nullptr,ok=chain&&chain->ok;
        ReleaseSRWLockShared(&tableLock);
        if(follow){InterlockedIncrement(&chainFollowed[ok?0:1]);return ok;}
    }
    const bool own=producer==ProducerLocal;
    const ULONGLONG frame=own&&path==PathBullet?frameUs():0;
    AcquireSRWLockExclusive(&tableLock);
    Slot& slot=Lookup(owner,path,id);
    bool ok=true,kept=false,credited=false,burst=false;
    if(frame&&slot.lead&&frame-slot.lead<=kVolleyUs){
        kept=slot.multi=true;CreditVolley(owner,now);
    }else if(frame&&row&&slot.burstRow&&slot.burstRow!=row&&slot.burstLead!=row&&now-slot.burstAt<=kBurstMs){
        ok=slot.burstOk;burst=true;
    }else{
        unsigned recent=0;
        for(const auto t:slot.times)if(t&&now-t<rule.windowMs)++recent;
        ok=recent<rule.maxPerId;
        if(ok&&producer==ProducerTeammate)ok=Spend(owner,now,settings.mateBudget[current]);
        if(ok){
            unsigned victim=0;
            for(unsigned i=1;i<kTimes;++i)if(slot.times[i]<slot.times[victim])victim=i;
            slot.times[victim]=now;
            if(frame)slot.lead=frame;
        }else if(own&&!slot.multi&&SpendCredit(owner,path,now))ok=credited=true;
    }
    if(frame&&row){slot.burstAt=now;slot.burstRow=row;slot.burstOk=ok;if(!burst)slot.burstLead=row;}
    ReleaseSRWLockExclusive(&tableLock);
    if(burst)InterlockedIncrement(&burstFollowed[ok?0:1]);
    if(kept)InterlockedIncrement(&volleyKept);
    if(credited)InterlockedIncrement(&creditKept);
    if(row)ChainNote(owner,row,ok,now);
    return ok;
}
// row: the bullet's own BulletParam row (bullet effects only), for chains.
bool Allow(Producer producer,uint64_t owner,Path path,int id,const uint8_t* row=nullptr) noexcept {
    const bool ok=Decide(producer,owner,path,id,row);
    InterlockedIncrement(&stats[producer][path][ok?0:1]);
    return ok;
}

// ---------------------------------------------------------------- 深渊 天雷: never hidden or faded
// The storm (Abyss option 7) is fired by the player's own behavior, but its bolts hit the owner and teammates too, so
// its warning circle and bolt are drawn like enemy effects. The warning FXR 645110 is on no other player bullet; the
// bolt 334032 is shared with the red-lightning passives, so it only counts within kThunderBoltMs of a warning from the
// same owner (each bolt lands 1 s after its warning).
constexpr int kThunderWarningSfx=645110,kThunderBoltSfx=334032;
constexpr ULONGLONG kThunderBoltMs=2000;
struct Warned {uint64_t owner;ULONGLONG at;};
Warned warned[8]{};
volatile LONG thunderKept=0;
bool Thunder(uint64_t owner,int sfx) noexcept {
    if(sfx!=kThunderWarningSfx&&sfx!=kThunderBoltSfx)return false;
    const ULONGLONG now=nowMs();
    bool hazard=sfx==kThunderWarningSfx;
    AcquireSRWLockExclusive(&tableLock);
    if(hazard){
        Warned* slot=&warned[0];
        for(auto& w:warned){if(w.at&&w.owner==owner){slot=&w;break;}if(w.at<slot->at)slot=&w;}
        *slot={owner,now};
    }else{
        for(const auto& w:warned)if(w.at&&w.owner==owner&&now-w.at<=kThunderBoltMs){hazard=true;break;}
    }
    ReleaseSRWLockExclusive(&tableLock);
    if(hazard)InterlockedIncrement(&thunderKept);
    return hazard;
}

// ---------------------------------------------------------------- fade: wrapper tags
// Open addressing, linear probing, backward-shift deletion (no tombstones). Never fuller than kTagLimit.
struct TagEntry {void* wrapper;uintptr_t vtable;int32_t id;uint32_t producer;};
constexpr unsigned kTagCapacity=4096, kTagLimit=3072;
TagEntry tags[kTagCapacity]{};
volatile LONG tagCount=0;
SRWLOCK tagLock=SRWLOCK_INIT;
volatile LONG fadeStats[6]{};           // tagged, refused (not a wrapper / table full), painted, mismatch, finished, destroyed
enum FadeStat {Tagged=0,Refused,Painted,Mismatch,Finished,Destroyed};

unsigned TagHome(const void* wrapper) noexcept {
    return static_cast<unsigned>((reinterpret_cast<uintptr_t>(wrapper)*0x9E3779B97F4A7C15ull)>>52)&(kTagCapacity-1);
}
// Caller holds tagLock (either mode).
int TagFind(const void* wrapper) noexcept {
    for(unsigned i=TagHome(wrapper),n=0;n<kTagCapacity;i=(i+1)&(kTagCapacity-1),++n){
        if(!tags[i].wrapper)return -1;
        if(tags[i].wrapper==wrapper)return static_cast<int>(i);
    }
    return -1;
}
bool TagInsert(const TagEntry& entry) noexcept {
    bool ok=false;
    AcquireSRWLockExclusive(&tagLock);
    for(unsigned i=TagHome(entry.wrapper),n=0;n<kTagCapacity;i=(i+1)&(kTagCapacity-1),++n){
        if(tags[i].wrapper==entry.wrapper){tags[i]=entry;ok=true;break;}
        if(!tags[i].wrapper){
            if(static_cast<unsigned>(tagCount)>=kTagLimit)break;
            tags[i]=entry;InterlockedIncrement(&tagCount);ok=true;break;
        }
    }
    ReleaseSRWLockExclusive(&tagLock);
    return ok;
}
bool TagErase(const void* wrapper) noexcept {
    AcquireSRWLockExclusive(&tagLock);
    const int found=TagFind(wrapper);
    if(found>=0){
        unsigned hole=static_cast<unsigned>(found);
        for(unsigned next=(hole+1)&(kTagCapacity-1);tags[next].wrapper;next=(next+1)&(kTagCapacity-1)){
            const unsigned home=TagHome(tags[next].wrapper);
            // The entry at `next` may fill the hole unless its home lies cyclically in (hole, next].
            const bool stays=hole<=next?(hole<home&&home<=next):(hole<home||home<=next);
            if(!stays){tags[hole]=tags[next];hole=next;}
        }
        tags[hole]={};InterlockedDecrement(&tagCount);
    }
    ReleaseSRWLockExclusive(&tagLock);
    return found>=0;
}
bool TagGet(const void* wrapper,TagEntry& out) noexcept {
    AcquireSRWLockShared(&tagLock);
    const int found=TagFind(wrapper);
    if(found>=0)out=tags[found];
    ReleaseSRWLockShared(&tagLock);
    return found>=0;
}
int WrapperClass(uintptr_t vtable) noexcept {
    for(int i=0;i<3;++i)if(wrapperVtable[i]&&vtable==wrapperVtable[i])return i;
    return -1;
}
bool FadeWanted(Producer producer) noexcept {return producer!=ProducerOther&&fadeReady&&fadePct[producer]>0;}
// Called with each creator's result. Tags a player wrapper whose source has a fade; otherwise makes sure a
// reused address carries no old tag.
void Note(void** ref,Producer producer) noexcept {
    const bool want=FadeWanted(producer);
    if(!ref||(!want&&tagCount==0))return;
    TagEntry entry{nullptr,0,0,producer};
    __try {
        entry.wrapper=*ref;
        if(!entry.wrapper)return;
        if(want){
            entry.vtable=*static_cast<uintptr_t*>(entry.wrapper);
            entry.id=*reinterpret_cast<int32_t*>(static_cast<uint8_t*>(entry.wrapper)+kWrapperEffectId);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){if(want)InterlockedIncrement(&fadeStats[Refused]);return;}
    if(!want){TagErase(entry.wrapper);return;}
    if(WrapperClass(entry.vtable)<0||!TagInsert(entry)){TagErase(entry.wrapper);InterlockedIncrement(&fadeStats[Refused]);return;}
    InterlockedIncrement(&fadeStats[Tagged]);
}
// Blending usually multiplies colour by alpha, so each lane gets the square root of the target factor:
// "60% transparent" lands between 40% (colour x alpha) and 63% (colour or alpha alone) of the brightness.
void Scale(uint32_t tint,LONG pct,float rgba[4]) noexcept {
    const float k=pct>0?sqrtf(static_cast<float>(100-pct)/100.f):1.f;
    for(unsigned i=0;i<4;++i)rgba[i]=static_cast<float>((tint>>(8*i))&0xffu)/255.f*k;
}
// false = the address no longer holds the tagged wrapper; the tag must go.
bool Paint(void* wrapper,const TagEntry& tag) noexcept {
    __try {
        auto* w=static_cast<uint8_t*>(wrapper);
        if(*reinterpret_cast<uintptr_t*>(w)!=tag.vtable||*reinterpret_cast<int32_t*>(w+kWrapperEffectId)!=tag.id)return false;
        if(*reinterpret_cast<int32_t*>(w+kWrapperState)!=kWrapperLive)return true;   // not created yet / finishing
        float rgba[4];Scale(*reinterpret_cast<uint32_t*>(w+kWrapperTint),fadePct[tag.producer],rgba);
        if(tag.vtable==wrapperVtable[1]){
            auto* begin=*reinterpret_cast<uint8_t**>(w+kWrapperRef);
            auto* end=*reinterpret_cast<uint8_t**>(w+kWrapperRef+8);
            if(!begin||end<begin)return true;
            const uintptr_t span=static_cast<uintptr_t>(end-begin);
            if(span%kMultiStride||span/kMultiStride>kMaxMultiRefs)return true;
            for(uint8_t* ref=begin;ref<end;ref+=kMultiStride)setRgba(ref,rgba);
        }else setRgba(w+kWrapperRef,rgba);
        InterlockedIncrement(&fadeStats[Painted]);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
// Replaces the manager's CALL 0x140ED6EA0(W, context): run the native update, then repaint a tagged
// wrapper with its source's current fade (100% restores the native tint).
uintptr_t __fastcall HookUpdate(void* wrapper,void* context,void* r8,void* r9) {
    const uintptr_t result=originalUpdate(wrapper,context,r8,r9);
    if(tagCount>0&&wrapper){
        TagEntry tag{};
        if(TagGet(wrapper,tag)){
            if(static_cast<uint32_t>(result)==0){TagErase(wrapper);InterlockedIncrement(&fadeStats[Finished]);}
            else if(!Paint(wrapper,tag)){TagErase(wrapper);InterlockedIncrement(&fadeStats[Mismatch]);}
        }
    }
    return result;
}
template<int Class> void* __fastcall HookDtor(void* wrapper,unsigned flags) {
    if(tagCount>0&&TagErase(wrapper))InterlockedIncrement(&fadeStats[Destroyed]);
    return originalDtor[Class](wrapper,flags);
}

// ---------------------------------------------------------------- producer classification
// Only a pointer-equal local player or a handle listed in the native HUD teammate collection
// counts as a player producer. Hostile PlayerIns (invaders), spirits and NPCs stay "other".
Producer ClassifyChr(void* chr,uint64_t& handle) noexcept {
    __try {
        if(!chr)return ProducerOther;
        auto* world=*reinterpret_cast<uint8_t**>(gameBase+kWorldGlobalRva);
        if(world&&*reinterpret_cast<void**>(world+kWorldLocalPlayer)==chr){
            handle=*reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(chr)+kChrHandle);return ProducerLocal;
        }
        auto* party=*reinterpret_cast<uint8_t**>(gameBase+kPartyGlobalRva);
        if(!party)return ProducerOther;
        auto* list=*reinterpret_cast<uint8_t**>(party+kPartyList);
        if(!list)return ProducerOther;
        const int count=*reinterpret_cast<int*>(list+kPartyCount);
        if(count<=0||count>kMaxPartyEntries)return ProducerOther;
        const uint64_t h=*reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(chr)+kChrHandle);
        if(static_cast<uint32_t>(h)==0xffffffffu)return ProducerOther;
        for(int i=0;i<count;++i)if(*reinterpret_cast<uint64_t*>(list+kPartyHandles+static_cast<uintptr_t>(i)*kPartyStride)==h){handle=h;return ProducerTeammate;}
        return ProducerOther;
    } __except(EXCEPTION_EXECUTE_HANDLER){return ProducerOther;}
}
int EntityKind(void* object) noexcept {
    const auto* vtable=*reinterpret_cast<const uintptr_t* const*>(object);
    return reinterpret_cast<KindFn>(vtable[kEntityKindSlot/sizeof(uintptr_t)])(object);
}
// Family is separate from Producer: a kept family effect must never enter player fade, budgets, chains or spells.
volatile LONG familyReady=0,familyEnabled=0;
// The high dword of a ChrSet handle encodes the index in bits 0..10. Restrict it to the dedicated buddy pool,
// and check the full handle again at the actual entry. No lookup by appearance, NPC id or team type.
const uint8_t* BuddyAt(const uint8_t* world,uint64_t h,const void* expected=nullptr) noexcept {
    const uint32_t key=static_cast<uint32_t>(h>>32);
    if(!world||!h||key==0xffffffffu)return nullptr;
    const auto* pool=world+kBuddyPool;
    const int index=key&0x7ff;
    const int count=*reinterpret_cast<const int*>(pool+kPoolCount);
    if(index>=count||count>4096)return nullptr;
    const auto* entries=*reinterpret_cast<const uint8_t* const*>(pool+kPoolEntries);
    const auto* chr=entries?*reinterpret_cast<const uint8_t* const*>(entries+kPoolStride*index):nullptr;
    if(expected&&chr!=expected)return nullptr;
    return chr&&*reinterpret_cast<const uint64_t*>(chr+kChrSetHandle)==h?chr:nullptr;
}
// Called only on a verified player. Check every slot regardless of state (summoning, recall, death effects).
bool OwnsFamily(const uint8_t* world,const uint8_t* player,uint64_t buddy,void* model) noexcept {
    __try {
        const auto* modules=*reinterpret_cast<const uint8_t* const*>(player+kChrModules);
        const auto* wrapper=modules?*reinterpret_cast<const uint8_t* const*>(modules+kFamilyModule):nullptr;
        if(!wrapper||*reinterpret_cast<const uintptr_t*>(wrapper)!=gameBase+kFamilyVtableRva||
           *reinterpret_cast<const void* const*>(wrapper+kFamilyOwner)!=player)return false;
        const auto* state=*reinterpret_cast<const uint8_t* const*>(wrapper+kFamilyState);
        if(!state)return false;
        const uint64_t owner=*reinterpret_cast<const uint64_t*>(state);
        if(!owner||(owner>>32)==0xffffffffu||owner!=*reinterpret_cast<const uint64_t*>(player+kChrSetHandle))return false;
        for(unsigned i=0;i<3;++i){
            const uint64_t h=*reinterpret_cast<const uint64_t*>(state+kFamilyFirst+i*kFamilyStride);
            if(buddy){if(h==buddy)return true;continue;}
            const auto* member=BuddyAt(world,h);
            if(member&&*reinterpret_cast<void* const*>(member+kChrModel)==model)return true;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    return false;
}
// Model-only calls share one HUD walk with fade/level 3. On character paths, reject non-buddies by one
// indexed pool read before looking up a single teammate. Read live slots so respawns cannot leave stale models.
Producer ClassifyModel(void* model,Producer* family=nullptr,void* actor=nullptr) noexcept {
    __try {
        if(!model&&!actor)return ProducerOther;
        auto* world=*reinterpret_cast<uint8_t**>(gameBase+kWorldGlobalRva);
        auto* localChr=world?*reinterpret_cast<uint8_t**>(world+kWorldLocalPlayer):nullptr;
        if(model&&localChr&&*reinterpret_cast<void**>(localChr+kChrModel)==model)return ProducerLocal;
        uint64_t buddy=0;
        if(actor){
            buddy=*reinterpret_cast<const uint64_t*>(static_cast<uint8_t*>(actor)+kChrSetHandle);
            if(!BuddyAt(world,buddy,actor))return ProducerOther;
        }
        if(family&&localChr&&OwnsFamily(world,localChr,buddy,model)){*family=ProducerLocal;return ProducerOther;}
        if(!resolveEntity)return ProducerOther;
        auto* party=*reinterpret_cast<uint8_t**>(gameBase+kPartyGlobalRva);
        if(!party)return ProducerOther;
        auto* list=*reinterpret_cast<uint8_t**>(party+kPartyList);
        if(!list)return ProducerOther;
        const int count=*reinterpret_cast<int*>(list+kPartyCount);
        if(count<=0||count>kMaxPartyEntries)return ProducerOther;
        for(int i=0;i<count;++i){
            const uint64_t h=*reinterpret_cast<uint64_t*>(list+kPartyHandles+static_cast<uintptr_t>(i)*kPartyStride);
            if(static_cast<uint32_t>(h)==0xffffffffu)continue;
            auto* chr=static_cast<uint8_t*>(resolveEntity(h));
            if(!chr||chr==localChr||EntityKind(chr)!=kKindCharacter)continue;
            if(model&&*reinterpret_cast<void**>(chr+kChrModel)==model)return ProducerTeammate;
            if(family&&localChr&&*reinterpret_cast<uint64_t*>(chr+kChrHandle)==h&&OwnsFamily(world,chr,buddy,model)){
                *family=ProducerTeammate;return ProducerOther;
            }
        }
        return ProducerOther;
    } __except(EXCEPTION_EXECUTE_HANDLER){return ProducerOther;}
}
Producer ClassifyActor(void* chr,uint64_t& handle,Producer* family) noexcept {
    const Producer p=ClassifyChr(chr,handle);
    if(p==ProducerOther&&family&&familyEnabled)ClassifyModel(nullptr,family,chr);
    return p;
}
// Same sequence BulletSfx runs natively on its shooter handle.
Producer ClassifyBullet(void* bullet,uint64_t& handle,Producer* family=nullptr) noexcept {
    __try {
        if(!bullet||!resolveEntity)return ProducerOther;
        void* shooter=resolveEntity(*reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(bullet)+kBulletShooter));
        if(!shooter||EntityKind(shooter)!=kKindCharacter)return ProducerOther;
        return ClassifyActor(shooter,handle,family);
    } __except(EXCEPTION_EXECUTE_HANDLER){return ProducerOther;}
}
// The hit record's source (+0x228), never the victim: character, or bullet -> shooter (that bullet in *fromBullet).
Producer ClassifyHit(void* hit,uint64_t& handle,void** fromBullet=nullptr,Producer* family=nullptr) noexcept {
    __try {
        if(!hit||!resolveEntity)return ProducerOther;
        void* source=*reinterpret_cast<void**>(static_cast<uint8_t*>(hit)+kHitSource);
        if(!source)return ProducerOther;
        const int kind=EntityKind(source);
        if(kind==kKindCharacter)return ClassifyActor(source,handle,family);
        if(kind!=kKindBullet)return ProducerOther;
        void* bullet=resolveEntity(*reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(source)+kChrHandle));
        if(!bullet)return ProducerOther;
        const Producer producer=ClassifyBullet(bullet,handle,family);
        if(fromBullet&&(producer!=ProducerOther||(family&&*family!=ProducerOther)))*fromBullet=bullet;
        return producer;
    } __except(EXCEPTION_EXECUTE_HANDLER){return ProducerOther;}
}
int ReadId(const int* id) noexcept {
    __try {return id?*id:-1;} __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
}

// ---------------------------------------------------------------- hide by source
// The settings page's 按来源隐藏: a mask per producer; bit (source-1) set = bullets of that source make no effects
// (flight, hit, flick) and their hits no sparks. A bullet's source, first match wins:
//  1. its row's own AtkParam_Pc subCategory: 123 ultimate art, 122 character skill, 111/112 weapon skill;
//  2. the request's BehaviorParam id (TAE and SpEffect shots; every bullet spawned below them keeps it): the tags of
//     the behavior's bullet, else potential/other when some SpEffectParam row fires it, else none;
//  3. the request's Magic id (only the spell shot path sets it): sorcery/incantation;
//  4. a thrown Goods id, direct or carried through a split in the Scholar XP field. Never infer from the row:
//     Craftsman reuses hundreds of the very same explosion rows without throwing the item.
//  5. otherwise: its row's place in the param graph (below a Magic bullet ref = spell, below a tagged row = that tag,
//     below a SpEffect behavior's bullet = potential/other). Any other bullet of the local player counts as
//     potential/other (event scripts and DLLs fire those); a teammate's stays none, in case remote requests come
//     without the two ids.
// The maps are built on the Control thread the first time a mask is on, and again when a table moves; two static
// buffers alternate. The creator hooks do one row lookup and at most one behavior lookup.
enum Source : uint8_t {SourceNone=0,SourcePassive,SourceSpell,SourceArt,SourceSkill,SourceUlt,SourceItem,SourceFamily,SourceCount};
constexpr LONG kSourceAll=(1<<(SourceCount-1))-1;
constexpr LONG kItemMask=1<<(SourceItem-1),kFamilyMask=1<<(SourceFamily-1);
static_assert(kItemMask==32&&kFamilyMask==64&&kSourceAll==127);
constexpr const char* kSourceName[SourceCount]={"none","passive","spell","art","skill","ult","item","family"};
volatile LONG sourceMask[ProducerCount]{};
volatile LONG itemReady=0;
void UpdateFamilySwitch() noexcept {
    InterlockedExchange(&familyEnabled,familyReady>0&&((sourceMask[ProducerLocal]|sourceMask[ProducerTeammate])&kFamilyMask)?1:0);
}
volatile LONG externalSources=0;        // the settings page has sent masks; wins over the ini
volatile LONG sourceReady=0;            // guards matched; -1 = off (guards or repeated faults)
volatile LONG sourceHidden[SourceCount]{},sourceKept[SourceCount]{};
struct RowSource {const uint8_t* row;uint8_t own,graph;};
struct BehaviorSource {int32_t id;uint8_t source;};
constexpr unsigned kRowBits=15,kRowSources=1u<<kRowBits,kBehaviorBits=15,kBehaviorSources=1u<<kBehaviorBits;
constexpr unsigned kRowFill=kRowSources/4*3,kBehaviorFill=kBehaviorSources/4*3,kGraphRows=64;
struct SourceTables {const uint8_t* atk;const uint8_t* bullet;const uint8_t* behavior;const uint8_t* magic;const uint8_t* spEffect;const uint8_t* goods;};
constexpr unsigned kMaxThrown=512;
struct SourceMaps {
    RowSource rows[kRowSources];BehaviorSource behaviors[kBehaviorSources];
    unsigned rowCount,behaviorCount,own,passiveBehaviors,spellRoots,dropped;SourceTables tables;
    int32_t thrown[kMaxThrown];unsigned thrownCount;
};
SourceMaps sourceMaps[2]{};
SourceMaps* volatile sourceLive=nullptr;
HANDLE sourceWake=nullptr;

unsigned RowHome(const uint8_t* row) noexcept {
    return static_cast<unsigned>((reinterpret_cast<uintptr_t>(row)*0x9E3779B97F4A7C15ull)>>(64-kRowBits));
}
unsigned BehaviorHome(int32_t id) noexcept {
    return static_cast<unsigned>((static_cast<uint64_t>(static_cast<uint32_t>(id))*0x9E3779B97F4A7C15ull)>>(64-kBehaviorBits));
}
const RowSource* FindRow(const SourceMaps& m,const uint8_t* row) noexcept {
    for(unsigned i=RowHome(row),n=0;n<kRowSources;i=(i+1)&(kRowSources-1),++n){
        const RowSource& e=m.rows[i];
        if(e.row==row)return &e;
        if(!e.row)return nullptr;
    }
    return nullptr;
}
RowSource* PutRow(SourceMaps& m,const uint8_t* row) noexcept {
    for(unsigned i=RowHome(row),n=0;n<kRowSources;i=(i+1)&(kRowSources-1),++n){
        RowSource& e=m.rows[i];
        if(e.row==row)return &e;
        if(!e.row){
            if(m.rowCount>=kRowFill){++m.dropped;return nullptr;}
            e.row=row;++m.rowCount;return &e;
        }
    }
    return nullptr;
}
uint8_t FindBehavior(const SourceMaps& m,int32_t id) noexcept {
    for(unsigned i=BehaviorHome(id),n=0;n<kBehaviorSources;i=(i+1)&(kBehaviorSources-1),++n){
        const BehaviorSource& e=m.behaviors[i];
        if(!e.source)return SourceNone;
        if(e.id==id)return e.source;
    }
    return SourceNone;
}
// An id already there keeps the higher source.
void PutBehavior(SourceMaps& m,int32_t id,uint8_t source) noexcept {
    for(unsigned i=BehaviorHome(id),n=0;n<kBehaviorSources;i=(i+1)&(kBehaviorSources-1),++n){
        BehaviorSource& e=m.behaviors[i];
        if(e.source&&e.id==id){if(source>e.source)e.source=source;return;}
        if(!e.source){
            if(m.behaviorCount>=kBehaviorFill){++m.dropped;return;}
            e={id,source};++m.behaviorCount;return;
        }
    }
}
uint8_t TagSource(const uint8_t* atk) noexcept {
    uint8_t best=SourceNone;
    if(!atk)return best;
    for(const uintptr_t at:kAtkSubCategory){
        const uint8_t tag=atk[at];
        const uint8_t s=tag==123?SourceUlt:tag==122?SourceSkill:(tag==111||tag==112)?SourceArt:SourceNone;
        if(s>best)best=s;
    }
    return best;
}
// Everything below is called by BuildSourceMaps, under its __try.
const uint8_t* RowById(const uint8_t* t,int32_t id) noexcept {return id>0?ParamRow(t,static_cast<uint32_t>(id)):nullptr;}
uint8_t RowTag(const SourceTables& t,const uint8_t* bullet) noexcept {
    return TagSource(RowById(t.atk,*reinterpret_cast<const int32_t*>(bullet+kRowAtkId)));
}
// The root and every row below it (HitBulletID, intervalCreateBulletId; at most kGraphRows) get at least `source`.
void MarkGraph(SourceMaps& m,const SourceTables& t,const uint8_t* root,uint8_t source) noexcept {
    const uint8_t* rows[kGraphRows];unsigned count=0,next=0;
    rows[count++]=root;
    while(next<count){
        const uint8_t* row=rows[next++];
        if(RowSource* e=PutRow(m,row))if(source>e->graph)e->graph=source;
        for(const uintptr_t field:{kRowHitBullet,kRowIntervalBullet}){
            const uint8_t* child=RowById(t.bullet,*reinterpret_cast<const int32_t*>(row+field));
            if(!child||count>=kGraphRows)continue;
            bool seen=false;for(unsigned i=0;i<count;++i)if(rows[i]==child){seen=true;break;}
            if(!seen)rows[count++]=child;
        }
    }
}
// Only projectile goods with a throwing animation. Excludes perfumes, branches, reusable tools and flask buffs.
bool ThrowAnimation(uint8_t anim) noexcept {
    switch(anim){
        case 1:case 2:case 17:case 22: return true; // rings, kukri, knives/darts, harpoons
        case 3:case 42:case 64: return true;        // pots, hefty pots and thrown stones
        case 7:case 57:case 58:case 59:return true; // ground throws, glintstone and gravity stones
        default:return false;
    }
}
// Optional extension of the sorted PARAM index. A bad/missing Goods table must not disable the original maps.
void IndexThrown(SourceMaps& m,const uint8_t* goods) noexcept {
    if(!goods)return;
    __try {
        const auto* index=ParamIndex(goods);
        for(int i=0,n=ParamCount(goods);i<n;++i){
            const uint8_t* row=ParamRowAt(goods,i);
            if(!row||(row[kGoodsCategory]!=kRefBullet&&row[kGoodsAltCategory]!=kRefBullet)||!ThrowAnimation(row[kGoodsUseAnim]))continue;
            if(m.thrownCount==kMaxThrown){++m.dropped;continue;}
            m.thrown[m.thrownCount++]=*reinterpret_cast<const int32_t*>(index+8*static_cast<uintptr_t>(i));
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){m.thrownCount=0;++m.dropped;}
}
bool IsThrown(const SourceMaps& m,int32_t id) noexcept {
    unsigned lo=0,hi=m.thrownCount;
    while(lo<hi){
        const unsigned mid=(lo+hi)/2;
        if(m.thrown[mid]==id)return true;
        if(id<m.thrown[mid])hi=mid;else lo=mid+1;
    }
    return false;
}
void BuildSourceMaps(SourceMaps& m,const SourceTables& t) noexcept {
    memset(&m,0,sizeof(m));m.tables=t;
    // Tagged rows, and everything below them.
    for(int i=0,n=ParamCount(t.bullet);i<n;++i){
        const uint8_t* row=ParamRowAt(t.bullet,i);
        const uint8_t tag=row?RowTag(t,row):SourceNone;
        if(!tag)continue;
        if(RowSource* e=PutRow(m,row)){e->own=tag;++m.own;}
        MarkGraph(m,t,row,tag);
    }
    // Behaviors firing a tagged bullet.
    const auto* behaviorIndex=ParamIndex(t.behavior);
    for(int i=0,n=ParamCount(t.behavior);i<n;++i){
        const uint8_t* row=ParamRowAt(t.behavior,i);
        if(!row||row[kBehaviorRefType]!=kRefBullet)continue;
        const uint8_t* bullet=RowById(t.bullet,*reinterpret_cast<const int32_t*>(row+kBehaviorRefId));
        const uint8_t tag=bullet?RowTag(t,bullet):SourceNone;
        if(tag)PutBehavior(m,*reinterpret_cast<const int32_t*>(behaviorIndex+8*static_cast<uintptr_t>(i)),tag);
    }
    // Behaviors a SpEffect fires (potential abilities, relics, talents, weapon effects), unless tagged.
    for(int i=0,n=ParamCount(t.spEffect);i<n;++i){
        const uint8_t* row=ParamRowAt(t.spEffect,i);
        const int32_t id=row?*reinterpret_cast<const int32_t*>(row+kSpEffectBehavior):-1;
        const uint8_t* behavior=RowById(t.behavior,id);
        if(!behavior||FindBehavior(m,id)!=SourceNone)continue;
        PutBehavior(m,id,SourcePassive);++m.passiveBehaviors;
        if(behavior[kBehaviorRefType]!=kRefBullet)continue;
        if(const uint8_t* root=RowById(t.bullet,*reinterpret_cast<const int32_t*>(behavior+kBehaviorRefId)))MarkGraph(m,t,root,SourcePassive);
    }
    // Magic bullet refs (with the replaceCategory variants): spells, unless tagged.
    for(int i=0,n=ParamCount(t.magic);i<n;++i){
        const uint8_t* row=ParamRowAt(t.magic,i);
        if(!row)continue;
        const int variants=row[kMagicReplaceCategory]?kMagicReplaceMax:0;
        for(unsigned k=0;k<10;++k){
            const int32_t id=*reinterpret_cast<const int32_t*>(row+kMagicRefId[k]);
            if(row[kMagicRefCategory[k]]!=kRefBullet||id<=0)continue;
            for(int v=0;v<=variants;++v){
                const uint8_t* root=RowById(t.bullet,id+v);
                if(!root)continue;
                const uint8_t tag=RowTag(t,root);
                MarkGraph(m,t,root,tag?tag:SourceSpell);++m.spellRoots;
            }
        }
    }
    IndexThrown(m,t.goods);
}
const uint8_t* ReadGoodsTable(const uint8_t* repo) noexcept {
    if(itemReady<=0)return nullptr;
    __try {
        const auto* t=SlotTable(repo,kSlotGoods);
        return t&&TypeIs(t,"EQUIP_PARAM_GOODS_ST")?t:nullptr;
    } __except(EXCEPTION_EXECUTE_HANDLER){return nullptr;}
}
bool ReadSourceTables(SourceTables& t) noexcept {
    __try {
        const auto* repo=*reinterpret_cast<const uint8_t* const*>(gameBase+kRepoRva);
        if(!repo)return false;
        t={SlotTable(repo,kSlotAtkPc),SlotTable(repo,kSlotBullet),SlotTable(repo,kSlotBehaviorPc),SlotTable(repo,kSlotMagic),SlotTable(repo,kSlotSpEffect),ReadGoodsTable(repo)};
        const uint8_t* atkNpc=SlotTable(repo,kSlotAtkNpc);const uint8_t* behaviorNpc=SlotTable(repo,kSlotBehavior);
        return t.atk&&t.bullet&&t.behavior&&t.magic&&t.spEffect&&atkNpc&&behaviorNpc&&atkNpc!=t.atk&&behaviorNpc!=t.behavior&&
               TypeIs(t.atk,"ATK_PARAM_ST")&&TypeIs(atkNpc,"ATK_PARAM_ST")&&TypeIs(t.bullet,"BULLET_PARAM_ST")&&
               TypeIs(t.behavior,"BEHAVIOR_PARAM_ST")&&TypeIs(behaviorNpc,"BEHAVIOR_PARAM_ST")&&
               TypeIs(t.magic,"MAGIC_PARAM_ST")&&TypeIs(t.spEffect,"SP_EFFECT_PARAM_ST");
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool SourceMasksOn() noexcept {return (sourceMask[ProducerLocal]|sourceMask[ProducerTeammate])!=0;}
bool BulletMasksOn() noexcept {return ((sourceMask[ProducerLocal]|sourceMask[ProducerTeammate])&~kFamilyMask)!=0;}
// Control thread: builds the maps the first time a mask is on, and again when a table moved.
unsigned sourceBuilds=0,sourceFaults=0;bool sourceWaitLogged=false;
void RefreshSources() noexcept {
    if(sourceReady<=0||!BulletMasksOn())return;
    SourceTables t{};
    if(!ReadSourceTables(t)){
        if(!sourceWaitLogged){sourceWaitLogged=true;ModuleLog("SOURCES_WAIT|tables",0);}
        return;
    }
    SourceMaps* live=sourceLive;
    if(live&&memcmp(&live->tables,&t,sizeof(t))==0)return;
    SourceMaps& next=sourceMaps[live==&sourceMaps[0]?1:0];
    const ULONGLONG start=QpcUs();
    bool ok=false;
    __try {BuildSourceMaps(next,t);ok=true;} __except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
    char line[384]{};
    if(!ok){
        sprintf_s(line,"SOURCES_FAULT|n=%u",++sourceFaults);ModuleLog(line,0);
        if(sourceFaults>=3&&InterlockedExchange(&sourceReady,-1)>0)ModuleLog("SOURCES_OFF|faults",0);
        return;
    }
    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&sourceLive),&next);
    int counts[5]{};
    __try {counts[0]=ParamCount(t.bullet);counts[1]=ParamCount(t.atk);counts[2]=ParamCount(t.behavior);counts[3]=ParamCount(t.magic);counts[4]=ParamCount(t.spEffect);}
    __except(EXCEPTION_EXECUTE_HANDLER){}
    sprintf_s(line,"SOURCES_READY|build=%u|ms=%.1f|rows=%u|own=%u|behaviors=%u|passive_behaviors=%u|spell_roots=%u|dropped=%u"
        "|thrown_goods=%u|params=bullet:%d,atk_pc:%d,behavior_pc:%d,magic:%d,speffect:%d",
        ++sourceBuilds,static_cast<double>(QpcUs()-start)/1000.0,next.rowCount,next.own,next.behaviorCount,next.passiveBehaviors,
        next.spellRoots,next.dropped,next.thrownCount,counts[0],counts[1],counts[2],counts[3],counts[4]);
    ModuleLog(line,0);
}
// Control logs the first distinct player shots and family creators. Record both Goods copies to verify splits.
struct SourceSample {uint64_t key;int32_t behavior,magic,bullet,sfx,goods,originGoods;uint8_t producer,source;Path path;};
constexpr unsigned kSampleMax=200;
SourceSample samples[kSampleMax]{};
volatile LONG sampleCount=0;LONG samplesLogged=0;
SRWLOCK sampleLock=SRWLOCK_INIT;
void Sample(Producer producer,const uint8_t* b,int sfx,uint8_t source,Path path=PathBullet) noexcept {
    if(sampleCount>=static_cast<LONG>(kSampleMax))return;
    SourceSample s{0,-1,-1,-1,sfx,-1,-1,static_cast<uint8_t>(producer),source,path};
    __try {
        if(b){
            s.behavior=*reinterpret_cast<const int32_t*>(b+kBulletBehavior);
            s.magic=*reinterpret_cast<const int32_t*>(b+kBulletMagic);
            s.bullet=*reinterpret_cast<const int32_t*>(b+kBulletBehavior+4);
            if(itemReady>0){
                s.goods=*reinterpret_cast<const int32_t*>(b+kBulletGoods);
                s.originGoods=*reinterpret_cast<const int32_t*>(b+kBulletOriginGoods);
            }
        }
    } __except(EXCEPTION_EXECUTE_HANDLER){return;}
    s.key=(static_cast<uint64_t>(static_cast<uint32_t>(s.behavior))*0x9E3779B97F4A7C15ull)^
          (static_cast<uint64_t>(static_cast<uint32_t>(s.magic))<<20)^(static_cast<uint64_t>(static_cast<uint32_t>(s.bullet))<<5)^
          (static_cast<uint64_t>(producer)<<60)^(static_cast<uint64_t>(source)<<56)^(static_cast<uint64_t>(path)<<52)^
          (static_cast<uint32_t>(s.goods)*0xd6e8feb86659fd93ull)^(static_cast<uint32_t>(s.originGoods)*0x94d049bb133111ebull);
    AcquireSRWLockExclusive(&sampleLock);
    const LONG n=sampleCount;
    bool seen=false;for(LONG i=0;i<n;++i)if(samples[i].key==s.key){seen=true;break;}
    if(!seen&&n<static_cast<LONG>(kSampleMax)){samples[n]=s;InterlockedExchange(&sampleCount,n+1);}
    ReleaseSRWLockExclusive(&sampleLock);
}
void LogSamples() noexcept {
    AcquireSRWLockShared(&sampleLock);
    const LONG n=sampleCount;
    for(;samplesLogged<n;++samplesLogged){
        const SourceSample& s=samples[samplesLogged];
        char line[256]{};
        constexpr const char* paths[PathCount]={"bullet","chr","hit","multi","trace"};
        sprintf_s(line,"SOURCE_SAMPLE|n=%ld|who=%s|behavior=%d|magic=%d|bullet=%d|sfx=%d|source=%s|goods=%d|origin_goods=%d|family=%d|path=%s",
            static_cast<long>(samplesLogged+1),s.producer==ProducerLocal?"self":"team",s.behavior,s.magic,s.bullet,s.sfx,
            kSourceName[s.source<SourceCount?s.source:0],s.goods,s.originGoods,s.source==SourceFamily?1:0,paths[s.path]);
        ModuleLog(line,0);
    }
    ReleaseSRWLockShared(&sampleLock);
}
uint8_t SourceOf(const SourceMaps& m,const uint8_t* b,Producer producer,bool checkItems=true) noexcept {
    __try {
        const uint8_t* row=StateRow(b);
        const RowSource* e=row?FindRow(m,row):nullptr;
        if(e&&e->own)return e->own;
        const int32_t behavior=*reinterpret_cast<const int32_t*>(b+kBulletBehavior);
        if(behavior>=0)return FindBehavior(m,behavior);
        if(*reinterpret_cast<const int32_t*>(b+kBulletMagic)>=0)return SourceSpell;
        if(checkItems&&m.thrownCount){
            int32_t goods=*reinterpret_cast<const int32_t*>(b+kBulletGoods);
            if(goods<0)goods=*reinterpret_cast<const int32_t*>(b+kBulletOriginGoods);
            if(goods>=0&&IsThrown(m,goods))return SourceItem;
        }
        if(e&&e->graph)return e->graph;
        return producer==ProducerLocal&&row?SourcePassive:SourceNone;
    } __except(EXCEPTION_EXECUTE_HANDLER){return SourceNone;}
}
// A player's bullet effect (sfx >= 0) or the hit spark of a player's bullet (sfx < 0): true = not created.
bool HiddenBySource(Producer producer,void* bullet,int sfx) noexcept {
    if(producer==ProducerOther||!bullet||sourceReady<=0)return false;
    const LONG mask=sourceMask[producer];
    const SourceMaps* m=sourceLive;
    if(!m)return false;
    const bool items=((mask|sourceMask[producer==ProducerLocal?ProducerTeammate:ProducerLocal])&kItemMask)!=0;
    if(!(mask&~kFamilyMask)&&!items)return false;
    const auto* b=static_cast<const uint8_t*>(bullet);
    // The only old mask needing Goods is self/other: a real throw must escape its catch-all.
    const uint8_t source=SourceOf(*m,b,producer,items||(producer==ProducerLocal&&(mask&1)));
    if(!(mask&~kFamilyMask)&&source!=SourceItem)return false;
    if(sfx>=0)Sample(producer,b,sfx,source);
    const bool hide=source!=SourceNone&&((mask>>(source-1))&1)!=0;
    InterlockedIncrement(hide?&sourceHidden[source]:&sourceKept[source]);
    return hide;
}

bool HiddenFamily(Producer family,Path path,int sfx,void* bullet=nullptr) noexcept {
    if(family==ProducerOther)return false;
    Sample(family,static_cast<const uint8_t*>(bullet),sfx,SourceFamily,path);
    const bool hide=(sourceMask[family]&kFamilyMask)!=0;
    InterlockedIncrement(hide?&sourceHidden[SourceFamily]:&sourceKept[SourceFamily]);
    return hide;
}

// Producers are only resolved while some option is on.
bool Active() noexcept {
    return (hideLevel[ProducerLocal]|hideLevel[ProducerTeammate])!=0||
           (fadeReady&&(fadePct[ProducerLocal]|fadePct[ProducerTeammate])!=0)||
           familyEnabled||(sourceReady>0&&sourceLive&&BulletMasksOn());
}
// Family needs no PARAM tables and is independent of the bullet source guards.
bool ModelActive() noexcept {
    return familyEnabled||hideLevel[ProducerTeammate]==kMateHideAll||(fadeReady&&(fadePct[ProducerLocal]|fadePct[ProducerTeammate])!=0);
}

// ---------------------------------------------------------------- 艾德雷 (c7510) strike frame watch
// In co-op the game stutters for a few seconds when the 45-bolt strike lands (bullet 195: warning
// 675156, then the bolts; transition 2003038 at 3.1 s and 5.2 s, ults 3010/3033/3036); single player at full
// resolution does not. Measurement only. An enemy's 675156 opens a kStormUs window when none is open; the per-frame
// pause decision times the frames and the creator hook counts the enemy c7510 effects (675100-675199) created
// meanwhile. One ADEL_STORM line per window, at most kStormLines per process.
constexpr int kAdelFirst=675100,kAdelLast=675199,kAdelStrike=675156;
constexpr ULONGLONG kStormUs=10000000;
constexpr unsigned kStormSeconds=10,kStormLines=40;
volatile LONG adelReady=0;              // the pause hook is in place
volatile LONG stormRequest=0,stormOpen=0;
volatile LONG stormCounts[kAdelLast-kAdelFirst+1]{};
volatile LONG stormInBullet=0;          // of the counted, created inside BulletSfx
struct StormWatch {ULONGLONG start;unsigned frames,over33,over50;double maxMs,stallMs,beforeMs,secMax[kStormSeconds];};
StormWatch storm{};unsigned stormLines=0;   // game thread only
ULONGLONG lastFrameUs=0,secondIndex=0;double secondMax[4]{};
ULONGLONG (*watchClockUs)()=QpcUs;
void ModuleLog(const char* event,unsigned long code) noexcept;

// Every ChrSfx call (also inside BulletSfx). One compare unless the id is in the c7510 band.
void AdelNote(void* chr,int id) noexcept {
    if(id<kAdelFirst||id>kAdelLast||!chr)return;
    uint64_t owner=0;
    if(ClassifyChr(chr,owner)!=ProducerOther)return;   // a player's ported c7510 move never counts
    if(id==kAdelStrike&&!stormOpen)InterlockedExchange(&stormRequest,1);
    if(!stormOpen&&!stormRequest)return;
    InterlockedIncrement(&stormCounts[id-kAdelFirst]);
    if(bulletDepth)InterlockedIncrement(&stormInBullet);
}
void StormReport(ULONGLONG us) noexcept {
    char line[1024]{};
    const double seconds=static_cast<double>(us-storm.start)/1000000.0;
    int n=sprintf_s(line,"ADEL_STORM|n=%u|frames=%u|fps=%.1f|max_ms=%.1f|over33=%u|over50=%u|stall_ms=%.0f|before_max_ms=%.1f|sec_max=",
        stormLines+1,storm.frames,seconds>0?storm.frames/seconds:0.,storm.maxMs,storm.over33,storm.over50,storm.stallMs,storm.beforeMs);
    for(unsigned s=0;s<kStormSeconds&&n>0;++s){
        const int k=sprintf_s(line+n,sizeof(line)-n,s?",%.0f":"%.0f",storm.secMax[s]);
        n=k>0?n+k:-1;
    }
    if(n>0){const int k=sprintf_s(line+n,sizeof(line)-n,"|in_bullet=%ld|fx=",static_cast<long>(InterlockedExchange(&stormInBullet,0)));n=k>0?n+k:-1;}
    bool first=true;
    for(int i=0;i<=kAdelLast-kAdelFirst;++i){
        const LONG c=InterlockedExchange(&stormCounts[i],0);
        if(!c||n<=0||n>static_cast<int>(sizeof(line))-24)continue;
        const int k=sprintf_s(line+n,sizeof(line)-n,first?"%d:%ld":",%d:%ld",kAdelFirst+i,static_cast<long>(c));
        n=k>0?n+k:-1;first=false;
    }
    ModuleLog(line,0);
}
// Once a frame from the pause decision (game thread).
void AdelFrame() noexcept {
    const ULONGLONG us=watchClockUs();
    const ULONGLONG last=lastFrameUs;lastFrameUs=us;
    if(!last||us<=last)return;
    const double ms=static_cast<double>(us-last)/1000.0;
    const ULONGLONG second=us/1000000;
    if(second!=secondIndex){
        if(second-secondIndex>=4)for(auto& m:secondMax)m=0;
        else for(ULONGLONG s=secondIndex+1;s<=second;++s)secondMax[s%4]=0;
        secondIndex=second;
    }
    if(!stormOpen&&InterlockedExchange(&stormRequest,0)){
        if(stormLines<kStormLines){
            double before=0;for(const double m:secondMax)if(m>before)before=m;
            storm={};storm.start=last;storm.beforeMs=before;
            InterlockedExchange(&stormOpen,1);
        } else {
            for(auto& c:stormCounts)InterlockedExchange(&c,0);
            InterlockedExchange(&stormInBullet,0);
        }
    }
    if(stormOpen){
        ++storm.frames;if(ms>storm.maxMs)storm.maxMs=ms;
        if(ms>33.4)++storm.over33;
        if(ms>50.){++storm.over50;storm.stallMs+=ms;}
        const ULONGLONG s=(us-storm.start-1)/1000000;
        if(s<kStormSeconds&&ms>storm.secMax[s])storm.secMax[s]=ms;
        if(us-storm.start>=kStormUs){
            StormReport(us);++stormLines;
            InterlockedExchange(&stormOpen,0);
        }
    }
    if(ms>secondMax[second%4])secondMax[second%4]=ms;
}

// ---------------------------------------------------------------- creator hooks
void** __fastcall HookBullet(void* bullet,void** out,int* id,void* position,float* rotation) {
    Producer producer=ProducerOther;
    if(out&&Active()){
        const int sfx=ReadId(id);
        uint64_t owner=0;
        if(sfx!=-1){
            Producer family=ProducerOther;
            producer=ClassifyBullet(bullet,owner,&family);
            if(HiddenFamily(family,PathBullet,sfx,bullet)){*out=nullptr;return out;}
            if(producer!=ProducerOther&&Thunder(owner,sfx))producer=ProducerOther;
            if(HiddenBySource(producer,bullet,sfx)){*out=nullptr;return out;}
            const uint8_t* row=producer!=ProducerOther&&hideLevel[producer]>0?BulletRow(bullet,sfx):nullptr;
            if(!Allow(producer,owner,PathBullet,sfx,row)){*out=nullptr;return out;}
        }
    }
    // BulletSfx creates a character shooter's effect through ChrSfx; the decisions are made here.
    ++bulletDepth;
    void** result=originalBullet(bullet,out,id,position,rotation);
    --bulletDepth;
    Note(result,producer);
    return result;
}
void** __fastcall HookChr(void* sfx,void** out,void* chr,int* id,void* group) {
    if(adelReady)AdelNote(chr,ReadId(id));
    if(bulletDepth!=0)return originalChr(sfx,out,chr,id,group);
    Producer producer=ProducerOther;
    if(out&&Active()){
        const int effect=ReadId(id);
        uint64_t owner=0;
        if(effect!=-1){
            Producer family=ProducerOther;
            producer=ClassifyActor(chr,owner,&family);
            if(HiddenFamily(family,PathChr,effect)||!Allow(producer,owner,PathChr,effect)){*out=nullptr;return out;}
        }
    }
    void** result=originalChr(sfx,out,chr,id,group);
    Note(result,producer);
    return result;
}
bool SkipHit(void* hit,int id,Producer& producer) noexcept {
    uint64_t owner=0;void* from=nullptr;Producer family=ProducerOther;
    producer=ClassifyHit(hit,owner,&from,&family);
    return HiddenFamily(family,PathHit,id,from)||HiddenBySource(producer,from,-1)||!Allow(producer,owner,PathHit,id);
}
void __fastcall HookHit(void* sfx,void** out,void* control,int id,void* transform,void* hit) {
    Producer producer=ProducerOther;
    if(out&&id>=0&&Active()&&SkipHit(hit,id,producer)){*out=nullptr;return;}
    originalHit(sfx,out,control,id,transform,hit);
    Note(out,producer);
}
// Optional creators (installed only when their guards match). Skipping writes their native failure result.
void** __fastcall HookMulti(void* sfx,void** out,void* model,void* ids,unsigned count,void* group,uint8_t isLocal) {
    Producer producer=ProducerOther;
    if(out&&ModelActive()){
        Producer family=ProducerOther;
        producer=ClassifyModel(model,familyEnabled?&family:nullptr);
        if(HiddenFamily(family,PathMulti,-1)||!Allow(producer,0,PathMulti,0)){*out=nullptr;return out;}
    }
    void** result=originalMulti(sfx,out,model,ids,count,group,isLocal);
    Note(result,producer);
    return result;
}
void** __fastcall HookTrace(void* sfx,void** out,void* model,void* ids,unsigned count,void* group) {
    Producer producer=ProducerOther;
    if(out&&ModelActive()){
        Producer family=ProducerOther;
        producer=ClassifyModel(model,familyEnabled?&family:nullptr);
        if(HiddenFamily(family,PathTrace,-1)||!Allow(producer,0,PathTrace,0)){*out=nullptr;return out;}
    }
    void** result=originalTrace(sfx,out,model,ids,count,group);
    Note(result,producer);
    return result;
}
void __fastcall HookHit2(void* sfx,void** out,void* control,int id,void* transform,void* hit) {
    Producer producer=ProducerOther;
    if(out&&id>=0&&Active()&&SkipHit(hit,id,producer)){*out=nullptr;return;}
    originalHit2(sfx,out,control,id,transform,hit);
    Note(out,producer);
}

#ifndef EFFECTS_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}
#else
void ModuleLog(const char*,unsigned long=0) noexcept {}
#endif

// ---------------------------------------------------------------- world pause
// The settings page holds a pause lease (SetWorldPause(1) at least every kPauseLeaseMs = 3 s). While it holds, the
// native per-frame pause decision is followed by a replay of the request it writes when a pausing menu is
// open; only its "online session" and "menu open" refusals are bypassed. Nothing is replayed while the native
// +9 block is set or no local player exists (loading, title). When the lease ends the next frame runs: the
// native consumer clears its one-frame request itself and Decide clears +8. Same task thread as the native.
using DecideFn=void(__fastcall*)(void*);
DecideFn originalDecide=nullptr;
DecideFn rendPause=nullptr;
constexpr ULONGLONG kPauseLeaseMs=3000;   // the settings page renews it every 20 ms; its worker can stall ~1 s
enum PauseState : LONG {PauseIdle=0,PauseFrozen=1,PauseNative=2,PauseBlocked=3,PauseNoPlayer=4};
constexpr const char* kPauseStateName[]={"running","frozen","native","blocked","no_player"};
volatile LONG pauseReady=0;             // call site patched
volatile LONG pauseWanted=0;
volatile LONGLONG pauseLeaseUntil=0;
volatile LONG pauseState=PauseIdle;     // last frame's outcome (GetWorldPause)
ULONGLONG pauseSince=0;unsigned long pauseFrames=0;   // game thread only

bool LocalPlayerPresent() noexcept {
    __try {
        const auto* world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobalRva);
        return world&&*reinterpret_cast<void* const*>(world+kWorldLocalPlayer);
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool ReplayPause(uint8_t* man) noexcept {
    __try {
        void* rend=*reinterpret_cast<void**>(gameBase+kRendManRva);
        *reinterpret_cast<volatile uint8_t*>(gameBase+kPauseRequestRva)=1;
        if(rend)rendPause(rend);
        if(auto* sfx=*reinterpret_cast<uint8_t**>(gameBase+kSfxManRva))sfx[kSfxPause]=1;
        if(auto* sound=*reinterpret_cast<uint8_t**>(gameBase+kSoundManRva))sound[kSoundPause]=1;
        man[kPauseActive]=1;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void __fastcall HookPauseDecide(void* man) {
    originalDecide(man);
    const ULONGLONG now=nowMs();
    const bool lease=pauseWanted&&now<static_cast<ULONGLONG>(pauseLeaseUntil);
    LONG state=PauseIdle;
    if(lease&&man){
        auto* p=static_cast<uint8_t*>(man);
        if(p[kPauseActive])state=PauseNative;
        else if(p[kPauseBlocked])state=PauseBlocked;
        else if(!LocalPlayerPresent())state=PauseNoPlayer;
        else state=ReplayPause(p)?PauseFrozen:PauseBlocked;
    }
    const LONG before=pauseState;
    if(state!=before){
        char line[192]{};
        sprintf_s(line,"WORLD_PAUSE|state=%s|was=%s|frames=%lu|ms=%llu|wanted=%ld|lease=%d",kPauseStateName[state],kPauseStateName[before],
            pauseFrames,pauseSince?now-pauseSince:0ull,static_cast<long>(pauseWanted),lease?1:0);
        pauseSince=now;pauseFrames=0;
        InterlockedExchange(&pauseState,state);
        ModuleLog(line);
    }
    ++pauseFrames;
    if(adelReady)AdelFrame();
}

unsigned long PackOptions() noexcept {
    return static_cast<unsigned long>(hideLevel[ProducerTeammate]|hideLevel[ProducerLocal]<<4|fadePct[ProducerTeammate]<<8|fadePct[ProducerLocal]<<16);
}
bool StoreOptions(int mateHide,int selfHide,int mateFade,int selfFade) noexcept {
    if(mateHide<0||mateHide>kMaxMateHide||selfHide<0||selfHide>kMaxSelfHide||mateFade<0||mateFade>kMaxFadePct||selfFade<0||selfFade>kMaxFadePct)return false;
    const unsigned long before=PackOptions();
    InterlockedExchange(&hideLevel[ProducerTeammate],mateHide);InterlockedExchange(&hideLevel[ProducerLocal],selfHide);
    InterlockedExchange(&fadePct[ProducerTeammate],mateFade);InterlockedExchange(&fadePct[ProducerLocal],selfFade);
    return PackOptions()!=before;
}

DWORD Clamp(UINT value,DWORD low,DWORD high) noexcept {return value<low?low:(value>high?high:value);}
void ReadSettings() noexcept {
    HMODULE self=nullptr;wchar_t ini[MAX_PATH]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ReadSettings),&self))return;
    const DWORD n=GetModuleFileNameW(self,ini,MAX_PATH);
    wchar_t* slash=n&&n<MAX_PATH?wcsrchr(ini,L'\\'):nullptr;
    if(!slash||wcscpy_s(slash+1,MAX_PATH-static_cast<size_t>(slash+1-ini),L"NightreignGameplayFixes.ini"))return;
    const auto get=[&](const wchar_t* key,UINT fallback){return GetPrivateProfileIntW(L"effects",key,fallback,ini);};
    // Thin-level tuning (the heavy level keeps its built-in values).
    const DWORD mateWindow=Clamp(get(L"mate_window_ms",400),50,5000),matePer=Clamp(get(L"mate_per_id",1),1,kTimes);
    settings.mate[1][PathBullet]={mateWindow,matePer};settings.mate[1][PathChr]={mateWindow,matePer};
    settings.mate[1][PathHit]={Clamp(get(L"mate_hit_window_ms",300),50,5000),matePer};
    settings.mateBudget[1]=Clamp(get(L"mate_budget",10),1,200);
    const DWORD selfPer=Clamp(get(L"self_per_id",2),1,kTimes);
    settings.self[1][PathBullet]={Clamp(get(L"self_window_ms",500),50,5000),selfPer};
    settings.self[1][PathHit]={Clamp(get(L"self_hit_window_ms",300),50,5000),selfPer};
    if(!externalSources){
        InterlockedExchange(&sourceMask[ProducerTeammate],static_cast<LONG>(Clamp(get(L"hide_sources_team",0),0,static_cast<DWORD>(kSourceAll))));
        InterlockedExchange(&sourceMask[ProducerLocal],static_cast<LONG>(Clamp(get(L"hide_sources_self",0),0,static_cast<DWORD>(kSourceAll))));
    }
    if(externalSet)return;
    // Older ini: level=0 off, 1 teammates, 2 teammates + own bullets/hit sparks (both thin).
    const DWORD legacy=Clamp(get(L"level",0),0,2);
    const int mateHide=static_cast<int>(Clamp(get(L"hide_team",legacy>=1?1:0),0,kMaxMateHide));
    const int selfHide=static_cast<int>(Clamp(get(L"hide_self",legacy>=2?1:0),0,kMaxSelfHide));
    StoreOptions(mateHide,selfHide,static_cast<int>(Clamp(get(L"fade_team",0),0,static_cast<DWORD>(kMaxFadePct))),static_cast<int>(Clamp(get(L"fade_self",0),0,static_cast<DWORD>(kMaxFadePct))));
}

#ifndef EFFECTS_SELF_TEST
void LogStats() noexcept {
    LONG s[ProducerCount][PathCount][2];
    for(unsigned p=0;p<ProducerCount;++p)for(unsigned q=0;q<PathCount;++q)for(unsigned k=0;k<2;++k)s[p][q][k]=stats[p][q][k];
    LONG other=0;for(unsigned q=0;q<PathCount;++q)other+=s[ProducerOther][q][0];
    char line[1024]{};
    sprintf_s(line,"STATS|hide=team:%ld,self:%ld|fade=team:%ld,self:%ld|mate_allow_skip=bullet:%ld/%ld,chr:%ld/%ld,hit:%ld/%ld,multi:%ld/%ld,trace:%ld/%ld"
        "|self=bullet:%ld/%ld,chr:%ld/%ld,hit:%ld/%ld,multi:%ld,trace:%ld|other_allowed=%ld|thunder_kept=%ld"
        "|volley_kept=%ld|credit_kept=%ld|burst=%ld/%ld|chain=%ld/%ld,casts:%ld,slot:%ld,ready:%ld|fade_ready=%ld|tags=%ld|tagged=%ld|refused=%ld|painted=%ld|mismatch=%ld|finished=%ld|destroyed=%ld",
        static_cast<long>(hideLevel[ProducerTeammate]),static_cast<long>(hideLevel[ProducerLocal]),
        static_cast<long>(fadePct[ProducerTeammate]),static_cast<long>(fadePct[ProducerLocal]),
        s[ProducerTeammate][PathBullet][0],s[ProducerTeammate][PathBullet][1],s[ProducerTeammate][PathChr][0],s[ProducerTeammate][PathChr][1],
        s[ProducerTeammate][PathHit][0],s[ProducerTeammate][PathHit][1],s[ProducerTeammate][PathMulti][0],s[ProducerTeammate][PathMulti][1],
        s[ProducerTeammate][PathTrace][0],s[ProducerTeammate][PathTrace][1],
        s[ProducerLocal][PathBullet][0],s[ProducerLocal][PathBullet][1],s[ProducerLocal][PathChr][0],s[ProducerLocal][PathChr][1],
        s[ProducerLocal][PathHit][0],s[ProducerLocal][PathHit][1],s[ProducerLocal][PathMulti][0],s[ProducerLocal][PathTrace][0],
        other,static_cast<long>(thunderKept),
        static_cast<long>(volleyKept),static_cast<long>(creditKept),static_cast<long>(burstFollowed[0]),static_cast<long>(burstFollowed[1]),
        static_cast<long>(chainFollowed[0]),static_cast<long>(chainFollowed[1]),static_cast<long>(chainNoted),
        static_cast<long>(bulletSlot),static_cast<long>(chainReady),
        static_cast<long>(fadeReady),static_cast<long>(tagCount),static_cast<long>(fadeStats[Tagged]),static_cast<long>(fadeStats[Refused]),
        static_cast<long>(fadeStats[Painted]),static_cast<long>(fadeStats[Mismatch]),static_cast<long>(fadeStats[Finished]),static_cast<long>(fadeStats[Destroyed]));
    ModuleLog(line);
    if(!SourceMasksOn()&&!sourceBuilds)return;
    LONG h[SourceCount],k[SourceCount];
    for(unsigned i=0;i<SourceCount;++i){h[i]=sourceHidden[i];k[i]=sourceKept[i];}
    sprintf_s(line,"SOURCES|mask=team:%ld,self:%ld|ready=%ld|maps=%d|hidden=passive:%ld,spell:%ld,art:%ld,skill:%ld,ult:%ld,item:%ld,family:%ld"
        "|kept=none:%ld,passive:%ld,spell:%ld,art:%ld,skill:%ld,ult:%ld,item:%ld,family:%ld",
        static_cast<long>(sourceMask[ProducerTeammate]),static_cast<long>(sourceMask[ProducerLocal]),static_cast<long>(sourceReady),sourceLive?1:0,
        h[SourcePassive],h[SourceSpell],h[SourceArt],h[SourceSkill],h[SourceUlt],h[SourceItem],h[SourceFamily],
        k[SourceNone],k[SourcePassive],k[SourceSpell],k[SourceArt],k[SourceSkill],k[SourceUlt],k[SourceItem],k[SourceFamily]);
    ModuleLog(line);
}
DWORD WINAPI Control(void*) {
    ULONGLONG lastStats=nowMs();LONG lastTotal=0;
    for(;;){
        // Woken early when the settings page changes the source masks.
        if(sourceWake)WaitForSingleObject(sourceWake,1000);else Sleep(1000);
        RefreshSources();
        LogSamples();
        const ULONGLONG now=nowMs();
        if(now-lastStats>=10000){
            lastStats=now;LONG total=0;
            for(unsigned p=0;p<ProducerCount;++p)for(unsigned q=0;q<PathCount;++q)total+=stats[p][q][0]+stats[p][q][1];
            total+=fadeStats[Tagged]+fadeStats[Refused];
            for(unsigned i=0;i<SourceCount;++i)total+=sourceHidden[i]+sourceKept[i];
            if(total!=lastTotal||SourceMasksOn()){lastTotal=total;LogStats();}
        }
    }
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
template<size_t N> bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<void*>(gameBase+rva),bytes,N)==0;
}
// Every other thread of the process stays suspended while the call displacement is rewritten (its four
// bytes straddle a 16-byte boundary, so no single store can replace them).
struct ThreadFreeze {
    static constexpr unsigned kMax=1024;
    HANDLE threads[kMax]{};unsigned count=0;
    ThreadFreeze() noexcept {
        const DWORD pid=GetCurrentProcessId(),self=GetCurrentThreadId();
        HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
        if(snapshot==INVALID_HANDLE_VALUE)return;
        THREADENTRY32 entry{};entry.dwSize=sizeof(entry);
        for(BOOL more=Thread32First(snapshot,&entry);more&&count<kMax;more=Thread32Next(snapshot,&entry)){
            if(entry.th32OwnerProcessID!=pid||entry.th32ThreadID==self)continue;
            HANDLE thread=OpenThread(THREAD_SUSPEND_RESUME,FALSE,entry.th32ThreadID);
            if(!thread)continue;
            if(SuspendThread(thread)==static_cast<DWORD>(-1)){CloseHandle(thread);continue;}
            threads[count++]=thread;
        }
        CloseHandle(snapshot);
    }
    ~ThreadFreeze(){for(unsigned i=0;i<count;++i){ResumeThread(threads[i]);CloseHandle(threads[i]);}}
    ThreadFreeze(const ThreadFreeze&)=delete;ThreadFreeze& operator=(const ThreadFreeze&)=delete;
};
// A 14-byte JMP [RIP] stub within rel32 reach of the patched call.
void* NearStub(uintptr_t origin,void* target) noexcept {
    SYSTEM_INFO info{};GetSystemInfo(&info);
    const uintptr_t grain=info.dwAllocationGranularity?info.dwAllocationGranularity:0x10000;
    const uintptr_t reach=0x7ff00000ull,low=origin>reach?origin-reach:grain,high=origin+reach;
    void* stub=nullptr;
    for(uintptr_t at=(origin&~(grain-1))-grain;!stub&&at>low;){
        MEMORY_BASIC_INFORMATION mbi{};
        if(!VirtualQuery(reinterpret_cast<void*>(at),&mbi,sizeof(mbi)))break;
        if(mbi.State==MEM_FREE)stub=VirtualAlloc(reinterpret_cast<void*>(at),0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if(stub)break;
        const uintptr_t base=reinterpret_cast<uintptr_t>(mbi.AllocationBase?mbi.AllocationBase:mbi.BaseAddress);
        const uintptr_t next=(base&~(grain-1))-grain;
        if(next>=at)break;
        at=next;
    }
    for(uintptr_t at=(origin&~(grain-1))+grain;!stub&&at<high;){
        MEMORY_BASIC_INFORMATION mbi{};
        if(!VirtualQuery(reinterpret_cast<void*>(at),&mbi,sizeof(mbi)))break;
        if(mbi.State==MEM_FREE)stub=VirtualAlloc(reinterpret_cast<void*>(at),0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
        if(stub)break;
        const uintptr_t next=(reinterpret_cast<uintptr_t>(mbi.BaseAddress)+mbi.RegionSize+grain-1)&~(grain-1);
        if(next<=at)break;
        at=next;
    }
    if(!stub)return nullptr;
    auto* code=static_cast<uint8_t*>(stub);
    const uint8_t jump[6]={0xff,0x25,0x00,0x00,0x00,0x00};
    memcpy(code,jump,sizeof(jump));memcpy(code+6,&target,sizeof(target));
    DWORD old=0;
    if(!VirtualProtect(stub,0x1000,PAGE_EXECUTE_READ,&old)){VirtualFree(stub,0,MEM_RELEASE);return nullptr;}
    FlushInstructionCache(GetCurrentProcess(),stub,16);
    return stub;
}
bool SwapPointer(uintptr_t slot,void* value,void** previous) noexcept {
    DWORD old=0;
    if(!VirtualProtect(reinterpret_cast<void*>(slot),sizeof(void*),PAGE_READWRITE,&old))return false;
    void* before=InterlockedExchangePointer(reinterpret_cast<void**>(slot),value);
    if(previous)*previous=before;
    DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(slot),sizeof(void*),old,&ignored);
    return true;
}
// Points a 5-byte CALL rel32 at a near stub; every other thread stays suspended while it is rewritten.
bool PatchCall(uintptr_t call,void* stub) noexcept {
    const intptr_t rel=reinterpret_cast<intptr_t>(stub)-static_cast<intptr_t>(call+5);
    if(rel<INT32_MIN||rel>INT32_MAX)return false;
    const int32_t displacement=static_cast<int32_t>(rel);
    ThreadFreeze freeze;
    DWORD old=0;
    if(!VirtualProtect(reinterpret_cast<void*>(call),5,PAGE_EXECUTE_READWRITE,&old))return false;
    memcpy(reinterpret_cast<void*>(call+1),&displacement,sizeof(displacement));
    DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(call),5,old,&ignored);
    FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(call),5);
    return true;
}
// World pause needs the decision call site, the decision entry, its side-effect block and the consumer as
// analysed. Any mismatch leaves it off and logs why (SetWorldPause then returns 0).
const char* InstallPause() noexcept {
    if(!Match(kPauseContextRva,kPauseContextBytes))return "call_bytes";
    if(!Match(kPauseDecideRva,kPauseDecideBytes))return "decide_bytes";
    if(!Match(kPauseEffectsRva,kPauseEffectsBytes))return "effects_bytes";
    if(!Match(kPauseConsumeRva,kPauseConsumeBytes))return "consume_bytes";
    const uintptr_t call=gameBase+kPauseCallRva;
    void* stub=NearStub(call+5,reinterpret_cast<void*>(&HookPauseDecide));
    if(!stub)return "near_stub";
    originalDecide=reinterpret_cast<DecideFn>(gameBase+kPauseDecideRva);
    rendPause=reinterpret_cast<DecideFn>(gameBase+kRendPauseRva);
    if(!PatchCall(call,stub))return "call_patch";
    InterlockedExchange(&pauseReady,1);
    return nullptr;
}
// Transparency needs the update call site, SetRGBA and the three wrapper vtables exactly as analysed.
// Any mismatch leaves it off (hiding still works) and logs why.
const char* InstallFade() noexcept {
    if(!Match(kSetRgbaRva,kSetRgbaBytes))return "set_rgba_bytes";
    if(!Match(kUpdateGuardRva,kUpdateGuardBytes))return "update_call_bytes";
    const uintptr_t vt[3]={kSingleVtableRva,kMultiVtableRva,kTraceVtableRva},dtor[3]={kSingleDtorRva,kMultiDtorRva,kTraceDtorRva};
    for(int i=0;i<3;++i){
        const auto* entries=reinterpret_cast<const uintptr_t*>(gameBase+vt[i]);
        if(entries[0]!=gameBase+kWrapperDeleteRva||entries[1]!=gameBase+dtor[i])return "wrapper_vtables";
    }
    const uintptr_t call=gameBase+kUpdateCallRva;
    void* stub=NearStub(call+5,reinterpret_cast<void*>(&HookUpdate));
    if(!stub)return "near_stub";
    const intptr_t rel=reinterpret_cast<intptr_t>(stub)-static_cast<intptr_t>(call+5);
    if(rel<INT32_MIN||rel>INT32_MAX)return "stub_reach";
    setRgba=reinterpret_cast<SetRgbaFn>(gameBase+kSetRgbaRva);
    originalUpdate=reinterpret_cast<UpdateFn>(gameBase+kUpdateTargetRva);
    for(int i=0;i<3;++i)wrapperVtable[i]=gameBase+vt[i];
    void* hooks[3]={reinterpret_cast<void*>(&HookDtor<0>),reinterpret_cast<void*>(&HookDtor<1>),reinterpret_cast<void*>(&HookDtor<2>)};
    for(int i=0;i<3;++i){
        void* previous=nullptr;
        if(!SwapPointer(wrapperVtable[i]+sizeof(void*),hooks[i],&previous)){
            for(int j=0;j<i;++j)SwapPointer(wrapperVtable[j]+sizeof(void*),reinterpret_cast<void*>(originalDtor[j]),nullptr);
            return "vtable_protect";
        }
        originalDtor[i]=reinterpret_cast<DtorFn>(previous);
    }
    if(!PatchCall(call,stub)){
        for(int i=0;i<3;++i)SwapPointer(wrapperVtable[i]+sizeof(void*),reinterpret_cast<void*>(originalDtor[i]),nullptr);
        return "call_protect";
    }
    InterlockedExchange(&fadeReady,1);
    return nullptr;
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kBulletSfxRva,kBulletSfxBytes)||!Match(kChrSfxRva,kChrSfxBytes)||!Match(kHitSfxRva,kHitSfxBytes)||
       !Match(kResolveRva,kResolveBytes)||!Match(kLocalOwnerRva,kLocalOwnerBytes)||!Match(kPartyListRva,kPartyListBytes)){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    ReadSettings();
    resolveEntity=reinterpret_cast<ResolveFn>(gameBase+kResolveRva);
    void* bullet=reinterpret_cast<void*>(gameBase+kBulletSfxRva);
    void* chr=reinterpret_cast<void*>(gameBase+kChrSfxRva);
    void* hit=reinterpret_cast<void*>(gameBase+kHitSfxRva);
    const char* fadeProblem=nullptr;
    const char* pauseProblem=nullptr;
    char extra[64]{};   // optional creators for teammate level 3: "multi,trace,hit2" or what was left out
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(MH_CreateHook(bullet,reinterpret_cast<void*>(HookBullet),reinterpret_cast<void**>(&originalBullet))!=MH_OK||
           MH_CreateHook(chr,reinterpret_cast<void*>(HookChr),reinterpret_cast<void**>(&originalChr))!=MH_OK||
           MH_CreateHook(hit,reinterpret_cast<void*>(HookHit),reinterpret_cast<void**>(&originalHit))!=MH_OK){
            MH_RemoveHook(MH_ALL_HOOKS);ModuleLog("HOOK_CREATE_FAILED");return 3;
        }
        struct Optional {const char* name;bool guard;void* target;void* detour;void** original;};
        const Optional optional[3]={
            {"multi",Match(kMultiSfxRva,kMultiSfxBytes)&&Match(kMultiSfxBodyRva,kMultiSfxBodyBytes)&&Match(kTraceCallerRva,kTraceCallerBytes),
             reinterpret_cast<void*>(gameBase+kMultiSfxRva),reinterpret_cast<void*>(HookMulti),reinterpret_cast<void**>(&originalMulti)},
            {"trace",Match(kTraceSfxRva,kTraceSfxBytes)&&Match(kTraceCallerRva,kTraceCallerBytes),
             reinterpret_cast<void*>(gameBase+kTraceSfxRva),reinterpret_cast<void*>(HookTrace),reinterpret_cast<void**>(&originalTrace)},
            {"hit2",Match(kHitSfx2Rva,kHitSfx2Bytes),
             reinterpret_cast<void*>(gameBase+kHitSfx2Rva),reinterpret_cast<void*>(HookHit2),reinterpret_cast<void**>(&originalHit2)}};
        for(const auto& o:optional){
            const bool ok=o.guard&&MH_CreateHook(o.target,o.detour,o.original)==MH_OK;
            if(!ok)*o.original=nullptr;
            strcat_s(extra,extra[0]?",":"");strcat_s(extra,o.name);strcat_s(extra,ok?"":"(off)");
        }
        if(MH_EnableHook(MH_ALL_HOOKS)!=MH_OK){MH_RemoveHook(MH_ALL_HOOKS);ModuleLog("HOOK_ENABLE_FAILED");return 4;}
        fadeProblem=InstallFade();
        pauseProblem=InstallPause();
        if(!pauseProblem)InterlockedExchange(&adelReady,1);
    }
    // Chains: the bullet row reader and the param find exactly as analysed, else off (the per-id rule as before).
    const bool chainGuards=Match(kBulletRowReaderRva,kBulletRowReaderBytes)&&Match(kRepoLoadRva,kRepoLoadBytes)&&
        Match(kResCapRva,kResCapBytes)&&Match(kFindRva,kFindBytes)&&Match(kFormatRva,kFormatBytes);
    if(chainGuards){chainLookup=GameBulletRow;InterlockedExchange(&chainReady,1);}
    // Sources: also the request layout (where the two ids come from, and that spawned bullets keep the behavior).
    const bool sourceGuards=chainGuards&&Match(kRequestBehaviorRva,kRequestBehaviorBytes)&&Match(kRequestMagicRva,kRequestMagicBytes)&&
        Match(kEmitterParamsRva,kEmitterParamsBytes)&&Match(kChildCopyRva,kChildCopyBytes)&&Match(kChildFieldsRva,kChildFieldsBytes);
    const bool itemGuards=sourceGuards&&Match(kGoodsEmitterRva,kGoodsEmitterBytes)&&Match(kGoodsParamsRva,kGoodsParamsBytes)&&
        Match(kRequestGoodsRva,kRequestGoodsBytes)&&Match(kOriginGoodsRva,kOriginGoodsBytes)&&Match(kChildGoodsRva,kChildGoodsBytes)&&
        Match(kGoodsHitRva,kGoodsHitBytes)&&Match(kGoodsSlotRva,kGoodsSlotBytes);
    const bool familyGuards=Match(kFamilyPathRva,kFamilyPathBytes)&&Match(kFamilyCtorRva,kFamilyCtorBytes)&&
        Match(kFamilyHandleRva,kFamilyHandleBytes)&&Match(kFamilyStateRva,kFamilyStateBytes)&&Match(kFamilyFirstRva,kFamilyFirstBytes)&&
        Match(kFamilyStoreRva,kFamilyStoreBytes)&&Match(kFamilyLoopRva,kFamilyLoopBytes)&&Match(kBuddyHandleRva,kBuddyHandleBytes)&&
        Match(kBuddyPoolRva,kBuddyPoolBytes)&&Match(kBuddyIndexRva,kBuddyIndexBytes)&&Match(kPoolReadRva,kPoolReadBytes);
    sourceWake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    InterlockedExchange(&itemReady,itemGuards?1:-1);
    InterlockedExchange(&familyReady,familyGuards?1:-1);
    UpdateFamilySwitch();
    InterlockedExchange(&sourceReady,sourceGuards?1:-1);
    char line[512]{};
    sprintf_s(line,"READY_LOCAL_EFFECT_OPTIONS|hide=team:%ld,self:%ld|fade=team:%ld,self:%ld|fade_hooks=%s|extra_hooks=%s|pause_hook=%s|adel_watch=%s|chains=%s"
        "|sources=%s(team:%ld,self:%ld)|items=%s|family=%s|mate=%lums/%lu|budget=%lu|self=%lums/%lu",
        static_cast<long>(hideLevel[ProducerTeammate]),static_cast<long>(hideLevel[ProducerLocal]),
        static_cast<long>(fadePct[ProducerTeammate]),static_cast<long>(fadePct[ProducerLocal]),fadeProblem?fadeProblem:"ready",extra,pauseProblem?pauseProblem:"ready",adelReady?"ready":"off",
        chainReady>0?"ready":"guard",sourceReady>0?"ready":"guard",static_cast<long>(sourceMask[ProducerTeammate]),static_cast<long>(sourceMask[ProducerLocal]),
        itemReady>0?"ready":"guard",familyReady>0?"ready":"guard",
        settings.mate[1][PathBullet].windowMs,settings.mate[1][PathBullet].maxPerId,
        settings.mateBudget[1],settings.self[1][PathBullet].windowMs,settings.self[1][PathBullet].maxPerId);
    ModuleLog(line);
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
#endif
}

// The damage statistics settings page (NightreignDamageMeter.dll) passes its four effect options here:
// teammates hide 0..3 (3 = none of their effects), self hide 0..2, fade = percent transparent (0..90).
// Returns 0, or -1 for invalid values. It also wins when it arrives before Install has read the ini.
extern "C" __declspec(dllexport) int SetEffectOptions(int mateHide,int selfHide,int mateFadePct,int selfFadePct) {
    InterlockedExchange(&externalSet,1);
    if(mateHide<0||mateHide>kMaxMateHide||selfHide<0||selfHide>kMaxSelfHide||mateFadePct<0||mateFadePct>kMaxFadePct||selfFadePct<0||selfFadePct>kMaxFadePct)return -1;
    if(StoreOptions(mateHide,selfHide,mateFadePct,selfFadePct))ModuleLog("OPTIONS_SET_BY_SETTINGS",PackOptions());
    return 0;
}
// The settings page's world pause (NightreignDamageMeter.dll). on=1 takes or renews the pause lease; hold it by
// calling again at least every 3 s (every frame is fine), the game resumes by itself once it lapses. on=0
// releases it. Returns 1 when the pause hook is in, 0 when it is not (nothing freezes), -1 for invalid values.
extern "C" __declspec(dllexport) int SetWorldPause(int on) {
    if(on!=0&&on!=1)return -1;
    if(on)InterlockedExchange64(&pauseLeaseUntil,static_cast<LONGLONG>(nowMs()+kPauseLeaseMs));
    if(InterlockedExchange(&pauseWanted,on)!=on)ModuleLog(on?"WORLD_PAUSE_LEASE_TAKEN":"WORLD_PAUSE_LEASE_RELEASED",static_cast<unsigned long>(pauseReady));
    return pauseReady?1:0;
}
// Last frame's pause outcome: -1 hook not in, 0 running, 1 frozen by the lease, 2 the game's own pause holds,
// 3 the game refuses (its pause block flag, or the replay faulted), 4 no local player (loading, title).
extern "C" __declspec(dllexport) int GetWorldPause() {
    return pauseReady?static_cast<int>(pauseState):-1;
}
// The settings page's 按来源隐藏 (NightreignDamageMeter.dll): a mask per producer, bits 1 potential abilities and
// other added effects, 2 sorceries/incantations, 4 weapon skills, 8 character skills, 16 ultimate arts,
// 32 thrown items, 64 Revenant family (all creators). Invalid = -1, unavailable requested source = 0;
// valid bits still apply independently. Wins over the ini.
extern "C" __declspec(dllexport) int SetEffectSources(int mateMask,int selfMask) {
    if(mateMask<0||mateMask>kSourceAll||selfMask<0||selfMask>kSourceAll)return -1;
    InterlockedExchange(&externalSources,1);
    const LONG before=sourceMask[ProducerTeammate]|sourceMask[ProducerLocal]<<8;
    InterlockedExchange(&sourceMask[ProducerTeammate],mateMask);InterlockedExchange(&sourceMask[ProducerLocal],selfMask);
    UpdateFamilySwitch();
    if((mateMask|selfMask<<8)!=before){
        ModuleLog("SOURCES_SET_BY_SETTINGS",static_cast<unsigned long>(mateMask|selfMask<<8));
        if(sourceWake)SetEvent(sourceWake);
    }
    const int requested=mateMask|selfMask;
    return ((requested&kFamilyMask)&&familyReady<0)||((requested&kItemMask)&&itemReady<0)||
           ((requested&~kFamilyMask)&&sourceReady<0)?0:1;
}
// Older settings pages: 0 off, 1 thin teammates, 2 thin teammates + own bullets/hit sparks; fades untouched.
extern "C" __declspec(dllexport) int SetEffectThrottleLevel(int value) {
    if(value<0||value>2)return -1;
    InterlockedExchange(&externalSet,1);
    if(StoreOptions(value>=1?1:0,value>=2?1:0,fadePct[ProducerTeammate],fadePct[ProducerLocal]))ModuleLog("LEVEL_SET_BY_SETTINGS",static_cast<unsigned long>(value));
    return value;
}

#ifndef EFFECTS_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
// ---------------------------------------------------------------- self test (synthetic objects)
namespace {
int checks=0;
void Check(bool condition,const char* what){++checks;if(!condition){fprintf(stderr,"FAIL %d %s\n",checks,what);ExitProcess(1);}}
ULONGLONG fakeNow=100000;
ULONGLONG FakeClock(){return fakeNow;}
ULONGLONG fakeFrame=1000000,fakeFrameStep=10000;   // us; every creation is a new frame unless the step is 0
ULONGLONG FakeFrame(){fakeFrame+=fakeFrameStep;return fakeFrame;}
int decideCalls=0,rendCalls=0;bool nativeMenuPause=false;
void __fastcall FakeDecide(void* man){++decideCalls;auto* p=static_cast<uint8_t*>(man);p[kPauseActive]=nativeMenuPause?1:0;}
void __fastcall FakeRendPause(void*){++rendCalls;}
struct FakeEntity {const uintptr_t* vtable;uint64_t handle;uint8_t pad[0xa0];uint64_t shooter;uint8_t tail[0x560];};   // bullets reach +0x600
// Chain fakes: BulletParam rows by id.
struct alignas(8) FakeRow {uint8_t bytes[0x150];};
FakeRow fakeRows[128]{};int fakeRowIds[128]{};int fakeRowCount=0;
const uint8_t* FakeLookup(int id){for(int i=0;i<fakeRowCount;++i)if(fakeRowIds[i]==id)return fakeRows[i].bytes;return nullptr;}
const uint8_t* MakeRow(int id,int flight,int hitSfx,float life,int hitBullet,int interval){
    uint8_t* r=fakeRows[fakeRowCount].bytes;fakeRowIds[fakeRowCount++]=id;memset(r,0,sizeof(FakeRow));
    *reinterpret_cast<int32_t*>(r+kRowFlightSfx)=flight;*reinterpret_cast<int32_t*>(r+kRowHitSfx)=hitSfx;
    *reinterpret_cast<int32_t*>(r+kRowFlickSfx)=-1;*reinterpret_cast<float*>(r+kRowLife)=life;
    *reinterpret_cast<int32_t*>(r+kRowHitBullet)=hitBullet;*reinterpret_cast<int32_t*>(r+kRowIntervalBullet)=interval;
    return r;
}
void SetBulletRow(FakeEntity& e,int32_t* states,uint32_t index,int state,const uint8_t* row){
    auto* b=reinterpret_cast<uint8_t*>(&e);
    *reinterpret_cast<int32_t**>(b+kBulletStates)=states;*reinterpret_cast<uint32_t*>(b+kBulletStateIndex)=index;
    if(state>=1&&state<=3)*reinterpret_cast<const uint8_t**>(b+kBulletRowRef[state-1])=row;
}
int __fastcall KindCharacter(void*){return kKindCharacter;}
int __fastcall KindBullet(void*){return kKindBullet;}
int __fastcall KindObject(void*){return 7;}
uintptr_t chrVtable[4],bulletVtable[4],objectVtable[4];
FakeEntity local{},mate{},invader{},mateBullet{},localBullet{},enemyBullet{},object{},kin[2][3]{};
void* __fastcall FakeResolve(uint64_t h){
    for(FakeEntity* e : {&local,&mate,&invader,&mateBullet,&localBullet,&enemyBullet,&object})if(e->handle==h)return e;
    for(auto& group:kin)for(auto& member:group)if(h&&member.handle==h)return &member;
    return nullptr;
}
void* bulletResult=reinterpret_cast<void*>(0x1234);
void* chrResult=reinterpret_cast<void*>(0x5678);
void* hitResult=reinterpret_cast<void*>(0x9abc);
int bulletCalls=0,chrCalls=0,hitCalls=0,chrCallsInsideBullet=0;
void** __fastcall FakeBullet(void* b,void** out,int* id,void*,float*){
    ++bulletCalls;int sfx=*id;
    // Native BulletSfx creates a character shooter's effect through ChrSfx.
    void* shooter=FakeResolve(static_cast<FakeEntity*>(b)->shooter);
    if(shooter&&EntityKind(shooter)==kKindCharacter)HookChr(nullptr,out,shooter,&sfx,nullptr);
    *out=bulletResult;return out;
}
void** __fastcall FakeChr(void*,void** out,void*,int*,void*){++chrCalls;if(bulletDepth)++chrCallsInsideBullet;*out=chrResult;return out;}
void __fastcall FakeHit(void*,void** out,void*,int,void*,void*){++hitCalls;*out=hitResult;}
void* multiResult=reinterpret_cast<void*>(0xdef0);
void* traceResult=reinterpret_cast<void*>(0x2468);
int multiCalls=0,traceCalls=0,hit2Calls=0;uint8_t lastIsLocal=0;unsigned lastCount=0;
void** __fastcall FakeMulti(void*,void** out,void*,void*,unsigned count,void*,uint8_t isLocal){++multiCalls;lastIsLocal=isLocal;lastCount=count;*out=multiResult;return out;}
void** __fastcall FakeTrace(void*,void** out,void*,void*,unsigned count,void*){++traceCalls;lastCount=count;*out=traceResult;return out;}
void __fastcall FakeHit2(void*,void** out,void*,int,void*,void*){++hit2Calls;*out=hitResult;}
struct FakeModel {uint64_t pad[4];};
FakeModel localModel{},mateModel{},invaderModel{},strayModel{};
void SetModel(FakeEntity& e,FakeModel* m){*reinterpret_cast<FakeModel**>(reinterpret_cast<uint8_t*>(&e)+kChrModel)=m;}
// Fade fakes: SetRGBA records, the native update returns a chosen result, destructors count.
struct PaintRecord {void* ref;float rgba[4];};
PaintRecord paints[256]{};int paintCount=0;
void __fastcall FakeSetRgba(void* ref,const float* rgba){if(paintCount<256){paints[paintCount].ref=ref;memcpy(paints[paintCount].rgba,rgba,16);}++paintCount;}
uintptr_t updateResult=1;int updateCalls=0;
uintptr_t __fastcall FakeUpdate(void*,void*,void*,void*){++updateCalls;return updateResult;}
int dtorCalls[3]{};
void* __fastcall FakeDtor0(void* w,unsigned){++dtorCalls[0];return w;}
void* __fastcall FakeDtor1(void* w,unsigned){++dtorCalls[1];return w;}
void* __fastcall FakeDtor2(void* w,unsigned){++dtorCalls[2];return w;}
struct alignas(16) FakeWrapper {uint8_t bytes[0x380];};
void MakeWrapper(FakeWrapper& w,int cls,int id,uint32_t tint,int state){
    memset(&w,0,sizeof(w));
    *reinterpret_cast<uintptr_t*>(w.bytes)=wrapperVtable[cls];
    *reinterpret_cast<int32_t*>(w.bytes+kWrapperState)=state;
    *reinterpret_cast<uint32_t*>(w.bytes+kWrapperTint)=tint;
    *reinterpret_cast<int32_t*>(w.bytes+kWrapperEffectId)=id;
}
bool Near(float a,float b){return fabsf(a-b)<1e-5f;}
ULONGLONG fakeWatchUs=50000000;
ULONGLONG FakeWatchClock(){return fakeWatchUs;}
bool IsTagged(void* w){TagEntry e{};return TagGet(w,e);}
void Reset(LONG mateHide,LONG selfHide){
    memset(slots,0,sizeof(slots));memset(budgets,0,sizeof(budgets));
    for(auto& p:stats)for(auto& q:p)for(auto& k:q)k=0;
    settings=Settings{};hideLevel[ProducerTeammate]=mateHide;hideLevel[ProducerLocal]=selfHide;
    credit={};volleyKept=0;creditKept=0;fakeFrameStep=10000;
    fadePct[ProducerTeammate]=0;fadePct[ProducerLocal]=0;fakeNow+=100000;memset(warned,0,sizeof(warned));thunderKept=0;
    memset(chains,0,sizeof(chains));chainLast={};chainFollowed[0]=chainFollowed[1]=0;chainNoted=0;burstFollowed[0]=burstFollowed[1]=0;
}
void ResetTags(){memset(tags,0,sizeof(tags));tagCount=0;paintCount=0;updateCalls=0;for(auto& c:dtorCalls)c=0;for(auto& s:fadeStats)s=0;}
// A synthetic PARAM (format 4, wide offsets) like the game's: ids ascending, row r's data at +0x1000 + r*stride.
struct alignas(16) FakeTable {uint8_t bytes[0x10000];};
uint8_t* MakeTable(FakeTable& f,const char* type,const uint32_t* ids,int count,unsigned stride){
    memset(&f,0,sizeof(f));uint8_t* t=f.bytes+0x40;
    constexpr int32_t kIndexAt=0x800;
    *reinterpret_cast<int32_t*>(t-0x10)=kIndexAt;*reinterpret_cast<int32_t*>(t-0xc)=count;t[0x2d]=4;t[0x2e]=2;
    strcpy_s(reinterpret_cast<char*>(t+0x0c),0x20,type);
    for(int r=0;r<count;++r){
        *reinterpret_cast<uint64_t*>(t+r*24+0x48)=0x1000+static_cast<uint64_t>(r)*stride;
        *reinterpret_cast<uint32_t*>(t+kIndexAt+r*8)=ids[r];*reinterpret_cast<int32_t*>(t+kIndexAt+r*8+4)=r;
    }
    return t;
}
uint8_t* TableRow(uint8_t* t,int r){return t+*reinterpret_cast<uint64_t*>(t+r*24+0x48);}
void TestFamily(uint8_t* world,uint8_t* list){
    struct alignas(8) Summoner {
        uint8_t modules[kFamilyModule+8],wrapper[0x18],state[kFamilyFirst+3*kFamilyStride];
        FakeModel models[3];
    } owners[2]{};
    struct Entry {FakeEntity* chr;uint64_t data;} pool[32]{};
    static_assert(sizeof(Entry)==kPoolStride);
    *reinterpret_cast<int*>(world+kBuddyPool+kPoolCount)=32;
    *reinterpret_cast<void**>(world+kBuddyPool+kPoolEntries)=pool;
    auto setHandle=[](FakeEntity& e)->uint64_t&{return *reinterpret_cast<uint64_t*>(reinterpret_cast<uint8_t*>(&e)+kChrSetHandle);};
    for(unsigned a=0;a<2;++a){
        auto& o=owners[a];auto* player=a?&mate:&local;
        *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(player)+kChrModules)=o.modules;
        *reinterpret_cast<void**>(o.modules+kFamilyModule)=o.wrapper;
        *reinterpret_cast<uintptr_t*>(o.wrapper)=gameBase+kFamilyVtableRva;
        *reinterpret_cast<void**>(o.wrapper+kFamilyOwner)=player;
        *reinterpret_cast<void**>(o.wrapper+kFamilyState)=o.state;
        *reinterpret_cast<uint64_t*>(o.state)=setHandle(*player)=(uint64_t(0x800+a)<<32)|0xffffffffu;
        for(unsigned slot=0;slot<3;++slot){
            const unsigned idx=(a?20:1)+slot;
            FakeEntity& member=kin[a][slot];member={chrVtable,0x10000050u+idx};
            pool[idx].chr=&member;SetModel(member,&o.models[slot]);
            auto* at=o.state+kFamilyFirst+slot*kFamilyStride;
            *reinterpret_cast<uint64_t*>(at)=setHandle(member)=(uint64_t(0x1800+idx)<<32)|0xffffffffu;
            at[8]=slot==1?0xb:0;
        }
    }
    // A non-member with the same pool index but a different handle and pointer must pass all paths.
    setHandle(invader)=setHandle(kin[0][0])^(1ull<<44);
    const uint64_t shooter=enemyBullet.shooter;
    auto exercise=[&](FakeEntity& actor,FakeModel& model,bool hide){
        void* out=nullptr;int fx=404;
        auto result=[&](void* expected){return out==(hide?nullptr:expected);};
        auto poison=[&](){out=reinterpret_cast<void*>(0x777);};
        enemyBullet.shooter=actor.handle;
        const int before=chrCalls;
        poison();HookChr(nullptr,&out,&actor,&fx,nullptr);
        Check(result(chrResult)&&chrCalls==before+!hide,"family: character effect");
        const int shots=bulletCalls;
        poison();HookBullet(&enemyBullet,&out,&fx,nullptr,nullptr);
        Check(result(bulletResult)&&bulletCalls==shots+!hide,"family: bullet and nested character");
        uint8_t record[kHitSource+8]{};
        for(auto* src:{&actor,&enemyBullet}){
            *reinterpret_cast<void**>(record+kHitSource)=src;
            poison();HookHit(nullptr,&out,nullptr,fx,nullptr,record);Check(result(hitResult),"family: hit by character or bullet");
            poison();HookHit2(nullptr,&out,nullptr,fx,nullptr,record);Check(result(hitResult),"family: hit2 by character or bullet");
        }
        poison();HookMulti(nullptr,&out,&model,nullptr,1,nullptr,0);Check(result(multiResult),"family: multi");
        poison();HookTrace(nullptr,&out,&model,nullptr,1,nullptr);Check(result(traceResult),"family: trace");
        enemyBullet.shooter=shooter;
    };
    auto& self=owners[0];auto& team=owners[1];
    SetEffectSources(0,0);Check(!Active()&&!ModelActive()&&!familyEnabled,"family: fully idle");
    exercise(kin[0][0],self.models[0],false);
    SetEffectSources(31,31);Check(!ModelActive()&&!familyEnabled,"family: old masks leave models idle");
    exercise(kin[1][0],team.models[0],false);
    sourceHidden[SourceFamily]=0;sourceKept[SourceFamily]=0;
    for(unsigned a=0;a<2;++a){
        SetEffectSources(a?64:0,a?0:64);
        for(unsigned slot=0;slot<3;++slot){
            exercise(kin[0][slot],self.models[slot],a==0);
            exercise(kin[1][slot],team.models[slot],a==1);
        }
    }
    Check(sourceHidden[SourceFamily]==48&&sourceKept[SourceFamily]==48,"family: opposite column counted once per creator");
    Check(samples[sampleCount-1].source==SourceFamily,"family: sample identifies family");
    SetEffectSources(127,127);exercise(invader,invaderModel,false);
    *reinterpret_cast<int*>(list+kPartyCount)=1;
    exercise(kin[1][1],team.models[1],false);
    *reinterpret_cast<int*>(list+kPartyCount)=2;
    *reinterpret_cast<uintptr_t*>(team.wrapper)=0;exercise(kin[1][0],team.models[0],false);
    *reinterpret_cast<uintptr_t*>(team.wrapper)=gameBase+kFamilyVtableRva;
    *reinterpret_cast<void**>(team.wrapper+kFamilyOwner)=&local;exercise(kin[1][0],team.models[0],false);
    *reinterpret_cast<void**>(team.wrapper+kFamilyOwner)=&mate;
    *reinterpret_cast<void**>(self.wrapper+kFamilyState)=nullptr;exercise(kin[0][0],self.models[0],false);
    *reinterpret_cast<void**>(self.wrapper+kFamilyState)=self.state;
    setHandle(local)^=1;exercise(kin[0][0],self.models[0],false);setHandle(local)^=1;
    pool[1].chr=&invader;exercise(kin[0][0],self.models[0],false);exercise(invader,invaderModel,false);
    pool[1].chr=&kin[0][0];exercise(kin[0][0],self.models[0],true);
    familyReady=-1;Check(SetEffectSources(64,64)==0&&!ModelActive()&&!Active(),"family: guard failure leaves paths off");
    exercise(kin[0][1],self.models[1],false);
    familyReady=1;SetEffectSources(0,0);
    for(auto* player:{&local,&mate})*reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(player)+kChrModules)=nullptr;
    *reinterpret_cast<void**>(world+kBuddyPool+kPoolEntries)=nullptr;
}
}
int main(){
    // Fake image: only the two global pages and the wrapper vtable page are committed.
    auto* image=static_cast<uint8_t*>(VirtualAlloc(nullptr,kImageSize,MEM_RESERVE,PAGE_NOACCESS));Check(image!=nullptr,"reserve image");
    Check(VirtualAlloc(image+(kWorldGlobalRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit world page");
    Check(VirtualAlloc(image+(kPartyGlobalRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit party page");
    Check((kSingleVtableRva>>12)==(kMultiVtableRva>>12)&&(kSingleVtableRva>>12)==(kTraceVtableRva>>12),"vtables share a page");
    Check(VirtualAlloc(image+(kSingleVtableRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit vtable page");
    gameBase=reinterpret_cast<uintptr_t>(image);nowMs=FakeClock;frameUs=FakeFrame;resolveEntity=FakeResolve;
    originalBullet=FakeBullet;originalChr=FakeChr;originalHit=FakeHit;
    originalMulti=FakeMulti;originalTrace=FakeTrace;originalHit2=FakeHit2;
    chrVtable[2]=reinterpret_cast<uintptr_t>(&KindCharacter);bulletVtable[2]=reinterpret_cast<uintptr_t>(&KindBullet);objectVtable[2]=reinterpret_cast<uintptr_t>(&KindObject);
    static uint8_t world[kWorldLocalPlayer+8]{};static uint8_t party[kPartyList+8]{};static uint8_t list[kPartyHandles+kPartyStride*8]{};
    *reinterpret_cast<void**>(image+kWorldGlobalRva)=world;*reinterpret_cast<void**>(image+kPartyGlobalRva)=party;
    *reinterpret_cast<void**>(party+kPartyList)=list;
    local={chrVtable,0x10000001};mate={chrVtable,0x10000002};invader={chrVtable,0x10000003};object={objectVtable,0x40000009};
    mateBullet={bulletVtable,0x30000001};mateBullet.shooter=mate.handle;
    localBullet={bulletVtable,0x30000002};localBullet.shooter=local.handle;
    enemyBullet={bulletVtable,0x30000003};enemyBullet.shooter=invader.handle;
    *reinterpret_cast<void**>(world+kWorldLocalPlayer)=&local;
    *reinterpret_cast<int*>(list+kPartyCount)=2;   // native list holds local + one teammate
    *reinterpret_cast<uint64_t*>(list+kPartyHandles)=local.handle;
    *reinterpret_cast<uint64_t*>(list+kPartyHandles+kPartyStride)=mate.handle;
    uint64_t h=0;
    Check(ClassifyChr(&local,h)==ProducerLocal,"local by pointer");
    Check(ClassifyChr(&mate,h)==ProducerTeammate&&h==mate.handle,"teammate by party handle");
    Check(ClassifyChr(&invader,h)==ProducerOther,"PlayerIns-like non-member stays other");
    Check(ClassifyChr(nullptr,h)==ProducerOther,"null chr");
    Check(ClassifyChr(reinterpret_cast<void*>(0x10),h)==ProducerOther,"garbage chr survives SEH");
    Check(ClassifyBullet(&mateBullet,h)==ProducerTeammate,"bullet shooter teammate");
    Check(ClassifyBullet(&localBullet,h)==ProducerLocal,"bullet shooter local");
    Check(ClassifyBullet(&enemyBullet,h)==ProducerOther,"bullet shooter enemy");
    FakeEntity orphan{bulletVtable,0x30000009};orphan.shooter=0xffffffff;
    Check(ClassifyBullet(&orphan,h)==ProducerOther,"unresolved shooter");
    FakeEntity objectBullet{bulletVtable,0x3000000a};objectBullet.shooter=object.handle;
    Check(ClassifyBullet(&objectBullet,h)==ProducerOther,"non-character shooter");
    uint8_t hit[kHitSource+8]{};
    *reinterpret_cast<void**>(hit+kHitSource)=&mate;Check(ClassifyHit(hit,h)==ProducerTeammate,"hit source character");
    *reinterpret_cast<void**>(hit+kHitSource)=&mateBullet;Check(ClassifyHit(hit,h)==ProducerTeammate,"hit source bullet -> shooter");
    *reinterpret_cast<void**>(hit+kHitSource)=&enemyBullet;Check(ClassifyHit(hit,h)==ProducerOther,"enemy bullet hit");
    *reinterpret_cast<void**>(hit+kHitSource)=&object;Check(ClassifyHit(hit,h)==ProducerOther,"object hit");
    *reinterpret_cast<void**>(hit+kHitSource)=nullptr;Check(ClassifyHit(hit,h)==ProducerOther,"no hit source");
    // Multi/trace creators: by the character model at ChrIns+0x58.
    static_assert(kChrModel+8<=offsetof(FakeEntity,shooter),"model slot inside the fake entity");
    SetModel(local,&localModel);SetModel(mate,&mateModel);SetModel(invader,&invaderModel);
    Check(ClassifyModel(&localModel)==ProducerLocal,"model: local player");
    Check(ClassifyModel(&mateModel)==ProducerTeammate,"model: listed teammate");
    Check(ClassifyModel(&invaderModel)==ProducerOther,"model: non-member stays other");
    Check(ClassifyModel(&strayModel)==ProducerOther,"model: weapon/parts model stays other");
    Check(ClassifyModel(nullptr)==ProducerOther,"model: null");
    *reinterpret_cast<uint64_t*>(list+kPartyHandles+kPartyStride)=0x10000077;   // unresolvable entry
    Check(ClassifyModel(&mateModel)==ProducerOther,"model: unresolved party entry skipped");
    *reinterpret_cast<uint64_t*>(list+kPartyHandles+kPartyStride)=object.handle;
    Check(ClassifyModel(&mateModel)==ProducerOther,"model: non-character party entry skipped");
    *reinterpret_cast<uint64_t*>(list+kPartyHandles+kPartyStride)=mate.handle;
    *reinterpret_cast<int*>(list+kPartyCount)=99;Check(ClassifyModel(&mateModel)==ProducerOther,"model: bad party count");
    *reinterpret_cast<int*>(list+kPartyCount)=2;
    *reinterpret_cast<void**>(world+kWorldLocalPlayer)=nullptr;
    Check(ClassifyModel(&mateModel)==ProducerTeammate,"model: teammate without a local player pointer");
    *reinterpret_cast<void**>(world+kWorldLocalPlayer)=&local;

    // ---- hide
    // Teammate repeats (thin): first per id passes, repeats inside the window are skipped, ids are independent.
    Reset(1,0);
    Check(Allow(ProducerTeammate,mate.handle,PathBullet,500),"mate first");
    Check(!Allow(ProducerTeammate,mate.handle,PathBullet,500),"mate repeat skipped");
    Check(Allow(ProducerTeammate,mate.handle,PathBullet,501),"other id passes");
    Check(Allow(ProducerTeammate,mate.handle,PathHit,500),"same id other path passes");
    fakeNow+=399;Check(!Allow(ProducerTeammate,mate.handle,PathBullet,500),"inside 400 ms");
    fakeNow+=2;Check(Allow(ProducerTeammate,mate.handle,PathBullet,500),"after window");
    // Budget: at most 10 teammate creations per second across ids when thin, 4 when heavy.
    Reset(1,0);int passed=0;for(int id=0;id<40;++id)passed+=Allow(ProducerTeammate,mate.handle,PathChr,1000+id)?1:0;
    Check(passed==10,"teammate budget per second (thin)");
    fakeNow+=1000;Check(Allow(ProducerTeammate,mate.handle,PathChr,2000),"budget refills");
    Reset(2,0);passed=0;for(int id=0;id<40;++id)passed+=Allow(ProducerTeammate,mate.handle,PathChr,1000+id)?1:0;
    Check(passed==4,"teammate budget per second (heavy)");
    // Heavy windows are longer.
    Reset(2,0);
    Check(Allow(ProducerTeammate,mate.handle,PathBullet,500),"heavy first");
    fakeNow+=999;Check(!Allow(ProducerTeammate,mate.handle,PathBullet,500),"heavy inside 1000 ms");
    fakeNow+=2;Check(Allow(ProducerTeammate,mate.handle,PathBullet,500),"heavy after window");
    Check(Allow(ProducerTeammate,mate.handle,PathHit,42),"heavy hit first");
    fakeNow+=700;Check(!Allow(ProducerTeammate,mate.handle,PathHit,42),"heavy hit inside 800 ms");
    // Levels per source.
    Reset(0,0);for(int i=0;i<5;++i)Check(Allow(ProducerTeammate,mate.handle,PathBullet,7),"hide off never skips");
    Reset(1,0);for(int i=0;i<5;++i)Check(Allow(ProducerLocal,local.handle,PathBullet,7),"teammate-only keeps own effects");
    Reset(0,1);for(int i=0;i<5;++i)Check(Allow(ProducerTeammate,mate.handle,PathBullet,7),"self-only keeps teammate effects");
    Reset(1,1);
    Check(Allow(ProducerLocal,local.handle,PathBullet,7)&&Allow(ProducerLocal,local.handle,PathBullet,7),"own two per window (thin)");
    Check(!Allow(ProducerLocal,local.handle,PathBullet,7),"own third skipped (thin)");
    for(int i=0;i<5;++i)Check(Allow(ProducerLocal,local.handle,PathChr,8),"own character effects never hidden");
    for(int i=0;i<5;++i)Check(Allow(ProducerOther,invader.handle,PathHit,9),"enemy never hidden");
    Reset(0,2);
    Check(Allow(ProducerLocal,local.handle,PathBullet,7)&&!Allow(ProducerLocal,local.handle,PathBullet,7),"own one per window (heavy)");
    fakeNow+=1001;Check(Allow(ProducerLocal,local.handle,PathBullet,7),"own heavy window 1000 ms");
    for(int i=0;i<5;++i)Check(Allow(ProducerLocal,local.handle,PathChr,8),"own character effects never hidden (heavy)");
    // Table pressure: thousands of keys never deadlock or deny the first use of a fresh key.
    Reset(1,0);settings.mateBudget[1]=200;int fresh=0;
    for(int i=0;i<6000;++i){if(i%150==0)fakeNow+=1000;fresh+=Allow(ProducerTeammate,mate.handle,PathChr,90000+i)?1:0;}
    Check(fresh==6000,"fresh keys under pressure");
    // Teammate level 3: every path, every time; own and enemy effects untouched.
    Reset(3,0);bool none=true;
    for(unsigned p=0;p<PathCount;++p)for(int i=0;i<5;++i)none&=!Allow(ProducerTeammate,mate.handle,static_cast<Path>(p),3000+i);
    Check(none,"level 3 skips every teammate creation");
    fakeNow+=60000;Check(!Allow(ProducerTeammate,mate.handle,PathBullet,3000),"level 3 has no window");
    for(unsigned p=0;p<PathCount;++p)Check(Allow(ProducerLocal,local.handle,static_cast<Path>(p),3001)&&Allow(ProducerOther,invader.handle,static_cast<Path>(p),3001),"level 3 keeps own and enemy");
    Reset(3,2);
    Check(Allow(ProducerLocal,local.handle,PathBullet,7)&&!Allow(ProducerLocal,local.handle,PathBullet,7),"own heavy works beside teammate level 3");
    Check(Allow(ProducerLocal,local.handle,PathMulti,7)&&Allow(ProducerLocal,local.handle,PathTrace,7)&&Allow(ProducerLocal,local.handle,PathChr,7),"own multi/trace/chr never hidden");
    // Levels 1 and 2 never throttle multi/trace.
    for(LONG level=1;level<=2;++level){
        Reset(level,level);bool all=true;
        for(int i=0;i<20;++i)all&=Allow(ProducerTeammate,mate.handle,PathMulti,0)&&Allow(ProducerTeammate,mate.handle,PathTrace,0)&&Allow(ProducerLocal,local.handle,PathMulti,0);
        Check(all,"levels 1-2 leave multi/trace alone");
    }

    // Own volleys: bullets of one id in one frame follow the first and count once; each extra bullet leaves a bullet
    // and a hit-spark credit for 3 s, for ids that never came as a volley.
    auto cast=[&](int sfx,int count){fakeFrame+=10000;fakeFrameStep=0;int n=0;for(int i=0;i<count;++i)n+=Allow(ProducerLocal,local.handle,PathBullet,sfx)?1:0;fakeFrameStep=10000;return n;};
    auto repeat=[&](Path path,int sfx,int count){int n=0;for(int i=0;i<count;++i)n+=Allow(ProducerLocal,local.handle,path,sfx)?1:0;return n;};
    Reset(0,2);
    Check(cast(523042,5)==5,"own volley passes whole (heavy)");
    Check(repeat(PathBullet,523043,6)==5,"blade bursts: one by the rule, four on credit");
    Check(repeat(PathHit,77,6)==5,"hit sparks: one by the rule, four on credit");
    Check(volleyKept==4&&creditKept==8,"volley and credit counters");
    Check(cast(523042,5)==0,"second cast inside the window skipped whole");
    fakeNow+=1001;Check(cast(523042,5)==5,"next cast after the window");
    Check(cast(523042,5)==0,"volley ids never use credit");
    Reset(0,1);
    Check(cast(526267,8)==8&&cast(526267,8)==8,"thin: two casts per window, each whole");
    Check(cast(526267,8)==0,"thin: third cast skipped whole");
    Reset(0,2);
    Check(cast(10,3)==3,"small volley");
    fakeNow+=2500;Check(Allow(ProducerLocal,local.handle,PathBullet,11),"burst by the rule");
    fakeNow+=400;Check(Allow(ProducerLocal,local.handle,PathBullet,11),"burst on credit inside 3 s");
    fakeNow+=200;Check(!Allow(ProducerLocal,local.handle,PathBullet,11),"credit gone after 3 s");
    Reset(0,2);
    Check(repeat(PathBullet,12,1)==1&&repeat(PathBullet,12,3)==0,"single bullets keep the plain rule");
    Reset(1,0);fakeFrameStep=0;passed=0;
    for(int i=0;i<5;++i)passed+=Allow(ProducerTeammate,mate.handle,PathBullet,523042)?1:0;
    Check(passed==1,"teammate volleys still thinned");
    fakeFrameStep=10000;
    Reset(0,0);Check(cast(523042,5)==5&&volleyKept==0,"self hide off counts nothing");
    for(int i=0;i<5;++i)Check(Allow(ProducerOther,invader.handle,PathBullet,523042),"enemy volleys untouched");

    // Chains: bullets born from a decided bullet follow its decision and count nothing; rows by pointer.
    chainLookup=FakeLookup;chainReady=1;fakeRowCount=0;
    const uint8_t* claw[7];   // 兽爪 10682000..006: hit SFX 530172, 0.35 s then 0.09 s each, chained by HitBulletID
    for(int i=0;i<7;++i)claw[i]=MakeRow(10682000+i,-1,530172,i?0.09f:0.35f,i<6?10682001+i:-1,-1);
    auto claws=[&](Producer p,uint64_t owner,bool rows){int n=0;for(int i=0;i<7;++i){n+=Allow(p,owner,PathBullet,530172,rows?claw[i]:nullptr)?1:0;fakeNow+=90;}return n;};
    Reset(0,1);
    Check(claws(ProducerLocal,local.handle,false)==3,"without rows the rule keeps three of seven claws (the bug)");
    Reset(0,1);
    Check(claws(ProducerLocal,local.handle,true)==7,"beast claw: whole cast (thin)");
    Check(chainFollowed[0]==6&&chainFollowed[1]==0&&chainNoted==1,"six claws followed the first, one cast noted");
    Check(stats[ProducerLocal][PathBullet][0]==7,"followers count as allowed in STATS");
    Reset(0,2);
    Check(claws(ProducerLocal,local.handle,true)==7,"beast claw: whole cast (heavy)");
    fakeNow+=300;Check(claws(ProducerLocal,local.handle,true)==0,"next cast inside the window: its first decided by the rule, the rest follow");
    Check(chainFollowed[0]==6&&chainFollowed[1]==6&&chainNoted==2,"second cast followed its own first");
    fakeNow+=2000;Check(claws(ProducerLocal,local.handle,true)==7,"cast after the window whole again");
    // Run out: a skipped first, a claw past the chain's span is decided by the rule again.
    Reset(0,2);
    Check(Allow(ProducerLocal,local.handle,PathBullet,530172),"plain repeat first");
    fakeNow+=10;Check(!Allow(ProducerLocal,local.handle,PathBullet,530172,claw[0]),"first claw skipped by the rule");
    fakeNow+=100;Check(!Allow(ProducerLocal,local.handle,PathBullet,530172,claw[1]),"claw follows the skipped first");
    fakeNow+=1700;Check(Allow(ProducerLocal,local.handle,PathBullet,530172,claw[1]),"after the span (0.89 s + 0.75 s) the rule decides");
    // Owners are separate; teammate followers spend no budget.
    Reset(1,2);
    Check(Allow(ProducerLocal,local.handle,PathBullet,530172)&&!Allow(ProducerLocal,local.handle,PathBullet,530172,claw[0]),"own first claw skipped");
    Check(Allow(ProducerTeammate,mate.handle,PathBullet,530172,claw[1]),"teammate claw does not follow the local chain");
    Reset(1,0);
    Check(claws(ProducerTeammate,mate.handle,true)==7,"teammate beast claw whole (thin)");
    passed=0;for(int i=0;i<12;++i)passed+=Allow(ProducerTeammate,mate.handle,PathChr,7000+i)?1:0;
    Check(passed==9,"followers spent no teammate budget (10 per second, the first claw took one)");
    // Interval children follow their parent; the span covers the parent's life.
    Reset(0,2);
    const uint8_t* spray=MakeRow(700,700,-1,2.0f,-1,701);const uint8_t* drop=MakeRow(701,701,-1,0.5f,-1,-1);
    Check(Allow(ProducerLocal,local.handle,PathBullet,700,spray),"interval parent by the rule");
    passed=0;for(int i=0;i<8;++i){fakeNow+=250;passed+=Allow(ProducerLocal,local.handle,PathBullet,701,drop)?1:0;}
    Check(passed==8,"interval children all follow");
    // Volley + chain (古兰的兽爪 10683001 x10 -> 002 (no SFX) -> 003 x10): one note per volley, the grandchildren follow.
    Reset(0,2);
    const uint8_t* g1=MakeRow(10683001,530211,-1,0.05f,10683002,-1);MakeRow(10683002,-1,-1,0.07f,10683003,-1);
    const uint8_t* g3=MakeRow(10683003,530211,-1,0.05f,-1,-1);
    fakeFrame+=10000;fakeFrameStep=0;passed=0;
    for(int i=0;i<10;++i)passed+=Allow(ProducerLocal,local.handle,PathBullet,530211,g1)?1:0;
    Check(passed==10&&chainNoted==1,"volley whole, noted once");
    fakeNow+=120;passed=0;for(int i=0;i<10;++i)passed+=Allow(ProducerLocal,local.handle,PathBullet,530211,g3)?1:0;
    Check(passed==10&&chainFollowed[0]==10,"grandchildren behind a bullet without SFX follow");
    fakeFrameStep=10000;
    // Bursts (F10 结晶齐射): six chains fired 1/15 s apart, the first SFX of each (99291012) on its own row.
    {
        const uint8_t* crystal[6];const uint8_t* hover[6];const uint8_t* shot[6];
        for(int i=0;i<6;++i){
            crystal[i]=MakeRow(99285017+i,99291012,-1,0.2f,99285520+i,-1);   // test ids: crystal -> hover -> projectile per chain
            hover[i]=MakeRow(99285520+i,99291010,-1,0.8f,99285620+i,-1);
            shot[i]=MakeRow(99285620+i,99291011,620373,2.0f,-1,-1);
        }
        auto barrage=[&](bool rows){int n=0;for(int i=0;i<6;++i){n+=Allow(ProducerLocal,local.handle,PathBullet,99291012,rows?crystal[i]:nullptr)?1:0;fakeNow+=67;}return n;};
        Reset(0,1);
        Check(barrage(false)==2,"without rows the rule keeps two of six crystals (the bug)");
        Reset(0,1);
        Check(barrage(true)==6&&burstFollowed[0]==5,"crystal barrage: whole cast (thin)");
        passed=0;for(int i=0;i<6;++i)passed+=Allow(ProducerLocal,local.handle,PathBullet,99291010,hover[i])?1:0;
        Check(passed==6&&chainFollowed[0]==6,"each crystal's hover follows its own chain");
        fakeNow+=600;passed=0;for(int i=0;i<6;++i)passed+=Allow(ProducerLocal,local.handle,PathBullet,99291011,shot[i])?1:0;
        Check(passed==6,"projectiles follow");
        Check(barrage(true)==6,"thin: a cast every 0.4 s stays whole");
        Reset(0,2);
        Check(barrage(true)==6,"heavy: whole");
        Check(barrage(true)==0&&burstFollowed[1]==5,"heavy: next cast at once hidden whole");
        fakeNow+=2000;Check(barrage(true)==6,"cast after the window whole again");
        // A stream of one row (held spell / emitter) keeps the plain rule.
        Reset(0,1);passed=0;
        for(int i=0;i<10;++i){passed+=Allow(ProducerLocal,local.handle,PathBullet,99291012,crystal[0])?1:0;fakeNow+=50;}
        Check(passed==2&&burstFollowed[0]==0,"one row repeated: plain rule");
        // Past kBurstMs the burst ends.
        Reset(0,1);
        Check(Allow(ProducerLocal,local.handle,PathBullet,99291012,crystal[0]),"burst first");
        fakeNow+=kBurstMs+1;Check(Allow(ProducerLocal,local.handle,PathBullet,99291012,crystal[1])&&burstFollowed[0]==0,"gap past kBurstMs: rule (second of two)");
        fakeNow+=10;Check(Allow(ProducerLocal,local.handle,PathBullet,99291012,crystal[2])&&burstFollowed[0]==1,"next row inside: follows");
        fakeNow+=kBurstMs+1;Check(!Allow(ProducerLocal,local.handle,PathBullet,99291012,crystal[3]),"gap again: rule skips (third)");
        // Teammates keep the plain rule.
        Reset(1,0);passed=0;
        for(int i=0;i<6;++i){passed+=Allow(ProducerTeammate,mate.handle,PathBullet,99291012,crystal[i])?1:0;fakeNow+=67;}
        Check(passed==1&&burstFollowed[0]==0,"teammate barrage thinned as before");
    }
    // Walk limits: loops end, long chains stop at kChainRows.
    {
        const uint8_t* a=MakeRow(800,800,-1,0.1f,801,-1);MakeRow(801,801,-1,0.1f,800,802);MakeRow(802,802,-1,0.1f,801,-1);
        const uint8_t* rows[kChainRows]{};float span=0.f;
        Check(ChainRows(a,rows,span)==2&&span>0.29f&&span<0.31f,"loop: two rows, span 0.3 s");
        const int base=fakeRowCount;const uint8_t* first=nullptr;
        for(int i=0;i<40&&fakeRowCount<128;++i){const uint8_t* r=MakeRow(900+i,900,-1,-1.f,901+i,-1);if(!i)first=r;}
        Check(fakeRowCount-base==40&&ChainRows(first,rows,span)==kChainRows,"long chain stops at kChainRows");
        Check(span<=kChainMaxMs/1000.f*(kChainRows+1),"endless lives count kChainMaxMs each");
        Reset(0,2);Check(Allow(ProducerLocal,local.handle,PathBullet,900,first),"long chain first");
        fakeNow+=kChainMaxMs+kChainSlackMs-1;Check(Allow(ProducerLocal,local.handle,PathBullet,900,rows[5])&&chainFollowed[0]==1,"long chain held up to the cap");
        fakeNow+=2;Check(Allow(ProducerLocal,local.handle,PathBullet,900,rows[5])&&chainFollowed[0]==1,"after the cap the rule decides");
        Check(!Allow(ProducerLocal,local.handle,PathBullet,900,rows[5]),"and skips its repeat (heavy)");
    }
    // The bullet's own row: state 1/2/3 -> slot, the effect must be one of the row's SFX.
    {
        int32_t states[4]={0,2,4,3};
        SetBulletRow(localBullet,states,1,2,claw[0]);
        Check(BulletRow(&localBullet,530172)==claw[0],"row from state 2 slot");
        Check(BulletRow(&localBullet,530173)==nullptr,"other SFX: not this row");
        SetBulletRow(localBullet,states,2,4,nullptr);Check(BulletRow(&localBullet,530172)==nullptr,"state 4: no row");
        SetBulletRow(localBullet,states,3,3,claw[1]);Check(BulletRow(&localBullet,530172)==claw[1],"row from state 3 slot");
        SetBulletRow(localBullet,nullptr,0,0,nullptr);Check(BulletRow(&localBullet,530172)==nullptr,"no state array");
        chainReady=0;SetBulletRow(localBullet,states,3,3,claw[1]);Check(BulletRow(&localBullet,530172)==nullptr,"chains off: no row");
        chainReady=1;Check(BulletRow(reinterpret_cast<void*>(0x10),530172)==nullptr,"garbage bullet survives SEH");
        // Through HookBullet: heavy would skip a repeat, the claw follows its first.
        Reset(0,2);bulletCalls=0;int sfx=530172;void* out=nullptr;
        SetBulletRow(localBullet,states,3,3,claw[0]);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==1,"hook: first claw created");
        SetBulletRow(localBullet,states,3,3,claw[1]);out=nullptr;HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==2,"hook: second claw follows");
        SetBulletRow(localBullet,states,3,3,claw[0]);out=reinterpret_cast<void*>(0x77);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==nullptr&&bulletCalls==2,"hook: a new first inside the window is skipped");
        SetBulletRow(localBullet,nullptr,0,3,nullptr);
    }
    // The game's table lookup on a synthetic PARAM (format 4, wide offsets) and repository.
    {
        alignas(16) static uint8_t file[0x400]{};uint8_t* t=file+0x40;
        *reinterpret_cast<int32_t*>(t-0x10)=0x200;*reinterpret_cast<int32_t*>(t-0xc)=3;t[0x2d]=4;t[0x2e]=2;
        strcpy_s(reinterpret_cast<char*>(t+0x0c),0x20,"BULLET_PARAM_ST");
        const uint32_t ids[3]={10,20,30};
        for(uint32_t r=0;r<3;++r){
            *reinterpret_cast<uint64_t*>(t+r*24+0x48)=0x100+r*0x40;
            *reinterpret_cast<uint32_t*>(t+0x200+r*8)=ids[r];*reinterpret_cast<int32_t*>(t+0x200+r*8+4)=static_cast<int32_t>(r);
        }
        Check(ParamRow(t,20)==t+0x140&&ParamRow(t,10)==t+0x100&&ParamRow(t,30)==t+0x180,"param rows by id");
        Check(ParamRow(t,25)==nullptr&&ParamRow(t,5)==nullptr&&ParamRow(t,40)==nullptr,"missing ids");
        Check(TypeIs(t,"BULLET_PARAM_ST")&&!TypeIs(t,"SP_EFFECT_PARAM_ST"),"param type");
        alignas(16) static uint8_t other[0x100]{};strcpy_s(reinterpret_cast<char*>(other+0x40+0x0c),0x20,"EQUIP_PARAM_WEAPON_ST");
        alignas(16) static uint8_t repo[0x88+0x48*5]{},res[2][0x90]{},cap[2][0x90]{};
        *reinterpret_cast<uint32_t*>(repo+0x80)=1;*reinterpret_cast<void**>(repo+0x88)=res[0];
        *reinterpret_cast<void**>(res[0]+0x80)=cap[0];*reinterpret_cast<void**>(cap[0]+0x80)=other+0x40;
        *reinterpret_cast<uint32_t*>(repo+0x80+0x48*3)=1;*reinterpret_cast<void**>(repo+0x88+0x48*3)=res[1];
        *reinterpret_cast<void**>(res[1]+0x80)=cap[1];*reinterpret_cast<void**>(cap[1]+0x80)=t;
        Check(VirtualAlloc(image+(kRepoRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit repository page");
        *reinterpret_cast<void**>(image+kRepoRva)=repo;bulletSlot=-1;
        Check(GameBulletRow(30)==t+0x180&&bulletSlot==3,"repository scan finds BulletParam");
        Check(GameBulletRow(10)==t+0x100,"cached slot");
    }
    chainLookup=nullptr;chainReady=0;bulletCalls=chrCalls=chrCallsInsideBullet=0;

    // Hooks: skip writes the native empty reference and never calls the original.
    Reset(1,0);void* ref=reinterpret_cast<void*>(0x77);int id=500;
    Check(HookBullet(&mateBullet,&ref,&id,nullptr,nullptr)==&ref&&ref==reinterpret_cast<void*>(0x1234)&&bulletCalls==1,"first teammate bullet created");
    Check(chrCalls==1&&chrCallsInsideBullet==1,"nested ChrSfx passes through once");
    ref=reinterpret_cast<void*>(0x77);
    Check(HookBullet(&mateBullet,&ref,&id,nullptr,nullptr)==&ref&&ref==nullptr&&bulletCalls==1,"repeat teammate bullet skipped");
    Check(chrCalls==1,"skipped bullet creates no character effect");
    for(int i=0;i<4;++i){ref=nullptr;HookBullet(&enemyBullet,&ref,&id,nullptr,nullptr);Check(ref==reinterpret_cast<void*>(0x1234),"enemy bullets always created");}
    int minus=-1;ref=reinterpret_cast<void*>(0x77);HookBullet(&mateBullet,&ref,&minus,nullptr,nullptr);
    Check(bulletCalls==6,"id -1 goes to the native path");
    ref=nullptr;int c=600;Check(HookChr(nullptr,&ref,&mate,&c,nullptr)==&ref&&ref==reinterpret_cast<void*>(0x5678),"teammate chr effect first");
    ref=reinterpret_cast<void*>(0x77);HookChr(nullptr,&ref,&mate,&c,nullptr);Check(ref==nullptr,"teammate chr repeat skipped");
    for(int i=0;i<3;++i){ref=nullptr;HookChr(nullptr,&ref,&local,&c,nullptr);Check(ref==reinterpret_cast<void*>(0x5678),"own chr effect kept");}
    *reinterpret_cast<void**>(hit+kHitSource)=&mate;
    ref=nullptr;HookHit(nullptr,&ref,nullptr,42,nullptr,hit);Check(ref==reinterpret_cast<void*>(0x9abc)&&hitCalls==1,"teammate hit spark first");
    ref=reinterpret_cast<void*>(0x77);HookHit(nullptr,&ref,nullptr,42,nullptr,hit);Check(ref==nullptr&&hitCalls==1,"teammate hit spark repeat skipped");
    *reinterpret_cast<void**>(hit+kHitSource)=&invader;
    for(int i=0;i<3;++i){ref=nullptr;HookHit(nullptr,&ref,nullptr,42,nullptr,hit);Check(ref==reinterpret_cast<void*>(0x9abc),"enemy hit sparks kept");}
    Check(stats[ProducerTeammate][PathBullet][1]==1&&stats[ProducerTeammate][PathHit][1]==1,"stats count skips");
    Check(bulletDepth==0,"bullet depth restored");
    Check(tagCount==0,"no fade, no tags");
    // Optional creators: untouched (not even classified) unless level 3 or a fade is on.
    Reset(2,2);multiCalls=traceCalls=hit2Calls=0;
    ref=nullptr;Check(HookMulti(nullptr,&ref,&mateModel,nullptr,3,nullptr,1)==&ref&&ref==multiResult&&multiCalls==1&&lastIsLocal==1&&lastCount==3,"multi passes through at level 2, arguments intact");
    ref=nullptr;Check(HookTrace(nullptr,&ref,&mateModel,nullptr,2,nullptr)==&ref&&ref==traceResult&&traceCalls==1&&lastCount==2,"trace passes through at level 2");
    Check(stats[ProducerTeammate][PathMulti][0]==0&&stats[ProducerTeammate][PathTrace][0]==0,"not classified below level 3");
    // H2 is a hit-spark route like H1: thin/heavy throttle it.
    *reinterpret_cast<void**>(hit+kHitSource)=&mate;
    ref=nullptr;HookHit2(nullptr,&ref,nullptr,44,nullptr,hit);Check(ref==hitResult&&hit2Calls==1,"teammate H2 spark first");
    ref=reinterpret_cast<void*>(0x77);HookHit2(nullptr,&ref,nullptr,44,nullptr,hit);Check(ref==nullptr&&hit2Calls==1,"teammate H2 repeat skipped");
    // Level 3 through every hook: nothing from the teammate reaches the native creators.
    Reset(3,0);bulletCalls=chrCalls=hitCalls=multiCalls=traceCalls=hit2Calls=0;
    ref=reinterpret_cast<void*>(0x77);id=900;HookBullet(&mateBullet,&ref,&id,nullptr,nullptr);Check(ref==nullptr&&bulletCalls==0&&chrCalls==0,"level 3: teammate bullet");
    ref=reinterpret_cast<void*>(0x77);c=901;HookChr(nullptr,&ref,&mate,&c,nullptr);Check(ref==nullptr&&chrCalls==0,"level 3: teammate character effect");
    ref=reinterpret_cast<void*>(0x77);HookHit(nullptr,&ref,nullptr,45,nullptr,hit);Check(ref==nullptr&&hitCalls==0,"level 3: teammate hit spark");
    ref=reinterpret_cast<void*>(0x77);HookHit2(nullptr,&ref,nullptr,45,nullptr,hit);Check(ref==nullptr&&hit2Calls==0,"level 3: teammate H2 spark");
    ref=reinterpret_cast<void*>(0x77);Check(HookMulti(nullptr,&ref,&mateModel,nullptr,1,nullptr,0)==&ref&&ref==nullptr&&multiCalls==0,"level 3: teammate multi effect");
    ref=reinterpret_cast<void*>(0x77);Check(HookTrace(nullptr,&ref,&mateModel,nullptr,1,nullptr)==&ref&&ref==nullptr&&traceCalls==0,"level 3: teammate trail");
    ref=nullptr;HookBullet(&localBullet,&ref,&id,nullptr,nullptr);Check(ref==bulletResult&&bulletCalls==1,"level 3: own bullet kept");
    ref=nullptr;HookChr(nullptr,&ref,&local,&c,nullptr);Check(ref==chrResult,"level 3: own character effect kept");
    ref=nullptr;HookMulti(nullptr,&ref,&localModel,nullptr,1,nullptr,1);Check(ref==multiResult&&multiCalls==1,"level 3: own multi kept");
    ref=nullptr;HookTrace(nullptr,&ref,&localModel,nullptr,1,nullptr);Check(ref==traceResult&&traceCalls==1,"level 3: own trail kept");
    ref=nullptr;HookMulti(nullptr,&ref,&invaderModel,nullptr,1,nullptr,0);Check(ref==multiResult&&multiCalls==2,"level 3: enemy multi kept");
    ref=nullptr;HookMulti(nullptr,&ref,&strayModel,nullptr,1,nullptr,0);Check(ref==multiResult&&multiCalls==3,"level 3: unknown model kept");
    *reinterpret_cast<void**>(hit+kHitSource)=&invader;
    ref=nullptr;HookHit2(nullptr,&ref,nullptr,45,nullptr,hit);Check(ref==hitResult&&hit2Calls==1,"level 3: enemy H2 spark kept");
    ref=nullptr;HookBullet(&enemyBullet,&ref,&id,nullptr,nullptr);Check(ref==bulletResult,"level 3: enemy bullet kept");
    Check(stats[ProducerTeammate][PathMulti][1]==1&&stats[ProducerTeammate][PathTrace][1]==1&&stats[ProducerTeammate][PathHit][1]==2,"level 3 stats");
    Check(bulletDepth==0&&tagCount==0,"level 3 leaves no state");
    // 深渊 天雷: warning and bolt are kept from every player at the strictest levels; the bolt id alone is not.
    Reset(3,2);
    int warn=kThunderWarningSfx,bolt=kThunderBoltSfx;
    for(int i=0;i<4;++i){ref=nullptr;HookBullet(&mateBullet,&ref,&warn,nullptr,nullptr);Check(ref==bulletResult,"thunder: teammate warning kept at level 3");}
    fakeNow+=1000;
    for(int i=0;i<4;++i){ref=nullptr;HookBullet(&mateBullet,&ref,&bolt,nullptr,nullptr);Check(ref==bulletResult,"thunder: teammate bolt after its warning kept at level 3");}
    for(int i=0;i<4;++i){ref=nullptr;HookBullet(&localBullet,&ref,&warn,nullptr,nullptr);Check(ref==bulletResult,"thunder: own warning kept (heavy)");}
    fakeNow+=1000;
    for(int i=0;i<4;++i){ref=nullptr;HookBullet(&localBullet,&ref,&bolt,nullptr,nullptr);Check(ref==bulletResult,"thunder: own bolt kept (heavy)");}
    Check(thunderKept==16&&stats[ProducerTeammate][PathBullet][1]==0&&stats[ProducerLocal][PathBullet][1]==0,"thunder counted, nothing skipped");
    fakeNow+=kThunderBoltMs+1;
    ref=reinterpret_cast<void*>(0x77);HookBullet(&mateBullet,&ref,&bolt,nullptr,nullptr);Check(ref==nullptr,"thunder: teammate red lightning without a warning hidden at level 3");
    ref=nullptr;HookBullet(&localBullet,&ref,&bolt,nullptr,nullptr);Check(ref==bulletResult,"thunder: own red lightning first per window");
    ref=reinterpret_cast<void*>(0x77);HookBullet(&localBullet,&ref,&bolt,nullptr,nullptr);Check(ref==nullptr,"thunder: own red lightning without a warning throttled (heavy)");
    ref=nullptr;HookBullet(&localBullet,&ref,&warn,nullptr,nullptr);Check(ref==bulletResult,"thunder: own warning again");
    ref=reinterpret_cast<void*>(0x77);HookBullet(&mateBullet,&ref,&bolt,nullptr,nullptr);Check(ref==nullptr,"thunder: the warning window is per owner");
    for(int i=0;i<3;++i){ref=nullptr;HookBullet(&enemyBullet,&ref,&bolt,nullptr,nullptr);Check(ref==bulletResult,"thunder: enemy bullets with the same id untouched");}
    // Eight owners fit; a ninth replaces the oldest.
    for(uint64_t o=1;o<=9;++o){fakeNow+=10;Thunder(0x7000000+o,kThunderWarningSfx);}
    Check(!Thunder(0x7000001,kThunderBoltSfx)&&Thunder(0x7000002,kThunderBoltSfx)&&Thunder(0x7000009,kThunderBoltSfx),"thunder: oldest owner replaced");
    Check(!Thunder(0x7000002,7)&&!Thunder(0,-1),"thunder: other ids are not hazards");
    Check(bulletDepth==0&&tagCount==0,"thunder leaves no tags");

    // ---- settings exports
    Reset(1,0);externalSet=0;
    Check(SetEffectThrottleLevel(2)==2&&hideLevel[ProducerTeammate]==1&&hideLevel[ProducerLocal]==1&&externalSet==1,"legacy level 2 = thin teammates + self");
    Check(SetEffectThrottleLevel(3)==-1&&SetEffectThrottleLevel(-1)==-1&&hideLevel[ProducerLocal]==1,"invalid legacy levels rejected");
    Check(SetEffectThrottleLevel(0)==0&&Allow(ProducerTeammate,mate.handle,PathBullet,7)&&Allow(ProducerTeammate,mate.handle,PathBullet,7),"legacy off stops hiding");
    Check(SetEffectOptions(2,1,40,20)==0&&hideLevel[ProducerTeammate]==2&&hideLevel[ProducerLocal]==1&&fadePct[ProducerTeammate]==40&&fadePct[ProducerLocal]==20,"options stored");
    Check(SetEffectOptions(4,0,0,0)==-1&&SetEffectOptions(0,3,0,0)==-1&&SetEffectOptions(0,-1,0,0)==-1&&SetEffectOptions(0,0,91,0)==-1&&SetEffectOptions(0,0,0,-5)==-1,"invalid options rejected");
    Check(hideLevel[ProducerTeammate]==2&&fadePct[ProducerTeammate]==40,"rejected options leave values");
    Check(SetEffectOptions(3,2,40,20)==0&&hideLevel[ProducerTeammate]==3&&hideLevel[ProducerLocal]==2&&ModelActive(),"teammate level 3 accepted");
    Check(SetEffectOptions(2,1,40,20)==0&&hideLevel[ProducerTeammate]==2,"back from level 3");
    Check(SetEffectThrottleLevel(1)==1&&fadePct[ProducerTeammate]==40&&fadePct[ProducerLocal]==20,"legacy export keeps fades");
    Check(SetEffectOptions(0,0,0,0)==0&&!Active()&&!ModelActive(),"all off is inactive");

    // ---- fade
    wrapperVtable[0]=gameBase+kSingleVtableRva;wrapperVtable[1]=gameBase+kMultiVtableRva;wrapperVtable[2]=gameBase+kTraceVtableRva;
    setRgba=FakeSetRgba;originalUpdate=FakeUpdate;originalDtor[0]=FakeDtor0;originalDtor[1]=FakeDtor1;originalDtor[2]=FakeDtor2;
    static FakeWrapper single{},multi{},trace{},other{};
    static uint8_t multiRefs[3*kMultiStride]{};
    MakeWrapper(single,0,4001,0xffffffffu,kWrapperLive);
    MakeWrapper(multi,1,4002,0xffffffffu,kWrapperLive);
    *reinterpret_cast<uint8_t**>(multi.bytes+kWrapperRef)=multiRefs;*reinterpret_cast<uint8_t**>(multi.bytes+kWrapperRef+8)=multiRefs+sizeof(multiRefs);
    MakeWrapper(trace,2,4003,0xffffffffu,kWrapperLive);
    Reset(0,0);ResetTags();
    fadeReady=0;fadePct[ProducerTeammate]=60;
    void* sref=single.bytes;Note(&sref,ProducerTeammate);Check(tagCount==0,"no tags before the fade hooks are in");
    Check(!Active(),"fade without hooks is inactive");
    fadeReady=1;
    Check(Active(),"fade with hooks is active");
    Note(&sref,ProducerTeammate);Check(tagCount==1&&IsTagged(single.bytes),"teammate wrapper tagged");
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);
    const float k60=sqrtf(0.4f);
    Check(updateCalls==1&&paintCount==1&&paints[0].ref==single.bytes+kWrapperRef,"single painted once at its EngineRef");
    Check(Near(paints[0].rgba[0],k60)&&Near(paints[0].rgba[3],k60),"60% transparent = sqrt(0.4) per lane");
    void* mref=multi.bytes;Note(&mref,ProducerTeammate);paintCount=0;
    HookUpdate(multi.bytes,nullptr,nullptr,nullptr);
    Check(paintCount==3&&paints[0].ref==multiRefs&&paints[1].ref==multiRefs+kMultiStride&&paints[2].ref==multiRefs+2*kMultiStride,"every multi entry painted");
    fadePct[ProducerLocal]=80;
    void* tref=trace.bytes;Note(&tref,ProducerLocal);paintCount=0;
    HookUpdate(trace.bytes,nullptr,nullptr,nullptr);
    Check(paintCount==1&&paints[0].ref==trace.bytes+kWrapperRef&&Near(paints[0].rgba[1],sqrtf(0.2f)),"trace painted with own fade");
    // Native tint is the baseline; fade back to 0 restores it exactly.
    *reinterpret_cast<uint32_t*>(single.bytes+kWrapperTint)=0x80402010u;fadePct[ProducerTeammate]=0;paintCount=0;
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);
    Check(paintCount==1&&Near(paints[0].rgba[0],16/255.f)&&Near(paints[0].rgba[1],32/255.f)&&Near(paints[0].rgba[2],64/255.f)&&Near(paints[0].rgba[3],128/255.f),"fade 0 restores the native tint");
    fadePct[ProducerTeammate]=60;
    // Not live yet: tag kept, nothing painted; painted once live.
    *reinterpret_cast<int32_t*>(single.bytes+kWrapperState)=0;paintCount=0;
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);Check(paintCount==0&&IsTagged(single.bytes),"waiting wrapper keeps its tag");
    *reinterpret_cast<int32_t*>(single.bytes+kWrapperState)=kWrapperLive;
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);Check(paintCount==1,"painted once live");
    // Bad multi span: nothing painted, tag kept.
    *reinterpret_cast<uint8_t**>(multi.bytes+kWrapperRef+8)=multiRefs+kMultiStride+8;paintCount=0;
    HookUpdate(multi.bytes,nullptr,nullptr,nullptr);Check(paintCount==0&&IsTagged(multi.bytes),"odd multi span skipped");
    *reinterpret_cast<uint8_t**>(multi.bytes+kWrapperRef+8)=multiRefs+sizeof(multiRefs);
    // Identity change at the address: no paint, tag dropped.
    *reinterpret_cast<int32_t*>(single.bytes+kWrapperEffectId)=4999;paintCount=0;
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);Check(paintCount==0&&!IsTagged(single.bytes)&&fadeStats[Mismatch]==1,"changed effect id drops the tag");
    *reinterpret_cast<int32_t*>(single.bytes+kWrapperEffectId)=4001;
    // Manager finished with it (zero result): tag dropped, not painted.
    Note(&sref,ProducerTeammate);updateResult=0;paintCount=0;
    HookUpdate(single.bytes,nullptr,nullptr,nullptr);Check(paintCount==0&&!IsTagged(single.bytes)&&fadeStats[Finished]==1,"finished wrapper loses its tag");
    updateResult=1;
    // Destructor hooks drop the tag and always call the native destructor.
    Check(HookDtor<1>(multi.bytes,1)==multi.bytes&&dtorCalls[1]==1&&!IsTagged(multi.bytes)&&fadeStats[Destroyed]==1,"multi destructor drops the tag");
    Check(HookDtor<2>(trace.bytes,0)==trace.bytes&&dtorCalls[2]==1&&!IsTagged(trace.bytes),"trace destructor drops the tag");
    Check(HookDtor<0>(single.bytes,1)==single.bytes&&dtorCalls[0]==1,"untagged destructor passes through");
    Check(tagCount==0,"all tags gone");
    // Untagged updates are never painted; the update result passes through unchanged.
    updateResult=0x1234567800000001ull;paintCount=0;
    Check(HookUpdate(other.bytes,nullptr,nullptr,nullptr)==0x1234567800000001ull&&paintCount==0,"untagged update untouched, result preserved");
    updateResult=1;
    // Not a known wrapper class / unreadable result: refused.
    MakeWrapper(other,0,4004,0xffffffffu,kWrapperLive);*reinterpret_cast<uintptr_t*>(other.bytes)=0x1111;
    void* oref=other.bytes;Note(&oref,ProducerTeammate);Check(!IsTagged(other.bytes)&&fadeStats[Refused]==1,"unknown vtable refused");
    void* bad=reinterpret_cast<void*>(0x10);Note(&bad,ProducerTeammate);Check(tagCount==0&&fadeStats[Refused]==2,"unreadable result refused");
    // Source without a fade: not tagged; an enemy result clears an old tag at the same address.
    fadePct[ProducerLocal]=0;Note(&sref,ProducerLocal);Check(!IsTagged(single.bytes),"source without fade not tagged");
    Note(&sref,ProducerTeammate);Check(IsTagged(single.bytes),"retagged");
    Note(&sref,ProducerOther);Check(!IsTagged(single.bytes),"enemy result clears a stale tag");
    // Through the creator hooks: hide off, fade on.
    Reset(0,0);ResetTags();fadePct[ProducerTeammate]=40;
    MakeWrapper(single,0,4001,0xffffffffu,kWrapperLive);MakeWrapper(multi,1,4002,0xffffffffu,kWrapperLive);MakeWrapper(trace,2,4003,0xffffffffu,kWrapperLive);
    bulletResult=single.bytes;chrResult=multi.bytes;hitResult=trace.bytes;
    ref=nullptr;id=700;HookBullet(&mateBullet,&ref,&id,nullptr,nullptr);
    Check(ref==single.bytes&&IsTagged(single.bytes)&&!IsTagged(multi.bytes),"teammate bullet result tagged, nested chr not");
    id=kThunderWarningSfx;ref=nullptr;HookBullet(&mateBullet,&ref,&id,nullptr,nullptr);
    Check(ref==single.bytes&&!IsTagged(single.bytes),"thunder warning never faded (clears the stale tag)");
    id=700;
    ref=nullptr;HookBullet(&enemyBullet,&ref,&id,nullptr,nullptr);Check(!IsTagged(single.bytes),"enemy bullet at the same address untagged");
    ref=nullptr;c=701;HookChr(nullptr,&ref,&mate,&c,nullptr);Check(IsTagged(multi.bytes),"teammate chr result tagged");
    ref=nullptr;HookChr(nullptr,&ref,&local,&c,nullptr);Check(!IsTagged(multi.bytes),"own chr without own fade untagged");
    fadePct[ProducerLocal]=20;ref=nullptr;HookChr(nullptr,&ref,&local,&c,nullptr);Check(IsTagged(multi.bytes),"own chr with own fade tagged");
    *reinterpret_cast<void**>(hit+kHitSource)=&mate;ref=nullptr;HookHit(nullptr,&ref,nullptr,43,nullptr,hit);Check(IsTagged(trace.bytes),"teammate hit spark tagged");
    *reinterpret_cast<void**>(hit+kHitSource)=&invader;ref=nullptr;HookHit(nullptr,&ref,nullptr,43,nullptr,hit);Check(!IsTagged(trace.bytes),"enemy hit spark untagged");
    multiResult=multi.bytes;traceResult=trace.bytes;
    ref=nullptr;HookMulti(nullptr,&ref,&mateModel,nullptr,1,nullptr,0);Check(IsTagged(multi.bytes),"teammate multi result tagged");
    ref=nullptr;HookMulti(nullptr,&ref,&invaderModel,nullptr,1,nullptr,0);Check(!IsTagged(multi.bytes),"enemy multi untagged");
    ref=nullptr;HookTrace(nullptr,&ref,&mateModel,nullptr,1,nullptr);Check(IsTagged(trace.bytes),"teammate trail tagged");
    *reinterpret_cast<void**>(hit+kHitSource)=&mate;hitResult=single.bytes;
    ref=nullptr;HookHit2(nullptr,&ref,nullptr,46,nullptr,hit);Check(IsTagged(single.bytes),"teammate H2 spark tagged");
    // Level 3 creates nothing for the teammate, so nothing is tagged.
    Reset(3,0);ResetTags();fadePct[ProducerTeammate]=40;
    ref=nullptr;HookMulti(nullptr,&ref,&mateModel,nullptr,1,nullptr,0);Check(ref==nullptr&&tagCount==0,"level 3 + fade: teammate multi neither created nor tagged");
    // Hidden effects are never created, so never tagged.
    Reset(1,0);ResetTags();fadePct[ProducerTeammate]=40;
    ref=nullptr;id=702;HookBullet(&mateBullet,&ref,&id,nullptr,nullptr);Check(IsTagged(single.bytes),"first created + tagged");
    TagErase(single.bytes);ref=nullptr;HookBullet(&mateBullet,&ref,&id,nullptr,nullptr);Check(ref==nullptr&&!IsTagged(single.bytes),"hidden repeat not tagged");
    // Tag table: inserts, erases from the middle of probe chains, limit.
    Reset(0,0);ResetTags();
    static uint8_t arena[5000*16]{};
    bool allIn=true;for(int i=0;i<3000;++i)allIn&=TagInsert({arena+i*16,1,i,ProducerTeammate});
    Check(allIn&&tagCount==3000,"3000 tags inserted");
    for(int i=0;i<3000;i+=3)TagErase(arena+i*16);
    bool consistent=true;for(int i=0;i<3000;++i){TagEntry e{};const bool found=TagGet(arena+i*16,e);consistent&=(i%3==0)?!found:(found&&e.id==i);}
    Check(consistent&&tagCount==2000,"erase keeps every other tag reachable");
    for(int i=3000;i<5000;++i)TagInsert({arena+i*16,1,i,ProducerTeammate});
    Check(tagCount==static_cast<LONG>(kTagLimit),"table stops at its limit");
    for(int i=0;i<5000;++i)TagErase(arena+i*16);
    bool empty=true;for(const auto& t:tags)empty&=t.wrapper==nullptr;
    Check(tagCount==0&&empty,"table empties completely");
    // World pause: lease, replay of the native request block, refusals, expiry.
    Check(VirtualAlloc(image+(kPauseRequestRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit pause request page");
    Check(VirtualAlloc(image+(kRendManRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit rendman page");
    Check((kSfxManRva>>12)==(kSoundManRva>>12),"sfx and sound globals share a page");
    Check(VirtualAlloc(image+(kSfxManRva&~0xfffull),0x1000,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit sfx/sound page");
    Check(sizeof(kPauseEffectsBytes)==66&&sizeof(kPauseContextBytes)==26&&kPauseCallRva==kPauseContextRva+12,"pause guard sizes");
    originalDecide=FakeDecide;rendPause=FakeRendPause;
    static uint8_t pauseMan[16]{},rendMan[16]{},sfxMan[0x100]{},soundMan[0x200]{};
    *reinterpret_cast<void**>(image+kRendManRva)=rendMan;*reinterpret_cast<void**>(image+kSfxManRva)=sfxMan;*reinterpret_cast<void**>(image+kSoundManRva)=soundMan;
    auto* request=image+kPauseRequestRva;
    const auto resetPause=[&]{*request=0;sfxMan[kSfxPause]=0;soundMan[kSoundPause]=0;decideCalls=0;rendCalls=0;};
    Check(GetWorldPause()==-1&&SetWorldPause(1)==0,"pause: hook not in -> 0 / -1");
    SetWorldPause(0);pauseReady=1;
    Check(SetWorldPause(2)==-1&&SetWorldPause(-1)==-1,"pause: invalid values");
    resetPause();HookPauseDecide(pauseMan);
    Check(decideCalls==1&&*request==0&&rendCalls==0&&pauseMan[kPauseActive]==0&&GetWorldPause()==0,"pause: no lease, native only");
    Check(SetWorldPause(1)==1,"pause: lease taken");
    resetPause();HookPauseDecide(pauseMan);
    Check(decideCalls==1&&*request==1&&rendCalls==1&&sfxMan[kSfxPause]==1&&soundMan[kSoundPause]==1&&pauseMan[kPauseActive]==1&&GetWorldPause()==1,"pause: replays the whole block");
    resetPause();fakeNow+=2000;SetWorldPause(1);fakeNow+=2000;HookPauseDecide(pauseMan);
    Check(*request==1&&GetWorldPause()==1,"pause: renewed lease holds past 3 s from the first call");
    resetPause();nativeMenuPause=true;HookPauseDecide(pauseMan);
    Check(*request==0&&rendCalls==0&&GetWorldPause()==2,"pause: native pause already holds, no second request");
    nativeMenuPause=false;pauseMan[kPauseBlocked]=1;resetPause();HookPauseDecide(pauseMan);
    Check(*request==0&&rendCalls==0&&pauseMan[kPauseActive]==0&&GetWorldPause()==3,"pause: native block flag refuses");
    pauseMan[kPauseBlocked]=0;*reinterpret_cast<void**>(world+kWorldLocalPlayer)=nullptr;resetPause();HookPauseDecide(pauseMan);
    Check(*request==0&&GetWorldPause()==4,"pause: no local player refuses");
    *reinterpret_cast<void**>(world+kWorldLocalPlayer)=&local;
    *reinterpret_cast<void**>(image+kRendManRva)=nullptr;*reinterpret_cast<void**>(image+kSfxManRva)=nullptr;*reinterpret_cast<void**>(image+kSoundManRva)=nullptr;
    resetPause();HookPauseDecide(pauseMan);
    Check(*request==1&&rendCalls==0&&pauseMan[kPauseActive]==1&&GetWorldPause()==1,"pause: missing managers skipped, request still set");
    *reinterpret_cast<void**>(image+kRendManRva)=rendMan;*reinterpret_cast<void**>(image+kSfxManRva)=sfxMan;*reinterpret_cast<void**>(image+kSoundManRva)=soundMan;
    resetPause();fakeNow+=kPauseLeaseMs;HookPauseDecide(pauseMan);
    Check(*request==0&&pauseMan[kPauseActive]==0&&GetWorldPause()==0,"pause: lapsed lease resumes");
    SetWorldPause(1);resetPause();HookPauseDecide(pauseMan);Check(GetWorldPause()==1,"pause: retaken");
    SetWorldPause(0);resetPause();HookPauseDecide(pauseMan);
    Check(*request==0&&rendCalls==0&&pauseMan[kPauseActive]==0&&GetWorldPause()==0,"pause: released resumes next frame");
    *reinterpret_cast<void**>(image+kWorldGlobalRva)=nullptr;SetWorldPause(1);resetPause();HookPauseDecide(pauseMan);
    Check(*request==0&&GetWorldPause()==4,"pause: no world refuses");
    *reinterpret_cast<void**>(image+kWorldGlobalRva)=world;SetWorldPause(0);HookPauseDecide(pauseMan);
    // ---- 艾德雷 strike frame watch
    {
        static FakeEntity adel{chrVtable,0x10000060};
        Reset(0,0);adelReady=1;watchClockUs=FakeWatchClock;stormLines=0;stormOpen=0;stormRequest=0;lastFrameUs=0;
        void* out=nullptr;int fx=0;const int chrBefore=chrCalls;
        auto frame=[&](ULONGLONG step){fakeWatchUs+=step;HookPauseDecide(pauseMan);};
        frame(16667);frame(16667);frame(120000);   // a 120 ms frame before the strike
        fx=675157;HookChr(sfxMan,&out,&adel,&fx,nullptr);
        Check(stormRequest==0&&stormCounts[57]==0,"adel: nothing counted before the strike");
        fx=kAdelStrike;HookChr(sfxMan,&out,&adel,&fx,nullptr);
        Check(stormRequest==1&&stormCounts[56]==1,"adel: enemy strike requests a window");
        fx=675157;HookChr(sfxMan,&out,&local,&fx,nullptr);
        Check(stormCounts[57]==0,"adel: local player's c7510 effect ignored");
        frame(16667);
        Check(stormOpen==1&&Near(static_cast<float>(storm.beforeMs),120.f),"adel: window open, earlier worst frame kept apart");
        bulletDepth=1;for(int i=0;i<3;++i){fx=675157;HookChr(sfxMan,&out,&adel,&fx,nullptr);}bulletDepth=0;
        fx=kAdelStrike;HookChr(sfxMan,&out,&adel,&fx,nullptr);
        fx=1234;HookChr(sfxMan,&out,&adel,&fx,nullptr);
        Check(stormCounts[57]==3&&stormInBullet==3&&stormCounts[56]==2&&stormRequest==0,"adel: counted inside BulletSfx, second strike joins the window");
        Check(chrCalls==chrBefore+8,"adel: every creator call still reaches the game");
        frame(16667);frame(2500000);
        Check(Near(static_cast<float>(storm.maxMs),2500.f)&&storm.over50==1&&Near(static_cast<float>(storm.stallMs),2500.f),"adel: stall measured");
        while(stormOpen)frame(16667);
        Check(stormLines==1&&storm.frames>400&&Near(static_cast<float>(storm.maxMs),2500.f),"adel: window closes after 10 s and reports");
        bool zero=stormInBullet==0;for(const auto& c:stormCounts)zero=zero&&c==0;
        Check(zero,"adel: counts cleared by the report");
        stormLines=kStormLines;fx=kAdelStrike;HookChr(sfxMan,&out,&adel,&fx,nullptr);frame(16667);
        Check(stormOpen==0&&stormRequest==0&&stormCounts[56]==0,"adel: line cap stops new windows");
        adelReady=0;fx=kAdelStrike;HookChr(sfxMan,&out,&adel,&fx,nullptr);
        Check(stormRequest==0,"adel: off when the pause hook is missing");
        stormLines=0;watchClockUs=QpcUs;
    }
    // ---- hide by source: synthetic param tables in the repository, bullets with request ids
    {
        Reset(0,0);
        static FakeTable atkPc,atkNpc,bulletT,behaviorPc,behaviorNpc,magicT,spEffectT,bulletMoved,goodsT;
        const uint32_t atkIds[4]={100,112000,122000,123000};
        uint8_t* atk=MakeTable(atkPc,"ATK_PARAM_ST",atkIds,4,0x1d0);
        TableRow(atk,1)[kAtkSubCategory[2]]=112;TableRow(atk,2)[kAtkSubCategory[0]]=122;TableRow(atk,3)[kAtkSubCategory[4]]=123;
        TableRow(atk,0)[kAtkSubCategory[1]]=130;
        const uint32_t npcIds[1]={1};
        uint8_t* atkN=MakeTable(atkNpc,"ATK_PARAM_ST",npcIds,1,0x1d0);
        // 1000 normal root -> 1001; 2000 weapon skill root -> 2001; 3000 SpEffect shot -> 3001; 4000 spell -> 4001;
        // 4100/4102 a replaceCategory spell and its variant; 6000 cocktail (122 + spell) -> 6001; 8000 untraced; 8500 ult.
        const uint32_t bulletIds[14]={1000,1001,2000,2001,3000,3001,4000,4001,4100,4102,6000,6001,8000,8500};
        const int32_t bulletAtk[14]={100,100,112000,100,100,100,100,100,100,100,122000,100,100,123000};
        const int32_t bulletHit[14]={1001,-1,2001,-1,3001,-1,-1,-1,-1,-1,6001,-1,-1,-1};
        const int32_t bulletInterval[14]={-1,-1,-1,-1,-1,-1,4001,-1,-1,-1,-1,-1,-1,-1};
        uint8_t* bullets=MakeTable(bulletT,"BULLET_PARAM_ST",bulletIds,14,0x150);
        for(int r=0;r<14;++r){
            uint8_t* row=TableRow(bullets,r);
            *reinterpret_cast<int32_t*>(row+kRowAtkId)=bulletAtk[r];*reinterpret_cast<int32_t*>(row+kRowHitBullet)=bulletHit[r];
            *reinterpret_cast<int32_t*>(row+kRowIntervalBullet)=bulletInterval[r];*reinterpret_cast<float*>(row+kRowLife)=1.f;
        }
        auto bulletRow=[&](uint32_t id){for(int r=0;r<14;++r)if(bulletIds[r]==id)return static_cast<const uint8_t*>(TableRow(bullets,r));return static_cast<const uint8_t*>(nullptr);};
        // 5000 normal (-> 1000), 5100 skill (-> 2000), 7000 SpEffect shot (-> 3000), 7100 SpEffect ult (-> 8500), 7200 SpEffect attack.
        const uint32_t behaviorIds[5]={5000,5100,7000,7100,7200};
        const int32_t behaviorRef[5]={1000,2000,3000,8500,100};
        uint8_t* behaviors=MakeTable(behaviorPc,"BEHAVIOR_PARAM_ST",behaviorIds,5,0x20);
        for(int r=0;r<5;++r){uint8_t* row=TableRow(behaviors,r);row[kBehaviorRefType]=r==4?0:kRefBullet;*reinterpret_cast<int32_t*>(row+kBehaviorRefId)=behaviorRef[r];}
        uint8_t* behaviorsN=MakeTable(behaviorNpc,"BEHAVIOR_PARAM_ST",npcIds,1,0x20);
        const uint32_t magicIds[3]={9000,9001,9002};
        uint8_t* magic=MakeTable(magicT,"MAGIC_PARAM_ST",magicIds,3,0xb0);
        {
            uint8_t* m0=TableRow(magic,0);
            m0[kMagicRefCategory[0]]=2;*reinterpret_cast<int32_t*>(m0+kMagicRefId[0])=3000;   // a SpEffect ref is not a bullet
            m0[kMagicRefCategory[1]]=kRefBullet;*reinterpret_cast<int32_t*>(m0+kMagicRefId[1])=4000;
            uint8_t* m1=TableRow(magic,1);m1[kMagicReplaceCategory]=1;
            m1[kMagicRefCategory[0]]=kRefBullet;*reinterpret_cast<int32_t*>(m1+kMagicRefId[0])=4100;
            uint8_t* m2=TableRow(magic,2);
            m2[kMagicRefCategory[9]]=kRefBullet;*reinterpret_cast<int32_t*>(m2+kMagicRefId[9])=6000;
        }
        const uint32_t spEffectIds[5]={50,51,52,53,54};
        const int32_t spEffectBehavior[5]={7000,7100,7200,99999,7000};
        uint8_t* spEffects=MakeTable(spEffectT,"SP_EFFECT_PARAM_ST",spEffectIds,5,0xa0);
        for(int r=0;r<5;++r)*reinterpret_cast<int32_t*>(TableRow(spEffects,r)+kSpEffectBehavior)=spEffectBehavior[r];
        alignas(16) static uint8_t repo[0x88+0x48*16]{},res[16][0x90]{},cap[16][0x90]{};
        auto place=[&](int slot,const uint8_t* table){
            *reinterpret_cast<uint32_t*>(repo+0x80+0x48*slot)=1;*reinterpret_cast<void**>(repo+0x88+0x48*slot)=res[slot];
            *reinterpret_cast<void**>(res[slot]+0x80)=cap[slot];*reinterpret_cast<const void**>(cap[slot]+0x80)=table;
        };
        place(kSlotAtkNpc,atkN);place(kSlotAtkPc,atk);place(kSlotBullet,bullets);place(kSlotBehavior,behaviorsN);
        place(kSlotBehaviorPc,behaviors);place(kSlotMagic,magic);place(kSlotSpEffect,spEffects);
        const uint32_t goodsIds[]={300,390,1700,3500,3600,2001710,2003200};
        uint8_t* goods=MakeTable(goodsT,"EQUIP_PARAM_GOODS_ST",goodsIds,7,0xe0);
        const uint8_t anims[]={3,42,17,90,3,22,2};
        for(int r=0;r<7;++r){
            uint8_t* row=TableRow(goods,r);
            row[r==6?kGoodsAltCategory:kGoodsCategory]=r==4?2:kRefBullet;
            row[kGoodsUseAnim]=anims[r];
        }
        place(kSlotGoods,goods);
        *reinterpret_cast<void**>(image+kRepoRva)=repo;

        // Tables and maps.
        SourceTables t{};itemReady=1;familyReady=1;
        place(kSlotGoods,magic);
        Check(ReadSourceTables(t)&&!t.goods,"sources: mismatched goods type leaves old tables usable");
        place(kSlotGoods,goods);itemReady=-1;
        Check(ReadSourceTables(t)&&!t.goods,"sources: optional item guard failure independent");
        itemReady=1;
        Check(ReadSourceTables(t)&&t.atk==atk&&t.bullet==bullets&&t.behavior==behaviors&&t.magic==magic&&t.spEffect==spEffects,"sources: repository slots");
        place(kSlotAtkNpc,atk);Check(!ReadSourceTables(t),"sources: AtkParam_Pc must differ from AtkParam_Npc");place(kSlotAtkNpc,atkN);
        place(kSlotMagic,spEffects);Check(!ReadSourceTables(t),"sources: slot type checked");place(kSlotMagic,magic);
        sourceReady=1;sourceLive=nullptr;sourceBuilds=0;sampleCount=0;samplesLogged=0;
        for(auto& m:sourceMask)m=0;
        RefreshSources();Check(sourceLive==nullptr,"sources: nothing built while every mask is off");
        Check(!Active(),"sources: masks off keep the hooks idle");
        Check(SetEffectSources(128,0)==-1&&SetEffectSources(0,128)==-1&&SetEffectSources(-1,0)==-1&&
              SetEffectSources(0,-1)==-1&&!SourceMasksOn(),"sources: invalid masks rejected");
        Check(SetEffectSources(127,127)==1&&sourceMask[ProducerLocal]==127&&sourceMask[ProducerTeammate]==127,"sources: seven bits accepted");
        Check(SetEffectSources(0,128)==-1&&sourceMask[ProducerTeammate]==127,"sources: invalid mask does not partially change other column");
        SetEffectSources(64,0);RefreshSources();
        Check(!sourceLive&&Active()&&ModelActive(),"sources: family alone independent of param maps");
        Check(SetEffectSources(2,1)==1&&sourceMask[ProducerTeammate]==2&&sourceMask[ProducerLocal]==1&&externalSources==1,"sources: masks stored");
        Check(!Active(),"sources: inactive until the maps exist");
        RefreshSources();
        const SourceMaps* m=sourceLive;
        Check(m!=nullptr&&sourceBuilds==1&&Active(),"sources: built on the Control thread once a mask is on");
        Check(m->tables.goods==goods&&m->thrownCount==5&&IsThrown(*m,300)&&IsThrown(*m,390)&&IsThrown(*m,1700)&&
              IsThrown(*m,2001710)&&IsThrown(*m,2003200)&&!IsThrown(*m,3500)&&!IsThrown(*m,3600),"sources: thrown goods index filters category and use animation");
        Check(m->own==3&&m->behaviorCount==4&&m->passiveBehaviors==2&&m->spellRoots==4&&m->dropped==0,"sources: map counts");
        Check(FindBehavior(*m,5100)==SourceArt&&FindBehavior(*m,7100)==SourceUlt&&FindBehavior(*m,7000)==SourcePassive&&
              FindBehavior(*m,7200)==SourcePassive&&FindBehavior(*m,5000)==SourceNone&&FindBehavior(*m,99999)==SourceNone,"sources: behaviors");
        auto graph=[&](uint32_t id){const RowSource* e=FindRow(*m,bulletRow(id));return e?e->graph:255;};
        Check(graph(2001)==SourceArt&&graph(3001)==SourcePassive&&graph(4001)==SourceSpell&&graph(4102)==SourceSpell&&
              graph(6001)==SourceSkill&&graph(8500)==SourceUlt&&graph(1001)==255&&graph(8000)==255,"sources: param graph");
        RefreshSources();Check(sourceLive==m&&sourceBuilds==1,"sources: same tables, no rebuild");

        // Classification.
        int32_t states[2]={0,1};
        auto shoot=[&](FakeEntity& e,uint32_t rowId,int32_t behavior,int32_t magicId,int32_t direct=-1,int32_t origin=-1){
            SetBulletRow(e,rowId?states:nullptr,1,1,rowId?bulletRow(rowId):nullptr);
            auto* b=reinterpret_cast<uint8_t*>(&e);
            *reinterpret_cast<int32_t*>(b+kBulletBehavior)=behavior;*reinterpret_cast<int32_t*>(b+kBulletMagic)=magicId;
            *reinterpret_cast<int32_t*>(b+kBulletBehavior+4)=static_cast<int32_t>(rowId);
            *reinterpret_cast<int32_t*>(b+kBulletGoods)=direct;*reinterpret_cast<int32_t*>(b+kBulletOriginGoods)=origin;
        };
        auto of=[&](FakeEntity& e,Producer p){return SourceOf(*m,reinterpret_cast<const uint8_t*>(&e),p);};
        shoot(localBullet,1000,5000,-1);Check(of(localBullet,ProducerLocal)==SourceNone,"sources: normal attack");
        shoot(localBullet,1001,5000,-1);Check(of(localBullet,ProducerLocal)==SourceNone,"sources: normal attack's spawned bullet");
        shoot(localBullet,2000,5100,-1);Check(of(localBullet,ProducerLocal)==SourceArt,"sources: weapon skill by its own tag");
        shoot(localBullet,2001,5100,-1);Check(of(localBullet,ProducerLocal)==SourceArt,"sources: weapon skill child by the kept behavior");
        shoot(localBullet,3000,7000,-1);Check(of(localBullet,ProducerLocal)==SourcePassive,"sources: SpEffect shot");
        shoot(localBullet,3001,7000,-1);Check(of(localBullet,ProducerLocal)==SourcePassive,"sources: SpEffect shot's child");
        shoot(localBullet,8500,7100,-1);Check(of(localBullet,ProducerLocal)==SourceUlt,"sources: tags beat the SpEffect origin");
        shoot(localBullet,0,7100,-1);Check(of(localBullet,ProducerLocal)==SourceUlt,"sources: behavior without a row");
        shoot(localBullet,1000,424242,-1);Check(of(localBullet,ProducerLocal)==SourceNone,"sources: unknown behavior stays none");
        shoot(localBullet,4000,-1,9000);Check(of(localBullet,ProducerLocal)==SourceSpell,"sources: spell by Magic id");
        shoot(localBullet,4001,-1,-1);Check(of(localBullet,ProducerLocal)==SourceSpell,"sources: spell child by the graph");
        shoot(localBullet,4102,-1,-1);Check(of(localBullet,ProducerLocal)==SourceSpell,"sources: replaceCategory variant");
        shoot(localBullet,6000,-1,9002);Check(of(localBullet,ProducerLocal)==SourceSkill,"sources: cocktail = character skill");
        shoot(localBullet,6001,-1,-1);Check(of(localBullet,ProducerLocal)==SourceSkill,"sources: cocktail child");
        shoot(localBullet,8000,-1,-1);Check(of(localBullet,ProducerLocal)==SourcePassive,"sources: untraced own shot = other");
        shoot(mateBullet,8000,-1,-1);Check(of(mateBullet,ProducerTeammate)==SourceNone,"sources: untraced teammate shot stays none");
        shoot(mateBullet,4001,-1,-1);Check(of(mateBullet,ProducerTeammate)==SourceSpell,"sources: teammate spell child without ids");
        shoot(mateBullet,3001,-1,-1);Check(of(mateBullet,ProducerTeammate)==SourcePassive,"sources: teammate SpEffect child without ids");
        shoot(localBullet,0,-1,-1);Check(of(localBullet,ProducerLocal)==SourceNone,"sources: no row, no ids");
        Check(SourceOf(*m,reinterpret_cast<const uint8_t*>(0x10),ProducerLocal)==SourceNone,"sources: garbage bullet survives SEH");

        // Hooks: teammates hide spells (2), self hides potential/other (1).
        for(auto& n:sourceHidden)n=0;for(auto& n:sourceKept)n=0;
        bulletCalls=0;hitCalls=0;int sfx=530000;void* out=nullptr;
        shoot(localBullet,3000,7000,-1);out=reinterpret_cast<void*>(0x77);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==nullptr&&bulletCalls==0&&sourceHidden[SourcePassive]==1,"sources hook: own SpEffect shot not created");
        shoot(localBullet,4000,-1,9000);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==1&&sourceKept[SourceSpell]==1,"sources hook: own spell kept");
        shoot(mateBullet,4001,-1,-1);out=reinterpret_cast<void*>(0x77);HookBullet(&mateBullet,&out,&sfx,nullptr,nullptr);
        Check(out==nullptr&&bulletCalls==1&&sourceHidden[SourceSpell]==1,"sources hook: teammate spell child not created");
        shoot(mateBullet,3001,-1,-1);HookBullet(&mateBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==2,"sources hook: teammate SpEffect shot kept (not in their mask)");
        shoot(localBullet,3000,7000,-1);sfx=kThunderWarningSfx;HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==3,"sources hook: 天雷 warning stays");
        sfx=530000;shoot(enemyBullet,3000,7000,-1);HookBullet(&enemyBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&bulletCalls==4,"sources hook: enemies untouched");
        uint8_t hitRecord[kHitSource+8]{};
        shoot(mateBullet,4001,-1,-1);*reinterpret_cast<void**>(hitRecord+kHitSource)=&mateBullet;
        out=reinterpret_cast<void*>(0x77);HookHit(nullptr,&out,nullptr,900,nullptr,hitRecord);
        Check(out==nullptr&&hitCalls==0&&sourceHidden[SourceSpell]==2,"sources hook: teammate spell hit spark not created");
        *reinterpret_cast<void**>(hitRecord+kHitSource)=&mate;HookHit(nullptr,&out,nullptr,900,nullptr,hitRecord);
        Check(out==hitResult&&hitCalls==1,"sources hook: character hits untouched");
        shoot(localBullet,1000,5000,-1);*reinterpret_cast<void**>(hitRecord+kHitSource)=&localBullet;HookHit(nullptr,&out,nullptr,900,nullptr,hitRecord);
        Check(out==hitResult&&hitCalls==2,"sources hook: normal attack hit kept");
        Check(sampleCount==4,"sources: distinct bullet effects sampled (hits, enemies, 天雷 not)");
        LogSamples();Check(samplesLogged==4,"sources: samples drained");

        // Same anonymous row, different creators. Only a hand throw carries Goods through a split.
        shoot(localBullet,8000,-1,-1,300,300);
        Check(of(localBullet,ProducerLocal)==SourceItem,"items: pot directly thrown");
        HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&sourceKept[SourceItem]==1,"items: own throw escapes passive hide");
        shoot(localBullet,8000,-1,-1,-1,300);
        HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&sourceKept[SourceItem]==2,"items: split pot escapes passive hide");
        Check(samples[sampleCount-1].goods==-1&&samples[sampleCount-1].originGoods==300,"items: both Goods copies sampled");
        shoot(localBullet,8000,-1,-1);
        HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(!out&&of(localBullet,ProducerLocal)==SourcePassive,"items: Craftsman child on the same row remains passive");
        shoot(localBullet,8000,-1,-1,3500,3500);Check(of(localBullet,ProducerLocal)==SourcePassive,"items: perfume not thrown");
        shoot(localBullet,2000,-1,-1,300,300);Check(of(localBullet,ProducerLocal)==SourceArt,"items: row tag wins");
        shoot(localBullet,8000,5100,-1,-1,300);Check(of(localBullet,ProducerLocal)==SourceArt,"items: behavior wins");
        shoot(localBullet,4000,-1,9000,300,300);Check(of(localBullet,ProducerLocal)==SourceSpell,"items: Magic id wins");
        shoot(localBullet,4001,-1,-1,-1,300);Check(of(localBullet,ProducerLocal)==SourceItem,"items: carried Goods identifies actual throw on shared row");
        shoot(localBullet,4001,-1,-1);Check(of(localBullet,ProducerLocal)==SourceSpell,"items: split spell on shared row stays spell");
        shoot(mateBullet,8000,-1,-1);Check(of(mateBullet,ProducerTeammate)==SourceNone,"items: missing network evidence stays unknown");
        shoot(enemyBullet,8000,-1,-1,300,300);
        for(int self=0;self<2;++self){
            SetEffectSources(self?0:32,self?32:0);
            for(auto* b:{&localBullet,&mateBullet,&enemyBullet}){
                const bool hide=b==(self?&localBullet:&mateBullet);
                for(bool split:{false,true}){
                    shoot(*b,8000,-1,-1,split?-1:1700,split?1700:-1);
                    *reinterpret_cast<void**>(hitRecord+kHitSource)=b;
                    out=reinterpret_cast<void*>(0x77);HookBullet(b,&out,&sfx,nullptr,nullptr);
                    Check(out==(hide?nullptr:bulletResult),"items: direct/split flight, column and enemy");
                    out=reinterpret_cast<void*>(0x77);HookHit(nullptr,&out,nullptr,900,nullptr,hitRecord);
                    Check(out==(hide?nullptr:hitResult),"items: hit spark");
                    out=reinterpret_cast<void*>(0x77);HookHit2(nullptr,&out,nullptr,900,nullptr,hitRecord);
                    Check(out==(hide?nullptr:hitResult),"items: second hit spark");
                }
            }
        }
        Check(sourceHidden[SourceItem]==12&&sourceKept[SourceItem]==14,"items: direct and child counters, enemies excluded");
        SetEffectSources(0,0);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&!Active(),"items: off keeps original");
        TestFamily(world,list);
        SetEffectSources(2,1);

        // A moved table rebuilds into the other buffer; guards off or masks off stop it.
        memcpy(&bulletMoved,&bulletT,sizeof(FakeTable));
        place(kSlotBullet,bulletMoved.bytes+0x40);RefreshSources();
        Check(sourceLive!=m&&sourceBuilds==2&&sourceLive->tables.bullet==bulletMoved.bytes+0x40,"sources: table moved, rebuilt");
        place(kSlotBullet,bullets);RefreshSources();Check(sourceLive==m&&sourceBuilds==3,"sources: buffers alternate");
        sourceReady=-1;shoot(localBullet,3000,7000,-1);HookBullet(&localBullet,&out,&sfx,nullptr,nullptr);
        Check(out==bulletResult&&SetEffectSources(2,1)==0&&!Active(),"sources: guards off hide nothing");
        sourceReady=1;Check(SetEffectSources(0,0)==1&&!Active(),"sources: all masks off is inactive");
        sourceLive=nullptr;externalSources=0;
        SetBulletRow(localBullet,nullptr,0,0,nullptr);SetBulletRow(mateBullet,nullptr,0,0,nullptr);
    }
    printf("PASS %d effect option checks (synthetic objects); not gameplay acceptance\n",checks);
    return 0;
}
#endif
