"""Read-only x64 PE/RTTI/disassembly evidence. Never opens a live process.

Uses the project's existing pefile and capstone dependencies. All addresses in
reports are RVAs; no result is by itself a declaration of ABI compatibility.
"""
from __future__ import annotations
import argparse
import bisect
import hashlib
import json
from pathlib import Path
import re
import struct
from typing import Iterable
import pefile
from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone.x86 import X86_OP_MEM, X86_OP_IMM, X86_REG_RIP
from pe_flow_state import BoundedState

class Image:
    def __init__(self, path: str | Path):
        self.path = Path(path).resolve()
        self.data = self.path.read_bytes()
        self.pe = pefile.PE(data=self.data, fast_load=True)
        if self.pe.FILE_HEADER.Machine != 0x8664:
            raise ValueError('Only x64 images are supported')
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.sections = list(self.pe.sections)
        self.md = Cs(CS_ARCH_X86, CS_MODE_64)
        self.md.detail = True
        # Read the declared exception directory directly. pefile intentionally
        # bounds its recursive unwind parser and can omit later functions in
        # very large game images (NR has >200,000 RUNTIME_FUNCTION entries).
        directory = self.pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
        self.functions = []
        if directory.VirtualAddress and directory.Size:
            raw = self.read(directory.VirtualAddress, directory.Size)
            if len(raw) % 12:
                raise ValueError('Malformed x64 exception directory size')
            for start, end, unwind in struct.iter_unpack('<III', raw):
                if start == end == unwind == 0:
                    continue
                if not (0 < start < end <= self.pe.OPTIONAL_HEADER.SizeOfImage and self.executable(start) and self.section(unwind & ~1) is not None):
                    raise ValueError(f'Invalid RUNTIME_FUNCTION: {start:#x}/{end:#x}/{unwind:#x}')
                self.functions.append((start, end))
        self.functions = sorted(set(self.functions))
        self.starts = [a for a, _ in self.functions]
    def identity(self):
        return dict(path=str(self.path),sha256=hashlib.sha256(self.data).hexdigest(), imageBase=hex(self.base), timestamp=hex(self.pe.FILE_HEADER.TimeDateStamp), imageSize=hex(self.pe.OPTIONAL_HEADER.SizeOfImage))
    def section(self, rva: int):
        return next((s for s in self.sections if s.VirtualAddress <= rva < s.VirtualAddress + s.SizeOfRawData), None)
    def raw_offset(self, rva: int, size: int = 1):
        s = self.section(rva)
        if s is None or rva + size > s.VirtualAddress + s.SizeOfRawData:
            raise ValueError(f'RVA span {rva:#x}+{size:#x} is not file-backed')
        return s.PointerToRawData + rva - s.VirtualAddress
    def rva(self, raw: int):
        s = next((s for s in self.sections if s.PointerToRawData <= raw < s.PointerToRawData + s.SizeOfRawData), None)
        return None if s is None else s.VirtualAddress + raw - s.PointerToRawData
    def read(self, rva: int, size: int):
        off = self.raw_offset(rva, size)
        return self.data[off:off+size]
    def u32(self, rva: int):
        return struct.unpack('<I', self.read(rva,4))[0]
    def u64(self, rva: int):
        return struct.unpack('<Q', self.read(rva,8))[0]
    def executable(self, rva: int):
        s = self.section(rva)
        return s is not None and bool(s.Characteristics & 0x20000000)
    def bounds(self, rva: int):
        i = bisect.bisect_right(self.starts, rva)-1
        return self.functions[i] if i >= 0 and rva < self.functions[i][1] else None
    def disasm(self, rva: int, size: int=512):
        s = self.section(rva)
        if s is None: raise ValueError('unmapped RVA')
        size = min(size, s.VirtualAddress+s.SizeOfRawData-rva)
        return list(self.md.disasm(self.read(rva,size),self.base+rva))
    def flow(self, rva: int, limit: int = 12000):
        """Follow direct control flow, not bytes skipped by protection jumps.

        Indirect jumps are explicit unresolved boundaries. Calls are recorded
        but not traversed. This is evidence discovery, not a decompiler.
        """
        todo=[rva];seen=set();instructions={};edges=[];unresolved=[]
        while todo and len(instructions)<limit:
            at=todo.pop();state=BoundedState()
            while at not in seen and len(instructions)<limit:
                seen.add(at)
                if not self.executable(at):
                    unresolved.append(dict(rva=hex(at),reason='non-executable edge'));break
                decoded=self.disasm(at,15)
                if not decoded:
                    unresolved.append(dict(rva=hex(at),reason='decode failure'));break
                i=decoded[0];instructions[at]=i
                nxt=at+i.size
                # Track only demonstrated code constants and exact stack copies.
                # Unknown aliases/calls discard evidence. State does not cross
                # basic-block entry joins, so unresolved edges stay explicit.
                ops=i.operands
                branch_value=state.value(i,ops[0]) if ops else None
                state.step(i)
                top=state.top
                if i.group(3):
                    choices=top if isinstance(top,frozenset) else (() if top is None else (top,))
                    for value in sorted(choices):
                        target=value-self.base
                        if self.executable(target):
                            kind='conditional-return-trampoline' if isinstance(top,frozenset) else 'constant-return-trampoline'
                            edges.append(dict(source=hex(at),target=hex(target),kind=kind));todo.append(target)
                        else:unresolved.append(dict(rva=hex(at),target=hex(target),reason='external constant return'))
                    break
                if i.mnemonic in ('ud2','int3'):break
                if i.group(1):
                    if len(ops)==1 and ops[0].type==X86_OP_IMM:
                        target=ops[0].imm-self.base
                        edges.append(dict(source=hex(at),target=hex(target),kind=i.mnemonic))
                        if self.executable(target):todo.append(target)
                        else:unresolved.append(dict(rva=hex(at),target=hex(target),reason='external direct branch'))
                        if i.mnemonic=='jmp':break
                    else:
                        choices=branch_value if isinstance(branch_value,frozenset) else (() if branch_value is None else (branch_value,))
                        if not choices:unresolved.append(dict(rva=hex(at),instruction=f'{i.mnemonic} {i.op_str}',reason='indirect branch'))
                        for value in sorted(choices):
                            target=value-self.base
                            if self.executable(target):
                                kind=('conditional-' if isinstance(branch_value,frozenset) else 'constant-')+('stack-branch' if ops[0].type==X86_OP_MEM else 'register-branch')
                                edges.append(dict(source=hex(at),target=hex(target),kind=kind));todo.append(target)
                            else:unresolved.append(dict(rva=hex(at),target=hex(target),reason='external constant branch'))
                        break
                at=nxt
        rows=[dict(rva=hex(at),bytes=i.bytes.hex(' '),mnemonic=i.mnemonic,operands=i.op_str) for at,i in sorted(instructions.items())]
        return dict(entry=hex(rva),instructionCount=len(rows),boundedOut=bool(todo) or len(rows)>=limit,unresolved=unresolved,edges=edges,instructions=rows)
