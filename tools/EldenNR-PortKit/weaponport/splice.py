"""splice (actions stage): batch.json weapon `splices` cut an NR action into one of the weapon's own source actions
(melee-a 花蕾刀: Guardian's guard counter keeps its dash, a271_030715 up to `at`, and blends over `blend`
seconds into ERR a038_030700 from `from`). Clips are sampled by mirroring twice (AnimationMirrorEngine SDK mirror;
the two mirrors cancel, frames and root samples equal the source) and written back as one NR interleaved clip.

  {"action": 30715, "into": 30700, "at": 0.567, "from": 0.467, "blend": 0.2}

Pose tracks blend with smoothstep (slerp rotations); root motion integrates the blended per-frame deltas, so the
dash's speed runs into the target's. Events: the NR action's up to `at` (its attacks that are still running at `at`,
and the events starting with them, are dropped; Type795 poise that covered the cut lasts to the target's last
attack), then the target's from `from`, shifted to `at`.
"""
from __future__ import annotations

import copy
import hashlib
import importlib.util
import json
import math
import struct
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

from core import CACHE, P, sha

ENGINE = P / 'tools/HavokAnimationMirror/AnimationMirrorEngine.exe'
CLI = P / 'tools/HKLib.CLI-0.13/HKLib.CLI.exe'
ER_REGISTRY = P / 'tools/HKLib.CLI-0.13/Res/HavokTypeRegistry20180100.xml'
NR_REGISTRY = P / 'tools/HKLib.CLI-0.13/Res/HavokTypeRegistry20180100_Nightreign.xml'
VERSION = 'splice-v1'
_spec = importlib.util.spec_from_file_location('hk_mirror', P / 'tools/HavokAnimationMirror/Bake-AnimationMirror.py')
hk = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hk)


def _run(cmd):
    r = subprocess.run([str(x) for x in cmd], capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    if r.returncode or 'Conversion failed' in r.stdout:
        raise SystemExit('splice: ' + ' '.join(map(str, cmd[:1])) + '\n' + (r.stdout + r.stderr)[-1500:])


def decode(clip, compendium, skeleton):
    """Sampled XML of a clip (cached by clip sha): mirror twice, then HKLib XML."""
    clip = Path(clip)
    out = CACHE / 'splice' / 'decoded' / (sha(clip) + '.xml')
    if out.exists():
        return out
    work = out.parent / (out.stem + '.tmp')
    work.mkdir(parents=True, exist_ok=True)
    m1, m2 = work / 'm1.hkx', work / 'm2.hkx'
    for p in (m1, m2, m2.with_suffix('.xml')):
        p.unlink(missing_ok=True)
    common = [ENGINE, '--skeleton', skeleton, '--axis', 'x', '--sdk-mirror', '--invariants', 'reference', '--pc64']
    _run(common + (['--compendium', compendium] if compendium else []) + [clip, m1])
    _run(common + [m1, m2])
    _run([CLI, m2, '--registry=' + str(ER_REGISTRY)])
    m2.with_suffix('.xml').replace(out)
    for p in work.iterdir():
        p.unlink()
    work.rmdir()
    return out


def _record(objs, types, name):
    found = [o.find('record') for o in objs.values() if types[o.get('typeid')] == name]
    if len(found) != 1:
        raise SystemExit('splice: expected one ' + name)
    return found[0]


def _real(e):
    h = e.get('hex', '')
    return struct.unpack('>d', bytes.fromhex(h[1:].rjust(16, '0')))[0] if h.startswith('#') else float(e.get('dec'))


def _setreal(e, v):
    v = struct.unpack('<f', struct.pack('<f', v))[0]
    e.set('dec', format(v, '.17g'))
    e.set('hex', '#' + struct.pack('>d', v).hex())


def _clip(path):
    root, types, objs = hk.load_xml(Path(path))
    a = _record(objs, types, 'hkaInterleavedUncompressedAnimation')
    rf = _record(objs, types, 'hkaDefaultAnimatedReferenceFrame')
    bind = _record(objs, types, 'hkaAnimationBinding')
    tracks = int(hk.field(a, 'numberOfTransformTracks').get('value'))
    if int(hk.field(a, 'numberOfFloatTracks').get('value')):
        raise SystemExit('splice: float tracks are not handled')
    raw = list(hk.field(a, 'transforms'))
    samples = list(hk.field(rf, 'referenceFrameSamples'))
    frames = len(raw) // tracks
    if len(raw) % tracks or len(samples) != frames:
        raise SystemExit('splice: frame layout')
    step = _real(hk.field(a, 'duration')) / (frames - 1)
    return dict(root=root, types=types, objs=objs, anim=a, rf=rf, tracks=tracks, frames=frames, step=step, raw=raw,
                samples=samples, binding=[x.get('value') for x in hk.field(bind, 'transformTrackToBoneIndices')])


def _values(rec, name):
    return [float(x.get('dec')) for x in hk.field(rec, name)]


def _slerp(a, b, t):
    dot = sum(x * y for x, y in zip(a, b))
    if dot < 0:
        b, dot = [-x for x in b], -dot
    if dot > .9995:
        q = [x + (y - x) * t for x, y in zip(a, b)]
    else:
        th = math.acos(min(1, dot))
        q = [(math.sin((1 - t) * th) * x + math.sin(t * th) * y) / math.sin(th) for x, y in zip(a, b)]
    n = math.sqrt(sum(x * x for x in q))
    return [x / n for x in q]


def frames_of(step, at, frm, blend):
    return round(at / step), round(frm / step), max(1, round(blend / step))


def splice_clip(first_xml, second_xml, at, frm, blend, out):
    """first[0..at] blended over `blend` into second[from..]; NR binary at `out`."""
    A, B = _clip(first_xml), _clip(second_xml)
    # the first clip's tracks are kept; bones only it animates (NR 2H a271_032710's fingers, ERR leaves them to the
    # grip pose events) hold its pose at the end of the blend
    if not set(B['binding']) <= set(A['binding']) or abs(A['step'] - B['step']) > 1e-4:
        raise SystemExit('splice: the second clip animates bones the first lacks, or another frame rate')
    n, nb, step = A['tracks'], B['tracks'], A['step']
    of = [B['binding'].index(x) if x in B['binding'] else None for x in A['binding']]
    i1, i2, K = frames_of(step, at, frm, blend)
    if not (0 < i1 < A['frames'] and 0 <= i2 < B['frames'] - K):
        raise SystemExit('splice: cut outside the clips')
    smooth = lambda k: 1.0 if k >= K else (k / K) ** 2 * (3 - 2 * k / K)
    rows, roots = [], []
    rootA = [[_real(x) for x in s] for s in A['samples']]
    rootB = [[_real(x) for x in s] for s in B['samples']]
    for f in range(i1 + 1):
        rows += [copy.deepcopy(r) for r in A['raw'][f * n:(f + 1) * n]]
        roots.append(rootA[f])
    for k in range(1, B['frames'] - i2):
        w = smooth(k)
        fa = min(i1 + k, A['frames'] - 1)
        for t in range(n):
            if of[t] is None:
                rows.append(copy.deepcopy(A['raw'][min(i1 + K, k + i1, A['frames'] - 1) * n + t]))
                continue
            rec = copy.deepcopy(B['raw'][(i2 + k) * nb + of[t]])
            if w < 1:
                src = A['raw'][fa * n + t]
                for name in ('translation', 'rotation', 'scale'):
                    x, y = _values(src, name), _values(rec, name)
                    z = _slerp(x, y, w) if name == 'rotation' else [u + (v - u) * w for u, v in zip(x, y)]
                    for e, v in zip(hk.field(rec, name), z):
                        _setreal(e, v)
            rows.append(rec)
        da = [u - v for u, v in zip(rootA[fa], rootA[max(fa - 1, 0)])] if i1 + k < A['frames'] else [0.0] * 4
        db = [u - v for u, v in zip(rootB[i2 + k], rootB[i2 + k - 1])]
        roots.append([p + (1 - w) * x + w * y for p, x, y in zip(roots[-1], da, db)])
    frames = len(roots)
    raw = hk.field(A['anim'], 'transforms')
    attrs = dict(raw.attrib)
    for c in list(raw):
        raw.remove(c)
    raw.attrib.update(attrs)
    raw.extend(rows)
    raw.set('count', str(len(rows)))
    samples = hk.field(A['rf'], 'referenceFrameSamples')
    template = A['samples'][0]
    for c in list(samples):
        samples.remove(c)
    for r in roots:
        s = copy.deepcopy(template)
        for e, v in zip(list(s), r):
            _setreal(e, v)
        samples.append(s)
    samples.set('count', str(frames))
    duration = step * (frames - 1)
    _setreal(hk.field(A['anim'], 'duration'), duration)
    _setreal(hk.field(A['rf'], 'duration'), duration)
    # the game keeps its own rig; the mirror bake embeds one
    container = _record(A['objs'], A['types'], 'hkaAnimationContainer')
    sk = hk.field(container, 'skeletons')
    for c in list(sk):
        sk.remove(c)
    sk.set('count', '0')
    out = Path(out)
    work = out.with_suffix('.work')
    work.mkdir(parents=True, exist_ok=True)
    planned = work / 'planned.xml'
    ET.ElementTree(A['root']).write(planned, encoding='utf-8', xml_declaration=True)
    _run([CLI, planned, '--registry=' + str(NR_REGISTRY)])
    back = work / 'readback.hkx'
    back.write_bytes(planned.with_suffix('.hkx').read_bytes())
    _run([CLI, back, '--registry=' + str(NR_REGISTRY)])
    if hk.semantic(planned) != hk.semantic(back.with_suffix('.xml')):
        raise SystemExit('splice: NR readback differs')
    planned.with_suffix('.hkx').replace(out)
    for p in work.iterdir():
        p.unlink()
    work.rmdir()
    return dict(frames=frames, duration=duration, cut=i1 * step, fromTime=i2 * step, blendFrames=K)


def spliced_clip(first, first_comp, second, second_comp, skeleton, s):
    """Cached NR clip for one `splices` entry."""
    key = hashlib.sha256(json.dumps([VERSION, sha(first), sha(second), s['at'], s['from'], s['blend']]).encode()).hexdigest()
    out = CACHE / 'splice' / (key + '.hkx')
    if not out.exists():
        out.parent.mkdir(parents=True, exist_ok=True)
        splice_clip(decode(first, first_comp, skeleton), decode(second, second_comp, skeleton), s['at'], s['from'], s['blend'], out)
    return out


SOUNDS = (128, 129, 130, 131, 132)  # TAE sound events


def splice_events(first_row, second_row, s, step=1 / 30):
    """[(which, event, start, end)] of the spliced action; which = 'first' (NR) or 'second' (target)."""
    i1, i2, _ = frames_of(step, s['at'], s['from'], s['blend'])
    at, frm = i1 * step, i2 * step
    shift = at - frm
    eps = 1e-4
    dropped = [e for e in first_row['Events'] if e['Type'] == 1 and e['EndTime'] > at + eps]
    starts = {round(e['StartTime'], 4) for e in dropped}
    # an end of 100 means "to the end of the clip" (the TAE writer stores no later end). A sound of the target that
    # started before `from` already played: joined at `at` it plays a second time (melee-a the Guardian's
    # counter rang its 999999984 counter chime again where 花蕾刀's counter took over)
    second = [(e, max(e['StartTime'], frm) + shift, e['EndTime'] if e['EndTime'] >= 100 else e['EndTime'] + shift)
              for e in second_row['Events'] if e['EndTime'] > frm + eps
              and not (e['Type'] in SOUNDS and e['StartTime'] < frm - eps)]
    last_hit = max((z for e, a, z in second if e['Type'] == 1), default=at)
    out = []
    for e in first_row['Events']:
        if e['StartTime'] >= at - eps or e in dropped or (e['Type'] != 1 and round(e['StartTime'], 4) in starts):
            continue
        # the NR action's own sounds play out (the chime above carries on through the joined part)
        end = e['EndTime'] if e['EndTime'] <= at + eps or e['Type'] in SOUNDS else (max(at, last_hit) if e['Type'] == 795 else at)
        out.append(('first', e, e['StartTime'], end))
    out += [('second', e, a, z) for e, a, z in second]
    return out
