// Content/interaction replacements for the authorized author's canvas and animation framework.
// This file is merged by migrate_ui.py; it is not a separate rendering implementation.
void AbyssUI::Load() {
    if (ini_.empty()) return;
    for (size_t i=0;i<abyss::kOptionCount;++i) {
        wchar_t key[32]; swprintf_s(key,L"Layer%zu",i);
        layers[i]=uint8_t(std::clamp(int(GetPrivateProfileIntW(L"EldenNRAbyss",key,0,ini_.c_str())),0,int(abyss::kOptions[i].cap)));
    }
}
void AbyssUI::Save() {
    if (ini_.empty()) return;
    for (size_t i=0;i<abyss::kOptionCount;++i) {
        wchar_t key[32],value[16];swprintf_s(key,L"Layer%zu",i);swprintf_s(value,L"%u",unsigned(layers[i]));
        WritePrivateProfileStringW(L"EldenNRAbyss",key,value,ini_.c_str());
    }
}
void AbyssUI::Open(int) {
    if (visible_&&!closing_) return;
    departOnCommit_=false;Load();visible_=true;closing_=false;
    if (openT_<=0) {time_=0;focusY_=-1;}
    dialog_=false;dialogT_=0;holdDirection_=0;holdTime_=holdRepeat_=0;
}
void AbyssUI::Adjust(int i,int delta) {
    if (i<0||i>=kOptionCount) return;
    const auto next=uint8_t(std::clamp(int(layers[i])+delta,0,int(abyss::kOptions[i].cap)));
    if(next!=layers[i]) {layers[i]=next;fx_[i]=0;}
}
void AbyssUI::Frame(const UiInput& in,float dt,ImDrawList* dl,ImVec2 screen) {
    if(!visible_)return;
    dt=std::min(dt,.1f);time_+=dt;for(float& f:fx_)f+=dt;
    openT_=std::clamp(openT_+(closing_?-dt/.22f:dt/.35f),0.f,1.f);
    if(closing_&&openT_<=0){visible_=false;closing_=false;Load();return;}
    dialogT_=std::clamp(dialogT_+(dialog_?dt/.18f:-dt/.15f),0.f,1.f);
    BeginCanvas(dl,screen);
    if(in.mouse.x>=0)mouseV_={(in.mouse.x-off_.x)/s_,(in.mouse.y-off_.y)/s_};
    if(in.up||in.down||in.left||in.right||in.confirm||in.back||in.commit||in.reset||in.coarseLeft||in.coarseRight)padHints_=in.padActive;
    else if(in.mouseMoved||in.click||in.wheel)padHints_=false;
    if(!closing_){
        if(dialog_){
            if(in.left||in.up)dialogFocus_=0;if(in.right||in.down)dialogFocus_=1;
            const bool first=Hit(mouseV_,700,612,240,58),second=Hit(mouseV_,980,612,240,58);
            if(in.mouseMoved){if(first)dialogFocus_=0;if(second)dialogFocus_=1;}
            if(in.back)dialog_=false;
            else if(in.confirm||in.commit||(in.click&&(first||second))){
                if(in.click)dialogFocus_=first?0:1;
                if(dialogFocus_==0){Save();if(onCommit)onCommit(layers);committed_=true;if(departOnCommit_){departing_=true;departLife_=departHold_=0;}dialog_=false;Close();}
                else dialog_=false;
            }
        }else{
            if(in.up)focus_=std::max(0,focus_-1);if(in.down)focus_=std::min(kOptionCount,focus_+1);
            int hover=-1;for(int i=0;i<kOptionCount;++i)if(Hit(mouseV_,kListX,kListY+i*kRowStep,kListW,kRowH))hover=i;
            if(Hit(mouseV_,kListX,kBtnY,kListW,kBtnH))hover=kOptionCount;
            if(in.mouseMoved&&hover>=0)focus_=hover;
            if(in.click&&hover>=0)focus_=hover;
            int delta=0;
            if(focus_<kOptionCount){
                if(in.left)delta-=in.shift?5:1;if(in.right)delta+=in.shift?5:1;
                if(in.coarseLeft)delta-=5;if(in.coarseRight)delta+=5;
                if(in.click&&hover==focus_){
                    const float y=kListY+focus_*kRowStep;
                    if(Hit(mouseV_,kListX+kListW-174,y+9,52,39))delta-=in.shift?5:1;
                    if(Hit(mouseV_,kListX+kListW-60,y+9,52,39))delta+=in.shift?5:1;
                }
                if(hover==focus_&&in.wheel)delta+=in.wheel;
                if(in.reset){layers[focus_]=0;fx_[focus_]=0;}
                const int direction=int(in.rightHeld)-int(in.leftHeld);
                if(direction!=holdDirection_||holdFocus_!=focus_){holdDirection_=direction;holdFocus_=focus_;holdTime_=holdRepeat_=0;}
                if(direction){
                    holdTime_+=dt;
                    if(holdTime_>=.4f){holdRepeat_+=dt;if(holdRepeat_>=.10f){delta+=direction*((holdTime_>=1.f||in.shift)?5:1);holdRepeat_=0;}}
                }else holdTime_=holdRepeat_=0;
                Adjust(focus_,delta);
            }else{holdDirection_=0;holdTime_=holdRepeat_=0;}
            if(in.commit||in.confirm||(in.click&&hover==kOptionCount)){dialog_=true;dialogFocus_=0;}
            if(in.back)Close();
        }
    }
    const float a=Ease(openT_);
    DrawBackground(a);DrawHeader(a);DrawList(a);DrawDetail(a);DrawButton(a);DrawFooter(a);
    if(dialogT_>0)DrawDialog();
}
void AbyssUI::DrawHeader(float a) {
    const float slide=(1-a)*-20;
    Img("MENU_TopBg",-off_.x/s_,0,screen_.x/s_,102,Tint(255,255,255,.9f*a));
    Img("MENU_In_Title_00",60,18+slide,956*.92f,224*.92f,Tint(190,170,255,.95f*a));
    Text(bold_,54,122,44+slide,Alpha(C_TEXT,a),"深渊");
    Spaced(body_,15,126,120+slide,Alpha(C_GOLD,.85f*a),"INTO THE ABYSS",6.5f);
    char title[96],sub[96];const int p=abyss::DifficultyPoints(layers),level=abyss::DifficultyLevel(p);
    sprintf_s(title,"本局 Lv %d",level);sprintf_s(sub,"难度点数 %d  ·  下一级 %d",p,abyss::NextDifficultyThreshold(p));
    Text(bold_,38,1810,45+slide,Alpha(C_ABYSS,a),title,1);
    Text(body_,20,1810,99+slide,Alpha(C_DIM,a),sub,1);
    Img("MENU_In_Line_02",96,146,1728,1728*96.f/1840.f,Tint(170,180,220,.75f*a));
}
void AbyssUI::DrawList(float a) {
    Text(body_,20,kListX+14,175,Alpha(C_GOLD,a),"选择层数");
    Text(body_,17,kListX+kListW-10,178,Alpha(C_DIM,a),"每格 5 层 · 可逐层调整",1);
    const float target=kListY+std::min(focus_,kOptionCount-1)*kRowStep;
    if(focusY_<0)focusY_=target;focusY_+=(target-focusY_)*.25f;
    for(int i=0;i<kOptionCount;++i){
        const auto& option=abyss::kOptions[i];const float y=kListY+i*kRowStep;
        const bool focused=focus_==i;const float flash=std::max(0.f,1-fx_[i]/.25f);
        Img3H("MENU_In_bg_31",kListX,y,kListW,kRowH,Tint(255,255,255,.78f*a),8,0,431,70,30,60);
        if(focused){Img3H("MENU_In_Cursor_19",kListX-3,focusY_-2,kListW+6,kRowH+4,Tint(170,140,255,.65f*a),21,21,883,119,30,30);}
        Text(bold_,27,kListX+26,y+10,Alpha(focused?C_TEXT:C_DIM,a),option.name);
        Text(body_,16,kListX+350,y+19,Alpha(C_GOLD,.85f*a),abyss::PeriodLabel(option.period));
        const float arrowL=kListX+kListW-174,arrowR=kListX+kListW-60;
        Text(bold_,30,arrowL+26,y+9,Alpha(layers[i]?C_TEXT:C_DIM,a),"-",.5f);
        Text(bold_,30,arrowR+26,y+9,Alpha(layers[i]<option.cap?C_TEXT:C_DIM,a),"+",.5f);
        char number[48];sprintf_s(number,"%u",unsigned(layers[i]));
        Text(bold_,30,kListX+kListW-91,y+8,Alpha(layers[i]?C_ABYSS:C_DIM,a),number,.5f);
        const float bx=kListX+27,by=y+61,bw=kListW-54,gap=7;
        const int segments=(int(option.cap)+4)/5;
        const float sw=(bw-gap*(segments-1))/segments;
        for(int j=0;j<segments;++j){
            const float x=bx+j*(sw+gap),fraction=std::clamp((float(layers[i])-j*5)/5.f,0.f,1.f);
            dl_->AddRectFilled(g.P(x,by),g.P(x+sw,by+10),Tint(49,47,68,.92f*a));
            if(fraction>0)dl_->AddRectFilledMultiColor(g.P(x,by),g.P(x+sw*fraction,by+10),Tint(118,99,212,a),Tint(189,156,255,a),Tint(189,156,255,a),Tint(118,99,212,a));
            if(flash>0&&fraction>0)dl_->AddRect(g.P(x-1,by-1),g.P(x+sw,by+11),Tint(224,211,255,flash*a));
        }
    }
    if(focus_<kOptionCount){
        const auto& o=abyss::kOptions[focus_];char text[224];
        const char* type=o.effect==abyss::Effect::Health?"生命":o.effect==abyss::Effect::Attack?"攻击":o.effect==abyss::Effect::Toughness?"坚韧":"异常抗性";
        sprintf_s(text,"每层%s +%.0f%%  ·  共 %u 层，%s +%.0f%%",type,o.perLayer*100,unsigned(layers[focus_]),type,o.perLayer*layers[focus_]*100);
        Text(body_,21,kListX+20,kListY+kOptionCount*kRowStep+2,Alpha(C_TEXT,a),text);
        sprintf_s(text,"每层暗痕 / 积分倍率 +%.0f%% / +%.0f%%（各选项相乘）",o.murkPerLayer*100,o.pointsPerLayer*100);
        Text(body_,17,kListX+20,kListY+kOptionCount*kRowStep+32,Alpha(C_DIM,a),text);
    }
}
void AbyssUI::DrawDetail(float a) {
    using namespace abyss;
    const float x=kDetX+30,w=kDetW-60;
    dl_->AddRectFilled(g.P(kDetX,kDetY),g.P(kDetX+kDetW,kDetY+kDetH),Tint(8,8,19,.76f*a));
    Img9("MENU_In_bg_17",kDetX,kDetY,kDetW,kDetH,Tint(255,255,255,.85f*a),70,.5f);
    const int p=DifficultyPoints(layers),lv=DifficultyLevel(p),next=NextDifficultyThreshold(p);
    char line[180];sprintf_s(line,"本局难度  Lv %d",lv);
    Text(bold_,29,x,190,Alpha(C_ABYSS,a),line);
    sprintf_s(line,"P = %d  /  下一等级 %d",p,next);Text(body_,20,x+w,199,Alpha(C_DIM,a),line,1);
    for(int i=0;i<5;++i){
        const float tx=x+i*(w/5);const bool on=p>=kDifficultyThresholds[i];
        ImgCentered(on?"MENU_In_Circle_01":"MENU_In_Circle_00",tx+12,252,.32f,Tint(on?205:130,on?175:130,255,a));
        sprintf_s(line,"%d",kDifficultyThresholds[i]);Text(body_,19,tx+30,238,Alpha(on?C_ABYSS:C_DIM,a),line);
    }
    Text(body_,17,x,277,Alpha(C_GOLD,a),"难度奖励预览 · 本阶段均未接入");
    for(int i=0;i<5;++i){
        const float y=307+i*38;const bool on=p>=kDifficultyThresholds[i];
        sprintf_s(line,"Lv %d",i+1);Text(bold_,19,x,y,Alpha(on?C_ABYSS:C_DIM,a),line);
        Text(body_,18,x+66,y,Alpha(on?C_TEXT:C_DIM,a),kDifficultyRewards[i],0,w-68,1.1f);
    }
    Img("MENU_In_Line_00",x,505,w,3,Tint(210,210,235,.55f*a));
    Text(bold_,22,x,523,Alpha(C_GOLD,a),"敌人强度");
    Text(body_,16,x+w,527,Alpha(C_DIM,a),"普通基准 = 1.00",1);
    const float c1=x+365,c2=x+w;
    Text(body_,18,c1,561,Alpha(C_BLUE,a),"第一日 / 第一夜",1);
    Text(body_,18,c2,561,Alpha(C_BLUE,a),"第二日至最终夜",1);
    if(!baseline.ready){Text(body_,20,x,610,Alpha(C_COST,a),"等待读取深夜第三层参数");}
    else{
        const PanelStats first=ScalePanel(baseline,layers,false),late=ScalePanel(baseline,layers,true);
        auto multi=[](double v){char b[64];snprintf(b,sizeof b,v>1000?"%.0f":"%.2f",v);return std::string(b);};
        auto range=[&](const auto& values){const auto [lo,hi]=std::minmax_element(values.begin(),values.end());return std::abs(*hi-*lo)<.0001?multi(*lo):multi(*lo)+"~"+multi(*hi);};
        const char* names[]={"生命","攻击（五属性）","削韧承受","异常抗性（七类）"};
        const std::string v1[]={multi(first.health),range(first.attack),multi(first.toughness),range(first.resistance)};
        const std::string v2[]={multi(late.health),range(late.attack),multi(late.toughness),range(late.resistance)};
        for(int i=0;i<4;++i){const float y=598+i*38;Text(body_,20,x,y,Alpha(C_TEXT,a),names[i]);Text(bold_,23,c1,y-2,Alpha(C_TEXT,a),v1[i].c_str(),1);Text(bold_,23,c2,y-2,Alpha(C_ABYSS,a),v2[i].c_str(),1);}
        sprintf_s(line,"修正组 %d · 第三层源 %d · 削韧承受越低越坚韧",baseline.correctionGroup,baseline.sourceRow);
        Text(body_,15,x,754,Alpha(C_DIM,a),line);
    }
    RewardLines(x,791,w,20,a,layers);
    DepthGauge(x,894,w,points[0],walker[0],a);
}
void AbyssUI::DrawButton(float a) {
    const bool focused=focus_==kOptionCount;
    Img3H("MENU_In_bg_31",kListX,kBtnY,kListW,kBtnH,Tint(255,255,255,.9f*a),8,0,431,70,30,60);
    if(focused)Img3H("MENU_In_Cursor_19",kListX-4,kBtnY-4,kListW+8,kBtnH+8,Tint(170,140,255,.9f*a),21,21,883,119,30,30);
    Text(bold_,30,kListX+kListW/2,kBtnY+10,Alpha(C_TEXT,a),departOnCommit_?"踏入深渊":"确定层数",.5f);
}
void AbyssUI::DrawFooter(float a) {
    const char* text=padHints_?"方向键 ±1    LB / RB ±5    Y 归零    A 确定    B 返回":"← → ±1    Shift ±5    R 归零    滚轮 ±1    Enter 确定    Esc 返回";
    Text(body_,20,116,1012,Alpha(C_DIM,a),text);
    Text(body_,16,1808,1015,Alpha(C_DIM,a),"长按 0.4 秒连调 · 1 秒后每次 5 层",1);
}
void AbyssUI::DrawDialog() {
    const float a=Ease(dialogT_);dl_->AddRectFilled({0,0},screen_,Tint(0,0,6,.65f*a));
    dl_->AddRectFilled(g.P(568,366),g.P(1352,724),Tint(9,9,20,.97f*a));
    Img9("MENU_In_bg_17",550,350,820,390,Tint(255,255,255,a),70,.5f);
    Text(bold_,32,960,402,Alpha(C_TEXT,a),departOnCommit_?"踏入深渊？":"保存本次层数？",.5f);
    char b[128];sprintf_s(b,"本局 Lv %d · 难度点数 %d",abyss::DifficultyLevel(layers),abyss::DifficultyPoints(layers));
    Text(body_,24,960,465,Alpha(C_ABYSS,a),b,.5f);
    sprintf_s(b,"胜利获得 %llu 深渊积分 · 失败与退出不扣分",static_cast<unsigned long long>(abyss::WinPoints(layers)));
    Text(body_,21,960,511,Alpha(C_DIM,a),b,.5f);
    for(int i=0;i<2;++i){const float x=700+i*280;Img3H("MENU_In_bg_31",x,612,240,58,Tint(255,255,255,a),8,0,431,70,30,60);if(dialogFocus_==i)Img3H("MENU_In_Cursor_19",x-3,609,246,64,Tint(175,150,255,.8f*a),21,21,883,119,30,30);Text(body_,26,x+120,622,Alpha(C_TEXT,a),i?"取消":"确定",.5f);}
}
void AbyssUI::DrawLocked(float) {}
void AbyssUI::DepthGauge(float x,float y,float w,uint64_t pts,bool walkerTier,float a) {
    using namespace abyss_rank;
    const int lv=Level(pts),lo=LevelFloor(lv),hi=LevelCeil(lv);walkerTier=walkerTier||ReachesWalker(pts);
    const float fraction=walkerTier?1.f:std::clamp(float(pts-uint64_t(lo))/float(std::max(1,hi-lo)),0.f,1.f);
    dl_->AddRectFilled(g.P(x,y),g.P(x+w,y+8),Tint(40,36,70,.9f*a));
    if(fraction>0)dl_->AddRectFilledMultiColor(g.P(x,y),g.P(x+w*fraction,y+8),Tint(120,90,255,a),Tint(200,160,255,a),Tint(200,160,255,a),Tint(120,90,255,a));
    LevelIcon(Tier(pts,walkerTier),x+17,y+33,46,a);
    const auto title=TierLabel(Tier(pts,walkerTier));Text(bold_,21,x+46,y+15,Alpha(C_TEXT,a),title.c_str());
    char b[96];sprintf_s(b,"积分 %llu",static_cast<unsigned long long>(pts));Text(body_,19,x+46,y+44,Alpha(C_ABYSS,a),b);
    if(walkerTier)sprintf_s(b,"深渊漫步者已解锁");else sprintf_s(b,"下一级 %d",hi);
    Text(body_,17,x+w,y+18,Alpha(C_DIM,a),b,1);
}
float AbyssUI::RewardLines(float x,float y,float w,float px,float a,const abyss::Layers& selected) {
    char b[160];const double murk=abyss::RewardMultiplier(selected,true),pointsRate=abyss::RewardMultiplier(selected,false);
    char m[32],p[32];sprintf_s(m,murk>1000?"%.0f":"%.2f",murk);sprintf_s(p,pointsRate>1000?"%.0f":"%.2f",pointsRate);
    sprintf_s(b,"暗痕倍率 ×%s  ·  %s",m,murkConnected?"已接入":"暗痕倍率未接入");
    Text(body_,px,x,y,Alpha(murkConnected?C_GOLD:C_COST,a),b,0,w);
    sprintf_s(b,"积分倍率 ×%s  ·  胜利 +%llu",p,static_cast<unsigned long long>(abyss::WinPoints(selected)));
    Text(body_,px,x,y+31,Alpha(C_ABYSS,a),b,0,w);
    return 66;
}
bool AbyssUI::FrameHud(const HudState& hud,float dt,ImDrawList* dl,ImVec2 screen) {
    dt=std::min(dt,.1f);hudT_=std::clamp(hudT_+(hud.show?dt/.25f:-dt/.3f),0.f,1.f);
    if(hudT_<=0||!dl)return false;BeginCanvas(dl,screen);const float a=Ease(hudT_);
    Emblem(1787,191,25,0,time_,a);
    char b[96];sprintf_s(b,hud.client?"跟随主机 · Lv %d":"深渊 · Lv %d",abyss::DifficultyLevel(hud.layers));
    Text(body_,21,1748,177,Alpha(C_ABYSS,a),b,1);
    return true;
}
