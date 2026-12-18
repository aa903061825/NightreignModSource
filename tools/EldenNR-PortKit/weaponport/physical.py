"""physical: resolve every source action's physical HKX (following TAE imports), find it in ERR's binders or the
vanilla ER binders, extract once and queue NR re-encoding. Writes actions/{resolved,absent,loose}.json and
actions/conversion-plan.json; conversion itself runs in the actions stage.
"""
from __future__ import annotations

import collections
import hashlib

from core import BINDER, CACHE, ERR, file_key, load, save
from sources import er_chr_binders, er_original


def member_index(b, binder, label):
    scope = label + ('-' + file_key(binder) if label == 'err' and b.cfg.get('sourceRoot') else '')
    report = CACHE / 'members' / (scope + '-' + binder.name + '.json')
    if not report.exists():
        report.parent.mkdir(parents=True, exist_ok=True)
        b.run([BINDER, 'memberlist', binder, report, 'shortname'], 'actions/inventory-' + label + '-' + binder.stem)
    return load(report)


def physical(b):
    import portkit as pk
    import port_gates as pg
    A = b.work / 'actions'
    A.mkdir(exist_ok=True)
    reader = pg.AnimationReader(pk, [ERR], b.work / 'source/reader', 'er')
    wanted = {}
    for g, acts in load(b.work / 'events.json').items():
        for a in acts:
            pair = pg.resolve_physical(reader.tae, int(g), a['ID'])
            if pair:
                wanted[int(g), a['ID']] = f'a{pair[0]:03d}_{pair[1]:06d}.hkx'
    save(A / 'resolved.json', [dict(group=g, action=a, name=n) for (g, a), n in wanted.items()])
    index, inventories = {}, []
    source_binders = [ERR / rel for rel in b.cfg['sourceAnimationBinders']] if b.cfg.get('sourceAnimationBinders') else sorted((ERR / 'chr').glob('c0000*anibnd.dcx'))
    for binder in source_binders:
        j = member_index(b, binder, 'err')
        inventories.append(j)
        for m in j['Members']:
            index[m['Name'].lower()] = (str(binder), m)
    missing = set(wanted.values()) - set(index)
    if missing:
        # ERR only ships the binders it changed; the rest of the moveset is vanilla ER.
        for path in er_chr_binders():
            if not any(n in path for n in ('_a00_lo', '_a00_md')):
                binder = er_original(path)
                if binder is None:
                    continue
                j = member_index(b, binder, 'er')
                inventories.append(j)
                for m in j['Members']:
                    index.setdefault(m['Name'].lower(), (str(binder), m))
            if not set(wanted.values()) - set(index):
                break
    bybinder, resolved, absent = collections.defaultdict(set), [], []
    for (g, a), name in wanted.items():
        if name.lower() not in index:
            absent.append(dict(group=g, action=a, name=name))
            continue
        binder, m = index[name.lower()]
        bybinder[binder].add(m['Name'])
        resolved.append(dict(group=g, action=a, name=name, binder=binder, sha256=m['Sha256'].lower()))
    save(A / 'resolved-members.json', resolved)
    save(A / 'absent.json', absent)
    items, seen, loose = [], set(), {}
    for n, (binder, names) in enumerate(bybinder.items()):
        inv = next(j for j in inventories if j['Binder']['Path'] == binder)
        comp = next((m['Name'] for m in inv['Members'] if '.compendium' in m['Name']), None)
        if comp:
            names.add(comp)
        scope = hashlib.sha256((binder + '\n' + '\n'.join(sorted(names))).encode()).hexdigest()[:16]
        dst = CACHE / 'physical-source' / scope
        dst.mkdir(parents=True, exist_ok=True)
        report = dst / 'extract.json'
        if not report.exists():
            b.run([BINDER, 'extractmembers', binder, dst, report, *sorted(names)], f'actions/extract-{n}')
        inv = load(report)
        comp = next((m['Path'] for m in inv['Extracted'] if '.compendium' in m['Name']), None)
        for m in inv['Extracted']:
            if not m['Name'].endswith('.hkx'):
                continue
            h = m['Sha256'].lower()
            loose[m['Name'].lower()] = dict(path=m['Path'], sha256=h, compendium=comp)
            if h in seen:
                continue
            seen.add(h)
            out = CACHE / 'converted' / (h + '.hkx')
            if not out.exists():
                items.append(dict(input=m['Path'], output=str(out), compendium=comp, sourceSha256=h))
    save(A / 'loose.json', loose)
    save(A / 'conversion-plan.json', dict(items=items, report=str(A / 'conversion-report.json')))
    print('PHYSICAL', len(wanted), 'convert', len(items), 'absent', len(absent), absent[:10], flush=True)
