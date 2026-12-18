"""Bounded SFX age transport and source RGBA graft over the actual native ABI."""
from __future__ import annotations
import copy, re, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'EldenNR-ShaderAdapter'))
from build_burn_ir import Module,intval
from combined_pass import signature,SYM
from vertex_material_varying import view_state
from unity_native_dxil import append_pixel,add_types_and_declarations

def source_transport(m):
    before=m.body();inp,out=m.signature();isig,osig=signature(m,'input'),signature(m,'output')
    key=('!"COLOR"',(0,))
    # Input and output semantic namespaces are independent. Native white
    # COLOR0 is retained as a vertex input; only an occupied varying conflicts.
    if key in osig or before.count('ret void')!=1:raise ValueError('Occupied source transport or non-single vertex exit')
    uv=isig.get(('!"TEXCOORD"',(0,)))
    if uv is None or uv[2]!='i8 4' or uv[7]!='i8 2':raise ValueError('The actual native Short2 UV0 input is required')
    ref,cb=m.cb(11)
    if cb is None or intval(cb[6])!=64:raise ValueError('Actual native cbTexScroll b11/64-byte contract is required')
    if 'i32 11, i32 1, i32 64' not in m.md[ref]:raise ValueError('Native age cbuffer binding differs')
    row=12
    if any(intval(a[8])<=row<intval(a[8])+intval(a[6]) for a in osig.values()):raise ValueError('Source transport output row occupied')
    indices=m.add(['i32 0']);mask=m.add(['i32 3','i32 15']);ident=len(osig)
    orow=m.add([f'i32 {ident}','!"COLOR"','i8 9','i8 0',indices,'i8 2','i32 1','i8 4',f'i32 {row}','i8 0',mask]);m.set(out,m.items(out)+[orow])
    code=f'''  %xy_age_cb = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 {intval(cb[0])}, i32 11, i1 false)
  %xy_age_data = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %xy_age_cb, i32 0)
  %xy_age_seed = extractvalue %dx.types.CBufRet.f32 %xy_age_data, 2
  %xy_age_normalized = extractvalue %dx.types.CBufRet.f32 %xy_age_data, 3
'''
    for c in range(2):
        code+=f'''  %xy_age_uvraw{c} = call i32 @dx.op.loadInput.i32(i32 4, i32 {intval(uv[0])}, i32 0, i8 {c}, i32 undef)
  %xy_age_uvfloat{c} = sitofp i32 %xy_age_uvraw{c} to float
  %xy_age_uv{c} = fmul float %xy_age_uvfloat{c}, 0x3F40000000000000
  call void @dx.op.storeOutput.f32(i32 5, i32 {ident}, i32 0, i8 {c}, float %xy_age_uv{c})
'''
    code+=f'''  call void @dx.op.storeOutput.f32(i32 5, i32 {ident}, i32 0, i8 2, float %xy_age_normalized)
  call void @dx.op.storeOutput.f32(i32 5, i32 {ident}, i32 0, i8 3, float %xy_age_seed)
'''
    m.prefix=m.prefix.replace(before,before.replace('  ret void',code+'  ret void'))
    vr,ni,no,masks=view_state(m);newno=max(no,row*4+4);words=(newno+31)//32
    for r in masks:r.extend([0]*(words-len(r)))
    for c in range(2):
        at=intval(uv[8])*4+intval(uv[9])+c;masks[at][(row*4+c)//32]|=1<<((row*4+c)%32)
    vals=[ni,newno]+[x for r in masks for x in r];m.md[vr]='!{['+str(len(vals))+' x i32] ['+', '.join('i32 '+str(x) for x in vals)+']}'
    if m.body().replace(code,'')!=before:raise ValueError('Native vertex inverse differs')
    return dict(operation='SOURCE_UV0_NORMALIZED_AGE_BIRTH_SCALAR',nativeBody=before,insertedCode=code,outputId=ident,outputRow=row,sourceUVSemantic='TEXCOORD0',sourceUVScale=1/2048,ageBufferRegister=11,ageByteOffset=12,seedByteOffset=8)

def prepare_resources(target,helper,reference):
    """Add only checked material slots and the source time buffer to the ABI.

    Existing native buffer/resource records are reused unchanged. New material
    texture register numbers must agree with the expanded native SMD table.
    """
    added=[]
    if helper.cb(9)[1] is not None and target.cb(9)[1] is None:
        source_ref,source_cb=reference.cb(9)
        if source_cb is None or intval(source_cb[6])!=368:raise ValueError('Actual native cbPerFrame b9/368 required')
        target.import_cb_type(reference,9)
        # The maintained import_cb_type entry also appends the resource record
        # when this register is absent; do not add a second binding.
        added.append(dict(kind=2,register=9,name='native cbPerFrame',byteExtent=368,field='FC_GlobalTime',fieldByteOffset=352))
    tr=target.items(target.resource_root());hr=helper.items(helper.resource_root())
    for cls in [0,2,3]:
        items=target.items(tr[cls]) if tr[cls]!='null' else []
        existing={tuple(intval(target.items(r)[i]) for i in [3,4,5]) for r in items}
        for r in helper.items(hr[cls]) if hr[cls]!='null' else []:
            a=helper.items(r);key=tuple(intval(a[i]) for i in [3,4,5])
            if key in existing:continue
            if cls==0:
                if key[0]!=0 or not 1<=key[1]<=8 or key[2]!=1:raise ValueError('New texture outside the checked SFX sampler table')
            elif cls==2 and (key!=(0,9,1) or intval(a[6])!=368):
                raise ValueError('New source time buffer is outside NR FC_GlobalTime byte352')
            if cls==3:
                if key!=(0,2,1):raise ValueError('Unreviewed new native sampler')
                reference_root=reference.items(reference.resource_root());candidates=[ref for ref in reference.items(reference_root[3]) if tuple(intval(reference.items(ref)[i]) for i in [3,4,5])==key]
                if len(candidates)!=1:raise ValueError('Native SS_WrapLinear s2 provider required')
                nr=target.imp(reference,candidates[0])
            else:nr=target.imp(helper,r)
            na=target.items(nr);na[0]='i32 '+str(max((intval(target.items(x)[0]) for x in items),default=-1)+1);target.set(nr,na);items.append(nr);existing.add(key)
            added.append(dict(kind=cls,register=key[1],name=a[2],record=na))
        if items:
            if tr[cls]=='null':tr[cls]=target.add(items)
            else:target.set(tr[cls],items)
    target.set(target.resource_root(),tr)
    for cls in range(4):
        records=target.items(tr[cls]) if tr[cls]!='null' else []
        keys=[tuple(intval(target.items(x)[i]) for i in [3,4,5]) for x in records]
        if len(set(keys))!=len(keys):raise ValueError('Native resource binding overlap before SDK assembly')
    return added

def source_rgba(target,helper,reference):
    before=target.body();added=prepare_resources(target,helper,reference)
    proof=append_pixel(target,helper)
    # The maintained character graft intentionally preserves native alpha.
    # SFX needs the actual source RGBA; collect the original helper alpha stores
    # and remap them through the same compiler-produced SSA namespace.
    hout={intval(a[0]):k[1][0] for k,a in signature(helper,'output').items()}
    native={k[1][0]:intval(a[0]) for k,a in signature(target,'output').items()}
    types=set(re.findall(r'^(%[^=\n]+?) = type ',helper.prefix,re.M))
    def rename(m):return m[0] if m[0] in types else '%xy_helper_entry' if m[0]=='%0' else '%xy_h_'+m[0][1:]
    stores=[]
    for line in helper.body().splitlines():
        m=re.search(r'@dx.op.storeOutput.f32\(i32 5, i32 (\d+), i32 0, i8 3, float ([^)]+)\)',line)
        if not m:continue
        index=hout[int(m[1])]
        if index not in native:raise ValueError('Source alpha output has no native target')
        value=re.sub(SYM,rename,m[2]);stores.append(f'  call void @dx.op.storeOutput.f32(i32 5, i32 {native[index]}, i32 0, i8 3, float {value})')
    if len(stores)!=2:raise ValueError('Source SFX target0/1 alpha stores required')
    body=target.body();insertion='\n'.join(stores)+'\n'
    if body.count('  ret void')!=1:raise ValueError('Appended source helper has unknown alpha exit')
    target.prefix=target.prefix.replace(body,body.replace('  ret void',insertion+'  ret void'))
    proof['insertedCode']=proof['insertedCode'].replace('  ret void',insertion+'  ret void')
    vr,ni,no,masks=view_state(target);ts=signature(target,'input');hs=signature(helper,'input')
    bits=0
    for k,a in signature(target,'output').items():
        if k[1][0] in native:
            bits|=1<<(intval(a[8])*4+intval(a[9])+3)
    for k,a in ts.items():
        if k not in hs:continue
        for c in range(intval(a[7])):
            at=intval(a[8])*4+intval(a[9])+c
            for word in range((no+31)//32):masks[at][word]|=(bits>>(32*word))&0xffffffff
    vals=[ni,no]+[v for row in masks for v in row];target.md[vr]='!{['+str(len(vals))+' x i32] ['+', '.join('i32 '+str(v) for v in vals)+']}'
    proof.update(operation='SOURCE_PIXEL_EXIT_RGBA',nativeBody=before,addedResources=added,alphaStores=stores)
    return proof
