"""Move typed RTPC modulator dependencies before consumers, preserving all bytes.

Requires the exact bank's bnk2json document. Does not import, remove, or alter
objects/media. Missing external providers must be supplied as --preloaded-bank.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'EldenNR-ComponentReplay'))
from adapters.wwise_bank import parse_bank
from wwise_runtime_graph import modulator_references


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--input', required=True)
    p.add_argument('--decoded', required=True)
    p.add_argument('--output', required=True)
    p.add_argument('--report', required=True)
    p.add_argument('--preloaded-bank', action='append', default=[])
    p.add_argument('--include-event-actions', action='store_true',
                   help='Also order typed Event action references before their consumer Events')
    args = p.parse_args()
    source, target = Path(args.input), Path(args.output)
    if target.exists():
        raise ValueError('Output already exists; do not mutate sealed assets')
    bank = parse_bank(source)
    document = json.loads(Path(args.decoded).read_text('utf-8-sig'))
    nodes = next(s['body']['HIRC']['objects'] for s in document['sections'] if 'HIRC' in s['body'])
    def node_id(node):
        value = node['id']
        if 'Hash' in value:
            return value['Hash']
        result = 2166136261
        for c in value['String'].lower().encode('utf-8'):
            result = ((result * 16777619) & 0xffffffff) ^ c
        return result
    index = {node_id(n): n for n in nodes}
    if list(index) != bank.hirc_order:
        raise ValueError('Decoded document identities/order do not match input bank')
    for i, n in index.items():
        if n['body_type'] != bank.hirc[i].object_type or n['size'] + 5 != len(bank.hirc[i].raw):
            raise ValueError('Decoded document header differs from input bank')
    external = {}
    for path in args.preloaded_bank:
        external.update(parse_bank(Path(path)).hirc)
    dependencies = {}
    for i, n in index.items():
        refs = modulator_references(n)
        for ref in refs:
            provider = bank.hirc.get(ref, external.get(ref))
            if provider is None or provider.object_type not in (19, 20, 22):
                raise ValueError(f'Missing or unsupported modulator {ref} for {i}')
        if args.include_event_actions and 'Event' in n['body']:
            actions = n['body']['Event']['actions']
            for ref in actions:
                provider = bank.hirc.get(ref, external.get(ref))
                if provider is None or provider.object_type != 3:
                    raise ValueError(f'Missing or wrong-type action {ref} for Event {i}')
            refs.update(actions)
        if args.include_event_actions and 'Action' in n['body']:
            action = n['body']['Action']
            if action.get('params') == 'PlayEvent':
                ref = action.get('external_id', 0)
                provider = bank.hirc.get(ref, external.get(ref))
                if action.get('is_bus') or action.get('action_type') != 0x2103 or provider is None or provider.object_type != 4:
                    raise ValueError(f'Missing or wrong-type nested Event {ref} for Action {i}')
                refs.add(ref)
        dependencies[i] = sorted(ref for ref in refs if ref in index)
    # DFS moves only a provider that is still ahead of its earliest consumer.
    # Every unrelated node retains its original relative order.
    ordered, done, visiting = [], set(), set()
    def emit(i):
        if i in done:
            return
        if i in visiting:
            raise ValueError('Cyclic modulator dependencies')
        visiting.add(i)
        for dependency in dependencies[i]:
            emit(dependency)
        visiting.remove(i)
        done.add(i)
        ordered.append(i)
    for i in bank.hirc_order:
        emit(i)
    positions = {i: n for n, i in enumerate(bank.hirc_order)}
    violations = [{'consumer': i, 'dependency': d, 'dependencyType': bank.hirc[d].object_type, 'consumerIndex': positions[i], 'dependencyIndex': positions[d]}
                  for i, refs in dependencies.items() for d in refs if positions[d] > positions[i]]
    output = b''
    for chunk in bank.chunks:
        payload = chunk.payload
        if chunk.tag == b'HIRC':
            payload = struct.pack('<I', len(ordered)) + b''.join(bank.hirc[i].raw for i in ordered)
        output += chunk.tag + struct.pack('<I', len(payload)) + payload
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(output)
    actual = parse_bank(target)
    assert actual.hirc_order == ordered and actual.hirc.keys() == bank.hirc.keys()
    assert all(actual.hirc[i].raw == bank.hirc[i].raw for i in bank.hirc)
    assert [(c.tag, c.payload) for c in actual.chunks if c.tag != b'HIRC'] == [(c.tag, c.payload) for c in bank.chunks if c.tag != b'HIRC']
    report = dict(status='STATIC_PASS_RUNTIME_PENDING', source=str(source), output=str(target),
                  sourceSha256=hashlib.sha256(source.read_bytes()).hexdigest(),
                  outputSha256=hashlib.sha256(output).hexdigest(),
                  originalViolations=violations, nodeCount=len(ordered),
                  allNodeBytesPreserved=True, allNonHircChunksByteExact=True,
                  allMediaBytesAndIdsPreserved=actual.wem == bank.wem,
                  byteLength=len(output), movedDependencies=sorted({v['dependency'] for v in violations}))
    Path(args.report).write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', 'utf-8')
    print(json.dumps(report, ensure_ascii=False))


if __name__ == '__main__':
    main()
