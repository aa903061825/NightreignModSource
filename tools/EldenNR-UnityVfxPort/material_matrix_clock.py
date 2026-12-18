"""Opt-in selected-preview SFX matrix clock, over the frozen native ABI.

Only non-skinned Forward vertex programs change. Pixel programs, material
metadata, original native UV mapping and other passes remain protected.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,math,re,struct
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_preview import compile_helper
from material_preview_common import affine_hlsl
from material_vertex import renderer_hlsl,append_vertex
from material_native_dxil import source_transport
from material_display_contract import code_only
from build_unity_native import canonical,sig_rows,metadata_tree
from build_burn_ir import chunks,intval,Module
from combined_pass import signature
from unity_native_hlsl import scalar,vector

SCHEMA='EldenNR.UnityVfx.MatrixClock.v1'
TRANSPORT='saturate(length(native b5 column X)/length(column Y)-1)'
FIRE_PS={'-3654834835427395277','-5528312190548477645','2594129957508184371'}

def f32(v):
    v=struct.unpack('<f',struct.pack('<f',v))[0]
    if not math.isfinite(v):raise ValueError('Non-finite matrix clock input')
    return 0.0 if v==0 else v

def clock_code():
    return '''float sourceMatrixAge(float3 x,float3 y){
float ly=length(y);return ly>0?saturate(length(x)/ly-1.0f):0.0f;}
float sourceIdentity(float key){return round(key*1024.0f)*(1.0f/1024.0f);}
'''

def add_clock_output(text):
    old='float clip1:SV_ClipDistance1;};'
    if text.count(old)!=1:raise ValueError('Actual full native helper result required')
    text=text.replace(old,'float clip1:SV_ClipDistance1;float4 transport:COLOR0;};',1)
    old='return result;}'
    if text.count(old)!=1:raise ValueError('Single source result exit required')
    text=text.replace(old,'result.transport=float4(0,0,age,0);return result;}',1)
    return text

def common_source(particles):
    original=affine_hlsl(particles)
    old='sourceMatrices(saturate(nrScroll[0].w),saturate(nrScroll[0].z),modelLinear,normalMatrix);'
    new='float age=sourceMatrixAge(float3(a.x,b.x,c.x),float3(a.y,b.y,c.y));\nsourceMatrices(age,sourceIdentity(saturate(nrScroll[0].z)),modelLinear,normalMatrix);'
    if original.count(old)!=1:raise ValueError('Unique original source matrix age consumer required')
    text=original.replace(old,new,1)
    text=text.replace('Result main(Input input){',clock_code()+'Result main(Input input){',1)
    text=add_clock_output(text)
    # This inverse covers every literal source matrix/normal/key and native
    # camera/root operation; the new clock/output are the only text edits.
    inverse=text.replace('float4 transport:COLOR0;','',1)
    inverse=inverse.replace('result.transport=float4(0,0,age,0);','',1)
    inverse=inverse.replace(clock_code(),'',1).replace(new,old,1)
    if inverse!=original:raise ValueError('Common matrix-clock source inverse failed')
    return text,dict(originalSourceSha256=hashlib.sha256(original.encode()).hexdigest(),matrixAndNormalTextInverseExact=True,clockInput=TRANSPORT,sourceParticles=len(particles),sourceKeys=[p['birthRandom'] for p in particles])

def scalar_history(name,p,component):
    keys=[]
    for s in p['samples']:
        pair=(f32(s['ageSeconds']),f32(s['stretch'][component]))
        if keys and pair[0]==keys[-1][0]:
            if pair[1]!=keys[-1][1]:raise ValueError('Unequal native fire values at one float32 time')
            continue
        if keys and pair[0]<keys[-1][0]:raise ValueError('Unordered native fire history')
        keys.append(pair)
    if len(keys)<2 or keys[0][0]!=0:raise ValueError('Full native fire size history required')
    if all(v==keys[0][1] for t,v in keys):return f'float {name}(float t){{return {scalar(keys[0][1])};}}\n',keys
    code=[f'float {name}(float t){{',f'if(t<={scalar(keys[0][0])})return {scalar(keys[0][1])};']
    for (ta,a),(tb,b) in zip(keys,keys[1:]):
        code.append(f'if(t<{scalar(tb)})return lerp({scalar(a)},{scalar(b)},(t-{scalar(ta)})/{scalar(f32(tb-ta))});')
    code+=['return '+scalar(keys[-1][1])+';}']
    return '\n'.join(code)+'\n',keys

def fire_source(profile,particles):
    ref=Path(check(profile['previewRenderer']['vertexHelper'])).with_suffix('.hlsl')
    original=ref.read_text('utf8')
    original=original.replace('\r\n','\n')
    contract=profile['previewRenderer']['contract']
    if contract['kind']!='SelectedPreviewStretch' or not contract['freeform'] or contract['signedLengthSign']!=-1:raise ValueError('Exact frozen fire renderer contract required')
    funcs=[];cases=[];histories=[]
    for i,p in enumerate(sorted(particles,key=lambda p:p['birthRandom'])):
        a,ak=scalar_history(f'sourceWidth{i}',p,'width');b,bk=scalar_history(f'sourceLength{i}',p,'signedLength')
        if any(v<0 for t,v in ak) or any(v>0 for t,v in bk):raise ValueError('Frozen fire width/length sign differs')
        funcs += [a,b]
        cases.append(f'if(key=={scalar(p["birthRandom"])}){{float t=age*{scalar(f32(p["lifetimeSeconds"]))};return float2(sourceWidth{i}(t),sourceLength{i}(t));}}')
        histories.append(dict(uid=p['uid'],sourcePsId=p['sourcePsId'],key=p['birthRandom'],life=f32(p['lifetimeSeconds']),width=ak,signedLength=bk))
    methods='\n'.join(funcs)+'float2 sourceFireSize(float age,float key){\n'+''.join(cases)+'return float2(0,0);}\n'
    old='float age=saturate(nrScroll[0].w),seed=saturate(nrScroll[0].z);'
    new='float age=sourceMatrixAge(oldX,oldY),seed=sourceIdentity(saturate(nrScroll[0].z));'
    if original.count(old)!=1:raise ValueError('Unique frozen fire age consumer required')
    text=original.replace(old,new,1)
    edits=[(old,new)]
    old='float signedLength=size.y*'+scalar(-1)+';'
    new='float2 sourceSize=sourceFireSize(age,seed);float signedLength=sourceSize.y;'
    if text.count(old)!=1:raise ValueError('Frozen native signedLength consumer required')
    text=text.replace(old,new,1);edits.append((old,new))
    old='float3 local=input.position*float3(size.x,signedLength,size.z);'
    new='float3 local=input.position*float3(sourceSize.x,signedLength,1.0f);'
    if text.count(old)!=1:raise ValueError('Frozen native width consumer required')
    text=text.replace(old,new,1);edits.append((old,new))
    if contract['rotateWithDirection']:
        old='float3 axis=normalize(oldY)*'+scalar(-1)+';'
        new='float3 axis=normalize(oldY);'
        if text.count(old)!=1:raise ValueError('Frozen signed native axis consumer required')
        text=text.replace(old,new,1);edits.append((old,new))
    text=text.replace('Result main(Input input){',clock_code()+methods+'Result main(Input input){',1)
    # Renderer helper emits spaced return; normalize exactly for add_clock_output.
    if text.count('return result;\n}')!=1:raise ValueError('Frozen fire renderer exit required')
    text=text.replace('return result;\n}','return result;}',1)
    text=add_clock_output(text)
    inverse=text.replace('float4 transport:COLOR0;','',1).replace('result.transport=float4(0,0,age,0);','',1)
    inverse=inverse.replace(clock_code()+methods,'',1).replace('return result;}','return result;\n}',1)
    for a,b in reversed(edits):inverse=inverse.replace(b,a,1)
    if inverse!=original:raise ValueError('Fire matrix clock/size source inverse failed')
    return text,dict(originalRendererSource=pin(ref),sourceEulerCameraAndAxisInverseExact=True,requiredAxisSignAdaptation='Positive Y bounds now replaces old negative signedLength Y; normalize(newY) equals normalize(oldNegativeY)*-1',history=histories,clockInput=TRANSPORT,sizeInterpolation='Same original native property float32 time/value keys; elapsed=decodedAge*actualFloat32Life; piecewise linear.',sourceParticles=len(particles))

def helper_clock_stores(helper):
    h=copy.deepcopy(helper);body=h.body();row=signature(h,'output').get(('!"COLOR"',(0,)))
    if row is None or row[7]!='i8 4':raise ValueError('Compiled float4 clock output required')
    ident=intval(row[0]);removed=[]
    lines=[]
    for line in body.splitlines():
        match=re.search(rf'@dx.op.storeOutput.f32\(i32 5, i32 {ident}, i32 0, i8 ([0-3]), float ([^)]+)\)',line)
        if match and int(match[1])!=2:
            if float(match[2])!=0:raise ValueError('Unexpected helper rawUV/key write')
            removed.append(line);continue
        lines.append(line)
    if len(removed)!=3:raise ValueError('Exactly three zero placeholder stores required')
    h.prefix=h.prefix.replace(body,'\n'.join(lines))
    if not re.search(rf'@dx.op.storeOutput.f32\(i32 5, i32 {ident}, i32 0, i8 2,',h.body()):raise ValueError('Clock output missing')
    return h,dict(helperSignature=row,removedOnlyZeroPlaceholderStores=removed,rawUvAndKeyNativeStoresPreserved=True)

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!=SCHEMA:raise ValueError('Unknown opt-in matrix-clock recipe')
    out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
    if (out/'plan.json').exists():raise FileExistsError('Completed matrix-clock plan exists')
    frozen=load(check(r['frozenPacked']));base_common=load(check(r['commonPlan']));base_fire=load(check(r['firePlan']));inputs=load(check(r['actualVertices']));scene=load(check(r['targetScene']));retained=load(check(r['retainedInputs']));draw=load(check(r['mainReadback']));dxc=check(r['dxc'])
    check(r['nativeCarrierContract'])
    if draw['nativeAgeTransport']!='MatrixScaleRatio' or draw['nativeModelParticles']!=68:raise ValueError('Actual typed matrix-clock Main68 producer required')
    drawn={p['uid']:p for p in draw['particles']};scene_particles={p['uid']:p for p in scene['particles']}
    actual_common=retained['particles'];fire=[scene_particles[u] for u,p in drawn.items() if p['rendererMode']==1]
    if len(actual_common)!=33 or len(fire)!=35 or {p['sourcePsId'] for p in fire}!=FIRE_PS:raise ValueError('Frozen actual consumer population differs')
    for q in draw['particles']:
        a=q['nativeAgeInterface'];b=q['nativeModelTransformPolicy']['uniformConservativeBoundsScale']
        if b<=0 or a['sizeY']!=b or a['sizeZ']!=b or a['sizeX']!=dict(kind='Linear',start=b,end=2*b,duration=f32(q['lifeSeconds'])):raise ValueError('Actual matrix carrier bounds/life contract differs')
        if q['rendererMode']==4 and not q['nativeModelTransformPolicy']['identityLocalRotation']:raise ValueError('Source Common needs identity local carrier')
    profiles=[];compiled=[];audits=[]
    for family in frozen['shaderMembers']:
        fid=family['privateFamily'];p=next((x for x in base_common['profiles'] if x['privateFamily']==fid),None)
        if p:
            ids={x['sourcePsId'] for x in base_common['sourcePsBindings'] if x['privateFamily']==fid}
            particles=[x for x in actual_common if x['sourcePsId'] in ids];code,audit=common_source(particles);kind='CommonAffine'
        else:
            p=next((x for x in base_fire['profiles'] if x['privateFamily']==fid),None)
            if p is None or p['sourceMaterial']['name']!='mat_fire_113':raise ValueError('Unexpected private matrix-clock owner')
            ids={x['sourcePsId'] for x in base_fire['sourcePsBindings'] if x['privateFamily']==fid}
            particles=[x for x in fire if x['sourcePsId'] in ids];code,audit=fire_source(p,particles);kind='FireStretch'
        if not particles:raise ValueError('Empty actual renderer owner')
        helper,hm=compile_helper(code,out/'helpers'/fid,r,'vs_6_0');filtered,clock=helper_clock_stores(hm)
        audit.update(context=p['key'],family=fid,kind=kind,helper=pin(helper),compiledClockStoreFilter=clock,sourceParticles=len(particles),uids=[x['uid'] for x in particles],preservedPixelSourceMath=True)
        ap=out/'helpers'/fid/'audit.json';save(ap,audit);audits.append(pin(ap))
        for row in [x for x in inputs['programs'] if x['family']==fid]:
            if row['privateName'] not in [fid+'_Fwd.vpo',fid+'_Fwd@[cl].vpo']:raise ValueError('Only actual non-skinned Forward VPO allowed')
            original=next(x for x in p['members'] if x['sourceName']==row['sourceName']);source=check(original['source']);folder=out/'programs'/hashlib.sha256((fid+row['privateName']+sha(helper)).encode()).hexdigest();folder.mkdir(parents=True,exist_ok=True);cached=folder/source.name;cached.write_bytes(source.read_bytes());m,_=executable(cached,dxc)
            proof=source_transport(m);proof['vertexSupplement']=append_vertex(m,filtered,dict(policy='Actual selected source matrix-clock consumer; only COLOR0.z helper store; source alpha and original UV/key untouched',sourceCppExact=False));proof['clockStoreFilter']=clock;proof['sourceAudit']=pin(ap)
            ir=folder/'native.ll';ir.write_text(m.output(),'utf8');pf=folder/'proof-input.json';save(pf,proof)
            compiled.append(dict(family=fid,privateName=row['privateName'],sourceName=row['sourceName'],operation='vertex',source=original['source'],sourceCache=str(cached),reference=row['file'],ir=str(ir),irSha256=sha(ir),output=str(folder/'native.vpo'),rootSignature=str(cached.with_suffix(cached.suffix+'.rootsig')),proof=pin(pf),helper=pin(helper)))
        profiles.append(dict(family=fid,context=p['key'],kind=kind,sourceParticles=len(particles),helper=pin(helper),audit=pin(ap)))
        print('MATRIX_HELPER_PREPARED',len(profiles),fid,kind,len(particles),flush=True)
    if len(compiled)!=30 or len(profiles)!=15 or sum(p['sourceParticles'] for p in profiles)!=68:raise ValueError('Exact matrix-clock consumer coverage differs')
    plan=dict(schema=SCHEMA,state='PREPARED',recipe=pin(recipe_path),profiles=profiles,compile=compiled,sourcePins=[r[x] for x in ['frozenPacked','commonPlan','firePlan','actualVertices','targetScene','retainedInputs','mainReadback','mainRecipe','nativeCarrierContract']],sourceAudits=audits,sourceParticles=68,pixelMembersChanged=0,nonForwardAndSkinUnchanged=True,gameplay=False)
    save(out/'plan.json',plan);print('MATRIX_CLOCK_PREPARED 15 families 30 VPO 68 particles',flush=True)

def verify(plan_path):
    plan=load(plan_path);r=load(check(plan['recipe']));dxc=check(r['dxc']);rows=[]
    for item in plan['compile']:
        original,_=executable(item['sourceCache'],dxc);current,_=executable(item['output'],dxc);previous,_=executable(check(item['reference']),dxc);proof=load(check(item['proof']));body=current.body();marker='  br label %xy_stretch_entry'
        if body.count(marker)!=1:raise ValueError('Compiled single helper boundary differs')
        tail=body[body.index(marker):].rsplit('}',1)[0]
        if code_only(tail)!=code_only(proof['vertexSupplement']['insertedCode']):raise ValueError('Compiled matrix/clock helper instructions differ')
        restored=body[:body.index(marker)]+'  ret void\n}'
        prepared=Module(Path(item['ir']).read_text('utf8'))
        def body_contract(module,text):
            recovered=copy.deepcopy(module);recovered.prefix=recovered.prefix.replace(recovered.body(),text)
            # The maintained contract expands instruction metadata by contents,
            # including precise/control-flow hints; numeric IDs may be assigned
            # differently by the assembler. No metadata is dropped.
            return code_only(canonical(recovered))
        expected=proof['nativeBody'].replace('  ret void',proof['insertedCode']+'  ret void')
        if body_contract(current,restored)!=body_contract(prepared,expected):raise ValueError('Compiled native transport differs')
        ident=proof['outputId']
        restored='\n'.join(line for line in restored.splitlines() if '%xy_age_' not in line and not re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(ident)+',',line))
        if body_contract(current,restored)!=body_contract(original,original.body()):raise ValueError('Compiled original native instruction inverse failed')
        ident=proof['outputId'];stores=re.findall(rf'@dx.op.storeOutput.f32\(i32 5, i32 {ident}, i32 0, i8 ([0-3]), float ([^)]+)\)',tail)
        if len(stores)!=1 or stores[0][0]!='2':raise ValueError('Helper changed native rawUV/key stores')
        if chunks(item['output'])['RTS0']!=chunks(item['reference']['path'])['RTS0'] or chunks(item['output'])['RTS0']!=chunks(item['sourceCache'])['RTS0']:raise ValueError('Native matrix clock root signature differs')
        for stage in ['input','output']:
            if sig_rows(current,stage)!=sig_rows(previous,stage):raise ValueError('Actual V12 matrix-clock interface differs')
        if metadata_tree(current,current.resource_root())!=metadata_tree(previous,previous.resource_root()):raise ValueError('Actual V12 native resource table differs')
        rows.append(dict(family=item['family'],privateName=item['privateName'],operation='vertex',output=item['output'],sha256=sha(item['output']),nativeRootExact=True,nativeInterfaceExact=True,fullCompiledInstructionInverseExact=True,sourceHelperInstructionsExact=True,onlyClockOutputComponentZ=True,previous=item['reference']))
    for p in plan['sourcePins']+plan['sourceAudits']:check(p)
    save(Path(plan_path).parent/'verified.json',dict(schema=SCHEMA,state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',programs=rows,sourceParticles=68,pixelMembersChanged=0,gameplay=False,boundaries=['Native b5 axis ratio carrier is authored/read back; actual native selected rendering remains manual-test pending.','Source affine matrices and original Stretch/Euler formulas are reused. Original cross-engine camera/depth/postprocessing boundaries remain.']))
    print('MATRIX_CLOCK_COMPILED_PASS 30 VPO; source pixels unchanged',flush=True)

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('mode',choices=['prepare','verify']);a.add_argument('path');v=a.parse_args();(prepare if v.mode=='prepare' else verify)(v.path)
