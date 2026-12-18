"""affinity-name: variant rows of a checked weapon root need their own WeaponName."""
import unittest
import affinity_names


class Reg:
    def __init__(self, origin):
        self.origin = origin
    def column(self, param, fields):
        return [{"id": i, "cells": {"originEquipWep": o}} for i, o in self.origin.items()]
    def fetch(self, wanted):
        pass
    def get(self, param, rid):
        return {"id": rid} if rid in self.origin else None


class Rep:
    def __init__(self):
        self.items = []
    def add(self, level, check, obj, message, **detail):
        self.items.append((level, obj))


class Pk:
    def __init__(self, names):
        self.names = names
    def text_lookup(self, msg_dir, table, ids):
        return {i: {"WeaponName": self.names[i]} for i in ids if i in self.names}


class AffinityNameTests(unittest.TestCase):
    def run_check(self, names, base_origin):
        cand = Reg({21510000: 21510000, 21510100: 21510000, 21510500: 21510000, 2000000: 2000000})
        rep = Rep()
        affinity_names.check(Pk(names), rep, cand, Reg(base_origin), [("EquipParamWeapon", 21510000)], None)
        return rep.items

    def test_new_variant_without_name_fails(self):
        out = self.run_check({21510000: "帕塔剑", 21510100: "厚重帕塔剑"}, {})
        self.assertEqual(out, [("FAIL", "EquipParamWeapon:21510500")])

    def test_named_variants_pass(self):
        self.assertEqual(self.run_check({21510000: "帕塔剑", 21510100: "厚重帕塔剑", 21510500: "火焰帕塔剑"}, {}), [])

    def test_base_row_only_warns(self):
        out = self.run_check({21510000: "帕塔剑", 21510100: "厚重帕塔剑"}, {21510500: 21510000})
        self.assertEqual(out, [("WARN", "EquipParamWeapon:21510500")])


if __name__ == "__main__":
    unittest.main()
