# Compare two complete sets of containers and report member identities.
import json, subprocess
from pathlib import Path
P = Path(__file__).resolve().parents[3]; W = Path(__file__).resolve().parent

FILES = ['chr/c0000.anibnd.dcx', 'chr/c0000.behbnd.dcx', *[f'chr/c0000_a{x}x.anibnd.dcx' for x in (2, 3, 6, 9)],
         'script/203100_battle.luabnd.dcx', 'parts/wp_a_2229.partsbnd.dcx', 'parts/wp_a_2229_l.partsbnd.dcx',
         'event/common.emevd.dcx', 'event/common_func.emevd.dcx', 'event/m60_42_37_60.emevd.dcx', 'event/m60_43_36_60.emevd.dcx',
         *[f'event/m60_44_{m}.emevd.dcx' for m in ('36_00', '36_20', '36_50', '38_00', '38_30', '38_50')]]
before, after = W / 'before', W / 'after'


def members(path):
    from tempfile import TemporaryDirectory
    with TemporaryDirectory() as tmp:
        report = Path(tmp) / 'members.json'
        tool = P / 'tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe'
        subprocess.run([tool,'memberlist',path,report,'fullpath'],check=True)
        rows = json.loads(report.read_bytes())['Members']
        result = {(r['ID'],r['FullName']):r['Sha256'] for r in rows}
        assert len(result)==len(rows), path
        return result


if __name__ == '__main__':
    delta = []
    events = []
    for f in FILES:
        t = before / f
        if f.endswith('.emevd.dcx'):
            events.append(f)
            continue
        b, a = members(t), members(after / f)
        assert not set(b) - set(a), (f, sorted(set(b) - set(a))[:5])
        for key in sorted(a):
            if a[key]==b.get(key): continue
            delta.append(dict(physicalPath=f, memberId=key[0], memberName=key[1],
                              beforeSha256=b.get(key), afterSha256=a[key]))
        print(f'{f:42} members {len(b)} -> {len(a)}  added {len(set(a) - set(b))}  changed {sum(1 for k in b if b[k] != a[k])}', flush=True)
    (W / 'member-changes.json').write_text(json.dumps(delta,ensure_ascii=False,indent=2),encoding='utf-8')
    subprocess.run(['pwsh','-NoProfile','-File',W/'event_diff.ps1', *events],check=True)
