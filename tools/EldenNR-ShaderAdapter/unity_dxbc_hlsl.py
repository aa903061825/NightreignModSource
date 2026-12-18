"""Bounded DXBC pixel instruction translation to auditable HLSL.

Registers retain uint bits, all hex literals survive exactly, and every source
instruction has one trace entry. Unsupported opcodes/resource kinds fail. This
module preserves arithmetic; native scene/vertex/pass binding is a separate ABI.
"""
from __future__ import annotations
import argparse,hashlib,json,re
from pathlib import Path

def split_args(text):
    """Split DXBC operands without splitting vector literals or register subscripts."""
    fields, depth, start = [], 0, 0
    for index, char in enumerate(text):
        if char in '([':
            depth += 1
        elif char in ')]':
            depth -= 1
        elif char == ',' and depth == 0:
            fields.append(text[start:index].strip())
            start = index + 1
    fields.append(text[start:].strip())
    return fields

class TranslationError(ValueError):pass

class Translator:
    def __init__(self,text):
        self.text=text;self.trace=[]
        if not re.search(r'^ps_[45]_0$',text,re.M):raise TranslationError('Only inspected ps_4_0/ps_5_0 inputs supported')
        self.buffers={int(s):int(n) for s,n in re.findall(r'dcl_constantbuffer CB(\d+)\[(\d+)\]',text)}
        self.inputs={int(s):mask or 'xyzw' for s,mask in re.findall(r'dcl_input_ps(?:_sgv|_siv)? [^\n]*?v(\d+)\.([xyzw]+)',text)}
        self.textures=sorted(set(map(int,re.findall(r'dcl_resource_texture2d \(float,float,float,float\) t(\d+)',text))))
        self.samplers=sorted(set(map(int,re.findall(r'dcl_sampler s(\d+), mode_default',text))))
        self.outputs=sorted(set(map(int,re.findall(r'dcl_output o(\d+)\.',text))))
        for line in text.splitlines():
            if line.startswith('dcl_resource') and 'dcl_resource_texture2d (float,float,float,float)' not in line:raise TranslationError('Unsupported resource declaration: '+line)
        if not self.outputs:raise TranslationError('No pixel outputs')
    def raw(self,s,integer=False):
        neg=s.startswith('-');s=s[1:] if neg else s
        absolute=s.startswith('|') and s.endswith('|');s=s[1:-1] if absolute else s
        if s.startswith('l('):
            vals=split_args(s[2:-1]);nums=[]
            for v in vals:
                if re.fullmatch(r'0x[0-9a-fA-F]{8}',v):nums.append(int(v,16))
                elif re.fullmatch(r'-?\d+',v):nums.append(int(v)&0xffffffff)
                else:raise TranslationError('Non-exact literal; use hex disassembly: '+v)
            if len(nums)==1:nums*=4
            if len(nums)!=4:raise TranslationError('Unsupported literal extent')
            out='uint4('+','.join(f'0x{n:08x}u' for n in nums)+')'
        else:
            m=re.fullmatch(r'(r\d+|v\d+|o\d+|cb\d+\[[^]]+\])(?:\.([xyzw]+))?',s)
            if not m:raise TranslationError('Unsupported operand: '+s)
            name,sw=m.groups()
            if name.startswith('cb'):
                cb,idx=re.fullmatch(r'cb(\d+)\[([^]]+)\]',name).groups()
                if idx.isdigit():expr=idx
                else:
                    dyn=re.fullmatch(r'(r\d+\.[xyzw]) \+ (\d+)',idx)
                    if not dyn:raise TranslationError('Unsupported buffer address '+idx)
                    expr=f'int(({self.raw(dyn[1],True)}).x)+{dyn[2]}'
                name=f'getcb{cb}({expr})'
            if sw:
                if len(sw)==1:sw*=4
                if len(sw)!=4:raise TranslationError('Unsupported source swizzle '+s)
                name+='.'+sw
            out=name
        if neg and integer:
            if absolute:raise TranslationError('Integer absolute modifier')
            return 'asuint(-asint('+out+'))'
        if neg or absolute:
            v='asfloat('+out+')'
            if absolute:v='abs('+v+')'
            if neg:v='-'+v
            return 'asuint('+v+')'
        return out
    def f(self,s):return 'asfloat('+self.raw(s)+')'
    def assign(self,dst,value):
        if dst=='null':return ''
        m=re.fullmatch(r'(r\d+|o\d+)(?:\.([xyzw]+))?',dst)
        if not m:raise TranslationError('Unsupported destination: '+dst)
        name,mask=m.groups();mask=mask or 'xyzw'
        return f'{name}.{mask}=({value}).{mask};'
    def translate(self):
        result=[];depth=[]
        for ordinal,line in enumerate(self.text.splitlines()):
            source=line.strip()
            if not source or source.startswith('//') or source.startswith('dcl_') or source.startswith('ps_'):continue
            op,_,rest=source.partition(' ');base=op.split('(')[0].removesuffix('_sat').replace('_indexable','');sat=op.endswith('_sat');a=split_args(rest) if rest else []
            emitted=[]
            if base in ['if_nz','if_z','breakc_nz','breakc_z','discard_nz','discard_z']:
                test='('+self.raw(a[0])+').x'+('!=0u' if base.endswith('_nz') else '==0u')
                if base.startswith('if_'):emitted=['if('+test+'){'];depth.append('if')
                elif base.startswith('break'):emitted=['if('+test+')break;']
                else:emitted=['if('+test+')discard;']
            elif base=='else':
                if not depth or depth[-1]!='if':raise TranslationError('Unmatched else')
                emitted=['}else{']
            elif base in ['endif','endloop']:
                if not depth or depth.pop()!=('if' if base=='endif' else 'loop'):raise TranslationError('Unbalanced source control flow')
                emitted=['}']
            elif base=='loop':emitted=['[loop] while(true){'];depth.append('loop')
            elif base=='break':emitted=['break;']
            elif base=='ret':emitted=['return makeSourceOutputs('+','.join('o'+str(i) for i in self.outputs)+');']
            elif base=='sincos':
                emitted=[self.assign(a[0],'asuint(sin('+self.f(a[2])+'))'),self.assign(a[1],'asuint(cos('+self.f(a[2])+'))')]
            elif base in ['udiv','imul']:
                x,y=self.raw(a[2],True),self.raw(a[3],True)
                if base=='imul':
                    if a[0]!='null':raise TranslationError('High multiplication product is unsupported')
                    emitted=[self.assign(a[1],x+'*'+y)]
                else:
                    emitted=[self.assign(a[0],f'divBits({x},{y})'),self.assign(a[1],f'modBits({x},{y})')]
            else:
                if not a:raise TranslationError('Missing operands: '+source)
                f=[self.f(x) for x in a[1:]] if base not in ['sample','sample_l','sample_b','sample_d'] else []
                value=None
                if base=='mov':value=self.raw(a[1])
                elif base=='movc':value='chooseBits('+','.join(self.raw(x) for x in a[1:])+')'
                elif base in ['add','mul','div']:value=f'asuint({f[0]}'+dict(add='+',mul='*',div='/')[base]+f[1]+')'
                elif base=='mad':value='asuint(mad('+','.join(f)+'))'
                elif base in ['min','max']:value='asuint('+base+'('+','.join(f)+'))'
                elif base in ['dp2','dp3','dp4']:
                    mask='xyzw'[:int(base[-1])];value=f'asuint((dot(({f[0]}).{mask},({f[1]}).{mask})).xxxx)'
                elif base in ['rsq','sqrt','log','exp','frc','round_ni','round_ne','round_z','rcp','deriv_rtx','deriv_rty','deriv_rtx_coarse','deriv_rty_coarse','deriv_rtx_fine','deriv_rty_fine']:
                    fn=dict(rsq='rsqrt',log='log2',exp='exp2',frc='frac',round_ni='floor',round_ne='round',round_z='trunc',deriv_rtx='ddx',deriv_rty='ddy',deriv_rtx_coarse='ddx_coarse',deriv_rty_coarse='ddy_coarse',deriv_rtx_fine='ddx_fine',deriv_rty_fine='ddy_fine').get(base,base)
                    value=f'asuint({fn}({f[0]}))'
                elif base in ['lt','ge','eq','ne','ieq','ine','ige','ilt','ult','uge']:
                    cmp=dict(lt='<',ge='>=',eq='==',ne='!=',ieq='==',ine='!=',ige='>=',ilt='<',ult='<',uge='>=')[base]
                    operands=[('asint('+self.raw(x,True)+')' if base.startswith('i') else self.raw(x,True)) for x in a[1:]] if base.startswith(('i','u')) else f
                    value=f'boolBits({operands[0]}{cmp}{operands[1]})'
                elif base in ['and','or','xor','ishl','ushr','ishr','iadd','imad','ineg','not']:
                    v=[self.raw(x,True) for x in a[1:]]
                    if base in ['and','or','xor','iadd']:value='('+v[0]+dict(and_='&',or_='|',xor='^',iadd='+').get(base+'_' if base in ['and','or'] else base)+v[1]+')'
                    elif base=='imad':value='('+v[0]+'*'+v[1]+'+'+v[2]+')'
                    elif base=='ineg':value='asuint(-asint('+v[0]+'))'
                    elif base=='not':value='(~'+v[0]+')'
                    elif base=='ishr':value='asuint(asint('+v[0]+')>>('+v[1]+'&31u))'
                    else:value='('+v[0]+('<<' if base=='ishl' else '>>')+'('+v[1]+'&31u))'
                elif base in ['itof','utof']:value='asuint(float4('+('asint('+self.raw(a[1],True)+')' if base=='itof' else self.raw(a[1],True))+'))'
                elif base in ['ftoi','ftou']:value='asuint('+('int4' if base=='ftoi' else 'uint4')+'('+self.f(a[1])+'))'
                elif base in ['sample','sample_l','sample_b','sample_d']:
                    tm=re.fullmatch(r't(\d+)(?:\.([xyzw]+))?',a[2]);sm=re.fullmatch(r's(\d+)',a[3])
                    if not tm or not sm:raise TranslationError('Unsupported sample operands')
                    t,sw=tm.groups();s=sm[1];uv='('+self.f(a[1])+').xy'
                    fn=dict(sample='Sample',sample_l='SampleLevel',sample_b='SampleBias',sample_d='SampleGrad')[base]
                    extra=''
                    if base in ['sample_l','sample_b']:extra=',('+self.f(a[4])+').x'
                    if base=='sample_d':extra=',('+self.f(a[4])+').xy,('+self.f(a[5])+').xy'
                    value=f'asuint(t{t}.{fn}(s{s},{uv}{extra})'+('.'+sw if sw else '')+')'
                if value is None:raise TranslationError('Unsupported source instruction: '+source)
                if sat:value='asuint(saturate(asfloat('+value+')))'
                emitted=[self.assign(a[0],value)]
            result+=['// '+source,*[x for x in emitted if x]]
            self.trace.append(dict(line=ordinal+1,opcode=base,source=source,emitted=[x for x in emitted if x]))
        if depth:raise TranslationError('Unterminated source control flow')
        temp_match=re.search(r'dcl_temps (\d+)',self.text);temps=int(temp_match[1]) if temp_match else 0;args=','.join('uint4 v'+str(i) for i in sorted(self.inputs))
        helpers=['uint4 boolBits(bool4 x){return uint4(x)*0xffffffffu;}',
                 'uint4 chooseBits(uint4 c,uint4 a,uint4 b){return uint4(c.x?a.x:b.x,c.y?a.y:b.y,c.z?a.z:b.z,c.w?a.w:b.w);}',
                 'uint4 divBits(uint4 a,uint4 b){return uint4(b.x?a.x/b.x:0xffffffffu,b.y?a.y/b.y:0xffffffffu,b.z?a.z/b.z:0xffffffffu,b.w?a.w/b.w:0xffffffffu);}',
                 'uint4 modBits(uint4 a,uint4 b){return uint4(b.x?a.x%b.x:0xffffffffu,b.y?a.y%b.y:0xffffffffu,b.z?a.z%b.z:0xffffffffu,b.w?a.w%b.w:0xffffffffu);}',
                 'struct SourceOutputs {'+''.join('uint4 o'+str(i)+';' for i in self.outputs)+'};',
                 'SourceOutputs makeSourceOutputs('+','.join('uint4 o'+str(i) for i in self.outputs)+'){SourceOutputs s;'+''.join(f's.o{i}=o{i};' for i in self.outputs)+'return s;}',
                 'SourceOutputs sourcePixel('+args+'){',
                 ''.join('uint4 r'+str(i)+'=0;' for i in range(temps)),
                 ''.join('uint4 o'+str(i)+'=0;' for i in self.outputs)]
        return '\n'.join(helpers+result+['}'])+'\n'
    def standalone(self,body):
        # Exact source ABI for compiler/GPU comparison. It is deliberately not
        # labelled as a Nightreign shader, whose bindings need another bridge.
        declarations=[]
        for s,n in self.buffers.items():declarations += [f'cbuffer SourceCB{s}:register(b{s}){{uint4 cb{s}[{n}];}};',f'uint4 getcb{s}(int i){{return cb{s}[i];}}']
        for t in self.textures:declarations.append(f'Texture2D<float4> t{t}:register(t{t});')
        for s in self.samplers:declarations.append(f'SamplerState s{s}:register(s{s});')
        declarations.append('struct SourceInput{')
        front=set(map(int,re.findall(r'dcl_input_ps_sgv constant v(\d+)\.x, is_front_face',self.text)))
        for i in sorted(self.inputs):declarations.append(f'bool v{i}:SV_IsFrontFace;' if i in front else f'float4 v{i}:SV_Position;' if i==0 else f'float4 v{i}:TEXCOORD{i-1};')
        declarations += ['};','struct SourceTarget{'+''.join(f'float4 o{i}:SV_Target{i};' for i in self.outputs)+'};']
        args=','.join(f'(input.v{i}?0xffffffffu:0u).xxxx' if i in front else 'asuint(input.v'+str(i)+')' for i in sorted(self.inputs))
        entry='SourceTarget main(SourceInput input){SourceOutputs s=sourcePixel('+args+');SourceTarget o;'+''.join(f'o.o{i}=asfloat(s.o{i});' for i in self.outputs)+'return o;}'
        return '\n'.join(declarations)+ '\n'+body+'\n'+entry+'\n'

def main():
    p=argparse.ArgumentParser();p.add_argument('--input',type=Path,required=True);p.add_argument('--output',type=Path,required=True);a=p.parse_args()
    if a.output.exists():raise FileExistsError('Use fresh output')
    t=Translator(a.input.read_text(encoding='utf8'));body=t.translate();code=t.standalone(body);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_text(code,encoding='utf8')
    a.output.with_suffix('.trace.json').write_text(json.dumps(dict(state='PIXEL_ARITHMETIC_TRANSLATED_NATIVE_BRIDGE_REQUIRED',input=str(a.input),sourceSha256=hashlib.sha256(a.input.read_bytes()).hexdigest(),outputSha256=hashlib.sha256(a.output.read_bytes()).hexdigest(),buffers=t.buffers,textures=t.textures,samplers=t.samplers,inputs=t.inputs,outputs=t.outputs,trace=t.trace),indent=2),encoding='utf8')
    print('SOURCE_PIXEL_TRANSLATED',len(t.trace),'instructions')
if __name__=='__main__':main()
