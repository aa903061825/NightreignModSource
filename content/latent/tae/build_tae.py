"""卡利亚的盟誓。


The wave starts on a Type2 BulletBehavior event in the move, gated by a private
StateInfo that HKS keeps on the player only while the card is held.

Targets (every Standard animation of c0000.anibnd that has Type1 melee windows):
  heavy     030500-030599, 032500-032599 (uncharged, charged, follow-ups)
  counter   030700, 032700
  finisher  the highest 0300x0 / 0320x0 of the member (last R1 of the combo)
For every Type1 window start t0 (windows starting < 0.2 s after a kept one share it):
  t0        judge 9705 dummy 10120  blade-tip probe A   (right weapon dummy 120)
  t0 + 2f   judge 9705 dummy 10120  blade-tip probe B
  t0 + 3f   judge 9706 dummy 220    wave root 9795010 (GF picks the element variant and rolls it onto the swing)
All StateInfo 2401 (SpEffect 8973264, HKS). Events are cloned from the native charged-wave event of a20.tae 030500
(dummy 220, judge 9005, StateInfo 2211) and patched one field per stage, like the weapon master.
A clone that would land on an identical native event (same type/time/params) moves one frame later.
ImportOtherAnim stubs play their source animation's events; stubs whose source is not a target stay without waves.

血星的盟誓: the HKS swing check is native SpEffect 31, which 78 of
192 weapon movesets never add (ER ports; Rellana's Twin Blades a60 has none in 100 attacks). Every Standard 030000-039999
animation with Type1 windows and no SpEffect-31 event gets a Type66 SpEffect 8973265 event (3 frames) at each window start
(same merge as the waves), cloned from the native a20 030000 SpEffect-31 event and patched to 8973265.
元素超载: the Gravity Orb cast a535 45010 fires Magic 8020 RefId1 at
1.1 s (event 64 CastHighlightedMagic: dummy 845, byte 8 RefType 0, byte 9 = 1, Source 3 = skill weapon). A clone at frame
10 with RefType 1 and byte 9 = 0 (like a538's extra RefId2 events) fires RefId2 = probe 9795028 (reg build_reg.py), which
GF turns into the triggered rod for 元素超载 owners. Cloned from a535 itself (CAST_PROBE).
the clone kept the orb's dummy 845, which at frame 10 is a hand
point still moving; the rod now launches from dummy 7 like the native rod cast (a537 45010 at 0.5 s).
usage: py -3 -I tae/build_tae.py   (writes tae/src, tae/work, tae/assets, tae/plan.json, overlay/chr/c0000.anibnd.dcx)
"""
import concurrent.futures as cf
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

W = Path(__file__).resolve().parents[1]
T = Path(os.environ.get('RL_TAE_DIR', W / 'tae'))
sys.path.insert(0, str(W / 'tae'))
import tcache  # noqa: E402
from carian_targets import targets, windows  # noqa: E402

P = Path(__file__).resolve().parents[3]
BASE_ANIBND = Path(os.environ.get('RL_BASE_ANIBND', W / 'base/chr/c0000.anibnd.dcx'))
OUT_ANIBND = Path(os.environ.get('RL_OUT_ROOT', W / 'overlay')) / 'chr/c0000.anibnd.dcx'
EXE = P / 'tools/TaeExactEventEditTool/bin/TaeExactEventEditTool.exe'
BMT = P / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
STATE, TEMPLATE_STATE = 2401, 2211
TEMPLATE = {'member': 'a20.tae', 'anim': 30500, 'startTimeBits': 1060320051, 'endTimeBits': 1060879292, 'unk04': 0,
            'parametersHex': 'DC000000000000002D2300000000A3080000FF00000000000000000000000000'}
TEMPLATE_DUMMY, TEMPLATE_JUDGE = 220, 9005
PROBE, WAVE, TIP = 9705, 9706, 10120
MARK_TEMPLATE = {'member': 'a20.tae', 'anim': 30000, 'startTimeBits': 1050253722, 'endTimeBits': 1059760811, 'unk04': 0,
                 'parametersHex': '1F000000000000000000000000000000'}
MARK_FROM, MARK_TO, MARK_FRAMES = 31, 8973265, 3
CAST_PROBE = {'member': 'a535.tae', 'anim': 45010, 'startTimeBits': 1066192077, 'endTimeBits': 1066471697, 'unk04': 0,
              'parametersHex': '4D0300000000FFFF00010000FF030000', 'frame': 10, 'byteOffset': 8, 'expected': 0x100, 'value': 0x1,
              'dummyFrom': 845, 'dummyTo': 7}

sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
bits = lambda f: struct.unpack('<i', struct.pack('<f', f))[0]


def params(dummy, judge, state):
    b = bytearray(bytes.fromhex(TEMPLATE['parametersHex']))
    struct.pack_into('<i', b, 0, dummy)
    struct.pack_into('<i', b, 8, judge)
    struct.pack_into('<h', b, 14, state)
    return b.hex().upper()


def events_for(windows, native):
    """[(name, frame, dummy, judge)] for one animation; native = frames where a template-identical native event starts."""
    out, taken = [], set()
    for t0 in windows:
        f0 = round(t0 * 30)
        for name, a, dummy, judge in (('probeA', 0, TIP, PROBE), ('probeB', 2, TIP, PROBE), ('wave', 3, 220, WAVE)):
            f = f0 + a
            while (f in taken) or (f in native):
                f += 1
            taken.add(f)
            out.append((name, f, dummy, judge))
    return out


def has_sp31(ev):
    return any(t in (66, 67) and len(h) >= 8 and struct.unpack_from('<i', bytes.fromhex(h), 0)[0] == MARK_FROM for t, s, e, h in ev)


def mark_targets(d):
    """member -> {anim: [t0...]} for the swing marker."""
    out = {}
    for m, anims in d['docs'].items():
        for aid, a in anims.items():
            if 30000 <= aid < 40000 and a['type'] == 'Standard' and not has_sp31(a['ev']):
                w = windows(a)
                if w:
                    out.setdefault(m, {})[aid] = w
    return out


def plan_member(anims, docs_member, marks=None):
    stages = [[], [], [], []]
    mhex = MARK_TEMPLATE['parametersHex']
    for aid, windows in sorted((marks or {}).items()):
        for t0 in windows:
            f = round(t0 * 30)
            s, e = bits(f / 30), bits((f + MARK_FRAMES) / 30)
            stages[0].append({'op': 'clone', 'targetAnimation': aid, 'sourceAnimation': MARK_TEMPLATE['anim'],
                              'match': {k: MARK_TEMPLATE[k] for k in ('startTimeBits', 'endTimeBits', 'unk04', 'parametersHex')} | {'type': 66},
                              'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'})
            stages[1].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 0, 'expected': MARK_FROM, 'value': MARK_TO,
                              'match': {'type': 66, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0, 'parametersHex': mhex}})
    for aid, windows in sorted(anims.items()):
        tpl = TEMPLATE['parametersHex'].upper()
        native = {round(s * 30) for (t, s, e, h) in docs_member[aid]['ev'] if t == 2 and h.upper() == tpl}   # template-identical native starts
        for name, f, dummy, judge in events_for(windows, native):
            s, e = bits(f / 30), bits((f + 1) / 30)
            m0 = {'type': 2, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0}
            stages[0].append({'op': 'clone', 'targetAnimation': aid, 'sourceAnimation': TEMPLATE['anim'],
                              'match': {k: TEMPLATE[k] for k in ('startTimeBits', 'endTimeBits', 'unk04', 'parametersHex')} | {'type': 2},
                              'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'})
            stages[1].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 8, 'expected': TEMPLATE_JUDGE, 'value': judge,
                              'match': m0 | {'parametersHex': params(TEMPLATE_DUMMY, TEMPLATE_JUDGE, TEMPLATE_STATE)}})
            stages[2].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 12, 'expected': TEMPLATE_STATE << 16,
                              'value': STATE << 16, 'match': m0 | {'parametersHex': params(TEMPLATE_DUMMY, judge, TEMPLATE_STATE)}})
            if dummy != TEMPLATE_DUMMY:
                stages[3].append({'op': 'patchInt32', 'targetAnimation': aid, 'byteOffset': 0, 'expected': TEMPLATE_DUMMY,
                                  'value': dummy, 'match': m0 | {'parametersHex': params(TEMPLATE_DUMMY, judge, STATE)}})
    return stages


def plan_cast_probe():
    c = CAST_PROBE
    s, e = bits(c['frame'] / 30), bits((c['frame'] + 1) / 30)
    return [[{'op': 'clone', 'targetAnimation': c['anim'], 'sourceAnimation': c['anim'],
              'match': {k: c[k] for k in ('startTimeBits', 'endTimeBits', 'unk04', 'parametersHex')} | {'type': 64},
              'startTimeBits': s, 'endTimeBits': e, 'groupMode': 'clone-source'}],
            [{'op': 'patchInt32', 'targetAnimation': c['anim'], 'byteOffset': c['byteOffset'], 'expected': c['expected'],
              'value': c['value'], 'match': {'type': 64, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0,
                                             'parametersHex': c['parametersHex']}}],
            [{'op': 'patchInt32', 'targetAnimation': c['anim'], 'byteOffset': 0, 'expected': c['dummyFrom'],
              'value': c['dummyTo'], 'match': {'type': 64, 'startTimeBits': s, 'endTimeBits': e, 'unk04': 0,
                                               'parametersHex': cast_probe_hex(slot=True)}}]]


def cast_probe_hex(slot=True, dummy=False):
    b = bytearray.fromhex(CAST_PROBE['parametersHex'])
    if slot:
        b[8:12] = CAST_PROBE['value'].to_bytes(4, 'little')
    if dummy:
        b[0:4] = CAST_PROBE['dummyTo'].to_bytes(4, 'little')
    return b.hex().upper()


def run_member(member, stages, src_tae):
    work = T / 'work' / member.replace('.tae', '')
    if work.exists():
        raise FileExistsError(work)
    work.mkdir(parents=True)
    cur = T / 'src' / member
    for i, ops in enumerate([s for s in stages if s], 1):
        plan = {'reportPath': str(work / f'stage{i}-report.json'), 'preserveExactParameterBytes': True, 'operations': ops}
        if i == 1:
            plan.update(expectedTargetSha256=sha(cur), expectedSourceSha256=sha(src_tae))
        (work / f'stage{i}-plan.json').write_text(json.dumps(plan, indent=1))
        out = work / f'stage{i}.tae'
        r = subprocess.run([str(EXE), str(cur), str(src_tae), str(work / f'stage{i}-plan.json'), str(out)], capture_output=True, text=True)
        if r.returncode != 0:
            return member, f'stage{i}: {r.stdout[-600:]} {r.stderr[-600:]}'
        cur = out
    shutil.copyfile(cur, T / 'assets' / member)
    return member, None


def main():
    d = tcache.load()
    assert d['src']['sha256'].lower() == sha(BASE_ANIBND), 'scratch/tae archive is not from the base anibnd'
    pick, stubs, kinds = targets(d)
    marks = mark_targets(d)
    ml = json.loads((T / 'anibnd-members.json').read_text('utf-8-sig'))
    assert ml['Binder']['Sha256'].lower() == sha(BASE_ANIBND)
    members = {m['Name']: m for m in ml['Members']}
    names = sorted(set(pick) | set(marks) | {TEMPLATE['member'], CAST_PROBE['member']})
    for sub in ('src', 'assets'):

        (T / sub).mkdir(parents=True)
    r = subprocess.run([str(BMT), 'extractmembers', str(BASE_ANIBND), str(T / 'src'), str(T / 'src-extract-report.json'), *names],
                       capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-800:], r.stderr[-800:])
    for n in names:
        assert sha(T / 'src' / n) == members[n]['Sha256'].lower(), n
    tpl_events = [e for e in d['docs'][TEMPLATE['member']][TEMPLATE['anim']]['ev']
                  if e[0] == 2 and e[3].upper() == TEMPLATE['parametersHex'] and bits(e[1]) == TEMPLATE['startTimeBits']]
    assert len(tpl_events) == 1, tpl_events
    mk_events = [e for e in d['docs'][MARK_TEMPLATE['member']][MARK_TEMPLATE['anim']]['ev']
                 if e[0] == 66 and e[3].upper() == MARK_TEMPLATE['parametersHex']]
    assert len(mk_events) == 1 and abs(mk_events[0][1] - 0.3) < 1e-3, mk_events
    src_tae = T / 'template-a20.tae'
    shutil.copyfile(T / 'src' / TEMPLATE['member'], src_tae)
    assert CAST_PROBE['member'] not in set(pick) | set(marks)
    probe_src = T / 'template-a535.tae'
    shutil.copyfile(T / 'src' / CAST_PROBE['member'], probe_src)
    pe = [e for e in d['docs'][CAST_PROBE['member']][CAST_PROBE['anim']]['ev'] if e[0] == 64]
    assert len(pe) == 1 and pe[0][3].upper() == CAST_PROBE['parametersHex'] and bits(pe[0][1]) == CAST_PROBE['startTimeBits'], pe
    todo = sorted(set(pick) | set(marks) | {CAST_PROBE['member']})
    def job(m):
        if m == CAST_PROBE['member']:
            return run_member(m, plan_cast_probe(), probe_src)
        return run_member(m, plan_member(pick.get(m, {}), d['docs'][m], marks.get(m)), src_tae)
    with cf.ThreadPoolExecutor(8) as ex:
        res = list(ex.map(job, todo))
    bad = [x for x in res if x[1]]
    assert not bad, bad[:5]
    manifest = {'PreserveMemberOrder': True, 'Entries': [
        {'SourcePath': str(T / 'assets' / m), 'FullName': members[m]['FullName'], 'ExpectedSourceSha256': sha(T / 'assets' / m),
         'ReplaceExisting': True, 'Id': members[m]['ID'], 'RequireExactId': True} for m in todo]}
    (T / 'upsert-manifest.json').write_text(json.dumps(manifest, indent=1), encoding='utf-8')
    OUT_ANIBND.parent.mkdir(parents=True, exist_ok=True)
    if OUT_ANIBND.exists():
        OUT_ANIBND.unlink()
    r = subprocess.run([str(BMT), 'upsertmembers', str(BASE_ANIBND), str(T / 'upsert-manifest.json'), str(OUT_ANIBND),
                        str(T / 'upsert-report.json')], capture_output=True, text=True)
    assert r.returncode == 0, (r.stdout[-1500:], r.stderr[-1500:])
    nwin = sum(len(w) for v in pick.values() for w in v.values())
    nmark = sum(len(w) for v in marks.values() for w in v.values())
    (T / 'plan.json').write_text(json.dumps({
        'state': STATE, 'judges': {'probe': PROBE, 'wave': WAVE}, 'template': TEMPLATE, 'kinds': dict(kinds),
        'members': len(todo), 'anims': sum(len(v) for v in pick.values()), 'windows': nwin,
        'stubsNotCovered': [list(s) for s in stubs],
        'swingMarker': {'spEffect': MARK_TO, 'template': MARK_TEMPLATE, 'frames': MARK_FRAMES, 'members': len(marks),
                        'anims': sum(len(v) for v in marks.values()), 'events': nmark,
                        'targets': {m: {str(a): w for a, w in sorted(v.items())} for m, v in sorted(marks.items())}},
        'castProbe': CAST_PROBE | {'magic': 8020, 'refId2': 9795028},
        'targets': {m: {str(a): w for a, w in sorted(v.items())} for m, v in sorted(pick.items())},
        'baseAnibndSha256': sha(BASE_ANIBND), 'outAnibndSha256': sha(OUT_ANIBND)}, indent=1) + '\n', encoding='utf-8')
    print('TAE_BUILD_PASS members', len(todo), 'anims', sum(len(v) for v in pick.values()), 'windows', nwin, 'events', 3 * nwin,
          'markers', nmark, 'in', len(marks), 'members', 'out', sha(OUT_ANIBND)[:12])


if __name__ == '__main__':
    main()
