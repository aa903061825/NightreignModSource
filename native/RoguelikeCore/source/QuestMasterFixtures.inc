// 弹幕大师 : the offer, both hooks of an acquisition, the copies' damage and the quest board, with in-memory rows and native endpoints.
namespace quest_master_fixture {
U32 __fastcall NoFlag(void*, U32) {return 0;}
UP __fastcall Generate(void*, int, bool, void*, int) {return RewardEligibilityFlagHook(nullptr,quest_master::Flag);}
UP& Head() {return *reinterpret_cast<UP*>(fixture::itemManager.data() + 0x58);}
UP Node(U32 index, UP owner, U32 lot, U32 id) {
    auto& node = fixture::simulatedRewardNodes[index]; node = {};
    *reinterpret_cast<UP*>(node.data()) = Head();
    *reinterpret_cast<U32*>(node.data()+0x28) = selection_abi::goodsCategoryBits | id;
    *reinterpret_cast<std::uint16_t*>(node.data()+0x70) = 1;
    *reinterpret_cast<U32*>(node.data()+0x78) = 2;
    *reinterpret_cast<UP*>(node.data()+0x80) = owner;
    *reinterpret_cast<std::uint16_t*>(node.data()+0xCA) = 0x4040;
    *reinterpret_cast<U32*>(node.data()+0xD8) = lot;
    return Head() = reinterpret_cast<UP>(node.data());
}
UP __fastcall ApplyEffect(void* actor, int id, bool option) {
    if (actor == fixture::player.data()) fixture::ownedTierEffects.push_back(static_cast<U32>(id));
    return fixture::applyEffect(actor,id,option);
}
// The lookup turns the offered root into this player's next +N, then the game puts that row's effect on.
U32 Select(UP p, U32 id) {
    alignas(8) U8 record[0x50]{}; std::array<UP,2> row{};
    *reinterpret_cast<U32*>(record) = selection_abi::goodsCategoryBits | id;
    *reinterpret_cast<std::uint16_t*>(record + 0x48) = 1;
    PersonalTierLookupHook(row.data(),int(id),record);
    const U32 got = Read<U32>(reinterpret_cast<UP>(record)) & 0x0FFFFFFFu;
    PassiveChoiceHook(reinterpret_cast<void*>(p),int(got),false,record);
    return got;
}
bool Offered() {U32 lot = 89797230u; return LocalRewardGenerate(&lot,3,true,nullptr,0) != 0;}

template<class Require> void Run(Require& require, UP d, UP p) {
    using namespace fixture;
    const auto& T = quest_master::Tiers;
    reset(1);
    const auto reader = reward_eligibility::originalFlag;
    reward_eligibility::originalFlag = &NoFlag;
    auto& manager = *reinterpret_cast<UP*>(imageBase + quest_odds::FlagManRva);
    const UP oldManager = manager; manager = d;

    const auto oldPlayer = player;
    *reinterpret_cast<UP*>(p+8) = p; *reinterpret_cast<UP*>(p+0x5A0) = d;
    auto& worldMap = *reinterpret_cast<UP*>(imageBase + quest::kHubWorldMapRva);
    const UP oldMap = worldMap, oldHead = Head();
    std::array<U32,16> map{}; worldMap = reinterpret_cast<UP>(map.data());
    map[0x2c/4] = 0x3c000000u;
    endpoint(0x56ABB0,reinterpret_cast<UP>(&Generate));
    endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ApplyEffect));
    const auto savedBoard = quest::state;
    const auto savedKeep = quest::kept;
    const auto savedTraining = training_ground::st;
    const auto savedPending = reward_eligibility::pending_rewards::state;
    auto fresh = [&](){
        reset(1); Head() = 0; privateGroup = {}; quest::atHub = false;   // the group of an earlier fixture stays otherwise
        quest::Reset(quest::state,"fixture"); quest::RestoreDecided(nullptr);
        ability_roots::Expedition(false); ability_roots::Expedition(true);
    };
    auto tick = [&](std::uint64_t now){quest::Tick(d,p,1,now);};
    fresh();
    { // Id09788f: the actual six weapon slots, no native passive for these affinity rows.
        namespace j=quest::jiahao;
        const auto old=j::wstate;
        const int abi=recluse_latent::equipAbi.exchange(1), rem=j::removeAbi;
        const UP savedEquip=Read<UP>(p+recluse_latent::kEquipOffset);
        alignas(16) std::array<U8,0x100> eq{};
        auto* ids=reinterpret_cast<int*>(eq.data()+recluse_latent::kEquipIds);
        *reinterpret_cast<UP*>(p+recluse_latent::kEquipOffset)=reinterpret_cast<UP>(eq.data());
        std::array<U8,32> savedRemove{};
        memcpy(savedRemove.data(),reinterpret_cast<void*>(imageBase+j::kRemoveEffectRva),savedRemove.size());
        endpoint(j::kRemoveEffectRva,reinterpret_cast<UP>(+[](void*,int id)->bool{
            return std::erase(fixture::ownedTierEffects,U32(id))!=0;
        }));
        j::removeAbi=1;
        ids[5]=3250103; ids[1]=1222000;
        j::WeaponsFrame(p,8000);
        require(HasAbility(p,89762403u)&&HasAbility(p,89762400u),"affinity_six_slots");
        const int applied=passiveCalls;
        j::WeaponsFrame(p,8016);
        require(passiveCalls==applied,"affinity_no_stack");
        j::OnCritHit(p,89762402u,9000);
        j::WeaponsFrame(p,9016);
        require(HasAbility(p,89762404u)&&HasAbility(p,89762405u),"affinity_cross");
        ids[5]=4130100;ids[1]=3251500; // native Asimi passive is still carried
        j::WeaponsFrame(p,9032);
        require(HasAbility(p,89762403u)&&!HasAbility(p,89762400u),"affinity_native_handoff");
        ids[1]=3240100;
        j::WeaponsFrame(p,9048);
        require(!HasAbility(p,89762403u)&&!HasAbility(p,97730028u),"affinity_last_copy_removed");
        ids[0]=3250000; ids[3]=1220000; // leave native rows to the game
        j::WeaponsFrame(p,9064);
        require(!HasAbility(p,89762403u)&&!HasAbility(p,89762400u),"affinity_no_native_override");
        *reinterpret_cast<UP*>(p+recluse_latent::kEquipOffset)=savedEquip;
        memcpy(reinterpret_cast<void*>(imageBase+j::kRemoveEffectRva),savedRemove.data(),savedRemove.size());
        j::wstate=old;recluse_latent::equipAbi.store(abi);j::removeAbi=rem;
        printf("JIAHAO_AFFINITY_PASS|six_slots|once|cross|native_handoff|drop\n");
        fresh();
    }
    require(Offered(),"master_first_orb");
    Node(0,p,89797230u,quest_master::Card);
    require(Offered() && Offered(),"master_batch_all_offered");
    Head() = 0;
    // each pick is one step further, at once, and opens nothing
    const auto pick = [&](U32 step){
        require(Offered(),"master_offered_again");
        const U32 got = Select(p,quest_master::Card); TickReward(d,p,1);
        require(got == T[step] && HasAbility(p,got) && ability_roots::Selected(p,got),"master_next_step_at_once");
        require(!queueSize,"master_queues_no_choice"); require(!privateGroup.count,"master_groups_no_choice"); require(!Head(),"master_drops_nothing");
        if (step + 1 < T.size()) require(!HasAbility(p,T[step+1]),"master_one_step_only");
        for (const U32 id : quest_master::Lines) require(!HasAbility(p,id),"master_gives_no_old_card");
    };
    for (U32 n = 0; n < 4; ++n) pick(n);
    require(!Offered(),"master_out_at_plus_four");
    require(Select(p,quest_master::Card) == T[3],"master_fifth_stays_plus_four");
    // an effect list lost for a moment (a fall) must not hand out a lower step again
    fresh(); pick(0); pick(1); ownedTierEffects.clear();
    require(Select(p,quest_master::Card) == T[2],"master_step_kept_while_effects_are_gone");
    // an old card on a relic line is no step of it
    fresh(); for (const U32 id : quest_master::Lines) ownedTierEffects.push_back(id);
    require(Offered() && Select(p,quest_master::Card) == T[0],"master_starts_at_plus_one_beside_a_line");
    printf("QUEST_MASTER_OFFER_PASS|batch=all|+1..+4|then_out|no_private_choice|fall|relic_lines_apart\n");

    // not once-only: a capped family
    namespace once = reward_eligibility::once;
    require(!once::Unique(quest_master::Flag),"master_card_not_once_only");
    for (const U32 id : T) require(!once::IsUnique(id) && once::Cap(id) == T[3] && personal_tier::Family(id) == 6,"master_card_cap");
    // two copies at most from +2 on; all of them together are 25 / 50 / 75 / 100 % of the source
    U32 num = 0, den = 0; const U32 share[] = {250u,250u,375u,500u}, copies[] = {1u,2u,2u,2u};
    for (U32 step = 1; step <= 4; ++step) {
        const U32 s = share[step-1]; require(quest_boost::Permille(step) == s && copies[step-1] * s == 250u * step,"master_total_by_step");
        for (const U32 row : {209769000u,209769999u}) {const bool on = quest::CopyScale(row,step,num,den); require(on == (step > 2) && num == s && den == 250u,"master_arrow_share");}
        for (const U32 row : {209786000u,209787999u,209808000u,209809999u}) require(quest::CopyScale(row,step,num,den) && num == s && den == 300u,"master_copy_share");
        for (const U32 row : {209785999u,209796000u,209796001u,209810000u,0u}) require(!quest::CopyScale(row,step,num,den) && !quest::CopyLine(row),"master_not_a_copy");
    }
    require(quest_boost::Permille(0) == 250u && quest_boost::Permille(9) == 500u && quest::CopyLine(209769500u) == 8972447u && quest::CopyLine(209787000u) == 8972448u && quest::CopyLine(209809000u) == 8972449u,"master_share_bounds");
    {   // the step as GF counts it: active effects only, the highest step, one more for the family's own old card, 4 at most
        static std::array<U8,0x200> who{}, list{}; static std::array<std::array<U8,0x80>,5> node{}; const auto at = [](auto& x){return reinterpret_cast<UP>(x.data());};
        const auto step = [&](std::initializer_list<U32> ids, U32 line, U32 off = 0u){
            who = {}; list = {}; for (auto& x : node) x = {}; *reinterpret_cast<UP*>(who.data() + 0x190) = at(list); *reinterpret_cast<UP*>(list.data() + 0x10) = at(who); UP* to = reinterpret_cast<UP*>(list.data() + 8); U32 i = 0;
            for (const U32 id : ids) {auto& x = node[i++]; *to = at(x); *reinterpret_cast<U32*>(x.data() + 8) = id; *reinterpret_cast<U32*>(x.data() + 0x68) = id == off ? 1u : 0u; to = reinterpret_cast<UP*>(x.data() + 0x38);}
            return ironeye_triple::CopyStep(at(who),line);};
        require(!step({},8972448u) && step({T[0]},8972448u) == 1u && step({T[0],T[1]},8972447u) == 2u && step({T[2],T[0]},8972449u) == 3u && step({T[3]},8972449u) == 4u,"master_step");
        require(step({T[1],8972448u},8972448u) == 3u && step({T[1],8972448u},8972449u) == 2u && step({8972447u},8972447u) == 1u && step({T[3],8972448u},8972448u) == 4u,"master_step_with_line");
        require(step({T[0],T[2]},8972448u,T[2]) == 1u && !ironeye_triple::CopyStep(0,8972448u),"master_step_active_only");
    }

    // the board: nothing of them, not from holding, hitting, an older run file or the training ground
    fresh(); for (const U32 id : T) ownedTierEffects.push_back(id); for (const U32 id : quest_master::Lines) ownedTierEffects.push_back(id);
    const U32 arrows = quest::runArrowHits.load(), attacks[] = {quest_policy::ArrowAtk[0],quest_policy::SkillAtk[0],quest_policy::SpellAtk[0]};
    quest::Keep old{}; old.held = 0x1Bu; old.count[0] = 12; old.kills = 12; old.count[1] = 63; old.done[1] = 2; old.count[3] = 270; old.done[3] = 5; old.count[4] = 90; old.done[4] = 3;
    quest::RestoreOpen(); tick(1000); quest::RestoreDecided(&old);
    for (U32 n = 1; n <= 40; ++n) {for (const U32 a : attacks) quest::Observe(a,0,100,90); tick(1000 + n*250);}
    const auto& b = quest::state;
    require(b.held == 1u && b.count[0] == 12 && !b.count[1] && !b.count[3] && !b.count[4] && !b.done[1] && !b.done[3] && !b.done[4],"master_no_board_entry");
    require(quest::runArrowHits.load() == arrows + 40,"master_bow_share_still_read");
    require(quest::kept.held == 1u && !quest::kept.count[1] && !quest::kept.done[3],"master_nothing_kept");
    for (const U32 id : {8972430u,8972440u,8972444u}) require(!HasAbility(p,id),"master_old_markers_unused");
    quest::View view{}; view.size = sizeof view; EldenNR_QuestPollV1(&view);
    for (const U32 q : {1u,3u,4u}) {require(!(view.held >> q & 1u),"master_view_no_quest"); for (const U32 g : view.goal[q]) require(!g,"master_view_no_goal");}
    fresh(); ownedTierEffects.push_back(quest_policy::Marker[0]); ownedTierEffects.push_back(quest_policy::Marker[2]); tick(1000);
    require(quest::state.held == 5u,"master_relic_quests_still_run");
    {
        namespace j = quest::jiahao;
        const auto savedJ=j::run;
        const int originalLevel=Read<int>(d+quest_policy::LevelOffset);
        auto level=[&](int n){memcpy(reinterpret_cast<void*>(d+quest_policy::LevelOffset),&n,sizeof n);};
        fresh(); level(2); ownedTierEffects={quest_policy::Marker[2]};
        quest::Keep paid{}; paid.held=4; paid.done[2]=1;
        quest::RestoreOpen(); tick(1000);
        const int waiting=factoryCalls;
        quest::RestoreDecided(&paid); tick(1300); tick(1600);
        const int duplicate=factoryCalls;
        level(3); tick(5600); tick(8600);
        printf("REVIEW65|level|waiting=%d|replayed=%d|with_next=%d|stage=%u\n",waiting,duplicate,factoryCalls,quest::state.done[2]);
        require(!waiting&&!duplicate&&factoryCalls==1&&quest::state.done[2]==2,"resume_level_once"); // review65
        level(originalLevel);
        fresh(); ownedTierEffects={quest_jiahao::RelicMarker}; j::run={}; j::run.data=d; j::run.starterDone=true;
        quest::Keep oldJ{};oldJ.jiahaoCount=500;oldJ.jiahaoDone=1;
        quest::RestoreOpen(); j::run.count=500;tick(9000);
        const int beforeOwner=factoryCalls;
        quest::RestoreDecided(&oldJ);tick(9400);tick(12500);tick(14500);
        printf("REVIEW65|jiahao|waiting=%d|with_next=%d|stage=%u|points=%u\n",beforeOwner,factoryCalls,j::run.done,j::run.count);
        require(!beforeOwner&&factoryCalls==1&&j::run.done==2&&j::run.count==1000,"resume_jiahao_once"); // review65
        fresh();j::run={};j::run.data=d;
        const auto priorGround=relic_sys::eng::ground;
        const int oldAbi=relic_sys::eng::awardAbi;
        auto& heroType=*reinterpret_cast<U8*>(d+0xC7);const auto oldHero=heroType;
        heroType=3;relic_sys::eng::ground.landed=true;relic_sys::eng::awardAbi=0;
        ownedTierEffects={quest_jiahao::RelicMarker};tick(16000);
        const auto starter=quest::kept;
        const int initial=factoryCalls;
        j::run={};j::run.data=d;
        quest::RestoreOpen();tick(18500);quest::RestoreDecided(&starter);tick(19000);tick(22000);
        printf("REVIEW65|starter|first=%d|total=%d|remembered=%d\n",initial,factoryCalls,int(j::run.starterDone));
        require(initial==1&&factoryCalls==1&&j::run.starterDone,"resume_starter_once"); // review65
        heroType=oldHero;relic_sys::eng::ground=priorGround;relic_sys::eng::awardAbi=oldAbi;
        j::Off("review65");fresh();j::run=savedJ;
        // neither wait lasts for good.
        const bool readyWas=quest::boardReady; level(2);
        fresh(); ownedTierEffects={quest_policy::Marker[2]}; quest::boardReady=false; quest::fieldAt=0;
        tick(30000); tick(200000); const int closed=factoryCalls; tick(211000); tick(214000);
        printf("REVIEW65|no_run_live|closed=%d|open=%d\n",closed,factoryCalls);
        require(!closed&&factoryCalls==1,"board_opens_without_a_live_run");
        fresh(); ownedTierEffects={quest_policy::Marker[2]}; quest::boardReady=true;
        quest::HoldPaid(paid,220000); tick(221000); tick(399000); const int held=factoryCalls; tick(401000); tick(404000);
        printf("REVIEW65|silent_owner|held=%d|after=%d\n",held,factoryCalls);
        require(!held&&factoryCalls==1&&!quest::Kept(quest::guestPaid),"silent_owner_hold_ends");
        level(originalLevel); fresh(); quest::boardReady=readyWas; quest::fieldAt=0;
    }
    fresh(); map[0x2c/4] = lottery::kHubMap; quest::atHub = true;
    training_ground::st = {}; training_ground::st.inside = true; training_ground::st.player = p;
    training_ground::st.map = lottery::kHubMap; training_ground::st.effects[0] = T[0]; training_ground::st.effectN = 1;
    ownedTierEffects = {T[0]}; tick(1000);
    require(!quest::state.practice && !quest::state.held,"master_training_no_quest");

    {
        const U32 was=quest::witchStacks.load(); fresh(); quest::RestoreDecided(nullptr); quest::witchStacks = 137u; tick(1000);
        const quest::Keep file=quest::kept; require(file.held>>quest::kWitchShift==137u && quest::Kept(file) && !(file.held&0xFFFFFFu),"witch_kept");
        quest::witchStacks = 0u; quest::RestoreOpen(); tick(1250); require(quest::kept.held==file.held,"witch_file_waits");
        quest::RestoreDecided(&file); tick(1500); require(quest::witchStacks.load()==137u && !quest::state.held,"witch_back");
        quest::witchStacks = 150u; quest::RestoreOpen(); quest::RestoreDecided(&file); tick(1750); require(quest::witchStacks.load()==150u,"witch_not_twice");
        quest::witchStacks = 152u; quest::RestoreOpen(); { quest::Keep newer=file; newer.held=(newer.held&0xFFFFFFu)|150u<<quest::kWitchShift; quest::RestoreDecided(&newer); } tick(1800);
        require(quest::witchStacks.load()==152u,"witch_two_more_while_waiting");
        recluse_latent::ResetWitch("fixture"); quest::witchStacks = 2u; quest::RestoreOpen(); tick(1850); quest::RestoreDecided(&file); tick(1900); require(quest::witchStacks.load()==139u,"witch_new_ones_on_top");
        recluse_latent::ResetWitch("fixture"); quest::witchStacks = 190u; quest::RestoreOpen(); quest::RestoreDecided(&file); tick(1950); require(quest::witchStacks.load()==200u,"witch_capped");
        quest::witchStacks = was; quest::RestoreDecided(nullptr);
    }
    {
        constexpr U32 fate=quest_policy::QuestCount+fate_weapon::Slot,other=quest_policy::QuestCount+recluse_latent::kWitchQuestSlot; const U32 goal[]={60u};
        fresh(); quest::Relic(fate_weapon::Slot,true,0,0,goal,1,0,1); quest::Relic(recluse_latent::kWitchQuestSlot,true,5,5,goal,1); tick(1000);
        require((quest::state.held>>fate&1u) && (quest::state.held>>other&1u) && quest::state.lost[fate]==1u,"fate_on_board");
        quest::Relic(fate_weapon::Slot,false,0,0,nullptr,0); quest::Relic(recluse_latent::kWitchQuestSlot,false,0,0,nullptr,0); tick(1250);
        require(!(quest::state.held>>fate&1u) && (quest::state.held>>other&1u) && !quest::state.lost[fate],"fate_off_board");
    }
    fresh(); ability_roots::Expedition(false);
    quest::Publish(savedBoard); quest::kept = savedKeep; quest::runArrowHits = quest::runHits = 0;
    training_ground::st = savedTraining; player = oldPlayer; Head() = oldHead; worldMap = oldMap; manager = oldManager;
    reward_eligibility::originalFlag = reader; reward_eligibility::pending_rewards::state = savedPending;
    endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));
    endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&applyEffect));
    printf("QUEST_MASTER_CARDS_PASS|cap|not_once_only|copies=25|board=none|old_run_file|relic_quests|training|NOT_GAMEPLAY\n");
}
} // namespace quest_master_fixture
