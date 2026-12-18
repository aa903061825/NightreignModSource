"""Pin the Abyss menu integration to local game bytes and committed reservations."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

import pefile


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--game', type=Path, required=True)
    p.add_argument('--survey', type=Path, required=True)
    p.add_argument('--reservations', type=Path, required=True)
    p.add_argument('--out', type=Path, required=True)
    p.add_argument('--header', type=Path, required=True)
    a = p.parse_args()
    raw = a.game.read_bytes()
    sha = hashlib.sha256(raw).hexdigest()
    survey = json.loads(a.survey.read_text(encoding='utf-8-sig'))
    if sha != survey['sha256']:
        raise ValueError('Game differs from the surveyed image')
    reservation = json.loads(a.reservations.read_text(encoding='utf-8-sig'))
    if reservation['status'] != 'PASS':
        raise ValueError('Reservations have not passed')
    rows = {r['requestId']: r['reservation'] for r in reservation['results']}
    menu = rows['abyss-native-menu-row']
    texts = rows['abyss-native-menu-text-zh']
    if menu['state'] != 'RESERVED' or menu['start'] != menu['end'] or menu['start'] == 100:
        raise ValueError('Requires one reserved menu row')
    if texts['state'] != 'RESERVED' or texts['end'] != texts['start'] + 1:
        raise ValueError('Requires two reserved FMG entries')
    pe = pefile.PE(data=raw, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    points = dict(append=0x9E77C0, getter=0x8DD300, metadata=0x1E6E50,
                  confirm=0x9EC550, construct=0x8DAC40, destroy=0x8DAD70,
                  appendCaller=0x9E9AE9, getterCaller=0x9E8B5B, metadataCaller=0x9EF1BC)
    # These call sites come from the actual reachable CFG, not a linear slice.
    for at, target in ((0x9E9AE4, points['append']), (0x9EF1B7, points['metadata'])):
        call = pe.get_data(at, 5)
        if call[0] != 0xE8 or at + 5 + struct.unpack_from('<i', call, 1)[0] != target:
            raise ValueError('Native direct-call boundary changed')
    if pe.get_data(0x9E8B58, 3) != bytes.fromhex('ff5028'):
        raise ValueError('Native target-enumeration getter changed')
    if pe.get_data(points['confirm'], 5) != bytes.fromhex('e922c73306'):
        raise ValueError('Native confirm prologue changed')
    guards = [dict(rva=rva, size=32, bytes=pe.get_data(rva, 32).hex(), name=name)
              for name, rva in points.items() if not name.endswith('Caller')]
    guards += [dict(rva=rva, size=16, bytes=pe.get_data(rva, 16).hex(), name=name)
               for name, rva in dict(appendSite=0x9E9AD1, getterSite=0x9E8B50,
                                     metadataSite=0x9EF1AF).items()]
    # Separate detail guards are checked after the entrance hooks are installed,
    # because the entrance legitimately changes its own getter prologue.
    detail_points = dict(detailBind=0x9FF3C0, detailBindCaller=0x9EF31E,
                         detailVisibility=0x777770)
    detail_guards = [dict(rva=rva, size=size, bytes=pe.get_data(rva, size).hex(), name=name)
                     for name, rva, size in (
        ('detailBind', detail_points['detailBind'], 32),
        ('detailBindSite', 0x9EF30F, 15),
        ('detailItemListBind', 0x9FFA82, 36),
        ('detailWidgetConstruct', 0x7932DA, 31),
        ('detailWidgetPrimitive', 0x794A20, 5),
        ('detailVisibility', detail_points['detailVisibility'], 32),
        ('detailVisibilityType', 0xED1381, 22),
        ('detailVisibilityConsumer', 0xED141F, 40))]
    call = pe.get_data(0x9EF319, 5)
    if call[0] != 0xE8 or 0x9EF31E + struct.unpack_from('<i', call, 1)[0] != detail_points['detailBind']:
        raise ValueError('Native detail direct-call boundary changed')
    if pe.get_data(0x9EF312, 7) != bytes.fromhex('488d8e10200000'):
        raise ValueError('Native dialog detail offset changed')
    if pe.get_data(0x9FFA97, 7) != bytes.fromhex('488d8fe0000000'):
        raise ValueError('Native ItemList binding offset changed')
    # Proven native child name at the exact binding call above.
    item_list_rva = 0x9FFA89 + struct.unpack_from('<i', pe.get_data(0x9FFA85, 4))[0]
    if pe.get_data(item_list_rva, 9) != b'ItemList\x00':
        raise ValueError('Native detail child identity changed')
    widget_vtable_rva = 0x7932E1 + struct.unpack_from('<i', pe.get_data(0x7932DD, 4))[0]
    if (widget_vtable_rva != 0x2BE4990 or
        struct.unpack('<Q', pe.get_data(widget_vtable_rva + 8, 8))[0] != base + 0x794A20 or
        pe.get_data(0x794A20, 5) != bytes.fromhex('488d4128c3') or
        pe.get_data(0xED1387, 10) != bytes.fromhex('258f000000488bd93c0a')):
        raise ValueError('Native detail widget primitive identity changed')
    # Confirm handler registration: keep exact RIP-relative and pointer references
    # as evidence. This search does not execute the game or change its files.
    refs = []
    for sec in pe.sections:
        data, start = sec.get_data(), sec.VirtualAddress
        if sec.Characteristics & 0x20000000:
            for prefix in (b'\x48\x8d', b'\x4c\x8d', b'\xe8'):
                at = -1
                while True:
                    at = data.find(prefix, at + 1)
                    if at < 0:
                        break
                    n = 5 if prefix == b'\xe8' else 7
                    if at + n > len(data):
                        continue
                    if n == 7 and (data[at+2] & 0xC7) != 5:
                        continue
                    dest = start + at + n + struct.unpack_from('<i', data, at+n-4)[0]
                    if dest == points['confirm']:
                        refs.append(dict(rva=start+at, bytes=data[at:at+n].hex()))
        else:
            needle = struct.pack('<Q', base + points['confirm'])
            at = data.find(needle)
            while at >= 0:
                refs.append(dict(rva=start+at, pointer=True))
                at = data.find(needle, at+1)
    a.out.mkdir(parents=True, exist_ok=True)
    report = dict(status='PINNED_STATIC_CONTRACT', gameSha256=sha,
                  gameExecuted=False, reservedMenuId=menu['start'],
                  nameId=texts['start'], descriptionId=texts['end'],
                  points=points, guards=guards, confirmReferences=refs,
                  detailPoints=detail_points, detailGuards=detail_guards,
                  detailOffset=0x2010, detailItemListOffset=0xE0,
                  detailWidgetVtableRva=widget_vtable_rva,
                  detailPrimitiveOffset=0x28, detailPrimitiveTypeOffset=0x20,
                  detailPrimitiveTypeMask=0x8F, detailPrimitiveType=0xA,
                  detailHiddenChild='ItemList', detailVisibilityDirtyFlag=0x40)
    (a.out/'native-entry-contract.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    lines = ['// Generated from pinned PE bytes and committed Reserve output.', '#pragma once',
             '#include "native_menu_contract.h"', 'namespace abyss_entry_contract {',
             f'inline constexpr int menuId={menu["start"]};',
             f'inline constexpr int nameId={texts["start"]};',
             f'inline constexpr int descriptionId={texts["end"]};']
    lines += [f'inline constexpr std::uint32_t {k}Rva=0x{v:X};' for k, v in points.items()]
    lines += ['inline constexpr abyss_menu_contract::Signature signatures[] = {']
    lines += ['{'+str(g['rva'])+'u,'+str(g['size'])+'u,{'+','.join('0x'+g['bytes'][i:i+2]
                for i in range(0, len(g['bytes']), 2))+'}},' for g in guards]
    lines += ['};']
    lines += [f'inline constexpr std::uint32_t {k}Rva=0x{v:X};' for k, v in detail_points.items()]
    lines += ['inline constexpr std::uint32_t detailOffset=0x2010;',
              'inline constexpr std::uint32_t detailItemListOffset=0xE0;',
              f'inline constexpr std::uint32_t detailWidgetVtableRva=0x{widget_vtable_rva:X};',
              'inline constexpr std::uint32_t detailPrimitiveOffset=0x28;',
              'inline constexpr std::uint32_t detailPrimitiveTypeOffset=0x20;',
              'inline constexpr std::uint32_t detailPrimitiveTypeMask=0x8F;',
              'inline constexpr std::uint32_t detailPrimitiveType=0xA;',
              'inline constexpr abyss_menu_contract::Signature detailSignatures[] = {']
    lines += ['{'+str(g['rva'])+'u,'+str(g['size'])+'u,{'+','.join('0x'+g['bytes'][i:i+2]
                for i in range(0, len(g['bytes']), 2))+'}},' for g in detail_guards]
    lines += ['};', '}']
    a.header.parent.mkdir(parents=True, exist_ok=True)
    a.header.write_text('\n'.join(lines)+'\n', encoding='utf-8')
    print(json.dumps(dict(status=report['status'], menuId=menu['start'], confirmReferences=refs)))


if __name__ == '__main__':
    main()
