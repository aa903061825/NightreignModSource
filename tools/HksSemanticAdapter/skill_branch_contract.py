"""Read-only actual-HKS branch contracts. Engine APIs remain explicit mocks.
This extends the completion suite with the real attack dispatcher, resource
reservation helper, event wrapper and cancellation caller; it is not gameplay.
"""
from __future__ import annotations
import hashlib
from pathlib import Path
from typing import Any
import SourceFunctionPatch as parser
from lupa.lua51 import LuaRuntime

ACTUAL = ['ExecAttack','ArtsCommonFunction','GetSwordArtsRequestNew',
          'SetSwordArtsPointInfo','SetStormRulerArtsPointInfo','ExecEventAllBody',
          'SwordArtsOneShot_onUpdate','SwordArtsOneShotComboEnd_onUpdate',
          'SwordArtsOneShotComboEnd_2_onUpdate','SwordArtsHalfOneShot_Upper_onUpdate',
          'SwordArtsHalfOneShotComboEnd_Upper_onUpdate','SwordArtsHalfOneShotComboEnd_2_Upper_onUpdate',
          'SwordArtsChargeCancelEarly_onUpdate','SwordArtsChargeCancelEarly2_onUpdate',
          'CHDFT1TryNativeCompletion']

SETUP = r'''
TRUE=1;FALSE=0;HAND_RIGHT=0;HAND_LEFT=1;HAND_RIGHT_BOTH=2;HAND_LEFT_BOTH=3
ALLBODY=0;UPPER=1;LOWER_IDLE=0;LOWER_MOVE=1;LOWER_TURN=2
ATTACK_REQUEST_INVALID=-1;SWORDART_REQUEST_INVALID=-1
ACTION_ARM_R1=103;ACTION_ARM_R2=104;ACTION_ARM_L2=102;ACTION_ARM_L1=101;ACTION_ARM_ACTION=105
ReserveArtsPointsUse='ReserveArtsPointsUse'
function env(k,a,b)
 if k=='GetSpEffectID' then return Effects[a] or 0
 elseif k=='GetFP' then return FP
 elseif k=='GetStamina' then return Stamina
 elseif k=='GetEquipWeaponSpecialCategoryNumber' then return Specials[a] or 0
 elseif k=='GetEquipWeaponCategory' then return 1
 elseif k=='GetSwordArtID' then return c_SwordArtsID
 elseif k=='IsAnimEnd' then return (a==EndSlot and Ended) or 0
 elseif k=='ActionRequest' then return Requests[a] or 0
 elseif k=='ActionDuration' then return Held[a] or 0
 elseif k=='HasEnoughArtsPoints' then
  assert(a==ACTION_ARM_R1 or a==ACTION_ARM_R2 or a==ACTION_ARM_L2, 'INVALID_FP_BUTTON')
  assert(b==HAND_RIGHT or b==HAND_LEFT, 'INVALID_FP_HAND')
  return FP>0 and 1 or 0
 elseif k=='IsAbilityInsufficient' then
  assert(a==HAND_RIGHT or a==HAND_LEFT, 'INVALID_ABILITY_HAND')
  return Insufficient[a] or 0
 elseif k=='GetStayAnimCategory' then return 12 end
 return 0
end
Ienv=env
function act(k,a,b)
 if k==ReserveArtsPointsUse then
  assert(a==ACTION_ARM_R1 or a==ACTION_ARM_R2 or a==ACTION_ARM_L2,'INVALID_RESERVE_BUTTON')
  assert(b==HAND_RIGHT or b==HAND_LEFT,'INVALID_RESERVE_HAND')
  Reserves[#Reserves+1]={button=a,hand=b}
 end
end
function GetVariable(k) return Vars[k] or 0 end
function SetVariable(k,v) Vars[k]=v end
-- The source GetAttackRequest forwards this result unchanged at its L2 branch.
-- Request decoding/cancel eligibility is outside this contract's scope.
function GetAttackRequest(...)
 if DelegateSword==1 then return GetSwordArtsRequestNew() end
 return Request
end
function FourHeroesGetWeaponHand() return c_SwordArtsHand end
function WeaponAuditGetActiveDragonslayerShieldHand() return -1 end
function NRColossalSemanticSpecial(v) return v end
function NRColossalSemanticArt(v) return v end
function GetHandChangeType(...) return 0 end
function GetHalfBlendInfo() return UPPER,LOWER_IDLE end
function GetEquipType(...) return 0 end
function ExecEvent(e)
 assert(type(e)=='string' and #e>0, 'INVALID_ENGINE_EVENT:'..type(e)..':'..tostring(e))
 Events[#Events+1]=e
end
function ClearAttackQueue() Clears=Clears+1; Requests={};Request=ATTACK_REQUEST_INVALID end
function ExecPassiveAction(...)
 if Passive==1 then Events[#Events+1]='<passive>';return TRUE end
 return FALSE
end
function MoveStartonCancelTiming(...)
 if MoveAccepted==1 then Events[#Events+1]='<move>';return TRUE end
 return FALSE
end
function Reset(typ,style,hand,request,fp,effect,special)
 c_SwordArtsID=typ;c_Style=style;c_SwordArtsHand=hand;c_IsStealth=0;c_IsJump=0
 Request=request;FP=fp;Stamina=100;EndSlot=0;Ended=0;Effects={};Specials={[hand]=special};Vars={};Events={};Reserves={};Requests={};Held={};Insufficient={}
 if effect>0 then Effects[effect]=1 end
 g_CHDFT1BufferedL2=0;g_CHDFT1ReleasedL2=0;FourHeroesRellanaAwaitingL2Release=0
 Passive=0;MoveAccepted=0;DelegateSword=0;Clears=0
end
'''


def make_runtime(text: str, actual_names: list[str] | None = None):
    # Explicit profiles may test a source that has retired an old helper.
    # Default callers retain their exact historic required-function contract.
    actual_names = ACTUAL if actual_names is None else list(actual_names)
    if len(set(actual_names)) != len(actual_names):
        raise ValueError('Duplicate required function in runtime profile')
    tokens, declarations=parser.parse(text)
    bodies={d['name']:text[d['start']:d['end']] for d in declarations if not d['name'].startswith('<')}
    missing=[name for name in actual_names if name not in bodies]
    if missing:raise ValueError('Required source functions missing: '+', '.join(missing))
    rt=LuaRuntime(unpack_returned_tuples=True);g=rt.globals()
    dummy=rt.eval('function(...) return 0 end')
    constants=set();env_symbols=set();calls=set()
    for name in actual_names:
        local,_=parser.parse(bodies[name])
        for i,t in enumerate(local[:-1]):
            if t.kind!='ident':continue
            if t.value.startswith(('ATTACK_REQUEST_','SWORDART','WEAPON_CATEGORY_','Event_','INTERRUPT_')):constants.add(t.value)
            if t.value=='env' and i+2<len(local) and local[i+1].value=='(' and local[i+2].kind=='ident':env_symbols.add(local[i+2].value)
            if local[i+1].value=='(' and t.value not in {'if','while','for','function','type','tostring','assert','tonumber','pairs','ipairs','select','unpack'}:calls.add(t.value)
    for i,name in enumerate(sorted(constants),10000):g[name]=i
    for name in calls:g[name]=dummy
    for name in env_symbols:g[name]=name
    rt.execute(SETUP)
    for name in actual_names:rt.execute(bodies[name])
    rt.compile(text)
    return rt,bodies


def run_contract(source: Path) -> dict[str,Any]:
    raw=source.read_bytes();text=raw.decode('utf-8-sig');rt,bodies=make_runtime(text);g=rt.globals();cases=[]
    args=('W_AttackRightLight1','W_AttackRightHeavy1Start','W_AttackLeftLight1','W_AttackLeftHeavy1','W_AttackBothLight1','W_AttackBothHeavy1Start',0,0,0,0,0)
    def case(label,fn):
        try:detail=fn();cases.append({'case':label,'status':'PASS','detail':detail})
        except Exception as exc:cases.append({'case':label,'status':'FAIL','error':str(exc)[:1600]})
    def events():return list(g.Events.values())
    def reset(typ=355,style=0,hand=0,request='ATTACK_REQUEST_INVALID',fp=10,effect=0,special=955):
        g.Reset(typ,style,hand,g[request],fp,effect,special)
    destinations={8995021:'W_DrawStanceRightAttackLight',8995022:'W_DrawStanceRightAttackHeavy',8995024:'W_DrawStanceRightAttackLight'}
    for effect,event in destinations.items():
        light=effect==8995021
        for style,hand in [(0,0),(2,0),(3,1)]:
            request=('ATTACK_REQUEST_RIGHT_' if style==0 else 'ATTACK_REQUEST_BOTH_')+('LIGHT' if light else 'HEAVY')
            for fp in [0,1,10]:
                def direct(ef=effect,ev=event,st=style,hd=hand,rq=request,points=fp):
                    reset(style=st,hand=hd,request=rq,fp=points,effect=ef)
                    result=g.ExecAttack(*args)
                    if points==0:
                        assert result==0 and events()==[] and len(g.Reserves)==0,(result,events(),len(g.Reserves))
                    else:
                        assert result==1 and events()==[ev],(result,events())
                        assert len(g.Reserves)==1,('duplicate reserve',len(g.Reserves))
                        assert g.Reserves[1]['hand']==hd
                        assert g.Reserves[1]['button']==(g.ACTION_ARM_R1 if ef==8995021 else g.ACTION_ARM_R2)
                    return {'return':result,'events':events(),'reservations':len(g.Reserves),'hand':hd}
                case(f'storm-direct:{effect}:style={style}:hand={hand}:FP={fp}',direct)
                def query(ef=effect,st=style,hd=hand,rq=request,points=fp):
                    reset(style=st,hand=hd,fp=points,effect=ef)
                    result=g.GetSwordArtsRequestNew()
                    assert events()==[] and len(g.Reserves)==0,('request query dispatched a side effect',events())
                    assert result==(g[rq] if points else -1),(result,g[rq])
                    return {'nativeRequest':result,'pureQuery':True}
                case(f'storm-L2-query:{effect}:style={style}:FP={fp}',query)
                def pipeline(ef=effect,ev=event,st=style,hd=hand,points=fp):
                    reset(style=st,hand=hd,fp=points,effect=ef)
                    g.DelegateSword=1;g.MoveAccepted=1
                    result=g.ArtsCommonFunction(*args[:6],0,1,1,1,0,0)
                    expected=[ev] if points else ['<move>']
                    assert result==1 and events()==expected,(result,events(),expected)
                    assert len(g.Reserves)==(1 if points else 0),len(g.Reserves)
                    return {'events':events(),'reservations':len(g.Reserves),'singleAcceptedTransition':True}
                case(f'storm-L2-cancellation-chain:{effect}:style={style}:FP={fp}',pipeline)
            # Empty FP blocks only the designated derivative, not the other input.
            def other(ef=effect,st=style,hd=hand,is_light=light):
                rq=('ATTACK_REQUEST_RIGHT_' if st==0 else 'ATTACK_REQUEST_BOTH_')+('HEAVY' if is_light else 'LIGHT')
                expected=('W_AttackRight' if st==0 else 'W_AttackBoth')+('Heavy1Start' if is_light else 'Light1')
                reset(style=st,hand=hd,request=rq,fp=0,effect=ef)
                result=g.ExecAttack(*args)
                assert result==1 and events()==[expected] and len(g.Reserves)==0,(result,events(),len(g.Reserves))
                return events()
            case(f'storm-unrelated-input-not-blocked:{effect}:style={style}',other)
    # A sword in the inactive left hand must not hijack right-hand attacks.
    for effect in destinations:
        def offhand(ef=effect):
            reset(request='ATTACK_REQUEST_RIGHT_LIGHT',fp=0,effect=ef,special=0);g.Specials[1]=955
            result=g.ExecAttack(*args)
            assert result==1 and events()==['W_AttackRightLight1'] and len(g.Reserves)==0
            return events()
        case(f'inactive-storm-offhand:{effect}',offhand)
    # All four authored attack windows must preserve the light/heavy channel.
    callbacks=['SwordArtsOneShotComboEnd_onUpdate','SwordArtsOneShotComboEnd_2_onUpdate',
               'SwordArtsHalfOneShotComboEnd_Upper_onUpdate','SwordArtsHalfOneShotComboEnd_2_Upper_onUpdate']
    for callback in callbacks:
        for typ in [5,6,143,171,174,175,179,221,222,232,240,241,326,173,224,248,231,30]:
            for effect in [100050,100051,100054,100055]:
                for style,hand in [(0,0),(2,0),(3,1)]:
                    def channel(cb=callback,t=typ,ef=effect,st=style,hd=hand):
                        reset(typ=t,style=st,hand=hd,effect=ef,special=291 if t==30 else 0)
                        captured=[]
                        original=g.ArtsCommonFunction
                        def inspect(*values):captured.append(values);return 1
                        g.ArtsCommonFunction=inspect
                        try:g[cb]()
                        finally:g.ArtsCommonFunction=original
                        assert len(captured)==1,('expected cancellation dispatch',captured,events())
                        values=captured[0]
                        # Rellana's terminal stage owns its stance, rather than generic windows.
                        if t==30 and cb=='SwordArtsOneShotComboEnd_2_onUpdate':
                            assert values[0]==values[4]=='W_DrawStanceRightAttackLight'
                            assert values[1]==values[5]=='W_DrawStanceRightAttackHeavy'
                            return 'Rellana terminal stance preserved'
                        expected='W_SwordArtsOneShotComboEnd_2' if ef in (100051,100055) else 'W_SwordArtsOneShotComboEnd'
                        indexes=(0,4) if ef in (100054,100055) else (1,5)
                        assert all(values[i]==expected for i in indexes),(ef,values[:6])
                        opposite=(1,5) if indexes==(0,4) else (0,4)
                        assert all(values[i]!=expected for i in opposite),('other button hijacked',ef,values[:6])
                        return {'right':values[indexes[0]],'both':values[indexes[1]]}
                    case(f'followup-channel:{callback}:type={typ}:effect={effect}:style={style}',channel)
    # Other skill branches retain their native request identities and remain pure.
    for typ in [143,174,175,221,222,232,240,241,326,329,383]:
        for effect,request in [(0,'SWORDARTS_REQUEST_RIGHT_NORMAL'),(100052,'SWORDARTS_REQUEST_RIGHT_COMBO_1'),(100053,'SWORDARTS_REQUEST_RIGHT_COMBO_2')]:
            def unowned(t=typ,ef=effect,rq=request):
                reset(typ=t,effect=ef,special=0)
                assert g.GetSwordArtsRequestNew()==g[rq] and events()==[] and len(g.Reserves)==0
                return rq
            case(f'non-storm-request-preserved:type={typ}:effect={effect}',unowned)
    assert hashlib.sha256(source.read_bytes()).digest()==hashlib.sha256(raw).digest()
    failed=[c for c in cases if c['status']=='FAIL']
    return {'schema':'EldenNR.SkillBranchContract.v1','status':'FAIL' if failed else 'PASS',
            'inputSha256':hashlib.sha256(raw).hexdigest(),'actualFunctions':ACTUAL,
            'casesPassed':len(cases)-len(failed),'casesFailed':len(failed),'cases':cases,
            'gameplayVerified':False,'boundary':'Actual source functions and native resource-reservation calls; mocked engine inputs/end flags, event sink, request decoding and unrelated providers. L2 decoding mock forwards the actual GetSwordArtsRequestNew result exactly as its current caller does. This proves source control/data flow, not real FP debiting, animation timing or native crash causation.'}
