"""Read-only DXIL operand-to-NR-buffer contract review, including stripped names.

Reflection is supplementary: resource range IDs and actual CB registers identify
all loads. Unknown fields, moved dynamic ranges and incompatible source aliases
remain explicit failures, never silently interpreted as the native layout.
"""
from __future__ import annotations
import argparse,collections,hashlib,json,re
from pathlib import Path
from inspect_contracts import reflect
from dxil_integer_range import IntegerValues

SYMBOL=r'%[-$A-Za-z0-9_.]+'
HANDLES=re.compile(r'('+SYMBOL+r') = call %dx\.types\.Handle @dx\.op\.createHandle\(i32 57, i8 2, i32 (\d+), i32 ([^,]+), i1 (?:false|true)\)')
LOADS=re.compile(r'('+SYMBOL+r') = call %dx\.types\.CBufRet\.(f32|i32) @dx\.op\.cbufferLoadLegacy\.[^(]+\(i32 59, %dx\.types\.Handle ('+SYMBOL+r'), i32 ([^)]+)\)')
BUFFERS={1:'cbTextureTilingScale',2:'cbMatDynParam',3:'cbMtdParam',4:'cbInstanceData',5:'cbLight',7:'cbModelParam',8:'cbSceneParam',9:'cbPerFrame'}
VS={2:'cbMatDynParam',4:'cbInstanceData',5:'cbObjMatrix',6:'cbPrevObjMatrix',7:'cbvModelParam',8:'cbSceneParam',10:'cbInstanceIdxParam',11:'cbTexScroll',12:'cbClothCancelObjMatrix',13:'cbPrevClothCancelObjMatrix'}

def binding_names(text:str)->dict[int,str]:
    result={}
    for line in text.splitlines():
        m=re.fullmatch(r';\s*(.*?)\s+cbuffer\s+NA\s+NA\s+CB\d+\s+cb(\d+)\s+1\s*',line)
        if m:result[int(m[2])]=m[1].strip()
    return result

def operands(text:str)->list[dict]:
    handles={m[1]:(int(m[2]),m[3].strip()) for m in HANDLES.finditer(text)}
    names=binding_names(text);out=[]
    for m in LOADS.finditer(text):
        value,kind,handle,register=m.groups()
        if handle not in handles:raise ValueError('unresolved constant-buffer handle '+handle)
        _,cb=handles[handle]
        if not cb.isdecimal():raise ValueError('dynamic CB binding '+cb)
        cb=int(cb)
        components=[]
        for e in re.finditer(r'('+SYMBOL+r') = extractvalue %dx\.types\.CBufRet\.'+kind+' '+re.escape(value)+r', ([0-3])\b',text):
            components.append(dict(value=e[1],lane=int(e[2])))
        if not components:
            # Some author shaders retain dead loads. Prove there is no use,
            # rather than inventing a whole-vector consumer or dropping one.
            occurrences=re.findall(re.escape(value)+r'(?![-$A-Za-z0-9_.])',text)
            if len(occurrences)==1:continue
            raise ValueError('unreviewed whole-vector buffer consumer '+value)
        out.append(dict(value=value,kind=kind,handle=handle,cb=cb,name=names.get(cb,''),register=register.strip(),components=components))
    return out

def candidates(fields:dict,offset:int):
    return [(name,tuple(v)) for name,values in fields.items() for v in values if v[0]<=offset<v[0]+v[1]]

def dynamic_fields_unchanged(source:dict,native:dict,registers,components)->bool:
    if not registers:return False
    for register in registers:
        if not 0<=register<16384:return False
        for component in components:
            offset=register*16+component['lane']*4
            matches=candidates(source,offset)
            if not matches:return False
            for name,field in matches:
                targets=[tuple(v) for v in native.get(name,[]) if tuple(v[1:])==tuple(field[1:])]
                if not targets or {v[0]+offset-field[0] for v in targets}!={offset}:return False
    return True

def analyze(text:str,source:dict,native:dict,stage:str)->dict:
    reflected=reflect(text);table=VS if stage=='vpo' else BUFFERS
    result=dict(moves=[],dynamic=[],issues=[],reads=0)
    integer_values=IntegerValues(text)
    for load in operands(text):
        slot=load['cb'];canonical=table.get(slot)
        # Per-material/tile payload belongs to the matching authored MATBIN;
        # its custom fields do not have to exist in a different native material.
        if slot in [1,3] and stage!='vpo':continue
        if canonical is None:
            result['issues'].append(dict(kind='unknown-register',load=load));continue
        own=reflected.get(load['name'],{})
        # A real canonical reflection wins over the union of other shaders'
        # same-named but pass-specific model buffers. Raw/stripped buffers use
        # only their explicitly known register contract.
        sf={name:[list(v)] for name,v in own.items()} if load['name']==canonical and own else source.get(canonical,{})
        nf=native.get(canonical,{})
        if not sf or not nf:
            result['issues'].append(dict(kind='missing-canonical-contract',canonical=canonical,load=load));continue
        if not load['register'].isdecimal():
            possible=integer_values.values(load['register'])
            if possible is not None and dynamic_fields_unchanged(sf,nf,possible,load['components']):
                result['dynamic'].append(dict(cb=slot,canonical=canonical,value=load['value'],expression=load['register'],registerValues=sorted(possible),proof='finite-integer-SSA-set; every consumed field unchanged'))
                continue
            # Dynamic array indexing is safe without rewriting ONLY when every
            # possible declared field retains offset, extent, type and stride.
            changes=[name for name,values in sf.items() if not name.startswith(canonical+'_pad') and any(tuple(v) not in [tuple(x) for x in nf.get(name,[])] for v in values)]
            if changes:result['issues'].append(dict(kind='dynamic-changed-layout',canonical=canonical,changed=changes,load=load))
            else:result['dynamic'].append(dict(cb=slot,canonical=canonical,value=load['value'],expression=load['register']))
            continue
        oldregister=int(load['register'])
        for comp in load['components']:
            offset=oldregister*16+comp['lane']*4;result['reads']+=1
            matches=candidates(sf,offset)
            # The author's raw alpha/ambient model structs implement the FC_
            # model contract, not the unrelated shadow-projection pass layout.
            if canonical=='cbModelParam' and load['name'].startswith('Er'):
                matches=[(name,v) for name,v in matches if name.startswith('FC_') or name.startswith('cbModelParam_pad')]
            targets=[];missing=[]
            for name,v in matches:
                mapped=[tuple(n) for n in nf.get(name,[]) if tuple(n[1:])==tuple(v[1:])]
                if len(mapped)!=1:missing.append(name);continue
                targets.append((mapped[0][0]+offset-v[0],name))
            unique={n for n,_ in targets}
            if len(unique)!=1 or not matches or missing:
                result['issues'].append(dict(kind='field-not-proven',canonical=canonical,cb=slot,name=load['name'],offset=offset,matches=matches,targets=targets,missing=missing,load=load['value'],component=comp['value']))
                continue
            target=next(iter(unique))
            if target!=offset:
                result['moves'].append(dict(cb=slot,canonical=canonical,field=targets[0][1],load=load['value'],handle=load['handle'],kind=load['kind'],value=comp['value'],old=offset,new=target))
    return result

PROGRAM_SUFFIXES=frozenset({'.vpo','.ppo','.gpo','.hpo','.dpo','.cpo'})
METADATA_SUFFIXES=frozenset({'.metaparam'})

def classify_member(member:dict)->str:
    """Metadata is inventoried, not misrepresented as an executable program.
    An unknown member or a program without its dump still fails closed.
    """
    suffix=Path(member['name']).suffix.lower()
    if suffix in METADATA_SUFFIXES:return 'metadata'
    if suffix not in PROGRAM_SUFFIXES:raise ValueError('unrecognized shader bundle member: '+member['name'])
    if not member.get('dump'):raise ValueError('program has no offline DXIL dump: '+member['name'])
    return suffix[1:]

def stage_contracts(inventory:dict)->dict:
    """Do not conflate a pixel material buffer with a compute shadow buffer.
    Only named full reflection populates the stage-specific fallback schema.
    Raw arrays remain consumers, never fictitious named layout evidence.
    """
    stages={};seen=set()
    for bundle in inventory['bundles']:
        side=bundle['side']
        for member in bundle['members']:
            stage=classify_member(member)
            if stage=='metadata':continue
            key=(side,stage,member['sha256'])
            if key in seen:continue
            seen.add(key)
            refs=reflect(Path(member['dump']).read_text(encoding='utf-8-sig'))
            target=stages.setdefault(stage,{}).setdefault(side,{})
            for cb,fields in refs.items():
                if not cb.startswith('cb'):continue
                dest=target.setdefault(cb,{})
                for name,value in fields.items():
                    values=dest.setdefault(name,[]);value=list(value)
                    if value not in values:values.append(value)
    return stages

def main()->None:
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--inventory',type=Path,required=True);p.add_argument('--contracts',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    inventory=json.loads(a.inventory.read_text(encoding='utf-8-sig'));contracts=json.loads(a.contracts.read_text(encoding='utf-8-sig'))['contracts'];a.out.mkdir(parents=True,exist_ok=True)
    stages=stage_contracts(inventory)
    (a.out/'contracts-by-stage.json').write_text(json.dumps(stages,indent=2)+'\n',encoding='utf-8')
    cache={};rows=[];metadata=[];counts=collections.Counter();unique_issues={}
    for bundle in inventory['bundles']:
        if bundle['side']!='source':continue
        for member in bundle['members']:
            stage=classify_member(member)
            actual=hashlib.sha256(Path(member['path']).read_bytes()).hexdigest()
            if actual!=member['sha256'].lower():raise ValueError('inventory hash mismatch: '+member['name'])
            if stage=='metadata':
                metadata.append(dict(bundle=bundle['bundle'],name=member['name'],path=member['path'],sha256=actual,role='bundle-metadata; not DXIL; semantic conversion separately verified'))
                continue
            key=(member['sha256'],stage)
            if key not in cache:
                text=Path(member['dump']).read_text(encoding='utf-8-sig')
                try:review=analyze(text,stages[stage].get('source',{}),stages[stage].get('native',{}),stage)
                except Exception as error:review=dict(moves=[],dynamic=[],reads=0,issues=[dict(kind='parser-reject',detail=str(error))])
                cache[key]=review
            review=cache[key];rows.append(dict(bundle=bundle['bundle'],program=member['name'],sha256=key,path=member['path'],dump=member['dump'],stage=stage,**review))
            for issue in review['issues']:
                k=(issue['kind'],issue.get('canonical'),issue.get('cb'),issue.get('name'),issue.get('offset'),tuple(issue.get('missing',[])),issue.get('detail'))
                counts[str(k)]+=1;unique_issues.setdefault(str(k),dict(example=member['name'],dump=member['dump'],issue=issue))
    (a.out/'program-register-contracts.json').write_text(json.dumps(rows,indent=2)+'\n',encoding='utf-8')
    (a.out/'metadata-members.json').write_text(json.dumps(metadata,indent=2)+'\n',encoding='utf-8')
    summary=dict(state='REVIEW_ONLY_NOT_COMPATIBILITY_ACCEPTANCE',metadataMembers=len(metadata),programs=len(rows),uniquePrograms=len(cache),withMoves=sum(bool(r['moves']) for r in rows),withIssues=sum(bool(r['issues']) for r in rows),dynamicPrograms=sum(bool(r['dynamic']) for r in rows),issues=[dict(key=k,count=v,**unique_issues[k]) for k,v in counts.most_common()])
    (a.out/'summary.json').write_text(json.dumps(summary,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:v for k,v in summary.items() if k!='issues'}),flush=True)
    for row in summary['issues'][:30]:print(json.dumps(row),flush=True)
if __name__=='__main__':main()
