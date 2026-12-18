"""Behavior route wrappers must be driven by this candidate's own HKS producers (assets gate route-chain).

 DLC its wrappers read the curved-sword batch's NRCurvedArtRoute/NRCurved*Motion with
values 20-24. Those variables have compact mirrors (oldCount 5-6): the SetVariable override turned 20 into
an out-of-range index for the curved batch's compacted outer selectors, which sit above the new wrappers, so
every art played the same curved-sword branch. Build readback, check and assets all passed.

  route-producer  every manual selector new in the candidate graph reads a variable that the candidate's
                  added HKS lines name (SetVariable directly or through a helper's string argument).
  route-shared    that variable must not already belong to other base HKS producers / compact mirrors:
                  their writes and NRCompact remaps overwrite the port's values. Ported weapons use the
                  shared framework variables below (EldenNR ported weapon routes), which later batches extend.
"""
from __future__ import annotations

import json
import re
from pathlib import Path

FRAMEWORK = frozenset({"Debug11", "Debug12", "Debug13", "Debug14"})
TOOL = "tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe"
LITERAL = re.compile(r'"([A-Za-z_][A-Za-z0-9_]*)"')


def bindings(g, behbnd: Path, work: Path) -> dict[str, str]:
    g.graph_inventory(behbnd, work)
    graph = work / g.digest(behbnd) / '7000500_c0000.hkx'
    out = work / (g.digest(graph) + '-selector-bindings.json')
    if not out.exists():
        g.run([g.PROJECT / TOOL, 'list-selector-bindings', g.NRREG, graph, out])
    data = json.loads(out.read_text(encoding='utf-8'))
    return {b['Selector']: b['Variable'] for b in data['Bindings']}


def literals(lines) -> set[str]:
    return {m for line in lines for m in LITERAL.findall(line.split('--', 1)[0])}


def audit(pk, candidate, base, work):
    import port_gates as g
    work = Path(work)
    roots = [Path(candidate)] + ([Path(base)] if base and base != '-' else []) + [pk.default_target_overlay()]
    beh, prior_beh = g.effective_file(roots, 'chr/c0000.behbnd.dcx'), g.effective_file(roots[1:], 'chr/c0000.behbnd.dcx')
    hks, prior_hks = g.effective_file(roots, 'action/script/c0000.hks'), g.effective_file(roots[1:], 'action/script/c0000.hks')
    if beh is None or prior_beh is None or beh == prior_beh or hks is None or prior_hks is None:
        return []
    now, before = bindings(g, beh, work), bindings(g, prior_beh, work)
    new = {s: v for s, v in now.items() if s not in before and v}
    if not new:
        return []
    old_lines = prior_hks.read_text(encoding='utf-8', errors='replace').splitlines()
    cand_lines = hks.read_text(encoding='utf-8', errors='replace').splitlines()
    old_set = set(old_lines)
    added = literals(line for line in cand_lines if line not in old_set)
    shared = literals(old_lines) - FRAMEWORK
    items = []
    for var in sorted(set(new.values())):
        selectors = sorted(s for s, v in new.items() if v == var)
        where = f"{selectors[0]} 等 {len(selectors)} 个" if len(selectors) > 1 else selectors[0]
        if var not in added:
            items.append({'level': 'FAIL', 'check': 'route-producer', 'object': var,
                          'message': f"新包装器 {where} 读 {var}，但本候选新增的 HKS 代码没有写它；HKS 写的变量和 Behavior 读的必须是同一个"})
        if var in shared:
            items.append({'level': 'FAIL', 'check': 'route-shared', 'object': var,
                          'message': f"新包装器 {where} 读的 {var} 在基底 HKS 已有其它生产者／压缩镜像，取值会被覆盖或重映射；"
                                     f"移植武器用公共路由框架 {'/'.join(sorted(FRAMEWORK))}"})
    return items
