"""Hash-locked append-only editor for FromSoftware action *NameId.txt tables.

Existing bytes/encoding and IDs are retained; only Num and declared new ASCII
entries change. This does not assign graph-local Havok event/state/variable IDs.
"""
from pathlib import Path
import argparse,hashlib,json,re,os

def sha(b):return hashlib.sha256(b).hexdigest()

def parse(raw):
    counts=list(re.finditer(rb'(?m)^[ \t]*Num[ \t]*=[ \t]*(\d+)[ \t]*\r?$',raw))
    if len(counts)!=1:raise ValueError('Num declaration missing or ambiguous')
    rows=[]
    for line in raw.splitlines():
        line=line.strip()
        if not line or line.startswith(b'#') or re.fullmatch(rb'Num\s*=\s*\d+',line):continue
        m=re.fullmatch(rb'(\d+)\s*=\s*"([ -!#-~]+)"',line)
        if not m:raise ValueError('Unsupported NameId table line')
        rows.append((int(m[1]),m[2].decode('ascii')))
    count=int(counts[0][1])
    if [i for i,n in rows]!=list(range(1,count+1)):raise ValueError('IDs must be contiguous 1..Num in source order')
    if len({n for i,n in rows})!=len(rows):raise ValueError('Duplicate NameId name')
    return counts[0],rows

def run(config,output,report):
    c=json.loads(Path(config).read_text(encoding='utf-8-sig'));source=Path(c['input']);raw=source.read_bytes()
    if c['schema']!='EldenNR.NameIdAppend.v1':raise ValueError('Unsupported schema')
    if sha(raw)!=c['expectedInputSha256']:raise ValueError('Input identity differs')
    output=Path(output);report=Path(report)
    if output.resolve()==source.resolve() or output.exists() or Path(str(output)+'.pending').exists():raise ValueError('Output exists or is in-place')
    count,rows=parse(raw)
    if len(rows)!=c['expectedCount']:raise ValueError('Source count differs')
    additions=[(r['id'],r['name']) for r in c['entries']]
    if not additions or [i for i,n in additions]!=list(range(len(rows)+1,len(rows)+len(additions)+1)):raise ValueError('New IDs must append consecutively')
    names={n for i,n in rows}
    for i,n in additions:
        if not isinstance(n,str) or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',n):raise ValueError('New name must be an ASCII identifier')
        if n in names:raise ValueError('Name already registered')
        names.add(n)
    updated=raw[:count.start(1)]+str(len(rows)+len(additions)).encode('ascii')+raw[count.end(1):]
    newline=b'\r\n' if b'\r\n' in raw else b'\n'
    prefix=updated if updated.endswith(newline) else updated+newline
    result=prefix+b''.join(f'{i:<4} = "{n}"'.encode('ascii')+newline for i,n in additions)
    _,check=parse(result)
    if check!=rows+additions:raise ValueError('Planned NameId semantics differ')
    output.parent.mkdir(parents=True,exist_ok=True);temp=Path(str(output)+'.pending');temp.write_bytes(result)
    reread=temp.read_bytes()
    if reread!=result or parse(reread)[1]!=rows+additions:raise ValueError('Serialized readback differs')
    if source.read_bytes()!=raw:raise ValueError('Source changed during operation')
    os.replace(temp,output)
    data=dict(status='NAME_ID_APPEND_READBACK_PASS',input=str(source),inputSha256=sha(raw),output=str(output),outputSha256=sha(result),sourceCount=len(rows),outputCount=len(check),appended=[dict(id=i,name=n) for i,n in additions],originalIdsNamesAndNonCountBytesPreserved=True,gameplayVerified=False)
    report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(data,indent=2),encoding='utf-8')
    print(json.dumps(dict(status=data['status'],sourceCount=len(rows),appended=len(additions),outputSha256=data['outputSha256'])))

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--config',required=True,type=Path);p.add_argument('--output',required=True,type=Path);p.add_argument('--report',required=True,type=Path);a=p.parse_args();run(a.config,a.output,a.report)
