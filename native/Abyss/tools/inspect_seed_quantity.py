"""Read only the pinned quantity entry and its exception-table body from disk.

This supplementary assembly view does not execute the game or establish live
grant success. Core inventory readback remains the runtime receipt.
"""
import argparse
import hashlib
import json
from pathlib import Path
import capstone
import pefile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--game', type=Path, required=True)
parser.add_argument('--report', type=Path, required=True)
args = parser.parse_args()
image = pefile.PE(str(args.game), fast_load=True)
if image.FILE_HEADER.TimeDateStamp != 0x69e0dc2a or image.OPTIONAL_HEADER.SizeOfImage != 0x7c5d600:
    raise ValueError('Quantity ABI requires the pinned source image')
image.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY['IMAGE_DIRECTORY_ENTRY_EXCEPTION']])
rva = 0x5fdb10
body = next(e.struct for e in image.DIRECTORY_ENTRY_EXCEPTION if e.struct.BeginAddress == rva)
code = image.get_data(rva, body.EndAddress-rva)
decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
instructions = [dict(address=hex(i.address), bytes=i.bytes.hex(), mnemonic=i.mnemonic, operands=i.op_str)
                for i in decoder.disasm(code, image.OPTIONAL_HEADER.ImageBase+rva)]
report = dict(status='STATIC_ASSEMBLY_READBACK', gamePath=str(args.game.resolve()),
              gameSha256=hashlib.sha256(args.game.read_bytes()).hexdigest(),
              procedureRva=hex(rva), endRvaExclusive=hex(body.EndAddress), instructions=instructions,
              gameExecuted=False, gameModified=False, gameplay='PENDING')
args.report.parent.mkdir(parents=True, exist_ok=True)
args.report.write_text(json.dumps(report, indent=2), encoding='utf-8')
for row in instructions:
    print(row['address'], row['mnemonic'], row['operands'])
