"""Conservative, basic-block-local x64 constants for PE evidence discovery.

This is not an emulator. Only immediate/RIP constants and exact 8-byte stack
copies are tracked. Calls and unknown stack aliases invalidate evidence rather
than allowing an inferred address to cross an unproved memory effect.
"""
from capstone import CS_AC_WRITE
from capstone.x86 import X86_OP_REG, X86_OP_IMM, X86_OP_MEM, X86_REG_RIP

_ALIASES={a:r for r,aliases in {
    'rax':('eax','ax','al','ah'),'rbx':('ebx','bx','bl','bh'),
    'rcx':('ecx','cx','cl','ch'),'rdx':('edx','dx','dl','dh'),
    'rsi':('esi','si','sil'),'rdi':('edi','di','dil'),
    'rsp':('esp','sp','spl'),'rbp':('ebp','bp','bpl'),
}.items() for a in aliases}
for _n in range(8,16):
    for _s in ('d','w','b'):_ALIASES[f'r{_n}{_s}']=f'r{_n}'
def canonical(name):return _ALIASES.get(name,name)

class BoundedState:
    MAX_CELLS=128
    def __init__(self):
        self.registers={}
        self.stack={}
        self.sp=0
    def _offset(self,instruction,operand):
        if operand.type!=X86_OP_MEM:return None
        m=operand.mem
        if instruction.reg_name(m.base)=='rsp' and not m.index:return self.sp+m.disp
        return None
    def value(self,instruction,operand):
        if operand.type==X86_OP_IMM:return operand.imm
        if operand.type==X86_OP_REG:
            value=self.registers.get(canonical(instruction.reg_name(operand.reg)))
            if value is not None and operand.size<8:
                mask=(1<<(operand.size*8))-1
                return frozenset(v&mask for v in value) if isinstance(value,frozenset) else value&mask
            return value
        at=self._offset(instruction,operand)
        if at is not None and operand.size==8:return self.stack.get(at)
        return None
    def _write(self,at,size,value):
        for key in tuple(self.stack):
            if at<key+8 and key<at+size:self.stack.pop(key,None)
        if size==8 and value is not None:
            if len(self.stack)>=self.MAX_CELLS:self.stack.clear()
            self.stack[at]=value
    @property
    def top(self):return self.stack.get(self.sp)
    def step(self,i):
        ops=i.operands
        before=[self.value(i,o) for o in ops]
        old_top=self.top
        old_sp=self.sp
        # A narrow write invalidates the containing 64-bit register too.
        for reg in i.regs_access()[1]:self.registers.pop(canonical(i.reg_name(reg)),None)
        if i.group(2):
            for reg in ('rax','rcx','rdx','r8','r9','r10','r11'):self.registers.pop(reg,None)
            self.stack.clear()
            return
        if i.mnemonic in ('ret','retf'):return
        if i.mnemonic in ('push','pop') and len(ops)==1 and ops[0].size!=8:
            self.sp=0;self.stack.clear();return
        if i.mnemonic=='push' and len(ops)==1:
            self.sp-=8;self._write(self.sp,8,before[0]);return
        if i.mnemonic=='pop' and len(ops)==1:
            self.sp+=8
            if ops[0].type==X86_OP_REG and ops[0].size==8:
                reg=i.reg_name(ops[0].reg)
                if reg=='rsp':self.sp=0;self.stack.clear()
                elif old_top is not None:self.registers[reg]=old_top
            elif ops[0].type==X86_OP_MEM:
                at=self._offset(i,ops[0])
                if at is None:self.stack.clear()
                else:self._write(at,ops[0].size,old_top)
            return
        if len(ops)==2 and ops[0].type==X86_OP_REG and i.reg_name(ops[0].reg)=='rsp':
            if i.mnemonic=='lea' and ops[1].type==X86_OP_MEM and i.reg_name(ops[1].mem.base)=='rsp' and not ops[1].mem.index:
                self.sp=old_sp+ops[1].mem.disp;return
            if i.mnemonic in ('add','sub') and ops[1].type==X86_OP_IMM:
                self.sp=old_sp+(ops[1].imm if i.mnemonic=='add' else -ops[1].imm);return
        if i.mnemonic=='xchg' and len(ops)==2:
            if any(op.type==X86_OP_REG and canonical(i.reg_name(op.reg))=='rsp' for op in ops):
                self.sp=0;self.stack.clear();return
            for n,op in enumerate(ops):
                value=before[1-n]
                if op.type==X86_OP_REG and op.size==8 and value is not None:self.registers[i.reg_name(op.reg)]=value
                elif op.type==X86_OP_MEM:
                    at=self._offset(i,op)
                    if at is None:self.stack.clear()
                    else:self._write(at,op.size,value)
            return
        if i.mnemonic.startswith('cmov') and len(ops)==2 and ops[0].type==X86_OP_REG and ops[0].size==8:
            if all(value is not None for value in before):
                choices=frozenset(v for value in before for v in (value if isinstance(value,frozenset) else (value,)))
                if len(choices)<=4:self.registers[i.reg_name(ops[0].reg)]=choices
            return
        if len(ops)==2 and ops[0].type==X86_OP_REG and ops[0].size==8:
            value=None
            if i.mnemonic=='lea' and ops[1].type==X86_OP_MEM and ops[1].mem.base==X86_REG_RIP:
                value=i.address+i.size+ops[1].mem.disp
            elif i.mnemonic in ('mov','movabs'):value=before[1]
            if value is not None:self.registers[i.reg_name(ops[0].reg)]=value
        for n,op in enumerate(ops):
            if op.type!=X86_OP_MEM or not op.access&CS_AC_WRITE:continue
            at=self._offset(i,op)
            if at is None:
                if op.mem.base!=X86_REG_RIP:self.stack.clear()
            else:
                value=before[1] if n==0 and len(ops)==2 and i.mnemonic in ('mov','movabs') else None
                self._write(at,max(op.size,1),value)
        if any(i.reg_name(reg)=='rsp' for reg in i.regs_access()[1]):
            self.sp=0;self.stack.clear()
