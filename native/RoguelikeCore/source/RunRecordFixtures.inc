// Synthetic tables use the same sorted (id, row index) directory and 64-bit offsets as the game.
// No game addresses, files, live network, or saves are used.
namespace run_record {
namespace check {
template<class T> void Put(UP at,T value) { memcpy(reinterpret_cast<void*>(at),&value,sizeof value); }
struct File {
    alignas(16) U8 data[12288]{};
    param::Table t{};
    void Begin(U32 n) {
        t.file=reinterpret_cast<UP>(data); t.ids=t.file+11000; t.count=n; t.bytes=11000;
        data[0x2D]=4; data[0x2E]=2;
    }
    UP Set(U32 i,U32 id) {
        Put(t.ids+8*i,id); Put(t.ids+8*i+4,i);
        const UP offset=512+1200*i;
        Put(t.file+0x48+24*i,offset);
        return t.file+offset;
    }
};
inline bool Msg(U32 packed,int fmg,U32 id,char (&out)[kNameBytes]) noexcept {
    if (fmg==51) {
        if (id>=30000001 && id<=30000005) { sprintf_s(out,"new-%u",id); return true; }
        if (id==9990030) strcpy_s(out,"山顶的恩惠");
        else if (id==9990040) strcpy_s(out,"受黑夜所伤，永不愈合的伤痕");
        else if (id==777888) strcpy_s(out,"future");
        else return false;
    } else if (id>=9402501 && id<=9402504) sprintf_s(out,"血星的盟誓+%u",id-9402500);
    else if (ByItem(packed)) return false; // real cards without GoodsName
    else sprintf_s(out,"item-%08x",packed);
    return true;
}
inline bool Goods(U32 item,U8& tier) noexcept {
    const U32 id=item&0x0fffffffu;
    tier=3;
    return id==20000009 || (id>=9402501 && id<=9402504);
}
inline void Clear() noexcept {
    memset(&v,0,sizeof v); memset(slotKey,0,sizeof slotKey); memset(slotGot,0,sizeof slotGot);
    lines=0; pressure=0; clock=0; day=0; ResetPowers();
}
inline bool Named(const View& view,U32 item,const char* text) {
    for (U32 i=0;i<view.rows;++i) {
        const Row& r=view.row[i];
        if (r.item==item && r.kind==KindPower && r.name<view.names && !strcmp(view.name[r.name],text)) return true;
    }
    return false;
}
}
inline int Fixtures() {
    using namespace check;
    unsigned checks=0;
    auto test=[&](bool ok,const char* label) { ++checks; if (!ok) printf("RUN_RECORD_FAIL|%s\n",label); return ok; };
    File g{},p{},s{}; g.Begin(1); p.Begin(7); s.Begin(6);
    const UP carrier=g.Set(0,5678); Put(carrier+0x3E,U8(11)); Put(carrier+0x54,30u);
    const U32 ids[]={4,5,10,20,21,30,123456};
    const U32 effects[]={6999300,6999400,6999300,9730,9732,6999100,7654321};
    for (U32 i=0;i<7;++i) Put(p.Set(i,ids[i]),effects[i]);
    const U32 keys[]={9730,9732,6999100,6999300,6999400,7654321};
    const U32 texts[]={1000100,1000102,9990010,9990030,9990040,777888};
    for (U32 i=0;i<6;++i) {
        const UP row=s.Set(i,keys[i]); Put(row+0x141,std::int8_t(i==0?8:i==1?-1:7)); Put(row+0x39C,texts[i]);
    }
    if (!test(param::Build(g.t,p.t,s.t) && favorCount.load()==4,"carrier_save_text_filter")) return 1;
    fixtureName=&Msg; fixtureGoods=&Goods; const int was=abi.exchange(1);
    constexpr U32 mountain=kFavor|4, wound=kFavor|5, first=kGoods|8100000, other=kGoods|8410000;
    if (!test(FavorItem(6999300)==mountain && FavorText(10)==9990030 && FavorItem(7654321)==(kFavor|123456),"alias_and_future")) return 2;
    if (!test(!InstalledItem(9730) && !InstalledItem(9732) && !InstalledItem(6999100) &&
        !InstalledItem(99832001) && !InstalledItem(8972130) && !InstalledItem(8979011),"internal_environment")) return 3;
    Clear();
    { ChoiceScope a(1,first,8100000,1);
      ChoiceScope b(1,other,8410000,1);
      ChoiceScope c(1,first,8100000,1);
      if (!test(InChoice(1,first,8100000) && !InChoice(2,first,8100000),"reentry_scope")) return 4; }
    if (!test(!v.rows && !choiceTop && earlyN==2,"before_clock")) return 5;
    clock=3; day=1; Start();
    if (!test(v.rows==2 && v.row[0].item==first && Recorded(first)==1 && Recorded(other)==1 && v.row[1].sec==3,"nested_cards")) return 6;
    if (!test(v.row[0].from==FromPick && v.row[1].from==FromCard,"early_from")) return 28;
    alignas(16) U8 owner[0x200]{},mgr[0x20]{},nodes[6][0x80]{};
    const UP actor=reinterpret_cast<UP>(owner),manager=reinterpret_cast<UP>(mgr);
    Put(actor+0x190,manager); Put(manager+0x10,actor); Put(manager+8,reinterpret_cast<UP>(nodes));
    const U32 list[]={8100000,6999310,6999300,99832001,9732,6999400};
    for (U32 i=0;i<6;++i) {
        const UP node=reinterpret_cast<UP>(nodes[i]); Put(node+8,list[i]);
        if (i<5) Put(node+0x38,node+0x80);
    }
    Put(reinterpret_cast<UP>(nodes[5])+0x68,2u);
    U32 items[4096],n=0;
    if (!test(Snapshot(actor,items,n) && n==3,"active_only")) return 7;
    Observe(items,n,true); ResolveOpening(Origin::Fresh); Observe(items,n,false);
    if (!test(v.rows==4 && Recorded(first)==1 && Recorded(kGoods|11)==1 && Recorded(mountain)==1 &&
        v.row[1].sec==3 && v.row[1].day==1 && !v.row[1].tier && Named(v,mountain,"山顶的恩惠"),"opening_restore")) return 8;
    clock=52; { ChoiceScope a(1,first,8100000,2); } Observe(items,n,false);
    if (!test(Recorded(first)==3 && v.row[4].sec==52,"genuine_repick")) return 9;
    Put(reinterpret_cast<UP>(nodes[5])+0x38,reinterpret_cast<UP>(nodes));
    if (!test(!Snapshot(actor,items,n),"cycle")) return 10;
    for (U32 i=0;i<520;++i) { clock=60+i; Got(i<100 ? 10000+i : kGoods+10000+i%100,1); }
    if (!test(v.rows==kRows && pressure && Recorded(mountain)==1 && Recorded(first)==3,"rows_full")) return 11;
    for (U32 i=0;i<800;++i) Got(50000+i,1);
    if (!test(v.names==kNames,"names_full")) return 12;
    Power(kGoods|8500102,1); Grant(wound,1,false);
    if (!test(Named(v,kGoods|8500102,"强人卢恩") && Named(v,wound,"受黑夜所伤，永不愈合的伤痕") &&
        Named(v,mountain,"山顶的恩惠") && Recorded(first)==3,"power_after_slot_overflow")) return 13;
    for (U32 i=0;i<v.rows;++i) if (v.row[i].kind!=KindPower) {
        char expected[kNameBytes]{}; Msg(v.row[i].item,11,0,expected);
        if (!test(v.row[i].name<v.names && !strcmp(v.name[v.row[i].name],expected),"no_stale_names")) return 14;
    }
    static PeerMsg m{}; m.n=static_cast<std::uint16_t>(kRows); m.h.seq=1;
    for (U32 i=0;i<kRows;++i) m.e[i]={10000+i,1,static_cast<std::uint16_t>(i),KindGear,1,0};
    m.e[0]={first,1,0,KindPower,1,0};
    m.e[381]={mountain,1,381,KindPower,0,2};
    m.e[382]={other,2,382,KindPower,2,U8(2|FromTree<<3)};
    m.e[1].flags=0xF8;   // a later From this Core does not know
    m.e[383]={kFavor|123456,1,383,KindPower,0,2};
    pKeys=kPeerSlots-10;
    if (!test(PeerTake(321,reinterpret_cast<const unsigned char*>(&m),int(sizeof m)) && pmN==1,"peer_receive")) return 15;
    static View got{}; got.size=sizeof got;
    if (!test(EldenNR_RunRecordPeerPollV1(321,&got,0)>1 && got.names==kNames && got.rows==kNames && pDrops &&
              got.row[0].item==first && got.row[253].item==mountain && got.row[254].count==2 && got.row[255].item==(kFavor|123456) &&
              Named(got,mountain,"山顶的恩惠") && Named(got,other,"强化闪避") && Named(got,kFavor|123456,"future"),"peer_priority_order")) return 16;
    if (!test(got.row[254].from==FromTree && got.row[254].day==1 && !got.row[254].lost && !got.row[253].from && !got.row[1].from,"peer_from")) return 29;
    char longName[kNameBytes]{};
    if (!test(Text(kGoods|9100030,longName) && *longName && MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,longName,-1,nullptr,0)>0,
              "long_training_name")) return 19;
    Clear(); Start(); Got(7001,1); Got(7001,1); Lost(7001,1); Got(7001,1); Got(kGoods|1234,3); Lost(kGoods|1234,1);
    if (!test(v.rows==2 && v.row[0].count==1 && v.row[1].count==3,"gear_once_back_spent")) return 17;
    Hub(); Power(first,1); if (!test(v.rows==2,"hub")) return 18;
    // Initial evidence is withheld, never real choices. Exercise both matches and the 20 s no-match path.
    for (int mode=0;mode<3;++mode) {
        Clear();
        relic_sys::runsave::State state{};
        state.have=mode!=0; state.cand.run=22;
        Grant(first,1,false); Grant(mountain,1,false);
        if (mode==2) Power(other,1);
        clock=3; day=1; Start();
        const U32 existing[]={first,mountain};
        Observe(existing,2,true); ResolveOpening(RunOrigin(state));
        if (!test(mode==0?v.rows==2:!Recorded(first)&&!Recorded(mountain),"pending_no_old_rows")) return 20;
        clock=8; day=2;
        { ChoiceScope pick(1,first,8100000,1); }
        if (!test(Recorded(first)==(mode?1u:2u),"pending_same_id_pick")) return 21;
        { ChoiceScope pick(1,kGoods|8500102,8500102,1); }
        Grant(wound,1,false); // first appears after the initial snapshot
        Observe(existing,2,false);
        clock=23;
        state.decided=true; state.restored=relic_sys::runsave::CanRestore(state,mode==2?22u:33u);
        ResolveOpening(RunOrigin(state)); ResolveOpening(RunOrigin(state));
        Observe(existing,2,false); Grant(first,1,false); Grant(mountain,1,false);
        if (mode==2) {
            if (!test(state.restored && Recorded(first)==1 && !Recorded(mountain) && Recorded(other)==1 &&
                v.row[0].sec==3 && v.row[1].sec==8 && v.rows==4,"restored_silent_reapply_real_picks_kept")) return 22;
        } else if (!test(!state.restored && Recorded(first)==2 && Recorded(mountain)==1 && v.rows==5 &&
                  v.row[0].sec==3 && v.row[1].sec==3 && v.row[1].day==1 && v.row[2].sec==8 &&
                  v.row[2].day==2,"new_run_opening_time_and_order")) return 23;
        if (!test(Recorded(kGoods|8500102)==1 && Recorded(wound)==1,"pending_new_grants")) return 24;
    }
    printf("RUN_RECORD_REJOIN_PASS|matched|different|no_file|wait_20s|preclock|same_id_pick|new_direct|opening_time\n");
    // Use real PARAM parsing and FMG text ids, deliberately absent from the generated snapshot.
    Clear(); Start(); favorCount=0;
    g.Begin(7); p.Begin(7); s.Begin(7);
    for (U32 i=0;i<7;++i) {
        const UP goods=g.Set(i,20000001+i); Put(goods+0x3E,U8(11)); Put(goods+0x54,4000u+i); Put(goods+0x78,U8(2));
        Put(p.Set(i,4000+i),60000001u+i);
        const UP row=s.Set(i,60000001+i);
        Put(row+0x141,std::int8_t(i>=4?-1:10)); Put(row+0x39C,30000001u+i);
        if (i>=4) {
            const UP off=10100+200*i-800;
            Put(g.t.file+0x50+24*i,off);
            const char* label=i==4?"[Permanent Buff (R)] valid":i==5?"[Permanent Buff Internal] emitter":"[Key Item] token";
            memcpy(reinterpret_cast<void*>(g.t.file+off),label,strlen(label)+1);
        }
    }
    if (!test(param::Build(g.t,p.t,s.t) && cardCount.load()==5 && !InstalledItem(60000006) &&
          !InstalledItem(60000007) && !Previous(60000001),"dynamic_join_and_transient_filter")) return 25;
    const U32 x=kGoods|20000001,y=x+1,z=x+2,u=x+3;
    const U32 on[]={InstalledItem(60000001)};
    Observe(on,1,true); ResolveOpening(Origin::Fresh);
    { ChoiceScope a(1,y,60000002,1);
      Installed(1,y,60000002); Installed(1,InstalledItem(60000003),60000003);
      { ChoiceScope same(1,y,60000002,1); }
      { PostScope child; Installed(1,x,60000001); }
    }
    Installed(1,InstalledItem(60000004),60000004); Installed(1,u,60000004);
    Power(x+4,1); Power(x+5,1);
    if (!test(v.rows==5 && v.row[0].tier==2 && Named(v,x,"new-30000001") && Named(v,y,"new-30000002") &&
          Named(v,z,"new-30000003") && Named(v,u,"new-30000004") && Named(v,x+4,"new-30000005") &&
          Recorded(y)==1 && Recorded(x)==1 && Recorded(u)==1,"new_cards_all_sources_no_helper")) return 26;
    if (!test(v.row[0].from==FromOther && v.row[1].from==FromPick && v.row[2].from==FromCard && v.row[3].from==FromOther && v.row[4].from==FromPick,
              "from_installed_pick_card")) return 30;
    // The same cards hung by the tree, by a relic and by nothing we know; then one of them really picked.
    {
        const auto saved=relic_sys::st.want;
        relic_sys::Want w{};
        w.add(60000001); w.addOnce(60000002); w.treeN=w.n; w.treeOnceN=w.onceN;
        w.add(60000001); w.add(60000003); w.addOnce(60000004);
        relic_sys::st.want=w;
        Clear(); Start();
        const U32 hung[]={x,y,z,u};
        Observe(hung,3,true); ResolveOpening(Origin::Fresh); Observe(hung,4,false);
        Installed(1,x+4,60000005);
        { ChoiceScope a(1,x,60000001,1); }
        { PostScope post; ChoiceScope a(1,y,60000002,1); }
        tarnished_fate::giving=true; { ChoiceScope a(1,z,60000003,1); } tarnished_fate::giving=false;
        { ChoiceScope mate(0,u,60000004,1); ChoiceScope a(1,u,60000004,1); }
        constexpr U8 want[]={FromTree,FromTree,FromRelic,FromRelic,FromOther,FromPick,FromCard,FromCard,FromPick};
        bool same=v.rows==std::size(want);
        for (U32 i=0;same && i<v.rows;++i) same=v.row[i].from==want[i];
        relic_sys::st.want=saved;
        if (!test(same && Recorded(x)==2 && Recorded(u)==2,"from_tree_relic_other_then_picked")) return 31;
    }
    printf("RUN_RECORD_FROM_PASS|pick|card|tree|relic|other|early|peer\n");
    cardCount=0; Clear(); Start();
    Power(kGoods|20000009,1); Power(kGoods|20000010,1);
    if (!test(v.rows==1 && v.row[0].tier==3 && v.row[0].item==(kGoods|20000009),"lookup_fallback_no_catalog")) return 27;
    printf("RUN_RECORD_DYNAMIC_PASS|new_goods|chain|direct|opening|name_51|transient|exclude_internal|fallback_goods_10\n");
    Clear(); collecting=false; fixtureName=nullptr; fixtureGoods=nullptr; abi.store(was); favorCount=0;
    PeerClear(); memset(pKey,0,sizeof pKey); pKeys=pTexts=pLines=pDrops=pmVersion=0;
    printf("RUN_RECORD_SELFTEST_PASS|checks=%u|384_rows|256_names|512_slots|peer11|nested|opening|restore|repeat|future|gear|NOT_GAMEPLAY\n",checks);
    return 0;
}
}  // namespace run_record
