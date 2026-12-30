// Included inside once_fixture. Exercise the production callback path against a
// synthetic dialog, the existing table/party fixtures and actual temporary save files.
namespace reroll_test {
namespace rr=ability_reroll;
namespace sv=relic_sys::runsave;
namespace ms=merchant_sell;
using ms::NativeFn;
inline ms::Impl action{}, can{}, label{}, input{};
inline bool keyDown{};
inline unsigned added{}, dirty{}, focused{}, detail{}, compare{}, alive{};
inline U32 failId{};
inline void* __fastcall BuildItem(void* dst,U32 id) {
    const UP n=menu_fixture::lookup(nullptr,id);
    Put(reinterpret_cast<UP>(dst)+0x5C,id);
    memcpy(static_cast<U8*>(dst)+0xB0,reinterpret_cast<void*>(n+0x28),0x48);
    Put(reinterpret_cast<UP>(dst)+0x54,id==failId?0:Read<U32>(n+0x28)); ++alive;
    return dst;
}
inline void* __fastcall AssignItem(void* dst,const void* from) {return memcpy(dst,from,0x108);}
inline void* __fastcall CopyItem(void* dst,const void* from) {++alive;return AssignItem(dst,from);}
inline void __fastcall DropItem(void*,void*) {--alive;}
inline void __fastcall Grid(UP) {++dirty;}
inline void __fastcall Focus(UP,int index) {if(index==1)++focused;}
inline void __fastcall UpdateDetail(UP) {++detail;}
inline void __fastcall UpdateCompare(UP) {++compare;}
inline void* __fastcall Guide(void* out,int key,const U8* trigger,NativeFn* fn) {
    if (key==rr::Key&&*trigger==1) label=*static_cast<ms::Impl*>(fn->impl);
    return out;
}
inline void __fastcall Register(UP,void* pair,NativeFn* press,NativeFn* enabled) {
    if (!press||!enabled||!pair) return;
    ++added;action=*static_cast<ms::Impl*>(press->impl);can=*static_cast<ms::Impl*>(enabled->impl);
    input=*static_cast<ms::Impl*>(static_cast<NativeFn*>(pair)->impl);
}
//  v3: the native key 211 check (7A8620) on the functor 7A9520 builds
inline bool __fastcall KeyStub(const rr::NativeKey* k,void*) {
    return k&&k->vt==imageBase+rr::KeyVt&&k->key==rr::Key&&k->trigger==1&&keyDown;
}
inline const wchar_t* localized=L"刷新 N";
inline UP __fastcall Message(UP,int category,int id,int) {
    return category==200&&id==rr::TextId?reinterpret_cast<UP>(localized):0;
}
inline void* __fastcall TextCtor(void* str,UP,const wchar_t* txt) {
    const UP ptr=reinterpret_cast<UP>(str);Put(ptr+8,ptr+0x20);
    Put(ptr+0x10,reinterpret_cast<UP>(txt));return str;
}
inline void __fastcall TextEnd(void*) {}
inline void* __fastcall KeyText(void* dst,int key,bool hold,void* txt,bool show) {
    const auto* value=reinterpret_cast<const wchar_t*>(Read<UP>(reinterpret_cast<UP>(txt)+0x18));
    if (show&&!hold&&key==rr::Key) wcscpy_s(static_cast<wchar_t*>(dst),48,value);
    return dst;
}
inline bool Caption(const wchar_t* expected) {
    wchar_t value[48]{};
    reinterpret_cast<void*(__fastcall*)(ms::Impl*,void*)>(label.vt[2])(&label,value);
    return !wcscmp(value,expected);
}
// The dialog's input pass: Input (publishes Abyss's view, says pressed), then Enabled the same pass.
inline bool InputCall() {U8 arg{};return input.vt&&reinterpret_cast<bool(__fastcall*)(ms::Impl*,void*)>(input.vt[2])(&input,&arg);}
inline bool EnabledCall() {return reinterpret_cast<bool(__fastcall*)(ms::Impl*)>(can.vt[2])(&can);}
inline bool Shown() {
    if (!added||!input.vt) return false;
    InputCall();
    rr::ui::View view{sizeof view};
    return EldenNR_AbilityRerollPollV1(&view)==1&&view.shown==1&&view.dialog==input.handle;
}
inline void Press() {reinterpret_cast<void(__fastcall*)(ms::Impl*)>(action.vt[2])(&action);}
#include "RerollEquipmentFixtures.inc"
#include "PackFixtures.inc"
template<class Require,class Group> void Check(Require& require,Group& group,UP (&nodes)[3],UP pg,UP playerPtr,UP source) {
    using namespace fixture;
    reset(1); sixPlayerNrscBase=0;
    const auto oldParty=sinner_invasion::coop::party;
    auto& party=sinner_invasion::coop::party;party={};
    const auto oldRng=relic_sys::rng;
    const auto oldHub=quest::atHub.exchange(false);
    const UP gdm=imageBase+relic_sys::GdmRva, original=Read<UP>(gdm);
    alignas(16) U8 game[0x58]{}, resultData[0x900]{}, menu[0x1D28]{};
    const UP gm=reinterpret_cast<UP>(game), rg=reinterpret_cast<UP>(resultData), m=reinterpret_cast<UP>(menu);
    Put(gdm,gm);Put(gm+8,pg);Put(gm+0x40,rg);Put(rg,UP(imageBase+quest::kResultGameVt));
    Put(rg+8,UP(imageBase+quest::kSummaryDataVt));Put(rg+0x8E0,U8(1));Put(rg+0x14,30u);Put(rg+0x18,UP(33333));
    Put(pg+0xC7,U8(1));Put(playerPtr+8,source);
    auto& storeRef=relic_sys::store;
    wchar_t previousPath[1024]{}, tmp[MAX_PATH]{}, folder[MAX_PATH+48]{}, file[1100]{};
    wcscpy_s(previousPath,storeRef.path);GetTempPathW(MAX_PATH,tmp);
    swprintf_s(folder,L"%sroll-%lu",tmp,GetCurrentProcessId());require(CreateDirectoryW(folder,nullptr)!=0,"reroll_tempdir");
    swprintf_s(storeRef.path,L"%s\\test.relics",folder);
    require(sv::Path(file),"reroll_fixture_path");
    const auto oldChains=localRewardChains; const auto oldCursor=localRewardChainCursor;
    // A guard failure must not append a patch or trample another Core relay.
    const UP page=imageBase+0x4800000;
    U8* codePage=reinterpret_cast<U8*>(page);
    for(const auto& g:rr::guards)memcpy(reinterpret_cast<void*>(imageBase+g.rva),g.b,g.n);
    Put(imageBase+rr::KeyVt+0x10,imageBase+rr::KeyCheck);
    std::vector<Patch> plan;
    require(!rr::Prepare(codePage,page,plan)&&plan.empty(),"reroll_wrong_entry");
    memcpy(reinterpret_cast<void*>(imageBase+rr::Site),rr::call,sizeof rr::call);
    codePage[rr::Relay]=1;
    require(!rr::Prepare(codePage,page,plan)&&plan.empty()&&codePage[rr::Relay]==1,"reroll_occupied_relay");
    codePage[rr::Relay]=0;
    {   // MinHook's shape on 8B7FC0 (E9 -> FF 25 -> the owner's code). Only the known owner is let through.
        const UP site=imageBase+rr::Assign, relay=page+0x100;
        Put(site,U8(0xE9));Put(site+1,U32(relay-site-5));
        Put(relay,std::uint16_t(0x25FF));Put(relay+2,0u);Put(relay+6,reinterpret_cast<UP>(&AssignItem));
        const HMODULE self=GetModuleHandleW(nullptr);
        require(rr::HookedBy(rr::Assign,self),"reroll_assign_hook_owner");
        require(!rr::HookedBy(rr::Assign,GetModuleHandleW(L"kernel32.dll"))&&!rr::HookedBy(rr::Assign,nullptr),"reroll_assign_hook_other");
        require(!rr::Prepare(codePage,page,plan)&&plan.empty(),"reroll_assign_unknown_hook_refused");
        memset(reinterpret_cast<void*>(relay),0,14);
        for(const auto& g:rr::guards)if(g.rva==rr::Assign)memcpy(reinterpret_cast<void*>(site),g.b,g.n);
        require(!rr::HookedBy(rr::Assign,self),"reroll_assign_unhooked");
    }
    require(rr::Prepare(codePage,page,plan)&&plan.size()==1&&plan[0].address==imageBase+rr::Site&&plan[0].after[0]==0xE8,"reroll_guarded_call");
    DWORD priorProtect{};
    require(VirtualProtect(codePage,0x10000,PAGE_EXECUTE_READ,&priorProtect)!=0&&FlushInstructionCache(GetCurrentProcess(),codePage,0x10000),"reroll_relay_rx");
    const UP msgPtr=imageBase+0x3C246A8, prevMsg=Read<UP>(msgPtr);Put(msgPtr,pg);
    endpoint(ms::MsgGetRva,reinterpret_cast<UP>(&Message));endpoint(rr::StringCtor,reinterpret_cast<UP>(&TextCtor));
    endpoint(ms::StrDtorRva,reinterpret_cast<UP>(&TextEnd));endpoint(rr::Label,reinterpret_cast<UP>(&KeyText));
    endpoint(rr::Build,reinterpret_cast<UP>(&BuildItem));endpoint(rr::Copy,reinterpret_cast<UP>(&CopyItem));
    endpoint(rr::Assign,reinterpret_cast<UP>(&AssignItem));endpoint(ms::DestroyItemsRva,reinterpret_cast<UP>(&DropItem));
    endpoint(rr::Grid,reinterpret_cast<UP>(&Grid));endpoint(rr::Focus,reinterpret_cast<UP>(&Focus));endpoint(rr::Detail,reinterpret_cast<UP>(&UpdateDetail));
    endpoint(rr::Compare,reinterpret_cast<UP>(&UpdateCompare));endpoint(rr::Register,reinterpret_cast<UP>(&Register));
    endpoint(rr::Guide,reinterpret_cast<UP>(&Guide));endpoint(rr::KeyCheck,reinterpret_cast<UP>(&KeyStub));
    auto open=[&](){
        memset(menu,0,sizeof menu);Put(m,imageBase+rr::DialogVt);Put(m+0xE20,imageBase+rr::GridVt);
        Put(m+0xE20+0xD4,1);Put(m+0xDE8,Read<U32>(nodes[1]+0x78));Put(m+0x1AC8,UP(3));
        for(U32 k=0;k<3;++k){
            const UP v=rr::View(m,k);Put(v,imageBase+rr::ViewVt);
            Put(v+8,Read<U32>(nodes[k]+0x78));Put(v+0x64,Read<U32>(nodes[k]+0x28));
        }
        added=0;reinterpret_cast<rr::RegisterFn>(page+rr::Relay)(m,nullptr,nullptr,nullptr);
    };
    auto mixed=[&](U32 kind,UP origin,U32 owner,U32 lot) {
        group(kind,origin,owner,lot);
        if(kind==2)RegisterLocalRewardChain(nodes[0],3,true);
        for(U32 k=0;k<3;++k) {
            auto tag=route::Identity(nodes[k],playerPtr,LocalSlot(pg));tag.pool=k==2?Purple:Gold;route::Remember(tag);
        }
    };
    auto ids=[&](){return std::array<U32,3>{route::Goods(nodes[0]),route::Goods(nodes[1]),route::Goods(nodes[2])};};
    auto checkViews=[&](){
        for(U32 k=0;k<3;++k)require(Read<U32>(rr::View(m,k)+0x64)==Read<U32>(nodes[k]+0x28) &&
            Read<U32>(rr::View(m,k)+8)==Read<U32>(nodes[k]+0x78),"reroll_view_matches_record_and_handle");
        require(!alive,"reroll_native_temporaries_freed");
    };
    wchar_t buf[48]{};
    rr::Format(buf,L"刷新 N",3);require(!wcscmp(buf,L"刷新 3"),"reroll_zh");
    rr::Format(buf,L"Reroll N",12);require(!wcscmp(buf,L"Reroll 12"),"reroll_en_multi_digit");
    relic_sys::run.settled=false;
    relic_sys::rng.s=123456;sv::Start(1000);
    mixed(2,source,0,89797110);open();
    require(!Shown()&&added==1,"reroll_waits_for_restore");
    sv::Tick(1001);
    require(rr::Left()==3&&Shown()&&label.vt,"reroll_initial_guide");
    require(Caption(L"刷新 3"),"reroll_live_zh");
    // v3: the native guide is never drawn; Abyss reads the view and clicks; 4 / L3 stay the game's key 211
    require(!EnabledCall(),"reroll_native_guide_hidden");
    {rr::ui::View view{sizeof view};
     require(EldenNR_AbilityRerollPollV1(&view)==1&&view.shown==1&&view.left==3&&view.cards==3&&view.dialog==Read<U32>(m+0xDE8),"reroll_poll_view");
     view.size=4;require(!EldenNR_AbilityRerollPollV1(&view),"reroll_poll_size");}
    require(EldenNR_AbilityRerollPressV1(0xDEADu)==1&&!InputCall()&&!rr::ui::armed,"reroll_stale_click");
    keyDown=true;require(InputCall()&&rr::ui::armed==input.handle&&EnabledCall()&&!rr::ui::armed&&!EnabledCall(),"reroll_native_key_arms_once");keyDown=false;
    require(!InputCall()&&!EnabledCall(),"reroll_no_press_no_action");
    const auto prior=ids();const auto priorSeq=relic_sys::rng.s;
    failId=Read<U32>(nodes[1]+0x78);Press();failId=0;
    require(ids()==prior&&rr::Left()==3&&!dirty,"reroll_native_copy_rollback");checkViews();
    const wchar_t initial=storeRef.path[0];storeRef.path[0]=0;Press();storeRef.path[0]=initial;
    require(ids()==prior&&rr::Left()==3&&!dirty,"reroll_save_failure_rollback");checkViews();
    const U32 rollsBefore=rr::ui::v.rolls;
    auto before=menu_fixture::records;
    require(EldenNR_AbilityRerollPressV1(input.handle)==1&&InputCall()&&EnabledCall(),"reroll_click_arms");Press();checkViews();
    require(rr::ui::v.rolls==rollsBefore+1,"reroll_click_counts");
    {rr::ui::View view{sizeof view};require(!InputCall()&&EldenNR_AbilityRerollPollV1(&view)==1&&view.left==2,"reroll_poll_after_roll");}
    const auto after=ids();
    for(U32 i=0;i<3;++i){
        require(std::find(prior.begin(),prior.end(),after[i])==prior.end()&&std::count(after.begin(),after.end(),after[i])==1,"reroll_no_repeat");
        memcpy(before[i].data()+0x28,menu_fixture::records[i].data()+0x28,4);
        require(route::Known(nodes[i],playerPtr,1)==(i==2?Purple:Gold),"reroll_preserves_per_slot_table");
    }
    require(before==menu_fixture::records&&after[2]==8120000&&rr::Left()==2&&Shown()&&dirty==1,"reroll_only_goods_new_mixed_pool");
    require(!passiveCalls&&!factoryCalls&&!remoteWrites&&!closeRequests&&relic_sys::rng.s==priorSeq,"reroll_no_grant_no_replay_no_rng");
    localized=L"Reroll N"; require(Caption(L"Reroll 2"),"reroll_live_en");
    sv::File snap{};
    require(sv::Read(snap)&&snap.reroll.used==1&&snap.reroll.stamp==33333,"reroll_immediate_disk");
    sv::Start(2000);sv::Tick(2001);
    require(!Shown()&&sv::rs.have,"reroll_restart_hidden");
    sv::Tick(22001);
    require(rr::Left()==2&&Shown()&&!sv::rs.restored,"reroll_solo_same_summary_new_id");
    mixed(18,UP(0xA120),1,6200000);ownedTierEffects={Dodge};open();
    require(Shown(),"reroll_enemy_guide");
    Press();checkViews();
    require(rr::Left()==1&&route::Goods(nodes[0])==8100000&&route::Goods(nodes[1])==8000001&&route::Goods(nodes[2])==8120000,"reroll_short_pool_keeps_slot");
    require(sv::Read(snap)&&snap.reroll.used==2,"reroll_shared_other_ball");
    party.count=2;party.lobby=44;party.self=33;party.owner=22;
    relic_sys::peers::mateN=1;relic_sys::peers::mates[0].steam=22;relic_sys::peers::mates[0].run=snap.run;
    sv::End();require(sv::Read(snap)&&snap.questOnly&&snap.reroll.used==2,"reroll_partial_save");
    Put(rg+0x18,UP(33334));sv::Start(23000);sv::Tick(23001);
    require(sv::rs.restored&&rr::Left()==1,"reroll_room_restore");
    reset(2);group(19,0xAB12,2,~0u);
    for(UP node:nodes){Put(node+0xC8,U8(3));Put(node+0xB4,0x5Bu);}
    Put(nodes[0]+0x28,0x00332211u);Put(nodes[1]+0x28,0x00443322u);
    open();require(Shown(),"reroll_object_guest_intersection");
    Press();checkViews();
    require(Read<U32>(nodes[0]+0x28)==0x00332211u&&Read<U32>(nodes[1]+0x28)==0x00443322u&&
        route::Goods(nodes[2])!=Tier,"reroll_mixed_slot_keeps_equipment");
    require(!rr::Left()&&!Shown()&&sv::Read(snap)&&snap.reroll.used==3,"reroll_last_charge_hides");
    before=menu_fixture::records;Press();open();
    require(!Shown()&&before==menu_fixture::records&&dirty==3&&focused==3&&detail==3&&compare==3,"reroll_exhausted_no_change");
    //  一掷千金: no charge left -> 10,000 runes a roll, 1,000 more each time; the number paid for is on disk
    {namespace eng=relic_sys::eng;
     require(rr::Price(0)==10000&&rr::Price(1)==11000&&rr::Price(9)==19000&&rr::Price(~0u)<=0x7FFFFFFFu,"reroll_price_table");
     const auto oldCur=eng::cur;const bool oldOn=eng::on.load();const int oldRunes=Read<int>(pg+::lottery::kRuneOffset);
     auto runes=[&](){return Read<int>(pg+::lottery::kRuneOffset);};
     auto shown=[&](){Shown();rr::ui::View v{sizeof v};require(EldenNR_AbilityRerollPollV1(&v)==1,"reroll_paid_poll");return v;};
     auto fresh=[&](){mixed(2,source,0,89797110);open();};
     reset(1);eng::cur=eng::Cur{};eng::cur.e=eng::Thin;eng::on=true;Put(pg+::lottery::kRuneOffset,60000);
     fresh();require(!added&&!Shown(),"reroll_paid_other_engine");
     eng::cur.e=eng::Gamble;eng::on=false;fresh();require(!added,"reroll_paid_engine_off");
     eng::on=true;fresh();
     auto v=shown();require(v.shown&&!v.left&&v.price==10000,"reroll_paid_shown");
     auto was=ids();
     failId=Read<U32>(nodes[1]+0x78);Press();failId=0;checkViews();
     require(ids()==was&&runes()==60000&&!sv::PaidRolls(),"reroll_paid_rollback_keeps_runes");
     keyDown=true;require(InputCall()&&EnabledCall(),"reroll_paid_key");keyDown=false;Press();checkViews();
     require(ids()!=was&&runes()==50000&&!rr::Left()&&sv::PaidRolls()==1,"reroll_paid_first");
     require(sv::Read(snap)&&snap.reroll.used==4,"reroll_paid_on_disk");
     was=ids();v=shown();require(v.shown&&v.price==11000,"reroll_paid_same_dialog_shown");
     Press();checkViews();require(ids()!=was&&runes()==39000,"reroll_paid_same_dialog");
     fresh();require(shown().price==12000,"reroll_paid_next_dialog");Press();require(runes()==27000&&sv::PaidRolls()==3,"reroll_paid_third");
     Put(pg+::lottery::kRuneOffset,13000);fresh();was=ids();
     require(shown().price==13000,"reroll_paid_exact");
     {const wchar_t c=storeRef.path[0];storeRef.path[0]=0;Press();storeRef.path[0]=c;checkViews();}
     require(ids()==was&&runes()==13000&&sv::PaidRolls()==3,"reroll_paid_save_failure_refunds");
     Press();require(ids()!=was&&runes()==0&&sv::PaidRolls()==4,"reroll_paid_to_zero");
     Put(pg+::lottery::kRuneOffset,13999);fresh();was=ids();v=shown();
     require(v.shown&&v.price==(14000|rr::Poor),"reroll_paid_poor_shown");
     keyDown=true;require(!InputCall()&&!rr::ui::armed,"reroll_paid_poor_key");keyDown=false;
     require(EldenNR_AbilityRerollPressV1(input.handle)==1&&!InputCall(),"reroll_paid_poor_click");
     Press();checkViews();require(ids()==was&&runes()==13999,"reroll_paid_poor_no_change");
     require(sv::Read(snap)&&snap.reroll.used==7,"reroll_paid_poor_not_counted");
     eng::cur=oldCur;eng::on=oldOn;Put(pg+::lottery::kRuneOffset,oldRunes);
     reset(2);group(19,0xAB12,2,~0u);open();}
    sv::Start(24000);sv::Tick(24001);require(!rr::Left()&&sv::rs.restored&&sv::PaidRolls()==4,"reroll_exhausted_restore");
    relic_sys::run.settled=true;sv::End();relic_sys::run.settled=false;
    require(GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES,"reroll_settlement_clears");
    relic_sys::peers::mates[0].run=12345678;Put(rg+0x18,UP(44444));sv::Start(25000);sv::Tick(25001);
    require(rr::Left()==3&&!sv::PaidRolls(),"reroll_next_expedition");
    group(18,0xAA11,2,~0u);open();require(Shown(),"reroll_enemy_guest_without_lot");
    Put(nodes[1]+0x18,UP(0));before=menu_fixture::records;Press();
    require(before==menu_fixture::records&&rr::Left()==3,"reroll_changed_chain");
    group(18,0xAA12,1,~0u);open();require(!Shown(),"reroll_foreign_rejected");
    reset(1);
    for(U32 lot:{ab10_policy::MimicLot,6999630u,6999580u,CraftsmanRewardLot,ReedsFateRewardLot}){
        mixed(2,source,0,lot);open();require(!Shown(),"reroll_no_service");
    }
    mixed(2,source,0,6210000u);open();require(Shown(),"reroll_solo_enemy_drop");
    mixed(2,source,0,6210000u);
    for(U32 k=0;k<3;++k){auto tag=route::Identity(nodes[k],playerPtr,1);tag.pool=4200650u;route::Remember(tag);}
    open();require(!Shown(),"reroll_private_nonstandard_pool");
    mixed(2,source,0,89797110);for(UP node:nodes)Put(node+0x28,12345u);open();require(!Shown(),"reroll_no_weapons");
    Put(nodes[0]+0x28,route::Bits|abyss_red_choice::MarkerGoods);open();require(!Shown(),"reroll_no_red_marker");
    mixed(2,source,0,89797110);
    ownedTierEffects={Dodge,Marika,8972002};
    Put(nodes[0]+0x28,route::Bits|8100000u);Put(nodes[2]+0x28,route::Bits|8120000u);
    for(U32 i:{0u,2u}){auto tag=route::Identity(nodes[i],playerPtr,1);tag.pool=i?Purple:Gold;route::Remember(tag);}
    open();require(!Shown()&&rr::Left()==3,"reroll_no_eligible_candidates");
    require(!async_log::Observation("ABILITY_REROLL|")&&!async_log::Observation("ABILITY_REROLL_SKIP|"),"reroll_log_enabled");
    // Received group, no lot or origin. The first two rows are equipment. A
    // once-only Marika in a separate unopened orb must not become the third.
    reset(2);group(18,0xB012,2,~0u);
    Put(nodes[0]+0x28,223344u);Put(nodes[1]+0x28,335577u);Put(nodes[2]+0x28,route::Bits|8100000u);
    alignas(16) U8 pending[0x100]{};const UP other=reinterpret_cast<UP>(pending);
    Put(other+0x28,route::Bits|Marika);Put(other+0x78,2u);Put(other+0x80,source);Put(nodes[0],other);
    ownedTierEffects={Dodge};
    open();require(Shown(),"reroll_guest_pending_probe");
    Press();checkViews();
    U32 keptMask=0;
    require(!route::Known(nodes[2],playerPtr,2,&keptMask)&&keptMask&&route::Goods(nodes[2])==8000001&&
        route::Goods(other)==Marika&&rr::Left()==2,"reroll_guest_intersection_pending_and_flags");
    require(Shown(),"reroll_preserve_origin_mask_on_common_item");
    Press();require(route::Goods(nodes[2])==8100000&&rr::Left()==1,"reroll_guest_repeat");
    require(!passiveCalls&&!factoryCalls&&!remoteWrites&&!closeRequests,"reroll_guest_no_callbacks");
    relic_sys::run.settled=true;sv::End();relic_sys::run.settled=false;
    // 圆桌／训练场 debug orbs: own count, nothing on disk, full again on the way home
    reset(1);quest::atHub=true;sv::hubUsed=0;
    mixed(2,source,0,6210000u);open();require(Shown()&&rr::Left()==3,"reroll_hub_shown");
    {const auto hubPrior=ids();Press();checkViews();
     require(ids()!=hubPrior&&rr::Left()==2&&Shown()&&GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES,"reroll_hub_unsaved");}
    Press();Press();require(!rr::Left()&&!Shown(),"reroll_hub_exhausted");
    // at the hub it is the 核心遗物 worn now
    {namespace rs=relic_sys;
     const auto relics=rs::store.relics;const int hero=rs::Hero();require(hero>=0,"reroll_paid_hub_hero");
     const U32 vessel=rs::store.active[hero]%rs::kVessels;U32& worn=rs::store.equip[hero][vessel][rs::kCoreSlot];const U32 oldWorn=worn;
     const int oldRunes=Read<int>(pg+::lottery::kRuneOffset);
     rs::Rec rec{};rec.uid=0x7001;rec.core=1;rec.engine=rs::eng::Gamble;rec.grade=1;for(auto& t:rec.tune)t=-1;
     rs::store.relics={rec};worn=rec.uid;Put(pg+::lottery::kRuneOffset,21000);
     require(rs::eng::ReadCore(hero).e==rs::eng::Gamble,"reroll_paid_hub_core");
     mixed(2,source,0,6210000u);open();require(Shown()&&rr::ui::v.price==10000,"reroll_paid_hub_shown");
     const auto was=ids();Press();checkViews();
     require(ids()!=was&&Read<int>(pg+::lottery::kRuneOffset)==11000&&Shown()&&rr::ui::v.price==11000,"reroll_paid_hub");
     Press();require(!Read<int>(pg+::lottery::kRuneOffset)&&sv::PaidRolls()==2&&GetFileAttributesW(file)==INVALID_FILE_ATTRIBUTES,"reroll_paid_hub_rises");
     worn=0;open();require(!added,"reroll_paid_hub_not_worn");
     worn=oldWorn;rs::store.relics=relics;Put(pg+::lottery::kRuneOffset,oldRunes);}
    sv::End();require(rr::Left()==3&&!sv::PaidRolls(),"reroll_hub_home_full");
    {   // a client's own orb from an enemy the host killed: no origin, no owner-1 record. The open dialog is the proof.
        const U32 oldPeers=Read<U32>(imageBase+0x183018);sixPlayerNrscBase=imageBase;Put(imageBase+0x183018,6u);
        for(U32 role=2;role<=6;++role)for(bool weapon:{false,true}){
            reset(role);ownedTierEffects.clear();sv::hubUsed=0;const U32 fold=object_choice_split::Fold(role);
            auto fresh=[&](U32 kind,U32 owner){group(kind,0x9000+100*role+(weapon?0x4000:0),owner,~0u);if(weapon)Put(nodes[0]+0x28,223344u);};
            fresh(18,fold);
            require(!route::Mine({playerPtr,Read<UP>(playerPtr+8),nodes[0],role},nodes[2]),"reroll_client_orb_not_provable");
            open();require(Shown()&&rr::Left()==3,"reroll_client_host_kill_shown");
            const auto was=ids();const U32 first=Read<U32>(nodes[0]+0x28);
            const char* why=rr::TryRoll(m,input.handle);if(why)printf("REROLL_CLIENT_REFUSED|role=%u|weapon=%d|why=%s|left=%u\n",role,int(weapon),why,rr::Left());
            checkViews();
            const auto now=ids();
            require(now!=was&&rr::Left()==2,"reroll_client_host_kill_rolls");   // the fixture tables can be too short for all three
            require((!weapon||Read<U32>(nodes[0]+0x28)==first)&&now[1]!=now[2]&&now[0]!=now[1]&&now[0]!=now[2],"reroll_client_host_kill_cards");
            require(Shown(),"reroll_client_second_roll_shown");Press();checkViews();require(rr::Left()==1,"reroll_client_second_roll");
            fresh(18,fold%3+1);open();require(!Shown(),"reroll_client_other_owner");
            fresh(19,fold);for(UP n:nodes)Put(n+0xC8,U8(4));open();require(!Shown(),"reroll_client_unresolved_object");
        }
        require(!passiveCalls&&!factoryCalls&&!remoteWrites&&!closeRequests,"reroll_client_no_callbacks");
        Put(imageBase+0x183018,oldPeers);sixPlayerNrscBase=0;sv::hubUsed=0;reset(1);
    }
    // Deck enabled: exercise actual Press, transactional writes, rebuilt views and the three charges.
    {
        const auto savedHub=quest::atHub.exchange(true);const auto savedUsed=sv::hubUsed.load();
        sv::hubUsed=0;reset(1);Put(pg+0xC7,U8(1));mixedCase=true;
        const Row saved=drawbackRows[0];drawbackRows[0].item=8974009;
        relic_api::Req q{};q.size=sizeof q;q.op=relic_api::OpDeck;q.a=0;q.n=1;q.uid[0]=8976210;
        require(relic_sys::RequestImpl(&q)==0,"deck_roll_set");
        group(18,0xD101,1,6200000);
        for(U32 i=0;i<3;++i){
            Put(nodes[i]+0x28,route::Bits|drawbackRows[i].item);
            auto tag=route::Identity(nodes[i],playerPtr,1);tag.pool=Purple;route::Remember(tag);
        }
        open();
        for(U32 i=0;i<3;++i){
            const auto prevIds=ids();
            require(Shown()&&rr::Left()==3-i,"deck_roll_charges");
            Press();checkViews();const auto deckIds=ids();
            require(rr::Left()==2-i&&deckIds[0]!=deckIds[1]&&deckIds[1]!=deckIds[2]&&deckIds[0]!=deckIds[2],"deck_roll_distinct");
            bool clean=false;
            for(U32 id:deckIds){
                require(id&&id!=8976210&&std::find(prevIds.begin(),prevIds.end(),id)==prevIds.end(),"deck_roll_new_allowed");
                clean|=!route::Drawback(id);
            }
            require(clean,"deck_roll_clean");
        }
        q.n=0;require(relic_sys::RequestImpl(&q)==0,"deck_roll_clear");
        drawbackRows[0]=saved;mixedCase=false;sv::hubUsed=savedUsed;quest::atHub=savedHub;reset(1);
        printf("ABILITY_DECK_REROLL_PASS|press=3|views|charges|clean|distinct\n");
    }
    equipment_test::Run(require,group,open,nodes,m,pg,playerPtr,source);
    pack_fixture::Run(group,open,ids,nodes,pg,playerPtr,source,m);
    quest::atHub=false;
    {sv::File f{},g{};sv::Fill(f,GetTickCount64());f.youngStrong=5;f.firstNightHeld=1;f.reroll.used=1;
     require(sv::Write(f)&&sv::Read(g)&&g.youngStrong==5&&g.firstNightHeld==1&&g.reroll.used==1,"reroll_after_v71_tail");
     f.reroll={};require(sv::Write(f)&&sv::Read(g)&&g.youngStrong==5&&!g.reroll.used,"v71_tail_without_reroll");
     DeleteFileW(file);}
    relic_sys::peers::mates[0]={};relic_sys::peers::mateN=0;party=oldParty;relic_sys::rng=oldRng;
    quest::atHub=oldHub;quest::RestoreDecided(nullptr);Put(gdm,original);
    Put(msgPtr,prevMsg);
    localRewardChains=oldChains;localRewardChainCursor=oldCursor;
    wcscpy_s(storeRef.path,previousPath);RemoveDirectoryW(folder);
    printf("ABILITY_REROLL_PASS|3-2-1-0|shared|hidden|reset|mixed|distinct|short|no_service|marker|weapon|foreign|guest|enemy|object|disk|rejoin|solo_restart|rollback|view|focus|guards|rx|zh_en_count|mixed_equipment|pending|repeat|no_grant|mock_native|hub|paid|paid_rises|paid_refund|paid_rejoin|paid_poor|paid_hub\n");
}
} // namespace reroll_test
