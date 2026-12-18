import copy,unittest
import portkit as pk
from behavior_fallback_authority import verify_fallbacks
from test_sync import FakeReg

class SourceFallbackTests(unittest.TestCase):
 def setUp(self):
  b=dict(variationId=1400,behaviorJudgeId=150,refType=0,refId=1400152,stamina=150,category=1)
  self.source=FakeReg({'EquipParamWeapon':[(14000000,dict(behaviorVariationId=1400,wepmotionCategory=30)),(14510000,dict(behaviorVariationId=1421,wepmotionCategory=30)),(15000000,dict(behaviorVariationId=1500,wepmotionCategory=32))],'BehaviorParam_PC':[(101400152,b)],'AtkParam_Pc':[(1400152,{})]})
  c={**b,'variationId':11421,'refId':12470017,'stamina':15}
  self.candidate=FakeReg({'EquipParamWeapon':[(63020000,dict(behaviorVariationId=11421))],'BehaviorParam_PC':[(111421152,c)],'AtkParam_Pc':[(12470017,{})]})
  self.maps={('EquipParamWeapon',14510000):63020000,('AtkParam_Pc',1400152):12470017}
  self.records=[dict(targetRowId=111421152,sourceVariation=1421,sourceFallbackRowId=101400152,sourceFallbackVariation=1400,sourceWeaponId=14510000,sourceMotionCategory=30,judgeIndex=152,targetVariation=11421)]
 def check(self):
  r=pk.Report();v=verify_fallbacks(pk,self.candidate,self.source,self.maps,self.records,r);return v,r
 def test_exact_source_default_alias_and_cost_pass(self):
  v,r=self.check();self.assertEqual(v,{111421152});self.assertEqual(r.count('FAIL'),0)
 def test_source_override_cannot_be_replaced(self):
  self.source.rows[('BehaviorParam_PC',101421152)]=[{'cells':self.source.get('BehaviorParam_PC',101400152)['cells']}];self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_record_mutations_rejected(self):
  for field,value in [('targetRowId',111421151),('sourceVariation',1420),('sourceFallbackRowId',101400151),('sourceFallbackVariation',1500),('sourceWeaponId',14000000),('sourceMotionCategory',32),('judgeIndex',151),('targetVariation',11420)]:
   with self.subTest(field=field):
    old=self.records[0][field];self.records[0][field]=value;self.assertGreater(self.check()[1].count('FAIL'),0);self.records[0][field]=old
 def test_candidate_field_mutations_rejected(self):
  c=self.candidate.get('BehaviorParam_PC',111421152)['cells']
  for field,value in [('variationId',11420),('behaviorJudgeId',151),('refType',1),('refId',12470018),('stamina',150),('category',2)]:
   with self.subTest(field=field):
    old=c[field];c[field]=value;self.assertGreater(self.check()[1].count('FAIL'),0);c[field]=old
 def test_source_wrong_default_row_rejected(self):
  self.source.get('BehaviorParam_PC',101400152)['cells']['variationId']=1500;self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_missing_candidate_attack_rejected(self):
  del self.candidate.rows[('AtkParam_Pc',12470017)];self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_missing_source_attack_rejected(self):
  del self.source.rows[('AtkParam_Pc',1400152)];self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_duplicate_provenance_rejected(self):
  self.records.append(copy.deepcopy(self.records[0]));self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_bullet_fallback_typed_mapping(self):
  b=self.source.get('BehaviorParam_PC',101400152)['cells'];b.update(refType=1,refId=100);self.source.rows[('Bullet',100)]=[{'cells':{}}]
  c=self.candidate.get('BehaviorParam_PC',111421152)['cells'];c.update(refType=1,refId=12480000);self.candidate.rows[('Bullet',12480000)]=[{'cells':{}}];self.maps[('Bullet',100)]=12480000
  self.assertEqual(self.check()[1].count('FAIL'),0)
 def test_curved_floor_default_and_row_id_judge(self):
  b=dict(variationId=700,behaviorJudgeId=160,refType=0,refId=700162,stamina=150,category=1)
  self.source=FakeReg({'EquipParamWeapon':[(7160000,dict(behaviorVariationId=716,wepmotionCategory=28))],'BehaviorParam_PC':[(100700162,b)],'AtkParam_Pc':[(700162,{})]})
  self.candidate=FakeReg({'EquipParamWeapon':[(7160000,dict(behaviorVariationId=12532))],'BehaviorParam_PC':[(112532162,{**b,'variationId':12532,'refId':12470017,'stamina':15})],'AtkParam_Pc':[(12470017,{})]})
  self.maps={('EquipParamWeapon',7160000):7160000,('AtkParam_Pc',700162):12470017}
  self.records=[dict(targetRowId=112532162,sourceVariation=716,sourceFallbackRowId=100700162,sourceFallbackVariation=700,sourceWeaponId=7160000,sourceMotionCategory=28,judgeIndex=162,targetVariation=12532)]
  self.assertEqual(self.check()[1].count('FAIL'),0)
  del self.candidate.rows[('BehaviorParam_PC',112532162)]
  self.assertGreater(self.check()[1].count('FAIL'),0)
 def test_axe_floor_default_32_1500(self):
  b=dict(variationId=1500,behaviorJudgeId=150,refType=0,refId=1500152,stamina=150,category=1)
  self.source=FakeReg({'EquipParamWeapon':[(15510000,dict(behaviorVariationId=1521,wepmotionCategory=32))],'BehaviorParam_PC':[(101500152,b)],'AtkParam_Pc':[(1500152,{})]})
  self.candidate=FakeReg({'EquipParamWeapon':[(63020000,dict(behaviorVariationId=11521))],'BehaviorParam_PC':[(111521152,{**b,'variationId':11521,'refId':12470017,'stamina':15})],'AtkParam_Pc':[(12470017,{})]})
  self.maps={('EquipParamWeapon',15510000):63020000,('AtkParam_Pc',1500152):12470017}
  self.records=[dict(targetRowId=111521152,sourceVariation=1521,sourceFallbackRowId=101500152,sourceFallbackVariation=1500,sourceWeaponId=15510000,sourceMotionCategory=32,judgeIndex=152,targetVariation=11521)]
  self.assertEqual(self.check()[1].count('FAIL'),0)
if __name__=='__main__':unittest.main()

