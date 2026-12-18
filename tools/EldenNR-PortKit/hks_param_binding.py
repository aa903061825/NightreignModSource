"""New HKS identity branches must be reachable from the candidate PARAM.

Adding `c_SwordArtsID == 332/333` routes while both skills
kept swordArtsType=0; its own Lua harness assigned c_SwordArtsID by hand, so
every case passed and the skills never routed in game.

Judged here, relative to the base HKS only:
  c_SwordArtsID == N     some SwordArtsParam.swordArtsType maps to N through
                         NRColossalSemanticArt (what GetSwordArtInfo returns)
  special category N     some EquipParamWeapon.spAtkcategory equals N
                         (comparisons and indexed literal keys, the same reader
                         as tae-category-identity)
Static reachability only; it does not prove the branch plays correctly.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
ADAPTER = TOOLS / 'HksSemanticAdapter'
REPLAY = TOOLS / 'EldenNR-ComponentReplay'
HKS = 'action/script/c0000.hks'


def _lex(text: str):
    if str(ADAPTER) not in sys.path:
        sys.path.insert(0, str(ADAPTER))
    import HksSemanticAdapter as hks
    return hks.lex_hks(text)


def sword_art_comparisons(text: str) -> dict[int, list[int]]:
    """value -> source lines of `c_SwordArtsID ==/~= N` in either operand order."""
    tokens = _lex(text)
    found: dict[int, list[int]] = {}
    for i in range(1, len(tokens) - 1):
        if tokens[i].value not in ('==', '~='):
            continue
        for x, y in ((tokens[i - 1], tokens[i + 1]), (tokens[i + 1], tokens[i - 1])):
            if x.kind == 'ident' and x.value == 'c_SwordArtsID' and y.kind == 'number' and re.fullmatch(r'\d+', y.value):
                found.setdefault(int(y.value), []).append(tokens[i].line)
    return found


def semantic_art_map(text: str) -> dict[int, int]:
    """Raw swordArtsType -> c_SwordArtsID as remapped by NRColossalSemanticArt (identity when absent)."""
    m = re.search(r'function\s+NRColossalSemanticArt\s*\(\s*(\w+)\s*\)(.*?)\breturn\s+\1\s*\n\s*end', text, re.S)
    if not m:
        return {}
    var = re.escape(m.group(1))
    return {int(a): int(b) for a, b in re.findall(rf'if\s+{var}\s*==\s*(\d+)\s+then\s+return\s+(\d+)\s+end', m.group(2))}


def special_category_identities(text: str) -> dict[int, list]:
    if str(REPLAY) not in sys.path:
        sys.path.insert(0, str(REPLAY))
    from hks_category_identity import category_identities
    return category_identities(text)


def derived_table_values(text: str, identities: dict[int, list]) -> set[int]:
    """Values stored in tables keyed by special category (e.g. {[208]=1}).

    A comparison against such a value is a mapped group number, not a weapon
    category; the shared occupancy reader still taints it conservatively.
    """
    tables = {e['kind'].split(':', 1)[1] for rows in identities.values() for e in rows
              if e.get('kind', '').startswith('SPECIAL_CATEGORY_TABLE_KEY:')}
    values = set()
    for table in tables:
        for body in re.findall(rf'\b{re.escape(table)}\s*=\s*\{{([^{{}}]*)\}}', text):
            values.update(int(v) for v in re.findall(r'\[\s*\d+\s*\]\s*=\s*(\d+)', body))
    return values


def binding_issues(cand_text: str, base_text: str, art_types: list[int], special_values: set[int],
                   hks_name: str = 'c0000.hks') -> list[dict]:
    """Pure check over texts and PARAM value sets (unit-testable)."""
    issues = []
    mapping = semantic_art_map(cand_text)
    produced = {mapping.get(v, v) for v in art_types if isinstance(v, int)}
    before = sword_art_comparisons(base_text)
    for value, lines in sorted(sword_art_comparisons(cand_text).items()):
        if value in before:
            continue
        if value not in produced:
            issues.append(dict(level='FAIL', check='hks-param-binding', object=f'{hks_name}:c_SwordArtsID=={value}',
                               message=f'第 {lines[0]} 行新增 c_SwordArtsID == {value} 分支，但候选没有任何 SwordArtsParam 经 '
                                       f'GetSwordArtID→NRColossalSemanticArt 得到 {value}，这个分支在游戏里进不去；'
                                       f'检查战技 swordArtsType（对应 ER swordArtsTypeNew）。harness 手动设置 c_SwordArtsID 不算覆盖',
                               lines=lines))
        else:
            issues.append(dict(level='PASS', check='hks-param-binding', object=f'{hks_name}:c_SwordArtsID=={value}',
                               message=f'新增分支 {value} 有候选战技产出'))
    old_special = special_category_identities(base_text)
    new_special = special_category_identities(cand_text)
    derived = derived_table_values(cand_text, new_special)
    for value, evidence in sorted(new_special.items()):
        if value in old_special:
            continue
        lines = [e.get('line') for e in evidence]
        if value in derived and not any(e.get('kind', '').startswith('SPECIAL_CATEGORY_TABLE_KEY') for e in evidence):
            continue
        if value not in special_values:
            issues.append(dict(level='FAIL', check='hks-param-binding', object=f'{hks_name}:specialCategory=={value}',
                               message=f'第 {lines[0]} 行新增特殊类别 {value} 的比较／表键，但候选没有 EquipParamWeapon.spAtkcategory = {value}，'
                                       f'这个分支在游戏里进不去', lines=lines))
        else:
            issues.append(dict(level='PASS', check='hks-param-binding', object=f'{hks_name}:specialCategory=={value}',
                               message=f'新增特殊类别 {value} 有候选武器产出'))
    return issues


def check(pk, rep, cand, base, a) -> None:
    from port_gates import effective_file
    roots = [Path(cand.path).parent, Path(base.path).parent, pk.default_target_overlay()]
    cand_hks = Path(a.hks) if getattr(a, 'hks', None) else effective_file(roots, HKS)
    base_hks = Path(a.base_hks) if getattr(a, 'base_hks', None) else effective_file(roots[1:], HKS)
    if not cand_hks or not base_hks or not cand_hks.is_file() or not base_hks.is_file():
        rep.add('INFO', 'hks-param-binding', HKS, '未找到候选或基底 c0000.hks，跳过；可用 --hks/--base-hks 指定')
        return
    cand_text = cand_hks.read_text(encoding='utf-8-sig')
    base_text = base_hks.read_text(encoding='utf-8-sig')
    if cand_text == base_text:
        rep.add('INFO', 'hks-param-binding', HKS, 'c0000.hks 与基底相同（UNCHANGED）')
        return
    art_types = [r['cells'].get('swordArtsType') for r in cand.column('SwordArtsParam', ['swordArtsType'])]
    special = {r['cells'].get('spAtkcategory') for r in cand.column('EquipParamWeapon', ['spAtkcategory'])}
    for item in binding_issues(cand_text, base_text, art_types, special):
        rep.add(item.pop('level'), item.pop('check'), item.pop('object'), item.pop('message'), **item)
