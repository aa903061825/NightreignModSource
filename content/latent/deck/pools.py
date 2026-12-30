import sys,json,collections
from pathlib import Path
sys.stdout.reconfigure(encoding='utf-8')
W=Path(__file__).resolve().parent
tables=json.loads(Path(sys.argv[1]).read_text('utf-8-sig'))['params']
rs=tables['ItemTableParam']['rows']
P=[4200100,4200200,4200220,4200300,4200600,4200680,16511000,16511001,16511002,4299030,4299040,4299050]
G={r['id']:r['cells'] for r in tables['EquipParamGoods']['rows'] if 8000000<=r['id']<10000000}
out={}
for r in rs:
    c=r['cells']
    if r['id'] in P: out.setdefault(r['id'],[]).append(c)
for p in P:
    q=[c for c in out[p] if c['itemCategory']==1 and 8000000<=c['itemId']<10000000 and c['chanceWeight']>0]
    print(p,'rows',len(out[p]),'cards',len({c['itemId'] for c in q}),'rarity',dict(collections.Counter(G[i]['rarity'] for i in {c['itemId'] for c in q} if i in G)),'weights',dict(collections.Counter(c['chanceWeight'] for c in q).most_common(5)),'class',dict(collections.Counter(c.get('onlyForClass') for c in q)))
json.dump({'pools':out,'rarity':{i:G[i]['rarity'] for i in G}},open(W/'pools.json','w'),default=str)
