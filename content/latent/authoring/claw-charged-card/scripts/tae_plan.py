"""tae_plan.py: tae/plan.json = what a318 gets. New: 500025 / 500026 = 火焰追斩 (a900 950022 / 950023), 500027 = the purple one (500024), each with a hit tagged 100, the affixes' twelve events and the weapons' own.
Added to the first slash of 连翻重斩 (500020, 500023, its landing 500031): the weapons' own only (the affixes are there already)."""
import json, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent)); from ids import *
sys.stdout.reconfigure(encoding='utf-8'); W = Path(__file__).resolve().parents[1]; D = json.loads((W / 'tae/donors.json').read_text('utf-8')); CH = 'a25:30500'; SK = 'a900:950022'
i32 = lambda x: int(x & 0xffffffff).to_bytes(4, 'little').hex(); u16 = lambda x: int(x).to_bytes(2, 'little').hex(); judge = lambda e: int.from_bytes(bytes.fromhex(e['h'][16:24]), 'little'); r60 = lambda x: 100. if x > 99 else round(round(x * 60) / 60, 6)
FIRE = next(e for e in D[SK]['events'] if e['t'] == 2 and judge(e) == 3999)
AFFIX = [e for e in D[CH]['events'] if e['t'] == 2 and e['s'] > 1.3 and judge(e) in (9000, 9010, 9020, 9030, 9050, 9060, 9070, 9071, 9072, 9080)]; assert len(AFFIX) == 12
ev = lambda d, e, s=None, t=None, h=None: dict(d=d, i=e['i'], s=e['s'] if s is None else r60(s), e=e['e'] if t is None else r60(t), h=h)
def shot(j, dmy, state, s): h = FIRE['h']; return ev(SK, FIRE, s, s + .0333, i32(dmy) + h[8:16] + i32(6000 + j) + h[24:28] + u16(state) + h[32:])
def weapons(at):
    """the weapons' own charged effects, all behind the card; `at` = when the blade is in front of him"""
    return [shot(j, d, HAS2 if two else HAS, at + n * .0333) for j, (d, two) in SLOT.items() for n in range(4 if j == 27 else 1)]
def follow(num, d, blow, front):
    E = D[d]['events']; hit = [e for e in E if e['t'] == 1 and judge(e) == 6016]; assert len(hit) == 1 and abs(hit[0]['s'] - blow) < .01, (d, hit)
    L = [ev(d, e, h=e['h'][:16] + i32(6000 + HIT) + e['h'][24:] if e is hit[0] else None) for e in E]      # everything as it is
    return dict(id=num, hkx=D[d]['hkx'], events=L + [ev(CH, e, front + e['s'] - 1.6, front + e['e'] - 1.6) for e in AFFIX] + weapons(front))
# the blade comes round from behind him: it is in front .1 s after the window opens (.967 / .8, scripts/aim2.py), the affixes' three little shots go .967-1.033
NEW = [follow(500025, SK, .867, 1.), follow(500026, 'a900:950023', .733, .8333), follow(500027, 'a318:500024', .867, 1.)]
ADD = [dict(id=n, events=weapons(t)) for n, t in ((500020, .8333), (500023, .8333), (500031, .0333))]
(W / 'tae/plan.json').write_text(json.dumps(dict(new=NEW, add=ADD)), 'utf-8')
for r in NEW + ADD:
    e = r['events']; T = lambda x: next(k for k in D[x['d']]['events'] if k['i'] == x['i'])['t']; J = lambda x: int.from_bytes(bytes.fromhex((x['h'] or next(k for k in D[x['d']]['events'] if k['i'] == x['i'])['h'])[16:24]), 'little')
    print(r['id'], r.get('hkx'), len(e), 'hits', [(J(x), round(x['s'], 3), round(x['e'], 3)) for x in e if T(x) == 1], 'bullets', [(J(x), round(x['s'], 3)) for x in e if T(x) == 2])
