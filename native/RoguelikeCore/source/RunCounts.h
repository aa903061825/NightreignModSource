
// minute, in the run and in the hall. Numbers only. Reads the game's own lists after QuestSystem's one-second gate.
#pragma once

namespace run_counts {
using Time = std::uint64_t;
enum class Event { Skip, Begin, End, Field, Hall };
struct Timer {
    Time next{};
    U32 run{};
    bool active{};
    Event Poll(Time now, bool live) noexcept {
        if (live != active) {
            next = now + 60000;
            active = live;
            if (live) { ++run; return Event::Begin; }
            return Event::End;
        }
        if (!run || now < next) return Event::Skip;
        next = now + 60000;
        return active ? Event::Field : Event::Hall;
    }
};
inline Timer timer;
struct Pair { int live{-1}, total{-1}, matched{-1}; };
inline bool Valid(UP p) noexcept { return p >= 0x10000 && p < 0x00007ffffffff000ULL && !(p & 7); }
template<class T> inline T At(UP p, UP offset) noexcept {
    return *reinterpret_cast<volatile const T*>(p + offset);
}
// Present / AbilityRootRecovery.h. A retired entry still linked is not a living effect.
inline Pair Effects(UP actor) noexcept {
    __try {
        if (!Valid(actor)) return {};
        const UP mgr = At<UP>(actor,0x190);
        if (!Valid(mgr) || At<UP>(mgr,16) != actor) return {};
        const UP head = At<UP>(mgr,8);
        Pair c{0,0,0};
        for (UP n=head; n; n=At<UP>(n,0x38)) {
            if (!Valid(n) || ++c.total > 4096) return {};
            if (!(At<U32>(n,0x68) & 0x80000003u)) {
                ++c.live;
                const U32 id=At<U32>(n,8);
                c.matched+=id>=8975221 && id<=8975229;
            }
        }
        if (At<UP>(actor,0x190)!=mgr || At<UP>(mgr,8)!=head || At<UP>(mgr,16)!=actor) return {};
        return c;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
// +35CF33..35CFAB: active chain, bit 0, unlink. Do not include the free chain at +10.
inline Pair Bullets(UP man) noexcept {
    __try {
        if (!Valid(man)) return {};
        const UP head=At<UP>(man,8);
        Pair c{0,0,0};
        for (UP n=head; n; n=At<UP>(n,0x618)) {
            if (!Valid(n) || ++c.total>256) return {};
            if (At<U8>(n,0x580)&1) {
                ++c.live;
                const U32 id=At<U32>(n,0xa4);
                c.matched+=id==8978000 || id==8995099;
            }
        }
        if (head!=At<UP>(man,8)) return {};
        return c;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
// +EE2825 splices the second list into the first. +EE2842 updates node->wrapper.
// Only count known live wrappers. Pending includes entries not yet spliced in.
struct Fx { int live{-1}, listed{-1}, pending{-1}, unknown{-1}, hallFx{-1}; };
inline Fx Visuals(UP man, UP base) noexcept {
    __try {
        if (!Valid(man)) return {};
        const UP root=At<UP>(man,0x18), count=At<UP>(man,0x20), pending=At<UP>(man,0x38);
        if (!Valid(root) || count>8192 || pending>8192) return {};
        Fx result{0,static_cast<int>(count),static_cast<int>(pending),0,0};
        UP entry=At<UP>(root,0);
        for (UP i=0;i<count;++i) {
            if (!Valid(entry) || entry==root) return {};
            const UP wrapper=At<UP>(entry,0x10);
            if (Valid(wrapper)) {
                const UP vt=At<UP>(wrapper,0)-base;
                if (vt!=0x2cb55e8 && vt!=0x2cb52f8 && vt!=0x2cb58d8) ++result.unknown;
                else if (At<U32>(wrapper,0x10)==1) {
                    ++result.live;
                    const U32 id=At<U32>(wrapper,0x78);
                    result.hallFx+=id==30 || (id>=46 && id<=49);
                }
            } else if (wrapper) return {};
            entry=At<UP>(entry,0);
        }
        if (entry!=root || root!=At<UP>(man,0x18) || count!=At<UP>(man,0x20) || pending!=At<UP>(man,0x38)) return {};
        return result;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return {}; }
}
// Same two ChrSet classes as sinner_blight::Walk. Count occupied slots, not capacity.
inline int Actors(UP world,UP base,int& hallNpc) noexcept {
    using namespace sinner_blight;
    __try {
        if (!Valid(world)) return -1;
        int used=0, marker=0;
        U32 tables=0, scanned=0;
        for (U32 i=0;i<ChrSetGroups;++i) {
            const UP set=At<UP>(world,ChrSets+i*8);
            if (!set) continue;
            if (!Valid(set)) return -1;
            const UP vt=At<UP>(set,0)-base;
            if (vt!=ChrSetVtable && vt!=OpenFieldChrSetVtable) continue;
            ++tables;
            const U32 len=At<U32>(set,16);
            const UP slots=At<UP>(set,24);
            if (len>4096 || (scanned+=len)>65536 || (len && !Valid(slots))) return -1;
            for (U32 j=0;j<len;++j) {
                const UP actor=At<UP>(slots,j*16);
                if (!actor) continue;
                if (!Valid(actor)) return -1;
                ++used;
                // m10_00_00_00 c0100_9188. Count the row, not a player identifier.
                marker+=At<U32>(actor,0x68)==524070090;
            }
            if (At<U32>(set,16)!=len || At<UP>(set,24)!=slots) return -1;
        }
        if (tables) hallNpc=marker;
        return tables ? used : -1;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
inline bool Match(UP base) noexcept {
    // Guards are away from the call at EE284E owned by EffectThrottle.
    return Valid(base) && Read<U32>(base+0x35cf33)==0x08778b48 &&
        Read<U32>(base+0x35cf40)==0x18b68b4c &&
        Read<U32>(base+0xee2825)==0x28468d4c &&
        Read<U32>(base+0xee2842)==0x104b8b48 &&
        Read<U32>(base+0xee28ea)==0xeb1b8b48;
}
inline void Capture(Event event, U32 run, U32 map) noexcept {
    LARGE_INTEGER a{},b{},hz{};
    QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&a);
    Pair effects, shots;
    Fx fx;
    int actors=-1, hallNpc=-1, inventory=-1, rows=-1;
    const bool abi=Match(imageBase);
    if (abi) {
        const UP world=Read<UP>(imageBase+0x3c0f0a8);
        const UP bullet=Read<UP>(imageBase+0x3c0ae30), sfx=Read<UP>(imageBase+0x3c2a098);
        effects=Effects(LocalPlayer());
        shots=Bullets(bullet);
        fx=Visuals(sfx,imageBase);
        actors=Actors(world,imageBase,hallNpc);
        if (Read<UP>(imageBase+0x3c0f0a8)!=world) { effects={}; actors=hallNpc=-1; }
        if (Read<UP>(imageBase+0x3c0ae30)!=bullet) shots={};
        if (Read<UP>(imageBase+0x3c2a098)!=sfx) fx={};
    }
    int blade=0, ghost=0, mirror=recluse_tree::g_localClone.actor!=0;
    int wolf=relic_sys::blaidd::solo.actor!=0, tracked=0;
    for (const auto& x:blind_sword::casts) blade+=x.slot.actor!=0;
    for (const auto& x:echo_release::ghosts) ghost+=x.slot.actor!=0;
    for (const auto& x:recluse_tree::g_peerClones) mirror+=x.actor!=0;
    for (const auto& x:relic_sys::blaidd::sync::room.actors) wolf+=x.u.actor!=0;
    for (const auto& x:sinner_blight::state.entries) tracked+=x.actor!=0;
    if (TryAcquireSRWLockShared(&run_record::lock)) {
        rows=static_cast<int>(run_record::v.rows);
        ReleaseSRWLockShared(&run_record::lock);
    }
    if (TryAcquireSRWLockShared(&relic_sys::storeLock)) {
        inventory=static_cast<int>(relic_sys::store.relics.size());
        ReleaseSRWLockShared(&relic_sys::storeLock);
    }
    QueryPerformanceCounter(&b);
    const auto us=(b.QuadPart-a.QuadPart)*1000000/hz.QuadPart;
    const char* name=event==Event::Begin?"begin":event==Event::End?"end":event==Event::Field?"field":"hall";
    DWORD handles{};
    if (!GetProcessHandleCount(GetCurrentProcess(),&handles)) handles=0;
    Log("RUN_COUNTS|event=%s|run=%u|map=%08x|day=%d|sec=%u|abi=%d"
        "|effects=%d|effectNodes=%d|bullets=%d|bulletNodes=%d|sfx=%d|sfxNodes=%d|sfxPending=%d|sfxUnknown=%d|actors=%d"
        "|coat=%d|phalanx=%d|hallFxIds=%d|hallNpc=%d|blade=%d|echo=%d|mirror=%d|mirrorQueue=%u|wolf=%d|wolfRetiring=%u|sinnerSlots=%d"
        "|shopRows=%zu|recordRows=%d|relics=%d|handles=%lu|scanUs=%lld",
        name,run,map,run_record::day.load()+1,run_record::clock.load(),int(abi),
        effects.live,effects.total,shots.live,shots.total,fx.live,fx.listed,fx.pending,fx.unknown,actors,
        effects.matched,shots.matched,fx.hallFx,hallNpc,blade,ghost,mirror,recluse_tree::g_pendingPeerCastN,wolf,relic_sys::blaidd::sync::retiringN,tracked,
        relic_sys::shop::journal.size(),rows,inventory,handles,us);
}
void Poll(Time now, bool hub, U32 map) noexcept {
    const Event event=timer.Poll(now,!hub && run_record::Recording());
    if (event!=Event::Skip) Capture(event,timer.run,map);
}
} // namespace run_counts
#ifdef NATIVE_SELFTEST
namespace run_counts {
inline bool Test() noexcept {
    Timer t;
    if(t.Poll(1000,false)!=Event::Skip)return false;
    // A full hall, two sorties and long idle intervals. No replay burst after a skipped minute.
    for (U32 i=1;i<=2;++i) {
        const Time at=300000ull*i;
        if (t.Poll(at,true)!=Event::Begin || t.run!=i || t.Poll(at+59999,true)!=Event::Skip ||
            t.Poll(at+60000,true)!=Event::Field || t.Poll(at+125000,true)!=Event::Field ||
            t.Poll(at+125001,true)!=Event::Skip || t.Poll(at+126000,false)!=Event::End ||
            t.Poll(at+185999,false)!=Event::Skip || t.Poll(at+186000,false)!=Event::Hall) return false;
    }
    // Synthetic game layouts, without a process attachment or a graphics device.
    alignas(8) static U8 world[0x17600]{}, slots[48]{}, set[32]{}, owner[416]{}, mgr[128]{},
        nodes[512][112]{}, shots[128][0x630]{}, root[24]{}, links[512][24]{}, wrappers[512][128]{}, fx[64]{};
    const auto ptr=[](U8* v){return reinterpret_cast<UP>(v);};
    const auto put=[](U8* p,UP off,UP v){memcpy(p+off,&v,sizeof v);};
    put(world,sinner_blight::ChrSets,ptr(set)); put(set,0,sinner_blight::ChrSetVtable);
    put(set,16,3); put(set,24,ptr(slots)); put(slots,0,ptr(owner)); put(slots,32,ptr(mgr));
    put(owner,0x190,ptr(mgr)); put(mgr,16,ptr(owner)); put(mgr,8,ptr(nodes[0]));
    for (int i=0;i<511;++i) put(nodes[i],0x38,ptr(nodes[i+1]));
    nodes[1][0x68]=2; put(nodes[2],8,8975221); put(owner,0x68,524070090);
    put(fx,0x18,ptr(root)); put(fx,0x20,512); put(fx,0x38,9); put(root,0,ptr(links[0]));
    for (int i=0;i<512;++i) {
        put(links[i],0,ptr(i==511?root:links[i+1])); put(links[i],16,ptr(wrappers[i]));
        put(wrappers[i],0,0x2cb55e8); wrappers[i][16]=1;
    }
    put(wrappers[1],0,1); wrappers[2][16]=0;
    U8 bullet[32]{}; put(bullet,8,ptr(shots[0]));
    for (int i=0;i<128;++i) {
        if (i<127)put(shots[i],0x618,ptr(shots[i+1]));
        shots[i][0x580]=1;
    }
    shots[0][0x580]=0; put(shots[4],0xa4,8978000); put(wrappers[8],0x78,46);
    int hall=-1;
    LARGE_INTEGER a{},b{},freq{};
    QueryPerformanceFrequency(&freq);
    for(int round=1;round<=2;++round){
        QueryPerformanceCounter(&a);
        for(int j=0;j<1000;++j) {
            const auto e=Effects(ptr(owner)), s=Bullets(ptr(bullet));
            const auto v=Visuals(ptr(fx),0);
            if(e.matched!=1 || s.matched!=1 || v.hallFx!=1 || e.live!=511 || e.total!=512 || s.live!=127 || s.total!=128 ||
               v.live!=510 || v.unknown!=1 || v.pending!=9 || v.listed!=512 || Actors(ptr(world),0,hall)!=2 || hall!=1)return false;
        }
        QueryPerformanceCounter(&b);
        printf("RUN_COUNTS_SIM|round=%d|effects=511|bullets=127|sfx=510|actors=2|avg_us=%.3f\n",
            round,1000.0*double(b.QuadPart-a.QuadPart)/double(freq.QuadPart));
    }
    // Inject a retained decoration and one additional live effect. Both must be visible.
    put(slots,16,ptr(owner)); nodes[1][0x68]=0;
    if (Actors(ptr(world),0,hall)!=3 || hall!=2 || Effects(ptr(owner)).live!=512) return false;
    puts("RUN_COUNTS_GROWTH_PASS|actors=2->3|hallNpc=1->2|effects=511->512");
    put(nodes[511],0x38,ptr(nodes[0])); put(shots[127],0x618,ptr(shots[0])); put(root,0,ptr(root)); put(set,16,4097);
    if (Effects(ptr(owner)).live!=-1 || Bullets(ptr(bullet)).live!=-1 || Visuals(ptr(fx),0).live!=-1 ||
        Actors(ptr(world),0,hall)!=-1 || Effects(0).live!=-1) return false;
    puts("RUN_COUNTS_SELFTEST_PASS");
    return true;
}
}
#endif
