// Inside once_fixture::reroll_test. Reuses the original menu, inventory, native factory and ledger fixtures.
namespace pack_fixture {
namespace pv=::pack_v1;
namespace net=::relic_sys::peers;
namespace re=::reward_eligibility;
inline U32 checks{},trace[64]{},at{},left{},calls[6]{},mode{},choiceCount{};
inline UP head{};
inline U32 stockSeen{};
inline bool failSpend{},badPlan{};
constexpr U32 first=8998800, flag=19548000;
inline void Check(bool ok,const char* name){
    ++checks;if(!ok){printf("PACK_CORE_FAIL|%s|check=%u\n",name,checks);std::abort();}
}
inline void __fastcall Map(U32* map){*map=0x3c223344;}
inline int __cdecl Frame(void* ctx,const ENR_Frame* f){
    U32 id=U32(reinterpret_cast<UP>(ctx));trace[at++]=id;
    Check(f->size==sizeof *f&&f->hero==1&&f->slot==1&&f->player==LocalPlayer()&&f->data==LocalData()&&
        f->map==0x3c223344&&f->rewardMap==f->map&&(f->flags&ENR_READY)&&(f->flags&ENR_HUB),"live_frame");
    if(id==1&&mode==1){
        ENR_Choice req{sizeof req,ENR_SELECTABLE,6999700u,6999700u,3,0,nullptr};
        ENR_Receipt out{};out.size=sizeof out;
        Check(!pv::api.createChoice(2,&req,&out),"choice_other_pack_rejected");
        req.packetLot=1;Check(!pv::api.createChoice(1,&req,&out),"choice_bad_packet");
        req.packetLot=req.lot;
        Check(pv::api.createChoice(1,&req,&out)&&out.completed&&out.created==3&&out.root&&out.manager&&!out.rejected,"choice_native_group");
        choiceCount=out.created;
    }
    if(id==1&&mode==2){
        ENR_Group g{};g.size=sizeof g;
        Check(pv::api.readGroup(reinterpret_cast<UP>(fixture::itemManager.data()),head,&g)&&g.count==3&&g.nodes[0]==head&&g.lot==6972010,"verified_group");
        Check(!pv::api.localLot(g.lot)&&pv::api.localLot(6999580),"local_lot");
    }
    if(id==1&&mode==3)RaiseException(0xE02F0111,0,0,nullptr);
    return 0;
}
inline int __cdecl Observe(void* ctx,const ENR_Event* e,uint64_t* token){
    const U32 id=U32(reinterpret_cast<UP>(ctx));trace[at++]=10*e->phase+id;
    if(e->phase==ENR_BEFORE)*token=id+e->effect;
    else Check(*token==id+e->effect&&e->completed,"paired_callback");
    return 0;
}
inline void __fastcall Native(UP,UP,UP,bool,bool,bool){trace[at++]=99;}
inline UP __fastcall Effect(void*,int,bool){trace[at++]=99;return 7;}
inline int __cdecl Rule(void*,const ENR_Orb* o,ENR_Rule* r){
    if(o->lot==6962050){
        if(o->phase==ENR_OPEN&&o->count==3&&!o->standard&&o->menu&&o->nodes[0]==head)stockSeen=o->items[1];
        return ENR_PASS;
    }
    if(o->lot!=6972010)return ENR_PASS;
    Check(o->count==3&&o->mask==7&&o->phase>=1&&o->phase<=5&&o->nodes[0]==head,"reroll_identity");
    ++calls[o->phase];
    if(o->phase==ENR_CHECK){
        if(mode==6)return ENR_DENY;
        r->left=left;r->price=left?0u:7500u;r->ownBudget=1;r->replace=1;
    }else if(o->phase==ENR_PLAN){
        for(U32 i=0;i<3;++i)r->next[i]=first+((o->items[0]==first)?3:0)+i;
        if(badPlan)r->next[1]=r->next[0];
    }else if(o->phase==ENR_COMMIT){
        Check(o->next[0]!=o->items[0]&&o->left==left&&o->price==(left?0u:7500u),"reroll_commit_quote");
    }else if(o->phase==ENR_SPEND){
        if(failSpend)return ENR_DENY;
        if(left)--left;
    }
    return ENR_TAKE;
}
inline int __cdecl Reject(void*,const ENR_Enemy*,double*) {return -1;}
inline int __cdecl Broken(void*,uint32_t,ENR_Quest* q) {q->tiers=33;return 1;}
inline void Peers(){
    namespace p=net::packs;
    net::C::PartyV1 party{};party.self=20;party.members[0]=10;party.members[1]=20;party.lobby=123;party.count=2;
    p::Room(party);
    const auto hash=pv::slots[0].fingerprint;
    Check(!p::Match(10,hash,1000),"old_core_no_advertisement");
    auto other=party;other.self=10;
    auto m=p::OwnPacks(other);
    auto receive=[&](int len){return p::ReceivePacks(party,10,reinterpret_cast<const U8*>(&m),len,1000);};
    Check(!receive(sizeof m-1),"short_message");
    m.h.lobby++;Check(!receive(sizeof m),"cross_room");m.h.lobby--;
    Check(receive(sizeof m)&&p::Match(10,hash,1001)&&!p::Match(10,hash+1,1001)&&!p::Match(11,hash,1001),"same_recipient_and_pack_only");
    Check(!receive(sizeof m)&&!p::Match(10,hash,1001+net::StaleMs),"replay_or_stale");
    ++m.h.seq;m.n=0;Check(receive(sizeof m)&&!p::Match(10,hash,1002),"withdraw");
    ++m.h.seq;m.n=1;Check(receive(sizeof m),"restore_advertisement");
    p::Room({});Check(!p::Match(10,hash,1002),"room_reset");
}
template<class Group,class Open,class IDs>
void Run(Group& group,Open& open,IDs& ids,UP (&nodes)[3],UP pg,UP playerPtr,UP source,UP menu){
    auto views=[&](){
        for(U32 k=0;k<3;++k)Check(Read<U32>(rr::View(menu,k)+0x64)==Read<U32>(nodes[k]+0x28)&&
            Read<U32>(rr::View(menu,k)+8)==Read<U32>(nodes[k]+0x78),"pack_view_and_handle");
        Check(!alive,"pack_temporaries_freed");
    };
    namespace tg=::training_ground;
    const auto oldPending=re::pending_rewards::state;
    const auto oldRecipient=re::recipient;const auto oldLot=re::generationLot;
    const auto oldMoney=Read<int>(pg+::lottery::kRuneOffset);
    const U32 oldUsed=sv::hubUsed.load();
    Check(!pv::Generation()&&!pv::active.load()&&!pv::Item(first)&&!pv::Flag(flag)&&!pv::rolls.load(),"absent_is_inert");
    Check(!EldenNR_PackApiV1(0,1)&&!EldenNR_PackApiV1(sizeof(ENR_Api),2)&&EldenNR_PackApiV1(32,1)==&pv::api&&pv::api.capabilities==0x3ff,"prefix_and_capabilities");
    ENR_Affix cards[6]{};
    char name[]="copy text";
    for(U32 i=0;i<6;++i)cards[i]={sizeof(ENR_Affix),first+i,first+100+i,flag+i,2u,0,0,1,name,"info",nullptr,nullptr,1,0};
    cards[1].flags=ENR_REPEAT;cards[2].flags=ENR_NEGATIVE;cards[4].flags=ENR_AUTO_ONLY;cards[5].flags=ENR_HIDE_TRAINING;
    ENR_Pack d{};d.size=sizeof d;d.revision=1;d.key="fixture.one";d.content=7;d.module=GetModuleHandleW(nullptr);d.user=reinterpret_cast<void*>(1);
    d.tick=Frame;d.effect=Observe;d.hit=Observe;d.reroll=Rule;d.cardCount=6;d.cardStride=sizeof *cards;d.cards=cards;
    auto reg=[&](){return pv::api.registerPack(&d);};
    auto saved=cards[5];
    cards[5].effect=8972000;Check(!reg()&&!pv::Item(first),"stock_collision_atomic");
    cards[5]=saved;cards[5].effect=8999001;Check(!reg(),"stock_non_catalog_effect");
    cards[5]=saved;cards[5].flag=19530000;Check(!reg(),"stock_flag");
    cards[5]=cards[0];Check(!reg(),"duplicate_inside_pack");cards[5]=saved;
    const U32 stockQuest=1;
    d.questIds=&stockQuest;d.questCount=1;d.quest=Broken;
    Check(!reg(),"stock_quest");
    d.questIds=nullptr;d.questCount=0;d.quest=nullptr;
    U32 also[5]={first+200,1,1,1,1};cards[0].also=also;cards[0].alsoCount=5;Check(!reg(),"too_many_also");cards[0].alsoCount=1;
    struct Grown {U32 size,old,added;} grown{0,0,9};const U32 shorter[]={8,5};
    Check(pv::Take(grown,shorter,8,4096)&&grown.old==5&&!grown.added&&grown.size==sizeof grown&&!pv::Take(grown,shorter,12,4096),"older_shorter_struct");
    d.module=GetModuleHandleW(L"kernel32.dll");Check(!reg(),"callback_owner");d.module=GetModuleHandleW(nullptr);
    Check(reg()==1&&pv::Enabled(1),"first_pack");
    name[0]='X';Check(pv::Item(first)&&!strcmp(pv::Item(first)->v.name,"copy text"),"copied_registration");
    Check(!reg(),"duplicate_key");d.key="fixture.two";d.cardCount=1;
    Check(!reg(),"other_pack_item");
    cards[0].item=first+30;Check(!reg(),"other_pack_effect");cards[0].effect=first+31;Check(!reg(),"other_pack_flag");
    cards[0].flag=flag+30;d.user=reinterpret_cast<void*>(2);d.reroll=nullptr;
    Check(reg()==2&&pv::Enabled(2)&&pv::Cards(nullptr,0)==6,"two_packs_and_hidden_row");
    Check(!pv::Register(reinterpret_cast<ENR_Pack*>(1)),"bad_registration_pointer");
    Check(tg::KnownAbility(first+100)&&!tg::KnownAbility(first+105)&&ability_keep::Pool(first+100),"training_and_keep");
    Check(route::Unique(flag)==first&&route::IsUnique(first)&&!route::IsUnique(first+1)&&route::Drawback(first+2)&&!route::Drawback(first+1),"unique_repeat_negative");
    char text[run_record::kNameBytes]{};
    Check(run_record::InstalledItem(first+100)==(route::Bits|first)&&run_record::Text(route::Bits|first,text)&&!strcmp(text,"copy text"),"record_by_effect_and_name");
    fixture::reset(1);quest::atHub=true;sv::hubUsed=0;
    Put(pg+0xC7,U8(1));Put(playerPtr+0x5A0,pg);Put(playerPtr+8,source);Put(playerPtr+0x190,playerPtr);Put(playerPtr+0x10,playerPtr);
    fixture::endpoint(0x1FE1D0,reinterpret_cast<UP>(&Map));
    fixture::endpoint(abi::rewardFactoryRva,reinterpret_cast<UP>(&fixture::reward));
    re::recipient=playerPtr;re::generationLot=6200000;
    re::pending_rewards::state={};
    Check(ReadRewardInclusion(nullptr,flag)&&!ReadRewardInclusion(nullptr,flag+4),"valid_and_automatic");
    Put(pg+0xC7,U8(2));Check(!ReadRewardInclusion(nullptr,flag),"actual_recipient_hero_mask");Put(pg+0xC7,U8(1));
    fixture::ownedTierEffects={first+100,first+101};
    Check(!ReadRewardInclusion(nullptr,flag)&&ReadRewardInclusion(nullptr,flag+1),"owned_and_repeat");
    fixture::ownedTierEffects={first+200};also[0]=1;Check(!ReadRewardInclusion(nullptr,flag),"held_by_second_effect");
    fixture::ownedTierEffects.clear();
    auto& pending=re::pending_rewards::state;pending.active=true;pending.goods[0]=first;pending.goods[1]=first+1;pending.count=2;
    Check(!ReadRewardInclusion(nullptr,flag)&&ReadRewardInclusion(nullptr,flag+1),"pending_and_repeat");
    pending={};re::recipient=0;Check(!ReadRewardInclusion(nullptr,flag),"missing_recipient");re::recipient=playerPtr;
    {
        const auto old=gold[1];gold[1].item=first;gold[1].flag=0;
        quest_odds::Group g{};Table(&g,Gold);
        Check(route::Select(&g,1,~0u,reinterpret_cast<void*>(1))==1,"unflagged_local");
        pending.active=true;pending.count=1;pending.goods[0]=first;
        Check(!route::Allowed(At(&g,1),1,nullptr)&&route::Select(&g,1,~0u,reinterpret_cast<void*>(1))==~0u,"unflagged_pending");
        pending={};re::recipient=0;
        Check(route::Select(&g,1,~0u,reinterpret_cast<void*>(1))==~0u,"unflagged_unknown_recipient");
        const UP stranger=reinterpret_cast<UP>(fixture::remote.data());
        const UP prevList=Read<UP>(stranger+0x190),prevOwner=Read<UP>(stranger+0x10);
        Put(stranger+0x190,stranger);Put(stranger+0x10,stranger);re::recipient=stranger;
        Check(re::ValidRecipient(stranger)&&!ReadRewardInclusion(nullptr,flag)&&!route::AllowedItem(At(&g,1)),"remote_without_pack_denied");
        Put(stranger+0x190,prevList);Put(stranger+0x10,prevOwner);
        re::recipient=playerPtr;gold[1]=old;
    }
    Peers();
    at=0;mode=1;pv::Tick();
    Check(at==2&&trace[0]==1&&trace[1]==2&&pv::api.hero()==1&&choiceCount==3&&!core_services::activeRequest,"frame_order_choice_cleanup");
    ENR_Choice no{};ENR_Receipt receipt{};
    Check(!pv::api.createChoice(1,&no,&receipt),"outside_dispatch");
    at=0;pv::HitCall(&Native,1,2,3,false,true,false);
    auto ordered=[](){return at==5&&trace[0]==11&&trace[1]==12&&trace[2]==99&&trace[3]==21&&trace[4]==22;};
    Check(ordered(),"hit_order");
    const auto original=grant_bridge::original;grant_bridge::original=Effect;
    at=0;Check(NativeAppliedEffectHook(nullptr,123,false)==7&&ordered()&&!grant_bridge::depth,"effect_order");
    grant_bridge::original=original;
    // Three class paths also contain a built-in card. Notify before the
    // standard-pool refusal, without authorizing a reroll on a PASS.
    head=nodes[0];
    for(U32 id:{8975102u,8975106u,8979010u}){
        group(2,source,0,6962050);
        for(U32 k=0;k<3;++k)Put(nodes[k]+0x28,route::Bits|(k==1?id:first+k));
        RegisterLocalRewardChain(head,3,true);stockSeen=0;open();
        Check(stockSeen==id&&!added,"mixed_class_open_without_reroll");
    }
    group(2,source,0,6972010);
    for(U32 k=0;k<3;++k)Put(nodes[k]+0x28,route::Bits|(first+k));
    RegisterLocalRewardChain(nodes[0],3,true);head=nodes[0];
    mode=2;pv::Tick();left=1;open();Check(added&&Shown()&&calls[ENR_OPEN],"custom_open");
    const auto before=ids();badPlan=true;Press();badPlan=false;Check(ids()==before&&left==1,"invalid_plan_fails_closed");
    failSpend=true;Press();views();Check(ids()==before&&left==1,"custom_spend_rollback");failSpend=false;
    Press();views();Check(ids()!=before&&!left&&rr::Left()==3&&calls[ENR_COMMIT]&&calls[ENR_SPEND],"private_budget_commit");
    Put(pg+::lottery::kRuneOffset,10000);Check(Shown(),"paid_available");
    rr::ui::View v{sizeof v};Check(EldenNR_AbilityRerollPollV1(&v)&&!v.left&&v.price==7500,"quote");
    const auto paidStart=ids();failSpend=true;Press();views();
    Check(Read<int>(pg+::lottery::kRuneOffset)==10000&&ids()==paidStart,"price_refunded");
    failSpend=false;Press();views();Check(ids()==before&&Read<int>(pg+::lottery::kRuneOffset)==2500&&rr::Left()==3,"exact_debit");
    mode=6;Check(!Shown(),"deny_refresh");
    mode=3;at=0;pv::Tick();pv::Tick();
    Check(!pv::Enabled(1)&&pv::Enabled(2)&&at==3&&trace[2]==2&&!faulted.load()&&!pv::Item(first)&&!ReadRewardInclusion(nullptr,flag),"seh_only_faulting_pack_disabled");
    d={};d.size=sizeof d;d.revision=1;d.module=GetModuleHandleW(nullptr);d.key="fixture.hp";d.content=1;d.hp=Reject;
    Check(reg()==3,"error_fixture");const ENR_Enemy e{sizeof e,1,0,0,0,0,1,0};
    Check(pv::Scale(&e)==1&&!pv::Enabled(3)&&pv::Enabled(2),"negative_only_faulting_pack_disabled");
    const U32 id=9999;d.key="fixture.row";d.hp=nullptr;d.quest=Broken;d.questCount=1;d.questIds=&id;
    ENR_Quest q{};
    Check(reg()==4&&!pv::Quests(&q,1)&&!pv::Enabled(4)&&pv::Enabled(2),"malformed_row");
    pv::Disable(1,"fixture_end");
    Check(!pv::active.load()&&!pv::rolls.load()&&!pv::Cards(nullptr,0),"disabled_catalog_empty");
    Put(pg+::lottery::kRuneOffset,oldMoney);sv::hubUsed=oldUsed;
    re::recipient=oldRecipient;re::generationLot=oldLot;re::pending_rewards::state=oldPending;
    fixture::reset(1);
    printf("PACK_CORE_PASS|checks=%u|registration|collision|frame|choice|hit|effect|reroll|training|records|eligibility|peer|fault_isolation\n",checks);
}
}
