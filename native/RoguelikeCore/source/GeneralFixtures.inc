template<class Check> void Test(Check& check){
    check(Share(400,100).hp==40&&Share(400,100).fp==90&&Share(400,20).hp==320&&Share(400,20).fp==20&&Share(400,0).hp==400,"rennala_split");
    for(int hp=1;hp<2000;++hp)for(int fp:{0,1,2,40,1000}){
        auto x=Share(hp,fp);
        if(x.hp!=hp-std::min(hp*9/10,4*fp)||x.fp>fp||x.fp!=(hp-x.hp+3)/4)check(false,"general_rounding");
    }
    check(CanDrink(1,1,1000)&&CanDrink(1,1000,1000)&&!CanDrink(1,0,1000)&&!CanDrink(1,1001,1000)&&!CanDrink(0,500,1000)&&!CanDrink(1,500,0),"vyke_can_drink");
    DodgeWindow dodge{};dodge.Sample(true,true,27001,540);dodge.Sample(true,false,27001,555);
    check(dodge.end==622&&!dodge.inRoll,"two_frames");dodge.Sample(false,false,0,560);
    check(!dodge.end,"dodge_removed");dodge.Sample(true,true,500001,570);dodge.Sample(true,false,500001,585);
    check(!dodge.end,"no_interaction");
    for(int layers:{1,2,4}){
        double remainder=.5;int cost=0;
        for(int k=0;k<1000;++k)cost-=Reduced(-12,layers,remainder);
        check(std::abs(cost-12000*std::pow(.93,layers))<.51,"action_stamina");
    }
    int carry=0,total=0;for(int i=0;i<4;++i)total+=Combo(3,carry);
    check(total==15&&Combo(8,carry)==10,"millicent_quarters");
    check(Unguarded(1,0,true)&&!Unguarded(1,4,true)&&!Unguarded(1,0x84,true)&&Unguarded(1,0x13,true)&&!Unguarded(0,0,true)&&!Unguarded(1,0,false),"millicent_unguard");
    {
        Code c;GuardRelay(c,0x1122334455667788ull,GuardSites[0].bytes,GuardSites[0].size);
        Code d;GuardRelay(d,0x1122334455667788ull,GuardSites[1].bytes,GuardSites[1].size);
        check(c.b.size()==125&&d.b.size()==126&&c.b.back()==0xc3&&c.b[54]==0x48&&c.b[55]==0xb8&&c.b[56]==0x88&&c.b[63]==0x11&&c.b[64]==0xff&&c.b[65]==0xd0
            &&memcmp(c.b.data()+114,GuardSites[0].bytes,10)==0&&memcmp(d.b.data()+114,GuardSites[1].bytes,11)==0,"millicent_relay");
    }
    {
        Runtime v{};unsigned fires=0;v.cleanseUntil=5000+1000;
        for(Time now=5000;now<=6400;now+=16)fires+=CleanseTick(v,now);
        check(std::size(VykeCures)==14&&VykeCures[0]==604000&&VykeCures[13]==604013&&VykeWard==8974026&&VykeResist==8974027&&fires>=9&&fires<=10&&!v.cleanseUntil
            &&!CleanseTick(v,6500),"vyke_cleanse");
    }
    Runtime t{};
    check(!Threshold(t,400,1000,1,false),"low_first_sample");
    check(!Threshold(t,501,1000,2,false)&&Threshold(t,500,1000,3,false)&&!Threshold(t,1,1000,4,false),"threshold");
    Threshold(t,700,1000,5,false);
    check(!Threshold(t,100,1000,180002,false),"cooldown");
    Threshold(t,999,1000,180002,false);
    check(Threshold(t,100,1000,180003,false)&& !Threshold(t,500,1000,180005,true)&& !Threshold(t,700,1000,180006,false)&&Threshold(t,499,1000,180007,false)&&!Threshold(t,0,1000,180008,true),"grace");
    U8 atk[0x200]{};const UP a=reinterpret_cast<UP>(atk);atk[0x1ca]=130;
    check(!Heavy(200000,a)&&Heavy(200100,a)&&Heavy(200305,a),"strong_hits");
    check(!Heavy(960320,a)&&Heavy(960325,a)&&!Heavy(960350,a)&&!Heavy(960355,a)&&Heavy(960360,a)&&Heavy(960365,a)&&!Heavy(960380,a),"running_jump_heavy");
    {
        U8 flip[0x200]{};const UP bladeRow=reinterpret_cast<UP>(flip);
        flip[0x4e]=122;flip[0x4f]=102;
        for(U32 n=0;n<3;++n)check(!Heavy(1267160u+n,bladeRow),"wylder_wave_not_blade");
        flip[0x1c9]=127;flip[0x1ca]=130;
        for(U32 n=0;n<22;++n)check(Heavy(1267300u+n,bladeRow),"wylder_jump_heavy");
        const U32 mask=::style::RowMask(bladeRow);
        check((mask&::style::B(::style::Jump))&&!(mask&::style::B(::style::Charge)),"wylder_jump_without_charge");
        flip[0x1c8]=100;
        check(::style::RowMask(bladeRow)==(mask|::style::B(::style::Charge)),"wylder_charged_jump");
    }
    atk[0x4e]=112;check(Heavy(600000091,a),"weapon_art");
    atk[0x4e]=0;
    for(U32 i:{30300860u,30300862u,1612000u,6751900u,6751901u,6751902u,6751903u})check(Heavy(i,a),"art_source");
    atk[0x4e]=100;atk[0x4f]=105;
    check(!Heavy(20000105,a)&&!Heavy(20000115,a)&&!Heavy(200100,a),"charged_arrow");
    {   // 亚历山大: any layer of the native queue counts, a finished clip leaves it
        namespace si=sinner_invasion;
        alignas(16) U8 ta[0x100]{},chr[0x200]{};UP mods[0x60]{};
        *reinterpret_cast<UP*>(chr+0x1b8)=reinterpret_cast<UP>(mods);mods[3]=reinterpret_cast<UP>(ta);
        *reinterpret_cast<UP*>(ta)=imageBase+si::TimeActVtableRva;
        const int keptSlot=si::timeActSlot.exchange(3);const UP actor=reinterpret_cast<UP>(chr);
        for(int k=0;k<10;++k)*reinterpret_cast<int*>(ta+0x20+k*0x14)=-1;
        U32 w=0;const auto push=[&](int id){*reinterpret_cast<int*>(ta+0x20+w*0x14)=id;w=(w+1)%10;*reinterpret_cast<U32*>(ta+0xe8)=w;};
        int clip=-1;push(23000000);push(376000400);check(!Swinging(actor,clip)&&clip==-1,"swing_idle");
        push(23030500);push(376000400);check(Swinging(actor,clip)&&clip==23030500,"swing_strong_under_a_layer");
        for(int k=0;k<5;++k){push(23030000);push(376000400);}
        clip=-1;check(!Swinging(actor,clip),"swing_ends");
        push(604040000);check(Swinging(actor,clip)&&clip==604040000,"swing_skill");
        for(int k=0;k<10;++k)push(404045000);check(!Swinging(actor,clip),"swing_spell");
        check(RangedType(51)&&RangedType(57)&&!RangedType(13)&&!RangedType(-1)&&Swing==8974028,"swing_ranged");
        *reinterpret_cast<UP*>(ta)=0;check(!Swinging(actor,clip),"swing_unknown_module");
        si::timeActSlot=keptSlot;
    }
    check(Broken({a,12,0},{a,0,1})&&!Broken({a,0,1},{a,0,1})&&!Broken({a,12,0},{a,0,0}),"stance_break");
    for(Time cd:{1000,20000,180000}){
        Timer timer{};check(timer.Fire(10,cd)&&!timer.Fire(9+cd,cd)&&timer.Fire(10+cd,cd),"cooldown_edges");
    }
    {   // 祖灵之民: one marker = one payment, a marker still on (or an unreadable list) = none
        alignas(8) U8 who[0x200]{},list[0x20]{},one[0x80]{},two[0x80]{};
        const UP chr=UP(who),mgr=UP(list),card=UP(one),mark=UP(two);
        check(!Spent(chr,Kill),"kill_marker_no_list");
        *reinterpret_cast<UP*>(chr+0x190)=mgr;*reinterpret_cast<UP*>(mgr+0x10)=chr;
        check(Spent(chr,Kill),"kill_marker_gone");
        *reinterpret_cast<UP*>(mgr+8)=card;*reinterpret_cast<UP*>(card+0x38)=mark;
        *reinterpret_cast<U32*>(card+8)=Bless;*reinterpret_cast<U32*>(mark+8)=Kill;
        check(!Spent(chr,Kill),"kill_marker_still_on");
        *reinterpret_cast<U32*>(mark+0x68)=0x80000000u;check(Spent(chr,Kill),"kill_marker_removed");
    }
    int types[6]={1,1,3,0,0,0};
    check(Distinct(types)==2,"weptype_once");types[1]=5;check(Distinct(types)==3,"swap");
    check(Steps(4)==0&&Steps(199)==39&&Steps(200)==40&&Steps(9999)==200,"fp_cap");
    for(U32 id:{Variety,Arcane,Gough}){
        hp_skill::Row r{};*reinterpret_cast<U32*>(r.bytes+hp_skill::Text)=id;
        const UP src=reinterpret_cast<UP>(&r);alignas(8) U8 buf[0x80]{},actor[0x200]{},manager[0x20]{};
        const UP n=UP(buf),p=UP(actor),m=UP(manager);auto* node=reinterpret_cast<UP*>(n);
        node[0]=src;node[1]=id;*reinterpret_cast<UP*>(p+0x190)=m;
        Bind(p,m,n,id,2);check(node[0]==src,"backref");
        *reinterpret_cast<UP*>(m+0x10)=p;buf[0x68]=2;
        Bind(p,m,n,id,2);check(node[0]==src,"inactive");buf[0x68]=0;
        for(int k:{1,6,4,0}){
            Bind(p,m,n,id,k);check(node[0]!=src&&Read<U32>(node[0]+hp_skill::Text)==id,"private_row");
            for(auto off:hp_skill::Rates)check(std::abs(Read<float>(node[0]+off)-(1.f+(id==Arcane?.003f:id==Gough?0.035f:.03f)*k))<.00001f&&Read<float>(src+off)==0,"dynamic_rate");
        }
    }
    {   // 盲眼戈夫的觉悟: every live glance row counts, a pending, switched-off or other row does not; a changed weapon changes the rate
        alignas(8) U8 who[0x200]{},list[0x20]{},node[6][0x80]{};static hp_skill::Row row[6]{};
        const UP chr=UP(who),mgr=UP(list);*reinterpret_cast<UP*>(chr+0x190)=mgr;*reinterpret_cast<UP*>(mgr+0x10)=chr;*reinterpret_cast<UP*>(mgr+8)=UP(node[0]);
        const U8 chance[]={0,10,5,3,50,8};const U32 ids[]={Gough,Glance,8821050,8821000,8821050,777};
        for(int k=0;k<6;++k){
            *reinterpret_cast<UP*>(node[k])=UP(row[k].bytes);*reinterpret_cast<U32*>(node[k]+8)=ids[k];if(k<5)*reinterpret_cast<UP*>(node[k]+0x38)=UP(node[k+1]);
            *reinterpret_cast<std::uint16_t*>(row[k].bytes+0x156)=k&&k<5?2121:0;row[k].bytes[0x3c6]=chance[k];
        }
        *reinterpret_cast<U32*>(row[0].bytes+hp_skill::Text)=Gough;*reinterpret_cast<U32*>(node[4]+0x68)=2;
        const auto rate=[&]{Dynamic(chr,mgr,UP(node[0]),Gough);return Read<float>(Read<UP>(UP(node[0]))+56);};
        check(Glances(mgr)==18&&std::abs(rate()-1.630f)<.0001f,"gough_sum");
        *reinterpret_cast<U32*>(node[2]+0x68)=0x40000;check(Glances(mgr)==13&&std::abs(rate()-1.4550f)<.0001f,"gough_weapon_gone");
        *reinterpret_cast<U32*>(node[4]+0x68)=0;check(Glances(mgr)==63,"gough_curse_on");
        node[0][0x68]=2;const UP kept=Read<UP>(UP(node[0]));Dynamic(chr,mgr,UP(node[0]),Gough);check(Read<UP>(UP(node[0]))==kept,"gough_pending_card");
        printf("GOUGH_PASS|give=10|per=3.5|sum|gone|pending\n");
    }
    skillcharge::b2b::Test(check);
    U8 skill[64]{};const UP s=reinterpret_cast<UP>(skill);skill[0x21]=3;
    *reinterpret_cast<float*>(s+0x28)=5.f;*reinterpret_cast<float*>(s+0x24)=4.5f;
    Shorten(s,1);check(skill[0x20]==1&&Read<float>(s+0x24)==.5f,"one_second");
    Shorten(s,3);check(skill[0x20]==1&&Read<float>(s+0x24)==3.5f,"three_seconds");
    int old=0,cap=0;check(skillcharge::GiveOne(s,old,cap)&&skill[0x20]==2&&Read<float>(s+0x24)==3.5f,"one_charge");
    Shorten(s,3);check(skill[0x20]==3&&Read<float>(s+0x24)==0.f,"full_cap");
    skill[0x20]=0;*reinterpret_cast<float*>(s+0x24)=2.f;check(skillcharge::Refill(s,old,cap)&&old==0&&skill[0x20]==3&&Read<float>(s+0x24)==0.f&&!skillcharge::Refill(s,old,cap),"remind_refill");
    {   // 残心: the beast takes 70 % of the gauge, 水鸟 all of it; the mark may be off for a moment
        skillcharge::Remind r{};std::uint64_t at=5000;const auto step=[&](bool on,bool live,float g){at+=16;return r.Step(on,live,g,100.f,at);};
        check(!step(false,true,100.f)&&!step(false,true,0.f),"remind_not_owned");
        for(int i=0;i<40;++i)check(!step(true,true,100.f),"remind_waits");
        for(int i=0;i<20;++i)check(!step(false,true,100.f),"remind_mark_off");
        check(step(false,true,30.f)&&!step(true,true,30.f)&&!step(true,true,0.f),"remind_beast_once");
        for(float g=0.f;g<=100.f;g+=5.f)check(!step(true,true,g),"remind_fills");
        check(step(true,true,0.f),"remind_waterfowl");for(float g=0.f;g<=100.f;g+=5.f)step(true,true,g);
        check(!step(true,true,60.f)&&!step(true,false,0.f)&&!step(true,true,0.f),"remind_small_or_down");
        step(true,true,100.f);at+=skillcharge::kSeen+100;check(!step(false,true,0.f),"remind_unlit_since");
    }
    for(int size=1;size<=6;++size)for(unsigned k:{0u,1u}){
        
        int applied=0;
        for(int j=0;j<size;++j){
            ph::Window last{};
            for(int delivery=0;delivery<2;++delivery){
                if(!Nearby({1,1,1,1},{float(1+2*j),1,1,1})||!last.Accept(100,4))continue;
                const auto aid=Amount(1000,200,k!=0);
                check(aid.hp==(k?120:60)&&aid.fp==(k?30:16)&&aid.seconds==3,"aid");
                ++applied;
            }
        }
        check(applied==size&&!Nearby({0,0,0,1},{0,10.01f,0,1}),"one_packet_per_target");
    }
    printf("GENERAL_FRAME_PASS|hub=14|fp|equip|guard_combo|vyke|heavy|swing|stagger|threshold|cooldown|range|peers=1..6\n");
}
