"""Focused regressions for synchronization's decision-critical boundaries."""
import copy
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import portkit as pk
import sync


class FakeReg:
    def __init__(self, rows, path="fixture"):
        self.path = str(path)
        self.rows = {}
        for table, entries in rows.items():
            for rid, cells in entries:
                rs = self.rows.setdefault((table, rid), [])
                rs.append({"id": rid, "occ": len(rs), "cells": cells})

    def fetch(self, wanted):
        pass

    def get(self, table, rid):
        return self.rows.get((table, rid), [None])[0]

    def column(self, table, fields):
        return [{**r, "cells": {k: v for k, v in r["cells"].items() if k in fields}}
                for (t, _), rs in self.rows.items() if t == table for r in rs]

    def param_type(self, table):
        return {"SpEffectParam": "SP_EFFECT_PARAM_ST"}.get(table)


class SyncTests(unittest.TestCase):
    def test_costs_sentinels_rates_and_signed_amounts(self):
        self.assertEqual(sync.normalize(pk, "Magic", {"mp": 50, "stamina": -1, "mp_charge": 0, "flag": 1}),
                         {"mp": 5, "stamina": -1, "mp_charge": 0, "flag": 1})
        c = sync.normalize(pk, "SpEffectParam", {"changeStaminaPoint": -16, "changeMpPoint": -1, "changeMpRate": -0.21})
        self.assertEqual(c, {"changeStaminaPoint": -1.6, "changeMpPoint": -0.1, "changeMpRate": -0.21})

    def test_type_changes_are_excluded(self):
        self.assertEqual(sync.normalize(pk, "Magic", {"mp": 50, "state": 255}, {"state"}), {"mp": 5})

    def test_reference_ids_are_remapped_without_scaling(self):
        m = sync.EvidenceMap()
        m.add("SpEffectParam", 55, 12500, {"kind": "explicit"})
        self.assertEqual(sync.normalize(pk, "Magic", {"mp": 50, "refId": 55}, mappings=m,
                                         edges=[{"field": "refId", "to": "SpEffectParam:55"}]), {"mp": 5, "refId": 12500})

    def test_semantic_relation_and_duplicate_reference_values(self):
        m = sync.EvidenceMap()
        m.add("BehaviorParam_PC", 100700100, 12500001, {"kind": "explicit"})
        m.add("SpEffectParam", 55, 12555, {"kind": "explicit"})
        m.add("SpEffectParam", 66, 12566, {"kind": "explicit"})
        edges = [{"field": "behaviorVariationId", "to": "BehaviorParam_PC:100700100"},
                 {"field": "refId", "to": "SpEffectParam:55"}, {"field": "refId", "to": "SpEffectParam:66"}]
        self.assertEqual(sync.normalize(pk, "EquipParamWeapon", {"behaviorVariationId": 700, "refId": 55}, mappings=m, edges=edges),
                         {"behaviorVariationId": 700, "refId": 12555})

    def test_duplicate_groups_normalize_only_source(self):
        m = sync.EvidenceMap()
        m.add("SpEffectParam", 55, 12555, {"kind": "explicit"})
        src = [{"cells": {"mp": 50, "refId": 55}}, {"cells": {"mp": 60, "refId": 55}}]
        tgt = [{"cells": {"mp": 6, "refId": 12555}}, {"cells": {"mp": 5, "refId": 12555}}]
        ss, ts = sync.occurrence_groups(pk, "Magic", src, tgt, set(), m, [{"field": "refId", "to": "SpEffectParam:55"}])
        self.assertEqual(ss, ts)

    def test_target_variants_use_actual_origin_links(self):
        reg = FakeReg({"EquipParamWeapon": [(7000000, {"originEquipWep": 7000000}),
                                            (7000001, {"originEquipWep": 7000000}),
                                            (7000060, {"originEquipWep": 8000000}),
                                            (12345678, {"originEquipWep": 7000000})]})
        self.assertEqual(sync.target_variants(reg, {7000000}), {7000000, 7000001, 12345678})

    def test_existing_normalization_exclusions_are_not_trait_proposals(self):
        self.assertIn("移除", sync.difference_action(pk, "SpEffectParam", 1929001, "目标缺行"))
        self.assertIn("移除", sync.difference_action(pk, "EquipParamWeapon", 7000000, "特殊效果", "residentSpEffectId", 1929001))
        self.assertIn("不单独", sync.difference_action(pk, "SpEffectParam", 5070000, "特殊效果"))

    def test_ailment_class_and_simple_names(self):
        self.assertEqual(sync.classify(pk, "SpEffectParam", "poizonAttackPower", {"poizonAttackPower": 55}), "异常积蓄")
        self.assertEqual(sync.simple_effect(pk, {"artsConsumptionRate": 0.9})["name"], "战技消耗-")
        self.assertEqual(sync.simple_effect(pk, {}, "提升冲刺攻击造成的伤害")["name"], "冲刺攻击+")
        self.assertEqual(sync.simple_effect(pk, {}, "提升跳跃攻击造成的伤害")["name"], "跳跃攻击+")
        self.assertEqual(sync.simple_effect(pk, {}, "强化奔跑攻击")["name"], "冲刺攻击+")
        self.assertEqual(sync.simple_effect(pk, {}, "强化跳跃攻击与冲刺攻击")["name"], "跳跃冲刺攻击+")
        self.assertIsNone(sync.simple_effect(pk, {"artsConsumptionRate": -1}))
        self.assertEqual(sync.simple_effect(pk, {"artsConsumptionRate": 0})["name"], "战技消耗-")
        self.assertEqual(sync.classify(pk, "SpEffectParam", "magicSubCategoryChange1", {"magicSubCategoryChange1": 8}), "特殊效果")

    def test_spell_school_kind_uses_real_shared_fields_and_flags(self):
        facts = sync.school_facts(pk, {"magicSubCategoryChange2": 28, "magParamChange": 0, "miracleParamChange": 1})
        self.assertEqual((facts[0]["kind"], facts[0]["id"], facts[0]["field"]), ("miracle", 28, "magicSubCategoryChange2"))
        ambiguous = sync.school_facts(pk, {"magicSubCategoryChange3": 124, "magParamChange": 1, "miracleParamChange": 1})
        self.assertEqual(ambiguous[0]["kind"], "unknown")

    def test_mapping_sets_are_not_zipped(self):
        m = sync.EvidenceMap()
        sync.explicit_maps({"sourceIds": [1, 2], "targetIds": [101, 102]}, {"kind": "fixture"}, m)
        self.assertFalse(m.claims)
        sync.explicit_maps({"table": "Bullet", "sourceId": 1, "targetId": 101}, {"kind": "fixture"}, m)
        self.assertEqual(m.get(("Bullet", 1)), 101)

    def test_conflicting_evidence_does_not_pick_a_winner(self):
        m = sync.EvidenceMap()
        m.add("Bullet", 1, 101, {"kind": "a"})
        m.add("Bullet", 1, 102, {"kind": "b"})
        self.assertIsNone(m.get(("Bullet", 1)))
        self.assertEqual(len(m.export()["conflicts"]), 1)

    def test_effective_dlc_text_overrides_base(self):
        with patch.object(pk, "port_read", return_value={"fmg": [
            {"fmg": "AttachEffectName", "entries": {"101": "旧名"}},
            {"fmg": "AttachEffectName_dlc01", "entries": {"101": "正确名称"}}]}):
            self.assertEqual(pk.text_lookup(Path("fixture"), "AttachEffectParam", [101])[101]["AttachEffectName"], "正确名称")

    def test_nr_donor_is_not_an_err_source_map(self):
        m = sync.EvidenceMap()
        sync.explicit_maps({"table": "EquipParamWeapon", "rowId": 7130000, "donorRowId": 7050000,
                            "donor": "/inputs/base/regulation.bin"}, {"kind": "fixture"}, m)
        self.assertFalse(m.claims)

    def test_er_donor_has_explicit_pair_evidence(self):
        m = sync.EvidenceMap()
        sync.explicit_maps({"table": "Bullet", "rowId": 12500, "donorRowId": 10,
                            "donor": "/inputs/err/regulation.bin", "donorIsSource": True}, {"kind": "fixture"}, m)
        self.assertEqual(m.get(("Bullet", 10)), 12500)

    def test_template_and_amount_labels_are_not_source_ids(self):
        m = sync.EvidenceMap()
        sync.explicit_maps({"table": "SpEffectParam", "rowId": 12000, "donorRowId": 0, "donor": "/inputs/err/regulation.bin",
                            "afterName": "NR recovery; source amount 10 / native 1"}, {"kind": "fixture"}, m)
        self.assertFalse(m.claims)

    def test_legacy_typed_source_row_label(self):
        m = sync.EvidenceMap()
        sync.explicit_maps({"type": "SpEffectParam", "id": 12530310, "semanticName": "Magma frost closure; source 141600; NR state/clear owner"},
                           {"kind": "fixture"}, m)
        self.assertEqual(m.get(("SpEffectParam", 141600)), 12530310)
        sync.explicit_maps({"type": "SpEffectVfxParam", "id": 12530400, "semanticName": "C curved source VFX 5844"}, {"kind": "fixture"}, m)
        self.assertEqual(m.get(("SpEffectVfxParam", 5844)), 12530400)

    def test_combined_buildup_does_not_hide_another_effect(self):
        src = FakeReg({"EquipParamWeapon": [(7000000, {"spEffectBehaviorId0": 99})],
                       "SpEffectParam": [(99, {"poizonAttackPower": 55, "physicsAttackRate": 1.1})]})
        item = {"name": "测试短剑"}
        compare = sync.catalog_tools(pk)
        with patch.object(compare, "fmg", return_value={}):
            effects = sync.mechanism_design(pk, src, "EquipParamWeapon:7000000", item,
                [{"from": "EquipParamWeapon:7000000", "field": "spEffectBehaviorId0", "to": "SpEffectParam:99"}], [], {}, compare)
        self.assertEqual({e["category"] for e in effects}, {"异常积蓄", "特殊效果"})
        self.assertFalse(next(e for e in effects if e["category"] == "异常积蓄")["requiresIntrinsic"])


class IntrinsicTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="portkit-sync-test-")
        self.root = Path(self.tmp.name)
        self.cpath = self.root / "candidate/regulation.bin"
        self.bpath = self.root / "base/regulation.bin"
        self.spath = self.root / "source.bin"
        for p in (self.cpath, self.bpath, self.spath):
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(str(p).encode())
        self.msg = self.cpath.parent / "msg/zhocn"
        self.msg.mkdir(parents=True)
        self.rows = {"EquipParamWeapon": [(7000000, {"residentSpEffectId": -1, "spEffectBehaviorId0": -1})],
                     "EquipParamCustomWeapon": [(7000000, {"targetWeaponId": 7000000, "isCursed": 0, "attachEffectTableId_1": 8})],
                     "AttachEffectTableParam": [(8, {"attachEffectId": 9, "chanceWeight": 100, "chanceWeight_dlc": 100})],
                     "AttachEffectParam": [(9, {"onHitSpEffect": 3, "attachTextId": 101, "statusIconId": 20207})],
                     "SpEffectParam": [(3, {"physicsAttackRate": 1.1}), (106000, {"poizonAttackPower": 30, "wepParamChange": 3})]}
        self.native = FakeReg({"SpEffectParam": [(106000, {"poizonAttackPower": 30, "wepParamChange": 3})]})
        self.texts = {101: {"AttachEffectName": "跳跃攻击+", "AttachEffectInfo": "提升跳跃攻击造成的伤害"}}
        self.old_texts = copy.deepcopy(self.texts)
        self.decision = {"requiredAttachEffectIds": [9]}
        self.effect = {"requiresIntrinsic": True, "weaponBuildup": False, "category": "简单效果"}

    def tearDown(self):
        self.tmp.cleanup()

    def check(self, old_rows=None):
        plan = {"schema": "EldenNR.PortKit.SyncDiff.v1", "source": {"regulation": str(self.spath), "sha256": sync.digest(self.spath)},
                "target": {"sha256": sync.digest(self.bpath)},
                "objects": [{"source": "EquipParamWeapon:7000000", "targetId": 7000000, "effects": [self.effect], "sourceVariantIds": getattr(self, "source_variants", [])}],
                "decisions": {"EquipParamWeapon:7000000": self.decision}}
        path = self.root / "plan.json"
        pk.write_json(path, plan)
        a = SimpleNamespace(sync_plan=str(path), skip=[])
        rep = pk.Report()
        cand = FakeReg(self.rows, self.cpath)
        base = FakeReg(old_rows or {}, self.bpath)
        def text_lookup(folder, table, ids):
            if ids:
                if folder == self.msg:
                    self.assertIn(101, ids)  # actual attachTextId, not AttachEffectParam ID
                else:
                    self.assertTrue(set(ids) <= self.old_texts.keys())
            return self.texts if folder == self.msg else self.old_texts
        with patch.object(pk, "Regulation", return_value=self.native), patch.object(pk, "text_lookup", side_effect=text_lookup):
            sync.check_intrinsics(a, pk, rep, cand, base, [("EquipParamWeapon", 7000000)], self.msg, getattr(self, "forward", {}))
        return rep

    def test_complete_chain_and_actual_text_id_pass(self):
        self.assertEqual(self.check().count("FAIL"), 0)

    def test_unbound_new_effect_cannot_use_an_unrelated_native_leaf(self):
        self.decision = {}
        self.assertTrue(any(i["check"] == "intrinsic-coverage" for i in self.check().items))

    def test_each_noncursed_carrier_is_required(self):
        self.rows["EquipParamCustomWeapon"].append((7000060, {"targetWeaponId": 7000000, "isCursed": 0, "attachEffectTableId_1": -1}))
        self.assertTrue(any(i["check"] == "intrinsic-carrier-coverage" for i in self.check().items))

    def test_missing_info_fails(self):
        del self.texts[101]["AttachEffectInfo"]
        self.assertTrue(any(i["check"] == "intrinsic-text" for i in self.check().items))

    def test_missing_icon_fails(self):
        self.rows["AttachEffectParam"][0][1]["statusIconId"] = -1
        self.assertTrue(any(i["check"] == "intrinsic-icon" for i in self.check().items))

    def test_missing_effect_fails(self):
        self.rows["SpEffectParam"] = []
        self.assertTrue(any(i["check"] == "intrinsic-chain" and "缺 SpEffect" in i["message"] for i in self.check().items))

    def test_missing_effect_successor_fails(self):
        self.rows["SpEffectParam"][0][1]["cycleOccurrenceSpEffectId"] = 999999
        self.assertTrue(any(i["check"] == "intrinsic-chain" and "后继缺行" in i["message"] for i in self.check().items))

    def test_native_variant_inherits_sync_requirements(self):
        self.rows["EquipParamWeapon"].append((7000001, {"originEquipWep": 7000000, "spEffectBehaviorId0": -1}))
        self.rows["EquipParamCustomWeapon"].append((7000001, {"targetWeaponId": 7000001, "isCursed": 0, "attachEffectTableId_1": -1}))
        self.assertTrue(any(i["check"] == "intrinsic-required" and i["object"] == "EquipParamWeapon:7000001" for i in self.check().items))

    def test_missing_table_fails(self):
        self.rows["AttachEffectTableParam"] = []
        self.assertTrue(any(i["check"] == "intrinsic-chain" and "缺 AttachEffectTable" in i["message"] for i in self.check().items))

    def test_inherited_missing_random_slot_does_not_block_complete_required_leaf(self):
        self.rows["EquipParamCustomWeapon"][0][1]["attachEffectTableId_5"] = 12100000
        self.assertEqual(self.check(copy.deepcopy(self.rows)).count("FAIL"), 0)

    def test_inherited_missing_required_leaf_is_still_rejected(self):
        self.rows["AttachEffectTableParam"] = []
        report = self.check(copy.deepcopy(self.rows))
        self.assertTrue(any(i["check"] == "intrinsic-required" for i in report.items))

    def test_missing_leaf_fails(self):
        self.rows["AttachEffectParam"] = []
        self.assertTrue(any(i["check"] == "intrinsic-chain" and "叶缺定义" in i["message"] for i in self.check().items))

    def test_random_pool_cannot_satisfy_intrinsic(self):
        self.rows["AttachEffectTableParam"].append((8, {"attachEffectId": 10, "chanceWeight": 100}))
        self.assertGreater(self.check().count("FAIL"), 0)

    def test_native_name_is_preserved(self):
        self.old_texts[101]["AttachEffectName"] = "绝望的庇佑"
        self.assertTrue(any(i["check"] == "intrinsic-name" for i in self.check(self.rows).items))

    def test_ailment_in_fixed_leaf_fails(self):
        self.rows["AttachEffectParam"][0][1]["onHitSpEffect"] = 106000
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertTrue(any(i["check"] == "buildup-in-intrinsic" for i in self.check().items))

    def test_ailment_hidden_in_trait_successor_fails(self):
        self.rows["SpEffectParam"][0][1]["cycleOccurrenceSpEffectId"] = 106000
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 106000
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertTrue(any(i["check"] == "buildup-in-intrinsic" for i in self.check().items))

    def test_blessing_name_preservation_uses_old_text_id(self):
        old = copy.deepcopy(self.rows)
        old["AttachEffectParam"][0][1]["attachTextId"] = 102
        self.old_texts[102] = {"AttachEffectName": "绝望的庇佑", "AttachEffectInfo": "旧说明"}
        self.assertTrue(any(i["check"] == "intrinsic-name" for i in self.check(old).items))

    def test_unchanged_native_script_leaf_is_outside_new_grant_scope(self):
        self.rows["EquipParamCustomWeapon"][0][1]["attachEffectTableId_2"] = 11
        self.rows["AttachEffectTableParam"].append((11, {"attachEffectId": 12, "chanceWeight": 100}))
        self.rows["AttachEffectParam"].append((12, {"attachTextId": 101, "statusIconId": 20207}))
        self.assertEqual(self.check(copy.deepcopy(self.rows)).count("FAIL"), 0)

    def test_native_buildup_is_on_weapon_and_uses_native_owner(self):
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 106000
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertEqual(self.check().count("FAIL"), 0)

    def prepare_distinct_variant_buildup(self):
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 30}}
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 106000
        self.source_variants = [7000500]
        self.forward = {("EquipParamWeapon", 7000500): 7000001}
        self.decision["variantDecisions"] = {"7000500": {"targetId": 7000001, "effects": [{"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"bloodAttackPower": 30}}]}}
        self.rows["EquipParamWeapon"].append((7000001, {"originEquipWep": 7000000, "spEffectBehaviorId0": 105000}))
        self.rows["EquipParamCustomWeapon"].append((7000001, {"targetWeaponId": 7000001, "isCursed": 0, "attachEffectTableId_1": 8}))
        self.rows["SpEffectParam"].append((105000, {"bloodAttackPower": 30, "wepParamChange": 3}))
        self.native.rows[("SpEffectParam", 105000)] = [{"id": 105000, "occ": 0, "cells": {"bloodAttackPower": 30, "wepParamChange": 3}}]

    def test_source_variant_has_its_own_native_buildup(self):
        self.prepare_distinct_variant_buildup()
        self.assertEqual(self.check().count("FAIL"), 0)

    def test_variant_decision_rejects_unlisted_source(self):
        self.prepare_distinct_variant_buildup()
        self.source_variants = []
        self.assertTrue(any(x["check"] == "sync-variant" and x["level"] == "FAIL" for x in self.check().items))

    def test_variant_decision_rejects_wrong_target_mapping(self):
        self.prepare_distinct_variant_buildup()
        self.forward[("EquipParamWeapon", 7000500)] = 7000002
        self.assertTrue(any(x["check"] == "sync-variant" and x["level"] == "FAIL" for x in self.check().items))

    def test_variant_decision_rejects_wrong_origin_root(self):
        self.prepare_distinct_variant_buildup()
        self.rows["EquipParamWeapon"][-1][1]["originEquipWep"] = 8000000
        self.assertTrue(any(x["check"] == "sync-variant" and x["level"] == "FAIL" for x in self.check().items))

    def test_private_buildup_clone_uses_exact_current_base_seed(self):
        self.rows["SpEffectParam"].append((126001, {"poizonAttackPower": 55, "wepParamChange": 3, "vfxId": 777}))
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 126001
        self.decision["nativeAilmentOwners"] = {"126001": 106000}
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        current = {"SpEffectParam": [(106000, {"poizonAttackPower": 30, "wepParamChange": 3, "vfxId": 777})]}
        self.assertEqual(self.check(current).count("FAIL"), 0)
        self.rows["SpEffectParam"][-1][1]["vfxId"] = 778
        self.assertTrue(any(i["check"] == "weapon-native-buildup" and i["level"] == "FAIL" for i in self.check(current).items))

    def test_private_buildup_clone_requires_full_native_seed(self):
        self.rows["SpEffectParam"].append((126001, {"poizonAttackPower": 55, "wepParamChange": 3}))
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 126001
        self.decision["nativeAilmentOwners"] = {"126001": 106000}
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertEqual(self.check().count("FAIL"), 0)
        self.rows["SpEffectParam"][-1][1]["wepParamChange"] = 1
        self.assertTrue(any(i["check"] == "weapon-native-buildup" and i["level"] == "FAIL" for i in self.check().items))

    def test_private_buildup_clone_cannot_hide_an_extra_effect(self):
        self.rows["SpEffectParam"].append((126001, {"poizonAttackPower": 55, "wepParamChange": 3, "physicsAttackRate": 1.1}))
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 126001
        self.decision["nativeAilmentOwners"] = {"126001": 106000}
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertTrue(any(i["check"] == "weapon-native-buildup" and i["level"] == "FAIL" for i in self.check().items))

    def test_err_buildup_owner_is_rejected(self):
        self.rows["SpEffectParam"].append((106005, {"poizonAttackPower": 55, "wepParamChange": 3}))
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 106005
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertTrue(any(i["check"] == "weapon-native-buildup" and i["level"] == "FAIL" for i in self.check().items))

    def test_native_id_cannot_hide_er_status_definition(self):
        self.native.rows[("SpEffectParam", 106000)][0]["cells"]["stateInfo"] = 2
        self.rows["SpEffectParam"][1][1]["stateInfo"] = 999
        self.rows["EquipParamWeapon"][0][1]["spEffectBehaviorId0"] = 106000
        self.effect = {"requiresIntrinsic": False, "weaponBuildup": True, "fields": {"poizonAttackPower": 55}}
        self.assertTrue(any(i["check"] == "weapon-native-buildup" and i["level"] == "FAIL" for i in self.check().items))

    def test_body_grant_requires_explicit_route_and_exact_ids(self):
        self.rows["AttachEffectParam"][0][1]["onHitSpEffect"] = -1
        self.assertGreater(self.check().count("FAIL"), 0)
        self.rows["EquipParamWeapon"][0][1]["residentSpEffectId"] = 3
        self.decision.update(grantRoute="weapon-body", requiredSpEffectIds=[3])
        self.assertEqual(self.check().count("FAIL"), 0)


if __name__ == "__main__":
    unittest.main()
