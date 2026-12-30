# 13 个动作文件里 47 个放特效事件（Type 96）的特效号改指本体私有号：每处只改 4 个字节
import json,struct,subprocess,hashlib,sys
from pathlib import Path
B=Path(__file__).resolve().parent
plan=json.loads((B/'redirect.json').read_text('utf-8'))
ev=plan['events'];I=plan['targets'];assert len(ev)==47
want=sorted({t[0] for t in ev});M={n:(B/'tae-src'/n).read_bytes() for n in want};assert len(M)==13
(B/'tae-src').mkdir(exist_ok=True);(B/'assets').mkdir(exist_ok=True);edits={}
for n in want:
    b=bytearray(M[n]);q=lambda o:struct.unpack_from('<q',b,o)[0];i4=lambda o:struct.unpack_from('<i',b,o)[0];tab=q(0x58);seen=set();k=0
    A={}
    for j in range(i4(0x54)): A.setdefault(q(tab+j*16),[]).append(q(tab+j*16+8))
    for _,a,e,ty,_,x in (t for t in ev if t[0]==n):
        assert len(A[a])==1,(n,a);eh=q(A[a][0]);d=q(eh+e*24+16);po=q(d+8);assert q(d)==96 and i4(po)==x and po not in seen;seen.add(po);struct.pack_into('<i',b,po,I[str(x)]);k+=1
    (B/'assets'/n).write_bytes(b);edits[n]={'actions':sorted({t[1] for t in ev if t[0]==n})};print(n,k,'events',len(edits[n]['actions']),'actions',sum(x!=y for x,y in zip(b,M[n])),'bytes differ')
(B/'tae-edits.json').write_text(json.dumps(edits));json.dump({n:hashlib.sha256(v).hexdigest() for n,v in M.items()},open(B/'tae-before.json','w'),indent=1)
