"""Check selected, proven weapon TAE attacks against the effective PARAMs.

The caller supplies reachable animation IDs; this does not infer Behavior routes,
state conditions, alternate Source domains, or actual collision counts.
"""
import hashlib
import json
from pathlib import Path


def check_attack_links(regulation, report, manifest_path):
    manifest_path = Path(manifest_path).resolve()
    manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    if manifest.get("schema") != "EldenNR.PortKit.DirectWeaponAttackLinks.v1":
        raise ValueError("Unsupported direct weapon attack links schema")
    entries = manifest.get("entries", [])
    if not entries:
        raise ValueError("Attack-link manifest must contain entries")
    fallback_valid = set()
    alias_source = None
    alias_maps = {}
    authority = manifest.get("sourceAliasAuthority")
    if authority:
        import portkit as pk
        source_path = Path(authority["regulation"])
        map_path = Path(authority["idmap"])
        if not map_path.is_absolute():
            map_path = manifest_path.parent / map_path
        if hashlib.sha256(source_path.read_bytes()).hexdigest() != authority["sha256"].lower() or hashlib.sha256(map_path.read_bytes()).hexdigest() != authority["idmapSha256"].lower():
            report.add("FAIL", "attack-links", "-", "源别名证据的 regulation／ID 表哈希失效")
            return
        alias_source = pk.Regulation(authority["game"], str(source_path))
        alias_maps, _, _ = pk.load_idmap(map_path)
        from behavior_fallback_authority import verify_fallbacks
        fallback_valid = verify_fallbacks(pk, regulation, alias_source, alias_maps, authority.get("fallbackRows", []), report)
    for entry in entries:
        weapon_id = int(entry["weaponId"])
        obj = f"EquipParamWeapon:{weapon_id}"
        path = Path(entry["eventDump"])
        if not path.is_absolute():
            path = manifest_path.parent / path
        dump = json.loads(path.read_text(encoding="utf-8-sig"))
        if dump.get("Schema") != "EldenNR.TaeEventDumpTool.Tae.v1":
            raise ValueError("Expected a single-TAE typed event dump")
        source = Path(dump["Input"]["Path"])
        if hashlib.sha256(source.read_bytes()).hexdigest() != dump["Input"]["Sha256"].lower():
            report.add("FAIL", "attack-links", obj, "TAE 已变化，事件读取证据失效")
            continue
        animation_ids = {int(x) for x in entry["animations"]}
        if not animation_ids:
            raise ValueError("Explicit reachable animation IDs are required")
        animations = {a["ID"]: a for a in dump["Tae"]["Animations"]}
        missing = animation_ids - animations.keys()
        if missing:
            report.add("FAIL", "attack-links", obj, f"TAE 缺少指定动作 {sorted(missing)}")
            continue
        regulation.fetch({"EquipParamWeapon": {weapon_id}})
        weapon = regulation.get("EquipParamWeapon", weapon_id)
        if weapon is None:
            report.add("FAIL", "attack-links", obj, "武器行不存在")
            continue
        selector = entry.get("variationSelector", "weapon")
        if selector == "weapon":
            variation = int(weapon["cells"]["behaviorVariationId"])
        elif selector == "hero-override":
            # NR's hero moveset has its own Behavior variation. Bind the exact
            # selector and TAE member instead of silently checking the ordinary
            # weapon variation, which can miss a broken hero-only attack.
            cells = weapon["cells"]
            group = cells.get("heroMovesetOverrideID")
            variation = cells.get("heroBehaviorVariationID")
            declared = entry.get("expectedHeroMovesetOverrideId")
            member = dump["Tae"].get("Member")
            if (regulation.game != "nr" or not isinstance(group, int) or group <= 0
                    or declared != group or member != f"a{group:03d}.tae"
                    or not isinstance(variation, int) or variation <= 0):
                report.add("FAIL", "attack-links", obj,
                           "NR 英雄动作选择器、声明动作组或读取 TAE 成员不匹配")
                continue
        else:
            raise ValueError("Unsupported weapon behavior variation selector")
        domain = entry.get("judgeDomain")
        if domain not in (None, "variation-relative"):
            raise ValueError("Unsupported explicit attack judge domain")
        event_kinds = entry.get("eventKinds", ["direct"])
        if (not isinstance(event_kinds, list) or not event_kinds
                or len(set(event_kinds)) != len(event_kinds)
                or set(event_kinds) - {"direct", "throw"}):
            raise ValueError("eventKinds must select direct and/or throw")
        events = []
        for aid in sorted(animation_ids):
            for event in animations[aid]["Events"]:
                p = event["Parameters"]
                direct = ("direct" in event_kinds and event["Type"] == 1
                          and p.get("AttackType") == 0 and p.get("Source") == 0)
                throwing = "throw" in event_kinds and event["Type"] == 304
                if direct or throwing:
                    judge = int(p["BehaviorJudgeID"])
                    if domain == "variation-relative" and not 0 <= judge < 1000:
                        continue
                    events.append((aid, event["Index"], judge))
        if not events:
            report.add("FAIL", "attack-links", obj, "所选动作没有声明类型的武器攻击事件，不能宣称已检查")
            continue
        wanted = {100000000 + variation * 1000 + judge for _, _, judge in events}
        regulation.fetch({"BehaviorParam_PC": wanted})
        bad = set()
        alias_count = 0
        source_variation = None
        if alias_source and entry.get("sourceRoot") is not None:
            alias_source.fetch({"EquipParamWeapon": {int(entry["sourceRoot"])}})
            source_weapon = alias_source.get("EquipParamWeapon", int(entry["sourceRoot"]))
            if source_weapon:
                source_variation = int(source_weapon["cells"]["behaviorVariationId"])
                alias_source.fetch({"BehaviorParam_PC": {100000000 + source_variation * 1000 + j for _, _, j in events}})
        absent_fallbacks = set()
        if alias_source and source_variation is not None and entry.get("sourceAbsentFallback") is True:
            source_motion = source_weapon["cells"].get("wepmotionCategory")
            default_variation = {30: 1400, 32: 1500}.get(source_motion)
            anchor = 100000000 + source_variation * 1000
            if default_variation is not None:
                source_wanted = {100000000 + default_variation * 1000 + j for _, _, j in events}
                source_wanted.add(anchor)
                alias_source.fetch({"BehaviorParam_PC": source_wanted})
                target_anchor = 100000000 + variation * 1000
                regulation.fetch({"BehaviorParam_PC": {target_anchor}})
                source_anchor = alias_source.get("BehaviorParam_PC", anchor)
                candidate_anchor = regulation.get("BehaviorParam_PC", target_anchor)
                bound_variation = (source_anchor is not None and candidate_anchor is not None
                                   and source_anchor["cells"]["variationId"] == source_variation
                                   and candidate_anchor["cells"]["variationId"] == variation
                                   and alias_maps.get(("BehaviorParam_PC", anchor)) == target_anchor)
                if bound_variation:
                    absent_fallbacks = {100000000 + variation * 1000 + judge for _, _, judge in events
                                        if 0 <= judge < 1000
                                        and alias_source.get("BehaviorParam_PC", 100000000 + source_variation * 1000 + judge) is None
                                        and alias_source.get("BehaviorParam_PC", 100000000 + default_variation * 1000 + judge) is None}
        attack_ids = set()
        for rid in sorted(wanted):
            row = regulation.get("BehaviorParam_PC", rid)
            judge = rid - 100000000 - variation * 1000
            if row is None:
                if rid in absent_fallbacks:
                    report.add("WARN", "attack-links-source-absent", obj,
                               f"Judge {judge} 在冻结源武器变体及源同类默认变体中均无行；按原生引擎回退保留事件",
                               sourceVariation=source_variation, targetVariation=variation,
                               sourceSha256=authority["sha256"], animations=sorted({a for a, _, j in events if j == judge}),
                               taeSha256=dump["Input"]["Sha256"])
                    continue
                bad.add(rid)
                report.add("FAIL", "attack-links", obj, f"攻击事件 Judge {judge} 缺少武器行为行 {rid}",
                           animations=sorted({a for a, _, j in events if j == judge}))
                continue
            c = row["cells"]
            alias_valid = False
            if c["behaviorJudgeId"] != judge and source_variation is not None:
                source_id = 100000000 + source_variation * 1000 + judge
                source_row = alias_source.get("BehaviorParam_PC", source_id)
                if source_row:
                    source_cells = source_row["cells"]
                    alias_valid = (
                        alias_maps.get(("BehaviorParam_PC", source_id)) == rid
                        and source_cells["variationId"] == source_variation
                        and source_cells["behaviorJudgeId"] == c["behaviorJudgeId"]
                        and source_cells["refType"] == c["refType"] == 0
                        and alias_maps.get(("AtkParam_Pc", int(source_cells["refId"])), int(source_cells["refId"])) == c["refId"]
                    )
                    alias_count += int(alias_valid)
            if rid in fallback_valid:
                alias_valid = True
            if c["variationId"] != variation or (c["behaviorJudgeId"] != judge and not alias_valid) or c["refType"] != 0:
                bad.add(rid)
                report.add("FAIL", "attack-links", obj, f"武器行为行 {rid} 的类型或索引不匹配")
                continue
            attack_ids.add(int(c["refId"]))
        regulation.fetch({"AtkParam_Pc": attack_ids})
        for rid in sorted(attack_ids):
            if regulation.get("AtkParam_Pc", rid) is None:
                bad.add(rid)
                report.add("FAIL", "attack-links", obj, f"攻击参数 AtkParam_Pc:{rid} 不存在")
        if not bad:
            report.add("PASS", "attack-links", obj,
                       f"{len(events)} 个所选攻击事件的武器行为与攻击参数引用完整；不证明实机命中段数",
                       taeSha256=dump["Input"]["Sha256"], animations=sorted(animation_ids), sourceVerifiedAliases=alias_count)
