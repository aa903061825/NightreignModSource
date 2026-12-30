import json,re,sys,collections
from pathlib import Path
sys.stdout.reconfigure(encoding='utf-8'); W=Path(__file__).resolve().parent; J=W.parents[2]/'native'
d=json.load(open(W/'pools.json')); R={int(k):v for k,v in d['rarity'].items()}
T={}
for l in (J/'Abyss/src/training_catalog.generated.h').read_text('utf-8').splitlines():
    m=re.match(r'\s*\{(\d+)u, (\d+)u, (\d+), "((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"',l)
    if m: T[int(m[1])]=(m[4],m[5].replace('\\n',' '))
spec=json.loads((W/'categories.json').read_text('utf8'))
C={int(k):v for k,v in spec['types'].items()};C.update({i:191 for i in spec['stat']})
N=['近战','远程','技艺与绝招','异常状态','生存','额外特效','大狗','跳跃']; H=['通用','追踪者','守护者','铁之眼','女爵','无赖','复仇者','隐士','执行者','学者','送葬者']
hero=collections.defaultdict(set); where=collections.defaultdict(set)
for p,rs in d['pools'].items():
    for c in rs:
        i=c['itemId']
        if c['itemCategory']==1 and 8000000<=i<10000000 and c['chanceWeight']>0: hero[i].add(c['onlyForClass']); where[i].add(int(p))
out=[]
for i in sorted(where,key=lambda i:({1:0,2:1,9:2,3:3}.get(R.get(i),4),i)):
    c=C.get(i,0); out.append([i,{1:'蓝',2:'紫',3:'金',9:'红'}.get(R.get(i),'?'),*T.get(i,('?','?')),'能力值' if c==191 else '/'.join(n for k,n in enumerate(N) if c>>k&1),','.join(H[h] if h<len(H) else str(h) for h in sorted(hero[i]))])
(W/'cards.tsv').write_text('\n'.join('\t'.join(map(str,r)) for r in out),'utf-8')
print(len(out),collections.Counter(r[1] for r in out),'没名字',[r[0] for r in out if r[2]=='?'])
for h in range(1,11):
    k=lambda p:len({c['itemId'] for c in d['pools'][str(p)] if c['itemCategory']==1 and 8000000<=c['itemId']<10000000 and c['chanceWeight']>0 and c['onlyForClass'] in (0,h)})
    print(H[h],{p:k(p) for p in (4200100,4200200,4200300,4200600,4200680)}, '紫红金合计',sum(1 for i in where if R.get(i) in (2,3,9) and hero[i]&{0,h}))
for r in out: print(*r[:3],r[3][:60],r[4],r[5],sep=' | ')
