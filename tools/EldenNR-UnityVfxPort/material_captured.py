"""Compile captured source VFX layers over the native NR SFX ABI.

Captures supply original GLSL, geometry, rendered population and per-draw
matrices/parameters. This adapter never substitutes a primary-texture material.
All outputs are private loose members; packaging and gameplay remain separate.
"""
from __future__ import annotations
import argparse,copy,hashlib,re,struct
from pathlib import Path
from material_build import load,save,pin,check,sha,executable
from material_preview import compile_helper,run
from material_native_dxil import source_transport,source_rgba
from material_vertex import append_vertex
from material_preview_common import HEADER
from material_math import NATIVE_EXPOSURE_FACTOR
from material_display_contract import code_only
from build_burn_ir import intval,chunks
from combined_pass import signature
from build_unity_native import canonical,sig_rows,metadata_tree
from unity_native_hlsl import scalar,vector
from unity_smd import append_textures

SCHEMA='EldenNR.UnityVfx.CapturedMaterials.v1'
def ordered_value_types(m):
 """LLVM extractvalue needs its aggregate definition before the function.

 Existing helpers without new value types retain their exact original text.
 """
 at=m.prefix.index('define ');tail=m.prefix[at:];types=re.findall(r'^%[^=\n]+? = type .+$',tail,re.M)
 if not types:return False
 for line in types:tail=tail.replace(line+'\n','',1)
 m.prefix=m.prefix[:at]+'\n'.join(types)+'\n'+tail;return True
def literal(v):
 if not isinstance(v,list):return scalar(v)
 return vector(v)
def gl(v):
 if isinstance(v,list):return 'vec'+str(len(v))+'('+','.join(gl(x) for x in v)+')'
 v=struct.unpack('<f',struct.pack('<f',v))[0];t=format(v,'.9g');return t if '.' in t or 'e' in t.lower() else t+'.0'

def history(name,samples,values):
 """Piecewise linear capture playback, exact at every retained frame."""
 pairs=[]
 for s,v in zip(samples,values):
  t=struct.unpack('<f',struct.pack('<f',s['age']))[0]
  if pairs and t==pairs[-1][0]:
   if v!=pairs[-1][1]:raise ValueError('Unequal capture values at one native age')
   continue
  pairs.append((t,v))
 kind='float'+str(len(values[0])) if isinstance(values[0],list) else 'float'
 if all(v==pairs[0][1] for t,v in pairs):return f'{kind} {name}(float t){{return {literal(pairs[0][1])};}}\n'
 # Eliminate only exactly constant interior runs; endpoints stay unchanged.
 selected=[pairs[0]]
 for i in range(1,len(pairs)-1):
  if pairs[i-1][1]==pairs[i][1]==pairs[i+1][1]:continue
  selected.append(pairs[i])
 selected.append(pairs[-1]);pairs=selected
 code=[f'{kind} {name}(float t){{',f'if(t<={scalar(pairs[0][0])})return {literal(pairs[0][1])};']
 for (ta,a),(tb,b) in zip(pairs,pairs[1:]):
  code.append(f'if(t<{scalar(tb)})return lerp({literal(a)},{literal(b)},saturate((t-{scalar(ta)})/{scalar(tb-ta)}));')
 code+=['return '+literal(pairs[-1][1])+';}'];return '\n'.join(code)+'\n'

def parameters(particles):
 methods=[];cases=[]
 for i,p in enumerate(particles):
  for k in ['tint','frame','custom','extra']:
   methods.append(history(f'p{i}_{k}',p['samples'],[s[k] for s in p['samples']]))
  cases.append('if(key=='+scalar(p['key'])+'){p.valid=1;p.clock='+scalar(p['birth'])+'+age*'+scalar(p['life'])+';'+''.join(f'p.{k}=p{i}_{k}(age);' for k in ['tint','frame','custom','extra'])+'return p;}')
 return '\n'.join(methods)+'''struct PreviewParameters{float clock,valid;float4 tint,frame,custom,extra;};
PreviewParameters previewParameters(float age,float key){PreviewParameters p=(PreviewParameters)0;
'''+''.join(cases)+'return p;}\n'

def cross_fragment(profile,folder,r):
 folder.mkdir(parents=True,exist_ok=True);original=profile['fragment'];u=copy.deepcopy(profile['uniforms']);refraction=profile['refraction'];declarations=[];samplers={}
 if not refraction:u.update(nativeHasSceneDepth=1,nativeCameraNearFar=[.01,2000])
 common=[('vec2','vUv',False),('vec2','vUv2',False),('vec2','nativeUv3',False),('vec4','vTint',False),('vec4','vCustom',False),('vec4','vExtra',False),('vec3','waterNormal',False),('vec3','waterView',False),('float','time',False),('vec2','nativeSceneSize',True),('float','nativeOrthographic',True)]
 varyings=([('vec4','v1',False),('vec2','v2',False),('vec2','w2',False),('vec4','v3',False),('vec4','v4',False),('vec3','v5',False),('float','time',False),('vec2','sourceRasterSize',True)] if refraction else common)
 dynamic={x[1] for x in varyings};aliases=profile['samplerAliases'];bind={x['slot']:x for x in profile['textureBindings']}
 def uniform(m):
  kind,names=m[1],m[2]
  for name in names.split(','):
   name=name.strip()
   if '[' in name:
    bare,extent=re.fullmatch(r'(\w+)\[(\d+)\]',name).groups();extent=int(extent)
    if bare=='p_Origcb0':continue
    val=u[bare]
    declarations.append(f'const {kind} {bare}[{extent}]={kind}[{extent}]('+','.join(gl(val[i:i+4]) for i in range(0,len(val),4))+');');continue
   if kind=='sampler2D':
    slot=56 if name=='nativeSceneDepth' or name=='SPIRV_Cross_Combinedt0s0_s' else 45 if name=='SPIRV_Cross_Combinedt1s1_s' else aliases[name]
    declarations.append(f'layout(set=0,binding={slot}) uniform sampler2D {name};');samplers[name]=slot
   elif name not in dynamic:declarations.append(f'const {kind} {name}={gl(u[name])};')
  return ''
 body=re.sub(r'precision\s+\w+\s+\w+\s*;','',original)
 body=re.sub(r'uniform\s+(?:highp\s+)?(sampler2D|vec[234]|float)\s+([^;]+);',uniform,body)
 body=re.sub(r'(?:varying|in)\s+(?:highp\s+)?(?:vec[234]|float)\s+[^;]+;','',body)
 body=re.sub(r'layout\(location\s*=\s*0\)\s*out\s+highp\s+vec4\s+o0;','',body)
 if refraction:
  body=body.replace('p_Origcb0[0]','vec4(time*0.05,time,time*2.0,time*3.0)').replace('p_Origcb0[1]','vec4(199999.0,1.0,99.9995,0.0005)').replace('p_Origcb0[2]','vec4(0.0,1.0,0.0,0.0)')
  body=body.replace('o0 = param;','fragColor = param;')
 body=body.replace('texture2DGradEXT(','textureGrad(').replace('texture2DLodEXT(','textureLod(').replace('texture2D(','texture(').replace('gl_FragColor','fragColor')
 header='#version 450\n'+'\n'.join(declarations)+'\n'+'\n'.join(f'layout(location={i}) '+('flat ' if flat else '')+f'in {kind} {name};' for i,(kind,name,flat) in enumerate(varyings))+'\nlayout(location=0) out vec4 fragColor;\n'
 src=folder/'source.frag';spv=folder/'source.spv';cross=folder/'source.cross.hlsl';src.write_text(header+body,'utf8')
 run([check(r['glslang']),'-V','--target-env','vulkan1.0','-S','frag','-o',spv,src]);run([check(r['spirvCross']),spv,'--hlsl','--shader-model','60','--output',cross])
 text=cross.read_text('utf8');states={}
 def sampler(m):
  name=m[1];image=name.removeprefix('_').removesuffix('_sampler');slot=samplers[image]
  state='nativeDepthSampler' if slot==56 else 'previewClamp' if slot==45 or bind[slot]['wrapU']==bind[slot]['wrapV']==1 else 'previewRepeat';states[name]=state;return ''
 text=re.sub(r'SamplerState\s+(\w+)\s*:\s*register\(s\d+(?:,\s*space0)?\);',sampler,text)
 for name,state in states.items():text=re.sub(r'\b'+re.escape(name)+r'\b',state,text)
 depth_name='SPIRV_Cross_Combinedt0s0_s' if refraction else 'nativeSceneDepth'
 text,depth_count=re.subn(re.escape(depth_name)+r'\.Sample\(nativeDepthSampler,\s*([^;\n]+?)\)',r'sourcePreviewDepth(\1)',text)
 if refraction:
  text,color_count=re.subn(r'SPIRV_Cross_Combinedt1s1_s\.Sample\(previewClamp,\s*([^;\n]+?)\)',r'SPIRV_Cross_Combinedt1s1_s.Sample(previewClamp,float2((\1).x,1-(\1).y))',text)
  if color_count!=1:raise ValueError('Exact original refraction scene-color sample required')
 else:color_count=0
 depth='''float sourcePreviewZ(float eye,float ortho){return ortho>0.5f?(eye-0.01f)/1999.99f:2000.0f*(eye-0.01f)/(eye*1999.99f);}
'''
 if depth_count:depth+='float4 sourcePreviewDepth(float2 uv){float raw='+depth_name+'''.Sample(nativeDepthSampler,float2(uv.x,1-uv.y)).r;float eye=nativeEyeDepth(raw);
'''+('return ((1.0f/eye-0.0005f)/99.9995f).xxxx;' if refraction else 'return sourcePreviewZ(eye,asuint(nrScene[88].x)==0u?1.0f:0.0f).xxxx;')+'}\n'
 first=re.search(r'^(?:void|float[234]?|SPIRV_Cross_Output)\s+\w+\([^;]*?\)\s*\{',text,re.M)
 if not first:raise ValueError('Compiled source fragment function missing')
 text=text[:first.start()]+depth+text[first.start():];text=text.replace(' main(',' previewCaptured(')
 resources='SamplerState previewRepeat:register(s2);SamplerState previewClamp:register(s3);SamplerState nativeDepthSampler:register(s1);\n'
 return resources+text,dict(sourceFragmentSha256=hashlib.sha256(original.encode()).hexdigest(),glsl=pin(src),spirv=pin(spv),cross=pin(cross),literalFragmentMathRetained=True,nativeDepthSamples=depth_count,nativeSceneColorSamples=color_count,samplerStates=states,sceneColorRegister=45 if refraction else None)

def pixel_code(p,particles,cross):
 header=HEADER
 params=parameters(particles)
 entry='''NativeResult main(NativeInput input){float age=saturate(input.transport.z),key=round(saturate(input.transport.w)*1024.0f)/1024.0f;
PreviewParameters params=previewParameters(age,key);clip(params.valid-0.5f);SPIRV_Cross_Input p=(SPIRV_Cross_Input)0;
float4 sourceVertexColor=float4(input.nativeUV,input.tangent.w);
'''
 if p['refraction']:
  entry+='''p.v1=params.tint*sourceVertexColor;p.v2=input.transport.xy*params.frame.xy+params.frame.zw;p.w2=params.extra.xy;
p.v3=float4((input.clip.xy+input.clip.ww)*0.5f,input.clip.z,input.clip.w);p.v4=float4(input.normal.xyz,0);p.v5=nrScene[71].xyz-nativeWorldPosition(input.clip);
p.time=params.clock;
'''
 else:
  entry+='''p.vUv=input.transport.xy*params.frame.xy+params.frame.zw;p.vUv2=params.extra.xy;p.nativeUv3=params.custom.zw;
p.vTint=params.tint*sourceVertexColor;p.vCustom=params.custom;p.vExtra=params.extra;p.waterNormal=input.normal.xyz;p.waterView=nrScene[71].xyz-nativeWorldPosition(input.clip);
p.time=params.clock;p.nativeSceneSize=rcp(nrScene[85].zw);p.nativeOrthographic=asuint(nrScene[88].x)==0u?1.0f:0.0f;
'''
  if 'gl_FragCoord' in cross:entry+='p.gl_FragCoord=float4(input.screen.x,p.nativeSceneSize.y-input.screen.y,sourcePreviewZ(nativeEyeDepth(input.clip.z/input.clip.w),p.nativeOrthographic),input.screen.w);\n'
  if 'gl_FrontFacing' in cross:entry+='p.gl_FrontFacing=input.front;\n'
 entry+='float4 color=previewCaptured(p).fragColor;\n'
 o=p['overrides']
 if o:
  if 'rgb_multiplier_linear' in o:entry+='color.rgb*='+vector(o['rgb_multiplier_linear'])+';\n'
  if 'alpha_multiplier' in o:entry+='color.a*='+scalar(o['alpha_multiplier'])+';\n'
  if 'alpha' in o:
   u=p['uniforms'];rng='params.extra.x' if u['dissolveParticle']>.5 else scalar(u['dissolveRange'])
   entry+='color.a*=lerp(0.14f,0.44f,smoothstep(0.15f,0.85f,'+rng+'))*lerp(0.55f,1.0f,1-abs(dot(normalize(input.normal.xyz),normalize(nrScene[71].xyz-nativeWorldPosition(input.clip)))));\n'
 if p['blend']==4 and p['uniforms'].get('premultiply',0)>.5:entry+='color.rgb=color.a>0?color.rgb/color.a:float3(0,0,0);\n'
 entry+='uint instance=min((uint)round(input.normal.w),1u)*13;color.a*=nrInstance[instance+6].w;\n'
 if not p['refraction']:entry+=NATIVE_EXPOSURE_FACTOR+'\n'
 entry+='NativeResult result;result.color=color;result.auxiliary=float4(0,0,0,color.a);return result;}\n'
 return header+params+cross+entry

def vertex_code(profile,particles,skinned=False):
 methods=[];cases=[]
 for i,p in enumerate(particles):
  for field,rows,width in [('matrix',3,4),('normal',3,3)]:
   for row in range(rows):methods.append(history(f'p{i}_{field}{row}',p['samples'],[s[field][row*width:(row+1)*width] for s in p['samples']]))
  if profile['uniforms'].get('waterHasOffset',0)>.5:
   for f in ['emitterQ','particleQ','emitterScale','frame','custom','extra']:methods.append(history(f'p{i}_{f}',p['samples'],[s[f] for s in p['samples']]))
  c=f'if(key=={scalar(p["key"])}){{'
  for row in range(3):c+=f'm{row}=p{i}_matrix{row}(age);n{row}=p{i}_normal{row}(age);'
  if profile['uniforms'].get('waterHasOffset',0)>.5:
   for f in ['emitterQ','particleQ','emitterScale','frame','custom','extra']:c+=f'v.{f}=p{i}_{f}(age);'
  c+=f'v.clock={scalar(p["birth"])}+age*{scalar(p["life"])};v.cameraFacing={1 if p["mode"] in [0,1] else 0};return;}}';cases.append(c)
 offset=profile['uniforms'].get('waterHasOffset',0)>.5;u=profile['uniforms'];resource='';offset_body=''
 if offset:
  slot=profile['samplerAliases']['waterOffsetMap'];binding=next(b for b in profile['textureBindings'] if b['slot']==slot);state='previewClamp' if binding['wrapU']==binding['wrapV']==1 else 'previewRepeat'
  resource=f'Texture2D<float4> sourceOffset:register(t{slot});SamplerState {state}:register(s{3 if state=="previewClamp" else 2});\n'
  offset_body='float2 uv=lerp(input.uv/2048.0f*v.frame.xy+v.frame.zw,v.extra.xy,'+scalar(u['waterOffsetUV2'])+')*'+vector(u['waterOffsetUV'][:2])+'+'+vector(u['waterOffsetUV'][2:])+'+'+vector(u['waterOffsetPan'])+'*'+(scalar(u['nativeSelfScale']) if u['nativeUseSelfScale']>.5 else '(v.clock+'+scalar(u['nativeTimeOffset'])+')')+';\n'
  offset_body+='uv=lerp(uv,frac(uv),'+scalar(u['waterOffsetRepeat'])+');float3 delta=sourceOffset.SampleLevel('+state+',uv,0).rgb*'+vector(u['waterOffsetIntensity'][:3])+'*'+vector(u['waterOffsetTransformScale'])+';\n'
  if u['waterOffsetIntensity'][3]>.5:offset_body+='delta*=rotateQ(v.particleQ,(float3(input.normal.xyz)-127)/127);\n'
  offset_body+='local+=rotateQ(v.emitterQ,delta*v.emitterScale*(1+v.extra.w));\n'
 code='''cbuffer NRScene:register(b8){float4 nrScene[131];};cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRObject:register(b5){float4 nrObject[6];};cbuffer NRIndex:register(b10){int nrInstanceOffset;};cbuffer NRScroll:register(b11){float4 nrScroll[4];};
ByteAddressBuffer nativeInstanceIndices:register(t25);
struct Input{float3 position:POSITION0;uint4 normal:NORMAL0;uint4 tangent:TANGENT0;uint2 bone:BLENDINDICES0;float4 color:COLOR0;int2 uv:TEXCOORD0;uint instance:SV_InstanceID;};
struct Result{float4 position:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float3 color:TEXCOORD1;float clip0:SV_ClipDistance0;float clip1:SV_ClipDistance1;float4 transport:COLOR0;};
struct VertexParameters{float4 emitterQ,particleQ,frame,custom,extra;float3 emitterScale;float clock,cameraFacing;};
float3 rotateQ(float4 q,float3 v){return v+2*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
float4 projectNative(float3 world){float4 p=float4(world-nrScene[3].xyz,1);return float4(dot(nrScene[24],p),dot(nrScene[25],p),dot(nrScene[26],p),dot(nrScene[27],p));}
'''+resource+'\n'.join(methods)+'''
void sourceDraw(float age,float key,out float4 m0,out float4 m1,out float4 m2,out float3 n0,out float3 n1,out float3 n2,out VertexParameters v){m0=0;m1=0;m2=0;n0=float3(1,0,0);n1=float3(0,1,0);n2=float3(0,0,1);v=(VertexParameters)0;
'''+''.join(cases)+'''}
Result main(Input input){uint instance=nativeInstanceIndices.Load((nrInstanceOffset+input.instance)*4),base=instance*13;
uint objectIndex=asuint(nrInstance[base+4].x)+input.bone.x;
float4 a=nrObject[objectIndex*3],b=nrObject[objectIndex*3+1],c=nrObject[objectIndex*3+2];
float3 center=float3(a.w,b.w,c.w),x=normalize(float3(a.x,b.x,c.x)),y=normalize(float3(a.y,b.y,c.y)),z=normalize(float3(a.z,b.z,c.z));
float3x3 root=float3x3(x.x,y.x,z.x,x.y,y.y,z.y,x.z,y.z,z.z);
float ly=length(float3(a.y,b.y,c.y)),age=ly>0?saturate(length(float3(a.x,b.x,c.x))/ly-1):0;
float key=round(saturate(nrScroll[0].z)*1024.0f)/1024.0f;float4 m0,m1,m2;float3 n0,n1,n2;VertexParameters v;
sourceDraw(age,key,m0,m1,m2,n0,n1,n2,v);float4 pos=float4(input.position,1);
float3 local=float3(dot(m0,pos),dot(m1,pos),dot(m2,pos));
'''+offset_body+'''
float3 localNormal=float3(dot(n0,(float3(input.normal.xyz)-127)/127),dot(n1,(float3(input.normal.xyz)-127)/127),dot(n2,(float3(input.normal.xyz)-127)/127));
float3 world=center+mul(root,local),normal=normalize(mul(root,localNormal));
if(v.cameraFacing>0.5f){float3 cameraX=normalize(float3(nrScene[20].x,nrScene[21].x,nrScene[22].x)),cameraY=normalize(float3(nrScene[20].y,nrScene[21].y,nrScene[22].y));float3 cameraZ=normalize(cross(cameraX,cameraY));
float3 sourceCenter=float3(m0.w,m1.w,m2.w),draw=local-sourceCenter;
world=center+mul(root,sourceCenter)+cameraX*draw.x+cameraY*draw.y+cameraZ*draw.z;
normal=normalize(cameraX*localNormal.x+cameraY*localNormal.y+cameraZ*localNormal.z);}
float4 clip=projectNative(world);Result result;
result.position=clip;result.clip=clip;result.normal=float4(normal,instance);result.tangent=float4(1,0,0,input.color.a);result.color=input.color.rgb;
result.clip0=dot(clip,nrScene[4]);result.clip1=dot(clip,nrInstance[base+3]);result.transport=float4(input.uv/2048.0f,age,nrScroll[0].z);return result;}
'''
 return code.replace('uint2 bone:BLENDINDICES0;','uint4 bone:BLENDINDICES0;') if skinned else code

def ensure_resources(target,helper,providers):
 """Import only pinned native globals/samplers and authored material slots."""
 root=target.items(target.resource_root());hr=helper.items(helper.resource_root());audit=[]
 for cls in [0,2,3]:
  rows=target.items(root[cls]) if root[cls]!='null' else [];known={tuple(intval(target.items(x)[i]) for i in [3,4,5]) for x in rows}
  for ref in helper.items(hr[cls]) if hr[cls]!='null' else []:
   row=helper.items(ref);key=tuple(intval(row[i]) for i in [3,4,5])
   if key in known:continue
   native=None
   if cls==0 and key[0]==0 and 1<=key[1]<=8 and key[2]==1:native=(helper,ref,'private MATBIN/SMD texture')
   elif cls==0 and key==(0,45,1) or cls==3 and key in [(0,1,1),(0,2,1),(0,3,1)]:
    for source in providers:
     rr=source.items(source.resource_root())[cls]
     matches=[x for x in source.items(rr) if tuple(intval(source.items(x)[i]) for i in [3,4,5])==key] if rr!='null' else []
     if matches:native=(source,matches[0],'pinned original native descriptor');break
   if native is None:raise ValueError('Unbound capture resource '+str((cls,key)))
   source,ref,policy=native;nr=target.imp(source,ref);record=target.items(nr);record[0]='i32 '+str(max((intval(target.items(x)[0]) for x in rows),default=-1)+1);target.set(nr,record);rows.append(nr);known.add(key);audit.append(dict(kind=cls,register=key[1],policy=policy))
  if rows:
   if root[cls]=='null':root[cls]=target.add(rows)
   else:target.set(root[cls],rows)
 target.set(target.resource_root(),root);return audit

def prepare(recipe_path):
 r=load(recipe_path)
 if r['schema']!=SCHEMA:raise ValueError('Unknown capture recipe')
 out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
 if (out/'plan.json').exists():raise FileExistsError('Completed capture plan exists')
 scene=load(check(r['scene']));native=load(check(r['nativeContracts']));family='S[A]_Soft_NoLight';carrier=next(b for b in native['bundles'] if b['family']==family)
 frame,_=executable(check(r['frameReference']),check(r['dxc']));color,_=executable(check(r['sceneColorReference']),check(r['dxc']))
 if chunks(r['frameReference']['path'])['RTS0']!=chunks(r['sceneColorReference']['path'])['RTS0']:raise ValueError('Different native scene-color root')
 linear_index=r['linearMetadataRecordIndex'];raw_reference=check(r['linearMetadataReference']).read_bytes();ref=raw_reference[152+linear_index*48:200+linear_index*48];compiled=[];profiles=[];cache={}
 for p in scene['profiles']:
  particles=[x for x in scene['particles'] if x['key'] in p['particles']];folder=out/'helpers'/p['key']
  cross,audit=cross_fragment(p,folder,r);ph,pm=compile_helper(pixel_code(p,particles,cross),folder/'pixel',r);vh,vm=compile_helper(vertex_code(p,particles),folder/'vertex',r,'vs_6_0');sh,sm=compile_helper(vertex_code(p,particles,True),folder/'vertex-skin',r,'vs_6_0');rows=[]
  save(folder/'audit.json',dict(**audit,particles=len(particles),historySamples=sum(len(x['samples']) for x in particles),clock='Native b5 X/Y length ratio; authored positive conservative bounds; FXR unk_er_f1_5=0',vertexColorTransport='Original COLOR0 rgb -> TEXCOORD1.xyz; alpha -> TANGENT0.w in private family only',sourceVertexOffset=bool(p['uniforms'].get('waterHasOffset',0)),gameplay=False))
  for member in carrier['members']:
   src=check(member);suffix=member['name'][len(family):];operation='vertex' if suffix in ['_Fwd.vpo','_Fwd@[cl].vpo','_Fwd_Skin.vpo','_Fwd_Skin@[cl].vpo'] else 'pixel' if suffix in ['_Fwd.ppo','_Fwd_[A].ppo'] else None;dst=src
   if operation:
    hm,helper=((sm,sh) if '_Skin' in suffix else (vm,vh)) if operation=='vertex' else (pm,ph);ck=hashlib.sha256((member['sha256']+sha(helper)).encode()).hexdigest()
    if ck not in cache:
     stage=out/'programs'/ck;stage.mkdir(parents=True,exist_ok=True);copied=stage/src.name;copied.write_bytes(src.read_bytes());m,_=executable(copied,check(r['dxc']));resourceAudit=ensure_resources(m,hm,[frame,color]);originalBody=m.body()
     if operation=='vertex':proof=source_transport(m);proof['vertexSupplement']=append_vertex(m,hm,dict(policy='Captured original full source affine transforms, color masks, UV0 and vertex displacement',sourceCppExact=False))
     else:
      # The donor texture's alpha-test policy is unrelated to the original
      # source fragment. Preserve its body with only its discard calls off.
      body=m.body();removed=[]
      def no_discard(match):removed.append(match[0]);return match[0].replace('i1 '+match[1]+')','i1 false)')
      body=re.sub(r'call void @dx.op.discard\(i32 82, i1 ([^)]+)\)',no_discard,body);m.prefix=m.prefix.replace(m.body(),body,1)
      proof=source_rgba(m,hm,frame);proof['donorDiscardCalls']=removed
     proof.update(originalNativeBody=originalBody,importedResources=resourceAudit)
     ordered_value_types(m)
     ir=stage/'native.ll';ir.write_text(m.output(),'utf8');proofPath=stage/'proof-input.json';save(proofPath,proof)
     item=dict(key=ck,operation=operation,source=pin(src),sourceCache=str(copied),ir=str(ir),irSha256=sha(ir),output=str(stage/('native.vpo' if operation=='vertex' else 'native.ppo')),rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig')),proof=str(proofPath),helper=pin(helper));compiled.append(item);cache[ck]=item
    dst=Path(cache[ck]['output'])
   elif src.suffix=='.metaparam':
    bindings=p['textureBindings'];raw,meta=append_textures(src.read_bytes(),[x['nativeName'] for x in bindings],[bool(x['colorSpace']) for x in bindings],linear_record=ref);dst=out/'metadata'/(p['privateFamily']+'.metaparam');dst.parent.mkdir(exist_ok=True);dst.write_bytes(raw)
   rows.append(dict(source=pin(src),sourceName=member['name'],privateName=p['privateFamily']+suffix,output=str(dst),operation=operation))
  q={k:v for k,v in p.items() if k not in ['fragment','vertex','uniforms']};q.update(members=rows,metadataProof=meta,helper=pin(ph),vertexHelper=pin(vh),vertexSkinHelper=pin(sh),audit=pin(folder/'audit.json'));profiles.append(q)
  print('CAPTURE_HELPERS_PREPARED',len(profiles),p['key'],len(particles),flush=True)
 plan=dict(schema=SCHEMA,state='PREPARED',recipe=pin(recipe_path),profiles=profiles,compile=compiled,carrier=carrier,sourcePins=[r[k] for k in ['scene','nativeContracts','frameReference','sceneColorReference','linearMetadataReference','dxc','glslang','spirvCross']],gameplay=False)
 save(out/'plan.json',plan);print('CAPTURE_SHADER_PLAN',len(profiles),len(compiled),flush=True)

def verify(plan_path):
 plan=load(plan_path);r=load(check(plan['recipe']));rows=[]
 for item in plan['compile']:
  if sha(item['ir'])!=item['irSha256']:raise ValueError('Prepared native IR changed')
  if 'reusedProof' in item:
   old=load(check(item['reusedProof']));row=next(x for x in old['programs'] if x['output']==item['output'])
   if sha(item['output'])!=row['sha256']:raise ValueError('Unchanged compiled source program differs from prior proof')
   rows.append(dict(row,reusedProof=item['reusedProof'],exactIrReused=True));continue
  actual,_=executable(item['output'],check(r['dxc']));prepared=type(actual)(Path(item['ir']).read_text('utf8'));original,_=executable(item['sourceCache'],check(r['dxc']))
  if canonical(actual)!=canonical(prepared):raise ValueError('Compiled full instruction readback differs from authored IR')
  if chunks(item['output'])['RTS0']!=chunks(item['sourceCache'])['RTS0']:raise ValueError('Native root changed')
  for stage in ['input','output']:
   if sig_rows(actual,stage)!=sig_rows(prepared,stage):raise ValueError('Native helper interface changed')
  proof=load(item['proof']);body=prepared.body();marker='  br label %xy_stretch_entry' if item['operation']=='vertex' else '  br label %xy_helper_entry'
  if body.count(marker)!=1:raise ValueError('Single appended source consumer required')
  restored=body[:body.index(marker)]+'  ret void\n}'
  if item['operation']=='vertex':
   ident=proof['outputId'];restored='\n'.join(x for x in restored.splitlines() if '%xy_age_' not in x and not re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(ident)+',',x))
  else:
   # Only original donor discard operands were deliberately disabled.
   originals=proof['donorDiscardCalls'];index=[0]
   def restore_discard(m):
    value=originals[index[0]];index[0]+=1;return value
   restored=re.sub(r'call void @dx.op.discard\(i32 82, i1 false\)',restore_discard,restored)
   if index[0]!=len(originals):raise ValueError('Donor discard inverse count differs')
  if code_only(restored)!=code_only(original.body()):raise ValueError('Original native body inverse failed')
  rows.append(dict(output=item['output'],sha256=sha(item['output']),operation=item['operation'],fullCompiledReadbackExact=True,originalNativeBodyInverseExact=True,nativeRootExact=True,sourceHelper=item['helper']))
 for p in plan['sourcePins']:check(p)
 scene=load(check(r['scene']));save(Path(plan_path).parent/'verified.json',dict(schema=SCHEMA,state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING',profiles=len(plan['profiles']),sourceParticles=len(scene['particles']),programs=rows,gameplay=False))
 print('CAPTURE_NATIVE_STATIC_PASS',len(rows),'programs',len(scene['particles']),'particles',flush=True)

def update_camera(recipe_path):
 r=load(recipe_path);out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
 if (out/'plan.json').exists():raise FileExistsError('Fresh camera-facing plan required')
 plan=load(check(r['previousPlan']));previous=load(check(r['previousProof']));scene=load(check(r['scene']));frame,_=executable(check(r['frameReference']),check(r['dxc']));color,_=executable(check(r['sceneColorReference']),check(r['dxc']));old_profiles={x['key']:x for x in plan['profiles']};changed_outputs=set();changed=[]
 if previous['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING':raise ValueError('Passing previous complete program proof required')
 for p in scene['profiles']:
  ps=[x for x in scene['particles'] if x['key'] in p['particles']]
  if not any(x['mode'] in [0,1] for x in ps):continue
  q=old_profiles[p['key']];helpers={skin:compile_helper(vertex_code(p,ps,skin),out/'helpers'/p['key']/('skin' if skin else 'rigid'),r,'vs_6_0') for skin in [False,True]};q['vertexHelper']=pin(helpers[False][0]);q['vertexSkinHelper']=pin(helpers[True][0])
  for member in q['members']:
   if member['operation']!='vertex':continue
   helper,hm=helpers['_Skin' in member['sourceName']]
   changed_outputs.add(member['output']);src=check(member['source']);stage=out/'programs'/hashlib.sha256((member['source']['sha256']+sha(helper)).encode()).hexdigest();stage.mkdir(parents=True,exist_ok=True);copied=stage/src.name;copied.write_bytes(src.read_bytes());m,_=executable(copied,check(r['dxc']));imports=ensure_resources(m,hm,[frame,color]);body=m.body();proof=source_transport(m);proof['vertexSupplement']=append_vertex(m,hm,dict(policy='Captured source billboard matrix mapped to live native camera basis, source center retained in emitter space',sourceCppExact=False));proof.update(originalNativeBody=body,importedResources=imports);ordered_value_types(m)
   ir=stage/'native.ll';ir.write_text(m.output(),'utf8');pp=stage/'proof-input.json';save(pp,proof);output=stage/'native.vpo';member['output']=str(output)
   changed.append(dict(key=stage.name,operation='vertex',source=member['source'],sourceCache=str(copied),ir=str(ir),irSha256=sha(ir),output=str(output),rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig')),proof=str(pp),helper=pin(helper)))
 unchanged=[x for x in plan['compile'] if x['output'] not in changed_outputs]
 for x in unchanged:x['reusedProof']=r['previousProof']
 plan['compile']=unchanged+changed;plan.update(recipe=pin(recipe_path));plan['sourcePins']+=[r['previousPlan'],r['previousProof']]
 save(out/'plan.json',plan);print('CAPTURE_CAMERA_UPDATED',len(changed),'vertex programs; all other programs unchanged',flush=True)

def complete_forward(recipe_path):
 """Complete missing native forward VS permutations for rigid source carriers.

 Existing vertex helper HLSL is pinned, so this does not change the caller's
 identity/age transport. The actual native Skin input contract is retained.
 This mode fixes an interface defect; it does not assert gameplay selection.
 """
 r=load(recipe_path)
 if r['schema']!=SCHEMA:raise ValueError('Unknown capture recipe')
 out=Path(r['output']);out.mkdir(parents=True,exist_ok=True)
 if (out/'plan.json').exists():raise FileExistsError('Fresh forward-completion output required')
 plan=load(check(r['previousPlan']));previous=load(check(r['previousProof']))
 gp=load(check(r['geometryProof']))
 if not gp.get('models') or not all(x.get('rigidIdentityCarrier') for x in gp['models']):
  raise ValueError('This source-affine supplement requires verified rigid identity carriers')
 if previous['state']!='NATIVE_STATIC_PASS_GAMEPLAY_PENDING':raise ValueError('Compiled prior-program readback proof required')
 frame,_=executable(check(r['frameReference']),check(r['dxc']));color,_=executable(check(r['sceneColorReference']),check(r['dxc']))
 changed=[];audit=[]
 for p in plan['profiles']:
  members=[m for m in p['members'] if m['sourceName'].endswith(('_Fwd_Skin.vpo','_Fwd_Skin@[cl].vpo'))]
  if len(members)!=2 or any(m.get('operation') is not None for m in members):
   raise ValueError('Expected exactly two unadapted native forward Skin variants')
  src_hlsl=check(r['vertexSources'][p['key']]);code=src_hlsl.read_text('utf8')
  needle='uint2 bone:BLENDINDICES0;'
  if code.count(needle)!=1:raise ValueError('Expected the exact rigid carrier helper interface')
  skin_code=code.replace(needle,'uint4 bone:BLENDINDICES0;')
  helper,hm=compile_helper(skin_code,out/'helpers'/p['key']/'skin',r,'vs_6_0')
  p['vertexSkinHelper']=pin(helper)
  for member in members:
   src=check(member['source']);stage=out/'programs'/hashlib.sha256((member['source']['sha256']+sha(helper)).encode()).hexdigest();stage.mkdir(parents=True,exist_ok=True)
   copied=stage/src.name;copied.write_bytes(src.read_bytes());m,_=executable(copied,check(r['dxc']))
   imports=ensure_resources(m,hm,[frame,color]);body=m.body();proof=source_transport(m)
   proof['vertexSupplement']=append_vertex(m,hm,dict(policy='Complete forward Skin interface for the same verified rigid source geometry; preserve pinned affine/key/age math',sourceCppExact=False))
   proof.update(originalNativeBody=body,importedResources=imports);ordered_value_types(m)
   ir=stage/'native.ll';ir.write_text(m.output(),'utf8');pp=stage/'proof-input.json';save(pp,proof);output=stage/'native.vpo'
   member.update(output=str(output),operation='vertex')
   changed.append(dict(key=stage.name,operation='vertex',source=member['source'],sourceCache=str(copied),ir=str(ir),irSha256=sha(ir),output=str(output),rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig')),proof=str(pp),helper=pin(helper)))
  audit.append(dict(profile=p['key'],inputHlsl=pin(src_hlsl),newHlsl=pin(helper.parent/'source.hlsl'),onlyHelperChange='BLENDINDICES0 uint2 -> uint4; actual native Skin input signature retained'))
  print('FORWARD_SKIN_PREPARED',p['key'],flush=True)
 for item in plan['compile']:item['reusedProof']=r['previousProof']
 plan['compile']+=changed;plan.update(recipe=pin(recipe_path),forwardCompletion=audit)
 plan['sourcePins']+=[r['previousPlan'],r['previousProof'],r['geometryProof']]+list(r['vertexSources'].values())
 save(out/'plan.json',plan);print('FORWARD_COMPLETION_PLAN',len(changed),'new; prior programs unchanged',flush=True)

if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('mode',choices=['prepare','verify','order-types','camera','complete-forward']);a.add_argument('path');v=a.parse_args()
 if v.mode=='order-types':
  plan=load(v.path);changed=0
  for item in plan['compile']:
   if Path(item['output']).exists():continue
   m=__import__('build_burn_ir').Module(Path(item['ir']).read_text('utf8'))
   if ordered_value_types(m):
    Path(item['ir']).write_text(m.output(),'utf8');item['irSha256']=sha(item['ir']);changed+=1
  save(v.path,plan);print('ORDERED_NEW_VALUE_TYPES',changed)
 else:({'prepare':prepare,'verify':verify,'camera':update_camera,'complete-forward':complete_forward}[v.mode])(v.path)
