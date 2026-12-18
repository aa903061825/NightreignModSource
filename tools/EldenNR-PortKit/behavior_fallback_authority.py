"""Validate explicit source-default Behavior fallbacks from frozen source data."""
def verify_fallbacks(pk, candidate, source, maps, records, report):
    if not records:
        return set()
    source_ids = set()
    source_weapons = set()
    candidate_weapons = set()
    target_ids = set()
    duplicate = False
    for record in records:
        target = int(record["targetRowId"])
        if target in target_ids:
            duplicate = True
        target_ids.add(target)
        sid = int(record["sourceWeaponId"])
        source_weapons.add(sid)
        if ("EquipParamWeapon", sid) in maps:
            candidate_weapons.add(maps[("EquipParamWeapon", sid)])
        sv = int(record["sourceVariation"])
        judge = int(record["judgeIndex"])
        source_ids.update([int(record["sourceFallbackRowId"]), 100000000 + sv * 1000 + judge])
    source.fetch({"EquipParamWeapon": source_weapons, "BehaviorParam_PC": source_ids})
    candidate.fetch({"EquipParamWeapon": candidate_weapons, "BehaviorParam_PC": target_ids})
    ref_source = {"AtkParam_Pc": set(), "Bullet": set()}
    ref_target = {"AtkParam_Pc": set(), "Bullet": set()}
    for record in records:
        fallback = source.get("BehaviorParam_PC", int(record["sourceFallbackRowId"]))
        if fallback and fallback["cells"]["refType"] in (0, 1):
            table = "AtkParam_Pc" if fallback["cells"]["refType"] == 0 else "Bullet"
            ref = int(fallback["cells"]["refId"])
            ref_source[table].add(ref)
            ref_target[table].add(maps.get((table, ref), ref))
    source.fetch(ref_source)
    candidate.fetch(ref_target)
    valid = set()
    for record in records:
        target = int(record["targetRowId"])
        sid = int(record["sourceWeaponId"])
        sv = int(record["sourceVariation"])
        judge = int(record["judgeIndex"])
        tv = int(record["targetVariation"])
        dv = int(record["sourceFallbackVariation"])
        motion = int(record["sourceMotionCategory"])
        fallback_id = int(record["sourceFallbackRowId"])
        source_weapon = source.get("EquipParamWeapon", sid)
        candidate_weapon = candidate.get("EquipParamWeapon", maps.get(("EquipParamWeapon", sid), -1))
        fallback = source.get("BehaviorParam_PC", fallback_id)
        row = candidate.get("BehaviorParam_PC", target)
        ok = (not duplicate
              and dv == sv // 100 * 100 and sv != dv and 0 <= judge < 1000
              and fallback_id == 100000000 + dv * 1000 + judge
              and target == 100000000 + tv * 1000 + judge
              and source.get("BehaviorParam_PC", 100000000 + sv * 1000 + judge) is None
              and source_weapon is not None
              and candidate_weapon is not None and fallback is not None and row is not None)
        if ok:
            sw, cw = source_weapon["cells"], candidate_weapon["cells"]
            ok = (sw["behaviorVariationId"] == sv and sw["wepmotionCategory"] == motion
                  and cw["behaviorVariationId"] == tv)
        if ok:
            expected = dict(fallback["cells"])
            ok = expected["variationId"] == dv and expected["refType"] in (0, 1)
            if ok:
                ref_table = "AtkParam_Pc" if expected["refType"] == 0 else "Bullet"
                ref = int(expected["refId"])
                expected["refId"] = maps.get((ref_table, ref), ref)
                expected["variationId"] = tv
                for field in set(pk.RULES["costFields"].get("BehaviorParam_PC", [])
                                 + pk.RULES["sync"]["amountFields"].get("BehaviorParam_PC", [])):
                    value = expected.get(field)
                    if (isinstance(value, (int, float))
                        and value not in pk.RULES["sync"]["fieldSentinels"].get("BehaviorParam_PC", {}).get(field, [0, -1])):
                        expected[field] = round(value / 10, 6) if isinstance(value, float) else round(value / 10)
                ok = all(row["cells"].get(field) == value for field, value in expected.items()
                         if field in row["cells"])
                ok = ok and set(expected).issubset(row["cells"])
                ok = ok and source.get(ref_table, ref) is not None and candidate.get(ref_table, expected["refId"]) is not None
        if ok:
            valid.add(target)
        else:
            report.add("FAIL", "attack-links-source-fallback", f"BehaviorParam_PC:{target}",
                       "源默认行为补全未通过源行缺失、类别载体、映射、消耗和完整字段的精确验证")
    if len(valid) == len(records):
        report.add("PASS", "attack-links-source-fallback", "-", f"{len(valid)} 个源默认行为补全均由冻结源数据精确证明")
    return valid

