"""Derive HKS hunks and verify replay and idempotence against the edited script."""
import difflib, hashlib, json, sys, tempfile
from pathlib import Path

sys.stdout.reconfigure(encoding='utf-8')
P = Path(__file__).resolve().parents[3]; M = Path(__file__).resolve().parent; W = M.parent
sys.path.insert(0, str(P / 'tools/EldenNR-ComponentReplay'))
from text_audio_batch import hks_batch, load_module, normalized, token_matches  # noqa: E402

HKS = 'action/script/c0000.hks'
parser = load_module('r4_hks_parser', P / 'tools/HksSemanticAdapter/HksSemanticAdapter.py')
base_path = M / 'before' / HKS
after_path = M / 'after' / HKS
sha = lambda b: hashlib.sha256(b).hexdigest()
assert sha(base_path.read_bytes()).startswith('634a44ba') and sha(after_path.read_bytes()).startswith('9a64874e')
base = base_path.read_bytes().decode('utf-8-sig'); after = after_path.read_bytes().decode('utf-8-sig')
tb = parser.lex_hks(base); db, _ = parser.parse_function_declarations(tb, parser.validate_source_blocks(tb))
top_b = [x for x in db if x['parentFunctionId'] is None]
braw = base.splitlines(keepends=True); araw = after.splitlines(keepends=True)
bl = [l.rstrip('\r\n') for l in braw]; al = [l.rstrip('\r\n') for l in araw]
eol = lambda raw: raw[len(raw.rstrip('\r\n')):]
line_start = [0]
for raw in braw:
    line_start.append(line_start[-1] + len(raw))


def owner_of(line_no):
    if not 0 <= line_no < len(bl) or not bl[line_no].strip():
        return None
    pos = line_start[line_no] + len(bl[line_no]) - len(bl[line_no].lstrip())
    fs = [x for x in top_b if x['start'] <= pos < x['end']]
    return fs[0]['name'] if len(fs) == 1 else None


ops = [o for o in difflib.SequenceMatcher(None, bl, al, autojunk=False).get_opcodes() if o[0] != 'equal']
def key(o):   # 插在两个函数之间（前一行不属于同一函数）的算顶层，不和后一个函数里的改动并组
    if o[1] == o[2]:
        return owner_of(o[1]) if owner_of(o[1] - 1) == owner_of(o[1]) else 'TOP'
    return owner_of(o[1])


groups = []
for o in ops:
    if groups and o[1] - groups[-1][-1][2] <= 6 and key(o) == key(groups[-1][-1]):
        groups[-1].append(o)
    else:
        groups.append([o])
ta = parser.lex_hks(after); da, _ = parser.parse_function_declarations(ta, parser.validate_source_blocks(ta))


def hits(tokens, decls, text, owner):
    want = normalized(parser.lex_hks(text))
    return sum(1 for i in token_matches(tokens, want) if (o := parser.enclosing_function(decls, i)) is not None and decls[o].get('name') == owner)


def make_after(i1, i2, j1, j2, cut):
    parts = []
    for tag, a1, a2, b1, b2 in difflib.SequenceMatcher(None, bl[i1:i2], al[j1:j2], autojunk=False).get_opcodes():
        if tag == 'equal':
            parts += braw[i1 + a1:i1 + a2]
        else:
            e = eol(braw[i1 + a1 - 1]) if a1 else eol(braw[i1])
            parts += [x + e for x in al[j1 + b1:j1 + b2]]
    aft = ''.join(parts).rstrip('\r\n')
    assert aft[:cut] == ''.join(braw[i1:i2])[:cut]
    return aft[cut:]


hunks, top_level = [], []
for g in groups:
    found = None
    for ctx in range(1, 16):
        for b, c in ((ctx, ctx), (ctx, 0)):
            i1, i2 = g[0][1] - b, g[-1][2] + c
            j1, j2 = g[0][3] - b, g[-1][4] + c
            owner = owner_of(i1)
            if owner is None or (c and owner_of(i2 - 1) != owner):
                continue
            if not c and any(owner_of(k) not in (owner, None) for k in range(i1, g[-1][2])):
                continue
            before = ''.join(braw[i1:i2]).rstrip('\r\n')
            # hks_batch 按首个 token 所在函数认 owner；函数头那行的 `function` 关键字不算在函数里，从函数名开始
            head = bl[i1][:len(bl[i1]) - len(bl[i1].lstrip())] + 'function '
            cut = len(head) if before.startswith(head) else 0
            before = before[cut:]
            aft = make_after(i1, i2, j1, j2, cut)
            # 照 hks_batch 的判法（先找 after 再找 before）：before 在底的所属函数里恰好一次；after 在结果里恰好一次、底里没有
            if (hits(tb, db, before, owner) == 1 and hits(tb, db, aft, owner) == 0
                    and hits(ta, da, aft, owner) == 1):
                found = (i1, i2, j1, j2, owner, before, c, cut, aft)
                break
        if found:
            break
    assert found, ('no unique context', g)
    i1, i2, j1, j2, owner, before, c, cut, aft = found
    n = sum(1 for h in hunks if h['owner'].split('/')[0] == owner)
    hunks.append({'owner': f'{owner}/r4/{n}', 'before': before, 'after': aft})
    if not c:
        top_level.append(f'{owner}/r4/{n}')
print('hunks', len(hunks), 'functions', len({h['owner'].split('/')[0] for h in hunks}), '| top-level inserts after', top_level)

changes = [{'operationId': 'r4-hks', 'kind': 'HKS_HUNKS', 'unit': 'r4-combo', 'spec': {'hunks': hunks}}]
tasks = [{'componentId': 'combined-effects', 'componentRoot': str(W), 'physicalPath': HKS, 'kind': c['kind'], 'spec': c['spec']}
         for c in changes]
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    r1 = hks_batch(P, {'tasks': tasks}, base_path, tmp / 'out.hks', False)
    assert r1['status'] == 'APPLIED', r1
    out_raw = (tmp / 'out.hks').read_bytes()
    r2 = hks_batch(P, {'tasks': tasks}, tmp / 'out.hks', tmp / 'unused.hks', True)
    assert r2['status'] == 'CHECKED' and r2['applied'] == 0, r2
out = out_raw.decode('utf-8-sig')
same = normalized(parser.lex_hks(out)) == normalized(parser.lex_hks(after))
print('apply', {k: r1[k] for k in ('status', 'applied', 'reused')}, '| recheck', {k: r2[k] for k in ('status', 'applied', 'reused')},
      '| token-equal to v8', same, '| byte-equal', out_raw == after_path.read_bytes(), '| out', sha(out_raw)[:8])
assert same
(M / 'hks-after-recipe.hks').write_bytes(out_raw)
(M / 'hks-changes.json').write_text(json.dumps(changes, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
print('HKS_RECIPE_PASS', len(hunks), 'hunks')
