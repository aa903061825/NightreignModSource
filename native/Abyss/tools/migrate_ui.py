"""Preserve the author's canvas, art helpers, sortie focus and departure animation; replace phase-1 content."""
from pathlib import Path
import argparse,hashlib,json,re
import cpp_edit as cpp

SORTIE_DRAW=r'''
    Img("MENU_In_Line_00",kNatRowX,top-6*k,kNatRowW,4,Tint(255,255,255,.35f*a));
    const float ry=rowY(0),cy=ry+rowH/2,h=Ease(rowT_[0]);
    Img3H("MENU_In_bg_31",kNatRowX,ry,kNatRowW,rowH,Tint(255,255,255,.9f*a),8,0,431,70,30,60);
    dl_->PushClipRect(g.P(kNatRowX,ry),g.P(kNatRowX+kNatRowW,ry+rowH),true);
    ImgCentered("MENU_In_Motif_07",300,cy,.42f*k,Tint(170,120,255,(.25f+.45f*h)*a));
    if(h>0){
        const float br=.85f+.15f*sinf(time_*2.6f);
        Img3H("MENU_In_Cursor_19",kNatRowX,ry,kNatRowW,rowH,Tint(170,140,255,.85f*h*br*a),21,21,883,119,30,30);
        Img("MENU_In_Cursor_21",kNatRowX-10,ry-4*k,kNatRowW+20,rowH+8*k,Tint(255,255,255,.8f*h*a));
    }
    Emblem(392,cy,33*std::max(k,.7f),0,time_,a);
    dl_->PopClipRect();
    Text(body_,textPx,kNatTextX,cy-textPx*.73f,Alpha(C_TEXT,a),"深渊");
    char badge[96];sprintf_s(badge,"Lv %d",abyss::DifficultyLevel(layers));
    if(failT_>0)sprintf_s(badge,"出击未完成，请重试");
    else if(toastT_>0)sprintf_s(badge,"层数已保存");
    Text(body_,17,kNatRowX+kNatRowW-12,cy-12,Alpha(failT_>0?C_COST:C_ABYSS,a),badge,1);
    if(f<=0)return;
    if(rowsShown>0&&onLast){const float ly=kNatRowY0+kNatRowStep*(rowsShown-1)-kNatRowH/2;dl_->AddRectFilled(g.P(kNatRowX,ly),g.P(kNatRowX+kNatRowW,ly+kNatRowH),Tint(4,4,10,.6f*f));}
    const float px=kNatPanelX,py=kNatPanelY;
    dl_->AddRectFilled(g.P(px-2,py-2),g.P(px+kNatPanelW+2,py+kNatPanelH+2),Tint(7,7,14,f));
    ImgCentered("MENU_In_Motif_07",px+kNatPanelW*.62f,py+170,.95f,Tint(170,130,255,.45f*f));
    Img("MENU_In_Line_00",px+18,py+50,kNatPanelW-36,4,Tint(255,255,255,.7f*f));
    Img("MENU_In_Line_00",px+18,py+kNatPanelH-4,kNatPanelW-36,4,Tint(255,255,255,.5f*f));
    Text(body_,26,px+36,py+12,Alpha(C_TEXT,f),"深渊");
    ImgCentered("MENU_In_Motif_08",px+kNatPanelW-52,py+28,.32f,Tint(200,170,255,f));
    Emblem(px+80,py+113,54,0,time_,f);
    DepthGauge(px+140,py+100,kNatPanelW-200,points[0],walker[0],f);
    char line[128];sprintf_s(line,"本局 Lv %d · 难度点数 %d · 下一级 %d",abyss::DifficultyLevel(layers),abyss::DifficultyPoints(layers),abyss::NextDifficultyThreshold(abyss::DifficultyPoints(layers)));
    Text(body_,22,px+36,py+195,Alpha(C_ABYSS,f),line);
    RewardLines(px+36,py+233,kNatPanelW-72,19,f,layers);
    const char* status=st.effectsFailed?"参数准备失败，请查看日志后重试。":!st.effectsReady?"正在定位深夜参数。":"按下确定键调整层数，确认后将直接出击。";
    Text(body_,18,px+36,py+321,Alpha(st.effectsFailed||!st.effectsReady?C_COST:C_BLUE,f),status,0,kNatPanelW-72,1.35f);
    dl_->AddRectFilled(g.P(70,kNatHintTop),g.P(600,1046),Tint(5,5,10,f));
    dl_->AddRectFilledMultiColor(g.P(600,kNatHintTop),g.P(800,1046),Tint(5,5,10,f),Tint(5,5,10,0),Tint(5,5,10,0),Tint(5,5,10,f));
    float hx=96,hy=1015;
    auto hint=[&](const char* keySprite,const char* padGlyph,const char* label){
        if(padHints_){const float r=14;dl_->AddCircleFilled(g.P(hx+r,hy),r*s_,Tint(230,226,214,f),32);Text(bold_,18,hx+r,hy-13,Tint(20,20,26,f),padGlyph,.5f,0,1,false);hx+=2*r;}
        else{Img(keySprite,hx,hy-15,30,30,Tint(255,255,255,f));hx+=30;}
        Text(body_,24,hx+1,hy-17,Alpha(C_TEXT,f),":");hx+=TextW(body_,24,":")+3;
        Text(body_,24,hx,hy-17,Alpha(C_TEXT,f),label);hx+=TextW(body_,24,label)+16;
    };
    hint("KG_Key_F","A","调整层数");hint("KG_Key_Q","B","返回");
}
'''
BACKGROUND=r'''
void AbyssUI::DrawBackground(float a) {
    dl_->AddRectFilled({0,0},screen_,Tint(4,5,10,.92f*a));
    const Sprite& bg=sp_->Get("MENU_Cmn_bg_03");
    if(bg){const float k=std::max(screen_.x/bg.w,screen_.y/bg.h),w=bg.w*k,h=bg.h*k;
        dl_->AddImage(bg.tex,{(screen_.x-w)/2,(screen_.y-h)/2},{(screen_.x+w)/2,(screen_.y+h)/2},{0,0},{1,1},Tint(200,190,255,.85f*a));}
    const float br=.5f+.5f*sinf(time_*.6f);
    ImgCentered("MENU_In_Motif_07",1450,560,1.55f+.03f*br,Tint(190,150,255,(.30f+.12f*br)*a));
    ImgCentered("MENU_In_Motif_07",420,940,1.1f,Tint(120,110,255,.16f*a));
    for(int i=0;i<46;++i){const float seed=i*12.9898f;float rx=fmodf(sinf(seed)*43758.5453f,1.f);rx=rx<0?rx+1:rx;
        const float speed=14+22*fmodf(i*.618f,1.f),y=kH+40-fmodf(time_*speed+i*97.f,kH+80),x=rx*kW+18*sinf(time_*.4f+i);
        const float r=1.2f+1.8f*fmodf(i*.37f,1.f),tw=.35f+.65f*(.5f+.5f*sinf(time_*1.7f+i*2.1f));
        const ImU32 c=i%3==0?Tint(190,160,255,.55f*tw*a):Tint(150,185,255,.45f*tw*a);
        dl_->AddCircleFilled(g.P(x,y),r*s_*2.2f,Alpha(c,.18f),12);dl_->AddCircleFilled(g.P(x,y),r*s_,c,12);}
    const Sprite& gr=sp_->Get("MENU_Cmn_Gradation_00");
    if(gr){dl_->AddImage(gr.tex,{0,screen_.y-260*s_},{screen_.x,screen_.y},{0,.5f},{1,0},Tint(0,0,0,.85f*a));
        dl_->AddImage(gr.tex,{0,0},{screen_.x,200*s_},{0,0},{1,.5f},Tint(0,0,0,.55f*a));}
}
'''

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--author',type=Path,required=True);ap.add_argument('--work',type=Path,required=True);a=ap.parse_args()
    root=Path(__file__).resolve().parents[1]
    original=(a.author/'src/abyss_ui.cpp').read_text(encoding='utf-8-sig');text=original
    lo=text.index('struct Oath {');hi=text.index('constexpr float kW =',lo)
    text=text[:lo]+'''const char* const kModeName[kModeCount] = {"深渊"};
const char* const kModeLatin[kModeCount] = {"INTO THE ABYSS"};
const char* const kModeGo[kModeCount] = {"踏入深渊"};

'''+text[hi:]
    text=text.replace('kRowH = 74, kRowStep = 78','kRowH = 96, kRowStep = 108')
    text=text.replace('kListY = 214','kListY = 206').replace('kListY + 9 * kRowStep + 12','kListY + AbyssUI::kOptionCount * kRowStep + 62')
    text=re.sub(r'(?m)^constexpr ImU32 C_ASCETIC.*\n','',text)
    text=re.sub(r'(?m)^// \[AbyssWalk\].*\nstatic const wchar_t\* const kOathKey.*\n','',text)
    emblem=cpp.get(original,'void Emblem');emblem=emblem.replace('uint32_t oaths','uint32_t unused').replace(', bool ascetic = false','').replace('(void)oaths','(void)unused')
    lo=emblem.index('    if (ascetic)');hi=emblem.index('    float size =',lo)
    emblem=emblem[:lo]+'''    Glow(cx, cy, r * 1.05f, 50, 70, 200, (0.45f + 0.25f * pulse) * a);
    Glow(cx, cy, r * 0.55f, 110, 130, 255, (0.25f + 0.20f * pulse) * a);
'''+emblem[hi:]
    text=cpp.replace(text,'void Emblem',emblem)
    changes=[]
    for file in ('ui_phase1.cpp','ui_rank_phase1.cpp'):
        replacements=(root/'tools/ports'/file).read_text(encoding='utf-8')
        for m in re.finditer(r'(?m)^((?:void|bool|float) AbyssUI::\w+)\(',replacements):
            name=m.group(1);target='void AbyssUI::Toggle' if name=='void AbyssUI::Adjust' else name
            text=cpp.replace(text,target,cpp.get(replacements,name));changes.append(name)
    text=cpp.replace(text,'void AbyssUI::DrawBackground',BACKGROUND)
    entry=cpp.get(original,'void AbyssUI::FrameSortie')
    entry=entry[:entry.index('    // ---------------- the rows')]
    entry=entry.replace('if (!st.visible) {','if (!st.visible || !st.nighterReady || !st.deepNightConfirmed) {')
    lo=entry.index('    // Two rows under');hi=entry.index('    int rowsShown',lo)
    entry=entry[:lo]+'    // One added row, only after both Nighter and the native Deep Night target are confirmed.\n'+entry[hi:]
    lo=entry.index('    float rowH =');hi=entry.index('    const float k =',lo)
    entry=entry[:lo]+'''    float rowH = std::min(kNatRowH, kNatHintTop - top - 8), step = rowH;
'''+entry[hi:]
    entry=entry.replace('oath screen','layer screen').replace('oaths','layers')
    font_decl=re.search(r'(?m)^\s*(?:const )?float textPx = [^;]+;',cpp.get(original,'void AbyssUI::FrameSortie')).group(0)
    text=cpp.replace(text,'void AbyssUI::FrameSortie',entry+font_decl+'\n'+SORTIE_DRAW)
    depart=cpp.get(original,'bool AbyssUI::FrameDepart')
    depart=depart.replace('    int n = 0;\n    for (int i = 0; i < kOathCount; ++i) n += (oaths >> i) & 1;','    const int n = abyss::DifficultyPoints(layers);')
    depart=depart.replace('Emblem(cx, cy, r, oaths, time_ + L, t * e + t * (1 - e) * 0.6f, mode == kModeAscetic);','Emblem(cx, cy, r, 0, time_ + L, t * e + t * (1 - e) * 0.6f);')
    lo=depart.index('    for (int i = 0; i < kOathCount;');hi=depart.index('    const char* status =',lo)
    depart=depart[:lo]+'''    char tally[128];
    sprintf_s(tally, "本局 Lv %d · 难度点数 %d · 胜利积分 +%llu", abyss::DifficultyLevel(layers), n,
              static_cast<unsigned long long>(abyss::WinPoints(layers)));
    Text(body_, 24, cx, 850, Alpha(C_ABYSS, t), tally, 0.5f);
'''+depart[hi:]
    depart=depart.replace('oath tally','layer tally').replace('moment of the oath','moment of confirmation')
    text=cpp.replace(text,'bool AbyssUI::FrameDepart',depart)
    text=text.replace('between the 漫步深渊 and 深渊苦行 rows','reserved native row gap')
    for forbidden in ('kOath','OathsOf','kModeAscetic','chainRule','r.chain','AnnounceChain','C_ASCETIC','深渊苦行','遗物','禁制'):
        if forbidden in text:
            # Excluded author comments may remain near replaced functions; remove comment-only lines.
            text='\n'.join(line for line in text.split('\n') if not (line.lstrip().startswith('//') and forbidden in line))
        if forbidden in text:raise ValueError('Excluded UI logic survived: '+forbidden)
    (root/'src/abyss_ui.cpp').write_text(text,encoding='utf-8')
    protected=['gfx_dx12.cpp','gfx_dx12.h','overlay_core.cpp','overlay_core.h','hdr_composite.cpp','hdr_composite.h','game_probe.cpp','game_probe.h']
    unchanged={}
    for n in protected:
        if (a.author/'src'/n).exists():
            src=(a.author/'src'/n).read_bytes();dst=(root/'src'/n).read_bytes();assert src==dst,n
            unchanged[n]=hashlib.sha256(dst).hexdigest()
    (a.work/'ui-port-provenance.json').write_text(json.dumps({'authorSha256':hashlib.sha256(original.encode()).hexdigest(),
        'outputSha256':hashlib.sha256(text.encode()).hexdigest(),'protectedUnchanged':unchanged,
        'retained':['author image/text/9-slice helpers','native sortie focus and input handoff','native panel geometry',
                    'departure animation and transition state','rank artwork, frame and fades','font/sprite renderer'],
        'changedFunctions':changes},ensure_ascii=False,indent=2),encoding='utf-8')
    print('UI_PORT_OK chars='+str(len(text)))
if __name__=='__main__':main()
