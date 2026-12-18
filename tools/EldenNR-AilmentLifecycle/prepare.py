"""Build a native-player / stacked-enemy SpEffect delta from exact row exports."""
import argparse,hashlib,json,struct
from pathlib import Path
import pefile
p=argparse.ArgumentParser()
for n in ('current','historical','output','game'):p.add_argument('--'+n,required=True,type=Path)
p.add_argument('--first-id',type=int,required=True)
a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
def load(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def save(n,d):(a.output/n).write_text(json.dumps(d,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
c=load(a.current);h=load(a.historical);rows={r['id']:r for r in c['rows']};old={r['id']:r for r in h['rows']}
incoming=sorted((r for r in rows.values() if r['fields']['stateInfo'] in (2,5) and r['fields']['replaceSpEffectId'] in (9909430,9909440)),key=lambda r:r['id'])
assert incoming
ids=range(a.first_id,a.first_id+len(incoming));assert not set(ids)&rows.keys(),'ID collision in physical base'
life=('effectEndurance','motionInterval','changeHpRate','changeHpPoint','replaceSpEffectId')
ops=[];changes={};mapping=[]
for dst,r in zip(ids,incoming):
 rid=r['id'];f=r['fields'];state=f['stateInfo']
 assert max(f['poizonAttackPower'],f['diseaseAttackPower'])>0
 # New affinity/adaptor entries inherit the established ERR normal-poison/rot
 # lifecycle. Existing rows retain their own pre-stack strength and duration.
 src=old.get(rid,old[8810301 if state==2 else 8810401])
 assert src['fields']['stateInfo']==state and src['fields']['replaceSpEffectId']==-1
 overrides={k:src['fields'][k] for k in life}
 overrides.update(iconId=-1,spEffectTextId_1=-1,eraseOnBonfireRecover=1)
 assert not f['disablePoison'] and not f['disableDisease']
 changes[rid]={k:v for k,v in overrides.items() if f[k]!=v}
 # The immutable CLI input is the source for both clones, so the enemy copy
 # retains every current buildup/scaling/targeting field.
 ops.append(dict(type='cloneMatchingRow',targetParam='SpEffectParam',sourceRowId=rid,sourceFieldMatches={},targetRowId=dst,targetRowName=f'[AilmentLifecycle enemy] {rid}',insertion='after-target-id-group',fieldOverrides={}))
 mapping.append(dict(source=rid,enemy=dst,state=state,lifecycleSource=src['id'],historicalMatch=rid in old))
for rid,state in ((9909431,2),(9909441,5)):
 changes[rid]={'stateInfo':state,'eraseOnBonfireRecover':1}
for rid in (9909430,9909440):changes[rid]={'eraseOnBonfireRecover':1}
for rid in (6851301,8810361):
 # These self-poison inputs were already native and never used the stack
 # carrier. Retain their native lifecycle; remove the extra custom icon/text
 # that can advertise an inactive, newly queued buildup effect after cure.
 assert rows[rid]['fields']['stateInfo']==2 and rows[rid]['fields']['replaceSpEffectId']==-1
 changes[rid]={'iconId':-1,'spEffectTextId_1':-1,'eraseOnBonfireRecover':1}
for rid,fields in changes.items():
 ops.extend([dict(type='removeRow',targetParam='SpEffectParam',rowId=rid,expectedFields={k:rows[rid]['fields'][k] for k in fields}),dict(type='cloneMatchingRow',targetParam='SpEffectParam',sourceRowId=rid,sourceFieldMatches={},targetRowId=rid,insertion='after-target-id-group',fieldOverrides=fields)])
save('plan.json',dict(schemaVersion=2,conflictPolicy='error',expectedInputSha256=c['inputSha256'],operations=ops))
save('contract.json',dict(inputSha256=c['inputSha256'],historicalSha256=h['inputSha256'],mapping=mapping,changes=changes,generatedRange=[ids.start,ids.stop-1],gameplayVerified=False))
pe=pefile.PE(str(a.game),fast_load=True)
guards={n:(rva,pe.get_data(rva,16)) for n,rva in [('Apply',0x3db410),('Conflict',0x510b70),('Aux',0x42d110)]}
lines=['#pragma once','#include <cstdint>','struct AilmentMapping {int source; int enemy; int state;};','inline constexpr AilmentMapping kMappings[] = {']
lines += [f'  {{{x["source"]}, {x["enemy"]}, {x["state"]}}},' for x in mapping]
lines += ['};']
for name,(rva,data) in guards.items():
 lines += [f'inline constexpr uintptr_t k{name}Rva = 0x{rva:x};',f'inline constexpr unsigned char k{name}Bytes[] = {{'+','.join(hex(b) for b in data)+'};']
lines += ['inline constexpr uintptr_t kPlayerVtableRva=0x2c307f8;','inline constexpr uintptr_t kEnemyVtableRva=0x2c18120;']
for name,td in [('Player',0x3b58ff8),('Enemy',0x3b58f98)]:
 expected=f'.?AV{name}Ins@CS@@'.encode()+b'\0';assert pe.get_data(td+16,len(expected))==expected
 lines += [f'inline constexpr uintptr_t k{name}TypeNameRva=0x{td+16:x};']
# A call-free native routine can be exercised in a separate test process.
native=pe.get_data(0x510b70,0x5b)
lines += ['inline constexpr unsigned char kNativeConflict[] = {'+','.join(hex(b) for b in native)+'};']
lines += ['inline constexpr unsigned char kNativeAuxGate[] = {'+','.join(hex(b) for b in pe.get_data(0x42cd70,0xa2))+'};']
(a.output/'AilmentContract.generated.h').write_text('\n'.join(lines)+'\n',encoding='utf-8')
save('binary-abi.json',{'gameSha256':hashlib.sha256(a.game.read_bytes()).hexdigest(),'guards':{n:{'rva':hex(r),'bytes':b.hex()} for n,(r,b) in guards.items()},'actorRtti':{'PlayerIns':'0x2c307f8','EnemyIns':'0x2c18120'}})
print(json.dumps({'nativePlayerRows':len(incoming),'enemyCopies':len(mapping),'historicalRows':sum(x['historicalMatch'] for x in mapping),'range':[ids.start,ids.stop-1]}))
