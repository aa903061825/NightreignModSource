
// Two volleys of seven rise (Bullet 1267056 / 1267058, no damage) and each orb ends in a homing one (1267057 / 1267059). A child
// inherits its parent's target, and the parent only has one when the player is locked on: with FollowType 0 the row's own
// search never runs, and auto-homing (0x1403F4F10) wants the enemy in front of him. Without a target they flew off and expired.
//  - The rise: no target -> the nearest enemy, so the volley leans that way and the create packet tells teammates' games.
//  - Each homing orb: a lock-on (or what the packet said) is kept while that enemy lives; otherwise the enemies around him share
//    the orbs, nearest first.
//  - Enemies = the game's own lock-on candidates; those it does not list (behind the camera) come from the world's character sets.
//  - The echo of 残影释放 fires both volleys again .6 s later (Core EchoRelease.h, rows of its own): the same rules, a cast of its own.
//    Core fires them without a target, so they take over the lock-on of the volley they repeat.
// Every cast leaves two lines in the log: where the orbs were born, whom they were given and where they ended.

// Pure part first (self-tested by WolfOrbsTests.cpp with WOLF_ORBS_LOGIC_ONLY); the runtime part is included by LionVolley.cpp
// inside its anonymous namespace.
namespace wolf_orbs {
constexpr int kRiseA=1267056,kHomeA=1267057,kRiseB=1267058,kHomeB=1267059;
constexpr int kEchoRiseA=209831239,kEchoRiseB=209831240,kEchoHomeA=209833208,kEchoHomeB=209833209;
constexpr bool Echo(int id) noexcept {return id==kEchoRiseA||id==kEchoRiseB||id==kEchoHomeA||id==kEchoHomeB;}
constexpr bool Rise(int id) noexcept {return id==kRiseA||id==kRiseB||id==kEchoRiseA||id==kEchoRiseB;}
constexpr bool Home(int id) noexcept {return id==kHomeA||id==kHomeB||id==kEchoHomeA||id==kEchoHomeB;}
constexpr unsigned kOrbs=14,kMost=24;
constexpr float kReach=30.f,kReachUnseen=20.f,kReachUp=12.f;   // metres from him; kReachUp = height apart

struct Enemy {uint64_t handle;float pos[3];float d2;};
struct List {
    Enemy at[kMost];unsigned n=0;
    // nearest first, each enemy once, the farthest falls out
    void Add(uint64_t handle,const float* pos,const float* self,float reach) noexcept {
        const float x=pos[0]-self[0],y=pos[1]-self[1],z=pos[2]-self[2],d2=x*x+y*y+z*z;
        if(!(d2<=reach*reach)||y>kReachUp||y<-kReachUp)return;   // !(<=) also drops a NaN
        for(unsigned i=0;i<n;++i)if(at[i].handle==handle)return;
        unsigned i=n<kMost?n++:kMost-1;
        if(i==kMost-1&&n==kMost&&at[i].handle&&at[i].d2<=d2)return;
        for(;i>0&&at[i-1].d2>d2;--i)at[i]=at[i-1];
        at[i]={handle,{pos[0],pos[1],pos[2]},d2};
    }
};
// What a homing orb gets: 0 = leave it as it is.
constexpr uint64_t Choose(uint64_t locked,bool lockedLives,const uint64_t* enemies,unsigned n,unsigned turn) noexcept {
    if(locked&&lockedLives)return 0;
    return n?enemies[turn%n]:0;
}
// Teams that fight him by the game's relation table, less its own friends (8, 12: as the summons' search does).
constexpr bool Friend(uint8_t team) noexcept {return team==0||team==1||team==2||team==4||team==8||team==12||team==47;}

#ifndef WOLF_ORBS_LOGIC_ONLY
constexpr uintptr_t kWorldGlobal=0x3c0f0a8,kSets=0x170b8,kSetVt=0x2c15d70,kFieldSetVt=0x2c19b48,kRelations=0x398d410,kHostile=0x398d3f8;
constexpr unsigned kGroups=0x85,kTeams=81;
constexpr uintptr_t kTeam=0x74,kModel=0x1b0,kPhysics=0x60,kHp=0x140,kEmitterBulletId=0x334,kEmitterOwner=0x340,kBulletId=0xa4,kBulletPos=0x10,kBulletOwnerHandle=0xb0;
constexpr int kMarkerModel=100;   // tables, signs and event markers are EnemyIns with model c0100
bool ready=false;

bool Guard() noexcept {
    __try {
        const auto* t=reinterpret_cast<const uintptr_t*>(gameBase+kRelations);const uintptr_t hostile=gameBase+kHostile;
        return ready=t[1*kTeams+6]==hostile&&t[1*kTeams+7]==hostile&&t[1*kTeams+1]!=hostile&&t[1*kTeams+47]!=hostile;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool Lives(const void* chr) noexcept {
    if(!chr)return false;
    const auto* modules=Read<const uint8_t*>(chr,kChrModules);if(!modules)return false;
    const auto* data=Read<const uint8_t*>(modules,0);return data&&Read<int>(data,kHp)>0;
}
bool Fights(const void* me,const void* chr) noexcept {
    const uint8_t a=Read<uint8_t>(me,kTeam),b=Read<uint8_t>(chr,kTeam);
    if(!ready||a>=kTeams||b>=kTeams)return IsEnemy(const_cast<void*>(chr))&&!Friend(b);
    return !Friend(b)&&reinterpret_cast<const uintptr_t*>(gameBase+kRelations)[a*kTeams+b]==gameBase+kHostile;
}
void Consider(List& list,void* owner,void* chr,uint64_t handle,const float* self,float reach) noexcept {
    __try {   // one that is still loading must not cost the others their orbs
        if(!chr||chr==owner||!Usable(handle)||!Read<void*>(chr,kPhysics)||!Lives(chr)||!Fights(owner,chr))return;
        alignas(16) float pos[4]{};chrPosition(chr,pos);list.Add(handle,pos,self,reach);
    } __except(EXCEPTION_EXECUTE_HANDLER){}
}
// listed = how many of them the game's own search had
unsigned Find(void* owner,const float* self,List& list) noexcept {
    auto* modules=Read<uint8_t*>(owner,kChrModules);auto* search=modules?Read<uint8_t*>(modules,kModTargetSearch):nullptr;
    if(search){
        auto** it=Read<uint8_t**>(search,kSearchBegin);auto** end=Read<uint8_t**>(search,kSearchEnd);
        if(it&&end>=it&&end-it<=512)for(;it!=end;++it){
            if(!*it)continue;
            const uint64_t handle=Read<uint64_t>(*it,kCandHandle);if(Usable(handle))Consider(list,owner,resolve(handle),handle,self,kReach);
        }
    }
    const unsigned listed=list.n;
    const auto* world=ready?*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobal):nullptr;
    if(world)for(unsigned g=0;g<kGroups;++g){
        const auto* set=Read<const uint8_t*>(world,kSets+g*8);if(!set)continue;
        const uintptr_t vt=Read<uintptr_t>(set,0);if(vt!=gameBase+kSetVt&&vt!=gameBase+kFieldSetVt)continue;
        const unsigned count=Read<unsigned>(set,0x10);const auto* table=Read<const uint8_t*>(set,0x18);if(!table||count>4096)continue;
        for(unsigned i=0;i<count;++i){
            void* chr=Read<void*>(table,static_cast<uintptr_t>(i)*16);
            if(IsEnemy(chr)&&Read<int>(chr,kModel)!=kMarkerModel)Consider(list,owner,chr,Read<uint64_t>(chr,kChrHandle),self,kReachUnseen);
        }
    }
    return listed;
}
uint64_t Inherited(const uint8_t* request) noexcept {
    const uint8_t* first=Read<uint8_t*>(request,kReqTargetBegin);
    return first&&first!=Read<uint8_t*>(request,kReqTargetEnd)&&first[kTargetKind]==kTargetChr?Read<uint64_t>(first,kTargetHandle):0;
}

struct Cast {
    uint64_t owner,locked,first,seen[kMost];ULONGLONG at;unsigned seenCount,listed,turn,kept,given,none,risen,born,ended;
    float self[3],rise[3],way[2],birth[kOrbs],endNear[kOrbs],endUp[kOrbs],endAt[kOrbs];bool said,echo;
};
Cast casts[8]{};
SRWLOCK lock=SRWLOCK_INIT;
struct Hold {Hold() noexcept {AcquireSRWLockExclusive(&lock);}~Hold(){ReleaseSRWLockExclusive(&lock);}};
constexpr ULONGLONG kCastMs=12000,kVolleyMs=700;   // rise 1.7 s + flight 8 s; the second volley comes .03 s after the first
Cast* Latest(uint64_t owner,bool echo,ULONGLONG now) noexcept {   // under the lock
    Cast* best=nullptr;for(auto& c:casts)if(c.owner==owner&&c.echo==echo&&now-c.at<kCastMs&&(!best||c.at>best->at))best=&c;return best;
}
Cast& Open(uint64_t owner,bool echo,ULONGLONG now) noexcept {
    Cast* old=&casts[0];for(auto& c:casts)if(c.at<old->at)old=&c;
    *old=Cast{};old->owner=owner;old->echo=echo;old->at=now;return *old;
}
void OnRise(uint8_t* request) noexcept {
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);void* owner=Usable(handle)?resolve(handle):nullptr;if(!owner)return;
    alignas(16) float self[4]{};chrPosition(owner,self);
    const bool echo=Echo(Read<int>(request,kReqBulletId));const ULONGLONG now=GetTickCount64();uint64_t locked=Inherited(request);
    if(echo&&!locked){
        {Hold hold;if(const Cast* first=Latest(handle,false,now))locked=first->locked;}
        if(locked&&(!Lives(resolve(locked))||!SetChr(request,locked)))locked=0;
    }
    List list;const unsigned listed=Find(owner,self,list);
    const bool set=!locked&&list.n&&SetChr(request,list.at[0].handle);
    Hold hold;
    Cast* c=Latest(handle,echo,now);if(!c||now-c->at>kVolleyMs){c=&Open(handle,echo,now);memcpy(c->self,self,sizeof c->self);}
    if(locked&&locked!=c->first)c->locked=locked;
    if(set)c->first=list.at[0].handle;
    c->listed=listed;c->seenCount=list.n;for(unsigned i=0;i<list.n;++i)c->seen[i]=list.at[i].handle;
}
void OnHome(uint8_t* request) noexcept {
    const uint64_t handle=Read<uint64_t>(request,kReqOwner);void* owner=Usable(handle)?resolve(handle):nullptr;if(!owner)return;
    const bool echo=Echo(Read<int>(request,kReqBulletId));const ULONGLONG now=GetTickCount64();uint64_t locked=0,pool[kMost]{};unsigned n=0,turn=0;
    {Hold hold;if(Cast* c=Latest(handle,echo,now)){locked=c->locked;turn=c->turn++;n=c->seenCount;memcpy(pool,c->seen,sizeof pool);}}
    const bool lives=locked&&Inherited(request)==locked&&Lives(resolve(locked));
    if(!lives){
        alignas(16) float self[4]{};chrPosition(owner,self);List list;Find(owner,self,list);
        if(list.n){n=list.n;for(unsigned i=0;i<n;++i)pool[i]=list.at[i].handle;}
        else {unsigned k=0;for(unsigned i=0;i<n;++i)if(Lives(resolve(pool[i])))pool[k++]=pool[i];n=k;}   // whoever stood there as they rose
    }
    const uint64_t target=Choose(locked,lives,pool,n,turn);const bool set=target&&SetChr(request,target);
    Hold hold;if(Cast* c=Latest(handle,echo,now))++(lives?c->kept:set?c->given:c->none);
}
// where they really leave from, how steeply (sine of the climb, lowest and highest of the 14: .71..1 as meant, below 0 = into the floor), and how high each one has got
void OnSpawn(const uint8_t* emitter,const float* m) noexcept {
    const int id=Read<int>(emitter,kEmitterBulletId);const bool rise=Rise(id);if(!rise&&!Home(id))return;
    const uint64_t owner=Read<uint64_t>(emitter,kEmitterOwner);Hold hold;Cast* c=Latest(owner,Echo(id),GetTickCount64());if(!c)return;
    if(rise){if(!c->risen++){c->rise[0]=m[3]-c->self[0];c->rise[1]=m[7]-c->self[1];c->rise[2]=m[11]-c->self[2];}const float y=m[6];if(c->risen==1||y<c->way[0])c->way[0]=y;if(c->risen==1||y>c->way[1])c->way[1]=y;}
    else if(c->born<kOrbs)c->birth[c->born++]=m[7]-c->self[1];
}
void OnEnd(const uint8_t* bullet) noexcept {
    const uint64_t owner=Read<uint64_t>(bullet,kBulletOwnerHandle);const bool echo=Echo(Read<int>(bullet,kBulletId));float p[3];memcpy(p,bullet+kBulletPos,sizeof p);
    const ULONGLONG now=GetTickCount64();uint64_t pool[kMost+2]{};unsigned n=0;
    {Hold hold;Cast* c=Latest(owner,echo,now);if(!c)return;n=c->seenCount;memcpy(pool,c->seen,n*sizeof pool[0]);if(c->locked)pool[n++]=c->locked;}
    float near2=1e9f;
    for(unsigned i=0;i<n;++i)if(void* chr=resolve(pool[i])){
        alignas(16) float at[4]{};chrPosition(chr,at);const float x=at[0]-p[0],z=at[2]-p[2];if(x*x+z*z<near2)near2=x*x+z*z;
    }
    Hold hold;Cast* c=Latest(owner,echo,now);if(!c||c->ended>=kOrbs)return;
    c->endNear[c->ended]=near2>=1e9f?-1.f:std::sqrt(near2);c->endUp[c->ended]=p[1]-c->self[1];c->endAt[c->ended++]=static_cast<float>(now-c->at)/1000.f;
}
// from the statistics thread: a finished cast in two lines
void Report() noexcept {
    for(auto& slot:casts){
        Cast c;{Hold hold;if(!slot.owner||slot.said||GetTickCount64()-slot.at<kCastMs)continue;slot.said=true;c=slot;}
        char line[420]{};int w=_snprintf_s(line,_TRUNCATE,"WOLF_ORBS|echo=%d|owner=%llx|locked=%llx|first=%llx|enemies=%u|listed=%u|kept=%u|given=%u|none=%u|risen=%u|from=%.2f,%.2f,%.2f|climb=%.2f..%.2f|born=",
            c.echo?1:0,static_cast<unsigned long long>(c.owner),static_cast<unsigned long long>(c.locked),static_cast<unsigned long long>(c.first),c.seenCount,c.listed,c.kept,c.given,c.none,c.risen,c.rise[0],c.rise[1],c.rise[2],c.way[0],c.way[1]);
        for(unsigned i=0;i<c.born&&w>0;++i){const int k=_snprintf_s(line+w,sizeof line-w,_TRUNCATE,"%.1f,",c.birth[i]);if(k<0)break;w+=k;}
        ModuleLog(line);
        w=_snprintf_s(line,_TRUNCATE,"WOLF_ORBS_END|echo=%d|owner=%llx|hit_or_ground=%u|m_to_enemy:height:seconds=",c.echo?1:0,static_cast<unsigned long long>(c.owner),c.ended);
        for(unsigned i=0;i<c.ended&&w>0;++i){const int k=_snprintf_s(line+w,sizeof line-w,_TRUNCATE,"%.1f:%.1f:%.1f,",c.endNear[i],c.endUp[i],c.endAt[i]);if(k<0)break;w+=k;}
        ModuleLog(line);
    }
}
#endif
}
