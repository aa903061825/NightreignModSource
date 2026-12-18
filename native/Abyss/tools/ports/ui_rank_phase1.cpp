// Author result-page geometry, fade timing, rank artwork and gauge presentation retained.
bool AbyssUI::FrameRankPage(bool show,float dt,ImDrawList* dl,ImVec2 screen) {
    using namespace abyss_rank;
    dt=std::min(dt,.1f);pageT_=std::clamp(pageT_+(show?dt/.25f:-dt/.25f),0.f,1.f);
    if(show)pageLife_+=dt;else if(pageT_<=0)pageLife_=0;
    if(pageT_<=0||!dl)return false;
    if(show&&resultOn_)resultLife_=std::max(resultLife_,100.f);
    BeginCanvas(dl,screen);const float a=Ease(pageT_),L=pageLife_;
    RankResult r=page_;if(!havePage_){r={};r.layers=layers;r.before=r.after=points[0];r.settled=false;}
    const float x0=596,y0=400,x1=1324,y1=650,fe=60;
    const ImU32 solid=Tint(1,1,5,a),clear=Tint(1,1,5,0);
    dl_->AddRectFilled(g.P(x0,y0),g.P(x1,y1),solid);
    dl_->AddRectFilledMultiColor(g.P(x0-fe,y0),g.P(x0,y1),clear,solid,solid,clear);
    dl_->AddRectFilledMultiColor(g.P(x1,y0),g.P(x1+fe,y1),solid,clear,clear,solid);
    dl_->AddRectFilledMultiColor(g.P(x0,y1),g.P(x1,y1+14),solid,solid,clear,clear);
    Text(body_,30,617,404,Alpha(C_TEXT,a),"深渊的进行度",0,0,1,false);
    const uint64_t delta=r.after>=r.before?r.after-r.before:0;
    const float k=r.settled?Ease(std::clamp((L-.4f)/1.3f,0.f,1.f)):1.f;
    const uint64_t shown=k>=1?r.after:r.before+static_cast<uint64_t>(static_cast<long double>(delta)*k);
    const bool walkerShown=k>=1?r.walkerAfter:r.walkerBefore;
    const int tier=Tier(shown,walkerShown),lv=Level(shown),lo=LevelFloor(lv),hi=LevelCeil(lv);
    LevelIcon(tier,684,528,150,a);Text(bold_,24,684,606,Alpha(tier==kWalkerTier?C_ABYSS:C_TEXT,a),TierLabel(tier).c_str(),.5f);
    char line[128];sprintf_s(line,"本局 Lv %d · 难度点数 %d",abyss::DifficultyLevel(r.layers),abyss::DifficultyPoints(r.layers));
    Text(body_,21,787,481,Alpha(C_DIM,a),line);
    const float bx0=787,bx1=1288,by=536;
    const float fraction=tier==kWalkerTier?1.f:std::clamp(float(shown-uint64_t(lo))/float(std::max(1,hi-lo)),0.f,1.f);
    dl_->AddRectFilled(g.P(bx0,by),g.P(bx1,by+8),Tint(40,36,70,.95f*a));
    if(fraction>0)dl_->AddRectFilledMultiColor(g.P(bx0,by),g.P(bx0+(bx1-bx0)*fraction,by+8),Tint(120,90,255,a),Tint(200,160,255,a),Tint(200,160,255,a),Tint(120,90,255,a));
    sprintf_s(line,"+ %llu",static_cast<unsigned long long>(delta));Text(body_,30,bx1,439,Alpha(r.settled?C_ABYSS:C_DIM,a),line,1);
    if(tier==kWalkerTier)sprintf_s(line,"%llu · 深渊漫步者",static_cast<unsigned long long>(shown));
    else sprintf_s(line,"%llu  /  %d",static_cast<unsigned long long>(shown),hi);
    Text(body_,28,bx1,561,Alpha(C_TEXT,a),line,1);
    const char* note=!r.settled?"未读取到完整远征结果，本次积分未结算":r.victory?"胜利积分已结算":"失败或中途退出，积分不变";
    if(k>=1&&r.walkerAfter&&!r.walkerBefore)note="解锁 · 深渊漫步者";
    Text(body_,18,bx0,611,Alpha(r.settled?C_ABYSS:C_COST,a),note);
    return true;
}
bool AbyssUI::FrameResult(float dt,ImDrawList* dl,ImVec2 screen) {
    if(!resultOn_)return false;
    dt=std::min(dt,.1f);resultLife_+=dt;
    constexpr float hold=8.5f;
    resultT_=std::clamp(resultLife_<hold?resultT_+dt/.4f:resultT_-dt/.6f,0.f,1.f);
    if(resultLife_>=hold&&resultT_<=0){resultOn_=false;return false;}
    if(!dl)return true;
    BeginCanvas(dl,screen);using namespace abyss_rank;
    const RankResult& r=result_;const float a=Ease(resultT_),L=resultLife_;
    const float x=540,y=64,w=840,h=206;
    dl_->AddRectFilled(g.P(x+8,y+8),g.P(x+w-8,y+h-8),Tint(6,6,14,.94f*a));
    Img9("MENU_In_bg_17",x,y,w,h,Tint(255,255,255,a),70,.5f);
    const float tx=x+190;
    Text(bold_,30,tx,y+24,Alpha(C_TEXT,a),r.victory?"深渊 · 胜利":r.abandoned?"深渊 · 远征结束":"深渊 · 远征结束");
    char line[128];sprintf_s(line,"本局 Lv %d · %s",abyss::DifficultyLevel(r.layers),!r.settled?"结果未结算":r.victory?"获得深渊积分":"失败与退出不扣分");
    Text(body_,20,tx,y+70,Alpha(C_DIM,a),line);
    const uint64_t delta=r.after>=r.before?r.after-r.before:0;
    const float k=r.settled?Ease(std::clamp((L-.6f)/1.3f,0.f,1.f)):0.f;
    const uint64_t shown=k>=1?r.after:r.before+static_cast<uint64_t>(static_cast<long double>(delta)*k);
    if(r.settled){sprintf_s(line,"+%llu",static_cast<unsigned long long>(delta));Text(bold_,48,x+w-48,y+24,Alpha(C_ABYSS,a),line,1);}
    const bool walkerShown=k>=1?r.walkerAfter:r.walkerBefore;
    LevelIcon(Tier(shown,walkerShown),x+96,y+h/2,150,a);
    DepthGauge(tx,y+117,w-190-48,shown,walkerShown,a);
    if(r.settled&&Tier(r.after,r.walkerAfter)>Tier(r.before,r.walkerBefore)&&k>=1){
        const float f=std::clamp((L-2.f)/.5f,0.f,1.f),cy=y+h+18;
        dl_->AddRectFilledMultiColor(g.P(x+120,cy),g.P(x+w/2,cy+46),Tint(6,6,14,0),Tint(6,6,14,.85f*a*f),Tint(6,6,14,.85f*a*f),Tint(6,6,14,0));
        dl_->AddRectFilledMultiColor(g.P(x+w/2,cy),g.P(x+w-120,cy+46),Tint(6,6,14,.85f*a*f),Tint(6,6,14,0),Tint(6,6,14,0),Tint(6,6,14,.85f*a*f));
        const auto text=r.walkerAfter?std::string("解锁 · 深渊漫步者"):std::string("等级提升 · ")+TierLabel(Tier(r.after,false));
        Text(bold_,28,x+w/2,cy+6,Alpha(C_ABYSS,a*f),text.c_str(),.5f);
    }
    return true;
}
