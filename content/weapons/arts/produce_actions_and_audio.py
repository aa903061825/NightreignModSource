"""Step 4B: Extract & reencode physical HKXs, build actions/a116.tae, and port missing Wwise audio."""
import collections
import hashlib
import json
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-ComponentReplay"))

import core, portkit as pk, port_gates as pg
from sources import dictionary, er_chr_binders, er_original, original
import audio as wp_audio

WORK = Path(__file__).resolve().parent
S = WORK / 'source'
A = WORK / 'actions'
A.mkdir(exist_ok=True)
(A / 'hkx').mkdir(exist_ok=True)

EFF = {p.relative_to(WORK/'base').as_posix(): str(p) for p in (WORK/'base').rglob('*') if p.is_file()}
DESIGN = core.load(WORK / 'design.json')
SP_MAP = {int(k): int(v) for k, v in core.load(WORK / 'sp-map.json').items()}
FX_MAP = {int(k): int(v) for k, v in core.load(WORK / 'fxr/mapping.json').items()}
RES = core.load(WORK / 'ranges.json')

DROP_SP = {1663, 4750000, 4750200, 4750300, 4601080, 5005000, 100330, 150910, 150500, 150514, 4000000, 4000010}
SHARED_GROUP = 116
HERE_WP = core.PORTKIT / 'weaponport'
TAE_BUILD = core.P / 'tools/EldenNR-TaeSourceAdapter/Invoke-TaePlannedBuild.ps1'
TAE_TOOL = core.P / 'tools/TaeMergeTool/bin/Release/net8.0/TaeMergeTool.exe'
NET = core.P / 'tools/BinderMergeTool/bin/Release/net8.0'

reader = pg.AnimationReader(pk, [core.ERR], S / 'reader', 'er')

# ------------------------------------------------------------------------------
# 1. Resolve physical HKX clips, extract from ERR/ER binders, reencode to NR!
# ------------------------------------------------------------------------------
def member_index(binder, label):
    report = core.CACHE / 'members' / f'{label}-{binder.name}.json'
    if not report.exists():
        report.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([str(core.BINDER), 'memberlist', str(binder), str(report), 'shortname'], check=True)
    return core.load(report)

wanted = {}  # (src_group, src_aid) -> clip_filename
for art in DESIGN:
    g = art['sourceGroup']
    for aid in art['actions']:
        pair = pg.resolve_physical(reader.tae, g, aid)
        assert pair is not None, f"Could not resolve physical clip for a{g}_{aid:06d}"
        if pair[0] < 0:
            # FromSoft DLC02 a885_040015 (No-MP follow-up) has ImportsHKX=True, ImportHKXSourceAnimID=-1; uses a885_040010.hkx like 40010/40020/40025
            pair = (g, aid - 5) if (g, aid) == (885, 40015) else (g, aid)
        wanted[(g, aid)] = f'a{pair[0]:03d}_{pair[1]:06d}.hkx'

print(f"=== 1. RESOLVING {len(wanted)} PHYSICAL HKX CLIPS ===")
index, inventories = {}, []
for binder in sorted((core.ERR / 'chr').glob('c0000*anibnd.dcx')):
    j = member_index(binder, 'err')
    inventories.append(j)
    for m in j['Members']:
        index[m['Name'].lower()] = (str(binder), m)

missing_clips = set(n.lower() for n in wanted.values()) - set(index)
if missing_clips:
    for path in er_chr_binders():
        if any(tok in path for tok in ('_a00_lo', '_a00_md')):
            continue
        binder = er_original(path)
        if binder is None:
            continue
        j = member_index(binder, 'er')
        inventories.append(j)
        for m in j['Members']:
            index.setdefault(m['Name'].lower(), (str(binder), m))
        if not (set(n.lower() for n in wanted.values()) - set(index)):
            break

still_missing = set(n.lower() for n in wanted.values()) - set(index)
assert not still_missing, f"Missing source HKX clips: {sorted(still_missing)}"

bybinder = collections.defaultdict(set)
for (g, aid), cname in wanted.items():
    binder, m = index[cname.lower()]
    bybinder[binder].add(m['Name'])

items, seen_sha, loose = [], set(), {}
for binder, names in bybinder.items():
    inv = next(j for j in inventories if j['Binder']['Path'] == binder)
    comp = next((m['Name'] for m in inv['Members'] if '.compendium' in m['Name']), None)
    if comp:
        names.add(comp)
    scope = hashlib.sha256((binder + '\n' + '\n'.join(sorted(names))).encode()).hexdigest()[:16]
    dst = core.CACHE / 'physical-source' / scope
    dst.mkdir(parents=True, exist_ok=True)
    report = dst / 'extract.json'
    if not report.exists():
        subprocess.run([str(core.BINDER), 'extractmembers', binder, str(dst), str(report), *sorted(names)], check=True)
    inv_ex = core.load(report)
    comp_path = next((m['Path'] for m in inv_ex['Extracted'] if '.compendium' in m['Name']), None)
    for m in inv_ex['Extracted']:
        if not m['Name'].endswith('.hkx'):
            continue
        h = m['Sha256'].lower()
        loose[m['Name'].lower()] = dict(path=m['Path'], sha256=h, compendium=comp_path)
        if h in seen_sha:
            continue
        seen_sha.add(h)
        out_hkx = core.CACHE / 'converted' / f'{h}.hkx'
        if not out_hkx.exists():
            items.append(dict(input=m['Path'], output=str(out_hkx), compendium=comp_path, sourceSha256=h))

print(f"  Total unique clips: {len(seen_sha)}, need reencode: {len(items)}")
if items:
    (core.CACHE / 'converted').mkdir(parents=True, exist_ok=True)
    plan_path = A / 'conversion-plan.json'
    core.save(plan_path, dict(items=items, report=str(A / 'conversion-report.json')))
    subprocess.run(['pwsh', '-NoProfile', '-File', str(HERE_WP / 'reencode-motion.ps1'), '-PlanPath', str(plan_path)], check=True)
    rep_conv = core.load(A / 'conversion-report.json')
    bad = [x for x in (rep_conv if isinstance(rep_conv, list) else [rep_conv]) if x['status'] != 'PASS']
    for x in bad:
        Path(x['output']).unlink(missing_ok=True)
    assert not bad, f"HKX reencode failed: {bad[:5]}"

# ------------------------------------------------------------------------------
# 2. Build single private TAE actions/a116.tae + hardlink physical HKXs!
# ------------------------------------------------------------------------------
print("\n=== 2. BUILDING PRIVATE TAE actions/a116.tae ===")
header = pg.extract(Path(EFF['chr/c0000.anibnd.dcx']), 'a00.tae', A / 'header')
sources = [dict(id='nr-header', path=str(header), sha256=core.sha(header))]
added_src = set()

def ensure_err_src(g):
    key = f'err-{g}'
    if key not in added_src:
        p = pg.extract(reader.binder, f'a{g:02d}.tae', A / 'tae-source' / str(g))
        sources.append(dict(id=key, path=str(p), sha256=core.sha(p)))
        added_src.add(key)
    return key

# Extract NR a848.tae (点燃灵火) as donor for 100054 (R1) & 100051 (R2) on 4220 唤起灵火!
nr_reader = pg.AnimationReader(pk, [Path(EFF['chr/c0000.anibnd.dcx']).parent.parent], S / 'nr-reader')
nr_a848_path = pg.extract(Path(EFF['chr/c0000.anibnd.dcx']), 'a848.tae', A / 'tae-source/nr-848')
sources.append(dict(id='nr-848', path=str(nr_a848_path), sha256=core.sha(nr_a848_path)))
nr_a848_40000 = nr_reader.tae(848)[40000]
ev_100054 = next(e for e in nr_a848_40000['Events'] if e['Type'] == 66 and e['Parameters']['SpEffectID'] == 100054)
ev_100051 = next(e for e in nr_a848_40000['Events'] if e['Type'] == 66 and e['Parameters']['SpEffectID'] == 100051)

bits = lambda t: struct.unpack('<i', struct.pack('<f', float(t)))[0]

def resolve_event_source(g, aid, seen=()):
    assert (g, aid) not in seen
    row = reader.tae(g)[aid]
    if row.get('ImportedAnimation') is not None and not row.get('Events'):
        imp = int(row['ImportedAnimation'])
        return resolve_event_source(imp // 1000000 if imp >= 1000000 else g, imp % 1000000, seen + ((g, aid),))
    return g, aid, row

def fix_blade_slots(events):
    """Ensure overlapping Type 118 events on the same dummy/source don't collide on SlotID (same as weaponport)."""
    blades = [ev for ev in events if '_blade' in ev]
    active = []
    for ev in blades:
        raw_hex, t0, t1 = ev.pop('_blade')
        raw = bytes.fromhex(raw_hex)
        slot = struct.unpack_from('<h', raw, 10)[0]
        if slot < 0:
            used = {s for s, a, b in active if a < t1 and t0 < b}
            new_slot = next(i for i in range(16) if i not in used)
            word_before = struct.unpack_from('<i', raw, 8)[0]
            tip = struct.unpack_from('<h', raw, 8)[0]
            word_after = struct.unpack('<i', struct.pack('<hh', tip, new_slot))[0]
            ev.setdefault('patches', []).append(dict(offset=8, before=word_before, after=word_after))
            active.append((new_slot, t0, t1))
        else:
            active.append((slot, t0, t1))

acts = []
carriers = []
adapt = []

for art in DESIGN:
    g = art['sourceGroup']
    jmap = {int(k): int(v) for k, v in art['judgeMap'].items()}
    for src_aid in art['actions']:
        taid = int(art['actionMap'][str(src_aid)])
        cname = wanted[(g, src_aid)]
        converted = core.CACHE / 'converted' / (loose[cname.lower()]['sha256'] + '.hkx')
        assert converted.exists(), f"Missing converted clip {converted}"
        dest = A / 'hkx' / f'a{SHARED_GROUP:03d}_{taid:06d}.hkx'
        core.link(converted, dest)

        ev_g, ev_aid, row = resolve_event_source(g, src_aid)
        src_key = ensure_err_src(ev_g)
        events = []
        for e in row['Events']:
            et = e['Type']
            raw = bytes.fromhex(e['RawParameterHex'])
            p = e.get('Parameters') or {}
            ref = dict(source=src_key, action=ev_aid, index=e['Index'], type=et,
                       parameterSha256=e['RawParameterSha256'])
            # Drop/remap SpEffect events (66/67/302)
            if et in (66, 67, 302):
                val = struct.unpack_from('<i', raw, 0)[0]
                if val in DROP_SP:
                    adapt.append(dict(art=art['name'], action=taid, type=et, source=val, decision='DROP'))
                    continue
                if val in SP_MAP:
                    ref.setdefault('patches', []).append(dict(offset=0, before=val, after=SP_MAP[val]))
            # Remap Type 331 (AddSpEffect_WeaponArts)
            elif et == 331:
                for off in (0, 4):
                    val = struct.unpack_from('<i', raw, off)[0]
                    if val in DROP_SP:
                        ref.setdefault('patches', []).append(dict(offset=off, before=val, after=-1))
                    elif val in SP_MAP:
                        ref.setdefault('patches', []).append(dict(offset=off, before=val, after=SP_MAP[val]))
            # Drop invalid FXR <= 0 or remap converted FXRs (Types 96, 118)
            elif et in (96, 118):
                fid = struct.unpack_from('<i', raw, 0)[0]
                if fid <= 0:
                    adapt.append(dict(art=art['name'], action=taid, type=et, source=fid, decision='DROP_INVALID_FXR'))
                    continue
                if fid in FX_MAP:
                    ref.setdefault('patches', []).append(dict(offset=0, before=fid, after=FX_MAP[fid]))
                if et == 118:
                    ref['_blade'] = (e['RawParameterHex'], e['StartTime'], e['EndTime'])
            # Remap BehaviorJudgeID (Types 1 & 2, offset 8)
            elif et in (1, 2):
                j = struct.unpack_from('<i', raw, 8)[0]
                assert j == p.get('BehaviorJudgeID'), f"Offset 8 mismatch on T{et} a{ev_g}_{ev_aid}: {j} vs {p}"
                if j >= 1000:
                    assert j in jmap, f"Unmapped judge {j} in {art['name']} a{ev_g}_{ev_aid}"
                    ref.setdefault('patches', []).append(dict(offset=8, before=j, after=jmap[j]))
            # Convert ER Type 605 pose indices to NR!
            elif et == 605 and struct.unpack_from('<i', raw, 4)[0] in (0, 28, 29):
                ref['nrPose605'] = True
            events.append(ref)

        # Inject R1 (100054) & R2 (100051) follow-up windows on 4220 唤起灵火 40000 & 40005!
        if art['sourceArt'] == 4220 and src_aid in (40000, 40005):
            for ev_t, sp_lbl in ((ev_100054, 100054), (ev_100051, 100051)):
                events.append(dict(
                    source='nr-848', action=40000, index=ev_t['Index'], type=66,
                    parameterSha256=ev_t['RawParameterSha256'],
                    timeBits=dict(start=bits(1.800), end=bits(3.400)),
                ))
                adapt.append(dict(art=art['name'], action=taid, type=66, source=sp_lbl, decision='INJECT_GHOSTFLAME_FOLLOWUP_WINDOW'))

        fix_blade_slots(events)
        acts.append(dict(
            id=taid, animationFileName=row['AnimFileName'],
            physicalAnimationId=SHARED_GROUP * 1000000 + taid,
            importsHKX=False,
            loop=bool((row.get('PhysicalImport') or {}).get('IsLoopByDefault', False)),
            events=events,
        ))
        carriers.append(dict(
            art=art['targetArt'], slot=art['slot'], name=art['name'],
            sourceGroup=g, sourceAction=src_aid, sourcePhysical=cname,
            targetGroup=SHARED_GROUP, targetAction=taid,
            path=str(dest), sha256=core.sha(dest),
        ))

acts.sort(key=lambda x: x['id'])
tae_out = A / f'a{SHARED_GROUP}.tae'
tae_out.unlink(missing_ok=True)
core.save(A / 'tae-request.json', dict(
    schemaVersion=1,
    soulsFormatsAssembly=str(NET / 'SoulsFormats.dll'),
    oodlePath=str(NET / 'oo2core_9_win64.dll'),
    reportPath=str(A / 'tae-build-report.json'),
    sources=sources,
    outputs=[dict(path=str(tae_out), headerSource='nr-header', internalId=SHARED_GROUP * 1000000, actions=acts)],
))
core.save(A / 'carriers.json', carriers)
core.save(A / 'adaptations.json', adapt)

subprocess.run(['pwsh', '-NoProfile', '-File', str(TAE_BUILD), '-RequestPath', str(A / 'tae-request.json')], check=True)
subprocess.run([str(TAE_TOOL), 'inventory', str(tae_out), str(tae_out.with_suffix('.inventory.json'))], check=True)
print(f"  Built {tae_out.name}: {len(acts)} actions, {len(carriers)} physical HKXs, {len(adapt)} adaptations")

# ------------------------------------------------------------------------------
# 3. Audio Import: delegate directly to weaponport/audio.py!
# ------------------------------------------------------------------------------
print("\n=== 3. PORTING MISSING AUDIO VIA weaponport/audio.py ===")
LAYERS = [WORK / 'base']

class _BatchShim:
    def __init__(self):
        self.work = WORK
        self.cfg = core.load(WORK / 'batch.json') if (WORK / 'batch.json').exists() else {}
        c2500 = original('er', '/cs_c2500.bnk')
        if c2500:
            self.cfg = dict(self.cfg)
            self.cfg['audioSourceBanks'] = [{'name': '/cs_c2500.bnk', 'path': str(c2500)}]
    def effective(self, rel):
        return next((p / rel for p in reversed(LAYERS) if (p / rel).is_file()), None)
    def run(self, cmd, label=''):
        return subprocess.run([str(x) for x in cmd], check=True)

wp_audio.reservations = lambda batch: RES
wp_audio.audio(_BatchShim())
print("\nSTEP 4B COMPLETE!")
