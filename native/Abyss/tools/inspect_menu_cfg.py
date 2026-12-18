"""Follow direct branch islands in the pinned menu methods; read-only, never loads the game."""
from pathlib import Path
from collections import deque
import argparse, hashlib, json
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64, CS_GRP_JUMP, CS_GRP_RET
from capstone.x86 import X86_OP_IMM, X86_OP_MEM


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--game',type=Path,required=True)
    p.add_argument('--survey',type=Path,required=True)
    p.add_argument('--out',type=Path,required=True)
    p.add_argument('--rva',type=lambda s:int(s,0),action='append',default=[])
    p.add_argument('--ret-islands',action='store_true',help='Track finite constants and abstract stack through push/ret islands')
    a=p.parse_args()
    raw=a.game.read_bytes(); digest=hashlib.sha256(raw).hexdigest()
    survey=json.loads(a.survey.read_text(encoding='utf-8-sig'))
    if digest != survey['sha256']: raise RuntimeError('Pinned game identity changed')
    pe=pefile.PE(data=raw,fast_load=True); base=pe.OPTIONAL_HEADER.ImageBase
    dis=Cs(CS_ARCH_X86,CS_MODE_64);dis.detail=True
    cache={}
    def decode(rva):
        if rva in cache:return cache[rva]
        sec=pe.get_section_by_rva(rva)
        if sec is None or not sec.Characteristics&0x20000000:return None
        ins=next(dis.disasm(pe.get_data(rva,16),base+rva,count=1),None)
        cache[rva]=ins;return ins
    text=[];reports=[]
    entries=a.rva or survey['methods']
    for index,entry in enumerate(entries):
        pending=deque([entry]);visited={};calls=set();stops=[]
        while pending:
            pc=pending.popleft()
            if pc in visited:continue
            if len(visited)>20000:raise RuntimeError(f'CFG instruction safety limit: {entry:x}')
            ins=decode(pc)
            if ins is None:stops.append(dict(rva=pc,why='non-executable/undecodable'));continue
            visited[pc]=ins
            if ins.mnemonic=='call' and ins.operands and ins.operands[0].type==X86_OP_IMM:
                calls.add(ins.operands[0].imm-base)
            if ins.group(CS_GRP_RET) or ins.mnemonic in ('int3','ud2'):
                continue
            if ins.group(CS_GRP_JUMP):
                if ins.operands and ins.operands[0].type==X86_OP_IMM:
                    pending.append(ins.operands[0].imm-base)
                else:stops.append(dict(rva=pc,why='indirect branch',instruction=ins.mnemonic+' '+ins.op_str))
                if ins.mnemonic=='jmp':continue
            pending.append(pc+ins.size)
        island_report=None
        if a.ret_islands:
            from static_branch_trace import StaticTrace
            def is_code(rva):
                sec=pe.get_section_by_rva(rva)
                return sec is not None and bool(sec.Characteristics&0x20000000)
            def read_constant(address,size):
                rva=address-base;sec=pe.get_section_by_rva(rva)
                if not sec or size not in (1,2,4,8):return None
                data=pe.get_data(rva,size)
                return int.from_bytes(data,'little') if len(data)==size else None
            visited,island_report=StaticTrace(decode,read_constant,base,is_code).run(entry)
            calls={x['targetRva'] for x in island_report['calls']};stops=island_report['stops']
        text.append(f'\n## method[{index}] RVA={entry:08X} instructions={len(visited)}')
        mem=[]
        for pc,ins in sorted(visited.items()):
            line=f'{pc:08X} {ins.bytes.hex():24s} {ins.mnemonic:9s} {ins.op_str}'
            text.append(line)
            for op in ins.operands:
                if op.type==X86_OP_MEM and 0x100<=op.mem.disp<=0x10000 and ins.reg_name(op.mem.base) not in ('rip','rsp','rbp'):
                    mem.append(dict(rva=pc,base=ins.reg_name(op.mem.base),index=ins.reg_name(op.mem.index),offset=op.mem.disp,size=op.size,instruction=ins.mnemonic+' '+ins.op_str))
        reports.append(dict(index=index,entryRva=entry,instructions=len(visited),calls=sorted(calls),memoryOperands=mem,unresolved=stops,islandTrace=island_report))
    a.out.mkdir(parents=True,exist_ok=True)
    stem='menu-abi-cfg' if not a.rva else 'menu-abi-extra-'+('-'.join(f'{x:X}' for x in a.rva))
    if a.ret_islands:stem+='-ret'
    (a.out/(stem+'.txt')).write_text('\n'.join(text),encoding='utf-8')
    report=dict(status='STATIC_CONTROL_FLOW_SURVEY',gameSha256=digest,gameExecuted=False,methods=reports)
    (a.out/(stem+'.json')).write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps(dict(status=report['status'],methods=len(reports),instructions=sum(x['instructions'] for x in reports),unresolved=sum(len(x['unresolved']) for x in reports),report=str(a.out/(stem+'.json')))))

if __name__=='__main__':main()
