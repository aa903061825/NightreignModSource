import unittest
from tae_toughness_refs import check_events


class Reg:
    def __init__(self, toughness=None, effects=()):
        self.rows = {'ToughnessParam': toughness or {},
                     'SpEffectParam': {i: {'cells': {}} for i in effects}}
    def fetch(self, _): pass
    def get(self, table, ident): return self.rows[table].get(ident)


def events(ident=66):
    return {40010: {'Events': [{'Type': 795, 'Index': 115,
                              'Parameters': {'ToughnessParamID': ident}}]}}


class ToughnessRefs(unittest.TestCase):
    def test_missing_row_keeps_exact_consumer(self):
        issue = check_events(Reg(), events(), 'a871.tae')[0]
        self.assertEqual(issue['level'], 'FAIL')
        self.assertEqual(issue['object'], 'ToughnessParam:66')
        self.assertEqual(issue['consumers'], [{'animationId': 40010, 'eventIndex': 115}])
    def test_selector_zero_is_a_real_row(self):
        self.assertEqual(check_events(Reg(), events(0), 'a000.tae')[0]['level'], 'FAIL')
        reg = Reg({0: {'cells': {'spEffectId': -1}}})
        self.assertEqual(check_events(reg, events(0), 'a000.tae')[0]['level'], 'PASS')
    def test_u8_bound_and_native_effect(self):
        for ident in (-1, 256, 42652000):
            self.assertEqual(check_events(Reg(), events(ident), 'a871.tae')[0]['level'], 'FAIL')
        reg = Reg({66: {'cells': {'spEffectId': 6354}}})
        self.assertEqual(check_events(reg, events(), 'a871.tae')[0]['object'], 'SpEffectParam:6354')
        self.assertEqual(check_events(Reg(reg.rows['ToughnessParam'], [6354]), events(), 'a871.tae')[0]['level'], 'PASS')
    def test_unrelated_events_are_outside_scope(self):
        self.assertEqual(check_events(Reg(), {1: {'Events': [{'Type': 66}]}}, 'a00.tae'), [])


if __name__ == '__main__': unittest.main()
