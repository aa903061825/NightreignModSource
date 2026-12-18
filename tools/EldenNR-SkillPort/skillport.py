"""Port a foreign-game skill's motion onto an NR c0000 TAE slot (test overlays), from one spec: WORK/skill.json.

usage: py -3.11 skillport.py WORK STAGE [STAGE ...]     stages: source motion tae bnd all
  source  dump each move's clip chain + source timeline   -> WORK/motion/<move>/src, timeline.json
  motion  retarget + encode HKX + stick-figure check       -> WORK/motion/<move>/ret, enc/<hkx>.hkx, stick.png
  tae     warp native events onto the port timing, set speed, add the VFX SpawnFFX events (WORK/vfx/sfx.json)
                                                           -> WORK/nr/tae/<aNNN>.tae, plan + report json
  bnd     c0000.anibnd (+TAE) and c0000_dlc01.anibnd (+HKX) from the base package's effective files
                                                           -> WORK/nr/out/chr/*.anibnd.dcx
Spec: see README.md. Base files are resolved later-whole-file-wins over the base package and its providers.
"""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import os
PATCHES = Path(os.environ.get('NR_PACKAGES', HERE.parents[1] / 'inputs/packages'))
BMT = HERE.parent / 'BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
TAEDUMP = HERE.parent / 'TaeEventDump/bin/Release/net8.0/TaeEventDump.exe'
WARP = HERE / 'native/TaeWarp/bin/Release/net8.0/TaeWarp.exe'
SPEED = HERE / 'native/TaeSpeedSet/bin/Release/net8.0/TaeSpeedSet.exe'
PFX = 'W:\\CL\\data\\Target\\INTERROOT_win64\\chr\\c0000\\'
FPS = 60
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
snap = lambda x: round(round(x * FPS) / FPS, 7)


def run(*a, quiet=False):
    r = subprocess.run([str(x) for x in a], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode:
        sys.exit(f'{Path(str(a[0])).name} failed ({r.returncode}): {r.stdout[-2000:]}{r.stderr[-2000:]}')
    if not quiet and r.stdout.strip():
        print('   ', r.stdout.strip().splitlines()[-1][:220])
    return r.stdout


# ---------------------------------------------------------------- base package
def effective(base, rel):
    """Winning file for overlay-relative path rel: the package itself, then its providers newest first."""
    base = Path(base)
    cands = [base]
    ob = base / 'metadata/overlay-base.json'
    if ob.exists():
        cands += [PATCHES / p for p in reversed(json.loads(ob.read_text('utf-8'))['providers'])]
    for pkg in cands:
        f = pkg / 'overlay' / rel
        if f.exists():
            return f
    sys.exit(f'{rel}: not found in {base.name} or its providers')


def extract(binder, names, out_dir):
    out_dir.mkdir(parents=True, exist_ok=True)
    rep = out_dir / f'extract-{Path(binder).name}.json'
    for n in names:
        (out_dir / n).unlink(missing_ok=True)
    run(BMT, 'extractmembers', binder, out_dir, rep, *names, quiet=True)
    return [out_dir / n for n in names]


# ---------------------------------------------------------------- TAE timing
def native_timing(tae, anim):
    """Hit window (Type 1 span), first cancel (ActionFlag 115/116 start) and end (latest finite event end)."""
    txt = run(TAEDUMP, tae, anim, quiet=True)
    hits, cancels, ends = [], [], []
    for line in txt.splitlines():
        m = re.match(r'\s*([\d.]+)-\s*([\d.]+)\s+Type=\s*(\d+)\s*(.*)', line)
        if not m:
            continue
        s, e, t, rest = float(m[1]), float(m[2]), int(m[3]), m[4]
        if e < 99:
            ends.append(e)
        if t == 1:
            hits.append((s, e))
        if t == 0 and re.search(r'Flag=(115|116)\b', rest):
            cancels.append(s)
    if not hits:
        sys.exit(f'{tae} {anim}: no attack event')
    return dict(hitStart=min(h[0] for h in hits), hitEnd=max(h[1] for h in hits), cancel=min(cancels), end=max(ends))


def port_timing(move, timeline, duration, nat):
    hits = move.get('hits')
    if not hits:
        hits = sorted({snap(a['t']) for row in timeline for a in row['attacks']})
        if not hits:
            sys.exit(f"{move['name']}: no source attack events; give \"hits\" in skill.json")
    hits = [snap(h) for h in hits]
    he = snap(hits[-1] + (nat['hitEnd'] - nat['hitStart']))
    cancel = snap(move['cancel']) if move.get('cancel') is not None else snap(he + (nat['cancel'] - nat['hitEnd']))
    end = snap(duration)
    knots_to = [0, hits[0], he, cancel, end]
    if any(b <= a for a, b in zip(knots_to, knots_to[1:])):
        sys.exit(f"{move['name']}: port knots not increasing {knots_to}")
    return dict(hits=hits, hitEnd=he, cancel=cancel, end=end, knotsTo=knots_to)


# ---------------------------------------------------------------- stages
def stage_source(W, spec):
    import sp_relink
    src = spec['source']
    for mv in spec['moves']:
        d = W / 'motion' / mv['name']
        info = sp_relink.dump(src['character'], src['weapon'], mv['chain'], d / 'src')
        tl = sp_relink.timeline(src['character'], mv['chain'])
        (d / 'timeline.json').write_text(json.dumps(tl, indent=1, ensure_ascii=False), 'utf-8')
        print(f"[source] {mv['name']}: {info['frames']} frames {info['duration']:.3f}s pelvis {info['pelvisStart']} -> "
              f"{info['pelvisEnd']} maxY {info['pelvisMaxY']:.2f}")
        for row in tl:
            atk = ' '.join(f"{a['t']:.3f}" for a in row['attacks'])
            eff = ' '.join(f"{e['est']}@{e['t']:.3f}" for e in row['effects'])
            print(f"    {row['clip']}_{row['variant']} @{row['offset']:.3f} ({row['duration']:.3f}s)  atk[{atk}]  est[{eff}]")
        print('    blade swings (t s / tip m/s):', ' '.join(f"{w['t']:.3f}/{w['speed']}" for w in info['swings']))
        (d / 'swings.json').write_text(json.dumps(info['swings']), 'utf-8')


def stage_motion(W, spec):
    import sp_retarget, sp_encode, sp_stick
    for mv in spec['moves']:
        d = W / 'motion' / mv['name']
        diag = sp_retarget.retarget(d / 'src', d / 'ret', mv.get('travel', 1.0))
        sp_stick.stick(d / 'src', d / 'ret', d / 'stick.png', mv.get('hits') or [])
        rec = sp_encode.encode(d / 'ret', hkx_name(mv['hkx']).removesuffix('.hkx'), d / 'enc')
        (d / 'encode.json').write_text(json.dumps(rec, indent=1), 'utf-8')
        print(f"[motion] {mv['name']}: {rec['name']} {rec['frames']}f {rec['duration']:.3f}s root end {rec['rootEnd']} "
              f"readback {rec['readbackMaxError']:.1e} sha {rec['sha256'][:12]}  foot err {diag['R_footHeightErr']} {diag['L_footHeightErr']}")


def hkx_name(hkx_id):
    return f'a{hkx_id // 1000000:03d}_{hkx_id % 1000000:06d}.hkx'


def stage_tae(W, spec):
    base = spec['base']
    out = W / 'nr/tae'; ex = out / 'base'
    ani = effective(base, 'chr/c0000.anibnd.dcx')
    taes = sorted({f"a{mv['tae']:03d}.tae" for mv in spec['moves']})
    extract(ani, taes + ['a376.tae'], ex)
    sfx_all = json.loads((W / 'vfx/sfx.json').read_text('utf-8')) if (W / 'vfx/sfx.json').exists() else {}
    report = dict(base=str(ani), baseSha256=sha(ani), moves={})
    for tname in taes:
        tae_in = ex / tname
        plans, speeds = [], []
        for mv in [m for m in spec['moves'] if f"a{m['tae']:03d}.tae" == tname]:
            d = W / 'motion' / mv['name']
            rec = json.loads((d / 'encode.json').read_text('utf-8'))
            tl = json.loads((d / 'timeline.json').read_text('utf-8'))
            nat = native_timing(tae_in, mv['anims'][0])
            pt = port_timing(mv, tl, rec['duration'], nat)
            knots_from = [0, nat['hitStart'], nat['hitEnd'], nat['cancel'], nat['end']]
            hit = {'from': [round(nat['hitStart'] - 0.07, 7), nat['hitEnd']], 'maxEnd': round(nat['hitEnd'] + 0.1, 7),
                   'native': nat['hitStart'], 'starts': pt['hits'], 'noClone': mv.get('noClone', [66, 67])}
            sfx = sfx_all.get(mv['name'], [])
            for a in mv['anims']:
                plans.append(dict(id=a, importSource=mv['hkx'], knotsFrom=knots_from, knotsTo=pt['knotsTo'], snap=FPS,
                                  hit=hit, sfx=sfx))
                speeds.append(a)
            report['moves'][mv['name']] = dict(native=nat, port=pt, sfx=len(sfx), anims=mv['anims'], hkx=hkx_name(mv['hkx']))
            print(f"[tae] {mv['name']} {tname} {mv['anims']}: native {knots_from} -> port {pt['knotsTo']} hits {pt['hits']} sfx {len(sfx)}")
        warp_plan = dict(sfxTemplateTae=str(ex / 'a376.tae'), animations=plans)
        speed_plan = dict(scale=spec.get('speed', 1.0), templateAnim=speeds[0], animations=speeds)
        stem = tname.removesuffix('.tae')
        (out / f'{stem}-warp-plan.json').write_text(json.dumps(warp_plan, indent=1), 'utf-8')
        (out / f'{stem}-speed-plan.json').write_text(json.dumps(speed_plan, indent=1), 'utf-8')
        mid, fin = out / f'{stem}-warp.tae', out / tname
        for p in (mid, fin):
            p.unlink(missing_ok=True)
        run(WARP, tae_in, out / f'{stem}-warp-plan.json', mid, out / f'{stem}-warp-report.json')
        run(SPEED, mid, out / f'{stem}-speed-plan.json', fin, out / f'{stem}-speed-report.json')
        report[tname] = sha(fin)
    (out / 'tae-report.json').write_text(json.dumps(report, indent=1, ensure_ascii=False), 'utf-8')


def stage_bnd(W, spec):
    base = spec['base']
    out = W / 'nr/out/chr'; out.mkdir(parents=True, exist_ok=True)
    pl = W / 'nr/bnd'; pl.mkdir(parents=True, exist_ok=True)
    taes = sorted({mv['tae'] for mv in spec['moves']})
    c0000 = {'PreserveMemberOrder': True, 'Entries': [
        {'FullName': PFX + f'tae\\a{t:03d}.tae', 'SourcePath': str(W / f'nr/tae/a{t:03d}.tae'),
         'ExpectedSourceSha256': sha(W / f'nr/tae/a{t:03d}.tae'), 'Id': 5000000 + t, 'RequireExactId': True,
         'ReplaceExisting': True} for t in taes]}
    dlc = {'Entries': []}
    for mv in spec['moves']:
        h = W / 'motion' / mv['name'] / 'enc' / hkx_name(mv['hkx'])
        dlc['Entries'].append({'FullName': PFX + 'hkx\\DLC01_compendium\\' + hkx_name(mv['hkx']), 'SourcePath': str(h),
                               'ExpectedSourceSha256': sha(h), 'Id': 1000000000 + mv['hkx'], 'RequireExactId': True,
                               'TemplateName': 'a376_571103.hkx'})
    rep = dict(moves=[m['name'] for m in spec['moves']])
    for name, rel, plan in (('c0000', 'chr/c0000.anibnd.dcx', c0000), ('dlc01', 'chr/c0000_dlc01.anibnd.dcx', dlc)):
        src = effective(base, rel)
        pj = pl / f'{name}-plan.json'; pj.write_text(json.dumps(plan, indent=1), 'utf-8')
        dst = out / Path(rel).name; dst.unlink(missing_ok=True)
        run(BMT, 'upsertmembers', src, pj, dst, pl / f'{name}-readback.json')
        rep[name] = dict(base=str(src), baseSha256=sha(src), out=str(dst), sha256=sha(dst))
        print(f'[bnd] {dst.name} <- {src.parent.parent.parent.name} {sha(dst)[:12]}')
    (pl / 'bnd-report.json').write_text(json.dumps(rep, indent=1), 'utf-8')


STAGES = dict(source=stage_source, motion=stage_motion, tae=stage_tae, bnd=stage_bnd)

if __name__ == '__main__':
    if sys.argv[1:] in (['--help'], ['-h']):
        print(__doc__)
        sys.exit(0)
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    W = Path(sys.argv[1]).resolve()
    spec = json.loads((W / 'skill.json').read_text('utf-8'))
    stages = list(STAGES) if sys.argv[2:] == ['all'] else sys.argv[2:]
    for s in stages:
        STAGES[s](W, spec)
