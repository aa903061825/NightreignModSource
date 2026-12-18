"""Execute an explicitly supplied isolated Lua contract with an existing local Lua 5.0 DLL.
This verifies script logic against caller-supplied mocks, never game-engine behavior.
"""
from __future__ import annotations
import argparse, ctypes, hashlib, json
from pathlib import Path

def main() -> int:
    p=argparse.ArgumentParser();p.add_argument('--library',required=True);p.add_argument('--script',required=True);p.add_argument('--report',required=True);a=p.parse_args()
    lib=Path(a.library).resolve();script=Path(a.script).resolve();report=Path(a.report).resolve()
    data=script.read_bytes();dll=ctypes.CDLL(str(lib))
    dll.lua_open.argtypes=[];dll.lua_open.restype=ctypes.c_void_p
    dll.lua_close.argtypes=[ctypes.c_void_p];dll.lua_close.restype=None
    dll.lua_settop.argtypes=[ctypes.c_void_p,ctypes.c_int];dll.lua_settop.restype=None
    dll.luaL_loadbuffer.argtypes=[ctypes.c_void_p,ctypes.c_char_p,ctypes.c_size_t,ctypes.c_char_p];dll.luaL_loadbuffer.restype=ctypes.c_int
    dll.lua_pcall.argtypes=[ctypes.c_void_p,ctypes.c_int,ctypes.c_int,ctypes.c_int];dll.lua_pcall.restype=ctypes.c_int
    dll.lua_tostring.argtypes=[ctypes.c_void_p,ctypes.c_int];dll.lua_tostring.restype=ctypes.c_char_p
    state=dll.lua_open()
    if not state:raise RuntimeError('Lua state allocation failed')
    result={'scope':'ISOLATED_SCRIPT_WITH_DECLARED_MOCKS_NOT_GAMEPLAY','script':str(script),'scriptSha256':hashlib.sha256(data).hexdigest(),'librarySha256':hashlib.sha256(lib.read_bytes()).hexdigest()}
    try:
        for name in ['luaopen_base','luaopen_string','luaopen_table','luaopen_math']:
            f=getattr(dll,name);f.argtypes=[ctypes.c_void_p];f.restype=ctypes.c_int;f(state);dll.lua_settop(state,0)
        rc=dll.luaL_loadbuffer(state,data,len(data),str(script).encode())
        if rc==0:rc=dll.lua_pcall(state,0,0,0)
        result.update(status='PASS' if rc==0 else 'FAIL',luaStatus=rc)
        if rc:result['error']=(dll.lua_tostring(state,-1) or b'unknown').decode('utf-8','replace')
    finally:dll.lua_close(state)
    report.parent.mkdir(parents=True,exist_ok=True);report.write_text(json.dumps(result,indent=2),encoding='utf-8');print(json.dumps(result));return 0 if result['status']=='PASS' else 1
if __name__=='__main__':raise SystemExit(main())
