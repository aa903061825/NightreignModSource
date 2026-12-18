import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from self_target_checks import check, RECEIVERS


class Candidate:
    def __init__(self, rows):
        self.rows = rows
        self.fetched = []

    def fetch(self, wanted):
        self.fetched.append(wanted)

    def get(self, param, row_id):
        rows = self.rows.get((param, row_id), [])
        return rows[0] if rows else None


class Report:
    def __init__(self):
        self.items = []

    def add(self, level, name, obj, message, **detail):
        self.items.append(dict(level=level, name=name, obj=obj, **detail))


def run(rows, nodes):
    candidate, report = Candidate(rows), Report()
    check(candidate, report, set(nodes))
    return candidate, report.items


class ReceiverTests(unittest.TestCase):
    def test_native_self_helper(self):
        _, items = run({("AtkParam_Pc", 7): [{"cells": dict(RECEIVERS)}]},
                       [("AtkParam_Pc", 7)])
        self.assertEqual([x["level"] for x in items], ["PASS"])

    def test_reported_enemy_only_regression(self):
        _, items = run({("AtkParam_Pc", 7): [{"cells": dict(
            RECEIVERS, selfTarget=0, opposeTarget=1)}]}, [("AtkParam_Pc", 7)])
        self.assertEqual(items[0]["level"], "FAIL")
        self.assertEqual(set(items[0]["fields"]), {"selfTarget", "opposeTarget"})

    def test_private_carrier_allowed(self):
        _, items = run({("Bullet", 98885200): [{"cells": {"atkId_Bullet": 9876000}}],
                        ("AtkParam_Pc", 9876000): [{"cells": dict(RECEIVERS)}]},
                       [("Bullet", 98885200)])
        self.assertEqual(items[0]["level"], "PASS")
        self.assertEqual(items[0]["obj"], "AtkParam_Pc:9876000")

    def test_private_carrier_wrong_receiver(self):
        _, items = run({("Bullet", 98885200): [{"cells": {"atkId_Bullet": 9876000}}],
                        ("AtkParam_Pc", 9876000): [{"cells": dict(RECEIVERS, selfTarget=0)}]},
                       [("Bullet", 98885200)])
        self.assertEqual(items[0]["level"], "FAIL")

    def test_missing_and_duplicate_rows(self):
        for rows, nodes in [({}, [("Bullet", 98885200)]),
                             ({}, [("AtkParam_Pc", 7)]),
                             ({("AtkParam_Pc", 7): [{"cells": RECEIVERS}] * 2},
                              [("AtkParam_Pc", 7)])]:
            with self.subTest(nodes=nodes, count=len(rows)):
                _, items = run(rows, nodes)
                self.assertEqual(items[0]["level"], "FAIL")

    def test_missing_receiver_field(self):
        _, items = run({("AtkParam_Pc", 7): [{"cells": {"selfTarget": 1}}]},
                       [("AtkParam_Pc", 7)])
        self.assertEqual(items[0]["level"], "FAIL")

    def test_unrelated_scope_not_read_or_rejected(self):
        candidate, items = run({}, [("Bullet", 1), ("AtkParam_Pc", 1)])
        self.assertEqual(items, [])
        self.assertEqual(candidate.fetched, [])


if __name__ == "__main__":
    unittest.main()
