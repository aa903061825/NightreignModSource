"""Selected-preview pixel consumers over hash-pinned native SFX families.

Fire is the actual extracted Viewer GLSL, compiled through the installed
Khronos tools; fan is its actual MeshBasic map/color consumer. This adapter
does not assert original Unity/SRP or global postprocess equivalence.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,re,subprocess,sys,struct
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_math import particle_functions,NATIVE_EXPOSURE_HEADER,NATIVE_EXPOSURE_FACTOR
from material_native_dxil import source_rgba
from unity_native_hlsl import scalar,vector
from build_burn_ir import chunks
from build_unity_native import sig_rows
from material_vertex import renderer_hlsl,append_vertex
from material_renderer import euler_rows
from material_native_dxil import source_transport

def run(args):
    r=subprocess.run([str(x) for x in args],capture_output=True)
    if r.returncode:raise RuntimeError(r.stdout.decode('utf8',errors='replace')+r.stderr.decode('utf8',errors='replace'))
    return r.stdout.decode('utf8',errors='replace')

def fire_glsl(capture,profile,folder,r):
    """Only declarations/bindings change; every source formula stays literal."""
    text=capture['fireFragment'];uniforms=capture['fireUniforms'];declarations=[]
    sampler_properties={'map1':'_Layer1Map','map2':'_Layer2Map','map3':'_Layer3Map','maskMap':'_MaskMap','dissolveMap':'_DissolveMap','noiseMap':'_NoiseMap'}
    bindings={b['sourceName']:b for b in profile['textureBindings']}
    sampler_rows={}
    def glsl_scalar(value):
        # ShaderAdapter's HLSL scalar() spells exact bits with asfloat. GLSL
        # instead needs a numeric token; nine significant digits roundtrip f32.
        value=struct.unpack('<f',struct.pack('<f',value))[0]
        token=format(value,'.9g')
        return token if '.' in token or 'e' in token.lower() else token+'.0'
    def replace(m):
        kind=m[1]
        for name in m[2].split(','):
            name=name.strip()
            if kind=='sampler2D':
                prop=sampler_properties[name];b=bindings.get(prop)
                slot=b['slot'] if b else 1
                declarations.append(f'layout(set=0,binding={slot}) uniform sampler2D {name};')
                sampler_rows[name]=b
            elif name!='time':
                value=uniforms[name]
                literal=glsl_scalar(value) if kind=='float' else kind+'('+','.join(glsl_scalar(x) for x in value)+')'
                declarations.append(f'const {kind} {name}={literal};')
        return ''
    body=re.sub(r'uniform\s+(sampler2D|vec[234]|float)\s+([^;]+);',replace,text)
    body=re.sub(r'varying\s+[^;]+;','',body)
    body=body.replace('texture2D(','texture(').replace('gl_FragColor','fragColor')
    varying=[('vec2','vUv'),('vec2','vUv2'),('vec4','vTint'),('vec4','vCustom'),('vec4','vExtra'),('float','time')]
    header='#version 450\n'+'\n'.join(declarations)+'\n'+'\n'.join(f'layout(location={i}) in {t} {n};' for i,(t,n) in enumerate(varying))+'\nlayout(location=0) out vec4 fragColor;\n'
    glsl=folder/'preview-fire.frag';glsl.write_text(header+body,encoding='utf8')
    spv=folder/'preview-fire.spv';hlsl=folder/'preview-fire.cross.hlsl'
    run([check(r['glslang']),'-V','--target-env','vulkan1.0','-S','frag','-o',spv,glsl])
    run([check(r['spirvCross']),spv,'--hlsl','--shader-model','60','--output',hlsl])
    generated=hlsl.read_text('utf8')
    # SPIRV-Cross uses one sampler at each combined image binding. The native
    # root has existing source-appropriate linear repeat/clamp samplers.
    states={}
    def sampler(m):
        name=m[1];image=name.removeprefix('_').removesuffix('_sampler');b=sampler_rows[image]
        native='previewClamp' if b and b['wrapU']==b['wrapV']==1 else 'previewRepeat'
        states[name]=native
        return ''
    generated=re.sub(r'SamplerState\s+(\w+)\s*:\s*register\(s\d+(?:,\s*space0)?\);',sampler,generated)
    for name,native in states.items():generated=re.sub(r'\b'+re.escape(name)+r'\b',native,generated)
    generated=generated.replace(' main(', ' previewFire(')
    if 'SPIRV_Cross_Output previewFire(SPIRV_Cross_Input' not in generated:raise ValueError('Unexpected cross-compiled source entry')
    resources='SamplerState previewRepeat:register(s2);\nSamplerState previewClamp:register(s3);\n'
    return resources+generated,dict(sourceFragmentSha256=hashlib.sha256(text.encode()).hexdigest(),preparedGlsl=pin(glsl),spirv=pin(spv),crossHlsl=pin(hlsl),samplerAliases=states,literalBodyExceptBindingsExact=True)

def compile_helper(text,folder,r,stage='ps_6_0'):
    folder.mkdir(parents=True,exist_ok=True);source=folder/'source.hlsl';helper=folder/'source.dxil'
    if helper.exists():
        if source.read_text('utf8')!=text:raise ValueError('Existing helper has different HLSL; fresh output required')
    else:
        source.write_text(text,encoding='utf8');run([check(r['dxc']),'-T',stage,'-E','main','-Ges','-Fo',helper,source])
    m,_=executable(helper,check(r['dxc']),False)
    return helper,m

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!='EldenNR.UnityVfx.SelectedPreviewPixels.v1':raise ValueError('Unknown selected-preview recipe')
    out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
    if (out/'plan.json').exists():raise FileExistsError('Completed preview plan already exists')
    old=load(check(r['frozenPlan']));capture=load(check(r['previewCapture']));scene=load(check(r['scene']));target_fire=load(check(r['targetFireInputs']));frame,_=executable(check(r['frameReference']),check(r['dxc']))
    plan=copy.deepcopy(old);plan.update(recipe=pin(recipe_path),compile=[],sourcePins=old['sourcePins']+[r[k] for k in ['frozenPlan','frozenPacked','previewCapture','scene','targetFireInputs']])
    chosen=[p for p in plan['profiles'] if p['sourceMaterial']['name']=='mat_fire_113']
    if len(chosen)!=2:raise ValueError('Exactly two existing fire families required')
    directory=out/'helpers/fire';directory.mkdir(parents=True,exist_ok=True)
    if r.get('fireCross'):
        cross=check(r['fireCross']).read_text('utf8');proof=load(check(r['fireCrossProof']))
        if proof['sourceFragmentSha256']!=hashlib.sha256(capture['fireFragment'].encode()).hexdigest():raise ValueError('Reused actual GLSL fragment differs')
        for k in ['preparedGlsl','spirv','crossHlsl']:check(proof[k])
        proof['reusedUnchangedTranscompile']=True
    else:cross,proof=fire_glsl(capture,chosen[0],directory,r)
    # The actual production functions supplied independent per-property random
    # lanes. This source's start tint and UV frame are constant per particle;
    # its overLifeColor and CustomData curves have no random lane dependency.
    definition=next(d for d in scene['definitions'] if d['id']==chosen[0]['sourcePs'])
    functions,particle_audit=particle_functions({'settings':definition['sourceSettings']})
    ids={b['sourcePsId'] for b in plan['sourcePsBindings'] if b['privateFamily'] in {p['privateFamily'] for p in chosen}}
    particles=target_fire['particles']
    if len(particles)!=47 or {p['sourcePsId'] for p in particles}!=ids:raise ValueError('Actual production fire identity coverage differs')
    params=['struct PreviewParameters{float4 tint;float4 frame;float clock;};','PreviewParameters previewParameters(float age,float seed){','PreviewParameters p;']
    f32=lambda x:struct.unpack('<f',struct.pack('<f',x))[0]
    seeds=[f32(p['birthRandom']) for p in particles]
    if len(set(seeds))!=len(seeds):raise ValueError('Ambiguous finite particle input key')
    for p,key in zip(particles,seeds):
        frames={tuple(s['frame']) for s in p['shaderSamples']}
        if len(frames)!=1:raise ValueError('Nonconstant production UV frame needs a separate exact consumer')
        params.append(f'if(seed=={scalar(key)}){{p.tint={vector(p["startTint"])};p.frame={vector(next(iter(frames)))};p.clock={scalar(p["birthTimeSeconds"])}+age*{scalar(p["lifetimeSeconds"])};return p;}}')
    params+=['p.tint=0;p.frame=float4(1,1,0,0);p.clock=0;return p;','}']
    header='''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
'''+NATIVE_EXPOSURE_HEADER+'''
struct NativeInput{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float3 nativeUV:TEXCOORD1;float4 transport:COLOR0;bool front:SV_IsFrontFace;};
struct NativeResult{float4 color:SV_Target0;float4 auxiliary:SV_Target1;};
'''
    entry='''NativeResult main(NativeInput input){
float age=saturate(input.transport.z),seed=saturate(input.transport.w);
SPIRV_Cross_Input p;
PreviewParameters params=previewParameters(age,seed);
p.vUv=input.transport.xy*params.frame.xy+params.frame.zw;
p.vUv2=float2(sourceCustom1_0(age,seed),sourceCustom1_1(age,seed));
p.vTint=params.tint*sourceLifeColor(age,seed);
p.vCustom=float4(sourceCustom0_0(age,seed),sourceCustom0_1(age,seed),0,0);
p.vExtra=float4(sourceCustom1_0(age,seed),sourceCustom1_1(age,seed),sourceCustom1_2(age,seed),0);
p.time=params.clock;
float4 color=previewFire(p).fragColor;
uint instance=min((uint)round(input.normal.w),1u)*13;
color.a*=nrInstance[instance+6].w;
'''+NATIVE_EXPOSURE_FACTOR+'''
NativeResult result;result.color=color;result.auxiliary=float4(0,0,0,color.a);return result;}
'''
    helper,hm=compile_helper(header+functions+'\n'.join(params)+'\n'+cross+entry,directory,r)
    audit=dict(schema='EldenNR.UnityVfx.SelectedPreviewFireMath.v1',policy='Exact selected Viewer fallback, not original DXBC',capture=r['previewCapture'],transcompile=proof,textureBindings=chosen[0]['textureBindings'],particle=particle_audit,clock='Production independent birth+normalizedAge*life; exact FXR float32 offsetU key, uint32 source seeds kept in pinned production inputs',finiteInputs=[dict(uid=p['uid'],key=k,birth=p['birthTimeSeconds'],life=p['lifetimeSeconds'],startTint=p['startTint'],frame=p['shaderSamples'][0]['frame']) for p,k in zip(particles,seeds)],blend='Target straight RGB with SrcAlpha / OneMinusSrcAlpha; existing native g_BlendMode2 retained',unrecognizedNativeKey='Transparent diagnostic output, never an invented default particle',gameplay=False)
    save(directory/'audit.json',audit)
    cache={}
    def graft(member,hm,helper):
        key=hashlib.sha256((member['source']['sha256']+sha(helper)).encode()).hexdigest()
        if key not in cache:
            stage=out/'programs'/key;stage.mkdir(parents=True,exist_ok=True);src=check(member['source']);copied=stage/src.name;copied.write_bytes(src.read_bytes());m,_=executable(copied,check(r['dxc']))
            if member['operation']=='vertex':
                proof=source_transport(m);proof['vertexSupplement']=append_vertex(m,hm,dict(policy='Exact selected Viewer stretchMatrix formula over native carrier matrices',sourceCppExact=False))
            else:proof=source_rgba(m,hm,frame)
            ir=stage/'native.ll';ir.write_text(m.output(),encoding='utf8');save(stage/'proof-input.json',proof)
            item=dict(key=key,operation=member['operation'],source=member['source'],sourceCache=str(copied),ir=str(ir),irSha256=sha(ir),output=str(stage/('native.vpo' if member['operation']=='vertex' else 'native.ppo')),rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig')),proof=str(stage/'proof-input.json'),helper=pin(helper),previousProgram=pin(member['output']))
            cache[key]=item;plan['compile'].append(item)
        member['output']=cache[key]['output']
    for profile in chosen:
        profile.update(helper=pin(helper),audit=pin(directory/'audit.json'),previewPatched=True)
        for member in profile['members']:
            if member['operation']=='pixel':graft(member,hm,helper)
        source_ids={b['sourcePsId'] for b in plan['sourcePsBindings'] if b['privateFamily']==profile['privateFamily']}
        drawn=[p for p in particles if p['sourcePsId'] in source_ids]
        rotate=drawn[0]['samples'][0]['stretch']['rotateWithDirection']
        if any(p['samples'][0]['stretch']['rotateWithDirection']!=rotate for p in drawn):raise ValueError('Different production draw contracts share a family')
        angles=copy.deepcopy(drawn)
        for p in angles:
            for s in p['samples']:
                a=s['rotationEulerRadians'];s['rotationEulerRadians']=[0,0,-a[2]] if rotate else [a[0],a[1],-a[2]]
        eulers,angle_proof=euler_rows(angles)
        # Exact constant-rate particle rotation has linear age dependence.
        # Remove redundant captured keys only after checking every real sample.
        for row in eulers:
            keys=row['samples'];ta,a=keys[0];tb,b=keys[-1]
            error=max(abs(v-(a[c]+(b[c]-a[c])*(t-ta)/(tb-ta))) for t,x in keys for c,v in enumerate(x))
            if error<=2e-5:row['samples']=[keys[0],keys[-1]]
        contract=dict(kind='SelectedPreviewStretch',freeform=True,rotateWithDirection=rotate,pivot=dict(x=0,y=0,z=0),signedLengthSign=-1)
        hlsl=renderer_hlsl(contract,eulers,0)
        vh,vm=compile_helper(hlsl,out/'renderer-helpers'/profile['key'],r,'vs_6_0')
        profile['previewRenderer']=dict(contract=contract,inputAngleProof=angle_proof,sourceDepthOffsetConsumed=False,vertexHelper=pin(vh),producer=r['targetFireInputs'])
        for member in profile['members']:
            if member['operation']=='vertex' and '_Skin' not in member['sourceName']:graft(member,vm,vh)
    native=load(check(r['fanContract']));carrier=native['bundles'][0];native_family=carrier['family']
    fan_header='''cbuffer NRScene:register(b8){float4 nrScene[131];};
'''+NATIVE_EXPOSURE_HEADER+'''
Texture2D<float4> previewDiffuse:register(t2);SamplerState previewFanSampler:register(s4);
struct FanInput{float3 uv:TEXCOORD1;};
struct FanResult{float4 color:SV_Target0;float4 auxiliary:SV_Target1;};
FanResult main(FanInput input){
float4 color=float4(previewDiffuse.Sample(previewFanSampler,input.uv.xy).rgb,1);
'''+NATIVE_EXPOSURE_FACTOR+'''
FanResult r;r.color=color;r.auxiliary=float4(0,0,0,1);return r;}
'''
    fanhelper,fanmodule=compile_helper(fan_header,out/'helpers/fan',r)
    members=[]
    for source in carrier['members']:
        member=dict(source=dict(path=str(Path(source['path']).resolve()),sha256=source['sha256']),sourceName=source['name'],privateName=source['name'].replace(native_family,r['fanFamily']),output=str(Path(source['path']).resolve()),operation=None)
        if re.search(r'_Fwd(?:Sdw|SSdw)?(?:_\[A\])?\.ppo$',source['name']):
            member['operation']='pixel';graft(member,fanmodule,fanhelper)
        members.append(member)
    if sum(m['operation']=='pixel' for m in members)!=6:raise ValueError('Native complete forward fan pixel variants differ')
    plan['fanProfile']=dict(privateFamily=r['fanFamily'],nativeFamily=native_family,storageId=r['fanStorageId'],members=members,carrier=carrier,helper=pin(fanhelper),originalSkinAndOtherProgramsExact=True,policy='Target MeshBasicMaterial(map=originalDiffuse,color=1), opaque and unlit')
    plan['previewDelta']=dict(fireFamilies=2,firePixelMembers=4,fireVertexMembers=4,fanFamilies=1,fanPixelMembers=6,compiledNativePrograms=len(cache),allOtherVertexProgramsUnchanged=True,fanAllSkinProgramsUnchanged=True,globalPostprocessUnchanged=True,gameplay=False)
    save(out/'plan.json',plan);print('SELECTED_PREVIEW_PIXEL_PREPARED',json.dumps(plan['previewDelta']))

def verify(plan_path):
    p=load(plan_path);r=load(check(p['recipe']));dxc=check(r['dxc']);sdk=load(Path(plan_path).parent/'verified.json');rows=[]
    for item in p['compile']:
        now,_=executable(item['output'],dxc);previous,_=executable(check(item['previousProgram']),dxc)
        if chunks(item['output'])['RTS0']!=chunks(item['previousProgram']['path'])['RTS0']:raise ValueError('Source native root changed')
        for stage in ['input','output']:
            if sig_rows(now,stage)!=sig_rows(previous,stage):raise ValueError('Native source pixel interface changed')
        rows.append(dict(output=item['output'],sha256=sha(item['output']),nativeRootExact=True,nativeInterfaceExact=True,previous=item['previousProgram']))
    if len(rows)!=p['previewDelta']['compiledNativePrograms']:raise ValueError('Actual changed pixel coverage differs')
    save(Path(plan_path).parent/'preview-verified.json',dict(schema='EldenNR.UnityVfx.SelectedPreviewPixelProof.v1',state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',sdkProof=pin(Path(plan_path).parent/'verified.json'),delta=p['previewDelta'],programs=rows,otherVertexProgramsReused=True,fanAllSkinProgramsExact=True,gameplay=False))
    print('SELECTED_PREVIEW_NATIVE_INTERFACES_ROOTS_PASS',len(rows))

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('mode',choices=['prepare','verify']);a.add_argument('input');v=a.parse_args();(prepare if v.mode=='prepare' else verify)(v.input)
