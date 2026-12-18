"""Read-only regression contract for CHDF skill completion in actual HKS source.
Engine calls are declared mocks, with strict button/hand argument domains. This
checks script transitions, not engine animation flags, native safety or gameplay.
Requires the existing SourceFunctionPatch parser and lupa.lua51 installation.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
from typing import Any
import SourceFunctionPatch as parser
from lupa.lua51 import LuaRuntime

CALLBACKS = {
    'SwordArtsOneShot_onUpdate': 0,
    'SwordArtsOneShotComboEnd_onUpdate': 0,
    'SwordArtsOneShotComboEnd_2_onUpdate': 0,
    'SwordArtsHalfOneShot_Upper_onUpdate': 1,
    'SwordArtsHalfOneShotComboEnd_Upper_onUpdate': 1,
    'SwordArtsHalfOneShotComboEnd_2_Upper_onUpdate': 1,
    'SwordArtsChargeCancelEarly_onUpdate': 0,
    'SwordArtsChargeCancelEarly2_onUpdate': 0,
}
OWNED_TYPES = [5,6,143,171,174,175,179,221,222,232,240,241,326,173,224,248,231]
SETUP = r'''
TRUE=1;FALSE=0;HAND_RIGHT=0;HAND_LEFT=1;HAND_RIGHT_BOTH=2;HAND_LEFT_BOTH=3
ALLBODY=0;UPPER=1;LOWER_IDLE=0;LOWER_MOVE=1;LOWER_TURN=2
-- Disjoint mock enum values enforce argument domains, not the engine's ABI values.
ACTION_ARM_L2=102;ACTION_ARM_R1=103;ACTION_ARM_R2=104;ACTION_ARM_ACTION=105
IsAnimEnd='IsAnimEnd';ActionRequest='ActionRequest';ActionDuration='ActionDuration'
GetSpEffectID='GetSpEffectID';HasEnoughArtsPoints='HasEnoughArtsPoints'
IsAbilityInsufficient='IsAbilityInsufficient';GetStayAnimCategory='GetStayAnimCategory'
function env(k,a,b)
 if k==IsAnimEnd then return (a==EndSlot and EndFlag) or 0
 elseif k==ActionRequest then return Requests[a] or 0
 elseif k==ActionDuration then return Held[a] or 0
 elseif k==GetSpEffectID then return Effects[a] or 0
 elseif k==HasEnoughArtsPoints then
  assert(a==ACTION_ARM_L2 or a==ACTION_ARM_R1 or a==ACTION_ARM_R2, 'INVALID_FP_BUTTON:'..tostring(a))
  assert(b==HAND_RIGHT or b==HAND_LEFT, 'INVALID_FP_HAND:'..tostring(b))
  FpChecks[#FpChecks+1]={button=a,hand=b};return Enough[b]
 elseif k==IsAbilityInsufficient then
  assert(a==HAND_RIGHT or a==HAND_LEFT, 'INVALID_ABILITY_HAND:'..tostring(a))
  AbilityChecks[#AbilityChecks+1]=a;return Insufficient[a]
 elseif k==GetStayAnimCategory then return 12 end
 return 0
end
function act(...) end
function ExecEventAllBody(e) Events[#Events+1]=e end
function ExecEvent(e) Events[#Events+1]=e end
function GetVariable(k) return Vars[k] or 0 end
function SetVariable(k,v) Vars[k]=v end
function SetArtsGeneratorTransitionIndex() Transitions=Transitions+1 end
function ClearAttackQueue() Clears=Clears+1 end
function SetSwordArtsPointInfo(...) PointDispatches=PointDispatches+1 end
function ExecPassiveAction(...) if Passive==1 then Events[#Events+1]='PASSIVE';return 1 end return 0 end
function ArtsCommonFunction(...) if AcceptGeneric==1 then Events[#Events+1]='NATIVE_INPUT';return 1 end return 0 end
function GetHalfBlendInfo() return 0,0 end
function GetHandChangeType(...) return 0 end
function ResetCase(t,slot,ended,hand,style)
 c_SwordArtsID=t;c_SwordArtsHand=hand;c_Style=style;EndSlot=slot;EndFlag=ended
 Enough={[0]=1,[1]=1};Insufficient={[0]=0,[1]=0};Events={};Vars={};Effects={};Requests={};Held={}
 FpChecks={};AbilityChecks={};Clears=0;Transitions=0;PointDispatches=0;Passive=0;AcceptGeneric=0
 g_CHDFT1BufferedL2=0;g_CHDFT1ReleasedL2=0
end
'''

def run_contract(source: Path) -> dict[str, Any]:
    raw=source.read_bytes(); text=raw.decode('utf-8-sig'); _, declarations=parser.parse(text)
    bodies={d['name']:text[d['start']:d['end']] for d in declarations}
    missing=[n for n in CALLBACKS if n not in bodies]
    if missing: raise ValueError('Required callbacks absent: '+', '.join(missing))
    names=list(CALLBACKS)+['CHDFT1TryNativeCompletion']
    if 'CHDFT1FinishNativeCompletion' in bodies:names.append('CHDFT1FinishNativeCompletion')
    rt=LuaRuntime(unpack_returned_tuples=True); g=rt.globals(); dummy=rt.eval('function(...) return 0 end')
    for name in names:
        tokens,_=parser.parse(bodies[name])
        for i,t in enumerate(tokens[:-1]):
            if t.kind=='ident' and tokens[i+1].value=='(' and t.value not in {'if','while','for','function','type','assert','tostring','tonumber','pairs','ipairs','select','unpack'}:
                g[t.value]=dummy
    rt.execute(SETUP)
    for name in names:rt.execute(bodies[name])
    rt.compile(text)
    cases: list[dict[str, Any]]=[]
    def reset(t: int=240, slot: int=0, ended: int=1, hand: int=0, style: int=0) -> None:
        g.ResetCase(t,slot,ended,hand,style)
    def attempt(label: str, fn: Any) -> None:
        try:
            detail=fn(); cases.append({'case':label,'status':'PASS','detail':detail})
        except Exception as exc:
            cases.append({'case':label,'status':'FAIL','error':str(exc)[:1800]})
    def call_expect(callback: str, expected: str) -> dict[str, Any]:
        g[callback](); events=list(g.Events.values())
        assert events==[expected], f'expected {expected}, got {events}; queue clears={g.Clears}'
        return {'events':events,'queueClears':g.Clears,'transitions':g.Transitions}
    for callback,slot in CALLBACKS.items():
        for t in OWNED_TYPES:
            for style,hand in [(0,0),(0,1),(2,0),(3,1)]:
                def normal(cb=callback,sl=slot,typ=t,st=style,hd=hand):
                    reset(typ,sl,1,hd,st);return call_expect(cb,'W_Idle')
                attempt(f'normal-end:{callback}:type={t}:style={style}:hand={hand}',normal)
        def active(cb=callback,sl=slot):
            reset(240,sl,0);g[cb]();assert 'W_Idle' not in list(g.Events.values());return 'no premature idle'
        attempt('active-phase:'+callback,active)
        def passive(cb=callback,sl=slot):
            reset(240,sl,1);g.Passive=1;return call_expect(cb,'PASSIVE')
        attempt('passive-priority:'+callback,passive)
    for t in [240,241,232,143,222,221,171,174,179]:
        for hand in [0,1]:
            def stale(typ=t,hd=hand):
                reset(typ,0,1,hd);g.Requests[g.ACTION_ARM_L2]=1
                # A released tap is still queued after its authored follow-up window.
                for frame in range(4):
                    g.SwordArtsOneShot_onUpdate()
                    if len(g.Events):break
                assert list(g.Events.values())==['W_Idle'],f'released queued L2 stalled across four ended frames: {list(g.Events.values())}'
                assert g.g_CHDFT1BufferedL2==0 and g.Clears>0
                return {'frames':frame+1,'events':list(g.Events.values())}
            attempt(f'expired-window-queued-L2:type={t}:hand={hand}',stale)
            def valid(typ=t,hd=hand):
                reset(typ,0,1,hd);g.Requests[g.ACTION_ARM_L2]=1;g.Effects[100052]=1
                return call_expect('SwordArtsOneShot_onUpdate','W_SwordArtsOneShotComboEnd')
            attempt(f'valid-fresh-L2:type={t}:hand={hand}',valid)
    for t in [232,143,222,221,171,174,179]:
        for hand in [0,1]:
            def rejected(typ=t,hd=hand):
                reset(typ,0,1,hd);g.Requests[g.ACTION_ARM_R2]=1;g.Enough[hd]=0
                return call_expect('SwordArtsOneShot_onUpdate','W_Idle')
            attempt(f'FP-rejected-queued-R2:type={t}:hand={hand}',rejected)
    for hand in [0,1]:
        def abi(hd=hand):
            reset(232,0,1,hd);g.Requests[g.ACTION_ARM_R2]=1;g.Held[g.ACTION_ARM_R2]=1;g.Effects[100050]=1
            result=g.CHDFT1TryNativeCompletion(0)
            assert result==0 and len(g.FpChecks)==1 and g.FpChecks[1]['hand']==hd
            assert list(g.AbilityChecks.values())==[hd]
            return {'hand':hd,'button':g.FpChecks[1]['button']}
        attempt('strict-FP-ability-argument-domain:hand='+str(hand),abi)
        def blocked(hd=hand):
            reset(232,0,1,hd);g.Requests[g.ACTION_ARM_R2]=1;g.Held[g.ACTION_ARM_R2]=1;g.Effects[100050]=1;g.Insufficient[hd]=1
            assert g.CHDFT1TryNativeCompletion(0)==1
            assert list(g.Events.values())==['W_Idle'];return 'actual hand ability rejection cannot block completion'
        attempt('ability-insufficient-actual-hand:'+str(hand),blocked)
        def l2fp(hd=hand):
            reset(240,0,1,hd);g.Requests[g.ACTION_ARM_L2]=1;g.Held[g.ACTION_ARM_L2]=1;g.Effects[100052]=1;g.g_CHDFT1BufferedL2=1;g.Enough[hd]=0
            return call_expect('SwordArtsOneShot_onUpdate','W_Idle')
        attempt('buffered-L2-insufficient-FP:hand='+str(hand),l2fp)
    for typ in [240,241,232]:
        for request,fp in [('ACTION_ARM_L2',1),('ACTION_ARM_R2',0)]:
            def declined_native(t=typ,req=request,enough=fp):
                reset(t,0,1);g.Requests[g[req]]=1;g.Enough[0]=enough;g.AcceptGeneric=1
                return call_expect('SwordArtsOneShot_onUpdate','NATIVE_INPUT')
            attempt(f'terminal-declined-followup-preserves-native-input:type={typ}:request={request}',declined_native)
            def active_declined(t=typ,req=request,enough=fp):
                reset(t,0,0);g.Requests[g[req]]=1;g.Enough[0]=enough
                g.SwordArtsOneShot_onUpdate();assert 'W_Idle' not in list(g.Events.values())
                return 'active animation not cut short'
            attempt(f'active-declined-followup-no-forced-idle:type={typ}:request={request}',active_declined)
    for hand in [0,1]:
        def fp_uses_actual_hand(hd=hand):
            reset(232,0,1,hd);g.Requests[g.ACTION_ARM_R2]=1;g.Held[g.ACTION_ARM_R2]=1;g.Effects[100050]=1;g.Enough[hd]=0
            assert g.CHDFT1TryNativeCompletion(0)==1 and list(g.Events.values())==['W_Idle']
            assert g.FpChecks[1]['hand']==hd;return 'opposite hand FP does not mask shortage'
        attempt('FP-insufficient-actual-hand:'+str(hand),fp_uses_actual_hand)
    for request in ['ACTION_ARM_R1','ACTION_ARM_R2','ACTION_ARM_L2']:
        def native(req=request):
            reset(175,0,1);g.Requests[g[req]]=1;g.AcceptGeneric=1
            return call_expect('SwordArtsOneShot_onUpdate','NATIVE_INPUT')
        attempt('native-accepted-fresh-request:'+request,native)
    for t in [0,1,7,30,38,212,321,335,345,378]:
        def unowned(typ=t):
            reset(typ);assert g.CHDFT1TryNativeCompletion(0)==0;assert len(g.Events)==0;return 'unchanged'
        attempt('unowned-helper-noop:type='+str(t),unowned)
    assert hashlib.sha256(source.read_bytes()).digest()==hashlib.sha256(raw).digest()
    failed=[c for c in cases if c['status']=='FAIL']
    return {'schema':'EldenNR.SkillCompletionContract.v1','status':'FAIL' if failed else 'PASS','input':str(source.resolve()),'inputSha256':hashlib.sha256(raw).hexdigest(),'casesPassed':len(cases)-len(failed),'casesFailed':len(failed),'cases':cases,'scopeTypes':OWNED_TYPES,'callbackSlots':CALLBACKS,'wholeSourceSyntaxValid':True,'gameplayVerified':False,'boundary':'Actual extracted HKS callbacks; engine end flags, queued requests, FP, ability and generic acceptance are explicit mocks. Disjoint test enums check domains, not numeric engine ABI. Does not prove native crash cause or game animation completion.'}

def main() -> int:
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',required=True,type=Path);p.add_argument('--report',required=True,type=Path);p.add_argument('--allow-known-failures',action='store_true');p.add_argument('--extended',action='store_true',help='Also exercise the real attack dispatcher, branch query, resource helper and follow-up channels');a=p.parse_args()
    if a.source.resolve()==a.report.resolve():raise ValueError('Report cannot overwrite source')
    result=run_contract(a.source)
    if a.extended:
        from skill_branch_contract import run_contract as run_branches
        branch=run_branches(a.source)
        result['branchScope']={k:v for k,v in branch.items() if k!='cases'}
        result['cases'].extend(branch['cases'])
        result['casesPassed']+=branch['casesPassed'];result['casesFailed']+=branch['casesFailed']
        result['status']='FAIL' if result['casesFailed'] else 'PASS'
    a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(result,indent=2),encoding='utf-8')
    print(json.dumps({k:result[k] for k in ('status','inputSha256','casesPassed','casesFailed','gameplayVerified')}))
    for c in result['cases']:
        if c['status']=='FAIL':print(json.dumps(c))
    return 0 if result['status']=='PASS' or a.allow_known_failures else 1
if __name__=='__main__':raise SystemExit(main())
