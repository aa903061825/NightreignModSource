"""Receiver contract for NR's native self-effect carriers.

Actual native regulation row AtkParam_Pc:7 is the Self Target helper. These
14 native Bullet consumers use it to apply effects to their owner. A private
replacement is allowed if its actual receiver fields retain that role. This
check is scoped to selected closure rows, not arbitrary enemy projectiles.
"""

SELF_HELPER = ("AtkParam_Pc", 7)
NATIVE_SELF_BULLETS = frozenset([
    10013500, 10304000, 10464001, 10464011, 10464021,
    98800010, 98802010, 98881020, 98881510, 98882110, 98882510,
    98885200, 98885201, 98885202,
])
RECEIVERS = {"selfTarget": 1, "friendlyTarget": 0, "opposeTarget": 0}


def check(candidate, report, nodes):
    selected = sorted(row_id for param, row_id in nodes
                      if param == "Bullet" and row_id in NATIVE_SELF_BULLETS)
    attacks = {7} if SELF_HELPER in nodes else set()
    if not selected and not attacks:
        return
    candidate.fetch({"Bullet": set(selected)})
    owners = {}
    for row_id in selected:
        key = ("Bullet", row_id)
        row = candidate.get(*key)
        carrier = row["cells"].get("atkId_Bullet") if row else None
        if (len(candidate.rows.get(key, [])) != 1 or
                not isinstance(carrier, int) or carrier < 0):
            report.add("FAIL", "native-self-effect-receiver", f"Bullet:{row_id}",
                       "原生自身效果发射器必须唯一存在并引用有效攻击记录",
                       attack=carrier)
            continue
        attacks.add(carrier)
        owners.setdefault(carrier, []).append(row_id)
    candidate.fetch({"AtkParam_Pc": attacks})
    for row_id in sorted(attacks):
        key = ("AtkParam_Pc", row_id)
        row = candidate.get(*key)
        actual = row["cells"] if row else {}
        bad = {field: {"actual": actual.get(field), "expected": expected}
               for field, expected in RECEIVERS.items()
               if actual.get(field) != expected}
        unique = len(candidate.rows.get(key, [])) == 1
        report.add("PASS" if unique and not bad else "FAIL",
                   "native-self-effect-receiver", f"AtkParam_Pc:{row_id}",
                   "原生自身效果接收掩码通过" if unique and not bad else
                   "自身效果攻击记录必须唯一且只作用于自身，不能改成敌人接收",
                   unique=unique, fields=bad, consumers=owners.get(row_id, []))
