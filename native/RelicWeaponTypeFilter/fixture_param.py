"""Serialize the selected read-back rows for source-bound native fixtures."""
import hashlib
import re
import struct
import xml.etree.ElementTree as ET

# raw weapon types past the native 87 cap that the relay admits (one fixture row each):
# 格斗术88 香水瓶89 决斗盾90 反手剑92 轻大剑93 大太刀94 兽爪95
TYPES = (88, 89, 90, 92, 93, 94, 95)


def pack_row(cells, definition, version):
    data = bytearray()
    packed_bits = 0
    used_bits = 0
    bit_size = 0
    sizes = {'s8': 1, 'u8': 1, 'dummy8': 1, 's16': 2, 'u16': 2,
             's32': 4, 'u32': 4, 'f32': 4, 'f64': 8}
    formats = {'s8': 'b', 'u8': 'B', 's16': 'h', 'u16': 'H',
               's32': 'i', 'u32': 'I', 'f32': 'f', 'f64': 'd'}

    def flush():
        nonlocal packed_bits, used_bits, bit_size
        if used_bits:
            data.extend(packed_bits.to_bytes(bit_size, 'little'))
        packed_bits = used_bits = bit_size = 0

    for field in ET.parse(definition).getroot().find('Fields'):
        if int(field.get('FirstVersion', '0')) > version or \
                int(field.get('RemovedVersion', str(2**63))) <= version:
            continue
        match = re.fullmatch(r'(\w+)\s+([^:\[= ]+)(?::(\d+))?(?:\[(\d+)\])?(?:\s*=.*)?',
                             field.attrib['Def'])
        if not match:
            raise ValueError(f'Unsupported fixture field: {field.attrib["Def"]}')
        kind, name, bits, count = match.groups()
        size = sizes[kind]
        if bits:
            width = int(bits)
            if used_bits and (bit_size != size or used_bits + width > size * 8):
                flush()
            bit_size = size
            value = int(cells.get(name, 0)) if kind == 'dummy8' else int(cells[name])
            if value < 0 or value >= 1 << width:
                raise ValueError(f'Bit field does not fit: {name}={value}')
            packed_bits |= value << used_bits
            used_bits += width
            if used_bits == size * 8:
                flush()
        else:
            flush()
            if kind == 'dummy8':
                data.extend(bytes(size * int(count or 1)))
            elif count:
                raise ValueError(f'Unexpected non-padding array: {name}')
            else:
                data.extend(struct.pack('<' + formats[kind], cells[name]))
    flush()
    return bytes(data)


def verified_rows(manifest, definition):
    expected = set(TYPES)
    rows = []
    for affix in manifest['affixes']:
        raw = pack_row(affix['spEffectCells'], definition, manifest['regulationVersion'])
        actual = hashlib.sha256(raw).hexdigest()
        if actual != affix['rowDataSha256']:
            raise ValueError(f'Physical SpEffect row hash mismatch: {affix["effectId"]}; '
                             f'expected {affix["rowDataSha256"]}, got {actual}')
        condition = raw[0x3a4]
        if condition != affix['rawWeaponType'] or condition not in expected:
            raise ValueError('Fixture condition does not match selected native type')
        rows.append((affix, raw))
    if len(rows) != len(TYPES) or {x[0]['rawWeaponType'] for x in rows} != expected:
        raise ValueError('Exactly one row per selected type is required')
    return rows
