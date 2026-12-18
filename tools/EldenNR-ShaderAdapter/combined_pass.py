"""Add the native NR combined G-buffer/velocity pass without changing material math.
Reuses the maintained NR motion equation and the author's velocity vertex outputs.
Every source varying is matched by semantic; this supports both reviewed clip
semantic pairs, not a fixed buffer/row assumption. SDK validation is mandatory.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,re
from pathlib import Path
from build_burn_ir import Module,chunks,intval,motion_code
from port_nr_buffers import ensure_struct_annotations,target_sdk_validator,material_body_contract
from verify_shader_semantics import signature,motion_digest
SYM=r'%[-$A-Za-z0-9_.]+'
def load(p):return json.loads(Path(p).read_text(encoding='utf-8-sig'))
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def save(p,v):p=Path(p);p.parent.mkdir(parents=True,exist_ok=True);p.write_text(json.dumps(v,indent=2)+'\n',encoding='utf-8')
def module(p):return Module(Path(p).read_text(encoding='utf-8-sig'))

def clip_pair(velo:Module)->tuple:
    """Recognize both X/W and Y/W current-minus-previous input expressions.
    No names, register numbers, compare thresholds or file title are guessed.
    """
    ins=signature(velo,'input');ids={intval(v[0]):k for k,v in ins.items()}
    defs=dict(re.findall(r'^\s*('+SYM+r') = ([^\n;]+)',velo.body(),re.M));inputs={};divs={};pairs={}
    for name,rhs in defs.items():
        m=re.fullmatch(r'call float @dx.op.loadInput.f32\(i32 4, i32 (\d+), i32 0, i8 (\d), i32 undef\)\s*',rhs)
        if m:inputs[name]=(ids[int(m[1])],int(m[2]))
    for name,rhs in defs.items():
        m=re.fullmatch(r'fdiv fast float ('+SYM+r'), ('+SYM+r')\s*',rhs)
        if m and m[1] in inputs and m[2] in inputs:
            a,b=inputs[m[1]],inputs[m[2]]
            if a[0]==b[0] and a[1] in [0,1] and b[1]==3:divs[name]=a
    for name,rhs in defs.items():
        m=re.fullmatch(r'fsub fast float ('+SYM+r'), ('+SYM+r')\s*',rhs)
        if m and m[1] in divs and m[2] in divs:
            a,b=divs[m[1]],divs[m[2]]
            if a[1]==b[1] and a[0]!=b[0]:pairs.setdefault((a[0],b[0]),set()).add(a[1])
    found=[k for k,v in pairs.items() if v=={0,1}]
    if len(found)!=1:raise ValueError('Current/previous clip pair is not uniquely established by velocity equations')
    pair=found[0]
    for key in pair:
        a=ins[key]
        if key[0]!='!"TEXCOORD"' or a[2]!='i8 9' or a[6:8]!=['i32 1','i8 4'] or a[9]!='i8 0':
            raise ValueError('Only actual full float4 clip varyings are supported')
    return pair

def extend(m:Module,velo:Module,vertices:list[Module],native:Module)->dict:
    if not vertices:raise ValueError('No velocity vertex producer')
    pair=clip_pair(velo);vin=signature(velo,'input');inp,out=m.signature();old={k:list(v) for k,v in signature(m,'input').items()};oldbody=m.body()
    outputs=signature(m,'output')
    if ('!"SV_Target"',(5,)) in outputs:raise ValueError('Source already has velocity target')
    if any(k[0]!='!"SV_Target"' or len(k[1])!=1 or not 0<=k[1][0]<5 for k in outputs):raise ValueError('Unknown G-buffer target interface')
    if '%nr_' in oldbody:raise ValueError('Reserved motion SSA identifiers already used')
    vertex_outputs=[signature(v,'output') for v in vertices]
    placements={}
    for key,a in old.items():
        if a[1]=='!"SV_IsFrontFace"':continue
        choices=[v.get(key) for v in vertex_outputs]
        if any(v is None or v[2]!=a[2] or v[6:8]!=a[6:8] for v in choices):raise ValueError('Velocity vertex cannot supply original material varying '+str(key))
        rows={tuple(v[8:10]) for v in choices}
        if len(rows)!=1:raise ValueError('Velocity vertex variants disagree on a material varying location')
        placements[key]=next(iter(rows))
    for key in pair:
        for vertex in vertex_outputs:
            v=vertex.get(key);p=vin[key]
            if v is None or v[2]!=p[2] or v[6:10]!=p[6:10]:raise ValueError('Velocity clip varying producer differs')
        if key in old:raise ValueError('Clip varying aliases an existing material semantic')
    last=max(intval(v[8])+intval(v[6]) for vertex in vertex_outputs for v in vertex.values())
    if last>=32:raise ValueError('Generated front face exceeds native input register capacity')
    for ref in m.items(inp):
        a=list(m.items(ref));key=m.semantic(ref)
        if key[0]=='!"SV_IsFrontFace"':a[8]='i32 '+str(last);a[9]='i8 0'
        else:a[8],a[9]=placements[key]
        m.set(ref,a)
    motionids=[]
    velocity_in,_=velo.signature()
    for key in pair:
        src=next(r for r in velo.items(velocity_in) if velo.semantic(r)==key)
        ref=m.imp(velo,src);a=list(m.items(ref));ident=len(m.items(inp));a[0]='i32 '+str(ident);a[10]=m.add(['i32 3','i32 11']);m.set(ref,a);m.set(inp,m.items(inp)+[ref]);motionids.append(ident)
    _,native_out=native.signature();r=next(r for r in native.items(native_out) if native.semantic(r)==('!"SV_Target"',(5,)))
    ref=m.imp(native,r);a=list(m.items(ref));output_id=len(m.items(out));a[0]='i32 '+str(output_id);m.set(ref,a);m.set(out,m.items(out)+[ref])
    new=signature(m,'input');cells=set()
    for a in new.values():
        if intval(a[6])!=1:raise ValueError('Array input not supported by combined-pass adapter')
        start=intval(a[8])*4+intval(a[9]);span=set(range(start,start+intval(a[7])))
        if cells&span:raise ValueError('Combined pass varying locations overlap')
        cells|=span
    state=m.items('!dx.viewIdState')[0];values=[int(x) for x in re.findall(r'i32 (-?\d+)',m.md[state])]
    if len(values)<2:raise ValueError('Truncated source ViewID state')
    ni,no=values[:2]
    if not 0<=ni<=128 or not 0<=no<=20 or len(values)!=ni+2:raise ValueError('Unsupported original ViewID dependency form')
    count=max(cells)+1;masks=[0]*count
    for key,a in old.items():
        b=new[key];src=intval(a[8])*4+intval(a[9]);dst=intval(b[8])*4+intval(b[9])
        for c in range(intval(a[7])):
            if src+c<ni:masks[dst+c]=values[src+c+2]
    for key in pair:
        a=new[key];start=intval(a[8])*4+intval(a[9]);masks[start]|=1<<20;masks[start+1]|=1<<21;masks[start+3]|=(1<<20)|(1<<21)
    words=[count,24]+masks;m.md[state]='!{['+str(len(words))+' x i32] ['+', '.join('i32 '+str(v) for v in words)+']}'
    ensure_struct_annotations(m)
    m.import_cb_type(native,7)
    # Some emission-only source programs never read cbSceneParam; the new
    # velocity output requires a separately declared native scene contract.
    if m.cb(8)[1] is None:m.import_cb_type(native,8)
    _,model=m.cb(7);_,scene=m.cb(8)
    code=motion_code(intval(model[0]),intval(scene[0]),*motionids).replace('storeOutput.f32(i32 5, i32 5,','storeOutput.f32(i32 5, i32 '+str(output_id)+',')
    annotations={'createHandle':'CreateHandle(resourceClass,rangeId,index,nonUniformIndex)',
        'loadInput.f32':'LoadInput(inputSigId,rowIndex,colIndex,gsVertexAxis)',
        'cbufferLoadLegacy.f32':'CBufferLoadLegacy(handle,regIndex)',
        'storeOutput.f32':'StoreOutput(outputSigId,rowIndex,colIndex,value)'}
    display=[]
    for line in code.splitlines():
        call=re.search(r'@dx\.op\.([A-Za-z0-9_.]+)\(',line)
        if call and ';' not in line:
            if call[1] not in annotations:raise ValueError('Unreviewed added motion operation display')
            line+='  ; '+annotations[call[1]]
        display.append(line)
    code='\n'.join(display)+'\n'
    exit='  ret void\n}'
    if m.prefix.count(exit)!=1:raise ValueError('Material does not have one verified final exit')
    m.prefix=m.prefix.replace(exit,code+exit,1)
    if m.body().replace(code,'',1)!=oldbody:raise ValueError('Original material body was modified')
    return dict(current=[pair[0][0],list(pair[0][1])],previous=[pair[1][0],list(pair[1][1])],motionInputIds=motionids,
                outputId=output_id,newOutput='SV_Target5',code=code,originalInstructionPrefixExact=True,
                varyingLocationsChangedOnlyBySemantic=True,viewIdOriginalDependenciesPreserved=True)

def effective(inventory:dict,plans:list[Path])->dict:
    result={}
    originals={(r['bundle'],r['program']):r for r in inventory['programs'] if r['side']=='source'}
    for p in plans:
        plan=load(p)
        for r in plan['programs']:
            key=(r['bundle'],r['program']);src=originals[key]
            if key in result:raise ValueError('Overlapping shader completion plans')
            if r['status']=='UNCHANGED':path=Path(src['input']);text=Path(src['main']);expected=src['sha256']
            elif r['status']=='PLANNED':
                proof=load(p.parent/'verified'/(r['key']+'.json'))
                if proof['status']!='STATIC_BUFFER_MIGRATION_VERIFIED':raise ValueError('Incomplete preceding buffer migration')
                path=Path(r['path']);text=Path(str(path)+'.txt');expected=proof['sha256']
            else:raise ValueError('Unverified buffer program state')
            if sha(path)!=expected:raise ValueError('Effective shader changed')
            result[key]=dict(row=src,path=str(path),main=str(text),sha256=expected)
    if set(result)!=set(originals):raise ValueError('Not every original source program has a completed buffer plan')
    return result

def apply_vertex_overrides(programs:dict, plan_path:Path)->None:
    plan=load(plan_path)
    if plan.get('schema')!='ShaderAdapter.VertexMaterialVarying.v1':raise ValueError('Unknown vertex supplement plan')
    seen=set()
    for row in plan['overrides']:
        key=(row['bundle'],row['program'])
        if key in seen:raise ValueError('Repeated vertex override')
        seen.add(key)
        old=programs[key];proof=load(plan_path.parent/'verified'/(row['key']+'.json'))
        if proof['status']!='STATIC_VERTEX_MATERIAL_VARYING_VERIFIED' or proof['velocitySourceSha256']!=old['sha256']:
            raise ValueError('Vertex supplement does not match effective velocity source')
        if sha(row['path'])!=proof['sha256']:raise ValueError('Supplemented vertex changed')
        programs[key]=dict(old,path=row['path'],main=row['path']+'.txt',sha256=proof['sha256'],materialScalarSupplemented=True)

def prepare(inputs:Path,plans:list[Path],out:Path,vertex_plan:Path|None=None)->dict:
    inventory=load(inputs);programs=effective(inventory,plans)
    if vertex_plan is not None:apply_vertex_overrides(programs,vertex_plan)
    nr=next(r for r in inventory['programs'] if r['side']=='native' and r['program']=='C[AMSN]_GbufVelo.ppo')
    if sha(nr['input'])!=nr['sha256']:raise ValueError('Native velocity reference changed')
    native=module(nr['reflection']);native_main=Path(nr['main']).read_text(encoding='utf-8-sig')
    native_digest=motion_digest(native_main,{('!"TEXCOORD"',(6,)):'CURRENT_CLIP',('!"TEXCOORD"',(7,)):'PREVIOUS_CLIP'})
    out.mkdir(parents=True,exist_ok=True);pixels=[];aliases=[];cache={}
    for (bundle,name),source in programs.items():
        if re.search(r'_Velo(?:_Skin)?(?:@\[cl\])?\.vpo$',name):
            aliases.append(dict(bundle=bundle,program=name.replace('_Velo','_GbufVelo'),sourceProgram=name,path=source['path'],sha256=source['sha256'],effectiveVertexByteIdentical=True,materialScalarSupplemented=source.get('materialScalarSupplemented',False)))
        if not re.search(r'_Gbuf(?:_\[A\])?\.ppo$',name):continue
        stem=name.split('_Gbuf')[0].removesuffix('_PhantomLite');velo=programs[(bundle,stem+'_Velo.ppo')]
        vertices=[s for (b,n),s in programs.items() if b==bundle and re.search(r'_Velo(?:_Skin)?(?:@\[cl\])?\.vpo$',n)]
        m=module(source['main']);before=material_body_contract(m);detail=extend(m,module(velo['main']),[module(v['main']) for v in vertices],native)
        target_sdk_validator(m)
        # Exact source semantics are recovered after removing only the added
        # native motion block, even when assembler metadata node IDs differ.
        check=Module(m.output());check.prefix=check.prefix.replace(detail['code'],'',1)
        if material_body_contract(check)!=before:raise ValueError('Combined pass source inverse failed')
        key=hashlib.sha256(m.output().encode()).hexdigest();folder=out/'programs'/key;folder.mkdir(parents=True,exist_ok=True)
        if key not in cache:
            ir=folder/'combined.ll';text=m.output()
            if ir.exists() and ir.read_text()!=text:raise ValueError('Existing combined IR differs')
            ir.write_text(text,encoding='utf-8');target=folder/'combined.ppo'
            cache[key]=dict(key=key,ir=str(ir),irSha256=sha(ir),output=str(target),source=source['path'],sourceSha256=source['sha256'],sourceMain=source['main'],rootSignature=source['row']['rootSignature'],nativeDigest=native_digest,nativeReference=nr['input'],nativeReferenceSha256=nr['sha256'],vertices=vertices,detail=detail)
        pixels.append(dict(bundle=bundle,program=name.replace('_Gbuf','_GbufVelo'),key=key,path=cache[key]['output'],sourceProgram=name))
    result=dict(schema='ShaderAdapter.CombinedPass.v1',inputs=str(inputs),inputsSha256=sha(inputs),bufferPlans=[str(p) for p in plans],compile=list(cache.values()),pixelPrograms=pixels,vertexAliases=aliases,gameplay='NOT_TESTED')
    save(out/'combined-pass-plan.json',result);print('COMBINED_PASS_PLANNED pixels='+str(len(pixels))+' unique_compile='+str(len(cache))+' vertex_aliases='+str(len(aliases)),flush=True);return result

def verify(item:dict)->dict:
    if sha(item['ir'])!=item['irSha256'] or sha(item['source'])!=item['sourceSha256'] or sha(item['nativeReference'])!=item['nativeReferenceSha256']:raise ValueError('Combined pass input changed')
    expected=module(item['ir']);actual=module(item['output']+'.txt');source=module(item['sourceMain'])
    if material_body_contract(expected)!=material_body_contract(actual):raise ValueError('Combined compiled instructions/metadata changed')
    reverse=Module(expected.output());reverse.prefix=reverse.prefix.replace(item['detail']['code'],'',1)
    if material_body_contract(reverse)!=material_body_contract(source):raise ValueError('Original G-buffer material not restored exactly')
    if chunks(item['source']).get('RTS0')!=chunks(item['output']).get('RTS0'):raise ValueError('Material root signature changed')
    # Normalize just the new output ID for the existing native-expression
    # fingerprint validator; its SV_Target semantic remains Target5.
    normalized=Module(actual.output());old='storeOutput.f32(i32 5, i32 '+str(item['detail']['outputId'])+','
    normalized.prefix=normalized.prefix.replace(old,'storeOutput.f32(i32 5, i32 5,')
    cur,prev=item['detail']['current'],item['detail']['previous'];mapping={(cur[0],tuple(cur[1])):'CURRENT_CLIP',(prev[0],tuple(prev[1])):'PREVIOUS_CLIP'}
    if motion_digest(normalized.output(),mapping)!=item['nativeDigest']:raise ValueError('New velocity expression differs from the real native NR program')
    for vertex in item['vertices']:
        if sha(vertex['path'])!=vertex['sha256']:raise ValueError('Velocity vertex changed')
        outputs=signature(module(vertex['main']),'output')
        for key,value in signature(actual,'input').items():
            if key[0]=='!"SV_IsFrontFace"':continue
            v=outputs.get(key)
            if v is None or v[2]!=value[2] or v[6:10]!=value[6:10]:raise ValueError('Compiled PS and vertex interface mismatch')
    return dict(status='STATIC_COMBINED_PASS_VERIFIED',key=item['key'],path=item['output'],sha256=sha(item['output']),sourceSha256=item['sourceSha256'],materialInverseExact=True,instructionMetadataExact=True,velocityExpressionsMatchNative=True,vertexInterfacesVerified=len(item['vertices']),gameplay='NOT_TESTED')

def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='command',required=True)
    a=sub.add_parser('prepare');a.add_argument('--inputs',type=Path,required=True);a.add_argument('--plan',type=Path,action='append',required=True);a.add_argument('--out',type=Path,required=True);a.add_argument('--vertex-plan',type=Path)
    a=sub.add_parser('verify');a.add_argument('--plan',type=Path,required=True);a.add_argument('--key',required=True);a.add_argument('--out',type=Path,required=True)
    a=p.parse_args()
    if a.command=='prepare':prepare(a.inputs,a.plan,a.out,a.vertex_plan)
    else:
        rows=[r for r in load(a.plan)['compile'] if r['key']==a.key]
        if len(rows)!=1:raise ValueError('Missing/ambiguous combined-pass record')
        proof=verify(rows[0]);save(a.out,proof);print('COMBINED_PASS_VERIFIED',a.key,flush=True)
if __name__=='__main__':main()
