"""Compute the multicast Bullet changes on the input table."""
import json, re, sys
from pathlib import Path
import homing_sim as hs

P = Path(__file__).resolve().parents[2]
DESIGN = 8.0
CONVERTED = [10402100, 10402150, 10438000, 10438050, 10601000, 10601050, 10621000, 10621050, 99304002]

def num(v):
    if isinstance(v, bool): return int(v)
    x = float(v)
    return int(x) if x.is_integer() else round(x, 6)


def table(path):
    t = Path(path).read_text(encoding='utf-8')
    arr = lambda n: [int(x) for x in re.findall(r'\d+', re.search(n + r'\[\]=\{(.*?)\};', t, re.S).group(1))]
    return arr('kSources'), arr('kRows'), arr('kKinds')


def plan_rows(reg):
    sys.path.insert(0, str(P / 'tools/EldenNR-PortKit'))
    import portkit  # noqa: E402
    src, rows, kinds = table(P / 'native/GameplayFixes/modules/homing/SpellShotTable.h')
    to_home = [i for i, b in enumerate(src) if b in CONVERTED]
    assert len(to_home) == 9 and all(kinds[i] == 1 for i in to_home)
    pick = [i for i in range(len(src)) if kinds[i] == 1]
    copy = lambda i, k: 209800000 + k * 1000 + rows[i]
    R = portkit.Regulation('nr', str(reg))
    R.fetch({'Bullet': {src[i] for i in pick} | {copy(i, k) for i in pick for k in range(4)}})
    cell = lambda b: R.rows[('Bullet', b)][0].get('cells', R.rows[('Bullet', b)][0])
    out, table_rows = [], []
    for i in pick:
        b = src[i]; c = cell(b); L = hs.straight_len(c); base = int(num(c['shootAngle']))
        conv = i in to_home
        if L < 4 and not conv: continue
        cur = [(int(num(cell(copy(i, k))['shootAngle'])) - base, int(num(cell(copy(i, k))['homingAngle']))) for k in range(4)]
        start = hs.home_rule(c) if conv else cur
        for k in range(4):
            rid = copy(i, k); cc = cell(rid)
            off, w0 = start[k]
            w = hs.need(c, off, L, w0, DESIGN)
            before_near, after_near = hs.nearest(c, cur[k][0], cur[k][1], L), hs.nearest(c, off, w, L)
            if not conv:
                better = after_near is not None and (before_near is None or after_near < before_near)
                if not better: continue
            want = {'homingAngle': w}
            if conv:
                want.update(shootAngle=base + off, isEnableAutoHoming=1, hormingStopRange=max(num(cc['hormingStopRange']), 0.5))
            fields = [{'field': f, 'before': num(cc[f]), 'after': num(v)} for f, v in want.items() if num(cc[f]) != num(v)]
            if not fields: continue
            out.append({'table': 'Bullet', 'rowId': rid, 'occurrence': 0, 'operation': 'modified', 'fields': fields})
            table_rows.append({'source': b, 'slot': k, 'row': rid, 'converted': conv, 'before': cur[k], 'after': (off, w),
                               'nearBefore': before_near, 'nearAfter': after_near})
    return out, table_rows

if __name__ == "__main__":
    rows, distances = plan_rows(Path(sys.argv[1]).resolve())
    changes = [dict(param=r["table"], rowId=r["rowId"], field=f["field"], expected=f["before"], value=f["after"])
               for r in rows for f in r["fields"]]
    with Path(sys.argv[2]).open("x", encoding="utf-8") as out:
        json.dump({"patches": changes}, out, indent=2)
