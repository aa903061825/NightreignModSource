"""Regression guards and a limited static native charge-recovery model.

The model covers the ordinary local-player charge branch in EXE SHA9545...:
48B570 consumes, 48BE50 pauses one frame, 48C002 restores nonpositive totals,
48C03B accrues elapsed, and 508480 multiplies active cooldown factors. It is
not a runtime reproduction and does not model character animations or UI.
"""
import copy
from dataclasses import dataclass
import unittest

from skill_cooldown_checks import MARKER, NATIVE_PAUSE, MARKER_FIELDS, check


class Rows:
    def __init__(self, marker=1):
        cells = dict(MARKER_FIELDS)
        cells["characterSkillCooldownReduction"] = marker
        self.rows = {MARKER: [{"cells": cells}],
                     NATIVE_PAUSE: [{"cells": {"characterSkillCooldownReduction": 0,
                                              "effectEndurance": -1, "stateInfo": 704}}]}

    def fetch(self, wanted):
        pass

    def get(self, table, row_id):
        found = self.rows.get((table, row_id), [])
        return found[0] if found else None


class Findings:
    def __init__(self):
        self.items = []

    def add(self, level, check_name, owner, message, **details):
        self.items.append({"level": level, "check": check_name, **details})


@dataclass
class NativeChargeModel:
    multiplier: float
    base: float = 12.0
    charges: int = 1
    capacity: int = 1
    elapsed: float = 0.0

    def __post_init__(self):
        self.total = self.base * self.multiplier

    def consume(self):
        self.charges = max(0, self.charges - 1)

    def update(self, delta, pause=False):
        if pause:
            return
        if self.total <= 0:
            self.charges = self.capacity
            self.elapsed = 0.0
            self.total = self.base * self.multiplier
        elif self.charges < self.capacity:
            self.elapsed += delta
            while self.charges < self.capacity and self.elapsed >= self.total:
                self.elapsed -= self.total
                self.charges += 1
                self.total = self.base * self.multiplier
            if self.charges == self.capacity:
                self.elapsed = 0.0
        else:
            self.elapsed = 0.0
            self.total = self.base * self.multiplier


class SkillCooldownChecks(unittest.TestCase):
    def findings(self, candidate, base=None):
        report = Findings()
        check(candidate, base or Rows(0), report, {MARKER})
        return report.items

    def test_current_zero_marker_fails_and_neutral_fix_passes(self):
        self.assertEqual([x["level"] for x in self.findings(Rows(0))], ["FAIL", "PASS"])
        self.assertEqual([x["level"] for x in self.findings(Rows(1))], ["PASS", "PASS"])

    def test_lifecycle_and_replacement_are_part_of_contract(self):
        for field, bad_value in (("effectEndurance", 6), ("stateInfo", 704),
                                 ("replaceSpEffectId", 704000),
                                 ("cycleOccurrenceSpEffectId", 704000),
                                 ("atkOccurrenceSpEffectId", 704000)):
            with self.subTest(field=field):
                rows = Rows()
                rows.get(*MARKER)["cells"][field] = bad_value
                self.assertEqual(self.findings(rows)[0]["level"], "FAIL")

    def test_native_pause_full_row_is_protected(self):
        for field, bad_value in (("characterSkillCooldownReduction", 1), ("stateInfo", 0)):
            rows = Rows()
            rows.get(*NATIVE_PAUSE)["cells"][field] = bad_value
            self.assertEqual(self.findings(rows)[1]["level"], "FAIL")

    def test_duplicate_marker_is_rejected(self):
        rows = Rows()
        rows.rows[MARKER].append(copy.deepcopy(rows.rows[MARKER][0]))
        self.assertEqual(self.findings(rows)[0]["level"], "FAIL")

    def test_unrelated_scope_does_not_scan_or_report(self):
        class NoRead:
            def fetch(self, wanted):
                raise AssertionError("unrelated scope read")
        report = Findings()
        check(NoRead(), NoRead(), report, {("SpEffectParam", 704000)})
        self.assertEqual(report.items, [])

    def test_selected_weapon_zero_fails_neutral_passes_without_buff_restrictions(self):
        key = ("SpEffectParam", 5101101)
        for factor, expected in ((0, "FAIL"), (1, "PASS")):
            rows = Rows()
            rows.rows[key] = [{"cells": {"characterSkillCooldownReduction": factor,
                                        "effectEndurance": 6, "stateInfo": 50,
                                        "cycleOccurrenceSpEffectId": 99217615}}]
            report = Findings()
            check(rows, Rows(), report, {key})
            self.assertEqual([i["level"] for i in report.items], [expected, "PASS"])

    def test_weapon_scope_reads_only_selected_known_rows_and_unrelated_reads_none(self):
        key = ("SpEffectParam", 5100000)
        class ScopedRows(Rows):
            def fetch(self, wanted):
                if wanted != {"SpEffectParam": {key[1], NATIVE_PAUSE[1]}}:
                    raise AssertionError("known rows outside requested closure were read")
        rows = ScopedRows()
        rows.rows[key] = [{"cells": {"characterSkillCooldownReduction": 1}}]
        rows.rows[("SpEffectParam", 5100050)] = [{"cells": {"characterSkillCooldownReduction": 0}}]
        report = Findings()
        check(rows, Rows(), report, {key})
        self.assertEqual([i["level"] for i in report.items], ["PASS", "PASS"])
        class NoRead:
            def fetch(self, wanted):
                raise AssertionError("unrelated zero effect caused a read")
        report = Findings()
        check(NoRead(), NoRead(), report, {("SpEffectParam", 12345678)})
        self.assertEqual(report.items, [])

    def test_zero_refills_first_unpaused_frame_after_real_consume(self):
        model = NativeChargeModel(0)
        model.consume()
        self.assertEqual(model.charges, 0)
        model.update(10, pause=True)
        self.assertEqual(model.charges, 0)
        model.update(1 / 60)
        self.assertEqual(model.charges, 1)
        self.assertEqual(model.total, 0)

    def test_neutral_retains_twelve_seconds_and_pause(self):
        model = NativeChargeModel(1)
        model.consume()
        model.update(10, pause=True)
        self.assertEqual(model.elapsed, 0)
        model.update(11)
        self.assertEqual(model.charges, 0)
        model.update(1)
        self.assertEqual(model.charges, 1)
        self.assertEqual(model.total, 12)


if __name__ == "__main__":
    unittest.main()
