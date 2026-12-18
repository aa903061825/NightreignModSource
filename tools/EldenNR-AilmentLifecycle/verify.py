import argparse,json
from pathlib import Path
p=argparse.ArgumentParser()
for n in ('before','after','contract','apply-report','output'):p.add_argument('--'+n,type=Path,required=True)
a=p.parse_args()
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
b=read(a.before);n=read(a.after);c=read(a.contract);audit=read(a.apply_report)['audit']
assert b['inputSha256']==c['inputSha256']
before={r['id']:r for r in b['rows']};after={r['id']:r for r in n['rows']}
assert len(after)==len(n['rows'])==len(before)+len(c['mapping'])
for rid,r in before.items():
 assert after[rid]['name']==r['name']
 assert after[rid]['fields']=={**r['fields'],**c['changes'].get(str(rid),{})},rid
for m in c['mapping']:
 source=m['source'];enemy=m['enemy'];f=after[source]['fields'];g=after[enemy]['fields']
 assert g==before[source]['fields'],enemy
 assert f['stateInfo']==m['state']
 assert f['spCategory']==(10004 if m['state']==2 else 10005)
 assert f['effectEndurance']>0 and f['motionInterval']<99 and f['replaceSpEffectId']==-1
 assert f['iconId']==-1 and f['spEffectTextId_1']==-1 and f['eraseOnBonfireRecover']==1
 assert not f['disablePoison'] and not f['disableDisease']
for rid,state in ((9909431,2),(9909441,5)):
 f=after[rid]['fields'];assert f['stateInfo']==state and f['spCategory']==10 and f['eraseOnBonfireRecover']==1
 assert f['poizonAttackPower']==f['diseaseAttackPower']==0
for rid,state,field in ((7500202,2,'invocationConditionsStateChange1'),(97761000,5,'invocationConditionsStateChange1'),(7260000,2,'enemyStateInfoTrigger'),(7260300,5,'enemyStateInfoTrigger')):
 assert after[rid]['fields'][field]==state
assert audit['unchangedMemberCount']==251
result={'status':'PASS','nativePlayerInputs':len(c['mapping']),'enemyCopiesExact':True,'allOtherFieldsExact':True,'untouchedParamMembers':251,'sha256':n['inputSha256'],'gameplayVerified':False}
a.output.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
