# c0000.anibnd.dcx 按成员合第二波四批（wpn-a a319、wpn-b a55/246/263/291/633、executor a283/375、map a748_031760.hkx）。

# usage: py -3.14 -B scripts/v2_anibnd.py
import json, subprocess, hashlib, shutil
from pathlib import Path
W = Path(__file__).resolve().parent
WK = W / 'inputs'
BASE = W / 'before/chr/c0000.anibnd.dcx'
BMT = Path(__file__).resolve().parents[3] / "tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe"
P = 'W:\\CL\\data\\Target\\INTERROOT_win64\\chr\\c0000\\'
SRC = {
    'wpn-a': (WK / 'wpn-a/chr/c0000.anibnd.dcx', {'tae\\a319.tae': '34a51e5c'}),
    'wpn-b': (WK / 'wpn-b/chr/c0000.anibnd.dcx',
              {'tae\\a55.tae': '853a9bf6', 'tae\\a246.tae': '46cbffc8', 'tae\\a263.tae': 'e32af9c4',
               'tae\\a291.tae': 'a5244745', 'tae\\a633.tae': '23ebc64e'}),
    'executor': (WK / 'executor/chr/c0000.anibnd.dcx',
                 {'tae\\a283.tae': '1f515c8d', 'tae\\a375.tae': '26af3067'}),
    'map': (WK / 'map/chr/c0000.anibnd.dcx', {'hkx\\a748\\a748_031760.hkx': '45fac9a0'}),
}
TMP = W / 'anibnd'
OUT = W / 'stage/chr/c0000.anibnd.dcx'
OUT.parent.mkdir(parents=True, exist_ok=True)
def sha(p): return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def run(*a):
    p = subprocess.run([str(x) for x in a], capture_output=True)
    if p.returncode: raise RuntimeError((p.stdout + p.stderr).decode('utf8', 'replace')[-2000:])
assert not OUT.exists(), OUT
assert not TMP.exists(), TMP
TMP.mkdir(parents=True)
entries = []
for tag, (bnd, members) in SRC.items():
    rep = TMP / f'{tag}-extract.json'
    run(BMT, 'extractmembersbyname', bnd, TMP / tag, rep, 'fullpath', *[P + m for m in members])
    got = {e['SourceFullName']: e['Path'] for e in json.loads(rep.read_bytes())['Extracted']}
    for m, want in members.items():
        f = Path(got[P + m]); h = sha(f)
        assert h.startswith(want), (tag, m, h)
        entries.append(dict(SourcePath=str(f), FullName=P + m, ReplaceExisting=True, ExpectedSourceSha256=h.upper()))
        print(tag, m, h[:8])
up = TMP / 'upsert.json'
up.write_text(json.dumps(dict(PreserveMemberOrder=True, Entries=entries), indent=1), encoding='utf8')
OUT.parent.mkdir(parents=True, exist_ok=True)
run(BMT, 'upsertmembers', BASE, up, OUT, TMP / 'upsert.report.json')
print('OUT', sha(OUT))
