"""Read-only validation of ordinary item IDs against the pinned game codec.
No game process, executable loader, native memory writes, or native calls.
The tiny register-only leaf is decoded and evaluated from its actual operands.
"""
from __future__ import annotations
import argparse
import json
import sys
from pathlib import Path
from pe_evidence import Image
EXPECTED='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'

def check(exe: Path,report: Path,seed: int,marker: int):
    image=Image(exe)
    if image.identity()['sha256']!=EXPECTED:raise ValueError('Unsupported exact game image')
    ops=list(image.disasm(0x6c1950,21))
    if [(op.mnemonic,op.op_str) for op in ops]!=[
        ('and','ecx, 0x7fffff'),('mov','eax, 0xffffffff'),('cmp','ecx, 0x7fffff'),('cmovb','eax, ecx'),('ret','')]:
        raise ValueError('Unknown native ordinary item codec')
    def evaluate(value):
        registers={'ecx':value&0xffffffff,'eax':0};below=False
        for op in ops:
            if op.mnemonic=='ret':return registers['eax']
            operands=[t.strip() for t in op.op_str.split(',')]
            target=operands[0];rhs=registers[operands[1]] if operands[1] in registers else int(operands[1],0)
            if op.mnemonic=='and':registers[target]&=rhs
            elif op.mnemonic=='mov':registers[target]=rhs
            elif op.mnemonic=='cmp':below=registers[target]<rhs
            elif op.mnemonic=='cmovb' and below:registers[target]=rhs
        raise ValueError('No terminal return')
    results=[]
    for value,should_roundtrip in [(seed,True),(marker,True),(1040,True),(10102,True),
        (21410000,False),(21410010,False),(0x7fffff,False),(0x800000,False),(0xffffffff,True)]:
        output=evaluate(value)
        if (output==value)!=should_roundtrip:raise ValueError('Unexpected native encoding result')
        results.append({'input':value,'nativeOutput':output,'roundTrips':output==value})
    if not all(0<n<0x7fffff and evaluate(n)==n for n in (seed,marker)):raise ValueError('Unsafe ordinary item identity')
    # Assert the full quantity-add path and its category conversion still belong
    # to this pinned image; the evaluator above is not a substitute for live use.
    quantity=image.flow(0x5fdb10,2000)['instructions']
    wrapper=image.flow(0x1f05f0,600)['instructions']
    constructor=image.flow(0x6a0b20,600)['instructions']
    def calls(items,target):return any(i['mnemonic']=='call' and i['operands']==hex(image.base+target) for i in items)
    if not calls(quantity,0x1f05f0) or not calls(wrapper,0x6a0b20) or not calls(wrapper,0x1f0160) or not calls(constructor,0x6c1950):
        raise ValueError('Acquisition call graph changed')
    payload={'status':'PASS','game':image.identity(),'leafRva':'0x6C1950',
        'source':'actual decoded game instructions; register-only evaluation',
        'ordinaryItemMask':ops[0].operands[1].imm,'rows':results,'quantityPathIncludesNativeConstruction':True,
        'nativeInstructionsExecuted':False,'liveInventoryTested':False,'gameLaunched':False,'networkUsed':False}
    report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(payload,indent=2),encoding='utf-8')
    print('NATIVE_ITEM_CODEC_PASS old_seed_and_marker_do_not_roundtrip new_ids_do; acquisition_path_verified')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--exe',type=Path,required=True);p.add_argument('--report',type=Path,required=True)
    p.add_argument('--seed',type=int,required=True);p.add_argument('--marker',type=int,required=True)
    a=p.parse_args();check(a.exe,a.report,a.seed,a.marker)
