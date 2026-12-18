"""NR already ships many ER rows and effects; a private copy of them only adds new ways to break.

 Vyke's Dragonbolt mapped SpEffectVfxParam 1697001 (NATIVE_SAME) to a private row and
converted FXR 303151, which NR's own commoneffects already carries, into private 30000002. The private copy lost
the enchant-size family (303152..303159) and the weapon showed no lightning.
"""
from __future__ import annotations

import json
import subprocess
from pathlib import Path

from attack_subcategory import MELEE_TAG
from effect_bank import read_banks
from nr_default_zero import ATK_FIELDS, DAMAGE, SCALED


def damaging(cells):
    return any((cells.get(f) or 0) > 0 for f in DAMAGE + SCALED)


def different_effects(pk, src, nr_effects, ids, work):
    """FXR IDs whose source copy carries other model resources than NR's same-numbered one: NR reused the number for
    its own effect, so the native file is not the source effect (melee-b ERR 402060-402062 are the thrown
    Smithscript hammer, s88240; NR's 402060 is s83020/s83021 and 402061/402062 carry no model, and NR's own Bullet
    200060100 points at them too). Both without models proves nothing and stays native."""
    banks = sorted((Path(src.path).parent / 'sfx').glob('sfxbnd_commoneffects*.ffxbnd.dcx'))
    if not ids or not banks:
        return set()
    readback, _ = read_banks(pk, [], ids, Path(work) / 'source-models', banks=banks)
    out = set()
    for i in ids:
        s, n = readback['effects'].get(str(i)), nr_effects.get(str(i))
        if s and n and {m.lower() for m in s.get('models', [])} != {m.lower() for m in n.get('models', [])}:
            out.add(i)
    return out


def dimmed_projectiles(pk, cand, base, fwd, owners, moved, native, work):
    # Only a new direct Bullet reference can be proved this way. In particular
    # never infer anything about the offset-addressed enchant families.
    pairs = {}
    for source, target in moved.items():
        refs = owners.get(source, [])
        if not refs or str(source) not in native or str(target) in native:
            continue
        if not all(p == 'Bullet' and field == 'sfxId_Bullet' and fwd.get((p, i), -1) > 0
                   and (base.get(p, i) or {}).get('cells', {}).get(field) == source
                   and base.get(p, fwd[p, i]) is None
                   and (cand.get(p, fwd[p, i]) or {}).get('cells', {}).get(field) == target
                   for p, i, field in refs):
            continue
        pairs[source] = target
    if not pairs:
        return {}
    roots = [Path(cand.path).parent, Path(base.path).parent]
    current, _ = read_banks(pk, roots, set(pairs) | set(pairs.values()), Path(work) / 'bullet-variants')
    rows = []
    for i, j in pairs.items():
        entries = [native[str(i)], current['effects'].get(str(i)), current['effects'].get(str(j))]
        if all(e and e.get('nrHeader') == 1 and not e.get('shadows') and not e.get('models') for e in entries):
            rows.append([i, j, *(e['path'] for e in entries)])
    if not rows:
        return {}
    result = subprocess.run(['node', str(Path(__file__).with_suffix('.mjs'))], input=json.dumps(rows),
                            capture_output=True, text=True, encoding='utf8', check=True)
    return json.loads(result.stdout)


def check(pk, cand, base, src, rep, closure, fwd, ext_map, work, vanilla=None):
    status = {(r['param'], r['id']): r.get('status') for r in closure.get('rows', [])}
    nr_only_fields(cand, base, src, rep, status, fwd, vanilla)
    for (param, source_id), target_id in sorted(fwd.items()):
        if target_id >= 0 and target_id != source_id and status.get((param, source_id)) == 'NATIVE_SAME':
            # A private twin works, it just adds rows to maintain; the visible breakage comes from FXR families below.
            rep.add('WARN', 'native-reuse', f'{param}:{source_id}',
                    f'NR 已有完全相同的 {param}:{source_id}，却映射成私有 {target_id}；没有要改的字段就直接引用原行',
                    expected=source_id, actual=target_id)
    moved = {source: target for (kind, source), target in ext_map.items()
             if kind == 'fxr' and target > 0 and target != source}
    if not moved:
        return
    try:
        readback, _ = read_banks(pk, [Path(base.path).parent], set(moved) | set(moved.values()), work)
    except Exception as error:
        rep.add('FAIL', 'native-reuse', '-', '基底 FXR 读取失败：' + str(error))
        return
    # ERR/CHDF repack the whole vanilla bank, so "the mod also ships it" proves nothing. The evidence that NR's copy
    # is the same effect is NR itself using that ID from the same row and field the source used.
    owners = {}
    for fxr, refs in closure.get('external', {}).get('fxr', {}).items():
        for ref in refs:
            param, rest = ref.split(':', 1)
            rid, field = rest.split('.', 1)
            owners.setdefault(int(fxr), []).append((param, int(rid.split('[')[0]), field.split('[')[0]))
    for param, rid, _ in {o for refs in owners.values() for o in refs}:
        base.fetch({param: {rid}})
    try:
        unrelated = different_effects(pk, src, readback['effects'], set(moved), work) if src is not None else set()
        variants = dimmed_projectiles(pk, cand, base, fwd, owners, moved, readback['effects'], work)
    except Exception as error:
        rep.add('FAIL', 'native-reuse', '-', '源或候选 FXR 读取比对失败：' + str(error))
        return
    for source, target in sorted(moved.items()):
        if source in unrelated:
            continue
        entry = readback['effects'].get(str(source))
        # Header byte 1 = NR's own format; 0 = a raw ER copy someone dropped into c0000, which still needs converting.
        if not entry or entry.get('nrHeader') != 1:
            continue
        live = [(p, i, f) for p, i, f in owners.get(source, []) if fwd.get((p, i), 0) >= 0]
        if owners.get(source) and not live:
            continue  # every source consumer was dropped; the mapping is unused
        same_use = [f'{p}:{i}.{f}' for p, i, f in live if (base.get(p, i) or {}).get('cells', {}).get(f) == source]
        if same_use and str(source) in variants:
            rep.add('PASS', 'native-reuse', f'FXR:{source}',
                    f'原件未变，子弹直引的私有 FXR {target} 仅降低发光和灯光倍率',
                    actual=target, nativeUse=same_use, gainChanges=variants[str(source)])
            continue
        rep.add('FAIL' if same_use else 'WARN', 'native-reuse', f'FXR:{source}',
                f'NR 自带 FXR {source}（{Path(entry["bank"]).name}）' +
                (f'，NR 的 {same_use[0]} 也用它' if same_use else '') + f'，却转成私有 {target}；' +
                ('直接引用原号，私有副本会丢掉按偏移寻址的同组特效和 NR 版本的修正' if same_use else
                 '源作者没改过就直接引用原号；改过才私有，且按偏移寻址的整组一起迁'),
                expected=source, actual=target, nativeUse=same_use)


def nr_only_fields(cand, base, src, rep, status, fwd, vanilla=None):
    """A private copy of a row NR already has must keep NR's values in the fields ER does not have.

    NR ships Vyke's SpEffect 1697000 with playerHandValue=3; the private copy 12120026 was
    written with 1, so the enchant went to the wrong hand and the weapon showed nothing. Eclipse Blade had the same
    field wrong previously.
    """
    pairs = [(p, s, t) for (p, s), t in fwd.items()
             if t >= 0 and t != s and status.get((p, s)) == 'NATIVE_DIFFERENT']
    if not pairs or src is None:
        return
    if vanilla is not None:
        # an ERR-only ID (vanilla ER lacks it) is not NR's version of the row, only the same number (melee-b :
        # ERR 900/902/903 stance effects vs NR 900-903 frost buildup); nr-default-zero rules its NR-only fields
        vanilla.fetch({p: {s for q, s, _ in pairs if q == p} for p, _, _ in pairs})
        pairs = [(p, s, t) for p, s, t in pairs if vanilla.get(p, s)]
    if not pairs:
        return
    want_src, want_base, want_cand = {}, {}, {}
    for p, s, t in pairs:
        want_src.setdefault(p, set()).add(s)
        want_base.setdefault(p, set()).add(s)
        want_cand.setdefault(p, set()).add(t)
    src.fetch(want_src)
    base.fetch(want_base)
    cand.fetch(want_cand)
    for p, s, t in sorted(pairs):
        srow, brow, crow = src.get(p, s), base.get(p, s), cand.get(p, t)
        if not (srow and brow and crow):
            continue
        sc, bc, cc = srow['cells'], brow['cells'], crow['cells']
        # NR reused the number for another weapon class: not NR's version of the source weapon (melee-e NR
        # 15500000 is a greatsword, wepType 5; ER's is the Death Knight's Longhaft Axe, 19, ported to 15520000)
        if p == 'EquipParamWeapon' and 'wepType' in sc and sc['wepType'] != bc.get('wepType'):
            continue
        # Text and icon IDs are the port's own; everything else ER lacks is NR behaviour.
        diff = {f: (bc[f], cc.get(f)) for f in bc
                if f not in sc and cc.get(f) != bc[f] and 'TextId' not in f and 'icon' not in f.lower()}
        # NR's 0 gauge charge on a row that deals no damage says nothing about a damaging copy; nr-default-zero
        # rules those two fields (melee-b NR 600000010 is a 0-damage row, ERR's same ID a 33 MV hit)
        if p == 'AtkParam_Pc' and not damaging(bc) and damaging(cc):
            for f in ATK_FIELDS:
                diff.pop(f, None)
        # Same for NR's 0 on a row NR rewrote with other damage: its 0 belongs to NR's version of the hit, and a 0 on
        # the ported one is the nr-default-zero FAIL (art-shields NR 700000350 is a MV 80 hit with gauge 0,
        # the Golden Lion Shield copy keeps ER's 150)
        if p == 'AtkParam_Pc' and damaging(cc) and any((bc.get(f) or 0) != (cc.get(f) or 0) for f in DAMAGE + SCALED):
            for f in ATK_FIELDS:
                if not bc.get(f):
                    diff.pop(f, None)
        # The 130 melee tag in slot 5 on a damaging copy is attack-subcategory's call (melee relics/affixes need it);
        # NR's same number may be another kind of hit without it (melee-e NR 600000210 is a 技艺 hit, tag 122;
        # shields NR 3200600 has no 130)
        if p == 'AtkParam_Pc' and cc.get('subCategory5') == MELEE_TAG and damaging(cc):
            diff.pop('subCategory5', None)
        if diff:
            rep.add('FAIL', 'nr-only-fields', f'{p}:{t}',
                    f'NR 自己的 {p}:{s} 在 ER 没有的字段上取值 {{字段: (NR, 本候选)}} = {diff}；私有副本照 NR 行填，'
                    '除非这正是本次要改的', nativeRow=s, fields=sorted(diff))
