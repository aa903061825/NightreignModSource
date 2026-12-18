"""Typed STMG group edits and scoped HIRC -> initialization-state validation."""
from __future__ import annotations

import copy
import json
from pathlib import Path
import shutil
import struct
import subprocess


def bank_lib():
    from text_audio_batch import load_module
    return load_module('eldennr_stmg_bank', Path(__file__).parent / 'adapters/wwise_bank.py')


def decode(project, bank, work):
    from semantic_compose import file_hash, identity, read_json
    from build_support import save
    bank, work = Path(bank), Path(work)
    codec = Path(project) / 'tools/WwiseEventPort/bin/bnk2json.exe'
    scoped = not codec.is_file()
    if scoped:
        codec = Path(project) / 'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
    key = identity({'bank': file_hash(bank), 'codec': file_hash(codec)})
    folder = work / ('decoded-' + key)
    document = folder / 'bank/soundbank.json'
    receipt = folder / 'decode-receipt.json'
    if document.is_file() and receipt.is_file():
        proof = read_json(receipt)
        if proof.get('key') == key and proof.get('documentHash') == file_hash(document):
            return read_json(document)
    folder.mkdir(parents=True, exist_ok=True)
    source = folder / 'bank.bnk'
    shutil.copyfile(bank, source)
    if scoped:
        document.parent.mkdir(parents=True, exist_ok=True)
    command = [str(codec), 'dump-runtime', str(source), str(document)] if scoped else [str(codec), str(source)]
    run = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
    (folder / 'decode.log').write_text(run.stdout + run.stderr, encoding='utf-8')
    if run.returncode or not document.is_file():
        raise ValueError('Wwise typed decode failed: ' + str(folder / 'decode.log'))
    if file_hash(bank) != file_hash(source):
        raise ValueError('Wwise input changed during decoding')
    save(receipt, {'key': key, 'documentHash': file_hash(document)})
    return read_json(document)


def stmg(document):
    values = [s['body']['STMG'] for s in document['sections'] if 'STMG' in s.get('body', {})]
    if len(values) != 1:
        raise ValueError('Expected exactly one typed STMG section')
    value = values[0]
    groups = value['state_groups']
    if value['state_group_count'] != len(groups) or len({g['id'] for g in groups}) != len(groups):
        raise ValueError('Invalid or duplicate STMG state group identities')
    for group in groups:
        validate_group(group, group['id'])
    return value


def validate_group(value, group_id):
    if value is None:
        return
    if not isinstance(value, dict) or set(value) != {'id', 'default_transition_time', 'transition_count', 'transitions'}:
        raise ValueError('State groups require an exact typed definition')
    if value['id'] != group_id or type(group_id) is not int or not 0 <= group_id <= 0xffffffff:
        raise ValueError('State group ID differs from its owner')
    if value['transition_count'] != len(value['transitions']):
        raise ValueError('State group transition count differs')
    numbers = [value['default_transition_time'], value['transition_count']]
    for item in value['transitions']:
        if set(item) != {'from_state', 'to_state', 'transition_time'}:
            raise ValueError('Unknown state transition fields')
        numbers.extend(item.values())
    if any(type(v) is not int or not 0 <= v <= 0xffffffff for v in numbers):
        raise ValueError('Invalid unsigned state group field')


def apply_groups(document, tasks):
    from semantic_compose import component_path, read_json
    result = copy.deepcopy(document)
    section = stmg(result)
    applied = reused = 0
    conflicts = []
    for task in tasks:
        spec = task['spec']
        gid = spec['stateGroupId']
        if spec.get('section') != 'STMG' or spec.get('preserveAllOtherStateGroupsFieldsAndChunks') is not True:
            raise ValueError('STMG edits must declare preservation of all unrelated content')
        before, after = spec['before'], spec['after']
        validate_group(before, gid)
        validate_group(after, gid)
        operation = spec['operation']
        if operation not in ('ADD', 'UPSERT', 'PATCH', 'REMOVE'):
            raise ValueError('Unsupported STMG group operation: ' + str(operation))
        if operation == 'ADD' and (before is not None or after is None):
            raise ValueError('STMG ADD must be absent -> definition')
        if operation == 'PATCH' and (before is None or after is None):
            raise ValueError('STMG PATCH requires before and after definitions')
        if operation == 'REMOVE' and (before is None or after is not None):
            raise ValueError('STMG REMOVE requires definition -> absent')
        if operation == 'UPSERT' and after is None:
            raise ValueError('STMG UPSERT requires an after definition')
        if spec.get('payload'):
            payload = read_json(component_path(Path(task['componentRoot']), spec['payload']))
            if payload != after:
                raise ValueError('STMG payload differs from declared after definition')
        current = next((g for g in section['state_groups'] if g['id'] == gid), None)
        if current == after:
            reused += 1
        elif current != before:
            conflicts.append({'componentId': task['componentId'], 'operationRefs': task['operationRefs'],
                'unit': ['STMG', 'state_group', gid], 'reason': 'STATE_GROUP_CONFLICT', 'before': before, 'current': current, 'after': after})
        else:
            if current is not None:
                index = section['state_groups'].index(current)
                if after is None:
                    section['state_groups'].pop(index)
                else:
                    section['state_groups'][index] = copy.deepcopy(after)
            else:
                section['state_groups'].append(copy.deepcopy(after))
            applied += 1
    section['state_group_count'] = len(section['state_groups'])
    return result, applied, reused, conflicts


def state_group_batch(project, group, target, output, inspect_only=False):
    from semantic_compose import file_hash
    project, target, output = map(Path, (project, target, output))
    work = output.parent / 'state-groups'
    before_hash = file_hash(target)
    original = decode(project, target, work)
    desired, applied, reused, conflicts = apply_groups(original, group['tasks'])
    if conflicts:
        return {'status': 'CONFLICT', 'applied': 0, 'reused': reused, 'writes': 0, 'conflicts': conflicts}
    if applied and not inspect_only:
        import uuid
        folder = work / ('encode-' + uuid.uuid4().hex)
        folder.mkdir(parents=True)
        codec = project / 'tools/WwiseEventPort/bin/bnk2json.exe'
        encoding_document = desired
        if codec.is_file():
            command = [str(codec), str(folder)]
        else:
            # dump-runtime also includes HIRC. The scoped encoder accepts only
            # the unique validated STMG section; retain desired for full readback.
            stmg(desired)
            encoding_document = {'sections': [section for section in desired['sections']
                                              if 'STMG' in section.get('body', {})]}
            codec = project / 'tools/WwiseEventPort/bin/eldennr-wwise-scoped.exe'
            command = [str(codec), 'encode-stmg', str(folder / 'soundbank.json'), str(folder) + '.created.bnk']
        (folder / 'soundbank.json').write_text(json.dumps(encoding_document), encoding='utf-8')
        run = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', errors='replace')
        if run.returncode:
            raise ValueError('STMG encoding failed: ' + run.stderr)
        lib = bank_lib()
        encoded = lib.parse_bank(Path(str(folder) + '.created.bnk'))
        bank = lib.parse_bank(target)
        chunks = [c.payload for c in encoded.chunks if c.tag == b'STMG']
        if len(chunks) != 1:
            raise ValueError('Encoded STMG section is missing or ambiguous')
        # Use only the typed STMG section. The converter may normalize other chunks.
        raw = b''.join(c.tag + struct.pack('<I', len(chunks[0] if c.tag == b'STMG' else c.payload))
                       + (chunks[0] if c.tag == b'STMG' else c.payload) for c in bank.chunks)
        output.write_bytes(raw)
        check = lib.parse_bank(output)
        if [(c.tag, c.payload) for c in check.chunks if c.tag != b'STMG'] != [(c.tag, c.payload) for c in bank.chunks if c.tag != b'STMG']:
            raise ValueError('Unrelated audio chunks changed')
        if stmg(decode(project, output, work / 'readback')) != stmg(desired):
            raise ValueError('STMG complete typed readback differs')
    if file_hash(target) != before_hash:
        raise ValueError('State group input changed during execution')
    return {'status': 'CHECKED' if inspect_only else ('APPLIED' if applied else 'ALREADY_PRESENT'),
            'applied': applied, 'reused': reused, 'writes': int(bool(applied) and not inspect_only),
            'readback': 'EXACT_STMG_AND_UNRELATED_CHUNKS' if applied and not inspect_only else None}


def state_references(value):
    """Read typed field names, never scan raw integers for possible references."""
    if isinstance(value, dict):
        for key, child in value.items():
            if key == 'state_group_id':
                if type(child) is not int:
                    raise ValueError('Unsupported typed state_group_id representation')
                if child:
                    yield child
            else:
                yield from state_references(child)
    elif isinstance(value, list):
        for child in value:
            yield from state_references(child)
