"""Literal selected Common.enhance consumers over the checked native SFX ABI.

The source project stays read-only. Source GL arithmetic is cross-compiled;
only declarations and actual frame/particle producer bindings are adapted.
This does not claim global postprocess or observed live GPU equivalence.
"""
from __future__ import annotations
import argparse,copy,hashlib,json,math,re,struct
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_preview import run,compile_helper
from material_math import scalar_function,color_function,NATIVE_EXPOSURE_HEADER,NATIVE_EXPOSURE_FACTOR
from material_native_dxil import source_transport,source_rgba
from material_vertex import append_vertex
from unity_native_hlsl import scalar,vector
from build_burn_ir import chunks
from build_unity_native import sig_rows

SAMPLERS={'map1':'_Layer1Map','map2':'_Layer2Map','map3':'_Layer3Map','maskMap':'_MaskMap','dissolveMap':'_DissolveMap','noiseMap':'_NoiseMap','nativeFreNoiseMap':'_FreNoiseMap','nativeEffectRamp':'_EffectMultiColorTex','nativeSceneDepth':'_CameraDepthTexture'}

def glsl_scalar(v):
    v=struct.unpack('<f',struct.pack('<f',v))[0];s=format(v,'.9g')
    return s if '.' in s or 'e' in s.lower() else s+'.0'

def transcompile(row,profile,folder,r):
    folder.mkdir(parents=True,exist_ok=True)
    original=row['fragment'];u=copy.deepcopy(row['uniforms']);decl=[]
    # These are the actual native_pipeline sceneInputs calls over the source
    # constructor. Raster size/orthographic state are live NR frame inputs.
    u.update(nativeHasSceneDepth=1,nativeCameraNearFar=[.01,1000])
    bindings={b['sourceName']:b for b in profile['textureBindings']};samplers={}
    varying=[('vec2','vUv',False),('vec2','vUv2',False),('vec2','nativeUv3',False),('vec4','vTint',False),('vec4','vCustom',False),('vec4','vExtra',False),('vec3','waterNormal',False),('vec3','waterView',False),('float','time',False),('vec2','nativeSceneSize',True),('float','nativeOrthographic',True)]
    dynamic={x[1] for x in varying}
    def uniform(m):
        kind=m[1]
        for name in m[2].split(','):
            name=name.strip()
            if kind=='sampler2D':
                prop=SAMPLERS[name]
                if prop=='_CameraDepthTexture':b=dict(slot=56,nativeSampler='nativeDepthSampler')
                else:b=bindings.get(prop)
                decl.append(f'layout(set=0,binding={b["slot"] if b else 1}) uniform sampler2D {name};');samplers[name]=b
            elif name not in dynamic:
                v=u[name];literal=glsl_scalar(v) if kind=='float' else kind+'('+','.join(glsl_scalar(x) for x in v)+')'
                decl.append(f'const {kind} {name}={literal};')
        return ''
    body=re.sub(r'uniform\s+(sampler2D|vec[234]|float)\s+([^;]+);',uniform,original)
    body=re.sub(r'varying\s+[^;]+;','',body)
    body=body.replace('texture2DGradEXT(','textureGrad(').replace('texture2DLodEXT(','textureLod(').replace('texture2D(','texture(').replace('gl_FragColor','fragColor')
    header='#version 450\n'+'\n'.join(decl)+'\n'+'\n'.join(f'layout(location={i}) '+('flat ' if flat else '')+f'in {kind} {name};' for i,(kind,name,flat) in enumerate(varying))+'\nlayout(location=0) out vec4 fragColor;\n'
    glsl=folder/'source.frag';spv=folder/'source.spv';hlsl=folder/'source.cross.hlsl'
    glsl.write_text(header+body,encoding='utf8')
    run([check(r['glslang']),'-V','--target-env','vulkan1.0','-S','frag','-o',spv,glsl])
    run([check(r['spirvCross']),spv,'--hlsl','--shader-model','60','--output',hlsl])
    generated=hlsl.read_text('utf8');states={}
    def sampler(m):
        name=m[1];image=name.removeprefix('_').removesuffix('_sampler');b=samplers[image]
        selected='nativeDepthSampler' if image=='nativeSceneDepth' else 'previewClamp' if b and b['wrapU']==b['wrapV']==1 else 'previewRepeat'
        states[name]=selected;return ''
    generated=re.sub(r'SamplerState\s+(\w+)\s*:\s*register\(s\d+(?:,\s*space0)?\);',sampler,generated)
    for name,state in states.items():generated=re.sub(r'\b'+re.escape(name)+r'\b',state,generated)
    # GL scene depth has bottom-left UVs and non-reversed depth. Adapt this
    # texture producer by decoding the actual native depth, then re-encoding
    # it to the exact source near/far convention consumed by viewDepth().
    # The original Common viewDepth/fade arithmetic remains unchanged.
    generated,count=re.subn(r'nativeSceneDepth\.Sample\(nativeDepthSampler,\s*([^;\n]+?)\)',r'sourcePreviewDepth(\1)',generated)
    if u['nativeDepthFadeEnabled'] and count!=1:raise ValueError('Exact single Common scene-depth sampling consumer required')
    generated=generated.replace(' main(', ' previewCommon(')
    if 'SPIRV_Cross_Output previewCommon(SPIRV_Cross_Input' not in generated:raise ValueError('Unexpected Common cross entry')
    resources='''SamplerState previewRepeat:register(s2);SamplerState previewClamp:register(s3);
SamplerState nativeDepthSampler:register(s1);
'''
    depth='''float sourcePreviewZ(float eye,float ortho){
return ortho>0.5f ? (eye-0.01f)/(1000.0f-0.01f) : 1000.0f*(eye-0.01f)/(eye*(1000.0f-0.01f));}
float4 sourcePreviewDepth(float2 uv){float raw=nativeSceneDepth.Sample(nativeDepthSampler,float2(uv.x,1-uv.y)).r;
float eye=nativeEyeDepth(raw);float ortho=asuint(nrScene[88].x)==0u?1.0f:0.0f;return sourcePreviewZ(eye,ortho).xxxx;}
'''
    # Place texture-dependent adapter after the generated resource declarations
    # and before its first function. Names/types are checked rather than guessed.
    if count:
        match=re.search(r'^(?:void|float[234]?|SPIRV_Cross_Output)\s+\w+\([^;]*?\)\s*\{',generated,re.M)
        if not match:raise ValueError('Common generated first function missing')
        generated=generated[:match.start()]+depth+generated[match.start():]
    return resources+generated,dict(sourceFragmentSha256=hashlib.sha256(original.encode()).hexdigest(),preparedGlsl=pin(glsl),spirv=pin(spv),crossHlsl=pin(hlsl),samplerAliases=states,literalArithmeticExceptResourceBindingsExact=True,sourceSceneInputs=dict(depthAvailable=1,near=.01,far=1000,size='NR actual raster size',orthographic='Actual NR b8 perspective selector'),depthProducer='Native t56/s1 decode -> exact selected GL viewDepth encoding; bottom-left UV conversion only',depthSampleReplacementCount=count)

def frame_function(ps,prefix):
    uv=ps['settings']['UVModule'];rr=ps['renderer'];code=[]
    if not uv['enabled']:return f'float4 {prefix}Frame(float age,float randomSeed){{return float4(1,1,0,0);}}\n'
    if uv['mode']!=0 or uv['timeMode']!=0 or uv['animationType']!=0:raise ValueError('Unreviewed selected Common UV-sheet mode')
    if any(rr['m_Flip'][k] for k in 'xy'):raise ValueError('Unreviewed source Common texture flip')
    code+=[scalar_function(prefix+'FrameCurve',uv['frameOverTime']),scalar_function(prefix+'StartFrame',uv['startFrame'])]
    x,y=uv['tilesX'],uv['tilesY'];total=x*y
    code.append(f'''float4 {prefix}Frame(float age,uint seed){{
float frame=floor(({prefix}StartFrame(0,previewRandom(seed,77))+{prefix}FrameCurve(frac(age*{scalar(uv['cycles'])}),previewRandom(seed,78)))*{scalar(total)});
frame=fmod(fmod(frame,{scalar(total)})+{scalar(total)},{scalar(total)});
return float4({scalar(1/x)},{scalar(1/y)},fmod(frame,{scalar(x)})/{scalar(x)},({scalar(y-1)}-floor(frame/{scalar(x)}))/{scalar(y)});
}}''')
    return '\n'.join(code)+'\n'

RANDOM='''float previewRandom(uint seed,uint k){uint v=(seed+k*374761393u)*668265263u;v^=v>>13;v*=1274126177u;return float(v^(v>>16))*2.3283064365386962890625e-10f;}
'''

def particle_code(particles,systems):
    functions=[RANDOM];names={}
    for i,id in enumerate(sorted({p['sourcePsId'] for p in particles})):
        ps=systems[id];f=ps['settings'];prefix=f'ps{i}';names[id]=prefix
        c=f['ColorModule'];functions.append(color_function(prefix+'LifeColor',c['gradient']) if c['enabled'] else f'float4 {prefix}LifeColor(float age,float random){{return 1;}}\n')
        cd=f['CustomDataModule']
        if ps['renderer']['m_VertexStreams']!=[0,1,3,4,32,37]:raise ValueError('Actual source Custom1XY/Custom2XYZ packing changed')
        for slot,count in [(0,2),(1,3)]:
            for lane in range(count):
                name=prefix+f'Custom{slot}_{lane}'
                if cd['enabled'] and cd['mode'+str(slot)]==1:
                    functions.append(scalar_function(name,cd[f'vector{slot}_{lane}']))
                elif cd['enabled'] and cd['mode'+str(slot)] not in [0,1]:raise ValueError('Unreviewed selected custom mode')
                else:functions.append(f'float {name}(float age,float random){{return 0;}}\n')
        functions.append(frame_function(ps,prefix))
    methods=['struct PreviewParameters{float clock;float4 tint,frame,custom,extra;};\nPreviewParameters previewParameters(float age,float key){PreviewParameters p;p.clock=0;p.tint=0;p.frame=float4(1,1,0,0);p.custom=0;p.extra=0;']
    for p in sorted(particles,key=lambda p:p['birthRandom']):
        prefix=names[p['sourcePsId']];seed=p['birthSeed'];custom=[f'{prefix}Custom0_{i}(age,previewRandom({seed}u,{85+i}))' for i in range(2)];extra=[f'{prefix}Custom1_{i}(age,previewRandom({seed}u,{89+i}))' for i in range(3)]
        methods.append(f'''if(key=={scalar(p['birthRandom'])}){{p.clock={scalar(p['birthTimeSeconds'])}+age*{scalar(p['lifetimeSeconds'])};
p.tint={vector(p['startTint'])}*{prefix}LifeColor(age,previewRandom({seed}u,76));p.frame={prefix}Frame(age,{seed}u);
p.custom=float4({','.join(custom)},0,0);p.extra=float4({','.join(extra)},0);return p;}}''')
    methods+=['return p;}'];return '\n'.join(functions+methods)

HEADER='''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
'''+NATIVE_EXPOSURE_HEADER+'''
float nativeEyeDepth(float raw){return asuint(nrScene[88].x)!=0u ? -nrScene[2].z/(nrScene[2].x-raw) : nrScene[0].x-nrScene[0].z*raw;}
float3 nativeWorldPosition(float4 clip){float4 p=float4(dot(nrScene[8],clip),dot(nrScene[9],clip),dot(nrScene[10],clip),dot(nrScene[11],clip));return p.xyz/p.w;}
struct NativeInput{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float3 nativeUV:TEXCOORD1;float4 transport:COLOR0;bool front:SV_IsFrontFace;};
struct NativeResult{float4 color:SV_Target0;float4 auxiliary:SV_Target1;};
'''

def entry(row):
    # Native SV_Position has top-left raster Y and reversed depth. Preserve
    # the exact Common input convention while using NR physical scene depth.
    return '''NativeResult main(NativeInput input){
float age=saturate(input.transport.z),key=saturate(input.transport.w);
PreviewParameters params=previewParameters(age,key);SPIRV_Cross_Input p;
p.vUv=input.transport.xy*params.frame.xy+params.frame.zw;p.vUv2=params.extra.xy;p.nativeUv3=params.custom.zw;
p.vTint=params.tint;p.vCustom=params.custom;p.vExtra=params.extra;
p.waterNormal=input.normal.xyz;p.waterView=nrScene[71].xyz-nativeWorldPosition(input.clip);
p.time=params.clock;p.nativeSceneSize=rcp(nrScene[85].zw);p.nativeOrthographic=asuint(nrScene[88].x)==0u?1:0;
p.gl_FragCoord=float4(input.screen.x,p.nativeSceneSize.y-input.screen.y,sourcePreviewZ(nativeEyeDepth(input.clip.z/input.clip.w),p.nativeOrthographic),input.screen.w);
'''+('p.gl_FrontFacing=input.front;\n' if row['uniforms']['nativeTwoSide']==1 else '')+'''
float4 color=previewCommon(p).fragColor;
uint instance=min((uint)round(input.normal.w),1u)*13;float nativeAlpha=nrInstance[instance+6].w;
color.a*=nativeAlpha;
'''+('color.rgb*=nativeAlpha;\n' if row['uniforms']['premultiply']>0.5 else '')+NATIVE_EXPOSURE_FACTOR+'''
NativeResult result;result.color=color;result.auxiliary=float4(0,0,0,color.a);return result;}
'''

def prepare_glsl(recipe_path):
    r=load(recipe_path);out=Path(r['output']);old=load(check(r['frozenPlan']));capture=load(check(r['previewCapture']));selected=set(r['contexts']);errors=[];rows=[]
    for p in old['profiles']:
        if p['key'] not in selected:continue
        sources=[x for x in capture['rows'] if x['sourceMaterial']['name']==p['sourceMaterial']['name']]
        if not sources or any(x['previewRoute']!='Common.enhance' for x in sources):raise ValueError('Actual Common producer route differs')
        source=sources[0]
        if any(x['fragment']!=source['fragment'] or x['uniforms']!=source['uniforms'] for x in sources):raise ValueError('Shared source material constants differ')
        try:
            code,proof=transcompile(source,p,out/'glsl'/p['key'],r)
            cross=out/'glsl'/p['key']/'native-cross.hlsl';cross.write_text(code,encoding='utf8');save(cross.with_suffix('.proof.json'),proof)
            rows.append(dict(context=p['key'],sourceMaterial=p['sourceMaterial'],sourcePsIds=[x['sourcePsId'] for x in sources],cross=pin(cross),proof=pin(cross.with_suffix('.proof.json'))))
        except Exception as e:errors.append(dict(context=p['key'],error=str(e)))
    save(out/'glsl-report.json',dict(schema='EldenNR.UnityVfx.CommonPreviewTranscompile.v1',rows=rows,errors=errors,sourceCapture=r['previewCapture'],requiredContexts=sorted(selected)))
    if errors:raise RuntimeError('Actual Common transcompile failures: '+json.dumps(errors))
    if len(rows)!=len(selected):raise ValueError('Common owner coverage differs')
    print('COMMON_LITERAL_GLSL_PASS',len(rows))

def prepare(recipe_path):
    r=load(recipe_path)
    if r['schema']!='EldenNR.UnityVfx.SelectedCommonPreview.v1':raise ValueError('Unknown Common preview recipe')
    out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
    if (out/'plan.json').exists():raise FileExistsError('Completed plan already exists')
    glsl=load(out/'glsl-report.json');capture=load(check(r['previewCapture']));target=load(check(r['targetInputs']));inventory=load(check(r['sourceInventory']));old=load(check(r['frozenPlan']))
    if glsl['errors'] or len(target['particles'])!=33:raise ValueError('Frozen actual Common inputs unavailable')
    systems={p['id']:p for p in inventory['particles']};rows={x['context']:x for x in glsl['rows']};source={x['sourcePsId']:x for x in capture['rows']};frame,_=executable(check(r['frameReference']),check(r['dxc']))
    plan=copy.deepcopy(old);plan.update(recipe=pin(recipe_path),compile=[],sourcePins=[r[k] for k in ['previewCapture','targetInputs','sourceInventory','frozenPlan','frozenPacked']],profiles=[p for p in old['profiles'] if p['key'] in rows]);cache={};errors=[]
    def graft(m,hm,helper,normal=False):
        key=hashlib.sha256((m['source']['sha256']+sha(helper)).encode()).hexdigest()
        if key not in cache:
            stage=out/'programs'/key;stage.mkdir(parents=True,exist_ok=True);src=check(m['source']);copied=stage/src.name;copied.write_bytes(src.read_bytes());native,_=executable(copied,check(r['dxc']))
            if m['operation']=='vertex':proof=source_transport(native);proof['vertexSupplement']=append_vertex(native,hm,dict(policy='Literal selected preview water normal producer, no position stores',sourceCppExact=False))
            else:proof=source_rgba(native,hm,frame)
            ir=stage/'native.ll';ir.write_text(native.output(),encoding='utf8');save(stage/'proof-input.json',proof)
            item=dict(key=key,operation=m['operation'],source=m['source'],sourceCache=str(copied),ir=str(ir),irSha256=sha(ir),output=str(stage/('native.vpo' if m['operation']=='vertex' else 'native.ppo')),rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig')),proof=str(stage/'proof-input.json'),helper=pin(helper),previousProgram=pin(m['output']))
            cache[key]=item;plan['compile'].append(item)
        m['output']=cache[key]['output'];m['selectedCommonChanged']=True
    for p in plan['profiles']:
        try:
            row=rows[p['key']];check(row['cross']);source_row=source[row['sourcePsIds'][0]];particles=[x for x in target['particles'] if x['sourcePsId'] in row['sourcePsIds']]
            if not particles:raise ValueError('No actual producer births')
            # Shared source profiles can contain two distinct PS curve sets;
            # per-birth context preserves each, rather than using the first PS.
            code=HEADER+particle_code(particles,systems)+Path(row['cross']['path']).read_text('utf8')
            if 'float sourcePreviewZ(' not in code:
                code+='float sourcePreviewZ(float eye,float ortho){return ortho>0.5f?(eye-.01f)/(1000-.01f):1000*(eye-.01f)/(eye*(1000-.01f));}\n'
            code+=entry(source_row);helper,hm=compile_helper(code,out/'helpers'/p['key'],r)
            audit=dict(schema='EldenNR.UnityVfx.SelectedCommonMath.v1',sourceConstructor=r['previewCapture'],actualProducer=r['targetInputs'],glsl=row['proof'],literalSourceArithmetic=True,sourceParticleFunctions='Original serialized curves/gradients, actual per-lane uint32 RNG, actual source frame formula',sourceClock='Per-birth main-relative birth+normalizedAge*actualLife',nativeTimeDependencyRemoved=True,textureBindings=p['textureBindings'],nativeBlendRequest=p['blend'],premultiply=source_row['uniforms']['premultiply'],sourceState=source_row['state'],parameters=[dict(uid=x['uid'],key=x['birthRandom'],seed=x['birthSeed'],birth=x['birthTimeSeconds'],life=x['lifetimeSeconds'],startTint=x['startTint']) for x in particles],nativeExposurePolicy='Unchanged proven native conditional; no exposure candidate',runtimePacketObserved=False,gameplay=False)
            save(out/'helpers'/p['key']/'audit.json',audit);p.update(helper=pin(helper),audit=pin(out/'helpers'/p['key']/'audit.json'),selectedCommonPatched=True)
            for m in p['members']:
                if m['operation']=='pixel':graft(m,hm,helper)
            if p['key']=='f77bcf6fad47':
                base=load(check(r['preViewPlan']));original=next(v for v in base['profiles'] if v['key']==p['key'])
                for m in p['members']:
                    if m['operation']=='vertex' and '_Skin' not in m['sourceName']:
                        matching=next(v for v in original['members'] if v['sourceName']==m['sourceName']);m['previousProgram']=pin(m['output']);m['output']=matching['output'];m['selectedCommonChanged']=True;m['reusedPreViewProof']=r['preViewProof']
                p['rendererContract']=dict(kind='SelectedPreviewMesh',formula='Source nodeMatrix * compose(position, Quaternion(EulerZXY), source size)',cameraViewPivotConsumed=False,preViewPrograms=r['preViewPlan'])
            if source_row['uniforms']['nativeFresnelPower']>0:
                text=normal_hlsl(particles)
                root=out/'normal-helpers'/p['key'];folder=root/hashlib.sha256(text.encode()).hexdigest()
                # Helpers are content-addressed. A successful prior prepare
                # is reused only when both the exact source and bytes match;
                # revised sample bindings never overwrite an old candidate.
                if (root/'source.dxil').exists() and (root/'source.hlsl').read_text('utf8')==text and not (folder/'source.dxil').exists():
                    folder.mkdir(parents=True,exist_ok=True)
                    for name in ['source.hlsl','source.dxil']:(folder/name).write_bytes((root/name).read_bytes())
                vh,vm=compile_helper(text,folder,r,'vs_6_0')
                for m in p['members']:
                    if m['operation']=='vertex' and '_Skin' not in m['sourceName']:graft(m,vm,vh,True)
                p['selectedNormalProducer']=dict(helper=pin(vh),actualMatrixField='waterNormalCanonicalRowMajor',nativeBasis='B once',positionsUnchanged=True,betweenSamples='Native piecewise interpolation at the same producer keys; not original Unity CPP')
        except Exception as e:errors.append(dict(context=p['key'],error=str(e)))
    save(out/'prepare-report.json',dict(schema='EldenNR.UnityVfx.SelectedCommonPrepare.v1',errors=errors,preparedContexts=[p['key'] for p in plan['profiles'] if p.get('selectedCommonPatched')],actualCompileCount=len(cache)))
    if errors:raise RuntimeError('Common source helper failures: '+json.dumps(errors))
    plan['selectedCommonDelta']=dict(profiles=len(plan['profiles']),pixelMembers=sum(m['operation']=='pixel' for p in plan['profiles'] for m in p['members']),compiledNativePrograms=len(cache),normalVertexMembers=4,preViewVertexMembersReused=2,sourceProducerParticles=33,reusedFireParticles=35,allGeometryMaterialTextureFilesUnchanged=True,gameplay=False)
    save(out/'plan.json',plan);print('COMMON_PREVIEW_PREPARED',json.dumps(plan['selectedCommonDelta']))

def normal_hlsl(particles):
    methods=[];cases=[]
    for i,p in enumerate(particles):
        samples=p['samples'];values=[]
        for s in samples:
            a=s['waterNormalCanonicalRowMajor']
            if len(a)!=9:raise ValueError('Actual normal producer 3x3 unavailable')
            # The single Main B also maps source-normal to target-world space.
            a=[(-1 if j//3 in [0,2] else 1)*v for j,v in enumerate(a)]
            t=s['normalizedAge']
            if values and struct.pack('<f',t)==struct.pack('<f',values[-1][0]):
                if any(struct.pack('<f',v)!=struct.pack('<f',w) for v,w in zip(a,values[-1][1])):raise ValueError('Unequal normal samples share a native float32 age key')
                continue
            values.append((t,a))
        body=[f'float3x3 sourceNormal{i}(float t){{']
        literal=lambda x:'float3x3('+','.join(scalar(v) for v in x)+')'
        body.append(f'if(t<={scalar(values[0][0])})return {literal(values[0][1])};')
        for (ta,a),(tb,b) in zip(values,values[1:]):
            if tb<=ta:raise ValueError('Normal producer age keys unordered')
            body.append(f'if(t<{scalar(tb)})return lerp({literal(a)},{literal(b)},(t-{scalar(ta)})/{scalar(tb-ta)});')
        body+=['return '+literal(values[-1][1])+';}'];methods.append('\n'.join(body));cases.append(f'if(seed=={scalar(p["birthRandom"])})return sourceNormal{i}(age);')
    return '''cbuffer NRScroll:register(b11){float4 nrScroll[4];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRIndex:register(b10){int nrInstanceOffset;};ByteAddressBuffer nativeInstanceIndices:register(t25);
struct Input{uint4 normal:NORMAL0;uint instance:SV_InstanceID;};
struct Result{float4 normal:NORMAL0;};
'''+ '\n'.join(methods)+'''float3x3 sourceNormal(float age,float seed){'''+''.join(cases)+'''return float3x3(1,0,0,0,1,0,0,0,1);}
Result main(Input input){uint instance=nativeInstanceIndices.Load((nrInstanceOffset+input.instance)*4);
float3 n=(float3(input.normal.xyz)-127)/127;
Result r;r.normal=float4(normalize(mul(sourceNormal(saturate(nrScroll[0].w),saturate(nrScroll[0].z)),n)),instance);return r;}
'''

def verify(plan_path):
    p=load(plan_path);r=load(check(p['recipe']));dxc=check(r['dxc']);sdk=load(Path(plan_path).parent/'verified.json');rows=[]
    for item in p['compile']:
        now,_=executable(item['output'],dxc);previous,_=executable(check(item['previousProgram']),dxc)
        if chunks(item['output'])['RTS0']!=chunks(item['previousProgram']['path'])['RTS0']:raise ValueError('Native root changed')
        for stage in ['input','output']:
            if sig_rows(now,stage)!=sig_rows(previous,stage):raise ValueError('Native previous program interface differs')
        rows.append(dict(output=item['output'],sha256=sha(item['output']),nativeRootExact=True,nativeInterfaceExact=True,previous=item['previousProgram']))
    reused=[];proof=load(check(r['preViewProof']))
    for profile in p['profiles']:
        for m in profile['members']:
            if 'reusedPreViewProof' not in m:continue
            v=next(x for x in proof['programs'] if Path(x['output'])==Path(m['output']))
            if sha(m['output'])!=v['sha256']:raise ValueError('Original pre-View compiled proof differs')
            reused.append(dict(output=m['output'],sha256=v['sha256'],verification=r['preViewProof'],previous=m['previousProgram'],nativeRootExact=True,nativeInterfaceExact=True))
    save(Path(plan_path).parent/'common-verified.json',dict(schema='EldenNR.UnityVfx.CommonPreviewProof.v1',state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',sdkProof=pin(Path(plan_path).parent/'verified.json'),programs=rows,reusedPreView=reused,delta=p['selectedCommonDelta'],gameplay=False))
    print('COMMON_NATIVE_INTERFACES_PASS',len(rows),'compiled',len(reused),'preView reused')

def matrix_method(name,samples,field):
    values=[]
    for s in samples:
        source=s[field]
        a=[source[row+col*4] for row in range(3) for col in range(3)] if len(source)==16 else source
        if len(a)!=9 or not all(math.isfinite(x) for x in a):raise ValueError('Finite actual source 3x3 required')
        t=s['normalizedAge']
        if values and struct.pack('<f',t)==struct.pack('<f',values[-1][0]):
            if any(struct.pack('<f',x)!=struct.pack('<f',y) for x,y in zip(a,values[-1][1])):raise ValueError('Unequal source matrices at one native age key')
            continue
        values.append((t,a))
    literal=lambda a:'float3x3('+','.join(scalar(v) for v in a)+')'
    code=[f'float3x3 {name}(float t){{',f'if(t<={scalar(values[0][0])})return {literal(values[0][1])};']
    for (ta,a),(tb,b) in zip(values,values[1:]):
        if tb<=ta:raise ValueError('Source matrix times unordered')
        code.append(f'if(t<{scalar(tb)})return lerp({literal(a)},{literal(b)},(t-{scalar(ta)})/{scalar(tb-ta)});')
    code+=['return '+literal(values[-1][1])+';}'];return '\n'.join(code)

def affine_hlsl(particles):
    methods=[];cases=[]
    for i,p in enumerate(particles):
        methods.append(matrix_method('sourceLinear'+str(i),p['samples'],'sourceCanonicalModelMatrixColumnMajor'))
        methods.append(matrix_method('sourceNormal'+str(i),p['samples'],'waterNormalCanonicalRowMajor'))
        cases.append(f'if(key=={scalar(p["birthRandom"])}){{a=sourceLinear{i}(age);n=sourceNormal{i}(age);return;}}')
    return '''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRObject:register(b5){float4 nrObject[6];};
cbuffer NRIndex:register(b10){int nrInstanceOffset;};
cbuffer NRScroll:register(b11){float4 nrScroll[4];};ByteAddressBuffer nativeInstanceIndices:register(t25);
struct Input{float3 position:POSITION0;uint4 normal:NORMAL0;uint4 tangent:TANGENT0;uint2 bone:BLENDINDICES0;uint instance:SV_InstanceID;};
struct Result{float4 position:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float clip0:SV_ClipDistance0;float clip1:SV_ClipDistance1;};
float4 projectNative(float3 world){float4 p=float4(world-nrScene[3].xyz,1);return float4(dot(nrScene[24],p),dot(nrScene[25],p),dot(nrScene[26],p),dot(nrScene[27],p));}
'''+ '\n'.join(methods)+'''void sourceMatrices(float age,float key,out float3x3 a,out float3x3 n){
'''+''.join(cases)+'''a=float3x3(0,0,0,0,0,0,0,0,0);n=float3x3(1,0,0,0,1,0,0,0,1);}
Result main(Input input){
uint instance=nativeInstanceIndices.Load((nrInstanceOffset+input.instance)*4),base=instance*13;
uint objectIndex=asuint(nrInstance[base+4].x)+input.bone.x;
float4 a=nrObject[objectIndex*3],b=nrObject[objectIndex*3+1],c=nrObject[objectIndex*3+2];
float3 center=float3(a.w,b.w,c.w);
// Main authors a uniform positive conservative bounds scale and identity
// local rotation. These columns therefore retain actual native cast-root
// heading and the one existing B. Removing only their equal scale recovers
// that root basis; source matrix data has no second B or fixed-world normal.
float3 x=normalize(float3(a.x,b.x,c.x)),y=normalize(float3(a.y,b.y,c.y)),z=normalize(float3(a.z,b.z,c.z));
float3x3 root=float3x3(x.x,y.x,z.x,x.y,y.y,z.y,x.z,y.z,z.z),modelLinear,normalMatrix;
sourceMatrices(saturate(nrScroll[0].w),saturate(nrScroll[0].z),modelLinear,normalMatrix);
float3 world=center+mul(root,mul(modelLinear,input.position));
float3 normal=normalize(mul(root,mul(normalMatrix,(float3(input.normal.xyz)-127)/127)));
float3 tangent=normalize(mul(root,mul(modelLinear,(float3(input.tangent.xyz)-127)/127)));
float4 clip=projectNative(world);Result result;result.position=clip;result.clip=clip;
result.normal=float4(normal,instance);result.tangent=float4(tangent,(float(input.tangent.w)-127)/127);
result.clip0=dot(clip,nrScene[4]);result.clip1=dot(clip,nrInstance[base+3]);return result;}
'''

def prepare_affine(recipe_path):
    r=load(recipe_path);out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
    if (out/'plan.json').exists():raise FileExistsError('Completed affine plan exists')
    original=load(check(r['pixelPlan']));sdk=load(check(r['pixelProof']));interface=load(check(r['pixelInterfaceProof']));target=load(check(r['targetInputs']))
    frozen=load(check(r['frozenPlan']));old_profiles={p['key']:p for p in frozen['profiles']};selected=set(r['affineContexts'])
    if selected!={'160c545ac2ed','bc8d123ae5b6','415ed2c19e6f','cfafabb3c4fd','f77bcf6fad47','4c1e5e5c4c21'}:raise ValueError('Frozen position/View/normal owner set differs')
    plan=copy.deepcopy(original);plan.update(recipe=pin(recipe_path),compile=[],sourcePins=original['sourcePins']+[r[k] for k in ['pixelPlan','pixelProof','pixelInterfaceProof','affineProducerProof']]);changes=[]
    # All 26 pixel programs have unchanged prepared IR/source/root/interface.
    # Reuse their existing real SDK/instruction proof rather than compile again.
    for item in original['compile']:
        if item['operation']!='pixel':continue
        q=copy.deepcopy(item);program=next(p for p in sdk['programs'] if p['output']==q['output']);check(dict(path=q['output'],sha256=program['sha256']))
        q['reused']=dict(verification=r['pixelProof'],program=program,exactIrSha256=sha(q['ir']));plan['compile'].append(q)
    for profile in plan['profiles']:
        for m in profile['members']:
            if m['operation']=='vertex':
                m['selectedCommonChanged']=False
                old=next(x for x in old_profiles[profile['key']]['members'] if x['sourceName']==m['sourceName']);m['output']=old['output'];m.pop('reusedPreViewProof',None);m.pop('previousProgram',None)
        if profile['key'] not in selected:continue
        ids={b['sourcePsId'] for b in plan['sourcePsBindings'] if b['context']==profile['key']};particles=[p for p in target['particles'] if p['sourcePsId'] in ids]
        text=affine_hlsl(particles);helper,hm=compile_helper(text,out/'affine-helpers'/profile['key'],r,'vs_6_0')
        for m in profile['members']:
            if m['operation']!='vertex' or '_Skin' in m['sourceName']:continue
            key=hashlib.sha256((m['source']['sha256']+sha(helper)).encode()).hexdigest();folder=out/'programs'/key;folder.mkdir(parents=True,exist_ok=True);src=check(m['source']);cached=folder/src.name;cached.write_bytes(src.read_bytes());module,_=executable(cached,check(r['dxc']))
            proof=source_transport(module);proof['vertexSupplement']=append_vertex(module,hm,dict(policy='Actual selected Mesh node-affine * particle(ZXY,size) linear matrix and separate literal water normal; native b5 preserves cast-root heading/B',sourceCppExact=False,sourceBakedGeometryChanged=False))
            ir=folder/'native.ll';ir.write_text(module.output(),encoding='utf8');save(folder/'proof-input.json',proof)
            item=dict(key=key,operation='vertex',source=m['source'],sourceCache=str(cached),ir=str(ir),irSha256=sha(ir),output=str(folder/'native.vpo'),rootSignature=str(cached.with_suffix(cached.suffix+'.rootsig')),proof=str(folder/'proof-input.json'),helper=pin(helper),previousProgram=pin(m['output']))
            plan['compile'].append(item);m['output']=item['output'];m['selectedCommonChanged']=True
        profile['rendererContract']=dict(kind='SelectedPreviewAffineRootCarrier',sourceIds=sorted(ids),sourceMatrix='sourceCanonicalModelMatrixColumnMajor linear3x3',sourceNormal='waterNormalCanonicalRowMajor',nativeCarrier='Identity local rotation, uniform positive conservative source-linear bounds scale; native b5 root columns supply cast heading and existing B once',positionsUnchanged='Actual source canonical center stays in Main FXR',interpolation='Actual 60Hz plus curve/event samples, linear matrix interpolation between; exact source values at keys',sourceCppExact=False)
        changes.append(dict(context=profile['key'],sourcePsIds=sorted(ids),particles=len(particles),helper=pin(helper)))
    if len([i for i in plan['compile'] if 'reused' in i])!=26 or len(plan['compile'])!=38:raise ValueError('Only 12 actual new VS and 26 proven unchanged pixels expected')
    plan['selectedCommonDelta']=dict(profiles=13,pixelMembers=26,compiledNativePrograms=38,newNativePrograms=12,reusedPixelPrograms=26,affineVertexMembers=12,preViewVertexMembersReused=0,sourceProducerParticles=33,affineCarrierParticles=20,reusedFireParticles=35,allGeometryMaterialTextureFilesUnchanged=True,affineOwners=changes,gameplay=False)
    save(out/'plan.json',plan);print('COMMON_AFFINE_PREPARED newVS=12 reusedPS=26 carriers=20')

def verify_affine(plan_path):
    p=load(plan_path);r=load(check(p['recipe']));dxc=check(r['dxc']);rows=[];old=load(check(r['pixelInterfaceProof']))
    for item in p['compile']:
        if 'reused' in item:
            proof=next(x for x in old['programs'] if x['output']==item['output']);check(dict(path=item['output'],sha256=proof['sha256']));rows.append(dict(proof,reusedVerification=r['pixelInterfaceProof']));continue
        now,_=executable(item['output'],dxc);previous,_=executable(check(item['previousProgram']),dxc)
        if chunks(item['output'])['RTS0']!=chunks(item['previousProgram']['path'])['RTS0']:raise ValueError('Affine root differs')
        for stage in ['input','output']:
            if sig_rows(now,stage)!=sig_rows(previous,stage):raise ValueError('Affine native input/output interface differs')
        rows.append(dict(output=item['output'],sha256=sha(item['output']),nativeRootExact=True,nativeInterfaceExact=True,previous=item['previousProgram']))
    save(Path(plan_path).parent/'common-verified.json',dict(schema='EldenNR.UnityVfx.CommonPreviewProof.v1',state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',sdkProof=pin(Path(plan_path).parent/'verified.json'),programs=rows,reusedPreView=[],delta=p['selectedCommonDelta'],gameplay=False))
    print('COMMON_AFFINE_NATIVE_PASS newVS=12 reusedPS=26')

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('mode',choices=['glsl','prepare','verify','affine','verify-affine']);a.add_argument('recipe');v=a.parse_args();{'glsl':prepare_glsl,'prepare':prepare,'verify':verify,'affine':prepare_affine,'verify-affine':verify_affine}[v.mode](v.recipe)
