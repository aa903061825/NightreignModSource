// Included by Lifecycle.cpp. No shared SpEffect/NpcParam edit, no extra apply or packet.
namespace break_window {
using Byte = unsigned char;
using Hit = void(*)(void*,void*,void*);
using Replay = void(*)(void*,float);
using GuardBreak = void(*)(void*,float,bool);   // 48e090: poise taken by an attacker whose hit was guarded/deflected
using RemoteBreak = void(*)(void*,const void*);  // 48e3c0: poise damage received from another machine
using Update = void(*)(void*,void*);
using Base = int(*)(void*,int);
using Owner = bool(*)(void*);
using AddVisual = bool(*)(void*,int,bool);
using RemoveVisual = bool(*)(void*,int);
// Future build cards extend from here.
constexpr double windowSeconds=10.; // first break of an enemy
constexpr double windowStep=.5;     // of the first window, per earlier break of the same enemy: /20/...
constexpr double WindowFor(int earlier) {return windowSeconds*(1+windowStep*earlier);}
// The broadcast carries only actor, sequence and SpEffect ID (3c8a0b), so the ID
// tells peers how many breaks came before: VisualFor(n) lasts WindowFor(n) seconds.
// 9797000 for n=0, then 9797002..9797016 (9797001 is reserved elsewhere).
// From the last row on, a peer counts for itself and the fog keeps that row's time.
constexpr int visualId=9797000, visualRows=16;
constexpr int VisualFor(int earlier) {
    return earlier<=0 ? visualId : visualId+1+(earlier<visualRows ? earlier : visualRows-1);
}
constexpr bool IsVisual(int id) {return id==visualId || (id>=visualId+2 && id<=visualId+visualRows);}
constexpr int EarlierFor(int id) {return id==visualId ? 0 : id-visualId-1;}
static AddVisual addVisual;
static RemoveVisual removeVisual;
static Hit hit;
static Replay replay;
static GuardBreak guardBreak;
static RemoteBreak remoteBreak;
static Update tick, init;
static Base baseResist;
static StatusGateFn gate;
static Owner owner;
static std::atomic<bool> enabled{false};

constexpr int kinds = 7;
constexpr unsigned disabledFlags = 0x800c0003u;
constexpr size_t correctId[kinds] = {8,0x1d0,0x2b4,0x2b8,0x2bc,0x2c0,0x2c4};
// v208 ResistCorrectParam[100], only for a missing native correction ID.
constexpr float defaultRate[] = {1.f,1.3f,1.77f,2.44f,4.f,8.6f};
constexpr int BaseFor(int g) {
    if (g>=7760 && g<=7769) return 542;
    if ((g>=7730 && g<=7759) || g==7780 || g==7781) return 252;
    return 112;
}
static bool EnemyTeam(Byte team) {
    switch (team) {
    case 6: case 7: case 9: case 23: case 24: case 25: case 27: case 29:
    case 33: case 34: case 40: case 48: case 49: case 50: case 51: case 52:
    case 53: case 56: case 64: case 80: return true;
    default: return false;
    }
}
struct Target {
    void *actor, *res, *manager;
    const void* row;
    uint64_t handle;
    int npc, group;
    bool same(const Target& t) const {
        return res==t.res && actor==t.actor && handle==t.handle && npc==t.npc &&
               manager==t.manager && row==t.row && group==t.group;
    }
};
// 3c61c2: D+48 -> chr+68 (also 4d93e5 -> E954F0 -> ref+8).
// D+28 -> chr+70 is 5 for F6 and map enemies. It is not the NPC ID.
static const char* IdentityError(void* chr,Target& t) noexcept {
    if (!chr) return "no_actor";
    if (Read<uintptr_t>(chr)!=imageBase+kEnemyVtableRva) return "not_enemy_ins";
    if (!EnemyTeam(Read<Byte>(chr,0x74))) return "team";
    const void* ref=Read<void*>(chr,0x5b8);
    const void* modules=Read<void*>(chr,0x1b8);
    if (!ref) return "no_ref";
    if (!modules) return "no_modules";
    const int npc=Read<int>(ref,8);
    if (npc<=0 || npc!=Read<int>(chr,0x68)) return "npc_mismatch";
    if (npc>=600030000 && npc<=600039999) return "sinner";
    const void* row=Read<void*>(ref);
    void* res=Read<void*>(modules,0x20);
    void* mgr=Read<void*>(chr,0x190);
    if (!row) return "no_row";
    if (!res || Read<void*>(res,8)!=chr) return "res_owner";
    if (!mgr || Read<void*>(mgr,0x10)!=chr) return "mgr_owner";
    t={chr,res,mgr,row,Read<uint64_t>(chr,0x78),npc,Read<int>(row,0x330)};
    return nullptr;
}
static bool Identify(void* chr,Target& t) noexcept {return !IdentityError(chr,t);}
static const char* OwnerError(void* chr) {
#ifndef LIFECYCLE_TESTS
    const auto session=Read<void*>(reinterpret_cast<void*>(imageBase),0x3c21ec8);
    if (!session) return "no_session";
    if (!Read<void*>(reinterpret_cast<void*>(imageBase),0x3c0f0a8)) return "no_world";
    if (Read<int>(session,0xc)==6 && !Read<void*>(reinterpret_cast<void*>(imageBase),0x3c13258)) return "no_online";
#endif
    return owner(chr) ? nullptr : "remote"; // 3d3fe0 includes single player
}
static bool Local(void* chr) {return !OwnerError(chr);}
static bool Slot(const void* row,int id) {
    if (id<=0) return false;
    for (int i=0;i<32;++i) {
        const size_t offset=i<8 ? 0x4c+4*i : i<16 ? 0x178+4*(i-8) : 0x1e8+4*(i-16);
        if (Read<int>(row,offset)==id) return true;
    }
    return false;
}
static unsigned DisableMask(const void* row) {
    return ((Read<Byte>(row,0x163)>>2)&15u) | ((Read<Byte>(row,0x259)&8u)<<1) |
           ((Read<Byte>(row,0x15f)&128u)>>2) | ((Read<Byte>(row,0x160)&1u)<<6);
}
struct Blocks { unsigned innate,other; int slotId,otherId; };
static bool Inspect(const Target& t,Blocks& b,unsigned filter=127) {
    void* head=Read<void*>(t.manager,8);
    size_t count=0;
    for (void* p=head;p;p=Read<void*>(p,0x38)) {
        if (++count>65536 || Read<void*>(p,0x38)==p) return false;
        if (Read<unsigned>(p,0x68)&disabledFlags) continue;
        const auto row=Read<void*>(p);
        if (!row) continue; // ea1a59
        const unsigned mask=DisableMask(row);
        if (!mask) continue;
        const int id=Read<int>(p,8);
        if (Slot(t.row,id)) {b.innate|=mask; if (mask&filter) b.slotId=id;}
        else {b.other|=mask; if (mask&filter) b.otherId=id;}
    }
    return head==Read<void*>(t.manager,8);
}

enum Event { Open,Close,Allow,Threshold,Proc,Count };
static std::atomic<unsigned> samples[Count]{};
static void Log(Event e,const Target& t,int k=-1,int limit=0,int value=0) {
    if (samples[e].load()>=64 || samples[e].fetch_add(1)>=64) return;
#ifndef LIFECYCLE_TESTS
    if (e==Allow || e==Threshold) return; // every admitted dose; self-test only
    constexpr const char* tags[]={"OPEN","CLOSE","ALLOW","THRESHOLD","PROC"};
    const int base=BaseFor(t.group);
    char line[256];
    sprintf_s(line,"BREAK_IMMUNITY_%s tick=%llu npc=%d key=%016llx group=%d class=%s base=%d kind=%d max=%d value=%d\r\n",
              tags[e],GetTickCount64(),t.npc,t.handle,t.group,base==542?"lord":base==252?"boss":"normal",
              base,k,limit,value);
    Trace(line);
#else
    (void)t; (void)k; (void)limit; (void)value;
#endif
}

// Keep only identity, time and the kinds admitted at least once. Buildup stays
// in the engine. Never follow a cached game pointer or hold a lock across NR.
struct State {
    Target key{};
    double seconds{};
    int breaks{}; // of this enemy so far; outlives the window
    unsigned admitted{};
    ULONGLONG seen{};
    bool visualOnly{};
};
struct Bucket { SRWLOCK lock{}; State slots[16]{}; };
static Bucket table[512]{};
static Bucket& BucketFor(void* res) {
    const auto v=reinterpret_cast<uintptr_t>(res)>>4;
    return table[(v^(v>>9)^(v>>18))%std::size(table)];
}
// Mirror: a peer saw the owner's window marker; bit = earlier breaks, dt = share of
// the window left (below 1 only when a full list sync hands over an older marker).
// Demote: this machine lost the enemy but keeps timing the window it opened,
// exactly like a peer.
enum Action { Start,Mirror,Advance,Admit,Query,Forget,Demote };
static bool Access(Action op,const Target& t,State& out,double dt=0,unsigned bit=0) {
    auto& b=BucketFor(t.res);
    const auto now=GetTickCount64();
    AcquireSRWLockExclusive(&b.lock);
    State *found=nullptr,*cold=&b.slots[0];
    for (auto& x:b.slots) {
        if (x.key.res==t.res) {found=&x; break;}
        if (x.seen<cold->seen) cold=&x;
    }
    if (found && (op==Forget || !found->key.same(t))) {
        *found={}; cold=found; found=nullptr;
    }
    if ((op==Start || op==Mirror) && !found && (!cold->key.res || now-cold->seen>60000)) {
        found=cold;
        *found={t};
    }
    bool ok=found!=nullptr;
    if (found) {
        if (op==Start || op==Mirror) {
            out=*found;
            int earlier=found->breaks;
            if (op==Mirror) {
                const int told=static_cast<int>(bit);
                if (told<visualRows-1 || dt<1) earlier=told;
                else if (earlier<told) earlier=told;
            }
            found->seconds=WindowFor(earlier)*(op==Mirror ? dt : 1);
            if (found->breaks<=earlier) found->breaks=earlier+1;
            found->visualOnly=op==Mirror;
        } else if (op==Demote) {
            out=*found;
            found->visualOnly=true;
        } else if (op==Admit) {
            // Native buildup is decided on the attacking machine, so a peer
            ok=found->seconds>0;
            if (ok) found->admitted|=bit;
        } else if (op==Advance) {
            out=*found;
            if (dt>0) found->seconds=found->seconds>dt ? found->seconds-dt : 0;
            if (!found->seconds && !found->admitted && !found->breaks) *found={};
        }
        if (found->key.res) found->seen=now;
        if (op==Query || op==Admit) out=*found;
    }
    ReleaseSRWLockExclusive(&b.lock);
    return ok;
}
static void ForgetRes(void* res) {
    Target key{}; key.res=res;
    State unused{};
    Access(Forget,key,unused);
}
static void HookInit(void* res,void* ref) {
    if (enabled.load()) ForgetRes(res);
    init(res,ref);
}

// Additions travel through the normal NPC broadcast. A local removal does not
// travel. A peer observes the marker, times its own cleanup and admits only the
// hits its own machine settles (native buildup runs on the attacker's machine).
static std::atomic<unsigned> visualSamples{},hitSamples{},edgeSamples{},gateSamples{},normalSamples{},identitySamples{};
static bool Sample(std::atomic<unsigned>& count,unsigned limit) {
    return count.load(std::memory_order_relaxed)<limit && count.fetch_add(1,std::memory_order_relaxed)<limit;
}
#ifdef LIFECYCLE_TESTS
static void (*testLog)(const char*)=nullptr;
#endif
static void Emit(const char* text) {
#ifdef LIFECYCLE_TESTS
    if (testLog) testLog(text);
#else
    Trace(text);
#endif
}
static void* MarkerNode(const Target& t) {
    unsigned visited=0;
    for (void* p=Read<void*>(t.manager,8);p && ++visited<=65536;p=Read<void*>(p,0x38)) {
        if (!IsVisual(Read<int>(p,8)) || (Read<unsigned>(p,0x68)&0x80000000u)) continue;
        if (Read<void*>(p)) return p;
    }
    return nullptr;
}
// -1 absent, 0 local-only, 1 eligible to sync. The actual send is up to NR.
static int Marker(const Target& t) {
    const void* p=MarkerNode(t);
    return !p ? -1 : (Read<Byte>(Read<void*>(p),0x259)&0x10) ? 0 : 1;
}
enum VisualOp { Show,Renew,Hide,PeerReplace,PeerReceived,PeerHide,LostOwner };
// n = breaks before this one. share = what a received marker has left of its window.
static void Visual(const Target& t,VisualOp op,int n=0,double share=1) noexcept {
    constexpr const char* names[]={"open","refresh","close","peer_replace","peer_add","peer_close","owner_lost"};
    int was=-1,present=-1,added=-1,removed=-1,id=VisualFor(n);
    const char* why="ok";
    __try {
        was=Marker(t);
        if (op!=PeerReceived && was>=0) {
            const int old=Read<int>(MarkerNode(t),8);
            removed=removeVisual(t.manager,old) ? 1 : 0;
            if (op!=Show && op!=Renew) id=old;
        }
        if (op==Show || op==Renew) added=addVisual(t.actor,id,false) ? 1 : 0;
        present=Marker(t);
        if (op==PeerReceived && present>=0) {
            State prior{};
            if (!Access(Mirror,t,prior,share,static_cast<unsigned>(n))) why="table_full";
        }
        if (op==Show || op==Renew || op==PeerReceived) {
            if (present<0) why="missing";
            else if (!present) why="sync_disabled";
            else if (added==0) why="add_rejected";
        } else if (present>=0) why="still_present";
    } __except(EXCEPTION_EXECUTE_HANDLER) {why="read_or_call_fault";}
    if (Sample(visualSamples,128)) {
        char line[256];
        sprintf_s(line,"BREAK_IMMUNITY_FX tick=%llu npc=%d key=%016llx id=%d op=%s was=%d remove=%d add=%d sync=%d reason=%s\r\n",
                  GetTickCount64(),t.npc,t.handle,id,names[op],was,removed,added,present,why);
        Emit(line);
    }
}
static bool PeerMarker(void* chr,int id,unsigned sequence,Target& t) noexcept {
    if (!IsVisual(id) || !enabled.load()) return false;
    __try {
        // Same unsigned lower bound as 3ce4f8. A rejected old packet must
        // neither delete the current marker nor extend its deadline.
        if (!Identify(chr,t) || sequence<Read<unsigned>(chr,0x3a0)) return false;
        const char* why=OwnerError(chr);
        if (!why || strcmp(why,"remote")) return false;
        if (Marker(t)>=0) Visual(t,PeerReplace);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}

struct Poise { float left,maximum; Byte broken; };
struct Decision {
    const char* path;
    const char* stage="poise";
    const char* why="fault";
    void* actor{};
    int kind=-1,local=-1;
    Poise pre{},post{};
    Blocks blocks{};
    bool scanned{};
    double seconds{};
};
// Self-test only since the break rules are settled, and a crowd wrote dozens of these lines in one frame.
static void Diagnose([[maybe_unused]] const Decision& d) noexcept {
#ifdef LIFECYCLE_TESTS
    // Ordinary hits cannot use up the break or blocked-dose budget.
    if (d.kind<0) {
        const bool edge=d.pre.broken!=d.post.broken || (d.pre.left>0 && d.post.left<=0);
        if (!Sample(edge?edgeSamples:hitSamples,edge?96:128)) return;
    } else if (!strcmp(d.why,"native_clear")) {
        if (!Sample(normalSamples,32)) return;
    } else if (!strcmp(d.stage,"identity")) {
        // Allies, summons and other non-targets must not use up the enemy budget.
        if (!Sample(identitySamples,16)) return;
    } else if (!Sample(gateSamples,128)) return;
    int npc=-1,refId=-1,type=-1,team=-1;
    uintptr_t vt=0; uint64_t key=0;
    __try {
        if (d.actor) {
            vt=Read<uintptr_t>(d.actor);
            if (vt==imageBase+kEnemyVtableRva) {
                npc=Read<int>(d.actor,0x68); type=Read<int>(d.actor,0x70);
                team=Read<Byte>(d.actor,0x74); key=Read<uint64_t>(d.actor,0x78);
                const void* ref=Read<void*>(d.actor,0x5b8);
                if (ref) refId=Read<int>(ref,8);
            }
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
    char line[576];
    sprintf_s(line,"BREAK_IMMUNITY_%s tick=%llu path=%s npc=%d ref=%d type70=%d team=%d key=%016llx vt=%llx sa=%.3g->%.3g max=%.3g flag=%d->%d kind=%d sec=%.3f owner=%d scan=%d innate=%02x other=%02x slotId=%d otherId=%d stage=%s reason=%s\r\n",
              d.kind<0?"CHECK":"GATE",GetTickCount64(),d.path,npc,refId,type,team,key,vt-imageBase,
              double(d.pre.left),double(d.post.left),double(d.pre.maximum),int(d.pre.broken),int(d.post.broken),
              d.kind,d.seconds,d.local,int(d.scanned),d.blocks.innate,d.blocks.other,d.blocks.slotId,d.blocks.otherId,d.stage,d.why);
    Emit(line);
#endif
}
static bool Owned(const Target& t,Decision& d) {
    d.stage="owner";
    if (auto reason=OwnerError(t.actor)) {
        d.why=reason; d.local=!strcmp(reason,"remote") ? 0 : -1;
        return false;
    }
    d.local=1; return true;
}
static Poise Before(void* sa) {
    if (!enabled.load()) return {};
    return {Read<float>(sa,0x10),Read<float>(sa,0x14),Read<Byte>(sa,0x20)};
}
static void Detect(void* sa,Decision& d) {
    d.actor=Read<void*>(sa,8); d.post=Before(sa);
    if (d.pre.broken) {d.why="already_broken"; return;}
    if (!(d.pre.left>0)) {d.why="not_positive"; return;}
    if (!(d.pre.maximum>0 && d.pre.maximum<9999)) {d.why="maximum"; return;}
    if (!(d.post.left<=0)) {d.why="poise_left"; return;}
    if (d.post.broken!=1) {d.why="no_break_flag"; return;}
    Target t{}; State prior{};
    d.stage="identity";
    if (auto reason=IdentityError(d.actor,t)) {d.why=reason; return;}
    if (Read<void*>(Read<void*>(t.actor,0x1b8),0x40)!=sa) {d.why="sa_owner"; return;}
    if (!Owned(t,d)) return;
    d.stage="immunity";
    if (!Inspect(t,d.blocks)) {d.why="bad_list"; return;}
    d.scanned=true;
    if (!d.blocks.innate) {d.why="no_innate"; return;}
    d.stage="window";
    if (!Access(Start,t,prior)) {d.why="table_full"; return;}
    const bool refresh=!prior.visualOnly && prior.seconds>0;
    d.seconds=WindowFor(prior.breaks); d.why=refresh?"refresh":"open";
    Log(Open,t,-1,0,prior.breaks);
    Visual(t,refresh?Renew:Show,prior.breaks);
}
static void After(void* sa,Poise was,const char* path) noexcept {
    if (!enabled.load()) return;
    Decision d{path}; d.pre=was;
    __try {Detect(sa,d);}
    __except(EXCEPTION_EXECUTE_HANDLER) {d.why="fault";}
    Diagnose(d);
}
static void HookHit(void* sa,void* attacker,void* data) {
    const Poise was=Before(sa);
    hit(sa,attacker,data);
    After(sa,was,"hit");
}
static void HookReplay(void* sa,float damage) {
    const Poise was=Before(sa);
    replay(sa,damage);
    After(sa,was,"replay");
}
// 437990: the victim deflected or guarded, its attacker takes poise damage
// (Executor's deflect, parry passives). Runs on the victim's machine.
static void HookGuard(void* sa,float damage,bool flag) {
    const Poise was=Before(sa);
    guardBreak(sa,damage,flag);
    After(sa,was,"guard");
}
// 51f5a2: another machine's hit or deflect. Only here does the enemy's owner
// see a break caused by a teammate.
static void HookRemote(void* sa,const void* packet) {
    const Poise was=Before(sa);
    remoteBreak(sa,packet);
    After(sa,was,"remote");
}
template<class T> static void Store(void* p,size_t off,T value) {
    memcpy(static_cast<Byte*>(p)+off,&value,sizeof(value));
}
static int RawBase(const Target& t,int k) {
    const int base=BaseFor(t.group);
    if (Read<int>(t.row,correctId[k])>0) return base;
    const auto count=Read<unsigned>(t.res,0x64+4*k);
    return static_cast<int>(base*defaultRate[count<5 ? count : 5]);
}
static int Maximum(const Target& t,int k) {
    const float n=RawBase(t,k)*Read<float>(t.res,0x9c+4*k)+Read<float>(t.res,0x80+4*k);
    return n>=1 && n<2147483648.f ? static_cast<int>(n) : 0;
}
// A proc and a full refresh both call this getter before applying +9c/+80.
// Leave the original getter untouched for unmarked kinds, including resist=999.
// Every machine that admitted a kind keeps the same threshold for it.
static int HookBase(void* chr,int k) {
    if (enabled.load() && unsigned(k)<kinds) {
        __try {
            Target t{}; State s{};
            if (Identify(chr,t) && Access(Query,t,s) && (s.admitted&(1u<<k)))
                return RawBase(t,k);
        } __except(EXCEPTION_EXECUTE_HANDLER) {}
    }
    return baseResist(chr,k);
}

struct Dose { void* res; Target target; int kind,limit; };
static thread_local Dose* dose=nullptr;
static bool CheckGate(void* mgr,bool blocked,Decision& d) {
    Target t{}; State s{};
    const int k=d.kind;
    const unsigned bit=1u<<k;
    d.actor=SpEffectOwner(mgr);
    if (!blocked) {d.stage="native"; d.why="native_clear"; return false;}
    d.stage="identity";
    if (auto reason=IdentityError(d.actor,t)) {d.why=reason; return true;}
    if (!dose || t.res!=dose->res) {d.why="aux_mismatch"; return true;}
    // This hit is settled here, owner or not (3c82bb: a local attacker applies
    // locally and broadcasts). owner= only records which side admitted it.
    {const char* why=OwnerError(t.actor); d.local=!why?1:!strcmp(why,"remote")?0:-1;}
    d.stage="window";
    const bool known=Access(Query,t,s);
    d.seconds=s.seconds;
    if (!known || !(s.seconds>0)) {
        d.why=!known?"no_window":"expired";
        // Sample the blocking sources even if this was a pre-break hit.
        if (gateSamples.load()<128) d.scanned=Inspect(t,d.blocks,bit);
        return true;
    }
    d.stage="immunity";
    if (!Inspect(t,d.blocks,bit)) {d.why="bad_list"; return true;}
    d.scanned=true;
    if (d.blocks.other&bit) {d.why="temporary"; return true;}
    if (!(d.blocks.innate&bit)) {d.why="no_innate"; return true;}
    d.stage="threshold";
    const int limit=Maximum(t,k);
    const int old=Read<int>(t.res,0x2c+4*k),left=Read<int>(t.res,0x10+4*k);
    if (!limit || old<0 || left<0 || left>old) {d.why="invalid_cache"; return true;}
    if (!Access(Admit,t,s,0,bit)) {d.why="window_changed"; return true;}
    if (limit!=old) {
        const int spent=old-left;
        Store(t.res,0x2c+4*k,limit);
        Store(t.res,0x10+4*k,spent>=limit ? 0 : limit-spent);
    }
    *dose={t.res,t,k,limit};
    Log(Threshold,t,k,limit,Read<int>(t.row,correctId[k]));
    Log(Allow,t,k,limit,Read<int>(t.res,0x10+4*k));
    d.why="allow";
    return false;
}
static bool HookGate(void* mgr,int k) {
    const bool blocked=gate(mgr,k);
    if (!enabled.load() || !dose || unsigned(k)>=kinds || (!blocked && normalSamples.load()>=32)) return blocked;
    Decision d{"aux"}; d.kind=k;
    bool result=blocked;
    __try {result=CheckGate(mgr,blocked,d);}
    __except(EXCEPTION_EXECUTE_HANDLER) {d.why="fault";}
    Diagnose(d);
    return result;
}
static bool Aux(void* res,void* wrapper,void* args) {
    Dose current{res,{},-1,0};
    Dose* previous=dose;
    dose=&current;
    bool pending=true;
    __try {pending=originalAux(res,wrapper,args);}
    __finally {dose=previous;}
    // 42d110 returns 0 on threshold, even at the proc count cap. State 118
    // has its own clamp-only branch and returns 0 without proccing.
    const int k=current.kind;
    if (!pending && k>=0 && Read<uint16_t>(Read<void*>(wrapper),0x156)!=118) {
        const Target& t=current.target;
        const int next=Maximum(t,k);
        if (next && Read<int>(t.row,correctId[k])<=0) {
            // 42e450 returned early. The native count/bit are already set.
            Store(res,0x2c+4*k,next);
            Store(res,0x10+4*k,next);
        }
        Log(Proc,t,k,current.limit,Read<int>(res,0x2c+4*k));
    }
    return pending;
}

// 42def0 only integrates recovery. Preserve fractional carry as well as
// remaining. Never undo a cleanse, a reset, or a proc outside this call.
struct Recovery { int left[kinds]; float carry[kinds]; unsigned hold; };
static void Snapshot(void* res,void* frame,Recovery& r) noexcept {
    __try {
        Target t{}; State s{};
        if (!Identify(Read<void*>(res,8),t) || t.res!=res) return;
        const float dt=Read<float>(frame,8);
        if (!Access(Advance,t,s,dt)) return;
        const bool expired=s.seconds>0 && dt>=s.seconds;
        if (s.visualOnly) {
            if (expired) Visual(t,PeerHide);
        } else if (!Local(t.actor)) {
            // The new owner got the marker with the broadcast. Keep timing this
            // window like a peer and keep what this machine admitted.
            State unused{};
            if (Access(Demote,t,unused) && s.seconds>0) Log(Close,t,-1,0,1);
            if (expired) Visual(t,PeerHide);
        } else if (expired) {Log(Close,t); Visual(t,Hide);}
        // Peers settle their own hits too, so every machine holds what it admitted.
        for (int k=0;k<kinds;++k) if (s.admitted&(1u<<k)) {
            const int left=Read<int>(res,0x10+4*k);
            if (left>=Read<int>(res,0x2c+4*k)) continue;
            r.left[k]=left;
            r.carry[k]=Read<float>(res,0x48+4*k);
            r.hold|=1u<<k;
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {r.hold=0;}
}
static void HookTick(void* res,void* frame) {
    Recovery r{};
    if (enabled.load()) Snapshot(res,frame,r);
    tick(res,frame);
    if (r.hold) for (int k=0;k<kinds;++k) if (r.hold&(1u<<k)) {
        Store(res,0x10+4*k,r.left[k]);
        Store(res,0x48+4*k,r.carry[k]);
    }
}
} // namespace break_window
