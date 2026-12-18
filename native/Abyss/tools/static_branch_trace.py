"""Bounded static x64 branch-island analysis. Never executes an input PE.
Tracks only finite constants and an abstract stack; unknown values stay unknown.
Used by inspect_menu_cfg.py for the pinned local menu's push/ret branch islands.
"""
from collections import deque
from itertools import product
from capstone import CS_GRP_JUMP, CS_GRP_RET
from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG

MASK=(1<<64)-1
STACK=1<<48

def canonical(name):
    aliases={'eax':'rax','ax':'rax','al':'rax','ah':'rax','ebx':'rbx','bx':'rbx','bl':'rbx','bh':'rbx',
             'ecx':'rcx','cx':'rcx','cl':'rcx','ch':'rcx','edx':'rdx','dx':'rdx','dl':'rdx','dh':'rdx',
             'esi':'rsi','si':'rsi','sil':'rsi','edi':'rdi','di':'rdi','dil':'rdi',
             'ebp':'rbp','bp':'rbp','bpl':'rbp','esp':'rsp','sp':'rsp','spl':'rsp'}
    if name in aliases:return aliases[name]
    if name.startswith('r') and name[-1:] in ('d','w','b') and name[1:-1].isdigit():return name[:-1]
    return name

def finite(values):
    s=frozenset(v&MASK for v in values)
    return s if 0<len(s)<=8 else None

def union(a,b):
    return finite(a|b) if a is not None and b is not None else None

def calc(a,b,fn):
    if a is None or b is None:return None
    try:return finite(fn(x,y) for x,y in product(a,b))
    except (ValueError,ZeroDivisionError,OverflowError):return None

class State:
    def __init__(self):self.reg={'rsp':frozenset([STACK])};self.mem={}
    def copy(self):
        n=State();n.reg=self.reg.copy();n.mem=self.mem.copy();return n
    def merge(self,other):
        changed=False
        for dst,src in ((self.reg,other.reg),(self.mem,other.mem)):
            for k in set(dst)|set(src):
                old=dst.get(k);new=union(old,src.get(k))
                if old!=new:dst[k]=new;changed=True
        return changed

class StaticTrace:
    def __init__(self,decode,read_constant,image_base,is_code):
        self.decode=decode;self.read_constant=read_constant;self.base=image_base;self.is_code=is_code
    def address(self,s,ins,op):
        m=op.mem
        base=frozenset([ins.address+ins.size]) if ins.reg_name(m.base)=='rip' else s.reg.get(canonical(ins.reg_name(m.base))) if m.base else frozenset([0])
        idx=s.reg.get(canonical(ins.reg_name(m.index))) if m.index else frozenset([0])
        return calc(base,idx,lambda x,y:x+y*m.scale+m.disp)
    def get(self,s,ins,op):
        if op.type==X86_OP_IMM:return finite([op.imm])
        if op.type==X86_OP_REG:
            v=s.reg.get(canonical(ins.reg_name(op.reg)))
            return finite(x&((1<<(op.size*8))-1) for x in v) if v is not None else None
        if op.type==X86_OP_MEM:
            addrs=self.address(s,ins,op)
            if addrs is None:return None
            result=set()
            for at in addrs:
                v=s.mem.get((at,op.size))
                if v is None and not STACK-0x100000<=at<=STACK+0x100000:
                    value=self.read_constant(at,op.size)
                    v=finite([value]) if value is not None else None
                if v is None:return None
                result.update(v)
            return finite(result)
        return None
    def put(self,s,ins,op,value):
        if op.type==X86_OP_REG:
            key=canonical(ins.reg_name(op.reg))
            if op.size<4:
                old=s.reg.get(key);mask=(1<<(op.size*8))-1
                s.reg[key]=calc(old,value,lambda x,y:(x&~mask)|(y&mask))
            else:s.reg[key]=finite(x&((1<<(op.size*8))-1) for x in value) if value is not None else None
        elif op.type==X86_OP_MEM:
            addresses=self.address(s,ins,op)
            if addresses is not None:
                for at in addresses:
                    if STACK-0x100000<=at<=STACK+0x100000:s.mem[(at,op.size)]=value
    def run(self,entry,limit=60000):
        states={};pending=deque([(entry,State())]);visited={};calls={};ret_edges=set();stops=set();immediates=set()
        def submit(pc,state):
            if self.is_code(pc):pending.append((pc,state.copy()))
            else:stops.add((pc,'non-code target'))
        while pending:
            pc,s=pending.popleft()
            if pc in states:
                if not states[pc].merge(s):continue
                s=states[pc].copy()
            else:states[pc]=s.copy()
            if len(states)>limit:raise RuntimeError('Static CFG bound exceeded at '+hex(entry))
            ins=self.decode(pc)
            if ins is None:stops.add((pc,'undecodable'));continue
            visited[pc]=ins;ops=ins.operands;mn=ins.mnemonic
            for op in ops:
                if op.type==X86_OP_IMM and 0<=op.imm<=0xffffffff:immediates.add((pc,op.imm))
            if ins.group(CS_GRP_RET):
                sp=s.reg.get('rsp');targets=set();known=sp is not None
                if sp:
                    for at in sp:
                        v=s.mem.get((at,8));known=known and v is not None
                        if v:targets.update(v)
                if known and targets:
                    s.reg['rsp']=calc(sp,finite([8+(ops[0].imm if ops else 0)]),lambda a,b:a+b)
                    for target in targets:
                        if self.is_code(target-self.base):ret_edges.add((pc,target-self.base));submit(target-self.base,s)
                        else:stops.add((pc,'resolved ret outside image'))
                # Unknown stack top is an ordinary function return or an unresolved island;
                # recorded rather than claiming a complete control-flow proof.
                else:stops.add((pc,'unknown return target'))
                continue
            if mn in ('int3','ud2','hlt'):stops.add((pc,mn));continue
            if ins.group(CS_GRP_JUMP):
                targets=self.get(s,ins,ops[0]) if ops else None
                if targets:
                    for target in targets:submit(target-self.base,s)
                else:stops.add((pc,'unknown indirect branch'))
                if mn=='jmp':continue
            elif mn=='call':
                targets=self.get(s,ins,ops[0]) if ops else None
                if targets:
                    for target in targets:
                        if self.is_code(target-self.base):
                            key=(pc,target-self.base);args={k:sorted(s.reg[k]) for k in ('rcx','rdx','r8','r9') if s.reg.get(k)}
                            calls[key]=args
                for name in ('rax','rcx','rdx','r8','r9','r10','r11'):s.reg[name]=None
            elif mn in ('push','pushfq'):
                value=self.get(s,ins,ops[0]) if ops else None
                s.reg['rsp']=calc(s.reg.get('rsp'),finite([8]),lambda a,b:a-b)
                if s.reg.get('rsp'):
                    for at in s.reg['rsp']:s.mem[(at,8)]=value
            elif mn in ('pop','popfq'):
                sp=s.reg.get('rsp');value=None
                if sp and len(sp)==1:value=s.mem.get((next(iter(sp)),8))
                if ops:self.put(s,ins,ops[0],value)
                if not ops or canonical(ins.reg_name(ops[0].reg))!='rsp':s.reg['rsp']=calc(sp,finite([8]),lambda a,b:a+b)
            elif mn in ('mov','movabs','movzx','movsxd','movsx') and len(ops)==2:
                value=self.get(s,ins,ops[1])
                if mn in ('movsxd','movsx') and value is not None:
                    bits=ops[1].size*8;value=finite(v-(1<<bits) if v&(1<<(bits-1)) else v for v in value)
                self.put(s,ins,ops[0],value)
            elif mn=='lea' and len(ops)==2:self.put(s,ins,ops[0],self.address(s,ins,ops[1]))
            elif mn=='xchg' and len(ops)==2:
                left=self.get(s,ins,ops[0]);right=self.get(s,ins,ops[1]);self.put(s,ins,ops[0],right);self.put(s,ins,ops[1],left)
            elif mn.startswith('cmov') and len(ops)==2:self.put(s,ins,ops[0],union(self.get(s,ins,ops[0]),self.get(s,ins,ops[1])))
            elif mn in ('add','sub','xor','and','or','shl','shr','sal','imul') and len(ops)==2:
                a=self.get(s,ins,ops[0]);b=self.get(s,ins,ops[1]);fn={'add':lambda a,b:a+b,'sub':lambda a,b:a-b,'xor':lambda a,b:a^b,'and':lambda a,b:a&b,'or':lambda a,b:a|b,'shl':lambda a,b:a<<(b&63),'sal':lambda a,b:a<<(b&63),'shr':lambda a,b:a>>(b&63),'imul':lambda a,b:a*b}[mn]
                val=finite([0]) if mn in ('sub','xor') and ops[0].type==X86_OP_REG and ops[1].type==X86_OP_REG and ops[0].reg==ops[1].reg else calc(a,b,fn)
                self.put(s,ins,ops[0],val)
            elif mn in ('inc','dec','not','neg') and len(ops)==1:
                a=self.get(s,ins,ops[0]);fn={'inc':lambda a:a+1,'dec':lambda a:a-1,'not':lambda a:~a,'neg':lambda a:-a}[mn]
                self.put(s,ins,ops[0],finite(fn(x) for x in a) if a else None)
            else:
                try:
                    _,writes=ins.regs_access()
                    for r in writes:s.reg[canonical(ins.reg_name(r))]=None
                except Exception:pass
            submit(pc+ins.size,s)
        report={'entryRva':entry,'instructions':len(visited),'retIslandEdges':[list(x) for x in sorted(ret_edges)],
                'calls':[{'rva':k[0],'targetRva':k[1],'constantArgs':v} for k,v in sorted(calls.items())],
                'stops':[{'rva':x,'why':y} for x,y in sorted(stops)],'immediates':[{'rva':x,'value':y} for x,y in sorted(immediates)]}
        return visited,report
