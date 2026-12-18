"""Relocate one private ActorMixer root and all its typed parent consumers.

The new identity must come from a successful public Reserve receipt. Optional
parentId binds a nested ActorMixer's parent child-list reference. Explicit
nodeKind Attenuation relocates a curve and its typed property consumers.
Source encode inverses, complete typed references/readback, exact
unowned bytes, and a full inverse bank guard the retained private-file payload.
"""
from __future__ import annotations
import argparse
import copy
import json
from pathlib import Path
import struct
import subprocess
import sys

TOOL = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL.parent / 'EldenNR-ComponentReplay'))
from build_support import save
from semantic_compose import file_hash, identity, relative
from wwise_state_groups import decode, bank_lib
from wwise_node_delta import index_nodes
from wwise_runtime_graph import body, base_params, node_children, links, inspect_graph, order_nodes


def require(ok, reason):
    if not ok:
        raise ValueError('ACTOR_ROOT_REMAP_' + reason)


def attenuation_properties(node):
    return [p for p in base_params(body(node)[1]).get('node_initial_params', {}).get(
        'prop_initial_values', []) if 'AttenuationID' in p]


def run(config):
    keys = {'schemaVersion', 'project', 'taskId', 'physicalPath', 'input', 'inputSha256',
            'rootId', 'consumerIds', 'allocationReport', 'allocationReportSha256',
            'allocationRequestId', 'runtimeConsumers', 'work'}
    require(keys <= set(config) <= keys | {'parentId', 'nodeKind'}
            and config['schemaVersion'] == 1, 'CONFIG_FIELDS')
    node_kind = config.get('nodeKind', 'ActorMixer')
    parent = config.get('parentId', 0)
    require(node_kind in ('ActorMixer', 'Attenuation') and type(parent) is int
            and 0 <= parent < 2**32 and (node_kind != 'Attenuation' or parent == 0),
            'NODE_KIND_OR_PARENT')
    project, work, source, receipt_path = (Path(config[k]).resolve() for k in
                                          ('project', 'work', 'input', 'allocationReport'))
    physical = relative(config['physicalPath'])
    require(physical.startswith('sd/') and physical.endswith('.bnk'), 'PHYSICAL_BANK')
    require(work.is_relative_to(project / 'work') and not work.exists(), 'FRESH_TASK_WORK_REQUIRED')
    require(file_hash(source) == config['inputSha256'], 'INPUT_PIN_CHANGED')
    require(file_hash(receipt_path) == config['allocationReportSha256'], 'RESERVE_RECEIPT_PIN_CHANGED')
    receipt = json.loads(receipt_path.read_bytes())
    require(receipt.get('status') == 'PASS' and receipt.get('committed') is True
            and receipt.get('taskId') == config['taskId'], 'RESERVE_RECEIPT')
    chosen = [r for r in receipt['results'] if r['requestId'] == config['allocationRequestId']]
    require(len(chosen) == 1 and chosen[0]['status'] == 'ALLOCATED', 'RESERVE_ALLOCATION')
    allocation = chosen[0]['reservation']
    require(allocation['namespace'] == 'WwiseHIRC' and allocation['physicalPath'] == physical
            and allocation['scope'] == physical and allocation.get('privateContainer') is True
            and allocation['identityKind'] == 'CONTAINER_MEMBER'
            and allocation['start'] == allocation['end'], 'RESERVE_SCOPE')
    old, new = config['rootId'], allocation['start']
    consumers = config['consumerIds']
    require(type(old) is int and 0 < old < 2**32 and 0 < new < 2**32 and new != old,
            'ROOT_IDENTITIES')
    require(isinstance(consumers, list) and consumers and len(consumers) == len(set(consumers))
            and all(type(i) is int and i not in (old, new) for i in consumers), 'CONSUMER_IDENTITIES')
    lib = bank_lib(); bank = lib.parse_bank(source)
    require(old in bank.hirc and new not in bank.hirc, 'ROOT_MISSING_OR_NEW_ID_OCCUPIED')
    # All configured reservations, including their consumer contract, are pinned.
    consumer_type = 'TYPED_HIRC_PARENT' if node_kind == 'ActorMixer' else 'TYPED_HIRC_ATTENUATION'
    require({c['nodeId'] for c in allocation['consumers'] if c['type'] == consumer_type}
            == set(consumers), 'RESERVE_CONSUMERS')
    require({c['nodeId'] for c in allocation['consumers'] if c['type'] == 'TYPED_HIRC_CHILD'}
            == ({parent} if parent else set()), 'RESERVE_PARENT_CHILD')
    work.mkdir(parents=True)
    before = index_nodes(decode(project, source, work / 'decode'))
    require(set(before) == set(bank.hirc), 'TYPED_NATIVE_IDENTITIES')
    kind, value = body(before[old])
    require(kind == node_kind, 'NODE_KIND_DIFFER')
    actual = {i for i, n in before.items() if base_params(body(n)[1]).get('direct_parent_id') == old}
    other_links = {i for i, n in before.items() if old in links(n)}
    attenuation_links = {i for i, n in before.items() if any(p['AttenuationID'] == old for p in attenuation_properties(n))}
    if node_kind == 'ActorMixer':
        require(base_params(value).get('direct_parent_id', 0) == parent, 'ACTOR_PARENT_DIFFER')
        require(node_children(value)['items'] == consumers and node_children(value)['count'] == len(consumers),
                'ROOT_CHILDREN_DIFFER')
        require(actual == set(consumers) and other_links == ({parent} if parent else set())
                and not attenuation_links, 'UNDECLARED_OR_UNSUPPORTED_TYPED_REFERENCE')
        if parent:
            require(parent in before and parent not in (old, new) and parent not in consumers
                    and body(before[parent])[0] == 'ActorMixer', 'INVALID_PARENT')
            children = node_children(body(before[parent])[1])
            require(children['count'] == len(children['items']) and children['items'].count(old) == 1,
                    'PARENT_CHILD_REFERENCE')
    else:
        require(not actual and not other_links and attenuation_links == set(consumers)
                and not links(before[old]), 'UNDECLARED_OR_UNSUPPORTED_ATTENUATION_REFERENCE')
        require(all(sum(p['AttenuationID'] == old for p in attenuation_properties(before[i])) == 1
                    for i in consumers), 'DUPLICATE_ATTENUATION_PROPERTY')
    require(all(new not in links(n) and base_params(body(n)[1]).get('direct_parent_id') != new
                and all(p['AttenuationID'] != new for p in attenuation_properties(n))
                for n in before.values()), 'NEW_ID_ALREADY_REFERENCED')
    desired = copy.deepcopy(before)
    root = desired.pop(old); root['id']['Hash'] = new; desired[new] = root
    for i in consumers:
        if node_kind == 'ActorMixer':
            base_params(body(desired[i])[1])['direct_parent_id'] = new
        else:
            for p in attenuation_properties(desired[i]):
                if p['AttenuationID'] == old: p['AttenuationID'] = new
    if parent:
        children = node_children(body(desired[parent])[1])
        children['items'] = [new if i == old else i for i in children['items']]
    changed_ids = [old] + consumers + ([parent] if parent else [])
    events = [i for i, n in before.items() if body(n)[0] == 'Event']
    graphs = [inspect_graph(nodes, events, config['runtimeConsumers']) for nodes in (before, desired)]
    require(all(not g['errors'] for g in graphs), 'ACTUAL_RUNTIME_GRAPH_' + str([g['errors'] for g in graphs]))
    payload = work / 'payload'; payload.mkdir()
    codec = project / 'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    def encoded(node, stem):
        document, binary = payload / (stem + '.json'), payload / (stem + '.hirc')
        save(document, node)
        result = subprocess.run([str(codec), 'encode-node', str(document), str(binary)],
                                capture_output=True, timeout=60)
        require(result.returncode == 0, 'SCOPED_CODEC_' + result.stderr.decode(errors='replace'))
        _, parsed = lib.parse_hirc(struct.pack('<I', 1) + binary.read_bytes())
        require(set(parsed) == {node['id']['Hash']}, 'ENCODED_IDENTITY')
        return next(iter(parsed.values()))
    replacements = dict(bank.hirc); replacements.pop(old)
    for i in changed_ids:
        inverse_node = encoded(before[i], str(i) + '-before')
        require(inverse_node.raw == bank.hirc[i].raw, 'SOURCE_ENCODE_INVERSE')
        destination = new if i == old else i
        replacements[destination] = encoded(desired[destination], str(destination) + '-after')
    order = [new if i == old else i for i in bank.hirc_order]
    require(order == order_nodes(order, graphs[1]['dependencies']), 'RUNTIME_ORDER')
    didx = next(c.payload for c in bank.chunks if c.tag == b'DIDX')
    data = lib.serialize_bank(bank, lib.build_hirc_payload(order, replacements), didx, bank.data_payload)
    output = work / 'private-bank-readback.bnk'; output.write_bytes(data)
    written = lib.parse_bank(output)
    fresh = index_nodes(decode(project, output, work / 'readback'))
    require(fresh == desired, 'WHOLE_BANK_TYPED_READBACK')
    require(not any(old in links(n) or base_params(body(n)[1]).get('direct_parent_id') == old
                    or any(p['AttenuationID'] == old for p in attenuation_properties(n))
                    for n in fresh.values()) and old not in fresh, 'OLD_ID_REFERENCE_REMAINS')
    require(written.hirc_order == order and written.didx_order == bank.didx_order
            and written.wem == bank.wem, 'ORDER_OR_WAVEFORM_CHANGED')
    require([(c.tag, c.payload) for c in written.chunks if c.tag != b'HIRC'] ==
            [(c.tag, c.payload) for c in bank.chunks if c.tag != b'HIRC'], 'NON_HIRC_CHUNKS_CHANGED')
    require(all(written.hirc[i].raw == n.raw for i, n in bank.hirc.items() if i not in changed_ids),
            'UNOWNED_HIRC_CHANGED')
    inverse = dict(written.hirc); inverse.pop(new)
    inverse.update({i: bank.hirc[i] for i in changed_ids})
    restored = lib.serialize_bank(written, lib.build_hirc_payload(bank.hirc_order, inverse), didx,
                                 written.data_payload)
    require(restored == source.read_bytes() and file_hash(source) == config['inputSha256'],
            'FULL_INVERSE_OR_SOURCE_CHANGED')
    changed = [{'beforeId': i, 'afterId': new if i == old else i,
                'beforeContentSha256': lib.sha256(bank.hirc[i].raw),
                'afterContentSha256': lib.sha256(written.hirc[new if i == old else i].raw),
                'beforeSemanticIdentity': identity(before[i]),
                'afterSemanticIdentity': identity(fresh[new if i == old else i])}
               for i in changed_ids]
    proof = {'schema': 'EldenNR.WwisePrivateActorRootRemap.v1', 'status': 'PASS',
             'input': str(source), 'inputSha256': config['inputSha256'], 'output': str(output),
             'outputSha256': file_hash(output), 'physicalPath': physical,
             'oldRootId': old, 'newRootId': new, 'consumerIds': consumers,
             'nodeKind': node_kind, 'parentId': parent,
             'reserveRequestIdentity': allocation['requestIdentity'], 'changes': changed,
             'fullTypedReadback': True, 'completeTypedReferencesRemapped': True,
             'sourceNodeEncodeInverse': True, 'fullInverseBytesExact': True,
             'unmodifiedHircByteExact': len(bank.hirc) - len(changed_ids),
             'allMediaAndNonHircChunksExact': True, 'orderSlotExact': True,
             'graphErrors': [], 'runtimeConsumers': config['runtimeConsumers'], 'gameplayVerified': False}
    save(work / 'proof.json', proof)
    return proof


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', required=True)
    args = parser.parse_args()
    result = run(json.loads(Path(args.config).read_bytes()))
    print(json.dumps({k: result[k] for k in ('status', 'oldRootId', 'newRootId',
                                           'consumerIds', 'unmodifiedHircByteExact', 'outputSha256')}))
