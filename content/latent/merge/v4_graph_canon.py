# 两份行为图 c0000.hkx 的语义比对：从 hkRootLevelContainer 起按字段顺序广度优先遍历指针，对象按遇到顺序重新编号，
# 再逐个比类型和字段（指针换成新编号）。存储顺序不同、内容相同 → SAME。
# usage: py -3.14 -B scripts/v4_graph_canon.py <a.hkx 或 behbnd 所在 overlay 目录> <b...> [tagA] [tagB]
import sys, json, hashlib
from collections import deque
from pathlib import Path
W = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from graph_reader import extract, graph

def hkx(arg, tag):
    p = Path(arg)
    return p if p.suffix == '.hkx' else extract(p, tag)

def canon(path):
    t = graph(path)
    root = next(t.find_items('hkRootLevelContainer'))
    ids = {root: 0}; q = deque([root]); out = []; deep = 0
    def rw(v):
        nonlocal deep
        if isinstance(v, tuple) and len(v) == 2 and v[0] == 'ptr':
            p = v[1]
            if not p: return None
            if p not in ids: ids[p] = len(ids); q.append(p)
            return ['P', ids[p]]
        if isinstance(v, dict): return {k: rw(x) for k, x in v.items()}
        if isinstance(v, list): return [rw(x) for x in v]
        if isinstance(v, str) and (v == '<deep>' or v.startswith('<array ') or v.startswith('<err')): deep += 1
        return v
    while q:
        i = q.popleft(); typ, val = t.obj(i)
        out.append(json.dumps([typ.name, rw(val)], sort_keys=True, default=repr))
    return out, deep

a, b = sys.argv[1], sys.argv[2]
ta = sys.argv[3] if len(sys.argv) > 3 else 'canonA'; tb = sys.argv[4] if len(sys.argv) > 4 else 'canonB'
ca, da = canon(hkx(a, ta)); cb, db = canon(hkx(b, tb))
h = lambda c: hashlib.sha256('\n'.join(c).encode()).hexdigest()[:16]
print('A objects', len(ca), 'truncated', da, 'canon', h(ca))
print('B objects', len(cb), 'truncated', db, 'canon', h(cb))
if ca == cb:
    print('SAME')
else:
    n = 0
    for k, (x, y) in enumerate(zip(ca, cb)):
        if x != y:
            print('DIFF at', k); print(' A', x[:400]); print(' B', y[:400]); n += 1
            if n >= 3: break
    if len(ca) != len(cb): print('LEN', len(ca), len(cb))
    print('DIFFERENT')
