"""Read an unpacked base and export individual parameters with PortRead."""
import hashlib, json, subprocess, sys, tempfile
from pathlib import Path
P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parents[1]
EXE = P / 'tools/EldenNR-PortKit/PortRead/bin/Release/net8.0/PortRead.exe'
DEFS = P / 'tools/WitchyBND-3.0.1.0/Assets/Paramdex/NR/Defs'
def head():
    return {'packageId': 'base'}, W / 'base'
def eff(rel, root=None):
    return (root or W / 'base') / rel

def table(param, reg=None):
    reg = Path(reg or eff('regulation.bin'))

    req = {'game': 'nr', 'defs': str(DEFS), 'regulation': str(reg), 'params': [{'param': param, 'ids': '*'}]}
    with tempfile.TemporaryDirectory() as d:
        rq = Path(d) / 'req.json'
        out = Path(d) / 'out.json'
        rq.write_text(json.dumps(req))
        r = subprocess.run([str(EXE), str(rq), str(out)], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError(r.stdout + r.stderr)
        data = json.load(open(out, encoding='utf-8'))

    return data

def rows(param, reg=None):
    return table(param, reg)['params'][param]['rows']

def byid(param, reg=None):
    out = {}
    for r in rows(param, reg):
        out.setdefault(r['id'], r['cells'])
    return out

def nz(c):
    return {k: v for k, v in c.items() if v not in (0, 0.0, -1, False, '', None)}
