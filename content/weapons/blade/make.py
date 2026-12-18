RANCOR_FIRE_CORRECTION = 300
from params import *
skill(RANCOR_FIRE_CORRECTION)

purpose='亵渎圣剑·掠夺火焰与一只前射怨魂同时发出，保留满蓄力与防御反击烈火'
changes=[]
def push(name,p,kind,spec,reason):
 op='rykard-'+str(name)
 changes.append(dict(id=op,path=p,kind=kind,spec=spec,purpose=reason))
push('params','regulation.bin','PARAM_ROWS',dict(rows=rows),purpose)
for cat,actions in vread('actions').items():
 meta=read(cat+'/report')['Extracted'][0]
 push('tae-'+cat,CHR,'TAE_ACTIONS',dict(memberId=meta['ID'],memberName=meta['SourceFullName'],payload=str(V/'assets'/meta['Name']),actionFingerprintPolicy='FULL_EVENT_GROUP_LAYOUT_V2',beforeSha256=meta['Sha256'].lower(),preserveExactParameterBytes=True,actions=actions),'战技蓄火、挥落与怨魂分支' if cat=='814' else '满蓄力和防御反击在首次攻击判定发射一次，独立 V314 点火与声音')
for j,(old,new) in enumerate(fxmap.items()):
 for ext,off in [('fxr',0),('ffxreslist',400000)]:
  name=f'f{new:09}.{ext}'
  path=AS/name
  if (AS/'nested'/name).exists():path=AS/'nested'/name
  x=read('sfxbnd_commoneffects')[f'f{old:09}.{ext}']
  full=x['FullName'].replace(x['Name'],name)
  slot=SLOT+j+off
  push('sfx-'+str(slot),SFX,'BINDER_MEMBER',dict(memberId=slot,memberName=full,memberFlags=2,requireExactId=True,beforeSha256=None,acceptedSha256=sha(path),payload=str(path)),'拉卡德私有特效 '+name)

# Read actual preimages so CRLF or LF continues to match the source.
base_text=read('text')
for name,m in read('fmgs').items():
 if name.startswith('AttachEffect') and '_dlc' in name:continue
 txtId=AE if name.startswith('AttachEffect') else 1014
 before=base_text.get(name)
 if txtId==1014:assert before and '烈火' in before
 else:assert not before
 new={'AttachEffectName':'拉卡德的庇佑','AttachEffectInfo':'打倒敌人时，能恢复血量，血量上限也会逐渐提升\n蓄力攻击与防御反击时，能燃起亵渎火焰，朝前方释放烈火',
      'ArtsInfo':'燃起亵渎火焰，朝前方释放夺取血量的烈火与追踪敌人的怨魂；发动后暂时提高武器的火属性攻击力',
      'ArtsCaption':'高举圣剑，燃起亵渎火焰，再朝前方释放烈火的战技。火焰会夺取血量，同时放出追踪敌人的怨魂。\n发动后，暂时提高武器的火属性攻击力。'}[name.split('.')[0].replace('_dlc01','')]
 fr=dict(id=txtId,occurrence=0,beforeExists=bool(before),afterExists=True,before=before,after=new)
 push('fmg-'+str(m['ID']),MSG,'FMG_ROWS',dict(memberId=m['ID'],memberName=m['FullName'],preserveMemberOrder=True,rows=[fr]),'C 版 '+name)
assert len(changes)==28
vsave('effects',changes)
