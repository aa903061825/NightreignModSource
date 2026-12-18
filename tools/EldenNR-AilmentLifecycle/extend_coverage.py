"""Extend retained enemy-only ailment routing; preserve native player rows and ABI guards.
Consumes exact InspectParamRows reports and committed project ID reservations.
It creates a separate PARAM clone plan and generated header, never edits a game file.
"""
from __future__ import annotations
import argparse, hashlib, json, re
from pathlib import Path

def load(path: Path): return json.loads(path.read_text(encoding='utf-8-sig'))
def sha(path: Path) -> str: return hashlib.sha256(path.read_bytes()).hexdigest()
def save(path: Path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2)+'\n', encoding='utf8')
def indexed(doc):
    result={}
    for row in doc['rows']:
        if row['id'] in result: raise ValueError('Duplicate requested PARAM ID')
        result[row['id']]={c['internalName']:c['value'] for c in row['cells']}
    return result

def prepare(full:Path,index:Path,header:Path,reserve:Path,settlement_reserve:Path,burst:Path,regulation:Path,output:Path):
    output.mkdir(parents=True,exist_ok=True)
    full_doc=load(full); all_doc=load(index); burst_doc=load(burst)
    expected=all_doc['regulationSha256'].lower()
    if any(d['regulationSha256'].lower()!=expected for d in [full_doc,burst_doc]):raise ValueError('Mixed source regulation exports')
    all_rows=indexed(all_doc); selected=indexed(full_doc); bursts=indexed(burst_doc)
    source=header.read_text('utf-8-sig'); start=source.index('inline constexpr AilmentMapping kMappings[] = {'); end=source.index('};',start)+2
    old=[tuple(map(int,m)) for m in re.findall(r'\{(\d+),\s*(\d+),\s*([25])\}',source[start:end])]
    if not old or old!=sorted(old) or len({m[0] for m in old})!=len(old):raise ValueError('Invalid retained routing table')
    for src,dst,state in old:
        if src not in all_rows or dst not in all_rows or all_rows[dst]['stateInfo']!=state:raise ValueError(('Missing retained owner',src,dst))
    def allocation(path,request):
        d=load(path)
        if d['status']!='PASS' or not d['committed']:raise ValueError('Uncommitted ID allocation')
        x=next(r['reservation'] for r in d['results'] if r['requestId']==request)
        return list(range(x['start'],x['end']+1))
    ids=allocation(reserve,'ailment-v3-missing-enemy-entries'); burst_ids=allocation(settlement_reserve,'ailment-v3-enemy-settlement')
    if len(ids)<len(selected) or len(burst_ids)!=2 or any(i in all_rows for i in ids+burst_ids):raise ValueError('Invalid allocated IDs')
    mapped={a for a,b,c in old}|{b for a,b,c in old}; ops=[]; added=[]; excluded=[]
    def clone(src,dst,fields):
        ops.append({'type':'cloneMatchingRow','targetParam':'SpEffectParam','sourceParam':'SpEffectParam','sourceRowId':src,'sourceFieldMatches':{},'targetRowId':dst,'targetRowName':f'[Enemy ailment lifecycle] {src}','insertion':'after-target-id-group','fieldOverrides':fields})
    for slot,(src,f) in zip(ids,sorted(selected.items())):
        if src in mapped or f['stateInfo'] not in [2,5] or max(f['poizonAttackPower'],f['diseaseAttackPower'])<=0:raise ValueError(('Not an unbound buildup entry',src))
        if f['cycleOccurrenceSpEffectId'] not in [-1,504,505,1120] or f['replaceSpEffectId'] not in [-1,9909430,9909440]:
            excluded.append({'source':src,'reservedUnusedId':slot,'reason':'Separate authored successor chain requires its own adaptation','cycle':f['cycleOccurrenceSpEffectId'],'replace':f['replaceSpEffectId']});continue
        if any(f.get(k,0)>0 for k in ['invocationConditionsStateChange1','invocationConditionsStateChange2','invocationConditionsStateChange3']) or f['atkOccurrenceSpEffectId']>0:raise ValueError(('Conditional/on-hit source requires separate review',src))
        state=f['stateInfo']; values={'effectEndurance':0.2,'motionInterval':99,'changeHpRate':0,'changeHpPoint':0,'replaceSpEffectId':9909430 if state==2 else 9909440,'cycleOccurrenceSpEffectId':-1,'spCategory':10004 if state==2 else 10005,'iconId':-1,'spEffectTextId_1':-1,'eraseOnBonfireRecover':1}
        clone(src,slot,values);added.append((src,slot,state))
    settlements=[]
    for src,dst,dot,cure in [(1621,burst_ids[0],9909431,1623),(97761001,burst_ids[1],9909441,97761003)]:
        f=bursts[src]
        if f['stateInfo']!=0 or f['spCategory']!=0 or f['replaceSpEffectId']!=cure or f['cycleOccurrenceSpEffectId']!=-1 or f['changeHpRate']!=1.7 or f['changeHpPoint']!=250:raise ValueError(('Unexpected burst authority',src))
        clone(src,dst,{'spCategory':10})
        settlements.append({'input':src,'output':dst,'dot':dot,'cure':cure})
    combined=sorted(old+added)
    table='inline constexpr AilmentMapping kMappings[] = {\n'+''.join(f'  {{{a}, {b}, {c}}},\n' for a,b,c in combined)+'};'
    generated='#define AILMENT_RETAIN_ORIGINAL_GATES 1\n'+source[:start]+table+source[end:]
    generated+='\n#define AILMENT_LAYER_SETTLEMENT 1\nstruct LayerSettlement {int input; int output; int dot;};\ninline constexpr LayerSettlement kSettlements[] = {\n'+''.join(f'  {{{s["input"]},{s["output"]},{s["dot"]}}},\n' for s in settlements)+'};\n'
    h=output/'AilmentContract.generated.h'
    if h.exists():raise ValueError('Output contract already exists')
    h.write_text(generated,encoding='utf8')
    save(output/'plan.json',{'schemaVersion':2,'conflictPolicy':'error','expectedInputSha256':sha(regulation),'operations':ops})
    report={'schema':'EldenNR.AilmentCoverageExtension.v1','status':'PREPARED_GAMEPLAY_PENDING','sourceRegulationSha256':expected,'buildInputSha256':sha(regulation),'retainedHeaderSha256':sha(header),'retainedMappingCount':len(old),'addedMappings':[{'source':a,'enemy':b,'state':c} for a,b,c in added],'excluded':excluded,'settlements':settlements,'allMappings':[{'source':a,'enemy':b,'state':c} for a,b,c in combined],'originalRowsModified':False,'startupGuardsUnchanged':source[end:] in generated,'perLayerBurstBasis':'Existing 1.7 percent maxHP plus 250; new candidate consumes N private layers for N native burst instances; not an already accepted design'}
    save(output/'coverage.json',report)
    print(json.dumps({'retained':len(old),'added':len(added),'total':len(combined),'excluded':excluded,'settlements':len(settlements)}))

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for n in ['full','index','header','reserve','settlement-reserve','burst','regulation','output']:p.add_argument('--'+n,type=Path,required=True)
    a=p.parse_args();prepare(a.full,a.index,a.header,a.reserve,a.settlement_reserve,a.burst,a.regulation,a.output)
