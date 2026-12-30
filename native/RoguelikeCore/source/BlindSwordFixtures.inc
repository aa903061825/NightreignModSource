{
    namespace b=blind_sword;
    namespace pc=player_clone;
    static_assert(b::Talent!=b::Card && b::Talent==8975207 && b::FollowTalent==8975208 && b::CleanseTalent==8975209);
    const auto savedLevel=Read<int>(d+0x68);
    for(int level:{1,15,30}){
        *reinterpret_cast<int*>(d+0x68)=level;
        const auto donor=ut_burst::Find(1,8972180,d,p);
        require(donor.permille&&ut_burst::Find(1,8975200,d,p).permille==donor.permille,"blind_counter_growth");
    }
    *reinterpret_cast<int*>(d+0x68)=savedLevel;
    require(!ut_burst::Lookup(8975201),"blind_no_flat_follow");
    b::Signals sig{};sig.tech=1;require(!sig.Route(0),"blind_need_blade");
    sig.drawn=1;require(sig.Route(0)==b::Normal,"blind_native_release");
    sig.malenia=1;require(!sig.Route(0),"blind_malenia");
    sig={};sig.reeds=sig.empowered=sig.first=1;
    require(!sig.Route(0),"blind_reeds_other_hand");
    sig.nativeHand=1;require(sig.Route(0)==b::Strength,"blind_first");
    sig.second=1;require(sig.Route(b::Strength)==b::Follow,"blind_second");
    sig.first=sig.second=0;sig.peace=1;require(sig.Route(0)==b::Peace,"blind_peace");
    {   // The cleanse comes with the swing: once per release, not at the wind-up, not after an interruption.
        b::Mind state{};b::Signals g{};b::Time t=100;int cuts=0,cleans=0,tens=0;b::Time cleanAt=0;
        const auto run=[&](b::Time until){for(;t<until;t+=10){const auto r=state.Update(t,g);cuts+=r.cut!=0;cleans+=r.purify;tens+=r.tenacity;if(r.purify)cleanAt=t;}};
        g.tech=g.drawn=g.nativeHand=1;run(930);require(cuts==1&&!cleans,"blind_clean_not_at_windup");
        g.spent=1;run(960);require(cleans==1&&tens==1&&cleanAt==940&&state.ready==15940,"blind_clean_on_swing");
        run(1200);g.tech=0;run(1500);g.spent=0;run(3000);require(cuts==1&&cleans==1,"blind_clean_once");
        g.tech=1;run(3300);g.tech=0;g.spent=1;run(4500);require(cuts==2&&cleans==1&&!state.route,"blind_clean_interrupted");
        g.spent=0;run(5000);g.tech=1;run(5600);g.spent=1;run(5610);g.tech=0;run(6000);require(cuts==3&&cleans==1,"blind_clean_interrupted_same_frame");
        g.spent=0;g.tech=1;run(6900);g.tech=0;g.spent=1;run(6910);require(cuts==4&&cleans==2&&tens==1,"blind_clean_long_frame");
        g.spent=0;run(8000);
        g={};g.reeds=g.nativeHand=g.empowered=g.first=1;run(8000+2085);require(cuts==5&&cleans==2,"blind_strength_windup");
        run(10100);require(cleans==3&&cleanAt==10090,"blind_strength_swing");
        run(10500);g.first=0;g.second=1;run(10500+1714);require(cuts==6&&cleans==3,"blind_follow_windup");
        run(12300);require(cleans==4&&tens==1,"blind_follow_swing");
        g={};g.spent=1;run(14000);g={};run(14500);require(cleans==4,"blind_consumed_after");
        g.reeds=g.nativeHand=g.empowered=g.peace=1;run(15800);g={};g.reeds=g.nativeHand=g.spent=1;run(16500);require(cuts==7&&cleans==4,"blind_peace_interrupted");
        g={};run(17000);g.reeds=g.nativeHand=g.empowered=g.peace=1;run(18400);require(cuts==8&&cleans==5&&tens==2&&state.ready==cleanAt+15000,"blind_tenacity_ready");
    }
    require(b::Echo(0)==0&&b::Echo(1)==1&&b::Echo(101)==71&&b::Echo(400)==280&&b::Echo(100000000)==70000000,"blind_ratio");
    require(b::Match(b::Normal,600000350)&&!b::Match(b::Normal,20063500)&&!b::Match(b::Normal,600000355)&&b::Match(b::Peace,9778646)&&b::Match(b::Peace,9778632)&&b::Match(b::Peace,9778631)&&
        b::Match(b::Strength,9778702)&&b::Match(b::Follow,9778702)&&!b::Match(b::Peace,9778702)&&!b::Match(b::Normal,b::Card),"blind_sources");
    for(U32 hit:{9778633u,16481000u,16481001u,16481002u})require(b::Match(b::Peace,hit)&&!b::Match(b::Strength,hit)&&!b::Match(b::Normal,hit),"blind_technique_peace");
    require(b::Match(b::Strength,16481009)&&b::Match(b::Follow,16481009)&&!b::Match(b::Peace,16481009)&&!b::Match(b::Peace,16481003)&&!b::Match(b::Strength,16481008),"blind_technique_strength");
    constexpr U8 number[]={1,3,5,6,9,11,13,14,15,21,22,128,129,130,131,132,133};
    constexpr U8 slot[]={0,2,4,5,7,8,9,10,11,3,6,12,13,14,15,16,17};
    static_assert(b::Normal==11&&b::Wheel==15&&b::Sealed==16&&b::MoveCount==17);
    b::Deck deck{};U8 last=255;U32 mask=0;U32 draws[11]{};
    for(U32 seed=0;seed<10000;++seed){
        U8 k=deck.Draw(seed);
        require(k<11&&(last==255||b::Source[k]!=b::Source[last]),"blind_adjacent");
        require(b::WireNumber[k]==number[k]&&number[k]!=2&&number[k]!=4&&number[k]!=7&&number[k]!=13,"blind_retired");
        if(seed%10==0)mask=0;
        require(!(mask&(1u<<k)),"blind_deck_once");
        mask|=1u<<k;last=k;++draws[k];
        if(seed%10==9)require(mask==(2047u&~64u),"blind_all10");
    }
    for(U32 k=0;k<11;++k)require(draws[k]==(k==6?0u:1000u),"blind_equal_rounds");
    for(U32 version:{3u,4u}){
        for(U32 value=0;value<256;++value){
            b::Message wire{};wire.h.type=22;wire.h.seq=123;wire.version=U8(version);wire.move=U8(value);
            int expected=-1;
            if(version==3){
                constexpr int oldIndex[]={0,-1,1,-1,2,3,-1,4,5,6,7,8,11,12,13,14};
                if(value<16)expected=oldIndex[value];
            }else for(int j=0;j<17;++j)if(number[j]==value)expected=j;
            const bool ok=b::FromWire(wire);
            require(ok==(expected>=0)&&(!ok||wire.move==expected),"blind_wire_map");
        }
    }
    require(!b::Motion(17).action&&!b::Motion(255).action,"blind_no_holes");
    {   // The native queue: every layer again each frame, stance last.
        namespace si=sinner_invasion;
        alignas(16) U8 ta[0x100]{},chr[0x200]{};UP mods[0x60]{};
        *reinterpret_cast<UP*>(chr+0x1b8)=reinterpret_cast<UP>(mods);mods[3]=reinterpret_cast<UP>(ta);
        *reinterpret_cast<UP*>(ta)=imageBase+si::TimeActVtableRva;
        const int keptSlot=si::timeActSlot.exchange(3);const UP actor=reinterpret_cast<UP>(chr);
        const auto push=[&](int id,float t){
            auto& w=*reinterpret_cast<U32*>(ta+0xe8);U8* e=ta+0x20+w*0x14;
            *reinterpret_cast<int*>(e)=id;*reinterpret_cast<float*>(e+8)=t;w=(w+1)%10;
        };
        b::ClipWatch watch{};float at{};b::Time now=1000;
        const auto tick=[&](int body,float t){
            push(body,t);push(907579000,float(now%7));push(376000400,.5f);now+=16;at=0;
            const bool queued=si::AnimQueued(actor,b::SealedAnim,b::SealedAnim+1,&at);
            return watch.Sample(queued,at,now);
        };
        for(int k=0;k<5;++k)require(!tick(907579000,.1f*k),"blind_clip_idle");
        require(tick(907571025,.016f)&&watch.serial==1&&at==.016f,"blind_clip_under_layers");
        require(si::AnimNewest(actor)==376000400,"blind_clip_newest_is_a_layer");
        for(int k=2;k<50;++k)require(tick(907571025,.016f*k)&&watch.serial==1,"blind_clip_runs");
        for(int k=0;k<15;++k)tick(907571025,.784f);   // 240 ms of hit stop
        require(!watch.playing&&tick(907571025,.8f)&&watch.serial==1,"blind_clip_hit_stop");
        require(tick(907571025,.016f)&&watch.serial==2,"blind_clip_pressed_again");
        for(int k=0;k<12;++k)tick(907571020,.016f*k);
        require(!watch.playing&&watch.serial==2,"blind_clip_ends");
        require(tick(907571025,.01f)&&watch.serial==2,"blind_clip_cancelled_at_start");
        for(int k=2;k<20;++k)tick(907571025,.016f*k);
        for(int k=0;k<12;++k)tick(907571020,.016f*k);
        require(tick(907571025,.016f)&&watch.serial==3,"blind_clip_next_press");
        // and a real release can both have 707040, even with a 571020 suffix.
        alignas(16) UP eff[3]{},tags[3][16]{};
        *reinterpret_cast<UP*>(chr+0x190)=reinterpret_cast<UP>(eff);
        eff[2]=actor;eff[1]=reinterpret_cast<UP>(tags);
        tags[0][1]=707040;tags[1][1]=707060;tags[2][1]=1262501;
        tags[0][7]=reinterpret_cast<UP>(tags[1]);tags[1][7]=reinterpret_cast<UP>(tags[2]);
        const auto savedWheel=b::wheelClip,savedSealed=b::sealedClip;
        b::wheelClip={};b::sealedClip={};
        for(int bodyAnim:{375571020,907571020,375591620,376571102}){
            b::Mind state{};int cuts=0;
            for(int j=0;j<10;++j){
                push(bodyAnim,.016f*j);push(907579000,.4f);push(376000400,.5f);now+=16;
                const auto r=state.Update(now,b::ReadSignals(actor,now));
                if(r.cut==b::Normal)++cuts;
            }
            require(cuts==((bodyAnim==375571020||bodyAnim==375591620)?0:1),"blind_waterfowl_is_not_release");
        }
        tags[0][1]=707051;
        b::Mind wheelState{};int wheelCuts=0,cleansed=0;
        for(int j=0;j<65;++j){
            push(376571160,.016f*j);push(907579000,.4f);now+=16;
            const auto result=wheelState.Update(now,b::ReadSignals(actor,now));
            wheelCuts+=int(result.cut==b::Wheel);cleansed+=int(result.purify);
        }
        require(wheelCuts==1&&cleansed==1,"blind_wheel_clock_tracks_queued_time");
        b::wheelClip=savedWheel;b::sealedClip=savedSealed;
        *reinterpret_cast<U32*>(ta+0xe8)=10;require(!si::AnimQueued(actor,0,1000000),"blind_clip_bad_index");
        si::timeActSlot=keptSlot;
    }
    {   // Sealed skill: the started clip alone. One follow per press, never a cleanse.
        b::Mind cycle{};b::Signals s{};s.nativeHand=s.drawn=1;s.clip=3;
        require(!cycle.Update(10,s).cut,"blind_sealed_idle");
        s.sealed=1;s.clip=4;require(cycle.Update(100,s).cut==b::Sealed,"blind_sealed_start");
        for(int tick=1;tick<140;++tick)require(!cycle.Update(100+tick*8,s).cut,"blind_sealed_once");
        s.clip=5;require(cycle.Update(1300,s).cut==b::Sealed,"blind_sealed_again");
        s.clip=6;require(!cycle.Update(1500,s).cut&&!cycle.Update(2300,s).cut,"blind_sealed_same_press");
        s.sealed=0;s.spent=1;auto done=cycle.Update(2400,s);require(!done.cut&&!done.purify&&!done.tenacity&&!cycle.route,"blind_sealed_no_clean");
        s.spent=0;s.tech=1;require(cycle.Update(2500,s).cut==b::Normal,"blind_sealed_then_release");
        s={};s.nativeHand=s.drawn=s.sealed=1;s.clip=7;cycle={};require(cycle.Update(100,s).cut==b::Sealed,"blind_sealed_reset");
        s.sealed=0;s.reeds=s.empowered=1;require(!cycle.Update(200,s).cut&&!cycle.route,"blind_sealed_no_reeds_leak");
        s.peace=1;require(cycle.Update(300,s).cut==b::Peace,"blind_sealed_then_peace");
        for(U32 gate=0;gate<32;++gate){
            b::Signals z{};z.sealed=U8(gate&1);z.held=U8(gate>>1&1);z.drawn=U8(gate>>2&1);z.malenia=U8(gate>>3&1);z.reeds=U8(gate>>4&1);
            require((z.Route(0)==b::Sealed)==((gate&11)==1),"blind_sealed_gate");
            z.tech=1;z.drawn=1;require(z.Route(0)!=b::Sealed,"blind_release_over_sealed");
        }
        require(b::Match(b::Sealed,600000355u)&&!b::Match(b::Sealed,600000350u)&&!b::Match(b::Wheel,600000355u),"blind_sealed_atk");
    }
    {
        b::Mind cycle{};b::Signals s{};s.nativeHand=s.drawn=1;
        require(!cycle.Update(10,s).cut,"blind_heavy_only");
        s.wheel=1;require(cycle.Update(60,s).cut==b::Wheel,"blind_wheel_start");
        for(int tick=1;tick<120;++tick)require(!cycle.Update(60+tick*8,s).cut&&cycle.route==b::Wheel,"blind_wheel_once");
        {auto early=cycle;auto swing=s;swing.wheelMs=900;require(!early.Update(1100,swing).purify,"blind_wheel_windup");
         swing.wheelMs=940;require(early.Update(1110,swing).purify&&early.route==b::Wheel&&!early.Update(1120,swing).purify,"blind_wheel_swing");
         swing.wheel=0;require(!early.Update(1700,swing).purify,"blind_wheel_swing_once");}
        s.wheelMs=1400;s.wheel=0;auto done=cycle.Update(1700,s);
        require(done.purify&&done.tenacity&&cycle.ready==16700&&!cycle.route,"blind_wheel_clean");
        require(!cycle.Update(1800,s).purify,"blind_wheel_no_double");
        s.spent=1;require(!cycle.Update(5000,s).purify,"blind_wheel_late_spent");s.spent=0;
        s.wheelMs=0;s.wheel=1;require(cycle.Update(6000,s).cut==b::Wheel,"blind_wheel_again");
        s.wheelMs=800;s.wheel=0;require(!cycle.Update(7100,s).purify,"blind_wheel_cancel");
        cycle.wheelReady=7700;
        s.wheel=1;require(!cycle.Update(7200,s).cut,"blind_wheel_rearm_block");
        s.wheel=0;cycle.Update(7300,s);
        s.wheel=1;require(cycle.Update(7800,s).cut==b::Wheel,"blind_wheel_rearm");
        s.wheelMs=1500;s.wheel=0;done=cycle.Update(9000,s);require(done.purify&&!done.tenacity,"blind_wheel_shared_cd");
        for(U32 gate=0;gate<64;++gate){
            b::Signals z{};z.wheel=U8(gate&1);z.held=U8(gate>>1&1);z.drawn=U8(gate>>2&1);
            z.malenia=U8(gate>>3&1);z.reeds=U8(gate>>4&1);z.spent=U8(gate>>5&1);
            require((z.Route(0)==b::Wheel)==((gate&27)==1),"blind_wheel_gate");
        }
        b::Signals q{};q.tech=q.drawn=1;require(q.Route(0)==b::Normal,"blind_plain_q");
        q.wheel=q.nativeHand=1;require(q.Route(0)==b::Wheel,"blind_wheel_over_tag");
        q={};q.reeds=q.empowered=q.nativeHand=q.drawn=q.wheel=q.first=1;require(q.Route(0)==b::Strength,"blind_reeds_unchanged");
        require(b::Match(b::Wheel,600000350u)&&!b::Match(b::Wheel,20063500u)&&!b::Match(b::Wheel,9778702u)&&!b::Match(b::Wheel,9778632u)&&!b::Match(b::Wheel,b::Card),"blind_wheel_atk");
    }
    // Exercise the real active-effect reader, both strength windows and
    // final HP patch/restore with owned memory, including the five damage fields.
    {
        ClearLive();
        auto& rawNode=ability_roots_fixture::nodes[0];
        *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(rawNode.data());
        auto& fixtureTalent=*reinterpret_cast<U32*>(rawNode.data()+8);
        auto& flags=*reinterpret_cast<U32*>(rawNode.data()+0x68);
        b::listener=p;fixtureTalent=b::Card;flags=4;
        b::window[2]=900;
        require(!b::Bonus(p,9778702,100,800),"blind_retired_card");
        for(U32 other:{b::Talent,b::CleanseTalent}){fixtureTalent=other;require(!b::Bonus(p,9778702,100,800),"blind_other_node");}
        fixtureTalent=b::FollowTalent;flags=2;require(!b::Bonus(p,9778702,100,800),"blind_pending_talent");flags=4;
        require(!b::Bonus(p+8,9778702,100,800)&&!b::Bonus(p,9778702,100,900)&&!b::Bonus(p,8975200,100,800),"blind_peer_expired_counter");
        for(U8 route=b::Normal;route<b::MoveCount;++route){
            b::ResetWindows();b::window[route-b::Normal]=1800;
            const U32 attack=route==b::Normal||route==b::Wheel?600000350u:route==b::Sealed?600000355u:route==b::Peace?9778632u:9778702u;
            for(int hp:{1,57,100,739,70561}){
                const int plus=b::Bonus(p,attack,hp,1000);
                require(plus==int(hp*.7+.5),"blind_final_hp");
                std::array<int,7> before{hp,33,55,hp,0,hp,0};
                alignas(16) U8 fake[0x300]{};memcpy(fake+0x280,before.data(),sizeof before);
                ironeye_triple::PacketPatch save{};
                require(ironeye_triple::Rewrite(reinterpret_cast<UP>(fake),hp+plus,save),"blind_patch");
                auto* f=reinterpret_cast<int*>(fake+0x280);
                require(f[0]==hp+plus&&f[1]==33&&f[2]==55&&f[3]==hp+plus&&f[4]==0&&f[5]==hp+plus&&f[6]==0,"blind_fields");
                ironeye_triple::Restore(save);
                require(!memcmp(f,before.data(),sizeof before),"blind_restore");
            }
        }
        b::listener=0;b::ResetWindows();ClearLive();
    }
    for(U8 k=0;k<b::MoveCount;++k){
        auto sc=b::Motion(k);auto kit=b::Kit(b::Blade);if(k>=b::Normal)kit.fadeTailMs=sc.fadeAtMs;
        require(pc::FadeAtMs(kit,sc)==b::HitMs[k]+280&&kit.fadeHoldMs==550&&sc.action==906575200u+slot[k],"blind_clock");
        require(k>=b::Normal?!sc.stepN:sc.stepN==1&&sc.steps[0].id==8975200&&sc.steps[0].fwd==1.35f,"blind_no_clone_release_hit");
        if(k<b::Normal){
            constexpr U32 expected[]={383,433,400,433,383,400,167,367,367,433,383};
            require(b::HitMs[k]==expected[k]&&sc.steps[0].ms==expected[k]&&
                std::abs(int(expected[k])*60-int(b::HitFrames[k])*1000)<=30&&(k==6||(b::HitFrames[k]>=22&&b::HitFrames[k]<=26)),"blind_v8_hit");
            require(!b::Split(k,0)&&!b::Opacity(k,0)&&b::Split(k,199.f)<1.f&&
                b::Split(k,200.1f)==1.f&&b::Opacity(k,166.f)<1.f&&b::Opacity(k,167.f)==1.f,"blind_v8_emergence");
            require(std::fabs(b::Facing(.7f,k)-b::Pi-.7f-b::AimBias[k])<1.e-5f,"blind_v8_axis");
            pc::Slot test{};test.script=&sc;test.actAtMs=1000;test.actionConfirmed=true;
            require(!pc::RunSteps(kit,test,999+expected[k])&&!test.stepsDone,"blind_no_early");
            require(!pc::RunSteps(kit,test,1000+expected[k])&&test.stepsDone==1,"blind_once_at_hit");
            require(!pc::RunSteps(kit,test,1279+expected[k])&&test.stepsDone==1&&
                pc::RunSteps(kit,test,1280+expected[k]),"blind_fade_unchanged");
        }else require(b::Split(k,201.f)<1&&b::Split(k,340.f)==1.f&&b::Opacity(k,167.f)<1&&b::Opacity(k,320.f)==1.f,"blind_release_clock_unchanged");
        b::Message msg{};msg.h.type=22;msg.h.seq=1;msg.move=k;
        auto packet=b::ToWire(msg);
        require(packet.version==4&&packet.move==number[k]&&b::FromWire(packet)&&packet.move==k,"blind_roundtrip");
        packet=b::ToWire(msg);packet.reserved=1;require(!b::FromWire(packet),"blind_no_warm_cast");
        packet.move=0;require(b::FromWire(packet)&&packet.reserved==1,"blind_warm");
        b::Seen seen{};require(b::Valid(msg)&&b::Fresh(seen,12,msg)&&!b::Fresh(seen,12,msg),"blind_peer");
        msg.reserved=1;require(b::Valid(msg)==(k==0),"blind_prewarm_control");msg.reserved=0;
        msg.move=17;require(!b::Valid(msg),"blind_bad_clip");msg.move=k;msg.version=1;require(!b::Valid(msg),"blind_legacy");
        b::Cast f{};f.source=p;f.msg.move=k;require(!f.Owner(),"blind_peer_visual_only");
        f.mine=true;require(f.Owner()==(k<b::Normal?p:0),"blind_owner");
    }
    for(int blade:{b::Blade,b::Dark}){
        alignas(16) U8 buf[0x130]{};memset(buf,0x55,sizeof buf);
        pc::CloneHands(buf,blade);
        for(int i=0;i<=6;i++){int actual=0;memcpy(&actual,buf+0x9C+4*i,4);require(actual==(i==6?blade:pc::kUnarmed),"blind_skill_slot");}
        for(int i=0;i<0x130;++i)if(i<0x9C||i>=0xB8)require(buf[i]==(i>=0xF0&&i<0x104?0xFF:0x55),"blind_handles");
    }
    for(float yaw:{-3.f,-1.f,0.f,1.f,3.f}){
        require(std::cos(b::Facing(yaw,0)-b::AimBias[0]-yaw)<-.999f,"blind_forward");
    }
    {   // A release echo takes the player's own route, as late as its clip is behind his, at any frame rate and across a re-centre.
        const auto walk=[](float ms){   // the plain release: wind-up, 2.6 m dash at 0.6..1.1 s, a step aside, half a turn of 40 degrees
            const float u=b::Curve((ms-600.f)/500.f);return b::Route::Pose{0,-.4f*b::Curve(ms/250.f),.3f*u,-2.6f*u,2.9f+.7f*b::Curve(ms/500.f)};};
        for(U8 k=b::Normal;k<b::MoveCount;++k)for(float step:{6.9f,16.67f,33.3f})for(bool target:{false,true}){
            b::Cast f{};f.msg.move=k;f.msg.sideYaw=2.9f;f.msg.yaw=target?2.95f:2.9f;
            const b::Time t0=50000,delay=30;const auto s0=walk(0);
            f.route.Begin(t0,{s0.x,s0.y,s0.z,1},s0.yaw);
            const float rate=b::EchoRate[k-b::Normal];float worst=0,went=0,turned=0;
            for(float ms=step;ms<b::HitMs[k]+700.f;ms+=step){
                const auto pose=walk(ms);
                f.route.Push(t0+b::Time(ms),{pose.x,pose.y,pose.z,1},pose.yaw,ms<2600,ms/1000.f,b::HitMs[k]+100u);
                if(ms<delay)continue;
                const auto age=b::Time(ms)-delay;const auto w=b::Where(f,age);
                const float when=std::min(age<=180?0.f:float(age-180)*rate,f.route.open?1e9f:float(f.route.end-t0));
                const auto q=walk(when);const float turn=target?0.f:b::Wrap(q.yaw-s0.yaw),u=b::Split(k,float(age));
                const auto side=b::Beside(sinner_native::Position{},2.9f+turn);
                worst=std::max(worst,std::hypot(w.at.x-q.x-u*side.x,w.at.z-q.z-u*side.z,w.at.y-q.y));
                went=std::max(went,std::hypot(w.at.x-u*side.x,w.at.z-u*side.z));turned=std::max(turned,std::fabs(w.turn));
            }
            require(worst<.09f,"blind_follow_route");
            require(went>2.55f&&went<2.7f,"blind_follow_distance");   // the clip alone: 0.09..0.29 m
            require(target?turned==0:(turned>.69f&&turned<.71f),"blind_follow_turn");
        }
        const auto run=[](b::Route& r,b::Time from,b::Time to,float speed,int clip,float hold=0){
            for(auto t=from;t<to;t+=16)r.Push(t,{0,0,speed*float(t-1000)/1000.f,1},3.1f,clip!=0,clip==2?hold:float(t-1000)/1000.f,2000);};
        b::Route r{};r.Begin(1000,{0,0,0,1},3.1f);run(r,1016,1600,2,1);run(r,1600,1720,2,0);   // a dodge: the clip leaves the queue
        require(!r.open&&r.end>=1580&&r.end<1600&&std::fabs(r.At(9000).z-1.18f)<.03f,"blind_follow_dodge");
        r.Begin(1000,{0,0,0,1},3.1f);run(r,1016,1600,2,1);run(r,1600,1800,2,2,.6f);require(r.open,"blind_follow_hit_stop");
        run(r,1800,2100,2,2,.6f);require(!r.open&&r.end<1620,"blind_follow_stalled_clip");
        r.Begin(1000,{0,0,0,1},3.1f);run(r,1016,1200,2,1);r.Push(1210,{0,0,40,1},3.1f,true,.21f,2000);
        require(!r.open&&r.At(9000).z<.5f,"blind_follow_warp");
        r.Begin(1000,{0,0,0,1},3.1f);run(r,1016,4000,2,0);require(!r.open&&!r.seen&&r.end>3000&&r.end<=3016,"blind_follow_no_clip_limit");
        r.Begin(1000,{0,0,0,1},3.1f);run(r,1016,4000,2,1);require(r.n>b::Route::Count&&std::fabs(r.At(2700).z-3.4f)<.05f&&r.At(1).z>0,"blind_follow_ring");
        r.Begin(1000,{0,0,0,1},3.1f);r.Push(1020,{0,0,0,1},-3.1f,true,.02f,2000);require(std::fabs(b::Wrap(r.At(1010).yaw-b::Pi))<.01f,"blind_follow_yaw_wrap");
        b::Route none{};require(none.At(5).z==0&&!none.n,"blind_follow_empty");
        printf("BLIND_FOLLOW_PASS|moves=%u|late=180|rates=100,90,105,105,100,100|hold|interrupt=trim\n",U32(b::MoveCount-b::Normal));
    }
    printf("BLIND_TALENT_PASS|nodes=3|clean=swing|guard=10|hit=22..26f|split=12f|appear=10f|no_repeat=10000|legacy_drop=3|wire=4|release=1,1,2|owner_only|ratio=7/10|packets=25|restore=25|wheel=571160,132,575216|sealed=571025,133,575217|atk=600000350,600000355|cooldown=15000|peer=19|hands=2\n");
}
