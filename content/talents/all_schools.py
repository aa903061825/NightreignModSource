"""Derive the school rows from a local NR regulation."""
from pathlib import Path
import hashlib, json, sys, subprocess

tools=Path(__file__).resolve().parents[2]/"tools"
D=Path(sys.argv[2]).resolve()
D.mkdir(parents=True, exist_ok=False)
head=Path(sys.argv[1]).resolve()
defs=Path(sys.argv[3]).resolve()
ins=tools/'InspectParamRows/bin/Release/net8.0/InspectParamRows.exe'
rates=[x+'AttackRate' for x in ('physics','magic','fire','thunder','dark')]
cats=['magicSubCategoryChange'+str(i) for i in range(1,4)]
groups=[[[2,13,11],[3,10,40],[8,5,7],[4,6,9],[12,19,39],[47,48,0]],
        [[24,26,22],[28,37,36],[25,21,33],[29,30,126],[23,20,27],[34,45,48]]]
paths=[[1263222,*range(1263224,1263229)],[1263223,*range(1263229,1263234)]]
old=list(range(1263200,1263215))
new=sorted(sum(paths,[]))
opts=[[n]+([1263214] if n==1263200 else []) for n in old[:14]]+paths
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def load(f):return json.loads(f.read_text('utf-8-sig'))
def save(f,x):f.write_text(json.dumps(x,ensure_ascii=False,indent=2),'utf-8')
def inspect(reg,table,stem,ids='*',fields=''):
 f=D/(stem+'.json')
 if not f.exists() or load(f)['regulationSha256'].lower()!=sha(reg):
  subprocess.run([ins,'nr',reg,defs,table,ids,f,*([fields] if fields else [])],check=True)
 data=load(f)
 assert data['regulationSha256'].lower()==sha(reg) and data['param']==table
 return [(r['id'],r.get('name',''),{c['internalName']:c['value'] for c in r['cells']}) for r in data['rows']]
def table(*args):
 rows=inspect(*args)
 result={i:r for i,n,r in rows}
 assert len(result)==len(rows)
 return result
def fmt(lst):return ','.join(map(str,lst))
def run():
 base=sha(head)
 print('HEAD',base)
 mg=inspect(head,'Magic','before-full')
 names={i:n for i,n,r in mg}
 magic={i:r for i,n,r in mg}
 sp=table(head,'SpEffectParam','before-sp',fmt(old))
 mt=inspect(head,'MagicTableParam','base-mt','*','magicId,chanceWeight')
 pools={r['magicId'] for _,_,r in mt if r['chanceWeight']>0}
 bullets=table(head,'Bullet','bullets','*','atkId_Bullet,HitBulletID,intervalCreateBulletId')
 atk=table(head,'AtkParam_Pc','atk','*',fmt(['subCategory'+str(j) for j in range(1,6)]))
 # Include the ordinary native incantation 7300 even without a weighted pool.
 playable=(pools & magic.keys())|{7300}
 excluded=set(magic)-playable
 assert excluded=={90,8100,8101,999999999,*range(1263590,1263594),*range(8000,8004),*range(8010,8016),*range(8020,8024)},excluded
 assert all(magic[i]['spEffectCategory']==3+magic[i]['ezStateBehaviorType'] in (3,4) for i in playable)
 assert not any(48 in r.values() for r in atk.values())
 assert all(48 not in (r['subCategory1'],r['subCategory2']) for r in magic.values())
 sp_filters=inspect(head,'SpEffectParam','base-sp','*',fmt(cats+['magParamChange','miracleParamChange']+rates+['isDisableNetSync']))
 assert not any(48 in [r[f] for f in cats] or i in new for i,n,r in sp_filters)
 ops=[]
 expected={}
 for k in range(2):
  src=1263200+7*k
  for j,(id,tags) in enumerate(zip(paths[k],groups[k])):
   changes=dict(zip(cats,tags))|dict.fromkeys(rates,1.12)
   expected[id]=sp[src]|changes
   ops.append(dict(type='cloneMatchingRow',targetParam='SpEffectParam',sourceParam='SpEffectParam',sourceRowId=src,
     sourceFieldMatches={'magParamChange':1-k,'miracleParamChange':k,'isDisableNetSync':0,'magicSubCategoryChange1':[6,22][k]},
     targetRowId=id,targetRowName='夜咒 '+['全知学派','全能信仰'][k]+f' +12% ({j+1}/6)',insertion='after-target-id-group',fieldOverrides=changes))
 patches=sorted(i for i in playable if magic[i]['subCategory1']==136 and magic[i]['subCategory2']==0)
 assert len(patches)==25
 for id in patches:
  oldFields={'subCategory1':136,'subCategory2':0}
  ops.extend([dict(type='removeRow',targetParam='Magic',rowId=id,expectedFields=oldFields),
   dict(type='cloneMatchingRow',targetParam='Magic',sourceParam='Magic',sourceRowId=id,sourceFieldMatches=oldFields,targetRowId=id,
        insertion='after-target-id-group',fieldOverrides={'subCategory2':48})])
 save(D/'all_schools.json',dict(operations=ops))
run()
