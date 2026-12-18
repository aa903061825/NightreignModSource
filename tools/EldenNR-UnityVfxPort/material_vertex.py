"""Camera-facing Stretch supplement over the inspected native object matrix ABI.

The original native vertex body is retained. The supplement is used only by
the actual non-skinned unit-quad contexts, and has a complete bytecode inverse.
"""
import re,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'EldenNR-ShaderAdapter'))
from build_burn_ir import intval
from combined_pass import signature,SYM
from unity_native_dxil import add_types_and_declarations,resource_shape
from vertex_material_varying import view_state
from unity_native_hlsl import scalar,vector

def sampled_euler_hlsl(rows):
    """The frozen source IR supplies the same piecewise-linear draw angles.

    Nearest-seed partitions identify the already authored finite particle
    population. No additional native stream, texture or RNG is introduced.
    """
    methods=[]
    for i,row in enumerate(rows):
        keys=row['samples'];body=[f'float3 sourceEuler{i}(float t){{',f'if(t<={scalar(keys[0][0])})return {vector(keys[0][1])};']
        for (ta,a),(tb,b) in zip(keys,keys[1:]):
            if tb<=ta:raise ValueError('Unordered frozen Euler sample times')
            body.append(f'if(t<{scalar(tb)})return lerp({vector(a)},{vector(b)},(t-{scalar(ta)})/{scalar(tb-ta)});')
        body += [f'return {vector(keys[-1][1])};','}'];methods.append('\n'.join(body))
    methods.append('float3 sourceEuler(float age,float seed){')
    for i in range(len(rows)-1):
        split=(rows[i]['seed']+rows[i+1]['seed'])/2
        methods.append(f'if(seed<{scalar(split)})return sourceEuler{i}(age);')
    methods += [f'return sourceEuler{len(rows)-1}(age);','}']
    return '\n'.join(methods)+'\n'

def renderer_hlsl(contract,rows,depth_offset):
    """Explicit camera-plane/freeform candidate over proved native inputs.

    Pixel math is unchanged. The public renderer semantics, original flags,
    frozen source angle samples and conventional geometric pivot are consumed;
    this does not claim the unavailable Unity C++ shear/order implementation.
    """
    mode=contract['kind']
    if mode not in ['MeshViewPivot','FreeformStretch','SelectedPreviewStretch']:raise ValueError('Unknown renderer candidate')
    if not rows:raise ValueError('Frozen source Euler curves are required')
    head='''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRObject:register(b5){float4 nrObject[6];};
cbuffer NRIndex:register(b10){int nrInstanceOffset;};
cbuffer NRScroll:register(b11){float4 nrScroll[4];};
ByteAddressBuffer nativeInstanceIndices:register(t25);
struct Input{float3 position:POSITION0;uint4 normal:NORMAL0;uint4 tangent:TANGENT0;uint2 bone:BLENDINDICES0;uint instance:SV_InstanceID;};
struct Result{float4 position:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float clip0:SV_ClipDistance0;float clip1:SV_ClipDistance1;};
float4 projectNative(float3 world){float4 p=float4(world-nrScene[3].xyz,1);return float4(dot(nrScene[24],p),dot(nrScene[25],p),dot(nrScene[26],p),dot(nrScene[27],p));}
float3 rotateSource(float3 p,float3 a){
float3 c=cos(a),s=sin(a);
p=float3(p.x*c.z-p.y*s.z,p.x*s.z+p.y*c.z,p.z);
p=float3(p.x,p.y*c.x-p.z*s.x,p.y*s.x+p.z*c.x);
return float3(p.x*c.y+p.z*s.y,p.y,-p.x*s.y+p.z*c.y);
}
'''
    body='''Result main(Input input){
uint instance=nativeInstanceIndices.Load((nrInstanceOffset+input.instance)*4),base=instance*13;
uint objectIndex=asuint(nrInstance[base+4].x)+input.bone.x;
float4 a=nrObject[objectIndex*3],b=nrObject[objectIndex*3+1],c=nrObject[objectIndex*3+2];
float3 center=float3(a.w,b.w,c.w),oldX=float3(a.x,b.x,c.x),oldY=float3(a.y,b.y,c.y),oldZ=float3(a.z,b.z,c.z);
float3 size=float3(length(oldX),length(oldY),length(oldZ));
float3 cameraX=normalize(float3(nrScene[20].x,nrScene[21].x,nrScene[22].x));
float3 cameraY=normalize(float3(nrScene[20].y,nrScene[21].y,nrScene[22].y));
float3 cameraZ=normalize(cross(cameraX,cameraY));
float age=saturate(nrScroll[0].w),seed=saturate(nrScroll[0].z);
float3 angle=sourceEuler(age,seed),world,normal,tangent;
float tangentSign=(float(input.tangent.w)-127)/127;
'''
    if mode=='MeshViewPivot':
        pivot=[contract['pivot'][k] for k in 'xyz']
        body+='float3 local=(input.position-'+vector(pivot)+')*size;\n'
        body+='''local=rotateSource(local,angle);
world=center+cameraX*local.x+cameraY*local.y+cameraZ*local.z;
float3 n=rotateSource(((float3(input.normal.xyz)-127)/127)/max(size,1e-8),angle);
normal=normalize(cameraX*n.x+cameraY*n.y+cameraZ*n.z);
float3 t=rotateSource(((float3(input.tangent.xyz)-127)/127)*size,angle);
tangent=normalize(cameraX*t.x+cameraY*t.y+cameraZ*t.z);
'''
    elif mode=='SelectedPreviewStretch':
        # Actual selected Viewer stretchMatrix producer: compose(q,size), not
        # an anisotropic shear after particle rotation. Its freeform/false
        # branch retains the camera quaternion; its true branch uses full 3D
        # velocity and cross(axis,view). This is the preview's explicit math,
        # not an inference about the original unavailable Unity CPP renderer.
        if not contract['freeform'] or contract['pivot']!={'x':0,'y':0,'z':0}:
            raise ValueError('Selected fire requires actual freeform and zero pivot')
        sign=contract['signedLengthSign']
        if sign not in [-1,1]:raise ValueError('Selected fire length sign differs')
        body+='float signedLength=size.y*'+scalar(sign)+';\n'
        body+='float3 local=input.position*float3(size.x,signedLength,size.z);\nfloat3 q=rotateSource(local,angle);\n'
        if contract['rotateWithDirection']:
            body+='''float3 axis=normalize(oldY)*'''+scalar(sign)+''';
float3 view=normalize(nrScene[71].xyz-center);
float3 right=cross(axis,view);
right=dot(right,right)>1e-10?normalize(right):float3(1,0,0);
normal=normalize(cross(right,axis));tangent=right;tangentSign=1;
world=center+right*q.x+axis*q.y+normal*q.z;
'''
        else:
            body+='''world=center+cameraX*q.x+cameraY*q.y+cameraZ*q.z;
normal=cameraZ;tangent=cameraX;tangentSign=1;
'''
    else:
        if not contract['freeform']:raise ValueError('Legacy Stretch must reuse the passing original supplement')
        body+='''// Project the signed long axis into the native camera plane. Keep its
// full length at head-on views instead of allowing a zero-area quad.
float2 long2=float2(dot(oldY,cameraX),dot(oldY,cameraY));
float2 direction=dot(long2,long2)>1e-12 ? normalize(long2) : float2(0,1);
'''
        sign=contract['signedLengthSign']
        if sign not in [-1,1]:raise ValueError('This source requires a fixed observed Stretch length sign')
        body=body.replace('normalize(long2) : float2(0,1);','normalize(long2) : float2(0,'+scalar(sign)+');')
        body+='direction*='+scalar(sign)+';\nfloat signedLength=size.y*'+scalar(sign)+';\n'
        body+='''float2 right2=float2(direction.y,-direction.x);
float3 right=cameraX*right2.x+cameraY*right2.y;
float3 along=cameraX*direction.x+cameraY*direction.y;
float3 q=rotateSource(input.position,angle);
'''
        if contract['rotateWithDirection']:
            body+='''// Particle rotation is relative to the velocity-aligned draw basis.
world=center+right*(size.x*q.x)+along*(signedLength*q.y)+cameraZ*(size.x*q.z);
'''
        else:
            body+='''// Independent source rotation is relative to the camera plane;
// anisotropic stretching retains the separate velocity direction.
float across=dot(q.xy,right2),parallel=dot(q.xy,direction);
world=center+right*(size.x*across)+along*(signedLength*parallel)+cameraZ*(size.x*q.z);
'''
        body+='''normal=cameraZ;tangent=right;tangentSign=1;
'''
    body+='''float4 clip=projectNative(world);
Result result;result.position=clip;result.clip=clip;
result.normal=float4(normal,instance);result.tangent=float4(tangent,tangentSign);
result.clip0=dot(clip,nrScene[4]);result.clip1=dot(clip,nrInstance[base+3]);
'''
    if depth_offset:
        body+='''float depthOffset='''+scalar(depth_offset)+''';
float eye=-nrScene[2].z/(nrScene[2].x-clip.z/clip.w);
float shifted=eye+depthOffset;
float perspective=nrScene[2].x+nrScene[2].z/shifted;
float ortho=(nrScene[0].x-shifted)/nrScene[0].z;
result.position.z=clip.w*(asuint(nrScene[88].x)!=0u?perspective:ortho);
'''
    body+='return result;\n}\n'
    return head+sampled_euler_hlsl(rows)+body

def stretch_hlsl(depth_offset):
    return '''cbuffer NRScene:register(b8){float4 nrScene[131];};
cbuffer NRInstance:register(b4){float4 nrInstance[26];};
cbuffer NRObject:register(b5){float4 nrObject[6];};
cbuffer NRIndex:register(b10){int nrInstanceOffset;};
ByteAddressBuffer nativeInstanceIndices:register(t25);
struct Input{float3 position:POSITION0;uint2 bone:BLENDINDICES0;uint instance:SV_InstanceID;};
struct Result{float4 position:SV_Position;float4 clip:POSITION1;float4 normal:NORMAL0;float4 tangent:TANGENT0;float clip0:SV_ClipDistance0;float clip1:SV_ClipDistance1;};
float4 projectNative(float3 world){float4 p=float4(world-nrScene[3].xyz,1);return float4(dot(nrScene[24],p),dot(nrScene[25],p),dot(nrScene[26],p),dot(nrScene[27],p));}
float3 worldNative(float4 clip){float4 p=float4(dot(nrScene[8],clip),dot(nrScene[9],clip),dot(nrScene[10],clip),dot(nrScene[11],clip));return p.xyz/p.w;}
Result main(Input input){
uint instance=nativeInstanceIndices.Load((nrInstanceOffset+input.instance)*4),base=instance*13;
uint objectIndex=asuint(nrInstance[base+4].x)+input.bone.x;
float4 a=nrObject[objectIndex*3],b=nrObject[objectIndex*3+1],c=nrObject[objectIndex*3+2];
float3 center=float3(a.w,b.w,c.w),longAxis=float3(a.y,b.y,c.y),oldRight=float3(a.x,b.x,c.x);
float3 view=nrScene[71].xyz-worldNative(projectNative(center));
if(asuint(nrScene[88].x)==0u)view=-float3(nrScene[20].z,nrScene[21].z,nrScene[22].z);
float3 right=cross(view,longAxis);
// View parallel to longAxis is degenerate in the source camera plane too.
// Keep the native horizontal axis as an explicit finite fallback.
right=dot(right,right)>1e-12 ? normalize(right) : normalize(oldRight);
float width=length(oldRight);
float3 world=center+right*(width*input.position.x)+longAxis*input.position.y;
float4 clip=projectNative(world);
float3 normal=normalize(cross(right,longAxis));
Result result;result.position=clip;result.clip=clip;
result.normal=float4(normal,instance);result.tangent=float4(right,1);
result.clip0=dot(clip,nrScene[4]);result.clip1=dot(clip,nrInstance[base+3]);
''' + ('' if depth_offset==0 else '''float depthOffset='''+scalar(depth_offset)+''';
float eye=-nrScene[2].z/(nrScene[2].x-clip.z/clip.w);
float shifted=eye+depthOffset;
float perspective=nrScene[2].x+nrScene[2].z/shifted;
float ortho=(nrScene[0].x-shifted)/nrScene[0].z;
result.position.z=clip.w*(asuint(nrScene[88].x)!=0u?perspective:ortho);
''')+'''return result;
}
'''

def append_vertex(target,helper,description=None):
    before=target.body();hb=helper.body()
    if before.count('ret void')!=1 or hb.count('ret void')!=1:raise ValueError('One native and helper vertex exit required')
    add_types_and_declarations(target,helper);ts=signature(target,'input');hs=signature(helper,'input');to=signature(target,'output');ho=signature(helper,'output');inputs={};outputs={}
    for key,a in hs.items():
        if key not in ts or [a[i] for i in [2,3,6,7]]!=[ts[key][i] for i in [2,3,6,7]]:raise ValueError('Stretch input differs '+str(key))
        inputs[intval(a[0])]=intval(ts[key][0])
    for key,a in ho.items():
        if key not in to and key[0]=='!"SV_ClipDistance"':
            # The actual native @[cl] variant intentionally omits these SGVs.
            outputs[intval(a[0])]=None
            continue
        if key not in to or [a[i] for i in [2,3,6,7]]!=[to[key][i] for i in [2,3,6,7]]:raise ValueError('Stretch output differs '+str(key))
        outputs[intval(a[0])]=intval(to[key][0])
    tr=target.items(target.resource_root());hr=helper.items(helper.resource_root());resources={}
    for cls in range(4):
        known={tuple(intval(a[i]) for i in [3,4,5]):a for ref in target.items(tr[cls]) if tr[cls]!='null' for a in [target.items(ref)]} if tr[cls]!='null' else {}
        for ref in helper.items(hr[cls]) if hr[cls]!='null' else []:
            a=helper.items(ref);key=tuple(intval(a[i]) for i in [3,4,5]);native=known.get(key)
            if native is None:raise ValueError('Stretch requires an unbound native resource '+str(key))
            if cls==2:
                if intval(a[6])>intval(native[6]):raise ValueError('Stretch extends a native cbuffer')
            elif resource_shape(helper,a[6:])!=resource_shape(target,native[6:]):raise ValueError('Stretch descriptor differs')
            resources[cls,intval(a[0])]=intval(native[0])
    hb=re.sub(r'@dx.op.createHandle\(i32 57, i8 ([0-3]), i32 (\d+), i32 ([^,]+), i1 (false|true)\)',lambda m:f'@dx.op.createHandle(i32 57, i8 {m[1]}, i32 {resources[int(m[1]),int(m[2])]}, i32 {m[3]}, i1 {m[4]})',hb)
    hb=re.sub(r'(@dx.op.loadInput\.\w+\(i32 4, i32 )(\d+)',lambda m:m[1]+str(inputs[int(m[2])]),hb)
    hb='\n'.join(line for line in hb.splitlines() if not (match:=re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+)',line)) or outputs[int(match[1])] is not None)+'\n'
    hb=re.sub(r'(@dx.op.storeOutput.f32\(i32 5, i32 )(\d+)',lambda m:m[1]+str(outputs[int(m[2])]),hb)
    code='\n'.join(hb.splitlines()[1:-1])+'\n';code=re.sub(r'!\d+',lambda m:target.imp(helper,m[0]),code)
    types=set(re.findall(r'^(%[^=\n]+?) = type ',helper.prefix,re.M))
    code=re.sub(SYM,lambda m:m[0] if m[0] in types else '%xy_stretch_entry' if m[0]=='%0' else '%xy_stretch_'+m[0][1:],code)
    code=re.sub(r'^; <label>:(\d+)',lambda m:'xy_stretch_'+m[1]+':',code,flags=re.M)
    insertion='  br label %xy_stretch_entry\n\nxy_stretch_entry:\n'+code
    target.prefix=target.prefix.replace(before,before.replace('  ret void',insertion))
    if target.body().replace(insertion,'  ret void')!=before:raise ValueError('Stretch native-body inverse differs')
    vr,ni,no,masks=view_state(target);words=(no+31)//32;bits=0
    for key in ho:
        if key not in to:continue
        a=to[key]
        for lane in range(intval(a[7])):bits|=1<<(intval(a[8])*4+intval(a[9])+lane)
    for key in hs:
        a=ts[key]
        for lane in range(intval(a[7])):
            at=intval(a[8])*4+intval(a[9])+lane
            for word in range(words):masks[at][word]|=(bits>>(32*word))&0xffffffff
    vals=[ni,no]+[v for row in masks for v in row];target.md[vr]='!{['+str(len(vals))+' x i32] ['+', '.join('i32 '+str(v) for v in vals)+']}'
    target.md[target.items('!dx.valver')[0]]=helper.md[helper.items('!dx.valver')[0]]
    proof=dict(insertedCode=insertion,nativeBody=before,objectMatrixRegister=5,objectMatrixAddress='3*(cbInstanceData[instance*13+4].x+BLENDINDICES0.x)',instanceIndexSource='native t25, b10, SV_InstanceID',longAxis='Actual worldY object-matrix column',width='Actual worldX object-matrix column length',camera='Native inverse-view-projection and SC_RenderCameraPos; orthographic inverse-view axis',degenerateViewFallback='native worldX axis',scope='Non-skinned source unitQuad with local Z=0; RichModel orientation2 CPU packing remains gameplay pending')
    if description:
        if any(k in description for k in ['insertedCode','nativeBody']):raise ValueError('Renderer description cannot replace inverse evidence')
        proof.update(description)
    return proof
