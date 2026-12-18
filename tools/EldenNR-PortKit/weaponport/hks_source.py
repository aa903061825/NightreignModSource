"""Readable ERR c0000.hks, cached per source sha256 in cache/weaponport/hks/<sha16>/:
source-decoded-strings.hks (q(<n>) string obfuscation decoded in an isolated Lua 5.1), source-readable.hks
(constant arithmetic folded), definitions.json and tables.json (top-level tables of the loaded main chunk).
Lifted from melee5  hks-inspect.py + hks-fold.py.

    py -3 -X utf8 hks_source.py [hks]   -> prints the cache directory
"""
from pathlib import Path
import hashlib
import json
import operator
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from core import CACHE, ERR  # noqa: E402

LUA_PYTHON = Path(sys.executable)  # use the project's configured interpreter and matching lupa.lua51


def readable(src=ERR / 'action/script/c0000.hks'):
    src = Path(src)
    A = CACHE / 'hks' / hashlib.sha256(src.read_bytes()).hexdigest()[:16]
    if (A / 'source-readable.hks').exists():
        return A
    A.mkdir(parents=True, exist_ok=True)
    # Use an interpreter that provides both lupa.lua51 and luaparser.
    import subprocess
    subprocess.run([LUA_PYTHON, '-X', 'utf8', __file__, '--inspect', str(src), str(A)], check=True)
    _fold(A)
    return A


def _inspect(src, A):
    from lupa.lua51 import LuaRuntime
    text = src.read_text(encoding='utf-8-sig')
    lua=LuaRuntime(unpack_returned_tuples=True,register_eval=False,register_builtins=False)
    # No file/network/process functions are exposed to the shipped main chunk.
    lua.execute('python=nil; os=nil; io=nil; package=nil; require=nil; dofile=nil; loadfile=nil; __steps=0; debug.sethook(function() __steps=__steps+1000; if __steps>20000000 then error("instruction limit") end end,"",1000)')
    before={k for k in lua.globals()}
    lua.execute('env=function(...) return 0 end; act=function(...) return 0 end; SetVariable=function(...) return 0 end; GetVariable=function(...) return 0 end; hkbGetVariable=function(...) return 0 end; hkbSetVariable=function(...) return 0 end')
    lua.execute('hkVector4={new=function(...) return {} end}; hkQuaternion={new=function(...) return {} end}')
    result={'source':str(src),'sha256':hashlib.sha256(src.read_bytes()).hexdigest(),'scope':'isolated Lua51 main-chunk definitions; engine not executed'}
    try:
        lua.execute(text)
        result['status']='LOADED'
    except Exception as e: result.update(status='LOAD_ERROR',error=str(e)[:1600])
    lua.execute('debug.sethook()')
    after=[k for k in lua.globals() if k not in before]
    defs=[]; tables={}
    for k in after:
        v=lua.globals()[k]; kind=lua.eval('type')(v)
        defs.append({'name':str(k),'type':kind})
        if kind=='table':
            vals=[]
            try:
                for a,b in v.items():
                    if isinstance(a,(int,float,str)) and isinstance(b,(int,float,str,bool)): vals.append([a,b])
                    elif isinstance(a,(int,float,str)) and lua.eval('type')(b)=='table':
                        nested=[]
                        for x,y in b.items():
                            if isinstance(x,(int,float,str)) and isinstance(y,(int,float,str,bool)): nested.append([x,y])
                        vals.append([a,nested])
            except Exception as e: vals.append(['ERROR',str(e)[:100]])
            tables[str(k)]=vals
    result['definitions']=defs
    upvalues=[]; qfn=None
    for fnname in ['GetMoveSpeed','SetSwordArtsPointInfo','ExecAttack']:
        fn=lua.globals()[fnname]
        if fn is None: continue
        for i in range(1,30):
            item=lua.eval('debug.getupvalue')(fn,i)
            if item is None: break
            name,value=item; upvalues.append({'function':fnname,'name':name,'type':lua.eval('type')(value)})
            if name=='q': qfn=value
    result['selectedUpvalues']=upvalues
    if qfn is not None:
        replacements=[]
        for m in re.finditer(r'\bq\(',text):
            start=m.end(); pos=start; depth=1
            while pos<len(text) and depth:
                if text[pos]=='(': depth+=1
                elif text[pos]==')': depth-=1
                pos+=1
            expr=text[start:pos-1]
            if not re.fullmatch(r'[0-9+*/().\-\s]+',expr): continue
            number=lua.eval('('+expr+')'); decoded=qfn(number)
            if not isinstance(decoded,str): continue
            literal='"'+''.join(('\\%03d'%ord(ch)) if ord(ch)<32 or ch in ['"','\\'] else ch for ch in decoded)+'"'
            replacements.append((m.start(),pos,literal))
        out=text
        for start,end,value in reversed(replacements): out=out[:start]+value+out[end:]
        (A/'source-decoded-strings.hks').write_text(out,encoding='utf-8')
        result['decodedConstantStrings']=len(replacements)
    else:
        if re.search(r'\bq\s*\(', text):
            raise ValueError('Source has q() calls but its decoder could not be resolved')
        (A/'source-decoded-strings.hks').write_text(text, encoding='utf-8')
        result['decodedConstantStrings']=0
    result['sourceTextShape']={'characters':len(text),'functionKeywordCount':len(re.findall(r'\bfunction\b',text)),'tail':text[-900:]}
    (A/'definitions.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    (A/'tables.json').write_text(json.dumps(tables,ensure_ascii=False,indent=2),encoding='utf-8')



def _fold(A):
    from luaparser import ast, astnodes
    ops={'AddOp':operator.add,'SubOp':operator.sub,'MultOp':operator.mul,'FloatDivOp':operator.truediv,'ExpoOp':operator.pow,'ModOp':operator.mod}
    count=0
    def fold(obj):
        nonlocal count
        if isinstance(obj,list): return [fold(x) for x in obj]
        if not isinstance(obj,astnodes.Node): return obj
        for key,value in list(vars(obj).items()):
            if not key.startswith('_') and isinstance(value,(list,astnodes.Node)): setattr(obj,key,fold(value))
        name=type(obj).__name__
        if name in ops and isinstance(obj.left,astnodes.Number) and isinstance(obj.right,astnodes.Number):
            try:
                value=ops[name](obj.left.n,obj.right.n)
                if isinstance(value,(int,float)) and abs(value)<1e14:
                    count+=1
                    return astnodes.Number(int(value) if value==int(value) else value)
            except (ValueError,ZeroDivisionError,OverflowError): pass
        if name=='UMinusOp' and isinstance(obj.operand,astnodes.Number):
            count+=1; return astnodes.Number(-obj.operand.n)
        return obj
    source=(A/'source-decoded-strings.hks').read_text(encoding='utf-8')
    tree=ast.parse(source)
    tree=fold(tree)
    result=ast.to_lua_source(tree)
    (A/'source-readable.hks').write_text(result,encoding='utf-8')


if __name__ == '__main__':
    if sys.argv[1:2] == ['--inspect']:
        _inspect(Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        print(readable(*sys.argv[1:2]))
