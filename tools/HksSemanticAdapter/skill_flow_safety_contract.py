"""Native-cancellation HKS contract, with explicit engine boundary assumptions.
Uses the maintained gravity source loader, real request decoding, event and queue
functions. This is a script test, not a substitute for controller/game testing.
"""
from __future__ import annotations
import argparse,hashlib,json
from pathlib import Path
from typing import Any
import SourceFunctionPatch as parser
import HksSemanticAdapter as syntax
from skill_branch_contract import ACTUAL
from gravity_source_contract import runtime

SLOTS={'SwordArtsOneShot_onUpdate':0,'SwordArtsOneShotComboEnd_onUpdate':0,
 'SwordArtsOneShotComboEnd_2_onUpdate':0,'SwordArtsHalfOneShot_Upper_onUpdate':1,
 'SwordArtsHalfOneShotComboEnd_Upper_onUpdate':1,'SwordArtsHalfOneShotComboEnd_2_Upper_onUpdate':1,
 'SwordArtsChargeCancelEarly_onUpdate':0,'SwordArtsChargeCancelEarly2_onUpdate':0}
DIRECT=[143,222,232,221,171,174,179]
TYPES=[5,6,143,171,174,175,179,221,222,232,240,241,326,173,224,248,231,247,355]


def run(source:Path,tae:Path)->dict[str,Any]:
 raw=source.read_bytes();text=raw.decode('utf-8-sig');_,decls=parser.parse(text)
 names=[x for x in ACTUAL if x!='CHDFT1TryNativeCompletion']
 rt,bodies=runtime(text,actual_names=names);g=rt.globals();cases=[]
 def case(name,fn):
  try:cases.append({'case':name,'status':'PASS','detail':fn()})
  except Exception as ex:cases.append({'case':name,'status':'FAIL','error':str(ex)[:2000]})
 def reset(t=240,hand=0,slot=0,ended=0,style=None):
  g.InitGravity(t,g.HAND_RIGHT if style is None else style,hand);g.EndSlot=slot;g.Ended=ended
 def events():return list(g.Events.values())
 def expect(values):
  assert events()==values,(events(),values)
  return {'events':events(),'realInputQueueResets':g.QueueResets}
 data=json.loads(tae.read_text(encoding='utf-8-sig'))
 groups=data['runtime']['groups'] if isinstance(data,dict) else data
 rows={(x['group'],a['id']):a for x in groups for a in x['actions']}
 def window(t,time,phase=40000):
  g.Effects=rt.table()
  for e in rows[(600+t,phase)]['events']:
   if e['type']==66 and e['start']<=time<e['end']:g.Effects[e['ints'][0]]=g.TRUE
 # Retired helper/latch must not continue to intercept native cancellation.
 def withdrawn():
  assert 'CHDFT1TryNativeCompletion' not in bodies
  for n in ['SwordArtsOneShot_onUpdate','SwordArtsRolling_onUpdate']:
   d=next(x for x in decls if x['name']==n);s=text[d['start']:d['end']]
   ts=syntax.lex_hks(s)
   assert not any(t.value in ['g_CHDFT1BufferedL2','g_CHDFT1ReleasedL2'] for t in ts)
  return 'no completion preemption or persistent L2 latch in active callbacks'
 case('retired-interceptors-absent',withdrawn)
 for name,slot in SLOTS.items():
  for typ in TYPES:
   for hand in [0,1]:
    def ended(n=name,sl=slot,t=typ,hd=hand):
     reset(t,hd,sl,1);g[n]();return expect(['W_Idle'])
    case(f'end:{name}:type={typ}:hand={hand}',ended)
  def damage(n=name,sl=slot):
   reset(240,0,sl,0);g.Passive=1;g[n]();return expect(['TEST_PASSIVE'])
  # Early-release callback intentionally hands off a completed stage before
  # processing input; active-stage passive handling remains the native path.
  case('active-passive:'+name,damage)
 for typ in DIRECT:
  for hand in [0,1]:
   for ended in [0,1]:
    for control in ['move','evasion','passive']:
     def denied(t=typ,hd=hand,en=ended,ctl=control):
      reset(t,hd,0,en);g.FP=0;g.Requests[g.ACTION_ARM_R2]=g.TRUE
      if ctl=='move':g.MoveAccepted=1
      if ctl=='evasion':g.EvasionAccepted=1
      if ctl=='passive':g.Passive=1
      # Native ordinary R2 can legitimately consume an accepted request first.
      # To test a declined request + other cancel, stamina is zero, not a fake
      # success from the dispatcher. Passive/dodge priorities are unchanged.
      g.Stamina=0;g.SwordArtsOneShot_onUpdate();return expect(['TEST_'+ctl.upper()])
     case(f'rejected-R2:{typ}:{hand}:end={ended}:{control}',denied)
   def direct(t=typ,hd=hand):
    reset(t,hd);g.Requests[g.ACTION_ARM_R2]=g.TRUE;g.SwordArtsOneShot_onUpdate()
    expect(['W_SwordArtsOneShotComboEnd']);assert g.Reserves[1]['hand']==hd;return 'one accepted direct follow-up'
   case(f'valid-direct-R2:{typ}:{hand}',direct)
 for typ in [240,241]:
  for style,hand in [(g.HAND_RIGHT,0),(g.HAND_RIGHT,1),(g.HAND_RIGHT_BOTH,0),(g.HAND_LEFT_BOTH,1)]:
   def sequence(t=typ,st=style,hd=hand):
    reset(t,hd,0,0,st);g.SetSwordArtsPointInfo(g.ACTION_ARM_L2,g.TRUE)
    g.ExecEventAllBody('W_SwordArtsOneShot');expect(['W_SwordArtsOneShot'])
    assert g.Vars['CHDFGravitySourceRoute']==(9 if t==241 else 0)
    g.Events=rt.table();g.QueueResets=0
    window(t,3.4);g.Requests[g.ACTION_ARM_L2]=g.TRUE;g.Held[g.ACTION_ARM_L2]=.016
    g.SwordArtsOneShot_onUpdate();expect(['W_SwordArtsOneShotComboEnd']);assert g.QueueResets==1
    g.Events=rt.table();g.Effects=rt.table();g.Ended=1;g.SwordArtsOneShotComboEnd_onUpdate();expect(['W_Idle'])
    g.Events=rt.table();g.Requests[g.ACTION_ARM_L2]=g.TRUE;g.Ended=0;g.ExecAttack('W_AttackRightLight1','W_AttackRightHeavy1Start','W_AttackLeftLight1','W_AttackLeftHeavy1','W_AttackBothLight1','W_AttackBothHeavy1Start',0,0,0,0,0)
    return expect(['W_SwordArtsOneShot'])
   case(f'gravity-second-completion-reentry:{typ}:{style}:{hand}',sequence)
   def late(t=typ,st=style,hd=hand):
    reset(t,hd,0,0,st);window(t,4.0);g.Requests[g.ACTION_ARM_L2]=g.TRUE;g.Held[g.ACTION_ARM_L2]=.016
    g.SwordArtsOneShot_onUpdate();return expect(['W_SwordArtsOneShot'])
   case(f'gravity-window-expired-no-private-delay:{typ}:{style}:{hand}',late)
 for typ in [241,240,355,247,173,0]:
  def stale_selector(t=typ):
   reset(241);g.ExecEventAllBody('W_SwordArtsOneShot');assert g.Vars['CHDFGravitySourceRoute']==9
   g.Events=rt.table();g.c_SwordArtsID=t
   # Deliberately omit the cost helper: all actual event entry paths must
   # refresh this private playback switch before the engine sees the event.
   g.ExecEvent('W_SwordArtsOneShot')
   assert g.Vars['CHDFGravitySourceRoute']==({241:9,247:8}.get(t,0))
   return expect(['W_SwordArtsOneShot'])
  case('private-selector-refresh-at-real-dispatch:'+str(typ),stale_selector)
 # Source full-body attack callbacks, through the first/native common function.
 # The later greatsword wrapper does not own special category955; enforce that
 # premise with the literal table in the supplied source, not a guessed flag.
 tokens,_=parser.parse(text)
 for i,t in enumerate(tokens[:-2]):
  if t.value=='NRGS25SourceGroup' and tokens[i+1].value=='=' and tokens[i+2].value=='{':
   z=syntax.matching_index(tokens,i+2,'{','}');tmp=rt.eval(text[tokens[i+2].start:tokens[z].end]);assert tmp[955] is None;break
 else:raise ValueError('Missing actual greatsword wrapper ownership table')
 extra=['AttackCommonFunction','AttackBothHeavy1End_onUpdate','AttackRightHeavy1End_onUpdate','AttackBothLight3_onUpdate','AttackRightLight3_onUpdate']
 primitives={'if','while','for','function','type','tostring','assert','tonumber','pairs','ipairs','select','unpack'}
 for n in extra:
  matches=[d for d in decls if d['name']==n]
  if not matches:raise ValueError('Missing callback '+n)
  body=text[matches[0]['start']:matches[0]['end']]
  ts,_=parser.parse(body)
  for i,t in enumerate(ts[:-1]):
   if t.kind=='ident' and ts[i+1].value=='(' and t.value not in primitives and g[t.value] is None:g[t.value]=rt.eval('function(...) return 0 end')
  rt.execute(body)
 for cb,style,event in [('AttackBothHeavy1End_onUpdate',g.HAND_RIGHT_BOTH,'W_AttackBothHeavy2Start'),('AttackRightHeavy1End_onUpdate',g.HAND_RIGHT,'W_AttackRightHeavy2Start')]:
  def heavy(n=cb,st=style,ev=event):
   reset(355,0,0,0,st);g.Specials[0]=955;g.Requests[g.ACTION_ARM_R2]=g.TRUE;g[n]();return expect([ev])
  case('storm-existing-second-heavy:'+cb,heavy)
 for effect,button in [(8995021,'ACTION_ARM_R1'),(8995022,'ACTION_ARM_R2'),(8995024,'ACTION_ARM_R2')]:
  def empty(ef=effect,b=button):
   reset(355);g.Specials[0]=955;g.FP=0;g.Effects[ef]=g.TRUE;g.Requests[g[b]]=g.TRUE;g.MoveAccepted=1
   g.ArtsCommonFunction('W_AttackRightLight1','W_AttackRightHeavy1Start','W_AttackLeftLight1','W_AttackLeftHeavy1','W_AttackBothLight1','W_AttackBothHeavy1Start',0,0,0,0,0,0)
   expect(['TEST_MOVE']);assert len(g.Reserves)==0;return 'invalid selected event rejected; movement processed'
  case('storm-empty-FP-does-not-submit-invalid-event:'+str(effect),empty)
 assert hashlib.sha256(source.read_bytes()).digest()==hashlib.sha256(raw).digest()
 failed=[c for c in cases if c['status']=='FAIL']
 return {'schema':'EldenNR.NativeCancellationContract.v1','status':'FAIL' if failed else 'PASS','source':str(source),'sourceSha256':hashlib.sha256(raw).hexdigest(),'taeSha256':hashlib.sha256(tae.read_bytes()).hexdigest(),'casesPassed':len(cases)-len(failed),'casesFailed':len(failed),'cases':cases,'gameplayVerified':False,'boundary':'Real source functions; engine request eligibility, end flags, passive/dodge/movement acceptance, FP and provider state are explicit mocks. TAE effects are selected from supplied data. Actual animation playback and engine safety require gameplay. Normal attack wrapper category955 bypass is checked statically.'}


def main()->int:
 a=argparse.ArgumentParser(description=__doc__);a.add_argument('--source',type=Path,required=True);a.add_argument('--tae',type=Path,required=True);a.add_argument('--report',type=Path,required=True);args=a.parse_args()
 if args.report.resolve() in [args.source.resolve(),args.tae.resolve()]:raise ValueError('Report overlaps input')
 result=run(args.source,args.tae);args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(result,indent=2),encoding='utf8')
 print(json.dumps({k:result[k] for k in ['status','casesPassed','casesFailed','sourceSha256']}))
 for c in result['cases']:
  if c['status']=='FAIL':print(json.dumps(c))
 return 0 if result['status']=='PASS' else 1
if __name__=='__main__':raise SystemExit(main())
