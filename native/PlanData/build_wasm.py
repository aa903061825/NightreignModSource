"""Build plan.wasm and its JSON envelope from the sibling Abyss headers.
The Node smoke test runs before writing either output. --rules also checks relic rolls.
Pass --dll to reject any engine header newer than the specified DLL.
"""
import argparse, base64, hashlib, json, shutil, subprocess, sys, tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
def abyss_dir(p):
    p = Path(p)
    for d in (p, p / 'src', p / 'src/src'):
        if (d / 'plan_code.h').is_file(): return d
    raise SystemExit(f'{p}: no plan_code.h (an Abyss source from before the 方案 page?)')


def sources(deps, src):
    """The Abyss files the engine was compiled from: the compiler's dependency list ("obj: a \\<newline> b …", spaces as "\\ ")."""
    text = deps.read_text('utf-8', errors='replace')
    text = text[text.index(': ') + 2:].replace('\\\n', ' ').replace('\\ ', '\0')
    root = src.resolve()
    return sorted({q for q in (Path(x.replace('\0', ' ')).resolve() for x in text.split()) if q.is_relative_to(root)})


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--abyss-src', type=Path, default=HERE.parent / 'Abyss')
    a.add_argument('--zig', default=shutil.which('zig'))
    a.add_argument('--node', default=shutil.which('node'))
    a.add_argument('--out', default=HERE / 'build/plan-wasm.json', type=Path)
    a.add_argument('--rules', action='store_true')
    a.add_argument('--dll', type=Path)
    args = a.parse_args()
    if not args.zig or not args.node:
        a.error('Put Zig and Node.js on PATH or specify --zig and --node.')
    if args.out.suffix.lower() != '.json':
        a.error('--out must specify the JSON file. plan.wasm is written alongside it.')
    src = abyss_dir(args.abyss_src.resolve())
    with tempfile.TemporaryDirectory() as tmp:
        wasm, deps = Path(tmp) / 'plan.wasm', Path(tmp) / 'deps.d'
        r = subprocess.run([args.zig, 'c++', '-target', 'wasm32-wasi', '-mexec-model=reactor', '-O2', '-std=c++20', '-fno-exceptions',
                            '-fno-rtti', '-I', str(HERE / 'wasm/shim'), '-I', str(src), str(HERE / 'wasm/plan_wasm.cpp'), '-o', str(wasm), '-s',
                            '-MD', '-MF', str(deps)], capture_output=True, text=True, encoding='utf-8', errors='replace')
        if r.returncode: raise SystemExit(f'zig failed ({r.returncode}):\n{r.stderr[-4000:]}')
        used = sources(deps, src)
        if not used: raise SystemExit('no Abyss file in the dependency list')
        if args.dll:
            built = args.dll.stat().st_mtime
            late = [q for q in used if q.stat().st_mtime > built + 2]
            if late: raise SystemExit(f'{len(late)} source file(s) changed after {args.dll} was built, so this folder may no longer be '
                                      'that DLL\'s source: ' + ', '.join(q.name for q in late[:8]))
        checks = [('test', HERE / 'wasm/test.mjs')] + ([('rules', HERE / 'wasm/check-plan-rules.mjs')] if args.rules else [])
        logs = {}
        for name, script in checks:
            t = subprocess.run([args.node, str(script), str(wasm)], capture_output=True, text=True, encoding='utf-8', errors='replace')
            logs[name] = (t.stdout + t.stderr).strip()
            if t.returncode or 'PASS' not in t.stdout: raise SystemExit(f'{script.name} failed:\n{logs[name][-3000:]}')
        raw = wasm.read_bytes()
    sha = hashlib.sha256(raw).hexdigest()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    (args.out.parent / 'plan.wasm').write_bytes(raw)
    args.out.write_text('{"sha256":"' + sha + '","wasm":"' + base64.b64encode(raw).decode() + '"}', encoding='utf-8', newline='')
    first = logs['test'].splitlines()[0] if logs.get('test') else ''
    report = dict(status='PASS', abyssSource=str(src), sources=[q.relative_to(src.resolve()).as_posix() for q in used],
                  dll=str(args.dll) if args.dll else None, wasmSha256=sha, wasmBytes=len(raw), jsonSha256=hashlib.sha256(args.out.read_bytes()).hexdigest(),
                  test=logs.get('test', '').splitlines()[:3], rules=logs.get('rules', '').splitlines()[-2:] if args.rules else None)
    (args.out.parent / (args.out.name + '.report.json')).write_text(json.dumps(report, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')
    if args.rules: print(logs['rules'])
    print(f'{args.out} {report["jsonSha256"][:8]} (wasm {sha[:8]}, {len(raw)} bytes) from {src} | {first}')


if __name__ == '__main__':
    main()
