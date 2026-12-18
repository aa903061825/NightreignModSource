"""Focused tests for exact innate-preview / generated-affix display collisions."""
import unittest
from unittest.mock import patch
from intrinsic_display import (FUNCTIONAL_FIELDS, blank_fixed_mirror_rows, check,
                               duplicate_rows, preview_text_issues)

class IntrinsicDisplayTests(unittest.TestCase):
    def setUp(self):
        self.chain={'fixed':True,'carrierId':100,'occurrence':0,'slot':'attachEffectTableId_2','tableId':200,'attachEffectId':300}
        self.preview={'attachTextId':900}
        self.effects={300:{'attachTextId':900,'passiveSpEffectId_1':400}}
    def test_separate_equal_text_is_duplicate(self):
        self.assertEqual(len(duplicate_rows(301,self.preview,[self.chain],self.effects)),1)
    def test_hidden_functional_text_is_not_duplicate(self):
        self.effects[300]['attachTextId']=-1
        self.assertEqual(duplicate_rows(301,self.preview,[self.chain],self.effects),[])
        self.assertEqual(self.effects[300]['passiveSpEffectId_1'],400)
    def test_random_pool_not_fixed_claim(self):
        self.chain['fixed']=False
        self.assertEqual(duplicate_rows(301,self.preview,[self.chain],self.effects),[])
    def test_other_text_is_not_duplicate(self):
        self.effects[300]['attachTextId']=901
        self.assertEqual(duplicate_rows(301,self.preview,[self.chain],self.effects),[])
    def test_same_row_not_unproven_duplicate(self):
        self.assertEqual(duplicate_rows(300,self.preview,[self.chain],self.effects),[])
    def test_negative_preview_not_visible(self):
        self.assertEqual(duplicate_rows(301,{'attachTextId':-1},[self.chain],self.effects),[])
    def test_occurrences_and_slots_remain_distinct(self):
        second={**self.chain,'occurrence':1,'slot':'attachEffectTableId_5'}
        out=duplicate_rows(301,self.preview,[self.chain,second],self.effects)
        self.assertEqual([r['occurrence'] for r in out],[0,1])
        self.assertEqual([r['slot'] for r in out],['attachEffectTableId_2','attachEffectTableId_5'])
    def test_missing_effect_does_not_invent_display(self):
        self.assertEqual(duplicate_rows(301,self.preview,[self.chain],{}),[])

class PreviewTextTests(unittest.TestCase):
    def test_hidden_positive_direct_preview_is_reported(self):
        row={'attachTextId':-1,'passiveSpEffectId_1':12000110,'passiveSpEffectId_2':99980000}
        out=preview_text_issues(10111500,99910003,row,{})
        self.assertEqual(out[0]['missingTextFields'],['AttachEffectName','AttachEffectInfo'])
        self.assertEqual(row['passiveSpEffectId_2'],99980000)
    def test_nonpositive_no_preview_is_allowed(self):
        for aid in (-1,0):
            self.assertEqual(preview_text_issues(1,aid,None,{}),[])
    def test_missing_direct_definition_is_reported(self):
        self.assertEqual(preview_text_issues(1,8630002,None,{})[0]['reason'],'MISSING_ATTACH_EFFECT')
    def test_name_does_not_mask_empty_info(self):
        out=preview_text_issues(1,2,{'attachTextId':3},{3:{'AttachEffectName':'庇佑','AttachEffectInfo':' '}})
        self.assertEqual(out[0]['missingTextFields'],['AttachEffectInfo'])
    def test_valid_existing_name_and_info_are_allowed(self):
        self.assertEqual(preview_text_issues(1,2,{'attachTextId':3},{3:{'AttachEffectName':'蛇心的庇佑','AttachEffectInfo':'已有说明'}}),[])
    def test_no_functional_leaf_scan_is_inferred(self):
        # The entry takes one explicit direct consumer; other textless leaves do not participate.
        self.assertEqual(preview_text_issues(1,2,{'attachTextId':3},{3:{'AttachEffectName':'名称','AttachEffectInfo':'说明'},-1:{}}),[])


class BlankFixedMirrorTests(unittest.TestCase):
    def setUp(self):
        self.chain={'fixed':True,'carrierId':100,'occurrence':0,
                    'slot':'attachEffectTableId_2','tableId':200,'attachEffectId':300}
        self.preview={**dict.fromkeys(FUNCTIONAL_FIELDS,-1), 'attachTextId':900,
                      'statusIconId':20980, 'compatibilityId':100,
                      'overrideBaseEffectId':-1, 'overrideEffectId':1,
                      'isPersistentEffect':0, 'unknown_8c':0}
        self.leaf={**self.preview,'attachTextId':-1,'statusIconId':-1}

    def rows(self, leaf=None, chain=None, direct=None, direct_id=301):
        return blank_fixed_mirror_rows(direct_id, self.preview if direct is None else direct,
                                      [self.chain if chain is None else chain],
                                      {300:self.leaf if leaf is None else leaf})

    def test_exact_empty_fixed_mirror_reports_without_mutation(self):
        before=dict(self.leaf)
        result=self.rows()
        self.assertEqual(result[0]['reason'],'BLANK_FIXED_DISPLAY_MIRROR')
        self.assertEqual(result[0]['mirrorAttachId'],300)
        self.assertEqual(result[0]['slot'],'attachEffectTableId_2')
        self.assertEqual(self.leaf,before)

    def test_any_functional_slot_or_missing_slot_prevents_empty_claim(self):
        for field in FUNCTIONAL_FIELDS:
            with self.subTest(field=field):
                # Match both rows except display, so the effect alone decides.
                leaf={**self.leaf,field:400};direct={**self.preview,field:400}
                self.assertEqual(self.rows(leaf=leaf,direct=direct),[])
                leaf=dict(self.leaf);leaf.pop(field)
                direct=dict(self.preview);direct.pop(field)
                self.assertEqual(self.rows(leaf=leaf,direct=direct),[])

    def test_other_cells_and_key_presence_must_match_exactly(self):
        for field,value in [('overrideEffectId',2),('unknown_8c',1),
                            ('isPersistentEffect',1),('compatibilityId',101)]:
            with self.subTest(field=field):
                self.assertEqual(self.rows(leaf={**self.leaf,field:value}),[])
        self.assertEqual(self.rows(leaf={**self.leaf,'extraUnknown':0}),[])
        missing=dict(self.leaf);missing.pop('unknown_8c')
        self.assertEqual(self.rows(leaf=missing),[])

    def test_random_same_id_and_nonpositive_leaf_are_outside_scope(self):
        self.assertEqual(self.rows(chain={**self.chain,'fixed':False}),[])
        self.assertEqual(self.rows(direct_id=300),[])
        for aid in (-1,0):
            with self.subTest(aid=aid):
                self.assertEqual(blank_fixed_mirror_rows(301,self.preview,
                    [{**self.chain,'attachEffectId':aid}],{aid:self.leaf}),[])

    def test_both_leaf_display_cells_must_be_explicitly_negative(self):
        for field in ('attachTextId','statusIconId'):
            with self.subTest(field=field):
                self.assertEqual(self.rows(leaf={**self.leaf,field:0}),[])
                missing=dict(self.leaf);missing.pop(field)
                self.assertEqual(self.rows(leaf=missing),[])

    def test_preview_must_be_positive_and_have_nonnegative_text(self):
        for aid in (-1,0):
            self.assertEqual(self.rows(direct_id=aid),[])
        self.assertEqual(self.rows(direct={**self.preview,'attachTextId':-1}),[])
        missing=dict(self.preview);missing.pop('attachTextId')
        self.assertEqual(self.rows(direct=missing),[])

    def test_api_reports_fail_and_keeps_existing_result_fields(self):
        from types import SimpleNamespace
        entries=[]
        rows={('EquipParamWeapon',1):{'cells':{'attachEffectId':301}},
              ('AttachEffectParam',301):{'cells':self.preview},
              ('AttachEffectParam',300):{'cells':self.leaf}}
        reg=SimpleNamespace(fetch=lambda requested:None, get=lambda p,i:rows.get((p,i)))
        report=SimpleNamespace(add=lambda *args,**kwargs:entries.append((args,kwargs)))
        with patch('sync.carrier_chains',return_value={1:[self.chain]}):
            result=check(None,report,reg,[('EquipParamWeapon',1)])
        self.assertEqual(len(result['blankFixedMirrorIssues']),1)
        self.assertEqual(result['issues'],[])
        self.assertEqual(result['previewTextIssues'],[])
        self.assertEqual(entries[0][0][:2],('FAIL','intrinsic-fixed-blank-mirror'))

    def test_unrelated_scope_does_not_read_candidate(self):
        from types import SimpleNamespace
        def unexpected(*args):raise AssertionError('Unrelated scope read candidate')
        reg=SimpleNamespace(fetch=unexpected,get=unexpected)
        result=check(None,None,reg,[('SpEffectParam',9788600)])
        self.assertEqual(result['checkedWeapons'],0)
        self.assertEqual(result['blankFixedMirrorIssues'],[])

if __name__=='__main__':unittest.main()


class AttachIdTableTests(unittest.TestCase):
    """Winged Greathorn 15110000: attach ID 12100000 written into table slots 1/5."""
    def chain(self, tid, missing=True, slot='attachEffectTableId_1'):
        return {'carrierId': 15110000, 'occurrence': 0, 'slot': slot, 'tableId': tid,
                'fixed': False, 'attachEffectId': None, 'choices': [], 'missingTable': missing}
    def test_attach_id_in_missing_table_slot_is_reported(self):
        from intrinsic_display import attach_id_table_issues
        out = attach_id_table_issues(15110000, [self.chain(12100000), self.chain(12100000, slot='attachEffectTableId_5')], {12100000})
        self.assertEqual([r['slot'] for r in out], ['attachEffectTableId_1', 'attachEffectTableId_5'])
        self.assertEqual(out[0]['reason'], 'ATTACH_ID_IN_TABLE_SLOT')
    def test_missing_non_attach_table_is_left_alone(self):
        from intrinsic_display import attach_id_table_issues
        self.assertEqual(attach_id_table_issues(3000000, [self.chain(500000001)], set()), [])
    def test_existing_table_with_same_id_is_fine(self):
        from intrinsic_display import attach_id_table_issues
        self.assertEqual(attach_id_table_issues(1, [self.chain(808630120, missing=False)], {808630120}), [])
