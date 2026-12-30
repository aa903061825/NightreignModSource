   {
    namespace phx=relic_sys::ph;
    const auto roomWas=sinner_invasion::coop::party;sinner_invasion::coop::party={};sinner_invasion::coop::party.count=2;   // 大狗嚼嚼嚼 is offered only in a party
    for(U32 j:{0u,2u,6u,7u}){
     const U32 card=8975100+j,flag=19531300+j;
     const auto* rule=re::FindRule(flag);
     require(rule&&rule->item==card&&rule->ownedEffect==card&&!rule->originalFlag,"ph_rule");
     ability_roots::Choices local{};
     const unsigned ix=ability_roots::Slot(card);
     require(ix<ability_roots::slots,"ph_saved_slot");
     local.blocked[ix]=true;ability_roots::Remember(local,card);require(!local.id[ix],"ph_removed");
     local.blocked[ix]=false;ability_roots::Remember(local,card);require(local.id[ix]==card,"ph_regrant");
     for(U8 h=0;h<=11;++h){
      *reinterpret_cast<U8*>(d+0xC7)=h;
      require(RewardEligibilityFlagHook(nullptr,flag)==U32(h==re::heroPlayerClass[j]),"ph_recipient");
     }
     *reinterpret_cast<U8*>(d+0xC7)=re::heroPlayerClass[j];
     if(j==7u){auto& room=sinner_invasion::coop::party;room.count=1;require(!RewardEligibilityFlagHook(nullptr,flag),"ph_beast_alone");room={};require(!RewardEligibilityFlagHook(nullptr,flag),"ph_beast_no_room");room.count=2;require(RewardEligibilityFlagHook(nullptr,flag),"ph_beast_party");}
     if(j==7u){auto& x=nodes[0];*reinterpret_cast<U32*>(x.data()+8)=1262501u;*reinterpret_cast<U32*>(x.data()+0x68)=4;*reinterpret_cast<UP*>(manager.data()+8)=reinterpret_cast<UP>(x.data());require(!RewardEligibilityFlagHook(nullptr,flag),"ph_no_beast");ClearLive();require(RewardEligibilityFlagHook(nullptr,flag),"ph_beast");}
     require(GiveHubPlayerHero(p,d,card)==1&&GiveHubPlayerHero(p,d,card)==1&&applies==1&&st.effectN==1&&st.hubPlayerHero==(1u<<j),"ph_hub");
     require(!RewardEligibilityFlagHook(nullptr,flag),"ph_owned");
     require(!PassiveChoiceHook(reinterpret_cast<void*>(p),int(card),false,nullptr)&&applies==1,"ph_late");
     st.hubPlayerHero=st.effectN=0;ClearLive();applies=0;
    }
    *reinterpret_cast<U8*>(d+0xC7)=1;
    require(!re::FindRule(re::heroPlayerFlag+3u)&&!re::FindRule(19531299)&&!re::FindRule(re::heroPlayerFlag+U32(std::size(re::heroPlayerClass))),"ph_bounds");
    sinner_invasion::coop::party=roomWas;
    require(phx::Test(),"player_hero_network");
    printf("PLAYER_HERO_PASS|hub=3|hero=0..11|once|network\n");
   }
