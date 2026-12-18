"""Restore an authored scalar varying missing from a velocity vertex program.

Only straight-line DXIL is admitted. Existing input/resource leaves must match
by semantic/binding and layout. The source scalar's exact expression DAG is
reused or copied; no approximation, constant substitution, or material rewrite.
Original velocity instructions are recoverable by removing the appended block.
The compiled result is compared to both source programs and SDK validated by
the caller. This is a shader-interface proof, not gameplay acceptance.
"""
from __future__ import annotations
import argparse, hashlib, json, math, re
from pathlib import Path
from combined_pass import effective, load, save, sha, module, signature, SYM
from build_burn_ir import Module, intval, chunks
from port_nr_buffers import material_body_contract, target_sdk_validator

TOKEN = re.compile(SYM)
HANDLE = re.compile(r'call %dx\.types\.Handle @dx\.op\.createHandle\(i32 57, i8 ([0-3]), i32 (\d+), i32 (\d+), i1 (false|true)\)')
INPUT = re.compile(r'call (float|i32) @dx\.op\.loadInput\.(f32|i32)\(i32 4, i32 (\d+), i32 (\d+), i8 (\d+), i32 undef\)')
PURE = frozenset('fadd fsub fmul fdiv fcmp icmp add sub mul shl lshr ashr and or xor select bitcast zext sext trunc uitofp sitofp fptoui fptosi extractvalue'.split())
DXPURE = frozenset('unary.f32 binary.f32 tertiary.f32 dot2.f32 dot3.f32 dot4.f32 cbufferLoadLegacy.f32 cbufferLoadLegacy.i32 bufferLoad.f32 bufferLoad.i32'.split())

def clean(line: str) -> str:
    return line.split(';', 1)[0].strip()

def straight(m: Module) -> None:
    b = m.body()
    if b.count('ret void') != 1 or re.search(r'^\s*(?:br|switch|invoke|unreachable|indirectbr)\b|=\s*(?:phi|alloca|load)\b', b, re.M):
        raise ValueError('Scalar supplementation requires one straight-line vertex block')

def sig_contract(m: Module, stage: str) -> dict:
    return {repr(k): [a[2], a[3], a[5], *a[6:10]] for k, a in signature(m, stage).items()}

class Graph:
    def __init__(self, m: Module):
        straight(m)
        self.m = m
        pairs = re.findall(r'^\s*(' + SYM + r') = (.+)$', m.body(), re.M)
        self.defs = {k: clean(v) for k, v in pairs}
        self.comments = {k: ('  ;'+v.split(';',1)[1]) if ';' in v else '' for k,v in pairs}
        if len(pairs) != len(self.defs):
            raise ValueError('Repeated SSA definitions')
        self.types = set(re.findall(r'^(' + SYM + r') = type\b', m.prefix, re.M))
        self.inputs = {intval(a[0]): (k, a) for k, a in signature(m, 'input').items()}
        self.cache: dict[str, str] = {}
        self.active: set[str] = set()

    def metadata(self, atom: str, depth: int = 0):
        if not re.fullmatch(r'!\d+', atom):
            return atom
        if depth > 20:
            raise ValueError('Resource metadata depth exceeded')
        return [self.metadata(x, depth + 1) for x in self.m.items(atom)]

    def resource(self, cls: int, ident: int):
        root = self.m.items(self.m.resource_root())[cls]
        if root == 'null':
            raise ValueError('Handle refers to missing resource group')
        rows = [self.m.items(r) for r in self.m.items(root)]
        found = [r for r in rows if intval(r[0]) == ident]
        if len(found) != 1:
            raise ValueError('Handle resource range not uniquely declared')
        a = found[0]
        # IDs and reflection names may differ. Register space, extent, size,
        # resource kind and annotation payload must remain exactly the same.
        return [cls, *[self.metadata(x) for x in a[3:]]]

    def fingerprint(self, name: str) -> str:
        if name in self.cache:
            return self.cache[name]
        if name in self.types:
            return 'TYPE:' + name
        if name not in self.defs:
            raise ValueError('Unknown SSA operand ' + name)
        if name in self.active or len(self.active) > 800:
            raise ValueError('Cyclic or excessive scalar expression')
        self.active.add(name)
        rhs = self.defs[name]
        h, i = HANDLE.fullmatch(rhs), INPUT.fullmatch(rhs)
        if h:
            cls, ident, binding, uniform = int(h[1]), int(h[2]), int(h[3]), h[4]
            data = ['handle', self.resource(cls, ident), binding, uniform]
        elif i:
            key, a = self.inputs[int(i[3])]
            data = ['input', key, a[2], a[3], a[5], a[6:8], i[1], i[2], int(i[4]), int(i[5])]
        else:
            if rhs.startswith('call '):
                fn = re.search(r'@dx\.op\.([A-Za-z0-9_.]+)\(', rhs)
                if not fn or fn[1] not in DXPURE:
                    raise ValueError('Unreviewed scalar expression call: ' + rhs)
            elif rhs.split()[0] not in PURE:
                raise ValueError('Unreviewed scalar expression operation: ' + rhs)
            if re.search(r'!\d+', rhs):
                raise ValueError('Scalar expression has unreviewed instruction metadata')
            data = TOKEN.sub(lambda v: '<' + self.fingerprint(v[0]) + '>', rhs)
        value = hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()
        self.active.remove(name)
        self.cache[name] = value
        return value

    def value(self, atom: str) -> str:
        return self.fingerprint(atom) if atom.startswith('%') else 'CONSTANT:' + atom

def scalar_value(m: Module, key: tuple) -> str:
    straight(m)
    a = signature(m, 'output').get(key)
    if a is None or a[2] != 'i8 9' or a[6:8] != ['i32 1', 'i8 1']:
        raise ValueError('Source is not one float scalar varying')
    ident = intval(a[0])
    stores = []
    for raw in m.body().splitlines():
        line = clean(raw)
        if not re.search(r'@dx.op.storeOutput\.\w+\(i32 5, i32 ' + str(ident) + r',', line):
            continue
        v = re.fullmatch(r'call void @dx.op.storeOutput.f32\(i32 5, i32 ' + str(ident) + r', i32 0, i8 0, float ([^)]+)\)', line)
        if v is None:
            raise ValueError('Unsupported scalar output store')
        stores.append(v[1])
    if not stores:
        raise ValueError('Scalar declaration has no actual writer')
    # All stores belong to the sole straight-line block. Earlier stores are
    # overwritten; retain the final value rather than its initialization.
    return stores[-1]

def view_state(m: Module):
    ref = m.items('!dx.viewIdState')[0]
    v = [int(x) & 0xffffffff for x in re.findall(r'i32 (-?\d+)', m.md[ref])]
    if len(v) < 2:
        raise ValueError('ViewID state missing')
    ni, no = v[:2]
    words = (no + 31) // 32
    if not 0 < ni <= 128 or not 0 < no <= 128 or len(v) != 2 + ni * words:
        raise ValueError('Unreviewed vertex ViewID dependency representation')
    return ref, ni, no, [v[2 + i * words:2 + (i + 1) * words] for i in range(ni)]

def supplement(target: Module, source: Module, key: tuple, output_row: int) -> dict:
    tg, sg = Graph(target), Graph(source)
    before = target.body()
    if '%nr_vary_' in before:
        raise ValueError('Reserved scalar SSA prefix already present')
    ts = signature(target, 'output')
    if key in ts:
        raise ValueError('Scalar is already supplied')
    if not 0 <= output_row < 32 or any(intval(a[8]) <= output_row < intval(a[8]) + intval(a[6]) for a in ts.values()):
        raise ValueError('Scalar output row is occupied or outside capacity')
    by_fp = {}
    for name in tg.defs:
        by_fp.setdefault(tg.fingerprint(name), name)
    added: list[str] = []
    remap = {}
    def copy_value(atom):
        if atom in sg.types:
            if atom not in tg.types:
                raise ValueError('Missing target DXIL value type ' + atom)
            return atom
        if atom in remap:
            return remap[atom]
        fp = sg.fingerprint(atom)
        if fp in by_fp:
            remap[atom] = by_fp[fp]
            return remap[atom]
        rhs = sg.defs[atom]
        if HANDLE.fullmatch(rhs) or INPUT.fullmatch(rhs):
            raise ValueError('Scalar needs an unmatched input or resource leaf')
        rhs = TOKEN.sub(lambda v: copy_value(v[0]), rhs)
        functions = re.findall(r'(@dx\.op\.[A-Za-z0-9_.]+)\(', rhs)
        for function in functions:
            if re.search(r'^declare .+' + re.escape(function) + r'\(', target.prefix, re.M):
                continue
            declarations=re.findall(r'^declare .+'+re.escape(function)+r'\([^\n]+$',source.prefix,re.M)
            if len(declarations)!=1:raise ValueError('Source pure operation declaration is not unique')
            declaration=declarations[0]
            if any(v not in tg.types for v in TOKEN.findall(declaration)):
                raise ValueError('Missing target declaration value type')
            attrs={m[1]:m[2] for m in re.finditer(r'^attributes #(\d+) = (.+)$',target.prefix,re.M)}
            source_attrs={m[1]:m[2] for m in re.finditer(r'^attributes #(\d+) = (.+)$',source.prefix,re.M)}
            for ident in set(re.findall(r'#(\d+)',declaration)):
                original=source_attrs[ident]
                matched=next((i for i,v in attrs.items() if v==original),None)
                if matched is None:
                    matched=str(max(map(int,attrs),default=-1)+1);attrs[matched]=original
                    target.prefix+='\nattributes #'+matched+' = '+original+'\n'
                declaration=re.sub(r'#'+ident+r'(?!\d)',lambda _:'#'+matched,declaration)
            target.prefix+='\n'+declaration+'\n'
        name = '%nr_vary_' + str(len(added))
        added.append('  ' + name + ' = ' + rhs + sg.comments[atom] + '\n')
        remap[atom] = name
        return name
    source_atom = scalar_value(source, key)
    value = copy_value(source_atom) if source_atom.startswith('%') else source_atom
    _, target_out = target.signature()
    ids = sorted(intval(a[0]) for a in ts.values())
    if ids != list(range(len(ids))):
        raise ValueError('Non-contiguous source signature IDs')
    new_id = len(ids)
    _, source_out = source.signature()
    src = next(r for r in source.items(source_out) if source.semantic(r) == key)
    ref = target.imp(source, src)
    a = list(target.items(ref)); a[0] = 'i32 ' + str(new_id); a[8] = 'i32 ' + str(output_row); a[9] = 'i8 0'
    target.set(ref, a); target.set(target_out, target.items(target_out) + [ref])
    tr, ni, no, masks = view_state(target)
    _, sni, sno, smasks = view_state(source)
    source_a = signature(source, 'output')[key]
    old_bit = intval(source_a[8]) * 4 + intval(source_a[9])
    new_bit = output_row * 4
    nno = max(no, new_bit + 1); nw = (nno + 31) // 32
    for row in masks:
        row.extend([0] * (nw - len(row)))
    ti = signature(target, 'input')
    mapped_inputs = set()
    for semantic, sa in signature(source, 'input').items():
        ta = ti.get(semantic)
        if ta is None or sa[2] != ta[2] or sa[6:8] != ta[6:8] or intval(sa[6]) != 1:
            raise ValueError('Scalar dependency input semantic differs')
        src_lane = intval(sa[8]) * 4 + intval(sa[9]); dst_lane = intval(ta[8]) * 4 + intval(ta[9])
        for c in range(intval(sa[7])):
            if src_lane + c >= sni:
                continue
            mapped_inputs.add(src_lane + c)
            if (smasks[src_lane+c][old_bit // 32] >> (old_bit % 32)) & 1:
                if dst_lane+c >= ni:
                    raise ValueError('Scalar dependency exceeds target input state')
                masks[dst_lane+c][new_bit // 32] |= 1 << (new_bit % 32)
    if any(((smasks[i][old_bit//32] >> (old_bit%32)) & 1) and i not in mapped_inputs for i in range(sni)):
        raise ValueError('Source scalar has an unmapped input dependency')
    values = [ni, nno] + [v for row in masks for v in row]
    target.md[tr] = '!{[' + str(len(values)) + ' x i32] [' + ', '.join('i32 ' + str(v) for v in values) + ']}'
    added.append('  call void @dx.op.storeOutput.f32(i32 5, i32 ' + str(new_id) + ', i32 0, i8 0, float ' + value + ')  ; StoreOutput(outputSigId,rowIndex,colIndex,value)\n')
    code = ''.join(added)
    exit_text = '  ret void\n}'
    if target.prefix.count(exit_text) != 1:
        raise ValueError('Target exit shape changed')
    target.prefix = target.prefix.replace(exit_text, code + exit_text, 1)
    if target.body().replace(code, '', 1) != before:
        raise ValueError('Original velocity body changed')
    if Graph(target).value(scalar_value(target, key)) != sg.value(source_atom):
        raise ValueError('Supplemented scalar is not the author expression')
    return dict(semantic=[key[0], list(key[1])], outputRow=output_row, outputId=new_id,
                copiedOperations=len(added)-1, code=code, expressionDigest=sg.value(source_atom),
                originalVelocityBodyExact=True, viewIdDependenciesMappedBySemantic=True)

def prepare(inputs: Path, plans: list[Path], out: Path):
    inv = load(inputs); programs = effective(inv, plans); needed = {}
    for (bundle, name), p in programs.items():
        if not re.search(r'_Gbuf(?:_\[A\])?\.ppo$', name):
            continue
        vv = [v for (b,n),v in programs.items() if b == bundle and re.search(r'_Velo(?:_Skin)?(?:@\[cl\])?\.vpo$', n)]
        for key, a in signature(module(p['main']), 'input').items():
            if key[0] == '!"SV_IsFrontFace"':
                continue
            vals = [signature(module(v['main']), 'output').get(key) for v in vv]
            if any(v is None for v in vals):
                if not vals or not all(v is None for v in vals):
                    raise ValueError('Inconsistent missing vertex semantic')
                needed.setdefault(bundle, set()).add(key)
    out.mkdir(parents=True, exist_ok=True); compiled = {}; overrides = []
    for bundle, keys in needed.items():
        if len(keys) != 1:
            raise ValueError('Only one missing authored scalar per bundle is supported')
        key = next(iter(keys))
        vertices = [(n,p) for (b,n),p in programs.items() if b==bundle and re.search(r'_Velo(?:_Skin)?(?:@\[cl\])?\.vpo$', n)]
        row = max(intval(a[8]) + intval(a[6]) for _,p in vertices for a in signature(module(p['main']),'output').values())
        for name, velocity in vertices:
            material = programs[(bundle, name.replace('_Velo', '_Gbuf'))]
            m = module(velocity['main']); old = material_body_contract(m)
            detail = supplement(m, module(material['main']), key, row)
            target_sdk_validator(m)
            reverse = Module(m.output()); reverse.prefix = reverse.prefix.replace(detail['code'], '', 1)
            if material_body_contract(reverse) != old:
                raise ValueError('Vertex material supplementation inverse failed')
            text = m.output(); digest = hashlib.sha256(text.encode()).hexdigest()
            folder = out / 'programs' / digest; folder.mkdir(parents=True, exist_ok=True)
            ir = folder / 'supplement.ll'
            if ir.exists() and ir.read_text(encoding='utf-8') != text:
                raise ValueError('Existing supplemented vertex differs')
            ir.write_text(text, encoding='utf-8')
            output = folder / 'supplement.vpo'
            compiled.setdefault(digest, dict(key=digest, ir=str(ir), irSha256=sha(ir), output=str(output),
                source=velocity['path'], sourceSha256=velocity['sha256'], sourceMain=velocity['main'],
                material=material['path'], materialSha256=material['sha256'], materialMain=material['main'],
                rootSignature=velocity['row']['rootSignature'], detail=detail))
            overrides.append(dict(bundle=bundle, program=name, key=digest, path=str(output)))
    result = dict(schema='ShaderAdapter.VertexMaterialVarying.v1', inputs=str(inputs), inputsSha256=sha(inputs),
                  compile=list(compiled.values()), overrides=overrides, gameplay='NOT_TESTED')
    save(out / 'vertex-supplement-plan.json', result)
    print('VERTEX_SUPPLEMENT_PLANNED variants=' + str(len(overrides)) + ' unique=' + str(len(compiled)), flush=True)

def verify(item):
    for p,h in [('ir','irSha256'), ('source','sourceSha256'), ('material','materialSha256')]:
        if sha(item[p]) != item[h]:
            raise ValueError('Supplement input changed: ' + p)
    expected = module(item['ir']); actual = module(item['output']+'.txt'); original = module(item['sourceMain'])
    if material_body_contract(expected) != material_body_contract(actual):
        raise ValueError('Compiled scalar/velocity instructions differ')
    inverse = Module(actual.output()); code = item['detail']['code']
    if inverse.prefix.count(code) != 1:
        raise ValueError('Added scalar block cannot be uniquely removed')
    inverse.prefix = inverse.prefix.replace(code, '', 1)
    if material_body_contract(inverse) != material_body_contract(original):
        raise ValueError('Original velocity instructions not recovered')
    k = item['detail']['semantic']; key = (k[0], tuple(k[1]))
    g = Graph(actual); material = module(item['materialMain'])
    if g.value(scalar_value(actual,key)) != Graph(material).value(scalar_value(material,key)):
        raise ValueError('Compiled scalar expression differs from authored material producer')
    if sig_contract(actual,'input') != sig_contract(original,'input'):
        raise ValueError('Original vertex input layout changed')
    a = sig_contract(actual,'output'); a.pop(repr(key))
    if a != sig_contract(original,'output'):
        raise ValueError('Original vertex outputs changed')
    if chunks(item['source']).get('RTS0') != chunks(item['output']).get('RTS0'):
        raise ValueError('Vertex root signature changed')
    if view_state(actual)[1:] != view_state(expected)[1:]:
        raise ValueError('Compiled ViewID dependencies differ')
    return dict(status='STATIC_VERTEX_MATERIAL_VARYING_VERIFIED', key=item['key'], path=item['output'],
                sha256=sha(item['output']), materialSourceSha256=item['materialSha256'],
                velocitySourceSha256=item['sourceSha256'], originalVelocityInverseExact=True,
                scalarExpressionMatchesAuthor=True, gameplay='NOT_TESTED')

def main():
    p=argparse.ArgumentParser(description=__doc__); sub=p.add_subparsers(dest='command',required=True)
    a=sub.add_parser('prepare'); a.add_argument('--inputs',type=Path,required=True); a.add_argument('--plan',type=Path,action='append',required=True); a.add_argument('--out',type=Path,required=True)
    a=sub.add_parser('verify'); a.add_argument('--plan',type=Path,required=True); a.add_argument('--key',required=True); a.add_argument('--out',type=Path,required=True)
    a=p.parse_args()
    if a.command=='prepare': prepare(a.inputs,a.plan,a.out)
    else:
        items=[r for r in load(a.plan)['compile'] if r['key']==a.key]
        if len(items)!=1: raise ValueError('Expected one vertex work item')
        save(a.out,verify(items[0])); print('VERTEX_MATERIAL_VARYING_VERIFIED '+a.key,flush=True)
if __name__=='__main__': main()
