// Exercises the real draw, local selection queue and quest board with in-memory rows and native endpoints.
namespace quest_master_fixture {
constexpr int pools[] = {4200000,4200300,4200302,4200680,4299050,16511001,4200200};
struct Item {U32 pad, category, goods; std::uint16_t weight, pad2; U32 flag;};
Item rows[std::size(pools)][2]{};
unsigned phase{}, orbLookups{};
U32 __fastcall Flags(void*, U32 flag) {
    return (flag == 7505u && (phase == 1 || phase == 2)) || (flag == 7499u && phase == 2) || (flag == 7510u && phase == 3);
}
quest_odds::Group* __fastcall Group(quest_odds::Group* g, int pool) {
    if (pool == 4200200) ++orbLookups;
    for (U32 i = 0; i < std::size(pools); ++i) if (pools[i] == pool) {
        g->param = reinterpret_cast<UP>(rows); g->start = i; g->count = 2;
    }
    return g;
}
UP __fastcall Row(quest_odds::Group* g, U32 i) {return reinterpret_cast<UP>(&rows[g->start][i]);}
template<class Require> void Odds(Require& require, UP d, UP p) {
    const int oldAbi = quest_odds::abi.exchange(1);
    const auto oldCache = quest_odds::cache; quest_odds::cache = {};
    fixture::endpoint(quest_odds::GroupRva, reinterpret_cast<UP>(&Group));
    fixture::endpoint(quest_odds::RowRva, reinterpret_cast<UP>(&Row));
    for (auto& pair : rows) {
        pair[0] = {0,1,8972454,100,0,19530085};
        pair[1] = {0,1,8972193,100,0,19530093};
    }
    const auto oldData = fixture::data;
    *reinterpret_cast<int*>(d + 0x68) = 1;
    constexpr U32 expected[] = {300,200,100,100};
    for (phase = 0; phase < std::size(expected); ++phase) for (U32 stat = 0; stat < 6; ++stat) {
        for (U32 i = 0; i < 5; ++i) *reinterpret_cast<int*>(d + 0x40 + i*4) = i == stat ? 99 : 1;
        quest::runHits = 100; quest::runArrowHits = stat == 5 ? 100 : 0;
        quest_odds::Frame frame{};
        quest_odds::Apply(p, &reward_eligibility::PhaseFlag, 89797230u, frame);
        require(frame.n == 12 && !orbLookups, "quest_odds_no_4200200_lookup_or_write");
        for (U32 i = 0; i < std::size(pools); ++i) for (const auto& row : rows[i])
            require(row.weight == (pools[i] == 4200200 ? 100u : expected[phase]), "quest_odds_day_only_both_rows");
        quest_odds::Restore(frame);
        for (const auto& pair : rows) for (const auto& row : pair) require(row.weight == 100, "quest_odds_restore");
    }
    fixture::data = oldData; quest::runHits = quest::runArrowHits = 0;
    quest_odds::cache = oldCache; quest_odds::abi = oldAbi;
    printf("QUEST_CARD_ODDS_PASS|pools=6|orb_untouched=4200200|days=300,200,100,100|stat_and_bow_profiles=6|restore\n");
}

UP __fastcall Generate(void* context, int, bool, void*, int) {
    if (*static_cast<U32*>(context) != quest_master::Lot) return RewardEligibilityFlagHook(nullptr,quest_master::Flag);
    U32 choices = 0;
    for (U32 k = 0; k < 3; ++k) if (RewardEligibilityFlagHook(nullptr,quest_policy::CardFlagFirst+k)) choices |= 1u << k;
    return choices;
}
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
bool __fastcall Factory(void* manager, void* actor, int lot, bool, bool, bool, bool, const void*) {
    if (lot != int(quest_master::Lot) || actor != fixture::player.data() || !fixture::accepted) return false;
    const U32 mask = static_cast<U32>(LocalRewardGenerate(&lot,3,true,nullptr,0));
    for (U32 k = 0; k < 3; ++k) if (mask & (1u << k)) {
        const UP node = Node(privateInsert.created++, Read<UP>(reinterpret_cast<UP>(actor)+8), quest_master::Lot, quest_master::Quests[k]);
        privateInsert.packet = node + 0x20; privateInsert.manager = reinterpret_cast<UP>(manager);
        privateInsert.thread = static_cast<LONG>(GetCurrentThreadId());
        PrivateRewardGroupHook(manager, nullptr, reinterpret_cast<void*>(node));
        privateInsert.thread = 0; privateInsert.packet = privateInsert.manager = 0;
    }
    return mask != 0;
}
UP __fastcall ApplyEffect(void* actor, int id, bool option) {
    if (actor == fixture::player.data()) fixture::ownedTierEffects.push_back(static_cast<U32>(id));
    return fixture::applyEffect(actor,id,option);
}
void Select(UP p, U32 id) {
    alignas(8) U8 record[0x50]{};
    *reinterpret_cast<U32*>(record) = selection_abi::goodsCategoryBits | id;
    *reinterpret_cast<std::uint16_t*>(record + 0x48) = 1;
    PassiveChoiceHook(reinterpret_cast<void*>(p),int(id),false,record);
}
bool Offered() {U32 lot = 89797230u; return LocalRewardGenerate(&lot,3,true,nullptr,0) != 0;}

template<class Require> void Run(Require& require, UP d, UP p) {
    using namespace fixture;
    reset(1);
    const auto reader = reward_eligibility::originalFlag;
    reward_eligibility::originalFlag = &Flags;
    auto& manager = *reinterpret_cast<UP*>(imageBase + quest_odds::FlagManRva);
    const UP oldManager = manager; manager = d;
    Odds(require,d,p);

    const auto oldPlayer = player;
    *reinterpret_cast<UP*>(p+8) = p; *reinterpret_cast<UP*>(p+0x5A0) = d;
    auto& worldMap = *reinterpret_cast<UP*>(imageBase + quest::kHubWorldMapRva);
    const UP oldMap = worldMap, oldHead = Head();
    std::array<U32,16> map{}; worldMap = reinterpret_cast<UP>(map.data());
    map[0x2c/4] = 0x3c000000u;
    endpoint(0x56ABB0,reinterpret_cast<UP>(&Generate));
    endpoint(abi::rewardFactoryRva,reinterpret_cast<UP>(&Factory));
    endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&ApplyEffect));
    const auto savedBoard = quest::state;
    const auto savedKeep = quest::kept;
    const auto savedTraining = training_ground::st;
    const auto savedPending = reward_eligibility::pending_rewards::state;
    auto fresh = [&](){
        reset(1); Head() = 0; quest::master::Clear(); quest::atHub = false;
        quest::Reset(quest::state,"fixture"); quest::RestoreDecided(nullptr);
        ability_roots::Expedition(false); ability_roots::Expedition(true);
    };
    auto tick = [&](std::uint64_t now){quest::Tick(d,p,1,now);};
    fresh();
    require(Offered(),"master_first_orb");
    Node(0,p,89797230u,quest_master::Card);
    require(!Offered() && !Offered(),"master_batch_second_third_blocked");
    Head() = 0; Node(0,p+123,89797230u,quest_master::Card);
    require(Offered(),"master_foreign_pending_ignored");
    Head() = 0; Node(0,p,quest_master::Lot,quest_master::Quests[0]);
    require(!Offered(),"master_private_lot_blocks_even_if_two_free");
    Head() = 0;
    // All three masters can be earned in succession, never while the previous selection is pending.
    phase = 0;
    for (U32 k = 0; k < 3; ++k) {
        require(Offered(),"master_reopens_after_choice");
        Select(p,quest_master::Card);
        require(queueSize == 1 && !Offered(),"master_committed_awaiting_factory");
        TickReward(d,p,1);
        require(privateGroup.count == 3-k && !privateGroup.rejected && !Offered(),"master_nonempty_private_choices_block");
        Select(p,quest_master::Quests[k]); Head() = 0;
    }
    require(!Offered(),"master_all_taken");
    printf("QUEST_MASTER_OFFER_PASS|batch=1,0,0|queued|private=3,2,1|resolved|exhausted|foreign_ignored\n");

    constexpr U32 board[] = {1,3,4}, starts[] = {0,1,2,2};
    const U32 attacks[] = {quest_policy::ArrowAtk[0],quest_policy::SkillAtk[0],quest_policy::SpellAtk[0]};
    for (U32 day = 0; day < 4; ++day) for (U32 k = 0; k < 3; ++k) {
        fresh();
        const U32 q = board[k], stages = starts[day], start = 30 * stages;
        const U32 id = quest_master::Quests[k], tier = quest_policy::BoostTier[q][0];
        phase = day; Select(p,quest_master::Card); phase = (day+1)%4; // boundary before factory and second selection
        TickReward(d,p,1);
        require(privateGroup.count == 3 && !Offered(),"master_waiting_choices");
        Select(p,id); Head() = 0; tick(1000);
        require(quest::state.held == (1u<<q) && quest::state.count[q] == start && quest::state.done[q] == stages,"master_frozen_phase_selected_only");
        require(HasAbility(p,tier) == (stages != 0),"master_copy_marker_paid");
        U32 num = 0, den = 0;
        quest::CopyScale(quest_boost::Copies[k].first,num,den);
        require(num == (stages == 2 ? 37u : 25u),"master_copy_damage_paid");
        const auto keep = quest::kept;
        require(keep.count[q] == start && keep.done[q] == stages,"master_keep");
        // Simulate a cleared board and a reappearing marker before the run id is decided.
        quest::Reset(quest::state,"rejoin"); quest::master::Clear(); ownedTierEffects = {id};
        quest::RestoreOpen(); tick(1500);
        require(!quest::state.count[q] && !quest::state.done[q],"master_marker_no_replay");
        quest::RestoreDecided(&keep); tick(2000); tick(2500); tick(3000);
        quest::CopyScale(quest_boost::Copies[k].first,num,den);
        require(quest::state.count[q] == start && quest::state.done[q] == stages && num == (stages == 2 ? 37u : 25u)
                && HasAbility(p,tier) == (stages != 0),"master_fold_restores_once");
        for (U32 n = 1; n <= 30; ++n) {
            quest::Observe(attacks[k],0,100,90); tick(3000 + n*250);
            require(quest::state.count[q] == start+n && quest::state.done[q] == stages + (n==30 ? 1u : 0u),"master_next_stage_at_30_more_hits");
        }
        tick(11000); quest::CopyScale(quest_boost::Copies[k].first,num,den);
        require(HasAbility(p,quest_policy::BoostTier[q][stages]) && num == (stages ? 37u : 25u),"master_next_stage_paid");
    }
    // The run id may arrive after a new choice and hits. Fold the old quest before paying the new one.
    fresh(); phase = 1; quest::RestoreOpen();
    Select(p,quest_master::Card); TickReward(d,p,1); Select(p,quest_master::Quests[0]); Head() = 0; tick(1000);
    for (U32 n = 1; n <= 30; ++n) {quest::Observe(attacks[0],0,100,90); tick(1000 + n*250);}
    quest::Keep prior{}; prior.held = 1u << 4; prior.count[4] = 63; prior.done[4] = 2;
    quest::RestoreDecided(&prior); tick(8501); tick(8502); tick(8503);
    require(quest::state.count[4] == 63 && quest::state.done[4] == 2 && quest::state.count[1] == 60 && quest::state.done[1] == 2,
            "master_choice_during_restore_keeps_both_start_and_hits");
    fresh(); phase = 2; Select(p,quest_master::Card); TickReward(d,p,1);
    // Direct marker grants, even while an actual choice is open, do not consume it.
    ownedTierEffects.push_back(quest_master::Quests[0]); ownedTierEffects.push_back(8972193u);
    ownedTierEffects.push_back(quest_policy::Marker[0]); ownedTierEffects.push_back(quest_policy::Marker[2]);
    tick(1000);
    require(quest::state.held == 7 && !quest::state.count[1] && !quest::state.done[1] && !quest::state.done[0] && !quest::state.done[2],"master_direct_and_relic_no_start");
    Select(p,quest_master::Quests[1]); Head() = 0; tick(1500);
    require(quest::state.count[3] == 60 && !quest::state.count[1],"master_only_real_pick_consumes");
    fresh(); accepted = false; Select(p,quest_master::Card); TickReward(d,p,1);
    Select(p,quest_master::Quests[2]); tick(1000);
    require(!quest::state.count[4] && !quest::state.done[4],"master_failed_factory_no_start");
    fresh(); map[0x2c/4] = lottery::kHubMap;
    require(quest::master::StartStages() == 0,"master_hub_map_before_flag");
    quest::atHub = true;
    training_ground::st = {}; training_ground::st.inside = true; training_ground::st.player = p;
    training_ground::st.map = lottery::kHubMap; training_ground::st.effects[0] = quest_master::Quests[2]; training_ground::st.effectN = 1;
    ownedTierEffects = {quest_master::Quests[2]}; tick(1000);
    require(quest::state.practice && quest::state.held == (1u<<4) && !quest::state.count[4] && !quest::state.done[4],"master_training_practice_zero");

    fresh(); ability_roots::Expedition(false);
    quest::Publish(savedBoard); quest::kept = savedKeep; quest::runArrowHits = quest::runHits = 0;
    training_ground::st = savedTraining; player = oldPlayer; Head() = oldHead; worldMap = oldMap; manager = oldManager;
    reward_eligibility::originalFlag = reader; reward_eligibility::pending_rewards::state = savedPending;
    endpoint(0x56ABB0,reinterpret_cast<UP>(&root_pool_fixture::Generate));
    endpoint(abi::rewardFactoryRva,reinterpret_cast<UP>(&reward));
    endpoint(selection_abi::effectApplyRva,reinterpret_cast<UP>(&applyEffect));
    printf("QUEST_MASTER_START_PASS|quests=1,3,4|phases=0,1,2,2|counts=0,30,60|frozen|boost|damage=25,37|keep_fold|pick_during_restore|next_30|direct|relic|training|factory_failure|NOT_GAMEPLAY\n");
}
} // namespace quest_master_fixture
