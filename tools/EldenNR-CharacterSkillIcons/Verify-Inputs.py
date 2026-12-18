"""Read-only executable/skill-source ABI verification, before building a candidate."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import pefile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--overlay', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
args = parser.parse_args()
contracts_path = Path(__file__).parent / 'source' / 'Contracts.h'
contracts = contracts_path.read_text(encoding='utf-8')
expected_hash = re.search(r'ExeSha256\[\] = "([0-9a-f]{64})"', contracts).group(1)
rvas = {key: int(value, 0) for key, value in re.findall(r'uintptr_t (\w+) = (0x[0-9a-f]+);', contracts)}
arrays = {key: bytes(int(x, 16) for x in re.findall(r'0x[0-9a-f]+', value))
          for key, value in re.findall(r'array<uint8_t, \d+> (\w+)\{([^}]+)\}', contracts)}
data = args.exe.read_bytes()
pe = pefile.PE(data=data, fast_load=True)
checks = []

def check(name, condition, detail):
    checks.append(dict(name=name, passed=bool(condition), detail=detail))

def at(rva, length):
    offset = pe.get_offset_from_rva(rva)
    return data[offset:offset + length]

check('supported executable SHA256', hashlib.sha256(data).hexdigest() == expected_hash, expected_hash)
for label, array in [('SkillCall', 'SkillBytes'), ('UltimateCall', 'UltimateBytes'), ('GaugeUpdate', 'GaugePrefix')]:
    check(label, at(rvas[label], len(arrays[array])) == arrays[array], hex(rvas[label]))
for label in ['SkillCall', 'UltimateCall']:
    branch = at(rvas[label], 5)
    target = rvas[label] + 5 + struct.unpack_from('<i', branch, 1)[0]
    check(label + ' target', branch[0] == 0xe8 and target == rvas['GaugeUpdate'], hex(target))
for label, slot_offset, gauge_offset in [('SkillCall', 0x1078, 0x72c8), ('UltimateCall', 0x10d8, 0x78f8)]:
    context = b'\x4c\x8d\x86' + struct.pack('<I', slot_offset)
    context += b'\x48\x8d\x8f' + struct.pack('<I', gauge_offset) + b'\x0f\x28\xce'
    check(label + ' x64 argument construction', at(rvas[label] - 17, 17) == context, context.hex())
check('gauge image descriptor offset', at(0x99a0d1, 16) == bytes.fromhex('488d5620488d8fc8010000e8efee ddff'.replace(' ', '')),
      'state+0x20 descriptor; gauge+0x1c8 image widget')
# Verify native namespace formatting from the actual category lookup table.
base = pe.OPTIONAL_HEADER.ImageBase
for category, expected in [(0, 'MENU_ItemIcon_%05d'), (3, 'MENU_MenuIcon_%05d')]:
    string_va = struct.unpack('<Q', at(0x39a9c90 + category * 8, 8))[0]
    raw = at(string_va - base, (len(expected) + 1) * 2)
    check('image namespace ' + str(category), raw.decode('utf-16-le').rstrip('\0') == expected, expected)
check('image reference native fields', at(0x7863c6, 4) == bytes.fromhex('448b4104') and
      at(0x7863da, 3) == bytes.fromhex('0fb611'), 'category=byte[ref]; ID=s32[ref+4]')
check('native effect list layout', at(0x509150, 36) == bytes.fromhex(
    '488b49084885c974150f1f8000000000395108740c488b49384885c975f232c0c3b001c3'),
    'head=effects+8; ID=node+8; next=node+0x38')
check('image descriptor reference storage', at(0x7864cd, 5) == bytes.fromhex('c644244003') and
      at(0x7864d2, 4) == bytes.fromhex('897c2444') and
      at(0x7864fb, 4) == bytes.fromhex('48894338'), 'descriptor+0x38 category; descriptor+0x3c ID')
hks = args.overlay / 'action' / 'script' / 'c0000.hks'
text = hks.read_text(encoding='utf-8-sig')
for effect in [8680000, 9778500, 9778501]:
    check('active HKS marker ' + str(effect), str(effect) in text, str(effect))
report = dict(status='PASS' if all(x['passed'] for x in checks) else 'FAIL',
              exe=str(args.exe.resolve()), exeSha256=hashlib.sha256(data).hexdigest(),
              contractsSha256=hashlib.sha256(contracts_path.read_bytes()).hexdigest(),
              hks=str(hks.resolve()), hksSha256=hashlib.sha256(hks.read_bytes()).hexdigest(), checks=checks)
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
for item in checks:
    if not item['passed']: print('FAIL:', item['name'], item['detail'])
print(report['status'], 'read-only native/skill input contract')
raise SystemExit(0 if report['status'] == 'PASS' else 3)
