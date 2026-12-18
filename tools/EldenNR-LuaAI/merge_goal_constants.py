"""Add source-only AI goal constants without changing existing target bindings.

Uses the pinned Lua 5.0 runtime in a restricted assignment-only environment,
not regular-expression code rewriting. The existing target bytes are preserved
as an exact prefix. Binder mutation is left to the existing semantic adapter.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent

def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def inspect_constants(path: Path, lua: Path) -> dict[str, int]:
    result = subprocess.run([str(lua), str(HERE / 'dump_goal_constants.lua'), str(path)],
                            capture_output=True, text=True, encoding='utf-8', timeout=30)
    if result.returncode:
        raise ValueError(f'Goal-list evaluation failed for {path}: {result.stderr.strip()}')
    values: dict[str, int] = {}
    for line in result.stdout.splitlines():
        name, value = line.split('\t')
        if name in values:
            raise ValueError(f'Duplicate inspection record: {name}')
        values[name] = int(value)
    if not values:
        raise ValueError(f'Empty goal-list: {path}')
    return values

def merge(target: Path, source: Path, output: Path, lua: Path) -> dict:
    target, source, output = target.resolve(), source.resolve(), output.resolve()
    if output in (target, source) or output.exists():
        raise ValueError('Output must be new and separate from both inputs')
    before = inspect_constants(target, lua)
    incoming = inspect_constants(source, lua)
    conflicts = {k: {'target': before[k], 'source': v}
                 for k, v in incoming.items() if k in before and before[k] != v}
    if conflicts:
        raise ValueError(f'Existing goal ownership conflict: {conflicts}')
    additions = {k: v for k, v in incoming.items() if k not in before}
    numeric_conflicts = {k: {'id': v, 'targetNames': [n for n, x in before.items() if x == v]}
                         for k, v in additions.items() if v in before.values()}
    if numeric_conflicts:
        raise ValueError(f'New name aliases an existing target goal: {numeric_conflicts}')
    data = target.read_bytes()
    suffix = '\n-- Add-only goal definitions; existing target bindings are preserved.\n'
    suffix += ''.join(f'{name} = {value}\n' for name, value in sorted(additions.items()))
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data + suffix.encode('ascii'))
    try:
        after = inspect_constants(output, lua)
        if after != dict(before, **additions) or not output.read_bytes().startswith(data):
            raise ValueError('Written goal-list did not preserve the exact target and semantic union')
    except Exception:
        output.unlink(missing_ok=True)
        raise
    return {'status': 'PASS', 'operation': 'ADD_ONLY_GOAL_CONSTANTS',
            'target': str(target), 'source': str(source), 'output': str(output),
            'targetSha256': sha(target), 'sourceSha256': sha(source), 'outputSha256': sha(output),
            'preservedTargetBindings': len(before), 'sourceBindings': len(incoming),
            'outputBindings': len(after), 'added': additions,
            'exactTargetBytePrefixPreserved': True, 'existingNumericGoalAliasesAdded': False,
            'gameplayValidated': False}

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('target', 'source', 'output', 'report'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--lua', type=Path, default=HERE / 'bin/lua50.exe')
    args = parser.parse_args()
    try:
        report = merge(args.target, args.source, args.output, args.lua)
        code = 0
    except Exception as exc:
        report = {'status': 'ERROR', 'reason': str(exc), 'gameplayValidated': False}
        code = 2
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding='utf-8')
    print(json.dumps(report, ensure_ascii=True))
    return code

if __name__ == '__main__':
    raise SystemExit(main())
