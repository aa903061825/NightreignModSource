"""Weapon hit-slot reinforce ladders and the NR shape of ailment rows ().

  hit-ladder     The game hits with spEffectBehaviorId{k} + ReinforceParamWeapon(reinforceTypeId+n).spEffectId{k+1}.
                 NR purple 300/301 add +2/+3, so a single private row is followed by whatever sits after it:
                 The poison glove 12550001 hit with 12550003 (the madness skill row) at 300 and with
                 nothing at 301. Native NR keeps every slot a ladder of rows with one ailment kind.
                 Broken ladders inherited unchanged from the base are WARN, so repairs of shipped weapons
                 see them; anything the task changed is FAIL.
  ailment-shape  Every ailment row a changed weapon or attack hits with carries the fields that the project's
                 copies of all NR player rows of that kind share (state owner, DOT chain, icon, text ...).
                 The reference is the base, not the installed NR: accepted ERR Ailments and
                 PoisonRot lifecycle components deliberately hide the native poison icon/text and
                 erase poison on rest, so every poison hit must look like that. ER rows copied in directly
                 (0.299 s duration, ER DOT 504) fail here.
"""
from __future__ import annotations

import json
import os
from collections import Counter, defaultdict

SLOTS = ("spEffectBehaviorId0", "spEffectBehaviorId1", "spEffectBehaviorId2")
OFFSETS = ("spEffectId1", "spEffectId2", "spEffectId3")
HIT_FIELDS = {"AtkParam_Pc": [f"spEffectId{i}" for i in range(5)], "Bullet": [f"spEffectId{i}" for i in range(5)]}
# Fields shown first in messages; the gate itself compares every native invariant.
KEY_FIELDS = ("stateInfo", "iconId", "spEffectTextId_1", "eraseOnBonfireRecover", "cycleOccurrenceSpEffectId",
              "replaceSpEffectId", "spCategory", "vfxId")
SHAPE_CACHE = "nr-ailment-shape.json"


def _id(v) -> bool:
    return isinstance(v, int) and v >= 0


def kinds(cells: dict, ailment_fields) -> frozenset:
    return frozenset(f for f in ailment_fields if (cells.get(f) or 0) > 0)


def ladder(reinforce: dict[int, dict], start) -> list[int]:
    out, i = [], start
    while isinstance(i, int) and i in reinforce:
        out.append(i)
        i += 1
    return out


def resolved_hits(weapon: dict, reinforce: dict[int, dict]) -> list[tuple[str, int, int, int]]:
    """(slot, slot value, reinforce row, effect actually applied) for every slot and reinforce level."""
    levels = ladder(reinforce, weapon.get("reinforceTypeId"))
    return [(slot, weapon[slot], lv, weapon[slot] + (reinforce[lv].get(OFFSETS[k]) or 0))
            for k, slot in enumerate(SLOTS) if _id(weapon.get(slot)) for lv in levels]


def ladder_issues(weapon: dict, reinforce: dict[int, dict], sp, ailment_fields) -> list[dict]:
    """Reinforce levels whose applied row is missing or a different effect than the slot's own row."""
    issues = []
    by_slot = defaultdict(list)
    for slot, value, lv, applied in resolved_hits(weapon, reinforce):
        by_slot[(slot, value)].append((lv, applied))
    for (slot, value), hits in by_slot.items():
        ref_id = value if sp(value) else None
        ref = sp(ref_id) if ref_id is not None else None
        if ref is None and any(sp(r) for _, r in hits):
            # Without the slot's own row nothing proves the offset rows belong to it (colossal
            # +1600 variants: 99070240 is absent and +2 lands on the unrelated 99070242).
            issues.append({"slot": slot, "value": value, "reinforceId": hits[0][0], "applied": value,
                           "problem": "no-reference", "expected": [],
                           "landsOn": [r for _, r in hits if sp(r)]})
        for lv, applied in hits:
            row = sp(applied)
            if row is None:
                issues.append({"slot": slot, "value": value, "reinforceId": lv, "applied": applied, "problem": "missing",
                               "expected": sorted(kinds(ref, ailment_fields)) if ref else []})
            elif ref is not None and (kinds(row, ailment_fields) != kinds(ref, ailment_fields)
                                      or row.get("stateInfo") != ref.get("stateInfo")):
                issues.append({"slot": slot, "value": value, "reinforceId": lv, "applied": applied, "problem": "different",
                               "reference": ref_id, "expected": sorted(kinds(ref, ailment_fields)),
                               "actual": sorted(kinds(row, ailment_fields)),
                               "stateInfo": [ref.get("stateInfo"), row.get("stateInfo")]})
    return issues


def shape_issues(cells: dict, shape: dict[str, dict], ailment_fields) -> list[tuple[str, dict]]:
    """(kind, {field: (actual, native)}) for each single-kind ailment row that leaves the NR invariants."""
    ks = kinds(cells, ailment_fields)
    if len(ks) != 1:
        return []
    kind = next(iter(ks))
    inv = shape.get(kind)
    if not inv:
        return []
    diff = {f: (cells.get(f), v) for f, v in inv.items() if f in cells and cells.get(f) != v}
    return [(kind, diff)] if diff else []


def reference_shape(pk, base) -> dict[str, dict]:
    """Per ailment kind, the fields shared by the base's copies of every row that installed-NR weapons (all
    reinforce levels) and player attacks hit with. Cached by native and base file identity."""
    import weapon_nr
    native = weapon_nr.native_regulation(pk)
    ident = "|".join(f"{p}|{os.stat(p).st_size}|{int(os.stat(p).st_mtime)}" for p in (native.path, base.path))
    cache = pk.TOOL / "schema" / SHAPE_CACHE
    if cache.exists():
        data = pk.load_json(cache)
        if data.get("identity") == ident:
            return data["kinds"]
    ail = pk.RULES["ailmentFields"]
    reinforce = {r["id"]: r["cells"] for r in native.column("ReinforceParamWeapon", list(OFFSETS))}
    used = set()
    for r in native.column("EquipParamWeapon", list(SLOTS) + ["reinforceTypeId"]):
        used |= {applied for *_, applied in resolved_hits(r["cells"], reinforce)}
    for r in native.column("AtkParam_Pc", HIT_FIELDS["AtkParam_Pc"]):
        used |= {v for v in r["cells"].values() if _id(v)}
    base.fetch({"SpEffectParam": used})
    rows = defaultdict(list)
    for i in used:
        row = base.get("SpEffectParam", i)
        if row and len(kinds(row["cells"], ail)) == 1:
            rows[next(iter(kinds(row["cells"], ail)))].append(row["cells"])
    out = {}
    for kind, group in rows.items():
        inv = {}
        for f in group[0]:
            if f in ail or f == "id":
                continue
            value, n = Counter(json.dumps(c.get(f)) for c in group).most_common(1)[0]
            if n == len(group):
                inv[f] = json.loads(value)
        out[kind] = inv
    pk.write_json(cache, {"identity": ident, "rows": {k: len(v) for k, v in rows.items()}, "kinds": out})
    return out


def native_families(pk) -> dict[str, list[tuple[int, list, int]]]:
    """Per ailment kind, the hit-slot ladders installed-NR weapons use: (start id, amounts +0..+3, weapon count)."""
    import weapon_nr
    native = weapon_nr.native_regulation(pk)
    ail = pk.RULES["ailmentFields"]
    starts = Counter(r["cells"][s] for r in native.column("EquipParamWeapon", list(SLOTS))
                     for s in SLOTS if _id(r["cells"].get(s)))
    native.fetch({"SpEffectParam": {i + d for i in starts for d in range(4)}})
    out = defaultdict(list)
    for start, n in starts.items():
        row = (native.get("SpEffectParam", start) or {}).get("cells")
        ks = kinds(row, ail) if row else frozenset()
        if len(ks) != 1:
            continue
        kind = next(iter(ks))
        values = [((native.get("SpEffectParam", start + d) or {}).get("cells") or {}).get(kind) for d in range(4)]
        out[kind].append((start, values, n))
    return {k: sorted(v, key=lambda x: -x[2]) for k, v in out.items()}


def design_row(pk, src, cells: dict) -> str | None:
    """Design-sheet row for a weapon whose source hit slots carry an ailment."""
    ail = pk.RULES["ailmentFields"]
    slots = [(s, cells[s]) for s in SLOTS if _id(cells.get(s))]
    src.fetch({"SpEffectParam": {v for _, v in slots}})
    found = [(s, v, k, c[k]) for s, v in slots if (c := (src.get("SpEffectParam", v) or {}).get("cells"))
             for k in kinds(c, ail)]
    if not found:
        return None
    families = native_families(pk)
    hints = []
    for kind in dict.fromkeys(k for *_, k, _ in found):
        options = "、".join(f"{s}（{'/'.join(str(x) for x in v if x is not None)}，{n} 把）" for s, v, n in families.get(kind, [])[:3])
        hints.append(f"{kind} 可用 {options or 'NR 无原生武器阶梯，按偏移连续建满整族'}")
    seen = "；".join(f"{s}={v}（{k} {amount}）" for s, v, k, amount in found)
    return (f"| 命中异常 | 源 {seen} | 游戏按「槽值 + 强化偏移」取行（ReinforceParamWeapon.spEffectId1–3，NR 紫 300/301 为 +2/+3，"
            f"第三槽不偏移）；命中槽填 NR 原生同类阶梯族的起始 ID：{'；'.join(hints)}。私有行要按偏移连续建满整族，"
            f"不能和别的效果相邻排号 | |")


def _weapon_scope(cand, objects) -> list[int]:
    roots = [i for p, i in objects if p == "EquipParamWeapon"]
    if not roots:
        return []
    ids = [r["id"] for r in cand.column("EquipParamWeapon", ["reinforceTypeId"])]
    # A root's affinity variants (+100 … +1800) are separate rows that the root object does not reach.
    return sorted({i for i in ids for w in roots if w <= i < w + 10000})


def check(pk, rep, cand, base, objects, changed: set, skip=()) -> None:
    ail = pk.RULES["ailmentFields"]
    weapons = _weapon_scope(cand, objects)
    cand.fetch({"EquipParamWeapon": set(weapons)})
    base.fetch({"EquipParamWeapon": set(weapons)})
    reinforce = {r["id"]: r["cells"] for r in cand.column("ReinforceParamWeapon", list(OFFSETS))}
    hits = {}
    for wid in weapons:
        row = cand.get("EquipParamWeapon", wid)
        if row:
            hits[wid] = resolved_hits(row["cells"], reinforce)
    attack_refs = defaultdict(set)
    for p, i in changed:
        if p in HIT_FIELDS:
            row = cand.get(p, i)
            for f in HIT_FIELDS[p]:
                v = (row or {}).get("cells", {}).get(f)
                if _id(v):
                    attack_refs[v].add(f"{p}:{i}.{f}")
    wanted = {r for h in hits.values() for *_, r in h} | {v for h in hits.values() for _, v, _, _ in h} | set(attack_refs)
    cand.fetch({"SpEffectParam": wanted})
    base.fetch({"SpEffectParam": wanted})
    sp = lambda i: (cand.get("SpEffectParam", i) or {}).get("cells")

    if "hit-ladder" not in skip:
        for wid in weapons:
            c = cand.get("EquipParamWeapon", wid)["cells"]
            b = (base.get("EquipParamWeapon", wid) or {}).get("cells")
            inherited = b is not None and all(b.get(f) == c.get(f) for f in SLOTS + ("reinforceTypeId",)) and all(
                cand.get("SpEffectParam", r) == base.get("SpEffectParam", r) for *_, r in hits[wid])
            level = "WARN" if inherited else "FAIL"
            tail = "（基底已是如此，不是本次引入）" if inherited else ""
            for issue in ladder_issues(c, reinforce, sp, ail):
                key = f"EquipParamWeapon:{wid}.{issue['slot']}"
                head = (f"{issue['slot']}={issue['value']} 在强化 ReinforceParamWeapon:{issue['reinforceId']} 实际命中 "
                        f"SpEffectParam:{issue['applied']}（槽值 + spEffectId{SLOTS.index(issue['slot']) + 1} 偏移）")
                if issue["problem"] == "no-reference":
                    rep.add(level, "hit-ladder", key, f"{issue['slot']}={issue['value']} 本行不存在，各档偏移后却落在 "
                            f"{issue['landsOn']}，无法证明是同一效果；命中槽填存在的阶梯族起始 ID{tail}", **issue)
                elif issue["problem"] == "missing":
                    rep.add(level, "hit-ladder", key, f"{head}，该行不存在，这一档没有命中效果"
                            f"{'（应为 ' + '/'.join(issue['expected']) + '）' if issue['expected'] else ''}；"
                            f"命中槽填 NR 原生同类阶梯族的起始 ID，或按偏移连续建满整族{tail}", **issue)
                else:
                    rep.add(level, "hit-ladder", key, f"{head}，它是 {'/'.join(issue['actual']) or '非异常效果'}"
                            f"（stateInfo {issue['stateInfo'][1]}），不是 {issue['reference']} 的 {'/'.join(issue['expected']) or '同一效果'}"
                            f"（stateInfo {issue['stateInfo'][0]}）；私有行不能和别的效果相邻排号{tail}", **issue)

    if "ailment-shape" in skip:
        return
    shape = reference_shape(pk, base)
    users = defaultdict(set)
    for wid, h in hits.items():
        for slot, _, lv, r in h:
            users[r].add(f"EquipParamWeapon:{wid}.{slot}@{lv}")
    for r, owners in attack_refs.items():
        users[r] |= owners
    for r, owners in sorted(users.items()):
        cells = sp(r)
        if not cells:
            continue
        for kind, diff in shape_issues(cells, shape, ail):
            ordered = sorted(diff, key=lambda f: (f not in KEY_FIELDS, KEY_FIELDS.index(f) if f in KEY_FIELDS else 0, f))
            text = "，".join(f"{f}={diff[f][0]}（NR {diff[f][1]}）" for f in ordered[:8]) + (" …" if len(diff) > 8 else "")
            own = cand.get("SpEffectParam", r) != base.get("SpEffectParam", r)
            example = sorted(owners)[0]
            if own:
                rep.add("FAIL", "ailment-shape", f"SpEffectParam:{r}",
                        f"{kind} 行被 {example} 等 {len(owners)} 处命中，但和项目里所有 NR 原生 {kind} 命中行不一样：{text}；"
                        "复用 NR 原生同类行，或从基底里的 NR 原生同类行复制全部非量值字段、只改积蓄量（不要带入 ER 行）",
                        fields=ordered, users=sorted(owners))
            else:
                rep.add("WARN", "ailment-shape", f"SpEffectParam:{r}",
                        f"{example} 命中的基底 {kind} 行和项目里的 NR 原生 {kind} 命中行不一样（{text}）；不是本次改出来的",
                        fields=ordered, users=sorted(owners))
