"""Regressions for source aliases and exact native field provenance."""
import copy,hashlib,json,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
import portkit as pk
from attack_links import check_attack_links
from native_field_authority import verify_native_fields
from test_sync import FakeReg

class NativeFieldTests(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory(prefix='portkit-authority-');self.root=Path(self.tmp.name);self.path=self.root/'base.bin';self.path.write_bytes(b'base')
  self.base=FakeReg({'SpEffectParam':[(106000,{'poizonAttackPower':30,'cycleOccurrenceSpEffectId':505,'physicsAttackRate':1})],'SwordArtsParam':[(100,{'atkParamId':200})]},self.path)
  self.cand=FakeReg({'SpEffectParam':[(12400,{'poizonAttackPower':55,'cycleOccurrenceSpEffectId':505,'physicsAttackRate':1})],'SwordArtsParam':[(12000,{'atkParamId':200})]})
  self.source=FakeReg({'SpEffectParam':[(55,{'poizonAttackPower':55,'cycleOccurrenceSpEffectId':505})],'SwordArtsParam':[(100,{'iconId':8})]})
  self.map={'params':{'SpEffectParam':{'55':12400},'SwordArtsParam':{'100':12000}},'nativeFieldAuthority':{'schema':'EldenNR.PortKit.NativeFieldAuthority.v1','baseSha256':hashlib.sha256(b'base').hexdigest(),'records':[{'kind':'native-ailment-seed','table':'SpEffectParam','targetId':12400,'sourceId':55,'donorRowId':106000,'fields':['cycleOccurrenceSpEffectId']},{'kind':'native-column','table':'SwordArtsParam','targetId':12000,'sourceId':100,'donorRowId':100,'fields':['atkParamId']}]}}
 def tearDown(self):self.tmp.cleanup()
 def check(self):
  r=pk.Report();v=verify_native_fields(pk,self.cand,self.base,self.source,self.map,r);return v,r
 def test_exact_native_seed_and_target_only_column(self):
  v,r=self.check();self.assertEqual(r.count('FAIL'),0);self.assertEqual(len(v),2)
 def test_stale_base_rejected(self):
  self.path.write_bytes(b'changed');v,r=self.check();self.assertFalse(v);self.assertGreater(r.count('FAIL'),0)
 def test_clone_extra_effect_rejected(self):
  self.cand.get('SpEffectParam',12400)['cells']['physicsAttackRate']=1.1
  v,r=self.check();self.assertNotIn(('SpEffectParam',12400,'cycleOccurrenceSpEffectId'),v);self.assertGreater(r.count('FAIL'),0)
 def test_wrong_mapping_rejected(self):
  self.map['params']['SpEffectParam']['55']=12401;v,r=self.check();self.assertGreater(r.count('FAIL'),0)
 def test_native_column_present_in_source_is_not_exempt(self):
  self.source.get('SwordArtsParam',100)['cells']['atkParamId']=200
  v,r=self.check();self.assertNotIn(('SwordArtsParam',12000,'atkParamId'),v);self.assertGreater(r.count('FAIL'),0)
 def test_changed_native_reference_rejected(self):
  self.cand.get('SwordArtsParam',12000)['cells']['atkParamId']=201
  v,r=self.check();self.assertGreater(r.count('FAIL'),0)

 def test_unknown_authority_kind_rejected(self):
  self.map['nativeFieldAuthority']['records'][0]['kind']='unverified'
  v,r=self.check();self.assertGreater(r.count('FAIL'),0)

class SourceAliasTests(unittest.TestCase):
 def setUp(self):
  self.tmp=tempfile.TemporaryDirectory(prefix='portkit-alias-');self.root=Path(self.tmp.name)
  source=self.root/'source.bin';source.write_bytes(b'source');tae=self.root/'a1001.tae';tae.write_bytes(b'tae')
  self.idmap=self.root/'idmap.json';self.mapping={'params':{'BehaviorParam_PC':{'101400152':111400152},'AtkParam_Pc':{'1400152':12470017}}};self.idmap.write_text(json.dumps(self.mapping))
  dump={'Schema':'EldenNR.TaeEventDumpTool.Tae.v1','Input':{'Path':str(tae),'Sha256':hashlib.sha256(b'tae').hexdigest()},'Tae':{'Animations':[{'ID':30000,'Events':[{'Type':1,'Index':0,'Parameters':{'AttackType':0,'Source':0,'BehaviorJudgeID':152}}]}]}}
  (self.root/'dump.json').write_text(json.dumps(dump))
  self.manifest={'schema':'EldenNR.PortKit.DirectWeaponAttackLinks.v1','entries':[{'weaponId':14000000,'sourceRoot':14000000,'eventDump':'dump.json','animations':[30000]}],'sourceAliasAuthority':{'game':'er','regulation':str(source),'sha256':hashlib.sha256(b'source').hexdigest(),'idmap':'idmap.json','idmapSha256':hashlib.sha256(self.idmap.read_bytes()).hexdigest()}}
  self.source=FakeReg({'EquipParamWeapon':[(14000000,{'behaviorVariationId':1400})],'BehaviorParam_PC':[(101400152,{'variationId':1400,'behaviorJudgeId':150,'refType':0,'refId':1400152})]})
  self.cand=FakeReg({'EquipParamWeapon':[(14000000,{'behaviorVariationId':11400})],'BehaviorParam_PC':[(111400152,{'variationId':11400,'behaviorJudgeId':150,'refType':0,'refId':12470017})],'AtkParam_Pc':[(12470017,{})]})
 def tearDown(self):self.tmp.cleanup()
 def check(self):
  path=self.root/'links.json';path.write_text(json.dumps(self.manifest));r=pk.Report()
  with patch.object(pk,'Regulation',return_value=self.source):check_attack_links(self.cand,r,path)
  return r
 def test_source_bound_alias_passes(self):
  r=self.check();self.assertEqual(r.count('FAIL'),0);self.assertEqual(r.items[-1]['sourceVerifiedAliases'],1)
 def test_without_source_authority_alias_fails(self):
  del self.manifest['sourceAliasAuthority'];self.assertGreater(self.check().count('FAIL'),0)
 def test_mixed_global_domain_requires_explicit_scope(self):
  dump=json.loads((self.root/'dump.json').read_text());dump['Tae']['Animations'][0]['Events'].append({'Type':1,'Index':1,'Parameters':{'AttackType':0,'Source':0,'BehaviorJudgeID':6402}});(self.root/'dump.json').write_text(json.dumps(dump))
  self.assertGreater(self.check().count('FAIL'),0)
  self.manifest['entries'][0]['judgeDomain']='variation-relative';self.assertEqual(self.check().count('FAIL'),0)
 def test_unknown_judge_domain_rejected(self):
  self.manifest['entries'][0]['judgeDomain']='anything'
  with self.assertRaises(ValueError):self.check()
 def test_changed_alias_index_fails(self):
  self.cand.get('BehaviorParam_PC',111400152)['cells']['behaviorJudgeId']=151;self.assertGreater(self.check().count('FAIL'),0)
 def test_wrong_variation_fails(self):
  self.cand.get('BehaviorParam_PC',111400152)['cells']['variationId']=11401;self.assertGreater(self.check().count('FAIL'),0)
 def test_wrong_type_fails(self):
  self.cand.get('BehaviorParam_PC',111400152)['cells']['refType']=1;self.assertGreater(self.check().count('FAIL'),0)
 def test_wrong_attack_mapping_fails(self):
  self.cand.get('BehaviorParam_PC',111400152)['cells']['refId']=12470018;self.assertGreater(self.check().count('FAIL'),0)
 def test_stale_source_fails(self):
  Path(self.manifest['sourceAliasAuthority']['regulation']).write_bytes(b'changed');self.assertGreater(self.check().count('FAIL'),0)
 def test_stale_idmap_fails(self):
  self.idmap.write_text('{}');self.assertGreater(self.check().count('FAIL'),0)
 def test_missing_actual_attack_fails(self):
  del self.cand.rows[('AtkParam_Pc',12470017)];self.assertGreater(self.check().count('FAIL'),0)

if __name__=='__main__':unittest.main()
class SourceAbsentTests(unittest.TestCase):
 def setUp(self):
  SourceAliasTests.setUp(self)
  self.source.get('EquipParamWeapon',14000000)['cells']['wepmotionCategory']=30
  self.source.rows[('BehaviorParam_PC',101400000)]=[{'id':101400000,'cells':dict(variationId=1400,behaviorJudgeId=0,refType=0,refId=1400000)}]
  self.cand.rows[('BehaviorParam_PC',111400000)]=[{'id':111400000,'cells':dict(variationId=11400,behaviorJudgeId=0,refType=0,refId=12470000)}]
  self.mapping['params']['BehaviorParam_PC']['101400000']=111400000
  self.mapping['params']['AtkParam_Pc']['1400000']=12470000
  self.bind_map()
  dump=json.loads((self.root/'dump.json').read_text());dump['Tae']['Animations'][0]['Events'][0]['Parameters']['BehaviorJudgeID']=1;(self.root/'dump.json').write_text(json.dumps(dump))
  self.manifest['entries'][0].update(sourceAbsentFallback=True,judgeDomain='variation-relative')
 def bind_map(self):
  self.idmap.write_text(json.dumps(self.mapping));self.manifest['sourceAliasAuthority']['idmapSha256']=hashlib.sha256(self.idmap.read_bytes()).hexdigest()
 def tearDown(self):SourceAliasTests.tearDown(self)
 def check(self):return SourceAliasTests.check(self)
 def test_frozen_source_both_variants_absent_preserves_native_fallback(self):
  r=self.check();self.assertEqual(r.count('FAIL'),0);self.assertEqual(r.count('WARN'),1)
 def test_source_row_present_cannot_be_waived(self):
  self.source.rows[('BehaviorParam_PC',101400001)]=[{'cells':dict(variationId=1400,behaviorJudgeId=1,refType=0,refId=1400000)}];self.assertGreater(self.check().count('FAIL'),0)
 def test_unbound_anchor_map_rejected(self):
  self.mapping['params']['BehaviorParam_PC']['101400000']=111401000;self.bind_map();self.assertGreater(self.check().count('FAIL'),0)
 def test_missing_candidate_anchor_rejected(self):
  del self.cand.rows[('BehaviorParam_PC',111400000)];self.assertGreater(self.check().count('FAIL'),0)
 def test_wrong_candidate_variation_rejected(self):
  self.cand.get('EquipParamWeapon',14000000)['cells']['behaviorVariationId']=11401;self.assertGreater(self.check().count('FAIL'),0)
 def test_unsupported_source_motion_rejected(self):
  self.source.get('EquipParamWeapon',14000000)['cells']['wepmotionCategory']=27;self.assertGreater(self.check().count('FAIL'),0)
 def test_missing_source_authority_rejected(self):
  del self.manifest['sourceAliasAuthority'];self.assertGreater(self.check().count('FAIL'),0)
 def test_missing_explicit_scope_rejected(self):
  del self.manifest['entries'][0]['sourceAbsentFallback'];self.assertGreater(self.check().count('FAIL'),0)
 def test_changed_source_hash_rejected(self):
  Path(self.manifest['sourceAliasAuthority']['regulation']).write_bytes(b'changed');self.assertGreater(self.check().count('FAIL'),0)

