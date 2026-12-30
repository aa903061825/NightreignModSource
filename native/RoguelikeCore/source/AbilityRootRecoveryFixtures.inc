// Real production readers, recovery, flag hook and installed generation calls
// run in owned host memory. This never opens or runs the game.
namespace ability_roots_fixture {
inline std::array<U8,0x80> manager{},remoteManager{};
inline std::array<std::array<U8,0x80>,ability_roots::roots.size()> nodes{};
inline std::array<U8,0x180> health{};
inline std::array<UP,2> registry{};
inline std::array<U32,162> saved{};
inline unsigned applies{};
inline UP owner{};
inline void ClearLive(){manager.fill(0);*reinterpret_cast<UP*>(manager.data()+0x10)=owner;nodes={};}
inline void PutLive(U32 id,U32 flags=4){
 const int index=ability_roots::Index(id);if(index<0)std::abort();
 auto& n=nodes[static_cast<unsigned>(index)];const UP address=reinterpret_cast<UP>(n.data());
 const bool linked=*reinterpret_cast<U32*>(n.data()+8)==id;
 if(!linked){*reinterpret_cast<UP*>(n.data()+0x38)=Read<UP>(reinterpret_cast<UP>(manager.data())+8);*reinterpret_cast<UP*>(manager.data()+8)=address;}
 *reinterpret_cast<U32*>(n.data()+8)=id;*reinterpret_cast<U32*>(n.data()+0x68)=flags;
}
// Local-only test endpoint: append one active entry for the real training request path.
inline UP __fastcall TrainingApply(void* who,int effect,bool){
 const U32 id=static_cast<U32>(effect),rank=repeat_choice::BloodRank(id);
  if((id==8972260u||id==8972270u||id==8975300u||id==8974400u||id==8974300u||id==8974000u||id==8974001u||id==8974002u||id==8974003u||id==8974004u||id==8974005u||id==8974006u||id==8974007u||id==8974008u||id==8974009u||id==8974010u||id==8974011u||id==8974012u||id==8974014u||id==8974029u||id==8974030u||id==8974031u||id==8974032u||id==8974033u||id==8974034u||id==8974035u||id==8974036u||id==8974037u||id==8974038u||id==8974039u||id==8974102u||id==8974130u||id==8974240u||id==8975100u||id==8975102u||id==8975106u||id==8975107u||id==8975700u||id==8972170u||id==8972160u) && reinterpret_cast<UP>(who)==owner){
  auto& n=nodes[0];*reinterpret_cast<U32*>(n.data()+8)=id;
  *reinterpret_cast<U32*>(n.data()+0x68)=4;
  *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(n.data());++applies;return id;
 }
 if(reinterpret_cast<UP>(who)!=owner||!rank||rank>nodes.size())std::abort();
 auto& n=nodes[rank-1u];
 *reinterpret_cast<U32*>(n.data()+8)=id;
 *reinterpret_cast<U32*>(n.data()+0x68)=4u;
 *reinterpret_cast<UP*>(n.data()+0x38)=Read<UP>(reinterpret_cast<UP>(manager.data())+8);
 *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(n.data());
 ++applies;return id;
}
// one more active entry whatever the id (8976020 is no recovered root)
inline UP __fastcall FateApply(void* who,int effect,bool){
 if(reinterpret_cast<UP>(who)!=owner||applies>=nodes.size())std::abort();
 auto& n=nodes[applies++];*reinterpret_cast<U32*>(n.data()+8)=static_cast<U32>(effect);*reinterpret_cast<U32*>(n.data()+0x68)=4u;
 *reinterpret_cast<UP*>(n.data()+0x38)=Read<UP>(reinterpret_cast<UP>(manager.data())+8);*reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(n.data());
 return static_cast<UP>(effect);
}
inline UP __fastcall Apply(void* who,int effect,bool){
 if(reinterpret_cast<UP>(who)!=owner)std::abort();++applies;PutLive(static_cast<U32>(effect));return static_cast<UP>(effect);
}
}
template<class Require>void AbilityRootRecoveryFixtures(Require& require,UP d,UP p){
 using namespace ability_roots_fixture;
 const auto savedRecovery=ability_roots::recovery;const auto oldFlag=reward_eligibility::originalFlag;
 const auto priorRecipient=reward_eligibility::recipient;const U32 priorLot=reward_eligibility::generationLot;
 const auto beforePlayer=fixture::player,beforeData=fixture::data,beforeRemote=fixture::remote;
 owner=p;
 *reinterpret_cast<UP*>(p+8)=0xFFFFFFFF10C00000ULL;
 *reinterpret_cast<UP*>(p+0x190)=reinterpret_cast<UP>(manager.data());
 *reinterpret_cast<UP*>(p+0x5A0)=d;
 *reinterpret_cast<UP*>(p+0x1B8)=reinterpret_cast<UP>(registry.data());
 registry[0]=reinterpret_cast<UP>(health.data());
 *reinterpret_cast<UP*>(health.data()+8)=p;
 *reinterpret_cast<int*>(health.data()+0x140)=1000;*reinterpret_cast<int*>(health.data()+0x144)=1000;
 *reinterpret_cast<UP*>(d+0x700)=reinterpret_cast<UP>(saved.data());
 const UP peer=reinterpret_cast<UP>(fixture::remote.data());
 *reinterpret_cast<UP*>(peer+0x190)=reinterpret_cast<UP>(remoteManager.data());
 *reinterpret_cast<UP*>(remoteManager.data()+0x10)=peer;
 // Execute the exact native ID-only reader, rather than a fixture ownership map.
 DWORD readerProtection{};
 require(VirtualProtect(reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.size(),PAGE_EXECUTE_READWRITE,&readerProtection)!=FALSE,"owned_native_reader_page_executable");
 memcpy(reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.data(),selection_abi::hasEffectBytes.size());
 FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(imageBase+selection_abi::hasEffectRva),selection_abi::hasEffectBytes.size());
 {
  using namespace training_ground;
  const auto priorTraining=st;const bool dirty=listChanged;
  const auto priorView=published;
  st={};ClearLive();applies=0;
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::TrainingApply));
  {
   namespace hs = relic_sys::hp_skill;
   namespace re = reward_eligibility;
   constexpr U32 id=8972260u;
   static_assert(re::FindRule(19530086u)->item==id && re::FindRule(19530086u)->ownedEffect==id &&
                 re::FindRule(19530086u)->originalFlag==0 && re::rules.size()==74);
   const auto savedPending=re::pending_rewards::state;
   const auto savedWho=re::recipient;
   const auto savedHero=Read<U8>(d+0xC7);
   const bool loadedBefore=keep::loaded;
   const auto savedHealth=health;
   hs::Row shared{};
   *reinterpret_cast<U32*>(shared.bytes+hs::Text)=id;
   for(auto at:hs::Rates)*reinterpret_cast<float*>(shared.bytes+at)=1.f;
   shared.bytes[999]=0x72;
   const UP src=reinterpret_cast<UP>(&shared);
   re::recipient=p;
   re::pending_rewards::state={};
   for(U8 h=0;h<=11;++h){
    *reinterpret_cast<U8*>(d+0xC7)=h;
    const bool expected=h==1||h==2||h==3||h==5||h==7||h==8||h==9;
    for(U32 j:{0u})require(RewardEligibilityFlagHook(nullptr,19531102u+j)==U32(h==re::heroAClass[j]),"hero_a_recipient");
    if(h>=1&&h<=10)require(RewardEligibilityFlagHook(nullptr,re::morgottFlag)==1u,"omen_all_classes");
    require(RewardEligibilityFlagHook(nullptr,re::hawkFlag)==U32(h>=1&&h<=10),"hawk_all_classes");
    require(RewardEligibilityFlagHook(nullptr,re::hpSkillFlag)==U32(expected),"hp_skill_recipient_class");
   }
   *reinterpret_cast<U8*>(d+0xC7)=1;
   re::pending_rewards::state.active=true;re::pending_rewards::state.count=1;
   re::pending_rewards::state.goods[0]=id;
   require(!RewardEligibilityFlagHook(nullptr,re::hpSkillFlag),"hp_skill_pending");
   re::pending_rewards::state={};
   st.player=p;st.data=d;st.map=lottery::kHubMap;keep::loaded=true;
   static_assert(re::FindRule(19530087u)->item==8972270u && re::FindRule(19530087u)->originalFlag==0);
   require(GiveHubHawk(p,d)==1&&GiveHubHawk(p,d)==1&&st.hubHawk&&st.effectN==1&&applies==1,"hawk_hub");
   require(!RewardEligibilityFlagHook(nullptr,re::hawkFlag),"hawk_owned");
   st.hubHawk=false;st.effectN=0;ClearLive();applies=0;
   {
    namespace h=relic_sys::hawk;
    resolve_observer_policy::Evidence e{};
    e.before={peer,10,d,150,150,true,true};e.after=e.before;
    e.ownerBefore=e.ownerAfter={p,11,p,11,true};
    e.attacker=p;e.hitData=1;e.attack=600000016;e.domain=1;e.hitReadable=e.returnedNormally=true;
    require(!h::Contact(e,0)&&h::Contact(e,60),"hawk_delayed_hp");
    e.after.hp=0;require(h::Contact(e,150),"hawk_kill");
    e.attacker=peer;require(!h::Contact(e,150),"hawk_nonowner");e.attacker=p;
    e.attack=0;require(!h::Contact(e,150),"hawk_no_attack");
    e.attack=600000016;e.sourceFlags=5;require(!h::Contact(e,150),"hawk_status");
    const int priorLevel=Read<int>(d+0x68);
    for(int lvl:{1,15,30}){
        *reinterpret_cast<int*>(d+0x68)=lvl;
        require(ut_burst::Find(1,h::Card,d,p).permille==ut_burst::Find(1,8972180,d,p).permille &&
                ut_burst::Find(1,h::Card,d,p).permille==ut_burst::LevelPermille(lvl),"hawk_level");
    }
    *reinterpret_cast<int*>(d+0x68)=priorLevel;
    h::Gate g{};h::Snap target{{0,0,-6,1},{0,0,0,1},1.8f,.4f,0,true};
    require(!g.Hit(p,1,1000,500,1,true,target),"hawk_without_skill");
    g.Cast(p,1,1000);
    for(U32 bad:{0u,600000000u,600000005u,600000010u,600000030u,600000035u,h::Card,8975300u,8975301u,8975302u,8975303u})
        require(!g.Hit(p,1,1000,bad,1,true,target),"hawk_self");
    require(!g.Hit(p,1,1000,1,0,true,target)&&!g.Hit(p,1,1000,1,1,false,target),"hawk_dot");
    require(g.Hit(p,1,1000,600000016,1,true,target)&&!g.Hit(p,1,1000,500,1,true,target),"hawk_use");
    g.queued=false;require(!g.Hit(p,1,1001,500,1,true,target),"hawk_one_per_skill");
    g.Cast(p,1,1002);require(!g.Hit(p,1,1003,500,1,true,target)&&!g.Hit(p,1,3999,500,1,true,target)&&g.Hit(p,1,4000,500,1,true,target),"hawk_cooldown");
    g.queued=false;g.Cast(p,1,7100);g.Cast(p,1,8400);
    require(g.until==13400&&g.Hit(p,1,13399,500,1,true,target),"hawk_refresh");
    require(g.aim.at.y>.8f&&g.aim.at.y<.9f&&g.aim.floor>.119f&&g.aim.floor<.121f,"hawk_aim");
    g.queued=false;g.Cast(p,1,16400);
    require(!g.Hit(peer,1,20400,500,1,true,target)&&!g.Hit(p,1,21400,500,1,true,target),"hawk_expired_or_peer");
    target.height=8.f;target.radius=1.5f;target.p.z=-20;
    const h::Dive high=h::Aim(target);
    require(high.at.y>3.f&&high.at.z<0&&high.dz==1.f,"hawk_high");
    float m[12]{};
    jiahao_spawn::HawkArm(p,high.at,9000);
    require(!jiahao_spawn::HawkPlace(peer,m,9000)&&jiahao_spawn::HawkPlace(p,m,9010)&&m[7]==high.at.y&&!jiahao_spawn::HawkPlace(p,m,9020),"hawk_position");
    require(h::Rate(1.f,true,false)==1.25f&&h::Rate(1.f,false,true)==1.08f&&std::fabs(h::Rate(1.f,true,true)-1.35f)<.0001f,"hawk_multiply");
    h::fastActor[0].store(p);require(h::Speed(p)&&!h::Speed(peer),"hawk_local_speed");h::fastActor[0].store(0);
    h::Follow escort{};h::Point origin{0,0,0,1};escort.Begin(origin,0);
    require(escort.pose.pos.z<0 && std::cos(escort.pose.yaw)<-.99f,"hawk_game_forward");
    for(int j=0;j<=300;j++){
        origin.z=std::min(j,120)*.1f;
        const float ang=j<100?0.f:std::min(3.f,float(j-100)*.031f);
        escort.Step(origin,ang,float(j)/60.f,1.f/60.f);
        const auto rel=h::Turn(h::Diff(escort.pose.pos,origin),-ang);
        require(rel.x>=1.399f&&rel.y>=1.869f&&rel.z>=-.631f&&h::Norm(rel)<4.f,"hawk_shoulder");
    }
    origin={0,0,0,1};
    for(int count=1;count<=6;++count)for(unsigned distance:{2u,8u,20u})for(bool late:{false,true}){
        int startN=0,joinN=0,gustN=0,stopN=0,hitN=0;
        for(int i=0;i<count;++i){
            h::Flight f{};f.mine=i==0;f.born=1000;f.follow.Begin(origin,0);
            f.Launch(0,4600,origin,0,{{0,.846f,float(distance),1},0,1,.12f},false);
            const auto land=4600u+(distance==2?550u:distance==8?750u:950u);
            require(f.path.strike==land&&h::Norm(h::Diff(f.path.At(f.path.join).pos,f.path.target.at))<.001f,"hawk_claw_seam");
            for(unsigned ms=4600;ms<land+1500;++ms){
                if(late&&ms>land-200&&ms<land+50)continue;
                f.Step(ms,[&](){++startN;},[&](){++joinN;},[&](){require(ms==(late?land+50:land-167),"hawk_gust_time");++gustN;},
                    [&](){require(i==0&&ms==(late?land+50:land),"hawk_claw_time");++hitN;},
                    [&](){require(ms==land+320,"hawk_wind_stop");++stopN;});
            }
        }
        require(startN==count&&joinN==count&&gustN==count&&stopN==count&&hitN==1,"hawk_one_damage");
    }
    for(unsigned ph=0;ph<8;++ph){
        h::Flight f{};f.mine=true;f.follow.Begin(origin,0);f.born=1000;
        f.Launch(0,6600+ph*100,origin,0,{},true);
        require(f.path.slot==h::TimeoutSlot[ph]&&h::Norm(h::Diff(f.path.At(f.path.join).pos,f.path.target.at))<.001f,"hawk_exit_phase");
        int changes=0,forbidden=0;
        for(unsigned ms=6600;ms<=9600;ms+=10)f.Step(ms,[&](){++changes;},[&](){++changes;},[&](){++forbidden;},[&](){++forbidden;},[&](){++forbidden;});
        require(changes==2&&!forbidden&&f.Finished(9600),"hawk_fade_only");
    }
    h::Follow turn{};turn.Begin(origin,0.f);
    for(unsigned j=0;j<320;j++){
        const float a=j<90?0.f:j<180?1.57f:3.141593f;
        origin=h::Add(origin,h::Turn({0,0,-.115f,0},a));turn.Step(origin,a,j/60.f,1.f/60.f);
        auto o=h::Turn(h::Diff(turn.pose.pos,origin),-a);
        require(o.x>1.39f&&o.y>1.86f&&std::fabs(o.z)<.631f,"hawk_live_side");
    }
    require(std::cos(turn.pose.yaw)>.93f,"hawk_live_forward");
{
      // Existing station and impact tests above still run. These additional
      // cases exercise the actual actor trajectory, including a reversal.
      h::Air bird{};h::Point body{0,0,0,1};bird.Begin(body,0);
      bool curve=false,flap=false,gliding=false,brake=false,idle=false;
      float bank=0.f;
      for(int i=0;i<504;++i){
        const float y=i<200?0.f:h::FrontYaw;
        if(i>=48&&i<286)body=h::Add(body,h::Turn({0,0,-.087f,0},y));
        const auto prior=bird.pose;
        bird.Step(body,y,1.f/60.f);
        require(h::Norm(h::Diff(prior.pos,bird.pose.pos))<.255f&&
          std::fabs(h::Short(prior.yaw-bird.pose.yaw))<.072f&&std::fabs(prior.bank-bird.pose.bank)<.045f,"hawk_bounded_turn");
        require(h::AirAction(U32(bird.mode))&&std::isfinite(bird.pose.pos.z),"hawk_visual_motion");
        flap|=bird.mode==h::Wing::Power;gliding|=bird.mode==h::Wing::Glide;
        brake|=bird.mode==h::Wing::Brake;idle|=bird.mode==h::Wing::Hover;
        if(i>=200&&i<286){bank=std::max(bank,std::fabs(bird.pose.bank));curve|=std::fabs(bird.velocity.x)>.45f;}
      }
      require(curve&&bank>.20f&&flap&&gliding&&brake&&idle,"hawk_flight_phases");
      const auto deenhBeforeShift=h::Diff(bird.pose.pos,bird.prior);bird.Translate({-32,0,-24,0});
      require(h::Norm(h::Diff(h::Diff(bird.pose.pos,bird.prior),deenhBeforeShift))<.001f,"hawk_rebase");
      for(int ph=0;ph<8;ph++){
        h::Route route{};const auto t0=6000u+100u*ph;
        route.Plan(t0,1000,bird.pose,bird.velocity,bird.prior,bird.pose.yaw,{},true);
        const auto last=route.At(route.join+1000);
        require(last.pos.y>bird.pose.pos.y+2.5f&&h::Horizontal(h::Diff(last.pos,bird.pose.pos))>3.f&&std::fabs(h::Short(last.yaw-bird.pose.yaw))>.68f,"hawk_departure");
      }
      {
        h::AirTrack tr{};
        const U32 hover=U32(h::Wing::Hover),power=U32(h::Wing::Power),grab=U32(h::Wing::Grab);
        require(h::Spirit==295000 && h::BirthTint==142102970,"hawk_native_spirit");
        require(tr.Needs(power,0,0)&&tr.Loop(power)&&tr.Loop(hover),"hawk_air_loop");
        tr.Started(power,0);
        require(tr.Needs(hover,power,310),"hawk_change_active_bank");
        tr.Started(hover,310);
        require(!tr.Needs(hover,0,327)&&!tr.Needs(hover,hover,3150),"hawk_hold_through_loop");
        require(tr.Needs(hover,0,3150)&&tr.Needs(grab,0,3150),"hawk_recover_lost_clip");
        require(!tr.Loop(grab)&&!tr.Loop(U32(h::Wing::Lift)),"hawk_claw_once");
        {   // A clip that never reads back restarts less and less often. The next clip starts at once again.
            h::AirTrack lost{};U32 starts=0;
            for(h::Time t=0;t<2000;t+=8)if(lost.Needs(hover,0,t)){lost.Started(hover,t);++starts;}
            require(starts>=3&&starts<=7&&lost.Needs(power,0,2000),"hawk_restart_backoff");
        }
        require(h::Outbound(h::Wing::Glide,false,3600,3600,4350)==h::Wing::Glide&&
            h::Outbound(h::Wing::Glide,false,3617,3600,4350)==h::Wing::Grab&&
            h::Outbound(h::Wing::Glide,false,4651,3600,4350)==h::Wing::Lift&&
            h::Outbound(h::Wing::Hover,true,5900,5000,5350)==h::Wing::Power,"hawk_fly_out");
        for(bool away:{true,false}){
          h::Route exit{};exit.timeout=away;exit.join=1000;exit.depart=500;
          exit.v1.y=away?2.65f:-1.55f;
          const h::Time edge=exit.join+(away?1280:1050);
          const float d0=exit.At(edge).pos.y-exit.At(edge-10).pos.y;
          const float d1=exit.At(edge+10).pos.y-exit.At(edge).pos.y;
          require(d0>0.f&&d1>0.f&&std::fabs(d1-d0)<.002f,"hawk_keep_climbing");
        }
        printf("HAWK_SPIRIT_PASS|nr295000|dual_bank|clip_loss|loop|strike|lift\n");
      }
      printf("HAWK_DEENH_PASS|native_c4210|flight|turn|bank|brake|rebase|climb\n");
    }
    printf("HAWK_V10_PASS|front=-z|travel|turn|side|ground\n");
    printf("HAWK_B_PASS|follow_A|speed=1.25|2/8/20=550/750/950|timeout=8|1..6|owner_only\n");
    {   //  hand wind: the waiting window has no bird; a timeout sends a bare Leave.
        h::Msg bare{};bare.rev=h::Revision;bare.h.seq=1;bare.event=U32(h::Event::Leave);
        require(h::Revision==0x48573135u&&h::Valid(bare),"hawk_leave_bare");
        bare.event=U32(h::Event::Dive);require(!h::Valid(bare),"hawk_dive_needs_pose");
        bare.event=U32(h::Event::Follow);require(!h::Valid(bare),"hawk_follow_needs_pose");
        bare.rev=0x48573134u;bare.event=U32(h::Event::Leave);require(!h::Valid(bare),"hawk_old_revision");
        h::Flight wait{};wait.mine=true;wait.born=1000;wait.follow.Begin({0,0,0,1},0);wait.Fly(0,1000,{0,0,0,1},0);wait.Fly(0,1400,{0,0,1.2f,1},0);
        require(!wait.bird.chr&&!wait.departed,"hawk_wait_no_flight");
        // Several birds: the wind slot is free again at once, the oldest bird gives way to a fourth.
        for(U32 n=1;n<=4;++n){
            h::fl[0]=h::Flight{};h::fl[0].owner=p;h::fl[0].mine=true;h::fl[0].departed=true;h::fl[0].path.depart=1000*n;
            h::Depart(0);
            require(!h::fl[0].owner&&!h::fl[0].departed,"hawk_hand_free");
        }
        U32 left=0,seenDepart=0;for(auto& s:h::sky[0])if(s.owner){++left;seenDepart|=1u<<(s.path.depart/1000);}
        require(left==3&&seenDepart==(1u<<2|1u<<3|1u<<4),"hawk_three_birds");
        h::Ground(0);for(auto& s:h::sky[0])require(!s.owner,"hawk_ground");
        const auto c0=h::Clock(),c1=h::Clock();require(c0>0&&c1>=c0&&c1-c0<1000,"hawk_motion_clock");
        require(h::Gale==8972275u,"hawk_gale_row");
    }
    printf("HAWK_HAND_PASS|gale=8972275|bird_parked_hidden|3_birds|leave_bare|rev=HW15|qpc\n");
    printf("HAWK_PASS|hub|kill|delayed_hp|level=1,15,30|all_heroes|one_shot|no_cooldown|owner|1..6|high|matrix\n");
   }
   #include "MorgottFixtures.inc"
   require(!re::FindRule(19531400u)&&!std::binary_search(std::begin(training_catalog::kAbilities),std::end(training_catalog::kAbilities),8975200u),"retired_blind_not_offered");
   #include "BlindSwordFixtures.inc"
   #include "EchoReleaseFixtures.inc"
   for(U32 j=0;j<15;++j){if(j==13)continue;
    const U32 general=8974000+j;
    require(GiveGeneral(p,d,general)==1&&GiveGeneral(p,d,general)==1&&st.hubGeneral==(1u<<j)&&st.effectN==1&&applies==(j?1u:2u),"general_hub");
    require(RewardEligibilityFlagHook(nullptr,19531000+j)==U32(j==0),"general_held");
    st.hubGeneral=st.effectN=0;ClearLive();applies=0;
   }
   relic_sys::general_v1::Test(require);
   require(relic_sys::jump_cards::Test(),"jump_cards_runtime");
   for(U32 j=0;j<11u;++j){
    if(!((re::jumpCard+j)-8974029u<11u)){require(!re::FindRule(re::jumpFlag+j)&&!re::once::IsUnique(re::jumpCard+j)&&!GiveGeneral(p,d,re::jumpCard+j),"jump_gap");continue;}
    const U32 card=re::jumpCard+j;*reinterpret_cast<U8*>(d+0xC7)=card==re::steleCard?5:card==re::duchessCard?4:1;const auto* rule=re::FindRule(re::jumpFlag+j);
    require(rule&&rule->item==card&&rule->ownedEffect==card&&!rule->originalFlag&&RewardEligibilityFlagHook(nullptr,re::jumpFlag+j)==1u,"jump_rule");
    require(GiveGeneral(p,d,card)==1&&GiveGeneral(p,d,card)==1&&st.hubJump==(1u<<j)&&!st.hubGeneral&&st.effectN==1&&applies==1,"jump_hub");
    require(!RewardEligibilityFlagHook(nullptr,re::jumpFlag+j)&&re::once::IsUnique(card)&&re::once::Unique(re::jumpFlag+j)==card,"jump_held");
    require(RewardEligibilityFlagHook(nullptr,19539904u)==U32(card!=re::gargoyleCard)&&RewardEligibilityFlagHook(nullptr,19531002u)==U32(card!=re::gargoyleCard),"gargoyle_closes_dodge_cards");
    st.hubJump=st.effectN=0;ClearLive();applies=0;
   }
   require(!re::FindRule(re::jumpFlag+11u)&&!re::once::IsUnique(re::jumpCard+11u)&&!re::FindRule(re::jumpFlag-1u),"jump_end");
   for(U8 h=0;h<=11;++h){*reinterpret_cast<U8*>(d+0xC7)=h;require(RewardEligibilityFlagHook(nullptr,re::steleFlag)==U32(h==5),"stele_raider_only");require(RewardEligibilityFlagHook(nullptr,re::duchessFlag)==U32(h==4),"duchess_only");}
   *reinterpret_cast<U8*>(d+0xC7)=4;constexpr U32 gargoyleFlag=re::jumpFlag+re::gargoyleCard-re::jumpCard;   //  女爵: 8974039 and 石像鬼的觉悟, whichever comes first
   for(const auto& [held,other]:{std::pair{re::gargoyleCard,re::duchessFlag},std::pair{re::duchessCard,gargoyleFlag}}){require(GiveGeneral(p,d,held)==1&&RewardEligibilityFlagHook(nullptr,other)==1u,"gargoyle_with_duchess");st.hubJump=st.effectN=0;ClearLive();applies=0;}
   *reinterpret_cast<U8*>(d+0xC7)=1;

   for(U32 j:{0u}){
    const auto* rule=re::FindRule(19531102u+j);const U32 card=8974102u+j;
    require(rule&&rule->item==card&&rule->ownedEffect==card&&!rule->originalFlag,"hero_a_rule");
    *reinterpret_cast<U8*>(d+0xC7)=re::heroAClass[j];
    require(GiveHubHeroA(p,d,card)==1&&GiveHubHeroA(p,d,card)==1&&st.hubHeroA==(1u<<j)&&st.effectN==1&&applies==1,"hero_a_hub");
    require(!RewardEligibilityFlagHook(nullptr,19531102u+j),"hero_a_owned");
    st.hubHeroA=0;st.effectN=0;ClearLive();applies=0;
   }
   *reinterpret_cast<U8*>(d+0xC7)=1;
   {const U32 card=re::goughCard;const auto* rule=re::FindRule(re::goughFlag);require(rule&&rule->item==card&&rule->ownedEffect==card&&!rule->originalFlag&&!re::FindRule(re::goughFlag+1),"gough_rule");
    require(GiveHubHeroA(p,d,card)==1&&GiveHubHeroA(p,d,card)==1&&st.hubGough==1&&!st.hubHeroA&&st.effectN==1&&applies==1,"gough_hub");
    require(!RewardEligibilityFlagHook(nullptr,re::goughFlag),"gough_owned");st.hubGough=0;st.effectN=0;ClearLive();applies=0;}
   {const U32 card=re::clawCard;const auto* rule=re::FindRule(re::clawFlag);require(rule&&rule->item==card&&rule->ownedEffect==card&&!rule->originalFlag&&!re::FindRule(re::clawFlag+1),"claw_rule");
    require(GiveHubHeroA(p,d,card)==1&&GiveHubHeroA(p,d,card)==1&&st.hubClaw==1&&!st.hubGough&&!st.hubHeroA&&st.effectN==1&&applies==1,"claw_hub");
    require(!RewardEligibilityFlagHook(nullptr,re::clawFlag),"claw_owned");st.hubClaw=0;st.effectN=0;ClearLive();applies=0;}
   require(relic_sys::hero_a::Test(),"hero_a_runtime");
   #include "PlayerHeroTests.inc"
   require(!RewardEligibilityFlagHook(nullptr,draw_sword::Flag),"draw_before_f6");
   require(GiveDrawSword(p,d)==1&&GiveDrawSword(p,d)==1&&applies==1&&st.hubSword&&st.effectN==1,"draw_hub");
   require(CountOn(p,8975700)==1&&Has(C::kAbilities,8975700u),"draw_training");
   st.hubSword=false;st.effectN=0;ClearLive();applies=0;
   printf("DRAW_SWORD_HUB_PASS|bypass|idempotent|catalog\n");
   const UP node=reinterpret_cast<UP>(nodes[0].data());
   *reinterpret_cast<UP*>(node)=src;
   require(GiveHubSkill(p,d)==1 && GiveHubSkill(p,d)==1 && applies==1 && st.effectN==1 && st.hubSkill,"hp_skill_hub_add_once");
   require(Read<float>(Read<UP>(node)+56)==1.25f,"hp_skill_immediate_hub");
   require(!RewardEligibilityFlagHook(nullptr,re::hpSkillFlag),"hp_skill_owned");
   require(PassiveChoiceHook(reinterpret_cast<void*>(p),int(id),false,nullptr)==0 && applies==1,"hp_skill_reject_delayed_pick");
   alignas(16) U8 buddy[0x600]{},otherHp[0x180]{},otherNode[0x80]{},otherMgr[0x80]{};
   const UP b=reinterpret_cast<UP>(buddy),bn=reinterpret_cast<UP>(otherNode),bm=reinterpret_cast<UP>(otherMgr);
   UP otherBattle=reinterpret_cast<UP>(otherHp);
   *reinterpret_cast<UP*>(b+0x190)=bm;*reinterpret_cast<UP*>(bm+0x10)=b;
   *reinterpret_cast<UP*>(bm+8)=bn;*reinterpret_cast<UP*>(bn)=src;
   *reinterpret_cast<UP*>(b+0x1B8)=reinterpret_cast<UP>(&otherBattle);
   *reinterpret_cast<UP*>(otherBattle+8)=b;*reinterpret_cast<int*>(otherBattle+0x144)=2200;
   *reinterpret_cast<U32*>(bn+8)=8972033u;
   hs::Frame(b);require(Read<UP>(bn)==src,"hp_skill_non_holder");
   *reinterpret_cast<U32*>(bn+8)=id;
   hs::Frame(b);require(Read<float>(Read<UP>(bn)+56)==1.55f,"hp_skill_peer_own_hp");
   const int hp[]={0,199,200,1000,2200,7833,20000,20200,1000000,1000,999,0};
   const int pct[]={0,0,5,25,55,195,500,505,25000,25,20,0};
   for(size_t j=0;j<std::size(hp);++j){
    *reinterpret_cast<int*>(health.data()+0x144)=hp[j];
    *reinterpret_cast<int*>(health.data()+0x140)=1;
    hs::Frame(p);
    const UP row=Read<UP>(node);
    require(row && Read<U8>(row+999)==0x72 && Read<U32>(row+hs::Text)==id,"hp_skill_keep_row");
    for(const auto at:hs::Rates){
     require(Read<float>(row+at)==float(100+pct[j])/100.f,"hp_skill_rate");
     require(Read<float>(src+at)==1.f && Read<float>(Read<UP>(bn)+at)==1.55f,"hp_skill_personal_only");
    }
    printf("HP_SKILL|hp=%d|pct=%d|x=%.2f|peer=1.55\n",hp[j],pct[j],double(Read<float>(row+56)));
   }
   // A fresh node with the same HP must get a snapshot, and a non-card must not.
   *reinterpret_cast<int*>(health.data()+0x144)=1000;
   *reinterpret_cast<UP*>(node)=src;hs::Frame(p);require(Read<float>(Read<UP>(node)+56)==1.25f,"hp_skill_restored_node");
   *reinterpret_cast<UP*>(node)=src;*reinterpret_cast<U32*>(node+8)=8972033u;
   hs::Frame(p);require(Read<UP>(node)==src,"hp_skill_removed");
   require(Has(C::kAbilities,id),"hp_skill_training_whitelist");
   ability_roots::Expedition(true);
   ability_roots::Acquired(p,id,0x40000000u|id,1,false);
   require(ability_roots::Selected(p,id)&&!ability_roots::Selected(peer,id),"hp_skill_local_acquired");
   ability_roots::Expedition(false);
   require(!ability_roots::Selected(p,id),"hp_skill_new_run");
   re::pending_rewards::state=savedPending;re::recipient=savedWho;
   *reinterpret_cast<U8*>(d+0xC7)=savedHero;
   keep::loaded=loadedBefore;health=savedHealth;
   st={};ClearLive();applies=0;
   printf("HP_SKILL_PASS|19530086->8972260|held|pending|classes=1235789|hub|two_holders|nonholder|regrant|run_reset\n");
  }

  Request add{};add.kind=KAbilityAdd;add.id=8972240u;
  for(U32 n=1;n<=6;++n){
   const auto level=(std::min)(5u,n);
   require(Run(d,p,add,1000u*n)==ROk,"training_blood_add");
   Publish(p,1000u*n);
   require(applies==level&&st.effectN==level&&recluse_latent::BloodLevel(p)==level&&recluse_latent::BloodLevel(peer)==0,"training_blood_personal_tier");
   require(published.heldN==1&&published.held[0][0]==8972240u&&published.held[0][1]==level,"training_blood_public_count");
   require(CountOn(p,repeat_choice::BloodId(level))==1&&CountOn(p,8972240u)==1,"training_blood_identity");
  }
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&FateApply));
  {   // 弹幕大师: +1..+4 one press at a time
   st={};ClearLive();applies=0;Request ask{};ask.kind=KAbilityAdd;ask.id=quest_master::Card;
   for(U32 n=1;n<=5;++n){
    const U32 level=(std::min)(4u,n);
    require(Run(d,p,ask,20000u+n)==ROk&&applies==level&&st.effectN==level&&MasterLevel(p)==level&&!MasterLevel(peer),"training_master_add");
    st.publishAt=0;Publish(p,20000u*n);
    require(published.heldN==1&&published.held[0][0]==quest_master::Card&&published.held[0][1]==level,"training_master_public_count");
   }
   for(const U32 id:quest_master::Lines){ask.id=id;require(Run(d,p,ask,30000u+id)==RInvalid,"training_old_cards_gone");}
  }
  printf("TRAINING_MASTER_PASS|one_card|+1..+4|fifth=no_effect|one_public_row|old_three_refused\n");
  {   // 褪色者的命运: only once both are on, one copy, and nothing for a card outside the pair
   namespace tf=tarnished_fate;st={};ClearLive();applies=0;fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&FateApply));
   Request one{};one.kind=KAbilityAdd;one.id=tf::Basics;
   require(Run(d,p,one,9000)==ROk&&applies==1&&!CountOn(p,tf::Card),"training_fate_basics");
   one.id=tf::Wolf;require(Run(d,p,one,9100)==ROk&&applies==3&&st.effectN==3&&CountOn(p,tf::Card)==1,"training_fate_pair");
   Fate(p,tf::Wolf);Fate(p,tf::Card);require(applies==3&&CountOn(p,tf::Card)==1,"training_fate_once");
   st={};ClearLive();applies=0;one.id=tf::Card;require(Run(d,p,one,9200)==ROk&&applies==1&&st.effectN==1,"training_fate_alone");
   fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&TrainingApply));printf("TRAINING_FATE_PASS|pair|once|alone\n");
  }
  ClearLive();st=priorTraining;listChanged=dirty;published=priorView;
  printf("TRAINING_BLOOD_PASS|root_requests=6|unique=5|max=5|peer=0|held_and_active_agree\n");
 }
 fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::Apply));
 reward_eligibility::originalFlag=&root_pool_fixture::HostFlag;
 unsigned cases=0;std::uint64_t at=1000;
 for(U32 slot=1;slot<=6;++slot)for(unsigned index=0;index<ability_roots::roots.size();++index){
  // Reeds has no FindRule row; its inclusion is the Reeds-once flag on the same recipient.
  const U32 id=ability_roots::roots[index],flag=id==reeds_once::Effect?reeds_once::Flag:root_pool_fixture::Flag(id);
  for(unsigned state=0;state<6;++state){
   fixture::reset(slot);ability_roots::recovery={};saved.fill(0xFFFFFFFFu);ClearLive();applies=0;
   // 0 unowned; 1 saved, actor record lost; 2 live; 3 retired; 4 temporarily
   // suppressed; 5 actually applied but not yet serialized by the native save.
   if(state>=1&&state<=4){saved[62]=id;saved[63]=0x3F800000u;}
   if(state>=2)PutLive(id,state==3?2u:state==4?0x40004u:4u);
   reward_eligibility::recipient=p;
   const bool oldHas=HasAbility(p,id);
   const auto allowed=RewardEligibilityFlagHook(nullptr,flag);
   if(allowed!=(state==0?1u:0u))printf("ABILITY_ROOT_CASE_FAIL|slot=%u|id=%u|state=%u|allowed=%llu|oldHas=%d|saved=%d|owner=%p|data=%p|actor_data=%p|saved_pointer=%p\n",slot,id,state,static_cast<unsigned long long>(allowed),oldHas?1:0,ability_roots::SavedOwns(p,id)?1:0,reinterpret_cast<void*>(ability_roots::LocalOwner(p).player),reinterpret_cast<void*>(LocalData()),reinterpret_cast<void*>(Read<UP>(p+0x5A0)),reinterpret_cast<void*>(Read<UP>(d+0x700)));
   require(allowed==(state==0?1u:0u),"acquired_root_excluded_even_while_actor_effect_is_missing");
   if(state==1)require(!oldHas&&ability_roots::SavedOwns(p,id),"reported_loss_branch_reproduced_old_live_only_check_would_allow_duplicate");
   const auto savedBefore=saved;ability_roots::Tick(p,at+=1000);
   require(applies==((state==1||state==3)?1u:0u),"only_saved_absent_or_retired_root_restored");
   require(saved==savedBefore&&queueSize==0,"recovery_is_not_acquisition_and_creates_no_reward_or_saved_entry");
   ability_roots::Tick(p,at+16);require(applies==((state==1||state==3)?1u:0u),"no_per_frame_reapplication");
   ability_roots::Tick(p,at+300);require(applies==((state==1||state==3)?1u:0u),"restored_live_root_not_reapplied");
   require(!ability_roots::SavedOwns(peer,id),"remote_recipient_never_uses_local_saved_roots");
   ++cases;
  }
  saved.fill(0xFFFFFFFFu);saved[62]=id;saved[63]=0x3F800000u;ClearLive();ability_roots::recovery={};applies=0;
  ability_roots::ExplicitlyRemoved(p,id);ability_roots::Tick(p,at+=1000);
  require(!applies&&!ability_roots::SavedOwns(p,id),"explicit_removal_respected_despite_stale_native_saved_entry");
  ability_roots::Acquired(p,id,0x40000000u|id,1,true);
  require(!ability_roots::SavedOwns(p,id),"nested_application_cannot_undo_intentional_removal");
  ability_roots::Acquired(p,id,0x40000000u|id,1,false);ability_roots::Tick(p,at+=1000);
  require(applies==1&&ability_roots::SavedOwns(p,id),"real_reselection_reenables_recovery");
  ClearLive();applies=0;ready=false;ability_roots::Tick(p,at+=1000);ready=true;
  require(!applies,"loading_not_ready_never_restores_old_actor");
  *reinterpret_cast<int*>(health.data()+0x140)=0;ability_roots::Tick(p,at+=1000);
  require(!applies,"dead_actor_not_rearmed");*reinterpret_cast<int*>(health.data()+0x140)=1000;
  const UP savedPointer=Read<UP>(d+0x700);*reinterpret_cast<UP*>(d+0x700)=0;
  require(!ability_roots::SavedOwns(p,id),"missing_saved_table_is_not_ownership");
  *reinterpret_cast<UP*>(d+0x700)=savedPointer;++cases;
 }
 {
  using namespace ability_roots;
  Choices t{};
  for(U32 id:{9402207u,9402202u,8972143u,8972042u,8972449u,8976210u,8972180u,8972240u,8972240u,8610100u})Remember(t,id);
  require(t.id[2]==9402207&&t.id[chargeSlot]==8972143&&t.blood==2,"fall_restore_highest_tiers_and_blood_copies");
  for(const U32 id:quest_master::Tiers){Remember(t,id);require(t.id[Slot(id)]==id&&Slot(id)<slots,"card_master_tiers_each_recovered");}
  require(t.id[Slot(8972449)]==8972449&&Slot(8610100)==slots&&Slot(9402299)==slots,"card_no_weapon_or_invalid_tier");
  Expedition(true);
  Acquired(p,8976210u,0x40000000u|8976210u,1,false);
  require(Selected(p,8976210u)&&!Selected(peer,8976210u),"owned_woe_across_reset_local_only");
  ExplicitlyRemoved(p,8976210u);require(!Selected(p,8976210u),"run_woe_explicit_clear");
  Acquired(p,8972180u,0x40000000u|8972180u,1,false);
  require(Selected(p,8972180u),"oath_once_when_live_list_lost");
  for(U32 level=1;level<=5;++level){
   const U32 card=repeat_choice::BloodId(level);
   Acquired(p,card,0x40000000u|card,1,false);
   require(Selected(p,card)&&!Selected(peer,card)&&Selected(p,8972240u),"blood_root_and_tier_local_recovery");
  }
  Expedition(false);require(!Selected(p,9402504u),"blood_new_run_reset");require(!Selected(p,8972180u),"new_run_free_to_offer_again");
 }
 // FB-2742d494: the same two permanent picks after the local actor is rebuilt.
 {
  using namespace ability_roots;
  constexpr U32 marika=8976070u,radahn=8979000u;
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::FateApply));
  for(unsigned mode=0;mode<2;++mode){
   fixture::reset(1);recovery={};saved.fill(0xFFFFFFFFu);ClearLive();applies=0;
   Expedition(true);
   if(mode==0){
    saved[62]=marika;saved[63]=0x3F800000u;saved[64]=radahn;saved[65]=0x3F800000u;
   }else{
    // No free category-10 record. The actual choice is the only evidence.
    for(unsigned j=0;j<savedCount;++j){saved[62+2*j]=7000000u+j;saved[63+2*j]=0x3F800000u;}
    for(U32 id:{marika,radahn})Acquired(p,id,selection_abi::goodsCategoryBits|id,1,false);
   }
   const auto originalEntries=saved;
   for(U32 id:{marika,radahn})FateApply(reinterpret_cast<void*>(p),static_cast<int>(id),false);
   Tick(p,at+=1000);require(applies==2,"pair_no_duplicate_while_alive");
   *reinterpret_cast<int*>(health.data()+0x140)=0;ClearLive();applies=0;
   Tick(p,at+=1000);require(!applies,"pair_dead_not_reapplied");
   *reinterpret_cast<int*>(health.data()+0x140)=1000;
   Tick(p,at+=1000);
   const bool ma=HasAbility(p,marika),ra=HasAbility(p,radahn);
   printf("PAIR_RESTORE|mode=%u|applies=%u|marika=%d|radahn=%d\n",mode,applies,int(ma),int(ra));fflush(stdout);
   require(ma&&ra&&applies==2&&queueSize==0&&saved==originalEntries,"pair_restored_after_death_no_new_rewards");
   require(!Selected(peer,marika)&&!Selected(peer,radahn),"pair_local_only");
   Tick(p,at+=1000);require(applies==2,"pair_no_duplicate_after_restore");
   ExplicitlyRemoved(p,marika);ClearLive();applies=0;Tick(p,at+=1000);
   require(applies==1&&!HasAbility(p,marika)&&HasAbility(p,radahn),"pair_respect_individual_removal");
   Expedition(false);saved.fill(0xFFFFFFFFu);ClearLive();applies=0;Expedition(true);
   Tick(p,at+=1000);require(!applies,"pair_no_carry_to_next_run");Expedition(false);
  }
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::Apply));
 }
 // Run the game's category load before and after the guarded
 // change, then feed its output into production Tick. No game or save file.
 {
  using namespace ability_roots;
  using namespace ability_save;
  const UP site=imageBase+Site;
  auto* body=reinterpret_cast<U8*>(site-8);
  const auto prior=Read<std::array<U8,sizeof Guard>>(site-8);
  DWORD prot{};
  require(VirtualProtect(body,sizeof Guard,PAGE_EXECUTE_READWRITE,&prot)!=FALSE,"ice_fixture_code");
  memcpy(body,Guard,sizeof Guard);
  const U8 ret[]={0x8B,0xC2,0xC3}; // return edx at the native cmp
  U8 page[End-Relay]{};
  // JumpPatch needs a nearby address, use the fixture's reserved 64 KiB.
  auto* nearPage=reinterpret_cast<U8*>(imageBase+0x6D0000);
  DWORD nearProt{};require(VirtualProtect(nearPage,0x10000,PAGE_EXECUTE_READWRITE,&nearProt)!=FALSE,"ice_fixture_near");
  memcpy(page,nearPage+Relay,End-Relay);memset(nearPage+Relay,0,End-Relay);
  alignas(8) U8 row[0x150]{},node[0x80]{};
  *reinterpret_cast<UP*>(node)=reinterpret_cast<UP>(row);
  auto category=[&](U32 id,U8 marks,U8 cat){
    *reinterpret_cast<U32*>(node+8)=id;node[0x7C]=marks;row[0x141]=cat;
    return reinterpret_cast<int(__fastcall*)(U8*)>(body)(node);
  };
  memcpy(body+16,ret,sizeof ret);FlushInstructionCache(GetCurrentProcess(),body,sizeof Guard);
  require(category(8450100,0x10,10)==10,"ice_reproduce_native_writer");
  const bool wasFiltered=filtered;
  std::vector<Patch> change;
  require(!Prepare(nearPage,reinterpret_cast<UP>(nearPage),change)&&change.empty(),"ice_changed_guard");
  memcpy(body,Guard,sizeof Guard);
  require(Prepare(nearPage,reinterpret_cast<UP>(nearPage),change)&&change.size()==1,"ice_install");
  memcpy(body+8,change[0].after.data(),8);
  memcpy(body+16,ret,sizeof ret);
  FlushInstructionCache(GetCurrentProcess(),nullptr,0);
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::FateApply));
  constexpr U32 ice=8450100;
  fixture::reset(1);recovery={};saved.fill(~0u);ClearLive();applies=0;Expedition(true);
  FateApply(reinterpret_cast<void*>(p),ice,false);nodes[0][0x7c]=0x10;
  if(category(ice,0x10,10)==10)saved[62]=ice;
  Tick(p,at+=1000);ClearLive();applies=0;saved.fill(~0u);Tick(p,at+=1000);
  printf("ICE_DROPPED|picked=%d|restored=%u\n",int(Selected(p,ice)),applies);fflush(stdout);
  require(!Selected(p,ice)&&!applies,"ice_drop_never_restores_talisman");
  for(U32 id:sharedWithGear)if(id){
   require(category(id,0x10,10)==-1&&category(id,0x50,10)==-1&&category(id,4,10)==10&&
           category(id,0x10,7)==7&&category(id,0x10,255)==-1,"ice_all_shared_distinguished");
  }
  require(category(8988200,0x10,10)==10&&category(8974102,0,10)==10,"ice_unrelated_unchanged");
  for(int mode=0;mode<=1;++mode){
   Expedition(false);Expedition(true);recovery={};saved.fill(~0u);ClearLive();applies=0;
   FateApply(reinterpret_cast<void*>(p),ice,false);nodes[0][0x7c]=0x10;
   if(mode)saved[62]=ice; // cold reconnect with the picked slot, equipment rebuilt first
   else Acquired(p,ice,selection_abi::goodsCategoryBits|ice,1,false);
   Tick(p,at+=1000);Tick(p,at+=1000);
   require(applies==2&&Selected(p,ice)&&!Selected(peer,ice),"ice_picked_kept_separately");
   *reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(nodes[1].data());
   *reinterpret_cast<UP*>(nodes[1].data()+0x38)=0;
   Tick(p,at+=1000);require(applies==2&&HasAbility(p,ice),"ice_unequip_keeps_one");
   ClearLive();applies=0;*reinterpret_cast<int*>(health.data()+0x140)=0;Tick(p,at+=1000);
   require(!applies,"ice_dead");*reinterpret_cast<int*>(health.data()+0x140)=1000;
   Tick(p,at+=1000);Tick(p,at+=1000);require(applies==1,"ice_after_death");
   ExplicitlyRemoved(p,ice);ClearLive();applies=0;Tick(p,at+=1000);require(!applies,"ice_removed");
  }
  Expedition(false);saved.fill(~0u);ClearLive();applies=0;
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::Apply));
  filtered=wasFiltered;memcpy(body,prior.data(),prior.size());memcpy(nearPage+Relay,page,End-Relay);
  VirtualProtect(body,sizeof Guard,prot,&prot);VirtualProtect(nearPage,0x10000,nearProt,&nearProt);
  printf("GEAR_OWNERSHIP_PASS|44_roots|real_writer_branch|choice|unequip|cold_rejoin|death|remote|removal\n");
 }
 // The permanent quest was selected but the actor lost the marker at 31/50.
 {
  constexpr U32 card=ab10_policy::Perfumer;
  const auto oldUses=relic_sys::ab10::uses.exchange(31);
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::FateApply));
  for(unsigned source=0;source<2;++source){
   fixture::reset(1);ability_roots::recovery={};saved.fill(0xFFFFFFFFu);ClearLive();applies=0;
   ability_roots::Expedition(true);
   if(source==0){saved[62]=card;saved[63]=0x3F800000u;}
   else ability_roots::Acquired(p,card,0x40000000u|card,1,false);
   ability_roots::Tick(p,at+=1000);
   U8 held[7]{};
   const bool read=relic_sys::Present(p,relic_sys::ab10::kHeldIds,7,held,nullptr);
   printf("PERFUMER_RESTORE|source=%u|applies=%u|held=%u|uses=%u\n",source,applies,unsigned(held[3]),relic_sys::ab10::uses.load());fflush(stdout);
   require(read&&held[3]&&applies==1&&ability_roots::Selected(p,card)&&!ability_roots::Selected(peer,card),"perfumer_held_after_actor_reset");
   ability_roots::Tick(p,at+=1000);
   require(applies==1&&relic_sys::ab10::uses.load()==31&&relic_sys::ab10::PerfumerPct(31)==50,"perfumer_keeps_progress_no_duplicate");
   ability_roots::ExplicitlyRemoved(p,card);ClearLive();ability_roots::Tick(p,at+=1000);
   require(applies==1&&!ability_roots::Selected(p,card),"perfumer_intentional_removal");
   ability_roots::Expedition(false);
  }
  relic_sys::ab10::uses.store(oldUses);saved.fill(0xFFFFFFFFu);ClearLive();applies=0;
  fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ability_roots_fixture::Apply));
 }
 // Reproduce each omitted native E8 call with no recipient, then execute its
 // actual installed LocalRewardGenerate relay with the same saved ownership.
 auto* memory=reinterpret_cast<U8*>(imageBase);
 auto seed=[&](UP rva,const auto& bytes){memcpy(memory+rva,bytes.data(),bytes.size());};
 for(const auto& site:reward_eligibility::once::sites)seed(site.rva,site.bytes);
 seed(fate_native_abi::flagRva,fate_native_abi::flagBytes);
 seed(fate_native_abi::generationCallRva,fate_native_abi::generationCallBytes);
 seed(reward_eligibility::secondaryGenerationRva,reward_eligibility::secondaryGenerationBytes);
 seed(reward_eligibility::setterRva,reward_eligibility::setterBytes);
 seed(local_eligibility_abi::probeRva,local_eligibility_abi::probeBytes);
 seed(local_eligibility_abi::materializeRva,local_eligibility_abi::materializeBytes);
 seed(local_eligibility_abi::probeOwnerRva,local_eligibility_abi::probeOwnerBytes);
 seed(local_eligibility_abi::materializeOwnerRva,local_eligibility_abi::materializeOwnerBytes);
 constexpr U8 prefix[]={0x48,0x83,0xEC,0x38,0x8B,0x44,0x24,0x60,0x89,0x44,0x24,0x20,0x90,0x90,0x90,0x90};
 constexpr U8 suffix[]={0x48,0x83,0xC4,0x38,0xC3};
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  seed(site.callRva,site.call);memcpy(memory+site.ownerRva,site.owner.data(),site.ownerLength);
  memcpy(memory+site.callRva-sizeof prefix,prefix,sizeof prefix);memcpy(memory+site.callRva+5,suffix,sizeof suffix);
  DWORD previous{};require(VirtualProtect(memory+site.callRva-sizeof prefix,sizeof prefix+5+sizeof suffix,PAGE_EXECUTE_READWRITE,&previous)!=FALSE,"owned_machine_call_page_executable");
 }
 fixture::endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));
 saved.fill(0xFFFFFFFFu);saved[62]=8640100u;saved[63]=0x3F800000u;ClearLive();ability_roots::recovery={};
 root_pool_fixture::flag=root_pool_fixture::Flag(8640100u);reward_eligibility::recipient=0;reward_eligibility::generationLot=71;
 U32 context=4200200u;
 FlushInstructionCache(GetCurrentProcess(),memory,0x700000);
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  const auto invoke=reinterpret_cast<reward_eligibility::GenerateFn>(imageBase+site.callRva-sizeof prefix);
  require(invoke(&context,3,true,nullptr,7)==1u&&root_pool_fixture::seen==0,"original_unscoped_machine_call_reproduces_owned_duplicate");++cases;
 }
 std::vector<Patch> patches;require(AddRewardEligibilityPatches(memory+0x6E0000,imageBase+0x6E0000,patches),"production_additional_local_scope_prepared");
 DWORD relayProtection{};require(VirtualProtect(memory+0x6E0000,0x10000,PAGE_EXECUTE_READWRITE,&relayProtection)!=FALSE,"owned_relay_pages_executable");
 for(const auto& patch:patches)memcpy(reinterpret_cast<void*>(patch.address),patch.after.data(),patch.after.size());
 FlushInstructionCache(GetCurrentProcess(),memory,0x700000);
 for(const auto& site:local_eligibility_abi::additionalLocalSites){
  const auto invoke=reinterpret_cast<reward_eligibility::GenerateFn>(imageBase+site.callRva-sizeof prefix);
  require(invoke(&context,3,true,nullptr,7)==0u&&root_pool_fixture::seen==p,"installed_machine_call_filters_actual_local_saved_root");
  require(reward_eligibility::recipient==0&&reward_eligibility::generationLot==71,"local_machine_call_restores_previous_thread_scope");++cases;
 }
 fixture::player=beforePlayer;fixture::data=beforeData;fixture::remote=beforeRemote;
 ability_roots::recovery=savedRecovery;reward_eligibility::originalFlag=oldFlag;
 reward_eligibility::recipient=priorRecipient;reward_eligibility::generationLot=priorLot;
 fixture::endpoint(selection_abi::hasEffectRva,reinterpret_cast<UP>(&fixture::hasEffect));
 fixture::endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&fixture::applyEffect));
 fixture::reset(1);
 printf("ABILITY_ROOT_RECOVERY_PASS|cases=%u|slots_1_to_6|actual_native_reader|saved_actor_loss|no_reward_replay|intentional_removal|all_three_native_local_sites|NOT_GAMEPLAY\n",cases);
}
int RunAbilityRootRecoveryTargetedTest(){
 const auto previousBase=imageBase;const auto previousLimit=localSlotLimit.load();
 auto* memory=static_cast<U8*>(VirtualAlloc(nullptr,0x4000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
 if(!memory)return 1;
 imageBase=reinterpret_cast<UP>(memory);localSlotLimit=6;
 const UP d=reinterpret_cast<UP>(fixture::data.data()),p=reinterpret_cast<UP>(fixture::player.data());
 *reinterpret_cast<UP*>(memory+0x3C078D0)=reinterpret_cast<UP>(fixture::gameData.data());
 *reinterpret_cast<UP*>(fixture::gameData.data()+8)=d;
 *reinterpret_cast<UP*>(memory+0x3C0F0A8)=reinterpret_cast<UP>(fixture::world.data());
 *reinterpret_cast<UP*>(fixture::world.data()+0x174E8)=p;
 auto require=[](bool ok,const char* label){if(!ok){printf("ABILITY_ROOT_TARGETED_FAIL|%s\n",label);std::abort();}};
 AbilityRootRecoveryFixtures(require,d,p);
 ready=false;installed=false;imageBase=previousBase;localSlotLimit=previousLimit;VirtualFree(memory,0,MEM_RELEASE);
 return 0;
}
