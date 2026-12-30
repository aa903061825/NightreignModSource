// Drive the production scope, PGD reader and node scans against fake local
// memory. Only the native rebuild and exact-ID endpoint are simulated.
namespace kill_stack_test {
using kill_stack::Levels;
using kill_stack::Result;
constexpr UP handle=0x1234, pos=0x1001,rot=0x1002;
constexpr U32 field=0x3c000000u;
inline UP player{},data{},mgr{},saved{},world{},mapObj{};
inline U32 checks{},cases{},rebuilds{},writes{},reports{},switchDuring{};
inline U8 status{};
inline Levels returned{},observed{},submitted{},events{};
inline std::array<Result,3> record{};
inline void Check(bool value,const char* label) {
    if(!value){printf("KILL_STACK_FAIL|case=%u|check=%s\n",cases,label);std::abort();}
    ++checks;
}
template<class T> inline void Set(UP address,T value){memcpy(reinterpret_cast<void*>(address),&value,sizeof value);}
inline void Live(const Levels& levels,U32 flags){
    UP head=0;
    for(std::size_t i=0;i<levels.size();++i)if(levels[i]){
        const UP node=mgr+0x200+i*0x100;
        Set(node+8,kill_stack::chains[i].first+levels[i]-1);
        Set(node+0x68,flags);Set(node+0x38,head);
        head=node;
    }
    // One unrelated 204 row and an already retired target must never be replayed.
    Set(mgr+0x508,24231u);Set(mgr+0x568,4u);Set(mgr+0x538,head);
    Set(mgr+0x608,8988299u);Set(mgr+0x668,0x80000000u);Set(mgr+0x638,mgr+0x500);
    Set(mgr+8,mgr+0x600);
}
inline void Begin(Levels before,Levels native,U32 used,Levels inSave={}){
    ++cases;writes=reports=rebuilds=switchDuring=0;submitted={};events={};record={};status=1;
    quest::atHub=false;quest::hubMapEntered=false;
    Set(world+0x174E8,player);Set(mapObj+0x2C,field);Set(player+8,handle);
    Set(player+0x738,U8(1));Set(data+0xC7,U8(3));Set(data+0x700,saved);
    Live(before,4);returned=native;
    memset(reinterpret_cast<void*>(saved),0xff,0x300);
    for(U32 i=0;i<used;++i)Set(saved+(31+i)*8,8800000u+i);
    for(std::size_t i=0;i<3;++i)if(inSave[i])Set(saved+(31+i)*8,kill_stack::chains[i].first+inSave[i]-1);
    Set(saved+30*8,8988299u);Set(saved+81*8,8998099u);
}
inline U8 __fastcall Original(UP p,UP x,UP y,U8 a,U8 b){
    Check(p==player&&x==pos&&y==rot&&a==1&&!b&&!writes&&!rebuilds,"native argument and call order");
    ++rebuilds;
    memset(reinterpret_cast<void*>(saved),0xff,0x300);
    observed=returned;Live(observed,2);
    if(switchDuring==1)Set(data+0xC7,U8(4));
    if(switchDuring==2)Set(player+8,handle+1);
    if(switchDuring==3)quest::atHub=true;
    if(switchDuring==4)Set(world+0x174E8,UP(0));
    return status;
}
inline int __fastcall Exact(UP p,int id,float ratio){
    Check(p==player&&ratio==1.f&&rebuilds==1,"only exact native restore after rebuild");
    for(std::size_t i=0;i<3;++i){
        const U32 n=static_cast<U32>(id)-kill_stack::chains[i].first+1;
        if(!n||n>100)continue;
        Check(!submitted[i]&&n>observed[i],"no duplicate or downgrade");
        submitted[i]=n;++writes;
        if(switchDuring==5)return -1; // simulate rejection, require actual readback
        observed[i]=n;Live(observed,2);
        return 0;
    }
    Check(false,"no listener, intermediate, heal, VFX or unrelated ID");return -1;
}
inline void Emit(const Result& r){
    Check(r.index<3&&events[r.index]==0,"one log per chain");
    events[r.index]=1;record[r.index]=r;++reports;
}
inline void Call(UP returnRva=kill_stack::localReturn){
    const U8 value=kill_stack::Around(imageBase+returnRva,player,pos,rot,1,0,Original,Exact,Emit);
    Check(value==status&&rebuilds==1,"return and passthrough");
}
inline void Inert(const char* label){Check(!writes&&!reports,"no recovery outside scope");printf("KILL_STACK_SCOPE|case=%s|writes=0\n",label);}
// The rebuild with more category-10 rows than save slots: the simulated native part keeps the first 50 in list order.
struct Row {U32 id;int category;float seconds;U32 flags;U8 marks{};};
inline std::vector<Row> list,kept;
inline std::vector<U32> put;
inline UP pool{};
inline bool refuse{};
inline void Lay(const std::vector<Row>& rows){
    UP prev=0;Set(mgr+8,UP{0});
    for(std::size_t i=0;i<rows.size();++i){
        const UP node=pool+i*0x100,row=pool+0x40000+i*0x400;
        memset(reinterpret_cast<void*>(node),0,0x100);memset(reinterpret_cast<void*>(row),0,0x400);
        Set(node,row);Set(node+8,rows[i].id);Set(node+0x68,rows[i].flags);Set(node+0x7C,rows[i].marks);
        Set(row+8,rows[i].seconds);Set(row+0x141,std::int8_t(rows[i].category));
        if(prev)Set(prev+0x38,node);else Set(mgr+8,node);
        prev=node;
    }
}
inline U8 __fastcall ListOriginal(UP,UP,UP,U8,U8){
    ++rebuilds;kept.clear();unsigned used=0;
    for(const auto& r:list)if(r.category==10&&used++<50&&!(r.flags&0x80000000u))kept.push_back({r.id,10,r.seconds,4});
    Lay(kept);if(switchDuring==1)Set(data+0xC7,U8(4));
    return status;
}
inline int __fastcall ListExact(UP p,int id,float ratio){
    Check(p==player&&ratio==1.f&&rebuilds==1,"overflow uses the native exact restore after the rebuild");
    put.push_back(U32(id));if(refuse)return -1;
    kept.push_back({U32(id),10,-1.f,4});Lay(kept);return 0;
}
inline void Death(std::vector<Row> rows,UP returnRva=kill_stack::localReturn){
    Begin({},{},50);const U32 during=switchDuring;list=std::move(rows);put.clear();Lay(list);switchDuring=during;
    const U8 value=kill_stack::Around(imageBase+returnRva,player,pos,rot,1,0,ListOriginal,ListExact,Emit);
    Check(value==status&&rebuilds==1,"overflow passthrough");
}
inline std::vector<Row> Abilities(unsigned n){std::vector<Row> v;for(unsigned i=0;i<n;++i)v.push_back({7000000u+i,10,-1.f,4});return v;}
inline unsigned Copies(U32 id){unsigned n=0;for(const auto& r:kept)n+=r.id==id;return n;}
inline void OverflowCases(){
    pool=imageBase+0x100000;refuse=false;
    Death(Abilities(50));Check(put.empty()&&kept.size()==50,"a full table without overflow is left alone");
    auto many=Abilities(50);many.push_back({8976070,10,-1.f,4});many.push_back({8979000,10,-1.f,4});
    Death(many);Check(put==std::vector<U32>{8976070,8979000}&&kept.size()==52,"51st and 52nd ability survive a real death");
    Death(Abilities(120));Check(put.size()==70&&kept.size()==120,"every ability past the slots comes back once");
    auto copies=Abilities(49);copies.push_back({9500000,10,-1.f,4});for(int i=0;i<3;++i)copies.push_back({9500000,10,-1.f,4});
    Death(copies);Check(put.size()==3&&Copies(9500000)==4,"repeat picks keep their number");
    auto mixed=Abilities(50);
    mixed.push_back({1000001,10,8.f,4});mixed.push_back({1000002,10,-1.f,0x80000000u});mixed.push_back({1000003,-1,-1.f,4});
    mixed.push_back({1000004,7,-1.f,4});mixed.push_back({8988200,10,-1.f,4});mixed.push_back({1000005,10,-1.f,4});
    Death(mixed);Check(put==std::vector<U32>{8988200,1000005}&&Copies(1000005)==1&&!Copies(1000001)&&!Copies(1000002)&&!Copies(1000003)&&!Copies(1000004),
        "timed, retired, unsaved and other categories stay lost, a kill stack comes back once");
    auto worn=Abilities(50);worn.push_back({9500000,10,-1.f,4,0x10});worn.push_back({9500000,10,-1.f,4});
    Death(worn);Check(put==std::vector<U32>{9500000},"a talisman's own row is not a pick");
    worn=Abilities(49);worn.push_back({9500000,10,-1.f,4,0x10});worn.push_back({9500000,10,-1.f,4});
    Death(worn);Check(put.empty()&&Copies(9500000)==1,"its saved copy already stands for the pick");
    refuse=true;Death(many);Check(put.size()==2&&kept.size()==50,"a refused write is not repeated");refuse=false;
    Death(many,0x66ECD4);Check(put.empty(),"remote rebuild untouched");
    Begin({},{},50);list=many;put.clear();Lay(list);quest::atHub=true;
    kill_stack::Around(imageBase+kill_stack::localReturn,player,pos,rot,1,0,ListOriginal,ListExact,Emit);Check(put.empty(),"roundtable untouched");quest::atHub=false;
    Begin({},{},50);list=many;put.clear();Lay(list);switchDuring=1;
    kill_stack::Around(imageBase+kill_stack::localReturn,player,pos,rot,1,0,ListOriginal,ListExact,Emit);Check(put.empty(),"changed hero untouched");
    Begin({},{},50);list=many;put.clear();Lay(list);Set(pool+0x38,pool);
    kill_stack::Around(imageBase+kill_stack::localReturn,player,pos,rot,1,0,ListOriginal,ListExact,Emit);Check(put.empty(),"a broken list is never replayed");
    std::vector<Row> wide=Abilities(50+200);Death(wide);Check(put.size()==kill_stack::Overflow::capacity,"bounded");
    printf("KILL_STACK_OVERFLOW_PASS|slots=50|past_only|copies|timed_retired_unsaved_skipped|remote_hub_hero_cycle\n");
}
inline void KeepCases();
inline int Run(){
    const UP oldBase=imageBase;
    auto* memory=static_cast<U8*>(VirtualAlloc(nullptr,0x4000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if(!memory)return 1;
    imageBase=reinterpret_cast<UP>(memory);
    const bool oldInstalled=installed.exchange(true),oldFault=faulted.exchange(false);
    const bool hub=quest::atHub.load(),entered=quest::hubMapEntered.load();
    world=imageBase+0x20000;data=imageBase+0x50000;player=imageBase+0x60000;
    mgr=imageBase+0x70000;saved=imageBase+0x80000;mapObj=imageBase+0x90000;
    Set(imageBase+0x3C078D0,imageBase+0x10000);Set(imageBase+0x10008,data);
    Set(imageBase+0x3C0F0A8,world);Set(imageBase+quest::kHubWorldMapRva,mapObj);
    Set(player+0x5A0,data);Set(player+0x190,mgr);Set(mgr+0x10,player);
    Check(!async_log::Observation("KILL_STACK_RESPAWN|chain=%s"),"production log retained");
    for(U32 n:{1u,57u,100u}){
        for(U32 native:{0u,n,n-1,1u,std::min(100u,n+1)}){
            Levels prior{n,n,n},post{native,native,native};
            const bool full=native!=n;
            Begin(prior,post,full?50u:3u,full?Levels{}:prior);
            Call();
            Check(reports==3&&writes==(native<n?3u:0u),"three chains restore only shortfall");
            for(std::size_t i=0;i<3;++i){
                const auto& r=record[i];
                Check(r.before==n&&r.native==native&&r.finalLevel==int(std::max(n,native))&&
                    r.attempted==(native<n)&&observed[i]==std::max(n,native),"tier, first kill and cap");
                Check(r.used==(full?50:3)&&r.saved==(full?0:int(n)),"prior saved slots survived consumption");
                Check(submitted[i]==(native<n?n:0u),"exact tier ID");
            }
            printf("KILL_STACK_CASE|all_three|before=%u|native=%u|final=%u|writes=%u|used10=%d|saved=%d\n",
                   n,native,observed[0],writes,record[0].used,record[0].saved);
        }
    }
    Begin({1,57,100},{1,0,56},50,{1,0,56});Call();
    Check(observed==Levels{1,57,100}&&submitted==Levels{0,57,100}&&record[0].saved==1&&
          record[1].saved==0&&record[2].saved==56&&strcmp(record[1].evidence,"full_missing")==0,"mixed three");
    Begin({57,0,0},{0,1,0},49);Call();
    Check(observed==Levels{57,1,0}&&reports==1&&record[0].used==49&&
        strcmp(record[0].evidence,"missing_with_space")==0,"49 and only original owner");
    Begin({57,0,0},{},50);Set(data+0x700,UP(0));Call();
    Check(record[0].used==-1&&record[0].saved==-1&&observed[0]==57,"missing diagnostics cannot lose tier");
    Begin({57,0,0},{},50);switchDuring=5;Call();
    Check(record[0].finalLevel==0&&writes==1,"failed native write never logged as successful");
    Begin({57,0,0},{},50);Set(player+0x738,U8(0));Call();Inert("rescue");
    Begin({57,0,0},{23,0,0},1,{23,0,0});Call(0x66ECD4);Inert("remote_path");
    Begin({57,0,0},{23,0,0},1,{23,0,0});Call(0);Inert("load_same_run");
    Check(observed[0]==23,"load obeys save");
    Begin({57,0,0},{},50);quest::atHub=true;Call();Inert("settlement");
    Begin({57,0,0},{},50);Set(mapObj+0x2C,lottery::kHubMap);Call();Inert("training");
    Begin({57,0,0},{},50);Set(world+0x174E8,player+0x1000);Call();Inert("nonlocal_actor");
    Begin({57,0,0},{},50);switchDuring=1;Call();Inert("hero_changed");
    Begin({57,0,0},{},50);switchDuring=2;Call();Inert("handle_changed");
    Begin({57,0,0},{},50);switchDuring=3;Call();Inert("settlement_during_rebuild");
    Begin({57,0,0},{},50);switchDuring=4;Call();Inert("unloaded");
    Begin({57,0,0},{},50);status=0;Call();Inert("rebuild_failed");
    Begin({57,0,0},{},50);Set(mgr+0x638,mgr+0x600);Call();Inert("cycle");
    Begin({},{},50);Call();Inert("new_run_same_addresses");
    OverflowCases();
    KeepCases();
    quest::atHub=hub;quest::hubMapEntered=entered;installed=oldInstalled;faulted=oldFault;
    imageBase=oldBase;VirtualFree(memory,0,MEM_RELEASE);
    printf("KILL_STACK_SELFTEST_PASS|cases=%u|checks=%u|production_readers|simulated_native_endpoints|NOT_GAMEPLAY\n",cases,checks);
    return 0;
}
} // namespace kill_stack_test
