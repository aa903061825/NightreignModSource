"""Compile Lua 5.0 AI source, validate matching reference ABI and binary reload."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', required=True)
    p.add_argument('--output', required=True)
    p.add_argument('--reference', required=True)
    p.add_argument('--report', required=True)
    args = p.parse_args()
    source, output = Path(args.source), Path(args.output)
    if output.exists() or source.resolve() == output.resolve():
        raise ValueError('Output must be a new, separate file')
    compiler=Path(__file__).parent/'bin'/'luac50.exe'
    output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(compiler),'-o',str(output),str(source)],check=True)
    data=output.read_bytes()
    reference = Path(args.reference).read_bytes()
    if data[:22] != reference[:22]:
        raise ValueError('Lua bytecode ABI differs from supplied game reference')
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    readback = output.read_bytes()
    subprocess.run([str(compiler),'-p',str(output)],check=True)
    if readback != data:
        raise ValueError('Binary readback mismatch')
    report = dict(status='PASS', source=str(source.resolve()), output=str(output.resolve()),
                  reference=str(Path(args.reference).resolve()), header=data[:22].hex(),
                  sha256=hashlib.sha256(data).hexdigest(), bytes=len(data), binaryReload=True,
                  runtimeBehaviorVerified=False)
    Path(args.report).write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps(report))

if __name__ == '__main__':
    main()
