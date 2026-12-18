"""Plan exact ItemTableParam weight edits from matching InspectParamRows exports."""
import argparse
import collections
import functools
import hashlib
import json
from pathlib import Path


def load(path, param):
    data = json.loads(Path(path).read_text(encoding="utf-8-sig"))
    if data["param"] != param:
        raise ValueError(f"Expected {param}: {path}")
    rows = [dict(id=r["id"], name=r["name"], **{
        c["internalName"]: c["value"] for c in r["cells"]
    }) for r in data["rows"]]
    return data, rows


def allocate(weights, budget):
    total = sum(weights)
    values = [w * budget // total for w in weights]
    order = sorted(range(len(weights)), key=lambda i: (-(weights[i] * budget % total), i))
    for i in order[:budget - sum(values)]:
        values[i] += 1
    if any(v <= 0 for v in values):
        raise ValueError("Budget would disable an active variant")
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("item-tables", "custom-weapons", "weapons", "input", "output", "paramdef-dir", "plan", "report"):
        parser.add_argument("--" + arg, required=True)
    args = parser.parse_args()
    td, tables = load(args.item_tables, "ItemTableParam")
    cd, custom = load(args.custom_weapons, "EquipParamCustomWeapon")
    wd, weapons = load(args.weapons, "EquipParamWeapon")
    digest = hashlib.sha256(Path(args.input).read_bytes()).hexdigest()
    if any(d["regulationSha256"].lower() != digest for d in (td, cd, wd)):
        raise ValueError("Exports and actual input must have the same regulation identity")
    if Path(args.input).resolve() == Path(args.output).resolve():
        raise ValueError("Output must differ from input")
    cm = {r["id"]: r for r in custom}
    wm = {r["id"]: r for r in weapons}
    if len(cm) != len(custom) or len(wm) != len(weapons):
        raise ValueError("Duplicate definition IDs")
    by = collections.defaultdict(list)
    for row in tables:
        by[row["id"]].append(row)

    def identity(target):
        row = wm.get(target)
        if row is None:
            return None
        origin = row["originEquipWep"]
        if origin > 0 and origin in wm:
            # Require category and physical model agreement; never infer identity by ID offsets.
            base = wm[origin]
            if (base["wepType"], base["equipModelId"]) != (row["wepType"], row["equipModelId"]):
                return None
            return origin
        return target

    def row_families(row, trail):
        category, item = row["itemCategory"], row["itemId"]
        if category == 6 and item in cm:
            family = identity(cm[item]["targetWeaponId"])
            return frozenset([family]) if family is not None else frozenset([None])
        if category == 7:
            return families(item, trail)
        return frozenset([None])

    @functools.lru_cache(None)
    def families(tid, trail=()):
        if tid in trail or tid not in by:
            return frozenset([None])
        result = set()
        for row in by[tid]:
            if row["chanceWeight"] > 0:
                result.update(row_families(row, trail + (tid,)))
        return frozenset(result)

    patches, changes = [], []
    eligible_pools = 0
    for tid, rows in by.items():
        all_families = families(tid)
        # Only final same-category weapon selection pools. Never alter category,
        # quality, class, mixed-affinity routing or private single-weapon recipes.
        if len(all_families) < 2 or None in all_families:
            continue
        if len({wm[f]["wepType"] for f in all_families}) != 1:
            continue
        groups = collections.defaultdict(list)
        for occurrence, row in enumerate(rows):
            if row["chanceWeight"] <= 0:
                continue
            resolved = row_families(row, (tid,))
            if len(resolved) != 1 or None in resolved:
                break
            gate = (row["onlyForClass"], row["weaponTypeDiscovery"], row["eventFlagId"])
            groups[(next(iter(resolved)), gate)].append((occurrence, row))
        else:
            eligible_pools += 1
            for (family, gate), group in groups.items():
                if len(group) < 2:
                    continue
                # Different variant carriers, not duplicate identical occurrence slots.
                if len({(r["itemCategory"], r["itemId"]) for _, r in group}) < 2:
                    continue
                peer_budgets = {g[0][1]["chanceWeight"] for (f, gt), g in groups.items()
                                if f != family and gt == gate and len(g) == 1}
                if not peer_budgets:
                    continue
                if len(peer_budgets) != 1:
                    raise ValueError(f"Ambiguous same-pool peer budget: {tid}/{family}: {peer_budgets}")
                budget = next(iter(peer_budgets))
                before = [r["chanceWeight"] for _, r in group]
                if sum(before) == budget:
                    continue
                after = allocate(before, budget)
                entries = []
                for (occurrence, row), weight in zip(group, after):
                    entries.append(dict(occurrence=occurrence, itemCategory=row["itemCategory"],
                                        itemId=row["itemId"], before=row["chanceWeight"], after=weight))
                    if row["chanceWeight"] == weight:
                        continue
                    for field in ("itemCategory", "itemId", "onlyForClass", "weaponTypeDiscovery", "eventFlagId"):
                        patches.append(dict(param="ItemTableParam", rowId=tid, occurrence=occurrence,
                                            field=field, expected=row[field], value=row[field]))
                    patches.append(dict(param="ItemTableParam", rowId=tid, occurrence=occurrence,
                                        field="chanceWeight", expected=row["chanceWeight"], value=weight))
                changes.append(dict(tableId=tid, weaponRoot=family, weaponName=wm[family]["name"],
                                    budget=budget, beforeTotal=sum(before), afterTotal=sum(after), entries=entries))
    plan = dict(game="nr", input=str(Path(args.input).resolve()), output=str(Path(args.output).resolve()),
                paramdefDir=str(Path(args.paramdef_dir).resolve()), patches=patches)
    report = dict(inputSha256=digest, scannedItemTableRows=len(tables),
                  eligibleWeaponSelectionPools=eligible_pools, changedGroups=len(changes),
                  changedWeightCells=sum(e["before"] != e["after"] for c in changes for e in c["entries"]),
                  changes=changes, policy="Variant sum equals same-pool singleton peer budget; preserve internal proportions with integer largest-remainder allocation")
    for dest, content in ((args.plan, plan), (args.report, report)):
        Path(dest).parent.mkdir(parents=True, exist_ok=True)
        Path(dest).write_text(json.dumps(content, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in report.items() if k != "changes"}, ensure_ascii=False))


if __name__ == "__main__":
    main()
