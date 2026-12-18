import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from attack_links import check_attack_links


class Regulation:
    game = "nr"
    def __init__(self, hero_rows=True):
        self.rows = {("EquipParamWeapon", 9020000): {"cells": {
            "behaviorVariationId": 902, "heroMovesetOverrideID": 284,
            "heroBehaviorVariationID": 950}}}
        if hero_rows:
            self.rows[("BehaviorParam_PC", 100950161)] = {"cells": {
                "variationId": 950, "behaviorJudgeId": 161, "refType": 0, "refId": 950161}}
            self.rows[("AtkParam_Pc", 950161)] = {"cells": {}}
    def fetch(self, wanted): pass
    def get(self, table, row_id): return self.rows.get((table, row_id))


class Report:
    def __init__(self): self.items = []
    def add(self, level, check, obj, message, **detail): self.items.append((level, message))


class HeroAttackLinksTests(unittest.TestCase):
    def check(self, reg, **entry_overrides):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            tae = root / "a284.tae"
            tae.write_bytes(b"typed-tae-fixture")
            dump = {"Schema": "EldenNR.TaeEventDumpTool.Tae.v1",
                    "Input": {"Path": str(tae), "Sha256": hashlib.sha256(tae.read_bytes()).hexdigest()},
                    "Tae": {"Member": "a284.tae", "Animations": [{"ID": 31230,
                    "Events": [{"Index": 0, "Type": 1, "Parameters": {
                    "AttackType": 0, "Source": 0, "BehaviorJudgeID": 161}}]}]}}
            (root / "dump.json").write_text(json.dumps(dump), encoding="utf-8")
            entry = dict(weaponId=9020000, eventDump="dump.json", animations=[31230],
                         variationSelector="hero-override", expectedHeroMovesetOverrideId=284)
            entry.update(entry_overrides)
            manifest = root / "links.json"
            manifest.write_text(json.dumps(dict(schema="EldenNR.PortKit.DirectWeaponAttackLinks.v1",
                                               entries=[entry])), encoding="utf-8")
            report = Report()
            check_attack_links(reg, report, manifest)
            return [level for level, message in report.items]

    def test_hero_uses_950_without_ordinary_902_rows(self):
        self.assertEqual(self.check(Regulation()), ["PASS"])

    def test_missing_hero_row_fails(self):
        self.assertIn("FAIL", self.check(Regulation(False)))

    def test_wrong_moveset_declaration_fails(self):
        self.assertEqual(self.check(Regulation(), expectedHeroMovesetOverrideId=277), ["FAIL"])

    def test_default_still_checks_ordinary_weapon_variation(self):
        self.assertIn("FAIL", self.check(Regulation(), variationSelector="weapon"))


if __name__ == "__main__": unittest.main()
