"""Apply the phase-1 review corrections; never writes the frozen package or author source."""
from pathlib import Path
import argparse, hashlib, json, shutil

def digest(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def edit(path, replacements, backup, audit):
    original=path.read_text(encoding='utf-8-sig'); text=original
    for old,new in replacements:
        if text.count(old)!=1: raise RuntimeError(f'{path.name}: expected one exact source block: {old[:90]!r}')
        text=text.replace(old,new,1)
    backup.mkdir(parents=True,exist_ok=True);shutil.copy2(path,backup/path.name)
    before=digest(path);path.write_text(text,encoding='utf-8')
    audit.append(dict(path=str(path),before=before,after=digest(path),edits=len(replacements)))

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--work',type=Path,required=True);a=ap.parse_args()
    root=Path(__file__).resolve().parents[1];src=root/'src';backup=a.work/'ui-refinement-backup';audit=[]
    edit(src/'abyss_ui.h',[
        ('#include "abyss_model.h"','#include "abyss_model.h"\n#include "abyss_input.h"'),
        ('int holdDirection_=0,holdFocus_=-1;float holdTime_=0,holdRepeat_=0;','abyss::LayerRepeat layerRepeat_;')],backup,audit)
    edit(src/'abyss_model.h',[
        ('#include "schema_fields.h"','#include "schema_fields.h"\n#include <limits>'),
        ('} // namespace abyss','''// The gameplay model above keeps the actual seven field values. The panel's
// "buildup" row instead shows incoming accumulation: invert a field when the
// depth-direction comparison established that higher means more resistance.
inline auto BuildupRates(const PanelStats& p) {
    auto rates=p.resistance;
    for(size_t i=0;i<rates.size();++i)
        if(p.resistanceDirection[i]>=0)
            rates[i]=rates[i]>0 ? 1.0/rates[i] : std::numeric_limits<double>::quiet_NaN();
    return rates;
}
} // namespace abyss''')],backup,audit)
    edit(src/'abyss_ui.cpp',[
        ('departOnCommit_=false;Load();visible_=true;closing_=false;','departOnCommit_=true;Load();visible_=true;closing_=false;'),
        ('dialog_=false;dialogT_=0;holdDirection_=0;holdTime_=holdRepeat_=0;','dialog_=false;dialogT_=0;layerRepeat_.Reset();'),
        ('                if(in.reset){layers[focus_]=0;fx_[focus_]=0;}\n',''),
        ('''                if(direction!=holdDirection_||holdFocus_!=focus_){holdDirection_=direction;holdFocus_=focus_;holdTime_=holdRepeat_=0;}
                if(direction){
                    holdTime_+=dt;
                    if(holdTime_>=.4f){holdRepeat_+=dt;if(holdRepeat_>=.10f){delta+=direction*((holdTime_>=1.f||in.shift)?5:1);holdRepeat_=0;}}
                }else holdTime_=holdRepeat_=0;
                Adjust(focus_,delta);
            }else{holdDirection_=0;holdTime_=holdRepeat_=0;}''','''                delta+=layerRepeat_.Tick(direction,focus_,in.shift,dt);
                if(in.reset){layers[focus_]=0;fx_[focus_]=0;layerRepeat_.Reset();}
                else Adjust(focus_,delta);
            }else layerRepeat_.Reset();'''),
        ('sprintf_s(title,"本局 Lv %d",level);sprintf_s(sub,"难度点数 %d  ·  下一级 %d",p,abyss::NextDifficultyThreshold(p));','sprintf_s(title,"难度 Lv.%d",level);sprintf_s(sub,"难度值 %d  ·  距下一档还差 %d",p,abyss::NextDifficultyThreshold(p)-p);'),
        ('Alpha(layers[i]?C_TEXT:C_DIM,a),"-",.5f);','Alpha(layers[i]?C_TEXT:C_DIM,a),"◀",.5f);'),
        ('Alpha(layers[i]<option.cap?C_TEXT:C_DIM,a),"+",.5f);','Alpha(layers[i]<option.cap?C_TEXT:C_DIM,a),"▶",.5f);'),
        ('''        sprintf_s(text,"每层%s +%.0f%%  ·  共 %u 层，%s +%.0f%%",type,o.perLayer*100,unsigned(layers[focus_]),type,o.perLayer*layers[focus_]*100);''','''        if(o.effect==abyss::Effect::Toughness||o.effect==abyss::Effect::Resistance){
            type=o.effect==abyss::Effect::Toughness?"受削韧":"异常积累";
            sprintf_s(text,"%s ÷(1 + %.2f × 层数) · %u 层总效果 ×%.2f",type,o.perLayer,unsigned(layers[focus_]),1.0/(1+o.perLayer*layers[focus_]));
        }else sprintf_s(text,"每层%s +%.0f%%  ·  共 %u 层，%s +%.0f%%",type,o.perLayer*100,unsigned(layers[focus_]),type,o.perLayer*layers[focus_]*100);'''),
        ('char line[180];sprintf_s(line,"本局难度  Lv %d",lv);','char line[180];sprintf_s(line,"难度 Lv.%d",lv);'),
        ('sprintf_s(line,"P = %d  /  下一等级 %d",p,next);Text(body_,20,x+w,199,Alpha(C_DIM,a),line,1);','sprintf_s(line,"难度值 %d  ·  距下一档还差 %d",p,next-p);Text(body_,18,x,229,Alpha(C_DIM,a),line);'),
        ('tx+12,252,.32f','tx+12,274,.32f'),
        ('Text(body_,19,tx+30,238,','Text(body_,19,tx+30,260,'),
        ('Text(body_,17,x,277,','Text(body_,17,x,294,'),
        ('const float y=307+i*38;','const float y=324+i*38;'),
        ('"第一日 / 第一夜"','"第一日"'),
        ('"第二日至最终夜"','"第二日 · 最终日"'),
        ('auto multi=[](double v){char b[64];snprintf(b,sizeof b,v>1000?"%.0f":"%.2f",v);return std::string(b);};','auto multi=[](double v){if(!std::isfinite(v))return std::string("--");char b[64];snprintf(b,sizeof b,"%.2f",v);return std::string(b);};'),
        ('const char* names[]={"生命","攻击（五属性）","削韧承受","异常抗性（七类）"};','const char* names[]={"生命","攻击","受削韧","异常积累"};'),
        ('range(first.resistance)','range(BuildupRates(first))'),
        ('range(late.resistance)','range(BuildupRates(late))'),
        ('"修正组 %d · 第三层源 %d · 削韧承受越低越坚韧"','"修正组 %d · 第三层源 %d · 受削韧 / 积累越低越强"'),
        ('departOnCommit_?"踏入深渊":"确定层数"','departOnCommit_?"出击":"确定层数"'),
        ('"本局 Lv %d · 难度点数 %d · 下一级 %d",abyss::DifficultyLevel(layers),abyss::DifficultyPoints(layers),abyss::NextDifficultyThreshold(abyss::DifficultyPoints(layers))','"难度 Lv.%d · 难度值 %d · 距下一档还差 %d",abyss::DifficultyLevel(layers),abyss::DifficultyPoints(layers),abyss::NextDifficultyThreshold(abyss::DifficultyPoints(layers))-abyss::DifficultyPoints(layers)')],backup,audit)
    # Use the same difficulty label in departure, result and HUD summaries.
    path=src/'abyss_ui.cpp';text=path.read_text(encoding='utf-8');text=text.replace('本局 Lv %d','难度 Lv.%d').replace('难度点数','难度值');path.write_text(text,encoding='utf-8');audit[-1]['after']=digest(path)
    (a.work/'ui-refinement.json').write_text(json.dumps(dict(status='SOURCE_UPDATED_PENDING_REBUILD',sources=audit,fixes=['exact difficulty label and next-threshold gap','true resistance-to-buildup presentation','exact 0.4 s + 1 s repeat timing','reset takes priority','triangle mouse controls','departure button matches live entry']),ensure_ascii=False,indent=2),encoding='utf-8')
    print('UI_SOURCE_REFINED',len(audit))
if __name__=='__main__':main()
