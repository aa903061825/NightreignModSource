"""Decode the audited Unity 202012090 D3D11 parameter blob and merge common data.

Every record is bounds checked and serialization must reproduce its exact bytes.
Bindings include textures AND CB records; treating the latter as textures loses
the UnityPerMaterial slot. Unknown wrapper/binding/field layouts are rejected.
"""
from __future__ import annotations
import struct

class ParameterError(ValueError): pass

class Reader:
    def __init__(self,b):self.b=b;self.at=0
    def ints(self,n):
        if self.at+n*4>len(self.b):raise ParameterError('Truncated parameter record')
        v=struct.unpack_from('<'+'I'*n,self.b,self.at);self.at+=4*n;return v
    def string(self,empty=False):
        n=self.ints(1)[0]
        if not (0<=n<=512 if empty else 0<n<=512) or self.at+n>len(self.b):raise ParameterError('Invalid parameter name length')
        b=self.b[self.at:self.at+n];self.at=(self.at+n+3)&~3
        if self.at>len(self.b) or any(x<32 or x>126 for x in b):raise ParameterError('Invalid parameter name')
        return b.decode('ascii')

def encode(p):
    def s(v):
        b=v.encode('ascii');return struct.pack('<I',len(b))+b+b'\0'*((-len(b))%4)
    out=struct.pack('<II',0x0c0a75ba,len(p['buffers']))
    for c in p['buffers']:
        out+=s(c['name'])+struct.pack('<I',c['size'])
        for key in ['vectors','matrices']:
            out+=struct.pack('<I',len(c[key]))
            for v in c[key]:out+=s(v['name'])+struct.pack('<6I',*v['raw'])
    out+=struct.pack('<I',len(p['bindings']))
    for v in p['bindings']:out+=s(v['name'])+struct.pack('<'+'I'*len(v['raw']),*v['raw'])
    return out

def parse(raw):
    r=Reader(raw);magic,buffer_count=r.ints(2)
    if magic!=0x0c0a75ba or not 1<=buffer_count<=32:raise ParameterError('Unsupported Unity parameter header')
    buffers=[]
    for _ in range(buffer_count):
        c=dict(name=r.string(empty=True),size=r.ints(1)[0],vectors=[],matrices=[])
        if c['size']>65536:raise ParameterError('Buffer exceeds D3D11 limit')
        for key in ['vectors','matrices']:
            count=r.ints(1)[0]
            if count>2048:raise ParameterError('Too many parameter fields')
            for _ in range(count):
                name=r.string();v=list(r.ints(6));typ,rows,dim,arr,extra,offset=v
                if typ not in [0,1,2] or not 1<=dim<=4 or rows not in [1,2,3,4] or offset%4 or offset>=c['size']:
                    raise ParameterError('Unsupported parameter field descriptor')
                c[key].append(dict(name=name,type=typ,rows=rows,dim=dim,arraySize=arr,offset=offset,raw=v))
        buffers.append(c)
    count=r.ints(1)[0]
    if count>128:raise ParameterError('Binding count exceeds audited bound')
    bindings=[]
    for _ in range(count):
        name=r.string();kind=r.ints(1)[0]
        if kind==0:v=[kind,*r.ints(3)]
        elif kind==1:v=[kind,*r.ints(2)]
        else:raise ParameterError('Unsupported binding kind')
        bindings.append(dict(name=name,raw=v,kind='texture' if kind==0 else 'buffer',index=v[1],sampler=v[2] if kind==0 else None))
    if r.at!=len(raw):raise ParameterError('Binding section does not consume entry')
    result=dict(buffers=buffers,bindings=bindings)
    if encode(result)!=raw:raise ParameterError('Parameter inverse differs from exact source bytes')
    return result

def merge(interface,raw):
    p=parse(raw);names={x['Value']:x['Key'] for x in interface['names']};common=interface['common'];buffers={};bindings={};textures={}
    for c in common['m_ConstantBuffers']:
        name=names[c['m_NameIndex']];fields=[]
        for key,matrix in [('m_VectorParams',False),('m_MatrixParams',True)]:
            for v in c[key]:fields.append(dict(name=names[v['m_NameIndex']],offset=v['m_Index'],type=v['m_Type'],dim=v.get('m_Dim',4),rows=v.get('m_RowCount',1),arraySize=v['m_ArraySize'],matrix=matrix))
        buffers[name]=dict(name=name,size=c['m_Size'],fields=fields)
    for v in common['m_ConstantBufferBindings']:bindings[names[v['m_NameIndex']]]=v['m_Index']
    for v in common['m_TextureParams']:
        textures[v['m_Index']]=dict(name=names[v['m_NameIndex']],index=v['m_Index'],sampler=v['m_SamplerIndex'],dim=v['m_Dim'])
    for c in p['buffers']:
        dst=buffers.setdefault(c['name'],dict(name=c['name'],size=c['size'],fields=[]));dst['size']=max(dst['size'],c['size'])
        byname={v['name']:v for v in dst['fields']}
        for key in ['vectors','matrices']:
            for v in c[key]:
                val={k:v[k] for k in ['name','offset','type','dim','rows','arraySize']};val['matrix']=key=='matrices' or v['rows']>1
                if v['name'] in byname and byname[v['name']]!=val:raise ParameterError('Conflicting common/variant field '+v['name'])
                if v['name'] not in byname:dst['fields'].append(val);byname[v['name']]=val
    for v in p['bindings']:
        if v['kind']=='buffer':
            if v['name'] in bindings and bindings[v['name']]!=v['index']:raise ParameterError('Conflicting buffer slot')
            bindings[v['name']]=v['index']
        else:
            val=dict(name=v['name'],index=v['index'],sampler=v['sampler'],dim=v['raw'][3])
            if v['index'] in textures and textures[v['index']]['name']!=v['name']:raise ParameterError('Conflicting texture slot')
            textures[v['index']]=val
    for name,slot in bindings.items():
        if name not in buffers:raise ParameterError('Bound constant buffer has no field definition')
        buffers[name]['slot']=slot
    return dict(buffers=sorted([v for v in buffers.values() if 'slot' in v],key=lambda c:c['slot']),textures=sorted(textures.values(),key=lambda t:t['index']),blobInverseExact=True)
