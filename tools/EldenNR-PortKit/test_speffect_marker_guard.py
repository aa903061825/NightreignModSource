"""Deterministic contract tests; no game files or external services are used."""
import copy
import unittest
import speffect_marker_guard as guard

class MarkerSafetyTests(unittest.TestCase):
    def setUp(self):
        cells={n:1 for n in guard.NEUTRAL_RATES}
        cells.update({n:0 for n in ('changeHpRate','changeHpPoint','changeMpRate','changeMpPoint','changeStaminaRate','changeStaminaPoint','stateInfo')})
        cells.update({n:-1 for n in ('replaceSpEffectId','cycleOccurrenceSpEffectId','atkOccurrenceSpEffectId')})
        cells.update(effectEndurance=-1,isDisableNetSync=0,effectTargetAI=1,vfxId=-1,unrelatedNumericalField=1)
        self.contract={'schema':guard.SCHEMA,'reference':{'cells':cells,'provenance':{'regulationSha256':'fixture','rationale':'Unit-test reference only'}},
                       'markers':[{'id':100001,'role':'marker','purpose':'Fixture marker','overrides':{'effectTargetAI':0}}],
                       'packets':[]}
        self.rows=[{'id':100001,'cells':{**cells,'effectTargetAI':0}}]
    def test_exclusive_category_override(self):
        self.contract['reference']['cells']['spCategory']=0
        self.contract['markers'][0]['overrides']['spCategory']=133
        guard.validate_contract(self.contract)
        self.assertEqual(guard.NATIVE_SAME_ID_CATEGORY, 20)
        self.contract['markers'][0]['overrides']['spCategory'] = 20
        self.assertIn(100001, guard.validate_contract(self.contract))
        for bad in (19,21,99,1000,10004,-1,True,133.0):
            c=copy.deepcopy(self.contract);c['markers'][0]['overrides']['spCategory']=bad
            with self.assertRaises(ValueError,msg=repr(bad)):guard.validate_contract(c)
    def test_full_row_pass(self):
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'PASS')
    def test_each_zero_rate_rejected(self):
        for f in guard.NEUTRAL_RATES:
            rows=copy.deepcopy(self.rows);rows[0]['cells'][f]=0
            self.assertEqual(guard.check_rows(self.contract,rows)['status'],'FAIL',f)
    def test_unrelated_numeric_change_rejected(self):
        self.rows[0]['cells']['unrelatedNumericalField']=2
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'FAIL')
    def test_numeric_override_rejected(self):
        self.contract['markers'][0]['overrides']['hpRecoverRate']=0
        with self.assertRaises(ValueError):guard.validate_contract(self.contract)
    def test_missing_and_extra_physical_fields_rejected(self):
        for mode in ('missing','extra'):
            rows=copy.deepcopy(self.rows)
            if mode=='missing':del rows[0]['cells']['stateInfo']
            else:rows[0]['cells']['newEngineField']=0
            self.assertEqual(guard.check_rows(self.contract,rows)['status'],'FAIL',mode)
    def test_missing_and_duplicate_rows_rejected(self):
        for rows in ([],self.rows*2):
            self.assertEqual(guard.check_rows(self.contract,rows)['status'],'FAIL')
    def test_duplicate_contract_rejected(self):
        self.contract['markers']*=2
        with self.assertRaises(ValueError):guard.validate_contract(self.contract)
    def test_bad_reference_rejected(self):
        self.contract['reference']['cells']['soulRate']=0
        with self.assertRaises(ValueError):guard.validate_contract(self.contract)
    def test_visual_override_requires_visual_role(self):
        entry=self.contract['markers'][0];entry['overrides']['vfxId']=1234
        with self.assertRaises(ValueError):guard.validate_contract(self.contract)
        entry['role']='visual-marker';self.rows[0]['cells']['vfxId']=1234
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'PASS')
    def test_packets_preserve_scoped_design(self):
        self.contract['packets']=[{'id':100002,'purpose':'Intentional stamina debit','requiredCells':{**{n:1 for n in guard.NEUTRAL_RATES},'changeStaminaRate':2}}]
        self.rows.append({'id':100002,'cells':dict(self.contract['packets'][0]['requiredCells'])})
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'PASS')
        self.rows[-1]['cells']['changeStaminaRate']=0
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'FAIL')
    def test_nan_rejected(self):
        self.rows[0]['cells']['hpRecoverRate']=float('nan')
        self.assertEqual(guard.check_rows(self.contract,self.rows)['status'],'FAIL')

if __name__=='__main__':unittest.main(verbosity=2)
