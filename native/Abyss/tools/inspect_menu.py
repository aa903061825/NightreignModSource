"""Read-only RTTI/menu ABI survey of the pinned local game; never executes it."""
from pathlib import Path
import argparse,hashlib,json,struct
import pefile
from capstone import Cs,CS_ARCH_X86,CS_MODE_64

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--game',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    raw=a.game.read_bytes();pe=pefile.PE(data=raw,fast_load=False);base=pe.OPTIONAL_HEADER.ImageBase
    sections={s.Name.rstrip(b'\0').decode():s for s in pe.sections};data=sections['.data'];rd=sections['.rdata'];db=data.get_data();rb=rd.get_data()
    name=b'.?AVMatchingBossSelectDialog@CS@@\0';where=db.find(name)
    if where<0:raise RuntimeError('MatchingBossSelectDialog RTTI missing')
    td=data.VirtualAddress+where-16;tables=[]
    for off in range(0,len(rb)-24,4):
        col=struct.unpack_from('<6I',rb,off)
        if col[0]==1 and col[1]==0 and col[3]==td and col[5]==rd.VirtualAddress+off:
            needle=struct.pack('<Q',base+rd.VirtualAddress+off);at=rb.find(needle)
            if at>=0:tables.append(rd.VirtualAddress+at+8)
    if len(tables)!=1:raise RuntimeError('Ambiguous primary vtable: '+str(tables))
    vt=tables[0];methods=[]
    for i in range(32):
        rva=struct.unpack('<Q',pe.get_data(vt+i*8,8))[0]-base
        sec=pe.get_section_by_rva(rva)
        if not sec or not sec.Characteristics&0x20000000:break
        methods.append(rva)
    ranges=[(e.struct.BeginAddress,e.struct.EndAddress) for e in pe.DIRECTORY_ENTRY_EXCEPTION]
    dis=Cs(CS_ARCH_X86,CS_MODE_64);dis.detail=False;lines=[]
    for index,rva in enumerate(methods):
        span=next(((lo,hi) for lo,hi in ranges if lo<=rva<hi),None);size=min((span[1]-rva) if span else 0x1000,0x20000)
        lines.append(f'\n## vfunc[{index}] rva=0x{rva:X} unwind={span} bytes={size}\n')
        for ins in dis.disasm(pe.get_data(rva,size),base+rva):lines.append(f'{ins.address-base:08X} {ins.bytes.hex():24s} {ins.mnemonic:9s} {ins.op_str}')
    a.out.mkdir(parents=True,exist_ok=True)
    (a.out/'menu-abi-disassembly.txt').write_text('\n'.join(lines),encoding='utf-8')
    report=dict(status='SURVEY_ONLY',game=str(a.game),sha256=hashlib.sha256(raw).hexdigest(),timestamp=pe.FILE_HEADER.TimeDateStamp,imageSize=pe.OPTIONAL_HEADER.SizeOfImage,vtableRva=vt,methods=methods,gameExecuted=False)
    (a.out/'menu-abi-survey.json').write_text(json.dumps(report,indent=2),encoding='utf-8');print(json.dumps(report))
if __name__=='__main__':main()
