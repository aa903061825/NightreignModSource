# 商店 the merchants reopen their list after a
# 刷新商品. All five run merchants talk through state group 2147483644: state 1 opens the list (c1_22 with the family's
# lineup range), state 2 waits for it to close and goes back to waiting for the talk button (state 3). Here state 2 first
# checks SHOP_FLAG_ASK (Core raised it: 刷新商品 was bought): then a new state 6 raises SHOP_FLAG_CLOSED and waits until
# Core has refreshed and cleared SHOP_FLAG_ASK, and goes to state 1, which opens the list again. Walking off still ends the
# talk (the parent group's own exit), Core then refreshes on its own after 60 s (core RelicShop.inc).
# state 2 no longer waits for the player to close the list:
# with SHOP_FLAG_ASK on and no dialog up, new state 7 closes it (ForceCloseMenu c1_67, as the vanilla interrupt group 2147483646
# does) and goes to state 6 once the list is gone. While ASK is on, state 2 does not fall through to state 3.
#   m60_00_00_00 t800006000 (普通 / 深夜 20000.. / 25000..)   m60_00_00_00 t801006000 (传说 4000..)
#   m37_90_00_00 t903003790 (稀有村落 30000.. / 35000..)      m53_99_00_00 t903005399 (大空洞 40000.. / 45000..)
#   m12_00_00_00 t800001200 (出击末尾 2000..)

# two known builds (the mod's recompiled one and the vanilla one); anything else stops here.
# usage: py gen/build_shop_esd.py OUT_DIR   (OUT_DIR/<map>.talkesdbnd.dcx + shop-esd-report.json)
import hashlib, json, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
exec(open(HERE / 'shop_ids.py', encoding='utf-8').read())
CLI = Path(__file__).resolve().parents[3] / "tools/ESDLang/LocalCli/bin/Release/net8.0/EldenNR.EsdCli.exe"
BASE_DIR = HERE.parent / 'base/script/talk'
BASE_SHA = {'m60_00_00_00': 'eaca9e5bde334dd72b5c38f682b2cfc48d2b58b6c53cd675328e5e94e2b8f9ba',
            'm37_90_00_00': '66b5f9b3e99bd53406306ac1ffe014026c48f7f3160732cb7cf9d98575c4590b',
            'm53_99_00_00': '0454b29d07c7b7832850ae676fbf04d82b813aea81d6ce1964dbc3d4959756bf',
            'm12_00_00_00': '0dde032d8ca9e056142bfc9ef501cdca05340ae6bc9c647400cc1994a449b9fb'}
MEMBERS = {'m60_00_00_00': [18, 19], 'm37_90_00_00': [0], 'm53_99_00_00': [0], 'm12_00_00_00': [1]}
GROUP = 2147483644
STATE2 = {'f64f6aa4159b602c1dc1606a7146ffad80572ab753cfef42491c0a17484c1940',   # mod build (m60 t800006000, m37_90, m53_99)
          'c0b728c20a80273d6a5abf4d9788c2e9846ab1ef211a9d9324c731e23e2bb526'}   # vanilla build (m60 t801006000, m12)
NEW = 6
CLOSE = 7
SHUT = 'f59(5, 0) == 0'   # the shop list (menu 5) is not open
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)

def run(*a):
    r = subprocess.run([str(CLI), *map(str, a)], capture_output=True, encoding='utf-8', stdin=subprocess.DEVNULL)
    assert r.returncode == 0, (a, r.stdout[-600:], r.stderr[-600:])
    return r.stdout
def inspect(binder, member): return json.loads(run('inspect', binder, member, '-'))
def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()

report = []
for name, members in MEMBERS.items():
    src = BASE_DIR / f'{name}.talkesdbnd.dcx'
    if BASE_SHA[name]: assert sha(src) == BASE_SHA[name], (name, sha(src))
    cur = src
    for k, m in enumerate(members):
        d = inspect(cur, m)
        g = next(g for g in d['groups'] if g['id'] == GROUP)
        st = {s['id']: s for s in g['states']}
        s2 = st[2]
        assert s2['sha256'] in STATE2 and NEW not in st and CLOSE not in st, (name, m, s2['sha256'], sorted(st))
        assert [c['target'] for c in s2['conditions']] == [3] and not s2['entry'], (name, m, s2)
        assert any(c['bank'] == 1 and c['id'] == 22 for c in st[1]['entry']), (name, m, 'state 1 opens no shop')
        closed = s2['conditions'][0]['eval']
        spec = {'Input': str(cur), 'ExpectedInputSha256': d['inputSha256'], 'MemberId': m, 'MemberName': d['memberName'],
                'GroupId': GROUP, 'States': [
                    {'Id': 2, 'ExpectedSha256': s2['sha256'], 'Conditions': [
                        {'Target': NEW, 'Eval': f'{SHUT} && f15({SHOP_FLAG_ASK}) == 1'},
                        {'Target': CLOSE, 'Eval': f'f15({SHOP_FLAG_ASK}) == 1 && f58(0) == 0'},
                        {'Target': 3, 'Eval': f'({closed}) && f15({SHOP_FLAG_ASK}) == 0'}]},
                    {'Id': CLOSE, 'ExpectedAbsent': True,
                     'Entry': [{'Bank': 1, 'Id': 67, 'Args': []}],
                     'Conditions': [{'Target': NEW, 'Eval': SHUT}]},
                    {'Id': NEW, 'ExpectedAbsent': True,
                     'Entry': [{'Bank': 1, 'Id': 11, 'Args': [str(SHOP_FLAG_CLOSED), '1']}],
                     'Conditions': [{'Target': 1, 'Eval': f'f15({SHOP_FLAG_ASK}) == 0'}]}]}
        last = k == len(members) - 1
        dst = out / f'{name}.talkesdbnd.dcx' if last else out / f'{name}.step{k}.talkesdbnd.dcx'
        req = out / f'{name}.m{m}.request.json'; req.write_text(json.dumps(spec, ensure_ascii=False, indent=1), encoding='utf-8')
        run('patch', req, dst, out / f'{name}.m{m}.report.json')
        # readback: state 2 and 6 as written, the rest of the group untouched
        e = inspect(dst, m)
        g2 = next(g for g in e['groups'] if g['id'] == GROUP); st2 = {s['id']: s for s in g2['states']}
        got2 = [(c['target'], c['eval']) for c in st2[2]['conditions']]
        got6 = ([(c['bank'], c['id'], c['args']) for c in st2[NEW]['entry']], [(c['target'], c['eval']) for c in st2[NEW]['conditions']])
        got7 = ([(c['bank'], c['id'], c['args']) for c in st2[CLOSE]['entry']], [(c['target'], c['eval']) for c in st2[CLOSE]['conditions']])
        assert [t for t, _ in got2] == [NEW, CLOSE, 3] and all(f'f15({SHOP_FLAG_ASK})' in e for _, e in got2), got2
        assert got7[0] == [(1, 67, [])] and [t for t, _ in got7[1]] == [NEW] and 'f59(5, 0)' in got7[1][0][1], got7
        assert got6 == ([(1, 11, [str(SHOP_FLAG_CLOSED), '1'])], [(1, f'f15({SHOP_FLAG_ASK}) == 0')]), got6
        assert all(st2[i]['sha256'] == st[i]['sha256'] for i in st if i != 2), name
        others = [x['id'] for x in e['groups']] == [x['id'] for x in d['groups']]
        assert others, name
        report.append(dict(binder=name, member=m, script=d['memberName'].split('\\')[-1], baseSha=d['inputSha256'],
                           state2Before=s2['sha256'], state2=got2, state6=got6, state7=got7, out=dst.name))
        print(name, m, report[-1]['script'], 'state2 ->', got2[0][1])
        if cur != src: Path(cur).unlink()
        cur = dst
    report[-1]['outSha256'] = sha(cur)
(out / 'shop-esd-report.json').write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding='utf-8')
print('ok', {r['binder']: r.get('outSha256', '')[:8] for r in report if r.get('outSha256')})
