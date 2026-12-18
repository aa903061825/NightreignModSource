"""Freeze the inspected Nightreign recall bridge ABI; refuse other executable bytes."""
import argparse, hashlib, json, struct
from pathlib import Path
import pefile

EXPECTED = '9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
p=argparse.ArgumentParser();p.add_argument('--game',required=True);p.add_argument('--output',required=True);a=p.parse_args()
game=Path(a.game).resolve();raw=game.read_bytes();digest=hashlib.sha256(raw).hexdigest()
if digest!=EXPECTED:raise SystemExit('Unsupported executable. Relocate and inspect ABI before supporting another version.')
pe=pefile.PE(data=raw,fast_load=True);out=Path(a.output).resolve();out.mkdir(parents=True,exist_ok=True)
def branch(event):
    index=pe.get_data(0x414794+event-904,1)[0]
    return struct.unpack('<I',pe.get_data(0x4146f8+index*4,4))[0]
assert branch(1006)==0x413b6f and branch(1005)==0x413b3f
assert pe.get_data(0x460d10,14).hex()=='488b49104885c90f85b367f2ffc3'
assert pe.get_data(0x3874d0,24).hex()=='4863c2488d144048c1e205807c0a180b7505804c0a6401c3'
specs={'Dispatch':(0x3f5960,32),'Request':(0x460d10,14),'LocalOwner':(0x3d4180,27),'NativeRequest':(0x3874d0,24)}
lines=['#pragma once','#include <cstdint>',f'inline constexpr uint32_t kTimestamp=0x{pe.FILE_HEADER.TimeDateStamp:x};',f'inline constexpr uint32_t kImageSize=0x{pe.OPTIONAL_HEADER.SizeOfImage:x};', 'inline constexpr uintptr_t kNecroVtableRva=0x2c13618;', 'inline constexpr int kRecallCommand=990191;']
signatures={}
for name,(rva,size) in specs.items():
    code=pe.get_data(rva,size);signatures[name]={'rva':rva,'hex':code.hex()}
    lines += [f'inline constexpr uintptr_t k{name}Rva=0x{rva:x};',f'inline constexpr uint8_t k{name}Bytes[]={{'+','.join('0x'+format(v,'02x') for v in code)+'};']
(out/'RecallAbi.h').write_text('\n'.join(lines)+'\n',encoding='utf-8')
(out/'abi.json').write_text(json.dumps({'game':str(game),'sha256':digest,'timestamp':pe.FILE_HEADER.TimeDateStamp,'sizeOfImage':pe.OPTIONAL_HEADER.SizeOfImage,'signatures':signatures,'proof':{'TAE1006Branch':hex(branch(1006)),'calls':'CSChrNecroBuddyModule wrapper 0x460d10 -> request 0x3874d0','modulePath':'ChrIns+0x1b8 -> modules+0x160; module+8 == ChrIns; module+0x10 == buddy state','nativeBehavior':'For slot 0..2, request only sets bit0 at state+slot*0x60+0x64 when slot status at +0x18 equals 11.','compatibility':'Call wrapper; retain any existing RevenantFix hook on underlying 0x3874d0. Never replace that hook.'}},indent=2),encoding='utf-8')
print('ABI PASS: Type1006 request path matches inspected executable')
