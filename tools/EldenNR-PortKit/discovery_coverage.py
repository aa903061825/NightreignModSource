"""Weapon-type discovery coverage.

A relic SpEffect with weaponTypeDiscovery = wepType makes the reward's discovery option draw only the
ItemTableParam rows of that wepType (onlyForClass 0). A discovery table with no eligible row for the type
draws nothing and the game drops that option, so the reward shows fewer weapons (2.6.8: DLC types 90/92/93/94/95
were missing in 35 of 37 tables). Every discovery table must cover every type some SpEffect can set, with
weight > 0 and a non-empty target. A gap the base lacks is the candidate's: FAIL; inherited gaps WARN.
"""
from collections import defaultdict

FIELDS = ["itemCategory", "itemId", "chanceWeight", "onlyForClass", "weaponTypeDiscovery"]


def gaps(reg):
    types = {r["cells"]["weaponTypeDiscovery"] for r in reg.column("SpEffectParam", ["weaponTypeDiscovery"])
             if 0 < r["cells"]["weaponTypeDiscovery"] < 1000}
    tables = defaultdict(list)
    for r in reg.column("ItemTableParam", FIELDS):
        tables[r["id"]].append(r["cells"])
    weight = {k: sum(c["chanceWeight"] for c in v) for k, v in tables.items()}
    out = {}
    for k, rows in tables.items():
        disc = [c for c in rows if 0 < c["weaponTypeDiscovery"] < 1000 and c["onlyForClass"] == 0]
        if not disc:
            continue
        for t in types:
            live = [c for c in disc if c["weaponTypeDiscovery"] == t and c["chanceWeight"] > 0
                    and (c["itemCategory"] != 7 or weight.get(c["itemId"], 0) > 0)]
            if not live:
                out[(k, t)] = "无行" if not any(c["weaponTypeDiscovery"] == t for c in disc) else "权重为 0 或指向空表"
    return out


def check(rep, cand, base):
    now = gaps(cand)
    if not now:
        return
    old = gaps(base) if base is not None else {}
    for (k, t), why in sorted(now.items()):
        rep.add("WARN" if (k, t) in old else "FAIL", "discovery", f"ItemTableParam:{k}",
                f"武器种类发现 wepType {t} {why}：带该发现遗物时这个奖励选项会抽空消失；"
                "补一行 weaponTypeDiscovery={t}，指向同种类同品质子表，没有该品质时指向通用品质表（紫 2000003/2000008、金 2000004）")
