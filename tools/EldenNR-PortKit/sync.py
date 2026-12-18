"""Evidence-backed weapon synchronization, sharing PortKit's reader/schema/walker.

Never writes game data, catalog records, components, or sibling task Work.
"""
from __future__ import annotations

import hashlib
import importlib
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

CATEGORIES = ("数值", "异常积蓄", "简单效果", "特殊效果", "目标缺行")


def catalog_tools(pk):
    # Reuse the catalog's guarded identity matching and effect field vocabulary.
    directory = str(pk.PROJECT / "tools/ERR-Port-Catalog")
    if directory not in sys.path:
        sys.path.insert(0, directory)
    return importlib.import_module("compare")


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def select_roots(a, pk):
    path = pk.proj(a.catalog)
    catalog = pk.load_json(path)
    items = {x["key"].rsplit(":", 1)[0]: x for x in catalog["items"]
             if x["table"] == "EquipParamWeapon" and x.get("occurrence", 0) == 0}
    roots = set(a.root or [])
    if a.category:
        roots.update(k for k, x in items.items() if x["category"] == a.category and not x.get("internal"))
        if not roots:
            raise ValueError(f"目录没有武器类别 {a.category!r}")
    if not roots:
        raise ValueError("提供 --root EquipParamWeapon:ID 或 --category 类别")
    if any(pk.parse_root(k)[0] != "EquipParamWeapon" for k in roots):
        raise ValueError("整类同步只接受 EquipParamWeapon 根")
    source = pk.load_json(path.parent / "source-content.json")
    reg = a.regulation or pk.default_source_regulation()
    identity = next((f for f in source["sourceFiles"] if Path(f["path"]).resolve() == Path(reg).resolve()), None)
    if identity is None or digest(reg) != identity["sha256"]:
        raise ValueError("所选源与 Catalogs/ERR 的源身份不符；先定向刷新目录")
    # Text identities matter for root matching and names, not just regulation.
    for f in source["sourceFiles"]:
        if ".msgbnd" in f["path"] and digest(f["path"]) != f["sha256"]:
            raise ValueError("ERR 目录名称输入已变化；先定向刷新目录")
    missing = sorted(roots - items.keys())
    if missing:
        raise ValueError(f"目录未收录根：{missing}")
    return sorted(roots, key=lambda k: pk.parse_root(k)[1]), items, catalog, source


def target_index(pk, reg, compare):
    """Use a validated cache, or read the actual target (including historical bases)."""
    cache = pk.PROJECT / "Catalogs/ERR/comparison-current.json"
    data = pk.load_json(cache) if cache.exists() else {}
    files = data.get("sourceFiles", [])
    regulation = next((f for f in files if Path(f["path"]).resolve() == Path(reg.path).resolve()), None)
    if regulation and all(Path(f["path"]).is_file() and digest(f["path"]) == f["sha256"] for f in files):
        return compare.Index(data), {"method": "validated-catalog-cache", "path": str(cache), "sha256": digest(cache)}
    rows = [{**r, "occurrence": r.get("occ", 0)} for r in reg.column("EquipParamWeapon", ["equipModelId", "wepType"])]
    texts = {}
    for lang, folder in (("zh", "zhocn"), ("en", "engus")):
        requests = [{"bnd": str(Path(reg.path).parent / "msg" / folder / b), "fmg": "WeaponName" + suffix, "ids": "*"}
                    for b in ("item.msgbnd.dcx", "item_dlc01.msgbnd.dcx") for suffix in ("", "_dlc01")]
        result = pk.port_read({"fmg": requests})
        texts[lang] = {block["fmg"]: {"entries": [{"id": int(i), "text": t} for i, t in block.get("entries", {}).items()]}
                       for block in result["fmg"] if block.get("entries")}
    data = {"game": "NR", "tables": {"EquipParamWeapon": rows}, "texts": texts, "effects": {}}
    return compare.Index(data), {"method": "actual-target-param-and-fmg", "regulation": reg.path}


class EvidenceMap:
    def __init__(self):
        self.claims = defaultdict(lambda: defaultdict(list))
        self.gaps = []

    def add(self, table, source, target, evidence):
        if isinstance(source, int) and isinstance(target, int) and source >= 0 and target >= -1:
            if evidence not in self.claims[(table, source)][target]:
                self.claims[(table, source)][target].append(evidence)

    def get(self, key):
        values = self.claims.get(key, {})
        return next(iter(values)) if len(values) == 1 else None

    def export(self):
        params, evidence, conflicts = defaultdict(dict), {}, []
        for (p, s), targets in sorted(self.claims.items()):
            if len(targets) != 1:
                conflicts.append({"source": f"{p}:{s}", "targets": dict(targets)})
                continue
            t, proof = next(iter(targets.items()))
            params[p][str(s)] = t
            evidence[f"{p}:{s}"] = proof
        return {"schema": "EldenNR.PortKit.IdMap.v1", "params": dict(params), "external": {}, "dropped": {},
                "evidence": evidence, "conflicts": conflicts, "gaps": self.gaps}


def explicit_maps(value, evidence, mappings, default_table=None):
    """Only paired identities; ID sets, donors from NR and list order are not mappings."""
    if isinstance(value, list):
        for v in value:
            explicit_maps(v, evidence, mappings, default_table)
    elif isinstance(value, dict):
        table = value.get("sourceParam") or value.get("sourceTable") or value.get("table") or value.get("param") or value.get("type") or default_table
        source = value.get("sourceRowId", value.get("sourceId"))
        target = value.get("targetRowId", value.get("targetId", value.get("rowId")))
        if table and source is not None and target is not None and value.get("targetParam", value.get("targetTable", table)) == table:
            mappings.add(table, source, target, evidence)
        for name in ("params", "paramMap", "paramIdMap", "idMapping", "mapping"):
            for p, pairs in value.get(name, {}).items() if isinstance(value.get(name), dict) else []:
                if not isinstance(pairs, dict):
                    continue
                for s, t in pairs.items():
                    if str(s).isdigit() and isinstance(t, int):
                        mappings.add(p, int(s), t, evidence)
        # A donor is usually a schema/template, not a source identity. Require
        # an explicit content-source declaration even for an ER/ERR path.
        donor = str(value.get("donor", "")).replace("\\", "/").lower()
        if table and value.get("donorIsSource") is True and (value.get("donorGame") in ("er", "ER") or "/inputs/err/" in donor):
            mappings.add(table, value.get("donorRowId"), value.get("rowId"), evidence)
        # Legacy registered ID declarations sometimes encode the pair in a
        # typed semantic name. Only explicit row labels qualify, not amounts.
        target = value.get("rowId", value.get("id"))
        if table and isinstance(target, int):
            alias = {"SpEffectVfxParam": "VFX", "SpEffectParam": "SpEffect", "EquipParamWeapon": "Weapon",
                     "AtkParam_Pc": "Attack", "BehaviorParam_PC": "Behavior", "SwordArtsParam": "SwordArts"}.get(table, table)
            for name in ("semanticName", "afterName"):
                label = str(value.get(name, ""))
                matches = re.findall(r"\b(?:source|ERR|ER)\s+(?:" + re.escape(table) + "|" + re.escape(alias) + r")(?:\s+(?:row|id))?\s*[:#]?\s*(\d+)\b", label, re.I)
                if table == "SpEffectParam" and re.search(r"\bclosure\b", label, re.I):
                    matches += re.findall(r"\bsource\s+(\d+)(?=[;,]|$)", label, re.I)
                sources = {int(s) for s in matches}
                if len(sources) == 1:
                    mappings.add(table, next(iter(sources)), target, {**evidence, "label": label})
        for k, v in value.items():
            if isinstance(v, (dict, list)) and k not in ("actualChanges", "actualOwners", "cells", "fields", "before", "after"):
                explicit_maps(v, evidence, mappings, table)


def component_maps(pk, items, roots, index):
    mappings = EvidenceMap()
    owners = defaultdict(list)
    paths = pk.PROJECT / "inputs/mappings.json"
    if paths.is_file():
        explicit_maps(pk.load_json(paths), {"kind": "file", "path": str(paths), "sha256": digest(paths)}, mappings)
    # Native identity and older same-ID imports are proven by PARAM + effective name.
    for key in roots:
        p, s = pk.parse_root(key)
        match = index.match(items[key])
        t = match.get("rowId")
        if t is not None:
            proof = {"kind": "param-and-name-identity", "method": match["method"], "sourceName": items[key]["english"],
                     "targetName": match.get("english"), "target": f"{p}:{t}", "operations": owners.get((p, t), [])}
            mappings.add(p, s, t, proof)
        elif match["state"] in ("ambiguous", "id_collision"):
            mappings.gaps.append({"source": key, "reason": match["method"], "candidates": match["candidateIds"]})
        elif mappings.get((p, s)) is None:
            mappings.gaps.append({"source": key, "reason": "当前目标没有同一武器的定义/名称证据，映射文件也没有精确记录"})
    return mappings, owners


def normalize(pk, param, cells, skip=(), mappings=None, edges=()):
    out = {}
    rules = pk.RULES.get("sync", {})
    amounts = set(rules.get("amountFields", {}).get(param, []))
    costs = set(pk.RULES.get("costFields", {}).get(param, [])) | amounts
    # A semantic relation (variationId -> many Behavior rows) is not an ID
    # field. Duplicate occurrences can also reference different IDs in one
    # field: only remap the exact value carried by this occurrence.
    refs = {(e["field"], pk.parse_root(e["to"])[1]): pk.parse_root(e["to"]) for e in edges}
    for f, v in cells.items():
        if f in skip or pk.IGNORED_COMPARE.match(f):
            continue
        sentinels = set(rules.get("fieldSentinels", {}).get(param, {}).get(f, {0} if f in amounts else pk.SENTINELS))
        if f in costs and isinstance(v, (int, float)) and v not in sentinels:
            v = v / rules.get("costDivisor", 10)
        elif mappings and pk.is_id(v) and (f, v) in refs and mappings.get(refs[(f, v)]) is not None:
            v = mappings.get(refs[(f, v)])
        out[f] = v
    return out


def occurrence_groups(pk, param, source, target, skip, mappings, edges):
    """Compare duplicate row multisets in the target unit, without row pairing."""
    import json
    common = set.intersection(*(set(r["cells"]) for r in source + target)) - set(skip)
    def signature(row, is_source):
        cells = normalize(pk, param, row["cells"], skip, mappings, edges) if is_source else row["cells"]
        return json.dumps({f: round(float(v), 4) if isinstance(v, (int, float)) and not isinstance(v, bool) else v
                           for f, v in cells.items() if f in common and not pk.IGNORED_COMPARE.match(f)}, sort_keys=True)
    return Counter(signature(r, True) for r in source), Counter(signature(r, False) for r in target)


def target_variant_parents(reg, roots):
    """Reverse actual origin links, never infer a target by numeric offset."""
    fields = ["originEquipWep"] + [f"originEquipWep{i}" for i in range(1, 11)]
    found = {}
    for row in reg.column("EquipParamWeapon", fields):
        parents = {v for v in row["cells"].values() if v in roots and v != row["id"]}
        if parents:
            found[row["id"]] = parents
    return found


def target_variants(reg, roots):
    return set(roots) | set(target_variant_parents(reg, roots))


def simple_effect(pk, cells, source_text=""):
    for spec in pk.RULES["sync"]["simpleEffects"]:
        field = spec.get("field")
        if field in cells and isinstance(cells[field], (int, float)):
            value = cells[field]
            if value >= spec.get("minimum", float("-inf")) and (("lessThan" in spec and value < spec["lessThan"]) or ("greaterThan" in spec and value > spec["greaterThan"])):
                return spec
        if spec.get("textPattern") and re.search(spec["textPattern"], source_text):
            return spec
    return None


def classify(pk, param, field, cells, source_text=""):
    if field in pk.RULES["ailmentFields"]:
        return "异常积蓄"
    if param in ("SpEffectParam", "AttachEffectParam"):
        return "简单效果" if simple_effect(pk, cells, source_text) else "特殊效果"
    if param == "EquipParamWeapon" and re.match(pk.RULES["mechanismRootFields"], field):
        return "特殊效果"
    if re.match(pk.RULES["sync"]["specialFields"], field):
        return "特殊效果"
    return "数值"


def recommendation(pk, category):
    return pk.RULES["sync"]["actions"][category]


def difference_action(pk, param, rid, category, field=None, value=None):
    pt = pk.RULES["perfectTimingSpEffect"]
    effect_id = rid if param == "SpEffectParam" else value if field and re.match(pk.RULES["mechanismRootFields"], field) else None
    if pk.is_id(effect_id) and pt["min"] <= effect_id <= pt["max"]:
        return "按项目 3A 移除完美时机加速闭包并清理消费者，不制作固有词条"
    if param == "SpEffectParam" and rid in pk.RULES["sync"]["infrastructureRoots"]:
        return "核对 ERR 基础监听的 NR 兼容消费者；基础设施不单独制作固有词条"
    return recommendation(pk, category)


def school_facts(pk, cells):
    spec = pk.RULES["sync"]
    kinds = [kind for kind, flag in spec["schoolKindFlags"].items() if cells.get(flag)]
    # The ER field is shared by sorceries/incantations (and other magic-system
    # consumers). Both flags do not prove a particular spell-school identity.
    kind = kinds[0] if len(kinds) == 1 else "unknown"
    return [{"kind": kind, "eligibleKinds": kinds, "id": cells[f], "field": f}
            for f in spec["schoolFields"] if cells.get(f, 0) > 0]


def descendants(root, edges):
    children = defaultdict(list)
    for e in edges:
        children[e["from"]].append(e["to"])
    seen, stack = set(), [root]
    while stack:
        key = stack.pop()
        if key not in seen:
            seen.add(key)
            stack.extend(children[key])
    return seen


def carrier_chains(pk, reg, weapon_ids):
    """Preserve pool occurrences; multi-choice pools never count as intrinsic."""
    spec = pk.RULES["sync"]["intrinsicChain"]
    carriers = reg.column("EquipParamCustomWeapon", ["targetWeaponId", "isCursed"] + spec["carrierSlots"])
    carriers = [r for r in carriers if r["cells"].get("targetWeaponId") in weapon_ids]
    pools = {v for r in carriers for f, v in r["cells"].items() if f in spec["carrierSlots"] and pk.is_id(v)}
    reg.fetch({"AttachEffectTableParam": pools})
    aids = set()
    chains = defaultdict(list)
    for carrier in carriers:
        if not any(pk.is_id(carrier["cells"].get(f)) for f in spec["carrierSlots"]):
            chains[carrier["cells"]["targetWeaponId"]].append({"carrierId": carrier["id"], "occurrence": carrier.get("occ", carrier.get("occurrence", 0)),
                "isCursed": carrier["cells"].get("isCursed"), "slot": None, "tableId": None, "fixed": False,
                "attachEffectId": None, "choices": [], "missingTable": False, "emptyCarrier": True})
        for slot in spec["carrierSlots"]:
            pool = carrier["cells"].get(slot)
            if not pk.is_id(pool):
                continue
            members = reg.rows.get(("AttachEffectTableParam", pool), [])
            active = [r for r in members if any(r["cells"].get(f, 0) > 0 for f in spec["weightFields"])]
            choices = {r["cells"].get("attachEffectId") for r in active}
            fixed = len(choices) == 1 and pk.is_id(next(iter(choices)))
            aid = next(iter(choices)) if fixed else None
            if aid:
                aids.add(aid)
            chains[carrier["cells"]["targetWeaponId"]].append({"carrierId": carrier["id"], "occurrence": carrier.get("occ", carrier.get("occurrence", 0)),
                "isCursed": carrier["cells"].get("isCursed"), "slot": slot, "tableId": pool,
                "fixed": fixed, "attachEffectId": aid, "choices": sorted(x for x in choices if isinstance(x, int)), "missingTable": not members})
    reg.fetch({"AttachEffectParam": aids})
    effects = {v for i in aids if reg.get("AttachEffectParam", i) for f, v in reg.get("AttachEffectParam", i)["cells"].items()
               if f in spec["effectFields"] and pk.is_id(v)}
    reg.fetch({"SpEffectParam": effects})
    return dict(chains)


def mechanism_design(pk, src, root, item, edges, target_intrinsics, source_data, compare):
    row = src.get(*pk.parse_root(root))
    effects = []
    base_names = [x["name"] for x in target_intrinsics if x.get("name")]
    blessings = [n for n in base_names if "庇佑" in n]
    effect_texts = compare.fmg(source_data, "zh", "WeaponEffect")
    text = "\n".join(effect_texts.get(v, "") for f, v in row["cells"].items() if f.startswith("spEffectMsgId"))
    plain_text = re.sub(r"<[^>]*>", "", text)
    info_lines = [line for line in plain_text.splitlines() if line.strip() and not re.search(r"累积.*量表|积累.*量表", line)]
    info = "；".join(info_lines)
    if re.search(r"\d+(?:\.\d+)?[%％]", info):
        info = "效果文案待确认（源说明含百分比；保留真实条件并改为定性用语）"
    mechanism_roots = [e for e in edges if e["from"] == root and e["to"].startswith("SpEffectParam:")
                       and e["field"].startswith("residentSpEffectId") and pk.parse_root(e["to"])[1] not in pk.RULES["sync"]["infrastructureRoots"]]
    for e in edges:
        if e["from"] != root or not e["to"].startswith("SpEffectParam:") or not re.fullmatch(r"residentSpEffectId\d*|spEffectBehaviorId\d+", e["field"]):
            continue
        if pk.parse_root(e["to"])[1] in pk.RULES["sync"].get("infrastructureRoots", []):
            continue
        sub = descendants(e["to"], [x for x in edges if x["from"].startswith("SpEffectParam:") and x["to"].startswith("SpEffectParam:")])
        pt = pk.RULES["perfectTimingSpEffect"]
        direct = src.get(*pk.parse_root(e["to"]))
        amounts = {f: direct["cells"][f] for f in pk.RULES["ailmentFields"] if direct and direct["cells"].get(f, 0) > 0}
        extra_direct = direct and (any(f not in pk.RULES["ailmentFields"] and (v := direct["cells"].get(f)) is not None and abs(v - neutral) > 1e-6
                                      for f, (_, neutral) in compare.FEATURES.items())
                                   or simple_effect(pk, direct["cells"])
                                   or school_facts(pk, direct["cells"]))
        if amounts:
            effects.append({"category": "异常积蓄", "source": e["to"], "via": e["field"], "weaponBuildup": True,
                            "fields": amounts, "name": None, "info": None, "requiresIntrinsic": False,
                            "action": recommendation(pk, "异常积蓄")})
            if not extra_direct:
                continue
        if pt["min"] <= pk.parse_root(e["to"])[1] <= pt["max"]:
            continue
        meaningful = []
        simple = None
        schools = []
        for key in sorted(sub):
            effect = src.get(*pk.parse_root(key))
            if not effect:
                continue
            c = effect["cells"]
            simple = simple or simple_effect(pk, c, plain_text if len(mechanism_roots) == 1 else "")
            fields = {f: v for f, (label, neutral) in compare.FEATURES.items() if f not in pk.RULES["ailmentFields"] and (v := c.get(f)) is not None and abs(v - neutral) > 1e-6}
            if fields:
                meaningful.append({"row": key, "fields": fields})
            schools.extend({**fact, "row": key} for fact in school_facts(pk, c))
        # Baseline ERR equipment listener infrastructure is kept in raw closure,
        # not presented as a new passive ability just because its IDs differ.
        triggers = {f: direct["cells"].get(f) for f in ("stateInfo", "conditionHp", "conditionHpRate", "invocationConditionsStateChange1", "applyIdOnGetSoul", "cycleOccurrenceSpEffectId")
                    if direct and direct["cells"].get(f) not in (None, 0, -1)}
        if not meaningful and not simple and not schools and not triggers:
            continue
        # A pure status root's later DOT is already covered by its native buildup.
        if amounts and not extra_direct:
            continue
        combined = simple and simple.get("field") == "artsConsumptionRate" and bool(meaningful)
        category = "简单效果" if simple and not schools and not combined else "特殊效果"
        school = next((x for x in schools if str(x["id"]) in pk.RULES["sync"]["schoolNames"].get(x["kind"], {})), None)
        if blessings:
            name = blessings[0] if len(blessings) == 1 else "已有庇佑名称（确认承载条目）"
        elif simple and category == "简单效果":
            name = simple["name"]
        elif school:
            name = pk.RULES["sync"]["schoolNames"][school["kind"]][str(school["id"])] + ("秘仪" if school["kind"] == "magic" else "信仰")
        elif any(s["kind"] in ("magic", "miracle") for s in schools):
            kind = next(s["kind"] for s in schools if s["kind"] in ("magic", "miracle"))
            name = "学派名待确认（××秘仪）" if kind == "magic" else "学派名待确认（××信仰）"
        else:
            name = item["name"] if len(item["name"]) <= 8 else "独特短名待确认"
        effects.append({"category": category, "source": e["to"], "via": e["field"], "weaponBuildup": False,
                        "requiresIntrinsic": True, "name": name, "info": info or "效果及触发需完成消费者核对后确认 Info",
                        "preserveNames": blessings, "sourceEffectText": text, "semanticFields": meaningful, "schools": schools, "triggerFields": triggers,
                        "infoScope": "源武器整体效果摘要；确认机制归属后再写最终 Info，不按文本槽顺序配对消费者",
                        "runtimeReviewRequired": not meaningful or any(s["kind"] == "unknown" for s in schools),
                        "action": recommendation(pk, category)})
    return effects


def analyze(a, pk, with_closure):
    roots, items, catalog, source_data = select_roots(a, pk)
    compare = catalog_tools(pk)
    src = pk.Regulation("er", a.regulation or pk.default_source_regulation())
    tgt = pk.Regulation("nr", a.target_regulation or pk.default_target_regulation())
    index, target_proof = target_index(pk, tgt, compare)
    mappings, owners = component_maps(pk, items, roots, index)
    if a.idmap:
        explicit_maps(pk.load_json(a.idmap), {"kind": "task-idmap", "path": str(Path(a.idmap).resolve()), "sha256": digest(a.idmap)}, mappings)
    source_roots = sorted({pk.parse_root(k) for k in roots} |
                          {("EquipParamWeapon", i) for k in roots for i in items[k].get("variantIds", [])})
    # Unlike closure's native leaf pruning, synchronization compares EVERY row.
    nodes, edges, external, unresolved, truncated = pk.walk(src, pk.load_schema("er"), source_roots, a.depth, all_occurrences=True)
    for k in roots:
        for i in items[k].get("variantIds", []):
            if i == pk.parse_root(k)[1]:
                continue
            # Source catalog proves membership. Native same-ID variants need
            # actual PARAM and exact effective name; unique-root fallbacks do
            # not identify a variant.
            match = index.match({**items[k], "sourceId": i})
            if match.get("rowId") == i and "同表同 ID" in match["method"]:
                mappings.add("EquipParamWeapon", i, i, {"kind": "param-and-name-variant", "root": k, "method": match["method"]})
    mappings.claims = defaultdict(lambda: defaultdict(list), {k: v for k, v in mappings.claims.items() if k in nodes})
    mappings.gaps = [g for g in mappings.gaps if pk.parse_root(g["source"]) in nodes]
    if not with_closure:
        recovered = mappings.export()
        for p, i in sorted(nodes):
            if mappings.get((p, i)) is None:
                recovered["params"].setdefault(p, {})[str(i)] = None
                recovered["gaps"].append({"source": f"{p}:{i}", "reason": "没有注册组件/精确身份的逐行映射证据"})
        return {"schema": "EldenNR.PortKit.RecoveredMap.v1", "source": {"regulation": src.path, "sha256": src.sha256},
                "target": {"regulation": tgt.path, "sha256": tgt.sha256, "identityEvidence": target_proof},
                "roots": roots, "sourceVariantRoots": [f"{p}:{i}" for p, i in source_roots],
                "truncatedAtDepth": truncated, **recovered}
    outgoing = defaultdict(list)
    for edge in edges:
        outgoing[edge["from"]].append(edge)
    wanted = defaultdict(set)
    for p, i in nodes:
        t = mappings.get((p, i))
        wanted[p].add(i if t is None else t)
    tgt.fetch(wanted)
    # Strict native equality is evidence; numeric coincidence alone is not.
    for p, i in sorted(nodes):
        if mappings.claims.get((p, i)):
            continue
        s, t = src.get(p, i), tgt.get(p, i)
        skip = pk.abi_changed_fields(src.param_types.get(p), "er", "nr") | set(pk.RULES["sync"].get("typeChangedFields", {}).get(p, []))
        normalized = normalize(pk, p, s["cells"], skip)
        if t and normalized and normalized.keys() <= t["cells"].keys() and not pk.compare_rows({"cells": normalized}, t, skip):
            mappings.add(p, i, i, {"kind": "native-normalized-equality", "target": f"{p}:{i}"})
    # Same-field consumers of proven objects provide identity evidence, never
    # pair different IDs and never align lists or weapon categories by position.
    for _ in range(a.depth + 1):
        added = 0
        for edge in edges:
            p, s = pk.parse_root(edge["from"])
            t = mappings.get((p, s))
            to = pk.parse_root(edge["to"])
            if t is None or mappings.claims.get(to):
                continue
            row = tgt.get(p, t)
            sr = src.get(p, s)
            if row and row["cells"].get(edge["field"]) == sr["cells"].get(edge["field"]) == to[1] and tgt.get(*to):
                mappings.add(*to, to[1], {"kind": "same-id-proven-consumer", "owner": edge["from"], "field": edge["field"]})
                added += 1
        if not added:
            break
    target_roots = {mappings.get(k) for k in source_roots} - {None, -1}
    target_roots = target_variants(tgt, target_roots)
    tnodes, tedges, texternal, tunresolved, ttruncated = pk.walk(tgt, pk.load_schema("nr"), [("EquipParamWeapon", i) for i in sorted(target_roots) if tgt.get("EquipParamWeapon", i)], a.depth, all_occurrences=True)
    chains = carrier_chains(pk, tgt, {i for p, i in tnodes if p == "EquipParamWeapon"})
    attach_ids = {c["attachEffectId"] for cs in chains.values() for c in cs if c["fixed"] and not c["isCursed"]}
    direct_attaches = {i: tgt.get("EquipParamWeapon", i)["cells"].get("attachEffectId") for i in target_roots if tgt.get("EquipParamWeapon", i)}
    attach_ids.update(i for i in direct_attaches.values() if pk.is_id(i))
    tgt.fetch({"AttachEffectParam": attach_ids})
    text_ids = {tgt.get("AttachEffectParam", i)["cells"].get("attachTextId") for i in attach_ids if tgt.get("AttachEffectParam", i)} - {None}
    texts = pk.text_lookup(Path(tgt.path).parent / "msg/zhocn", "AttachEffectParam", sorted(text_ids))
    # Also record the full target PARAM graph, while carrier pool choices retain
    # their own occurrence-aware inventory rather than pretending random=fixed.
    carrier_roots = sorted({("EquipParamCustomWeapon", c["carrierId"]) for cs in chains.values() for c in cs})
    if carrier_roots:
        cns, ces, cex, cus, cts = pk.walk(tgt, pk.load_schema("nr"), carrier_roots, a.depth, all_occurrences=True)
        tnodes.update(cns)
        tedges.extend(ces)
        tunresolved.extend(cus)
        ttruncated.extend(cts)
        for kind, ids in cex.items():
            for value, locations in ids.items():
                texternal[kind].setdefault(value, []).extend(locations)
    raw_rows = {}
    diffs = []
    for (p, i), node in sorted(nodes.items()):
        key = f"{p}:{i}"
        s = src.get(p, i)
        mapped = mappings.get((p, i))
        t = tgt.get(p, mapped) if mapped is not None and mapped >= 0 else None
        skip = pk.abi_changed_fields(src.param_types.get(p), "er", "nr") | set(pk.RULES["sync"].get("typeChangedFields", {}).get(p, []))
        norm = normalize(pk, p, s["cells"], skip, mappings, outgoing[key])
        if t is None:
            reason = "映射冲突" if len(mappings.claims.get((p, i), {})) > 1 else "有同号候选但无身份映射证据" if tgt.get(p, i) else "目标缺行或未提供迁入映射"
            mappings.gaps.append({"source": key, "reason": reason, "sameIdCandidateExists": tgt.get(p, i) is not None})
            diffs.append({"source": key, "target": None, "field": None, "category": "目标缺行", "reason": reason,
                          "action": difference_action(pk, p, i, "目标缺行")})
            fields = []
        else:
            fields = pk.compare_rows({"cells": norm}, t, skip)
        for f in fields:
            category = classify(pk, p, f, s["cells"])
            diffs.append({"source": key, "target": f"{p}:{mapped}", "field": f, "category": category,
                          "sourceRaw": s["cells"][f], "normalized": norm[f], "targetValue": t["cells"][f],
                          "action": difference_action(pk, p, i, category, f, s["cells"][f])})
        raw_rows[key] = {**node, "targetId": mapped, "mappingStatus": "MAPPED" if t else "MAPPING_GAP",
                         "status": "SOURCE_ONLY" if not tgt.get(p, i) else "NATIVE_SAME" if mapped == i and not fields and norm.keys() <= t["cells"].keys() else "NATIVE_DIFFERENT",
                         "skippedTypeFields": sorted(skip & s["cells"].keys()),
                         "sourceOnlyFields": sorted(s["cells"].keys() - (t["cells"].keys() if t else set())),
                         "cells": s["cells"], "occurrenceCells": [r["cells"] for r in src.rows[(p, i)]], "diffCount": len(fields)}
        if t and (len(src.rows[(p, i)]) > 1 or len(tgt.rows[(p, mapped)]) > 1):
            # Group comparison is unordered; repeated IDs are not zipped by row order.
            ss, ts = occurrence_groups(pk, p, src.rows[(p, i)], tgt.rows[(p, mapped)], skip, mappings, outgoing[key])
            if ss != ts:
                diffs.append({"source": key, "target": f"{p}:{mapped}", "field": "*OCCURRENCES*", "category": "特殊效果",
                              "sourceCount": sum(ss.values()), "targetCount": sum(ts.values()),
                              "sourceGroup": list(ss.items()), "targetGroup": list(ts.items()), "action": "按重复行集合核对整个池；不按行排列猜 ID 映射"})
    objects = []
    for key in roots:
        target = mappings.get(pk.parse_root(key))
        match = index.match(items[key])
        selected = set().union(*(descendants(f"EquipParamWeapon:{i}", edges)
                                for i in set(items[key].get("variantIds", [])) | {pk.parse_root(key)[1]}))
        intrinsics = []
        for chain in chains.get(target, []):
            if not chain["fixed"] or chain["isCursed"]:
                continue
            row = tgt.get("AttachEffectParam", chain["attachEffectId"])
            tid = row["cells"].get("attachTextId") if row else None
            intrinsics.append({**chain, "textId": tid, "name": texts.get(tid, {}).get("AttachEffectName"),
                               "info": texts.get(tid, {}).get("AttachEffectInfo")})
        aid = direct_attaches.get(target)
        if pk.is_id(aid) and tgt.get("AttachEffectParam", aid):
            tid = tgt.get("AttachEffectParam", aid)["cells"].get("attachTextId")
            intrinsics.append({"attachEffectId": aid, "route": "EquipParamWeapon.attachEffectId", "textId": tid,
                               "name": texts.get(tid, {}).get("AttachEffectName"), "info": texts.get(tid, {}).get("AttachEffectInfo")})
        effects = mechanism_design(pk, src, key, items[key], edges, intrinsics, source_data, compare)
        # Missing definitions still expose decoded mechanisms in the design.
        for effect in effects:
            diffs.append({"source": effect["source"], "target": None, "field": effect["via"], "category": effect["category"],
                          "weapon": key, "kind": "mechanism-proposal", "action": effect["action"], "proposal": effect})
        status = "SYNC_EXISTING" if target is not None and tgt.get("EquipParamWeapon", target) else "IDENTITY_GAP" if match["state"] in ("ambiguous", "id_collision") or len(mappings.claims.get(pk.parse_root(key), {})) > 1 else "NEW_PORT"
        objects.append({"source": key, "targetId": target, "name": items[key]["name"], "english": items[key]["english"],
                        "category": items[key]["category"], "status": status, "nativeIntrinsics": intrinsics, "effects": effects,
                        "sourceVariantIds": items[key].get("variantIds", []),
                        "registeredComponentIds": sorted({e["componentId"] for es in mappings.claims.get(pk.parse_root(key), {}).values() for e in es if e.get("componentId")}),
                        "closureRows": len(selected), "differenceIndices": [n for n, d in enumerate(diffs) if d["source"] in selected and ("weapon" not in d or d["weapon"] == key)],
                        "confirmation": "待用户集中确认；已有 NR 平衡及对象特例不自动覆盖"})
    recovered = mappings.export()
    supplement = pk.load_json(a.idmap) if a.idmap else {}
    recovered["external"] = {k: dict(v) for k, v in supplement.get("external", {}).items()}
    for kind, values in external.items():
        if kind in ("fxr", "icon", "sound"):
            for value in values:
                recovered["external"].setdefault(kind, {}).setdefault(value, None)
    for p, i in nodes:
        recovered["params"].setdefault(p, {}).setdefault(str(i), None)
    recovered["source"] = {"game": "er", "regulation": src.path, "sha256": src.sha256}
    recovered["target"] = {"game": "nr", "regulation": tgt.path, "sha256": tgt.sha256, "identityEvidence": target_proof}
    recovered["rulesSha256"] = digest(pk.TOOL / "rules.json")
    return {"schema": "EldenNR.PortKit.SyncDiff.v1", "source": {"game": "er", "regulation": src.path, "sha256": src.sha256},
            "target": {"game": "nr", "regulation": tgt.path, "sha256": tgt.sha256, "identityEvidence": target_proof},
            "rulesSha256": digest(pk.TOOL / "rules.json"), "roots": roots,
            "sourceVariantRoots": [f"{p}:{i}" for p, i in source_roots], "depthLimit": a.depth,
            "summary": dict(Counter(d["category"] for d in diffs)), "objects": objects, "differences": diffs, "idmap": recovered,
            "closure": {"rows": list(raw_rows.values()), "edges": edges, "external": dict(external), "unresolvedRefs": unresolved, "truncatedAtDepth": truncated},
            "targetClosure": {"rows": list(tnodes.values()), "edges": tedges, "external": dict(texternal), "unresolvedRefs": tunresolved, "truncatedAtDepth": ttruncated},
            "carrierChains": chains, "decisions": {},
            "boundary": "完整 PARAM 引用图（含截断/缺引用及生成载体清单）；HKS/TAE/Behavior图/FXR资源内容须另核对。差异不是待覆盖清单，实机与设计覆盖不由字段推断。"}


def md_cell(value):
    return str(value if value is not None else "—").replace("|", "\\|").replace("\n", "<br>")


def write_design(out, path, pk):
    lines = ["# 武器整类同步设计单（集中确认一次）", "", f"源：`{out['source']['regulation']}`", f"目标：`{out['target']['regulation']}`", "",
             "量值按 rules.json ÷10；sentinel 与类型变化字段保留语义。数值差异以 NR 同档 donor 和已确认设计决定，不能直接覆盖。",
             "映射缺口与同号候选独立列出；随机池不计作固有词条。动作/资源内容沿现有移植流程补证据。", "",
             "源变体按目录列出的实际 ID 展开；目标变体沿实际 origin 引用展开，不推算跨游戏变体编号。基础监听不单独做词条；完美时机闭包按 3A 移除，逐条做法保存在 JSON。", "",
             "Info 提案来自源武器整体效果摘要；逐机制归属与触发须核对后定稿，不按说明槽顺序配对消费者。", "",
             "| 武器 | 源 → 目标 | 范围 | 分类数 |", "|---|---|---|---|"]
    for obj in out["objects"]:
        counts = Counter(out["differences"][n]["category"] for n in obj["differenceIndices"])
        scope = {"SYNC_EXISTING": "同步当前已有武器", "NEW_PORT": "目标缺行；可复用已注册组件" if obj.get("registeredComponentIds") else "新移植", "IDENTITY_GAP": "身份缺口，先核对"}[obj["status"]]
        lines.append(f"| {obj['name']} | `{obj['source']}` → {obj['targetId'] or '待补/预留'} | {scope} | " + "、".join(f"{k} {v}" for k, v in counts.items()) + " |")
    for obj in out["objects"]:
        lines += ["", f"## {obj['name']}", "", "| 分类 | 源证据／归一化 | 建议做法 | 名称与 Info | 确认／修改 |", "|---|---|---|---|---|"]
        for effect in obj["effects"]:
            proof = f"{effect['source']}（{effect['via']}）" + (f" {effect['fields']}" if effect.get("fields") else "")
            text = "不加词条、不写说明" if effect["category"] == "异常积蓄" else f"{effect['name']}；{effect['info']}"
            lines.append("| " + " | ".join(map(md_cell, [effect["category"], proof, effect["action"], text, ""])) + " |")
        selected = [out["differences"][n] for n in obj["differenceIndices"] if out["differences"][n].get("kind") != "mechanism-proposal"]
        for category in ("数值", "异常积蓄", "简单效果", "特殊效果", "目标缺行"):
            batch = [d for d in selected if d["category"] == category]
            if batch:
                detail = "; ".join(f"{d['source']}：{d['reason']}" if d["field"] is None else
                                   f"{d['source']}.{d['field']}: {d.get('sourceRaw', '行集合')} → {d.get('normalized', '待映射')} / NR {d.get('targetValue', '未映射')}" for d in batch[:3])
                lines.append("| " + " | ".join(map(md_cell, [category, f"{len(batch)} 条；{detail}（全部字段见 JSON）", recommendation(pk, category), "", ""])) + " |")
        if obj["nativeIntrinsics"]:
            lines.append("| 已有固有名称 | " + md_cell("、".join(dict.fromkeys(x.get("name") or str(x["attachEffectId"]) for x in obj["nativeIntrinsics"]))) + " | 保留原名，新增效果补入 Info | | |")
        if obj["status"] == "NEW_PORT":
            lines.append("| 新移植 | 当前目标没有已证明的同一武器 | 优先检查已注册组件可复用范围；其余按 closure/idmap → Reserve → Build → check → BAT | | |")
    gaps = out["idmap"]["gaps"]
    lines += ["", f"映射缺口：{len(gaps)}；冲突：{len(out['idmap']['conflicts'])}；源截断：{len(out['closure']['truncatedAtDepth'])}；目标截断：{len(out['targetClosure']['truncatedAtDepth'])}", "", out["boundary"], ""]
    Path(path).with_suffix(".md").write_text("\n".join(lines), encoding="utf-8")


def cmd_sync_diff(a, pk):
    out = analyze(a, pk, True)
    pk.write_json(a.out, out)
    write_design(out, a.out, pk)
    # Directly reusable closure/idmap inputs for the existing pipeline.
    stem = Path(a.out).with_suffix("")
    pk.write_json(str(stem) + ".closure.json", {"schema": "EldenNR.PortKit.Closure.v1", "source": out["source"], "target": out["target"],
        "roots": out["roots"], "depthLimit": out["depthLimit"], **out["closure"]})
    pk.write_json(str(stem) + ".idmap.json", out["idmap"])
    print(f"PASS|sync-diff|objects={len(out['objects'])}|differences={len(out['differences'])}|mappingGaps={len(out['idmap']['gaps'])}|out={a.out}")


def cmd_idmap_recover(a, pk):
    out = analyze(a, pk, False)
    pk.write_json(a.out, out)
    print(f"PASS|idmap-recover|mappings={len(out['evidence'])}|conflicts={len(out['conflicts'])}|gaps={len(out['gaps'])}|out={a.out}")


def carrier_donor_preserved(pk, cand, base, wid, chain, donors, grant_keys):
    """Prove inherited NR carrier augmentation, never a new innate grant.

    The reference carrier is the declared donor's carrier at the same offset. When that donor cannot supply it
    (Leda: light-greatsword class from blue Milady, purple tier and carriers from Moonveil; the base has no
    purple light greatsword), any base weapon of the same rarity whose same-offset carrier is identical proves it.
    An existing weapon moved to another tier ( Scorpion's Stinger gold→purple, no donor) uses the same
    same-rarity proof: its rot/sleep carriers now take the native purple 808110402/808110202 tables like 100+ others.
    Like the art table, a carrier's spell pools (magicTableId_*) are the port's own (melee-catalyst the
    Carian Sorcery Sword's carriers add its sorcery pool to the donor rapier's).
    """
    donor=donors.get(f'EquipParamWeapon:{wid}')
    existing=bool(base.get('EquipParamWeapon',wid))
    did=pk.parse_root(donor)[1] if donor and donor.startswith('EquipParamWeapon:') and not existing else None
    if did is None and not existing:return False
    offset=chain['carrierId']-wid
    # Any native variant offset (e.g. 900/1000/1100 ailment carriers): the exact donor carrier, table, leaf and
    # effect equality below is the proof, not the offset.
    if not 0<=offset<10000:return False
    cand.fetch({'EquipParamCustomWeapon':{chain['carrierId']}})
    weapon=cand.get('EquipParamWeapon',wid)
    rows=cand.rows.get(('EquipParamCustomWeapon',chain['carrierId']),[]);n=chain['occurrence']
    actual=rows[n]['cells'] if n<len(rows) else None
    if not weapon or not actual or actual['targetWeaponId']!=wid:return False
    def same(before,ref):
        if not before or before.get('targetWeaponId')!=ref or set(actual)!=set(before):return False
        if any(actual[f]!=v for f,v in before.items() if f not in ('targetWeaponId','swordArtsTableId','attachEffectTableId_2','magicTableId_1','magicTableId_2')):return False
        return bool(chain['slot']) and actual[chain['slot']]==before[chain['slot']]
    proven=False
    if did is not None:
        base.fetch({'EquipParamWeapon':{did},'EquipParamCustomWeapon':{did+offset}})
    reference=base.get('EquipParamWeapon',did) if did is not None else None
    if reference and all(weapon['cells'][f]==reference['cells'][f] for f in ('wepType','rarity')):
        b=base.rows.get(('EquipParamCustomWeapon',did+offset),[])
        proven=same(b[n]['cells'] if n<len(b) else None,did)
    if not proven:
        rarity={r['id']:r['cells'].get('rarity') for r in base.column('EquipParamWeapon',['rarity'])}
        mates={i for i,v in rarity.items() if i%10000==0 and v==weapon['cells'].get('rarity')}
        for r in base.column('EquipParamCustomWeapon',list(actual)):
            ref=r['cells'].get('targetWeaponId')
            if ref in mates and r['id']==ref+offset and same(r['cells'],ref):
                proven=True;break
    if not proven:return False
    table=chain['tableId'];aid=chain['attachEffectId']
    base.fetch({'AttachEffectTableParam':{table},'AttachEffectParam':{aid},'SpEffectParam':{pk.parse_root(k)[1] for k in grant_keys}})
    if [r['cells'] for r in cand.rows.get(('AttachEffectTableParam',table),[])]!=[r['cells'] for r in base.rows.get(('AttachEffectTableParam',table),[])]:return False
    for key in {f'AttachEffectParam:{aid}',*grant_keys}:
        c=cand.get(*pk.parse_root(key));b=base.get(*pk.parse_root(key))
        if not c or not b or c['cells']!=b['cells']:return False
    return True


def check_intrinsics(a, pk, rep, cand, base, objects, msg_dir, fwd):
    """Check affected deterministic carrier chains and confirmed sync requirements.

    decisions[sourceRoot] can supply targetId, requiredAttachEffectIds,
    requiredSpEffectIds, grantRoute='weapon-body', and preserveNames.
    No personal design is promoted into rules.json.
    """
    plan = pk.load_json(a.sync_plan) if getattr(a, "sync_plan", None) else None
    spec = pk.RULES["sync"]["intrinsicChain"]
    weapons = {i for p, i in objects if p == "EquipParamWeapon"}
    primary_weapons = set(weapons)
    donors={left:right for value in getattr(a,'donor',[]) for left,_,right in [value.partition('=')]}
    requirements = {}
    if plan:
        if plan.get("schema") != "EldenNR.PortKit.SyncDiff.v1":
            raise ValueError("--sync-plan 需要 sync-diff JSON")
        if digest(plan["source"]["regulation"]) != plan["source"]["sha256"]:
            rep.add("FAIL", "sync-input", "-", "同步设计单的 ERR 源已变化，需更新受影响分析")
        if digest(base.path) != plan["target"]["sha256"]:
            rep.add("FAIL", "sync-input", "-", "检查基底与同步设计单目标身份不同")
        for obj in plan["objects"]:
            decision = plan.get("decisions", {}).get(obj["source"], {})
            target = decision.get("targetId", fwd.get(pk.parse_root(obj["source"]), obj["targetId"]))
            if target not in weapons:
                continue
            requirements[target] = {**obj, **decision}
            for sid, tid in decision.get("variantTargets", {}).items():
                if int(sid) not in obj.get("sourceVariantIds", []):
                    rep.add("FAIL", "sync-variant", obj["source"], f"变体 {sid} 不在目录所证实的该武器变体中")
                    continue
                weapons.add(tid)
                requirements[tid] = {**obj, **decision}
            for sid, variant in decision.get("variantDecisions", {}).items():
                sid = int(sid)
                target_id = variant.get("targetId")
                if sid not in obj.get("sourceVariantIds", []) or fwd.get(("EquipParamWeapon", sid)) != target_id:
                    rep.add("FAIL", "sync-variant", obj["source"], f"变体决定 {sid} 缺少准确源变体／映射身份")
                    continue
                weapons.add(target_id)
                requirements[target_id] = {**obj, **decision, **variant}
    # Native target variants are selected by real origin links. This covers
    # already installed variants without guessing source -> target offsets.
    parents = target_variant_parents(cand, primary_weapons)
    generated = {r["cells"].get("targetWeaponId") for r in cand.column("EquipParamCustomWeapon", ["targetWeaponId"])}
    parents = {wid: roots for wid, roots in parents.items() if wid in generated}
    for root, req in list(requirements.items()):
        if root not in primary_weapons:
            continue
        for variant in req.get("variantDecisions", {}).values():
            target_id = variant.get("targetId")
            if target_id != root and root not in parents.get(target_id, set()):
                rep.add("FAIL", "sync-variant", f"EquipParamWeapon:{target_id}", "变体决定不属于准确原生 origin 根／生成载体")
    weapons.update(parents)
    for wid, roots in parents.items():
        inherited = [requirements[r] for r in roots if r in requirements]
        if len(inherited) == 1 and wid not in requirements:
            requirements[wid] = inherited[0]
        elif len(inherited) > 1 and wid not in requirements:
            rep.add("FAIL", "sync-variant", f"EquipParamWeapon:{wid}", f"变体引用多个同步根 {sorted(roots)}，须明确 variantTargets")
    chains = carrier_chains(pk, cand, weapons)
    before = carrier_chains(pk, base, weapons)
    base_chain = {(wid, c["carrierId"], c["occurrence"], c["slot"]): c for wid, cs in before.items() for c in cs}
    leaves = {c["attachEffectId"] for cs in chains.values() for c in cs if c["fixed"] and not c["isCursed"]}
    cand.fetch({"EquipParamWeapon": weapons})
    base.fetch({"EquipParamWeapon": weapons})
    direct = {c["cells"].get("attachEffectId") for wid in weapons if (c := cand.get("EquipParamWeapon", wid))}
    old_leaves = {c["attachEffectId"] for cs in before.values() for c in cs if c["fixed"] and not c["isCursed"]}
    old_direct = {c["cells"].get("attachEffectId") for wid in weapons if (c := base.get("EquipParamWeapon", wid))}
    direct = {v for v in direct if pk.is_id(v)}
    old_direct = {v for v in old_direct if pk.is_id(v)}
    cand.fetch({"AttachEffectParam": direct})
    base.fetch({"AttachEffectParam": leaves | old_leaves | old_direct})
    text_ids = {cand.get("AttachEffectParam", aid)["cells"].get("attachTextId") for aid in leaves if cand.get("AttachEffectParam", aid)} - {None}
    text_ids.update(cand.get("AttachEffectParam", aid)["cells"].get("attachTextId") for aid in direct if cand.get("AttachEffectParam", aid))
    text_ids.discard(None)
    old_text_ids = {base.get("AttachEffectParam", aid)["cells"].get("attachTextId") for aid in leaves | old_leaves | old_direct if base.get("AttachEffectParam", aid)} - {None}
    texts = pk.text_lookup(msg_dir, "AttachEffectParam", sorted(text_ids)) if "text" not in a.skip and msg_dir.exists() else {}
    # Base text for the current IDs too: copy-style judges only new or changed text.
    base_text = pk.text_lookup(Path(base.path).parent / "msg/zhocn", "AttachEffectParam", sorted(old_text_ids | text_ids)) if "text" not in a.skip else {}
    grants = {rid for aid in leaves if (row := cand.get("AttachEffectParam", aid))
              for f, rid in row["cells"].items() if f in spec["effectFields"] and pk.is_id(rid)}
    grants.update(rid for req in requirements.values() for rid in req.get("requiredSpEffectIds", []))
    _, effect_edges, _, effect_unresolved, effect_truncated = pk.walk(cand, pk.load_schema("nr"),
        [("SpEffectParam", rid) for rid in sorted(grants)], getattr(a, "depth", 24), all_occurrences=True)
    sp_edges = [e for e in effect_edges if e["from"].startswith("SpEffectParam:") and e["to"].startswith("SpEffectParam:")]
    seen = set()
    complete = defaultdict(set)
    carrier_complete = defaultdict(set)
    reachable_effects = defaultdict(set)
    body = {}
    cand.fetch({"EquipParamWeapon": weapons})
    for wid in weapons:
        row = cand.get("EquipParamWeapon", wid)
        body[wid] = {v for f, v in (row or {}).get("cells", {}).items() if re.fullmatch(r"spEffectBehaviorId\d+|residentSpEffectId\d*", f) and pk.is_id(v)}
    cand.fetch({"SpEffectParam": set().union(*body.values()) if body else set()})
    # Verify actual native definitions for buildup rather than trusting ERR IDs
    # or a private row merely named poison/bleed.
    native_source = pk.load_json(pk.PROJECT / "tools/ERR-Port-Catalog/comparison-sources.json")
    native = pk.Regulation("nr", str(pk.proj(native_source["nativeRoot"]) / "regulation.bin"))
    clone_seeds = {int(rid): int(seed) for req in requirements.values()
                   for rid, seed in req.get("nativeAilmentOwners", {}).items()}
    native.fetch({"SpEffectParam": (set().union(*body.values()) if body else set()) | set(clone_seeds.values())})
    base.fetch({"SpEffectParam": set(clone_seeds.values())})
    def native_reference(rid):
        original = native.get("SpEffectParam", rid)
        if original:
            return base.get("SpEffectParam", rid) or original
        seed_id = clone_seeds.get(rid)
        seed = (base.get("SpEffectParam", seed_id) or native.get("SpEffectParam", seed_id)) if native.get("SpEffectParam", seed_id) else None
        actual = cand.get("SpEffectParam", rid)
        if seed and actual:
            # A task may own buildup amounts. Every other column, including
            # state owner/successors/padding, must match the actual NR seed.
            if set(seed["cells"]) != set(actual["cells"]):
                return None
            if any(actual["cells"][f] != v for f, v in seed["cells"].items()
                   if f not in pk.RULES["ailmentFields"]):
                return None
            return seed
        return None
    base.fetch({"SpEffectParam": set().union(*body.values()) if body else set()})
    for wid in sorted(weapons):
        req = requirements.get(wid, {})
        required_aids = set(req.get("requiredAttachEffectIds", []))
        required_effects = set(req.get("requiredSpEffectIds", []))
        effects = req.get("effects", [])
        new_ailments = [e for e in effects if e.get("weaponBuildup")]
        for effect in new_ailments:
            for field in effect["fields"]:
                slots = (cand.get("EquipParamWeapon", wid) or {}).get("cells", {})
                native_hits = [slots.get(f) for f in spec["weaponBuildupSlots"]
                               if slots.get(f) in body[wid] and cand.get("SpEffectParam", slots[f])
                               and cand.get("SpEffectParam", slots[f])["cells"].get(field, 0) > 0
                               and native_reference(slots[f])
                               and native_reference(slots[f])["cells"].get(field, 0) > 0]
                if native_hits:
                    incompatible = []
                    for rid in native_hits:
                        reference = native_reference(rid)
                        actual = cand.get("SpEffectParam", rid)["cells"]
                        incompatible.extend(f"{rid}.{f}" for f in spec["nativeAilmentSemanticFields"]
                                            if f in reference["cells"] and actual.get(f) != reference["cells"][f])
                    if incompatible:
                        rep.add("FAIL", "weapon-native-buildup", f"EquipParamWeapon:{wid}", f"NR 原生异常 Owner 的状态／后继语义被改写：{incompatible}")
                    else:
                        rep.add("PASS", "weapon-native-buildup", f"EquipParamWeapon:{wid}", f"{field} 已进入武器原生命中槽，NR 原生 Owner {native_hits}")
                else:
                    rep.add("FAIL", "weapon-native-buildup", f"EquipParamWeapon:{wid}", f"{field} 未进入武器原生命中异常槽／没有 NR 原生异常 Owner；词条不能代替量表")
        for chain in chains.get(wid, []):
            old = base_chain.get((wid, chain["carrierId"], chain["occurrence"], chain["slot"]))
            link_changed = old is None or old.get("tableId") != chain["tableId"] or old.get("attachEffectId") != chain["attachEffectId"]
            if chain["missingTable"]:
                # Requirements belong to their deterministic leaves, not every
                # inherited random slot. Required/carrier completeness below
                # still rejects any requested leaf that is actually missing.
                if link_changed:
                    rep.add("FAIL", "intrinsic-chain", f"EquipParamCustomWeapon:{chain['carrierId']}.{chain['slot']}", f"缺 AttachEffectTableParam:{chain['tableId']}")
                continue
            if not chain["fixed"] or chain["isCursed"]:
                continue
            aid = chain["attachEffectId"]
            row = cand.get("AttachEffectParam", aid)
            previous = base.get("AttachEffectParam", aid)
            leaf_changed = previous is None or (row is not None and bool(pk.compare_rows(row, previous)))
            if not (link_changed or leaf_changed or aid in required_aids):
                continue
            key = (wid, aid)
            if key in seen:
                if aid in complete[wid]:
                    carrier_complete[(wid, chain["carrierId"], chain["occurrence"])].add(aid)
                continue
            seen.add(key)
            owner = f"AttachEffectParam:{aid}"
            start = rep.count("FAIL")
            if row is None:
                rep.add("FAIL", "intrinsic-chain", owner, "固定词条叶缺定义")
                continue
            c = row["cells"]
            refs = {c[f] for f in spec["effectFields"] if pk.is_id(c.get(f))}
            # Greatswords25 also has explicitly display-only leaves: the exact
            # weapon-body grant must be declared and linked, never guessed.
            body_grant = req.get("grantRoute") == "weapon-body" and required_effects and required_effects <= body[wid]
            if not refs and not body_grant:
                rep.add("FAIL", "intrinsic-chain", owner, "固定叶没有 SpEffect 消费者；如采用已验收大剑的本体施加路线，设计单须声明准确 requiredSpEffectIds 与 grantRoute")
            for rid in refs:
                if cand.get("SpEffectParam", rid) is None:
                    rep.add("FAIL", "intrinsic-chain", owner, f"缺 SpEffectParam:{rid}")
            grant_keys = set().union(*(descendants(f"SpEffectParam:{rid}", sp_edges) for rid in refs or required_effects))
            for u in effect_unresolved:
                if u["owner"].partition(".")[0] in grant_keys and "SpEffectParam" in u["candidates"]:
                    rep.add("FAIL", "intrinsic-chain", owner, f"效果后继缺行：{u['owner']} → SpEffectParam:{u['value']}")
            if set(effect_truncated) & grant_keys:
                rep.add("FAIL", "intrinsic-chain", owner, "效果链检查存在深度截断，须提高 --depth")
            if "icon" not in a.skip and not pk.is_id(c.get(spec["iconField"])):
                rep.add("FAIL", "intrinsic-icon", owner, f"词条图标为空：{spec['iconField']}={c.get(spec['iconField'])}")
            tid = c.get("attachTextId")
            if "text" not in a.skip:
                for fmg in spec["textFields"]:
                    if not texts.get(tid, {}).get(fmg):
                        rep.add("FAIL", "intrinsic-text", owner, f"attachTextId={tid} 缺 {fmg}（名称/说明按实际文本 ID 检查）")
                if "copy-style" not in a.skip:
                    import copy_style
                    copy_style.lint_changed(rep, "copy-style", owner, texts.get(tid), base_text.get(tid),
                                            {"AttachEffectName": copy_style.affix_name, "AttachEffectInfo": copy_style.affix_info})
                expected_names = req.get("preserveNames", [])
                old_tid = previous["cells"].get("attachTextId") if previous else None
                old_name = base_text.get(old_tid, {}).get("AttachEffectName")
                new_name = texts.get(tid, {}).get("AttachEffectName")
                if old_name and ("庇佑" in old_name or old_name in expected_names) and new_name != old_name:
                    rep.add("FAIL", "intrinsic-name", owner, f"已有固有/庇佑名称应保留：{old_name} → {new_name}")
            # A newly attached native ailment leaf is still a forbidden buildup
            # presentation, even if it reuses an existing AttachEffectParam ID.
            if link_changed or leaf_changed:
                direct_buildup = [pk.parse_root(key)[1] for key in grant_keys if cand.get(*pk.parse_root(key))
                                  and any(cand.get(*pk.parse_root(key))["cells"].get(f, 0) > 0 for f in pk.RULES["ailmentFields"])]
                inherited=bool(direct_buildup) and carrier_donor_preserved(pk,cand,base,wid,chain,donors,grant_keys)
                # Same carrier slot already granted the same native ailment in the base (e.g. a tier
                # change 8110202 -> gold tier): not a newly attached buildup.
                # old slot may be a random leaf in the base (no attachEffectId), e.g. gold→purple table swap
                if direct_buildup and not inherited and old is not None and pk.is_id(old.get("attachEffectId")):
                    def ailment_kinds(reg, attach_id):
                        r = reg.get("AttachEffectParam", attach_id)
                        if r is None:
                            return set()
                        sp_ids = [r["cells"][f] for f in spec["effectFields"] if pk.is_id(r["cells"].get(f))]
                        reg.fetch({"SpEffectParam": set(sp_ids)})
                        return {f for rid in sp_ids if reg.get("SpEffectParam", rid)
                                for f in pk.RULES["ailmentFields"] if reg.get("SpEffectParam", rid)["cells"].get(f, 0) > 0}
                    base.fetch({"AttachEffectParam": {old["attachEffectId"]}})
                    was = ailment_kinds(base, old["attachEffectId"])
                    if was and was == ailment_kinds(cand, aid):
                        inherited = True
                        rep.add('INFO', 'inherited-carrier-augmentation', owner,
                                f'同一载体槽在基底已是同种原生异常词条 {old["attachEffectId"]}（{sorted(was)}），只换档位')
                if inherited:
                    rep.add('INFO','inherited-carrier-augmentation',owner,'明确同类同品质 donor 的载体槽、完整词条表、叶和效果链与基底逐字段相同；不是本次新增异常固有',donor=donors.get(f'EquipParamWeapon:{wid}'),carrierId=chain['carrierId'],slot=chain['slot'])
                if direct_buildup and not inherited and (new_ailments or all(cand.get("SpEffectParam", rid)["cells"].get("wepParamChange") == 3 for rid in direct_buildup)):
                    rep.add("FAIL", "buildup-in-intrinsic", owner, f"新增异常积蓄被挂进固定词条（{direct_buildup}）；应使用武器原生异常槽且不新增说明")
            if rep.count("FAIL") == start:
                complete[wid].add(aid)
                carrier_complete[(wid, chain["carrierId"], chain["occurrence"])].add(aid)
                reachable_effects[wid].update(refs or required_effects)
                rep.add("PASS", "intrinsic-chain", f"EquipParamWeapon:{wid}", f"CustomWeapon {chain['carrierId']} → Table {chain['tableId']} → Attach {aid} → SpEffect {sorted(refs or required_effects)}；名称、Info、图标齐全")
        if "text" not in a.skip:
            def names(reg, inventory, lookup):
                ids = {c["attachEffectId"] for c in inventory.get(wid, []) if c["fixed"] and not c["isCursed"]}
                weapon = reg.get("EquipParamWeapon", wid)
                if weapon and pk.is_id(weapon["cells"].get("attachEffectId")):
                    ids.add(weapon["cells"]["attachEffectId"])
                return {lookup.get(r["cells"].get("attachTextId"), {}).get("AttachEffectName")
                        for aid in ids if (r := reg.get("AttachEffectParam", aid))} - {None}
            old_names = names(base, before, base_text)
            current_names = names(cand, chains, texts)
            preserved = set(req.get("preserveNames", [])) | {n for n in old_names if "庇佑" in n}
            for name in preserved - current_names:
                # A new, private direct blessing may extend the old grants. Keep
                # checking the original PARAM and both original FMGs, even though
                # the old id is no longer reachable from the candidate weapon.
                old_id = (base.get("EquipParamWeapon", wid) or {}).get("cells", {}).get("attachEffectId")
                new_id = (cand.get("EquipParamWeapon", wid) or {}).get("cells", {}).get("attachEffectId")
                if (name not in req.get("preserveNames", []) and pk.is_id(old_id) and pk.is_id(new_id)
                        and new_id != old_id and not any(c["fixed"] and c["attachEffectId"] == old_id
                                                       for c in before.get(wid, []))):
                    base.fetch({"AttachEffectParam": {new_id}})
                    cand.fetch({"AttachEffectParam": {old_id}})
                    old_row = base.get("AttachEffectParam", old_id)
                    kept = cand.get("AttachEffectParam", old_id)
                    private = cand.get("AttachEffectParam", new_id)
                    if (old_row and kept and private and not base.get("AttachEffectParam", new_id)
                            and old_row["cells"] == kept["cells"]):
                        original, replacement = old_row["cells"], private["cells"]
                        tid, new_tid = original.get("attachTextId"), replacement.get("attachTextId")
                        old_copy = base_text.get(tid, {})
                        new_copy = texts.get(new_tid, {})
                        grants_before = {f: original[f] for f in spec["effectFields"] if pk.is_id(original.get(f))}
                        extra = {replacement[f] for f in spec["effectFields"]
                                 if f not in grants_before and pk.is_id(replacement.get(f))}
                        cand.fetch({"SpEffectParam": extra | set(grants_before.values())})
                        if (tid != new_tid and pk.is_id(new_tid) and not base_text.get(new_tid)
                                and old_copy.get("AttachEffectName") == name and old_copy.get("AttachEffectInfo")
                                and pk.text_lookup(msg_dir, "AttachEffectParam", [tid]).get(tid) == old_copy
                                and "庇佑" in (new_copy.get("AttachEffectName") or "") and new_copy.get("AttachEffectInfo")
                                and pk.is_id(replacement.get(spec["iconField"])) and grants_before and extra
                                and all(replacement.get(f) == v for f, v in grants_before.items())
                                and all(cand.get("SpEffectParam", i) for i in extra | set(grants_before.values()))):
                            rep.add("PASS", "intrinsic-name", f"EquipParamWeapon:{wid}",
                                    f"私有庇佑 {new_id} 保留原有效果。原行 {old_id}、名称与说明 {tid} 均未改动")
                            continue
                rep.add("FAIL", "intrinsic-name", f"EquipParamWeapon:{wid}", f"已有原生庇佑／明确保留名称缺失或改名：{name}")
        for aid in required_aids - complete[wid]:
            rep.add("FAIL", "intrinsic-required", f"EquipParamWeapon:{wid}", f"要求的固有词条 {aid} 没有完整的确定生成链；随机池不计作固有能力")
        for rid in required_effects - reachable_effects[wid]:
            rep.add("FAIL", "intrinsic-required", f"EquipParamWeapon:{wid}", f"要求的 SpEffect {rid} 未接入已验证的固有词条施加路线")
        carriers = {(c["carrierId"], c["occurrence"]) for c in chains.get(wid, []) if not c["isCursed"]}
        for cid, occ in carriers:
            if req.get("requiredCarrierIds") is not None and cid not in req["requiredCarrierIds"]:
                continue
            missing = required_aids - carrier_complete[(wid, cid, occ)]
            if missing:
                rep.add("FAIL", "intrinsic-carrier-coverage", f"EquipParamCustomWeapon:{cid}[{occ}]", f"该非诅咒载体缺完整固有链 {sorted(missing)}")
        if effects and any(e.get("requiresIntrinsic") for e in effects) and not complete[wid]:
            rep.add("FAIL", "intrinsic-required", f"EquipParamWeapon:{wid}", "同步新增简单/特殊效果，但没有完整的 CustomWeapon 固有词条链")
        if effects and any(e.get("requiresIntrinsic") for e in effects) and not required_aids:
            rep.add("FAIL", "intrinsic-coverage", f"EquipParamWeapon:{wid}", "须在 decisions 中填 requiredAttachEffectIds，将新增效果绑定到具体词条；现有无关词条不能证明同步完成")
