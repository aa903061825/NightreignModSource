   {
    namespace phx=relic_sys::ph;
    const auto roomWas=sinner_invasion::coop::party;sinner_invasion::coop::party={};sinner_invasion::coop::party.count=2;   // 大狗嚼嚼嚼 (7) is offered to nobody, in a party neither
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
      require(RewardEligibilityFlagHook(nullptr,flag)==U32(j!=7u&&h==re::heroPlayerClass[j]),"ph_recipient");
     }
     *reinterpret_cast<U8*>(d+0xC7)=re::heroPlayerClass[j];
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
