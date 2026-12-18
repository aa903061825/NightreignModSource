"""Hefty pots: every ER-format FXR (header byte 0) the pots reach, with its type-2001 children, converted to NR format
under private IDs (weaponport fxr.mjs analyze/convert).

The pot in hand / in flight and the shards are children of the 3008x0/3008x1/3008x2 FXRs
(300800/300805 hand, 300801/300806 flight, 300802 shards). NR's c0000 carries raw ER copies of all of them and of
their models s88502/s88501 (FLVER 0x2001A, one packed stream, full ER matxml path), so nothing drew. The models are
rebuilt on NR effect layouts (weaponport sfx-model-layout.ps1) as private s92400/s92401; fxr.mjs points the converted
FXRs and their reslists at those numbers.

Run after params.py (refs come from hefty/fxrprobe.py on the current rows); params.py reads fxr/work/fxr/mapping.json,
so rerun params.py -> fxrprobe.py afterwards to confirm no header-0 FXR is left.
Writes hefty/fxr/work/fxr/{selected,analysis,mapping,model-mapping,converted}.json and fxr/private-models.json.
"""
import json, subprocess, sys, types
from pathlib import Path

W = Path(__file__).resolve().parent.parent
H = W / 'hefty'
WORK = H / 'fxr/work'
F = WORK / 'fxr'
F.mkdir(parents=True,exist_ok=True)
P = Path(__file__).resolve().parents[3]
BINDER = P / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
MJS = P / 'tools/EldenNR-PortKit/weaponport/fxr.mjs'
LAYOUT = P / 'tools/EldenNR-PortKit/weaponport/sfx-model-layout.ps1'
ROOT = W / 'inputs/base'
PRIVATE = 16410000
# ER pot models (raw ER layout in NR c0000) -> private rebuilt numbers; templates are NR one-mesh models of the same
# vertex semantics and node count (Position, Normal, Tangent, VertexColor, UV; 2 / 1 nodes)
MODELS = {88502: (92400, 's80610.flver'), 88501: (92401, 's80201.flver')}
load = lambda p: json.loads(Path(p).read_text('utf-8-sig'))
save = lambda p, j: Path(p).write_text(json.dumps(j, ensure_ascii=False, indent=1), encoding='utf-8')

sys.path.insert(0, str(P / 'tools/EldenNR-PortKit'))
import effect_bank

look = {}
for name in ('err-sfxbnd_commoneffects', 'err-sfxbnd_commoneffects_dlc01', 'err-sfxbnd_commoneffects_dlc02'):
    L = load(H / f'fxr/lists/{name}.json')
    for m in L['Members']:
        look.setdefault(m['Name'].lower(), (L['Binder']['Path'], m))


def run(args):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode:
        raise SystemExit(f'{args[0]} failed\n{r.stdout[-1500:]}\n{r.stderr[-1500:]}')
    return r.stdout


def headers(ids):
    """NR-effective header byte per FXR (0 = raw ER, 1 = NR), None when no resident bank has it."""
    rb, _ = effect_bank.read_banks(types.SimpleNamespace(PROJECT=P), [ROOT], set(ids), H / 'fxr/probe-conv')
    return {i: (rb['effects'].get(str(i)) or {}).get('nrHeader') for i in ids}


mapping = {int(k): v for k, v in load(F / 'mapping.json').items()} if (F / 'mapping.json').exists() else {}
refs = load(H / 'fxr/refs.json')
# an ER-format file the source banks don't have (98997006: the shipped rock pot 620's own burst) stays the base's
raw = {int(k) for k, v in refs.items() if v['present'] and v['nrHeader'] == 0}
roots = set(mapping) | {i for i in raw if f'f{i:09d}.fxr' in look}
print('ER-FORMAT KEPT (not in source banks)', sorted(raw - roots))


def select(ids):
    out = []
    for i in sorted(ids):
        name = f'f{i:09d}.fxr'
        res = name.replace('.fxr', '.ffxreslist')
        if name not in look or res not in look:
            raise SystemExit(f'ERR banks lack {name} / {res}')
        dst = F / 'source' / str(i)
        dst.mkdir(parents=True, exist_ok=True)
        for nm in (name, res):
            if not (dst / nm).exists():
                run([BINDER, 'extractmembers', look[nm][0], dst, dst / (nm + '-extract.json'), nm])
        out.append(dict(id=i, path=str(dst / name), resPath=str(dst / res), member=look[name][1], resourceMember=look[res][1],
                        sourceBinder=look[name][0]))
    save(F / 'selected.json', out)
    return out


while True:  # type-2001 children until closed; NR-format children stay as they are
    select(roots)
    run(['node', MJS, WORK, 'analyze'])
    kids = {s for x in load(F / 'analysis.json') for s in x['references']['sfx'] if s >= 10000} - roots
    if not kids:
        break
    hdr = headers(kids)
    native = {i for i in kids if hdr[i] == 1}
    print('CHILDREN', sorted(kids), 'NATIVE', sorted(native))
    roots |= kids - native
    if not kids - native:
        break

nxt = max(mapping.values(), default=PRIVATE - 1) + 1
for i in sorted(roots - set(mapping)):
    mapping[i] = nxt
    nxt += 1
assert max(mapping.values()) < PRIVATE + 100, 'binder member block holds 100 FXRs'
save(F / 'mapping.json', {str(k): v for k, v in sorted(mapping.items())})

# ---- models
used = {m for x in load(F / 'analysis.json') for m in x['resources']['models']}
M = H / 'fxr/models'
private = []
for src, (dst, template) in MODELS.items():
    if src not in used:
        continue
    raw, out, tpl = M / f'raw/s{src:05d}.flver', M / f'private/s{dst:05d}.flver', M / f'nr/{template}'
    for path, bank, nm in ((raw, look[f's{src:05d}.flver'][0], f's{src:05d}.flver'),
                           (tpl, str(effect_bank.effective_asset(P, [ROOT], 'sfx/sfxbnd_commoneffects.ffxbnd.dcx')), template)):
        if not path.exists():
            run([BINDER, 'extractmembers', bank, path.parent, path.parent / (nm + '-extract.json'), nm])
    inv = M / 'nr-allmaterial-members.json'
    if not inv.exists():
        run([BINDER, 'memberlist', effect_bank.effective_asset(P, [ROOT], 'material/allmaterial.matbinbnd.dcx'), inv, 'shortname'])
    out.parent.mkdir(parents=True, exist_ok=True)
    run(['pwsh', '-NoProfile', '-File', LAYOUT, '-Source', raw, '-Template', tpl, '-Out', out, '-MaterialInventory', inv])
    rep = load(str(out) + '-report.json')
    private.append(dict(source=f's{src:05d}.flver', target=out.name, payload=str(out), sha256=rep['outputSha256'],
                        member=look[f's{src:05d}.flver'][1], template=template, materials=rep['materials']))
save(F / 'model-mapping.json', {str(s): d for s, (d, _) in MODELS.items() if s in used})
save(H / 'fxr/private-models.json', private)

print(run(['node', MJS, WORK, 'convert']).strip()[-400:])
errors = load(F / 'errors.json') if (F / 'errors.json').exists() else []
conv = load(F / 'converted.json')
if errors or len(conv) != len(mapping):
    raise SystemExit(f'convert: {len(conv)}/{len(mapping)} converted, errors {errors}')

# every resource the converted FXRs name must be resident in NR (or shipped here)
names = {}
for name in ('nr-commoneffects', 'nr-commoneffects_dlc01', 'nr-c0000'):
    for m in load(H / f'fxr/lists/{name}.json')['Members']:
        names.setdefault(m['Name'].lower(), name)
ship = {x['target'] for x in private}
missing = sorted({f's{t["resource"]:05d}_{t["type"]}.tpf' for x in conv for t in x['resources']['textures']} |
                 {f's{m:05d}.flver' for x in conv for m in x['resources']['models']} - ship - set(names))
missing = [n for n in missing if n.lower() not in names and n not in ship]
c0000_only = sorted({f's{m:05d}.flver' for x in conv for m in x['resources']['models']} - ship
                    & {n for n, b in names.items() if b == 'nr-c0000'})
print('FXR', len(conv), 'MAPPING', {k: v for k, v in sorted(mapping.items())})
print('MODELS', [(x['source'], x['target']) for x in private], 'MISSING', missing, 'MODELS_ONLY_IN_C0000', c0000_only)
if missing:
    raise SystemExit('resources missing in NR banks: ' + ', '.join(missing))
