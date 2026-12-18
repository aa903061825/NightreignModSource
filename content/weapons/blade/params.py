from ids import *
# PortRead exports all occurrences. The relevant donors have unique IDs.
tables=read('rows')['params']
index={table:{r['id']:r['cells'] for r in info['rows']} for table,info in tables.items()}
def cells(p,i):return index[p][i]
wp={i:c for i,c in index['EquipParamWeapon'].items() if 3140000 <= i < 3150000 and c['behaviorVariationId']==314 and c['swordArtsParamId']==1014}
assert len(wp)==16

rows=[]
def delta(p,idx,fields,donor=None,name=None):
 c=cells(p,idx if donor is None else donor)
 changes=[dict(field=k,before=c[k],after=v) for k,v in fields.items() if c[k]!=v]
 x=dict(table=p,rowId=idx,occurrence=0,operation='modified',fields=changes)
 if donor is not None:
  x.update(operation='added',donor=str(reg),donorRowId=donor,donorOccurrence=0,afterName=name or f'Rykard {idx}')
 else:assert changes
 rows.append(x)
# Retain both original healing branches. The second listener is the native Marais kill listener.
SP='SpEffectParam'; AP='AttachEffectParam'; BP='BehaviorParam_PC'
delta(SP,HP-2,dict(applyIdOnGetSoul=HP-1),8982400,'Rykard / personal kill')
delta(SP,HP-1,dict(replaceSpEffectId=HP,vfxId=-1),8982401,'Rykard / advance after 100 ms')
assert not any(v['categoryPriority']==18 and v['spCategory']==204 for v in index[SP].values())
assert HP+100 not in index[SP] and DRAIN not in index[SP]
for i in range(100):
 b=cells(SP,8988200+i)
 assert (b['spCategory'],b['categoryPriority'],b['isDisableNetSync'],b['dontDeleteOnDead'],b['saveCategory'])==(204,5,0,0,10)
 fields={k:1 for k in ('physicsAttackRate','magicAttackRate','fireAttackRate','thunderAttackRate','darkAttackRate')}
 fields.update(categoryPriority=18,maxHpRate=(200+i+1)/200)
 delta(SP,HP+i,fields,8988200+i,'Rykard / HP '+str(i+1))
aemap={9031400:AE,**{99900063+i:AE+i+1 for i in range(9)}}
occupied=set()
for old,new in aemap.items():
 c=cells(AP,old)
 assert c['passiveSpEffectId_1']==8980300 and c['permanentSpEffectId']==-1
 mods=dict(attachTextId=AE,statusIconId=20006,permanentSpEffectId=HP)
 free=next((k for k in ['passiveSpEffectId_2','passiveSpEffectId_3'] if c[k]==-1),None)
 if free:mods[free]=HP-2
 else:occupied.add(old)
 delta(AP,new,mods,old,'Rykard / blessing '+str(old))
for k,c in wp.items():
 old=c['attachEffectId']
 assert c['behaviorVariationId']==314 and c['swordArtsParamId']==1014
 mods=dict(attachEffectId=aemap[old])
 if old in occupied:
  assert c['residentSpEffectId1']==-1
  mods.update(residentSpEffectId1=HP-2)
 delta('EquipParamWeapon',int(k),mods)
# No weapon or hero variation owned these judge suffixes in table 9. Missing V314 -> native empty shot.
B=index[BP]
for j in [9707,9710,9711]:
 assert j not in read('judges') and not any(int(k)//100000000==9 and int(k)%1000==j%1000 for k in B)
assert not any(v['heroBehaviorVariationID']==314 for v in index['EquipParamWeapon'].values())
for i,ref in [(900000707,-1),(900314707,BU+44),(900000710,-1),(900314710,BU+58),(900000711,-1),(900314711,BU+59)]:
 delta(BP,i,dict(variationId=i//1000%100000,behaviorJudgeId=i%1000,refId=ref,stamina=0,consumeSA=0),300314903,'Rykard / judge '+str(i))
delta(BP,300314900,dict(refId=BU))
chain=[2030,2031,2032,2033,*range(4150,4160)]
# A private drain on the charged and guard-counter chains only.
assert cells(SP,1565)['changeHpRate']==-10 and cells(SP,1565)['changeHpPoint']==-150
delta(SP,DRAIN,dict(changeHpRate=-3,changeHpPoint=-45),1565,'Rykard / charged and guard counter drain 30 percent')
for j,old in enumerate(chain):
 c=cells('Bullet',old)
 assert (c['atkId_Bullet'],c['spEffectId0'],c['spEffectId1'],c['spEffectId2'],c['isUseSharedHitList'])==(300314902,1565,1566,0,1)
 for start,attack,label in [(BU+44,AT+1,'charged'),(BU+59,AT+2,'counter')]:
  delta('Bullet',start+j,dict(atkId_Bullet=attack,spEffectId2=HP-4,HitBulletID=start+1+j if j<13 else -1,spEffectId0=DRAIN),old,f'Rykard / {label} flame {j}')
atkc=cells('AtkParam_Pc',300314902)
coeffs={k:round(atkc[k]*.60) for k in ['atkFireCorrection','atkStamCorrection','guardAtkRateCorrection','guardBreakCorrection','ultimateChargeCorrection','reviveDamageCorrection']}
assert list(coeffs.values())==[306,126,300,60,216,216]
assert atkc['subCategory1']==112
for attack,tag,label in [(AT+1,100,'charged'),(AT+2,103,'counter')]:
 delta('AtkParam_Pc',attack,dict(**coeffs,subCategory1=tag,atkSuperArmorCorrection=0,atkSuperArmor=0),300314902,f'Rykard / {label} flame damage')
# Direct, opponent-only pulse. saAttackPowerRate multiplies even flat AtkParam poise.
delta(SP,HP-4,dict(changeSaPoint=5,isSubSaUseMultiplayCorrect=0,effectTargetSelf=0,effectTargetFriend=0,effectTargetFriendlyTarget=0,effectTargetSelfTarget=0),127,'Rykard / hit target only / 5 stance')
# The recipient is the shooter. Both simulations evaluate the V314 lookup before the two timed cues.
delta('Bullet',BU+58,dict(spEffectIDForShooter=HP-3,isPenetrateChr=1,isPenetrateObj=1,isPenetrateMap=1),2190600,'Rykard / start swing VFX')
# Field delta of the neutral ignition marker, relative to this base.
expected = dict(effectEndurance=2,stateInfo=2389,effectTargetFriend=1,bCurrHPIndependeMaxHP=1,isDisableNetSync=0)
assert all(cells(SP,8972161)[k]==v for k,v in expected.items())
delta(SP,HP-3,dict(effectEndurance=0.2,stateInfo=31947,effectTargetFriend=0,bCurrHPIndependeMaxHP=0,isDisableNetSync=1),8972161,'Rykard / ignition state for TAE 96 and 129')
def full_flame():
 for j,old in enumerate(chain):
  c=cells('Bullet',old);idx=BU+j
  assert c['HitBulletID']==(chain[j+1] if j<13 else -1)
  mods=dict(HitBulletID=idx+1 if j+1<len(chain) else -1)
  if j%2==0:
   # Scale the complete displacement function including gravity; keep the link times.
   for key in ['dist','initVellocity','maxVellocity','minVellocity','gravityInRange','gravityOutRange']:
    if c[key]>0:mods[key]=round(c[key]*1.25,6)
  else:mods['sfxId_Bullet']=fxmap[c['sfxId_Bullet']]
  for key in ['hitRadius','hitRadiusMax']:
   if c[key]>0:mods[key]=round(c[key]*1.25,6)
  delta('Bullet',idx,mods,old,'Rykard / flame '+str(j))
# Independent native homing chains and delayed residual flame. No staff, sorcery tags, frost cure or on-hit drain.
for j in range(6):
 old=10483000+j;c=cells('Bullet',old)
 mods=dict(sfxId_Bullet=fxmap[c['sfxId_Bullet']],atkId_Bullet=AT if j==5 else 1,spEffectIDForShooter=0,
           HitBulletID=BU+38+j+1 if c['HitBulletID']>0 else -1,intervalCreateBulletId=BU+41 if j<3 else -1,
           dmgHitRecordLifeTime=10,isUseSharedHitList=1)
 for key in ['hitRadius','hitRadiusMax']:
  if c[key]>0:mods[key]=round(c[key]*.6,6)
 if j<3:
  # Acquire once on the root. Delay steering, not acquisition. Keep the inherited enemy on both children.
  mods.update(life=(.25,.75,2.0)[j],initVellocity=8,minVellocity=8,maxVellocity=8,
              homingAngle=(0,80,220)[j],homingBeginDist=(2.0,.1,.1)[j],isEnableAutoHoming=1,
              shootAngleXZ=0,shootAngleYMaxRandom=0,numShoot=1)
  if j==0:mods.update(intervalCreateTimeMin=.2,intervalCreateTimeMax=.2)
 if j==5:mods['spEffectId0']=-1
 delta('Bullet',BU+38+j,mods,old,'Rykard / lesser rancor '+str(j))
def skill(fire):
 assert type(fire)==int and fire>0
 full_flame()
 delta(BP,300314903,dict(refId=BU+38))
 delta('AtkParam_Pc',AT,dict(atkFireCorrection=fire,atkStamCorrection=35,guardAtkRateCorrection=83,guardBreakCorrection=17,
  atkSuperArmorCorrection=60,ultimateChargeCorrection=45,reviveDamageCorrection=45,knockbackDist=.3,dmgLevel=1,spEffectId0=-1),
  300314902,'Rykard / lesser rancor explosion')
 used={(x['table'],x['rowId']) for x in rows if x['operation']=='added'}
 assert not any(retired(x['table'],x['rowId']) for x in rows)
 assert len(rows)==191 and len({(r['table'],r['rowId']) for r in rows})==191
 assert all(i not in index[t] for t,i in used)
 assert sum(any(f['field']=='spEffectId0' and f['after']==DRAIN for f in r['fields']) for r in rows)==28
 vsave('param-plan',rows)
