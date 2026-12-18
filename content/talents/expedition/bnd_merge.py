# 打包文件三方合并（树相对 2.6.9 底的改动 → beta10）。输出 bnd/out/<rel>。
#   成员级无冲突：BinderMergeTool threewaymerge。
#   msgbnd 里两边都改的 FMG：先 threewaymerge（冲突成员取 beta10），再按条目三方合（fmg3.ps1），upsertmembers 换回去。
import hashlib, json, shutil, subprocess, sys
from pathlib import Path
W = Path(__file__).resolve().parent.parent
TOOL = str(Path(__file__).resolve().parents[3] / "tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe")
PWSH = 'pwsh'
F = {x['rel']: x for x in json.load(open(W / 'files.json', encoding='utf-8'))}
OUT = W / 'bnd' / 'out'; TMP = W / 'bnd' / 'tmp'
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest().upper()
def run(*a, ok=(0,)):
    r = subprocess.run([str(x) for x in a], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode not in ok: sys.exit(f'FAIL {a[:2]} rc={r.returncode}\n{(r.stdout + r.stderr)[-1500:]}')
    return r
def members(p):
    rep = TMP / ('ml-' + hashlib.md5(str(p).encode()).hexdigest() + '.json'); run(TOOL, 'memberlist', p, rep)
    return {m['Name'].lower(): m for m in json.load(open(rep, encoding='utf-8'))['Members']}

PLAIN = ['chr/c0000.anibnd.dcx', 'menu/01_common_h.sblytbnd.dcx', 'menu/01_common_l.sblytbnd.dcx',
         'sfx/sfxbnd_c0000.ffxbnd.dcx', 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx']
MSG = ['msg/engus/menu_dlc01.msgbnd.dcx', 'msg/zhocn/item_dlc01.msgbnd.dcx', 'msg/zhocn/menu_dlc01.msgbnd.dcx', 'msg/zhotw/menu_dlc01.msgbnd.dcx']
only = set(sys.argv[1:])
for rel in PLAIN + MSG:
    if only and rel not in only: continue
    f = F[rel]; out = OUT / rel; out.parent.mkdir(parents=True, exist_ok=True); tag = rel.replace('/', '__')
    if out.exists(): out.unlink()
    if rel in PLAIN:
        run(TOOL, 'threewaymerge', f['base269'], f['tree'], f['beta10'], out, TMP / f'{tag}.merge.json')
        print(f'{rel}: merged {sha(out)[:8]}'); continue
    aud = json.load(open(W / 'bnd' / 'audit' / f'{tag}.json', encoding='utf-8'))
    clash = [c for c in aud['Conflicts'] if c['Kind'] == 'ChangedMemberCollision']
    assert len(clash) == len(aud['Conflicts']), aud['Conflicts']
    policy = {'Defaults': {}, 'Rules': [{'Kind': 'ChangedMemberCollision', 'Id': c['Id'], 'Name': c['Name'], 'Choice': 'Current'} for c in clash]}
    pp = TMP / f'{tag}.policy.json'; pp.write_text(json.dumps(policy), encoding='utf-8')
    mid = TMP / f'{tag}.mid.dcx'
    if mid.exists(): mid.unlink()
    run(TOOL, 'threewaymerge', f['base269'], f['tree'], f['beta10'], mid, TMP / f'{tag}.merge.json', pp)
    cur = members(mid); entries = []
    for c in clash:
        name = c['Name']; d = TMP / tag / name; d.mkdir(parents=True, exist_ok=True)
        for side in ('base269', 'tree', 'beta10'):
            sd = d / side; sd.mkdir(exist_ok=True)
            run(TOOL, 'extractmembers', f[side], sd, sd / 'x.json', name)
        loose = d / 'merged' / name; loose.parent.mkdir(exist_ok=True)
        pick = lambda side: next(p for p in (d / side).iterdir() if p.name.lower() == name.lower())
        r = run(PWSH, '-NoProfile', '-File', W / 'expedition' / 'fmg3.ps1', '-Base', pick('base269'), '-Tree', pick('tree'), '-Cur', pick('beta10'), '-Out', loose)
        print(f'  {name}: {r.stdout.strip()}')
        m = cur[name.lower()]
        entries.append({'SourcePath': str(loose), 'FullName': m['FullName'], 'ExpectedSourceSha256': sha(loose),
                        'Id': m['ID'], 'RequireExactId': True, 'ReplaceExisting': True})
    man = TMP / f'{tag}.upsert.json'; man.write_text(json.dumps({'Entries': entries, 'PreserveMemberOrder': True}, ensure_ascii=False), encoding='utf-8')
    run(TOOL, 'upsertmembers', mid, man, out, TMP / f'{tag}.upsert-report.json')
    print(f'{rel}: merged {sha(out)[:8]}')
