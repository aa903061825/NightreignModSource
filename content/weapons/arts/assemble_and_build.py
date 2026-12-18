import collections
import functools
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/EldenNR-PortKit/weaponport"))
import core

WORK = Path(__file__).resolve().parent
PREFIX = 'NRErrArts11'
TAG = 'ErrArts11'
POOL = 18200000
SHARED_GROUP = 116
SFX = 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx'
LAYERS = [WORK / 'base']


def eff_path(rel: str):
    return next((p / rel for p in reversed(LAYERS) if (p / rel).is_file()), None)


def physical_binder(group: int) -> str:
    rel = f'chr/c0000_a{group // 100}x.anibnd.dcx'
    return rel if eff_path(rel) else 'chr/c0000_a9x.anibnd.dcx'


def assemble():
    changes = []
    definitions=[]
    def change(oid, kind, path, spec, purpose):
        changes.append(dict(id=oid,kind=kind,path=path,spec=spec,purpose=purpose))

    def member(oid, path, name, mid, payload, flags=2, extra=None, reserved=True):
        spec = dict(memberId=mid, memberName=name, memberFlags=flags, requireExactId=True,
                    beforeSha256=None, acceptedSha256=core.sha(payload), payload=str(payload))
        spec.update(extra or {})
        change(oid, 'BINDER_MEMBER', path, spec, 'Private source-bound member ' + name.replace('\\', '/').split('/')[-1])
    D = core.load(WORK / 'design.json')

    # 1. PARAM_ROWS
    change('parameters', 'PARAM_ROWS', 'regulation.bin',
           dict(rows=core.load(WORK / 'param-replay-rows.json')),
           '11 remaining ERR/ER DLC skills, behavior/bullet/atk/speffect closure, weapon bindings & drop pools')

    # 2. PRIVATE_FILE (streamed WEMs if any)
    for x in core.load(WORK / 'audio/files.json'):
        change('private-' + Path(x['path']).stem, 'PRIVATE_FILE', x['relative'],
               dict(privateOwner=True, beforeSha256=None, acceptedSha256=x['sha256'], payload=x['path']),
               'Private streamed WEM')

    # 3. Single shared TAE a116.tae
    header = next(m for m in core.load(WORK / 'source/eff-anibnd-members.json')['Members'] if m['Name'] == 'a00.tae')
    tae_prefix = header['FullName'].rsplit('\\', 1)[0]
    tae_path = WORK / 'actions' / f'a{SHARED_GROUP}.tae'
    member(f'tae-{SHARED_GROUP}', 'chr/c0000.anibnd.dcx', f'{tae_prefix}\\a{SHARED_GROUP}.tae',
           5000000 + SHARED_GROUP, tae_path)
    definitions.append(dict(
        type='PlayerAction', id=SHARED_GROUP, physicalPath='chr/c0000.anibnd.dcx',
        definitionOwner=f'TAE:chr/c0000.anibnd.dcx:a{SHARED_GROUP}',
        semanticName=f'{TAG} shared 11-art TAE group', consumers=['HKS', 'CMSG'], remappable=False,
    ))

    # 4. Physical HKX clips in physical_binder(116)
    phys_bn = physical_binder(SHARED_GROUP)
    for f in sorted((WORK / 'actions/hkx').glob('*.hkx')):
        group, aid = map(int, f.stem[1:].split('_'))
        member('physical-' + f.stem, phys_bn,
               f'N:\\FDP\\data\\INTERROOT_win64\\chr\\c0000\\hkx\\a{group:03d}\\{f.name}',
               1000000000 + group * 1000000 + aid, f)

    # 5. Behavior Route Recipe
    change('behavior', 'BEHAVIOR_ROUTE_RECIPE', 'chr/c0000.behbnd.dcx',
           core.load(WORK / 'runtime/behavior-spec.json'),
           '11 private skill routes via AddDamageIndex; original branches retained')

    # 6. HKS Source Tail
    change('hks', 'HKS_SOURCE_TAIL', 'action/script/c0000.hks',
           core.load(WORK / 'runtime/hks-spec.json'),
           'Private route producer, ERR one-shot/shield/half-blend/rolling wrappers')

    # 7. FMG Text
    for x in core.load(WORK / 'text-ops.json'):
        change(x['id'], x['kind'], x['path'], x['spec'], 'Chinese art names, info and captions')
    # 8. Converted FXRs + reslists + any missing FXR resources
    look = core.load(WORK / 'fxr/lookup.json')
    m_base = POOL // 1000  # 18200
    for ix, x in enumerate(core.load(WORK / 'fxr/converted.json')):
        new = x['targetId']
        fxname = f'f{new:09d}.fxr'
        resname = fxname.replace('.fxr', '.ffxreslist')
        full = x['member']['FullName'].replace(x['member']['Name'], fxname)
        rfull = x['resourceMember']['FullName'].replace(x['resourceMember']['Name'], resname)
        member('fxr-' + str(new), SFX, full, m_base + ix, x['converted'], x['member']['Flags'])
        member('reslist-' + str(new), SFX, rfull, 400000 + m_base + ix, x['resConverted'], x['resourceMember']['Flags'])
        definitions.append(dict(
            type='FXR', id=new, physicalPath=SFX, definitionOwner='FXR:' + str(new),
            semanticName=f'{TAG} {x["id"]}', consumers=['Private source TAE/Bullet closure'], remappable=False,
        ))
    for ix, name in enumerate(core.load(WORK / 'fxr/resource-missing.json')):
        src = look['err'].get(name.lower())
        if not src:
            print(f'  WARNING: resource-missing {name} not in ERR lookup, skipping')
            continue
        out_r = WORK / 'fxr/resources'
        out_r.mkdir(exist_ok=True)
        payload = out_r / name
        if not payload.exists():
            subprocess.run([str(core.BINDER), 'extractmembers', src['binder'], str(out_r),
                            str(out_r / (name + '-extract.json')), name], check=True)
        band = {'.tpf': 100000, '.flver': 200000, '.anibnd': 300000}[Path(name).suffix.lower()]
        member('sfx-resource-' + name, SFX, src['member']['FullName'], band + m_base + ix, payload, src['member']['Flags'])

    # 9. Audio (WWISE_OBJECTS if non-empty)
    audio = core.load(WORK / 'audio/batch.json')
    if audio['objects']:
        change('audio', 'WWISE_OBJECTS', 'sd/cs_main.bnk', audio,
               'Original ER Play/Stop closure with private playback and external streaming media')

    (WORK / 'effects.json').write_text(json.dumps(changes,ensure_ascii=False,indent=2),encoding='utf-8')

if __name__=='__main__':
    assemble()
