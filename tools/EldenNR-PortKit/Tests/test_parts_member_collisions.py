"""Regression coverage for cache-name poisoning; all fixtures are tool-owned."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from types import SimpleNamespace

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import parts_member_collisions as gate


def member(kind='flver', name=r'W:\PARTS\BD_M_7241.FLVER', payload=b'new'):
    return dict(kind=kind, name=name, sha256=hashlib.sha256(payload).hexdigest())


def entry(*members):
    return dict(path='fixture', members=list(members))


@pytest.mark.parametrize('kind,name', [('flver', 'X.FLVER'), ('tpf', 'X.TPF'),
                                      ('skeleton', r'W:\PARTS\BD_7241\HKX\SKELETON.HKX')])
def test_each_kind_fails_with_exact_files_and_hashes(kind, name):
    idx = {'bd_m_7240.partsbnd.dcx': entry(member(kind, name, b'old')),
           'bd_m_7241.partsbnd.dcx': entry(member(kind, name, b'new'))}
    issue, = gate.conflicts(idx, {'bd_m_7241.partsbnd.dcx'})
    assert issue['level'] == 'FAIL'
    assert issue['kind'] == kind and issue['name'] == name
    assert {m['file'] for m in issue['members']} == set(idx)
    assert all(m['file'] in issue['message'] and m['sha256'] in issue['message'] for m in issue['members'])


def test_identical_bytes_name_mismatch_and_cross_tier_are_allowed():
    assert gate.conflicts({'am_m_5100.partsbnd.dcx': entry(member()),
                           'am_m_9999.partsbnd.dcx': entry(member())}, {'am_m_9999.partsbnd.dcx'}) == []
    assert gate.conflicts({'bd_m_7240.partsbnd.dcx': entry(member(payload=b'old')),
                           'bd_m_7241_l.partsbnd.dcx': entry(member())}, {'bd_m_7241_l.partsbnd.dcx'}) == []


def test_low_tier_collisions_are_not_ignored():
    idx = {'bd_m_7240_l.partsbnd.dcx': entry(member(payload=b'old')),
           'bd_m_7241_l.partsbnd.dcx': entry(member())}
    assert gate.conflicts(idx, set(idx))[0]['tier'] == 'low'


def test_paths_and_case_are_normalized_but_not_reduced_to_basename():
    idx = {'a.partsbnd.dcx': entry(member(name='W:/PARTS/X.FLVER')),
           'b.partsbnd.dcx': entry(member(name=r'w:\parts\x.flver', payload=b'old'))}
    assert len(gate.conflicts(idx, set(idx))) == 1
    idx['b.partsbnd.dcx'] = entry(member(name=r'W:\OTHER\X.FLVER', payload=b'old'))
    assert gate.conflicts(idx, set(idx)) == []


def test_old_conflicts_and_duplicates_within_one_file_do_not_block():
    idx = {'a.partsbnd.dcx': entry(member(), member(payload=b'old')),
           'b.partsbnd.dcx': entry(member(payload=b'old')),
           'new.partsbnd.dcx': entry(member(name='UNIQUE.FLVER'))}
    assert gate.conflicts(idx, {'new.partsbnd.dcx'}) == []
    assert gate.conflicts({'a.partsbnd.dcx': idx['a.partsbnd.dcx']}, {'a.partsbnd.dcx'}) == []


class FakeReader:
    def __init__(self):
        self.calls = []
    def __call__(self, paths, work):
        self.calls.append([str(p) for p in paths])
        return [dict(path=str(p), members=[member(payload=p.read_bytes())]) for p in paths]


def put(root, name, data):
    p = root / 'parts' / name
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(data)
    return p


def test_effective_overlay_and_incremental_identity_cache(tmp_path):
    base, cand, cache = [tmp_path / n for n in ('base', 'cand', 'cache')]
    put(base, 'a.partsbnd.dcx', b'old')
    put(base, 'b.partsbnd.dcx', b'new')
    put(cand, 'a.partsbnd.dcx', b'new')
    reader = FakeReader()
    first = gate.audit(cand, base, cache=cache, reader=reader)
    assert first['status'] == 'PASS' and first['parsedFiles'] == 2
    assert all(str(base / 'parts/a.partsbnd.dcx') not in call for call in reader.calls)
    second = gate.audit(cand, base, cache=cache, reader=reader)
    assert second['parsedFiles'] == 0 and second['cacheHits'] == 2 and len(reader.calls) == 1
    # Same size with a changed timestamp still invalidates exactly this file.
    path = cand / 'parts/a.partsbnd.dcx'
    before = path.stat()
    path.write_bytes(b'bad')
    os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns + 1000000))
    third = gate.audit(cand, base, cache=cache, reader=reader)
    assert third['status'] == 'FAIL' and third['parsedFiles'] == 1
    assert reader.calls[-1] == [str(path)]
    # Removing an effective peer must not resurrect a cached collision.
    (base / 'parts/b.partsbnd.dcx').unlink()
    assert gate.audit(cand, base, cache=cache, reader=reader)['status'] == 'PASS'


def test_unchanged_and_empty_candidate_do_not_decode_peers(tmp_path):
    base, cand = tmp_path/'base', tmp_path/'cand'
    put(base, 'a.partsbnd.dcx', b'same')
    put(base, 'b.partsbnd.dcx', b'old-conflict')
    put(cand, 'a.partsbnd.dcx', b'same')
    def forbidden(*args):
        pytest.fail('unchanged candidate must not decode')
    assert gate.audit(cand, base, cache=tmp_path/'cache', reader=forbidden)['changedFiles'] == 0
    empty = tmp_path/'empty'; empty.mkdir()
    assert gate.audit(empty, base, cache=tmp_path/'cache', reader=forbidden)['status'] == 'PASS'


def test_sparse_candidate_uses_explicit_effective_view(tmp_path):
    cand, view = tmp_path/'cand', tmp_path/'view'
    put(cand, 'new.partsbnd.dcx', b'new')
    put(view, 'peer.partsbnd.dcx', b'old')
    result = gate.audit(cand, '-', view, tmp_path/'cache', reader=FakeReader())
    assert result['status'] == 'FAIL' and result['effectiveFiles'] == 2


def test_parse_failure_is_fail_and_is_retried(tmp_path):
    cand = tmp_path/'cand'; put(cand, 'broken.partsbnd.dcx', b'broken')
    calls = []
    def broken(paths, work):
        calls.append(paths)
        return [dict(path=str(paths[0]), error='invalid nested anibnd')]
    for _ in range(2):
        result = gate.audit(cand, cache=tmp_path/'cache', reader=broken)
        assert result['status'] == 'FAIL' and 'invalid nested anibnd' in result['items'][0]['message']
    assert len(calls) == 2


def test_corrupted_cache_is_reparsed(tmp_path):
    cand = tmp_path/'cand'; put(cand, 'a.partsbnd.dcx', b'a')
    reader = FakeReader(); cache = tmp_path/'cache'
    gate.audit(cand, cache=cache, reader=reader)
    for p in cache.glob('*.json'): p.write_text('{broken')
    assert gate.audit(cand, cache=cache, reader=reader)['parsedFiles'] == 1


def test_assets_default_propagates_gate_fail(tmp_path, monkeypatch):
    import portkit as pk
    import port_gates, tae_toughness_refs, tae_shot_dummy, hks_default_checks, model_gates
    out = tmp_path/'assets.json'
    def asset_reader(*a, **kw):
        pk.write_json(out, dict(result='PASS', items=[], scannedMembers=0))
        return SimpleNamespace(returncode=0, stderr='')
    monkeypatch.setattr(pk.subprocess, 'run', asset_reader)
    monkeypatch.setattr(tae_toughness_refs, 'audit', lambda *a, **kw: [])
    monkeypatch.setattr(tae_shot_dummy, 'audit', lambda *a, **kw: [])
    monkeypatch.setattr(port_gates, 'asset_gates', lambda *a, **kw: [])
    monkeypatch.setattr(hks_default_checks, 'audit', lambda *a, **kw: dict(status='PASS', items=[]))
    monkeypatch.setattr(model_gates, 'audit', lambda *a, **kw: [])
    monkeypatch.setattr(gate, 'audit', lambda *a, **kw: dict(status='FAIL', parsedFiles=2,
        items=[dict(level='FAIL', check=gate.CHECK, object='parts', message='collision')]))
    args = SimpleNamespace(candidate=str(tmp_path), base='-', out=str(out), skip=[],
        hks_dispatch_profile=None, tae_followup_profile=None, tae_event_group_profile=None,
        charged_affix_profile=None)
    with pytest.raises(SystemExit) as exit:
        pk.cmd_assets(args)
    assert exit.value.code == 1
    result = pk.load_json(out)
    assert result['result'] == 'FAIL' and result['partsMemberAudit']['status'] == 'FAIL'
    assert result['items'][0]['check'] == gate.CHECK


def test_actual_binder_reader_and_nested_skeleton(tmp_path):
    pwsh = shutil.which('pwsh')
    if not pwsh:
        pytest.skip('PowerShell 7 required for SoulsFormats fixture')
    script = Path(__file__).with_name('make_parts_member_fixtures.ps1')
    subprocess.run([pwsh, '-NoProfile', '-File', str(script), '-Root', str(tmp_path)], check=True,
                   capture_output=True, text=True, encoding='utf-8')
    result = gate.audit(tmp_path/'candidate', tmp_path/'base', cache=tmp_path/'cache')
    assert result['status'] == 'FAIL'
    assert {i['kind'] for i in result['items']} == {'flver', 'tpf', 'skeleton'}
    skeleton, = [i for i in result['items'] if i['kind'] == 'skeleton']
    assert all(m['container'].endswith('.anibnd') for m in skeleton['members'])
    assert not any('A000' in i['name'] for i in result['items'])
    again = gate.audit(tmp_path/'candidate', tmp_path/'base', cache=tmp_path/'cache')
    assert again['parsedFiles'] == 0 and again['cacheHits'] == 2
    broken = tmp_path/'candidate/parts/broken.partsbnd.dcx'
    broken.write_bytes(b'not-a-binder')
    assert any('Cannot index' in i['message'] for i in
               gate.audit(tmp_path/'candidate', tmp_path/'base', cache=tmp_path/'cache')['items'])


def test_reference_truth_groups():
    expected = json.loads(Path(__file__).with_name('parts_member_reference_v9.json').read_text(encoding='utf-8'))
    index = {}
    for g in expected:
        for filename, sha in g['hashes'].items():
            index.setdefault(filename, entry())['members'].append(dict(kind=g['kind'], name=g['name'], sha256=sha))
    issues = gate.conflicts(index, set(index))
    assert len(issues) == 12
    assert {i['kind'] for i in issues} == {'flver', 'tpf', 'skeleton'}
    assert any({m['file'] for m in i['members']} == {'wp_a_8052.partsbnd.dcx', 'wp_a_1571.partsbnd.dcx'} for i in issues)
