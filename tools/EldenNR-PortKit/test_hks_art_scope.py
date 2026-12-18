"""Unported old art branches are scoped out; activation and new defects fail."""
import json
from pathlib import Path
from types import SimpleNamespace
import pytest
import hks_allocation as h
import hks_art_scope as scope
import hks_default_checks as defaults
import hks_runtime_gates as runtime
import port_gates as g
from test_hks_allocation import BASE


BRANCH = '''if c_SwordArtsID == 261 then
    if env(GetSpEffectID, 102355) == TRUE then
        SetVariable("SwordArtsSubCategory", 0)
        ExecEventAllBody("W_SwordArtsOneShot_Sub")
    elseif env(GetSpEffectID, 102356) == TRUE then
        SetVariable("SwordArtsSubCategory", 1)
        ExecEventAllBody("W_SwordArtsOneShot_Sub")
    end
end'''


def source(branch=BRANCH, extra='', mapper=None):
    reader = runtime.functions(h.NATIVE_HKS.read_text(encoding='utf-8-sig'))['GetSwordArtInfo']
    if mapper:
        import re
        reader = re.sub(r'env\(326, (\w+)\)', r'Remap(env(GetSwordArtID, \1))', reader)
        reader += '\nfunction Remap(value) ' + mapper + ' end\n'
    return (BASE + reader + '''
function GetConstVariable()
    local art_id, art_hand = GetSwordArtInfo()
    c_SwordArtsHand = art_hand
    c_SwordArtsID = art_id
end
function ExecAttack()
''' + branch + '\n' + extra + '\nend\n')


def audit(tmp_path, monkeypatch, before, after, base_types=(10,), new_types=None):
    for name, code in [('base', before), ('candidate', after)]:
        path = tmp_path/name/'action/script/c0000.hks'
        path.parent.mkdir(parents=True); path.write_text(code, encoding='utf-8')
    base = tmp_path/'base'; candidate = tmp_path/'candidate'
    (base/'regulation.bin').write_text(json.dumps(list(base_types)))
    if new_types is not None:
        (candidate/'regulation.bin').write_text(json.dumps(list(new_types)))
    (base/'chr').mkdir(); (base/'chr/c0000.behbnd.dcx').touch()
    monkeypatch.setattr(g, 'graph_inventory', lambda *a, **k: dict(eventNames=[], variableNames=[]))
    def regulation(game, path):
        def column(table, fields):
            assert game == 'nr' and table == 'SwordArtsParam' and fields == ['swordArtsType']
            return [dict(id=i, cells={'swordArtsType': value})
                    for i, value in enumerate(json.loads(Path(path).read_text()))]
        return SimpleNamespace(column=column)
    tool = SimpleNamespace(default_target_overlay=lambda: base, Regulation=regulation,
        proj=lambda p: p, load_json=lambda p: {'functions': ['ExecAttack']})
    return defaults.audit(tool, candidate, base, tmp_path/'audit', dispatch_profile='isolated-fixture')


def missing(result):
    return [x for x in result['items'] if x['check'] == 'hks-behavior-event']


def test_changed_shared_function_keeps_unchanged_unavailable_art_as_info(tmp_path, monkeypatch):
    result = audit(tmp_path, monkeypatch, source(), source(extra='env(GetStamina)'))
    assert len(missing(result)) == 2
    assert all(x['level'] == 'INFO' and x['scope'] == 'UNCHANGED_UNAVAILABLE_SWORD_ART'
               for x in missing(result))
    assert 261 not in result['swordArtAvailability']['values']


@pytest.mark.parametrize('case', ['available', 'new', 'edited', 'unguarded', 'mixed-or', 'remapped', 'constant', 'unknown'])
def test_scoping_never_excuses_new_available_or_unproven_branches(tmp_path, monkeypatch, case):
    before, after, types = source(), source(extra='env(GetStamina)'), (10,)
    if case == 'available': types = (10, 261)
    elif case == 'new': before = source(branch='')
    elif case == 'edited': after = source(branch=BRANCH.replace('102355', '102357'))
    elif case in ('unguarded', 'mixed-or'):
        branch = (BRANCH.replace('if c_SwordArtsID == 261 then', 'if TRUE then') if case == 'unguarded'
                  else BRANCH.replace('== 261 then', '== 261 or c_SwordArtsID == 10 then'))
        before, after = source(branch), source(branch, 'env(GetStamina)')
    elif case == 'remapped': after = source(extra='env(GetStamina)', mapper='if value == 10 then return 261 end return value')
    elif case == 'constant': after = source(extra='env(GetStamina)') + 'function Override() c_SwordArtsID = 261 end'
    elif case == 'unknown': after = source(extra='env(GetStamina)', mapper='return value + 251')
    result = audit(tmp_path, monkeypatch, before, after, base_types=types)
    assert len(missing(result)) == 2 and all(x['level'] == 'FAIL' for x in missing(result))


def test_parameter_only_activation_checks_unchanged_hks(tmp_path, monkeypatch):
    result = audit(tmp_path, monkeypatch, source(), source(), new_types=(10, 261))
    assert result['changedInputs'] == ['regulation.bin'] and not result['changedFunctions']
    assert result['newlyAvailableSwordArtTypes'] == [261]
    assert len(missing(result)) == 2 and all(x['level'] == 'FAIL' for x in missing(result))


@pytest.mark.parametrize('mapper', ['if value == 10 then return 261 end return value', 'return value + 251'])
def test_selector_only_activation_rechecks_unchanged_consumer(tmp_path, monkeypatch, mapper):
    before = source(mapper='return value')
    after = source(mapper=mapper)
    result = audit(tmp_path, monkeypatch, before, after)
    assert 'ExecAttack' not in result['changedFunctions']
    assert len(missing(result)) == 2 and all(x['level'] == 'FAIL' for x in missing(result))


def test_unrelated_parameter_change_reuses_hks_result(tmp_path, monkeypatch):
    result = audit(tmp_path, monkeypatch, source(), source(), new_types=(10, 20))
    assert result['status'] == 'UNCHANGED'


def test_parameter_only_overlay_without_modified_hks_is_unchanged(tmp_path):
    for name, data in [('base', b'old-param'), ('candidate', b'new-param')]:
        path = tmp_path/name; path.mkdir(); (path/'regulation.bin').write_bytes(data)
    tool = SimpleNamespace(default_target_overlay=lambda: tmp_path/'base')
    result = defaults.audit(tool, tmp_path/'candidate', tmp_path/'base', tmp_path/'audit')
    assert result['status'] == 'UNCHANGED'


@pytest.mark.parametrize('tail', ['function Write() c_SwordArtsID = 2 + 259 end',
    'function Write() _G["c_SwordArtsID"] = 261 end',
    'function Deferred(c_SwordArtsID) end', 'function Write() c_SwordArtsID, other = GetSwordArtInfo() end'])
def test_unknown_selector_writes_do_not_prove_absence(tail):
    assert scope.selector_values(source()+tail, {10}) is None


WRAP = '''
local OriginalReader = GetSwordArtInfo
function GetSwordArtInfo()
    local art_id, art_hand = OriginalReader()
    if c_Style < 2 and art_hand == 1 and art_id == 78 then
        return env(GetSwordArtID, 0), 0
    end
    return art_id, art_hand
end
'''


def test_delegating_reader_override_keeps_art_proof(tmp_path, monkeypatch):
    """a left-hand priority wrapper only re-reads an engine art, so 261 stays unreachable."""
    result = audit(tmp_path, monkeypatch, source(), source(extra='env(GetStamina)') + WRAP)
    assert len(missing(result)) == 2
    assert all(x['level'] == 'INFO' and x['scope'] == 'UNCHANGED_UNAVAILABLE_SWORD_ART' for x in missing(result))


@pytest.mark.parametrize('wrap', [
    WRAP.replace('return env(GetSwordArtID, 0), 0', 'return 261, 0'),
    WRAP.replace('return env(GetSwordArtID, 0), 0', 'return env(GetSwordArtID, 0) + 251, 0'),
    WRAP.replace('return art_id, art_hand', 'return art_id + 183, art_hand'),
    WRAP.replace('local OriginalReader = GetSwordArtInfo', 'local OriginalReader = OtherReader'),
    WRAP.replace('return env(GetSwordArtID, 0), 0', 'art_id = 261 return env(GetSwordArtID, 0), 0'),
    WRAP.replace('return env(GetSwordArtID, 0), 0', 'return Unknown(env(GetSwordArtID, 0)), 0'),
])
def test_other_reader_overrides_stay_unproven(wrap):
    assert scope.selector_values(source() + wrap, {10}) is None


def test_deferred_function_and_changed_guard_do_not_inherit_art_proof():
    code = 'function A() if c_SwordArtsID == 261 then return function() ExecEventAllBody("Missing") end end end'
    assert all('swordArtType' not in x for x in h.event_calls(code))
    code = 'function A() if c_SwordArtsID == 261 then c_SwordArtsID = 10 ExecEventAllBody("Missing") end end'
    assert all('swordArtType' not in x for x in h.event_calls(code))


@pytest.mark.parametrize('rows,level', [((1,), 'INFO'), ((1, 102355, 102356), 'FAIL')])
def test_unchanged_branch_behind_missing_speffect_row_is_info(tmp_path, monkeypatch, rows, level):
    """an exact positive SpEffect guard needs its SpEffectParam row to ever run."""
    before, after = source(BRANCH.replace('== 261', '== 10')), source(BRANCH.replace('== 261', '== 10'), 'env(GetStamina)')
    for name, code in [('base', before), ('candidate', after)]:
        path = tmp_path/name/'action/script/c0000.hks'
        path.parent.mkdir(parents=True); path.write_text(code, encoding='utf-8')
    base = tmp_path/'base'; (base/'regulation.bin').write_text('[10]')
    (base/'chr').mkdir(); (base/'chr/c0000.behbnd.dcx').touch()
    monkeypatch.setattr(g, 'graph_inventory', lambda *a, **k: dict(eventNames=[], variableNames=[]))
    def regulation(game, path):
        def column(table, fields):
            if table == 'SpEffectParam':
                return [dict(id=i, cells={}) for i in rows]
            return [dict(id=0, cells={'swordArtsType': 10})]
        return SimpleNamespace(column=column)
    tool = SimpleNamespace(default_target_overlay=lambda: base, Regulation=regulation,
        proj=lambda p: p, load_json=lambda p: {'functions': ['ExecAttack']})
    result = defaults.audit(tool, tmp_path/'candidate', base, tmp_path/'audit', dispatch_profile='isolated-fixture')
    assert len(missing(result)) == 2 and all(x['level'] == level for x in missing(result))
    if level == 'INFO':
        assert all(x['scope'] == 'UNCHANGED_UNAVAILABLE_SPEFFECT' for x in missing(result))


def test_function_literal_parameters_are_not_category_aliases():
    """`env = function(key, id, ...)` (melee catalyst shim) made env a category alias, so every
    env(GetSpEffectID, N) branch counted as private and inherited residues stopped downgrading."""
    code = '''function A() local id = env(GetEquipWeaponSpecialCategoryNumber, HAND_RIGHT) end
function B()
    local raw = env
    env = function(key, id, ...) return raw(key, id, ...) end
    env = raw
end
function C()
    if env(GetSpEffectID, 102355) == TRUE then ExecEventAllBody("W_Residue") end
    if id == 250 then ExecEventAllBody("W_Private") end
end'''
    calls = {x['event']: x['privateCategoryBranch'] for x in h.event_calls(code)}
    assert calls == {'W_Residue': False, 'W_Private': True}
