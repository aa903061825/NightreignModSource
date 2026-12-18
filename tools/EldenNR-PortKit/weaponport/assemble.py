"""Generate an offline change plan for manually supplied ID reservations."""
from __future__ import annotations

import collections
import functools
import hashlib
import json
from pathlib import Path

from core import BINDER, ER, ERR, P, link, load, save, sha
from plan import reservations
from params import produce
DERIVED_TYPES = {'TAEAnimation', 'BehaviorParam_PC', 'MenuIcon', 'SfxTexture', 'SfxModel'}  # SfxModel: private effect models (fxr.private_models)

SFX = 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx'


def ids(b):
    tag = b.prefix[2:] if b.prefix.startswith('NR') else b.prefix
    return tag, b.cfg.get('componentId', b.prefix)

def physical_binder(b, group):
    """c0000_a<hundreds>x like vanilla when the base ships it loose (melee-a a2x for 217-229), else a9x
    (a7xx members can stay there)."""
    rel = f'chr/c0000_a{group // 100}x.anibnd.dcx'
    return rel if b.effective(rel) else 'chr/c0000_a9x.anibnd.dcx'


def assemble(b):
    W = b.work
    tag, component = ids(b)
    changes, definitions = [], load(W / 'param-definitions.json')
    reqs = load(W / 'id-request.json')['requests']
    if (W / 'param-reservations.json').exists():  # same-ID rows params copies outside the private pools (absorp)
        reqs += load(W / 'param-reservations.json')
    authority = 'Frozen ' + load(W / 'source-base.json')['currentCandidate']['packageId'] + '; ERR mechanism and vanilla ER numbers'

    def change(oid, kind, path, spec, purpose):
        changes.append(dict(operationId=oid, state='retained', operation='ADD',
                            location=dict(physicalPath=path, ownerKey=f'{kind}:{path}:{oid}', semanticScope=purpose), purpose=purpose,
                            dependencies=[], implementation=dict(method=kind, adapterDirectory='tools/EldenNR-ComponentReplay',
                                                                 sourceAuthority=authority, conflictPolicy='STOP_NARROW_SCOPE'),
                            batch=dict(kind=kind, physicalPath=path, spec=spec)))

    def span(q):
        if isinstance(q['range'], list):
            return q['range'][0], q['range'][-1]
        lo, _, hi = str(q['range']).partition('-')
        return int(lo), int(hi or lo)

    own_ranges = [(q['type'], q.get('physicalPath', 'regulation.bin'), *span(q)) for q in reqs if q.get('action') == 'reserve' and 'range' in q]

    def covered(record):
        # an exact request inside the task's own reserved block overlaps that block and stops Prepare
        # (ID_OCCUPIED_REQUIRES_FULL_CLOSURE_RECONCILIATION, melee-a ): the definition alone is enough
        return any(t == record['type'] and p == record.get('physicalPath') and lo <= record.get('id', -1) <= hi for t, p, lo, hi in own_ranges)

    @functools.cache
    def held():
        # The same ER resource shipped by another open task (melee-a and -b both carry s10058_a.tpf, ) is
        # requested with that task's exact range and sharedWithTask; only ABANDONED footprints release their IDs.
        # A slot this task already holds stays a plain request (adding sharedWithTask breaks its own continuity).
        out, own = {}, {}
        for f in (P / '_pending-merges/footprints').glob('*.json'):
            fp = load(f)
            if fp.get('state') == 'ABANDONED':
                continue
            for x in fp.get('idReservations', []):
                if x.get('start') == x.get('end') and x.get('state') == 'RESERVED':
                    key = (x['namespace'], x.get('scope') or x.get('physicalPath'), x['start'])
                    if fp.get('taskId') == b.task:
                        own[key] = x
                    elif x['namespace'] in DERIVED_TYPES:
                        out.setdefault(key, fp['taskId'])
        return {k: v for k, v in out.items() if k not in own}, own

    def reserve(record, label):
        record = dict(record)
        key = (record['type'], record.get('physicalPath'), record.get('id'))
        shared = held()[0].get(key)
        # A slot this task reserved in an earlier run keeps that requestId; changed content (a rerun rebuilt the
        # private a2xx.tae, melee-a/-b ) is a revision of it, otherwise Prepare sees its own old record as an occupant.
        prior = held()[1].get(key)
        record.setdefault('definitionOwner', f'{record["type"]}:{record.get("physicalPath")}:{record.get("id", record.get("name"))}')
        record.setdefault('semanticName', label)
        record.setdefault('consumers', [f'{tag} source-bound closure'])
        record.setdefault('remappable', False)
        definitions.append(record)
        if covered(record):
            return
        # one SfxTexture ID covers every s<n>_*.tpf member (a rebuilt model's _a and _n, melee-a ); a second
        # request for it conflicts with the first
        if any(q['type'] == record['type'] and q.get('physicalPath') == record.get('physicalPath') and q.get('id') == record.get('id')
               and q.get('requestId', '').startswith('actual-') for q in reqs if record['type'] in DERIVED_TYPES):
            return
        rid = 'actual-' + hashlib.sha256(json.dumps(record, sort_keys=True).encode()).hexdigest()[:22]
        extra = {'sharedWithTask': shared} if shared else {}
        if prior:
            extra = {k: prior[k] for k in ('sharedWithTask',) if k in prior}
            if prior.get('contentSha256') != record.get('contentSha256'):
                extra['revisionOf'] = {'requestId': prior['requestId'], 'requestIdentity': prior['requestIdentity']}
            rid = prior['requestId']
        reqs.append(dict(record, requestId=rid, action='reserve', **extra))

    def member(oid, path, name, mid, payload, flags=2, extra=None, reserved=True):
        spec = dict(memberId=mid, memberName=name, memberFlags=flags, requireExactId=True, beforeSha256=None, acceptedSha256=sha(payload), payload=str(payload))
        spec.update(extra or {})
        change(oid, 'BINDER_MEMBER', path, spec, 'Private source-bound member ' + name.replace('\\', '/').split('/')[-1])
        if reserved:
            reserve(dict(type='BinderMember', id=mid, physicalPath=path, memberName=name, memberFlags=flags, contentSha256=spec['acceptedSha256']),
                    f'{tag} private resource')

    D = load(W / 'design.json')
    change('parameters', 'PARAM_ROWS', 'regulation.bin', dict(rows=produce(b)),
           'Weapon bodies, source attack closure, NR variants and normal acquisition')
    for x in load(W / 'models/files.json') + load(W / 'audio/files.json'):
        change('private-' + Path(x['path']).stem, 'PRIVATE_FILE', x['relative'],
               dict(privateOwner=True, beforeSha256=None, acceptedSha256=x['sha256'], payload=x['path']), 'Private model or streamed WEM')
    header = next(m for m in load(W / 'source/base-main-members.json')['Members'] if m['Name'] == 'a00.tae')
    prefix = header['FullName'].rsplit('\\', 1)[0]
    for d in D:
        if d.get('noPrivateTae'):
            continue
        g = d['group']
        f = W / 'actions' / f'a{g}.tae'
        # The whole private group is one new member. TAE_ACTIONS + createMember stops Build
        # with "TAE donor fingerprint mismatch" (inventory fingerprints != owner LEGACY_V1 hash, melee-a ).
        member('tae-' + str(g), 'chr/c0000.anibnd.dcx', prefix + f'\\a{g}.tae', 5000000 + g, f)
        definitions.append(dict(type='PlayerAction', id=g, physicalPath='chr/c0000.anibnd.dcx', definitionOwner=f'TAE:chr/c0000.anibnd.dcx:a{g}',
                                semanticName=d['name'] + ' private moves', consumers=['spAtkcategory', 'HKS', 'CMSG'], remappable=False))
    for f in sorted((W / 'actions/hkx').glob('*.hkx')):
        group, aid = map(int, f.stem[1:].split('_'))
        member('physical-' + f.stem, physical_binder(b, group), f'N:\\FDP\\data\\INTERROOT_win64\\chr\\c0000\\hkx\\a{group:03d}\\{f.name}',
               1000000000 + group * 1000000 + aid, f)
    change('behavior', 'BEHAVIOR_ROUTE_RECIPE', 'chr/c0000.behbnd.dcx', load(W / 'runtime/behavior-spec.json'),
           'Private right/left/both/art routes; original branches retained')
    change('hks', 'HKS_SOURCE_TAIL', 'action/script/c0000.hks', load(W / 'runtime/hks-spec.json'),
           'Private route producers and scoped ERR one-shot lifecycle')
    for x in load(W / 'text-ops.json'):
        change(x['id'], x['kind'], x['path'], x['spec'], 'Chinese display and original item/art icons')
    definitions += load(W / 'text-definitions.json')
    reqs += load(W / 'text-reservations.json')
    base_member = int(b.cfg['pool']) // 100
    for x in load(W / 'icons/knowledge/knowledge-members.json'):
        q = x['quality']
        hdr, dat = f'menu/00_solo_{q}.tpfbhd', f'menu/00_solo_{q}.tpfbdt'
        for part, path in (('header', hdr), ('data', dat)):
            # Name identity is stable; the joint BXF writer allocates a free physical slot. Not reserved: the probe
            # reads BHF4 headers as BND4 (unverified). Reserve these separately.
            member(f'knowledge-{q}-{x["iconId"]}-{part}', path, x['name'], base_member + x['iconId'], x['payload'], 2,
                   dict(bxfPair=dict(outputPart=part, header=hdr, data=dat), requireExactId=False, preserveMemberOrder=True), reserved=False)
    look = load(W / 'fxr/lookup.json')
    m = int(b.cfg['pool']) // 1000
    for ix, x in enumerate(load(W / 'fxr/converted.json')):
        new = x['targetId']
        fxname = f'f{new:09d}.fxr'
        resname = fxname.replace('.fxr', '.ffxreslist')
        full = x['member']['FullName'].replace(x['member']['Name'], fxname)
        rfull = x['resourceMember']['FullName'].replace(x['resourceMember']['Name'], resname)
        member('fxr-' + str(new), SFX, full, m + ix, x['converted'], x['member']['Flags'])
        member('reslist-' + str(new), SFX, rfull, 400000 + m + ix, x['resConverted'], x['resourceMember']['Flags'])
        definitions.append(dict(type='FXR', id=new, physicalPath=SFX, definitionOwner='FXR:' + str(new), semanticName=f'{tag} {x["id"]}',
                                consumers=['Private source TAE/Bullet/VFX/trace closure'], remappable=False))
    for ix, name in enumerate(load(W / 'fxr/resource-missing.json')):
        src = look['err'][name.lower()]
        out = W / 'fxr/resources'
        out.mkdir(exist_ok=True)
        payload = out / name
        if not payload.exists():
            b.run([BINDER, 'extractmembers', src['binder'], out, out / (name + '-extract.json'), name], 'fxr/resource-' + name)
        # typed member band, as below (ERTE Friede scythe the art's scythe model s80120 at 116200 sat among
        # the textures and never showed)
        band = {'.tpf': 100000, '.flver': 200000, '.anibnd': 300000}[Path(name).suffix.lower()]
        member('sfx-resource-' + name, SFX, src['member']['FullName'], band + m + ix, payload, src['member']['Flags'])
    # source effect models NR numbers as another model, under their private number (fxr.private_models)
    for ix, x in enumerate(load(W / 'fxr/private-models.json') if (W / 'fxr/private-models.json').exists() else []):
        src = look['err'][x['source']]
        payload = W / 'fxr/models/private' / x['target']
        if not payload.exists():
            payload.parent.mkdir(parents=True, exist_ok=True)
            link(W / 'fxr/models/err' / x['source'], payload)
        # ffxbnd member IDs are typed by range (effects < 100000, tpf 1xxxxx, flver 2xxxxx, reslist 4xxxxx): a model at
        # 115650 sat among the textures and the thrown 流纹大槌 never showed (melee-a ; every native model is 2xxxxx)
        member('sfx-model-' + x['target'], SFX, src['member']['FullName'].replace(src['member']['Name'], x['target']),
               200000 + m + 50 + ix, payload, src['member']['Flags'])
    # textures of a model fxr.py rebuilt as an NR S[AMSN] effect model (sfx-model-convert.ps1), next to sfx\model
    textures = load(W / 'fxr/model-textures.json') if (W / 'fxr/model-textures.json').exists() else {}
    for ix, (n, name) in enumerate((n, t) for n, v in sorted(textures.items()) for t in v['tpfs']):
        src = look['err'][next(x['source'] for x in load(W / 'fxr/private-models.json') if x['target'] == f's{int(n):05d}.flver')]['member']
        full = src['FullName'].replace('\\model\\' + src['Name'], '\\tex\\' + name)
        member('sfx-texture-' + name, SFX, full, 100000 + m + 70 + ix, W / 'fxr/models/private' / name, src['Flags'])
    audio = load(W / 'audio/batch.json')
    if audio['objects']:
        change('audio', 'WWISE_OBJECTS', 'sd/cs_main.bnk', audio, 'Original ER Play/Stop closure with private playback and external streaming media')
    reqs += load(W / 'audio/event-reservations.json')['requests']
    for x in audio['objects']:
        if x.get('before') is not None:  # an existing object edited in place keeps its native owner
            continue
        definitions.append(dict(type='WwiseHIRC', id=x['id'], physicalPath='sd/cs_main.bnk', definitionOwner='WWISE:sd/cs_main.bnk:' + str(x['id']),
                                semanticName=f'{tag} selected sound', consumers=['Selected TAE/FXR Play/Stop'], remappable=False))
    for x in load(W / 'audio/files.json'):
        i = int(Path(x['path']).stem)
        definitions.append(dict(type='WEM', id=i, physicalPath='sd/cs_main.bnk', definitionOwner='WEM:' + str(i), semanticName=f'{tag} streamed media',
                                consumers=['Private Sound media source'], remappable=False))
    im = load(W / 'idmap.json')
    im['weaponRoutes'] = [dict(weapon=d['target'], sourceWeapon=d['source'], sourceVariation=d['sourceVariation'], targetVariation=d['variation'],
                               baseGroup=d['baseGroup'], specialGroup=d['specialGroup'], skillGroup=d['skillGroup'], group=d['group'], skillSide='err')
                          for d in D if not d.get('noPrivateTae')]
    # plan.art_types renumbers a type NR uses for another skill; art-category wants the move declared
    im.setdefault('external', {})['swordArtsType'] = {str(d['sourceArtType']): d['artType'] for d in D
                                                      if d.get('sourceArtType', d['artType']) != d['artType']}
    save(W / 'idmap.json', im)
    derived = W / 'required-derived-ids.json'
    for record in load(derived) if derived.exists() else []:
        reserve(record, f'{tag} actual semantic definition derived by Prepare')
    definitions = list({tuple(str(x.get(k)) for k in ('type', 'id', 'physicalPath', 'memberId', 'memberName', 'scope')): x
                        for x in definitions}.values())
    reservation = dict(requests=reqs, plannedOwners=load(W / 'variables.json')['plannedOwners'])
    title = b.cfg.get('title') or f'ERR {tag} {len(D)}把 · ER原版数值'
    save(W / 'prepare-request.json', dict(
        schemaVersion=1, componentId=component, purpose=f'{title}; static candidate, gameplay pending',
        sourceAuthority=dict(sourceBase=load(W / 'source-base.json'), contentSource=str(ERR), numericSource=str(ER / 'regulation.bin')),
        assetsRoot=str(W), buildTarget='integrated-only', dependencies=[], providers=dict(exports=[], imports=[]), ids=dict(ids=definitions),
        reservationRequest=reservation, changes=changes,
        affinityPlan=load(W / 'native/plan.json'),
        **({'markerDeclarations': b.cfg['markerDeclarations']} if b.cfg.get('markerDeclarations') else {})))
    print('ASSEMBLE', component, len(changes), collections.Counter(c['batch']['kind'] for c in changes), 'IDS', len(definitions), 'REQUESTS', len(reqs), flush=True)
