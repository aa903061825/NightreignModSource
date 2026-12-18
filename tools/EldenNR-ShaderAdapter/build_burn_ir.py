"""Preserve an ER material program and explicitly add its NR G-buffer velocity interface.
Input: hash-locked original shader containers and a native NR motion-contract reference.
This edits parsed DXIL metadata / selected cbuffer instructions, not material arithmetic.
No runtime/game files are written. The DXC assembler and validator run separately.
"""
from pathlib import Path
import hashlib,json,re,struct,subprocess,sys
from inspect_contracts import reflect,used


def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def chunks(path):
    data=Path(path).read_bytes()
    if data[:4]!=b'DXBC' or struct.unpack_from('<I',data,24)[0]!=len(data):raise ValueError('DXBC bounds')
    count=struct.unpack_from('<I',data,28)[0];out={}
    for i in range(count):
        off=struct.unpack_from('<I',data,32+4*i)[0];tag=data[off:off+4].decode('ascii');size=struct.unpack_from('<I',data,off+4)[0]
        if off+8+size>len(data) or tag in out:raise ValueError('DXBC chunk bounds/duplicate')
        out[tag]=data[off+8:off+8+size]
    return out

def disassemble_reflection(path,dxc,*,require_root_signature=True):
    path=Path(path);ch=chunks(path);s=ch['STAT']
    if len(s)<24:raise ValueError('Truncated STAT header')
    off=struct.unpack_from('<I',s,16)[0]+8;size=struct.unpack_from('<I',s,20)[0]
    if off<24 or size==0 or off+size>len(s):raise ValueError('STAT bitcode bounds')
    if require_root_signature and 'RTS0' not in ch:raise ValueError('Required embedded root signature absent')
    bc=path.with_suffix(path.suffix+'.reflection.bc');bc.write_bytes(s[off:off+size])
    result=subprocess.run([str(dxc),'-dumpbin',str(bc)],capture_output=True,check=True)
    text=result.stdout.decode('utf-8').replace('\r\n','\n');path.with_suffix(path.suffix+'.reflection.txt').write_text(text,encoding='utf-8')
    rootsig=path.with_suffix(path.suffix+'.rootsig')
    if 'RTS0' in ch:rootsig.write_bytes(ch['RTS0'])
    elif rootsig.exists():raise ValueError('Stale root signature beside a rootless source')
    return text

def split_tuple(value):
    if not(value.startswith('!{') and value.endswith('}')):raise ValueError('Not a metadata tuple: '+value)
    s=value[2:-1];parts=[];start=0;depth=0;quote=False;esc=False
    for i,c in enumerate(s):
        if quote:
            if esc:esc=False
            elif c=='\\':esc=True
            elif c=='"':quote=False
        elif c=='"':quote=True
        elif c in '[{(<':depth+=1
        elif c in ']})>':depth-=1
        elif c==',' and depth==0:parts.append(s[start:i].strip());start=i+1
    if s.strip():parts.append(s[start:].strip())
    return parts

def tup(parts):return '!{'+', '.join(parts)+'}'
def intval(atom):return int(atom.split(' ')[1])
class Module:
    def __init__(self,text):
        text=text.replace('\r\n','\n');start=text.index('target datalayout');text=text[start:]
        pos=re.search(r'^!\w',text,re.M).start();self.prefix=text[:pos];self.md={}
        for line in text[pos:].splitlines():
            if line.strip():
                k,v=line.split(' = ',1);self.md[k]=v
        self.next=max(int(k[1:]) for k in self.md if k[1:].isdigit())+1
        self.imported={}
    def items(self,ref):return split_tuple(self.md[ref])
    def set(self,ref,items):self.md[ref]=tup(items)
    def add(self,items):
        ref='!'+str(self.next);self.next+=1;self.md[ref]=tup(items);return ref
    def imp(self,other,ref):
        if ref=='null':return ref
        key=(id(other),ref)
        if key in self.imported:return self.imported[key]
        new='!'+str(self.next);self.next+=1;self.imported[key]=new
        self.md[new]=re.sub(r'!\d+',lambda m:self.imp(other,m[0]),other.md[ref]);return new
    def resource_root(self):return self.items('!dx.resources')[0]
    def cbs_ref(self):return self.items(self.resource_root())[2]
    def cb(self,register):
        for ref in self.items(self.cbs_ref()):
            a=self.items(ref)
            if intval(a[4])==register:return ref,a
        return None,None
    def anno(self,type_name):
        for root in self.items('!dx.typeAnnotations'):
            a=self.items(root)
            if a[0]=='i32 0':
                for i in range(1,len(a),2):
                    if a[i]==type_name+' undef':return root,i,a[i+1]
        raise ValueError('Missing annotated type '+type_name)
    def import_cb_type(self,other,register):
        _,src=other.cb(register);ref,dst=self.cb(register);type_name=src[1].split('* undef')[0]
        # A material cbuffer can embed named structs. Import only its reachable
        # type declarations; retain existing types and reject conflicting layouts.
        source_types=dict(re.findall(r'^(%[\w.]+) = type (.+)$',other.prefix,re.M))
        existing_types=dict(re.findall(r'^(%[\w.]+) = type (.+)$',self.prefix,re.M))
        visiting=set();ordered=[]
        def visit(name):
            if name in visiting:return
            if name not in source_types:raise ValueError('Missing cbuffer dependency '+name)
            visiting.add(name)
            for dependency in re.findall(r'%[\w.]+',source_types[name]):visit(dependency)
            if name!=type_name and name in existing_types and existing_types[name]!=source_types[name]:
                raise ValueError('Conflicting cbuffer dependency '+name)
            if name!=type_name and name not in existing_types:ordered.append(name+' = type '+source_types[name])
        visit(type_name)
        if ordered:
            lines=self.prefix.splitlines();lines[3:3]=ordered;self.prefix='\n'.join(lines)+'\n'
        src_line=next(l for l in other.prefix.splitlines() if l.startswith(type_name+' = type '))
        lines=self.prefix.splitlines()
        found=[i for i,l in enumerate(lines) if l.startswith(type_name+' = type ')]
        if found:lines[found[0]]=src_line
        else:lines.insert(3,src_line)
        self.prefix='\n'.join(lines)+'\n'
        _,_,ann=other.anno(type_name)
        try:
            aroot,idx,_=self.anno(type_name);a=self.items(aroot);a[idx+1]=self.imp(other,ann);self.set(aroot,a)
        except ValueError:
            roots=self.items('!dx.typeAnnotations');aroot=next(r for r in roots if self.items(r)[0]=='i32 0');a=self.items(aroot);a.extend([type_name+' undef',self.imp(other,ann)]);self.set(aroot,a)
        for dependency in sorted(visiting-{type_name}):
            try:_,_,dependency_ann=other.anno(dependency)
            except ValueError:continue
            try:
                root,index,existing_ann=self.anno(dependency)
                # Identical existing dependency layouts retain their annotations.
                continue
            except ValueError:
                roots=self.items('!dx.typeAnnotations');root=next(r for r in roots if self.items(r)[0]=='i32 0')
                annotations=self.items(root);annotations.extend([dependency+' undef',self.imp(other,dependency_ann)]);self.set(root,annotations)
        if dst:
            dst[1]=src[1];dst[2]=src[2];dst[6]=src[6];self.set(ref,dst)
        else:
            copied=[self.imp(other,x) if re.fullmatch(r'!\d+',x) else x for x in src];copied[0]='i32 '+str(len(self.items(self.cbs_ref())))
            new=self.add(copied);self.set(self.cbs_ref(),self.items(self.cbs_ref())+[new])
    def signature(self):
        ep=self.items('!dx.entryPoints')[0];sig=self.items(ep)[2];a=self.items(sig);return a[0],a[1]
    def semantic(self,ref):
        a=self.items(ref);return a[1],tuple(intval(x) for x in self.items(a[4]))
    def entry_name(self):
        ep=self.items(self.items('!dx.entryPoints')[0])
        name=re.fullmatch(r'void \(\)\* @(SATPSMain|SATVSMain|main)',ep[0])
        if not name:raise ValueError('Unsupported shader entry')
        return name[1]
    def body(self):
        m=re.search(r'^define void @'+self.entry_name()+r'\(\) \{\n.*?^\}',self.prefix,re.M|re.S)
        if not m:raise ValueError('Missing defined shader entry')
        return m[0]
    def output(self):return self.prefix+'\n'+'\n'.join(k+' = '+v for k,v in self.md.items())+'\n'

def restore_body(reflection,main):
    r=Module(reflection);m=Module(main);body=m.body()
    # Body-side metadata references are transferred recursively rather than guessed.
    body=re.sub(r'!\d+',lambda x:r.imp(m,x[0]),body)
    declaration='declare void @'+m.entry_name()+'()'
    if r.entry_name()!=m.entry_name()or r.prefix.count(declaration)!=1:raise ValueError('Reflection entry ambiguity')
    r.prefix=r.prefix.replace(declaration,body)
    r.md.pop('!dx.counters',None)
    # Reflection-only bitcode sets valver to 0.0. Restore the executable module version.
    r.md[r.items('!dx.valver')[0]]=m.md[m.items('!dx.valver')[0]]
    return r,body

def redirect_time(m,main,native_text,native):
    srcfields=reflect(main);target=reflect(native_text)
    diffs=[]
    for x in used(main):
        if 'offset' not in x or x['cb']!='cbPerFrame':continue
        f=target[x['cb']].get(x['field'])
        if not f:raise ValueError('Unmapped consumed frame field '+str(x))
        dst=f[0]+x['inField']
        if dst!=x['offset']:diffs.append((x,dst))
    if len(diffs)!=1 or diffs[0][0]['field']!='FC_GlobalTime' or diffs[0][0]['offset']!=432 or diffs[0][1]!=352:raise ValueError('Unexpected time contract '+str(diffs))
    _,cb=m.cb(9);cbid=intval(cb[0])
    hs=re.findall(r'(%\d+) = call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 '+str(cbid)+r', i32 9, i1 false\)',m.prefix)
    if len(hs)!=1:raise ValueError('Time handle')
    needle=', %dx.types.Handle '+hs[0]+', i32 27)';replacement=', %dx.types.Handle '+hs[0]+', i32 22)'
    if m.prefix.count(needle)!=1:raise ValueError('Time load ambiguity')
    m.prefix=m.prefix.replace(needle,replacement)
    m.import_cb_type(native,9)
    return {'field':'FC_GlobalTime','sourceByteOffset':432,'targetByteOffset':352,'needle':needle,'replacement':replacement}

def motion_code(cbmodel,cbscene,curr,prev):
    return f'''  %nr_model = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 {cbmodel}, i32 7, i1 false)
  %nr_scene = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 {cbscene}, i32 8, i1 false)
  %nr_px = call float @dx.op.loadInput.f32(i32 4, i32 {prev}, i32 0, i8 0, i32 undef)
  %nr_py = call float @dx.op.loadInput.f32(i32 4, i32 {prev}, i32 0, i8 1, i32 undef)
  %nr_pw = call float @dx.op.loadInput.f32(i32 4, i32 {prev}, i32 0, i8 3, i32 undef)
  %nr_cx = call float @dx.op.loadInput.f32(i32 4, i32 {curr}, i32 0, i8 0, i32 undef)
  %nr_cy = call float @dx.op.loadInput.f32(i32 4, i32 {curr}, i32 0, i8 1, i32 undef)
  %nr_cw = call float @dx.op.loadInput.f32(i32 4, i32 {curr}, i32 0, i8 3, i32 undef)
  %nr_cnx = fdiv fast float %nr_cx, %nr_cw
  %nr_cny = fdiv fast float %nr_cy, %nr_cw
  %nr_pnx = fdiv fast float %nr_px, %nr_pw
  %nr_pny = fdiv fast float %nr_py, %nr_pw
  %nr_dx = fsub fast float %nr_cnx, %nr_pnx
  %nr_dy = fsub fast float %nr_cny, %nr_pny
  %nr_model_scale = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %nr_model, i32 3)
  %nr_model_x = extractvalue %dx.types.CBufRet.f32 %nr_model_scale, 0
  %nr_model_y = extractvalue %dx.types.CBufRet.f32 %nr_model_scale, 1
  %nr_sdx = fmul fast float %nr_model_x, %nr_dx
  %nr_sdy = fmul fast float %nr_model_y, %nr_dy
  %nr_velocity_param = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %nr_scene, i32 70)
  %nr_velocity_scale = extractvalue %dx.types.CBufRet.f32 %nr_velocity_param, 0
  %nr_vdx = fmul fast float %nr_sdx, %nr_velocity_scale
  %nr_vdy = fmul fast float %nr_sdy, %nr_velocity_scale
  %nr_velocity_bias = extractvalue %dx.types.CBufRet.f32 %nr_velocity_param, 1
  %nr_ox = fadd fast float %nr_vdx, %nr_velocity_bias
  %nr_oy = fadd fast float %nr_vdy, %nr_velocity_bias
  call void @dx.op.storeOutput.f32(i32 5, i32 5, i32 0, i8 0, float %nr_ox)
  call void @dx.op.storeOutput.f32(i32 5, i32 5, i32 0, i8 1, float %nr_oy)
  call void @dx.op.storeOutput.f32(i32 5, i32 5, i32 0, i8 2, float 0.000000e+00)
  call void @dx.op.storeOutput.f32(i32 5, i32 5, i32 0, i8 3, float 0.000000e+00)
'''

def extend_motion(m,velo,native):
    inp,out=m.signature();vin,_=velo.signature();_,nout=native.signature()
    oldinputs=[m.items(x)[:] for x in m.items(inp)]
    # The original Velo VS provides the same material varyings plus clip coordinates.
    # FrontFace is a generated PS input, after the Velo VS's eight interpolator rows.
    for ref in m.items(inp):
        a=m.items(ref)
        if a[1]=='!"SV_IsFrontFace"':a[8]='i32 8';m.set(ref,a)
    motionids=[]
    for semantic in [7,8]:
        source=next(r for r in velo.items(vin) if velo.semantic(r)==('!"TEXCOORD"',(semantic,)))
        new=m.imp(velo,source);a=m.items(new);ident=len(m.items(inp));a[0]='i32 '+str(ident);a[10]=m.add(['i32 3','i32 11']);m.set(new,a)
        m.set(inp,m.items(inp)+[new]);motionids.append(ident)
    target5=next(r for r in native.items(nout) if native.semantic(r)==('!"SV_Target"',(5,)))
    nrout=m.imp(native,target5);m.set(out,m.items(out)+[nrout])
    # Recompute dependency words for all old outputs and the independent velocity output.
    vr=m.items('!dx.viewIdState')[0];vals=[int(x) for x in re.findall(r'i32 (-?\d+)',m.md[vr])];ni,no=vals[:2]
    if no!=20 or len(vals)!=ni+2:raise ValueError('Unsupported ViewID form')
    masks=[0]*33
    for a in oldinputs:
        newrow=8 if a[1]=='!"SV_IsFrontFace"' else intval(a[8]);oldstart=intval(a[8])*4+intval(a[9]);newstart=newrow*4+intval(a[9])
        for c in range(intval(a[7])):
            if oldstart+c<ni:masks[newstart+c]=vals[2+oldstart+c]
    for row in [6,7]:masks[row*4]|=1<<20;masks[row*4+1]|=1<<21;masks[row*4+3]|=(1<<20)|(1<<21)
    words=[33,24]+masks;m.md[vr]='!{['+str(len(words))+' x i32] ['+', '.join('i32 '+str(v) for v in words)+']}'
    m.import_cb_type(native,7);_,model=m.cb(7);_,scene=m.cb(8)
    code=motion_code(intval(model[0]),intval(scene[0]),*motionids)
    if m.prefix.count('  ret void\n}')!=1:raise ValueError('Nonunique exit')
    before=m.body();m.prefix=m.prefix.replace('  ret void\n}',code+'  ret void\n}')
    # The original material program must survive as an exact instruction prefix.
    if m.body().replace(code,'')!=before:raise ValueError('Material program modified by motion extension')
    return {'motionInputs':motionids,'preservedOriginalInstructionPrefix':True,'newOutput':'SV_Target5','newInstructions':len(code.splitlines())}


def main():
    work=Path(sys.argv[1]).resolve();dxc=Path(sys.argv[2]).resolve();src=work/'source-shaders';dest=work/'adapted-ir';dest.mkdir(exist_ok=True)
    nativepath=Path(sys.argv[3]).resolve()
    nt=disassemble_reflection(nativepath,dxc);native=Module(nt)
    velo=Module((src/'C[c5170]_Burn_Velo.ppo.txt').read_text())
    report=[]
    for p in sorted(src.glob('*.ppo')):
        if not re.search(r'_Gbuf(?:_\[A\])?\.ppo$',p.name):continue
        source=p.with_suffix(p.suffix+'.txt').read_text();rt=disassemble_reflection(p,dxc);m,originalbody=restore_body(rt,source)
        change=redirect_time(m,source,nt,native)
        # Only the proven frame-time address may change in the source material body.
        restored=m.body().replace(change['replacement'],change['needle'])
        if restored!=originalbody:raise ValueError('Source body changed outside time address')
        output=dest/(p.name+'.ll');output.write_text(m.output(),encoding='utf-8')
        row={'name':p.name,'source':str(p),'sourceSha256':sha(p),'rootSignature':str(p.with_suffix(p.suffix+'.rootsig')),'ir':str(output),'frameTime':change,'materialInstructionsPreserved':True}
        report.append(row)
        extension=extend_motion(m,velo,native);newname=p.name.replace('_Gbuf','_GbufVelo');newout=dest/(newname+'.ll');newout.write_text(m.output(),encoding='utf-8')
        report.append(dict(row,name=newname,ir=str(newout),extension=extension))
    if len(report)!=8:raise ValueError('Expected four Gbuf/four GbufVelo pixel programs')
    aliases=[]
    for p in sorted(src.glob('*.vpo')):
        if not re.search(r'_Velo(?:_Skin)?(?:@\[cl\])?\.vpo$',p.name):continue
        aliases.append({'name':p.name.replace('_Velo','_GbufVelo'),'source':str(p),'sourceSha256':sha(p),'byteIdenticalOriginalVelocityVS':True})
    if len(aliases)!=4:raise ValueError('Expected four velocity vertex variants')
    data={'schemaVersion':1,'pixelPrograms':report,'vertexAliases':aliases,'nativeVelocitySource':str(nativepath),'nativeVelocitySourceSha256':sha(nativepath),'state':'IR_PREPARED_REQUIRES_ASSEMBLER_VALIDATOR_AND_GAMEPLAY'}
    (work/'shader-plan.json').write_text(json.dumps(data,indent=2),encoding='utf-8')
    print('IR_PREPARED',len(report),'pixel programs;',len(aliases),'source-identical vertex aliases; original Burn material arithmetic preserved.')
if __name__=='__main__':main()
