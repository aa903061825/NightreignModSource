import sys, collections
sys.path.insert(0, str(__import__('pathlib').Path(__file__).parent))
import tcache
MIN_GAP = 0.2   # windows that start closer than this to the previous kept one share its wave
def windows(a):
    starts = sorted({s for (t, s, e, h) in a['ev'] if t == 1})
    kept = []
    for s in starts:
        if not kept or s - kept[-1] >= MIN_GAP:
            kept.append(s)
    return kept
def targets(d):
    out = {}          # member -> {anim: [t0...]}
    stubs = []        # (member, anim, imported global id)
    kinds = collections.Counter()
    for m, anims in d['docs'].items():
        pick = {}
        for base in (30000, 32000):
            r1 = [i for i in anims if base <= i < base + 100 and i % 10 == 0]
            if r1:
                pick[max(r1)] = 'finisher'
        for i in anims:
            if 30500 <= i < 30600 or 32500 <= i < 32600:
                pick[i] = 'heavy'
            if i in (30700, 32700):
                pick[i] = 'counter'
        for i, k in pick.items():
            a = anims[i]
            if a['type'] != 'Standard':
                stubs.append((m, i, a['imp'], k))
                continue
            w = windows(a)
            if w:
                out.setdefault(m, {})[i] = w
                kinds[k] += 1
    return out, stubs, kinds
if __name__ == '__main__':
    sys.stdout.reconfigure(encoding='utf-8')
    d = tcache.load()
    out, stubs, kinds = targets(d)
    nev = sum(len(w) for m in out.values() for w in m.values())
    print('members', len(out), 'anims', sum(len(v) for v in out.values()), 'windows', nev, dict(kinds))
    hist = collections.Counter(len(w) for m in out.values() for w in m.values())
    print('windows/anim', sorted(hist.items()))
    late = [(m, i, w) for m, v in out.items() for i, w in v.items() if max(w) > 2.5]
    print('late', len(late), late[:5])
    print('stubs', len(stubs), stubs[:8])
    # stub targets edited?
    edited = {(m, i) for m, v in out.items() for i in v}
    names = set(d['docs'])
    bad = []
    for m, i, imp, k in stubs:
        if imp is None or imp < 0: bad.append((m, i, imp, k)); continue
        tm = next((c for c in (f'a{imp // 1000000}.tae', f'a{imp // 1000000:02d}.tae', f'a{imp // 1000000:03d}.tae') if c in names), None)
        if (tm, imp % 1000000) not in edited: bad.append((m, i, imp, k, tm))
    print('stubs importing unedited', len(bad), bad[:10])
