"""Append a reviewed material helper to a native pass and transport COLOR0.

All native skinning/cloth, clip, depth, effect and motion code is retained.
The helper overwrites RGB at the native exit; unknown signatures/resources
fail. Container validation and compiled inverse checks are performed by the
separate build entry before packaging.
"""
from __future__ import annotations
import math,re,struct
from build_burn_ir import Module,intval
from combined_pass import signature,SYM
from vertex_material_varying import view_state
from face_lighting_normal import verify_vector

def color_transport(m):
    before=m.body();inp,out=m.signature();isig=signature(m,'input');osig=signature(m,'output')
    color=('!"COLOR"',(0,))
    if color in isig or color in osig:raise ValueError('Native carrier already supplies COLOR0')
    if before.count('ret void')!=1:raise ValueError('Only one native vertex exit is reviewed')
    inrow=max(intval(a[8])+intval(a[6]) for a in isig.values());outrow=12
    if inrow>=32 or any(intval(a[8])<=outrow<intval(a[8])+intval(a[6]) for a in osig.values()):raise ValueError('Color signature slot occupied')
    indices=m.add(['i32 0']);mask=m.add(['i32 3','i32 15'])
    ii=len(isig);oi=len(osig)
    ir=m.add([f'i32 {ii}','!"COLOR"','i8 9','i8 0',indices,'i8 0','i32 1','i8 4',f'i32 {inrow}','i8 0',mask])
    or_=m.add([f'i32 {oi}','!"COLOR"','i8 9','i8 0',indices,'i8 2','i32 1','i8 4',f'i32 {outrow}','i8 0',mask])
    m.set(inp,m.items(inp)+[ir]);m.set(out,m.items(out)+[or_])
    code=''
    for c in range(4):code+=f'  %xy_color_{c} = call float @dx.op.loadInput.f32(i32 4, i32 {ii}, i32 0, i8 {c}, i32 undef)\n  call void @dx.op.storeOutput.f32(i32 5, i32 {oi}, i32 0, i8 {c}, float %xy_color_{c})\n'
    original=m.body();m.prefix=m.prefix.replace(original,original.replace('  ret void',code+'  ret void'))
    ref,ni,no,masks=view_state(m);nni=max(ni,inrow*4+4);nno=max(no,outrow*4+4);words=(nno+31)//32
    for row in masks:row.extend([0]*(words-len(row)))
    masks.extend([[0]*words for _ in range(nni-ni)])
    for c in range(4):masks[inrow*4+c][(outrow*4+c)//32]|=1<<((outrow*4+c)%32)
    vals=[nni,nno]+[v for row in masks for v in row];m.md[ref]='!{['+str(len(vals))+' x i32] ['+', '.join('i32 '+str(v) for v in vals)+']}'
    if m.body().replace(code,'')!=before:raise ValueError('Native vertex body inverse changed')
    return dict(operation='COLOR0_PASS_THROUGH',inputId=ii,inputRow=inrow,outputId=oi,outputRow=outrow,code=code,nativeBody=before)

def add_types_and_declarations(target,helper):
    types=dict(re.findall(r'^(%[^=\n]+?) = type (.+)$',target.prefix,re.M));renames={};extra=[]
    for name,value in re.findall(r'^(%[^=\n]+?) = type (.+)$',helper.prefix,re.M):
        if name in types and types[name]!=value:raise ValueError('Conflicting helper value type '+name)
        if name not in types:extra.append(name+' = type '+value);types[name]=value
    target.prefix+='\n'+'\n'.join(extra)+'\n'
    attrs={m[1]:m[2] for m in re.finditer(r'^attributes #(\d+) = (.+)$',target.prefix,re.M)}
    ha={m[1]:m[2] for m in re.finditer(r'^attributes #(\d+) = (.+)$',helper.prefix,re.M)}
    for line in re.findall(r'^declare .+$',helper.prefix,re.M):
        fn=re.search(r'@([\w.]+)\(',line)
        if not fn:raise ValueError('Unreviewed helper declaration')
        existing=re.findall(r'^declare .+@'+re.escape(fn[1])+r'\([^\n]*$',target.prefix,re.M)
        if existing:
            if re.sub(r' #\d+','',existing[0])!=re.sub(r' #\d+','',line):raise ValueError('Conflicting operation signature '+fn[1])
            continue
        for ident in set(re.findall(r'#(\d+)',line)):
            a=ha[ident];matched=next((k for k,v in attrs.items() if v==a),None)
            if matched is None:matched=str(max(map(int,attrs),default=-1)+1);attrs[matched]=a;target.prefix+='\nattributes #'+matched+' = '+a+'\n'
            line=re.sub(r'#'+ident+r'(?!\d)',lambda _:'#'+matched,line)
        target.prefix+='\n'+line+'\n'
    if re.search(r'^define (?!void @'+helper.entry_name()+r'\()',helper.prefix,re.M):raise ValueError('Helper functions were not fully inlined')
    if re.search(r'^@[^\n]+ = (?:internal|private)',helper.prefix,re.M):raise ValueError('Unreviewed compiled helper global storage')

def verify_native_normal_encoding(body,stores):
    defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^  (%\w+) = (.+)$',body,re.M)}
    normals=[];inverses=[]
    def match(atom,pattern):
        m=re.fullmatch(pattern,defs.get(atom,''))
        if not m:raise ValueError('Native target0 is not the reviewed encoded normal graph')
        return m
    def operands(atom):return match(atom,r'fmul(?: fast)? float (\S+), (\S+)').groups()
    for lane,value in stores[-3:]:
        pair=match(value,r'fadd(?: fast)? float (\S+), (\S+)').groups()
        if '0x3FE0040100000000' not in pair:raise ValueError('Native normal encoding bias differs')
        product=pair[0] if pair[1]=='0x3FE0040100000000' else pair[1]
        a,b=operands(product)
        scale=next((x for x in (a,b) if '5.000000e-01' in defs.get(x,'')),None)
        if scale is None:raise ValueError('Native normal half scale missing')
        scaled=operands(scale)
        if '5.000000e-01' not in scaled:raise ValueError('Native normal half scale differs')
        normals.append(scaled[0] if scaled[1]=='5.000000e-01' else scaled[1])
        inverses.append(b if a==scale else a)
    if len(set(inverses))!=1:raise ValueError('Native normal length normalization differs')
    dot=match(inverses[0],r'call float @dx.op.unary.f32\(i32 25, float (%\w+)\)')[1]
    graph=match(dot,r'call float @dx.op.dot3.f32\(i32 55, (.+)\)')[1]
    if graph.split(', ')!=['float '+x for x in normals+normals]:raise ValueError('Native encoded normal dot graph differs')
    return dict(target=0,rawNormalRgb=normals,normalization=inverses[0],scale=0.5,biasBits='0x3FE0040100000000')

_verify_original_normal_encoding=verify_native_normal_encoding
def verify_native_normal_encoding(body,stores):
    try:return _verify_original_normal_encoding(body,stores)
    except ValueError as original:
        # PhantomLite normalizes first, then multiplies by one half. Validate
        # the complete rsqrt(dot(n,n)) graph, not just the output signatures.
        defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^  (%\w+) = (.+)$',body,re.M)}
        raw=[];inv=[]
        def pair(atom,op):
            m=re.fullmatch(op+r'(?: fast)? float (\S+), (\S+)',defs.get(atom,''))
            if not m:raise original
            return m.groups()
        for lane,value in stores[-3:]:
            p=pair(value,'fadd');bias='0x3FE0040100000000'
            if bias not in p:raise original
            mul=pair(p[0] if p[1]==bias else p[1],'fmul')
            if '5.000000e-01' not in mul:raise original
            norm=mul[0] if mul[1]=='5.000000e-01' else mul[1]
            ab=pair(norm,'fmul');iv=next((x for x in ab if re.fullmatch(r'call float @dx.op.unary.f32\(i32 25, float %\w+\)',defs.get(x,''))),None)
            if iv is None:raise original
            inv.append(iv);raw.append(ab[0] if ab[1]==iv else ab[1])
        if len(set(inv))!=1:raise original
        dot=re.fullmatch(r'call float @dx.op.unary.f32\(i32 25, float (%\w+)\)',defs[inv[0]])[1]
        graph=re.fullmatch(r'call float @dx.op.dot3.f32\(i32 55, (.+)\)',defs.get(dot,''))
        if graph is None or graph[1].split(', ')!=['float '+x for x in raw+raw]:raise original
        return dict(target=0,rawNormalRgb=raw,normalization=inv[0],scale=0.5,biasBits=bias,arithmeticOrder='native-phantom-normalize-then-half')

def ambient_fill_strength(value):
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or not 0<value<=0.25:
        raise ValueError('Ambient fill strength must be finite and in (0, 0.25]')
    # LLVM's hexadecimal float syntax contains the exact f32 value as f64 bits.
    number=struct.unpack('<f',struct.pack('<f',value))[0]
    if number<=0:raise ValueError('Ambient fill strength underflows f32')
    return number,'0x'+struct.pack('>d',number).hex().upper()

def ambient_fill_color_reference(value):
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or not .5<=value<=1:
        raise ValueError('Ambient fill color reference must be finite and in [0.5, 1]')
    number=struct.unpack('<f',struct.pack('<f',value))[0]
    # Retain the original default IR and cache identity exactly.
    return number,'1.000000e+00' if number==1 else '0x'+struct.pack('>d',number).hex().upper()

def source_shaded_weight(value):
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or not 0<value<1:
        raise ValueError('Source shaded weight must be finite and in (0, 1)')
    number=struct.unpack('<f',struct.pack('<f',value))[0]
    if not 0<number<1:raise ValueError('Source shaded weight rounds outside (0, 1)')
    diffuse=struct.unpack('<f',struct.pack('<f',1-number))[0]
    literal=lambda x:'0x'+struct.pack('>d',x).hex().upper()
    return number,literal(number),diffuse,literal(diffuse)

def native_diffuse_weight(value):
    # Zero is an explicit unlit material carrier for the bounded-floor route.
    # Its source color/exposure limiter stays active; other policies reject
    # reduced surface weights in gbuffer_route/profile_lighting_weights.
    if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value) or not 0<=value<=1:
        raise ValueError('Native diffuse weight must be finite and in [0, 1]')
    number=struct.unpack('<f',struct.pack('<f',value))[0]
    if not 0<=number<=1 or (value>0 and number==0):
        raise ValueError('Native diffuse weight underflows f32 or rounds outside [0, 1]')
    if number==0:return 0.0,'0.000000e+00'
    return number,'1.000000e+00' if number==1 else '0x'+struct.pack('>d',number).hex().upper()

def hybrid_header(resource_id,weight):
    _,literal,_,_=source_shaded_weight(weight)
    return ambient_fill_header(resource_id,literal).replace('%xy_fill_','%xy_mix_')

def hybrid_color(source,weight,native_diffuse_output):
    _,_,_,diffuse=source_shaded_weight(weight)
    code=ambient_fill_color(source).replace('%xy_fill_','%xy_mix_')
    for c in range(3):
        code+=f'  %xy_mix_diffuse{c} = fmul float %xy_mix_unit{c}, {diffuse}\n'
        code+=f'  call void @dx.op.storeOutput.f32(i32 5, i32 {native_diffuse_output}, i32 0, i8 {c}, float %xy_mix_diffuse{c})\n'
    return code

def surface_floor_header(resource_id,weight):
    return hybrid_header(resource_id,weight).replace('%xy_mix_','%xy_floor_')

def source_radiance_transfer(value):
    if value is None:return None
    if not isinstance(value,dict) or set(value)!={'gain','peakCap'}:
        raise ValueError('Explicit source radiance gain and peak cap required')
    result={}
    for key,limits in [('gain',(.5,4)),('peakCap',(1,4))]:
        v=value[key]
        if isinstance(v,bool) or not isinstance(v,(int,float)) or not math.isfinite(v) or not limits[0]<=v<=limits[1]:
            raise ValueError('Source radiance '+key+' outside reviewed range')
        result[key]=struct.unpack('<f',struct.pack('<f',v))[0]
    return result

def radiance_floor_color(source,transfer):
    """Preserve source chromaticity and HDR distinctions below an explicit cap."""
    controls=source_radiance_transfer(transfer)
    if len(source)!=3:raise ValueError('Source radiance requires three RGB channels')
    literal=lambda x:'0x'+struct.pack('>d',x).hex().upper()
    gain=literal(controls['gain']);cap=literal(controls['peakCap'])
    code=''
    for c in range(3):
        code+=f'  %xy_floor_positive{c} = call float @dx.op.binary.f32(i32 35, float {source[c]}, float 0.000000e+00)\n'
        code+=f'  %xy_floor_gained{c} = fmul float %xy_floor_positive{c}, {gain}\n'
    code+=f'''  %xy_floor_peak01 = call float @dx.op.binary.f32(i32 35, float %xy_floor_gained0, float %xy_floor_gained1)
  %xy_floor_peak012 = call float @dx.op.binary.f32(i32 35, float %xy_floor_peak01, float %xy_floor_gained2)
  %xy_floor_peak_ratio = fdiv float %xy_floor_peak012, {cap}
  %xy_floor_denominator = call float @dx.op.binary.f32(i32 35, float %xy_floor_peak_ratio, float 1.000000e+00)
'''
    for c in range(3):
        code+=f'  %xy_floor_unit{c} = fdiv float %xy_floor_gained{c}, %xy_floor_denominator\n  %xy_floor_rgb{c} = fmul float %xy_floor_unit{c}, %xy_floor_scale\n'
    return code

def surface_floor_color(source,weight,native_diffuse_output,surface_weight=1,radiance_transfer=None):
    # The bounded source floor is independent of deferred surface lighting.
    # The default retains unit albedo; an explicit surface weight only scales
    # native diffuse, without changing source colors or the floor calculation.
    source_shaded_weight(weight)
    _,surface_literal=native_diffuse_weight(surface_weight)
    code=radiance_floor_color(source,radiance_transfer) if radiance_transfer is not None else ambient_fill_color(source).replace('%xy_fill_','%xy_floor_')
    for c in range(3):
        code+=f'  %xy_floor_diffuse{c} = fmul float %xy_floor_unit{c}, {surface_literal}\n'
        code+=f'  call void @dx.op.storeOutput.f32(i32 5, i32 {native_diffuse_output}, i32 0, i8 {c}, float %xy_floor_diffuse{c})\n'
    return code

def canonical_float_literals(line):
    def value(m):
        raw=m[0]
        number=struct.unpack('>d',bytes.fromhex(raw[2:]))[0] if raw.startswith('0x') else float(raw)
        return '0x'+struct.pack('>d',number).hex().upper()
    return re.sub(r'0x[0-9A-Fa-f]{16}|[+-]?\d+\.\d+e[+-]\d+',value,line)

def verify_appended_pixel_instructions(body,proof):
    """Match compiled helper arithmetic/control flow to the prepared graft."""
    marker='  br label %xy_helper_entry'
    if body.count(marker)!=1:raise ValueError('Compiled helper entry differs')
    def statements(s):
        return [canonical_float_literals(x.split(';',1)[0].strip()) for x in s.splitlines() if x.split(';',1)[0].strip()]
    actual=statements(body[body.index(marker):])
    if not actual or actual[-1]!='}':raise ValueError('Compiled helper function ending differs')
    if actual[:-1]!=statements(proof['insertedCode']):raise ValueError('Compiled helper instructions differ from prepared graft')
    return True

def resource_shape(module, fields):
    """Compare descriptor contents across modules, never metadata ID spelling."""
    def expand(value):
        return tuple(expand(x) for x in module.items(value)) if re.fullmatch(r'!\d+',value) else value
    return tuple(expand(x) for x in fields)

def ambient_fill_header(resource_id,strength):
    return f'''  %xy_fill_scene = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 {resource_id}, i32 8, i1 false)
  %xy_fill_cb = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %xy_fill_scene, i32 72)
  %xy_fill_invscene = extractvalue %dx.types.CBufRet.f32 %xy_fill_cb, 1
  %xy_fill_pre = extractvalue %dx.types.CBufRet.f32 %xy_fill_cb, 2
  %xy_fill_invscene_positive = call float @dx.op.binary.f32(i32 35, float %xy_fill_invscene, float 0.000000e+00)
  %xy_fill_pre_positive = call float @dx.op.binary.f32(i32 35, float %xy_fill_pre, float 0.000000e+00)
  %xy_fill_ratio = fmul float %xy_fill_pre_positive, %xy_fill_invscene_positive
  %xy_fill_ratio_capped = call float @dx.op.binary.f32(i32 36, float %xy_fill_ratio, float 1.000000e+00)
  %xy_fill_scale = fmul float %xy_fill_ratio_capped, {strength}
'''

def ambient_fill_color(source,color_reference=1):
    if len(source)!=3:raise ValueError('Ambient fill requires three source RGB channels')
    _,reference_literal=ambient_fill_color_reference(color_reference)
    code=''.join(f'  %xy_fill_positive{c} = call float @dx.op.binary.f32(i32 35, float {source[c]}, float 0.000000e+00)\n' for c in range(3))
    code+=f'''  %xy_fill_peak01 = call float @dx.op.binary.f32(i32 35, float %xy_fill_positive0, float %xy_fill_positive1)
  %xy_fill_peak012 = call float @dx.op.binary.f32(i32 35, float %xy_fill_peak01, float %xy_fill_positive2)
  %xy_fill_denominator = call float @dx.op.binary.f32(i32 35, float %xy_fill_peak012, float {reference_literal})
'''
    for c in range(3):
        code+=f'  %xy_fill_unit{c} = fdiv float %xy_fill_positive{c}, %xy_fill_denominator\n  %xy_fill_rgb{c} = fmul float %xy_fill_unit{c}, %xy_fill_scale\n'
    return code

def material_response(value):
    if value=='legacy-full-metallic':return [1,0,0]
    if value=='dielectric-source-gloss':return [0,0,0]
    if value=='native-preserved':return None
    raise ValueError('Unknown explicit G-buffer material response')

def portrait_fill_route(source,lane):
    return f'''  %xy_portrait_scaled{lane} = fmul float {source}, %xy_floor_ratio_capped
  %xy_portrait_rgb{lane} = fadd float %xy_floor_rgb{lane}, %xy_portrait_scaled{lane}
'''

def face_normal_encoding(source,lane,output):
    return f'''  %xy_face_half{lane} = fmul float {source}, 5.000000e-01
  %xy_face_encoded{lane} = fadd float %xy_face_half{lane}, 0x3FE0040100000000
  call void @dx.op.storeOutput.f32(i32 5, i32 {output}, i32 0, i8 {lane}, float %xy_face_encoded{lane})
'''

def verify_face_normal_encoding(body,proof,stores):
    if proof.get('revision')!='face-vertical-relaxation-v1' or len(proof.get('helperNormalRgb',[]))!=3:raise ValueError('Unknown authored face normal route')
    plain='\n'.join(x.split(';',1)[0].rstrip() for x in body.splitlines())
    expected=[]
    for lane,source in enumerate(proof['helperNormalRgb']):
        if not re.fullmatch(r'%xy_h_\w+',source):raise ValueError('Face normal must come from compiled helper SSA')
        instructions=face_normal_encoding(source,lane,proof['nativeNormalOutput'])
        for line in instructions.splitlines():
            if plain.splitlines().count(line)!=1:raise ValueError('Compiled face normal encoding differs')
        if stores.get((proof['nativeNormalOutput'],lane))!=f'%xy_face_encoded{lane}':raise ValueError('Compiled face normal target differs')
        expected.extend(re.findall(r'^  (%xy_face_\w+) =',instructions,re.M))
    if sorted(re.findall(r'^  (%xy_face_\w+) =',plain,re.M))!=sorted(expected):raise ValueError('Unexpected face normal instruction')
    verify_vector(body,proof['helperNormalRgb'],proof['verticalRelaxation'])

def gbuffer_route(target,native_out,policy,fill_strength=None,fill_color_reference=1,shaded_weight=None,surface_response='legacy-full-metallic',surface_weight=1,radiance_transfer=None):
    surface_weight,surface_literal=native_diffuse_weight(surface_weight)
    if surface_weight!=1 and policy!='source-bounded-floor':raise ValueError('Native diffuse weight requires the bounded floor route')
    radiance_transfer=source_radiance_transfer(radiance_transfer)
    if radiance_transfer is not None and (policy!='source-bounded-floor' or surface_weight*radiance_transfer['peakCap']>1):
        raise ValueError('Source radiance requires bounded floor and representable native albedo')
    if not {0,1,2,4}.issubset(native_out):raise ValueError('Source G-buffer routing requires normal, material, albedo and emission targets')
    normal_stores=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(native_out[0])+r', i32 0, i8 ([012]), float ([^)]+)\)',target.body())
    if [int(x[0]) for x in normal_stores[-3:]]!=[0,1,2] or normal_stores[:-3] not in [[],[('0','0.000000e+00'),('1','0.000000e+00'),('2','0.000000e+00')]]:raise ValueError('Native encoded normal stores differ')
    proof=dict(policy=policy,revision='nr-normal0-albedo2-v2',sourceRgb=[],emissionRgb=[],nativeOutputs=native_out,normalTarget=0,diffuseTarget=2,specularTarget=1,emissionTarget=4,nativeNormalRgbStores=normal_stores,diffuseRgb=0,specularRgb=material_response(surface_response))
    if surface_response!='legacy-full-metallic':proof['materialResponseRevision']=surface_response+'-v1'
    if surface_response=='native-preserved':
        proof['nativeMaterialRgbStores']=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(native_out[1])+r', i32 0, i8 ([012]), float ([^)]+)\)',target.body())
        if [int(x[0]) for x in proof['nativeMaterialRgbStores'][-3:]]!=[0,1,2]:raise ValueError('Native material stores differ')
    proof['nativeNormalEncoding']=verify_native_normal_encoding(target.body(),normal_stores)
    if policy=='source-diffuse-gbuffer':return '',proof
    if policy not in ['source-shaded-emission','source-diffuse-ambient-fill','source-bounded-hybrid','source-bounded-floor']:raise ValueError('Unknown G-buffer RGB routing policy')
    _,cb=target.cb(8)
    if cb is None or cb[2]!='!"cbSceneParam"' or intval(cb[3])!=0 or intval(cb[5])!=1:raise ValueError('Native scene exposure binding differs')
    if not any(re.fullmatch(r'!\{i32 6, !"SC_PreExposure", i32 3, i32 1160, i32 7, i32 9(?:, i32 9, i1 true)?\}',v) for v in target.md.values()):raise ValueError('Native pre-exposure field differs')
    if policy in ['source-diffuse-ambient-fill','source-bounded-hybrid','source-bounded-floor']:
        if not any(re.fullmatch(r'!\{i32 6, !"SC_InvSceneExposure", i32 3, i32 1156, i32 7, i32 9(?:, i32 9, i1 true)?\}',v) for v in target.md.values()):raise ValueError('Native inverse scene exposure field differs')
        if '%xy_fill_' in target.body():raise ValueError('Ambient fill SSA namespace occupied')
        if not re.search(r'^declare float @dx.op.binary.f32\(i32, float, float\)',target.prefix,re.M):
            if '@dx.op.binary.f32' in target.prefix:raise ValueError('Native min/max operation declaration differs')
            # Constant source outline programs can fold all their resources and
            # min/max operations away. The bounded native route still needs the
            # typed intrinsic; declare it explicitly rather than inventing a
            # sampled helper resource to keep it alive.
            target.prefix='declare float @dx.op.binary.f32(i32, float, float)\n\n'+target.prefix
        if policy in ['source-bounded-hybrid','source-bounded-floor']:
            floor=policy=='source-bounded-floor'
            prefix='%xy_floor_' if floor else '%xy_mix_'
            if fill_strength is not None or fill_color_reference!=1 or prefix in target.body():raise ValueError('Bounded source route has an incompatible fill or occupied namespace')
            weight,literal,diffuse,diffuse_literal=source_shaded_weight(shaded_weight)
            if floor:diffuse,diffuse_literal=surface_weight,surface_literal
            proof.update(sceneResourceId=intval(cb[0]),sceneRegister=8,hybridRevision='bounded-source-floor-v1' if floor else 'bounded-source-hybrid-v1',sourceShadedWeight=weight,sourceShadedWeightLiteral=literal,nativeDiffuseWeight=diffuse,nativeDiffuseWeightLiteral=diffuse_literal,exposureFields=[dict(field='SC_InvSceneExposure',byteOffset=1156,vectorIndex=72,lane=1),dict(field='SC_PreExposure',byteOffset=1160,vectorIndex=72,lane=2)],emissionUnitPeakCap=weight,diffuseRgb='bounded-source-full-surface' if floor else 'bounded-source-weighted')
            if floor and surface_weight!=1:proof.update(nativeDiffuseWeightRevision='independent-native-diffuse-v1',diffuseRgb='bounded-source-scaled-surface')
            if radiance_transfer is not None:
                proof.update(sourceRadianceTransfer=dict(revision='bounded-source-radiance-v1',controls=radiance_transfer,
                    sourceOutputRgbUnchanged=True,chromaticityPreserved=True),emissionUnitPeakCap=weight*radiance_transfer['peakCap'])
            return (surface_floor_header if floor else hybrid_header)(intval(cb[0]),weight),proof
        strength,literal=ambient_fill_strength(fill_strength)
        reference,reference_literal=ambient_fill_color_reference(fill_color_reference)
        revision='bounded-exposure-fill-v1' if reference==1 else 'bounded-exposure-fill-v2'
        proof.update(sceneResourceId=intval(cb[0]),sceneRegister=8,ambientFillRevision=revision,ambientFillStrength=strength,ambientFillStrengthLiteral=literal,exposureFields=[dict(field='SC_InvSceneExposure',byteOffset=1156,vectorIndex=72,lane=1),dict(field='SC_PreExposure',byteOffset=1160,vectorIndex=72,lane=2)],emissionUnitPeakCap=strength,diffuseRgb='source-unchanged')
        if reference!=1:proof.update(ambientFillColorReference=reference,ambientFillColorReferenceLiteral=reference_literal)
        return ambient_fill_header(intval(cb[0]),literal),proof
    if '%xy_emit_' in target.body():raise ValueError('Emission route SSA namespace occupied')
    code=f'''  %xy_emit_scene = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 {intval(cb[0])}, i32 8, i1 false)
  %xy_emit_cb = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %xy_emit_scene, i32 72)
  %xy_emit_scale = extractvalue %dx.types.CBufRet.f32 %xy_emit_cb, 2
'''
    proof.update(sceneResourceId=intval(cb[0]),sceneRegister=8,field='SC_PreExposure',byteOffset=1160,vectorIndex=72,lane=2)
    return code,proof

def emission_route(target,native_out):return gbuffer_route(target,native_out,'source-shaded-emission')

def verify_gbuffer_route(body,proof):
    if proof['policy'] not in ['source-shaded-emission','source-diffuse-gbuffer','source-diffuse-ambient-fill','source-bounded-hybrid','source-bounded-floor']:raise ValueError('Unknown G-buffer RGB route')
    if proof.get('revision')!='nr-normal0-albedo2-v2' or (proof['normalTarget'],proof['diffuseTarget'],proof['specularTarget'],proof['emissionTarget'])!=(0,2,1,4):raise ValueError('G-buffer channel contract differs')
    if 'nativeDiffuseWeightRevision' in proof and proof['policy']!='source-bounded-floor':raise ValueError('Independent diffuse proof requires the bounded floor route')
    response=proof.get('materialResponseRevision')
    if response not in [None,'dielectric-source-gloss-v1','native-preserved-v1']:raise ValueError('G-buffer material response revision differs')
    expected_response=material_response(response.removesuffix('-v1') if response else 'legacy-full-metallic')
    if proof['specularRgb']!=expected_response:raise ValueError('G-buffer material response channels differ')
    if response=='native-preserved-v1':
        actual=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(proof['nativeOutputs'][1])+r', i32 0, i8 ([012]), float ([^)]+)\)',body)
        if [list(x) for x in actual]!=[list(x) for x in proof['nativeMaterialRgbStores']]:raise ValueError('Native material response was overwritten')
    if proof['policy']=='source-shaded-emission':
        expected=f'@dx.op.createHandle(i32 57, i8 2, i32 {proof["sceneResourceId"]}, i32 8, i1 false)'
        if body.count('%xy_emit_scene = call %dx.types.Handle '+expected)!=1:raise ValueError('Compiled scene binding differs')
        if body.count('%xy_emit_cb = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %xy_emit_scene, i32 72)')!=1 or body.count('%xy_emit_scale = extractvalue %dx.types.CBufRet.f32 %xy_emit_cb, 2')!=1:raise ValueError('Compiled exposure field differs')
    if proof['policy']=='source-diffuse-ambient-fill':
        strength,literal=ambient_fill_strength(proof['ambientFillStrength'])
        reference,reference_literal=ambient_fill_color_reference(proof.get('ambientFillColorReference',1))
        revision='bounded-exposure-fill-v1' if reference==1 else 'bounded-exposure-fill-v2'
        if reference!=1 and reference_literal!=proof.get('ambientFillColorReferenceLiteral'):raise ValueError('Ambient fill color reference contract differs')
        if proof.get('ambientFillRevision')!=revision or literal!=proof.get('ambientFillStrengthLiteral') or proof.get('emissionUnitPeakCap')!=strength:raise ValueError('Ambient fill contract differs')
        if proof.get('exposureFields')!=[dict(field='SC_InvSceneExposure',byteOffset=1156,vectorIndex=72,lane=1),dict(field='SC_PreExposure',byteOffset=1160,vectorIndex=72,lane=2)]:raise ValueError('Ambient fill exposure field contract differs')
        instructions=ambient_fill_header(proof['sceneResourceId'],literal)+ambient_fill_color(proof['sourceRgb'],reference)
        plain='\n'.join(x.split(';',1)[0].rstrip() for x in body.splitlines())
        for line in instructions.splitlines():
            if line.startswith('  %xy_fill_scale = '):
                # DXC prints exactly representable strengths such as .25 as
                # decimal even when the prepared IR used LLVM hexadecimal.
                scales=re.findall(r'^  %xy_fill_scale = fmul float %xy_fill_ratio_capped, (\S+)$',plain,re.M)
                if len(scales)!=1:raise ValueError('Compiled ambient fill scale dataflow differs')
                try:actual_strength=struct.unpack('>d',bytes.fromhex(scales[0][2:]))[0] if scales[0].startswith('0x') else float(scales[0])
                except (ValueError,struct.error):raise ValueError('Compiled ambient fill scale literal differs')
                if actual_strength!=strength:raise ValueError('Compiled ambient fill scale value differs')
                continue
            if plain.splitlines().count(line)!=1:raise ValueError('Compiled bounded ambient fill dataflow differs: '+line.strip())
        actual=re.findall(r'^  (%xy_fill_\w+) =',plain,re.M)
        expected=re.findall(r'^  (%xy_fill_\w+) =',instructions,re.M)
        if set(actual)!=set(expected) or len(actual)!=len(expected):raise ValueError('Unexpected ambient fill instruction')
    if proof['policy'] in ['source-bounded-hybrid','source-bounded-floor']:
        floor=proof['policy']=='source-bounded-floor'
        weight,literal,diffuse,diffuse_literal=source_shaded_weight(proof['sourceShadedWeight'])
        scaled=proof.get('nativeDiffuseWeightRevision')
        if scaled is not None and (not floor or scaled!='independent-native-diffuse-v1'):raise ValueError('Unknown independent diffuse route')
        if floor:
            diffuse,diffuse_literal=native_diffuse_weight(proof['nativeDiffuseWeight'] if scaled else 1)
            if scaled is not None and diffuse==1:raise ValueError('Independent diffuse proof requires a reduced surface contribution')
        expected_rgb='bounded-source-scaled-surface' if scaled else 'bounded-source-full-surface' if floor else 'bounded-source-weighted'
        radiance=proof.get('sourceRadianceTransfer');controls=None;cap=1
        if radiance is not None:
            controls=source_radiance_transfer(radiance['controls']);cap=controls['peakCap']
            if not floor or radiance!={'revision':'bounded-source-radiance-v1','controls':controls,'sourceOutputRgbUnchanged':True,'chromaticityPreserved':True} or diffuse*cap>1:
                raise ValueError('Source radiance proof differs')
        if proof.get('hybridRevision')!=('bounded-source-floor-v1' if floor else 'bounded-source-hybrid-v1') or proof.get('sourceShadedWeightLiteral')!=literal or proof.get('nativeDiffuseWeight')!=diffuse or proof.get('nativeDiffuseWeightLiteral')!=diffuse_literal or proof.get('emissionUnitPeakCap')!=weight*cap or proof.get('diffuseRgb')!=expected_rgb:raise ValueError('Bounded source color weight contract differs')
        if proof.get('exposureFields')!=[dict(field='SC_InvSceneExposure',byteOffset=1156,vectorIndex=72,lane=1),dict(field='SC_PreExposure',byteOffset=1160,vectorIndex=72,lane=2)]:raise ValueError('Hybrid exposure field contract differs')
        instructions=(surface_floor_header if floor else hybrid_header)(proof['sceneResourceId'],weight)+(surface_floor_color(proof['sourceRgb'],weight,proof['nativeOutputs'][2],diffuse,controls) if floor else hybrid_color(proof['sourceRgb'],weight,proof['nativeOutputs'][2]))
        actual_lines=[canonical_float_literals(x.split(';',1)[0].rstrip()) for x in body.splitlines()]
        for line in instructions.splitlines():
            if actual_lines.count(canonical_float_literals(line))!=1:raise ValueError('Compiled hybrid dataflow differs: '+line.strip())
        pattern=r'^  (%xy_floor_\w+) =' if floor else r'^  (%xy_mix_\w+) ='
        actual=re.findall(pattern,body,re.M)
        expected=re.findall(pattern,instructions,re.M)
        if set(actual)!=set(expected) or len(actual)!=len(expected):raise ValueError('Unexpected hybrid instruction')
    stores={}
    helper_body=body[body.index('xy_helper_entry:'):]
    native_body=body[:body.index('xy_helper_entry:')]
    normals=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(proof['nativeOutputs'][0])+r', i32 0, i8 ([012]), float ([^)]+)\)',native_body)
    if [list(x) for x in normals]!=[list(x) for x in proof['nativeNormalRgbStores']]:raise ValueError('Compiled native encoded normals changed')
    if verify_native_normal_encoding(native_body,normals)!=proof['nativeNormalEncoding']:raise ValueError('Compiled native normal dataflow differs')
    for st in re.finditer(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 ([012]), float ([^)]+)\)',helper_body):
        key=(int(st[1]),int(st[2]))
        if key in stores:raise ValueError('Duplicate routed RGB store')
        stores[key]=st[3]
    for c in range(3):
        source=proof['sourceRgb'][c]
        if proof['policy']=='source-shaded-emission':
            result=proof['emissionRgb'][c]
            if body.count(f'{result} = fmul float {source}, %xy_emit_scale')!=1:raise ValueError('Compiled source color or exposure multiplication differs')
            if stores.get((proof['nativeOutputs'][4],c))!=result:raise ValueError('Compiled emission target differs')
            if float(stores.get((proof['nativeOutputs'][2],c),'nan'))!=0:raise ValueError('Compiled diffuse target is not zero')
        else:
            diffuse_source=f'%xy_floor_diffuse{c}' if proof['policy']=='source-bounded-floor' else f'%xy_mix_diffuse{c}' if proof['policy']=='source-bounded-hybrid' else source
            if stores.get((proof['nativeOutputs'][2],c))!=diffuse_source:raise ValueError('Compiled source diffuse target differs')
            if proof['policy']=='source-diffuse-ambient-fill':
                if proof['emissionRgb']!=[f'%xy_fill_rgb{x}' for x in range(3)] or stores.get((proof['nativeOutputs'][4],c))!=proof['emissionRgb'][c]:raise ValueError('Compiled bounded fill target differs')
            elif proof['policy']=='source-bounded-hybrid':
                if proof['emissionRgb']!=[f'%xy_mix_rgb{x}' for x in range(3)] or stores.get((proof['nativeOutputs'][4],c))!=proof['emissionRgb'][c]:raise ValueError('Compiled hybrid emission target differs')
            elif proof['policy']=='source-bounded-floor':
                portrait=proof.get('authoredPortraitFill')
                expected=[f'%xy_portrait_rgb{x}' if portrait is not None else f'%xy_floor_rgb{x}' for x in range(3)]
                if proof['emissionRgb']!=expected or stores.get((proof['nativeOutputs'][4],c))!=proof['emissionRgb'][c]:raise ValueError('Compiled surface floor target differs')
            elif float(stores.get((proof['nativeOutputs'][4],c),'nan'))!=0:raise ValueError('Compiled emission target is not zero')
        if response=='native-preserved-v1':
            if (proof['nativeOutputs'][1],c) in stores:raise ValueError('Helper writes a preserved native material target')
        elif float(stores.get((proof['nativeOutputs'][1],c),'nan'))!=proof['specularRgb'][c]:raise ValueError('Compiled native material response target differs')
    portrait=proof.get('authoredPortraitFill')
    if portrait is not None:
        if proof['policy']!='source-bounded-floor' or portrait.get('revision')!='bounded-camera-soft-fill-v1' or len(portrait.get('helperRgb',[]))!=3:raise ValueError('Unknown portrait fill route')
        controls=portrait.get('controls',{})
        if set(controls)!={'strength','tint','backWeight'}:raise ValueError('Portrait controls differ')
        strength=controls['strength'];back=controls['backWeight'];tint=controls['tint']
        if isinstance(strength,bool) or not isinstance(strength,(int,float)) or not math.isfinite(strength) or not 0<strength<=.35:raise ValueError('Unbounded portrait strength')
        if isinstance(back,bool) or not isinstance(back,(int,float)) or not math.isfinite(back) or not 0<=back<=.5:raise ValueError('Unbounded portrait back weight')
        if not isinstance(tint,list) or len(tint)!=3 or any(isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(x) or not 0<=x<=1 for x in tint):raise ValueError('Unbounded portrait tint')
        combined=proof['emissionUnitPeakCap']+strength
        if proof['sourceShadedWeight']+strength>=1 or portrait.get('combinedUnitPeakCap')!=combined:raise ValueError('Combined portrait emission bound differs')
        plain='\n'.join(canonical_float_literals(x.split(';',1)[0].rstrip()) for x in body.splitlines())
        for c,source in enumerate(portrait['helperRgb']):
            if not re.fullmatch(r'%xy_h_\w+',source):raise ValueError('Portrait RGB must come from compiled helper')
            for line in portrait_fill_route(source,c).splitlines():
                if plain.splitlines().count(canonical_float_literals(line))!=1:raise ValueError('Compiled portrait exposure/sum differs')
        names=re.findall(r'^  (%xy_portrait_\w+) =',plain,re.M)
        if sorted(names)!=sorted([f'%xy_portrait_{s}{c}' for s in ['scaled','rgb'] for c in range(3)]):raise ValueError('Unexpected portrait route instruction')
    face=proof.get('authoredFaceNormal')
    if face is not None:
        if face.get('nativeNormalOutput')!=proof['nativeOutputs'][0]:raise ValueError('Face normal output contract differs')
        verify_face_normal_encoding(body,face,stores)
        if len(stores)!=(9 if response=='native-preserved-v1' else 12):raise ValueError('Unexpected face routed output')
    else:
        if len(stores)!=(6 if response=='native-preserved-v1' else 9):raise ValueError('Unexpected routed output')
        if any(ident==proof['nativeOutputs'][0] for ident,lane in stores):raise ValueError('Source helper overwrites encoded normals')
    return True

def verify_emission_route(body,proof):
    if proof['policy']!='source-shaded-emission':raise ValueError('Unknown emission route')
    return verify_gbuffer_route(body,proof)

def append_pixel(target,helper,*,color_policy='diffuse',native_pass='forward',fill_strength=None,fill_color_reference=1,shaded_weight=None,surface_response='legacy-full-metallic',normal_policy=None,normal_relaxation=None,portrait_fill=None,surface_weight=1,radiance_transfer=None):
    if color_policy not in ['diffuse','source-shaded-emission','diffuse-ambient-fill','source-bounded-hybrid','source-bounded-floor']:raise ValueError('Unknown source pixel output policy')
    if native_pass not in ['forward','gbuffer']:raise ValueError('Unknown native pass class')
    material_response(surface_response)
    surface_weight,_=native_diffuse_weight(surface_weight)
    radiance_transfer=source_radiance_transfer(radiance_transfer)
    if radiance_transfer is not None and (native_pass!='gbuffer' or color_policy!='source-bounded-floor' or surface_weight*radiance_transfer['peakCap']>1):
        raise ValueError('Source radiance requires bounded floor G-buffer and representable albedo')
    if surface_weight!=1 and (native_pass!='gbuffer' or color_policy!='source-bounded-floor'):raise ValueError('Native diffuse weight requires a bounded floor G-buffer pass')
    if normal_policy not in [None,'face-vertical-relaxation-v1']:raise ValueError('Unknown authored normal policy')
    if normal_policy is not None and native_pass!='gbuffer':raise ValueError('Authored normal route requires a G-buffer pass')
    if normal_policy is None and normal_relaxation is not None:raise ValueError('Normal relaxation requires its explicit route')
    if native_pass!='gbuffer' and surface_response!='legacy-full-metallic':raise ValueError('Material response requires a G-buffer pass')
    if color_policy!='diffuse' and native_pass!='gbuffer':raise ValueError('Exposure route requires a G-buffer pass')
    if portrait_fill is not None and (native_pass!='gbuffer' or color_policy!='source-bounded-floor'):raise ValueError('Portrait fill requires the bounded source floor G-buffer route')
    if color_policy=='diffuse-ambient-fill':ambient_fill_strength(fill_strength)
    elif fill_strength is not None:raise ValueError('Ambient fill strength requires its explicit policy')
    if color_policy in ['source-bounded-hybrid','source-bounded-floor']:source_shaded_weight(shaded_weight)
    elif shaded_weight is not None:raise ValueError('Source shaded weight requires its explicit policy')
    before=target.body();hb=helper.body();tin,tout=target.signature();hin,hout=helper.signature()
    if before.count('ret void')!=1 or hb.count('ret void')!=1:raise ValueError('One native/helper exit required')
    add_types_and_declarations(target,helper)
    ts=signature(target,'input');hs=signature(helper,'input');input_ids={};added_inputs=[]
    for key,a in hs.items():
        if key in ts:
            old=ts[key]
            if [a[x] for x in [2,3,5,6,7]]!=[old[x] for x in [2,3,5,6,7]]:raise ValueError('Helper native varying type differs '+str(key))
            input_ids[intval(a[0])]=intval(old[0]);continue
        if key!=('!"COLOR"',(0,)):raise ValueError('Unreviewed new helper varying '+str(key))
        r=next(r for r in helper.items(hin) if helper.semantic(r)==key);nr=target.imp(helper,r);na=target.items(nr);ident=len(ts);na[0]=f'i32 {ident}';na[8]='i32 12';na[9]='i8 0';target.set(nr,na);target.set(tin,target.items(tin)+[nr]);ts[key]=na;input_ids[intval(a[0])]=ident;added_inputs.append(dict(semantic='COLOR0',id=ident,row=12))
    # Match resource bindings by class/space/register. A shared engine CB is
    # reused by exact byte extent; a helper never replaces its native schema.
    resources={};remap={};new_resources=[]
    tr=target.items(target.resource_root())
    if '!dx.resources' in helper.md:hr=helper.items(helper.resource_root())
    else:
        if re.search(r'@dx\.op\.(?:createHandle|createHandleFromBinding|createHandleFromHeap|annotateHandle)',hb):
            raise ValueError('Resource-free helper still uses a resource handle')
        hr=['null']*4
    for cls in range(4):
        items=target.items(tr[cls]) if tr[cls]!='null' else []
        known={tuple(intval(a[k]) for k in [3,4,5]):(r,a) for r in items for a in [target.items(r)]}
        for r in (helper.items(hr[cls]) if hr[cls]!='null' else []):
            a=helper.items(r);key=tuple(intval(a[k]) for k in [3,4,5]);ident=intval(a[0])
            if key in known:
                nr,na=known[key]
                if cls==2 and intval(a[6])>intval(na[6]):raise ValueError('Helper extends an engine buffer')
                if cls in [0,1] and resource_shape(helper,a[6:])!=resource_shape(target,na[6:]):raise ValueError('Resource kind differs at bound register')
                remap[cls,ident]=intval(na[0]);continue
            if cls!=0 or key[0]!=0 or not 4<=key[1]<=11 or key[2]!=1:raise ValueError('New resource outside reviewed material t4..t11')
            nr=target.imp(helper,r);na=target.items(nr);nid=max((intval(target.items(x)[0]) for x in items),default=-1)+1;na[0]=f'i32 {nid}';target.set(nr,na);items.append(nr);known[key]=(nr,na);remap[cls,ident]=nid;new_resources.append(dict(kind=cls,slot=key[1],nativeId=nid,name=a[2]))
        if items:
            if tr[cls]=='null':tr[cls]=target.add(items)
            else:target.set(tr[cls],items)
    target.set(target.resource_root(),tr)
    helper_out={intval(a[0]):k[1][0] for k,a in signature(helper,'output').items()};native_out={k[1][0]:intval(a[0]) for k,a in signature(target,'output').items()}
    if normal_policy is not None and set(helper_out.values())!={0,1,4,5}:raise ValueError('Face helper output contract differs')
    if normal_policy is not None:
        if '%xy_face_' in target.body():raise ValueError('Face encoding namespace occupied')
        oid=next(ident for ident,index in helper_out.items() if index==5)
        normal_values=re.findall(r'@dx.op.storeOutput.f32\(i32 5, i32 '+str(oid)+r', i32 0, i8 [012], float ([^)]+)\)',helper.body())
        # The prepared helper audit is independently matched by the builder;
        # the appended and final compiled vector graph is also checked here.
        if isinstance(normal_relaxation,bool) or not isinstance(normal_relaxation,(int,float)) or not math.isfinite(normal_relaxation) or not 0<normal_relaxation<=.85:raise ValueError('Explicit bounded face normal relaxation required')
        vector_proof=verify_vector(helper.body(),normal_values,normal_relaxation)
        strength=vector_proof['verticalRelaxation']
    def handle(match):
        cls,ident,reg,uniform=int(match[1]),int(match[2]),match[3],match[4]
        return f'@dx.op.createHandle(i32 57, i8 {cls}, i32 {remap[cls,ident]}, i32 {reg}, i1 {uniform})'
    hb=re.sub(r'@dx.op.createHandle\(i32 57, i8 ([0-3]), i32 (\d+), i32 ([^,]+), i1 (false|true)\)',handle,hb)
    hb=re.sub(r'(@dx.op.loadInput\.\w+\(i32 4, i32 )(\d+)',lambda m:m[1]+str(input_ids[int(m[2])]),hb)
    route_code='';route_proof=None
    if native_pass=='gbuffer':
        policy={'diffuse':'source-diffuse-gbuffer','source-shaded-emission':'source-shaded-emission','diffuse-ambient-fill':'source-diffuse-ambient-fill','source-bounded-hybrid':'source-bounded-hybrid','source-bounded-floor':'source-bounded-floor'}[color_policy]
        route_code,route_proof=gbuffer_route(target,native_out,policy,fill_strength,fill_color_reference,shaded_weight,surface_response,surface_weight,radiance_transfer)
        if normal_policy is not None:
            route_proof['authoredFaceNormal']=dict(revision=normal_policy,helperNormalRgb=[],nativeNormalOutput=native_out[0],verticalRelaxation=strength)
        if portrait_fill is not None:
            if '%xy_portrait_' in target.body():raise ValueError('Portrait encoding namespace occupied')
            strength=portrait_fill['strength']
            if isinstance(strength,bool) or not isinstance(strength,(int,float)) or not math.isfinite(strength) or not 0<strength<=.35 or strength+shaded_weight>=1:raise ValueError('Unbounded combined portrait floor')
            route_proof['authoredPortraitFill']=dict(revision='bounded-camera-soft-fill-v1',helperRgb=[],controls=portrait_fill,combinedUnitPeakCap=route_proof['emissionUnitPeakCap']+strength)
    output_lines=[]
    for line in hb.splitlines()[1:-1]:
        st=re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 (\d+), float ',line)
        if st:
            index=helper_out[int(st[1])];lane=int(st[2])
            if normal_policy is not None and index==5 and lane<3:
                value=re.search(r'float ([^)]+)\)',line[st.start():])[1]
                route_proof['authoredFaceNormal']['helperNormalRgb'].append(value)
                output_lines.extend(face_normal_encoding(value,lane,native_out[0]).rstrip().splitlines())
                continue
            if index not in native_out or lane==3:continue
            if route_proof and route_proof.get('materialResponseRevision')=='native-preserved-v1' and index==1:continue
            dest=index
            if route_proof:
                value=re.search(r'float ([^)]+)\)',line[st.start():])[1]
                if route_proof['policy'] in ['source-bounded-hybrid','source-bounded-floor']:
                    floor=route_proof['policy']=='source-bounded-floor'
                    if index==0:
                        route_proof['sourceRgb'].append(value)
                        continue
                    elif index==1:
                        dest=1;line=line.replace('float '+value+')','float '+('1.000000e+00' if route_proof['specularRgb'][lane]==1 else '0.000000e+00')+')',1)
                    elif index==4:
                        if lane==0:output_lines.extend((surface_floor_color(route_proof['sourceRgb'],shaded_weight,native_out[2],surface_weight,radiance_transfer) if floor else hybrid_color(route_proof['sourceRgb'],shaded_weight,native_out[2])).rstrip().splitlines())
                        dest=4;result=f'%xy_floor_rgb{lane}' if floor else f'%xy_mix_rgb{lane}';route_proof['emissionRgb'].append(result)
                        if portrait_fill is not None:
                            route_proof['authoredPortraitFill']['helperRgb'].append(value)
                            output_lines.extend(portrait_fill_route(value,lane).rstrip().splitlines())
                            result=f'%xy_portrait_rgb{lane}';route_proof['emissionRgb'][-1]=result
                        line=line.replace('float '+value+')','float '+result+')',1)
                    else:raise ValueError('Unexpected helper target for source hybrid color')
                elif route_proof['policy'] in ['source-diffuse-gbuffer','source-diffuse-ambient-fill']:
                    if index==0:dest=2;route_proof['sourceRgb'].append(value)
                    elif index==1:dest=1;line=line.replace('float '+value+')','float '+('1.000000e+00' if route_proof['specularRgb'][lane]==1 else '0.000000e+00')+')',1)
                    elif index==4:
                        dest=4
                        if route_proof['policy']=='source-diffuse-ambient-fill':
                            if lane==0:output_lines.extend(ambient_fill_color(route_proof['sourceRgb'],fill_color_reference).rstrip().splitlines())
                            result=f'%xy_fill_rgb{lane}';route_proof['emissionRgb'].append(result)
                            line=line.replace('float '+value+')','float '+result+')',1)
                    else:raise ValueError('Unexpected helper target for source diffuse color')
                elif index==0:
                    result=f'%xy_emit_rgb{lane}'
                    output_lines.append(f'  {result} = fmul float {value}, %xy_emit_scale')
                    route_proof['sourceRgb'].append(value);route_proof['emissionRgb'].append(result)
                    line=line.replace('float '+value+')','float '+result+')',1);dest=4
                elif index==1:dest=2
                elif index==4:
                    line=line.replace('float '+value+')','float '+('1.000000e+00' if route_proof['specularRgb'][lane]==1 else '0.000000e+00')+')',1);dest=1
                else:raise ValueError('Unexpected helper target for source shaded color')
            line=line[:st.start()]+line[st.start():].replace(f'i32 5, i32 {st[1]},',f'i32 5, i32 {native_out[dest]},',1)
        output_lines.append(line)
    code='\n'.join(output_lines)+'\n'
    # LLVM numeric block 0 is the implicit entry of a compiled helper.
    code=re.sub(r'!\d+',lambda m:target.imp(helper,m[0]),code)
    helper_types=set(re.findall(r'^(%[^=\n]+?) = type ',helper.prefix,re.M))
    def rename(m):return m[0] if m[0] in helper_types or m[0].startswith(('%xy_emit_','%xy_fill_','%xy_mix_','%xy_floor_','%xy_face_','%xy_portrait_')) else '%xy_helper_entry' if m[0]=='%0' else '%xy_h_'+m[0][1:]
    code=re.sub(SYM,rename,code)
    if route_proof:route_proof['sourceRgb']=[re.sub(SYM,rename,x) for x in route_proof['sourceRgb']]
    if normal_policy is not None:route_proof['authoredFaceNormal']['helperNormalRgb']=[re.sub(SYM,rename,x) for x in route_proof['authoredFaceNormal']['helperNormalRgb']]
    if portrait_fill is not None:route_proof['authoredPortraitFill']['helperRgb']=[re.sub(SYM,rename,x) for x in route_proof['authoredPortraitFill']['helperRgb']]
    code=re.sub(r'^; <label>:(\d+)',lambda m:'xy_h_'+m[1]+':',code,flags=re.M)
    code=code.replace('  ret void','  ret void')
    code='xy_helper_entry:\n'+route_code+code
    insertion='  br label %xy_helper_entry\n\n'+code
    original=target.body();target.prefix=target.prefix.replace(original,original.replace('  ret void',insertion))
    if target.body().replace(insertion,'  ret void')!=before:raise ValueError('Original native body inverse differs')
    # Conservative dependencies cover every used source helper input. Original
    # native output vectors retain their positions and all their dependencies.
    vr,ni,no,masks=view_state(target);maxin=max(intval(a[8])*4+intval(a[9])+intval(a[7]) for a in ts.values());nni=max(ni,maxin);words=(no+31)//32
    masks.extend([[0]*words for _ in range(nni-ni)])
    bits=0
    for target_index,oid in native_out.items():
        if target_index not in ([0,1,2,4] if normal_policy is not None else [1,2,4] if native_pass=='gbuffer' else [0,1,4]):continue
        a=next(a for k,a in signature(target,'output').items() if k[1][0]==target_index)
        for c in range(3):bits|=1<<(intval(a[8])*4+intval(a[9])+c)
    for key,a in ts.items():
        if key not in hs:continue
        for c in range(intval(a[7])):
            at=intval(a[8])*4+intval(a[9])+c
            for word in range(words):masks[at][word]|=(bits>>(32*word))&0xffffffff
    vals=[nni,no]+[v for row in masks for v in row];target.md[vr]='!{['+str(len(vals))+' x i32] ['+', '.join('i32 '+str(v) for v in vals)+']}'
    # Require the validator version needed by the current local compiler.
    target.md[target.items('!dx.valver')[0]]=helper.md[helper.items('!dx.valver')[0]]
    if route_proof:
        verify_gbuffer_route(target.body(),route_proof)
    result=dict(operation='SOURCE_PIXEL_EXIT_RGB',nativeBody=before,insertedCode=insertion,addedInputs=added_inputs,newTextures=new_resources,sourceOutputs=helper_out,nativeOutputs=native_out)
    if route_proof:result['outputRouting']=route_proof
    return result
