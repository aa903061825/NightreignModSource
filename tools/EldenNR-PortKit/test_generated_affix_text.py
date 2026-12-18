import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
from intrinsic_display import generated_text_issues, check


class GeneratedAffixTextTests(unittest.TestCase):
    def setUp(self):
        self.chain={'carrierId':11,'occurrence':0,'slot':'attachEffectTableId_2',
                    'tableId':12,'fixed':True,'attachEffectId':13,'choices':[13]}
        self.row={'attachTextId':14,'onHitSpEffect':15}
        self.texts={14:{'AttachEffectName':'银色泪滴','AttachEffectInfo':'攻击命中时，削减敌人的精力'}}

    def run_check(self,row=None,texts=None,chain=None):
        return generated_text_issues(1,[chain or self.chain],
            {13:self.row if row is None else row},self.texts if texts is None else texts)

    def test_function_does_not_exempt_negative_text(self):
        row={**self.row,'attachTextId':-1}
        result=self.run_check(row=row)
        self.assertEqual(result[0]['reason'],'BLANK_GENERATED_AFFIX_TEXT')
        self.assertTrue(result[0]['hasFunctionalEffect'])
        self.assertEqual(row['onHitSpEffect'],15)

    def test_readable_functional_leaf_passes(self):
        self.assertEqual(self.run_check(),[])

    def test_random_choices_are_checked_and_keep_identity(self):
        result=self.run_check(row={**self.row,'attachTextId':-1},chain={**self.chain,'fixed':False,'choices':[0,-1,13]})
        self.assertEqual(len(result),1)
        self.assertFalse(result[0]['fixed'])
        self.assertEqual(result[0]['carrierId'],11)

    def test_missing_definition_is_reported(self):
        result=generated_text_issues(1,[self.chain],{},self.texts)
        self.assertEqual(result[0]['reason'],'MISSING_GENERATED_ATTACH_EFFECT')

    def test_info_and_name_are_independent(self):
        result=self.run_check(texts={14:{'AttachEffectName':'银色泪滴','AttachEffectInfo':'  '}})
        self.assertEqual(result[0]['missingTextFields'],['AttachEffectInfo'])

    def test_occurrence_and_slot_are_not_coalesced(self):
        chains=[self.chain,{**self.chain,'occurrence':1,'slot':'attachEffectTableId_3'}]
        result=generated_text_issues(1,chains,{13:{**self.row,'attachTextId':-1}},{})
        self.assertEqual([(r['occurrence'],r['slot'])for r in result],[(0,'attachEffectTableId_2'),(1,'attachEffectTableId_3')])

    def test_nonpositive_no_affix_sentinels_are_not_errors(self):
        self.assertEqual(self.run_check(chain={**self.chain,'choices':[-1,0,None]}),[])

    def test_api_catches_generated_leaf_when_direct_preview_absent(self):
        records={('EquipParamWeapon',1):{'cells':{'attachEffectId':-1}},
                 ('AttachEffectParam',13):{'cells':{**self.row,'attachTextId':-1}}}
        reg=SimpleNamespace(fetch=lambda request:None,get=lambda p,i:records.get((p,i)))
        entries=[];report=SimpleNamespace(add=lambda *a,**kw:entries.append((a,kw)))
        with tempfile.TemporaryDirectory() as folder:
            pk=SimpleNamespace(text_lookup=lambda *a:{})
            with patch('sync.carrier_chains',return_value={1:[self.chain]}):
                result=check(pk,report,reg,[('EquipParamWeapon',1)],Path(folder),True)
        self.assertEqual(len(result['generatedTextIssues']),1)
        self.assertEqual(entries[0][0][:2],('FAIL','intrinsic-generated-text'))

    def test_default_does_not_promote_unreviewed_legacy_paths_to_gate(self):
        records={('EquipParamWeapon',1):{'cells':{'attachEffectId':-1}}}
        reg=SimpleNamespace(fetch=lambda request:None,get=lambda p,i:records.get((p,i)))
        report=SimpleNamespace(add=lambda *a,**kw:self.fail('Unexpected generated gate'))
        with tempfile.TemporaryDirectory() as folder:
            pk=SimpleNamespace(text_lookup=lambda *a:{})
            with patch('sync.carrier_chains',return_value={1:[self.chain]}):
                result=check(pk,report,reg,[('EquipParamWeapon',1)],Path(folder))
        self.assertEqual(result['generatedTextIssues'],[])
        self.assertFalse(result['generatedTextChecked'])


if __name__=='__main__':unittest.main()
