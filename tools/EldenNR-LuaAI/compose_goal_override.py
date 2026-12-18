"""Capture one real registered table goal and override it after an intact native chunk."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--native', required=True)
    p.add_argument('--expected-native-sha256', required=True)
    p.add_argument('--override', required=True)
    p.add_argument('--goal-constant', required=True)
    p.add_argument('--registration-name', required=True)
    p.add_argument('--output', required=True)
    p.add_argument('--report', required=True)
    args = p.parse_args()
    native, override, output, report = map(Path, (args.native, args.override, args.output, args.report))
    for name in (args.goal_constant, args.registration_name):
        if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', name):
            raise ValueError('Explicit Lua identifiers required')
    if sha(native) != args.expected_native_sha256.lower():
        raise ValueError('Native bytecode pin differs')
    if output.exists() or report.exists() or output.resolve() in (native.resolve(), override.resolve()):
        raise ValueError('Fresh separate outputs required')
    raw = native.read_bytes()
    if not raw.startswith(b'\x1bLua\x50'):
        raise ValueError('Lua 5.0 native chunk required')
    output.parent.mkdir(parents=True, exist_ok=True)
    prefix, suffix = output.with_suffix('.capture.lua'), output.with_suffix('.override.lua')
    if prefix.exists() or suffix.exists():
        raise ValueError('Fresh generated source files required')
    key = '__EldenNRGoalCapture_' + args.expected_native_sha256[:16]
    prefix.write_text(f'''-- The native script may register several tables and leave Goal on its last one.
{key} = {{ register = RegisterTableGoal }}
RegisterTableGoal = function(id, name)
    local result = {key}.register(id, name)
    if id == {args.goal_constant} and name == "{args.registration_name}" then
        {key}.goal = Goal
    end
    return result
end
''', encoding='ascii')
    suffix.write_text(f'''local capture = {key}
RegisterTableGoal = capture.register
{key} = nil
if capture.goal == nil then error("EldenNR: selected native battle goal was not registered") end
-- This lexical Goal is the captured battle table. The engine's final global Goal stays intact.
local Goal = capture.goal
''' + override.read_text(encoding='utf-8-sig'), encoding='utf-8')
    compiler = Path(__file__).parent / 'bin' / 'luac50.exe'
    subprocess.run([str(compiler), '-o', str(output), str(prefix), str(native), str(suffix)], check=True)
    subprocess.run([str(compiler), '-p', str(output)], check=True)
    data = output.read_bytes()
    offset = data.find(raw[22:])
    if data[:22] != raw[:22] or offset < 22:
        raise ValueError('Native prototype or Lua ABI was changed')
    if sha(native) != args.expected_native_sha256.lower():
        raise ValueError('Native source changed during composition')
    report.parent.mkdir(parents=True, exist_ok=True)
    result = dict(status='PASS', native=str(native.resolve()), nativeSha256=sha(native),
                  override=str(override.resolve()), overrideSha256=sha(override),
                  output=str(output.resolve()), outputSha256=sha(output),
                  goalConstant=args.goal_constant, registrationName=args.registration_name,
                  nativePrototypeByteExact=True, nativePrototypeByteOffset=offset,
                  binaryReload=True, captureSource=str(prefix.resolve()),
                  overrideSource=str(suffix.resolve()), gameplayVerified=False)
    report.write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('REGISTERED_GOAL_COMPOSITION_PASS ' + args.registration_name)


if __name__ == '__main__':
    main()
