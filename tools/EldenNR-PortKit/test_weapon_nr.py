import types

import weapon_nr

SF = ["correctStrength", "correctAgility", "correctMagic", "correctFaith", "correctLuck"]


class Reg:
    def __init__(self, rows):
        self.rows = rows

    def fetch(self, wanted):
        pass

    def get(self, p, i):
        return self.rows.get((p, i))


class Rep:
    def __init__(self):
        self.items = []

    def add(self, level, check, obj, msg, **_):
        self.items.append((level, check, obj))


def pk_stub():
    return types.SimpleNamespace(
        RULES={"weaponNr": {"scalingFields": SF, "ignoreFields": "pad", "uniformWarnOnly": "Rate$"}},
        is_id=lambda v: isinstance(v, int) and v > 0,
        parse_root=lambda t: (t.split(":")[0], int(t.split(":")[1])))


PROFILE = {"rows": 3, "uniform": {"properStrength": 0, "staminaConsumptionRate": 1},
           "wepTypes": {"67": {"medianTotal": 92, "maxTotal": 107, "sortGroups": [30]}}, "maxTotal": 200,
           "materialByRarity": {"0": 0, "1": 100, "2": 200}}


def row(**cells):
    base = {"properStrength": 0, "staminaConsumptionRate": 1, "wepType": 67, "sortGroupId": 30, "swordArtsParamId": -1}
    base.update({f: 0 for f in SF})
    base.update(cells)
    return {"cells": base}


def run(cand_cells, src_cells=None, base_rows=None, donors=None, overrides=None):
    weapon_nr.native_profile = lambda pk, fields: PROFILE
    w = ("EquipParamWeapon", 62500000)
    cand = Reg({w: row(**cand_cells)})
    base = Reg(base_rows or {("EquipParamWeapon", 31000000): row(correctStrength=64, correctAgility=28)})
    src = Reg({w: row(**src_cells)}) if src_cells is not None else None
    rep = Rep()
    weapon_nr.check(None, pk_stub(), rep, cand, base, src, {}, [w], donors or {}, overrides or {})
    return rep.items


def test_scaled_keeps_donor_total_and_source_ratio():
    out = weapon_nr.scaled({"correctStrength": 64, "correctAgility": 28}, {"correctStrength": 106, "correctAgility": 152}, SF)
    assert out["correctStrength"] == 38 and out["correctAgility"] == 54


def test_verbatim_err_scaling_and_requirements_fail():
    err = {"correctStrength": 106, "correctAgility": 152}
    items = run({**err, "properStrength": 15, "staminaConsumptionRate": 1.1}, src_cells=err,
                donors={"EquipParamWeapon:62500000": "EquipParamWeapon:31000000"})
    assert ("FAIL", "scaling", "EquipParamWeapon:62500000") in items
    assert ("FAIL", "nr-system", "EquipParamWeapon:62500000") in items
    assert ("WARN", "nr-system", "EquipParamWeapon:62500000") in items


def test_nr_scaled_values_and_override_pass():
    items = run({"correctStrength": 38, "correctAgility": 54, "properStrength": 15},
                src_cells={"correctStrength": 106, "correctAgility": 152},
                overrides={"EquipParamWeapon:62500000": {"properStrength": 15}})
    assert items == []


def test_material_set_follows_rarity():
    # Troll's Hammer 23130000 in the base: rarity 2 kept the uncommon set 100 -> gold for a [2] stone.
    assert ("FAIL", "rarity-material", "EquipParamWeapon:62500000.materialSetId") in run({"rarity": 2, "materialSetId": 100})
    assert run({"rarity": 2, "materialSetId": 200}) == []
    assert run({"rarity": 3, "materialSetId": 100}) == [] and run({"rarity": 3, "materialSetId": -1}) == []
    # Coilheart 2280000 in 2.6.6: purple with -1 still went to gold for an ordinary stone.
    assert ("FAIL", "rarity-material", "EquipParamWeapon:62500000.materialSetId") in run({"rarity": 2, "materialSetId": -1})


def test_new_category_must_not_reuse_native_sort_group():
    items = run({"wepType": 90, "sortGroupId": 30, "correctStrength": 40})
    assert ("FAIL", "category", "EquipParamWeapon:62500000.sortGroupId") in items
    assert run({"wepType": 90, "sortGroupId": 97, "correctStrength": 40}) == []


class BReg(Reg):
    def __init__(self, rows, behavior, path="missing/regulation.bin"):
        super().__init__(rows)
        self.behavior, self.path = behavior, path

    def column(self, param, fields):
        return [{"id": 100000000 + r[0] * 1000 + r[1], "cells": {"variationId": r[0], "behaviorJudgeId": r[1], "refType": r[3] if len(r) == 4 else 0, "refId": r[2]}} for r in self.behavior]


def run_parity(target_rows, tae, overrides=None, atk=()):
    w = ("EquipParamWeapon", 7510000)
    weapon = {"behaviorVariationId": 12532, "spAtkcategory": 738, "wepmotionCategory": 28}
    cand = BReg({w: {"cells": weapon}, **{("AtkParam_Pc", a): {"cells": {}} for a in atk}}, target_rows)
    base = BReg({}, [])
    src = BReg({w: {"cells": {**weapon, "behaviorVariationId": 716}}}, [(716, 351, 716351), (716, 356, 716356), (716, 900, 1)])
    weapon_nr.tae_attack_judges = lambda pk, anibnd, cat, work: tae.get(cat)
    pk = pk_stub()
    pk.default_target_overlay = lambda: __import__("pathlib").Path(__file__).parent  # any dir; anibnd lookup stubbed below
    rep = Rep()
    real_exists = __import__("pathlib").Path.exists
    __import__("pathlib").Path.exists = lambda self: True if self.name == "c0000.anibnd.dcx" else real_exists(self)
    try:
        weapon_nr.check_behavior_parity(pk, rep, cand, base, src, {}, [w], overrides or {}, None)
    finally:
        __import__("pathlib").Path.exists = real_exists
    return rep.items


def test_tae_judge_missing_from_target_variation_fails():
    tae = {738: {33030: {351, 356}}, 28: {33030: {100}, 32000: {205}}}
    items = run_parity([(12532, 356, 12640011)], tae, atk=[12640011])
    assert items == [("FAIL", "behavior-parity", "EquipParamWeapon:7510000")]  # 351 missing; 900 unused by TAE


def test_tae_judges_complete_or_dropped_pass():
    tae = {738: {33030: {351, 356}}, 28: {}}
    assert run_parity([(12532, 351, 1), (12532, 356, 2)], tae, atk=[1, 2]) == []
    assert run_parity([(12532, 356, 2)], tae, overrides={"EquipParamWeapon:7510000": {"droppedJudges": [351]}}, atk=[2]) == []
    assert run_parity([(12532, 351, 1), (12532, 356, 2)], tae, atk=[1]) == [("FAIL", "behavior-parity", "EquipParamWeapon:7510000")]


def test_live_projectile_cannot_replace_source_melee_judge():
    tae = {738: {33030: {351}}, 28: {}}
    assert run_parity([(12532, 351, 2120, 1)], tae) == [("FAIL", "behavior-parity", "EquipParamWeapon:7510000")]
    assert run_parity([(12532, 351, 2120, 1)], tae,
                      overrides={"EquipParamWeapon:7510000": {"behaviorRefTypes": {"351": 1}}}) == []
    assert run_parity([(12532, 351, 2120, 1)], tae,
                      overrides={"EquipParamWeapon:7510000": {"droppedJudges": [351]}}) == []


def test_wrong_ref_type_outside_reachable_judges_is_ignored():
    tae = {738: {33030: {356}}, 28: {}}
    assert run_parity([(12532, 351, 2120, 1), (12532, 356, 2)], tae, atk=[2]) == []


def test_conditional_attack_requires_source_state_owner(tmp_path, monkeypatch):
    from pathlib import Path
    w = ('EquipParamWeapon', 7160000)
    (tmp_path / 'chr').mkdir()
    (tmp_path / 'chr/c0000.anibnd.dcx').write_bytes(b'fixture')
    class StateReg(Reg):
        path = str(tmp_path / 'regulation.bin')
        def __init__(self, states):
            super().__init__({w: {'cells': {'wepmotionCategory': 28, 'spAtkcategory': 725}}})
            self.states = states
        def column(self, param, fields):
            assert param == 'SpEffectParam'
            return [{'id': 12537020 + n, 'cells': {'stateInfo': state}} for n, state in enumerate(self.states)]
    event = lambda state: {'Type': 1, 'Parameters': {'StateInfo': state}}
    monkeypatch.setattr(weapon_nr, 'tae_animations', lambda pk, b, c, work:
                        {33030: {'Events': [event(32069), event(32070), event(2224)]}} if c == 725 else {})
    pk = pk_stub();pk.default_target_overlay = lambda: tmp_path
    source = StateReg([32069, 32070]);base = StateReg([])
    monkeypatch.setattr(weapon_nr, 'native_regulation', lambda pk: StateReg([]))
    rep = Rep()
    weapon_nr.check_attack_state_owners(pk, rep, StateReg([]), base, source, [w], tmp_path)
    assert rep.items == [('FAIL', 'attack-state-owner', 'EquipParamWeapon:7160000')]
    rep = Rep()
    weapon_nr.check_attack_state_owners(pk, rep, StateReg([32069]), base, source, [w], tmp_path)
    assert rep.items == [('FAIL', 'attack-state-owner', 'EquipParamWeapon:7160000')]
    rep = Rep()
    weapon_nr.check_attack_state_owners(pk, rep, StateReg([32069, 32070]), base, source, [w], tmp_path)
    # Both definitions exist, but no producer applies or clears them.
    assert rep.items == [('FAIL', 'attack-state-lifecycle', '-')]
    scripts = tmp_path / 'action/script';scripts.mkdir(parents=True)
    fixture = Path(__file__).parent / 'data/port-workflow-regressions/avionette-producer.hks'
    (scripts / 'c0000.hks').write_bytes(fixture.read_bytes())
    pk.write_json = lambda path, data: path.write_text(__import__('json').dumps(data), encoding='utf-8')
    rep = Rep()
    weapon_nr.check_attack_state_owners(pk, rep, StateReg([32069, 32070]), base, source, [w], tmp_path)
    assert rep.items == [('INFO', 'attack-state-lifecycle', '-')]
    assert __import__('json').loads((tmp_path / 'attack-state-lifecycle.json').read_text())['caseCount'] == 32


def test_private_state_does_not_leak_from_overridden_motion_tae(tmp_path, monkeypatch):
    # The private same-ID stage supersedes the base-motion conditional event.
    from pathlib import Path
    w = ('EquipParamWeapon', 7160000)
    (tmp_path / 'chr').mkdir();(tmp_path / 'chr/c0000.anibnd.dcx').write_bytes(b'fixture')
    class StateReg(Reg):
        path = str(tmp_path / 'regulation.bin')
        def column(self, param, fields):
            return [{'cells': {'stateInfo': 32069}}] if self is source else []
    source = StateReg({})
    cand = StateReg({w: {'cells': {'wepmotionCategory': 28, 'spAtkcategory': 725}}})
    monkeypatch.setattr(weapon_nr, 'tae_animations', lambda pk, b, c, work:
        {33030: {'Events': [{'Type': 1, 'Parameters': {'StateInfo': 32069}}]}} if c == 28 else {33030: {'Events': []}})
    pk = pk_stub();pk.default_target_overlay = lambda: tmp_path
    rep = Rep();weapon_nr.check_attack_state_owners(pk, rep, cand, cand, source, [w], tmp_path)
    assert rep.items == []


def _absence_case(mode):
    import hashlib, importlib, json, os, pathlib, subprocess, uuid
    from unittest.mock import patch
    importlib.reload(weapon_nr)
    root = pathlib.Path(os.environ['ELDENNR_TEST_WORK']).resolve()
    work = root / ('absence-' + uuid.uuid4().hex)
    assert work.resolve().is_relative_to(root)
    work.mkdir(parents=True)
    binder = work / 'fixture.bnd'; binder.write_bytes(b'binder identity fixture')
    sha = hashlib.sha256(binder.read_bytes()).hexdigest()
    pk = types.SimpleNamespace(PROJECT=work,
        load_json=lambda p: json.loads(p.read_text()),
        write_json=lambda p,d: p.write_text(json.dumps(d)))
    def extract(args, **kwargs):
        report = pathlib.Path(args[4])
        data = {'Schema':'EldenNR.BinderMergeTool.ExtractMembers.v2',
            'IdentityMode':'shortname','Binder':{'Path':str(binder),'Sha256':sha},
            'Requested':['a9999.tae'],'Missing':['a9999.tae'],'Ambiguous':[],'Extracted':[]}
        if mode == 'ambiguous': data['Ambiguous']=[{'Name':'a9999.tae'}]
        if mode == 'hash': data['Binder']['Sha256']='0'*64
        if mode == 'path': data['Binder']['Path']=str(work/'other.bnd')
        if mode == 'request': data['Requested']=['a9998.tae']
        if mode != 'stale': report.write_text(json.dumps(data))
        return subprocess.CompletedProcess(args, 1 if mode=='failure' else 4, stdout=b'',stderr=b'')
    if mode == 'stale':
        report=work/(sha[:16]+'-a9999.tae-extract.json')
        report.write_text(json.dumps({'Schema':'EldenNR.BinderMergeTool.ExtractMembers.v2',
            'IdentityMode':'shortname','Binder':{'Path':str(binder),'Sha256':sha},
            'Requested':['a9999.tae'],'Missing':['a9999.tae'],'Ambiguous':[],'Extracted':[]}))
    with patch.object(weapon_nr.subprocess,'run',side_effect=extract):
        if mode=='absent':
            assert weapon_nr.tae_attack_judges(pk,binder,9999,work) is None
            assert json.loads((work/(sha[:16]+'-a9999.tae.judges2.json')).read_text()) is None
        else:
            try: weapon_nr.tae_attack_judges(pk,binder,9999,work)
            except subprocess.CalledProcessError: pass
            else: raise AssertionError('Invalid absence evidence accepted: '+mode)


def test_tae_missing_member_bound_report():
    _absence_case('absent')


def test_tae_missing_member_rejects_ambiguity_hash_path_request_failure_stale():
    for mode in ['ambiguous','hash','path','request','failure','stale']:
        _absence_case(mode)


def test_scaling_on_dead_source_stats_fails():
    w = ("EquipParamWeapon", 62500000)
    aec = ("AttackElementCorrectParam", 4000040)
    src_cells = dict(correctStrength=51.5, correctAgility=154.5, correctMagic=154.5, correctFaith=154.5,
                     correctLuck=100, attackBasePhysics=61, attackElementCorrectId=4000040)
    flags = {"isStrengthCorrect_byPhysics": 1, "isDexterityCorrect_byPhysics": 1, "isLuckCorrect_byPhysics": 1,
             "isMagicCorrect_byMagic": 1}

    def go(cand_cells):
        weapon_nr.native_profile = lambda pk, fields: PROFILE
        src = Reg({w: row(**src_cells), aec: {"cells": flags}})
        rep = Rep()
        weapon_nr.check(None, pk_stub(), rep, Reg({w: row(**cand_cells)}),
                        Reg({("EquipParamWeapon", 31000000): row(correctStrength=8, correctAgility=76)}), src, {}, [w],
                        {"EquipParamWeapon:62500000": "EquipParamWeapon:31000000"}, {})
        return rep.items
    bad = go(dict(correctStrength=8.4, correctAgility=25.2, correctMagic=25.2, correctFaith=25.2))
    assert ("FAIL", "scaling-live-stats", "EquipParamWeapon:62500000") in bad
    assert go(dict(correctStrength=14, correctAgility=42, correctLuck=28)) == []
    assert ("FAIL", "scaling-integer", "EquipParamWeapon:62500000") in go(dict(correctStrength=14.1, correctAgility=42.4, correctLuck=27.5))
    assert ("FAIL", "scaling-live-stats", "EquipParamWeapon:62500000") in go(dict(correctStrength=14, correctAgility=70))


def test_scaling_follows_nr_class_template():
    w = ("EquipParamWeapon", 62500000)
    aec = ("AttackElementCorrectParam", 4000040)
    src_cells = dict(correctStrength=10, correctAgility=20, correctLuck=30, attackBasePhysics=61,
                     attackElementCorrectId=4000040)
    flags = {"isStrengthCorrect_byPhysics": 1, "isDexterityCorrect_byPhysics": 1, "isLuckCorrect_byPhysics": 1}
    prof = dict(PROFILE, scalingTemplates={"67": {"correctAgility,correctLuck,correctStrength": dict(
        {f: 0 for f in SF}, correctStrength=7, correctAgility=65, correctLuck=38)}})

    def go(cand_cells):
        weapon_nr.native_profile = lambda pk, fields: prof
        rep = Rep()
        weapon_nr.check(None, pk_stub(), rep, Reg({w: row(**cand_cells)}),
                        Reg({("EquipParamWeapon", 31000000): row(correctStrength=8, correctAgility=76)}),
                        Reg({w: row(**src_cells), aec: {"cells": flags}}), {}, [w],
                        {"EquipParamWeapon:62500000": "EquipParamWeapon:31000000"}, {})
        return rep.items
    # arcane is free budget: template 7/65/Arc 38 + half of 38 split 7:65 on top
    assert go(dict(correctStrength=9, correctAgility=82, correctLuck=38)) == []
    assert go(dict(correctStrength=7, correctAgility=65, correctLuck=38)) == [
        ("WARN", "scaling-template", "EquipParamWeapon:62500000")]


def test_art_carrier_missing_table_and_lost_fixed_art():
    tables = {99880003: {5340}, 430000000: {503}, 64500000: {4090, 4100}}
    # Repeating Crossbow: weapon pins 5340, drops kept the donor kick table
    out = weapon_nr.art_carrier_issues({"swordArtsTableId": 99880003}, {43500000: 430000000, 43500050: 430000000}, tables)
    assert [(l, c, i) for l, c, i, _ in out] == [("FAIL", "art-carrier-fixed", 43500000), ("FAIL", "art-carrier-fixed", 43500050)]
    # one carrier still gives the pinned art: other (affinity) pools may leave it out
    assert weapon_nr.art_carrier_issues({"swordArtsTableId": 99880003}, {43500000: 430000000, 43500050: 99880003}, tables) == []
    # Dragon-Hunter's Great Katana: carrier names a table that was never created
    out = weapon_nr.art_carrier_issues({"swordArtsTableId": -1}, {66510000: 5000, 66510060: -1}, tables)
    assert [(l, c, i) for l, c, i, _ in out] == [("FAIL", "art-carrier-table", 66510000)]
    # a family pool on a weapon without a pinned table is a design choice, not a defect
    assert weapon_nr.art_carrier_issues({"swordArtsTableId": -1}, {64500000: 64500000}, tables) == []
