"""Weapon model attach and dummy gates for new/changed parts binders.

model-absorp-bind   a FLVER skinned to the character skeleton needs a skeleton-bound
                    WepAbsorpPosParam row (isSkeletonBind=1) on every weapon that uses
                    it; the gloves sat on rigid fist row 42 and floated off the hand.
model-node-order    NR does not resolve FLVER nodes after a node flagged Disabled: dummies
                    or meshes on them sit at garbage positions (B08 weaponport put
                    the source's 'dymmy' behind the donor's Disabled node; 死骑士长柄斧 hit
                    capsules at 1.8e31, no damage, repels, a crash). weaponport now moves
                    Disabled nodes last (weaponport/flver_node_order.ps1).
model-dummy-parity  a ported model with the source's geometry must keep the source's
                    dummies. FlverMergeTool rigid-rehouse installs the container's dummies
                    by design (RigidRehouseCommand.cs `visual.Dummies = container.Dummies`);
                    Pata kept Katar's attack/trail points on a three-times-longer blade.
                    Restore them with `reconcile-dummies`.
Source models: ERR mod parts first, then ER vanilla data3 (read-only selective extract).
Models whose geometry differs from the same-named source are not compared (INFO).
File checks only; hit range and trails still need the user's in-game test.
"""
from __future__ import annotations

import json
import math
import os
import re
import shutil
import subprocess
from functools import lru_cache
from pathlib import Path

ABSORP = 'WepAbsorpPosParam'
BINDER = re.compile(r'^wp_a_(\d+)(_l)?\.partsbnd\.dcx$', re.I)
TOL_ABS = 0.005  # metres; copied dummies match exactly
TOL_REL = 0.01   # of the source bounding diagonal
ARCHIVES = ('DLC', 'Data0', 'Data1', 'Data2', 'Data3')  # ER weapon parts live in Data0; DLC copies win
SELECTIVE = Path(__file__).resolve().parents[1] / 'SelectiveBhdExtract/bin/Release/net8.0/SelectiveBhdExtract.exe'


def _pwsh():
    return shutil.which('pwsh') or str(Path(os.environ.get('LOCALAPPDATA', '')) / 'Microsoft/WindowsApps/pwsh.exe')


def summarize(pk, binders: list[Path], work: Path) -> dict:
    work.mkdir(parents=True, exist_ok=True)
    if not binders:
        return {}
    request, out = work / 'flver-summary-request.json', work / 'flver-summary.json'
    request.write_text(json.dumps({'binders': [str(b) for b in binders]}), encoding='utf-8')
    r = subprocess.run([_pwsh(), '-NoProfile', '-File', str(pk.TOOL / 'flver_summary.ps1'), '-RequestFile', str(request),
                        '-Out', str(out)], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if r.returncode or not out.is_file():
        raise RuntimeError(f'flver_summary.ps1 failed: {r.stderr[-1200:]}')
    data = json.loads(out.read_text(encoding='utf-8-sig'))
    return {k: (v if isinstance(v, list) else [v]) for k, v in data.items()}


def changed_binders(candidate: Path, base: Path | None, digest) -> list[Path]:
    out = []
    for p in sorted((candidate / 'parts').glob('wp_*.partsbnd.dcx')):
        if not BINDER.match(p.name):
            continue
        b = base / 'parts' / p.name if base else None
        if b is not None and b.is_file() and digest(b) == digest(p):
            continue
        out.append(p)
    return out


@lru_cache(maxsize=8)
def _archive_paths(listing: str) -> dict[str, str]:
    return {Path(p.strip()).name.lower(): p.strip() for p in Path(listing).read_text(encoding='utf-8', errors='replace').splitlines() if p.strip()}


def er_archive_files(pk, names, work: Path) -> dict[str, Path]:
    """ER vanilla files by basename, selectively extracted (one call per archive) from the read-only official archives."""
    import port_gates
    game = Path(pk.load_json(pk.PROJECT / 'tools/ERR-Port-Catalog/sources.json')['contentSource']['officialGameRoot'])
    keys = pk.PROJECT / 'tools/Nuxe-1.2.0/Nuxe 1.2.0/res/BinderKeys/EldenRing_PC'
    root = work / 'native-er'
    found: dict[str, Path] = {}
    todo: dict[str, list[str]] = {}
    for name in names:
        for archive in ARCHIVES:
            listing = keys / 'Hash' / f'{archive}.txt'
            hit = _archive_paths(str(listing)).get(name.lower()) if listing.is_file() else None
            if hit:
                found[name] = root / hit.lstrip('/')
                if not found[name].is_file():
                    todo.setdefault(archive, []).append(hit)
                break
    for archive, hits in todo.items():
        port_gates.run([SELECTIVE, game / f'{archive}.bhd', game / f'{archive}.bdt', keys / 'Key' / f'{archive}.pem', root, *hits])
    return {n: p for n, p in found.items() if p.is_file()}


def source_binders(pk, names, work: Path, source_parts=None) -> dict[str, Path]:
    """An explicit source mod's parts first (assets --source-parts, ERTE), then ERR mod parts, then ER vanilla."""
    mod = Path(pk.load_json(pk.PROJECT / 'tools/ERR-Port-Catalog/sources.json')['contentSource']['modRoot'])
    out = {n: mod / 'parts' / n for n in names if (mod / 'parts' / n).is_file()}
    if source_parts:
        out.update({n: Path(source_parts) / n for n in names if (Path(source_parts) / n).is_file()})
    out.update(er_archive_files(pk, [n for n in names if n not in out], work))
    return out


def absorp_bind_issues(binder: str, models: list[dict], weapons: list[tuple[int, int]], absorp: dict[int, dict]) -> list[dict]:
    """weapons: (weaponId, absorpParamId) rows whose equipModelId uses this binder."""
    skinned = any(m.get('skinnedToSkeleton') for m in models)
    by_row: dict[int, list[int]] = {}
    for wid, aid in weapons:
        by_row.setdefault(aid, []).append(wid)
    issues = []
    for aid, wids in sorted(by_row.items()):
        bound = bool((absorp.get(aid) or {}).get('isSkeletonBind'))
        sample = ', '.join(str(w) for w in sorted(wids)[:3]) + ('…' if len(wids) > 3 else '')
        if skinned and not bound:
            bones = sorted({b for m in models for mesh in m.get('meshes', []) for b in mesh.get('skinBones', [])})[:4]
            issues.append(dict(level='FAIL', check='model-absorp-bind', object=f'parts/{binder}',
                               message=f'模型蒙皮在角色骨架上（如 {", ".join(bones)}），但 {len(wids)} 个武器行（{sample}）的 '
                                       f'{ABSORP}:{aid} 不是骨架绑定（isSkeletonBind=0）；模型会离开手。'
                                       f'用源的骨架绑定吸附语义（先例兽爪 62）', absorpParamId=aid, weapons=sorted(wids)))
        elif not skinned and bound:
            issues.append(dict(level='WARN', check='model-absorp-bind', object=f'parts/{binder}',
                               message=f'刚性模型却用骨架绑定吸附行 {ABSORP}:{aid}（{sample}）', absorpParamId=aid))
    return issues


def node_order_issues(binder: str, models: list[dict]) -> list[dict]:
    issues = []
    for m in models:
        first = m.get('firstDisabled', -1)
        if first is None or first < 0:
            continue
        dummies = sorted({d['ref'] for d in m.get('dummies', []) if max(d.get('parent', -1), d.get('attach', -1)) > first})
        meshes = [i for i, mesh in enumerate(m.get('meshes', [])) if mesh.get('node', -1) > first]
        if dummies or meshes:
            what = '、'.join(([f'dummy {", ".join(map(str, dummies[:8]))}' + ('…' if len(dummies) > 8 else '')] if dummies else []) +
                            ([f'网格 {", ".join(map(str, meshes))}'] if meshes else []))
            issues.append(dict(level='FAIL', check='model-node-order', object=f'parts/{binder}:{m.get("member")}',
                               message=f'{what} 挂在第一个 Disabled 节点（#{first}）之后的节点上，NR 不解析这些节点，'
                                       f'判定和特效会落到垃圾坐标。用 weaponport/flver_node_order.ps1 把 Disabled 节点挪到最后',
                               firstDisabled=first, dummies=dummies, meshes=meshes))
    return issues


def _diag(bounds: dict) -> float:
    lo, hi = bounds.get('min', [0, 0, 0]), bounds.get('max', [0, 0, 0])
    return math.dist(lo, hi) if all(isinstance(x, (int, float)) for x in lo + hi) else 0.0


def same_geometry(a: dict, b: dict, tol: float) -> bool:
    """Same per-mesh vertex counts and the same bounds; a rescaled or re-cut model is not compared."""
    if sorted(m['vertices'] for m in a['meshes']) != sorted(m['vertices'] for m in b['meshes']):
        return False
    ba, bb = a.get('bounds', {}), b.get('bounds', {})
    return all(len(ba.get(k, [])) == len(bb.get(k, [])) and all(abs(x - y) <= tol for x, y in zip(ba[k], bb[k]))
               for k in ('min', 'max'))


def dummy_parity_issues(binder: str, source: list[dict], target: list[dict]) -> list[dict]:
    issues = []
    sources = {m['member'].lower(): m for m in source}
    for model in target:
        src = sources.get(model['member'].lower())
        obj = f'parts/{binder}#{model["member"]}'
        if src is None:
            issues.append(dict(level='INFO', check='model-dummy-parity', object=obj, message='源 Binder 没有同名 FLVER，不比较 dummy'))
            continue
        tol = max(TOL_ABS, TOL_REL * _diag(src.get('bounds', {})))
        if not same_geometry(src, model, tol):
            issues.append(dict(level='INFO', check='model-dummy-parity', object=obj, message='几何与同名源模型不同，不比较 dummy'))
            continue
        want: dict[int, list] = {}
        have: dict[int, list] = {}
        for d in src['dummies']:
            want.setdefault(d['ref'], []).append(d['pos'])
        for d in model['dummies']:
            have.setdefault(d['ref'], []).append(d['pos'])
        bad = []
        for ref, points in sorted(want.items()):
            pool = list(have.get(ref, []))
            for p in points:
                if not pool:
                    bad.append(f'{ref} 缺失（源 {p}）')
                    continue
                best = min(pool, key=lambda q: math.dist(p, q))
                pool.remove(best)
                if math.dist(p, best) > tol:
                    bad.append(f'{ref} 源 {p} → 候选 {best}')
        # A second model (WP_A_xxxx_1) carrying ids the source's copy lacks but the main model has: rehouse brought in
        # the container's, and the right weapon's 300s then resolved to the hidden sickle, so the great scythe's default
        # trails and 10300 lights never showed (ERTE Friede ; ER's sickle has no 300s)
        main = next((m for m in target if re.fullmatch(r'wp_a_\d+\.flver', m['member'], re.I)), None)
        if main is not None and model is not main:
            mine = {d['ref'] for d in src['dummies']}
            shadow = sorted({d['ref'] for d in model['dummies']} - mine & {d['ref'] for d in main['dummies']})
            if shadow:
                bad.append(f'源没有、却与主模型同号的 {len(shadow)} 个 dummy {shadow[:8]}{"…" if len(shadow) > 8 else ""}（会盖住主模型的同号点）')
        if bad:
            issues.append(dict(level='FAIL', check='model-dummy-parity', object=obj,
                               message=f'几何与源相同，但 {len(bad)} 处 dummy 与源不同：' + '；'.join(bad[:6])
                                       + ('…' if len(bad) > 6 else '') + '。攻击判定和拖尾跟 dummy 走，不跟刀身；'
                                       'rigid-rehouse 会装入容器的 dummy，需用 FlverMergeTool reconcile-dummies 恢复源 dummy',
                               mismatches=bad))
        else:
            issues.append(dict(level='PASS', check='model-dummy-parity', object=obj, message=f'{len(src["dummies"])} 个 dummy 与源一致'))
    return issues


def texture_parity_issues(binder: str, source: list[dict], target: list[dict]) -> list[dict]:
    """A source material naming a texture in its FLVER slot (DS3-style generic C[AMSN]_e) must keep it: NR binds parts
    textures from P[...] matbins and the generic matbin's samplers are empty, so a cleared slot draws flat grey
    (WP_A_8292_a/m/n.tif dropped by retarget-materials, the scythe looked like plastic)."""
    issues = []
    sources = {m['member'].lower(): m for m in source}
    for model in target:
        src = sources.get(model['member'].lower())
        if src is None or len(src.get('materials') or []) != len(model.get('materials') or []):
            continue
        lost = []
        for sm, tm in zip(src['materials'], model['materials']):
            for slot, path in (tm.get('textures') or {}).items():
                old = (sm.get('textures') or {}).get(slot)
                if old and not path:
                    lost.append(f"{tm['name']}.{slot.split('_snp_')[-1]}（源 {old.replace(chr(92), '/').split('/')[-1]}）")
        obj = f'parts/{binder}#{model["member"]}'
        if lost:
            issues.append(dict(level='FAIL', check='model-texture-parity', object=obj,
                               message=f'{len(lost)} 个贴图槽源模型有贴图、候选为空：' + '；'.join(lost[:6]) + ('…' if len(lost) > 6 else '')
                                       + '。通用材质的 matbin 不带贴图，槽空着就是纯灰；weaponport models 回填源贴图名', lost=lost))
        else:
            issues.append(dict(level='PASS', check='model-texture-parity', object=obj, message='源模型带的贴图槽都保留了'))
    return issues


def design_rows(pk, src, weapons: dict[int, dict], work: Path) -> dict[int, str]:
    """design-sheet row per source weapon: model skinning, source dummies and the source attach row."""
    names = {wid: f'wp_a_{c["equipModelId"]:04d}.partsbnd.dcx' for wid, c in weapons.items()
             if isinstance(c.get('equipModelId'), int) and c['equipModelId'] >= 0}
    try:
        sources = source_binders(pk, sorted(set(names.values())), Path(work) / 'source')
        summaries = summarize(pk, sorted(set(sources.values())), Path(work) / 'source-summary')
    except Exception as error:
        return {wid: f'| 模型与吸附 | 读取源模型失败：{error} | 开工时核对模型蒙皮、dummy 与吸附行 | |' for wid in weapons}
    absorp_ids = {c.get('absorpParamId') for c in weapons.values() if isinstance(c.get('absorpParamId'), int) and c['absorpParamId'] >= 0}
    src.fetch({ABSORP: absorp_ids})
    rows = {}
    for wid, c in weapons.items():
        aid = c.get('absorpParamId')
        cells = (src.get(ABSORP, aid) or {}).get('cells') if aid in absorp_ids else None
        attach = f'吸附 {ABSORP}:{aid}' + (f'（isSkeletonBind={int(bool(cells.get("isSkeletonBind")))}）' if cells else '')
        name = names.get(wid)
        binder = sources.get(name) if name else None
        if binder is None:
            rows[wid] = f'| 模型与吸附 | {name or "无模型"}：未找到源 Binder；{attach} | 开工时核对模型来源 | |'
            continue
        models = summaries.get(str(binder), [])
        if any(m.get('skinnedToSkeleton') for m in models):
            rows[wid] = (f'| 模型与吸附 | {name}：蒙皮在角色骨架上；{attach} | 吸附行跟源的骨架绑定语义，NR 没有同义行就新建；'
                         f'不沿用 NR donor 的刚性行 | |')
        else:
            dummies = len(models[0]['dummies']) if models else 0
            rows[wid] = (f'| 模型与吸附 | {name}：刚性，{dummies} 个 dummy；{attach} | 装进 NR 容器（rigid-rehouse）后用 '
                         f'reconcile-dummies 恢复源 dummy，判定与拖尾跟 dummy 走 | |')
    return rows


def audit(pk, candidate, base, work, skip=(), source_parts=None) -> list[dict]:
    import port_gates
    candidate = Path(candidate)
    base = None if base in (None, '-') else Path(base)
    work = Path(work)
    binders = changed_binders(candidate, base, port_gates.digest)
    if not binders:
        return [dict(level='INFO', check='model-gates', object='parts', message='没有新增／改变的武器模型 Binder')]
    items = []
    summaries = summarize(pk, binders, work / 'candidate')
    if 'model-node-order' not in skip:
        for path in binders:
            items.extend(node_order_issues(path.name, summaries.get(str(path), [])))
    regulation = candidate / 'regulation.bin'
    if 'model-absorp-bind' not in skip:
        if regulation.is_file():
            reg = pk.Regulation('nr', str(regulation))
            rows = reg.column('EquipParamWeapon', ['equipModelId', 'absorpParamId'])
            absorp_ids = {r['cells'].get('absorpParamId') for r in rows}
            reg.fetch({ABSORP: {a for a in absorp_ids if isinstance(a, int) and a >= 0}})
            absorp = {a: (reg.get(ABSORP, a) or {}).get('cells') for a in absorp_ids if isinstance(a, int) and a >= 0}
            by_model: dict[int, list[Path]] = {}
            for path in binders:
                by_model.setdefault(int(BINDER.match(path.name).group(1)), []).append(path)
            for model_id, paths in sorted(by_model.items()):
                weapons = [(r['id'], r['cells'].get('absorpParamId')) for r in rows if r['cells'].get('equipModelId') == model_id]
                models = [m for p in paths for m in summaries.get(str(p), [])]
                items.extend(absorp_bind_issues(paths[0].name, models, weapons, absorp))
        else:
            items.append(dict(level='INFO', check='model-absorp-bind', object='regulation.bin', message='候选 overlay 没有 regulation.bin，跳过吸附检查'))
    if 'model-dummy-parity' not in skip:
        sources = source_binders(pk, [p.name for p in binders], work / 'source', source_parts)
        source_summaries = summarize(pk, sorted(set(sources.values())), work / 'source-summary')
        for path in binders:
            src = sources.get(path.name)
            if src is None:
                items.append(dict(level='INFO', check='model-dummy-parity', object=f'parts/{path.name}', message='ERR／ER 中没有同名源 Binder，不比较 dummy'))
                continue
            items.extend(dummy_parity_issues(path.name, source_summaries.get(str(src), []), summaries.get(str(path), [])))
            items.extend(texture_parity_issues(path.name, source_summaries.get(str(src), []), summaries.get(str(path), [])))
    return items
