"""Relink source adapter: per-frame world matrices of a clip chain + the source timeline (attacks, effects, flags).

Reads the UnityAssetViewer export (output/relink-characters/<chr>/model/actor.json) and the game archive, both read-only.
A chain item is "<mot>[_<variant>]": mot picks the clip <chr>_<mot>, variant picks pl/<chr>/<chr>_<mot>_<variant>_seq_edit_*.bxm
(variants are alternatives chosen by the game at run time, e.g. butterfly count or charge level; default 0).
"""
import json
import sys
from pathlib import Path
import xml.etree.ElementTree as ET
import numpy as np

import os
VIEWER = Path(os.environ.get('UNITY_VIEWER', Path(__file__).resolve().parents[1] / 'UnityAssetViewer'))
GAME = Path(os.environ.get('RELINK_GAME', Path(__file__).resolve().parents[2] / 'inputs/relink'))
sys.path.insert(0, str(VIEWER / 'tools'))


def parse_chain(chain):
    out = []
    for item in chain:
        mot, _, var = str(item).partition('_')
        out.append((mot, var or '0'))
    return out


def actor_path(character):
    return VIEWER / f'output/relink-characters/{character}/model/actor.json'


def dump(character, weapon, chain, out):
    """Write pose.npy (F,B,4,4), rest.npy, weapon.npy, meta.json. Later clips continue the previous clip's root motion."""
    from relink_model import _sample_pose, _world_matrices
    out = Path(out); out.mkdir(parents=True, exist_ok=True)
    actor = json.loads(actor_path(character).read_text('utf-8'))
    bones = actor['bones']; names = [b['name'] for b in bones]
    wroot = names.index(f'{weapon}:_000')
    clips = {c['id']: c for c in actor['clips']}
    frames, bounds = [], []
    carry = np.eye(4)
    for k, (mot, var) in enumerate(parse_chain(chain)):
        clip = clips[f'{character}_{mot}']
        n = clip['frame_count']
        start = 0 if k == 0 else 1  # first frame of a follow-up clip == last frame of the previous one
        bounds.append(dict(clip=clip['id'], variant=var, firstFrame=len(frames) - (0 if k == 0 else 1), frames=n,
                           duration=clip['duration'], offset=(len(frames) - (0 if k == 0 else 1)) / 60))
        last = None
        for f in range(start, n):
            mats, motion = _sample_pose(bones, clip, f)
            frames.append(np.array([carry @ motion @ m for m in mats]))
            last = motion
        if k == 0:
            _, last = _sample_pose(bones, clip, n - 1)
        carry = carry @ last
    pose = np.array(frames, dtype=np.float64)
    rest = np.array(_world_matrices(bones), dtype=np.float64)
    wp = next(p for p in actor['parts'] if p['model_id'] == weapon)
    pos = np.array(wp['positions'], float).reshape(-1, 3)
    inv = np.linalg.inv(rest[wroot])
    loc = (inv[:3, :3] @ pos.T).T + inv[:3, 3]
    ax = int(np.argmax(loc.max(0) - loc.min(0)))
    hi, lo = loc[:, ax].max(), loc[:, ax].min()
    tip = np.zeros(3); tip[ax] = hi if abs(hi) >= abs(lo) else lo
    meta = dict(source=f'relink {character} {actor_path(character)}', clips=bounds, fps=60, frames=len(pose),
                duration=(len(pose) - 1) / 60, names=names, parents=[b['parent'] for b in bones],
                weaponRoot=f'{weapon}:_000', bladeAxis=ax, bladeTip=tip.tolist(), bladeMid=(tip * 0.5).tolist())
    np.save(out / 'pose.npy', pose.astype(np.float32))
    np.save(out / 'rest.npy', rest.astype(np.float32))
    np.save(out / 'weapon.npy', pose[:, wroot].astype(np.float32))
    (out / 'meta.json').write_text(json.dumps(meta, indent=1, ensure_ascii=False), 'utf-8')
    p0, p1 = pose[0, names.index('_000'), :3, 3], pose[-1, names.index('_000'), :3, 3]
    # blade-tip speed relative to the pelvis (m/s): swing peaks help place hits when the source has no attack track
    tipw = np.einsum('fij,j->fi', pose[:, wroot], np.append(tip, 1.0))[:, :3] - pose[:, names.index('_000'), :3, 3]
    spd = np.r_[0, np.linalg.norm(np.diff(tipw, axis=0), axis=1) * 60]
    peaks = [i for i in range(2, len(spd) - 2) if spd[i] == spd[i - 2:i + 3].max() and spd[i] > 12]
    swings = [dict(t=round(i / 60, 3), speed=round(float(spd[i]), 1)) for i in peaks]
    return dict(swings=swings, frames=len(pose), duration=meta['duration'], clips=bounds, pelvisStart=p0.round(3).tolist(),
                pelvisEnd=p1.round(3).tolist(), pelvisMaxY=float(pose[:, names.index('_000'), 1, 3].max()))


def _seq(archive, character, mot, var, kind):
    from relink_source import parse_bxm
    p = f'pl/{character}/{character}_{mot}_{var}_seq_edit_{kind}.bxm'
    if not archive.exists(p):
        return None
    return parse_bxm(archive.read(p))


def timeline(character, chain):
    """Source events on the chained time axis: attacks (StartTime), effect EST ids, cancel-ish flag windows."""
    from relink_source import Archive
    archive = Archive(GAME)
    actor = json.loads(actor_path(character).read_text('utf-8'))
    dur = {c['id']: c['duration'] for c in actor['clips']}
    t0, rows = 0.0, []
    for mot, var in parse_chain(chain):
        d = dur[f'{character}_{mot}']
        row = dict(clip=f'{character}_{mot}', variant=var, offset=round(t0, 4), duration=round(d, 4),
                   attacks=[], effects=[], flags=[])
        atk = _seq(archive, character, mot, var, 'attack')
        if atk is not None:
            for s in atk.iter('Seq'):
                row['attacks'].append(dict(t=round(t0 + float(s.get('StartTime')), 4), local=float(s.get('StartTime')),
                                           shape=s.get('Shape'), offset=s.get('Offset'), size=s.get('Size'),
                                           rate=s.get('AttackRate')))
        eff = _seq(archive, character, mot, var, 'effect')
        if eff is not None:
            for s in eff.iter():
                a = s.attrib
                no = a.get('EffNo') or a.get('EffectNo') or a.get('No')
                if 'StartTime' in a and no is not None:
                    row['effects'].append(dict(t=round(t0 + float(a['StartTime']), 4), est=no,
                                               attrs={k: v for k, v in a.items() if k in ('PartsNo', 'ControlType', 'Scale', 'OffsetX', 'OffsetY', 'OffsetZ', 'ParentSetId')}))
        fl = _seq(archive, character, mot, var, 'flags')
        if fl is not None:
            for s in fl.iter('Seq'):
                row['flags'].append(dict(start=round(t0 + float(s.get('StartTime')), 4), end=round(t0 + float(s.get('EndTime')), 4),
                                         flag0=int(s.get('Flag0')), flag1=int(s.get('Flag1'))))
        rows.append(row)
        t0 += d  # duration = (frames - 1) / 60: the next clip starts on this clip's last frame (see dump)
    return rows
