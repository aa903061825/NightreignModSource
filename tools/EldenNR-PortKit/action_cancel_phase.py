"""Opt-in input cancellation windows against explicitly protected attack phases.

Type0 permissions and Type300 early activators both count as an opening. This
does not choose a weapon's intended cancel timing or assert gameplay acceptance.
"""
import math
from pathlib import Path
import struct
import port_gates as g


def number(v):
    if isinstance(v,bool) or not isinstance(v,(int,float)) or not math.isfinite(v) or v<0:
        raise ValueError('Cancel phase times must be finite nonnegative numbers')
    return struct.unpack('<f',struct.pack('<f',v))[0]


def bits(v):return struct.unpack('<i',struct.pack('<f',v))[0]


def compare(action,check):
    flag=check['flag']
    if isinstance(flag,bool) or not isinstance(flag,int) or not 0<=flag<=65535:
        raise ValueError('Cancel flag must be a uint16 integer')
    opening=number(check['notBefore'])
    lo,hi=[number(v) for v in check['requiredWindow']]
    if not opening<=lo<hi:raise ValueError('Required cancellation must follow the protected phase')
    protected=check.get('protectedAttacks',[])
    if not protected:raise ValueError('Explicit protected attack identities are required')
    if action is None:return False,'Selected action is missing'
    for ref in protected:
        if ref['type'] not in (1,2):raise ValueError('Protected events must be attacks or bullets')
        found=[e for e in action['Events'] if e['Type']==ref['type'] and e['RawParameterSha256']==ref['parameterSha256']
               and bits(e['StartTime'])==ref['startBits'] and bits(e['EndTime'])==ref['endBits']]
        if len(found)!=1:return False,'Protected attack is missing, retimed or duplicated'
        if number(found[0]['EndTime'])>opening:raise ValueError('Cancel contract opens before its protected attack ends')
    intervals=[]
    for e in action['Events']:
        raw=bytes.fromhex(e['RawParameterHex'])
        selected=(e['Type']==0 and len(raw)>=4 and struct.unpack_from('<i',raw)[0]==flag
                  or e['Type']==300 and len(raw)>=2 and struct.unpack_from('<H',raw)[0]==flag)
        if not selected:continue
        start,end=number(e['StartTime']),number(e['EndTime'])
        if not start<end:return False,'Invalid cancellation window'
        if start<opening:return False,f'Cancel flag{flag} opens at{start:.6f}s before{opening:.6f}s'
        intervals.append((start,end))
    edge=lo
    for start,end in sorted(intervals):
        if start<=edge and end>edge:edge=end
    if edge<hi:return False,'Post-strike cancellation has a missing window or gap'
    return True,f'flag={flag} protectedUntil={opening:.6f}s required={lo:.6f}..{hi:.6f}s'


def audit(pk,candidate,base,profile,work):
    plan=g.read(profile)
    if plan.get('schema')!='EldenNR.ActionCancelPhase.v1':raise ValueError('Unknown action cancellation profile')
    reader=g.AnimationReader(pk,[Path(candidate),Path(base)],Path(work))
    checks=plan.get('checks',[])
    if not checks:raise ValueError('No selected cancellation checks')
    seen=set();items=[]
    for check in checks:
        target=tuple(check['target'])
        if len(target)!=2 or target in seen:raise ValueError('Invalid or duplicate cancel target')
        seen.add(target)
        good,detail=compare((reader.tae(target[0]) or {}).get(target[1]),check)
        items.append(dict(level='PASS' if good else 'FAIL',check='action-cancel-phase',object=g.clip_name(target),message=detail))
    return items
