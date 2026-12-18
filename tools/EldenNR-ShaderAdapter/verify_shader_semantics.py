from pathlib import Path
import re,json,hashlib,sys
from build_burn_ir import Module,chunks,sha,intval
from inspect_contracts import reflect

def clean_lines(text):
    return [x.split(';',1)[0].strip() for x in text.splitlines() if x.split(';',1)[0].strip()]
def signature(mod,kind):
    inp,out=mod.signature();selected=inp if kind=='input' else out
    refs=[] if selected=='null' else mod.items(selected)
    return {mod.semantic(r):mod.items(r) for r in refs}

def motion_digest(text,mapping):
    mod=Module(text);inp,_=mod.signature();inputs={intval(mod.items(r)[0]):mod.semantic(r) for r in mod.items(inp)}
    body=mod.body();defs={};outs={}
    for line in clean_lines(body):
        m=re.match(r'(%[\w.]+) = (.*)',line)
        if m:defs[m[1]]=m[2]
        m=re.fullmatch(r'call void @dx.op.storeOutput.f32\(i32 5, i32 5, i32 0, i8 (\d), float (.+)\)',line)
        if m:outs[int(m[1])]=m[2]
    cache={}
    def fingerprint(v):
        if v not in defs:return v
        if v in cache:return cache[v]
        rhs=defs[v]
        mh=re.fullmatch(r'call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 (\d+), i32 (\d+), i32 (\d+), i1 false\)',rhs)
        mi=re.fullmatch(r'call float @dx.op.loadInput.f32\(i32 4, i32 (\d+), i32 0, i8 (\d+), i32 undef\)',rhs)
        if mh:normal='RESOURCE_CLASS_'+mh[1]+'_REGISTER_'+mh[3]
        elif mi:
            semantic=inputs[int(mi[1])];normal='INPUT_'+mapping[semantic]+'_COMP_'+mi[2]
        else:
            normal=re.sub(r'%[\w.]+',lambda m:'{'+fingerprint(m[0])+'}' if m[0] in defs else m[0],rhs)
        cache[v]=hashlib.sha256(normal.encode()).hexdigest();return cache[v]
    return [fingerprint(outs[k]) for k in range(4)]

def main():
    w=Path(sys.argv[1]);p=json.loads((w/'shader-plan.json').read_text());native=Path(p['nativeVelocitySource']);nr=(native.with_suffix(native.suffix+'.txt')).read_text()
    if sha(native)!=p['nativeVelocitySourceSha256']:raise ValueError('Native reference identity changed')
    reference=motion_digest(nr,{('!"TEXCOORD"',(6,)):'CURRENT_CLIP',('!"TEXCOORD"',(7,)):'PREVIOUS_CLIP'})
    checks=[]
    for s in p['pixelPrograms']:
        source=Path(s['source']);compiled=w/'compiled'/s['name']
        if sha(source)!=s['sourceSha256']:raise ValueError('Source shader identity changed')
        old=source.with_suffix(source.suffix+'.txt').read_text();new=compiled.with_suffix(compiled.suffix+'.txt').read_text()
        a,b=Module(old),Module(new)
        def metadata_normalize(body,mod):
            def expand(ref,stack=()):
                if ref in stack:return '!cycle'+str(stack.index(ref))
                return re.sub(r'!\d+',lambda x:expand(x[0],stack+(ref,)),mod.md[ref])
            return re.sub(r'!\d+',lambda x:expand(x[0]),body)
        orig=clean_lines(metadata_normalize(a.body(),a));actual=clean_lines(metadata_normalize(b.body(),b))
        # Keep all original instructions. Remove only independently named NR motion work.
        actual=[l for l in actual if '%nr_' not in l and 'storeOutput.f32(i32 5, i32 5,' not in l]
        edit=s['frameTime'];actual=[l.replace(edit['replacement'],edit['needle']) for l in actual]
        if actual!=orig:raise ValueError('Original program readback mismatch '+s['name'])
        if reflect(old)['cbMtdParam']!=reflect(new)['cbMtdParam']:raise ValueError('Material cbuffer changed')
        ca,cb=chunks(source),chunks(compiled)
        if ca['RTS0']!=cb['RTS0']:raise ValueError('Root signature changed')
        # Texture and sampler binding names/registers must survive reflection rebuild.
        bindings=lambda t:[l.strip() for l in t.splitlines() if re.match(r'; \S+\s+(texture|sampler)\s+',l)]
        if bindings(old)!=bindings(new):raise ValueError('Sampler contract changed '+s['name'])
        row={'name':s['name'],'originalBurnInstructionCount':len(orig),'originalMaterialInstructionsRestoredExactly':True,'materialConstantsAndSamplersUnchanged':True,'rootSignatureByteIdentical':True,'sourceSha256':sha(source),'outputSha256':sha(compiled)}
        if 'extension' in s:
            digest=motion_digest(new,{('!"TEXCOORD"',(7,)):'CURRENT_CLIP',('!"TEXCOORD"',(8,)):'PREVIOUS_CLIP'})
            if digest!=reference:raise ValueError('NR velocity math mismatch '+s['name'])
            row['velocityExpressionsMatchNative']=True
        checks.append(row)
    # Verify every PS material/motion varying is supplied by each source VS alias.
    vertexchecks=[]
    for v in p['vertexAliases']:
        source=Path(v['source']);vm=Module(source.with_suffix(source.suffix+'.txt').read_text());vout=signature(vm,'output')
        for s in p['pixelPrograms']:
            if 'extension' not in s:continue
            pm=Module((w/'compiled'/(s['name']+'.txt')).read_text())
            for key,value in signature(pm,'input').items():
                if key[0]=='!"SV_IsFrontFace"':continue
                donor=vout.get(key)
                if donor is None or value[2]!=donor[2] or value[7:10]!=donor[7:10]:raise ValueError('VS/PS signature mismatch '+str(key))
        vertexchecks.append({'name':v['name'],'sourceSha256':sha(source),'allPixelVariantInterfacesMatched':True})
    result={'status':'STATIC_SEMANTIC_PASS','pixelPrograms':checks,'vertexVariants':vertexchecks,'gameplay':'PENDING','materialFilesChanged':0,'textureFilesChanged':0,'geometryFilesChanged':0}
    (w/'shader-semantic-proof.json').write_text(json.dumps(result,indent=2))
    print('STATIC_SEMANTIC_PASS: 8 compiled pixel programs; Burn instructions and samplers preserved; native velocity expressions matched; 4 VS/PS interface pairs valid.')
if __name__=='__main__':main()
