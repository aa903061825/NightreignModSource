// Included only by EFFECTS_SELF_TEST with the synthetic PARAM tables and live family slots.
void TestCategories(const auto& shoot){
    const int beforeChecks=checks;
    Reset(0,0);ResetTags();
    FakeWrapper one{},many{},trail{};
    uint8_t refs[2*kMultiStride]{};
    constexpr uint32_t tint=0x804020ffu;
    MakeWrapper(one,0,42,tint,kWrapperLive);MakeWrapper(many,1,43,tint,kWrapperLive);MakeWrapper(trail,2,44,tint,kWrapperLive);
    *reinterpret_cast<uint8_t**>(many.bytes+kWrapperRef)=refs;
    *reinterpret_cast<uint8_t**>(many.bytes+kWrapperRef+8)=refs+sizeof(refs);
    void* previous[]={bulletResult,chrResult,hitResult,multiResult,traceResult};
    bulletResult=chrResult=hitResult=one.bytes;multiResult=many.bytes;traceResult=trail.bytes;
    int team[10]{},self[10]{},off[10]{};
    int fx=6789;void* out=nullptr;uint8_t record[kHitSource+8]{};
    auto set=[&](){Check(SetEffectCategories(team,self,10)==0,"matrix: valid input");};
    auto clear=[&](){memset(team,0,sizeof(team));memset(self,0,sizeof(self));};
    auto shot=[&](FakeEntity& b){HookBullet(&b,&out,&fx,nullptr,nullptr);};
    auto spark=[&](FakeEntity& src,bool second){
        *reinterpret_cast<void**>(record+kHitSource)=&src;
        (second?HookHit2:HookHit)(nullptr,&out,nullptr,fx,nullptr,record);
    };
    auto body=[&](FakeEntity& actor){HookChr(nullptr,&out,&actor,&fx,nullptr);};
    auto model=[&](FakeEntity& actor,bool trace){
        auto* m=*reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(&actor)+kChrModel);
        if(trace)HookTrace(nullptr,&out,m,nullptr,1,nullptr);
        else HookMulti(nullptr,&out,m,nullptr,1,nullptr,0);
    };
    auto colour=[](const float* rgba,int pct){
        const float k=1.f-pct/100.f;
        return Near(rgba[0],k)&&Near(rgba[1],32.f/255*k)&&Near(rgba[2],64.f/255*k)&&Near(rgba[3],pct==100?0.f:128.f/255);
    };

    // A bad first call cannot claim the settings, discard a legacy mask or reset a fade.
    SetEffectSources(2,1);SetEffectOptions(2,1,60,40);
    Check(SetEffectCategories(nullptr,self,10)==-1&&SetEffectCategories(team,nullptr,10)==-1&&
          SetEffectCategories(team,reinterpret_cast<const int*>(0x10),10)==-1,"matrix: null/unreadable columns");
    Check(!categoryMode&&sourceMask[ProducerTeammate]==2&&fadePct[ProducerLocal]==40,"matrix: invalid leaves legacy intact");
    SetEffectOptions(2,1,0,0);
    team[0]=1;self[9]=90;set();
    Check(categoryMode&&!SourceMasksOn()&&hideLevel[ProducerTeammate]==2&&hideLevel[ProducerLocal]==1,"matrix: replaces old masks, preserves throttling");
    const int logged=categoryLogCount;
    set();
    Check(categoryLogCount==logged&&strstr(lastCategoryLog,"|team=passive:1,spell:0")&&strstr(lastCategoryLog,"|self=")&&
          strstr(lastCategoryLog,",trace:90"),"matrix: change only, both columns logged");
    for(int n:{-1,0,9,11})Check(SetEffectCategories(off,off,n)==-1,"matrix: wrong count");
    for(int bad:{-1,91,95,99,101,256}){
        team[0]=50;self[9]=bad;
        Check(SetEffectCategories(team,self,10)==-1&&SetEffectCategories(self,team,10)==-1,"matrix: invalid final cell in either column");
    }
    Check(categoryLogCount==logged&&categoryPct[ProducerTeammate][1]==1&&categoryPct[ProducerLocal][10]==90&&
          activeMask==(1|512),"matrix: no partial publication");
    SetEffectOptions(0,0,0,0);

    // Run the actual creator and update hooks. Each row has a contrasting neighbouring row and opposite column.
    const uint64_t enemyShooter=enemyBullet.shooter;
    for(int i=0;i<10;++i)for(bool own:{false,true})for(int pct:{50,85,100}){
        clear();
        int* selected=own?self:team;int* opposite=own?team:self;
        selected[i]=pct;selected[(i+1)%10]=pct==100?50:100;
        opposite[i]=pct==100?85:0;
        set();
        for(bool localSide:{false,true}){
            const Producer column=localSide?ProducerLocal:ProducerTeammate;
            const int value=localSide==own?pct:opposite[i];
            const unsigned category=i+1;
            auto verify=[&](int& calls,void* expected,auto create){
                const int before=calls;
                const LONG hidden=categoryHidden[column][category],faded=categoryFaded[column][category];
                out=reinterpret_cast<void*>(0x77);paintCount=0;
                create();
                for(auto* w:{one.bytes,many.bytes,trail.bytes})ForgetBody(w);   // the three objects stand for new ones every time (living ones: TestLiveBodies)
                Check(out==(value==100?nullptr:expected)&&calls==before+(value!=100),"matrix: correct native creation/skip");
                Check(categoryHidden[column][category]==hidden+(value==100),"matrix: hidden counted by column and row");
                if(value==0||value==100){
                    Check(!tagCount&&categoryFaded[column][category]==faded,"matrix: original/hidden has no tag or fade");
                    return;
                }
                TagEntry t{};
                Check(TagGet(out,t)&&t.producer==column&&t.category==category,"matrix: correct owner and category at creation");
                HookUpdate(out,nullptr,nullptr,nullptr);HookUpdate(out,nullptr,nullptr,nullptr);
                Check(paintCount==(out==many.bytes?4:2)&&colour(paints[0].rgba,value)&&colour(paints[paintCount-1].rgba,value),
                      "matrix: linear RGB, native alpha, all refs, no accumulated attenuation");
                Check(categoryFaded[column][category]==faded+1,"matrix: first live fade counted once");
                TagErase(out);
            };
            auto& actor=i==6?kin[localSide?0:1][1]:(localSide?local:mate);
            auto& b=i==6?enemyBullet:(localSide?localBullet:mateBullet);
            if(i==6)enemyBullet.shooter=actor.handle;
            switch(i){
                case 0:shoot(b,3001,7000,-1);break;       // inherited SpEffect
                case 1:shoot(b,4001,-1,-1);break;         // spell child, graph only
                case 2:shoot(b,2001,5100,-1);break;
                case 3:shoot(b,6000,-1,9002);break;       // skill outranks Magic
                case 4:shoot(b,8500,7100,-1);break;
                case 5:shoot(b,4001,-1,-1,-1,300);break;  // split throw outranks spell graph
                case 6:shoot(b,4000,-1,9000);break;       // family outranks spell
                case 7:shoot(b,1000,5000,-1);break;
            }
            if(i<=7){
                verify(bulletCalls,bulletResult,[&](){shot(b);});
                verify(hitCalls,hitResult,[&](){spark(b,false);});
                verify(hit2Calls,hitResult,[&](){spark(b,true);});
            }
            if(i==6||i==7){
                verify(hitCalls,hitResult,[&](){spark(actor,false);});
                verify(hit2Calls,hitResult,[&](){spark(actor,true);});
            }
            if(i==6||i==8){
                verify(chrCalls,chrResult,[&](){body(actor);});
                verify(multiCalls,multiResult,[&](){model(actor,false);});
            }
            if(i==6||i==9)verify(traceCalls,traceResult,[&](){model(actor,true);});
            enemyBullet.shooter=enemyShooter;
        }
    }
    LogCategories(false);
    Check(strstr(lastCategoryLog,"CATEGORIES|counts=hidden/faded|team=passive:3/9,spell:3/9")&&
          strstr(lastCategoryLog,"|self=passive:3/9")&&strstr(lastCategoryLog,"family:8/24,normal:5/15,body:2/6,trace:1/3"),
          "matrix: settings order and per-wrapper periodic counters");

    // Different classifications of the same anonymous row; changing a cell updates a live tagged effect.
    clear();self[0]=50;team[7]=100;self[8]=100;set();
    shoot(localBullet,8000,-1,-1);shoot(mateBullet,8000,-1,-1);
    shot(mateBullet);Check(!out,"matrix: anonymous teammate shot = normal");
    shot(localBullet);Check(out==one.bytes&&IsTagged(out),"matrix: own fallback = passive, ignores nested body hide");
    for(int v:{85,100,0}){
        self[0]=v;set();paintCount=0;HookUpdate(one.bytes,nullptr,nullptr,nullptr);
        Check(paintCount==1&&colour(paints[0].rgba,v),"matrix: live category retint, hide or restore");
    }
    Check(!tagCount,"matrix: restored wrapper retires");
    SourceMaps* live=sourceLive;sourceLive=nullptr;
    shot(mateBullet);Check(out==one.bytes&&!tagCount,"matrix: no maps does not mean normal");
    spark(mate,false);Check(!out,"matrix: melee works before maps");
    body(local);Check(!out,"matrix: own body works before maps");
    clear();team[6]=85;set();RefreshSources();
    body(kin[1][0]);Check(IsTagged(out)&&!sourceLive&&!BulletMasksOn(),"matrix: family fade needs no source maps");
    TagErase(out);sourceLive=live;

    // Hazard exemption, NPCs, neutral objects, unknown shooters and models.
    FakeEntity unknown{bulletVtable,0x30000010};unknown.shooter=0xffffffff;
    for(int value:{85,100}){
        for(int j=0;j<10;++j)team[j]=self[j]=value;
        set();
        for(int hazard:{kThunderWarningSfx,kThunderBoltSfx}){
            fx=hazard;shot(localBullet);Check(out==one.bytes&&!tagCount,"matrix: thunder exempt");
        }
        fx=6789;
        shot(enemyBullet);Check(out==one.bytes&&!tagCount,"matrix: enemy bullet");
        shot(unknown);Check(out==one.bytes&&!tagCount,"matrix: unresolved shooter");
        spark(object,true);Check(out==one.bytes&&!tagCount,"matrix: neutral hit");
        body(invader);Check(out==one.bytes&&!tagCount,"matrix: outsider body");
        model(invader,false);Check(out==many.bytes&&!tagCount,"matrix: outsider multi");
        model(invader,true);Check(out==trail.bytes&&!tagCount,"matrix: outsider trail");
    }
    clear();team[1]=100;set();SetEffectOptions(2,2,0,0);
    shoot(mateBullet,4000,-1,9000);shot(mateBullet);Check(!out,"matrix: explicit hide first");
    team[1]=50;set();shot(mateBullet);Check(out==one.bytes&&IsTagged(out),"matrix: hide spent no throttle slot");
    TagErase(out);shot(mateBullet);Check(!out&&!tagCount,"matrix: same-id throttle still applies to fade");
    body(local);body(local);Check(out==one.bytes&&!tagCount,"matrix: self body unaffected by throttle");
    Check(SetEffectSources(2,0)==1&&!categoryMode,"matrix: legacy source setter restores legacy mode");
    SetEffectOptions(0,0,40,0);shot(mateBullet);Check(!out,"matrix: legacy mask beats global fade");
    SetEffectSources(0,0);shot(mateBullet);paintCount=0;HookUpdate(out,nullptr,nullptr,nullptr);
    Check(paintCount==1&&Near(paints[0].rgba[0],sqrtf(.6f))&&Near(paints[0].rgba[3],128.f/255*sqrtf(.6f)),"matrix: legacy RGBA unchanged");
    TagErase(out);

    Reset(0,0);ResetTags();SetEffectOptions(0,0,0,0);clear();set();
    const LONG samplesBefore=sampleCount;
    const auto builds=sourceBuilds;
    Check(!Active()&&!ModelActive()&&!familyEnabled&&!BulletMasksOn(),"matrix: all idle");
    RefreshSources();shot(mateBullet);body(local);spark(mateBullet,false);spark(mate,true);model(mate,false);model(local,true);
    HookUpdate(out,nullptr,nullptr,nullptr);
    LONG total=0;
    for(auto& p:stats)for(auto& path:p)for(auto& n:path)total+=n;
    Check(!total&&!tagCount&&!paintCount&&sampleCount==samplesBefore&&sourceBuilds==builds,"matrix: all off bypasses decisions, sampling and paint");
    SetEffectSources(0,0);
    bulletResult=previous[0];chrResult=previous[1];hitResult=previous[2];multiResult=previous[3];traceResult=previous[4];
    printf("PASS %d category checks (10 rows, both columns, six creators)\n",checks-beforeChecks);
}

// The gold of the executor's peace: made while everything is shown, hidden from the settings page while it is still alive.
void TestLiveBodies(){
    const int beforeChecks=checks;
    Reset(0,0);ResetTags();SetEffectOptions(0,0,0,0);
    FakeWrapper gold{},one{},matesGold{};
    uint8_t refs[7*kMultiStride]{},mateRefs[2*kMultiStride]{};
    constexpr uint32_t tint=0x804020ffu;
    MakeWrapper(gold,1,9780094,tint,kWrapperLive);MakeWrapper(matesGold,1,9780094,tint,kWrapperLive);MakeWrapper(one,0,42,tint,kWrapperLive);
    *reinterpret_cast<uint8_t**>(gold.bytes+kWrapperRef)=refs;*reinterpret_cast<uint8_t**>(gold.bytes+kWrapperRef+8)=refs+sizeof(refs);
    *reinterpret_cast<uint8_t**>(matesGold.bytes+kWrapperRef)=mateRefs;*reinterpret_cast<uint8_t**>(matesGold.bytes+kWrapperRef+8)=mateRefs+sizeof(mateRefs);
    void* previous[]={chrResult,multiResult,traceResult,bulletResult};
    int team[10]{},self[10]{};int fx=9780094;void* out=nullptr;
    auto body=[&](int pct){self[8]=pct;Check(SetEffectCategories(team,self,10)==0,"live body: valid input");};
    auto multi=[&](FakeEntity& actor,void* result){multiResult=result;HookMulti(nullptr,&out,*reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(&actor)+kChrModel),nullptr,7,nullptr,0);};
    auto chr=[&](FakeEntity& actor,void* result){chrResult=result;HookChr(nullptr,&out,&actor,&fx,nullptr);};
    auto update=[&](FakeWrapper& w){paintCount=0;HookUpdate(w.bytes,nullptr,nullptr,nullptr);return paintCount;};
    auto lit=[&](float k){return Near(paints[0].rgba[0],k)&&Near(paints[0].rgba[1],32.f/255*k)&&Near(paints[0].rgba[2],64.f/255*k);};
    body(0);
    multi(local,gold.bytes);chr(local,one.bytes);multi(mate,matesGold.bytes);multi(invader,matesGold.bytes);
    Check(bodyCount==2&&!tagCount&&!update(gold)&&!update(one),"live body: only own effects remembered, nothing painted while shown");
    body(100);
    Check(tagCount==2&&bodyAdopted==2&&!IsTagged(matesGold.bytes),"live body: hiding adopts the living ones, never a teammate's");
    Check(update(gold)==7&&lit(0.f)&&paints[6].rgba[0]==0.f&&paints[6].rgba[3]==0.f,"live body: every copy goes dark");
    Check(update(one)==1&&lit(0.f)&&!update(matesGold),"live body: single slot dark, teammate's gold untouched");
    const int before=multiCalls;out=reinterpret_cast<void*>(0x77);multi(local,gold.bytes);
    Check(!out&&multiCalls==before,"live body: later ones are not created");
    body(0);
    Check(update(gold)==7&&lit(1.f)&&Near(paints[0].rgba[3],128.f/255)&&!IsTagged(gold.bytes),"live body: showing again restores the native light");
    body(85);
    Check(IsTagged(gold.bytes)&&update(gold)==7&&lit(.15f),"live body: faint works on the same living effect");
    body(100);Check(update(gold)==7&&lit(0.f)&&bodyAdopted==3,"live body: hidden again without a second tag");
    // Gone or changed at the same address: never painted.
    body(0);update(gold);update(one);
    HookDtor<1>(gold.bytes,1);Check(bodyCount==1,"live body: destroyed effect forgotten");
    *reinterpret_cast<int32_t*>(one.bytes+kWrapperEffectId)=43;
    body(100);Check(!tagCount&&!update(one)&&!update(gold),"live body: reused address or other id is left alone");
    HookDtor<0>(one.bytes,1);Check(!bodyCount,"live body: list empty");
    // The same address handed to somebody else's effect without a destructor call: no longer ours.
    body(0);*reinterpret_cast<int32_t*>(one.bytes+kWrapperEffectId)=42;chr(local,one.bytes);Check(bodyCount==1,"live body: remembered again");
    chr(mate,one.bytes);Check(!bodyCount,"live body: address taken by a teammate's effect is dropped");
    body(100);Check(!tagCount&&!update(one),"live body: the new owner keeps its light");
    // Bullets' inner character slot is not a body effect; creations without the fade hooks are not remembered.
    body(0);*reinterpret_cast<int32_t*>(one.bytes+kWrapperEffectId)=42;
    ++bulletDepth;chr(local,one.bytes);--bulletDepth;Check(!bodyCount,"live body: nested bullet effect ignored");
    fadeReady=0;chr(local,one.bytes);Check(!bodyCount,"live body: needs the destructor hook");fadeReady=1;
    chr(local,nullptr);Check(!bodyCount,"live body: failed creation ignored");
    // More living effects than the list holds: bounded, the newest are kept.
    static FakeWrapper many[kBodyMax+5]{};
    for(auto& w:many){MakeWrapper(w,0,42,tint,kWrapperLive);chr(local,w.bytes);chr(local,w.bytes);}
    Check(bodyCount==static_cast<LONG>(kBodyMax),"live body: bounded, no duplicates");
    body(100);
    Check(tagCount==static_cast<LONG>(kBodyMax)&&IsTagged(many[kBodyMax+4].bytes)&&update(many[kBodyMax+4])==1&&lit(0.f),"live body: newest adopted");
    for(auto& w:many)HookDtor<0>(w.bytes,1);
    Check(!bodyCount&&!tagCount,"live body: all released");
    body(0);SetEffectSources(0,0);Reset(0,0);ResetTags();
    chrResult=previous[0];multiResult=previous[1];traceResult=previous[2];bulletResult=previous[3];
    printf("PASS %d live body checks\n",checks-beforeChecks);
}
