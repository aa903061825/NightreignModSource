"""tae_plan.py: tae/plan.json = the event lists of 4110 (back) and 4120 (front). d = donor animation of the same TAE (its event i gives type and group), h = our parameters where they differ."""
import json, struct; from pathlib import Path
W = Path(__file__).resolve().parents[1]; R = json.load(open(W / 'cache/taeraw.json')); u = lambda *v: struct.pack('<' + 'i' * len(v), *v).hex()
snd = lambda i: '01000000' + u(i) + 'ffffffffffffffff000000010100000000000000ff000000'; END = 100
# sounds: preview-src/clips.js (back: the player's a23_031710 with Helen's cloth and blade; no voice, ); the front one follows a23_031700 the same way
SND = {4110: [(.233, 370005001), (.333, 999999992), (.4, 370002000), (.467, 370006001), (1.933, 370005001), (1.967, 102361000), (2.133, 8511), (2.667, 370001000), (3.2, 370001000)],
       4120: [(.133, 370001000), (.4, 370005001), (.633, 999999992), (.7, 370002000), (.8, 370006001), (2.833, 370005001), (3.2, 102361000), (3.333, 8511), (3.867, 370001000), (4.433, 370001000)]}
CFG = {4110: dict(hit=.5, judge=350, free=2.933, lift=2.1, dust=((.533, 400), (2.667, 400), (3.2, 420))), 4120: dict(hit=.833, judge=351, free=4.833, lift=3.167, dust=((.167, 400), (3.867, 420), (4.433, 400)))}
plan = []
for a, c in CFG.items():
    L = []; add = lambda d, i, s, e, h=None: L.append(dict(d=d, i=i, s=round(s, 4), e=round(e, 4), h=h)); A = 4001830
    add(4100, 0, 0, 1 / 30); add(4100, 21, 0, c['free'])                          # blend in fast; no turning while it holds the target
    add(A, 13, 0, c['free'], u(7, 0, -1, 6)); add(A, 13, 0, c['lift'], u(113, 0, -1, 6))      # no turning, height kept level with the enemy on slopes: both as the player's critical
    add(A, 13, 0, c['free'])                                                      # flag 51, as her arrival and the player's critical have it
    add(A, 14, 0, .35); add(A, 15, .35, END)                                      # she fades in (approved preview: 0.35 s)
    add(A, 0, 0, .1); add(A, 4, 1 / 30, 2 / 3); add(A, 7, 1 / 30, 2 / 3)           # her own arrival sound and smoke (461301, 461311)
    add(4100, 20, c['hit'], c['hit'] + .1, u(240, c['judge']))                    # the throw's hit; 240 as the player's
    for s, i in SND[a]: add(4100, 9, s, s + .1, snd(i))
    for s, d in c['dust']: add(4100, 17, s, s + .1, u(0, d))
    for i in (2, 8, 15, 19): add(4100, i, c['free'], END if 0 else c['free'] + 1.0)      # she can act again
    plan.append(dict(id=a, like=4100, events=sorted(L, key=lambda e: (e['s'], e['e']))))
# 20030: her own rapid stabs (a004_020005) from 0.767 s, without her voice 370308002 (); fades in like the other two
CUT, L = 23 / 30, []; add = lambda d, i, s, e, h=None: L.append(dict(d=d, i=i, s=round(s, 4), e=round(e, 4), h=h)); D = 4020005
add(4100, 0, 0, 1 / 30); add(4001830, 14, 0, .35); add(4001830, 15, .35, END); add(4001830, 0, 0, .1); add(4001830, 4, 1 / 30, 2 / 3); add(4001830, 7, 1 / 30, 2 / 3)
for i, e in enumerate(R['h%d' % D]):
    if e['t'] == 16 or e['e'] <= CUT + .05 or i in (42, 43): continue
    add(D, i, max(0, e['s'] - CUT), e['e'] if e['e'] >= END else e['e'] - CUT)
plan.append(dict(id=20030, like=4020005, events=sorted(L, key=lambda e: (e['s'], e['e']))))
for p in plan: assert all(0 <= e['i'] < len(R['h%d' % e['d']]) for e in p['events'])
(W / 'tae/plan.json').write_text(json.dumps(plan, indent=1)); print([(p['id'], len(p['events'])) for p in plan])
