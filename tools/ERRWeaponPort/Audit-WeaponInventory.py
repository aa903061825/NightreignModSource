#!/usr/bin/env python3
"""Read-only weapon/arts audit using the existing PortKit reader.

The snapshots retain every row occurrence and FMG layer. Reports describe
static evidence, never gameplay acceptance or automatic balancing decisions.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/EldenNR-PortKit"))
import portkit as pk

SF = pk.RULES["weaponNr"]["scalingFields"]
TABLES = ["EquipParamWeapon", "EquipParamCustomWeapon", "SwordArtsParam",
          "SwordArtsTableParam", "AttackElementCorrectParam", "ReinforceParamWeapon",
          "CalcCorrectGraph", "BehaviorParam_PC", "BehaviorParam", "AtkParam_Pc"]
FMGS = ["WeaponName", "WeaponCaption", "WeaponInfo", "ArtsName", "ArtsCaption", "ArtsInfo"]


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def resolve_package(path):
    path = Path(path)
    manifest = pk.load_json(path / "package.json")
    layers = [pk.proj(p["sourceProjectRelative"]) for p in manifest.get("preloadPackages", [])]
    layers.append(path / manifest["overlayDirectory"])
    def effective(rel):
        for layer in reversed(layers):
            if (layer / rel).is_file():
                return layer / rel
        raise FileNotFoundError(rel)
    return manifest, layers, effective


def snapshot(label, game, regulation, text_files, out):
    identity = {"regulation": {"path": str(regulation), "sha256": sha(regulation)},
                "text": [{"path": str(p), "sha256": sha(p)} for p in text_files]}
    dest = out / (label + "-snapshot.json")
    if dest.exists():
        cached = pk.load_json(dest)
        if cached.get("identity") == identity:
            if game == "nr" and "hudSpellDefinitions" not in cached:
                add_hud_spell_definitions(cached, regulation)
                pk.write_json(dest, cached)
            print(label + ": reused matching snapshot", flush=True)
            return cached
    requests = [{"param": t, "ids": "*"} for t in TABLES]
    data = pk.port_read({"game": game, "regulation": str(regulation),
                         "defs": str(pk.proj(pk.CONFIG["games"][game]["defs"])), "params": requests})
    data.pop("paramNames", None)
    text_requests = [{"bnd": str(p), "fmg": f + suffix, "ids": "*"}
                     for p in text_files for suffix in ("", "_dlc01", "_dlc02") for f in FMGS]
    text = pk.port_read({"fmg": text_requests})["fmg"]
    result = {"identity": identity, "data": data, "textLayers": text}
    if game == "nr":
        add_hud_spell_definitions(result, regulation)
    pk.write_json(dest, result)
    print(label + ": snapshot complete", flush=True)
    return result


def add_hud_spell_definitions(snap, regulation):
    values = sorted({r['cells'][f] for r in rows(snap, "EquipParamWeapon")
                     for f in ("equippedSpell_R1", "equippedSpell_R2")
                     if isinstance(r['cells'].get(f), int) and r['cells'][f] >= 0})
    data = pk.port_read({"game": "nr", "regulation": str(regulation),
                         "defs": str(pk.proj(pk.CONFIG['games']['nr']['defs'])),
                         "params": [{"param": "Magic", "ids": values, "fields": []}]})
    block = data['params']['Magic']
    if 'error' in block:
        raise RuntimeError("HUD Magic references cannot be audited: " + str(block['error']))
    snap['hudSpellDefinitions'] = {'requested': values, 'existing': sorted({r['id'] for r in block['rows']}),
                                   'missing': block['missing']}


def rows(snap, table):
    return snap["data"]["params"].get(table, {}).get("rows", [])


def index(snap, table):
    # Preserve duplicates in the original snapshot; matching consumers must be
    # checked separately when duplicate definitions differ.
    return {r["id"]: r for r in rows(snap, table)}


def texts(snap):
    result = defaultdict(dict)
    for layer in snap["textLayers"]:
        base = re.sub(r"_dlc0[12]$", "", layer["fmg"])
        for rid, text in layer.get("entries", {}).items():
            result[int(rid)][base] = text
    return dict(result)


def hud_art_name(snap, aid):
    """Configured ID lookup for NR 9545 HUD, not live saved-instance proof."""
    for fmg in ("ArtsName_dlc01", "ArtsName"):
        entries = [layer["entries"][str(aid)] for layer in snap["textLayers"]
                   if layer["fmg"] == fmg and str(aid) in layer.get("entries", {})]
        if len(entries) > 1:
            return {"status": "AMBIGUOUS", "artId": aid, "fmg": fmg}
        if entries:
            return {"status": "TEXT", "artId": aid, "fmg": fmg, "text": entries[0]}
    return {"status": "MISSING", "artId": aid, "text": "?ArtsName?"}


def text_files_in(dirpath, effective=None):
    files = []
    for filename in ("item.msgbnd.dcx", "item_dlc01.msgbnd.dcx", "item_dlc02.msgbnd.dcx"):
        try:
            path = effective("msg/zhocn/" + filename) if effective else Path(dirpath) / filename
        except FileNotFoundError:
            continue
        if path.is_file():
            files.append(path)
    return files


def audit(label, snap, native, source, catalog):
    target = index(snap, "EquipParamWeapon")
    nat = index(native, "EquipParamWeapon")
    src = index(source, "EquipParamWeapon")
    txt, ntxt, stxt = texts(snap), texts(native), texts(source)
    carriers = defaultdict(list)
    for row in rows(snap, "EquipParamCustomWeapon"):
        carriers[row["cells"].get("targetWeaponId")].append(row)
    names = defaultdict(list)
    for row in src.values():
        name = stxt.get(row["id"], {}).get("WeaponName")
        if name:
            names[name].append(row)
    uniform = pk.load_json(pk.TOOL / "schema/nr-weapon-profile.json")["uniform"]
    # Do not claim the profile applies to a changed installed game.
    np = pk.load_json(pk.TOOL / "schema/nr-weapon-profile.json")
    npath = Path(native["identity"]["regulation"]["path"])
    actual_identity = f"{npath}|{npath.stat().st_size}|{int(npath.stat().st_mtime)}"
    if np["identity"] != actual_identity:
        raise RuntimeError("Native weapon profile is stale; refresh with PortKit before auditing")
    aes = index(snap, "AttackElementCorrectParam")
    reinforce = index(snap, "ReinforceParamWeapon")
    graphs = index(snap, "CalcCorrectGraph")
    arts = index(snap, "SwordArtsParam")
    pools = index(snap, "SwordArtsTableParam")
    pool_entries = defaultdict(list)
    for pr in rows(snap, "SwordArtsTableParam"):
        pool_entries[pr["id"]].append(pr)
    source_variant_roots = {}
    for item in catalog:
        root = target.get(item["sourceId"])
        if root and txt.get(root["id"], {}).get("WeaponName") == item["name"]:
            for vid in item.get("variantIds", []):
                source_variant_roots[vid] = item["sourceId"]
    findings, inventory, used_arts = [], [], defaultdict(set)
    import weapon_nr
    magic = snap.get('hudSpellDefinitions')
    if magic is None:
        raise RuntimeError("NR inventory snapshot lacks actual Magic definition coverage; rerun the maintained snapshot entry")
    defined_magic = set(magic['existing'])
    def finding(code, level, wid, details):
        findings.append({"code": code, "level": level, "weaponId": wid,
                         "name": txt.get(wid, {}).get("WeaponName", target.get(wid, {}).get("name", "")),
                         "details": details})
    for wid, row in sorted(target.items()):
        c = row["cells"]
        name = txt.get(wid, {}).get("WeaponName", "")
        if not name and wid not in carriers:
            continue
        for issue in weapon_nr.hud_spell_issues(c, lambda value: value in defined_magic):
            finding("MISSING_HUD_SPELL_REFERENCE", "ERROR", wid,
                    {**issue, "emptyValue": -1, "hudBranch": "Magic", "placeholder": "?MagicName?"})
        same = src.get(wid)
        source_row = same if same and stxt.get(wid, {}).get("WeaponName") == name else None
        source_method = "name+sameId" if source_row else "unresolved"
        if source_row is None and same and wid in source_variant_roots:
            root_id = source_variant_roots[wid]
            root_name = txt.get(root_id, {}).get("WeaponName", "")
            if root_name and root_name in name and c.get("equipModelId") == same["cells"].get("equipModelId") \
                    and c.get("originEquipWep") in (root_id, wid):
                source_row = same
                source_method = "catalogVariant+verifiedRootName+sameId+model+origin"
        if source_row is None:
            options = [r for r in names[name] if r["cells"].get("equipModelId") == c.get("equipModelId")]
            if len(options) == 1:
                source_row = options[0]
                source_method = "uniqueName+model"
        if source_row is None:
            # Catalog mappings are evidence locators, validated against actual
            # name/model here instead of trusting the catalog's cached state.
            for item in catalog:
                mapping = item.get("nrComparison", {}).get("current", {})
                if mapping.get("rowId") != wid:
                    continue
                r = src.get(item["sourceId"])
                if r and mapping.get("name") == name and r["cells"].get("equipModelId") == c.get("equipModelId"):
                    source_row = r
                    source_method = "catalogMapping+actualName+model"
                    break
        sc = source_row["cells"] if source_row else {}
        native_row = nat.get(wid)
        verified_native = native_row if ntxt.get(wid, {}).get("WeaponName") == name else None
        vec = [c.get(f, 0) for f in SF]
        total = sum(vec)
        deviations = {f: {"actual": c[f], "nativeUniform": expected, "source": sc.get(f)}
                      for f, expected in uniform.items() if f in c and c[f] != expected}
        copied = {f: d for f, d in deviations.items() if f in sc and c[f] == sc[f]}
        strict_copied = {f: d for f, d in copied.items() if "Rate" not in f}
        rate_copied = {f: d for f, d in copied.items() if "Rate" in f}
        if strict_copied:
            finding("ER_SYSTEM_VALUE_COPIED", "ERROR", wid, strict_copied)
        if rate_copied:
            finding("ER_RATE_MATCHES_SOURCE", "REVIEW", wid, rate_copied)
        other = {f: d for f, d in deviations.items() if f not in copied}
        if other:
            finding("NR_SYSTEM_DEVIATION", "REVIEW", wid, other)
        native_vec = [verified_native["cells"].get(f, 0) for f in SF] if verified_native else None
        source_vec = [sc.get(f, 0) for f in SF] if sc else None
        if source_vec and total > 0 and vec == source_vec and vec != native_vec:
            finding("ERR_SCALING_COPIED", "ERROR", wid, {"actual": vec, "source": source_vec, "total": total})
        if total > np["maxTotal"]:
            finding("SCALING_ABOVE_NATIVE_MAX", "ERROR", wid, {"actual": vec, "total": total, "nativeMax": np["maxTotal"]})
        if sc and c.get("attackBaseStamina", 0) > 0 and c.get("attackBaseStamina") == sc.get("attackBaseStamina") \
                and not (verified_native and c.get("attackBaseStamina") == verified_native["cells"].get("attackBaseStamina")):
            finding("ERR_STAMINA_AMOUNT_COPIED", "REVIEW", wid, {"attackBaseStamina": c["attackBaseStamina"], "defaultNR": sc["attackBaseStamina"] / 10})
        wt = np["wepTypes"].get(str(c.get("wepType")))
        if wt and total > wt["maxTotal"] * 1.15:
            finding("SCALING_ABOVE_CATEGORY_RANGE", "REVIEW", wid, {"total": total, "nativeCategoryMax": wt["maxTotal"]})
        if source_vec and sum(source_vec) and total:
            delta = max(abs(a / total - b / sum(source_vec)) for a, b in zip(vec, source_vec))
            if delta > 0.15:
                finding("SCALING_DIRECTION_DIFFERS_FROM_ERR", "INFO" if vec == native_vec else "REVIEW", wid,
                        {"actual": vec, "source": source_vec, "maxRatioDelta": round(delta, 4)})
        if c.get("attackElementCorrectId") not in aes:
            finding("MISSING_ELEMENT_CORRECTION", "ERROR", wid, c.get("attackElementCorrectId"))
        elif not c.get("enableMagic") and not c.get("enableMiracle"):
            ec = aes[c["attackElementCorrectId"]]["cells"]
            unused = []
            for sf, axis in zip(SF, ["Strength", "Dexterity", "Magic", "Faith", "Luck"]):
                # Luck can intentionally scale status buildup rather than base
                # damage; don't treat that route as an unused damage stat.
                if axis == "Luck":
                    continue
                if c.get(sf, 0) > 0 and not any(c.get("attackBase" + damage, 0) > 0 and ec.get("is" + axis + "Correct_by" + damage)
                                               for damage in ["Physics", "Magic", "Fire", "Thunder", "Dark"]):
                    unused.append(sf)
            if unused and not (verified_native and verified_native["cells"] == c):
                finding("SCALING_AXIS_NOT_USED_BY_BASE_DAMAGE", "REVIEW", wid, unused)
        if c.get("reinforceTypeId") not in reinforce:
            finding("MISSING_REINFORCEMENT", "ERROR", wid, c.get("reinforceTypeId"))
        for field, value in c.items():
            if field.startswith("correctType_") and value not in graphs:
                finding("MISSING_CORRECTION_CURVE", "ERROR", wid, {field: value})
        aid = c.get("swordArtsParamId", -1)
        art_pool = c.get("swordArtsTableId", -1)
        relevant = set()
        if isinstance(aid, int) and aid > 0:
            relevant.add(aid)
        if isinstance(art_pool, int) and art_pool > 0:
            if art_pool not in pools:
                finding("MISSING_ART_POOL", "ERROR", wid, art_pool)
            else:
                for pr in pool_entries[art_pool]:
                    if pr["cells"].get("chanceWeight", 0) <= 0:
                        continue
                    for field, value in pr["cells"].items():
                        if re.match(r"swordArtsId(?:_|$)", field) and isinstance(value, int) and value > 0:
                            relevant.add(value)
        for cr in carriers.get(wid, []):
            for field, value in cr["cells"].items():
                if field.lower() == "swordartsparamid" and isinstance(value, int) and value > 0:
                    relevant.add(value)
                if "swordarts" in field.lower() and "table" in field.lower() and isinstance(value, int) and value > 0 and value in pools:
                    for pr in pool_entries[value]:
                        if pr["cells"].get("chanceWeight", 0) <= 0:
                            continue
                        for pf, pv in pr["cells"].items():
                            if re.match(r"swordArtsId(?:_|$)", pf) and isinstance(pv, int) and pv > 0:
                                relevant.add(pv)
        for aid in relevant:
            used_arts[aid].add(wid)
        inventory.append({"id": wid, "name": name, "rowName": row.get("name", ""), "sourceId": source_row["id"] if source_row else None,
                          "sourceIdentity": source_method,
                          "familyId": c.get("originEquipWep") if c.get("originEquipWep") in target and c.get("originEquipWep") > 0 else wid,
                          "nativeIdentity": bool(verified_native), "carrierCount": len(carriers.get(wid, [])),
                          "rarity": c.get("rarity"), "category": c.get("wepType"), "scaling": vec,
                          "sourceScaling": source_vec, "nativeScaling": native_vec, "scalingTotal": total,
                          "damage": {f: c.get(f) for f in ["attackBasePhysics", "attackBaseMagic", "attackBaseFire", "attackBaseThunder", "attackBaseDark"]},
                          "artIds": sorted(relevant), "text": txt.get(wid, {}), "cells": c,
                          "elementCorrection": aes.get(c.get("attackElementCorrectId")),
                          "reinforcement": reinforce.get(c.get("reinforceTypeId"))})
    art_inventory = []
    sa = index(source, "SwordArtsParam")
    na = index(native, "SwordArtsParam")
    def art_text_id(ar, aid):
        value = ar["cells"].get("textId", aid) if ar else aid
        return value if isinstance(value, int) and value >= 0 else aid
    source_art_by_name = defaultdict(list)
    for aid, ar in sa.items():
        name = stxt.get(art_text_id(ar, aid), {}).get("ArtsName")
        if name:
            source_art_by_name[name].append(ar)
    art_findings = []
    for aid, consumers in sorted(used_arts.items()):
        ar = arts.get(aid)
        text_id = art_text_id(ar, aid)
        text = txt.get(text_id, {})
        name = text.get("ArtsName", "")
        hud_name = hud_art_name(snap, aid)
        source_ar = sa.get(aid) if stxt.get(art_text_id(sa.get(aid), aid), {}).get("ArtsName") == name else None
        if source_ar is None and len(source_art_by_name[name]) == 1:
            source_ar = source_art_by_name[name][0]
        src_text = stxt.get(art_text_id(source_ar, source_ar["id"]), {}) if source_ar else {}
        def art_finding(code, level, details):
            art_findings.append({"code": code, "level": level, "artId": aid, "name": name,
                                 "weaponIds": sorted(consumers), "details": details})
        if ar is None:
            art_finding("MISSING_ART_DEFINITION", "ERROR", aid)
        if hud_name["status"] != "TEXT" or not hud_name.get("text", "").strip():
            art_finding("MISSING_HUD_ART_NAME", "ERROR", hud_name)
        elif name and hud_name["text"] != name:
            art_finding("HUD_ART_NAME_DIFFERS_FROM_TEXTID", "REVIEW", {
                "directName": hud_name["text"], "textIdName": name, "textId": text_id})
        for field in ("ArtsName", "ArtsCaption"):
            if not text.get(field, "").strip():
                art_finding("MISSING_ART_TEXT", "ERROR", field)
        if not text.get("ArtsInfo", "").strip():
            art_finding("MISSING_ART_SHORT_INFO", "TEXT", {
                "textId": text_id, "field": "ArtsInfo",
                "scope": "Short-summary entry absent; UI rendering remains a separate check."})
        for field in ("ArtsName", "ArtsInfo", "ArtsCaption"):
            value = text.get(field, "")
            if re.search(r"\?[^?]*\?|<[^>]*(?:ID|id)|(?:待补|占位|TODO|未翻译)", value):
                art_finding("PLACEHOLDER_ART_TEXT", "ERROR", {field: value})
            if field != "ArtsName" and re.match(r"\s*(?:专用战技|战技)[：:]", value):
                art_finding("REDUNDANT_ART_HEADING", "TEXT", {field: value})
            if field != "ArtsName" and re.search(r"\d+(?:\.\d+)?\s*[%％]", value):
                art_finding("PERCENT_IN_ART_TEXT", "TEXT", {field: value})
            if field != "ArtsName" and re.search(r"(?:原生|兼容|Owner|PARAM|SpEffect|[Ii][Dd][：:]|测试用)", value):
                art_finding("DEVELOPER_LANGUAGE_IN_ART_TEXT", "TEXT", {field: value})
        if text.get("ArtsInfo", "").strip() == name and name:
            art_finding("ART_SHORT_INFO_ONLY_REPEATS_NAME", "TEXT", text["ArtsInfo"])
        native_text = ntxt.get(art_text_id(na.get(aid), aid), {}) if aid in na else {}
        native_info = native_text.get("ArtsInfo", "")
        if "\n" in native_info and text.get("ArtsInfo") == native_info.replace("\r", "").replace("\n", ""):
            art_finding("ART_INFO_NATIVE_BREAKS_REMOVED", "TEXT", {"actual": text["ArtsInfo"], "native": native_info})
        descriptions = [text.get(f, "").strip() for f in ("ArtsInfo", "ArtsCaption") if text.get(f, "").strip()]
        if len(descriptions) == 2 and len(min(descriptions, key=len)) > 12 and descriptions[0] != descriptions[1]:
            art_finding("ART_DESCRIPTION_LAYERS_DIFFER", "INFO", {f: text.get(f) for f in ("ArtsInfo", "ArtsCaption")})
        layers = defaultdict(list)
        for layer in snap["textLayers"]:
            if layer["fmg"].startswith("Arts") and str(text_id) in layer.get("entries", {}):
                base = re.sub(r"_dlc0[12]$", "", layer["fmg"])
                layers[base].append({"bnd": layer["bnd"], "fmg": layer["fmg"], "text": layer["entries"][str(text_id)]})
        for field, entries in layers.items():
            if len({e["text"] for e in entries}) > 1:
                art_finding("ART_FMG_LAYERS_CONFLICT", "REVIEW", {field: entries})
        costs, source_costs = {}, {}
        if ar:
            for field in pk.RULES["costFields"]["SwordArtsParam"]:
                costs[field] = ar["cells"].get(field)
                source_costs[field] = source_ar["cells"].get(field) if source_ar else None
                value, sv = costs[field], source_costs[field]
                if isinstance(value, (int, float)) and isinstance(sv, (int, float)) and sv > 1 and value == sv:
                    art_finding("ERR_ART_FP_COPIED", "ERROR", {field: value, "source": sv, "defaultNR": sv / 10})
            if not ar["cells"].get("iconId"):
                art_finding("MISSING_ART_ICON_ID", "REVIEW", ar["cells"].get("iconId"))
        art_inventory.append({"id": aid, "textId": text_id, "name": name, "weaponIds": sorted(consumers), "text": text,
                              "hudName": hud_name,
                              "directIdText": txt.get(aid, {}),
                              "sourceId": source_ar["id"] if source_ar else None, "sourceText": src_text,
                              "nativeText": native_text, "costs": costs,
                              "sourceCosts": source_costs, "cells": ar["cells"] if ar else None, "layers": dict(layers)})
    duplicates = {}
    for table in TABLES:
        groups = defaultdict(list)
        for row in rows(snap, table):
            groups[row["id"]].append(row)
        duplicates[table] = [{"id": rid, "occurrences": len(group), "different": len({json.dumps(r["cells"], sort_keys=True) for r in group}) > 1}
                             for rid, group in groups.items() if len(group) > 1]
    source_behaviors, target_behaviors = defaultdict(list), defaultdict(list)
    for row in rows(source, "BehaviorParam_PC"):
        source_behaviors[row["cells"]["variationId"]].append(row)
    for row in rows(snap, "BehaviorParam_PC"):
        target_behaviors[row["cells"]["variationId"]].append(row)
    behavior_pairs = {}
    for w in inventory:
        if w["sourceId"] in src:
            pair = (src[w["sourceId"]]["cells"]["behaviorVariationId"], w["cells"]["behaviorVariationId"])
            behavior_pairs.setdefault(pair, w)
    behavior_copy_signals, compared = [], 0
    for (sv, tv), weapon in behavior_pairs.items():
        by_judge = {(r["cells"]["behaviorJudgeId"], r["cells"]["refType"]): r for r in source_behaviors[sv]}
        for row in target_behaviors[tv]:
            c = row["cells"]
            sr = by_judge.get((c["behaviorJudgeId"], c["refType"]))
            if not sr:
                continue
            compared += 1
            value, source_value = c["stamina"], sr["cells"]["stamina"]
            if source_value > 1 and source_value == value:
                behavior_copy_signals.append({"weaponId": weapon["id"], "name": weapon["name"],
                                               "targetBehaviorId": row["id"], "sourceBehaviorId": sr["id"], "stamina": value})
    return {"label": label, "identity": snap["identity"], "weapons": inventory, "weaponFindings": findings,
            "behaviorStaminaAudit": {"variationPairs": len(behavior_pairs), "comparedRows": compared,
                                      "copySignals": behavior_copy_signals,
                                      "boundary": "variationId+judgeId+refType identifies comparison candidates, not runtime equivalence"},
            "arts": art_inventory, "artFindings": art_findings, "duplicateIds": duplicates,
            "counts": {"allWeaponRows": len(rows(snap, "EquipParamWeapon")), "auditedWeaponIds": len(inventory),
                       "namedWeaponTexts": len({w["name"] for w in inventory if w["name"]}),
                       "weaponFamilies": len({w["familyId"] for w in inventory}),
                       "sourceMappedWeaponIds": sum(w["sourceId"] is not None for w in inventory),
                       "referencedArtIds": len(art_inventory), "weaponFindings": dict(Counter(f["code"] for f in findings)),
                       "artFindings": dict(Counter(f["code"] for f in art_findings))}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument('--current', type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    curroot = args.current.resolve()
    curmanifest, curlayers, cureffective = resolve_package(curroot)
    source_config = pk.load_json(ROOT / "tools/ERR-Port-Catalog/sources.json")
    srcreg = Path(source_config["contentSource"]["regulation"])
    source = snapshot("source", "er", srcreg, text_files_in(srcreg.parent / "msg/zhocn"), out)
    native_root = Path(pk.load_json(ROOT / "tools/ERR-Port-Catalog/comparison-sources.json")["nativeRoot"])
    native = snapshot("native", "nr", native_root / "regulation.bin", text_files_in(ROOT / "Catalogs/ERR/native-text/msg/zhocn"), out)
    catalog = pk.load_json(ROOT / "Catalogs/ERR/catalog.json")
    # Catalog source entries are only used when their content input is current.
    expected = next(f["sha256"] for f in catalog["meta"]["sourceFiles"] if f["path"].lower().endswith("regulation.bin"))
    if source["identity"]["regulation"]["sha256"] != expected:
        raise RuntimeError("Catalog source regulation is stale")
    targets = [("current", curmanifest, curlayers, cureffective)]
    if args.candidate:
        m, layers, effective = resolve_package(args.candidate)
        integrity = pk.load_json(args.candidate / m["integrityManifest"])
        targets.append(("candidate", m, layers, effective))
    summary = {}
    for label, manifest, layers, effective in targets:
        snap = snapshot(label, "nr", effective("regulation.bin"), text_files_in(None, effective), out)
        report = audit(label, snap, native, source, [i for i in catalog["items"] if i["table"] == "EquipParamWeapon"])
        report["package"] = {"packageId": manifest["packageId"], "layers": list(map(str, layers))}
        pk.write_json(out / (label + "-audit.json"), report)
        summary[label] = report["counts"]
        print(label + ": " + json.dumps(report["counts"], ensure_ascii=False), flush=True)
    pk.write_json(out / "summary.json", summary)
    if pk._Server.proc:
        pk._Server.proc.terminate()


if __name__ == "__main__":
    main()
