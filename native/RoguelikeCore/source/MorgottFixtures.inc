{
 namespace mo=relic_sys::morgott;
 static_assert(re::FindRule(19531500)->item==mo::Card&&re::FindRule(19531500)->originalFlag==0);
 require(std::binary_search(std::begin(training_catalog::kAbilities),std::end(training_catalog::kAbilities),mo::Card),"omen_training");
 require(ability_roots::Slot(mo::Card)<ability_roots::slots&&ability_roots::Slot(mo::Card)!=ability_roots::Slot(8975106),"omen_root");
 resolve_observer_policy::Evidence ev{};
 ev.before={peer,10,d,150,150,true,true};ev.after=ev.before;
 ev.ownerBefore=ev.ownerAfter={p,11,p,11,true};
 ev.attacker=p;ev.hitData=1;ev.attack=90000;ev.domain=1;ev.hitReadable=ev.returnedNormally=true;
 require(!mo::Contact(ev,0)&&mo::Contact(ev,90),"omen_delayed");
 ev.after.hp=0;require(mo::Contact(ev,0),"omen_kill");
 ev.attacker=peer;require(!mo::Contact(ev,90),"omen_peer");ev.attacker=p;
 ev.sourceFlags=5;require(!mo::Contact(ev,90),"omen_dot");ev.sourceFlags=0;
 ev.domain=0;require(!mo::Contact(ev,90),"omen_other_table");ev.domain=1;
 for(U32 j=0;j<4;++j){
    ev.attack=mo::Card+j;require(!mo::Contact(ev,90),"omen_no_loop");
    const int omenSavedLevel=Read<int>(d+0x68);
    for(int lv:{1,15,30}){
        *reinterpret_cast<int*>(d+0x68)=lv;
        require(ut_burst::Find(1,ev.attack,d,p).permille==U32(lv==1?1000:lv==15?1980:2520),"omen_levels");
    }
    *reinterpret_cast<int*>(d+0x68)=omenSavedLevel;
 }
 mo::Tags tags{};require(tags.Pick()==mo::Invalid,"omen_empty");
 tags.Add(130);require(tags.Pick()==mo::Light,"omen_blade");
 tags.Add(100);require(tags.Pick()==mo::Heavy,"omen_charged");
 tags.Add(111);require(tags.Pick()==mo::Weapon,"omen_ash");
 tags.Add(112);tags.Add(122);require(tags.Pick()==mo::Skill,"omen_katana");
 tags={};tags.Add(105);require(tags.Pick()==mo::Light,"omen_arrow");
 tags.Add(103);require(tags.Pick()==mo::Counter,"omen_counter");
 {   // The move decides: native tags on every step, roll, jump and running attack; skills and arts stay themselves.
    const struct {U8 tag;mo::Kind want;} moves[]={{102,mo::Jump},{127,mo::Dash},{128,mo::Evade},{129,mo::Evade},{146,mo::Evade},{126,mo::Dash},{124,mo::Light},{125,mo::Light},{119,mo::Light}};
    for(const auto& m:moves){
       mo::Tags t{};t.Add(130);t.Add(m.tag);require(t.Pick()==m.want,"omen_move");
       t.Add(112);require(t.Pick()==mo::Weapon,"omen_move_skill");
    }
    mo::Tags mist{};mist.Add(126);require(mist.Pick()==mo::Invalid,"omen_mist_no_melee");
    mo::Tags leap{};leap.Add(130);leap.Add(102);leap.Add(100);require(leap.Pick()==mo::Jump,"omen_jump_heavy");
    require(std::is_sorted(std::begin(mo::HeavyIds),std::end(mo::HeavyIds))&&std::is_sorted(std::begin(mo::LightIds),std::end(mo::LightIds)),"omen_heavy_sorted");
    require(mo::HeavyJudge(90630)&&!mo::HeavyJudge(12003100),"omen_heavy_baked");
    mo::Cycle c{};mo::Cast at{{0,0,0,1},0,1};
    require(!c.Hit(mo::Light,1000,at)&&c.Hit(mo::Jump,1100,at)&&c.Hit(mo::Evade,1200,at)&&!c.Hit(mo::Evade,1300,at)&&c.Hit(mo::Dash,1400,at),"omen_moves_call");
 }
 tags.Add(123);require(tags.Pick()==mo::Art,"omen_single_shot");
 tags={};tags.spell=true;require(tags.Pick()==mo::Spell,"omen_spell");
 require(!mo::HeavyJudge(200000)&&!mo::HeavyJudge(200020)&&mo::HeavyJudge(200100)&&mo::HeavyJudge(200305)&&
    mo::HeavyJudge(960325)&&!mo::HeavyJudge(960350)&&mo::HeavyJudge(960365)&&!mo::HeavyJudge(960380)&&
    !mo::HeavyJudge(5050811)&&mo::HeavyJudge(20500105)&&!mo::HeavyJudge(20500020),"omen_heavy_judges");
 mo::Draw picker{};picker.random.s=572919u;
 mo::Cycle gate{};mo::Cast cast{{0,0,0,1},0,1};mo::Batch batch{};
 require(!gate.Hit(mo::Light,1000,cast)&&!gate.Hit(mo::Light,1100,cast),"omen_first_and_same_class");
 // Light > heavy > light calls three weapons back to back. Then every weapon waits its own 6 s.
 for(U32 j=0;j<6;++j){
    const mo::Time t=(j<3?2000:8000)+100*(j%3);
    require(gate.Hit(j%2?mo::Light:mo::Heavy,t,cast)&&cast.slot==j&&!cast.rain,"omen_turn");
    picker.Plan(cast);batch.Add(cast,t);
    require(!gate.Hit(j%2?mo::Light:mo::Heavy,t+1,cast),"omen_same_class");
    if(j==2)require(!gate.Hit(mo::Light,2300,cast)&&!gate.Hit(mo::Heavy,5000,cast)&&!gate.Hit(mo::Art,7999,cast),"omen_weapons_cooling");
    if(j==3)require(!gate.Hit(mo::Heavy,8099,cast)&&!gate.Hit(mo::Spell,8099,cast),"omen_own_cooldown");
 }
 require(!gate.Hit(mo::Spell,13999,cast)&&!gate.Hit(mo::Spell,14000,cast)&&gate.Hit(mo::Skill,14000,cast)&&cast.slot==0,"omen_wrap");
 require(!gate.Hit(mo::Invalid,30000,cast)&&gate.Hit(mo::Art,30001,cast)&&cast.slot==1,"omen_invalid_keeps_class");
 {   // Two classes alone must be able to finish a rain inside its window.
    mo::Cycle pair{};U32 weapons=0;mo::Time first=0,third=0;
    for(U32 i=0;i<12;++i)if(pair.Hit(i%2?mo::Heavy:mo::Light,1000+400*i,cast)){if(!weapons++)first=1000+400*i;if(weapons==3)third=1000+400*i;}
    require(weapons==3&&third-first==800,"omen_two_classes_three_weapons");
 }
 mo::Cycle rain{};
 require(!rain.Land(0,1000)&&!rain.Land(1,3000)&&rain.Land(2,7000),"omen_rain_three_in_6s");
 require(!rain.Land(0,8000)&&!rain.Land(1,9000)&&!rain.Land(2,18999),"omen_rain_cd_not_counted");
 require(!rain.Land(0,19000)&&!rain.Land(1,20000)&&rain.Land(2,21000),"omen_rain_after_cd");
 rain={};require(!rain.Land(0,1000)&&!rain.Land(1,3000)&&!rain.Land(2,7001),"omen_rain_expired");
 require(!rain.Land(0,9001)&&rain.Land(1,10000)&&!rain.Land(3,10001),"omen_rain_sliding");
 mo::Cast storm{{0,0,0,1},0,1,2,true};picker.Plan(storm);batch.Add(storm,11000);
 require(batch.n==mo::Batch::Room&&batch.jobs[5].kind!=3&&batch.jobs[6].kind==3&&batch.jobs[mo::Batch::Room-1].kind==3,"omen_rain_alone");
 {mo::Batch full=batch;full.Add(storm,11000);full.Add(cast,11000);require(full.n==mo::Batch::Room,"omen_batch_full");}
 unsigned gathers=0;
 for(auto j:batch.jobs){
    U32 sounds=0,hits=0;
    for(unsigned dt=0;dt<1000;++dt){
        j.Advance(j.start+dt,true,[](U32){},[&](U32 id){
            ++sounds;gathers+=id==11;
            if(id==12||(id>=2&&id<=4))require(dt==(mo::Windup[j.kind]*1000+59)/60-100,"omen_release_output");
            if((id>=5&&id<=9)||id>=13)require(dt==(mo::ImpactFrames[j.kind]*1000+59)/60-100,"omen_contact_output");
        },[&](U32){require(dt==(mo::ImpactFrames[j.kind]*1000+59)/60,"omen_preserve_contact");++hits;});
    }
    require(hits==U32(j.tail!=1)&&(j.tail?sounds==j.tail-1:sounds>=2),"omen_voice_and_hit");
 }
 require(gathers==1,"omen_one_gather_voice");
 printf("MORGOTT_V10_PASS|audio_front=100|damage_time_preserved\n");
 for(int user=0;user<6;++user)for(auto j:batch.jobs){
    const U32 offset=U32(((j.start-1000)*60+500)/1000);
    const U32 frame=offset+mo::ImpactFrames[j.kind];
    const auto impact=1000+(offset*1000+30)/60+((frame-offset)*1000+59)/60;
    U32 played=0,hits=0,voices=0;
    auto step=[&](mo::Time t){j.Advance(t,!user,[&](U32 fx){constexpr U32 fxBoss[]={621300,621303,621302,41004013};require(fx==fxBoss[j.kind],"omen_peer_fx");++played;},
        [&](U32){++voices;},[&](U32 slot){require(slot==j.slot,"omen_slot");++hits;});};
    step(impact-1);require(!hits,"omen_early");
    step(impact);step(impact+1000);
    require(played==U32(!j.tail)&&(j.tail?voices==j.tail-1:voices>=2)&&hits==U32(!user&&j.tail!=1),"omen_single_strike");
    if(j.kind==2)require(std::fabs(j.at.x-.38f*j.z)<.00001f&&std::fabs(j.at.z+.38f*j.x)<.00001f,"omen_lance");
    if(j.kind==3)require(j.at.x*j.at.x+j.at.z*j.at.z<=5.85f,"omen_radius");
 }
 for(auto j:batch.jobs){   // a wave reuses the eight origins of the previous wave after they were taken
    float matrix[12]{};
    jiahao_spawn::OmenArm(p,j.slot,j.at,1000);
    require(!jiahao_spawn::OmenPlace(peer,j.slot,matrix,1010)&&jiahao_spawn::OmenPlace(p,j.slot,matrix,1010)&&
       matrix[3]==j.at.x&&matrix[11]==j.at.z&&!jiahao_spawn::OmenPlace(p,j.slot,matrix,1010),"omen_one_origin");
 }
 require(mo::SoundId(13,3,false,true)==30&&mo::SoundId(9,2,false,true)==19&&
    mo::SoundId(8,1,false,true)==18&&mo::SoundId(8,1,true,true)==28&&mo::SoundId(8,1,true,false)==8,"omen_peer_volume");
 for(int j=0;j<3;++j)require(mo::SoundId(5,0,true,false)==U32(5+j),"omen_knife_audio");
 mo::Msg msg{};msg.version=mo::Version;msg.h.seq=1;msg.dz=1;
 require(mo::Valid(msg),"omen_msg");msg.slot=6;require(!mo::Valid(msg),"omen_bad_slot");
 msg.slot=0;msg.rain=2;require(!mo::Valid(msg),"omen_bad_rain");
{
    // Compared with the final regulation readback by verify.py. Native bullet
    // contact owns the HP row. This fixture models it without applying it in Core.
    constexpr int attacks[][7]={{90,2,130,112,122,123,0},{115,4,130,112,122,123,0},{135,3,130,112,122,123,0},{10,0,130,112,122,123,0}};
    constexpr int bonuses[][2]={{130,110},{112,115},{122,125},{123,120}};
    constexpr int rainLinks[][3]={{8975315,631,5},{8975316,631,5},{8975317,631,5},{8975318,631,5},{8975319,631,5},{8975320,631,5},{8975321,631,5},{8975322,631,5}}; // 0.01 %
    constexpr int holy[]={90,115,135,10},poise[]={2,4,3,0};
    constexpr U32 windup[]={8,20,15,18},contact[]={26,36,32,23};
    for(U32 k=0;k<4;++k){
       require(attacks[k][0]==holy[k]&&attacks[k][1]==poise[k],"omen_v9_balance");
       for(const auto& buff:bonuses){
          int matches=0;
          for(int i=2;i<7;++i)if(attacks[k][i]==buff[0])++matches;
          require(matches==1&&holy[k]*buff[1]>holy[k]*100,"omen_v9_bonus_tag");
       }
       require(mo::Windup[k]==windup[k]&&mo::ImpactFrames[k]==contact[k],"omen_v9_time");
    }
    const auto hpTick=[](unsigned maximum,int correction,int rate){
       return (std::min(maximum,524287u)*std::uint64_t(rate)*unsigned(correction))/10000000u;
    };
    U32 owners=0,peersHit=0;int ticks[8]{};
    for(int user=0;user<6;++user)for(auto strike:batch.jobs){
       if(strike.kind!=3)continue;
       const int i=int(strike.slot)-6;
       const auto& row=rainLinks[i];
       require(row[0]==8975315+i&&row[1]==631&&row[2]==5,"omen_v9_native_631");
       for(U32 elapsed:{0u,383u,384u,385u,940u}){
          strike.Advance(strike.start+elapsed,user==0,[](U32){},[](U32){},[&](U32 slot){
             if(user){++peersHit;return;}
             ++owners;++ticks[i];
             require(slot==strike.slot&&elapsed==384,"omen_sword_frame");
             require(hpTick(500000,1000,row[2])==250&&hpTick(500000,875,row[2])==218&&
                     hpTick(1238099,1000,row[2])==262&&hpTick(1238099,750,row[2])==196,"omen_v9_party_cap");
          });
       }
    }
    require(owners==U32(mo::Fall+mo::Tail/3)&&!peersHit,"omen_v9_8_native_rows");
    for(int i=0;i<8;++i)require(ticks[i]==mo::Waves+(mo::Tail/3+7-i)/8,"omen_v9_one_contact");
    static_assert(sizeof(mo::Msg)<=relic_sys::peers::kRecvMax&&sizeof(mo::Msg)<1200);
    mo::Draw rngTest{};rngTest.random.s=1234567;
    unsigned sides[3][2]{};int minLate=99,maxLate=0;
    for(int trial=0;trial<10000;++trial){
       mo::Cast origin{{34.f,2.f,-15.f,1},.6f,.8f,U32(trial%6),true};
       const U32 k=origin.slot%3;
       rngTest.Plan(origin);
       ++sides[k][origin.plan.turn>=900?1:0];
       relic_sys::peers::Head head{};head.seq=U32(trial+1);
       const auto tx=mo::Encode(origin,{10,1,12,1},head,101);
       mo::Msg rx{};memcpy(&rx,&tx,sizeof rx);
       require(mo::Valid(rx),"omen_v9_msg_random");
       const auto recv=mo::Decode(rx,{11,1,12,1});
       mo::Batch mine{},theirs{};
       mine.Add(origin,2000);theirs.Add(recv,2025);
       require(mine.n==U32(mo::Blades)&&theirs.n==U32(mo::Blades),"omen_v9_batch");
       {
          mo::Cast arm=origin;arm.rain=false;mo::Batch weapon{};weapon.Add(arm,2000);
          const float dist=std::sqrt(fate_signals::Distance2(weapon.jobs[0].at,origin.foot));
          require(weapon.n==1&&mo::InBand(origin.plan.turn,k)&&std::fabs(dist-(k==2?.38f:0.f))<.0001f,"omen_v9_direction");
       }
       int nearN=0;mo::Time row13[8]{};
       for(int i=0;i<mo::Blades;++i){
          const auto& a=mine.jobs[i];const auto& b=theirs.jobs[i];
          // Same damage row in the next wave: the 0.2 s SpEffect has ended by then.
          if(i>=8&&i<mo::Fall)require(a.slot==mine.jobs[i-8].slot&&a.start>=mine.jobs[i-8].start+483&&a.wave==U32(i/8),"omen_v13_row_free");
          require(a.tail==(i<mo::Fall?0u:(i-mo::Fall)%3?1u:2u)&&a.tail==b.tail&&a.slot>=6&&a.slot<14,"omen_v13_tail");
          if(a.tail!=1){auto& busy=row13[a.slot-6];require(a.start>=busy,"omen_v13_row_busy");busy=a.start+283;}
          require(a.start+25==b.start&&a.slot==b.slot&&a.kind==b.kind&&a.x==b.x&&a.z==b.z&&
             a.at.x==b.at.x&&a.at.y==b.at.y&&a.at.z==b.at.z,"omen_v9_same_layout");
          const float dist=std::sqrt(fate_signals::Distance2(a.at,origin.foot));
          const int j=i,frame=origin.plan.frame[j];
          require(a.x==origin.x&&a.z==origin.z&&a.start==3000+U32(((i<mo::Fall?i/8*30:0)+frame)*1000+30)/60&&a.gatherAt+25==b.gatherAt,"omen_v9_rain_basis");
          const auto& band=mo::Band[mo::BandOf(i)];
          nearN+=a.tail!=1&&dist<=1.1f;
          require(dist>=band[0]*.01f-.0001f&&dist<=band[1]*.01f+.0001f,"omen_v9_annulus");
          const int first13=i<mo::Fall?i%8*2:18+4*(i-mo::Fall);
          require(frame>=first13&&frame<=first13+1,"omen_v13_one_after_another");
          if(i<mo::Fall&&i%8==7){minLate=std::min(minLate,frame);maxLate=std::max(maxLate,frame);}
       }
       require(nearN==3*mo::Waves+12,"omen_v9_rain_ends");
       if(!trial){
          auto bad=rx;bad.frame[mo::Fall-1]=16;require(!mo::Valid(bad),"omen_v9_bad_end");
          bad=rx;bad.frame[mo::Blades-1]=160;require(!mo::Valid(bad),"omen_v13_bad_tail");
          bad=rx;std::swap(bad.xCm[8],bad.xCm[9]);std::swap(bad.zCm[8],bad.zCm[9]);require(!mo::Valid(bad),"omen_v13_tail_order");
          bad=rx;bad.frame[0]=1;require(!mo::Valid(bad),"omen_v13_first_blade");
          bad=rx;std::swap(bad.xCm[1],bad.xCm[3]);std::swap(bad.zCm[1],bad.zCm[3]);require(!mo::Valid(bad),"omen_v13_ring_order");
          bad=rx;bad.turn=800;require(!mo::Valid(bad),"omen_v9_bad_angle");
          bad=rx;bad.xCm[1]=32767;require(!mo::Valid(bad),"omen_v9_bad_position");
          bad=rx;--bad.version;require(!mo::Valid(bad),"omen_v9_drop_old");
          mo::Batch one{};one.Add(origin,2000);one.n=1;
          require(mo::Upcoming(one,13,3283)&&!mo::Upcoming(one,13,3282)&&mo::Upcoming(one,13,3383)&&!mo::Upcoming(one,13,3384),"omen_v9_lookahead");
       }
    }
    require(minLate==14&&maxLate==15,"omen_v9_rain_range");
    for(auto& kind:sides)require(kind[0]>1400&&kind[1]>1400,"omen_v9_both_sides");
    printf("MORGOTT_V9_PASS|10000_layouts|3+5+36|r<=2.41|identical_peer|8x631|cap524287|tags=130,112,122,123|2,4,3,1\n");
 }
 {
    namespace js=jiahao_spawn;
    for(U32 k=0;k<7;++k){
       U32 slots11[12]{};
       for(U32 j=0;j<12;++j){
          const auto fx11=js::ArmLight(p,k,{float(j),7,2,1},0,1,-.5f,1200);
          require(fx11>=8975400+12*k&&fx11<8975412+12*k,"omen11_bank");
          slots11[j]=fx11;
       }
       for(U32 j=0;j<12;++j){
          float mt[12]{};
          require(!js::PlaceLight(peer,slots11[j],mt,1210)&&js::PlaceLight(p,slots11[j],mt,1210)&&
             mt[3]==float(j)&&mt[7]==7&&mt[11]==2&&std::fabs(mt[6]-std::sin(-.5f))<.00001f&&!js::PlaceLight(p,slots11[j],mt,1210),"omen11_owner_once");
       }
    }
    mo::Strike hammer11{{0,0,0,1},0,1,0,1,1};
    const auto pose11=mo::Swing(hammer11,36);
    const auto head11=relic_sys::hawk::Add(pose11.pos,pose11.Rotate({-.775f,0,.0286f,0}));
    require(std::fabs(head11.x)<.01f&&std::fabs(head11.z)<.01f&&std::fabs(head11.y-.36f)<.01f,"omen11_hammer");
    printf("MORGOTT_V11_PASS|c2130|84_visual_origins|contact35|native_peer_fx\n");
 }
{
    mo::Draw picker12{};picker12.random.s=12003023u;
    mo::Cast group12{{0,0,0,1},.6f,.8f,2,true};
    for(int round12=0;round12<10000;++round12){
       picker12.Plan(group12);const auto& plan12=group12.plan;
       float phi12[mo::Fall]{};
       mo::Time lastGather12=0,firstDrop12=~mo::Time(0),waveDrop12[mo::Waves]{},waveLast12[mo::Waves]{};
       for(int k12=0;k12<mo::Fall;++k12){
          const auto j12=mo::Build(group12,k12,5000);const int w12=k12/8;
          phi12[k12]=std::atan2(float(plan12.x[k12]),float(plan12.z[k12]));
          const auto wind12=j12.start+300;
          if(!(k12%8))waveDrop12[w12]=wind12;waveLast12[w12]=std::max(waveLast12[w12],wind12);
          if(!w12)lastGather12=std::max(lastGather12,j12.gatherAt);
          firstDrop12=std::min(firstDrop12,wind12);
          require(j12.gatherAt==5000u+500u*w12+(U32(k12%8)*1000+15)/30&&j12.gatherAt+300<wind12,"rain_whole_formation");
          const auto hi12=mo::SwordPose(j12,mo::HoverHeight);
          const auto at12=mo::Aim(j12);
          require(hi12.pos.x==j12.at.x&&hi12.pos.z==j12.at.z&&at12.pos.x==j12.at.x&&at12.pos.z==j12.at.z&&
                  at12.pos.y==j12.at.y&&std::sin(at12.pitch)<-.99999f,"rain_one_ground_point");
          require(std::fabs((hi12.pos.y-mo::DropSpeed*float(mo::DropFrames)/60.f)-(j12.at.y+mo::GripHeight))<.00001f&&
                  std::fabs(mo::DropSpeed-32.0328f)<.0001f&&mo::Lift(j12.slot)>=0&&mo::Lift(j12.slot)<=.1065f,"rain_flight_endpoint");
          for(int prev12=0;prev12<k12;++prev12){
             const int dx12=plan12.x[prev12]-plan12.x[k12],dz12=plan12.z[prev12]-plan12.z[k12];
             require(k12/8-prev12/8>1||dx12*dx12+dz12*dz12>=(k12/8==prev12/8?88*88:21*21),"rain_separate_swords");
          }
       }
       require(lastGather12==5233&&firstDrop12==6300,"rain_all_held_before_release");
       // A wave ends before the next one starts; the three inner blades are 0.1 s apart.
       for(int w12=0;w12<mo::Waves;++w12){
          require(waveDrop12[w12]==6300u+500u*w12&&waveLast12[w12]<=6550u+500u*w12,"rain_waves");
          constexpr int outer12[]={1,2,4,5,7};
          for(int r12=0;r12<5;++r12){
             const float spacing12=relic_sys::hawk::Short(phi12[8*w12+outer12[(r12+1)%5]]-phi12[8*w12+outer12[r12]]);
             require(spacing12>1.07f&&spacing12<1.445f,"rain_five_spokes");
          }
       }
    }
    for(int user12=0;user12<6;++user12){
       mo::Batch wave12{};wave12.Add(group12,5000);
       unsigned shown12=0,dropped12=0,landed12=0,damage12=0,faded12=0,starts12=0;
       unsigned tail12=0,tailHurt12=0,hover12=0;
       for(auto& j12:wave12.jobs)if(j12.tail){
          const mo::Time hit12=j12.start+384;
          for(auto stamp12:{j12.start-1,j12.start,j12.start+83,j12.start+84,hit12-101,hit12-1,hit12,hit12+500}){
             const bool done12=j12.Advance(stamp12,user12==0,[&](U32){++hover12;},[](U32){},
                [&](U32 slot12){require(slot12==j12.slot&&stamp12==hit12,"rain_tail_damage");++tailHurt12;});
             mo::TailStart(j12,stamp12,[&](){require(stamp12==j12.start+84,"rain_tail_drop");++tail12;});
             require(done12==(stamp12>=hit12)&&(!done12||j12.lightPhase==4),"rain_tail_retired");
          }
       }
       require(!hover12&&tail12==U32(mo::Tail)&&tailHurt12==(user12?0u:12u),"rain_tail_owner_only");
       for(auto& j12:wave12.jobs)if(j12.kind==3&&!j12.tail){
          const mo::Time hit12=j12.start+384;
          const mo::Time marks12[]={j12.gatherAt-1,j12.gatherAt,j12.gatherAt+67,j12.start-1,j12.start,
            j12.start+299,j12.start+300,hit12-1,hit12,hit12+1,j12.start+1183,j12.start+1184,j12.start+1383,j12.start+1384,hit12+1300};
          for(auto stamp12:marks12){
             j12.Advance(stamp12,user12==0,[&](U32 id12){require(id12==41004013&&stamp12==j12.gatherAt,"rain_show");++starts12;},
                [](U32){},[&](U32 slot12){require(!user12&&slot12==j12.slot&&stamp12==hit12,"rain_damage_edge");++damage12;});
             mo::RainSteps(j12,stamp12,
                [&](){require(stamp12==j12.gatherAt,"rain_gather");++shown12;},
                [&](){require(stamp12==j12.start+300,"rain_release");++dropped12;},
                [&](){require(stamp12==hit12,"rain_land");++landed12;},
                [&](){require(stamp12==j12.start+1184,"rain_dissolve");++faded12;});
             if(stamp12==j12.start+1383)require(j12.lightPhase==5,"rain_still_in_ground");
             if(stamp12>=j12.start+1384)require(j12.lightPhase==4,"rain_retired");
          }
       }
       require(starts12==U32(mo::Fall)&&shown12==starts12&&dropped12==starts12&&landed12==starts12&&faded12==starts12&&damage12==(user12?0u:starts12),"rain_8_owner_only");
    }
    printf("MORGOTT_V12_PASS|10000_formations|5_spokes|%dx6|wave=500|gather=233|release=1300|hit=1384..%d|tail=%d|last=%d|hold=1000|size=0.38\n",mo::Fall,1634+500*(mo::Waves-1),mo::Tail,1384+(mo::TailFirst+mo::TailStep*(mo::Tail-1)+1)*1000/60);
 }
 printf("MORGOTT_PASS|6_kinds|switch_class|weapon_cd=6s|3_weapons_6s|12s|8+36|owner_only|84_impacts|no_loop|lv1,15,30\n");
}
