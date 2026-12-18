"""models: source weapon models (ERR loose parts, else vanilla ER) rebuilt on the NR donor's parts binder by
models.ps1. Writes models-inputs.json, models/{inputs/,material-sources.json} and, from models.ps1,
models/{overlay/parts/,files.json,results.json}.
"""
from __future__ import annotations

from pathlib import Path

from core import BINDER, load, save
from sources import original, source_file

HERE = Path(__file__).resolve().parent
TEMPLATE_MODEL = 617  # NR wp_a_0617: its mesh 1 is the native SFX vertex layout every converted mesh is mapped onto
MATERIALS = ['allmaterial.matbinbnd.dcx', 'allmaterial_dlc01.matbinbnd.dcx']


def nr_file(b, rel):
    return b.effective(rel) or original('nr', '/' + rel)


def layout_providers():
    """First NR example of every rigid native mesh layout (layout_library.py) -> (model id, member, mesh, layout).
    models.ps1 maps a source mesh the default template cannot hold (3 UVs, melee-b  wp_a_0462) onto one."""
    import layout_library
    lib = load(layout_library.OUT) if layout_library.OUT.exists() else layout_library.build()
    seen = {}
    for m in lib['models']:
        for x in m['meshes']:
            sig = x['layout']
            if m['version'] == 0x20021 and 'BoneIndices/UShort2' in sig and sig.count('Position/') == 1 and sig not in seen:
                seen[sig] = (int(m['binder'][5:9]), m['member'], x['index'], sig)
    return list(seen.values())


def skinned_providers():
    """First NR example of every weighted weapon mesh layout (BoneIndices/UByte4 + BoneWeights)."""
    import layout_library
    lib = load(layout_library.OUT) if layout_library.OUT.exists() else layout_library.build()
    seen = {}
    for m in lib['models']:
        for x in m['meshes']:
            sig = x['layout']
            if (m['version'] == 0x20021 and 'BoneIndices/UByte4' in sig and 'BoneWeights/' in sig and 'Bitangent' not in sig
                    and sig.count('Position/') == 1 and sig not in seen):
                seen[sig] = (int(m['binder'][5:9]), m['member'], x['index'], sig)
    return list(seen.values())


def models(b):
    M = b.work / 'models'
    M.mkdir(exist_ok=True)
    providers = layout_providers()
    weighted = skinned_providers()
    src = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    nrw = b.table('nr', 'EquipParamWeapon')
    sources = {w['source']: src[w['source']]['cells']['equipModelId'] for w in b.weapons}
    donors = {w['donor']: nrw[w['donor']]['cells']['equipModelId'] for w in b.weapons}
    binders, jobs = {}, []
    for label, ids in (('source', set(sources.values())), ('nr', set(donors.values()) | {TEMPLATE_MODEL} | {p[0] for p in providers + weighted})):
        for n in sorted(ids):
            rel = f'parts/wp_a_{n:04d}.partsbnd.dcx'
            binder = source_file(rel) if label == 'source' else nr_file(b, rel)
            if binder is None:
                raise SystemExit(f'找不到 {label} 模型 {rel}')
            if label == 'nr':
                binders[str(n)] = str(binder)
            dst = M / 'inputs' / f'{label}-{n}'
            dst.mkdir(parents=True, exist_ok=True)
            if not (dst / 'extract.json').exists():
                b.run([BINDER, 'memberlist', binder, dst / 'members.json', 'shortname'], f'models/list-{label}-{n}')
                names = [m['Name'] for m in load(dst / 'members.json')['Members']]
                b.run([BINDER, 'extractmembers', binder, dst, dst / 'extract.json', *names], f'models/extract-{label}-{n}')
            jobs.append(dict(label=label, id=n, root=str(dst), binder=str(binder)))
    # batch.json weapon modelDummies: extra dummies `distance` m along an existing dummy's forward (melee-a ,
    # 花蕾刀: 190/191 at the edge of the art's swing light, where the trail's hits reach and its butterflies drop)
    save(b.work / 'models-inputs.json', dict(donors={str(k): v for k, v in donors.items()},
                                             sources={str(k): v for k, v in sources.items()}, donorBinders=binders,
                                             dummies={str(w['source']): w['modelDummies'] for w in b.weapons if w.get('modelDummies')}))
    save(M / 'inputs.json', jobs)
    save(M / 'layout-providers.json', [dict(path=str(M / 'inputs' / f'nr-{n}' / member), mesh=i, layout=sig) for n, member, i, sig in providers])
    save(M / 'skinned-providers.json', [dict(path=str(M / 'inputs' / f'nr-{n}' / member), mesh=i, layout=sig) for n, member, i, sig in weighted])
    mats = []
    for name in MATERIALS:
        binder = nr_file(b, 'material/' + name)
        dst = M / 'materials' / name
        dst.mkdir(parents=True, exist_ok=True)
        if not (dst / 'members.json').exists():
            b.run([BINDER, 'memberlist', binder, dst / 'members.json', 'shortname'], 'models/list-' + name)
        mats.append(dict(binder=str(binder), inventory=str(dst / 'members.json')))
    save(M / 'material-sources.json', mats)
    b.run(['pwsh', '-NoProfile', '-File', HERE / 'models.ps1', '-Work', b.work], 'models/build')
    results = load(M / 'results.json')
    results = [results] if isinstance(results, dict) else results  # ConvertTo-Json unwraps a one-weapon batch
    print('MODELS', [(r['weapon'], r['status'], r.get('models')) for r in results], flush=True)
