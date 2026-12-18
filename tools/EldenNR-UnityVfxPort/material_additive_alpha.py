"""Opt-in adapter for source-premultiplied RGB over native SrcAlpha/One.

The existing Common producer remains unchanged by default. This entry clones
pinned completed helpers, changes only their final native adapter, and reuses
source_rgba/material_build for actual native program graft and SDK readback.
"""
from __future__ import annotations
import argparse,copy,hashlib,re
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_preview import compile_helper
from material_native_dxil import source_rgba
from build_burn_ir import chunks
from build_unity_native import sig_rows

SCHEMA='EldenNR.UnityVfx.CommonAdditiveAlphaAdapterRepair.v1'
OLD='color.a*=nativeAlpha;\ncolor.rgb*=nativeAlpha;\n'
NEW='''float sourceAlpha=color.a;
color.rgb=sourceAlpha>0.0f ? color.rgb/sourceAlpha : float3(0.0f,0.0f,0.0f);
color.a*=nativeAlpha;
'''
ENTRY='NativeResult main(NativeInput input){'

def compiled_adapter_flow(module):
    body=module.body().split('  br label %xy_helper_entry',1)[1]
    defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^\s*(%[\w.]+) = (.*)$',body,re.M)}
    handles=set(re.findall(r'(%[\w.]+) = call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 \d+, i32 4, i1 false\)',body))
    loads=set(re.findall(r'(%[\w.]+) = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32\(i32 59, %dx.types.Handle ('+'|'.join(re.escape(x) for x in handles)+r'), i32 [^)]+\)',body))
    load_names={x[0] for x in loads}
    native_alphas={var for var,expr in defs.items() if (m:=re.fullmatch(r'extractvalue %dx.types.CBufRet.f32 (%[\w.]+), 3',expr)) and m[1] in load_names}
    outputs={}
    for t,c,v in re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 (\d+), float ([^)]+)\)',body):outputs[int(t),int(c)]=v
    alpha=outputs[0,3]
    if outputs[1,3]!=alpha:raise ValueError('Source alpha target consumers differ')
    m=re.fullmatch(r'fmul(?: fast)? float (\S+), (\S+)',defs.get(alpha,''))
    if not m:raise ValueError('Actual final alpha multiplication missing')
    native=next((v for v in m.groups() if v in native_alphas),None)
    if native is None:raise ValueError('Native mulCol alpha producer missing')
    source=next(v for v in m.groups() if v!=native)
    def deps(var,seen=None):
        seen=set() if seen is None else seen
        if var in seen:return seen
        seen.add(var)
        for value in re.findall(r'%[\w.]+',defs.get(var,'')):
            if value in defs:deps(value,seen)
        return seen
    guard=[v for v,e in defs.items() if re.fullmatch(r'fcmp(?: fast)? ogt float '+re.escape(source)+r', 0\.000000e\+00',e)]
    if len(guard)!=1 or 'br i1 '+guard[0] not in body:raise ValueError('Actual positive-source-alpha guard missing')
    rgb=[]
    for c in range(3):
        values=deps(outputs[0,c]);divides=[v for v in values if re.fullmatch(r'fdiv(?: fast)? float \S+, '+re.escape(source),defs.get(v,''))]
        zeros=[v for v in values if defs.get(v,'').startswith(('phi float','select i1')) and '0.000000e+00' in defs[v]]
        if native in values or len(divides)!=1 or not zeros:raise ValueError('Actual additive RGB/alpha dataflow differs')
        rgb.append(dict(output=outputs[0,c],divide=divides[0],sourceAlphaDenominator=source,zeroGuardValues=zeros,nativeAlphaInRgb=False))
    return dict(actualCompiledRgb=rgb,sourceAlpha=source,nativeAlpha=native,alphaOutput=alpha,positiveGuard=guard[0],nativeAlphaMultipliedOnceInAlpha=True)

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!=SCHEMA or r['nativeContract']!='SourcePremultiplied_RGB_to_NR_SrcAlpha_One':raise ValueError('Explicit additive adapter opt-in required')
    frozen=load(check(r['frozenPlan']));sdk_proof=load(check(r['frozenSdkProof']));capture=load(check(r['sourceCapture']))
    if sdk_proof['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING':raise ValueError('Completed frozen native program proof required')
    selected=set(r['contexts'])
    if not selected or len(selected)!=len(r['contexts']):raise ValueError('Exact unique selected contexts required')
    out=Path(r['output'])
    if out.exists():raise FileExistsError('Fresh opt-in additive output required')
    out.mkdir(parents=True)
    profiles=[copy.deepcopy(p) for p in frozen['profiles'] if p['key'] in selected]
    if len(profiles)!=len(selected):raise ValueError('Selected additive owner missing')
    reference=check(r['frameReference']);cached_frame=out/'sources'/reference.name;cached_frame.parent.mkdir();cached_frame.write_bytes(reference.read_bytes());frame,_=executable(cached_frame,check(r['dxc']))
    plan=copy.deepcopy(frozen);plan.update(schema=SCHEMA,recipe=pin(recipe_path),compile=[],profiles=profiles,sourcePins=[r[k] for k in ['frozenPlan','frozenSdkProof','sourceCapture','frameReference']])
    plan['sourcePsBindings']=[p for p in frozen['sourcePsBindings'] if p['context'] in selected]
    adapter_rows=[];guarded=[]
    for p in profiles:
        if p['blend']!=4:raise ValueError('Native material request must be reviewed additive mode4')
        rows=[v for v in capture['rows'] if v['sourceMaterial']['name']==p['sourceMaterial']['name']]
        if not rows or any(v['previewRoute']!='Common.enhance' or v['uniforms']['premultiply']!=1 or v['state']['blendSrc']!=201 or v['state']['blendDst']!=201 or v['uniforms']['nativeEffectEnable']!=0 for v in rows):raise ValueError('Actual source premultiply/ONE-ONE producer not proved')
        old_helper=check(p['helper']);check(p['audit']);old_hlsl=check(r['helperSources'][p['key']]);original_bytes=old_hlsl.read_bytes();text=old_hlsl.read_text('utf8');newline='\r\n' if b'\r\n' in original_bytes else '\n'
        if text.count(ENTRY)!=1:raise ValueError('Single reviewed native adapter entry required')
        prefix,entry=text.split(ENTRY)
        if entry.count(OLD)!=1 or prefix.count(OLD):raise ValueError('Reviewed final RGB/alpha adapter changed')
        changed=prefix+ENTRY+entry.replace(OLD,NEW,1)
        restored=changed.replace(NEW,OLD,1)
        if restored.replace('\n',newline).encode()!=original_bytes or changed.split(ENTRY)[0]!=prefix:raise ValueError('Literal source GLSL/math/curves inverse differs')
        folder=out/'helpers'/p['key'];helper,hm=compile_helper(changed,folder,r)
        old_delta=OLD.replace('\n',newline).encode();new_delta=NEW.replace('\n',newline).encode();actual_new=(folder/'source.hlsl').read_bytes()
        if actual_new.replace(new_delta,old_delta,1)!=original_bytes:raise ValueError('Written HLSL byte inverse differs')
        proof=dict(schema=SCHEMA,operation='Only final native additive RGB adapter',originalHlsl=pin(old_hlsl),originalHelper=p['helper'],newHlsl=pin(folder/'source.hlsl'),newHelper=pin(helper),oldAdapter=OLD,newAdapter=NEW,sourceNewline=newline,literalSourcePrefixSha256=hashlib.sha256(original_bytes.split(ENTRY.encode())[0]).hexdigest(),sourceHlslInverseExact=True,sourceFragmentMathCurvesHdrUnchanged=True,sourceCapture=r['sourceCapture'],sourceStates=[v['state'] for v in rows],nativePrefixDiscardKept=True,alpha='source A * native N unchanged',rgb='source A>0 ? source Cp/A : 0; no final RGB*N',nativeExposure='Unchanged final native conditional factor',gameplay=False)
        proof_path=folder/'adapter-source-proof.json';save(proof_path,proof);adapter_rows.append(dict(context=p['key'],proof=pin(proof_path),helper=pin(helper)))
        p['helper']=pin(helper);p['audit']=pin(proof_path)
        for m in p['members']:
            m['selectedAdditiveChanged']=False
            if m['operation']!='pixel':continue
            if not m['sourceName'].endswith(('_Fwd.ppo','_Fwd_[A].ppo')):raise ValueError('Only actual Forward pixels supported')
            previous=next(v for v in sdk_proof['programs'] if v['output']==m['output'])
            previous_pin=dict(path=m['output'],sha256=previous['sha256']);check(previous_pin);guarded.append(previous_pin)
            key=hashlib.sha256((m['source']['sha256']+sha(helper)).encode()).hexdigest();stage=out/'programs'/key;stage.mkdir(parents=True)
            source=check(m['source']);cache=stage/source.name;cache.write_bytes(source.read_bytes());native,_=executable(cache,check(r['dxc']))
            graft=source_rgba(native,hm,frame);ir=stage/'native.ll';ir.write_text(native.output(),encoding='utf8');save(stage/'proof-input.json',graft)
            item=dict(key=key,operation='pixel',source=m['source'],sourceCache=str(cache),ir=str(ir),irSha256=sha(ir),output=str(stage/'native.ppo'),rootSignature=str(cache.with_suffix(cache.suffix+'.rootsig')),proof=str(stage/'proof-input.json'),helper=pin(helper),previousProgram=previous_pin,privateName=m['privateName'],privateFamily=p['privateFamily'],context=p['key'])
            plan['compile'].append(item);m['output']=item['output'];m['selectedAdditiveChanged']=True
        plan['sourcePins'].extend([r['helperSources'][p['key']],proof['originalHelper']])
    plan['sourcePins'].extend(guarded);plan['additiveDelta']=dict(contexts=sorted(selected),pixelMembers=len(plan['compile']),sourceAdapterProofs=adapter_rows,allNativeDiscardCallsKept=True,allVsFxrMaterialGeometryTextureUnchanged=True)
    if len(plan['compile'])!=len(selected)*2:raise ValueError('Exact Forward member coverage differs')
    save(out/'plan.json',plan);print('ADDITIVE_PREPARED',len(plan['compile']))

def verify(plan_path):
    plan=load(plan_path);r=load(check(plan['recipe']));sdk=load(Path(plan_path).parent/'verified.json');rows=[]
    if sdk['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING' or len(sdk['programs'])!=len(plan['compile']):raise ValueError('Actual scoped SDK/graft readback required')
    for adapter in plan['additiveDelta']['sourceAdapterProofs']:
        proof=load(check(adapter['proof']));old=check(proof['originalHlsl']).read_bytes();new=check(proof['newHlsl']).read_bytes()
        newline=proof['sourceNewline']
        if new.replace(NEW.replace('\n',newline).encode(),OLD.replace('\n',newline).encode(),1)!=old:raise ValueError('Source arithmetic inverse changed')
    for item in plan['compile']:
        current=Path(item['output']);verified=next(p for p in sdk['programs'] if p['output']==str(current))
        if sha(current)!=verified['sha256'] or not verified['nativeInstructionInverseExact'] or not verified['sourceHelperInstructionsExact']:raise ValueError('Native compiled instruction proof missing')
        stage=current.parent;previous=check(item['previousProgram']);cached=stage/'v10-previous.ppo'
        if not cached.exists():cached.write_bytes(previous.read_bytes())
        if sha(cached)!=item['previousProgram']['sha256']:raise ValueError('Frozen comparison byte pin differs')
        now,_=executable(current,check(r['dxc']));old,_=executable(cached,check(r['dxc']))
        if chunks(current)['RTS0']!=chunks(previous)['RTS0']:raise ValueError('Native root changed')
        if any(sig_rows(now,k)!=sig_rows(old,k) for k in ['input','output']):raise ValueError('Native interface changed')
        marker='  br label %xy_helper_entry';prefix=now.body().split(marker)[0]
        expected=2 if '_[A]' in item['privateName'] else 0
        if sum(bool(re.search(r'^\s*call void @dx.op.discard',line)) for line in prefix.splitlines())!=expected:raise ValueError('Unexpected native prefix discard mutation')
        flow=compiled_adapter_flow(now)
        rows.append(dict(context=item['context'],privateFamily=item['privateFamily'],privateName=item['privateName'],program=pin(current),v10=item['previousProgram'],sourceRoot=item['source'],nativeRootExact=True,nativeInterfaceExact=True,nativeInstructionInverseExact=True,sourceHelperInstructionsExact=True,nativePrefixDiscardCount=expected,nativePrefixDiscardKept=True,compiledAdapterFlow=flow))
    save(Path(plan_path).parent/'additive-verified.json',dict(schema=SCHEMA,state='FOUR_NATIVE_PIXEL_ADAPTERS_STATIC_PASS_GAMEPLAY_PENDING',programs=rows,sourceAdapterProofs=plan['additiveDelta']['sourceAdapterProofs'],unchanged=['Source GLSL/HDR/premultiply/curves','V10 VS/interface/root','MATBIN/FXR/model/texture','Native donor discard (Root postprocess owns that separate scope)'],gameplay=False))
    print('ADDITIVE_COMPILED_READBACK_PASS',len(rows))

if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('mode',choices=['prepare','verify']);parser.add_argument('input');args=parser.parse_args();(prepare if args.mode=='prepare' else verify)(args.input)
