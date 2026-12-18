"""Read the exact supported game file; emit immutable ABI guards for this repair."""
import argparse
import hashlib
import json
from pathlib import Path
import pefile
from fixture_param import TYPES

PIN = '9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
SPANS = [('predicate', 0xea1d40, 0x320), ('legacy_dispatch', 0xea2060, 0x100),
         ('caller', 0x5111b3, 0x13), ('weapon_lookup', 0xea7fc0, 16)]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--exe', required=True, type=Path)
    ap.add_argument('--output', required=True, type=Path)
    args = ap.parse_args()
    digest = hashlib.sha256(args.exe.read_bytes()).hexdigest()
    if digest != PIN:
        raise SystemExit('Unsupported executable SHA256; no ABI or patch generated')
    pe = pefile.PE(str(args.exe), fast_load=True)
    branch = pe.get_data(0xea1e64, 6)
    assert branch == bytes.fromhex('0f87df010000')
    args.output.mkdir(parents=True, exist_ok=True)
    guards = []
    lines = ['#pragma once', '#include <cstdint>', '#include <cstddef>', 'namespace abi {',
             f'inline constexpr std::uint32_t timestamp={pe.FILE_HEADER.TimeDateStamp}u;',
             f'inline constexpr std::uintptr_t imageSize={pe.OPTIONAL_HEADER.SizeOfImage}u;',
             'inline constexpr std::uintptr_t branchRva=0xea1e64;',
             'inline constexpr std::uint8_t additionalTypes[]={' + ','.join(map(str, TYPES)) + '};',
             'inline constexpr std::uint8_t branchBytes[]={0x0f,0x87,0xdf,0x01,0x00,0x00};',
             'struct Guard { std::uintptr_t rva; const std::uint8_t* bytes; std::size_t length; };']
    for name, rva, length in SPANS:
        data = pe.get_data(rva, length)
        assert len(data) == length
        lines.append(f'inline constexpr std::uint8_t {name}[]={{' +
                     ','.join(f'0x{x:02x}' for x in data) + '};')
        guards.append({'name': name, 'rva': hex(rva), 'length': length,
                       'sha256': hashlib.sha256(data).hexdigest()})
    lines.append('inline constexpr Guard guards[]={')
    lines.extend(f'{{0x{rva:x},{name},sizeof({name})}},' for name, rva, _ in SPANS)
    lines.extend(['};', '}'])
    (args.output / 'RelicWeaponTypeAbi.generated.h').write_text('\n'.join(lines)+'\n', encoding='utf-8')
    contract = {'schema': 'EldenNR.RelicWeaponTypeFilter.Abi.v1', 'sourceGame': str(args.exe.resolve()),
                'sourceSha256': digest, 'timestamp': pe.FILE_HEADER.TimeDateStamp,
                'sizeOfImage': pe.OPTIONAL_HEADER.SizeOfImage, 'guards': guards,
                'branchRva': '0xea1e64', 'branchBefore': branch.hex(), 'additionalTypes': list(TYPES),
                'sourceGameModified': False, 'gameProcessOpened': False}
    (args.output / 'source-abi.json').write_text(json.dumps(contract, indent=2), encoding='utf-8')


if __name__ == '__main__':
    main()
