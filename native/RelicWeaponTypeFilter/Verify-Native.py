"""Execute the pinned predicate and actual installed JA in private verifier memory.

The target game file is read-only. No game process is launched or opened.
The native weapon lookup consumes bounded synthetic PARAM banks. The external
Atk lookup is an explicit fixture service; the predicate and caller are real
source bytes, not Python copies of their behavior.
"""
import argparse
from collections import Counter
import ctypes as C
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import pefile
from fixture_param import verified_rows, TYPES

PIN = '9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
STACK_PIN = '15cdf0d19e344b357d8bea53b881b27c823e73abfded4e766717b1e0badf92d0'
BRANCH = 0xea1e64
STACK_CALLS = [0x4cbe92, 0x5112dc, 0x5112f1]
RELAY_LENGTH = len(TYPES) * 5 + 14 + 6 + 14   # cmp/je per type, jmp reject, cmp/sete, jmp cleanup
COEXIST = ('stack-first', 'filter-first')    # only with --starter-dll (StarterRelicStack is no longer shipped)
U64 = C.c_uint64
MODES = ['matrix', 'bad-predicate', 'bad-dispatch', 'bad-caller',
         'bad-timestamp', 'bad-image-size', 'stack-first', 'filter-first']


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def worker(args):
    groups = Counter()

    def check(value, message, group='source_and_abi'):
        if not value:
            raise AssertionError(message)
        groups[group] += 1

    check(sha(args.exe) == PIN, 'exact source EXE')
    if args.starter_dll:
        check(sha(args.starter_dll) == STACK_PIN, 'exact unchanged StarterStack DLL')
    manifest = json.loads(args.fixture_manifest.read_text(encoding='utf-8-sig'))
    check(sha(manifest['regulationPath']) == manifest['regulationSha256'],
          'frozen actual regulation still matches the fixture identity')
    check(sha(args.paramdef) == manifest['paramDefSha256'], 'matching PARAM definition')
    rows = verified_rows(manifest, args.paramdef)
    check(len(rows) == len(TYPES), 'one complete physical SpEffect row per type has an exact hash')
    pe = pefile.PE(str(args.exe), fast_load=True)
    kernel = C.WinDLL('kernel32', use_last_error=True)
    kernel.VirtualAlloc.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32, C.c_uint32]
    kernel.VirtualAlloc.restype = C.c_void_p
    kernel.VirtualFree.argtypes = [C.c_void_p, C.c_size_t, C.c_uint32]
    kernel.GetCurrentProcess.restype = C.c_void_p
    kernel.FlushInstructionCache.argtypes = [C.c_void_p, C.c_void_p, C.c_size_t]
    size = pe.OPTIONAL_HEADER.SizeOfImage
    base = kernel.VirtualAlloc(None, size, 0x3000, 0x40)
    check(bool(base), 'private executable image allocation')
    mapped = pe.get_memory_mapped_image()
    C.memmove(base, mapped, len(mapped))
    del mapped
    retained = []
    faults = []

    def put(address, fmt, *values):
        C.memmove(address, struct.pack(fmt, *values), struct.calcsize(fmt))

    def stub(rva, callback):
        fn = C.CFUNCTYPE(U64, U64, U64, U64, U64)(callback)
        retained.append(fn)
        code = b'\x48\xb8' + struct.pack('<Q', C.cast(fn, C.c_void_p).value) + b'\xff\xe0'
        C.memmove(base + rva, code, len(code))

    def bank(records, row_size, version):
        index = (0x40 + len(records)*12 + 15) // 16 * 16
        payload = (index + len(records)*8 + 15) // 16 * 16
        data = bytearray(0x10 + payload + len(records)*row_size)
        root = 0x10
        struct.pack_into('<ii', data, 0, index, len(records))
        struct.pack_into('<H', data, root+8, version)
        data[root+0x2d] = 2
        for n, (ident, record) in enumerate(sorted(records.items())):
            struct.pack_into('<II', data, root+index+n*8, ident, n)
            offset = payload+n*row_size
            struct.pack_into('<I', data, root+0x34+n*12, offset)
            data[root+offset:root+offset+len(record)] = record
        buffer = C.create_string_buffer(bytes(data), len(data))
        first = C.create_string_buffer(0x88)
        container = C.create_string_buffer(0x88)
        put(C.addressof(first)+0x80, '<Q', C.addressof(buffer)+root)
        put(C.addressof(container)+0x80, '<Q', C.addressof(first))
        retained.extend([buffer, first, container])
        return C.addressof(container)

    types = list(range(97)) + [255]
    weapon_ids = {raw: 1000000 + raw*1000 for raw in types}
    weapon_records = {}
    for raw, ident in weapon_ids.items():
        data = bytearray(0x2a8)
        struct.pack_into('<h', data, 0xda, 100)
        struct.pack_into('<H', data, 0x1a6, raw)
        weapon_records[ident] = data
    weapons = bank(weapon_records, 0x2a8, 123)
    reinforcements = bank({100+n: bytes(0x80) for n in range(26)}, 0x80, 124)

    def service(manager, table, unused, fourth):
        if table == 0:
            return weapons
        if table == 4:
            return reinforcements
        faults.append(['unexpected PARAM repository table', table])
        return 0

    stub(0xe9e680, service)
    put(base+0x3c28880, '<Q', 1)
    attack_row = C.create_string_buffer(0x400)
    attack_row[0x1cb] = b'\x01'
    state = {'attack_lookup': True}

    def attack_lookup(out, ident, kind, fourth):
        put(out+0x10, '<Q', C.addressof(attack_row) if state['attack_lookup'] else 0)
        return out

    stub(0xe6d630, attack_lookup)
    predicate = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_void_p, C.c_int32)(base+0xea1d40)
    caller = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_void_p, U64,
                        C.c_int32, C.c_int32)(base+0x511010)
    sp_row = C.create_string_buffer(len(rows[0][1]))
    node = C.create_string_buffer(0x90)
    context = C.create_string_buffer(0x60)
    put(C.addressof(node), '<Q', C.addressof(sp_row))
    put(C.addressof(node)+8, '<I', rows[0][0]['effectId'])

    def reset(raw=93, row_data=None):
        C.memmove(sp_row, row_data or rows[0][1], len(rows[0][1]))
        C.memset(context, 0, C.sizeof(context))
        context[0] = b'\x01'
        put(C.addressof(context)+0x28, '<i', 1)
        put(C.addressof(context)+0x2c, '<i', weapon_ids[raw])
        put(C.addressof(context)+0x34, '<ii', 1, 100)
        attack_row[0x1cb] = b'\x01'
        state['attack_lookup'] = True
        return weapon_ids[raw]

    def invoke(condition, raw, row_data=None, direct=True):
        weapon = reset(raw, row_data)
        sp_row[0x3a4] = bytes([condition])
        return bool(predicate(node, context, weapon if direct else -1))

    native = C.WinDLL(str(args.dll.resolve()))
    init = native.EldenNRRelicWeaponTypeFilterInitialize
    init.argtypes = [C.c_void_p]
    init.restype = C.c_int32
    install_state = native.EldenNRRelicWeaponTypeFilterInstallState
    install_state.restype = C.c_uint32
    check(install_state() == 0, 'loading in non-game verifier does not auto-install')
    original_branch = C.string_at(base+BRANCH, 6)
    original_stack_calls = [C.string_at(base+x, 5) for x in STACK_CALLS]

    if args.mode.startswith('bad-'):
        location = {'bad-predicate': 0xea1d40, 'bad-dispatch': 0xea2108,
                    'bad-caller': 0x5111bc,
                    'bad-timestamp': pe.DOS_HEADER.e_lfanew+8,
                    'bad-image-size': pe.DOS_HEADER.e_lfanew+24+56}[args.mode]
        byte = C.string_at(base+location, 1)[0]
        C.memmove(base+location, bytes([byte ^ 1]), 1)
        before = C.string_at(base, size)
        check(init(base) == 0, 'changed ABI rejects installation', 'guard_rejection')
        check(C.string_at(base, size) == before, 'rejection leaves entire image untouched',
              'guard_rejection')
        check(C.string_at(base+BRANCH, 6) == original_branch,
              'rejection leaves original JA untouched', 'guard_rejection')
        check([C.string_at(base+x, 5) for x in STACK_CALLS] == original_stack_calls,
              'rejection preserves all starter callsites', 'guard_rejection')
        return finish(args, groups, {'gameProcessOpened': False, 'changedGuard': args.mode})

    if args.mode in COEXIST:
        check(bool(args.starter_dll), 'coexistence needs --starter-dll')
        old = C.WinDLL(str(args.starter_dll.resolve()))
        old_init = old.EldenNRStarterRelicStackInitialize
        old_init.argtypes = [C.c_void_p]
        old_init.restype = C.c_int32
        ordered = [old_init, init] if args.mode == 'stack-first' else [init, old_init]
        check(ordered[0](base) == 1, 'first actual module installs', 'coexistence')
        first_branch = C.string_at(base+BRANCH, 6)
        first_stack = [C.string_at(base+x, 5) for x in STACK_CALLS]
        check(ordered[1](base) == 1, 'second actual module installs', 'coexistence')
        if args.mode == 'stack-first':
            check([C.string_at(base+x, 5) for x in STACK_CALLS] == first_stack,
                  'filter leaves installed starter calls untouched', 'coexistence')
        else:
            check(C.string_at(base+BRANCH, 6) == first_branch,
                  'starter leaves installed filter JA untouched', 'coexistence')
        for affix, data in rows:
            raw = affix['rawWeaponType']
            for actual in [raw, 1]:
                weapon = reset(actual, data)
                put(C.addressof(node)+8, '<I', affix['effectId'])
                check(bool(caller(node, context, 0, weapon, -1)) == (raw == actual),
                      f'actual caller after both modules {raw}/{actual}', 'coexistence')
        check(not faults, f'bounded fixture services: {faults}', 'coexistence')
        return finish(args, groups, {'gameProcessOpened': False, 'order': args.mode})

    original = {}
    for condition in range(88):
        for raw in types:
            original[condition, raw] = invoke(condition, raw)
    defect = []
    for affix, data in rows:
        raw = affix['rawWeaponType']
        check(not invoke(raw, raw, data), f'original defect for type {raw}', 'original_defect')
        defect.append({'effectId': affix['effectId'], 'condition': raw, 'originalResult': False})
    before = C.string_at(base, size)
    check(init(base) == 1, 'production DLL installs into exact private image', 'installation')
    branch = C.string_at(base+BRANCH, 6)
    check(branch[:2] == original_branch[:2] == b'\x0f\x87', 'JA opcode is preserved', 'installation')
    check(branch[2:] != original_branch[2:], 'only the JA destination changes', 'installation')
    expected = bytearray(before)
    expected[BRANCH+2:BRANCH+6] = branch[2:]
    check(C.string_at(base, size) == bytes(expected), 'entire source image differs only in JA rel32',
          'installation')
    check([C.string_at(base+x, 5) for x in STACK_CALLS] == original_stack_calls,
          'all starter callsites untouched', 'installation')
    check(init(base) == 1 and C.string_at(base+BRANCH, 6) == branch,
          'repeated initialization is idempotent', 'installation')
    relay = base+BRANCH+6+struct.unpack('<i', branch[2:])[0]
    relay_bytes = C.string_at(relay, RELAY_LENGTH)
    check(relay_bytes[:3] == bytes([0x83, 0xfd, TYPES[0]]), 'branch targets the actual production relay',
          'installation')
    for (condition, raw), value in original.items():
        check(invoke(condition, raw) == value, f'legacy condition {condition}, raw {raw}',
              'legacy_exact_equivalence')
    for affix, data in rows:
        raw = affix['rawWeaponType']
        for actual in [x[0]['rawWeaponType'] for x in rows]:
            for direct in [False, True]:
                check(invoke(raw, actual, data, direct) == (raw == actual),
                      f'new type matrix {raw}/{actual}/{direct}', 'new_type_matrix')
                weapon = reset(actual, data)
                put(C.addressof(node)+8, '<I', affix['effectId'])
                check(bool(caller(node, context, 0, weapon if direct else -1, -1)) == (raw == actual),
                      f'real 511010 caller {raw}/{actual}/{direct}', 'real_caller')
        for kind in range(256):
            weapon = reset(raw, data)
            put(C.addressof(context)+0x28, '<i', kind)
            check(bool(predicate(node, context, weapon)) == (kind not in (6, 7, 8, 9)),
                  f'original attack source kind {raw}/{kind}', 'prerequisite_gates')
        for kind in range(256):
            reset(raw, data)
            context[0] = bytes([kind])
            check(bool(predicate(node, context, -1)) == (kind in (1, 2, 11, 12)),
                  f'negative-weapon fallback source {raw}/{kind}', 'prerequisite_gates')
        weapon = reset(raw, data)
        context[0x25] = b'\x01'
        check(not predicate(node, context, weapon), 'context+25 gate retained', 'prerequisite_gates')
        weapon = reset(raw, data)
        state['attack_lookup'] = False
        check(not predicate(node, context, weapon), 'missing attack row retained', 'prerequisite_gates')
        weapon = reset(raw, data)
        attack_row[0x1cb] = b'\x00'
        check(not predicate(node, context, weapon), 'attack eligible bit retained', 'prerequisite_gates')
        reset(raw, data)
        check(not predicate(node, context, 99999900), 'missing weapon retained', 'prerequisite_gates')
    for condition in range(88, 256):
        if condition in TYPES:
            continue
        for raw in types:
            check(not invoke(condition, raw), f'unsupported condition {condition}/{raw}',
                  'unsupported_conditions')
    put(C.addressof(node), '<Q', 0)
    check(not predicate(node, context, weapon_ids[93]), 'null SpEffect retains native false',
          'prerequisite_gates')
    put(C.addressof(node), '<Q', C.addressof(sp_row))
    check(C.string_at(base, size) == bytes(expected), 'execution introduced no source-image writes',
          'installation')
    check(C.string_at(relay, RELAY_LENGTH) == relay_bytes, 'installed relay remains unchanged after matrix',
          'installation')
    check(not faults, f'bounded fixture services: {faults}')
    return finish(args, groups, {'originalDefects': defect, 'legacyCases': len(original),
                  'relayBytes': relay_bytes.hex(), 'branchBefore': original_branch.hex(),
                  'branchAfter': branch.hex(), 'gameProcessOpened': False,
                  'fixtureBoundaries': ['External Atk lookup returns an explicit bounded row.',
                     'Real native weapon lookup reads synthetic PARAM repository banks.',
                     'No final damage, real game update, animation or multiplayer is simulated.']})


def finish(args, groups, observations):
    output = {'schema': 'EldenNR.RelicWeaponTypeFilter.NativeWorker.v1', 'status': 'PASS',
              'mode': args.mode, 'checks': sum(groups.values()), 'groups': dict(groups),
              'observations': observations, 'gameplay': 'NOT_TESTED'}
    args.report.write_text(json.dumps(output, indent=2), encoding='utf-8')
    return output


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ['exe', 'dll', 'fixture-manifest', 'paramdef', 'report']:
        ap.add_argument('--'+name, required=True, type=Path)
    ap.add_argument('--starter-dll', type=Path, help='StarterRelicStack DLL for the two coexistence orders (optional)')
    ap.add_argument('--mode', choices=MODES)
    args = ap.parse_args()
    if args.mode:
        worker(args)
        return
    args.report.parent.mkdir(parents=True, exist_ok=True)
    children = []
    for mode in MODES:
        if mode in COEXIST and not args.starter_dll:
            continue
        report = args.report.parent / f'verify-{mode}.json'
        command = [sys.executable, '-X', 'utf8', str(Path(__file__).resolve()),
                   '--exe', str(args.exe), '--dll', str(args.dll),
                   '--fixture-manifest', str(args.fixture_manifest), '--paramdef', str(args.paramdef),
                   '--report', str(report), '--mode', mode]
        if args.starter_dll:
            command += ['--starter-dll', str(args.starter_dll)]
        child = subprocess.run(command, capture_output=True, text=True, encoding='utf-8', timeout=60)
        if child.returncode:
            failure = {'status': 'FAIL', 'mode': mode, 'returncode': child.returncode,
                       'stdout': child.stdout, 'stderr': child.stderr, 'gameProcessOpened': False}
            args.report.write_text(json.dumps(failure, indent=2), encoding='utf-8')
            raise SystemExit(json.dumps(failure))
        children.append(json.loads(report.read_text(encoding='utf-8')))
    groups = Counter()
    for child in children:
        groups.update(child['groups'])
    result = {'schema': 'EldenNR.RelicWeaponTypeFilter.NativeVerification.v1', 'status': 'PASS',
              'sourceGame': str(args.exe.resolve()), 'sourceSha256': sha(args.exe),
              'dll': str(args.dll.resolve()), 'dllSha256': sha(args.dll),
              'starterDllSha256': sha(args.starter_dll) if args.starter_dll else None,
              'coexistence': 'CHECKED' if args.starter_dll else 'SKIPPED (no StarterRelicStack given)',
              'additionalTypes': list(TYPES), 'fixtureManifestSha256': sha(args.fixture_manifest),
              'checks': sum(groups.values()), 'groups': dict(groups),
              'workers': [{'mode': c['mode'], 'checks': c['checks'], 'status': c['status']} for c in children],
              'sourceGameModified': False, 'gameProcessOpened': False, 'gameplay': 'NOT_TESTED'}
    if result['sourceSha256'] != PIN:
        raise SystemExit('Source EXE changed while verifying')
    args.report.write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps({'status': result['status'], 'checks': result['checks'],
                      'report': str(args.report)}, ensure_ascii=False))


if __name__ == '__main__':
    main()
