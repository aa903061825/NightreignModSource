"""Integrate a user-supplied UI without changing the phase-2A gameplay model.
All input files are read-only; adapted files and provenance are written locally.
"""
from pathlib import Path
import argparse, hashlib, json, shutil, re, difflib


def digest(p): return hashlib.sha256(p.read_bytes()).hexdigest()
def replace_once(text, old, new):
    if text.count(old) != 1: raise ValueError('UI source contract changed: '+old[:100])
    return text.replace(old,new,1)
def function_span(s, signature):
    start=s.index(signature); brace=s.index('{',start); level=0; quoted=None; comment=None; i=brace
    while i<len(s):
        c=s[i]; n=s[i:i+2]
        if comment=='line':
            if c=='\n': comment=None
        elif comment=='block':
            if n=='*/': comment=None;i+=1
        elif quoted:
            if c=='\\': i+=1
            elif c==quoted: quoted=None
        elif n=='//': comment='line';i+=1
        elif n=='/*': comment='block';i+=1
        elif c in ('"',"'"): quoted=c
        elif c=='{': level+=1
        elif c=='}':
            level-=1
            if level==0:return start,i+1
        i+=1
    raise ValueError('Unclosed function '+signature)

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--work',type=Path,required=True);a=p.parse_args()
    root=Path(__file__).resolve().parents[1];src=root/'src';out=a.work/'ui-integration';out.mkdir(parents=True,exist_ok=True)
    if (out/'integration.json').exists():raise ValueError('Integration already recorded; edit the maintained result rather than replaying')
    before=out/'source-before';before.mkdir(exist_ok=True)
    originals={}
    for f in ['abyss_ui.cpp','abyss_ui.h','preview_main.cpp','dll_main.cpp']:
        originals[f]=(src/f).read_text(encoding='utf-8-sig');shutil.copy2(src/f,before/f)
    protected=['abyss_tuning.h','abyss_model.h','abyss_protocol.h','param_patch.cpp','param_patch.h','abyss_native_menu.h','phase2_run_runtime.inc']
    unchanged={f:digest(src/f) for f in protected}
    inputs={f:digest(a.source/f) for f in ['abyss_ui.cpp','abyss_ui.h','preview_main.cpp','abyss-round2-preview.html']}
    ui=(a.source/'abyss_ui.cpp').read_text(encoding='utf-8-sig');hdr=(a.source/'abyss_ui.h').read_text(encoding='utf-8-sig');preview=(a.source/'preview_main.cpp').read_text(encoding='utf-8-sig')
    # Rendering-only compatibility projection: no signed protocol, new numbers, or
    # replacement effects are introduced. Both directions remain in the author's
    # rendering source but the unsupported boost half has zero capacity.
    ui=replace_once(ui,'#include "abyss_ui.h"','#include "abyss_ui.h"\n#include "abyss_ui_model.h"')
    for name in ['MinLayer','MaxLayer','OptionReward','RewardStep','kBoostDifficultyPerLayer','kOptions']:
        ui=ui.replace('abyss::'+name,'abyss_ui_model::'+name)
    ui=ui.replace('const auto& fo = kOptions[focus_];','const auto& fo = abyss_ui_model::kOptions[focus_];')
    ui=replace_once(ui,'bool IsSwitch(const abyss::Option& o)','bool IsSwitch(const abyss_ui_model::OptionView& o)')
    ui=replace_once(ui,'constexpr int kTabs = 2;','constexpr int kTabs = 3;')
    ui=ui.replace('// 敌人 / 玩家 (keep in sync with the array sizes in abyss_ui.h)','// 敌人 / 玩家 / 恩赐; presentation only, protocol indices unchanged')
    ui=replace_once(ui,'names[kTabs] = {"敌人", "玩家"}','names[kTabs] = {"敌人", "玩家", "恩赐"}')
    hdr=replace_once(hdr,'tabFocus_[2]{};std::array<std::vector<int>,2> tabItems_','tabFocus_[3]{};std::array<std::vector<int>,3> tabItems_')
    ui=ui.replace('layers[i]=int8_t(', 'layers[i]=uint8_t(')
    ui=replace_once(ui,'if (i<0||i>=kOptionCount) return;', 'if (i<0||i>=kOptionCount||!abyss_ui_model::Available(i)) return;')
    ui=replace_once(ui,'        layers[i]=uint8_t(std::clamp(_wtoi(value),abyss_ui_model::MinLayer(i),abyss_ui_model::MaxLayer(i)));','        layers[i]=uint8_t(abyss_ui_model::Available(i)?std::clamp(_wtoi(value),abyss_ui_model::MinLayer(i),abyss_ui_model::MaxLayer(i)):0);')
    ui=replace_once(ui,'if(cur>=0){','if(cur>=0&&abyss_ui_model::Available(focus_)){')
    ui=ui.replace('RewardMultiplier(layers)','RewardMultiplier(layers, false)').replace('abyss::RewardMultiplier(selected)','abyss::RewardMultiplier(selected, false)')
    ui=ui.replace('rp.boostLayers','rp.boons').replace('rp.weakenLayers','abyss_ui_model::PlayerLayers(layers)').replace('增强 %d 层','恩赐 %d 项')
    ui=ui.replace('Effect::PlayerAttack','Effect::BoonAttack').replace('Effect::PlayerHealth','Effect::BoonHealth').replace('Effect::PlayerDamageTaken','Effect::BoonDamageTaken')
    ui=ui.replace('case Effect::Flask:', 'case Effect::BoonFlask: case Effect::Flask:').replace('case Effect::Ultimate:', 'case Effect::BoonUltimate: case Effect::Ultimate:')
    ui=ui.replace('奖励 +%.1f%%','奖励 %+.1f%%').replace('下一层 +%.1f%%','下一层 %+.1f%%')
    ui=ui.replace('奖励倍率（积分、暗痕通用）','深渊积分倍率').replace('奖励倍率 ×%s（积分、暗痕通用）%s','积分倍率 ×%s%s')
    # Keep the unimplemented option visible and informative, but never let this
    # test candidate charge a boon cost for an effect that does not exist.
    ui=replace_once(ui,'        if (o.boostCap > 0) {\n            if (v < 0) {','        if (!abyss_ui_model::Available(focus_)) {\n            seg("尚未接入：精确 +20% 精力回复，当前不能启用", C_COST, 21);\n            cx=kListX+20; seg("不以固定加值替代；本项不改变奖励或难度", C_DIM, 17);\n        } else if (o.boostCap > 0) {\n            if (v < 0) {')
    # Replace only parser incompatibility; retain the supplied preview controls.
    os,oe=function_span(originals['preview_main.cpp'],'static bool ParsePreviewLayers(')
    ns,ne=function_span(preview,'static bool ParsePreviewLayers(')
    preview=preview[:ns]+originals['preview_main.cpp'][os:oe]+preview[ne:]
    # Keep the unsupported effect disabled in preview exactly as at runtime.
    preview=preview.replace('if(haveLayers)core.ui.layers=requestedLayers;','if(haveLayers){for(size_t i=0;i<requestedLayers.size();++i)if(!abyss_ui_model::Available(i))requestedLayers[i]=0;core.ui.layers=requestedLayers;}')
    preview=replace_once(preview,'#include "abyss_ui.h"','#include "abyss_ui.h"\n#include "abyss_ui_model.h"') if '#include "abyss_ui.h"' in preview else replace_once(preview,'#include "overlay_core.h"','#include "overlay_core.h"\n#include "abyss_ui_model.h"')
    dll=originals['dll_main.cpp'];start,end=function_span(dll,'static void PollInput(');body=dll[start:end]
    body=replace_once(body,"    const bool commit=edge('F'),reset=edge('R'),click=edge(VK_LBUTTON);", "    const bool commit=edge('F'),reset=edge('R'),click=edge(VK_LBUTTON);\n    const bool catPrev=edge('Z')|edge(VK_PRIOR),catNext=edge('C')|edge(VK_NEXT);")
    body=replace_once(body,'        in.leftHeld=held(VK_LEFT)', '        in.catPrev=catPrev;in.catNext=catNext;\n        in.leftHeld=held(VK_LEFT)')
    body=replace_once(body,'    static WORD prior=0;XINPUT_STATE state{};', '    static WORD prior=0;static bool priorLT=false,priorRT=false;XINPUT_STATE state{};')
    body=replace_once(body,'{prior=0;return;}', '{prior=0;priorLT=priorRT=false;return;}')
    body=replace_once(body,'    WORD now=state.Gamepad.wButtons;', '    WORD now=state.Gamepad.wButtons;\n    const bool lt=state.Gamepad.bLeftTrigger>128,rt=state.Gamepad.bRightTrigger>128;')
    body=replace_once(body,'        if(now!=prior&&now)in.padActive=true;', '        in.catPrev|=lt&&!priorLT;in.catNext|=rt&&!priorRT;\n        if((now!=prior&&now)||(lt&&!priorLT)||(rt&&!priorRT))in.padActive=true;')
    body=replace_once(body,'    prior=now;', '    prior=now;priorLT=lt;priorRT=rt;')
    dll=dll[:start]+body+dll[end:]
    mapped={'abyss_ui.cpp':ui,'abyss_ui.h':hdr,'preview_main.cpp':preview,'dll_main.cpp':dll}
    for f,t in mapped.items():
        (src/f).write_text(t,encoding='utf-8',newline='\n')
        (out/(f+'.diff')).write_text(''.join(difflib.unified_diff(originals[f].splitlines(True),t.splitlines(True),fromfile='before/'+f,tofile='after/'+f)),encoding='utf-8')
    assert all(digest(src/f)==sha for f,sha in unchanged.items())
    assert all(digest(a.source/f)==sha for f,sha in inputs.items())
    report={'status':'INTEGRATED_BUILD_PENDING','sourceDirectory':str(a.source),'sourceHashes':inputs,'outputHashes':{f:digest(src/f) for f in mapped},'gameplayModelUnchanged':unchanged,'categories':3,'options':21,'protocolPayloadBits':127,'originalFilesUnchanged':True,'nativeEntryMode':'phase1-overlay-fallback','deepNightProvider':'Nighter-fallback','gameLaunched':False}
    (out/'integration.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'status':report['status'],'categories':3,'options':21,'unchangedGameModel':True,'report':str(out/'integration.json')}))
if __name__=='__main__':main()
