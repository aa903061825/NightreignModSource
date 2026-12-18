"""Scoped checks for appearance and proven resident weapon cooldown contracts.

The native skill consumer multiplies active SpEffect row+0x390, including zero.
A permanent appearance marker must therefore retain the neutral factor 1.
This contract does not turn legitimate native skill-pause effects into neutral
markers. The 22 weapon rows are the actual ER-source-bound Goldvine/Order
resident closure repaired, not a policy for
all zero factors. Only selected rows inside the requested closure are read.
"""

MARKER = ("SpEffectParam", 9788600)
NATIVE_PAUSE = ("SpEffectParam", 704000)
RESIDENT_WEAPON_EFFECTS = frozenset(
    ("SpEffectParam", row_id) for row_id in
    [5100000, 5100050, 5101000, 5101100, 5101101, *range(99217611, 99217628)])
MARKER_FIELDS = {
    "characterSkillCooldownReduction": 1,
    "effectEndurance": -1,
    "stateInfo": 0,
    "replaceSpEffectId": -1,
    "cycleOccurrenceSpEffectId": -1,
    "atkOccurrenceSpEffectId": -1,
}


def check(candidate, base, report, nodes):
    selected = set(nodes) & RESIDENT_WEAPON_EFFECTS
    has_marker = MARKER in nodes
    if not has_marker and not selected:
        return
    wanted = {"SpEffectParam": {row_id for _, row_id in selected} | {NATIVE_PAUSE[1]}}
    if has_marker:
        wanted["SpEffectParam"].add(MARKER[1])
    candidate.fetch(wanted)
    base.fetch({"SpEffectParam": {NATIVE_PAUSE[1]}})
    if has_marker:
        marker = candidate.get(*MARKER)
        if marker is None or len(candidate.rows.get(MARKER, [])) != 1:
            report.add("FAIL", "appearance-skill-cooldown", "SpEffectParam:9788600",
                       "常驻外观标记必须存在且只有一行")
        else:
            bad = {field: {"actual": marker["cells"].get(field), "expected": value}
                   for field, value in MARKER_FIELDS.items()
                   if marker["cells"].get(field) != value}
            report.add("FAIL" if bad else "PASS", "appearance-skill-cooldown",
                       "SpEffectParam:9788600",
                       "外观标记必须保持冷却倍率1、永久且无技艺状态或替换链"
                       if bad else "常驻外观标记冷却倍率1及生命周期契约通过",
                       fields=bad)
    for key in sorted(selected):
        row = candidate.get(*key)
        value = row["cells"].get("characterSkillCooldownReduction") if row else None
        valid = row is not None and len(candidate.rows.get(key, [])) == 1 and value == 1
        report.add("PASS" if valid else "FAIL", "resident-weapon-skill-cooldown",
                   f"{key[0]}:{key[1]}",
                   "源绑定常驻武器闭包保持NR冷却中性倍率1"
                   if valid else "已查证的常驻武器闭包冷却倍率必须为1",
                   actual=value, expected=1)
    old, new = base.get(*NATIVE_PAUSE), candidate.get(*NATIVE_PAUSE)
    valid = (old is not None and new is not None
             and len(base.rows.get(NATIVE_PAUSE, [])) == 1
             and len(candidate.rows.get(NATIVE_PAUSE, [])) == 1
             and old["cells"].get("characterSkillCooldownReduction") == 0
             and new["cells"] == old["cells"])
    report.add("PASS" if valid else "FAIL", "native-skill-pause-preserved",
               "SpEffectParam:704000",
               "原生技艺暂停效果全字段及零倍率保持基底原值"
               if valid else "原生704000必须全字段保留，不能把合法零倍率一起归一化")
