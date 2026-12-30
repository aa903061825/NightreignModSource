namespace break_test {
namespace bw=break_window;
using Byte=unsigned char;
static bool mine;
static unsigned settled;
static char lastCheck[576],lastGate[576],lastFx[576];
static void observe(const char* line) {
    if(strstr(line,"_CHECK ")) strcpy_s(lastCheck,line);
    if(strstr(line,"_GATE ")) strcpy_s(lastGate,line);
    if(strstr(line,"_FX ")) strcpy_s(lastFx,line);
}
static size_t Marked(void* actor) {
    size_t n=0;
    for(int i=0;i<bw::visualRows;++i) n+=CountPresent(actor,bw::VisualFor(i));
    return n;
}
struct FakeVisual {
    Byte node[0x78]{},row[0x400]{};
    unsigned sends{},received{},removed{},expired{};
    bool fail{};
    bool attach(void* mgr,int id,float rate=1.f) {
        assert(bw::IsVisual(id) && !Marked(Read<void*>(mgr,0x10)));
        if(fail) return false;
        Put(node,0,row); Put(node,8,id); Put(node,0x38,Read<void*>(mgr,8)); Put(mgr,8,node);
        Put(node,0x4c,(10.f+5*bw::EarlierFor(id))*rate); // row effectEndurance, 511700
        return true;
    }
    float left() const {return Read<float>(node,0x4c);}
    void tick(void* mgr,float sec) { // 511b80: the engine drops the row by itself
        if(Read<void*>(mgr,8)!=node) return;
        Put(node,0x4c,left()-sec);
        if(left()<=0) {++expired; Put(mgr,8,Read<void*>(node,0x38));}
    }
};
static FakeVisual& fxFor(void* mgr) {return *Read<FakeVisual*>(mgr,0x20);}
static bool fakeAdd(void* actor,int id,bool received) {
    auto mgr=Read<void*>(actor,0x190);
    assert(mine && !received && Read<void*>(mgr,0x10)==actor);
    auto& fx=fxFor(mgr);
    if(!fx.attach(mgr,id)) return false;
    if(!(Read<Byte>(fx.row,0x259)&0x10)) ++fx.sends;
    return true;
}
static bool fakeRemove(void* mgr,int id) {
    auto& fx=fxFor(mgr);
    assert(id==Read<int>(fx.node,8) && Read<void*>(mgr,8)==fx.node);
    ++fx.removed; Put(mgr,8,Read<void*>(fx.node,0x38)); return true;
}
static uintptr_t fakeReceive(void* actor,int id,unsigned sequence,float rate) {
    assert(!mine && rate>0 && rate<=1);
    if(sequence<Read<unsigned>(actor,0x3a0)) return 0;
    auto mgr=Read<void*>(actor,0x190); auto& fx=fxFor(mgr);
    if(!fx.attach(mgr,id,rate)) return 0;
    Put(actor,0x3a0,sequence); ++fx.received; return 1;
}
static int fakeBase(void*,int) {return 999;}
static bool fakeOwner(void*) {return mine;}
static void fakeHit(void* sa,void*,void* data) {
    Put(sa,0x10,Read<float>(data));
    Put(sa,0x20,Read<Byte>(data,4));
}
static void fakeReplay(void* sa,float damage) {
    const float left=Read<float>(sa,0x10)-damage;
    Put(sa,0x10,left);
    Put(sa,0x20,Byte(left<=0));
}
static void fakeInit(void*,void*) {}
static void fakeTick(void* r,void* frame) {
    for(int k=0;k<7;++k) {
        const int left=Read<int>(r,0x10+4*k),max=Read<int>(r,0x2c+4*k);
        float f=Read<float>(r,0x48+4*k)+Read<float>(frame,8)*3.5f;
        int whole=static_cast<int>(f);
        Put(r,0x48+4*k,f-static_cast<float>(whole));
        Put(r,0x10+4*k,left+whole>max?max:left+whole);
    }
}
static bool fakeGate(void* mgr,int k) {
    for(auto p=Read<void*>(mgr,8);p;p=Read<void*>(p,0x38)) {
        if(Read<unsigned>(p,0x68)&0x800c0003u) continue;
        const void* row=Read<void*>(p);
        if(row && (bw::DisableMask(row)&(1u<<k))) return true;
    }
    return false;
}
using Subtract=bool(*)(void*,int,int);
static Subtract subtract;
struct Args {int kind,amount;};
static bool fakeAux(void* res,void* effect,void* args) {
    const auto a=*static_cast<Args*>(args);
    void* chr=Read<void*>(res,8);
    if(bw::HookGate(Read<void*>(chr,0x190),a.kind)) return true;
    if(Read<uint16_t>(Read<void*>(effect),0x156)==118) {
        int left=Read<int>(res,0x1c)-a.amount;
        Put(res,0x1c,left<0?0:left);
        return false;
    }
    bool pending=subtract(res,a.kind,a.amount);
    if(!pending) {
        ++settled;
        // The fixture's 42e450 is a no-op for -1. Exercise a configured
        // correction separately using the same factor/offset order as NR.
        auto row=Read<void*>(Read<void*>(chr,0x5b8));
        if(Read<int>(row,bw::correctId[a.kind])>0) {
            const int k=a.kind;
            Put(res,0x9c+4*k,1.5f); Put(res,0x80+4*k,21.f);
            int next=static_cast<int>(bw::HookBase(chr,k)*1.5f+21.f);
            Put(res,0x2c+4*k,next); Put(res,0x10+4*k,next);
        }
    }
    return pending;
}
struct Scene {
    Byte chr[0x600]{},ref[16]{},row[0x350]{},modules[0x50]{},mgr[0x28]{},sa[0x28]{},res[0xc0]{};
    FakeVisual fx{};
    Byte innate[0x78]{},temp[0x78]{},disable[0x400]{},other[0x400]{},incoming[0x400]{},wrapper[16]{};
    void npc(int id) { Put(chr,0x68,id); Put(chr,0x70,5); Put(ref,8,id); }
    void poise(float left=10.f,float maximum=95.f,Byte flag=0) {
        Put(sa,0x10,left); Put(sa,0x14,maximum); Put(sa,0x20,flag);
    }
    void strike(float left=0,Byte flag=1) {
        Byte data[8]{}; Put(data,0,left); Put(data,4,flag);
        bw::HookHit(sa,nullptr,data);
    }
    void advance(float sec) {
        Byte frame[16]{}; Put(frame,8,sec); bw::HookTick(res,frame); fx.tick(mgr,sec);
    }
    int remaining(int k=0) const {return Read<int>(res,0x10+4*k);}
    int maximum(int k=0) const {return Read<int>(res,0x2c+4*k);}
    bool attack(int k,int amount,int state=0) {
        constexpr int states[]={2,5,6,116,260,436,437};
        Put(incoming,0x156,static_cast<uint16_t>(state?state:states[k]));
        Args args{k,amount};
        const Context saved=context;
        context={Actor(chr),123};
        bool pending=HookAux(res,wrapper,&args);
        context=saved;
        assert(!bw::dose);
        return pending;
    }
    Scene() {
        mine=true; bw::HookInit(res,ref);
        Put(chr,0,imageBase+kEnemyVtableRva); Put(chr,0x5b8,ref); Put(chr,0x1b8,modules);
        Put(chr,0x74,Byte(7)); Put(chr,0x78,uint64_t(0x43211234)); Put(chr,0x190,mgr);
        Put(ref,0,row); npc(47700020); Put(row,0x330,7755);
        Put(modules,0x20,res); Put(modules,0x40,sa); Put(res,8,chr); Put(sa,8,chr);
        Put(mgr,0x10,chr); Put(mgr,0x20,&fx); Put(mgr,8,innate); Put(innate,0,disable); Put(innate,8,90000);
        Put(row,0x64,90000); Put(disable,0x163,Byte(4));
        Put(temp,0,other); Put(temp,8,91001); Put(other,0x163,Byte(4));
        Put(wrapper,0,incoming); Put(wrapper,8,123); poise();
        for(int k=0;k<7;++k) {
            Put(row,bw::correctId[k],-1); Put(res,0x9c+4*k,1.f);
            Put(res,0x10+4*k,999); Put(res,0x2c+4*k,999);
        }
    }
    ~Scene() {bw::ForgetRes(res);}
};
static void TrainingAndVisuals() {
    Scene s; s.npc(47700000); Put(s.row,0x330,7750);
    constexpr int ids[]={90000,90010,90020,90030,90040,90300,90060};
    constexpr int slots[]={0x64,0x68,0x178,0x17c,0x180,0x184,0x188};
    Byte rows[7][0x400]{},nodes[7][0x78]{};
    for(int i=0;i<7;++i) {
        Put(s.row,slots[i],ids[i]); Put(nodes[i],0,rows[i]); Put(nodes[i],8,ids[i]);
        if(i<6) Put(nodes[i],0x38,nodes[i+1]);
        if(i<4) Put(rows[i],0x163,Byte(4u<<i));
    }
    Put(rows[4],0x259,Byte(8)); Put(rows[5],0x15f,Byte(128)); Put(rows[6],0x160,Byte(1));
    Put(s.mgr,8,nodes[0]);
    assert(Read<int>(s.chr,0x70)==5 && Read<int>(s.ref,8)==47700000);
    s.poise(95); s.strike(10,0);
    assert(strstr(lastCheck,"reason=poise_left") && !s.fx.sends);
    assert(s.attack(0,70) && s.remaining()==999 && strstr(lastGate,"reason=no_window"));
    s.strike();
    assert(strstr(lastCheck,"npc=47700000 ref=47700000 type70=5 team=7") && strstr(lastCheck,"innate=7f"));
    assert(strstr(lastCheck,"reason=open") && strstr(lastFx,"op=open") && strstr(lastFx,"sync=1 reason=ok"));
    assert(s.fx.sends==1 && Marked(s.chr)==1);
    printf("%s%s",lastCheck,lastFx);
    assert(s.attack(0,70) && s.remaining()==182 && strstr(lastGate,"reason=allow"));
    assert(s.attack(1,60) && s.remaining(1)==192);
    s.advance(9.5f); s.poise(); s.strike();
    assert(strstr(lastCheck,"reason=refresh") && s.fx.sends==2 && s.fx.removed==1);
    assert(Marked(s.chr)==1);
    s.advance(.5f); assert(Marked(s.chr)==1);
    s.advance(14.f); assert(Marked(s.chr)==1); // second break in a row: 15 s
    s.advance(.5f); assert(!Marked(s.chr) && s.fx.removed==2 && !s.fx.expired);
    assert(strstr(lastFx,"op=close") && s.attack(0,70) && s.remaining()==182 && s.remaining(1)==192);
    s.poise(); s.strike(); assert(s.attack(0,70) && s.attack(0,70) && !s.attack(0,70));
    assert(s.maximum()==327 && s.remaining()==327 && s.remaining(1)==192);
    s.advance(19.5f); assert(Marked(s.chr)==1); // third break, after the window had closed: 20 s
    s.advance(.5f); assert(!Marked(s.chr) && Read<void*>(s.mgr,8)==nodes[0]);
    {
        Scene bad; Put(bad.chr,0x68,1); Put(bad.chr,0x70,47700020);
        bad.strike(); assert(!bad.fx.sends && strstr(lastCheck,"reason=npc_mismatch"));
        assert(bad.attack(0,9999) && bad.remaining()==999);
    }
    {
        Scene missing; missing.fx.fail=true; missing.strike();
        assert(strstr(lastFx,"reason=missing") && missing.attack(0,70) && missing.remaining()==182);
        Scene localOnly; Put(localOnly.fx.row,0x259,Byte(0x10)); localOnly.strike();
        assert(!localOnly.fx.sends && strstr(lastFx,"reason=sync_disabled"));
    }
    {
        Scene peer; mine=false; const auto prior=settled;
        peer.strike(); assert(strstr(lastCheck,"reason=remote") && !peer.fx.sends);
        assert(peer.attack(0,9999) && peer.remaining()==999 && strstr(lastGate,"reason=no_window"));
        assert(HookPacketAdd(peer.chr,9797000,2,1.f) && strstr(lastFx,"op=peer_add"));
        // A peer's own hit is settled on the peer (3c82bb), so it admits it too.
        assert(peer.attack(0,100) && peer.remaining()==152 && peer.maximum()==252);
        assert(strstr(lastGate,"owner=0") && strstr(lastGate,"reason=allow") && settled==prior);
        peer.advance(9.f); assert(peer.remaining()==152);
        assert(HookPacketAdd(peer.chr,9797002,3,1.f));
        assert(peer.fx.received==2 && peer.fx.removed==1 && !peer.fx.sends);
        peer.advance(14.f); assert(!HookPacketAdd(peer.chr,9797000,2,1.f));
        assert(Marked(peer.chr)==1 && peer.fx.removed==1);
        assert(!peer.attack(0,152) && settled==prior+1 && peer.maximum()==327);
        peer.advance(1.f); assert(!Marked(peer.chr) && peer.fx.removed==2);
        assert(!peer.fx.sends && strstr(lastFx,"op=peer_close"));
        assert(peer.attack(0,9999) && peer.remaining()==327 && strstr(lastGate,"reason=expired"));
        mine=true;
    }
    puts("BREAK_IMMUNITY_R3_PASS|F6_47700000|npc68_type70|9797000|refresh|expire|peer_settles|stale_packet|no_echo");
}
// Every break of the same enemy adds 5 s to its next window, however long ago the last one was.
static void Breaks() {
    static_assert(bw::WindowFor(0)==10 && bw::WindowFor(1)==15 && bw::WindowFor(3)==25 && bw::WindowFor(15)==85);
    static_assert(bw::VisualFor(0)==9797000 && bw::VisualFor(1)==9797002 && bw::VisualFor(15)==9797016 && bw::VisualFor(40)==9797016);
    static_assert(!bw::IsVisual(9796999) && !bw::IsVisual(9797001) && bw::IsVisual(9797016) && !bw::IsVisual(9797017));
    for(int n=0;n<16;++n) assert(bw::IsVisual(bw::VisualFor(n)) && bw::EarlierFor(bw::VisualFor(n))==n);
    std::atomic<unsigned>* budgets[]={&bw::visualSamples,&bw::edgeSamples,&bw::hitSamples,&bw::gateSamples,&bw::normalSamples};
    unsigned spent[std::size(budgets)]; for(size_t i=0;i<std::size(budgets);++i) spent[i]=budgets[i]->load();
    const auto window=[](Scene& s,int id,float fog) {
        assert(Marked(s.chr)==1 && Read<int>(s.fx.node,8)==id && s.fx.left()==fog);
    };
    const auto lasts=[](Scene& s,float sec) { // admits until sec, not after
        const int was=s.remaining();
        s.advance(sec-.5f); assert(s.attack(0,1) && s.remaining()==was-1);
        s.advance(.5f); assert(!Marked(s.chr) && s.attack(0,1) && s.remaining()==was-1);
    };
    {
        Scene s; s.strike(); window(s,9797000,10); assert(s.attack(0,70) && s.remaining()==182);
        lasts(s,10);
        s.advance(300); s.poise(); s.strike(); // long after the first window closed
        assert(strstr(lastCheck,"sec=15.000") && strstr(lastCheck,"reason=open")); window(s,9797002,15);
        s.strike(); assert(strstr(lastCheck,"reason=already_broken")); window(s,9797002,15); // still down: not a break
        s.advance(3); s.poise(); s.strike(); // inside the second window
        assert(strstr(lastCheck,"sec=20.000") && strstr(lastCheck,"reason=refresh")); window(s,9797003,20);
        lasts(s,20);
        Scene other; other.strike(); window(other,9797000,10); // each enemy counts for itself
        for(int n=3;n<16;++n) {s.poise(); s.strike(); window(s,9797001+n,10.f+5*n); assert(!s.fx.expired);}
        s.poise(); s.strike(); window(s,9797016,85); // past the last row the fog stops first
        s.advance(85); assert(s.fx.expired==1 && !Marked(s.chr)); lasts(s,5);
        bw::HookInit(s.res,s.ref); s.poise(); s.strike(); window(s,9797000,10); // a new enemy at this address
    }
    {
        Scene s; mine=false; // arrived for the fourth break: same length as the owner
        assert(HookPacketAdd(s.chr,9797004,2,1.f)); window(s,9797004,25);
        assert(s.attack(0,70) && s.remaining()==182); lasts(s,25);
        assert(HookPacketAdd(s.chr,9797005,3,1.f)); window(s,9797005,30);
        mine=true; s.poise(); s.strike(); window(s,9797006,35); // took the enemy over and goes on counting
        mine=false; assert(HookPacketAdd(s.chr,9797016,4,1.f)); window(s,9797016,85);
        assert(HookPacketAdd(s.chr,9797016,5,1.f)); s.advance(85); assert(s.fx.expired==1); lasts(s,5);
        mine=true;
    }
    {
        Scene s; mine=false; // joined mid-window: a full list sync carries the share that is left
        assert(HookPacketAdd(s.chr,9797002,2,.5f)); window(s,9797002,7.5f);
        assert(s.attack(0,70) && s.remaining()==182);
        assert(HookPacketAdd(s.chr,9797002,3,.25f)); window(s,9797002,3.75f); lasts(s,3.75f);
        mine=true; s.poise(); s.strike(); window(s,9797003,20); // two breaks so far, not four
    }
    for(size_t i=0;i<std::size(budgets);++i) budgets[i]->store(spent[i]);
    puts("BREAK_IMMUNITY_COUNT_PASS|10_15_20_to_85|kept_after_close|per_enemy|peer_by_id|late_peer|list_sync_share|owner_change|past_last_row");
}
static void fakeGuard(void* sa,float damage,bool flag) {assert(flag); fakeReplay(sa,damage);}
static void fakeRemote(void* sa,const void* packet) {fakeReplay(sa,Read<float>(packet));}
static void PoisePaths() {
    {
        Scene s; bw::HookGuard(s.sa,15.f,true);
        assert(strstr(lastCheck,"path=guard") && strstr(lastCheck,"reason=open") && s.fx.sends==1);
        assert(s.attack(0,70) && s.remaining()==182);
        bw::HookGuard(s.sa,15.f,true); assert(strstr(lastCheck,"reason=already_broken"));
    }
    {
        Scene s; Byte packet[8]{}; Put(packet,0,15.f);
        bw::HookRemote(s.sa,packet);
        assert(strstr(lastCheck,"path=remote") && strstr(lastCheck,"reason=open") && s.fx.sends==1);
        assert(s.attack(0,70) && s.remaining()==182);
    }
    {
        Scene s; Byte packet[8]{}; Put(packet,0,5.f);
        bw::HookRemote(s.sa,packet); assert(strstr(lastCheck,"reason=poise_left") && !s.fx.sends);
        mine=false; bw::HookRemote(s.sa,packet);
        assert(strstr(lastCheck,"reason=remote") && !s.fx.sends);
        mine=true;
    }
    puts("BREAK_IMMUNITY_PATHS_PASS|guard|remote|owner_only_open");
}
static void Run() {
    TrainingAndVisuals();
    PoisePaths();
    Breaks();
    for(int g:{-1,0,7699,7700,7729,7770,7779,7782,9000}) assert(bw::BaseFor(g)==112);
    for(int g:{7730,7759,7780,7781}) assert(bw::BaseFor(g)==252);
    for(int g:{7760,7769}) assert(bw::BaseFor(g)==542);
    for(int g:{-1,7730,7760,7781}) {
        Scene s; Put(s.row,0x330,g); s.strike();
        const int base=bw::BaseFor(g);
        assert(s.attack(0,base-1) && s.remaining()==1 && s.maximum()==base);
        unsigned before=settled;
        for(float factor:{1.3f,1.77f,2.44f,4.f,8.6f,8.6f}) {
            assert(!s.attack(0,s.remaining()));
            assert(s.maximum()==static_cast<int>(base*factor) && s.remaining()==s.maximum());
        }
        assert(settled==before+6 && Read<int>(s.res,0x64)==5 && (Read<int>(s.res,0xb8)&1));
    }
    {
        Scene s;
        assert(s.attack(0,50) && s.remaining()==999);
        s.strike(1,0); s.strike(1,1); s.strike(0,1);
        assert(s.attack(0,50) && s.remaining()==999);
        s.poise(5,9999); s.strike(); assert(s.attack(0,50) && s.remaining()==999);
        s.poise(); s.strike(0,0); assert(s.attack(0,50) && s.remaining()==999);
        s.poise(); s.strike(-0.5f);
        assert(s.attack(0,70) && s.remaining()==182);
        assert(s.attack(1,70) && s.remaining(1)==929 && s.maximum(1)==999);
        Put(s.res,0x48,0.125f); s.advance(5.f);
        assert(s.remaining()==182 && Read<float>(s.res,0x48)==.125f && s.remaining(1)==946);
        s.poise(); bw::HookReplay(s.sa,15.f);
        s.advance(14.75f); assert(s.attack(0,1) && s.remaining()==181);
        s.advance(.25f); assert(s.attack(0,181) && s.remaining()==181);
        s.advance(30.f); assert(s.remaining()==181 && s.remaining(1)==999);
        s.poise(); s.strike(); assert(!s.attack(0,181) && s.remaining()==327);
        s.advance(20.f); assert(s.remaining()==327 && Read<void*>(s.mgr,8)==s.innate);
        assert(bw::HookBase(s.chr,0)==327 && bw::HookBase(s.chr,1)==999);
        assert(s.attack(0,50) && s.remaining()==327);
    }
    {
        Scene s;
        Put(s.row,8,1004); s.strike();
        assert(!s.attack(0,252) && s.maximum()==399 && s.remaining()==399);
        assert(bw::HookBase(s.chr,0)==252);
        assert(s.attack(0,31) && s.remaining()==368);
        Put(s.innate,0x38,s.temp); assert(s.attack(0,1000) && s.remaining()==368);
        assert(strstr(lastGate,"reason=temporary") && strstr(lastGate,"otherId=91001"));
        s.advance(1.f); assert(s.remaining()==368);
        Put(s.other,0x163,Byte(8)); assert(s.attack(0,10) && s.remaining()==358);
        assert(s.attack(1,1000) && s.remaining(1)==999);
        Put(s.mgr,8,s.temp); Put(s.temp,0x38,s.innate); Put(s.innate,0x38,(void*)nullptr);
        Put(s.other,0x163,Byte(4)); assert(s.attack(0,1000) && s.remaining()==358);
        for(unsigned flag:{1u,2u,0x40000u,0x80000u,0x80000000u}) {
            Put(s.temp,0x68,flag); const int was=s.remaining();
            assert(s.attack(0,1) && s.remaining()==was-1);
        }
        Put(s.temp,0x68,0u); Put(s.row,0x224,91001);
        assert(s.attack(0,5) && s.remaining()==348);
    }
    for(int i=0;i<32;++i) {
        Scene s; Put(s.row,0x64,0); Put(s.row,i<8 ? 76+i*4 : i<16 ? 376+4*(i-8) : 488+4*(i-16),91000);
        Put(s.innate,8,91000); Put(s.disable,0x163,Byte(60)); Put(s.disable,0x259,Byte(8));
        Put(s.disable,0x15f,Byte(128)); Put(s.disable,0x160,Byte(1));
        s.strike();
        for(int k=0;k<7;++k) {
            assert(s.attack(k,250) && s.remaining(k)==2 && s.maximum(k)==252);
            if(k==3) assert(!s.attack(3,1,118) && s.remaining(3)==1 && s.maximum(3)==252);
            assert(!s.attack(k,2) && s.remaining(k)==327);
        }
    }
    for(int test=0;test<8;++test) {
        Scene s;
        if(test==0) Put(s.chr,0,imageBase+kPlayerVtableRva);
        if(test==1) {Put(s.chr,0,imageBase+kPlayerVtableRva); Put(s.chr,0x74,Byte(6));}
        if(test==2) Put(s.chr,0x74,Byte(8));
        if(test==3) s.npc(600030000);
        if(test==4) s.npc(600039999);
        if(test==5) Put(s.chr,0,uintptr_t(123));
        if(test==6) Put(s.chr,0x5b8,(void*)nullptr);
        if(test==7) mine=false;
        const unsigned before=settled;
        s.strike(); assert(s.attack(0,9999) && settled==before && s.remaining()==999);
        mine=true; assert(s.attack(0,9999) && settled==before);
    }
    {
        Scene s; s.strike(); mine=false;
        unsigned before=settled;
        // Lost the enemy inside its own window: keep timing it like a peer.
        assert(!s.attack(0,9999) && settled==before+1 && s.maximum()==327);
        s.advance(1); assert(Marked(s.chr)==1);
        mine=true; assert(s.attack(0,100) && s.remaining()==227);
        s.advance(9); assert(!Marked(s.chr) && strstr(lastFx,"op=peer_close"));
        before=settled; // the 32-slot loop already used up the GATE budget
        assert(s.remaining()==227 && s.attack(0,9999) && s.remaining()==227 && settled==before);
        s.poise(); s.strike(); Put(s.chr,0x78,uint64_t(1));
        assert(s.attack(0,9999) && settled==before);
        s.poise(); s.strike(); bw::HookInit(s.res,s.ref);
        assert(s.attack(0,9999) && settled==before);
        s.poise(); s.strike(); bw::enabled=false;
        assert(s.attack(0,9999) && settled==before);
        bw::enabled=true;
    }
    for(auto& count:bw::samples) assert(count.load()>0 && count.load()<=64);
    assert(bw::edgeSamples.load()<=96 && bw::hitSamples.load()<=128 && bw::gateSamples.load()==128);
    assert(bw::identitySamples.load()>0 && bw::identitySamples.load()<=16);
}
} // namespace break_test

static void TestBreakWindow() {
    namespace bw=break_window;
    using namespace break_test;
    char path[MAX_PATH]{},env[MAX_PATH]{};
    const DWORD len=GetEnvironmentVariableA("ELDENNR_NR_EXE",env,MAX_PATH);
    if(len>0 && len<MAX_PATH) strcpy_s(path,env);
    // Read-only file image, no loader initialization, no entry point execution.
    HMODULE file=LoadLibraryExA(path,nullptr,LOAD_LIBRARY_AS_IMAGE_RESOURCE|LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
    assert(file);
    const auto disk=reinterpret_cast<uintptr_t>(file)&~uintptr_t(3);
    assert(!bw::Mismatch(disk));
    const auto pe=reinterpret_cast<const IMAGE_NT_HEADERS64*>(disk+reinterpret_cast<const IMAGE_DOS_HEADER*>(disk)->e_lfanew);
    assert(pe->Signature==IMAGE_NT_SIGNATURE);
    assert(Read<uintptr_t>(reinterpret_cast<void*>(disk+kEnemyVtableRva),0x5b8)==pe->OptionalHeader.ImageBase+0x4da860);
    auto mock=static_cast<Byte*>(VirtualAlloc(nullptr,0xf00000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    assert(mock);
    for(auto& g:bw::guards) memcpy(mock+g.rva,g.bytes,g.n);
    memcpy(mock+0x42cd70,kNativeAuxGate,sizeof(kNativeAuxGate));
    assert(!bw::Mismatch(reinterpret_cast<uintptr_t>(mock)));
    for(auto& g:bw::guards) {
        mock[g.rva]^=1;
        assert(bw::Mismatch(reinterpret_cast<uintptr_t>(mock))==g.rva);
        mock[g.rva]^=1;
    }
    for(auto& p:bw::paths) {
        assert(!bw::Mismatch(disk,p));
        for(size_t i=0;i<p.n;++i) memcpy(mock+p.guards[i].rva,p.guards[i].bytes,p.guards[i].n);
        assert(!bw::Mismatch(reinterpret_cast<uintptr_t>(mock),p));
        for(size_t i=0;i<p.n;++i) {
            const size_t last=p.guards[i].rva+p.guards[i].n-1;
            mock[last]^=1;
            assert(bw::Mismatch(reinterpret_cast<uintptr_t>(mock),p)==p.guards[i].rva);
            assert(!bw::Mismatch(reinterpret_cast<uintptr_t>(mock)));
            mock[last]^=1;
        }
    }
    // Replay both branches of the unmodified subtractor including its two
    // relative calls. 42e450 returns immediately for an absent Correct row.
    constexpr Byte cap[]={0xb8,5,0,0,0,0xc3};
    assert(!memcmp(reinterpret_cast<void*>(disk+0xe82990),cap,sizeof(cap)));
    memcpy(mock+0xe82990,cap,sizeof(cap)); mock[0x42e450]=0xc3;
    FreeLibrary(file);
    DWORD old{}; assert(VirtualProtect(mock,0xf00000,PAGE_EXECUTE_READ,&old));
    FlushInstructionCache(GetCurrentProcess(),mock,0xf00000);
    subtract=reinterpret_cast<Subtract>(mock+0x42cd70);
    auto saved=originalAux; auto savedPacket=originalPacketAdd;
    originalPacketAdd=fakeReceive; bw::addVisual=fakeAdd; bw::removeVisual=fakeRemove; bw::testLog=observe;
    originalAux=fakeAux; bw::gate=fakeGate; bw::hit=fakeHit; bw::replay=fakeReplay;
    bw::guardBreak=fakeGuard; bw::remoteBreak=fakeRemote;
    bw::init=fakeInit; bw::tick=fakeTick; bw::baseResist=fakeBase; bw::owner=fakeOwner;
    bw::enabled=true;
    Run();
    bw::enabled=false; originalAux=saved; originalPacketAdd=savedPacket; bw::testLog=nullptr;
    VirtualFree(mock,0,MEM_RELEASE);
    puts("BREAK_IMMUNITY_PASS|disk_abi_and_mismatch|native_subtract|7_kinds|32_slots|owner_only|refresh_10s_plus_half|temporary_blocks|decay|proc_cap|NOT_GAMEPLAY");
}
