"""Focused tests for shared construction and mandatory delta policy."""
from __future__ import annotations
import copy
import unittest
import speffect_markers as m

class SharedMarkerTests(unittest.TestCase):
    def setUp(self):
        self.catalog = m.validate_catalog(m.load(m.CATALOG))
        self.entry = self.catalog['markers'][0]
        self.rid = self.entry['id']
        self.row = {'id':self.rid,'cells':m.marker_cells(self.entry['semanticKey'],self.catalog)}
    def test_factory_all_full_rows_match_guard(self):
        for e in self.catalog['markers']:
            row={'id':e['id'],'cells':m.marker_cells(e['semanticKey'],self.catalog)}
            self.assertEqual(m.assess(self.catalog,[row],{e['id']})['status'],'PASS')
    def test_exclusive_category_must_be_unused(self):
        entries=[{'id':900,'overrides':{'spCategory':133}},{'id':901,'overrides':{'spCategory':133}}]
        real=m.read_rows
        try:
            m.read_rows=lambda base,fields,ids='*',hashes=False:([{'id':900,'cells':{'spCategory':133}},{'id':5,'cells':{'spCategory':132}}],'x')
            m.check_exclusive_categories(None,entries,{900,901})
            m.read_rows=lambda base,fields,ids='*',hashes=False:([{'id':5,'cells':{'spCategory':133}}],'x')
            with self.assertRaises(ValueError):m.check_exclusive_categories(None,entries,{900,901})
        finally:
            m.read_rows=real
        m.check_exclusive_categories(None,[{'id':900,'overrides':{}}],{900})
    def test_same_state_is_same_id(self):
        self.assertEqual(m.resolve_marker('player.combat.targeted')['id'],self.rid)
    def test_duplicate_state_cannot_allocate_another_id(self):
        with self.assertRaises(ValueError):m.resolve_marker('player.combat.targeted',requested_id=999)
    def test_no_shared_id_reassignment(self):
        e=copy.deepcopy(self.entry);e['semanticKey']='different.state'
        with self.assertRaises(ValueError):m.declarations(self.catalog,{'schema':m.DECL_SCHEMA,'markers':[e]})
    def test_no_shared_key_reassignment(self):
        e=copy.deepcopy(self.entry);e['id']=999
        with self.assertRaises(ValueError):m.declarations(self.catalog,{'schema':m.DECL_SCHEMA,'markers':[e]})
    def test_custom_state_same_factory(self):
        e=copy.deepcopy(self.entry);e.update(id=999,semanticKey='test.separate',purpose='Separate test state')
        cat,_=m.declarations(self.catalog,{'schema':m.DECL_SCHEMA,'markers':[e]})
        self.assertEqual(m.marker_cells('test.separate',cat),self.row['cells'])
    def test_override_cannot_change_health_or_attack(self):
        for field in ('hpRecoverRate','maxHpRate','physicsAttackRate','soulRate'):
            cat=copy.deepcopy(self.catalog);cat['markers'][0]['overrides'][field]=0
            with self.assertRaises(ValueError):m.validate_catalog(cat)
    def test_all_global_channels_block(self):
        for f in m.guard.NEUTRAL_RATES:
            row=copy.deepcopy(self.row);row['cells'][f]=0
            self.assertEqual(m.assess(self.catalog,[row],{self.rid})['status'],'FAIL',f)
    def test_other_stat_and_unknown_field_block(self):
        for f in ('maxHpRate','physicsAttackRate','stateInfo','unknown_241a'):
            if f not in self.row['cells']:continue
            row=copy.deepcopy(self.row);row['cells'][f]=99
            self.assertEqual(m.assess(self.catalog,[row],{self.rid})['status'],'FAIL',f)
    def test_lifecycle_preserved(self):
        before=self.row['cells']
        self.assertEqual(before['effectEndurance'],-1)
        self.assertEqual(before['isDisableNetSync'],1)
        self.assertEqual(m.marker_cells('visual.redwolf.backstep-fade')['vfxId'],57034)
    def test_inherited_unchanged_is_reported_not_mislabelled_fixed(self):
        self.row['cells']['hpRecoverRate']=0
        out=m.assess(self.catalog,[self.row],set())
        self.assertEqual(out['status'],'PASS');self.assertTrue(out['inheritedUnchangedFindings'])
    def test_unknown_zero_row_requires_explicit_intent(self):
        self.row['id']=999;self.row['cells']['hpRecoverRate']=0
        self.assertEqual(m.assess(self.catalog,[self.row],{999})['status'],'FAIL')
    def test_safe_new_marker_still_requires_declaration(self):
        self.row['id']=999
        self.assertEqual(m.assess(self.catalog,[self.row],{999})['errors'][0]['reason'],'UNDECLARED_NEUTRAL_MARKER')
    def test_real_effect_zero_exception_is_bounded(self):
        self.row['id']=999;self.row['cells']['hpRecoverRate']=0
        doc={'schema':m.DECL_SCHEMA,'intentionalEffects':[{'id':999,'fields':{'hpRecoverRate':0},'reason':'Intentional anti-heal','evidence':'unit-fixture'}]}
        cat,exceptions=m.declarations(self.catalog,doc)
        self.assertEqual(m.assess(cat,[self.row],{999},exceptions)['status'],'PASS')
        self.row['cells']['soulRate']=0
        self.assertEqual(m.assess(cat,[self.row],{999},exceptions)['status'],'FAIL')
    def test_markers_cannot_have_stat_exceptions(self):
        with self.assertRaises(ValueError):m.declarations(self.catalog,{'schema':m.DECL_SCHEMA,'intentionalEffects':[{'id':self.rid,'fields':{'hpRecoverRate':0},'reason':'bad','evidence':'bad'}]})
    def test_duplicate_physical_ids_block(self):
        with self.assertRaises(ValueError):m.assess(self.catalog,[self.row,self.row],{self.rid})
    def test_missing_extra_marker_fields_block(self):
        row=copy.deepcopy(self.row);row['cells'].pop('maxHpRate')
        self.assertEqual(m.assess(self.catalog,[row],{self.rid})['status'],'FAIL')
        row=copy.deepcopy(self.row);row['cells']['unexpected']=0
        self.assertEqual(m.assess(self.catalog,[row],{self.rid})['status'],'FAIL')
    def test_nonfinite_block(self):
        self.row['cells']['hpRecoverRate']=float('nan')
        self.assertEqual(m.assess(self.catalog,[self.row],{self.rid})['status'],'FAIL')
    def test_packet_assertions_do_not_destroy_payload(self):
        e=self.catalog['packets'][0];row={'id':e['id'],'cells':dict(e['requiredCells'],changeStaminaPoint=1,stateInfo=467)}
        self.assertEqual(m.assess(self.catalog,[row],{e['id']})['status'],'PASS')
        self.assertEqual(row['cells']['changeStaminaPoint'],1)
    def new_entry(self, key, purpose, **extra):
        e=copy.deepcopy(self.entry);e.update(id=999,semanticKey=key,purpose=purpose,producer='TAE:test',**extra)
        return {'schema':m.DECL_SCHEMA,'markers':[e]}
    def test_new_combat_detector_must_reuse_shared_state(self):
        with self.assertRaisesRegex(ValueError,'REUSE_EXISTING_MECHANISM.*player.combat.targeted'):
            m.declarations(self.catalog,self.new_entry('weapon.x.in-combat','Weapon X combat presence'))
    def test_new_hit_buff_detector_must_reuse_native_hit_trigger(self):
        with self.assertRaisesRegex(ValueError,'hit.self-timed-buff'):
            m.declarations(self.catalog,self.new_entry('weapon.x.signal','攻击后获得增益的判定'))
    def test_reuse_exception_requires_matching_mechanism_reason_and_evidence(self):
        bad=self.new_entry('weapon.x.in-combat','combat',reuseException={'mechanism':'hp.threshold','reason':'r','evidence':'e'})
        with self.assertRaises(ValueError):m.declarations(self.catalog,bad)
        ok=self.new_entry('weapon.x.in-combat','combat',reuseException={'mechanism':'player.combat.targeted','reason':'r','evidence':'e'})
        cat,_=m.declarations(self.catalog,ok)
        self.assertEqual(m.resolve_marker('weapon.x.in-combat',cat)['id'],999)
    def test_unrelated_new_marker_is_not_blocked(self):
        cat,_=m.declarations(self.catalog,self.new_entry('visual.x.rune','Cast rune window'))
        self.assertEqual(m.resolve_marker('visual.x.rune',cat)['id'],999)
    def test_mechanism_lookup_and_registry_validation(self):
        keys=[x['key'] for x in m.mechanism_matches('拿着武器时攻击后回复FP',self.catalog)]
        self.assertIn('hit.self-timed-buff',keys);self.assertIn('weapon.held.effect',keys)
        cat=copy.deepcopy(self.catalog);cat['mechanisms'].append(copy.deepcopy(cat['mechanisms'][0]))
        with self.assertRaises(ValueError):m.validate_catalog(cat)
    def test_template_copy_is_not_mutable_global_state(self):
        cells=m.marker_cells(self.entry['semanticKey']);cells['hpRecoverRate']=0
        self.assertEqual(m.marker_cells(self.entry['semanticKey'])['hpRecoverRate'],1)

if __name__=='__main__':unittest.main(verbosity=2)
