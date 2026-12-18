"""discovery: every discovery table covers every wepType a SpEffect can set."""
import unittest
import discovery_coverage


class Reg:
    def __init__(self, rows, types):
        self.rows, self.types = rows, types
    def column(self, param, fields):
        if param == "SpEffectParam":
            return [{"id": i, "cells": {"weaponTypeDiscovery": t}} for i, t in enumerate(self.types)]
        return [{"id": k, "cells": dict(zip(discovery_coverage.FIELDS, c))} for k, c in self.rows]


class Rep:
    def __init__(self):
        self.items = []
    def add(self, level, check, obj, message, **detail):
        self.items.append((level, obj, message.split("：")[0]))


SUB = [(30000003, (6, 3210000, 100, 0, -1)), (1979400003, (6, 66510000, 100, 0, -1))]


def run(cand_rows, base_rows, types=(5, 93)):
    rep = Rep()
    discovery_coverage.check(rep, Reg(cand_rows + SUB, types), Reg(base_rows + SUB, types))
    return rep.items


class DiscoveryCoverageTests(unittest.TestCase):
    def test_new_type_without_row_fails(self):
        rows = [(3000300, (7, 30000003, 1000, 0, 5))]
        self.assertEqual(run(rows, rows), [("WARN", "ItemTableParam:3000300", "武器种类发现 wepType 93 无行")])
        self.assertEqual(run(rows, rows + [(3000300, (7, 1979400003, 1000, 0, 93))])[0][0], "FAIL")

    def test_covered_passes(self):
        rows = [(3000300, (7, 30000003, 1000, 0, 5)), (3000300, (7, 1979400003, 1000, 0, 93))]
        self.assertEqual(run(rows, []), [])

    def test_empty_target_counts_as_gap(self):
        rows = [(3000300, (7, 30000003, 1000, 0, 5)), (3000300, (7, 1979400099, 1000, 0, 93))]
        self.assertEqual(run(rows, [])[0][2], "武器种类发现 wepType 93 权重为 0 或指向空表")

    def test_class_rows_ignored(self):
        rows = [(3000300, (7, 30000003, 1000, 4, 1400))]
        self.assertEqual(run(rows, []), [])


if __name__ == "__main__":
    unittest.main()
