"""Build an independent D3D12 source-math scene. Calibration status stays explicit."""
import argparse,hashlib,json,re,shutil,struct,subprocess
from pathlib import Path
def load(p):return json.loads(Path(p).read_text('utf-8-sig'))
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
GLOBALS='''cbuffer Preview:register(b0){float4x4 vp;float4x4 invvp;float4x4 lightvp;float4 eye;float4 light;float4 lightColor;float4 ambient;float4 controls;};
'''
VERTEX=GLOBALS+'''
struct In{float3 p:POSITION;float3 n:NORMAL;float4 t:TANGENT;float2 uv:TEXCOORD0;float2 uv1:TEXCOORD1;float4 c:COLOR;};
struct Out{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float4 uv:TEXCOORD0;float4 color:COLOR0;};
Out main(In i){Out o;o.screen=mul(vp,float4(i.p,1));o.clip=o.screen;o.normal=float4(i.n,0);o.tangent=i.t;o.uv=float4(i.uv,i.uv1);o.color=i.c;return o;}
float4 shadow(In i):SV_Position{return mul(lightvp,float4(i.p,1));}
'''
COMPOSITE='''
Texture2D<float> previewShadow:register(t15);
float visibility(float3 p){float4 q=mul(lightvp,float4(p,1));float3 s=q.xyz/q.w;float2 uv=s.xy*float2(.5,-.5)+.5;if(any(uv<0)||any(uv>1))return 1;float sum=0;[unroll]for(int y=-1;y<=1;y++)[unroll]for(int x=-1;x<=1;x++){float d=previewShadow.Load(int3(clamp(int2(uv*1024)+int2(x,y),0,1023),0));sum+=s.z-.0015<=d?1:.18;}return sum/9;}
float3 outputColor(float3 c){c=max(c*controls.x,0);c=c/(1+c);return lerp(c*12.92,1.055*pow(c,1/2.4)-.055,step(.0031308,c));}
float4 main(NativeInput i):SV_Target0{NativeResult s=sourceMain(i);float3 p=nrWorldPosition(i.clip),n=normalize(i.normal.xyz);float3 base=max(s.diffuse.rgb,0);base/=max(1,max(base.r,max(base.g,base.b)));float direct=saturate(dot(n,light.xyz))*visibility(p);float fill=saturate(dot(n,normalize(eye.xyz-p)))*controls.y;float3 lit=base*(ambient.rgb+lightColor.rgb*direct*DIFFUSE_WEIGHT)+s.emission.rgb+base*FLOOR_WEIGHT+base*fill;return float4(outputColor(lit),PREVIEW_ALPHA);}
'''
def main():
 ap=argparse.ArgumentParser();ap.add_argument('--asset',required=True);ap.add_argument('--contract',required=True);ap.add_argument('--dxc',required=True);ap.add_argument('--output',required=True);args=ap.parse_args()
 root=Path(args.output).resolve();root.mkdir(parents=True,exist_ok=False);asset_path=Path(args.asset).resolve();assets=asset_path.parent;a=load(asset_path);contract=load(args.contract);sources=root/'sources';sources.mkdir();compiled=root/'shaders';compiled.mkdir()
 def compile(text,name,target,entry='main'):
  source=sources/(name+'.hlsl');source.write_text(text,encoding='utf-8');out=compiled/(name+'.dxil');subprocess.run([args.dxc,'-T',target,'-E',entry,'-O3','-Fo',str(out),str(source)],check=True,capture_output=True);return str(out)
 vs=compile(VERTEX,'vertex','vs_6_0');svs=compile(VERTEX,'shadow','vs_6_0','shadow');scene=dict(schema='EldenNR.IndependentScene.v1',vertexShader=vs,shadowVertexShader=svs,meshes=[],asset=str(asset_path),calibration='UNCALIBRATED_SOURCE_MATH_WITH_PROVISIONAL_LIGHT_COMPOSITE',boundaries=['NR native prefix and complete deferred/post-processing not yet reproduced','Bind pose, no animation or cloth','Three provisional lighting presets must be replaced with sourced environments'])
 for m,c in zip(a['meshes'],contract['materials']):
  if m['meshIndex']!=c['meshIndex']:raise ValueError('Mesh correspondence mismatch')
  profile=c.get('profile');textures=[]
  for t in c['bindings']:
   if t['nativeSlot'] is None or not t['textureFile']:continue
   p=assets/t['textureFile'];data=p.read_bytes();fmt=struct.unpack_from('<I',data,128)[0] if data[84:88]==b'DX10' else 0
   if t.get('colorSpace')==1:fmt={71:72,74:75,77:78,98:99,28:29}.get(fmt,fmt)
   elif t.get('colorSpace')==0:fmt={72:71,75:74,78:77,99:98,29:28}.get(fmt,fmt)
   textures.append(dict(register=t['nativeSlot'],path=str(p),format=fmt,sha256=sha(p)))
  if profile:
   helper=Path(profile['helper']['path']);src=helper.with_suffix('.hlsl');text=src.read_text('utf-8-sig');text=text.replace('NativeResult main(NativeInput input)','NativeResult sourceMain(NativeInput input)')
   if 'sourceMain' not in text:raise ValueError('Unknown helper interface')
   weight=.22 if m['meshIndex'] in [1,2,6,7,8] else .45;floor=.58 if m['meshIndex'] in [1,8] else .24
   alpha='1';transparent=m['meshIndex']==3
   if transparent:alpha='t0.Sample(nativeWrap,float2(i.uv.x,1-i.uv.y)).a'
   ps=compile(GLOBALS+text+'\n'+COMPOSITE.replace('DIFFUSE_WEIGHT',str(weight)).replace('FLOOR_WEIGHT',str(floor)).replace('PREVIEW_ALPHA',alpha),f'material-{m[mesh_index_key]}','ps_6_0')
  else:
   # Eyebrow native carrier remains in source package; this inspection bridge uses its actual texture.
   text=GLOBALS+'''Texture2D<float4> eyebrow:register(t0);SamplerState wrap:register(s4);struct NativeInput{float4 screen:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float4 uv:TEXCOORD0;float4 color:COLOR0;bool front:SV_IsFrontFace;};float4 main(NativeInput i):SV_Target0{float4 c=eyebrow.Sample(wrap,i.uv.xy);clip(c.a-.5);return c;}'''
   ps=compile(text,'eyebrow-inspection','ps_6_0');transparent=False
  scene['meshes'].append(dict(meshIndex=m['meshIndex'],name=c['nativeMaterial'],sourceMaterial=c['sourceMaterial'],vertices=str(assets/m['vertices']),indices=str(assets/m['indices']),pixelShader=ps,textures=textures,transparent=transparent,sourceHelper=profile['helper'] if profile else None))
 (root/'scene.json').write_text(json.dumps(scene,ensure_ascii=False,indent=2),encoding='utf-8')
 environments=[dict(id='direct',name='室外直射（待校准）',direction=[.4,.8,.5],lightColor=[1.3,1.2,1.05],ambient=[.2,.25,.32],exposure=1,background=[.12,.16,.21,1]),dict(id='shade',name='室外遮阴（待校准）',direction=[-.4,.8,.5],lightColor=[.2,.25,.3],ambient=[.15,.22,.33],exposure=1.25,background=[.05,.08,.13,1]),dict(id='interior',name='室内局部灯（待校准）',direction=[.3,.4,1],lightColor=[.6,.35,.16],ambient=[.03,.04,.07],exposure=1.8,background=[.015,.02,.03,1])]
 (root/'environments.json').write_text(json.dumps(environments,ensure_ascii=False,indent=2),encoding='utf-8')
 (root/'request.json').write_text(json.dumps(dict(width=960,height=960,camera=dict(yaw=3.141592653589793,pitch=0,distance=3,target=[0,.85,0]),environment=environments[0],testLight=0),indent=2),encoding='utf-8')
 print(root/'scene.json')
mesh_index_key='meshIndex'
if __name__=='__main__':main()
