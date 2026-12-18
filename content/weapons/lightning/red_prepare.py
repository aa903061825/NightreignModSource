from red_inputs import P,W,base,read,put
import hashlib, math, sys, subprocess
from pathlib import Path
sys.path.insert(0,str(P/'tools/HksSemanticAdapter'))
import HksSemanticAdapter as parser
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def effective(rel):
    return base / rel
starts=read(W/'ranges.json')

S,B,U,A=[starts[t] for t in ('SpEffectParam','BehaviorParam_PC','Bullet','AtkParam_Pc')]
assert S+47<2**24
warn,hit=U+48,U+49
reg=effective('regulation.bin')
bank='sfx/sfxbnd_c0000.ffxbnd.dcx'
fx=read(W/'fxr-delta.json')
assert [e['target'] for e in fx]==[42664000,42664001]
out=W/'parameters'
out.mkdir(exist_ok=True)
assets=out/'regulation.bin'
changes=[]; ids=[]; ops=[]; recipe=[]; points=[]
def change(oid,kind,path,spec,purpose,op='PATCH'):
    changes.append(dict(id=oid,purpose=purpose,batch=dict(kind=kind,physicalPath=path,spec=spec)))
def add(table,i,donor,label,consumer,**over):
    name='[CHDF Cragblade C1] '+label
    ops.append(dict(type='importRow',sourceRegulation=str(reg),sourceParam=table,targetParam=table,sourceRowId=donor,targetRowId=i,targetRowName=name,insertion='sorted-by-id',fieldOverrides=over))
    recipe.append(dict(table=table,rowId=i,occurrence=0,operation='added',donor=str(assets),donorOccurrence=0,afterName=name))
    ids.append(dict(type=table,id=i,physicalPath='regulation.bin',definitionOwner=f'PARAM:{table}:{i}',semanticName=name,consumers=[consumer],remappable=True))
for j in range(48):
    # A sunflower distribution approximates uniform area in the approved annulus.
    yaw=(round(137.50776405*j)+180)%360-180
    radius=round(math.sqrt(2.2**2+(8.5**2-2.2**2)*j/47),4)
    ang=math.radians(yaw)
    points.append(dict(sp=S+j,behavior=B+j,bullet=U+j,yaw=yaw,radius=radius,x=round(radius*math.sin(ang),5),z=round(radius*math.cos(ang),5)))
    add('SpEffectParam',S+j,12540217,f'One shot {j:02}', 'CHDFCragbladeTick',behaviorId=B+j)
    add('BehaviorParam_PC',B+j,846050000,f'Cast {j:02}',f'SpEffectParam:{S+j}',category=12,refId=U+j)
    vel=round(radius*5,4)
    add('Bullet',U+j,190830003,f'Ground {j:02} {radius}m {yaw}deg',f'BehaviorParam_PC:{B+j}',
        atkId_Bullet=1,life=0.2,lifeRandomRange=0,initVellocity=vel,maxVellocity=vel,minVellocity=vel,
        shootAngle=yaw,shootAngleYMaxRandom=0,hitRadius=0.15,isUseSharedHitList=0,HitBulletID=warn)
add('Bullet',warn,4520902,'Warning 0.85s',f'Bullet:{U}..{U+47}',atkId_Bullet=1,life=0.85,
    isUseSharedHitList=0,isEndlessHit=0,sfxPostureType=1,isIgnoreMoveStateIfHitWater=1,HitBulletID=hit)
add('Bullet',hit,4520903,'Strike 2m',f'Bullet:{warn}',atkId_Bullet=A,hitRadius=2,hitRadiusMax=2,
    isUseSharedHitList=0,isEndlessHit=0,sfxPostureType=1,isIgnoreMoveStateIfHitWater=1,seId_Bullet1=525532,dmgHitRecordLifeTime=1)
add('AtkParam_Pc',A,12069100,'Lightning 150 / stance 5',f'Bullet:{hit}',atkThun=150,atkThunCorrection=0,atkStamCorrection=0,atkSuperArmorCorrection=0)
assert len(ids)==147
for op in ops:
    i=op['targetRowId']-warn
    if op['targetParam']=='Bullet' and i in (0,1):op['fieldOverrides']['sfxId_Bullet']=fx[i]['target']
put(W/'trajectories.json',points)
put(W/'idmap.json',dict(schema='EldenNR.PortKit.IdMap.v1',params={'Bullet':{4520902:warn,4520903:hit}},external={'fxr':{645110:42664000,645111:42664001}},privateRows=starts,
    decisions={'AtkParam_Npc:4520900':f'Replace NPC hit with player-owned AtkParam_Pc:{A}, 150 flat lightning / 5 poise. No original row patch.'}))
cfg=dict(schemaVersion=2,conflictPolicy='error',expectedInputSha256=sha(reg),operations=ops)
if not (out/'apply.json').exists() or cfg!=read(out/'apply.json') or not assets.exists() or not (out/'made.sha').exists() or (out/'made.sha').read_text()!=sha(assets):
    put(out/'apply.json',cfg)
    cli=P/'tools/Nightreign-Regulation-CLI/dist/win-x64'
    with (out/'apply.log').open('wb') as log:
        subprocess.run([cli/'nr-regulation.exe','apply','--input',reg,'--output',assets,'--config',out/'apply.json','--schema-dir',cli/'schemas/NR/Defs','--report',out/'readback.json','--force'],check=True,stdout=log,stderr=subprocess.STDOUT)
    (out/'made.sha').write_text(sha(assets))
change('red-lightning','PARAM_ROWS','regulation.bin',dict(rows=recipe),'C1 private ground trajectories, warning, strike and player lightning damage','ADD')
def function(text,name):
    tk=parser.lex_hks(text)
    dec,_=parser.parse_function_declarations(tk,parser.validate_source_blocks(tk))
    d,=[e for e in dec if e['name']==name and e['parentFunctionId'] is None]
    return text[d['start']:d['end']]
hp='action/script/c0000.hks'
name='CHDFCragbladeTick'
before=function(effective(hp).read_text('utf-8-sig'),name)
assert before.endswith('\nend') and 'CHDFCragbladeState[9]' not in before
snippet=(W/'red_tick.lua.in').read_text('utf-8-sig').rstrip()
snippet=snippet.replace('@SP@',str(S)).replace('@POINTS@','\n'.join('            { %.5f, %.5f },'%(p['x'],p['z']) for p in points))
after=before[:-3]+snippet+'\nend'
assert function(after,name)==after
change('cragblade-tick','HKS_FUNCTIONS',hp,dict(functions=[dict(name=name,before=before,after=after)]),'Start a 9 s storm after frame 58')
fmg='msg/zhocn/item_dlc01.msgbnd.dcx'
inv=read(W/'item-inventory.json')
assert sha(effective(fmg))==inv['Input']['Sha256'].lower()
texts=read(W/'captions.json')
texts['ArtsInfo_dlc01.fmg:1026']=texts['ArtsInfo.fmg:1026']
texts['ArtsCaption_dlc01.fmg:1026']=texts['ArtsCaption.fmg:1026']
for m in inv['Members']:
    key=m['MemberName']+':1026'
    if key not in texts:continue
    old,=[r['Text'] for r in m['Rows'] if r['RowId']==1026]
    text=texts[key]
    rows=[dict(id=1026,occurrence=0,beforeExists=True,before=old,afterExists=True,after=text,allowNullPlaceholder=False)]
    change('zhocn-'+m['MemberName'].split('.')[0],'FMG_ROWS',fmg,dict(preserveMemberOrder=True,memberId=m['MemberId'],memberName=m['FullName'],rows=rows),''+key)

assert len(changes)==6 and {x['batch']['spec']['memberId'] for x in changes[2:]}=={43,45,407,408}


inventory=read(W/'inventory/members-c0000.json')
assert inventory['Binder']['Sha256'].lower()==sha(effective(bank))
used={m['ID'] for m in inventory['Members']}
for index,e in enumerate(fx):
    for ext,offset in [('fxr',0),('ffxreslist',400000)]:
        source,=[m for m in inventory['Members'] if m['Name']==f"f{e['id']:09}.{ext}"]
        member=99465+offset+index
        assert member not in used
        name=f"f{e['target']:09}.{ext}"
        path=W/'fxr-final'/name
        digest=sha(path)
        assert digest==e['resourceSha256' if offset else 'targetSha256']
        spec=dict(memberId=member,memberName=source['FullName'].replace(source['Name'],name),
                  memberFlags=source['Flags'],requireExactId=True,beforeSha256=None,
                  acceptedSha256=digest,payload=str(path))
        change('red-'+name,'BINDER_MEMBER',bank,spec,'Private C1 '+name)
assert len(changes)==10
put(W/'effects.json',dict(changes=changes))
