"""Generate a hash-bound SourceDispatchAudit profile for Ghostflame R2 routing.
Reuses the maintained branch-contract mocks; executes the actual request decoder,
callback, common dispatcher, point selector and event wrapper. No game I/O runs.
"""
from pathlib import Path
import argparse,hashlib,json
from SourceFunctionPatch import parse
from skill_branch_contract import SETUP
NAMES=['GetAttackRequest','ExecAttack','ArtsCommonFunction','GetSwordArtsRequestNew','SetSwordArtsPointInfo','SetStormRulerArtsPointInfo','ExecEventAllBody','SwordArtsOneShot_onUpdate']
CASES=r'''
-- Hand/style enum numbers are isolated mock identities, not an engine ABI claim.
-- Both orderings are exercised because GetAttackRequest contains a threshold.
local oldEnv=env
function env(k,a,b)
 if k=='IsSpecialTransitionPossible' then return SpecialTransition end
 return oldEnv(k,a,b)
end
local lines={}
local function emit(name,actual,expected)
 table.insert(lines,name..'\t'..tostring(actual)..'\t'..tostring(expected))
end
local function eventResult() return table.concat(Events,',') end
local function clear(art,style,hand,transition,marker,button,points)
 Reset(art,style,hand,ATTACK_REQUEST_INVALID,points,marker,0)
 SpecialTransition=transition
 if button then Requests[button]=1 end
end
for ordering=1,2 do
 if ordering==1 then HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3
 else HAND_LEFT_BOTH=3;HAND_RIGHT_BOTH=2 end
 local styles={{0,HAND_RIGHT,'one'},{HAND_RIGHT_BOTH,HAND_RIGHT,'both-right'},{HAND_LEFT_BOTH,HAND_LEFT,'both-left'}}
 for _,st in ipairs(styles) do
  for transition=0,1 do
   for _,points in ipairs({0,1,100}) do
    clear(221,st[1],st[2],transition,100050,ACTION_ARM_R2,points)
    SwordArtsOneShot_onUpdate()
    local id='windowed-R2:enum='..ordering..':'..st[3]..':transition='..transition..':FP='..points
    emit(id,eventResult(),'W_SwordArtsOneShotComboEnd')
    emit(id..':route',Vars['CHDFT1ArtsRoute'],5)
    emit(id..':point-selector',Vars['IsEnoughArtPointsR2'],points>0 and 0 or 1)
   end
   clear(221,st[1],st[2],transition,100050,nil,100)
   SwordArtsOneShot_onUpdate()
   emit('no-input:enum='..ordering..':'..st[3]..':'..transition,eventResult(),'')
   clear(221,st[1],st[2],transition,100050,ACTION_ARM_R2,100)
   Passive=1;SwordArtsOneShot_onUpdate()
   emit('passive-priority:enum='..ordering..':'..st[3]..':'..transition,eventResult(),'<passive>')
   clear(221,st[1],st[2],transition,100050,ACTION_ARM_R2,100)
   Stamina=0;SwordArtsOneShot_onUpdate()
   emit('no-stamina:enum='..ordering..':'..st[3]..':'..transition,eventResult(),'')
  end
 end
end
-- Unwindowed normal heavies and foreign arts must retain the original reset.
HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3
for _,art in ipairs({6,143,221,222,232,240,241,315}) do
 for marker=0,1 do
  for priced=0,1 do
   clear(art,0,HAND_RIGHT,1,marker==1 and 100050 or 0,ACTION_ARM_R2,100)
   ExecAttack('W_AttackRightLight1','W_AttackRightHeavy1Start','W_AttackLeftLight1','W_AttackLeftHeavy1','W_AttackBothLight1','W_AttackBothHeavy1Start',0,0,0,priced,0)
   emit('ordinary-not-hijacked:'..art..':'..marker..':'..priced,eventResult(),'W_AttackRightHeavy1Start')
  end
 end
end
-- Only the already-selected, paid Ghostflame event can bypass this reset.
for _,art in ipairs({6,143,221,222,232,240,241}) do
 for _,marker in ipairs({0,100050}) do
  for priced=0,1 do
   clear(art,0,HAND_RIGHT,1,marker,ACTION_ARM_R2,100)
   ExecAttack('W_AttackRightLight1','W_SwordArtsOneShotComboEnd','W_AttackLeftLight1','W_AttackLeftHeavy1','W_AttackBothLight1','W_SwordArtsOneShotComboEnd',0,0,0,priced,0)
   local expected='W_AttackRightHeavy1Start'
   if art==221 and marker==100050 and priced==1 then expected='W_SwordArtsOneShotComboEnd' end
   emit('scoped-protection:'..art..':'..marker..':'..priced,eventResult(),expected)
  end
 end
end
return table.concat(lines,'\n')
'''
IMMEDIATE_CASES=r'''
local lines={}
local function emit(name,actual,expected)
 table.insert(lines,name..'\t'..tostring(actual)..'\t'..tostring(expected))
end
-- These cases intentionally have NO 100050 marker. The accepted Helphen
-- immediate-heavy contract must not depend on the tiny native cancel overlap.
HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3
for _,st in ipairs({{0,HAND_RIGHT,'one'},{HAND_RIGHT_BOTH,HAND_RIGHT,'both-right'},{HAND_LEFT_BOTH,HAND_LEFT,'both-left'}}) do
 for _,marker in ipairs({0,100050}) do
  for _,points in ipairs({1,100}) do
   for _,held in ipairs({0,1}) do
    Reset(221,st[1],st[2],ATTACK_REQUEST_INVALID,points,marker,0)
    Requests[ACTION_ARM_R2]=1;Held[ACTION_ARM_L2]=held
    SwordArtsOneShot_onUpdate()
    local id='helphen-immediate:'..st[3]..':marker='..marker..':FP='..points..':L2held='..held
    emit(id,table.concat(Events,','),'W_SwordArtsOneShotComboEnd')
    emit(id..':route',Vars['CHDFT1ArtsRoute'],5)
    emit(id..':paid-selector',Vars['IsEnoughArtPointsR2'],0)
   end
  end
 end
 Reset(221,st[1],st[2],ATTACK_REQUEST_INVALID,100,0,0)
 SwordArtsOneShot_onUpdate()
 emit('no-input:'..st[3],table.concat(Events,','),'')
 Reset(221,st[1],st[2],ATTACK_REQUEST_INVALID,100,0,0)
 Requests[ACTION_ARM_R2]=1;Passive=1;SwordArtsOneShot_onUpdate()
 emit('passive:'..st[3],table.concat(Events,','),'<passive>')
end
return table.concat(lines,'\n')
'''

RECOVERY_CASES=r'''
local lines={}
local function emit(name,actual,expected)
 table.insert(lines,name..'\t'..tostring(actual)..'\t'..tostring(expected))
end
HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3
for _,st in ipairs({{0,HAND_RIGHT,'one'},{HAND_RIGHT_BOTH,HAND_RIGHT,'both-right'},{HAND_LEFT_BOTH,HAND_LEFT,'both-left'}}) do
 for _,scenario in ipairs({'no-FP','insufficient','ended','action-busy'}) do
  Reset(221,st[1],st[2],ATTACK_REQUEST_INVALID,100,0,0)
  Requests[ACTION_ARM_R2]=1
  if scenario=='no-FP' then FP=0 end
  if scenario=='insufficient' then Insufficient[st[2]]=1 end
  if scenario=='ended' then Ended=1 end
  if scenario=='action-busy' then Held[ACTION_ARM_ACTION]=1 end
  SwordArtsOneShot_onUpdate()
  local dispatched=0
  for _,e in ipairs(Events) do if e=='W_SwordArtsOneShotComboEnd' then dispatched=1 end end
  emit('no-direct:'..st[3]..':'..scenario,dispatched,0)
 end
 -- A rejected request must not hold an already ended phase indefinitely.
 Reset(221,st[1],st[2],ATTACK_REQUEST_INVALID,0,0,0)
 Ended=1;SwordArtsOneShot_onUpdate()
 emit('native-exit:'..st[3],table.concat(Events,','),'W_Idle')
 for _,art in ipairs({143,222,232,240,241,248}) do
  Reset(art,st[1],st[2],ATTACK_REQUEST_INVALID,100,0,0)
  Requests[ACTION_ARM_R2]=1;SwordArtsOneShot_onUpdate()
  local dispatched=0
  for _,e in ipairs(Events) do if e=='W_SwordArtsOneShotComboEnd' then dispatched=1 end end
  emit('other-arts:'..st[3]..':'..art,dispatched,0)
 end
end
return table.concat(lines,'\n')
'''

def build(source:Path,out:Path,mode='windowed',art_type=221):
 if art_type not in (143,221) or (art_type!=221 and mode not in ('accepted-immediate','native-recovery')):
  raise ValueError('Troll type143 is supported by immediate and native-recovery contracts')
 raw=source.read_bytes();s=raw.decode('utf-8-sig');_,decls=parse(s)
 constants=set();symbols=set();calls=set()
 for name in NAMES:
  ds=[d for d in decls if d['name']==name]
  if len(ds)!=1:raise ValueError('Ambiguous actual function: '+name)
  ts,_=parse(s[ds[0]['start']:ds[0]['end']])
  for i,t in enumerate(ts[:-1]):
   if t.kind!='ident':continue
   if t.value.startswith(('ATTACK_REQUEST_','SWORDART','WEAPON_CATEGORY_','Event_','INTERRUPT_')):constants.add(t.value)
   if t.value=='env' and i+2<len(ts) and ts[i+1].value=='(' and ts[i+2].kind=='ident':symbols.add(ts[i+2].value)
   if ts[i+1].value=='(' and t.value not in {'if','while','for','function','type','tostring','assert','tonumber','pairs','ipairs','select','unpack'}:calls.add(t.value)
 lines=['local actualCallbacks={'+','.join('['+json.dumps(n)+']='+n for n in NAMES)+'}']
 lines+= [f'{n}={i}' for i,n in enumerate(sorted(constants),10000)]
 lines+= [f'{n}=function(...) return 0 end' for n in sorted(calls)]
 lines+= [f'{n}={json.dumps(n)}' for n in sorted(symbols)]
 # Lua 5.0 has no string length operator; only this mock assertion needs it.
 assert SETUP.count('#e>0')==1
 cases={'windowed':CASES,'accepted-immediate':IMMEDIATE_CASES,'native-recovery':RECOVERY_CASES}[mode]
 if art_type==143:
  cases=cases.replace('Reset(221,','Reset(143,').replace("Vars['CHDFT1ArtsRoute'],5","Vars['CHDFT1ArtsRoute'],4").replace('helphen-immediate:','troll-immediate:')
  cases=cases.replace('ipairs({143,222,232,240,241,248})','ipairs({222,232,240,241,248})')
 lines +=[SETUP.replace('#e>0','string.len(e)>0'),'for n,fn in pairs(actualCallbacks) do _G[n]=fn end',cases]
 text='\n'.join(lines)+'\n';out.mkdir(parents=True,exist_ok=True)
 harness=out/'ghostflame-dispatch.lua';harness.write_text(text,'utf-8')
 profile={'schema':'EldenNR.HksSourceDispatchAudit.v1','functions':NAMES,'syntaxLowering':'HKS_SELECTED_LUA51_TO_LUA50_V1','harness':harness.name,'harnessSha256':hashlib.sha256(harness.read_bytes()).hexdigest(),'mode':mode,'boundary':'Engine APIs and external unrelated helpers simulated; actual input decoder and complete selected source callbacks; no engine/gameplay equivalence claim.'}
 path=out/'ghostflame-dispatch-profile.json';path.write_text(json.dumps(profile,indent=2),'utf-8');print(path)
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True);p.add_argument('--out-dir',type=Path,required=True);p.add_argument('--mode',choices=['windowed','accepted-immediate','native-recovery'],default='windowed');p.add_argument('--art-type',type=int,choices=[143,221],default=221);a=p.parse_args();build(a.source,a.out_dir,a.mode,a.art_type)
