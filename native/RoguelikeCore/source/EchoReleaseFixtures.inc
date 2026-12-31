{
    namespace x=echo_release;
    {   // A real SyncLook with separate live and saved equipment.
        namespace pc06=player_clone;
        struct alignas(16) Fake06 { U8 chr[0x800], data[0x500], eq[0x130], res[0x200]; };
        static Fake06 src06{}, dst06{};
        for (auto* f06 : {&src06,&dst06}) {
            *reinterpret_cast<UP*>(f06->chr)=imageBase+sinner_native::PlayerVtable;
            *reinterpret_cast<UP*>(f06->chr+0x5A0)=reinterpret_cast<UP>(f06->data);
            *reinterpret_cast<UP*>(f06->chr+0x670)=reinterpret_cast<UP>(f06->eq);
            *reinterpret_cast<UP*>(f06->chr+0x678)=reinterpret_cast<UP>(f06->res);
        }
        memset(dst06.eq,0x5a,sizeof dst06.eq); memset(dst06.data,0x5a,sizeof dst06.data);
        pc06::Slot c06{}; c06.actor=reinterpret_cast<UP>(dst06.chr);
        auto& eq06=src06.eq;
        for(int i06=0;i06<6;++i06)*reinterpret_cast<int*>(eq06+0x9C+4*i06)=100000+i06;
        bool ok06=true;
        for (int grip06 : {1,2,3,1,0}) for(int right06=0;right06<3;++right06) for(int left06=0;left06<3;++left06) {
            const int active06[3]={grip06,left06,right06}; memcpy(eq06,active06,sizeof active06);
            ok06 &= pc06::SyncLook(c06,reinterpret_cast<UP>(src06.chr),false,-1);
            for (auto* a06 : {dst06.eq,dst06.data+0x270}) {
                ok06 &= memcmp(a06,eq06,12)==0 && memcmp(a06+0x9C,eq06+0x9C,24)==0;
                ok06 &= a06[0x1c]==0x5a && a06[0x9b]==0x5a && a06[0xf0]==0xff;
            }
        }
        memset(dst06.eq,0x5a,8);
        for(int blade06 : {0,4567}) {
            ok06 &= pc06::SyncLook(c06,reinterpret_cast<UP>(src06.chr),true,blade06);
            ok06 &= dst06.eq[0]==0x5a && dst06.eq[4]==0x5a && *reinterpret_cast<int*>(dst06.eq+0x9C)==pc06::kUnarmed;
            if(blade06)ok06 &= *reinterpret_cast<int*>(dst06.eq+0x9C+24)==blade06;
        }
        const UP owner06=reinterpret_cast<UP>(src06.chr);
        for (int grip06 : {1,2,3}) for(int hand06 : {0,1}) {
            *reinterpret_cast<int*>(src06.chr+0x704)=hand06;
            const int act06[3]={grip06,2,1}; memcpy(eq06,act06,sizeof act06);
            x::Watch watch06{};const x::Entry ev06[]={{620040000,0.f}};
            watch06.Sample(ev06,1,900);
            watch06.Of(0).weapons=x::WeaponsAt(owner06);
            ok06 &= x::RightReference(owner06,12)==(grip06==3 || (grip06!=2 && hand06==1));
            ok06 &= !x::RightReference(owner06,2) && x::RightReference(owner06,1);
            memset(eq06,0,12);*reinterpret_cast<int*>(eq06+0xAC)=111111;
            x::EquipCue(c06,owner06,watch06.Of(0).weapons);
            ok06 &= !memcmp(dst06.eq,act06,12) && *reinterpret_cast<int*>(dst06.chr+0x704)==hand06
                && *reinterpret_cast<int*>(dst06.eq+0xAC)==100004 && *reinterpret_cast<int*>(eq06+0xAC)==111111;
            *reinterpret_cast<int*>(eq06+0xAC)=100004;
        }
        printf("ECHO06|echo06_hands|%s\n",ok06?"PASS":"FAIL");require(ok06,"echo06_hands");
    }
    // tables
    for(std::size_t i=1;i<std::size(x::kClips);++i)require(x::kClips[i-1].id<x::kClips[i].id,"echo_clips_sorted");
    for(std::size_t i=1;i<std::size(x::kShots);++i)require(x::kShots[i-1].behavior<x::kShots[i].behavior,"echo_shots_sorted");
    require(std::is_sorted(std::begin(x::kHandled),std::end(x::kHandled)),"echo_handled_sorted");
    const x::Clip* heavy=x::Find(25030500);const x::Clip* lion=x::Find(600040000);
    require(heavy&&heavy->first==1567&&lion&&lion->first==1667&&!x::Find(25030000)&&!x::Find(-1)&&!x::Find(0),"echo_clip_lookup");
    {   // FB-d58ced73: art 372 leaves the 04xxxx group when the held sword is unsealed.
        for (const int artClip : {376571110,376571120,376571151,376571152,376571131,376571132}) {
            const auto* c=x::Find(artClip);
            const int first=artClip<=376571120 ? 1033 : artClip>=376571151 ? 1933 : 1533;
            require(c && c->first==first && c->last==first+(first==1033?114:80)
                && x::IsSkill(c->id) && x::ShowAt(*c)==x::Time(first-1000),"echo_372_unsealed_timing");
            x::Watch w{};
            x::Entry e[]={{25000000,0.f},{artClip,0.f},{artClip,0.f}};
            w.Sample(e,3,1000); e[1].at=.1f; w.Sample(e,3,1100);
            require(w.n==1 && w.Of(0).clip==c && w.Of(0).open,"echo_372_unsealed_watch");
        }
        require(x::Find(972040000) && x::Find(972040005) && x::Find(376632500)
            && !x::Find(376571111) && !x::Find(376571113) && !x::Find(376571112)
            && !x::Find(375571020),"echo_372_ordinary_heavy_counter_ult");
    }
    {
        const auto *ground=x::Find(318500040),*dive=x::Find(318500041),*blow=x::Find(318500042);
        require(ground&&ground->first==1500&&ground->last==2033&&x::ShowAt(*ground)==500&&dive&&!dive->first&&blow&&blow->first==117&&blow->last==633&&x::ShowAt(*blow)==0,"echo_wolf_clips");
        for(const auto& c:x::kClips)require(c.id/1000000u!=318u,"echo_wolf_not_generated");for(const auto& s:x::kShots)require(x::ShotFor(int(s.behavior))==int(s.row)&&s.row<1238,"echo_wolf_rows_free");
        require(x::IsSkill(318500041)&&x::SameSkill(318500041,318500042)&&!x::Find(318500020)&&!x::Find(318500043)&&!x::IsStage(dive)&&!x::FarClip(318500040,1,3,57)&&x::FarClip(318500040,3,57,3),"echo_wolf_skill");
        require(x::ShotFor(700000770)==1238&&x::ShotFor(700000773)==1239&&x::ShotFor(700000774)==1240&&x::ShotFor(700000771)<0&&!x::WolfRise(1238)&&x::WolfRise(1239)&&x::WolfRise(1240)&&x::ShotRow+1240<209831400u,"echo_wolf_shots");
        U32 num=0,den=0;const U32 was=x::localRank;x::localRank=2;require(x::ShotScale(x::WolfOrbAtk,num,den)&&num==50&&den==100&&x::ShotScale(x::WolfOrbAtk-1,num,den)&&num==50&&den==x::ShotRate,"echo_wolf_scale");x::localRank=was;
        // .9 s down, then the blow: one cue each, without a gap; before the landing is known the dive is not to be seen
        x::Watch w{};x::Time t=1000;x::Entry e[2]{};for(int i=0;i<90;++i,t+=10){e[0]={318500041,i*.01f};w.Sample(e,1,t);}
        require(w.n==1&&w.Of(0).open&&!x::Lands(w,0,1),"echo_wolf_still_falling");
        for(int i=0;i<30;++i,t+=10){e[0]={318500042,i*.01f};e[1]={318500041,.89f};w.Sample(e,i<10?2:1,t);}
        require(w.n==2&&w.Of(1).clip==blow&&x::Lands(w,0,1)&&x::Lands(w,1,2)&&!w.Of(0).open&&!w.Of(0).Missed()&&w.Of(0).Cut()&&w.Of(1).start<=1000+w.Of(0).Reached()+x::ChainMs,"echo_wolf_lands");
        // knocked out of the dive: something else comes, or nothing
        x::Watch v{};t=9000;for(int i=0;i<30;++i,t+=10){e[0]={318500041,i*.01f};v.Sample(e,1,t);}for(int i=0;i<30;++i,t+=10){e[0]={600040000,i*.01f};v.Sample(e,1,t);}
        require(v.n==2&&!x::Lands(v,0,1)&&!x::Lands(v,0,2),"echo_wolf_knocked_out");
        // the slash is written down as a hit of a skill; the burst and the missiles are fired again, whatever tags a card gives them
        alignas(16) static U8 hit[0x400]{};const UP h=reinterpret_cast<UP>(hit);hit[0x122]=12;const bool on=x::gated.load();x::gated=true;
        require(x::Counts(h,300406905u,3)&&!x::Counts(h,1267050u,3)&&!x::Counts(h,1267056u,3)&&!x::Counts(h,x::WolfOrbAtk,3),"echo_wolf_hits");x::gated=on;
        printf("ECHO_WOLF_PASS\n");
    }
    {const x::Clip* light=x::Find(679040010);const x::Clip* strong=x::Find(679040070);require(!x::Find(679040050)&&!x::Find(679040051)&&!x::Find(679040052)&&light&&light->first==367&&strong&&strong->first==367,"echo_stance");}
    require(!x::IsSkill(heavy->id)&&x::IsSkill(lion->id)&&x::ShowAt(*heavy)==947&&x::ShowAt(*lion)==667,"echo_show_at");
    require(x::ShotFor(300000350)>=0&&x::ShotFor(300000351)<0&&x::ShotFor(-1)<0,"echo_shot_lookup");
    require(x::ShotFor(300214925)>=0&&x::ShotFor(400000703)>=0&&x::ShotFor(300810907)>=0&&x::ShotFor(101720105)>=0,"echo_shot_first_test");   // fired in the first test without a copy
    require(heavy->last==1667&&x::Bodyless(871040010,2200)&&x::Bodyless(871040000,1500)&&!x::Bodyless(871040000,500)&&!x::Bodyless(25030500,1567),"echo_bodyless");
    for(float yaw:{0.f,.7f,-2.9f,3.1f}){const auto a=x::Ahead(yaw);require(std::fabs(std::sin(blind_sword::Facing(yaw,0)-blind_sword::AimBias[0])-a.x)<1e-4f&&std::fabs(std::cos(blind_sword::Facing(yaw,0)-blind_sword::AimBias[0])-a.z)<1e-4f,"echo_aim_ahead");}
    {   // The player's early stop wins over the nominal end.
        const auto* jori06=x::Find(956040000);
        x::Watch w06{},other06{};
        for(int i06=0;i06<=190;++i06) {
            const x::Entry e06[]={{956040000,i06*.01f}}, side06[]={{25030000,i06*.01f}};
            w06.Sample(e06,1,1000+10*i06); other06.Sample(side06,1,1000+10*i06);
        }
        w06.Sample(nullptr,0,3000);
        bool ok06=jori06 && jori06->first==1000 && jori06->last==3333 && w06.n==1 && !other06.n &&
            w06.Of(0).Cut() && !w06.Of(0).Missed() && w06.Of(0).Reached()==1900;
        ok06 &= x::RepeatMs(601701850)==100 && x::RepeatMs(600000850)==100 && !x::RepeatMs(400000997);
        for (int stop06 : {50,900,2333}) {
            x::Pulse pulse06{};int count06=0;
            for(int ms06=0;ms06<stop06;ms06+=10)
                count06+=pulse06.Due(1,123,601701850,1000+ms06,ms06==0,100);
            ok06 &= count06==(stop06+99)/100;
        }
        x::Forget();
        ok06 &= x::DuePulse(1,9,601701850,1000,true,100) && !x::DuePulse(1,9,601701850,1000,true,100)
             && !x::DuePulse(1,9,601701850,1050,false,100) && x::DuePulse(1,9,601701850,1100,false,100)
             && x::DuePulse(1,9,601701850,1140,true,100) && x::DuePulse(1,10,601701850,1140,true,100);
        x::Forget();
        ok06 &= x::DuePulse(1,9,601701850,1150,false,100);
        x::Forget();
        printf("ECHO06|echo06_jori|%s\n",ok06?"PASS":"FAIL");require(ok06,"echo06_jori");
    }
    // the stages of a skill that hit nothing : 永罚大剑 leaps, lands and lets the thorns out; a stance by itself is none
    for(std::size_t i=1;i<std::size(x::kStages);++i)require(x::kStages[i-1].id<x::kStages[i].id,"echo_stages_sorted");
    for(const auto& s:x::kStages)require(!x::Find(int(s.id))&&!s.first&&(s.id/1000000u==923?s.last>=300&&s.last<=3000:s.last>=300&&s.last<=900),"echo_stage_values");
    {
        const x::Clip* leap=x::Find(923040000);const x::Clip* burst=x::Find(923040010);const x::Clip* land=x::FindStage(923040004);
        require(leap&&leap->first==1367&&leap->last==2967&&burst&&burst->last==3500&&land&&land->last==3000&&x::IsStage(land)&&!x::IsStage(leap)&&!x::IsStage(nullptr)&&!x::FindStage(923040000)&&!x::FindStage(0),"echo_stage_lookup");
        require(x::SameSkill(923040000,923040010)&&!x::SameSkill(923040000,871040010)&&!x::SameSkill(25030500,25032500),"echo_same_skill");
        // as in the log of  02:30: he lands 1.42 s into the leap, the next blow begins 0.97 s later; the two clips overlap for a moment
        x::Watch w{};x::Time t=1000;x::Entry e[2]{};
        for(int i=0;i<=142;++i,t+=10){e[0]={923040000,i*.01f};w.Sample(e,1,t);}
        for(int i=0;i<97;++i,t+=10){e[0]={923040004,i*.01f};e[1]={923040000,1.42f+(i<6?i:6)*.01f};w.Sample(e,i<16?2:1,t);}
        require(w.n==2&&w.Of(1).clip==land&&!w.Of(0).open&&w.Of(0).Cut()&&w.Of(1).start>=2420&&w.Of(1).start<=2440&&!w.Of(1).Missed(),"echo_stage_follows");
        for(int i=0;i<20;++i,t+=10){e[0]={923040010,i*.01f};w.Sample(e,1,t);}
        require(w.n==3&&w.Of(2).clip==burst&&w.Of(2).open&&!w.Of(1).open&&w.Of(2).start<=w.Of(1).start+land->last+x::TailMs+x::ChainMs,"echo_stage_chain");
        // left before it hit, or a stage out of nothing (the stance of 碎星), or of another skill: nothing to follow
        x::Watch v{};t=9000;for(int i=0;i<60;++i,t+=10){e[0]={923040000,i*.01f};v.Sample(e,1,t);}for(int i=0;i<30;++i,t+=10){e[0]={923040004,i*.01f};v.Sample(e,1,t);}require(v.n==1,"echo_stage_not_before_the_hit");
        x::Watch s{};for(int i=0;i<50;++i,t+=10){e[0]={679040050,i*.01f};s.Sample(e,1,t);}require(x::FindStage(679040050)&&!s.n,"echo_stage_stance_alone");
        for(int i=0;i<=142;++i,t+=10){e[0]={923040000,i*.01f};s.Sample(e,1,t);}for(int i=0;i<20;++i,t+=10){e[0]={679040050,i*.01f};s.Sample(e,1,t);}require(s.n==1,"echo_stage_other_skill");
    }
    {   // the fade: from what is there, without a jump, all gone at the end; the next blow brings it back from where it was
        x::Ghost& g=x::ghosts[5];const auto was=g;g={};g.shown=true;x::Rise(g,1000);
        const auto at=[&](x::Time t){g.seen=x::Seen(g,t);return g.seen;};
        require(at(1000)==0.f&&at(1160)==.5f&&at(1000+x::RiseMs)==1.f&&at(9000)==1.f,"echo_rise");
        x::Fade(g,9000);float last=1,most=0;for(x::Time t=9000;t<=9000+x::FadeMs;t+=16){const float o=x::Seen(g,t);most=(std::max)(most,last-o);require(o<=last,"echo_fade_only_down");last=o;}
        require(x::Seen(g,9000)==1.f&&x::Seen(g,9000+x::FadeMs)==0.f&&most<.06f&&x::veils[5].fading,"echo_fade_smooth");
        const float half=at(9250);x::Rise(g,9250);require(std::fabs(half-.5f)<1e-4f&&x::Seen(g,9250)==half&&x::Seen(g,9250+x::RiseMs)==1.f&&!x::veils[5].fading,"echo_fade_turned_back");
        g.seen=.3f;x::Fade(g,20000);require(x::Seen(g,20000)==.3f&&x::Seen(g,20000+x::FadeMs)==0.f,"echo_fade_while_coming");
        g=was;x::veils[5].fading=false;
        alignas(16) U8 chr[0x300]{};const UP c=reinterpret_cast<UP>(chr);*reinterpret_cast<float*>(chr+0x268)=.25f;*reinterpret_cast<float*>(chr+0x274)=9.f;
        require(x::body::Set(c,.4f)&&*reinterpret_cast<float*>(chr+0x270)==.4f&&*reinterpret_cast<float*>(chr+0x274)==0.f&&*reinterpret_cast<float*>(chr+0x268)==.25f&&!x::body::Set(0,1.f)&&!x::body::Moved(c,.4f)&&x::body::Moved(c,.5f)&&!x::body::Moved(0,.5f),"echo_body_factor");
    }
    {   // 永罚大剑 : nothing follows the landing; he is upright 3 s after it, or gets up and walks off at 2.2 s: the echo's time in the clip ends there
        const x::Clip* land=x::FindStage(923040004);
        const auto run=[&](float until){x::Watch w{};x::Time t=1000;x::Entry e[1]{};for(int i=0;i<=146;++i,t+=10){e[0]={923040000,i*.01f};w.Sample(e,1,t);}
            for(int i=0;i*.01f<=until;++i,t+=10){e[0]={923040004,i*.01f};w.Sample(e,1,t);}x::Entry none[1]{{200000,0.f}};for(int i=0;i<10;++i,t+=10)w.Sample(none,1,t);return w;};
        auto stood=run(3.3f),left=run(2.2f);require(stood.n==2&&stood.Of(1).clip==land&&!stood.Of(1).open&&!stood.Of(1).Cut()&&left.n==2&&left.Of(1).Cut()&&left.Of(1).Reached()>=2180&&left.Of(1).Reached()<=2210,"echo_landing_until_up");
    }
    {   // the body: the pose he had, whatever the copy's own clip does (EchoPose.h)
        namespace m=x::mirror;using B=m::Bone;static m::Track k{};static B his[beast_ride::pose::Bones],own[beast_ride::pose::Bones];const auto P=beast_ride::pose::Bones;k=m::Track{};
        const auto stand=[&](B* b,float knee,float hair){for(int i=0;i<P;++i){const float* r=beast_ride::pose::Reference+i*7;b[i]={{r[0],r[1],r[2],0},{r[3],r[4],r[5],r[6]},{1,1,1,1}};}
            const auto q=beast_ride::pose::Unit({std::sin(knee/2),0,0,std::cos(knee/2)});beast_ride::pose::SetRot(b[9],q);for(int i=m::Used;i<P;++i)b[i].t[0]=hair;};
        const auto knee=[](const B& b){return 2*std::atan2(b.r[0],b.r[3]);};
        // he walks (the knee swings) for a second at 60 fps, the copy stands; it is shown 600 ms behind
        float worst=0;U32 shown=0;x::Time t=5000;
        for(int f=0;f<120;++f,t+=(f%3?17:16)){
            const auto swing=[](x::Time at){return .6f*std::sin(float(at-5000)*.006f);};
            stand(his,swing(t),7.f);k.now=t;k.at=t-x::DelayMs;k.show=t>=5000+x::DelayMs;m::Keep(k,his);m::Left(k.owner,his);
            if(!k.show)continue;
            stand(own,0.f,3.f);m::Put(k,own);require(k.put,"echo_pose_put");m::Left(k.copy,own);worst=(std::max)(worst,std::fabs(knee(own[9])-swing(k.at)));++shown;
            require(own[P-1].t[0]==3.f&&own[9].s[0]==1.f,"echo_pose_keeps_hair");
        }
        require(shown>70&&worst<.01f&&!k.late&&!k.missed&&k.wrote==shown,"echo_pose_follows");
        // the engine skips the copy for a frame: what lies there is ours, its own bones are not taken from it
        k.now=t;k.at=t-x::DelayMs;m::Put(k,own);require(k.put&&k.native[9].r[0]==0.f&&own[P-1].t[0]==3.f,"echo_pose_skipped_copy");
        // a hit stop: he stands still, and so does the echo 600 ms later, without drifting into the next pose
        const float held=knee(his[9]);for(int f=0;f<12;++f,t+=16){k.now=t;m::Keep(k,his);m::Left(k.owner,his);}stand(his,held+1.f,7.f);k.now=t;m::Keep(k,his);
        k.at=t-40;stand(own,0.f,3.f);m::Put(k,own);require(std::fabs(knee(own[9])-held)<.01f,"echo_pose_hit_stop");
        // nothing that old, or only what is left of the skill before: the copy keeps its own pose
        const U32 was=k.wrote;k.at=t+400;stand(own,.25f,3.f);m::Put(k,own);require(!k.put&&k.wrote==was&&k.late==1&&std::fabs(knee(own[9])-.25f)<1e-4f,"echo_pose_none");
        t+=9000;k.owner.have=false;stand(his,.5f,7.f);k.now=t;m::Keep(k,his);k.at=t-60;m::Put(k,own);require(k.put&&std::fabs(knee(own[9])-.5f)<1e-3f,"echo_pose_first_frame");k.at=t-300;stand(own,.25f,3.f);m::Put(k,own);require(!k.put,"echo_pose_gap");
        // not this skeleton: hands off
        stand(his,.1f,7.f);his[beast_ride::pose::Spine].t[1]+=1.f;const U32 n=k.n;k.now=t+=50;m::Keep(k,his);require(k.n==n&&k.missed==1,"echo_pose_other_skeleton");
        printf("ECHO_POSE_PASS|frames=%u|worst=%.4f\n",shown,double(worst));
    }
    {   // a leap that begins while it steps aside is no slope
        x::Pose at{};at.y=2.1f;at.ground=true;require(x::Carried(at,2.f)&&!x::Carried(at,1.8f),"echo_carried_ground");at.ground=false;require(!x::Carried(at,2.1f),"echo_carried_leap");
    }
    // what the owner plays
    {
        x::Watch w{};x::Time t=1000;x::Entry e[2]{{25000000,0.f},{25030500,0.f}};
        for(int i=0;i<200;++i,t+=10){e[0].at=e[1].at=i*.01f;w.Sample(e,2,t);}
        require(w.n==1&&w.Of(0).open&&w.Of(0).start==1000&&w.Of(0).Reached()>=1980,"echo_watch_one");
        for(int i=0;i<9;++i,t+=10)w.Sample(e,1,t);
        require(w.n==1&&!w.Of(0).open&&!w.Of(0).Cut()&&!w.Of(0).Missed(),"echo_watch_finished");
        e[0]={600040000,0.f};const x::Time begun=t;                       // a skill cancelled before it hits
        for(int i=0;i<50;++i,t+=10){e[0].at=i*.01f;w.Sample(e,1,t);}
        x::Entry none[1]{{200000,0.f}};for(int i=0;i<10;++i,t+=10)w.Sample(none,1,t);
        require(w.n==2&&w.Of(1).start==begun&&w.Of(1).Missed()&&w.Of(1).Cut(),"echo_watch_missed");
        // hit stop is no new press, the same clip from the start is; a leftover entry is neither
        e[0]={25030500,0.f};for(int i=0;i<100;++i,t+=10){e[0].at=i*.01f;w.Sample(e,1,t);}
        for(int i=0;i<45;++i,t+=10)w.Sample(e,1,t);
        for(int i=100;i<180;++i,t+=10){e[0].at=i*.01f;w.Sample(e,1,t);}
        require(w.n==3&&w.Of(2).open,"echo_watch_hitstop");
        for(int i=0;i<30;++i,t+=10){e[0].at=i*.01f;w.Sample(e,1,t);}
        require(w.n==4&&!w.Of(2).open&&w.Of(3).open,"echo_watch_again");
        for(int i=0;i<60;++i,t+=10)w.Sample(e,1,t);require(w.n==4&&!w.Of(3).open,"echo_watch_leftover");
        for(int k=0;k<20;++k)for(int i=0;i<20;++i,t+=10){e[0].at=i*.01f;w.Sample(e,1,t);}
        require(w.n==24&&w.Of(23).open,"echo_watch_ring");
    }
    {   // the way he went
        x::Path walk{};x::Pose o{};require(!walk.At(5,o),"echo_path_empty");
        for(int i=0;i<900;++i)walk.Push(1000+i*8,{i*.02f,0.f,-i*.01f,1.f},3.1f+i*.001f);
        require(walk.At(1000+899*8-600,o)&&std::fabs(o.x-(899-75)*.02f)<.001f&&std::fabs(o.z+(899-75)*.01f)<.001f,"echo_path_delay");
        walk.Push(1000+900*8,{500.f,0.f,0.f,1.f},0.f);require(walk.n==1&&walk.At(1000,o)&&o.x==500.f,"echo_path_warp");
    }
    {   // beside him on the ground only where he really stands: the top of a leap is just as flat
        x::Ghost g{};for(int i=0;i<200;++i)g.path.Push(1000+i*8,{0.f,0.f,-i*.01f,1.f},0.f,true);
        const x::Time t=1000+100*8+x::DelayMs;require(x::Level(g,t),"echo_level_ground");
        x::Ghost a{};for(int i=0;i<200;++i)a.path.Push(1000+i*8,{0.f,2.f,-i*.01f,1.f},0.f,i<60||i>140);
        require(!x::Level(a,t),"echo_level_leap");x::Pose o{};require(a.path.At(t-x::DelayMs,o)&&!o.ground&&o.y==2.f,"echo_level_height");
        require(x::Grounded(0),"echo_ground_unreadable");
    }
    {   // The private Wing clip and the normal skill share a single scaled copy.
        const auto* wing06=x::Find(979056000); const auto* dry06=x::Find(979056005);
        bool ok06=wing06 && dry06 && wing06->first==1033 && dry06->first==967 && x::IsSkill(wing06->id)
            && x::ShotFor(400000997)==734 && x::ShotFor(800000878)==734 && x::ShotFor(209830734)<0;
        const auto old06=x::localRank.load(); const bool gate06=x::gated.exchange(true);
        alignas(16) U8 dummy06[0x400]{};dummy06[0x122]=12;
        for(U32 n06=1;n06<=4;++n06) {
            x::localRank=n06; U32 num06=0,den06=0;
            ok06 &= x::ShotScale(209836194u,num06,den06) && num06==25*n06 && den06==30;
            ok06 &= !x::Counts(reinterpret_cast<UP>(dummy06),300707902,9)
                 && !x::Counts(reinterpret_cast<UP>(dummy06),209836194,9);
        }
        for (const auto& a06:x::kExtraSkills) {
            ok06 &= x::ShotFor(int(a06.behavior))==a06.row && x::ShotFor(int(x::ShotRow)+a06.row)<0;
            ok06 &= a06.row<1238 || (a06.row>=1241 && a06.row<1256);
        }
        for (U32 atk06=209836685;atk06<=209836695;++atk06) {
            ok06 &= x::OwnShot(atk06) && !x::Counts(reinterpret_cast<UP>(dummy06),atk06,9);
        }
        ok06 &= x::Find(763040000) && x::Find(228040000) && x::Find(849050001)
            && !x::Find(319040030) && !x::Find(319040031) && !x::Find(959060005);
        x::localRank=old06;x::gated=gate06;
        printf("ECHO06|echo06_nebula|%s\n",ok06?"PASS":"FAIL");require(ok06,"echo06_nebula");
    }
    {   // the golden dragon: its fade is baked into the effect (scripts/build_dragon_fxr.mjs) from these clip times
        const x::Clip* drake=x::Find(871040010);require(drake&&drake->first==2100&&drake->last==2933&&x::ShowAt(*drake)==1100&&x::TwinOf(42652132)==41003401&&!x::TwinOf(42652117)&&!x::TwinOf(0),"echo_twin_times");
    }
    {   // 弓, 弩, 法杖, 圣印记 have no echo, whoever holds them
        constexpr U32 lionU=600040000u,heavyU=25030500u;require(x::Find(701040060u)&&x::FarClip(701040060u,1,3,3)&&x::FarClip(705040060u,3,51,-1),"echo_far_skills");
        require(x::FarClip(lionU,3,57,3)&&!x::FarClip(lionU,1,57,3)&&x::FarClip(lionU,1,57,-1)&&x::FarClip(lionU,1,57,61)&&!x::FarClip(lionU,1,3,57)&&!x::FarClip(lionU,3,3,51),"echo_far_skill_hand");
        require(x::FarClip(heavyU,1,57,3)&&!x::FarClip(heavyU,2,57,3)&&x::FarClip(heavyU,2,3,51)&&!x::FarClip(heavyU,1,3,51)&&!x::FarClip(heavyU,1,-1,-1),"echo_far_heavy_hand");
        require(!x::FarWeapon(0,lionU),"echo_far_nobody");
    }
    {   // the copy keeps the weapons, never the talismans (亲爱的星尘 made its blades where it stands hidden)
        U8 worn[0x130];memset(worn,0x5A,sizeof worn);player_clone::CloneHands(worn,-1);bool bare=true,same=true;
        for(std::size_t i=0;i<sizeof worn;++i){const bool slot=i>=player_clone::kTalismanOff&&i<player_clone::kTalismanOff+4u*player_clone::kTalismanSlots;(slot?bare:same)&=worn[i]==(slot?0xFF:0x5A);}
        require(bare&&same,"echo_no_talismans");
    }
    {   // a projectile that shares its hit row with the blade: only the blade is repeated as a strike
        alignas(16) static U8 hit[0x400]{},shot[0x100]{};static UP table[3]{};const auto h=reinterpret_cast<UP>(hit),s=reinterpret_cast<UP>(shot);
        static int kind{};table[2]=reinterpret_cast<UP>(static_cast<int(__fastcall*)(UP)>([](UP)->int{return kind;}));*reinterpret_cast<UP*>(shot)=reinterpret_cast<UP>(table);*reinterpret_cast<U32*>(shot+x::tint::BulletIdAt)=4750270u;
        hit[0x122]=12;const bool was=x::gated.load();x::gated=true;require(x::Counts(h,600000866u,3),"echo_blade_counts");
        *reinterpret_cast<UP*>(hit+0x228)=s;kind=3;require(!x::Counts(h,600000866u,3)&&x::Counts(h,300000001u,3),"echo_thorn_fired_again");
        kind=2;require(x::Counts(h,600000866u,3),"echo_blade_kind");kind=3;*reinterpret_cast<U32*>(shot+x::tint::BulletIdAt)=4750271u;require(x::Counts(h,600000866u,3),"echo_other_shot");x::gated=was;
    }
    {   // which hits count
        alignas(16) static U8 hit[0x400]{};const auto h=reinterpret_cast<UP>(hit);
        const auto make=[&](U8 kind,std::initializer_list<U32> tags){memset(hit,0,sizeof hit);hit[0x122]=kind;for(U32 n:tags)*reinterpret_cast<U32*>(hit+0x124+4*(n/32))|=1u<<(n%32);};
        make(1,{100,130});{const bool was=x::gated.load();x::gated=true;require(!x::Counts(h,8974300u,3)&&!x::Counts(h,8974318u,3)&&x::Counts(h,8974299u,3)&&x::Counts(h,8974319u,3)&&!x::Counts(h,87200001u,3),"echo_slash_copies");x::gated=was;}
        require(x::Counts(h,5000500,3)&&!x::Counts(h,5000500,51)&&!x::Counts(h,5000500,57)&&!x::Counts(h,5000500,61)&&!x::Counts(h,5000500,-1),"echo_charged");
        require(!x::Counts(h,x::Strike,3)&&!x::Counts(h,8975200,3)&&!x::Counts(h,209786010,3)&&!x::Counts(h,x::ShotAtk+3,3),"echo_never_itself");
        make(1,{130});require(!x::Counts(h,5000500,3),"echo_plain_attack");
        make(12,{});require(x::Counts(h,300000001,3),"echo_skill_kind");make(1,{112,130});require(x::Counts(h,300000001,3),"echo_skill_tag");
        make(1,{112,113});require(!x::Counts(h,300000001,3),"echo_character_skill");make(3,{100});require(!x::Counts(h,300000001,3),"echo_spell");
        *reinterpret_cast<U32*>(hit+0x40)=x::Strike;*reinterpret_cast<U32*>(hit+0x44)=1;
        require(x::IsStrike(p,h)&&!x::IsStrike(0,h)&&!x::IsStrike(p+8,h),"echo_strike_own");
        require(x::Own(p,h)&&!x::Own(0,h)&&!x::Own(p+8,h),"echo_own_strike");*reinterpret_cast<U32*>(hit+0x40)=x::ShotAtk+308;require(!x::IsStrike(p,h)&&x::Own(p,h)&&!x::Own(p+8,h),"echo_own_shot");
        *reinterpret_cast<U32*>(hit+0x40)=209786005;require(!x::Own(p,h)&&x::CopiedShot(209786005)&&!x::CopiedShot(209840000),"echo_own_not_barrage");
    }
    {   // Mimic two resident effects on a copy plus a different effect.
        static bool effects06[3]{};
        static const auto has06=+[](void*,int id06)->bool {
            return id06==41003331?effects06[0]:id06==41003332?effects06[1]:true;
        };
        static const auto drop06=+[](void*,int id06)->bool {
            effects06[id06==41003331?0:id06==41003332?1:2]=false;return true;
        };
        std::array<U8,32> oldHas06{},oldDrop06{};
        const UP pos06=imageBase+selection_abi::hasEffectRva,del06=imageBase+sinner_native::RemoveEffectRva;
        memcpy(oldHas06.data(),reinterpret_cast<void*>(pos06),32);memcpy(oldDrop06.data(),reinterpret_cast<void*>(del06),32);
        fixture::endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(has06));
        fixture::endpoint(sinner_native::RemoveEffectRva,reinterpret_cast<UP>(drop06));
        alignas(16) static U8 body06[0x800]{};
        *reinterpret_cast<UP*>(body06+0x190)=reinterpret_cast<UP>(effects06);
        auto& g06=x::ghosts[5];g06={};g06.slot.actor=reinterpret_cast<UP>(body06);
        effects06[0]=effects06[1]=effects06[2]=true;
        x::Hidden(g06);
        bool ok06=!effects06[0] && !effects06[1] && effects06[2] && g06.slot.phase==player_clone::Phase::Parked;
        // Re-applied by the armor updater while parked, then reused after a skin switch.
        static const auto put06=+[](void*,int id06,U32)->void {
            if(id06==41003331 || id06==41003332) effects06[id06-41003331]=true;
        };
        std::array<U8,32> wasPut06{};const UP putPos06=imageBase+sinner_native::ReceivedApplyRva;
        memcpy(wasPut06.data(),reinterpret_cast<void*>(putPos06),32);
        fixture::endpoint(sinner_native::ReceivedApplyRva,reinterpret_cast<UP>(put06));
        alignas(16) U8 equip06[0x130]{};
        *reinterpret_cast<UP*>(body06+0x670)=reinterpret_cast<UP>(equip06);
        for (int i06=0;i06<10;++i06) {
            auto& row06=*reinterpret_cast<int*>(equip06+0xE0);
            row06=99063600+i06*100000;
            player_clone::DressEffects(g06.slot.actor,true);
            ok06 &= effects06[0] && !effects06[1];
            row06+=1500;
            player_clone::DressEffects(g06.slot.actor,true);
            ok06 &= !effects06[0] && effects06[1];
            player_clone::DressEffects(g06.slot.actor,false);
            ok06 &= !effects06[0] && !effects06[1] && effects06[2];
            ++row06;player_clone::DressEffects(g06.slot.actor,true);
            ok06 &= !effects06[0] && !effects06[1];
        }
        memcpy(reinterpret_cast<void*>(putPos06),wasPut06.data(),32);
        FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(putPos06),32);
        g06={};
        memcpy(reinterpret_cast<void*>(pos06),oldHas06.data(),32);memcpy(reinterpret_cast<void*>(del06),oldDrop06.data(),32);
        FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(pos06),32);FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(del06),32);
        printf("ECHO06|echo06_outfit|%s\n",ok06?"PASS":"FAIL");require(ok06,"echo06_outfit");
    }
    {   // each strike pays the oldest hit sent at that enemy, once; a bystander pays nothing
        x::Forget();x::dues[0]={11,200,50,0,0,0,2};x::dues[1]={11,100,70,0,0,0,2};x::dues[2]={22,100,90,0,0,0,1};
        require(x::TakeStrike(11)==70&&x::TakeStrike(11)==50&&x::TakeStrike(11)==0&&x::TakeStrike(22)==0&&x::dues[2].state==1,"echo_strike_queue");
        for(int i=0;i<int(x::shots.size())+8;++i)x::Queue({x::Time(100+i),i,0,0});
        int n=0,low=99;for(const auto& s:x::shots)if(s.row>=0){++n;low=(std::min)(low,s.row);}require(n==int(x::shots.size())&&low==8,"echo_shot_queue");x::Forget();
        for(const auto& s:x::shots)require(s.row<0,"echo_shot_forget");
        U32 num=0,den=0;x::localRank=4;require(x::ShotScale(x::ShotAtk+5,num,den)&&num==100&&den==30&&!x::ShotScale(209786005,num,den),"echo_shot_scale");
        x::localRank=1;require(x::ShotScale(x::ShotAtk,num,den)&&num==25,"echo_shot_scale_first");
        // with 弹幕大师: a source hit of 1000 is 300 in the row; the echo's shot is worth 250 a pick, the extra ones beside it 25 / 50 / 75 / 100 % of that together
        for(U32 r=1;r<=4;++r){x::localRank=r;require(x::ShotScale(x::ExtraAtk-1,num,den)&&300ull*num/den==250ull*r,"echo_shot_beside_extra");
            require(x::ShotScale(x::ExtraAtk,num,den)&&x::ShotScale(x::ShotEnd-1,num,den)&&!x::ShotScale(x::ShotEnd,num,den)&&!x::ExtraShot(x::ExtraAtk-1)&&x::ExtraShot(x::ExtraAtk),"echo_extra_scale");
            for(U32 step=1;step<=4;++step){(void)x::ShotScale(x::ExtraAtk,num,den);const U32 many=step>1?2u:1u;require(300ull*num*quest_boost::Permille(step)*many/(den*1000ull)==625ull*r*step/10ull,"echo_extra_total");}}
        require(!x::Counts(reinterpret_cast<UP>(+std::array<U8,0x400>{}.data()),x::ExtraAtk,3),"echo_extra_never_repeats");x::localRank=0;
    }
    {   // the copy's events: a stand-in for the native dispatcher counts what gets through
        static U32 seen[2]{};static U8 on{};static U32 trails{};seen[0]=seen[1]=trails=0;
        const auto keep=x::beforeA.load();x::beforeA=[](UP,UP ev,UP,UP)->UP{if(Read<U32>(ev)==96&&Read<U32>(Read<UP>(ev+8))==x::TrailFx){++trails;on=Read<U8>(ev+0x18);}else ++seen[0];return 7;};
        x::Dispatch other=[](UP,UP,UP,UP)->UP{++seen[1];return 9;};
        alignas(16) static U8 self[0x40]{},ev[0x40]{},par[0x40]{};static std::uint64_t copy[2]{},man[2]{};
        const auto call=[&](std::uint64_t* who,U32 type,bool active){*reinterpret_cast<UP*>(self+0x18)=reinterpret_cast<UP>(who);*reinterpret_cast<U32*>(ev)=type;*reinterpret_cast<UP*>(ev+8)=reinterpret_cast<UP>(par);ev[0x18]=active;
            return x::Gate(other,reinterpret_cast<UP>(self),reinterpret_cast<UP>(ev),0,0,true);};
        x::veils[2].chr=reinterpret_cast<UP>(copy);x::veils[2].shown=false;
        for(U32 type:{0u,1u,2u,5u,66u,67u,144u,307u,330u,401u})require(call(copy,type,true)==0,"echo_gate_blocks");
        require(!seen[1]&&!trails&&call(man,1,true)==9&&call(man,66,true)==9&&seen[1]==2&&call(copy,224,true)==9&&!call(copy,128,true),"echo_gate_only_the_copy");
        x::veils[2].shown=true;++x::frames;require(!call(copy,1,true)&&trails==1&&on==1&&!call(copy,1,true)&&trails==1,"echo_trail_once_a_frame");
        ++x::frames;require(call(copy,128,true)==9&&trails==2&&on==0,"echo_trail_next_frame");
        par[0]=7;require(!call(copy,129,true),"echo_no_voice");par[0]=0;
        x::veils[2].hitAt=1;x::veils[2].from=x::veils[2].until=0;++x::frames;require(call(copy,224,true)==9&&trails==2&&!x::veils[2].on,"echo_trail_off");
        // an effect that hangs on a state: asked of the owner, passed on without the condition, always from the same address
        static UP asked{};static std::uint16_t which{};static bool yes{};static UP got[3]{};static U32 times{},held{};const auto real=x::HasState;
        x::HasState=[](UP who,std::uint16_t s) noexcept{asked=who;which=s;return yes;};
        x::Dispatch see=[](UP,UP e,UP,UP)->UP{if(Read<U32>(e)==96){const UP q=Read<UP>(e+8);got[times++%3]=q;held+=Read<std::uint16_t>(q+0x10);}return 5;};
        const auto effect=[&](std::uint16_t s){*reinterpret_cast<UP*>(self+0x18)=reinterpret_cast<UP>(copy);*reinterpret_cast<U32*>(ev)=96;*reinterpret_cast<std::uint16_t*>(par+0x10)=s;ev[0x18]=1;return x::Gate(see,reinterpret_cast<UP>(self),reinterpret_cast<UP>(ev),0,0,false);};
        x::veils[2].owner=reinterpret_cast<UP>(man);yes=false;require(!effect(2211)&&!times&&asked==reinterpret_cast<UP>(man)&&which==2211,"echo_effect_no_state");
        yes=true;require(effect(2211)==5&&effect(2211)==5&&times==2&&got[0]==got[1]&&got[0]!=reinterpret_cast<UP>(par)&&*reinterpret_cast<std::uint16_t*>(par+0x10)==2211&&!held,"echo_effect_state");
        asked=0;require(effect(0)==5&&!asked&&got[2]==reinterpret_cast<UP>(par),"echo_effect_free");
        x::veils[2].fading=true;require(effect(0)==5&&!call(copy,128,true)&&!call(copy,129,true)&&call(copy,193,true)==9&&call(copy,224,true)==9,"echo_fading_effects_fade_along");
        x::veils[2].shown=false;require(!effect(0),"echo_hidden_effects_end");x::veils[2].shown=true;x::veils[2].fading=false;
        // the dragon gets our golden twin from the start of the clip on, always from the same address; none while it fades or when nothing plays
        static U32 fx{},flag{};static UP from[2]{};static int calls{};fx=flag=0;calls=0;
        x::Dispatch twin=[](UP,UP e,UP,UP)->UP{const UP q=Read<UP>(e+8);fx=Read<U32>(q);flag=Read<U32>(q+4);from[calls++%2]=q;return 6;};
        const auto dragon=[&]{*reinterpret_cast<U32*>(par)=42652132u;*reinterpret_cast<U32*>(par+4)=280u;*reinterpret_cast<U32*>(ev)=96;*reinterpret_cast<std::uint16_t*>(par+0x10)=0;return x::Gate(twin,reinterpret_cast<UP>(self),reinterpret_cast<UP>(ev),0,0,true);};
        x::veils[2].shown=false;x::veils[2].live=false;require(!dragon()&&!calls,"echo_twin_idle");
        x::veils[2].live=true;require(dragon()==6&&dragon()==6&&fx==41003401u&&flag==280u&&from[0]==from[1]&&from[0]!=reinterpret_cast<UP>(par)&&*reinterpret_cast<U32*>(par)==42652132u,"echo_twin_before_it_shows");
        x::veils[2].shown=true;require(dragon()==6&&calls==3,"echo_twin_shown");x::veils[2].fading=true;require(!dragon()&&calls==3,"echo_twin_ends");
        x::veils[2].fading=x::veils[2].live=false;*reinterpret_cast<U32*>(par)=*reinterpret_cast<U32*>(par+4)=0;
        x::HasState=real;x::veils[2].owner=0;
        // everybody else's events only pass by
        x::Dispatch nop=[](UP,UP,UP,UP)->UP{return 1;};LARGE_INTEGER q0{},q1{},hz{};QueryPerformanceFrequency(&hz);*reinterpret_cast<UP*>(self+0x18)=reinterpret_cast<UP>(man);*reinterpret_cast<U32*>(ev)=0;UP all=0;
        QueryPerformanceCounter(&q0);for(int i=0;i<2000000;++i)all+=x::Gate(nop,reinterpret_cast<UP>(self),reinterpret_cast<UP>(ev),0,0,true);QueryPerformanceCounter(&q1);
        const double ns=double(q1.QuadPart-q0.QuadPart)*1e9/double(hz.QuadPart)/2e6;printf("ECHO_GATE_COST|ns=%.1f\n",ns);require(all==2000000&&ns<400,"echo_gate_cost");
        x::veils[2].chr=0;x::veils[2].shown=false;x::veils[2].hitAt=0;x::beforeA=keep;
    }
    {   // the makers of effects, their inner calls patched as in the game: every argument and the return value stay; only the copy's effects get the colour
        namespace t=x::tint;const UP realBase=imageBase;const auto keep=x::veils[1].chr.load();const auto keepTrail=t::beforeTrail.load();
        constexpr U32 size=0x2D00000u;imageBase=reinterpret_cast<UP>(VirtualAlloc(nullptr,size,MEM_RESERVE,PAGE_NOACCESS));require(imageBase!=0,"echo_tint_image");
        const auto put=[&](UP rva,const void* from,std::size_t n){require(VirtualAlloc(reinterpret_cast<void*>(imageBase+(rva&~UP(4095))),8192,MEM_COMMIT,PAGE_EXECUTE_READWRITE)!=nullptr,"echo_tint_page");memcpy(reinterpret_cast<void*>(imageBase+rva),from,n);};
        IMAGE_DOS_HEADER dos{};dos.e_lfanew=0x100;put(0,&dos,sizeof dos);IMAGE_NT_HEADERS64 nt{};nt.OptionalHeader.SizeOfImage=size;put(0x100,&nt,sizeof nt);
        for(const auto& c:t::kCalls)put(c.rva-c.before,c.bytes.data(),c.n);put(t::SetterRva,t::kSetter.data(),t::kSetter.size());
        std::vector<Patch> plan;require(t::Prepare(plan)==63u&&plan.size()==6&&t::setter,"echo_tint_prepared");
        // nothing that GameplayFixes checks may be touched (EffectAbi.h of its effects module): else all of 画面特效 is off
        const std::pair<UP,UP> foreign[]={{0x353590,24},{0xEDE8E0,24},{0xEDEE30,24},{0xEDE820,5},{0xEDE852,13},{0xEDFA60,24},{0x4C67AF,17},{0xEDF210,17},{0x63F840,24},{0x3D4180,27},{0x6AF500,15},{0x35313A,88},{0x2330E70,24},{0xEE2842,25}};
        for(const auto& q:plan)for(const auto& [rva,n]:foreign)require(q.address+5<=imageBase+rva||q.address>=imageBase+rva+n,"echo_tint_leaves_gameplayfixes");
        // stand-ins. Targets: a character question returns its argument + 5; the projectile maker sets *out = its fifth argument and returns out.
        const U8 plus5[]={0x48,0x8d,0x41,0x05,0xc3},bulletFx[]={0x48,0x8b,0x44,0x24,0x28,0x48,0x89,0x02,0x48,0x8b,0xc2,0xc3},copy16[]={0x0f,0x10,0x02,0x0f,0x11,0x01,0xc3};
        put(t::OwnerRva,plus5,sizeof plus5);put(t::GroupRva,plus5,sizeof plus5);put(t::BulletFxRva,bulletFx,sizeof bulletFx);put(t::SetterRva,copy16,sizeof copy16);
        // around the calls: push rbx; sub rsp,20h; mov rbx,rdx; CALL; add rsp,20h; pop rbx; ret  /  mov rax,[rsp+28h]; sub rsp,38h; mov [rsp+20h],rax; CALL; add rsp,38h; ret
        const U8 in1[]={0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xda},out1[]={0x48,0x83,0xc4,0x20,0x5b,0xc3},in2[]={0x48,0x8b,0x44,0x24,0x28,0x48,0x83,0xec,0x38,0x48,0x89,0x44,0x24,0x20},out2[]={0x48,0x83,0xc4,0x38,0xc3};
        for(unsigned i=0;i<6;++i){const UP c=t::kCalls[i].rva;if(i<2){put(c-sizeof in1,in1,sizeof in1);put(c+5,out1,sizeof out1);}else{put(c-sizeof in2,in2,sizeof in2);put(c+5,out2,sizeof out2);}
            require(plan[i].address==imageBase+c&&!memcmp(reinterpret_cast<void*>(plan[i].address),plan[i].before.data(),5)&&plan[i].after[0]==0xE8,"echo_tint_before");memcpy(reinterpret_cast<void*>(plan[i].address),plan[i].after.data(),5);}
        FlushInstructionCache(GetCurrentProcess(),nullptr,0);
        alignas(16) static U8 ins[0xC0]{};x::Veil& veil=x::veils[1];veil.glow=1.f;static std::uint64_t copy[0x20]{},man[0x20]{},model{},other{},shot[0x20]{};UP out=0;const auto P=[](const void* q){return reinterpret_cast<UP>(q);};
        copy[t::ModelAt/8]=P(&model);man[t::ModelAt/8]=P(&other);x::veils[1].chr=P(copy);x::veils[1].dimmed=x::veils[1].blades=0;t::shotFx=0;
        const auto colour=[&]{return *reinterpret_cast<U32*>(ins+t::ColourAt);};const auto fresh=[&](U32 fx=9780161u){*reinterpret_cast<U32*>(ins+t::ColourAt)=t::White;*reinterpret_cast<U32*>(ins+t::IdAt)=fx;out=0;};
        const auto ask=[](unsigned i,UP who,UP made){return Fn<UP(__fastcall*)(UP,UP)>(t::kCalls[i].rva-8)(who,made);};
        require(t::Colour==0x59999999u,"echo_tint_colour");
        fresh();require(ask(0,P(copy),P(ins))==P(copy)+5&&colour()==t::Colour&&x::veils[1].dimmed==1,"echo_tint_character");
        fresh();require(ask(0,P(man),P(ins))==P(man)+5&&colour()==t::White,"echo_tint_nobody_else");
        fresh();require(ask(1,P(&model),P(ins))==P(&model)+5&&colour()==t::Colour&&x::veils[1].dimmed==2,"echo_tint_weapon");
        fresh();require(ask(1,P(&other),P(ins))==P(&other)+5&&colour()==t::White,"echo_tint_weapon_else");
        fresh(41003401u);require(ask(0,P(copy),P(ins))==P(copy)+5&&colour()==t::White&&x::veils[1].dimmed==2,"echo_tint_twin");
        fresh();*reinterpret_cast<U32*>(ins+t::ColourAt)=0x80402010u;require(ask(0,P(copy),P(ins))==P(copy)+5&&colour()==0x80402010u,"echo_tint_already_coloured");
        for(unsigned i=2;i<6;++i)for(const auto& [param,mine]:std::initializer_list<std::pair<U32,bool>>{{x::ShotRow,true},{x::ShotRow+2005,true},{x::ShotRow-1,false},{x::ShotAtk,false},{42652132u,false}}){
            *reinterpret_cast<U32*>(P(shot)+t::BulletIdAt)=param;fresh();require(Fn<UP(__fastcall*)(UP,UP,UP,UP,UP)>(t::kCalls[i].rva-14)(P(shot),P(&out),1,2,P(ins))==P(&out)&&out==P(ins)&&colour()==(mine?t::Colour:t::White),"echo_tint_projectile");}
        require(t::shotFx==8,"echo_tint_projectile_count");
        fresh();require(Fn<UP(__fastcall*)(UP,UP,UP,UP,UP)>(t::kCalls[2].rva-14)(P(shot),P(&out),1,2,0)==P(&out)&&!out,"echo_tint_none_made");
        // its living effects are held on to and fade with it; each is let go once: when it has ended, or all of them with the copy. The last hold deletes.
        {
            t::Paint(veil,1.f,true);static int deleted{};deleted=0;static UP table[1]{};table[0]=reinterpret_cast<UP>(+[](UP) {++deleted;});
            alignas(16) static U8 fx[3][0xC0]{};const auto U=[&](int i,UP at)->U32&{return *reinterpret_cast<U32*>(fx[i]+at);};
            for(int i=0;i<3;++i){memset(fx[i],0,sizeof fx[i]);*reinterpret_cast<UP*>(fx[i])=P(table);U(i,8)=1;U(i,t::StateAt)=i==1?0:1;U(i,t::ColourAt)=t::White;U(i,t::IdAt)=9780161u;t::Made(P(copy),P(fx[i]));}
            require(U(0,8)==2&&U(1,8)==2&&U(2,8)==2&&U(0,t::ColourAt)==t::Colour,"echo_keep");
            t::Paint(veil,.5f);require(U(0,t::ColourAt)==t::Scaled(t::Colour,.5f)&&U(1,t::ColourAt)==t::Scaled(t::Colour,.5f)&&U(0,8)==2,"echo_keep_fades");
            U(0,t::StateAt)=3;U(0,t::ColourAt)=0x11223344u;t::Paint(veil,.2f);require(U(0,8)==1&&U(0,t::ColourAt)==0x11223344u&&!deleted&&U(2,8)==2,"echo_keep_ended");t::Paint(veil,.1f);require(U(0,8)==1,"echo_keep_let_go_once");
            t::Paint(veil,1.f);require(U(2,t::ColourAt)==t::Colour,"echo_keep_comes_back");
            U(2,8)=1;t::Paint(veil,0.f);require(U(2,t::ColourAt)==0u&&!deleted,"echo_keep_dark");t::Paint(veil,0.f,true);require(deleted==1&&U(1,8)==1&&U(2,8)==0,"echo_keep_last_one_deletes");
            for(const auto& h:veil.held)require(!h.ins,"echo_keep_empty");
            for(int i=0;i<60;++i){U(0,8)=1;U(0,t::ColourAt)=t::White;t::Made(P(copy),P(fx[0]));}int used=0;for(auto& h:veil.held){used+=h.ins!=0;h={};}require(used==int(x::Veil::Most),"echo_keep_full");
            veil.dimmed=2;veil.kept=0;veil.glow=1.f;*reinterpret_cast<UP*>(ins)=0;
            veil.glow=.5f;fresh();t::Made(P(copy),P(ins));require(colour()==t::Scaled(t::Colour,.5f),"echo_keep_made_while_fading");for(auto& h:veil.held)h={};veil.glow=1.f;
        }
        // weapon trails: painted after every update of the slot while they are alive, only the copy's
        static std::uint64_t slot[0x10]{},who[1]{};static int updates{};updates=0;t::beforeTrail=[](UP,UP,UP,UP)->UP{++updates;return 3;};auto* lanes=reinterpret_cast<float*>(ins+t::EngineAt);
        slot[t::TrailAt/8]=P(ins);*reinterpret_cast<UP*>(ins)=imageBase+t::TrailVtable;*reinterpret_cast<U32*>(ins+t::StateAt)=1;
        const auto trail=[&](const void* c){who[0]=P(c);for(int i=0;i<4;++i)lanes[i]=1.f;return t::TrailUpdate(P(slot),0,P(who),0)==3;};
        require(trail(copy)&&lanes[0]==.6f&&lanes[2]==.6f&&lanes[3]==.35f&&x::veils[1].blades==1,"echo_tint_trail");
        require(trail(man)&&lanes[0]==1.f&&lanes[3]==1.f,"echo_tint_trail_else");*reinterpret_cast<U32*>(ins+t::StateAt)=0;require(trail(copy)&&lanes[3]==1.f,"echo_tint_trail_not_alive");
        *reinterpret_cast<U32*>(ins+t::StateAt)=1;slot[t::TrailAt/8]=0;require(trail(copy)&&lanes[3]==1.f&&updates==4,"echo_tint_trail_none");*reinterpret_cast<UP*>(ins)=0;
        for(auto& h:veil.held)h={};x::veils[1].chr=0;fresh();require(ask(0,P(copy),P(ins))==P(copy)+5&&colour()==t::White,"echo_tint_no_copy");
        // somebody else at one of the calls: that one is left alone, the others still work
        for(const auto& c:t::kCalls)put(c.rva-c.before,c.bytes.data(),c.n);const U8 taken=0xCC;put(0xEDE94Au,&taken,1);plan.clear();require(t::Prepare(plan)==62u&&plan.size()==5&&!t::setter,"echo_tint_taken_call");
        VirtualFree(reinterpret_cast<void*>(imageBase),0,MEM_RELEASE);imageBase=realBase;x::veils[1].chr=keep;x::veils[1].dimmed=x::veils[1].blades=0;t::shotFx=0;t::on=0;t::setter=false;t::beforeTrail=keepTrail;veil.glow=0.f;veil.kept=0;for(auto& h:veil.held)h={};
        printf("ECHO_TINT_PASS|colour=%08X|calls=6|trail=1|fades=1\n",t::Colour);
    }
    {   // the offer and the steps
        const auto* r=re::FindRule(x::Flag);unsigned was=9;const int own=personal_tier::Family(x::Card);require(r&&r->item==x::Card&&own>=0&&personal_tier::families[unsigned(own)][0]==x::Card&&personal_tier::lengths[unsigned(own)]==x::Tiers.size(),"echo_rule");
        U32 held=0;const auto has=[&](U32 id){const U32 n=x::Rank(id);return n&&n<=held;};
        for(held=0;held<4;++held)require(personal_tier::Eligible(x::Card,true,has)&&personal_tier::Next(x::Card,has,was)==x::Tiers[held]&&was==held,"echo_next_step");
        require(!personal_tier::Eligible(x::Card,true,has)&&personal_tier::Eligible(x::Card,false,has),"echo_full");
        for(U32 tier:x::Tiers)require(ability_roots::Slot(tier)<ability_roots::slots,"echo_recovered");
        require(style::Styles(x::Card)&&style::Cats(x::Card)==1&&std::binary_search(std::begin(training_catalog::kAbilities),std::end(training_catalog::kAbilities),x::Card),"echo_lists");
    }
    printf("ECHO_RELEASE_PASS|clips=%zu|stages=%zu|shots=%zu|delay=600|share=25x4|gate|trail|queue|fade|offer\n",std::size(x::kClips),std::size(x::kStages),std::size(x::kShots));
}

{
    namespace x=echo_release;
    // The actual rows in the actor's active list, including a teammate with no local card.
    struct Sim {
        alignas(16) U8 chr[0x200]{},module[0x30]{},card[0x80]{},tier[0x80]{};
        UP actor() {return reinterpret_cast<UP>(chr);}
        void set(U32 rank,bool claw) {
            *reinterpret_cast<UP*>(chr+0x190)=reinterpret_cast<UP>(module);
            *reinterpret_cast<UP*>(module+0x10)=actor();
            *reinterpret_cast<UP*>(module+8)=reinterpret_cast<UP>(card);
            *reinterpret_cast<UP*>(card+0x38)=reinterpret_cast<UP>(tier);
            *reinterpret_cast<U32*>(card+8)=claw?8974240u:0u;
            *reinterpret_cast<U32*>(tier+8)=rank?x::Tiers[rank-1]:0u;
        }
    } chaseSelf,chasePeer;
    const U32 originalRank=x::localRank;const bool oldGate=x::gated;
    x::Forget();x::gated=true;
    for(U32 r=0;r<=4;++r) for(bool claw:{false,true}) {
        chaseSelf.set(r,claw);chasePeer.set(4,!claw);
        require(x::RankOf(chaseSelf.actor())==r && x::ChaseOwner(chaseSelf.actor(),r)==(r!=0 && claw) &&
            x::ChaseOwner(chasePeer.actor(),x::RankOf(chasePeer.actor()))!=claw,"chase_card_per_owner");
        const bool both=x::ChaseOwner(chaseSelf.actor(),x::RankOf(chaseSelf.actor()));
        for(int clipId:{318500060,318500061,318500062,318500063,318500070,318500071}){
            x::Watch plain{}; x::Entry ev{clipId,0.f}; plain.Sample(&ev,1,1000,0,both);
            ev.at=1.2f;plain.Sample(&ev,1,2200,0,both);
            require(!plain.n&&!x::Chase(U32(clipId))&&!x::Find(clipId),"jump_only_no_cue");
        }
        for(int waveId=600000073;waveId<=600000075;++waveId)
            require(x::ChaseShot(waveId,both)<0,"jump_only_no_shot");
        for(const auto& c:x::kChases) {
            x::Watch w{}; x::Entry e[2]{{int(c.id),0.f},{int(c.id),0.f}};
            w.Sample(e,2,1000,0,both);
            require(w.n==U32(both)&&!x::Find(int(c.id)),"chase_gated_with_duplicate_timeact");
            if(both) {
                require(w.Of(0).clip==&c,"chase_clip");
                e[0].at=(float(c.first)+10.f)/1000.f;w.Sample(e,2,1010+c.first,0,true);
                require(x::Lands(w,0,1)==(c.id!=x::AirSlash),"chase_contact");
            }
        }
        x::localRank=r;
        U32 n=0,divisor=0;
        require(x::Part(800,r)==int(200*r),"chase_cut_rank");
        if(r)for(U32 a:{209836696u,209836707u,209836710u,209836715u,209836760u}) {
            require(x::ShotScale(a,n,divisor)&&n==25*r&&divisor==100&&x::OwnShot(a)&&x::CopiedShot(a)&&!x::ExtraShot(a),"chase_shot_rank");
        }
        require(x::ChaseShot(600601047,both)==(both?1273:-1) && x::ChaseShot(600301021,both)==(both?1281:-1),"chase_shots_only_with_pair");
    }
    *reinterpret_cast<U32*>(chaseSelf.card+0x68)=2;
    require(!x::ChaseOwner(chaseSelf.actor(),4),"chase_expired_card");
    require(x::DelayMs==600 && x::GoldSp==18579 && x::Part(1200,5)==1200,"chase_delay_gold_cap");
    for(const auto& a:x::kChaseShots)require(x::ChaseShot(int(a.behavior),true)==int(a.row)&&x::ChaseShot(int(a.behavior),false)<0,"chase_all_variants");
    for(const auto& a:x::kShots)require(x::ChaseShot(int(a.behavior),true)==int(a.row),"chase_ordinary_same");
    require(x::ChaseShot(300000999,true)==1278&&x::ChaseShot(700000775,true)==1280&&x::ChaseShot(300310999,true)==1279&&x::ChaseShot(700310775,true)==1279,"chase_fire_variants");
    require(x::ChaseShot(600301038,true)==1301&&x::ChaseShot(600601048,true)==1274&&x::ChaseShot(600301028,true)<0,"chase_late_wave_look");
    for(int i=0;i<3;++i)require(x::ChaseShot(600000602+i,true)==1275+i&&x::FlatShot(1275+i),"chase_shock");
    require(x::ChaseBurst(209836742u)&&x::ChaseBurst(209836761u)&&ut_burst::LevelPermille(15)==1980,"chase_colossal");
    // Simulate the ten-slot queue. The next slash can begin at any point of the input window.
    for(int first:{318500020,318500023,318500031}){
        x::Time t=2000;x::Watch w{};
        const auto run=[&](int actionId,int frames){for(int i=0;i<frames;++i,t+=10){x::Entry e[2]{{actionId,i*.01f},{actionId,i*.01f}};w.Sample(e,2,t,0,true);}};
        if(first==318500023)run(318500040,205);
        if(first==318500031) {
            run(318500030,95);
            for(int j=0;j<210;++j,t+=10){x::Entry e{318500030,.94f};w.Sample(&e,1,t,0,true);}
            require(w.n==1&&!x::Lands(w,0,1)&&!x::Done(w,0,1,2400),"chase_hold_without_showing");
        }
        U32 start=w.n;
        run(first,first==318500031?76:159);run(318500021,165);run(318500022,120);
        require(w.n==start+3&&w.Of(start).clip->id==U32(first),"chase_three");
        if(first==318500031) require(x::Lands(w,0,1)&&!x::Done(w,0,1,3020),"chase_long_land");
        for(U32 k=start;k<start+2;++k) {
            const auto& a=w.Of(k);const auto& b=w.Of(k+1);
            require(x::NextSlash(a.clip->id,b.clip->id)&&x::Link(a,&b,b.start+x::DelayMs-80),"chase_keep_one_body");
        }
        require(!x::Link(w.Of(start+2),nullptr,t),"chase_end");
    }
    for(int actionId:{318500025,318500026,318500027,318500020,318500030}){
        x::Watch w{};x::Entry e{actionId,0.f};w.Sample(&e,1,1000,0,true);
        e.at=.4f;w.Sample(&e,1,1400,0,true);w.Sample(nullptr,0,1500,0,true);
        require(w.n==1&&w.Of(0).Missed()&&!x::Lands(w,0,1),"chase_cut_no_ghost");
    }
    x::OnChaseCue(x::AirSlash);x::PutStrike({15,1780,200,0,0,0,1},1267208);
    require(x::dues[0].state==3&&!x::TakeStrike(15),"chase_air_held");
    x::FinishDive(false);require(!x::dues[0].state,"chase_no_landing_no_extra_damage");
    x::OnChaseCue(x::AirSlash);x::PutStrike({15,1780,200,0,0,0,1},1267208);x::OnChaseCue(x::AirLand);
    require(x::dues[0].state==1&&x::dues[0].amount==200&&x::dues[0].at==1780,"chase_land_releases_once");
    x::Forget();x::gated=true;
    alignas(16) U8 hit[0x400]{};const UP h=reinterpret_cast<UP>(hit);
    auto tag=[&](U32 n){*reinterpret_cast<U32*>(hit+0x124+4*(n/32))|=1u<<(n%32);};
    tag(122);tag(102);
    for(int part:{0,1}){
        if(part){tag(127);tag(130);}
        const U32 first=part?1267300u:1267160u;
        for(U32 flipRow=first;flipRow<first+(part?22u:3u);++flipRow)for(int kind:{1,2,12}){
            hit[0x122]=U8(kind);
            require(x::Tag(h,102)&&!x::Tag(h,100)&&!x::Counts(h,flipRow,16)&&!x::WaveAtk(flipRow)&&!x::FlipBlade(flipRow),"jump_only_no_strike");
        }
    }
    puts("WY_FLIP_ECHO_PASS|zero_cues_shots_strikes|all_ranks|6_clips|25_rows");
    hit[0x122]=1;tag(122);tag(100);tag(102);tag(127);tag(130);
    require(x::Counts(h,1267208,16)&&x::Counts(h,1267200,3)&&x::Counts(h,8974278,16)&&!x::Counts(h,87200001,3),"chase_no_art_already_echoed_blades");
    for(U32 a=209836696;a<=209836761;++a)require(!x::Counts(h,a,16),"chase_no_recursion");
    tag(112);x::MarkShot(600000603,x::Now());require(!x::Counts(h,303400002,16)&&!x::Counts(h,8974360,16)&&!x::Counts(h,1267061,16),"chase_lightning_and_wave_once");
    require(!x::RepeatedShot(9799520,1050),"chase_old_flame_when_not_refired");x::MarkShot(300000999,1000);
    require(!x::RepeatedShot(9799530,1150)&&x::RepeatedShot(9799520,2600),"chase_distinct_flame");
    x::MarkShot(700310775,1000);
    require(x::RepeatedShot(9799531,4250)&&!x::RepeatedShot(9799520,4250),"chase_last_v310_child");
    require(x::LookFor(600301028)==8974250u&&x::LookFor(602301032)==8974259u&&!x::LookFor(600301021),"chase_presentation_not_attack");
    for(U32 a:{9799520u,9799530u,9799531u})require(x::RepeatedShot(a,1350)&&!x::RepeatedShot(a,5501),"chase_fire_once");
    require(!x::Allowed(1,true)&&!x::Allowed(2,true)&&!x::Allowed(66,true)&&x::Allowed(129,true),"chase_no_free_buff");
    x::Forget();x::localRank=originalRank;x::gated=oldGate;
    printf("ECHO_CHASE_PASS|clips=9|hands=4|ranks=1..4|shots=%zu|chain|cut|long_fall|flames|peer|one_hit\n",std::size(x::kChaseShots));
}
