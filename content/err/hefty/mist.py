"""Mist-only NR FXRs for the hefty fetid / frost / poison / rot pots.

The hefty pots spawn NR's lingering status clouds (params.py `cloud`), but those bullets draw nothing: NR draws the
cloud inside its small pots' burst FXRs (~6.7 s nodes added to the ER burst), and the hefty pots burst with ER's own
FXRs. hefty/fxr/mist.mjs cuts the cloud nodes (and the cloud's loop sound) out of the NR burst under private IDs;
params.py puts them on private copies of the cloud bullets. Run before params.py.
Writes hefty/fxr/mist/{plan,built}.json + f0164100NN.fxr / .ffxreslist.
"""
import json, subprocess, sys, os
from pathlib import Path

W = Path(__file__).resolve().parent.parent
H = W / 'hefty'
P = Path(__file__).resolve().parents[3]
BINDER = P / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
ROOT = W / 'inputs/base'
sys.path.insert(0, str(P / 'tools/EldenNR-PortKit'))
import effect_bank

FIRST = 16410060  # after fxrconv's block (16410000-16410051)
# goods: (NR burst with the cloud, the burst without it: NR's pre-cloud copy or ER's)
POTS = {2000330: (300193, 'nr', 300192), 2000360: (300162, 'er', 300162), 2000370: (300243, 'nr', 300242),
        2000670: (300382, 'er', 300382)}
D = H / 'fxr/mist'
D.mkdir(parents=True, exist_ok=True)
bank = {'nr': str(effect_bank.effective_asset(P, [ROOT], 'sfx/sfxbnd_commoneffects.ffxbnd.dcx')),
        'er': str(P / 'tools/EldenNR-PortKit/cache/weaponport/er-original/sfx/sfxbnd_commoneffects.ffxbnd.dcx')}
members = {m['Name'].lower(): m for m in json.loads((H / 'fxr/lists/nr-commoneffects.json').read_text('utf-8-sig'))['Members']}


def extract(kind, names):
    dst = D / ('src-' + kind)
    dst.mkdir(exist_ok=True)
    todo = [n for n in names if not (dst / n).exists()]
    if todo:
        r = subprocess.run([str(BINDER), 'extractmembers', bank[kind], str(dst), str(dst / 'extract.json'), *todo], capture_output=True, text=True)
        if r.returncode:
            raise SystemExit(r.stdout + r.stderr)
    return dst


plan = []
for k, (goods, (src, okind, old)) in enumerate(sorted(POTS.items())):
    name, res, oname = f'f{src:09d}.fxr', f'f{src:09d}.ffxreslist', f'f{old:09d}.fxr'
    s = extract('nr', [name, res])
    o = extract(okind, [oname])
    tid = FIRST + k
    out = D / f'f{tid:09d}.fxr'
    (D / f'f{tid:09d}.ffxreslist').write_bytes((s / res).read_bytes())  # the NR burst's list: a superset
    plan.append(dict(goods=goods, sourceId=src, source=str(s / name), old=str(o / oname), targetId=tid, out=str(out),
                     resOut=str(D / f'f{tid:09d}.ffxreslist'), member=members[name], resourceMember=members[res]))
(D / 'plan.json').write_text(json.dumps(plan, indent=1), encoding='utf-8')
env = dict(os.environ, NODE_PATH=str(P / 'tools/EldenNR-PortKit/node_modules'))
r = subprocess.run(['node', str(H / 'fxr/mist.mjs'), str(D / 'plan.json')], capture_output=True, text=True, env=env)
print(r.stdout.strip(), r.stderr.strip()[-1500:])
if r.returncode:
    raise SystemExit('mist.mjs failed')
