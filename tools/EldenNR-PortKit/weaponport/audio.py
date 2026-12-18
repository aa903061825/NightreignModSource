"""audio: Play_/Stop_ events the batch's TAE (sound events) and FXRs need but the base cs_main/cs_smain lack are
copied from the vanilla ER banks with their typed HIRC closure; nodes and media get private IDs from Reserve and
new media ship as streamed WEMs. Writes audio/{roots,configs,batch,files,summary,event-reservations}.json.
Lifted from melee-a  audio.py.
"""
from __future__ import annotations

import collections
import hashlib
import json
import re
import shutil
import struct
import sys
from pathlib import Path

from core import P, load, save, sha
from plan import reservations
from core import ERR
from sources import dictionary, original, source_file

CODEC = P / 'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
PRIVATE_CLOSURE = P / 'tools/WwiseEventPort/Invoke-WwiseTypedPrivateClosure.py'
# The private closure's native actor-mixer root may differ from NR's only in 3D spatialization (melee-a  root
# 855533467: ER PositionAndOrientation, NR PositionOnly); every other root difference still stops the build.
SPATIAL = ['body', 'ActorMixer', 'node_base_params', 'positioning_params', 'three_dimensional_spatialization_mode']


def root_differences(source, target):
    def get(row):
        for k in SPATIAL:
            row = row.get(k) if isinstance(row, dict) else None
        return row
    a, b = get(source), get(target)
    return [dict(path=SPATIAL, source=a, target=b)] if a and b and a != b else []


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def bank(path):
    raw = Path(path).read_bytes()
    pos, chunks = 0, {}
    while pos < len(raw):
        tag, n = raw[pos:pos + 4], struct.unpack_from('<I', raw, pos + 4)[0]
        chunks[tag] = raw[pos + 8:pos + 8 + n]
        pos += n + 8
    data, pos, nodes = chunks[b'HIRC'], 4, {}
    for _ in range(struct.unpack_from('<I', data, 0)[0]):
        n, i = struct.unpack_from('<I', data, pos + 1)[0], struct.unpack_from('<I', data, pos + 5)[0]
        nodes[i] = data[pos:pos + 5 + n]
        pos += n + 5
    media = {}
    for pos in range(0, len(chunks.get(b'DIDX', b'')), 12):
        i, offset, n = struct.unpack_from('<III', chunks[b'DIDX'], pos)
        media[i] = chunks[b'DATA'][offset:offset + n]
    return nodes, media


def fnv(name):
    h = 2166136261
    for c in name.lower().encode():
        h = ((h * 16777619) & 0xffffffff) ^ c
    return h


def attenuations(x):
    if isinstance(x, dict):
        for k, v in x.items():
            if k == 'AttenuationID' and v:
                yield v
            yield from attenuations(v)
    elif isinstance(x, list):
        for v in x:
            yield from attenuations(v)


def audio(b):
    sys.path.insert(0, str(P / 'tools/EldenNR-ComponentReplay'))
    import wwise_runtime_graph as wr
    A = b.work / 'audio'
    A.mkdir(exist_ok=True)

    def typed(path, label):
        report = A / (label + '.json')
        if not report.exists():
            b.run([CODEC, 'dump-runtime', path, report], 'audio/dump-' + label)
        return {r['id']['Hash']: r for s in load(report)['sections'] if 'HIRC' in s['body'] for r in s['body']['HIRC']['objects']}

    base = b.effective('sd/cs_main.bnk')
    bn, bm = bank(base)
    sn, _ = bank(b.effective('sd/cs_smain.bnk'))
    present = {i for i, r in {**bn, **sn}.items() if r[0] == 4}
    soundids = {i for typ, i in load(b.work / 'extra-refs.json')['sounds'] if typ == 5} | set(load(b.work / 'fxr/sounds.json'))
    roots = []
    # batch.json stopEvents {sound: stop sound}: a Play that starts another sound's loop and stops it itself declares
    # that sound's Stop (ER Play_s000300942 runs Play_/Stop_s000300941; its own Stop ends only the burst container and
    # fails CONSUMER_STOP_DOES_NOT_TARGET_PLAYBACK, hefty pots )
    stops = {int(k): int(v) for k, v in b.cfg.get('stopEvents', {}).items()}
    for sound in sorted(soundids):
        name = f'Play_s{sound:09d}'
        i = fnv(name)
        roots.append(dict(soundId=sound, event=name, id=i, stopId=fnv(f'Stop_s{stops.get(sound, sound):09d}'), available=i in present))
    save(A / 'roots.json', roots)
    # batch.json absentSounds [{id, reason}]: a sound no source bank holds, so the source plays nothing either (ERTE
    # FXR 671012/671013 name sounds of their own number that neither ERTE nor ER ships, Friede scythe )
    absent = {int(x['id']) for x in b.cfg.get('absentSounds', [])}
    missing = [r for r in roots if not r['available'] and r['soundId'] not in absent]
    if not missing:
        save(A / 'batch.json', dict(objects=[], wems=[], metadata=[], layout=dict(sortMediaIndex=True, orderBefore=[])))
        save(A / 'files.json', [])
        save(A / 'event-reservations.json', dict(requests=[], plannedOwners=[]))
        print('AUDIO none missing of', len(roots), flush=True)
        return
    paths = sorted(p for p in dictionary() if re.search(r'(?:^|/)cs_s?main[^/]*\.bnk$', p))
    if b.cfg.get('sourceRoot'):
        paths = list(dict.fromkeys(['/sd/enus/cs_main.bnk', '/sd/cs_smain.bnk'] + paths))
    sources = [dict(name=p, path=str(f), sha256=sha(f)) for p in paths
               for f in [source_file(p.lstrip('/')) if b.cfg.get('sourceRoot') else original('er', p)] if f]
    sources += [dict(name=x['name'], path=x['path'], sha256=sha(x['path'])) for x in b.cfg.get('audioSourceBanks', [])]
    sources.sort(key=lambda s: (0 if b.cfg.get('sourceRoot') and str(ERR).lower() in s['path'].lower() else 1, 'enus' not in s['name'].lower(), s['name']))
    save(A / 'sources.json', sources)
    target_index = typed(base, 'target-runtime')
    plans, unresolved = [], {r['id']: r for r in missing}
    for n, src in enumerate(sources):
        raw, _ = bank(src['path'])
        found = [r for i, r in unresolved.items() if i in raw and raw[i][0] == 4]
        if not found:
            continue
        index = typed(src['path'], 'source-runtime-' + src['sha256'][:12])
        events = []
        for r in found:
            events.append(r['id'])
            for extra_ev in (r['stopId'],
                             fnv(f"Play_s{stops[r['soundId']]:09d}") if r['soundId'] in stops else None):
                if extra_ev and extra_ev in index and extra_ev not in present and extra_ev not in events:
                    events.append(extra_ev)
            unresolved.pop(r['id'])

        def closure(event_ids, index=index):
            todo, selected = list(event_ids), set()
            while todo:
                i = todo.pop()
                if i in selected:
                    continue
                if i not in index:
                    raise SystemExit('源 HIRC 缺 ' + str(i))
                selected.add(i)
                kind, body = next(iter(index[i]['body'].items()))
                if kind == 'Event':
                    todo += body['actions']
                elif kind == 'Action':
                    if body['params'] == 'PlayEvent' or isinstance(body['params'], dict) and set(body['params']) <= {'Play', 'Stop', 'StopE', 'StopEO', 'PlayEvent'}:
                        todo.append(body['external_id'])
                    else:
                        raise SystemExit('不支持的源 Action ' + str((i, body['params'])))
                elif kind in ('RandomSequenceContainer', 'LayerContainer', 'SwitchContainer'):
                    todo += body['children']['items']
                elif kind != 'Sound':
                    raise SystemExit('不支持的源节点 ' + str((i, kind)))
            parents, tops = set(), set()
            for i in selected:
                pid = next(iter(index[i]['body'].values())).get('node_base_params', {}).get('direct_parent_id', 0)
                while pid:
                    if pid not in index:
                        raise SystemExit('源 actor 父节点缺 ' + str(pid))
                    parents.add(pid)
                    np = next(iter(index[pid]['body'].values())).get('node_base_params', {}).get('direct_parent_id', 0)
                    if not np:
                        tops.add(pid)
                    pid = np
            return selected, parents - selected, tops

        groups = collections.defaultdict(list)
        for ev in events:
            _, _, tops = closure([ev])
            assert len(tops) == 1, (ev, tops)
            groups[next(iter(tops))].append(ev)
        for root, evs in groups.items():
            selected, parents, _ = closure(evs)
            plans.append(dict(source=src, index=index, root=root, events=evs, selected=selected, parents=parents,
                              sourceConsumers=[r for r in found if r['id'] in evs]))
    if unresolved:
        save(A / 'unresolved.json', list(unresolved.values()))
        raise SystemExit('ER 原版声音库里没有这些事件（可能在 sd_dlc02）：' + str([(r['soundId'], r['id']) for r in unresolved.values()]))
    res = reservations(b)
    nodecursor, mediacursor = res['private-audio-WwiseHIRC']['start'], res['private-audio-WEM']['start']
    current, consumers, event_requests, configs, alltyped = base, [], [], [], dict(target_index)
    for n, plan in enumerate(plans):
        source, index, root = Path(plan['source']['path']), plan['index'], plan['root']
        ids = plan['selected'] | (plan['parents'] - {root})
        mapping = {}
        for i in sorted(ids):
            if i in plan['events']:
                mapping[str(i)] = i
                event_requests.append(dict(requestId='audio-event-' + str(i), type='WwiseHIRC', id=i, action='reserve', physicalPath='sd/cs_main.bnk'))
            else:
                mapping[str(i)] = nodecursor
                nodecursor += 1
        # procedural WwiseSilence sounds carry a source_id but no media; the closure tool wants the map to cover exactly
        # the media it copies (hefty pots 「Media map must exactly cover selected sounds」)
        media = sorted({body['bank_source_data']['media_information']['source_id'] for i in ids for k, body in index[i]['body'].items()
                        if k == 'Sound' and body['bank_source_data'].get('plugin') != 'WwiseSilence'})
        mediamap = {str(i): mediacursor + j for j, i in enumerate(media)}
        mediacursor += len(media)
        atten, private = {}, {}
        for i in sorted(set(v for ident in ids | {root} for v in attenuations(index[ident]['body']))):
            if i in target_index and index[i]['body'] == target_index[i]['body']:
                atten[str(i)] = i
            else:
                private[str(i)] = nodecursor
                nodecursor += 1
        cs = [dict(playEventId=r['id'], stopEventId=r['stopId'] if r['stopId'] in plan['events'] or r['stopId'] in present else None)
              for r in plan['sourceConsumers']]
        # Any private sub-Event triggered via PlayEvent by a consumer inherits its stopEventId so loop lifecycle checks cover it
        for r, c in zip(plan['sourceConsumers'], list(cs)):
            if not c['stopEventId'] or r['id'] not in index:
                continue
            for act_id in index[r['id']]['body'].get('Event', {}).get('actions', []):
                ab = index.get(act_id, {}).get('body', {}).get('Action', {})
                if ab.get('params') == 'PlayEvent' and str(ab.get('external_id')) in mapping:
                    sub_id = mapping[str(ab['external_id'])]
                    if sub_id not in (c['playEventId'], c['stopEventId']):
                        cs.append(dict(playEventId=sub_id, stopEventId=c['stopEventId']))
        consumers += cs
        cfg = dict(source=str(source), sourceSha256=sha(source), target=str(current), targetSha256=sha(current), codec=str(CODEC),
                   work=str(A / f'private-{n}-work'), nodeMap=mapping, mediaMap=mediamap, sourceEventIds=plan['events'],
                   sourcePrivateAncestorIds=sorted(plan['parents'] - {root}), nativeRootId=root, preserveEventIds=plan['events'],
                   attenuationMap=atten, privateAttenuationMap=private,
                   allowedSwitchNodeIds=[i for i in ids if 'SwitchContainer' in index[i]['body']],
                   allowedSilenceNodeIds=[i for i in ids if index[i]['body'].get('Sound', {}).get('bank_source_data', {}).get('plugin') == 'WwiseSilence'],
                   allowedNativeRootDifferences=root_differences(index[root], target_index.get(root, {})), consumers=cs)
        cfgpath, out = A / f'private-{n}.json', A / f'private-{n}.bnk'
        if out.exists() and load(cfgpath) != json.loads(json.dumps(cfg)):
            out.unlink()
        save(cfgpath, cfg)
        if not out.exists():
            # the tool only writes a new report and work dir; a changed config's stale ones go too (melee-a  merge)
            (A / f'private-{n}-readback.json').unlink(missing_ok=True)
            shutil.rmtree(A / f'private-{n}-work', ignore_errors=True)
            b.run(['py', '-3', '-X', 'utf8', PRIVATE_CLOSURE, '--config', cfgpath, '--output', out, '--report', A / f'private-{n}-readback.json'], f'audio/private-{n}')
        current = out
        configs.append(cfg)
    if nodecursor > res['private-audio-WwiseHIRC']['end'] or mediacursor > res['private-audio-WEM']['end'] + 1:
        raise SystemExit('声音私有 ID 超出 Reserve 范围')
    save(A / 'configs.json', configs)
    save(A / 'event-reservations.json', dict(requests=event_requests, plannedOwners=[]))
    en, em = bank(current)
    payload = A / 'payload'
    payload.mkdir(exist_ok=True)
    objects, files, newmedia = [], [], set(em) - set(bm)
    for i, raw in en.items():
        if bn.get(i) == raw:
            continue
        path = payload / f'{i}.node'
        if not path.exists() or path.read_bytes() != raw:
            # decode/stream caches are per node ID; after a merge the ID holds another node (melee-a a stale
            # decode made a Sound the parent of a container, "Cyclic Wwise load-order constraints" in Build)
            for f in payload.glob(f'{i}-*'):
                f.unlink()
        path.write_bytes(raw)
        decoded = payload / f'{i}-embedded.json'
        if not decoded.exists():
            b.run([CODEC, 'decode-node', path, decoded], f'audio/decode-{i}')
        row = load(decoded)
        if 'Sound' in row['body']:
            sound = row['body']['Sound']['bank_source_data']
            if sound['media_information']['source_id'] in newmedia:
                assert sound['source_type'] == 'Embedded'
                sound['source_type'] = 'Streaming'
                sound['media_information']['in_memory_media_size'] = 0
                inp, path, back = payload / f'{i}-stream.json', payload / f'{i}-stream.node', payload / f'{i}-stream-readback.json'
                save(inp, row)
                if not path.exists():
                    b.run([CODEC, 'encode-node', inp, path], f'audio/stream-{i}')
                if not back.exists():
                    b.run([CODEC, 'decode-node', path, back], f'audio/stream-readback-{i}')
                assert load(back)['body'] == row['body']
                en[i] = path.read_bytes()
        alltyped[i] = row
        objects.append(dict(id=i, before=digest(bn[i]) if i in bn else None, after=sha(path), payload=str(path)))
    for i in sorted(newmedia):
        path = payload / f'{i}.wem'
        path.write_bytes(em[i])
        files.append(dict(path=str(path), relative=f'sd/wem/{str(i)[:2]}/{i}.wem', sha256=sha(path)))
    graph = wr.inspect_graph(alltyped, {o['id'] for o in objects}, consumers)
    save(A / 'graph.json', json.loads(json.dumps(graph, default=lambda x: sorted(x) if isinstance(x, set) else str(x))))
    edges = []
    for edge in graph.get('dependencies', []):
        dep, con = edge[:2] if isinstance(edge, (list, tuple)) else (edge['dependencyId'], edge['consumerId'])
        if dep in en and con in en and dep != con:
            edges.append(dict(dependencyId=dep, consumerId=con, dependencyType=en[dep][0], consumerType=en[con][0],
                              dependencySha256=digest(en[dep]), consumerSha256=digest(en[con])))
    save(A / 'batch.json', dict(objects=objects, wems=[], metadata=[], layout=dict(sortMediaIndex=True, orderBefore=edges), runtimeConsumers=consumers))
    save(A / 'files.json', files)
    save(A / 'summary.json', dict(objects=len(objects), streamingMedia=len(files), residentAddedBytes=0, roots=roots, consumers=consumers))
    print('AUDIO objects', len(objects), 'streams', len(files), 'graph errors', graph.get('errors'), flush=True)
