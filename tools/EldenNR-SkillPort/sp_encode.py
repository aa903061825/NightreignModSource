"""Encode a retargeted clip (locals.npy + retarget.json) as a native-shaped c0000 HKX: native-animated core bones,
fingers and weapon bones, extracted planar root motion, named tracks; read back with AssetReader (max error < 1e-4).
usage (module): encode(ret_dir, name, out_dir) -> record dict.  HKX file: out_dir/<name>.hkx (name like a614_040060)."""
import hashlib, json, re, subprocess, sys
from pathlib import Path
import numpy as np

DATA = Path(__file__).resolve().parent / 'data'
T = Path(__file__).resolve().parents[1]
READER = T / 'EldenNR-VfxViewer/AssetReader/bin/Release/net8.0/AssetReader.exe'
IMPORT = T / 'HavokAnimationMirror/UnityAnimationImport/bin/Release/net8.0/UnityAnimationImport.exe'
REG = T / 'HKLib.CLI-0.13/Res/HavokTypeRegistry20180100_Nightreign.xml'
SKEL = DATA / 'Skeleton.hkx'
REF = DATA / 'a376_571103.hkx'; COMP = DATA / 'DLC01.compendium'
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
pin = lambda p: dict(path=str(p), sha256=sha(p))


def run(*a):
    r = subprocess.run([str(x) for x in a], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode: sys.exit(f'{Path(str(a[0])).name} failed: {r.stdout[-1500:]}{r.stderr[-1500:]}')
    return r.stdout


def encode(ret_dir, name, out_dir):
    RET = Path(ret_dir); NAME = name
    nat = json.loads((DATA / 'native-571103.json').read_text('utf-8')); names = nat['names']; ref = nat['referencePoses']
    info = json.loads((RET / 'retarget.json').read_text('utf-8'))
    loc = np.load(RET / 'locals.npy')
    core = ['Master', 'RootPos', 'Pelvis', 'RootRotY', 'RootRotXZ', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head']
    side = ['Thigh', 'Calf', 'Foot', 'Toe0', 'Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Weapon'] + \
           [f'Finger{k}{j}' for k in range(5) for j in ('', '1', '2')]
    bind = [n for n in names if n in core or (n[:2] in ('L_', 'R_') and n[2:] in side)]
    keep = [names.index(n) for n in bind]
    F = loc.shape[0]; dur = info['duration']
    out = Path(out_dir); out.mkdir(parents=True, exist_ok=True)
    smp = dict(schema='EldenNR.SampledTransforms.v1', duration=dur, frames=F, boneIndices=keep,
               transforms=[[float(x) for x in loc[f, i]] for f in range(F) for i in keep])
    (out / f'{NAME}-keep.json').write_text(json.dumps(smp), 'utf-8')
    mot = dict(schema='EldenNR.SampledPlanarReferenceMotion.v1', coordinateSpace='NATIVE_ACTOR_MODEL', duration=dur, frames=F,
               samples=[[float(s[0]), 0.0, float(s[2]), 0.0] for s in info['motion']])
    mot['samples'][0] = [0.0, 0.0, 0.0, 0.0]
    (out / f'{NAME}-motion.json').write_text(json.dumps(mot), 'utf-8')
    hkx = out / f'{NAME}.hkx'; rep = out / f'{NAME}-readback.json'
    hkx.unlink(missing_ok=True); rep.unlink(missing_ok=True)
    req = dict(schema='EldenNR.SampledAnimationImport.v1', registry=pin(REG), samples=pin(out / f'{NAME}-keep.json'), skeleton=pin(SKEL),
               output=str(hkx), report=str(rep), nativeNamedTracks=True, ensureQuaternionHemisphereContinuity=True,
               extractedMotion=dict(samples=pin(out / f'{NAME}-motion.json'), nativeReference=pin(REF), compendium=pin(COMP),
                                    expectedUp=[0, 1, 0, 0], expectedForward=[0, 0, 1, 0]))
    (out / f'{NAME}-request.json').write_text(json.dumps(req, indent=1), 'utf-8')
    run(IMPORT, out / f'{NAME}-request.json')
    chk = out / f'{NAME}-chk.json'; chk.unlink(missing_ok=True)
    tracks = int(re.search(r'Tracks=(\d+)', run(READER, REG, SKEL, hkx, '-', chk)).group(1))
    assert tracks == len(keep), (tracks, len(keep))
    e = json.loads(chk.read_text('utf-8')); assert e['numFrames'] == F and abs(e['duration'] - dur) < 1e-5
    err = 0.0; ks = set(keep)
    for f in range(F):
        for i in range(len(names)):
            want = loc[f, i] if i in ks else np.array(ref[i], float); got = np.array(e['frames'][f][i], float)
            err = max(err, float(np.abs(want[:3] - got[:3]).max()), 1 - abs(float(np.dot(want[3:7], got[3:7]))))
    assert err < 1e-4, err
    rm = e['rootMotion']['samples']
    assert all(abs(a - b) < 1e-5 for s, t in zip(mot['samples'], rm) for a, b in zip(s, t))
    rec = dict(name=NAME, tracks=tracks, bound=bind, frames=F, duration=dur, rootEnd=rm[-1][:3], readbackMaxError=err,
               size=hkx.stat().st_size, sha256=sha(hkx))
    (out / f'{NAME}-encode.json').write_text(json.dumps(rec, indent=1), 'utf-8')
    return {k: v for k, v in rec.items() if k != 'bound'}
