import copy
import hashlib
import tempfile
import unittest
from pathlib import Path

from native_ailment_checks import check, validate


class Rows:
    def __init__(self, rows):
        self.rows = rows

    def fetch(self, wanted):
        pass

    def get(self, table, row_id):
        return self.rows.get((table, row_id))


class Report:
    def __init__(self):
        self.items = []

    def add(self, level, name, obj, message, **details):
        self.items.append((level, name, obj))


class NativeAilments(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        path = Path(self.tmp.name) / 'native.bin'
        path.write_bytes(b'native-ailment-fixture')
        self.native = {
            ('SpEffectParam', 100): {'cells': {'stateInfo': 5, 'replaceSpEffectId': 101}},
            ('SpEffectParam', 101): {'cells': {'stateInfo': 11, 'replaceSpEffectId': -1}},
        }
        self.actual = copy.deepcopy(self.native)
        self.actual.update({
            ('Bullet', 200): {'cells': {'spEffectId0': 100, 'spEffectId1': 300}},
            ('SpEffectParam', 300): {'cells': {'stateInfo': 0, 'changeHpRate': 5, 'changeHpPoint': 0}},
        })
        self.nodes = set(self.actual)
        self.profile = dict(schema='EldenNR.NativeAilmentProfile.v1',
                            source=dict(regulationPath=str(path), sha256=hashlib.sha256(path.read_bytes()).hexdigest()),
                            states=[2, 5, 10, 11, 116, 117],
                            bindings=[dict(table='Bullet', rowId=200, field='spEffectId0', effectId=100)],
                            nativeRows=[100, 101], forbiddenRows=[999],
                            expectedRows=[dict(id=300, fields=dict(changeHpRate=5, changeHpPoint=0))])

    def run_check(self):
        report = Report()
        check(Rows(self.actual), report, self.nodes, self.profile,
              lambda game, path: Rows(self.native))
        return {item[1] for item in report.items}

    def test_native_identity_and_independent_bonus_pass(self):
        self.assertEqual(self.run_check(), set())

    def test_condition_cannot_overwrite_native_hit_slot(self):
        self.actual[('Bullet', 200)]['cells']['spEffectId0'] = 300
        self.assertIn('native-ailment-binding', self.run_check())

    def test_identical_private_copy_cannot_replace_native_identity(self):
        self.actual[('SpEffectParam', 999)] = copy.deepcopy(self.native[('SpEffectParam', 100)])
        self.actual[('Bullet', 200)]['cells']['spEffectId0'] = 999
        self.nodes.add(('SpEffectParam', 999))
        self.assertTrue({'native-ailment-binding', 'native-ailment-owner', 'native-ailment-retired'} <= self.run_check())

    def test_original_provider_successor_cannot_change(self):
        self.actual[('SpEffectParam', 100)]['cells']['replaceSpEffectId'] = -1
        self.assertIn('native-ailment-provider', self.run_check())

    def test_bonus_amount_must_remain_explicit(self):
        self.actual[('SpEffectParam', 300)]['cells']['changeHpRate'] = 10
        self.assertIn('native-ailment-condition', self.run_check())

    def test_native_source_hash_must_match(self):
        self.profile['source']['sha256'] = '0' * 64
        self.assertEqual(self.run_check(), {'native-ailment-profile'})

    def test_unprotected_binding_is_rejected(self):
        self.profile['bindings'][0]['effectId'] = 102
        with self.assertRaises(ValueError):
            validate(self.profile)

    def test_nonfinite_expected_values_are_rejected(self):
        self.profile['expectedRows'][0]['fields']['changeHpRate'] = float('nan')
        with self.assertRaises(ValueError):
            validate(self.profile)


if __name__ == '__main__':
    unittest.main()
