"""Generate row operations from the skill card definition."""
import json
from pathlib import Path

spec = {'id': 8972260, 'flag': 19530086, 'pools': [4200200, 4200300, 4200680, 4200220, 16511001, 4299030, 4299050, 4200650]}
I,F=spec['id'],spec['flag']
rates=[x+'AttackRate' for x in ('physics','magic','fire','thunder','dark')]

def operations():
 ops=[];label='Character Skill Damage Based on Max HP'
 def new(t,src,fields,key=I,match=None):
  name=('[Permanent Buff (R)] ' if t=='EquipParamGoods' else '[Ability] ')+label
  op=dict(type='importRow',sourceParam=t,targetParam=t,sourceRowId=src,targetRowId=key,targetRowName=name,insertion='sorted-by-id',fieldOverrides=fields)
  if match:op.update(type='cloneMatchingRow',allowDuplicateTargetId=True,sourceFieldMatches=match,insertion='after-target-id-group')
  ops.append(op)
 new('EquipParamGoods',8972241,dict(iconId=20206,vagrantItemLotId=I,rarity=2))
 new('AttachEffectParam',8972033,dict(passiveSpEffectId_1=I,attachTextId=I,overrideBaseEffectId=I,overrideEffectId=I,isNumericEffect=0,displayPercentageSymbol=0,displayedModifierValue=0,statusIconId=22206))
 new('PermanentBuffParam',8972241,dict(spEffectId=I,iconId=21206))
 new('SpEffectParam',8972033,dict.fromkeys(rates,1.0)|dict(spEffectTextId_1=I,iconId=22206,spCategory=20,saveCategory=10,magicSubCategoryChange1=122,magicSubCategoryChange2=0,isDisableNetSync=0,eraseOnBonfireRecover=0,isContractSpEffectLife=0))
 for p in spec['pools']:
  new('ItemTableParam',p,dict(itemId=I,chanceWeight=100,quantity=1,onlyForClass=0,eventFlagId=F,unknown_6=-1,unknown_7=1),p,dict(itemId=8972033 if p==4200650 else 8972241))
 return ops

if __name__ == "__main__":
    plan = json.loads(Path(__file__).with_name("hp_skill.json").read_text("utf-8"))
    assert operations() == plan["operations"]
    print("HP skill", len(operations()))
