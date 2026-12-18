# Apply tree changes first, then relic changes. Normalize to LF during merge.


# 树在同一行加了逻辑 → 用树的逻辑＋主线的缓存写法。
import hashlib, json, subprocess
from pathlib import Path
W = Path(__file__).resolve().parent.parent
H = W / 'hks'
d = {x['rel']: x for x in json.load(open(W / 'files.json', encoding='utf-8'))}['action/script/c0000.hks']
RELIC = W / 'inputs/relic/c0000.hks'
H.mkdir(exist_ok=True)
def lf(p): return Path(p).read_bytes().replace(b'\r\n', b'\n')
src = {'base': lf(d['base269']), 'tree': lf(d['tree']), 'beta10': lf(d['beta10']), 'relic': lf(RELIC)}
assert hashlib.sha256(Path(d['beta10']).read_bytes()).hexdigest().startswith('287583ad')
for k, v in src.items(): (H / f'{k}.lf.hks').write_bytes(v)

def merge(ours, base, theirs, labels):
    r = subprocess.run(['git', 'merge-file', '-p', '-L', labels[0], '-L', 'base', '-L', labels[1], str(H / ours), str(H / base), str(H / theirs)], capture_output=True)
    return r.returncode, r.stdout

rc, t1 = merge('beta10.lf.hks', 'base.lf.hks', 'tree.lf.hks', ('beta10', 'tree'))
t = t1.decode('utf-8')
FIX = [
    ('    if (NRFC_HERO or env(GetHeroID)) ~= HERO_SPEED then\n        return FALSE\n',
     '    local flow = FALSE\n    if env(GetHeroID) ~= HERO_SPEED then\n',
     '    local flow = FALSE\n    if (NRFC_HERO or env(GetHeroID)) ~= HERO_SPEED then\n'),
    ('        if (NRFC_HERO or env(GetHeroID)) == HERO_SPEED then\n',
     '        if env(GetHeroID) == HERO_SPEED or NCUTNodeOn(1260267) == TRUE then   -- NightCurse 不息之舞 (v63): the Duchess\'s dodge combo\n',
     '        if (NRFC_HERO or env(GetHeroID)) == HERO_SPEED or NCUTNodeOn(1260267) == TRUE then   -- NightCurse 不息之舞 (v63): the Duchess\'s dodge combo\n'),
    ('    if (NRFC_COM or env(IsCOMPlayer)) == TRUE or (NRFC_ROLE or env(9901)) ~= 1 then owner = FALSE end\n',
     '    if env(IsCOMPlayer) == TRUE or env(9901) ~= 1 then owner = FALSE end\n',
     '    if (NRFC_COM or env(IsCOMPlayer)) == TRUE or (NRFC_ROLE or env(9901)) ~= 1 then owner = FALSE end\n'),
]
n = 0
while '<<<<<<< beta10\n' in t:
    a = t.index('<<<<<<< beta10\n'); m = t.index('=======\n', a); b = t.index('>>>>>>> tree\n', m)
    ours, theirs = t[a + len('<<<<<<< beta10\n'):m], t[m + len('=======\n'):b]
    for o, th_head, new_head in FIX:
        if ours == o and theirs.startswith(th_head):
            t = t[:a] + new_head + theirs[len(th_head):] + t[b + len('>>>>>>> tree\n'):]; n += 1; break
    else:
        raise SystemExit(f'unresolved conflict at {t.count(chr(10), 0, a) + 1}')
assert n == 3 and '=======\n' not in t and '>>>>>>>' not in t, n
(H / 'tree-on-beta10.lf.hks').write_bytes(t.encode('utf-8'))
rc, t2 = merge('tree-on-beta10.lf.hks', 'beta10.lf.hks', 'relic.lf.hks', ('tree', 'relic'))
assert rc == 0, ('relic layer conflicts', rc)
out = t2.replace(b'\n', b'\r\n')
(H / 'c0000.hks').write_bytes(out)
print('conflicts fixed', n, 'out', hashlib.sha256(out).hexdigest()[:8], len(out))
