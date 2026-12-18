"""NR adaptation of weapon body fields.

Three mechanical gates that past ports kept missing (dueling-shields2 ):
  nr-system   fields every native NR weapon holds at one value (requirements, ER upgrade/ash/discard
              system, PvP rates ...) must keep that value; derived from the installed NR, not hardcoded.
  scaling     correct* must be NR-scale, never the ERR numbers copied verbatim. Expected value = the NR
              template of the class (median of native base weapons of that wepType with the same scaled
              stats: every NR bow is Str 8 / Dex 76 whatever ER had); without such a template, donor total x
              source ratio (accepted greathammer method). Arcane is free budget (rule 3A, NR
              heroes barely grow it): the weapon keeps its arcane and half of it is added on top to the other
              scaled stats by their ratio, integers like native rows (Horn Bow shape 7/65/Arc 38 -> 9/82/Arc 38).
  scaling-template  WARN when a template exists and the candidate is more than 15 % off it (ERR DLC ranged
              Ansbach got Dex 42 / Arc 27 by ratio where NR bows are 8 / 76).
  scaling-integer  correct* must be whole numbers: all 2317 vanilla NR weapon rows are (checked ), while
              earlier ports kept PortKit's own 2-decimal suggestion (588 existing rows such as 17.985 / 68.015).
  scaling-live-stats  the source ratio counts only stats that scale one of the source weapon's damage
              types (source AttackElementCorrectParam). ERR keeps dead correctMagic/Faith on physical
              bows; ERR DLC ranged gave them 3/4 of the NR budget and dropped the live luck.
  category    a wepType NR does not have needs its own sortGroupId; private arts need a real icon.
  rarity-material  materialSetId must be the one native NR uses for that rarity (smithing-table stone tier).
  art-carrier-table / art-carrier-fixed  drop carriers (CustomWeapon) must name an existing SwordArtsTable and keep
              the weapon's own one-art table's skill (check_art_carriers, runs on explicit weapon roots).
Overrides: the --cost-overrides JSON also accepts these fields ({"EquipParamWeapon:1":{"correctStrength":40}}).
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import statistics
import subprocess
from collections import Counter
from pathlib import Path

P = "EquipParamWeapon"


def hud_spell_issues(cells: dict, magic_exists) -> list[dict]:
    """NR's switch HUD selects Magic for every nonnegative slot, including 0.

    Unlike general PARAM references, zero is not an empty sentinel here:
    native 9545 EXE 8BAB40 -> EA7730 and 7CCBA1/7CD257 select the Magic
    branch before looking up the arts. Keep real caster spells unchanged.
    """
    return [{"field": f, "value": cells[f]} for f in ("equippedSpell_R1", "equippedSpell_R2")
            if isinstance(cells.get(f), int) and cells[f] >= 0 and not magic_exists(cells[f])]


def check_hud_spells(pk, rep, cand, objects) -> None:
    weapons = [i for p, i in objects if p == P]
    cand.fetch({P: set(weapons)})
    values = {r["cells"][f] for wid in weapons if (r := cand.get(P, wid))
              for f in ("equippedSpell_R1", "equippedSpell_R2")
              if isinstance(r["cells"].get(f), int) and r["cells"][f] >= 0}
    if values:
        cand.fetch({"Magic": values})
    for wid in weapons:
        row = cand.get(P, wid)
        if row is None:
            continue
        for issue in hud_spell_issues(row["cells"], lambda value: cand.get("Magic", value) is not None):
            rep.add("FAIL", "hud-spell", f"{P}:{wid}.{issue['field']}",
                    f"切换栏优先读取 Magic:{issue['value']}，但该法术不存在；空槽应为 -1，否则名称和图标走错误入口",
                    value=issue["value"], expected=-1)


def art_carrier_issues(weapon_cells: dict, carriers: dict, tables: dict) -> list[tuple[str, str, int, str]]:
    """Drops take their skill from EquipParamCustomWeapon.swordArtsTableId, not from the weapon row.

    carriers: CustomWeapon id -> swordArtsTableId; tables: SwordArtsTableParam id -> set of arts.
    A carrier must name an existing table (Dragon-Hunter's / Rakshasa's Great Katana 2.6.6 pointed at 5000 / 5450,
    which were never created), and a weapon whose own row pins a one-art table must not drop through a table
    without that art (ERR DLC ranged Repeating Crossbow kept the donor crossbow kick table 430000000).
    """
    out = []
    own = tables.get(weapon_cells.get("swordArtsTableId"), set())
    fixed = next(iter(own)) if len(own) == 1 else None
    live = {cid: tid for cid, tid in carriers.items() if isinstance(tid, int) and tid > 0}
    # Only when no carrier at all can give the pinned art: affinity pools legitimately leave out the
    # signature of a weapon that still drops with it elsewhere (2.6.6 greatsword rows pin 106, pools vary).
    if fixed is not None and any(fixed in tables.get(tid, ()) for tid in live.values()):
        fixed = None
    for cid, tid in sorted(live.items()):
        if tid not in tables:
            out.append(("FAIL", "art-carrier-table", cid, f"掉落载体指向不存在的战技表 {tid}；原生专属武器用表号＝战技号的单项表（如月隐 1018）"))
        elif fixed is not None and fixed not in tables[tid]:
            out.append(("FAIL", "art-carrier-fixed", cid,
                        f"武器本体固定为战技 {fixed}（表 {weapon_cells.get('swordArtsTableId')}），掉落载体却走表 {tid}（{sorted(tables[tid])[:6]}），"
                        "捡到的武器拿不到自己的战技"))
    return out


def check_art_carriers(pk, rep, cand, objects) -> None:
    weapons = [i for p, i in objects if p == P]
    cand.fetch({P: set(weapons)})
    carriers = {}
    for r in cand.column("EquipParamCustomWeapon", ["targetWeaponId", "swordArtsTableId"]):
        if r["cells"]["targetWeaponId"] in weapons:
            carriers.setdefault(r["cells"]["targetWeaponId"], {})[r["id"]] = r["cells"]["swordArtsTableId"]
    if not carriers:
        return
    tables = {}
    for r in cand.column("SwordArtsTableParam", ["swordArtsId"]):
        tables.setdefault(r["id"], set())
        if r["cells"]["swordArtsId"] >= 0:
            tables[r["id"]].add(r["cells"]["swordArtsId"])
    for wid in weapons:
        row = cand.get(P, wid)
        if row is None:
            continue
        for level, check, cid, msg in art_carrier_issues(row["cells"], carriers.get(wid, {}), tables):
            rep.add(level, check, f"EquipParamCustomWeapon:{cid}.swordArtsTableId", msg)


def native_regulation(pk):
    src = pk.load_json(pk.PROJECT / "tools/ERR-Port-Catalog/comparison-sources.json")
    return pk.Regulation("nr", str(pk.proj(src["nativeRoot"]) / "regulation.bin"))


def native_profile(pk, fields: list[str]) -> dict:
    """Uniform fields and per-wepType scaling/sortGroup of installed NR weapons (cached by file identity)."""
    rules = pk.RULES["weaponNr"]
    native = native_regulation(pk)
    st = os.stat(native.path)
    ident = f"{native.path}|{st.st_size}|{int(st.st_mtime)}"
    cache = pk.TOOL / "schema" / "nr-weapon-profile.json"
    if cache.exists():
        data = pk.load_json(cache)
        if data.get("identity") == ident and "materialByRarity" in data and "scalingTemplates" in data:
            if set(fields) <= set(data["fields"]) | set(data.get("absent", [])):
                return data
            fields = sorted(set(fields) | set(data["fields"]) | set(data.get("absent", [])))
    asked = set(fields)
    rows = native.column(P, fields)
    present = {f for r in rows for f, v in r["cells"].items() if v is not None}
    fields = [f for f in fields if f in present]  # ER-only names never become NR invariants
    refs = set(pk.load_schema("nr").get(native.param_type(P), {}).get("fields", {}))
    skip = re.compile(rules["ignoreFields"], re.I)
    uniform = {}
    for f in fields:
        if f in refs or skip.search(f):
            continue
        value, n = Counter(json.dumps(r["cells"].get(f)) for r in rows).most_common(1)[0]
        if n == len(rows):
            uniform[f] = json.loads(value)
    by_type: dict[int, dict] = {}
    for r in rows:
        c = r["cells"]
        t = by_type.setdefault(c.get("wepType"), {"totals": [], "sortGroups": set()})
        t["totals"].append(sum(c.get(f, 0) or 0 for f in rules["scalingFields"]))
        t["sortGroups"].add(c.get("sortGroupId"))
    types = {str(k): {"medianTotal": statistics.median(v["totals"]), "maxTotal": max(v["totals"]),
                      "sortGroups": sorted(x for x in v["sortGroups"] if x is not None)} for k, v in by_type.items()}
    # Scaling templates: native base weapons (id x0000, below the 50xx-53xx ammo and unnamed 99xx rows such as
    # 99040000 Str 10 / Dex 35 / Arc 14, which dragged the Serpent Bow shape off) grouped by which stats they scale.
    shapes: dict[tuple, list] = {}
    for r in rows:
        c = r["cells"]
        if r["id"] % 10000 == 0 and r["id"] < 50000000:
            shapes.setdefault((str(c.get("wepType")), shape_key(f for f in rules["scalingFields"] if (c.get(f) or 0) > 0)),
                              []).append(c)
    templates: dict[str, dict] = {}
    for (t, k), cs in shapes.items():
        if k:
            templates.setdefault(t, {})[k] = {f: statistics.median(c.get(f) or 0 for c in cs) for f in rules["scalingFields"]}
    # Smithing-table cost row = materialSetId + next level; native keeps one set per upgradeable rarity.
    sets: dict[str, set] = {}
    for r in rows:
        m = r["cells"].get("materialSetId")
        if isinstance(m, int) and m >= 0:
            sets.setdefault(str(r["cells"].get("rarity")), set()).add(m)
    data = {"identity": ident, "rows": len(rows), "fields": fields, "absent": sorted(asked - present), "uniform": uniform, "wepTypes": types,
            "maxTotal": max(v["maxTotal"] for v in types.values()),
            "materialByRarity": {k: next(iter(v)) for k, v in sets.items() if len(v) == 1}, "scalingTemplates": templates}
    pk.write_json(cache, data)
    return data


DAMAGE = {"attackBasePhysics": "Physics", "attackBaseMagic": "Magic", "attackBaseFire": "Fire",
          "attackBaseThunder": "Thunder", "attackBaseDark": "Dark"}
STAT = {"correctStrength": "Strength", "correctAgility": "Dexterity", "correctMagic": "Magic",
        "correctFaith": "Faith", "correctLuck": "Luck"}


def live_stats(src, src_cells: dict, fields: list[str]) -> set | None:
    """Scaling fields that scale some damage type the source weapon has; None when the source has no table."""
    aec_id = src_cells.get("attackElementCorrectId")
    if not isinstance(aec_id, int) or aec_id < 0:
        return None
    src.fetch({"AttackElementCorrectParam": {aec_id}})
    row = src.get("AttackElementCorrectParam", aec_id)
    if row is None:
        return None
    aec = row["cells"]
    return {f for f in fields if f in STAT for d, n in DAMAGE.items()
            if (src_cells.get(d) or 0) > 0 and aec.get(f"is{STAT[f]}Correct_by{n}")}


FREE_STAT, FREE_SHARE = "correctLuck", 0.5  # NR heroes barely grow arcane: half of it is handed to the other stats


def free_budget(cells: dict) -> dict:
    """Arcane does not use template budget: keep it and add FREE_SHARE of it to the other scaled stats by ratio."""
    luck = cells.get(FREE_STAT) or 0
    others = {f: v for f, v in cells.items() if f != FREE_STAT and (v or 0) > 0}
    if luck <= 0 or not others:
        return cells
    total = sum(others.values())
    return {f: round(v + FREE_SHARE * luck * others[f] / total) if f in others else v for f, v in cells.items()}


def shape_key(stats) -> str:
    return ",".join(sorted(stats))


def scaled(donor_cells: dict, src_cells: dict, fields: list[str]) -> dict | None:
    total = sum(donor_cells.get(f, 0) or 0 for f in fields)
    weights = {f: src_cells.get(f, 0) or 0 for f in fields}
    s = sum(weights.values())
    if s <= 0:
        return None
    return {f: round(total * w / s) for f, w in weights.items()}  # integers: every vanilla NR correct* value is one


ABSORP = "WepAbsorpPosParam"


def absorp_bind_issue(pk, cand, src, key: str, cells: dict, src_cells: dict):
    """Skeleton-bound (skinned) source models need a skeleton-bound attach row.

    ERR gloves use WepAbsorpPosParam 55 (isSkeletonBind=1); the NR fist
    donor's rigid row 42 was copied instead and the gloves float off the hand.
    """
    ca, sa = cells.get("absorpParamId"), src_cells.get("absorpParamId")
    if not isinstance(ca, int) or not isinstance(sa, int) or ca < 0 or sa < 0:
        return None
    cand.fetch({ABSORP: {ca}})
    src.fetch({ABSORP: {sa}})
    crow, srow = cand.get(ABSORP, ca), src.get(ABSORP, sa)
    if crow is None:
        return ("FAIL", "absorp-row", f"{key}.absorpParamId", f"候选没有 {ABSORP}:{ca}")
    if srow is None:
        return None
    cb, sb = bool(crow["cells"].get("isSkeletonBind")), bool(srow["cells"].get("isSkeletonBind"))
    if cb == sb:
        return None
    if sb:
        return ("FAIL", "absorp-skeleton", f"{key}.absorpParamId",
                f"源吸附行 {ABSORP}:{sa} 是骨架绑定（isSkeletonBind=1，模型蒙皮在角色骨架上），候选 {ca} 是刚性挂点；"
                f"模型会离开手的位置。移植源吸附语义（NR 原生没有时按新行预留；先例兽爪 62），不要沿用 NR donor 的吸附行")
    return ("FAIL", "absorp-skeleton", f"{key}.absorpParamId",
            f"源吸附行 {ABSORP}:{sa} 是刚性挂点，候选 {ca} 却是骨架绑定（isSkeletonBind=1）")


def expected_scaling(prof: dict, sf: list[str], src, src_cells: dict, donor_cells: dict | None, wep_type):
    """(live stats, expected scaling, template) — the NR same-shape template when one exists (arcane as free
    budget), else donor total split by the source's live ratios. Shared by the scaling gate and weaponport."""
    live = live_stats(src, src_cells, sf)
    weights = {f: (src_cells.get(f) if f in live else 0) for f in sf} if live else src_cells
    expect = scaled(donor_cells, weights, sf) if donor_cells else None
    template = prof.get("scalingTemplates", {}).get(str(wep_type), {}).get(shape_key(live)) if live else None
    if template and donor_cells and any(donor_cells.get(f) for f in sf):
        expect = template = free_budget(template)
    return live, expect, template


def art_category_issues(cand_cells: dict, src_cells: dict | None, ext: dict) -> list[tuple[str, str]]:
    """NR SwordArtsParam.swordArtsType holds ER's swordArtsTypeNew (101->1, 205->55, 1191->191).

    ER rows keep swordArtsType=0, so a same-name field copy yields 0 and the HKS
    c_SwordArtsID branch never fires (5310/5320, source 332/333).
    """
    actual = cand_cells.get("swordArtsType")
    expected = (src_cells or {}).get("swordArtsTypeNew")
    if actual is None:
        return []
    if actual == 0:
        if expected:
            return [("FAIL", f"swordArtsType=0；NR 的 swordArtsType 对应 ER 的 swordArtsTypeNew（源为 {expected}），"
                             f"按字段同名照搬 ER swordArtsType 才会得到 0；HKS 的 c_SwordArtsID 读到 0，专属战技分支进不去")]
        return [("FAIL", "新增／改变的战技 swordArtsType=0；NR 类别 0 只用于占位行，HKS 无法据此派发")]
    if expected and actual != expected:
        if ext.get(("swordArtsType", expected)) == actual:
            return [("INFO", f"源类别 {expected} 按 idmap external.swordArtsType 改为 {actual}")]
        return [("WARN", f"源 swordArtsTypeNew={expected}，候选 swordArtsType={actual}；有意改号时在 idmap "
                         f"external.swordArtsType 写 {expected}→{actual}，并确认 HKS/Behavior 消费的是 {actual}")]
    return []


def check(a, pk, rep, cand, base, src, rev, objects, donors: dict, overrides: dict) -> None:
    rules = pk.RULES["weaponNr"]
    sf = rules["scalingFields"]
    weapons = [i for p, i in objects if p == P]
    if not weapons:
        return
    cand.fetch({P: set(weapons)})
    base.fetch({P: set(weapons)})
    first = next((cand.get(P, w) for w in weapons if cand.get(P, w)), None)
    if first is None:
        return
    prof = native_profile(pk, list(first["cells"]))
    warn_only = re.compile(rules["uniformWarnOnly"], re.I)
    arts = {}
    for wid in weapons:
        row = cand.get(P, wid)
        if row is None:
            continue
        c, key = row["cells"], f"{P}:{wid}"
        ov = overrides.get(key, {})
        b = base.get(P, wid)
        unchanged = b is not None and all(b["cells"].get(f) == c.get(f) for f in c)
        if unchanged:
            continue
        # nr-system
        bad = []
        for f, v in prof["uniform"].items():
            if f in c and c[f] != v and ov.get(f) != c[f]:
                bad.append(f)
        for level, group in (("FAIL", [f for f in bad if not warn_only.search(f)]), ("WARN", [f for f in bad if warn_only.search(f)])):
            if group:
                rep.add(level, "nr-system", key,
                        f"NR 原生 {prof['rows']} 把武器统一取值的字段未 NR 化：" + "，".join(f"{f}={c[f]}→{prof['uniform'][f]}" for f in group)
                        + "（确属设计写入 --cost-overrides）", expected={f: prof["uniform"][f] for f in group})
        # rarity-material:  purple ports kept common/uncommon sets, so the merchant
        # smithing table took ordinary smithing stones for the legendary step. -1 on blue/purple
        # ports (Coilheart, Milady, ...) did the same; native leaves -1 only on white throwables and gold.
        want, m = prof.get("materialByRarity", {}).get(str(c.get("rarity"))), c.get("materialSetId")
        if (want is not None and isinstance(m, int) and (m >= 0 or c.get("rarity") in (1, 2)) and m != want
                and ov.get("materialSetId") != m):
            rep.add("FAIL", "rarity-material", f"{key}.materialSetId",
                    f"稀有度 {c.get('rarity')} 的 NR 原生武器强化材料组都是 {want}，这里是 {m}；"
                    "锻造台会按错的档位收锻造石（紫武器能用普通锻造石升成金色）", expected=want)
        # scaling
        s_row = None
        if src is not None:
            sid = rev.get((P, wid), wid)
            src.fetch({P: {sid}})
            s_row = src.get(P, sid)
        total = sum(c.get(f, 0) or 0 for f in sf)
        paid = total - FREE_SHARE * (c.get(FREE_STAT) or 0)  # the arcane bonus is free budget, not over the cap
        wt = prof["wepTypes"].get(str(c.get("wepType")))
        donor_key = donors.get(key)
        donor_cells = None
        if donor_key:
            dp, di = pk.parse_root(donor_key)
            base.fetch({dp: {di}})
            donor_cells = (base.get(dp, di) or {}).get("cells")
        elif b is not None:
            donor_cells = b["cells"]  # synchronizing a weapon NR already has: its own NR row is the scale
        # scaling untouched (e.g. only an affix added to a native weapon): no scaling expectation to judge
        untouched = b is not None and all(b["cells"].get(f) == c.get(f) for f in sf)
        live, expect, template = (None, None, None) if s_row is None or untouched else \
            expected_scaling(prof, sf, src, s_row["cells"], donor_cells, c.get("wepType"))
        if any(f in ov for f in sf):
            pass
        elif s_row is not None and total > 0 and all(c.get(f) == s_row["cells"].get(f) for f in sf) \
                and not (b is not None and all(b["cells"].get(f) == c.get(f) for f in sf)):
            hint = f"按 NR 同类模板（或 donor 总和×源比例）应为 {expect}" if expect else "用 --donor 指定 NR 同类同品质 donor 后给出建议值"
            rep.add("FAIL", "scaling", key, f"补正照搬 ERR 原值 {[c.get(f) for f in sf]}；{hint}", expected=expect)
        elif paid > prof["maxTotal"]:
            rep.add("FAIL", "scaling", key, f"补正总和 {total} 超过 NR 原生上限 {prof['maxTotal']}，不是 NR 量级")
        elif wt and paid > wt["maxTotal"] * 1.15:
            rep.add("WARN", "scaling", key, f"补正总和 {total} 高于同类 NR 原生最大 {wt['maxTotal']}")
        frac = [f for f in sf if isinstance(c.get(f), float) and not c[f].is_integer()]
        if frac and not any(f in ov for f in sf):
            rep.add("FAIL", "scaling-integer", key, f"补正有小数 {[c.get(f) for f in sf]}；NR 原版补正全是整数，四舍五入到整数",
                    fields=frac)
        if template and expect is template and not any(f in ov for f in sf) and (
                any(abs((c.get(f) or 0) - template[f]) > max(3, 0.15 * template[f]) for f in sf)):
            rep.add("WARN", "scaling-template", key,
                    f"补正 {[c.get(f) for f in sf]} 偏离 NR 同类同形模板 {[template[f] for f in sf]}（NR 不按源比例换算补正）",
                    expected=template)
        if live and not any(f in ov for f in sf):
            dead = [f for f in sf if (c.get(f) or 0) > 0 and f not in live]
            # a donor without scaling (NR ballistae / crossbows) expects 0 everywhere: nothing is lost
            lost = [f for f in sf if f in live and (expect or {}).get(f, 0) > 0 and not (c.get(f) or 0) > 0]
            if dead or lost:
                rep.add("FAIL", "scaling-live-stats", key,
                        f"补正分到了源武器不生效的属性 {dead}，或丢了源武器生效的属性 {lost}；"
                        f"只按源 AttackElementCorrectParam 里真正影响伤害的属性分配，应为 {expect}",
                        expected=expect, dead=dead, lost=lost)
        # absorp-skeleton
        if s_row is not None and "absorp-skeleton" not in getattr(a, "skip", ()):
            issue = absorp_bind_issue(pk, cand, src, key, c, s_row["cells"])
            if issue:
                rep.add(*issue)
        # category
        if wt is None:
            native_groups = {g for t in prof["wepTypes"].values() for g in t["sortGroups"]}
            if c.get("sortGroupId") in native_groups:
                rep.add("FAIL", "category", f"{key}.sortGroupId", f"wepType {c.get('wepType')} 是 NR 没有的新类别，sortGroupId {c.get('sortGroupId')} 却沿用原生分组；新类别需要独立 sortGroupId 和类别文本")
        if pk.is_id(c.get("swordArtsParamId")):
            arts[c["swordArtsParamId"]] = key
    if arts:
        cand.fetch({"SwordArtsParam": set(arts)})
        base.fetch({"SwordArtsParam": set(arts)})
        ext = pk.load_idmap(a.idmap)[1] if getattr(a, "idmap", None) else {}
        skip = getattr(a, "skip", ())
        changed_arts = []
        for aid, owner in arts.items():
            r = cand.get("SwordArtsParam", aid)
            if r is None or r == base.get("SwordArtsParam", aid):
                continue
            changed_arts.append(aid)
            if not pk.is_id(r["cells"].get("iconId")) or r["cells"].get("iconId") == 0:
                rep.add("FAIL", "art-icon", f"SwordArtsParam:{aid}", f"{owner} 的私有战技没有图标；NR 有同名战技时用它的原生图标")
            if "art-category" in skip:
                continue
            s_art = None
            if src is not None:
                sid = rev.get(("SwordArtsParam", aid), aid)
                src.fetch({"SwordArtsParam": {sid}})
                s_art = (src.get("SwordArtsParam", sid) or {}).get("cells")
            for level, message in art_category_issues(r["cells"], s_art, ext):
                rep.add(level, "art-category", f"SwordArtsParam:{aid}.swordArtsType", f"{owner}：{message}")
        if changed_arts and "text" not in skip and "copy-style" not in skip:
            import copy_style
            msg_dir = Path(a.msg_dir) if getattr(a, "msg_dir", None) else Path(a.candidate).parent / "msg" / "zhocn"
            base_msg = Path(base.path).parent / "msg" / "zhocn"
            if msg_dir.exists():
                now = pk.parameter_text_lookup(cand, msg_dir, "SwordArtsParam", changed_arts)
                before = pk.parameter_text_lookup(base, base_msg, "SwordArtsParam", changed_arts) if base_msg.exists() else {}
                for aid in changed_arts:
                    copy_style.lint_changed(rep, "copy-style", f"SwordArtsParam:{aid}", now.get(aid), before.get(aid),
                                            {"ArtsCaption": copy_style.arts_caption, "ArtsInfo": copy_style.arts_info})


BEHAVIOR_FIELDS = ["variationId", "behaviorJudgeId", "refType", "refId"]
BINDER_TOOL = "tools/BinderMergeTool/bin/Release/net8.0/BinderMergeTool.exe"
TAE_TOOL = "tools/EldenNR-TaeEventDumpTool/bin/Release/net8.0/EldenNR-TaeEventDumpTool.exe"
TAE_TEMPLATE = "tools/WitchyBND-3.0.1.0/Assets/Templates/TAE.Template.NR.xml"


def tae_member_name(category: int, members: dict) -> str:
    """Resolve zero-padded private TAE names by the binder's category identity."""
    matches = [name for name, member in members.items()
               if name.endswith('.tae') and member.get('ID') == 5000000 + category]
    if len(matches) > 1:
        raise ValueError(f'Ambiguous TAE category {category}: {matches}')
    if matches:
        return matches[0]
    return f'a{category:02d}.tae'


def tae_attack_judges(pk, anibnd: Path, category: int, work: Path, _animations=False) -> dict[int, set[int]] | None:
    """Per animation, Judge IDs of weapon attacks in a{category}.tae: Type 1 (any Source; AttackType 62/64 are dummy/parry) and
    Type 307 InvokePCBehavior (shield swings; not type 4 jump landings, which are class-wide 500/504/550). None if absent."""
    name = f"a{category:02d}.tae"  # a00/a02; a28 and a725 keep their width
    if 0 <= category < 100:
        # Accepted private categories also use a091/a092; the literal a91
        # absence cache must not hide a differently padded member with its ID.
        import port_gates
        name = tae_member_name(category, port_gates.memberlist(anibnd, work))
    work.mkdir(parents=True, exist_ok=True)
    sha = hashlib.sha256(anibnd.read_bytes()).hexdigest()[:16]
    cache = work / f"{sha}-{name}.{'animations' if _animations else 'judges2'}.json"
    if cache.exists():
        data = pk.load_json(cache)
        return None if data is None else {int(k): v if _animations else set(v) for k, v in data.items()}
    extract_report = work / f"{sha}-{name}-extract.json"
    if extract_report.exists():
        extract_report.unlink()  # a failed extractor must not reuse an old absence report
    extracted = subprocess.run([str(pk.PROJECT / BINDER_TOOL), "extractmembers", str(anibnd), str(work / sha),
                                str(extract_report), name], check=False, capture_output=True)
    if extracted.returncode == 4 and extract_report.is_file():
        evidence = pk.load_json(extract_report)
        binder = evidence.get("Binder", {})
        # Exit 4 also means ambiguous payloads: only a hash-bound, exact
        # missing-member report permits the documented None/diagnostic path.
        absent = (evidence.get("Schema") == "EldenNR.BinderMergeTool.ExtractMembers.v2"
                  and evidence.get("IdentityMode") == "shortname"
                  and Path(binder.get("Path", "")).resolve() == anibnd.resolve()
                  and str(binder.get("Sha256", "")).lower() == hashlib.sha256(anibnd.read_bytes()).hexdigest()
                  and evidence.get("Requested") == [name]
                  and evidence.get("Missing") == [name]
                  and evidence.get("Ambiguous") == []
                  and evidence.get("Extracted") == [])
        if absent:
            pk.write_json(cache, None)
            return None
    extracted.check_returncode()
    tae = work / sha / name
    judges = None
    if tae.exists():
        dump = work / f"{sha}-{name}.json"
        subprocess.run([str(pk.PROJECT / TAE_TOOL), "tae", str(tae), str(pk.PROJECT / TAE_TEMPLATE), str(dump)],
                       check=True, capture_output=True)
        judges = {str(an["ID"]): an if _animations else sorted({int(e["Parameters"]["BehaviorJudgeID"]) for e in an["Events"]
                                         if e["Type"] == 1 and e["Parameters"].get("AttackType") not in (62, 64)
                                         or e["Type"] == 307 and e["Parameters"].get("PCBehaviorType") != 4})
                  for an in pk.load_json(dump)["Tae"]["Animations"]}
    pk.write_json(cache, judges)
    return None if judges is None else {int(k): v if _animations else set(v) for k, v in judges.items()}


def tae_animations(pk, anibnd: Path, category: int, work: Path) -> dict | None:
    """Full typed TAE animations, sharing extraction and exact missing-member evidence."""
    return tae_attack_judges(pk, anibnd, category, work, _animations=True)


def check_behavior_parity(pk, rep, cand, base, src, rev, objects, overrides: dict, work: Path) -> None:
    """behavior-parity: a weapon moved to a new/changed behaviorVariationId keeps the source TAE, whose attack
    events still name the source Judge IDs. Every Judge its TAE fires and the source variation defines must exist
    in the target variation with a live AtkParam, otherwise that swing deals no damage (curved swords :
    variation 12532 missed 14 of 716's Judges incl. Falx jump attacks 351/356).
    Intentional drops: overrides {"EquipParamWeapon:N": {"droppedJudges": [..]}}.
    Same-ID native sync checks changed effective stages/references only; an
    unchanged variation number must not hide a newly introduced Judge hole.
    """
    weapons = [i for p, i in objects if p == P]
    if src is None or not weapons:
        return
    cand.fetch({P: set(weapons)})
    base.fetch({P: set(weapons)})
    src.fetch({P: {rev.get((P, w), w) for w in weapons}})
    todo = []
    for wid in weapons:
        c, b, s = cand.get(P, wid), base.get(P, wid), src.get(P, rev.get((P, wid), wid))
        if c is None or s is None:
            continue
        vt, vs = c["cells"].get("behaviorVariationId"), s["cells"].get("behaviorVariationId")
        if not pk.is_id(vt) or not pk.is_id(vs):
            continue
        # A migrated private variation must be audited even when inherited from
        # the base: source-default Judge holes were previously skipped here.
        inherited = vt == vs and b is not None and b["cells"].get("behaviorVariationId") == vt
        todo.append((wid, vt, vs, c["cells"].get("spAtkcategory"), c["cells"].get("wepmotionCategory"), inherited))
    if not todo:
        return
    # a regulation-only candidate inherits the animations of its base, then of the current package
    roots = [Path(cand.path).parent, Path(base.path).parent, pk.default_target_overlay()]
    anibnd = next((r / "chr" / "c0000.anibnd.dcx" for r in roots if (r / "chr" / "c0000.anibnd.dcx").exists()), None)
    if anibnd is None:
        rep.add("WARN", "behavior-parity", "-", "候选、基底和当前包都没有 chr/c0000.anibnd.dcx，无法读取武器 TAE 攻击 Judge")
        return
    prior_anibnd = next((r / "chr" / "c0000.anibnd.dcx" for r in roots[1:]
                        if (r / "chr" / "c0000.anibnd.dcx").exists()), None)

    def judges(reg):
        out: dict[int, dict[int, dict]] = {}
        for r in reg.column("BehaviorParam_PC", BEHAVIOR_FIELDS):
            c = r["cells"]
            rid = r['id']
            if rid >= 100000000:
                v, j = divmod(rid - 100000000, 1000)
                out.setdefault(v, {})[j] = c
        return out

    src_j, cand_j = judges(src), judges(cand)
    base_j = judges(base) if any(x[-1] for x in todo) else {}
    atk = {c["refId"] for v in cand_j.values() for c in v.values()
           if c.get("refType") == 0 and pk.is_id(c.get("refId"))}
    cand.fetch({"AtkParam_Pc": atk})
    for wid, vt, vs, sp, motion, inherited in todo:
        key = f"{P}:{wid}"
        # spAtkcategory TAE (unique moveset) overrides same-ID animations of the wepmotionCategory base TAE
        anims: dict[int, set[int]] = {}
        for c_ in (motion, sp):
            got = tae_attack_judges(pk, anibnd, c_, work) if pk.is_id(c_) else None
            if got is None and pk.is_id(c_):
                rep.add("WARN", "behavior-parity", key, f"{anibnd.name} 没有 a{c_}.tae，该 TAE 的攻击 Judge 未检查")
            anims.update(got or {})
        if not anims:
            continue
        used = set().union(*anims.values())
        cat = "/".join(f"a{x}" for x in (sp, motion) if pk.is_id(x))
        dropped = set(overrides.get(key, {}).get("droppedJudges", []))
        def resolved(rows, chain):
            result = {}
            for v in reversed(list(dict.fromkeys(chain))): result.update(rows.get(v, {}))
            return result
        have = resolved(cand_j, [vt, vt // 100 * 100, 0])
        need = resolved(src_j, [vs, vs // 100 * 100])
        if inherited:
            old = base.get(P, wid)['cells']
            if old.get('spAtkcategory') == sp and old.get('wepmotionCategory') == motion:
                # Compare the effective overlay, not every member of the
                # binder. Private same-ID stages supersede motion stages.
                prior_anims = {}
                if prior_anibnd is not None:
                    for category in (motion, sp):
                        if pk.is_id(category):
                            prior_anims.update(tae_attack_judges(pk, prior_anibnd, category, work) or {})
                affected = set().union(*(value for aid, value in anims.items()
                                         if value != prior_anims.get(aid)))
                old_have = resolved(base_j, [vt, vt // 100 * 100, 0])
                base.fetch({'AtkParam_Pc': {row['refId'] for j, row in old_have.items() if j in used
                                           and row.get('refType') == 0 and pk.is_id(row.get('refId'))}})
                def ref(row):
                    return (row.get('refType'), row.get('refId')) if row else None
                for judge in used:
                    current, previous = have.get(judge), old_have.get(judge)
                    if ref(current) != ref(previous):
                        affected.add(judge)
                    elif current and current.get('refType') == 0 and pk.is_id(current.get('refId')):
                        aid = current['refId']
                        if (cand.get('AtkParam_Pc', aid) is None) != (base.get('AtkParam_Pc', aid) is None):
                            affected.add(judge)
                used &= affected
            # A changed motion/private selector exposes its whole new effective
            # moveset. Unchanged old/unselected stages never enter this branch.
        missing = sorted(j for j in used if j in need and j not in have and j not in dropped)
        if missing:
            rep.add("FAIL", "behavior-parity", key,
                    f"{cat} TAE 的直接攻击用到 Judge {missing}，源变体 {vs} 有对应行，目标变体 {vt} 没有 BehaviorParam_PC 行；"
                    "这些攻击段没有伤害。按 behavior_fallback_authority.py 记录补齐行为行与攻击行", expected={"variation": vt, "judges": missing})
        # A live row with a different reference kind is not a source melee
        # fallback. NR 700110/111 are projectiles, whereas the ERR curved
        # sword stages use direct blade hitboxes at those same Judge numbers.
        # Keep an explicit per-Judge adapter available for reviewed conversions.
        allowed_types = overrides.get(key, {}).get("behaviorRefTypes", {})
        wrong_type = sorted(j for j in used if j in need and j in have and j not in dropped
                            and have[j].get("refType") != allowed_types.get(str(j), allowed_types.get(j, need[j].get("refType"))))
        if wrong_type:
            rep.add("FAIL", "behavior-parity", key,
                    f"目标变体 {vt} 的 Judge {wrong_type} 引用类型与源行为不符；同号 NR 弹丸行不能代替 ERR 近战攻击判定",
                    expected={"variation": vt, "judges": wrong_type,
                              "refTypes": {j: need[j].get("refType") for j in wrong_type}})
        dead = sorted(j for j in used if j in have and have[j].get("refType") == 0 and pk.is_id(have[j].get("refId"))
                      and cand.get("AtkParam_Pc", have[j]["refId"]) is None)
        if dead:
            rep.add("FAIL", "behavior-parity", key, f"目标变体 {vt} 的 Judge {dead} 被 {cat} TAE 使用，但指向不存在的 AtkParam_Pc")


def check_attack_state_owners(pk, rep, cand, base, src, objects, work: Path, lifecycle_profile=None) -> None:
    """Require a target effect owner for source-defined conditional attack states.

    Native engine predicates without a source SpEffect owner are outside this
    gate. Changed conditional attacks also require an executable lifecycle.
    """
    weapons = [i for p, i in objects if p == P]
    if src is None or not weapons:
        return
    source_states = {r['cells'].get('stateInfo') for r in src.column('SpEffectParam', ['stateInfo'])}
    target_rows = cand.column('SpEffectParam', ['stateInfo'])
    target_states = {r['cells'].get('stateInfo') for r in target_rows}
    source_states = {s for s in source_states if isinstance(s, int) and s > 0}
    if not source_states:
        return
    roots = [Path(cand.path).parent, Path(base.path).parent, pk.default_target_overlay()]
    anibnd = next((r / 'chr/c0000.anibnd.dcx' for r in roots if (r / 'chr/c0000.anibnd.dcx').is_file()), None)
    if anibnd is None:
        rep.add('WARN', 'attack-state-owner', '-', '没有有效玩家 TAE，无法检查条件攻击的状态 Owner')
        return
    cand.fetch({P: set(weapons)})
    required_states = set()
    for wid in weapons:
        row = cand.get(P, wid)
        if row is None:
            continue
        animations = {}
        for cat in dict.fromkeys([row['cells'].get('wepmotionCategory'), row['cells'].get('spAtkcategory')]):
            if isinstance(cat, int) and cat >= 0:
                animations.update(tae_animations(pk, anibnd, cat, work) or {})
        missing = {}
        for aid, animation in animations.items():
            for event in animation['Events']:
                if event['Type'] not in (1, 2):
                    continue
                state = event['Parameters'].get('StateInfo', 0)
                if state in source_states:
                    required_states.add(state)
                if state in source_states and state not in target_states:
                    missing.setdefault(state, set()).add(aid)
        if missing:
            rep.add('FAIL', 'attack-state-owner', f'{P}:{wid}',
                    f'攻击事件要求源状态 {sorted(missing)}，目标 SpEffectParam 没有对应 stateInfo Owner；'
                    '伤害行存在仍不能使这些条件攻击执行，须补齐状态及真实触发／清理链',
                    expected={'states': {s: sorted(aids) for s, aids in sorted(missing.items())}})
    if not required_states or not required_states <= target_states:
        return
    # Existing native condition owners use the native engine lifecycle. A new
    # private state with only a cloned PARAM row cannot take this exemption.
    native_rows = native_regulation(pk).column('SpEffectParam', ['stateInfo'])
    native_pairs = {(r['id'], r['cells'].get('stateInfo')) for r in native_rows}
    # Owners already present unchanged in the frozen base were not introduced by this candidate; their
    # accepted lifecycle is reused like a native one (a new or edited owner row still needs a profile).
    base_rows = {r['id']: r['cells'].get('stateInfo') for r in base.column('SpEffectParam', ['stateInfo']) if 'id' in r}
    native_pairs |= {(r['id'], r['cells'].get('stateInfo')) for r in target_rows
                     if 'id' in r and base_rows.get(r['id'], object()) == r['cells'].get('stateInfo')}
    native_states = {s for s in required_states if all((r.get('id'), s) in native_pairs
                     for r in target_rows if r['cells'].get('stateInfo') == s)}
    if native_states:
        rep.add('INFO', 'attack-state-lifecycle', '-', f'复用 NR 原生条件 Owner：{sorted(native_states)}')
    required_states -= native_states
    if not required_states:
        return
    from port_gates import effective_file, digest
    hks_path = effective_file(roots, 'action/script/c0000.hks')
    base_hks = effective_file(roots[1:], 'action/script/c0000.hks')
    base_anibnd = effective_file(roots[1:], 'chr/c0000.anibnd.dcx')
    # Reuse unchanged input evidence, not only the presence of an effect row.
    base.fetch({P: set(weapons)})
    base_states = base.column('SpEffectParam', ['stateInfo'])
    unchanged = (not lifecycle_profile and hks_path and base_hks and digest(hks_path) == digest(base_hks)
                 and base_anibnd and digest(anibnd) == digest(base_anibnd)
                 and all(cand.get(P, w) == base.get(P, w) for w in weapons)
                 and all(r in base_states for r in target_rows
                         if r['cells'].get('stateInfo') in required_states))
    if unchanged:
        rep.add('INFO', 'attack-state-lifecycle', '-', 'UNCHANGED：条件动作、效果身份和脚本与基底相同')
        return
    try:
        import hks_runtime_gates as runtime
        owners = {}
        for state in required_states:
            rows = [r for r in target_rows if r['cells'].get('stateInfo') == state]
            if len(rows) != 1 or 'id' not in rows[0]:
                raise ValueError(f'状态 {state} 的目标 Owner 不唯一，须先明确实际施加身份')
            owners[state] = rows[0]['id']
        if lifecycle_profile:
            profile = pk.load_json(lifecycle_profile)
        elif required_states == {32069, 32070}:
            profile = runtime.avionette_profile(owners)
        else:
            raise ValueError('条件攻击缺少 --attack-state-profile：需要实际 producer 的施加、刷新、清除和不满足条件对照')
        if hks_path is None: raise ValueError('条件攻击缺少有效 HKS producer')
        result = runtime.check_lifecycle(hks_path.read_text(encoding='utf-8-sig'), owners, profile)
        result.update(source=str(hks_path), sourceSha256=digest(hks_path))
        output = work / 'attack-state-lifecycle.json'
        pk.write_json(output, result)
        rep.add('FAIL' if result['status'] != 'PASS' else 'INFO', 'attack-state-lifecycle', '-',
                f"{result['status']}：条件攻击 producer/lifecycle {result['caseCount']} 项，详见 {output}")
    except Exception as error:
        rep.add('FAIL', 'attack-state-lifecycle', '-', str(error))


def design_rows(pk, cells: dict, src_native: dict | None) -> list[str]:
    """Extra design-sheet rows for a weapon root (source cells)."""
    rules = pk.RULES["weaponNr"]
    sf = rules["scalingFields"]
    prof = native_profile(pk, list(cells))
    wt = prof["wepTypes"].get(str(cells.get("wepType")))
    vals = "/".join(str(cells.get(f, 0)) for f in sf)
    if src_native is not None:
        expect = scaled(src_native, cells, sf)
        plan = f"NR 已有此武器：保持其补正总和，按 ERR 比例分配 → {expect}"
    elif wt:
        plan = f"NR 同类 donor 补正总和（同类中位数 {wt['medianTotal']}）× ERR 比例；不得照搬 ERR"
    else:
        plan = "新类别：指定 NR 同品质 donor，donor 总和 × ERR 比例；不得照搬 ERR"
    rows = [f"| 补正（力/敏/智/信/感） | {vals} | {plan} | |"]
    off = [f"{f}={cells[f]}" for f, v in prof["uniform"].items() if f in cells and cells[f] != v]
    if off:
        rows.append(f"| ER 系统字段 | {', '.join(off[:8])}{' …' if len(off) > 8 else ''} | 改为 NR 原生统一值（要求属性 0 等） | |")
    if wt is None:
        rows.append(f"| 新类别 | wepType {cells.get('wepType')} NR 没有 | 独立 sortGroupId + 类别文本；对照兽爪类别案例 | |")
    rows.append("| 战技图标 | - | NR 有同名战技用其原生图标；私有战技不能为 0 | |")
    return rows


ATTACK = ["attackBasePhysics", "attackBaseMagic", "attackBaseFire", "attackBaseThunder", "attackBaseDark"]
CW = "EquipParamCustomWeapon"
# NR reads throwAtkRate as the 必需等级 shown on the weapon; every native weapon uses this value for its rarity.
NR_REQUIRED_LEVEL = {0: 1, 1: 3, 2: 7, 3: 10}
# Casting (enableMagic/Miracle, equippedSpell_*) is the source's: a melee catalyst casts where its melee donor does not
# (melee-catalyst ).
SOURCE_IDENTITY = re.compile(r"^(attackBase|correct|atk|is(Slash|Thrust|Normal|Blow)AttackType|spEffectBehaviorId|spEffectMsgId|residentSpEffect|wepmotion|spAtk|behaviorVariation|equipModel|trace|enchantSfx|spAttribute|weight|wepType|iconId|sortId|attachEffectId|swordArts|originEquipWep|wepAbsorpPos|materialSet|rarity|enableMagic|enableMiracle|enableVowMagic|equippedSpell)")
# Source fields beyond identity that legitimately differ from the donor: model/motion plumbing and the ER numbers the
# porting rule takes (poise damage, stamina rate, rally); reinforceTypeId follows the rarity tier (mixed donors).
# Guard values, guard motion and element-correct are NR's.
SOURCE_NUMBERS = re.compile(r"^(absorpParamId|postureControlId|isDualBlade|isSoulParamIdChange|defSeMaterial|defSfxMaterial|residentSfx|saWeaponDamage|staminaConsumptionRate|toughnessCorrectRate|wepRegainHp|fixPrice|sellValue|reinforceTypeId)")
BEHAVIOR_REF = {0: "AtkParam_Pc", 1: "Bullet", 2: "SpEffectParam"}
# Guardian's charged guard counter (a271/a687 030710/032710); NR-only judges, ER/ERR sources have no rows.
GUARDIAN_COUNTER_JUDGES = (185, 186, 385, 386)


def native_shape(pk) -> dict:
    """Per native NR base weapon (id x0000 < 50000000): wepType, rarity, attack total and present variant offsets."""
    native = native_regulation(pk)
    st = os.stat(native.path)
    ident = f"{native.path}|{st.st_size}|{int(st.st_mtime)}"
    cache = pk.TOOL / "schema" / "nr-weapon-shape.json"
    if cache.exists():
        data = pk.load_json(cache)
        if data.get("identity") == ident:
            return data
    rows = {r["id"]: r["cells"] for r in native.column(P, ["wepType", "rarity"] + ATTACK)}
    bases = {}
    for i, c in rows.items():
        if i % 10000 == 0 and i < 50000000:
            bases[str(i)] = {"wepType": c.get("wepType"), "rarity": c.get("rarity"),
                             "attack": sum(c.get(f) or 0 for f in ATTACK),
                             "offsets": sorted(o for o in range(100, 10000, 100) if i + o in rows)}
    data = {"identity": ident, "bases": bases}
    pk.write_json(cache, data)
    return data


def check_port_completeness(pk, rep, cand, base, objects, donors: dict | None = None, overrides: dict | None = None) -> None:
    """Weapons new to NR (absent from the base) must look like native NR weapons of their class.

    affinity-variants A partial port includes only the x0000 row; every native weapon of the class has
                       the +100..+1800 affinity/enchant rows the game switches to.
    attack-level       ER vanilla base attack is 1.4-1.9x NR's same-class weapons (NR scaled them down); the
                       total must not exceed the native maximum of the same wepType and rarity by more than 10 %.
    donor-fields       a field the NR donor sets but the port leaves 0/-1, outside the source-identity fields (attack,
                       scaling, motion, model, attack attributes, ailments...). Omitting isValidTough_ProtSADmg,
                       disableParam_NT, reinforcePrice, baseChangePrice: build from the donor row, overlay the source.
    carrier-offsets    CustomWeapon carriers (id - weapon id) most base weapons of the same rarity have, e.g. purple
                       +0/60/70 and the cursed +5000/5060/5070.
    intrinsic-slot     a private single-entry table in CustomWeapon attachEffectTableId_* is a random-affix slot and
                       is not shown as an intrinsic affix; native/accepted ports use EquipParamWeapon.attachEffectId
                       (display) + residentSpEffectId (effect).
    required-level     NR shows throwAtkRate as the weapon's 必需等级 (white 1 / blue 3 / purple 7 / gold 10); ER's
                       throw rate carried over made 托莉娜暗剑 need level 20 ().
    reinforce-chain    the smithing chain (ReinforceParamWeapon reinforceTypeId+0..3: next-level rows, stone set,
                       baseAtkRate) of every row must be one native NR weapons of the same rarity use. Own reinforce
                       rows made gold 猎龙大盾／蕾拉娜双剑 hit like white weapons; a missing next row = no upgrade.
    crit-judges       a weapon that can backstab/riposte (enableThrow) needs Judge 500/510 in its behaviorVariationId
                       or in the class base V//100*100 the game falls back to. melee5 used private 15050-15053, whose
                       base 15000 has no rows: the ERR source fell back to its class base (900/500/1400/6700), so the
                       ported crits dealt no damage (). Copy the class base rows the variation lacks.
    guard-judges       the shared guard TAEs (a012 etc.) look up Judge 460/470/480 the same way; 17 ports on private
                       156xx/159xx/16300/8992 had none, so guarding with them took no HP/stamina and bled (). Required set = what every native weapon of the same wepType resolves.
    counter-judges     Guardian's charged guard counter plays a271/a687 030710/032710 for every weapon (Judge
                       185/186/385/386, NR-only, so ER/ERR sources have none); 融泥大柴刀/波尼肢解菜刀/格拉狄乌斯 had none and
                       dealt no damage. Same required-set rule as guard-judges.
    """
    weapons = [i for p, i in objects if p == P and i % 10000 == 0]
    if not weapons:
        return
    cand.fetch({P: set(weapons)})
    base.fetch({P: set(weapons)})
    new = [w for w in weapons if cand.get(P, w) and base.get(P, w) is None]
    if not new:
        return
    shape = native_shape(pk)["bases"].values()
    cand_ids = {r["id"] for r in cand.column(P, ["wepType"])}
    base_types = {r["id"]: r["cells"].get("wepType") for r in base.column(P, ["wepType"])}
    cw_rows = [r for r in cand.column(CW, ["targetWeaponId"] + [f"attachEffectTableId_{k}" for k in range(1, 7)])
               if r["cells"].get("targetWeaponId") in new]
    tables = {r["cells"][f] for r in cw_rows for f in r["cells"] if f.startswith("attachEffectTableId") and pk.is_id(r["cells"][f]) and r["cells"][f] > 0}
    base_tables = {r["id"] for r in base.column("AttachEffectTableParam", ["attachEffectId"])} if tables else set()
    private_tables = {}
    if tables - base_tables:
        for r in cand.column("AttachEffectTableParam", ["attachEffectId", "chanceWeight"]):
            if r["id"] in tables - base_tables:
                private_tables.setdefault(r["id"], []).append(r["cells"])
    base_weapons = {r["id"]: r["cells"] for r in base.column(P, ["rarity"])}
    carriers: dict[int, set] = {}
    for r in base.column(CW, ["targetWeaponId"]):
        t = r["cells"].get("targetWeaponId")
        if t in base_weapons and t % 10000 == 0 and t < 50000000 and 0 <= r["id"] - t < 10000:
            carriers.setdefault(t, set()).add(r["id"] - t)
    judges: dict[int, set] = {}
    for r in cand.column("BehaviorParam_PC", ["variationId"]):
        if 100000000 <= r["id"] < 200000000:
            judges.setdefault((r["id"] - 100000000) // 1000, set()).add(r["id"] % 1000)
    resolved = lambda v: judges.get(v, set()) | judges.get(v // 100 * 100, set())
    # Guard judges every vanilla NR weapon of the class resolves (melee/shields 460/470/480, staffs/seals 470/480,
    # bows none). Read from the native regulation so earlier broken ports in the base can't lower the bar.
    native = native_regulation(pk)
    native_judges: dict[int, set] = {}
    for r in native.column("BehaviorParam_PC", ["variationId"]):
        if 100000000 <= r["id"] < 200000000:
            native_judges.setdefault((r["id"] - 100000000) // 1000, set()).add(r["id"] % 1000)
    # Guardian counter judges are project rows on the class bases (vanilla NR has them only in hero variation 1850),
    # so that bar comes from the base line, still judged on vanilla weapon ids only.
    base_judges: dict[int, set] = {}
    for r in base.column("BehaviorParam_PC", ["variationId"]):
        if 100000000 <= r["id"] < 200000000:
            base_judges.setdefault((r["id"] - 100000000) // 1000, set()).add(r["id"] % 1000)
    guard_need: dict = {}
    counter_need: dict = {}
    for r in native.column(P, ["wepType", "behaviorVariationId"]):
        bv = r["cells"].get("behaviorVariationId")
        if r["id"] % 10000 == 0 and r["id"] < 50000000 and pk.is_id(bv):
            t = r["cells"].get("wepType")
            guard_need[t] = guard_need.get(t, {460, 470, 480}) & (native_judges.get(bv, set()) | native_judges.get(bv // 100 * 100, set()))
            counter_need[t] = counter_need.get(t, set(GUARDIAN_COUNTER_JUDGES)) & (base_judges.get(bv, set()) | base_judges.get(bv // 100 * 100, set()))
    port_carriers = {w: {r["id"] - w for r in cw_rows if r["cells"]["targetWeaponId"] == w and 0 <= r["id"] - w < 10000} for w in new}
    chains = native_chains(pk)
    reinforce = {r["id"]: r["cells"] for r in cand.column("ReinforceParamWeapon", REINFORCE_FIELDS)}
    for wid in new:
        c, key = cand.get(P, wid)["cells"], f"{P}:{wid}"
        peers = [s for s in shape if s["wepType"] == c.get("wepType")]
        # The project gives native weapons more variant rows than vanilla NR (+100..+1800), so the
        # expected set comes from the base: offsets most base weapons of the class carry.
        mates = [i for i, t in base_types.items() if t == c.get("wepType") and i % 10000 == 0 and i < 50000000]
        if mates:
            want = Counter(o for i in mates for o in range(100, 10000, 100) if i + o in base_types)
            need = sorted(o for o, n in want.items() if n * 2 >= len(mates))
            miss = [o for o in need if wid + o not in cand_ids]
            if miss:
                rep.add("FAIL", "affinity-variants", key,
                        f"缺 {len(miss)} 个属性／附魔变体行 {[wid + o for o in miss][:6]}{' …' if len(miss) > 6 else ''}；"
                        f"基底同类武器多数都有 +{'/'.join(str(o) for o in need)}，按 donor 变体相对基础行的改动逐行生成",
                        missing=[wid + o for o in miss])
        if peers:
            same = [s["attack"] for s in peers if s["rarity"] == c.get("rarity")]
            total = sum(c.get(f) or 0 for f in ATTACK)
            # An explicit total (every attack field written into --cost-overrides at its current value)
            # is a design decision: still reported, but not a FAIL ( 黑夜刀 ×1.25 on request).
            ov = (overrides or {}).get(key, {})
            declared = all(ov.get(f) == c.get(f) for f in ATTACK if c.get(f))
            if same and total > max(same) * 1.1:
                rep.add("WARN" if declared else "FAIL", "attack-level", key,
                        f"基础攻击力总和 {total} 超过同类同品质 NR 原生最高 {max(same)}；ER 原版攻击力要按 NR 同类折算"
                        "（各属性比例取 ER，总量取 donor）" + ("；已在 --cost-overrides 声明为设计值" if declared else ""), expected_max=max(same))
        family = {}
        for off in [0] + sorted(o for o in range(100, 10000, 100) if wid + o in cand_ids):
            cand.fetch({P: {wid + off}})
            vc = family[wid + off] = cand.get(P, wid + off)["cells"]
            want_level = NR_REQUIRED_LEVEL.get(vc.get("rarity"))
            if want_level is not None and vc.get("throwAtkRate") != want_level:
                rep.add("FAIL", "required-level", f"{P}:{wid + off}.throwAtkRate",
                        f"必需等级 {vc.get('throwAtkRate')}，NR 品质 {vc.get('rarity')} 的武器都是 {want_level}"
                        "（throwAtkRate 在 NR 是必需等级，不取 ER 的投掷倍率）", expected=want_level)
        bad = reinforce_chain_issues(family, reinforce, chains)
        # the donor's own same-offset row is NR's data for that tier (melee-catalyst the base's rarity-0 +1000
        # rows such as 16041000 keep purple 300, which vanilla NR's rarity-0 weapons never use)
        if bad and (donors or {}).get(key):
            dp, di = pk.parse_root(donors[key])
            base.fetch({dp: {di + i - wid for i in bad}})
            for i in list(bad):
                drow = (base.get(dp, di + i - wid) or {}).get("cells") or {}
                if drow and all(drow.get(f) == family[i].get(f) for f in ("rarity", "reinforceTypeId")):
                    del bad[i]
        if bad:
            first = min(bad)
            rep.add("FAIL", "reinforce-chain", f"{P}:{first}.reinforceTypeId",
                    f"{len(bad)} 行的强化链（ReinforceParamWeapon reinforceTypeId+0..3）NR 原生同品质武器都不用，"
                    f"如 {first}：品质 {family[first].get('rarity')}、reinforceTypeId {family[first].get('reinforceTypeId')} → {bad[first]}；"
                    "锻造台／古龙岩会升不上去，或升上去伤害倍率不对。reinforceTypeId 取 donor 同品质的",
                    rows=sorted(bad), allowed=chains.get(str(family[first].get("rarity")), []))
        v = c.get("behaviorVariationId")
        if pk.is_id(v):
            miss = sorted(guard_need.get(c.get("wepType"), set()) - resolved(v))
            if miss:
                rep.add("FAIL", "guard-judges", f"{key}.behaviorVariationId",
                        f"变体 {v} 和它回落的 {v // 100 * 100} 都没有防御判定 {miss}（防御动作 TAE 的 ChrActionFlag 3），"
                        "同类原生武器都有；拿它防御挨打不掉血不掉精、身上冒血。照源武器回落的同类基础变体补行，只改 variationId",
                        variation=v, missing=miss)
            miss = sorted(counter_need.get(c.get("wepType"), set()) - resolved(v))
            if miss:
                rep.add("FAIL", "counter-judges", f"{key}.behaviorVariationId",
                        f"变体 {v} 和它回落的 {v // 100 * 100} 都没有守护者蓄力防反判定 {miss}（a271/a687 030710/032710），"
                        "同类原生武器都有；守护者拿它蓄力防反没有伤害。ER/ERR 没有这几行，照 NR 同类基础变体补行，只改 variationId",
                        variation=v, missing=miss)
        if c.get("enableThrow") and pk.is_id(v):
            have = resolved(v)
            miss = [j for j in (500, 510) if j not in have]
            if miss:
                rep.add("FAIL", "crit-judges", f"{key}.behaviorVariationId",
                        f"变体 {v} 和它回落的 {v // 100 * 100} 都没有 Judge {miss}（背刺／处决），这把武器的致命一击没有伤害；"
                        "按源武器回落的同类基础变体补齐缺少的行为行", variation=v, missing=miss)
        for r in cw_rows:
            if r["cells"]["targetWeaponId"] != wid:
                continue
            for k in range(1, 7):
                t = r["cells"].get(f"attachEffectTableId_{k}")
                entries = private_tables.get(t)
                if entries and len(entries) == 1:
                    rep.add("FAIL", "intrinsic-slot", f"{CW}:{r['id']}.attachEffectTableId_{k}",
                            f"私有单条词条表 {t} 挂在 CustomWeapon 随机词条槽，游戏不当固有词条显示；"
                            "改挂 EquipParamWeapon.attachEffectId（显示）＋ residentSpEffectId（效果），词条槽恢复 donor 的样子")
        donor_key = (donors or {}).get(key)
        if donor_key:
            dp, di = pk.parse_root(donor_key)
            base.fetch({dp: {di}})
            d = (base.get(dp, di) or {}).get("cells") or {}
            empty = lambda v: v in (0, -1, 0.0, None, "")
            profile = native_profile(pk, list(c))
            uniform = profile["uniform"]  # nr-system owns NR-uniform fields (a ported donor may still carry ER values)
            # a wepType NR does not have needs its own sortGroupId (the category check FAILs the donor's native group;
            # perfume-martial 调香瓶 89 / 格斗术 88 on donors of other classes)
            own_group = {"sortGroupId"} if str(c.get("wepType")) not in profile["wepTypes"] else set()
            # a port stepped to another rarity takes that rarity's NR-wide value (gold isValidTough_ProtSADmg 0,
            # melee-a  花蕾刀 on a purple donor): two thirds of the base weapons of its rarity hold it (the base
            # also carries earlier ports that kept their donor's value: gold 0 is 30 of 42)
            tiered = set()
            stepped = [f for f in d if f in c and c[f] != d[f] and f != "rarity"] if c.get("rarity") != d.get("rarity") else []
            if stepped:
                peers = [r["cells"] for r in base.column(dp, ["rarity", *stepped]) if r["id"] % 10000 == 0 and r["cells"].get("rarity") == c.get("rarity")]
                tiered = {f for f in stepped if peers and 3 * sum(p.get(f) == c[f] for p in peers) >= 2 * len(peers)}
            lost = [f for f in d if not empty(d[f]) and empty(c.get(f)) and not SOURCE_IDENTITY.search(f) and f not in uniform and f not in tiered]
            if lost:
                rep.add("FAIL", "donor-fields", key,
                        f"donor {di} 设了而本武器为空的系统字段 {lost}；以 donor 行为底、只覆盖源身份字段（攻击／补正／动作／模型／攻击属性／异常等）",
                        fields={f: d[f] for f in lost})
            # a private copy of the donor's hero variation (weaponport reserve.hero_variation, melee-a ) is fine
            # while the class's hero still finds every judge of the donor's
            hv, dhv = c.get("heroBehaviorVariationID"), d.get("heroBehaviorVariationID")
            hero_copy = pk.is_id(hv) and pk.is_id(dhv) and bool(judges.get(dhv)) and judges.get(dhv) <= judges.get(hv, set())
            # Check for residual ER guard values (physGuardCut 86 vs NR 100, guardBaseRepel 30 vs 10...) and guardmotionCategory.
            drift = [f for f in d if f in c and c[f] != d[f] and f not in lost and f not in tiered and f not in ("attackElementCorrectId", "throwAtkRate")
                     and not SOURCE_IDENTITY.search(f) and not SOURCE_NUMBERS.search(f) and f not in uniform and f not in own_group
                     and not (f == "heroBehaviorVariationID" and hero_copy)]
            # a port that moves like another class guards like it (special-grip 喟叹头颅 is a torch by
            # catalogue with small-shield motion 48); guard fields equal to an NR weapon of that motion and rarity are NR's
            guard = [f for f in drift if "guard" in f.lower()]
            if guard and c.get("wepmotionCategory") != d.get("wepmotionCategory"):
                peers = base.column(dp, ["rarity", "wepmotionCategory", *guard])
                if any(r["id"] % 10000 == 0 and all(r["cells"].get(f) == c.get(f) for f in ("rarity", "wepmotionCategory", *guard))
                       for r in peers):
                    drift = [f for f in drift if f not in guard]
            if drift:
                rep.add("FAIL", "donor-overlay", key,
                        f"非源身份字段与 donor {di} 不同 {drift[:12]}{' …' if len(drift) > 12 else ''}：防御、价格档、动作类别等取 NR donor",
                        fields={f: [c[f], d[f]] for f in drift})
            # NR's 10000 lets every stat scale every element; a private ER-style table (Sword of Night 15050001:
            # magic by Int/Dex only) silently cuts the port's scaling below its class.
            for off in [0] + sorted(o for o in range(100, 10000, 100) if wid + o in cand_ids):
                cand.fetch({P: {wid + off}})
                base.fetch({P: {di + off}})
                pr, dr = cand.get(P, wid + off), base.get(P, di + off) or (base.get(P, di) if off == 0 else None)
                if pr and dr and pr["cells"].get("attackElementCorrectId") != dr["cells"].get("attackElementCorrectId"):
                    rep.add("FAIL", "element-correct", f"{P}:{wid + off}.attackElementCorrectId",
                            f"{pr['cells'].get('attackElementCorrectId')} ≠ donor {di + off} 的 {dr['cells'].get('attackElementCorrectId')}；"
                            "NR 的 AttackElementCorrect 决定哪些能力值给哪些属性加成，私有 ER 表会让补正偏低",
                            expected=dr["cells"].get("attackElementCorrectId"))
        mates = [t for t, o in carriers.items() if base_weapons[t].get("rarity") == c.get("rarity")]
        if mates:
            want = Counter(o for t in mates for o in carriers[t])
            miss = sorted(o for o, n in want.items() if n * 2 >= len(mates) and o not in port_carriers.get(wid, set()))
            if miss:
                rep.add("FAIL", "carrier-offsets", key,
                        f"缺 CustomWeapon 载体 {[wid + o for o in miss]}；基底同品质武器多数都有 +{'/'.join(str(o) for o in miss)}（含诅咒 +5000 系），"
                        "按 donor 的同号载体与掉落池一并补", missing=[wid + o for o in miss])
    check_reforge_catalog(rep, cand, base, new)
    check_behavior_refs(pk, rep, cand, base, [w + o for w in new for o in [0] + list(range(100, 10000, 100)) if w + o in cand_ids])


REINFORCE_FIELDS = ["maxReinforceLevel", "materialSetId", "baseAtkRate"]


def reinforce_chain(weapon: dict, reinforce: dict) -> list:
    """Smithing chain of one EquipParamWeapon row: ReinforceParamWeapon(reinforceTypeId + level) for levels 0..3 as
    [maxReinforceLevel, materialSetId, baseAtkRate] or None. The ID's last digits are the level the smithing table
    raises (white +3 … gold +0); the row's materialSetId is added to the weapon's for the stone it costs."""
    tid = weapon.get("reinforceTypeId")
    if not isinstance(tid, int):
        return []
    out = []
    for level in range(4):
        r = reinforce.get(tid + level)
        out.append(None if r is None else [r.get("maxReinforceLevel"), r.get("materialSetId"), round(r.get("baseAtkRate") or 0, 3)])
    return out


def native_chains(pk) -> dict:
    """rarity (str) -> smithing chains native NR weapons of that rarity use (cached by native file identity)."""
    native = native_regulation(pk)
    st = os.stat(native.path)
    ident = f"{native.path}|{st.st_size}|{int(st.st_mtime)}"
    cache = pk.TOOL / "schema" / "nr-weapon-chains.json"
    if cache.exists():
        data = pk.load_json(cache)
        if data.get("identity") == ident:
            return data["chains"]
    reinforce = {r["id"]: r["cells"] for r in native.column("ReinforceParamWeapon", REINFORCE_FIELDS)}
    chains: dict[str, list] = {}
    for r in native.column(P, ["rarity", "reinforceTypeId"]):
        if 0 <= r["id"] < 0x10000000 and r["id"] % 100 == 0:
            c = reinforce_chain(r["cells"], reinforce)
            have = chains.setdefault(str(r["cells"].get("rarity")), [])
            if c not in have:
                have.append(c)
    pk.write_json(cache, {"identity": ident, "chains": chains})
    return chains


def reinforce_chain_issues(rows: dict, reinforce: dict, allowed: dict) -> dict:
    """{row id: chain} for weapon rows whose smithing chain no native weapon of the same rarity uses."""
    bad = {}
    for i, c in rows.items():
        chain = reinforce_chain(c, reinforce)
        if chain not in allowed.get(str(c.get("rarity")), []):
            bad[i] = chain
    return bad


TERRAIN_FAVOR_PATHS = ("source/Data/Runtime/Native/TerrainFavor/NightreignTerrainFavor.dll", "native/NightreignTerrainFavor.dll")
TERRAIN_FAVOR_RELEASE = "Data/Runtime/Native/TerrainFavor/NightreignTerrainFavor.dll"


def reforge_catalog_ids(blob: bytes) -> set | None:
    """Weapon IDs compiled into NightreignTerrainFavor's volcano-reforge catalog.

    terrain_catalog::Weapons is a sorted array of {u32 id; Effect (32 bytes); u64 mask} = 48-byte records starting at
    weapon 1000. Returns None when no such run is found (layout changed)."""
    import struct
    best: list = []
    key = struct.pack("<I", 1000)
    at = blob.find(key)
    while at >= 0:
        ids, p, prev = [], at, -1
        while p + 48 <= len(blob):
            i = struct.unpack_from("<I", blob, p)[0]
            if i <= prev or i % 100 or i >= 0x10000000:
                break
            ids.append(i); prev = i; p += 48
        if len(ids) > len(best):
            best = ids
        at = blob.find(key, at + 1)
    return set(best) if len(best) >= 1000 else None


def reforge_catalog_gaps(regulation, dll: Path) -> list | None:
    """Weapon rows (x00 IDs below 0x10000000, the catalog's own key) of a regulation that the TerrainFavor DLL's
    volcano-reforge catalog lacks; None when the catalog can't be read. `regulation` is a portkit Regulation."""
    ids = reforge_catalog_ids(Path(dll).read_bytes())
    if ids is None:
        return None
    return sorted(r["id"] for r in regulation.column(P, ["wepType"])
                  if 0 <= r["id"] < 0x10000000 and r["id"] % 100 == 0 and r["id"] not in ids)


INDEPENDENT_AFFINITY_RELEASE = "Data/Runtime/Native/IndependentAffinity/NightreignIndependentAffinity.dll"


def affinity_rules(blob: bytes) -> dict | None:
    """Live carrier rules of NightreignIndependentAffinity.dll: {carrier: (weapon, swordArtsTableId)}.

    extend_affinity.py appends one read-only .nrctab section per rebuild and points the code at it; the newest (last)
    starts with the sorted 16-byte records {i32 carrier; i32 weapon; i32 table; u8 profile; bool special; 2 pad}.
    None when there is no such section (layout changed)."""
    import struct
    import pefile
    secs = [s for s in pefile.PE(data=blob, fast_load=True).sections if s.Name.rstrip(b"\0") == b".nrctab"]
    if not secs:
        return None
    sec, rules, prev = secs[-1].get_data(), {}, -1
    for o in range(0, len(sec) - 15, 16):
        cid, weapon, table, profile, _special, pad = struct.unpack_from("<iiiB?H", sec, o)
        if cid <= prev or pad or profile > 13:
            break
        rules[cid] = (weapon, table); prev = cid
    return rules if len(rules) >= 1000 else None


def affinity_gaps(regulation, dll: Path) -> dict | None:
    """Carriers a drop table hands out that never roll 独立质变 although their weapon should: {carrier: family}.

    The DLL only rolls a CustomWeapon carrier that has a rule with the same targetWeaponId and swordArtsTableId (no log
    line otherwise). "Should" = the family has affinity variant rows (family + n*100; unique weapons have none, and a
    rule would drop a row that doesn't exist) and either another carrier of the family has a rule or at least half of
    the variant-bearing families of its wepType do (staffs and bows have none by design). None when the DLL can't be
    read. `regulation` is a portkit Regulation."""
    rules = affinity_rules(Path(dll).read_bytes())
    if rules is None:
        return None
    fam = lambda i: i - i % 10000
    cw = {r["id"]: r["cells"] for r in regulation.column("EquipParamCustomWeapon", ["targetWeaponId", "swordArtsTableId"])}
    typ = {r["id"]: r["cells"]["wepType"] for r in regulation.column(P, ["wepType"])}
    variants = {fam(i) for i in typ if i % 100 == 0 and i % 10000 >= 100}
    per_family = Counter(fam(w) for w, _ in rules.values())
    by_type: dict = {}
    for f in variants:
        if f in typ:
            n = by_type.setdefault(typ[f], [0, 0]); n[0] += f in per_family; n[1] += 1
    gaps = {}
    for r in regulation.column("ItemTableParam", ["itemCategory", "itemId", "chanceWeight"]):
        c = r["cells"]
        cid = c["itemId"]
        if c["itemCategory"] != 6 or cid not in cw or not (c.get("chanceWeight") or 0) > 0 or cid in gaps:
            continue
        w, f = cw[cid]["targetWeaponId"], fam(cw[cid]["targetWeaponId"])
        if f not in variants or rules.get(cid) == (w, cw[cid]["swordArtsTableId"]):
            continue
        ok, n = by_type.get(typ.get(f), [0, 0])
        others = per_family[f] - (cid in rules and fam(rules[cid][0]) == f)
        if others > 0 or 2 * ok >= n > 0:
            gaps[cid] = f
    return gaps


def check_reforge_catalog(rep, cand, base, new) -> None:
    """Check whether new weapon families appear in the compiled TerrainFavor catalog."""
    dll = None
    for reg in (cand.path, base.path):
        d = Path(reg).parent
        for _ in range(4):
            if (d / "package.json").exists():
                dll = next((d / r for r in TERRAIN_FAVOR_PATHS if (d / r).exists()), None)
                break
            d = d.parent
        if dll:
            break
    if not dll:
        rep.add("WARN", "reforge-catalog", "-", "候选和基底包里都找不到 NightreignTerrainFavor.dll，未检查新武器能否火山点金")
        return
    ids = reforge_catalog_ids(dll.read_bytes())
    if ids is None:
        rep.add("WARN", "reforge-catalog", str(dll), "读不出 TerrainFavor 的点金武器目录（DLL 布局变了？），未检查")
        return
    miss = [w for w in new if w not in ids]
    if miss:
        rep.add("WARN", "reforge-catalog", f"{P}:{miss[0]}",
                f"新武器 {miss} 不在火山点金目录里（{dll.name}），并入后在火山锻造不能点金；"
                "请用 TerrainFavor 的 gen_catalog.py 更新目录",
                missing=miss)


def check_behavior_refs(pk, rep, cand, base, weapons) -> None:
    """behavior-ref: the attack graph a TAE judge reaches must exist.

    The PARAM walk starts at the weapon row and never enters BehaviorParam_PC (behaviorVariationId is not a
    reference), leaving Leda's needle bullets 200003276/316 -> AtkParam_Pc 600000501 that NR lacks (no damage)
    and the twin axes' 115052352 -> 1400352 (a move that never hits). Rows of the ports' own variations that the base
    does not have are resolved here: refType 0 attack, 1 bullet (and its HitBulletID / intervalCreateBulletId /
    atkId_Bullet / spEffectId0-4 chain), 2 SpEffect.
    """
    cand.fetch({P: set(weapons)})
    variations = {cand.get(P, w)["cells"].get("behaviorVariationId") for w in weapons if cand.get(P, w)}
    variations.discard(None)
    if not variations:
        return
    rows = [r for r in cand.column("BehaviorParam_PC", ["variationId", "refType", "refId"]) if r["cells"]["variationId"] in variations]
    base.fetch({"BehaviorParam_PC": {r["id"] for r in rows}})
    rows = [r for r in rows if base.get("BehaviorParam_PC", r["id"]) is None]
    missing, seen, todo = [], set(), []
    for r in rows:
        param = BEHAVIOR_REF.get(r["cells"]["refType"])
        if param and pk.is_id(r["cells"]["refId"]) and r["cells"]["refId"] > 0:
            todo.append((param, r["cells"]["refId"], f"BehaviorParam_PC:{r['id']}.refId"))
    while todo:
        want: dict[str, set] = {}
        for p, i, _ in todo:
            want.setdefault(p, set()).add(i)
        cand.fetch(want)
        nxt = []
        for param, rid, owner in todo:
            if (param, rid) in seen:
                continue
            seen.add((param, rid))
            row = cand.get(param, rid)
            if row is None:
                missing.append((owner, param, rid))
                continue
            if param == "Bullet":
                c = row["cells"]
                for f, t in (("HitBulletID", "Bullet"), ("intervalCreateBulletId", "Bullet"), ("atkId_Bullet", "AtkParam_Pc"),
                             *((f"spEffectId{k}", "SpEffectParam") for k in range(5))):
                    v = c.get(f)
                    if isinstance(v, int) and v > 0:
                        nxt.append((t, v, f"Bullet:{rid}.{f}"))
        todo = nxt
    for owner, param, rid in missing:
        rep.add("FAIL", "behavior-ref", owner, f"引用的 {param}:{rid} 不存在：TAE 判定走到这里时攻击／子弹／效果为空（不出伤害或不生效），"
                "源行要随闭包迁入或重映射", value=rid, param=param)
    check_attack_dummies(pk, rep, cand, base, weapons, [r["cells"]["refId"] for r in rows if r["cells"]["refType"] == 0 and cand.get("AtkParam_Pc", r["cells"]["refId"])])


def check_attack_dummies(pk, rep, cand, base, weapons, attacks) -> None:
    """atk-dummy: every hit dummy of the ports' attacks must exist on NR c0000 or the weapon model.

    NR's c0000 has 30 fewer dummies than ER's (no 856/857/855/849 ... on the weapon node 168). CHDF Star-Lined
    Sword arts swing a 0.4 m capsule from 856 to 120; in NR only the 0.1 m 120 sphere remained, so the light blade
    did no damage. Dummies >= 10000 address a weapon model slot (10000/11000 + id).
    """
    from knowledge_icons import effective_asset
    import model_gates
    if not attacks:
        return
    roots = [Path(cand.path).parent, Path(base.path).parent]
    binders = [effective_asset(pk.PROJECT, roots, "chr/c0000.chrbnd.dcx")]
    for w in weapons:
        row = cand.get(P, w)
        model = row["cells"].get("equipModelId") if row else None
        if isinstance(model, int) and model >= 0:
            hit = next(iter(sorted(Path(cand.path).parent.glob(f"parts/wp_*_{model:04d}.partsbnd.dcx"))), None)
            binders.append(hit or effective_asset(pk.PROJECT, roots, f"parts/wp_a_{model:04d}.partsbnd.dcx"))
    binders = sorted({b for b in binders if b})
    if not binders:
        return
    summary = model_gates.summarize(pk, binders, Path(os.environ.get("TEMP", ".")) / "portkit-atk-dummy")
    body, weapon = set(), set()
    for path, models in summary.items():
        refs = {d["ref"] for m in models for d in m.get("dummies", [])}
        (body if "c0000.chrbnd" in path.replace("\\", "/") else weapon).update(refs)
    cand.fetch({"AtkParam_Pc": set(attacks)})
    for aid in sorted(set(attacks)):
        c = cand.get("AtkParam_Pc", aid)["cells"]
        lost = set()
        for k in range(16):
            if (c.get(f"hit{k}_Radius") or 0) <= 0:
                continue
            for end in (1, 2):
                d = c.get(f"hit{k}_DmyPoly{end}")
                if not isinstance(d, int) or d <= 0:
                    continue
                if d >= 10000 and (d % 1000) in weapon or d < 10000 and (d in body or d in weapon):
                    continue
                lost.add(d)
        if lost:
            rep.add("FAIL", "atk-dummy", f"AtkParam_Pc:{aid}",
                    f"攻击判定用的 dummy {sorted(lost)} 在 NR c0000 和本武器模型里都没有，这段判定不出伤害；"
                    "改用 NR 已有的等位 dummy，或把 dummy 加进武器模型", dummies=sorted(lost))
