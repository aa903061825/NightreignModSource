"""NR-only SpEffect multipliers left at 0 by ported rows.

ER has no ultimateArtGaugeRate / ultimateArtGaugeChargeRate / rainDamageCorrection / characterSkillCooldownReduction
or the NR ailment inflict rates; ported rows that were written field by field got 0 there. NR multiplies these
over every active SpEffect, so the 200 s cast state of 魔物的符文/封镇/有序混乱 stopped the Ultimate Art gauge and
Night's Tide damage for 200 s after each cast. 215 rows from several batches were zero-filled


nr-default-zero  A new or changed SpEffectParam row has one of these fields at 0 while NR's own row with the same
                 ID (if any) does not. Vanilla NR sets 1 on >99.9% of rows; the few 0s are deliberate
                 (24210/24211 rain immunity, 709010, 704000).
                 Also a new or changed damaging AtkParam_Pc row with ultimateChargeCorrection or
                 reviveDamageCorrection at 0: the hit charges no Ultimate Art gauge / does not revive downed
                 teammates (魔物的符文 9765002-9765006; 412 ported weapon attacks).
                 NR: weapon attacks = motion value; spell hits median 0.58 x damage, largest hit <= ~10.4 x FP; revive = ult.
"""

FIELDS = ("ultimateArtGaugeRate", "ultimateArtGaugeChargeRate", "rainDamageCorrection",
          "characterSkillCooldownReduction", "poisonInflictRate", "diseaseInflictRate", "frostInflictRate",
          "sleepInflictRate", "madnessInflictRate", "bloodInflictRate", "curseInflictRate")


ATK_FIELDS = ("ultimateChargeCorrection", "reviveDamageCorrection")
DAMAGE = ("atkPhys", "atkMag", "atkFire", "atkThun", "atkDark")
# Weapon-scaled attacks deal damage through these; vanilla NR has ult 0 on 49 of 7012 such rows.
SCALED = ("atkPhysCorrection", "atkMagCorrection", "atkFireCorrection", "atkThunCorrection", "atkDarkCorrection")


def check(candidate, base, report, changed):
    check_attacks(candidate, base, report, changed)
    rows = sorted(i for p, i in changed if p == "SpEffectParam")
    if not rows:
        return
    candidate.fetch({"SpEffectParam": set(rows)})
    base.fetch({"SpEffectParam": set(rows)})
    for rid in rows:
        row = candidate.get("SpEffectParam", rid)
        if not row:
            continue
        native = (base.get("SpEffectParam", rid) or {}).get("cells", {})
        zero = [f for f in FIELDS if row["cells"].get(f) == 0 and native.get(f, 1) != 0]
        if zero:
            report.add("FAIL", "nr-default-zero", f"SpEffectParam:{rid}",
                       f"NR 专有倍率 {zero} 为 0：生效期间绝招量表／黑夜雨伤害／技能冷却／异常施加按 0 相乘；"
                       "ER 没有这些字段，移植行填 NR 默认值 1", fields=zero)


def check_attacks(candidate, base, report, changed):
    rows = sorted(i for p, i in changed if p == "AtkParam_Pc")
    if not rows:
        return
    candidate.fetch({"AtkParam_Pc": set(rows)})
    base.fetch({"AtkParam_Pc": set(rows)})
    for rid in rows:
        row = candidate.get("AtkParam_Pc", rid)
        if not row or not any((row["cells"].get(f) or 0) > 0 for f in DAMAGE + SCALED):
            continue
        native = (base.get("AtkParam_Pc", rid) or {}).get("cells", {})
        zero = [f for f in ATK_FIELDS if row["cells"].get(f) == 0 and native.get(f, 1) != 0]
        c = row["cells"]
        damage = sum(c.get(f) or 0 for f in DAMAGE)
        motion = c.get("atkPhysCorrection") or max((c.get(f) or 0) for f in SCALED)
        # may be lower than vanilla, never higher. Spells are capped lower (0.58 x damage, 10.4 x FP)
        # but the gate has no Magic closure, so fixed hits use the non-spell median.
        cap = round(0.83 * damage) if damage > 0 else motion
        if (c.get("ultimateChargeCorrection") or 0) > max(cap, 1) and (native.get("ultimateChargeCorrection") or 0) < c["ultimateChargeCorrection"]:
            report.add("WARN", "nr-default-zero", f"AtkParam_Pc:{rid}",
                       f"绝招量表积累 {c['ultimateChargeCorrection']} 高于原版水平 {cap}（武器=动作值，固定伤害≈0.83×伤害，法术≈0.58×伤害）；"
                       "可以低，不能高", value=c["ultimateChargeCorrection"], cap=cap)
        if zero:
            report.add("FAIL", "nr-default-zero", f"AtkParam_Pc:{rid}",
                       f"伤害攻击的 {zero} 为 0：命中不积累绝招量表／打不起倒地队友；"
                       "ER 没有这些字段；NR 规则：武器攻击填动作值（攻击修正），法术每击约 0.58×伤害（原版中位数）且最大一击不超过 10.4×FP，救援修正同值", fields=zero)
