"""Migrate reviewed DXIL constant-buffer reads without replacing material math.
The input inventory and review are explicit, hash-pinned local files. Only proven
system-buffer field reads are changed. Programs with unresolved review issues
remain BLOCKED, not silently accepted. Assembly uses the separate SDK entry.
"""
from __future__ import annotations
import argparse, hashlib, json, re
from pathlib import Path
from build_burn_ir import Module, chunks, tup, split_tuple
from review_nr_registers import operands, VS, BUFFERS

def digest(data:bytes)->str:return hashlib.sha256(data).hexdigest()
def read_json(path):return json.loads(Path(path).read_text(encoding='utf-8-sig'))
def write_json(path,obj):
    p=Path(path);p.parent.mkdir(parents=True,exist_ok=True)
    p.write_text(json.dumps(obj,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def rewrite_reads(text:str,moves:list[dict])->tuple[str,list[dict]]:
    """Every modified instruction is a cbuffer load or its lane extraction.
    Reverse replay must recover the entire original material body exactly.
    """
    m=Module(text);before=m.body();after=before;changes=[]
    all_loads={x['value']:x for x in operands(text)};by_load={}
    for move in moves:by_load.setdefault(move['load'],[]).append(move)
    def replace(old,new):
        nonlocal after
        if after.count(old)!=1:raise ValueError('Instruction replacement is not unique')
        after=after.replace(old,new,1);changes.append(dict(before=old,after=new))
    for load_id,items in by_load.items():
        load=all_loads[load_id]
        if not load['register'].isdecimal():raise ValueError('Unproven dynamic field rewrite')
        oldreg=int(load['register']);targets={c['value']:oldreg*16+c['lane']*4 for c in load['components']}
        for item in items:
            if item['cb']!=load['cb'] or item['kind']!=load['kind'] or item['value'] not in targets:raise ValueError('Review/operand mismatch')
            if targets[item['value']]!=item['old'] or item['new']<0 or item['new']%4:raise ValueError('Review source offset/alignment mismatch')
            targets[item['value']]=item['new']
        registers=sorted({v//16 for v in targets.values()})
        if not registers:raise ValueError('Unconsumed reviewed load')
        lines=after.splitlines();matches=[l for l in lines if re.match(r'\s*'+re.escape(load_id)+r' = call %dx\.types\.CBufRet\.',l)]
        if len(matches)!=1:raise ValueError('Load is outside the supported main entry')
        oldline=matches[0];suffix='i32 '+load['register']+')'
        if oldline.count(suffix)!=1:raise ValueError('Unexpected load grammar')
        names={registers[0]:load_id};newlines=[oldline.replace(suffix,'i32 '+str(registers[0])+')')]
        for index,register in enumerate(registers[1:],1):
            name='%nr_cb_'+re.sub(r'[^A-Za-z0-9_]','_',load_id[1:])+'_'+str(index)
            if name in before:raise ValueError('Generated SSA name collision')
            names[register]=name
            newlines.append(oldline.replace(load_id+' =',name+' =',1).replace(suffix,'i32 '+str(register)+')'))
        replace(oldline,'\n'.join(newlines))
        for component in load['components']:
            target=targets[component['value']];reg,lane=target//16,(target%16)//4
            old=component['value']+' = extractvalue %dx.types.CBufRet.'+load['kind']+' '+load_id+', '+str(component['lane'])
            new=component['value']+' = extractvalue %dx.types.CBufRet.'+load['kind']+' '+names[reg]+', '+str(lane)
            if new!=old:replace(old,new)
    reverse=after
    for change in reversed(changes):
        if reverse.count(change['after'])!=1:raise ValueError('Reverse material proof ambiguous')
        reverse=reverse.replace(change['after'],change['before'],1)
    if reverse!=before:raise ValueError('Material arithmetic changed outside reviewed reads')
    return after,changes

def ensure_struct_annotations(module:Module)->None:
    if '!dx.typeAnnotations' not in module.md:
        root=module.add(['i32 0']);module.md['!dx.typeAnnotations']=tup([root]);return
    roots=module.items('!dx.typeAnnotations')
    if not any(module.items(r)[0]=='i32 0' for r in roots):
        roots.append(module.add(['i32 0']));module.md['!dx.typeAnnotations']=tup(roots)

def target_sdk_validator(module:Module)->dict:
    """Request the installed SDK validator, never disable validation.
    This compatibility target is restricted to actual SM 6.0 / DXIL 1.0
    inputs. The SDK must still validate every instruction and interface.
    """
    model=module.items(module.items('!dx.shaderModel')[0])
    version=module.items(module.items('!dx.version')[0])
    ref=module.items('!dx.valver')[0];original=module.items(ref)
    if version!=['i32 1','i32 0'] or model[1:]!=['i32 6','i32 0']:
        raise ValueError('SDK compatibility target requires SM6.0/DXIL1.0')
    if original not in [['i32 1','i32 6'],['i32 1','i32 8'],['i32 1','i32 9']]:
        raise ValueError('Unreviewed source validator target')
    module.set(ref,['i32 1','i32 8'])
    return dict(source=original,target=['i32 1','i32 8'],shaderModel=model,dxilVersion=version,validationRequired=True)

def select_native(native:list[dict],stage:str,slot:int,items:list[dict])->dict:
    canonical=(VS if stage=='vpo' else BUFFERS).get(slot)
    candidates=[]
    for row in native:
        if Path(row['program']).suffix.lower()!='.'+stage:continue
        fields=row.get('fields',{}).get(canonical,{})
        buffers=[b for b in row['buffers'] if b['slot']==slot]
        if len(buffers)!=1 or not fields:continue
        if all(x['field'] in fields and fields[x['field']][0]<=x['new']<fields[x['field']][0]+fields[x['field']][1] for x in items):
            candidates.append(row)
    if not candidates:raise ValueError(f'No exact native schema for {stage}/cb{slot}/{canonical}')
    schemas={json.dumps((next(b for b in r['buffers'] if b['slot']==slot)['main'][6],r['fields'][canonical]),sort_keys=True) for r in candidates}
    if len(schemas)!=1:raise ValueError(f'Ambiguous native buffer schema for {stage}/cb{slot}')
    return candidates[0]

def prepare(inputs:Path,review:Path,out:Path)->dict:
    inventory=read_json(inputs);reviews=read_json(review)
    by_key={(x['bundle'],x['program']):x for x in reviews};native=[x for x in inventory['programs'] if x['side']=='native']
    out.mkdir(parents=True,exist_ok=True);rows=[];compiled={};blocked=[]
    for row in inventory['programs']:
        if row['side']!='source':continue
        key=(row['bundle'],row['program']);r=by_key[key]
        expected=r['sha256'][0] if isinstance(r['sha256'],list) else r['sha256']
        if expected!=row['sha256'] or digest(Path(row['input']).read_bytes())!=expected:raise ValueError('Source inventory identity mismatch')
        if r['issues']:
            blocked.append(dict(bundle=key[0],program=key[1],issues=r['issues']));continue
        if not r['moves']:
            rows.append(dict(bundle=key[0],program=key[1],status='UNCHANGED',path=row['input'],sha256=row['sha256']));continue
        cache_key=digest((row['sha256']+json.dumps(r['moves'],sort_keys=True)).encode())
        if cache_key not in compiled:
            folder=out/'programs'/cache_key;folder.mkdir(parents=True,exist_ok=True)
            text=Path(row['main']).read_text(encoding='utf-8-sig');m=Module(text);original=m.body()
            rewritten,changes=rewrite_reads(text,r['moves']);m.prefix=m.prefix.replace(original,rewritten,1)
            references=[]
            for slot in sorted({v['cb'] for v in r['moves']}):
                items=[v for v in r['moves'] if v['cb']==slot];reference=select_native(native,r['stage'],slot,items)
                nr=Module(Path(reference['reflection']).read_text(encoding='utf-8-sig'))
                ensure_struct_annotations(m);m.import_cb_type(nr,slot)
                references.append(dict(slot=slot,program=reference['program'],sha256=reference['sha256'],buffer=nr.cb(slot)[1]))
            validator=target_sdk_validator(m)
            ir=m.output();irpath=folder/'adapted.ll'
            if irpath.exists() and irpath.read_text(encoding='utf-8')!=ir:raise ValueError('Existing planned IR changed: use a distinct output')
            irpath.write_bytes(ir.encode('utf-8'))
            target=folder/('adapted.'+r['stage'])
            item=dict(key=cache_key,source=row['input'],sourceMain=row['main'],sourceSha256=row['sha256'],ir=str(irpath),irSha256=digest(ir.encode()),output=str(target),rootSignature=row['rootSignature'],changes=changes,moves=r['moves'],nativeReferences=references,validator=validator)
            compiled[cache_key]=item
        rows.append(dict(bundle=key[0],program=key[1],status='PLANNED',key=cache_key,path=compiled[cache_key]['output']))
    plan=dict(schema='ShaderAdapter.NrBufferPort.v1',inputs=str(inputs),inputsSha256=digest(inputs.read_bytes()),review=str(review),reviewSha256=digest(review.read_bytes()),programs=rows,compile=list(compiled.values()),blocked=blocked,state='PARTIAL_REVIEW_BLOCKED' if blocked else 'PLANNED')
    write_json(out/'buffer-port-plan.json',plan)
    print('BUFFER_PORT_PLANNED programs='+str(len(rows))+' unique_compile='+str(len(compiled))+' blocked='+str(len(blocked)),flush=True)
    return plan

def material_body_contract(module:Module)->str:
    """Compare metadata contents rather than assembler-assigned node numbers.
    Instruction order, SSA values, operands and control-flow hints are retained.
    Unknown or cyclic metadata is rejected, not stripped from the comparison.
    """
    cache={};active=set();distinct_ids={}
    def expand(ref):
        if ref in cache:return cache[ref]
        if ref in active or len(active)>128:raise ValueError('Cyclic/oversized instruction metadata')
        raw=module.md[ref]
        if raw.startswith('distinct '):
            atoms=split_tuple(raw[len('distinct '):])
            if len(atoms)<3 or atoms[0]!=ref or atoms[1]!='!"dx.controlflow.hints"' or not all(re.fullmatch(r'i32 -?\d+',x) for x in atoms[2:]):
                raise ValueError('Unreviewed distinct instruction metadata')
            identity=distinct_ids.setdefault(ref,len(distinct_ids))
            result=['distinct-self-controlflow-hint',identity,*atoms[1:]]
            cache[ref]=result;return result
        active.add(ref)
        atoms=module.items(ref)
        result=[expand(x) if re.fullmatch(r'!\d+',x) else x for x in atoms]
        active.remove(ref);cache[ref]=result;return result
    body=module.body()
    if '"' in body:raise ValueError('Unreviewed quoted literal in shader body')
    return re.sub(r'!\d+',lambda m:'!CONTENT'+json.dumps(expand(m[0]),separators=(',',':')),body)

def signature_records(data:bytes)->tuple:
    # DXBC ISG1/OSG1 signature records: stream, string offset, semantic index,
    # system value, component type, register, masks, precision. Only the string
    # pool's deduplication and trailing alignment are nonsemantic storage.
    import struct
    if len(data)<8:raise ValueError('Truncated signature header')
    count,offset=struct.unpack_from('<II',data)
    if offset!=8 or count>128 or offset+32*count>len(data):raise ValueError('Unsupported signature record bounds')
    records=[]
    for i in range(count):
        row=list(struct.unpack_from('<6I2BHI',data,offset+i*32));name_at=row[1]
        if name_at<offset+32*count or name_at>=len(data):raise ValueError('Invalid signature name offset')
        end=data.find(b'\0',name_at,min(len(data),name_at+256))
        if end<0 or end==name_at:raise ValueError('Invalid signature name terminator')
        name=data[name_at:end].decode('ascii')
        row[1]=name;records.append(tuple(row))
    return tuple(records)

def interface_chunk_equal(tag:str,before:bytes|None,after:bytes|None)->bool:
    if before==after:return True
    if tag not in ['ISG1','OSG1'] or before is None or after is None:return False
    try:return signature_records(before)==signature_records(after)
    except (ValueError,UnicodeError):return False

def verify_one(item:dict)->dict:
    source=Path(item['source']);target=Path(item['output']);ir=Path(item['ir'])
    if digest(source.read_bytes())!=item['sourceSha256'] or digest(ir.read_bytes())!=item['irSha256']:raise ValueError('Input changed during assembly')
    expected=Module(ir.read_text(encoding='utf-8'));actual=Module(Path(str(target)+'.txt').read_text(encoding='utf-8-sig'))
    if material_body_contract(expected)!=material_body_contract(actual):raise ValueError('Assembled material instructions/metadata differ from reviewed IR')
    original=Module(Path(item['sourceMain']).read_text(encoding='utf-8-sig')).body();reverse=expected.body()
    for c in reversed(item['changes']):
        if reverse.count(c['after'])!=1:raise ValueError('Compiled material reverse proof ambiguous')
        reverse=reverse.replace(c['after'],c['before'],1)
    if reverse!=original:raise ValueError('Compiled material computation was not preserved')
    a,b=chunks(source),chunks(target)
    for tag in ['RTS0','ISG1','OSG1','SFI0']:
        if not interface_chunk_equal(tag,a.get(tag),b.get(tag)):raise ValueError('Original shader interface changed: '+tag)
    if actual.items(actual.items('!dx.valver')[0])!=item['validator']['target']:raise ValueError('Compiled validator target changed')
    if actual.items(actual.items('!dx.version')[0])!=item['validator']['dxilVersion']:raise ValueError('Compiled DXIL model changed')
    for r in item['nativeReferences']:
        if actual.cb(r['slot'])[1][6]!=r['buffer'][6]:raise ValueError('Compiled native buffer size differs')
    return dict(key=item['key'],status='STATIC_BUFFER_MIGRATION_VERIFIED',sourceSha256=item['sourceSha256'],sha256=digest(target.read_bytes()),irSha256=item['irSha256'],path=str(target),arithmeticReverseExact=True,instructionMetadataContentsExact=True,interfacesPreserved=True,nativeSchemas=item['nativeReferences'],validator=item['validator'],gameplay='NOT_TESTED')

def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='command',required=True)
    b=sub.add_parser('prepare');b.add_argument('--inputs',type=Path,required=True);b.add_argument('--review',type=Path,required=True);b.add_argument('--out',type=Path,required=True)
    v=sub.add_parser('verify');v.add_argument('--plan',type=Path,required=True);v.add_argument('--key',required=True);v.add_argument('--out',type=Path,required=True)
    a=p.parse_args()
    if a.command=='prepare':prepare(a.inputs,a.review,a.out)
    else:
        plan=read_json(a.plan);items=[x for x in plan['compile'] if x['key']==a.key]
        if len(items)!=1:raise ValueError('Missing/ambiguous compilation key')
        result=verify_one(items[0]);write_json(a.out,result);print('BUFFER_PORT_VERIFIED',a.key,flush=True)
if __name__=='__main__':main()
