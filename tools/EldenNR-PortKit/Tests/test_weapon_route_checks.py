import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from weapon_route_checks import check


class Candidate:
    def __init__(self, rows):
        self.rows = rows

    def get(self, table, row_id):
        return self.rows.get((table, row_id))


class Report:
    def __init__(self):
        self.findings = []

    def add(self, *args, **kwargs):
        self.findings.append((args, kwargs))


class WeaponRouteTests(unittest.TestCase):
    def run_gate(self, cells, expected, nodes=None, entries=None):
        key = ('EquipParamWeapon', 23051300)
        profile = {'schema': 'EldenNR.WeaponRouteProfile.v1', 'weapons':
                   entries or [{'id': key[1], 'expected': expected}]}
        report = Report()
        check(Candidate({key: {'cells': cells}}), report,
              {key} if nodes is None else nodes, profile)
        return report.findings

    def test_stale_affinity_route_is_rejected(self):
        findings = self.run_gate({'spAtkcategory': 896}, {'spAtkcategory': 924})
        self.assertEqual(findings[0][0][1], 'weapon-route-contract')

    def test_original_bestial_passive_must_survive_route_repair(self):
        expected = {'spAtkcategory': 924, 'residentSpEffectId2': 99070252}
        self.assertEqual(self.run_gate(expected, expected), [])
        findings = self.run_gate({'spAtkcategory': 924, 'residentSpEffectId2': 8995104}, expected)
        self.assertEqual(findings[0][0][2], 'EquipParamWeapon:23051300.residentSpEffectId2')

    def test_missing_field_and_out_of_scope_selector_are_rejected(self):
        self.assertTrue(self.run_gate({}, {'heroBehaviorVariationID': 301}))
        findings = self.run_gate({'spAtkcategory': 924}, {'spAtkcategory': 924}, nodes=set())
        self.assertEqual(findings[0][0][1], 'weapon-route-scope')

    def test_duplicate_selectors_and_unknown_fields_are_rejected(self):
        entry = {'id': 23051300, 'expected': {'spAtkcategory': 924}}
        findings = self.run_gate({}, {}, entries=[entry, entry])
        self.assertEqual(findings[0][0][1], 'weapon-route-profile')
        findings = self.run_gate({}, {'attackBasePhysics': 999})
        self.assertEqual(findings[0][0][1], 'weapon-route-profile')

    def test_boolean_is_not_an_integer_route(self):
        findings = self.run_gate({'spAtkcategory': True}, {'spAtkcategory': True})
        self.assertEqual(findings[0][0][1], 'weapon-route-profile')


if __name__ == '__main__':
    unittest.main()
