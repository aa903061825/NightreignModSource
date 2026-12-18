"""Patch only the native exposure transport over a frozen passing SFX plan.

The source HLSL has a strict inverse. Existing native pixel graft, SDK assembler
and validator are reused. This entry never builds VS, models, MATBINs or FXRs.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,re,subprocess
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_math import native_exposure_transport,NATIVE_EXPOSURE_HEADER,NATIVE_EXPOSURE_FACTOR
from material_native_dxil import source_rgba
from build_burn_ir import intval,chunks
from build_unity_native import sig_rows

def verify_gain(module):
    """Read the actual compiled scalar graph, matched by binding/byte offset."""
    body=module.body()
    defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^  (%\w+) = (.+)$',body,re.M)}
    resources={}
    for name,value in defs.items():
        m=re.fullmatch(r'call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 (\d+), i32 (\d+), i1 false\)',value)
        if m:resources[name]=int(m[2])
    loads={}
    for name,value in defs.items():
        m=re.fullmatch(r'call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32\(i32 59, %dx.types.Handle (%\w+), i32 (\d+)\)',value)
        if m and m[1] in resources:loads[name]=(resources[m[1]],int(m[2]))
    fields={}
    for name,value in defs.items():
        m=re.fullmatch(r'extractvalue %dx.types.CBufRet.f32 (%\w+), (\d+)',value)
        if m and m[1] in loads:fields[name]=(*loads[m[1]],int(m[2]))
    rounded={name for name,value in defs.items() if (m:=re.fullmatch(r'call float @dx.op.unary.f32\(i32 26, float (%\w+)\)',value)) and fields.get(m[1])==(2,0,1)}
    pre={name for name,field in fields.items() if field==(8,72,2)}
    branches={}
    for name,value in defs.items():
        m=re.fullmatch(r'fcmp(?: fast)? (oeq|une) float (%\w+), 2.000000e\+00',value)
        if m and m[2] in rounded:branches[name]=m[1]
    gain=[];lowering={}
    for name,value in defs.items():
        m=re.fullmatch(r'select i1 (%\w+), float (\S+), float (\S+)',value)
        if m and m[1] in branches:
            a,b=m[2],m[3]
            if (branches[m[1]]=='oeq' and a=='1.000000e+00' and b in pre) or (branches[m[1]]=='une' and b=='1.000000e+00' and a in pre):
                gain.append(name);lowering[name]='select'
    # Current DXC emits a branch+phi when the scene read is conditional. Check
    # the two actual predecessors and the load block, not just matching values.
    blocks={};defined_in={};block='0'
    for line in body.splitlines():
        label=re.match(r'^; <label>:(\d+)|^([\w.]+):',line)
        if label:block=label[1] or label[2]
        if line.strip():blocks.setdefault(block,[]).append(line.strip())
        definition=re.match(r'^  (%\w+) =',line)
        if definition:defined_in[definition[1]]=block
    for name,value in defs.items():
        if not value.startswith('phi float '):continue
        pairs=re.findall(r'\[ (\S+), %(\w+) \]',value)
        if len(pairs)!=2:continue
        merge=defined_in[name];incoming={bb:v for v,bb in pairs}
        for start,lines in blocks.items():
            branch=next((re.fullmatch(r'br i1 (%\w+), label %(\w+), label %(\w+)',x) for x in lines if x.startswith('br i1 ')),None)
            if not branch or branch[1] not in branches:continue
            true,false=branch[2],branch[3]
            exposure_block=false if branches[branch[1]]=='oeq' else true
            one_block=true if branches[branch[1]]=='oeq' else false
            value_from_exposure=incoming.get(exposure_block)
            if one_block!=merge or incoming.get(start)!='1.000000e+00' or value_from_exposure not in pre:continue
            if defined_in[value_from_exposure]!=exposure_block or blocks[exposure_block][-1]!='br label %'+merge:continue
            gain.append(name);lowering[name]='conditional branch + two-predecessor phi'
    if len(gain)!=1:raise ValueError('Compiled native exposure condition differs from actual Soft_NoLight')
    def depends(atom,needle,seen=None):
        if atom==needle:return True
        seen=set() if seen is None else seen
        if atom in seen:return False
        seen.add(atom)
        return any(depends(x,needle,seen.copy()) for x in re.findall(r'%\w+',defs.get(atom,'')))
    stores=[]
    for line in body.splitlines():
        m=re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 (\d+), float ([^)]+)\)',line)
        if m:stores.append((int(m[1]),int(m[2]),m[3]))
    rgb=[s for s in stores if s[0]==0 and s[1]<3]
    alpha=[s for s in stores if s[1]==3]
    if len(rgb)!=3 or not all(depends(s[2],gain[0]) for s in rgb):raise ValueError('Actual exposure factor does not control all source RGB outputs')
    if any(depends(s[2],gain[0]) for s in alpha):raise ValueError('Exposure factor changed source alpha')
    _,cb=module.cb(2)
    if cb is None or intval(cb[6])!=272:raise ValueError('Actual native dynamic cbuffer extent differs')
    return dict(bufferRegister=2,fieldByteOffset=4,byteExtent=272,roundOpcode=26,mode2Factor=1,
        otherFactor=dict(bufferRegister=8,fieldByteOffset=1160),rgbDependent=True,alphaIndependent=True,
        actualLowering=lowering[gain[0]])

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!='EldenNR.UnityVfx.ExposureRepair.v1':raise ValueError('Unknown exposure recipe')
    out=Path(r['output']).resolve()
    if out.exists():raise FileExistsError('Fresh exposure output required')
    frozen=load(check(r['frozenSweep']))
    if frozen['state']!='ALL_REPORTED_SCOPES_COLLECTED_BEFORE_IMPLEMENTATION':raise ValueError('Frozen combined failure sweep required')
    old=load(check(r['frozenPlan']));oldproof=load(check(r['frozenProof']));packed=load(check(r['frozenPacked']))
    if oldproof['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING' or len(old['profiles'])!=17 or len(old['sourcePsBindings'])!=26:raise ValueError('Complete passing V7 source plan required')
    dxc=check(r['dxc']);frame,_=executable(check(r['nativeFrameReference']),dxc)
    plan=copy.deepcopy(old);plan.update(recipe=pin(recipe_path),compile=[])
    native_asm=check(r['nativePixelEvidence']).read_text(encoding='utf-8-sig')
    evidence=['float FC_BlendMode;                           ; Offset:    4',
      '%331 = fcmp fast une float %313, 2.000000e+00',
      '%333 = select i1 %331, float %332, float 1.000000e+00',
      '%332 = extractvalue %dx.types.CBufRet.f32 %306, 2']
    if not all(s in native_asm for s in evidence):raise ValueError('Actual native mode2 exposure branch evidence differs')
    selected=[p for p in plan['profiles'] if p['blend']==2]
    expected=set(r['affectedFamilies'])
    if len(selected)!=15 or {p['privateFamily'] for p in selected}!=expected:raise ValueError('Frozen exposure family scope differs')
    compiled={};cache={};audits=[];out.mkdir(parents=True)
    for profile in selected:
        old_helper=check(profile['helper']);hlsl=old_helper.with_suffix('.hlsl')
        raw=hlsl.read_text(encoding='utf8');patched=native_exposure_transport(raw)
        key=hashlib.sha256(raw.encode()).hexdigest()
        if key not in compiled:
            directory=out/'helpers'/key;directory.mkdir(parents=True)
            source=directory/'source.hlsl';source.write_text(patched,encoding='utf8');helper=directory/'source.dxil'
            reusable=[x for x in r.get('reuseHelpers',[]) if check(x['hlsl']).read_text(encoding='utf8')==patched]
            if reusable:
                if len(reusable)!=1:raise ValueError('Ambiguous unchanged helper reuse')
                helper.write_bytes(check(reusable[0]['helper']).read_bytes())
            else:
                result=subprocess.run([str(dxc),'-T','ps_6_0','-E','main','-Ges','-Fo',str(helper),str(source)],capture_output=True)
                if result.returncode:raise RuntimeError(result.stderr.decode('utf8',errors='replace'))
            hm,_=executable(helper,dxc,False);graph=verify_gain(hm)
            audit=load(check(profile['audit']));audit['nativeExposurePolicy']=graph
            audit_path=directory/'audit.json';save(audit_path,audit)
            protection=dict(oldHlsl=pin(hlsl),newHlsl=pin(source),
                originalHlslInverseExact=patched.removeprefix(NATIVE_EXPOSURE_HEADER).replace(NATIVE_EXPOSURE_FACTOR,'color.rgb*=nrScene[72].z;',1)==raw,
                sourcePixelAlphaUvCurvesHdrTextUnchanged=True,nativeGain=graph,
                originalAudit=profile['audit'],newAudit=pin(audit_path))
            save(directory/'exposure-proof.json',protection);audits.append(protection)
            compiled[key]=(helper,hm,audit_path)
        helper,hm,audit_path=compiled[key]
        profile.update(helper=pin(helper),audit=pin(audit_path),exposurePatched=True)
        for member in profile['members']:
            if member['operation']!='pixel':continue
            old_program=Path(member['output'])
            previous=next(x for x in oldproof['programs'] if x['output']==str(old_program))
            if sha(old_program)!=previous['sha256']:raise ValueError('Frozen previous pixel proof changed')
            ck=hashlib.sha256((member['source']['sha256']+sha(helper)).encode()).hexdigest()
            if ck not in cache:
                stage=out/'programs'/ck;stage.mkdir(parents=True)
                src=check(member['source']);copy_path=stage/src.name;copy_path.write_bytes(src.read_bytes())
                mod,_=executable(copy_path,dxc)
                _,dynamic=mod.cb(2)
                if dynamic is None or intval(dynamic[6])!=272:raise ValueError('Target has no proved original b2/272-byte dynamic buffer')
                proof=source_rgba(mod,hm,frame)
                if any(x['kind']==2 and x['register']==2 for x in proof['addedResources']):raise ValueError('Exposure repair introduced a new native resource binding')
                proof['nativeExposure']=verify_gain(hm)
                ir=stage/'native.ll';ir.write_text(mod.output(),encoding='utf8')
                dst=stage/'native.ppo';proof_path=stage/'proof-input.json';save(proof_path,proof)
                item=dict(key=ck,operation='pixel',source=member['source'],sourceCache=str(copy_path),
                    ir=str(ir),irSha256=sha(ir),output=str(dst),rootSignature=str(copy_path.with_suffix(copy_path.suffix+'.rootsig')),
                    proof=str(proof_path),helper=pin(helper),previousProgram=pin(old_program))
                plan['compile'].append(item);cache[ck]=item
            member['output']=cache[ck]['output']
    count=sum(m['operation']=='pixel' for p in selected for m in p['members'])
    if count!=30 or len(cache)!=28 or len(compiled)!=14:raise ValueError('Frozen actual exposure replacement coverage differs')
    plan.update(exposureDelta=dict(changedFamilies=15,changedPixelMembers=count,newNativePrograms=len(cache),newHelpers=len(compiled),
        sourceMathAlphaUvHdrInverseExact=True,vertexProgramsUnchanged=True,allMaterialBindingsUnchanged=True,
        nativeFactor='round_ne(b2.FC_BlendMode)==2 ? 1 : b8.SC_PreExposure',gameplay=False),
        frozenPacked=r['frozenPacked'],sourcePins=old['sourcePins']+[r[k] for k in ['frozenPlan','frozenProof','frozenPacked','frozenSweep','nativePixelEvidence']],
        unchangedVerification=r['frozenProof'])
    save(out/'plan.json',plan);save(out/'source-protection.json',dict(helpers=audits,sourcePsBindingsExact=plan['sourcePsBindings']==old['sourcePsBindings']))
    print('V8_EXPOSURE_PREPARED',json.dumps(plan['exposureDelta']))

def verify(plan_path):
    plan=load(plan_path);r=load(check(plan['recipe']));dxc=check(r['dxc']);sdkproof=load(Path(plan_path).parent/'verified.json')
    if sdkproof['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING' or len(sdkproof['programs'])!=28:raise ValueError('Changed pixel SDK proof required')
    results=[]
    for item in plan['compile']:
        current,_=executable(item['output'],dxc);previous,_=executable(check(item['previousProgram']),dxc)
        if chunks(item['output'])['RTS0']!=chunks(item['previousProgram']['path'])['RTS0']:raise ValueError('Frozen V7 pixel root signature changed')
        for stage in ['input','output']:
            if sig_rows(current,stage)!=sig_rows(previous,stage):raise ValueError('Frozen V7 pixel interface changed')
        helper,_=executable(check(item['helper']),dxc,False);gain=verify_gain(helper)
        if current.cb(2)[1]!=previous.cb(2)[1]:raise ValueError('Original native dynamic buffer resource record changed')
        results.append(dict(output=item['output'],sha256=sha(item['output']),previousProgram=item['previousProgram'],
            originalPixelInterfaceExact=True,originalNativeRootExact=True,nativeDynamicBufferRecordExact=True,nativeFactor=gain))
    save(Path(plan_path).parent/'exposure-verified.json',dict(schema='EldenNR.UnityVfx.ExposureProof.v1',
        state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',plan=pin(plan_path),sdkProof=pin(Path(plan_path).parent/'verified.json'),
        sourceProtection=pin(Path(plan_path).parent/'source-protection.json'),delta=plan['exposureDelta'],programs=results,
        unchangedProof=plan['unchangedVerification'],noVertexCompilerRun=True,gameplay=False))
    print('V8_EXPOSURE_NATIVE_FACTOR_AND_V7_INTERFACE_PASS',len(results),'changed pixel programs')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('mode',choices=['prepare','verify']);p.add_argument('input')
    a=p.parse_args();(prepare if a.mode=='prepare' else verify)(a.input)
