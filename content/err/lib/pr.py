"""Batch row reader over PortRead (NR / ER regulations)."""
import json, subprocess, tempfile, os
from pathlib import Path
P = Path(__file__).resolve().parents[3]
EXE = P / 'tools/EldenNR-PortKit/PortRead/bin/Release/net8.0/PortRead.exe'
DEFS = {'nr': P / 'tools/WitchyBND-3.0.1.0/Assets/Paramdex/NR/Defs', 'er': P / 'tools/WitchyBND-3.0.1.0/Assets/Paramdex/ER/Defs'}
INPUTS = Path(__file__).resolve().parents[1] / 'inputs'
BASE_REG = str(INPUTS / 'base/regulation.bin')
ER_REG = str(INPUTS / 'er/regulation.bin')
ERR_REG = str(INPUTS / 'err/regulation.bin')
NATIVE_REG = str(INPUTS / 'nr/regulation.bin')

def read(game, reg, wanted):
    """wanted: {param: [ids] or '*'} -> {param: {id: cells}} (occurrence 0 only)."""
    req = {'game': game, 'defs': str(DEFS[game]), 'regulation': str(reg),
           'params': [{'param': p, 'ids': ids} for p, ids in wanted.items()]}
    with tempfile.TemporaryDirectory() as d:
        rq = Path(d) / 'req.json'; out = Path(d) / 'out.json'
        rq.write_text(json.dumps(req))
        r = subprocess.run([str(EXE), str(rq), str(out)], capture_output=True, text=True)
        if r.returncode: raise RuntimeError(r.stdout + r.stderr)
        data = json.load(open(out, encoding='utf-8'))
    res = {}
    for p, v in data['params'].items():
        d = res.setdefault(p, {})
        for row in v['rows']:
            if row['id'] not in d: d[row['id']] = row['cells']
    return res

from functools import cache

@cache
def table(tag, param):
    """Whole table, cached in memory. tag in {'base','er','err','native'}."""
    game, reg = {'base': ('nr', BASE_REG), 'er': ('er', ER_REG), 'err': ('er', ERR_REG), 'native': ('nr', NATIVE_REG)}[tag]
    d = read(game, reg, {param: '*'}).get(param, {})
    return d

def rows_all(tag, param):
    """All rows including duplicate IDs: list of (id, occurrence, cells)."""
    game, reg = {'base': ('nr', BASE_REG), 'er': ('er', ER_REG), 'err': ('er', ERR_REG), 'native': ('nr', NATIVE_REG)}[tag]
    req = {'game': game, 'defs': str(DEFS[game]), 'regulation': str(reg), 'params': [{'param': param, 'ids': '*'}]}
    with tempfile.TemporaryDirectory() as d:
        rq = Path(d) / 'req.json'; out = Path(d) / 'out.json'
        rq.write_text(json.dumps(req))
        r = subprocess.run([str(EXE), str(rq), str(out)], capture_output=True, text=True)
        if r.returncode: raise RuntimeError(r.stdout + r.stderr)
        data = json.load(open(out, encoding='utf-8'))
    res, occ = [], {}
    for v in data['params'].values():
        for row in v['rows']:
            o = occ.get(row['id'], 0); occ[row['id']] = o + 1
            res.append((row['id'], o, row['cells']))
    return res
