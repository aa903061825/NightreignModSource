"""Cross-file references a port leaves dangling (assets gates hks-speffect / wem-path).

 DLC both shipped with check/assets at zero FAIL:
  hks-speffect  the Star-Lined Sword follow-up gate kept CHDF's raw `env(GetSpEffectID, 10100058)` while the TAE now
                applies the remapped 15050027, so the window never opened. Every SpEffect id that the candidate's
                added HKS lines read, add or clear must exist in the effective regulation.
  wem-path      83 Sounds were switched to Streaming and their 60 WEMs written to sd/<id>.wem; the game streams
                from sd/wem/<first two digits>/<id>.wem (sd/<lang>/wem/... for voices), so every new sound was silent.
"""
from __future__ import annotations

import re
from pathlib import Path

SPEFFECT = re.compile(r"(?:GetSpEffectID|AddSpEffect|ClearSpEffect)\s*,\s*(\d+)")
WEM = re.compile(r"^sd/(?:[a-z]{2,6}/)?wem/(\d\d)/(\d+)\.wem$")


def hks_speffects(pk, candidate, base) -> list[dict]:
    import port_gates as g
    roots = [Path(candidate)] + ([Path(base)] if base and base != '-' else []) + [pk.default_target_overlay()]
    hks, prior = g.effective_file(roots, 'action/script/c0000.hks'), g.effective_file(roots[1:], 'action/script/c0000.hks')
    if hks is None or hks == prior:
        return []
    old = set(prior.read_text(encoding='utf-8', errors='replace').splitlines()) if prior else set()
    ids = {}
    for line in hks.read_text(encoding='utf-8', errors='replace').splitlines():
        if line not in old:
            for m in SPEFFECT.finditer(line.split('--', 1)[0]):
                ids.setdefault(int(m.group(1)), line.strip()[:120])
    if not ids:
        return []
    reg = pk.Regulation('nr', str(g.effective_file(roots, 'regulation.bin')))
    reg.fetch({'SpEffectParam': set(ids)})
    return [{'level': 'FAIL', 'check': 'hks-speffect', 'object': f'SpEffectParam:{i}',
             'message': f'本候选新增的 HKS 读／加／清 SpEffect {i}，但有效 regulation 没有这一行（源 ID 没随 TAE／参数一起重映射？）：{line}'}
            for i, line in sorted(ids.items()) if reg.get('SpEffectParam', i) is None]


def wem_paths(candidate) -> list[dict]:
    root = Path(candidate)
    items = []
    for p in sorted((root / 'sd').rglob('*.wem')) if (root / 'sd').is_dir() else []:
        rel = p.relative_to(root).as_posix().lower()
        m = WEM.match(rel)
        if not m or m.group(2)[:2] != m.group(1):
            items.append({'level': 'FAIL', 'check': 'wem-path', 'object': rel,
                          'message': f'流式 WEM 必须放在 sd/wem/<ID 前两位>/<ID>.wem，游戏不会读 {rel}，对应声音无声'})
    return items


def audit(pk, candidate, base) -> list[dict]:
    return hks_speffects(pk, candidate, base) + wem_paths(candidate)
