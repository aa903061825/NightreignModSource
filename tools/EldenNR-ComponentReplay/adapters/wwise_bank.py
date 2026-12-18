from __future__ import annotations

import argparse
import collections
import dataclasses
import hashlib
import json
import pathlib
import shutil
import struct
import sys
from typing import Iterable


@dataclasses.dataclass
class Chunk:
    tag: bytes
    payload: bytes


@dataclasses.dataclass
class HircObject:
    object_type: int
    object_id: int
    raw: bytes
    content: bytes


@dataclasses.dataclass
class Bank:
    path: pathlib.Path
    chunks: list[Chunk]
    hirc_order: list[int]
    hirc: dict[int, HircObject]
    didx_order: list[int]
    wem: dict[int, bytes]
    data_payload: bytes


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def parse_chunks(data: bytes) -> list[Chunk]:
    chunks: list[Chunk] = []
    position = 0
    while position + 8 <= len(data):
        tag = data[position : position + 4]
        size = struct.unpack_from('<I', data, position + 4)[0]
        start = position + 8
        end = start + size
        if end > len(data):
            raise ValueError(f'Chunk {tag!r} exceeds bank length at offset {position}')
        chunks.append(Chunk(tag=tag, payload=data[start:end]))
        position = end
    if position != len(data):
        trailing = data[position:]
        if any(trailing):
            raise ValueError(f'Non-zero trailing bytes after final chunk: {len(trailing)}')
    return chunks


def parse_hirc(payload: bytes) -> tuple[list[int], dict[int, HircObject]]:
    if not payload:
        return [], {}
    if len(payload) < 4:
        raise ValueError('HIRC payload shorter than object count')
    count = struct.unpack_from('<I', payload, 0)[0]
    position = 4
    order: list[int] = []
    objects: dict[int, HircObject] = {}
    for index in range(count):
        if position + 5 > len(payload):
            raise ValueError(f'HIRC object {index} header is truncated')
        object_type = payload[position]
        object_length = struct.unpack_from('<I', payload, position + 1)[0]
        object_end = position + 5 + object_length
        if object_end > len(payload):
            raise ValueError(f'HIRC object {index} exceeds HIRC payload')
        raw = payload[position:object_end]
        content = payload[position + 5 : object_end]
        if len(content) < 4:
            raise ValueError(f'HIRC object {index} has no object ID')
        object_id = struct.unpack_from('<I', content, 0)[0]
        if object_id in objects and objects[object_id].raw != raw:
            raise ValueError(f'Duplicate HIRC ID with different bytes: {object_id}')
        if object_id not in objects:
            order.append(object_id)
            objects[object_id] = HircObject(object_type, object_id, raw, content)
        position = object_end
    if position > len(payload):
        raise ValueError('HIRC parser advanced beyond payload')
    return order, objects


def parse_didx(payload: bytes, data_payload: bytes) -> tuple[list[int], dict[int, bytes]]:
    if len(payload) % 12 != 0:
        raise ValueError(f'DIDX payload length is not divisible by 12: {len(payload)}')
    order: list[int] = []
    wem: dict[int, bytes] = {}
    for position in range(0, len(payload), 12):
        wem_id, offset, length = struct.unpack_from('<III', payload, position)
        end = offset + length
        if end > len(data_payload):
            raise ValueError(f'DIDX WEM {wem_id} exceeds DATA payload')
        bytes_value = data_payload[offset:end]
        if wem_id in wem and wem[wem_id] != bytes_value:
            raise ValueError(f'Duplicate DIDX ID with different bytes: {wem_id}')
        if wem_id not in wem:
            order.append(wem_id)
            wem[wem_id] = bytes_value
    return order, wem


def parse_bank(path: pathlib.Path) -> Bank:
    data = path.read_bytes()
    chunks = parse_chunks(data)
    hirc_payload = next((chunk.payload for chunk in chunks if chunk.tag == b'HIRC'), b'')
    data_payload = next((chunk.payload for chunk in chunks if chunk.tag == b'DATA'), b'')
    didx_payload = next((chunk.payload for chunk in chunks if chunk.tag == b'DIDX'), b'')
    hirc_order, hirc = parse_hirc(hirc_payload)
    didx_order, wem = parse_didx(didx_payload, data_payload)
    return Bank(path, chunks, hirc_order, hirc, didx_order, wem, data_payload)


def scan_u32_references(data: bytes, valid_ids: set[int]) -> set[int]:
    if not valid_ids or len(data) < 4:
        return set()
    references: set[int] = set()
    unpack = struct.unpack_from
    for offset in range(0, len(data) - 3):
        value = unpack('<I', data, offset)[0]
        if value in valid_ids:
            references.add(value)
    return references


def load_loose_wems(paths: Iterable[str]) -> dict[int, bytes]:
    result: dict[int, bytes] = {}
    for raw_path in paths:
        path = pathlib.Path(raw_path)
        stem = path.stem
        candidates = [stem]
        if stem.lower().startswith('wem_'):
            candidates.append(stem[4:])
        wem_id = None
        for candidate in candidates:
            try:
                wem_id = int(candidate, 0)
                break
            except ValueError:
                try:
                    wem_id = int(candidate, 16)
                    break
                except ValueError:
                    pass
        if wem_id is None:
            continue
        data = path.read_bytes()
        if wem_id in result and result[wem_id] != data:
            raise ValueError(f'Loose WEM ID collision: {wem_id}')
        result[wem_id] = data
    return result


def build_source_catalog(source_paths: list[str]) -> tuple[list[Bank], dict[int, list[Bank]], set[int]]:
    banks: list[Bank] = []
    event_locations: dict[int, list[Bank]] = collections.defaultdict(list)
    all_event_ids: set[int] = set()
    for raw_path in source_paths:
        bank = parse_bank(pathlib.Path(raw_path))
        banks.append(bank)
        for object_id, obj in bank.hirc.items():
            if obj.object_type == 4:
                event_locations[object_id].append(bank)
                all_event_ids.add(object_id)
    return banks, event_locations, all_event_ids


def choose_event_bank(event_id: int, banks: list[Bank]) -> Bank:
    if not banks:
        raise ValueError(f'No source bank contains event {event_id}')
    raw_variants = {sha256(bank.hirc[event_id].raw) for bank in banks}
    if len(raw_variants) > 1:
        raise ValueError(f'Event {event_id} exists in multiple source banks with different bytes')
    return sorted(
        banks,
        key=lambda bank: (
            0 if bank.path.name.lower() == 'cs_main.bnk' else 1,
            0 if bank.path.name.lower().startswith('cs_') else 1,
            str(bank.path).lower(),
        ),
    )[0]


def collect_closure(bank: Bank, seed_events: set[int], loose_wems: dict[int, bytes]) -> tuple[set[int], set[int], list[dict]]:
    hirc_ids = set(bank.hirc)
    wem_ids = set(bank.wem) | set(loose_wems)
    queue: collections.deque[int] = collections.deque(seed_events)
    included_hirc: set[int] = set()
    included_wem: set[int] = set()
    edges: list[dict] = []
    while queue:
        current_id = queue.popleft()
        if current_id in included_hirc:
            continue
        obj = bank.hirc.get(current_id)
        if obj is None:
            continue
        included_hirc.add(current_id)
        payload_without_id = obj.content[4:]
        hirc_refs = scan_u32_references(payload_without_id, hirc_ids)
        wem_refs = scan_u32_references(payload_without_id, wem_ids)
        for target in sorted(hirc_refs):
            if target != current_id:
                queue.append(target)
                edges.append({'from': current_id, 'to_hirc': target})
        for wem_id in sorted(wem_refs):
            included_wem.add(wem_id)
            edges.append({'from': current_id, 'to_wem': wem_id})
        if len(included_hirc) > 20000:
            raise ValueError(f'HIRC closure exploded beyond 20,000 objects for {bank.path}')
    return included_hirc, included_wem, edges


def build_hirc_payload(order: list[int], objects: dict[int, HircObject]) -> bytes:
    raw_objects = b''.join(objects[object_id].raw for object_id in order)
    return struct.pack('<I', len(order)) + raw_objects


def build_didx_and_data(order: list[int], wem: dict[int, bytes], original_data: bytes, original_order: list[int], original_wem: dict[int, bytes]) -> tuple[bytes, bytes]:
    data = bytearray(original_data)
    entries: list[tuple[int, int, int]] = []
    existing_offsets: dict[int, tuple[int, int]] = {}
    # Recover original offsets by locating each original WEM in the original DATA in DIDX order.
    cursor = 0
    for wem_id in original_order:
        wem_bytes = original_wem[wem_id]
        offset = original_data.find(wem_bytes, cursor)
        if offset < 0:
            offset = original_data.find(wem_bytes)
        if offset < 0:
            raise ValueError(f'Unable to recover original DATA offset for WEM {wem_id}')
        existing_offsets[wem_id] = (offset, len(wem_bytes))
        cursor = offset + len(wem_bytes)
    for wem_id in order:
        if wem_id in existing_offsets:
            offset, length = existing_offsets[wem_id]
            entries.append((wem_id, offset, length))
            continue
        padding = (-len(data)) % 16
        if padding:
            data.extend(b'\x00' * padding)
        offset = len(data)
        wem_bytes = wem[wem_id]
        data.extend(wem_bytes)
        entries.append((wem_id, offset, len(wem_bytes)))
    didx = b''.join(struct.pack('<III', *entry) for entry in entries)
    return didx, bytes(data)


def serialize_bank(bank: Bank, hirc_payload: bytes, didx_payload: bytes, data_payload: bytes) -> bytes:
    chunks: list[Chunk] = []
    seen = set()
    for chunk in bank.chunks:
        if chunk.tag == b'HIRC':
            chunks.append(Chunk(b'HIRC', hirc_payload))
            seen.add(b'HIRC')
        elif chunk.tag == b'DIDX':
            chunks.append(Chunk(b'DIDX', didx_payload))
            seen.add(b'DIDX')
        elif chunk.tag == b'DATA':
            chunks.append(Chunk(b'DATA', data_payload))
            seen.add(b'DATA')
        else:
            chunks.append(chunk)
    insertion_index = next((i for i, chunk in enumerate(chunks) if chunk.tag == b'STID'), len(chunks))
    for tag, payload in ((b'DIDX', didx_payload), (b'DATA', data_payload), (b'HIRC', hirc_payload)):
        if tag not in seen:
            if tag in (b'DIDX', b'DATA') and not payload:
                continue
            chunks.insert(insertion_index, Chunk(tag, payload))
            insertion_index += 1
    return b''.join(chunk.tag + struct.pack('<I', len(chunk.payload)) + chunk.payload for chunk in chunks)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--manifest', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--backup-dir', required=True)
    args = parser.parse_args()

    manifest_path = pathlib.Path(args.manifest)
    output_path = pathlib.Path(args.output)
    backup_dir = pathlib.Path(args.backup_dir)
    manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))

    source_banks, event_locations, all_event_ids = build_source_catalog(list(manifest['sourceBanks']))
    destination_path = pathlib.Path(manifest['destinationBank'])
    destination_before = parse_bank(destination_path)
    loose_wems = load_loose_wems(manifest.get('looseSourceWems', []))

    explicit_ids = {int(value) for value in manifest.get('explicitSeedIds', [])}
    event_seeds = explicit_ids & all_event_ids
    consumer_hits: list[dict] = []
    for blob_record in manifest.get('consumerBlobs', []):
        blob_path = pathlib.Path(blob_record['path'])
        blob = blob_path.read_bytes()
        hits = scan_u32_references(blob, all_event_ids)
        event_seeds.update(hits)
        consumer_hits.append({
            'blob': str(blob_path),
            'kind': blob_record.get('kind'),
            'spellId': blob_record.get('spellId'),
            'eventIds': sorted(hits),
        })

    source_bank_records: dict[str, dict] = {}
    closure_objects: dict[int, HircObject] = {}
    closure_wem: dict[int, bytes] = {}
    closure_edges: list[dict] = []
    event_source_banks: dict[int, str] = {}
    unresolved: list[dict] = []
    collisions: list[dict] = []

    grouped_events: dict[pathlib.Path, set[int]] = collections.defaultdict(set)
    for event_id in sorted(event_seeds):
        try:
            bank = choose_event_bank(event_id, event_locations.get(event_id, []))
        except Exception as exc:
            unresolved.append({'eventId': event_id, 'reason': str(exc)})
            continue
        grouped_events[bank.path].add(event_id)
        event_source_banks[event_id] = str(bank.path)

    bank_by_path = {bank.path: bank for bank in source_banks}
    for bank_path, seeds in grouped_events.items():
        bank = bank_by_path[bank_path]
        included_hirc, included_wem, edges = collect_closure(bank, seeds, loose_wems)
        closure_edges.extend({'bank': str(bank_path), **edge} for edge in edges)
        source_bank_records[str(bank_path)] = {
            'seedEvents': sorted(seeds),
            'hircObjectCount': len(included_hirc),
            'wemCount': len(included_wem),
        }
        for object_id in included_hirc:
            obj = bank.hirc[object_id]
            if object_id in closure_objects and closure_objects[object_id].raw != obj.raw:
                collisions.append({
                    'kind': 'SOURCE_HIRC_COLLISION',
                    'id': object_id,
                    'banks': [str(bank_path)],
                })
            else:
                closure_objects[object_id] = obj
        for wem_id in included_wem:
            wem_bytes = bank.wem.get(wem_id, loose_wems.get(wem_id))
            if wem_bytes is None:
                unresolved.append({'kind': 'SOURCE_WEM_MISSING', 'wemId': wem_id, 'bank': str(bank_path)})
                continue
            if wem_id in closure_wem and closure_wem[wem_id] != wem_bytes:
                collisions.append({'kind': 'SOURCE_WEM_COLLISION', 'wemId': wem_id, 'bank': str(bank_path)})
            else:
                closure_wem[wem_id] = wem_bytes

    destination_hirc = dict(destination_before.hirc)
    destination_hirc_order = list(destination_before.hirc_order)
    hirc_added = 0
    hirc_reused = 0
    for object_id, obj in sorted(closure_objects.items()):
        existing = destination_hirc.get(object_id)
        if existing is not None:
            if existing.raw != obj.raw:
                collisions.append({
                    'kind': 'DESTINATION_HIRC_COLLISION',
                    'id': object_id,
                    'sourceSha256': sha256(obj.raw),
                    'destinationSha256': sha256(existing.raw),
                })
            else:
                hirc_reused += 1
            continue
        destination_hirc[object_id] = obj
        destination_hirc_order.append(object_id)
        hirc_added += 1

    destination_wem = dict(destination_before.wem)
    destination_wem_order = list(destination_before.didx_order)
    wem_added = 0
    wem_reused = 0
    for wem_id, wem_bytes in sorted(closure_wem.items()):
        existing = destination_wem.get(wem_id)
        if existing is not None:
            if existing != wem_bytes:
                collisions.append({
                    'kind': 'DESTINATION_WEM_COLLISION',
                    'wemId': wem_id,
                    'sourceSha256': sha256(wem_bytes),
                    'destinationSha256': sha256(existing),
                })
            else:
                wem_reused += 1
            continue
        destination_wem[wem_id] = wem_bytes
        destination_wem_order.append(wem_id)
        wem_added += 1

    success = not collisions and not unresolved
    destination_after_hash = sha256(destination_path.read_bytes())
    backup_path = None
    if success and (hirc_added or wem_added):
        hirc_payload = build_hirc_payload(destination_hirc_order, destination_hirc)
        didx_payload, data_payload = build_didx_and_data(
            destination_wem_order,
            destination_wem,
            destination_before.data_payload,
            destination_before.didx_order,
            destination_before.wem,
        )
        output_bytes = serialize_bank(destination_before, hirc_payload, didx_payload, data_payload)
        backup_dir.mkdir(parents=True, exist_ok=True)
        backup_path = backup_dir / f'{destination_path.name}.before-batch2-{sha256(destination_path.read_bytes())[:16]}.bak'
        if not backup_path.exists():
            shutil.copy2(destination_path, backup_path)
        temporary_path = destination_path.with_suffix(destination_path.suffix + '.batch2.tmp')
        temporary_path.write_bytes(output_bytes)
        temporary_path.replace(destination_path)
        destination_after_hash = sha256(destination_path.read_bytes())

        # Strong post-write verification.
        verified = parse_bank(destination_path)
        for object_id, obj in closure_objects.items():
            actual = verified.hirc.get(object_id)
            if actual is None or actual.raw != obj.raw:
                unresolved.append({'kind': 'POST_WRITE_HIRC_MISMATCH', 'id': object_id})
        for wem_id, wem_bytes in closure_wem.items():
            actual = verified.wem.get(wem_id)
            if actual is None or actual != wem_bytes:
                unresolved.append({'kind': 'POST_WRITE_WEM_MISMATCH', 'wemId': wem_id})
        success = not collisions and not unresolved

    play_actions = 0
    stop_actions = 0
    for obj in closure_objects.values():
        if obj.object_type != 3 or len(obj.content) <= 5:
            continue
        action_type = obj.content[5]
        if action_type == 4:
            play_actions += 1
        elif action_type == 1:
            stop_actions += 1

    result = {
        'success': success,
        'generatedBy': str(pathlib.Path(__file__)),
        'sourceBanks': source_bank_records,
        'eventSeeds': sorted(event_seeds),
        'eventSourceBanks': {str(key): value for key, value in sorted(event_source_banks.items())},
        'consumerHits': consumer_hits,
        'closureEdges': closure_edges,
        'destinationBank': str(destination_path),
        'destinationBankSha256Before': manifest.get('destinationBankSha256Before'),
        'destinationBankSha256After': destination_after_hash,
        'backupPath': str(backup_path) if backup_path else None,
        'collisions': collisions,
        'unresolved': unresolved,
        'counts': {
            'eventSeeds': len(event_seeds),
            'sourceBanksUsed': len(source_bank_records),
            'hircClosureObjects': len(closure_objects),
            'hircAdded': hirc_added,
            'hircReused': hirc_reused,
            'wemClosure': len(closure_wem),
            'wemAdded': wem_added,
            'wemReused': wem_reused,
            'playActions': play_actions,
            'stopActions': stop_actions,
        },
        'boundary': 'PLAYER_LOADED_CS_MAIN_CLOSURE_VERIFIED' if success else 'FAILED',
    }
    output_path.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
    if not success:
        print(json.dumps({'collisions': collisions, 'unresolved': unresolved}, ensure_ascii=False), file=sys.stderr)
        return 2
    print(f"SOUND_CLOSURE_PASS events={len(event_seeds)} hircAdded={hirc_added} wemAdded={wem_added}")
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
