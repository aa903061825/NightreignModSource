import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from mapped_row_checks import check


class Reg:
    def __init__(self, rows):
        self.rows = rows
        self.requested = {}

    def fetch(self, request):
        self.requested = request

    def get(self, table, rid):
        return self.rows.get((table, rid))


class Report:
    def __init__(self):
        self.items = []

    def add(self, *args, **kwargs):
        self.items.append((args, kwargs))


class MappedRowTests(unittest.TestCase):
    def test_absent_identity_reuse_outside_parameter_walk(self):
        report = Report()
        reg = Reg({})
        check(reg, report, {('SpEffectParam', 10100051): 10100051})
        self.assertEqual(report.items[0][0][:3],
                         ('FAIL', 'mapped-row-missing', 'SpEffectParam:10100051'))

    def test_private_target_must_exist_even_when_source_id_exists(self):
        report = Report()
        check(Reg({('SpEffectParam', 10100051): {'cells': {}}}), report,
              {('SpEffectParam', 10100051): 42652021})
        self.assertEqual(report.items[0][1]['expected'], 42652021)

    def test_present_native_and_private_targets(self):
        report = Report()
        check(Reg({('SpEffectParam', 100054): {'cells': {}},
                   ('SpEffectParam', 42652021): {'cells': {}}}), report,
              {('SpEffectParam', 100054): 100054,
               ('SpEffectParam', 10100051): 42652021})
        self.assertEqual(report.items, [])

    def test_unmapped_source_rows_do_not_expand_scope(self):
        reg, report = Reg({}), Report()
        check(reg, report, {})
        self.assertEqual(reg.requested, {})
        self.assertEqual(report.items, [])

    def test_explicit_drop_does_not_require_negative_row(self):
        reg, report = Reg({}), Report()
        check(reg, report, {('SpEffectParam', 7): -1})
        self.assertEqual(reg.requested, {})
        self.assertEqual(report.items, [])


if __name__ == '__main__':
    unittest.main()
