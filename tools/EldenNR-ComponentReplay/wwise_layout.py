"""Explicit lossless bank-layout policies for WWISE_OBJECTS composition."""
from pathlib import Path
import contextlib, io, struct, tempfile


def apply_layout(project, group, target, output, bank, lib, inspect_only, union_after=None):
    # union_after: {(object id, the row's own after hash): hash of the proven stale-base parent union}
    from text_audio_batch import load_module
    union_after = union_after or {}
    original = lib.parse_bank(Path(target))
    policies = [t['spec']['layout'] for t in group['tasks'] if t['spec'].get('layout')]
    listed = set(bank.hirc_order)  # list membership was quadratic (14 s for cs_main's 65k objects)
    order = [i for i in bank.hirc_order if i in bank.hirc] + [i for i in bank.hirc if i not in listed]
    edges = []
    for policy in policies:
        if set(policy) - {'sortMediaIndex', 'alignEmbeddedMedia', 'compactIdenticalMedia', 'orderBefore'}:
            raise ValueError('Unknown Wwise layout policy')
        for edge in policy.get('orderBefore', []):
            dep, consumer = edge['dependencyId'], edge['consumerId']
            for id_, prefix in ((dep, 'dependency'), (consumer, 'consumer')):
                node = bank.hirc.get(id_)
                wanted = union_after.get((id_, edge[prefix+'Sha256']), edge[prefix+'Sha256'])
                if node is None or node.object_type != edge[prefix+'Type'] or lib.sha256(node.raw) != wanted:
                    raise ValueError(f'Owned Wwise dependency changed: {id_}; STOP_NARROW_SCOPE')
            edges.append((dep, consumer))
    # Move prerequisites only. Preserve unrelated relative order, reject cycles.
    outgoing = {i: [] for i in order}
    for dep, consumer in edges:
        outgoing[consumer].append(dep)
    done, visiting, result = set(), set(), []
    def emit(i):
        if i in done: return
        if i in visiting: raise ValueError('Cyclic Wwise load-order constraints')
        visiting.add(i)
        for dep in outgoing[i]: emit(dep)
        visiting.remove(i); done.add(i); result.append(i)
    for i in order: emit(i)
    if bank.wem == original.wem:
        didx = next(c.payload for c in original.chunks if c.tag == b'DIDX')
        data = original.data_payload
    else:
        retained = {i: v for i, v in original.wem.items() if bank.wem.get(i) == v}
        retained_order = [i for i in original.didx_order if i in retained]
        worder = [i for i in original.didx_order if i in bank.wem] + [i for i in bank.wem if i not in original.wem]
        didx, data = lib.build_didx_and_data(worder, bank.wem, original.data_payload, retained_order, retained)
    if any(p.get('sortMediaIndex') for p in policies):
        didx = b''.join(struct.pack('<III', *e) for e in sorted(struct.iter_unpack('<III', didx)))
    raw = lib.serialize_bank(bank, lib.build_hirc_payload(result, bank.hirc), didx, data)
    tools = Path(project)/'tools/WwiseEventPort'
    with tempfile.TemporaryDirectory(prefix='wwise-layout-', dir=output.parent) as temp:
        folder = Path(temp); stage = folder/'objects.bnk'; stage.write_bytes(raw)
        with contextlib.redirect_stdout(io.StringIO()):
            if any(p.get('alignEmbeddedMedia') for p in policies):
                adapter = load_module('wwise_layout_alignment', tools/'Normalize-WwiseBankAlignment.py')
                dest = folder/'aligned.bnk'; adapter.run(stage, dest, folder/'alignment.json'); stage = dest
            if any(p.get('compactIdenticalMedia') for p in policies):
                adapter = load_module('wwise_layout_compaction', tools/'Compact-WwiseEmbeddedMedia.py')
                dest = folder/'compact.bnk'; adapter.run(stage, dest, folder/'compaction.json'); stage = dest
        after = lib.parse_bank(stage)
        if after.wem != bank.wem or after.hirc != bank.hirc or after.hirc_order != result:
            raise ValueError('Layout operation altered node or media content')
        if [(c.tag,c.payload) for c in after.chunks if c.tag not in (b'BKHD',b'HIRC',b'DIDX',b'DATA')] != [(c.tag,c.payload) for c in bank.chunks if c.tag not in (b'BKHD',b'HIRC',b'DIDX',b'DATA')]:
            raise ValueError('Layout operation changed unrelated bank metadata')
        raw = stage.read_bytes()
    changed = raw != Path(target).read_bytes()
    if changed and not inspect_only: output.write_bytes(raw)
    return dict(status='CHECKED' if inspect_only else ('APPLIED' if changed else 'ALREADY_PRESENT'),
                applied=int(changed),reused=int(not changed),writes=int(changed and not inspect_only),
                layoutVerified=True,allAssembledNodeAndMediaBytesPreserved=True,
                orderBefore=edges,outputSha256=lib.sha256(raw))
