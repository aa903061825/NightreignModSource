// NATIVE_SELFTEST only. Production list walk, run id, file and timing against fake local memory; only the exact restore is simulated.
namespace kill_stack_test {
inline unsigned keepObject{};
inline std::uint64_t keepNow{};
inline int __fastcall KeepExact(UP p,int id,float ratio){
    Check(p==player&&ratio==1.f,"keep uses the native exact restore");
    put.push_back(U32(id));kept.push_back({U32(id),10,-1.f,4});Lay(kept);return 0;
}
inline void Slots(const std::vector<Row>& rows){
    memset(reinterpret_cast<void*>(saved),0xff,0x300);unsigned n=0;
    for(const auto& r:rows)if(r.category==10&&n<50&&!(ability_save::filtered&&(r.marks&0x10)&&ability_roots::Shared(r.id))){Set(saved+(31+n)*8,r.id);++n;}
}
inline void Show(std::vector<Row> rows){kept=std::move(rows);Lay(kept);Slots(kept);}
inline void NewObject(){Set(player+8,handle+(++keepObject));}
inline void Run(std::uint64_t ms){for(std::uint64_t t=0;t<ms;t+=500){keepNow+=500;ability_keep::Tick(player,keepNow,KeepExact);Slots(kept);}}
inline std::vector<Row> Picks(unsigned n){std::vector<Row> v;for(unsigned i=0;i<n;++i)v.push_back({training_catalog::kAbilities[i],10,-1.f,4});return v;}
inline std::vector<Row> First(std::vector<Row> v,unsigned n){v.resize(std::min<std::size_t>(v.size(),n));return v;}
inline void Launch(U32 id,bool temporary=false){
    auto& rs=relic_sys::runsave::rs;rs={};rs.live=true;rs.liveAt=++keepNow;rs.provisional=temporary;relic_sys::peers::s.run=id;
}
inline void Restart(U32 id){ability_keep::s={};Launch(id);NewObject();put.clear();}
inline bool Kept(){ability_keep::File f;return ability_keep::Load(f);}
inline void KeepCases(){
    using namespace relic_sys;
    const auto oldRs=runsave::rs;const auto oldRun=peers::s.run;const bool oldSettled=run.settled;
    wchar_t oldPath[std::size(store.path)]{};wcscpy_s(oldPath,store.path);
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    wchar_t work[MAX_PATH+64]{};swprintf_s(work,L"%skeep-%lu",temp,GetCurrentProcessId());
    Check(CreateDirectoryW(work,nullptr)!=0,"keep test folder");swprintf_s(store.path,L"%s\\test.relics",work);
    Begin({},{},50);const UP hub=imageBase+0xA0000,health=hub+0x100;
    Set(player+0x1B8,hub);Set(hub,health);Set(health+8,player);Set(health+0x140,500);Set(health+0x144,900);
    run.settled=false;keepNow=1000000;ability_keep::s={};put.clear();

    const auto sixty=Picks(60),fifty=First(sixty,50);
    Launch(77);Show(sixty);Run(8000);
    Check(put.empty()&&ability_keep::s.keep.kinds==10&&Kept(),"ten rows past the slots are remembered and saved");
    NewObject();Show(fifty);Run(4000);Check(put.empty(),"waits for the new object to settle");
    Run(3000);Check(put.size()==10&&kept.size()==60,"a new character object gets them back");
    Run(40000);Check(put.size()==10&&ability_keep::s.keep.kinds==10,"once");

    Restart(0);Show(fifty);Run(20000);Check(put.empty(),"no run id yet, nothing happens");
    peers::s.run=77;Run(3000);Check(put.size()==10&&kept.size()==60,"a restarted game gets them back with the run id");
    Run(12000);Check(put.size()==10&&Kept(),"restart: once, file stays");
    Restart(0);runsave::rs.provisional=true;peers::s.run=555;Show(fifty);Run(30000);Check(put.empty(),"a temporary id is not the run");
    runsave::rs.provisional=false;peers::s.run=77;Run(3000);Check(put.size()==10,"late owner");

    Restart(78);Show(fifty);Run(20000);Check(put.empty(),"another run");
    Restart(77);Set(data+0xC7,U8(5));Show(fifty);Run(20000);Check(put.empty(),"another hero");Set(data+0xC7,U8(3));
    Restart(77);Show(sixty);Run(8000);
    {ability_keep::File f;Check(ability_keep::Load(f)&&f.run==77,"saved again");
     wchar_t p[1100]{};Check(ability_keep::Path(p),"path");
     auto write=[&]{const HANDLE h=CreateFileW(p,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);DWORD n=0;WriteFile(h,&f,sizeof f,&n,nullptr);CloseHandle(h);};
     const auto good=f;f.savedAt-=4*3600;f.sum=ability_keep::Sum(f);write();
     Restart(77);Show(fifty);Run(20000);Check(put.empty(),"older than three hours");
     f=good;f.list.past[0]^=1;write();Restart(77);Show(fifty);Run(20000);Check(put.empty(),"damaged file");
     f=good;write();}

    Restart(77);Show(First(sixty,20));Run(20000);Check(put.empty(),"a half filled table waits for the host's copy");
    Show(fifty);Run(1500);Check(put.size()==10&&kept.size()==60,"full table: at once");
    Restart(77);Show(First(sixty,20));Run(38000);Check(put.size()==10&&kept.size()==30,"never full: only the rows past the slots, after the wait");

    Restart(77);Show(sixty);Run(8000);put.clear();
    auto shorter=First(sixty,58);Show(shorter);Run(10000);Check(ability_keep::s.keep.kinds==10,"a short reset is not a loss");
    Show(sixty);Run(1000);Show(shorter);Run(14000);Check(ability_keep::s.keep.kinds==10,"the wait starts over");
    Run(3000);Check(ability_keep::s.keep.kinds==8,"a list that stays shorter is taken over");

    auto mixed=fifty;mixed.push_back({sixty[50].id,10,-1.f,4,0x10});mixed.push_back({123456,10,-1.f,4});mixed.push_back({sixty[51].id,10,-1.f,4});
    Restart(90);Show(mixed);Run(8000);Check(ability_keep::s.keep.kinds==1&&ability_keep::s.keep.id[0]==sixty[51].id,"equipment and other rows are left out");
    Set(health+0x140,0);Show(fifty);Run(30000);Check(ability_keep::s.keep.kinds==1,"nothing is read while dead");Set(health+0x140,500);
    NewObject();quest::atHub=true;Run(20000);Check(put.empty(),"roundtable");quest::atHub=false;
    Run(8000);Check(put.size()==1,"back in the run");

    {
        const auto wasChoices=ability_roots::choices;
        const auto wasInRun=ability_roots::inRun;
        ability_roots::inRun=true;ability_roots::choices={};
        auto blood=fifty; blood.push_back({8972240,10,-1.f,4});
        Restart(201);Show(blood);Run(8000);
        ability_roots::Acquired(player,8972240,selection_abi::goodsCategoryBits|8972240u,1,false);
        for(int i=0;i<3;++i){NewObject();Show(blood);Run(8000);}
        const auto count=ability_roots::choices.blood;
        printf("REVIEW65|blood|picked=1|live=%u|owned=%u|exact_calls=%zu\n",Copies(8972240),count,put.size());
        Check(count==1&&put.empty(),"rebind is not a blood pick"); // review65
        ability_roots::choices={};
        Restart(202);Show(sixty);Run(8000);
        NewObject();Show(fifty);Run(5500);const auto first=kept.size();
        NewObject();Show(fifty);Run(9000);
        printf("REVIEW65|rapid|first=%zu|second=%zu|calls=%zu\n",first,kept.size(),put.size());
        Check(first==60&&kept.size()==60&&put.size()==20,"second rebuild before recapture"); // review65

        Restart(203);Show(sixty);Run(8000);
        Restart(203);Show(fifty);Run(5000);Set(pool+0x38,pool);Run(500);
        const auto badCalls=put.size();
        Show(fifty);Run(10000);
        printf("REVIEW65|broken|bad_calls=%zu|after_readable=%zu\n",badCalls,kept.size());
        Check(!badCalls&&kept.size()==60,"unreadable post-list does not consume debt"); // review65

        Restart(204);Show(sixty);Run(8000);
        Restart(204);Show(fifty);Run(5000);
        ability_keep::Tick(player,keepNow+=500,+[](UP,int,float)->int{return -1;});
        Run(9000);
        printf("REVIEW65|refused|after_ready=%zu|calls=%zu\n",kept.size(),put.size());
        Check(kept.size()==60&&put.size()==10,"refused restore can recover after readback"); // review65

        auto pair=fifty;pair.push_back({8976070,10,-1.f,4});pair.push_back({8979000,10,-1.f,4});
        Restart(205);Show(pair);Run(8000);
        ability_roots::ExplicitlyRemoved(player,8976070);
        Show(fifty);Run(1500);NewObject();Show(fifty);Run(9000);
        printf("REVIEW65|removed|removed_row=%u|other=%u\n",Copies(8976070),Copies(8979000));
        Check(!Copies(8976070)&&Copies(8979000)==1,"no regrant after explicit removal"); // review65
        ability_roots::inRun=wasInRun;ability_roots::choices=wasChoices;
        Restart(206);Show(sixty);Run(8000);Restart(206);Show(First(sixty,20));Run(56000);
        ability_keep::File compact{}; const bool loaded=ability_keep::Load(compact);
        printf("REVIEW65|compact|now=%zu|disk=%u\n",kept.size(),loaded?compact.list.kinds:0u);
        Check(kept.size()==30&&(!loaded||!compact.list.kinds),"new native slots supersede old overflow"); // review65
        Restart(210);Show(sixty);Run(8000);
        Restart(210);Show(fifty);Run(5000);
        ability_keep::Tick(player,keepNow+=500,+[](UP p,int id,float factor)->int{
            return put.size()>=4?-1:KeepExact(p,id,factor);
        });
        Run(6000);
        printf("REVIEW65|partial|kept=%zu|issued=%zu|first_count=%u\n",kept.size(),put.size(),Copies(sixty[50].id));
        Check(kept.size()==60&&put.size()==10&&Copies(sixty[50].id)==1,"partial restore retries missing rows only"); // review65
        Restart(211);Show(sixty);Run(8000);
        Restart(211);Show(fifty);Run(5000);
        Set(data+0x700,UP{0});Run(36000);
        const auto blind=put.size();Set(data+0x700,saved);Run(6000);
        printf("REVIEW65|pgd|unreadable=%zu|after=%zu\n",blind,kept.size());
        Check(!blind&&kept.size()==60,"missing save page is not an empty table"); // review65
        Restart(212);runsave::rs.madeAlone=true;Show(sixty);Run(8000);
        ability_keep::File heldFile{};
        const bool soloStored=ability_keep::Load(heldFile)&&heldFile.run==212;
        NewObject();Show(fifty);Run(8000);
        printf("REVIEW65|solo|published=%u|stored=%d|rebound=%zu\n",runsave::PublishedRun(),int(soloStored),kept.size());
        Check(!soloStored&&kept.size()==60&&!runsave::PublishedRun(),"solo memory only");
        for(unsigned size:{50u,120u,250u}){
            Show(Picks(size));
            LARGE_INTEGER hz{},start{},end{};QueryPerformanceFrequency(&hz);QueryPerformanceCounter(&start);
            kill_stack::Overflow snap{};const auto owner=ability_roots::LocalOwner(player);
            for(unsigned loop=0;loop<1000;++loop){Check(kill_stack::Take(owner,snap),"scan");ability_keep::OnlyPool(snap);}
            QueryPerformanceCounter(&end);
            printf("REVIEW65|snapshot|rows=%u|kinds=%u|cut=%u|avg_us=%.3f\n",size,snap.kinds,snap.cut,
                1000.0*double(end.QuadPart-start.QuadPart)/double(hz.QuadPart));
        }
        {
            const bool beforeFilter=ability_save::filtered;ability_save::filtered=true;
            auto stacks=fifty;stacks.insert(stacks.begin(),{8450100,10,-1.f,4,0x10});
            Restart(305);Show(stacks);Run(8000);
            Check(!ability_keep::s.keep.kinds,"worn root takes no saved slot");
            stacks.push_back({8450100,10,-1.f,4});
            Show(stacks);Run(8000);
            Check(ability_keep::s.keep.kinds==1&&ability_keep::s.keep.id[0]==8450100,"picked ice over 50");
            stacks.pop_back();Restart(305);Show(stacks);Run(9000);
            Check(put.size()==1&&Copies(8450100)==2,"a worn root does not suppress the extra pick after reconnect");
            ability_save::filtered=beforeFilter;
        }
        Restart(207);Show(mixed);Run(8000);NewObject();Show(fifty);Run(8000);
    }
    run.settled=true;Run(1000);Check(!Kept()&&!ability_keep::s.keep.kinds,"gone with the settlement");
    NewObject();Run(20000);Check(put.size()==1,"nothing after the settlement");run.settled=false;
    runsave::rs.live=false;Run(1000);Check(!ability_keep::s.live,"gone with the run");

    wchar_t p[1100]{};if(ability_keep::Path(p))DeleteFileW(p);RemoveDirectoryW(work);
    wcscpy_s(store.path,oldPath);runsave::rs=oldRs;peers::s.run=oldRun;run.settled=oldSettled;ability_keep::s={};
    printf("ABILITY_KEEP_PASS|new_object|restart|late_owner|other_run_hero|stale_damaged|half_table|short_reset|equipment|settlement\n");
}
} // namespace kill_stack_test
