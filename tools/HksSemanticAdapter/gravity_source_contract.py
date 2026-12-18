"""Read-only gravity-art source-flow regression. No game-engine execution.
Loads real request decoding, dispatch, reservation, queue clearing and event
wrappers from the supplied HKS. Uses the supplied TAE windows and clip duration
as observations; engine input/end/cancel flags remain explicit assumptions.
"""
from __future__ import annotations
import argparse,hashlib,json
from pathlib import Path
from typing import Any
import SourceFunctionPatch as parser
import HksSemanticAdapter as syntax
from skill_branch_contract import make_runtime, ACTUAL

EXTRA=['GetAttackRequest','ResetRequest','ClearAttackQueue','ExecEvent',
 'SetArtsGeneratorTransitionIndex','GetSwordArtsPutOppositeWeapon',
 'CheckIfNonGeneratorTransition','IsRollingArts','IsHalfBlendArts','IsStanceArts',
 'ExecutorMindStrengthOwnsEvent','ExecutorMindCarrierEvent','EldenNRResolveImpalerDashEvent']
SETUP=r'''
-- Synthetic enum values preserve source relational ordering, not engine ABI.
HAND_RIGHT=0;HAND_LEFT=1;HAND_LEFT_BOTH=2;HAND_RIGHT_BOTH=3
function env(k,a,b)
 if k=='GetSpEffectID' then return Effects[a] or FALSE
 elseif k=='ActionRequest' then return Requests[a] or FALSE
 elseif k=='ActionDuration' then return Held[a] or 0
 elseif k=='IsAnimEnd' then return (a==EndSlot and Ended) or FALSE
 elseif k=='GetFP' then return FP
 elseif k=='GetStamina' then return Stamina
 elseif k=='GetEquipWeaponSpecialCategoryNumber' then return Specials[a] or 0
 elseif k=='GetEquipWeaponCategory' then return WEAPON_CATEGORY_LARGE_SWORD
 elseif k=='GetSwordArtID' then return c_SwordArtsID
 elseif k=='HasEnoughArtsPoints' then
  assert(a==ACTION_ARM_L2 or a==ACTION_ARM_R1 or a==ACTION_ARM_R2,'invalid button domain')
  assert(b==HAND_RIGHT or b==HAND_LEFT,'invalid hand domain')
  return FP>0 and TRUE or FALSE
 elseif k=='IsAbilityInsufficient' then return Insufficient[a] or FALSE
 elseif k=='GetStayAnimCategory' then return 12
 elseif k=='GetHeroID' then return -99 end
 return FALSE
end
Ienv=env
function act(k,a,b)
 if k==ReserveArtsPointsUse then
  assert(a==ACTION_ARM_L2 or a==ACTION_ARM_R1 or a==ACTION_ARM_R2,'invalid reserve button')
  assert(b==HAND_RIGHT or b==HAND_LEFT,'invalid reserve hand')
  Reserves[#Reserves+1]={button=a,hand=b}
 elseif k==ResetInputQueue then Requests={};QueueResets=QueueResets+1 end
end
function hkbFireEvent(e)
 assert(type(e)=='string' and #e>0,'invalid engine event')
 Events[#Events+1]=e
end
-- This suite models ordinary gravity use, not an in-flight Executor skill.
function ExecutorMindAuthority() return false end
function IsEnableDualWielding() return -1 end
function ExecPassiveAction(...)
 if Passive==1 then ExecEvent('TEST_PASSIVE');return TRUE end
 return FALSE
end
function ExecEvasion(...)
 if EvasionAccepted==1 then ExecEvent('TEST_EVASION');return TRUE end
 return FALSE
end
function MoveStartonCancelTiming(...)
 if MoveAccepted==1 then ExecEvent('TEST_MOVE');return TRUE end
 return FALSE
end
function InitGravity(typ,style,hand)
 Reset(typ,style,hand,ATTACK_REQUEST_INVALID,10,0,0)
 c_IsEnableSwordArts=TRUE;c_IsStealth=FALSE;c_IsJump=FALSE;g_MagicIndex=-1
 QueueResets=0;EvasionAccepted=0;Events={};Requests={};Held={};Effects={}
end
'''

def runtime(text:str, actual_names: list[str] | None = None):
    rt,bodies=make_runtime(text, actual_names=actual_names);g=rt.globals();tokens,ds=parser.parse(text)
    allb={d['name']:text[d['start']:d['end']] for d in ds if not d['name'].startswith('<')}
    preserved={'if','while','for','function','type','tostring','assert','tonumber','pairs','ipairs','select','unpack'}
    dummy=rt.eval('function(...) return 0 end');counter=40000
    for name in EXTRA:
        if name not in allb:raise ValueError('Missing real function '+name)
        tt,_=parser.parse(allb[name])
        for i,t in enumerate(tt[:-1]):
            if t.kind!='ident':continue
            if t.value.startswith(('HERO_','ATTACK_REQUEST_','SWORDART','WEAPON_CATEGORY_','WEAPON_CHANGE_REQUEST_','Event_','INTERRUPT_','ROGUE_')) and g[t.value] is None:
                g[t.value]=counter;counter+=1
            if tt[i+1].value=='(' and t.value not in preserved and t.value not in ACTUAL and t.value not in EXTRA:
                if g[t.value] is None:g[t.value]=dummy
            if t.value in ['env','act','Ienv'] and i+2<len(tt) and tt[i+1].value=='(' and tt[i+2].kind=='ident':g[tt[i+2].value]=tt[i+2].value
    rt.execute(SETUP)
    # Execute the real literal transition tables; do not invent their entries.
    for name in ['SwordArtPutOppositeWeapon','FOUR_HEROES_SWORD_ART_PUT_OPPOSITE_WEAPON']:
        found=False
        for i,t in enumerate(tokens[:-2]):
            if t.value==name and tokens[i+1].value=='=' and tokens[i+2].value=='{':
                end=syntax.matching_index(tokens,i+2,'{','}');rt.execute(text[t.start:tokens[end].end]);found=True;break
        if not found:raise ValueError('Missing transition table '+name)
    for name in EXTRA:rt.execute(allb[name])
    return rt,allb

def run(source:Path,tae_path:Path)->dict[str,Any]:
    raw=source.read_bytes();text=raw.decode('utf-8-sig');rt,bodies=runtime(text);g=rt.globals()
    data=json.loads(tae_path.read_text(encoding='utf-8-sig'));rows={(x['group'],a['id']):a for x in data for a in x['actions']}
    cases=[]
    def attempt(name,fn):
        try:cases.append({'case':name,'status':'PASS','detail':fn()})
        except Exception as exc:cases.append({'case':name,'status':'FAIL','error':str(exc)[:1700]})
    def events():return list(g.Events.values())
    def reset(t,style,hand):g.InitGravity(t,style,hand)
    def window(t,time,phase=40000):
        g.Effects=rt.table()
        for e in rows[(600+t,phase)]['events']:
            if e['type']==66 and e['start']<=time<e['end']:g.Effects[e['ints'][0]]=g.TRUE
    def press():g.Requests[g.ACTION_ARM_L2]=g.TRUE;g.Held[g.ACTION_ARM_L2]=0.016
    for typ in [240,241]:
        win=[e for e in rows[(600+typ,40000)]['events'] if e['type']==66 and e['ints'][0]==100052]
        if len(win)!=1:raise ValueError('Expected one authoritative first-phase follow-up window')
        active_time=(win[0]['start']+win[0]['end'])/2
        late_time=win[0]['end']+0.2
        for style,hand in [(g.HAND_RIGHT,0),(g.HAND_RIGHT,1),(g.HAND_RIGHT_BOTH,0),(g.HAND_LEFT_BOTH,1)]:
            prefix=f'{typ}:style={style}:hand={hand}'
            for released in [0,1]:
                def second(t=typ,st=style,hd=hand,rel=released,tm=active_time):
                    reset(t,st,hd);window(t,tm);press();g.g_CHDFT1ReleasedL2=rel
                    g.SwordArtsOneShot_onUpdate()
                    assert events()==['W_SwordArtsOneShotComboEnd'],events()
                    assert g.QueueResets==1 and len(list(g.Requests.items()))==0
                    assert g.Vars['CHDFT1ArtsRoute']==(8 if t==240 else 9)
                    assert len(g.Reserves)==1 and g.Reserves[1]['button']==g.ACTION_ARM_R2
                    assert g.Reserves[1]['hand']==hd
                    return {'events':events(),'realQueueResets':g.QueueResets,'taeTime':tm,'route':g.Vars['CHDFT1ArtsRoute']}
                attempt(prefix+':native-second-with-latch='+str(released),second)
            def late(t=typ,st=style,hd=hand,tm=late_time):
                reset(t,st,hd);window(t,tm);press();g.SwordArtsOneShot_onUpdate()
                assert events()==['W_SwordArtsOneShot'],events()
                assert g.QueueResets==1
                return {'events':events(),'timeOutsideSecondWindow':tm,'noDeferredLatch':g.g_CHDFT1BufferedL2==0}
            attempt(prefix+':eligible-late-L2-native-restart',late)
            def nextcast(t=typ,st=style,hd=hand):
                reset(t,st,hd);g.Ended=1;press();g.SwordArtsOneShot_onUpdate()
                assert events()==['W_SwordArtsOneShot'],events()
                assert len(list(g.Requests.items()))==0
                g.Ended=0;g.Events=rt.table();g.SwordArtsOneShot_onUpdate();assert events()==[]
                return 'new cast dispatched before old end; next frame neither auto replay nor idle'
            attempt(prefix+':terminal-new-pressed-L2-not-dropped',nextcast)
            def lifecycle(t=typ,st=style,hd=hand,tm=active_time):
                reset(t,st,hd);window(t,tm);press();g.SwordArtsOneShot_onUpdate();assert events()==['W_SwordArtsOneShotComboEnd']
                g.Events=rt.table();g.Effects=rt.table();g.Ended=1;g.SwordArtsOneShotComboEnd_onUpdate();assert events()==['W_Idle'],events()
                g.Events=rt.table();g.Ended=0;press();g.SwordArtsOneShot_onUpdate();assert events()==['W_SwordArtsOneShot'],events()
                g.Events=rt.table();g.SwordArtsOneShot_onUpdate();assert events()==[]
                return 'FIRST -> SECOND -> IDLE -> FIRST, real event wrapper clears engine queue each transition'
            attempt(prefix+':complete-reentry-sequence',lifecycle)
            for kind,expected in [('move','TEST_MOVE'),('evasion','TEST_EVASION'),('passive','TEST_PASSIVE')]:
                def cancel(t=typ,st=style,hd=hand,which=kind,ev=expected,tm=late_time):
                    reset(t,st,hd);window(t,tm)
                    if which=='move':g.MoveAccepted=1
                    elif which=='evasion':g.EvasionAccepted=1
                    else:g.Passive=1
                    g.SwordArtsOneShot_onUpdate();assert events()==[ev],events()
                    return ev
                attempt(prefix+':native-cancel-'+kind,cancel)
            def ended_move(t=typ,st=style,hd=hand):
                reset(t,st,hd);g.Ended=1;g.MoveAccepted=1;g.SwordArtsOneShot_onUpdate();assert events()==['TEST_MOVE'],events();return events()
            attempt(prefix+':end-does-not-preempt-native-movement',ended_move)
            def lowfp(t=typ,st=style,hd=hand,tm=active_time):
                reset(t,st,hd);window(t,tm);press();g.FP=0;g.SwordArtsOneShot_onUpdate()
                assert events()==['W_SwordArtsOneShotComboEnd'],events();assert g.Vars['IsEnoughArtPointsR2']==1
                return 'native no-FP selector retained, not converted to a stalled callback'
            attempt(prefix+':no-FP-native-selector',lowfp)
    # The only retained non-gravity repair is the original button/hand ABI error.
    for hand in [0,1]:
        for fp,ability in [(10,0),(0,0),(10,1)]:
            def resource(hd=hand,points=fp,insufficient=ability):
                reset(232,0,hd);g.Ended=1;g.FP=points;g.Insufficient[hd]=insufficient
                g.Requests[g.ACTION_ARM_R2]=g.TRUE;g.Held[g.ACTION_ARM_R2]=0.1;g.Effects[100050]=g.TRUE
                result=g.CHDFT1TryNativeCompletion(0)
                if points>0 and insufficient==0:
                    assert result==g.FALSE and events()==[],(result,events())
                else:
                    assert result==g.TRUE and events()==['W_Idle'],(result,events())
                return {'hand':hd,'fp':points,'abilityInsufficient':insufficient,'events':events()}
            attempt(f'retained-helper-resource-domain:hand={hand}:fp={fp}:ability={ability}',resource)
    def real_clear():
        reset(240,0,0);press();g.ClearAttackQueue();assert len(list(g.Requests.items()))==1 and g.QueueResets==0
        g.ResetRequest();assert len(list(g.Requests.items()))==0 and g.QueueResets==1;return 'ClearAttackQueue != ResetInputQueue'
    attempt('real-clear-vs-reset-contract',real_clear)
    rt.compile(text)
    failed=sum(c['status']=='FAIL' for c in cases)
    return {'schema':'EldenNR.GravitySourceFlowContract.v1','status':'FAIL' if failed else 'PASS','source':str(source),'sourceSha256':hashlib.sha256(raw).hexdigest(),'taeSha256':hashlib.sha256(tae_path.read_bytes()).hexdigest(),'cases':cases,'casesPassed':len(cases)-failed,'casesFailed':failed,'realAdditionalFunctions':EXTRA,'gameplayVerified':False,'boundary':'Real HKS request/dispatch/reservation/event/reset functions and supplied TAE times. Input eligibility, end and cancellation flags are explicit engine mocks; test enums are not engine ABI. Does not prove render, engine event emission, native memory safety or gameplay. Unrelated weapon hooks remain stubs.'}

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--source',type=Path,required=True);ap.add_argument('--tae-json',type=Path,required=True);ap.add_argument('--report',type=Path,required=True);ap.add_argument('--negative-control',action='store_true');a=ap.parse_args()
    if a.report.resolve() in [a.source.resolve(),a.tae_json.resolve()]:raise ValueError('Report cannot overwrite input')
    result=run(a.source,a.tae_json);a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(result,indent=2),encoding='utf8')
    print(json.dumps({k:result[k] for k in ['status','casesPassed','casesFailed','sourceSha256']}))
    for c in result['cases']:
        if c['status']=='FAIL':print(json.dumps(c))
    return 0 if result['status']=='PASS' or a.negative_control else 1
if __name__=='__main__':raise SystemExit(main())
