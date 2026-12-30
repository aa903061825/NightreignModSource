// Offline: no PE entry point, game process, saves, network or result application.
// Replay only the arithmetic/queue paths against local fixtures, with a second
// untouched copy as oracle. Run with the same MinHook owner and ABI as production.
#define ACCUM_TEST
#include "AccumDecay.cpp"
#include <bcrypt.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

namespace test {
using namespace accum_decay;
int checks, failures;
void check(bool ok,const char* expr,int line) {
    ++checks;
    if (!ok && ++failures <= 16) std::printf("FAIL line=%d %s\n",line,expr);
}
#define CHECK(x) check(!!(x),#x,__LINE__)
void require(bool ok,const char* expr,int line) {
    if (!ok) { std::printf("BLOCKED line=%d %s\n",line,expr); std::exit(2); }
}
#define NEED(x) require(!!(x),#x,__LINE__)
constexpr float dt = 1.f / 60;
constexpr BYTE expected[] = {
    0x95,0x45,0xe8,0x73,0x29,0x19,0xbb,0x6a,0x63,0x90,0x4c,0xb7,0x32,0x23,0x64,0x1b,
    0x3c,0x4f,0x9a,0x67,0x86,0x9b,0xe5,0x72,0x26,0x12,0xac,0xca,0x41,0x3e,0x8b,0x3a
};
std::vector<BYTE> load(const wchar_t* path) {
    FILE* f{};
    NEED(_wfopen_s(&f,path,L"rb")==0);
    NEED(fseek(f,0,SEEK_END)==0);
    const long n = ftell(f);
    NEED(n > 0);
    rewind(f);
    std::vector<BYTE> raw(n);
    NEED(fread(raw.data(),1,n,f)==raw.size());
    fclose(f);
    BCRYPT_ALG_HANDLE sha{};
    BYTE hash[32]{};
    NEED(BCryptOpenAlgorithmProvider(&sha,BCRYPT_SHA256_ALGORITHM,nullptr,0)==0);
    NEED(BCryptHash(sha,nullptr,0,raw.data(),static_cast<ULONG>(n),hash,sizeof(hash))==0);
    BCryptCloseAlgorithmProvider(sha,0);
    NEED(!std::memcmp(hash,expected,sizeof(hash)));
    return raw;
}

struct Replay {
    BYTE* base;
    Update tick;
    explicit Replay(const std::vector<BYTE>& raw) {
        base = static_cast<BYTE*>(VirtualAlloc(nullptr,0x3aba000,MEM_RESERVE,PAGE_NOACCESS));
        NEED(base);
        auto region = [&](unsigned rva,unsigned off,unsigned size,DWORD protect) {
            NEED(off+size <= raw.size());
            NEED(VirtualAlloc(base+rva,size,MEM_COMMIT,PAGE_READWRITE));
            std::memcpy(base+rva,raw.data()+off,size);
            DWORD prev{};
            NEED(VirtualProtect(base+rva,size,protect,&prev));
        };
        region(0,0,0x400,PAGE_READONLY);
        region(0x505000,0x504600,0xd000,PAGE_EXECUTE_READ);
        region(0xea1000,0xea0600,0x1000,PAGE_EXECUTE_READ);
        region(0x32f3000,0x32f2000,0x1000,PAGE_READONLY);
        region(0x316f000,0x316e000,0x1000,PAGE_READONLY);
        region(0x3ab9000,0x3ab7c00,0x1000,PAGE_READONLY);
        NEED(FlushInstructionCache(GetCurrentProcess(),base+0x505000,0xd000));
        tick = reinterpret_cast<Update>(base+kUpdate);
        NEED(supported(base) && !mismatch(base));
    }
    ~Replay() { VirtualFree(base,0,MEM_RELEASE); }
    void change(DWORD rva) const {
        DWORD old{},ignore{};
        NEED(VirtualProtect(base+rva,1,PAGE_READWRITE,&old));
        base[rva] ^= 1;
        NEED(VirtualProtect(base+rva,1,old,&ignore));
        NEED(FlushInstructionCache(GetCurrentProcess(),base+rva,1));
    }
};

struct Effect {
    Node n{};
    Row row{};
    BYTE tail[0x400]{};
    Effect(int id,int state=304,int delta=-1,float period=0.8f,int over=32,int fire=1,bool once=true) {
        row.state = static_cast<uint16_t>(state);
        row.delta = delta;
        row.interval = period;
        // No replacement or unrelated cycle effect. The real manager tests +128.
        const int none = -1;
        std::memcpy(reinterpret_cast<BYTE*>(&row)+0x124,&none,4);
        std::memcpy(reinterpret_cast<BYTE*>(&row)+0x128,&none,4);
        n.row=&row; n.id=id; n.duration=-1;
        n.d.index = state == 314 ? ~0u : static_cast<unsigned>(state-303);
        n.d.over=over; n.d.overId=fire; n.d.under=n.d.underId=-1;
        n.d.dedupe=once;
    }
};
static_assert(offsetof(Effect,tail)==offsetof(Effect,row)+sizeof(Row));
struct Queue { void* allocator; int* start; int* end; int* cap; };
struct Actor {
    Manager m{};
    uint64_t events{}, presence{};
    Slots a{};
    Queue q[10]{};
    uint64_t unused{}, dispatchCount{}; // +188 = 0, stop before calling the game result recipient
    int ids[10][64]{};
    Effect hit{6902,314,6,0,-1,-1};
    Actor() {
        m.slots=&a; a.manager=&m; a.count=10;
        for (int i=0;i<10;++i) q[i]={nullptr,ids[i],ids[i],ids[i]+64};
    }
    int count(int i=1) const { return static_cast<int>(q[i].end-q[i].start); }
    int& value(int i=1) { return a.value[i]; }
    unsigned char run(Update tick,Effect* const* order,int n,int add=0,float step=dt) {
        for (auto& queue : q) queue.end=queue.start;
        presence=0;
        Node** link=&m.head;
        Node* prev=nullptr;
        hit.row.delta=add;
        for (int j=0;j<n+(add!=0);++j) {
            Node* cur = j == n ? &hit.n : &order[j]->n;
            cur->d.slots = cur->d.index < 10 ? &a : nullptr;
            *link=cur; cur->prev=prev; prev=cur; link=&cur->next;
            presence |= 0xfull << (4*((cur->row->state%15)+1));
        }
        *link=nullptr;
        const auto result=tick(&m,step,0);
        CHECK(!current);
        return result;
    }
    unsigned char run(Update tick,std::initializer_list<Effect*> list,int add=0,float step=dt) {
        return run(tick,list.begin(),static_cast<int>(list.size()),add,step);
    }
};
static_assert(offsetof(Actor,presence)==0x28 && offsetof(Actor,q)-offsetof(Actor,a)==0x40 &&
              offsetof(Actor,dispatchCount)-offsetof(Actor,a)==0x188);

struct First { int hits, frame, queued; };
First first(Update tick,int n,bool shuffle=false,int phase=0) {
    Actor s;
    Effect a(8610000), b(8610100), c(7036000), d(7036010), e(9402100);
    Effect* line[]{&a,&b,&c,&d,&e};
    for (int j=0;j<n;++j) line[j]->n.timer = phase/60.f;
    int hits=0;
    for (int f=0;f<60*120;++f) {
        if (shuffle) std::rotate(line,line+1,line+n);
        s.run(tick,line,n,f%60==0?6:0);
        if (s.count()) return {hits,f,s.count()};
        hits+=f%60==0;
    }
    return {-1,-1,0};
}

void original(Update tick) {
    for (int n=1;n<=5;++n) {
        auto r=first(tick,n);
        std::printf("baseline roots=%d hits=%d frame=%d queued=%d (-1=no proc by 120s)\n",n,r.hits,r.frame,r.queued);
        if (n==1) CHECK(r.hits==7);
        if (n==5) CHECK(r.hits==-1);
    }
    Actor s;
    Effect a(8610000),b(8610100);
    a.n.timer=.4f;
    s.value()=32;
    s.run(tick,{&a,&b});
    CHECK(s.value()==31 && s.count()==1 && a.n.d.overEdge && !b.n.d.overEdge);
    std::printf("baseline split 32 -> %d queued=%d/2\n",s.value(),s.count());
}

void sweep(Update ref,Update fix) {
    const auto one=first(ref,1);
    for (int n=1;n<=5;++n) {
        auto r=first(fix,n,true);
        CHECK(r.hits==7 && r.frame==one.frame && r.queued==n);
        std::printf("patched roots=%d hits=%d frame=%d queued=%d\n",n,r.hits,r.frame,r.queued);
    }
    for (int phase=0;phase<48;++phase) {
        auto oracle=first(ref,1,false,phase);
        for (int n=1;n<=5;++n) {
            auto got=first(fix,n,true,phase);
            CHECK(got.hits==oracle.hits && got.frame==oracle.frame && got.queued==n);
        }
    }
    std::puts("checked 48 initial phases x 1..5 roots, 6 points/hit at 1 Hz, 60 Hz update, rotating order");
}

void single(Update ref,Update fix) {
    for (int state=303;state<=312;++state) {
        Actor a,b;
        Effect x(11001,state,-1,.8f,32,100),y(11001,state,-1,.8f,32,100);
        Effect ra(8610001,state,-999,4,-1,-1),rb(8610001,state,-999,4,-1,-1);
        int i=state-303, val=0;
        float timer=0;
        bool edge=false;
        for (int f=0;f<1800;++f) {
            const float step=f%83==0?.041f:dt;
            int add=f%47==0?6:0;
            const bool clear=f%577==510;
            Effect* left[]{&x,&ra};
            Effect* right[]{&y,&rb};
            if (clear) ra.n.timer=rb.n.timer=0;
            auto ar=a.run(ref,left,1+clear,add,step);
            auto br=b.run(fix,right,1+clear,add,step);
            if (timer<=0) { timer+=.8f; val=std::max(0,val-1); }
            if (timer>0) timer-=step;
            const bool fire=val>=32 && !edge;
            edge=val>=32;
            if (clear) val=std::max(0,val-999);
            val+=add;
            CHECK(b.value(i)==val && b.count(i)==int(fire) && y.n.d.overEdge==int(edge) && y.n.timer==timer);
            CHECK(ar==br && a.value(i)==b.value(i) && x.n.timer==y.n.timer && a.count(i)==b.count(i) &&
                  x.n.d.overEdge==y.n.d.overEdge && x.n.flags==y.n.flags && x.n.life==y.n.life);
        }
    }
    std::puts("checked single root vs unhooked native and independent float32 model: 10 slots x 1800 frames");
}

void handoff(Update ref,Update fix) {
    for (int when=1;when<=50;++when) {
        Actor a,b;
        Effect old(8610000), join(7036010), last(9402100), oracle(8610000);
        a.value()=b.value()=300;
        for (int f=0;f<245;++f) {
            Effect* nodes[3]{};
            int n=0;
            if (f<when+1 || (f>=when+11 && f<when+21)) {
                if (f==when+11) old.n.timer=0;
                nodes[n++]=&old;
            }
            if (f>=when && f<when+81) nodes[n++]=&join;
            if (f>=when+50) nodes[n++]=&last;
            if ((f+when/2)%2) std::reverse(nodes,nodes+n);
            a.run(ref,{&oracle});
            b.run(fix,nodes,n);
            CHECK(a.value()==b.value());
            for(int j=0;j<n;++j) CHECK(nodes[j]->n.timer==oracle.n.timer);
        }
    }
    std::puts("checked join before/after owner, remove either root, transfer twice, reorder: 50 offsets x 245 frames");
}

void boundaries(Update fix) {
    for (int initial : {31,32,33}) for (bool reverse : {false,true}) for (bool stagger : {false,true}) {
        Actor s;
        Effect a(8610000,304,-1,.8f,32,8610001), b(8610100,304,-1,.8f,32,8610101);
        if (stagger) a.n.timer=.4f;
        s.value()=initial;
        s.run(fix,{reverse?&b:&a,reverse?&a:&b});
        CHECK(s.value()==initial-!stagger);
        CHECK(s.count()==(s.value()>=32?2:0));
        CHECK(a.n.d.overEdge==b.n.d.overEdge && a.n.timer==b.n.timer);
        if (s.count()==2) CHECK(s.ids[1][0] != s.ids[1][1]);
    }
    Actor s;
    Effect a(8610000),b(8610100),r(8610001,304,-999,4,-1,-1),p(15467,304,1,.2f,-1,-1);
    a.n.timer=b.n.timer=.4f; s.value()=32;
    s.run(fix,{&a,&r,&b});
    CHECK(s.count()==2 && s.value()==0 && r.n.timer==4.f-dt);
    s.run(fix,{&a,&b}); CHECK(s.count()==0 && !a.n.d.overEdge && !b.n.d.overEdge);
    r.n.timer=0; s.value()=33;
    s.run(fix,{&r,&a,&b},6); CHECK(!s.count() && s.value()==6);
    s.value()=31;
    s.run(fix,{&a,&p,&b}); CHECK(s.count()==0 && s.value()==32);
    s.run(fix,{&a,&b}); CHECK(s.count()==2);
    s.run(fix,{&a,&b}); CHECK(s.count()==0);
    Effect x(123),y(123);
    s.value()=33;
    s.run(fix,{&x,&y}); CHECK(s.count()==2 && s.value()==32);
    s.run(fix,{}); CHECK(s.value()==0);
    Effect z(123);
    s.value()=32;
    s.run(fix,{&z}); CHECK(s.count()==0 && s.value()==31);
    std::puts("checked 31/32/33, stagger, same ID, reset -999 before/between, +1, edges, empty and reattach");
}

void groups(Update fix) {
    for (int initial : {17,18,30,31,45,46,60,61}) {
        Actor s;
        Effect a(320800,303,-1,.5f,17,320804,false), b(7037600,303,-1,.5f,17,7037604,false);
        Effect c(320801,303,0,.3f,30,320805,false), d(7037601,303,0,.3f,30,7037605,false);
        Effect e(320802,303,0,.3f,45,320806,false), f(7037602,303,0,.3f,45,7037606,false);
        Effect g(320803,303,0,.3f,60,320807,false), h(7037603,303,0,.3f,60,7037607,false);
        Effect u(8610000),v(7036000);
        s.value(0)=initial; s.value()=33;
        s.run(fix,{&b,&u,&c,&f,&g,&a,&v,&e,&d,&h});
        CHECK(s.value(0)==initial-1 && s.value()==32 && s.count()==2);
        CHECK(s.count(0)==2*((initial>17)+(initial>30)+(initial>45)+(initial>60)));
        CHECK(c.n.timer==.3f-dt && a.n.timer==.5f-dt && u.n.timer==.8f-dt);
    }
    Actor mixed;
    Effect firstTier(320800,303,-1,.5f,17,320804), second(320801,303,0,.3f,30,320805),
           other(7037601,303,0,.3f,30,7037605);
    mixed.value(0)=30;
    mixed.run(fix,{&second,&firstTier,&other});
    CHECK(mixed.value(0)==29 && mixed.count(0)==3 && second.n.d.overEdge==other.n.d.overEdge);
    Effect npc(42339,304,-1,.3f,30,42343),n2(42340,304,0,.3f,60,42344),n3(42341,304,0,.3f,90,42345);
    mixed.value()=61; mixed.run(fix,{&npc,&n2,&n3});
    CHECK(mixed.value()==60 && mixed.count()==2 && mixed.ids[1][1]==42344);
    Effect lo(11,309,-3,.5f,-1,-1),hi(12,309,-1,.9f,-1,-1);
    lo.n.d.under=hi.n.d.under=10; lo.n.d.underId=7; hi.n.d.underId=8;
    for (int rev=0;rev<2;++rev) {
        Actor s;
        lo.n.timer=hi.n.timer=0; lo.n.d.underEdge=hi.n.d.underEdge=0;
        s.value(6)=12;
        s.run(fix,{rev?&lo:&hi,rev?&hi:&lo});
        CHECK(s.value(6)==9 && s.count(6)==2 && lo.n.timer==.5f-dt && lo.n.timer==hi.n.timer);
        for(int j=0;j<40;++j) s.run(fix,{&hi});
        CHECK(s.value(6)==8 && hi.n.timer>.6f);
    }
    std::puts("checked 303 two groups 17/30/45/60, zero tier first, simultaneous 304, Freja, lower bounds, mixed policies");
}
} // namespace test
int wmain(int argc,wchar_t** argv) {
    using namespace test;
    setvbuf(stdout,nullptr,_IONBF,0);
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    NEED(argc==2);
    auto raw=load(argv[1]);
    Replay ref(raw),mod(raw);
    std::puts("9545e873 verified; offline manager + timer + comparisons + native queue + 314 arithmetic");
    original(ref.tick);
    for (const auto& g : guards) {
        mod.change(g.rva);
        NEED(!install(mod.base) && gameplay_hooks::Count(owner)==0);
        mod.change(g.rva);
        NEED(!mismatch(mod.base));
    }
    NEED(install(mod.base) && gameplay_hooks::Count(owner)==3);
    std::printf("checked %zu byte mismatch refusals, 3 production hooks installed in test image\n",std::size(guards));
    sweep(ref.tick,mod.tick);
    single(ref.tick,mod.tick);
    handoff(ref.tick,mod.tick);
    boundaries(mod.tick);
    groups(mod.tick);
    NEED(gameplay_hooks::Uninitialize(owner)==MH_OK && !mismatch(mod.base));
    std::printf("ACCUM_DECAY_%s checks=%d failures=%d OFFLINE_ONLY\n",failures?"FAIL":"PASS",checks,failures);
    return failures?1:0;
}
