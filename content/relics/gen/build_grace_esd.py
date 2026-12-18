# boss event), so the 赐福 mark row (eraseOnBonfireRecover) stays and Core could only see a grace through a level-up. The grace talk
# script m00_00_00_00 t000001000 reaches group 2147483621 state 1 on every press of the grace button (2147483623 state 3 waits for
# the button, state 4 calls 2147483621); state 1 then goes to 2147483619 (enough runes: level up) or 2147483620 (talk 6112). Here
# state 1 also raises GRACE_FLAG (c1_11, as the shop scripts' handshake); Core (RelicBuffs.inc Grace) clears it. Conditions unchanged.

# usage: py gen/build_grace_esd.py OUT_DIR   (OUT_DIR/m00_00_00_00.talkesdbnd.dcx + grace-esd-report.json)
import hashlib, json, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
exec(open(HERE / 'shop_ids.py', encoding='utf-8').read())
CLI = Path(__file__).resolve().parents[3] / "tools/ESDLang/LocalCli/bin/Release/net8.0/EldenNR.EsdCli.exe"
SRC = HERE.parent / 'base/script/talk/m00_00_00_00.talkesdbnd.dcx'
MEMBER, GROUP, STATE = 0, 2147483621, 1
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)

def run(*a):
    r = subprocess.run([str(CLI), *map(str, a)], capture_output=True, encoding='utf-8', stdin=subprocess.DEVNULL)
    assert r.returncode == 0, (a, r.stdout[-600:], r.stderr[-600:])
    return r.stdout
def inspect(binder, member): return json.loads(run('inspect', binder, member, '-'))
def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()

d = inspect(SRC, MEMBER)
assert d['memberName'].endswith('t000001000.esd'), d['memberName']
g = next(g for g in d['groups'] if g['id'] == GROUP)
st = {s['id']: s for s in g['states']}
s1 = st[STATE]
conds = [(c['target'], c['eval']) for c in s1['conditions']]
# the vanilla state 1: no commands, runes >= the next level's price -> 2 (2147483619 level up), else 3 (2147483620 talk 6112)
assert not s1['entry'] and not s1['exit'] and not s1['ongoing'], s1
assert [t for t, _ in conds] == [2, 3] and 'f104(33) <= f300()' in conds[0][1] and conds[1][1] == '1', conds
assert [c['id'] for c in st[2]['entry'] if c['bank'] == 6] == [2147483619] and [c['id'] for c in st[3]['entry'] if c['bank'] == 6] == [2147483620]
spec = {'Input': str(SRC), 'ExpectedInputSha256': d['inputSha256'], 'MemberId': MEMBER, 'MemberName': d['memberName'],
        'GroupId': GROUP, 'States': [
            {'Id': STATE, 'ExpectedSha256': s1['sha256'],
             'Entry': [{'Bank': 1, 'Id': 11, 'Args': [str(GRACE_FLAG), '1']}],
             'Conditions': [{'Target': t, 'Eval': e} for t, e in conds]}]}
dst = out / 'm00_00_00_00.talkesdbnd.dcx'
req = out / 'm00_00_00_00.m0.request.json'; req.write_text(json.dumps(spec, ensure_ascii=False, indent=1), encoding='utf-8')
run('patch', req, dst, out / 'm00_00_00_00.m0.report.json')
# readback: state 1 as written, every other state and group untouched
e = inspect(dst, MEMBER)
g2 = next(x for x in e['groups'] if x['id'] == GROUP); st2 = {s['id']: s for s in g2['states']}
got = ([(c['bank'], c['id'], c['args']) for c in st2[STATE]['entry']], [(c['target'], c['eval']) for c in st2[STATE]['conditions']])
assert got == ([(1, 11, [str(GRACE_FLAG), '1'])], conds), got
assert all(st2[i]['sha256'] == st[i]['sha256'] for i in st if i != STATE)
assert [x['id'] for x in e['groups']] == [x['id'] for x in d['groups']]
for a, b in zip(d['groups'], e['groups']):
    if a['id'] != GROUP: assert [s['sha256'] for s in a['states']] == [s['sha256'] for s in b['states']], a['id']
report = dict(binder='m00_00_00_00', member=MEMBER, script='t000001000.esd', baseSha=d['inputSha256'], state1Before=s1['sha256'],
              state1=got, flag=GRACE_FLAG, out=dst.name, outSha256=sha(dst))
(out / 'grace-esd-report.json').write_text(json.dumps(report, ensure_ascii=False, indent=1), encoding='utf-8')
print('ok', report['outSha256'][:8], got)
