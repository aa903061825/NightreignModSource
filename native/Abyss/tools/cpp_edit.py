"""Small, comment/string-aware C++ function editor for the authorized source port."""
from __future__ import annotations
import re

def span(text: str, name: str) -> tuple[int,int]:
    # Names include a return-type prefix when needed to distinguish declarations.
    match=re.search(r'(?m)^'+re.escape(name)+r'\s*\(',text)
    if not match: raise ValueError('Function not found: '+name)
    start=match.start(); i=text.find('{',match.end())
    if i<0: raise ValueError('Function body not found: '+name)
    depth=0;state='code'
    while i<len(text):
        c=text[i];n=text[i+1] if i+1<len(text) else ''
        if state=='line':
            if c=='\n':state='code'
        elif state=='block':
            if c=='*' and n=='/':state='code';i+=1
        elif state in ('string','char'):
            if c=='\\':i+=1
            elif c==('"' if state=='string' else "'"):state='code'
        else:
            if c=='/' and n=='/':state='line';i+=1
            elif c=='/' and n=='*':state='block';i+=1
            elif c=='"':state='string'
            elif c=="'":state='char'
            elif c=='{':depth+=1
            elif c=='}':
                depth-=1
                if depth==0:return start,i+1
        i+=1
    raise ValueError('Unclosed function: '+name)

def replace(text: str,name: str,body: str) -> str:
    a,b=span(text,name);return text[:a]+body.strip()+text[b:]

def get(text: str,name: str) -> str:
    a,b=span(text,name);return text[a:b]
