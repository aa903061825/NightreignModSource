"""Generate real source pixel math with a bounded native SFX input bridge.

The DXBC translator and parameter readers are the maintained ShaderAdapter
implementations. Source particle curves are emitted from their serialized
keys; no artistic texture/layer/dissolve formula replaces the source program.
"""
from __future__ import annotations
import hashlib, json, math, re, struct, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'EldenNR-ShaderAdapter'))
from unity_dxbc_hlsl import Translator
from unity_native_hlsl import scalar, vector, bits

def input_semantics(asm):
    """Read the pinned D3DDisassemble signature, not register-order guesses."""
    table=asm.split('// Input signature:',1)[1].split('// Output signature:',1)[0]
    rows={}
    for line in table.splitlines():
        match=re.fullmatch(r'//\s+(\S+)\s+(\d+)\s+([xyzw]+)\s+(\d+)\s+\S+\s+(float|uint|int)\s*([xyzw ]*)',line)
        if not match:continue
        name,index,mask,register,kind,used=match.groups();register=int(register)
        if register in rows:raise ValueError('Packed source input needs an explicit lane bridge')
        rows[register]=dict(name=name.upper(),index=int(index),mask=mask,kind=kind,used=used.replace(' ',''))
    if not rows:raise ValueError('Original D3D input signature is missing')
    return rows

def curve_function(name, curve):
    keys=curve['m_Curve']
    if not keys:
        return f'float {name}(float t){{return 0;}}\n'
    if any(k.get('weightedMode',0) for k in keys):
        raise ValueError('Weighted source curve requires a separate exact evaluator')
    code=[f'float {name}(float t){{',f'if(t<={scalar(keys[0]["time"])})return {scalar(keys[0]["value"])};']
    for a,b in zip(keys,keys[1:]):
        dt=b['time']-a['time']
        if dt<=0:
            raise ValueError('Source curve keys are not strictly ordered')
        code.append(f'''if(t<{scalar(b['time'])}){{
float u=(t-{scalar(a['time'])})/{scalar(dt)},u2=u*u,u3=u2*u;
return (2*u3-3*u2+1)*{scalar(a['value'])}+(u3-2*u2+u)*{scalar(a['outSlope']*dt)}+(-2*u3+3*u2)*{scalar(b['value'])}+(u3-u2)*{scalar(b['inSlope']*dt)};
}}''')
    code += [f'return {scalar(keys[-1]["value"])};','}']
    return '\n'.join(code)+'\n'

def scalar_function(name, mm):
    mode=mm['minMaxState']
    if mode==0:return f'float {name}(float age,float random){{return {scalar(mm["scalar"])};}}\n'
    if mode==3:return f'float {name}(float age,float random){{return lerp({scalar(mm["minScalar"])},{scalar(mm["scalar"])},random);}}\n'
    if mode not in (1,2):raise ValueError('Unsupported source MinMaxCurve mode')
    maximum=curve_function(name+'_max',mm['maxCurve'])
    expr=f'{name}_max(age)'
    if mode==2:
        maximum+=curve_function(name+'_min',mm['minCurve'])
        expr=f'lerp({name}_min(age),{name}_max(age),random)'
    return maximum+f'float {name}(float age,float random){{return {scalar(mm["scalar"])}*({expr});}}\n'

def gradient_function(name, gradient):
    code=[];methods=[]
    for channel in 'rgba':
        group='Alpha' if channel=='a' else 'Color'
        timeprefix='atime' if channel=='a' else 'ctime'
        n=gradient['m_Num'+group+'Keys']
        if not 1<=n<=8:raise ValueError('Invalid original gradient extent')
        keys=[(gradient[timeprefix+str(i)]/65535,gradient['key'+str(i)][channel]) for i in range(n)]
        method=name+'_'+channel;methods.append(method+'(t)')
        body=[f'float {method}(float t){{',f'if(t<={scalar(keys[0][0])})return {scalar(keys[0][1])};']
        for (at,av),(bt,bv) in zip(keys,keys[1:]):
            if bt<=at:raise ValueError('Gradient times are not strictly ordered')
            expr=scalar(av) if gradient['m_Mode']==1 else f'lerp({scalar(av)},{scalar(bv)},(t-{scalar(at)})/{scalar(bt-at)})'
            body.append(f'if(t<{scalar(bt)})return {expr};')
        body += [f'return {scalar(keys[-1][1])};','}']
        code.append('\n'.join(body))
    code.append(f'float4 {name}(float t){{return float4('+','.join(methods)+');}')
    return '\n'.join(code)+'\n'

def color_function(name, mm):
    mode=mm['minMaxState'];rgba=lambda q:vector([q[c] for c in 'rgba'])
    if mode==0:return f'float4 {name}(float age,float random){{return {rgba(mm["maxColor"])};}}\n'
    if mode==2:return f'float4 {name}(float age,float random){{return lerp({rgba(mm["minColor"])},{rgba(mm["maxColor"])},random);}}\n'
    if mode not in (1,3,4):raise ValueError('Unsupported source MinMaxGradient mode')
    code=gradient_function(name+'_max',mm['maxGradient'])
    expr=f'{name}_max('+('random)' if mode==4 else 'age)')
    if mode==3:
        code+=gradient_function(name+'_min',mm['minGradient'])
        expr=f'lerp({name}_min(age),{name}_max(age),random)'
    return code+f'float4 {name}(float age,float random){{return {expr};}}\n'

def particle_functions(particle):
    settings=particle['settings'];code=color_function('sourceStartColor',settings['InitialModule']['startColor']);audit=[]
    cm=settings['ColorModule']
    code+=color_function('sourceLifeColor',cm['gradient']) if cm['enabled'] else 'float4 sourceLifeColor(float age,float random){return 1;}\n'
    custom=settings['CustomDataModule']
    for data,extent in [(0,2),(1,3)]:
        for lane in range(extent):
            name=f'sourceCustom{data}_{lane}'
            if custom['enabled'] and custom['mode'+str(data)]!=0:
                if custom['mode'+str(data)]!=1:raise ValueError('Only the actual source vector CustomData is supported')
                code+=scalar_function(name,custom[f'vector{data}_{lane}'])
                audit.append(dict(data=data,lane=lane,curve=custom[f'vector{data}_{lane}']))
            else:code+=f'float {name}(float age,float random){{return 0;}}\n'
    uv=settings['UVModule']
    if uv['enabled']:
        if uv['mode']!=0 or uv['timeMode']!=0 or uv['animationType']!=0 or uv['flipU'] or uv['flipV']:
            raise ValueError('Unknown source UV sheet mode')
        code+=scalar_function('sourceUVFrame',uv['frameOverTime'])+scalar_function('sourceUVStart',uv['startFrame'])
        cols,rows=uv['tilesX'],uv['tilesY']
        code+=f'''float2 sourceSheetUV(float2 uv,float age,float random){{
float frame=floor(frac(sourceUVFrame(age,random)*{scalar(uv['cycles'])}+sourceUVStart(0,random))*{scalar(cols*rows)});
return (uv+float2(fmod(frame,{scalar(cols)}),{scalar(rows-1)}-floor(frame/{scalar(cols)})))/float2({scalar(cols)},{scalar(rows)});
}}\n'''
    else:code+='float2 sourceSheetUV(float2 uv,float age,float random){return uv;}\n'
    return code,dict(startColor=settings['InitialModule']['startColor'],overLifeColor=cm,customData=custom,uvSheet=uv,uvSheetImplemented=True,customCurves=audit)

NATIVE_EXPOSURE_HEADER='cbuffer NRMatDynamic:register(b2){float4 nrMatDynamic[17];};\n'
NATIVE_EXPOSURE_FACTOR='color.rgb*=(round(nrMatDynamic[0].y)==2.0f ? 1.0f : nrScene[72].z);'

def native_exposure_transport(code):
    """Replace only the NR transport factor, with a complete source-text inverse.

    Actual Soft_NoLight reads b2.FC_BlendMode at byte4, rounds to nearest even,
    and omits the b8.SC_PreExposure factor in mode2. This does not change any
    original Unity pixel instruction or claim to observe a runtime GPU value.
    """
    previous='color.rgb*=nrScene[72].z;'
    if code.count(previous)!=1 or 'NRMatDynamic' in code:
        raise ValueError('A single unchanged legacy exposure transport is required')
    updated=NATIVE_EXPOSURE_HEADER+code.replace(previous,NATIVE_EXPOSURE_FACTOR,1)
    if updated.removeprefix(NATIVE_EXPOSURE_HEADER).replace(NATIVE_EXPOSURE_FACTOR,previous,1)!=code:
        raise ValueError('Exposure transport changed source pixel/alpha/UV text')
    return updated

def source_math(profile, asm, contract, particle, texture_info, scene):
    translator=Translator(asm);body=translator.translate();props=profile['properties'];field_audit=[];decl=[]
    # Shared globals are explicitly pinned by the recipe. Dynamic time is the
    # native global seconds field, while normalized age is a separate varying.
    dynamic={'_Time':'float4(nrFrame[22].x/20,nrFrame[22].x,nrFrame[22].x*2,nrFrame[22].x*3)', '_ZBufferParams':'float4(0,0,1,0)'}
    for cb in contract['buffers']:
        if cb['slot'] not in translator.buffers:continue
        n=translator.buffers[cb['slot']];values=[0]*(n*4);runtime={}
        for f in cb['fields']:
            name=f['name'];at=f['offset']//4;dim=f['dim'];val=None;expr=None
            if f['rows']!=1 or f['arraySize']:raise ValueError('Unsupported VFX uniform array/matrix '+name)
            if cb['name']=='UnityPerMaterial':
                if name in props['m_Colors']:val=[props['m_Colors'][name][c] for c in 'rgba'[:dim]]
                elif name in props['m_Floats']:val=[props['m_Floats'][name]]
                elif name in props['m_Ints']:val=[props['m_Ints'][name]]
                elif name.endswith('_ST'):
                    e=props['m_TexEnvs'][name[:-3]];val=[e['m_Scale']['x'],e['m_Scale']['y'],e['m_Offset']['x'],e['m_Offset']['y']]
                elif name.endswith('_TexelSize'):
                    e=texture_info[name[:-10]];val=[1/e['width'],1/e['height'],e['width'],e['height']]
                else:raise ValueError('Unmapped original VFX material field '+name)
            elif cb['name']=='$Globals':
                if name in dynamic:expr=dynamic[name]
                elif name in scene:val=scene[name] if isinstance(scene[name],list) else [scene[name]]
                else:raise ValueError('No explicit source-global policy for '+name)
            else:raise ValueError('Unknown source VFX buffer '+cb['name'])
            if expr:
                for lane in range(dim):runtime[at+lane]='('+expr+').'+('xyzw'[lane])
            else:
                if len(val)!=dim:raise ValueError('Original field extent differs '+name)
                for lane,x in enumerate(val):values[at+lane]=int(x)&0xffffffff if f['type'] in [1,2] else bits(x)
            field_audit.append(dict(buffer=cb['name'],field=name,byteOffset=f['offset'],originalValue=val,expression=expr))
        decl.append(f'uint4 getcb{cb["slot"]}(int i){{switch(i){{')
        rows={i for i in range(n) if any(values[i*4:i*4+4])}|{k//4 for k in runtime}
        for i in sorted(rows):
            lanes=[runtime.get(i*4+c) for c in range(4)]
            vals=['asuint('+e+')' if e else f'0x{values[i*4+c]:08x}u' for c,e in enumerate(lanes)]
            decl.append(f'case {i}:return uint4('+','.join(vals)+');')
        decl.append('default:return 0;}}')
    bindings=[];resources=[];nextslot=1
    for row in contract['textures']:
        if row['index'] not in translator.textures:continue
        if row['name']=='_CameraDepthTexture':
            pattern=rf't{row["index"]}\.Sample\(s{row["sampler"]},(\(asfloat\([^\n;]+?\)\)\.xy)\)'
            body,count=re.subn(pattern,r'sourceDepth(\1)',body)
            if count==0:raise ValueError('Unknown source depth-sampling instruction graph')
            continue
        info=texture_info[row['name']];native='XYUnity'+row['name']
        resources.append(f'Texture2D<float4> {native}:register(t{nextslot});\n#define t{row["index"]} {native}')
        bindings.append(dict(sourceName=row['name'],nativeName=native,slot=nextslot,**info));nextslot+=1
    for sampler in translator.samplers:resources.append(f'#define s{sampler} nativeWrap')
    # Native s3 is SS_ClampLinear; s2 is SS_WrapLinear, proved by the native
    # Falloff program using the byte-identical root. Use addressing state,
    # retaining original explicit sample LOD and gradients. Filtering remains
    # an explicit cross-engine boundary, independent of wrap addressing.
    for binding in bindings:
        if (binding['wrapU'],binding['wrapV']) not in [(0,0),(1,1)]:raise ValueError('Unsupported asymmetric source VFX wrap')
        if binding['sourceFilterMode']!=1:raise ValueError('Unreviewed source filtering mode')
        source_index=next(r['index'] for r in contract['textures'] if r['name']==binding['sourceName'])
        sampler='nativeClamp' if binding['wrapU']==1 else 'nativeLinear'
        body,count=re.subn(rf'(t{source_index}\.Sample\w*\()s\d+,',lambda m:m[1]+sampler+',',body)
        if count==0:raise ValueError('Unknown source sample graph')
        binding['nativeSampler']='SS_ClampLinear s3' if binding['wrapU']==1 else 'SS_WrapLinear s2'
    functions,particle_audit=particle_functions(particle)
    header='''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRFrame:register(b9){float4 nrFrame[23];};
Texture2D<float4> nativeDepth:register(t56);
SamplerState nativeDepthSampler:register(s1);
SamplerState nativeLinear:register(s2);
SamplerState nativeClamp:register(s3);
SamplerState nativeWrap:register(s4);
static float3 sourceWorldPosition;
float nativeEyeDepth(float raw){return asuint(nrScene[88].x)!=0u ? -nrScene[2].z/(nrScene[2].x-raw) : nrScene[0].x-nrScene[0].z*raw;}
float4 sourceDepth(float2 uv){float raw=nativeDepth.Sample(nativeDepthSampler,uv).r;return rcp(nativeEyeDepth(raw)).xxxx;}
float3 nativeWorldPosition(float4 clip){float4 p=float4(dot(nrScene[8],clip),dot(nrScene[9],clip),dot(nrScene[10],clip),dot(nrScene[11],clip));return p.xyz/p.w;}
struct NativeInput{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float3 nativeUV:TEXCOORD1;float4 transport:COLOR0;bool front:SV_IsFrontFace;};
struct NativeResult{float4 color:SV_Target0;float4 auxiliary:SV_Target1;};
'''
    entry='''NativeResult main(NativeInput input){
 float age=saturate(input.transport.z),random=saturate(input.transport.w);
 float2 uv=sourceSheetUV(input.transport.xy,age,random);
 float4 vertexColor=sourceStartColor(0,random)*sourceLifeColor(age,random);
 float2 custom0=float2(sourceCustom0_0(age,random),sourceCustom0_1(age,random));
 float3 custom1=float3(sourceCustom1_0(age,random),sourceCustom1_1(age,random),sourceCustom1_2(age,random));
 float3 p=nativeWorldPosition(input.clip),normal=normalize(input.normal.xyz),view=nrScene[71].xyz-p;
 float depth=nativeEyeDepth(input.clip.z/input.clip.w);
 float2 screenUV=input.screen.xy*nrScene[85].zw;
 float4 sourceScreen=float4(screenUV*depth,input.clip.z,depth);
'''
    semantic_values={('SV_POSITION',0):'asuint(input.screen)',('COLOR',0):'asuint(vertexColor)',('TEXCOORD',0):'asuint(float4(uv,custom0))',('TEXCOORD',1):'asuint(float4(custom1,0))',('TEXCOORD',2):'asuint(float4(normal,0))',('TEXCOORD',3):'asuint(float4(view,0))',('TEXCOORD',4):'asuint(sourceScreen)',('TEXCOORD',5):'asuint(float4(p,length(view)))',('TEXCOORD',6):'uint4(0,0,0,0)',('SV_ISFRONTFACE',0):'(input.front?0xffffffffu:0u).xxxx'}
    source_signature=input_semantics(asm);args={}
    for register in translator.inputs:
        row=source_signature[register];key=(row['name'],row['index'])
        if key not in semantic_values:raise ValueError('Unknown source VFX varying semantic '+repr(key))
        args[register]=semantic_values[key]
    # The Optimaize program has the reduced particle varying layout; its
    # exact signature is selected below, rather than borrowed from Common.
    if set(translator.inputs)=={1,2}:
        # Original Optimaize VS explicitly emits mask UV0 times (2*flip-1).
        # Both flip controls are preserved original material values.
        flip_u=props['m_Floats']['_MaskFlipU']
        flip_v=props['m_Floats']['_MaskFlipV']
        register=next(i for i,row in source_signature.items() if (row['name'],row['index'])==('TEXCOORD',0))
        args[register]='asuint(float4(uv,uv*'+vector([2*flip_u-1,2*flip_v-1])+'))'
    entry+='SourceOutputs source=sourcePixel('+','.join(args[i] for i in sorted(translator.inputs))+');\n'
    entry+='''float4 color=asfloat(source.o0);
uint instance=min((uint)round(input.normal.w),1u)*13;
color.a*=nrInstance[instance+6].w;
color.rgb*=nrScene[72].z;
NativeResult outv;outv.color=color;outv.auxiliary=float4(0,0,0,color.a);return outv;
}'''
    audit=dict(schema='EldenNR.UnityVfx.MaterialMath.v1',material=profile['identity']['name'],sourceMaterialValuesPreserved=True,sourceInstructionCount=len(translator.trace),sourceAsmSha256=hashlib.sha256(asm.encode('utf8')).hexdigest(),fields=field_audit,sourceInputSignature=source_signature,sourceInputExpressions=args,textureBindings=bindings,particle=particle_audit,ageBridge='NR cbTexScroll b11[0].w -> COLOR0.z, sourceUV0 remains COLOR0.xy',randomBridge='NR cbTexScroll b11[0].z -> COLOR0.w, supplied stable birth scalar',timePolicy='Actual native cbPerFrame b9, FC_GlobalTime byte352',sourceDepthPolicy='Exact NR nativeDepth decoding, reciprocal eye depth supplied to unchanged Unity depth arithmetic with ZBufferParams.zw=(1,0)',alphaPolicy='Source alpha times native instance mulCol.a exactly once; native free-fade is supplied by FXR',globalPolicy=scene,limitations=['Source scene/global values not observed live are explicit recipe defaults','Source filterMode1 uses native SS_WrapLinear s2 or SS_ClampLinear s3; native mip filtering and source runtime quality equivalence are not asserted','Source birth scalar is supplied by the particle recipe, not a claim to reproduce Unity RNG'])
    audit['nativeExposurePolicy']='Actual Soft_NoLight b2.FC_BlendMode byte4: round_ne(mode)==2 uses factor1; other modes use b8.SC_PreExposure byte1160. Runtime values/visual cause unobserved.'
    return native_exposure_transport('\n'.join([header,functions,*decl,*resources,body,entry])),audit
