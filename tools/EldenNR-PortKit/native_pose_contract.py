"""Read-only, opt-in native pose-owner contract gate.

This checks explicitly selected actions and hash-locked NR event donors. It does
not choose pose weights, infer an ERR translation, or certify gameplay.
"""
from collections import Counter
import copy
import math
from pathlib import Path
import struct

import port_gates as g


def time_bits(value):
    return struct.unpack('<i', struct.pack('<f', value))[0]


def group_state(action, event):
    index = event.get('GroupIndex', -1)
    if index < 0:
        return None
    groups = action['EventGroups']
    if not 0 <= index < len(groups):
        raise ValueError('Pose event has an invalid group index')
    return tuple(sorted((k, v) for k, v in groups[index].items() if k != 'Index'))


def event_key(action, event):
    return (event['Type'], time_bits(event['StartTime']), time_bits(event['EndTime']),
            event['Unk04'], event['RawParameterHex'].lower(), group_state(action, event))


def expected_event(native_action, spec, channels):
    if spec.get('type') != 10150:
        raise ValueError('Native pose references must select Type10150')
    event = native_action['Events'][spec['index']]
    if (event['Index'] != spec['index'] or event['Type'] != 10150 or
            event['RawParameterSha256'] != spec['parameterSha256']):
        raise ValueError('Stale native pose event reference')
    raw = bytearray.fromhex(event['RawParameterHex'])
    if len(raw) != 16 or event['GroupType'] != 1005:
        raise ValueError('Expected a native 16-byte Type10150/group1005 donor')
    mode, start, end, channel = struct.unpack('<iffi', raw)
    if mode not in (0, 10) or channel not in channels or not all(math.isfinite(v) and 0 <= v <= 1 for v in (start, end)):
        raise ValueError('Native pose donor is outside the declared leg channels/weights')
    offsets = set()
    for patch in spec.get('patches', []):
        offset = patch['offset']
        if isinstance(offset, bool) or offset not in (4, 8) or offset in offsets:
            raise ValueError('Pose patches may change each weight field once')
        offsets.add(offset)
        before, after = patch['before'], patch['after']
        if any(isinstance(v, bool) or not isinstance(v, int) or not -(2**31) <= v < 2**31 for v in (before, after)):
            raise ValueError('Pose patches require signed int32 float bits')
        if struct.unpack_from('<i', raw, offset)[0] != before:
            raise ValueError('Stale native pose weight patch')
        weight = struct.unpack('<f', struct.pack('<i', after))[0]
        if not math.isfinite(weight) or not 0 <= weight <= 1:
            raise ValueError('Pose weight patch is outside0..1')
        struct.pack_into('<i', raw, offset, after)
    times = spec['timeBits']
    converted = []
    for name in ('start', 'end'):
        bits = times[name]
        if isinstance(bits, bool) or not isinstance(bits, int) or not -(2**31) <= bits < 2**31:
            raise ValueError('Pose timing requires signed int32 float bits')
        converted.append(struct.unpack('<f', struct.pack('<i', bits))[0])
    if not all(math.isfinite(t) for t in converted) or not 0 <= converted[0] < converted[1]:
        raise ValueError('Invalid pose window')
    result = copy.deepcopy(event)
    result.update(StartTime=converted[0], EndTime=converted[1], RawParameterHex=raw.hex())
    return result


def compare(action, expected, channels):
    """Count exact event/group identities, including unexpected duplicate owners."""
    if action is None:
        return False, 'Selected action is missing'
    actual = []
    for event in action['Events']:
        raw = bytes.fromhex(event['RawParameterHex'])
        if event['Type'] == 605 and len(raw) >= 8 and struct.unpack_from('<i', raw, 4)[0] in (28, 29):
            return False, 'Legacy leg Type605 overlaps the native leg owner contract'
        if event['Type'] == 10150 and len(raw) == 16 and struct.unpack_from('<i', raw, 12)[0] in channels:
            actual.append(event_key(action, event))
    wanted = Counter(expected)
    if any(count != 1 for count in wanted.values()):
        raise ValueError('Duplicate expected native pose owners')
    got = Counter(actual)
    missing, extra = sum((wanted-got).values()), sum((got-wanted).values())
    return missing == extra == 0, f'expected={len(expected)} actual={len(actual)} missing={missing} extra={extra}'


def audit(pk, candidate, base, profile, work):
    plan = g.read(profile)
    if plan.get('schema') != 'EldenNR.NativePoseContract.v1':
        raise ValueError('Unknown native pose contract')
    native_root = Path(plan['nativeRoot'])
    inputs = plan['nativeInputs']
    if 'chr/c0000.anibnd.dcx' not in inputs:
        raise ValueError('Native TAE binder must be hash-locked')
    for relative, digest in inputs.items():
        if Path(relative).is_absolute() or '..' in Path(relative).parts:
            raise ValueError('Unsafe native pose input path')
        if g.digest(native_root/relative) != digest:
            raise ValueError('Native pose input preimage differs: '+relative)
    native = g.AnimationReader(pk, [native_root], Path(work)/'native')
    target = g.AnimationReader(pk, [Path(candidate), Path(base)], Path(work)/'target')
    checks = plan.get('checks', [])
    if not checks:
        raise ValueError('No selected native pose actions')
    seen, items = set(), []
    for check in checks:
        selected = tuple(check['target'])
        if len(selected) != 2 or selected in seen:
            raise ValueError('Invalid/duplicate target pose action')
        seen.add(selected)
        channels = check['channels']
        if not isinstance(channels, list) or not channels or len(set(channels)) != len(channels) or any(isinstance(x, bool) or x not in (512, 768) for x in channels):
            raise ValueError('Declare unique left/right leg channels512/768')
        expected = []
        for spec in check['events']:
            donor = (native.tae(spec['sourceCategory']) or {}).get(spec['action'])
            if donor is None:
                raise ValueError('Native pose donor action is missing')
            event = expected_event(donor, spec, channels)
            expected.append(event_key(donor, event))
        if not expected or set(struct.unpack('<iffi', bytes.fromhex(k[4]))[3] for k in expected) != set(channels):
            raise ValueError('Expected events do not cover declared channels')
        good, detail = compare((target.tae(selected[0]) or {}).get(selected[1]), expected, channels)
        items.append(dict(level='PASS' if good else 'FAIL', check='native-pose-contract',
                          object=g.clip_name(selected), message=detail))
    return items
