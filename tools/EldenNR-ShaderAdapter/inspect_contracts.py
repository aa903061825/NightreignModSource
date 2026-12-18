from pathlib import Path
import re,json


def reflect(text):
    out={}; current=None
    for line in text.splitlines():
        m=re.fullmatch(r'; cbuffer\s*(\w*)\s*',line)
        if m:
            current=m[1] or None
            if current:out[current]={}
            continue
        # Structured-resource reflection follows the last cbuffer. Its member
        # offsets belong to a different GPU resource, never to that cbuffer.
        # A stripped-name cbuffer must also end the preceding named scope.
        if line == '; }' or line.startswith(('; Resource Bindings:', '; Resource bind info for')):current=None
        if current:
            m=re.fullmatch(r';\s+(?:(column_major|row_major)\s+)?((?:float|uint|int|bool)(?:\d(?:x\d)?)?)\s+(\w+)(?:\[(\d+)\])?;\s*; Offset:\s*(\d+).*',line)
            if m:
                major,typ,name,count,off=m.groups();dims=re.search(r'(\d)(?:x(\d))?$',typ)
                sz=4 if not dims else (int(dims[2])*16 if dims[2] and major=='column_major' else int(dims[1])*16 if dims[2] else int(dims[1])*4)
                if count:sz=((sz+15)//16)*16*int(count)
                out[current][name]=(int(off),sz,typ,count)
    return out

def used(text):
    bindings={m.group(2):m.group(1) for m in re.finditer(r'^; (\w+)\s+cbuffer\s+NA\s+NA\s+CB\d+\s+cb(\d+)\s+1\s*$',text,re.M)}
    handles={m.group(1):bindings[m.group(2)] for m in re.finditer(r'  (%[-A-Za-z$._0-9]+) = call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 \d+, i32 (\d+), i1 false\)',text)}
    refs=reflect(text);report=[]
    for m in re.finditer(r'  (%[-A-Za-z$._0-9]+) = call %dx.types.CBufRet.(f32|i32) @dx.op.cbufferLoadLegacy.\w+\(i32 59, %dx.types.Handle (%[-A-Za-z$._0-9]+), i32 ([^\)]+)\)',text):
        out,kind,h,reg=m.groups();cb=handles[h]
        if not reg.isdigit():report.append({'cb':cb,'dynamic':reg});continue
        components=re.findall(r'extractvalue %dx.types.CBufRet.'+kind+' '+re.escape(out)+r', (\d)',text)
        for comp in sorted(set(components)):
            off=int(reg)*16+int(comp)*4
            fs=[(name,val) for name,val in refs[cb].items() if val[0]<=off<val[0]+val[1]]
            report.append({'cb':cb,'offset':off,'field':fs[0][0] if len(fs)==1 else str(fs),'inField':off-fs[0][1][0] if len(fs)==1 else 0})
    return report

