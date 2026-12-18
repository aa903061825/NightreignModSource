"""Verify the actual compiled bounded vertical normal projection, not source text."""
import math,re,struct

def literal(s):
    return struct.unpack('>d',bytes.fromhex(s[2:]))[0] if s.startswith('0x') else float(s)

def verify_vector(body,outputs,relaxation):
    defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^  (%\w+) = (.+)$',body,re.M)}
    def match(a,p):
        m=re.fullmatch(p,defs.get(a,''))
        if not m:raise ValueError('Face normal compiled graph differs at '+a)
        return m
    def mul(a):return match(a,r'fmul(?: fast)? float (\S+), (\S+)').groups()
    def normalize(v):
        if len(v)!=3:raise ValueError('Face normal vector extent differs')
        raw=[];inv=[]
        for a in v:
            p=mul(a)
            q=[x for x in p if re.fullmatch(r'call float @dx.op.unary.f32\(i32 25, float %\w+\)',defs.get(x,''))]
            if len(q)!=1:raise ValueError('Face normal rsqrt differs')
            inv.append(q[0]);raw.append(p[1] if p[0]==q[0] else p[0])
        if len(set(inv))!=1:raise ValueError('Face normal normalization is not shared')
        dot=match(inv[0],r'call float @dx.op.unary.f32\(i32 25, float (%\w+)\)')[1]
        args=match(dot,r'call float @dx.op.dot3.f32\(i32 55, (.+)\)')[1].split(', ')
        if args!=['float '+a for a in raw+raw]:raise ValueError('Face normal length graph differs')
        return raw
    raw=normalize(outputs);n=[];up=[];scales=[]
    for a in raw:
        left,right=match(a,r'fsub(?: fast)? float (%\w+), (%\w+)').groups();n.append(left)
        pair=mul(right)
        scale=[x for x in pair if re.fullmatch(r'fmul(?: fast)? float %\w+, (?:0x[\dA-Fa-f]+|[\d.+e-]+)',defs.get(x,''))]
        if len(scale)!=1:raise ValueError('Face normal projection scale differs')
        scales.append(scale[0]);up.append(pair[1] if pair[0]==scale[0] else pair[0])
    if len(set(scales))!=1:raise ValueError('Face normal projection is not shared')
    dot,factor=match(scales[0],r'fmul(?: fast)? float (%\w+), (\S+)').groups()
    expected=struct.unpack('<f',struct.pack('<f',relaxation))[0]
    if not math.isfinite(expected) or not 0<expected<=.85 or literal(factor)!=expected:raise ValueError('Face normal relaxation literal differs')
    args=match(dot,r'call float @dx.op.dot3.f32\(i32 55, (.+)\)')[1].split(', ')
    if args!=['float '+a for a in n+up]:raise ValueError('Face normal projection dot differs')
    normalize(n)
    before=[];fallback=[];blocks=[]
    for a in up:
        value,block,f,other=match(a,r'phi float \[ (%\w+), (%\w+) \], \[ (\S+), (%\w+) \]').groups()
        before.append(value);fallback.append(literal(f));blocks.append((block,other))
    if fallback!=[0,1,0] or len(set(blocks))!=1:raise ValueError('Face normal up fallback differs')
    matrix=normalize(before)
    handles=[]
    for a in matrix:
        cb=match(a,r'extractvalue %dx.types.CBufRet.f32 (%\w+), 1')[1]
        handles.append(match(cb,r'call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32\(i32 59, %dx.types.Handle (%\w+), i32 %\w+\)')[1])
    if len(set(handles))!=1:raise ValueError('Face up matrix handle differs')
    match(handles[0],r'call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 \d+, i32 4, i1 false\)')
    return dict(revision='face-vertical-relaxation-v1',verticalRelaxation=expected,minimumLength=1-expected,
        normalSources=n,upSources=up,rawSources=raw,projectionScale=scales[0],outputSources=outputs,
        nativeInstanceRegister=4,nativeUpMatrixLane=1,normalizationVerified=True)

def evaluate_vector(body,proof,n,up):
    # N and U stand for the separately verified unit-vector inputs. Execute
    # the actual compiled projection/normalization subgraph for numeric cases.
    defs={m[1]:m[2].split(';',1)[0].strip() for m in re.finditer(r'^  (%\w+) = (.+)$',body,re.M)}
    env=dict(zip(proof['normalSources'],n));env.update(zip(proof['upSources'],up))
    def value(a):
        if not a.startswith('%'):return literal(a)
        if a in env:return env[a]
        s=defs[a]
        m=re.fullmatch(r'(fmul|fsub)(?: fast)? float (\S+), (\S+)',s)
        if m:v=value(m[2])*value(m[3]) if m[1]=='fmul' else value(m[2])-value(m[3])
        else:
            m=re.fullmatch(r'call float @dx.op.dot3.f32\(i32 55, (.+)\)',s)
            if m:
                xs=[value(x.removeprefix('float ')) for x in m[1].split(', ')];v=sum(xs[i]*xs[i+3] for i in range(3))
            else:
                m=re.fullmatch(r'call float @dx.op.unary.f32\(i32 25, float (%\w+)\)',s)
                if not m:raise ValueError('Unsupported compiled normal operation')
                v=1/math.sqrt(value(m[1]))
        env[a]=v;return v
    return [value(a) for a in proof['outputSources']],[value(a) for a in proof['rawSources']]
