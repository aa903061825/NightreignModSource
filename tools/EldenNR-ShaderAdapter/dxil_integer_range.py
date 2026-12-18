"""Conservative finite-value proof for the integer SSA used by DXIL CB indices.
This is read-only text analysis, not executable-code emulation. Unknown values,
cycles and oversized state spaces remain unproven. Arithmetic uses the declared
integer width; poison/undef is never accepted as a concrete index proof.
"""
from __future__ import annotations
import re
SYMBOL=r'%[-$A-Za-z0-9_.]+'
class IntegerValues:
    def __init__(self,text:str,limit:int=256):
        if not 1<=limit<=4096:raise ValueError('invalid value-set bound')
        self.limit=limit;self.defs={};self.cache={};self.active=set();self.blocked=set()
        for m in re.finditer(r'^\s+('+SYMBOL+r') = ([^\n]+)',text,re.M):
            if m[1] in self.defs:raise ValueError('duplicate SSA definition '+m[1])
            self.defs[m[1]]=m[2].split(' ;',1)[0].strip()
    def bounded(self,values):
        result=set()
        for v in values:
            result.add(v)
            if len(result)>self.limit:return None
        return frozenset(result)
    def values(self,atom:str):
        atom=atom.strip()
        if re.fullmatch(r'-?\d+',atom):return frozenset([int(atom)])
        if atom=='true':return frozenset([1])
        if atom=='false':return frozenset([0])
        if atom in ('undef','poison'):return None
        if atom in self.cache:return self.cache[atom]
        if atom in self.active or len(self.active)>=128:
            self.blocked.update(self.active);return None
        body=self.defs.get(atom)
        if body is None:return None
        if re.search(r"\b(?:undef|poison)\b",body):self.blocked.add(atom);return None
        self.active.add(atom)
        try:result=self.evaluate(body)
        finally:self.active.remove(atom)
        if atom in self.blocked or any(x in self.blocked for x in re.findall(SYMBOL,body)):
            self.blocked.add(atom);result=None
        self.cache[atom]=result;return result
    def evaluate(self,body:str):
        if re.search(r'\b(?:undef|poison)\b',body):return None
        if body.startswith(('icmp ','fcmp ')):return frozenset([0,1])
        cast=re.fullmatch(r'(zext|sext|trunc) i(\d+) ([^ ]+) to i(\d+)',body)
        if cast:
            op,src,atom,dst=cast.groups();src=int(src);dst=int(dst)
            if not 1<=src<=64 or not 1<=dst<=64:return None
            values=self.values(atom)
            if values is None and src<=8 and op in ('zext','sext'):values=self.bounded(range(1<<src))
            if values is None and dst==1 and op=='trunc':return frozenset([0,1])
            if values is None:return None
            mask=(1<<dst)-1;sm=(1<<src)-1
            def apply(v):
                v&=sm
                if op=='sext' and v&(1<<(src-1)):v-=1<<src
                return v&mask
            return self.bounded(apply(v) for v in values)
        select=re.fullmatch(r'select i1 [^,]+, i(\d+) ([^,]+), i\1 (.+)',body)
        if select:
            a=self.values(select[2]);b=self.values(select[3])
            return None if a is None or b is None else self.bounded(a|b)
        phi=re.fullmatch(r'phi i(\d+) (.+)',body)
        if phi:
            entries=re.findall(r'\[\s*([^,]+),\s*'+SYMBOL+r'\s*\]',phi[2])
            if not entries:return None
            output=set()
            for atom in entries:
                v=self.values(atom)
                if v is None:return None
                output.update(v)
                if len(output)>self.limit:return None
            return frozenset(output)
        binary=re.fullmatch(r'(add|sub|mul|shl|lshr|ashr|and|or|xor)(?: (?:nuw|nsw|exact))* i(\d+) ([^,]+), (.+)',body)
        if not binary:return None
        op,width,a,b=binary.groups();width=int(width)
        if not 1<=width<=64:return None
        mask=(1<<width)-1;a=self.values(a);b=self.values(b)
        if op=='and' and (a is None)!=(b is None):
            known=b if a is None else a
            if len(known)==1:
                k=next(iter(known))&mask;bits=[i for i in range(width)if k>>i&1]
                if 1<<len(bits)<=self.limit:
                    return frozenset(sum((n>>j&1)<<bit for j,bit in enumerate(bits))for n in range(1<<len(bits)))
        if a is None or b is None or len(a)*len(b)>self.limit*4:return None
        def calculate(x,y):
            x&=mask;y&=mask
            if op=='add':return (x+y)&mask
            if op=='sub':return (x-y)&mask
            if op=='mul':return (x*y)&mask
            if op=='and':return x&y
            if op=='or':return x|y
            if op=='xor':return x^y
            if y>=width:raise ValueError('unproven/poison oversized shift')
            if op=='shl':return (x<<y)&mask
            if op=='lshr':return x>>y
            signed=x-(1<<width)if x&(1<<(width-1))else x
            return (signed>>y)&mask
        try:return self.bounded(calculate(x,y)for x in a for y in b)
        except ValueError:return None
