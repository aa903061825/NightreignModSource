"""Switch HUD zero slots must not disappear under general reference sentinels."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import weapon_nr


class HudSpells(unittest.TestCase):
    def test_missing_zero_is_a_real_magic_branch(self):
        self.assertEqual(weapon_nr.hud_spell_issues({"equippedSpell_R1": 0, "equippedSpell_R2": 0}, lambda i: False),
                         [{"field": "equippedSpell_R1", "value": 0}, {"field": "equippedSpell_R2", "value": 0}])

    def test_negative_slots_and_defined_caster_spells_are_preserved(self):
        self.assertEqual(weapon_nr.hud_spell_issues({"equippedSpell_R1": -1, "equippedSpell_R2": 4000}, lambda i: i == 4000), [])

    def test_other_missing_nonnegative_spells_fail(self):
        self.assertEqual(weapon_nr.hud_spell_issues({"equippedSpell_R1": 999999}, lambda i: False),
                         [{"field": "equippedSpell_R1", "value": 999999}])

    def test_do_not_assume_zero_is_always_missing(self):
        self.assertEqual(weapon_nr.hud_spell_issues({"equippedSpell_R1": 0}, lambda i: i == 0), [])


if __name__ == "__main__":
    unittest.main()
