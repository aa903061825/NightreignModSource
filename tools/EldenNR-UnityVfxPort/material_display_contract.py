"""Repair the private selected-preview display ABI without retuning source math.

All inputs are pinned compiled programs.  Only the source identity decoder and
the donor's pre-helper discard calls change.  Source helper discard/alpha,
textures, curves, native resources, signatures and roots are protected by an
actual compiled inverse.  This entry does not start a game or claim gameplay.
"""
from __future__ import annotations
import argparse, copy, re, shutil
from pathlib import Path
from material_build import load, save, pin, check, sha, executable
from build_unity_native import canonical, sig_rows, metadata_tree
from build_burn_ir import chunks, intval
from combined_pass import signature
from unity_native_dxil import canonical_float_literals

SCHEMA = 'EldenNR.UnityVfx.PrivateDisplayContract.v1'
QUANTUM = 1024

def code_only(text):
    return '\n'.join(canonical_float_literals(line.split(';', 1)[0].strip())
                     for line in text.splitlines() if line.split(';', 1)[0].strip())

def identity_lines(module, operation):
    body = module.body()
    marker = '  br label %xy_helper_entry' if operation == 'pixel' else '  br label %xy_stretch_entry'
    if body.count(marker) != 1:
        raise ValueError('The pinned source-helper boundary must be unique')
    helper = body[body.index(marker):]
    if operation == 'pixel':
        color = signature(module, 'input').get(('!"COLOR"', (0,)))
        if color is None or color[2] != 'i8 9' or color[7] != 'i8 4':
            raise ValueError('Actual private float4 COLOR0 source transport required')
        ident = intval(color[0])
        pattern = rf'^  (%\w+) = call float @dx.op.loadInput.f32\(i32 4, i32 {ident}, i32 0, i8 3, i32 undef\).*$'
        matches = list(re.finditer(pattern, helper, re.M))
        if len(matches) != 1:
            raise ValueError('Unique actual PS COLOR0.w identity load required')
        return [(matches[0][1], matches[0][0])]
    handles = set()
    for match in re.finditer(r'^  (%\w+) = call %dx.types.Handle @dx.op.createHandle\(i32 57, i8 2, i32 \d+, i32 11, i1 false\)', helper, re.M):
        handles.add(match[1])
    if len(handles) != 1:
        raise ValueError('Unique affine-helper actual cbTexScroll b11 handle required')
    handle = next(iter(handles))
    matches = list(re.finditer(rf'^  (%\w+) = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32\(i32 59, %dx.types.Handle {re.escape(handle)}, i32 0\)', helper, re.M))
    if len(matches) != 1:
        raise ValueError('Actual affine-helper scroll row0 required')
    row = matches[0][1]
    values = list(re.finditer(rf'^  (%\w+) = extractvalue %dx.types.CBufRet.f32 {re.escape(row)}, 2.*$', helper, re.M))
    if len(values) != 1:
        raise ValueError('Unique affine-helper b11 row0.z identity field required')
    return [(values[0][1], values[0][0])]

def patch_module(module, member):
    operation = member['operation']
    if operation not in ['pixel', 'vertex']:
        raise ValueError('Only source Forward pixels or affine vertices are allowed')
    if not member['legalKeys'] or any(k <= 0 or k >= 1 or k * QUANTUM != int(k * QUANTUM) for k in member['legalKeys']):
        raise ValueError('Identity repair requires a proved nonzero 1/1024 codebook')
    if len(set(member['legalKeys'])) != len(member['legalKeys']):
        raise ValueError('Source codebook is ambiguous')
    before = module.body()
    marker = '  br label %xy_helper_entry' if operation == 'pixel' else '  br label %xy_stretch_entry'
    prefix, helper = before.split(marker, 1)
    edits = []
    if operation == 'pixel':
        calls = list(re.finditer(r'^  call void @dx.op.discard\(i32 82, i1 ([^)]+)\).*$' , prefix, re.M))
        expected = 2 if '_Fwd_[A].ppo' in member['sourceName'] else 0
        if len(calls) != expected:
            raise ValueError('Actual Soft_NoLight donor discard scope differs')
        groups = {}
        for match in calls:
            groups.setdefault(match[0], []).append(match[1])
        for old, values in groups.items():
            value = values[0]
            count = len(values)
            new = old.replace('i1 ' + value + ')', 'i1 false)', 1)
            if old == new or prefix.count(old) != count:
                raise ValueError('Actual donor discard multiplicity differs')
            prefix = prefix.replace(old, new, count)
            edits.append(dict(kind='donorDiscardFalse', before=old, after=new,
                              count=count, prefixOnly=True))
    body = prefix + marker + helper
    for index, (value, old) in enumerate(identity_lines(module, operation)):
        raw = value + '_source_identity_raw'
        scaled = f'%xy_identity_{index}_scaled'
        integer = f'%xy_identity_{index}_index'
        first = old.replace(value + ' =', raw + ' =', 1)
        new = '\n'.join([first,
            f'  {scaled} = fmul float {raw}, 1.024000e+03',
            f'  {integer} = call float @dx.op.unary.f32(i32 26, float {scaled})',
            f'  {value} = fmul float {integer}, 9.765625e-04'])
        if body.count(old) != 1 or any(name in body for name in [raw, scaled, integer]):
            raise ValueError('Source identity decoder would collide with existing instructions')
        body = body.replace(old, new, 1)
        edits.append(dict(kind='sourceIdentityDecode', before=old, after=new,
                          quantum=QUANTUM, sourceField='COLOR0.w' if operation == 'pixel' else 'b11.row0.z'))
    if operation == 'pixel':
        # A missing identity must never execute source material math with its
        # zero-filled parameter struct. Some source materials ignore tint, so
        # tint=0 alone does not establish a transparent fallback.
        color = signature(module, 'input')[('!"COLOR"', (0,))]
        targets = signature(module, 'output')
        if set(targets) != {('!"SV_Target"', (0,)), ('!"SV_Target"', (1,))}:
            raise ValueError('Actual two-target Soft_NoLight output required')
        guard = [
            'xy_identity_guard:',
            f'  %xy_guard_raw = call float @dx.op.loadInput.f32(i32 4, i32 {intval(color[0])}, i32 0, i8 3, i32 undef)',
            '  %xy_guard_scaled = fmul float %xy_guard_raw, 1.024000e+03',
            '  %xy_guard_index = call float @dx.op.unary.f32(i32 26, float %xy_guard_scaled)']
        valid = None
        for index, key in enumerate(sorted(member['legalKeys'])):
            name = f'%xy_guard_match_{index}'
            guard.append(f'  {name} = fcmp oeq float %xy_guard_index, {key * QUANTUM:.6e}')
            if valid is not None:
                joined = f'%xy_guard_valid_{index}'
                guard.append(f'  {joined} = or i1 {valid}, {name}')
                valid = joined
            else:
                valid = name
        guard += [f'  br i1 {valid}, label %xy_helper_entry, label %xy_identity_unknown',
                  '', 'xy_identity_unknown:']
        for target in [0, 1]:
            row = targets[('!"SV_Target"', (target,))]
            if row[7] != 'i8 4':
                raise ValueError('Full source RGBA output required')
            for component in range(4):
                guard.append(f'  call void @dx.op.storeOutput.f32(i32 5, i32 {intval(row[0])}, i32 0, i8 {component}, float 0.000000e+00)')
        guard += ['  ret void', '']
        labels = re.findall(r'^xy_helper_entry:.*$', body, re.M)
        if len(labels) != 1 or 'xy_identity_guard' in body:
            raise ValueError('Identity guard block would collide')
        old, new = marker, '  br label %xy_identity_guard'
        body = body.replace(old, new, 1)
        edits.append(dict(kind='identityGuardEntry', before=old, after=new))
        old = labels[0]
        new = '\n'.join(guard) + old
        body = body.replace(old, new, 1)
        edits.append(dict(kind='unknownIdentityZeroOutputs', before=old, after=new,
                          legalIndices=[int(k * QUANTUM) for k in sorted(member['legalKeys'])]))
    if 'declare float @dx.op.unary.f32(i32, float)' not in module.prefix:
        raise ValueError('Actual native unary float intrinsic declaration required')
    module.prefix = module.prefix.replace(before, body, 1)
    recovered = copy.deepcopy(module)
    restore = body
    for edit in reversed(edits):
        if edit.get('prefixOnly'):
            prefix, tail = restore.split(marker, 1)
            if prefix.count(edit['after']) != edit['count']:
                raise ValueError('Prepared donor discard inverse multiplicity differs')
            restore = prefix.replace(edit['after'], edit['before'], edit['count']) + marker + tail
        else:
            if restore.count(edit['after']) != 1:
                raise ValueError('Prepared display edit has no unique inverse')
            restore = restore.replace(edit['after'], edit['before'], 1)
    recovered.prefix = recovered.prefix.replace(recovered.body(), restore, 1)
    if code_only(restore) != code_only(before):
        raise ValueError('Prepared full source/native instruction inverse failed')
    return dict(operation=operation, edits=edits, nativeBody=before,
        sourceHelperDiscardCount=helper.count('@dx.op.discard('),
        sourceIdentityQuantum=QUANTUM, originalMathInverseExact=True,
        unknownPixelIdentity='Exact zero RGBA at both original targets',
        noAgeColorHdrUvTextureMatrixCurveRetuning=True)

def prepare(recipe_path):
    recipe = load(recipe_path)
    if recipe['schema'] != SCHEMA:
        raise ValueError('Unknown display contract recipe')
    output = Path(recipe['output']).resolve()
    if output.exists():
        raise FileExistsError('Fresh display contract output required')
    dxc = check(recipe['dxc'])
    for dependency in recipe['dependencies']:
        check(dependency)
    members = recipe['members']
    if (len(members) != recipe['expectedPrograms']
            or sum(m['operation'] == 'pixel' for m in members) != recipe['expectedPixels']
            or sum(m['operation'] == 'vertex' for m in members) != recipe['expectedVertices']):
        raise ValueError('Declared frozen pixel / affine-vertex scope differs')
    if len({(m['family'], m['privateName']) for m in members}) != len(members):
        raise ValueError('Duplicated private member')
    output.mkdir(parents=True)
    programs = []
    for member in members:
        original = check(member['input'])
        check(member['reference'])
        directory = output / 'programs' / (member['family'] + '_' + sha(original)[:16])
        if directory.exists():
            raise ValueError('Actual member output directory collision')
        directory.mkdir(parents=True)
        copied = directory / ('input.ppo' if member['operation'] == 'pixel' else 'input.vpo')
        shutil.copyfile(original, copied)
        module, _ = executable(copied, dxc)
        proof = patch_module(module, member)
        ir = directory / 'native.ll'
        ir.write_text(module.output(), encoding='utf8')
        proof_path = directory / 'inverse.json'
        save(proof_path, proof)
        programs.append(dict(member, sourceCache=str(copied), ir=str(ir), irSha256=sha(ir),
            proof=pin(proof_path), output=str(directory/('native.ppo' if member['operation'] == 'pixel' else 'native.vpo')),
            rootSignature=str(copied.with_suffix(copied.suffix+'.rootsig'))))
    plan = dict(schema=SCHEMA, state='DISPLAY_CONTRACT_PREPARED', recipe=pin(recipe_path),
        compile=programs, gameplay=False, sourceBindingsRetained=True)
    save(output/'plan.json', plan)
    print('PRIVATE_DISPLAY_CONTRACT_PREPARED', len(programs))

def verify(plan_path):
    plan = load(plan_path)
    recipe = load(check(plan['recipe']))
    dxc = check(recipe['dxc'])
    for dependency in recipe['dependencies']:
        check(dependency)
    programs = []
    donor_discard_sites = 0
    for member in plan['compile']:
        if sha(member['ir']) != member['irSha256']:
            raise ValueError('Prepared display IR changed')
        original, _ = executable(member['sourceCache'], dxc)
        compiled, _ = executable(member['output'], dxc)
        proof = load(check(member['proof']))
        body = compiled.body()
        restored = body
        for edit in reversed(proof['edits']):
            after = code_only(edit['after'])
            # DXC adds opcode comments; compare the exact instruction sequence.
            normalized = code_only(restored)
            if edit.get('prefixOnly'):
                marker = 'br label %xy_helper_entry'
                prefix, helper = normalized.split(marker, 1)
                if prefix.count(after) != edit['count']:
                    raise ValueError('Compiled donor discard scope/multiplicity differs')
                normalized = prefix.replace(after, code_only(edit['before']), edit['count']) + marker + helper
            else:
                if normalized.count(after) != 1:
                    raise ValueError('Compiled display edit inverse missing: '+edit['kind'])
                normalized = normalized.replace(after, code_only(edit['before']), 1)
            restored = normalized
        recovered = copy.deepcopy(compiled)
        recovered.prefix = recovered.prefix.replace(recovered.body(), restored, 1)
        if code_only(canonical(recovered)) != code_only(canonical(original)):
            raise ValueError('Compiled full V10/source body inverse differs')
        if chunks(member['output'])['RTS0'] != chunks(member['sourceCache'])['RTS0']:
            raise ValueError('Display root changed')
        if any(sig_rows(compiled, stage) != sig_rows(original, stage) for stage in ['input', 'output']):
            raise ValueError('Display varying/native signature changed')
        if metadata_tree(compiled, compiled.resource_root()) != metadata_tree(original, original.resource_root()):
            raise ValueError('Display native resources changed')
        marker = 'br label %xy_identity_guard' if member['operation'] == 'pixel' else 'br label %xy_stretch_entry'
        native, helper = code_only(body).split(marker, 1)
        if member['operation'] == 'pixel':
            if any('i1 false)' not in line for line in native.splitlines() if '@dx.op.discard(' in line):
                raise ValueError('Private Forward donor still rejects source pixels')
            if helper.count('@dx.op.discard(') != proof['sourceHelperDiscardCount']:
                raise ValueError('Source helper clipping was changed')
        discard_count = sum(e.get('count', 1) for e in proof['edits'] if e['kind'] == 'donorDiscardFalse')
        donor_discard_sites += discard_count
        programs.append(dict(family=member['family'], privateName=member['privateName'], operation=member['operation'],
            input=member['input'], reference=member['reference'], output=member['output'], sha256=sha(member['output']),
            fullCompiledInstructionInverseExact=True, nativeRootExact=True, nativeInterfaceExact=True,
            nativeResourcesExact=True, sourceHelperDiscardCount=proof['sourceHelperDiscardCount'],
            donorDiscardSitesDisabled=discard_count, identityDecoder='round_ne(key*1024)/1024'))
    if len(programs) != recipe['expectedPrograms'] or donor_discard_sites != recipe['expectedNativeDiscardSites']:
        raise ValueError('Actual display repair coverage differs')
    save(Path(plan_path).parent/'verified.json', dict(schema=SCHEMA,
        state='NATIVE_STATIC_PASS_GAMEPLAY_PENDING', programs=programs,
        donorDiscardSitesDisabled=donor_discard_sites, gameplay=False,
        boundary='Static compiled ABI/math repair; actual native packet and visual appearance remain unobserved.'))
    print('PRIVATE_DISPLAY_CONTRACT_STATIC_PASS', len(programs), 'nativeDiscardSites', donor_discard_sites)

if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('mode', choices=['prepare', 'verify'])
    parser.add_argument('input')
    args = parser.parse_args()
    (prepare if args.mode == 'prepare' else verify)(args.input)
