"""Generate a bounded Lens material pixel bridge using actual NR varyings.

Original Unity pixel instructions and material bits stay separate from the
authored scene ABI. Scene defaults are explicit recipe values, never inferred
from a material or advertised as the source game's original environment.
"""
from __future__ import annotations
import json,math,re,struct
from pathlib import Path
from unity_dxbc_hlsl import Translator
from color_upload import upload as source_upload

def bits(x):return struct.unpack('<I',struct.pack('<f',float(x)))[0]
def scalar(v):return f'asfloat(0x{bits(v):08x}u)'
def vector(v):return 'float'+str(len(v))+'('+','.join(scalar(x) for x in v)+')'

def build(profile,asm,contract,textures,scene,*,hosiery=None,color_scale=None,face_normal=None,portrait_fill=None,fur_harmony=None,color_upload=None,outline_hull=None,light_direction=None,face_basis=None):
    if light_direction is not None and light_direction!='fc-shadow-to-light-v1':
        raise ValueError('Explicit captured native light-direction policy required')
    if face_basis is not None:
        if face_basis!='model-minus-z-forward-v1':raise ValueError('Explicit inspected model face basis required')
        fields={f['name'] for cb in contract['buffers'] for f in cb['fields']}
        if not {'_ForwardWS','_LeftWS'}<=fields or outline_hull is not None:
            raise ValueError('Face basis requires the source main-face ForwardWS/LeftWS contract')
    if outline_hull is not None:
        if outline_hull!={'normalPolicy':'inward-to-source-v1'}:raise ValueError('Explicit inward-hull source-normal policy required')
        if any(x is not None for x in [hosiery,color_scale,face_normal,portrait_fill,fur_harmony]):raise ValueError('Source outline hull must not inherit main-surface display layers')
    t=Translator(asm);body=t.translate();props=profile.get('runtimeEffectiveProperties',profile['savedProperties']);runtime_values=profile.get('runtimeParameters',{});audit=[];decl=[]
    def tex(name):
        env=props['m_TexEnvs'].get(name)
        return textures.get(env['m_Texture']['Name']) if env and env['m_Texture']['m_PathID'] else None
    for cb in contract['buffers']:
        if cb['slot'] not in t.buffers:continue
        slot=cb['slot'];size=t.buffers[slot];values=[0]*(size*4);runtime={};matrix={}
        for f in cb['fields']:
            n=f['name'];at=f['offset']//4;dim=f['dim'];rows=f['rows'];expr=None;v=None
            if cb['name']=='UnityPerMaterial':
                if n in props['m_Colors']:v=[props['m_Colors'][n][x] for x in ['r','g','b','a'][:dim]]
                elif n in props['m_Floats']:v=[props['m_Floats'][n]]
                elif n in props['m_Ints']:v=[props['m_Ints'][n]]
                elif n.endswith('_ST'):
                    e=props['m_TexEnvs'][n[:-3]];v=[e['m_Scale']['X'],e['m_Scale']['Y'],e['m_Offset']['X'],e['m_Offset']['Y']]
                elif n.endswith('_TexelSize'):
                    info=tex(n[:-10]);width,height=(info['width'],info['height']) if info else (1,1);v=[1/width,1/height,width,height]
                elif n in profile.get('viewerMissingMaterialDefaults',{}):
                    # This opt-in frozen reference records the viewer's zero-filled
                    # undeclared buffer fields; it does not invent original values.
                    proof=profile.get('runtimeProvenance',{})
                    if proof.get('route')!='PINNED_VIEWER_STATIC_RECIPE_GPU_UPLOAD' or not proof.get('viewerMaterialUpdater'):
                        raise ValueError('Missing pinned reference zero-fill contract')
                    v=profile['viewerMissingMaterialDefaults'][n]
                    if v!=[0]*dim:raise ValueError('Only explicit reference zero-fill is admitted')
                else:raise ValueError('Unmapped original material field '+n)
            elif cb['name']=='$Globals':
                if n in runtime_values and runtime_values[n]['kind']=='m_Colors':v=[runtime_values[n]['value'][x] for x in ['r','g','b','a'][:dim]]
                elif n in runtime_values and runtime_values[n]['kind']=='m_Floats':v=[runtime_values[n]['value']]
                elif n=='_WorldSpaceCameraPos':expr='nrScene[71].xyz'
                elif n=='_WorldSpaceCameraPosForOffset':v=[0,0,0] # match the inspected native reconstructed-position/camera pair
                elif n=='_MainLightPosition':expr='float4(nrLightDir(),0)'
                elif n in ['unity_MatrixV','unity_WorldToCamera']:
                    # Unity columns with native right/up/forward, with the
                    # translation included only for WorldToCamera consumers.
                    for col in range(4):
                        expression=f'float4(nrScene[5][{col}],nrScene[6][{col}],-nrScene[7][{col}],{1 if col==3 else 0})'
                        matrix[at//4+col]=expression
                    audit.append(dict(buffer=cb['name'],field=n,source='NR cbSceneParam FC_MatrixView, handedness converted'));continue
                elif n=='_ForwardWS':expr='float4(nrObjectForward(),0)'
                elif n=='_LeftWS':expr='float4(nrObjectLeft(),0)'
                elif n in scene:
                    s=scene[n]
                    if isinstance(s,dict):raise ValueError('Unreviewed scene expression '+n)
                    v=s if isinstance(s,list) else [s]
                else:raise ValueError('No explicit scene binding/default for '+n)
            elif cb['name']=='UnityPerDraw':
                if n=='unity_MotionVectorsParams':v=[0,0,0,0]
                elif n=='unity_ObjectToWorld':
                    for col in range(4):matrix[at//4+col]=f'nrObjectToWorldColumn({col})'
                    audit.append(dict(buffer=cb['name'],field=n,source='NR cbInstanceData affine columns'));continue
                elif n=='unity_WorldToObject':
                    for col in range(4):matrix[at//4+col]=f'nrWorldToObjectColumn({col})'
                    audit.append(dict(buffer=cb['name'],field=n,source='NR cbInstanceData affine inverse'));continue
                else:raise ValueError('Unmapped draw field '+n)
            else:raise ValueError('Unknown source buffer '+cb['name'])
            if rows!=1:raise ValueError('Unreviewed field extent '+n)
            if f['arraySize']:
                if cb['name']!='$Globals' or n!='_BurstColorAndIntensity' or dim!=4 or f['arraySize']!=10 or v!=[0,0,0,0]:raise ValueError('Unreviewed field array '+n)
                audit.append(dict(buffer=cb['name'],field=n,source='explicit-neutral-disabled-burst-array',value=[v]*10,offset=f['offset']));continue
            if expr:
                for component in range(dim):
                    runtime[at+component]='('+expr+').'+('xyzw'[component] if dim>1 else 'x')
                audit.append(dict(buffer=cb['name'],field=n,source='NR scene ABI',expression=expr))
            else:
                if len(v)!=dim:raise ValueError('Source value extent differs '+n)
                v,upload_record=source_upload(profile,n,v,cb['name'],color_upload)
                for component,x in enumerate(v):values[at+component]=(int(x)&0xffffffff) if f['type'] in [1,2] else bits(x)
                source='source-runtime-config' if n in runtime_values else 'original-material' if cb['name']=='UnityPerMaterial' else 'explicit-scene-default'
                audit.append(dict(buffer=cb['name'],field=n,source=source,value=v,offset=f['offset']))
                if upload_record is not None:audit[-1]['sourceColorUpload']=upload_record
        # Matrix overrides are stored as vector expressions; scalar overrides
        # as lane expressions. The original CB addressing is retained.
        scalar_runtime=runtime
        decl.append(f'uint4 getcb{slot}(int i){{')
        relevant={i for i in range(size) if any(values[i*4:i*4+4])}|set(matrix)|{x//4 for x in scalar_runtime}
        decl.append('switch(i){')
        for i in sorted(relevant):
            if i in matrix:decl.append(f'case {i}:return asuint({matrix[i]});');continue
            lanes=[f'0x{x:08x}u' for x in values[i*4:i*4+4]]
            for j in range(4):
                if i*4+j in scalar_runtime:lanes[j]='asuint('+scalar_runtime[i*4+j]+')'
            decl.append(f'case {i}:return uint4('+','.join(lanes)+');')
        decl+=['default:return 0;','}}']
    header='''cbuffer NRScene:register(b8){float4 nrScene[132];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
static uint nrInstanceIndex;
float3 nrLightDir(){float3 d=-nrScene[35].xyz;return dot(d,d)>0.000001?normalize(d):normalize(float3(0.4,0.7,0.5));}
float3 nrObjectForward(){uint i=min(nrInstanceIndex,1u)*13;return normalize(float3(nrInstance[i].z,nrInstance[i+1].z,nrInstance[i+2].z));}
float3 nrObjectLeft(){uint i=min(nrInstanceIndex,1u)*13;return -normalize(float3(nrInstance[i].x,nrInstance[i+1].x,nrInstance[i+2].x));}
float4 nrObjectToWorldColumn(uint c){
 uint i=min(nrInstanceIndex,1u)*13;
 return float4(nrInstance[i][c],nrInstance[i+1][c],nrInstance[i+2][c],c==3?1:0);
}
float4 nrWorldToObjectColumn(uint c){
 uint i=min(nrInstanceIndex,1u)*13;
 float3 a=nrInstance[i].xyz,b=nrInstance[i+1].xyz,d=nrInstance[i+2].xyz;
 float invDet=rcp(dot(a,cross(b,d)));
 float3 r0=cross(b,d)*invDet,r1=cross(d,a)*invDet,r2=cross(a,b)*invDet;
 float3 p=float3(nrInstance[i].w,nrInstance[i+1].w,nrInstance[i+2].w);
 return c==0?float4(r0,0):c==1?float4(r1,0):c==2?float4(r2,0):float4(-dot(float3(r0.x,r1.x,r2.x),p),-dot(float3(r0.y,r1.y,r2.y),p),-dot(float3(r0.z,r1.z,r2.z),p),1);
}
float3 nrWorldPosition(float4 clip){
 // The actual native pixel program dots clip with each CB vector. Summing
 // vectors times clip lanes transposes that application and breaks view rays.
 float4 p=float4(dot(nrScene[8],clip),dot(nrScene[9],clip),dot(nrScene[10],clip),dot(nrScene[11],clip));
 return p.xyz/p.w;
}
struct NativeInput{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float4 uv:TEXCOORD0;float4 color:COLOR0;bool front:SV_IsFrontFace;};
struct NativeResult{float4 diffuse:SV_Target0;float4 specular:SV_Target1;float4 emission:SV_Target4;};
'''
    if light_direction is not None:
        # Captured directional-light PS uses FC_DirLight.Vec_0 directly in
        # N dot L; FC_ShadowDir contains that same surface-to-light vector.
        header=header.replace('float3 d=-nrScene[35].xyz;','float3 d=nrScene[35].xyz;')
    if face_basis is not None:
        # This face mesh points down model -Z. Rotate both source basis axes
        # together by 180 degrees around the unchanged model Y axis.
        header=header.replace('return normalize(float3(nrInstance[i].z,nrInstance[i+1].z,nrInstance[i+2].z));',
            'return -normalize(float3(nrInstance[i].z,nrInstance[i+1].z,nrInstance[i+2].z));')
        header=header.replace('return -normalize(float3(nrInstance[i].x,nrInstance[i+1].x,nrInstance[i+2].x));',
            'return normalize(float3(nrInstance[i].x,nrInstance[i+1].x,nrInstance[i+2].x));')
    if face_normal is not None:
        if not isinstance(face_normal,dict) or set(face_normal)!={'verticalRelaxation'}:raise ValueError('Explicit face normal relaxation required')
        relaxation=face_normal['verticalRelaxation']
        if isinstance(relaxation,bool) or not isinstance(relaxation,(int,float)) or not math.isfinite(relaxation) or not 0<relaxation<=.85:raise ValueError('Face normal relaxation must be finite in (0, .85]')
        # This is an authored deferred-lighting normal, separate from the
        # original Lens pixel normal. A bounded projection cannot collapse a
        # unit normal: its minimum squared length is (1-relaxation)^2.
        header=header.replace('float4 emission:SV_Target4;','float4 emission:SV_Target4;float4 faceNormal:SV_Target5;')
        header+='''float3 nrObjectUp(){
 uint i=min(nrInstanceIndex,1u)*13;
 float3 u=float3(nrInstance[i].y,nrInstance[i+1].y,nrInstance[i+2].y);
 return dot(u,u)>0.000001?normalize(u):float3(0,1,0);
}
'''
    resources=[]
    for index in t.textures:
        binding=next(x for x in contract['textures'] if x['index']==index);name='XYUnity'+binding['name']
        resources.append(f'Texture2D<float4> {name}:register(t{4+index});\n#define t{index} {name}')
    # NR's material sampler is inspected SS_WrapAniso s4. Clamp is done
    # explicitly at a half texel, retaining source ramp edge behavior.
    resources.append('SamplerState nativeWrap:register(s4);')
    for s in t.samplers:resources.append(f'#define s{s} nativeWrap')
    # Source wrap/clamp states are not inferred from property names.
    for entry in contract['textures']:
        info=tex(entry['name'])
        if info and (info['wrapU'],info['wrapV'])!=(0,0):
            if (info['wrapU'],info['wrapV'])!=(1,1):raise ValueError('Unsupported asymmetric source wrap')
            pattern=rf'(t{entry["index"]}\.Sample(?:Level|Bias|Grad)?\(s\d+,)(.*?)(\)\.xy)'
            # UV expression is an asfloat vector; bound every source sample
            # before the .xy consumer, preserving its explicit LOD/gradients.
            source=f'(asfloat('
            lines=[]
            for line in body.splitlines():
                if f't{entry["index"]}.Sample' in line:
                    sm=re.search(r'(t\d+\.Sample\w*\(s\d+,)\((asfloat\([^;]+?\))\)\.xy',line)
                    if not sm:raise ValueError('Unreviewed clamp sample expression')
                    half=vector([.5/info['width'],.5/info['height']])
                    line=line[:sm.start()]+sm[1]+f'clamp(({sm[2]}).xy,{half},1-{half})'+line[sm.end():]
                lines.append(line)
            body='\n'.join(lines)+'\n'
    args={0:'asuint(input.screen)',1:'asuint(float4(input.uv.x,1-input.uv.y,input.uv.z,1-input.uv.w))',2:'asuint(float4(n,p.x))',3:'asuint(float4(tangent,p.y))',4:'asuint(float4(bitangent,p.z))',5:'0',6:'asuint(input.color)',7:'asuint(input.clip)',8:'asuint(input.clip)',9:'asuint(input.clip)',10:'(input.front?0xffffffffu:0u).xxxx'}
    if any(i not in args for i in t.inputs):raise ValueError('Source varying outside reviewed Lens ABI')
    entry='''NativeResult main(NativeInput input){
 nrInstanceIndex=(uint)round(input.normal.w);
 float3 p=nrWorldPosition(input.clip),n=normalize(input.normal.xyz),tangent=normalize(input.tangent.xyz);
 float3 bitangent=cross(n,tangent)*(input.tangent.w>=0?1:-1);
'''+f'SourceOutputs source=sourcePixel('+','.join(args[i] for i in sorted(t.inputs))+');\nfloat4 color=asfloat(source.o0);\n'
    if outline_hull is not None:
        entry=entry.replace('float3 bitangent=cross(n,tangent)*(input.tangent.w>=0?1:-1);',
            'n=-n;\n float3 bitangent=cross(n,tangent)*(input.tangent.w>=0?-1:1);')
    if hosiery:
        if hosiery['maskChannel'] not in ['one-minus-green','source-skin-uv-region']:raise ValueError('Explicit hosiery mask channel required')
        strength=hosiery['strength'];tint=hosiery['tint']
        if isinstance(strength,bool) or not isinstance(strength,(int,float)) or not math.isfinite(strength) or not 0<strength<=1:raise ValueError('Bounded hosiery strength required')
        if not isinstance(tint,list) or len(tint)!=3 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not 0<=x<=1 for x in tint):raise ValueError('Bounded hosiery tint required')
        # This independent layer is authored after the unchanged original
        # SIWA program. It neither replaces nor rewrites its saved parameters.
        entry+='float2 sourceUV=float2(input.uv.x,1-input.uv.y);\n'
        if hosiery['maskChannel']=='one-minus-green':
            entry+=' float mask=saturate(1-t6.Sample(nativeWrap,sourceUV).g);\n'
        else:
            rect=hosiery['uvRect'];alpha=hosiery['sourceAlphaRange']
            for values,count in [(rect,4),(alpha,2)]:
                if not isinstance(values,list) or len(values)!=count or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not 0<=x<=1 for x in values):raise ValueError('Explicit normalized hosiery region required')
            if not rect[0]<rect[2] or not rect[1]<rect[3] or not alpha[0]<alpha[1]:raise ValueError('Empty hosiery region')
            bindings={x['name']:x['index'] for x in contract['textures']}
            if bindings.get('_DiffuseMap')!=0 or bindings.get('_MetalMatcap')!=3:raise ValueError('Regional hosiery source texture ABI differs')
            entry+=f''' float sourceAlpha=t0.Sample(nativeWrap,sourceUV).a;
 float mask=step({scalar(rect[0])},sourceUV.x)*step(sourceUV.x,{scalar(rect[2])})*step({scalar(rect[1])},sourceUV.y)*step(sourceUV.y,{scalar(rect[3])})*step({scalar(alpha[0])},sourceAlpha)*step(sourceAlpha,{scalar(alpha[1])});
'''
        entry+=f''' float3 viewNormal=normalize(float3(dot(n,nrScene[5].xyz),dot(n,nrScene[6].xyz),dot(n,nrScene[7].xyz)));
 float2 capUV=viewNormal.xy*0.5+0.5;
 float3 gloss=t3.SampleLevel(nativeWrap,clamp(capUV,{vector([.5/512,.5/512])},1-{vector([.5/512,.5/512])}),0).rgb;
'''
        if hosiery['maskChannel']=='one-minus-green':
            entry+=f' color.rgb+=mask*gloss*{scalar(strength)}*{vector(tint)};\n'
        else:
            # A colored, bounded gain keeps the source skin hue. White SIWA,
            # ornaments and all UV regions outside the explicit selection are
            # exactly the original source result, with no added MatCap.
            entry+=f' color.rgb+=color.rgb*mask*saturate(gloss)*{scalar(strength)}*{vector(tint)};\n'
    if color_scale is not None:
        if not isinstance(color_scale,list) or len(color_scale)!=3 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not .75<=x<=1.25 for x in color_scale):raise ValueError('Bounded authored color scale required')
        entry+=f' color.rgb*={vector(color_scale)};\n'
    if fur_harmony is not None:
        if not isinstance(fur_harmony,dict) or set(fur_harmony)!={'mode','strength','chromaticity','chromaRange'}:raise ValueError('Explicit fur harmony controls required')
        mode=fur_harmony['mode'];strength=fur_harmony['strength'];chroma=fur_harmony['chromaticity'];limits=fur_harmony['chromaRange']
        if mode not in ['decoded-hair','decoded-hair-low-chroma','source-low-chroma-fur']:raise ValueError('Unknown fur harmony selection')
        if isinstance(strength,bool) or not isinstance(strength,(int,float)) or not math.isfinite(strength) or not 0<strength<=1:raise ValueError('Bounded fur harmony strength required')
        if not isinstance(chroma,list) or len(chroma)!=3 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not .75<=x<=1.25 for x in chroma):raise ValueError('Bounded fur chromaticity required')
        if not isinstance(limits,list) or len(limits)!=2 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not 0<=x<=1 for x in limits) or not limits[0]<limits[1]:raise ValueError('Explicit fur chroma transition required')
        bindings={x['name']:x['index'] for x in contract['textures']}
        if mode=='source-low-chroma-fur':
            if bindings.get('_DiffuseMap')!=0:raise ValueError('Fur selector requires checked source diffuse t0')
            entry+='float3 furSelectorRGB=t0.Sample(nativeWrap,float2(input.uv.x,1-input.uv.y)).rgb;\n'
            entry+=f'float furChroma=max(furSelectorRGB.r,max(furSelectorRGB.g,furSelectorRGB.b))-min(furSelectorRGB.r,min(furSelectorRGB.g,furSelectorRGB.b));float furBlend=(1-smoothstep({scalar(limits[0])},{scalar(limits[1])},furChroma))*{scalar(strength)};\n'
        elif mode=='decoded-hair-low-chroma':
            # Hair DiffuseMap channels are controls. Select on the decoded
            # ForwardLit result, retaining authored chromatic shadows/strands.
            # Only neutral highlights participate in this display adaptation.
            entry+='float3 furSelectorRGB=color.rgb;\n'
            entry+=f'float furChroma=max(furSelectorRGB.r,max(furSelectorRGB.g,furSelectorRGB.b))-min(furSelectorRGB.r,min(furSelectorRGB.g,furSelectorRGB.b));float furBlend=(1-smoothstep({scalar(limits[0])},{scalar(limits[1])},furChroma))*{scalar(strength)};\n'
        else:
            # The encoded hair texture is never treated as visible RGB. The
            # original pixel program has already decoded its color controls.
            entry+=f'float furBlend={scalar(strength)};\n'
        entry+=f'float3 furReference={vector(chroma)};float3 furUnit=furReference/dot(furReference,float3(0.2126,0.7152,0.0722));float furLuma=dot(color.rgb,float3(0.2126,0.7152,0.0722));color.rgb=lerp(color.rgb,furLuma*furUnit,furBlend);\n'
    # These are helper outputs, not native G-buffer assignments. append_pixel
    # maps helper RGB to native target2 albedo or target4 shaded emission;
    # native target0 encodes normals and must remain untouched. Forward RGB
    # maps to native target0. Alpha and other native stores remain in place.
    entry+='NativeResult result;result.diffuse=float4(color.rgb,0);result.specular=0;result.emission=0;'
    if face_normal is not None:
        entry+=f'float3 faceUp=nrObjectUp();float3 faceLitNormal=normalize(n-faceUp*dot(n,faceUp)*{scalar(relaxation)});result.faceNormal=float4(faceLitNormal,0);'
    if portrait_fill is not None:
        if not isinstance(portrait_fill,dict) or set(portrait_fill)!={'strength','tint','backWeight'}:raise ValueError('Explicit portrait fill controls required')
        strength=portrait_fill['strength'];tint=portrait_fill['tint'];back=portrait_fill['backWeight']
        if isinstance(strength,bool) or not isinstance(strength,(int,float)) or not math.isfinite(strength) or not 0<strength<=.35:raise ValueError('Portrait fill strength must be finite in (0,.35]')
        if not isinstance(tint,list) or len(tint)!=3 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not 0<=x<=1 for x in tint):raise ValueError('Bounded portrait fill tint required')
        if isinstance(back,bool) or not isinstance(back,(int,float)) or not math.isfinite(back) or not 0<=back<=.5:raise ValueError('Portrait back weight must be finite in [0,.5]')
        lighting_normal='faceLitNormal' if face_normal is not None else 'n'
        entry+=f'''float3 portraitRay=nrScene[71].xyz-p;
float portraitRayLength2=dot(portraitRay,portraitRay);
float3 portraitView=portraitRayLength2>0.000001?portraitRay*rsqrt(portraitRayLength2):float3(0,0,1);
float portraitLambert=saturate(dot({lighting_normal},portraitView));
float portraitWeight={scalar(back)}+(1-{scalar(back)})*portraitLambert;
float3 portraitPositive=max(color.rgb,0);
float portraitDenominator=max(1,max(portraitPositive.r,max(portraitPositive.g,portraitPositive.b)));
result.emission=float4((portraitPositive/portraitDenominator)*(portraitWeight*{scalar(strength)})*{vector(tint)},0);
'''
    entry+='return result;}\n'
    result=dict(schema='ShaderAdapter.NativeLensPixel.v1',material=profile['materialName'],sourceInstructionCount=len(t.trace),materialValuesUnchanged=True,uniforms=audit,textureBindings=[dict(**x,nativeSlot=x['index']+4,nativeName='XYUnity'+x['name']) for x in contract['textures']],hosieryLayer=hosiery,sceneLighting='Helper RGB is mapped by the native builder: target2 albedo or target4 shaded emission in G-buffer, target0 color in forward; full source renderer and scene lighting are not reproduced',boundaries=['Source animation/game effect globals use explicit neutral defaults','Native target alpha, encoded normal and motion stores are retained by corrected native G-buffer mapping; forward RGB bypasses native lighting computed before the graft','Native later render stages remain; their actual contribution and source post-processing equivalence are unverified','Sampler filtering uses inspected NR SS_WrapAniso; source clamp coordinates retained','Native uniform/runtime binding and appearance require game verification'])
    result['positionReconstruction']=dict(revision='native-row-dot-inverse-projection-v1',sceneRegister=8,inverseProjectionVectors=[8,9,10,11],cameraVector=71,position='xyz(dot(scene[8..11],clip))/w',view='SC_RenderCameraPos minus reconstructed position',boundary='Matches inspected native instruction dataflow; active per-frame CB values and rendered appearance remain unverified')
    if color_scale is not None:result['authoredColorScale']=dict(rgb=color_scale,placement='after-unchanged-source-pixel',originalMaterialParametersUnchanged=True,gameplayAccepted=False)
    if face_normal is not None:
        result['authoredFaceLightingNormal']=dict(revision='face-vertical-relaxation-v1',verticalRelaxation=relaxation,up='normalized native instance matrix Y column',minimumPreNormalizationLength=1-relaxation,originalSourcePixelNormalUnchanged=True,placement='deferred native encoded normal only; ignored in forward',gameplayAccepted=False)
        result['boundaries'].append('Authored face lighting normal softens vertical curvature; source SDF, native shadows and geometry are retained. This is not an established disappearance or shadow-quality repair.')
    if fur_harmony is not None:
        result['authoredFurHarmony']=dict(revision='decoded-fur-chromaticity-v1',controls=fur_harmony,sourcePixelAndTexturesAndParametersUnchanged=True,selection='Decoded source RGB for hair; source diffuse chroma smoothstep for white ear/tail fur',luminancePreserved=True,gameplayAccepted=False)
        if fur_harmony['mode']=='decoded-hair-low-chroma':
            result['authoredFurHarmony']['selection']='Decoded source ForwardLit RGB chroma smoothstep; chromatic strands and shadows retained exactly, packed texture controls are not colors'
    if portrait_fill is not None:
        result['authoredPortraitFill']=dict(revision='bounded-camera-soft-fill-v1',controls=portrait_fill,sourcePixelAndTexturesAndParametersUnchanged=True,normal='authored face lighting normal' if face_normal is not None else 'original geometric normal',peakCap=portrait_fill['strength'],cameraRegister=8,cameraVector=71,placement='helper emission output; native deferred combines with existing bounded floor and exposure ratio',gameplayAccepted=False)
        result['boundaries'].append('Authored camera-oriented soft fill approximates a preferred appearance; it does not add a healing buff, particles or an actual game light and is not full Unity renderer restoration.')
    if color_upload is not None:
        result['sourceColorUpload']=dict(policy=color_upload,rawMaterialAndRuntimeParametersUnchanged=True,
            convertedShaderValues='RGB converted once by original Material Color/HDR/Gamma flags or proven MPB.SetColor path; alpha and Vector data preserved',
            boundary='Source/API upload contract only; active original game Recipe/light selection and final NR output remain unobserved')
    if light_direction is not None:
        result['nativeMainLightDirection']=dict(policy=light_direction,field='FC_ShadowDir',sceneRegister=8,
            vectorIndex=35,byteOffset=560,semantic='surface-to-light; no sign inversion',
            consumedBySource=any(x['field']=='_MainLightPosition' for x in audit),
            sourcePixelInstructionsAndMaterialValuesUnchanged=True,gameplayAccepted=False)
    if face_basis is not None:
        result['nativeFaceBasis']=dict(policy=face_basis,instanceRegister=4,instanceStrideVectors=13,
            forward='negative native instance matrix Z column',left='positive native instance matrix X column',
            sourcePixelInstructionsAndMaterialValuesUnchanged=True,gameplayAccepted=False,
            boundary='Inspected model-space face basis; uses object orientation, not a reconstructed animated source head-bone transform')
    if outline_hull is not None:
        result['sourceOutlineHull']=dict(revision='inward-to-source-v1',sourcePixelInstructionsUnchanged=True,
            input='Recover outward source normal and tangent handedness from the separately authored inward hull',
            geometry='Caller must preserve source normals, colors, UV and skin weights; width/raster state are separate native adaptations',gameplayAccepted=False)
    if runtime_values:
        result['runtimeLayer']=dict(provenance=profile['runtimeProvenance'],originalSavedPropertiesUnchanged=True,effectivePropertiesDiffer=props!=profile['savedProperties'])
        result['boundaries'].append('Runtime configuration components retained; original source API color conversion and live state unverified' if color_upload is None else 'Source/API Linear color upload follows the pinned contract; active original game configuration and live scene state remain unobserved')
    return header+'\n'.join(decl+resources)+'\n'+body+'\n'+entry,result
