"""a267 32500/32505 (two-hand heavy 1, full charge / quick release): fire wave Type 2 judge 1910 -> 9768. Two Int32, nothing else.
Input = a267.tae of the current head's c0000.anibnd (extracted here)."""
import sys, json, subprocess, pathlib, struct, hashlib
W = pathlib.Path(__file__).resolve().parent
t = W / 'a267.tae'
msha = hashlib.sha256(t.read_bytes()).hexdigest()
(W / 'tae-work').mkdir(exist_ok=True)
dump = pathlib.Path(sys.argv[1])
ops = []
bits = lambda f: struct.unpack('<I', struct.pack('<f', f))[0]
for an in json.loads(dump.read_text('utf-8-sig'))['Tae']['Animations']:
    if an['ID'] not in (32500, 32505): continue
    ev = [e for e in an['Events'] if e['Type'] == 2 and (e.get('Parameters') or {}).get('BehaviorJudgeID') == 1910]
    assert len(ev) == 1, (an['ID'], len(ev)); e = ev[0]; raw = bytes.fromhex(e['RawParameterHex'])
    off = [i for i in range(0, len(raw) - 3, 4) if struct.unpack_from('<i', raw, i)[0] == 1910]; assert len(off) == 1, off
    ops.append({'op': 'patchInt32', 'targetAnimation': an['ID'], 'match': {'type': 2, 'startTimeBits': e.get('StartTimeBits', bits(e['StartTime'])), 'endTimeBits': e.get('EndTimeBits', bits(e['EndTime'])), 'unk04': e.get('Unk04', 0), 'parametersHex': e['RawParameterHex'].upper()}, 'byteOffset': off[0], 'expected': 1910, 'value': 9768})
assert [o['targetAnimation'] for o in ops] == [32500, 32505]
(W / 'tae-work/plan.json').write_text(json.dumps({'expectedTargetSha256': msha, 'expectedSourceSha256': msha, 'preserveExactParameterBytes': True, 'reportPath': str(W / 'tae-work/report.json'), 'operations': ops}, indent=1), 'utf-8')
(W / 'tae-edits.json').write_text(json.dumps({'a267.tae': {'actions': [32500, 32505]}}), 'utf-8')
print(msha, len(ops))
