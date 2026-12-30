// Included by AbilityRerollFixtures in the inert selftest image only.
namespace equipment_test {
namespace gear=rr::gear;
namespace src=gear::src;
#include "RerollEquipmentOracle.inc"
constexpr UP LotCode=0x4810000, TableCode=LotCode+0x200;
struct Pair {U32 index, sum;};
struct Option {U32 first,second,weight,tail[7];};
static_assert(sizeof(Option)==40);
using TableLoop=U32(__fastcall*)(float,const Pair*,const Pair*,U32);
using LotLoop=U32(__fastcall*)(float,const Option*,int,U32);
inline UP fakeRandom{};
// Stub only the session transport. Drive both installed native send call
// targets and the receive target against separate guest / owner records.
inline gear::place::Packet captured{};
inline unsigned sentSize{},sendCount{};
inline UP __fastcall Emit(UP,U32 type,const U8* p,U32 size) {
    if(type!=44||size>sizeof captured)return 0;
    ++sendCount;sentSize=size;memcpy(&captured,p,size);return 77;
}
inline U32 __fastcall Pull(UP,U32 type,U8* p,U32 capacity,UP sender) {
    if(type!=44||capacity<sentSize)return 0;
    memcpy(p,&captured,sentSize);memcpy(reinterpret_cast<void*>(sender),&fakeRandom,sizeof fakeRandom);
    return sentSize;
}
inline UP Target(unsigned index) {
    const UP site=imageBase+gear::place::links[index].site;
    return site+5+std::int64_t(Read<int>(site+1));
}
inline unsigned normalCalls{}, writes{}, frees{}, bad{}, generatedCount{};
inline UP __fastcall NormalRandom() {++normalCalls;return fakeRandom;}
inline UP __fastcall NormalWrite(void*,const U32*,bool,const void*,bool,bool) {++writes;return 7;}
inline void __fastcall Free(src::Context* ctx) {ctx->entries=nullptr;ctx->count=0;++frees;}
inline int __cdecl PanelRewrite(UP,UP) {return 1;}
inline void Machine(UP pc,const void* code,size_t size) {
    DWORD protect{};
    if (!VirtualProtect(reinterpret_cast<void*>(pc),size,PAGE_EXECUTE_READWRITE,&protect)) std::abort();
    memcpy(reinterpret_cast<void*>(pc),code,size);
    FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(pc),size);
}
inline void Oracle() {
    // Win64 wrappers set the loop's input registers and return the original selected index.
    Code table;
    table.bytes({0x55,0x41,0x54,0x41,0x56,0x48,0x83,0xEC,0x20,0x48,0x8D,0x6C,0x24,0x20,
                 0x48,0x89,0x55,0xE0,0x4C,0x89,0x45,0xE8,0x45,0x8B,0xF1});
    table.b.insert(table.b.end(),std::begin(tableLoop),std::end(tableLoop));
    table.bytes({0x41,0x8B,0xC4,0x48,0x83,0xC4,0x20,0x41,0x5E,0x41,0x5C,0x5D,0xC3});
    Machine(imageBase+TableCode,table.b.data(),table.b.size());
    Code lot;
    lot.bytes({0x53,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x4C,0x8B,0xE2,
               0x41,0x8B,0xF8,0x45,0x8B,0xE9,0x45,0x33,0xF6,0x48,0xC7,0xC3,0xFF,0xFF,0xFF,0xFF,0x4C,0x8B,0xFB});
    lot.b.insert(lot.b.end(),std::begin(lotLoop),std::end(lotLoop));
    lot.bytes({0x41,0x8B,0xC7,0x41,0x5F,0x41,0x5E,0x41,0x5D,0x41,0x5C,0x5F,0x5B,0xC3});
    Machine(imageBase+LotCode,lot.b.data(),lot.b.size());
    Put(imageBase+0x32F369C,1.0F);
    Machine(imageBase+0xF561D0,toFloat,sizeof toFloat);
    Machine(imageBase+0xF56390,toInt,sizeof toInt);
}
inline UP CallTarget(unsigned i) {
    const UP pc=imageBase+gear::calls[i].site;
    return pc+5+static_cast<std::intptr_t>(Read<std::int32_t>(pc+1));
}
inline float Float(UP rng) {return Fn<float(__fastcall*)(UP)>(0xF561D0)(rng);}
inline U32 TablePick(UP rng) {
    Pair choices[std::size(rows)]{};U32 total=0;
    for (U32 k=0;k<std::size(rows);++k) {total+=rows[k].weight;choices[k]={k,total};}
    return Fn<TableLoop>(TableCode)(Float(rng),choices,choices+std::size(rows),total);
}
inline U32 LotPick(UP rng) {
    // First map-lot row 1018000000, base weights 350/650 with luck 1.
    const Option options[]={{0,0,35000,{}},{0,0,65000,{}}};
    return Fn<LotLoop>(LotCode)(Float(rng),options,2,100000);
}
inline src::Entry out[3]{};
inline unsigned behavior{};
inline src::Item Make(U32 id,U32 art,U32 value) {
    src::Item it{};it.id=id;it.art=art;
    for (U32 i=0;i<3;++i) it.effects[i]=value+i;
    it.magic[0]=value+3;it.magic[1]=value+4;it.bytes[2]=2;it.bytes[16]=U8(value);
    return it;
}
inline UP __fastcall Generate(void* arg,int mode,bool allow,void* extra,int idx) {
    auto& ctx=*static_cast<src::Context*>(arg);
    if (!gear::stream && route::draw) {
        // This call came through FactoryGenerate. Exercise the actual sticky
        // table capture, not a prefilled equipment provenance cache.
        Row card{0,1,Tier};
        quest_odds::Group pool{};pool.id=Purple;pool.param=reinterpret_cast<UP>(&card);pool.count=1;
        return route::Select(&pool,1,~0u,nullptr)==0?1u:0u;
    }
    if (mode||!allow||extra||idx!=-1||!gear::stream||ctx.header.cls!=1||ctx.header.discovery!=1100||
        ctx.header.luck!=1.f||!ctx.header.lot) ++bad;
    ++generatedCount;
    const UP rng=reinterpret_cast<UP(__fastcall*)()>(CallTarget(2))();
    if (rng!=reinterpret_cast<UP>(gear::stream)) ++bad;
    U32 flag=12345;
    if (reinterpret_cast<reward_eligibility::SetterFn>(CallTarget(7))(nullptr,&flag,true,nullptr,false,false)) ++bad;
    const U32 k=TablePick(rng);
    ctx.entries=out;ctx.count=3;
    out[0]={};out[1]={};out[2]={};
    out[0].count=out[0].quantity=out[1].count=out[1].quantity=1;
    out[0].grade=3;out[1].grade=4;
    out[0].item=Make(rows[k].weapon,8100+k,700+k);
    out[1].item=Make(1030501,8800,901);
    if (behavior==1 || behavior==2) {
        out[0].item=Make(3010000,behavior==1?7111:8000,601);
        out[1].item=Make(1060000,8100,501);
    }
    if (behavior==3) ctx.count=0;
    return 1;
}
template<class Require> void Install(Require& require) {
    const UP page=imageBase+0x4820000;
    U8* mem=reinterpret_cast<U8*>(page);
    for (const auto& g:gear::guards) memcpy(reinterpret_cast<void*>(imageBase+g.rva),g.bytes,g.n);
    for (const auto& c:gear::calls) memcpy(reinterpret_cast<void*>(imageBase+c.site),c.bytes,5);
    std::vector<Patch> patches;
    Put(imageBase+gear::calls[9].site,U8(0x90));gear::Install(mem,page,patches);
    require(!src::installed && patches.empty() && !mem[gear::Relay],"gear_bad_last_guard_no_partial_patch");
    Put(imageBase+gear::calls[9].site,U8(0xE8));gear::Install(mem,page,patches);
    require(patches.size()==std::size(gear::calls),"gear_install_all");
    namespace wire=gear::place;
    for(const auto& g:wire::context)memcpy(reinterpret_cast<void*>(imageBase+g.rva),g.bytes,g.n);
    for(const auto& link:wire::links)memcpy(reinterpret_cast<void*>(imageBase+link.site),link.bytes,5);
    for(const auto& g:weapon_sell::kGuards)if(g.rva==weapon_sell::WeaponRowRva||g.rva==weapon_sell::WeaponWrapRva)
        memcpy(reinterpret_cast<void*>(imageBase+g.rva),g.b,g.n);
    Put(imageBase+wire::links[3].site,U8(0x90));
    require(!wire::Install(mem,page,patches)&&patches.size()==std::size(gear::calls)&&!mem[wire::RelayStart],"place_no_partial");
    Put(imageBase+wire::links[3].site,U8(0xE8));
    require(wire::Install(mem,page,patches)&&patches.size()==std::size(gear::calls)+4,"place_guards");
    for (const auto& p:patches) memcpy(reinterpret_cast<void*>(p.address),p.after.data(),p.after.size());
    DWORD prot{};
    require(VirtualProtect(mem,0x10000,PAGE_EXECUTE_READ,&prot)&&FlushInstructionCache(GetCurrentProcess(),mem,0x10000)&&gear::Live(),"gear_relays_rx");
    fixture::endpoint(gear::Generate,reinterpret_cast<UP>(&Generate));
    fixture::endpoint(gear::Release,reinterpret_cast<UP>(&Free));
    fixture::endpoint(gear::GetRandom,reinterpret_cast<UP>(&NormalRandom));
    fixture::endpoint(reward_eligibility::setterRva,reinterpret_cast<UP>(&NormalWrite));
    Oracle();
    gear::Random independent{gear::randomVt,71};
    fakeRandom=reinterpret_cast<UP>(&independent);
    for (unsigned i=0;i<7;++i) require(reinterpret_cast<UP(__fastcall*)()>(CallTarget(i))()==fakeRandom,"gear_normal_rng_passthrough");
    for (unsigned i=7;i<10;++i) require(reinterpret_cast<reward_eligibility::SetterFn>(CallTarget(i))(nullptr,nullptr,true,nullptr,false,false)==7,"gear_normal_flags_passthrough");
    gear::stream=&independent;
    for (unsigned i=0;i<7;++i) require(reinterpret_cast<UP(__fastcall*)()>(CallTarget(i))()==fakeRandom,"gear_rng_scoped");
    for (unsigned i=7;i<10;++i) require(!reinterpret_cast<reward_eligibility::SetterFn>(CallTarget(i))(nullptr,nullptr,true,nullptr,false,false),"gear_flags_scoped");
    gear::stream=nullptr;fakeRandom=0;
}
template<class Require> void Distribution(Require& require,const route::Group& g) {
    gear::Changes sample{};
    require(src::Find(g.nodes[0],g.me.player,g.me.slot,sample.origin[0]),"gear_distribution_origin");
    const auto recipe=sample.origin[0].recipe;
    sample.weapons=1;
    constexpr unsigned N=50000;
    unsigned hist[std::size(rows)]{},ref[std::size(rows)]{},lotCount=0,errors=0;
    for (U32 k=0;k<N;++k) {
        gear::Random rng{gear::randomVt,(std::uint64_t(k)<<32)|recipe.header.lot};
        const UP raw=reinterpret_cast<UP>(&rng);
        U32 j=0;
        for (int tries=0;tries<16 && !j;++tries) j=TablePick(raw);
        ++ref[j];
        lotCount+=LotPick(raw)==0;
        auto c=sample;
        gear::RollNative(g,recipe,1,k,c);
        U32 pos=0;
        while (pos<std::size(rows)&&rows[pos].weapon!=c.next[0].id) ++pos;
        if (pos>=std::size(rows) || !pos || pos!=j || c.changed!=1) ++errors;
        else ++hist[pos];
    }
    double chi=0;
    for (U32 i=1;i<std::size(rows);++i) {
        const double want=double(N)*rows[i].weight/967.;
        const double delta=hist[i]-want;chi+=delta*delta/want;
        require(hist[i]==ref[i],"gear_histogram_exact");
    }
    printf("GEAR_ORACLE|n=%u|native_lot_350=%u|native_lot_650=%u|table=30000052|weights=100x7,89x3|hist=%u,%u,%u,%u,%u,%u,%u,%u,%u,%u|chi2=%.3f|mismatch=%u\n",
        N,lotCount,N-lotCount,hist[1],hist[2],hist[3],hist[4],hist[5],hist[6],hist[7],hist[8],hist[9],hist[10],chi,errors);
    require(!errors&&chi<35.&&lotCount>16900&&lotCount<18100,"gear_native_conditional_distribution");
}
template<class Require,class Group,class Open> void Run(Require& require,Group& group,Open& open,UP (&nodes)[3],UP m,UP pg,UP actor,UP source) {
    using namespace fixture;
    Install(require);
    const auto oldGeneration=route::generated;
    const auto priorBatch=src::batch;
    const auto previousMade=weapon_sell::madeNext;
    const auto priorStamp=weapon_sell::made[previousMade];
    const auto oldSeq=relic_sys::rng.s;
    reset(1);sv::hubUsed=0;
    const auto setup=[&](U32 type,U32 lot,U32 slot,bool echo) {
        const bool object=type==19;
        const UP origin=type==2?source:UP(object?0xABAB:0xCB12);
        Put(pg+8,slot);
        group(type,origin,type==2?0:slot,lot);
        if(type==2) RegisterLocalRewardChain(nodes[0],3,true);
        src::Entry original[3]{};
        original[0].item=Make(3010000,8000,601);
        original[1].item=Make(1060000,8100,501);
        src::Context ctx{};
        ctx.header.lot=lot;ctx.header.cls=1;ctx.header.map=U8(object);ctx.header.luck=1;ctx.header.discovery=1100;
        ctx.count=3;ctx.entries=original;
        original[2].item.id=route::Bits|Tier;original[2].count=original[2].quantity=1;
        for(U32 i=0;i<3;++i) {
            const UP n=nodes[i];Put(n+0xC9,U8(i));
            if(object){Put(n+0xC8,U8(3));Put(n+0xB4,slot+0x59);}
            if(i==2) continue;
            original[i].quantity=original[i].count=1;
            Put(n+0x28,original[i].item);Put(n+0x72,std::uint16_t(0xFFFF));
        }
        eldennr_services::ChoiceRequest req{};req.lot=lot;req.packetLot=lot%100000000u;
        auto* savedRequest=core_services::activeRequest;
        if (type==2) {req.rewrite=&PanelRewrite;core_services::activeRequest=&req;}
        const auto hit=object?FactoryGenerate<route::Object>(&ctx,0,true,nullptr,-1,actor,slot):
                              FactoryGenerate<route::Enemy>(&ctx,0,true,nullptr,-1,actor,slot);
        core_services::activeRequest=savedRequest;
        require(hit&&src::batch.recipe.header.lot==lot&&src::batch.recipe.count==3,"gear_receives_real_factory_input");
        for (U32 i=0;i<3;++i) {
            if (echo) {
                const UP mgr=reinterpret_cast<UP>(itemManager.data());
                route::Bind(mgr,Read<UP>(mgr+0x58),nodes[i]+0x20);Put(nodes[i]+0xD8,~0u);
            } else if (object) route::Attach(nodes[i]);
            else {
                const UP mgr=reinterpret_cast<UP>(itemManager.data());
                Put(mgr+0x58,nodes[i]);route::Bind(mgr,Read<UP>(nodes[i]),nodes[i]+0x20);
            }
        }
        open();
        for(U32 i=0;i<2;++i) {
            const UP v=rr::View(m,i)+0x10;
            Put(v+0x5C,Read<U32>(nodes[i]+0x78));Put(v+0xB0,original[i].item);
        }
    };
    setup(19,1018000000u,1,false);
    require(Shown(),"gear_box_shown");
    route::Group local{};
    require(route::ReadGroup(reinterpret_cast<UP>(itemManager.data()),nodes[0],local),"gear_map_group");
    Distribution(require,local);
    const U32 handle=Read<U32>(nodes[0]+0x78);
    weapon_sell::Stamp(handle,3010000);
    const auto savedRecords=menu_fixture::records;
    const auto savedView=Read<std::array<U8,0x1D28>>(m);
    // Fail after both weapons have already been replaced, then fail after assignment.
    failId=Read<U32>(nodes[2]+0x78);
    Press();failId=0;
    require(menu_fixture::records==savedRecords&&!memcmp(savedView.data(),reinterpret_cast<void*>(m),savedView.size())&&
        rr::Left()==3&&!alive,"gear_last_card_failed_rollback");
    rr::Roll r{};
    require(!rr::Plan(m,input.handle,r,124u),"gear_rollback_plan");
    gear::PrepareRoll(m,r.g,r.cards,r.packed,3111,r.equipment);
    int runesBefore=0,runesAfter=0;
    require(r.equipment.changed==3 && r.equipment.lot==1018000000u && rr::Commit(m,input.handle,r,2,0,0,runesBefore,runesAfter)!=nullptr &&
            menu_fixture::records==savedRecords&&!memcmp(savedView.data(),reinterpret_cast<void*>(m),savedView.size())&&
            rr::Left()==3&&!alive,"gear_after_assign_save_rollback");
    require(weapon_sell::FindMade(handle)->key.item==3010000,"gear_rollback_stamp");
    Press();
    require(rr::Left()==2&&route::Goods(nodes[2])!=Tier&&Read<U32>(nodes[0]+0x28)!=3010000&&
        Read<U32>(nodes[1]+0x28)==1030501,"gear_both_and_card_one_charge");
    for(U32 i=0;i<2;++i) {
        const UP n=nodes[i];
        const auto granted=Read<src::Item>(n+0x20+8);
        require(gear::Matches(rr::View(m,i)+0x10,Read<U32>(n+0x78),granted) &&
            src::Same(granted,out[i].item)&& (Read<U8>(n+0xCA)&31u)==gear::Display(out[i]) &&
            Read<std::uint16_t>(n+0x72)==0xFFFF,"gear_entire_view_equals_local_grant");
    }
    require(weapon_sell::FindMade(handle)->key.item==Read<U32>(nodes[0]+0x28)&&!weapon_sell::FindMade(handle)->ours,"gear_stamp_local_only");
    char logLine[512]{};gear::Describe(r.equipment,logLine);
    require(strstr(logLine,"w1=3010000/0/8000/601,602,603->")&&strstr(logLine,"->1030501/5/8800/901,902,903"),"gear_log_details");
    // A successful transaction must preserve the source even when the new
    // weapon bears no resemblance to the old one.
    src::Record carried{};
    require(src::Find(nodes[0],actor,1,carried)&&carried.recipe.header.lot==1018000000u&&
        carried.last.id==Read<U32>(nodes[0]+0x28),"gear_repeat_origin");
    behavior=1;setup(2,6000050,1,false);
    require(Shown(),"gear_private_enemy");
    Press();
    require(rr::Left()==1&&Read<U32>(nodes[0]+0x28)==3010000&&Read<U32>(nodes[0]+0x2C)==7111&&
        route::Goods(nodes[2])!=Tier,"gear_effect_only");
    {
        src::Entry e[3]{};
        e[0].item=Make(3010000,8000,601);e[1].item=Make(1060000,8100,501);e[2].item.id=route::Bits|Tier;
        for (auto& x:e) x.count=x.quantity=1;
        src::Context ctx{};ctx.header.lot=6000050;ctx.header.cls=1;ctx.header.luck=1;ctx.header.discovery=1100;ctx.count=3;ctx.entries=e;
        eldennr_services::ChoiceRequest req{};req.lot=req.packetLot=6000050;req.rewrite=&PanelRewrite;req.expectedCount=1;
        auto* saved=core_services::activeRequest;core_services::activeRequest=&req;
        const auto hit=FactoryGenerate<route::Enemy>(&ctx,0,true,nullptr,-1,actor,1);
        core_services::activeRequest=saved;
        require(hit&&!src::batch.recipe.count,"gear_workbench_request_not_replayed");
    }
    behavior=2;setup(18,6000050,1,false);Press();
    require(!rr::Left()&&!Shown()&&Read<U32>(nodes[0]+0x2C)==8000&&route::Goods(nodes[2])!=Tier,"gear_no_alternative_card_still_rolls");
    {
    namespace wire=gear::place;
    namespace peers=relic_sys::peers;
    auto& room=sinner_invasion::coop::party;
    const auto savedRoom=room;const auto savedRs=sv::rs;
    const auto savedRun=peers::s.run;const auto savedLobby=peers::s.lobby;
    const auto savedCount=peers::mateN;const auto savedMate=peers::mates[0];
    const auto savedSession=Read<UP>(imageBase+wire::Session);
    alignas(8) U8 ses[64]{};Put(imageBase+wire::Session,reinterpret_cast<UP>(ses));Put(reinterpret_cast<UP>(ses)+12,6);
    room={};room.lobby=33;room.owner=9;room.self=10;room.members[0]=9;room.members[1]=10;room.count=2;
    peers::s.lobby=33;peers::s.run=89;sv::rs.provisional=sv::rs.madeAlone=false;
    peers::mateN=1;peers::mates[0]={};auto& other=peers::mates[0];
    other.steam=9;other.at=GetTickCount64();other.run=89;peers::placeReady=true;
    sv::hubUsed=0;behavior=0;setup(18,6000050,2,true);
    Press();
    require(rr::Left()==2&&Read<U32>(nodes[1]+0x28)==1060000&&route::Goods(nodes[2])!=Tier,"place_old_host_cards_only");
    other.placeV1=true;other.run=88;require(!wire::ActiveRun(),"place_prior_run_refused");other.run=89;
    other.at=1;require(!wire::ActiveRun(),"place_stale_advert_refused");other.at=GetTickCount64();
    require(wire::ActiveRun()==89,"place_ready");
    sv::hubUsed=0;behavior=0;setup(18,6000050,2,true);
    const auto original=Read<std::array<U8,0xE0>>(nodes[1]);
    require(Shown(),"gear_guest_identified_echo");
    Press();
    require(rr::Left()==2&&Read<U32>(nodes[1]+0x28)==1030501&&route::Goods(nodes[2])!=Tier,"gear_guest_echo_local_grant");
    const UP n1=nodes[1];const U32 id1=Read<U32>(n1+0x78);const auto client=Read<src::Item>(n1+0x28);
    U8 msg[7]={11,9,0};memcpy(msg+3,&id1,4);
    wire::Packet sent{};require(wire::Encode(msg,n1,actor,2,sent),"place_encode");
    const auto* buf=reinterpret_cast<const U8*>(&sent);
    require(!memcmp(buf,msg,7)&&wire::Decode(44,buf,sizeof sent,10,3)==7&&wire::pending.active,"place_decode");
    const auto fresh=wire::pending.msg;
    {
        const auto prevTx=Read<std::array<U8,16>>(imageBase+wire::SendRva);
        const auto prevRx=Read<std::array<U8,16>>(imageBase+wire::ReadRva);
        const UP prevRandom=fakeRandom;
        fixture::endpoint(wire::SendRva,reinterpret_cast<UP>(&Emit));
        fixture::endpoint(wire::ReadRva,reinterpret_cast<UP>(&Pull));
        fakeRandom=10;U8 received[256]{};UP sender{};
        sendCount=0;
        for(unsigned index=0;index<2;++index){
            Put(reinterpret_cast<UP>(ses)+12,6);
            require(reinterpret_cast<wire::SendFn>(Target(index))(0,44,msg,7)==77&&sentSize==sizeof sent&&
                    !memcmp(&captured,&sent,sizeof sent),"place_native_send_or_retry");
            Put(reinterpret_cast<UP>(ses)+12,3);
            require(reinterpret_cast<wire::ReadFn>(Target(2))(0,44,received,sizeof received,reinterpret_cast<UP>(&sender))==7&&
                    sender==10&&wire::pending.active&&wire::pending.from==10&&!memcmp(received,msg,7),"place_native_receive");
        }
        require(sendCount==2,"place_exactly_one_per_request");
        const U32 plain=Read<U32>(nodes[2]+0x78);U8 legacy[7]={11,10,0};memcpy(legacy+3,&plain,4);
        require(reinterpret_cast<wire::SendFn>(Target(0))(0,44,legacy,7)==77&&sentSize==7&&
                !memcmp(&captured,legacy,7),"place_plain_send");
        require(reinterpret_cast<wire::ReadFn>(Target(2))(0,44,received,sizeof received,reinterpret_cast<UP>(&sender))==7&&
                !wire::pending.active,"place_native_legacy_read");
        require(reinterpret_cast<UP(__fastcall*)(UP,U32)>(Target(3))(reinterpret_cast<UP>(itemManager.data()),plain)==nodes[2],
                "place_native_legacy_lookup");
        Put(reinterpret_cast<UP>(ses)+12,6);fakeRandom=prevRandom;
        memcpy(reinterpret_cast<void*>(imageBase+wire::SendRva),prevTx.data(),prevTx.size());
        memcpy(reinterpret_cast<void*>(imageBase+wire::ReadRva),prevRx.data(),prevRx.size());
    }
    require(wire::Decode(44,msg,7,10,3)==7&&!wire::pending.active,"place_old_guest_unchanged");
    require(wire::Decode(44,buf,sizeof sent-1,10,3)!=7&&!wire::pending.active,"place_short");
    sent.version=0;require(wire::Decode(44,buf,sizeof sent,10,3)!=7&&!wire::pending.active,"place_version");
    sent=fresh;
    require(wire::Decode(44,buf,sizeof sent,10,6)!=7&&!wire::pending.active,"place_not_host");
    require(wire::Decode(44,buf,sizeof sent,10,3)==7&&wire::pending.active,"place_retry");
    wire::Decode(44,nullptr,0,0,3);require(!wire::pending.active,"place_expired");
    alignas(8) auto mirror=original;const UP hostNode=reinterpret_cast<UP>(mirror.data());
    const auto exists=[](U32 x){return x==1030501;};
    const auto apply=[&](const wire::Packet& pkt){return wire::Apply(pkt,hostNode,id1,89,2,exists);};
    require(!wire::Apply(sent,hostNode,id1,89,4,exists)&&!wire::Apply(sent,hostNode,id1,90,2,exists),"place_wrong_sender_or_run");
    ++sent.serial;require(!apply(sent),"place_reused_id");sent=fresh;
    ++sent.ordinal;require(!apply(sent),"place_wrong_index");sent=fresh;
    ++sent.original;require(!apply(sent),"place_different_original");sent=fresh;
    sent.weapon[3]=0x40;require(!apply(sent)&&mirror==original,"place_invalid_no_mutation");sent=fresh;
    require(apply(sent),"place_host_applies_once");
    const auto host=Read<src::Item>(hostNode+0x28);
    printf("GEAR_PLACE|bytes=%u|guest=%u|host=%u\n",U32(sizeof sent),client.id,host.id);fflush(stdout);
    require(src::SameRoll(client,host)&&!memcmp(&client,&host,wire::ItemBytes),"gear_guest_place_matches_roll");
    for(unsigned j=0;j<mirror.size();++j)if((j<0x28||j>=0x28+wire::ItemBytes)&&j!=0xCA)
        require(mirror[j]==original[j],"place_no_extra_write");
    require((mirror[0xCA]&31)==sent.flags&&(mirror[0xCA]&0xE0)==(original[0xCA]&0xE0),"place_preserve_high_bits");
    mirror[0xCB]&=0xFE;mirror[0xCA]&=0x7F;require(!apply(sent),"place_already_consumed_no_duplicate");
    for(U32 slot=2;slot<=6;++slot){
        mirror=original;sent=fresh;sent.slot=U8(slot);
        Put(hostNode+0xCA,std::uint16_t(0x4040|(object_choice_split::Fold(slot)<<7)));
        require(wire::Apply(sent,hostNode,id1,89,slot,exists),"place_six_slots");
    }
    mirror=original;sent=fresh;const U32 objectId=(id1&~31u)|19;
    memcpy(sent.prefix+3,&objectId,4);Put(hostNode+0x78,objectId);Put(hostNode+0xC8,U8(3));
    Put(hostNode+0xB4,U32(4+0x59));require(!wire::Apply(sent,hostNode,objectId,89,2,exists),"place_wrong_box_share");
    Put(hostNode+0xB4,U32(2+0x59));require(wire::Apply(sent,hostNode,objectId,89,2,exists),"place_box");
    peers::placeReady=false;room=savedRoom;peers::mateN=savedCount;peers::mates[0]=savedMate;
    peers::s.lobby=savedLobby;peers::s.run=savedRun;sv::rs=savedRs;Put(imageBase+wire::Session,savedSession);
    printf("GEAR_WIRE_PASS|installed_calls|initial_retry|stale|ordinal|wrong_peer|wrong_run|legacy_host|legacy_guest|single_conversion|enemy_box|slots2_6\n");
    }
    behavior=3;setup(18,6000050,1,false);Press();
    require(rr::Left()==1&&route::Goods(nodes[2])!=Tier&&Read<U32>(nodes[0]+0x28)==3010000,"gear_bad_output_card_only");
    behavior=0;setup(18,6000050,1,false);
    Put(imageBase+gear::calls[1].site,U8(0x90));
    Press();
    require(rr::Left()==0&&route::Goods(nodes[2])!=Tier&&Read<U32>(nodes[1]+0x28)==1060000,"gear_late_guard_card_only");
    require(!alive && !bad && !passiveCalls && !remoteWrites && !factoryCalls && !closeRequests &&
        normalCalls==7 && writes==3 && relic_sys::rng.s==oldSeq && !gear::stream &&
        !src::generating && !school_odds::depth,"gear_no_rng_no_world_write_no_grant");
    require(frees>=50000&&generatedCount>=frees,"gear_generator_released");
    src::installed=false;gear::relayPage=0;src::next=0;src::batch=priorBatch;route::generated=oldGeneration;
    weapon_sell::madeNext=previousMade;weapon_sell::made[previousMade]=priorStamp;
    sv::hubUsed=0;
    printf("REROLL_EQUIPMENT_PASS|mixed|private_enemy|service_context|factory_origin|object|local_echo|equipment_view_grant|short|card_only|rollback|flags|private_rng|guards|no_grant|stamp|simulated_factory_native_weight_loops\n");
}
} // namespace equipment_test
