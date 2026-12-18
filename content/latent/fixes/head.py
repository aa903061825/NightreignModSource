"""Read the post-ability regulation before the damage adjustment."""
import json, sys, hashlib
from pathlib import Path
P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent.parent

sys.path.insert(0, str(P / 'tools/EldenNR-PortKit'))

import portkit  # noqa
sys.stdout.reconfigure(encoding='utf-8')
ROOT = W / 'fixes/base'
SB = {'packageId': 'base'}
(W / 'data').mkdir(exist_ok=True)
def head(rel): return ROOT / rel
_reg = None
def reg():
    global _reg
    if _reg is None: _reg = portkit.Regulation('nr', str(head('regulation.bin')))
    return _reg
def row(param, rid):
    r = reg(); r.fetch({param: {rid}}); return r.get(param, rid)
def diff(c):
    return {k: v for k, v in c.items() if v not in (0, -1, 0.0, 1, 1.0, 100, '', None, 254) and not k.startswith('vowType')}
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
